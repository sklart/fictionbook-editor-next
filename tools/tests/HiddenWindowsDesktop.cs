using System;
using System.Collections;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Globalization;
using System.Runtime.InteropServices;
using System.Text;

public sealed class FbeHiddenWindowsDesktop : IDisposable
{
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct StartupInfo
    {
        public int Size;
        public string Reserved, Desktop, Title;
        public int X, Y, Width, Height, ConsoleWidth, ConsoleHeight, Fill, Flags;
        public ushort Show, ReservedSize;
        public IntPtr ReservedData, Input, Output, Error;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct ProcessInfo
    {
        public IntPtr Process, Thread;
        public int ProcessId, ThreadId;
    }

    [DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern IntPtr CreateDesktop(string name, IntPtr device, IntPtr devmode,
        int flags, uint access, IntPtr attributes);

    [DllImport("user32.dll", SetLastError = true)]
    private static extern bool CloseDesktop(IntPtr desktop);

    [DllImport("user32.dll", SetLastError = true)]
    private static extern IntPtr OpenInputDesktop(uint flags, bool inherit, uint access);

    [DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern bool GetUserObjectInformation(IntPtr handle, int index, StringBuilder value,
        int size, out int needed);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern bool CreateProcess(string application, StringBuilder commandLine,
        IntPtr processAttributes, IntPtr threadAttributes, bool inheritHandles, uint flags,
        IntPtr environment, string currentDirectory, ref StartupInfo startup, out ProcessInfo result);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool CloseHandle(IntPtr handle);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern uint ResumeThread(IntPtr thread);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool TerminateProcess(IntPtr process, uint exitCode);

    private IntPtr desktop;
    private readonly string name;

    public FbeHiddenWindowsDesktop()
    {
        name = "FbeTest-" + Guid.NewGuid().ToString("N");
        desktop = CreateDesktop(name, IntPtr.Zero, IntPtr.Zero, 0, 0x10000000, IntPtr.Zero);
        if (desktop == IntPtr.Zero) throw new Win32Exception(Marshal.GetLastWin32Error());
    }

    public string Name { get { return name; } }
    public IntPtr Handle { get { return desktop; } }

    public static string InputDesktopName()
    {
        const uint readObjects = 1;
        const int nameIndex = 2;
        var input = OpenInputDesktop(0, false, readObjects);
        if (input == IntPtr.Zero) throw new Win32Exception(Marshal.GetLastWin32Error());
        try
        {
            var value = new StringBuilder(256);
            int needed;
            if (!GetUserObjectInformation(input, nameIndex, value, value.Capacity * sizeof(char), out needed))
                throw new Win32Exception(Marshal.GetLastWin32Error());
            return value.ToString();
        }
        finally { CloseDesktop(input); }
    }

    private static string Quote(string value)
    {
        var result = new StringBuilder("\"");
        int slashes = 0;
        foreach (char ch in value)
        {
            if (ch == '\\') { ++slashes; continue; }
            result.Append('\\', ch == '\"' ? 2 * slashes + 1 : slashes);
            slashes = 0;
            result.Append(ch);
        }
        return result.Append('\\', 2 * slashes).Append('\"').ToString();
    }

    public Process Start(string executable, string directory, string[] arguments, IDictionary environment)
    {
        if (desktop == IntPtr.Zero) throw new ObjectDisposedException(typeof(FbeHiddenWindowsDesktop).Name);
        var commandLine = new StringBuilder(Quote(executable));
        foreach (var argument in arguments) commandLine.Append(' ').Append(Quote(argument));
        var variables = new SortedDictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        foreach (DictionaryEntry item in Environment.GetEnvironmentVariables())
            variables[(string)item.Key] = (string)item.Value;
        if (environment != null)
            foreach (DictionaryEntry item in environment)
            {
                string key = Convert.ToString(item.Key, CultureInfo.InvariantCulture);
                if (item.Value == null) variables.Remove(key);
                else variables[key] = Convert.ToString(item.Value, CultureInfo.InvariantCulture);
            }
        var block = new StringBuilder();
        foreach (var variable in variables) block.Append(variable.Key).Append('=').Append(variable.Value).Append('\0');
        block.Append('\0');
        var buffer = Marshal.StringToHGlobalUni(block.ToString());
        var startup = new StartupInfo { Size = Marshal.SizeOf(typeof(StartupInfo)), Desktop = name };
        try
        {
            ProcessInfo launched;
            const uint createUnicodeEnvironment = 0x00000400;
            const uint createSuspended = 0x00000004;
            if (!CreateProcess(executable, commandLine, IntPtr.Zero, IntPtr.Zero, false,
                createUnicodeEnvironment | createSuspended, buffer, directory, ref startup, out launched))
                throw new Win32Exception(Marshal.GetLastWin32Error());
            Process process = null;
            try
            {
                // GetProcessById alone does not retain a process handle. Open the managed
                // handle before execution so it can observe even an immediate child exit.
                process = Process.GetProcessById(launched.ProcessId);
                if (process.Handle == IntPtr.Zero) throw new InvalidOperationException("Child process handle is missing.");
                if (ResumeThread(launched.Thread) == uint.MaxValue)
                    throw new Win32Exception(Marshal.GetLastWin32Error());
                return process;
            }
            catch (Exception error)
            {
                // Never leave a suspended child behind if attaching or resuming fails.
                if (process != null) process.Dispose();
                if (!TerminateProcess(launched.Process, 1))
                    throw new AggregateException(error, new Win32Exception(Marshal.GetLastWin32Error()));
                throw;
            }
            finally { CloseHandle(launched.Thread); CloseHandle(launched.Process); }
        }
        finally { Marshal.FreeHGlobal(buffer); }
    }

    public void Dispose()
    {
        if (desktop != IntPtr.Zero)
        {
            CloseDesktop(desktop);
            desktop = IntPtr.Zero;
        }
    }
}
