"""Compare one four-clip LP1 session from a DC-S5 S5_DK.LOG."""
import argparse
import json
from pathlib import Path
import re
import subprocess
import xml.etree.ElementTree as ET

STAGES = ("待机", "检测开录", "录制稳定", "停录后")
OFFSETS = (0x864, 0x89C, 0x8D4, 0x90C)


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
              ("ModelName", "ISOSensitivity", "CaptureGamma", "CaptureGamut")]
    return (*values, data["streams"][0])


def check_movies(paths, control):
    records = [movie_info(path) for path in paths]
    for i, (path, record) in enumerate(zip(paths, records)):
        model, iso, gamma, gamut, stream = record
        print(f"{i+1}  {path.name}  {model}  ISO {iso}  {gamma} / {gamut}")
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
                    candidates.append(f"槽{slot} +0x{offset:X} ({a}/{b})")
        if skipped:
            print(f"  两次读取不一致，排除槽 {skipped}")
        print("  A/B/A/B 重复差异", "，".join(candidates) or "未检出")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("--movies", nargs=4, type=Path, help="按拍摄顺序给出四个原始 MOV，需 ffprobe")
    parser.add_argument("--control", action="store_true", help="四段都用 V-Log，仅交替改变一个条件")
    args = parser.parse_args()
    try:
        if args.movies:
            check_movies(args.movies, args.control)
        compare(parse(args.log.read_bytes().replace(b"\x00", b"\n").decode("utf-8", "replace")), args.control)
    except (OSError, ValueError, ET.ParseError, subprocess.CalledProcessError) as error:
        parser.error(str(error))
