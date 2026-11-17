"""Measure the update lag only where the picture actually changes a lot.

Low-change stretches make every cross-correlation peak at lag 0 (noise), so
this finds the biggest change events and measures the top->bottom lag inside
a short window around each of them.
"""
import os
import sys

W, H = 128, 160
FSZ = W * H * 3
BIN = 8
NB = H // BIN


def load(path):
    blob = open(path, 'rb').read()
    return [blob[i:i + FSZ] for i in range(0, len(blob) - FSZ + 1, FSZ)]


def signals(frames):
    sig = [[0.0] * len(frames) for _ in range(NB)]
    total = [0.0] * len(frames)
    for k in range(1, len(frames)):
        a, b = frames[k - 1], frames[k]
        for y in range(H):
            base = y * W * 3
            s = 0
            for i in range(base, base + W * 3, 3):
                s += abs(a[i] - b[i]) + abs(a[i + 1] - b[i + 1]) + abs(a[i + 2] - b[i + 2])
            v = s / (W * 3)
            sig[y // BIN][k] += v
            total[k] += v
    for bi in range(NB):
        sig[bi] = [v / BIN for v in sig[bi]]
    total = [v / H for v in total]
    return sig, total


def lag(x, y, k0, half=6, maxlag=6):
    """best lag L>=0 with y[t] ~ x[t-L], using window [k0-half, k0+half]."""
    lo, hi = max(1, k0 - half), min(len(x) - 1, k0 + half)
    xs = [x[t] for t in range(lo, hi + 1)]
    mx = sum(xs) / len(xs)
    best, bestv = 0, None
    for L in range(0, maxlag + 1):
        num = 0.0
        n = 0
        for t in range(lo, hi + 1):
            if t - L < 1:
                continue
            num += (x[t - L] - mx) * (y[t] - mx)
            n += 1
        if n and (bestv is None or num > bestv):
            bestv, best = num, L
    return best


def main(path, label):
    frames = load(path)
    sig, total = signals(frames)
    ref = 5
    # local maxima of the total change signal
    peaks = []
    for k in range(2, len(frames) - 1):
        if total[k] >= total[k - 1] and total[k] >= total[k + 1] and total[k] > 6.0:
            peaks.append((total[k], k))
    peaks.sort(reverse=True)
    print('=== %s: %d frames, %d change events ===' % (label, len(frames), len(peaks)))
    print('  event  frame  t(s)   total  top->bottom lag')
    shown = 0
    for (v, k) in peaks:
        if shown >= 8:
            break
        L = lag(sig[ref], sig[NB - 1], k)
        print('   %2d    %4d  %5.2f  %6.1f   %d frames = %3.0f ms'
              % (shown + 1, k, k / 30.0, v, L, L / 30.0 * 1000))
        shown += 1
    if len(peaks) > 1:
        ts = sorted(k for (_v, k) in peaks)
        gaps = [b - a for a, b in zip(ts, ts[1:]) if b - a > 1]
        if gaps:
            gaps.sort()
            med = gaps[len(gaps) // 2]
            print('  change events every ~%d frames = %.0f ms -> ~%.1f updates/s'
                  % (med, med / 30.0 * 1000, 30.0 / med))
    print()


if __name__ == '__main__':
    here = os.path.dirname(os.path.abspath(__file__))
    main(sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, 'lcd_raw.rgb'), 'old')
    main(sys.argv[2] if len(sys.argv) > 2 else os.path.join(here, 'lcd_v2.rgb'), 'new')
