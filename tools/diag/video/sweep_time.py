"""How long does one screen update take? (the tearing window)

For each LCD row, find *when* (which video frame) that row changed most
within a chosen window.  A progressive paint makes those moments increase
linearly with the row; the slope gives rows/frame, i.e. the time to sweep
the whole panel.

Uses per-row change without the per-row noise: rows are averaged in small
bands to keep it readable.
"""
import os
import sys

W, H = 128, 160
FSZ = W * H * 3


def load(path):
    blob = open(path, 'rb').read()
    return [blob[i:i + FSZ] for i in range(0, len(blob) - FSZ + 1, FSZ)]


def rowdiff(a, b):
    out = []
    for y in range(H):
        base = y * W * 3
        s = 0
        for i in range(base, base + W * 3, 3):
            s += abs(a[i] - b[i]) + abs(a[i + 1] - b[i + 1]) + abs(a[i + 2] - b[i + 2])
        out.append(s / (W * 3))
    return out


def analyse(path, f0, f1, label):
    frames = load(path)
    # d[k][y] = change of row y between frame k-1 and k
    d = {}
    for k in range(max(1, f0), min(len(frames), f1 + 1)):
        d[k] = rowdiff(frames[k - 1], frames[k])

    print('=== window frames %d..%d (%.2f..%.2f s) ===' % (f0, f1, f0 / 30.0, f1 / 30.0))
    print(' row  peak frame  peak change')
    peaks = []
    for y in range(0, H, 8):
        band = [(k, sum(d[k][y:y + 8]) / 8) for k in d]
        kbest, vbest = max(band, key=lambda t: t[1])
        peaks.append((y, kbest, vbest))
        print(' %3d   %8d   %8.1f' % (y, kbest, vbest))

    # slope by least squares over rows with a real peak
    real = [(y, k) for (y, k, v) in peaks if v > 3.0]
    if len(real) >= 3:
        n = len(real)
        sy = sum(p[0] for p in real)
        sk = sum(p[1] for p in real)
        syy = sum(p[0] * p[0] for p in real)
        syk = sum(p[0] * p[1] for p in real)
        den = n * syy - sy * sy
        slope = (n * syk - sy * sk) / den if den else 0.0   # frames per row
        if slope > 1e-6:
            total = slope * H
            print(' -> sweep: %.3f frames per row, whole panel ~%.1f frames = %.0f ms'
                  % (slope, total, total / 30.0 * 1000))
        else:
            print(' -> no consistent top-to-bottom order (slope %.4f)' % slope)
    print()


if __name__ == '__main__':
    here = os.path.dirname(os.path.abspath(__file__))
    p = sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, 'lcd_raw.rgb')
    # two waves seen in the earlier dump
    analyse(p, 14, 21, 'wave A')
    analyse(p, 22, 29, 'wave B')
    analyse(p, 28, 35, 'wave C')
