[CmdletBinding()]
param([Parameter(Mandatory)][string]$FbeExe)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$exe = (Resolve-Path -LiteralPath $FbeExe).Path
$variables = @('FBE_NEXT_TEST_MODE', 'FBE_NEXT_TEST_SCENARIO', 'FBE_NEXT_TEST_RECOVERY_REPLACEMENT', 'FBE_NEXT_TEST_RECOVERY_NORMALIZATION', 'FBE_NEXT_TEST_RECOVERY_CANCEL_PHASE', 'FBE_NEXT_TRACE')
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
  <body><section><p id="probe-paragraph">$name</p></section></body>
</FictionBook>
"@
    [IO.File]::WriteAllText($path, $content, [Text.UTF8Encoding]::new($false))
}

try {
    $env:FBE_NEXT_TEST_MODE = '1'
    $env:FBE_NEXT_TRACE = '1'
    foreach ($phase in 'capture','build','worker') {
        $env:FBE_NEXT_TEST_RECOVERY_CANCEL_PHASE = $phase
        foreach ($action in 'close','replace','save','force') {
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
                $expected = @('started=1', 'document_changed=1', 'discarded=1', $(if ($action -eq 'force') { 'old_snapshot_absent=0' } else { 'old_snapshot_absent=1' }), $(if ($action -eq 'force') { 'forced_snapshot_preserved=1' } else { 'forced_snapshot_preserved=0' }))
                $workerStarts = @(Get-ChildItem -LiteralPath (Join-Path $run.DataPath 'Diagnostics') -Filter 'fbe-trace-*.log' -File | Select-String 'code=R136;').Count
                if ($exit -ne 0 -or ($result -join ',') -ne ($expected -join ',') -or $workerStarts -ne [int]($phase -eq 'worker')) {
                    throw "$scenario/$phase failed with exit code $exit. $($result -join ', ')"
                }
                $passed = $true
                Write-Host "$scenario/$phase PASS"
            } finally {
                Complete-IsolatedFbeRuntime -Isolation $run -Passed $passed
            }
        }
    }
    Remove-Item Env:FBE_NEXT_TEST_RECOVERY_CANCEL_PHASE -ErrorAction SilentlyContinue

    foreach ($case in 'generation','source') {
        $scenario = "background-recovery-$case"
        $run = New-IsolatedFbeRuntime -FbeExe $exe -Name $scenario
        $passed = $false
        try {
            $inputFile = Join-Path $run.Root 'source.fb2'
            $report = Join-Path $run.Root 'source-result.txt'
            Write-RecoveryFixture $inputFile 'Original'
            $env:FBE_NEXT_TEST_SCENARIO = $scenario
            $null = New-IsolatedFbeSettingsSeed -Isolation $run -StartupScriptsDirectory (Join-Path $run.Root 'empty-scripts')
            $arguments = @('--portable', '-b', ('"{0}"' -f $report), ('"{0}"' -f $inputFile))
            $process = Start-Process $run.Exe -ArgumentList $arguments -WorkingDirectory $run.Runtime -WindowStyle Hidden -PassThru
            $exit = Wait-IsolatedFbeProcess -Process $process -Isolation $run -Scenario $scenario -Report $report -TimeoutSeconds 90
            $result = if (Test-Path -LiteralPath $report) { (Get-Content -LiteralPath $report -Raw).Trim() } else { '' }
            $workerStarts = @(Get-ChildItem -LiteralPath (Join-Path $run.DataPath 'Diagnostics') -Filter 'fbe-trace-*.log' -File | Select-String 'code=R136;').Count
            $expectedWorkers = [int]($case -eq 'generation')
            $expected = if ($case -eq 'generation') { 'generation_saved=1' } else { 'source_saved=1' }
            if ($exit -ne 0 -or $result -ne $expected -or $workerStarts -ne $expectedWorkers) { throw "$scenario failed: $exit $result; workers=$workerStarts" }
            $passed = $true
            Write-Host "$scenario PASS"
        } finally {
            Complete-IsolatedFbeRuntime -Isolation $run -Passed $passed
        }

    }

    $scenario = 'recovery-normalization-parity'
    $run = New-IsolatedFbeRuntime -FbeExe $exe -Name $scenario
    $passed = $false
    try {
        $inputFile = Join-Path $run.Root 'normalization-parity.fb2'
        $report = Join-Path $run.Root 'normalization-parity.txt'
        $fixture = @"
<?xml version="1.0" encoding="utf-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:l="http://www.w3.org/1999/xlink">
  <description>
    <title-info><genre>prose</genre><author><nickname>Runtime</nickname></author><book-title>Recovery parity</book-title><annotation><p>Annotation</p></annotation><lang>en</lang></title-info>
    <document-info><author><nickname>Runtime</nickname></author><date>1</date><id>recovery-parity</id><version>1.0</version><history><p>History</p></history></document-info>
  </description>
  <body><section><title><p>Heading</p></title><p id="probe-paragraph">Before <strong>bold <emphasis>nested</emphasis></strong><!-- retained --> after <a l:href="#note" type="note">1</a>.</p><empty-line/><p>Image <image l:href="#image"/></p><table><tr><th>Heading</th><td>Cell <strong>bold</strong></td></tr></table></section></body>
  <body name="notes"><section id="note"><p>Note</p></section></body>
  <binary id="image" content-type="image/png">iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+aL5sAAAAASUVORK5CYII=</binary>
</FictionBook>
"@
        [IO.File]::WriteAllText($inputFile, $fixture, [Text.UTF8Encoding]::new($false))
        $env:FBE_NEXT_TEST_SCENARIO = $scenario
        $env:FBE_NEXT_TRACE = '1'
        $null = New-IsolatedFbeSettingsSeed -Isolation $run -StartupScriptsDirectory (Join-Path $run.Root 'empty-scripts')
        $arguments = @('--portable', '-b', ('"{0}"' -f $report), ('"{0}"' -f $inputFile))
        $process = Start-Process $run.Exe -ArgumentList $arguments -WorkingDirectory $run.Runtime -WindowStyle Hidden -PassThru
        $exit = Wait-IsolatedFbeProcess -Process $process -Isolation $run -Scenario $scenario -Report $report -TimeoutSeconds 90
        $result = if (Test-Path -LiteralPath $report) { (Get-Content -LiteralPath $report -Raw).Trim() } else { '' }
        $trace = @(Get-ChildItem -LiteralPath (Join-Path $run.DataPath 'Diagnostics') -Filter 'fbe-trace-*.log' -File | ForEach-Object { Get-Content -LiteralPath $_.FullName })
        # One proved read-only snapshot, one forced legacy snapshot, then
        # automatically selected and forced legacy snapshots of noncanonical B.
        $paths = @($trace | Select-String 'code=T30[67];' | ForEach-Object { [regex]::Match($_.Line, 'code=(T30[67]);').Groups[1].Value })
        if ($exit -ne 0 -or $result -ne 'parity=1' -or ($paths -join ',') -ne 'T306,T307,T307,T307') {
            throw "$scenario failed with exit code $exit. $result; paths=$($paths -join ',')"
        }
        [xml]$canonical = Get-Content -LiteralPath "$report.canonical-optimized.fb2" -Raw
        [xml]$fallback = Get-Content -LiteralPath "$report.fallback.fb2" -Raw
        $ns = [Xml.XmlNamespaceManager]::new($canonical.NameTable)
        $ns.AddNamespace('fb','http://www.gribuser.ru/xml/fictionbook/2.0')
        $fallbackNs = [Xml.XmlNamespaceManager]::new($fallback.NameTable)
        $fallbackNs.AddNamespace('fb','http://www.gribuser.ru/xml/fictionbook/2.0')
        if (($canonical.SelectSingleNode('//fb:binary[@id="image"]',$ns).InnerText -replace '\s','') -ne 'iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+aL5sAAAAASUVORK5CYII=' -or
            $fallback.SelectSingleNode('//fb:p[@id="probe-paragraph"]/fb:strong',$fallbackNs).InnerText -ne 'Fallback formatting') {
            throw 'Recovery parity fixture lost its attachment or required normalization.'
        }
        $passed = $true
        Write-Host "$scenario PASS"
    } finally {
        Complete-IsolatedFbeRuntime -Isolation $run -Passed $passed
    }
} finally {
    foreach ($name in $variables) { [Environment]::SetEnvironmentVariable($name, $previous[$name]) }
}
