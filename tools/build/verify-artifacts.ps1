[CmdletBinding()]
param(
    [ValidateSet('Win32')][string]$Platform = 'Win32',
    [string]$ArtifactsDirectory,
    [string]$ReleaseTag,
    [switch]$AllowLegacyWin7Aliases
)

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
. (Join-Path $PSScriptRoot 'UpdateVersion.ps1')
if (-not $ArtifactsDirectory) { $ArtifactsDirectory = Join-Path $repoRoot 'out\artifacts' }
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
$legacy308MigrationRequired = -not [string]::IsNullOrWhiteSpace($ReleaseTag) -and (Test-FbeLegacy308MigrationRequired $releaseVersion)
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
$actual = @(Get-ChildItem -LiteralPath $ArtifactsDirectory -File | Select-Object -ExpandProperty Name | Sort-Object)
if (($actual -join '|') -ne (($expected | Sort-Object) -join '|')) {
    throw "Ожидается ровно один unified release: $($expected -join ', '). Получено: $($actual -join ', ')."
}
if (-not $AllowLegacyWin7Aliases -and ($actual | Where-Object { $_ -match '-win7-' })) { throw 'Unified release не должен содержать -win7- artifacts.' }
$checksums = @{}
foreach ($line in Get-Content -LiteralPath (Join-Path $ArtifactsDirectory 'SHA256SUMS.txt')) {
    if ($line -match '^(?<hash>[0-9A-Fa-f]{64})\s\s(?<name>.+)$') { $checksums[$Matches.name] = $Matches.hash }
}
foreach ($name in $expected | Where-Object { $_ -ne 'SHA256SUMS.txt' }) {
    if ($checksums[$name] -ne (Get-FileHash -LiteralPath (Join-Path $ArtifactsDirectory $name) -Algorithm SHA256).Hash) {
        throw "SHA256SUMS.txt не соответствует $name."
    }
}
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
    foreach ($name in @('Scintilla.dll', 'Lexilla.dll', 'ExportDOCXBatch.exe', 'ExportEPUBBatch.exe', 'ImportEPUBBatch.exe', 'ImportFB3Batch.exe', 'ExportFB3Batch.exe', 'portable.ini')) {
        if ($entries -notcontains $name) { throw "Portable archive is missing release component: $name" }
    }

    $sharedPayload = @($manifest.core.required | Where-Object { $_ -like 'Help\*' -or $_ -eq 'Resources\easter_egg.dll' })
    $sevenZip = Get-Command 7z.exe -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty Source
    if (-not $sevenZip) { $sevenZip = Join-Path $env:ProgramFiles '7-Zip\7z.exe' }
    if (-not (Test-Path -LiteralPath $sevenZip -PathType Leaf)) { throw '7-Zip is required to verify shared installer resources.' }
    $extractPath = Join-Path ([IO.Path]::GetTempPath()) ('fbe-setup-help-' + [guid]::NewGuid().ToString('N'))
    $extracted = New-Item -ItemType Directory -Path $extractPath
    try {
        & $sevenZip x $setupExe "-o$($extracted.FullName)" @sharedPayload -y | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "Could not extract shared installer resources: $setupExe" }
        foreach ($name in $sharedPayload) {
            $installedFile = Join-Path $extracted.FullName $name
            if (-not (Test-Path -LiteralPath $installedFile -PathType Leaf)) { throw "Installer is missing shared resource: $name" }
            $entry = $archive.GetEntry($name.Replace('\', '/'))
            if (-not $entry) { throw "Portable archive is missing shared resource: $name" }
            $stream = $entry.Open()
            try { $zipHash = (Get-FileHash -InputStream $stream).Hash }
            finally { $stream.Dispose() }
            if ($zipHash -ne (Get-FileHash -LiteralPath $installedFile).Hash) { throw "Resource differs between the installer and portable archive: $name" }
        }
    }
    finally { $extracted.Delete($true) }
}
finally { $archive.Dispose() }
$symbolArchive = [IO.Compression.ZipFile]::OpenRead($symbolsZip)
try {
    $symbolEntries = @($symbolArchive.Entries | ForEach-Object { $_.FullName.Replace('/', '\').TrimStart('\') })
    $requiredSymbols = @(
        'FBE.pdb', 'FBV.pdb', 'ExportHTML.pdb', 'ExportDOCX.pdb', 'ExportEPUB.pdb',
        'ImportEPUB.pdb', 'ImportEPUBLunaSVG.pdb', 'ExportDOCXBatch.pdb',
        'ExportEPUBBatch.pdb', 'ImportEPUBBatch.pdb',
        'ImportFB3.pdb', 'ExportFB3.pdb', 'ImportFB3Batch.pdb', 'ExportFB3Batch.pdb',
        'FBShell.propertyhandler.win32.pdb', 'FBShell.propertyhandler.x64.pdb'
    )
    foreach ($symbol in $requiredSymbols) {
        if ($symbolEntries -notcontains $symbol) { throw "Symbols archive is missing required PDB: $symbol" }
    }
    if ($symbolEntries | Where-Object { $_ -match '\.(obj|lib|exp)$' }) { throw 'Symbols archive contains build artifacts.' }
}
finally { $symbolArchive.Dispose() }
Write-Host "Unified release artifacts verified: $ArtifactsDirectory"
