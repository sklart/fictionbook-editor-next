[CmdletBinding()]
param()
$ErrorActionPreference='Stop'
$root=(Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$version='21.1.8'
$cache=Join-Path $root "out/tools/llvm-$version"
New-Item -ItemType Directory -Force $cache | Out-Null

function Get-OfficialLlvm([string]$platform, [string]$digest) {
    $destination=Join-Path $cache $platform
    if(Test-Path (Join-Path $destination 'bin/clang-cl.exe')) { return $destination }
    if(Test-Path $destination) { throw "Incomplete LLVM cache; preserve and inspect before retrying: $destination" }
    $archive=Join-Path $cache "LLVM-$version-$platform.exe"
    if(-not (Test-Path $archive)) {
        Invoke-WebRequest "https://github.com/llvm/llvm-project/releases/download/llvmorg-$version/LLVM-$version-$platform.exe" -OutFile $archive
    }
    if((Get-FileHash $archive).Hash.ToLowerInvariant() -ne $digest) { throw "Official LLVM asset SHA-256 mismatch: $platform" }
    $seven=Get-Command 7z.exe -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty Source
    if(-not $seven) { $seven=Join-Path $env:ProgramFiles '7-Zip/7z.exe' }
    if(-not (Test-Path $seven)) { throw '7-Zip required to extract LLVM without system installation.' }
    & $seven x $archive "-o$destination" -y | Out-Host
    if($LASTEXITCODE -ne 0) { throw "Official LLVM extraction failed: $platform" }
    return $destination
}

$resolve=Join-Path $PSScriptRoot 'Resolve-UbsanToolchain.ps1'
$x86Root=Get-OfficialLlvm 'win32' '0492c5c292e515ebbbc2533671e54c5895fe209e534812313f64257407233181'
$x86=& $resolve -LlvmRoot $x86Root
if(-not [Environment]::Is64BitOperatingSystem) { return $x86 }

# The 32-bit clang process can exhaust its address space compiling mainfrm.cpp.
# Use a native x64 host and the matching i386 compiler-rt from the x86 package.
$x64Root=Get-OfficialLlvm 'win64' '7a5386c26497db1691f320121e5b113364dd0274b98e55f15f4dbc00c0450113'
$x64Compiler=Join-Path $x64Root 'bin/clang-cl.exe'
$resource=((& $x64Compiler -print-resource-dir) -join '').Trim()
if($LASTEXITCODE -ne 0 -or -not $resource) { throw 'Cannot locate the x64 Clang resource directory.' }
$runtimeDir=Join-Path $resource 'lib/windows'
New-Item -ItemType Directory -Force $runtimeDir | Out-Null
foreach($source in @($x86.runtimeLibrary,$x86.cxxRuntimeLibrary)) {
    $destination=Join-Path $runtimeDir (Split-Path $source -Leaf)
    if(!(Test-Path -LiteralPath $destination) -or (Get-FileHash $destination).Hash -ne (Get-FileHash $source).Hash) {
        Copy-Item -LiteralPath $source -Destination $destination -Force
    }
}
& $resolve -LlvmRoot $x64Root
