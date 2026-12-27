<# Builds the pinned libmobi and matching zlib for ImportMOBI. #>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$SourceArchive,
    [ValidateSet('Win32', 'x64')][string]$Platform = 'Win32',
    [string]$ZlibSource
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$archive = (Resolve-Path -LiteralPath $SourceArchive).Path
$expected = '78826d161c02ce93ff1cd62838b4d749df754f52185474b82e4093badf4689c1'
if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $expected) {
    throw 'The archive does not match the pinned libmobi 0.12 source.'
}
$zlib = if ($ZlibSource) {
    (Resolve-Path -LiteralPath $ZlibSource).Path
} else {
    Join-Path $root 'third_party/zlib'
}
if (!(Test-Path -LiteralPath (Join-Path $zlib 'CMakeLists.txt'))) {
    throw 'The pinned zlib submodule must be available.'
}
$zlibPin = & git -C $root rev-parse 'HEAD:third_party/zlib'
if ($LASTEXITCODE -ne 0) { throw 'Cannot read the zlib pin.' }
$zlibHead = & git -C $zlib rev-parse HEAD
if ($LASTEXITCODE -ne 0 -or $zlibHead -ne $zlibPin) { throw 'zlib must match the repository pin.' }

function Invoke-Checked {
    param([string]$Program, [string[]]$Arguments)
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "$Program exited with code $LASTEXITCODE."
    }
}

$vs = & (Join-Path $PSScriptRoot 'Resolve-VsCmake.ps1') -PlatformToolset v143
$build = Join-Path $root "build/libmobi/$Platform/Release"
$install = Join-Path $root "build/libmobi/install/$Platform/Release"
$source = Join-Path $build 'source'
New-Item -ItemType Directory -Force $source, "$install/include", "$install/lib", "$install/bin" | Out-Null
Invoke-Checked tar.exe @('-xzf', $archive, '-C', $source)
$upstream = Join-Path $source 'libmobi-0.12'
$zlibBuild = Join-Path $build 'zlib'
$mobiBuild = Join-Path $build 'mobi'
$generator = @('-G', $vs.Generator, '-A', $Platform, '-T', $vs.GeneratorToolset,
    "-DCMAKE_GENERATOR_INSTANCE=$($vs.GeneratorInstance)", '-DCMAKE_SYSTEM_VERSION=6.1',
    '-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL')
Invoke-Checked $vs.CMake (@('-S', $zlib, '-B', $zlibBuild) + $generator +
    @('-DZLIB_BUILD_SHARED=OFF', '-DZLIB_BUILD_STATIC=ON', '-DZLIB_BUILD_TESTING=OFF'))
Invoke-Checked $vs.CMake @('--build', $zlibBuild, '--config', 'Release', '--target', 'zlibstatic')
Invoke-Checked $vs.CMake (@('-S', $upstream, '-B', $mobiBuild) + $generator +
    @('-DUSE_ENCRYPTION=OFF', '-DUSE_XMLWRITER=ON', '-DUSE_LIBXML2=OFF',
      '-DUSE_ZLIB=ON', '-DBUILD_SHARED_LIBS=ON', '-DCMAKE_C_FLAGS=/D_WIN32_WINNT=0x0601',
      "-DZLIB_INCLUDE_DIR=$zlib", "-DZLIB_LIBRARY=$zlibBuild/Release/libzs.lib"))
Invoke-Checked $vs.CMake @('--build', $mobiBuild, '--config', 'Release', '--target', 'mobi')

$dll = Join-Path $mobiBuild 'src/Release'
$header = Get-Content -LiteralPath (Join-Path $upstream 'src/mobi.h') -Raw
$header.Replace('__declspec(dllexport)', '__declspec(dllimport)') |
    Set-Content -LiteralPath (Join-Path $install 'include/mobi.h') -Encoding utf8NoBOM
Copy-Item -LiteralPath "$zlib/zlib.h", "$zlib/zconf.h" -Destination "$install/include" -Force
Copy-Item -LiteralPath "$dll/mobi.lib", "$zlibBuild/Release/libzs.lib" -Destination "$install/lib" -Force
Copy-Item -LiteralPath "$dll/mobi.dll" -Destination "$install/bin" -Force
Copy-Item -LiteralPath "$upstream/COPYING" -Destination "$install/libmobi-COPYING.txt" -Force
Write-Host "libmobi SDK ($Platform) $install"
