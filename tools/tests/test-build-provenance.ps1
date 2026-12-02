<# Verifies that tampering a common payload is rejected before staging/tests. #>
[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$fixture = Join-Path ([IO.Path]::GetTempPath()) "fbe-provenance-$PID"
$common = Join-Path $fixture 'common'
$runtime = Join-Path $fixture 'runtime'
$batch = Join-Path $fixture 'batch'
$pluginNames = @('ExportHTML.dll','ExportDOCX.dll','ExportEPUB.dll','ImportEPUB.dll','ImportEPUBLunaSVG.dll','ImportFB3.dll','ExportFB3.dll')
try {
    New-Item -ItemType Directory -Force -Path $common | Out-Null
    $commonPlugins = Join-Path $common 'Plugins'
    New-Item -ItemType Directory -Force -Path $commonPlugins,(Join-Path $common 'Resources') | Out-Null
    foreach ($name in @('FBE.exe','FBV.exe','html.xsl','Resources\easter_egg.dll') + $pluginNames) {
        $path = if ($name -in $pluginNames) { Join-Path $commonPlugins $name } else { Join-Path $common $name }
        Set-Content -LiteralPath $path -Value "fixture:$name" -Encoding ASCII
    }
    $provenance = Join-Path $fixture 'provenance'
    & (Join-Path $root 'tools\build\build-provenance.ps1') -Action Write -Kind CommonCore -CommonDirectory $common -ProvenanceDirectory $provenance
    & (Join-Path $root 'tools\build\build-provenance.ps1') -Action Validate -Kind CommonCore -CommonDirectory $common -ProvenanceDirectory $provenance
    $manifestPath=Join-Path $provenance 'CommonCore-Release.json'
    $identity=Get-Content -Raw -LiteralPath $manifestPath | ConvertFrom-Json
    $modulePath = Join-Path $common 'Resources\easter_egg.dll'
    $moduleContents = [IO.File]::ReadAllBytes($modulePath)
    Add-Content -LiteralPath $modulePath -Value 'tampered' -Encoding ASCII
    try {
        & (Join-Path $root 'tools/build/build-provenance.ps1') -Action Validate -Kind CommonCore -CommonDirectory $common -ProvenanceDirectory $provenance
        throw 'Tampered easter egg resources were accepted.'
    } catch { if ($_.Exception.Message -notmatch 'Provenance mismatch: Resources\\easter_egg\.dll') { throw } }
    [IO.File]::WriteAllBytes($modulePath, $moduleContents)
    $identity.sanitizer='Address'
    $identity | ConvertTo-Json -Depth 5 | Set-Content $manifestPath -Encoding utf8
    try {
        & (Join-Path $root 'tools/build/build-provenance.ps1') -Action Validate -Kind CommonCore -CommonDirectory $common -ProvenanceDirectory $provenance
        throw 'Sanitizer provenance was accepted as ordinary Release.'
    } catch { if($_.Exception.Message -notmatch 'sanitizer mismatch') { throw } }
    $identity.PSObject.Properties.Remove('sanitizer')
    $identity | ConvertTo-Json -Depth 5 | Set-Content $manifestPath -Encoding utf8
    & { Set-StrictMode -Version Latest; & (Join-Path $root 'tools/build/build-provenance.ps1') -Action Validate -Kind CommonCore -CommonDirectory $common -ProvenanceDirectory $provenance }
    Write-Host 'Sanitizer provenance mismatch and legacy None identity checks passed.'
    Add-Content -LiteralPath (Join-Path $commonPlugins 'ImportEPUB.dll') -Value 'tampered' -Encoding ASCII
    try {
        & (Join-Path $root 'tools\build\build-provenance.ps1') -Action Validate -Kind CommonCore -CommonDirectory $common -ProvenanceDirectory $provenance
        throw 'Tampered ImportEPUB.dll was accepted.'
    }
    catch {
        if ($_.Exception.Message -notmatch 'ImportEPUB\.dll') { throw }
    }
    Write-Host 'Build provenance stale ImportEPUB regression passed.'
    New-Item -ItemType Directory -Force -Path $runtime,$batch | Out-Null
    foreach ($name in @('Scintilla.dll','Lexilla.dll')) { Set-Content -LiteralPath (Join-Path $runtime $name) -Value "fixture:$name" -Encoding ASCII }
    foreach ($name in @('ExportDOCXBatch.exe','ExportEPUBBatch.exe','ImportEPUBBatch.exe','ImportFB3Batch.exe','ExportFB3Batch.exe')) { Set-Content -LiteralPath (Join-Path $batch $name) -Value "fixture:$name" -Encoding ASCII }
    & (Join-Path $root 'tools\build\build-provenance.ps1') -Action Write -Kind Runtime -ProfileDirectory $runtime -BatchDirectory $batch -ProvenanceDirectory $provenance
    & (Join-Path $root 'tools\build\build-provenance.ps1') -Action Validate -Kind Runtime -ProfileDirectory $runtime -BatchDirectory $batch -ProvenanceDirectory $provenance
    Add-Content -LiteralPath (Join-Path $runtime 'Scintilla.dll') -Value 'tampered' -Encoding ASCII
    try {
        & (Join-Path $root 'tools\build\build-provenance.ps1') -Action Validate -Kind Runtime -ProfileDirectory $runtime -BatchDirectory $batch -ProvenanceDirectory $provenance
        throw 'Tampered Scintilla.dll was accepted.'
    }
    catch {
        if ($_.Exception.Message -notmatch 'Scintilla\.dll') { throw }
    }
    Write-Host 'Runtime provenance tamper regression passed.'
}
finally {
    Remove-Item -LiteralPath $fixture -Recurse -Force -ErrorAction SilentlyContinue
}
