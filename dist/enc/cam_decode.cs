// cam_decode.cs - helpers for the camera source in img2lcd_gui.ps1.
//
// The probe sends "CAM DUMP 38400\r\n" followed by 160x120 RGB565, high byte
// first.  Doing the 19,200-pixel conversion in PowerShell costs ~150 ms per
// frame, so it lives here and is loaded with Add-Type (the same pattern as
// enc\encoder.cs / enc\adaptive.cs).

using System;
using System.Threading;
using System.IO.Ports;

public static class LcdCamDecoder
{
    public const int Width = 160;
    public const int Height = 120;

    // RGB565 (big endian byte pairs) -> BGRA32, ready for a 32bppArgb bitmap.
    public static byte[] ToBgra(byte[] src)
    {
        if (src == null) throw new ArgumentNullException("src");
        int pixels = Width * Height;
        if (src.Length < pixels * 2)
            throw new ArgumentException("RGB565 buffer too short");

        byte[] dst = new byte[pixels * 4];
        for (int i = 0; i < pixels; i++)
        {
            int hi = src[i * 2];
            int lo = src[i * 2 + 1];

            int r5 = (hi >> 3) & 0x1F;
            int g6 = ((hi & 0x07) << 3) | (lo >> 5);
            int b5 = lo & 0x1F;

            // replicate the top bits into the low bits so white stays white
            byte r = (byte)((r5 << 3) | (r5 >> 2));
            byte g = (byte)((g6 << 2) | (g6 >> 4));
            byte b = (byte)((b5 << 3) | (b5 >> 2));

            int o = i * 4;
            dst[o] = b;
            dst[o + 1] = g;
            dst[o + 2] = r;
            dst[o + 3] = 255;
        }
        return dst;
    }

    // First index of hdr inside buf[0..len), or -1.
    public static int FindHeader(byte[] buf, int len, byte[] hdr)
    {
        if (buf == null || hdr == null || hdr.Length == 0) return -1;
        if (len > buf.Length) len = buf.Length;
        int last = len - hdr.Length;
        for (int i = 0; i <= last; i++)
        {
            if (buf[i] != hdr[0]) continue;
            int k = 1;
            while (k < hdr.Length && buf[i + k] == hdr[k]) k++;
            if (k == hdr.Length) return i;
        }
        return -1;
    }
}

// Receive buffer for the probe's frame stream.
//
// The probe streams ~400 KB/s (38,400 B per frame, ~10 fps).  Every hop that
// stops reading loses bytes: the driver's RX ring overflows and the frames come
// out short, which is seen as a horizontal seam in the preview.  So reading is
// NOT done by the GUI loop any more - a dedicated background thread drains the
// port continuously into this ring, and the GUI only calls TryTake().  A 10 ms
// UI hiccup (preview repaint, GIF decode, a serial write) can no longer drop
// camera bytes.
public sealed class LcdCamReceiver
{
    private static readonly byte[] Hdr = System.Text.Encoding.ASCII.GetBytes("CAM DUMP 38400\r\n");
    private readonly byte[] buf;
    private int len;
    private readonly object _lock = new object();

    private Thread _th;
    private volatile bool _run;
    private SerialPort _sp;
    private long _bytesIn;

    public LcdCamReceiver() : this(262144) { }

    public LcdCamReceiver(int capacity)
    {
        buf = new byte[capacity > Hdr.Length + 1 ? capacity : Hdr.Length + 1];
    }

    public int Buffered { get { lock (_lock) { return len; } } }

    // Total bytes pulled off the port since StartAutoRead(); the GUI shows this
    // to prove the reader is keeping up with the probe.
    public long BytesIn { get { return Interlocked.Read(ref _bytesIn); } }

    public void Clear() { lock (_lock) { len = 0; } }

    public void Push(byte[] src, int count, int offset = 0)
    {
        if (src == null || count <= 0) return;
        if (offset < 0) offset = 0;
        if (offset + count > src.Length) count = src.Length - offset;
        if (count <= 0) return;

        lock (_lock)
        {
            if (len + count > buf.Length)
            {
                // Keep the newest bytes: an old partial frame is useless anyway.
                int drop = len + count - buf.Length;
                if (drop >= len) { len = 0; }
                else { Buffer.BlockCopy(buf, drop, buf, 0, len - drop); len -= drop; }
            }
            Buffer.BlockCopy(src, offset, buf, len, count);
            len += count;
        }
    }

    // Start draining 'sp' on a background thread.  Safe to call once per open port.
    public void StartAutoRead(SerialPort sp)
    {
        StopAutoRead();
        _sp = sp;
        _run = true;
        _th = new Thread(AutoReadLoop);
        _th.IsBackground = true;
        _th.Name = "LcdCamReader";
        _th.Priority = ThreadPriority.AboveNormal;
        _th.Start();
    }

    public void StopAutoRead()
    {
        _run = false;
        Thread t = _th;
        _th = null;
        if (t != null)
        {
            try { t.Join(300); } catch { }
        }
        _sp = null;
    }

    private void AutoReadLoop()
    {
        byte[] tmp = new byte[65536];
        SerialPort sp = _sp;
        while (_run && sp != null)
        {
            try
            {
                int n = sp.BytesToRead;
                if (n > 0)
                {
                    if (n > tmp.Length) n = tmp.Length;
                    int got = sp.Read(tmp, 0, n);
                    if (got > 0)
                    {
                        Push(tmp, got);
                        Interlocked.Add(ref _bytesIn, got);
                        continue;               // drain again immediately
                    }
                }
                Thread.Sleep(1);
            }
            catch
            {
                // Port closed under us (user pressed stop): leave quietly.
                Thread.Sleep(10);
            }
        }
    }

    // Number of frames thrown away because a payload contained another header:
    // that means the dump was cut short and this "frame" is really two frames
    // glued together (a horizontal seam).
    public int Truncated { get; private set; }

    // Copies one complete frame into 'frame' (length = payload size).
    // Returns false when no full frame is buffered yet.
    public bool TryTake(byte[] frame)
    {
        if (frame == null || frame.Length == 0) return false;

        lock (_lock)
        {
            int pos = IndexOf(Hdr);
            if (pos < 0)
            {
                // No header yet: keep only a possible partial header at the tail.
                int keep = Hdr.Length - 1;
                if (len > keep)
                {
                    Buffer.BlockCopy(buf, len - keep, buf, 0, keep);
                    len = keep;
                }
                return false;
            }
            if (pos > 0)
            {
                Buffer.BlockCopy(buf, pos, buf, 0, len - pos);
                len -= pos;
            }
            if (len < Hdr.Length + frame.Length) return false;

            // The payload must not contain another header.  If it does, bytes
            // were lost part-way and this is the tail of one frame glued to the
            // head of the next: exactly the tear we see.
            int inner = IndexOfIn(Hdr, Hdr.Length, Hdr.Length + frame.Length - Hdr.Length);
            if (inner >= 0)
            {
                Truncated++;
                if (inner > 0) { Buffer.BlockCopy(buf, inner, buf, 0, len - inner); len -= inner; }
                return false;
            }

            Buffer.BlockCopy(buf, Hdr.Length, frame, 0, frame.Length);
            int used = Hdr.Length + frame.Length;
            Buffer.BlockCopy(buf, used, buf, 0, len - used);
            len -= used;
            return true;
        }
    }

    private int IndexOfIn(byte[] hdr, int from, int to)
    {
        if (from < 0) from = 0;
        if (to > len) to = len;
        int last = to - hdr.Length;
        for (int i = from; i <= last; i++)
        {
            if (buf[i] != hdr[0]) continue;
            int k = 1;
            while (k < hdr.Length && buf[i + k] == hdr[k]) k++;
            if (k == hdr.Length) return i;
        }
        return -1;
    }

    private int IndexOf(byte[] hdr)
    {
        int last = len - hdr.Length;
        for (int i = 0; i <= last; i++)
        {
            if (buf[i] != hdr[0]) continue;
            int k = 1;
            while (k < hdr.Length && buf[i + k] == hdr[k]) k++;
            if (k == hdr.Length) return i;
        }
        return -1;
    }
}
