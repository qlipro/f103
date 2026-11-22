#!/usr/bin/env python
"""cam_analyze.py - offline analysis of a probe camera capture (cam_capture.ps1).

Splits the stream into "CAM ..." text reports and "CAM DUMP 38400" frames,
then prints byte-level statistics that separate the usual suspects:

  * the even/odd byte of every RGB565 pixel pair (a sensor in YUV mode, or a
    wrong sampling phase, shows up as one side being almost constant)
  * per-channel means, and the value histogram
  * a PNG of what the bytes actually look like as RGB565

Usage:
  py tools\\cam_analyze.py C:\\path\\cam_raw1.bin [--out frame.png]
"""
import argparse
import struct
import sys
import zlib

HDR = b"CAM DUMP 38400\r\n"
FRAME = 38400
W, H = 160, 120


def write_png(path, rows, w, h):
    raw = b"".join(b"\x00" + bytes(r) for r in rows)
    def chunk(tag, data):
        c = struct.pack(">I", len(data)) + tag + data
        return c + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
    png = (b"\x89PNG\r\n\x1a\n"
           + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
           + chunk(b"IDAT", zlib.compress(raw, 6))
           + chunk(b"IEND", b""))
    with open(path, "wb") as f:
        f.write(png)


def rgb565(hi, lo):
    r = (hi >> 3) & 0x1F
    g = ((hi & 0x07) << 3) | (lo >> 5)
    b = lo & 0x1F
    return (r * 255 // 31, g * 255 // 63, b * 255 // 31)


def hist(vals, top=8):
    c = {}
    for v in vals:
        c[v] = c.get(v, 0) + 1
    return sorted(c.items(), key=lambda kv: -kv[1])[:top]


def analyze(frame, tag, png_path):
    hi = frame[0::2]
    lo = frame[1::2]
    print(f"--- {tag}: {len(frame)} bytes, {len(hi)} pixels")
    print(f"    even(hi) byte: mean={sum(hi)/len(hi):6.1f} distinct={len(set(hi)):3d} "
          f"top={hist(hi, 4)}")
    print(f"    odd (lo) byte: mean={sum(lo)/len(lo):6.1f} distinct={len(set(lo)):3d} "
          f"top={hist(lo, 4)}")
    # how constant is the odd byte, line by line?
    print(f"    first 32 bytes: {' '.join('%02X' % b for b in frame[:32])}")
    print(f"    first 32 pairs (hi,lo): {' '.join('%02X%02X' % (frame[2*i], frame[2*i+1]) for i in range(16))}")

    # Per-row pair statistics: a "stuck" second byte is uniform over the row.
    rows = []
    for y in range(H):
        row = frame[y * W * 2:(y + 1) * W * 2]
        lo_row = row[1::2]
        hi_row = row[0::2]
        rows.append((len(set(lo_row)), sum(hi_row) / W, sum(lo_row) / W))
    stuck = [r for r in rows if r[0] <= 2]
    print(f"    rows whose odd byte has <=2 distinct values: {len(stuck)}/{H}")
    if stuck:
        print(f"      first such row: lo_mean={stuck[0][2]:.1f}")

    # Render as RGB565 and also as "swap the two bytes" for comparison.
    for name, swap in (("as-is", False), ("swapped", True)):
        out = []
        for y in range(H):
            line = []
            for x in range(W):
                a = frame[(y * W + x) * 2]
                b = frame[(y * W + x) * 2 + 1]
                r, g, bl = rgb565(b, a) if swap else rgb565(a, b)
                line += [r, g, bl]
            out.append(line)
        p = png_path.replace(".png", f"_{name}.png")
        write_png(p, out, W, H)
        print(f"    wrote {p}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("capture")
    ap.add_argument("--out", default="cam_frame.png")
    args = ap.parse_args()

    data = open(args.capture, "rb").read()
    print(f"{args.capture}: {len(data)} bytes")

    # Every dump header, in order.  A frame that runs past the end of the file
    # is dropped (the capture stopped mid-frame).
    frames, pos, texts = [], 0, []
    while True:
        i = data.find(HDR, pos)
        if i < 0:
            texts.append((pos, data[pos:]))
            break
        texts.append((pos, data[pos:i]))
        end = i + len(HDR) + FRAME
        if end > len(data):
            print(f"  header at {i}: frame truncated ({len(data) - i - len(HDR)} of {FRAME} B)")
            break
        frames.append(data[i + len(HDR):end])
        pos = end

    print(f"frames: {len(frames)}")
    for start, chunk in texts:
        txt = chunk.decode("ascii", "replace")
        lines = [ln for ln in txt.splitlines() if ln.startswith("CAM")]
        for ln in lines:
            print(f"  [{start:7d}] {ln}")

    for k, f in enumerate(frames[-2:], start=max(0, len(frames) - 2)):
        analyze(f, f"frame {k}", args.out)


if __name__ == "__main__":
    sys.exit(main())
