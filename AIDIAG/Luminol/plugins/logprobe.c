/* Opt-in DC-S5 MC801 2.90 RAM observer. No hooks or peripheral reads.
 * Branch 0 of 0x0675F21C has eight slots. 0x06514BCE passes +0x828
 * to the driver. The four arrays are candidates, not identified curves. */
#include "s5_plugin_abi.h"

#define DIAG_ID 0x3147504Cu /* LPG1 */
enum { IDLE, RUN, WAIT, QUEUED, DONE, ERROR_IO, LOG_OFF };
enum { SLOTS = 8, GROUPS = 4, POINTS = 28, CLIPS = 4, STAGES = 4 };
enum { PRE, START, STABLE, AFTER };
typedef struct {
    uint32_t ms;
    uint16_t digest[SLOTS][GROUPS];
    uint8_t style, copy, source, rec, unstable, valid;
} Sample;
static Sample samples[CLIPS][STAGES];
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
static uint16_t fingerprint(unsigned slot, unsigned group) {
    uintptr_t address = 0x0A604488u + slot * 0x5640u + 0x864u + group * 56u;
    const volatile uint16_t *values = (const volatile uint16_t *)address;
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < POINTS; ++i)
        hash = (hash ^ (values[i] & 0x3fffu)) * 16777619u;
    return (uint16_t)(hash ^ (hash >> 16));
}

static void capture(Sample *s, uint32_t now, uint8_t rec) {
    s->ms = now - start_ms;
    s->rec = rec;
    s->style = read_byte(0x08CC1864u);
    s->copy = read_byte(0x08CC4134u);
    s->source = read_byte(0x08AF8116u);
    s->unstable = 0;
    for (unsigned slot = 0; slot < SLOTS; ++slot) {
        for (unsigned g = 0; g < GROUPS; ++g)
            s->digest[slot][g] = fingerprint(slot, g);
        for (unsigned g = 0; g < GROUPS; ++g)
            if (s->digest[slot][g] != fingerprint(slot, g))
                s->unstable |= 1u << slot;
    }
    s->valid = rec == rec_flag() && s->style == read_byte(0x08CC1864u)
        && s->copy == read_byte(0x08CC4134u) && s->source == read_byte(0x08AF8116u);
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
    S5_SYS_LOG(sys, "[LP1] begin\n");
    for (unsigned clip = 0; clip < CLIPS; ++clip) {
        for (unsigned stage = 0; stage < STAGES; ++stage) {
            const Sample *s = &samples[clip][stage];
            if (!s->valid) continue;
            char line[196];
            Text t = {line, sizeof line};
            put(&t, "[LP1]");
            const unsigned fields[] = {clip+1, stage, s->ms, s->rec, s->style,
                                       s->copy, s->source, s->unstable};
            for (unsigned i = 0; i < sizeof fields / sizeof fields[0]; ++i) {
                put(&t, " ");
                num(&t, fields[i]);
            }
            for (unsigned slot = 0; slot < SLOTS; ++slot) {
                put(&t, " ");
                for (unsigned g = 0; g < GROUPS; ++g) {
                    unsigned value = s->digest[slot][g];
                    for (int shift = 12; shift >= 0; shift -= 4) {
                        char digit[] = {"0123456789abcdef"[(value >> shift) & 15u], 0};
                        put(&t, digit);
                    }
                }
            }
            put(&t, "\n");
            S5_SYS_LOG(sys, line);
        }
    }
    S5_SYS_LOG(sys, "[LP1] end\n");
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
    if (s5_sys_log_flush(sys) == 0) finish(DONE);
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
        capture(&clip[START], now, 1);
    } else if (rec) {
        if (!clip[STABLE].valid && now - edge_ms >= 1500u)
            capture(&clip[STABLE], now, 1);
    } else if (recording) {
        recording = 0;
        pending_stop = 1;
        edge_ms = now;
    } else if (pending_stop) {
        if (now - edge_ms >= 500u) {
            capture(&clip[AFTER], now, 0);
            pending_stop = 0;
            ++count;
        }
    } else if (!clip[PRE].valid || now - start_ms - clip[PRE].ms >= 500u) {
        capture(&clip[PRE], now, 0);
    }
}

static void poll(void *ctx, uint32_t now) {
    (void)ctx;
    if (state != RUN && state != WAIT) return;
    if (!S5_SYS_LOG_ENABLED(sys)) { finish(LOG_OFF); return; }
    uint8_t rec = rec_flag();
    if (state == RUN) {
        if (rec <= 1u) observe(now, rec);
        if (now - start_ms < 180000u && count < CLIPS) return;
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
    for (unsigned i = 0; i < sizeof samples; ++i)
        ((volatile uint8_t *)samples)[i] = 0;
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
    else if (state == DONE) put(&t,"已保存");
    else if (state == ERROR_IO) put(&t,"调度或保存失败");
    else put(&t,"未开始");
}
static int reg(const S5PluginCtx *ctx) {
    if (!ctx || ctx->abi_major != S5_PLUGIN_ABI_MAJOR || !ctx->query_service) return -1;
    sys = ctx->query_service(S5_SVC_SYS, 2);
    sched = ctx->query_service(S5_SVC_SCHED, 1);
    ui = ctx->query_service(S5_SVC_UI, 1);
    if (!sys || !sched || !ui || !sys->tick_ms || !sys->log_str ||
        sys->struct_size < offsetof(S5SysSvc,log_flush)+sizeof(sys->log_flush) ||
        !sys->log_flush || !sys->log_is_enabled || !sched->add_timer ||
        !sched->del_timer || !sched->post_deferred || !ui->add_l1_tab ||
        !ui->register_item || !ui->toast) return -2;
    S5UiHandle page = ui->add_l1_tab("Log 诊断", DIAG_ID);
    if (page < 0) return -3;
    static const S5UiItemSpec rows[] = {
        {.plugin_fourcc=DIAG_ID,.item_id=1,.kind=S5_UI_ACTION,.label="开始或提前结束",.on_action=action},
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
