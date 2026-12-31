/* Compile in Linux with ASan/UBSan. stdout is a byte stream for the loopback bridge. */
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <sys/mman.h>
#include "../plugins/aimic.c"
#define W(addr) (*(volatile uint32_t *)(uintptr_t)(addr))
static uint32_t clockms=3000;
static int visible,allocs,blocks,failed;
static uint32_t now(void){return clockms;}
static int yes(void){return 1;}
static int no(void){return 0;}
static int status_ok(S5NetStatus *s){
 *s=(S5NetStatus){.enabled=1,.linux_ready=1,.wifi_up=1,.ipv4_be=0x0136a8c0};return 0;
}
static void logtext(const char*s){fputs(s,stderr);}
static void notify(const char*s,uint16_t t){(void)s;(void)t;}
static int vis(S5UiHandle h,int v){(void)h;visible=v;return 0;}
static int close_conn(int32_t id){(void)id;return 0;}
static void cache(uint32_t a,uint32_t n){assert(a%128==0 && (n==RING||n==PAGE));}
static void *get_mem(uint32_t n,uint32_t a){
 if(failed)return NULL;
 ++allocs;return aligned_alloc(a,n);
}
static void release(void*p){assert(p);--allocs;free(p);}
static int send_bytes(int32_t id,const void*p,uint32_t n){
 assert(id==42 && (n<=4096||n==photo_bytes));
 if(n==4096 && ++blocks%7==0)return S5_NET_ERR_FULL;
 assert(fwrite(p,1,n,stdout)==n);fflush(stdout);return n;
}
static void init_mock(uint32_t sf,uint32_t bd,uint32_t fil,uint32_t fade){
 assert(sf==2&&!bd&&!fil&&!fade);
 W(VA_CFG_ACTIVE+24)=0x101;
}
static uint32_t start_mock(uint32_t a,uint32_t n,uint32_t ps,void(*fn)(uint32_t),uint32_t fil){
 assert(a==(uint32_t)(uintptr_t)ring&&n==RING&&ps==PAGE&&fn==page_ready&&!fil);
 W(VA_CB_SLOT)=(uint32_t)(uintptr_t)fn;W(VA_HW_RUN_FLAG)=1;return 0;
}
static void stop_mock(uint32_t fil){assert(!fil);W(VA_CB_SLOT)=W(VA_HW_RUN_FLAG)=0;}
static void step(uint32_t delta){clockms+=delta;tick(NULL,clockms);}
static void receive_n(unsigned n){
 for(unsigned i=0;i<n;i++){
  int c=fgetc(stdin);assert(c!=EOF);uint8_t b=(uint8_t)c;
  phone_event(NULL,42,S5_NET_EV_DATA,&b,1);
 }
}
static int press(unsigned ev){
 S5KeyEvent k={.key_id=S5_KEY_ID_Q_MENU,.screen_mask=S5_KEY_SCOPE_LIVEVIEW,.ev_flags=ev};
 return q_key(NULL,&k);
}
static unsigned stock_edges;
static void stock_q_event(uint32_t *pkt){
 int down=!(stock_edges++&1u);
 assert(replaying && (pkt[0]&Q_BIT)==(down?Q_BIT:0u));
 assert(pkt[1]==(down?Q_BIT:0u)&&pkt[3]==(down?0u:Q_BIT));
 assert(!pkt[2]&&!pkt[5]&&!pkt[7]&&!pkt[19]&&!((uint8_t*)pkt)[0x41]);
 assert(press(down?S5_KEY_EV_PRESS:S5_KEY_EV_RELEASE)==S5_KEY_PASS);
}
static s5_sched_job_cb pending;
static int defer_pic(uint32_t delay,uint8_t prio,s5_sched_job_cb cb,void *ctx){
 assert(!pending&&!delay&&prio==S5_SCHED_PRIO_LOW&&!ctx);
 pending=cb;return 0;
}
static void run_pic(void){assert(pending);pending(0);pending=NULL;}
static int folders(const char *path,s5_dir_cb cb,void *ctx){
 S5DirEntry dir={.name="120_PANA",.attr=S5_DIR_ATTR_DIR};
 S5DirEntry file={.name="PANA0950.RW2",.size=123456};
 if(!strcmp(path,"A:\\DCIM"))return cb(&dir,ctx);
 assert(!strcmp(path,"A:\\DCIM\\120_PANA"));return cb(&file,ctx);
}
static int picture_file(const char *path,void *buf,uint32_t cap,uint32_t *n){
 assert(!strcmp(path,"A:\\DCIM\\120_PANA\\PANA0950.RW2")&&cap==98304);
 uint8_t *p=buf;memset(p,0,256);
 le32(p,0x554949);le32(p+4,8);p[8]=1;p[10]=46;p[12]=7;le32(p+18,32);
 p+=32;p[0]=255;p[1]=216;p[2]=255;p[3]=225;p[5]=200;memcpy(p+6,"Exif",4);
 p+=12;le32(p,0x2a4949);le32(p+4,8);le32(p+10,16);
 p[16]=2;p[18]=1;p[19]=2;p[20]=4;p[22]=1;p[26]=100;
 p[30]=2;p[31]=2;p[32]=4;p[34]=1;p[38]=16;
 p[100]=255;p[101]=216;p[114]=255;p[115]=217;
 *n=256;return 0;
}
static void start_hold(void){
 if(q_down)press(S5_KEY_EV_RELEASE);
 assert(press(S5_KEY_EV_PRESS)==S5_KEY_CONSUME);
 step(420);assert(phase==READY && !owned);
 if(ping) receive_n(4);
 press(S5_KEY_EV_LONG_PRESS);step(30);
}
static unsigned origin;
static void feed(unsigned i){
 assert(ring && owned && phase==TALK);
 int16_t *p=(int16_t*)(void*)(ring+((origin+i)%PAGES)*PAGE);
 for(unsigned j=0;j<256;j++){
  int v=(int)((i*256u+j)%30000u)-15000;
  p[4*j]=v-2;p[4*j+1]=v+2;p[4*j+2]=707;p[4*j+3]=500;
 }
 page_ready((uint32_t)(uintptr_t)p);
}
static int drawn;
static void draw(int32_t x,int32_t y,uint8_t s,uint8_t c,const char *v) {
 (void)s;(void)c;assert(x>=0&&x<960&&y>=0&&y<640&&strlen(v)<64);drawn++;
}
static unsigned played;
static void clean(uint32_t a,uint32_t n){assert((a==SOUND25 && n==32)||(a==(uint32_t)(uintptr_t)speaker&&n<=2*PART_MAX+2048));}
static void play_mock(uint32_t id,uint32_t vol){
 assert(id==25&&vol==1&&sound25[5]==play_len&&speaker[4096]==100&&speaker[4097]==3);
 assert(sound25[1]==(uint32_t)(uintptr_t)speaker && !owned && !hw_flag());
 for(unsigned i=play_len;i<play_len+2048;i++)assert(!speaker[i]);
 played++;
}
static int32_t cancel_mock(void){return 0;}
static void rect(int32_t x,int32_t y,int32_t w,int32_t h,int32_t r,uint32_t c) {
 (void)r;(void)c;assert(x>=0&&y>=0&&x+w<=960&&y+h<=640);
}
static void record(unsigned n,int timeout){
 start_hold();assert(phase==TALK && visible && owned);
 if(timeout) {
  page_ready((uint32_t)(uintptr_t)ring-128);
  page_ready((uint32_t)(uintptr_t)ring+PAGE);
  page_ready((uint32_t)(uintptr_t)ring+PAGE);
 }
 for(unsigned i=0;i<n;i++) {
  feed(i);
  if(i%6==5)step(32);
 }
 if(!timeout)press(S5_KEY_EV_RELEASE);
 step(32);assert(!owned && phase==SEND);
 for(int i=0;phase==SEND&&i<240;i++)step(30);
 assert(phase==ACK);
 receive_n(4);step(30);
 if(ai) {
  assert(phase==WAIT_AI&&allocs==(speaker?1:0)&&visible);
  render(NULL,960,640);step(8500);
  receive_n(10);assert(expected&&expected<=MAX_TEXT);receive_n(expected);
  assert(phase==RECEIPT);step(30);
  assert(phase==(timeout?READY:SPEECH_RX)&&overlay&&visible&&error_text==(unsigned)timeout);
  assert(!strncmp(answer[0],timeout?"网络":"建议",6));
  assert(line_count==(timeout?1u:5u));
  drawn=0;render(NULL,960,640);assert(drawn==(int)line_count+2);
  if(!timeout) {
   unsigned bytes=0;
   for(int part=0;part<4;part++){
    receive_n(10);
    if(part==3){assert(phase==SPEECH_END && borrowed);step(3300);assert(stock_slot()&&!borrowed);break;}
    assert(queued_len>0 && queued_len<=288000);
    bytes+=queued_len;
    uint8_t *old=speaker;
    receive_n(queued_len);
    assert(phase==SPEECH_FULL&&spare);
    if(part) {
     assert(borrowed && sound25[1]==(uint32_t)(uintptr_t)old);
     step(1000);assert(borrowed&&phase==SPEECH_FULL&&speaker==old);
     step((play_len+95)/96+120-1000);
    } else step(30);
    assert(borrowed&&speaker!=old&&phase==SPEECH_RX);
    assert(sound25[1]==(uint32_t)(uintptr_t)speaker);
   }
   assert(phase==READY && played==3 && bytes==691200);
   fprintf(stderr,"PASS: 3 return speech chunks, prefetch while playing, alternating DMA banks and SFX slot restoration\n");
   press(S5_KEY_EV_PRESS);press(S5_KEY_EV_RELEASE);assert(!overlay&&!visible);step(30);
  }
  fprintf(stderr,"PASS: question %u, HUD rows %u, ACK, reply id and UTF-8\n",token,line_count);
 } else assert(phase==READY&&!allocs&&!visible);
}
static unsigned ap_up,ap_start_count,ap_stop_count,ap_listens;
static int ap_result,ap_no_service,ap_bad_listener,ap_running;
static int ap_request(void){ap_start_count++;return ap_result;}
static int ap_release(void){ap_stop_count++;return 1;}
static const void *query_mock(uint32_t id,uint32_t v){
 static const LumiLabAp ap={ap_request,ap_release};
 assert(id==LUMI_LAB_AP&&v==1);
 return ap_no_service?0:&ap;
}
static int ap_status(S5NetStatus *s){status_ok(s);s->wifi_up=ap_up;return 0;}
static S5SchedHandle add_timer_ap(uint32_t ms,s5_sched_timer_cb cb,void *p){
 assert(!ap_running&&ms==30&&cb==tick&&!p);ap_running=1;return 7;
}
static int del_timer_ap(S5SchedHandle h){assert(ap_running&&h==7);ap_running=0;return 0;}
static int ap_listen(uint16_t port,s5_net_accept_cb accept,s5_net_event_cb evt,void *p){
 assert(port==PORT&&accept==accept_phone&&evt==phone_event&&!p&&ap_up);++ap_listens;
 return ap_bad_listener?-1:4;
}
static int ap_unlisten(int32_t l){assert(l==4);return 0;}
static void check_hotspot(void){
 const S5NetSvc fake_net={.get_status=ap_status,.tcp_listen=ap_listen,.tcp_unlisten=ap_unlisten};
 const S5SchedSvc fake_sched={.add_timer=add_timer_ap,.del_timer=del_timer_ap};
 const S5NetSvc *prior=net;net=&fake_net;sched=&fake_sched;
 lumi_query=query_mock;listener=timer=peer=-1;
 ap_no_service=1;toggle(NULL);assert(!enabled&&!ap_running&&!ap_start_count);
 ap_no_service=0;ap_result=S5_NET_ERR_BUSY;toggle(NULL);assert(!enabled&&!ap_running&&!ap_owner);
 ap_result=1;toggle(NULL);assert(ap_pending&&enabled&&ap_running);
 step(3000);assert(!ap_listens);ap_up=1;step(30);assert(ap_listens==1&&listener==4&&!ap_pending);
 toggle(NULL);assert(!enabled&&!ap_running&&ap_stop_count==1&&!ap_owner);
 toggle(NULL);assert(enabled&&ap_listens==2&&!ap_owner&&ap_start_count==2);
 toggle(NULL);assert(!ap_running&&ap_stop_count==1);
 ap_up=0;ap_result=0;toggle(NULL);step(20001);assert(!enabled&&!ap_running&&ap_stop_count==1);
 ap_result=1;toggle(NULL);toggle(NULL);assert(!enabled&&!ap_running&&ap_stop_count==2);
 toggle(NULL);step(20001);assert(!enabled&&ap_stop_count==3);
 toggle(NULL);ap_bad_listener=1;ap_up=1;step(30);assert(!enabled&&!ap_running&&ap_stop_count==4);
 W(VA_REC_FLAG)=1;toggle(NULL);assert(!enabled&&!ap_running);W(VA_REC_FLAG)=0;
 net=prior;sched=NULL;lumi_query=NULL;
 fprintf(stderr,"PASS AP manual reuse, startup wait, cancel, timeout, busy, listener failure, recording guard\n");
}
int main(void){
 uintptr_t map[]={VA_HW_RUN_FLAG,VA_CB_SLOT,VA_REC_FLAG,VA_REC_STATE,VA_CFG_ACTIVE,
  VA_ACT_AE,VA_SL_AE,VA_ISO_BASE,VA_USER_ISO,VA_PHOTO_STYLE,VA_FOCUS_DIST,
  VA_LENS_MOUNTED,VA_ZONE_PTR,VA_OSD_SCREEN_ID,VA_LIVE_FPS,VA_VIDEO_FLAG,
  VA_EXP_PROG,VA_METER_MODE,VA_SHOOT_SETTINGS,VA_LENS_TABLE,VA_AF_BOX_BASE,
  VA_AF_STATUS,0x0B440000u,0x0B450000u,0x08CC2038u,0x08CC5534u,0x08CA9684u};
 for(unsigned i=0;i<sizeof(map)/sizeof(map[0]);i++){
  void *p=(void*)(map[i]&~(uintptr_t)4095);
  void *r=mmap(p,4096,PROT_READ|PROT_WRITE,MAP_FIXED_NOREPLACE|MAP_ANONYMOUS|MAP_PRIVATE,-1,0);
  assert(r==p || (r==MAP_FAILED && errno==EEXIST));
 }
 /* Realistic MC801 values: F3.5 / 1/120 s / ISO 400 / 1.00 m focus. */
 *(volatile uint16_t *)(uintptr_t)(VA_ACT_AE+0u)=946;
 *(volatile uint16_t *)(uintptr_t)(VA_ACT_AE+4u)=1769;
 *(volatile uint16_t *)(uintptr_t)(VA_ACT_AE+6u)=768;
 *(volatile uint16_t *)(uintptr_t)(VA_SL_AE+0u)=1769;
 *(volatile uint16_t *)(uintptr_t)(VA_SL_AE+8u)=946;
 *(volatile uint16_t *)(uintptr_t)(VA_SL_AE+0x36u)=768;
 *(volatile uint16_t *)(uintptr_t)(VA_SL_AE+0x12u)=0;
 *(volatile uint16_t *)(uintptr_t)VA_ISO_BASE=256;
 *(volatile uint8_t *)(uintptr_t)VA_USER_ISO=0;
 *(volatile uint8_t *)(uintptr_t)VA_PHOTO_STYLE=0;
 *(volatile uint32_t *)(uintptr_t)VA_FOCUS_DIST=1005;
 *(volatile uint8_t *)(uintptr_t)VA_LENS_MOUNTED=1;
 *(volatile uint16_t *)(uintptr_t)VA_OSD_SCREEN_ID=0x1001;
 *(volatile uint16_t *)(uintptr_t)VA_LIVE_FPS=60;
 *(volatile uint32_t *)(uintptr_t)VA_ZONE_PTR=0x0B440000u;
 for(unsigned i=0;i<144;i++)
  *(volatile uint32_t *)(uintptr_t)(0x0B440000u+i*4u)=(uint32_t)((i*436u)%59000u);
 /* Additional exposure / lens / focus / WB telemetry mocks. */
 *(volatile uint8_t *)(uintptr_t)VA_EXP_PROG=0x10;          /* A mode */
 *(volatile uint8_t *)(uintptr_t)VA_METER_MODE=2;           /* multi */
 *(volatile uint8_t *)(uintptr_t)VA_FOCUS_MODE=4;
 *(volatile uint8_t *)(uintptr_t)VA_FOCUS_FLAG=1;           /* -> AF-S */
 *(volatile uint8_t *)(uintptr_t)VA_AF_AREA_MODE=2;         /* 225-area */
 *(volatile uint32_t *)(uintptr_t)VA_AF_FRAME_W=960;        /* 40% x, 40% y, 20%x25% box */
 *(volatile uint32_t *)(uintptr_t)VA_AF_FRAME_H=640;
 *(volatile uint16_t *)(uintptr_t)VA_AF_BOX_X=384;
 *(volatile uint16_t *)(uintptr_t)VA_AF_BOX_Y=256;
 *(volatile uint16_t *)(uintptr_t)VA_AF_BOX_W=192;
 *(volatile uint16_t *)(uintptr_t)VA_AF_BOX_H=160;
 *(volatile uint16_t *)(uintptr_t)VA_AF_STATUS=0x82;        /* done + hysteresis */
 *(volatile uint8_t *)(uintptr_t)VA_WB_MODE=12;
 *(volatile uint8_t *)(uintptr_t)VA_WB_SUB=6;
 *(volatile uint8_t *)(uintptr_t)VA_WB_SHIFT_AB=(uint8_t)-1;
 *(volatile uint8_t *)(uintptr_t)VA_WB_SHIFT_GM=2;
 *(volatile uint16_t *)(uintptr_t)VA_FOCAL_MM=35;
 *(volatile uint16_t *)(uintptr_t)VA_FOCAL_MIN_MM=20;
 *(volatile uint16_t *)(uintptr_t)VA_FOCAL_MAX_MM=60;
 *(volatile uint16_t *)(uintptr_t)VA_MAX_APERTURE_AV=946;
 *(volatile uint32_t *)(uintptr_t)VA_LIVE_ISO_NUM=400;
 *(volatile uint32_t *)(uintptr_t)VA_LIVE_TV_CODE=1200;
 *(volatile uint16_t *)(uintptr_t)VA_AE_DEVIATION=(uint16_t)(int16_t)64;
 *(volatile uint32_t *)(uintptr_t)(VA_LENS_TABLE+8u)=0x0B450000u;
 { const char ln[]="LUMIX S 20-60/F3.5-5.6";
   for(unsigned i=0;i<sizeof(ln);i++)
    *(volatile uint8_t *)(uintptr_t)(0x0B450000u+7u+i)=(uint8_t)ln[i]; }
 uint32_t slot[]={25,0x06B9AE80u,0,0x06DEF500u,0,0x4680u,0,0};
 sound25=slot;play_sound=play_mock;cancel_sound=cancel_mock;set_read(NULL,1);
 const S5SysSvc os={.struct_size=sizeof(os),.dcache_clean=clean,.dcache_clean_inv=cache,.tick_ms=now,.log_str=logtext,.log_is_enabled=yes};
 const S5UiSvc screen={.toast=notify,.set_hud_visible=vis,.is_open=no,.gfx_fill_rrect=rect,.gfx_draw_text=draw};
 const S5HeapSvc mm={.alloc=get_mem,.free=release};
 const S5KeySvc ks={.is_live_shooting_view=yes};
 const S5NetSvc ns={.tcp_send=send_bytes,.tcp_close=close_conn,.get_status=status_ok};
 sys=&os;ui=&screen;heap=&mm;key=&ks;net=&ns;
 check_hotspot();
 /* A valid first word must not authorize a read past the bank boundary. */
 assert(!is_dram_ptr(0x3FEFFFFCu)&&!is_dram_ptr(0xBFEFFFFCu)&&!is_dram_ptr(0xFFEFFFFCu));
 W(VA_ZONE_PTR)=0x0DFFFFFCu;
 build_context();
 assert(strstr((char *)ctx_frame+8,"\"z\":\"\""));
 W(VA_ZONE_PTR)=0x0B440000u;
 ctx_total=0;
 init_fn=init_mock;start_fn=start_mock;stop_fn=stop_mock;
 enabled=1;listener=1;peer=-1;
 assert(press(S5_KEY_EV_PRESS)==S5_KEY_PASS);
 accept_phone(NULL,1,42,0,0);receive_n(10);
 assert(phase==CHECK && !strcmp(code,"123456"));assert(press(S5_KEY_EV_PRESS)==S5_KEY_PASS);
 confirm(NULL);step(30);assert(phase==READY);
 step(4100);receive_n(4);assert(!ping);
 S5KeyEvent lv={.key_id=S5_KEY_ID_LVF,.ev_flags=S5_KEY_EV_PRESS,.screen_mask=S5_KEY_SCOPE_LIVEVIEW};
 assert(q_key(NULL,&lv)==S5_KEY_PASS);
 lv.key_id=S5_KEY_ID_Q_MENU;lv.screen_mask=S5_KEY_SCOPE_MENU;
 assert(q_key(NULL,&lv)==S5_KEY_PASS);
 lv.screen_mask=S5_KEY_SCOPE_PLAYBACK;assert(q_key(NULL,&lv)==S5_KEY_PASS);
 q_latch[1]=q_latch[2]=q_latch[5]=q_latch[7]=q_latch[19]=0xff;
 ((uint8_t*)q_latch)[0x41]=1;
 press(S5_KEY_EV_PRESS);step(80);assert(!stock_edges&&!owned);
 press(S5_KEY_EV_RELEASE);step(30);step(30);
 assert(stock_edges==2&&!owned&&!allocs&&!tap_pending);
 press(S5_KEY_EV_PRESS);press(S5_KEY_EV_RELEASE);step(280);
 assert(stock_edges==2); /* stale replay must never enter a new screen */
 press(S5_KEY_EV_PRESS);press(S5_KEY_EV_LONG_PRESS);press(S5_KEY_EV_RELEASE);step(30);
 assert(stock_edges==2&&phase==READY&&!trigger&&!tap_pending);
 W(VA_REC_FLAG)=1;
 assert(press(S5_KEY_EV_PRESS)==S5_KEY_PASS);assert(press(S5_KEY_EV_RELEASE)==S5_KEY_PASS);
 last_meter=clockms-33000u;step(4200);receive_n(4);
 assert(auto_seq==(monitor?1u:0u));W(VA_REC_FLAG)=0;
 step(4200);receive_n(4);assert(auto_seq==(monitor?2u:0u)&&!allocs&&!owned);
 fprintf(stderr,"PASS Q short, release before start, replay guard, LVF pass, REC pass and idle diagnostics\n");
 if(lumi_mode&&!vision){
  static const S5FsSvc mock={.dir_list=folders,.read_all=picture_file};
  static const S5SchedSvc jobs={.post_deferred=defer_pic};
  photo_fs=&mock;sched=&jobs;
  arm_photo(NULL);assert(!pending&&!photo_stage&&phase==READY);
  sched=NULL;photo_fs=NULL;
  fprintf(stderr,"PASS v4 photo action queued no SD job and kept READY\n");
 }
 if(vision){
  static const S5FsSvc mock={.dir_list=folders,.read_all=picture_file};
  static const S5SchedSvc jobs={.post_deferred=defer_pic};
  photo_fs=&mock;sched=&jobs;
  arm_photo(NULL);assert(photo_stage==PHOTO_JOB);arm_photo(NULL);run_pic();assert(!photo_stage);
  arm_photo(NULL);photo_since=clockms-16000u;step(30);run_pic();assert(!photo_stage);
  arm_photo(NULL);run_pic();assert(photo_stage==PHOTO_READY);
  step(30);assert(!photo_stage&&!thumb[8]&&!allocs);
  sched=NULL;
  fprintf(stderr,"PASS deferred IMG2, cancellation, timeout and immutable source\n");
 }
 failed=1;start_hold();assert(!owned && !allocs);failed=0;
 press(S5_KEY_EV_RELEASE);W(VA_REC_FLAG)=1;assert(press(S5_KEY_EV_PRESS)==S5_KEY_PASS);assert(!owned);W(VA_REC_FLAG)=0;
 start_hold();feed(0);feed(1);feed(2);feed(4);step(30);assert(irq_bad&&!owned&&!allocs&&phase==READY);
 start_hold();for(unsigned i=0;i<12;i++)page_ready((uint32_t)(uintptr_t)ring+1);
 step(30);assert(irq_bad&&!owned&&!allocs);
 start_hold();feed(0);feed(1);feed(2);page_ready((uint32_t)(uintptr_t)ring+RING);
 step(30);assert(irq_bad&&!owned&&!allocs);
 for(unsigned j=0;j<5;j++) {
  origin=118+j*6;
  start_hold();for(unsigned i=0;i<6;i++)feed(i);step(34);
  assert(held&&owned&&phase==TALK&&!irq_bad&&consumed==4&&first_page==origin);
  movie(0,0);step(30);assert(!owned&&!allocs);
 }
 fprintf(stderr,"PASS: five nonzero starts stay recording past first heartbeat; invalid offsets and mid-clip gaps rejected\n");
 origin=0;
 start_hold();for(unsigned i=0;i<512;i++)feed(i);step(30);assert(!owned&&!allocs);
 start_hold();movie(0,0);step(30);assert(!owned&&!allocs);
 start_hold();step(630);assert(phase==READY&&!owned&&!allocs);
 start_hold();W(VA_REC_FLAG)=1;step(30);assert(!owned&&!allocs);W(VA_REC_FLAG)=0;
 assert(stock_edges==2);
 record(1502,0); /* 8 s, two full ring wraps */
 origin=511;
 record(2250,1); /* restart with stale notifications, first page at wrap */
 start_hold();phone_event(NULL,42,S5_NET_EV_CLOSED,NULL,0);step(30);
 assert(phase==NONE&&!owned&&!visible);
 if(speaker){release(speaker);speaker=NULL;}
 assert(!allocs);
 body[0]=0xe4;assert(!wrap_text(1));body[0]=0;assert(!wrap_text(1));
 memset(body,'a',91);assert(!wrap_text(91));assert(wrap_text(90));
 peer=42;phase_set(WAIT_AI);
 const uint8_t bad[10]={'A','N','S','2',99,0,0,0,8,0};
 phone_event(0,42,S5_NET_EV_DATA,bad,10);assert(closing);
 disconnect();peer=42;phase_set(WAIT_AI);step(70001);assert(phase==NONE&&peer<0);
 fprintf(stderr,"PASS: Q, REC, cancel, DMA gap/overrun, memory pressure, ring wraps, timeout, disconnect and ACK\n");
 return 0;
}
