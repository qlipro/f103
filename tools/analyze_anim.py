import struct, sys

W, H = 128, 160
FRAME = W * H * 2
data = open(r'C:\Users\jt\Desktop\stm\f103\tools\frames565.raw', 'rb').read()
n = len(data) // FRAME

def rgb565_to_332(v):
    r = (v >> 11) & 0x1F
    g = (v >> 5) & 0x3F
    b = v & 0x1F
    return ((r >> 2) << 5) | ((g >> 3) << 2) | (b >> 3)

tot_raw = 0
tot_rle16 = 0
tot_rle8 = 0
tot_332 = 0
tot_rle332 = 0
runs_total = 0

for f in range(n):
    frame = data[f*FRAME:(f+1)*FRAME]
    px = list(struct.unpack('<%dH' % (W*H), frame))
    tot_raw += len(frame)
    # RGB332
    p332 = [rgb565_to_332(v) for v in px]
    tot_332 += len(p332)
    # RLE 565: (count16, color16)
    runs = []
    cur = px[0]; cnt = 1
    for v in px[1:]:
        if v == cur and cnt < 0xFFFF:
            cnt += 1
        else:
            runs.append((cnt, cur)); cur = v; cnt = 1
    runs.append((cnt, cur))
    runs_total += len(runs)
    tot_rle16 += len(runs) * 4
    # RLE 565: (count8, color16)
    size8 = 0
    for c, v in runs:
        while c > 0:
            k = min(c, 255)
            size8 += 1 + 2
            c -= k
    tot_rle8 += size8
    # RLE 332: (count8, color8)
    runs332 = []
    cur = p332[0]; cnt = 1
    for v in p332[1:]:
        if v == cur and cnt < 255:
            cnt += 1
        else:
            runs332.append((cnt, cur)); cur = v; cnt = 1
    runs332.append((cnt, cur))
    tot_rle332 += len(runs332) * 2

print('frames            :', n)
print('raw RGB565 total  :', tot_raw, 'B, avg/frame', tot_raw//n)
print('RGB332 total      :', tot_332, 'B, avg/frame', tot_332//n, ' ratio %.2fx' % (tot_raw/tot_332))
print('RLE565(16+16)     :', tot_rle16, 'B, avg/frame', tot_rle16//n, ' ratio %.2fx' % (tot_raw/max(1,tot_rle16)))
print('RLE565(8+16)      :', tot_rle8, 'B, avg/frame', tot_rle8//n, ' ratio %.2fx' % (tot_raw/max(1,tot_rle8)))
print('RLE332(8+8)       :', tot_rle332, 'B, avg/frame', tot_rle332//n, ' ratio %.2fx' % (tot_raw/max(1,tot_rle332)))
print('avg runs/frame    : %.1f' % (runs_total/n))
for baud in (921600, 1500000, 2000000):
    t_raw = 40960*10/baud
    t_332 = tot_332/n*10/baud
    t_rle16 = tot_rle16/n*10/baud
    t_rle332 = tot_rle332/n*10/baud
    print('baud %7d: raw %.0f ms (%.1f fps) | 332 %.0f ms (%.1f fps) | rle565 %.0f ms (%.1f fps) | rle332 %.0f ms (%.1f fps)' % (
        baud, t_raw*1000, 1/t_raw, t_332*1000, 1/t_332, t_rle16*1000, 1/t_rle16, t_rle332*1000, 1/t_rle332))
