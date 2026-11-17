"""Is the on-screen colour actually wrong, or is it the camera?

Compares a captured LCD frame (from a phone recording, already normalised to
128x160) against the frames the tool actually sent (RGB332 dumps), asking two
questions:

  1. are the *saturated* pixels still on the same side of the hue wheel?
     (a swapped R/B would move warm colours to cool)
  2. what does the white point look like in both?
"""
import os
import sys

W, H = 128, 160
FSZ = W * H * 3
EXPECTED_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'lcd')


def load_raw(path):
    blob = open(path, 'rb').read()
    return [blob[i:i + FSZ] for i in range(0, len(blob) - FSZ + 1, FSZ)]


def load_332(path):
    blob = open(path, 'rb').read()
    return [blob[i:i + W * H] for i in range(0, len(blob) - W * H + 1, W * H)]


def expand332(c):
    r = ((c >> 5) & 7) * 255 // 7
    g = ((c >> 2) & 7) * 255 // 7
    b = (c & 3) * 255 // 3
    return r, g, b


def stats(pixels, label):
    """ratio of warm vs cool saturated pixels, and the white point"""
    warm = cool = sat = 0
    rs = gs = bs = 0
    bright = []
    for i in range(0, len(pixels), 3):
        r, g, b = pixels[i], pixels[i + 1], pixels[i + 2]
        mx, mn = max(r, g, b), min(r, g, b)
        if mx > 40:
            bright.append((r + g + b, r, g, b))
        if mx > 60 and (mx - mn) > 40:          # 有彩度的像素
            sat += 1
            if r > b + 20:
                warm += 1
            elif b > r + 20:
                cool += 1
        rs += r; gs += g; bs += b
    n = W * H
    bright.sort(reverse=True)
    top = bright[:max(1, n // 20)]              # 最亮的 5% = 白点参考
    tr = sum(p[1] for p in top) / len(top)
    tg = sum(p[2] for p in top) / len(top)
    tb = sum(p[3] for p in top) / len(top)
    print('  %-10s 平均RGB=(%3.0f,%3.0f,%3.0f)  最亮5%%白点=(%3.0f,%3.0f,%3.0f)  '
          'R/B=%.2f  有彩度=%d  暖=%d 冷=%d'
          % (label, rs / n, gs / n, bs / n, tr, tg, tb, tr / max(1.0, tb), sat, warm, cool))
    return (tr, tg, tb), (warm, cool)


def main(cap_path, exp_index=0):
    caps = load_raw(cap_path)
    n_exp = 0
    exps = []
    for f in sorted(os.listdir(EXPECTED_DIR)):
        if f.endswith('.raw'):
            exps.extend(load_332(os.path.join(EXPECTED_DIR, f)))
            n_exp += 1
    print('captured frames: %d, expected files: %d -> %d frames'
          % (len(caps), n_exp, len(exps)))

    # 取一段中间的抓屏帧
    k = len(caps) // 2
    cap = caps[k]

    print('--- 期望（工具真正发出的帧）---')
    stats(b''.join(bytes(expand332(c)) for c in exps[exp_index]), 'frame %d' % exp_index)
    print('--- 实际（手机录屏里 LCD 区域）---')
    stats(cap, 'captured')
    print()
    print('说明: 如果"暖"像素在期望里明显多、在抓屏里几乎为 0，')
    print('      基本就是相机白平衡/背光光谱，而不是通道顺序错了。')
    print('      如果暖色在抓屏里变成冷色（色调翻转），才是 R/B 交换。')


if __name__ == '__main__':
    here = os.path.dirname(os.path.abspath(__file__))
    main(sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, 'lcd_30.rgb'))
