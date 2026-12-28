[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$LibmobiSource,
    [Parameter(Mandatory)][string]$ImportEpubDll,
    [Parameter(Mandatory)][string]$Python,
    [string]$ZlibSource,
    [ValidateSet('Win32', 'x64')][string]$Platform = 'Win32',
    [switch]$CompareExpanded
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../../..')).Path
$source = (Resolve-Path -LiteralPath $LibmobiSource).Path
$importer = (Resolve-Path -LiteralPath $ImportEpubDll).Path
$pythonPath = (Resolve-Path -LiteralPath $Python).Path
$zlib = if ($ZlibSource) {
    (Resolve-Path -LiteralPath $ZlibSource).Path
} else {
    Join-Path $root 'third_party/zlib'
}
if (!(Test-Path -LiteralPath (Join-Path $zlib 'CMakeLists.txt'))) {
    throw 'The pinned zlib submodule must be available to build the prototype.'
}
$out = Join-Path $root "out/prototypes/import-mobi/$Platform"
$run = Join-Path $out ([Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force $run | Out-Null

function Invoke-Checked {
    param([string]$Program, [string[]]$Arguments)
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "$Program exited with code $LASTEXITCODE."
    }
}

$vsBuild = @{
    Arch = if ($Platform -eq 'Win32') { 'x86' } else { 'x64' }
    HostArch = 'x64'
    PlatformToolset = 'v143'
}
& (Join-Path $root 'tools/build/Import-VsDevEnvironment.ps1') @vsBuild

$cmake = (Get-Command cmake.exe).Source
$zlibBuild = Join-Path $out 'zlib'
$mobiBuild = Join-Path $out 'libmobi'
$generator = @('-G', 'Visual Studio 17 2022', '-A', $Platform,
    '-T', 'v143,version=14.44.35207', '-DCMAKE_SYSTEM_VERSION=6.1')
Invoke-Checked $cmake (@('-S', $zlib, '-B', $zlibBuild) + $generator +
    @('-DZLIB_BUILD_SHARED=OFF', '-DZLIB_BUILD_STATIC=ON', '-DZLIB_BUILD_TESTING=OFF',
      '-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL'))
Invoke-Checked $cmake @('--build', $zlibBuild, '--config', 'Release', '--target', 'zlibstatic')
Invoke-Checked $cmake (@('-S', $source, '-B', $mobiBuild) + $generator +
    @('-DUSE_ENCRYPTION=OFF', '-DUSE_XMLWRITER=ON', '-DUSE_LIBXML2=OFF',
      '-DUSE_ZLIB=ON', '-DBUILD_SHARED_LIBS=ON', '-DCMAKE_C_FLAGS=/D_WIN32_WINNT=0x0601',
      '-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL',
      "-DZLIB_INCLUDE_DIR=$zlib", "-DZLIB_LIBRARY=$zlibBuild/Release/libzs.lib"))
Invoke-Checked $cmake @('--build', $mobiBuild, '--config', 'Release', '--target', 'mobi')

$dll = Join-Path $mobiBuild 'src/Release'
$header = Get-Content -LiteralPath (Join-Path $source 'src/mobi.h') -Raw
$header.Replace('__declspec(dllexport)', '__declspec(dllimport)') |
    Set-Content -LiteralPath (Join-Path $dll 'mobi.h') -Encoding utf8NoBOM
$compiler = (Get-Command cl.exe).Source
$driver = Join-Path $dll 'mobi-convert-smoke.exe'
$buildArguments = @('/nologo', '/std:c++17', '/utf-8', '/EHsc', '/W4', '/WX', '/O2', '/MD',
    "/I$dll", "/Fo$run\")
$driverDefinitions = @()
if ($CompareExpanded) {
    $driverDefinitions += '/DFBE_EPUB_DIRECTORY_PROTOTYPE'
}
$sourceFiles = @((Join-Path $root 'src/import-mobi/MobiFormatProbe.cpp'),
    (Join-Path $root 'src/import-mobi/MobiPackage.cpp'))
Invoke-Checked $compiler ($buildArguments + $driverDefinitions + @("/I$zlib", "/Fe$driver") + $sourceFiles + @(
    (Join-Path $root 'src/import-mobi/MobiConversion.cpp'), (Join-Path $PSScriptRoot 'convert.cpp'),
    '/link', '/SUBSYSTEM:CONSOLE,6.01', (Join-Path $dll 'mobi.lib'),
    (Join-Path $zlibBuild 'Release/libzs.lib'), 'ole32.lib', 'oleaut32.lib'))
Invoke-Checked $pythonPath @((Join-Path $PSScriptRoot 'make-fixtures.py'), "$run/fixtures")
$limitsTest = Join-Path $dll 'mobi-package-limits-test.exe'
Invoke-Checked $compiler ($buildArguments + @("/Fe$limitsTest") + $sourceFiles + @(
    (Join-Path $root 'tools/tests/mobi-package-limits-test.cpp'),
    '/link', '/SUBSYSTEM:CONSOLE,6.01', (Join-Path $dll 'mobi.lib')))
Invoke-Checked $limitsTest @("$run/fixtures/palm.pdb")
Invoke-Checked $pythonPath @((Join-Path $PSScriptRoot 'check-bridge.py'),
    '--driver', $driver, '--importer', $importer, '--fixtures', "$run/fixtures",
    '--schema', (Join-Path $root 'runtime/FictionBook.xsd'), '--output', "$run/result")
Write-Host "Smoke report saved in $run/result/observations.json"
if ($CompareExpanded) {
    Invoke-Checked $pythonPath @((Join-Path $PSScriptRoot 'check-bridge.py'),
        '--driver', $driver, '--importer', $importer, '--fixtures', "$run/fixtures",
        '--schema', (Join-Path $root 'runtime/FictionBook.xsd'), '--output', "$run/expanded", '--expanded')
    Write-Host "Expanded package smoke report saved in $run/expanded/observations.json"
}
