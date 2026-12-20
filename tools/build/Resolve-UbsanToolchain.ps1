[CmdletBinding()]
param([string]$LlvmRoot, [ValidateSet('Win32','x64')][string]$Platform = 'Win32')
$ErrorActionPreference = 'Stop'
$runtimeArch = if ($Platform -eq 'x64') { 'x86_64' } else { 'i386' }
$target = if ($Platform -eq 'x64') { 'x86_64-pc-windows-msvc' } else { 'i686-pc-windows-msvc' }
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$explicit = if($LlvmRoot) { $LlvmRoot } else { $env:FBE_LLVM_ROOT }
$candidates = @()
if($explicit) { $candidates += Join-Path $explicit 'bin/clang-cl.exe' }
else {
    $llvmCaches = @(Get-ChildItem (Join-Path $root 'out/tools') -Directory -Filter 'llvm-*' -ErrorAction SilentlyContinue | Sort-Object Name -Descending)
    if([Environment]::Is64BitOperatingSystem) {
        $pin = (Get-Content -Raw (Join-Path $root 'tools/quality/toolchain.json') | ConvertFrom-Json).llvm
        $native = "out/tools/engineering-quality/llvm-$($pin.version)-$($pin.sha256.Substring(0,12))"
        $candidates += Join-Path $root "$native/bin/clang-cl.exe"
        foreach($cache in $llvmCaches) { $candidates += Join-Path $cache.FullName 'win64/bin/clang-cl.exe' }
    }
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
    if(Test-Path $vswhere) {
        foreach($vs in @(& $vswhere -all -products '*' -property installationPath)) {
            $candidates += Join-Path $vs 'VC/Tools/Llvm/x64/bin/clang-cl.exe'
            $candidates += Join-Path $vs 'VC/Tools/Llvm/bin/clang-cl.exe'
        }
    }
    $candidates += Join-Path $env:ProgramFiles 'LLVM/bin/clang-cl.exe'
    $candidates += @(Get-Command clang-cl.exe -All -ErrorAction SilentlyContinue | ForEach-Object Source)
    foreach($cache in $llvmCaches) {
        $candidates += Join-Path $cache.FullName 'win32/bin/clang-cl.exe'
    }
}
$reasons = @()
foreach($compiler in @($candidates | Select-Object -Unique)) {
    if(-not (Test-Path -LiteralPath $compiler -PathType Leaf)) { continue }
    $compiler = (Resolve-Path -LiteralPath $compiler).Path
    $versionText = (& $compiler --version 2>&1) -join "`n"
    if($LASTEXITCODE -ne 0 -or $versionText -notmatch 'clang version (\d+\.\d+\.\d+)') { $reasons += "$compiler : no clang version"; continue }
    $version = $Matches[1]
    if([version]$version -lt [version]'21.1.8') { $reasons += "$compiler : LLVM $version predates the supported 21.1.8 baseline"; continue }
    $resource = ((& $compiler -print-resource-dir 2>&1) -join '').Trim()
    $runtime = Join-Path $resource "lib/windows/clang_rt.ubsan_standalone-$runtimeArch.lib"
    $cxx = Join-Path $resource "lib/windows/clang_rt.ubsan_standalone_cxx-$runtimeArch.lib"
    $symbolizer = Join-Path (Split-Path $compiler) 'llvm-symbolizer.exe'
    $linker = Join-Path (Split-Path $compiler) 'lld-link.exe'
    if(-not (Test-Path -LiteralPath $runtime) -or -not (Test-Path -LiteralPath $cxx) -or -not (Test-Path -LiteralPath $symbolizer) -or -not(Test-Path -LiteralPath $linker)) {
        $reasons += "$compiler : missing native $runtimeArch UBSan runtime, symbolizer or lld-link in $resource"; continue
    }
    $llvmText=(& $symbolizer --version 2>&1) -join "`n"
    if($LASTEXITCODE -ne 0 -or $llvmText -notmatch 'LLVM version (\d+\.\d+\.\d+)' -or $Matches[1] -ne $version) { $reasons += "$compiler : compiler/symbolizer LLVM version mismatch"; continue }
    $linkerText=(& $linker --version 2>&1) -join "`n"
    if($LASTEXITCODE -ne 0 -or $linkerText -notmatch 'LLD (\d+\.\d+\.\d+)' -or $Matches[1] -ne $version) { $reasons += "$compiler : compiler/linker LLVM version mismatch"; continue }
    return [pscustomobject]@{
        compiler='clang-cl'; compilerPath=$compiler; compilerVersion=$version; versionText=$versionText
        compilerSha256=(Get-FileHash $compiler).Hash
        llvmVersion=$version
        linker='lld-link'; linkerPath=$linker; linkerVersion=$version; linkerSha256=(Get-FileHash $linker).Hash
        target=$target; architecture=$Platform; resourceDirectory=$resource
        runtimeDirectory=(Split-Path $runtime); runtimeLibrary=$runtime; cxxRuntimeLibrary=$cxx
        runtimeSha256=(Get-FileHash $runtime).Hash; symbolizerPath=$symbolizer
    }
}
throw "UBSan build = BLOCKED: native clang-cl with $runtimeArch UBSan runtime and llvm-symbolizer required. $($reasons -join '; ') Run tools/build/prepare-ubsan-llvm.ps1 or set FBE_LLVM_ROOT. No MSVC fallback."
