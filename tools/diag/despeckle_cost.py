"""Targeted fix for the real cost driver: single-pixel runs on anti-aliased
edges.  Collapsing them removes whole RLE runs, which is what limits fps.

Measures payload AND how much the picture actually changes.
"""
import os
import sys

W, H = 128, 160
NPIX = W * H
BAUD = 921600
HDR = 8


def load(folder):
    fs = sorted(f for f in os.listdir(folder) if f.endswith('.raw'))
    return [open(os.path.join(folder, f), 'rb').read() for f in fs]


def rle_size(px):
    n = 0
    i = 0
    L = len(px)
    while i < L:
        c = px[i]
        r = 1
        while i + r < L and px[i + r] == c and r < 255:
            r += 1
        n += 2
        i += r
    return n


def despeckle(px, passes=1, max_run=1):
    """Absorb isolated runs (len<=max_run) whose two neighbours agree."""
    cur = bytearray(px)
    L = len(cur)
    for _ in range(passes):
        nxt = bytearray(cur)
        i = 0
        changed = 0
        while i < L:
            c = cur[i]
            r = 1
            while i + r < L and cur[i + r] == c and r < 255:
                r += 1
            if r <= max_run and i > 0 and i + r < L and cur[i - 1] == cur[i + r]:
                for k in range(i, i + r):
                    nxt[k] = cur[i - 1]
                changed += r
            i += r
        cur = nxt
        if not changed:
            break
    return bytes(cur)


def diffstats(a, b):
    """How different is the despeckled image from the original (RGB332 -> RGB)?"""
    def expand(c):
        r = ((c >> 5) & 7) * 255 // 7
        g = ((c >> 2) & 7) * 255 // 7
        bl = (c & 3) * 255 // 3
        return r, g, bl
    n = 0
    se = 0
    worst = 0
    for x, y in zip(a, b):
        if x == y:
            continue
        n += 1
        ra, ga, ba = expand(x)
        rb, gb, bb = expand(y)
        d = (abs(ra - rb) + abs(ga - gb) + abs(ba - bb)) / 3.0
        se += d * d
        worst = max(worst, d)
    rmse = (se / len(a)) ** 0.5
    return n, 100.0 * n / len(a), rmse, worst


def report(name, frames, ref):
    sizes = [HDR + rle_size(f) for f in frames]
    avg = sum(sizes) / len(sizes)
    npx, pct, rmse, worst = diffstats(ref, frames[0])
    tot_n = tot_se = 0
    worstall = 0
    for i, f in enumerate(frames):
        npx, _p, rmse, w = diffstats(ref, f)
        tot_n += npx
        tot_se += rmse * rmse * NPIX
        worstall = max(worstall, w)
    rmse_all = (tot_se / (len(frames) * NPIX)) ** 0.5
    print('  %-28s %6.0f B/frame  %5.1f ms  %5.1f fps  changed %4.1f%% px  rmse %5.1f  worst %3.0f'
          % (name, avg, avg * 10 / BAUD * 1000, 1 / (avg * 10 / BAUD),
             100.0 * tot_n / (len(frames) * NPIX), rmse_all, worstall))


def main(folder):
    frames = load(folder)
    ref = frames[0]
    print('== %s ==' % folder)
    report('v2 today', frames, ref)
    for max_run in (1, 2):
        for passes in (1, 2, 3):
            out = [despeckle(f, passes, max_run) for f in frames]
            report('despeckle run<=%d pass=%d' % (max_run, passes), out, ref)
    print()


if __name__ == '__main__':
    here = os.path.dirname(os.path.abspath(__file__))
    main(sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, 'lcd'))
