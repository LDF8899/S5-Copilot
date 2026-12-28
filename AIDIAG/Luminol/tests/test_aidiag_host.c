/* Linux mock only: anonymous synthetic telemetry pages, no camera needed. */
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include <sys/mman.h>
#include "../plugins/aidiag.c"
static char ring[4096];
static int enabled = 1, flushes, busy;
static uint32_t clock_ms;
static int gate(void) { return enabled; }
static uint32_t now(void) { return clock_ms; }
static void line(const char *s) {
    assert(enabled && strlen(s)<256 && strlen(ring)+strlen(s)<sizeof(ring));
    strcat(ring,s);
}
static int flush(void) { assert(!rec_flag()); ++flushes; return busy ? -7 : 0; }
static void toast(const char *s, uint16_t t) { (void)s; (void)t; }
static int disarm(S5SchedHandle h) { assert(h==1); return 0; }
static S5SchedHandle arm(uint32_t ms, s5_sched_timer_cb cb, void *ctx) {
    assert(ms==100 && cb==poll && !ctx);
    return 1;
}
static int enqueue(uint32_t ms, uint8_t prio, s5_sched_job_cb cb, void *ctx) {
    assert(ms==0 && prio==S5_SCHED_PRIO_LOW && cb==flush_job && !ctx);
    return 0;
}
static void step(uint32_t delta) { clock_ms += delta; poll(0,clock_ms); }
static void page(uintptr_t addr) {
    void *p=(void *)addr;
    assert(mmap(p,4096,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0)==p);
}
int main(void) {
    page(0x08A94000); page(0x08AA6000); page(0x0B393000); page(0x0B397000);
    static const S5SysSvc os={.struct_size=sizeof(os),.tick_ms=now,.log_is_enabled=gate,.log_flush=flush,.log_str=line};
    static const S5SchedSvc jobs={.add_timer=arm,.del_timer=disarm,.post_deferred=enqueue};
    static const S5UiSvc screen={.toast=toast};
    sys=&os; sched=&jobs; ui=&screen;
    assert(reg(NULL)<0);
    clock_ms=UINT32_MAX-200;
    action(NULL);
    for (unsigned i=0; i<399; ++i) {
        uint16_t v=32767-(i&1);
        *(uint16_t*)0x08A94FDE=v; *(uint16_t*)0x08A94FE0=v;
        *(uint16_t*)0x08AA6DFE=v; *(uint16_t*)0x08AA6E00=v;
        step(100);
    }
    assert(count==40 && bins[39].changes[0]==9 && bins[39].top[0]==32767);
    step(100); step(2000); assert(state==QUEUED);
    *(uint8_t*)0x0B3939D8=1; flush_job(NULL);
    assert(state==WAIT && !flushes);
    *(uint8_t*)0x0B3939D8=0; step(2100);
    busy=1; flush_job(NULL); assert(state==WAIT && flushes==1);
    busy=0; step(2100); flush_job(NULL);
    assert(state==DONE && flushes==2 && strstr(ring,"[AIDIAG] end"));
    assert(!strstr(ring+1,"[AIDIAG] v1"));
    char b[2]={1,2};
    status(NULL,b,1); levels(NULL,b,1); assert(!b[0] && b[1]==2);
    action(NULL); step(100); enabled=0; step(100); assert(state==LOG_OFF);
    enabled=1; action(NULL); step(100); action(NULL); step(2200);
    assert(state==QUEUED); deinit(NULL,S5_DEINIT_POWER_OFF); flush_job(NULL);
    assert(state==IDLE && flushes==2);
    printf("PASS: 399 observations across clock wrap, %zu B of ring, recording restart, retry, log off, shutdown\n",strlen(ring));
}
