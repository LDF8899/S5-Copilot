/* Linux host replay of MC801 RAM. Uses no camera or firmware. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "../plugins/logprobe.c"

static int enabled = 1, flush_count;
static Dataset disk[2];
static unsigned writes;
static int bad_read;
static int exists(const char *p) { return disk[p[6]=='B'].magic!=0; }
static int read_data(const char *p,void *dst,uint32_t size,uint32_t *n){
    assert(size==sizeof current);
    if(!exists(p))return -1;
    memcpy(dst,&disk[p[6]=='B'],size);
    *n=size;
    if(bad_read)((uint8_t*)dst)[25]^=1;
    return 0;
}
static int write_data(const char *p,const void *src,uint32_t size){
    assert(!rec_flag() && size==sizeof current && enabled);
    memcpy(&disk[p[6]=='B'],src,size);
    ++writes;
    return 0;
}
static uint32_t clock_ms;
static char log_text[4096];
static s5_sched_job_cb job;
static uint32_t tick(void) { return clock_ms; }
static int logging(void) { return enabled; }
static void append(const char *line) {
    assert(strlen(line) < 256 && strlen(log_text) + strlen(line) < sizeof log_text);
    strcat(log_text, line);
}
static int flush(void) {
    assert(rec_flag() == 0);
    return ++flush_count == 1 ? -1 : 0;
}
static S5SchedHandle add(uint32_t ms, s5_sched_timer_cb cb, void *ctx) {
    assert(ms == 100 && cb == poll && !ctx);
    return 7;
}
static int cancel(S5SchedHandle h) { assert(h == 7); return 0; }
static int defer(uint32_t delay, uint8_t prio, s5_sched_job_cb cb, void *ctx) {
    assert(!delay && prio == S5_SCHED_PRIO_LOW && !ctx && !job);
    job = cb;
    return 0;
}
static void toast(const char *s, uint16_t ms) { (void)s; (void)ms; }
static void run(unsigned ticks) {
    while (ticks--) {
        clock_ms += 100;
        poll(NULL, clock_ms);
    }
}
static void dispatch(void) {
    assert(job);
    s5_sched_job_cb callback = job;
    job = NULL;
    callback(NULL);
}
static void map_ram(uintptr_t addr, size_t length) {
    assert(mmap((void *)addr, length, PROT_READ | PROT_WRITE,
                MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) == (void *)addr);
}
int main(void) {
    static const S5SysSvc system_api = {.struct_size=sizeof(S5SysSvc), .tick_ms=tick,
        .log_is_enabled=logging, .log_str=append, .log_flush=flush};
    static const S5SchedSvc scheduler = {.add_timer=add, .del_timer=cancel, .post_deferred=defer};
    static const S5UiSvc screen = {.toast=toast};
    static const S5FsSvc storage = {.read_all=read_data,.write_all=write_data,.file_exists=exists};
    fs=&storage;
    sys = &system_api;
    sched = &scheduler;
    ui = &screen;
    map_ram(0x08CC1000, 0x4000);
    map_ram(0x08AF8000, 4096);
    map_ram(0x0B393000, 4096);
    map_ram(0x08AB3000,4096);
    assert(first[SLOTS]==WORDS);
    for(unsigned k=0;k<SLOTS;k++){
        assert(first[k]<first[k+1] && offset[k]%4==0 && offset[k]>=0x3000);
        assert(offset[k]+4*(first[k+1]-first[k])<=0x4000);
    }
    volatile uint8_t *rec = (void *)0x0B3939D8u;
    enabled = 0;
    action(NULL);
    assert(state == LOG_OFF);
    enabled = 1;
    clock_ms = UINT32_MAX - 1500;
    action(NULL);
    for (unsigned i = 0; i < 4; ++i) {
        *(volatile uint8_t *)0x08CC1864u=10;
        *(volatile uint32_t *)0x08ab3160u=0x80001000u+(i%2);
        *(volatile uint32_t *)0x08ab3184u=0x10000u+(i%2);
        *(volatile uint32_t *)0x08ab33e4u=0xdeadbeefu;
        run(15);
        *rec = 1;
        run(52);
        assert(!job && !flush_count);
        *rec = 0;
        run(6);
        assert(count == i+1 && samples[i][STABLE].valid);
    }
    run(20);
    *rec = 1;
    dispatch();
    assert(!flush_count && state == WAIT);
    *rec = 0;
    run(20);
    dispatch();
    assert(state == WAIT && flush_count == 1);
    run(20);
    dispatch();
    assert(state == DONE && flush_count == 2);
    assert(strstr(log_text,"[LP4] begin") == log_text);
    assert(!strstr(log_text+1,"[LP4] begin"));
    fputs(log_text, stdout);
    assert(archived && writes==1 && disk[0].seq==1 && disk[0].rows==24);
    assert(samples[1][STABLE].data[1]==0x80001001u);
    assert(samples[2][LATE].data[8]==0x10000u);
    assert(samples[3][MID].data[67]==0xdeadbeefu);
    assert(samples[2][LATE].ms-samples[2][START].ms==4500);
    if(getenv("LP4_BINARY"))assert(fwrite(&current,1,sizeof current,stderr)==sizeof current);
    current.seq=0;assert(archive() && disk[1].seq==2);
    current.seq=0;bad_read=1;assert(!archive());bad_read=0;
    assert(disk[1].seq==2);
    disk[0].check^=1;
    current.seq=0;assert(archive() && disk[0].seq==3 && disk[1].seq==2);
    action(NULL);
    run(5);
    *rec = 1;
    run(2);
    *rec = 0;
    run(6);
    assert(!samples[0][STABLE].valid && samples[0][AFTER].valid);
    enabled = 0;
    run(1);
    assert(state == LOG_OFF && timer == S5_SCHED_INVALID_HANDLE);
    enabled = 1;
    action(NULL);
    run(3000);
    assert(state == WAIT);
    deinit(NULL, S5_DEINIT_POWER_OFF);
    assert(state == IDLE && flush_count == 2);
    return 0;
}
