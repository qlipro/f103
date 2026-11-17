"""Where does the RLE cost come from?  Compare resamplers and locate the
single-pixel runs that dominate the payload."""
import os
import subprocess
import sys

W, H = 128, 160
SRC = r'C:\Users\jt\Desktop\stm\f103\tools\C030598BC3A11143CC5D9AE7ACA25F9B.jpg'
FF = r'D:\FormatFactory\ffmpeg.exe'


def run_hist(px):
    runs = []
    i = 0
    n = len(px)
    while i < n:
        c = px[i]
        r = 1
        while i + r < n and px[i + r] == c and r < 255:
            r += 1
        runs.append((i, r, c))
        i += r
    return runs


def stats(name, px):
    runs = run_hist(px)
    size = 8 + 2 * len(runs)
    ones = sum(1 for _i, r, _c in runs if r == 1)
    print('  %-22s runs %5d  bytes %6d  singleton %5d (%.0f%% of runs, %.0f%% of bytes)'
          % (name, len(runs), size, ones, 100.0 * ones / len(runs), 100.0 * 2 * ones / size))
    return px, ones


def to332(rgb):
    out = bytearray(len(rgb) // 3)
    for i in range(len(out)):
        r, g, b = rgb[i * 3], rgb[i * 3 + 1], rgb[i * 3 + 2]
        out[i] = ((r >> 5) << 5) | ((g >> 5) << 2) | (b >> 6)
    return bytes(out)


def ffmpeg_frames(flags, tmpdir=None):
    if tmpdir is None:
        tmpdir = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'ffres')
    os.makedirs(tmpdir, exist_ok=True)
    out = os.path.join(tmpdir, 'all.raw')
    if os.path.exists(out):
        os.remove(out)
    vf = 'scale=128:128:flags=%s,pad=128:160:0:16:black' % flags
    cmd = [FF, '-hide_banner', '-loglevel', 'error', '-y', '-i', SRC,
           '-vf', vf, '-pix_fmt', 'rgb24', '-f', 'rawvideo', out]
    subprocess.run(cmd, check=True)
    blob = open(out, 'rb').read()
    fsz = W * H * 3
    return [blob[i:i + fsz] for i in range(0, len(blob) - fsz + 1, fsz)]


def main():
    print('== same RGB332 encoder, different 500x500 -> 128x128 downscale ==')
    for flags in ('bicubic', 'bilinear', 'neighbor', 'lanczos', 'area'):
        try:
            frames = ffmpeg_frames(flags)
        except subprocess.CalledProcessError as e:
            print('  %-22s FAILED %s' % (flags, e))
            continue
        tot = 0
        ones = 0
        for fr in frames:
            px = to332(fr)
            runs = run_hist(px)
            tot += 8 + 2 * len(runs)
            ones += sum(1 for _i, r, _c in runs if r == 1)
        n = len(frames)
        print('  %-22s avg %6.0f B/frame  %5.1f ms  %5.1f fps   singleton/row %.0f'
              % (flags, tot / n, tot / n * 10 / 921600 * 1000, 1 / (tot / n * 10 / 921600),
                 ones / n / H))

    # locate singletons of the GDI+ frame 8
    here = os.path.dirname(os.path.abspath(__file__))
    px = open(os.path.join(here, 'lcd', 'lcd_008.raw'), 'rb').read()
    runs = run_hist(px)
    grid = [['.' for _ in range(W)] for _ in range(H)]
    for (i, r, _c) in runs:
        if r == 1:
            grid[i // W][i % W] = '#'
    with open(os.path.join(here, 'singletons_08.txt'), 'w') as f:
        f.write('\n'.join(''.join(row) for row in grid))
    print()
    print('singleton map written to singletons_08.txt')


if __name__ == '__main__':
    main()
