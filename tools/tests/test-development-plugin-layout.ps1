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
$pluginDllNames = @('ExportHTML.dll','ExportDOCX.dll','ExportEPUB.dll','ImportEPUB.dll','ImportEPUBLunaSVG.dll','ImportFB3.dll','ExportFB3.dll','ExportPDF.dll','cairo-2.dll')
$pluginSymbolNames = @('ExportHTML.pdb','ExportDOCX.pdb','ExportEPUB.pdb','ImportEPUB.pdb','ImportEPUBLunaSVG.pdb','ImportFB3.pdb','ExportFB3.pdb','ExportPDF.pdb')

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

# Evaluate the standalone projects before normalization so an interrupted
# release build also leaves its plug-ins under Plugins.
$pluginProjects = @(
    'src\export-html\ExportHTML.vcxproj',
    'src\export-docx\ExportDOCX.vcxproj',
    'src\export-epub\ExportEPUB.vcxproj',
    'src\export-pdf\ExportPDF.vcxproj',
    'src\import-epub\ImportEPUB.vcxproj',
    'src\import-epub\ImportEPUBLunaSVG.vcxproj',
    'src\import-fb3\ImportFB3.vcxproj',
    'src\export-fb3\ExportFB3.vcxproj'
)
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$msbuild = & $vswhere -latest -products '*' -requires Microsoft.Component.MSBuild -version '[17.0,18.0)' -find 'MSBuild\Current\Bin\MSBuild.exe' | Select-Object -First 1
if ([string]::IsNullOrWhiteSpace($msbuild)) {
    throw 'Visual Studio 2022 MSBuild was not found.'
}
$releasePrefix = if ($Platform -eq 'x64') { 'out\x64' } else { 'out' }
$expected = Join-Path $repoRoot "$releasePrefix\Release\Plugins"
foreach ($project in $pluginProjects) {
    $outDir = & $msbuild (Join-Path $repoRoot $project) /nologo /p:Configuration=Release "/p:Platform=$Platform" /p:FbeSanitizer=None /getProperty:OutDir
    if ($LASTEXITCODE -ne 0 -or [string]::IsNullOrWhiteSpace($outDir)) {
        throw "MSBuild could not evaluate the $Platform Release output directory: $project"
    }
    $effective = [IO.Path]::GetFullPath($outDir).TrimEnd('\')
    if ($effective -ne $expected) {
        throw "$Platform Release plug-in project outputs to '$effective', expected '$expected': $project"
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
