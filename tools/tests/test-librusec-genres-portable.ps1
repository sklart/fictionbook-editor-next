<# Exercises the genre resolver through FBE.exe in a clean portable copy. #>
[CmdletBinding()]
param([string]$FbeExecutable)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
if (-not $FbeExecutable) { $FbeExecutable = Join-Path $root 'out\Release\FBE.exe' }
$FbeExecutable = (Resolve-Path -LiteralPath $FbeExecutable).Path
$manifest = Get-Content -Raw -LiteralPath (Join-Path $root 'packaging\package-manifest.json') | ConvertFrom-Json
foreach ($name in @('genres.txt', 'genres.rus.txt', 'genres.ukr.txt', 'genres.librusec.txt', 'genres.rus.librusec.txt')) {
    if ($manifest.core.required -notcontains $name) { throw "Package manifest does not require $name." }
}

$testDirectory = Join-Path $root ('out/tests/librusec-genres-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $testDirectory | Out-Null
Copy-Item -LiteralPath $FbeExecutable -Destination (Join-Path $testDirectory 'FBE.exe')
foreach ($name in @('genres.txt', 'genres.rus.txt', 'genres.ukr.txt', 'genres.txt_L', 'genres.rus.txt_L')) {
    Copy-Item -LiteralPath (Join-Path $root "runtime\$name") -Destination (Join-Path $testDirectory $name)
}
Copy-Item -LiteralPath (Join-Path $root 'runtime\genres.txt_L') -Destination (Join-Path $testDirectory 'genres.librusec.txt')
Copy-Item -LiteralPath (Join-Path $root 'runtime\genres.rus.txt_L') -Destination (Join-Path $testDirectory 'genres.rus.librusec.txt')

function Set-Catalog([string]$Catalog, [int]$Language) {
    $settingsDir = Join-Path $testDirectory 'Data\Settings'
    New-Item -ItemType Directory -Path $settingsDir -Force | Out-Null
    @"
<?xml version="1.0" encoding="utf-8"?>
<FBE><Settings ID="0"><IntefaceLangID>$Language</IntefaceLangID><GenreCatalog>$Catalog</GenreCatalog></Settings></FBE>
"@ | Set-Content -LiteralPath (Join-Path $settingsDir 'Settings.xml') -Encoding UTF8
}

function Invoke-Resolver() {
    $stdout = Join-Path $testDirectory 'resolver.stdout'
    $stderr = Join-Path $testDirectory 'resolver.stderr'
    Remove-Item -LiteralPath $stdout,$stderr -Force -ErrorAction SilentlyContinue
    $process = Start-Process -FilePath (Join-Path $testDirectory 'FBE.exe') -ArgumentList @('--portable', '--print-genre-catalog') -WorkingDirectory $testDirectory -Wait -PassThru -NoNewWindow -RedirectStandardOutput $stdout -RedirectStandardError $stderr
    if ($process.ExitCode -ne 0) { throw "Genre resolver exited with $($process.ExitCode): $(Get-Content -LiteralPath $stderr -Raw -ErrorAction SilentlyContinue)" }
    return (Get-Content -LiteralPath $stdout -Raw | ConvertFrom-Json)
}

# Explicit IDs avoid dependence on the test machine's UI language.
$english = 0xFBE001
$russian = 0xFBE002
$ukrainian = 0xFBE003

# Use the same generator as portable and NSIS staging.
$langDirectory = Join-Path $testDirectory 'Lang'
& (Join-Path $root 'tools/localization/export-runtime-lang.ps1') -OutputDirectory $langDirectory
$locales = @('en-US','ru-RU','uk-UA','de-DE','fr-FR','es-ES','it-IT','pl-PL','pt-PT','nl-NL','cs-CZ','bg-BG')
for ($index = 0; $index -lt $locales.Count; $index++) {
    foreach ($catalog in @('Standard', 'Librusec')) {
        Set-Catalog $catalog ($english + $index)
        $result = Invoke-Resolver
        $expected = "Lang\$($locales[$index])\genres.$($catalog.ToLowerInvariant()).txt"
        if ($result.catalog -cne $catalog -or $result.resolvedFile -cne $expected -or
            -not (Test-Path -LiteralPath (Join-Path $testDirectory $expected) -PathType Leaf)) {
            throw "$catalog for $($locales[$index]) resolved to '$($result.resolvedFile)', expected '$expected'."
        }
    }
}
Set-Catalog Librusec $ukrainian
$ukTable = Join-Path $langDirectory 'uk-UA/genres.librusec.txt'
if ((Get-Content -Raw -Encoding UTF8 -LiteralPath $ukTable) -notmatch '(?m)^ sf_space_opera Космічна опера$') {
    throw 'The Ukrainian Librusec file does not contain its expanded, translated genre.'
}
Remove-Item -LiteralPath $ukTable
$result = Invoke-Resolver
if ($result.resolvedFile -cne 'Lang\en-US\genres.librusec.txt') {
    throw 'A missing localized list must fall back to the same English catalog.'
}
Rename-Item -LiteralPath $langDirectory -NewName 'Lang-removed-for-legacy-test'

# Repeat the original contracts using the files shipped in historical packages.
Set-Catalog Standard $english
$result = Invoke-Resolver
if ($result.catalog -ne 'Standard' -or $result.resolvedFile -ne 'genres.txt') { throw 'Standard English catalog was not resolved.' }

Set-Catalog Librusec $english
$result = Invoke-Resolver
if ($result.catalog -ne 'Librusec' -or $result.resolvedFile -ne 'genres.librusec.txt') { throw 'Librusec English catalog was not resolved.' }
# The setting survives a restart because the same clean portable Data file is read again.
$result = Invoke-Resolver
if ($result.catalog -ne 'Librusec' -or $result.resolvedFile -ne 'genres.librusec.txt') { throw 'Portable Librusec selection did not persist.' }

Set-Catalog Librusec $russian
$result = Invoke-Resolver
if ($result.resolvedFile -ne 'genres.rus.librusec.txt') { throw 'Librusec Russian catalog was not resolved.' }

Set-Catalog Librusec $ukrainian
$result = Invoke-Resolver
if ($result.resolvedFile -ne 'genres.ukr.txt' -or -not [string]::IsNullOrEmpty($result.legacyFile)) { throw 'Ukrainian Librusec fallback policy is not explicit.' }

Set-Catalog Librusec $english
Remove-Item -LiteralPath (Join-Path $testDirectory 'genres.librusec.txt') -Force
$result = Invoke-Resolver
if ($result.resolvedFile -ne 'genres.txt_L') { throw 'Legacy Librusec fallback was not resolved.' }

Remove-Item -LiteralPath (Join-Path $testDirectory 'genres.txt_L')
$result = Invoke-Resolver
if ($result.resolvedFile -cne 'Lang\en-US\genres.librusec.txt') {
    throw 'Missing generated and legacy lists must identify the missing catalog.'
}

Write-Host 'Localized genre resolver (12 locales × 2 catalogs), English and legacy fallbacks passed.'
Write-Host "Resolver evidence: $testDirectory"
