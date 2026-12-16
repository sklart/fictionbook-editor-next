[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$savedPath = [Environment]::GetEnvironmentVariable('Path', 'Process')
$savedExternalInclude = $env:EXTERNAL_INCLUDE
$savedPreinitExternalInclude = $env:__VSCMD_PREINIT_EXTERNAL_INCLUDE
$gitDirectory = Split-Path -Parent (Get-Command git -ErrorAction Stop).Source

try {
    # Reproduce the hosted-runner condition without depending on its image.
    [Environment]::SetEnvironmentVariable('Path', (('C:\Windows\System32;' * 1000) + $gitDirectory), 'Process')
    $staleInclude = 'C:\FbeStaleVsInclude\include;' * 450
    [Environment]::SetEnvironmentVariable('EXTERNAL_INCLUDE', $staleInclude, 'Process')
    [Environment]::SetEnvironmentVariable('__VSCMD_PREINIT_EXTERNAL_INCLUDE', $staleInclude, 'Process')
    $env:FBE_VSDEV_ACTIVE = $null
    foreach ($arch in 'x86','x64','x86') {
        & (Join-Path $repoRoot 'tools\build\Import-VsDevEnvironment.ps1') `
            -Arch $arch -HostArch x64 -PlatformToolset v143 -VcVarsVersion '14.44'
        $compiler = (Get-Command cl.exe -ErrorAction Stop).Source
        if ($env:VSCMD_ARG_TGT_ARCH -ne $arch -or (Split-Path (Split-Path $compiler -Parent) -Leaf) -ne $arch) {
            throw "VsDevCmd selected a different compiler architecture: $compiler"
        }
        if ($env:EXTERNAL_INCLUDE -like '*FbeStaleVsInclude*' -or
            $env:__VSCMD_PREINIT_EXTERNAL_INCLUDE -like '*FbeStaleVsInclude*') {
            throw 'VsDevCmd kept external include directories from the inherited toolchain.'
        }
    }
    if (-not (Get-Command git -ErrorAction SilentlyContinue)) {
        throw 'Importing VsDevCmd removed command-line tools from PATH.'
    }
}
finally {
    [Environment]::SetEnvironmentVariable('Path', $savedPath, 'Process')
    $env:EXTERNAL_INCLUDE = $savedExternalInclude
    $env:__VSCMD_PREINIT_EXTERNAL_INCLUDE = $savedPreinitExternalInclude
    $env:FBE_VSDEV_ACTIVE = $null
}

Write-Host 'VsDevCmd long-PATH regression passed.'
