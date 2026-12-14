[CmdletBinding()]
param([string]$LlvmRoot, [string]$RuntimeDirectory, [switch]$LegacyComparison)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
if ($LegacyComparison -and ($LlvmRoot -or $RuntimeDirectory)) {
    throw 'The legacy coverage comparison requires the matching official LLVM assets.'
}
if (!$LlvmRoot -and !$RuntimeDirectory) {
    $prepared = & (Join-Path $root 'tools/build/prepare-ubsan-llvm.ps1') -Legacy:$LegacyComparison
    $LlvmRoot = Split-Path (Split-Path $prepared.compilerPath)
    $RuntimeDirectory = $prepared.runtimeDirectory
    if ($LegacyComparison) {
        $RuntimeDirectory = Join-Path $root "out/tools/llvm-$($prepared.compilerVersion)/win32/lib/clang/$(([version]$prepared.compilerVersion).Major)/lib/windows"
    }
}
if (!$LlvmRoot -or !$RuntimeDirectory) { throw 'Specify both the LLVM host root and the matching i386 profile runtime directory.' }
$native = (Resolve-Path -LiteralPath $LlvmRoot).Path
$runtime = (Resolve-Path -LiteralPath $RuntimeDirectory).Path
$library = Join-Path $runtime 'clang_rt.profile-i386.lib'
$compiler = Join-Path $native 'bin/clang-cl.exe'
$linker = Join-Path $native 'bin/lld-link.exe'
$profdata = Join-Path $native 'bin/llvm-profdata.exe'
$cov = Join-Path $native 'bin/llvm-cov.exe'
foreach ($file in $compiler,$linker,$profdata,$cov,$library) {
    if (!(Test-Path -LiteralPath $file -PathType Leaf)) { throw "Missing coverage toolchain file: $file" }
}
$versionText = (& $compiler --version) -join [Environment]::NewLine
if ($LASTEXITCODE -or $versionText -notmatch 'clang version (\d+\.\d+\.\d+)') { throw 'Cannot identify coverage clang-cl version.' }
$version = $Matches[1]
foreach ($tool in $linker,$profdata,$cov) {
    $text = (& $tool --version) -join [Environment]::NewLine
    if ($LASTEXITCODE -or $text -notmatch ('\b' + [regex]::Escape($version) + '\b')) {
        throw "Coverage tool version differs from clang-cl $version file: $tool."
    }
}
[pscustomobject]@{
    compiler='clang-cl'; compilerPath=$compiler; compilerVersion=$version; versionText=$versionText
    linker='lld-link'; linkerPath=$linker; linkerVersion=$version; llvmRoot=$native
    profileMerger=$profdata; reportTool=$cov; runtimeDirectory=$runtime; runtimeLibrary=$library
    resourceDirectory=(Split-Path (Split-Path $runtime))
    runtimeSha256=(Get-FileHash -LiteralPath $library).Hash
}
