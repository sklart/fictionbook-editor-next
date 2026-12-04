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

$suffixes = 'imported.fb2','failed-import.fb2'
$existing = @($suffixes | ForEach-Object { Join-Path $root "book.$_" })
for ($i = 0; $i -lt $existing.Count; ++$i) {
    [IO.File]::WriteAllText($existing[$i], "Existing diagnostic copy $i")
}
$preserved = @($epub) + $existing
$before = Get-FileHash -LiteralPath $preserved
$profile = Join-Path $root 'profile.json'
'{"schemaVersion":1,"converters":{"import-epub":{"SaveFb2Copy":1,"SaveIntermediateFb2OnError":1}}}' |
    Set-Content -LiteralPath $profile -Encoding utf8
$output = Join-Path $root 'result.fb2'
foreach ($number in 2,3) {
    & $exe import $epub --output-file $output --overwrite --profile $profile --no-report
    if ($LASTEXITCODE -ne 1) { throw 'Expected a successful import with warnings.' }
    $generated = @($suffixes | ForEach-Object { Join-Path $root "book.$number.$_" })
    foreach ($copy in $generated) {
        if ([IO.File]::ReadAllText($copy) -cne [IO.File]::ReadAllText($output)) {
            throw "Diagnostic copy differs from the primary FB2: $copy"
        }
    }
    if (Compare-Object $before (Get-FileHash -LiteralPath $preserved) -Property Path,Hash) {
        throw 'A source or existing diagnostic FB2 was overwritten.'
    }
    $preserved += $generated
    $before = Get-FileHash -LiteralPath $preserved
}
if (Get-ChildItem -LiteralPath $root -Force -Filter '.fbe-epub-*.tmp') { throw 'A temporary copy was left behind.' }
$before | Select-Object Path,Hash | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $root 'preserved-sha256.json') -Encoding utf8
Write-Host "EPUB diagnostic copies passed: $root"
