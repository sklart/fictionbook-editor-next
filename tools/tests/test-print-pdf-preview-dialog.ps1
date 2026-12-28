<# Exercises the real print preview controls on a private Windows desktop. #>
[CmdletBinding()]
param(
    [ValidateSet('Win32', 'x64')][string]$Platform = 'Win32',
    [string]$CairoSdk,
    [string]$WorkRoot,
    [string]$RestrictedFont,
    [string]$PrintableFont,
    [string]$ReferenceFonts,
    [switch]$ProfilePicker
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
if (!$CairoSdk) { $CairoSdk = Join-Path $root "build/cairo/install/$Platform/Release" }
$sdk = (Resolve-Path -LiteralPath $CairoSdk).Path
$arch = if ($Platform -eq 'Win32') { 'x86' } else { 'x64' }
. (Join-Path $root 'tools/build/Import-VsDevEnvironment.ps1') -Arch $arch -PlatformToolset v143 -VcVarsVersion 14.44
if (!$WorkRoot) { $WorkRoot = Join-Path $root 'out/tests' }
$work = Join-Path $WorkRoot "pdf-preview-$Platform-$([Guid]::NewGuid().ToString('N').Substring(0,8))"
New-Item -ItemType Directory -Force $work | Out-Null
[IO.File]::WriteAllText("$work/portable.ini", "[Portable]`r`nDataPath=ProfileA`r`n")
& (Join-Path $root 'tools/localization/export-runtime-lang.ps1') -OutputDirectory "$work/Lang"
Copy-Item -LiteralPath "$sdk/bin/cairo-2.dll" -Destination $work
$resource = "$work/preview.res"
$exe = "$work/dialog-test.exe"
$source = Join-Path $root 'src/export-pdf'
& rc.exe /nologo /fo $resource "$source/ExportPDF.rc"
if ($LASTEXITCODE) { throw "Preview resources failed to compile: $LASTEXITCODE." }
$pdfSources = @('PrintBookLayout', 'PrintDocument', 'PrintFrontMatter', 'PrintGlyphRuns', 'PrintImage',
    'PrintLayoutWorker', 'PrintLinks', 'PrintNotes', 'PrintPageGeometry', 'PrintPagination', 'PrintPdfWriter',
    'PrintPreviewDialog', 'PrintProfile', 'PrintResultDialog', 'PrintTextLayout') | ForEach-Object { "$source/$_.cpp" }
$compilerArgs = @('/nologo', '/std:c++17', '/EHsc', '/utf-8', '/W4', '/WX', '/O2', '/MD', '/DUNICODE', '/D_UNICODE',
    "/I$sdk/include", "/Fo$work\", "/Fe$exe") + $pdfSources + @(
    (Join-Path $root 'src/common/fb2/Fb2BinaryInspector.cpp'),
    (Join-Path $PSScriptRoot 'print-pdf-preview-dialog-test.cpp'), $resource,
    '/link', "$sdk/lib/cairo.lib", 'ole32.lib', 'oleaut32.lib', 'uuid.lib', 'user32.lib', 'gdi32.lib',
    'comctl32.lib', 'dwrite.lib', 'windowscodecs.lib', 'ws2_32.lib', 'shell32.lib', 'advapi32.lib')
& cl.exe @compilerArgs
if ($LASTEXITCODE) { throw "Preview test failed to compile: $LASTEXITCODE." }
if ($ProfilePicker) {
    & $exe --profile-picker
    if ($LASTEXITCODE) { throw "Native profile picker test failed: $LASTEXITCODE. Work directory: $work" }
}
& $exe
if ($LASTEXITCODE) { throw "Preview test failed: $LASTEXITCODE. Work directory: $work" }
if ($RestrictedFont -or $PrintableFont) {
    if (!$RestrictedFont -or !$PrintableFont) { throw 'Supply both font fixtures.' }
    $restricted = (Resolve-Path -LiteralPath $RestrictedFont).Path
    $printable = (Resolve-Path -LiteralPath $PrintableFont).Path
    & $exe --embedding $restricted $printable "$work/embedding.pdf"
    if ($LASTEXITCODE) { throw "Font embedding test failed: $LASTEXITCODE. Work directory: $work" }
}
if ($ReferenceFonts) {
    $fontDirectory = (Resolve-Path -LiteralPath $ReferenceFonts).Path
    & $exe --reference-fonts $fontDirectory "$work/reference-fonts.pdf"
    if ($LASTEXITCODE) { throw "Reference font test failed: $LASTEXITCODE. Work directory: $work" }
}

$installedName = "fr-$([Guid]::NewGuid().ToString('N'))"
$installed = Join-Path $work $installedName
New-Item -ItemType Directory $installed | Out-Null
Copy-Item -LiteralPath $exe, "$work/cairo-2.dll" -Destination $installed
$previousMode = $env:FBE_NEXT_TEST_MODE
$previousSettings = $env:FBE_NEXT_TEST_SETTINGS_DIRECTORY
$testKey = "HKCU:\Software\FBE-Next-Test-Runtimes\$installedName"
try {
    $env:FBE_NEXT_TEST_MODE = '1'
    $env:FBE_NEXT_TEST_SETTINGS_DIRECTORY = Join-Path $installed 'Settings'
    & (Join-Path $installed 'dialog-test.exe') --installed
    if ($LASTEXITCODE) { throw "Installed PDF settings test failed: $LASTEXITCODE. Work directory: $work" }
} finally {
    $env:FBE_NEXT_TEST_MODE = $previousMode
    $env:FBE_NEXT_TEST_SETTINGS_DIRECTORY = $previousSettings
    if (Test-Path -LiteralPath $testKey) {
        $target = Get-Item -LiteralPath $testKey
        if ($target.Name -ne "HKEY_CURRENT_USER\Software\FBE-Next-Test-Runtimes\$installedName") {
            throw 'Unexpected isolated registry path.'
        }
        Remove-Item -LiteralPath $testKey -Recurse
    }
}
