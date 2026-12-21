# The release catalog and its command expansion remain the source of truth.
# Group the EPUB fixture producer and consumer in one runner; their order is
# preserved by run-sanitizers.ps1. Other entries are independent.
function Get-FbeFullAsanShardPlan {
    param([Parameter(Mandatory)][string]$RepositoryRoot)
    . (Join-Path $RepositoryRoot 'tools/tests/SanitizerCatalog.ps1')
    $catalog = (& (Join-Path $RepositoryRoot 'tools/tests/get-release-test-catalog.ps1') -AsJson -Validate) | ConvertFrom-Json
    $matrices = Get-FbeSanitizerMatrices -RepositoryRoot $RepositoryRoot
    $selected = @($catalog.tests | Where-Object { $_.sanitizer.eligible -and @($_.sanitizer.contours | Where-Object { $_ -in @('FAST','TABLE','FULL') }).Count })
    # Relative scheduling weights in seconds, rounded from FULL run 50766485661.
    # Unknown/new tests are included using the default per-invocation weight.
    $weights = @{
        'release.fbe-shell-drop-release-gate'=900
        'release.fbe-image-document-inserter-runtime'=900
        'release.fbe-table-structural-production'=582
        'release.fbe-cite-poem-undo-production'=572
        'release.fbe-split-container-production'=462
        'release.fbe-structural-commands-runtime'=340
        'release.description-roundtrip'=324
        'release.fbe-archive-runtime'=239
        'release.fbe-fb2-operations-runtime'=234
        'release.fbd-production-roundtrip'=222
        'release.fbe-document-lifecycle-runtime'=209
        'release.fbe-many-binaries-production-stress'=200
        'release.fbe-navigation-scripts-runtime'=197
        'release.fbe-new-document-metadata-runtime'=173
        'release.fbe-split-undo-probe'=170
        'release.fbe-archive-mru-runtime'=133
    }
    $epubIds = @('release.export-epub-cyrillic','release.import-epub-batch-dll-abi')
    if (@($selected | Where-Object id -in $epubIds).Count -ne $epubIds.Count) { throw 'FULL EPUB fixture group is incomplete.' }
    $entries = @(foreach ($entry in $selected) {
        $commands = @(Get-FbeSanitizerCommands -Entry $entry -Matrices $matrices -Sanitizer Address -Platform x64)
        if (!$commands.Count) { throw "No invocations for $($entry.id)." }
        $weight = if ($weights.ContainsKey($entry.id)) { $weights[$entry.id] } else { 45 }
        [pscustomobject]@{
            id=$entry.id; weight=$weight*$commands.Count
            cases=@(for ($i=1; $i -le $commands.Count; ++$i) { "$($entry.id).$i" })
        }
    })
    $groups = @($entries | Where-Object id -notin $epubIds | ForEach-Object { [pscustomobject]@{ key=$_.id; entries=@($_); weight=$_.weight } })
    $epub = @($entries | Where-Object id -in $epubIds)
    $groups += [pscustomobject]@{ key=$epubIds[0]; entries=$epub; weight=($epub.weight | Measure-Object -Sum).Sum }
    $shards = @(1..4 | ForEach-Object { [pscustomobject]@{ number=$_; weight=0; ids=@(); cases=@() } })
    foreach ($group in @($groups | Sort-Object -Property @{Expression='weight';Descending=$true},key)) {
        $shard = $shards | Sort-Object weight,number | Select-Object -First 1
        $shard.weight += $group.weight
        $shard.ids += @($group.entries.id)
        $shard.cases += @($group.entries | ForEach-Object cases)
    }
    if (@($shards | Where-Object { !$_.cases.Count }).Count) { throw 'FULL ASan shard is empty.' }
    $allCases = @($shards | ForEach-Object cases)
    $expected = @($entries | ForEach-Object cases)
    if ($expected.Count -ne $allCases.Count -or @($allCases | Sort-Object -Unique).Count -ne $expected.Count -or @(Compare-Object @($expected | Sort-Object) @($allCases | Sort-Object)).Count) {
        throw 'FULL ASan partition must cover every invocation exactly once.'
    }
    return $shards
}

function Assert-FbeFullAsanShardSummary {
    param($Summary,$Expected,[string]$Commit)
    if ($Summary.commit -cne $Commit -or $Summary.sanitizer -ne 'Address' -or $Summary.platform -ne 'x64' -or $Summary.contour -ne 'Full' -or $Summary.selectionComplete -ne $false -or $Summary.selfTest -ne 'PASS' -or $Summary.status -ne 'PASS' -or $Summary.error) {
        throw "ASan x64 shard $($Expected.number) metadata/status is invalid."
    }
    $actual = @($Summary.results | ForEach-Object name | Sort-Object)
    $planned = @($Summary.plannedCases | Sort-Object)
    $cases = @($Expected.cases | Sort-Object)
    if ($Summary.expectedCount -ne $cases.Count -or $actual.Count -ne $cases.Count -or $planned.Count -ne $cases.Count -or
        @(Compare-Object $actual $cases).Count -or @(Compare-Object $planned $cases).Count -or
        @($actual | Sort-Object -Unique).Count -ne $cases.Count -or @($Summary.results | Where-Object status -ne 'PASS').Count) {
        throw "ASan x64 shard $($Expected.number) coverage is incomplete, duplicated or failed."
    }
}
