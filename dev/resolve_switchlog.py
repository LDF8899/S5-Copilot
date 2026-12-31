"""Build Resolve 19 input transforms from the shipped SwitchLog 4.1.0 G48 packets."""
from pathlib import Path
import argparse
import csv
import shutil
import struct
import zlib
import re
import numpy as np
from logcurve_fit import STOCK_W48, SCALE, BLACK, fnv_shadow
from isp_gamut import V_XYZ, XYZ_RWG, T
from import_switchlog import CURVES

HERE = Path(__file__).resolve().parent
X = np.r_[0, np.cumsum(1 << np.array(STOCK_W48))]
LIGHT = (X - BLACK) / SCALE
# Blackmagic DaVinci Wide Gamut / Intermediate, pp. 3–4. Column vectors.
DWG_XYZ = np.array([[.70062239,.14877482,.10105872],
                    [.27411851,.87363190,-.14775041],
                    [-.09896291,-.13789533,1.32591599]])
TO_DWG = np.linalg.solve(DWG_XYZ, V_XYZ)
SIZE = 16369  # 16 intervals per 10-bit code, aligned to quarter-code knots


def tables():
    source = (HERE/'lc3curve_multi.c').read_text(encoding='utf8')
    header = (HERE/'lc3curve_curves.h').read_text(encoding='utf8')
    first = source.split('static const uint16_t delta[48] = {')[1].split('};')[0]
    rest = header.split('log_extra_d48[LOG_CURVE_EXTRA][48] = {')[1].split('};')[0]
    rows = [first, *re.findall(r'\{([^}]+)\}', rest)]
    assert len(rows) == len(CURVES) == 7
    for row, (tag, (label, slug)) in zip(rows, CURVES.items()):
        d = [int(v) for v in re.findall(r'\d+', row)]
        assert len(d) == 48 and f'{fnv_shadow(STOCK_W48, d):08X}' == tag
        y = np.r_[0, np.cumsum(d)] / 4092
        assert np.all(np.diff(y[5:]) > 0) and y[-1] <= 1
        yield tag, label, slug, y


def inverse(v, y):
    # Use the final zero knot for a flat black floor. Outside the fitted
    # highlight range extend the last slope, without claiming recovered detail.
    i = np.clip(np.searchsorted(y, v, side='right')-1, np.flatnonzero(y)[0]-1, 47)
    return LIGHT[i] + (v-y[i])*(LIGHT[i+1]-LIGHT[i])/(y[i+1]-y[i])


def vlog(x):
    return np.where(x < .01, 5.6*x+.125, .241514*np.log10(np.maximum(x,0)+.00873)+.598206)


def di(x):
    return np.where(x <= .00262409, 10.44426855*x,
                    (np.log2(np.maximum(x,0)+.0075)+7)*.07329248)


def dctl(rows):
    keys = ', '.join(f'DL{i}' for i in range(8))
    names = ', '.join(['Stock V Log'] + [r[2].replace('_',' ').replace('-',' ') for r in rows])
    lines = ['// S5 SwitchLog 4.1.0 G48 to DaVinci Wide Gamut / Intermediate. No display rendering.',
             f'DEFINE_UI_PARAMS(dl_profile, S5 Input, DCTLUI_COMBO_BOX, 0, {{ {keys} }}, {{ {names} }})',
             '__DEVICE__ float dl_decode(float v, int mode) {',
             '    if (mode == 0) return v < 0.181f ? (v-0.125f)/5.6f : _exp10f((v-0.598206f)/0.241514f)-0.00873f;']
    for mode, (_, _, _, y) in enumerate(rows,1):
        lines.append(f'    if (mode == {mode}) {{')
        for i in range(np.flatnonzero(y)[0]-1,48):
            slope = (LIGHT[i+1]-LIGHT[i])/(y[i+1]-y[i])
            test = f'if (v < {y[i+1]:.12f}f) ' if i<47 else ''
            lines.append(f'        {test}return {LIGHT[i]:.12f}f + (v - {y[i]:.12f}f)*{slope:.12f}f;')
        lines.append('    }')
    lines += ['    return v;', '}',
              '__DEVICE__ float dl_di(float x) {',
              '    return x <= 0.00262409f ? x*10.44426855f : (_log2f(x+0.0075f)+7.0f)*0.07329248f;', '}',
              '__DEVICE__ float3 transform(int p_Width, int p_Height, int p_X, int p_Y, float p_R, float p_G, float p_B) {',
              '    float r=dl_decode(p_R,dl_profile), g=dl_decode(p_G,dl_profile), b=dl_decode(p_B,dl_profile);']
    for ch, (r,g,b) in zip('xyz',TO_DWG):
        lines.append(f'    float {ch}=dl_di(({r:.10f}f)*r + ({g:.10f}f)*g + ({b:.10f}f)*b);')
    return '\n'.join(lines+['    return make_float3(x,y,z);','}', ''])


def write_chart(path, rgb):
    """16-bit RGB PNG. No display profile or gamma tag, no 8-bit conversion."""
    def chunk(kind, buf):
        return struct.pack('>I',len(buf))+kind+buf+struct.pack('>I',zlib.crc32(kind+buf))
    pixels=np.rint(rgb*65535).astype('>u2')
    h,w,_=pixels.shape
    raw=b''.join(bytes(1)+line.tobytes() for line in pixels)
    path.write_bytes(bytes.fromhex('89504e470d0a1a0a') +
                     chunk(b'IHDR',struct.pack('>IIBBBBB',w,h,16,2,0,0,0)) +
                     chunk(b'IDAT',zlib.compress(raw,9)) + chunk(b'IEND',b''))


def make_charts(out,rows):
    charts=out/'Test'
    charts.mkdir(exist_ok=True)
    gray=[0,.002,.005,.01,.02,.045,.09,.18,.36,.72,.9,1.44,2.88,5.76,11.52,15.3]
    neutral=np.repeat(np.array(gray)[:,None],3,axis=1)
    colors=np.array([[.8,.04,.04],[.04,.8,.04],[.04,.04,.8],[.8,.8,.04],
                     [.04,.8,.8],[.8,.04,.8],[.45,.22,.13],[.18,.18,.18]])
    scene=np.vstack([np.tile(np.repeat(neutral,80,axis=0),(480,1,1)),
                     np.tile(np.repeat(colors,160,axis=0),(240,1,1))])
    write_chart(charts/'Reference_VLog.png',vlog(scene))
    for tag,label,slug,y in rows:
        write_chart(charts/(slug+'.png'),np.interp(scene,LIGHT,y))


def build(out):
    lut = out/'SwitchLog_G48'
    lut.mkdir(exist_ok=True, parents=True)
    studio = out/'Studio'
    studio.mkdir(exist_ok=True)
    rows = list(tables())
    make_charts(out,rows)
    scripts=studio/'Scripts'
    scripts.mkdir(exist_ok=True)
    for action in ('Preview','Apply'):
        shutil.copyfile(HERE/'resolve_match.py',scripts/f'SwitchLog_{action}.py')
    shutil.copyfile(HERE/'import_switchlog.py',out/'import_switchlog.py')
    shutil.copyfile(HERE/'resolve_guide.html',out/'使用指南.html')
    (studio/'SwitchLog_G48_to_DWG.dctl').write_text(dctl(rows), encoding='ascii')
    np.testing.assert_allclose(DWG_XYZ@TO_DWG, V_XYZ, atol=1e-10)
    np.testing.assert_allclose(XYZ_RWG@DWG_XYZ@TO_DWG,T,atol=1e-10)
    np.testing.assert_allclose(di(.18),.336043,atol=1e-6)
    u = np.linspace(0,1,SIZE)
    scene = (np.arange(BLACK,X[-1]+1)-BLACK)/SCALE
    report = [['input','g48','black_10bit','gray18_10bit','white90_10bit','peak_10bit',
               'lut_peak_error_vlog_codes','rounded_input_p95_error_vlog_codes','rounded_input_peak_error_vlog_codes']]
    for tag,label,slug,y in rows:
        path = lut/f'S5_{slug}_to_VLog.cube'
        data = np.clip(vlog(inverse(u,y)),0,1)
        np.savetxt(path, np.repeat(data[:,None],3,axis=1),fmt='%.10f',
                   header=f'LUT_1D_SIZE {SIZE}\nLUT_1D_INPUT_RANGE 0.0 1.0',comments='')
        check = np.loadtxt(path,skiprows=2)
        assert check.shape==(SIZE,3) and np.all(check==check[:,0:1])
        assert np.min(np.diff(check[:,0]))>=0
        encoded = np.interp(scene,LIGHT,y)
        target = vlog(scene)
        recon = np.interp(encoded,u,check[:,0])
        err = abs(target-recon)*1023
        rounded = abs(target-np.interp(np.round(encoded*1023)/1023,u,check[:,0]))*1023
        assert err.max()<.01, (slug,err.max())
        np.testing.assert_allclose(inverse(encoded,y),scene,atol=1e-12)
        anchors = np.interp([0,.18,.9,LIGHT[-1]], LIGHT, y)*1023
        report.append([label,tag,*[f'{v:.3f}' for v in anchors],
                       f'{err.max():.6f}',f'{np.percentile(rounded,95):.4f}',f'{rounded.max():.4f}'])
        print(*report[-1])
    with (out/'validation.csv').open('w',encoding='utf8',newline='') as f:
        csv.writer(f).writerows(report)
    print('G48 samples per profile:',len(scene),'VLog gray:',vlog(.18),'DI gray:',di(.18))


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out',type=Path,default=HERE.parent/'build'/'SwitchLog-Resolve19')
    build(parser.parse_args().out)
