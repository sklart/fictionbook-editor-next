[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FbeExe,
    [string]$Evidence,
    [string]$DiagnosticOutput,
    [ValidateRange(1, 200)][int]$Cycles = 100,
    [switch]$SkipAnimationCapture,
    [switch]$Quick,
    [switch]$FullEditor,
    [switch]$Character,
    [switch]$CaptureOpenGL,
    [switch]$MeasureQuick
)

$ErrorActionPreference = 'Stop'
if ($Quick) {
    if (!$PSBoundParameters.ContainsKey('Cycles')) { $Cycles = 3 }
    $SkipAnimationCapture = $true
}
$script:aboutDiagnostic = $null
$script:aboutDiagnosticClock = [Diagnostics.Stopwatch]::StartNew()
$script:hostedFrostResizeClamped = $false
if ($DiagnosticOutput) {
    $DiagnosticOutput = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($DiagnosticOutput)
    $null = New-Item -ItemType Directory -Force (Split-Path -Parent $DiagnosticOutput)
    $script:aboutDiagnostic = [ordered]@{
        schemaVersion=1; status='RUNNING'; stage='start'; checkSource='test-about-scenes-runtime.ps1'; checkSourceLine=$null; failureSource=$null; failureSourceLine=$null
        requestedCycles=$Cycles; warmupCycles=$null; cycle=$null; warmup=$null; renderer=$null
        resourceCase=$null; gdi=$null; user=$null; handles=$null; samples=@(); viewport=$null; lastPick=$null
        frostResize=$null; frostFirstPeak=$null; frostPeak=$null; elapsedMs=0
    }
}
function Save-AboutDiagnostic {
    if (!$script:aboutDiagnostic) { return }
    try {
        $script:aboutDiagnostic.elapsedMs=$script:aboutDiagnosticClock.ElapsedMilliseconds
        $temporary="$DiagnosticOutput.$([guid]::NewGuid().ToString('N')).tmp"
        $script:aboutDiagnostic | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $temporary -Encoding utf8NoBOM
        [IO.File]::Move($temporary, $DiagnosticOutput, $true)
    } catch { Write-Warning 'Safe About diagnostic report could not be written.' }
}
function Set-AboutDiagnosticStage([string]$Stage, [Diagnostics.Process]$EditorProcess) {
    if (!$script:aboutDiagnostic) { return }
    $script:aboutDiagnostic.stage=$Stage
    if ($Stage -ne 'failure') { $script:aboutDiagnostic.checkSourceLine=$MyInvocation.ScriptLineNumber }
    if ($EditorProcess) {
        try {
            $EditorProcess.Refresh()
            if (!$EditorProcess.HasExited) {
                $script:aboutDiagnostic.gdi=[AboutSceneWindow]::GetGuiResources($EditorProcess.Handle, 0)
                $script:aboutDiagnostic.user=[AboutSceneWindow]::GetGuiResources($EditorProcess.Handle, 1)
                $script:aboutDiagnostic.handles=$EditorProcess.HandleCount
            }
        } catch { }
    }
    Save-AboutDiagnostic
}
Save-AboutDiagnostic
$passed = $false
$process = $null
$isolation = $null
$previousFailureArtifacts = $env:FBE_RUNTIME_FAILURE_ARTIFACTS
$reports = [Collections.Generic.List[object]]::new()
try {
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Text;
public static class AboutSceneWindow {
    public delegate bool Callback(IntPtr window, IntPtr data);
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)] public struct Point { public int X, Y; }
    [DllImport("user32.dll")] static extern bool EnumWindows(Callback callback, IntPtr data);
    [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr parent, Callback callback, IntPtr data);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, out uint process);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr window, StringBuilder name, int capacity);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr window, StringBuilder text, int capacity);
    [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr window, int id);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] public static extern bool IsWindow(IntPtr window);
    [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr window);
    [DllImport("user32.dll")] public static extern bool IsZoomed(IntPtr window);
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr window, int command);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr window);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr window, uint message, IntPtr wp, IntPtr lp);
    [DllImport("user32.dll")] static extern IntPtr SendMessageTimeout(IntPtr window, uint message, IntPtr wp, IntPtr lp, uint flags, uint timeout, out IntPtr result);
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr window, IntPtr after, int x, int y, int width, int height, uint flags);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr window, out Rect rect);
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr window, out Rect rect);
    [StructLayout(LayoutKind.Sequential)] struct MonitorInfo {
        public int Size;
        public Rect Monitor;
        public Rect Work;
        public uint Flags;
    }
    [DllImport("user32.dll")] static extern IntPtr MonitorFromWindow(IntPtr window, uint flags);
    [DllImport("user32.dll", EntryPoint = "GetMonitorInfoW")] static extern bool GetMonitorInfo(IntPtr monitor, ref MonitorInfo info);
    [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr window, ref Point point);
    [DllImport("user32.dll")] static extern IntPtr WindowFromPoint(Point point);
    [DllImport("user32.dll")] public static extern IntPtr GetAncestor(IntPtr window, uint flags);
    [DllImport("user32.dll")] static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll")] public static extern uint GetGuiResources(IntPtr process, uint flags);
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)] static extern IntPtr BeginUpdateResource(string file, bool deleteAll);
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)] static extern bool UpdateResource(IntPtr update, IntPtr type, IntPtr name, ushort language, byte[] bytes, uint size);
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)] static extern bool EndUpdateResource(IntPtr update, bool discard);
    public static IntPtr Find(int processId, bool dialog) {
        IntPtr found = IntPtr.Zero;
        EnumWindows((window, data) => {
            GetWindowThreadProcessId(window, out uint owner);
            if (owner != (uint)processId) return true;
            if (dialog) {
                if (!IsWindowVisible(window) || GetDlgItem(window, 1062) == IntPtr.Zero) return true;
            } else {
                var name = new StringBuilder(128);
                GetClassName(window, name, name.Capacity);
                if (name.ToString() != "FictionBookEditorFrame" && name.ToString() != "FbeAboutSceneTestHost") return true;
            }
            found = window;
            return false;
        }, IntPtr.Zero);
        return found;
    }
    public static int Send(IntPtr window, uint message, int wp = 0, int lp = 0) {
        // Client coordinates measured in ScreenClient are physical pixels.
        IntPtr previous = SetThreadDpiAwarenessContext((IntPtr)(-4));
        try {
            if (SendMessageTimeout(window, message, (IntPtr)wp, (IntPtr)lp, 2, 4000, out IntPtr reply) == IntPtr.Zero)
                throw new InvalidOperationException("Window stopped responding to message " + message);
            return unchecked((int)reply.ToInt64());
        } finally {
            if (previous != IntPtr.Zero) SetThreadDpiAwarenessContext(previous);
        }
    }
    public static bool HasAppIcon(IntPtr dialog) {
        IntPtr control = GetDlgItem(dialog, 1060); // IDC_STATIC_AB_APPICON
        return control != IntPtr.Zero && IsWindowVisible(control) &&
            SendMessageTimeout(control, 0x0171, IntPtr.Zero, IntPtr.Zero, 2, 4000, out IntPtr icon) != IntPtr.Zero &&
            icon != IntPtr.Zero; // STM_GETICON
    }
    public static IntPtr FindVisibleChild(IntPtr parent, string className) {
        IntPtr found = IntPtr.Zero;
        EnumChildWindows(parent, (window, data) => {
            if (!IsWindowVisible(window)) return true;
            var name = new StringBuilder(128);
            GetClassName(window, name, name.Capacity);
            if (name.ToString() != className) return true;
            found = window;
            return false;
        }, IntPtr.Zero);
        return found;
    }
    public static int XY(int x, int y) { return (x & 65535) | (y << 16); }
    public static string Caption(IntPtr window) {
        var text = new StringBuilder(512);
        GetWindowText(window, text, text.Capacity);
        return text.ToString();
    }
    public static Rect ScreenClient(IntPtr window) {
        IntPtr previous = SetThreadDpiAwarenessContext((IntPtr)(-4));
        try {
            var point = new Point();
            if (!GetClientRect(window, out Rect rect) || !ClientToScreen(window, ref point))
                throw new InvalidOperationException("Cannot locate scene.");
            return new Rect { Left = point.X, Top = point.Y, Right = point.X + rect.Right, Bottom = point.Y + rect.Bottom };
        } finally {
            if (previous != IntPtr.Zero) SetThreadDpiAwarenessContext(previous);
        }
    }
    public static bool ResizeScene(IntPtr window, IntPtr banner, int width, int height, bool fixedRenderViewport) {
        const uint noZOrder = 0x0004;
        const uint noActivate = 0x0010;
        const uint noSendChanging = 0x0400;
        IntPtr previous = SetThreadDpiAwarenessContext((IntPtr)(-4));
        try {
            if (!GetWindowRect(window, out Rect outer) || !GetClientRect(banner, out Rect client))
                return false;
            // Hosted rendering checks can request a larger client area than the
            // monitor's track limit. WM_WINDOWPOSCHANGED still delivers WM_SIZE.
            uint flags = noZOrder | noActivate | (fixedRenderViewport ? noSendChanging : 0u);
            int windowWidth = outer.Right - outer.Left + width - client.Right;
            int windowHeight = outer.Bottom - outer.Top + height - client.Bottom;
            int x = 36, y = 36;
            if (fixedRenderViewport) {
                var monitor = MonitorFromWindow(window, 2);
                var info = new MonitorInfo { Size = Marshal.SizeOf<MonitorInfo>() };
                if (monitor == IntPtr.Zero || !GetMonitorInfo(monitor, ref info)) return false;
                // Software OpenGL draws and reads the scaled scene at the
                // bottom-left of the window before stretching it to the viewport.
                x = info.Work.Left;
                y = Math.Min(info.Work.Top + 36, info.Work.Bottom - windowHeight);
            }
            return SetWindowPos(window, IntPtr.Zero, x, y, windowWidth, windowHeight, flags);
        } finally {
            if (previous != IntPtr.Zero) SetThreadDpiAwarenessContext(previous);
        }
    }
    public static bool IsExposed(IntPtr window, Rect bounds) {
        IntPtr previous = SetThreadDpiAwarenessContext((IntPtr)(-4));
        try {
            IntPtr root = GetAncestor(window, 2);
            int[] xs = { bounds.Left + 2, (bounds.Left + bounds.Right)/2, bounds.Right - 3 };
            int[] ys = { bounds.Top + 2, (bounds.Top + bounds.Bottom)/2, bounds.Bottom - 3 };
            foreach (int x in xs)
                foreach (int y in ys)
                    if (GetAncestor(WindowFromPoint(new Point { X = x, Y = y }), 2) != root)
                        return false;
            return root != IntPtr.Zero;
        } finally {
            if (previous != IntPtr.Zero) SetThreadDpiAwarenessContext(previous);
        }
    }
    public static bool IsScenePointExposed(IntPtr window, int x, int y) {
        IntPtr previous = SetThreadDpiAwarenessContext((IntPtr)(-4));
        try {
            var point = new Point { X = x, Y = y };
            return ClientToScreen(window, ref point) && WindowFromPoint(point) == window;
        } finally {
            if (previous != IntPtr.Zero) SetThreadDpiAwarenessContext(previous);
        }
    }
    public static void ChangeModel(string file, int resource, bool remove) {
        IntPtr update = BeginUpdateResource(file, false);
        if (update == IntPtr.Zero) throw new System.ComponentModel.Win32Exception();
        byte[] bytes = remove ? null : new byte[] { 65, 87, 77, 49, 255 };
        bool ok = UpdateResource(update, (IntPtr)10, (IntPtr)resource, 0x409, bytes, (uint)(bytes?.Length ?? 0));
        int error = Marshal.GetLastWin32Error();
        if (!EndUpdateResource(update, !ok)) throw new System.ComponentModel.Win32Exception();
        if (!ok) throw new System.ComponentModel.Win32Exception(error);
    }
}
'@

function Assert-Scene($Condition, [string]$Message) {
    if ($script:aboutDiagnostic) { $script:aboutDiagnostic.checkSourceLine=$MyInvocation.ScriptLineNumber }
    if (-not $Condition) { throw $Message }
}
function Wait-Scene([scriptblock]$Probe, [string]$Message, [int]$Milliseconds = 7000) {
    if ($script:aboutDiagnostic) { $script:aboutDiagnostic.checkSourceLine=$MyInvocation.ScriptLineNumber }
    $timer = [Diagnostics.Stopwatch]::StartNew()
    do {
        $result = & $Probe
        if ($result -is [IntPtr]) {
            if ($result -ne [IntPtr]::Zero) { return $result }
        } elseif ($result) { return $result }
        Start-Sleep -Milliseconds 18
    } while ($timer.ElapsedMilliseconds -lt $Milliseconds)
    throw $Message
}
function Start-SceneEditor([string]$Path, [string]$Date, [string]$Failure) {
    $startInfo = [Diagnostics.ProcessStartInfo]::new($Path)
    $startInfo.UseShellExecute = $false
    $startInfo.WorkingDirectory = Split-Path -Parent $Path
    $startInfo.Environment['FBE_ABOUT_TEST_METRICS'] = '1'
    $startInfo.Environment['FBE_ABOUT_TEST_DATE'] = $Date
    $startInfo.Environment['FBE_ABOUT_TEST_FAILURE'] = $Failure
    if ($CaptureOpenGL) { $startInfo.Environment['FBE_ABOUT_TEST_CAPTURE'] = $Evidence }
    $startInfo.ArgumentList.Add('--portable')
    $startInfo.Environment['FBE_NEXT_TEST_MODE'] = '1'
    if ($FullEditor) {
        [void]$startInfo.Environment.Remove('FBE_NEXT_TEST_SCENARIO')
        $startInfo.ArgumentList.Add((Join-Path $PSScriptRoot 'fb2-validate-valid-smoke.fb2'))
    } else {
        $startInfo.Environment['FBE_NEXT_TEST_SCENARIO'] = 'about-scenes-runtime'
    }
    return [Diagnostics.Process]::Start($startInfo)
}
function Wait-EditorFrame($Process) {
    if ($FullEditor) {
        $frame = Wait-Scene {
            if ($Process.HasExited) { throw 'FBE exited during document startup.' }
            $candidate = [AboutSceneWindow]::Find($Process.Id, $false)
            if ($candidate -ne [IntPtr]::Zero -and [AboutSceneWindow]::IsWindowVisible($candidate) -and
                [AboutSceneWindow]::Caption($candidate) -like '*fb2-validate-valid-smoke*') { return $candidate }
        } 'FBE did not open the fixture document before the About test.' 40000
    } else {
        $frame = Wait-Scene { [AboutSceneWindow]::Find($Process.Id, $false) } 'FBE test host missing.'
    }
    [void][AboutSceneWindow]::ShowWindow($frame, 5)
    Start-Sleep -Milliseconds 500
    Assert-Scene (-not $Process.HasExited) 'FBE exited during document startup.'
    return $frame
}
function Open-Scene($Process, [IntPtr]$Frame) {
    [void][AboutSceneWindow]::PostMessage($Frame, 0x0111, [IntPtr]0xE140, [IntPtr]::Zero)
    $dialog = Wait-Scene { [AboutSceneWindow]::Find($Process.Id, $true) } 'About did not open.' 25000
    [void](Wait-Scene { [AboutSceneWindow]::HasAppIcon($dialog) } 'About application icon missing.')
    return $dialog
}
function Close-Scene([IntPtr]$Window) {
    [void][AboutSceneWindow]::PostMessage($Window, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero)
    [void](Wait-Scene { -not [AboutSceneWindow]::IsWindow($Window) } 'About did not close.')
}
function Test-SourceUndoAroundAbout($Process, [IntPtr]$Frame) {
    # Edit two separate undo groups on the fixture in memory. Keep an undo and a redo
    # available while About is open, then exercise both and return to the save point.
    [void][AboutSceneWindow]::PostMessage($Frame, 0x0111, [IntPtr]127, [IntPtr]::Zero)
    $source = Wait-Scene { [AboutSceneWindow]::FindVisibleChild($Frame, 'Scintilla') } 'Source mode did not open.'
    $sciGetLength, $sciRedo, $sciCanRedo, $sciGotoPos = 2006, 2011, 2016, 2025
    $sciBeginUndo, $sciEndUndo, $sciCanUndo, $sciUndo = 2078, 2079, 2174, 2176
    $cleanCaption = Wait-Scene {
        $caption = [AboutSceneWindow]::Caption($Frame)
        if ($caption -cmatch ' - FB Editor Next') { return $caption }
    } 'The source fixture did not reach a clean document title.'
    $length = [AboutSceneWindow]::Send($source, $sciGetLength)
    Assert-Scene ($length -gt 0 -and [AboutSceneWindow]::Send($source, $sciCanUndo) -eq 0) 'Source fixture did not start with an empty undo queue.'
    [void][AboutSceneWindow]::Send($source, $sciGotoPos, $length)
    foreach ($spaces in (1, 2)) {
        [void][AboutSceneWindow]::Send($source, $sciBeginUndo)
        for ($i = 0; $i -lt $spaces; ++$i) {
            [void][AboutSceneWindow]::Send($source, 0x0102, 32, 1)
        }
        [void][AboutSceneWindow]::Send($source, $sciEndUndo)
    }
    Assert-Scene ([AboutSceneWindow]::Send($source, $sciGetLength) -eq $length + 3) 'Could not prepare source undo groups.'
    [void][AboutSceneWindow]::Send($source, $sciUndo)
    # The editor updates its title in OnIdle after processing the source edits.
    $dirtyCaption = Wait-Scene {
        $caption = [AboutSceneWindow]::Caption($Frame)
        if ($caption -cmatch ' \+ FB Editor Next') { return $caption }
    } 'The source fixture did not reach a modified document title.'
    $about = Open-Scene $Process $Frame
    $scene = [AboutSceneWindow]::GetDlgItem($about, 1062)
    Send-Key $scene ([int][char]'N')
    Assert-Scene ((Read-Scene $scene) -eq 2) 'The winter scene did not open during the Undo/Redo check.'
    Close-Scene $about
    $captionAfterAbout = [AboutSceneWindow]::Caption($Frame)
    Assert-Scene ($captionAfterAbout -ceq $dirtyCaption) "About changed the edited document title from '$dirtyCaption' to '$captionAfterAbout'."
    Assert-Scene ([AboutSceneWindow]::Send($source, $sciGetLength) -eq $length + 1 -and
        [AboutSceneWindow]::Send($source, $sciCanUndo) -eq 1 -and [AboutSceneWindow]::Send($source, $sciCanRedo) -eq 1) 'About changed source data or undo/redo availability.'
    [void][AboutSceneWindow]::Send($source, $sciRedo)
    Assert-Scene ([AboutSceneWindow]::Send($source, $sciGetLength) -eq $length + 3) 'Redo did not recover the second edit after About.'
    [void][AboutSceneWindow]::Send($source, $sciUndo)
    Assert-Scene ([AboutSceneWindow]::Send($source, $sciGetLength) -eq $length + 1) 'Undo did not reverse the second edit after About.'
    [void][AboutSceneWindow]::Send($source, $sciUndo)
    Assert-Scene ([AboutSceneWindow]::Send($source, $sciGetLength) -eq $length -and
        [AboutSceneWindow]::Send($source, $sciCanUndo) -eq 0) 'Undo did not return to the original source after About.'
    [void](Wait-Scene {
        [AboutSceneWindow]::Caption($Frame) -ceq $cleanCaption
    } 'Undo did not restore the clean document title after About.')
}
function Read-Scene([IntPtr]$Window, [int]$Query = 0) {
    [AboutSceneWindow]::Send($Window, 0x8103, $Query)
}
function Set-FrostSeed([IntPtr]$Window, [int]$Seed, [switch]$Variable) {
    $query = if ($Variable) { 26 } else { 15 }
    [void][AboutSceneWindow]::Send($Window, 0x8103, $query, $Seed)
}
function Set-FrostDelay([IntPtr]$Window, [int]$DelayMilliseconds) {
    [void][AboutSceneWindow]::Send($Window, 0x8103, 27, $DelayMilliseconds)
}
function Set-FrostViewport([IntPtr]$Dialog, [IntPtr]$Window, [int]$Width, [int]$Height) {
    $viewport = [ordered]@{ requestedWidth=$Width; requestedHeight=$Height; attempts=@() }
    if ($script:aboutDiagnostic) { $script:aboutDiagnostic.viewport = $viewport }
    $allowFixedViewport = $Quick -and !$Evidence -and $env:GITHUB_ACTIONS -eq 'true' -and $env:RUNNER_ENVIRONMENT -eq 'github-hosted'
    for ($attempt = 0; $attempt -lt 4; ++$attempt) {
        $previousFrame = Read-Scene $Window 1
        $fixedViewport = $allowFixedViewport -and ($script:hostedFrostResizeClamped -or $attempt -gt 0)
        $sample = [ordered]@{ beforeWidth=(Read-Scene $Window 24); beforeHeight=(Read-Scene $Window 25);
            fixedRenderViewport=$fixedViewport; resizeSucceeded=$null; afterWidth=$null; afterHeight=$null }
        $viewport.attempts += $sample
        $sample.resizeSucceeded = [AboutSceneWindow]::ResizeScene($Dialog, $Window, $Width, $Height, $fixedViewport)
        Assert-Scene $sample.resizeSucceeded 'Cannot resize About.'
        [void](Wait-Scene { (Read-Scene $Window 1) -gt $previousFrame } 'Resized scene did not present.')
        $sample.afterWidth = Read-Scene $Window 24
        $sample.afterHeight = Read-Scene $Window 25
        if ([Math]::Abs($sample.afterWidth - $Width) -le 2 -and
            [Math]::Abs($sample.afterHeight - $Height) -le 2) { return }
        # A second clamped resize inserts a frame at another size into the
        # active frost cycle. Keep subsequent hosted resizes on the exact path.
        if ($allowFixedViewport -and !$fixedViewport) { $script:hostedFrostResizeClamped = $true }
    }
    throw "Cannot reach viewport ${Width}x${Height}; actual $((Read-Scene $Window 24))x$((Read-Scene $Window 25))."
}
function Read-FrostResizeState([IntPtr]$Window) {
    @{
        Width = Read-Scene $Window 24
        Height = Read-Scene $Window 25
        MapWidth = Read-Scene $Window 22
        MapHeight = Read-Scene $Window 23
        Adoptions = Read-Scene $Window 35
        Uncovered = Read-Scene $Window 36
        Alpha = Read-Scene $Window 29
        Uploads = Read-Scene $Window 30
    }
}
function Assert-FrostResizeResult($Before, $After, [int]$Width, [int]$Height) {
    if ($script:aboutDiagnostic) {
        $script:aboutDiagnostic.frostResize = [ordered]@{targetWidth=$Width; targetHeight=$Height; before=$Before; after=$After}
    }
    $details = "viewport $($Before.Width)x$($Before.Height) -> $($After.Width)x$($After.Height) (target ${Width}x${Height}); map $($Before.MapWidth)x$($Before.MapHeight) -> $($After.MapWidth)x$($After.MapHeight); adoptions $($Before.Adoptions) -> $($After.Adoptions); uncovered $($After.Uncovered); alpha $($Before.Alpha) -> $($After.Alpha); uploads $($Before.Uploads) -> $($After.Uploads)"
    Assert-Scene ($Before.Width -gt 0 -and $Before.Height -gt 0 -and
        $Before.MapWidth -gt 0 -and $Before.MapHeight -gt 0 -and
        $After.MapWidth -gt 0 -and $After.MapHeight -gt 0 -and
        [Math]::Abs($After.Width - $Width) -le 2 -and
        [Math]::Abs($After.Height - $Height) -le 2) "Invalid resize dimensions: $details."
    $aspectError = [Math]::Abs(($After.MapWidth / $After.MapHeight) / ($After.Width / $After.Height) - 1)
    # Keep the previous raster detail. A fixed texture limit can hold one
    # dimension constant while the other shrinks. Allow one pixel for rounding.
    $minScale = [Math]::Min($Before.MapWidth / $After.Width, $Before.MapHeight / $After.Height)
    $maxScale = [Math]::Max($Before.MapWidth / $Before.Width, $Before.MapHeight / $Before.Height)
    Assert-Scene (($After.MapWidth -ne $Before.MapWidth -or $After.MapHeight -ne $Before.MapHeight) -and
        $aspectError -le 0.006 -and
        $After.MapWidth -ge ($After.Width * $minScale - 1) -and
        $After.MapHeight -ge ($After.Height * $minScale - 1) -and
        $After.MapWidth -le ($After.Width * $maxScale + 1) -and
        $After.MapHeight -le ($After.Height * $maxScale + 1) -and
        $After.Adoptions -gt $Before.Adoptions -and $After.Uncovered -eq 0 -and
        $After.Alpha -gt $Before.Alpha -and $After.Uploads -gt $Before.Uploads) "Resize did not refresh a correctly scaled, fully covering frost map: $details."
    Write-Host "Frost small resize passed: $details."
}
function Test-FrostArrival([IntPtr]$Window, [int]$Seed) {
    [void](Wait-Scene { (Read-Scene $Window 33) -gt 0 } "Frost seed $Seed did not appear." 20000)
    Assert-Scene ((Read-Scene $Window 31) -le 100) "Seed $Seed appeared with over 1% coverage."
    Save-Scene $Window "frost-seed-$Seed-first"
    Wait-FrostTime $Window 5500
    Assert-Scene ((Read-Scene $Window 28) -eq 1) "Seed $Seed generated multiple full maps."
    $coverage = (Read-Scene $Window 19)/100
    Assert-Scene ($coverage -ge 55 -and $coverage -le 80) "Seed $Seed is outside ordinary coverage tolerance."
    Write-Host "Frost seed $Seed ordinary: map $((Read-Scene $Window 22))x$((Read-Scene $Window 23)); first $((Read-Scene $Window 33)) ms/$((Read-Scene $Window 31)/100)%; max growth $((Read-Scene $Window 32)/100) pp; peak $coverage%; preparation $((Read-Scene $Window 20)) ms; estimate $((Read-Scene $Window 37)) ms; full maps $((Read-Scene $Window 28))."
    Save-Scene $Window "frost-seed-$Seed-5500"
}
function Test-FrostResizeReturn([IntPtr]$Dialog, [IntPtr]$Window, [string]$Phase, [switch]$SlowSoftwareRenderer) {
    $adoptions = Read-Scene $Window 35
    $discarded = Read-Scene $Window 34
    $mapWidth = Read-Scene $Window 22
    $mapHeight = Read-Scene $Window 23
    # Keep the intermediate worker pending while the caller samples the
    # software-rendered viewport and resizes back to the original dimensions.
    $delay = if ($SlowSoftwareRenderer) { 12000 } else { 2000 }
    Set-FrostDelay $Window $delay
    $trace = [ordered]@{
        delay=$delay; before=[ordered]@{ Adoptions=$adoptions; Discarded=$discarded; MapWidth=$mapWidth; MapHeight=$mapHeight }
        pending=$null; after=$null
    }
    if ($script:aboutDiagnostic) {
        if (!$script:aboutDiagnostic.frostResizeReturn) { $script:aboutDiagnostic.frostResizeReturn = [ordered]@{} }
        $script:aboutDiagnostic.frostResizeReturn[$Phase] = $trace
    }
    Set-FrostViewport $Dialog $Window 1600 900
    [void](Wait-Scene { (Read-Scene $Window 38) -eq 1 } "Intermediate resize did not start during $Phase.")
    $pending = [ordered]@{ Pending=(Read-Scene $Window 38); Adoptions=(Read-Scene $Window 35); Uncovered=(Read-Scene $Window 36); Time=(Read-Scene $Window 16) }
    $trace.pending = $pending
    Assert-Scene ($pending.Pending -eq 1 -and $pending.Adoptions -eq $adoptions -and
        $pending.Uncovered -eq 0) "Pending map did not cover viewport during $Phase."
    Write-Host "Frost resize $Phase pending: $($pending | ConvertTo-Json -Compress)."
    Save-Scene $Window "frost-$Phase-wide-pending"
    Set-FrostViewport $Dialog $Window 1200 900
    [void](Wait-Scene { (Read-Scene $Window 34) -gt $discarded } "Intermediate resize was not discarded during $Phase.")
    $after = [ordered]@{ Adoptions=(Read-Scene $Window 35); MapWidth=(Read-Scene $Window 22); MapHeight=(Read-Scene $Window 23); Uncovered=(Read-Scene $Window 36); Discarded=(Read-Scene $Window 34) }
    $trace.after = $after
    Assert-Scene ($after.Adoptions -eq $adoptions -and $after.MapWidth -eq $mapWidth -and
        $after.MapHeight -eq $mapHeight -and $after.Uncovered -eq 0) "Intermediate map replaced the correct texture during $Phase."
    Save-Scene $Window "frost-$Phase-returned"
    Write-Host "Frost resize $Phase 1200 -> 1600 -> 1200: map ${mapWidth}x${mapHeight}, adoptions $adoptions, discarded $($after.Discarded), uncovered 0."
    Set-FrostDelay $Window 0
}
function Wait-FrostTime([IntPtr]$Window, [int]$TargetMilliseconds) {
    [void](Wait-Scene { (Read-Scene $Window 16) -ge $TargetMilliseconds } "Frost did not reach $TargetMilliseconds ms." 20000)
}
function Read-FrostWorkSample([IntPtr]$Window) {
    [ordered]@{
        timeBefore=(Read-Scene $Window 16)
        alpha=(Read-Scene $Window 29)
        uploads=(Read-Scene $Window 30)
        timeAfter=(Read-Scene $Window 16)
    }
}
function Wait-FrostPeakFrame([IntPtr]$Window) {
    Wait-FrostTime $Window 5500
    # The scene clock can reach the peak while that frame is still rendering.
    $frame = Read-Scene $Window 1
    [void](Wait-Scene { (Read-Scene $Window 1) -gt $frame } 'Frost peak did not present a complete frame.')
}
function Wait-FrostClear([IntPtr]$Window, [switch]$HoldThaw) {
    if ($HoldThaw) { [void][AboutSceneWindow]::Send($Window, 0x8103, 39, 7600) }
    [void](Wait-Scene { (Read-Scene $Window 12) -eq 0 } 'Snow speed did not return to normal.' 20000)
    $frostPresent = (Read-Scene $Window 14) -eq 1
    if ($HoldThaw -and $script:aboutDiagnostic) {
        $script:aboutDiagnostic.frostAtStormEnd = [ordered]@{ time=(Read-Scene $Window 16); present=$frostPresent }
    }
    Assert-Scene $frostPresent 'Frost vanished with the storm.'
    if ($HoldThaw) { [void][AboutSceneWindow]::Send($Window, 0x8103, 39, 0) }
    [void](Wait-Scene { (Read-Scene $Window 13) -eq 0 } 'Snow deposits did not disappear.' 12000)
    Wait-FrostTime $Window 10000
    Assert-Scene ((Read-Scene $Window 14) -eq 0) 'Frost did not finish thawing.'
    Assert-Scene ((Read-Scene $Window 16) -eq 10000) 'The frost cycle did not reach its end.'
}
function Send-Key([IntPtr]$Window, [int]$Key, [int]$Times = 1) {
    for ($i = 0; $i -lt $Times; ++$i) { [void][AboutSceneWindow]::Send($Window, 0x0100, $Key, 1) }
}
function Double-ClickScene([IntPtr]$Window) {
    [void][AboutSceneWindow]::Send($Window, 0x0203, 1, [AboutSceneWindow]::XY(8, 8))
}
function Click-ScenePoint([IntPtr]$Banner, [double]$X, [double]$Y, [int]$Expected) {
    $rect = [AboutSceneWindow]::ScreenClient($Banner)
    $width = $rect.Right - $rect.Left
    $height = $rect.Bottom - $rect.Top
    $pointX = [int]($width/2 + $height*$X)
    $pointY = [int]($height*$Y)
    $position = [AboutSceneWindow]::XY($pointX, $pointY)
    if ($script:aboutDiagnostic) {
        $script:aboutDiagnostic.lastPick = [ordered]@{
            expected=$Expected; actual=$null; x=$pointX; y=$pointY
            width=$width; height=$height; renderWidth=(Read-Scene $Banner 24); renderHeight=(Read-Scene $Banner 25)
            exposed=[AboutSceneWindow]::IsScenePointExposed($Banner, $pointX, $pointY)
        }
    }
    [void][AboutSceneWindow]::Send($Banner, 0x0201, 1, $position)
    [void][AboutSceneWindow]::Send($Banner, 0x0202, 0, $position)
    Assert-Scene ((Read-Scene $Banner 5) -eq 1) 'A single click did not start its timer.'
    [void](Wait-Scene { (Read-Scene $Banner 5) -eq 0 } 'A single click did not reach its timer.')
    $frames = Read-Scene $Banner 1
    [void](Wait-Scene { (Read-Scene $Banner 1) -gt $frames } 'A single click did not reach a presented frame.')
    $picked = Read-Scene $Banner 4
    if ($script:aboutDiagnostic) { $script:aboutDiagnostic.lastPick.actual = $picked }
    Assert-Scene ($picked -eq $Expected) "Expected object $Expected at ($X, $Y), got $picked."
}
function Test-WinterObjectClicks([IntPtr]$Banner) {
    $giftTargets = if ($hasCharacter) { @(
        @{ object = 4; x = 0.015; y = 0.73 },
        @{ object = 4; x = 0.094; y = 0.735 }
    ) } else { @(
        @{ object = 4; x = -0.245; y = 0.65 },
        @{ object = 4; x = -0.137; y = 0.67 },
        @{ object = 4; x = -0.068; y = 0.68 }
    ) }
    foreach ($target in (@(
        @{ object = 1; x = $(if ($hasCharacter) { -0.268 } else { -0.166 }); y = 0.49 },
        @{ object = 2; x = 0.185; y = 0.49 },
        @{ object = 3; x = 0.171; y = 0.59 }
    ) + $giftTargets + @{ object = 5; x = $(if ($hasCharacter) { -0.266 } else { -0.192 }); y = 0.253 })) {
        Click-ScenePoint $Banner $target.x $target.y $target.object
        if ($target.object -eq 3 -and $CaptureOpenGL) {
            $capture = if ((Read-Scene $Banner 6) -eq 1) { 'winter-book-turn-software' } else { 'winter-book-turn' }
            for ($frame = 1; $frame -le 5; ++$frame) {
                Start-Sleep -Milliseconds 90
                Save-Scene $Banner "$capture-$frame"
            }
        }
    }
    [void](Wait-Scene { (Read-Scene $Banner 3) -eq 1 } 'Click on the star did not show the greeting.' 15000)
}
function Move-SceneCamera([IntPtr]$Window, [int]$X, [int]$Y, [int]$Wheel) {
    Send-Key $Window 0x24
    [void][AboutSceneWindow]::Send($Window, 0x0204, 2, [AboutSceneWindow]::XY(230, 170))
    [void][AboutSceneWindow]::Send($Window, 0x0200, 2, [AboutSceneWindow]::XY((230 + $X), (170 + $Y)))
    [void][AboutSceneWindow]::Send($Window, 0x0205, 0, [AboutSceneWindow]::XY((230 + $X), (170 + $Y)))
    [void][AboutSceneWindow]::Send($Window, 0x020A, ($Wheel*120 -shl 16))
    Start-Sleep -Milliseconds 360
}
function Save-Scene([IntPtr]$Window, [string]$Name) {
    if (-not $Evidence) { return }
    if ($CaptureOpenGL) {
        if ([AboutSceneWindow]::GetDlgItem($Window, 1062) -ne [IntPtr]::Zero -or
            $Name.StartsWith('fallback-')) { return }
        ++$script:captureNumber
        $frame = Join-Path $Evidence ('frame-{0:000}.ppm' -f $script:captureNumber)
        [void][AboutSceneWindow]::Send($Window, 0x8103, 9, $script:captureNumber)
        Assert-Scene (Test-Path -LiteralPath $frame) "OpenGL capture missing for $Name."
        Move-Item -LiteralPath $frame -Destination (Join-Path $Evidence "$Name.ppm") -Force
        return
    }
    $rect = [AboutSceneWindow]::ScreenClient($Window)
    $root = [AboutSceneWindow]::GetAncestor($Window, 2)
    $raised = -not [AboutSceneWindow]::IsExposed($Window, $rect)
    try {
        if ($raised) {
            [void][AboutSceneWindow]::SetWindowPos($root, [IntPtr](-1), 0, 0, 0, 0, 0x13)
            [void](Wait-Scene { [AboutSceneWindow]::IsExposed($Window, $rect) } "Scene is occluded during $Name." 2500)
            Start-Sleep -Milliseconds 80
        }
        $bitmap = [Drawing.Bitmap]::new($rect.Right - $rect.Left, $rect.Bottom - $rect.Top)
        try {
            $graphics = [Drawing.Graphics]::FromImage($bitmap)
            try { $graphics.CopyFromScreen($rect.Left, $rect.Top, 0, 0, $bitmap.Size) }
            finally { $graphics.Dispose() }
            Assert-Scene ([AboutSceneWindow]::IsExposed($Window, $rect)) "Scene was covered during $Name."
            $bitmap.Save((Join-Path $Evidence "$Name.png"), [Drawing.Imaging.ImageFormat]::Png)
            if ($Name -eq 'winter-front') {
                # The expanded winter backdrop should reach the far edge of the banner.
                $matching = 0
                foreach ($inset in 6, 12, 18, 24, 30) {
                    $top = $bitmap.GetPixel($bitmap.Width - $inset, 6)
                    $bottom = $bitmap.GetPixel($bitmap.Width - $inset, $bitmap.Height - 7)
                    if (($top.B - $top.R) -gt 12 -and ($bottom.B - $bottom.R) -gt 12 -and
                        ($bottom.B - $top.B) -gt 25) { ++$matching }
                }
                Assert-Scene ($matching -ge 3) 'Expanded winter scene did not paint its right edge.'
            }
        } finally { $bitmap.Dispose() }
    } finally {
        if ($raised) { [void][AboutSceneWindow]::SetWindowPos($root, [IntPtr](-2), 0, 0, 0, 0, 0x13) }
    }
}
function Measure-Scene($Process, [IntPtr]$Window, [string]$Mode) {
    $Process.Refresh()
    $cpuStart = $Process.TotalProcessorTime.TotalSeconds
    $frames = Read-Scene $Window 1
    $timer = [Diagnostics.Stopwatch]::StartNew()
    $gpu = $null
    try {
        $engine = Get-CimInstance Win32_PerfFormattedData_GPUPerformanceCounters_GPUEngine -Filter "Name LIKE 'pid_$($Process.Id)_%'" |
            Where-Object Name -Match 'engtype_3D'
        if ($engine) { $gpu = ($engine | Measure-Object -Property UtilizationPercentage -Maximum).Maximum }
    } catch { }
    if ($timer.ElapsedMilliseconds -lt 2500) { Start-Sleep -Milliseconds (2500 - $timer.ElapsedMilliseconds) }
    $elapsed = $timer.Elapsed.TotalSeconds
    $Process.Refresh()
    return [ordered]@{
        mode = $Mode
        framesPerSecond = [Math]::Round(((Read-Scene $Window 1) - $frames) / $elapsed, 2)
        cpuPercentOfOneLogicalProcessor = [Math]::Round(100*($Process.TotalProcessorTime.TotalSeconds - $cpuStart)/$elapsed, 2)
        privateBytes = $Process.PrivateMemorySize64
        workingSetBytes = $Process.WorkingSet64
        gpu3dPeakEnginePercent = $gpu
        timerMs = Read-Scene $Window 2
        canvas = [AboutSceneWindow]::ScreenClient($Window)
    }
}

$repo = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
if ($CaptureOpenGL -or $MeasureQuick) { Assert-Scene $Evidence 'Set a local evidence directory.' }
$script:captureNumber = 0
if ($Evidence) {
    $Evidence = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Evidence)
    $localOutput = (Join-Path $repo 'out') + [IO.Path]::DirectorySeparatorChar
    Assert-Scene ($Evidence.StartsWith($localOutput, [StringComparison]::OrdinalIgnoreCase)) 'Use the local out directory for visual test evidence.'
    Assert-Scene ($env:GITHUB_ACTIONS -ne 'true') 'Visual test evidence is disabled in CI.'
}
$privateOutput = if ($env:GITHUB_ACTIONS -eq 'true') { $env:RUNNER_TEMP } else { Join-Path $repo 'out/tests' }
Assert-Scene (![string]::IsNullOrWhiteSpace($privateOutput)) 'Private runtime output directory is unavailable.'
$isolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'about-scenes' -AbandonedRuntimeSweepDone
$env:FBE_RUNTIME_FAILURE_ARTIFACTS = Join-Path $privateOutput 'about-scenes-private'
    if ($Evidence) {
        $Evidence = [IO.Path]::GetFullPath($Evidence)
        New-Item -ItemType Directory -Force -Path $Evidence | Out-Null
        Add-Type -AssemblyName System.Drawing.Common
    }
    $seed = New-IsolatedFbeSettingsSeed $isolation
    $settings = [IO.File]::ReadAllText($seed).Replace('<Settings ID="0">',
        ('<Settings ID="0"><ViewDocumentTree>false</ViewDocumentTree><IntefaceLangID>' + 0xFBE002 + '</IntefaceLangID>'))
    [IO.File]::WriteAllText($seed, $settings)
    $process = Start-SceneEditor $isolation.Exe '2026-11-30' ''
    Set-AboutDiagnosticStage 'first-editor-started' $process
    $frame = Wait-EditorFrame $process
    $documentCaption = if ($FullEditor) { [AboutSceneWindow]::Caption($frame) } else { '' }
    $fixture = Join-Path $PSScriptRoot 'fb2-validate-valid-smoke.fb2'
    $documentHash = if ($FullEditor) { (Get-FileHash -LiteralPath $fixture).Hash } else { '' }
    $about = Open-Scene $process $frame
    $banner = [AboutSceneWindow]::GetDlgItem($about, 1062)
    Set-AboutDiagnosticStage 'classic-open' $process
    $ok = [AboutSceneWindow]::GetDlgItem($about, 1)
    [void][AboutSceneWindow]::SetForegroundWindow($about)
    Assert-Scene ((Read-Scene $banner) -eq 1) 'Classic mode expected on November 30.'
    [void](Wait-Scene { (Read-Scene $banner 1) -gt 3 } 'Classic scene did not present.')
    $normalTitle = [AboutSceneWindow]::Caption($about)
    Start-Sleep -Milliseconds 1150
    Assert-Scene ($normalTitle -notmatch ' FPS$' -and [AboutSceneWindow]::Caption($about) -ceq $normalTitle) 'Normal About displayed FPS.'
    $initialAbout = [AboutSceneWindow]::ScreenClient($about)
    $initialBanner = [AboutSceneWindow]::ScreenClient($banner)
    $bannerRect = [AboutSceneWindow+Rect]::new()
    $textRect = [AboutSceneWindow+Rect]::new()
    Assert-Scene ([AboutSceneWindow]::GetWindowRect($banner, [ref]$bannerRect) -and
        [AboutSceneWindow]::GetWindowRect([AboutSceneWindow]::GetDlgItem($about, 1070), [ref]$textRect) -and
        $bannerRect.Bottom -eq $textRect.Bottom) 'The About scene and credits have different bottom edges.'
    Save-Scene $banner 'classic-normal'
    Save-Scene $about 'classic-about'
    Double-ClickScene $banner
    [void](Wait-Scene { -not [AboutSceneWindow]::IsWindowVisible($ok) } 'About controls stayed visible in expanded mode.')
    $expandedTitle = Wait-Scene {
        $caption = [AboutSceneWindow]::Caption($about)
        if ($caption -match ' — [1-9]\d* FPS$' -and ($caption -replace ' — \d+ FPS$', '') -ne $normalTitle) { $caption }
    } 'Expanded About lost the FPS suffix or its own title.'
    Write-Host "Expanded caption: $expandedTitle"
    [void][AboutSceneWindow]::SetWindowPos($about, [IntPtr]::Zero, 36, 36, 810, 605, 0x14)
    Start-Sleep -Milliseconds 250
    Save-Scene $banner 'classic-expanded'
    if ($Evidence -and !$Quick) { $reports.Add((Measure-Scene $process $banner 'classic-expanded')) }
    Send-Key $banner ([int][char]'W')
    Start-Sleep -Milliseconds 120
    Save-Scene $banner 'classic-wireframe'
    Send-Key $banner ([int][char]'W')
    Send-Key $banner ([int][char]'I')
    Start-Sleep -Milliseconds 650
    Save-Scene $banner 'classic-help'
    Send-Key $banner ([int][char]'I')
    foreach ($key in [char[]]'SRFGC') { Send-Key $banner ([int]$key); Send-Key $banner ([int]$key) }

    Send-Key $banner ([int][char]'N')
    Assert-Scene ((Read-Scene $banner) -eq 2) 'N did not open the winter scene.'
    Assert-Scene ((Read-Scene $banner 11) -eq 1) 'The turning page texture did not load.'
    $hasCharacter = (Read-Scene $banner 8) -eq 1
    $softwareRenderer = (Read-Scene $banner 6) -eq 1
    if ($script:aboutDiagnostic) { $script:aboutDiagnostic.renderer=if($softwareRenderer){'software'}else{'other'} }
    Set-AboutDiagnosticStage 'winter-open' $process
    Write-Host "Default OpenGL software renderer: $softwareRenderer"
    if ($Character) { Assert-Scene $hasCharacter 'The character resource did not load.' }
    if ($hasCharacter) {
        Send-Key $banner 0x20
    }
    [void](Wait-Scene { [AboutSceneWindow]::Caption($about) -match ' — [1-9]\d* FPS$' } 'Expanded winter did not show measured FPS.')
    [void][AboutSceneWindow]::Send($banner, 0x0201, 1, [AboutSceneWindow]::XY(35, 40))
    [void][AboutSceneWindow]::Send($banner, 0x0200, 0x000D, [AboutSceneWindow]::XY(-30, 75))
    [void][AboutSceneWindow]::Send($banner, 0x0202, 0, [AboutSceneWindow]::XY(-30, 75))
    Assert-Scene ((Read-Scene $banner 5) -eq 0) 'A drag with modifiers queued a click.'
    Send-Key $banner 0x24
    Start-Sleep -Milliseconds 500
    Save-Scene $banner 'winter-front'
    if ($Evidence -and (!$Quick -or $MeasureQuick)) { $reports.Add((Measure-Scene $process $banner 'winter-expanded')) }
    Send-Key $banner ([int][char]'I')
    Start-Sleep -Milliseconds 550
    Save-Scene $banner 'winter-help'
    Send-Key $banner ([int][char]'I')
    if ($Evidence) { Start-Sleep -Milliseconds 550 }
    foreach ($view in @(@('winter-side', 45), @('winter-back', 45))) {
        Send-Key $banner 0x27 $view[1]
        Start-Sleep -Milliseconds 100
        Save-Scene $banner $view[0]
        if ($view[0] -eq 'winter-side' -and !$hasCharacter) { Click-ScenePoint $banner -0.181 0.578 3 }
    }
    # From behind, the book projects onto the snowman. Only the latter is visible.
    Click-ScenePoint $banner -0.162 0.459 2
    Click-ScenePoint $banner $(if ($hasCharacter) { 0.266 } else { 0.197 }) 0.493 1
    Send-Key $banner 0x26 18
    Start-Sleep -Milliseconds 100
    Save-Scene $banner 'winter-top-angle'
    if ($Evidence) {
        Move-SceneCamera $banner 155 56 6
        Save-Scene $banner 'winter-tree-close'
        Move-SceneCamera $banner -155 -10 6
        Save-Scene $banner 'winter-snowman-book-close'
        Move-SceneCamera $banner 28 -21 5
        Save-Scene $banner 'winter-logo-gifts-close'
        if ($hasCharacter) {
            Move-SceneCamera $banner 80 46 8
            Send-Key $banner 0x28 7
            Save-Scene $banner 'character-close'
            Send-Key $banner 0x27 45
            Save-Scene $banner 'character-side-close'
            Send-Key $banner 0x27 45
            Save-Scene $banner 'character-back-close'
            Send-Key $banner 0x27 45
            Save-Scene $banner 'character-other-side-close'
            Move-SceneCamera $banner 117 67 8
            Send-Key $banner 0x28 7
            Save-Scene $banner 'character-staff-close'
        }
    }
    Move-SceneCamera $banner 160 -90 24
    Send-Key $banner 0x28 20
    for ($turn = 0; $turn -lt 4; ++$turn) {
        $beforeTurn = Read-Scene $banner 1
        Send-Key $banner 0x27 45
        [void](Wait-Scene { (Read-Scene $banner 1) -gt $beforeTurn } 'Close orbit did not present.')
    }
    if (!$hasCharacter) { Click-ScenePoint $banner 0.105 0.58 4 }
    Save-Scene $banner 'winter-low-close'
    Send-Key $banner 0x24
    Send-Key $banner ([int][char]'H')
    Send-Key $banner ([int][char]'H')
    if ($Evidence -and -not $SkipAnimationCapture) {
        for ($capture = 0; $capture -lt 90; ++$capture) {
            Send-Key $banner 0x27 2
            Start-Sleep -Milliseconds 55
            Save-Scene $banner ('orbit-{0:000}' -f $capture)
        }
        Send-Key $banner 0x24
    }

    Start-Sleep -Milliseconds 100
    Save-Scene $banner 'winter-before-click'
    Click-ScenePoint $banner 0 0.08 0
    if ($hasCharacter) {
        $holdHostedFrostPeak = $softwareRenderer -and $Quick -and !$Evidence -and $env:GITHUB_ACTIONS -eq 'true' -and $env:RUNNER_ENVIRONMENT -eq 'github-hosted'
        Set-FrostViewport $about $banner 1200 900
        Set-FrostSeed $banner 43 -Variable
        Set-FrostDelay $banner 3000
        if ($holdHostedFrostPeak) { [void][AboutSceneWindow]::Send($banner, 0x8103, 39, 5600) }
        Save-Scene $banner 'frost-cycle-0000'
        Click-ScenePoint $banner -0.118 0.500 6
        Assert-Scene ((Read-Scene $banner 10) -eq 1) 'Click on the character did not light the staff.'
        Assert-Scene ((Read-Scene $banner 12) -eq 1) 'Click on the character did not speed up the snow.'
        [void](Wait-Scene { (Read-Scene $banner 13) -eq 1 } 'Snow did not settle on the screen.')
        Wait-FrostTime $banner 2000
        Save-Scene $banner 'frost-cycle-2000'
        Write-Host "Frost growth coverage: $((Read-Scene $banner 19)/100)% at 2 s; preparation $((Read-Scene $banner 20)) ms."
        [void](Wait-Scene { (Read-Scene $banner 10) -eq 0 } 'The staff glow did not fade.' 12000)
        $glowEndedAt = Read-Scene $banner 16
        Write-Host "Staff glow ended at $glowEndedAt ms of scene animation."
        Assert-Scene ((Read-Scene $banner 12) -eq 1) 'The storm ended with the staff glow.'
        Test-FrostArrival $banner 43
        Wait-FrostPeakFrame $banner
        $firstPeak = Read-FrostWorkSample $banner
        if ($script:aboutDiagnostic) { $script:aboutDiagnostic.frostFirstPeak = [ordered]@{ clockHeld=$holdHostedFrostPeak; before=$firstPeak; after=$null } }
        if ($holdHostedFrostPeak) { [void][AboutSceneWindow]::Send($banner, 0x8103, 39, 5900) }
        Wait-FrostTime $banner 5800
        $firstPeakAfter = Read-FrostWorkSample $banner
        if ($script:aboutDiagnostic) { $script:aboutDiagnostic.frostFirstPeak.after = $firstPeakAfter }
        Assert-Scene ($firstPeak.timeBefore -ge 5500 -and $firstPeak.timeAfter -lt 5800 -and $firstPeakAfter.timeBefore -ge 5800 -and $firstPeakAfter.timeAfter -lt 7000) 'Frost samples did not cover the expected part of the initial plateau.'
        Assert-Scene ($firstPeakAfter.alpha -eq $firstPeak.alpha -and $firstPeakAfter.uploads -eq $firstPeak.uploads) 'Peak repeated alpha or texture work.'
        if ($holdHostedFrostPeak) { [void][AboutSceneWindow]::Send($banner, 0x8103, 39, 0) }
        Write-Host 'Frost peak: 0 extra alpha passes, 0 extra uploads.'
        $beforeResize = Read-FrostResizeState $banner
        Set-FrostDelay $banner 600
        Set-FrostViewport $about $banner 1224 900
        $pendingResize = Read-FrostResizeState $banner
        Assert-Scene ($pendingResize.Adoptions -eq $beforeResize.Adoptions -and $pendingResize.Uncovered -eq 0) "Small pending resize exposed a strip or replaced the map too early. Before: $($beforeResize | ConvertTo-Json -Compress). Pending: $($pendingResize | ConvertTo-Json -Compress)."
        Save-Scene $banner 'frost-small-resize-pending'
        try {
            [void](Wait-Scene { (Read-Scene $banner 35) -gt $beforeResize.Adoptions } 'Small resize did not adopt its map.')
        } catch {
            Assert-FrostResizeResult $beforeResize (Read-FrostResizeState $banner) 1224 900
            throw
        }
        Assert-FrostResizeResult $beforeResize (Read-FrostResizeState $banner) 1224 900
        Save-Scene $banner 'frost-small-resize-adopted'
        Set-FrostDelay $banner 0
        [void](Wait-Scene { (Read-Scene $banner 12) -eq 0 } 'The storm did not finish.' 20000)
        $stormEndedAt = Read-Scene $banner 16
        Write-Host "Storm ended at $stormEndedAt ms of scene animation."
        Assert-Scene ((Read-Scene $banner 14) -eq 1) 'Frost vanished with the storm.'
        Wait-FrostTime $banner 8500
        Save-Scene $banner 'frost-cycle-8500'
        Write-Host "Frost thaw coverage: $((Read-Scene $banner 19)/100)% at 8.5 s."
        Wait-FrostTime $banner 10000
        Assert-Scene ((Read-Scene $banner 14) -eq 0) 'The glass did not clear.'
        Assert-Scene ((Read-Scene $banner 13) -eq 0) 'Snow deposits did not clear.'
        Write-Host "Glass clear at $(Read-Scene $banner 16) ms of scene animation."
        $clearedAt = Read-Scene $banner 18
        [void](Wait-Scene { (Read-Scene $banner 18) -ge ($clearedAt + 200) } 'The clean glass did not present for 0.2 s.' 12000)
        Save-Scene $banner 'frost-cycle-10200'
        Set-FrostViewport $about $banner 1200 900
        Set-FrostSeed $banner 54 -Variable
        Set-FrostDelay $banner 1500
        if ($holdHostedFrostPeak) { [void][AboutSceneWindow]::Send($banner, 0x8103, 39, 5600) }
        Send-Key $banner 0x24
        Click-ScenePoint $banner -0.175 0.400 7
        Assert-Scene ((Read-Scene $banner 10) -eq 1) 'Click on the staff did not light it.'
        Assert-Scene ((Read-Scene $banner 12) -eq 1) 'Click on the staff did not speed up the snow.'
        Start-Sleep -Milliseconds 450
        Save-Scene $banner 'character-staff-active'
        if ($Evidence -and $CaptureOpenGL -and !$SkipAnimationCapture) {
            for ($capture = 1; $capture -le 12; ++$capture) {
                Start-Sleep -Milliseconds 65
                Save-Scene $banner ('character-magic-{0:00}' -f $capture)
                if ($capture -eq 8) {
                    Move-SceneCamera $banner 0 0 -6
                    Assert-Scene ((Read-Scene $banner 12) -eq 1) 'The storm ended before the zoomed-out capture.'
                    Save-Scene $banner 'snow-zoomed-out-storm'
                }
            }
        }
        [void](Wait-Scene { (Read-Scene $banner 10) -eq 0 } 'The staff glow did not fade after a direct click.' 12000)
        Assert-Scene ((Read-Scene $banner 12) -eq 1) 'The storm ended with the direct staff glow.'
        Test-FrostArrival $banner 54
        if ($holdHostedFrostPeak) { Wait-FrostPeakFrame $banner }
        Test-FrostResizeReturn $about $banner 'peak' -SlowSoftwareRenderer:$holdHostedFrostPeak
        Wait-FrostClear $banner -HoldThaw:$holdHostedFrostPeak
        if ($Evidence -and $CaptureOpenGL) {
            Save-Scene $banner 'snow-zoomed-out-normal'
            Send-Key $banner 0x24
            Start-Sleep -Milliseconds 250
        }
        Click-ScenePoint $banner -0.053 0.593 8
        Assert-Scene ((Read-Scene $banner 10) -eq 0) 'Click on the sack lit the staff.'
        Assert-Scene ((Read-Scene $banner 12) -eq 0) 'Click on the sack triggered a storm.'
        Set-FrostSeed $banner 98
        Set-FrostDelay $banner 0
        if ($holdHostedFrostPeak) { [void][AboutSceneWindow]::Send($banner, 0x8103, 39, 5600) }
        Send-Key $banner 0x24
        Click-ScenePoint $banner -0.118 0.500 6
        Wait-FrostTime $banner 2000
        Click-ScenePoint $banner -0.175 0.400 7
        Assert-Scene ((Read-Scene $banner 16) -ge 2000) 'A repeated click reset the active storm.'
        Wait-FrostPeakFrame $banner
        Save-Scene $banner 'frost-seed-98-5500'
        $steadyFrost = Read-FrostWorkSample $banner
        if ($script:aboutDiagnostic) { $script:aboutDiagnostic.frostPeak = [ordered]@{ clockHeld=$holdHostedFrostPeak; beforeCamera=$steadyFrost; afterCamera=$null } }
        $peakCoverage = (Read-Scene $banner 19)/100
        Assert-Scene ($peakCoverage -gt 40 -and $peakCoverage -lt 90) 'Frost coverage is outside the viewport tolerance.'
        Write-Host "Frost seed 98: $peakCoverage% at peak, extent $((Read-Scene $banner 21)/100), preparation $((Read-Scene $banner 20)) ms."
        Click-ScenePoint $banner -0.053 0.593 8
        Assert-Scene ((Read-Scene $banner 16) -ge 5500 -and (Read-Scene $banner 17) -eq 98) 'Picking through frost reset the pattern.'
        Move-SceneCamera $banner 18 10 -2
        Assert-Scene ((Read-Scene $banner 14) -eq 1 -and (Read-Scene $banner 17) -eq 98) 'Camera movement changed the frost.'
        Save-Scene $banner 'frost-camera-moved'
        if ($holdHostedFrostPeak) { [void][AboutSceneWindow]::Send($banner, 0x8103, 39, 6900) }
        Wait-FrostTime $banner 6850
        $frostAfterCamera = Read-FrostWorkSample $banner
        if ($script:aboutDiagnostic) { $script:aboutDiagnostic.frostPeak.afterCamera = $frostAfterCamera }
        Assert-Scene ($steadyFrost.timeBefore -ge 5500 -and $frostAfterCamera.timeBefore -ge 6850 -and $frostAfterCamera.timeAfter -lt 7000) 'Frost samples did not cover the expected part of the plateau.'
        Assert-Scene ($frostAfterCamera.alpha -eq $steadyFrost.alpha -and $frostAfterCamera.uploads -eq $steadyFrost.uploads) 'Stable peak repeated work during camera movement.'
        if ($holdHostedFrostPeak) { [void][AboutSceneWindow]::Send($banner, 0x8103, 39, 8750) }
        Write-Host 'Frost steady peak through 6.85 s and camera movement: 0 extra alpha passes and uploads.'
        Wait-FrostTime $banner 7600
        Assert-Scene ((Read-Scene $banner 29) -gt $steadyFrost.alpha -and (Read-Scene $banner 30) -gt $steadyFrost.uploads) 'Thaw did not resume alpha and texture work.'
        Test-FrostResizeReturn $about $banner 'thaw' -SlowSoftwareRenderer:$holdHostedFrostPeak
        Wait-FrostTime $banner 8500
        if ($script:aboutDiagnostic) {
            $script:aboutDiagnostic.frostRestart = [ordered]@{
                before=[ordered]@{ time=(Read-Scene $banner 16); present=((Read-Scene $banner 14) -eq 1); seed=(Read-Scene $banner 17) }
                after=$null
            }
        }
        Set-FrostSeed $banner 999
        Send-Key $banner 0x24
        Click-ScenePoint $banner -0.118 0.500 6
        if ($holdHostedFrostPeak) { [void][AboutSceneWindow]::Send($banner, 0x8103, 39, 0) }
        if ($script:aboutDiagnostic) {
            $script:aboutDiagnostic.frostRestart.after = [ordered]@{
                time=(Read-Scene $banner 16); present=((Read-Scene $banner 14) -eq 1); seed=(Read-Scene $banner 17)
            }
        }
        Assert-Scene ((Read-Scene $banner 12) -eq 1) 'Thawing could not restart the storm.'
        Assert-Scene ((Read-Scene $banner 14) -eq 1) 'Restart removed the remaining frost.'
        Assert-Scene ((Read-Scene $banner 17) -eq 98) 'Restart generated a different pattern.'
        Save-Scene $banner 'frost-resumed-98'
        $resumeCoverage = Read-Scene $banner 19
        $resumeAdoptions = Read-Scene $banner 35
        Set-FrostDelay $banner 600
        Set-FrostViewport $about $banner 1224 900
        [void](Wait-Scene { (Read-Scene $banner 35) -gt $resumeAdoptions } 'Resumed frost did not adopt the resized map.')
        Assert-Scene ((Read-Scene $banner 17) -eq 98 -and (Read-Scene $banner 36) -eq 0 -and
            (Read-Scene $banner 19) -ge ($resumeCoverage - 500)) 'Resize removed the residual ice of the resumed pattern.'
        Save-Scene $banner 'frost-resumed-resized'
        Set-FrostDelay $banner 2000
        Set-FrostViewport $about $banner 1600 900
        [void](Wait-Scene { (Read-Scene $banner 38) -eq 1 } 'Resize worker did not start before H.')
        Send-Key $banner 0x48
        Assert-Scene ((Read-Scene $banner 12) -eq 0 -and (Read-Scene $banner 13) -eq 0 -and (Read-Scene $banner 14) -eq 0) 'H did not immediately clear the glass.'
        Set-FrostViewport $about $banner 1200 900
        Click-ScenePoint $banner -0.175 0.400 7
        Assert-Scene ((Read-Scene $banner 10) -eq 1 -and (Read-Scene $banner 12) -eq 0) 'Click with snow disabled did not preserve glow-only behavior.'
        Send-Key $banner 0x48
        Set-FrostSeed $banner 0
        Click-ScenePoint $banner -0.118 0.500 6
        $automaticSeed = Read-Scene $banner 17
        [void](Wait-Scene { (Read-Scene $banner 38) -eq 1 } 'Worker did not start before switching scenes.')
        Send-Key $banner 0x4e 2
        Set-FrostDelay $banner 0
        $resetClock = Read-Scene $banner 18
        [void](Wait-Scene { (Read-Scene $banner 18) -ge ($resetClock + 2100) } 'Reset scene did not present.')
        Assert-Scene ((Read-Scene $banner) -eq 2 -and (Read-Scene $banner 14) -eq 0 -and (Read-Scene $banner 12) -eq 0) 'Return through N did not reset the storm.'
        Set-FrostSeed $banner 43 -Variable
        Set-FrostDelay $banner 4000
        Click-ScenePoint $banner -0.118 0.500 6
        Wait-FrostTime $banner 4300
        Assert-Scene ((Read-Scene $banner 12) -eq 1 -and (Read-Scene $banner 14) -eq 0 -and
            (Read-Scene $banner 35) -eq 0 -and (Read-Scene $banner 38) -eq 0) 'Excessively late map appeared or interrupted the storm.'
        Write-Host 'Frost excessively late map: layer skipped, storm still active.'
        Send-Key $banner 0x48 2
        Set-FrostDelay $banner 0
        Set-FrostSeed $banner 0
        Send-Key $banner 0x20
        Send-Key $banner 0x24
        [void][AboutSceneWindow]::SetWindowPos($about, [IntPtr]::Zero, 36, 36, 810, 605, 0x14)
    }
    Test-WinterObjectClicks $banner
    Save-Scene $banner 'winter-greeting'
    if ($Evidence -and -not $SkipAnimationCapture) {
        for ($capture = 0; $capture -lt 48; ++$capture) {
            Save-Scene $banner ('show-{0:000}' -f $capture)
            Start-Sleep -Milliseconds 95
        }
    }
    [void][AboutSceneWindow]::ShowWindow($about, 3)
    Assert-Scene ([AboutSceneWindow]::IsZoomed($about)) 'Expanded About did not maximize.'
    [void][AboutSceneWindow]::ShowWindow($about, 6)
    Assert-Scene ([AboutSceneWindow]::IsIconic($about)) 'Expanded About did not minimize.'
    [void](Wait-Scene { [AboutSceneWindow]::Caption($about) -notmatch ' FPS$' } 'Minimized About retained an obsolete FPS value.')
    $frames = Read-Scene $banner 1
    Start-Sleep -Milliseconds 180
    Assert-Scene ((Read-Scene $banner 1) -eq $frames) 'A minimized scene continued presenting.'
    [void][AboutSceneWindow]::ShowWindow($about, 9)
    [void](Wait-Scene { (Read-Scene $banner 1) -gt $frames } 'Scene did not resume after restore.')
    [void](Wait-Scene { [AboutSceneWindow]::Caption($about) -match ' — [1-9]\d* FPS$' } 'FPS did not resume after restore.')
    $blankPoint = [AboutSceneWindow]::XY(8, 8)
    [void][AboutSceneWindow]::Send($banner, 0x0201, 1, $blankPoint)
    [void][AboutSceneWindow]::Send($banner, 0x0202, 0, $blankPoint)
    Assert-Scene ((Read-Scene $banner 5) -eq 1) 'The first half of a double click did not start its timer.'
    Double-ClickScene $banner
    Assert-Scene ((Read-Scene $banner 5) -eq 0) 'A double click did not cancel its single click.'
    [void](Wait-Scene { [AboutSceneWindow]::IsWindowVisible($ok) } 'Original About controls did not return.')
    Start-Sleep -Milliseconds 140
    $restoredAbout = [AboutSceneWindow]::ScreenClient($about)
    $restoredBanner = [AboutSceneWindow]::ScreenClient($banner)
    Assert-Scene ($restoredAbout.Equals($initialAbout) -and $restoredBanner.Equals($initialBanner)) (
        'Restoring About changed its geometry. Dialog {0} → {1}. Banner {2} → {3}.' -f
        ($initialAbout | ConvertTo-Json -Compress), ($restoredAbout | ConvertTo-Json -Compress),
        ($initialBanner | ConvertTo-Json -Compress), ($restoredBanner | ConvertTo-Json -Compress))
    Save-Scene $banner 'winter-normal'
    Save-Scene $about 'winter-about'
    if ($CaptureOpenGL -and $hasCharacter) {
        Start-Sleep -Milliseconds 2400
        Save-Scene $banner 'winter-normal-clear'
    }
    if ($hasCharacter) {
        Send-Key $banner 0x4e 2
        Send-Key $banner 0x20
        Send-Key $banner 0x24
        Set-FrostSeed $banner 0
        $narrow = [Math]::Min(1.0, ($restoredBanner.Right - $restoredBanner.Left) / ($restoredBanner.Bottom - $restoredBanner.Top))
        Click-ScenePoint $banner (-0.118 * $narrow) 0.500 6
        Assert-Scene ((Read-Scene $banner 17) -ne $automaticSeed) 'A fresh cycle reused the automatic seed.'
        Wait-FrostTime $banner 5500
        Save-Scene $banner 'frost-normal-5500'
        Send-Key $banner 0x48
        Assert-Scene ((Read-Scene $banner 14) -eq 0) 'Normal About did not clear the frost.'
    }
    Assert-Scene ([AboutSceneWindow]::Caption($about) -ceq $normalTitle) 'About did not restore its exact original caption.'
    Send-Key $banner ([int][char]'N')
    Assert-Scene ((Read-Scene $banner) -eq 1) 'N did not return to classic.'
    Close-Scene $about
    Write-Host 'Classic and winter visual controls, star interaction and minimize/restore passed.'
    Set-AboutDiagnosticStage 'visual-complete' $process

    $resources = [Collections.Generic.List[object]]::new()
    $gdiBeforeWarmup = [AboutSceneWindow]::GetGuiResources($process.Handle, 0)
    if ($script:aboutDiagnostic) { $script:aboutDiagnostic.gdiBeforeWarmup=$gdiBeforeWarmup }
    # Font, WGL and the main editor can allocate lazy caches on early opens.
    # Record that initial change separately, then measure the requested cycles.
    $warmupCycles = if ($Quick) { 0 } else { 10 }
    if ($script:aboutDiagnostic) { $script:aboutDiagnostic.warmupCycles=$warmupCycles }
    Set-AboutDiagnosticStage 'lifecycle' $process
    for ($i = -$warmupCycles; $i -lt $Cycles; ++$i) {
        if ($script:aboutDiagnostic) { $script:aboutDiagnostic.cycle=$i; $script:aboutDiagnostic.warmup=$i -lt 0 }
        $about = Open-Scene $process $frame
        $banner = [AboutSceneWindow]::GetDlgItem($about, 1062)
        Assert-Scene ((Read-Scene $banner) -eq 1) "New About session did not reset the override ($i)."
        if ($i % 5 -eq 0) {
            Send-Key $banner ([int][char]'N')
            Assert-Scene ((Read-Scene $banner) -eq 2) "Winter failed at cycle $i."
            Double-ClickScene $banner
            [void](Wait-Scene { -not [AboutSceneWindow]::IsWindowVisible([AboutSceneWindow]::GetDlgItem($about, 1)) } 'Stress cycle did not expand.')
            Double-ClickScene $banner
        }
        Close-Scene $about
        [void][AboutSceneWindow]::Send($frame, 0)
        if ($i -ge 0 -and ($i % 10 -eq 0 -or $i -eq $Cycles - 1)) {
            $process.Refresh()
            $resources.Add([ordered]@{ cycle = $i + 1; gdi = [AboutSceneWindow]::GetGuiResources($process.Handle, 0);
                user = [AboutSceneWindow]::GetGuiResources($process.Handle, 1); handles = $process.HandleCount; private = $process.PrivateMemorySize64 })
            if ($script:aboutDiagnostic) {
                $sample=$resources[-1]
                $script:aboutDiagnostic.samples+=@{cycle=$sample.cycle; gdi=$sample.gdi; user=$sample.user; handles=$sample.handles}
                $script:aboutDiagnostic.gdi=$sample.gdi; $script:aboutDiagnostic.user=$sample.user; $script:aboutDiagnostic.handles=$sample.handles
                Save-AboutDiagnostic
            }
        }
    }
    $reports.Add([ordered]@{ mode = 'lifecycle'; warmupCycles = $warmupCycles; gdiBeforeWarmup = $gdiBeforeWarmup; samples = $resources })
    Write-Host "About lifecycle GDI before warmup: $gdiBeforeWarmup."
    Write-Host "About lifecycle GDI: $($resources[0].gdi) -> $($resources[-1].gdi), USER: $($resources[0].user) -> $($resources[-1].user)."
    Assert-Scene ($resources[-1].gdi -le $resources[0].gdi + 3) 'GDI objects grew after About stress cycles.'
    Assert-Scene ($resources[-1].user -le $resources[0].user + 3) 'USER objects grew after About stress cycles.'
    if ($FullEditor) {
        Assert-Scene ([AboutSceneWindow]::Caption($frame) -ceq $documentCaption) 'Document identity or dirty state changed after About.'
        Test-SourceUndoAroundAbout $process $frame
        $reports.Add([ordered]@{ mode = 'document-source-undo-redo'; passed = $true })
        Assert-Scene ((Get-FileHash -LiteralPath $fixture).Hash -eq $documentHash) 'About modified the book on disk.'
    }
    Write-Host "About lifecycle stress passed: $Cycles cycles."
    Set-AboutDiagnosticStage 'lifecycle-complete' $process
    Close-Scene $frame
    Assert-Scene ($process.WaitForExit(7000) -and $process.ExitCode -eq 0) 'FBE did not close cleanly.'
    $process.Dispose()
    $process = $null

    $cases = @(
        @{ date = '2024-12-01'; fail = ''; expected = 2 },
        @{ date = '2024-12-31'; fail = ''; expected = 2 },
        @{ date = '2025-01-01'; fail = ''; expected = 2 },
        @{ date = '2027-01-15'; fail = ''; expected = 1 },
        @{ date = '2026-12-01'; fail = 'context'; expected = 0 },
        @{ date = '2026-12-01'; fail = 'classic'; expected = 0 },
        @{ date = '2026-12-01'; fail = 'winter'; expected = 1 },
        @{ date = '2026-12-01'; fail = 'software'; expected = 2 },
        @{ date = '2026-12-01'; fail = 'front-copy'; expected = 2 },
        @{ date = '2026-12-01'; fail = ''; expected = 1; resource = 'corrupt' },
        @{ date = '2026-12-01'; fail = ''; expected = 1; resource = 'missing' },
        @{ date = '2026-12-01'; fail = ''; expected = 1; bundle = 'missing' },
        @{ date = '2026-12-01'; fail = ''; expected = 1; bundle = 'corrupt' },
        @{ date = '2026-12-20'; fail = ''; expected = 2; theme = 1 },
        @{ date = '2026-12-20'; fail = ''; expected = 2; theme = 2 }
    )
    if ($Quick) { $cases = @($cases | Where-Object { $_.fail -in 'context', 'software' -or $_.ContainsKey('bundle') }) }
    if ($hasCharacter) {
        $cases += @{ date = '2026-11-30'; fail = ''; expected = 2; resource = 'missing'; character = $true },
            @{ date = '2026-12-01'; fail = ''; expected = 2; resource = 'corrupt'; character = $true }
    }
    $resourceDll = Join-Path $isolation.Runtime 'Resources/easter_egg.dll'
    $resourceBackup = Join-Path $isolation.Root 'easter-egg-test-backup.dll'
    foreach ($case in $cases) {
        if ($script:aboutDiagnostic) {
            $script:aboutDiagnostic.resourceCase=@{date=$case.date; failure=$case.fail; resource=$case['resource']; bundle=$case['bundle']; character=[bool]$case['character']; theme=$case['theme']; expected=$case.expected}
            $script:aboutDiagnostic.cycle=$null; $script:aboutDiagnostic.warmup=$null
        }
        Set-AboutDiagnosticStage 'resource-case-start' $process
        $path = $isolation.Exe
        $changeResource = $case.ContainsKey('resource') -or $case.ContainsKey('bundle')
        if ($changeResource) { Move-Item -LiteralPath $resourceDll -Destination $resourceBackup }
        if ($case.ContainsKey('resource')) {
            Copy-Item -LiteralPath $resourceBackup -Destination $resourceDll
            $resourceId = if ($case.ContainsKey('character')) { 4905 } else { 4903 }
            [AboutSceneWindow]::ChangeModel($resourceDll, $resourceId, $case.resource -eq 'missing')
        }
        if ($case.ContainsKey('bundle') -and $case.bundle -eq 'corrupt') {
            [IO.File]::WriteAllText($resourceDll, 'Invalid resource-only module.')
        }
        if ($case.ContainsKey('theme')) {
            [IO.File]::WriteAllText($seed, $settings.Replace('<InterfaceTheme>0', "<InterfaceTheme>$($case.theme)"))
        }
        $process = Start-SceneEditor $path $case.date $case.fail
        $frame = Wait-EditorFrame $process
        $about = Open-Scene $process $frame
        $banner = [AboutSceneWindow]::GetDlgItem($about, 1062)
        Set-AboutDiagnosticStage 'resource-case-open' $process
        if ($case.ContainsKey('character') -and $case.resource -eq 'missing') {
            Send-Key $banner ([int][char]'N')
            Send-Key $banner 0x20
        }
        Assert-Scene ((Read-Scene $banner) -eq $case.expected) "Unexpected mode on $($case.date), failure=$($case.fail)."
        if ($case.ContainsKey('bundle')) {
            Send-Key $banner ([int][char]'N')
            Assert-Scene ((Read-Scene $banner) -eq 1) "Classic logo was lost with the $($case.bundle) resource DLL."
            Save-Scene $banner "classic-dll-$($case.bundle)"
        }
        if ($case.ContainsKey('character')) {
            Assert-Scene ((Read-Scene $banner 8) -eq 0) 'Invalid character resource was accepted.'
        }
        if ($case.expected -eq 0) {
            $fallback = [AboutSceneWindow]::GetDlgItem($about, 1112)
            Assert-Scene ([AboutSceneWindow]::IsWindowVisible($fallback)) 'Static fallback banner missing.'
            Save-Scene $fallback "fallback-$($case.fail)"
        } else {
            [void](Wait-Scene { (Read-Scene $banner 1) -gt 1 } 'Fallback scene did not present.')
            if ($MeasureQuick -and $case.ContainsKey('character') -and $case.resource -eq 'missing') {
                Double-ClickScene $banner
                [void](Wait-Scene { -not [AboutSceneWindow]::IsWindowVisible([AboutSceneWindow]::GetDlgItem($about, 1)) } 'Fallback scene did not expand.')
                [void][AboutSceneWindow]::SetWindowPos($about, [IntPtr]::Zero, 36, 36, 810, 605, 0x14)
                Send-Key $banner 0x24
                Start-Sleep -Milliseconds 500
                $reports.Add((Measure-Scene $process $banner 'winter-without-character-expanded'))
            }
            if ($case.fail -eq 'front-copy') {
                Assert-Scene ((Read-Scene $banner 7) -eq 0) 'Unavailable front-buffer copy did not fall back to buffer swapping.'
            }
            if ($case.fail -eq 'software') {
                Assert-Scene ((Read-Scene $banner 6) -eq 1) 'The software pixel format was not used.'
                Assert-Scene ((Read-Scene $banner 11) -eq 1) 'The turning page texture did not load on software OpenGL.'
                if ($hasCharacter) { Assert-Scene ((Read-Scene $banner 8) -eq 1) 'The character did not load on software OpenGL.' }
                if ($Evidence -and !$Quick) { $reports.Add((Measure-Scene $process $banner 'winter-software-normal')) }
                Double-ClickScene $banner
                [void](Wait-Scene { -not [AboutSceneWindow]::IsWindowVisible([AboutSceneWindow]::GetDlgItem($about, 1)) } 'Software scene did not expand.')
                [void][AboutSceneWindow]::SetWindowPos($about, [IntPtr]::Zero, 36, 36, 810, 605, 0x14)
                if ($Evidence -and $MeasureQuick) { $reports.Add((Measure-Scene $process $banner 'winter-software-expanded')) }
                if ($Evidence -and !$Quick) { $reports.Add((Measure-Scene $process $banner 'winter-software-expanded')) }
                Send-Key $banner 0x24
                if ($hasCharacter) {
                    Send-Key $banner 0x20
                    Set-FrostSeed $banner 2412
                    Click-ScenePoint $banner -0.118 0.500 6
                    Wait-FrostTime $banner 5500
                    Save-Scene $banner 'frost-software-5500'
                    Wait-FrostClear $banner
                    Send-Key $banner 0x24
                }
                Test-WinterObjectClicks $banner
                Save-Scene $banner 'winter-software-greeting'
            }
            if ($case.ContainsKey('theme')) {
                [void][AboutSceneWindow]::SetForegroundWindow($about)
                Save-Scene $about "about-theme-$($case.theme)"
            }
        }
        Close-Scene $about
        Close-Scene $frame
        $caseDescription = "date=$($case.date), failure=$($case.fail), resource=$($case['resource']), theme=$($case['theme'])"
        Assert-Scene ($process.WaitForExit(7000)) "FBE did not exit after closing its frame ($caseDescription)."
        Assert-Scene ($process.ExitCode -eq 0) "FBE exited with code $($process.ExitCode) ($caseDescription)."
        $process.Dispose()
        $process = $null
        if ($changeResource) { Move-Item -LiteralPath $resourceBackup -Destination $resourceDll -Force }
        $reports.Add($case)
        Set-AboutDiagnosticStage 'resource-case-complete' $null
    }
    $passed = $true
    Write-Host 'About seasonal scene, switching and fallbacks passed.'
} catch {
    if ($script:aboutDiagnostic) {
        $script:aboutDiagnostic.status='FAIL'
        $script:aboutDiagnostic.failureSourceLine=$_.InvocationInfo.ScriptLineNumber
        $sourceName = if ($_.InvocationInfo.ScriptName) { Split-Path -Leaf $_.InvocationInfo.ScriptName } else { '' }
        $script:aboutDiagnostic.failureSource=if($sourceName -in 'test-about-scenes-runtime.ps1','RuntimeTestIsolation.ps1'){$sourceName}else{'external'}
        $script:aboutDiagnostic.failureStage=$script:aboutDiagnostic.stage
        Set-AboutDiagnosticStage 'failure' $process
    }
    Write-Host "Scenario error: $($_.Exception.Message)"
    throw
} finally {
    try {
        if ($Evidence) { $reports | ConvertTo-Json -Depth 6 | Set-Content -Encoding utf8 -LiteralPath (Join-Path $Evidence 'runtime.json') }
        if ($process) {
            if (-not $process.HasExited) { $process.Kill(); $process.WaitForExit() }
            $process.Dispose()
        }
        if ($isolation) { Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $passed }
    } catch {
        if ($passed -and $script:aboutDiagnostic) { $script:aboutDiagnostic.failureStage='cleanup'; $script:aboutDiagnostic.failureSourceLine=$_.InvocationInfo.ScriptLineNumber }
        $passed=$false
        throw
    } finally {
        $env:FBE_RUNTIME_FAILURE_ARTIFACTS = $previousFailureArtifacts
        if ($script:aboutDiagnostic) {
            $script:aboutDiagnostic.status=if($passed){'PASS'}else{'FAIL'}
            if ($passed) { $script:aboutDiagnostic.stage='complete' }
            Save-AboutDiagnostic
        }
    }
}
