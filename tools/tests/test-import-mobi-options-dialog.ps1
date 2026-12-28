<# Exercises the MOBI options dialog on a private Windows desktop. #>
[CmdletBinding()]
param(
    [ValidateSet('Win32', 'x64')][string]$Platform = 'Win32',
    [string]$Python = 'python.exe',
    [string]$WorkRoot
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$arch = if ($Platform -eq 'Win32') { 'x86' } else { 'x64' }
. (Join-Path $root 'tools/build/Import-VsDevEnvironment.ps1') -Arch $arch -PlatformToolset v143 -VcVarsVersion 14.44
if (!$WorkRoot) { $WorkRoot = Join-Path $root 'out/tests' }
$work = Join-Path $WorkRoot "mobi-options-$Platform-$([Guid]::NewGuid().ToString('N').Substring(0,8))"
New-Item -ItemType Directory -Force $work | Out-Null
[IO.File]::WriteAllText("$work/portable.ini", "[Portable]`r`nDataPath=ProfileA`r`n")
& (Join-Path $root 'tools/localization/export-runtime-lang.ps1') -OutputDirectory "$work/Lang"
& $Python (Join-Path $root 'tools/prototypes/import-mobi/make-fixtures.py') "$work/fixtures"
if ($LASTEXITCODE) { throw "MOBI test fixtures could not be generated: $LASTEXITCODE." }
$source = Join-Path $root 'src/import-mobi'
$resource = "$work/options.res"
$exe = "$work/dialog-test.exe"
& rc.exe /nologo /fo $resource "$source/ImportMOBI.rc"
if ($LASTEXITCODE) { throw "MOBI resources failed to compile: $LASTEXITCODE." }
$compilerArgs = @('/nologo', '/std:c++17', '/EHsc', '/utf-8', '/W4', '/WX', '/O2', '/MD', '/DUNICODE', '/D_UNICODE',
    "/Fo$work\", "/Fe$exe", "$source/MobiOptionsDialog.cpp", "$source/MobiFormatProbe.cpp", "$source/MobiProgressDialog.cpp",
    (Join-Path $PSScriptRoot 'import-mobi-options-dialog-test.cpp'), $resource,
    '/link', 'user32.lib', 'gdi32.lib', 'ole32.lib', 'oleaut32.lib', 'shlwapi.lib', 'shell32.lib', 'advapi32.lib', 'comctl32.lib')
& cl.exe @compilerArgs
if ($LASTEXITCODE) { throw "MOBI options test failed to compile: $LASTEXITCODE." }
& $exe "$work/fixtures"
if ($LASTEXITCODE) { throw "MOBI options test failed: $LASTEXITCODE. Work directory: $work" }

$installedName = "fr-$([Guid]::NewGuid().ToString('N'))"
$installed = Join-Path $work $installedName
New-Item -ItemType Directory $installed | Out-Null
Copy-Item -LiteralPath $exe -Destination $installed
$previousMode = $env:FBE_NEXT_TEST_MODE
$previousSettings = $env:FBE_NEXT_TEST_SETTINGS_DIRECTORY
$testKey = "HKCU:\Software\FBE-Next-Test-Runtimes\$installedName"
try {
    $env:FBE_NEXT_TEST_MODE = '1'
    $env:FBE_NEXT_TEST_SETTINGS_DIRECTORY = Join-Path $installed 'Settings'
    & (Join-Path $installed 'dialog-test.exe') --installed
    if ($LASTEXITCODE) { throw "Installed MOBI settings test failed: $LASTEXITCODE. Work directory: $work" }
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
