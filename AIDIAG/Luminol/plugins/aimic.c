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
static int owned, fault, closing, enabled, acked, listen_failed;
static uint32_t seen, last_page_ms;
static uint32_t started, since, progress, consumed, packets, sent, token, last_ping;
static uint8_t rx[10], header[12];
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
    peer=-1; held=trigger=aborting=closing=ping=acked=0;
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
    sent=0;phase_set(SEND);progress=since;
    emit("[AIMIC] sending\n");
}
static int lvf(void *ctx,const S5KeyEvent *ev) {
    (void)ctx;
    if (ev->ev_flags&S5_KEY_EV_RELEASE) {
        int was=held;
        held=0;
        return was?S5_KEY_CONSUME:S5_KEY_PASS;
    }
    if (phase<READY) return S5_KEY_PASS;
    if (!(ev->screen_mask&S5_KEY_SCOPE_LIVEVIEW) || ui->is_open()) return S5_KEY_PASS;
    if(phase>=SPEECH_RX && (ev->ev_flags&S5_KEY_EV_PRESS))stop_voice=1;
    if (phase==READY && !closing && !rec_flag()) {
        if (ev->ev_flags&S5_KEY_EV_PRESS) {
            held=1;
            if(overlay) {overlay=0;ui->set_hud_visible(hud,0);}
        }
        if (held && (ev->ev_flags&S5_KEY_EV_LONG_PRESS)) trigger=1;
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
            ai=match4(rx,"S5Q2");
            if (!ai && !match4(rx,"S5AI")) {closing=1;return;}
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
        phase_set(READY);last_ping=now;show("已连接，长按 LVF 说话");emit("[AIMIC] ready\n");
    }
    if (phase==READY) {
        if(overlay && (now-answer_at>=22000u || rec_flag())) {
            overlay=0;ui->set_hud_visible(hud,0);
        }
        if (trigger) {
            trigger=aborting=0;
            if (held && !begin()) {
                halt();data_free();held=0;
                show("音频忙或内存不足");emit("[AIMIC] start failed\n");
            }
        } else if (!ping && now-last_ping>4000u && tx("PING",4)) {
            ping=1;last_ping=now;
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
static void render(void *ctx,int32_t w,int32_t h) {
    (void)ctx;
    if((phase==READY || phase>=SPEECH_RX) && overlay && w>=720 && h>=400 && !rec_flag()) {
        int left=w/2-344;
        int height=62+40*(int)line_count;
        int y=h-height-68;
        ui->gfx_fill_rrect(left,y,688,height,16,0x10141AF0u);
        ui->gfx_fill_rrect(left+21,y+18,6,21,3,error_text?0xFF8866FFu:0x98A4FFFFu);
        ui->gfx_draw_text(left+39,y+10,1,error_text?S5_UI_COL_AMBER:S5_UI_COL_CYAN,
                          error_text?"连接提示":"DeepSeek");
        ui->gfx_draw_text(left+491,y+10,1,S5_UI_COL_WHITE,phase>=SPEECH_RX?"LVF 停止":"LVF 收起");
        for(unsigned k=0;k<line_count;k++)
            ui->gfx_draw_text(left+23,y+52+(int)k*40,1,S5_UI_COL_WHITE,answer[k]);
        return;
    }
    if(phase==WAIT_AI || phase==RECEIPT) {
        int left=w/2-172;
        ui->gfx_fill_rrect(left,54,344,58,16,0x10141AEEu);
        char s[56];Text label={s,sizeof s};
        put(&label,"AI 正在回答  ");num(&label,(sys->tick_ms()-since)/1000u);put(&label," 秒");
        ui->gfx_draw_text(left+28,66,1,S5_UI_COL_WHITE,s);
        return;
    }
    if(phase!=TALK && phase!=SEND && phase!=ACK) return;
    int x=w/2-157;
    unsigned ms=sys->tick_ms()-started;
    if(ms>12000) ms=12000;
    ui->gfx_fill_rrect(x,54,314,62,16,0x11151DEEu);
    ui->gfx_fill_rrect(x+18,77,14,14,7,phase==TALK?0xFF5858FFu:0x889AFFFFu);
    char b[60];Text t={b,sizeof b};
    if(phase==TALK) {
        put(&t,"正在聆听  ");num(&t,ms/1000u);put(&t," / 12 秒");
    } else put(&t,phase==SEND?"正在发送到手机":"等待手机确认");
    ui->gfx_draw_text(x+44,67,1,S5_UI_COL_WHITE,b);
    ui->gfx_fill_rrect(x+16,106,282,3,1,0x434654FFu);
    unsigned width=phase==TALK?ms*282u/12000u:sent*282u/(12u+packets*OUTPAGE);
    if(width) ui->gfx_fill_rrect(x+16,106,(int)width,3,1,0x98A4FFFFu);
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
