<# Executes the production TemplateResolver and SupportsEmbeddedImages helpers. #>
[CmdletBinding()]
param([ValidateSet('Win32','x64')][string]$Platform = 'Win32')
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$arch = if ($Platform -eq 'x64') { 'x64' } else { 'x86' }
$outputPrefix = if ($Platform -eq 'x64') { 'out/x64' } else { 'out' }
. (Join-Path $repoRoot 'tools\build\Import-VsDevEnvironment.ps1') -Arch $arch -HostArch x64 -PlatformToolset v143
$compiler = Join-Path $env:VCToolsInstallDir "bin/Hostx64/$arch/cl.exe"
if (-not (Test-Path -LiteralPath $compiler)) { throw "v143 compiler is not available: $compiler" }
$out = Join-Path $repoRoot "$outputPrefix/tests/export-html-template-resolver-native"
New-Item -ItemType Directory -Force -Path $out | Out-Null
$source = Join-Path $PSScriptRoot 'export-html-template-resolver-test.cpp'
$exe = Join-Path $out 'export-html-template-resolver-test.exe'
& $compiler /nologo /EHsc /std:c++17 /utf-8 /DUNICODE /D_UNICODE /MD /W3 "/I$repoRoot\src\export-html" "/I$repoRoot\third_party" "/Fo:$out\\" $source (Join-Path $repoRoot 'src\export-html\Utils.cpp') "/Fe:$exe" /link ole32.lib oleaut32.lib comsuppw.lib comdlg32.lib
if ($LASTEXITCODE -ne 0) { throw 'Native ExportHTML template resolver test did not compile.' }
& $exe
if ($LASTEXITCODE -ne 0) { throw "Native ExportHTML template resolver test failed: $LASTEXITCODE" }
Write-Host 'Native ExportHTML template resolver regression passed.'
