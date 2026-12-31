/* LP4, MC801 2.90. Read RAM mirrors populated by the G48 submission
 * family. No peripheral access, hooks, pointers from firmware or ISP writes.
 * A mirror can be stale. Packing order does not prove a colour space. */
#include "s5_plugin_abi.h"

#define DIAG_ID 0x3147504Cu /* LPG1 */
enum { IDLE, RUN, WAIT, QUEUED, DONE, ERROR_IO, LOG_OFF };
enum { SLOTS=8, CLIPS=4, STAGES=6, WORDS=68 };
enum { PRE, START, STABLE, MID, LATE, AFTER };
/* 065964F0, 06595B40, 06594F92 (two regions), 065958D8,
 * 06595146, 06594EDA, G48 width/delta shadow. */
static const uint16_t offset[SLOTS]={0x315c,0x3184,0x3350,0x3128,0x32b8,0x3270,0x3120,0x3370};
static const uint8_t first[SLOTS+1]={0,8,17,25,28,32,36,38,WORDS};
typedef struct {
    uint32_t ms;
    uint8_t style, rec, unstable, valid;
    uint32_t data[WORDS];
} Sample;
typedef struct {
    uint32_t magic, seq, rows;
    Sample data[CLIPS][STAGES];
    uint32_t check;
} Dataset;
_Static_assert(sizeof(Sample)==280 && sizeof(Dataset)==6736, "LP4 layout");
static Dataset current, probe;
#define samples current.data
static const S5FsSvc *fs;
static unsigned archived, target_slot;
static const char *const paths[]={"A:\\LP4A.DAT","A:\\LP4B.DAT"};
static const S5SysSvc *sys;
static const S5SchedSvc *sched;
static const S5UiSvc *ui;
static S5SchedHandle timer = S5_SCHED_INVALID_HANDLE;
static uint32_t state, start_ms, idle_since, count, tries, edge_ms;
static unsigned recording, pending_stop, retries;

static uint8_t read_byte(uintptr_t address) {
    return *(const volatile uint8_t *)address;
}
static uint8_t rec_flag(void) {
    return read_byte(0x0B3939D8u);
}
static uint32_t word(uintptr_t p){return *(const volatile uint32_t *)p;}
static void capture(unsigned stage, uint32_t now, uint8_t rec) {
    Sample *s=&samples[count][stage];
    s->ms=now-start_ms;
    s->rec=rec;
    s->style=read_byte(0x08CC1864u);
    s->unstable=0;
    for(unsigned pass=0;pass<2;pass++){
        for(unsigned k=0;k<SLOTS;k++){
            uintptr_t p=0x08ab0000u+offset[k];
            for(unsigned j=first[k];j<first[k+1];j++,p+=4){
                uint32_t v=word(p);
                if(!pass)s->data[j]=v;
                else if(s->data[j]!=v)s->unstable|=1u<<k;
            }
        }
    }
    s->valid=rec==rec_flag() && s->style==read_byte(0x08CC1864u);
}

static uint32_t hash_bytes(const void *data,unsigned n) {
    const uint8_t *p=data;
    uint32_t h=2166136261u;
    for(unsigned i=0;i<n;i++)h=(h^p[i])*16777619u;
    return h;
}

typedef struct { char *p; uint32_t left; } Text;
static void put(Text *t, const char *s) {
    while (*s && t->left > 1u) { *t->p++ = *s++; --t->left; }
    if (t->left) *t->p = 0;
}
static void num(Text *t, uint32_t x) {
    char tmp[11];
    unsigned i = 10;
    tmp[i] = 0;
    do { tmp[--i] = (char)('0' + x % 10u); x /= 10u; } while (x);
    put(t, tmp+i);
}
static void emit(void) {
    S5_SYS_LOG(sys, "[LP4] begin\n");
    for (unsigned clip = 0; clip < CLIPS; ++clip) {
        for (unsigned stage = 0; stage < STAGES; ++stage) {
            const Sample *s = &samples[clip][stage];
            if (!s->valid) continue;
            char line[196];
            Text t = {line, sizeof line};
            put(&t, "[LP4]");
            const unsigned fields[] = {clip+1, stage, s->ms, s->rec, s->style,
                                       s->unstable};
            for (unsigned i = 0; i < sizeof fields / sizeof fields[0]; ++i) {
                put(&t, " ");
                num(&t, fields[i]);
            }
            for (unsigned slot = 0; slot < SLOTS; ++slot) {
                put(&t, " ");
                uint32_t h=hash_bytes(s->data+first[slot],4u*(first[slot+1]-first[slot]));
                for(int shift=28;shift>=0;shift-=4){
                    char digit[]={"0123456789abcdef"[(h>>shift)&15u],0};
                    put(&t,digit);
                }
            }
            put(&t, "\n");
            S5_SYS_LOG(sys, line);
        }
    }
    S5_SYS_LOG(sys, "[LP4] end\n");
}
static uint32_t checksum(const Dataset *d) {
    return hash_bytes(d,offsetof(Dataset,check));
}
/* Do not replace unrelated files or the latest good slot. */
static int read_slot(unsigned k,uint32_t *seq){
    uint32_t n=0;
    *seq=0;
    if(fs->read_all(paths[k],&probe,sizeof probe,&n)!=0)
        return !fs->file_exists(paths[k]);
    if(!n)return 1;
    if(n<4 || probe.magic!=0x3444504cu)return 0;
    if(n==sizeof probe && probe.check==checksum(&probe))*seq=probe.seq;
    return 1;
}
static int archive(void){
    if(!current.seq){
        uint32_t a,b;
        if(!read_slot(0,&a)||!read_slot(1,&b))return 0;
        target_slot=a>b;
        current.magic=0x3444504cu; /* LPD4 */
        current.seq=(a>b?a:b)+1u;
        current.rows=0;
        for(unsigned i=0;i<CLIPS;i++)
            for(unsigned j=0;j<STAGES;j++)current.rows+=samples[i][j].valid;
        current.check=checksum(&current);
    }
    uint32_t seq;
    return current.seq && !rec_flag() && S5_SYS_LOG_ENABLED(sys) &&
        !fs->write_all(paths[target_slot],&current,sizeof current) &&
        read_slot(target_slot,&seq) && seq==current.seq && probe.check==current.check;
}
static void finish(unsigned result) {
    state = result;
    if (timer != S5_SCHED_INVALID_HANDLE) {
        (void)sched->del_timer(timer);
        timer = S5_SCHED_INVALID_HANDLE;
    }
}
/* Low priority job only. Never flush in the timer, a key callback or shutdown. */
static void flush_job(void *ctx) {
    (void)ctx;
    if (state != QUEUED) return;
    if (!S5_SYS_LOG_ENABLED(sys)) { finish(LOG_OFF); return; }
    if (rec_flag()) { idle_since = sys->tick_ms(); state = WAIT; return; }
    if (!tries) { S5_SYS_LOG_BLOCK(sys, { emit(); }); }
    ++tries;
    if(!archived)archived=archive();
    int logged=!rec_flag() && s5_sys_log_flush(sys)==0;
    if (archived && (logged || tries>=3u)) finish(DONE);
    else if (tries >= 3u) finish(ERROR_IO);
    else { idle_since = sys->tick_ms(); state = WAIT; }
}

static void observe(uint32_t now, uint8_t rec) {
    Sample *clip = samples[count];
    if (rec && !recording) {
        if (pending_stop) {
            /* A short gap leaves AFTER and the next PRE missing. */
            pending_stop = 0;
            if (++count == CLIPS) return;
            clip = samples[count];
        }
        recording = 1;
        edge_ms = now;
        capture(START, now, 1);
    } else if (rec) {
        /* Do not fabricate multiple timestamps if a tick was delayed. */
        uint32_t elapsed=now-edge_ms;
        unsigned stage=elapsed>=4500u ? LATE : elapsed>=3000u ? MID : STABLE;
        if(elapsed>=1500u && !clip[stage].valid)capture(stage,now,1);
    } else if (recording) {
        recording = 0;
        pending_stop = 1;
        edge_ms = now;
    } else if (pending_stop) {
        if (now - edge_ms >= 500u) {
            capture(AFTER, now, 0);
            pending_stop = 0;
            ++count;
        }
    } else if (!clip[PRE].valid || now - start_ms - clip[PRE].ms >= 500u) {
        capture(PRE, now, 0);
    }
}

static void poll(void *ctx, uint32_t now) {
    (void)ctx;
    if (state != RUN && state != WAIT) return;
    if (!S5_SYS_LOG_ENABLED(sys)) { finish(LOG_OFF); return; }
    uint8_t rec = rec_flag();
    if (state == RUN) {
        if (rec <= 1u) { observe(now, rec); }
        if (now - start_ms < 300000u && count < CLIPS) return;
        idle_since = now;
        state = WAIT;
    }
    if (rec) { idle_since = now; return; }
    if (now - idle_since < 2000u) return;
    state = QUEUED;
    if (sched->post_deferred(0, S5_SCHED_PRIO_LOW, flush_job, 0) != 0) {
        if (++retries >= 3u) { finish(ERROR_IO); return; }
        state = WAIT;
        idle_since = now;
    }
}
static void action(void *ctx) {
    (void)ctx;
    if (state == RUN) { state = WAIT; idle_since = sys->tick_ms(); return; }
    if (state == WAIT || state == QUEUED) return;
    if (!S5_SYS_LOG_ENABLED(sys)) { state = LOG_OFF; return; }
    if (rec_flag()) { ui->toast("请先停止录像", 1600); return; }
    for (unsigned i = 0; i < sizeof current; ++i)
        ((volatile uint8_t *)&current)[i] = 0;
    archived=current.seq=0;
    count = tries = retries = recording = pending_stop = 0;
    start_ms = sys->tick_ms();
    timer = sched->add_timer(100u, poll, 0);
    if (timer < 0) { timer = S5_SCHED_INVALID_HANDLE; state = ERROR_IO; return; }
    state = RUN;
    ui->toast("已开始，请依次录制四段", 1800);
}
static void status(void *ctx, char *buf, uint32_t cap) {
    (void)ctx;
    Text t = {buf,cap};
    if (!S5_SYS_LOG_ENABLED(sys)) put(&t,"请开启调试日志");
    else if (state == RUN) { num(&t,count); put(&t," / 4 段"); }
    else if (state == WAIT || state == QUEUED) put(&t,"等待保存");
    else if (state == DONE) {
        put(&t,target_slot?"已保存 B ":"已保存 A ");
        num(&t,current.rows);put(&t,"/24");
    }
    else if (state == ERROR_IO) put(&t,"调度或保存失败");
    else put(&t,"未开始");
}
static int reg(const S5PluginCtx *ctx) {
    if (!ctx || ctx->abi_major != S5_PLUGIN_ABI_MAJOR || !ctx->query_service) return -1;
    sys = ctx->query_service(S5_SVC_SYS, 2);
    fs = ctx->query_service(S5_SVC_FS, 2);
    if(!fs || fs->struct_size<offsetof(S5FsSvc,file_exists)+sizeof(fs->file_exists) ||
       !fs->read_all || !fs->write_all || !fs->file_exists)return -2;
    sched = ctx->query_service(S5_SVC_SCHED, 1);
    ui = ctx->query_service(S5_SVC_UI, 1);
    if (!sys || !sched || !ui || !sys->tick_ms || !sys->log_str ||
        sys->struct_size < offsetof(S5SysSvc,log_flush)+sizeof(sys->log_flush) ||
        !sys->log_flush || !sys->log_is_enabled || !sched->add_timer ||
        !sched->del_timer || !sched->post_deferred || !ui->add_l1_tab ||
        !ui->register_item || !ui->toast) return -2;
    S5UiHandle page = ui->add_l1_tab("Log 诊断 LP4", DIAG_ID);
    if (page < 0) return -3;
    static const S5UiItemSpec rows[] = {
        {.plugin_fourcc=DIAG_ID,.item_id=1,.kind=S5_UI_ACTION,.label="LP4 开始或提前结束",.on_action=action},
        {.plugin_fourcc=DIAG_ID,.item_id=2,.kind=S5_UI_INFO,.label="诊断状态",.flags=S5_UI_FLAG_LIVE,.refresh_ms=300,.format_val=status}
    };
    for (unsigned i=0; i<sizeof(rows)/sizeof(rows[0]); ++i)
        if (ui->register_item(page,&rows[i]) < 0) return -4;
    return 0;
}
static void deinit(const S5PluginCtx *ctx, s5_deinit_reason_t why) {
    (void)ctx;
    state = IDLE;
    if (why == S5_DEINIT_UNLOAD) finish(IDLE);
    timer = S5_SCHED_INVALID_HANDLE;
}
static const S5PluginDesc desc = {
    .magic=S5_PLUGIN_DESC_MAGIC,.abi_major=S5_PLUGIN_ABI_MAJOR,.name="logprobe",
    .flags=S5_PLG_FLAG_NONE,.on_register=reg,.on_deinit=deinit
};
__attribute__((section(".text.s5_plugin_entry")))
const S5PluginDesc *s5_plugin_entry(void) { return &desc; }
