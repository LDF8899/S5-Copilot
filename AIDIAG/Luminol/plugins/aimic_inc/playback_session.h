/* PB03: UI-side capture contract. No RTOS or microphone calls in key hooks.
 * Service an accepted hold in the UI tick; submit the SD task only after
 * exclusive audio ownership has been released and the clip has been sealed. */
#ifndef LUMI_PB_SESSION_H
#define LUMI_PB_SESSION_H
#include "playback.h"
typedef struct {
    PbJob *job;
    uint32_t token,clip_bytes;
    unsigned listening;
} PbSession;
enum { PB_NO_ACTION, PB_START_AUDIO, PB_ABORT_AUDIO, PB_POST_READ };
static int pb_audio_start(PbSession *s,PbJob *j,PbView v,unsigned token,unsigned audio_idle){
    if(!token||token!=j->token||pb_state(j)!=PB_PENDING||s->listening)return PB_NO_ACTION;
    if(!audio_idle||!pb_same(j,v)||pb_cancelled(j)){
        pb_cancel(j);pb_poll(j,v,j->started);return PB_NO_ACTION;
    }
    unsigned pending=PB_PENDING;
    if(!__atomic_compare_exchange_n(&j->state,&pending,PB_AUDIO,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return PB_NO_ACTION;
    s->job=j;s->token=token;s->clip_bytes=0;s->listening=1;
    return PB_START_AUDIO;
}
static int pb_audio_tick(PbSession *s,PbView v,uint32_t now,unsigned own_audio,
                         unsigned released,uint32_t bytes){
    if(!s->listening)return PB_NO_ACTION;
    PbJob *j=s->job;
    unsigned elapsed=now-j->started;
    if(j->token!=s->token||pb_state(j)!=PB_AUDIO||!pb_same(j,v)||pb_cancelled(j)||
       !own_audio||elapsed>12000u||bytes>1152000u||
       (released&&(bytes<16384u||bytes%512u))){
        s->listening=0;s->clip_bytes=0;
        if(j->token==s->token&&pb_state(j)==PB_AUDIO){pb_cancel(j);pb_publish(j,PB_IDLE);}
        return PB_ABORT_AUDIO;
    }
    if(!released)return PB_NO_ACTION;
    s->listening=0;s->clip_bytes=bytes;j->started=now;
    pb_publish(j,PB_PENDING);
    return PB_POST_READ;
}
/* PBR1 + token + selection generation + IMG2 body length + mono PCM length.
 * Payload = 40-byte metadata + thumbnail + PCM. Never append live CTX1. */
static int pb_header(PbSession *s,PbView v,uint32_t now,uint8_t out[20]){
    PbJob *j=s->job;
    if(!j||s->listening||!s->clip_bytes||s->token!=j->token||!pb_poll(j,v,now)||
       j->bytes<64||j->bytes>sizeof j->frame||u32p(j->frame+4)!=j->bytes-8||
       u32p(j->frame+40)!=v.folder*10000u+v.file||u32p(j->frame+44)!=1u)return 0;
    out[0]='P';out[1]='B';out[2]='R';out[3]='1';
    le32(out+4,s->token);le32(out+8,v.generation);
    le32(out+12,j->bytes-8);le32(out+16,s->clip_bytes);
    return 1;
}
static inline int pb_accept_answer(PbSession *s,PbView v,uint32_t now,const uint8_t *p,unsigned n){
    if(!s->job||n<13u||n>1036u||u32p(p)!=0x31414250u||u32p(p+4)!=s->token||
       u32p(p+8)!=s->job->selected.generation)return 0;
    return pb_reply(s->job,v,s->token,now);
}
#endif
