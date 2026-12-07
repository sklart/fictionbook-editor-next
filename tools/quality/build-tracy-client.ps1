[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$source = & (Join-Path $PSScriptRoot 'prepare-tool.ps1') -Tool tracy-source
$pin = (Get-Content -LiteralPath (Join-Path $PSScriptRoot 'toolchain.json') -Raw | ConvertFrom-Json).'tracy-source'
$public = Join-Path $source 'public'
$build = (New-Item -ItemType Directory -Force (Join-Path $root 'build/tracy/client')).FullName
& (Join-Path $root 'tools/build/Import-VsDevEnvironment.ps1') -PlatformToolset v143 -VcVarsVersion '14.44'
$options = Join-Path $root 'tools/msbuild/TracyBuildOptions.h'
$marker = Join-Path $root 'tools/msbuild/EngineeringBuildMarker.h'
$client = Join-Path $build 'FbeTracyClient.dll'
$library = Join-Path $build 'FbeTracyClient.lib'
$flags = @('/nologo','/std:c++17','/EHsc','/MT','/O2','/LD','/DTRACY_EXPORTS','/DFBE_TRACY_DIAGNOSTIC',"/FI$options","/FI$marker",
    "/Fe$client","/Fo$build/TracyClient.obj")
$compiler = Join-Path $env:VCToolsInstallDir 'bin/HostX64/x86/cl.exe'
& $compiler @flags (Join-Path $public 'TracyClient.cpp') /link /MACHINE:X86 "/IMPLIB:$library" ws2_32.lib dbghelp.lib advapi32.lib | Out-Host
if ($LASTEXITCODE -or !(Test-Path -LiteralPath $client) -or !(Test-Path -LiteralPath $library)) {
    throw 'The shared Win32 Tracy client did not build.'
}
[pscustomobject]@{
    client=$client; importLibrary=$library; publicDirectory=$public
    version=$pin.version; source=$pin.url; sourceSha256=$pin.sha256
    buildOptionsSha256=(Get-FileHash -LiteralPath $options).Hash
    clientSha256=(Get-FileHash -LiteralPath $client).Hash
}
