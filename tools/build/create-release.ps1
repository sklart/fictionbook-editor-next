[CmdletBinding()]
param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Release",

    [ValidateSet("Win32", "x64")]
    [string]$Platform = "Win32",

    [string]$PlatformToolset = 'v143',

    [switch]$SkipUpx,
    [switch]$WarningsAsErrors,
    [switch]$SkipBuild,
    [switch]$PreserveArtifacts,
    # Общие property handler и MUI уже подготовлены современным этапом.
    [switch]$SkipPropertyHandlerBuild,
    [switch]$SkipFbvVerbMuiBuild,
    [string]$BatchOutputDirectory,
    [switch]$SkipArtifactVerification,
    [switch]$SkipReleaseVerification,
    [switch]$SkipVersionSync,
    [switch]$FullValidation,
    [switch]$AllowUserComRegistration,
    [string]$VerificationReport,
    [string]$VerificationId,
    [switch]$ValidateUpdateManifest,
    [switch]$Prerelease,
    [string]$ReleaseTag,
    [switch]$PrintArtifactPlan
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot 'ArtifactTasks.ps1')
if (!(Test-FbeArtifactEntryActive -ExclusiveBuild -Kind Package -Arguments $PSBoundParameters)) {
    Invoke-FbeArtifactEntry -Path $PSCommandPath -Arguments $PSBoundParameters -Kind Package -ExclusiveBuild
    exit $LASTEXITCODE
}
. (Join-Path $PSScriptRoot 'UpdateVersion.ps1')

function Remove-PathWithRetry {
    param(
        [Parameter(Mandatory)]
        [string]$LiteralPath,
        [int]$Attempts = 10,
        [int]$DelayMilliseconds = 500
    )

    for ($attempt = 1; $attempt -le $Attempts; $attempt++) {
        try {
            Remove-Item -Recurse -Force -LiteralPath $LiteralPath -ErrorAction Stop
            return
        }
        catch {
            if ($attempt -eq $Attempts) {
                throw
            }
            Start-Sleep -Milliseconds $DelayMilliseconds
        }
    }
}

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$versionHeader = Join-Path $repoRoot "src\version.h"
$versionText = Get-Content -Raw -LiteralPath $versionHeader
$versionMatch = [regex]::Match(
    $versionText,
    '#define\s+FBE_VERSION_STRING\s+"(?<version>\d+\.\d+\.\d+)"'
)

if (-not $versionMatch.Success) {
    throw "В $versionHeader не найден FBE_VERSION_STRING."
}

$version = $versionMatch.Groups["version"].Value
$releaseVersion = $version
$legacy308MigrationRequired = $false

if ($ReleaseTag) {
    if (-not (Test-FbeReleaseTag $ReleaseTag)) {
        throw "Недопустимый тег релиза: $ReleaseTag"
    }
    $releaseVersion = $ReleaseTag.Substring(1)
    $releaseBaseVersion = Get-FbeBaseVersion $releaseVersion
    if ($releaseBaseVersion -ne $version) { throw "Тег релиза '$ReleaseTag' не совпадает с базовой версией '$version'." }
    $tagIsPrerelease = Test-FbePrereleaseVersion $releaseVersion
    if ($Prerelease -ne $tagIsPrerelease) { throw 'Параметр Prerelease должен соответствовать ReleaseTag.' }
    $legacy308MigrationRequired = $Platform -eq 'Win32' -and (Test-FbeLegacy308MigrationRequired $releaseVersion)
}
elseif ($Prerelease) { throw "Для предварительного выпуска требуется тег с суффиксом, например v$version-rc.1." }
$architecture = $Platform.ToLowerInvariant()
$assetVersion = Get-FbeAssetVersion $releaseVersion
$legacyAssetVersion = Get-FbeBaseVersion $releaseVersion
$releaseArtifactNames = [ordered]@{
    Setup = "FictionBookEditorNext-$assetVersion-$architecture-setup.exe"
    Portable = "FictionBookEditorNext-$assetVersion-$architecture-portable.zip"
    Symbols = "FictionBookEditorNext-$assetVersion-$architecture-symbols.zip"
}
if ($legacy308MigrationRequired) {
    # The published v3.0.8-rc.1 updater resolves profile artifacts by base
    # version.  New clients consume only the canonical names above.
    $releaseArtifactNames.LegacySetup = "FictionBookEditorNext-$legacyAssetVersion-$architecture-setup.exe"
    $releaseArtifactNames.LegacyPortable = "FictionBookEditorNext-$legacyAssetVersion-$architecture-portable.zip"
    $releaseArtifactNames.LegacyWin7Setup = "FictionBookEditorNext-$legacyAssetVersion-win7-$architecture-setup.exe"
    $releaseArtifactNames.LegacyWin7Portable = "FictionBookEditorNext-$legacyAssetVersion-win7-$architecture-portable.zip"
}
if ($PrintArtifactPlan) {
    $releaseArtifactNames.GetEnumerator() | ForEach-Object { "{0}={1}" -f $_.Key, $_.Value }
    return
}
$outputPrefix = if ($Platform -eq 'x64') { 'out\x64' } else { 'out' }
$buildOutputDirectory = Join-Path $repoRoot "$outputPrefix\$Configuration"
$artifactsDir = Join-Path $repoRoot "$outputPrefix\artifacts"
$portableDir = Join-Path $repoRoot "$outputPrefix\package\FictionBookEditor"
$coreDir = Join-Path $repoRoot "$outputPrefix\stage\Core"
$integrationDir = Join-Path $repoRoot "$outputPrefix\stage\Integration"
$installerInputDir = Join-Path $repoRoot "$outputPrefix\package\InstallerInput"
$symbolsDir = Join-Path $repoRoot "$outputPrefix\package\symbols"
$editorRuntimeDirectory = Join-Path $repoRoot "$outputPrefix\editor-runtime"
$batchOutputDirectory = if ($BatchOutputDirectory) {
    $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($BatchOutputDirectory)
} else {
    $buildOutputDirectory
}

# До упаковки синхронизируется только version.nsh. Проверка update.xml должна
# выполняться в конце: SHA-256 нового setup появляется лишь после его сборки.
if (-not $SkipVersionSync) {
    & (Join-Path $repoRoot "tools\version\sync-version.ps1")
}

if (-not $SkipBuild) {
    $buildArguments = @{
        Configuration = $Configuration
        Platform = $Platform
        BatchOutputDirectory = $batchOutputDirectory
    }
    if ($PlatformToolset) {
        $buildArguments.PlatformToolset = $PlatformToolset
    }
    if ($SkipUpx) {
        $buildArguments.SkipUpx = $true
    }
    if ($WarningsAsErrors) {
        $buildArguments.WarningsAsErrors = $true
    }
	if ($ReleaseTag) {
		$buildArguments.ReleaseVersion = $releaseVersion
	}
    & (Join-Path $PSScriptRoot "build.ps1") @buildArguments
    if ($LASTEXITCODE -ne 0) { throw "Build failed with exit code $LASTEXITCODE." }
}
if ($SkipBuild -and -not $SkipPropertyHandlerBuild) {
    throw "-SkipBuild запрещает native-компиляцию. Подготовьте property handler заранее и укажите -SkipPropertyHandlerBuild."
}
if ($SkipBuild -and -not $SkipFbvVerbMuiBuild) {
    throw "-SkipBuild запрещает native-компиляцию. Подготовьте FBV Verb MUI заранее и укажите -SkipFbvVerbMuiBuild."
}

if ($SkipPropertyHandlerBuild) {
    foreach ($propertyHandlerPlatform in @("Win32", "x64")) {
        $propertyHandlerOutput = Join-Path $repoRoot "out\package\shell-build\$propertyHandlerPlatform\$Configuration\FBShell.dll"
        if (-not (Test-Path -LiteralPath $propertyHandlerOutput -PathType Leaf)) {
            throw "Нельзя пропустить сборку property handler: отсутствует $propertyHandlerOutput"
        }
        $propertyHandlerSymbols = Join-Path $repoRoot "out\package\shell-build\$propertyHandlerPlatform\$Configuration\FBShell.pdb"
        if (-not (Test-Path -LiteralPath $propertyHandlerSymbols -PathType Leaf)) {
            throw "Нельзя пропустить сборку property handler: отсутствуют символы $propertyHandlerSymbols"
        }
    }
    Write-Host "Повторная сборка property handler пропущена: используются общие подготовленные DLL."
}
else {
    foreach ($propertyHandlerPlatform in @("Win32", "x64")) {
        $propertyHandlerBuildArguments = @{
            Configuration = $Configuration
            Platform = $propertyHandlerPlatform
            SkipUpx = $SkipUpx
        }
        if ($PlatformToolset) {
            $propertyHandlerBuildArguments.PlatformToolset = $PlatformToolset
        }

        & (Join-Path $PSScriptRoot "build-shell-integration.ps1") @propertyHandlerBuildArguments
        if ($LASTEXITCODE -ne 0) {
            exit $LASTEXITCODE
        }
    }
}

# Shell-команда FBV использует отдельный MUI-host. Он не входит в FBE.sln,
# поэтому обязан собираться здесь до verify-release и stage-integration.
if (-not $SkipFbvVerbMuiBuild) {
    $fbvVerbMuiBuildArguments = @{ Configuration = $Configuration }
    if ($PlatformToolset) {
        $fbvVerbMuiBuildArguments.PlatformToolset = $PlatformToolset
    }
    & (Join-Path $PSScriptRoot "build-fbv-verb-mui.ps1") @fbvVerbMuiBuildArguments
}
else {
    $fbvVerbMuiHost = Join-Path $repoRoot "out\$Configuration\Lang\Shell\FBVVerbResources.dll"
    if (-not (Test-Path -LiteralPath $fbvVerbMuiHost -PathType Leaf)) {
        throw "Нельзя пропустить сборку FBV Verb MUI: отсутствует $fbvVerbMuiHost"
    }
    Write-Host "Повторная сборка FBV Verb MUI пропущена: используется подготовленный ресурс."
}

# A checked receipt is necessary even when verification ran in a separate CI job.
. (Join-Path $PSScriptRoot 'ReleaseVerificationReceipt.ps1')
if (!$VerificationReport) { $VerificationReport = Join-Path $repoRoot "$outputPrefix/build-provenance/ReleaseVerification-$Configuration.json" }
if (!$VerificationId) {
    if ($SkipReleaseVerification -and $env:GITHUB_ACTIONS -ne 'true') { throw 'Specify the verification ID for an existing local receipt.' }
    $VerificationId = Get-FbeVerificationId -Platform $Platform
}
$receiptIdentity = Get-FbeReleaseVerificationIdentity -RepositoryRoot $repoRoot -Platform $Platform -Configuration $Configuration -ReleaseVersion $releaseVersion -BatchOutputDirectory $batchOutputDirectory
if (-not $SkipReleaseVerification) {
    if ($FullValidation -and -not $AllowUserComRegistration) { throw 'FULL requires explicit opt-in to user COM registration.' }
    $verifyReleaseArguments = @{
        Platform=$Platform; Configuration=$Configuration; PlatformToolset=$PlatformToolset
        SkipUpdateManifest=$true; BatchOutputDirectory=$batchOutputDirectory; ReleaseVersion=$releaseVersion
        FullValidation=[bool]$FullValidation; AllowUserComRegistration=[bool]$AllowUserComRegistration
    }
    Invoke-FbeVerifiedChild -Script (Join-Path $PSScriptRoot 'verify-release.ps1') -Arguments $verifyReleaseArguments -ReceiptPath $VerificationReport -Identity $receiptIdentity -VerificationId $VerificationId -FullValidation:$FullValidation
}
Assert-FbeVerificationReceipt -Path $VerificationReport -Identity $receiptIdentity -VerificationId $VerificationId -FullValidation:$FullValidation
$stageCoreArguments = @{
    Platform = $Platform
    BuildOutputDirectory = $buildOutputDirectory
    Configuration = $Configuration
    EditorRuntimeDirectory = $editorRuntimeDirectory
    BatchOutputDirectory = $batchOutputDirectory
    OutputDirectory = $coreDir
}
& (Join-Path $PSScriptRoot "stage-core.ps1") @stageCoreArguments
& (Join-Path $PSScriptRoot "stage-integration.ps1") `
    -Configuration $Configuration `
    -OutputDirectory $integrationDir
& (Join-Path $PSScriptRoot "package-portable.ps1") `
    -CoreDirectory $coreDir `
    -OutputDirectory $portableDir

if ((Test-Path -LiteralPath $artifactsDir) -and -not $PreserveArtifacts) {
    try {
        Remove-PathWithRetry -LiteralPath $artifactsDir
    }
    catch {
        $artifactsDir = "{0}-{1}" -f $artifactsDir, (Get-Date -Format "yyyyMMdd-HHmmss")
        Write-Warning "Предыдущие артефакты заблокированы; использую $artifactsDir"
    }
}
New-Item -ItemType Directory -Path $artifactsDir -Force | Out-Null

$portableZip = Join-Path $artifactsDir $releaseArtifactNames.Portable
$symbolsZip = Join-Path $artifactsDir $releaseArtifactNames.Symbols
$setupArtifact = Join-Path $artifactsDir $releaseArtifactNames.Setup
$checksumsPath = Join-Path $artifactsDir "SHA256SUMS.txt"
$legacyWin7Setup = if ($legacy308MigrationRequired) { Join-Path $artifactsDir $releaseArtifactNames.LegacyWin7Setup }
$legacyWin7Portable = if ($legacy308MigrationRequired) { Join-Path $artifactsDir $releaseArtifactNames.LegacyWin7Portable }
$legacySetup = if ($legacy308MigrationRequired) { Join-Path $artifactsDir $releaseArtifactNames.LegacySetup }
$legacyPortable = if ($legacy308MigrationRequired) { Join-Path $artifactsDir $releaseArtifactNames.LegacyPortable }

foreach ($artifactPath in @($portableZip, $symbolsZip)) {
    if (Test-Path -LiteralPath $artifactPath) {
        Remove-PathWithRetry -LiteralPath $artifactPath
    }
}

function Set-ManifestNodeValue {
    param(
        [Parameter(Mandatory)]
        [xml]$Document,

        [Parameter(Mandatory)]
        [string]$NodeName,

        [Parameter(Mandatory)]
        [string]$Value
    )

    $nodes = @($Document.FBE.SelectNodes($NodeName))
    if ($nodes.Count -ne 1) {
        throw "Файл update.xml должен содержать ровно один элемент <$NodeName>."
    }

    $nodes[0].InnerText = $Value
}

Compress-Archive -Path (Join-Path $portableDir "*") -DestinationPath $portableZip -CompressionLevel Optimal

# The portable acceptance scenario is exercised against the materialised
# payload and its freshly created ZIP.
& (Join-Path $repoRoot 'tools\tests\test-portable-package-smoke.ps1') `
    -PackageDirectory $portableDir `
    -PortableZip $portableZip
& (Join-Path $repoRoot 'tools\tests\test-bundled-plugin-local-activation.ps1') -Platform $Platform `
    -Configuration $Configuration `
    -RuntimeDirectory $portableDir
if ($FullValidation) {
    $portableRunId=[guid]::NewGuid().ToString('N')
    $portableReport=Join-Path $repoRoot "$outputPrefix/tests/portable-gui-state/$portableRunId/summary.json"
    & (Join-Path $repoRoot 'tools\tests\test-portable-gui-state.ps1') -PackageDirectory $portableDir -Platform $Platform -ReportPath $portableReport -RunId $portableRunId
    $portableResult=Get-Content -LiteralPath $portableReport -Raw | ConvertFrom-Json
    if ($portableResult.status -cne 'PASS' -or $portableResult.runId -ne $portableRunId -or $portableResult.platform -ne $Platform -or
        $portableResult.executableSha256 -ne (Get-FileHash -LiteralPath (Join-Path $portableDir 'FBE.exe')).Hash -or
        @($portableResult.scenarios | Where-Object { $_ -ceq 'portable-scripts-reload' }).Count -ne 1 -or
        $portableResult.scriptsReloadSha256 -notmatch '^[a-f0-9]{64}$') {
        throw 'Portable GUI package state verification is incomplete or stale.'
    }
}

if (Test-Path -LiteralPath $symbolsDir) {
    Remove-PathWithRetry -LiteralPath $symbolsDir
}
New-Item -ItemType Directory -Path $symbolsDir | Out-Null

$symbolNames = @(
    "FBE.pdb",
    "FBV.pdb",
    "ExportHTML.pdb",
    "ExportDOCX.pdb",
    "ExportEPUB.pdb",
    "ImportEPUB.pdb",
    "ImportEPUBLunaSVG.pdb",
    "ImportFB3.pdb",
    "ExportFB3.pdb",
    "FBEConvertCLI.pdb",
    "FBShell.pdb"
)

$pluginSymbolNames = @(
    "ExportHTML.pdb",
    "ExportDOCX.pdb",
    "ExportEPUB.pdb",
    "ImportEPUB.pdb",
    "ImportEPUBLunaSVG.pdb",
    "ImportFB3.pdb",
    "ExportFB3.pdb"
)

$batchSymbolNames = @(
    "FBEConvertCLI.pdb"
)

foreach ($name in $symbolNames) {
    $symbolSourceDirectory = if ($name -in $pluginSymbolNames) {
        Join-Path $buildOutputDirectory 'Plugins'
    }
    elseif ($name -in $batchSymbolNames) {
        $batchOutputDirectory
    }
    else {
        $buildOutputDirectory
    }

    $symbolSourcePath = Join-Path $symbolSourceDirectory $name
    Copy-Item -LiteralPath $symbolSourcePath `
        -Destination $symbolsDir -Force
}

Copy-Item -LiteralPath (Join-Path $repoRoot "out\package\shell-build\Win32\$Configuration\FBShell.pdb") `
    -Destination (Join-Path $symbolsDir "FBShell.propertyhandler.win32.pdb") -Force
Copy-Item -LiteralPath (Join-Path $repoRoot "out\package\shell-build\x64\$Configuration\FBShell.pdb") `
    -Destination (Join-Path $symbolsDir "FBShell.propertyhandler.x64.pdb") -Force
Copy-Item -LiteralPath (Join-Path $repoRoot "out\package\shell-build\x64\$Configuration\FBShell.pdb") `
    -Destination (Join-Path $symbolsDir "FBShell.x64.pdb") -Force

$symbolReadme = @"
Отладочные символы FictionBook Editor Next $releaseVersion

Эти PDB-файлы соответствуют бинарникам релиза $releaseVersion $architecture.
FBShell.propertyhandler.win32.pdb соответствует поставляемому modern property
handler для Win32 Explorer на x86.
FBShell.propertyhandler.x64.pdb соответствует поставляемому modern property
handler для 64-bit Explorer.
При разборе minidump-файлов из %LOCALAPPDATA%\FBE\Crashes храните этот пакет
рядом с подходящим установщиком или portable-архивом того же релиза.
"@
[IO.File]::WriteAllText(
    (Join-Path $symbolsDir "README.txt"),
    $symbolReadme,
    [Text.UTF8Encoding]::new($false)
)
Compress-Archive -Path (Join-Path $symbolsDir "*") -DestinationPath $symbolsZip -CompressionLevel Optimal

& (Join-Path $PSScriptRoot 'build-installer.ps1') `
    -CoreDirectory $coreDir `
    -Platform $Platform `
    -IntegrationDirectory $integrationDir `
    -OutputDirectory $installerInputDir `
    -OutputFile $setupArtifact

if (-not (Test-Path -LiteralPath $setupArtifact)) {
    throw "NSIS завершился без создания инсталлятора по пути $setupArtifact."
}

if ($legacy308MigrationRequired) {
    # Compatibility bridge for the published v3.0.8-rc.1 updater.  Its
    # profile-specific code expects base-version names; new clients use the
    # canonical prerelease names above.  All aliases are copies, never builds.
    foreach ($pair in @(@($setupArtifact, $legacySetup), @($portableZip, $legacyPortable), @($setupArtifact, $legacyWin7Setup), @($portableZip, $legacyWin7Portable))) {
        if ($pair[0] -ne $pair[1]) { Copy-Item -LiteralPath $pair[0] -Destination $pair[1] -Force }
    }
    foreach ($pair in @(@($setupArtifact, $legacySetup), @($portableZip, $legacyPortable), @($setupArtifact, $legacyWin7Setup), @($portableZip, $legacyWin7Portable))) {
        if ((Get-FileHash -LiteralPath $pair[0] -Algorithm SHA256).Hash -ne (Get-FileHash -LiteralPath $pair[1] -Algorithm SHA256).Hash) {
            throw 'Legacy migration alias does not match the canonical artifact.'
        }
    }
}

$artifactFiles = Get-ChildItem -LiteralPath $artifactsDir -File | Where-Object { $_.Name -ne "SHA256SUMS.txt" } | Sort-Object Name
$checksumLines = foreach ($file in $artifactFiles) {
    $hash = Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256
    "{0}  {1}" -f $hash.Hash, $file.Name
}
[IO.File]::WriteAllLines($checksumsPath, $checksumLines, [Text.Encoding]::ASCII)
if ($ValidateUpdateManifest) {
    throw "Проверка published update.xml не является частью materialization artifacts. Используйте tools\\build\\new-update-manifest-candidate.ps1 после создания единого набора artifacts."
}

$verifyArtifactArguments = @{
    Platform = $Platform
    ArtifactsDirectory = $artifactsDir
}
if ($ReleaseTag) { $verifyArtifactArguments.ReleaseTag = $ReleaseTag }
if ($legacy308MigrationRequired) { $verifyArtifactArguments.AllowLegacyWin7Aliases = $true }
if (-not $SkipArtifactVerification) {
    & (Join-Path $PSScriptRoot "verify-artifacts.ps1") @verifyArtifactArguments
}

Write-Host "Артефакты релиза для версии ${releaseVersion}:"
Get-ChildItem -LiteralPath $artifactsDir -File | Select-Object Name, Length | Format-Table -AutoSize
