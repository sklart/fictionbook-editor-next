<#
.SYNOPSIS
Собирает основной solution FBE и предварительно подготавливает ключевые зависимости.
#>

[CmdletBinding()]
param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Release",

    [ValidateSet("Win32", "x64")]
    [string]$Platform = "Win32",

    [string]$PlatformToolset = "v143",

    # C++17 — release baseline. C++20 разрешён только как контролируемый
    # локальный эксперимент и не меняет toolchain или Windows policy.
    [ValidateSet('stdcpp17', 'stdcpp20')]
    [string]$FbeLanguageStandard = 'stdcpp17',

    [ValidateSet('None', 'Address', 'Undefined')]
    [string]$Sanitizer = 'None',

    [string]$LlvmRoot,
    [string]$CoverageRuntimeDirectory,
    [switch]$EnableCoverage,
    [switch]$EnableTracy,

    [switch]$SkipUpx,

    # Диагностический локальный режим. CI всегда полагается на корректный
    # граф MSBuild и не выполняет повторную полную пересборку проектов.
    [switch]$ForceRebuildRequiredProjects,

    [switch]$ReuseEditorRuntime,

    [switch]$ReusePreparedPcre2,

    [switch]$ReusePreparedImageStack,

    [switch]$SkipVersionSync,

    [string]$BatchOutputDirectory,

    # Полная SemVer-identity tagged build (например, 3.2.0-rc.2).
    # Numeric VERSIONINFO остаётся основанным на src/version.h.
    [string]$ReleaseVersion,

    [switch]$WarningsAsErrors,

    # Apply the established first-party /W4 /WX policy to the production build.
    [switch]$StrictFirstPartyWarnings
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot 'ArtifactTasks.ps1')
if (!(Test-FbeArtifactEntryActive -ExclusiveBuild -Kind $(if ($Sanitizer -eq 'None') { 'Build' } else { 'SanitizerBuild' }) -Arguments $PSBoundParameters)) {
    Invoke-FbeArtifactEntry -Path $PSCommandPath -Arguments $PSBoundParameters -Kind $(if ($Sanitizer -eq 'None') { 'Build' } else { 'SanitizerBuild' }) -ExclusiveBuild
    exit $LASTEXITCODE
}
. (Join-Path $PSScriptRoot 'UpdateVersion.ps1')
. (Join-Path $PSScriptRoot 'editor-runtime-helpers.ps1')

function Remove-ObsoleteReleaseArtifacts {
    param(
        [Parameter(Mandatory)]
        [string]$OutputDirectory
    )

    foreach ($name in @(
        "pcre.dll",
        "ExportHTML.exp",
        "ExportHTML.lib",
        "ExportDOCX.exp",
        "ExportDOCX.lib",
        "ExportEPUB.exp",
        "ExportEPUB.lib",
        "ImportEPUB.exp",
        "ImportEPUB.lib",
        "ImportFB3.exp",
        "ImportFB3.lib",
        "ExportFB3.exp",
        "ExportFB3.lib",
        "FBShell.exp",
        "FBShell.lib",
        "FBE.exe.manifest",
        # User state belongs in Data\Settings for portable deployments (or
        # %LOCALAPPDATA%\FBE Next when installed), never beside FBE.exe.
        "Settings.xml",
        "Hotkeys.xml",
        "Words.xml",
        # Pre-3.0 development outputs placed the immutable seed here.
        "defaults\Words.xml"
    )) {
        $path = Join-Path $OutputDirectory $name
        if (Test-Path -LiteralPath $path) {
            Remove-Item -LiteralPath $path -Force
            Write-Host "Удалён лишний релизный артефакт: $path"
        }
    }

    # Do not retain the pre-PascalCase runtime directories in a reused
    # development output: direct launches must exercise the package layout.
    foreach ($legacyRuntimeDirectory in @("dict", "EditorBackgrounds", "ArchiveMruRuntimeData")) {
        $legacyRuntimePath = Get-ChildItem -LiteralPath $OutputDirectory -Directory -Force |
            Where-Object { $_.Name -ceq $legacyRuntimeDirectory } |
            Select-Object -First 1
        if ($legacyRuntimePath) {
            Remove-Item -LiteralPath $legacyRuntimePath.FullName -Recurse -Force
            Write-Host "Удалён устаревший runtime-каталог: $($legacyRuntimePath.FullName)"
        }
    }
    # A non-empty defaults directory may contain an operator's local files.
    # Remove an empty one even when its legacy seed was removed by an earlier run.
    $legacyDefaultsDirectory = Join-Path $OutputDirectory "defaults"
    if (Test-Path -LiteralPath $legacyDefaultsDirectory -PathType Container) {
        if (@(Get-ChildItem -LiteralPath $legacyDefaultsDirectory -Force).Count -eq 0) {
            Remove-Item -LiteralPath $legacyDefaultsDirectory -Force
            Write-Host "Удалён пустой устаревший каталог ресурсов: $legacyDefaultsDirectory"
        }
        else {
            Write-Warning "Сохранён непустой устаревший каталог ресурсов: $legacyDefaultsDirectory"
        }
    }
}
function Invoke-RequiredProjectBuild {
    param(
        [Parameter(Mandatory)]
        [string]$ProjectPath,

        # A few projects share generated inputs with the parallel solution
        # build.  Rebuild them serially when their release artifact must be
        # authoritative for the verifier.
        [switch]$Rebuild
    )

    $target = if ($ForceRebuildRequiredProjects -or $Rebuild) { "Rebuild" } else { "Build" }
    Write-Host "Сборка релизного бинарника ($target): $ProjectPath"
    $projectProperties = @($properties) + "/p:SolutionDir=$repoRoot\"
    # MSBuild node reuse preserves a process environment.  A node created by
    # another VS instance can otherwise retain Build Tools INCLUDE/LIB paths
    # while this entry point has selected Enterprise, mixing CRT headers.
    & $msbuild $ProjectPath /m /nr:false "/t:$target" $projectProperties /v:minimal /nologo
    if ($LASTEXITCODE -ne 0) {
        exit $LASTEXITCODE
    }
}

function Assert-PreparedDependencies {
    $requiredPaths = @(
        (Join-Path $repoRoot "build\pcre2\install\$dependencyPlatformDirectory$Configuration\include\pcre2.h"),
        (Join-Path $repoRoot "build\pcre2\install\$dependencyPlatformDirectory$Configuration\lib\pcre2-16-static.lib"),
        (Join-Path $repoRoot "build\hunspell\lib\$dependencyPlatformDirectory$Configuration\libhunspell.lib"),
        (Join-Path $repoRoot "build\libwebp\install\$dependencyPlatformDirectory$Configuration\include"),
        (Join-Path $repoRoot "build\libwebp\install\$dependencyPlatformDirectory$Configuration\lib\libwebp.lib"),
        (Join-Path $repoRoot "build\openjpeg\install\$dependencyPlatformDirectory$Configuration\include"),
        (Join-Path $repoRoot "build\openjpeg\install\$dependencyPlatformDirectory$Configuration\lib\openjp2.lib"),
        (Join-Path $repoRoot "build\libheif\install\$dependencyPlatformDirectory$Configuration\include\libheif\heif.h"),
        (Join-Path $repoRoot "build\libheif\install\$dependencyPlatformDirectory$Configuration\include"),
        (Join-Path $repoRoot "build\libheif\install\$dependencyPlatformDirectory$Configuration\lib\heif.lib"),
        (Join-Path $repoRoot "build\libde265\install\$dependencyPlatformDirectory$Configuration\include"),
        (Join-Path $repoRoot "build\libde265\install\$dependencyPlatformDirectory$Configuration\lib\libde265.lib"),
        (Join-Path $repoRoot "build\aom\install\$dependencyPlatformDirectory$Configuration\include"),
        (Join-Path $repoRoot "build\aom\install\$dependencyPlatformDirectory$Configuration\lib\aom.lib"),
        (Join-Path $repoRoot "build\libarchive\install\$dependencyPlatformDirectory$Configuration\include\archive.h"),
        (Join-Path $repoRoot "build\libarchive\install\$dependencyPlatformDirectory$Configuration\lib\archive.lib")
    )
    $missing = @($requiredPaths | Where-Object { -not (Test-Path -LiteralPath $_) })
    if ($missing.Count -gt 0) {
        throw ("Нельзя пропустить подготовку зависимостей; отсутствуют: {0}" -f ($missing -join "; "))
    }
    $emptyFiles = @($requiredPaths | Where-Object {
        (Test-Path -LiteralPath $_ -PathType Leaf) -and (Get-Item -LiteralPath $_).Length -eq 0
    })
    if ($emptyFiles.Count -gt 0) { throw ("Подготовленные зависимости содержат пустые файлы: {0}" -f ($emptyFiles -join '; ')) }
}

function Get-FirstPartyToolchainFingerprint {
    $fingerprint = [ordered]@{
        schemaVersion = 1
        sanitizer = $Sanitizer
        compiler = $(if ($clangToolchain) { 'clang-cl' } else { 'MSVC' })
        compilerVersion = $(if ($clangToolchain) { $clangToolchain.compilerVersion } else { $env:VCToolsVersion })
        compilerPath = $(if ($clangToolchain) { $clangToolchain.compilerPath } else { Join-Path $env:VCToolsInstallDir "bin/HostX64/$targetArch/cl.exe" })
        linker = $(if ($clangToolchain) { $clangToolchain.linker } else { 'MSVC LINK' })
        linkerVersion = $(if ($clangToolchain) { $clangToolchain.linkerVersion } else { $env:VCToolsVersion })
        linkerPath = $(if ($clangToolchain) { $clangToolchain.linkerPath } else { Join-Path $env:VCToolsInstallDir "bin/HostX64/$targetArch/link.exe" })
        configuration = $Configuration
        platform = $Platform
        platformToolset = $PlatformToolset
        fbeLanguageStandard = $FbeLanguageStandard
        vsInstallationPath = $env:VSINSTALLDIR
        vcToolsInstallDir = $env:VCToolsInstallDir
        vcToolsVersion = $env:VCToolsVersion
    }
    if ($Sanitizer -eq 'Undefined') {
        $fingerprint.vendorIgnorelistSha256 = (Get-FileHash -LiteralPath (Join-Path $repoRoot 'tools/msbuild/ubsan.ignorelist')).Hash
    }
    if ($EnableCoverage) { $fingerprint.coverageRuntimeSha256 = $clangToolchain.runtimeSha256 }
    if ($EnableTracy) { $fingerprint.tracySourceSha256 = $tracy.sourceSha256 }
    return $fingerprint
}

function Test-FirstPartyToolchainFingerprint {
    param(
        [Parameter(Mandatory)]
        [string]$Path,
        [Parameter(Mandatory)]
        [System.Collections.IDictionary]$Expected
    )

    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        return $false
    }
    try {
        $actual = Get-Content -Raw -LiteralPath $Path | ConvertFrom-Json
        foreach ($property in $Expected.Keys) {
            if ([string]$actual.$property -cne [string]$Expected[$property]) {
                return $false
            }
        }
        return $true
    }
    catch {
        return $false
    }
}

$dependencyPlatformDirectory = if ($Platform -eq 'x64') { 'x64\' } else { '' }
$targetArch = if ($Platform -eq 'x64') { 'x64' } else { 'x86' }
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
if ($EnableCoverage -and $EnableTracy) { throw 'Select coverage or Tracy separately.' }
$engineeringMode = if ($EnableCoverage) { 'coverage' } elseif ($EnableTracy) { 'tracy' }
if ($engineeringMode) {
    if ($Platform -ne 'Win32' -or $Sanitizer -ne 'None' -or $Configuration -ne 'Release' -or $PlatformToolset -ne 'v143' -or
        $FbeLanguageStandard -ne 'stdcpp17' -or $BatchOutputDirectory -or $StrictFirstPartyWarnings) {
        throw 'Engineering diagnostics require Win32 Release v143 C++17 with isolated output and no sanitizer.'
    }
    $SkipUpx = $true
    $SkipVersionSync = $true
}
if (("$env:CL $env:_CL_") -match '(?i)[/-]fsanitize[=:](address|undefined)') {
    throw 'Use -Sanitizer Address or Undefined instead of injecting sanitizer flags through CL/_CL_; vendor and production outputs must stay isolated.'
}
if ($Sanitizer -ne 'None') {
    if ($Configuration -ne 'Release' -or $PlatformToolset -ne 'v143' -or $FbeLanguageStandard -ne 'stdcpp17' -or $BatchOutputDirectory) {
        throw 'Sanitizers require Release Win32/x64 v143 C++17 and isolated batch output.'
    }
    if ([Environment]::OSVersion.Version.Major -lt 10) { throw 'ASan diagnostics require Windows 10/11.' }
    $SkipUpx = $true
}
$sanitizerFolder = if ($Sanitizer -eq 'Address') { 'asan' } elseif ($Sanitizer -eq 'Undefined') { 'ubsan' } else { $null }
$ubsanToolchain = $null
$clangToolchain = $null
if ($Sanitizer -eq 'Undefined') {
    $ubsanToolchain = & (Join-Path $PSScriptRoot 'Resolve-UbsanToolchain.ps1') -LlvmRoot $LlvmRoot -Platform $Platform
    $clangToolchain = $ubsanToolchain
    Write-Host $ubsanToolchain.versionText
    Write-Host "UBSan target=$($ubsanToolchain.target); architecture=$($ubsanToolchain.architecture); runtime=$($ubsanToolchain.runtimeLibrary)"
}
if ($EnableCoverage) {
    $clangToolchain = & (Join-Path $repoRoot 'tools/quality/resolve-coverage-toolchain.ps1') -LlvmRoot $LlvmRoot -RuntimeDirectory $CoverageRuntimeDirectory
    Write-Host "Coverage compiler $($clangToolchain.compilerVersion); i386 runtime $($clangToolchain.runtimeSha256)"
}
$diagnosticFolder = if ($engineeringMode) { $engineeringMode } elseif ($sanitizerFolder -and $Platform -eq 'x64') { "$sanitizerFolder/x64" } else { $sanitizerFolder }
$outputFolder = if ($diagnosticFolder) { "out/$diagnosticFolder" } elseif ($Platform -eq 'x64') { 'out/x64' } else { 'out' }
$commonOutput = Join-Path $repoRoot "$outputFolder/$Configuration"
$provenanceDirectory = Join-Path $repoRoot "$outputFolder/build-provenance"
$trackedEditorRuntimeSnapshot = Get-TrackedEditorRuntimeDllSnapshot -RepositoryRoot $repoRoot
$vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"

# Use VS 2022 v143 and VC 14.44: newer CRTs import
# GetSystemTimePreciseAsFileTime, which is absent from Windows 7.
$editorRuntimeDirectory = Join-Path $repoRoot ("out\{0}editor-runtime" -f $dependencyPlatformDirectory)

if (-not $SkipVersionSync) {
    & (Join-Path $repoRoot "tools\version\sync-version.ps1")
}

# Universal release always uses the Win7-compatible VC 14.44 toolset.
$vsEnvironmentArguments = @{ Arch = $targetArch; HostArch = "x64"; PlatformToolset = $PlatformToolset; VcVarsVersion = "14.44" }
& (Join-Path $repoRoot "tools\build\Import-VsDevEnvironment.ps1") @vsEnvironmentArguments
$compilerProvenanceArguments=@{Compiler=$(if($clangToolchain){'clang-cl'}else{'MSVC'});CompilerVersion=$(if($clangToolchain){$clangToolchain.compilerVersion}else{$env:VCToolsVersion})}

if ($EnableCoverage) {
    $coverageTypeLibraries = Join-Path $repoRoot 'build/coverage/generated/type-libraries'
    & (Join-Path $PSScriptRoot 'prepare-ubsan-type-libraries.ps1') -OutputDirectory $coverageTypeLibraries
} elseif ($clangToolchain) {
    & (Join-Path $PSScriptRoot 'prepare-ubsan-type-libraries.ps1') -Platform $Platform
}
if ($EnableTracy) {
    $tracy = & (Join-Path $repoRoot 'tools/quality/build-tracy-client.ps1')
}

$pcre2BuildScript = Join-Path $repoRoot "tools\build\build-pcre2.ps1"
$pcre2BuildArgs = @(
    "-NoProfile",
    "-ExecutionPolicy",
    "Bypass",
    "-File",
    $pcre2BuildScript,
    "-Platform", $Platform,
    "-Configuration",
    $Configuration
)
if ($PlatformToolset) {
    $pcre2BuildArgs += @("-PlatformToolset", $PlatformToolset)
}
if ($ReusePreparedPcre2) {
    $pcre2BuildArgs += "-ReusePreparedPcre2"
}

function Export-RuntimeLanguageFiles {
    param(
        [Parameter(Mandatory)]
        [string]$OutputDirectory
    )

    & (Join-Path $repoRoot "tools\localization\export-runtime-lang.ps1") `
        -RepositoryRoot $repoRoot `
        -OutputDirectory (Join-Path $OutputDirectory "Lang") `
        -Clean

    Write-Host "Runtime-локализация подготовлена рядом с бинарниками: $(Join-Path $OutputDirectory "Lang")"
}

function Export-BuiltInResources {
    param(
        [Parameter(Mandatory)]
        [string]$OutputDirectory
    )

    $source = Join-Path $repoRoot 'runtime\Resources\Words.xml'
    if (-not (Test-Path -LiteralPath $source -PathType Leaf)) {
        throw "Не найден встроенный ресурс: $source"
    }
    $destinationDirectory = Join-Path $OutputDirectory 'Resources'
    New-Item -ItemType Directory -Path $destinationDirectory -Force | Out-Null
    Copy-Item -LiteralPath $source -Destination (Join-Path $destinationDirectory 'Words.xml') -Force
    Write-Host "Встроенные ресурсы подготовлены рядом с бинарниками: $destinationDirectory"
}

function Export-SpellcheckDictionaries {
    param(
        [Parameter(Mandatory)]
        [string]$OutputDirectory
    )

    $source = Join-Path $repoRoot 'runtime\Dict'
    if (-not (Test-Path -LiteralPath $source -PathType Container)) {
        throw "Не найден runtime-каталог словарей: $source"
    }
    $destination = Join-Path $OutputDirectory 'Dict'
    if (Test-Path -LiteralPath $destination) { Remove-Item -LiteralPath $destination -Recurse -Force }
    Copy-Item -LiteralPath $source -Destination $destination -Recurse -Force
    Write-Host "Словари подготовлены рядом с бинарниками: $destination"
}
function Export-EditorBackgroundAssets {
    param(
        [Parameter(Mandatory)]
        [string]$OutputDirectory
    )

    $source = Join-Path $repoRoot 'runtime\Backgrounds'
    if (-not (Test-Path -LiteralPath $source -PathType Container)) {
        throw "Не найден runtime-каталог фонов: $source"
    }
    $destination = Join-Path $OutputDirectory 'Backgrounds'
    if (Test-Path -LiteralPath $destination) { Remove-Item -LiteralPath $destination -Recurse -Force }
    Copy-Item -LiteralPath $source -Destination $destination -Recurse -Force
    Write-Host "Фоны редактора подготовлены рядом с бинарниками: $destination"
}
function Copy-EditorRuntimeToDevelopmentOutput {
    param(
        [Parameter(Mandatory)]
        [string]$EditorRuntimeDirectory,

        [Parameter(Mandatory)]
        [string]$OutputDirectory
    )

    foreach ($name in @('Scintilla.dll', 'Lexilla.dll')) {
        $source = Join-Path $EditorRuntimeDirectory $name
        if (-not (Test-Path -LiteralPath $source -PathType Leaf)) {
            throw "Не найден собранный runtime редактора: $source"
        }
        Copy-Item -LiteralPath $source -Destination (Join-Path $OutputDirectory $name) -Force
    }
    Write-Host "Scintilla/Lexilla скопированы из $EditorRuntimeDirectory в $OutputDirectory."
}

function Remove-ObsoleteRootLanguageDirectories {
    param(
        [Parameter(Mandatory)]
        [string]$OutputDirectory
    )

    foreach ($locale in @("en-US", "ru-RU", "uk-UA", "de-DE", "fr-FR", "es-ES", "it-IT", "pl-PL", "pt-PT", "nl-NL", "cs-CZ", "bg-BG")) {
        $legacyDirectory = Join-Path $OutputDirectory $locale
        if (-not (Test-Path -LiteralPath $legacyDirectory -PathType Container)) {
            continue
        }

        if (@(Get-ChildItem -LiteralPath $legacyDirectory -Force).Count -eq 0) {
            Remove-Item -LiteralPath $legacyDirectory -Force
            Write-Host "Удалён пустой устаревший каталог языка: $legacyDirectory"
        }
        else {
            Write-Warning "Сохранён непустой устаревший каталог языка для ручной проверки: $legacyDirectory"
        }
    }
}

if ($ReusePreparedPcre2) {
    $pcreInputs = @(
        (Join-Path $repoRoot "build\pcre2\install\$dependencyPlatformDirectory$Configuration\include\pcre2.h"),
        (Join-Path $repoRoot "build\pcre2\install\$dependencyPlatformDirectory$Configuration\lib\pcre2-16-static.lib")
    )
    if (@($pcreInputs | Where-Object { -not (Test-Path -LiteralPath $_ -PathType Leaf) }).Count -gt 0) {
        throw 'PCRE2 cache was reported as reusable, but its required files are missing.'
    }
    # The helper also verifies the prepared fingerprint against the current
    # compiler, generator, dependency revision and PCRE2 build options.
    & pwsh @pcre2BuildArgs
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    Write-Host "Используется только проверенный PCRE2 cache; остальные зависимости будут подготовлены отдельно."
}
else {
    Write-Host "Подготовка PCRE2..."
    & pwsh @pcre2BuildArgs
    if ($LASTEXITCODE -ne 0) {
        exit $LASTEXITCODE
    }
}
Write-Host "Подготовка generated Hunspell project/header..."
& (Join-Path $repoRoot "tools\build\build-hunspell.ps1") -Configuration $Configuration -PlatformToolset $PlatformToolset -Platform $Platform -PrepareOnly
if ($clangToolchain) {
    & (Join-Path $repoRoot 'tools\build\build-hunspell.ps1') -Configuration $Configuration -PlatformToolset $PlatformToolset -Platform $Platform -ForLld
    if ($LASTEXITCODE) { throw 'The Clang diagnostic no-LTCG Hunspell dependency build failed.' }
}
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
if ($ReusePreparedImageStack) {
    # A cache key is not a substitute for the CMake tree's toolchain metadata.
    # Verify without deleting or rebuilding a restored tree on mismatch.
    $cacheVs = & (Join-Path $repoRoot 'tools\build\Resolve-VsCmake.ps1') -PlatformToolset $PlatformToolset
    $suffix = if ($PlatformToolset) { "-$PlatformToolset" } else { '-default' }
    foreach ($dependency in @('libwebp', 'openjpeg', 'aom', 'libde265', 'libheif')) {
        $configurationDirectory = if ($dependency -in @('libwebp', 'openjpeg')) { $Configuration } else { "$Configuration$suffix" }
        & (Join-Path $repoRoot 'tools\build\CmakeBuildTree.ps1') -Action Verify -DependencyName $dependency `
            -BuildDirectory (Join-Path $repoRoot "build\$dependency\$dependencyPlatformDirectory$configurationDirectory") `
            -InstallDirectory (Join-Path $repoRoot "build\$dependency\install\$dependencyPlatformDirectory$Configuration") `
            -Vs $cacheVs -PlatformToolset $PlatformToolset -Platform $Platform | Out-Null
    }
    $imageInputs = @(
        (Join-Path $repoRoot "build\libwebp\install\$dependencyPlatformDirectory$Configuration\include"),
        (Join-Path $repoRoot "build\libwebp\install\$dependencyPlatformDirectory$Configuration\lib\libwebp.lib"),
        (Join-Path $repoRoot "build\openjpeg\install\$dependencyPlatformDirectory$Configuration\include"),
        (Join-Path $repoRoot "build\openjpeg\install\$dependencyPlatformDirectory$Configuration\lib\openjp2.lib"),
        (Join-Path $repoRoot "build\aom\install\$dependencyPlatformDirectory$Configuration\include"),
        (Join-Path $repoRoot "build\aom\install\$dependencyPlatformDirectory$Configuration\lib\aom.lib"),
        (Join-Path $repoRoot "build\libde265\install\$dependencyPlatformDirectory$Configuration\include"),
        (Join-Path $repoRoot "build\libde265\install\$dependencyPlatformDirectory$Configuration\lib\libde265.lib"),
        (Join-Path $repoRoot "build\libheif\install\$dependencyPlatformDirectory$Configuration\lib\heif.lib")
    )
    $missingImageInputs = @($imageInputs | Where-Object { -not (Test-Path -LiteralPath $_) })
    if ($missingImageInputs.Count) { throw ("Image-stack cache was reported as reusable, but files are missing: {0}" -f ($missingImageInputs -join '; ')) }
    Write-Host 'Используется проверенный cache image stack; CMake configure/build пропущены.'
}
else {
    & (Join-Path $repoRoot "tools\build\build-libwebp.ps1") -Configuration $Configuration -PlatformToolset $PlatformToolset -Platform $Platform
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & (Join-Path $repoRoot "tools\build\build-openjpeg.ps1") -Configuration $Configuration -PlatformToolset $PlatformToolset -Platform $Platform
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & (Join-Path $repoRoot "tools\build\build-libheif.ps1") -Configuration $Configuration -PlatformToolset $PlatformToolset -Platform $Platform
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
& (Join-Path $repoRoot "tools\build\build-libarchive.ps1") -Configuration $Configuration -PlatformToolset $PlatformToolset -Platform $Platform
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

if (-not (Test-Path -LiteralPath $vswhere)) {
    throw "Не найден vswhere.exe. Установите Visual Studio с инструментами сборки C++."
}

# v143 is supplied by the VS 2022 toolchain. Do not let a newer Visual Studio
# instance win the generic -latest query: it can have the compiler but not the
# matching ATL/MFC headers for the requested toolset.
$vswhereArguments = @("-latest", "-products", "*", "-requires", "Microsoft.Component.MSBuild")
if ($PlatformToolset -eq "v143") {
    $vswhereArguments += @("-version", "[17.0,18.0)")
}
$vswhereArguments += @("-find", "MSBuild\Current\Bin\MSBuild.exe")
$msbuild = & $vswhere @vswhereArguments | Select-Object -First 1

if (-not $msbuild) {
    throw "Не найден MSBuild.exe."
}

$properties = @(
    "/p:Configuration=$Configuration",
    "/p:Platform=$Platform"
)
$properties += "/p:FbeLanguageStandard=$FbeLanguageStandard"
$properties += "/p:FbeSanitizer=$Sanitizer"
if ($clangToolchain) {
    $properties += "/p:FbeClangCl=$($clangToolchain.compilerPath)"
    $properties += "/p:FbeLldLink=$($clangToolchain.linkerPath)"
    $properties += "/p:FbeLlvmRuntimeDirectory=$($clangToolchain.runtimeDirectory)"
}
if ($engineeringMode) { $properties += "/p:FbeEngineeringMode=$engineeringMode" }
if ($EnableCoverage) {
    $properties += "/p:FbeLlvmResourceDirectory=$($clangToolchain.resourceDirectory)"
    $properties += "/p:FbeClangTypeLibraries=$coverageTypeLibraries"
}
if ($EnableTracy) {
    $properties += "/p:FbeTracyPublicDirectory=$($tracy.publicDirectory)"
    $properties += "/p:FbeTracyImportLibrary=$($tracy.importLibrary)"
}
$buildCommit = (& git -C $repoRoot rev-parse --short=12 HEAD 2>$null | Select-Object -First 1)
if(-not $buildCommit) { $buildCommit = 'unknown' }
$properties += "/p:FbeBuildCommit=$buildCommit"
$versionHeader = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\version.h')
$baseMatch = [regex]::Match($versionHeader, '#define\s+FBE_VERSION_STRING\s+"(?<version>\d+\.\d+\.\d+)"')
if (-not $baseMatch.Success) { throw 'Не найден FBE_VERSION_STRING.' }
if (-not $ReleaseVersion) { $ReleaseVersion = $baseMatch.Groups['version'].Value }
if (-not (Test-FbeSemVer $ReleaseVersion)) {
    throw "Недопустимая release version: $ReleaseVersion"
}
$releaseBaseVersion = $ReleaseVersion -replace '[-+].*$', ''
if ($releaseBaseVersion -ne $baseMatch.Groups['version'].Value) {
    throw "Release version $ReleaseVersion не соответствует базовой версии $($baseMatch.Groups['version'].Value)."
}
$properties += "/p:FbeReleaseVersion=$ReleaseVersion"

if ($BatchOutputDirectory) {
    $BatchOutputDirectory = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($BatchOutputDirectory)
    New-Item -ItemType Directory -Path $BatchOutputDirectory -Force | Out-Null
    $properties += "/p:BatchOutputDirectory=$BatchOutputDirectory\"
}

if ($PlatformToolset) {
    $properties += "/p:PlatformToolset=$PlatformToolset"
}

if ($SkipUpx) {
    $properties += "/p:EnableUpx=false"
}

$firstPartyToolchainFingerprint = Get-FirstPartyToolchainFingerprint
$firstPartyToolchainFingerprintDirectory = Join-Path $repoRoot 'build\toolchain'
$fingerprintMode = if ($engineeringMode) { $engineeringMode } else { $Sanitizer }
$firstPartyToolchainFingerprintPath = Join-Path $firstPartyToolchainFingerprintDirectory ("first-party-{0}-{1}-{2}.json" -f $Configuration, $Platform, $fingerprintMode)
$cleanFirstPartyOutputs = -not (Test-FirstPartyToolchainFingerprint -Path $firstPartyToolchainFingerprintPath -Expected $firstPartyToolchainFingerprint)
if ($cleanFirstPartyOutputs -and $engineeringMode) {
    # The canonical MIDL files are shared across modes. Discard only the
    # diagnostic intermediate tree when its compiler fingerprint changes.
    $diagnosticObjects = Join-Path $repoRoot "build\$engineeringMode\obj"
    if ((Test-Path -LiteralPath $firstPartyToolchainFingerprintPath) -and (Test-Path -LiteralPath $diagnosticObjects)) {
        $resolvedObjects = (Resolve-Path -LiteralPath $diagnosticObjects).Path
        $expectedObjects = [IO.Path]::GetFullPath($diagnosticObjects)
        if ($resolvedObjects -cne $expectedObjects -or
            ((Get-Item -LiteralPath $resolvedObjects).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw 'Unexpected diagnostic intermediate directory.'
        }
        Remove-Item -LiteralPath $resolvedObjects -Recurse -Force
    }
}
elseif ($cleanFirstPartyOutputs) {
    Write-Host 'Toolchain first-party outputs do not match the selected VS instance; cleaning only solution-generated intermediates.'
    & $msbuild (Join-Path $repoRoot "FBE.sln") /m /nr:false /t:Clean `
        $properties /v:minimal /nologo
    if ($LASTEXITCODE -ne 0) {
        exit $LASTEXITCODE
    }
}

# The fingerprint describes the intermediate tree after the toolchain clean.
# Retain valid objects for retries after a compiler or linker error.
if ($cleanFirstPartyOutputs) {
    New-Item -ItemType Directory -Path $firstPartyToolchainFingerprintDirectory -Force | Out-Null
    $firstPartyToolchainFingerprint | ConvertTo-Json | Set-Content -LiteralPath $firstPartyToolchainFingerprintPath -Encoding utf8NoBOM
}

foreach ($kind in 'CommonCore', 'Runtime') {
    $oldManifest = Join-Path $provenanceDirectory "$kind-$Configuration.json"
    if (Test-Path -LiteralPath $oldManifest -PathType Leaf) { Remove-Item -LiteralPath $oldManifest -Force }
}

if ($WarningsAsErrors) {
    $properties += "/p:TreatWarningAsError=true"
}
if ($StrictFirstPartyWarnings) {
    $properties += "/p:FbeStrictWarnings=true"
}

& (Join-Path $repoRoot "tools\build\build-scintilla.ps1") `
    -PlatformToolset $PlatformToolset `
    -Platform $Platform `
    -OutputDirectory $editorRuntimeDirectory `
    -ReusePreparedRuntime:$ReuseEditorRuntime

Export-RuntimeLanguageFiles -OutputDirectory $commonOutput
Export-BuiltInResources -OutputDirectory $commonOutput
Export-SpellcheckDictionaries -OutputDirectory $commonOutput
Export-EditorBackgroundAssets -OutputDirectory $commonOutput

# A partial or interrupted build must never leave the previous ImportEPUB
# output looking authoritative.

$bundledPluginDlls = @('ExportHTML.dll', 'ExportDOCX.dll', 'ExportEPUB.dll', 'ImportEPUB.dll', 'ImportEPUBLunaSVG.dll', 'ImportFB3.dll', 'ExportFB3.dll')
$bundledPluginSymbols = @('ExportHTML.pdb', 'ExportDOCX.pdb', 'ExportEPUB.pdb', 'ImportEPUB.pdb', 'ImportEPUBLunaSVG.pdb', 'ImportFB3.pdb', 'ExportFB3.pdb')
$pluginOutput = Join-Path $commonOutput 'Plugins'
$obsoleteConverters = @('ExportDOCXBatch', 'ExportEPUBBatch', 'ImportEPUBBatch', 'ImportFB3Batch', 'ExportFB3Batch', 'FBEConvert')
foreach ($directory in @($commonOutput, $BatchOutputDirectory) | Where-Object { $_ } | Select-Object -Unique) {
    foreach ($name in $obsoleteConverters) {
        foreach ($extension in '.exe', '.pdb') {
            $obsolete = Join-Path $directory ($name + $extension)
            if (Test-Path -LiteralPath $obsolete -PathType Leaf) { Remove-Item -LiteralPath $obsolete -Force }
        }
    }
}
foreach ($name in $bundledPluginDlls + $bundledPluginSymbols + @('ImportEPUB.lib', 'ImportEPUB.exp')) {
    Remove-Item -LiteralPath (Join-Path $commonOutput $name) -Force -ErrorAction SilentlyContinue
    if ($name -in ($bundledPluginDlls + $bundledPluginSymbols)) {
        Remove-Item -LiteralPath (Join-Path $pluginOutput $name) -Force -ErrorAction SilentlyContinue
    }
}

Assert-FbeArtifactSpace (Get-FbeArtifactPolicy) Build -Checkpoint -Destinations @($commonOutput, $BatchOutputDirectory)
& $msbuild (Join-Path $repoRoot "FBE.sln") /m /nr:false /t:Build `
    $properties /v:minimal /nologo

if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}


Assert-PreparedDependencies

# ImportEPUB owns its localized resource input through an incremental
# ResourceCompile target and is built by the solution graph.  Do not rebuild it here: that
# obscures dependency mistakes and defeats a no-op build.  The explicit
# -ForceRebuildRequiredProjects diagnostic mode remains available.
Invoke-RequiredProjectBuild -ProjectPath (Join-Path $repoRoot "src\import-epub\ImportEPUB.vcxproj")

# Эти проекты не входят в FBE.sln. Остальные результаты даёт единственный
# solution Build; повторный Rebuild доступен только локально по явному ключу.
foreach ($requiredProject in @(
    # The SVG adapter links these two libraries but does not declare MSBuild
    # project references to them.  Build them explicitly so a clean CI runner
    # never attempts to link ImportEPUBLunaSVG.dll before its libraries exist.
    "third_party\lunasvg\plutovg.vcxproj",
    "third_party\lunasvg\lunasvg.vcxproj",
    "src\import-epub\ImportEPUBLunaSVG.vcxproj",
    "src\import-fb3\ImportFB3.vcxproj",
    "src\export-fb3\ExportFB3.vcxproj"
)) {
    Invoke-RequiredProjectBuild -ProjectPath (Join-Path $repoRoot $requiredProject)
}

if ($BatchOutputDirectory -and $BatchOutputDirectory -ne $commonOutput) {
    foreach ($name in 'FBEConvertCLI.exe', 'FBEConvertCLI.pdb') {
        Copy-Item -LiteralPath (Join-Path $BatchOutputDirectory $name) -Destination (Join-Path $commonOutput $name) -Force
    }
}

Copy-EditorRuntimeToDevelopmentOutput `
    -EditorRuntimeDirectory $editorRuntimeDirectory `
    -OutputDirectory $commonOutput

# Development output uses the same runtime layout as a package.  Keep LIB and
# EXP build artifacts in out\<Configuration>, but move shipped plugin DLLs and
# matching PDBs beside plugins.json so direct local launches and diagnostics
# exercise the packaged layout too.
New-Item -ItemType Directory -Force -Path $pluginOutput | Out-Null
foreach ($name in $bundledPluginDlls + $bundledPluginSymbols) {
    $source = Join-Path $commonOutput $name
    $destination = Join-Path $pluginOutput $name
    if (Test-Path -LiteralPath $source -PathType Leaf) {
        Move-Item -LiteralPath $source -Destination $destination -Force
    }
    elseif (-not (Test-Path -LiteralPath $destination -PathType Leaf)) {
        throw "Не найден bundled plugin artifact: $destination"
    }
}

Remove-ObsoleteReleaseArtifacts -OutputDirectory $commonOutput

Remove-ObsoleteRootLanguageDirectories -OutputDirectory $commonOutput

. (Join-Path $PSScriptRoot 'PeBinaryMetrics.ps1')
$expectedMachine = if ($Platform -eq 'x64') { '0x8664' } else { '0x014c' }
$nativeRuntime = @('FBE.exe', 'FBV.exe', 'FBShell.dll', 'FBEConvertCLI.exe',
    'Scintilla.dll', 'Lexilla.dll', 'Resources\easter_egg.dll') | ForEach-Object { Join-Path $commonOutput $_ }
$nativeRuntime += $bundledPluginDlls | ForEach-Object { Join-Path $pluginOutput $_ }
foreach ($path in $nativeRuntime) {
    if ((Get-FbePeMetrics -Path $path).machine -ne $expectedMachine) {
        throw "Unexpected PE machine for $Platform at $path."
    }
}

if ($true) {
    & (Join-Path $repoRoot 'tools\build\build-provenance.ps1') -Action Write -Kind CommonCore `
        -Configuration $Configuration -CommonDirectory $commonOutput -PlatformToolset $PlatformToolset -ProvenanceDirectory $provenanceDirectory -Platform $Platform -Sanitizer $Sanitizer -ReleaseVersion $ReleaseVersion @compilerProvenanceArguments
}

Assert-TrackedEditorRuntimeDllSnapshot -RepositoryRoot $repoRoot -Snapshot $trackedEditorRuntimeSnapshot

# Both sets are produced by this authoritative build. A direct build followed
# by verify-release must not depend on a manifest from an earlier packaging run.
& (Join-Path $repoRoot 'tools\build\build-provenance.ps1') -Action Write -Kind Runtime `
    -Configuration $Configuration -ProfileDirectory $editorRuntimeDirectory `
    -BatchDirectory $(if ($BatchOutputDirectory) { $BatchOutputDirectory } else { $commonOutput }) `
    -PlatformToolset $PlatformToolset -ProvenanceDirectory $provenanceDirectory -Platform $Platform -Sanitizer $Sanitizer -ReleaseVersion $ReleaseVersion @compilerProvenanceArguments

if ($Sanitizer -eq 'Address') {
    & (Join-Path $PSScriptRoot 'complete-sanitizer-build.ps1') -Platform $Platform -OutputDirectory $commonOutput
}

if ($Sanitizer -eq 'Undefined') {
    & (Join-Path $PSScriptRoot 'complete-sanitizer-build.ps1') -Platform $Platform -Sanitizer Undefined -OutputDirectory $commonOutput -LlvmRoot $(Split-Path (Split-Path $ubsanToolchain.compilerPath))
}

if ($engineeringMode) {
    if ($EnableTracy) { Copy-Item -LiteralPath $tracy.client -Destination $commonOutput -Force }
    & (Join-Path $repoRoot 'tools/quality/write-diagnostic-manifest.ps1') -Mode $engineeringMode -OutputDirectory $commonOutput -Toolchain $(if ($EnableCoverage) { $clangToolchain } else { $tracy })
}
