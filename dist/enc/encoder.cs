using System;
using System.Collections.Generic;

public static class LcdFrameEncoder
{
    // mode: 0=raw332, 1=rle332, 2=v1 RGB565
    // 抖动开关：量化前给每个通道加一点 4x4 Bayer 偏移，减轻 RGB332 的色阶断层。
    // 由界面上的"抖动(提画质)"勾选框设置；代价是相邻像素变化 -> 帧会略变大。
    public static bool Dither = false;
    // 真彩色开关：true 时输出 v1 协议（'L','F','1','M' + w,h + RGB565 大端，2 字节/像素）。
    // 帧大小约为 RGB332 的 2~3 倍，只适合单张图或很慢的连续画面。
    public static bool V1 = false;

    private static readonly int[] BAYER4 = new int[16] {
         0,  8,  2, 10,
        12,  4, 14,  6,
         3, 11,  1,  9,
        15,  7, 13,  5
    };

    public static byte[] Build(byte[] bgra, int w, int h, int stride, bool compress,
                               double rGain, double bGain)
    {
        return Build(bgra, w, h, stride, compress, rGain, bGain, 0);
    }

    // levels > 1 : 先把每个通道量化到 levels 级再打包 RGB332。
    // 屏幕截图这类内容色阶多、RLE 压不动，量化后相邻色被合并，run 变长、帧变小
    // （实测全屏 5194B -> 3278B，省 37%）。
    public static byte[] Build(byte[] bgra, int w, int h, int stride, bool compress,
                               double rGain, double bGain, int levels)
    {
        return Build(bgra, w, h, stride, compress, rGain, bGain, levels, 1.0, 0);
    }

    // gamma=1.0 且 bright=0 时与上面的 8 参数版本完全等价。
    // gamma>1 提亮中间调（补偿面板偏暗），bright 是线性偏移；用 256 项查表，避免逐像素 Math.Pow。
    public static byte[] Build(byte[] bgra, int w, int h, int stride, bool compress,
                               double rGain, double bGain, int levels, double gamma, int bright)
    {
        byte[] lut = new byte[256];
        {
            double g_ = (gamma > 0.05) ? gamma : 1.0;
            double inv = 1.0 / g_;
            for (int k = 0; k < 256; k++)
            {
                double v = (g_ == 1.0) ? k : 255.0 * System.Math.Pow(k / 255.0, inv);
                v += bright;
                if (v > 255.0) { v = 255.0; }
                if (v < 0.0) { v = 0.0; }
                lut[k] = (byte)(v + 0.5);
            }
        }
        if (V1)
        {
            // ---- v1 RGB565 输出 ----
            byte[] p2 = new byte[w * h * 2];
            int o = 0;
            for (int y2 = 0; y2 < h; y2++)
            {
                int bi = y2 * stride;
                for (int x2 = 0; x2 < w; x2++)
                {
                    int ii = bi + x2 * 4;
                    int bb2 = bgra[ii], gg2 = bgra[ii + 1], rr2 = bgra[ii + 2];
                    int r3 = (int)(rr2 * rGain); if (r3 > 255) r3 = 255; else if (r3 < 0) r3 = 0;
                    int b3 = (int)(bb2 * bGain); if (b3 > 255) b3 = 255; else if (b3 < 0) b3 = 0;
                    r3 = lut[r3]; gg2 = lut[gg2]; b3 = lut[b3];
                    int c5 = ((r3 >> 3) << 11) | ((gg2 >> 2) << 5) | (b3 >> 3);
                    p2[o] = (byte)(c5 >> 8);
                    p2[o + 1] = (byte)c5;
                    o += 2;
                }
            }
            byte[] f2 = new byte[8 + p2.Length];
            f2[0] = (byte)'L'; f2[1] = (byte)'F'; f2[2] = (byte)'1'; f2[3] = (byte)'M';
            f2[4] = (byte)(w & 0xFF); f2[5] = (byte)(w >> 8);
            f2[6] = (byte)(h & 0xFF); f2[7] = (byte)(h >> 8);
            System.Array.Copy(p2, 0, f2, 8, p2.Length);
            return f2;
        }

        double step = levels > 1 ? 255.0 / (levels - 1) : 0.0;
        byte[] px = new byte[w * h];
        for (int y = 0; y < h; y++)
        {
            int baseI = y * stride;
            for (int x = 0; x < w; x++)
            {
                int i = baseI + x * 4;
                byte b = bgra[i];
                byte g = bgra[i + 1];
                byte r = bgra[i + 2];
                // 色彩补偿：面板偏冷时把 R 拉高、B 压低（系数由界面给，1.0 = 不补偿）
                int rr = (int)(r * rGain); if (rr > 255) rr = 255; else if (rr < 0) rr = 0;
                int bb = (int)(b * bGain); if (bb > 255) bb = 255; else if (bb < 0) bb = 0;
                // gamma / 亮度校正（查表）
                rr = lut[rr];
                bb = lut[bb];
                int gg = lut[g];
                if (levels > 1)
                {
                    rr = (int)(System.Math.Round(rr / step) * step);
                    gg = (int)(System.Math.Round(gg / step) * step);
                    bb = (int)(System.Math.Round(bb / step) * step);
                    if (rr > 255) rr = 255; if (gg > 255) gg = 255; if (bb > 255) bb = 255;
                }
                if (Dither) {
                    int dv = BAYER4[((y & 3) << 2) | (x & 3)] - 8;   // -8..7
                    rr += dv; gg += dv; bb += (dv << 1);
                    if (rr < 0) rr = 0; else if (rr > 255) rr = 255;
                    if (gg < 0) gg = 0; else if (gg > 255) gg = 255;
                    if (bb < 0) bb = 0; else if (bb > 255) bb = 255;
                }
                px[y * w + x] = (byte)(((rr >> 5) << 5) | ((gg >> 5) << 2) | (bb >> 6));
            }
        }

        byte[] payload;
        int mode;

        if (compress)
        {
            List<byte> rle = new List<byte>(w * h);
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
        else
        {
            payload = new byte[w * h * 2];
            for (int i = 0; i < px.Length; i++)
            {
                byte c = px[i];
                int r3 = (c >> 5) & 7;
                int g3 = (c >> 2) & 7;
                int b2 = c & 3;
                int r5 = (r3 << 2) | (r3 >> 1);
                int g6 = (g3 << 3) | g3;
                int b5 = (b2 << 3) | (b2 << 1) | (b2 >> 1);
                int v = (r5 << 11) | (g6 << 5) | b5;
                payload[i * 2] = (byte)(v >> 8);
                payload[i * 2 + 1] = (byte)v;
            }
            mode = 2;
        }

        byte[] frame = new byte[8 + payload.Length];
        frame[0] = (byte)'L';
        frame[1] = (byte)'F';
        if (mode == 2)
        {
            frame[2] = (byte)'1';
            frame[3] = (byte)'M';
        }
        else
        {
            frame[2] = (byte)'2';
            frame[3] = (byte)mode;
        }
        frame[4] = (byte)(w & 0xFF);
        frame[5] = (byte)((w >> 8) & 0xFF);
        frame[6] = (byte)(h & 0xFF);
        frame[7] = (byte)((h >> 8) & 0xFF);
        Buffer.BlockCopy(payload, 0, frame, 8, payload.Length);
        return frame;
    }
}