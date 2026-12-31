"""Linux/WSL host checks for the actual PB1 arrays and badge layout, without a camera SDK."""
import argparse
from pathlib import Path
import subprocess
import tempfile
from log_marks import header, LABELS

root = Path(__file__).resolve().parent
source = (root / 'lc3curve_multi.c').read_text(encoding='utf-8')
assert header() == (root / 'lc3curve_marks.h').read_text(encoding='utf-8')


def cut(start, end):
    i = source.index(start)
    return source[i:source.index(end,i)]


test = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "lc3curve_curves.h"
#define S5_HOST_TEST
#define COUNT(a) (sizeof(a)/sizeof((a)[0]))
#define LOG_CURVE_MAX (LOG_CURVE_TOTAL-1)
#define S5_UI_COL_AMBER 1
#define S5_UI_COL_DARK 2
static int factor, draws, strokes;
static int measure(uint8_t size,const char *s) { return (size ? factor : 9)*(int)strlen(s); }
static void text(int x,int y,uint8_t size,uint8_t ink,const char *s) {
    assert(ink && x>=0 && x+measure(size,s)<=96 && y>=0 && y<48);
    ++draws;
}
static void rect(int x,int y,int w,int h,int pad,uint32_t color) {
    assert(x>=0 && x+w<=96 && y>=0 && y+h<=48 && pad==0 && color);
    ++strokes;
}
static int surface_height(void) { return 768; }
static int live_letters(int h,const char *a,const char *b,int wa,int wb,uint32_t right,uint32_t color) {
    assert(h==774 && a[0] && b[0] && wa>0 && wb>0 && right==96 && color);
    draws+=2;
    return 1;
}
static const struct {
    int (*gfx_measure_text)(uint8_t,const char *);
    void (*gfx_draw_text)(int,int,uint8_t,uint8_t,const char *);
    void (*gfx_fill_rrect)(int,int,int,int,int,uint32_t);
} stub={measure,text,rect}, *ui=&stub;
"""
test += cut('#define RAYS(', 'typedef void (*GlyphFn)')
test += cut('static const char *name_for(', 'static int matches_stock')
test += cut('static const char *short_name(uint32_t c) {', 'static uint32_t q_mask(')
test += cut('static int text_at(', 'static void box(')
test += cut('static void ray(', '/* DC-S5 2.90 PB1')
test += cut('static uint32_t positive_f32(', 'static int live_letters(')
test += cut('static int badge_for(', 'static int badge(')
test += r"""
#define LOAD(x) (x)
#define DIAL 1
#define TIMER 2
#define MOVIE 13
#define MODES_CHECKED 4
static uint32_t armed_curve, photo_seq, armed=1, photo_seen=1, first_ok=1, photo_ms;
static uint32_t photo_token=1, photo_task=1, photo_dial=2, photo_result, photo_modes=MODES_CHECKED;
static uint32_t read8(unsigned addr) { assert(addr==DIAL); return photo_dial; }
static uint32_t read32(unsigned addr) { assert(addr==TIMER); return 200u; }
static int still_dial(unsigned d) { return d!=MOVIE; }
static int own_calls(void) { return 1; }
static int plain_source(void) { return 1; }
"""
test += cut('static int photo_status(', 'static int photo_ready(')
test += r"""
int main(void) {
    assert(!marks[0]);
    for (unsigned i=1;i<COUNT(marks);++i) {
        armed_curve=i;
        assert(lut_photo_confirmed()==(i==1));
        const Glyph *g=marks[i];
        assert(g->width==37 && g->height==15 && g->format==11 && g->count==3);
        for (factor=10;factor<=17;++factor) {
            draws=strokes=0;
            assert(badge_for(i,48,0,1) && draws==2 && strokes>0);
        }
        for (unsigned l=0;l<g->count;++l) {
            const MarkPath *p=g->layer[l]->path;
            assert(g->layer[l]->color==7);
            int open=0;
            unsigned n=0;
            for (unsigned j=0;j<p->n;++j) {
                unsigned op=p->cmd[j];
                assert(op==0 || op==2 || op==4 || op==10);
                assert(open==(op!=2));
                open=op!=0;
                putchar(op==2?'M':op==4?'L':op==10?'Q':'Z');
                for (unsigned k=0;k<(op==10?4u:op?2u:0u);++k) {
                    assert(n<194);
                    float v=p->xy[n++];
                    assert(v>=0 && v<=(k%2?15:37));
                    printf(" %.4f",v);
                }
            }
            assert(!open && n);
        }
        puts("");
    }
    for (unsigned w=1;w<=120;w++) {
        uint32_t bits=line_scale(w,60);
        float f;
        memcpy(&f,&bits,sizeof(f));
        assert(f>0 && f<=1 && f*w<=60.001f && f*w>(w<60?w:60)-0.04f);
    }
}
"""
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--svg',type=Path)
args=parser.parse_args()
with tempfile.TemporaryDirectory() as tmp:
    exe=Path(tmp)/'test'
    subprocess.run(['gcc','-std=c11','-Wall','-Wextra','-Werror','-I',str(root),
                    '-fsanitize=address,undefined','-no-pie','-x','c','-','-o',str(exe)],
                   input=test,text=True,check=True)
    paths=subprocess.check_output([exe],text=True).splitlines()
assert len(set(paths))==7
labels=[('ARRI','LogC3'),*LABELS]
names = (root/'lc3curve_curves.h').read_text().split('log_curve_labels[LOG_CURVE_TOTAL] = {')[1].split('};')[0].splitlines()[1:]
for i,(brand,curve) in enumerate(labels[1:],2):
    assert f'"{brand} {curve}"'.lower() in names[i].lower()
if args.svg:
    svg=['<svg xmlns="http://www.w3.org/2000/svg" width="920" height="396" viewBox="0 0 920 396">',
         '<rect width="920" height="396" fill="#16191e"/>']
    for i,path in enumerate(paths):
        x,y=16+224*(i%4)+112*(i//4),16+188*(i//4)
        svg.append(f'<rect x="{x}" y="{y}" width="216" height="176" rx="6" fill="#282c32"/>')
        svg.append(f'<path transform="translate({x+30} {y+24}) scale(4.9)" fill="white" d="{path}"/>')
        svg.append(f'<rect x="{x+60}" y="{y+112}" width="96" height="46" rx="3" fill="#ffb316"/>')
        svg.append(f'<path transform="translate({x+76} {y+121}) scale(2)" fill="#101010" d="{path}"/>')
    svg.append('</svg>')
    args.svg.write_text('\n'.join(svg))
print("PASS: 7 PB1 marks, 21 bounded paths, 56 Q layouts and 120 HUD scales")
