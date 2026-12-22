[CmdletBinding()]
param([string]$HelperPath = (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs'))
$ErrorActionPreference = 'Stop'
if ('FbeHiddenWindowsDesktop' -as [type]) { throw 'Use an independent PowerShell process to load the intended helper.' }
Add-Type -Path (Resolve-Path -LiteralPath $HelperPath).Path
$desktop = [FbeHiddenWindowsDesktop]::new()
$before = [FbeHiddenWindowsDesktop]::InputDesktopName()
try {
    $cmd = (Get-Command pwsh).Source
    foreach ($expected in @(0,17,0,17,0,17)) {
        $process = $desktop.Start($cmd, $PSScriptRoot, [string[]]@('-NoLogo','-NoProfile','-Command', "exit $expected"), @{})
        try {
            # Let the short child finish before the first wait/access by its caller.
            Start-Sleep -Milliseconds 2000
            if (!$process.WaitForExit(5000)) { throw "Child $($process.Id) did not exit." }
            $actual = $process.ExitCode
            if ($null -eq $actual -or $actual -ne $expected) { throw "Expected exit=$expected, observed exit=$actual for child $($process.Id)." }
            Write-Output "exit=$actual PASS"
        } finally {
            try {
                if (!$process.HasExited) { $process.Kill(); $process.WaitForExit() }
            } finally { $process.Dispose() }
        }
    }
    if ([FbeHiddenWindowsDesktop]::InputDesktopName() -ne $before) { throw 'Input desktop changed.' }
} finally { $desktop.Dispose() }
Write-Output 'Hidden desktop process exit lifecycle PASS.'


