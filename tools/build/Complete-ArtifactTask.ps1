[CmdletBinding()]
param([switch]$DryRun, [switch]$Hook)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ArtifactTasks.ps1')
$request = if ($Hook) { [Console]::In.ReadToEnd() | ConvertFrom-Json -ErrorAction Stop }
try {
    $policy = Get-FbeArtifactPolicy
    $recovery = @(Invoke-FbeArtifactRecovery $policy -DryRun:$DryRun)
    if (!$env:FBE_RUNTIME_ISOLATION_ROOT -and [IO.Directory]::Exists($policy.Paths.Runtime)) {
        . (Join-Path $PSScriptRoot '../tests/RuntimeTestIsolation.ps1')
        # The runtime finalizer writes evidence locations with Write-Host.
        # Keep the hook's stdout a single JSON object.
        $recovery += @(Remove-AbandonedIsolatedFbeRuntimes -PassThru -DryRun:$DryRun 6>$null)
    }
    if (!$DryRun) { Invoke-FbeArtifactRetention $policy }
    $statuses = @($recovery | ForEach-Object { $_.status })
    $status = if ($statuses -contains 'DEFERRED') { 'DEFERRED' }
        elseif ($statuses -contains 'WOULD_CLEAN') { 'WOULD_CLEAN' }
        elseif ($recovery.Count) { 'PASS' }
        else { 'NOTHING_TO_CLEAN' }
    $files = 0L
    $bytes = 0L
    foreach ($item in $recovery) {
        $files += [long]$item['files']
        $bytes += [long]$item['bytes']
    }
    $summary = [ordered]@{ cleanup = $status; files = $files; bytes = $bytes; tasks = $recovery }
} catch { $summary = @{ cleanup = 'FAIL'; reason = $_.Exception.Message } }
if ($Hook) {
    $json = $summary | ConvertTo-Json -Depth 5 -Compress
    if ($summary.cleanup -in 'DEFERRED','FAIL' -and !$request.stop_hook_active) {
        @{ decision='block'; reason="FBE artifact cleanup requires a receipt check. Report the verified status and any outstanding path: $json" } |
            ConvertTo-Json -Compress
    } else {
        @{ systemMessage="FBE artifact cleanup: $json" } | ConvertTo-Json -Compress
    }
} else {
    $summary | ConvertTo-Json -Depth 5 -Compress
    if ($summary.cleanup -eq 'FAIL') { exit 1 }
}
