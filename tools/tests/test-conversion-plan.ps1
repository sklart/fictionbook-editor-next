[CmdletBinding()]
param([ValidateSet('Win32','x64')][string]$Platform = 'Win32')

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$arch = if ($Platform -eq 'x64') { 'x64' } else { 'x86' }
$outputPrefix = if ($Platform -eq 'x64') { 'out/x64' } else { 'out' }
. (Join-Path $root 'tools\build\Import-VsDevEnvironment.ps1') -Arch $arch -HostArch x64 -PlatformToolset v143 -VcVarsVersion 14.44
$out = Join-Path $root ('out\tests\conversion-plan\' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $out -Force | Out-Null
$exe = Join-Path $out 'conversion-plan-test.exe'
$files = @(
    (Join-Path $root 'src\common\conversion\ConversionPlan.cpp'),
    (Join-Path $root 'src\common\conversion\ConversionRun.cpp'),
    (Join-Path $root 'src\common\conversion\ConversionReport.cpp'),
    (Join-Path $root 'src\common\conversion\ConversionWorker.cpp'),
    (Join-Path $PSScriptRoot 'conversion-plan-test.cpp')
)
$compileFlags = @('/nologo', '/EHsc', '/std:c++17', '/MT', '/W4', '/WX', '/utf-8', '/Zc:wchar_t-', '/DUNICODE', '/D_UNICODE', '/DWINVER=0x0601', '/D_WIN32_WINNT=0x0601')
& cl.exe @compileFlags "/Fo$out\\" "/Fe$exe" @files /link /SUBSYSTEM:CONSOLE,6.01 ole32.lib
if ($LASTEXITCODE -ne 0) { throw 'Conversion plan test compilation failed.' }
& $exe (Join-Path $out 'fixtures')
if ($LASTEXITCODE -ne 0) { throw 'Conversion plan tests failed.' }
$reports = Join-Path $out 'fixtures\export'
$json = Get-Content -LiteralPath (Join-Path $reports 'report.json') -Raw -Encoding utf8 | ConvertFrom-Json
$csv = @(Import-Csv -LiteralPath (Join-Path $reports 'report.csv') -Encoding utf8)
$html = Get-Content -LiteralPath (Join-Path $reports 'report.html') -Raw -Encoding utf8
if (!$json.cancelled -or $json.jobs.Count -ne 8 -or $json.jobs[0].status -ne 'warning' -or
    $json.jobs[7].status -ne 'cancelled' -or $csv.Count -ne 8 -or
    ($csv[0].message -replace '\r?\n', ' ') -cne ($json.jobs[0].message -replace '\r?\n', ' ') -or
    !$json.jobs[0].message.Contains('inventory-only') -or $html.Contains('inventory-only') -or
    !$html.Contains('&quot;&lt;tag&gt;&amp;&quot;') -or $html.Contains('<tag>')) {
    throw 'Conversion report status, escaping or UTF-8 round-trip failed.'
}
