param(
    [Parameter(Mandatory)][int]$EditorPid,
    [Parameter(Mandatory)][string]$Output,
    [string]$DialogTitle,
    [long]$WindowHandle,
    [switch]$DesktopPixels
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System;
using System.Runtime.InteropServices;
using System.Text;
public static class FbeCapture {
    public delegate bool WindowVisitor(IntPtr hwnd, IntPtr context);
    [StructLayout(LayoutKind.Sequential)]
    public struct Rect { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll")] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool EnumWindows(WindowVisitor visitor, IntPtr context);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr hwnd);
    [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr hwnd);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr hwnd, out int pid);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetWindowText(IntPtr hwnd, StringBuilder text, int maxLength);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hwnd, out Rect rect);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr hwnd, IntPtr hdc, uint flags);
    [DllImport("user32.dll")] public static extern uint GetDpiForWindow(IntPtr hwnd);
    [DllImport("dwmapi.dll")] public static extern int DwmGetWindowAttribute(IntPtr hwnd, int attribute, out Rect rect, int size);
}
'@

$process = Get-Process -Id $EditorPid
if ($process.ProcessName -ne 'FBE') { throw 'Указанный процесс не является FBE.exe.' }
$null = [FbeCapture]::SetThreadDpiAwarenessContext([IntPtr](-4))
$window = $process.MainWindowHandle
if ($WindowHandle) {
    $window = [IntPtr]$WindowHandle
    $owner = 0
    $null = [FbeCapture]::GetWindowThreadProcessId($window, [ref]$owner)
    if ($owner -ne $EditorPid) { throw 'Окно принадлежит другому процессу.' }
}
if ($DialogTitle) {
    $matches = [Collections.Generic.List[IntPtr]]::new()
    $visitor = [FbeCapture+WindowVisitor]{
        param($handle, $context)
        $owner = 0
        $null = [FbeCapture]::GetWindowThreadProcessId($handle, [ref]$owner)
        if ($owner -eq $EditorPid -and [FbeCapture]::IsWindowVisible($handle)) {
            $caption = [Text.StringBuilder]::new(512)
            $null = [FbeCapture]::GetWindowText($handle, $caption, $caption.Capacity)
            if ($caption.ToString() -like $DialogTitle) { $matches.Add($handle) }
        }
        return $true
    }
    $null = [FbeCapture]::EnumWindows($visitor, [IntPtr]::Zero)
    if ($matches.Count -ne 1) { throw "Найдено окон для '$DialogTitle': $($matches.Count)." }
    $window = $matches[0]
}
if ($window -eq [IntPtr]::Zero -or [FbeCapture]::IsIconic($window)) {
    throw 'Окно редактора недоступно для захвата.'
}
$bounds = [FbeCapture+Rect]::new()
if (![FbeCapture]::GetWindowRect($window, [ref]$bounds)) { throw 'Не удалось получить границы окна.' }
if ($DesktopPixels) {
    $foregroundPid = 0
    $null = [FbeCapture]::GetWindowThreadProcessId([FbeCapture]::GetForegroundWindow(), [ref]$foregroundPid)
    if ($foregroundPid -ne $EditorPid) { throw 'На переднем плане находится другой процесс.' }
    $frame = [FbeCapture+Rect]::new()
    if ([FbeCapture]::DwmGetWindowAttribute($window, 9, [ref]$frame, 16) -eq 0) { $bounds = $frame }
}
$width = $bounds.Right - $bounds.Left
$height = $bounds.Bottom - $bounds.Top
if ($width -le 0 -or $height -le 0 -or $width -gt 8192 -or $height -gt 8192) {
    throw "Неожиданный размер окна: ${width}×${height}."
}

$bitmap = [Drawing.Bitmap]::new($width, $height)
try {
    $graphics = [Drawing.Graphics]::FromImage($bitmap)
    try {
        if ($DesktopPixels) {
            $graphics.CopyFromScreen($bounds.Left, $bounds.Top, 0, 0, $bitmap.Size)
        } else {
            $dc = $graphics.GetHdc()
            try {
                if (![FbeCapture]::PrintWindow($window, $dc, 2)) { throw 'PrintWindow завершился с ошибкой.' }
            } finally { $graphics.ReleaseHdc($dc) }
        }
    } finally { $graphics.Dispose() }
    $colors = [Collections.Generic.HashSet[int]]::new()
    for ($y=1; $y -lt $height; $y+=7) {
        for ($x=1; $x -lt $width; $x+=7) { $null = $colors.Add($bitmap.GetPixel($x, $y).ToArgb()) }
    }
    if ($colors.Count -lt 6) { throw 'Кадр почти одноцветный.' }
    $bitmap.Save($ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output),
        [Drawing.Imaging.ImageFormat]::Png)
    [pscustomobject]@{ File=$Output; Width=$width; Height=$height
        Dpi=[FbeCapture]::GetDpiForWindow($window); EditorPid=$EditorPid }
} finally { $bitmap.Dispose() }
