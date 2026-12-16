[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateSet('clang-tidy','cppcheck')][string]$Tool,
    [ValidateSet('Win32','x64')][string]$Platform = 'Win32',
    [string[]]$Component,
    [string[]]$File,
    [string]$Baseline,
    [string]$OutputDirectory,
    [switch]$UseExistingBuild,
    [switch]$FailOnNew
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
if (!$OutputDirectory) {
    $relative = if ($Platform -eq 'x64') { "out/x64/tests/static-analysis/$Tool" } else { "out/tests/static-analysis/$Tool" }
    $OutputDirectory = Join-Path $root $relative
}
if ($FailOnNew -and !$Baseline) { throw 'Specify an approved baseline to enforce new serious findings.' }
$output = (New-Item -ItemType Directory -Force $OutputDirectory).FullName
$database = Join-Path $output 'compilation'
$typeLibraries = Join-Path $database 'type-libraries'
if (!$UseExistingBuild) {
    & pwsh -NoLogo -NoProfile -File (Join-Path $root 'tools/build/build.ps1') -Configuration Release -Platform $Platform -SkipVersionSync -SkipUpx
    if ($LASTEXITCODE) { throw "$Platform Release build failed with exit $LASTEXITCODE." }
}
$arch = if ($Platform -eq 'x64') { 'x64' } else { 'x86' }
& (Join-Path $root 'tools/build/Import-VsDevEnvironment.ps1') -Arch $arch -PlatformToolset v143 -VcVarsVersion '14.44'
& (Join-Path $root 'tools/build/prepare-ubsan-type-libraries.ps1') -OutputDirectory $typeLibraries -Platform $Platform
if ($LASTEXITCODE) { throw 'Could not generate the COM headers for Clang.' }
$llvm = & (Join-Path $PSScriptRoot 'prepare-tool.ps1') -Tool llvm
$clang = Join-Path $llvm 'bin/clang-cl.exe'
$options = @()
foreach ($name in $Component) { $options += @('--component', $name) }
foreach ($path in $File) { $options += @('--file', $path.Replace('\','/')) }
& python (Join-Path $PSScriptRoot 'export_compdb.py') --root $root --tracking (Join-Path $root 'build/obj') --output $database --type-libraries $typeLibraries --clang $clang --platform $Platform @options
if ($LASTEXITCODE) { throw "Compilation database export failed with exit $LASTEXITCODE." }
$executable = if ($Tool -eq 'clang-tidy') { Join-Path $llvm 'bin/clang-tidy.exe' } else {
    $cppcheck = & (Join-Path $PSScriptRoot 'prepare-tool.ps1') -Tool cppcheck
    Join-Path $cppcheck 'cppcheck.exe'
}
$options = @()
if (!$Component -and !$File) { $options += '--full' }
if ($Baseline) { $options += @('--baseline', (Resolve-Path -LiteralPath $Baseline).Path) }
if ($FailOnNew) { $options += '--fail-on-new' }
& python (Join-Path $PSScriptRoot 'static_analysis.py') --tool $Tool --platform $Platform --root $root --executable $executable --database $database --output $output @options
$result = $LASTEXITCODE
if ($env:GITHUB_STEP_SUMMARY -and (Test-Path -LiteralPath (Join-Path $output 'summary.md'))) {
    Get-Content -LiteralPath (Join-Path $output 'summary.md') | Add-Content -LiteralPath $env:GITHUB_STEP_SUMMARY -Encoding utf8
}
exit $result
