<# Uses the production FBE MSHTML load/normalize/save route with loose inline
content, a BR and an empty paragraph.  It deliberately does not reuse a table
scenario: this test exercises CFBEView::Normalize and VisualDomNormalizer. #>
[CmdletBinding()]
param([string]$FbeExe = (Join-Path $PSScriptRoot '..\..\out\Release\FBE.exe'), [int]$TimeoutSeconds = 180, [switch]$KeepArtifacts, [switch]$SkipClipboard)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
. (Join-Path $PSScriptRoot 'RuntimeClipboardSnapshot.ps1')
$isolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'visual-dom-normalizer'
$directory = $isolation.Root
$fixture = Join-Path $directory 'normalizer.fb2'
$report = Join-Path $directory 'normalizer.tsv'
$passed = $false
$clipboardSnapshot = $null
try {
    if (-not $SkipClipboard) { $clipboardSnapshot = Save-FbeRuntimeClipboard }
    # Keep this document/view probe independent of migrated user preferences.
    $null = New-IsolatedFbeSettingsSeed -Isolation $isolation
    @"
<?xml version="1.0" encoding="utf-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>prose</genre><author><first-name>T</first-name><last-name>T</last-name></author><book-title>Normalizer</book-title><lang>en</lang></title-info><document-info><program-used>test</program-used><id>normalizer-test</id><version>1.0</version></document-info></description><body><section><p>До</p><empty-line/><p>После</p></section></body></FictionBook>
"@ | Set-Content -LiteralPath $fixture -Encoding utf8
    $oldMode, $oldScenario, $oldSkipClipboard = $env:FBE_NEXT_TEST_MODE, $env:FBE_NEXT_TEST_SCENARIO, $env:FBE_NEXT_TEST_SKIP_CLIPBOARD
    $invokeNormalizer = {
        $process = Start-Process -FilePath $isolation.Exe -WorkingDirectory $isolation.Runtime -ArgumentList @('--portable', '-b', $report, $fixture) -PassThru
        $exitCode = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario 'visual-dom-normalizer' -Report $report -TimeoutSeconds $TimeoutSeconds
        if($exitCode -ne 0) {
            $details = if (Test-Path -LiteralPath $report -PathType Leaf) {
                Get-Content -LiteralPath $report -Raw
            } else { '<report missing>' }
            throw "FBE normalizer scenario failed: exit $exitCode.`n$details"
        }
    }
    try {
        $env:FBE_NEXT_TEST_MODE = '1'; $env:FBE_NEXT_TEST_SCENARIO = 'visual-dom-normalizer'; $env:FBE_NEXT_TEST_SKIP_CLIPBOARD = if($SkipClipboard) { '1' } else { $null }
        &$invokeNormalizer
    }
    finally { $env:FBE_NEXT_TEST_MODE, $env:FBE_NEXT_TEST_SCENARIO, $env:FBE_NEXT_TEST_SKIP_CLIPBOARD = $oldMode, $oldScenario, $oldSkipClipboard }
    $row = Import-Csv -LiteralPath $report -Delimiter "`t"
    if(@($row).Count -ne 9 -or @($row | Where-Object { $_.case -ne 'paste-normal' -and $_.result -ne 'pass' }).Count -ne 0) { throw "Visual DOM normalizer runtime contract failed: $($row | ConvertTo-Json -Compress)" }
    $byCase = @{}; foreach($entry in $row) { $byCase[$entry.case] = $entry }
    foreach($name in 'single-br', 'double-br', 'empty-p', 'nbsp-p', 'formatted-br') { if(-not $byCase.ContainsKey($name)) { throw "Missing normalizer case: $name" } }
	if($SkipClipboard) {
        if(-not $byCase.ContainsKey('paste-normal') -or $byCase['paste-normal'].result -ne 'skip') { throw 'Clipboard skip was not honored.' }
    } elseif(-not $byCase.ContainsKey('paste-normal') -or $byCase['paste-normal'].result -ne 'pass' -or $byCase['paste-normal'].nbsp -ne '1' -or $byCase['paste-normal'].scope_isolated -ne '1') { throw 'Ordinary Paste did not preserve its local scope and NBSP payload through Normalize.' }
	foreach($name in 'title-single', 'title-nested', 'title-direct-merge') {
		if(-not $byCase.ContainsKey($name) -or $byCase[$name].exact_paragraphs -ne '1' -or $byCase[$name].empty_line -ne '1' -or $byCase[$name].nbsp -ne '1' -or $byCase[$name].formatting -ne '1' -or $byCase[$name].scope_isolated -ne '1') { throw "Title normalizer regression failed for $name." }
	}
    if([int]$byCase['single-br'].paragraphs -ne 2 -or $byCase['single-br'].exact_paragraphs -ne '1') { throw 'A single BR did not become two ordered paragraphs.' }
    if([int]$byCase['double-br'].paragraphs -ne 3 -or $byCase['double-br'].empty_line -ne '1') { throw 'Two BRs did not preserve the intermediate empty line.' }
    if([int]$byCase['empty-p'].paragraphs -ne 3 -or $byCase['empty-p'].exact_paragraphs -ne '1') { throw 'An explicit empty paragraph was lost or reordered.' }
    if($byCase['nbsp-p'].nbsp -ne '1' -or $byCase['formatted-br'].formatting -ne '1') { throw 'NBSP or inline formatting around BR was not preserved.' }
    if(@($row | Where-Object { $_.case -ne 'paste-normal' -and ($_.empty_divs -ne '0' -or $_.brs -ne '0') }).Count -ne 0) { throw 'Normalizer left disposable DIVs or BRs in the resulting DOM.' }
    $saved = New-Object -ComObject Msxml2.DOMDocument.6.0
    if(-not $saved.load($fixture)) { throw "Saved normalization fixture is not XML: $($saved.parseError.reason)" }
    if($saved.selectNodes('//*[local-name()="table"]').length -ne 0) { throw 'Normalizer runtime fixture unexpectedly used a table.' }
    $section = $saved.selectSingleNode('/*[local-name()="FictionBook"]/*[local-name()="body"]/*[local-name()="section"]')
    if(-not $section -or $section.childNodes.length -ne 3 -or $section.childNodes.item(0).nodeName -ne 'p' -or $section.childNodes.item(1).nodeName -ne 'empty-line' -or $section.childNodes.item(2).nodeName -ne 'p' -or $section.childNodes.item(0).text -ne 'До' -or $section.childNodes.item(2).text -ne 'После') { throw 'Open → Save did not preserve the FB2 empty-line in its original position.' }
    try {
        $env:FBE_NEXT_TEST_MODE = '1'; $env:FBE_NEXT_TEST_SCENARIO = 'visual-dom-normalizer'; $env:FBE_NEXT_TEST_SKIP_CLIPBOARD = if($SkipClipboard) { '1' } else { $null }
        &$invokeNormalizer
    }
    finally { $env:FBE_NEXT_TEST_MODE, $env:FBE_NEXT_TEST_SCENARIO, $env:FBE_NEXT_TEST_SKIP_CLIPBOARD = $oldMode, $oldScenario, $oldSkipClipboard }
    if(-not $saved.load($fixture)) { throw "Reopened normalization fixture is not XML: $($saved.parseError.reason)" }
    $section = $saved.selectSingleNode('/*[local-name()="FictionBook"]/*[local-name()="body"]/*[local-name()="section"]')
    if(-not $section -or $section.childNodes.length -ne 3 -or $section.childNodes.item(1).nodeName -ne 'empty-line') { throw 'Open → Save → Reopen lost or moved the FB2 empty-line.' }
    $passed = $true
}
finally {
    try { if ($clipboardSnapshot) { Restore-FbeRuntimeClipboard $clipboardSnapshot } }
    finally { Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $passed -KeepArtifacts:$KeepArtifacts }
}
if($SkipClipboard) { Write-Warning 'Visual DOM normalizer passed without clipboard paste; paste remains unverified.' }
else { Write-Host 'Visual DOM normalizer production runtime passed.' }
