"""S5 Assistant 3.5.0 L2 integration with synthetic meter inputs only."""
import argparse
import json
from pathlib import Path
import struct
import subprocess
import tempfile
import verify_qemu as vq
from elftools.elf.elffile import ELFFile

ROOT = Path(__file__).resolve().parents[1]
RET = 0x0A002FF0
TRIGGER = 0x0A003000
LOG = r"A:\S5_DK.LOG"


def symbols(name):
    with (ROOT / "build" / name).open("rb") as stream:
        return {s.name: s["st_value"] for s in ELFFile(stream).get_section_by_name(".symtab").iter_symbols()}


def main():
    args = vq.add_common_qemu_args(argparse.ArgumentParser()).parse_args()
    core = symbols("s5_devkit_core.elf")
    plg = symbols("plg_aidiag.elf")
    ledger = int(json.loads(args.mod_manifest.read_text())["exported_symbols"]["g_plugin_ledger"], 16)
    card = (ROOT / "tests/aidiag_list.txt").read_bytes()
    card += (b"" if card.endswith(b"\n") else b"\n") + b"AIDIAG.S5P\n"
    names = [l.strip() for l in card.decode().splitlines() if l.strip() and not l.startswith("#")]
    sd = {r"A:\S5_DK.BIN": args.mod_bin.read_bytes(), r"A:\MODS\LIST.TXT": card}
    for name in names:
        sd["A:\\MODS\\" + name] = (args.mods_dir / name.lower()).read_bytes()
    with tempfile.TemporaryDirectory(prefix="s5-aidiag-") as tmp:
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
            call("s5_ui_open",27)  # new L1 tab after the 19 existing entries
            call("s5_ui_handle_key",7)  # SET
            assert state() == 1
            vq.run_thumb(g, 0x064C3CDA, RET, {RET}, h, r0=1, r1=2, lr=RET)
            canvas.save_png(ROOT/"out"/"aidiag_ui.png", crop=(960,640))
            call("s5_ui_handle_key",19)  # half-press closes the panel
            assert state()==1
            for sec in range(40):
                g.wmem(vid,bytes([4 if sec>=10 else 0]))
                g.wmem(rec,bytes([int(sec>=25)]))
                g.wmem(0x08A94F50,bytes([int(sec>=10)]))
                g.wmem(0x08A94FA4,struct.pack("<2I",4,7))
                for j in range(9):
                    g.wmem(0x08A94FDE,struct.pack("<2H",sec*10+j,20))
                    g.wmem(0x08AA6DFE,struct.pack("<2H",65535 if sec==6 else 300+j,21))
                    tick(11000+sec*1000+100+100*j)
            tick(51000)
            tick(54000)
            assert state()==2 and b"[AIDIAG]" not in sd.get(LOG,b"")
            g.wmem(rec,b"\0")
            for t in (54100,56000,56200,56500):
                tick(t)
            assert state()==4, (state(),list(sd))
            data=sd[LOG]
            assert b"[AIDIAG] v1" in data and b"[AIDIAG] end" in data
            rows=[[int(x) for x in line.split()[1:]] for line in data.splitlines() if line.startswith(b"[AD] ")]
            assert len(rows)==40,rows
            assert rows[0][:13]==[0,9,0,0,0,8,20,8,308,21,8,0,0],rows[0]
            assert rows[6][12]==2 and rows[10][2:5]==[9,0,9]
            assert rows[39][:13]==[39,9,9,9,9,398,20,8,308,21,8,7,0],rows[39]
            assert g.rmem(0x08AA6DFE,4)==struct.pack("<2H",308,21)
            assert g.rmem(0x08A94FDE,4)==struct.pack("<2H",398,20)
            (ROOT/"out"/"aidiag_simulated.log").write_bytes(data)
            call("action")
            tick(57000)
            call("action")
            tick(59200)
            tick(59500)
            assert state()==4
            call("action")
            assert state()==1
            g.wmem(TRIGGER,b"AIDIAG.S5P\0")
            assert call("s5_plugin_unload",TRIGGER)==0
            tick(62000)
            print("[PASS] AIDIAG logging gate, mode changes, peaks, invalid samples, REC guard, delayed flush, early finish and hot unload")


if __name__ == "__main__":
    main()
