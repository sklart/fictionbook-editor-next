function Write-FbeSecurityReport {
    param([string]$Directory, [string]$Commit, [string]$ScannerVersion,
          [string]$Canary, [object[]]$Components, [string[]]$Errors, $PreviousTriage)

    $incomplete = @($Components | Where-Object { $_.required -and $_.status -notin 'checked','vulnerable' })
    $affected = @($Components | Where-Object status -eq 'vulnerable')
    $advisoryHistory = @(foreach ($component in $affected) {
        foreach ($issue in $component.issues) {
            $previous = @($PreviousTriage.statements | Where-Object { $_.vulnerability.name -ceq $issue.id })
            [ordered]@{
                component=$component.component; revision=$component.revision; advisory=$issue.id
                state=if ($previous.Count) { 'PreviouslyRecorded' } elseif ($PreviousTriage) { 'NewVulnerability' } else { 'Unclassified' }
                previousStatuses=@($previous | ForEach-Object status | Sort-Object -Unique)
                previousProducts=@($previous.products | ForEach-Object { $_.'@id' } | Sort-Object -Unique)
            }
        }
    })
    $exitCode = if ($Errors.Count) { 3 } elseif ($incomplete.Count) { 2 } elseif ($affected.Count) { 1 } else { 0 }
    $result = [ordered]@{
        schemaVersion=1; status=if ($exitCode) {'FAIL'}else{'PASS'}; commit=$Commit
        scanner=$ScannerVersion; utc=[DateTime]::UtcNow.ToString('o'); canary=$Canary
        exitCode=$exitCode
        reasons=@(if($Errors.Count){'scanner-error'}; if($incomplete.Count){'incomplete'}; if($affected.Count){'vulnerabilities'})
        errors=@($Errors); components=@($Components); advisoryHistory=$advisoryHistory
    }
    $result | ConvertTo-Json -Depth 50 | Set-Content -LiteralPath (Join-Path $Directory 'summary.json') -Encoding utf8
    $reasons = if ($result.reasons.Count) { $result.reasons -join ', ' } else { 'none' }
    $summary = @(
        "### Check third-party security · $($result.status)"
        ''
        "- Exit code: $exitCode"
        "- Reasons: $reasons"
        "- Controlled vulnerable lockfile: $Canary"
        "- Checked: $(@($Components | Where-Object status -eq 'checked').Count)"
        "- With advisories: $($affected.Count)"
        "- Previously recorded: $(@($advisoryHistory | Where-Object state -eq 'PreviouslyRecorded').Count)"
        "- New relative to the historical triage: $(@($advisoryHistory | Where-Object state -eq 'NewVulnerability').Count)"
        "- Unclassified history: $(@($advisoryHistory | Where-Object state -eq 'Unclassified').Count)"
        "- Required but unverified: $($incomplete.Count)"
        "- Scanner errors: $($Errors.Count)"
        ''
        foreach ($item in $affected) { "- $($item.component): $($item.issues.id -join ', ')" }
        foreach ($item in $incomplete) { "- $($item.component): $($item.status). $($item.reason)" }
    )
    $summary | Set-Content -LiteralPath (Join-Path $Directory 'summary.md') -Encoding utf8
    $summary | Write-Host
    if ($env:GITHUB_STEP_SUMMARY) { $summary | Add-Content -LiteralPath $env:GITHUB_STEP_SUMMARY -Encoding utf8 }
    return $exitCode
}
