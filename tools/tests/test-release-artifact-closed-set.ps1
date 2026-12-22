[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
. (Join-Path $root 'tools/build/ReleaseArtifactSet.ps1')
$version = [regex]::Match((Get-Content (Join-Path $root 'src/version.h') -Raw), 'FBE_VERSION_STRING\s+"(\d+\.\d+\.\d+)"').Groups[1].Value + '-rc'
$tag = "v$version"
$rehearsal = Join-Path $root 'tools/build/Assert-ReleaseRehearsal.ps1'
$validRequest = @{Version=$version; EventName='workflow_dispatch'; RefType='branch'; Contour='FULL'; DiagnosticMode='none'}
& $rehearsal @validRequest
foreach ($change in @(
    @{key='Version'; value=(Get-FbeBaseVersion $version)},
    @{key='Version'; value='0.0.0-rc'},
    @{key='EventName'; value='push'},
    @{key='RefType'; value='tag'},
    @{key='Contour'; value='STANDARD'},
    @{key='DiagnosticMode'; value='release-runtime'}
)) {
    $request = $validRequest.Clone()
    $request[$change.key] = $change.value
    $refused = $false
    try { & $rehearsal @request } catch { $refused = $true }
    if (!$refused) { throw "Accepted an invalid rehearsal request: $($change.key)" }
}
$directory = Join-Path $root ('out/tests/release-artifact-closed-set/' + [guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Force $directory
$assets = @(Get-FbeReleaseAssetNames -ReleaseVersion $version -Platform Win32,x64 | Select-Object -Unique)
foreach ($name in $assets) { [IO.File]::WriteAllText((Join-Path $directory $name), $name) }
& (Join-Path $root 'tools/build/write-artifact-checksums.ps1') -ArtifactsDirectory $directory
$checksum = Join-Path $directory 'SHA256SUMS.txt'
$valid = Get-Content -LiteralPath $checksum -Raw
Assert-FbeClosedReleaseArtifacts -ArtifactsDirectory $directory -AssetNames $assets
function Reject([string]$Label) {
    try { Assert-FbeClosedReleaseArtifacts -ArtifactsDirectory $directory -AssetNames $assets }
    catch { Write-Host "Rejected $Label"; return }
    throw "Accepted an invalid closed set: $Label"
}
Add-Content -LiteralPath $checksum -Value (Get-Content -LiteralPath $checksum | Select-Object -First 1)
Reject 'duplicate checksum'
Set-Content -LiteralPath $checksum -Value $valid -NoNewline
Add-Content -LiteralPath $checksum -Value (('a'*64) + '  unexpected.exe')
Reject 'unknown checksum'
Set-Content -LiteralPath $checksum -Value $valid -NoNewline
$extra = Join-Path $directory 'extra.txt'
[IO.File]::WriteAllText($extra, 'extra')
Reject 'extra file'
Remove-Item -LiteralPath $extra
$extraDirectory = Join-Path $directory 'unexpected-directory'
$null = New-Item -ItemType Directory $extraDirectory
Reject 'extra directory'
Remove-Item -LiteralPath $extraDirectory
$asset = Join-Path $directory $assets[0]
[IO.File]::WriteAllText($asset, 'tampered')
Reject 'tampered file'
[IO.File]::WriteAllText($asset, $assets[0])
Assert-FbeClosedReleaseArtifacts -ArtifactsDirectory $directory -AssetNames $assets
$manifest = Join-Path (Split-Path -Parent $directory) ((Split-Path -Leaf $directory) + '.xml')
& (Join-Path $root 'tools/build/new-update-manifest-candidate.ps1') -ArtifactsRoot $directory -OutputPath $manifest -ReleaseTag $tag -IncludeX64
& (Join-Path $root 'tools/build/validate-update-manifest.ps1') -ManifestPath $manifest -ExpectedReleaseTag $tag -RequireX64 -ArtifactsRoot $directory
[xml]$changed = Get-Content -LiteralPath $manifest -Raw
$changed.FBE.Artifacts.X64.SetupSHA256 = 'f' * 64
$changed.Save($manifest)
$rejected = $false
try { & (Join-Path $root 'tools/build/validate-update-manifest.ps1') -ManifestPath $manifest -ExpectedReleaseTag $tag -RequireX64 -ArtifactsRoot $directory }
catch { $rejected = $true }
if (!$rejected) { throw 'Manifest accepted a valid-looking but wrong x64 checksum.' }
Write-Host "Closed release artifact and manifest synthetic checks passed: $directory"
