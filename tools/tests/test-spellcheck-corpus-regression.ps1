<# Fixed quality and relative-performance guard for shipped Hunspell dictionaries. #>
[CmdletBinding()]
param([string]$Configuration = 'Release', [ValidateSet('Win32','x64')][string]$Platform = 'Win32')
$ErrorActionPreference = 'Stop'
$OutputEncoding = [System.Text.UTF8Encoding]::new($false)
[Console]::OutputEncoding = $OutputEncoding
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$platformPath = if ($Platform -eq 'x64') { 'x64\' } else { '' }
$corpus = Join-Path $PSScriptRoot 'spellcheck-corpus'
$baseline = Get-Content -Raw -LiteralPath (Join-Path $corpus 'fixtures\fb2\baseline.json') | ConvertFrom-Json
& (Join-Path $corpus 'build-hunspell-probe.ps1') -Configuration $Configuration -Platform $Platform
if ($LASTEXITCODE) { throw 'Cannot build native Hunspell regression probe.' }
$probe = Join-Path $root "out\$($platformPath)tools\hunspell-probe.exe"
function Get-Result([string]$Dictionary, [string[]]$Words) {
    $input = [IO.Path]::GetTempFileName()
    try { [IO.File]::WriteAllLines($input, $Words, [Text.UTF8Encoding]::new($false)); return (& $probe -d $Dictionary --benchmark $input | ConvertFrom-StringData) }
    finally { Remove-Item -LiteralPath $input -Force -ErrorAction SilentlyContinue }
}
function Get-Suggestions([string]$Dictionary, [string[]]$Words) {
    $input = [IO.Path]::GetTempFileName()
    try {
        [IO.File]::WriteAllLines($input, $Words, [Text.UTF8Encoding]::new($false))
        $result = @{}
        foreach($line in @(& $probe -d $Dictionary --suggest-file $input)) {
            $parts = $line -split "`t", 2
            $result[$parts[0]] = if($parts.Count -gt 1 -and $parts[1]) { @($parts[1] -split '\|') } else { @() }
        }
        return $result
    } finally { Remove-Item -LiteralPath $input -Force -ErrorAction SilentlyContinue }
}
function Get-Rejected([string]$Dictionary, [string[]]$Words) {
    $input = [IO.Path]::GetTempFileName()
    try {
        [IO.File]::WriteAllLines($input, $Words, [Text.UTF8Encoding]::new($false))
        return @(& $probe -d $Dictionary -l $input | Where-Object { $_ })
    } finally { Remove-Item -LiteralPath $input -Force -ErrorAction SilentlyContinue }
}
foreach($property in $baseline.languages.psobject.Properties) {
    $case = $property.Value; [xml]$fb2 = Get-Content -Raw -LiteralPath (Join-Path $corpus "fixtures\fb2\$($case.file)")
    $words = @([regex]::Matches($fb2.FictionBook.body.InnerText, "[\p{L}\p{N}]+(?:['’ʼ-][\p{L}\p{N}]+)*") | ForEach-Object Value)
    $dictionary = Join-Path $root "out\$platformPath$Configuration\Dict\$($case.dictionary)"
    $result = Get-Result $dictionary $words
    $rejectedWords = Get-Rejected $dictionary $words
    $expectedRejected = @($case.falsePositives) + @($case.knownTypos.psobject.Properties.Name)
    $difference = Compare-Object -ReferenceObject @($expectedRejected | Sort-Object) -DifferenceObject @($rejectedWords | Sort-Object)
    if([int]$result.rejected -ne [int]$case.rejected) { throw "$($property.Name): rejected baseline changed: $($result.rejected)" }
    if($difference) { throw "$($property.Name): rejected-word baseline changed: $($difference | Out-String)" }
    foreach($word in @($case.falsePositives)) {
        if($rejectedWords -notcontains $word) { throw "$($property.Name): known false-positive baseline changed: $word" }
    }
    $suggestions = Get-Suggestions $dictionary @($expectedRejected)
    foreach($typo in $case.knownTypos.psobject.Properties) {
        if(-not $suggestions.ContainsKey($typo.Name)) { throw "$($property.Name): typo was silently accepted: $($typo.Name)" }
        foreach($expected in @($typo.Value)) { if($suggestions[$typo.Name] -notcontains $expected) { throw "$($property.Name): missing suggestion $expected for $($typo.Name)" } }
    }
    foreach($ordered in $case.firstSuggestion.psobject.Properties) {
        $orderedSuggestions = @($suggestions[$ordered.Name])
        if($orderedSuggestions.Count -eq 0 -or $orderedSuggestions[0] -ne [string]$ordered.Value) { throw "$($property.Name): first suggestion order changed for $($ordered.Name)" }
    }
    $benchmarkWords = @(); foreach($repeat in 1..[int]$baseline.benchmarkRepeats) { $benchmarkWords += $words }
    $benchmark = Get-Result $dictionary $benchmarkWords
    foreach($metric in 'load','check','suggest') { if([int]$benchmark."${metric}_ms" -gt [int]([double]$case.referenceMs.$metric * [double]$baseline.allowedRelativeSlowdown + 50)) { throw "$($property.Name): $metric performance regression" } }
}
Write-Host 'Fixed Hunspell corpus quality and relative performance baseline passed.'
