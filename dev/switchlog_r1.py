"""R1 video-only experiment. Generate a separate source tree, never edit the release."""
from pathlib import Path
import csv, re, shutil
import numpy as np
from logcurve_fit import CURVES, STOCK_W48, fnv_shadow, fit_grid
from resolve_switchlog import tables, LIGHT

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent / 'build' / 'SwitchLog-R1'
SRC = ROOT / 'source' / 'dev'

def refit(index, f, old):
    if index < 2:
        return old.copy()
    if index == 2:
        # Minimax first positive knot, preserving black and every knot from 8 on.
        x = np.linspace(0, LIGHT[8], 32769)
        target = np.array([4092*f(v) for v in x])
        def score(q):
            err = np.interp(x,LIGHT[6:9],[old[6],q,old[8]]) - target
            return (abs(err).max(),np.mean(err**2))
        y = old.copy()
        y[7] = min(range(max(old[6]+1,old[8]-323),min(old[6]+323,old[8]-1)+1),key=score)
        return y
    def goal(x):
        value = 1023*f(x)
        # C1 quadratic shoulder over final 2*(analytic peak - 1022.5) codes.
        if index in (4,5):
            peak = 1023*f(LIGHT[-1])
            width = 2*(peak-1022.5)
            start = peak-width
            if value>start:
                value -= .5*(value-start)**2/width
        return value/1023
    result = fit_grid(goal,LIGHT,1.,rad=100)
    if result is None:
        raise ValueError('no feasible fit')
    y = result[0].copy()
    if index in (4,5):
        y[-1] = 4090
    # Preserve below-black response, including the exact black anchor.
    y[:7] = old[:7]
    return y

def report(stats, curves):
    h = '<table><tr><th>模式</th><th>旧中灰 → R1</th><th>原厂中灰</th><th>全段峰值 旧 → R1</th><th>−3 到 +5 EV 峰值 旧 → R1</th></tr>'
    for row,(_,f,_) in zip(stats,CURVES):
        name,_,_,*v=row
        line=[name,f'{v[0]:.2f} → {v[6]:.2f}',f'{1023*f(.18):.2f}',f'{v[2]:.2f} → {v[8]:.2f}',f'{v[4]:.2f} → {v[10]:.2f}']
        h+='<tr>'+''.join(f'<td>{u}</td>' for u in line)+'</tr>'
    s='<svg viewBox="0 0 960 590" xmlns="http://www.w3.org/2000/svg" fill="#c1d2db" font-size="14">'
    for i,(name,x,a,b) in enumerate(curves):
        y=34+i*108
        s+=f'<text x="4" y="{y+36}">{name}</text>'
        for v in (-20,-10,0,5):
            yy=y-3*v
            s+=f'<path stroke="#40515e" d="M185 {yy}H940"/><text x="175" y="{yy+5}" text-anchor="end">{v}</text>'
        for ev in range(-10,7,2):
            xx=185+46*(ev+10)
            s+=f'<path stroke="#314554" d="M{xx} {y-15}v75"/>'
            if i==4:s+=f'<text x="{xx}" y="559" text-anchor="middle">{ev}</text>'
        for val,color in [(a,"#ffa262"),(b,"#83e4cb")]:
            pts=' '.join(f'{185+46*(e+10):.1f},{y-3*m:.1f}' for e,m in zip(x[::60],val[::60]))
            s+=f'<polyline fill="none" stroke="{color}" stroke-width="2.2" points="{pts}"/>'
    template=(HERE/'switchlog_r1_report.html').read_text(encoding='utf8')
    (ROOT/'R1研究报告.html').write_text(template.replace('REPLACE_TABLE',h+'</table>').replace('REPLACE_SVG',s+'</svg>'),encoding='utf8')

def make():
    SRC.mkdir(exist_ok=True,parents=True)
    for name in ('lc3curve_multi.c','lc3curve_clips.h','test_duolog.c','test-switchlog.py',
                 'test-resolve-switchlog.py','logcurve_fit.py','isp_gamut.py','resolve_switchlog.py',
                 'import_switchlog.py','resolve_match.py','resolve_guide.html'):
        shutil.copyfile(HERE/name,SRC/name)
    def change(file,a,b):
        p=SRC/file
        s=p.read_text(encoding='utf8')
        assert a in s,(file,a)
        p.write_text(s.replace(a,b),encoding='utf8')
    header=(HERE/'lc3curve_curves.h').read_text(encoding='utf8')
    stats=[]
    curves=[]
    unique=set()
    for i,((name,f,k),(tag,label,slug,values)) in enumerate(zip(CURVES,tables())):
        assert name==label
        old=np.rint(values*4092).astype(int)
        y=refit(i,f,old)
        d=np.diff(y)
        assert y[0]==0 and y[-1]<=4092 and min(d)>=0 and max(d)<=323 and min(d[6:])>0
        assert np.array_equal(y[:7],old[:7])
        new=f'{fnv_shadow(STOCK_W48,d):08X}'
        assert new not in unique
        unique.add(new)
        def gray(t):return np.interp(.18,LIGHT,t)/4
        assert abs(gray(y)-1023*f(.18))<.12
        if new!=tag:
            for source in ['import_switchlog.py','resolve_match.py']:
                change(source,tag,new)
            def row(z): return '{'+', '.join(map(str,np.diff(z)))+'}'
            assert header.count(row(old))==1
            header=header.replace(row(old),row(y)).replace(tag,new)
        if i>=3:
            prev=f'{gray(old):.0f} / {-np.log2(k):+.2f} EV'
            assert prev in header
            header=header.replace(prev,f'{gray(y):.0f} / +0.00 EV')
            change('resolve_guide.html',f',{gray(old):.0f},'+['.29','.18','.18','.09'][i-3]+']',f',{gray(y):.0f},0]')
        x=np.unique(np.r_[np.linspace(-10,np.log2(LIGHT[-1]/.18),60001),np.log2(LIGHT[7:]/.18)])
        t=.18*2**x
        original=np.array([1023*f(v) for v in t])
        def metrics(z):
            err=np.interp(t,LIGHT,z)/4-original
            mid=abs(err[(x>=-3)&(x<=5)])
            return [gray(z),z[-1]/4,np.max(abs(err)),x[np.argmax(abs(err))],np.max(mid),np.sqrt(np.mean(err**2))]
        a,b=metrics(old),metrics(y)
        if i>=2: assert b[2]<a[2] and b[4]<=a[4]+1e-6
        if i>=2:
            curves.append((name,x,np.interp(t,LIGHT,old)/4-original,np.interp(t,LIGHT,y)/4-original))
        stats.append([name,tag,new,*a,*b])
        print(name,tag,new,np.round(a,3),np.round(b,3))
    report(stats, curves)
    (SRC/'lc3curve_curves.h').write_text(header,encoding='utf8')
    fields=['gray','end','peak_abs','peak_ev','peak_minus3_plus5','rms_ev']
    with (ROOT/'compare.csv').open('w',encoding='utf-8-sig',newline='') as fp:
        w=csv.writer(fp);w.writerow(['name','old_tag','new_tag',*['old_'+a for a in fields],*['new_'+a for a in fields]]);w.writerows(stats)
    change('lc3curve_multi.c','"SwitchLog"','"SwitchLog R1"')
    for file in ('resolve_switchlog.py','resolve_match.py','resolve_guide.html'):
        change(file,'SwitchLog','SwitchLogR1')
    for file in ('resolve_match.py','resolve_guide.html','test-resolve-switchlog.py'):
        change(file,'SWITCHLOG','SWITCHLOGR1')
    change('resolve_guide.html','<main>','<main><p><strong>仅用于 R1 视频。旧版素材请用旧工具。Sony 和 DJI 的深暗部仍有偏差，不能用全局曝光补偿消除。</strong></p>')
    change('test-switchlog.py',"root/'AIDIAG/Luminol/sdk/include'","root.parents[2]/'AIDIAG/Luminol/sdk/include'")
if __name__=='__main__':make()
