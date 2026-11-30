[CmdletBinding()]
param([Parameter(Mandatory)][string]$FbeExe)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$exe = (Resolve-Path -LiteralPath $FbeExe).Path
$variables = @('FBE_NEXT_TEST_MODE', 'FBE_NEXT_TEST_SCENARIO', 'FBE_NEXT_TEST_RECOVERY_REPLACEMENT')
$previous = @{}
foreach ($name in $variables) { $previous[$name] = [Environment]::GetEnvironmentVariable($name) }

function Write-RecoveryFixture([string]$path, [string]$name) {
    $content = @"
<?xml version="1.0" encoding="utf-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0">
  <description>
    <title-info><genre>prose</genre><author><nickname>Runtime</nickname></author><book-title>$name</book-title><lang>en</lang></title-info>
    <document-info><author><nickname>Runtime</nickname></author><date>1</date><id>$name</id><version>1.0</version></document-info>
  </description>
  <body><section><p>$name</p></section></body>
</FictionBook>
"@
    [IO.File]::WriteAllText($path, $content, [Text.UTF8Encoding]::new($false))
}

try {
    $env:FBE_NEXT_TEST_MODE = '1'
    foreach ($action in 'close','replace') {
        $scenario = "background-recovery-$action"
        $run = New-IsolatedFbeRuntime -FbeExe $exe -Name $scenario
        $passed = $false
        try {
            $inputFile = Join-Path $run.Root 'original.fb2'
            $replacement = Join-Path $run.Root 'replacement.fb2'
            $report = Join-Path $run.Root 'background-recovery-result.txt'
            Write-RecoveryFixture $inputFile 'Original'
            Write-RecoveryFixture $replacement 'Replacement'
            $env:FBE_NEXT_TEST_SCENARIO = $scenario
            $env:FBE_NEXT_TEST_RECOVERY_REPLACEMENT = $replacement
            $null = New-IsolatedFbeSettingsSeed -Isolation $run -StartupScriptsDirectory (Join-Path $run.Root 'empty-scripts')
            $arguments = @('--portable', '-b', ('"{0}"' -f $report), ('"{0}"' -f $inputFile))
            $process = Start-Process $run.Exe -ArgumentList $arguments -WorkingDirectory $run.Runtime -WindowStyle Hidden -PassThru
            $exit = Wait-IsolatedFbeProcess -Process $process -Isolation $run -Scenario $scenario -Report $report -TimeoutSeconds 90
            $result = if (Test-Path -LiteralPath $report) { @(Get-Content -LiteralPath $report) } else { @() }
            $expected = @('started=1', 'document_changed=1', 'discarded=1', 'old_snapshot_absent=1')
            if ($exit -ne 0 -or ($result -join ',') -ne ($expected -join ',')) {
                throw "$scenario failed with exit code $exit. $($result -join ', ')"
            }
            $passed = $true
            Write-Host "$scenario PASS"
        } finally {
            Complete-IsolatedFbeRuntime -Isolation $run -Passed $passed
        }
    }
} finally {
    foreach ($name in $variables) { [Environment]::SetEnvironmentVariable($name, $previous[$name]) }
}
