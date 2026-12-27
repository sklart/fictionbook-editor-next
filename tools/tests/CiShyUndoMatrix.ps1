# Independent verifier of the hosted SHY Undo matrix and its persisted files.
function Get-FbeShyUndoEvidenceNames {
    $names=@('native.txt','expected-base.fb2','expected-paste.fb2')
    foreach($stage in 'before','pasted','undo1','redo','undo2') {
        $names+=@("$stage.fb2","$stage-reopen.fb2","$stage-reopen.txt")
    }
    return $names
}

function Assert-FbeShyUndoSummary {
    param([Parameter(Mandatory)]$Summary,[Parameter(Mandatory)]$Identity,[string]$EvidenceDirectory)
    . (Join-Path $PSScriptRoot 'RuntimeReportChecks.ps1')
    if ($Summary.schemaVersion -ne 1 -or $Summary.status -cne 'PASS' -or
        $Summary.runToken -notmatch '^[a-f0-9]{32}$' -or $Summary.fixtureSha256 -notmatch '^[a-f0-9]{64}$') {
        throw 'SHY Undo matrix summary is incomplete.'
    }
    foreach($field in $Identity.Keys) {
        if ([string]$Summary.$field -cne [string]$Identity[$field]) { throw "SHY Undo identity mismatch: $field" }
    }
    Assert-FbeExactRuntimeIds -Actual @($Summary.cases.id) -Expected @(Get-FbeExpectedRuntimeIds 'shyUndoMatrix') -Suite 'SHY Undo'
    foreach($row in $Summary.cases) {
        if($row.status -cne 'PASS' -or $row.editorSha256 -cne $Summary.executableSha256 -or
            @($row.exitCodes).Count -ne 6 -or @($row.exitCodes | Where-Object { ($_ -isnot [int] -and $_ -isnot [long]) -or $_ -ne 0 }).Count) {
            throw "SHY Undo case did not pass all six child processes: $($row.id)"
        }
        Assert-FbeExactRuntimeIds -Actual @($row.files.name) -Expected @(Get-FbeShyUndoEvidenceNames) -Suite "SHY Undo $($row.id) evidence"
        foreach($file in $row.files) {
            if ($file.sha256 -notmatch '^[a-f0-9]{64}$' -or $file.bytes -le 0) { throw "Incomplete SHY Undo evidence: $($row.id)/$($file.name)" }
            if ($EvidenceDirectory) {
                $path=Join-Path (Join-Path $EvidenceDirectory $row.id) $file.name
                if (!(Test-Path -LiteralPath $path -PathType Leaf) -or (Get-Item -LiteralPath $path).Length -ne $file.bytes -or
                    (Get-FileHash -LiteralPath $path).Hash -cne $file.sha256) { throw "Changed/missing SHY Undo evidence: $($row.id)/$($file.name)" }
            }
        }
    }
}
