"""S5 Assistant 4.1.0 L2 LP4 integration with synthetic parameter banks."""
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
    sd[r"A:\LP3A.DAT"]=b"LP3 archive"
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
            (ROOT/"out"/"lp4_ledger.json").write_text(json.dumps(led,indent=2))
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
            canvas.save_png(ROOT/"out"/"lp4_menu.png",crop=(960,640))
            call("s5_ui_handle_key",19)
            t=11000
            def advance(n):
                nonlocal t
                for _ in range(n):
                    t+=100
                    tick(t)
            print("[PASS] LP4 registered and started via SET; debug-off and recording guards")
            # Exercise the original G48 submission and sibling packers.
            # Only QEMU writes the test patterns. The plugin never calls them.
            buf=0x10120000
            stock=g.rmem(0x06ecc01c,156)
            g.wmem(buf,stock+struct.pack("<II",0,0x06eda3fc))
            vq.run_thumb(g,0x06515328,RET,{RET},h,buf,lr=RET)
            gamma=bytes(a|(b<<4) for a,b in zip(stock[12:60:2],stock[13:60:2]))+stock[60:156]
            assert g.rmem(0x08ab3370,120)==gamma
            print("[PASS] native stock G48 submission")
            expected=[]
            for i,delta in enumerate((0,10,0,10)):
                g.wmem(0x08cc1864,bytes([10]))
                pairs=struct.pack("<12H",*[0x8000+delta+j for j in range(12)])
                g.wmem(buf,bytes(4)+pairs+bytes(8))
                vq.run_thumb(g,0x065964f0,RET,{RET},h,buf,0,0,lr=RET)
                assert g.rmem(0x08ab3160,24)==pairs
                nine=struct.pack("<9I",*[65536+delta+j for j in range(9)])
                g.wmem(buf,nine)
                vq.run_thumb(g,0x06595b40,RET,{RET},h,buf,0,lr=RET)
                assert g.rmem(0x08ab3184,36)==nine
                # All additional blocks have a known nonzero input pattern.
                for fn in (0x06594f92,0x065958d8,0x06595146,0x06594eda):
                    g.wmem(buf,bytes(4)+bytes([1+delta])*168)
                    vq.run_thumb(g,fn,RET,{RET},h,buf,0,lr=RET)
                middle=b"".join(g.rmem(addr,n) for addr,n in (
                    (0x08ab3350,32),(0x08ab3128,12),(0x08ab32b8,16),
                    (0x08ab3270,16),(0x08ab3120,8)))
                assert all(any(middle[a:b]) for a,b in ((0,32),(32,44),(44,60),(60,76),(76,84)))
                expected.append((pairs,nine,middle))
                advance(18)
                g.wmem(rec,b"\x01")
                advance(50)
                assert state()==1 and b"[LP4]" not in sd.get(LOG,b"")
                g.wmem(rec,b"\0")
                advance(9)
                assert g.rmem(0x08ab3160,24)==pairs and g.rmem(0x08ab3184,36)==nine
                print("clip",i+1,"delta",delta,"state",state(),flush=True)
            assert state()==2
            advance(30)
            assert state()==4,(state(),list(sd))
            data=sd[LOG]
            slot=sd[r"A:\LP4A.DAT"]
            assert len(slot)==6736 and slot[:4]==b"LPD4"
            (ROOT/"out"/"LP4A.DAT").write_bytes(slot)
            assert data.count(b"[LP4] begin")==1 and data.count(b"[LP4] end")==1
            rows=[l.split()[1:] for l in data.splitlines() if l.startswith(b"[LP4] ") and len(l.split())>2]
            assert len(rows)==24
            for j,r in enumerate(rows):
                clip,stage=divmod(j,6)
                assert len(r)==14 and list(map(int,r[:2]))==[clip+1,stage]
                assert list(map(int,r[3:6]))==[int(1<=stage<=4),10,0]
                off=12+280*j+8
                assert slot[off+4:off+28]==expected[clip][0]
                assert slot[off+32:off+68]==expected[clip][1]
                assert slot[off+68:off+152]==expected[clip][2]
                assert slot[off+152:off+272]==gamma
            (ROOT/"out"/"lp4_sim.log").write_bytes(data)
            print("[PASS] LP4 four synthetic clips, 24 rows, deferred logging, source unchanged")
            call("action")
            advance(4)
            call("action")
            advance(25)
            assert sd[r"A:\LP4A.DAT"]==slot and len(sd[r"A:\LP4B.DAT"])==6736
            assert sd[r"A:\LP1A.DAT"]==b"previous session"
            assert struct.unpack_from("<II",slot,4)==(1,24)
            assert sd[r"A:\LP2A.DAT"]==b"LP2 archive"
            assert sd[r"A:\LP3A.DAT"]==b"LP3 archive"
            assert state()==4
            print("[PASS] native sibling packers, 24 snapshots, A/B rotation and LP1-3 preservation")
            call("action")
            advance(2)
            assert state()==1
            g.wmem(TRIGGER,b"LOGPROBE.S5P\0")
            assert call("s5_plugin_unload",TRIGGER)==0
            advance(8)
            post=vq.read_ledger(g,ledger)
            assert post["loaded_count"]==21 and post["failed_count"]==0
            assert post["records"][-1]["status"]==7 and all(x["status"]==0 for x in post["records"][:-1])
            print("[PASS] LP4 early finish, hot unload while active; 21 plugins remain")
if __name__=="__main__":
    main()
