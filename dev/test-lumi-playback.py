"""Offline tests. Optional --captures points at the private USB session directory."""
import sys,subprocess
from pathlib import Path
import numpy as np
from PIL import Image
from lumi_playback import identify,read_selected,extract,consensus,observe

def interrupted(sequence,expected_reads,clock=lambda:0):
    events=[]
    it=iter(sequence)
    def fake(op,args=(),**kwargs):
        events.append(op)
        if op==0x9D0B:return bytes(args[1])
    try:read_selected(fake,'120-0952',lambda _:next(it),clock)
    except RuntimeError:pass
    else:raise AssertionError('stale read')
    assert events.count(0x9D0B)==expected_reads
    if not expected_reads:assert not events

selected='120-0952'
assert consensus([selected]*6)==selected
assert consensus([None,None]+[selected]*4)==selected
assert consensus([selected]*5+[None]) is None
assert consensus([selected,None,selected,None,selected,selected]) is None
for i in range(6):
    torn=[selected]*6
    torn[i]='120-0951'
    assert consensus(torn) is None
assert observe(lambda *_:b'') is None
print('PASS conflicting frame IDs, stale buffers, short USB data')
interrupted([None],0)
interrupted([selected,'120-0966'],0)
interrupted([selected,selected,None],1)
interrupted([selected,selected,selected,'120-0951'],2)
interrupted([selected],0,iter([0,1,6]).__next__)
assert identify(np.zeros((640,960,4),dtype=np.uint8)) is None
for bad in (bytes(98304),b'IIU\0'+bytes(128)):
    try:extract(bad)
    except ValueError:pass
    else:raise AssertionError('bad RW2')
print('PASS selection changes, unknown layout, timeout, malformed RAW')
if '--captures' in sys.argv:
    root=Path(sys.argv[sys.argv.index('--captures')+1])
    frames=[]
    for name,want in [('detail',selected),('last',selected),('osd',None),('osd2',None)]:
        a=np.array(Image.open(root/(name+'.png')))
        assert identify(a)==want
        frames.append(np.pad(a[:,:,::-1],((0,0),(0,64),(0,0))).tobytes())
        if want:
            for y,x in [(575,41),(150,605),(579,225),(130,210)]:
                b=a.copy()
                b[y,x]=0 if b[y,x,0]>140 else 255
                assert identify(b) is None
        print('PASS',name,want)
    cmd=['build/playback_test','--osd']
    if sys.platform=='win32':cmd=['wsl.exe','-d','Ubuntu','--',*cmd]
    result=subprocess.check_output(cmd,input=b''.join(frames)).splitlines()
    assert result==[b'1200952',b'1200952',b'0',b'0'],result
    for seq,want in [([0,1]*3,selected),([0,1,0,1,2,2],None),([3,2]*3,None)]:
        def grab(op,args):
            start,n,bank=args
            if start==108*4096:grab.index+=1
            assert bank==grab.index%2
            return frames[seq[grab.index]][start:start+n]
        grab.index=-1
        assert observe(grab)==want
    print('PASS replayed USB chunks on still, transition to movie and unsupported page')
    print('PASS plugin C decoder on captured camera buffers')
