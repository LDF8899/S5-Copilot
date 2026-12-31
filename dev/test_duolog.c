/* Host-only mock card. Uses the public SDK filesystem and scheduler signatures. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "s5_service_abi.h"
#include "lc3curve_curves.h"
#define LOAD(x) (x)
#define SAVE(x,v) ((x)=(v))
#define RECORDING 1
#define LOG_CURVE_MAX (LOG_CURVE_TOTAL-1)
static unsigned registered=1, armed=1, armed_curve=1, rec, valid=1, now;
static unsigned read8(unsigned addr) { assert(addr==RECORDING); return rec; }
static int current_receipt(unsigned t) { return t && t==armed && valid; }
static const char *name_for(unsigned c) { return log_curve_labels[c]; }
static unsigned tag_for(unsigned c) { return c==1 ? 0x39B6DA0Cu : log_extra_tags[c-2]; }
static void copy_label(char *dst,unsigned cap,const char *s) { snprintf(dst,cap,"%s",s); }
static uint32_t clock_ms(void) { return now; }
static const S5SysSvc clock_api={.tick_ms=clock_ms}, *sys=&clock_api;
#include "lc3curve_clips.h"

static int files, existing, writes, fail, drive, corrupt;
static uint64_t bytes=2048;
static char xml[1024], lastpath[32];
static int list(const char *path,s5_dir_cb cb,void *arg) {
    assert(!rec);
    if (path[0]!='A'+drive) return -1;
    S5DirEntry e={0};
    if (strlen(path)==7) {
        assert(!strcmp(path+1,":\\DCIM"));
        strcpy(e.name,"100_PANA");
        e.attr=S5_DIR_ATTR_DIR;
        cb(&e,arg);
        return 1;
    }
    assert(!strcmp(path+1,":\\DCIM\\100_PANA"));
    for (int i=1;i<=files;i++) {
        snprintf(e.name,sizeof e.name,"PANA%04d.%s",i,drive?"MP4":"MOV");
        e.size=i==files ? bytes : 2048;
        if (!cb(&e,arg)) break;
    }
    return files;
}
static int exists(const char *p) { assert(!rec && strstr(p,".XMP"));return existing; }
static int write_xmp(const char *path,const void *data,uint32_t n) {
    assert(!rec && !existing && n<sizeof xml && strlen(path)==29 && !strcmp(path+25,".XMP"));
    if (fail) return -1;
    writes++;
    strcpy(lastpath,path);
    memcpy(xml,data,n);
    xml[n]=0;
    return 0;
}
static int read_xmp(const char *p,void *data,uint32_t cap,uint32_t *size) {
    assert(!rec && !strcmp(p,lastpath) && strlen(xml)<cap);
    *size=strlen(xml);
    memcpy(data,xml,*size);
    if (corrupt) ((char *)data)[0]='!';
    return 0;
}
static s5_sched_job_cb pending;
static int post(uint32_t delay,uint8_t prio,s5_sched_job_cb cb,void *ctx) {
    assert(!delay && prio==S5_SCHED_PRIO_LOW && !ctx && !pending && !rec);
    pending=cb;
    return 0;
}
static void step(unsigned ms,unsigned recording) {
    now+=ms; rec=recording;
    clip_tick(now,rec);
    if (pending) { s5_sched_job_cb job=pending;pending=0;job(0); }
}
static void prepare(void) { step(10,0);step(410,0);assert(clip_ready); }
static void finish(void) { step(10,0);step(2010,0);step(610,0); }
int main(void) {
    static const S5FsSvc fs={.dir_list=list,.file_exists=exists,.write_all=write_xmp,.read_all=read_xmp};
    static const S5SchedSvc sched={.post_deferred=post};
    clip_fs=&fs; clip_sched=&sched;
    prepare();
    for (unsigned i=1;i<=7;i++) {
        armed_curve=i; armed++;
        step(10,1); files++; step(100,1); finish();
        assert(clip_state==CLIP_SAVED && writes==(int)i);
        assert(strstr(xml,name_for(i)));
        fputs(xml,stdout);
    }
    step(10,1); files+=2; finish(); assert(clip_state==CLIP_AMBIGUOUS && writes==7);
    step(10,1); files++; existing=1; finish(); assert(clip_state==CLIP_EXISTS && writes==7);
    existing=0; step(10,1); files++; valid=0; step(10,1);valid=1;finish();
    assert(clip_state==CLIP_UNCERTAIN && writes==7);
    prepare(); step(10,1); files++;step(10,0);step(2010,0); bytes++;step(610,0);
    assert(clip_state==CLIP_AMBIGUOUS && writes==7);
    armed=0; step(10,0);drive=1; files=0;armed=20;prepare();
    bytes=0x100000001ULL; step(10,1);files++;finish();
    assert(writes==8 && strstr(xml,"0000000100000001") && strstr(xml,".MP4") && lastpath[0]=='B');
    armed=0;step(10,0);files=0;bytes=2048;armed=21;prepare();
    fail=1;step(10,1);files++;finish();assert(clip_state==CLIP_IO && writes==8);
    fail=0;corrupt=1;step(10,1);files++;finish();assert(clip_state==CLIP_IO && writes==9);
    corrupt=0;step(10,1);files++;step(10,0);step(100,1);files++;finish();
    assert(writes==9 && clip_state==CLIP_UNCERTAIN);
    char status[32];clip_status(0,status,sizeof status);assert(strstr(status,"?"));
    return 0;
}
