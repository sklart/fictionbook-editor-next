# Infrastructure regression, without editor or GUI invocation.
[CmdletBinding()]
param([string]$OutputDirectory = (Join-Path $PSScriptRoot '../../out/tests/runtime-report-contract'))
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeReportChecks.ps1')
. (Join-Path $PSScriptRoot 'SourceMemoryReport.ps1')
$directory = Join-Path $OutputDirectory ([guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $directory | Out-Null
function Must-Reject([string]$Name,[scriptblock]$Probe) {
    $rejected=$false
    try { & $Probe | Out-Null } catch { $rejected=$true; Write-Host "$Name rejected: $($_.Exception.Message)" }
    if (!$rejected) { throw "Invalid synthetic report was accepted: $Name" }
}
foreach ($suite in 'xmlSearchNative','xmlCount') {
    $ids = @(Get-FbeExpectedRuntimeIds $suite)
    $value = if ($suite -eq 'xmlSearchNative') { '1' } else { 'PASS' }
    $valid = @($ids | ForEach-Object { "$_=$value" })
    Assert-FbeRuntimeCheckLines -Suite $suite -Lines $valid -PassingValue $value -ExitCode 0
    Must-Reject "$suite missing-last" {
        Assert-FbeRuntimeCheckLines -Suite $suite -Lines @($valid[0..($valid.Count-2)]) -PassingValue $value -ExitCode 0
    }
    Must-Reject "$suite duplicate-instead-of-last" {
        Assert-FbeRuntimeCheckLines -Suite $suite -Lines (@($valid[0..($valid.Count-2)]) + $valid[0]) -PassingValue $value -ExitCode 0
    }
    Must-Reject "$suite unknown" {
        Assert-FbeRuntimeCheckLines -Suite $suite -Lines (@($valid[0..($valid.Count-2)]) + "unknown=$value") -PassingValue $value -ExitCode 0
    }
    Must-Reject "$suite fail-row" {
        Assert-FbeRuntimeCheckLines -Suite $suite -Lines (@($valid[0..($valid.Count-2)]) + "$($ids[-1])=0") -PassingValue $value -ExitCode 0
    }
    Must-Reject "$suite process-exit-17" {
        Assert-FbeRuntimeCheckLines -Suite $suite -Lines $valid -PassingValue $value -ExitCode 17
    }
    Must-Reject "$suite missing-exit" {
        Assert-FbeRuntimeCheckLines -Suite $suite -Lines $valid -PassingValue $value -ExitCode $null
    }
    Must-Reject "$suite string-exit" {
        Assert-FbeRuntimeCheckLines -Suite $suite -Lines $valid -PassingValue $value -ExitCode '0'
    }
    if ($suite -eq 'xmlSearchNative') {
        Must-Reject 'xmlSearchNative historical-minimum-25' {
            Assert-FbeRuntimeCheckLines -Suite $suite -Lines @($valid[0..24]) -PassingValue $value -ExitCode 0
        }
    }
}
foreach ($suite in 'prereleaseP0Fast','prereleaseP0Full','binaryDirty') {
    $ids = @(Get-FbeExpectedRuntimeIds $suite)
    $rows = @($ids | ForEach-Object { [pscustomobject]@{id=$_;status='PASS';exitCode=0;logSha256=('a'*64)} })
    Assert-FbeCompletedRunRecords -Rows $rows -Expected $ids -Suite $suite
    Must-Reject "$suite missing" { Assert-FbeCompletedRunRecords -Rows @($rows[0..($rows.Count-2)]) -Expected $ids -Suite $suite }
    Must-Reject "$suite duplicate" { Assert-FbeCompletedRunRecords -Rows (@($rows[0..($rows.Count-2)])+$rows[0]) -Expected $ids -Suite $suite }
    $bad = @($rows | ConvertTo-Json | ConvertFrom-Json)
    $bad[-1].status = 'RUNNING'
    Must-Reject "$suite incomplete" { Assert-FbeCompletedRunRecords -Rows $bad -Expected $ids -Suite $suite }
    $bad[-1].status='PASS';$bad[-1].exitCode=17
    Must-Reject "$suite bad-code" { Assert-FbeCompletedRunRecords -Rows $bad -Expected $ids -Suite $suite }
    $bad[-1].exitCode=$null
    Must-Reject "$suite missing-code" { Assert-FbeCompletedRunRecords -Rows $bad -Expected $ids -Suite $suite }
    $bad[-1].exitCode='0'
    Must-Reject "$suite string-code" { Assert-FbeCompletedRunRecords -Rows $bad -Expected $ids -Suite $suite }
    $bad[-1].exitCode=0;$bad[-1].logSha256=''
    Must-Reject "$suite missing-log-hash" { Assert-FbeCompletedRunRecords -Rows $bad -Expected $ids -Suite $suite }
}

$runId = 'a' * 32
$fixtureHash = 'b' * 64
$header = 'phase','elapsed_ms','private_bytes','working_set_bytes','committed_bytes','reserved_bytes','source_bytes','source_lines','undo_selection_history','run_id','fixture_sha256' -join "`t"
function New-MemoryRow([string]$Name, [bool]$Table, [string]$Elapsed, [string]$Undo) {
    $metrics = if ($Table) { '0','0','0','0' } else { '1048576','2097152','3145728','4194304' }
    $sourceBytes=if ($Name -in 'undo-selection-history-10000-edits','redo-all-10000-edits') { '1058576' } else { '1048576' }
    return (@($Name,$Elapsed) + $metrics + @($sourceBytes,'10000',$Undo,$runId,$fixtureHash)) -join "`t"
}
function New-Profile([string]$Scenario,[bool]$Refresh,[string]$Undo) {
    $phases = @('source preparation started')
    if ($Refresh) {
        $phases += @('source projection needs buffer refresh','serialized source preparation','UTF-8 size calculation',
            'SCI_CLEARALL','line count estimation and SCI_ALLOCATELINES','UTF-16 to UTF-8 conversion','SCI_APPENDTEXT',
            'structural selection mapping','selection restoration')
    } else {
        $phases += @('source projection still current','serialized source preparation')
    }
    $phases += 'SCI_EMPTYUNDOBUFFER'
    foreach ($phase in $phases) { New-MemoryRow "showsource-${Scenario}:$phase" $false '0.125' $Undo }
}
function New-MemoryFixture([bool]$Cycles,[string]$Undo) {
    $header
    New-MemoryRow 'document-open' $false '0' $Undo
    New-Profile 'first' $true $Undo
    New-MemoryRow 'table-source-first:table=0;tr=0;td=0;th=0' $true '10' $Undo
    foreach ($i in 1..5) {
        New-MemoryRow 'table-unchanged-body-source:table=0;tr=0;td=0;th=0' $true '20' $Undo
        New-Profile "unchanged-$i" $false $Undo
    }
    foreach ($phase in @('source-unchanged-body-source-5','source-styled-wrap-word','source-styled-wrap-none',
        'fold-all','expand-all','find-section-1000','replace-section-same-text-100','navigate-source-lines-1000',
        'undo-selection-history-10000-edits','undo-all-10000-edits','redo-all-10000-edits',
        'matched-tags-10000-positions','matched-tags-50000-positions','matched-tags-100000-positions')) {
        New-MemoryRow $phase $false '30' $Undo
    }
    if ($Cycles) {
        foreach ($i in 1,10,50,100) {
            New-MemoryRow "body-source-cycle-$i" $false '40' $Undo
            New-MemoryRow 'table-body-source:table=0;tr=0;td=0;th=0' $true '40' $Undo
        }
    }
}
$path = Join-Path $directory 'memory.tsv'
$argsForRead = @{Path=$path;ExitCode=0;RunId=$runId;FixtureSha256=$fixtureHash;UndoSelectionHistory='on';StartedUtc=[datetime]::UtcNow.AddSeconds(-1)}
foreach ($cycles in $false,$true) {
    foreach ($undo in 'on','off') {
        New-MemoryFixture $cycles $(if ($undo -eq 'on') { '1' } else { '0' }) | Set-Content -LiteralPath $path -Encoding utf8
        $argsForRead.UndoSelectionHistory=$undo
        $rows = @(Read-FbeSourceMemoryReport @argsForRead -RunViewCycles:$cycles)
        if ($rows[1].elapsed_ms -ne 0.125) { throw 'Sub-millisecond profile precision was lost.' }
    }
}
$argsForRead.UndoSelectionHistory = 'on'
$validMemory = @(New-MemoryFixture $true '1')
function Write-Probe([string[]]$Lines) { $Lines | Set-Content -LiteralPath $path -Encoding utf8 }
Write-Probe $validMemory[0..($validMemory.Count-2)]
Must-Reject 'memory truncated-exit-zero' { Read-FbeSourceMemoryReport @argsForRead -RunViewCycles }
Write-Probe ($validMemory[0..($validMemory.Count-2)] + $validMemory[-2])
Must-Reject 'memory duplicate-phase' { Read-FbeSourceMemoryReport @argsForRead -RunViewCycles }
Write-Probe ($validMemory -replace '(?<=\t)1048576(?=\t)','NaN')
Must-Reject 'memory invalid-number' { Read-FbeSourceMemoryReport @argsForRead -RunViewCycles }
Write-Probe ($validMemory -replace '(?<=\t)1058576(?=\t)','1048576')
Must-Reject 'memory incomplete ten thousand edits' { Read-FbeSourceMemoryReport @argsForRead -RunViewCycles }
Write-Probe ($validMemory -replace $runId,('c'*32))
Must-Reject 'memory foreign-run' { Read-FbeSourceMemoryReport @argsForRead -RunViewCycles }
Write-Probe ($validMemory -replace $fixtureHash,('c'*64))
Must-Reject 'memory foreign-fixture' { Read-FbeSourceMemoryReport @argsForRead -RunViewCycles }
Write-Probe $validMemory
Must-Reject 'memory foreign-mode' { Read-FbeSourceMemoryReport @argsForRead }
$argsForRead.ExitCode=17
Must-Reject 'memory existing-report-child-exit-17' { Read-FbeSourceMemoryReport @argsForRead -RunViewCycles }
$argsForRead.ExitCode=0
$argsForRead.StartedUtc=[datetime]::UtcNow.AddMinutes(1)
Must-Reject 'memory stale-report' { Read-FbeSourceMemoryReport @argsForRead -RunViewCycles }
Assert-FbeBinaryDirtyState -Case read -State 'clean-before=1 changed=0 saved=0 save-failed=0 clean-after=1' -ExitCode 0
Assert-FbeBinaryDirtyState -Case reentrant-save -State 'clean-before=1 changed=1 saved=1 save-failed=0 clean-after=0' -ExitCode 0
Assert-FbeBinaryDirtyState -Case save-error -State 'clean-before=1 changed=1 saved=0 save-failed=1 clean-after=0' -ExitCode 0
Assert-FbeBinaryDirtyState -Case replace -State 'clean-before=1 changed=1 saved=1 save-failed=0 clean-after=1' -ExitCode 0
Must-Reject 'binary dirty false clean PASS' { Assert-FbeBinaryDirtyState -Case save-error -State 'clean-before=1 changed=1 saved=1 save-failed=0 clean-after=1' -ExitCode 0 }
Must-Reject 'binary dirty wrong child exit' { Assert-FbeBinaryDirtyState -Case read -State 'clean-before=1 changed=0 saved=0 save-failed=0 clean-after=1' -ExitCode 17 }
Must-Reject 'binary dirty missing child exit' { Assert-FbeBinaryDirtyState -Case read -State 'clean-before=1 changed=0 saved=0 save-failed=0 clean-after=1' -ExitCode $null }
Write-Host "Synthetic runtime report validations passed. Evidence: $directory"
