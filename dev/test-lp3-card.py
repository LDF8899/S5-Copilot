"""S5 Assistant 4.1.0 L2 LP3 integration with synthetic parameter banks."""
import argparse
import json
from pathlib import Path
import struct
import subprocess
import tempfile
import sys
sys.path.insert(0,str(Path.cwd()/"tools"))
import verify_qemu as vq
from elftools.elf.elffile import ELFFile

ROOT = Path.cwd()
RET = 0x0A002FF0
TRIGGER = 0x0A003000
LOG = r"A:\S5_DK.LOG"


def symbols(name):
    with (ROOT / "build" / name).open("rb") as stream:
        return {s.name: s["st_value"] for s in ELFFile(stream).get_section_by_name(".symtab").iter_symbols()}


def main():
    args = vq.add_common_qemu_args(argparse.ArgumentParser()).parse_args()
    core = symbols("s5_devkit_core.elf")
    plg = symbols("plg_logprobe.elf")
    ledger = int(json.loads(args.mod_manifest.read_text())["exported_symbols"]["g_plugin_ledger"], 16)
    card = (args.mods_dir / "LIST.TXT").read_bytes()
    names = [l.strip() for l in card.decode().splitlines() if l.strip() and not l.startswith("#")]
    sd = {r"A:\S5_DK.BIN": args.mod_bin.read_bytes(), r"A:\MODS\LIST.TXT": card}
    sd[r"A:\LP1A.DAT"]=b"previous session"
    sd[r"A:\LP2A.DAT"]=b"LP2 archive"
    for name in names:
        sd["A:\\MODS\\" + name] = (args.mods_dir / name).read_bytes()
    with tempfile.TemporaryDirectory(prefix="s5-lp1-") as tmp:
        p = Path(tmp)
        subprocess.run(["node", str(ROOT/"tools/pack_from_safe_updater.mjs"), "--unpack",
                        "--in", str(args.firmware), "--out-dir", str(p/"parts"),
                        "--indices", "3,5,7"], check=True)
        loads = [(p/"parts"/name, addr) for name, addr in
                 [("03_program.bin", 0x06280000), ("05_postboot1.bin", 0x07267000),
                  ("07_postboot3.bin", 0x07707000)]]
        with vq.QemuBox(vq.resolve_qemu_bin(args.qemu), "3G", loads, p/"run") as qb:
            g = qb.gdb
            g.wmem(RET, b"\x00\xbf"*2)
            for addr in (0x064C1120, 0x064C33F2):
                g.wmem(addr, bytes.fromhex("0120bde8f087"))
            g.wmem(0x064C3CDE, bytes.fromhex("0120bde8f081"))
            g.bp(RET)
            vq.enable_normal_mmu(g, trap=RET)
            canvas = vq.OpenVGCanvas(1024, 768)
            h, _, _ = vq.make_hle(sd, canvas)
            # Populate exact Panasonic Mode-0 Rear LCD (960x640 visible inside 1024x768 surface)
            g.wmem(0x0B14BFC0, struct.pack("<III", 0, 0xFFFFFFFF, 0))
            g.wmem(0x0B3742EC, struct.pack("<HH", 1024, 768))
            g.wmem(0x0B352D38, struct.pack("<IIHH", 0xCAFE0000, 2, 1024, 768))
            disp0 = bytearray(0x38)
            struct.pack_into("<ff", disp0, 0x00, 4.0 / 3.0, 4.0 / 3.0)
            struct.pack_into("<ii", disp0, 0x10, 0, 0)
            struct.pack_into("<II", disp0, 0x18, 960, 640)
            struct.pack_into("<II", disp0, 0x20, 720, 480)
            struct.pack_into("<I",  disp0, 0x2C, 0x0B352D38)
            struct.pack_into("<II", disp0, 0x30, 1024, 768)
            g.wmem(0x0B352DE8, bytes(disp0))

            poff_chain_hits: list[int] = []

            def hle_poff_save(gdb: vq.GDB) -> None:
                poff_chain_hits.append(gdb.rreg(0))
                gdb.wreg(0, 0)

            h[0x06839C02] = hle_poff_save
            # The user's log says "acquired official Bank0 Cached DRAM slab".
            # Model the allocator like the SDK's L2 test, not the PB3-only
            # environment in which this particular stock list exhausts memory.
            g.wmem(0x08AB0F98, struct.pack("<I",1))
            def alloc(gg):
                assert gg.rreg(0) == 16*1024*1024 and gg.rreg(1)==1
                gg.wreg(0,0x22)
            h[0x067E2E80] = alloc
            h[0x067E2F40] = lambda gg: gg.wreg(0,0)
            h[0x067E30C8] = lambda gg: gg.wreg(0,0x10000000)
            h[0x067E310C] = lambda gg: gg.wreg(0,16*1024*1024)
            for a in list(h) + [0x064759CA, 0x06642F60, 0x0685942E, 0x066C0DA0, 0x066C1140]:
                g.bp(a)
            g.wmem(TRIGGER, struct.pack("<II", 3, 1))
            vq.run_thumb(g, 0x064759C6, RET, {0x064759CA}, h, r0=TRIGGER)
            led = vq.read_ledger(g, ledger)
            assert [r["name"] for r in led["records"]] == names, led
            assert led["failed_count"] == 0 and led["loaded_count"] == len(names), led
            print("Card layout:", len(names), "active; arena bytes:", led["arena_used"], flush=True)
            base = led["records"][-1]["load_base"]
            def call(fn, arg=0):
                addr = core[fn] if fn in core else base + plg[fn]
                return vq.run_thumb(g, addr, RET, {RET}, h, r0=arg, lr=RET)[1]
            def state():
                return struct.unpack("<I",g.rmem(base+plg["state"],4))[0]
            def clock(t):
                g.wmem(0x08AB6394,struct.pack("<I",t))
            def tick(t):
                clock(t)
                call("s5_sched_tick",t)
            rec = 0x0B3939D8
            vid = 0x0B397588
            clock(10000)
            g.wmem(rec,b"\x00")
            assert state() == 0
            call("s5_log_set_enabled",0)
            call("action")
            assert state() == 6
            call("s5_log_set_enabled",1)
            g.wmem(rec,b"\x01")
            call("action")
            assert state() != 1
            g.wmem(rec,b"\x00")
            clock(11000)
            assert len(names)==22 and "lc3curve.s5p" in names and names[-1]=="LOGPROBE.S5P"
            assert all(x["status"]==0 and x["init_rc"]==0 for x in led["records"])
            assert led["arena_used"]<=1036288
            print("Loaded:", " ".join(names))
            (ROOT/"out"/"lp3_ledger.json").write_text(json.dumps(led,indent=2))
            pagebase=struct.unpack("<I",g.rmem(core["s_pages"],4))[0]
            ui=vq.read_ui_state(g,core["g_ui_state"])
            print("UI",ui["page_count"],ui["item_count"],ui["hud_count"])
            assert 0<ui["page_count"]<=64 and ui["item_count"]<=512 and ui["hud_count"]<=24
            pages=g.rmem(pagebase,ui["page_count"]*12)
            found=[i for i in range(ui["page_count"]) if pages[i*12] and pages[i*12+4:i*12+8]==b"LPG1"]
            assert len(found)==1,found
            call("s5_ui_open",found[0])
            call("s5_ui_handle_key",7)
            assert state()==1, (state(),found)
            vq.run_thumb(g, 0x064C3CDA, RET, {RET}, h, r0=1, r1=2, lr=RET)
            canvas.save_png(ROOT/"out"/"lp3_menu.png",crop=(960,640))
            call("s5_ui_handle_key",19)
            t=11000
            def advance(n):
                nonlocal t
                for _ in range(n):
                    t+=100
                    tick(t)
            print("[PASS] LP3 registered and started via SET; debug-off and recording guards")
            # A different synthetic marker to ensure the parser isn't just reporting the host fixture.
            marker=0x0A604488+5*0x5640+0x90C
            for i,style in enumerate((0,10,0,10)):
                for a in (0x08CC1864,0x08CC4134,0x08AF8116):
                    g.wmem(a,bytes([10]))
                for ch,p in enumerate((0x090CEFF4,0x090CF66C)):
                    g.wmem(p+12,struct.pack("<I",0))
                    g.wmem(p+0x124,struct.pack("<HH",3840,2160))
                    g.wmem(p+0x12D,bytes([ch]))
                    g.wmem(p+0x130,struct.pack("<I",5 if not ch else (253 if style else 0)))
                g.wmem(0x0A604488+0x589BC0+0x828,struct.pack("<I",style))
                g.wmem(0x0A604488+0x59F4C0+0x89C,struct.pack("<H",style))
                for w,off in enumerate((0x82c,0x1480,0x1c98,0x51c4)):
                    g.wmem(0x0A604488+5*0x5640+off,struct.pack("<12H",*[32768+style+w*100+j for j in range(12)]))
                g.wmem(marker,struct.pack("<H",style+300))
                advance(18)
                g.wmem(rec,b"\x01")
                advance(50)
                assert state()==1 and b"[LP3]" not in sd.get(LOG,b"")
                g.wmem(rec,b"\0")
                advance(9)
                assert g.rmem(marker,2)==struct.pack("<H",style+300)
                print("clip",i+1,"style",style,"state",state(),flush=True)
            assert state()==2
            advance(30)
            assert state()==4,(state(),list(sd))
            data=sd[LOG]
            slot=sd[r"A:\LP3A.DAT"]
            assert len(slot)==16216 and slot[:4]==b"LPD3"
            (ROOT/"out"/"LP3A.DAT").write_bytes(slot)
            assert data.count(b"[LP3] begin")==1 and data.count(b"[LP3] end")==1
            rows=[l.split()[1:] for l in data.splitlines() if l.startswith(b"[LP3] ") and len(l.split())>2]
            assert len(rows)==16
            for j,r in enumerate(rows):
                clip,stage=divmod(j,4)
                assert len(r)==16 and list(map(int,r[:2]))==[clip+1,stage]
                assert int(r[3])==int(stage in (1,2))
                assert list(map(int,r[4:8]))==[10]*3+[0]
            (ROOT/"out"/"lp3_sim.log").write_bytes(data)
            print("[PASS] LP3 four synthetic clips, 16 rows, deferred logging, source unchanged")
            call("action")
            advance(4)
            call("action")
            advance(25)
            assert sd[r"A:\LP3A.DAT"]==slot and len(sd[r"A:\LP3B.DAT"])==16216
            assert sd[r"A:\LP1A.DAT"]==b"previous session"
            assert struct.unpack_from("<II",slot,4)==(1,16)
            assert struct.unpack_from("<II",slot,2380)==(12,0)
            assert struct.unpack_from("<I",slot,12+6*148+88)[0]==253
            assert struct.unpack_from("<I",slot,12+6*148+100+3*4)[0]==10
            assert sd[r"A:\LP2A.DAT"]==b"LP2 archive"
            for sample in range(16):
                for w in range(4):
                    assert struct.unpack_from("<12H",slot,3924+sample*768+w*24)==tuple(32768+10*((sample//4)%2)+100*w+j for j in range(12))
            print("[PASS] LP3 raw windows, high bits and LP2 preservation")
            assert state()==4
            print("[PASS] LP3 sequence, selector, mode, 12 transitions, A/B rotation and LP1 preservation")
            call("action")
            advance(2)
            assert state()==1
            g.wmem(TRIGGER,b"LOGPROBE.S5P\0")
            assert call("s5_plugin_unload",TRIGGER)==0
            advance(8)
            post=vq.read_ledger(g,ledger)
            assert post["loaded_count"]==21 and post["failed_count"]==0
            assert post["records"][-1]["status"]==7 and all(x["status"]==0 for x in post["records"][:-1])
            print("[PASS] LP3 early finish, hot unload while active; 21 plugins remain")
if __name__=="__main__":
    main()
