[CmdletBinding()]
param(
    [ValidateSet('Win32', 'x64')][string]$Platform = 'x64',
    [ValidateSet('None', 'Address', 'Undefined')][string]$Sanitizer = 'None',
    [string]$LlvmRoot
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$arch = if ($Platform -eq 'Win32') { 'x86' } else { 'x64' }
. (Join-Path $root 'tools/build/Import-VsDevEnvironment.ps1') -Arch $arch -HostArch x64 -PlatformToolset v143 -VcVarsVersion 14.44
$out = Join-Path $root "out/tests/smart-spellcheck/$Platform/$Sanitizer"
New-Item -ItemType Directory -Force $out | Out-Null
$exe = Join-Path $out 'smart-spellcheck-test.exe'
$flags = @('/nologo', '/W4', '/WX', '/EHsc', '/std:c++17', '/utf-8', '/Zc:wchar_t-', '/O2', '/MT')
$compiler = 'cl.exe'
switch ($Sanitizer) {
    Address {
        $flags += @('/fsanitize=address', '/Zi', '/D_DISABLE_VECTOR_ANNOTATION', '/D_DISABLE_STRING_ANNOTATION')
        $runtime = if ($Platform -eq 'Win32') { 'i386' } else { 'x86_64' }
        Copy-Item (Join-Path $env:VCToolsInstallDir "bin/HostX64/$arch/clang_rt.asan_dynamic-$runtime.dll") -Destination $out
    }
    Undefined {
        if ($LlvmRoot) { $compiler = Join-Path $LlvmRoot 'bin/clang-cl.exe' }
        else { $compiler = 'clang-cl.exe' }
        $target = if ($Platform -eq 'Win32') { 'i686' } else { 'x86_64' }
        $flags += @("--target=$target-pc-windows-msvc", '-fsanitize=undefined', '-fsanitize-trap=undefined', '-fno-sanitize-recover=all')
    }
}
& $compiler @flags "/Fo$out/smart-spellcheck-test.obj" "/Fd$out/smart-spellcheck-test.pdb" "/Fe$exe" (Join-Path $PSScriptRoot 'smart-spellcheck-test.cpp')
if ($LASTEXITCODE -ne 0) { throw "Smart Spellcheck compilation failed ($Platform, $Sanitizer)." }
& $exe
if ($LASTEXITCODE -ne 0) { throw "Smart Spellcheck tests failed ($Platform, $Sanitizer)." }
