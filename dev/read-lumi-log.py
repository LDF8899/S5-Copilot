"""Offline replay of the field build's local, numeric-only JSONL. No network calls."""
import argparse, collections, json, pathlib, statistics

def summarize(path):
    rows = []
    for number, line in enumerate(path.read_text(encoding="utf-8-sig").splitlines(), 1):
        try:
            row = json.loads(line)
            if not isinstance(row, dict) or "type" not in row:
                raise ValueError()
            rows.append(row)
        except ValueError:
            print("忽略异常行", number)
    for session in dict.fromkeys(e.get('session') for e in rows):
        group = [e for e in rows if e.get('session') == session]
        print("\n会话", session, dict(collections.Counter(e["type"] for e in group)))
        beats = [e for e in group if e["type"] == "ping"]
        if beats:
            dt = [e["interval_ms"] for e in beats]
            print("心跳间隔中位 / 最长 ms", statistics.median(dt),max(dt),
                  "熄屏心跳",sum(e.get("screen") is False for e in beats))
            print("默认网络",dict(collections.Counter(e.get("route") for e in beats)))
        for e in group:
            if e["type"] in ("usage","http","disconnect"):
                print(e["ms"],e["type"],e.get("usage",e.get("code",e.get("cause"))),
                      e.get("phase","") if e["type"]=="disconnect" else "")
            if e["type"] not in ("sample","voice","auto","manual"):
                continue
            # Receiver emits "voice" both at the transfer header and after
            # saving the clip. Only the second event carries the snapshot.
            obj=e.get("ctx")
            if not isinstance(obj,dict):
                if e["type"]=="voice" and "bytes" in e:
                    print("开始接收语音，字节数",e["bytes"])
                else:
                    print("缺少参数快照",e.get("index",e["type"]))
                continue
            print(e.get("index",e["type"]),e.get("target",""),end="  ")
            print(" ".join(f"{k}={obj.get(k,'?')}" for k in ("prog","av","tv","isox","ev","fm","wm","st","focal")),end="  ")
            z=obj.get("z","")
            if not isinstance(z,str) or len(z)!=576 or any(c not in "0123456789abcdefABCDEF" for c in z):
                print("亮度缺失或格式异常")
                continue
            cells=[int(z[n:n+4],16) for n in range(0,576,4)]
            if not any(cells):
                print("144 区全黑，无峰值")
                continue
            peak=cells.index(max(cells))
            print("原始亮区峰值行列",peak//12+1,peak%12+1,"范围",min(cells),max(cells))
    return len(rows)

if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("log",type=pathlib.Path)
    args=p.parse_args()
    if not summarize(args.log):
        raise SystemExit("没有有效事件")
