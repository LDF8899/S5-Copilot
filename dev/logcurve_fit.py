#!/usr/bin/env python3
"""Fit analytic camera log curves onto the DC-S5 V2.90 G48 (48-segment) and
G28 (28-segment) gamma grids and emit the C tables used by lc3curve.c.

The camera grid is a piecewise-linear 17-bit lookup with 4-bit segment widths
and u16 "quarter-code" increments (4 units = one full-range 10-bit code).
The grid covers scene-linear luminance L = 0..15.370 relative to 18% grey
L = 0.18 (the stock V-Log grid's 139008/4096 range with scale 8777.5533).
Each segment increment must stay in 0..323 quarter-codes (the maximum used by
the stock tables).

Curves are official published equations:
  ARRI LogC3 EI800 SUP 3.x, ARRI LogC4 (Cooper & Brendel 2022),
  RED Log3G10 (Red white paper rev C), Sony S-Log3, Canon Log 3 (full range),
  Fujifilm F-Log2, Nikon N-Log, DJI D-Log.
The exposure scale k (<=1) maps the S5 IMX410 sensor range to the curve so the
stock grid can represent it without exceeding 10-bit full scale (no highlight
clipping) and without exceeding the 323 quarter-code segment limit.
"""
from __future__ import annotations

import argparse
import math
from itertools import accumulate
from pathlib import Path

import numpy as np

# Stock DC-S5 V2.90 G48 record at 0x06ECC01C (widths +12, deltas +60)
STOCK_W48 = [11, 10, 9, 8, 7, 7, 7, 7, 7, 7, 7, 7, 8, 8, 8, 8, 9, 9, 9, 9,
             10, 10, 10, 10, 11, 11, 11, 11, 12, 12, 12, 12, 12, 12, 12, 12,
             12, 12, 12, 12, 12, 13, 13, 13, 13, 13, 13, 14]
STOCK_D48 = [0, 0, 0, 0, 256, 256, 323, 209, 140, 105, 84, 69, 113, 92, 75, 63,
             103, 85, 70, 58, 99, 83, 69, 58, 98, 81, 68, 57, 97, 79, 67, 58,
             51, 45, 41, 37, 34, 32, 30, 28, 26, 48, 43, 39, 36, 33, 31, 56]
# Stock DC-S5 V2.90 G28 record at 0x06EC6DD8 (28 widths + 28 deltas)
STOCK_W28 = [11, 10, 9, 8, 7, 7, 7, 7, 8, 8, 9, 9, 10, 10, 10, 10,
             11, 11, 11, 12, 12, 13, 13, 13, 13, 14, 15, 15]
STOCK_D28 = [0, 0, 0, 0, 256, 256, 323, 209, 245, 153, 205, 138, 188, 128, 99, 83,
             127, 98, 81, 125, 97, 146, 109, 86, 71, 116, 166, 120]
BLACK = 4096
SCALE = 8777.553315674246

# Upstream lc3curve.c ARRI LogC3 arrays (SHA256 ecd49147... of the 120B shadow)
ARRI_D48 = [0, 0, 0, 0, 59, 321, 319, 208, 137, 106, 85, 73,
            115, 91, 75, 65, 107, 84, 71, 63, 102, 82, 69, 60,
            101, 80, 69, 60, 99, 80, 68, 59, 52, 46, 42, 38,
            36, 32, 31, 28, 27, 49, 44, 40, 36, 35, 31, 57]
ARRI_D28 = [0, 0, 0, 0, 59, 321, 319, 213, 243, 157, 206, 140,
            191, 130, 101, 84, 127, 101, 83, 127, 100, 149, 109, 89,
            73, 122, 170, 119]
TAG_ARRI = 0x39B6DA0C


def inv_vlog(v: float) -> float:
    return (v - .125) / 5.6 if v < .181 else 10 ** ((v - .598206) / .241514) - .00873


def grid(widths):
    x = [0, *accumulate(1 << w for w in widths)]
    return np.array([(i - BLACK) / SCALE for i in x])


def _cbrt(x: float) -> float:
    return math.copysign(abs(x) ** (1 / 3), x)


# --- official curve equations (scene-linear L relative to 18% grey = 0.18) ---
def logc3(L):
    return (0.247190 * math.log10(5.555556 * L + 0.052272) + 0.385537
            if L > 0.010591 else 5.367655 * L + 0.092809)


_C4A = (2 ** 18 - 16) / 117.45
_C4B = (1023 - 95) / 1023
_C4C = 95 / 1023
_C4S = (7 * math.log(2) * 2 ** (7 - 14 * _C4C / _C4B)) / (_C4A * _C4B)
_C4T = (2 ** (14 * (-_C4C / _C4B) + 6) - 64) / _C4A


def logc4(L):
    return (((math.log2(_C4A * L + 64) - 6) / 14) * _C4B + _C4C
            if L >= _C4T else (L - _C4T) / _C4S)


def log3g10(L):
    x = L + 0.01
    return 15.1927 * x if x < 0 else 0.224282 * math.log10(1 + 155.975327 * x)


def slog3(L):
    return ((420 + math.log10((L + 0.01) / 0.19) * 261.5) / 1023
            if L >= 0.01125 else (L * (171.2102946929 - 95) / 0.01125 + 95) / 1023)


def clog3(L):
    # Canon white paper full-range formula; Canon x = reflection / 0.9.
    x = L / 0.9
    if x < -0.014:
        return -0.36726845 * math.log10(1 - 14.98325 * x) + 0.12783901
    if x <= 0.014:
        return 1.9754798 * x + 0.12512219
    return 0.36726845 * math.log10(14.98325 * x + 1) + 0.12240537


def flog2(L):
    return (8.799461 * L + 0.092864 if L < 0.000889
            else 0.245281 * math.log10(5.555556 * L + 0.064829) + 0.384316)


def nlog(L):
    return (650 * _cbrt(L + 0.0075) / 1023 if L < 0.328
            else (150 * math.log(L) + 619) / 1023)


def dlog(L):
    return (6.025 * L + 0.0929 if L <= 0.0078
            else math.log10(L * 0.9892 + 0.0108) * 0.256663 + 0.584555)


CURVES = [
    # name, function, exposure-scale k (maps IMX410 range onto the curve).
    # Fuji F-Log2 is intentionally absent: its steep shadow toe cannot fit
    # the stock 48/28-slice grid without ~6-9 code deep-shadow error (it
    # would need a custom segment-width grid and a separate hardware test).
    ("ARRI LogC3 EI 800", logc3, 1.0),
    ("ARRI LogC4", logc4, 1.0),
    ("RED Log3G10", log3g10, 1.0),
    ("Sony S-Log3", slog3, 0.82),
    ("Canon C-Log3", clog3, 0.88),
    ("Nikon N-Log", nlog, 0.88),
    ("DJI D-Log", dlog, 0.94),
]
EXTRA_INDEX = 1  # curve 1 (ARRI LogC3) is the upstream static packet


def aq(f, L, k):
    return max(0.0, min(4092.0, 4092.0 * f(k * L)))


def fit_grid(f, Ls, k, rad=38):
    """DP fit: knot 6 (black) fixed at rounded analytic target; knots 7.. keep
    within rad quarter-codes; segment deltas constrained to 0..323."""
    xs = np.asarray(Ls, float)
    n = len(xs)
    T = np.array([aq(f, l, k) for l in xs])
    y6 = int(round(T[6]))
    cands = [np.array([y6])]
    for i in range(7, n):
        lo = max(0, int(round(T[i])) - rad)
        hi = min(4092, int(round(T[i])) + rad)
        cands.append(np.arange(lo, hi + 1))
    tt = np.linspace(0, 1, 5)
    cost = np.zeros(1)
    backs = []
    for j in range(len(cands) - 1):
        i = 6 + j
        xt = xs[i] + (xs[i + 1] - xs[i]) * tt
        yt = np.array([aq(f, x, k) for x in xt])
        lo = cands[j][:, None].astype(float)
        hi = cands[j + 1][None, :].astype(float)
        seg = np.mean((lo[:, :, None] + (hi - lo)[:, :, None] * tt[None, None, :]
                       - yt[None, None, :]) ** 2, axis=2)
        D = hi - lo
        valid = (D >= 0) & (D <= 323)
        tot = np.where(valid, cost[:, None] + seg, np.inf)
        kk = np.argmin(tot, axis=0)
        cost = tot[kk, np.arange(len(cands[j + 1]))]
        backs.append(kk)
    if not np.isfinite(cost.min()):
        return None
    j = int(np.argmin(cost))
    pos = [0] * len(cands)
    for jj in range(len(cands) - 1, -1, -1):
        pos[jj] = int(cands[jj][j])
        if jj:
            j = int(backs[jj - 1][j])
    y = np.zeros(n, int)
    y[6:] = pos
    # Below-black ramp: keep monotone and <=323/slice; analytic negative branch
    # is clipped/followed where it fits, otherwise a linear black toe ramp.
    for i in range(5, -1, -1):
        floor = max(0, y[i + 1] - 323)
        tgt = int(round(aq(f, xs[i], k)))
        y[i] = max(floor, min(y[i + 1], max(0, tgt)))
    d = np.diff(y)
    Ld = np.unique(np.concatenate([np.geomspace(1e-4, xs[-1], 1600),
                                   np.linspace(0, xs[-1], 3200)]))
    yq = np.interp(Ld, xs, y / 4.0)
    true = np.clip(np.array([1023 * f(k * l) for l in Ld]), 0, 1023)
    e = np.abs(yq - true)
    return y, d, float(np.sqrt((e ** 2).mean())), float(e.max())


def fnv_shadow(widths, deltas):
    buf = bytes(a | (b << 4) for a, b in zip(widths[0::2], widths[1::2]))
    buf += b"".join(int(v).to_bytes(2, "little") for v in deltas)
    assert len(buf) == 120
    h = 2166136261
    for b in buf:
        h = ((h ^ b) * 16777619) & 0xffffffff
    return h


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--header", type=Path,
                    default=Path(__file__).with_name("lc3curve_curves.h"))
    args = ap.parse_args()
    L48, L28 = grid(STOCK_W48), grid(STOCK_W28)
    # Self-check stock V-Log grid scale / black
    ystock = [0, *accumulate(STOCK_D48)]
    assert abs(scale_of(ystock) - SCALE) < 1e-6
    out_rows = []
    for idx, (name, f, k) in enumerate(CURVES):
        if idx == 0:
            d48, d28 = ARRI_D48, ARRI_D28
            rms48 = peak48 = rms28 = peak28 = 0.0
        else:
            r48 = fit_grid(f, L48, k)
            r28 = fit_grid(f, L28, k)
            if r48 is None or r28 is None:
                raise SystemExit(f"{name}: no feasible fit")
            _, d48, rms48, peak48 = r48
            _, d28, rms28, peak28 = r28
        d48 = [int(v) for v in d48]
        d28 = [int(v) for v in d28]
        assert len(d48) == 48 and len(d28) == 28
        assert min(d48) >= 0 and max(d48) <= 323
        assert min(d28) >= 0 and max(d28) <= 323
        tag = fnv_shadow(STOCK_W48, d48)
        if idx == 0:
            assert tag == TAG_ARRI, hex(tag)
        anchors = (1023 * f(0), 1023 * f(k * 0.18), 1023 * f(k * 0.90),
                   1023 * f(k * L48[-1]))
        out_rows.append((name, k, d48, d28, tag, anchors,
                         rms48, peak48, rms28, peak28))
        print(f"{idx} {name:18s} k={k:.2f} black/18%/90%/max = "
              f"{anchors[0]:.1f}/{anchors[1]:.1f}/{anchors[2]:.1f}/{anchors[3]:.1f} "
              f"tag=0x{tag:08X} deltaMax48={max(d48)} deltaMax28={max(d28)} "
              f"rms/peak48={rms48:.2f}/{peak48:.2f} rms/peak28={rms28:.2f}/{peak28:.2f}")
    # Emit header for extra curves (indices 1..N-1; index 0 stays in lc3curve.c)
    lines = ["/* Generated by dev/logcurve_fit.py; do not edit by hand. */",
             "#ifndef LC3CURVE_CURVES_H", "#define LC3CURVE_CURVES_H", "",
             f"#define LOG_CURVE_TOTAL {len(out_rows) + 1}",  # include Off/V-Log
             f"#define LOG_CURVE_EXTRA {len(out_rows) - 1}", "",
             "static const char *const log_curve_labels[LOG_CURVE_TOTAL] = {"]
    lines.append('    "Off (V-Log)",')
    for row in out_rows:
        lines.append(f'    "{row[0]}",')
    lines += ["};", ""]
    lines.append("static const char *const log_reference[LOG_CURVE_TOTAL] = {")
    lines.append('    "--",')
    for name, k, d48, *_ in out_rows:
        gray = np.interp(0.18, L48, [0, *accumulate(d48)]) / 4
        correction = math.log2(1 / k)
        lines.append(f'    "{gray:.0f} / {correction:+.2f} EV",')
    lines += ["};", ""]
    lines.append("static const char *const log_extra_names[LOG_CURVE_EXTRA] = {")
    for row in out_rows[1:]:
        lines.append(f'    "{row[0]}",')
    lines += ["};", ""]
    lines.append(f"static const uint16_t log_extra_d48[LOG_CURVE_EXTRA][48] = {{")
    for row in out_rows[1:]:
        lines.append("    {" + ", ".join(str(v) for v in row[2]) + "},")
    lines += ["};", ""]
    lines.append(f"static const uint16_t log_extra_d28[LOG_CURVE_EXTRA][28] = {{")
    for row in out_rows[1:]:
        lines.append("    {" + ", ".join(str(v) for v in row[3]) + "},")
    lines += ["};", ""]
    lines.append("static const uint32_t log_extra_tags[LOG_CURVE_EXTRA] = {")
    lines.append("    " + ", ".join(f"0x{row[4]:08X}u" for row in out_rows[1:]))
    lines += ["};", "", "#endif", ""]
    args.header.write_text("\n".join(lines), encoding="utf-8", newline="\n")
    print("wrote", args.header)


def scale_of(ystock):
    x = [0, *accumulate(1 << w for w in STOCK_W48)]
    vals = [(i - BLACK) / inv_vlog(j / 4096)
            for i, j in zip(x[7:], ystock[7:])][::2]
    return sorted(vals)[len(vals) // 2]


if __name__ == "__main__":
    main()
