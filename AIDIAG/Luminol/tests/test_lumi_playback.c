/* Host-only isolation test. Reuse the actual AIMIC EXIF parser and mocks. */
#define main hostmic_main
#include "test_aimic_host.c"
#undef main
#include "../plugins/aimic_inc/playback_session.h"
#include <pthread.h>
#include <semaphore.h>
static sem_t entered,resume_io;
static _Alignas(64) uint8_t scratch[98304];
static pthread_t ui_thread;
static PbJob job;
static unsigned opens,closes,reads,block_io,can_read=1;
static unsigned fault_mode;
static int playback_eligible(const void *context){
    return pb_state(&job)==PB_AUDIO&&!pb_cancelled(&job)&&pb_same(&job,*(const PbView*)context);
}
static void setup_mock_audio(void){
    const uintptr_t pages[]={VA_HW_RUN_FLAG,VA_CB_SLOT,VA_REC_FLAG,VA_REC_STATE,VA_CFG_ACTIVE};
    for(unsigned i=0;i<sizeof pages/sizeof pages[0];i++){
        void *addr=(void*)(pages[i]&~(uintptr_t)4095);
        void *p=mmap(addr,4096,PROT_READ|PROT_WRITE,MAP_FIXED_NOREPLACE|MAP_ANONYMOUS|MAP_PRIVATE,-1,0);
        assert(p==addr||(p==MAP_FAILED&&errno==EEXIST));
    }
    static const S5SysSvc os={.struct_size=sizeof(os),.dcache_clean_inv=cache,.tick_ms=now,.log_str=logtext,.log_is_enabled=yes};
    static const S5UiSvc screen={.toast=notify,.set_hud_visible=vis,.is_open=no};
    static const S5HeapSvc memory={.alloc=get_mem,.free=release};
    static const S5KeySvc keys={.is_live_shooting_view=no};
    sys=&os;ui=&screen;heap=&memory;key=&keys;
    init_fn=init_mock;start_fn=start_mock;stop_fn=stop_mock;
}
static int pb_open(const char *p,uint32_t mode,uint32_t *fd){
    assert(!pthread_equal(pthread_self(),ui_thread));
    assert(!strcmp(p,"A:\\DCIM\\120_PANA\\PANA0950.RW2")&&mode==S5_FOPEN_READ);
    *fd=9;opens++;reads=0;return 0;
}
static uint32_t pb_read(uint32_t fd,void *dst,uint32_t n){
    assert(fd==9&&n==8192&&!pthread_equal(pthread_self(),ui_thread));
    if(!reads++&&block_io){sem_post(&entered);assert(!sem_wait(&resume_io));}
    memset(dst,0,n);
    if(reads==1){uint32_t used;picture_file("A:\\DCIM\\120_PANA\\PANA0950.RW2",dst,98304,&used);}
    uint8_t *b=dst;
    if(fault_mode==1)b[0]=0; /* not RAW */
    if(fault_mode==2)return 100; /* truncated */
    if(fault_mode==3)return n+1;
    if(fault_mode==4)can_read=0;
    if(fault_mode==5&&reads==1){b[36]=0x30;b[37]=0;} /* APP1 ends in block 2 */
    return n;
}
static void pb_close(uint32_t fd){assert(fd==9);closes++;}
static int idle(void){return can_read;}
static uint32_t worker_time(void){return job.started+20u;}
static void *worker(void *unused){
    const S5FsSvc fs={.open=pb_open,.read=pb_read,.close=pb_close};
    pb_worker(&job,unused?*(unsigned*)unused:job.token,&fs,scratch,sizeof scratch,idle,worker_time);
    return NULL;
}
static uint32_t hold(PbView v){
    pb_q(&job,v,S5_KEY_EV_RELEASE,0);
    assert(!pb_q(&job,v,S5_KEY_EV_PRESS,10));
    assert(!pb_q(&job,v,S5_KEY_EV_LONG_PRESS,459));
    uint32_t token=pb_q(&job,v,S5_KEY_EV_LONG_PRESS,460);
    assert(!pb_q(&job,v,S5_KEY_EV_LONG_PRESS,510));
    return token;
}
static pthread_t runtime_thread;
static uint32_t runtime_screen(S5ScreenState *s){s->screen_id=71;return S5_KEY_SCOPE_PLAYBACK;}
static void *runtime_read(void *unused){
    (void)unused;
    const S5FsSvc fs={.open=pb_open,.read=pb_read,.close=pb_close};
    pb_worker(&review,review.token,&fs,scratch,sizeof scratch,idle,now);
    return NULL;
}
static int runtime_post(void){
    assert(!owned&&!ring&&voice);
    return pthread_create(&runtime_thread,NULL,runtime_read,NULL)==0;
}
static int runtime_q(unsigned flags){
    S5KeyEvent k={.key_id=S5_KEY_ID_Q_MENU,.screen_mask=S5_KEY_SCOPE_PLAYBACK,.ev_flags=flags};
    return q_key(NULL,&k);
}
static void runtime_test(void){
    setup_mock_audio();
    static const S5KeySvc keys={.is_live_shooting_view=no,.get_screen_state=runtime_screen};
    static const S5NetSvc network={.get_status=status_ok,.tcp_send=send_bytes,.tcp_close=close_conn};
    key=&keys;net=&network;review_post_mock=runtime_post;
    enabled=1;peer=42;phase_set(HELLO);receive_n(10);
    assert(review_enabled&&phase==CHECK);confirm(NULL);step(10);
    assert(runtime_q(S5_KEY_EV_PRESS)==S5_KEY_PASS);
    assert(runtime_q(S5_KEY_EV_LONG_PRESS)==S5_KEY_PASS);
    assert(runtime_q(S5_KEY_EV_RELEASE)==S5_KEY_PASS&&!opens&&!owned);
    review_mock_id=1200950;
    step(100);step(100);step(100);
    assert(runtime_q(S5_KEY_EV_PRESS)==S5_KEY_CONSUME);
    step(100);assert(runtime_q(S5_KEY_EV_RELEASE)==S5_KEY_CONSUME);
    step(30);assert(stock_edges==2&&!opens&&!owned);
    for(int turn=0;turn<2;turn++){
        assert(runtime_q(S5_KEY_EV_PRESS)==S5_KEY_CONSUME);
        for(int k=0;k<5;k++)step(90);
        assert(runtime_q(S5_KEY_EV_LONG_PRESS)==S5_KEY_CONSUME);
        step(10);assert(phase==TALK&&owned);
        for(unsigned i=0;i<34;i++){feed(i);step(5);}
        assert(runtime_q(S5_KEY_EV_RELEASE)==S5_KEY_CONSUME);
        step(10);assert(phase==SEND&&!owned);
        assert(!pthread_join(runtime_thread,NULL));
        for(int k=0;k<10&&phase==SEND;k++)step(30);
        assert(phase==ACK);receive_n(4);assert(phase==WAIT_AI);
        if(turn){review_edges++;step(30);}
        receive_n(12);assert(phase==RECEIPT);step(30);
        assert(phase==READY&&!allocs&&overlay==!turn);
        if(!turn){assert(!strcmp(answer[0],"OK"));review_edges++;step(30);assert(!overlay);step(100);step(100);}
    }
    assert(opens==2&&closes==2);
    disconnect();
    fprintf(stderr,"PASS PB03 production Q, worker, PBR1, ASK2, ANS2, DONE and stale HUD rejection\n");
}
int main(int argc,char **argv){
    if(argc==2&&!strcmp(argv[1],"--osd")){
        static uint8_t frame[S5_OSD_FB_BYTES];
        while(fread(frame,1,sizeof frame,stdin)==sizeof frame)
            printf("%u\n",pb_detail_id(frame));
        return ferror(stdin)!=0;
    }
    ui_thread=pthread_self();
    if(argc==2&&!strcmp(argv[1],"--runtime")){runtime_test();return 0;}
    PbTracker tracker={0};
    unsigned start=UINT32_MAX-150u;
    assert(!pb_observe(&tracker,1200952,1,0,start));
    assert(!pb_observe(&tracker,1200952,1,0,start+100u));
    unsigned gen=pb_observe(&tracker,1200952,1,0,start+200u);assert(gen);
    assert(!pb_observe(&tracker,1200952,1,2,150)); /* away + back */
    assert(!pb_observe(&tracker,1200952,1,2,250));
    assert(pb_observe(&tracker,1200952,1,2,350)&&tracker.generation!=gen);
    assert(!pb_observe(&tracker,1200952,1,2,800)); /* stale heartbeat */
    assert(!pb_observe(&tracker,0,1,2,900));
    assert(!pb_observe(&tracker,1200952,1,2,1000));
    assert(!pb_observe(&tracker,1200952,2,2,1100));
    assert(!pb_observe(&tracker,1200952,2,2,1101));
    fprintf(stderr,"PASS stable frames, away/back, tick wrap, stale heartbeat, screen change\n");
    assert(!sem_init(&entered,0,0)&&!sem_init(&resume_io,0,0));
    PbView v={1,120,950,1,1,1,1,1,0},bad=v;
    if(argc==2&&!strcmp(argv[1],"--packet")){
        PbSession s={0};
        unsigned req=hold(v);
        assert(pb_audio_start(&s,&job,v,req,1)==PB_START_AUDIO);
        setup_mock_audio();held=1;
        assert(!begin()&&!owned); /* normal live entry still rejects playback */
        W(VA_CB_SLOT)=123;
        assert(!capture_begin(playback_eligible,&v)&&!allocs);
        W(VA_CB_SLOT)=0;
        assert(capture_begin(playback_eligible,&v)&&owned);
        for(unsigned i=0;i<34;i++){feed(i);clockms+=5;assert(drain());}
        assert(capture_seal(0)&&!owned&&!ring&&voice&&packets==32);
        assert(!ctx_total&&!hw_flag()&&!cb_slot());
        assert(pb_audio_tick(&s,v,650,1,1,packets*OUTPAGE)==PB_POST_READ);
        pthread_t thread;
        assert(!pthread_create(&thread,NULL,worker,NULL)&&!pthread_join(thread,NULL));
        uint8_t h[20],reply[14];
        assert(pb_header(&s,v,700,h));
        assert(fwrite(h,1,sizeof h,stdout)==sizeof h);
        assert(fwrite(job.frame+8,1,job.bytes-8,stdout)==job.bytes-8);
        assert(fwrite(voice,1,s.clip_bytes,stdout)==s.clip_bytes);
        data_free();assert(!allocs);
        fflush(stdout);
        assert(pb_sent(&job,v,710));
        assert(fread(reply,1,sizeof reply,stdin)==sizeof reply);
        assert(pb_accept_answer(&s,v,720,reply,sizeof reply)&&!memcmp(reply+12,"OK",2));
        assert(!pb_accept_answer(&s,v,721,reply,sizeof reply));
        return 0;
    }
    bad.single_raw=0;assert(!hold(bad)); /* video, grid, review, unknown */
    bad=v;bad.card_idle=0;assert(!hold(bad));
    bad=v;bad.recording=1;assert(!hold(bad));
    bad=v;bad.slot=2;assert(!hold(bad));
    bad=v;bad.stable=0;assert(!hold(bad));
    bad=v;bad.connected=0;assert(!hold(bad));
    assert(!opens);
    pthread_t t;
    unsigned old=hold(v);assert(old);
    assert(!pb_poll(&job,v,5460)&&pb_state(&job)==PB_IDLE);
    block_io=1;assert(hold(v));
    assert(!pthread_create(&t,NULL,worker,&old));assert(!pthread_join(t,NULL));
    assert(!opens&&pb_state(&job)==PB_PENDING);
    assert(!pthread_create(&t,NULL,worker,NULL));assert(!sem_wait(&entered));
    for(unsigned i=0;i<10000;i++)assert(!pb_poll(&job,v,600));
    assert(!pb_poll(&job,v,5460)&&pb_cancelled(&job));
    assert(!hold(v)&&pb_state(&job)==PB_READING);
    sem_post(&resume_io);assert(!pthread_join(t,NULL));
    assert(closes==1&&reads==1&&!pb_poll(&job,v,5600)&&pb_state(&job)==PB_IDLE);
    block_io=0;
    for(unsigned i=0;i<3;i++){
        unsigned token=hold(v);assert(token);
        assert(!pthread_create(&t,NULL,worker,NULL));assert(!pthread_join(t,NULL));
        assert(pb_poll(&job,v,700)&&reads==1&&u32p(job.frame+40)==1200950&&job.bytes==64);
        assert(!thumb[0]&&!photo_bytes);
        for(unsigned k=0;k<sizeof scratch;k++)assert(!scratch[k]);
        if(i==0){v.generation++;assert(!pb_poll(&job,v,710));continue;}
        assert(pb_sent(&job,v,720));
        assert(!pb_reply(&job,v,token-1,730));
        if(i==1)v.generation++;
        assert(pb_reply(&job,v,token,740)==(i==2));
        assert(!pb_reply(&job,v,token,750));
    }
    assert(hold(v));can_read=0;
    assert(!pthread_create(&t,NULL,worker,NULL));assert(!pthread_join(t,NULL));
    assert(!pb_poll(&job,v,700)&&opens==4&&closes==4);
    for(fault_mode=1;fault_mode<=5;fault_mode++){
        can_read=1;assert(hold(v));
        assert(!pthread_create(&t,NULL,worker,NULL));assert(!pthread_join(t,NULL));
        assert(opens==closes);
        for(unsigned k=0;k<sizeof scratch;k++)assert(!scratch[k]);
        if(fault_mode==5){
            assert(reads==2&&pb_sent(&job,v,700));
            assert(!pb_reply(&job,v,job.token,60700));
        }else assert(!pb_poll(&job,v,700));
        assert(pb_state(&job)==PB_IDLE&&!job.bytes);
        for(unsigned k=0;k<sizeof job.frame;k++)assert(!job.frame[k]);
    }
    puts("PASS adaptive 8/16 KiB, malformed RAW, short read, busy during I/O, stale worker, reply timeout");
    fault_mode=0;can_read=1;
    PbSession session={0};
    assert(!pb_audio_start(&session,&job,v,hold(v),0)&&pb_state(&job)==PB_IDLE);
    for(unsigned i=0;i<7;i++){
        unsigned token=hold(v),previous_opens=opens;
        assert(pb_audio_start(&session,&job,v,token,1)==PB_START_AUDIO);
        assert(!pb_audio_start(&session,&job,v,token,1));
        assert(!pthread_create(&t,NULL,worker,NULL));assert(!pthread_join(t,NULL));
        assert(opens==previous_opens);
        if(i==0)v.generation++;
        unsigned done=pb_audio_tick(&session,v,i==1?12461:650,i!=2,1,i==3?512:16384);
        if(i<4){assert(done==PB_ABORT_AUDIO&&pb_state(&job)==PB_IDLE);continue;}
        assert(done==PB_POST_READ);
        assert(!pthread_create(&t,NULL,worker,NULL));assert(!pthread_join(t,NULL));
        uint8_t head[20],answer[14]={'P','B','A','1'};
        assert(pb_header(&session,v,700,head)&&!memcmp(head,"PBR1",4));
        assert(u32p(head+4)==token&&u32p(head+8)==v.generation&&u32p(head+16)==16384);
        assert(pb_sent(&job,v,710));
        memcpy(answer+4,head+4,8);answer[12]='O';answer[13]='K';
        if(i==4)v.generation++;
        if(i==5)answer[8]^=1;
        assert(pb_accept_answer(&session,v,720,answer,sizeof answer)==(i==6));
        if(i==5)assert(!pb_poll(&job,v,60710));
        assert(!pb_accept_answer(&session,v,740,answer,sizeof answer));
        assert(pb_state(&job)==PB_IDLE);
    }
    puts("PASS PB03 audio ownership, release before SD, clip limits, photo/voice binding and stale answer rejection");
    sem_destroy(&entered);sem_destroy(&resume_io);
    puts("PASS Q 449/450 ms, non-UI RAW I/O, blocked SD, busy, timeout, navigation, stale reply, one-shot");
    return 0;
}
