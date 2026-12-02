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
    foreach ($name in @('Scintilla.dll', 'Lexilla.dll')) { Set-Content -LiteralPath (Join-Path $editorRuntime $name) -Value $name -Encoding ascii }
    foreach ($name in @('ExportDOCXBatch.exe', 'ExportEPUBBatch.exe', 'ImportEPUBBatch.exe', 'ImportFB3Batch.exe', 'ExportFB3Batch.exe')) { Set-Content -LiteralPath (Join-Path $batch $name) -Value $name -Encoding ascii }

    & (Join-Path $repoRoot 'tools\build\build-provenance.ps1') -Action Write -Kind CommonCore -Configuration $configuration -CommonDirectory $common -ProvenanceDirectory $provenance
    & (Join-Path $repoRoot 'tools\build\build-provenance.ps1') -Action Write -Kind Runtime -Configuration $configuration -ProfileDirectory $editorRuntime -BatchDirectory $batch -ProvenanceDirectory $provenance
    & (Join-Path $repoRoot 'tools\build\stage-core.ps1') -Configuration $configuration -OutputDirectory $stage -EditorRuntimeDirectory $editorRuntime -BatchOutputDirectory $batch -ProvenanceDirectory $provenance -BuildOutputDirectory $common

    foreach ($relativePath in @('FBE.exe', 'FBV.exe', 'Plugins\ImportEPUB.dll', 'Plugins\ImportFB3.dll', 'Plugins\ExportFB3.dll',
        'ImportFB3Batch.exe', 'ExportFB3Batch.exe', 'FB3Schemas\fb3_body.xsd', 'FB3Schemas\license.txt', 'LICENSE', 'genres.librusec.txt',
        'Resources\Words.xml', 'Resources\easter_egg.dll', 'THIRD-PARTY-LICENSES\PCRE2.txt', 'THIRD-PARTY-LICENSES\Theme-palettes-MIT.txt',
        'Utilities\Save Sections As Separate Documents\SaveSectionsAsSeparateDocuments.hta')) {
        if (-not (Test-Path -LiteralPath (Join-Path $stage $relativePath) -PathType Leaf)) {
            throw "Layout-driven Core stage omitted: $relativePath"
        }
    }
    if (Test-Path -LiteralPath (Join-Path $stage 'Utilities\fb2recode')) { throw 'Core stage must not contain retired Utilities\fb2recode.' }
    $portable = Join-Path $fixtureRoot 'portable'
    & (Join-Path $repoRoot 'tools\build\package-portable.ps1') -CoreDirectory $stage -OutputDirectory $portable
    foreach ($relativePath in @('Utilities\Save Sections As Separate Documents\SaveSectionsAsSeparateDocuments.hta', 'Resources\easter_egg.dll', 'portable.ini', 'Data\Settings\.keep')) {
        if (-not (Test-Path -LiteralPath (Join-Path $portable $relativePath))) { throw "Portable layout omitted: $relativePath" }
    }
    $license = 'THIRD-PARTY-LICENSES\Theme-palettes-MIT.txt'
    if (-not (Test-Path -LiteralPath (Join-Path $portable $license) -PathType Leaf)) { throw 'Portable package omitted the interface palette license.' }
    if ((Get-FileHash -LiteralPath (Join-Path $portable $license)).Hash -ne (Get-FileHash -LiteralPath (Join-Path $repoRoot $license)).Hash) { throw 'Portable palette license differs from its source.' }
    if (Test-Path -LiteralPath (Join-Path $portable 'Utilities\fb2recode')) { throw 'Portable stage must not contain retired Utilities\fb2recode.' }
    if (Test-Path -LiteralPath (Join-Path $portable 'Utilities\FB2CheckContentTypes')) { throw 'Portable stage must not contain retired Utilities\FB2CheckContentTypes.' }
    foreach ($legacyUserFile in @('Settings.xml', 'Hotkeys.xml', 'Words.xml')) {
        if (Test-Path -LiteralPath (Join-Path $stage $legacyUserFile) -PathType Leaf) {
            throw "Core stage must not contain mutable root user state: $legacyUserFile"
        }
    }
    Write-Host 'Package layout Core staging passed.'
}
finally {
    foreach ($path in @($fixtureRoot, $common)) {
        if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path -Recurse -Force }
    }
}
