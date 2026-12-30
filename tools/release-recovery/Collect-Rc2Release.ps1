[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$ReleaseRoot,
    [Parameter(Mandatory)][string]$Win32Package,
    [Parameter(Mandatory)][string]$X64Package,
    [Parameter(Mandatory)][string]$Destination
)

$ErrorActionPreference = 'Stop'
$campaign = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'rc2-campaign.json') -Raw | ConvertFrom-Json
$ReleaseRoot = (Resolve-Path -LiteralPath $ReleaseRoot).Path
$version = $campaign.tag.Substring(1)
. (Join-Path $ReleaseRoot 'tools/build/ReleaseArtifactSet.ps1')
$docxDirectory = Join-Path $ReleaseRoot 'out/tests/docx-architecture'
$matrixFiles = @(Get-ChildItem -LiteralPath $docxDirectory -Filter summary.json -Recurse -File)
if ($matrixFiles.Count -ne 1) { throw 'Expected one final DOCX matrix report.' }
$matrix = Get-Content -LiteralPath $matrixFiles[0].FullName -Raw | ConvertFrom-Json
if ($matrix.status -cne 'PASS' -or $matrix.sourceRevision -cne $campaign.sha -or
    $matrix.releaseVersion -cne $version -or $matrix.cases.Count -ne 8 -or
    @($matrix.cases | Where-Object status -cne 'PASS').Count) {
    throw 'The verified cross-architecture DOCX matrix is incomplete.'
}
$paths = @{Win32=$Win32Package; x64=$X64Package}
$assetDirectory = Join-Path $Destination 'artifacts'
if (Test-Path -LiteralPath $Destination) { throw 'Recovery collection already exists.' }
New-Item -ItemType Directory -Path $assetDirectory -Force | Out-Null
$bindings = [ordered]@{}
foreach ($platform in 'Win32','x64') {
    $package = $paths[$platform]
    $assets = Join-Path $package 'artifacts'
    $names = @(Get-FbeReleaseAssetNames -ReleaseVersion $version -Platform $platform)
    Assert-FbeClosedReleaseArtifacts -ArtifactsDirectory $assets -AssetNames $names
    & (Join-Path $ReleaseRoot 'tools/build/verify-artifacts.ps1') -Platform $platform -ArtifactsDirectory $assets -ReleaseTag $campaign.tag
    $prefix = if ($platform -eq 'Win32') { 'out' } else { 'out/x64' }
    $receiptPath = Join-Path $ReleaseRoot "$prefix/build-provenance/ReleaseVerification-Release.json"
    $receipt = Get-Content -LiteralPath $receiptPath -Raw | ConvertFrom-Json
    $guiReports = @(Get-ChildItem -LiteralPath (Join-Path $package 'gui') -Filter summary.json -File -Recurse |
        ForEach-Object { Get-Content -LiteralPath $_.FullName -Raw | ConvertFrom-Json })
    if ($guiReports.Count -ne 1 -or $guiReports[0].status -cne 'PASS' -or
        $guiReports[0].platform -cne $platform -or $guiReports[0].executableSha256 -ne $receipt.executableSha256) {
        throw "The final portable GUI state report does not match $platform."
    }
    $bindings[$platform] = @{verificationId=$receipt.verificationId; executableSha256=$receipt.executableSha256
        receiptSha256=(Get-FileHash -LiteralPath $receiptPath).Hash}
    foreach ($name in $names) { Copy-Item -LiteralPath (Join-Path $assets $name) -Destination $assetDirectory }
}
& (Join-Path $ReleaseRoot 'tools/build/write-artifact-checksums.ps1') -ArtifactsDirectory $assetDirectory
Assert-FbeClosedReleaseArtifacts -ArtifactsDirectory $assetDirectory -AssetNames @(Get-FbeReleaseAssetNames -ReleaseVersion $version -Platform Win32,x64)
$candidate = Join-Path $Destination 'update-prerelease.xml'
& (Join-Path $ReleaseRoot 'tools/build/new-update-manifest-candidate.ps1') `
    -ArtifactsRoot (Join-Path $Win32Package 'artifacts') -X64ArtifactsRoot (Join-Path $X64Package 'artifacts') `
    -OutputPath $candidate -ReleaseTag $campaign.tag -IncludeX64
& (Join-Path $ReleaseRoot 'tools/build/validate-update-manifest.ps1') `
    -ManifestPath $candidate -ExpectedReleaseTag $campaign.tag -RequireX64 -ArtifactsRoot $assetDirectory
$assets = @(Get-ChildItem -LiteralPath $assetDirectory -File | Sort-Object Name | ForEach-Object {
    @{name=$_.Name; size=$_.Length; sha256=(Get-FileHash -LiteralPath $_.FullName).Hash.ToLowerInvariant()}
})
$record = [ordered]@{
    tag=$campaign.tag; tagObject=$campaign.tagObject; sha=$campaign.sha; plan=$campaign.plan
    sourceRun=$campaign.sourceRun; sourceAttempt=$campaign.sourceAttempt
    recoveryRun=$env:GITHUB_RUN_ID; recoveryAttempt=$env:GITHUB_RUN_ATTEMPT; orchestrationSha=$env:GITHUB_SHA
    osvRun=$campaign.osv.run; osvReportSha256=$campaign.osv.reportSha256
    inputs=$bindings; assets=$assets; docxSha256=(Get-FileHash -LiteralPath $matrixFiles[0].FullName).Hash
    feedSha256=(Get-FileHash -LiteralPath $candidate).Hash
}
$record | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath (Join-Path $Destination 'RECOVERY-ASSET-MANIFEST.json') -Encoding utf8
Copy-Item -LiteralPath $matrixFiles[0].FullName -Destination (Join-Path $Destination 'docx-matrix.json')
