<# Exercises invalid-argument result propagation without allocating image data. #>
[CmdletBinding()]
param([ValidateSet('Win32','x64')][string]$Platform = 'Win32')

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$arch = if ($Platform -eq 'x64') { 'x64' } else { 'x86' }
. (Join-Path $root 'tools\build\Import-VsDevEnvironment.ps1') -Arch $arch -PlatformToolset v143
$compiler = Get-Command cl.exe -ErrorAction Stop
. (Join-Path $root 'tools/build/PeBinaryMetrics.ps1')
$temp = Join-Path ([IO.Path]::GetTempPath()) ("fbe-image-inserter-contract-$Platform-" + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $temp | Out-Null
try {
    $source = Join-Path $root 'tools\tests\image-document-inserter-contract-test.cpp'
    $exe = Join-Path $temp 'image-document-inserter-contract-test.exe'
    & $compiler /nologo /DUNICODE /D_UNICODE /source-charset:utf-8 /EHsc /std:c++17 /I (Join-Path $root 'src\fbe') /I (Join-Path $root 'third_party\wtl') "/Fo$temp\\" $source /Fe$exe oleaut32.lib
    if($LASTEXITCODE -ne 0) { throw 'Image document inserter contract compilation failed.' }
    if ((Get-FbePeMetrics -Path $exe).machine -ne $(if ($Platform -eq 'x64') { '0x8664' } else { '0x014c' })) {
        throw 'Image document inserter contract executable has the wrong platform.'
    }
    & $exe
    if($LASTEXITCODE -ne 0) { throw 'Image document inserter contract failed.' }
    Write-Host 'Image document inserter error-result contract passed.'
}
finally { Remove-Item -Recurse -Force -LiteralPath $temp -ErrorAction SilentlyContinue }
