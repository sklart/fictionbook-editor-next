[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
. (Join-Path $root 'tools\build\Import-VsDevEnvironment.ps1') -Arch x86 -HostArch x64 -PlatformToolset v143 -VcVarsVersion 14.44
$output = Join-Path $root 'out\tests\about-scene-math'
New-Item -ItemType Directory -Path $output -Force | Out-Null
$exe = Join-Path $output 'about-scene-math.exe'
& cl.exe /nologo /EHsc /std:c++17 /O2 /W4 /WX /MT "/I$(Join-Path $root 'src\fbe')" "/Fo$output\" (Join-Path $PSScriptRoot 'about-scene-math-smoke.cpp') "/Fe$exe"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $exe
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
Write-Host 'About scene math passed.'
