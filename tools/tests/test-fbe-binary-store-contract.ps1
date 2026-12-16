[CmdletBinding()]
param([ValidateSet('Win32','x64')][string]$Platform = 'Win32')
$ErrorActionPreference='Stop'
$root=(Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$arch = if ($Platform -eq 'x64') { 'x64' } else { 'x86' }
& (Join-Path $root 'tools/build/Import-VsDevEnvironment.ps1') -Arch $arch -HostArch x64 -PlatformToolset v143
$output=Join-Path $root 'out/tests/binary-store'
New-Item -ItemType Directory -Force $output | Out-Null
Push-Location $output
try {
    & cl.exe /nologo /EHsc /std:c++17 /MT /W4 /WX /DUNICODE /D_UNICODE /utf-8 "/I$root/src/fbe" `
        (Join-Path $PSScriptRoot 'binary-store-test.cpp') (Join-Path $root 'src/fbe/binary/BinaryStore.cpp') `
        /link /SUBSYSTEM:CONSOLE /OUT:binary-store-test.exe
    if($LASTEXITCODE){throw "BinaryStore unit build failed: $LASTEXITCODE"}
    & ./binary-store-test.exe
    if($LASTEXITCODE){throw "BinaryStore unit failed: $LASTEXITCODE"}
    & cl.exe /nologo /EHsc /std:c++17 /MT /W4 /WX /DUNICODE /D_UNICODE /utf-8 "/I$root/src/fbe" `
        (Join-Path $PSScriptRoot 'binary-payload-store-test.cpp') (Join-Path $root 'src/fbe/binary/BinaryPayloadStore.cpp') `
        (Join-Path $root 'src/fbe/binary/BinaryStore.cpp') `
        /link ole32.lib oleaut32.lib uuid.lib /SUBSYSTEM:CONSOLE /OUT:binary-payload-store-test.exe
    if($LASTEXITCODE){throw "C3 payload unit build failed: $LASTEXITCODE"}
    & ./binary-payload-store-test.exe
    if($LASTEXITCODE){throw "C3 payload unit failed: $LASTEXITCODE"}
} finally { Pop-Location }
$header=Get-Content (Join-Path $root 'src/fbe/binary/BinaryStore.h') -Raw
if($header -notmatch 'std::unordered_map' -or $header -notmatch 'BinaryPayloadStore payloads') {throw 'Document-owned hash catalog and payload contract'}
$idl=Join-Path $root 'src/contracts/fbe.idl'
if((Get-Content $idl -Raw) -match 'BinaryStore'){throw 'Private store leaked into public IDL'}
$implementation=Get-Content (Join-Path $root 'src/fbe/binary/BinaryStore.cpp') -Raw
if($implementation -match 'SAFEARRAY|VariantCopy|vector\s*<\s*(BYTE|unsigned char)|CComVariant|_variant_t') {throw 'Metadata index duplicates canonical payloads'}
$helper=Get-Content (Join-Path $root 'src/fbe/ExternalHelper.cpp') -Raw
$publicMethods=[regex]::Match($helper,'(?s)ScriptingMethods\[\]\s*=\s*\{(.*?)\};').Groups[1].Value
if(-not $publicMethods -or $publicMethods -match 'BinaryStore'){throw 'Private store leaked into public scripting method catalog'}
Write-Host 'BinaryStore native and ABI boundary contract: PASS.'
