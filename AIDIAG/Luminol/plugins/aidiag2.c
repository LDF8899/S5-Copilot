/* DC-S5 V2.90 / S5 Assistant 3.5.0 — AIDIAG2 short capture probe.
 *
 * Research-only, user-triggered diagnostic. Not a recorder:
 *   - No network, no automatic start, no background capture.
 *   - Refuses to start while camera REC flag is active; aborts if REC appears.
 *   - Runs at most ~2 seconds, bounded 1 MiB ring, explicit cancel by second press.
 *   - Logs to the unified A:\S5_DK.LOG ring and writes one raw dump A:\AIDIAG2.RAW.
 *
 * Static firmware facts (official V2.90 03_program.bin, SHA-256 fc496d62...):
 *   AVIO_AUDIO_Rec_Init  0x064A563A (SampleFreq, BitDepth, FilMode, FadeIn)
 *   AVIO_AUDIO_Rec_Start 0x064A56D2 (base_adr, buf_size, page_size, callback, FilMode)
 *   AVIO_AUDIO_Rec_Stop  0x064A5724 (FilMode)
 *   Active config block 0x08B4F378: +0x18/+0x19 capture flags, +0x1a/+0x1b skip-DMA flags.
 *   IRQ 176 -> 0x064BD9CA reads 0x7C1407D0 and calls callback([0x7C1407D0]).
 *   Capture DMA writes directly into base_adr (registers 0x7C140604/0608/07D4/07D8).
 *   Global callback slot 0x08AB42FC; hardware-run RAM flag 0x090D8718.
 */
#include <stddef.h>
#include "s5_plugin_abi.h"

#define DIAG2_ID            0x32444941u /* "AID2" */
#define BUF_BYTES           0x00100000u /* 1 MiB; covers >=2 s @48k/16-bit/2ch without wrap */
#define PAGE_SIZE           0x00000800u /* 2 KiB page (512 stereo 16-bit frames @48 kHz) */
#define RUN_MS              2000u
#define POLL_MS             50u
#define RAW_PATH            "A:\\AIDIAG2.RAW"

/* Verified V2.90 03_program RAM / MMIO addresses */
#define VA_REC_INIT_CALL    0x064A563Au
#define VA_REC_START_CALL   0x064A56D2u
#define VA_REC_STOP_CALL    0x064A5724u
#define VA_CFG_ACTIVE       0x08B4F378u /* 32-byte active config block copied by 0x0649CE0C */
#define VA_REC_STATE        0x08A95044u /* byte0 active, byte1 stop-request, byte2.. */
#define VA_CB_SLOT          0x08AB42FCu /* callback pointer set by 0x064BD9EA */
#define VA_HW_RUN_FLAG      0x090D8718u /* RAM mirror set/cleared with 0x7C140600 */
#define VA_MMIO_AUDIO       0x7C140600u /* read only after stop */
#define VA_MMIO_PAGE        0x7C1407D0u /* read by IRQ only; never poll from task */
#define VA_REC_FLAG         0x0B3939D8u /* same as AIDIAG v1 / cinhud */
#define VA_VIDEO_FLAG       0x0B397588u /* bit 2 = video mode */

typedef void     (*rec_init_fn)(uint32_t SampleFreq, uint32_t BitDepth,
                                uint32_t FilMode, uint32_t FadeIn);
typedef uint32_t (*rec_start_fn)(uint32_t base_adr, uint32_t buf_size,
                                 uint32_t page_size, void (*cb)(uint32_t),
                                 uint32_t FilMode);
typedef void     (*rec_stop_fn)(uint32_t FilMode);

enum {
    ST_IDLE = 0, ST_INIT, ST_START, ST_RUN, ST_STOP, ST_FLUSH, ST_DONE, ST_ERR
};

static const S5SysSvc   *sys;
static const S5SchedSvc *sched;
static const S5UiSvc    *ui;
static const S5HeapSvc  *heap;
static const S5FsSvc    *fs;

static rec_init_fn  s_rec_init;
static rec_start_fn s_rec_start;
static rec_stop_fn  s_rec_stop;

static S5SchedHandle s_timer = S5_SCHED_INVALID_HANDLE;
static uint8_t     *s_buf;
static volatile uint32_t s_cb_count;
static volatile uint32_t s_cb_last;
static volatile uint32_t s_cb_v[8];
static volatile uint32_t s_stop_reason;
static volatile uint32_t s_cancel;
static uint32_t s_state;
static uint32_t s_start_ms;
static uint32_t s_elapsed_ms;
static uint32_t s_stop_tries;
static uint32_t s_cfg_flags;
static uint32_t s_init_ret, s_start_ret;
static uint32_t s_flush_tries;
static int32_t  s_write_ret;
static int32_t  s_nz_words, s_first_nz, s_last_nz;
static uint32_t s_raw_tag;

/* Tiny formatting helper for unified log lines (no libc). */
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
    put(t, tmp + i);
}
static void hex8(Text *t, uint32_t x) {
    static const char H[] = "0123456789ABCDEF";
    char tmp[9];
    for (unsigned i = 0; i < 8u; ++i) tmp[i] = H[(x >> (28u - 4u * i)) & 0xFu];
    tmp[8] = 0;
    put(t, tmp);
}

static int rec_flag(void) {
    return *(volatile const uint8_t *)(uintptr_t)VA_REC_FLAG;
}
static int video_flag(void) {
    return (*(volatile const uint8_t *)(uintptr_t)VA_VIDEO_FLAG & 4u) != 0u;
}
static uint32_t cfg_word(uint32_t off) {
    return *(volatile const uint32_t *)(uintptr_t)(VA_CFG_ACTIVE + off);
}
static uint32_t cfg_flags(void) {
    const volatile uint8_t *c = (const volatile uint8_t *)(uintptr_t)VA_CFG_ACTIVE;
    return (uint32_t)c[0x18] | ((uint32_t)c[0x19] << 8)
         | ((uint32_t)c[0x1A] << 16) | ((uint32_t)c[0x1B] << 24)
         | ((uint32_t)c[0x1C] << 31);
}
static uint32_t rec_state_word(void) {
    return *(volatile const uint32_t *)(uintptr_t)VA_REC_STATE;
}
static uint32_t hw_flag(void) {
    return *(volatile const uint32_t *)(uintptr_t)VA_HW_RUN_FLAG;
}
static uint32_t cb_slot(void) {
    return *(volatile const uint32_t *)(uintptr_t)VA_CB_SLOT;
}
static void log_line(const char *s) {
    S5_SYS_LOG(sys, s);
}
static void log_kv3(const char *tag, uint32_t a, uint32_t b, uint32_t c) {
    char line[136];
    Text t = {line, sizeof(line)};
    put(&t, tag); put(&t, " "); hex8(&t, a); put(&t, " "); hex8(&t, b);
    put(&t, " "); hex8(&t, c); put(&t, "\n");
    log_line(line);
}
static void emit_common_header(void) {
    char line[176];
    Text t = {line, sizeof(line)};
    put(&t, "[AIDIAG2] v1 SampleFreq=2 BitDepth=0 FilMode=0 FadeIn=0 buf=");
    num(&t, BUF_BYTES); put(&t, " page="); num(&t, PAGE_SIZE);
    put(&t, " run_ms="); num(&t, RUN_MS); put(&t, "\n");
    log_line(line);
}
static void emit_pre(void) {
    char line[156];
    Text t = {line, sizeof(line)};
    put(&t, "[A2] pre rec="); num(&t, (uint32_t)rec_flag());
    put(&t, " vid="); num(&t, (uint32_t)video_flag());
    put(&t, " cfg="); hex8(&t, cfg_flags());
    put(&t, " state="); hex8(&t, rec_state_word());
    put(&t, " hw="); hex8(&t, hw_flag());
    put(&t, " slot="); hex8(&t, cb_slot()); put(&t, "\n");
    log_line(line);
}
static void emit_init(uint32_t ret) {
    char line[156];
    Text t = {line, sizeof(line)};
    put(&t, "[A2] init ret="); hex8(&t, ret);
    put(&t, " sf="); num(&t, cfg_word(0));
    put(&t, " bd="); num(&t, cfg_word(4));
    put(&t, " flags="); hex8(&t, cfg_flags());
    put(&t, " state="); hex8(&t, rec_state_word()); put(&t, "\n");
    log_line(line);
}
static void emit_start(uint32_t ret) {
    char line[156];
    Text t = {line, sizeof(line)};
    put(&t, "[A2] start ret="); hex8(&t, ret);
    put(&t, " base="); hex8(&t, (uint32_t)(uintptr_t)s_buf);
    put(&t, " hw="); hex8(&t, hw_flag());
    put(&t, " slot="); hex8(&t, cb_slot()); put(&t, "\n");
    log_line(line);
}
static void emit_run(void) {
    char line[200];
    Text t = {line, sizeof(line)};
    put(&t, "[A2] run reason="); num(&t, s_stop_reason);
    put(&t, " elapsed="); num(&t, s_elapsed_ms);
    put(&t, " cb="); num(&t, s_cb_count);
    put(&t, " last="); hex8(&t, s_cb_last);
    for (unsigned i = 0; i < 4u; ++i) {
        put(&t, " v"); num(&t, i); put(&t, "="); hex8(&t, s_cb_v[i]);
    }
    put(&t, "\n");
    log_line(line);
}
static void emit_stop(void) {
    uint32_t p600 = *(volatile const uint32_t *)(uintptr_t)(VA_MMIO_AUDIO + 0x00u);
    uint32_t p604 = *(volatile const uint32_t *)(uintptr_t)(VA_MMIO_AUDIO + 0x04u);
    uint32_t p608 = *(volatile const uint32_t *)(uintptr_t)(VA_MMIO_AUDIO + 0x08u);
    uint32_t p60c = *(volatile const uint32_t *)(uintptr_t)(VA_MMIO_AUDIO + 0x0Cu);
    uint32_t p7d4 = *(volatile const uint32_t *)(uintptr_t)(VA_MMIO_AUDIO + 0x1D4u);
    uint32_t p7d8 = *(volatile const uint32_t *)(uintptr_t)(VA_MMIO_AUDIO + 0x1D8u);
    char line[208];
    Text t = {line, sizeof(line)};
    put(&t, "[A2] stop tries="); num(&t, s_stop_tries);
    put(&t, " hw="); hex8(&t, hw_flag());
    put(&t, " slot="); hex8(&t, cb_slot());
    put(&t, " r600="); hex8(&t, p600);
    put(&t, " r604="); hex8(&t, p604);
    put(&t, " r608="); hex8(&t, p608);
    put(&t, " r60c="); hex8(&t, p60c);
    put(&t, " r7d4="); hex8(&t, p7d4);
    put(&t, " r7d8="); hex8(&t, p7d8);
    put(&t, "\n");
    log_line(line);
}
static void emit_pcm(void) {
    char line[188];
    Text t = {line, sizeof(line)};
    put(&t, "[A2] pcm nz_w="); num(&t, (uint32_t)s_nz_words);
    put(&t, " first="); num(&t, (uint32_t)s_first_nz);
    put(&t, " last="); num(&t, (uint32_t)s_last_nz);
    put(&t, " wr="); num(&t, (uint32_t)(s_write_ret < 0 ? 0u : 1u));
    put(&t, " tag="); hex8(&t, s_raw_tag);
    put(&t, " cb="); num(&t, s_cb_count);
    put(&t, "\n");
    log_line(line);
}

/* IRQ-context callback: strictly bounded, no logs/alloc/locks. */
static void capture_cb(uint32_t value) {
    uint32_t n = s_cb_count;
    if (n < 8u) s_cb_v[n] = value;
    s_cb_last = value;
    s_cb_count = n + 1u;
}

static void zero_buf(void) {
    volatile uint32_t *p = (volatile uint32_t *)(void *)s_buf;
    for (uint32_t i = 0; i < (BUF_BYTES / 4u); ++i) p[i] = 0u;
}
static void scan_buf(void) {
    const volatile uint32_t *p = (const volatile uint32_t *)(const void *)s_buf;
    int32_t nz = 0, first = -1, last = -1;
    uint32_t tag = 0u;
    for (uint32_t i = 0; i < (BUF_BYTES / 4u); ++i) {
        uint32_t w = p[i];
        if (w) {
            if (first < 0) { first = (int32_t)i; tag = w; }
            last = (int32_t)i;
            ++nz;
        }
    }
    s_nz_words = nz; s_first_nz = first; s_last_nz = last; s_raw_tag = tag;
}
/* Flush unified log only after capture is stopped and REC is idle. */
static void flush_job(void *ctx) {
    (void)ctx;
    if (!S5_SYS_LOG_ENABLED(sys)) { s_state = ST_DONE; return; }
    if (rec_flag()) {
        (void)sched->post_deferred(300u, S5_SCHED_PRIO_LOW, flush_job, 0);
        return;
    }
    int r = s5_sys_log_flush(sys);
    ++s_flush_tries;
    if (r == 0 || s_flush_tries >= 3u) { s_state = ST_DONE; return; }
    (void)sched->post_deferred(500u, S5_SCHED_PRIO_LOW, flush_job, 0);
}
static void queue_flush(void) {
    s_flush_tries = 0u;
    s_state = ST_FLUSH;
    if (sched->post_deferred(0u, S5_SCHED_PRIO_LOW, flush_job, 0) != 0) {
        /* Flush failure leaves log in RAM ring; still finish cleanly. */
        s_state = ST_DONE;
    }
}

static void stop_now(uint32_t reason) {
    if (!s_stop_reason) s_stop_reason = reason;
    if (s_state == ST_RUN || s_state == ST_STOP) {
        s_state = ST_STOP;
    }
}

/* Deferred: stop hardware, read safe state, scan buffer and dump raw file. */
static void stop_job(void *ctx) {
    (void)ctx;
    if (s_state != ST_STOP) return;
    if (s_timer != S5_SCHED_INVALID_HANDLE) {
        (void)sched->del_timer(s_timer);
        s_timer = S5_SCHED_INVALID_HANDLE;
    }
    s_elapsed_ms = sys->tick_ms() - s_start_ms;
    emit_run();

    s_stop_tries = 0u;
    for (unsigned i = 0; i < 3u; ++i) {
        ++s_stop_tries;
        if (s_rec_stop) s_rec_stop(0u);
        if (hw_flag() == 0u && cb_slot() == 0u) break;
        if (sys->yield_ms) sys->yield_ms(10u);
    }
    emit_stop();

    if (s_buf) {
        if (sys->dcache_clean_inv)
            sys->dcache_clean_inv((uint32_t)(uintptr_t)s_buf, BUF_BYTES);
        scan_buf();
        s_write_ret = -1;
        if (fs && fs->write_all)
            s_write_ret = fs->write_all(RAW_PATH, s_buf, BUF_BYTES);
        emit_pcm();
        if (heap && heap->free) heap->free(s_buf);
        s_buf = 0;
    } else {
        s_write_ret = -1;
        emit_pcm();
    }
    log_line("[AIDIAG2] end\n");
    queue_flush();
}

/* Deferred: initialize only and inspect flags, then stop immediately. */
static void init_job(void *ctx) {
    (void)ctx;
    if (s_state != ST_INIT) return;
    if (rec_flag()) { s_state = ST_ERR; return; }
    if (!S5_SYS_LOG_ENABLED(sys)) { s_state = ST_ERR; return; }
    emit_pre();
    s_init_ret = (uint32_t)(uintptr_t)0;
    if (s_rec_init) {
        s_rec_init(2u, 0u, 0u, 0u);
        s_init_ret = 1u; /* call issued; return register not part of ABI */
    }
    s_cfg_flags = cfg_flags();
    emit_init(s_init_ret);
    if (s_rec_stop) s_rec_stop(0u);
    log_kv3("[A2] initstop hw/slot/state:", hw_flag(), cb_slot(), rec_state_word());
    log_line("[AIDIAG2] end\n");
    queue_flush();
}

static void poll_cb(void *ctx, uint32_t now) {
    (void)ctx;
    if (s_state != ST_RUN) return;
    uint32_t elapsed = now - s_start_ms;
    if (s_cancel) stop_now(2u);
    else if (rec_flag()) stop_now(3u);
    else if (elapsed >= RUN_MS) stop_now(1u);
    if (s_state == ST_STOP && sched->post_deferred(0u, S5_SCHED_PRIO_LOW, stop_job, 0) != 0) {
        s_state = ST_RUN;
    }
}

/* Deferred: allocate, initialize, start capture and arm 50 ms guard timer. */
static void start_job(void *ctx) {
    (void)ctx;
    if (s_state != ST_START) return;
    if (rec_flag() || !S5_SYS_LOG_ENABLED(sys)) { s_state = ST_ERR; return; }
    if (!heap || !heap->alloc || !s_buf) {
        s_buf = heap && heap->alloc ? (uint8_t *)heap->alloc(BUF_BYTES, 128u) : 0;
        if (!s_buf) { s_state = ST_ERR; return; }
    }
    if (!S5_SYS_LOG_ENABLED(sys)) { s_state = ST_ERR; return; }
    zero_buf();
    if (sys->dcache_clean_inv)
        sys->dcache_clean_inv((uint32_t)(uintptr_t)s_buf, BUF_BYTES);
    emit_common_header();
    emit_pre();
    s_cfg_flags = 0u;
    s_init_ret = 0u;
    if (s_rec_init) {
        s_rec_init(2u, 0u, 0u, 0u);
        s_init_ret = 1u;
    }
    s_cfg_flags = cfg_flags();
    emit_init(s_init_ret);
    /* Require capture-enable flag (+0x18) and no skip-DMA flag (+0x1a/+0x1b). */
    uint32_t flags = s_cfg_flags;
    int cap_en = (flags & 0xFFu) && ((flags >> 8) & 0xFFu);
    int skip = ((flags >> 16) & 0xFFu) || ((flags >> 24) & 0xFFu);
    if (!cap_en || skip) {
        if (s_rec_stop) s_rec_stop(0u);
        log_kv3("[A2] skip flags/hw/slot:", flags, hw_flag(), cb_slot());
        log_line("[AIDIAG2] end\n");
        if (heap && heap->free && s_buf) { heap->free(s_buf); s_buf = 0; }
        queue_flush();
        return;
    }

    s_cb_count = 0u; s_cb_last = 0u;
    for (unsigned i = 0; i < 8u; ++i) s_cb_v[i] = 0u;
    s_stop_reason = 0u; s_cancel = 0u;
    s_start_ms = sys->tick_ms();
    s_start_ret = 0u;
    if (s_rec_start) {
        s_start_ret = s_rec_start((uint32_t)(uintptr_t)s_buf, BUF_BYTES,
                                  PAGE_SIZE, capture_cb, 0u);
    }
    emit_start(s_start_ret);
    s_timer = sched->add_timer(POLL_MS, poll_cb, 0);
    if (s_timer < 0) {
        s_timer = S5_SCHED_INVALID_HANDLE;
        s_stop_reason = 4u;
        s_state = ST_STOP;
        if (sched->post_deferred(0u, S5_SCHED_PRIO_LOW, stop_job, 0) != 0) {
            /* Last-resort synchronous stop if deferred queue is unavailable. */
            if (s_rec_stop) s_rec_stop(0u);
            if (hw_flag() != 0u) *(volatile uint32_t *)(uintptr_t)VA_CB_SLOT = 0u;
            if (heap && heap->free && s_buf) { heap->free(s_buf); s_buf = 0; }
            s_state = ST_ERR;
        }
        return;
    }
    s_state = ST_RUN;
}

static void action_init(void *ctx) {
    (void)ctx;
    if (s_state != ST_IDLE) { ui->toast("诊断正在执行", 1200); return; }
    if (rec_flag()) { ui->toast("请先停止录像", 1600); return; }
    if (!S5_SYS_LOG_ENABLED(sys)) { ui->toast("请先开启调试日志", 1800); return; }
    s_state = ST_INIT;
    if (sched->post_deferred(0u, S5_SCHED_PRIO_LOW, init_job, 0) != 0)
        s_state = ST_ERR;
    else
        ui->toast("初始化检查中", 1200);
}

static void action_capture(void *ctx) {
    (void)ctx;
    if (s_state == ST_RUN) {
        s_cancel = 1u;
        ui->toast("正在停止采集", 1200);
        return;
    }
    if (s_state == ST_INIT || s_state == ST_START || s_state == ST_STOP || s_state == ST_FLUSH) {
        ui->toast("诊断正在执行", 1200);
        return;
    }
    if (s_state == ST_IDLE || s_state == ST_DONE || s_state == ST_ERR) {
        if (rec_flag()) { ui->toast("请先停止录像", 1600); return; }
        if (!S5_SYS_LOG_ENABLED(sys)) { ui->toast("请先开启调试日志", 1800); return; }
        if (!heap || !heap->alloc || !fs || !fs->write_all) {
            ui->toast("堆或写入服务不可用", 1800); return;
        }
        s_cfg_flags = 0u; s_write_ret = -1; s_stop_reason = 0u; s_cancel = 0u;
        s_state = ST_START;
        if (sched->post_deferred(0u, S5_SCHED_PRIO_LOW, start_job, 0) != 0)
            s_state = ST_ERR;
        else
            ui->toast("采集 2 秒，再按取消", 1600);
    }
}

static void status_fmt(void *ctx, char *buf, uint32_t cap) {
    (void)ctx;
    Text t = {buf, cap};
    switch (s_state) {
    case ST_INIT: put(&t, "初始化检查中"); break;
    case ST_START: put(&t, "分配并启动中"); break;
    case ST_RUN: {
        uint32_t el = (sys && sys->tick_ms) ? (sys->tick_ms() - s_start_ms) : 0u;
        put(&t, "采集中 "); num(&t, el); put(&t, " ms，回调 "); num(&t, s_cb_count);
        put(&t, " 次");
        break;
    }
    case ST_STOP: put(&t, "停止与写卡中"); break;
    case ST_FLUSH: put(&t, "等待日志落盘"); break;
    case ST_DONE: put(&t, "完成，请关机取卡"); break;
    case ST_ERR: put(&t, "中止或服务失败"); break;
    default: put(&t, "待机");
        if (!S5_SYS_LOG_ENABLED(sys)) put(&t, "（需开启调试日志）");
        break;
    }
}
static void flags_fmt(void *ctx, char *buf, uint32_t cap) {
    (void)ctx;
    Text t = {buf, cap};
    put(&t, "cfg="); hex8(&t, s_cfg_flags);
    put(&t, " hw="); hex8(&t, hw_flag());
    put(&t, " slot="); hex8(&t, cb_slot());
    put(&t, " cb="); num(&t, s_cb_count);
    if (s_state == ST_DONE && s_write_ret >= 0) put(&t, " RAW=OK");
    if (s_state == ST_DONE && s_write_ret < 0) put(&t, " RAW=ERR");
    if (s_state == ST_DONE) {
        put(&t, " nz="); num(&t, (uint32_t)s_nz_words);
    }
}

static int reg(const S5PluginCtx *ctx) {
    if (!ctx || ctx->abi_major != S5_PLUGIN_ABI_MAJOR || !ctx->query_service) return -1;
    sys = ctx->query_service(S5_SVC_SYS, 2);
    sched = ctx->query_service(S5_SVC_SCHED, 1);
    ui = ctx->query_service(S5_SVC_UI, 1);
    heap = ctx->query_service(S5_SVC_HEAP, 1);
    fs = ctx->query_service(S5_SVC_FS, 1);
    if (!sys || !sched || !ui || !sys->tick_ms ||
        sys->struct_size < (uint32_t)(offsetof(S5SysSvc, log_flush) + sizeof(sys->log_flush)) ||
        !sys->log_flush || !sys->log_is_enabled ||
        !sched->add_timer || !sched->del_timer || !sched->post_deferred ||
        !ui->toast || !ui->add_l1_tab || !ui->register_item) return -2;
    if (!heap || !heap->alloc || !heap->free) return -3;
    if (!fs || !fs->write_all) return -4;
    if (!sys->dcache_clean_inv || !sys->yield_ms) return -5;
    s_rec_init  = (rec_init_fn)(uintptr_t)(VA_REC_INIT_CALL | 1u);
    s_rec_start = (rec_start_fn)(uintptr_t)(VA_REC_START_CALL | 1u);
    s_rec_stop  = (rec_stop_fn)(uintptr_t)(VA_REC_STOP_CALL | 1u);
    s_timer = S5_SCHED_INVALID_HANDLE;
    s_state = ST_IDLE;
    S5UiHandle page = ui->add_l1_tab("AI 采集诊断", DIAG2_ID);
    if (page < 0) return -6;
    static const S5UiItemSpec rows[] = {
        {.plugin_fourcc = DIAG2_ID, .item_id = 1, .kind = S5_UI_ACTION,
         .label = "步骤1：初始化检查", .on_action = action_init},
        {.plugin_fourcc = DIAG2_ID, .item_id = 2, .kind = S5_UI_ACTION,
         .label = "步骤2：采集2秒/取消", .on_action = action_capture},
        {.plugin_fourcc = DIAG2_ID, .item_id = 3, .kind = S5_UI_INFO,
         .label = "诊断状态", .flags = S5_UI_FLAG_LIVE, .refresh_ms = 200,
         .format_val = status_fmt},
        {.plugin_fourcc = DIAG2_ID, .item_id = 4, .kind = S5_UI_INFO,
         .label = "寄存器/状态", .flags = S5_UI_FLAG_LIVE, .refresh_ms = 200,
         .format_val = flags_fmt},
    };
    for (unsigned i = 0; i < sizeof(rows) / sizeof(rows[0]); ++i)
        if (ui->register_item(page, &rows[i]) < 0) return -7;
    return 0;
}

static void deinit(const S5PluginCtx *ctx, s5_deinit_reason_t why) {
    (void)ctx;
    if (s_timer != S5_SCHED_INVALID_HANDLE && sched && sched->del_timer) {
        (void)sched->del_timer(s_timer);
        s_timer = S5_SCHED_INVALID_HANDLE;
    }
    if (s_state == ST_RUN || s_state == ST_STOP || s_buf != 0) {
        if (s_rec_stop) s_rec_stop(0u);
        if (why == S5_DEINIT_UNLOAD && sys && sys->yield_ms) {
            for (unsigned i = 0; i < 10u && hw_flag() != 0u; ++i)
                sys->yield_ms(5u);
        }
        /* Safety barrier: never leave a callback into soon-unmapped plugin code. */
        if (hw_flag() != 0u || cb_slot() != 0u)
            *(volatile uint32_t *)(uintptr_t)VA_CB_SLOT = 0u;
    }
    if (why == S5_DEINIT_UNLOAD) {
        if (s_buf && heap && heap->free) heap->free(s_buf);
        s_buf = 0;
    } else {
        s_buf = 0; /* POWER_OFF: core reclaims warm-heap owner; no SD/I/O */
    }
    s_state = ST_IDLE;
    s_cb_count = 0u;
}

static const S5PluginDesc desc = {
    .magic = S5_PLUGIN_DESC_MAGIC,
    .abi_major = S5_PLUGIN_ABI_MAJOR,
    .name = "aidiag2",
    .flags = S5_PLG_FLAG_NONE,
    .on_register = reg,
    .on_deinit = deinit
};
__attribute__((section(".text.s5_plugin_entry")))
const S5PluginDesc *s5_plugin_entry(void) { return &desc; }
