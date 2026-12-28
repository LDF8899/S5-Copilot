/* S5 Assistant 3.5.0, MC801 only. Push-to-talk over an existing private AP.
 * The proven AIDIAG2 DMA layout uses 256 frames/page, four LE16 lanes.
 * Keep two pages behind the producer. Never transmit from a DMA buffer. */
#include <stddef.h>
#include "s5_plugin_abi.h"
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
static int field, sample_only, lumi_mode, monitor;
static uint32_t last_meter, auto_seq;
static volatile int tap_armed, tap_pending;
static uint32_t field_start, samples;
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
static void disconnect(void) {
    restore_sound(1);
    int old=peer;
    ai=overlay=body_n=expected=line_count=0;
    peer=-1; held=trigger=aborting=closing=ping=acked=want_ctx=0;
    field=sample_only=lumi_mode=monitor=tap_armed=tap_pending=0;
    ctx_total=ctx_sent=0;
    phase_set(NONE);
    if (old>=0) net->tcp_close(old);
    halt(); data_free();
    ui->set_hud_visible(hud,0);
}
static int live(void) {
    return !ui->is_open() && key->is_live_shooting_view() && !rec_flag();
}
static int begin(void) {
    if(borrowed || (cooling && sys->tick_ms()-cooldown<200u))return 0;
    cooling=0;
    if(spare){heap->free(spare);spare=0;}
    if (!live() || hw_flag() || cb_slot() || fault || (rec_state_word()&0xffffu)) return 0;
    ring=heap->alloc(RING,128u);
    voice=heap->alloc(LIMIT*OUTPAGE,128u);
    if (!ring || !voice || ((uintptr_t)ring&127u)) return 0;
    sys->dcache_clean_inv((uint32_t)(uintptr_t)ring,RING);
    if (!held || !live() || hw_flag() || cb_slot()) return 0;
    init_fn(2,0,0,0); owned=1;
    if (cfg_flags()!=0x101u || rec_flag() || !held) return 0;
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
    if(sample_only || automatic) {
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
        put(&t,",\"seq\":");num(&t,automatic?auto_seq+1u:samples+1u);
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
    else if(sample_only){ctx_frame[0]='S';ctx_frame[1]='M';ctx_frame[2]='P';}
    le32(ctx_frame+4,(uint32_t)((char *)t.p-(char *)body));
    ctx_total=(unsigned)((char *)t.p-(char *)ctx_frame);
    ctx_sent=0;
}
static void build_context(void){build_frame(0);}
static void finish_talk(int cancel) {
    int pressed=held;
    held=trigger=0;
    if (!halt()) { closing=1; show("停止异常，请关机"); return; }
    if (!cancel && !drain()) cancel=1;
    int short_clip=!cancel && consumed<32u;
    summary();
    heap->free(ring); ring=0;
    if (cancel || short_clip) {
        data_free(); phase_set(READY); ui->set_hud_visible(hud,0);
        show(irq_bad?(count?"音频丢页，本次已取消":"音频未同步，请重试"):
            short_clip?"录音过短，请稍后再松开":"录音已中断");
        emit(pressed?"[AIMIC] discarded held=1\n":"[AIMIC] discarded held=0\n"); return;
    }
    packets=consumed;
    header[0]='S';header[1]='5';header[2]='V';header[3]='1';
    le32(header+4,++token);le32(header+8,packets*OUTPAGE);
    ctx_total=ctx_sent=0;
    if(want_ctx) build_context();
    sent=0;phase_set(SEND);progress=since;
    emit("[AIMIC] sending\n");
}
static int lvf(void *ctx,const S5KeyEvent *ev) {
    (void)ctx;
    if (ev->ev_flags&S5_KEY_EV_RELEASE) {
        int was=held;
        if(field && tap_armed && was && !trigger && phase==READY)tap_pending=1;
        tap_armed=0;
        held=0;
        return was?S5_KEY_CONSUME:S5_KEY_PASS;
    }
    if (phase<READY) return S5_KEY_PASS;
    if (!(ev->screen_mask&S5_KEY_SCOPE_LIVEVIEW) || ui->is_open()) return S5_KEY_PASS;
    if(phase>=SPEECH_RX && (ev->ev_flags&S5_KEY_EV_PRESS))stop_voice=1;
    if (phase==READY && !closing && !rec_flag()) {
        if (ev->ev_flags&S5_KEY_EV_PRESS) {
            tap_armed=field && !overlay;
            held=1;
            if(overlay) {overlay=0;ui->set_hud_visible(hud,0);}
        }
        if (held && (ev->ev_flags&S5_KEY_EV_LONG_PRESS)) {tap_armed=0;trigger=1;}
    }
    return S5_KEY_CONSUME;
}
static int movie(void *ctx,const S5KeyEvent *ev) {
    (void)ctx;(void)ev;
    if (!owned && !trigger) return S5_KEY_PASS;
    aborting=1; held=trigger=0;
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
            monitor=match4(rx,"S5L3");
            lumi_mode=monitor||match4(rx,"S5M3");
            field=lumi_mode||match4(rx,"S5T3");
            ai=field||match4(rx,"S5Q2")||match4(rx,"S5Q3");
            if (!ai && !match4(rx,"S5AI") && !match4(rx,"S5A3")) {closing=1;return;}
            want_ctx=field||match4(rx,"S5Q3")||match4(rx,"S5A3");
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
            else if (ai && !sample_only && phase==ACK && match4(rx,"ASK2") && !ping) {
                rxn=expected=body_n=0;phase_set(WAIT_AI);
            }
            else if (phase==ACK && match4(rx,"OKAY")) {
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
    enabled=0;disconnect();
    if (listener>=0) net->tcp_unlisten(listener);
    listener=-1;
    if (timer>=0) sched->del_timer(timer);
    timer=-1;
}
static void tick(void *ctx,uint32_t now) {
    (void)ctx;
    if (!enabled) return;
    /* Network callbacks can run later than the timestamp of this heartbeat. */
    now=sys->tick_ms();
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
        field_start=now;samples=auto_seq=0;last_meter=now-32000u;
        phase_set(READY);last_ping=now;
        show(lumi_mode?"噜咪 · 短按测光，长按说话":field?"短按 LVF 采样，长按说话":"已连接，长按 LVF 说话");
        emit(lumi_mode?(monitor?"[AIMIC] LUMI auto ready\n":"[AIMIC] LUMI manual ready\n"):field?"[AIMIC] LUMI field ready\n":"[AIMIC] ready\n");
    }
    if (phase==READY) {
        if(overlay && (now-answer_at>=22000u || rec_flag())) {
            overlay=0;ui->set_hud_visible(hud,0);
        }
        if(tap_pending && !held && !trigger){
            tap_pending=0;
            if(!field || !live() || owned || hw_flag() || cb_slot() || fault)return;
            if(!lumi_mode && (samples>=96u || now-field_start>=1200000u)){show("采样结束，请重新连接");return;}
            sample_only=1;build_context();
            if(!ctx_total){sample_only=0;show("采样数据过长");return;}
            phase_set(SEND);progress=now;return;
        }
        if (trigger) {
            tap_pending=0;
            trigger=aborting=0;
            if (held && !begin()) {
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
        int cancel=aborting || !live() || !hw_flag() ||
            cb_slot()!=(uint32_t)(uintptr_t)page_ready || now-last_page_ms>600u;
        aborting=0;
        if(cancel || !held || elapsed>=12000u || count>=LIMIT+2u) finish_talk(cancel);
        else if(!drain()) finish_talk(1);
    } else if (phase==SEND) {
        uint32_t len=packets*OUTPAGE;
        if (ctx_sent<ctx_total) {
            for(unsigned j=0;j<4 && ctx_sent<ctx_total;j++) {
                uint32_t b=ctx_total-ctx_sent;
                if(b>4096u) b=4096u;
                if(!tx(ctx_frame+ctx_sent,b)) return;
                ctx_sent+=b;progress=now;
            }
            if(ctx_sent<ctx_total) return;
        }
        if(sample_only){phase_set(ACK);return;}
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
        int speak=phase==RECEIPT && read_aloud && !error_text && live() && stock_slot() && !owned;
        if(speak && !speaker) speaker=heap->alloc(2u*PART_MAX+2048u,128u);
        speak=speak && speaker && !((uintptr_t)speaker&127u);
        if(speak && !spare){
            uint8_t *buf=heap->alloc(2u*PART_MAX+2048u,128u);
            if(buf && ((uintptr_t)buf&127u))heap->free(buf);
            else spare=buf;
        }
        if (phase==RECEIPT && tx(speak?"SAY2":"DONE",4)) {
            answer_at=last_ping=now;overlay=1;phase_set(speak?SPEECH_RX:READY);
            stop_voice=0;chunks=received=play_len=queued_len=0;
            if(read_aloud && !error_text && !speak) show("朗读不可用，仅显示文字");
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
        if(sample_only){
            sample_only=0;ctx_total=ctx_sent=0;++samples;last_meter=now;
            char msg[48];Text t={msg,sizeof msg};put(&t,lumi_mode?"测光已送达手机 ":"已采样 ");num(&t,samples);
            show(msg);emit("[AIMIC] sample ACK\n");return;
        }
        ui->set_hud_visible(hud,0);show("手机已收到录音");emit("[AIMIC] ACK\n");
    }
}
static void toggle(void *ctx) {
    (void)ctx;
    if (enabled) {off();show("已关闭，LVF 已恢复");return;}
    if (fault) {show("请先关机");return;}
    if (!wifi()) {show("请先开 LUMIX Lab 独立热点");return;}
    listen_failed=0;
    listener=net->tcp_listen(PORT,accept_phone,phone_event,0);
    if(listener<0){show("端口不可用");return;}
    timer=sched->add_timer(30u,tick,0);
    if(timer<0){off();show("定时器不可用");return;}
    enabled=1;show("请在手机上连接");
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
    int left=(w-width-92)/2+92,y=reply?h-height-68:54;
    int cy=y+(reply?42:34);
    /* Static text baseline: only the avatar and status indicators move. */
    pill(left-10,cy-7,26,14,7,LUMI_BLUE);
    pill(left,y,width,height,17,LUMI_BLUE);
    pill(left+2,y+2,width-4,height-4,15,LUMI_INK);
    lumi(left-53,cy,elapsed/100u,reply);
    if(reply){
        pill(left+20,y+18,6,21,3,error_text?0xFFAA56FFu:LUMI_RED);
        ui->gfx_draw_text(left+37,y+10,1,error_text?S5_UI_COL_AMBER:S5_UI_COL_WHITE,
                          error_text?"噜咪  /  提示":"噜咪  /  LUMI");
        ui->gfx_draw_text(left+width-193,y+10,1,S5_UI_COL_WHITE,phase>=SPEECH_RX?"LVF 停止":"LVF 收起");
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
    sys=ctx->query_service(S5_SVC_SYS,2);
    sched=ctx->query_service(S5_SVC_SCHED,1);
    ui=ctx->query_service(S5_SVC_UI,1);
    heap=ctx->query_service(S5_SVC_HEAP,1);
    key=ctx->query_service(S5_SVC_KEY,1);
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
    S5UiHandle tab=ui->add_l1_tab("AI 语音",ID);
    static const S5UiItemSpec items[]={
        {.plugin_fourcc=ID,.item_id=1,.kind=S5_UI_ACTION,.label="开启或关闭接收连接",.on_action=toggle},
        {.plugin_fourcc=ID,.item_id=2,.kind=S5_UI_INFO,.label="连接状态",.flags=S5_UI_FLAG_LIVE,.refresh_ms=250,.format_val=status},
        {.plugin_fourcc=ID,.item_id=3,.kind=S5_UI_ACTION,.label="配对码一致，允许连接",.on_action=confirm},
        {.plugin_fourcc=ID,.item_id=4,.kind=S5_UI_TOGGLE,.label="机身朗读回答",.flags=S5_UI_FLAG_HIGHLIGHT_ON,.get_val=get_read,.set_val=set_read}
    };
    if(tab<0)return -3;
    for(unsigned i=0;i<4;i++) if(ui->register_item(tab,&items[i])<0)return -4;
    static const S5UiHudSpec hs={.plugin_fourcc=ID,.name="S5 Voice",.refresh_ms=100u,.on_render=render};
    hud=ui->register_hud(&hs);
    if(hud<0)return -5;
    ui->set_hud_visible(hud,0);
    static const S5KeyHookSpec lk={.plugin_fourcc=ID,.key_id=S5_KEY_ID_LVF,
        .scope_mask=S5_KEY_SCOPE_ALL,.ev_mask=S5_KEY_EV_PRESS|S5_KEY_EV_RELEASE|S5_KEY_EV_LONG_PRESS|S5_KEY_EV_REPEAT,
        .priority=80,.long_press_ms=450,.on_key=lvf};
    static const S5KeyHookSpec mk={.plugin_fourcc=ID,.key_id=S5_KEY_ID_MOVIE,
        .scope_mask=S5_KEY_SCOPE_ALL,.ev_mask=S5_KEY_EV_PRESS,.priority=85,.on_key=movie};
    if(key->register_hook(&lk)<0||key->register_hook(&mk)<0)return -6;
    return 0;
}
static void deinit(const S5PluginCtx *ctx,s5_deinit_reason_t why) {
    (void)ctx;(void)why;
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
    .magic=S5_PLUGIN_DESC_MAGIC,.abi_major=S5_PLUGIN_ABI_MAJOR,.name="aimic",
    .flags=S5_PLG_FLAG_NONE,.on_register=reg,.on_deinit=deinit
};
__attribute__((section(".text.s5_plugin_entry")))
const S5PluginDesc *s5_plugin_entry(void){return &desc;}
