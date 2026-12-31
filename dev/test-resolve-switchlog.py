"""Test Resolve helpers without launching Resolve. Run with Python + numpy and cc."""
import ctypes
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import numpy as np
from import_switchlog import CURVES
from resolve_match import PROFILES, process
from resolve_switchlog import tables, di, TO_DWG, LIGHT, dctl, vlog

class Clip:
    def __init__(self,movie):
        self.path=movie
        self.lut=''
        self.label='SWITCHLOG'
        self.tools=[]
    def GetClipProperty(self,key): return str(self.path)
    def GetMediaPoolItem(self): return self
    def GetNodeGraph(self): return self
    def GetNumNodes(self): return 1
    def GetToolsInNode(self,i): return self.tools
    def GetNodeLabel(self,i): return self.label
    def GetLUT(self,i): return self.lut
    def SetLUT(self,i,lut):
        assert i==1 and not self.lut
        self.lut=lut
        return True


def verify(work):
    rows=list(tables())
    assert PROFILES=={k:v[1] for k,v in CURVES.items()}
    for tag,label,slug,_ in rows:
        movie=work/f'PANA0001_{slug}.MOV'
        movie.write_bytes(b'1234')
        side=movie.with_suffix('.XMP')
        side.write_text(f"""<x:xmpmeta xmlns:x="adobe:ns:meta/"><rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#"><rdf:Description xmlns:s5="urn:s5-copilot:duolog:1.0/" xmlns:xmp="http://ns.adobe.com/xap/1.0/" s5:File="PANA0001.MOV" s5:BytesHex="0000000000000004" s5:G48="{tag}" s5:Gamut="V-Gamut" xmp:Label="{label}"/></rdf:RDF></x:xmpmeta>""")
        clip=Clip(movie)
        assert process(clip,False).startswith('PREVIEW') and not clip.lut
        clip.label='Exposure'
        assert process(clip,True).startswith('SKIP') and not clip.lut
        clip.label='SWITCHLOG'
        clip.tools=['CST']
        assert process(clip,True).startswith('SKIP') and not clip.lut
        clip.tools=[]
        assert process(clip,True).startswith('SET ') and slug in clip.lut
        assert process(clip,True).startswith('OK')
        movie.write_bytes(b'different size')
        assert process(clip,True).startswith('SKIP')
    print('PASS: all seven XMP mappings, preview, opt-in label, busy nodes, conflicts and size mismatch')
    # Compile the scalar math with C shims only; this does not test the Resolve GPU compiler.
    src=work/'check.c'
    src.write_text("""#include <math.h>
#define __DEVICE__
#define _log2f log2f
#define _exp10f(x) powf(10.0f,(x))
typedef struct {float x,y,z;} float3;
#define make_float3(x,y,z) ((float3){x,y,z})
int dl_profile;
"""+'\n'.join(l for l in dctl(rows).splitlines() if not l.startswith('DEFINE_UI_PARAMS'))+
"""
void run(int mode,int n,float *p) {
 dl_profile=mode;
 for(int i=0;i<3*n;i+=3){
  float3 t=transform(1,1,0,0,p[i],p[i+1],p[i+2]);
  p[i]=t.x;p[i+1]=t.y;p[i+2]=t.z;
 }
}
""")
    lib=work/'check.so'
    subprocess.run(['cc','-O2','-fPIC','-shared',str(src),'-lm','-o',str(lib)],check=True)
    run=ctypes.CDLL(str(lib)).run
    run.argtypes=[ctypes.c_int,ctypes.c_int,ctypes.c_void_p]
    run.restype=None
    scene=np.r_[np.array([[0,0,0],[.18,.18,.18],[.90,.90,.90]]),
                np.random.default_rng(410).uniform(.0,15.3,(12000,3))]
    target=di(scene@TO_DWG.T)
    for idx,y in enumerate([None]+[r[-1] for r in rows]):
        val=(vlog(scene) if idx==0 else np.interp(scene,LIGHT,y)).astype('float32')
        run(idx,len(val),val.ctypes.data)
        err=np.max(np.abs(target-val))
        print('mode',idx,'peak DI float error',f'{err:.8f}')
        assert err<.0001


if __name__=='__main__':
    with TemporaryDirectory() as tmp:
        verify(Path(tmp))
