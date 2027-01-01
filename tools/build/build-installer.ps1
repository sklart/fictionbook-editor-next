<# Builds NSIS from verified, prebuilt Core and Integration stages. #>
[CmdletBinding()]
param([string]$CoreDirectory, [string]$IntegrationDirectory, [string]$OutputDirectory, [string]$OutputFile,
    [ValidateSet('Win32','x64')][string]$Platform = 'Win32')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ArtifactTasks.ps1')
if (!(Test-FbeArtifactEntryActive -ExclusiveBuild -Kind Package -Arguments $PSBoundParameters)) {
    Invoke-FbeArtifactEntry -Path $PSCommandPath -Arguments $PSBoundParameters -Kind Package -ExclusiveBuild
    exit $LASTEXITCODE
}
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
if (-not $CoreDirectory) { $CoreDirectory = Join-Path $repoRoot 'out\stage\Core' }
if (-not $IntegrationDirectory) { $IntegrationDirectory = Join-Path $repoRoot 'out\stage\Integration' }
if (-not $OutputDirectory) { $OutputDirectory = Join-Path $repoRoot 'out\package\InstallerInput' }
& (Join-Path $repoRoot 'tools\version\sync-version.ps1')
& (Join-Path $repoRoot 'tools\localization\export-nsis-language-pack-plan.ps1')
& (Join-Path $repoRoot 'tools\localization\export-nsis-installer-fallbacks.ps1')
& (Join-Path $PSScriptRoot 'prepare-installer.ps1') -CoreDirectory $CoreDirectory -IntegrationDirectory $IntegrationDirectory -OutputDirectory $OutputDirectory
. (Join-Path $PSScriptRoot 'PeBinaryMetrics.ps1')
$expectedMachine = if ($Platform -eq 'x64') { '0x8664' } else { '0x014c' }
if ((Get-FbePeMetrics -Path (Join-Path $OutputDirectory 'FBE.exe')).machine -ne $expectedMachine) {
    throw "Installer payload architecture differs from $Platform."
}
$inputPath = (Resolve-Path -LiteralPath $OutputDirectory).Path
$hashes = @{}
foreach ($pair in @(@('FBE_SHELL_X86_SHA256','FBShell.dll'), @('FBE_SHELL_X64_SHA256','FBShell64.dll'), @('FBE_SCHEMA_SHA256','FBE.Sequence.propdesc'))) {
    $path = Join-Path $inputPath $pair[1]
    if (-not (Test-Path -LiteralPath $path -PathType Leaf) -or (Get-Item -LiteralPath $path).Length -eq 0) { throw "Missing or empty installer payload: $path" }
    $hashes[$pair[0]] = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
    if ($hashes[$pair[0]] -notmatch '^[0-9a-fA-F]{64}$') { throw "Invalid package SHA-256: $path" }
}
$installerDir = Join-Path $repoRoot 'packaging\nsis\Installer'
if (-not $OutputFile) {
    $versionText = Get-Content -LiteralPath (Join-Path $installerDir 'version.nsh') -Raw
    $version = [regex]::Match($versionText, '(?m)^!define PRODUCT_VER_NUM "([^"]+)"').Groups[1].Value
    if (-not $version) { throw 'PRODUCT_VER_NUM is missing from version.nsh.' }
    $outputPrefix = if ($Platform -eq 'x64') { 'out\x64' } else { 'out' }
    $architecture = $Platform.ToLowerInvariant()
    $OutputFile = Join-Path $repoRoot "$outputPrefix\artifacts\FictionBookEditorNext-$version-$architecture-setup.exe"
}
$OutputFile = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputFile)
New-Item -ItemType Directory -Path (Split-Path -Parent $OutputFile) -Force | Out-Null
$compiler = & (Join-Path $PSScriptRoot 'resolve-nsis.ps1')
$longestInputPath = (Get-ChildItem -LiteralPath $inputPath -Recurse -Force -File |
    ForEach-Object { $_.FullName.Length } | Measure-Object -Maximum).Maximum
$inputAlias = $null
try {
    $compilerInput = $inputPath
    # makensis File /r reads Win32 paths and fails at MAX_PATH even when
    # PowerShell can stage the same payload from a deeply nested checkout.
    if ($longestInputPath -ge 260) {
        $temporaryName = 'fbi-' + [Guid]::NewGuid().ToString('N').Substring(0, 8)
        $aliasPath = Join-Path ([IO.Path]::GetTempPath()) $temporaryName
        if ($aliasPath.Length + $longestInputPath - $inputPath.Length -ge 260) {
            # Only a short junction is external. All payload files remain in
            # the verified staging directory and finally removes the alias.
            $aliasPath = Join-Path (Join-Path $env:LOCALAPPDATA 'Temp') $temporaryName
            Assert-FbeArtifactPath $aliasPath
        }
        if ($aliasPath.Length + $longestInputPath - $inputPath.Length -ge 260) {
            throw 'The Windows temporary directory is too deeply nested for the NSIS payload.'
        }
        $inputAlias = (New-Item -ItemType Junction -Path $aliasPath -Target $inputPath).FullName
        $compilerInput = $inputAlias
        Write-Host 'Using a temporary short path for the verified NSIS payload.'
    }
    $arguments = @('/X!addincludedir ..\NSIS', '/X!addplugindir /x86-unicode ..\NSIS', "/DINPUTDIR=$compilerInput", "/DOUTPUTFILE=$OutputFile")
    foreach ($name in @('FBE_SHELL_X86_SHA256','FBE_SHELL_X64_SHA256','FBE_SCHEMA_SHA256')) { $arguments += "/D$name=$($hashes[$name])" }
    if ($Platform -eq 'x64') { $arguments += '/DFBE_PAYLOAD_X64' }
    $arguments += 'MakeInstaller.nsi'
    if (Test-Path -LiteralPath $OutputFile) { Remove-Item -LiteralPath $OutputFile -Force }
    Push-Location $installerDir
    try {
        & $compiler @arguments
        if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $OutputFile -PathType Leaf)) { throw "NSIS build failed (exit $LASTEXITCODE): $OutputFile" }
    }
    catch {
        if (Test-Path -LiteralPath $OutputFile) { Remove-Item -LiteralPath $OutputFile -Force }
        throw
    }
    finally { Pop-Location }
}
finally {
    if ($inputAlias) {
        # Non-recursive deletion removes the junction and preserves the payload.
        [IO.Directory]::Delete($inputAlias)
    }
}
Write-Host "Installer built: $OutputFile"
