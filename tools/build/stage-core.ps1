[CmdletBinding()]
param(
    [string]$Configuration = 'Release',
    [Parameter(Mandatory)][string]$OutputDirectory,
    [string]$EditorRuntimeDirectory = '',
    [string]$BatchOutputDirectory = '',
    [string]$ProvenanceDirectory = '',
    [string]$BuildOutputDirectory = '',
    [ValidateSet('Win32','x64')][string]$Platform = 'Win32'
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ArtifactTasks.ps1')
if (!(Test-FbeArtifactEntryActive -ExclusiveBuild -Kind Package -Arguments $PSBoundParameters)) {
    Invoke-FbeArtifactEntry -Path $PSCommandPath -Arguments $PSBoundParameters -Kind Package -ExclusiveBuild
    exit $LASTEXITCODE
}
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
. (Join-Path $PSScriptRoot 'PackageLayout.ps1')
$layout = Get-FbePackageLayout -RepositoryRoot $repoRoot
$outputPrefix = if ($Platform -eq 'x64') { 'out\x64' } else { 'out' }
$buildOutput = if ($BuildOutputDirectory) { $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($BuildOutputDirectory) } else { Join-Path $repoRoot "$outputPrefix\$Configuration" }
$editorRuntime = if ($EditorRuntimeDirectory) { $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($EditorRuntimeDirectory) } elseif ($Platform -eq 'x64') { Join-Path $repoRoot 'out\x64\editor-runtime' } else { Join-Path $repoRoot 'runtime' }
$batchOutput = if ($BatchOutputDirectory) { $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($BatchOutputDirectory) } else { $buildOutput }
$stage = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)

foreach ($path in @($buildOutput, $editorRuntime, $batchOutput)) {
    if (-not (Test-Path -LiteralPath $path -PathType Container)) { throw "Не найден подготовленный input Core: $path" }
}
$commonSource = $buildOutput
$commonPlugins = Join-Path $commonSource 'Plugins'
$commonProvenanceArguments = @{ Action = 'Validate'; Kind = 'CommonCore'; Configuration = $Configuration; Platform = $Platform; CommonDirectory = $commonSource }
$runtimeProvenanceArguments = @{ Action = 'Validate'; Kind = 'Runtime'; Configuration = $Configuration; Platform = $Platform; ProfileDirectory = $editorRuntime; BatchDirectory = $batchOutput }
if ($ProvenanceDirectory) {
    $commonProvenanceArguments.ProvenanceDirectory = $ProvenanceDirectory
    $runtimeProvenanceArguments.ProvenanceDirectory = $ProvenanceDirectory
}
& (Join-Path $PSScriptRoot 'build-provenance.ps1') @commonProvenanceArguments
& (Join-Path $PSScriptRoot 'build-provenance.ps1') @runtimeProvenanceArguments

if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
New-Item -ItemType Directory -Path $stage | Out-Null
$sourceRoots = @{
    runtime = Join-Path $repoRoot 'runtime'
    editorRuntime = $editorRuntime
    common = $commonSource
    commonPlugins = $commonPlugins
    batch = $batchOutput
    repository = $repoRoot
    thirdParty = Join-Path $repoRoot 'third_party'
    lunaSvg = Join-Path $repoRoot 'third_party\lunasvg'
    plutoVg = Join-Path $repoRoot 'third_party\lunasvg\plutovg'
}
Copy-FbePackageLayoutEntries -Entries $layout.core.copy -SourceRoots $sourceRoots -StageDirectory $stage
Copy-FbePackageLayoutAliases -Aliases $layout.core.aliases -StageDirectory $stage
foreach ($relativePath in @($layout.core.remove)) {
    $target = Join-Path $stage $relativePath
    if ($relativePath -like '*/*') { Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction SilentlyContinue }
    else { Remove-Item -LiteralPath $target -Force -ErrorAction SilentlyContinue }
}
& python (Join-Path $repoRoot 'tools\docs\generate_scripting_api.py') --output-dir (Join-Path $stage 'Help')
if ($LASTEXITCODE -ne 0) { throw 'Не удалось сформировать справочник API скриптов для пакета.' }
& (Join-Path $repoRoot 'tools\localization\export-runtime-lang.ps1') -RepositoryRoot $repoRoot -OutputDirectory (Join-Path $stage 'Lang') -Clean
& (Join-Path $PSScriptRoot 'verify-package-stage.ps1') -Kind Core -StageDirectory $stage
Write-Host "Core stage prepared: $stage"
