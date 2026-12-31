from pathlib import Path
import io,struct,time
from PIL import Image
import numpy as np

def fingerprint(mask):
    h=2166136261
    for v in mask.flat:
        h=((h^int(v))*16777619)&0xffffffff
    return h

# Measurements from DC-S5 960x640 playback detail page 1/5 only.
# Unknown rasterizations must fail closed. No approximate matching.
DIGITS={0xec861cf9:0,0x654aaafb:0,0x62296ead:1,0xfd2c4cd0:2,0x06dade66:2,
        0xd9a1909a:5,0x7522dea2:6,0x3be9ad4b:9}
def identify(a):
    if a.shape!=(640,960,4):return None
    mask=(a[:,:,0]>140)&(a[:,:,3]>100)
    def rect(x,y,w,h):return fingerprint(mask[y:y+h,x:x+w])
    if (rect(41,575,27,36)!=0xdbc5b34d or rect(605,150,80,40)!=0x10816876
        or rect(185,112,62,65)!=0xbe667ffd or rect(287,575,16,36)!=0xbf8f30cd):return None
    row=mask[578:611,215:403]
    cols=np.flatnonzero(row.any(axis=0))
    groups=np.split(cols,np.flatnonzero(np.diff(cols)>1)+1)
    if len(groups)!=8 or fingerprint(row[:,groups[3]])!=0xd5f3104d:return None
    digits=[DIGITS.get(fingerprint(row[:,g])) for i,g in enumerate(groups) if i!=3]
    if None in digits:return None
    n=''.join(map(str,digits))
    if n[0]=='0' or n[3:]=='0000':return None
    return n[:3]+'-'+n[3:]

def consensus(samples):
    # Pixel medians can synthesize a plausible number from different frames.
    # Require independent agreement on both buffers, including the latest pair.
    if len(samples)!=6 or not samples[-1] or samples[-2]!=samples[-1]:return None
    selected=samples[-1]
    if any(s is not None and s!=selected for s in samples):return None
    if any(samples[i::2].count(selected)<2 for i in (0,1)):return None
    return selected

def observe(transfer):
    samples=[]
    for i in range(6):
        a=np.zeros((640,960,4),dtype=np.uint8)
        for y,h in ((108,42),(150,48),(570,48)):
            raw=transfer(0x9D08,(4096*y,4096*h,i%2))
            if len(raw)!=4096*h:return None
            a[y:y+h]=np.frombuffer(raw,np.uint8).reshape(h,1024,4)[:,:960,::-1]
        samples.append(identify(a))
    return consensus(samples)

def extract(b):
    def u16(buf,p):return struct.unpack_from('<H',buf,p)[0]
    def u32(buf,p):return struct.unpack_from('<I',buf,p)[0]
    def table(buf,p):
        if p<8 or p+2>len(buf):raise ValueError('IFD address')
        n=u16(buf,p)
        if n>256 or p+6+12*n>len(buf):raise ValueError('IFD length')
        rows=[struct.unpack_from('<HHII',buf,p+2+12*i) for i in range(n)]
        return {tag:(typ,count,value) for tag,typ,count,value in rows},u32(buf,p+2+12*n)
    if b[:4]!=b'IIU\0':raise ValueError('not RW2')
    root,_=table(b,u32(b,4))
    typ,count,off=root[46]
    if typ!=7 or off<8 or count<32:raise ValueError('no preview')
    jpg=b[off:off+count]
    if jpg[:4]!=b'\xff\xd8\xff\xe1' or jpg[6:12]!=b'Exif\0\0':raise ValueError('no EXIF')
    end=4+int.from_bytes(jpg[4:6],'big')
    if end>len(jpg) or end<20:raise ValueError('truncated APP1')
    t=jpg[12:end]
    if t[:4]!=b'II*\0':raise ValueError('not little-endian TIFF')
    _,sub=table(t,u32(t,4))
    tags,_=table(t,sub)
    start,size=tags[513][2],tags[514][2]
    if not 16<=size<=12288 or start+size>len(t):raise ValueError('thumbnail bounds')
    with Image.open(io.BytesIO(jpg)) as im:
        meta=im.getexif().get_ifd(34665)
        info=[float(meta[k]) for k in (34855,33437,33434,37386)]
    with Image.open(io.BytesIO(t[start:start+size])) as small:
        if small.format!='JPEG' or max(small.size)>1024:raise ValueError('thumbnail format')
        thumb=small.convert('RGB')
        thumb.info.clear()
    return info,thumb

def read_selected(transfer,expected,observe_fn=observe,clock=time.monotonic):
    import re
    if not re.fullmatch('[1-9][0-9]{2}-[0-9]{4}',expected):raise ValueError('expected DCF number')
    deadline=clock()+5
    def guard():
        if clock()>=deadline or observe_fn(transfer)!=expected or clock()>=deadline:
            raise RuntimeError('selection changed, unverified RAW screen or timeout')
    guard()
    guard()
    path=rf'A:\DCIM\{expected[:3]}_PANA\PANA{expected[4:]}.RW2'
    transfer(0x9D0A,path=path,selected_rw2=path)
    parts=[]
    for off in range(0,98304,32768):
        if off:guard()
        chunk=transfer(0x9D0B,(off,32768))
        if len(chunk)!=32768:raise IOError('short header')
        parts.append(chunk)
    result=extract(b''.join(parts))
    guard()
    return result

if __name__=='__main__':
    import argparse
    p=argparse.ArgumentParser(description='DC-S5 USB read-only RAW playback check. No directory scan.')
    p.add_argument('--expect',help='card 1 folder-file, e.g. 120-0952. Without this only inspect OSD.')
    p.add_argument('--thumb',type=Path,help='optional local PNG, never overwrite')
    args=p.parse_args()
    from switchlog_usb import transfer,cam
    try:
        if transfer(0x9D01)[:4]!=b'DLNK':raise RuntimeError('camera unavailable')
        if not args.expect:print('Card 1 RAW:',observe(transfer) or 'unverified')
        else:
            info,thumb=read_selected(transfer,args.expect)
            print(args.expect,info,thumb.size)
            if args.thumb:
                with args.thumb.open('xb') as out:thumb.save(out,'PNG')
        print('ping',transfer(0x9D01)[:4])
    finally:cam.Close()
