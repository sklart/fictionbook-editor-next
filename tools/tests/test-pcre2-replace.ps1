[CmdletBinding()]
param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Release",

    [string]$PlatformToolset = "v143",

    [switch]$UsePreparedPcre2,
    [ValidateSet('Win32','x64')][string]$Platform = 'Win32'
)

$ErrorActionPreference = "Stop"

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$platformPath = if ($Platform -eq 'x64') { 'x64\' } else { '' }
& (Join-Path $repoRoot "tools\build\Import-VsDevEnvironment.ps1") -Arch $(if ($Platform -eq 'x64') { 'x64' } else { 'x86' }) -HostArch x64 -PlatformToolset $PlatformToolset

$installDir = Join-Path $repoRoot "build\pcre2\install\$platformPath$Configuration"
if ($UsePreparedPcre2) {
    foreach ($path in @((Join-Path $installDir "include\pcre2.h"), (Join-Path $installDir "lib\pcre2-16-static.lib"))) {
        if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Не найдена подготовленная PCRE2-зависимость: $path" }
    }
} else {
    $buildPcre2Arguments = @{ Configuration = $Configuration; Platform = $Platform; Quiet = $true }
    if ($PlatformToolset) { $buildPcre2Arguments.PlatformToolset = $PlatformToolset }
    & (Join-Path $repoRoot "tools\build\build-pcre2.ps1") @buildPcre2Arguments
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
$testDir = Join-Path $repoRoot "out\$($platformPath)tests\pcre2-replace"
$testExe = Join-Path $testDir "pcre2-replace-smoke.exe"
New-Item -ItemType Directory -Path $testDir -Force | Out-Null

function Convert-ToUtf8Hex([string]$Text) {
    $bytes = [System.Text.Encoding]::UTF8.GetBytes($Text)
    return -join ($bytes | ForEach-Object { $_.ToString("x2") })
}

& cl.exe /nologo /EHsc /std:c++17 /MT /DUNICODE /D_UNICODE `
    "/I$(Join-Path $repoRoot "third_party\wtl")" `
    "/I$(Join-Path $repoRoot "src\fbe")" `
    "/I$(Join-Path $repoRoot "src\fbe\search")" `
    "/I$(Join-Path $installDir "include")" `
    "/Fo$testDir\" `
    (Join-Path $PSScriptRoot "pcre2-replace-smoke.cpp") `
    (Join-Path $repoRoot "src\fbe\search\ReplacementParser.cpp") `
    "/link" "/SUBSYSTEM:CONSOLE" `
    "/LIBPATH:$(Join-Path $installDir "lib")" `
    "pcre2-16-static.lib" "/OUT:$testExe"
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

$fixturesPath = Join-Path $PSScriptRoot "regex-fixtures.json"
$fixtures = Get-Content -Raw -LiteralPath $fixturesPath -Encoding UTF8 | ConvertFrom-Json

foreach ($case in $fixtures.pcre.replace) {
    $arguments = @(
        (Convert-ToUtf8Hex ([string]$case.subject)),
        (Convert-ToUtf8Hex ([string]$case.pattern)),
        (Convert-ToUtf8Hex ([string]$case.replacement)),
        ($(if ($case.ignoreCase) { "1" } else { "0" })),
        ($(if ($case.global) { "1" } else { "0" })),
        ($(if ($case.multiline) { "1" } else { "0" })),
        (Convert-ToUtf8Hex ([string]$case.expectedText))
    )

    Push-Location $testDir
    try {
        & $testExe @arguments
        if ($LASTEXITCODE -ne 0) {
            throw "PCRE2 replace-фикстура '$($case.id)' завершилась с кодом $LASTEXITCODE."
        }
    }
    finally {
        Pop-Location
    }
}

Write-Host "Smoke-тест замены PCRE2 прошёл успешно."
