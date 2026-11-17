"""Inspect where GDI+ and ffmpeg disagree on the GIF frames."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from bmp import Bmp

HERE = os.path.dirname(os.path.abspath(__file__))
GDI = os.path.join(HERE, 'gdi')
FF = os.path.join(HERE, 'ff')

ga = sorted(f for f in os.listdir(GDI) if f.endswith('.bmp'))
fa = sorted(f for f in os.listdir(FF) if f.endswith('.bmp'))

for idx in (0, 1, 5):
    A = Bmp(os.path.join(GDI, ga[idx]))
    B = Bmp(os.path.join(FF, fa[idx]))
    print('=== frame %d  gdi=%dbpp %dx%d  ff=%dbpp %dx%d' % (idx, A.bpp, A.w, A.h, B.bpp, B.w, B.h))
    a = A.pixels()
    b = B.pixels()
    h = min(len(a), len(b)); w = min(len(a[0]), len(b[0]))
    # row profile
    prof = []
    for y in range(h):
        c = 0
        for x in range(w):
            pa, pb = a[y][x], b[y][x]
            if abs(pa[0]-pb[0])+abs(pa[1]-pb[1])+abs(pa[2]-pb[2]) > 12:
                c += 1
        prof.append(c)
    nonzero = [y for y, c in enumerate(prof) if c]
    print('  rows with diffs: %d / %d   first=%s last=%s' % (len(nonzero), h, nonzero[:1], nonzero[-1:]))
    print('  row profile sample:', prof[::20])
    shown = 0
    for y in range(0, h, 7):
        for x in range(0, w, 11):
            pa, pb = a[y][x], b[y][x]
            if abs(pa[0]-pb[0])+abs(pa[1]-pb[1])+abs(pa[2]-pb[2]) > 12:
                print('   (%3d,%3d) gdi=%s ff=%s' % (x, y, pa, pb))
                shown += 1
                if shown >= 12:
                    break
        if shown >= 12:
            break
    # alpha check on the ffmpeg side
    print('  ff bpp=%d stride=%d comp=%d topdown=%s' % (B.bpp, B.stride, B.compression, B.top_down))
