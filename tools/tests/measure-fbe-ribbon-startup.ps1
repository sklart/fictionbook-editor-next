[CmdletBinding()]
param(
    [string]$BaselineExe,
    [Parameter(Mandatory)][string]$FeatureExe,
    [Parameter(Mandatory)][string]$OutputCsv,
    [ValidateRange(5, 100)][int]$Repetitions = 20,
    [ValidateRange(0, 10000)][int]$SettleMilliseconds = 150,
    [switch]$FeatureOnly,
    [string]$FixturePath = (Join-Path $PSScriptRoot 'fb2-validate-valid-smoke.fb2')
)

$ErrorActionPreference = 'Stop'
if (!$FeatureOnly -and !$BaselineExe) { throw 'BaselineExe is required for a baseline comparison.' }
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
    Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
}
if (-not ('FbeBenchmarkWindow' -as [type])) {
    Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public static class FbeBenchmarkWindow
{
    private delegate bool Visit(IntPtr window, IntPtr argument);
    [DllImport("user32.dll")] private static extern bool EnumDesktopWindows(IntPtr desktop, Visit callback, IntPtr argument);
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr window, out int pid);
    [DllImport("user32.dll")] private static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] private static extern bool PostMessage(IntPtr window, uint message, IntPtr wparam, IntPtr lparam);

    public static bool Close(IntPtr desktop, int pid)
    {
        bool posted = false;
        EnumDesktopWindows(desktop, (window, _) => {
            int found;
            GetWindowThreadProcessId(window, out found);
            if (found != pid || !IsWindowVisible(window)) return true;
            posted |= PostMessage(window, 0x0010, IntPtr.Zero, IntPtr.Zero);
            return true;
        }, IntPtr.Zero);
        return posted;
    }
}
"@
}

$fixture = (Resolve-Path -LiteralPath $FixturePath).Path
$samples = [Collections.Generic.List[object]]::new()
$runtimes = [Collections.Generic.List[object]]::new()
$desktop = $null
$passed = $false
try {
    $desktop = [FbeHiddenWindowsDesktop]::new()
    $feature = New-IsolatedFbeRuntime -FbeExe $FeatureExe -Name 'ribbon-benchmark-feature' -AbandonedRuntimeSweepDone
    $runtimes.Add($feature)
    $featureHash = (Get-FileHash -LiteralPath $FeatureExe -Algorithm SHA256).Hash
    $modes = @(
        @{ Name = 'classic'; Runtime = $feature; Settings = '<InterfaceStyle>classic</InterfaceStyle>'; Hash = $featureHash },
        @{ Name = 'ribbon'; Runtime = $feature; Settings = '<InterfaceStyle>ribbon</InterfaceStyle>'; Hash = $featureHash }
    )
    if (!$FeatureOnly) {
        $baseline = New-IsolatedFbeRuntime -FbeExe $BaselineExe -Name 'ribbon-benchmark-base' -AbandonedRuntimeSweepDone
        $runtimes.Add($baseline)
        $modes = @(@{ Name = 'baseline'; Runtime = $baseline; Settings = '';
            Hash = (Get-FileHash -LiteralPath $BaselineExe -Algorithm SHA256).Hash }) + $modes
    }
    $fixtureHash = (Get-FileHash $fixture -Algorithm SHA256).Hash
    $fixtureBytes = (Get-Item -LiteralPath $fixture).Length
    foreach ($isolation in $runtimes) {
        Copy-Item -LiteralPath $fixture -Destination (Join-Path $isolation.Root 'benchmark.fb2')
    }
    for ($round = 0; $round -le $Repetitions; ++$round) {
        for ($offset = 0; $offset -lt $modes.Count; ++$offset) {
            $mode = $modes[($round + $offset) % $modes.Count]
            $isolation = $mode.Runtime
            $settings = New-IsolatedFbeSettingsSeed -Isolation $isolation
            $xml = [IO.File]::ReadAllText($settings).Replace('</Settings>', ($mode.Settings + '</Settings>'))
            [IO.File]::WriteAllText($settings, $xml, [Text.UTF8Encoding]::new($false))
            $breadcrumb = Join-Path $isolation.Root "startup-$($mode.Name)-$round.log"
            $environment = @{
                FBE_NEXT_TEST_MODE = '1'
                FBE_NEXT_TEST_SCENARIO = $null
                FBE_NEXT_TEST_STARTUP_BREADCRUMB = $breadcrumb
            }
            $watch = [Diagnostics.Stopwatch]::StartNew()
            $process = $desktop.Start($isolation.Exe, $isolation.Root, @('--portable', (Join-Path $isolation.Root 'benchmark.fb2')), $environment)
            $identity = Get-LaunchedRuntimeProcess -Isolation $isolation -Process $process -Exe $isolation.Exe -Arguments '--portable benchmark.fb2'
            try {
                $ready = $false
                while (!$process.HasExited -and $watch.Elapsed.TotalSeconds -lt 30) {
                    if ((Test-Path -LiteralPath $breadcrumb) -and
                        (Get-Content -LiteralPath $breadcrumb -Raw -ErrorAction SilentlyContinue) -match '(?m)^postcreate-exit\r?$') {
                        $ready = $true
                        break
                    }
                    Start-Sleep -Milliseconds 10
                }
                $startup = $watch.Elapsed.TotalMilliseconds
                if (!$ready -or !$process.WaitForInputIdle(2000)) { throw "Editor did not become ready in $($mode.Name), round $round." }
                Start-Sleep -Milliseconds $SettleMilliseconds
                $process.Refresh()
                if ($round -gt 0) {
                    $samples.Add([pscustomobject]@{
                        mode = $mode.Name; round = $round; startup_ms = [math]::Round($startup, 3)
                        private_bytes = $process.PrivateMemorySize64; handle_count = $process.HandleCount
                        settle_ms = $SettleMilliseconds
                        exe_sha256 = $mode.Hash; fb2_sha256 = $fixtureHash; fb2_bytes = $fixtureBytes
                    })
                }
                if (![FbeBenchmarkWindow]::Close($desktop.Handle, $process.Id) -or !$process.WaitForExit(5000) -or $process.ExitCode -ne 0) {
                    throw "Editor did not close normally in $($mode.Name), round $round."
                }
                if ((Get-FileHash (Join-Path $isolation.Root 'benchmark.fb2') -Algorithm SHA256).Hash -ne $fixtureHash) {
                    throw "Benchmark fixture changed in $($mode.Name)."
                }
            }
            finally {
                if (!$process.HasExited) { $null = Stop-IsolatedRuntimeProcess -Process $process }
                Close-LaunchedRuntimeProcess -Isolation $isolation -Process $process -Identity $identity -State unverified -LastPhase startup-benchmark
            }
        }
    }
    $passed = $true
}
finally {
    if ($samples.Count) { $samples | Export-Csv -LiteralPath $OutputCsv -Encoding utf8 }
    if ($desktop) { $desktop.Dispose() }
    foreach ($isolation in $runtimes) { Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $passed }
}