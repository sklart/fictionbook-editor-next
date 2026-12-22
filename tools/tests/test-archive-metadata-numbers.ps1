[CmdletBinding()]
param([ValidateSet('Win32','x64')][string]$Platform = 'Win32')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
& (Join-Path $root 'tools\build\Import-VsDevEnvironment.ps1') -Arch $(if ($Platform -eq 'x64') { 'x64' } else { 'x86' }) -HostArch x64 -PlatformToolset v143 -VcVarsVersion 14.44
$prefix = if ($Platform -eq 'x64') { 'out/x64' } else { 'out' }
$out = Join-Path $root ("$prefix/tests/archive-metadata-numbers/" + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $out -Force | Out-Null
$exe = Join-Path $out 'archive-metadata-numbers-test.exe'
& cl.exe /nologo /EHsc /std:c++17 /MT /W4 /WX /utf-8 /Zc:wchar_t- /DUNICODE /D_UNICODE `
    "/external:I$root\third_party\wtl" /external:W0 "/I$root\src\fbe" "/Fo$out\\" `
    (Join-Path $PSScriptRoot 'archive-metadata-numbers-test.cpp') `
    (Join-Path $root 'src\fbe\document\ArchiveRecentDocuments.cpp') `
    (Join-Path $root 'src\fbe\recovery\RecoveryStore.cpp') `
    /link /SUBSYSTEM:CONSOLE ole32.lib oleaut32.lib shell32.lib "/OUT:$exe"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
. (Join-Path $root 'tools/build/PeBinaryMetrics.ps1')
$expected = if ($Platform -eq 'x64') { '0x8664' } else { '0x014c' }
if ((Get-FbePeMetrics -Path $exe).machine -ne $expected) { throw 'Archive metadata test executable has the wrong PE machine.' }
& $exe --installed $out
exit $LASTEXITCODE
