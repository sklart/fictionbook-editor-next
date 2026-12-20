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
$testDir = Join-Path $repoRoot "out\$($platformPath)tests\pcre2-wrapper"
$testExe = Join-Path $testDir "pcre2-wrapper-smoke.exe"
New-Item -ItemType Directory -Path $testDir -Force | Out-Null

function Convert-ToUtf8Hex([string]$Text) {
    $bytes = [System.Text.Encoding]::UTF8.GetBytes($Text)
    return -join ($bytes | ForEach-Object { $_.ToString("x2") })
}

function Convert-ExpectedMatchCollection($Matches) {
    if ($null -eq $Matches) { return "" }
    $items = @()
    foreach ($match in @($Matches)) {
        $subMatches = @()
        if ($null -ne $match.subMatches) {
            $subMatches = @($match.subMatches | ForEach-Object { Convert-ToUtf8Hex ([string]$_) })
        }
        $items += "$(Convert-ToUtf8Hex ([string]$match.value))@$([int]$match.firstIndex)@$($subMatches -join ',')"
    }
    return ($items -join ';')
}

function Convert-ToNativeArgument([string]$Value) {
    if ([string]::IsNullOrEmpty($Value)) { return "none" }
    return $Value
}

& cl.exe /nologo /EHsc /std:c++17 /MT /DUNICODE /D_UNICODE `
    "/I$(Join-Path $repoRoot "third_party\wtl")" `
    "/I$(Join-Path $repoRoot "src\fbe\search")" `
    "/I$(Join-Path $installDir "include")" `
    "/Fo$(Join-Path $testDir "pcre2-wrapper-smoke.obj")" `
    (Join-Path $PSScriptRoot "pcre2-wrapper-smoke.cpp") `
    "/link" "/SUBSYSTEM:CONSOLE" `
    "/LIBPATH:$(Join-Path $installDir "lib")" `
    "pcre2-16-static.lib" "/OUT:$testExe"
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

$fixturesPath = Join-Path $PSScriptRoot "regex-fixtures.json"
$fixtures = Get-Content -Raw -LiteralPath $fixturesPath -Encoding UTF8 | ConvertFrom-Json

foreach ($case in $fixtures.pcre.wrapper) {
    $expectedFirstSubMatchCount = 0
    $expectedFirstSubMatchValue = ""
    if ($case.expectedFirstSubMatchCount -ne $null) {
        $expectedFirstSubMatchCount = [int]$case.expectedFirstSubMatchCount
    } elseif ($case.expectedSubMatches -ne $null) {
        $expectedFirstSubMatchCount = @($case.expectedSubMatches).Count
    }

    if ($case.expectedFirstSubMatchValue -ne $null) {
        $expectedFirstSubMatchValue = [string]$case.expectedFirstSubMatchValue
    } elseif ($case.expectedSubMatches -ne $null -and @($case.expectedSubMatches).Count -gt 0) {
        $expectedFirstSubMatchValue = [string]$case.expectedSubMatches[0]
    }

    $expectedCollection = Convert-ExpectedMatchCollection $case.expectedMatches
    if ([string]::IsNullOrEmpty($expectedCollection)) {
        $expectedCollection = "none"
    }

    $arguments = @(
        (Convert-ToUtf8Hex ([string]$case.subject)),
        (Convert-ToUtf8Hex ([string]$case.pattern)),
        ($(if ($case.ignoreCase) { "1" } else { "0" })),
        ($(if ($case.global) { "1" } else { "0" })),
        ($(if ($case.multiline) { "1" } else { "0" })),
        ([string]$case.expectedCount),
        (Convert-ToNativeArgument (Convert-ToUtf8Hex ([string]$case.expectedFirstValue))),
        ([string]$case.expectedFirstIndex),
        ($(if ($case.expectedCompileError) { "1" } else { "0" })),
        ([string]$expectedFirstSubMatchCount),
        (Convert-ToNativeArgument (Convert-ToUtf8Hex $expectedFirstSubMatchValue)),
        $expectedCollection
    )

    Push-Location $testDir
    try {
        & $testExe @arguments
        if ($LASTEXITCODE -ne 0) {
            throw "PCRE2 wrapper-фикстура '$($case.id)' завершилась с кодом $LASTEXITCODE; args=[$($arguments -join '|')]."
        }
    }
    finally {
        Pop-Location
    }
}

Write-Host "Smoke-тест wrapper-контура PCRE2 прошёл успешно."
