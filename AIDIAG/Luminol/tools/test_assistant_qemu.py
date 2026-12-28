"""S5 Assistant: directory-free QEMU checks for highres and beauty (ABI v3).
Boot both compiled plugins. Stub only the downstream stock queue/selector/encoder.
Pixel fixtures are synthetic NV16, never written to an SD card.
"""
import argparse
import json
from pathlib import Path
import struct
import subprocess
import tempfile

import verify_qemu as vq
from test_lvcnd_qemu import RET_TRAP, elf_sym_offset
from test_lut17_qemu import PARAM_ADDR, Y_ADDR, C_ADDR, VA_CDU_A, VA_CDU_ENC, make_cdu_param

ROOT=Path(__file__).resolve().parents[1]
SP=0x0A002FF0

def main():
    args=vq.add_common_qemu_args(argparse.ArgumentParser()).parse_args()
    exp=json.loads(args.mod_manifest.read_text())["exported_symbols"]
    sd={r'A:\S5_DK.BIN':args.mod_bin.read_bytes(),
        r'A:\MODS\LIST.TXT':b'highres.s5p\nbeauty.s5p\n'}
    for name in ('highres','beauty'):
        sd['A:\\MODS\\'+name+'.s5p']=(args.mods_dir/(name+'.s5p')).read_bytes()
    with tempfile.TemporaryDirectory() as tmp:
        td=Path(tmp)
        subprocess.run(["node",str(ROOT/"tools/pack_from_safe_updater.mjs"),"--unpack","--in",str(args.firmware),
                        "--out-dir",str(td),"--indices","3,5,7"],check=True)
        loads=[(td/"03_program.bin",0x06280000),(td/"05_postboot1.bin",0x07267000),(td/"07_postboot3.bin",0x07707000)]
        with vq.QemuBox(vq.resolve_qemu_bin(args.qemu),"3G",loads,td/"run") as qb:
            g=qb.gdb
            g.wmem(RET_TRAP,b"\x00\xbf\x00\xbf");g.bp(RET_TRAP)
            vq.enable_normal_mmu(g,trap=RET_TRAP)
            h,_,_=vq.make_hle(sd,vq.OpenVGCanvas(960,640))
            def ret(value):
                def cb(cpu):
                    cpu.wreg(0,value)
                    cpu.wreg(15,cpu.rreg(14)&~1)
                return cb
            h[VA_CDU_ENC]=ret(0x12C)
            for a in list(h)+[0x064759CA,VA_CDU_A+4]:g.bp(a)
            g.wmem(0x0A003000,struct.pack("<II",3,1))
            vq.run_thumb(g,0x064759C6,SP,{0x064759CA},h,r0=0x0A003000)
            led=vq.read_ledger(g,int(exp["g_plugin_ledger"],16))
            assert led["loaded_count"]==2,led
            def symbol(plugin,label):
                base=next(r["load_base"] for r in led["records"] if r["name"]==plugin+".s5p")
                return base+elf_sym_offset(ROOT/"build"/("plg_"+plugin+".elf"),label)
            def invoke(address,**args):
                return vq.run_thumb(g,address,SP,{RET_TRAP},h,lr=RET_TRAP,**args)[1]
            def word(x):return struct.pack("<I",x)
            def hsym(label):return symbol("highres",label)
            for name,value in (("s_stock_gate",1),("s_stock_fusion_queue",0)):
                downstream=int.from_bytes(g.rmem(hsym(name),4),"little")&~1
                h[downstream]=ret(value);g.bp(downstream)
            g.wmem(0x08CC57C2,b'\x01')
            g.wmem(0x08CC1831,b'\x01')
            g.wmem(0x08CC57C8,b'\x00')
            for mode,frames,expected in [(0x501,8,0),(0x501,6,1),(0x100,3,1)]:
                g.wmem(0x08CD0940,struct.pack("<6I",mode,0x20000,0,0,0,frames))
                assert invoke(hsym("stabilizer_gate"))==expected
            g.wmem(0x08CD0940,struct.pack("<6I",0x501,0x20000,0,0,0,8))
            for enabled in (True,False,True):
                invoke(hsym("set_stabilizer_option"),r1=int(not enabled))
                assert invoke(hsym("stabilizer_gate"))==int(not enabled)
                for mode in (0x501,0x100):
                    g.wmem(PARAM_ADDR,word(PARAM_ADDR+32)+bytes(28)+word(mode))
                    invoke(hsym("queue_fusion"),r1=0x0679DFEB,r2=PARAM_ADDR)
                    assert g.rmem(PARAM_ADDR+12,1)[0]==int(enabled and mode==0x501)
            g.wmem(0x08CC57C2,b'\x00')
            assert invoke(hsym("stabilizer_gate"))==1
            print("[PASS] 8-frame setting, MODE2 queue, on/off, non-highres and unrelated capture guards")
            # 1024 is not a multiple of 6. A blemish in the middle leaves the final cells empty.
            width,height=1024,512
            def shot(n,src,mode,pair=b'\xf0\x10'):
                off=n*0x100000
                y,c=Y_ADDR+off,C_ADDR+off
                g.wmem(PARAM_ADDR,make_cdu_param(y,c,width,height))
                if mode is not None:invoke(symbol("beauty","set_mode"),r1=mode)
                for addr,raw in [(y,src),(c,pair*(width*height//2))]:
                    raw+=b'\xab'*32
                    for i in range(0,len(raw),1024):g.wmem(addr+i,raw[i:i+1024])
                _,rv=vq.run_thumb(g,VA_CDU_A,SP,{VA_CDU_A+4},h,r0=PARAM_ADDR)
                assert rv==0x12C
                assert g.rmem(y+width*height,32)==g.rmem(c+width*height,32)==b'\xab'*32
                yp=td/"test.bin"
                qb.qmp.cmd("pmemsave",{"val":y,"size":width*height,"filename":str(yp)})
                if mode==0 and pair==b'\xf0\x10':
                    chroma=g.rmem(c+246*width+456,2)
                    assert chroma[0]==240 and 0<=chroma[1]<16,chroma
                return yp.read_bytes()
            src=bytearray([150])*(width*height)
            for row in range(240,258):src[row*width+450:row*width+468]=b'\x6e'*18
            src=bytes(src)
            assert shot(0,src,1)[0]==167
            natural=shot(1,src,0)
            assert natural[246*width+456]>110 and natural[-1]==150, (natural[246*width+456],natural[-1],min(natural),max(natural))
            assert shot(2,src,0,b'\x40\x10')==src
            invoke(symbol('beauty','set_enable'),r1=0)
            assert shot(3,src,None)==src
            print("[PASS] Beauty lift, signed chroma, natural blemish repair, non-skin bypass, no right-edge stall, guard bytes, disable")
            for name in ("beauty","highres"):
                g.wmem(PARAM_ADDR,(name+".s5p\0").encode())
                assert invoke(int(exp["s5_plugin_unload"],16),r0=PARAM_ADDR)==0
            print("[PASS] Unload both ABI v3 plugins")

if __name__=="__main__":
    main()
