"""Measure the LCD update timing from a screen recording.

For each consecutive pair of video frames we compute, per LCD row, how much
that row changed.  If the panel is painted progressively (the tearing
mechanism), the rows change in a rolling order and this matrix shows a
diagonal band.  If the whole picture flips at once, a whole column lights up.

Reads raw rgb24 frames produced by ffmpeg (128x160), so no image libraries
are needed.
"""
import os
import sys

W, H = 128, 160
FSZ = W * H * 3


def load(path):
    blob = open(path, 'rb').read()
    return [blob[i:i + FSZ] for i in range(0, len(blob) - FSZ + 1, FSZ)]


def rowdiff(a, b):
    """mean abs difference per row (0..255)."""
    out = []
    for y in range(H):
        base = y * W * 3
        s = 0
        for i in range(base, base + W * 3, 3):
            s += abs(a[i] - b[i]) + abs(a[i + 1] - b[i + 1]) + abs(a[i + 2] - b[i + 2])
        out.append(s / (W * 3))
    return out


def main(path, rows_per_bin=8, max_frames=150):
    frames = load(path)[:max_frames]
    n = len(frames)
    print('frames: %d (%.2f s at 30fps)' % (n, n / 30.0))
    nb = H // rows_per_bin
    print('rows binned by %d -> %d bins' % (rows_per_bin, nb))
    print()
    print('           LCD row bin (top .. bottom), 60 frames/sample')
    hdr = ''.join('%d' % (i % 10) for i in range(nb))
    print('  t(s)     ' + hdr)

    ramp = ' .:-=+*#%@'
    for k in range(1, n):
        d = rowdiff(frames[k - 1], frames[k])
        bins = [sum(d[i * rows_per_bin:(i + 1) * rows_per_bin]) / rows_per_bin for i in range(nb)]
        line = ''.join(ramp[min(9, int(v / 3.2))] for v in bins)
        mean = sum(d) / H
        print('  %5.2f    %s   mean %5.1f' % (k / 30.0, line, mean))


if __name__ == '__main__':
    here = os.path.dirname(os.path.abspath(__file__))
    main(sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, 'lcd_raw.rgb'))
