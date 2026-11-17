"""Frame accounting for the display-mode link.

Reads the tool's exact LCD-domain frames (128x160 RGB332, see dump_lcd_frames.ps1) and reports:

  1. v2 payload size per frame (reproduces what the board receives today),
     and whether the RLE stream really decodes to exactly w*h pixels (H2 check);
  2. the v3 dirty-rectangle payload size for the same frames (what the
     proposal in the handover note would cost);
  3. resulting frame time / fps at 921600 baud.
"""
import os
import sys

W, H = 128, 160
NPIX = W * H
BAUD = 921600
HDR = 8


def rle332(px):
    """Same encoder as LcdFrameEncoder.Build: (count,color) pairs, count<=255."""
    out = bytearray()
    i = 0
    n = len(px)
    while i < n:
        c = px[i]
        run = 1
        while i + run < n and px[i + run] == c and run < 255:
            run += 1
        out.append(run)
        out.append(c)
        i += run
    return bytes(out)


def v2_payload(px):
    """Tool behaviour: RLE if it is smaller, else raw RGB332."""
    r = rle332(px)
    return ('rle', len(r)) if len(r) < len(px) else ('raw', len(px))


def rect_rle(px, x0, y0, x1, y1):
    """RLE a rectangle, scanning row by row."""
    out = bytearray()
    for y in range(y0, y1 + 1):
        base = y * W
        i = x0
        while i <= x1:
            c = px[base + i]
            run = 1
            while i + run <= x1 and px[base + i + run] == c and run < 255:
                run += 1
            out.append(run)
            out.append(c)
            i += run
    return bytes(out)


def dirty_rows(prev, cur):
    rows = []
    for y in range(H):
        base = y * W
        a, b = prev[base:base + W], cur[base:base + W]
        if a == b:
            continue
        xs = [x for x in range(W) if a[x] != b[x]]
        rows.append((y, xs[0], xs[-1], len(xs)))
    return rows


def rows_to_rects(rows, max_rects=16, slop=6):
    """Merge consecutive differing rows into rectangles.

    A row joins the running rect when its dirty span overlaps the rect's
    span (grown by `slop` columns); otherwise it starts a new rect.
    """
    rects = []
    for (y, xa, xb, _cnt) in rows:
        if rects:
            r = rects[-1]
            if xa <= r[2] + slop and xb >= r[0] - slop:
                r[0] = min(r[0], xa)
                r[2] = max(r[2], xb)
                r[3] = y
                continue
        rects.append([xa, y, xb, y])
    if len(rects) <= max_rects:
        return rects

    # too many: merge nearest neighbours until it fits, then re-tighten
    while len(rects) > max_rects:
        best, bestcost = None, None
        for i in range(len(rects) - 1):
            a, b = rects[i], rects[i + 1]
            nx0, nx1 = min(a[0], b[0]), max(a[2], b[2])
            extra = (nx1 - nx0 + 1) * (b[3] - a[1] + 1) - \
                    ((a[2] - a[0] + 1) * (a[3] - a[1] + 1) + (b[2] - b[0] + 1) * (b[3] - b[1] + 1))
            if bestcost is None or extra < bestcost:
                bestcost, best = extra, i
        a, b = rects[best], rects[best + 1]
        rects[best] = [min(a[0], b[0]), a[1], max(a[2], b[2]), b[3]]
        del rects[best + 1]
    return rects


def frame_time(nbytes):
    return nbytes * 10.0 / BAUD


def band_rects(rows):
    """Trivial alternative: one rect per contiguous band of dirty rows."""
    rects = []
    for (y, xa, xb, _c) in rows:
        if rects and rects[-1][3] == y - 1:
            r = rects[-1]
            r[0] = min(r[0], xa); r[2] = max(r[2], xb); r[3] = y
        else:
            rects.append([xa, y, xb, y])
    return rects


def main(folder):
    files = sorted(f for f in os.listdir(folder) if f.endswith('.raw'))
    frames = [open(os.path.join(folder, f), 'rb').read() for f in files]
    n = len(frames)
    print('folder %s: %d frames of %d bytes' % (folder, n, len(frames[0])))

    # --- H2: does the RLE stream describe exactly w*h pixels? ---
    bad = 0
    for f in frames:
        r = rle332(f)
        px = 0
        for i in range(0, len(r), 2):
            px += r[i]
        if px != NPIX:
            bad += 1
    print('H2 check: frames whose RLE decodes to != %d pixels: %d / %d' % (NPIX, bad, n))

    # --- v2 payloads ---
    v2 = [v2_payload(f) for f in frames]
    v2b = [HDR + s for _m, s in v2]
    print('v2 payload: min %d max %d avg %d  (frame bytes incl 8B hdr: min %d max %d)'
          % (min(s for _m, s in v2), max(s for _m, s in v2),
             sum(s for _m, s in v2) // n, min(v2b), max(v2b)))
    print('v2 frame time @%d: min %.0f ms max %.0f ms avg %.0f ms  -> %.1f..%.1f fps'
          % (BAUD, frame_time(min(v2b)) * 1000, frame_time(max(v2b)) * 1000,
             frame_time(sum(v2b) / n) * 1000, 1 / frame_time(max(v2b)), 1 / frame_time(min(v2b))))

    # --- v3 dirty rects ---
    tot3 = 0
    tot_band = 0
    fallbacks = 0
    rows_changed = 0
    changed_px = 0
    detail = []
    for i in range(1, n):
        prev, cur = frames[i - 1], frames[i]
        rows = dirty_rows(prev, cur)
        if not rows:
            detail.append((i, 0, 0, 0, 'static'))
            tot3 += HDR + 1  # nrect=0
            continue
        cpx = sum(r[3] for r in rows)
        changed_px += cpx
        rows_changed += len(rows)
        rects = rows_to_rects(rows)
        bands = band_rects(rows)
        size = HDR + 1
        for (x0, y0, x1, y1) in rects:
            size += 5 + len(rect_rle(cur, x0, y0, x1, y1))
        bsize = HDR + 1
        for (x0, y0, x1, y1) in bands:
            bsize += 5 + len(rect_rle(cur, x0, y0, x1, y1))
        fb = ''
        if size > HDR + v2_payload(cur)[1]:
            size = HDR + v2_payload(cur)[1]
            fallbacks += 1
            fb = 'FULL'
        tot3 += size
        tot_band += min(bsize, HDR + v2_payload(cur)[1])
        detail.append((i, size, cpx, len(rects), fb))

    print()
    print('v3 (<=16 rects): avg %d B/frame incl header, total %d B  -> %.0f ms/frame, %.1f fps'
          % (tot3 // (n - 1), tot3, frame_time(tot3 / (n - 1)) * 1000,
             1 / frame_time(tot3 / (n - 1))))
    print('v3 (1 rect per band): avg %d B/frame -> %.1f fps'
          % (tot_band // (n - 1), 1 / frame_time(tot_band / (n - 1))))
    print('full-frame fallbacks: %d / %d' % (fallbacks, n - 1))
    print('changed pixels: avg %.1f%% of screen   dirty rows avg %.1f / %d'
          % (100.0 * changed_px / ((n - 1) * NPIX), rows_changed / (n - 1), H))
    print('payload ratio v2->v3: %.2fx' % (sum(v2b[1:]) / max(1, tot3)))
    print()
    print(' frame  v3 bytes  changed px  rects  note')
    for (i, size, cpx, nrect, fb) in detail:
        print('  %3d   %7d   %8d   %5d  %s' % (i, size, cpx, nrect, fb))


if __name__ == '__main__':
    main(sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), 'lcd'))
