"""Minimal BMP reader (24/32bpp, top-down or bottom-up) - stdlib only."""
import struct


class Bmp:
    def __init__(self, path):
        with open(path, 'rb') as f:
            self.data = f.read()
        d = self.data
        if d[0:2] != b'BM':
            raise ValueError('not a BMP: %s' % path)
        pix_off = struct.unpack_from('<I', d, 10)[0]
        hdr = struct.unpack_from('<I', d, 14)[0]
        if hdr < 40:
            raise ValueError('unsupported BMP header size %d' % hdr)
        self.w, self.h = struct.unpack_from('<ii', d, 18)
        self.bpp = struct.unpack_from('<H', d, 28)[0]
        self.compression = struct.unpack_from('<I', d, 30)[0]
        if self.compression not in (0, 3):
            raise ValueError('unsupported BMP compression %d' % self.compression)
        self.top_down = self.h < 0
        self.h = abs(self.h)
        if self.bpp not in (24, 32):
            raise ValueError('unsupported bpp %d' % self.bpp)
        self.stride = ((self.w * self.bpp + 31) // 32) * 4
        self.pix_off = pix_off

    def row(self, y):
        """Return list of (r, g, b) for display row y (0 = top)."""
        src_y = y if self.top_down else (self.h - 1 - y)
        off = self.pix_off + src_y * self.stride
        n = self.bpp // 8
        out = []
        for x in range(self.w):
            b, g, r = self.data[off + x * n], self.data[off + x * n + 1], self.data[off + x * n + 2]
            out.append((r, g, b))
        return out

    def pixels(self):
        return [self.row(y) for y in range(self.h)]
