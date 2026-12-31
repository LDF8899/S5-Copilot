"""Synthetic LP5 style comparisons and LP4 regression. No camera required."""
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
import runpy
import struct
from logcurve_fit import STOCK_W48, STOCK_D48

reader = runpy.run_path(str(Path(__file__).with_name("read-logprobe.py")))
packet = bytes(a | b << 4 for a, b in zip(STOCK_W48[::2], STOCK_W48[1::2]))
packet += struct.pack("<48H", *STOCK_D48)


def sample(mask=0, wrong=False, bad_table=False):
    buf = bytearray(6736)
    struct.pack_into("<4sII", buf, 0, b"LPD4", 1, 24)
    for i in range(24):
        clip, stage = divmod(i, 6)
        pos = 12 + i * 280
        style = 10 if clip % 2 or wrong else 0
        struct.pack_into("<I4BI", buf, pos, i+1, style, 1 <= stage <= 4,
                         mask if i == 2 else 0, 1, style)
        if style and not bad_table:
            buf[pos+160:pos+280] = packet
    struct.pack_into("<I", buf, 6732, reader["fnv32"](buf[:-4]))
    return buf


def check(buf, lp5=True):
    out = StringIO()
    with redirect_stdout(out):
        rows = reader["lp4"](buf, lp5)
    return rows, out.getvalue()


assert "组0 三个稳定时点一致响应的字序号（从0开始） [0]" in check(sample())[1]
assert "样本不足" in check(sample(mask=1))[1]
assert len(check(sample(), False)[0]) == 12 * 8
for data in (sample(wrong=True), sample(bad_table=True), sample()[:-1]):
    try:
        check(data)
    except ValueError:
        continue
    raise AssertionError("invalid session accepted")
print("PASS LP5 style, repeatability, unstable samples, V-Log control, DAT and LP4 regression")
