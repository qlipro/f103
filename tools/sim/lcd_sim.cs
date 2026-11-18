// ST7735S 屏幕模拟器 —— 按固件 display_mode.c 的显示协议解码，渲染到 128x160 帧缓冲。
//
// 支持：
//   'L' 'F' '1' 'M' + w,h            v1 真彩色 RGB565（大端），w*h*2 字节
//   'L' 'F' '2' mode + w,h           v2 RGB332；mode=0 原始 w*h 字节，mode=1 RLE (count,color)
//   'L' 'F' '3' mode + w,h           同 v2，但板子保持显示（模拟器上没区别）
//   'L' 'F' '4' color,cnt,len,seq    图块：每块 tx,ty,enc,len + payload（16x16）
//                                    color bit0: 0=RGB332 1=RGB565；bit7=静态标记
//
// 只做"显示结果"的模拟，不模拟 SPI 时序、不模拟背光/伽马。
using System;
using System.Collections.Generic;

public sealed class St7735Sim
{
    public const int W = 128;
    public const int H = 160;

    private readonly ushort[] fb = new ushort[W * H];   // RGB565
    private readonly List<byte> buf = new List<byte>();

    public long BytesIn = 0;
    public int Frames = 0;
    public int Resyncs = 0;
    public string LastError = "";

    private bool dirty = true;

    public bool Dirty { get { return dirty; } }
    public void ClearDirty() { dirty = false; }

    public void Reset()
    {
        for (int i = 0; i < fb.Length; i++) fb[i] = 0;
        buf.Clear();
        BytesIn = 0; Frames = 0; Resyncs = 0; LastError = "";
        dirty = true;
    }

    public void Feed(byte[] data, int len)
    {
        BytesIn += len;
        for (int i = 0; i < len; i++) buf.Add(data[i]);
        Parse();
    }

    // ---------------- 协议解析 ----------------

    private void Parse()
    {
        while (true)
        {
            int n = buf.Count;
            if (n < 4) return;

            int start = -1;
            for (int i = 0; i + 1 < n; i++)
            {
                if (buf[i] == (byte)'L' && buf[i + 1] == (byte)'F') { start = i; break; }
            }
            if (start < 0) { if (n > 1) { buf.RemoveRange(0, n - 1); Resyncs++; } return; }
            if (start > 0) { buf.RemoveRange(0, start); Resyncs++; n = buf.Count; }
            if (n < 4) return;

            char ver = (char)buf[2];
            bool ok;
            if (ver == '1') ok = ParseV1();
            else if (ver == '2' || ver == '3') ok = ParseV2();
            else if (ver == '4') ok = ParseTile();
            else { buf.RemoveAt(0); Resyncs++; continue; }

            if (!ok) return;
        }
    }

    private bool Need(int count) { return buf.Count >= count; }

    private bool ParseV1()
    {
        if (!Need(8)) return false;
        if (buf[3] != (byte)'M') { buf.RemoveAt(0); Resyncs++; return true; }
        int w = buf[4] | (buf[5] << 8);
        int h = buf[6] | (buf[7] << 8);
        if (w <= 0 || h <= 0 || w > W || h > H) { buf.RemoveRange(0, 4); Resyncs++; return true; }
        int need = 8 + w * h * 2;
        if (!Need(need)) return false;
        int p = 8;
        for (int y = 0; y < h; y++)
        {
            for (int x = 0; x < w; x++)
            {
                ushort c = (ushort)((buf[p] << 8) | buf[p + 1]);
                p += 2;
                fb[y * W + x] = c;
            }
        }
        buf.RemoveRange(0, need);
        Frames++; dirty = true;
        return true;
    }

    private bool ParseV2()
    {
        if (!Need(8)) return false;
        int mode = buf[3];
        int w = buf[4] | (buf[5] << 8);
        int h = buf[6] | (buf[7] << 8);
        if (w <= 0 || h <= 0 || w > W || h > H) { buf.RemoveRange(0, 4); Resyncs++; return true; }
        int total = w * h;

        if (mode == 0)
        {
            int need = 8 + total;
            if (!Need(need)) return false;
            int p = 8;
            for (int i = 0; i < total; i++) fb[(i / w) * W + (i % w)] = Rgb332To565(buf[p + i]);
            buf.RemoveRange(0, need);
            Frames++; dirty = true;
            return true;
        }

        // RLE：(count, color) 成对，count=0 视作 256
        int idx = 8, px = 0;
        while (px < total)
        {
            if (!Need(idx + 2)) return false;
            int run = buf[idx];
            if (run == 0) run = 256;
            ushort c = Rgb332To565(buf[idx + 1]);
            int take = Math.Min(run, total - px);
            for (int k = 0; k < take; k++)
            {
                fb[(px / w) * W + (px % w)] = c;
                px++;
            }
            idx += 2;
        }
        buf.RemoveRange(0, idx);
        Frames++; dirty = true;
        return true;
    }

    private bool ParseTile()
    {
        if (!Need(8)) return false;
        int color = buf[3];
        int cnt = buf[4];
        int seq = buf[7];
        bool c565 = (color & 0x01) != 0;
        bool hold = (color & 0x80) != 0;
        int idx = 8;

        for (int t = 0; t < cnt; t++)
        {
            if (!Need(idx + 5)) return false;
            int tx = buf[idx], ty = buf[idx + 1], enc = buf[idx + 2];
            int len = buf[idx + 3] | (buf[idx + 4] << 8);
            if (tx >= W / 16 || ty >= H / 16 || len <= 0 || len > 512)
            {
                buf.RemoveRange(0, idx);
                LastError = string.Format("bad tile hdr tx={0} ty={1} enc={2} len={3}", tx, ty, enc, len);
                Resyncs++;
                return true;
            }
            if (!Need(idx + 5 + len)) return false;

            int p = idx + 5;
            int px = 0;
            int baseX = tx * 16, baseY = ty * 16;

            if (enc == 0)
            {
                if (c565)
                {
                    for (int i = 0; i + 1 < len && px < 256; i += 2, px++)
                    {
                        ushort c = (ushort)((buf[p + i] << 8) | buf[p + i + 1]);
                        Put(baseX, baseY, px, c);
                    }
                }
                else
                {
                    for (int i = 0; i < len && px < 256; i++, px++)
                        Put(baseX, baseY, px, Rgb332To565(buf[p + i]));
                }
            }
            else
            {
                if (c565)
                {
                    for (int i = 0; i + 2 < len && px < 256; i += 3)
                    {
                        int run = buf[p + i];
                        if (run == 0) run = 256;
                        ushort c = (ushort)((buf[p + i + 1] << 8) | buf[p + i + 2]);
                        for (int k = 0; k < run && px < 256; k++) Put(baseX, baseY, px++, c);
                    }
                }
                else
                {
                    for (int i = 0; i + 1 < len && px < 256; i += 2)
                    {
                        int run = buf[p + i];
                        if (run == 0) run = 256;
                        ushort c = Rgb332To565(buf[p + i + 1]);
                        for (int k = 0; k < run && px < 256; k++) Put(baseX, baseY, px++, c);
                    }
                }
            }
            // 不完整的块补黑（和固件一致）
            while (px < 256) Put(baseX, baseY, px++, 0);

            idx += 5 + len;
        }
        buf.RemoveRange(0, idx);
        Frames++; dirty = true;
        return true;
    }

    private void Put(int baseX, int baseY, int px, ushort c)
    {
        int x = baseX + (px & 15);
        int y = baseY + (px >> 4);
        if (x < W && y < H) fb[y * W + x] = c;
    }

    private static ushort Rgb332To565(int v)
    {
        int r3 = (v >> 5) & 0x07, g3 = (v >> 2) & 0x07, b2 = v & 0x03;
        int r5 = (r3 << 2) | (r3 >> 1);
        int g6 = (g3 << 3) | g3;
        int b5 = (b2 << 3) | (b2 << 1) | (b2 >> 1);
        return (ushort)((r5 << 11) | (g6 << 5) | b5);
    }

    // ---------------- 输出 ----------------

    /// <summary>返回 128*160 的 BGRA 像素（给 Bitmap 用）。</summary>
    public byte[] SnapshotBgra()
    {
        byte[] outb = new byte[W * H * 4];
        int o = 0;
        for (int i = 0; i < fb.Length; i++)
        {
            ushort c = fb[i];
            int r = (c >> 11) & 0x1F, g = (c >> 5) & 0x3F, b = c & 0x1F;
            outb[o++] = (byte)((b << 3) | (b >> 2));
            outb[o++] = (byte)((g << 2) | (g >> 4));
            outb[o++] = (byte)((r << 3) | (r >> 2));
            outb[o++] = 255;
        }
        return outb;
    }

    public ushort GetPixel(int x, int y) { return fb[y * W + x]; }
}
