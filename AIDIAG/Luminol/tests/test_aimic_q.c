/* Exercise the real SDK event classifier, not just synthetic LONG_PRESS callbacks.
 * The physical stock handler itself is NOT run here. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "../plugins/aimic.c"

static uint32_t clock_q=800;
static uint32_t nowq(void){return clock_q;}
static int liveq(void){return s5_is_live_shooting_view();}
static int closedq(void){return 0;}
static int edges;
static void stock_q_event(uint32_t *pkt){
    assert(replaying);
    assert(s5_key_dispatch_pkt(pkt)==0);
    assert(pkt[edges?3:1]==Q_BIT);
    ++edges;
}
static int input(uint32_t mask,unsigned edge,unsigned delta){
    uint32_t pkt[22]={0};
    s5_key_test_advance_ms(delta);clock_q+=delta;
    pkt[0]=edge==3?0:mask;
    if(edge)pkt[edge]=mask;
    int consumed=s5_key_dispatch_pkt(pkt);
    if(edge)assert(pkt[edge]==(consumed?0:mask));
    return consumed;
}
static char report[4096];
static int saved,freed,active_timer,log_ok=1;
static int logs_on(void){return log_ok;}
static void add_log(const char *m){
    assert(strlen(m)<256&&strlen(report)+strlen(m)<sizeof report);
    strcat(report,m);
}
static int save_log(void){++saved;return 0;}
static void toastq(const char *msg,uint16_t t){assert(msg&&t);}
static void *allocateq(uint32_t bytes,uint32_t a){return aligned_alloc(a,bytes);}
static void freeq(void *p){assert(p);free(p);freed++;}
static S5SchedHandle addq(uint32_t dt,s5_sched_timer_cb cb,void *ctx){
    assert(!active_timer&&dt==100&&cb==vd_tick&&!ctx);active_timer=1;return 7;
}
static int delq(S5SchedHandle h){assert(h==7&&active_timer);active_timer=0;return 0;}
static int postq(uint32_t delay,uint8_t prio,s5_sched_job_cb cb,void *ctx){
    assert(delay==0&&prio==S5_SCHED_PRIO_LOW&&cb==vd_save);
    cb(ctx);return 0;
}
static void pageq(unsigned addr,unsigned len){
    assert(mmap((void*)(uintptr_t)(addr&~4095u),len,PROT_READ|PROT_WRITE,
           MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0)!=MAP_FAILED);
}
static void pulse(unsigned ms){clock_q+=ms;vd_tick(0,0);}
static void vision_tests(void){
    const S5KeyHookSpec any={.plugin_fourcc=ID,.key_id=S5_KEY_ID_ANY,.scope_mask=S5_KEY_SCOPE_ALL,
        .ev_mask=S5_KEY_EV_PRESS,.priority=88,.b0_mask=0x23u,.on_key=vd_keys};
    assert(s5_key_register(&any)>=0);
    pageq(VD_OSD,4096);pageq(VD_OSD+8192u,VD_BYTES-8192u);
    pageq(S5_VA_OSD_FB0,S5_OSD_FB_BYTES+4096);
    pageq(S5_VA_OSD_FB1,S5_OSD_FB_BYTES+4096);
    pageq(VD_MON,4096);pageq(VA_PHOTO_STYLE,4096);pageq(VA_HW_RUN_FLAG,4096);pageq(VA_CB_SLOT,4096);
    VDPlane good={128,64,128,0x12000000,0x12002000,0,8,0,0};
    VDPlane bad=good;bad.y=0x7c140600u;assert(!vd_layout(&bad));
    bad=good;bad.c=good.y+64;assert(!vd_layout(&bad));
    bad=good;bad.zip=1;assert(!vd_layout(&bad));
    bad=good;bad.stride=0xffffffffu;assert(!vd_layout(&bad));
    bad=good;bad.y=0x3ffff000u;bad.c=0x40001000u;assert(!vd_layout(&bad));
    pageq(good.y,12288);
    for(unsigned i=0;i<12288u;i++)*(uint8_t*)(uintptr_t)(good.y+i)=(i<8192u?90u:(i&1u?200u:40u));
    enabled=0;phase=NONE;log_ok=0;vd_action(0);assert(!vd.active);log_ok=1;
    s5_key_test_set_screen(0x1001u,1,0,1,1,0,1);
    vd_action(0);assert(vd.active&&active_timer);
    assert(!input(Q_BIT,1,0)&&!input(Q_BIT,0,550)&&!input(Q_BIT,3,50)&&!trigger);
    pulse(100);assert(vd.n==1&&!vd.rows[0].status);
    memcpy((void*)(uintptr_t)(VD_MON+0x6cu),&good,32);
    for(int i=0;i<20;i++)pulse(1400);
    assert(vd.n==VD_ROWS&&vd.rows[1].status==1&&vd.rows[1].mean[0]==90&&vd.rows[1].mean[4]==40&&vd.rows[1].mean[5]==200);
    assert(!input(0x20,1,10)&&!input(0x20,3,10)&&vd.entered==1);
    s5_key_test_set_screen(0x3001,2,0,0,1,0,2);
    uint16_t *osd=(uint16_t*)(uintptr_t)VD_OSD;
    osd[7]=110;osd[8]=19;osd[9]=100;
    pulse(100);pulse(950);assert(vd.ready==1);
    for(unsigned j=0;j<6;j++){
        unsigned mask=(j==2||j==3||j==5)?2u:1u;
        assert(!input(mask,1,20)&&!input(mask,3,100));pulse(100);
        osd[7]+=mask==2?1:-1;osd[8]+=mask==2?-1:1;osd[9]++;
        pulse(900);assert(vd.steps==j+1);
    }
    assert(vd.count==2&&vd.edges==6&&vd.hits[0]==14&&vd.hits[1]==17);
    assert(!input(Q_BIT,1,10)&&!input(Q_BIT,0,550)&&!input(Q_BIT,3,30)&&!trigger);
    assert(vd.qpress==1&&vd.qhold==1&&vd.qrelease==1);
    vd_action(0);pulse(100);assert(saved==0);
    *(uint8_t*)(uintptr_t)VA_REC_FLAG=1;pulse(2200);assert(saved==0);
    *(uint8_t*)(uintptr_t)VA_REC_FLAG=0;pulse(2100);
    assert(!vd.active&&!active_timer&&saved==1&&freed==1&&vd.result==1);
    assert(strstr(report,"seq=LLRRLR")&&strstr(report,"+000e -0010")&&strstr(report,"[V71] end"));
    vd_action(0);pulse(150010);assert(vd.stopping);
    log_ok=0;pulse(2200);assert(!vd.active&&vd.result==2&&saved==1&&freed==2);
    printf("PASS V71 live bounds, 420 sample, playback LLRRLR, Q passthrough, delayed save & timeout (%zu bytes)\n",strlen(report));
}
int main(void){
    const S5KeySvc keys={.is_live_shooting_view=liveq,.get_screen_state=s5_key_get_screen_state};
    const S5UiSvc screen={.is_open=closedq,.toast=toastq};
    const S5SysSvc os={.tick_ms=nowq,.struct_size=sizeof os,.log_is_enabled=logs_on,.log_flush=save_log,.log_str=add_log};
    const S5HeapSvc heaps={.alloc=allocateq,.free=freeq};
    const S5SchedSvc tasks={.add_timer=addq,.del_timer=delq,.post_deferred=postq};
    sched=&tasks;heap=&heaps;
    sys=&os;ui=&screen;key=&keys;
    void *mem=mmap((void*)(uintptr_t)(VA_REC_FLAG&~4095u),4096,PROT_READ|PROT_WRITE,
                   MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
    assert(mem!=MAP_FAILED);
    s5_key_init();
    const S5KeyHookSpec spec={.plugin_fourcc=ID,.key_id=S5_KEY_ID_Q_MENU,
        .scope_mask=S5_KEY_SCOPE_ALL,.ev_mask=S5_KEY_EV_PRESS|S5_KEY_EV_RELEASE|S5_KEY_EV_LONG_PRESS|S5_KEY_EV_REPEAT,
        .priority=80,.long_press_ms=450,.on_key=q_key};
    assert(s5_key_register(&spec)>=0);
    s5_key_test_set_screen(0x1001u,1,0,1,1,0,1);
    assert(!input(Q_BIT,1,0)&&!input(Q_BIT,3,10));
    phase=READY;enabled=1;
    assert(!input(0x4000,1,0)&&!input(0x4000,3,50)); /* LVF */
    assert(input(Q_BIT,1,0)&&input(Q_BIT,3,120)&&tap_pending);
    tap_pending=0;replay_q();assert(edges==2&&!held&&!trigger&&!tap_pending);
    assert(input(Q_BIT,1,30)&&input(Q_BIT,2,449)&&!trigger);
    assert(input(Q_BIT,0,1)&&trigger&&held);
    trigger=0;phase=TALK;
    assert(input(Q_BIT,3,3000)&&!tap_pending&&!held&&edges==2);
    phase=READY;
    assert(input(Q_BIT,1,120));
    s5_key_test_set_screen(0x7000u,1,0,0,0,1,1);
    assert(input(Q_BIT,3,20)&&!tap_pending);
    assert(!input(Q_BIT,1,0)&&!input(Q_BIT,3,40));
    assert(!input(0x4000,1,0)&&!input(0x4000,3,30));
    vision_tests();
    puts("PASS SDK dispatch: unchanged LVF, unpaired Q, short Q replay, 449/450 ms, release and menu transition");
    return 0;
}
