# 生成一个最小的多帧 GIF 用于测试动图功能（不依赖任何第三方库）
import struct


def lzw_solid(n_pixels, color):
    codes = []
    for _ in range(n_pixels):
        codes.append(4)      # CLEAR
        codes.append(color)  # 字面量
    codes.append(5)          # END
    bits = 0
    nbits = 0
    out = bytearray()
    for c in codes:
        bits |= c << nbits
        nbits += 3
        while nbits >= 8:
            out.append(bits & 0xFF)
            bits >>= 8
            nbits -= 8
    if nbits:
        out.append(bits & 0xFF)
    return bytes(out)


W = H = 8
frames = [1, 2, 3, 0]                       # 红 绿 蓝 黑
gct = bytes([0, 0, 0, 255, 0, 0, 0, 255, 0, 0, 0, 255])

data = bytearray()
data += b'GIF89a'
data += struct.pack('<HHBBB', W, H, 0xF1, 0, 0)
data += gct
data += b'\x21\xFF\x0BNETSCAPE2.0\x03\x01\x00\x00\x00'

for c in frames:
    data += b'\x21\xF9\x04\x04' + struct.pack('<H', 15) + b'\x00\x00'
    data += b'\x2C' + struct.pack('<HHHHB', 0, 0, W, H, 0)
    data += b'\x02'
    lzw = lzw_solid(W * H, c)
    pos = 0
    while pos < len(lzw):
        chunk = lzw[pos:pos + 255]
        data += bytes([len(chunk)]) + chunk
        pos += 255
    data += b'\x00'

data += b'\x3B'

with open('tools/test_anim.gif', 'wb') as f:
    f.write(data)

print('wrote tools/test_anim.gif', len(data), 'bytes,', len(frames), 'frames')
