/* UI owns selection and transport. Only the single SDK task touches the card. */
#include "playback_session.h"
static PbTracker review_tracker;
static PbJob review;
static PbSession review_audio;
static PbView current_photo;
static unsigned review_enabled,review_edges,review_key,review_active,review_overlay;
static uint8_t review_header[20];
/* A posted but unscheduled task can outlive its request timeout. Do not
 * reuse the request slot until that task has actually returned from I/O. */
static uint32_t review_inflight;
static int review_idle(void){return !rec_flag()&&!(rec_state_word()&0xffffu);}
#ifdef S5_HOST_TEST
static unsigned review_mock_id;
static int (*review_post_mock)(void);
static int review_post(void){return review_post_mock&&review_post_mock();}
#elif defined(S5_PLG_FLAG_REBOOT_ONLY)
#include "common/s5_smp_pool.h"
static S5SmpPool review_pool;
static uint8_t review_stacks[2][16384] __attribute__((aligned(64)));
/* Reboot-only plugin. Keep the buffer alive even if a card call outlives
 * disconnect. The worker wipes the touched range before publishing. */
static uint8_t *review_temp;
static uint32_t review_request;
static void review_task(void *ctx,uint32_t lo,uint32_t hi,uint32_t worker){
    (void)ctx;(void)lo;(void)hi;(void)worker;
    pb_worker(&review,review_request,photo_fs,review_temp,98304u,review_idle,sys->tick_ms);
    __atomic_store_n(&review_inflight,0u,__ATOMIC_RELEASE);
}
/* s5_smp_pool_run joins and steals work on the caller. Dispatch just one
 * dormant SDK worker instead. Never fall back to executing on the UI task. */
static int review_post(void){
    S5SmpPool *p=&review_pool;
    if(!p->stacks_base)s5_smp_pool_init(p,review_stacks,sizeof review_stacks[0],220u);
    if(!p->state)s5_smp_pool_ensure_init(p,s5_prof_core_id());
    if(p->state!=1||!p->workers||!p->w_tcb[0]||p->active_mask||
       !s5_smp_tcb_is_dormant(p->w_tcb[0],1))return 0;
    if(!review_temp)review_temp=heap->alloc(98304u,128u);
    if(!review_temp)return 0;
    review_request=review.token;
    p->job_fn=review_task;p->job_ctx=0;p->job_total=p->job_chunk=1;
    p->next_unit=0;p->running=1;s5_dsb_sy();
    s5_rtos_sta_tsk_fn start=(s5_rtos_sta_tsk_fn)(uintptr_t)S5_FN_RTOS_STA_TSK;
    __atomic_store_n(&review_inflight,1u,__ATOMIC_RELEASE);
    if(start(p->w_tid[0],(uint32_t)(uintptr_t)&p->w_ctx[p->w_slot[0]])==0)return 1;
    __atomic_store_n(&review_inflight,0u,__ATOMIC_RELEASE);
    return 0;
}
#else
static int review_post(void){return 0;}
#endif
static void review_sample(uint32_t now){
    unsigned id=0;
    S5ScreenState state={0};
    if(review_enabled&&phase>=READY&&!closing&&!ui->is_open()&&review_idle()&&
       key->get_screen_state&&key->get_screen_state(&state)==S5_KEY_SCOPE_PLAYBACK){
#ifdef S5_HOST_TEST
        id=review_mock_id;
#else
        id=pb_detail_id((const volatile uint8_t *)(uintptr_t)S5_VA_OSD_FB0);
        if(id&&id!=pb_detail_id((const volatile uint8_t *)(uintptr_t)S5_VA_OSD_FB1))id=0;
#endif
    }
    unsigned gen=pb_observe(&review_tracker,id,state.screen_id,review_edges,now);
    current_photo=(PbView){gen,id/10000u,id%10000u,1,id!=0,gen!=0,review_idle(),peer>=0&&!closing,rec_flag()};
}
static int review_eligible(const void *ctx){
    (void)ctx;
    return pb_same(&review,current_photo)&&!pb_cancelled(&review)&&!ui->is_open()&&
           review_edges==review_tracker.edges&&review_idle();
}
static void review_reset(void){
    pb_cancel(&review);
    if(pb_state(&review)==PB_AUDIO)pb_publish(&review,PB_IDLE);
    current_photo.generation=0;
    pb_poll(&review,current_photo,sys->tick_ms());
    review_audio.listening=review.down=review_key=review_active=review_overlay=0;
    review_tracker.stable=review_tracker.id=review_enabled=0;

}
