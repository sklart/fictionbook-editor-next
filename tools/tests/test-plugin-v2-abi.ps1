[CmdletBinding()] param([ValidateSet('Win32','x64')][string]$Platform = 'Win32', [string]$Configuration = 'Release')
$ErrorActionPreference = 'Stop'; $root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
& (Join-Path $root 'tools\build\Import-VsDevEnvironment.ps1') -Arch $(if ($Platform -eq 'x64') { 'x64' } else { 'x86' }) -HostArch x64 -PlatformToolset v143
$apiDirectory = & (Join-Path $PSScriptRoot 'ensure-fbe-api.ps1') -Configuration $Configuration -Platform $Platform
$out = Join-Path $root "out\tests\plugin-v2\$Platform\$Configuration"; New-Item -ItemType Directory -Force $out | Out-Null
& cl.exe /nologo /EHsc /std:c++14 /utf-8 /DUNICODE /D_UNICODE "/I$apiDirectory" /LD "/Fo$out\\" "/Fd$out\plugin-v2-fixture.pdb" (Join-Path $PSScriptRoot 'plugin-v2-fixture.cpp') (Join-Path $apiDirectory 'FBE_i.c') /link oleaut32.lib "/OUT:$out\plugin-v2-fixture.dll" "/IMPLIB:$out\plugin-v2-fixture.lib" "/PDB:$out\plugin-v2-fixture-link.pdb"
if ($LASTEXITCODE -ne 0) { throw 'Synthetic Plugin API v2 fixture did not compile.' }
& cl.exe /nologo /EHsc /std:c++14 /utf-8 /DUNICODE /D_UNICODE "/I$apiDirectory" "/Fo$out\\" "/Fd$out\plugin-v2-abi-harness.pdb" (Join-Path $PSScriptRoot 'plugin-v2-abi-harness.cpp') (Join-Path $apiDirectory 'FBE_i.c') /link ole32.lib oleaut32.lib "/OUT:$out\plugin-v2-abi-harness.exe" "/PDB:$out\plugin-v2-abi-harness-link.pdb"
if ($LASTEXITCODE -ne 0) { throw 'Plugin API v2 ABI harness did not compile.' }
& "$out\plugin-v2-abi-harness.exe" "$out\plugin-v2-fixture.dll"
if ($LASTEXITCODE -ne 0) { throw "Plugin API v2 ABI harness failed with exit code $LASTEXITCODE." }
