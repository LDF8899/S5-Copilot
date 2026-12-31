import ctypes as ct,struct
from comtypes import GUID
from comtypes.client import GetModule,CreateObject
api=GetModule('PortableDeviceApi.dll')
typ=GetModule('PortableDeviceTypes.dll')
def vals():return CreateObject(typ.PortableDeviceValues,interface=typ.IPortableDeviceValues)
key=typ._tagpropertykey
mtp=GUID('{4D545058-1A2E-4106-A357-771E0819FC56}')
def k(n):return key(mtp,n)
def common(n):return key(GUID('{F0422A9C-5DC8-4440-B5BD-5DF28835658A}'),n)
manager=CreateObject(api.PortableDeviceManager,interface=api.IPortableDeviceManager)
get=manager._IPortableDeviceManager__com_GetDevices
count=ct.c_ulong()
get(None,ct.byref(count))
items=(ct.c_wchar_p*count.value)()
get(items,ct.byref(count))
ids=[d for d in items if d and 'vid_04da&pid_2382' in d.lower()]
if len(ids)!=1:raise SystemExit('Expected one S5 tether camera, found '+str(len(ids)))
cam=CreateObject(api.PortableDevice,interface=api.IPortableDevice)
client=vals()
client.SetStringValue(key(GUID('{204D9F0C-2292-4080-9F42-40664E70F859}'),2),'SwitchLog USB Diagnostics')
cam.Open(ids[0],client)
def cmd(n):
    q=vals()
    q.SetGuidValue(common(1001),mtp)
    q.SetUnsignedIntegerValue(common(1002),n)
    return q
def send(q):
    res=cam.SendCommand(0,q).QueryInterface(typ.IPortableDeviceValues)
    hr=res.GetErrorValue(common(1003))
    if hr:raise RuntimeError('WPD result %08X'%(hr&0xffffffff))
    return res
def transfer(op,args=(),path=None,*,selected_rw2=None):
    if op not in (0x9D01,0x9D02,0x9D03,0x9D08,0x9D0A,0x9D0B):raise ValueError('read operations only')
    if (op==0x9D0A)!=(path is not None):raise ValueError('path required for file selection')
    q=cmd(14 if path else 13)
    q.SetUnsignedIntegerValue(k(1001),op)
    params=CreateObject(typ.PortableDevicePropVariantCollection,interface=typ.IPortableDevicePropVariantCollection)
    for value in args:
        v=typ.tag_inner_PROPVARIANT()
        v.vt=19
        getattr(v,v._fields_[-1][0]).ulVal=value
        params.Add(v)
    q.SetIPortableDevicePropVariantCollectionValue(k(1002),params)
    if path:
        if selected_rw2 is not None:
            import re
            if path!=selected_rw2 or not re.fullmatch(r'A:\\DCIM\\[1-9][0-9]{2}_PANA\\PANA[0-9]{4}\.RW2',path):
                raise ValueError('expected an exact card 1 RAW selection')
        elif path not in ('A:\\S5_DK.LOG','A:\\LP4A.DAT','A:\\LP4B.DAT','A:\\MODS\\LIST.TXT','A:\\MODS\\lc3curve.s5p','A:\\MODS\\AIMIC.S5P'):raise ValueError('not a diagnostic path')
        payload=path.encode('ascii').ljust(64,b'\0')
        q.SetUnsignedLargeIntegerValue(k(1007),len(payload))
    r=send(q)
    ctx=r.GetStringValue(k(1006))
    data=bytearray()
    try:
        if path:
            q=cmd(16)
            q.SetStringValue(k(1006),ctx)
            q.SetUnsignedIntegerValue(k(1010),len(payload))
            q.SetBufferValue(k(1012),(ct.c_ubyte*len(payload)).from_buffer_copy(payload),len(payload))
            if send(q).GetUnsignedIntegerValue(k(1011))!=len(payload):raise IOError('short path transfer')
        else:
            size=r.GetUnsignedLargeIntegerValue(k(1007))
            if size>262144:raise ValueError(f'unexpected size {size}')
            while len(data)<size:
                count=min(size-len(data),65536)
                q=cmd(15)
                q.SetStringValue(k(1006),ctx)
                q.SetUnsignedIntegerValue(k(1008),count)
                q.SetBufferValue(k(1012),(ct.c_ubyte*count)(),count)
                r=send(q)
                p,n=r.GetBufferValue(k(1012))
                try:
                    got=r.GetUnsignedIntegerValue(k(1009))
                    if not 0<got<=min(n,count):raise IOError('invalid data length')
                    data.extend(ct.string_at(p,got))
                finally:ct.windll.ole32.CoTaskMemFree(p)
    finally:
        q=cmd(17)
        q.SetStringValue(k(1006),ctx)
        rc=send(q).GetUnsignedIntegerValue(k(1003))
        if rc!=0x2001:raise RuntimeError(f'PTP {rc:04X}')
    return bytes(data)

from pathlib import Path
from PIL import Image
import json,sys,datetime
def main(out,actions):
    ping=transfer(0x9D01)
    if len(ping)!=64 or ping[:4]!=b'DLNK':raise ValueError('unexpected camera response')
    v=struct.unpack('<16I',ping)
    print('DevLink',v[1],'ABI',v[2:4],'plugins',v[4:6],'screen',v[14:])
    if v[1]!=2 or v[14:]!=(960,640):raise ValueError('unsupported version')
    out.mkdir(parents=True,exist_ok=False)
    print(out)
    for action in actions:
        try:
            if action=='ledger':
                data=transfer(0x9D02)
                if data[:4]!=b'SPLG' or len(data)<80+data[6]*56:raise ValueError('ledger mismatch')
                rows=[]
                for i in range(data[6]):
                    name,_,payload,bss,crc,rc,status=struct.unpack_from('<32sIIIIiB',data,80+i*56)
                    rows.append(dict(slot=i,name=name.split(b'\0')[0].decode('ascii'),payload=payload,crc32=f'{crc:08X}',init_rc=rc,status=status))
                print('loaded',data[7],'failed',data[8],[(r['name'],r['status']) for r in rows])
                (out/'plugins.json').write_text(json.dumps(rows,indent=2),encoding='utf8')
            elif action in ('screen','screen1'):
                fb=int(action=='screen1')
                buf=bytearray()
                for off in range(0,2621440,262144):
                    block=transfer(0x9D08,(off,262144,fb))
                    if len(block)!=262144:raise ValueError(f'short OSD chunk {len(block)}')
                    buf.extend(block)
                raw=Image.frombytes('RGBA',(1024,640),bytes(buf),'raw','ABGR').crop((0,0,960,640))
                raw.save(out/(action+'.png'))
                print('OSD',len(buf),raw.getbbox())
            elif action=='ring':
                data=transfer(0x9D03,(0,))
                print('diagnostic ring',len(data))
                if data:(out/'ring.log').write_bytes(data)
            elif action in ('S5_DK.LOG','LP4A.DAT','LP4B.DAT','LIST.TXT','lc3curve.s5p','AIMIC.S5P'):
                remote='A:\\'+('MODS\\' if action in ('LIST.TXT','lc3curve.s5p','AIMIC.S5P') else '')+action
                transfer(0x9D0A,path=remote)
                buf=bytearray()
                for j in range(64):
                    part=transfer(0x9D0B,(len(buf),262144))
                    buf.extend(part)
                    if len(part)<262144: break
                else:raise ValueError('diagnostic file exceeds 16 MiB')
                if not buf:raise ValueError('empty or absent')
                (out/action).write_bytes(buf)
                print(action,len(buf))
            else:raise ValueError('unknown action')
        except Exception as e:
            print(action,type(e).__name__,str(e))
    print('final ping',transfer(0x9D01)[:4])
if __name__=='__main__':
    try:
        main(Path(sys.argv[1]),sys.argv[2:])
    finally:
        cam.Close()
