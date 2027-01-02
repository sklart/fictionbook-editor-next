<# Exercises the production SplitContainer wrapper in the live MSHTML editor. #>
[CmdletBinding()]
param(
    [string]$FbeExe = (Join-Path $PSScriptRoot '..\..\out\Release\FBE.exe'),
    [int]$TimeoutSeconds = 90,
    [Alias('Case')]
    [string[]]$CaseId,
    [switch]$KeepArtifacts
)

$ErrorActionPreference = 'Stop'

. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$isolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'ci-runtime'
$FbeExe = $isolation.Exe
$isolationPassed = $false
try {
$FbeExe = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($FbeExe)
if(-not (Test-Path -LiteralPath $FbeExe -PathType Leaf)) { throw "FBE.exe was not found: $FbeExe" }
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$schemaPath = Join-Path $root 'runtime\FictionBook.xsd'
$directory = Join-Path $isolation.Root ('split-fixtures-' + [guid]::NewGuid().ToString('N'))

function Assert-Fb2Schema([string]$Path) {
    $cache = New-Object -ComObject Msxml2.XMLSchemaCache.6.0
    $cache.add('http://www.gribuser.ru/xml/fictionbook/2.0', $schemaPath)
    $document = New-Object -ComObject Msxml2.DOMDocument.6.0
    $document.async = $false
    if(-not $document.load($Path)) { throw "MSXML could not read ${Path}: $($document.parseError.reason)" }
    $document.schemas = $cache
    if($document.validate().errorCode -ne 0) { throw "Saved FB2 is invalid: $($document.validate().reason)" }
}

    New-Item -ItemType Directory -Path $directory -Force | Out-Null
    $cases = @(
        @{ id = 'split-section-middle'; body = '<section id="target-section-middle"><p>First <a l:href="#target-section-middle">Backlink</a></p><p>Middle</p><p>Last</p></section>'; position = 'middle'; containerId = 'target-section-middle'; backlink = $true },
		@{ id = 'split-wrapper-success'; route = 'wrapper'; body = '<section id="split-wrapper-success"><p>First</p><p>Middle</p><p>Last</p></section>'; position = 'middle'; containerId = 'split-wrapper-success' },
        @{ id = 'split-section-selection'; body = '<section id="target-section-selection"><p>AAA 123 ZZZ</p></section>'; position = 'selection'; containerId = 'target-section-selection'; fragments = $true },
        @{ id = 'split-section-empty-lines'; body = '<section id="target-section-empty-lines"><p>First A&#160;B.</p><empty-line/><p>Heading</p><empty-line/><empty-line/><p>Last C&#160;D.</p><p>&#160;</p><empty-line/></section>'; position = 'selection-nbsp'; containerId = 'target-section-empty-lines'; selectionStart = 'Heading'; emptyLines = $true },
		@{ id = 'split-section-inline-selection'; body = '<section id="target-section-inline-selection"><p id="split-inline-anchor">AAA <strong>123</strong> ZZZ</p></section>'; position = 'selection'; containerId = 'target-section-inline-selection'; fragments = $true; inlineAnchor = $true },
		@{ id = 'split-section-multi-paragraph-selection'; body = '<section id="target-section-multi"><p>AAA <strong>111</strong> tail</p><p>middle <emphasis>222</emphasis></p><p>last 333 ZZZ</p></section>'; position = 'selection-multi'; containerId = 'target-section-multi'; selectionStart = '111'; selectionEnd = '333'; multi = $true },
		@{ id = 'split-section-title-selection'; body = '<section id="target-section-title-selection"><title><p>Existing title</p></title><p>AAA 123 ZZZ</p></section>'; position = 'selection'; containerId = 'target-section-title-selection'; fragments = $true; existingTitle = $true },
		@{ id = 'split-section-caret'; body = '<section id="target-section-caret"><p>abcdef</p></section>'; position = 'middle'; containerId = 'target-section-caret'; caret = $true },
		@{ id = 'split-stanza-caret'; body = '<section><p>Anchor</p><poem><stanza><v>abcdef</v></stanza></poem></section>'; position = 'middle'; container = 'stanza'; containerId = ''; caret = $true },
		@{ id = 'split-section-title-caret'; body = '<section id="target-section-title-caret"><title><p>Existing title</p></title><p>abcdef</p></section>'; position = 'middle'; containerId = 'target-section-title-caret'; caret = $true },
		@{ id = 'split-section-end-caret'; body = '<section id="target-section-end-caret"><p>abc</p></section>'; position = 'middle'; containerId = 'target-section-end-caret'; caret = $true },
        @{ id = 'split-before-single-title'; body = '<section id="split-target"><p>FIRST</p><p>abc</p></section><section id="untouched"><title><p>NEIGHBOR TITLE</p></title><p><a l:href="#untouched">NEIGHBOR BODY</a></p></section>'; position = 'middle'; containerId = 'split-target'; caret = $true; untouched = 'untouched' },
        @{ id = 'split-before-multi-title'; body = '<section id="split-target"><p>FIRST</p><p>abc</p><p>LAST</p></section><section id="untouched"><title><p>NEIGHBOR FIRST TITLE</p><p>NEIGHBOR SECOND TITLE</p></title><p>NEIGHBOR BODY</p></section>'; position = 'middle'; containerId = 'split-target'; caret = $true; untouched = 'untouched' },
        @{ id = 'split-stanza-before-paragraph'; body = '<section><p>FIRST</p><poem><stanza><v>FIRST VERSE</v><v>abc</v></stanza></poem><p id="untouched">AFTER POEM</p></section>'; position = 'middle'; container = 'stanza'; containerId = ''; caret = $true; untouched = 'untouched' },
        @{ id = 'split-section-start'; body = '<section id="target-section-start"><p>First</p><p>Last</p></section>'; position = 'start'; containerId = 'target-section-start'; rejected = $true },
        @{ id = 'split-section-end'; body = '<section id="target-section-end"><p>First</p><p>Last</p></section>'; position = 'end'; containerId = 'target-section-end' },
        @{ id = 'split-stanza-middle'; body = '<section><p>Anchor</p><poem><stanza><v>First</v><v>Middle</v></stanza></poem></section>'; position = 'middle'; container = 'stanza'; containerId = '' },
        @{ id = 'split-invalid-container'; body = '<epigraph id="target-epigraph"><p>Quoted</p><p>Tail</p></epigraph>'; position = 'middle'; container = 'epigraph'; containerId = 'target-epigraph'; rejected = $true }
		,@{ id = 'split-fault-before'; route = 'wrapper'; body = '<section id="fault-before"><p>First</p><p>Last</p></section>'; position = 'middle'; containerId = 'fault-before'; fault = 'before-mutation'; documentChanged = $false }
		,@{ id = 'split-fault-after'; route = 'wrapper'; body = '<section id="fault-after"><p>First</p><p>Last</p></section>'; position = 'middle'; containerId = 'fault-after'; fault = 'after-first-mutation'; documentChanged = $true }
    )
    $knownCaseIds = @($cases | ForEach-Object { $_.id })
    foreach ($requested in $CaseId) {
        if ($requested -notin $knownCaseIds) { throw "Unknown Split runtime case: $requested" }
    }
    $selectedCases = @($cases | Where-Object { -not $CaseId -or $_.id -in $CaseId })
    $selected = $selectedCases.Count; $started = 0; $completed = 0; $passed = 0; $failed = 0
    if($selected -eq 0) { throw 'No Split runtime cases were selected.' }
    foreach($testCase in $selectedCases) {
		$started++
		try {
		$case = $testCase
        $fixture = Join-Path $directory ($case.id + '.fb2')
        $report = Join-Path $directory ($case.id + '.tsv')
        $reopenReport = Join-Path $directory ($case.id + '.reopen.tsv')
        $trace = Join-Path $directory ($case.id + '.trace.tsv')
        @("<?xml version=`"1.0`" encoding=`"utf-8`"?>", "<FictionBook xmlns=`"http://www.gribuser.ru/xml/fictionbook/2.0`" xmlns:l=`"http://www.w3.org/1999/xlink`"><description><title-info><genre>prose</genre><author><first-name>T</first-name><last-name>T</last-name></author><book-title>$($case.id)</book-title><lang>en</lang></title-info><document-info><author><nickname>Test</nickname></author><program-used>test</program-used><date>2026-01-01</date><id>$($case.id)</id><version>1.0</version></document-info></description><body>$($case.body)</body></FictionBook>") | Set-Content -LiteralPath $fixture -Encoding utf8
        if ($case.ContainsKey('untouched')) {
            $originalFixture = Join-Path $directory ($case.id + '.before.fb2')
            Copy-Item -LiteralPath $fixture -Destination $originalFixture
            Assert-Fb2Schema $originalFixture
        }
		$oldMode, $oldScenario, $oldPosition, $oldContainer, $oldContainerId, $oldReject, $oldTrace, $oldTraceCase, $oldFault, $oldRoute, $oldCaret, $oldSelectionStart, $oldSelectionEnd = $env:FBE_NEXT_TEST_MODE, $env:FBE_NEXT_TEST_SCENARIO, $env:FBE_NEXT_TEST_SPLIT_POSITION, $env:FBE_NEXT_TEST_SPLIT_CONTAINER_CLASS, $env:FBE_NEXT_TEST_SPLIT_CONTAINER_ID, $env:FBE_NEXT_TEST_SPLIT_EXPECT_REJECT, $env:FBE_NEXT_TEST_STRUCTURE_TRACE, $env:FBE_NEXT_TEST_STRUCTURE_CASE, $env:FBE_NEXT_TEST_SPLIT_FAULT, $env:FBE_NEXT_TEST_STRUCTURE_ROUTE, $env:FBE_NEXT_TEST_SPLIT_CARET, $env:FBE_NEXT_TEST_SPLIT_SELECTION_START, $env:FBE_NEXT_TEST_SPLIT_SELECTION_END
        try {
            $env:FBE_NEXT_TEST_MODE = '1'; $env:FBE_NEXT_TEST_SCENARIO = 'split-container'; $env:FBE_NEXT_TEST_SPLIT_POSITION = $case.position
            $env:FBE_NEXT_TEST_SPLIT_CONTAINER_CLASS = if($case.ContainsKey('container')) { $case.container } else { $null }
            $env:FBE_NEXT_TEST_SPLIT_CONTAINER_ID = $case.containerId
            $env:FBE_NEXT_TEST_SPLIT_EXPECT_REJECT = if($case.ContainsKey('rejected')) { '1' } else { $null }
            $env:FBE_NEXT_TEST_SPLIT_FAULT = if($case.ContainsKey('fault')) { $case.fault } else { $null }
			$env:FBE_NEXT_TEST_STRUCTURE_ROUTE = if($case.ContainsKey('route')) { $case.route } else { $null }
			$env:FBE_NEXT_TEST_SPLIT_SELECTION_START = if($case.ContainsKey('selectionStart')) { $case.selectionStart } else { $null }
			$env:FBE_NEXT_TEST_SPLIT_SELECTION_END = if($case.ContainsKey('selectionEnd')) { $case.selectionEnd } else { $null }
			$env:FBE_NEXT_TEST_SPLIT_CARET = if($case.ContainsKey('caret')) { '1' } else { $null }
            $env:FBE_NEXT_TEST_STRUCTURE_TRACE = $trace; $env:FBE_NEXT_TEST_STRUCTURE_CASE = $case.id
            $process = Start-Process -FilePath $FbeExe -ArgumentList @('--portable', '-b', $report, $fixture) -WorkingDirectory (Split-Path $FbeExe) -PassThru
            if(-not $process.WaitForExit($TimeoutSeconds * 1000)) { Stop-Process -Id $process.Id -Force; throw "FBE timed out for $($case.id)." }
            if($process.ExitCode -ne 0) { throw "FBE failed for $($case.id): exit $($process.ExitCode)." }
        } finally {
			$env:FBE_NEXT_TEST_MODE, $env:FBE_NEXT_TEST_SCENARIO, $env:FBE_NEXT_TEST_SPLIT_POSITION, $env:FBE_NEXT_TEST_SPLIT_CONTAINER_CLASS, $env:FBE_NEXT_TEST_SPLIT_CONTAINER_ID, $env:FBE_NEXT_TEST_SPLIT_EXPECT_REJECT, $env:FBE_NEXT_TEST_STRUCTURE_TRACE, $env:FBE_NEXT_TEST_STRUCTURE_CASE, $env:FBE_NEXT_TEST_SPLIT_FAULT, $env:FBE_NEXT_TEST_STRUCTURE_ROUTE, $env:FBE_NEXT_TEST_SPLIT_CARET, $env:FBE_NEXT_TEST_SPLIT_SELECTION_START, $env:FBE_NEXT_TEST_SPLIT_SELECTION_END = $oldMode, $oldScenario, $oldPosition, $oldContainer, $oldContainerId, $oldReject, $oldTrace, $oldTraceCase, $oldFault, $oldRoute, $oldCaret, $oldSelectionStart, $oldSelectionEnd
        }
        $row = Import-Csv -LiteralPath $report -Delimiter "`t"
        if(@($row).Count -ne 1 -or $row.result -ne 'pass') { throw "Split runtime contract failed for $($case.id): $($row | ConvertTo-Json -Compress)" }
		if($case.ContainsKey('fault')) {
			if($row.check_status -ne 'applied' -or $row.apply_status -ne 'failed' -or $row.hresult -ne '0x80004005' -or $row.fault_error -ne '0x80004005' -or $row.document_changed -ne $(if($case.documentChanged){'1'}else{'0'}) -or $row.before_equals_undo -ne '1') { throw "Split fault contract failed for $($case.id): $($row | ConvertTo-Json -Compress)" }
			$completed++; $passed++; continue
		}
        foreach($property in @('requested_container','actual_container','selection_collapsed','selection_start_relative','selection_end_relative')) {
            if(-not ($row.PSObject.Properties.Name -contains $property) -or [string]::IsNullOrWhiteSpace($row.$property)) { throw "Split runtime diagnostic $property is missing for $($case.id)." }
        }
        if($row.requested_container -ne $row.actual_container) { throw "Split scenario selected the wrong container for $($case.id): requested $($row.requested_container), actual $($row.actual_container)." }
        $requiredProperties = if($case.ContainsKey('rejected')) { @('check_dom_unchanged','check_selection_unchanged','check_dirty_unchanged') } else { @('check_allowed','check_dom_unchanged','check_selection_unchanged','check_dirty_unchanged','changed','before_equals_undo','after_equals_redo','selection_in_new','saved') }
        if($case.ContainsKey('fragments')) { $requiredProperties += 'fragments_preserved' }
		if($case.ContainsKey('caret')) { $requiredProperties += @('caret_inserted','caret_undo_redo') }
        foreach($property in $requiredProperties) {
            if($row.$property -ne '1') { throw "Split runtime assertion $property failed for $($case.id)." }
        }
		if($case.ContainsKey('fragments') -and ($row.selection_text -ne '123' -or $row.new_title_text -ne '123' -or $row.new_remaining_text -notmatch 'ZZZ')) { throw "Split selection must create the new container title and preserve its remainder for $($case.id): $($row | ConvertTo-Json -Compress)" }
		if($case.ContainsKey('multi') -and ($row.selection_text -notmatch '111' -or $row.selection_text -notmatch '222' -or $row.selection_text -notmatch '333' -or $row.new_title_text -notmatch '111' -or $row.new_title_text -notmatch '333')) { throw "Split multi-paragraph selection did not retain both boundaries for $($case.id): $($row | ConvertTo-Json -Compress)" }
		if($case.ContainsKey('existingTitle')) {
			[xml]$savedForTitles = Get-Content -LiteralPath $fixture -Raw
			$sections = @($savedForTitles.SelectNodes('//*[local-name()="section"]'))
			if($sections.Count -lt 2 -or $sections[0].SelectSingleNode('./*[local-name()="title"]/*[local-name()="p"]')?.InnerText -ne 'Existing title' -or $sections[1].SelectSingleNode('./*[local-name()="title"]/*[local-name()="p"]')?.InnerText -ne '123') {
				throw "Split with an existing section title did not preserve old/new titles for $($case.id)."
			}
		}
        if($case.ContainsKey('rejected') -and $row.check_allowed -ne '0') { throw "Rejected Split case was enabled: $($case.id)." }
        $traceRows = Import-Csv -LiteralPath $trace -Delimiter "`t"
        foreach($property in @('phase', 'event', 'hresult')) { if(-not ($traceRows[0].PSObject.Properties.Name -contains $property)) { throw "Malformed StructuralTrace TSV for $($case.id): missing $property" } }
        if($case.ContainsKey('rejected')) {
            if(@($traceRows | Where-Object { $_.phase -eq 'preflight-complete' -and $_.event -eq 'after' }).Count) { throw "Rejected Split case reached preflight completion: $($case.id)." }
        } else {
			if(-not $case.ContainsKey('route')) {
				foreach($phase in @('split-enter','preflight-complete','undo-begin','insert-container','undo-end','selection-update','split-success')) {
					if(-not @($traceRows | Where-Object { $_.phase -eq $phase -and $_.event -eq 'after' }).Count) { throw "Incomplete Split trace for $($case.id): $phase" }
				}
				if(@($traceRows | Where-Object { $_.event -in @('exception','failure') }).Count) { throw "Split trace has a failure for $($case.id)." }
			}
            Assert-Fb2Schema $fixture
            if ($case.ContainsKey('inlineAnchor')) {
                [xml]$savedBook = Get-Content -LiteralPath $fixture -Raw
                $anchor = $savedBook.SelectSingleNode('//*[@id="split-inline-anchor"]')
                if (!$anchor -or $anchor.InnerText.Trim() -cne 'AAA') {
                    throw 'A split inside a paragraph must retain its anchor on the original fragment.'
                }
            }
            if ($case.ContainsKey('emptyLines')) {
                [xml]$savedBook = Get-Content -LiteralPath $fixture -Raw
                $sections = @($savedBook.SelectNodes('//*[local-name()="body"]/*[local-name()="section"]'))
                if ($sections.Count -ne 2) { throw 'Split must produce exactly two sections.' }
                $beforeChildren = @($sections[0].SelectNodes('./*'))
                $afterChildren = @($sections[1].SelectNodes('./*'))
                $nbsp = [char]0x00A0
                if (($beforeChildren.LocalName -join ',') -cne 'p,empty-line' -or
                    ($afterChildren.LocalName -join ',') -cne 'title,empty-line,empty-line,p,p,empty-line' -or
                    $beforeChildren[0].InnerText -cne "First A${nbsp}B." -or
                    $afterChildren[0].InnerText -cne 'Heading' -or
                    $afterChildren[3].InnerText -cne "Last C${nbsp}D." -or
                    $afterChildren[4].InnerText -cne [string]$nbsp) {
                    throw 'Split changed the location of empty lines, the title or explicit NBSPs.'
                }
            }
            if ($case.ContainsKey('untouched')) {
                [xml]$original = Get-Content -LiteralPath $originalFixture -Raw
                [xml]$savedBook = Get-Content -LiteralPath $fixture -Raw
                $xpath = "//*[@id='$($case.untouched)']"
                $beforeNodes = @($original.SelectNodes($xpath))
                $afterNodes = @($savedBook.SelectNodes($xpath))
                if ($beforeNodes.Count -ne 1 -or $afterNodes.Count -ne 1 -or
                    $beforeNodes[0].ParentNode.LocalName -ne $afterNodes[0].ParentNode.LocalName -or
                    $beforeNodes[0].OuterXml -cne $afterNodes[0].OuterXml) {
                    throw "Split moved or changed content outside the selected container for $($case.id)."
                }
                $expectedPrevious = if ($case['container'] -eq 'stanza') { 'poem' } else { 'section' }
                if ($afterNodes[0].PreviousSibling.LocalName -ne $expectedPrevious) {
                    throw "Split changed the location of untouched content for $($case.id)."
                }
            }
            if($case.ContainsKey('backlink')) {
                $savedXml = Get-Content -Raw -LiteralPath $fixture
                if($savedXml -notmatch 'id="target-section-middle"' -or $savedXml -notmatch 'href="#target-section-middle"') { throw "Split did not preserve the moved id/backlink for $($case.id)." }
            }
            if($case.containerId) {
                $oldMode, $oldScenario, $oldContainerId = $env:FBE_NEXT_TEST_MODE, $env:FBE_NEXT_TEST_SCENARIO, $env:FBE_NEXT_TEST_SPLIT_CONTAINER_ID
                try {
                    $env:FBE_NEXT_TEST_MODE = '1'; $env:FBE_NEXT_TEST_SCENARIO = 'split-container-reopen'; $env:FBE_NEXT_TEST_SPLIT_CONTAINER_ID = $case.containerId
                    $process = Start-Process -FilePath $FbeExe -ArgumentList @('--portable', '-b', $reopenReport, $fixture) -WorkingDirectory (Split-Path $FbeExe) -PassThru
                    if(-not $process.WaitForExit($TimeoutSeconds * 1000)) { Stop-Process -Id $process.Id -Force; throw "FBE timed out reopening $($case.id)." }
                    if($process.ExitCode -ne 0) { throw "FBE failed reopening $($case.id): exit $($process.ExitCode)." }
                } finally {
                    $env:FBE_NEXT_TEST_MODE, $env:FBE_NEXT_TEST_SCENARIO, $env:FBE_NEXT_TEST_SPLIT_CONTAINER_ID = $oldMode, $oldScenario, $oldContainerId
                }
                $reopen = Import-Csv -LiteralPath $reopenReport -Delimiter "`t"
                if(@($reopen).Count -ne 1 -or $reopen.result -ne 'pass' -or $reopen.id_restored -ne '1' -or $reopen.section_complete -ne '1' -or $reopen.saved -ne '1') { throw "Split reopen contract failed for $($case.id): $($reopen | ConvertTo-Json -Compress)" }
            }
            Assert-Fb2Schema $fixture
        }
        $completed++; $passed++
        } catch {
            $failed++
            foreach($evidence in @($fixture, (Join-Path $directory ($case.id + '.before.fb2')), $report, $trace, $reopenReport)) {
                if($evidence -and (Test-Path -LiteralPath $evidence -PathType Leaf)) { Copy-Item -LiteralPath $evidence -Destination $isolation.Root -Force }
            }
            Write-Host "Split scenario counters: selected=$selected started=$started completed=$completed passed=$passed failed=$failed"
            throw
        }
    }
    Write-Host "Split scenario counters: selected=$selected started=$started completed=$completed passed=$passed failed=$failed"
    if($selected -le 0 -or $started -ne $selected -or $completed -ne $selected -or $failed -ne 0) { throw 'Split scenario execution accounting failed.' }
    Write-Host 'Production SplitContainer MSHTML Undo/Redo passed.'
$isolationPassed = $true
} finally { Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $isolationPassed -KeepArtifacts:$KeepArtifacts }
