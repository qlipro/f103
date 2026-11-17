"""What actually makes frames smaller on this content?

Baseline is today's v2 (RLE over RGB332).  Measured alternatives:
  * posterised colour (fewer bits per channel) + RLE
  * per-frame median-cut palette + RLE of indices
  * different resampling of the 500x500 source into 128x128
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


def rle(vals):
    out = bytearray()
    i, n = 0, len(vals)
    while i < n:
        c = vals[i]
        run = 1
        while i + run < n and vals[i + run] == c and run < 255:
            run += 1
        out.append(run)
        out.append(c)
        i += run
    return len(out)


def posterise(px, bits):
    """Reduce RGB332 to `bits` per channel and re-pack to 8 bits."""
    if bits == 3:
        return px
    shift = 3 - bits
    out = bytearray(len(px))
    for i, c in enumerate(px):
        r = (c >> 5) & 7
        g = (c >> 2) & 7
        b = c & 3
        if bits == 2:
            out[i] = ((r >> 1) << 4) | ((g >> 1) << 2) | (b >> 1)
        elif bits == 1:
            out[i] = ((r >> 2) << 2) | ((g >> 2) << 1) | (b >> 2)
        else:
            out[i] = c
    return bytes(out)


def median_cut(px, k):
    """Very small median-cut quantiser; returns (palette, index array)."""
    boxes = [[(px[i], i) for i in range(len(px))]]
    while len(boxes) < k:
        # split the box with the largest channel spread
        best, bestspread = None, 0
        for bi, box in enumerate(boxes):
            if len(box) < 2:
                continue
            for ch in (0, 1, 2):
                sh = ch * 3 if ch < 2 else 0
                vals = [((c >> (5 if ch == 0 else (2 if ch == 1 else 0))) & (7 if ch < 2 else 3)) for c, _ in box]
                sp = max(vals) - min(vals)
                if sp > bestspread:
                    bestspread, best = sp, (bi, ch)
        if best is None:
            break
        bi, ch = best
        box = boxes[bi]
        sh = 5 if ch == 0 else (2 if ch == 1 else 0)
        box.sort(key=lambda t: (t[0] >> sh) & 7)
        mid = len(box) // 2
        boxes[bi] = box[:mid]
        boxes.append(box[mid:])
    pal = []
    idx = [0] * len(px)
    for pi, box in enumerate(boxes):
        if not box:
            pal.append(0)
            continue
        r = sum((c >> 5) & 7 for c, _ in box) // len(box)
        g = sum((c >> 2) & 7 for c, _ in box) // len(box)
        b = sum(c & 3 for c, _ in box) // len(box)
        pal.append((r << 5) | (g << 2) | b)
        for _c, i in box:
            idx[i] = pi
    return pal, idx


def report(name, sizes):
    n = len(sizes)
    avg = sum(sizes) / n
    print('  %-26s %6.0f B/frame  %5.1f ms  %5.1f fps' %
          (name, avg, avg * 10 / BAUD * 1000, 1 / (avg * 10 / BAUD) if avg else 0))


def main(folder, label):
    frames = load(folder)
    n = len(frames)
    print('== %s (%d frames) ==' % (label, n))

    report('v2 RLE332 (today)', [HDR + rle(f) for f in frames])
    for bits in (2, 1):
        report('posterise RGB%d%d%d + RLE' % (bits, bits, bits), [HDR + rle(posterise(f, bits)) for f in frames])

    for k in (16, 32, 64, 128):
        sizes = []
        for f in frames:
            pal, idx = median_cut(f, k)
            plen = len(pal) * 2
            sizes.append(HDR + 2 + plen + rle(bytes(idx)))
        report('median-cut %d + RLE' % k, sizes)
    print()


if __name__ == '__main__':
    here = os.path.dirname(os.path.abspath(__file__))
    main(sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, 'lcd'),
         os.path.basename(sys.argv[1]) if len(sys.argv) > 1 else 'lcd')
