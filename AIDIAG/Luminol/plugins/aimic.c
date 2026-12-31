/* S5 Assistant 3.5.0, MC801 only. Push-to-talk over an existing private AP.
 * The proven AIDIAG2 DMA layout uses 256 frames/page, four LE16 lanes.
 * Keep two pages behind the producer. Never transmit from a DMA buffer. */
#include <stddef.h>
#include "s5_plugin_abi.h"
#include "aimic_inc/lab_ap.h"
#include "s5_devlink.h"
#include "aimic_inc/playback_osd.h"
#define ID 0x3143494Du
#define PAGE 2048u
#define PAGES 512u
#define RING (PAGE*PAGES)
#define LIMIT 2250u /* 12 seconds at 48000 samples/s */
#define OUTPAGE 512u
#define PORT 53515u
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
/* Live exposure / lens / 144-zone brightness telemetry (MC801 V2.90). */
#define VA_ACT_AE           0x08B44746u /* +0 act_av, +4 act_tv, +6 act_sv (s16 Q8 APEX) */
#define VA_SL_AE            0x08B44272u /* +0 sl_tv, +8 sl_av, +0x12 out6, +0x36 sl_sv */
#define VA_ISO_BASE         0x08B44242u /* s16 absolute Sv at ISO 100 */
#define VA_USER_ISO         0x08CC4B6Au /* u8: 0 = Auto ISO */
#define VA_PHOTO_STYLE      0x08CC1864u /* u8 */
#define VA_FOCUS_DIST       0x08B46B54u /* u32 mm */
#define VA_LENS_MOUNTED     0x090C66D4u /* u8 */
#define VA_ZONE_PTR         0x08B44718u /* u32* -> live u32[144] 12x12 luminance */
#define VA_OSD_SCREEN_ID    0x0B392E98u /* u16: 0x1001 = LiveView */
#define VA_LIVE_FPS         0x08B44240u /* u16 (adjacent +2 is VA_ISO_BASE) */
/* Additional live shooting telemetry (MC801 V2.90, verified in 03_program). */
#define VA_EXP_PROG         0x090C694Cu /* u8: 0x10=A, 0x11=S, 0x12=M, else P/auto */
#define VA_METER_MODE       0x090C7144u /* u8: 0=spot 2=multi 3=highlight else center */
#define VA_SHOOT_SETTINGS   0x090C9408u /* active shooting/WB/focus block */
#define VA_WB_MODE          (VA_SHOOT_SETTINGS+0x4Bu)
#define VA_WB_SUB           (VA_SHOOT_SETTINGS+0x4Cu)
#define VA_FOCUS_MODE       (VA_SHOOT_SETTINGS+0x67u)
#define VA_FOCUS_FLAG       (VA_SHOOT_SETTINGS+0x62u)
#define VA_AF_AREA_MODE     (VA_SHOOT_SETTINGS+0x6Du)
#define VA_WB_SHIFT_AB      0x08B443E6u /* s8 applied WB shift A-B */
#define VA_WB_SHIFT_GM      0x08B443E7u /* s8 applied WB shift G-M */
#define VA_LENS_STRUCT      0x090C5D30u
#define VA_FOCAL_MM         (VA_LENS_STRUCT+0x9D0u) /* u16 mm */
#define VA_FOCAL_MIN_MM     (VA_LENS_STRUCT+0xA82u) /* u16 mm */
#define VA_FOCAL_MAX_MM     (VA_LENS_STRUCT+0xA80u) /* u16 mm */
#define VA_MAX_APERTURE_AV  (VA_LENS_STRUCT+0x994u) /* u16 wide-open Av */
#define VA_LENS_TABLE       0x08E21ED8u /* ptr table; +8 -> ROM; +0x07 lens name[60] */
#define VA_LIVE_ISO_NUM     0x08B446F8u /* u32 direct numeric ISO */
#define VA_LIVE_TV_CODE     0x08B44318u /* u32 encoded live shutter */
#define VA_AE_DEVIATION     0x08B44266u /* s16 1/256 EV target_bv-measured_bv */
#define VA_FN_EV_DECODE     0x064A4F34u /* int16_t f(0x090C9408): combined EV bias */
#define VA_AF_BOX_BASE      0x090C7A60u /* active AF box pixel rect + frame size */
#define VA_AF_FRAME_W       (VA_AF_BOX_BASE+0x00u) /* u32 */
#define VA_AF_FRAME_H       (VA_AF_BOX_BASE+0x04u) /* u32 */
#define VA_AF_BOX_X         (VA_AF_BOX_BASE+0x08u) /* u16 */
#define VA_AF_BOX_Y         (VA_AF_BOX_BASE+0x0Au) /* u16 */
#define VA_AF_BOX_W         (VA_AF_BOX_BASE+0x0Cu) /* u16 */
#define VA_AF_BOX_H         (VA_AF_BOX_BASE+0x0Eu) /* u16 */
#define VA_AF_STATUS        0x08B2638Cu /* u16 AF engine status bits */

typedef void     (*rec_init_fn)(uint32_t SampleFreq, uint32_t BitDepth,
                                uint32_t FilMode, uint32_t FadeIn);
typedef uint32_t (*rec_start_fn)(uint32_t base_adr, uint32_t buf_size,
                                 uint32_t page_size, void (*cb)(uint32_t),
                                 uint32_t FilMode);
typedef void     (*rec_stop_fn)(uint32_t FilMode);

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
static int rec_flag(void) {
    return *(volatile const uint8_t *)(uintptr_t)VA_REC_FLAG;
}
/* Host tests map the same pages and fill realistic values. */
static uint8_t hw_rd8(uint32_t addr) {
    return *(const volatile uint8_t *)(uintptr_t)addr;
}
static uint16_t hw_rd16(uint32_t addr) {
    return *(const volatile uint16_t *)(uintptr_t)addr;
}
static uint32_t hw_rd32(uint32_t addr) {
    return *(const volatile uint32_t *)(uintptr_t)addr;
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

static const S5SysSvc *sys;
static const S5SchedSvc *sched;
static const S5UiSvc *ui;
static const S5HeapSvc *heap;
static const S5NetSvc *net;
static const S5KeySvc *key;
static const void *(*lumi_query)(uint32_t,uint32_t);
static const LumiLabAp *ap_owner;
static unsigned ap_pending, ap_since;
static rec_init_fn init_fn;
static rec_start_fn start_fn;
static rec_stop_fn stop_fn;
static S5SchedHandle timer;
static S5UiHandle hud;
static int listener, peer;
static volatile unsigned count, irq_bad;
/* Some restarts may begin at a nonzero DMA page or signal a stale IRQ.
 * Learn the starting page once. Never resync over a gap in a live clip. */
static volatile unsigned first_page, irq_seen, streak, preview[3], bad_at, bad_off;
static uint8_t *ring, *voice;
static volatile int held, trigger, aborting;
static int owned, fault, closing, enabled, acked, listen_failed, want_ctx;
static int lumi_mode, monitor;
static uint32_t last_meter, auto_seq;
static volatile int tap_armed, tap_pending;
static volatile int q_down,replaying;
static uint32_t tap_at;
static uint32_t seen, last_page_ms;
static uint32_t started, since, progress, consumed, packets, sent, token, last_ping;
static uint8_t rx[10], header[12];
static uint8_t ctx_frame[1536];
static unsigned ctx_total, ctx_sent;
static unsigned rxn;
static int ping;
static char code[7];
enum {NONE, HELLO, CHECK, APPROVE, READY, TALK, SEND, ACK, WAIT_AI, RECEIPT,
      SPEECH_RX, SPEECH_FULL, PLAYING, SPEECH_NEXT, SPEECH_END};
/* Phone replies are plain text only. Bound both bytes and measured glyphs. */
#define LINES 5u
#define COLS 18u
#define MAX_TEXT (LINES*COLS*3u)
static char answer[LINES][COLS*3u+1u];
static uint8_t body[MAX_TEXT];
static unsigned ai, body_n, expected, line_count, error_text, overlay;
static uint32_t answer_at;
static unsigned phase;
static void emit(const char *s) { S5_SYS_LOG(sys,s); }
static void summary(void) {
    S5_SYS_LOG_BLOCK(sys, {
        char b[160];Text t={b,sizeof b};
        put(&t,"[AIMIC] ms=");num(&t,sys->tick_ms()-started);
        put(&t," pages=");num(&t,count);put(&t," kept=");num(&t,consumed);
        put(&t," gap=");num(&t,irq_bad);put(&t," irq=");num(&t,irq_seen);
        put(&t," off=");num(&t,preview[0]);put(&t,",");num(&t,preview[1]);put(&t,",");num(&t,preview[2]);
        put(&t," first=");num(&t,first_page);
        if(irq_bad){put(&t," bad=");num(&t,bad_at);put(&t,"/");num(&t,bad_off);}
        put(&t,"\n");sys->log_str(b);
    });
}
static void phase_set(unsigned p) {
    phase=p; since=sys->tick_ms(); if (!ping) rxn=0;
}
static void show(const char *s) { ui->toast(s,1800); }
/* Same MC801 preview mechanism as sfx.c. Borrow only an unmodified spare
 * slot 25. Never touch a user sound, and hold the allocation until unload.
 * Guard both the normal bank and the 2x bank, including a 2048-byte tail. */
#define SOUND25 (0x06E35100u+25u*32u)
#define PART_MAX 288000u
static volatile uint32_t *sound25=(volatile uint32_t *)(uintptr_t)SOUND25;
static void (*play_sound)(uint32_t,uint32_t);
static int32_t (*cancel_sound)(void);
static uint8_t *speaker, *spare;
static uint32_t play_len, queued_len, received, chunks, cooldown, play_start;
static int32_t read_aloud;
static int borrowed, stop_voice, cooling;
static int32_t get_read(void *ctx) {(void)ctx;return read_aloud;}
static void set_read(void *ctx,int32_t v) {
    (void)ctx;read_aloud=(v!=0);
    if(!v)stop_voice=1;
}
static int stock_slot(void) {
    return sound25[0]==25u && sound25[1]==0x06B9AE80u && sound25[2]==0 &&
           sound25[3]==0x06DEF500u && sound25[4]==0 && sound25[5]==0x4680u;
}
static void restore_sound(int cancel) {
    if(!borrowed)return;
    uint32_t va=(uint32_t)(uintptr_t)speaker;
    if(cancel){(void)cancel_sound();cooldown=sys->tick_ms();cooling=1;}
    /* Restore size before pointers. Don't overwrite a concurrent SFX change. */
    if(sound25[1]==va || sound25[3]==va) {
        if(sound25[5]==play_len)sound25[5]=0x4680u;
        if(sound25[1]==va)sound25[1]=0x06B9AE80u;
        if(sound25[3]==va)sound25[3]=0x06DEF500u;
        sys->dcache_clean(SOUND25,32u);
    }
    borrowed=0;
}
static int start_sound(void) {
    if(!speaker || !play_len || play_len>PART_MAX || !stock_slot() || hw_flag() ||
       cb_slot() || owned || rec_flag()) return 0;
    /* All bytes after this part are silent, including the alternative bank. */
    uint32_t until=(play_len<0x4680u?0x4680u:play_len)*2u+2048u;
    for(uint32_t i=play_len;i<until;i+=4)
        *(volatile uint32_t *)(void *)(speaker+i)=0;
    sys->dcache_clean((uint32_t)(uintptr_t)speaker,until);
    borrowed=1;
    sound25[1]=sound25[3]=(uint32_t)(uintptr_t)speaker;
    sound25[5]=play_len;
    sys->dcache_clean(SOUND25,32u);
    play_sound(25u,1u);
    return 1;
}
static void data_free(void) {
    if (owned) return;
    if (ring) heap->free(ring);
    if (voice) heap->free(voice);
    ring=voice=0;
}
/* IRQ cannot touch network, logging, allocator, filesystem, UI or the scheduler. */
static void page_ready(uint32_t addr) {
    if(irq_bad)return;
    uint32_t off=addr-(uint32_t)(uintptr_t)ring;
    uint32_t n=irq_seen++, i=count;
    if(n<3u)preview[n]=off;
    if(!i) {
        if(off>=RING || (off&(PAGE-1u)))streak=0;
        else {
            uint32_t page=off/PAGE;
            if(!streak || page!=((first_page+streak)&(PAGES-1u))) {
                first_page=page;streak=1;
            } else if(++streak==3u) {count=3;return;}
        }
        if(n<11u)return;
    } else if(off==((first_page+i)&(PAGES-1u))*PAGE) {
        count=i+1u;return;
    }
    bad_at=n;bad_off=off;irq_bad=1;
}
static int halt(void) {
    if (!owned) return 1;
    /* Never stop another owner if Panasonic has already taken the slot. */
    if (!cb_slot() || cb_slot()==(uint32_t)(uintptr_t)page_ready)
        stop_fn(0);
    if (hw_flag() || cb_slot()) {
        fault=1;
        emit("[AIMIC] stop not confirmed\n");
        return 0;
    }
    owned=0;
    return 1;
}
#include "aimic_inc/photo.h"
#include "aimic_inc/playback_runtime.h"
static void disconnect(void) {
    review_reset();
    clear_photo();vision=0;
    restore_sound(1);
    int old=peer;
    ai=overlay=body_n=expected=line_count=0;
    peer=-1; held=trigger=aborting=closing=ping=acked=want_ctx=0;
    q_down=lumi_mode=monitor=tap_armed=tap_pending=0;
    ctx_total=ctx_sent=0;
    phase_set(NONE);
    if (old>=0) net->tcp_close(old);
    halt(); data_free();
    ui->set_hud_visible(hud,0);
}
static int live(void) {
    return !ui->is_open() && key->is_live_shooting_view() && !rec_flag();
}
/* Keep hardware ownership checks independent of the screen policy. */
typedef int (*CaptureEligible)(const void *);
static int live_capture(const void *unused){(void)unused;return live();}
static int capture_begin(CaptureEligible eligible,const void *context) {
    if(borrowed || (cooling && sys->tick_ms()-cooldown<200u))return 0;
    cooling=0;
    if(spare){heap->free(spare);spare=0;}
    if (!eligible(context) || rec_flag() || hw_flag() || cb_slot() || fault || (rec_state_word()&0xffffu)) return 0;
    ring=heap->alloc(RING,128u);
    voice=heap->alloc(LIMIT*OUTPAGE,128u);
    if (!ring || !voice || ((uintptr_t)ring&127u)) return 0;
    sys->dcache_clean_inv((uint32_t)(uintptr_t)ring,RING);
    if (!held || !eligible(context) || rec_flag() || hw_flag() || cb_slot() || (rec_state_word()&0xffffu)) return 0;
    init_fn(2,0,0,0); owned=1;
    if (cfg_flags()!=0x101u || rec_flag() || !held || !eligible(context)) return 0;
    irq_bad=count=consumed=seen=0;
    first_page=irq_seen=streak=0;
    preview[0]=preview[1]=preview[2]=0;
    started=last_page_ms=sys->tick_ms();
    uint32_t rc=start_fn((uint32_t)(uintptr_t)ring,RING,PAGE,page_ready,0);
    if (rc || !hw_flag() || cb_slot()!=(uint32_t)(uintptr_t)page_ready) return 0;
    phase_set(TALK);
    ui->set_hud_visible(hud,1);
    emit("[AIMIC] capture\n");
    return 1;
}
static int begin(void){return capture_begin(live_capture,0);}
static int drain(void) {
    unsigned total=count;
    if (irq_bad || total-consumed>=PAGES-4u) return 0;
    unsigned end=total>2u?total-2u:0u;
    if (end>LIMIT) end=LIMIT;
    while(consumed<end) {
        uint8_t *src=ring+((first_page+consumed)&(PAGES-1u))*PAGE;
        int16_t *dst=(int16_t *)(void *)(voice+consumed*OUTPAGE);
        sys->dcache_clean_inv((uint32_t)(uintptr_t)src,PAGE);
        const int16_t *pcm=(const int16_t *)(const void *)src;
        for (unsigned i=0;i<256;++i)
            dst[i]=(int16_t)(((int32_t)pcm[i*4]+pcm[i*4+1])/2);
        if (count-consumed>=PAGES-2u || irq_bad) return 0;
        ++consumed;
    }
    return 1;
}
static void le32(uint8_t *p,uint32_t v) {
    for(unsigned i=0;i<4;i++) p[i]=(uint8_t)(v>>(8*i));
}
static void snum(Text *t,int32_t v) {
    if(v<0){put(t,"-");num(t,(uint32_t)(-v));}
    else num(t,(uint32_t)v);
}
static void hex16(Text *t,uint32_t v) {
    static const char hx[]="0123456789abcdef";
    char s[5];
    s[0]=hx[(v>>12)&15u];s[1]=hx[(v>>8)&15u];
    s[2]=hx[(v>>4)&15u];s[3]=hx[v&15u];s[4]=0;
    put(t,s);
}
/* V71. A separate, local-only session. The MC801 2.90 CCD_MON_OUT
 * writer at 067032C8 receives 08C4EA34 (06704DFE..06704E3A).
 * The debug formatter uses r6=base+D4 with NEGATIVE displacements.
 * Never invoke firmware formatters, follow pWriteBuffer or change DMA. */
#define VD_MON 0x08C4EA34u
#define VD_OSD 0x0B392000u
#define VD_BYTES 0x9000u /* OSD state pages through 0B39AFFF */
#define VD_ROWS 16u
typedef struct {
    uint32_t w,h,stride,y,c,fmt,bits,zip,cpu;
} VDPlane;
typedef struct {
    uint16_t ms10,id;
    uint8_t status,style;
    uint8_t mean[6];
    VDPlane plane;
} VDView;
static struct {
    volatile unsigned active,edges,keys;
    uint16_t *previous;
    int timer_id;
    unsigned result,queued,stopping,start,last,settle,scope,screen,ready;
    unsigned n,steps,attempts,entered,changes,qpress,qhold,qrelease,pb_seen;
    unsigned post_fails,count,hits[12],hist[8],track,flags,base_screen,base_osd;
    PbTracker tracker;
    unsigned pb_matches,pb_hold,pb_accepted,pb_changed;
    VDView rows[VD_ROWS];
} vd;
static void vd_plane(VDPlane *p){
    p->w=hw_rd32(VD_MON+0x6c);p->h=hw_rd32(VD_MON+0x70);
    p->stride=hw_rd32(VD_MON+0x74);
    p->y=hw_rd32(VD_MON+0x78);p->c=hw_rd32(VD_MON+0x7c);
    p->fmt=hw_rd32(VD_MON+0x80);p->bits=hw_rd32(VD_MON+0x84);
    p->zip=hw_rd32(VD_MON+0x88);p->cpu=hw_rd32(VD_MON+0x94);
}
/* Only two adjacent, aligned, uncompressed planes in the managed
 * image banks. Read the uncached alias, no invalidation or writes. */
static unsigned vd_layout(const VDPlane *p){
    if(p->w<64u||p->h<32u||p->w>4096u||p->h>3072u||p->w>p->stride||
       p->stride>8192u||(p->stride&15u)||(p->w&1u)||(p->h&1u)||
       p->zip||p->fmt>4u||(p->bits!=0u&&p->bits!=8u))return 0;
    uint32_t size=p->stride*p->h;
    if((p->y&31u)||(p->c&31u)||p->y<0x10000000u||p->c>=0x7f000000u||
       p->c<p->y||p->c-p->y<size||p->c-p->y>size+65536u)return 0;
    if(p->c+size>(p->y<0x40000000u?0x3ff00000u:0x7f000000u))return 0;
    return 1;
}
static uint32_t vd_alias(uint32_t phys){
#ifdef S5_HOST_TEST
    return phys;
#else
    return phys+0x80000000u;
#endif
}
static void vd_view(VDView *r,unsigned ms){
    r->ms10=(uint16_t)(ms/10u);r->style=hw_rd8(VA_PHOTO_STYLE);
    r->id=hw_rd16(VD_MON+12u);
    vd_plane(&r->plane);
    VDPlane *p=&r->plane;
    r->status=0;
    if(!vd_layout(p))return;
    /* Left/right small patches, upper half only so even 420 is in bounds.
     * Report byte-pair means without assuming Cb/Cr order or colorimetry. */
    unsigned sum[6]={0};
    for(unsigned j=0;j<4;j++)for(unsigned k=0;k<2;k++){
        unsigned off=(p->h*(5u+j)/20u)*p->stride+((p->w*(1u+2u*k)/4u)&~1u);
        for(unsigned i=0;i<8;i+=2u){
            sum[3*k]+=hw_rd8(vd_alias(p->y)+off+i);
            sum[3*k+1]+=hw_rd8(vd_alias(p->c)+off+i);
            sum[3*k+2]+=hw_rd8(vd_alias(p->c)+off+i+1u);
        }
    }
    VDPlane q;vd_plane(&q);
    if(hw_rd16(VD_MON+12u)!=r->id||p->w!=q.w||p->h!=q.h||p->stride!=q.stride||
       p->y!=q.y||p->c!=q.c||p->zip!=q.zip||p->fmt!=q.fmt||p->bits!=q.bits){
        r->status=2;return;
    }
    for(unsigned i=0;i<6;i++)r->mean[i]=(uint8_t)(sum[i]/16u);
    r->status=1;
}
/* Only retain possible OSD counters (0..9999), then intersect unit
 * transitions across settled left/right presses. Never log absolute
 * counter values, file names or arbitrary state bytes. */
static void vd_track(int delta){
    unsigned count=0;
    for(unsigned i=0;i<VD_BYTES/2u;i++){
        uint16_t old=delta?vd.previous[i]:0;
        if(old==0xffffu)continue;
        unsigned cur=hw_rd16(VD_OSD+2u*i);
        unsigned next=0xffffu;
        if(cur<=9999u){
            if(!delta)next=cur;
            else{
                int diff=(int)cur-(int)(old&0x3fffu);
                if(diff==delta && !(old&0x8000u))next=cur|0x4000u;
                if(diff==-delta && !(old&0x4000u))next=cur|0x8000u;
            }
        }
        vd.previous[i]=(uint16_t)next;
        if(next!=0xffffu){
            if(count<12u)vd.hits[count]=(i*2u)|((next>>15)&1u);
            count++;
        }
    }
    vd.count=count;
    if(delta && vd.steps<8u){
        vd.hist[vd.steps]=count;
        if(delta>0)vd.track|=1u<<vd.steps;
        vd.steps++;
    }
}
static int vd_keys(void *ctx,const S5KeyEvent *ev){
    (void)ctx;
    if(review_enabled&&(ev->screen_mask&S5_KEY_SCOPE_PLAYBACK)&&(ev->b0_trig&0x23u))review_edges++;
    if(!vd.active||vd.stopping||ui->is_open())return S5_KEY_PASS;
    if(ev->b0_trig&0x20u)vd.entered++;
    if((ev->screen_mask&S5_KEY_SCOPE_PLAYBACK)&&(ev->b0_trig&3u)){
        vd.keys=ev->b0_trig&3u;
        vd.edges++;
    }
    return S5_KEY_PASS;
}
static void vd_addr(Text *t,uint32_t a){hex16(t,a>>16);hex16(t,a);}
static void vd_field(Text *t,unsigned v){put(t," ");num(t,v);}
static void vd_report(void){
    S5_SYS_LOG_BLOCK(sys,{
        char line[232];Text t={line,sizeof line};
        put(&t,"[V71] begin lv=");num(&t,vd.n);put(&t," pb=");num(&t,vd.pb_seen);
        put(&t," gui=");hex16(&t,vd.base_screen);put(&t," osd=");hex16(&t,vd.base_osd);
        put(&t," play=");num(&t,vd.entered);put(&t," changes=");num(&t,vd.changes);
        put(&t," q=");num(&t,vd.qpress);vd_field(&t,vd.qhold);vd_field(&t,vd.qrelease);
        put(&t," audioBusy=");num(&t,vd.flags);put(&t,"\n");sys->log_str(line);
        t=(Text){line,sizeof line};
        put(&t,"[V71] RAW stable=");num(&t,vd.pb_matches);
        put(&t," changed=");num(&t,vd.pb_changed);
        put(&t," holdMatched=");num(&t,vd.pb_accepted);put(&t,"\n");sys->log_str(line);
        for(unsigned i=0;i<vd.n;i++){
            const VDView *r=&vd.rows[i];
            const VDPlane *p=&r->plane;
            t=(Text){line,sizeof line};put(&t,"[V71] L");
            vd_field(&t,r->ms10*10u);vd_field(&t,r->id);vd_field(&t,r->style);
            vd_field(&t,p->w);vd_field(&t,p->h);vd_field(&t,p->stride);
            vd_field(&t,p->fmt);vd_field(&t,p->bits);vd_field(&t,p->zip);
            put(&t," ");vd_addr(&t,p->y);put(&t," ");vd_addr(&t,p->c);
            put(&t," ");vd_addr(&t,p->cpu);vd_field(&t,r->status);
            if(r->status==1)for(unsigned j=0;j<6;j++)vd_field(&t,r->mean[j]);
            put(&t,"\n");sys->log_str(line);
        }
        t=(Text){line,sizeof line};put(&t,"[V71] P edges=");num(&t,vd.edges);
        put(&t," seq=");
        for(unsigned i=0;i<vd.steps;i++)put(&t,vd.track&(1u<<i)?"R":"L");
        put(&t," left=");
        for(unsigned i=0;i<vd.steps;i++)vd_field(&t,vd.hist[i]);
        put(&t,"\n");sys->log_str(line);
        t=(Text){line,sizeof line};put(&t,"[V71] candidates");
        if(vd.steps>=3u)for(unsigned i=0;i<vd.count&&i<12u;i++){
            put(&t,vd.hits[i]&1u?" -":" +");hex16(&t,vd.hits[i]&~1u);
        }
        put(&t,"\n[V71] end\n");sys->log_str(line);
    });
}
static void vd_end(unsigned result){
    vd.active=0;vd.result=result;
    if(vd.timer_id>=0){sched->del_timer(vd.timer_id);vd.timer_id=-1;}
    if(vd.previous){heap->free(vd.previous);vd.previous=0;}
}
static void vd_save(void *ctx){
    (void)ctx;
    if(!vd.active||!vd.queued)return;
    vd.queued=0;
    if(!S5_SYS_LOG_ENABLED(sys)){vd_end(2);return;}
    if(rec_flag()){vd.settle=sys->tick_ms();return;}
    if(!vd.attempts)vd_report();
    vd.attempts++;
    if(!s5_sys_log_flush(sys)){vd_end(1);return;}
    if(vd.attempts>=3u){vd_end(2);return;}
    vd.settle=sys->tick_ms();
}
static void vd_tick(void *ctx,uint32_t unused){
    (void)ctx;(void)unused;
    if(!vd.active||vd.queued)return;
    unsigned now=sys->tick_ms(),ms=now-vd.start;
    if(!S5_SYS_LOG_ENABLED(sys)){vd_end(2);return;}
    if(ms>=150000u&&!vd.stopping){vd.stopping=1;vd.settle=now;}
    if(rec_flag()){vd.settle=now;pb_observe(&vd.tracker,0,0,vd.edges,now);vd.pb_hold=vd.qhold;return;}
    if(vd.stopping){
        if(now-vd.settle<2000u)return;
        vd.queued=1;
        if(sched->post_deferred(0,S5_SCHED_PRIO_LOW,vd_save,0)!=0){
            vd.queued=0;vd.settle=now;
            if(++vd.post_fails>=3u)vd_end(2);
        }
        return;
    }
    if(ui->is_open()){pb_observe(&vd.tracker,0,0,vd.edges,now);vd.pb_hold=vd.qhold;return;}
    S5ScreenState s={0};
    unsigned scope=key->get_screen_state(&s);
    /* Diagnostic only. Require two buffers and a fresh sample after Q. */
    unsigned id=0;
    if(scope==S5_KEY_SCOPE_PLAYBACK&&(!vd.keys||vd.steps>=8u)){
        id=pb_detail_id((const volatile uint8_t *)(uintptr_t)S5_VA_OSD_FB0);
        if(id&&id!=pb_detail_id((const volatile uint8_t *)(uintptr_t)S5_VA_OSD_FB1))id=0;
    }
    unsigned was=vd.tracker.stable;
    unsigned stable=pb_observe(&vd.tracker,id,s.screen_id,vd.edges,now);
    if(was&&!stable)vd.pb_changed++;
    if(!was&&stable)vd.pb_matches++;
    if(vd.pb_hold!=vd.qhold){
        vd.pb_hold=vd.qhold;
        if(was&&stable&&!hw_flag()&&!cb_slot())vd.pb_accepted++;
    }
    if(scope!=vd.scope||vd.screen!=s.screen_id){
        vd.changes++;
        if(scope==S5_KEY_SCOPE_PLAYBACK)vd.settle=now;
        if(scope==S5_KEY_SCOPE_LIVEVIEW&&!vd.steps)vd.ready=0;
        vd.scope=scope;vd.screen=s.screen_id;
    }
    if(scope==S5_KEY_SCOPE_LIVEVIEW){
        if(vd.n<VD_ROWS&&(!vd.n||now-vd.last>=1400u)){
            vd_view(&vd.rows[vd.n++],ms);vd.last=now;
        }
        return;
    }
    if(scope!=S5_KEY_SCOPE_PLAYBACK||vd.steps>=8u)return;
    vd.pb_seen++;
    if(hw_flag())vd.flags|=1u;
    if(cb_slot())vd.flags|=2u;
    if(vd.keys&&vd.ready==1u){vd.ready=2u;vd.settle=now;}
    if(now-vd.settle<800u)return;
    if(!vd.ready&&!vd.steps){
        vd.base_screen=s.screen_id;vd.base_osd=hw_rd16(VA_OSD_SCREEN_ID);
        vd_track(0);vd.ready=1;vd.keys=0;
    }else if(vd.ready==2u){
        unsigned bits=vd.keys;vd.keys=0;vd.ready=1;
        if(bits==1u||bits==2u)vd_track(bits==1u?-1:1);
    }
}
static void vd_action(void *ctx){
    (void)ctx;
    if(vd.active){
        if(!vd.stopping){vd.stopping=1;vd.settle=sys->tick_ms();}
        show("正在结束，请等日志保存");return;
    }
    if(enabled||rec_flag()||owned||fault||borrowed){show("请先关闭接收和录像");return;}
    if(!S5_SYS_LOG_ENABLED(sys)){show("请先开启全局调试日志");return;}
    if(!key->get_screen_state||!sched->post_deferred||!sys->log_flush){
        show("诊断服务不可用");return;
    }
    vd.result=0;vd.stopping=vd.queued=vd.n=vd.steps=vd.attempts=vd.post_fails=0;
    vd.entered=vd.qpress=vd.qhold=vd.qrelease=vd.pb_seen=vd.changes=0;
    for(unsigned i=0;i<sizeof vd.tracker;i++)((volatile uint8_t*)&vd.tracker)[i]=0;
    vd.pb_matches=vd.pb_hold=vd.pb_accepted=vd.pb_changed=0;
    vd.scope=vd.screen=vd.ready=vd.last=vd.track=vd.count=vd.flags=0;
    vd.keys=vd.edges=vd.base_screen=vd.base_osd=0;
    vd.previous=heap->alloc(VD_BYTES,64u);
    if(!vd.previous){show("诊断内存不足");return;}
    vd.start=vd.settle=sys->tick_ms();
    vd.timer_id=sched->add_timer(100u,vd_tick,0);
    if(vd.timer_id<0){vd_end(2);show("定时器不可用");return;}
    vd.active=1;
    show("视觉诊断开始，请退出菜单");
}
static void vd_status(void *ctx,char *b,uint32_t n){
    (void)ctx;Text t={b,n};
    if(!vd.active&&!vd.result){put(&t,"未启动");return;}
    put(&t,vd.active?(vd.stopping?"保存中":"运行中"):vd.result==1?"已保存":"保存失败");
    put(&t," 取景");num(&t,vd.n);put(&t," 翻页");num(&t,vd.steps);
}

static int is_dram_ptr(uint32_t p) {
    if((p&3u)!=0u) return 0;
    /* Include the complete cache maintenance span, even near a bank end. */
    if(p>=0x06000000u && p<=0x3FF00000u-103u) return 1;
    if(p>=0x86000000u && p<=0xBFF00000u-103u) return 1;
    if(p>=0xC0000000u && p<=0xFFF00000u-103u) return 1;
    return 0;
}
static void put_lens_name(Text *t) {
    uint32_t rom=hw_rd32(VA_LENS_TABLE+8u);
    if(!is_dram_ptr(rom)) return;
#ifndef S5_HOST_TEST
    sys->dcache_clean_inv((rom+7u)&~31u,96u);
#endif
    char name[48];
    unsigned n=0;
    for(unsigned i=0;i<44u;i++) {
        uint8_t c=hw_rd8(rom+7u+i);
        if(!c) break;
        if(c<0x20u||c>0x7Eu||c=='"'||c=='\\') c=' ';
        name[n++]=(char)c;
    }
    while(n && name[n-1u]==' ') n--;
    unsigned s=0;
    while(s<n && name[s]==' ') s++;
    if(s<n) { name[n]=0; put(t,name+s); }
}
/* Append one CTX1 frame: tag[4] + LE32 payload length + compact JSON.
 * The 144-zone array is the camera's live 12x12 luminance evaluation; its
 * row-major landscape orientation was verified on a DC-S5. */
static void build_frame(int automatic) {
    uint8_t *body=ctx_frame+8;
    Text t={(char *)body,(uint32_t)(sizeof(ctx_frame)-8u)};
#ifndef S5_HOST_TEST
    /* AE/zone values are refreshed by other tasks; drop stale local lines. */
    sys->dcache_clean_inv(0x08B44100u,0x800u);
    sys->dcache_clean_inv(0x08B46B00u,0x80u);
    sys->dcache_clean_inv(0x08CC1800u,0x80u);
    sys->dcache_clean_inv(0x08CC4B00u,0x80u);
    sys->dcache_clean_inv(0x090C6600u,0x200u);
    sys->dcache_clean_inv(0x090C6940u,0x40u);
    sys->dcache_clean_inv(0x090C7100u,0x80u);
    sys->dcache_clean_inv(0x090C9400u,0x100u);
    sys->dcache_clean_inv(0x090C7A60u,0x20u);
    sys->dcache_clean_inv(0x08B26380u,0x20u);
    sys->dcache_clean_inv(0x08E21EC0u,0x40u);
    sys->dcache_clean_inv(0x0B392E80u,0x40u);
    sys->dcache_clean_inv(0x0B393980u,0x80u);
    sys->dcache_clean_inv(0x0B397580u,0x40u);
#endif
    int16_t av=(int16_t)hw_rd16(VA_ACT_AE+0u);
    int16_t tv=(int16_t)hw_rd16(VA_ACT_AE+4u);
    int16_t sv=(int16_t)hw_rd16(VA_ACT_AE+6u);
    int16_t stv=(int16_t)hw_rd16(VA_SL_AE+0u);
    int16_t sav=(int16_t)hw_rd16(VA_SL_AE+8u);
    int16_t ssv=(int16_t)hw_rd16(VA_SL_AE+0x36u);
    uint16_t out6=hw_rd16(VA_SL_AE+0x12u);
    int16_t ib=(int16_t)hw_rd16(VA_ISO_BASE);
    uint32_t zp=hw_rd32(VA_ZONE_PTR);
    const volatile uint32_t *z=0;
    if(zp && !(zp&3u) &&
       ((zp>=0x08000000u && zp<=0x0E000000u-576u)||(zp>=0x88000000u && zp<=0x90000000u-576u))) {
#ifndef S5_HOST_TEST
        sys->dcache_clean_inv(zp,576u);
#endif
        z=(const volatile uint32_t *)(uintptr_t)zp;
    }
    uint32_t af_fw=hw_rd32(VA_AF_FRAME_W), af_fh=hw_rd32(VA_AF_FRAME_H);
    uint32_t afx=0,afy=0,afw=0,afh=0;
    if(af_fw) {
        afx=((uint32_t)hw_rd16(VA_AF_BOX_X)<<8)/af_fw;
        afw=((uint32_t)hw_rd16(VA_AF_BOX_W)<<8)/af_fw;
    }
    if(af_fh) {
        afy=((uint32_t)hw_rd16(VA_AF_BOX_Y)<<8)/af_fh;
        afh=((uint32_t)hw_rd16(VA_AF_BOX_H)<<8)/af_fh;
    }
    ctx_frame[0]='C';ctx_frame[1]='T';ctx_frame[2]='X';ctx_frame[3]='1';
    put(&t,"{\"av\":");snum(&t,av);
    put(&t,",\"tv\":");snum(&t,tv);
    put(&t,",\"sv\":");snum(&t,sv);
    put(&t,",\"sav\":");snum(&t,sav);
    put(&t,",\"stv\":");snum(&t,stv);
    put(&t,",\"ssv\":");snum(&t,ssv);
    put(&t,",\"ib\":");snum(&t,ib);
    put(&t,",\"uiso\":");num(&t,hw_rd8(VA_USER_ISO));
    put(&t,",\"st\":");num(&t,hw_rd8(VA_PHOTO_STYLE));
    put(&t,",\"foc\":");num(&t,hw_rd32(VA_FOCUS_DIST));
    put(&t,",\"lens\":");num(&t,hw_rd8(VA_LENS_MOUNTED));
    put(&t,",\"vid\":");num(&t,hw_rd8(VA_VIDEO_FLAG));
    put(&t,",\"rec\":");num(&t,hw_rd8(VA_REC_FLAG));
    put(&t,",\"scr\":");num(&t,hw_rd16(VA_OSD_SCREEN_ID));
    put(&t,",\"fps\":");num(&t,hw_rd16(VA_LIVE_FPS));
    put(&t,",\"out6\":");num(&t,out6);
    put(&t,",\"prog\":");num(&t,hw_rd8(VA_EXP_PROG));
    put(&t,",\"mm\":");num(&t,hw_rd8(VA_METER_MODE));
    put(&t,",\"fm\":");num(&t,hw_rd8(VA_FOCUS_MODE));
    put(&t,",\"fmf\":");num(&t,hw_rd8(VA_FOCUS_FLAG));
    put(&t,",\"af\":");num(&t,hw_rd8(VA_AF_AREA_MODE));
    put(&t,",\"afx\":");num(&t,afx);
    put(&t,",\"afy\":");num(&t,afy);
    put(&t,",\"afw\":");num(&t,afw);
    put(&t,",\"afh\":");num(&t,afh);
    put(&t,",\"afst\":");num(&t,hw_rd16(VA_AF_STATUS));
    put(&t,",\"wm\":");num(&t,hw_rd8(VA_WB_MODE));
    put(&t,",\"ws\":");num(&t,hw_rd8(VA_WB_SUB));
    put(&t,",\"wba\":");snum(&t,(int8_t)hw_rd8(VA_WB_SHIFT_AB));
    put(&t,",\"wbg\":");snum(&t,(int8_t)hw_rd8(VA_WB_SHIFT_GM));
    put(&t,",\"focal\":");num(&t,hw_rd16(VA_FOCAL_MM));
    put(&t,",\"fmin\":");num(&t,hw_rd16(VA_FOCAL_MIN_MM));
    put(&t,",\"fmax\":");num(&t,hw_rd16(VA_FOCAL_MAX_MM));
    put(&t,",\"maxap\":");num(&t,hw_rd16(VA_MAX_APERTURE_AV));
    put(&t,",\"isox\":");num(&t,hw_rd32(VA_LIVE_ISO_NUM));
    put(&t,",\"tvx\":");num(&t,hw_rd32(VA_LIVE_TV_CODE));
    put(&t,",\"aedev\":");snum(&t,(int16_t)hw_rd16(VA_AE_DEVIATION));
#ifndef S5_HOST_TEST
    int16_t ev=((int16_t (*)(uint32_t))(uintptr_t)(VA_FN_EV_DECODE|1u))((uint32_t)VA_SHOOT_SETTINGS);
    put(&t,",\"ev\":");snum(&t,ev);
#else
    put(&t,",\"ev\":0");
#endif
    put(&t,",\"lensn\":\"");put_lens_name(&t);put(&t,"\"");
    if(automatic) {
        /* Paired local metering only: documented, fixed-width fields, no memory
         * scanning, no additional function calls or pointer chasing. */
        static const uint32_t fields[]={
            0x08CC1820u,0x08CC1828u,0x08CC182Au,0x08CC182Eu,
            0x08CC2038u,0x08CC5534u,0x08B26258u,0x08B443E2u,
            0x090C9412u,0x090C9414u,0x08CA9684u,0x090C9424u,
            0x08CC1830u,0x090C945Au,0x090C945Cu,0x090C945Eu
        };
        put(&t,",\"probe\":\"");
        for(unsigned i=0;i<sizeof(fields)/sizeof(fields[0]);i++)
            hex16(&t,hw_rd16(fields[i]));
        hex16(&t,hw_rd8(0x090C9460u));
        hex16(&t,hw_rd16(VA_AF_BOX_X));hex16(&t,hw_rd16(VA_AF_BOX_Y));
        hex16(&t,hw_rd16(VA_AF_BOX_W));hex16(&t,hw_rd16(VA_AF_BOX_H));
        hex16(&t,af_fw);hex16(&t,af_fh);
        put(&t,"\"");put(&t,",\"tick\":");num(&t,sys->tick_ms());
        put(&t,",\"seq\":");num(&t,auto_seq+1u);
    }
    put(&t,",\"z\":\"");
    if(z) for(unsigned i=0;i<144u;i++) {
        uint32_t v=z[i];
        if(v>0xFFFFu)v=0xFFFFu;
        hex16(&t,v);
    }
    put(&t,"\"}");
    if(t.left<=1u){ctx_total=ctx_sent=0;return;}
    if(automatic){ctx_frame[0]='D';ctx_frame[1]='I';ctx_frame[2]='A';}
    le32(ctx_frame+4,(uint32_t)((char *)t.p-(char *)body));
    ctx_total=(unsigned)((char *)t.p-(char *)ctx_frame);
    ctx_sent=0;
}
static void build_context(void){build_frame(0);}
/* Seal mono PCM before deciding whether to send live CTX1 or a playback image. */
static int capture_seal(int cancel) {
    int pressed=held;
    held=trigger=0;
    if (!halt()) { closing=1; show("停止异常，请关机"); return 0; }
    if (!cancel && !drain()) cancel=1;
    int short_clip=!cancel && consumed<32u;
    summary();
    heap->free(ring); ring=0;
    if (cancel || short_clip) {
        data_free(); phase_set(READY); ui->set_hud_visible(hud,0);
        show(irq_bad?(count?"音频丢页，本次已取消":"音频未同步，请重试"):
            short_clip?"录音过短，请稍后再松开":"录音已中断");
        emit(pressed?"[AIMIC] discarded held=1\n":"[AIMIC] discarded held=0\n"); return 0;
    }
    packets=consumed;
    return 1;
}
static void finish_talk(int cancel) {
    if(!capture_seal(cancel))return;
    header[0]='S';header[1]='5';header[2]='V';header[3]='1';
    le32(header+4,++token);le32(header+8,packets*OUTPAGE);
    ctx_total=ctx_sent=0;
    if(want_ctx) build_context();
    sent=0;phase_set(SEND);progress=since;
    emit("[AIMIC] sending\n");
}
/* A stock short press must not escape before the hold decision. Match the
 * MC801/2.90 uiTSK packet format in sdk/src/s5_key.c (key_remote_send).
 * Only run from tick, never recurse from the physical dispatch callback. */
#define Q_BIT 0x00002000u
#ifdef S5_HOST_TEST
static uint32_t q_latch[22];
static void stock_q_event(uint32_t *pkt);
#else
#define q_latch ((const volatile uint32_t *)(uintptr_t)0x08CA967Cu)
static void stock_q_event(uint32_t *pkt){
    ((void (*)(uint32_t,void *))(uintptr_t)0x06642D23u)(0u,pkt);
}
#endif
static void replay_q(void){
    uint32_t pkt[22];
    for(unsigned n=0;n<22;n++)pkt[n]=q_latch[n];
    if((pkt[0]&Q_BIT)||(review_key?!pb_same(&review,current_photo):!live())||closing||!enabled||phase!=READY)return;
    /* Preserve levels and switches, never replay other buttons/touch/dials. */
    for(unsigned j=0;j<3;j++)pkt[4*j+1]=pkt[4*j+2]=pkt[4*j+3]=0;
    pkt[19]=0;
    uint8_t *b=(uint8_t*)pkt;
    b[0x3f]=b[0x41]=b[0x42]=0;
    uint32_t up[22];
    for(unsigned n=0;n<22;n++)up[n]=pkt[n];
    pkt[0]|=Q_BIT;pkt[1]=Q_BIT;up[3]=Q_BIT;
    /* Never leave a synthetic key down across disconnects or unloading. */
    replaying=1;stock_q_event(pkt);stock_q_event(up);replaying=0;
    emit("[AIMIC] Q tap replay\n");
}
static int q_key(void *ctx,const S5KeyEvent *ev){
    (void)ctx;
    if(replaying || ev->key_id!=S5_KEY_ID_Q_MENU)return S5_KEY_PASS;
    unsigned flags=ev->ev_flags;
    if(vd.active){
        if(!vd.stopping&&(ev->screen_mask&S5_KEY_SCOPE_PLAYBACK)){
            if(flags&S5_KEY_EV_PRESS)vd.qpress++;
            if(flags&S5_KEY_EV_LONG_PRESS)vd.qhold++;
            if(flags&S5_KEY_EV_RELEASE)vd.qrelease++;
        }
        return S5_KEY_PASS;
    }
    if(review_key&&q_down){
        unsigned request=pb_q(&review,current_photo,flags,sys->tick_ms());
        if(request){trigger=review_active=1;tap_armed=0;}
        if(flags&S5_KEY_EV_RELEASE){
            held=q_down=0;
            if(tap_armed&&phase==READY&&!closing){tap_pending=1;tap_at=sys->tick_ms();}
            tap_armed=0;
            if(trigger){trigger=review_active=0;pb_cancel(&review);}
        }
        return S5_KEY_CONSUME;
    }
    if(!q_down&&(flags&S5_KEY_EV_PRESS)&&ev->screen_mask==S5_KEY_SCOPE_PLAYBACK&&
       enabled&&review_enabled&&phase==READY&&!closing&&pb_valid(current_photo)&&
       review_edges==review_tracker.edges&&pb_state(&review)==PB_IDLE&&
       !__atomic_load_n(&review_inflight,__ATOMIC_ACQUIRE)){
        review.token=token;
        pb_q(&review,current_photo,flags,sys->tick_ms());
        review_key=q_down=held=tap_armed=1;tap_pending=overlay=review_overlay=0;
        ui->set_hud_visible(hud,0);
        return S5_KEY_CONSUME;
    }
    if(flags&S5_KEY_EV_RELEASE){
        if(!q_down)return S5_KEY_PASS;
        q_down=0;held=0;
        if(tap_armed && !trigger && phase==READY && !closing &&
           (ev->screen_mask&S5_KEY_SCOPE_LIVEVIEW) && live()){
            tap_pending=1;tap_at=sys->tick_ms();
        }
        tap_armed=0;
        if(phase==READY)trigger=0;
        return S5_KEY_CONSUME;
    }
    if((flags&S5_KEY_EV_PRESS)&&phase==READY&&q_down&&!held)q_down=0;
    if(!q_down){
        if(!(flags&S5_KEY_EV_PRESS)||!(ev->screen_mask&S5_KEY_SCOPE_LIVEVIEW)||
           !enabled||closing||phase<READY||!live())return S5_KEY_PASS;
        if(phase>=SPEECH_RX)stop_voice=1;
        if(phase!=READY)return S5_KEY_PASS;
        if(overlay){overlay=0;ui->set_hud_visible(hud,0);}
        review_key=0;q_down=held=tap_armed=1;tap_pending=0;
    }
    if(!live()||phase!=READY||closing)tap_armed=0;
    if((flags&S5_KEY_EV_LONG_PRESS)&&tap_armed){
        tap_armed=0;trigger=1;
    }
    return S5_KEY_CONSUME;
}
static int movie(void *ctx,const S5KeyEvent *ev) {
    (void)ctx;(void)ev;
    if (!owned && !trigger) return S5_KEY_PASS;
    if(review_active&&phase==READY){pb_cancel(&review);review_active=0;}
    aborting=1; tap_armed=tap_pending=held=trigger=0;
    return S5_KEY_CONSUME;
}
static void accept_phone(void *ctx,int32_t lid,int32_t cid,uint32_t ip,uint16_t port) {
    (void)ctx;(void)ip;(void)port;
    if(!enabled || fault || phase!=NONE || lid!=listener || closing) {
        net->tcp_close(cid);return;
    }
    peer=cid;phase_set(HELLO);emit("[AIMIC] TCP accepted\n");
}
static int match4(const uint8_t *p,const char *s) {
    return p[0]==s[0]&&p[1]==s[1]&&p[2]==s[2]&&p[3]==s[3];
}
/* Accept printable ASCII and BMP text. Never pass malformed UTF-8 or embedded
 * terminators to the font engine, and never split a multibyte character. */
static int wrap_text(unsigned bytes) {
    unsigned off=0, chars=0, col=0, row=0;
    while(off<bytes) {
        uint8_t c=body[off];
        unsigned size=c<128u?1u:c<224u?2u:3u;
        if(c<32u || (c>=127u&&c<194u) || c>=240u || off+size>bytes) return 0;
        for(unsigned i=1;i<size;i++) if((body[off+i]&192u)!=128u)return 0;
        if((c==224u&&body[off+1]<160u)||(c==237u&&body[off+1]>=160u))return 0;
        if(chars && chars%COLS==0u) {row++;col=0;}
        if(row>=LINES)return 0;
        for(unsigned i=0;i<size;i++)answer[row][col++]=(char)body[off++];
        answer[row][col]=0;chars++;
    }
    line_count=row+1u;
    return chars!=0;
}
static uint32_t read_id(const uint8_t *b) {
    return b[0]|((uint32_t)b[1]<<8)|((uint32_t)b[2]<<16)|((uint32_t)b[3]<<24);
}
static void phone_event(void *ctx,int32_t cid,uint32_t ev,const uint8_t *p,uint32_t n) {
    (void)ctx;
    if (ev==S5_NET_EV_CLOSED && cid==listener && peer<0) {
        listen_failed=1;return;
    }
    if (cid!=peer || closing) return;
    if (ev==S5_NET_EV_CLOSED) { peer=-1;closing=1;return; }
    if (ev!=S5_NET_EV_DATA) return;
    while(n--) {
        if(phase==SPEECH_RX) {
            if(!speaker){closing=1;return;}
            if(!queued_len) {
                rx[rxn++]=*p++;
                if(rxn<10u)continue;
                rxn=0;
                queued_len=128u*(rx[8]+256u*rx[9]);
                if(!match4(rx,"VOX2") || read_id(rx+4)!=token || queued_len>PART_MAX ||
                   (queued_len && ++chunks>8u)) {closing=1;return;}
                if(!queued_len)phase_set(SPEECH_END);
            } else {
                if(!spare && borrowed){closing=1;return;}
                (spare?spare:speaker)[received++]=*p++;
                if(received==queued_len)phase_set(SPEECH_FULL);
            }
            continue;
        }
        if(phase==WAIT_AI && expected) {
            body[body_n++]=*p++;
            if(body_n==expected) {
                if(!wrap_text(expected)) {closing=1;return;}
                expected=body_n=0;
                phase_set(RECEIPT);
            }
            continue;
        }
        if(rxn>=sizeof(rx)){closing=1;return;}
        rx[rxn++]=*p++;
        if (phase==HELLO) {
            if (rxn<10) continue;
            review_enabled=match4(rx,"S5M6")||match4(rx,"S5L6");
#ifndef S5_HOST_TEST
            if(review_enabled&&!photo_fs){closing=1;return;}
#ifndef S5_PLG_FLAG_REBOOT_ONLY
            if(review_enabled){closing=1;return;}
#endif
#endif
            vision=match4(rx,"S5L5")||match4(rx,"S5M5");
            monitor=match4(rx,"S5L6")||match4(rx,"S5L5")||match4(rx,"S5L3")||match4(rx,"S5L4");
            lumi_mode=review_enabled||vision||monitor||match4(rx,"S5M4")||match4(rx,"S5M3");
            ai=lumi_mode||match4(rx,"S5Q2")||match4(rx,"S5Q3");
            if (!ai && !match4(rx,"S5AI") && !match4(rx,"S5A3")) {closing=1;return;}
            want_ctx=lumi_mode||match4(rx,"S5Q3")||match4(rx,"S5A3");
            for(unsigned j=0;j<6;j++) {
                if(rx[j+4]<'0'||rx[j+4]>'9') {closing=1;return;}
                code[j]=(char)rx[j+4];
            }
            code[6]=0;phase_set(CHECK);
        } else if(phase==WAIT_AI) {
            if(rxn<10u) continue;
            error_text=match4(rx,"ERR2");
            expected=rx[8]+256u*rx[9];
            if((!error_text&&!match4(rx,"ANS2")) || read_id(rx+4)!=token ||
               !expected || expected>MAX_TEXT) {closing=1;return;}
            rxn=body_n=0;
        } else if(rxn==4u) {
            if (ping && match4(rx,"PONG")) {ping=0;rxn=0;}
            else if (ai && phase==ACK && match4(rx,"ASK2") && !ping) {
                rxn=expected=body_n=0;phase_set(WAIT_AI);
            }
            else if (phase==ACK && !review_active && match4(rx,"OKAY")) {
                rxn=0;acked=1;
            } else {closing=1;return;}
        }
    }
}
/* A positive return is copied byte count, FULL is transient. */
static int tx(const void *data,uint32_t bytes) {
    int rc=net->tcp_send(peer,data,bytes);
    if (rc==S5_NET_ERR_FULL) return 0;
    if (rc!=(int)bytes) { closing=1;return 0; }
    return 1;
}
static int wifi(void) {
    S5NetStatus st;
    return net->get_status(&st)==0 && st.enabled && st.linux_ready && st.wifi_up &&
           st.ipv4_be==0x0136A8C0u;
}
static void off(void) {
    enabled=0;ap_pending=0;disconnect();
    if (listener>=0) net->tcp_unlisten(listener);
    listener=-1;
    if (timer>=0) sched->del_timer(timer);
    timer=-1;
    if(ap_owner){
        const LumiLabAp *ap=ap_owner;ap_owner=0;
        if(!rec_flag() && ap->release()<0)emit("[AIMIC] AP busy; check LUMIX Lab\n");
    }
}
static int open_listener(void){
    listener=net->tcp_listen(PORT,accept_phone,phone_event,0);
    if(listener<0){off();show("端口不可用");return 0;}
    ap_pending=0;
    show("请在手机上连接");
    return 1;
}
static void tick(void *ctx,uint32_t now) {
    (void)ctx;
    if (!enabled) return;
    /* Network callbacks can run later than the timestamp of this heartbeat. */
    now=sys->tick_ms();
    if(ap_pending){
        if(fault||rec_flag()||now-ap_since>=20000u){
            off();show("连接取消，请检查热点状态");return;
        }
        if(wifi())(void)open_listener();
        return;
    }
    if (listen_failed) {listener=-1;off();show("监听失败，请重新开启");return;}
    if (!wifi() || fault) {
        off();show(fault?"音频异常，请关机":"热点已断开");return;
    }
    if (closing || (phase==HELLO && now-since>5000u) ||
        ((phase==CHECK||phase==APPROVE) && now-since>60000u) ||
        (phase==SEND && now-progress>6000u) || (phase==ACK && now-since>8000u) ||
        (phase==WAIT_AI && now-since>70000u) || (phase==RECEIPT && now-since>5000u) ||
        (phase>=SPEECH_RX && now-since>32000u) ||
        (ping && now-last_ping>8000u)) {
        disconnect();emit("[AIMIC] disconnected\n");show("连接已断开");return;
    }
    if (phase==APPROVE && tx(ai?"RDY2":"RDY1",4)) {
        auto_seq=0;last_meter=now-32000u;
        phase_set(READY);last_ping=now;
        show("噜咪 · 长按 Q 说话，短按快捷菜单");
        emit(lumi_mode?(monitor?"[AIMIC] LUMI auto ready\n":"[AIMIC] LUMI manual ready\n"):"[AIMIC] ready\n");
    }
    if(review_enabled||pb_state(&review)!=PB_IDLE){
        review_sample(now);
        pb_poll(&review,current_photo,now);
        if(review_overlay&&!pb_same(&review,current_photo)){
            review_overlay=overlay=0;ui->set_hud_visible(hud,0);
        }
    }
    unsigned shot=__atomic_load_n(&photo_stage,__ATOMIC_ACQUIRE);
    if(shot==PHOTO_FAILED || (shot && (now-photo_since>=15000u || rec_flag()))){
        if(!rec_flag())show(shot==PHOTO_FAILED?"未找到可用的卡1缩略图":"预览超时");
        clear_photo();emit("[AIMIC] IMG2 unavailable\n");shot=0;
    }
    if (phase==READY) {
        if(shot==PHOTO_READY && !trigger && !q_down && !tap_pending && !held && !closing){
            if(tx(thumb,photo_bytes)){
                clear_photo();show("已发缩略图和参数，请在手机确认");
                emit("[AIMIC] IMG2 sent\n");
            }
            if(closing)return;
        }
        if(overlay && (now-answer_at>=22000u || rec_flag())) {
            overlay=0;ui->set_hud_visible(hud,0);
        }
        if(tap_pending){
            tap_pending=0;
            if(!held && !trigger && !q_down && now-tap_at<250u)replay_q();
            return;
        }
        if(q_down && !review_key && !live())tap_armed=held=trigger=0;
        if (trigger) {
            tap_pending=0;
            trigger=aborting=0;
            if(held)emit("[AIMIC] Q hold\n");
            if(held&&review_active){
                if(pb_audio_start(&review_audio,&review,current_photo,review.token,1)!=PB_START_AUDIO||
                   !capture_begin(review_eligible,0)){
                    halt();data_free();held=review_active=review_audio.listening=0;
                    pb_cancel(&review);pb_publish(&review,PB_IDLE);
                    show("音频忙或内存不足");
                }
            }else if (held && !begin()) {
                halt();data_free();held=0;
                show("音频忙或内存不足");emit("[AIMIC] start failed\n");
            }
        } else if (!ping && now-last_ping>4000u) {
            /* Best effort at an idle heartbeat only. No mic, SD I/O, HUD or ACK.
             * Never put an unsolicited frame between CTX1 and its audio. */
            if(monitor && now-last_meter>=32000u && !held && !tap_pending && !overlay &&
               !owned && !borrowed && !fault && live() && !hw_flag() && !cb_slot() &&
               !(rec_state_word()&0xffffu)) {
                last_meter=now;
                build_frame(1);
                if(ctx_total && tx(ctx_frame,ctx_total))++auto_seq;
                ctx_total=ctx_sent=0;
                if(closing)return;
            }
            if(tx("PING",4)){ping=1;last_ping=now;}
        }
    } else if (phase==TALK) {
        uint32_t elapsed=now-started;
        if (seen!=count) {seen=count;last_page_ms=now;}
        int cancel=aborting || (review_active?!review_eligible(0):!live()) || !hw_flag() ||
            cb_slot()!=(uint32_t)(uintptr_t)page_ready || now-last_page_ms>600u;
        aborting=0;
        if(review_active){
            if(!cancel&&held&&elapsed<12000u&&count<LIMIT+2u&&drain())return;
            int sealed=capture_seal(cancel||held);
            if(pb_audio_tick(&review_audio,current_photo,now,sealed,1,sealed?packets*OUTPAGE:0)==PB_POST_READ&&review_post()){
                token=review.token;sent=0;progress=now;phase_set(SEND);
            }else{
                pb_cancel(&review);review_active=0;data_free();phase_set(READY);ui->set_hud_visible(hud,0);
                if(sealed)show("预览超时");
            }
        }else if(cancel || !held || elapsed>=12000u || count>=LIMIT+2u) finish_talk(cancel);
        else if(!drain()) finish_talk(1);
    } else if (phase==SEND) {
        uint32_t len=packets*OUTPAGE;
        if(review_active){
            if(pb_cancelled(&review)||pb_state(&review)==PB_IDLE){
                if(sent){disconnect();return;}
                data_free();review_active=0;phase_set(READY);ui->set_hud_visible(hud,0);
                show("未找到可用的卡1缩略图");return;
            }
            if(pb_state(&review)!=PB_READY||ping)return;
            if(!pb_header(&review_audio,current_photo,now,review_header)){pb_cancel(&review);return;}
            unsigned prefix=20u+review.bytes-8u;
            for(unsigned i=0;i<4&&sent<prefix+len;i++){
                const uint8_t *src;unsigned n;
                if(sent<20){src=review_header+sent;n=20-sent;}
                else if(sent<prefix){src=review.frame+8+(sent-20);n=prefix-sent;}
                else{src=voice+(sent-prefix);n=len-(sent-prefix);}
                if(n>4096)n=4096;
                if(!tx(src,n))return;
                sent+=n;progress=now;
            }
            if(sent==prefix+len){
                if(!pb_sent(&review,current_photo,now)){disconnect();return;}
                phase_set(ACK);
            }
            return;
        }
        if (ctx_sent<ctx_total) {
            for(unsigned j=0;j<4 && ctx_sent<ctx_total;j++) {
                uint32_t b=ctx_total-ctx_sent;
                if(b>4096u) b=4096u;
                if(!tx(ctx_frame+ctx_sent,b)) return;
                ctx_sent+=b;progress=now;
            }
            if(ctx_sent<ctx_total) return;
        }
        if (!sent) {
            if (!tx(header,12u)) return;
            sent=12;progress=now;
        }
        for(unsigned j=0;j<4 && sent-12<len;j++) {
            uint32_t pos=sent-12,b=len-pos;
            if(b>4096u) b=4096u;
            if (!tx(voice+pos,b)) return;
            sent+=b;progress=now;
        }
        if (sent==12u+len) phase_set(ACK);
    } else if (phase==WAIT_AI || phase==RECEIPT) {
        data_free();
        int speak=!review_active && phase==RECEIPT && read_aloud && !error_text && live() && stock_slot() && !owned;
        if(speak && !speaker) speaker=heap->alloc(2u*PART_MAX+2048u,128u);
        speak=speak && speaker && !((uintptr_t)speaker&127u);
        if(speak && !spare){
            uint8_t *buf=heap->alloc(2u*PART_MAX+2048u,128u);
            if(buf && ((uintptr_t)buf&127u))heap->free(buf);
            else spare=buf;
        }
        if (phase==RECEIPT && tx(speak?"SAY2":"DONE",4)) {
            answer_at=last_ping=now;
            overlay=!review_active||pb_reply(&review,current_photo,token,now);
            review_overlay=review_active&&overlay;review_active=0;
            phase_set(speak?SPEECH_RX:READY);
            if(!overlay){ui->set_hud_visible(hud,0);return;}
            stop_voice=0;chunks=received=play_len=queued_len=0;
            if(!review_overlay && read_aloud && !error_text && !speak) show("朗读不可用，仅显示文字");
            ui->set_hud_visible(hud,1);emit(error_text?"[AIMIC] AI error\n":"[AIMIC] AI reply\n");
        }
    } else if(phase>=SPEECH_RX) {
        if(!live() || !read_aloud) stop_voice=1;
        /* Playback and network progress independently. Keep sfx.c's 120ms
         * DMA safety window. Do not swap or overwrite a borrowed bank. */
        if(borrowed && (stop_voice || now-play_start>=(play_len+95u)/96u+120u)){
            if(phase==SPEECH_RX && !stop_voice)emit("[AIMIC] speech waiting for data\n");
            restore_sound(stop_voice);
        }
        if(phase==SPEECH_FULL && !borrowed){
            if(spare){uint8_t *tmp=speaker;speaker=spare;spare=tmp;}
            play_len=queued_len;
            if(stop_voice || !start_sound()){stop_voice=1;phase_set(SPEECH_END);}
            else {
                play_start=sys->tick_ms();phase_set(SPEECH_NEXT);
                emit(spare?"[AIMIC] speaking buffered\n":"[AIMIC] speaking single\n");
            }
        }
        if(phase==SPEECH_NEXT && !stop_voice && (spare||!borrowed) && tx("NEXT",4)) {
            received=queued_len=0;phase_set(SPEECH_RX);
        } else if(!borrowed && (phase==SPEECH_END || (phase==SPEECH_NEXT&&stop_voice)) && tx("DONE",4)) {
            if(!chunks && !stop_voice) show("语音不可用，请查看手机");
            last_ping=answer_at=now;phase_set(READY);
        }
    } else if (phase==ACK && acked) {
        acked=0;data_free();phase_set(READY);last_ping=now;
        ui->set_hud_visible(hud,0);show("手机已收到录音");emit("[AIMIC] ACK\n");
    }
}
static void toggle(void *ctx) {
    (void)ctx;
    if(vd.active){show("请先结束视觉诊断");return;}
    if (enabled) {off();show("已关闭，Q 键已恢复");return;}
    if (fault) {show("请先关机");return;}
    if(rec_flag()){show("请先停止录像");return;}
    int ready=wifi();
    const LumiLabAp *ap=0;
    if(!ready){
        ap=lumi_query?lumi_query(LUMI_LAB_AP,1u):0;
        if(!ap||!ap->request||!ap->release){show("请手动开 LUMIX Lab 独立热点");return;}
    }
    listen_failed=0;
    timer=sched->add_timer(30u,tick,0);
    if(timer<0){show("定时器不可用");return;}
    if(!ready){
        int rc=ap->request();
        if(rc<0){
            sched->del_timer(timer);timer=-1;
            show(rc==S5_NET_ERR_BUSY?"热点忙，请关闭原厂无线":
                 rc==S5_NET_ERR_NO_DAEMON?"热点需要 NET 底座":"热点启动失败，请检查 LUMIX Lab");
            return;
        }
        if(rc==1)ap_owner=ap;
        ap_pending=1;ap_since=sys->tick_ms();
        show("热点启动中，请稍候");
    }
    enabled=1;
    if(ready)(void)open_listener();
}
static void confirm(void *ctx) {
    (void)ctx;
    if(phase==CHECK && !closing) phase_set(APPROVE);
    else show("请先核对手机配对码");
}
static void status(void *ctx,char *buf,uint32_t cap) {
    (void)ctx;
    Text t={buf,cap};
    if(fault) put(&t,"需关机");
    else if(!enabled) put(&t,"已关闭");
    else if(ap_pending) put(&t,"热点启动中");
    else if(phase==CHECK) {put(&t,"请核对 ");put(&t,code);}
    else if(phase==TALK) put(&t,"正在聆听");
    else if(phase==SEND || phase==ACK) put(&t,"发送中");
    else if(phase==WAIT_AI || phase==RECEIPT) put(&t,"等待 AI 回答");
    else if(phase==READY) put(&t,"已连接");
    else put(&t,"等待手机");
}
/* Lumi: only draw during the existing 100 ms HUD callback. RGBA8. */
#define LUMI_RED  0xEF263CFFu
#define LUMI_BLUE 0x0055B8FFu
#define LUMI_ICE  0x87D5FFFFu
#define LUMI_SNOW 0xFAF9F5FFu
#define LUMI_INK  0x10151DF5u
static void pill(int x,int y,int w,int h,int radius,uint32_t rgba) {
    ui->gfx_fill_rrect(x,y,w,h,radius,rgba);
}
static void orb(int x,int y,int r,uint32_t rgba) {
    pill(x-r,y-r,r*2,r*2,r,rgba);
}
static void lumi(int x,int y,unsigned frame,int reply) {
    static const int8_t drift[]={0,1,2,3,3,3,2,1,0,-1,-2,-3,-3,-3,-2,-1};
    static const uint8_t lips[]={3,6,4,2,5,3,7,2};
    int listening=phase==TALK;
    int thinking=!reply&&!listening;
    int caution=reply&&error_text;
    int speaking=reply&&borrowed&&!stop_voice;
    int blink=frame%37u==32u;
    int gaze=thinking?drift[frame%16u]:listening?-2:0;
    int wave=reply&&!caution&&frame<8u;
    y+=drift[(frame+8u)%16u];
    /* Shutter, porcelain shell, recessed lens and antireflection coating. */
    orb(x+18,y-24,9,0x171C26FFu);
    orb(x+19,y-26,7,LUMI_RED);
    pill(x+16,y-31,7,2,1,0xFF9992FFu);
    orb(x,y,31,0xBCC8D6FFu);
    orb(x,y-2,30,LUMI_SNOW);
    orb(x,y-1,26,0x28313FFFu);
    orb(x,y-1,24,0xC42034FFu);
    orb(x,y-1,23,0x090F1CFFu);
    pill(x-10,y-20,14,3,1,0x384673FFu);
    orb(x,y-28,2,LUMI_RED);
    for(int i=-1;i<=1;i+=2) {
        int cx=x+i*9+gaze,cy=y-4+(listening?i*2:0);
        if(wave&&!speaking){
            pill(cx-4,cy-2,8,3,1,LUMI_SNOW);
            orb(cx-4,cy+1,1,LUMI_SNOW);orb(cx+4,cy+1,1,LUMI_SNOW);
        }else if(blink) pill(cx-4,cy,8,2,1,LUMI_SNOW);
        else pill(cx-3,cy-5,6,10,3,caution?0xFFBD72FFu:LUMI_SNOW);
        pill(x+i*15-3,y+4,6,3,1,0xFF776CFFu);
    }
    if(thinking){
        for(unsigned i=0;i<3;i++)orb(x-6+(int)i*6,y+10,(frame/2u)%3u==i?2:1,LUMI_ICE);
    }else if(listening||caution)orb(x,y+9,2,LUMI_SNOW);
    else {
        int h=speaking?lips[frame%8u]:wave?6:3;
        pill(x-4,y+7,8,h,h/2,0xFF8275FFu);
    }
    int hy=y+(wave?-9+drift[(frame*3u)%16u]*2:listening?-4:15);
    orb(x-29,hy,8,0xCDD7E3FFu);orb(x-30,hy-1,7,LUMI_SNOW);
    orb(x+27,y+17,8,0xCDD7E3FFu);orb(x+27,y+15,7,LUMI_SNOW);
    if(listening){
        for(unsigned i=0;i<3;i++){
            int h=5+drift[(frame*2u+i*4u)%16u];
            pill(x-42+(int)i*5,y-23-h,3,2*h,1,LUMI_ICE);
        }
    }
}
static void render(void *ctx,int32_t w,int32_t h) {
    (void)ctx;
    int reply=(phase==READY||phase>=SPEECH_RX)&&overlay;
    int waiting=phase==WAIT_AI||phase==RECEIPT;
    if(!reply&&!waiting&&phase!=TALK&&phase!=SEND&&phase!=ACK)return;
    if(w<480||h<160||(reply&&(w<720||h<400))||rec_flag())return;
    uint32_t now=sys->tick_ms();
    unsigned elapsed=now-(reply?answer_at:phase==TALK?started:since);
    int width=reply?(w>=800?688:612):368;
    int height=reply?62+40*(int)line_count:68;
    int left=(w-width-92)/2+92,y=reply?h-height-68:review_active?225:54;
    int cy=y+(reply?42:34);
    /* Static text baseline: only the avatar and status indicators move. */
    pill(left-10,cy-7,26,14,7,LUMI_BLUE);
    pill(left,y,width,height,17,LUMI_BLUE);
    pill(left+2,y+2,width-4,height-4,15,LUMI_INK);
    lumi(left-53,cy,elapsed/100u,reply);
    if(reply){
        pill(left+20,y+18,6,21,3,error_text?0xFFAA56FFu:LUMI_RED);
        ui->gfx_draw_text(left+37,y+10,1,error_text?S5_UI_COL_AMBER:S5_UI_COL_WHITE,
                          error_text?"lumi助手  /  提示":"lumi助手");
        ui->gfx_draw_text(left+width-193,y+10,1,S5_UI_COL_WHITE,"Q 快捷菜单");
        for(unsigned k=0;k<line_count;k++)
            ui->gfx_draw_text(left+18,y+52+(int)k*40,1,S5_UI_COL_WHITE,answer[k]);
        return;
    }
    char b[60];Text t={b,sizeof b};
    unsigned progress_px;
    int offset=18;
    if(phase==TALK){
        if(elapsed>12000u)elapsed=12000u;
        orb(left+24,y+29,6,LUMI_RED);offset=42;
        put(&t,"正在聆听  ");num(&t,elapsed/1000u);put(&t," / 12 秒");
        progress_px=elapsed*332u/12000u;
    }else if(waiting){
        put(&t,"噜咪思考中  ");num(&t,elapsed/1000u);put(&t," 秒");
        progress_px=0;
    }else{
        put(&t,phase==SEND?"正在发送到手机":"等待手机确认");
        progress_px=sent*332u/(12u+packets*OUTPAGE);
        if(progress_px>332u)progress_px=332u;
    }
    ui->gfx_draw_text(left+offset,y+12,1,S5_UI_COL_WHITE,b);
    pill(left+18,y+55,332,4,2,0x354356FFu);
    if(waiting){
        int step=(int)((elapsed/100u)%32u);
        pill(left+18+(step<=16?step:32-step)*17,y+55,60,4,2,LUMI_ICE);
    }else if(progress_px) pill(left+18,y+55,(int)progress_px,4,1,phase==TALK?LUMI_RED:LUMI_ICE);
}
static int reg(const S5PluginCtx *ctx) {
    if (!ctx || ctx->abi_major!=S5_PLUGIN_ABI_MAJOR || !ctx->query_service) return -1;
    lumi_query=ctx->query_service;
    sys=ctx->query_service(S5_SVC_SYS,2);
    sched=ctx->query_service(S5_SVC_SCHED,1);
    ui=ctx->query_service(S5_SVC_UI,1);
    heap=ctx->query_service(S5_SVC_HEAP,1);
    key=ctx->query_service(S5_SVC_KEY,1);
    photo_fs=ctx->query_service(S5_SVC_FS,1);
#ifdef S5_HOST_TEST
    if(photo_fs&&(!photo_fs->dir_list||!photo_fs->read_all))photo_fs=0;
#else
    if(photo_fs&&(!photo_fs->open||!photo_fs->read||!photo_fs->close))photo_fs=0;
#endif
    net=ctx->query_service(S5_SVC_NET,1);
    if(!sys||!sched||!ui||!heap||!key||!net||!net->get_status||!net->tcp_listen||
       !net->tcp_unlisten||!net->tcp_send||!net->tcp_close||!key->register_hook||
       !key->is_live_shooting_view||!ui->is_open||!ui->toast||!ui->register_hud||
       !ui->set_hud_visible||!ui->gfx_fill_rrect||!ui->gfx_draw_text||!ui->register_item||
       !ui->add_l1_tab||!heap->alloc||!heap->free||!sys->dcache_clean_inv||
       !sys->tick_ms||!sched->add_timer||!sched->del_timer) return -2;
    if(!sys->dcache_clean || !sys->yield_ms)return -2;
    play_sound=(void (*)(uint32_t,uint32_t))(uintptr_t)0x06479B39u;
    cancel_sound=(int32_t (*)(void))(uintptr_t)0x064783DBu;
    init_fn=(rec_init_fn)(uintptr_t)(VA_REC_INIT_CALL|1u);
    start_fn=(rec_start_fn)(uintptr_t)(VA_REC_START_CALL|1u);
    stop_fn=(rec_stop_fn)(uintptr_t)(VA_REC_STOP_CALL|1u);
    timer=listener=peer=-1;
    S5UiHandle tab=ui->add_l1_tab("lumi助手",ID);
    static const S5UiItemSpec items[]={
        {.plugin_fourcc=ID,.item_id=1,.kind=S5_UI_ACTION,.label="开启或关闭助手与热点",.on_action=toggle},
        {.plugin_fourcc=ID,.item_id=2,.kind=S5_UI_INFO,.label="连接状态",.flags=S5_UI_FLAG_LIVE,.refresh_ms=250,.format_val=status},
        {.plugin_fourcc=ID,.item_id=3,.kind=S5_UI_ACTION,.label="配对码一致，允许连接",.on_action=confirm},
        {.plugin_fourcc=ID,.item_id=4,.kind=S5_UI_TOGGLE,.label="机身朗读回答",.flags=S5_UI_FLAG_HIGHLIGHT_ON,.get_val=get_read,.set_val=set_read},
        {.plugin_fourcc=ID,.item_id=5,.kind=S5_UI_ACTION,.label="照片点评 · 手机选图",.on_action=arm_photo},
        {.plugin_fourcc=ID,.item_id=6,.kind=S5_UI_ACTION,.label="视觉诊断 开始或结束",.on_action=vd_action},
        {.plugin_fourcc=ID,.item_id=7,.kind=S5_UI_INFO,.label="视觉状态",.flags=S5_UI_FLAG_LIVE,.refresh_ms=300,.format_val=vd_status}
    };
    if(tab<0)return -3;
    for(unsigned i=0;i<sizeof items/sizeof items[0];i++) if(ui->register_item(tab,&items[i])<0)return -4;
    static const S5UiHudSpec hs={.plugin_fourcc=ID,.name="lumi助手",.refresh_ms=100u,.on_render=render};
    hud=ui->register_hud(&hs);
    if(hud<0)return -5;
    ui->set_hud_visible(hud,0);
    static const S5KeyHookSpec lk={.plugin_fourcc=ID,.key_id=S5_KEY_ID_Q_MENU,
        .scope_mask=S5_KEY_SCOPE_ALL,.ev_mask=S5_KEY_EV_PRESS|S5_KEY_EV_RELEASE|S5_KEY_EV_LONG_PRESS|S5_KEY_EV_REPEAT,
        .priority=80,.long_press_ms=450,.on_key=q_key};
    static const S5KeyHookSpec mk={.plugin_fourcc=ID,.key_id=S5_KEY_ID_MOVIE,
        .scope_mask=S5_KEY_SCOPE_ALL,.ev_mask=S5_KEY_EV_PRESS,.priority=85,.on_key=movie};
    static const S5KeyHookSpec vk={.plugin_fourcc=ID,.key_id=S5_KEY_ID_ANY,
        .scope_mask=S5_KEY_SCOPE_ALL,.ev_mask=S5_KEY_EV_PRESS,.priority=88,.b0_mask=0x23u,.on_key=vd_keys};
    vd.timer_id=-1;
    if(key->register_hook(&lk)<0||key->register_hook(&mk)<0||key->register_hook(&vk)<0)return -6;
    return 0;
}
static void deinit(const S5PluginCtx *ctx,s5_deinit_reason_t why) {
    (void)ctx;
    if(vd.active){
        if(why==S5_DEINIT_POWER_OFF)vd.active=0;
        else vd_end(0);
    }
    if(why==S5_DEINIT_POWER_OFF){
        ap_owner=0;
    }
    off();
    if(speaker && why==S5_DEINIT_UNLOAD) {
        if(cooling && sys->tick_ms()-cooldown<200u) sys->yield_ms(200u);
        heap->free(speaker);
        if(spare)heap->free(spare);
    }
    speaker=spare=0;
    if(owned && cb_slot()==(uint32_t)(uintptr_t)page_ready) {
        stop_fn(0);
        if(cb_slot()==(uint32_t)(uintptr_t)page_ready)
            *(volatile uint32_t *)(uintptr_t)VA_CB_SLOT=0;
    }
}
static const S5PluginDesc desc={
    .magic=S5_PLUGIN_DESC_MAGIC,.abi_major=S5_PLUGIN_ABI_MAJOR,.name="lumi助手",
    #ifdef S5_PLG_FLAG_REBOOT_ONLY
    .flags=S5_PLG_FLAG_REBOOT_ONLY,
#endif
    .on_register=reg,.on_deinit=deinit
};
__attribute__((section(".text.s5_plugin_entry")))
const S5PluginDesc *s5_plugin_entry(void){return &desc;}
