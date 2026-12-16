[CmdletBinding()]
param([string]$DllPath = (Join-Path $PSScriptRoot '..\..\out\Release\Plugins\ImportEPUB.dll'),
      [string]$Fixture = (Join-Path $PSScriptRoot '..\..\out\tests\export-epub-cyrillic\fb2-metadata-cyrillic-smoke.epub'))
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$DllPath = (Resolve-Path -LiteralPath $DllPath).Path
$Fixture = (Resolve-Path -LiteralPath $Fixture).Path
. (Join-Path $root 'tools\build\PeBinaryMetrics.ps1')
$arch = switch ((Get-FbePeMetrics -Path $DllPath).machine) {
    '0x014c' { 'x86' }
    '0x8664' { 'x64' }
    default { throw "Unsupported ImportEPUB architecture: $DllPath" }
}
. (Join-Path $root 'tools\build\Import-VsDevEnvironment.ps1') -Arch $arch -HostArch x64 -PlatformToolset v143 -VcVarsVersion 14.44
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$scratch = New-IsolatedFbeScratchDirectory -Name 'import-epub-api-version'
$exe = Join-Path $scratch.Root 'import-epub-api-version.exe'
$object = Join-Path $scratch.Root 'import-epub-api-version.obj'
$passed = $false
try {
    # Match the plug-in wchar_t representation across the DLL boundary.
    & cl.exe /nologo /EHsc /std:c++17 /utf-8 /Zc:wchar_t- /DUNICODE /D_UNICODE "/Fo$object" (Join-Path $PSScriptRoot 'import-epub-api-version-harness.cpp') /link ole32.lib oleaut32.lib "/OUT:$exe"
    if($LASTEXITCODE -ne 0) { throw 'API version harness failed to compile.' }
    & $exe $DllPath $Fixture
    if($LASTEXITCODE -ne 0) { throw 'API version compatibility failed.' }
    $passed = $true
} finally {
    Complete-IsolatedFbeRuntime -Isolation $scratch -Passed $passed
}
