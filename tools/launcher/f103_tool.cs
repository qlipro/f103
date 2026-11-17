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
using System.IO;
using System.Management.Automation;
using System.Management.Automation.Runspaces;
using System.Reflection;
using System.Runtime.InteropServices;

public static class F103ToolLauncher
{
    [DllImport("kernel32.dll")]
    private static extern IntPtr GetConsoleWindow();

    [DllImport("user32.dll")]
    private static extern bool ShowWindow(IntPtr hWnd, int nCmdShow);

    private const int SW_HIDE = 0;

    // WinForms 必须在 STA 线程上跑：否则 Control.AllowDrop 会抛
    // "DragDrop registration failed"，窗口随后就会"未响应"。
    // powershell.exe -File 默认就是 STA，托管宿主（PowerShell.Create）默认是 MTA。
    [STAThread]
    public static int Main(string[] args)
    {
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
