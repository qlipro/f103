"""Where do the changed pixels actually live, frame to frame?

Prints per-row dirty geometry for a few frame pairs and writes a dirty-map
PPM so the shape of the motion can be eyeballed.
"""
import os
import sys

W, H = 128, 160


def load(folder):
    fs = sorted(f for f in os.listdir(folder) if f.endswith('.raw'))
    return [open(os.path.join(folder, f), 'rb').read() for f in fs]


def intervals(prev, cur, y):
    base = y * W
    out = []
    x = 0
    while x < W:
        if prev[base + x] == cur[base + x]:
            x += 1
            continue
        x0 = x
        while x < W and prev[base + x] != cur[base + x]:
            x += 1
        out.append((x0, x - 1))
    return out


def main(folder):
    frames = load(folder)
    n = len(frames)
    print('frames=%d' % n)

    tot_int = 0
    tot_dirty_px = 0
    span_sum = 0
    rows_sum = 0
    worst = None
    for i in range(1, n):
        prev, cur = frames[i - 1], frames[i]
        ints = 0
        dpx = 0
        rows = 0
        span = 0
        for y in range(H):
            iv = intervals(prev, cur, y)
            if iv:
                rows += 1
                ints += len(iv)
                dpx += sum(b - a + 1 for a, b in iv)
                span += iv[-1][1] - iv[0][0] + 1
        tot_int += ints
        tot_dirty_px += dpx
        span_sum += span
        rows_sum += rows
        if worst is None or dpx > worst[1]:
            worst = (i, dpx, ints, rows, span)
    m = n - 1
    print('avg dirty px/frame  : %.0f (%.1f%% of screen)' % (tot_dirty_px / m, 100.0 * tot_dirty_px / m / (W * H)))
    print('avg dirty rows/frame: %.1f / %d' % (rows_sum / m, H))
    print('avg intervals/frame : %.1f  (a row-run stream costs ~1B y + 1B n + 2B per run)'
          % (tot_int / m))
    print('avg sum of row spans: %.0f px  (= cost of a tight one-rect-per-band-union)'
          % (span_sum / m))
    print('worst frame: %d dirty=%d intervals=%d rows=%d spansum=%d' % worst)

    # row-run stream estimate: per dirty row: y(1) + nrun(1) + per run (x0(1)+count(1))
    est_runs = 8 + 1 + int(rows_sum + 2 * tot_int)
    print('row-run v3 estimate : %d B avg/frame -> %.0f ms, %.1f fps'
          % (est_runs / m, est_runs / m * 10 / 921600 * 1000, 1 / (est_runs / m * 10 / 921600)))

    # write dirty maps
    for idx in (1, 4, 8):
        prev, cur = frames[idx - 1], frames[idx]
        lines = []
        for y in range(H):
            row = ''.join('#' if prev[y * W + x] != cur[y * W + x] else '.' for x in range(W))
            lines.append(row)
        out = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'dirty_%02d.txt' % idx)
        with open(out, 'w') as f:
            f.write('\n'.join(lines))
        print('wrote %s' % out)


if __name__ == '__main__':
    main(sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), 'lcd'))
