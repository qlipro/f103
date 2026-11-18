# USB CDC throughput bench for the v4 tile protocol (ASCII only on purpose).
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\usb_bench.ps1 -Port COM10 -Seconds 5
#
# Opens the board's native USB CDC port (baud is irrelevant there), streams valid
# v4 tile frames from a preallocated buffer as fast as the link accepts them and
# reports sustained KiB/s.  Telemetry (A5 05 ...) is read on a background thread
# so the RX pipe never fills up.

param(
    [string]$Port = 'COM10',
    [int]$Baud = 115200,
    [int]$Seconds = 5,
    [int]$TilesPerFrame = 64,
    [switch]$NoDraw
)

$ErrorActionPreference = 'Stop'

Add-Type -TypeDefinition @'
using System;
using System.Diagnostics;
using System.IO.Ports;
using System.Threading;

public static class UsbBench
{
    public static long Run(string port, int baud, int seconds, int tilesPerFrame, bool noDraw,
                           out long rxBytes, out long ovf, out int peakBacklog, out int flags)
    {
        rxBytes = 0; ovf = 0; peakBacklog = 0; flags = 0;

        // One v4 frame: 8-byte header + tilesPerFrame * (5-byte tile header + 512 payload)
        int frameLen = 8 + tilesPerFrame * (5 + 512);
        byte[] one = new byte[frameLen];
        one[0] = (byte)'L'; one[1] = (byte)'F'; one[2] = (byte)'4'; one[3] = 1; // rgb565
        one[4] = (byte)tilesPerFrame;
        int len = tilesPerFrame * (5 + 512);
        one[5] = (byte)(len & 0xFF); one[6] = (byte)((len >> 8) & 0xFF);
        int p = 8;
        for (int i = 0; i < tilesPerFrame; i++)
        {
            one[p++] = (byte)(i % 8);          // tx
            one[p++] = (byte)((i / 8) % 10);   // ty
            one[p++] = 0;                      // enc = raw
            one[p++] = 0x00; one[p++] = 0x02;  // 512 bytes
            for (int k = 0; k < 512; k += 2) { one[p++] = (byte)((i * 7) & 0xFF); one[p++] = (byte)(k & 0xFF); }
        }

        // 4 frames per write keeps syscall overhead low without huge buffers.
        byte[] chunk = new byte[frameLen * 4];
        for (int r = 0; r < 4; r++)
        {
            Array.Copy(one, 0, chunk, r * frameLen, frameLen);
            chunk[r * frameLen + 2] = (byte)'4';
            chunk[r * frameLen + 7] = (byte)r;   // seq
        }

        if (noDraw)
        {
            // Parse-only stream: a tile header with tx = 0xFF is rejected by the
            // board (tile_tx >= TILE_COLS) without touching the LCD, so this
            // measures USB + parser throughput instead of SPI pixel time.
            // Layout: 8-byte v4 header (tile_cnt = 255, so tile_active never
            // clears) followed by repeated 6-byte rejected-tile groups.
            const int groups = 8000;
            int glen = groups * 6;
            chunk = new byte[8 + glen];
            chunk[0] = (byte)'L'; chunk[1] = (byte)'F'; chunk[2] = (byte)'4';
            chunk[3] = 1; chunk[4] = 255;
            chunk[5] = (byte)(glen & 0xFF); chunk[6] = (byte)((glen >> 8) & 0xFF);
            int q = 8;
            for (int i = 0; i < groups; i++)
            {
                chunk[q++] = 0xFF;  // tx out of range -> reject
                chunk[q++] = 0x00;  // ty
                chunk[q++] = 0x00;  // enc
                chunk[q++] = 0x01;  // len = 1
                chunk[q++] = 0x00;
                chunk[q++] = 0x00;  // payload (discarded)
            }
        }

        var sp = new SerialPort(port, baud, Parity.None, 8, StopBits.One);
        sp.WriteTimeout = 5000;
        sp.ReadTimeout = 50;
        sp.Open();

        bool stop = false;
        long rx = 0, ovfLocal = 0;
        int peak = 0, flagLocal = 0;

        var reader = new Thread(delegate()
        {
            byte[] buf = new byte[512];
            byte[] w = new byte[7];   // last 7 bytes seen
            int wn = 0;
            while (!Volatile.Read(ref stop))
            {
                int n = 0;
                try { n = sp.Read(buf, 0, buf.Length); }
                catch (TimeoutException) { continue; }
                catch { break; }
                if (n <= 0) continue;
                rx += n;
                for (int i = 0; i < n; i++)
                {
                    // A5 05 flags backlog_lo backlog_hi ovf_lo ovf_hi
                    for (int k = 0; k < 6; k++) w[k] = w[k + 1];
                    w[6] = buf[i];
                    if (wn < 7) { wn++; continue; }
                    if (w[0] != 0xA5 || w[1] != 0x05) continue;
                    int backlog = w[3] | (w[4] << 8);
                    int o = w[5] | (w[6] << 8);
                    if (backlog > peak) peak = backlog;
                    if (o > 0) { ovfLocal += o; flagLocal |= w[2]; }
                }
            }
        });
        reader.IsBackground = true;
        reader.Start();

        var sw = Stopwatch.StartNew();
        long sent = 0;
        while (sw.Elapsed.TotalSeconds < seconds)
        {
            sp.Write(chunk, 0, chunk.Length);
            sent += chunk.Length;
        }
        sw.Stop();
        Volatile.Write(ref stop, true);
        Thread.Sleep(120);
        try { sp.Close(); } catch { }

        rxBytes = rx; ovf = ovfLocal; peakBacklog = peak; flags = flagLocal;
        return sent;
    }
}
'@

$rxBytes = 0L; $ovf = 0L; $peak = 0; $flags = 0
$sent = [UsbBench]::Run($Port, $Baud, $Seconds, $TilesPerFrame, [bool]$NoDraw, [ref]$rxBytes, [ref]$ovf, [ref]$peak, [ref]$flags)
$sec = [double]$Seconds
$kbs = ($sent / 1024.0) / $sec
$fps = ($sent / (8 + $TilesPerFrame * 517)) / $sec
if ($NoDraw) {
    Write-Host ("USB CDC {0}: parse-only {1:N0} B in {2} s = {3:N1} KiB/s (no LCD writes)" -f $Port, $sent, $sec, $kbs)
} else {
    Write-Host ("USB CDC {0}: sent {1:N0} B in {2} s = {3:N1} KiB/s, {4:N1} frames/s ({5} tiles/frame)" -f $Port, $sent, $sec, $kbs, $fps, $TilesPerFrame)
}
Write-Host ("telemetry: rx {0:N0} B, backlog peak {1}, overrun {2}, flags {3}" -f $rxBytes, $peak, $ovf, $flags)
