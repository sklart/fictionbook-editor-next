[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$InputFb2,
    [Parameter(Mandatory)][string]$OutputFb2,
    [string]$FbeExe
)
$ErrorActionPreference = 'Stop'
if (-not $FbeExe) { $FbeExe = Join-Path $PSScriptRoot '../../out/Release/FBE.exe' }
$inputPath = (Resolve-Path -LiteralPath $InputFb2).Path
$outputPath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputFb2)
if ($inputPath -eq $outputPath -or (Test-Path -LiteralPath $outputPath)) { throw 'Output must be a new file distinct from the input.' }
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$iso = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name epub-save-reopen
$passed = $false
$desktop = $null
$scenario = 'epub-save-reopen-runtime'
try {
    $null = New-IsolatedFbeSettingsSeed -Isolation $iso -StartupScriptsDirectory (Join-Path $iso.Root empty-scripts)
    if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
        Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
    }
    $desktop = [FbeHiddenWindowsDesktop]::new()
    $activeDesktop = [FbeHiddenWindowsDesktop]::InputDesktopName()
    $environment = @{
        FBE_NEXT_TEST_MODE = '1'
        FBE_NEXT_TEST_SCENARIO = $scenario
        FBE_NEXT_TEST_EPUB_SAVE_PATH = $outputPath
    }
    $report = Join-Path $iso.Root report.txt
    $process = $desktop.Start($iso.Exe, $iso.Runtime, [string[]]@('--portable','-b',$report,$inputPath), $environment)
    $code = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario $scenario -Report $report -TimeoutSeconds 180
    if ([FbeHiddenWindowsDesktop]::InputDesktopName() -ne $activeDesktop) { throw 'The input desktop changed during the scenario.' }
    $text = Get-Content -LiteralPath $report -Raw
    if ($code -ne 0 -or $text -notmatch '(?m)^saved=1\r?$' -or $text -notmatch '(?m)^reopened=1\r?$') { throw "Save/reopen failed: $text" }
    $passed = $true; Write-Host 'FBE save and reopen passed.'
} finally {
    if ($desktop) { $desktop.Dispose() }
    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
}
