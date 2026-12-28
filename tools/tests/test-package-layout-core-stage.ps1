<# Runs Core staging from isolated compiled-artifact and provenance fixtures. #>
[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$configuration = 'PackageLayoutFixture-' + $PID
$fixtureRoot = Join-Path ([IO.Path]::GetTempPath()) ('fbe-package-layout-core-fixture-' + $PID)
$common = Join-Path $fixtureRoot 'common'
$plugins = Join-Path $common 'Plugins'
$editorRuntime = Join-Path $fixtureRoot 'editor-runtime'
$batch = Join-Path $fixtureRoot 'batch'
$provenance = Join-Path $fixtureRoot 'provenance'
$stage = Join-Path $fixtureRoot 'stage'
try {
    foreach ($path in @($common, $plugins, (Join-Path $common 'Resources'), $editorRuntime, $batch)) {
        New-Item -ItemType Directory -Force -Path $path | Out-Null
    }
    foreach ($name in @('FBE.exe', 'FBV.exe', 'html.xsl', 'Resources\easter_egg.dll')) { Set-Content -LiteralPath (Join-Path $common $name) -Value $name -Encoding ascii }
    foreach ($name in @('ExportHTML.dll', 'ExportDOCX.dll', 'ExportEPUB.dll', 'ImportEPUB.dll', 'ImportEPUBLunaSVG.dll', 'ImportFB3.dll', 'ExportFB3.dll')) { Set-Content -LiteralPath (Join-Path $plugins $name) -Value $name -Encoding ascii }
    foreach ($name in @('ImportMOBI.dll', 'mobi.dll', 'libmobi-COPYING.txt')) { Set-Content -LiteralPath (Join-Path $plugins $name) -Value $name -Encoding ascii }
    foreach ($name in @('ExportPDF.dll', 'cairo-2.dll', 'Cairo-COPYING.txt', 'Cairo-LGPL-2.1.txt', 'Cairo-MPL-1.1.txt', 'Pixman.txt', 'zlib.txt')) { Set-Content -LiteralPath (Join-Path $plugins $name) -Value $name -Encoding ascii }
    foreach ($name in @('Scintilla.dll', 'Lexilla.dll')) { Set-Content -LiteralPath (Join-Path $editorRuntime $name) -Value $name -Encoding ascii }
    Set-Content -LiteralPath (Join-Path $batch 'FBEConvertCLI.exe') -Value 'FBEConvertCLI.exe' -Encoding ascii

    & (Join-Path $repoRoot 'tools\build\build-provenance.ps1') -Action Write -Kind CommonCore -Configuration $configuration -CommonDirectory $common -ProvenanceDirectory $provenance
    & (Join-Path $repoRoot 'tools\build\build-provenance.ps1') -Action Write -Kind Runtime -Configuration $configuration -ProfileDirectory $editorRuntime -BatchDirectory $batch -ProvenanceDirectory $provenance
    & (Join-Path $repoRoot 'tools\build\stage-core.ps1') -Configuration $configuration -OutputDirectory $stage -EditorRuntimeDirectory $editorRuntime -BatchOutputDirectory $batch -ProvenanceDirectory $provenance -BuildOutputDirectory $common

    foreach ($relativePath in @('FBE.exe', 'FBV.exe', 'Plugins\ImportEPUB.dll', 'Plugins\ImportFB3.dll', 'Plugins\ExportFB3.dll',
        'FBEConvertCLI.exe', 'FB3Schemas\fb3_body.xsd', 'FB3Schemas\license.txt', 'LICENSE', 'genres.librusec.txt',
        'Resources\Words.xml', 'Resources\easter_egg.dll', 'THIRD-PARTY-LICENSES\PCRE2.txt', 'THIRD-PARTY-LICENSES\PCRE2-SLJIT.txt', 'THIRD-PARTY-LICENSES\Theme-palettes-MIT.txt')) {
        if (-not (Test-Path -LiteralPath (Join-Path $stage $relativePath) -PathType Leaf)) {
            throw "Layout-driven Core stage omitted: $relativePath"
        }
    }
    $retiredUtility = 'Utilities\Save Sections As Separate Documents'
    if (Test-Path -LiteralPath (Join-Path $stage $retiredUtility)) { throw 'Core stage contains the retired Save Sections utility.' }
    if (Test-Path -LiteralPath (Join-Path $stage 'Utilities\fb2recode')) { throw 'Core stage must not contain retired Utilities\fb2recode.' }
    $portable = Join-Path $fixtureRoot 'portable'
    & (Join-Path $repoRoot 'tools\build\package-portable.ps1') -CoreDirectory $stage -OutputDirectory $portable
    foreach ($relativePath in @('Resources\easter_egg.dll', 'portable.ini', 'Data\Settings\.keep')) {
        if (-not (Test-Path -LiteralPath (Join-Path $portable $relativePath))) { throw "Portable layout omitted: $relativePath" }
    }
    $license = 'THIRD-PARTY-LICENSES\Theme-palettes-MIT.txt'
    if (Test-Path -LiteralPath (Join-Path $portable 'THIRD-PARTY-LICENSES\THIRD-PARTY-LICENSES')) {
        throw 'Portable package contains a duplicate nested license directory.'
    }
    if (-not (Test-Path -LiteralPath (Join-Path $portable $license) -PathType Leaf)) { throw 'Portable package omitted the interface palette license.' }
    if ((Get-FileHash -LiteralPath (Join-Path $portable $license)).Hash -ne (Get-FileHash -LiteralPath (Join-Path $repoRoot $license)).Hash) { throw 'Portable palette license differs from its source.' }
    $archiveLicense = 'THIRD-PARTY-LICENSES\libarchive.txt'
    $archiveLicenseHash = (Get-FileHash -LiteralPath (Join-Path $repoRoot 'third_party/libarchive/COPYING')).Hash
    foreach ($directory in @($stage, $portable)) {
        $stagedLicense = Join-Path $directory $archiveLicense
        if (-not (Test-Path -LiteralPath $stagedLicense -PathType Leaf) -or
            (Get-FileHash -LiteralPath $stagedLicense).Hash -ne $archiveLicenseHash) {
            throw "Staged libarchive license differs from its pinned source: $directory"
        }
    }
    if (Test-Path -LiteralPath (Join-Path $portable $retiredUtility)) { throw 'Portable stage contains the retired Save Sections utility.' }
    if (Test-Path -LiteralPath (Join-Path $portable 'Utilities\fb2recode')) { throw 'Portable stage must not contain retired Utilities\fb2recode.' }
    if (Test-Path -LiteralPath (Join-Path $portable 'Utilities\FB2CheckContentTypes')) { throw 'Portable stage must not contain retired Utilities\FB2CheckContentTypes.' }
    foreach ($legacyUserFile in @('Settings.xml', 'Hotkeys.xml', 'Words.xml')) {
        if (Test-Path -LiteralPath (Join-Path $stage $legacyUserFile) -PathType Leaf) {
            throw "Core stage must not contain mutable root user state: $legacyUserFile"
        }
    }
    # Verify both stage gates reject the actual retired directory if it is
    # reintroduced into these disposable packaging fixtures.
    foreach ($case in @(@('Core', $stage), @('Portable', $portable))) {
        $contamination = Join-Path $case[1] $retiredUtility
        New-Item -ItemType Directory -Force -Path $contamination | Out-Null
        $rejected = $false
        try {
            & (Join-Path $repoRoot 'tools\build\verify-package-stage.ps1') -Kind $case[0] -StageDirectory $case[1]
        } catch {
            if ($_.Exception.Message -notlike "*$retiredUtility*") { throw }
            $rejected = $true
        }
        if (!$rejected) { throw "$($case[0]) verifier accepted the retired utility directory." }
    }
    Write-Host 'Package layout Core staging passed.'
}
finally {
    foreach ($path in @($fixtureRoot, $common)) {
        if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path -Recurse -Force }
    }
}
