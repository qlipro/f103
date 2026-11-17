// f103_tool.exe - small launcher that hosts img2lcd_gui.ps1 in-process.
//
// Why: running the tool as `powershell.exe -File ...` keeps it a console-hosted
// process, which behaves badly when the window is minimised or sent to the
// background (it cannot be woken up / closed). Hosting the script in a real
// .NET process with the PowerShell SDK gives the window a normal owner process.
//
// Behaviour:
//   f103_tool.exe              -> opens the GUI (console window hidden)
//   f103_tool.exe --selftest   -> runs the script with -Image color_bars.png -SelfTest
//                                 and prints the result to the console (for CI/smoke test)
//
// The PowerShell script must sit next to this exe. It stays a normal .ps1 so it
// can still be edited and run directly from the shell.
//
// ASCII only on purpose: keeps Add-Type compilation free of encoding surprises.

using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.IO.Ports;
using System.Management.Automation;
using System.Management.Automation.Runspaces;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Threading;

// ---------------------------------------------------------------------------
// F103Port - serial sender that owns its own thread.
//
// The PowerShell script is single threaded, so doing the UART writes there
// always costs UI responsiveness (or frame rate, if it yields). Here the whole
// send path lives on a background thread: the script only calls Play()/Stop()
// and polls FramesSent, so the UI thread never touches the serial port.
//
//   Start(port, baud, timeout)  open the port and start the worker
//   Play(frames, gapMs, loop)   worker sends the frames back to back
//   StopPlay()                  stop looping but keep the port open
//   Stop()                      stop the worker and close the port
//   FramesSent / Playing / LastError / IsOpen    status for the UI
// ---------------------------------------------------------------------------
public static class F103Port
{
    private static Thread _thread;
    private static SerialPort _sp;
    private static volatile bool _quit;
    private static volatile string _err = "";
    private static int _framesSent;
    private static volatile bool _playing;
    private static byte[][] _list;
    private static int _gapMs;
    private static volatile bool _loop;
    private static readonly object _lock = new object();

    public static int FramesSent
    {
        get { return Interlocked.CompareExchange(ref _framesSent, 0, 0); }
    }
    public static string LastError { get { return _err; } }
    public static bool Playing { get { return _playing; } }
    public static bool IsOpen { get { try { return _sp != null && _sp.IsOpen; } catch { return false; } } }

    public static bool Start(string portName, int baud, int timeoutMs)
    {
        Stop();
        _err = "";
        try
        {
            SerialPort sp = new SerialPort(portName, baud, Parity.None, 8, StopBits.One);
            sp.WriteTimeout = timeoutMs;
            sp.Open();
            _sp = sp;
        }
        catch (Exception ex)
        {
            _err = ex.Message;
            try { if (_sp != null) _sp.Dispose(); } catch { }
            _sp = null;
            return false;
        }
        Interlocked.Exchange(ref _framesSent, 0);
        lock (_lock) { _list = null; _loop = false; _gapMs = 0; _playing = false; }
        _quit = false;
        _thread = new Thread(Worker);
        _thread.IsBackground = true;
        _thread.Name = "f103-sender";
        _thread.Start();
        return true;
    }

    public static void Play(byte[][] frames, int gapMs, bool loop)
    {
        Play(frames, gapMs, loop, 0);
    }

    public static void Play(byte[][] frames, int gapMs, bool loop, int bytesPerSec)
    {
        if (frames == null || frames.Length == 0) { return; }
        lock (_lock)
        {
            _list = frames;
            _gapMs = gapMs < 0 ? 0 : gapMs;
            _loop = loop;
            _rate = bytesPerSec < 0 ? 0 : bytesPerSec;
            _playing = true;
        }
    }

    private static int _rate;

    public static void StopPlay()
    {
        lock (_lock) { _playing = false; _list = null; }
    }

    public static void Stop()
    {
        _quit = true;
        _playing = false;
        Thread t = _thread;
        _thread = null;
        if (t != null)
        {
            try { t.Join(2000); } catch { }
        }
        try
        {
            if (_sp != null)
            {
                if (_sp.IsOpen)
                {
                    // ???????????????????????????????????????????????????????????????????????????
                    // ???????????????????????????????????????????????????/????????????
                    try { _sp.BaseStream.Flush(); } catch { }
                    _sp.Close();
                }
                _sp.Dispose();
            }
        }
        catch { }
        _sp = null;
        lock (_lock) { _list = null; }
    }

    // Write one frame in 4 KB chunks with a scheduler yield between chunks.
    //
    // A single big Write() lets the USB-serial driver push a long uninterrupted
    // burst at the line rate; the board's 1 KB RX ring then overruns and the
    // picture tears. Chunking + Yield gives the same pacing the old
    // PowerShell sender had (it called DoEvents between chunks), which is what
    // the board was tuned against.
    private static void WriteFrame(byte[] frame, int rate)
    {
        int len = frame.Length;
        if (rate <= 0)
        {
            // ?????????
            _sp.Write(frame, 0, len);
            return;
        }

        // ???????????"? rate ????????"???????
        // ??????????????? 1KB ? RX ????????
        // ?????????????????????????????
        const int chunk = 512;
        Stopwatch sw = Stopwatch.StartNew();
        int sent = 0;
        for (int off = 0; off < len; off += chunk)
        {
            if (_quit) { return; }
            int n = len - off;
            if (n > chunk) { n = chunk; }
            _sp.Write(frame, off, n);
            sent += n;
            double dueMs = sent * 1000.0 / rate;
            while (sw.Elapsed.TotalMilliseconds < dueMs)
            {
                Thread.Yield();
            }
        }
    }

    private static void Worker()
    {
        try
        {
            while (!_quit)
            {
                byte[][] list;
                int gap;
                bool loop;
                bool playing;
                int rate;
                lock (_lock) { list = _list; gap = _gapMs; loop = _loop; playing = _playing; rate = _rate; }

                if (!playing || list == null)
                {
                    Thread.Sleep(10);
                    continue;
                }

                foreach (byte[] frame in list)
                {
                    if (_quit) { return; }
                    lock (_lock) { if (!_playing) { return; } }
                    WriteFrame(frame, rate);
                    Interlocked.Increment(ref _framesSent);
                    if (gap > 0)
                    {
                        int left = gap;
                        while (left > 0 && !_quit)
                        {
                            int slice = left > 10 ? 10 : left;
                            Thread.Sleep(slice);
                            left -= slice;
                        }
                    }
                }

                if (!loop) { lock (_lock) { _playing = false; } }
            }
        }
        catch (Exception ex)
        {
            _err = ex.Message;
            _playing = false;
        }
    }
}

public static class F103ToolLauncher
{
    [DllImport("kernel32.dll")]
    private static extern IntPtr GetConsoleWindow();

    [DllImport("user32.dll")]
    private static extern bool ShowWindow(IntPtr hWnd, int nCmdShow);

    private const int SW_HIDE = 0;

    // WinForms ????????? STA ????????????????????? Control.AllowDrop ??????
    // "DragDrop registration failed"?????????????????????"?????????"???
    // powershell.exe -File ???????????? STA??????????????????PowerShell.Create???????????? MTA???
    [STAThread]
    public static int Main(string[] args)
    {
        // ?? DPI ????? 125% ????????? 1536x864???????
        // CopyFromScreen ????????????????"?????????"?
        // ??????????????
        // ????? DPI ????? UI ?? 100% ??????????????
        // ?????????????? DPI ???? F103Dpi.PushAware??

        bool selftest = args.Length > 0 &&
                        string.Equals(args[0], "--selftest", StringComparison.OrdinalIgnoreCase);

        // hide the console for normal GUI use; keep it for --selftest so we can read output
        if (!selftest)
        {
            try
            {
                IntPtr h = GetConsoleWindow();
                if (h != IntPtr.Zero) { ShowWindow(h, SW_HIDE); }
            }
            catch { }
        }

        string dir;
        try { dir = Path.GetDirectoryName(Assembly.GetExecutingAssembly().Location); }
        catch { dir = Environment.CurrentDirectory; }
        if (string.IsNullOrEmpty(dir)) { dir = Environment.CurrentDirectory; }

        string script = Path.Combine(dir, "img2lcd_gui.ps1");
        if (!File.Exists(script))
        {
            string msg = "Cannot find img2lcd_gui.ps1\r\n\r\nExpected next to:\r\n" +
                         Path.Combine(dir, "f103_tool.exe");
            Console.Error.WriteLine(msg);
            try { System.Windows.Forms.MessageBox.Show(msg, "f103 tool"); } catch { }
            return 2;
        }

        // the script stores its log / board-baud file next to itself
        Environment.CurrentDirectory = dir;

        try
        {
            // A hosted runspace defaults to the machine execution policy (often
            // Restricted), which refuses to load the .ps1. Bypass for this runspace.
            // It also defaults to MTA, which breaks WinForms drag&drop -> must be STA.
            InitialSessionState iss = InitialSessionState.CreateDefault();
            iss.ExecutionPolicy = Microsoft.PowerShell.ExecutionPolicy.Bypass;
            iss.ApartmentState = System.Threading.ApartmentState.STA;

            using (Runspace rs = RunspaceFactory.CreateRunspace(iss))
            {
                rs.Open();
                using (PowerShell ps = PowerShell.Create())
                {
                    ps.Runspace = rs;
                    ps.AddCommand(script);
                    if (selftest)
                    {
                        string img = Path.Combine(dir, "color_bars.png");
                        if (File.Exists(img)) { ps.AddParameter("Image", img); }
                        ps.AddParameter("SelfTest");
                    }

                    var results = ps.Invoke();

                    if (selftest)
                    {
                        foreach (var r in results) { Console.WriteLine(r == null ? "" : r.ToString()); }
                    }
                    foreach (var e in ps.Streams.Error)
                    {
                        Console.Error.WriteLine("[ps error] " + e);
                    }
                }
            }
            return 0;
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine(ex.ToString());
            if (!selftest)
            {
                try { System.Windows.Forms.MessageBox.Show(ex.ToString(), "f103 tool error"); } catch { }
            }
            return 1;
        }
    }
}

// ---------------------------------------------------------------------------
// Helpers for the PowerShell UI.
// ---------------------------------------------------------------------------

// DPI unaware processes see a virtualised screen (1536x864 for a 1920x1080
// panel at 125%), so CopyFromScreen only grabs a crop of the real screen -
// which looks like "the picker zoomed into a corner".
public static class F103Dpi
{
    [DllImport("user32.dll")] private static extern bool SetProcessDPIAware();
    [DllImport("user32.dll")] private static extern int GetSystemMetrics(int i);
    private static bool _done;

    public static void MakeAware()
    {
        if (_done) { return; }
        _done = true;
        try { SetProcessDPIAware(); } catch { }
    }

    [DllImport("user32.dll")] private static extern IntPtr SetThreadDpiAwarenessContext(IntPtr ctx);
    private static readonly IntPtr PER_MONITOR_AWARE_V2 = new IntPtr(-4);

    // ??"????"???? DPI ???????????????1920x1080??
    // ? UI ???????????????
    public static IntPtr PushAware()
    {
        try { return SetThreadDpiAwarenessContext(PER_MONITOR_AWARE_V2); }
        catch { return IntPtr.Zero; }
    }

    public static void PopAware(IntPtr old)
    {
        try { if (old != IntPtr.Zero) { SetThreadDpiAwarenessContext(old); } } catch { }
    }

    public static int ScreenW { get { return GetSystemMetrics(0); } }
    public static int ScreenH { get { return GetSystemMetrics(1); } }
}

// The screen picker repaints on every mouse move and flickers badly with a
// plain Form; this one is double buffered.
public class F103BufferedForm : System.Windows.Forms.Form
{
    public F103BufferedForm()
    {
        this.DoubleBuffered = true;
        this.SetStyle(System.Windows.Forms.ControlStyles.OptimizedDoubleBuffer |
                      System.Windows.Forms.ControlStyles.AllPaintingInWmPaint |
                      System.Windows.Forms.ControlStyles.UserPaint, true);
        this.UpdateStyles();
    }
}

// ---------------------------------------------------------------------------
// WinCap - capture a specific window by handle, even when it is occluded.
// PrintWindow(PW_RENDERFULLCONTENT) asks the target window to render itself
// into a bitmap, so z-order / minimised state does not matter (Win8.1+).
// Some DirectX / hardware accelerated windows may still render black.
// ---------------------------------------------------------------------------
public static class WinCap
{
    private delegate bool EnumProc(IntPtr hwnd, IntPtr lParam);

    [DllImport("user32.dll")] private static extern bool EnumWindows(EnumProc cb, IntPtr lParam);
    [DllImport("user32.dll")] private static extern bool IsWindowVisible(IntPtr hwnd);
    [DllImport("user32.dll")] private static extern bool IsIconic(IntPtr hwnd);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern int GetWindowTextW(IntPtr hwnd, System.Text.StringBuilder s, int n);
    [DllImport("user32.dll")] private static extern bool GetWindowRect(IntPtr hwnd, out RECT r);
    [DllImport("user32.dll")] private static extern bool PrintWindow(IntPtr hwnd, IntPtr hdc, uint flags);

    [StructLayout(LayoutKind.Sequential)]
    public struct RECT { public int Left; public int Top; public int Right; public int Bottom; }

    // Returns lines of: hwnd \t WxH \t title
    public static string ListWindows()
    {
        System.Text.StringBuilder sb = new System.Text.StringBuilder();
        EnumProc cb = delegate(IntPtr h, IntPtr l)
        {
            if (!IsWindowVisible(h)) { return true; }
            System.Text.StringBuilder t = new System.Text.StringBuilder(300);
            GetWindowTextW(h, t, 300);
            string title = t.ToString();
            if (title.Length == 0) { return true; }
            RECT r;
            if (!GetWindowRect(h, out r)) { return true; }
            int w = r.Right - r.Left, hh = r.Bottom - r.Top;
            if (w < 60 || hh < 60) { return true; }
            sb.Append(h.ToInt64()).Append('\t').Append(w).Append('x').Append(hh)
              .Append('\t').Append(title).Append('\n');
            return true;
        };
        EnumWindows(cb, IntPtr.Zero);
        return sb.ToString();
    }


    // ---- ??2????????PrintWindow ??????????? ----
    [DllImport("user32.dll")] private static extern bool SetWindowPos(IntPtr h, IntPtr after,
        int x, int y, int cx, int cy, uint flags);
    [DllImport("user32.dll")] private static extern int GetWindowLong(IntPtr h, int index);
    [DllImport("user32.dll")] private static extern IntPtr GetForegroundWindow();
    public static long ForegroundHandle() { return GetForegroundWindow().ToInt64(); }

    private const int GWL_EXSTYLE = -20;
    private const int WS_EX_TOPMOST = 0x00000008;
    private const uint SWP_NOSIZE = 0x0001;
    private const uint SWP_NOMOVE = 0x0002;
    private const uint SWP_NOACTIVATE = 0x0010;
    private static readonly IntPtr HWND_TOPMOST = new IntPtr(-1);
    private static readonly IntPtr HWND_NOTOPMOST = new IntPtr(-2);

    public static bool IsTopMost(long hwndVal)
    {
        return (GetWindowLong(new IntPtr(hwndVal), GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
    }

    public static bool BringToFront(long hwndVal)
    {
        // HWND_TOP??????? z ?????? topmost ????
        return SetWindowPos(new IntPtr(hwndVal), IntPtr.Zero, 0, 0, 0, 0,
                            SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
    }

    public static void RestoreZOrder(long hwndVal, bool wasTopMost)
    {
        if (wasTopMost) { return; }
        SetWindowPos(new IntPtr(hwndVal), HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
    }

    // ?? [x, y, w, h]
    public static int[] GetWindowRectArray(long hwndVal)
    {
        RECT r;
        if (!GetWindowRect(new IntPtr(hwndVal), out r)) { return null; }
        return new int[] { r.Left, r.Top, r.Right - r.Left, r.Bottom - r.Top };
    }
    public static System.Drawing.Bitmap CaptureWindow(long hwndVal)
    {
        IntPtr h = new IntPtr(hwndVal);
        RECT r;
        if (!GetWindowRect(h, out r)) { return null; }
        int w = r.Right - r.Left, hh = r.Bottom - r.Top;
        if (w <= 0 || hh <= 0 || w > 8000 || hh > 8000) { return null; }

        // PrintWindow ?????"?"???PW_RENDERFULLCONTENT(2) ?? DWM ?????
        // ?????? 2 ?????????0/1 ????????????????????
        uint[] flags = new uint[] { 2u, 0u, 1u };
        System.Drawing.Bitmap last = null;
        foreach (uint fl in flags)
        {
            System.Drawing.Bitmap bmp = new System.Drawing.Bitmap(w, hh, System.Drawing.Imaging.PixelFormat.Format32bppArgb);
            bool ok = false;
            try
            {
                using (System.Drawing.Graphics g = System.Drawing.Graphics.FromImage(bmp))
                {
                    IntPtr hdc = g.GetHdc();
                    try { ok = PrintWindow(h, hdc, fl); }
                    finally { g.ReleaseHdc(hdc); }
                }
            }
            catch { ok = false; }

            if (ok && !IsBlack(bmp))
            {
                if (last != null) { last.Dispose(); }
                return bmp;
            }
            if (last != null) { last.Dispose(); last = null; }
            if (!ok) { bmp.Dispose(); }
            last = ok ? bmp : null;
        }
        return last;
    }

    private static bool IsBlack(System.Drawing.Bitmap bmp)
    {
        try
        {
            int stepX = bmp.Width / 16; if (stepX < 1) { stepX = 1; }
            int stepY = bmp.Height / 16; if (stepY < 1) { stepY = 1; }
            for (int y = stepY / 2; y < bmp.Height; y += stepY)
            {
                for (int x = stepX / 2; x < bmp.Width; x += stepX)
                {
                    System.Drawing.Color c = bmp.GetPixel(x, y);
                    if (c.R > 8 || c.G > 8 || c.B > 8) { return false; }
                }
            }
            return true;
        }
        catch { return false; }
    }

    public static string WindowTitle(long hwndVal)
    {
        System.Text.StringBuilder t = new System.Text.StringBuilder(300);
        GetWindowTextW(new IntPtr(hwndVal), t, 300);
        return t.ToString();
    }

    public static bool IsMinimized(long hwndVal) { return IsIconic(new IntPtr(hwndVal)); }
}