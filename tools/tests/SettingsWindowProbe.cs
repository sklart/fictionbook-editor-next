using System;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

public static class FbeSettingsTraceWindows
{
    private delegate bool EnumCallback(IntPtr window, IntPtr context);
    private delegate bool WindowMatches(IntPtr window);
    [DllImport("user32.dll")] private static extern bool EnumDesktopWindows(IntPtr desktop, EnumCallback callback, IntPtr context);
    [DllImport("user32.dll")] private static extern bool EnumChildWindows(IntPtr parent, EnumCallback callback, IntPtr context);
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr window, out int process);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern int GetClassName(IntPtr window, StringBuilder name, int capacity);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern int GetWindowText(IntPtr window, StringBuilder title, int capacity);
    [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr window, int id);
    [DllImport("user32.dll")] private static extern int GetDlgCtrlID(IntPtr window);
    [DllImport("user32.dll")] public static extern int SendMessage(IntPtr window, uint message, IntPtr wParam, IntPtr lParam);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int SendMessage(IntPtr window, uint message, IntPtr wParam, string text);
    [DllImport("user32.dll")] public static extern bool IsWindow(IntPtr window);
    [DllImport("user32.dll")] private static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr window, uint message, IntPtr wParam, IntPtr lParam);

    public static IntPtr WaitFor(IntPtr desktop, Process process, bool settings)
    {
        return WaitForWindow(desktop, process, window => settings ?
            ClassName(window) == "#32770" && GetDlgItem(window, 1625) != IntPtr.Zero :
            ClassName(window) == "FictionBookEditorFrame", settings ? "Settings" : "Editor frame");
    }

    public static IntPtr WaitForDialog(IntPtr desktop, Process process, int control, IntPtr except)
    {
        return WaitForWindow(desktop, process, window => window != except &&
            GetDlgItem(window, control) != IntPtr.Zero, "Dialog with control " + control);
    }

    public static IntPtr WaitForMessage(IntPtr desktop, Process process, IntPtr owner, string title)
    {
        return WaitForWindow(desktop, process, window => window != owner &&
            (ClassName(window) == "#32770" || ClassName(window) == "FBEThemedMessageDialog") &&
            Caption(window) == title &&
            GetDlgItem(window, 1148) == IntPtr.Zero, "Import result message");
    }

    public static string Caption(IntPtr window)
    {
        var title = new StringBuilder(160);
        GetWindowText(window, title, title.Capacity);
        return title.ToString();
    }

    public static string Describe(IntPtr window)
    {
        var result = new StringBuilder(ClassName(window) + " " + Caption(window));
        EnumChildWindows(window, (child, _) => {
            result.AppendFormat(" {0}:{1}={2}", GetDlgCtrlID(child), ClassName(child), Caption(child));
            return true;
        }, IntPtr.Zero);
        return result.ToString();
    }

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern int SendMessage(IntPtr window, uint message, IntPtr wParam, StringBuilder value);

    public static string ControlText(IntPtr window)
    {
        var text = new StringBuilder(512);
        SendMessage(window, 0xD, (IntPtr)text.Capacity, text);
        return text.ToString();
    }

    private static string ClassName(IntPtr window)
    {
        var name = new StringBuilder(128);
        GetClassName(window, name, name.Capacity);
        return name.ToString();
    }

    private static IntPtr WaitForWindow(IntPtr desktop, Process process, WindowMatches matches, string description)
    {
        var clock = Stopwatch.StartNew();
        while (clock.Elapsed.TotalSeconds < 25 && !process.HasExited)
        {
            var found = IntPtr.Zero;
            EnumDesktopWindows(desktop, (window, _) => {
                int pid;
                GetWindowThreadProcessId(window, out pid);
                if (pid != process.Id || !IsWindowVisible(window)) return true;
                if (!matches(window)) return true;
                found = window;
                return false;
            }, IntPtr.Zero);
            if (found != IntPtr.Zero) return found;
            Thread.Sleep(20);
        }
        var windows = new StringBuilder();
        EnumDesktopWindows(desktop, (window, _) => {
            int pid;
            GetWindowThreadProcessId(window, out pid);
            if (pid != process.Id) return true;
            var title = new StringBuilder(160);
            GetWindowText(window, title, title.Capacity);
            windows.AppendFormat("{0}[{1};visible={2};ok={3};picker={4}] ", ClassName(window), title,
                IsWindowVisible(window), GetDlgItem(window, 1) != IntPtr.Zero, GetDlgItem(window, 1148) != IntPtr.Zero);
            return true;
        }, IntPtr.Zero);
        throw new TimeoutException(description + " did not open. Test windows: " + windows);
    }

    public static int NavigationCount(IntPtr window)
    {
        return SendMessage(GetDlgItem(window, 1625), 0x018b, IntPtr.Zero, IntPtr.Zero);
    }

    public static IntPtr ChildWithId(IntPtr parent, int id)
    {
        var found = GetDlgItem(parent, id);
        if (found != IntPtr.Zero) return found;
        EnumChildWindows(parent, (child, _) => {
            found = GetDlgItem(child, id);
            return found == IntPtr.Zero;
        }, IntPtr.Zero);
        return found;
    }

    public static IntPtr Edit(IntPtr parent)
    {
        if (ClassName(parent) == "Edit") return parent;
        var found = IntPtr.Zero;
        EnumChildWindows(parent, (child, _) => {
            if (ClassName(child) != "Edit") return true;
            found = child;
            return false;
        }, IntPtr.Zero);
        return found;
    }
}
