<#
.SYNOPSIS
Собирает Scintilla и Lexilla в отдельный каталог output.
#>

[CmdletBinding()]
param(
    [string]$PlatformToolset = "v143",

    [string]$VcVarsVersion,

    # Каталог для целевых DLL редактора. Пустое значение сохраняет
    # историческое поведение и использует out\editor-runtime\<вариант>.
    [string]$OutputDirectory = "",

    # Разрешает использовать предварительно проверенный runtime из CI-кэша.
    # Без ключа локальный запуск всегда сохраняет привычную полную сборку.
    [switch]$ReusePreparedRuntime,

    # Обновляет отслеживаемые эталонные DLL в runtime. Используется только
    # явным pipeline обновления dependency, а не обычной сборкой.
    [switch]$UpdateTrackedRuntime,

    [ValidateSet('Win32', 'x64')]
    [string]$Platform = 'Win32'
)

$ErrorActionPreference = "Stop"

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
if ($UpdateTrackedRuntime -and $Platform -ne 'Win32') {
    throw 'The tracked runtime DLLs are Win32 reference binaries.'
}
$targetArch = if ($Platform -eq 'x64') { 'x64' } else { 'x86' }
$runtimeRelative = if ($Platform -eq 'x64') { 'out\x64\editor-runtime' } else { 'out\editor-runtime' }
$editorRuntimeDir = if ([string]::IsNullOrWhiteSpace($OutputDirectory)) {
    Join-Path $repoRoot $runtimeRelative
} else {
    $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
}
$fingerprintPath = Join-Path $editorRuntimeDir "fbe-editor-runtime-fingerprint.json"
. (Join-Path $PSScriptRoot "editor-runtime-helpers.ps1")
. (Join-Path $PSScriptRoot "PeBinaryMetrics.ps1")

if (-not $VcVarsVersion) { $VcVarsVersion = '14.44' }
. (Join-Path $PSScriptRoot 'Import-VsDevEnvironment.ps1') -Arch $targetArch -HostArch x64 `
    -PlatformToolset $PlatformToolset -VcVarsVersion $VcVarsVersion

$scintillaVersion = Get-EditorDependencyVersion `
    -Path (Join-Path $repoRoot "third_party\scintilla\version.txt") `
    -Name "Scintilla"
$lexillaVersion = Get-EditorDependencyVersion `
    -Path (Join-Path $repoRoot "third_party\lexilla\version.txt") `
    -Name "Lexilla"
Assert-LexillaSubmoduleCheckout -RepositoryRoot $repoRoot

function Test-PreparedRuntimeFingerprint {
    $prepared = @("Scintilla.dll", "Lexilla.dll") | ForEach-Object { Join-Path $editorRuntimeDir $_ }
    if (@($prepared | Where-Object { -not (Test-Path -LiteralPath $_ -PathType Leaf) }).Count -gt 0 -or
        -not (Test-Path -LiteralPath $fingerprintPath -PathType Leaf)) {
        return $false
    }
    $fingerprint = ConvertFrom-EditorRuntimeFingerprintJson -Json (Get-Content -Raw -LiteralPath $fingerprintPath)
    if ($fingerprint.platform -ne $Platform) { return $false }
    foreach ($path in $prepared) {
        try {
            if ((Get-FbePeMetrics -Path $path).machine -ne $expectedMachine -or
                (Get-FileHash -LiteralPath $path).Hash -ne $fingerprint.sha256.([IO.Path]::GetFileName($path))) { return $false }
        } catch { return $false }
    }
    return Test-EditorRuntimeFingerprint `
        -Fingerprint $fingerprint `
        -PlatformToolset $PlatformToolset `
        -VCToolsVersion $env:VCToolsVersion `
        -ScintillaVersion $scintillaVersion `
        -LexillaVersion $lexillaVersion
}

$expectedMachine = if ($Platform -eq 'x64') { '0x8664' } else { '0x014c' }
if ($ReusePreparedRuntime -and (Test-PreparedRuntimeFingerprint)) {
    if ($UpdateTrackedRuntime) {
        $runtimeDir = Join-Path $repoRoot "runtime"
        foreach ($name in @("Scintilla.dll", "Lexilla.dll")) {
            Copy-Item -LiteralPath (Join-Path $editorRuntimeDir $name) -Destination $runtimeDir -Force
        }
        Write-Host "Scintilla/Lexilla: эталонные runtime DLL обновлены явным запросом."
    }
    Write-Host "Scintilla/Lexilla: validated universal editor runtime cache hit (toolset=$PlatformToolset)."
    return
}
if ($ReusePreparedRuntime) { Write-Host "Editor runtime cache fingerprint не соответствует текущему toolchain; выполняется rebuild." }

$nmake = (Get-Command nmake.exe -ErrorAction Stop).Source
$resourceCompiler = (Get-Command rc.exe -ErrorAction Stop).Source
Write-Host "Scintilla/Lexilla toolchain: cl.exe=$((Get-Command cl.exe -ErrorAction Stop).Source); nmake.exe=$nmake; rc.exe=$resourceCompiler"

# VsDevCmd provides cl/link/rc. Keep PATH intact for subsequent architecture switches.
New-Item -ItemType Directory -Path $editorRuntimeDir -Force | Out-Null
$binaryHashes = [ordered]@{}
foreach ($build in @(
    @{ Name = 'Scintilla'; Directory = 'third_party\scintilla\win32'; Makefile = 'scintilla.mak' },
    @{ Name = 'Lexilla'; Directory = 'third_party\lexilla\src'; Makefile = 'lexilla.mak' }
)) {
    $sourceDirectory = Join-Path $repoRoot $build.Directory
    $generatedDirectory = Join-Path $repoRoot "build\editor-runtime\$Platform\$($build.Name)"
    $objectDirectory = Join-Path $generatedDirectory 'obj'
    $binaryDirectory = Join-Path $generatedDirectory 'bin'
    New-Item -ItemType Directory -Path $objectDirectory, $binaryDirectory -Force | Out-Null
    $relativeObj = [IO.Path]::GetRelativePath($sourceDirectory, $objectDirectory)
    $relativeBin = [IO.Path]::GetRelativePath($sourceDirectory, $binaryDirectory)
    $makeArguments = @('/nologo', '/f', $build.Makefile, "DIR_O=$relativeObj", "DIR_BIN=$relativeBin", 'QUIET=1')
    if ($build.Name -eq 'Scintilla') {
        $makeArguments += 'ADD_DEFINE=-DWINVER=0x0601 -D_WIN32_WINNT=0x0601'
    }

    Push-Location -LiteralPath $sourceDirectory
    try {
        & $nmake @makeArguments clean
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        & $nmake @makeArguments
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    } finally { Pop-Location }

    $name = "$($build.Name).dll"
    $binary = Join-Path $binaryDirectory $name
    if ((Get-FbePeMetrics -Path $binary).machine -ne $expectedMachine) {
        throw "$binary has an unexpected PE machine for $Platform."
    }
    Copy-Item -LiteralPath $binary -Destination $editorRuntimeDir -Force
    $binaryHashes[$name] = (Get-FileHash -LiteralPath $binary).Hash
}

if ($UpdateTrackedRuntime) {
    $runtimeDir = Join-Path $repoRoot "runtime"
    foreach ($name in @("Scintilla.dll", "Lexilla.dll")) {
        Copy-Item -LiteralPath (Join-Path $editorRuntimeDir $name) -Destination $runtimeDir -Force
    }
    Write-Host "Scintilla/Lexilla: эталонные runtime DLL обновлены явным запросом."
}

[ordered]@{
    platform = $Platform
    sha256 = $binaryHashes
    platformToolset = $PlatformToolset
    vcToolsVersion = $env:VCToolsVersion
    scintillaVersion = $scintillaVersion
    lexillaVersion = $lexillaVersion
} | ConvertTo-Json | Set-Content -LiteralPath $fingerprintPath -Encoding UTF8

Write-Host "Scintilla $scintillaVersion и Lexilla $lexillaVersion собраны в $editorRuntimeDir (universal Win7+)."
