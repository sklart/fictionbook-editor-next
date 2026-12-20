[CmdletBinding()]
param([ValidateSet('Win32','x64')][string]$Platform = 'Win32')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$arch = if ($Platform -eq 'x64') { 'x64' } else { 'x86' }
. (Join-Path $root 'tools\build\Import-VsDevEnvironment.ps1') -Arch $arch -HostArch x64 -PlatformToolset v143 -VcVarsVersion 14.44
$output = Join-Path $root "out\tests\bounded-dialog-layout\$Platform"
New-Item -ItemType Directory -Path $output -Force | Out-Null
$exe = Join-Path $output 'bounded-dialog-layout-smoke.exe'
& cl.exe /nologo /EHsc /std:c++17 /W4 /WX /MT "/I$(Join-Path $root 'src')" "/Fo$output\" (Join-Path $PSScriptRoot 'bounded-dialog-layout-smoke.cpp') "/Fe$exe" /link user32.lib gdi32.lib comctl32.lib
if ($LASTEXITCODE -ne 0) { throw 'Dialog layout smoke compilation failed.' }
& $exe
if ($LASTEXITCODE -ne 0) { throw 'Dialog layout smoke failed.' }
