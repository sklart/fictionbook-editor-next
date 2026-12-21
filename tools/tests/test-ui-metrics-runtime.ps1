[CmdletBinding()]
param([ValidateSet('Win32','x64')][string]$Platform = 'Win32', [switch]$ChangeSystemFonts)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
& (Join-Path $root 'tools/build/Import-VsDevEnvironment.ps1') -Arch $(if ($Platform -eq 'Win32') {'x86'} else {'x64'}) -HostArch x64 -PlatformToolset v143 -VcVarsVersion 14.44
$out = Join-Path $root "build/tests/ui-metrics-runtime/$Platform"
New-Item -ItemType Directory -Force -Path $out | Out-Null
$exe = Join-Path $out 'ui-metrics-runtime.exe'
& cl.exe /nologo /EHsc /std:c++17 /MT /utf-8 /DUNICODE /D_UNICODE `
    "/I$(Join-Path $root 'third_party/wtl')" "/I$(Join-Path $root 'src/fbe')" "/Fo$out\\" `
    (Join-Path $PSScriptRoot 'ui-metrics-runtime.cpp') (Join-Path $root 'src/fbe/UiMetrics.cpp') `
    /link /SUBSYSTEM:CONSOLE comctl32.lib user32.lib gdi32.lib ole32.lib oleaut32.lib comsuppw.lib "/OUT:$exe"
if ($LASTEXITCODE) { throw 'UiMetrics fixture compilation failed.' }
if ($ChangeSystemFonts) { & $exe --change-system-fonts } else { & $exe }
if ($LASTEXITCODE) { throw "UiMetrics fixture failed ($Platform)." }
