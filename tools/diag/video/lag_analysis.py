"""How much later does the bottom of the panel update than the top?

For every row bin we build the "amount changed per video frame" signal, then
cross-correlate it against the top bin.  A progressive paint makes the best
lag grow roughly linearly with the row index; the total lag from top to
bottom is the sweep time.

Also prints the best lag for the bottom bin against the top, which is the
number we actually care about.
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
    """sig[bin][k] = change of that bin between frame k-1 and k."""
    sig = [[0.0] * len(frames) for _ in range(NB)]
    for k in range(1, len(frames)):
        a, b = frames[k - 1], frames[k]
        for y in range(H):
            base = y * W * 3
            s = 0
            for i in range(base, base + W * 3, 3):
                s += abs(a[i] - b[i]) + abs(a[i + 1] - b[i + 1]) + abs(a[i + 2] - b[i + 2])
            sig[y // BIN][k] += s / (W * 3)
    for bi in range(NB):
        sig[bi] = [v / BIN for v in sig[bi]]
    return sig


def best_lag(x, y, maxlag=8):
    """lag L >= 0 such that y[t] best matches x[t-L] (y lags x)."""
    n = len(x)
    best, bestv = 0, None
    xs = x
    mx = sum(xs) / n
    my = sum(y) / n
    for L in range(0, maxlag + 1):
        num = 0.0
        for t in range(L, n):
            num += (xs[t - L] - mx) * (y[t] - my)
        if bestv is None or num > bestv:
            bestv, best = num, L
    return best


def main(path):
    frames = load(path)
    sig = signals(frames)
    # use a band that certainly contains picture content, not the black bezel
    ref = 5
    print('reference row bin %d (rows %d..%d)' % (ref, ref * BIN, (ref + 1) * BIN - 1))
    print(' bin    rows        best lag (frames)   ms')
    lags = []
    for bi in range(ref, NB):
        L = best_lag(sig[ref], sig[bi])
        lags.append((bi, L))
        print('  %2d   %3d..%3d      %2d              %5.0f'
              % (bi, bi * BIN, (bi + 1) * BIN - 1, L, L / 30.0 * 1000))
    top = lags[0][1]
    bot = lags[-1][1]
    print()
    print('top->bottom lag: %d frames = %.0f ms' % (bot - top, (bot - top) / 30.0 * 1000))
    print('(one frame of data over the wire at 921600 baud = 96 ms;')
    print(' a fully atomic update would show ~0 ms)')


if __name__ == '__main__':
    here = os.path.dirname(os.path.abspath(__file__))
    main(sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, 'lcd_raw.rgb'))
