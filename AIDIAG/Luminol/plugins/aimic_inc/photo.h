/* Explicit latest-file preview. No CDU registration or file I/O in menu/key callbacks.
 * IMG2: length then 10 LE words and the EXIF IFD1 JPEG only. */
static const S5FsSvc *photo_fs;
static unsigned photo_stage, photo_since, photo_bytes;
static int vision;
static uint8_t thumb[48+12288];
enum { PHOTO_IDLE, PHOTO_JOB, PHOTO_READY, PHOTO_FAILED, PHOTO_CANCEL };
static void le32(uint8_t *,uint32_t);
static unsigned u16p(const uint8_t *p){return p[0]|((unsigned)p[1]<<8);}
static unsigned u32p(const uint8_t *p){return u16p(p)|(u16p(p+2)<<16);}
static unsigned field(const uint8_t *d,unsigned n,unsigned off,unsigned tag,unsigned type){
    if(off<8||off>n||n-off<6)return 0;
    unsigned items=u16p(d+off);
    if(items>256||items>(n-off-6)/12)return 0;
    const uint8_t *p=d+off+2;
    for(unsigned i=0;i<items;i++,p+=12){
        if(u16p(p)!=tag||u16p(p+2)!=type)continue;
        if(type!=7&&u32p(p+4)!=1)return 0;
        return type==3?u16p(p+8):u32p(p+8);
    }
    return tag?0:u32p(p);
}
/* Return encoded length. The worker never writes into the legacy TX slot. */
static unsigned encode_photo(const uint8_t *d,unsigned n,unsigned number,uint8_t *out,unsigned capacity){
    if(n<32)return 0;
    unsigned raw=u32p(d)==0x00554949u;
    if(raw){
        unsigned pos=field(d,n,u32p(d+4),46,7);
        if(!pos||pos>n-32)return 0;
        d+=pos;n-=pos;
    }
    if(u16p(d)!=0xd8ff||u16p(d+2)!=0xe1ff||u32p(d+6)!=0x66697845u||u16p(d+10))return 0;
    unsigned len=256u*d[4]+d[5];
    if(len<24||len>n-4)return 0;
    d+=12;n=len-8;
    if(u32p(d)!=0x002a4949u)return 0;
    unsigned root=u32p(d+4),ex=field(d,n,root,0x8769,4),sub=field(d,n,root,0,0);
    unsigned start=field(d,n,sub,0x201,4),bytes=field(d,n,sub,0x202,4);
    if(capacity<48u||bytes<16||bytes>capacity-48u||start>n||bytes>n-start||
       u16p(d+start)!=0xd8ff||u16p(d+start+bytes-2)!=0xd9ff)return 0;
    out[0]='I';out[1]='M';out[2]='G';out[3]='2';
    le32(out+4,40+bytes);
    le32(out+8,field(d,n,ex,0x8827,3));
    le32(out+12,field(d,n,root,0x112,3));
    const unsigned tags[]={0x829a,0x829d,0x920a};
    for(unsigned i=0;i<3;i++){
        unsigned off=field(d,n,ex,tags[i],5);
        int valid=off>=8 && off<=n-8;
        le32(out+16+i*8,valid?u32p(d+off):0);
        le32(out+20+i*8,valid?u32p(d+off+4):0);
    }
    le32(out+40,number);le32(out+44,raw);
    for(unsigned i=0;i<bytes;i++)out[i+48]=d[start+i];
    return 48+bytes;
}
static int extract_photo(const uint8_t *d,unsigned n,unsigned number){
    photo_bytes=encode_photo(d,n,number,thumb,sizeof thumb);
    return photo_bytes!=0;
}
typedef struct {char path[30];unsigned folder, rank, files;} PhotoPath;
static unsigned digits(const char *p,unsigned n){
    unsigned v=0;
    while(n--){if(*p<'0'||*p>'9')return 0;v=v*10u+(*p++-'0');}
    return v;
}
static int pick_entry(const S5DirEntry *e,void *ctx){
    PhotoPath *s=ctx;
    const char *p=e->name;
    int dir=!s->files;
    if(dir!=!!(e->attr&S5_DIR_ATTR_DIR))return 1;
    for(unsigned i=0;i<8;i++){
        char c=p[i];
        if(!(c=='_'||(c>='A'&&c<='Z')||(c>='0'&&c<='9')))return 1;
    }
    if(dir){
        unsigned k=digits(p,3);
        if(p[8]||k<100||k<=s->folder)return 1;
        s->folder=k;
        for(unsigned i=0;i<8;i++)s->path[8+i]=p[i];
    }else{
        if(p[8]!='.'||p[12]||e->size<1024)return 1;
        unsigned jpg=p[9]=='J'&&p[10]=='P'&&p[11]=='G';
        if(!jpg&&!(p[9]=='R'&&p[10]=='W'&&p[11]=='2'))return 1;
        unsigned num=digits(p+4,4),rank=num*2+jpg;
        if(!num||rank<=s->rank)return 1;
        s->rank=rank;
        for(unsigned i=0;i<12;i++)s->path[17+i]=p[i];
    }
    return 1;
}
static int load_latest(void){
    PhotoPath s;
    for(unsigned i=0;i<sizeof s;i++)((volatile uint8_t *)&s)[i]=0;
    for(unsigned i=0;i<8;i++)((volatile char*)s.path)[i]="A:\\DCIM\\"[i];
    if(photo_fs->dir_list("A:\\DCIM",pick_entry,&s)<0||!s.folder)return 0;
    /* The directory enumerator requires a path without trailing slash. */
    s.files=1;
    if(photo_fs->dir_list(s.path,pick_entry,&s)<0||!s.rank||rec_flag())return 0;
    s.path[16]='\\';
    uint8_t *buf=heap->alloc(98304u,64u);
    if(!buf)return 0;
    uint32_t n=0;
    int ok=!photo_fs->read_all(s.path,buf,98304u,&n)&&n<=98304u&&
           extract_photo(buf,n,s.folder*10000+s.rank/2);
    heap->free(buf);
    return ok;
}
static void wipe_photo(void){
    for(unsigned i=0;i<sizeof thumb;i++)thumb[i]=0;
    __atomic_store_n(&photo_stage,PHOTO_IDLE,__ATOMIC_RELEASE);
}
static void photo_job(void *ctx){
    (void)ctx;
    unsigned expected=PHOTO_JOB;
    int ok=__atomic_load_n(&photo_stage,__ATOMIC_ACQUIRE)==PHOTO_JOB&&!rec_flag()&&load_latest();
    if(!__atomic_compare_exchange_n(&photo_stage,&expected,ok?PHOTO_READY:PHOTO_FAILED,0,
                                    __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))wipe_photo();
}
static void clear_photo(void){
    unsigned old=__atomic_exchange_n(&photo_stage,PHOTO_CANCEL,__ATOMIC_ACQ_REL);
    if(old==PHOTO_JOB||old==PHOTO_CANCEL)return;
    if(old==PHOTO_IDLE)__atomic_store_n(&photo_stage,PHOTO_IDLE,__ATOMIC_RELEASE);
    else wipe_photo();
}
static void arm_photo(void *ctx){
    (void)ctx;
#ifndef S5_HOST_TEST
    /* Deferred callbacks run synchronously in the UI heartbeat. Until card I/O
     * has an independent worker, never queue a directory scan on hardware. */
    show("请在噜咪体验版从手机选图");
    return;
#endif
    if(__atomic_load_n(&photo_stage,__ATOMIC_ACQUIRE)){
        clear_photo();show("已取消预览");return;
    }
    if(!vision||phase!=READY||closing||rec_flag()||owned){
        show("请连接新版噜咪并停止录像");return;
    }
    if(!photo_fs||!sched||!sched->post_deferred){show("照片读取不可用");return;}
    photo_since=sys->tick_ms();
    __atomic_store_n(&photo_stage,PHOTO_JOB,__ATOMIC_RELEASE);
    if(sched->post_deferred(0,S5_SCHED_PRIO_LOW,photo_job,0)!=0){
        wipe_photo();show("稍后再试");return;
    }
    show("正在读取卡1最新照片");
}
