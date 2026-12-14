[CmdletBinding()]
param(
    [string]$FbeExe = (Join-Path $PSScriptRoot '../../out/Release/FBE.exe'),
    [string]$Report = (Join-Path $PSScriptRoot '../../build/xml-search-engine-2.0/native.txt'),
    [switch]$Capture
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
    Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
}
$path = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Report)
$null = New-Item -ItemType Directory -Force (Split-Path -Parent $path)
$fixture = (Resolve-Path (Join-Path $PSScriptRoot 'fixtures/search-typographic-spaces.fb2')).Path
$iso = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name xml-search-engine-2
$passed = $false
$desktop = $null
try {
    $null = New-IsolatedFbeSettingsSeed -Isolation $iso -StartupScriptsDirectory (Join-Path $iso.Root 'empty-scripts')
    $desktop = [FbeHiddenWindowsDesktop]::new()
    $inputDesktop = [FbeHiddenWindowsDesktop]::InputDesktopName()
    $scenario = 'xml-search-engine-2'
    $reportPath = Join-Path $iso.Root 'native-checks.txt'
    $envMap = @{ FBE_NEXT_TEST_MODE = '1'; FBE_NEXT_TEST_SCENARIO = $scenario }
    if ($Capture) { $envMap.FBE_NEXT_FOLLOWUP_CAPTURE_DIR = Split-Path -Parent $path }
    $process = $desktop.Start($iso.Exe, $iso.Runtime, [string[]]@('--portable', '-b', $reportPath, $fixture), $envMap)
    $exitCode = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario $scenario -Report $reportPath -TimeoutSeconds 90
    if ([FbeHiddenWindowsDesktop]::InputDesktopName() -ne $inputDesktop) { throw 'Input desktop changed.' }
    if (!(Test-Path -LiteralPath $reportPath)) { throw "Missing scenario report (exit $exitCode)." }
    Copy-Item -LiteralPath $reportPath -Destination $path -Force
    $checks = @(Get-Content -LiteralPath $path)
    if ($exitCode -ne 0 -or $checks.Count -lt 25 -or @($checks | Where-Object { $_ -notmatch '^[a-z0-9-]+=1$' }).Count) {
        throw "XML Search runtime failed (exit $exitCode). Report: $path"
    }
    $passed = $true
    Write-Host "XML Search runtime: $($checks.Count) checks passed."
} finally {
    if ($desktop) { $desktop.Dispose() }
    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
}
