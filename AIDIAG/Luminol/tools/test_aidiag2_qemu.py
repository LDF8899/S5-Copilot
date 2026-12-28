"""L2 smoke: AIDIAG2 co-loads with the existing assistant plugin set and hot-unloads."""
import argparse
import json
import struct
import subprocess
import tempfile
from pathlib import Path

import verify_qemu as vq
from elftools.elf.elffile import ELFFile

ROOT = Path(__file__).resolve().parents[1]
RET = 0x0A002FF0
TRIGGER = 0x0A003000


def symbols(name):
    with (ROOT / "build" / name).open("rb") as stream:
        return {s.name: s["st_value"]
                for s in ELFFile(stream).get_section_by_name(".symtab").iter_symbols()}


def main():
    args = vq.add_common_qemu_args(argparse.ArgumentParser()).parse_args()
    core = symbols("s5_devkit_core.elf")
    ledger = int(json.loads(args.mod_manifest.read_text())["exported_symbols"]["g_plugin_ledger"], 16)
    card = (ROOT / "tests/aidiag_list.txt").read_bytes()
    if not card.endswith(b"\n"):
        card += b"\n"
    card += b"AIDIAG.S5P\nAIDIAG2.S5P\n"
    names = [l.strip() for l in card.decode().splitlines() if l.strip() and not l.startswith("#")]
    sd = {r"A:\S5_DK.BIN": args.mod_bin.read_bytes(), r"A:\MODS\LIST.TXT": card}
    for name in names:
        sd["A:\\MODS\\" + name] = (args.mods_dir / name.lower()).read_bytes()
    with tempfile.TemporaryDirectory(prefix="s5-aidiag2-") as tmp:
        p = Path(tmp)
        subprocess.run(["node", str(ROOT / "tools/pack_from_safe_updater.mjs"), "--unpack",
                        "--in", str(args.firmware), "--out-dir", str(p / "parts"),
                        "--indices", "3,5,7"], check=True)
        loads = [(p / "parts" / name, addr) for name, addr in
                 [("03_program.bin", 0x06280000), ("05_postboot1.bin", 0x07267000),
                  ("07_postboot3.bin", 0x07707000)]]
        with vq.QemuBox(vq.resolve_qemu_bin(args.qemu), "3G", loads, p / "run") as qb:
            g = qb.gdb
            g.wmem(RET, b"\x00\xbf" * 2)
            for addr in (0x064C1120, 0x064C33F2):
                g.wmem(addr, bytes.fromhex("0120bde8f087"))
            g.wmem(0x064C3CDE, bytes.fromhex("0120bde8f081"))
            g.bp(RET)
            vq.enable_normal_mmu(g, trap=RET)
            canvas = vq.OpenVGCanvas(1024, 768)
            h, _, _ = vq.make_hle(sd, canvas)
            g.wmem(0x0B14BFC0, struct.pack("<III", 0, 0xFFFFFFFF, 0))
            g.wmem(0x0B3742EC, struct.pack("<HH", 1024, 768))
            g.wmem(0x0B352D38, struct.pack("<IIHH", 0xCAFE0000, 2, 1024, 768))
            disp0 = bytearray(0x38)
            struct.pack_into("<ff", disp0, 0x00, 4.0 / 3.0, 4.0 / 3.0)
            struct.pack_into("<ii", disp0, 0x10, 0, 0)
            struct.pack_into("<II", disp0, 0x18, 960, 640)
            struct.pack_into("<II", disp0, 0x20, 720, 480)
            struct.pack_into("<I", disp0, 0x2C, 0x0B352D38)
            struct.pack_into("<II", disp0, 0x30, 1024, 768)
            g.wmem(0x0B352DE8, bytes(disp0))
            g.wmem(0x08AB0F98, struct.pack("<I", 1))

            def alloc(gg):
                assert gg.rreg(0) == 16 * 1024 * 1024 and gg.rreg(1) == 1
                gg.wreg(0, 0x22)

            h[0x067E2E80] = alloc
            h[0x067E2F40] = lambda gg: gg.wreg(0, 0)
            h[0x067E30C8] = lambda gg: gg.wreg(0, 0x10000000)
            h[0x067E310C] = lambda gg: gg.wreg(0, 16 * 1024 * 1024)
            for a in list(h) + [0x064759CA, 0x06642F60, 0x0685942E, 0x066C0DA0, 0x066C1140]:
                g.bp(a)
            g.wmem(TRIGGER, struct.pack("<II", 3, 1))
            vq.run_thumb(g, 0x064759C6, RET, {0x064759CA}, h, r0=TRIGGER)
            led = vq.read_ledger(g, ledger)
            assert [r["name"] for r in led["records"]] == names, led
            assert led["failed_count"] == 0 and led["loaded_count"] == len(names), led
            assert "AIDIAG2.S5P" in [r["name"] for r in led["records"]], led

            def call(fn, arg=0):
                addr = core[fn]
                return vq.run_thumb(g, addr, RET, {RET}, h, r0=arg, lr=RET)[1]

            before = led["loaded_count"]
            g.wmem(TRIGGER, b"AIDIAG2.S5P\0")
            assert call("s5_plugin_unload", TRIGGER) == 0
            led2 = vq.read_ledger(g, ledger)
            assert led2["failed_count"] == 0, led2
            assert led2["loaded_count"] == before - 1, (before, led2)
            rec2 = [r for r in led2["records"] if r["name"] == "AIDIAG2.S5P"]
            assert len(rec2) == 1 and rec2[0]["status"] == 7, led2  # 7 = S5_PLG_UNLOADED
            print("[PASS] AIDIAG2 QEMU co-load + hot-unload smoke ({0} plugins, arena={1} B)".format(
                before, led["arena_used"]))


if __name__ == "__main__":
    main()
