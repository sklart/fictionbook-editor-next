<# Validates or records authoritative release payload hashes. #>
[CmdletBinding()]
param(
    [ValidateSet('Write', 'Validate')][string]$Action,
    [ValidateSet('CommonCore', 'Runtime')][string]$Kind,
    [string]$Configuration = 'Release',
    [string]$CommonDirectory,
    [string]$ProfileDirectory,
    [string]$BatchDirectory,
    [string]$PlatformToolset,
    [string]$ReleaseVersion,
    [string]$ProvenanceDirectory,
    [ValidateSet('None','Address','Undefined')][string]$Sanitizer = 'None',
    [string]$Compiler='MSVC',
    [string]$CompilerVersion=$env:VCToolsVersion,
    [ValidateSet('Win32','x64')][string]$Platform='Win32'
)

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$provenanceRoot = if ($ProvenanceDirectory) { $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($ProvenanceDirectory) } elseif ($Platform -eq 'x64') { Join-Path $repoRoot 'out\x64\build-provenance' } else { Join-Path $repoRoot 'out\build-provenance' }
$manifestPath = Join-Path $provenanceRoot ("{0}-{1}.json" -f $Kind, $Configuration)

function Get-FileDigest([string]$Path, [string]$Name) {
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) { throw "Provenance artifact missing: $Name ($Path)" }
    return @{ sha256 = (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash }
}

function Get-SourcePath([string]$Directory, [string]$Name) {
    if (-not $Directory) { throw "Provenance source directory is not set for $Name." }
    return Join-Path $Directory $Name
}

function Get-CommonSourcePath([string]$Directory, [string]$Name) {
    if ($Name -in $pluginNames) { return Join-Path (Join-Path $Directory 'Plugins') $Name }
    return Get-SourcePath $Directory $Name
}

$pluginNames = @('ExportHTML.dll','ExportDOCX.dll','ExportEPUB.dll','ImportEPUB.dll','ImportEPUBLunaSVG.dll','ImportFB3.dll','ExportFB3.dll',
    'ImportMOBI.dll','mobi.dll','libmobi-COPYING.txt','ExportPDF.dll','cairo-2.dll','Cairo-COPYING.txt','Cairo-LGPL-2.1.txt','Cairo-MPL-1.1.txt','Pixman.txt','zlib.txt')
$commonNames = @('FBE.exe','FBV.exe','Resources\easter_egg.dll','html.xsl') + $pluginNames
$profileNames = @('Scintilla.dll','Lexilla.dll')
if ($Kind -ne 'CommonCore') { $profileNames += 'FBEConvertCLI.exe' }

if ($Action -eq 'Write') {
    $artifacts = [ordered]@{}
    if ($Kind -eq 'CommonCore') {
        foreach ($name in $commonNames) { $artifacts[$name] = Get-FileDigest (Get-CommonSourcePath $CommonDirectory $name) $name }
    }
    else {
        foreach ($name in $profileNames) {
            $source = if ($name -eq 'FBEConvertCLI.exe') { Get-SourcePath $BatchDirectory $name } else { Get-SourcePath $ProfileDirectory $name }
            $artifacts[$name] = Get-FileDigest $source $name
        }
    }
    New-Item -ItemType Directory -Force -Path $provenanceRoot | Out-Null
    $commit = (& git -C $repoRoot rev-parse HEAD).Trim()
    if ($LASTEXITCODE -ne 0 -or $commit -notmatch '^[a-f0-9]{40}$') { throw 'Cannot determine source revision.' }
    [ordered]@{ schemaVersion=1; kind=$Kind; configuration=$Configuration; platform=$Platform; platformToolset=$PlatformToolset; releaseVersion=$ReleaseVersion; sanitizer=$Sanitizer; compiler=$Compiler; compilerVersion=$CompilerVersion; gitCommit=$commit; artifacts=$artifacts } | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $manifestPath -Encoding UTF8
    Write-Host "Build provenance written: $manifestPath"
    # This script is invoked from the public verification gate.  Do not end
    # its caller's PowerShell host after writing provenance.
    return
}

if (-not (Test-Path -LiteralPath $manifestPath -PathType Leaf)) { throw "Build provenance is missing: $manifestPath. Run the authoritative full build pipeline." }
$manifest = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
if ($manifest.platform -ne $Platform) { throw "Provenance platform mismatch: expected $Platform, got $($manifest.platform)." }
$commit = (& git -C $repoRoot rev-parse HEAD)
if ($LASTEXITCODE -ne 0 -or $manifest.gitCommit -ne $commit) {
    throw "Provenance source mismatch: expected $commit, got $($manifest.gitCommit)."
}
if ($manifest.configuration -ne $Configuration -or $manifest.kind -ne $Kind) {
    throw "Provenance kind or configuration does not match $Kind / $Configuration."
}
$sanitizerProperty = $manifest.PSObject.Properties['sanitizer']
$actualSanitizer = if ($null -ne $sanitizerProperty) { [string]$sanitizerProperty.Value } else { 'None' }
if ($actualSanitizer -ne $Sanitizer) { throw "Provenance sanitizer mismatch: expected $Sanitizer, got $actualSanitizer." }
if ($ReleaseVersion) {
    $versionProperty = $manifest.PSObject.Properties['releaseVersion']
    if (!$versionProperty -or $versionProperty.Value -cne $ReleaseVersion) {
        throw "Provenance release version mismatch: expected $ReleaseVersion."
    }
}
# The writer defines the complete payload; a manifest cannot choose a smaller
# or additional set of paths for the verifier to hash.
$expectedNames = if ($Kind -eq 'CommonCore') { $commonNames } else { $profileNames }
$actualNames = @($manifest.artifacts.PSObject.Properties.Name)
if ($actualNames.Count -ne $expectedNames.Count -or @(Compare-Object $expectedNames $actualNames -CaseSensitive).Count) {
    throw 'Build provenance artifact set is incomplete or unexpected. Run the authoritative full build pipeline.'
}
foreach ($property in $manifest.artifacts.PSObject.Properties) {
    $name = $property.Name
    $source = if ($Kind -eq 'CommonCore') { Get-CommonSourcePath $CommonDirectory $name }
        elseif ($name -eq 'FBEConvertCLI.exe') { Get-SourcePath $BatchDirectory $name }
        else { Get-SourcePath $ProfileDirectory $name }
    $actual = (Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash
    if ($actual -ne $property.Value.sha256) {
        $hint = if ($name -eq 'ImportEPUB.dll') { ' ImportEPUB.dll is stale or was rebuilt outside the authoritative common build. Run the full common build pipeline.' } else { '' }
        throw "Build provenance mismatch: $name.$hint"
    }
}
Write-Host "Build provenance validated: $manifestPath"
