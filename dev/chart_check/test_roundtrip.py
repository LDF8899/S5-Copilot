"""End-to-end synthetic 10-bit MOV tests. No camera or user recordings required."""
from pathlib import Path
import json, runpy, subprocess, sys, tempfile
import cv2 as cv
import numpy as np
from PIL import Image
DEV=Path(__file__).resolve().parents[1]
BUILD=DEV.parent/'build'
TOOL=BUILD/'SwitchLog-Check'
sys.path.insert(0,str(TOOL))
import analyze as a
cfg=json.loads((TOOL/'reference.json').read_text(encoding='utf8'))
tag='2532698C'
target=cfg['profiles'][tag]
assert target['name']=='Sony S-Log3' and target['version']=='R1'
W,H=960,540
def draw(card):
    src=np.array(Image.open(next((BUILD/'SwitchLog-Charts').glob(f'{card:02}-*.png'))).resize((W,H)))
    warp=cv.getPerspectiveTransform(np.float32([[0,0],[W,0],[W,H],[0,H]]),np.float32([[77,39],[891,48],[913,487],[60,509]]))
    return cv.warpPerspective(src,warp,(W,H)).astype(float)/255

def clip(p,rgb,std=False):
    y=rgb@np.array([.2126,.7152,.0722])
    cb=(rgb[:,:,2]-y)/1.8556
    cr=(rgb[:,:,0]-y)/1.5748
    Y=64+876*y if std else 1023*y
    planes=[Y,*[512+(896 if std else 1023)*(ch[:,::2]+ch[:,1::2])/2 for ch in [cb,cr]]]
    raw=b''.join(np.rint(r).clip(0,1023).astype('<u2').tobytes() for r in planes)
    gamma,gamut=('STANDARD','BT.709') if std else ('V-Log','V-Gamut')
    xml=f'<root><ModelName>DC-S5</ModelName><ISOSensitivity>640</ISOSensitivity><CaptureGamma>{gamma}</CaptureGamma><CaptureGamut>{gamut}</CaptureGamut><WhiteBalanceColorTemperature>5600K</WhiteBalanceColorTemperature></root>'
    subprocess.run(['ffmpeg','-v','error','-f','rawvideo','-pix_fmt','yuv422p10le','-s','960x540','-r','24','-color_range','tv' if std else 'pc','-colorspace','bt709','-i','-','-vf','tpad=stop_mode=clone:stop_duration=5','-c:v','libx264','-preset','ultrafast','-qp','0','-colorspace','bt709','-color_range','tv' if std else 'pc','-movflags','use_metadata_tags','-metadata','com.panasonic.Semi-Pro.metadata.xml='+xml,str(p)],input=raw,check=True)
def side(p):
    p.with_suffix('.XMP').write_text(f"""<x:xmpmeta xmlns:x="adobe:ns:meta/"><rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#"><rdf:Description xmlns:s5="urn:s5-copilot:duolog:1.0/" xmlns:xmp="http://ns.adobe.com/xap/1.0/" s5:File="{p.name}" s5:BytesHex="{p.stat().st_size:016X}" s5:G48="{tag}" s5:Gamut="V-Gamut" xmp:Label="Sony S-Log3"/></rdf:RDF></x:xmpmeta>""",encoding='utf8')

for i in range(1,10):
    assert a.locate(draw(i).mean(2)*500+100)[1]==i
try:a.locate(np.zeros((H,W)))
except ValueError:pass
else:raise AssertionError('blank accepted')
with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp)
    paths=[root/f'PANA{i:04}.MOV' for i in range(1,7)]
    screen=draw(1)
    stock=.14+.52*screen
    encoded=np.interp(stock*1023,cfg['stock'][6:],target['codes'][6:])/1023
    for j,p in enumerate(paths):
        clip(p,[screen,stock,encoded][j//2],j<2)
        if j>=4:side(p)
    sys.path.insert(0,str(DEV))
    dat=root/'LP4A.DAT'
    dat.write_bytes(runpy.run_path(str(DEV/'test-lp5.py'))['sample']())
    for name,order,probe in [('LP5',[0,2,1,3],dat),('LP6',[2,4,3,5],None)]:
        out=Path(tempfile.mkdtemp(prefix=name+'-demo-',dir=BUILD))/'result'
        rows=a.run([paths[i] for i in order],out,1,probe,True)
        print(out)
        assert len(rows)==205 and all(r[7]==0 and r[8]==0 for r in rows[1:])
        if probe is not None:
            assert rows[1][2]==0 and abs(rows[1][3]-1023*.14)<1.1
        if probe is None:
            assert (out/'报告.html').read_text(encoding='utf8').count('<span title=')==68
            err=[abs(r[-2]) for r in rows[1:] if r[-1]]
            assert len(err)>180 and np.median(err)<1 and np.max(err)<4
            assert a.curve_for(paths[4],cfg['profiles'])==tag
            paths[4].with_suffix('.XMP').write_bytes(b'<wrong/>')
            try:a.curve_for(paths[4],cfg['profiles'])
            except ValueError:pass
            else:raise AssertionError('bad XMP accepted')
print('PASS 9 IDs, perspective, blank rejection, LP5/6, 4:2:2 PC/TV, XMP')
