/* Playback review prototype. UI is sole producer. One independent worker owns
 * the SD handle, scratch buffer and IMG2 encoder until it acknowledges cancel.
 * Do not call pb_worker from s5_sched_tick, the Q hook, or any UI callback. */
#ifndef LUMI_PLAYBACK_H
#define LUMI_PLAYBACK_H
#include <stdint.h>
typedef struct {
    uint32_t generation,folder,file,slot;
    int single_raw,stable,card_idle,connected,recording;
} PbView;
enum {PB_IDLE,PB_PENDING,PB_READING,PB_READY,PB_FAILED,PB_WAIT_REPLY,PB_AUDIO};
typedef struct {
    PbView selected;
    uint32_t state,cancel,started,token;
    unsigned down,armed;
    unsigned bytes;
    uint8_t frame[48+12288];
} PbJob;
static void pb_clear_frame(PbJob *j){
    for(unsigned i=0;i<j->bytes;i++)((volatile uint8_t*)j->frame)[i]=0;
    j->bytes=0;
}
static unsigned pb_state(const PbJob *j){return __atomic_load_n(&j->state,__ATOMIC_ACQUIRE);}
static void pb_publish(PbJob *j,unsigned s){__atomic_store_n(&j->state,s,__ATOMIC_RELEASE);}
static int pb_valid(PbView v){
    return v.generation&&v.slot==1&&v.folder>=100&&v.folder<=999&&v.file&&v.file<=9999&&
        v.single_raw&&v.stable&&v.card_idle&&v.connected&&!v.recording;
}
static int pb_same(const PbJob *j,PbView v){
    return pb_valid(v)&&v.generation==j->selected.generation&&v.slot==j->selected.slot&&
        v.folder==j->selected.folder&&v.file==j->selected.file;
}
static int pb_cancelled(const PbJob *j){return __atomic_load_n(&j->cancel,__ATOMIC_ACQUIRE)!=0;}
static void pb_cancel(PbJob *j){
    j->armed=0;
    __atomic_store_n(&j->cancel,1u,__ATOMIC_RELEASE);
}
/* Return a nonzero token once per physical hold. A tap never starts I/O. */
static uint32_t pb_q(PbJob *j,PbView v,unsigned flags,uint32_t now){
    if(flags&S5_KEY_EV_RELEASE){j->down=j->armed=0;return 0;}
    if((flags&S5_KEY_EV_PRESS)&&!j->down){
        j->down=1;
        j->armed=pb_state(j)==PB_IDLE&&pb_valid(v);
        if(j->armed){j->selected=v;j->started=now;}
    }
    if(!j->armed)return 0;
    if(!pb_same(j,v)||now-j->started>2500u){j->armed=0;return 0;}
    if(!(flags&S5_KEY_EV_LONG_PRESS)||now-j->started<450u)return 0;
    j->armed=0;j->started=now;
    if(!++j->token)++j->token;
    __atomic_store_n(&j->cancel,0u,__ATOMIC_RELEASE);
    pb_publish(j,PB_PENDING);
    return j->token;
}
/* UI polls even while the worker is blocked. Never close another task's fd.
 * Return 1 only while the requested frame is still eligible to send. */
static int pb_poll(PbJob *j,PbView v,uint32_t now){
    unsigned s=pb_state(j);
    if(j->armed&&!pb_same(j,v))j->armed=0;
    if(s==PB_IDLE)return 0;
    if(s==PB_AUDIO){
        if(!pb_same(j,v)||now-j->started>12000u)pb_cancel(j);
        return 0;
    }
    if(!pb_same(j,v)||now-j->started>=(s==PB_WAIT_REPLY?60000u:5000u))pb_cancel(j);
    if(s==PB_PENDING&&pb_cancelled(j)){
        unsigned pending=PB_PENDING;
        __atomic_compare_exchange_n(&j->state,&pending,PB_IDLE,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
        return 0;
    }
    if(s==PB_FAILED||((s==PB_READY||s==PB_WAIT_REPLY)&&pb_cancelled(j))){
        pb_clear_frame(j);pb_publish(j,PB_IDLE);return 0;
    }
    return s==PB_READY&&!pb_cancelled(j);
}
static int pb_sent(PbJob *j,PbView v,uint32_t now){
    if(!pb_poll(j,v,now))return 0;
    pb_clear_frame(j);j->started=now;pb_publish(j,PB_WAIT_REPLY);return 1;
}
static int pb_reply(PbJob *j,PbView v,uint32_t token,uint32_t now){
    pb_poll(j,v,now);
    if(pb_state(j)!=PB_WAIT_REPLY||token!=j->token)return 0;
    pb_publish(j,PB_IDLE);return 1;
}
static int pb_worker_ok(PbJob *j,int (*idle)(void),uint32_t (*time_ms)(void)){
    return !pb_cancelled(j)&&time_ms()-j->started<5000u&&idle();
}
/* Only the verified S5 card 1 PANA/RW2 layout. No directory walk, guessing,
 * extension fallback, or use of an adjacent file. Caller supplies aligned 96 KiB. */
static inline void pb_worker(PbJob *j,uint32_t request,const S5FsSvc *fs,uint8_t *scratch,unsigned capacity,
                      int (*idle)(void),uint32_t (*time_ms)(void)){
    unsigned expected=PB_PENDING;
    if(!__atomic_compare_exchange_n(&j->state,&expected,PB_READING,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return;
    if(request!=j->token){pb_publish(j,PB_PENDING);return;}
    int ok=0;
    uint32_t fd=0,n=0,touched=0;
    static const char pattern[]="A:\\DCIM\\000_PANA\\PANA0000.RW2";
    char path[sizeof pattern];
    for(unsigned i=0;i<sizeof pattern;i++)((volatile char*)path)[i]=pattern[i];
    unsigned folder=j->selected.folder,file=j->selected.file;
    for(unsigned i=0;i<3;i++){path[10-i]=(char)('0'+folder%10);folder/=10;}
    for(unsigned i=0;i<4;i++){path[24-i]=(char)('0'+file%10);file/=10;}
    if(!fs||!fs->open||!fs->read||!fs->close||!scratch||capacity<98304u||
       ((uintptr_t)scratch&63u)||!idle||!time_ms||!pb_worker_ok(j,idle,time_ms))goto finish;
    if(fs->open(path,S5_FOPEN_READ,&fd))goto finish;
    while(n<98304u&&pb_worker_ok(j,idle,time_ms)){
        touched=n+8192u;
        uint32_t got=fs->read(fd,scratch+n,8192u);
        if(!got||got>8192u)break;
        n+=got;
        if(!pb_worker_ok(j,idle,time_ms)||n<8||u32p(scratch)!=0x00554949u)break;
        /* Stop at the first complete APP1 rather than always reading 96 KiB. */
        unsigned pos=field(scratch,n,u32p(scratch+4),46,7);
        if(pos&&pos<=n-6u){
            if(u32p(scratch+pos)!=0xe1ffd8ffu)break;
            unsigned len=256u*scratch[pos+4]+scratch[pos+5];
            if(len<24||len>98304u-pos-4u)break;
            if(len<=n-pos-4u){
                j->bytes=encode_photo(scratch,n,j->selected.folder*10000u+j->selected.file,
                                      j->frame,sizeof j->frame);
                ok=j->bytes!=0;
                break;
            }
        }
        if(got<8192u)break;
    }
    fs->close(fd);
    if(ok&&!pb_worker_ok(j,idle,time_ms))ok=0;
finish:
    for(unsigned i=0;i<touched;i++)((volatile uint8_t*)scratch)[i]=0;
    pb_publish(j,ok&&!pb_cancelled(j)?PB_READY:PB_FAILED);
}
#endif
