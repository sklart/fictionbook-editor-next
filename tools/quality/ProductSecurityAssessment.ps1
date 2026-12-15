function Get-FbeProductSecurityInputs {
    param([Parameter(Mandatory)][string]$Repository, [Parameter(Mandatory)][string]$Revision)

    # A new consumer anywhere in the shipped sources can make an old exclusion stale.
    $paths = @('.gitmodules', 'FBE.sln', '.github/workflows/build.yml', 'src', 'runtime',
        'localization', 'packaging', 'third_party', 'tools/build', 'tools/msbuild')
    $inputs = [ordered]@{}
    foreach ($path in $paths) {
        $object = & git -C $Repository rev-parse --verify "${Revision}:$path"
        if ($LASTEXITCODE -or $object -cnotmatch '^[0-9a-f]{40}$') {
            throw "Cannot identify product security input: $path"
        }
        $inputs[$path] = $object
    }
    return $inputs
}

function New-FbeProductSecurityAssessment {
    param([Parameter(Mandatory)]$RawReport, [Parameter(Mandatory)]$Policy,
        [Parameter(Mandatory)]$ProductInputs, [Parameter(Mandatory)][DateOnly]$Today,
        [Parameter(Mandatory)][string]$RawSha256)

    if ($RawReport.schemaVersion -ne 1 -or $Policy.schemaVersion -ne 1) {
        throw 'Unsupported security assessment or raw report schema.'
    }
    $inputMatch = $Policy.productInputs.Count -eq $ProductInputs.Count
    foreach ($path in $ProductInputs.Keys) {
        if ($ProductInputs[$path] -cne $Policy.productInputs[$path]) { $inputMatch = $false }
    }
    $decisions = [Collections.Generic.Dictionary[string, object]]::new([StringComparer]::Ordinal)
    foreach ($entry in $Policy.decisions) {
        if ($entry.advisory -cnotmatch '^[A-Za-z0-9_-]+$' -or
            $entry.revision -cnotmatch '^[0-9a-f]{40}$' -or
            $entry.status -cnotin 'NOT_AFFECTED', 'FIXED', 'MITIGATED', 'UNDER_INVESTIGATION', 'BLOCKED' -or
            !$entry.origin -or !$entry.scope -or !$entry.rationale -or !$entry.evidence.Count -or !$entry.reconsiderWhen) {
            throw "Incomplete product assessment entry: $($entry.advisory)"
        }
        $checked = [DateOnly]::ParseExact($entry.checkedOn, 'yyyy-MM-dd')
        $expires = [DateOnly]::ParseExact($entry.reviewBefore, 'yyyy-MM-dd')
        if ($checked -ge $expires) { throw "Invalid review interval: $($entry.advisory)" }
        $decisions.Add("$($entry.origin)|$($entry.advisory)", $entry)
    }
    $findings = @(foreach ($component in $RawReport.components) {
        foreach ($issue in $component.issues) {
            $entry = $decisions["$($component.origin)|$($issue.id)"]
            $reason = if (!$entry) { 'no-product-decision' }
                elseif (!$inputMatch) { 'product-inputs-changed' }
                elseif ($component.revision -cne $entry.revision) { 'dependency-revision-changed' }
                elseif ($Today -lt [DateOnly]::ParseExact($entry.checkedOn, 'yyyy-MM-dd') -or
                    $Today -ge [DateOnly]::ParseExact($entry.reviewBefore, 'yyyy-MM-dd')) { 'review-date-invalid' }
            # A matching raw advisory still needs an explicit reviewed disposition.
            [ordered]@{
                advisory = $issue.id
                component = $component.component
                origin = $component.origin
                revision = $component.revision
                status = if ($reason) { 'REVIEW_REQUIRED' } else { $entry.status }
                reason = $reason
                decision = $entry
                source = $issue.source
            }
        }
    })
    $unverified = @($RawReport.components | Where-Object { $_.required -and $_.status -notin 'checked', 'vulnerable' } |
        Select-Object component, origin, installedVersion, revision, reason)
    $open = @($findings | Where-Object { $_.status -in 'REVIEW_REQUIRED', 'UNDER_INVESTIGATION', 'BLOCKED' })
    $status = if ($RawReport.errors.Count -or $RawReport.canary -ne 'PASS' -or !$RawReport.components.Count) { 'UNVERIFIED' }
        elseif ($unverified.Count -or $open.Count) { 'REVIEW_REQUIRED' }
        else { 'ASSESSED' }
    [ordered]@{
        schemaVersion = 1
        revision = $RawReport.commit
        assessedOn = $Today.ToString('yyyy-MM-dd')
        status = $status
        strictScanner = @{ status = $RawReport.status; exitCode = $RawReport.exitCode; sha256 = $RawSha256; canary = $RawReport.canary }
        productInputsMatch = $inputMatch
        findings = $findings
        componentsWithoutCoverage = $unverified
    }
}
