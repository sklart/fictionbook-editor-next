using System;
using System.Runtime.InteropServices;
using System.Text;
using System.ComponentModel;

public static class FbeXmlSearchWindows {
    private delegate bool Enumerate(IntPtr hwnd, IntPtr context);
    [DllImport("user32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    private static extern IntPtr OpenDesktop(string name, uint flags, bool inherit, uint access);
    [DllImport("user32.dll")] private static extern bool CloseDesktop(IntPtr desktop);
    [DllImport("user32.dll")] private static extern bool EnumDesktopWindows(IntPtr desktop, Enumerate callback, IntPtr context);
    [DllImport("user32.dll")] private static extern bool EnumChildWindows(IntPtr window, Enumerate callback, IntPtr context);
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr window, out int process);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] private static extern int GetClassName(IntPtr hwnd, StringBuilder name, int count);
    [DllImport("user32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    private static extern IntPtr SendMessageTimeout(IntPtr hwnd, uint message, IntPtr wp, IntPtr lp, uint flags, uint timeout, out IntPtr result);
    [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr hwnd, int id);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr hwnd);
    [DllImport("user32.dll", SetLastError=true)] public static extern bool PostMessage(IntPtr hwnd, uint message, IntPtr wp, IntPtr lp);

    private static string ClassName(IntPtr hwnd) {
        var name = new StringBuilder(128);
        GetClassName(hwnd, name, name.Capacity);
        return name.ToString();
    }
    public static IntPtr Find(string name, int pid, string className, int childId) {
        var desktop = OpenDesktop(name, 0, false, 0x41);
        if (desktop == IntPtr.Zero) throw new Win32Exception(Marshal.GetLastWin32Error());
        try {
            var result = IntPtr.Zero;
            EnumDesktopWindows(desktop, (hwnd, state) => {
                int process;
                GetWindowThreadProcessId(hwnd, out process);
                if (process != pid || !IsWindowVisible(hwnd)) return true;
                if (ClassName(hwnd) == className && (childId == 0 || GetDlgItem(hwnd, childId) != IntPtr.Zero)) {
                    result = hwnd;
                    return false;
                }
                EnumChildWindows(hwnd, (child, data) => {
                    if (ClassName(child) != className || !IsWindowVisible(child)) return true;
                    if (childId != 0 && GetDlgItem(child, childId) == IntPtr.Zero) return true;
                    result = child;
                    return false;
                }, IntPtr.Zero);
                return result == IntPtr.Zero;
            }, IntPtr.Zero);
            return result;
        } finally { CloseDesktop(desktop); }
    }

    public static long Send(IntPtr hwnd, uint message, long wp, long lp) {
        IntPtr result;
        if (SendMessageTimeout(hwnd, message, new IntPtr(wp), new IntPtr(lp), 0x21, 90000, out result) == IntPtr.Zero) {
            int error = Marshal.GetLastWin32Error();
            throw new Win32Exception(error, String.Format("Message 0x{0:X} to HWND 0x{1:X} failed (Win32 {2}).",
                message, hwnd.ToInt64(), error));
        }
        return result.ToInt64();
    }
    public static void SetText(IntPtr hwnd, string text) {
        // Cross-process SetWindowText cannot change child edit controls.
        var pointer = Marshal.StringToHGlobalUni(text);
        try {
            IntPtr result;
            if (SendMessageTimeout(hwnd, 12, IntPtr.Zero, pointer, 2, 10000, out result) == IntPtr.Zero || result == IntPtr.Zero)
                throw new Win32Exception(Marshal.GetLastWin32Error());
        } finally { Marshal.FreeHGlobal(pointer); }
    }
    public static string ReadText(IntPtr hwnd) {
        int capacity = checked((int)Send(hwnd, 14, 0, 0) + 1);
        var buffer = Marshal.AllocHGlobal(capacity * sizeof(char));
        try {
            int length = checked((int)Send(hwnd, 13, capacity, buffer.ToInt64()));
            return Marshal.PtrToStringUni(buffer, length);
        } finally { Marshal.FreeHGlobal(buffer); }
    }
}
