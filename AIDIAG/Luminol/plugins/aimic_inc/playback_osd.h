/* DC-S5 960x640 playback RAW detail. Match only calibrated binary glyphs.
 * No firmware pointers are followed. Unknown display layouts return zero. */
#ifndef LUMI_PB_OSD_H
#define LUMI_PB_OSD_H
#include <stdint.h>
/* One UI owner. A navigation edge invalidates the generation even if the
 * user returns to the same photo between two samples. Unsigned tick wrap is OK. */
typedef struct {
    uint32_t id,screen,edges,generation,since,last;
    unsigned samples,stable;
} PbTracker;
static inline unsigned pb_observe(PbTracker *t,uint32_t id,uint32_t screen,
                                  uint32_t edges,uint32_t now){
    if(!id||id!=t->id||screen!=t->screen||edges!=t->edges||now-t->last>350u){
        if(t->id||id){if(!++t->generation)++t->generation;}
        t->id=id;t->screen=screen;t->edges=edges;t->since=now;t->last=now;
        t->samples=id?1u:0u;t->stable=0;
        return 0;
    }
    if(now-t->last>=80u){
        t->last=now;
        if(t->samples<4)t->samples++;
        t->stable=t->samples>=3&&now-t->since>=200u;
    }
    return t->stable?t->generation:0;
}
static unsigned pb_lit(const volatile uint8_t *fb,unsigned x,unsigned y){
    const volatile uint8_t *p=fb+4096u*y+4u*x;
    return p[0]>100u&&p[3]>140u;
}
static uint32_t pb_rect(const volatile uint8_t *fb,unsigned x,unsigned y,unsigned w,unsigned h){
    uint32_t hash=2166136261u;
    for(unsigned r=0;r<h;r++)for(unsigned c=0;c<w;c++)
        hash=(hash^pb_lit(fb,x+c,y+r))*16777619u;
    return hash;
}
static unsigned pb_column(const volatile uint8_t *fb,unsigned x){
    for(unsigned y=578;y<611;y++)if(pb_lit(fb,x,y))return 1;
    return 0;
}
static unsigned pb_detail_id(const volatile uint8_t *fb){
    if(!fb||pb_rect(fb,41,575,27,36)!=0xdbc5b34du|| /* slot 1 */
       pb_rect(fb,605,150,80,40)!=0x10816876u|| /* RAW */
       pb_rect(fb,185,112,62,65)!=0xbe667ffdu|| /* no video play glyph */
       pb_rect(fb,287,575,16,36)!=0xbf8f30cdu)return 0;
    unsigned number=0,count=0;
    for(unsigned x=215;x<403;){
        if(!pb_column(fb,x)){x++;continue;}
        unsigned start=x++;
        while(x<403&&pb_column(fb,x))x++;
        uint32_t v=pb_rect(fb,start,578,x-start,33);
        if(count++==3){if(v!=0xd5f3104du)return 0;continue;}
        if(count>8)return 0;
        number*=10;
        switch(v){
            case 0xec861cf9u:case 0x654aaafbu:break;
            case 0x62296eadu:number++;break;
            case 0xfd2c4cd0u:case 0x06dade66u:number+=2;break;
            case 0xd9a1909au:number+=5;break;
            case 0x7522dea2u:number+=6;break;
            case 0x3be9ad4bu:number+=9;break;
            default:return 0;
        }
    }
    return count==8&&number>=1000000u&&number%10000u?number:0;
}
#endif
