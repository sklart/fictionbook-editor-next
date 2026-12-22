# Expected runtime check IDs are declared independently of their producers.
function Get-FbeExpectedRuntimeIds {
    param([Parameter(Mandatory)][string]$Suite)
    $expected = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'expected-runtime-checks.json') -Raw | ConvertFrom-Json
    $property = $expected.PSObject.Properties[$Suite]
    if (!$property -or !$property.Value.Count) { throw "Unknown or empty expected runtime suite: $Suite" }
    return [string[]]$property.Value
}

function Assert-FbeExactRuntimeIds {
    param(
        [AllowEmptyCollection()][string[]]$Actual,
        [Parameter(Mandatory)][string[]]$Expected,
        [Parameter(Mandatory)][string]$Suite
    )
    $wanted = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach ($id in $Expected) {
        if ([string]::IsNullOrWhiteSpace($id) -or !$wanted.Add($id)) { throw "Invalid independent expectations for ${Suite}: $id" }
    }
    $seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    $duplicates = [Collections.Generic.List[string]]::new()
    $unexpected = [Collections.Generic.List[string]]::new()
    foreach ($id in $Actual) {
        if (!$seen.Add($id)) { $duplicates.Add($id) }
        if (!$wanted.Contains($id)) { $unexpected.Add($id) }
    }
    $missing = @($Expected | Where-Object { !$seen.Contains($_) })
    if ($missing.Count -or $duplicates.Count -or $unexpected.Count -or $Actual.Count -ne $Expected.Count) {
        throw "Incomplete ${Suite}: missing=[$($missing -join ',')]; duplicate=[$($duplicates -join ',')]; unexpected=[$($unexpected -join ',')]"
    }
}

function Assert-FbeRuntimeCheckLines {
    param(
        [AllowEmptyCollection()][string[]]$Lines,
        [Parameter(Mandatory)][string]$Suite,
        [Parameter(Mandatory)][string]$PassingValue,
        [Parameter(Mandatory)][AllowNull()][object]$ExitCode
    )
    if (($ExitCode -isnot [int] -and $ExitCode -isnot [long]) -or $ExitCode -ne 0) {
        throw "$Suite child did not report numeric exit 0: $ExitCode"
    }
    $actual = @(
        foreach ($line in $Lines) {
            $match = [regex]::Match($line, '^([a-z0-9-]+)=([a-zA-Z0-9-]+)$')
            if (!$match.Success -or $match.Groups[2].Value -cne $PassingValue) {
                throw "Malformed or unsuccessful $Suite result: $line"
            }
            $match.Groups[1].Value
        }
    )
    Assert-FbeExactRuntimeIds -Actual $actual -Expected @(Get-FbeExpectedRuntimeIds $Suite) -Suite $Suite
}

function Assert-FbeCompletedRunRecords {
    param(
        [AllowEmptyCollection()][object[]]$Rows,
        [Parameter(Mandatory)][string[]]$Expected,
        [Parameter(Mandatory)][string]$Suite
    )
    Assert-FbeExactRuntimeIds -Actual @($Rows | ForEach-Object { $_.id }) -Expected $Expected -Suite $Suite
    foreach ($row in $Rows) {
        if ($row.status -cne 'PASS' -or
            ($row.exitCode -isnot [int] -and $row.exitCode -isnot [long]) -or $row.exitCode -ne 0 -or
            $row.logSha256 -cnotmatch '^[0-9A-Fa-f]{64}$') {
            throw "Incomplete or unsuccessful $Suite result: $($row.id)"
        }
    }
}

function Assert-FbeBinaryDirtyState {
    param([Parameter(Mandatory)][string]$Case, [Parameter(Mandatory)][string]$State, [Parameter(Mandatory)][AllowNull()][object]$ExitCode)
    if (($ExitCode -isnot [int] -and $ExitCode -isnot [long]) -or $ExitCode -ne 0) {
        throw "Binary dirty $Case did not report numeric exit 0: $ExitCode"
    }
    $expected = switch ($Case) {
        { $_ -in 'read','validate','recovery-clean' } { 'clean-before=1 changed=0 saved=0 save-failed=0 clean-after=1'; break }
        'reentrant-save' { 'clean-before=1 changed=1 saved=1 save-failed=0 clean-after=0'; break }
        'save-error' { 'clean-before=1 changed=1 saved=0 save-failed=1 clean-after=0'; break }
        { $_ -in 'replace','id','mime','delete','add' } { 'clean-before=1 changed=1 saved=1 save-failed=0 clean-after=1'; break }
        default { throw "Unknown binary dirty check: $Case" }
    }
    if ($State.TrimEnd("`r", "`n") -cne $expected) { throw "Invalid binary dirty $Case state: $State" }
}
