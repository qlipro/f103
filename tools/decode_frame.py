# 按固件 display_mode.c 的解码逻辑解 frame_dump.bin，输出 PNG 用于对比
import struct
import sys
import zlib

BIN = r'C:\Users\jt\Desktop\stm\f103\tools\frame_dump.bin'
OUT = r'C:\Users\jt\Desktop\stm\f103\tools\frame_decoded.png'


def expand332(c):
    r3 = (c >> 5) & 0x07
    g3 = (c >> 2) & 0x07
    b2 = c & 0x03
    r5 = ((r3 << 2) | (r3 >> 1)) & 0x1F
    g6 = ((g3 << 3) | g3) & 0x3F
    b5 = ((b2 << 3) | (b2 << 1) | (b2 >> 1)) & 0x1F
    return (r5 << 11) | (g6 << 5) | b5


def write_png(path, w, h, rgb):
    raw = bytearray()
    for y in range(h):
        raw.append(0)
        raw += rgb[y * w * 3:(y + 1) * w * 3]

    def chunk(tag, data):
        return (struct.pack('>I', len(data)) + tag + data +
                struct.pack('>I', zlib.crc32(tag + data) & 0xFFFFFFFF))

    png = b'\x89PNG\r\n\x1a\n'
    png += chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
    png += chunk(b'IDAT', zlib.compress(bytes(raw), 9))
    png += chunk(b'IEND', b'')
    with open(path, 'wb') as f:
        f.write(png)


data = open(BIN, 'rb').read()
ver = chr(data[2])
mode = data[3]
w = data[4] | (data[5] << 8)
h = data[6] | (data[7] << 8)
payload = data[8:]
px = []

if ver == '1':
    for i in range(0, len(payload) - 1, 2):
        px.append((payload[i] << 8) | payload[i + 1])
    mode_txt = 'v1 RGB565'
elif mode == 0:
    for c in payload:
        px.append(expand332(c))
    mode_txt = 'v2 raw332'
else:
    i = 0
    while i + 1 < len(payload):
        cnt = payload[i]
        col = payload[i + 1]
        i += 2
        px.extend([expand332(col)] * cnt)
    mode_txt = 'v2 rle332'

print('header: ver=%s mode=%d %dx%d payload=%d' % (ver, mode, w, h, len(payload)))
print('decoded pixels: %d (expect %d)' % (len(px), w * h))

rgb = bytearray()
for v in px:
    r = (v >> 11) & 0x1F
    g = (v >> 5) & 0x3F
    b = v & 0x1F
    rgb.append((r << 3) | (r >> 2))
    rgb.append((g << 2) | (g >> 4))
    rgb.append((b << 3) | (b >> 2))

pad = w * h - len(px)
if pad > 0:
    rgb += bytes(pad * 3)

write_png(OUT, w, h, bytes(rgb[:w * h * 3]))
print('mode:', mode_txt, '->', OUT)
