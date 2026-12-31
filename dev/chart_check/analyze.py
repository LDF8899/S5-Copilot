"""Four-clip SwitchLog screen target analysis. Never writes to source files."""
import argparse, base64, csv, html, json, runpy, subprocess, sys
from pathlib import Path
from xml.etree import ElementTree as ET
import cv2 as cv
import numpy as np

HERE = Path(__file__).resolve().parent
CORNERS = np.float32([[72,72],[3768,72],[3768,2088],[72,2088]])
TIMES = (1.5, 3.0, 4.5)


def locate(y):
    """Match the four inward-facing L marks at multiple scales, then verify ID."""
    h,w = y.shape
    scale = min(1., 1440/w)
    small = cv.resize(y.astype('float32'),None,fx=scale,fy=scale,interpolation=cv.INTER_AREA)
    hh,ww = small.shape
    points=[]
    for right,bottom in [(0,0),(1,0),(1,1),(0,1)]:
        region = small[::-1 if bottom else 1, ::-1 if right else 1][:int(.44*hh),:int(.4*ww)].copy()
        best=(-1,None)
        for n in range(max(12,int(.018*ww)),int(.046*ww)+1,2):
            # 176-pixel square, corner at (24,24) in source chart coordinates.
            tmpl=np.zeros((176,176),np.float32)
            cv.line(tmpl,(24,24),(152,24),1,19)
            cv.line(tmpl,(24,24),(24,152),1,19)
            if not right and not bottom:
                cv.circle(tmpl,(79,79),15,1,-1)
            t=cv.resize(tmpl,(n,n),interpolation=cv.INTER_AREA)
            _,score,_,(x,z)=cv.minMaxLoc(cv.matchTemplate(region,t,cv.TM_CCOEFF_NORMED))
            if score>best[0]:
                best=(score,(x+24*n/176,z+24*n/176))
        if best[0]<.56:
            raise ValueError(f'白角定位失败，位置 {len(points)+1}，匹配度 {best[0]:.2f}')
        u,v=best[1]
        points.append(((ww-u if right else u)/scale,(hh-v if bottom else v)/scale))
    pts=np.float32(points)
    if not cv.isContourConvex(pts) or cv.contourArea(pts)<.19*w*h:
        raise ValueError('构图过小或角点顺序异常')
    M=cv.getPerspectiveTransform(CORNERS,pts)
    def med(x,z):
        q=cv.perspectiveTransform(np.float32([[[x,z]]]),M)[0,0]
        i,j=np.rint(q).astype(int)
        r=max(1,int(7*w/3840))
        if i<r or j<r or i+r>=w or j+r>=h: raise ValueError('卡号超出画面')
        return float(np.median(y[j-r:j+r+1,i-r:i+r+1]))
    bits=np.array([med(1830+60*j,67) for j in range(4)])
    if np.ptp(bits)<35 or med(127,127)-med(175,127)<35:
        raise ValueError('卡号或左上定位点不清楚')
    code=int((bits>(bits.min()+bits.max())/2) @ np.array([8,4,2,1]))
    return M,code,pts


def check_clip(path):
    info=json.loads(subprocess.check_output(['ffprobe','-v','error','-select_streams','v:0',
        '-show_entries','stream=width,height,pix_fmt,color_space,color_range,avg_frame_rate','-of','json',str(path)]))['streams'][0]
    if info.get('pix_fmt')!='yuv422p10le' or info.get('color_space')!='bt709' or info.get('color_range') not in ('pc','tv'):
        raise ValueError(f'{path.name} 需要标明范围和 BT.709 矩阵的 10-bit 4:2:2 原片，当前为 {info}')
    return info


def frame(path,info,sec):
    h,w=info['height'],info['width']
    raw=subprocess.check_output(['ffmpeg','-v','error','-ss',str(sec),'-noautorotate','-i',str(path),
        '-map','0:v:0','-frames:v','1','-pix_fmt','yuv422p10le','-f','rawvideo','-'])
    if len(raw)!=4*w*h: raise ValueError(f'{path.name} 缺少 {sec} 秒的帧')
    pixels=np.frombuffer(raw,'<u2')
    return [pixels[:w*h].reshape(h,w),*pixels[w*h:].reshape(2,h,w//2)]


def sample(planes,info,rois,M):
    # Sample 17 x 17 locations per patch in the native luma and chroma planes.
    g=np.linspace(.04,.96,17)
    u,v=np.meshgrid(g,g)
    xy=np.array([np.stack([x+(x1-x)*u,y+(y1-y)*v],axis=-1) for x,y,x1,y1 in rois],np.float32)
    xy=cv.perspectiveTransform(xy.reshape(len(rois),-1,2),M)
    px,py=np.rint(xy).astype(int).transpose(2,0,1)
    if px.min()<0 or py.min()<0 or px.max()>=info['width'] or py.max()>=info['height']:
        raise ValueError('色块超出画面')
    a,b,c=[np.median(p[py,px if j==0 else px//2],axis=1) for j,p in enumerate(planes)]
    tv=info['color_range']=='tv'
    y=(a-64)/876 if tv else a/1023
    cb,cr=(b-512)/(896 if tv else 1023),(c-512)/(896 if tv else 1023)
    return np.stack([y+1.5748*cr,y-.187324*cb-.468124*cr,y+1.8556*cb],axis=1)*1023


def overlay(y,M,rois):
    h,w=y.shape
    small=cv.resize(y.astype('float32'),(960,round(960*h/w)),interpolation=cv.INTER_AREA)
    a,b=np.percentile(small,[1,99])
    p=cv.cvtColor(np.clip((small-a)*218/max(b-a,1),0,218).astype('uint8'),cv.COLOR_GRAY2BGR)
    for x,z,r,t in rois:
        box=cv.perspectiveTransform(np.float32([[[x,z],[r,z],[r,t],[x,t]]]),M)[0]
        cv.polylines(p,[np.rint(box*960/w).astype('int32')],True,(70,245,150),1)
    return base64.b64encode(cv.imencode('.png',p)[1]).decode()


def curve_for(p,profiles):
    side=p.with_suffix('.XMP')
    if not side.is_file(): side=p.with_suffix('.xmp')
    if side.stat().st_size>4096: raise ValueError('XMP 过大')
    raw=side.read_bytes()
    if b'<!' in raw or b'\0' in raw: raise ValueError('XMP 格式异常')
    desc=ET.fromstring(raw).findall('.//{http://www.w3.org/1999/02/22-rdf-syntax-ns#}Description')
    if len(desc)!=1: raise ValueError('XMP 描述不唯一')
    attrs=desc[0].attrib
    get=lambda k: attrs.get('{urn:s5-copilot:duolog:1.0/}'+k)
    tag=get('G48')
    if (tag not in profiles or get('File')!=p.name.upper() or get('Gamut')!='V-Gamut'
        or get('BytesHex')!=f'{p.stat().st_size:016X}' or
        attrs.get('{http://ns.adobe.com/xap/1.0/}Label')!=profiles[tag]['name']):
        raise ValueError(f'{p.name} 与 XMP 不匹配')
    return tag


def run(paths,out,card=1,dat=None,sim=False):
    if len({p.resolve() for p in paths})!=4: raise ValueError('请给四段不同的原片')
    config=json.loads((HERE/'reference.json').read_text(encoding='utf8'))
    profiles=config['profiles']
    info=[check_clip(p) for p in paths]
    if any({k:v for k,v in i.items() if k!='color_range'}!={k:v for k,v in info[0].items() if k!='color_range'} for i in info):
        raise ValueError('拍摄规格不一致')
    if info[:2]!=info[2:]: raise ValueError('同组电平不一致')
    logs=''
    for p in (paths[::2] if not dat else paths):
        if any(p.with_suffix(ext).exists() for ext in ('.XMP','.xmp')):
            raise ValueError(f'原厂对照片有旁挂文件，请复核 {p.name}')
    if dat:
        if card!=1: raise ValueError('LP5 只用 01 号卡')
        proc=subprocess.run([sys.executable,'-X','utf8',str(HERE/'read-logprobe.py'),str(dat),'--lp5','--movies',*map(str,paths)],capture_output=True)
        logs=(proc.stdout+proc.stderr).decode('utf8','replace')
        if proc.returncode:raise ValueError(logs)
        title='LP5 · 标准与 V-Log'
    else:
        tags=[curve_for(p,profiles) for p in paths[1::2]]
        if tags[0]!=tags[1]:raise ValueError('B1 与 B2 的 G48 不同')
        tag=tags[0]; profile=profiles[tag]
        title=f'LP6 · V-Log 与 {profile["name"]} / {profile["version"]} / {tag}'
        movie_info=runpy.run_path(str(HERE/'read-logprobe.py'))['movie_info']
        records=[movie_info(p)[:5] for p in paths]
        if (len(set(records))!=1 or records[0][0]!='DC-S5' or records[0][2:4]!=('V-Log','V-Gamut')
                or not records[0][1] or not records[0][4] or info[0]!=info[1]):
            raise ValueError(f'LP6 需要相同 ISO、白平衡、原厂 V-Log / V-Gamut 标签和数据范围 {records}')
        logs=str(records[0])
    if sim:title='合成样片演示 · '+title
    rows=config['cards'][str(card)]
    rois=[r[1:] for r in rows]
    clips=[];thumbs=[];corners=[];raw=[]
    for p,i in zip(paths,info):
        values=[]
        for sec in TIMES:
            planes=frame(p,i,sec)
            M,code,pts=locate(planes[0])
            if code!=card:raise ValueError(f'{p.name} 检出 {code} 号卡，预期 {card}')
            corners.append(pts)
            rgb=sample(planes,i,rois,M)
            values.append(rgb)
            raw.extend([[p.name,sec,row[0],*px] for row,px in zip(rows,rgb)])
            if sec==3:thumbs.append(overlay(planes[0],M,rois))
        clips.append(np.array(values))
    clips=np.array(clips)
    a,b,c,d=np.median(clips,axis=1)
    shift=np.linalg.norm(np.array(corners)-corners[0],axis=2).max()
    repeat=np.stack([abs(a-c),abs(b-d)])
    drift=np.ptp(clips,axis=1)
    A,B=(a+c)/2,(b+d)/2
    def stats(v):return '中位 %.2f　P95 %.2f　最大 %.2f'%(*np.percentile(v,[50,95,100]),)
    summary=[f'{card:02} 号卡　{len(rows)} 色块　每段 1.5 / 3 / 4.5 秒各一帧',
             'A1 与 A2　'+stats(repeat[0]),'B1 与 B2　'+stats(repeat[1]),
             '段内三帧跨度　'+stats(drift),f'最大角点位移 {shift:.1f} 像素，需检查四张定位图。']
    extra=''
    report=[['patch','channel','A1','B1','A2','B2','B_minus_A','A_repeat','B_repeat']]
    if not dat:
        stock=np.array(config['stock']);target=np.array(profile['codes'])
        pred=np.interp(A,stock[6:],target[6:])
        ok=(np.minimum(a,c)>stock[6]+2)&(np.maximum(a,c)<stock[-1]-2)&(np.minimum(b,d)>target[6]+2)&(np.maximum(b,d)<target[-1]-2)
        report[0]+= ['G48_prediction','B_minus_prediction','usable']
        if not ok.any():raise ValueError('没有足够的未截断通道')
        summary.append(f'模型比较保留 {ok.sum()} / {ok.size} 个色块通道，剔除接近两端 2 码的值。')
        # All candidates use exactly the same mask and the same observed A values.
        alternatives={'原厂 V-Log 未改变':A,'XMP 对应曲线':pred}
        for other_tag,other in profiles.items():
            if other['name']==profile['name'] and other_tag!=tag:
                alternatives[other['version']+' / '+other_tag]=np.interp(A,stock[6:],other['codes'][6:])
        summary.append('同一批有效通道，分别对照以下假设（绝对误差越小越接近）')
        for key,value in alternatives.items():
            summary.append(key+'　'+stats(abs(B-value)[ok]))
        extra='<h3>每个色块与 XMP 预测的最大绝对差</h3><p>单位为 10-bit 码值。灰色表示至少一个通道接近端点。格子位置对应拍摄色卡。</p>'
        for j,row in enumerate(rows):
            cols=(12 if row[0].startswith('M') else 16) if card==1 else (8 if card==3 else 6)
            if row[0].endswith('C01'):
                extra+=f'<div style="display:grid;grid-template-columns:repeat({cols},1fr);gap:3px;margin-bottom:3px">'
            val=np.max(abs(B[j]-pred[j]))
            color=('#196450' if val<2 else '#94550c' if val<5 else '#993b38') if ok[j].all() else '#42515b'
            txt=f'{val:.1f}' if ok[j].all() else '—'
            extra+=f'<span title="{row[0]}" style="text-align:center;background:{color};font-size:clamp(9px,1.6vw,15px)">{txt}</span>'
            if row[0].endswith(f'C{cols:02}'):extra+='</div>'
        extra+='<p>绿色低于 2 码，橙色 2 至不足 5 码，红色 5 码以上。颜色仅用于定位异常，不是画质合格线。曲线预测相近时请结合重复误差判断，不能仅凭排序确认机内处理路径。</p>'
        if card==1:
            gr=np.array([r[0][0] in 'TB' for r in rows])
            for label,mask in [('灰阶',gr),('彩块',~gr)]:
                valid=ok&mask[:,None]
                if valid.any():summary.append(label+'绝对差　'+stats(abs(B-pred)[valid]))
    else:
        summary.append('标准与 V-Log 的差异包含全部格调处理，不能由差值认定矩阵。')
    for j,row in enumerate(rows):
        for q,ch in enumerate('RGB'):
            rec=[row[0],ch,a[j,q],b[j,q],c[j,q],d[j,q],(B-A)[j,q],*repeat[:,j,q]]
            if not dat:rec+=[pred[j,q] if ok[j,q] else '',(B-pred)[j,q] if ok[j,q] else '',int(ok[j,q])]
            report.append(rec)
    if out.resolve().is_relative_to(paths[0].resolve().parent) and 'DCIM' in [p.upper() for p in out.resolve().parts]:
        raise ValueError('请勿将报告写入原卡 DCIM')
    out.mkdir(parents=True,exist_ok=False)
    for file,content in [('patches.csv',report),('frames.csv',[['clip','second','patch','R','G','B'],*raw])]:
        with (out/file).open('w',encoding='utf-8-sig',newline='') as f:csv.writer(f).writerows(content)
    text='\n'.join(summary)
    print(title,text,sep='\n')
    thumbs=''.join(f'<h3>{s}　{html.escape(p.name)}　{idx["color_range"]}</h3><img src="data:image/png;base64,{pic}">' for s,p,idx,pic in zip(('A1','B1','A2','B2'),paths,info,thumbs))
    page=f"""<!doctype html><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>{title}</title>
<style>body{{margin:auto;max-width:960px;padding:3vw;font:16px/1.7 'Microsoft YaHei',sans-serif;background:#101921;color:#e6eef4}}h3,a{{color:#88e4ca}}pre{{padding:18px;white-space:pre-wrap;background:#172832;font:inherit}}img{{width:100%}}</style>
<small>SWITCHLOG　 /　 DC-S5　 ·　 10-bit RGB 码值</small><h1>{title}</h1><pre>{text}</pre>
<p>先核对绿框是否在各块中心。定位图仅为拉伸亮度的灰度预览。统计来自原始 YCbCr 采样区中位数，按各片范围和 BT.709 矩阵转换到 RGB，未经显示变换。未自动对齐曝光，未测量绝对色差。定位漂移、屏幕频闪或设置变化均会影响结果。</p>
{extra}<a href="patches.csv">逐块对照</a>　<a href="frames.csv">逐帧读数</a>{thumbs}<details><summary>拍摄信息与诊断记录</summary><pre>{html.escape(logs)}</pre></details>"""
    (out/'报告.html').write_text(page,encoding='utf8')
    return report


if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('movies',nargs=4,type=Path)
    ap.add_argument('--lp5',type=Path,metavar='DAT')
    ap.add_argument('--card',type=int,choices=(1,3,8),default=1)
    ap.add_argument('--out',type=Path,required=True)
    args=ap.parse_args()
    try:run(args.movies,args.out,args.card,args.lp5)
    except (ValueError,OSError,subprocess.CalledProcessError,ET.ParseError) as exc:ap.error(str(exc))
