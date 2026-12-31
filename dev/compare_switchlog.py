"""Compare compiled-source SwitchLog G48 profiles to manufacturer functions."""
from pathlib import Path
import csv, json, math
import numpy as np
from PIL import Image, ImageDraw, ImageFont
from logcurve_fit import CURVES, STOCK_D48
from resolve_switchlog import LIGHT,tables,vlog
OUT=Path(__file__).resolve().parents[1]/'build'/'SwitchLog-Curves'
OUT.mkdir(exist_ok=True,parents=True)
end=float(np.log2(LIGHT[-1]/.18))
ev=np.r_[np.arange(-10,6.411,.01).round(2),end]
L=.18*2**ev
L[-1]=LIGHT[-1]
stops=np.arange(-8,7)
data=[]
def series(fn,x):
    return np.array([fn(v)*1023 for v in x])
def output(x):
    return np.interp(x,LIGHT,y*1023)
def rnd(x):
    return np.round(x,5).tolist()
profiles=list(tables())+[('7E6FB96A','Panasonic V-Log','VLog',np.r_[0,np.cumsum(STOCK_D48)]/4092)]
refs=CURVES+[('Panasonic V-Log',lambda l:float(vlog(l)),1.)]
with (OUT/'curves.csv').open('w',encoding='utf-8-sig',newline='') as f:
    w=csv.writer(f)
    w.writerow(['profile','g48','input_EV','linear','G48_code','reference_code_unclipped','reference_code_k','difference','fit_residual'])
    for (tag,name,slug,y),(ref,fn,k) in zip(profiles,refs):
        assert name==ref
        a,b,c=output(L),series(fn,L),series(fn,L*k)
        assert np.all(np.diff(a)>=0) and np.allclose(output(LIGHT),y*1023)
        for row in zip(ev,L,a,b,c,a-b,a-c): w.writerow([name,tag,*[round(float(z),9) for z in row]])
        l=.18*2.**stops
        actual,standard=np.diff(output(l)),np.diff(series(fn,l))
        assert abs(actual.sum()-(output(l[-1])-output(l[0])))<1e-7
        anchors=np.array([0,.18,.9,LIGHT[-1]])
        aa,bb=output(anchors),series(fn,anchors)
        data.append(dict(name=name,tag=tag,k=k,a=rnd(a),b=rnd(b),c=rnd(c),actual=rnd(actual),standard=rnd(standard),aa=rnd(aa),bb=rnd(bb)))
        i=np.argmax(abs(a-c))
        print(name,'gray',round(aa[1],2),round(bb[1],2),'residual',round((a-c)[i],3),'at',round(ev[i],2),'stops',np.round(actual[[4,7,8,13]],1))
with (OUT/'stops.csv').open('w',encoding='utf-8-sig',newline='') as f:
    w=csv.writer(f);w.writerow(['profile','EV_from','EV_to','G48_codes','reference_codes','delta'])
    for r in data:
        for i,a,b in zip(stops.tolist(),r['actual'],r['standard']): w.writerow([r['name'],i,i+1,a,b,round(a-b,5)])
bg='#10161d'; panel='#17212b'; ink='#f0f4f7'; pale='#a6bac7'; grid='#33414e'; orange='#ffa05f'; blue='#74d9f2'; mint='#8de3bd'
s=2
def canvas(w,h):
    global im,d
    im=Image.new('RGB',(w*s,h*s),bg);d=ImageDraw.Draw(im)
from functools import lru_cache
@lru_cache(None)
def font(size,bold):
    return ImageFont.truetype('C:/Windows/Fonts/msyh'+('bd' if bold else '')+'.ttc',size*s)
def text(x,y,t,size=17,color=ink,anchor='lm',bold=False):
    d.text((x*s,y*s),str(t),color,font(size,bold),anchor=anchor)
def line(x1,y1,x2,y2,c=grid,w=1):
    d.line((x1*s,y1*s,x2*s,y2*s),c,width=int(w*s))
def rect(x,y,x2,y2,c):
    d.rectangle((x*s,y*s,x2*s,y2*s),fill=c)
def save(name):
    im.resize((im.width//s,im.height//s),Image.Resampling.LANCZOS).save(OUT/name)
def header(t,sub):
    text(48,37,'SWITCHLOG     /     DC-S5     +     G48                                            10-BIT     /     18% GRAY = 0 EV',15,mint,bold=True)
    text(48,87,t,34,bold=True);text(48,135,sub,18,pale)
def tick(k):return ('+' if k>0 else '')+str(k)
def curve(v,x,y,w,h,lo,hi,color,dash=False):
    pts=[(int((x+w*(e+10)/(end+10))*s),int((y+h*(hi-u)/(hi-lo))*s)) for e,u in zip(ev,v)]
    if dash:
        for i in range(0,len(pts)-1,45):d.line(pts[i:i+25],color,width=4)
    else:d.line(pts,color,width=5,joint='curve')
canvas(1500,1510)
header('相同曝光下，SwitchLog 和原厂公式差多少？','横轴为相对 18% 灰的曝光档数。左图读输出码值，右图放大差异。每行使用相同坐标，虚线与实线重合表示接近。')
text(48,187,'曲线   /   18% 灰',18,ink,bold=True)
text(350,187,'实线  G48',18,orange,bold=True);text(505,187,'虚线  原厂公式',18,blue,bold=True)
text(935,187,'橙色  G48 − 原厂',18,orange,bold=True);text(1170,187,'绿色  扣除 k 缩放后残差',18,mint,bold=True)
for n,r in enumerate(data[:7]):
    top=220+n*167
    rect(32,top,1468,top+158,panel)
    text(48,top+31,r['name'],21,bold=True)
    text(48,top+72,f"{r['aa'][1]:.1f}",23,orange,bold=True);text(136,top+72,'/',18,pale);text(161,top+72,f"{r['bb'][1]:.1f}",23,blue,bold=True)
    text(48,top+119,f"k = {r['k']:.2f}    {math.log2(r['k']):+.2f} EV",16,pale)
    a,b,c=[np.array(r[k]) for k in 'abc']
    for x,w,lo,hi,ys in [(348,494,0,1040,[0,512,1023]),(934,494,-26,6,[-20,-10,0,5])]:
        y=top+17;h=110
        for v in ys:
            py=y+h*(hi-v)/(hi-lo);line(x,py,x+w,py,'#667886' if v==0 else grid);text(x-10,py,v,13,pale,'rm')
        for v in (-10,-8,-6,-4,-2,0,2,4,6):
            px=x+w*(v+10)/(end+10);line(px,y,px,y+h,'#667886' if v==0 else grid);text(px,y+h+15,tick(v),13,pale,'mm')
        if x==348:
            curve(a,x,y,w,h,lo,hi,orange);curve(b,x,y,w,h,lo,hi,blue,True)
        else:
            curve(a-b,x,y,w,h,lo,hi,orange);curve(a-c,x,y,w,h,lo,hi,mint,True)
text(48,1420,'k = 1 时，两条差值线重合。负值表示在相同线性输入下，插件输出的码值更低。右端为 S5 网格上限 +6.416 EV。',17)
text(48,1460,'曲线表插值模型  /  原厂公式不截顶，Canon、Nikon 末端理论值可超过 1023  /  未计入实际机内处理、噪声或压缩。',16,pale)
save('01-compare.png')
canvas(1500,1100)
header('每增加一档曝光，分到了多少码值？','每格是相邻两档的输出码值之差，取整显示。上行为机内表模型，下行为品牌公式。底色越亮，分配的码值跨度越大。')
x0=283;cw=83
for i,t in enumerate(stops[:-1]):text(x0+i*cw+cw/2,193,tick(t)+'→'+tick(t+1),15,ink,'mm',True)
for n,r in enumerate(data):
    y=220+n*94
    text(40,y+35,r['name'],17,ink,bold=True)
    for j,key in enumerate(('actual','standard')):
        text(270,y+20+j*40,('G48','公式')[j],14,(orange,blue)[j],'rm',True)
        for i,val in enumerate(r[key]):
            u=min(1,val/112);color=tuple(int(a+(b-a)*u) for a,b in zip((27,39,53),(95,220,190)))
            x=x0+i*cw; yy=y+j*40
            rect(x+1,yy,x+cw-2,yy+38,color)
            text(x+cw/2,yy+18,round(val),19,ink if u<.44 else '#081c21','mm',True)
line(x0+8*cw-1,211,x0+8*cw-1,961,orange,2)
text(40,1005,'橙色竖线为 18% 中灰。最后一组是松下原厂 V-Log G48 对照。每档跨度更大不等于动态范围更大或噪声更低。',17)
text(40,1046,'输入 L = 0.18 × 2^EV   /   采用完整档区间 −8 至 +6 EV   /   10-bit 全范围，未做最终整数编码量化。',16,pale)
save('02-stops.png')
template=Path(__file__).with_name('switchlog_curve_view.html')
if template.exists():
    (OUT/'曲线对比.html').write_text(template.read_text(encoding='utf8').replace('/*DATA*/',json.dumps(dict(ev=rnd(ev),rows=data),ensure_ascii=False)),encoding='utf8')
