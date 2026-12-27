# Exact release asset names and checksum validation shared by staging and publication.
. (Join-Path $PSScriptRoot 'UpdateVersion.ps1')

function Get-FbeReleaseAssetNames {
    param([Parameter(Mandatory)][string]$ReleaseVersion, [ValidateSet('Win32','x64')][string[]]$Platform)
    if (!(Test-FbeSemVer $ReleaseVersion)) { throw "Invalid release version: $ReleaseVersion" }
    $assetVersion = Get-FbeAssetVersion $ReleaseVersion
    foreach ($architecture in $Platform) {
        $arch = $architecture.ToLowerInvariant()
        "FictionBookEditorNext-$assetVersion-$arch-setup.exe"
        "FictionBookEditorNext-$assetVersion-$arch-portable.zip"
        "FictionBookEditorNext-$assetVersion-$arch-symbols.zip"
        if ($architecture -eq 'Win32' -and (Test-FbeLegacy308MigrationRequired $ReleaseVersion)) {
            $base = Get-FbeBaseVersion $ReleaseVersion
            "FictionBookEditorNext-$base-win32-setup.exe"
            "FictionBookEditorNext-$base-win32-portable.zip"
            "FictionBookEditorNext-$base-win7-win32-setup.exe"
            "FictionBookEditorNext-$base-win7-win32-portable.zip"
        }
    }
}

function Assert-FbeClosedReleaseArtifacts {
    param([Parameter(Mandatory)][string]$ArtifactsDirectory, [Parameter(Mandatory)][string[]]$AssetNames)
    $expected = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach ($name in $AssetNames) { $null = $expected.Add($name) }
    if (!$expected.Count -or !$expected.Add('SHA256SUMS.txt')) { throw 'Invalid release asset expectations.' }
    $entries = @(Get-ChildItem -LiteralPath $ArtifactsDirectory -Force)
    $actual = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach ($entry in $entries) {
        if ($entry.PSIsContainer -or ($entry.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
            !$expected.Contains($entry.Name) -or !$actual.Add($entry.Name) -or $entry.Length -le 0) {
            throw "Unexpected or invalid release artifact: $($entry.Name)"
        }
    }
    if (!$expected.SetEquals($actual)) { throw "Release artifact set is incomplete: $ArtifactsDirectory" }
    $null = $expected.Remove('SHA256SUMS.txt')
    $seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach ($line in Get-Content -LiteralPath (Join-Path $ArtifactsDirectory 'SHA256SUMS.txt')) {
        $match = [regex]::Match($line, '^(?<hash>[0-9A-Fa-f]{64})  (?<name>.+)$')
        $name = $match.Groups['name'].Value
        if (!$match.Success -or !$expected.Contains($name) -or !$seen.Add($name)) { throw "Invalid or duplicate release checksum record: $line" }
        if ((Get-FileHash -LiteralPath (Join-Path $ArtifactsDirectory $name) -Algorithm SHA256).Hash -ine $match.Groups['hash'].Value) {
            throw "Release artifact checksum mismatch: $name"
        }
    }
    if (!$expected.SetEquals($seen)) { throw 'Release checksum set is incomplete.' }
}
