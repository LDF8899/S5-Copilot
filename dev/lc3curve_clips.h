/* A timer and its deferred jobs run serially on s5_sched. No FS calls from
 * the ISP, HUD or timer. Only the new, stable DCF movie gets a sibling XMP. */
typedef struct {
    char path[30]; /* A:\DCIM\100_PANA\PANA0001.MOV */
    uint32_t folder, number, count, sum, last, conflict;
    uint64_t bytes;
} ClipScan;
static const S5FsSvc *clip_fs;
static const S5SchedSvc *clip_sched;
static ClipScan clip_before[2], clip_after[2];
static uint32_t clip_ready, clip_sample, clip_generation, clip_curve, clip_time;
static uint32_t clip_rec, clip_phase, clip_queued, clip_bad, clip_attempt;
enum { CLIP_IDLE, CLIP_BASE, CLIP_SETTLE, CLIP_VERIFY };
enum { CLIP_OFF, CLIP_WAIT, CLIP_READY, CLIP_REC, CLIP_SAVED, CLIP_UNCERTAIN,
       CLIP_AMBIGUOUS, CLIP_IO, CLIP_EXISTS };
static uint32_t clip_state, clip_saved_number;

static unsigned clip_digits(const char *p,unsigned n) {
    unsigned v=0;
    while (n--) {
        if (*p<'0' || *p>'9') return 0;
        v=v*10u+(unsigned)(*p++-'0');
    }
    return v;
}
static int clip_dcf(const char *p) {
    for (unsigned i=0;i<8;i++) {
        char c=p[i];
        if (!(c=='_' || (c>='0' && c<='9') || (c>='A' && c<='Z'))) return 0;
    }
    return 1;
}
static int clip_folder(const S5DirEntry *e,void *ctx) {
    ClipScan *s=ctx;
    if (read8(RECORDING)) { s->conflict=1; return 0; }
    if (!(e->attr&S5_DIR_ATTR_DIR) || !clip_dcf(e->name) || e->name[8]) return 1;
    unsigned n=clip_digits(e->name,3);
    if (n>=100 && n>s->folder) {
        s->folder=n;
        for (unsigned i=0;i<8;i++) s->path[8+i]=e->name[i];
    }
    return 1;
}
static int clip_movie(const S5DirEntry *e,void *ctx) {
    ClipScan *s=ctx;
    const char *p=e->name;
    if (read8(RECORDING)) { s->conflict=1; return 0; }
    if ((e->attr&S5_DIR_ATTR_DIR) || !clip_dcf(p) || p[8]!='.' || p[12] ||
        p[9]!='M' || !((p[10]=='O' && p[11]=='V') || (p[10]=='P' && p[11]=='4'))) return 1;
    unsigned n=clip_digits(p+4,4);
    if (!n) { s->conflict=1; return 0; }
    uint32_t h=2166136261u;
    for (unsigned i=0;i<12;i++) h=(h^(uint8_t)p[i])*16777619u;
    h=(h^(uint32_t)e->size)*16777619u ^ (uint32_t)(e->size>>32);
    s->count++;
    s->sum+=h;
    if (n==s->number) s->conflict=1;
    if (n>s->number) {
        s->number=n;
        s->last=h;
        s->bytes=e->size;
        for (unsigned i=0;i<12;i++) s->path[17+i]=p[i];
    }
    return 1;
}
static int clip_scan(unsigned drive,ClipScan *s) {
    for (unsigned i=0;i<sizeof(*s);i++) ((volatile uint8_t *)s)[i]=0;
    for (unsigned i=0;i<7;i++) s->path[i]="A:\\DCIM"[i];
    s->path[0]=(char)('A'+drive);
    if (read8(RECORDING) || clip_fs->dir_list(s->path,clip_folder,s)<0 || s->conflict) return 0;
    if (!s->folder) return 1;
    s->path[7]='\\';
    if (read8(RECORDING) || clip_fs->dir_list(s->path,clip_movie,s)<0 || s->conflict) return 0;
    s->path[16]='\\';
    return !read8(RECORDING);
}
static int clip_added(const ClipScan *a,const ClipScan *b) {
    if (!b->number || b->bytes<1024) return 0;
    if (b->folder>a->folder) return b->count==1 && (!a->folder || b->folder==a->folder+1);
    if (a->folder!=b->folder || b->number<=a->number ||
        b->count!=a->count+1 || b->sum-b->last!=a->sum) return 0;
    for (unsigned i=8;i<16;i++) if (a->path[i]!=b->path[i]) return 0;
    return 1;
}
static int clip_same(const ClipScan *a,const ClipScan *b) {
    if (a->bytes!=b->bytes || a->count!=b->count || a->sum!=b->sum) return 0;
    for (unsigned i=0;i<30;i++) if (a->path[i]!=b->path[i]) return 0;
    return 1;
}
static char clip_xml[960];
static unsigned clip_put(unsigned at,const char *s) {
    while (*s && at<sizeof clip_xml) clip_xml[at++]=*s++;
    return at;
}
static unsigned clip_hex(unsigned at,uint32_t v) {
    for (unsigned i=8;i && at<sizeof clip_xml;i--)
        clip_xml[at++]="0123456789ABCDEF"[(v>>(4*(i-1)))&15u];
    return at;
}
/* Only ASCII DCF names and the fixed, XML-safe curve table enter the packet. */
static unsigned clip_packet(const ClipScan *s,unsigned curve_id) {
    const char *name=name_for(curve_id);
    unsigned n=clip_put(0,"<x:xmpmeta xmlns:x='adobe:ns:meta/'><rdf:RDF xmlns:rdf='http://www.w3.org/1999/02/22-rdf-syntax-ns#'>"
        "<rdf:Description rdf:about='' xmlns:xmp='http://ns.adobe.com/xap/1.0/' xmlns:dc='http://purl.org/dc/elements/1.1/' "
        "xmlns:s5='urn:s5-copilot:duolog:1.0/' s5:File='");
    n=clip_put(n,s->path+17);
    n=clip_put(n,"' s5:BytesHex='");
    n=clip_hex(n,(uint32_t)(s->bytes>>32));
    n=clip_hex(n,(uint32_t)s->bytes);
    n=clip_put(n,"' s5:G48='");
    n=clip_hex(n,tag_for(curve_id));
    n=clip_put(n,"' s5:Gamut='V-Gamut' xmp:Label='");
    n=clip_put(n,name);
    n=clip_put(n,"'><dc:subject><rdf:Bag><rdf:li>");
    n=clip_put(n,name);
    return clip_put(n,"</rdf:li><rdf:li>V-Gamut</rdf:li></rdf:Bag></dc:subject></rdf:Description></rdf:RDF></x:xmpmeta>\n");
}
static unsigned clip_write(const ClipScan *s) {
    char path[30];
    for (unsigned i=0;i<26;i++) path[i]=s->path[i];
    path[26]='X'; path[27]='M'; path[28]='P'; path[29]=0;
    unsigned n=clip_packet(s,clip_curve);
    if (n>=sizeof clip_xml || read8(RECORDING)) return CLIP_IO;
    if (clip_fs->file_exists(path)) return CLIP_EXISTS;
    if (read8(RECORDING) || !LOAD(registered) || clip_fs->write_all(path,clip_xml,n)) return CLIP_IO;
    static char check[sizeof clip_xml];
    uint32_t size=0;
    if (read8(RECORDING) || clip_fs->read_all(path,check,sizeof check,&size) || size!=n) return CLIP_IO;
    for (unsigned i=0;i<n;i++) if (check[i]!=clip_xml[i]) return CLIP_IO;
    SAVE(clip_saved_number,s->number);
    return CLIP_SAVED;
}
static void clip_job(void *ctx) {
    (void)ctx;
    clip_queued=0;
    if (!LOAD(registered) || read8(RECORDING) || clip_rec || !clip_phase) return;
    unsigned phase=clip_phase, valid=0, result=CLIP_AMBIGUOUS;
    ClipScan scan;
    for (unsigned d=0;d<2;d++) {
        if (!clip_scan(d,&scan)) continue;
        unsigned bit=1u<<d;
        valid|=bit;
        if (phase==CLIP_SETTLE) {
            for (unsigned j=0;j<sizeof scan;j++)
                ((volatile uint8_t *)&clip_after[d])[j]=((const uint8_t *)&scan)[j];
            continue;
        }
        if (phase==CLIP_VERIFY && (clip_ready&clip_sample&bit) &&
            clip_added(&clip_before[d],&scan) && clip_same(&clip_after[d],&scan)) {
            unsigned r=clip_write(&scan);
            if (result==CLIP_AMBIGUOUS || r!=CLIP_SAVED) result=r;
        }
        for (unsigned j=0;j<sizeof scan;j++)
            ((volatile uint8_t *)&clip_before[d])[j]=((const uint8_t *)&scan)[j];
    }
    if (read8(RECORDING)) { clip_ready=0; clip_phase=CLIP_IDLE; return; }
    clip_time=sys->tick_ms();
    if (phase==CLIP_SETTLE) {
        clip_sample=valid;
        clip_phase=CLIP_VERIFY;
        return;
    }
    clip_phase=CLIP_IDLE;
    clip_ready=valid;
    if (phase==CLIP_BASE) {
        if (!valid || clip_state!=CLIP_UNCERTAIN) clip_state=valid ? CLIP_READY : CLIP_IO;
        if (valid) clip_attempt=0;
        if (!valid && ++clip_attempt<3) clip_phase=CLIP_BASE;
    } else clip_state=valid ? result : CLIP_IO;
}
static void clip_tick(uint32_t now,uint32_t rec) {
    if (!clip_fs) return;
    uint32_t gen=LOAD(armed);
    if (rec) {
        if (!clip_rec && !gen && !clip_phase) { clip_ready=0; return; }
        if (!clip_rec) {
            clip_rec=1;
            clip_generation=gen;
            clip_curve=LOAD(armed_curve);
            clip_bad=!clip_ready || clip_phase || !gen || !clip_curve || clip_curve>LOG_CURVE_MAX;
            clip_phase=CLIP_IDLE;
            clip_state=CLIP_REC;
        }
        if (rec!=1 || gen!=clip_generation || LOAD(armed_curve)!=clip_curve ||
            !current_receipt(gen)) clip_bad=1;
        return;
    }
    if (clip_rec) {
        clip_rec=0;
        clip_time=now;
        if (clip_bad || gen!=clip_generation || LOAD(armed_curve)!=clip_curve) {
            clip_ready=0;
            clip_state=CLIP_UNCERTAIN;
        } else {
            clip_phase=CLIP_SETTLE;
            clip_state=CLIP_WAIT;
        }
    }
    if (!clip_phase && !gen) {
        clip_ready=0;
        clip_attempt=0;
        if (clip_state==CLIP_READY) clip_state=CLIP_OFF;
        return;
    }
    if (!clip_phase && !clip_ready && gen && clip_attempt<3 && current_receipt(gen)) {
        if (clip_state!=CLIP_UNCERTAIN) clip_state=CLIP_WAIT;
        clip_phase=CLIP_BASE;
        clip_time=now;
    }
    unsigned delay=clip_phase==CLIP_SETTLE ? 2000u : clip_phase==CLIP_VERIFY ? 600u : 400u;
    if (clip_phase && !clip_queued && now-clip_time>=delay) {
        clip_queued=1;
        if (clip_sched->post_deferred(0,S5_SCHED_PRIO_LOW,clip_job,0)) {
            clip_queued=0;
            clip_time=now;
            clip_state=CLIP_IO;
        }
    }
}
static void clip_status(void *ctx,char *buf,uint32_t cap) {
    (void)ctx;
    static const char *const states[]={"--","...","Ready","REC","XMP OK","G48 ?","File ?","I/O ?","XMP exists"};
    unsigned state=LOAD(clip_state);
    if (state==CLIP_SAVED) {
        char line[12];
        copy_label(line,sizeof line,"0000 XMP OK");
        unsigned number=LOAD(clip_saved_number);
        for (unsigned i=4;i;i--) { line[i-1]=(char)('0'+number%10u); number/=10u; }
        copy_label(buf,cap,line);
    } else copy_label(buf,cap,states[state]);
}
