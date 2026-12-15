[CmdletBinding()]
param([Parameter(Mandatory = $true)][string]$FbeExe, [ValidateRange(30, 300)][int]$TimeoutSeconds = 180)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) { Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs') }
$isolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'document-save' -AbandonedRuntimeSweepDone
$desktop = $null
$passed = $false

function Invoke-SaveScenario([string]$Case, [string]$Scenario, [string]$Destination, [string]$Expected) {
    $report = Join-Path $isolation.Root "$Case.txt"
    $environment = @{
        FBE_NEXT_TEST_MODE = '1'
        FBE_NEXT_TEST_SCENARIO = $Scenario
        FBE_NEXT_TEST_SAVE_PATH = $Destination
        FBE_NEXT_TRACE = '1'
    }
    $process = $desktop.Start($isolation.Exe, $isolation.Root, @('--portable', '-b', $report, $source), $environment)
    try {
        $processId = $process.Id
        $code = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario $Case -Report $report -TimeoutSeconds $TimeoutSeconds
        $state = Get-Content -LiteralPath $report
        foreach ($marker in @($Expected, 'filename=1', 'namevalid=1', 'type=1', 'encoding=1', 'session=1')) {
            if ($code -ne 0 -or $state -notcontains $marker) { throw "Save As $Case regression: $state" }
        }
        if ((Get-FileHash -LiteralPath $source).Hash -cne $sourceHash) { throw "Save As $Case changed the input book." }
        $trace = Get-ChildItem -LiteralPath $isolation.DataPath -Recurse -File -Filter "fbe-trace-*-pid$processId*.log"
        return ($trace | Get-Content -Raw) -join "`n"
    } finally { $process.Dispose() }
}

try {
    $desktop = [FbeHiddenWindowsDesktop]::new()
    $source = Join-Path $isolation.Root 'original.fb2'
    $null = New-IsolatedFbeSettingsSeed -Isolation $isolation -StartupScriptsDirectory (Join-Path $isolation.Root 'scripts-fixture')
    [IO.File]::WriteAllText($source, '<?xml version="1.0" encoding="utf-8"?><FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>prose</genre><author><first-name>Runtime</first-name><last-name>Test</last-name></author><book-title>Save</book-title><lang>en</lang></title-info><document-info><author><nickname>FBE</nickname></author><program-used>FBE</program-used><date value="2026-01-01">1 January 2026</date><id>11111111-1111-1111-1111-111111111111</id><version>1.0</version></document-info></description><body><section><p>save</p></section></body></FictionBook>', [Text.UTF8Encoding]::new($false))
    $sourceHash = (Get-FileHash -LiteralPath $source).Hash

    $missing = Join-Path $isolation.Root 'missing-parent/copy.fb2'
    $trace = Invoke-SaveScenario 'missing-parent' 'save-as-failure-runtime' $missing 'failed=1'
    if ($trace -notmatch '\bD223\b' -or $trace -match '\bD215\b' -or (Test-Path -LiteralPath $missing)) {
        throw 'Missing-parent test did not fail before writing the temporary file.'
    }

    $targetRoot = (New-Item -ItemType Directory -Path (Join-Path $isolation.Root 'target')).FullName
    $target = Join-Path $targetRoot 'existing.fb2'
    [IO.File]::WriteAllText($target, 'Original destination sentinel', [Text.UTF8Encoding]::new($false))
    $targetHash = (Get-FileHash -LiteralPath $target).Hash
    # A reader permits the temporary write and denies deletion of the existing destination.
    $handle = [IO.File]::Open($target, 'Open', 'Read', 'ReadWrite')
    try { $trace = Invoke-SaveScenario 'locked-destination' 'save-as-failure-runtime' $target 'failed=1' }
    finally { $handle.Dispose() }
    if ($trace -notmatch '\bD215\b.*(?:0x00000000|hr=0\b)' -or $trace -notmatch '\bD223\b' -or $trace -match '\bD222\b') {
        throw 'Locked-destination test did not fail after successfully staging the book.'
    }
    if ((Get-FileHash -LiteralPath $target).Hash -cne $targetHash -or @(Get-ChildItem -LiteralPath $targetRoot -Force).Count -ne 1) {
        throw 'Failed replacement changed the existing copy or left a staged file behind.'
    }

    $null = Invoke-SaveScenario 'cancel' 'save-as-cancel-runtime' $null 'cancelled=1'
    $passed = $true
} finally {
    if ($desktop) { $desktop.Dispose() }
    Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $passed
}
Write-Host 'Document Save As temporary-file refusal, final replacement refusal and cancellation passed.'
