"""Aligned warm/cool comparison: is R/B swapped, or is it the camera?

1. find which sent frame best matches a captured frame (grayscale MSE)
2. at the SAME pixel positions, look at pixels that are clearly warm
   (r > b + 40) in the sent frame and see what they became on screen.

correct colour      -> warm stays warm (a camera shifts the white point, it
                       does not flip the hue of individual pixels)
swapped R/B         -> warm becomes cool almost everywhere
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
    return ((((c >> 5) & 7) * 255 // 7), (((c >> 2) & 7) * 255 // 7), ((c & 3) * 255 // 3))


def gray_of_332(frame):
    return [sum(expand332(c)) / 3.0 for c in frame]


def gray_of_rgb(frame):
    return [(frame[i] + frame[i + 1] + frame[i + 2]) / 3.0 for i in range(0, len(frame), 3)]


def mse(a, b):
    return sum((x - y) * (x - y) for x, y in zip(a, b)) / len(a)


def main(cap_path):
    caps = load_raw(cap_path)
    exp_files = sorted(f for f in os.listdir(EXPECTED_DIR) if f.endswith('.raw'))
    exps = []
    for f in exp_files:
        exps.extend(load_332(os.path.join(EXPECTED_DIR, f)))
    print('captured %d frames, expected %d frames' % (len(caps), len(exps)))

    gexps = [gray_of_332(e) for e in exps]
    k = len(caps) // 2
    cap = caps[k]
    gcap = gray_of_rgb(cap)

    # 先粗对齐：允许整体平移几像素
    best = (None, None, 1e18, 0, 0)
    for ei, ge in enumerate(gexps):
        for dy in (-2, 0, 2):
            for dx in (-2, 0, 2):
                s = 0.0
                n = 0
                for y in range(4, H - 4):
                    ey = y + dy
                    if ey < 0 or ey >= H:
                        continue
                    for x in range(4, W - 4):
                        ex = x + dx
                        if ex < 0 or ex >= W:
                            continue
                        s += (ge[ey * W + ex] - gcap[y * W + x]) ** 2
                        n += 1
                v = s / n
                if v < best[2]:
                    best = (ei, (dx, dy), v, k, ei)
    ei, (dx, dy), err, ck, _ = best
    print('captured frame %d  <->  sent frame %d   (dx=%d dy=%d, mse=%.0f)'
          % (ck, ei, dx, dy, err))

    exp = exps[ei]
    warm_keep = warm_flip = cool_keep = cool_flip = 0
    for y in range(4, H - 4):
        for x in range(4, W - 4):
            ex, ey = x + dx, y + dy
            if ex < 0 or ex >= W or ey < 0 or ey >= H:
                continue
            er, eg, eb = expand332(exp[ey * W + ex])
            i = (y * W + x) * 3
            cr, cg, cb = cap[i], cap[i + 1], cap[i + 2]
            if er > eb + 40:                    # 期望里明显偏暖
                if cr > cb + 10: warm_keep += 1
                elif cb > cr + 10: warm_flip += 1
            elif eb > er + 40:                  # 期望里明显偏冷
                if cb > cr + 10: cool_keep += 1
                elif cr > cb + 10: cool_flip += 1

    print()
    print('expected WARM pixels (%d):  stayed warm %d,  flipped to cool %d  -> %.0f%% flipped'
          % (warm_keep + warm_flip, warm_keep, warm_flip,
             100.0 * warm_flip / max(1, warm_keep + warm_flip)))
    print('expected COOL pixels (%d):  stayed cool %d,  flipped to warm %d  -> %.0f%% flipped'
          % (cool_keep + cool_flip, cool_keep, cool_flip,
             100.0 * cool_flip / max(1, cool_keep + cool_flip)))
    print()
    print('判断: 暖->冷 翻转率接近 100% 且 冷->暖 也接近 100% = R/B 交换(真 bug);')
    print('      两边都远低于 50% = 颜色顺序正确, 偏蓝只是相机白平衡/背光光谱。')


if __name__ == '__main__':
    main(sys.argv[1] if len(sys.argv) > 1
         else os.path.join(os.path.dirname(os.path.abspath(__file__)), 'lcd_30.rgb'))
