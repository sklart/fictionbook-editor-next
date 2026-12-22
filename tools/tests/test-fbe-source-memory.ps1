<#
.SYNOPSIS
Measures real full-process FBE Source memory for representative FB2 fixtures.

.DESCRIPTION
Each fixture is opened twice: normal Undo selection history and disabled (-u).
FBE writes process-memory checkpoints itself, so the measurements include the
DOM, UI, Source serialization, Scintilla styling and matched-tag traversal.
#>
[CmdletBinding()]
param(
    [ValidateSet(1, 5, 20, 50, 100)]
    [int[]]$SizesMiB = @(1, 5, 20, 50),

    [string]$FbeExe = (Join-Path $PSScriptRoot '..\..\out\Release\FBE.exe'),

    [string]$OutputDirectory = (Join-Path $PSScriptRoot '..\..\out\tests\fbe-source-memory'),

    [ValidateRange(30, 1800)]
    [int]$TimeoutSeconds = 600,

    [switch]$RunViewCycles,
    [switch]$VerifyUndo
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
. (Join-Path $PSScriptRoot 'SourceMemoryReport.ps1')
. (Join-Path $PSScriptRoot '../build/PeBinaryMetrics.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) { Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs') }
$fixtureGenerator = Join-Path $PSScriptRoot 'new-fb2-memory-fixture.ps1'
$FbeExe = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($FbeExe)
$OutputDirectory = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)

if (-not (Test-Path -LiteralPath $FbeExe -PathType Leaf)) {
    throw "FBE executable was not found: $FbeExe"
}
$OutputDirectory = Join-Path $OutputDirectory ([DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss')+'-'+[guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null
$actualExeHash=(Get-FileHash -LiteralPath $FbeExe).Hash
$machine=(Get-FbePeMetrics -Path $FbeExe).machine

$summary = [System.Collections.Generic.List[object]]::new()
foreach ($sizeMiB in $SizesMiB) {
    $fixture = Join-Path $OutputDirectory ("fixture-{0}MiB.fb2" -f $sizeMiB)
    & $fixtureGenerator -SizeMiB $sizeMiB -OutputPath $fixture
    $fixtureHash=(Get-FileHash -LiteralPath $fixture).Hash.ToLowerInvariant()

    foreach ($undoSelectionHistory in @('on', 'off')) {
        $report = Join-Path $OutputDirectory ("fbe-{0}MiB-undo-{1}.tsv" -f $sizeMiB, $undoSelectionHistory)
        $runId=[guid]::NewGuid().ToString('N')
        $iso=New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'source-memory'
        $desktop=$null; $process=$null; $passed=$false; $exitCode=$null; $started=[DateTime]::UtcNow
        $meta=[ordered]@{ runId=$runId; executable=$FbeExe; executableSha256=$actualExeHash; machine=$machine; fixture=$fixture; fixtureSha256=$fixtureHash; fixtureBytes=(Get-Item -LiteralPath $fixture).Length; undoSelectionHistory=$undoSelectionHistory; runViewCycles=[bool]$RunViewCycles; startedUtc=$started.ToString('o'); exitCode=$null; status='RUNNING' }
        try {
            if ((Get-FileHash -LiteralPath $iso.Exe).Hash -ine $actualExeHash) { throw 'Isolated memory benchmark executable does not match the requested binary.' }
            $null=New-IsolatedFbeSettingsSeed -Isolation $iso -StartupScriptsDirectory (Join-Path $iso.Root 'empty-scripts')
            $arguments = @('--portable', '-b', $report, $fixture)
            if ($RunViewCycles) { $arguments = @('-c') + $arguments }
            if ($undoSelectionHistory -eq 'off') { $arguments = @('-u') + $arguments }
            $environment=@{FBE_NEXT_TEST_MODE='1'; FBE_NEXT_TEST_SCENARIO=$null; FBE_SOURCE_MEMORY_RUN_ID=$runId; FBE_SOURCE_MEMORY_FIXTURE_SHA256=$fixtureHash}
            $environment.FBE_SOURCE_MEMORY_VERIFY_UNDO=if($VerifyUndo){'1'}else{$null}
            $meta.verifyUndo=[bool]$VerifyUndo
            foreach ($item in Get-ChildItem Env:FBE_PHASE_D*) { $environment[$item.Name]=$null }
            $desktop=[FbeHiddenWindowsDesktop]::new()
            $inputDesktop=[FbeHiddenWindowsDesktop]::InputDesktopName()
            $started=[DateTime]::UtcNow
            $process=$desktop.Start($iso.Exe,$iso.Runtime,[string[]]$arguments,$environment)
            if (!$process.WaitForExit($TimeoutSeconds*1000)) { $null=Stop-IsolatedRuntimeProcess $process; throw 'FBE Source memory benchmark timed out.' }
            $process.Refresh()
            if (!$process.HasExited) { throw 'FBE Source memory benchmark child process status is unavailable.' }
            $exitCode=$process.ExitCode
            if ($null -eq $exitCode) { throw 'FBE Source memory benchmark child process exit code is unavailable.' }
            if ([FbeHiddenWindowsDesktop]::InputDesktopName() -ne $inputDesktop) { throw 'Input desktop changed.' }
            if ((Get-FileHash -LiteralPath $fixture).Hash -ine $fixtureHash) { throw 'Benchmark modified its input fixture.' }
            $rows=Read-FbeSourceMemoryReport -Path $report -ExitCode $exitCode -RunId $runId -FixtureSha256 $fixtureHash -UndoSelectionHistory $undoSelectionHistory -StartedUtc $started -RunViewCycles:$RunViewCycles
            if ($VerifyUndo) {
                $undoRows=@(Assert-FbeSourceMemoryUndoReport -Path "$report.undo.tsv" -RunId $runId -FixtureSha256 $fixtureHash -MemoryRows $rows)
                $meta.undoReportSha256=(Get-FileHash -LiteralPath "$report.undo.tsv").Hash
                $meta.undoActionCount=$undoRows[1].actions
                $meta.undoCalls=$undoRows[2].calls
                $meta.redoCalls=$undoRows[3].calls
                $meta.cleanupUndoCalls=$undoRows[4].calls
            }
            $passed=$true
        } finally {
            $meta.exitCode=$exitCode; $meta.finishedUtc=[DateTime]::UtcNow.ToString('o'); $meta.status=if($passed){'PASS'}else{'FAIL'}
            if(Test-Path -LiteralPath $report -PathType Leaf){$meta.reportSha256=(Get-FileHash -LiteralPath $report).Hash}
            $meta | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath "$report.json" -Encoding utf8
            if($desktop){$desktop.Dispose()}
            Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
        }
        foreach ($row in $rows) {
            $summary.Add([pscustomobject]@{
                SizeMiB = $sizeMiB
                UndoSelectionHistory = $undoSelectionHistory
                Phase = $row.phase
                ElapsedMs = [decimal]$row.elapsed_ms
                PrivateMiB = [Math]::Round(([Int64]$row.private_bytes) / 1MB, 2)
                WorkingSetMiB = [Math]::Round(([Int64]$row.working_set_bytes) / 1MB, 2)
                CommittedMiB = [Math]::Round(([Int64]$row.committed_bytes) / 1MB, 2)
                ReservedMiB = [Math]::Round(([Int64]$row.reserved_bytes) / 1MB, 2)
                SourceMiB = [Math]::Round(([Int64]$row.source_bytes) / 1MB, 2)
                SourceLines = [Int64]$row.source_lines
            })
        }
    }
}

$summaryPath = Join-Path $OutputDirectory 'summary.tsv'
$summary | Export-Csv -LiteralPath $summaryPath -Delimiter "`t" -NoTypeInformation -Encoding utf8
$summary | Format-Table -AutoSize
Write-Host "Full-process FBE memory benchmark completed: $summaryPath"
