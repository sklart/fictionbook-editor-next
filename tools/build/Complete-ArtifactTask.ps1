[CmdletBinding()]
param([switch]$DryRun, [switch]$Hook, [ValidatePattern('^[0-9a-f]{12}$')][string]$TaskId)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ArtifactTasks.ps1')
$request = @{}
$script:FbeArtifactDeadlineUtc = if ($Hook) { [DateTime]::UtcNow.AddSeconds(17) } else { $null }
$results = [Collections.Generic.List[object]]::new()
try {
    if ($Hook) { $request = [Console]::In.ReadToEnd() | ConvertFrom-Json -AsHashtable -ErrorAction Stop }
    $policy = Get-FbeArtifactPolicy
    if ($TaskId) {
        $path = Join-Path $policy.Paths.Logs "$TaskId.json"
        Assert-FbeArtifactPath $path
        $previous = [IO.File]::ReadAllText($path) | ConvertFrom-Json -AsHashtable -ErrorAction Stop
        if ($previous.id -cne $TaskId -or $previous.cleanup -notin 'PASS','NOTHING_TO_CLEAN','DEFERRED','FAIL') {
            throw 'Invalid task cleanup receipt.'
        }
        $results.Add(@{kind='task-receipt';id=$TaskId;status=$previous.cleanup;files=$previous.files;bytes=$previous.bytes;reason=$previous.reason})
        foreach ($item in @($previous.recovery) + @($previous.retention)) { if ($item) { $results.Add($item) } }
        if ($previous.logRotation.files) {
            $results.Add(@{kind='task-log-rotation';status='PASS';files=$previous.logRotation.files;bytes=$previous.logRotation.bytes})
        }
    }
    $recovery = @(Invoke-FbeArtifactRecovery $policy -DryRun:$DryRun -IncludeProtected)
    if ($TaskId -and @($recovery | Where-Object { $_.id -eq $TaskId -and $_.status -eq 'PASS' }).Count) {
        $results[0].status = 'RECOVERED'
    }
    foreach ($item in $recovery) { $results.Add($item) }
    if (!$env:FBE_RUNTIME_ISOLATION_ROOT -and [IO.Directory]::Exists($policy.Paths.Runtime)) {
        . (Join-Path $PSScriptRoot '../tests/RuntimeTestIsolation.ps1')
        # The runtime finalizer writes evidence locations with Write-Host.
        # Keep the hook's stdout a single JSON object.
        foreach ($item in @(Remove-AbandonedIsolatedFbeRuntimes -PassThru -DryRun:$DryRun 6>$null)) { $results.Add($item) }
    }
    if (!$DryRun) {
        foreach ($item in @(Invoke-FbeArtifactRetention $policy -Report)) { $results.Add($item) }
    }
} catch { $results.Add(@{status='FAIL';reason=$_.Exception.Message}) }
$statuses = @($results | ForEach-Object { $_.status })
$status = if ($statuses -contains 'FAIL') { 'FAIL' }
    elseif ($statuses -contains 'DEFERRED') { 'DEFERRED' }
    elseif ($statuses -contains 'WOULD_CLEAN') { 'WOULD_CLEAN' }
    elseif ($statuses -contains 'PASS') { 'PASS' }
    else { 'NOTHING_TO_CLEAN' }
$files = 0L
$bytes = 0L
foreach ($item in $results) { $files += [long]$item['files']; $bytes += [long]$item['bytes'] }
$summary = [ordered]@{
    cleanup=$status; files=$files; bytes=$bytes; items=$results.ToArray()
    protectedRoots=@('Release/Debug outputs','build and installed tools','explicit acceptance evidence','external paths')
}
if ($Hook) {
    if (!$DryRun -and $request['hook_event_name'] -ceq 'Stop' -and $request['session_id'] -cmatch '^[a-zA-Z0-9_-]{1,80}$') {
        try {
            if ([IO.Path]::GetFullPath($request['cwd']) -ine $policy.Paths.Repository) { throw 'Stop hook cwd does not match the repository.' }
            $id = [guid]::NewGuid().ToString('N').Substring(0,12)
            $receipt = [ordered]@{
                id=$id; task='Codex Stop'; sessionId=$request['session_id']; finishedUtc=[DateTime]::UtcNow.ToString('o')
                cleanup=$summary.cleanup; files=$summary.files; bytes=$summary.bytes
                deferred=@($results | Where-Object status -In 'DEFERRED','FAIL' | Select-Object -First 10)
            }
            Write-FbeArtifactReceipt $policy $receipt
            $summary.files += $receipt.logRotation.files
            $summary.bytes += $receipt.logRotation.bytes
            if ($summary.cleanup -eq 'NOTHING_TO_CLEAN' -and $receipt.logRotation.files) { $summary.cleanup='PASS' }
            $summary.hookReceipt = $id
        } catch {
            $summary.cleanup = 'FAIL'
            $summary.receiptError = $_.Exception.Message
        }
    }
    $compact = [ordered]@{
        cleanup=$summary.cleanup; files=$summary.files; bytes=$summary.bytes
        receipt=$summary['hookReceipt']; receiptError=$summary['receiptError']
        unresolved=@($results | Where-Object status -In 'DEFERRED','FAIL' | Select-Object -First 8)
    }
    $json = $compact | ConvertTo-Json -Depth 5 -Compress
    if ($summary.cleanup -in 'DEFERRED','FAIL' -and !$request['stop_hook_active']) {
        @{ decision='block'; reason="FBE artifact cleanup requires a receipt check. Report the verified status and any outstanding path: $json" } |
            ConvertTo-Json -Compress
    } else {
        @{ systemMessage="FBE artifact cleanup: $json" } | ConvertTo-Json -Compress
    }
} else {
    $summary | ConvertTo-Json -Depth 5 -Compress
    if ($summary.cleanup -eq 'FAIL') { exit 1 }
}
