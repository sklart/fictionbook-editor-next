[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FbeExe,
    [Parameter(Mandatory)][string]$EvidenceDirectory
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
    Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
}
if (-not ('FbeSettingsTraceWindows' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

public static class FbeSettingsTraceWindows
{
    private delegate bool EnumCallback(IntPtr window, IntPtr context);
    [DllImport("user32.dll")] private static extern bool EnumDesktopWindows(IntPtr desktop, EnumCallback callback, IntPtr context);
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr window, out int process);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern int GetClassName(IntPtr window, StringBuilder name, int capacity);
    [DllImport("user32.dll")] private static extern IntPtr GetDlgItem(IntPtr window, int id);
    [DllImport("user32.dll")] private static extern int SendMessage(IntPtr window, uint message, IntPtr wParam, IntPtr lParam);
    [DllImport("user32.dll")] public static extern bool IsWindow(IntPtr window);
    [DllImport("user32.dll")] private static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr window, uint message, IntPtr wParam, IntPtr lParam);

    public static IntPtr WaitFor(IntPtr desktop, Process process, bool settings)
    {
        var clock = Stopwatch.StartNew();
        while (clock.Elapsed.TotalSeconds < 25 && !process.HasExited)
        {
            var found = IntPtr.Zero;
            EnumDesktopWindows(desktop, (window, _) => {
                int pid;
                GetWindowThreadProcessId(window, out pid);
                if (pid != process.Id || !IsWindowVisible(window)) return true;
                var name = new StringBuilder(128);
                GetClassName(window, name, name.Capacity);
                bool matches = settings ? name.ToString() == "#32770" && GetDlgItem(window, 1625) != IntPtr.Zero :
                    name.ToString() == "FictionBookEditorFrame";
                if (!matches) return true;
                found = window;
                return false;
            }, IntPtr.Zero);
            if (found != IntPtr.Zero) return found;
            Thread.Sleep(20);
        }
        throw new TimeoutException(settings ? "Settings did not open" : "Editor frame did not open");
    }

    public static int NavigationCount(IntPtr window)
    {
        return SendMessage(GetDlgItem(window, 1625), 0x018b, IntPtr.Zero, IntPtr.Zero);
    }
}
'@
}
$evidence = (New-Item -ItemType Directory -Force $EvidenceDirectory).FullName
$desktop = [FbeHiddenWindowsDesktop]::new()
$rows = [Collections.Generic.List[object]]::new()
try {
    foreach ($trace in @('off','on')) {
        $iso = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name "settings-trace-$trace"
        $started = $null
        $passed = $false
        try {
            $diagnostics = Join-Path $iso.DataPath 'Diagnostics'
            $options = @{ FBE_NEXT_TRACE = $(if ($trace -eq 'on') { '1' } else { '0' }); FBE_NEXT_TEST_MODE = '0' }
            $started = $desktop.Start($iso.Exe, $iso.Root, [string[]]@('--portable'), $options)
            $main = [FbeSettingsTraceWindows]::WaitFor($desktop.Handle, $started, $false)
            $logs = @()
            $previous = 0
            for ($attempt = 1; $attempt -le 4; $attempt++) {
                $clock = [Diagnostics.Stopwatch]::StartNew()
                if (-not [FbeSettingsTraceWindows]::PostMessage($main, 0x111, [IntPtr]32834, [IntPtr]::Zero)) { throw 'Could not post Settings command' }
                $dialog = [FbeSettingsTraceWindows]::WaitFor($desktop.Handle, $started, $true)
                $visibleMs = $clock.Elapsed.TotalMilliseconds
                if ([FbeSettingsTraceWindows]::NavigationCount($dialog) -ne 9) { throw 'Missing Settings pages' }
                if ($trace -eq 'on') {
                    do {
                        Start-Sleep -Milliseconds 50
                        $logs = @(Get-ChildItem -LiteralPath $diagnostics -Filter 'fbe-trace-*.log' -File)
                        $events = @($logs | Get-Content | Where-Object { $_ -match 'category=settings; code=' })
                        $ready = @($events | Where-Object { $_ -match 'code=settings.ready;' })
                    } while ($ready.Count -le $previous -and $clock.Elapsed.TotalSeconds -lt 25)
                    if ($ready.Count -ne ($previous + 1)) { throw 'Visible Settings did not produce a correlated ready event' }
                    $previous = $ready.Count
                }
                if (-not [FbeSettingsTraceWindows]::PostMessage($dialog, 0x111, [IntPtr]2, [IntPtr]::Zero)) { throw 'Could not cancel Settings' }
                $wait = [Diagnostics.Stopwatch]::StartNew()
                while ([FbeSettingsTraceWindows]::IsWindow($dialog) -and $wait.Elapsed.TotalSeconds -lt 10) { Start-Sleep -Milliseconds 30 }
                if ([FbeSettingsTraceWindows]::IsWindow($dialog)) { throw 'Settings did not close on Cancel' }
                $rows.Add([pscustomobject]@{ trace=$trace; attempt=$attempt; visibleMs=$visibleMs; desktop='inactive' })
            }
            if (-not [FbeSettingsTraceWindows]::PostMessage($main, 0x10, [IntPtr]::Zero, [IntPtr]::Zero) -or
                -not $started.WaitForExit(15000) -or $started.ExitCode -ne 0) { throw 'Editor did not exit cleanly' }
            $logs = @(Get-ChildItem -LiteralPath $diagnostics -Filter 'fbe-trace-*.log' -File)
            if ($trace -eq 'off' -and $logs.Count) { throw 'Trace OFF produced a trace file' }
            if ($trace -eq 'on') {
                $events = @($logs | Get-Content | Where-Object { $_ -match 'category=settings; code=' })
                $events | Set-Content -LiteralPath (Join-Path $evidence 'settings-open.log')
                for ($id = 1; $id -le 4; $id++) {
                    $attemptEvents = @($events | Where-Object { $_ -match "settings_open_id=$id(?:;|$)" })
                    foreach ($expected in @('command.begin','capture_editor_configuration.begin','close_find_replace.body_find.end',
                        'nbsp_undo_query.end','construct_dialog.end','modal_to_init.end','create_page.general.end','create_page.appearance.end',
                        'navigation.end','layout.end','visible','first_paint','ready','close')) {
                        if (@($attemptEvents | Where-Object { $_ -match "code=settings\.$([regex]::Escape($expected));" }).Count -ne 1) {
                            throw "Missing or duplicate stage $expected for invocation $id"
                        }
                    }
                    if (-not ($attemptEvents -match 'code=settings.command.begin;.*settings_route=command') -or
                        -not ($attemptEvents -match 'code=settings.ready;.*opening_ms=\d+\.\d+') -or
                        -not ($attemptEvents -match 'code=settings.close;.*settings_result=cancel; settings_measurement=visible_ready')) {
                        throw "Invalid timing or result for invocation $id"
                    }
                }
            }
            $passed = $true
        } finally {
            if ($started -and !$started.HasExited) { $started.Kill(); $started.WaitForExit() }
            Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
        }
    }
} finally {
    $rows | Export-Csv (Join-Path $evidence 'ordinary-settings.csv') -NoTypeInformation
    $desktop.Dispose()
}
Write-Host 'Ordinary Settings command trace passed on an inactive desktop.'
