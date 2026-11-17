"""Compare candidate v3 differential containers on the real content.

Every variant is measured byte-for-byte on the tool's own LCD-domain frames.
Raw (uncompressed) RGB332 value streams are RLE'd the same way v2 does.
"""
import os
import sys

W, H = 128, 160
NPIX = W * H
BAUD = 921600


def load(folder):
    fs = sorted(f for f in os.listdir(folder) if f.endswith('.raw'))
    return [open(os.path.join(folder, f), 'rb').read() for f in fs]


def rle_bytes(vals):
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
    return out


def rect_rle(px, x0, y0, x1, y1):
    vals = bytearray()
    for y in range(y0, y1 + 1):
        base = y * W
        vals += px[base + x0:base + x1 + 1]
    return rle_bytes(vals)


# ---------- variant A: the rectangle design from the handover note ----------

def rows_to_rects(rows, max_rects=16, slop=6):
    rects = []
    for (y, xa, xb) in rows:
        if rects:
            r = rects[-1]
            if xa <= r[2] + slop and xb >= r[0] - slop and r[3] == y - 1:
                r[0] = min(r[0], xa); r[2] = max(r[2], xb); r[3] = y
                continue
        rects.append([xa, y, xb, y])
    if len(rects) <= max_rects:
        return rects
    while len(rects) > max_rects:
        best, bestcost = None, None
        for i in range(len(rects) - 1):
            a, b = rects[i], rects[i + 1]
            nx0, nx1 = min(a[0], b[0]), max(a[2], b[2])
            area_new = (nx1 - nx0 + 1) * (b[3] - a[1] + 1)
            area_old = (a[2] - a[0] + 1) * (a[3] - a[1] + 1) + (b[2] - b[0] + 1) * (b[3] - b[1] + 1)
            if bestcost is None or area_new - area_old < bestcost:
                bestcost, best = area_new - area_old, i
        a, b = rects[best], rects[best + 1]
        rects[best] = [min(a[0], b[0]), a[1], max(a[2], b[2]), b[3]]
        del rects[best + 1]
    return rects


def variant_rects(prev, cur):
    rows = []
    for y in range(H):
        base = y * W
        xs = [x for x in range(W) if prev[base + x] != cur[base + x]]
        if xs:
            rows.append((y, xs[0], xs[-1]))
    rects = rows_to_rects(rows)
    size = 8 + 1
    for (x0, y0, x1, y1) in rects:
        size += 5 + len(rect_rle(cur, x0, y0, x1, y1))
    return size, len(rects)


# ---------- variant B: one span per dirty row (union x-range) ----------

def variant_rowspan(prev, cur, rle=True):
    size = 8
    rows = 0
    for y in range(H):
        base = y * W
        xs = [x for x in range(W) if prev[base + x] != cur[base + x]]
        if not xs:
            continue
        rows += 1
        x0, x1 = xs[0], xs[-1]
        vals = cur[base + x0:base + x1 + 1]
        size += 3                      # y, x0, len
        size += len(rle_bytes(vals)) if rle else len(vals)
    return size, rows


# ---------- variant C: exact dirty runs (spans per contiguous change) ----------

def variant_runs(prev, cur, rle=True, min_gain=0):
    size = 8
    runs = 0
    for y in range(H):
        base = y * W
        x = 0
        while x < W:
            if prev[base + x] == cur[base + x]:
                x += 1
                continue
            x0 = x
            while x < W and prev[base + x] != cur[base + x]:
                x += 1
            vals = cur[base + x0:base + x]
            cost = 3 + (len(rle_bytes(vals)) if rle else len(vals))
            if cost > len(vals) + 0 and len(vals) <= 2:
                # not worth a header: cheaper to fall back handled by caller
                pass
            size += cost
            runs += 1
    return size, runs


def main(folder):
    frames = load(folder)
    n = len(frames)
    print('== %s: %d frames ==' % (folder, n))
    v2_sizes = []
    for f in frames:
        r = rle_bytes(f)
        v2_sizes.append(8 + (len(r) if len(r) < len(f) else len(f)))

    acc = {'A_rect': 0, 'B_span': 0, 'B_span_raw': 0, 'C_runs': 0, 'C_runs_raw': 0}
    cnt = n - 1
    for i in range(1, n):
        prev, cur = frames[i - 1], frames[i]
        a, nr = variant_rects(prev, cur)
        acc['A_rect'] += min(a, v2_sizes[i])
        b, _ = variant_rowspan(prev, cur, True)
        acc['B_span'] += min(b, v2_sizes[i])
        b2, _ = variant_rowspan(prev, cur, False)
        acc['B_span_raw'] += min(b2, v2_sizes[i])
        c, _ = variant_runs(prev, cur, True)
        acc['C_runs'] += min(c, v2_sizes[i])
        c2, _ = variant_runs(prev, cur, False)
        acc['C_runs_raw'] += min(c2, v2_sizes[i])

    base = sum(v2_sizes[1:]) / cnt
    print('v2 today          : %6.0f B/frame -> %5.1f ms, %4.1f fps' %
          (base, base * 10 / BAUD * 1000, 1 / (base * 10 / BAUD)))
    for k, v in acc.items():
        avg = v / cnt
        print('%-18s: %6.0f B/frame -> %5.1f ms, %4.1f fps   (%.2fx smaller)' %
              (k, avg, avg * 10 / BAUD * 1000, 1 / (avg * 10 / BAUD), base / avg))
    print()


if __name__ == '__main__':
    here = os.path.dirname(os.path.abspath(__file__))
    for d in (sys.argv[1:] or [os.path.join(here, 'lcd')]):
        main(d)
