"""Stage the S5 Assistant 4.1.0 SD SDK with Copilot in an isolated local tree."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import zipfile

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "AIDIAG/Luminol/plugins"
ARCHIVE = "40bb9cfa37711a1113661542930078ba9c24d9d217391fcf56cdbfadb96312ee"
NET = "3496fdf2bace2650915e0a8b2db5614a4f1cb233ec3d5999b0fabc11262ab17e"


def verify(path, expected):
    if hashlib.sha256(path.read_bytes()).hexdigest() != expected.lower():
        raise ValueError(f"Unexpected package content: {path.name}")


def patch_lab(target):
    # Only transplant the optional LAP1 service. Preserve Flow and upstream BLE.
    src = (SRC / "lumixlab.c").read_text(encoding="utf8")
    text = target.read_text(encoding="utf8")

    def insert(anchor, addition):
        nonlocal text
        if text.count(anchor) != 1:
            raise ValueError(anchor)
        text = text.replace(anchor, addition + anchor)

    insert('#include "s5_plugin_abi.h"', '#include "aimic_inc/lab_ap.h"\n')
    insert("static int32_t          s_enable_ap ", "static uint8_t s_lumi_started, s_lumi_prior_ble;\n")
    insert("        s_ble.ap_req_pending = 0u;", "        s_lumi_started = 0;\n")
    start = src.index("/* Reuse the stock plugin AP")
    end = src.index("static void lab_set_ap(", start)
    insert("static void lab_set_ap(", src[start:end])
    for func in ("lab_set_ap", "lab_set_ap_5g"):
        sig = f"static void {func}(void *ctx, int32_t new_val) {{\n"
        if text.count(sig) != 1:
            raise ValueError(func)
        text = text.replace(sig, sig + "    s_lumi_started = 0;\n")
    anchor = "    if (api->trace_push) api->trace_push('X');"
    insert(anchor, src[src.index("    if (ctx->register_service && ctx->register_service(LUMI_LAB_AP"):src.index(anchor)])
    target.write_text(text, encoding="utf8")


def port_plugin(folder, name, prefix, extras=()):
    translations = json.loads(Path(__file__).with_name("runtime410-en.json").read_text(encoding="utf8"))
    keys = {}
    path = folder / (name + ".c")
    for rel in (*extras, path.name):
        lines = []
        for line in (SRC / rel).read_text(encoding="utf8").splitlines():
            def localize(m):
                zh = m.group(1)
                if zh.isascii():
                    return m.group(0)
                key = keys.setdefault(zh, f"{prefix}.t{len(keys):02}")
                if ".label=" in line or ".name=" in line or "->add_l1_tab(" in line:
                    return f'"{key}"'
                return f'S5_UI_TR(ui,"{key}")'
            lines.append(re.sub(r'"([^"\n]*)"', localize, line))
        (folder / rel).write_text("\n".join(lines) + "\n", encoding="utf8")
    table = [f"static const S5TrEntry k_{prefix}_tr[] = {{"]
    for zh, key in keys.items():
        for lang, value in (("ZH", zh), ("EN", translations[zh])):
            table.append(f'    TRANSLATION("{key}", S5_LANG_{lang}, {json.dumps(value, ensure_ascii=False)}),')
    table.append("};")
    text = path.read_text(encoding="utf8")
    inc = '#include "s5_plugin_abi.h"'
    text = text.replace(inc, inc + "\n" + "\n".join(table), 1)
    pos = text.index("    S5UiHandle ", text.index("static int reg("))
    text = text[:pos] + f"    if(S5_UI_REG_TR(ui,k_{prefix}_tr)!=0)return -7;\n" + text[pos:]
    path.write_text(text, encoding="utf8")


def extend_curve_test(path):
    """Keep the SDK checks and add all six alternate packets to its L2 run."""
    text = path.read_text(encoding="utf8")
    old = "    assert len(translations) == 28"
    anchor = "    # Mismatched neighbour must not be patched, even with a valid control."
    if text.count(old) != 1 or text.count(anchor) != 1:
        raise ValueError("Unexpected lc3curve QEMU test revision")
    text = text.replace(old, """    assert len(translations) == 46
    for key in ("lc3v.clip", "lc3v.ref"):
        assert sorted(lang for k, lang, _ in translations if k == key) == ["EN", "ZH"]""")
    extra = """    # Verify camera publications, shadow fingerprints and LUT isolation.
    header = (ROOT / "plugins/lc3curve_curves.h").read_text(encoding="utf-8")
    rows = header.split("log_extra_d48[LOG_CURVE_EXTRA][48] = {")[1].split("};")[0]
    packets = [struct.pack("<48H", *map(int, row.strip(" {},").split(",")))
               for row in rows.splitlines() if row.strip()]
    labels_extra = ("ARRI LogC4", "RED Log3G10", "Sony S-Log3", "Canon C-Log3", "Nikon N-Log", "DJI D-Log")
    assert len(packets) == len(labels_extra)
    for index, (data, name) in enumerate(zip(packets, labels_extra), 2):
        call(base + plg["set_curve"], 0, index)
        assert state("armed_curve") == index and not state("receipt")
        publish(orig[:24] + data)
        assert state("receipt") == state("armed") != 0 and label() == name
        assert call(base + plg["lut_curve_state"]) == 2
        put(RECORD, 1)
        call(base + plg["set_curve"], 0, 1)
        assert state("armed_curve") == index
        put(RECORD, 0)
    call(base + plg["set_curve"], 0, 1)
    publish(target)
    assert call(base + plg["lut_curve_state"]) == 1
    assert not toggle(0)
    publish(orig)
    assert label() == "V-Log"
    print("[PASS] SwitchLog: 7 G48 packets, receipts, labels, REC lock, LUT isolation and V-Log restore")
"""
    path.write_text(text.replace(anchor, extra + anchor), encoding="utf8")
    routes = path.with_name("lc3curve_routes.py")
    route_text = routes.read_text(encoding="utf8")
    hook = "            # A stale PB1 assignment"
    if route_text.count(hook) != 1:
        raise ValueError("Unexpected Q route fixture")
    route_text = route_text.replace(hook, """            if dial == 13:
                from duolog_routes import check_slots
                check_slots(host, ids, owner, cells, table, slots, draws, read, put)
""" + hook)
    routes.write_text(route_text, encoding="utf8")
    shutil.copyfile(ROOT / "dev/duolog_routes.py", path.with_name("duolog_routes.py"))



def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("package", type=Path, help="Extracted S5 Assistant 4.1.0 Full directory")
    ap.add_argument("--name", default="copilot410", help="New directory name under .local")
    ap.add_argument("--switchlog-r1", action="store_true",
                    help="Stage the isolated experimental SwitchLog R1 video tables")
    args = ap.parse_args()
    if not re.fullmatch("[a-zA-Z0-9_-]+", args.name):
        ap.error("Invalid local build name")
    pack = args.package
    archive = pack / "Source/Luminol/Runtime410.zip"
    payload = pack / "Payload"
    fw = payload / "S5___V29_DEVKIT_NET.bin"
    verify(archive, ARCHIVE)
    verify(fw, NET)
    manifest = json.loads((pack / "runtime/manifest.json").read_text(encoding="utf-8-sig"))
    if manifest["profile"] != "net-s5bd-v4" or len(manifest["files"]) != 30:
        raise ValueError("Wrong runtime")
    for item in manifest["files"]:
        verify(payload / item["path"], item["sha256"])
    curve_src = ROOT / "dev"
    if args.switchlog_r1:
        from switchlog_r1 import make, SRC as r1_src
        make()
        curve_src = r1_src
    root = ROOT / ".local" / args.name
    root.mkdir(parents=True, exist_ok=False)
    with zipfile.ZipFile(archive) as z:
        if any(not (root / p).resolve().is_relative_to(root.resolve()) for p in z.namelist()):
            raise ValueError("Unsafe path")
        z.extractall(root)
    folder = root / "Luminol/plugins"
    shutil.copytree(SRC / "aimic_inc", folder / "aimic_inc")
    patch_lab(folder / "lumixlab.c")
    port_plugin(folder, "aimic", "aimic", ("aimic_inc/photo.h",))
    port_plugin(folder, "logprobe", "logprobe")
    # Multi-curve fork of upstream lc3curve (ARRI LogC3 default, plus LogC4,
    # RED Log3G10, Sony S-Log3, Canon C-Log3, Nikon N-Log, DJI D-Log).
    shutil.copyfile(curve_src / "lc3curve_multi.c", folder / "lc3curve.c")
    shutil.copyfile(curve_src / "lc3curve_curves.h", folder / "lc3curve_curves.h")
    shutil.copyfile(ROOT / "dev/lc3curve_marks.h", folder / "lc3curve_marks.h")
    shutil.copyfile(ROOT / "dev/lc3curve_clips.h", folder / "lc3curve_clips.h")
    extend_curve_test(folder.parent / "tools/test_lc3curve_qemu.py")
    print("Staged source only:", folder.parent)


if __name__ == "__main__":
    main()
