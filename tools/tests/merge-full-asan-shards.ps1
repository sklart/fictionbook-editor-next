[CmdletBinding()]
param([Parameter(Mandatory)][string]$ResultsRoot,[Parameter(Mandatory)][string]$Commit,[Parameter(Mandatory)][string]$OutputPath)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'FullAsanShards.ps1')
$repositoryRoot = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$plan = @(Get-FbeFullAsanShardPlan -RepositoryRoot $repositoryRoot)
$report = [ordered]@{schemaVersion=1; commit=$Commit; sanitizer='Address'; platform='x64'; contour='Full'; selectionComplete=$true; status='FAIL'; expectedCount=0; plannedCases=@(); results=@(); shards=@()}
$report.plannedCases = @($plan | ForEach-Object cases)
$report.expectedCount = $report.plannedCases.Count
try {
    foreach ($shard in $plan) {
        $artifact = Join-Path $ResultsRoot "asan-summary-x64-part-$($shard.number)"
        $summaries = @(Get-ChildItem -LiteralPath $artifact -Filter summary.json -Recurse -File | ForEach-Object {
            $summary = Get-Content -LiteralPath $_.FullName -Raw | ConvertFrom-Json
            if ($summary.contour -eq 'Full' -and $summary.sanitizer -eq 'Address') { $summary }
        })
        if ($summaries.Count -ne 1) { throw "Expected exactly one FULL runtime summary from shard $($shard.number)." }
        Assert-FbeFullAsanShardSummary -Summary $summaries[0] -Expected $shard -Commit $Commit
        $report.results += @($summaries[0].results)
        $report.shards += @{number=$shard.number; expectedCount=$shard.cases.Count; status='PASS'}
    }
    $report.status = 'PASS'
} catch {
    $report.error = $_.ToString()
    throw
} finally {
    $report | ConvertTo-Json -Depth 20 | Set-Content -LiteralPath $OutputPath -Encoding utf8
    if ($env:GITHUB_STEP_SUMMARY) {
        "### ASan x64 FULL aggregated: $($report.status)`nShards: $($report.shards.Count)/4; validated invocations: $($report.results.Count)/$($report.expectedCount)." >> $env:GITHUB_STEP_SUMMARY
    }
}
