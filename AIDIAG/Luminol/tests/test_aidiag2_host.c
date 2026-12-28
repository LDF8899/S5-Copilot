/* Linux mock test for aidiag2 capture probe. No camera or ARM execution. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

#include "../plugins/aidiag2.c"

static char log_ring[8192];
static int log_gate = 1;
static int flushes, toasts, yield_calls, dcache_calls;
static uint32_t clock_ms;
static int init_calls, start_calls, stop_calls;
static int mock_flags_ok = 1;
static int alloc_calls, free_calls;
static uint8_t *alloc_ptr;
static void (*mock_cb)(uint32_t);
static int writes, write_ok;
static uint32_t written_first, written_tag;
static uint32_t timer_ms;
static s5_sched_timer_cb timer_cb;
static int timer_active;
static S5UiItemSpec items[8];
static int nitems;

/* ---- sys ---- */
static uint32_t now_ms(void) { return clock_ms; }
static int gate(void) { return log_gate; }
static void log_str(const char *s) {
    assert(log_gate);
    assert(strlen(s) < 256u);
    assert(strlen(log_ring) + strlen(s) < sizeof(log_ring));
    strcat(log_ring, s);
}
static int log_flush(void) { assert(!rec_flag()); ++flushes; return 0; }
static void dcache_clean_inv(uint32_t a, uint32_t n) { (void)a; (void)n; ++dcache_calls; }
static void yield_ms(uint32_t ms) { clock_ms += ms; ++yield_calls; }

/* ---- sched ---- */
typedef struct { s5_sched_job_cb cb; void *ctx; } Job;
static Job jobs[8];
static int njobs;
static S5SchedHandle add_timer(uint32_t ms, s5_sched_timer_cb cb, void *ctx) {
    (void)ctx; assert(ms == POLL_MS); timer_ms = ms; timer_cb = cb; timer_active = 1; return 1;
}
static int del_timer(S5SchedHandle h) { assert(h == 1 && timer_active); timer_active = 0; return 0; }
static int post_deferred(uint32_t ms, uint8_t prio, s5_sched_job_cb cb, void *ctx) {
    (void)ms; (void)prio;
    assert(njobs < 8);
    jobs[njobs].cb = cb; jobs[njobs].ctx = ctx; ++njobs; return 0;
}
static int run_jobs(unsigned max) {
    int ran = 0;
    while (njobs > 0 && max-- > 0u) {
        Job j = jobs[0];
        for (int i = 1; i < njobs; ++i) jobs[i - 1] = jobs[i];
        --njobs; j.cb(j.ctx); ++ran;
    }
    return ran;
}

/* ---- ui / heap / fs ---- */
static void toast(const char *s, uint16_t t) { (void)s; (void)t; ++toasts; }
static S5UiHandle add_l1_tab(const char *t, uint32_t fcc) { (void)t; assert(fcc == DIAG2_ID); return 1; }
static S5UiHandle reg_item(S5UiHandle p, const S5UiItemSpec *s) {
    assert(p == 1 && nitems < 8); items[nitems++] = *s; return nitems;
}
static void *hp_alloc(uint32_t size, uint32_t align) {
    assert(size == BUF_BYTES && align == 128u && !alloc_ptr);
    void *p = 0;
    assert(posix_memalign(&p, align, size) == 0);
    alloc_ptr = (uint8_t *)p; ++alloc_calls; memset(p, 0xCC, size); return p;
}
static void hp_free(void *p) { assert(p == alloc_ptr && p); ++free_calls; alloc_ptr = 0; free(p); }
static int fs_write_all(const char *path, const void *data, uint32_t len) {
    assert(strcmp(path, RAW_PATH) == 0 && len == BUF_BYTES && data);
    ++writes; write_ok = 1;
    const uint32_t *w = (const uint32_t *)data;
    written_first = w[0]; written_tag = w[5];
    return 0;
}

/* ---- firmware stub functions (replaces ARM calls only in host test) ---- */
static int mock_ret_init(void) {
    assert(init_calls >= 0);
    return 0;
}
static void mock_rec_init(uint32_t sf, uint32_t bd, uint32_t fm, uint32_t fi) {
    (void)mock_ret_init();
    assert(sf == 2u && bd == 0u && fm == 0u && fi == 0u);
    ++init_calls;
    volatile uint32_t *cfg = (volatile uint32_t *)(uintptr_t)VA_CFG_ACTIVE;
    cfg[0] = 2u; cfg[1] = 0u;
    volatile uint8_t *b = (volatile uint8_t *)(uintptr_t)VA_CFG_ACTIVE;
    b[0x18] = mock_flags_ok ? 1u : 0u;
    b[0x19] = mock_flags_ok ? 1u : 0u;
    b[0x1A] = 0u; b[0x1B] = 0u; b[0x1C] = 0u;
}
static uint32_t mock_rec_start(uint32_t base, uint32_t size, uint32_t page,
                               void (*cb)(uint32_t), uint32_t fm) {
    assert(base != 0u && size == BUF_BYTES && page == PAGE_SIZE && cb && fm == 0u);
    ++start_calls;
    mock_cb = cb;
    *(volatile uint32_t *)(uintptr_t)VA_HW_RUN_FLAG = 1u;
    *(volatile uint32_t *)(uintptr_t)VA_CB_SLOT = 0x12345679u;
    return 0u;
}
static void mock_rec_stop(uint32_t fm) {
    assert(fm == 0u);
    ++stop_calls;
    *(volatile uint32_t *)(uintptr_t)VA_HW_RUN_FLAG = 0u;
    *(volatile uint32_t *)(uintptr_t)VA_CB_SLOT = 0u;
    mock_cb = 0;
}

static void map_page(uintptr_t addr) {
    void *p = (void *)addr;
    assert(mmap(p, 4096, PROT_READ | PROT_WRITE,
                MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) == p);
}
static const S5SysSvc os_svc = {
    .struct_size = sizeof(S5SysSvc), .dcache_clean_inv = dcache_clean_inv,
    .yield_ms = yield_ms, .tick_ms = now_ms, .log_str = log_str, .log_is_enabled = gate,
    .log_flush = log_flush,
};
static const S5SchedSvc sched_svc = {
    .struct_size = sizeof(S5SchedSvc), .add_timer = add_timer, .del_timer = del_timer,
    .post_deferred = post_deferred,
};
static const S5UiSvc ui_svc = {
    .struct_size = sizeof(S5UiSvc), .add_l1_tab = add_l1_tab, .register_item = reg_item,
    .toast = toast,
};
static const S5HeapSvc heap_svc = {
    .struct_size = sizeof(S5HeapSvc), .alloc = hp_alloc, .free = hp_free,
};
static const S5FsSvc fs_svc = {
    .struct_size = sizeof(S5FsSvc), .write_all = fs_write_all,
};
static const void *query_service(uint32_t fourcc, uint32_t min_ver) {
    (void)min_ver;
    if (fourcc == S5_SVC_SYS) return &os_svc;
    if (fourcc == S5_SVC_SCHED) return &sched_svc;
    if (fourcc == S5_SVC_UI) return &ui_svc;
    if (fourcc == S5_SVC_HEAP) return &heap_svc;
    if (fourcc == S5_SVC_FS) return &fs_svc;
    return 0;
}

static void reset_mocks(void) {
    log_gate = 1; flushes = toasts = yield_calls = dcache_calls = 0;
    clock_ms = 1000u; init_calls = start_calls = stop_calls = 0;
    mock_flags_ok = 1; alloc_calls = free_calls = 0; alloc_ptr = 0;
    mock_cb = 0; writes = write_ok = 0; written_first = written_tag = 0;
    timer_active = 0; njobs = 0;
    memset(log_ring, 0, sizeof(log_ring));
    memset((void *)(uintptr_t)0x08A95000u, 0, 4096);
    memset((void *)(uintptr_t)0x08AB4000u, 0, 4096);
    memset((void *)(uintptr_t)0x090D8000u, 0, 4096);
    memset((void *)(uintptr_t)0x7C140000u, 0, 4096);
    memset((void *)(uintptr_t)0x08B4F000u, 0, 4096);
    memset((void *)(uintptr_t)0x0B393000u, 0, 4096);
    memset((void *)(uintptr_t)0x0B397000u, 0, 4096);
}

int main(void) {
    map_page(0x08B4F000u); map_page(0x08A95000u); map_page(0x08AB4000u);
    map_page(0x090D8000u); map_page(0x7C140000u); map_page(0x0B393000u);
    map_page(0x0B397000u);
    assert(sizeof(S5SysSvc) > offsetof(S5SysSvc, log_flush));
    S5PluginCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.abi_major = S5_PLUGIN_ABI_MAJOR; ctx.query_service = query_service;
    reset_mocks();
    assert(reg(&ctx) == 0);
    assert(nitems == 4 && items[0].kind == S5_UI_ACTION && items[1].kind == S5_UI_ACTION);
    /* Override only ARM target addresses with host stubs. */
    s_rec_init = mock_rec_init; s_rec_start = mock_rec_start; s_rec_stop = mock_rec_stop;

    /* 1. REC guard: no deferred job, no call. */
    *(uint8_t *)(uintptr_t)VA_REC_FLAG = 1u;
    action_capture(0);
    assert(s_state == ST_IDLE && njobs == 0 && start_calls == 0);
    *(uint8_t *)(uintptr_t)VA_REC_FLAG = 0u;

    /* 2. Log gate guard. */
    log_gate = 0;
    action_init(0);
    assert(s_state == ST_IDLE && njobs == 0 && init_calls == 0);
    log_gate = 1;

    /* 3. Init-only preflight. */
    action_init(0);
    assert(s_state == ST_INIT && njobs == 1);
    assert(run_jobs(1) == 1);
    assert(init_calls == 1 && stop_calls == 1 && alloc_calls == 0);
    assert(run_jobs(1) == 1);
    assert(s_state == ST_DONE && flushes == 1);
    assert(strstr(log_ring, "[A2] init ret=") != NULL);
    assert(strstr(log_ring, "[AIDIAG2] end") != NULL);
    s_state = ST_IDLE;

    /* 4. Full 2 s capture: callback sequence, buffer stats, raw dump. */
    reset_mocks();
    action_capture(0);
    assert(s_state == ST_START && njobs == 1);
    assert(run_jobs(1) == 1);
    assert(s_state == ST_RUN && init_calls == 1 && start_calls == 1 &&
           alloc_calls == 1 && free_calls == 0 && timer_active);
    for (uint32_t i = 0; i < 12u; ++i) mock_cb(0x1000u + i);
    assert(s_cb_count == 12u && s_cb_last == 0x100Bu);
    for (uint32_t i = 0; i < 8u; ++i) assert(s_cb_v[i] == 0x1000u + i);
    uint32_t *bufw = (uint32_t *)s_buf;
    bufw[0] = 0x12345678u; bufw[5] = 0xABCDEF01u;
    clock_ms += 2000u;
    timer_cb(0, clock_ms);
    assert(s_state == ST_STOP && njobs == 1);
    assert(run_jobs(1) == 1);
    assert(stop_calls == 1 && free_calls == 1 && alloc_ptr == 0);
    assert(!timer_active && writes == 1 && write_ok);
    assert(written_first == 0x12345678u && written_tag == 0xABCDEF01u);
    assert(s_nz_words == 2 && s_first_nz == 0 && s_last_nz == 5);
    assert(run_jobs(1) == 1);
    assert(s_state == ST_DONE && flushes == 1);
    assert(strstr(log_ring, "[A2] run reason=1 elapsed=2000 cb=12") != NULL);
    assert(strstr(log_ring, "nz_w=2 first=0 last=5") != NULL);
    assert(strstr(log_ring, "[AIDIAG2] end") != NULL);

    /* 5. Callback index cap: >8 callbacks must not overrun s_cb_v[8]. */
    s_state = ST_IDLE;
    action_capture(0); assert(run_jobs(1) == 1); assert(s_state == ST_RUN);
    for (uint32_t i = 0; i < 100u; ++i) mock_cb(0x2000u + i);
    assert(s_cb_count == 100u && s_cb_v[0] == 0x2000u && s_cb_v[7] == 0x2007u);
    clock_ms += 2000u; timer_cb(0, clock_ms); assert(run_jobs(1) == 1); assert(run_jobs(1) == 1);
    assert(s_state == ST_DONE && free_calls == 2);

    /* 6. Early cancel. */
    s_state = ST_IDLE;
    action_capture(0); assert(run_jobs(1) == 1); assert(s_state == ST_RUN);
    action_capture(0); assert(s_cancel == 1u);
    clock_ms += 100u; timer_cb(0, clock_ms); assert(s_state == ST_STOP && njobs == 1);
    assert(run_jobs(1) == 1); assert(run_jobs(1) == 1);
    assert(s_state == ST_DONE && strstr(log_ring, "[A2] run reason=2") != NULL);

    /* 7. Recording starts during capture: abort. */
    s_state = ST_IDLE;
    action_capture(0); assert(run_jobs(1) == 1); assert(s_state == ST_RUN);
    *(uint8_t *)(uintptr_t)VA_REC_FLAG = 1u;
    clock_ms += 100u; timer_cb(0, clock_ms); assert(s_state == ST_STOP && njobs == 1);
    *(uint8_t *)(uintptr_t)VA_REC_FLAG = 0u;
    assert(run_jobs(1) == 1); assert(run_jobs(1) == 1);
    assert(s_state == ST_DONE && strstr(log_ring, "[A2] run reason=3") != NULL);

    /* 8. Capture flags disabled: skip start, stop/cleanup, no raw write. */
    s_state = ST_IDLE; int prev_starts = start_calls, prev_writes = writes;
    mock_flags_ok = 0;
    action_capture(0); assert(run_jobs(1) == 1);
    assert(start_calls == prev_starts && writes == prev_writes);
    assert(s_state == ST_FLUSH || s_state == ST_DONE);
    assert(run_jobs(1) == 1);
    assert(s_state == ST_DONE && strstr(log_ring, "[A2] skip flags/") != NULL);
    assert(alloc_ptr == 0);

    /* 9. Deferred queue failure after add_timer error path: synchronous cleanup. */
    s_state = ST_IDLE; mock_flags_ok = 1;
    /* Keep service pointers valid; force add_timer failure is not injected here,
       so verify normal unload while running instead. */
    action_capture(0); assert(run_jobs(1) == 1); assert(s_state == ST_RUN && alloc_ptr);
    int prev_stops = stop_calls;
    deinit(&ctx, S5_DEINIT_UNLOAD);
    assert(stop_calls == prev_stops + 1 && alloc_ptr == 0 && !timer_active);
    assert(s_state == ST_IDLE && *(uint32_t *)(uintptr_t)VA_CB_SLOT == 0u);
    assert(*(uint32_t *)(uintptr_t)VA_HW_RUN_FLAG == 0u);

    /* 10. POWER_OFF teardown: stop without heap free (core owns reclamation). */
    reset_mocks();
    s_rec_init = mock_rec_init; s_rec_start = mock_rec_start; s_rec_stop = mock_rec_stop;
    action_capture(0); assert(run_jobs(1) == 1); assert(s_state == ST_RUN && alloc_ptr);
    int y0 = yield_calls;
    deinit(&ctx, S5_DEINIT_POWER_OFF);
    assert(stop_calls == 1 && free_calls == 0 && yield_calls == y0);
    assert(s_state == ST_IDLE && *(uint32_t *)(uintptr_t)VA_CB_SLOT == 0u);
    if (alloc_ptr) { free(alloc_ptr); alloc_ptr = 0; }

    printf("PASS: AIDIAG2 host mock (init guard/rec/log, 2s capture, callbacks, raw dump, cancel, REC abort, config skip, unload/POWER_OFF cleanup)\n");
    return 0;
}
