# The producer must supply run_id and fixture_sha256 in its TSV when the
# runner requests a provenance-bound benchmark. Existing callers can retain
# the original eight-column format when no benchmark nonce is requested.
function Read-FbeSourceMemoryReport {
    param(
        [Parameter(Mandatory)][string]$Path,
        [Parameter(Mandatory)][int]$ExitCode,
        [Parameter(Mandatory)][string]$RunId,
        [Parameter(Mandatory)][string]$FixtureSha256,
        [Parameter(Mandatory)][ValidateSet('on','off')][string]$UndoSelectionHistory,
        [Parameter(Mandatory)][datetime]$StartedUtc,
        [switch]$RunViewCycles
    )
    if ($ExitCode -ne 0) { throw "Memory benchmark process exited $ExitCode" }
    if (!(Test-Path -LiteralPath $Path -PathType Leaf)) { throw "Memory benchmark report missing: $Path" }
    $item = Get-Item -LiteralPath $Path
    if (!$item.Length -or $item.LastWriteTimeUtc -lt $StartedUtc.ToUniversalTime()) { throw "Memory benchmark report is empty or stale: $Path" }
    if ($RunId -cnotmatch '^[0-9a-f]{32}$' -or $FixtureSha256 -notmatch '^[a-f0-9]{64}$') { throw 'Invalid required memory run identity.' }
    $lines = @(Get-Content -LiteralPath $Path)
    $fields = @('phase','elapsed_ms','private_bytes','working_set_bytes','committed_bytes','reserved_bytes',
        'source_bytes','source_lines','undo_selection_history','run_id','fixture_sha256')
    if ($lines.Count -lt 2 -or $lines[0] -cne ($fields -join "`t")) { throw 'Memory benchmark TSV headers are incomplete or unexpected.' }
    $undoValue = if ($UndoSelectionHistory -eq 'on') { '1' } else { '0' }
    $culture = [Globalization.CultureInfo]::InvariantCulture
    $rows = @(
        foreach ($line in $lines[1..($lines.Count - 1)]) {
            $values = $line.Split([char]9)
            if ($values.Count -ne $fields.Count -or !$values[0] -or $values[8] -cne $undoValue -or
                $values[9] -cne $RunId -or $values[10] -ine $FixtureSha256) {
                throw 'Malformed memory benchmark row or mismatched run, input, or Undo mode.'
            }
            [decimal]$elapsed = 0
            if ($values[1] -cnotmatch '^[0-9]+(?:\.[0-9]+)?$' -or ![decimal]::TryParse($values[1],
                    [Globalization.NumberStyles]::AllowDecimalPoint, $culture, [ref]$elapsed)) {
                throw "Invalid elapsed time: $($values[0])"
            }
            $row = [ordered]@{ phase=$values[0]; elapsed_ms=$elapsed }
            foreach ($index in 2..7) {
                [uint64]$count = 0
                if ($values[$index] -cnotmatch '^[0-9]+$' -or ![uint64]::TryParse($values[$index],
                        [Globalization.NumberStyles]::None, $culture, [ref]$count)) {
                    throw "Invalid $($fields[$index]): $($values[0])"
                }
                $row[$fields[$index]] = $count
            }
            $row['undo_selection_history'] = [int]$values[8]
            $row['run_id'] = $values[9]
            $row['fixture_sha256'] = $values[10]
            [pscustomobject]$row
        }
    )
    # Validate the fixed benchmark route in order. Conditional profiler
    # branches and intentional repeated table checkpoints are separate.
    $cursor = [pscustomobject]@{ position=0; lastElapsed=[decimal]0; tableCounts=$null }
    function Take-Phase([string]$Name, [switch]$Profiler) {
        if ($cursor.position -ge $rows.Count -or $rows[$cursor.position].phase -cne $Name) {
            throw "Missing or out-of-order benchmark phase: $Name"
        }
        $row = $rows[$cursor.position++]
        if (!$row.private_bytes -or !$row.working_set_bytes -or !$row.committed_bytes -or !$row.source_lines -or
            ($Name -cne 'document-open' -and !$row.source_bytes)) {
            throw "Missing memory or source metrics: $Name"
        }
        if (!$Profiler) {
            if ($row.elapsed_ms -lt $cursor.lastElapsed) { throw "Nonmonotonic benchmark time: $Name" }
            $cursor.lastElapsed = $row.elapsed_ms
        }
        return $row
    }
    function Peek-Phase {
        if ($cursor.position -lt $rows.Count) { return $rows[$cursor.position].phase }
        return ''
    }
    function Take-Table([string]$Name) {
        $candidate = Peek-Phase
        $pattern = '^' + [regex]::Escape($Name) + ':table=([0-9]+);tr=([0-9]+);td=([0-9]+);th=([0-9]+)$'
        if ($candidate -cnotmatch $pattern) { throw "Missing or malformed table checkpoint: $Name" }
        $row = $rows[$cursor.position++]
        $counts = $row.phase.Split(':',2)[1]
        if ($null -eq $cursor.tableCounts) { $cursor.tableCounts=$counts }
        if ($counts -cne $cursor.tableCounts) { throw "Table structure changed unexpectedly: $Name" }
        if ($row.private_bytes -or $row.working_set_bytes -or $row.committed_bytes -or $row.reserved_bytes -or
            !$row.source_bytes -or !$row.source_lines -or $row.elapsed_ms -lt $cursor.lastElapsed) {
            throw "Invalid table checkpoint metrics: $Name"
        }
        $cursor.lastElapsed = $row.elapsed_ms
    }
    function Take-Profile([string]$Scenario) {
        $prefix = "showsource-${Scenario}:"
        $profileClock = [pscustomobject]@{ elapsed = [decimal]0 }
        function Mark-Profile([string]$Name) {
            $row = Take-Phase ($prefix + $Name) -Profiler
            if ($row.elapsed_ms -lt $profileClock.elapsed) { throw "Nonmonotonic Source profile: $Scenario" }
            $profileClock.elapsed = $row.elapsed_ms
        }
        Mark-Profile 'source preparation started'
        if ((Peek-Phase) -ceq ($prefix + 'source projection content unchanged')) { Mark-Profile 'source projection content unchanged' }
        $branch = (Peek-Phase)
        if ($branch -ceq ($prefix + 'source projection still current')) {
            Mark-Profile 'source projection still current'
            Mark-Profile 'serialized source preparation'
        } elseif ($branch -ceq ($prefix + 'source projection needs buffer refresh') -or
            $branch -ceq ($prefix + 'markup or form checkpoint changed')) {
            Mark-Profile $branch.Substring($prefix.Length)
            Mark-Profile 'serialized source preparation'
            foreach ($phase in @('UTF-8 size calculation','SCI_CLEARALL','line count estimation and SCI_ALLOCATELINES',
                    'UTF-16 to UTF-8 conversion','SCI_APPENDTEXT')) { Mark-Profile $phase }
        } else { throw "Missing Source projection branch: $Scenario" }
        if ((Peek-Phase) -ceq ($prefix + 'structural selection mapping')) {
            Mark-Profile 'structural selection mapping'
            Mark-Profile 'selection restoration'
        }
        Mark-Profile 'SCI_EMPTYUNDOBUFFER'
    }
    $null = Take-Phase 'document-open'
    Take-Profile 'first'
    Take-Table 'table-source-first'
    foreach ($repeat in 1..5) {
        Take-Table 'table-unchanged-body-source'
        Take-Profile "unchanged-$repeat"
    }
    foreach ($phase in @('source-unchanged-body-source-5','source-styled-wrap-word','source-styled-wrap-none',
            'fold-all','expand-all','find-section-1000','replace-section-same-text-100','navigate-source-lines-1000',
            'undo-selection-history-10000-edits','undo-all-10000-edits','redo-all-10000-edits',
            'matched-tags-10000-positions','matched-tags-50000-positions','matched-tags-100000-positions')) {
        $null = Take-Phase $phase
    }
    if ($RunViewCycles) {
        foreach ($cycle in 1,10,50,100) {
            $null = Take-Phase "body-source-cycle-$cycle"
            Take-Table 'table-body-source'
        }
    }
    if ($cursor.position -ne $rows.Count) { throw "Unexpected or duplicate benchmark phase: $(Peek-Phase)" }
    # The input is nonempty and the edit loop inserts exactly 10000 ASCII spaces.
    $sizesByPhase=@{}
    foreach ($row in $rows) { $sizesByPhase[$row.phase]=$row }
    $before=$sizesByPhase['navigate-source-lines-1000']
    foreach ($phase in 'undo-selection-history-10000-edits','redo-all-10000-edits') {
        $row=$sizesByPhase[$phase]
        if ($row.source_bytes -ne $before.source_bytes+10000 -or $row.source_lines -ne $before.source_lines) { throw "Incomplete Source edit/Redo bytes: $phase" }
    }
    foreach ($phase in 'undo-all-10000-edits','matched-tags-10000-positions') {
        $row=$sizesByPhase[$phase]
        if ($row.source_bytes -ne $before.source_bytes -or $row.source_lines -ne $before.source_lines) { throw "Incomplete Source Undo bytes: $phase" }
    }
    return $rows
}

# Read the independently bound Scintilla history evidence, preserving native
# action counts and logical call counts rather than assuming one per edit.
function Assert-FbeSourceMemoryUndoReport {
    param([string]$Path,[string]$RunId,[string]$FixtureSha256,[object[]]$MemoryRows)
    if (!(Test-Path -LiteralPath $Path -PathType Leaf)) { throw 'Missing Source Undo evidence.' }
    $raw = @(Get-Content -LiteralPath $Path)
    $header = 'phase','length','lines','actions','current','can_undo','can_redo','calls','sha256','prefix_sha256','append_spaces','run_id','fixture_sha256' -join "`t"
    if ($raw.Count -ne 6 -or $raw[0] -cne $header) { throw 'Unexpected Source Undo evidence schema or row count.' }
    $expectedPhases=@('before','edited','undone','redone','cleanup')
    $records=@(Import-Csv -LiteralPath $Path -Delimiter "`t")
    for ($i=0; $i -lt $records.Count; ++$i) {
        $row=$records[$i]
        if ($row.phase -cne $expectedPhases[$i] -or $row.run_id -cne $RunId -or
            $row.fixture_sha256 -ine $FixtureSha256 -or $row.sha256 -cnotmatch '^[a-f0-9]{64}$' -or
            $row.prefix_sha256 -cnotmatch '^[a-f0-9]{64}$') { throw 'Foreign or malformed Source Undo record.' }
        foreach ($field in 'length','lines','actions','current','can_undo','can_redo','calls','append_spaces') {
            [uint64]$number=0
            if ($row.$field -cnotmatch '^[0-9]+$' -or ![uint64]::TryParse($row.$field,[ref]$number)) { throw "Invalid Source Undo metric: $field" }
            $row.$field=$number
        }
        if ($row.lines -le 0 -or $row.length -le 0) { throw 'Empty Source buffer in Undo evidence.' }
    }
    $before,$edited,$undone,$redone,$cleanup=$records
    if ($before.actions -ne 0 -or $before.current -ne 0 -or $before.calls -ne 0 -or $before.can_undo -ne 0 -or $before.can_redo -ne 0 -or
        $edited.actions -ne 10000 -or $edited.current -ne 10000 -or $edited.calls -ne 10000 -or $edited.can_undo -ne 1 -or $edited.can_redo -ne 0 -or
        $edited.length -ne $before.length+10000 -or $edited.sha256 -eq $before.sha256 -or
        $edited.prefix_sha256 -cne $before.sha256 -or $edited.append_spaces -ne 1) { throw 'Source Undo evidence did not record exactly 10000 text actions.' }
    foreach ($row in $undone,$cleanup) {
        if ($row.actions -ne 10000 -or $row.current -ne 0 -or $row.sha256 -cne $before.sha256 -or $row.length -ne $before.length -or
            $row.can_undo -ne 0 -or $row.can_redo -ne 1 -or $row.calls -lt 1 -or $row.calls -gt 10000) { throw 'Source Undo did not restore the entire original buffer.' }
    }
    if ($redone.actions -ne 10000 -or $redone.current -ne 10000 -or $redone.sha256 -cne $edited.sha256 -or
        $redone.length -ne $edited.length -or $redone.prefix_sha256 -cne $before.sha256 -or $redone.append_spaces -ne 1 -or
        $redone.can_undo -ne 1 -or $redone.can_redo -ne 0 -or
        $redone.calls -ne $undone.calls -or $cleanup.calls -ne $undone.calls) { throw 'Source Redo or cleanup did not restore exact history.' }
    if (@($records | Where-Object lines -ne $before.lines).Count) { throw 'Whitespace-only edits changed line count.' }
    foreach ($pair in @(@('undo-selection-history-10000-edits',$edited),@('undo-all-10000-edits',$undone),@('redo-all-10000-edits',$redone))) {
        $phase=@($MemoryRows | Where-Object phase -ceq $pair[0])
        if ($phase.Count -ne 1 -or $phase[0].source_bytes -ne $pair[1].length -or $phase[0].source_lines -ne $pair[1].lines) { throw 'Memory and Undo checkpoints disagree.' }
    }
    return $records
}
