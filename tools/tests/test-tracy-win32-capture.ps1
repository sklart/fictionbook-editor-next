[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$quality = Join-Path $root 'tools/quality'
$run = (New-Item -ItemType Directory -Force (Join-Path $root ('out/tests/tracy-win32/' + [guid]::NewGuid().ToString('N')))).FullName
. (Join-Path $quality 'TracyCapture.ps1')
$client = & (Join-Path $quality 'build-tracy-client.ps1')
$cli = & (Join-Path $quality 'prepare-tool.ps1') -Tool tracy-tools
$version = & (Join-Path $cli 'tracy-csvexport.exe') -V
if ($LASTEXITCODE -or $version -notmatch ('^tracy-csvexport ' + [regex]::Escape($client.version) + '\b')) {
    throw 'Tracy client and analysis utility versions differ.'
}
$exe = Join-Path $run 'probe.exe'
$flags = @('/nologo','/std:c++17','/EHsc','/MT','/O2','/DTRACY_IMPORTS',
    "/FI$(Join-Path $root 'tools/msbuild/TracyBuildOptions.h')", "/I$($client.publicDirectory)",
    "/Fe$exe", "/Fo$run/probe.obj")
& cl.exe @flags (Join-Path $PSScriptRoot 'tracy-win32-capture.cpp') /link $client.importLibrary /MACHINE:X86
if ($LASTEXITCODE) { throw 'Win32 Tracy probe failed to compile.' }
Copy-Item -LiteralPath $client.client -Destination $run
$savedPort = $env:TRACY_PORT
$capture = $null
try {
    $capture = Start-FbeTracyCapture -Directory $run -CliDirectory $cli -TimeoutSeconds 20
    $env:TRACY_PORT = [string]$capture.port
    & $exe
    if ($LASTEXITCODE) { throw "Tracy Win32 probe failed ($LASTEXITCODE)." }
    $zones = Complete-FbeTracyCapture -Capture $capture
    if (!$zones -or !(Get-Content -Raw (Join-Path $run 'zones-inclusive.csv')).Contains('FBE Tracy Win32 allocation')) {
        throw 'The verified capture lacks the probe zone.'
    }
    & (Join-Path $cli 'tracy-csvexport.exe') -u -p $capture.trace | Set-Content -LiteralPath (Join-Path $run 'events.csv') -Encoding utf8
    if ($LASTEXITCODE) { throw 'The memory plot could not be exported.' }
    $memoryValues = @(Import-Csv -LiteralPath (Join-Path $run 'events.csv') |
        Where-Object name -eq 'FBE-Win32-memory' | ForEach-Object {
            [double]::Parse($_.value, [Globalization.CultureInfo]::InvariantCulture)
        })
    if (($memoryValues -join ',') -ne '0,74565,0') { throw 'Win32 allocation size was not preserved in the saved trace.' }
    if (Get-ChildItem -LiteralPath $run -Filter '*.tmp' -File) { throw 'The capture left temporary trace files.' }
    Write-Host "Win32 Tracy capture saved at $run"
} finally {
    $env:TRACY_PORT = $savedPort
    if ($capture -and !$capture.process.HasExited) { $capture.process.Kill(); $capture.process.WaitForExit() }
}
