[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$library = (Resolve-Path (Join-Path $PSScriptRoot '../build/ArtifactTasks.ps1')).Path
. $library
$policy = Get-FbeArtifactPolicy
$shell = (Get-Process -Id $PID).Path

function Assert-Probe([bool]$Condition, [string]$Message) {
    if (!$Condition) { throw $Message }
}

function Start-ArtifactProbe([string]$Path) {
    $start = [Diagnostics.ProcessStartInfo]::new($shell)
    foreach ($arg in @('-NoProfile','-NonInteractive','-File',$Path)) { $start.ArgumentList.Add($arg) }
    foreach ($key in @('FBE_ARTIFACT_TASK_ID','FBE_ARTIFACT_TASK_TOKEN','FBE_ARTIFACT_BUILD_LOCK')) {
        $null = $start.Environment.Remove($key)
    }
    [Diagnostics.Process]::Start($start)
}

function Write-ArtifactProbe([string]$Parent, [string]$Name, [string]$Body) {
    $path = Join-Path $Parent "$Name.ps1"
    [IO.File]::WriteAllText($path, $Body)
    $path
}

function Read-ArtifactProbePath([string]$Signal, $Worker) {
    $deadline = [DateTime]::UtcNow.AddSeconds(12)
    do {
        if ([IO.File]::Exists($Signal)) {
            $path = [IO.File]::ReadAllText($Signal)
            if ([IO.File]::Exists((Join-Path $path 'temporary.txt'))) { return $path }
        }
        if ($Worker.HasExited) { throw 'Worker exited before publishing its test fixture.' }
        Start-Sleep -Milliseconds 50
    } while ([DateTime]::UtcNow -lt $deadline)
    throw "No worker signal: $Signal"
}

Invoke-FbeArtifactTask -Name artifact-lifecycle-test -Kind Scratch -Operation {
    $fixture = Join-Path $env:TEMP 'fixture'
    [IO.Directory]::CreateDirectory($fixture) | Out-Null
    $quotedLib = $library.Replace("'", "''")
    $prefix = '$ErrorActionPreference = ''Stop''' + "`n. '$quotedLib'`n"
    $workers = [Collections.Generic.List[Diagnostics.Process]]::new()
    try {
        $body = @'
Invoke-FbeArtifactTask -Name probe -Kind Scratch -Operation {
    [IO.File]::WriteAllText((Join-Path $env:TEMP 'temporary.txt'), 'fixture')
    [IO.File]::WriteAllText((Join-Path $PSScriptRoot 'NAME.path'), $env:TEMP)
    ACTION
}
exit $LASTEXITCODE
'@
        $success = Start-ArtifactProbe (Write-ArtifactProbe $fixture success ($prefix + $body.Replace('NAME','success').Replace('ACTION',"[IO.File]::WriteAllText((Join-Path `$PSScriptRoot 'protected.txt'), 'receipt')")))
        $workers.Add($success)
        Assert-Probe ($success.WaitForExit(12000) -and $success.ExitCode -eq 0) 'Success probe failed.'
        $successPath = [IO.File]::ReadAllText((Join-Path $fixture 'success.path'))
        Assert-Probe (![IO.Directory]::Exists($successPath) -and [IO.File]::Exists((Join-Path $fixture 'protected.txt'))) 'Success did not finalize or removed the protected result.'

        $failure = Start-ArtifactProbe (Write-ArtifactProbe $fixture failure ($prefix + $body.Replace('NAME','failure').Replace('ACTION','$global:LASTEXITCODE = 37')))
        $workers.Add($failure)
        Assert-Probe ($failure.WaitForExit(12000) -and $failure.ExitCode -eq 37) 'The original failure exit code was lost.'
        $failurePath = [IO.File]::ReadAllText((Join-Path $fixture 'failure.path'))
        Assert-Probe (![IO.Directory]::Exists($failurePath)) 'Failure left task scratch.'

        $wait = "while (![IO.File]::Exists((Join-Path `$PSScriptRoot 'release.NAME'))) { Start-Sleep -Milliseconds 50 }"
        $parallel = @{}
        foreach ($name in 'first','second') {
            $worker = Start-ArtifactProbe (Write-ArtifactProbe $fixture $name ($prefix + $body.Replace('ACTION',$wait).Replace('NAME',$name)))
            $workers.Add($worker)
            $parallel[$name] = @{ Worker=$worker; Path=(Read-ArtifactProbePath (Join-Path $fixture "$name.path") $worker) }
        }
        Assert-Probe ($parallel.first.Path -ne $parallel.second.Path) 'Parallel tasks share a directory.'
        [IO.File]::WriteAllText((Join-Path $fixture 'release.first'), '')
        Assert-Probe ($parallel.first.Worker.WaitForExit(12000) -and !$parallel.first.Worker.ExitCode) 'First task did not finish.'
        Assert-Probe (![IO.Directory]::Exists($parallel.first.Path) -and [IO.Directory]::Exists($parallel.second.Path)) 'One task changed the other task.'
        $parallel.second.Worker.Kill()
        $parallel.second.Worker.WaitForExit()
        Assert-Probe ([IO.Directory]::Exists($parallel.second.Path)) 'Forced-stop fixture is missing.'
        $recovered = @(Invoke-FbeArtifactRecovery $policy)
        $id = [IO.Path]::GetFileName($parallel.second.Path)
        Assert-Probe (@($recovered | Where-Object { $_.id -eq $id -and $_.status -eq 'PASS' }).Count -eq 1) 'The orphan was not recovered.'
        Assert-Probe (![IO.Directory]::Exists($parallel.second.Path)) 'Orphan files remain.'
        Assert-Probe (!@(Invoke-FbeArtifactRecovery $policy | Where-Object { $_.id -eq $id }).Count) 'Recovery was not idempotent.'

        $jump = "New-Item -ItemType Junction -Path (Join-Path `$env:TEMP 'link') -Target `$PSScriptRoot | Out-Null"
        $junction = Start-ArtifactProbe (Write-ArtifactProbe $fixture junction ($prefix + $body.Replace('NAME','junction').Replace('ACTION',$jump)))
        $workers.Add($junction)
        Assert-Probe ($junction.WaitForExit(12000) -and !$junction.ExitCode) 'Reparse-point probe did not exit.'
        $junctionPath = [IO.File]::ReadAllText((Join-Path $fixture 'junction.path'))
        $link = Join-Path $junctionPath 'link'
        $entry = $null
        try {
            $entry = Get-Item -LiteralPath $link -Force
            Assert-Probe (($entry.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) 'Reparse-point probe did not create its link.'
            $deferred = @(Invoke-FbeArtifactRecovery $policy | Where-Object { $_.id -eq [IO.Path]::GetFileName($junctionPath) })
            Assert-Probe ($deferred.Count -eq 1 -and $deferred[0].status -eq 'DEFERRED' -and
                [IO.File]::Exists((Join-Path $fixture 'protected.txt'))) 'Cleanup followed a junction or did not report it.'
        } finally {
            if ($entry -and ($entry.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
                [IO.Directory]::Delete($link, $false)
            }
        }
        $null = @(Invoke-FbeArtifactRecovery $policy)
        Assert-Probe (![IO.Directory]::Exists($junctionPath)) 'Junction probe scratch remains after verified unlink.'

        $threshold = $env:FBE_ARTIFACT_MIN_FREE_BYTES
        $rejected = $false
        try {
            $env:FBE_ARTIFACT_MIN_FREE_BYTES = [string][long]::MaxValue
            Assert-FbeArtifactSpace $policy Build
        } catch { $rejected = $_.Exception.Message -like 'Insufficient artifact disk space:*' }
        finally { $env:FBE_ARTIFACT_MIN_FREE_BYTES = $threshold }
        Assert-Probe $rejected 'The free-space threshold did not reject the operation.'
        $smallCache = Join-Path $fixture 'cache'
        [IO.Directory]::CreateDirectory($smallCache) | Out-Null
        foreach ($name in 'older','newer') { [IO.File]::WriteAllBytes((Join-Path $smallCache "$name.blob"), [byte[]]::new(8)) }
        [IO.File]::SetLastWriteTimeUtc((Join-Path $smallCache 'older.blob'), [DateTime]::UtcNow.AddDays(-2))
        Limit-FbeArtifactFiles $smallCache '*.blob' 8 0
        Assert-Probe (![IO.File]::Exists((Join-Path $smallCache 'older.blob')) -and [IO.File]::Exists((Join-Path $smallCache 'newer.blob'))) 'The cache limit did not evict the oldest item.'
        [IO.File]::SetLastWriteTimeUtc((Join-Path $smallCache 'newer.blob'), [DateTime]::UtcNow.AddDays(-15))
        Limit-FbeArtifactFiles $smallCache '*.blob' 8 14
        Assert-Probe (![IO.File]::Exists((Join-Path $smallCache 'newer.blob'))) 'The log age limit did not expire an old file.'
    } finally {
        foreach ($worker in $workers) {
            if (!$worker.HasExited) { $worker.Kill(); $worker.WaitForExit() }
            $worker.Dispose()
        }
    }
}
Write-Host 'Artifact lifecycle PASS: success, exit code, parallel ownership, forced-stop recovery, reparse-point safety, idempotency, disk and retention limits.'
