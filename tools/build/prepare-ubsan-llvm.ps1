[CmdletBinding()]
param([switch]$Legacy, [ValidateSet('Win32','x64')][string]$Platform = 'Win32')
$ErrorActionPreference = 'Stop'
$runtimeArch = if ($Platform -eq 'x64') { 'x86_64' } else { 'i386' }
$target = if ($Platform -eq 'x64') { 'x86_64-pc-windows-msvc' } else { 'i686-pc-windows-msvc' }
if ($Legacy -or -not [Environment]::Is64BitOperatingSystem) {
    if ($Platform -ne 'Win32') { throw 'Legacy LLVM preparation currently supports Win32 only.' }
    return (& (Join-Path $PSScriptRoot 'prepare-ubsan-llvm-21.1.8.ps1'))
}

$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$quality = Join-Path $root 'tools/quality'
$pin = (Get-Content -Raw (Join-Path $quality 'toolchain.json') | ConvertFrom-Json).llvm
$sourcePin = $pin.compilerRtSource
$cache = (New-Item -ItemType Directory -Force (Join-Path $root "out/tools/llvm-runtime-$($pin.version)")).FullName
$lockPath = Join-Path $cache '.prepare.lock'
$lock = [IO.File]::Open($lockPath, [IO.FileMode]::OpenOrCreate, [IO.FileAccess]::Write, [IO.FileShare]::None)
try {
    $hostRoot = & (Join-Path $quality 'prepare-tool.ps1') -Tool llvm
    $bin = Join-Path $hostRoot 'bin'
    $clang = Join-Path $bin 'clang-cl.exe'
    $resource = ((& $clang -print-resource-dir) -join '').Trim()
    if ($LASTEXITCODE -or -not $resource) { throw 'Cannot locate the pinned Clang resource directory.' }
    $libraries = @(
        "clang_rt.ubsan_standalone-$runtimeArch.lib"
        "clang_rt.ubsan_standalone_cxx-$runtimeArch.lib"
        "clang_rt.profile-$runtimeArch.lib"
    )
    $destination = (New-Item -ItemType Directory -Force (Join-Path $resource 'lib/windows')).FullName
    $receiptPath = Join-Path $destination ".fbe-$runtimeArch-runtime.json"

    . (Join-Path $PSScriptRoot 'Import-VsDevEnvironment.ps1') -Arch $(if ($Platform -eq 'x64') { 'x64' } else { 'x86' }) -HostArch x64 -PlatformToolset v143 -VcVarsVersion 14.44
    Write-Host 'Identifying the Visual Studio CMake and Ninja tools.'
    $vs = & (Join-Path $PSScriptRoot 'Resolve-VsCmake.ps1') -PlatformToolset v143
    $ninja = Join-Path $vs.GeneratorInstance 'Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe'
    if (-not (Test-Path -LiteralPath $ninja -PathType Leaf)) { throw 'The VC 14.44 compiler-rt build requires Ninja from Visual Studio.' }
    $identity = [ordered]@{
        platform = $Platform
        llvm = $pin.version
        llvmSha256 = $pin.sha256
        sourcesSha256 = $sourcePin.sha256
        recipeSha256 = (Get-FileHash -LiteralPath $PSCommandPath).Hash
        vcTools = $env:VCToolsVersion
        sdk = $env:WindowsSDKVersion.TrimEnd('\')
        cmake = $vs.CMakeVersion
        ninja = ((& $ninja --version) -join '').Trim()
    }
    if ($LASTEXITCODE -or -not $identity.ninja) { throw 'Cannot identify the compiler-rt Ninja tool.' }
    $key = $identity | ConvertTo-Json -Compress
    $receipt = if (Test-Path -LiteralPath $receiptPath -PathType Leaf) {
        try { Get-Content -Raw -LiteralPath $receiptPath | ConvertFrom-Json -AsHashtable } catch { $null }
    }
    $invalid = @($libraries | Where-Object {
        $path = Join-Path $destination $_
        -not $receipt -or $receipt.key -cne $key -or -not $receipt.libraries -or
            -not (Test-Path -LiteralPath $path -PathType Leaf) -or
            (Get-FileHash -LiteralPath $path).Hash -cne $receipt.libraries[$_]
    })
    if ($invalid.Count) {
        $archive = Join-Path $cache $sourcePin.asset
        if (-not (Test-Path -LiteralPath $archive -PathType Leaf)) {
            $download = "$archive.$PID.download"
            try {
                Write-Host "Downloading pinned compiler-rt sources from $($sourcePin.url)."
                & curl.exe -fsSL --connect-timeout 30 --max-time 300 --speed-limit 32768 --speed-time 60 --retry 2 --retry-max-time 360 -o $download $sourcePin.url
                if ($LASTEXITCODE -or (Get-FileHash -LiteralPath $download).Hash -ine $sourcePin.sha256) {
                    throw 'Cannot obtain official LLVM sources with the expected SHA-256.'
                }
                Move-Item -LiteralPath $download -Destination $archive
            } finally {
                if (Test-Path -LiteralPath $download -PathType Leaf) { Remove-Item -LiteralPath $download }
            }
        }
        if ((Get-FileHash -LiteralPath $archive).Hash -ine $sourcePin.sha256) { throw 'LLVM source archive SHA-256 mismatch.' }

        # CodeView and COFF archive members record their build paths. Use a
        # stable path for the same recipe, preserving failed builds for inspection.
        $keySha = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([Text.Encoding]::UTF8.GetBytes($key)))
        $work = [IO.Path]::GetFullPath((Join-Path $cache "build-$($keySha.Substring(0,16))"))
        if (Test-Path -LiteralPath $work) {
            $previous = Get-Item -LiteralPath $work
            $prefix = [IO.Path]::GetFullPath($cache) + [IO.Path]::DirectorySeparatorChar
            if (-not $previous.FullName.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase) -or
                ($previous.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
                throw 'Unexpected compiler-rt staging directory.'
            }
            $archived = Join-Path $cache ("previous-" + [guid]::NewGuid().ToString('N').Substring(0,8))
            Move-Item -LiteralPath $previous.FullName -Destination $archived
        }
        New-Item -ItemType Directory $work | Out-Null
        $source = (New-Item -ItemType Directory (Join-Path $work 'src')).FullName
        $sourceRoot = "llvm-project-$($pin.version).src"
        # Inbox bsdtar on Windows Server 2022 stalls on this compressed
        # source archive. Use the same two-stage extraction as for the host.
        $seven = Get-Command 7z.exe -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty Source
        if (-not $seven) { $seven = Join-Path $env:ProgramFiles '7-Zip/7z.exe' }
        $tar = Join-Path $work ([IO.Path]::GetFileNameWithoutExtension($sourcePin.asset))
        try {
            Write-Host 'Decompressing verified LLVM source archive with 7-Zip.'
            & $seven e $archive "-o$work" -y | Out-Host
            if ($LASTEXITCODE) { throw 'LLVM source archive XZ decompression failed.' }
            Write-Host 'Extracting compiler-rt and CMake sources from the decompressed tar.'
            & tar.exe -xf $tar -C $source --strip-components=1 "$sourceRoot/compiler-rt" "$sourceRoot/cmake" "$sourceRoot/llvm/cmake" "$sourceRoot/runtimes"
            if ($LASTEXITCODE) { throw 'Cannot extract matching compiler-rt sources.' }
        } finally {
            if (Test-Path -LiteralPath $tar -PathType Leaf) { Remove-Item -LiteralPath $tar }
        }

        $compilerRt = Join-Path $source 'compiler-rt'
        $output = Join-Path $work 'obj'
        $archiver = Join-Path $bin 'llvm-lib.exe'
        $options = @(
            '-G','Ninja',"-DCMAKE_MAKE_PROGRAM=$ninja",
            "-DCMAKE_C_COMPILER=$clang","-DCMAKE_CXX_COMPILER=$clang","-DCMAKE_ASM_COMPILER=$clang",
            "-DCMAKE_C_COMPILER_TARGET=$target","-DCMAKE_CXX_COMPILER_TARGET=$target","-DCMAKE_ASM_COMPILER_TARGET=$target",
            '-DCMAKE_BUILD_TYPE=Release',"-DCMAKE_AR=$archiver",
            '-DCMAKE_C_FLAGS_INIT=/Brepro','-DCMAKE_CXX_FLAGS_INIT=/Brepro',
            '-DCOMPILER_RT_DEFAULT_TARGET_ONLY=ON','-DCOMPILER_RT_BUILD_BUILTINS=OFF',
            '-DCOMPILER_RT_SANITIZERS_TO_BUILD=','-DCOMPILER_RT_BUILD_PROFILE=ON',
            '-DCOMPILER_RT_BUILD_CTX_PROFILE=OFF','-DCOMPILER_RT_INCLUDE_TESTS=OFF','-DCOMPILER_RT_BUILD_XRAY=OFF',
            '-DCOMPILER_RT_BUILD_LIBFUZZER=OFF','-DCOMPILER_RT_BUILD_MEMPROF=OFF',
            '-DCOMPILER_RT_BUILD_ORC=OFF','-DCOMPILER_RT_BUILD_GWP_ASAN=OFF','-DLLVM_TARGETS_TO_BUILD=X86'
        )
        Write-Host "Configuring compiler-rt for $target with CMake $($identity.cmake)."
        & $vs.CMake -S $compilerRt -B $output @options *> (Join-Path $work 'configure.log')
        if ($LASTEXITCODE) { Get-Content (Join-Path $work 'configure.log') -Tail 40 | Out-Host; throw "compiler-rt configuration failed: $work" }
        $targets = $libraries | ForEach-Object { [IO.Path]::GetFileNameWithoutExtension($_) }
        Write-Host "Building $runtimeArch UBSan and profile libraries with Ninja $($identity.ninja)."
        & $vs.CMake --build $output --parallel 4 --target @targets *> (Join-Path $work 'build.log')
        if ($LASTEXITCODE) { Get-Content (Join-Path $work 'build.log') -Tail 40 | Out-Host; throw "compiler-rt build failed: $work" }

        $built = Join-Path $output 'lib/windows'
        $hashes = [ordered]@{}
        foreach ($name in $libraries) {
            $path = Join-Path $built $name
            $hashes[$name] = (Get-FileHash -LiteralPath $path).Hash
        }
        foreach ($name in $libraries) { Copy-Item -LiteralPath (Join-Path $built $name) -Destination $destination -Force }
        @{ key=$key; identity=$identity; libraries=$hashes } | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $receiptPath -Encoding utf8NoBOM
        Write-Host "Built compiler-rt $($pin.version) for $target with VC $($identity.vcTools)."
    }
    & (Join-Path $PSScriptRoot 'Resolve-UbsanToolchain.ps1') -LlvmRoot $hostRoot -Platform $Platform
} finally {
    $lock.Dispose()
}
