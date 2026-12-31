"""Compare four-clip LP1 through LP5 sessions from a DC-S5 dataset."""
import argparse
import json
from pathlib import Path
import re
import subprocess
import struct
import xml.etree.ElementTree as ET

STAGES = ("待机", "检测开录", "录制稳定", "停录后")
OFFSETS = (0x864, 0x89C, 0x8D4, 0x90C)


class ProbeRows(dict):
    lp2 = False


def lp2_detail(raw, rows):
    used, dropped = struct.unpack_from("<II", raw, 2380)
    if used > 96:
        raise ValueError("LP2 事件数异常")
    print(f"LP{chr(raw[3])} 变化记录 {used}，达到容量后未记录的变化轮询 {dropped}")
    for i in range(used):
        ms, a, b, x, y, style, rec = struct.unpack_from("<III4B", raw, 2388 + i * 16)
        print(f"  {ms:6} ms 格调 {style} REC {rec}  37={x}/{a} 36={y}/{b}")
    print("37、36 表示两个请求缓存，分支/索引仅供排查，不能证明硬件已经使用。")
    for stage, title in enumerate(STAGES):
        series = [[] for _ in range(8)]
        for clip in range(1, 5):
            if (clip, stage) not in rows:
                continue
            base = 12 + ((clip-1)*4+stage)*148
            modes = struct.unpack_from("<8I8H", raw, base+100)
            row = rows[clip, stage]
            mask = row[4]
            for ch in range(2):
                idx, w, h, branch, gate, nz, changed = struct.unpack_from("<IHH4B", raw, base+76+12*ch)
                ok = gate and not changed and not (mask & (1 << ch))
                if not ok:
                    mask |= 1 << ch
                state = "候选" if ok else "排除"
                print(f"  {title} {clip} 请求{37-ch} {branch}/{idx}  +124={w} +126={h} +0C非零={nz}  {state}")
            rows[clip, stage] = (*row[:4], mask, row[5])
            for k in range(8):
                if not mask & (1 << k):
                    series[k].append((modes[k], modes[8+k]))
        for k, values in enumerate(series):
            if len(values) == 4 and values[0] != values[1] and values[:2] == values[2:]:
                print(f"  {title} {bank_name(k)} 控制字或头部摘要呈 A/B/A/B {values}")


def bank_name(k):
    return f"请求{37-k}" if k < 2 else f"固定分支{k+2}"


def lp3_detail(raw, rows):
    print("LP3 原始窗口，按 V-Log 色温 A/B/A/B 检查。变化不等于色彩矩阵。")
    for stage, label in enumerate(STAGES):
        group = [rows.get((i, stage)) for i in range(1, 5)]
        if any(r is None or r[1] != 10 for r in group):
            print(label, "缺少样本或非全程 V-Log，跳过色温比较")
            continue
        eligible = hits = 0
        for slot in range(8):
            if any(r[4] & (1 << slot) for r in group):
                continue
            samples = [i*4+stage for i in range(4)]
            if slot < 2:
                requests = {raw[12+i*148+76+12*slot:12+i*148+85+12*slot] for i in samples}
                if len(requests) != 1:
                    print(label, bank_name(slot), "选择器或尺寸变化，跳过")
                    continue
            for w, offset in enumerate((0x82c, 0x1480, 0x1c98, 0x51c4)):
                eligible += 1
                a,b,c,d = [struct.unpack_from("<12H", raw, 3924+i*768+slot*96+w*24)
                           for i in samples]
                changes = [j for j in range(12) if a[j] == c[j] and b[j] == d[j] and a[j] != b[j]]
                if not changes:
                    continue
                hits += 1
                print(label, bank_name(slot), f"+0x{offset:X}", "重复变化字索引", changes)
                for name, values in zip("AB", (a,b)):
                    print(" ", name, " ".join(f"{v:04x}" for v in values))
        print(label, f"重复变化窗口 {hits}/{eligible}，仅统计可比较窗口")


def read_session(path):
    raw = path.read_bytes()
    lp2 = raw.startswith((b"LPD2", b"LPD3"))
    if path.suffix.lower() != ".dat" and not lp2 and not raw.startswith(b"LPD1"):
        text = raw.replace(b"\x00", b"\n").decode("utf-8", "replace")
        if text.rfind("[LP3]") > max(text.rfind("[LP1]"), text.rfind("[LP2]")):
            raise ValueError("LP3 原始窗口仅在 LP3A.DAT 或 LP3B.DAT 中")
        if text.rfind("[LP2]") > text.rfind("[LP1]"):
            raise ValueError("LP2 需要请求缓存记录，请选择 LP2A.DAT 或 LP2B.DAT")
        return parse(text)
    if (len(raw), raw[:4]) not in ((1232, b"LPD1"), (3928, b"LPD2"), (16216, b"LPD3")):
        raise ValueError("数据格式或长度错误")
    h = 2166136261
    for byte in raw[:-4]:
        h = ((h ^ byte) * 16777619) & 0xffffffff
    seq, count = struct.unpack_from("<II", raw, 4)
    if not seq or h != int.from_bytes(raw[-4:], "little"):
        raise ValueError("采样校验失败，请检查另一份 DAT")
    lines = ["[LP1] begin"]
    for i in range(16):
        ms, *values = struct.unpack_from("<I32H6B2x", raw, 12 + i * (148 if lp2 else 76))
        style, copy, source, rec, unstable, valid = values[32:]
        if not valid:
            continue
        groups = ["".join(f"{v:04x}" for v in values[k:k+4]) for k in range(0, 32, 4)]
        fields = [i // 4 + 1, i % 4, ms, rec, style, copy, source, unstable]
        lines.append("[LP1] " + " ".join(map(str, fields + groups)))
    if len(lines) != count + 1:
        raise ValueError("采样数不符")
    print(f"{path.name}  轮次 {seq}  有效样本 {count}/16")
    rows = ProbeRows(parse("\n".join(lines + ["[LP1] end"])))
    if lp2:
        rows.lp2 = True
        lp2_detail(raw, rows)
        if raw.startswith(b"LPD3"):
            lp3_detail(raw, rows)
    return rows


def parse(data):
    start = data.rfind("[LP1] begin")
    if start < 0:
        raise ValueError("没有找到 LP1 会话开头")
    body, end, tail = data[start:].partition("[LP1] end")
    if not end or "[LP1]" in tail:
        raise ValueError("最后一轮日志不完整，请保留整份 S5_DK.LOG")
    rows = {}
    previous_ms = -1
    for line in body.splitlines()[1:]:
        if "[LP1]" not in line:
            continue
        fields = line.split("[LP1]", 1)[1].split()
        if len(fields) != 16 or not all(re.fullmatch("[0-9a-f]{16}", s) for s in fields[8:]):
            raise ValueError("LP1 行缺失或损坏")
        clip, stage, ms, rec, style, copy, source, unstable = map(int, fields[:8])
        if not (1 <= clip <= 4 and 0 <= stage <= 3 and ms > previous_ms
                and rec == int(stage in (1, 2)) and 0 <= unstable <= 255
                and all(0 <= v <= 255 for v in (style, copy, source))):
            raise ValueError("阶段、时间或状态异常")
        if (clip, stage) in rows:
            raise ValueError("阶段重复")
        rows[clip, stage] = (ms, style, copy, source, unstable, fields[8:])
        previous_ms = ms
    return rows


def movie_info(path):
    result = subprocess.run(
        ["ffprobe", "-v", "error", "-select_streams", "v:0", "-of", "json",
         "-show_entries", "format_tags:stream=width,height,avg_frame_rate,pix_fmt,color_range",
         str(path)], check=True, capture_output=True)
    data = json.loads(result.stdout)
    tags = data.get("format", {}).get("tags", {})
    xml = tags.get("com.panasonic.Semi-Pro.metadata.xml")
    if not xml or not data.get("streams"):
        raise ValueError(f"{path.name} 缺少原厂拍摄信息或视频流")
    root = ET.fromstring(xml)
    values = [root.findtext(".//{*}" + key) for key in
              ("ModelName", "ISOSensitivity", "CaptureGamma", "CaptureGamut", "WhiteBalanceColorTemperature")]
    return (*values, data["streams"][0])


def check_movies(paths, control, check_wb=False):
    records = [movie_info(path) for path in paths]
    for i, (path, record) in enumerate(zip(paths, records)):
        model, iso, gamma, gamut, wb, stream = record
        print(f"{i+1}  {path.name}  {model}  ISO {iso}  {gamma} / {gamut}  WB {wb}")
        if check_wb and wb != ("3200K", "5600K")[i % 2]:
            print("  色温标签缺失或与 LP4 计划不符，请勿将 A/B 差异直接归因于白平衡")
        if model != "DC-S5" or not iso or not gamma:
            raise ValueError(f"{path.name} 缺少可复核的 DC-S5 拍摄条件")
        if (gamma == "V-Log") != (control or i % 2 == 1):
            raise ValueError(f"{path.name} 的 Gamma 与拍摄顺序不符")
        if gamma == "V-Log" and gamut != "V-Gamut":
            raise ValueError(f"{path.name} 的 V-Gamut 标签缺失或不匹配")
        if stream != records[0][-1] or iso != records[0][1]:
            print("  录制规格、数据范围或 ISO 与第一段不同，需核对混杂因素")


def compare(rows, control):
    for stage, label in enumerate(STAGES):
        group = [rows.get((clip, stage)) for clip in range(1, 5)]
        if None in group:
            print(f"{label} 缺少样本，跳过")
            continue
        styles = [r[1] for r in group]
        print(f"{label}  格调 {styles}  副本 {[r[2] for r in group]} / {[r[3] for r in group]}")
        if styles != ([10]*4 if control else [0, 10, 0, 10]):
            print("  格调顺序与实验不符，跳过")
            continue
        candidates = []
        skipped = []
        for slot in range(8):
            if any(row[4] & (1 << slot) for row in group):
                skipped.append(slot)
                continue
            for index, offset in enumerate(OFFSETS):
                left = index * 4
                a, b, c, d = [row[5][slot][left:left+4] for row in group]
                if a == c and b == d and a != b:
                    name = bank_name(slot) if getattr(rows, "lp2", False) else f"槽{slot}"
                    candidates.append(f"{name} +0x{offset:X} ({a}/{b})")
        if skipped:
            print(f"  无效或不稳定，排除槽 {skipped}")
        print("  A/B/A/B 重复差异", "，".join(candidates) or "未检出")


def fnv32(data):
    h = 2166136261
    for byte in data:
        h = (h ^ byte) * 16777619 & 0xffffffff
    return h



def lp4(raw, lp5=False):
    offsets = (0x315c, 0x3184, 0x3350, 0x3128, 0x32b8, 0x3270, 0x3120, 0x3370)
    first = (0, 8, 17, 25, 28, 32, 36, 38, 68)
    phases = ("待机", "开录", "1.5s", "3s", "4.5s", "停录后")
    if len(raw) != 6736 or raw[:4] != b"LPD4" or fnv32(raw[:-4]) != int.from_bytes(raw[-4:], "little"):
        raise ValueError("LP4 格式或校验失败，请核对另一份 DAT")
    seq, count = struct.unpack_from("<II", raw, 4)
    rows, last = {}, -1
    print(f"LP4 第 {seq} 轮，有效时点 {count}/24")
    for i in range(24):
        clip, stage = divmod(i, 6)
        pos = 12+i*280
        ms, style, rec, mask, valid = struct.unpack_from("<I4B", raw, pos)
        if not valid:
            continue
        if valid != 1 or ms <= last or rec != (1 <= stage <= 4):
            raise ValueError("LP4 时间或采样阶段不符")
        last = ms
        blocks = [raw[pos+8+4*a:pos+8+4*b] for a,b in zip(first, first[1:])]
        tag = fnv32(blocks[7])
        gamma = {0x7e6fb96a:"原厂表匹配", 0x39b6da0c:"LogC3 表匹配"}.get(tag, f"{tag:08x}")
        if mask & 128:
            gamma = "双读不一致"
        print(f"片段{clip+1} {phases[stage]} {ms}ms 格调{style} 双读差异掩码{mask:02x} G48 {gamma}")
        if lp5 and style != (0, 10)[clip % 2]:
            raise ValueError(f"LP5 片段{clip+1} 格调不符，预期标准/V-Log/标准/V-Log")
        if lp5 or style == 10:
            for k, data in enumerate(blocks):
                if not mask & (1 << k):
                    rows[clip,stage,k] = struct.unpack(f"<{len(data)//4}I", data)
    if not seq or count != sum(raw[19+i*280] for i in range(24)):
        raise ValueError("LP4 样本数或轮次错误")
    if lp5:
        print("LP5 标准/V-Log 交替，排除双读不一致。格调相关不等于色彩矩阵。")
        for clip in (1, 3):
            for stage in (2, 3, 4):
                packet = rows.get((clip, stage, 7))
                if not packet or fnv32(struct.pack("<30I", *packet)) != 0x7e6fb96a:
                    raise ValueError("稳定期 V-Log 原厂 G48 对照缺失或不匹配")
        for k in (0, 1, 2, 7):
            hits = []
            for stage in (2, 3, 4):
                a,b,c,d = [rows.get((clip,stage,k)) for clip in range(4)]
                if None not in (a,b,c,d):
                    hits.append({j for j,v in enumerate(a) if v == c[j] and b[j] == d[j] and v != b[j]})
            common = sorted(set.intersection(*hits)) if len(hits)==3 else "样本不足"
            print(f"组{k} 三个稳定时点一致响应的字序号（从0开始） {common}")
    else:
        print("仅比较全程 V-Log、双读一致的组。A/B/A/B 是条件相关线索，不能证明 CCM。")
    for k, addr in enumerate(offsets):
        values = [v for (c,s,j),v in rows.items() if j == k]
        print(f"0x08AB{addr:04X} 可用 {len(values)}/24，完整数据有 {len(set(values))} 种")
        for stage, phase in enumerate(phases):
            four = [rows.get((c,stage,k)) for c in range(4)]
            if None in four:
                continue
            for j, (a,b,c,d) in enumerate(zip(*four)):
                if a == c and b == d and a != b:
                    print(f"  {phase} 0x08AB{addr+4*j:04X} A/B {a:08x} / {b:08x}")
    return rows


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("--movies", nargs=4, type=Path, help="按拍摄顺序给出四个原始 MOV，需 ffprobe")
    parser.add_argument("--control", action="store_true", help="四段都用 V-Log，仅交替改变一个条件")
    parser.add_argument("--lp5", action="store_true", help="用 LP4 采集固定白平衡的标准/V-Log 交替对照")
    args = parser.parse_args()
    try:
        with args.log.open("rb") as stream:
            magic = stream.read(4)
            if not args.lp5:
                args.control |= magic in (b"LPD3", b"LPD4")
        if args.lp5:
            if magic != b"LPD4" or not args.movies or args.control:
                raise ValueError("LP5 需要 LP4 DAT 和 --movies 四段原片，不与 --control 合用")
            if len({p.resolve() for p in args.movies}) != 4:
                raise ValueError("LP5 需要四个不同的原片")
            records = [movie_info(path) for path in args.movies]
            for i,(model,iso,gamma,gamut,wb,stream) in enumerate(records):
                print(args.movies[i].name, model, iso, gamma, gamut, wb, stream)
                if (model != "DC-S5" or iso != "640" or wb != "5600K"
                        or (gamma or "").upper() != ("STANDARD", "V-LOG")[i % 2]
                        or (gamut or "").upper().replace(".", "") != ("BT709", "V-GAMUT")[i % 2]):
                    raise ValueError("LP5 拍摄条件不符，核对机型、格调、色域、ISO 640 和 5600K")
                ref = records[0][-1]
                if (any(stream.get(k) != ref.get(k) for k in ("width", "height", "avg_frame_rate", "pix_fmt"))
                        or stream != records[i % 2][-1]):
                    raise ValueError("LP5 录制规格或同格调数据范围不一致")
        elif args.movies:
            check_movies(args.movies, args.control, magic == b"LPD4")
        if magic == b"LPD4":
            lp4(args.log.read_bytes(), args.lp5)
        elif args.log.suffix.lower() == ".log" and b"[LP4]" in args.log.read_bytes():
            raise ValueError("LP4 请读取 LP4A.DAT 或 LP4B.DAT")
        else:
            compare(read_session(args.log), args.control)
    except (OSError, ValueError, ET.ParseError, subprocess.CalledProcessError) as error:
        parser.error(str(error))
