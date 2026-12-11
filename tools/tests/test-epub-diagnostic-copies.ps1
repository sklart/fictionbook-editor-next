[CmdletBinding()]
param([string]$FbeConvertExe = (Join-Path $PSScriptRoot '../../out/Release/FBEConvertCLI.exe'))

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$exe = (Resolve-Path -LiteralPath $FbeConvertExe).Path
$root = Join-Path $repo ('out/tests/epub-diagnostic-copies-' + [guid]::NewGuid().ToString('N').Substring(0,8))
New-Item -ItemType Directory -Path $root | Out-Null
$epub = Join-Path $root 'book.epub'
$fixture = Join-Path $PSScriptRoot 'fb2-export-epub-xhtml11-smoke.fb2'
& $exe export $fixture --format epub --epub-version 2 --output-file $epub --no-report
if ($LASTEXITCODE -notin 0,1) { throw 'Could not produce the EPUB fixture.' }

$badEpub = Join-Path $root 'Error-test.epub'
Copy-Item -LiteralPath $epub -Destination $badEpub
Add-Type -AssemblyName System.IO.Compression.FileSystem
$chapterPath = 'OEBPS/text/chapter_001.xhtml'
$archive = [IO.Compression.ZipFile]::Open($badEpub, [IO.Compression.ZipArchiveMode]::Update)
try {
    $entry = $archive.GetEntry($chapterPath)
    $reader = [IO.StreamReader]::new($entry.Open())
    try { $chapter = $reader.ReadToEnd() } finally { $reader.Dispose() }
    if (!$chapter.Contains('</body>')) { throw 'Fixture chapter body is missing.' }
    # The importer retains the table cell attribute. FB2 XSD requires an integer here.
    $table = '<table><tr><td colspan="invalid">FB2 validation test.</td></tr></table>'
    $entry.Delete()
    $writer = [IO.StreamWriter]::new($archive.CreateEntry($chapterPath).Open(), [Text.UTF8Encoding]::new($false))
    try { $writer.Write($chapter.Replace('</body>', "$table</body>")) } finally { $writer.Dispose() }
} finally {
    $archive.Dispose()
}

$existing = @((Join-Path $root 'book.imported.fb2'), (Join-Path $root 'Error-test.failed-import.fb2'))
foreach ($copy in $existing) { [IO.File]::WriteAllText($copy, 'Existing diagnostic copy') }
$preserved = @($epub, $badEpub) + $existing
$before = Get-FileHash -LiteralPath $preserved
$profile = Join-Path $root 'profile.json'
'{"schemaVersion":1,"converters":{"import-epub":{"SaveFb2Copy":1,"SaveIntermediateFb2OnError":1,"ImportTables":1,"ValidateResult":1}}}' |
    Set-Content -LiteralPath $profile -Encoding utf8
$output = Join-Path $root 'result.fb2'
$badOutput = Join-Path $root 'failed-result.fb2'
foreach ($number in 2,3) {
    & $exe import $epub --output-file $output --overwrite --profile $profile --no-report
    if ($LASTEXITCODE -ne 1) { throw 'Expected a successful import with warnings.' }
    $successCopy = Join-Path $root "book.$number.imported.fb2"
    if ([IO.File]::ReadAllText($successCopy) -cne [IO.File]::ReadAllText($output)) {
        throw "Diagnostic copy differs from the primary FB2: $successCopy"
    }
    if (Get-ChildItem -LiteralPath $root -Filter 'book*.failed-import.fb2') {
        throw 'A successful import with warnings created a failed-import copy.'
    }

    $errorText = & $exe import $badEpub --output-file $badOutput --overwrite --profile $profile --no-report 2>&1
    if ($LASTEXITCODE -ne 5 -or ($errorText -join "`n") -notmatch 'FB2 schema validation failed:') {
        throw "Expected an FB2 schema error: $errorText"
    }
    if (Test-Path -LiteralPath $badOutput) { throw 'Failed import wrote the primary result.' }
    if (Get-ChildItem -LiteralPath $root -Filter 'Error-test*.imported.fb2') {
        throw 'Failed import created an imported copy.'
    }
    $failedCopy = Join-Path $root "Error-test.$number.failed-import.fb2"
    [xml]$diagnostic = Get-Content -LiteralPath $failedCopy -Raw -Encoding utf8
    if ($diagnostic.DocumentElement.LocalName -cne 'FictionBook' -or
        !$diagnostic.SelectSingleNode('//*[local-name()="td" and @colspan="invalid"]')) {
        throw 'Diagnostic FB2 does not contain the table cell rejected by the schema.'
    }
    if (Compare-Object $before (Get-FileHash -LiteralPath $preserved) -Property Path,Hash) {
        throw 'A source or existing diagnostic FB2 was overwritten.'
    }
    $preserved += $successCopy, $failedCopy
    $before = Get-FileHash -LiteralPath $preserved
}
if (Get-ChildItem -LiteralPath $root -Force -Filter '.fbe-epub-*.tmp') { throw 'A temporary copy was left behind.' }
$before | Select-Object Path,Hash | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $root 'preserved-sha256.json') -Encoding utf8
Write-Host "EPUB diagnostic copies passed: $root"
# The rejected input deliberately returned 5, which was asserted above.
$global:LASTEXITCODE = 0
