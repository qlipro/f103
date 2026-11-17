"""Build a space-time image from the recording: one LCD column vs time.

Progressive painting shows up as diagonal stripes (each row gets its new
content at a different moment).  A whole-frame flip would show as vertical
stripes.
"""
import os
import sys

W, H = 128, 160
FSZ = W * H * 3
COLS = (32, 64, 96)


def load(path):
    blob = open(path, 'rb').read()
    return [blob[i:i + FSZ] for i in range(0, len(blob) - FSZ + 1, FSZ)]


def main(path, out_prefix):
    frames = load(path)
    n = len(frames)
    print('frames: %d' % n)
    # one PGM per column, laid out x=time y=row
    for cx in COLS:
        buf = bytearray()
        for y in range(H):
            for f in frames:
                buf.append(f[(y * W + cx) * 3 + 1])   # green channel
        p = '%s_col%d.pgm' % (out_prefix, cx)
        with open(p, 'wb') as fh:
            fh.write(b'P5\n%d %d\n255\n' % (n, H))
            fh.write(buf)
        print('wrote %s (%dx%d)' % (p, n, H))

    # per-frame total change, to find the update period
    print()
    print('frame  mean|d| from previous  (spikes = a new frame arriving)')
    for k in range(1, n):
        a, b = frames[k - 1], frames[k]
        s = 0
        for i in range(0, FSZ, 3):
            s += abs(a[i] - b[i]) + abs(a[i + 1] - b[i + 1]) + abs(a[i + 2] - b[i + 2])
        mean = s / (W * H * 3)
        bar = '#' * int(min(60, mean * 4))
        if k % 5 == 0 or mean > 6:
            print('  %3d  %6.2f  %s' % (k, mean, bar))


if __name__ == '__main__':
    here = os.path.dirname(os.path.abspath(__file__))
    main(sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, 'lcd_raw.rgb'),
         os.path.join(here, 'st'))
