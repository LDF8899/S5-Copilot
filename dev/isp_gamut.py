"""Offline DC-S5 V-Log reference. See ISP-gamut.md for sources and limits."""
import json
import subprocess
import sys

import numpy as np


# D65, column vectors. Manufacturer tables, rounded to six decimal places.
V_XYZ = np.array([[.679644, .152211, .118600],
                  [.260686, .774894, -.035580],
                  [-.009310, -.004612, 1.102980]])
XYZ_RWG = np.array([[1.412807, -.177523, -.151771],
                    [-.486203, 1.290697, .157401],
                    [-.037139, .286376, .687680]])
RWG_XYZ = np.array([[.735275, .068609, .146571],
                    [.286694, .842979, -.129673],
                    [-.079681, -.347343, 1.516081]])
T = XYZ_RWG @ V_XYZ


def decode_vlog(v):
    return np.where(v < .181, (v - .125) / 5.6,
                    10 ** ((v - .598206) / .241514) - .00873)


def log3g10(linear):
    x = np.asarray(linear) + .01
    return np.where(x < 0, 15.1927 * x,
                    .224282 * np.log10(1 + 155.975327 * np.maximum(x, 0)))


def convert(vlog_rgb):
    return log3g10(decode_vlog(vlog_rgb) @ T.T)


def check():
    np.testing.assert_allclose(RWG_XYZ @ T, V_XYZ, atol=2e-6)
    np.testing.assert_allclose(T.sum(axis=1), 1, atol=2e-6)
    np.testing.assert_allclose(log3g10([-.02, -.01, 0, .18, 1, 184.322]),
                               [-.151927, 0, .091551, .333333, .493449, 1], atol=2e-6)
    np.testing.assert_allclose(decode_vlog(.125), 0)
    np.testing.assert_allclose(convert(np.full(3, .598206 + .241514*np.log10(.18873))),
                               1/3, atol=2e-6)
    # Q14 is a numerical experiment only. S5 coefficient format is unknown.
    q = np.rint(T * 16384).astype(int)
    q[np.arange(3), T.argmax(axis=1)] += 16384 - q.sum(axis=1)
    np.testing.assert_array_equal(q.sum(axis=1), [16384]*3)
    print('V-Gamut -> RWG\n', T, '\nQ14 example\n', q)


def samples(path):
    info = json.loads(subprocess.check_output([
        'ffprobe', '-v', 'error', '-select_streams', 'v:0', '-show_streams',
        '-of', 'json', path]))['streams'][0]
    if (info.get('pix_fmt'), info.get('color_range'), info.get('color_space')) != (
            'yuv422p10le', 'pc', 'bt709'):
        raise ValueError('Expected full-range 10-bit 422 BT.709 YCbCr packing')
    w, h = info['width'], info['height']
    for sec in (1, 3, 5):
        raw = subprocess.check_output([
            'ffmpeg', '-v', 'error', '-ss', str(sec), '-i', path, '-map', '0:v:0',
            '-frames:v', '1', '-pix_fmt', 'yuv422p10le', '-f', 'rawvideo', '-'])
        # Sample an adjacent luma pair sharing chroma every 16 pixels.
        a = np.frombuffer(raw, '<u2')
        y = a[:w*h].reshape(h, w//2, 2)[8::16, 4::8].mean(-1)
        cb, cr = a[w*h:].reshape(2, h, w//2)[:, 8::16, 4::8].astype(float) - 512
        r, b = y + 1.5748*cr, y + 1.8556*cb
        g = (y - .2126*r - .0722*b) / .7152
        yield np.stack([r,g,b], axis=-1).reshape(-1, 3) / 1024


def compare(path):
    v = np.concatenate(list(samples(path)))
    expected = convert(v)
    gamma_only = log3g10(decode_vlog(v))
    chroma = np.ptp(v, axis=1) * 1024
    print(path, 'pairs', len(v))
    for label, mask in [('neutral', chroma <= 4), ('colour', chroma >= 80)]:
        if not mask.any():
            continue
        for name, alternative in [('gamma_only', gamma_only), ('post_log', gamma_only @ T.T)]:
            err = np.abs(expected[mask] - alternative[mask]).max(axis=1) * 1023
            print(label, len(err), name, 'p50/p95', np.percentile(err, [50, 95]).round(2))


if __name__ == '__main__':
    check()
    for movie in sys.argv[1:]:
        compare(movie)
