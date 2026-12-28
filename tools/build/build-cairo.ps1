<# Prepare the MSVC Cairo PDF/DirectWrite SDK used by ExportPDF. #>
[CmdletBinding()]
param(
    [ValidateSet('Win32', 'x64')][string]$Platform = 'Win32',
    [string]$CairoArchive,
    [string]$PixmanArchive,
    [string]$ZlibSource,
    [string]$Python = 'python',
    [string]$MesonTools = $env:FBE_PDF_MESON_TOOLS
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$area = Join-Path $root 'build/cairo'
$cairoPin = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'cairo-source.json') -Raw | ConvertFrom-Json
$pixmanPin = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'pixman-source.json') -Raw | ConvertFrom-Json
$mesonVersion = (Get-Content -LiteralPath (Join-Path $PSScriptRoot 'pdf-build-tools.json') -Raw | ConvertFrom-Json).meson
$cairoVersion = $cairoPin.version
$pixmanVersion = $pixmanPin.version

function Invoke-PdfBuildCommand {
    param([string]$Program, [string[]]$Arguments)
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program exited with code $LASTEXITCODE." }
}

function Resolve-PdfSourceArchive {
    param([string]$Path, $Pin)
    $name = $Pin.archive
    if (!$Path) {
        $cache = Join-Path $area 'downloads'
        $Path = Join-Path $cache $Name
        if (!(Test-Path -LiteralPath $Path -PathType Leaf)) {
            New-Item -ItemType Directory -Force $cache | Out-Null
            $temporary = Join-Path $cache ([Guid]::NewGuid().ToString('N'))
            try {
                Invoke-WebRequest -Uri $Pin.url -OutFile $temporary -TimeoutSec 120
                if ((Get-FileHash -LiteralPath $temporary -Algorithm SHA256).Hash -ne $Pin.sha256) {
                    throw "SHA256 mismatch for downloaded $Name."
                }
                [IO.File]::Move($temporary, $Path, $true)
            }
            finally {
                if (Test-Path -LiteralPath $temporary -PathType Leaf) { Remove-Item -LiteralPath $temporary }
            }
        }
    }
    $resolved = (Resolve-Path -LiteralPath $Path).Path
    if ((Get-FileHash -LiteralPath $resolved -Algorithm SHA256).Hash -ne $Pin.sha256) {
        throw "SHA256 mismatch for $Name ($resolved)."
    }
    return $resolved
}

$cairo = Resolve-PdfSourceArchive $CairoArchive $cairoPin
$pixman = Resolve-PdfSourceArchive $PixmanArchive $pixmanPin
$zlib = if ($ZlibSource) { (Resolve-Path -LiteralPath $ZlibSource).Path } else { Join-Path $root 'third_party/zlib' }
if (!(Test-Path -LiteralPath (Join-Path $zlib 'CMakeLists.txt') -PathType Leaf)) {
    throw 'The pinned zlib submodule must be available.'
}
$zlibPin = & git -C $root rev-parse 'HEAD:third_party/zlib'
if ($LASTEXITCODE -ne 0) { throw 'Cannot read the zlib pin.' }
$zlibHead = & git -C $zlib rev-parse HEAD
if ($LASTEXITCODE -ne 0 -or $zlibHead -ne $zlibPin) { throw 'zlib must match the repository pin.' }

if (!$MesonTools) {
    $MesonTools = Join-Path $area "tools/$Platform/meson-$mesonVersion"
    if (!(Test-Path -LiteralPath (Join-Path $MesonTools 'mesonbuild/mesonmain.py') -PathType Leaf)) {
        Invoke-PdfBuildCommand $Python @('-m', 'pip', 'install', '--disable-pip-version-check',
            '--only-binary=:all:', '--no-deps', '--target', $MesonTools, "meson==$mesonVersion")
    }
}
$MesonTools = (Resolve-Path -LiteralPath $MesonTools).Path
$arch = if ($Platform -eq 'x64') { 'x64' } else { 'x86' }
. (Join-Path $PSScriptRoot 'Import-VsDevEnvironment.ps1') -Arch $arch -PlatformToolset v143 -VcVarsVersion 14.44
$vs = & (Join-Path $PSScriptRoot 'Resolve-VsCmake.ps1') -PlatformToolset v143
$ninja = Join-Path $env:VSINSTALLDIR 'Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe'
if (!(Test-Path -LiteralPath $ninja -PathType Leaf)) { throw "Visual Studio Ninja not found: $ninja" }

$sourcePin = "$($cairoPin.sha256.Substring(0,6))-$($pixmanPin.sha256.Substring(0,6))-$($zlibPin.Substring(0,6))"
$work = Join-Path $area "$Platform/$sourcePin"
$source = Join-Path $work "cairo-$cairoVersion"
$build = Join-Path $work "msvc-$env:VCToolsVersion"
$zlibBuild = Join-Path $work "zlib-$env:VCToolsVersion"
$sdk = Join-Path $area "install/$Platform/Release"
New-Item -ItemType Directory -Force $work | Out-Null
if (!(Test-Path -LiteralPath (Join-Path $source 'subprojects/pixman/meson.build') -PathType Leaf)) {
    $extract = Join-Path $work ([Guid]::NewGuid().ToString('N').Substring(0, 10))
    New-Item -ItemType Directory -Force $extract | Out-Null
    Invoke-PdfBuildCommand tar.exe @('-xf', $cairo, '-C', $extract)
    $prepared = Join-Path $extract "cairo-$cairoVersion"
    $subprojects = Join-Path $prepared 'subprojects'
    # Upstream CI definitions contain Unix symlinks and are unused by Meson.
    Invoke-PdfBuildCommand tar.exe @('-xzf', $pixman, "--exclude=pixman-$pixmanVersion/.gitlab-ci.d", '-C', $subprojects)
    Move-Item -LiteralPath "$subprojects/pixman-$pixmanVersion" -Destination "$subprojects/pixman"
    [IO.Directory]::Move($prepared, $source)
    Remove-Item -LiteralPath $extract
}

Invoke-PdfBuildCommand $vs.CMake @('-S', $zlib, '-B', $zlibBuild, '-G', $vs.Generator, '-A', $Platform,
    '-T', $vs.GeneratorToolset, "-DCMAKE_GENERATOR_INSTANCE=$($vs.GeneratorInstance)", '-DCMAKE_SYSTEM_VERSION=6.1',
    '-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL', '-DZLIB_BUILD_SHARED=OFF', '-DZLIB_BUILD_STATIC=ON',
    '-DZLIB_BUILD_TESTING=OFF')
Invoke-PdfBuildCommand $vs.CMake @('--build', $zlibBuild, '--config', 'Release', '--target', 'zlibstatic')

$zlibInclude = $zlib.Replace('\', '/').Replace("'", "\'")
$zlibLibrary = (Join-Path $zlibBuild 'Release/libzs.lib').Replace('\', '/').Replace("'", "\'")
$subproject = Join-Path $source 'subprojects/zlib'
New-Item -ItemType Directory -Force $subproject | Out-Null
foreach ($name in 'pixman', 'zlib') {
    $wrap = Join-Path $source "subprojects/$name.wrap"
    $original = Get-Content -LiteralPath $wrap -Raw
    $local = $original -replace '(?m)^directory\s*=[^\r\n]*', "directory = $name"
    if ($local -cne $original) {
        Set-Content -LiteralPath $wrap -Value $local -NoNewline -Encoding utf8NoBOM
    }
}
$shim = @"
project('zlib', 'c', version: '1.4')
zlib_dep = declare_dependency(compile_args: ['-I$zlibInclude'], link_args: ['$zlibLibrary'])
"@
$shimPath = Join-Path $subproject 'meson.build'
if (!(Test-Path -LiteralPath $shimPath -PathType Leaf) -or (Get-Content -LiteralPath $shimPath -Raw) -cne $shim) {
    Set-Content -LiteralPath $shimPath -Value $shim -NoNewline -Encoding utf8NoBOM
}

$oldPythonPath = $env:PYTHONPATH
$oldPath = $env:Path
$oldCc = $env:CC
$oldCxx = $env:CXX
try {
    $env:PYTHONPATH = $MesonTools
    $env:Path = "$(Split-Path -Parent $ninja);$oldPath"
    $env:CC = 'cl'
    $env:CXX = 'cl'
    $meson = @('-m', 'mesonbuild.mesonmain')
    $version = & $Python @meson --version
    if ($LASTEXITCODE -ne 0 -or $version -ne $mesonVersion) { throw "Expected Meson $mesonVersion, got $version." }
    $setup = $meson + @('setup', $build, $source, '--wrap-mode=nodownload',
        '--force-fallback-for=zlib,pixman-1', '--buildtype=release', '--default-library=shared',
        '-Dpixman:default_library=static', '-Db_vscrt=md', '-Dc_args=/D_WIN32_WINNT=0x0601',
        '-Dcpp_args=/D_WIN32_WINNT=0x0601', '-Dauto_features=disabled', '-Ddwrite=enabled', '-Dzlib=enabled')
    if (Test-Path -LiteralPath (Join-Path $build 'meson-private/coredata.dat') -PathType Leaf) {
        $setup += '--reconfigure'
    }
    Invoke-PdfBuildCommand $Python $setup
    Invoke-PdfBuildCommand $Python ($meson + @('compile', '-C', $build, '-j', '4', 'cairo'))
}
finally {
    $env:PYTHONPATH = $oldPythonPath
    $env:Path = $oldPath
    $env:CC = $oldCc
    $env:CXX = $oldCxx
}

New-Item -ItemType Directory -Force "$sdk/include", "$sdk/lib", "$sdk/bin", "$sdk/licenses" | Out-Null
foreach ($header in 'cairo.h', 'cairo-version.h', 'cairo-deprecated.h', 'cairo-pdf.h', 'cairo-dwrite.h') {
    Copy-Item -LiteralPath (Join-Path $source "src/$header") -Destination "$sdk/include" -Force
}
Copy-Item -LiteralPath "$build/src/cairo-features.h" -Destination "$sdk/include" -Force
Copy-Item -LiteralPath "$build/src/cairo-2.dll" -Destination "$sdk/bin" -Force
$libraries = @(Get-ChildItem -LiteralPath "$build/src" -File -Filter '*cairo*.lib')
if ($libraries.Count -ne 1) { throw "Expected one Cairo import library under $build/src." }
Copy-Item -LiteralPath $libraries[0].FullName -Destination "$sdk/lib/cairo.lib" -Force
Copy-Item -LiteralPath "$source/COPYING" -Destination "$sdk/licenses/Cairo-COPYING.txt" -Force
Copy-Item -LiteralPath "$source/COPYING-LGPL-2.1" -Destination "$sdk/licenses/Cairo-LGPL-2.1.txt" -Force
Copy-Item -LiteralPath "$source/COPYING-MPL-1.1" -Destination "$sdk/licenses/Cairo-MPL-1.1.txt" -Force
Copy-Item -LiteralPath "$source/subprojects/pixman/COPYING" -Destination "$sdk/licenses/Pixman.txt" -Force
Copy-Item -LiteralPath "$zlib/LICENSE" -Destination "$sdk/licenses/zlib.txt" -Force
Write-Host "Cairo PDF SDK ($Platform) $sdk"
