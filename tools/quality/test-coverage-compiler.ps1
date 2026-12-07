[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$LlvmRoot,
    [Parameter(Mandatory)][string]$RuntimeDirectory,
    [string]$OutputDirectory
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
if (!$OutputDirectory) { $OutputDirectory = Join-Path $root 'out/coverage/probe' }
$output = (New-Item -ItemType Directory -Force $OutputDirectory).FullName
$bin = Join-Path (Resolve-Path -LiteralPath $LlvmRoot).Path 'bin'
$runtime = (Resolve-Path -LiteralPath $RuntimeDirectory).Path
if (!(Test-Path -LiteralPath (Join-Path $runtime 'clang_rt.profile-i386.lib'))) { throw 'Missing i386 compiler-rt profile runtime.' }
& (Join-Path $root 'tools/build/Import-VsDevEnvironment.ps1') -PlatformToolset v143 -VcVarsVersion '14.44'
function Invoke-Checked([string]$Program, [string[]]$Arguments) {
    & (Join-Path $bin "$Program.exe") @Arguments
    if ($LASTEXITCODE) { throw "$Program failed with exit $LASTEXITCODE." }
}
$resource = Split-Path (Split-Path $runtime)
$marker = Join-Path $root 'tools/msbuild/EngineeringBuildMarker.h'
$profileSource = Join-Path $root 'tools/msbuild/CoverageProfile.cpp'
$flags = @('--target=i686-pc-windows-msvc',"/clang:-resource-dir=$resource",'/nologo','/std:c++17','/MT','/Od','/Zi',
    '-fprofile-instr-generate','-fcoverage-mapping','/DFBE_COVERAGE_DIAGNOSTIC',"/FI$marker",'/c')
$link = @('/nologo','/machine:x86',"/libpath:$runtime")
$previous = $env:LLVM_PROFILE_FILE
Push-Location -LiteralPath $output
try {
    'extern "C" __declspec(dllexport) int from_dll(int x) { return x ? x + 1 : 0; }' |
        Set-Content -LiteralPath 'probe-library.cpp' -Encoding ascii
    @'
extern "C" __declspec(dllimport) int from_dll(int x);
int main(int argc, char**) { return from_dll(argc) != 2; }
'@ | Set-Content -LiteralPath 'probe-main.cpp' -Encoding ascii
    Invoke-Checked clang-cl ($flags + @('probe-library.cpp','/Foprobe-library.obj','/Fdprobe-library.pdb'))
    Invoke-Checked clang-cl ($flags + @('/EHsc','/DFBE_COVERAGE_MODULE=probe_library',$profileSource,'/Foprofile-library.obj','/Fdprofile-library.pdb'))
    Invoke-Checked lld-link ($link + @('/dll','/out:probe-library.dll','/implib:probe-library.lib','probe-library.obj','profile-library.obj'))
    Invoke-Checked clang-cl ($flags + @('probe-main.cpp','/Foprobe-main.obj','/Fdprobe-main.pdb'))
    Invoke-Checked clang-cl ($flags + @('/EHsc','/DFBE_COVERAGE_MODULE=probe_main',$profileSource,'/Foprofile-main.obj','/Fdprofile-main.pdb'))
    Invoke-Checked lld-link ($link + @('/out:probe-main.exe','/subsystem:console','probe-main.obj','profile-main.obj','probe-library.lib'))
    & (Join-Path $bin 'llvm-readobj.exe') --file-headers probe-main.exe probe-library.dll | Set-Content -LiteralPath pe-headers.txt
    if ($LASTEXITCODE -or @(Select-String -Path pe-headers.txt '^\s*Machine: IMAGE_FILE_MACHINE_I386').Count -ne 2) {
        throw 'Coverage probe must produce both an x86 EXE and an x86 DLL.'
    }
    $run = (New-Item -ItemType Directory -Force ('run-' + [Guid]::NewGuid().ToString('N'))).FullName
    $env:LLVM_PROFILE_FILE = Join-Path $run '%p-%m.profraw'
    & ./probe-main.exe
    if ($LASTEXITCODE) { throw "Coverage probe execution failed ($LASTEXITCODE)." }
    $raw = @(Get-ChildItem -LiteralPath $run -Filter '*.profraw' | Select-Object -ExpandProperty FullName)
    if ($raw.Count -ne 2 -or !($raw | Where-Object { (Split-Path -Leaf $_).StartsWith('probe_main-') }) -or
        !($raw | Where-Object { (Split-Path -Leaf $_).StartsWith('probe_library-') })) {
        throw "Expected independently named EXE and DLL profiles, found: $($raw -join ', ')."
    }
    Invoke-Checked llvm-profdata (@('merge','-sparse','-o','probe.profdata') + $raw)
    Invoke-Checked llvm-cov @('export','probe-main.exe','-object','probe-library.dll','-instr-profile=probe.profdata') |
        Set-Content -LiteralPath probe.json -Encoding utf8
    $report = Get-Content -LiteralPath probe.json -Raw | ConvertFrom-Json
    $functions = $report.data.functions | Where-Object count -eq 1
    if ('main' -notin $functions.name -or 'from_dll' -notin $functions.name) {
        throw 'The combined report must contain executed coverage from both modules.'
    }
    Invoke-Checked llvm-cov @('report','probe-main.exe','-object','probe-library.dll','-instr-profile=probe.profdata') |
        Tee-Object -FilePath probe.txt
    $stage = (New-Item -ItemType Directory -Force (Join-Path $run 'negative-package')).FullName
    Copy-Item -LiteralPath 'probe-main.exe' -Destination (Join-Path $stage 'renamed.exe')
    try {
        & (Join-Path $root 'tools/build/assert-production-payload.ps1') -Directory $stage
        throw 'Production accepted a standalone coverage binary.'
    } catch {
        if ($_.Exception.Message -notlike 'Engineering diagnostic binary is forbidden in production payload:*') { throw }
        Write-Host 'Production rejected a renamed coverage EXE without a manifest.'
    }
} finally {
    $env:LLVM_PROFILE_FILE = $previous
    Pop-Location
}
