$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'PvsStudioChunk.ps1')
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$first = @{ file = Join-Path $root 'src/first.cpp'; arguments = @('/DFIRST') }
$second = @{ file = Join-Path $root 'src/first.cpp'; arguments = @('/DSECOND') }
$commands = @($first, $second)
$progress = @('[ 0%] Analyzing: src\first.cpp', '[ 50%] Analyzing: src/first.cpp')
function Assert-Equal($Actual, $Expected, [string]$Case) {
    if ($Actual -cne $Expected) { throw "${Case}: expected '$Expected', got '$Actual'." }
}
function Evaluate($Lines = $progress, $Diagnostics = @(), $Status = 0, $Report = $true) {
    Get-FbePvsChunkResult -Root $root -Commands $commands -ProgressLines $Lines `
        -DiagnosticLines $Diagnostics -ExitCode $Status -HasReport $Report
}
$ok = Evaluate
Assert-Equal $ok.status 'PASS' 'both commands for one path'
Assert-Equal $ok.started 2 'two starts, one source path'
Assert-Equal (Evaluate @($progress[0])).status 'FAIL' 'one compilation invocation missing'
Assert-Equal (Evaluate ($progress + $progress[0])).status 'FAIL' 'extra invocation cannot replace an expected invocation'
Assert-Equal (Evaluate ($progress + '[ 75%] Analyzing: src/other.cpp')).status 'FAIL' 'unexpected input'
Assert-Equal (Evaluate $progress @() 2).status 'PASS' 'license-expiration notice alone'
Assert-Equal (Evaluate $progress @() 0 $false).status 'FAIL' 'missing report'
Assert-Equal (Evaluate $progress @('invalid diagnostics')).status 'FAIL' 'corrupt report'
$timeout = '{"code":"V006","level":0,"message":"File timeout","positions":[{"file":"src/first.cpp"}]}'
Assert-Equal (Evaluate $progress @($timeout)).status 'FAIL' 'V006 with successful analyzer exit'
$ordinary = '{"code":"V1048","level":2,"message":"Test warning","positions":[{"file":"src/first.cpp"}]}'
Assert-Equal (Evaluate $progress @($ordinary)).status 'PASS' 'ordinary diagnostic retains analysis completion'

$initial = Get-FbePvsRunResult -Units 4 -Chunks @()
Assert-Equal $initial.status 'INCOMPLETE' 'checkpoint before starting the analyzer'
Assert-Equal $initial.passedCommands 0 'empty checkpoint confirms no work'
$checkpoint = Get-FbePvsRunResult -Units 4 -Chunks @($ok)
Assert-Equal $checkpoint.status 'INCOMPLETE' 'interruption after a passing chunk'
Assert-Equal $checkpoint.processedCommands 2 'partial checkpoint preserves processed command count'
Assert-Equal $checkpoint.started 2 'partial checkpoint preserves started command count'
Assert-Equal $checkpoint.exitCode $null 'an interruption is not an analyzer exit'
$clean = Get-FbePvsRunResult -Units 4 -Chunks @($ok, $ok)
Assert-Equal $clean.status 'PASS' 'all commands analyzed'
Assert-Equal $clean.exitCode 0 'complete successful exit'
$failed = Get-FbePvsRunResult -Units 4 -Chunks @($ok, (Evaluate $progress @($timeout)))
Assert-Equal $failed.status 'FAIL' 'final timeout cannot become a successful run'
Assert-Equal $failed.exitCode 1 'failed coverage overrides a zero native exit'
Assert-Equal $failed.chunks[1].exitCode 0 'original native exit remains available'
Assert-Equal $failed.diagnostics 1 'diagnostic survives an unsuccessful run'
Assert-Equal $failed.passedCommands 2 'failed chunk contributes no passing commands'
Assert-Equal (Get-FbePvsRunResult -Units 4 -Chunks @($ok, (Evaluate $progress @() 128))).exitCode 128 'native failure remains available'
Assert-Equal (Get-FbePvsRunResult -Units 4 -Chunks @($ok, (Evaluate $progress @() 2))).exitCode 2 'complete run retains license expiry notice'
Assert-Equal (Get-FbePvsRunResult -Units 2 -Chunks @($ok, $ok)).status 'FAIL' 'extra command count cannot pass'

Write-Host 'PVS-Studio chunk and coverage contract passed.'
