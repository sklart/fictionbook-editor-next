[CmdletBinding()]
param(
    [ValidateSet('Win32','x64')][string]$Platform = 'Win32',
    [string]$ArtifactsDirectory,
    [string]$ReleaseTag,
    [switch]$AllowLegacyWin7Aliases
)

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
. (Join-Path $PSScriptRoot 'ReleaseArtifactSet.ps1')
. (Join-Path $PSScriptRoot 'PeBinaryMetrics.ps1')
if (-not $ArtifactsDirectory) { $ArtifactsDirectory = Join-Path $repoRoot $(if ($Platform -eq 'x64') { 'out\x64\artifacts' } else { 'out\artifacts' }) }
$ArtifactsDirectory = (Resolve-Path -LiteralPath $ArtifactsDirectory).Path
$versionText = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\version.h')
$match = [regex]::Match($versionText, 'FBE_VERSION_STRING\s+"(?<version>\d+\.\d+\.\d+)"')
if (-not $match.Success) { throw 'Не найден FBE_VERSION_STRING.' }
$version = $match.Groups['version'].Value
$releaseVersion = if ($ReleaseTag) {
    if (-not (Test-FbeReleaseTag $ReleaseTag)) { throw "Недопустимый release tag: $ReleaseTag" }
    $ReleaseTag.Substring(1)
} else { $version }
if ((Get-FbeBaseVersion $releaseVersion) -ne $version) { throw "ReleaseTag $ReleaseTag не соответствует базовой версии $version." }
$legacy308MigrationRequired = $Platform -eq "Win32" -and -not [string]::IsNullOrWhiteSpace($ReleaseTag) -and (Test-FbeLegacy308MigrationRequired $releaseVersion)
if ($AllowLegacyWin7Aliases -and -not $legacy308MigrationRequired) {
    throw 'Legacy Win7 aliases допустимы только для migration series 3.0.8.'
}
if ($legacy308MigrationRequired -and -not $AllowLegacyWin7Aliases) {
    throw 'Для migration series 3.0.8 необходимо явно разрешить legacy Win7 aliases.'
}
$architecture = $Platform.ToLowerInvariant()
$assetVersion = Get-FbeAssetVersion $releaseVersion
$legacyAssetVersion = Get-FbeBaseVersion $releaseVersion
$expected = @(
    "FictionBookEditorNext-$assetVersion-$architecture-setup.exe",
    "FictionBookEditorNext-$assetVersion-$architecture-portable.zip",
    "FictionBookEditorNext-$assetVersion-$architecture-symbols.zip",
    'SHA256SUMS.txt'
)
if ($AllowLegacyWin7Aliases) {
    $expected += @(
        "FictionBookEditorNext-$legacyAssetVersion-$architecture-setup.exe",
        "FictionBookEditorNext-$legacyAssetVersion-$architecture-portable.zip",
        "FictionBookEditorNext-$legacyAssetVersion-win7-$architecture-setup.exe",
        "FictionBookEditorNext-$legacyAssetVersion-win7-$architecture-portable.zip"
    )
}
$expected = @($expected | Select-Object -Unique)
Assert-FbeClosedReleaseArtifacts -ArtifactsDirectory $ArtifactsDirectory -AssetNames @($expected | Where-Object { $_ -ne 'SHA256SUMS.txt' })
if ($AllowLegacyWin7Aliases) {
    foreach ($pair in @(
        @("FictionBookEditorNext-$assetVersion-$architecture-setup.exe", "FictionBookEditorNext-$legacyAssetVersion-$architecture-setup.exe"),
        @("FictionBookEditorNext-$assetVersion-$architecture-portable.zip", "FictionBookEditorNext-$legacyAssetVersion-$architecture-portable.zip"),
        @("FictionBookEditorNext-$assetVersion-$architecture-setup.exe", "FictionBookEditorNext-$legacyAssetVersion-win7-$architecture-setup.exe"),
        @("FictionBookEditorNext-$assetVersion-$architecture-portable.zip", "FictionBookEditorNext-$legacyAssetVersion-win7-$architecture-portable.zip")
    )) {
        if ((Get-FileHash -LiteralPath (Join-Path $ArtifactsDirectory $pair[0]) -Algorithm SHA256).Hash -ne (Get-FileHash -LiteralPath (Join-Path $ArtifactsDirectory $pair[1]) -Algorithm SHA256).Hash) {
            throw "Legacy migration alias is not byte-identical: $($pair[1])"
        }
    }
}
if ((Get-Item -LiteralPath (Join-Path $ArtifactsDirectory $expected[0])).Length -eq 0) {
    throw 'Setup artifact is empty.'
}
Add-Type -AssemblyName System.IO.Compression
$portableZip = Join-Path $ArtifactsDirectory "FictionBookEditorNext-$assetVersion-$architecture-portable.zip"
$symbolsZip = Join-Path $ArtifactsDirectory "FictionBookEditorNext-$assetVersion-$architecture-symbols.zip"
$setupExe = Join-Path $ArtifactsDirectory $expected[0]
$archive = [IO.Compression.ZipFile]::OpenRead($portableZip)
try {
    $entries = @($archive.Entries | ForEach-Object { $_.FullName.Replace('/', '\').TrimEnd('\') })
    $retiredUtility = 'Utilities\Save Sections As Separate Documents'
    if ($entries | Where-Object { $_ -ieq $retiredUtility -or $_.StartsWith($retiredUtility + '\', [StringComparison]::OrdinalIgnoreCase) }) {
        throw 'Portable archive contains the retired Save Sections utility.'
    }
    $manifest = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'packaging\package-manifest.json') | ConvertFrom-Json
    foreach ($required in @($manifest.core.required) + @($manifest.portable.required)) {
        if ($entries -notcontains $required -and -not ($entries | Where-Object { $_ -like "$required\*" })) {
            throw "Portable archive is missing required file or directory: $required"
        }
    }
    foreach ($directory in @($manifest.core.runtimeDirectories)) {
        if (-not ($entries | Where-Object { $_ -clike "$directory\*" })) { throw "Portable archive is missing runtime directory: $directory" }
    }
    foreach ($forbidden in @($manifest.core.forbidden) + @($manifest.portable.forbidden)) {
        if ($entries -ccontains $forbidden -or ($entries | Where-Object { $_ -clike "$forbidden\*" })) { throw "Portable archive contains forbidden payload: $forbidden" }
    }
    if ($entries | Where-Object { $_ -match '\.(pdb|lib|exp|obj)$' }) { throw 'Portable archive contains build artifacts.' }
    foreach ($name in @('Scintilla.dll', 'Lexilla.dll', 'FBEConvertCLI.exe', 'portable.ini')) {
        if ($entries -notcontains $name) { throw "Portable archive is missing release component: $name" }
    }

    $libarchiveLicense = 'THIRD-PARTY-LICENSES\libarchive.txt'
    $sharedPayload = @($manifest.core.required | Where-Object { $_ -like 'Help\*' -or $_ -match '\.(exe|dll)$' })
    $sharedPayload += $libarchiveLicense
    $sevenZip = Get-Command 7z.exe -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty Source
    if (-not $sevenZip) { $sevenZip = Join-Path $env:ProgramFiles '7-Zip\7z.exe' }
    if (-not (Test-Path -LiteralPath $sevenZip -PathType Leaf)) { throw '7-Zip is required to verify shared installer resources.' }
    # Inspect the complete NSIS archive listing, independently of the files
    # selectively extracted below for resource and PE identity verification.
    $setupListing = & $sevenZip l -slt $setupExe
    if ($LASTEXITCODE -ne 0) { throw "Could not list installer resources: $setupExe" }
    $setupPaths = @($setupListing | ForEach-Object {
        if ($_ -match '^Path = (.+)$') { $Matches[1].Replace('/', '\').TrimEnd('\') }
    })
    if (-not ($setupPaths | Where-Object { $_ -match '(?:^|\\)FBE\.exe$' })) {
        throw "Installer archive listing contains no editor payload: $setupExe"
    }
    $retiredPattern = '(?:^|\\)' + [regex]::Escape($retiredUtility) + '(?:\\|$)'
    if ($setupPaths | Where-Object { $_ -match $retiredPattern }) {
        throw 'Installer archive contains the retired Save Sections utility.'
    }
    $extractPath = Join-Path ([IO.Path]::GetTempPath()) ('fbe-setup-help-' + [guid]::NewGuid().ToString('N'))
    $extracted = New-Item -ItemType Directory -Path $extractPath
    try {
        & $sevenZip x $setupExe "-o$($extracted.FullName)" @sharedPayload -y | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "Could not extract shared installer resources: $setupExe" }
        $expectedMachine = if ($Platform -eq 'x64') { '0x8664' } else { '0x014c' }
        foreach ($name in $sharedPayload) {
            $installedFile = Join-Path $extracted.FullName $name
            if (-not (Test-Path -LiteralPath $installedFile -PathType Leaf)) { throw "Installer is missing shared resource: $name" }
            if ($name -match '\.(exe|dll)$' -and (Get-FbePeMetrics -Path $installedFile).machine -ne $expectedMachine) {
                throw "Installer has a mismatched native module: $name"
            }
            $entry = $archive.GetEntry($name.Replace('\', '/'))
            if (-not $entry) { throw "Portable archive is missing shared resource: $name" }
            $stream = $entry.Open()
            try { $zipHash = (Get-FileHash -InputStream $stream).Hash }
            finally { $stream.Dispose() }
            if ($zipHash -ne (Get-FileHash -LiteralPath $installedFile).Hash) { throw "Resource differs between the installer and portable archive: $name" }
            if ($name -eq $libarchiveLicense -and
                $zipHash -ne (Get-FileHash -LiteralPath (Join-Path $repoRoot 'third_party/libarchive/COPYING')).Hash) {
                throw 'Packaged libarchive license differs from the pinned source.'
            }
        }
        & (Join-Path $repoRoot 'tools/tests/test-windows-icon-resources.ps1') -Platform $Platform -BinaryDirectory $extractPath -Installer $setupExe
    }
    finally { $extracted.Delete($true) }
}
finally { $archive.Dispose() }
$symbolArchive = [IO.Compression.ZipFile]::OpenRead($symbolsZip)
try {
    $symbolEntries = @($symbolArchive.Entries | ForEach-Object { $_.FullName.Replace('/', '\').TrimStart('\') })
    $requiredSymbols = @(
        'FBE.pdb', 'FBV.pdb', 'ExportHTML.pdb', 'ExportDOCX.pdb', 'ExportEPUB.pdb', 'ExportPDF.pdb',
        'ImportEPUB.pdb', 'ImportEPUBLunaSVG.pdb', 'ImportMOBI.pdb', 'FBEConvertCLI.pdb',
        'ImportFB3.pdb', 'ExportFB3.pdb',
        'FBShell.propertyhandler.win32.pdb', 'FBShell.propertyhandler.x64.pdb'
    )
    foreach ($symbol in $requiredSymbols) {
        if ($symbolEntries -notcontains $symbol) { throw "Symbols archive is missing required PDB: $symbol" }
    }
    if ($symbolEntries | Where-Object { $_ -match '\.(obj|lib|exp)$' }) { throw 'Symbols archive contains build artifacts.' }
}
finally { $symbolArchive.Dispose() }
if (-not ('FbeReleaseSymbolIndex' -as [type])) {
    Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public static class FbeReleaseSymbolIndex {
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    public struct Index {
        public uint SizeOfStruct;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 261)] public string File;
        public int Stripped;
        public uint Timestamp, Size;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 261)] public string DebugFile;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 261)] public string PdbFile;
        public Guid Guid;
        public uint Signature, Age;
    }
    [DllImport("dbghelp.dll", EntryPoint = "SymSrvGetFileIndexInfoW", CharSet = CharSet.Unicode, ExactSpelling = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    public static extern bool Read(string path, ref Index info, uint flags);
}
"@
}
function Get-SymbolIndex([string]$Path) {
    $record = [FbeReleaseSymbolIndex+Index]::new()
    $record.SizeOfStruct = [Runtime.InteropServices.Marshal]::SizeOf($record)
    if (![FbeReleaseSymbolIndex]::Read($Path, [ref]$record, 0) -or $record.Guid -eq [guid]::Empty -or $record.Age -eq 0) {
        throw "Missing debug identity: $Path"
    }
    return "$($record.Guid)/$($record.Age)"
}
$symbolsToBinaries = [ordered]@{
    'FBE.pdb' = 'FBE.exe'
    'FBV.pdb' = 'FBV.exe'
    'FBEConvertCLI.pdb' = 'FBEConvertCLI.exe'
    'ExportHTML.pdb' = 'Plugins\ExportHTML.dll'
    'ExportDOCX.pdb' = 'Plugins\ExportDOCX.dll'
    'ExportEPUB.pdb' = 'Plugins\ExportEPUB.dll'
    'ExportPDF.pdb' = 'Plugins\ExportPDF.dll'
    'ImportEPUB.pdb' = 'Plugins\ImportEPUB.dll'
    'ImportMOBI.pdb' = 'Plugins\ImportMOBI.dll'
    'ImportEPUBLunaSVG.pdb' = 'Plugins\ImportEPUBLunaSVG.dll'
    'ImportFB3.pdb' = 'Plugins\ImportFB3.dll'
    'ExportFB3.pdb' = 'Plugins\ExportFB3.dll'
    'FBShell.propertyhandler.win32.pdb' = 'FBShell.dll'
    'FBShell.propertyhandler.x64.pdb' = 'FBShell64.dll'
}
$scratch = New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) ('fbe-symbols-' + [guid]::NewGuid().ToString('N')))
try {
    $programEntries = @($symbolsToBinaries.Values | Where-Object { $_ -notlike 'FBShell*.dll' })
    & $sevenZip x $setupExe "-o$($scratch.FullName)" @programEntries '-ir!FBShell.dll' '-ir!FBShell64.dll' -y | Out-Null
    if ($LASTEXITCODE -ne 0) { throw 'Could not extract installer binaries for symbol verification.' }
    $shellFiles = @{}
    foreach ($pair in @(@('FBShell.dll','0x014c'), @('FBShell64.dll','0x8664'))) {
        $matches = @(Get-ChildItem -LiteralPath $scratch.FullName -Recurse -File -Filter $pair[0])
        if ($matches.Count -eq 0) { throw "Missing shell extension: $($pair[0])" }
        $hashes = @($matches | Get-FileHash | Select-Object -ExpandProperty Hash -Unique)
        if ($hashes.Count -ne 1 -or (Get-FbePeMetrics $matches[0].FullName).machine -ne $pair[1]) {
            throw "Unexpected shell extension payload: $($pair[0])"
        }
        $shellFiles[$pair[0]] = $matches[0].FullName
    }
    $symbols = [IO.Compression.ZipFile]::OpenRead($symbolsZip)
    try {
        foreach ($name in $symbolsToBinaries.Keys) {
            $entry = $symbols.GetEntry($name)
            if (!$entry) { throw "PDB entry is missing: $name" }
            $pdb = Join-Path $scratch.FullName $name
            [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $pdb)
            $relative = $symbolsToBinaries[$name]
            $binary = if ($shellFiles.ContainsKey($relative)) { $shellFiles[$relative] } else { Join-Path $scratch.FullName $relative }
            if ((Get-SymbolIndex $pdb) -ne (Get-SymbolIndex $binary)) {
                throw "PDB does not match the binary in the installer: $name"
            }
        }
    } finally { $symbols.Dispose() }
} finally { $scratch.Delete($true) }
Write-Host "Unified release artifacts verified: $ArtifactsDirectory"
