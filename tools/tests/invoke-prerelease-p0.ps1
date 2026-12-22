[CmdletBinding()]
param([Parameter(Mandatory)][string]$FbeExe, [switch]$Full, [string]$OutputDirectory)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
. (Join-Path $PSScriptRoot 'RuntimeReportChecks.ps1')
. (Join-Path $PSScriptRoot '../build/PeBinaryMetrics.ps1')
$requestedExe = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($FbeExe)
$platform = $null
if (-not $OutputDirectory) { $OutputDirectory = Join-Path (Split-Path (Split-Path $requestedExe)) 'tests/prerelease-p0' }
$OutputDirectory = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
$run = Join-Path $OutputDirectory ([DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss') + '-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $run -Force | Out-Null
$summaryPath = Join-Path $run 'summary.json'
$summary = [ordered]@{ schemaVersion=2; runId=(Split-Path -Leaf $run); platform=$platform; sha=$null; executable=$requestedExe; executableSha256=$null; contour=if($Full){'FULL'}else{'FAST'}; status='RUNNING'; results=@() }
function Write-Summary { $temporary="$summaryPath.pending"; $summary | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $temporary -Encoding utf8; Move-Item -LiteralPath $temporary -Destination $summaryPath -Force }
function Invoke-P0([string]$id, [string]$script, [string[]]$extra = @()) {
    $log = Join-Path $run ($id + '.log')
    $summary.results += [ordered]@{ id=$id; status='RUNNING'; log=$log; exitCode=$null; logSha256=$null; logBytes=$null; elapsedSeconds=$null }
    $clock=[Diagnostics.Stopwatch]::StartNew()
    Write-Summary
    & (Get-Process -Id $PID).Path -NoProfile -File (Join-Path $PSScriptRoot $script) -FbeExe $exe @extra *> $log
    $code = $LASTEXITCODE
    $summary.results[-1].exitCode=$code
    $summary.results[-1].elapsedSeconds=$clock.Elapsed.TotalSeconds
    if (Test-Path -LiteralPath $log -PathType Leaf) { $summary.results[-1].logSha256=(Get-FileHash -LiteralPath $log).Hash; $summary.results[-1].logBytes=(Get-Item -LiteralPath $log).Length }
    if ($code -ne 0 -or -not (Test-Path -LiteralPath $log -PathType Leaf) -or (Get-Item -LiteralPath $log).Length -eq 0) {
        $summary.results[-1].status='FAIL'; Write-Summary
        throw "P0 $id failed or did not report (exit $code); see $log"
    }
    if ($id -eq 'binary-dirty') {
        $nestedPath = Join-Path $run 'binary-dirty/summary.json'
        $nested = Get-Content -LiteralPath $nestedPath -Raw | ConvertFrom-Json
        if ($nested.runId -cne $summary.runId -or $nested.executableSha256 -ine $summary.executableSha256 -or $nested.platform -cne $platform -or $nested.contour -cne 'FULL' -or $nested.status -cne 'PASS') { throw 'Wrong nested binary-dirty summary identity or status.' }
        Assert-FbeCompletedRunRecords -Rows $nested.results -Expected @(Get-FbeExpectedRuntimeIds 'binaryDirty') -Suite 'binaryDirty'
        foreach ($child in $nested.results) {
            $expectedLog=Join-Path (Split-Path -Parent $nestedPath) ($child.id+'.txt')
            if ($child.log -ne $expectedLog -or !(Test-Path -LiteralPath $expectedLog -PathType Leaf) -or $child.logBytes -le 0 -or (Get-Item -LiteralPath $expectedLog).Length -ne $child.logBytes -or (Get-FileHash -LiteralPath $expectedLog).Hash -ine $child.logSha256) { throw "Invalid nested binary-dirty evidence: $($child.id)" }
        }
        $summary.results[-1].nestedSummary=$nestedPath
        $summary.results[-1].nestedSummarySha256=(Get-FileHash -LiteralPath $nestedPath).Hash
    }
    $summary.results[-1].status='PASS'; Write-Summary
    Write-Host "P0 $id PASS: $log"
}
Write-Summary
try {
    $sha = (& git -C $root rev-parse HEAD).Trim()
    if ($LASTEXITCODE -ne 0 -or $sha -notmatch '^[0-9a-f]{40}$') { throw 'Cannot identify P0 test source SHA.' }
    $summary.sha = $sha
    if ($env:GITHUB_SHA -and $sha -ne $env:GITHUB_SHA) { throw 'P0 source SHA does not match the CI commit.' }
    $exe = (Resolve-Path -LiteralPath $FbeExe).Path
    $summary.executable = $exe
    $machine = (Get-FbePeMetrics -Path $exe).machine
    $platform = if($machine -eq '0x014c'){'Win32'}elseif($machine -eq '0x8664'){'x64'}else{throw "Unknown FBE machine $machine"}
    $summary.platform = $platform
    & git -C $root -c diff.ignoreSubmodules=all diff --quiet HEAD --
    if ($LASTEXITCODE -ne 0) { throw 'P0 source worktree has tracked changes; commit or use a clean checkout.' }
    $provenance = Join-Path (Split-Path (Split-Path $exe)) 'build-provenance/CommonCore-Release.json'
    if (-not (Test-Path -LiteralPath $provenance -PathType Leaf)) { throw 'P0 executable build provenance is missing.' }
    $build = Get-Content -LiteralPath $provenance -Raw | ConvertFrom-Json
    $exeHash = (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash
    $summary.executableSha256 = $exeHash.ToLowerInvariant()
    if ($build.platform -ne $platform -or $build.gitCommit -ne $sha -or $build.artifacts.'FBE.exe'.sha256 -ne $exeHash) { throw 'P0 executable does not match the source SHA and build provenance.' }
    if ($Full) { Invoke-P0 'issue72-full' 'test-fbe-issue72-runtime.ps1' }
    Invoke-P0 'issue72-history' 'test-fbe-issue72-runtime.ps1' @('-CaseName','subtitle-strong-p','-History')
    $saveCases = @(@('normal-save','valid'), @('normal-save','nested'), @('normal-save-as','nested'), @('save','valid'))
    if ($Full) { $saveCases += @(@('normal-save-as','valid'), @('save','nested'), @('save-as','valid'), @('save-as','nested')) }
    foreach ($entry in $saveCases) { Invoke-P0 "issue72-$($entry[0])-$($entry[1])" 'test-fbe-issue72-save-runtime.ps1' @('-Case',$entry[1],'-Operation',$entry[0]) }
    if ($Full) { foreach ($prior in @('source','validate')) { Invoke-P0 "issue72-after-$prior" 'test-fbe-issue72-save-runtime.ps1' @('-Case','nested','-Operation','normal-save','-After',$prior) } }
    foreach ($case in @('body','description')) { Invoke-P0 "save-timer-save-$case" 'test-fbe-save-timer-runtime.ps1' @('-Case',$case,'-Operation','save') }
    if ($Full) { foreach ($case in @('body','description')) { Invoke-P0 "save-timer-save-as-$case" 'test-fbe-save-timer-runtime.ps1' @('-Case',$case,'-Operation','save-as') } }
    if ($Full) { foreach ($case in @('body','description')) { Invoke-P0 "save-hook-$case" 'test-fbe-save-timer-runtime.ps1' @('-Case',$case,'-Hook') } }
    Invoke-P0 'recovery-history' 'test-fbe-recovery-history-runtime.ps1' @('-Case','links')
    if ($Full) {
        foreach ($case in @('binary','write-error','source-invalid')) { Invoke-P0 "recovery-$case" 'test-fbe-recovery-history-runtime.ps1' @('-Case',$case) }
        Invoke-P0 'binary-dirty' 'test-fbe-binary-dirty-runtime.ps1' @('-ResultsPath',(Join-Path $run 'binary-dirty/summary.json'),'-RunId',$summary.runId)
    } else {
        foreach ($case in @('save-error','reentrant-save')) { Invoke-P0 "binary-$case" 'test-fbe-binary-dirty-runtime.ps1' @('-Case',$case) }
    }
    Invoke-P0 'reentrant-close' 'test-fbe-reentrant-close-runtime.ps1'
    Invoke-P0 'description-script-save' 'test-fbe-script-form-dirty-runtime.ps1' @('-SaveFirst')
    $expectedSuite=if($Full){'prereleaseP0Full'}else{'prereleaseP0Fast'}
    Assert-FbeCompletedRunRecords -Rows $summary.results -Expected @(Get-FbeExpectedRuntimeIds $expectedSuite) -Suite $expectedSuite
    $summary.status='PASS'; Write-Summary
} catch {
    if ($summary.results.Count -gt 0 -and $summary.results[-1].status -eq 'RUNNING') { $summary.results[-1].status='FAIL' }
    $summary.status='FAIL'; $summary.error=$_.ToString(); Write-Summary
    throw
}
Write-Host "P0 summary: $summaryPath"
