[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$CairoSource,
    [Parameter(Mandatory)][string]$CairoBuild,
    [Parameter(Mandatory)][string]$ZlibLibrary,
    [Parameter(Mandatory)][string]$Fonts,
    [Parameter(Mandatory)][string]$Python,
    [ValidateSet('Win32', 'x64')][string]$Platform = 'Win32'
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../../..')).Path
$source = (Resolve-Path -LiteralPath $CairoSource).Path
$build = (Resolve-Path -LiteralPath $CairoBuild).Path
$zlib = (Resolve-Path -LiteralPath $ZlibLibrary).Path
$fontDir = (Resolve-Path -LiteralPath $Fonts).Path
$pythonPath = (Resolve-Path -LiteralPath $Python).Path
$run = Join-Path $root "out/prototypes/export-pdf/$Platform/$([Guid]::NewGuid().ToString('N'))"
New-Item -ItemType Directory -Force $run | Out-Null

function Invoke-Checked {
    param([string]$Program, [string[]]$Arguments)
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "$Program exited with code $LASTEXITCODE."
    }
}

$vsBuild = @{
    Arch = if ($Platform -eq 'Win32') { 'x86' } else { 'x64' }
    HostArch = 'x64'
    PlatformToolset = 'v143'
}
& (Join-Path $root 'tools/build/Import-VsDevEnvironment.ps1') @vsBuild

$compiler = (Get-Command cl.exe).Source
$geometry = Join-Path $root 'src/export-pdf/PrintPageGeometry.cpp'
$compile = @('/nologo', '/std:c++17', '/utf-8', '/EHsc', '/W4', '/WX', '/O2', '/MD', "/Fo$run\")
$geometryTest = Join-Path $run 'geometry-test.exe'
Invoke-Checked $compiler ($compile + @("/Fe$geometryTest", $geometry,
    (Join-Path $root 'tools/tests/print-pdf-page-geometry-test.cpp')))
Invoke-Checked $geometryTest
$paginationTest = Join-Path $run 'pagination-test.exe'
Invoke-Checked $compiler ($compile + @("/Fe$paginationTest", $geometry,
    (Join-Path $root 'src/export-pdf/PrintPagination.cpp'),
    (Join-Path $root 'tools/tests/print-pdf-pagination-test.cpp')))
Invoke-Checked $paginationTest
$documentTest = Join-Path $run 'document-test.exe'
Invoke-Checked $compiler ($compile + @("/Fe$documentTest",
    (Join-Path $root 'src/export-pdf/PrintDocument.cpp'),
    (Join-Path $root 'tools/tests/print-pdf-document-test.cpp'),
    '/link', 'ole32.lib', 'oleaut32.lib', 'uuid.lib'))
Invoke-Checked $documentTest
$textLayoutTest = Join-Path $run 'text-layout-test.exe'
Invoke-Checked $compiler ($compile + @("/Fe$textLayoutTest", $geometry,
    (Join-Path $root 'src/export-pdf/PrintPagination.cpp'),
    (Join-Path $root 'src/export-pdf/PrintTextLayout.cpp'),
    (Join-Path $root 'tools/tests/print-pdf-text-layout-test.cpp'),
    '/link', 'dwrite.lib'))
Invoke-Checked $textLayoutTest

$probe = Join-Path $run 'cairo-probe.exe'
Invoke-Checked $compiler ($compile + @('/DCAIRO_WIN32_STATIC_BUILD',
    "/I$source/src", "/I$build/src", "/Fe$probe", (Join-Path $PSScriptRoot 'cairo-probe.cpp'),
    $geometry, (Join-Path $root 'src/export-pdf/PrintPagination.cpp'),
    '/link', '/SUBSYSTEM:CONSOLE,6.01', "$build/src/libcairo.a",
    "$build/subprojects/pixman/pixman/libpixman-1.a", $zlib, 'dwrite.lib',
    'gdi32.lib', 'msimg32.lib', 'user32.lib', 'ole32.lib', 'windowscodecs.lib'))
$pdf = Join-Path $run 'a5-native.pdf'
Invoke-Checked $probe @("$fontDir/DejaVuSans.ttf", "$fontDir/DejaVuSans-Bold.ttf",
    "$fontDir/DejaVuSans-Oblique.ttf", $pdf)
Invoke-Checked $pythonPath @((Join-Path $PSScriptRoot 'check-native.py'), $run, $pdf)
$driver = Join-Path $run 'render-fb2.exe'
$sources = @('PrintPageGeometry', 'PrintPagination', 'PrintDocument', 'PrintTextLayout',
    'PrintGlyphRuns', 'PrintImage', 'PrintLinks', 'PrintNotes', 'PrintFrontMatter', 'PrintBookLayout',
    'PrintPdfWriter') | ForEach-Object {
    Join-Path $root "src/export-pdf/$_.cpp"
}
Invoke-Checked $compiler ($compile + @('/DCAIRO_WIN32_STATIC_BUILD',
    "/I$source/src", "/I$build/src", "/Fe$driver", (Join-Path $PSScriptRoot 'render-fb2.cpp')) +
    $sources + @((Join-Path $root 'src/common/fb2/Fb2BinaryInspector.cpp'),
        '/link', '/SUBSYSTEM:CONSOLE,6.01', "$build/src/libcairo.a",
        "$build/subprojects/pixman/pixman/libpixman-1.a", $zlib, 'dwrite.lib',
        'gdi32.lib', 'msimg32.lib', 'user32.lib', 'ole32.lib', 'oleaut32.lib', 'uuid.lib',
        'shlwapi.lib', 'windowscodecs.lib', 'ws2_32.lib'))
Invoke-Checked $pythonPath @((Join-Path $PSScriptRoot 'check-render-fb2.py'), $driver, $run)
Write-Host "Smoke report saved in $run/a5-native.json"
