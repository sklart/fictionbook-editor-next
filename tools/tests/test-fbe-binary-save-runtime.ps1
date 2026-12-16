[CmdletBinding()]
param([ValidateSet('Win32','x64')][string]$Platform = 'Win32')

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$arch = if ($Platform -eq 'x64') { 'x64' } else { 'x86' }
$outputPrefix = if ($Platform -eq 'x64') { 'out/x64' } else { 'out' }
& (Join-Path $repoRoot 'tools\build\Import-VsDevEnvironment.ps1') -Arch $arch -HostArch x64

$testDir = Join-Path $repoRoot "$outputPrefix/tests/binary-file-save-runtime"
$testExe = Join-Path $testDir 'binary-file-save-runtime.exe'
New-Item -ItemType Directory -Path $testDir -Force | Out-Null

& cl.exe /nologo /EHsc /std:c++17 /utf-8 /DUNICODE /D_UNICODE /MT /W4 `
    "/I$(Join-Path $repoRoot 'src\fbe')" `
    "/Fo$testDir\\" (Join-Path $PSScriptRoot 'binary-file-save-runtime.cpp') `
    "/Fe$testExe" /link /SUBSYSTEM:CONSOLE
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

& $testExe
if ($LASTEXITCODE -ne 0) { throw "Runtime-тест BinaryFileSave завершился с кодом $LASTEXITCODE." }
Write-Host 'Runtime-тест атомарного сохранения binary прошёл успешно.'
