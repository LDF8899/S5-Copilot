"""Offline k=1 comparison only. Never emit firmware tables."""
import math,csv
from pathlib import Path
from functools import lru_cache
import numpy as np
from PIL import Image,ImageDraw,ImageFont
from logcurve_fit import CURVES,fit_grid
from resolve_switchlog import LIGHT,tables
out=Path(__file__).resolve().parents[1]/'build'/'SwitchLog-k1'
out.mkdir(exist_ok=True,parents=True)
S=2;bg='#101922';panel='#192632';white='#eff5fa';pale='#b3c4cf';teal='#59dfc1';orange='#ffaf62';red='#ff8680';grid='#374957'
im=Image.new('RGB',(1360*S,1360*S),bg);d=ImageDraw.Draw(im)
@lru_cache(None)
def font(n,b):return ImageFont.truetype('C:/Windows/Fonts/msyh'+('bd' if b else '')+'.ttc',n*S)
def t(x,y,v,n=18,c=white,b=False,an='lm'):d.text((x*S,y*S),str(v),c,font(n,b),anchor=an)
def line(x,y,a,b,c=grid,w=1):d.line((x*S,y*S,a*S,b*S),c,width=w*S)
def box(x,y,a,b,c):d.rectangle((x*S,y*S,a*S,b*S),c)
def dot(x,y,c):d.ellipse(((x-4)*S,(y-4)*S,(x+4)*S,(y+4)*S),c)
def plot(x,y,w,h,limits,xt,yt,funcs):
    left,right,low,high=limits
    X=lambda e:x+w*(e-left)/(right-left)
    Y=lambda a:y+h*(high-a)/(high-low)
    for j in yt:
        line(x,Y(j),x+w,Y(j),red if j==1023 else grid)
        t(x-8,Y(j),j,14,red if j==1023 else pale,False,'rm')
    for j in xt:
        line(X(j),y,X(j),y+h)
        t(X(j),y+h+18,('+' if j>0 else '')+str(j),14,pale,False,'mm')
    for k in (0,1,2):
        pts=[(round(X(e)*S),round(Y(v)*S)) for e,v in zip(funcs[0],funcs[k+1])]
        if k==2:
            for z in range(0,len(pts)-1,34):d.line(pts[z:z+19],white,width=2*S)
        else:d.line(pts,[orange,teal][k],width=4*S,joint='curve')
    return X,Y
t(42,35,'SWITCHLOG    /    G48                                     INPUT SCALE    ·    k = 1',16,teal,True)
t(42,86,'取消输入缩放，哪一段会先遇到限制？',38,white,True)
t(42,140,'橙线   当前插件',20,orange,True);t(270,140,'绿线   取消缩放后重拟合',20,teal,True);t(605,140,'白色虚线   原厂公式',20,white,True);t(935,140,'横轴   EV      /      纵轴   10-bit 码值',17,pale)
t(46,197,'中灰怎么变',20,white,True);t(365,197,'完整区间   ·   0 EV 为 18% 灰',20,white,True);t(898,197,'局部放大   ·   注意纵轴刻度',20,white,True)
end=math.log2(LIGHT[-1]/.18)
with (out/'k1.csv').open('w',encoding='utf-8-sig',newline='') as file:
    w=csv.writer(file);w.writerow(['profile','EV','current','k1_refit','reference_unclipped'])
    for j,((tag,name,slug,y),(ref,f,k)) in enumerate(zip(list(tables())[3:],CURVES[3:])):
        assert name==ref
        fit,delta,_,_=fit_grid(f,LIGHT,1,rad=100)
        assert delta.min()>=0 and delta.max()<=323 and fit.max()<=4092
        def values(e):
            l=.18*2.**e
            return [e,np.interp(l,LIGHT,1023*y),np.interp(l,LIGHT,fit/4),np.array([1023*f(z) for z in l])]
        e=np.unique(np.r_[np.linspace(-10,end,4200),np.log2(LIGHT[7:]/.18),0.,-4.,-5.])
        v=values(e)
        for row in zip(*v):w.writerow([name,*[round(float(a),7) for a in row]])
        _,a,b,c=values(np.array([0.,end]))
        dark=j in (0,3)
        i=np.argmax(abs(v[2]-v[3]))
        print(name,a,b,c,'maxerr',v[2][i]-v[3][i],e[i],'actual maxdelta',delta.max())
        top=224+248*j
        box(26,top,1334,top+234,panel)
        t(45,top+32,name,24,white,True)
        t(45,top+78,f'{a[0]:.1f}',27,orange,True);t(142,top+78,'→',25,pale);t(188,top+78,f'{b[0]:.1f}',27,teal,True)
        t(45,top+119,f'原厂中灰  {c[0]:.1f}',17,pale)
        t(45,top+154,f'输入比例  {k:.2f} → 1.00',17,pale)
        t(45,top+201,'暗部斜率受限' if dark else '高光接近上限',19,teal if dark else orange,True)
        plot(368,top+21,434,157,(-10,end,0,1050),[-10,-6,-2,0,2,4,6],[0,256,512,768,1023],values(np.linspace(-10,end,1300)))
        if dark:
            plot(899,top+21,402,138,(-6,-2.5,90,250),[-6,-5,-4,-3],[100,150,200,250],values(np.linspace(-6,-2.5,1000)))
            t(899,top+209,f'约 {e[i]:.2f} EV，绿线比原厂低 {abs(v[2][i]-v[3][i]):.1f} 码',17,white)
        else:
            plot(899,top+21,402,138,(5.9,end,946,1035),[5.9,6,6.1,6.2,6.3,6.4],[950,980,1010,1023],values(np.linspace(5.9,end,1000)))
            left,right=5.9,end
            for _ in range(50):
                mid=(left+right)/2
                if f(.18*2**mid)>1:right=mid
                else:left=mid
            print('over',end-mid)
            t(899,top+209,f'原厂末端 {c[1]:.1f}，绿线压到 1023',17,white)
t(42,1254,'只取消 k 缩放，保留 S5 的 48 段网格、项目单段增量上限 323 和 10-bit 输出上限 1023。',19,white)
t(42,1301,'曲线表离线模拟，原厂公式未截顶。绿线是可行拟合之一，实际固件未改动。网格末端约为 +6.416 EV。',17,pale)
im=im.resize((1360,1360),Image.Resampling.LANCZOS);im.save(out/'k1.png');im.thumbnail((850,850));im.save(out/'preview.png')
