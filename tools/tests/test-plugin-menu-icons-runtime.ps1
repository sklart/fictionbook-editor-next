[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FbeExe,
    [string]$ArtifactDirectory,
    [ValidateSet('automatic','light','dark')][string]$Theme = 'automatic',
    [switch]$MenuOnly,
    [ValidateSet('idle','standard','native','native-rebuild','fonts','setting','theme','combined')][string]$ResourcePhase,
    [switch]$SettledResourcePhase,
    [int]$TimeoutSeconds = $(if ($MenuOnly -or $ResourcePhase) { 60 } else { 120 }),
    [switch]$AbandonedRuntimeSweepDone
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$isolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'plugin-menu-icons' -AbandonedRuntimeSweepDone:$AbandonedRuntimeSweepDone
$passed = $false
$variables = @('FBE_NEXT_TEST_MODE', 'FBE_NEXT_TEST_SCENARIO',
    'FBE_NEXT_TEST_PLUGIN_FILE_ICONS', 'FBE_NEXT_TEST_ARTIFACT_DIR', 'FBE_NEXT_TEST_MENU_RESOURCE_PHASE',
    'FBE_NEXT_TEST_MENU_RESOURCE_SETTLED')
$previous = @{}
foreach ($name in $variables) { $previous[$name] = [Environment]::GetEnvironmentVariable($name) }
try {
    $seed = New-IsolatedFbeSettingsSeed -Isolation $isolation
    if ($Theme -ne 'automatic') {
        $themeId = if ($Theme -eq 'dark') { 2 } else { 1 }
        $settings = [IO.File]::ReadAllText($seed).Replace('<InterfaceTheme>0</InterfaceTheme>', "<InterfaceTheme>$themeId</InterfaceTheme>")
        [IO.File]::WriteAllText($seed, $settings, [Text.UTF8Encoding]::new($false))
    }
    $fixture = Join-Path $isolation.Root 'plugin-icons.fb2'
    $report = Join-Path $isolation.Root 'plugin-menu-icons.txt'
    $xml = '<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>prose</genre><author><nickname>Test</nickname></author><book-title>Plugin icons</book-title><lang>en</lang></title-info><document-info><author><nickname>Test</nickname></author><date>2026-12-01</date><id>plugin-icons</id><version>1.0</version></document-info></description><body><section><p>Plugin icons fixture.</p></section></body></FictionBook>'
    [IO.File]::WriteAllText($fixture, $xml, [Text.UTF8Encoding]::new($false))
    $env:FBE_NEXT_TEST_MODE = '1'
    $env:FBE_NEXT_TEST_SCENARIO = 'plugin-menu-icons-runtime'
    $env:FBE_NEXT_TEST_PLUGIN_FILE_ICONS = if ($MenuOnly) { $null } else { '1' }
    $env:FBE_NEXT_TEST_MENU_RESOURCE_PHASE = if ($ResourcePhase) { $ResourcePhase } else { $null }
    $env:FBE_NEXT_TEST_MENU_RESOURCE_SETTLED = if ($SettledResourcePhase) { '1' } else { $null }
    $env:FBE_NEXT_TEST_ARTIFACT_DIR = if ($ArtifactDirectory) {
        (New-Item -ItemType Directory -Path $ArtifactDirectory -Force).FullName
    } else { $null }
    $process = Start-Process -FilePath $isolation.Exe -WorkingDirectory $isolation.Root `
        -ArgumentList @('--portable', '-b', ('"' + $report + '"'), ('"' + $fixture + '"')) -WindowStyle Hidden -PassThru
    $code = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario $env:FBE_NEXT_TEST_SCENARIO `
        -Report $report -TimeoutSeconds $TimeoutSeconds
    $result = Get-Content -LiteralPath $report -Raw
    Write-Output $result
    if ($code -ne 0 -or $result -notmatch '(?m)^result=PASS\r?$') {
        throw "Plugin menu icons runtime failed (exit $code)."
    }
    $passed = $true
} finally {
    foreach ($name in $variables) { [Environment]::SetEnvironmentVariable($name, $previous[$name]) }
    Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $passed
}
