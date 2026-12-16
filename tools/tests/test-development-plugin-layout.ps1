<# Verifies that the authoritative development output mirrors the packaged plugin layout. #>
[CmdletBinding()]
param(
    [ValidateSet('Win32','x64')][string]$Platform = 'Win32',
    [string]$Configuration = 'Release',
    [string]$OutputDirectory,
    [string]$BatchOutputDirectory
)

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
if (-not $OutputDirectory) { $OutputDirectory = Join-Path $repoRoot $(if ($Platform -eq "x64") { "out\x64\$Configuration" } else { "out\$Configuration" }) }
$OutputDirectory = (Resolve-Path -LiteralPath $OutputDirectory).Path
$BatchOutputDirectory = if ($BatchOutputDirectory) {
    $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($BatchOutputDirectory)
} else { $OutputDirectory }
$pluginsDirectory = Join-Path $OutputDirectory 'Plugins'
$pluginDllNames = @('ExportHTML.dll','ExportDOCX.dll','ExportEPUB.dll','ImportEPUB.dll','ImportEPUBLunaSVG.dll','ImportFB3.dll','ExportFB3.dll')
$pluginSymbolNames = @('ExportHTML.pdb','ExportDOCX.pdb','ExportEPUB.pdb','ImportEPUB.pdb','ImportEPUBLunaSVG.pdb','ImportFB3.pdb','ExportFB3.pdb')

foreach ($name in $pluginDllNames + $pluginSymbolNames) {
    $packagedPath = Join-Path $pluginsDirectory $name
    if (-not (Test-Path -LiteralPath $packagedPath -PathType Leaf)) {
        throw "Bundled plugin is missing from development Plugins directory: $packagedPath"
    }
    $legacyPath = Join-Path $OutputDirectory $name
    if (Test-Path -LiteralPath $legacyPath -PathType Leaf) {
        throw "Bundled plugin must not remain in development output root: $legacyPath"
    }
}

# Plugin projects themselves write Release|Win32 artifacts into Plugins.  The
# final build-script normalization remains a compatibility guard, but must not
# be the only thing preventing an interrupted build from leaving a flat tree.
$pluginProjects = @(
    'src\export-html\ExportHTML.vcxproj',
    'src\export-docx\ExportDOCX.vcxproj',
    'src\export-epub\ExportEPUB.vcxproj',
    'src\import-epub\ImportEPUB.vcxproj',
    'src\import-epub\ImportEPUBLunaSVG.vcxproj',
    'src\import-fb3\ImportFB3.vcxproj',
    'src\export-fb3\ExportFB3.vcxproj'
)
foreach ($project in $pluginProjects) {
    [xml]$content = Get-Content -LiteralPath (Join-Path $repoRoot $project) -Raw
    $namespace = [Xml.XmlNamespaceManager]::new($content.NameTable)
    $namespace.AddNamespace('msb', $content.DocumentElement.NamespaceURI)
    $releaseCondition = '''$(Configuration)|$(Platform)''==''Release|Win32'''
    $ordinaryCondition = '''$(FbeSanitizer)''==''None'''
    $outputs = @($content.SelectNodes('/msb:Project/msb:PropertyGroup/msb:OutDir', $namespace) | Where-Object {
        $groupCondition = $_.ParentNode.GetAttribute('Condition') -replace '\s+', ''
        $condition = $_.GetAttribute('Condition') -replace '\s+', ''
        ($groupCondition -eq '' -or $groupCondition -eq $releaseCondition) -and ($condition -eq '' -or $condition -eq $ordinaryCondition) -and
            $_.InnerText -match 'out\\\$\(Configuration\)\\Plugins\\$'
    })
    if ($outputs.Count -ne 1) {
        throw "Release plugin project does not output directly to Plugins: $project"
    }
}

# FBEConvert runs from the development payload with its sibling Plugins directory.
foreach ($name in 'FBEConvertCLI.exe', 'FBEConvertCLI.pdb') {
    foreach ($directory in @($OutputDirectory, $BatchOutputDirectory) | Select-Object -Unique) {
        if (!(Test-Path -LiteralPath (Join-Path $directory $name) -PathType Leaf)) {
            throw "Conversion artifact is missing: $directory\$name"
        }
    }
}
foreach ($name in 'ExportDOCXBatch.exe','ExportEPUBBatch.exe','ImportEPUBBatch.exe','ImportFB3Batch.exe','ExportFB3Batch.exe', 'FBEConvert.exe') {
    foreach ($directory in @($OutputDirectory, $BatchOutputDirectory) | Select-Object -Unique) {
        if (Test-Path -LiteralPath (Join-Path $directory $name) -PathType Leaf) {
            throw "Obsolete converter remains in the development payload: $name"
        }
    }
}

Write-Host "Development bundled plugin layout passed: $pluginsDirectory"
