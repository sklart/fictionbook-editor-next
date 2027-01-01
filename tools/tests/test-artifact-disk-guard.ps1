[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../build/ArtifactTasks.ps1')
$p = Get-FbeArtifactPolicy
$work = [IO.Path]::GetPathRoot($p.Paths.Out)
$system = if ($work -eq 'Z:\') { 'Y:\' } else { 'Z:\' }
$ample = 20GB
$probes = [Collections.Generic.List[string]]::new()
$saved = $env:FBE_ARTIFACT_MIN_FREE_BYTES
try {
    $env:FBE_ARTIFACT_MIN_FREE_BYTES = '0'
    foreach ($case in @(
        @{system=128MB; work=$ample; expected='system.*reserve='},
        @{system=$ample; work=128MB; expected='destination.*estimatedWrite='},
        @{system=$ample; work=-1; expected='available=unknown'},
        @{system=$ample; work=$ample; expected=''}
    )) {
        $failed = $false
        try {
            Assert-FbeArtifactSpace $p Build -SystemPath $system -ReadVolume {
                param($volume)
                if ($volume -eq $system) { $case.system } else { $case.work }
            }
        } catch {
            if (!$case.expected -or $_.Exception.Message -notmatch $case.expected) { throw }
            $failed = $true
        }
        if ($case.expected -and !$failed) { throw "Missing disk refusal: $($case.expected)" }
    }
    Assert-FbeArtifactSpace $p Build -SystemPath $work -Destinations @($p.Paths.Tasks, $p.Paths.Cache) -ReadVolume {
        param($volume)
        $probes.Add($volume)
        $ample
    }
    if ($probes.Count -ne 1 -or $probes[0] -ne $work) { throw 'Coincident destinations were not deduplicated.' }
    Assert-FbeArtifactSpace $p Scratch -ReadVolume { throw 'Scratch must remain available without checking free space.' }
    $env:FBE_ARTIFACT_MIN_FREE_BYTES = [string][long]::MaxValue
    try { Assert-FbeArtifactSpace $p Build -SystemPath $work -ReadVolume { $ample }; throw 'Override was ignored.' }
    catch { if ($_.Exception.Message -notlike 'Insufficient artifact disk space:*') { throw } }
} finally { $env:FBE_ARTIFACT_MIN_FREE_BYTES = $saved }
Write-Host 'Artifact disk guard PASS: system, destination, unavailable, deduplicated, ample, light cleanup and upward-only override.'
