/* DC-S5 / S5 Assistant 3.5.0. Opt-in, 40-second meter telemetry.
 * Candidate RAM fields: mide233/lumix_s5_research, commit 99016c1,
 * notes/SENSOR_ISP_RAW_AND_LIVEVIEW.md 4.3.2. These are NOT PCM.
 * No hooks, device register access, audio control, network traffic or KV. */
#include "s5_plugin_abi.h"

#define DIAG_ID 0x47444941u /* AIDG */
#define SECONDS 40u
#define PERIOD 100u
enum { IDLE, RUN, WAIT, QUEUED, DONE, ERROR_IO, LOG_OFF };
typedef struct {
    uint16_t top[4], prev[4];
    uint8_t n, vid, rec, meter, changes[2], bars, invalid, wifi;
    uint32_t key;
} Bin;
static Bin bins[SECONDS];
static const S5SysSvc *sys;
static const S5SchedSvc *sched;
static const S5UiSvc *ui;
static const S5NetSvc *net;
static const S5KeySvc *keys;
static S5SchedHandle timer = S5_SCHED_INVALID_HANDLE;
static uint32_t state, start_ms, idle_since, count, tries, last_key;

/* Only aligned reads of known MC801 status fields. Never follow pointers. */
static uint8_t rec_flag(void) {
    return *(volatile const uint8_t *)0x0B3939D8u; /* same as cinhud */
}
static void observe(Bin *b) {
    uint16_t v[4] = {
        *(volatile const uint16_t *)0x08A94FDEu,
        *(volatile const uint16_t *)0x08A94FE0u,
        *(volatile const uint16_t *)0x08AA6DFEu,
        *(volatile const uint16_t *)0x08AA6E00u
    };
    uint8_t meter = *(volatile const uint8_t *)0x08A94F50u;
    uint32_t l = *(volatile const uint32_t *)0x08A94FA4u;
    uint32_t r = *(volatile const uint32_t *)0x08A94FA8u;
    uint8_t rec = rec_flag();
    if (!b->n) {
        S5NetStatus ns;
        b->wifi = (net && net->get_status && net->get_status(&ns) == 0)
                    ? (ns.wifi_up ? 1u : 0u) : 2u;
    }
    S5KeyCaptureInfo key;
    if (keys && keys->get_last_capture && keys->get_last_capture(&key) == 0 &&
        key.key_id != last_key) {
        last_key = key.key_id;
        b->key = last_key;
    }
    b->vid += ((*(volatile const uint8_t *)0x0B397588u & 4u) != 0u);
    b->rec += (rec == 1u);
    b->meter += (meter == 1u);
    if (meter > 1u || rec > 1u) b->invalid |= 4u;
    if (meter == 1u) {
        if (l > 16u || r > 16u) b->invalid |= 8u;
        else if (l > b->bars || r > b->bars) b->bars = (uint8_t)(l > r ? l : r);
    }
    for (unsigned j = 0; j < 2; ++j) {
        unsigned i = j * 2;
        if (v[i] > 32767u || v[i+1] > 32767u) {
            b->invalid |= 1u << j;
            continue;
        }
        if (b->n && (b->prev[i] != v[i] || b->prev[i+1] != v[i+1]))
            ++b->changes[j];
        for (unsigned k = i; k < i + 2; ++k) {
            if (v[k] > b->top[k]) b->top[k] = v[k];
            b->prev[k] = v[k];
        }
    }
    ++b->n;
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
    S5_SYS_LOG(sys, "[AIDIAG] v1 sec n video rec meter L R changes codecL codecR changes bars invalid wifi key\n");
    for (unsigned i = 0; i < count; ++i) {
        const Bin *b = &bins[i];
        char line[108];
        Text t = {line, sizeof(line)};
        put(&t, "[AD]");
        const uint32_t fields[] = {i, b->n, b->vid, b->rec, b->meter, b->top[0],
            b->top[1], b->changes[0], b->top[2], b->top[3], b->changes[1],
            b->bars, b->invalid, b->n ? b->wifi : 2u, b->key};
        for (unsigned j = 0; j < sizeof(fields)/sizeof(fields[0]); ++j) {
            put(&t, " "); num(&t, fields[j]);
        }
        put(&t, "\n");
        S5_SYS_LOG(sys, line);
    }
    S5_SYS_LOG(sys, "[AIDIAG] end\n");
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
static void poll(void *ctx, uint32_t now) {
    (void)ctx;
    if (state != RUN && state != WAIT) return;
    if (!S5_SYS_LOG_ENABLED(sys)) { finish(LOG_OFF); return; }
    uint32_t elapsed = now - start_ms;
    if (state == RUN) {
        unsigned second = elapsed / 1000u;
        if (second < SECONDS) {
            count = second + 1u;
            if (bins[second].n < 20u) observe(&bins[second]);
            return;
        }
        count = SECONDS;
        idle_since = now;
        state = WAIT;
    }
    if (rec_flag()) { idle_since = now; return; }
    if (now - idle_since < 2000u) return;
    state = QUEUED;
    if (sched->post_deferred(0, S5_SCHED_PRIO_LOW, flush_job, 0) != 0) {
        state = WAIT; idle_since = now;
    }
}
static void action(void *ctx) {
    (void)ctx;
    if (state == RUN) { state = WAIT; idle_since = sys->tick_ms(); return; }
    if (state == WAIT || state == QUEUED) return;
    if (!S5_SYS_LOG_ENABLED(sys)) { state = LOG_OFF; return; }
    if (rec_flag()) { ui->toast("请先停止录像", 1600); return; }
    for (unsigned i = 0; i < sizeof(bins); ++i) ((volatile uint8_t *)bins)[i] = 0;
    count = tries = last_key = 0;
    start_ms = sys->tick_ms();
    timer = sched->add_timer(PERIOD, poll, 0);
    if (timer < 0) { timer = S5_SCHED_INVALID_HANDLE; state = ERROR_IO; return; }
    state = RUN;
    ui->toast("已开始，半按快门退出菜单", 1800);
}
static void status(void *ctx, char *buf, uint32_t cap) {
    (void)ctx;
    Text t = {buf,cap};
    if (!S5_SYS_LOG_ENABLED(sys)) put(&t,"请开启调试日志");
    else if (state == RUN) { num(&t,count); put(&t," / 40 秒"); }
    else if (state == WAIT || state == QUEUED) put(&t,"等待录像停止或写入");
    else if (state == DONE) put(&t,"完成，请关机取卡");
    else if (state == ERROR_IO) put(&t,"调度或写入失败");
    else put(&t,"待机");
}
static void levels(void *ctx, char *buf, uint32_t cap) {
    Text t = {buf,cap};
    unsigned pair = ctx ? 1u : 0u;
    if (!count || !bins[count-1].n) { put(&t,"--"); return; }
    const Bin *b = &bins[count-1];
    if (b->invalid & (1u << pair)) { put(&t,"超出范围"); return; }
    num(&t,b->top[2*pair]); put(&t," / "); num(&t,b->top[2*pair+1]);
}
static int reg(const S5PluginCtx *ctx) {
    if (!ctx || ctx->abi_major != S5_PLUGIN_ABI_MAJOR || !ctx->query_service) return -1;
    sys = ctx->query_service(S5_SVC_SYS, 2);
    sched = ctx->query_service(S5_SVC_SCHED, 1);
    ui = ctx->query_service(S5_SVC_UI, 1);
    net = ctx->query_service(S5_SVC_NET, 1);
    keys = ctx->query_service(S5_SVC_KEY, 1);
    if (!sys || !sched || !ui || !sys->tick_ms || !sys->log_str ||
        sys->struct_size < offsetof(S5SysSvc,log_flush)+sizeof(sys->log_flush) ||
        !sys->log_flush || !sys->log_is_enabled || !sched->add_timer ||
        !sched->del_timer || !sched->post_deferred || !ui->add_l1_tab ||
        !ui->register_item || !ui->toast) return -2;
    if (keys && keys->struct_size < offsetof(S5KeySvc,get_last_capture)+sizeof(keys->get_last_capture)) keys = 0;
    S5UiHandle page = ui->add_l1_tab("AI 诊断", DIAG_ID);
    if (page < 0) return -3;
    static const S5UiItemSpec rows[] = {
        {.plugin_fourcc=DIAG_ID,.item_id=1,.kind=S5_UI_ACTION,.label="开始或提前结束",.on_action=action},
        {.plugin_fourcc=DIAG_ID,.item_id=2,.kind=S5_UI_INFO,.label="诊断状态",.flags=S5_UI_FLAG_LIVE,.refresh_ms=300,.format_val=status},
        {.plugin_fourcc=DIAG_ID,.item_id=3,.kind=S5_UI_INFO,.label="声道峰值 A",.flags=S5_UI_FLAG_LIVE,.refresh_ms=300,.format_val=levels},
        {.plugin_fourcc=DIAG_ID,.item_id=4,.kind=S5_UI_INFO,.label="声道峰值 B",.flags=S5_UI_FLAG_LIVE,.refresh_ms=300,.format_val=levels,.ctx=&bins[0]}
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
    .magic=S5_PLUGIN_DESC_MAGIC,.abi_major=S5_PLUGIN_ABI_MAJOR,.name="aidiag",
    .flags=S5_PLG_FLAG_NONE,.on_register=reg,.on_deinit=deinit
};
__attribute__((section(".text.s5_plugin_entry")))
const S5PluginDesc *s5_plugin_entry(void) { return &desc; }
