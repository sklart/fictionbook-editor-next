[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FbeExe,
    [ValidateRange(30,180)][int]$TimeoutSeconds = 90,
    [switch]$HiddenDesktop
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$iso = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'small-defects'
$passed = $false
$desktop = $null
$savedMode, $savedScenario, $savedTrace = $env:FBE_NEXT_TEST_MODE, $env:FBE_NEXT_TEST_SCENARIO, $env:FBE_NEXT_TRACE
try {
    $null = New-IsolatedFbeSettingsSeed -Isolation $iso -StartupScriptsDirectory (Join-Path $iso.Root 'empty-scripts')
    $fixture = Join-Path $iso.Root 'one-word.fb2'
    $report = Join-Path $iso.DataPath 'Diagnostics/small-defects-report.txt'
    $xml = '<?xml version="1.0" encoding="utf-8"?><FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>prose</genre><author><nickname>Test</nickname></author><book-title>Small defects</book-title><lang>en</lang></title-info><document-info><author><nickname>Test</nickname></author><date value="2026-01-01">2026-01-01</date><id>small-defects</id><version>1.0</version></document-info></description><body><section><p>one-word</p></section></body></FictionBook>'
    [IO.File]::WriteAllText($fixture, $xml, [Text.UTF8Encoding]::new($false))
    $before = (Get-FileHash -LiteralPath $fixture).Hash
    $env:FBE_NEXT_TEST_MODE = '1'
    $env:FBE_NEXT_TEST_SCENARIO = 'small-defects-runtime'
    $env:FBE_NEXT_TRACE = '1'
    if ($HiddenDesktop) {
        if (-not ('FbeHiddenWindowsDesktop' -as [type])) { Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs') }
        $inputDesktop = [FbeHiddenWindowsDesktop]::InputDesktopName()
        $desktop = [FbeHiddenWindowsDesktop]::new()
        $process = $desktop.Start($iso.Exe, $iso.Runtime, @('--portable', $fixture), $null)
    } else {
        $process = Start-Process -FilePath $iso.Exe -WorkingDirectory $iso.Runtime -WindowStyle Hidden -ArgumentList @('--portable', ('"' + $fixture + '"')) -PassThru
    }
    $code = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario 'small-defects-runtime' -Report $report -TimeoutSeconds $TimeoutSeconds
    if ($HiddenDesktop -and [FbeHiddenWindowsDesktop]::InputDesktopName() -ne $inputDesktop) { throw 'Input desktop changed.' }
    if ($code -ne 0 -or -not (Test-Path -LiteralPath $report)) { throw "Small defects runtime failed: exit $code; report=$report" }
    $expected = @('colorbutton-first-capture-loss=1', 'colorbutton-accept=1', 'colorbutton-repeated-capture-loss=1', 'words-count-saturation=1', 'dispatch1005-malformed=1', 'result=pass')
    $actual = @(Get-Content -LiteralPath $report)
    if (($actual -join "`n") -cne ($expected -join "`n")) { throw "Small defects runtime checks differ:`n$($actual -join "`n")" }
    if ((Get-FileHash -LiteralPath $fixture).Hash -ne $before) { throw 'Small defects runtime changed the original fixture.' }
    $hash = (Get-FileHash -LiteralPath $iso.Exe).Hash
    $evidence = Join-Path ([IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../out/tests/small-defects-runtime'))) $hash.Substring(0,12)
    if ($HiddenDesktop) { $evidence = Join-Path $evidence 'hidden-desktop' }
    New-Item -ItemType Directory -Force $evidence | Out-Null
    Copy-Item -LiteralPath $report -Destination (Join-Path $evidence 'runtime-report.txt') -Force
    @{status='PASS'; executableSha256=$hash; checks=$actual; hiddenDesktop=[bool]$HiddenDesktop} | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $evidence 'summary.json') -Encoding utf8
    Write-Host 'Small defects runtime: PASS'
    $passed = $true
} finally {
    $env:FBE_NEXT_TEST_MODE, $env:FBE_NEXT_TEST_SCENARIO, $env:FBE_NEXT_TRACE = $savedMode, $savedScenario, $savedTrace
    if ($desktop) { $desktop.Dispose() }
    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
}
