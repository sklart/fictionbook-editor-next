[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateSet('Address','Undefined')][string]$Sanitizer,
    [ValidateSet('Win32','x64')][string]$Platform='Win32',
    [switch]$Focused,
    [switch]$AllowUserComRegistration,
    [ValidateRange(0,4)][int]$Shard=0
)
$ErrorActionPreference = 'Stop'
# IDs are resolved and checked against the existing release catalog by the runner.
$ids = @(
    'release.fbe-binary-production-roundtrip', 'release.fbe-file-close-runtime',
    'release.fbe-save-decision-runtime', 'release.fbe-malformed-source-fallback-runtime',
    'release.fbe-editor-view-lifecycle-runtime', 'release.fbe-table-attributes-runtime',
    'release.issue64-runtime'
)
$arguments = @{ Sanitizer = $Sanitizer; Platform = $Platform; Contour = if ($Focused) { 'Fast' } else { 'Full' } }
if ($Focused) { $arguments.Id = $ids }
if ($Shard) {
    if ($Focused -or $Sanitizer -ne 'Address' -or $Platform -ne 'x64') { throw 'Sharding is only available for FULL ASan x64.' }
    . (Join-Path $PSScriptRoot 'FullAsanShards.ps1')
    $repositoryRoot = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
    $plan = @(Get-FbeFullAsanShardPlan -RepositoryRoot $repositoryRoot)
    $arguments.Id = $plan[$Shard - 1].ids
    Write-Host "ASan x64 FULL part $Shard/4: $($plan[$Shard - 1].cases.Count) planned invocations."
}
if ($AllowUserComRegistration) { $arguments.AllowUserComRegistration = $true }
$watch = [Diagnostics.Stopwatch]::StartNew()
try { & (Join-Path $PSScriptRoot 'run-sanitizers.ps1') @arguments }
finally {
    $watch.Stop()
    if ($env:GITHUB_STEP_SUMMARY) {
        $scope = if ($Focused) { 'focused (partial selection)' } elseif ($Shard) { "FULL part $Shard/4" } else { 'full' }
        "Sanitizer $Sanitizer runtime: $scope; $([math]::Round($watch.Elapsed.TotalSeconds, 1)) s." | Add-Content -LiteralPath $env:GITHUB_STEP_SUMMARY -Encoding utf8
    }
}
