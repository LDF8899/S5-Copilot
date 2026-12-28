/* Compile in Linux with ASan/UBSan. stdout is a byte stream for the loopback bridge. */
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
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
 assert(id==42 && n<=4096);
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
 S5KeyEvent k={.screen_mask=S5_KEY_SCOPE_LIVEVIEW,.ev_flags=ev};
 return lvf(NULL,&k);
}
static void start_hold(void){
 assert(press(S5_KEY_EV_PRESS)==S5_KEY_CONSUME);
 step(420);assert(phase==READY && !owned);
 if(ping) receive_n(4);
 press(S5_KEY_EV_LONG_PRESS);step(30);
}
static void feed(unsigned i){
 assert(ring && owned && phase==TALK);
 int16_t *p=(int16_t*)(void*)(ring+(i%PAGES)*PAGE);
 for(unsigned j=0;j<256;j++){
  int v=(int)((i*256u+j)%30000u)-15000;
  p[4*j]=v-2;p[4*j+1]=v+2;p[4*j+2]=707;p[4*j+3]=500;
 }
 page_ready((uint32_t)(uintptr_t)p);
}
static void record(unsigned n,int timeout){
 start_hold();assert(phase==TALK && visible && owned);
 for(unsigned i=0;i<n;i++) {
  feed(i);
  if(i%6==5)step(32);
 }
 if(!timeout)press(S5_KEY_EV_RELEASE);
 step(32);assert(!owned && phase==SEND);
 for(int i=0;phase==SEND&&i<240;i++)step(30);
 assert(phase==ACK);
 receive_n(4);step(30);assert(phase==READY && !allocs && !visible);
}
int main(void){
 uintptr_t map[]={VA_HW_RUN_FLAG,VA_CB_SLOT,VA_REC_FLAG,VA_REC_STATE,VA_CFG_ACTIVE};
 for(int i=0;i<5;i++){
  void *p=(void*)(map[i]&~(uintptr_t)4095);
  assert(mmap(p,4096,PROT_READ|PROT_WRITE,MAP_FIXED_NOREPLACE|MAP_ANONYMOUS|MAP_PRIVATE,-1,0)==p);
 }
 const S5SysSvc os={.struct_size=sizeof(os),.dcache_clean_inv=cache,.tick_ms=now,.log_str=logtext,.log_is_enabled=yes};
 const S5UiSvc screen={.toast=notify,.set_hud_visible=vis,.is_open=no};
 const S5HeapSvc mm={.alloc=get_mem,.free=release};
 const S5KeySvc ks={.is_live_shooting_view=yes};
 const S5NetSvc ns={.tcp_send=send_bytes,.tcp_close=close_conn,.get_status=status_ok};
 sys=&os;ui=&screen;heap=&mm;key=&ks;net=&ns;
 init_fn=init_mock;start_fn=start_mock;stop_fn=stop_mock;
 enabled=1;listener=1;peer=-1;
 assert(press(S5_KEY_EV_PRESS)==S5_KEY_PASS);
 accept_phone(NULL,1,42,0,0);receive_n(10);
 assert(phase==CHECK && !strcmp(code,"123456"));assert(press(S5_KEY_EV_PRESS)==S5_KEY_PASS);
 confirm(NULL);step(30);assert(phase==READY);
 step(4100);receive_n(4);assert(!ping);
 press(S5_KEY_EV_PRESS);press(S5_KEY_EV_RELEASE);step(500);assert(!owned);
 failed=1;start_hold();assert(!owned && !allocs);failed=0;
 W(VA_REC_FLAG)=1;start_hold();assert(!owned);W(VA_REC_FLAG)=0;
 start_hold();feed(2);step(30);assert(!owned&&!allocs&&phase==READY);
 start_hold();for(unsigned i=0;i<512;i++)feed(i);step(30);assert(!owned&&!allocs);
 start_hold();movie(0,0);step(30);assert(!owned&&!allocs);
 start_hold();step(630);assert(phase==READY&&!owned&&!allocs);
 start_hold();W(VA_REC_FLAG)=1;step(30);assert(!owned&&!allocs);W(VA_REC_FLAG)=0;
 record(1502,0); /* 8 s, two full ring wraps */
 record(2250,1); /* timeout; two pages withheld */
 start_hold();phone_event(NULL,42,S5_NET_EV_CLOSED,NULL,0);step(30);
 assert(phase==NONE&&!owned&&!allocs&&!visible);
 fprintf(stderr,"PASS: LVF, REC, cancel, DMA gap/overrun, memory pressure, ring wraps, timeout, disconnect and ACK\n");
 return 0;
}
