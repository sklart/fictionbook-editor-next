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
    if (!(Test-FbeReviewedVendorTree -Root $Root -Path $Path -Tree $pin.tree)) { return }
    return $pin
}

function Test-FbeReviewedVendorTree {
    param([string]$Root, [string]$Path, [string]$Tree)
    $actual = & git -C $Root rev-parse "HEAD:$Path"
    if ($LASTEXITCODE -or $actual -cne $Tree) { return $false }
    & git -C $Root diff --quiet HEAD -- $Path
    if ($LASTEXITCODE) { return $false }
    $untracked = @(& git -C $Root ls-files --others --exclude-standard -- $Path)
    return (!$LASTEXITCODE -and !$untracked.Count)
}

# Provenance for components whose actual source is identifiable but whose exact
# security-database identity is still unverified. These records intentionally
# do not feed Get-FbeVendoredGitIdentity or change required scan coverage.
function Get-FbeVendoredSourceIdentity {
    param([string]$Root, [string]$Path, [string]$Version)
    $sources = @{
        'third_party/scintilla' = @{
            version='5.7.0'; tree='8275e05d5137e347b683f4e99314251102223639'
            upstream='https://www.scintilla.org/ScintillaDownload.html'
            upstreamRevision='d514f026a7346e51b8fcf94c75140b366be35a3d'; revisionKind='Mercurial'; upstreamTag='rel-5-7-0'
            archiveSha256='3c295e5d84694b35e5cb7094b78fad617fcc0287390935e381ec2b66d09bb32e'
            comparison='108/108 shipped include/src/win32 files match the official archive after line-ending normalization.'
            reason='Verified Mercurial release; no verified OSV package identity or exact Git revision.'
        }
        'third_party/wtl' = @{
            version='10.0.1'; tree='691e3dd1dd5bde33829cb1ccefd6336a7dcb2a12'
            upstream='https://sourceforge.net/p/wtl/git/ci/52b76041c7016ac92ab6d7bb8657deb9326a522f/'
            upstreamRevision='52b76041c7016ac92ab6d7bb8657deb9326a522f'; revisionKind='Git baseline with local changes'
            comparison='19/20 headers match the upstream release commit after line-ending normalization; atlctrlx.h contains one local RECT initialization.'
            reason='Verified upstream Git baseline with local patch; exact installed source OSV identity and coverage remain unverified.'
        }
        'third_party/uac' = @{
            version='0.2.4c (upstream baseline)'; tree='fe836704836080b970d3301f2d9220b900a23680'
            upstream='https://nsis.sourceforge.io/UAC_plug-in'
            upstreamTag='0.2.4c (20150526)'; sourceRevision='19a71f239ce4a654f1cd1869e93942278f57f8e8'; revisionKind='FBE fork Git revision'
            comparison='Official deprecated ANSI plugin baseline and separately identified FBE Unicode fork.'
            reason='Verified upstream release baseline and fork tree; the FBE fork lacks an exact OSV package identity.'
        }
    }
    $source = $sources[$Path]
    if (!$source -or $Version -cne $source.version) { return }
    if (!(Test-FbeReviewedVendorTree -Root $Root -Path $Path -Tree $source.tree)) { return }
    return $source
}
