[CmdletBinding()]
param([ValidateSet('Win32','x64')][string]$Platform = 'Win32')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$platformPath = if ($Platform -eq 'x64') { 'x64\' } else { '' }
& (Join-Path $root 'tools\build\Import-VsDevEnvironment.ps1') -Arch $(if ($Platform -eq 'x64') { 'x64' } else { 'x86' }) -HostArch x64
$out = Join-Path $root "out\$($platformPath)tests"; New-Item -ItemType Directory -Force -Path $out | Out-Null
$exe = Join-Path $out 'archive-zip-functional-test.exe'
$includes = @("/I$root\src\fbe", "/I$root\third_party\wtl", "/I$root\build\libarchive\install\$($platformPath)Release\include")
$sources = @("$PSScriptRoot\archive-zip-functional-test.cpp", "$root\src\fbe\archive\ArchiveReader.cpp", "$root\src\fbe\archive\ZipArchiveWriter.cpp")
& cl.exe /nologo /EHsc /std:c++17 /MT /DUNICODE /D_UNICODE /DWIN32 "/Fo$out\\" @includes $sources "/Fe$exe" "/link" "/LIBPATH:$root\build\libarchive\install\$($platformPath)Release\lib" "/LIBPATH:$root\build\zlib\install\$($platformPath)Release\lib" archive.lib zs.lib xmllite.lib
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $exe
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
Write-Host 'Archive ZIP functional test passed.'
