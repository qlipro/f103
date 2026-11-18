using System;
using System.Collections.Generic;

public static class LcdAdaptiveEncoder
{
    public static bool Tile = false;       // v4 16x16 图块增量
    public static bool Auto = true;        // 按变化率自动选色深（带滞回）
    public static bool Force565 = false;   // Auto=false 时：true=RGB565
    public static bool Compress = true;    // 整帧模式是否 RLE
    public static bool Dither = false;     // 与主编码器保持一致

    public static double LastChanged = 0;
    public static int LastBytes = 0;
    public static int LastTiles = 0;

    private const int TW = 16, TH = 16;
    private static readonly int[] BAYER4 = new int[16]
    {
         0,  8,  2, 10,
        12,  4, 14,  6,
         3, 11,  1,  9,
        15,  7, 13,  5
    };

    private static byte[] _prev;
    private static int _pw, _ph;
    private static bool _auto565;
    private static bool _last565;   // 上一帧用的色深（增量模式下切色深要整屏重发）
    private static byte _seq;

    public static void Reset()
    {
        _prev = null; _pw = 0; _ph = 0; _auto565 = false; _last565 = false; _seq = 0;
    }

    public static byte[] Build(byte[] bgra, int w, int h, int stride,
                               double rGain, double bGain, int levels, double gamma, int bright)
    {
        byte[] lut = new byte[256];
        double g_ = (gamma > 0.05) ? gamma : 1.0;
        double inv = 1.0 / g_;
        for (int k = 0; k < 256; k++)
        {
            double v = (g_ == 1.0) ? k : 255.0 * Math.Pow(k / 255.0, inv);
            v += bright;
            if (v > 255.0) v = 255.0;
            if (v < 0.0) v = 0.0;
            lut[k] = (byte)(v + 0.5);
        }
        double step = levels > 1 ? 255.0 / (levels - 1) : 0.0;

        byte[] px = new byte[w * h];
        for (int y = 0; y < h; y++)
        {
            int bi = y * stride;
            for (int x = 0; x < w; x++)
            {
                int i = bi + x * 4;
                int b = bgra[i], g = bgra[i + 1], r = bgra[i + 2];
                int rr = (int)(r * rGain); if (rr > 255) rr = 255; else if (rr < 0) rr = 0;
                int bb = (int)(b * bGain); if (bb > 255) bb = 255; else if (bb < 0) bb = 0;
                rr = lut[rr]; bb = lut[bb]; int gg = lut[g];
                if (levels > 1)
                {
                    rr = (int)(Math.Round(rr / step) * step);
                    gg = (int)(Math.Round(gg / step) * step);
                    bb = (int)(Math.Round(bb / step) * step);
                    if (rr > 255) rr = 255;
                    if (gg > 255) gg = 255;
                    if (bb > 255) bb = 255;
                }
                if (Dither)
                {
                    int dv = BAYER4[((y & 3) << 2) | (x & 3)] - 8;
                    rr += dv; gg += dv; bb += (dv << 1);
                    if (rr < 0) rr = 0; else if (rr > 255) rr = 255;
                    if (gg < 0) gg = 0; else if (gg > 255) gg = 255;
                    if (bb < 0) bb = 0; else if (bb > 255) bb = 255;
                }
                px[y * w + x] = (byte)(((rr >> 5) << 5) | ((gg >> 5) << 2) | (bb >> 6));
            }
        }

        bool sizeChanged = (_prev == null || _pw != w || _ph != h);
        int total = w * h;
        int changed = total;
        if (!sizeChanged)
        {
            changed = 0;
            for (int i = 0; i < total; i++) if (px[i] != _prev[i]) changed++;
        }
        double ratio = sizeChanged ? 1.0 : (double)changed / (double)total;
        LastChanged = ratio;

        /* 整帧模式下画面完全没变就不发（GIF 常有连续重复帧，抓屏静止时也一样）。 */
        if (!Tile && !sizeChanged && changed == 0)
        {
            LastBytes = 0;
            return new byte[0];
        }

        bool use565;
        if (Auto)
        {
            if (_auto565) { if (ratio > 0.25) _auto565 = false; }
            else { if (ratio < 0.15) _auto565 = true; }
            use565 = _auto565;
        }
        else
        {
            use565 = Force565;
        }

        /* 色深一变，屏幕上已经画好的块就跟新块不是同一个色深了：增量模式只重发"变化"的块，
         * 没变的块会永远停在老色深（表现为一块块颜色跟周围对不上）。
         * 所以色深切换时强制整屏重发一次，代价是一帧全量（332->565 约 41KB）。 */
        bool depthChanged = (use565 != _last565);
        _last565 = use565;

        byte[] frame;
        if (Tile)
            frame = BuildTile(bgra, px, w, h, stride, rGain, bGain, lut, step, levels, use565, sizeChanged || depthChanged);
        else if (use565)
            frame = BuildFull565(bgra, w, h, stride, rGain, bGain, lut, step, levels);
        else
            frame = BuildFull332(px, w, h, Compress);

        _prev = px; _pw = w; _ph = h;
        LastBytes = frame.Length;
        return frame;
    }

    private static int Pix565(byte[] bgra, int i, double rGain, double bGain, byte[] lut, double step, int levels)
    {
        int b = bgra[i], g = bgra[i + 1], r = bgra[i + 2];
        int rr = (int)(r * rGain); if (rr > 255) rr = 255; else if (rr < 0) rr = 0;
        int bb = (int)(b * bGain); if (bb > 255) bb = 255; else if (bb < 0) bb = 0;
        rr = lut[rr]; bb = lut[bb]; int gg = lut[g];
        if (levels > 1)
        {
            rr = (int)(Math.Round(rr / step) * step);
            gg = (int)(Math.Round(gg / step) * step);
            bb = (int)(Math.Round(bb / step) * step);
            if (rr > 255) rr = 255;
            if (gg > 255) gg = 255;
            if (bb > 255) bb = 255;
        }
        return ((rr >> 3) << 11) | ((gg >> 2) << 5) | (bb >> 3);
    }

    private static byte[] BuildFull332(byte[] px, int w, int h, bool compress)
    {
        byte[] payload;
        int mode;
        if (compress)
        {
            List<byte> rle = new List<byte>(px.Length);
            int i = 0;
            while (i < px.Length)
            {
                byte c = px[i];
                int run = 1;
                while (i + run < px.Length && px[i + run] == c && run < 255) run++;
                rle.Add((byte)run);
                rle.Add(c);
                i += run;
            }
            if (rle.Count < px.Length) { payload = rle.ToArray(); mode = 1; }
            else { payload = px; mode = 0; }
        }
        else { payload = px; mode = 0; }

        byte[] f = new byte[8 + payload.Length];
        f[0] = (byte)'L'; f[1] = (byte)'F'; f[2] = (byte)'2'; f[3] = (byte)mode;
        f[4] = (byte)(w & 0xFF); f[5] = (byte)((w >> 8) & 0xFF);
        f[6] = (byte)(h & 0xFF); f[7] = (byte)((h >> 8) & 0xFF);
        Buffer.BlockCopy(payload, 0, f, 8, payload.Length);
        return f;
    }

    private static byte[] BuildFull565(byte[] bgra, int w, int h, int stride,
                                       double rGain, double bGain, byte[] lut, double step, int levels)
    {
        byte[] f = new byte[8 + w * h * 2];
        f[0] = (byte)'L'; f[1] = (byte)'F'; f[2] = (byte)'1'; f[3] = (byte)'M';
        f[4] = (byte)(w & 0xFF); f[5] = (byte)((w >> 8) & 0xFF);
        f[6] = (byte)(h & 0xFF); f[7] = (byte)((h >> 8) & 0xFF);
        int o = 8;
        for (int y = 0; y < h; y++)
        {
            int bi = y * stride;
            for (int x = 0; x < w; x++)
            {
                int v = Pix565(bgra, bi + x * 4, rGain, bGain, lut, step, levels);
                f[o++] = (byte)(v >> 8);
                f[o++] = (byte)v;
            }
        }
        return f;
    }

    private static byte[] BuildTile(byte[] bgra, byte[] px, int w, int h, int stride,
                                    double rGain, double bGain, byte[] lut, double step, int levels,
                                    bool use565, bool full)
    {
        int cols = (w + TW - 1) / TW;
        int rows = (h + TH - 1) / TH;
        bool[] ch = new bool[cols * rows];
        int n = 0;
        for (int ty = 0; ty < rows; ty++)
        {
            for (int tx = 0; tx < cols; tx++)
            {
                bool c = full;
                if (!c)
                {
                    int y1 = ty * TH + TH; if (y1 > h) y1 = h;
                    int x1 = tx * TW + TW; if (x1 > w) x1 = w;
                    for (int y = ty * TH; y < y1 && !c; y++)
                    {
                        int row = y * w + tx * TW;
                        for (int x = 0; x < x1 - tx * TW; x++)
                        {
                            if (px[row + x] != _prev[row + x]) { c = true; break; }
                        }
                    }
                }
                ch[ty * cols + tx] = c;
                if (c) n++;
            }
        }
        LastTiles = n;
        if (n == 0) return new byte[0];

        int tb = use565 ? TW * TH * 2 : TW * TH;
        byte[] f = new byte[8 + n * (5 + tb)];
        f[0] = (byte)'L'; f[1] = (byte)'F'; f[2] = (byte)'4';
        f[3] = (byte)(use565 ? 1 : 0);
        f[4] = (byte)n;
        f[5] = 0; f[6] = 0; f[7] = (byte)(_seq++ & 0xFF);
        int o = 8;
        for (int ty = 0; ty < rows; ty++)
        {
            for (int tx = 0; tx < cols; tx++)
            {
                if (!ch[ty * cols + tx]) continue;
                f[o++] = (byte)tx;
                f[o++] = (byte)ty;
                f[o++] = 0;
                f[o++] = (byte)(tb & 0xFF);
                f[o++] = (byte)((tb >> 8) & 0xFF);
                int y1 = ty * TH + TH; if (y1 > h) y1 = h;
                int x1 = tx * TW + TW; if (x1 > w) x1 = w;
                for (int y = ty * TH; y < y1; y++)
                {
                    for (int x = tx * TW; x < x1; x++)
                    {
                        if (use565)
                        {
                            int v = Pix565(bgra, y * stride + x * 4, rGain, bGain, lut, step, levels);
                            f[o++] = (byte)(v >> 8);
                            f[o++] = (byte)v;
                        }
                        else
                        {
                            f[o++] = px[y * w + x];
                        }
                    }
                }
            }
        }
        return f;
    }
}