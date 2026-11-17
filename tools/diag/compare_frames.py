"""H4 test: compare the frames GDI+ hands to the PC tool against an
independent GIF decode (ffmpeg), pixel by pixel.

If GDI+ composition were wrong (ghosting / wrong disposal), the two
sequences would differ a lot.  Also reports how much of each frame
actually changes vs the previous one (the input number for v3).
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from bmp import Bmp

HERE = os.path.dirname(os.path.abspath(__file__))
GDI = os.path.join(HERE, 'gdi')
FF = os.path.join(HERE, 'ff')

gdi = sorted(f for f in os.listdir(GDI) if f.endswith('.bmp'))
ff = sorted(f for f in os.listdir(FF) if f.endswith('.bmp'))
n = min(len(gdi), len(ff))
print('frames: gdi=%d ffmpeg=%d comparing %d' % (len(gdi), len(ff), n))

worst = 0.0
for i in range(n):
    a = Bmp(os.path.join(GDI, gdi[i])).pixels()
    b = Bmp(os.path.join(FF, ff[i])).pixels()
    h = min(len(a), len(b))
    w = min(len(a[0]), len(b[0]))
    diff = 0
    maxd = 0
    sumd = 0
    x0, y0, x1, y1 = w, h, -1, -1
    for y in range(h):
        ra, rb = a[y], b[y]
        for x in range(w):
            pa, pb = ra[x], rb[x]
            d = abs(pa[0] - pb[0]) + abs(pa[1] - pb[1]) + abs(pa[2] - pb[2])
            if d > 12:
                diff += 1
                if x < x0: x0 = x
                if y < y0: y0 = y
                if x > x1: x1 = x
                if y > y1: y1 = y
            if d > maxd: maxd = d
            sumd += d
    pct = 100.0 * diff / (w * h)
    worst = max(worst, pct)
    bbox = '(none)' if x1 < 0 else '(%d,%d)-(%d,%d)' % (x0, y0, x1, y1)
    if pct > 0.5 or i < 3:
        print('  frame %2d: diff px %6d (%5.2f%%)  maxd %3d  meand %5.2f  bbox %s'
              % (i, diff, pct, maxd, sumd / (w * h), bbox))
print('worst differing-frame percentage: %.2f%%' % worst)
