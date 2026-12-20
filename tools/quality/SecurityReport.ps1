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

# A source/release identity is valid only for the exact reviewed vendor tree.
# Retain the strict incomplete result if local contents or the inventory change.
function Get-FbeVendoredGitIdentity {
    param([string]$Root, [string]$Path, [string]$Version)
    $pins = @{
        'third_party/lunasvg' = @{ version='3.5.0'; tree='17b573035fcd621e79a0bdbe4b8ce89d701082e5'; revision='83c58df8103dc7dca423dfd824992af94d49bed6'; upstream='https://github.com/sammycage/lunasvg/tree/v3.5.0' }
        'third_party/lunasvg/plutovg' = @{ version='1.3.3'; tree='43be619bdd8a671c0f94396e5e9d2fae6ab89f2a'; revision='bbd91f0d06a71491691b36330f29dffa4af87ccf'; upstream='https://github.com/sammycage/plutovg/tree/v1.3.3' }
        'tools/upx' = @{ version='5.3.1'; tree='fbb5cb9d834e4520fad4bbeed62a3af6ccf4c032'; revision='19d7042e774bf70860c266a5770dc2f9b6729dac'; upstream='https://github.com/upx/upx/releases/tag/v5.3.1' }
    }
    $pin = $pins[$Path]
    if (!$pin -or $Version -cne $pin.version) { return }
    $tree = & git -C $Root rev-parse "HEAD:$Path"
    if ($LASTEXITCODE -or $tree -cne $pin.tree) { return }
    & git -C $Root diff --quiet HEAD -- $Path
    if ($LASTEXITCODE) { return }
    $untracked = @(& git -C $Root ls-files --others --exclude-standard -- $Path)
    if ($LASTEXITCODE -or $untracked.Count) { return }
    return $pin
}
