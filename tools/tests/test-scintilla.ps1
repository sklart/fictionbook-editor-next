[CmdletBinding()]
param(
    [ValidateSet('Win32','x64')][string]$Platform = 'Win32',
    [string]$EditorRuntimeDirectory = "",
    [switch]$RunDirectBenchmark,
    [switch]$RunLayoutBenchmark,
    [switch]$RunLayoutBenchmarkLarge,
    [switch]$RunAllocateLinesBenchmark,
    [switch]$RunMemoryBenchmark
)

$ErrorActionPreference = "Stop"

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$runtimeDirectory = if ([string]::IsNullOrWhiteSpace($EditorRuntimeDirectory)) {
    Join-Path $repoRoot $(if ($Platform -eq "x64") { "out\x64\editor-runtime" } else { "runtime" })
} else {
    $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($EditorRuntimeDirectory)
}
& (Join-Path $repoRoot "tools\build\Import-VsDevEnvironment.ps1") -Arch $(if ($Platform -eq 'x64') { 'x64' } else { 'x86' }) -HostArch x64

$testRoot = Join-Path $repoRoot $(if ($Platform -eq "x64") { "out\x64\tests" } else { "out\tests" })
New-Item -ItemType Directory -Path $testRoot -Force | Out-Null
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
# Fixture records intentionally omit optional fields; retain the pre-existing
# script behavior after the shared isolation helper enables strict mode.
Set-StrictMode -Off
$originalTemp, $originalTmp = $env:TEMP, $env:TMP
$isolation = $null; $passed = $false
try {
    # Owned roots are also reaped on the next run if PowerShell is killed.
    $env:TEMP = $testRoot; $env:TMP = $testRoot
    $isolation = New-IsolatedFbeScratchDirectory -Name 'scintilla'
    $env:TEMP = $originalTemp; $env:TMP = $originalTmp
    $testDir = $isolation.Root
    $testExe = Join-Path $testDir "scintilla-smoke.exe"

function Convert-ToUtf8Hex([string]$Text) {
    $bytes = [System.Text.Encoding]::UTF8.GetBytes($Text)
    return -join ($bytes | ForEach-Object { $_.ToString("x2") })
}

function Copy-FileWithRetry(
    [string]$Source,
    [string]$Destination,
    [int]$Attempts = 10,
    [int]$DelayMilliseconds = 200
) {
    for ($attempt = 1; $attempt -le $Attempts; $attempt++) {
        try {
            Copy-Item -LiteralPath $Source -Destination $Destination -Force -ErrorAction Stop
            return
        }
        catch {
            if ($attempt -eq $Attempts) {
                throw
            }
            Start-Sleep -Milliseconds $DelayMilliseconds
        }
    }
}

& cl.exe /nologo /EHsc /std:c++17 /MT `
    "/I$(Join-Path $repoRoot "src\fbe")" `
    "/I$(Join-Path $repoRoot "third_party\scintilla\include")" `
    "/I$(Join-Path $repoRoot "third_party\lexilla\include")" `
    "/Fo$testDir\\" `
    (Join-Path $PSScriptRoot "scintilla-smoke.cpp") `
    (Join-Path $repoRoot "src\fbe\search\ScintillaRegexSearch.cpp") `
    /link /SUBSYSTEM:CONSOLE user32.lib psapi.lib "/OUT:$testExe"
if ($LASTEXITCODE -ne 0) {
    throw "Scintilla smoke build failed: $LASTEXITCODE"
}

function Invoke-IsolatedTest {
    param(
        [Parameter(Mandatory)]
        [string]$Name,

        [Parameter(Mandatory)]
        [string[]]$Libraries,

        [Parameter(Mandatory)]
        [int]$ExpectedExitCode,

        [string[]]$Arguments = @()
    )

    if ($Name -notmatch '^[A-Za-z0-9_-]+$') { throw "Invalid Scintilla test name: $Name" }
    $caseDir = Join-Path $testDir $Name
    if (Test-Path -LiteralPath $caseDir) { throw "Scintilla test directory already exists: $caseDir" }
    New-Item -ItemType Directory -Path $caseDir | Out-Null
    Copy-FileWithRetry -Source $testExe -Destination $caseDir
    foreach ($library in $Libraries) {
        Copy-FileWithRetry -Source (Join-Path $runtimeDirectory $library) `
            -Destination $caseDir
    }

    $process = Start-Process -FilePath (Join-Path $caseDir "scintilla-smoke.exe") `
        -ArgumentList $Arguments `
        -WorkingDirectory $caseDir -Wait -PassThru -NoNewWindow
    if ($process.ExitCode -ne $ExpectedExitCode) {
        throw "$Name завершился с кодом $($process.ExitCode), ожидался код $ExpectedExitCode."
    }
}

$fixturesPath = Join-Path $PSScriptRoot "regex-fixtures.json"
$fixtures = Get-Content -Raw -LiteralPath $fixturesPath | ConvertFrom-Json

foreach ($case in $fixtures.scintilla.search) {
    $arguments = @(
        "search",
        (Convert-ToUtf8Hex ([string]$case.subject)),
        (Convert-ToUtf8Hex ([string]$case.pattern)),
        ([string]$(if ($null -ne $case.fromOffset) { $case.fromOffset } else { 0 })),
        ([string]$(if ([bool]$case.ignoreCase) { 1 } else { 0 })),
        ([string]$(if ($null -ne $case.expectedFound) { if ([bool]$case.expectedFound) { 1 } else { 0 } } else { 1 })),
        ([string]$(if ($null -ne $case.expectedStart) { $case.expectedStart } else { -1 })),
        ([string]$(if ($null -ne $case.expectedEnd) { $case.expectedEnd } else { -1 }))
    )

    Invoke-IsolatedTest -Name $case.id `
        -Libraries @("Scintilla.dll", "Lexilla.dll") `
        -ExpectedExitCode 0 `
        -Arguments $arguments
}

foreach ($case in $fixtures.scintilla.replace) {
    $arguments = @(
        "replace",
        (Convert-ToUtf8Hex ([string]$case.subject)),
        (Convert-ToUtf8Hex ([string]$case.pattern)),
        (Convert-ToUtf8Hex ([string]$case.replacement)),
        (Convert-ToUtf8Hex ([string]$case.expectedText)),
        ([string]$(if ($null -ne $case.fromOffset) { $case.fromOffset } else { 0 })),
        ([string]$(if ([bool]$case.ignoreCase) { 1 } else { 0 }))
    )

    Invoke-IsolatedTest -Name $case.id `
        -Libraries @("Scintilla.dll", "Lexilla.dll") `
        -ExpectedExitCode 0 `
        -Arguments $arguments

    if (-not [bool]$case.global) {
        $guiArguments = @(
            "replace-gui",
            (Convert-ToUtf8Hex ([string]$case.subject)),
            (Convert-ToUtf8Hex ([string]$case.pattern)),
            (Convert-ToUtf8Hex ([string]$case.replacement)),
            (Convert-ToUtf8Hex ([string]$case.expectedText)),
            ([string]$(if ($null -ne $case.fromOffset) { $case.fromOffset } else { 0 })),
            ([string]$(if ([bool]$case.ignoreCase) { 1 } else { 0 }))
        )

        Invoke-IsolatedTest -Name "$($case.id)-gui" `
            -Libraries @("Scintilla.dll", "Lexilla.dll") `
            -ExpectedExitCode 0 `
            -Arguments $guiArguments
    }
}

$dependencyProbe = $fixtures.scintilla.search | Select-Object -First 1
$dependencyArguments = @(
    "search",
    (Convert-ToUtf8Hex ([string]$dependencyProbe.subject)),
    (Convert-ToUtf8Hex ([string]$dependencyProbe.pattern)),
    "0",
    "0",
    "1",
    ([string]$dependencyProbe.expectedStart),
    ([string]$dependencyProbe.expectedEnd)
)

Invoke-IsolatedTest -Name "missing-lexilla" `
    -Libraries @("Scintilla.dll") -ExpectedExitCode 1 `
    -Arguments $dependencyArguments
Invoke-IsolatedTest -Name "missing-scintilla" `
    -Libraries @("Lexilla.dll") -ExpectedExitCode 1 `
    -Arguments $dependencyArguments

function Invoke-ScintillaBenchmark([string]$Mode) {
    $benchmarkDir = Join-Path $testDir $Mode
    if (Test-Path -LiteralPath $benchmarkDir) { throw "Scintilla benchmark directory already exists: $benchmarkDir" }
    New-Item -ItemType Directory -Path $benchmarkDir | Out-Null
    Copy-FileWithRetry -Source $testExe -Destination $benchmarkDir
    foreach ($library in @("Scintilla.dll", "Lexilla.dll")) {
        Copy-FileWithRetry -Source (Join-Path $runtimeDirectory $library) -Destination $benchmarkDir
    }
    Push-Location $benchmarkDir
    try {
        & .\scintilla-smoke.exe $Mode
        if ($LASTEXITCODE -ne 0) {
            throw "Scintilla benchmark '$Mode' завершился с кодом $LASTEXITCODE."
        }
    }
    finally {
        Pop-Location
    }
}

if ($RunDirectBenchmark) {
    Invoke-ScintillaBenchmark 'direct-benchmark'
}

if ($RunLayoutBenchmark) {
    Invoke-ScintillaBenchmark 'layout-benchmark'
}

if ($RunLayoutBenchmarkLarge) {
    Invoke-ScintillaBenchmark 'layout-benchmark-large'
}

if ($RunAllocateLinesBenchmark) {
    Invoke-ScintillaBenchmark 'allocate-lines-benchmark'
}

if ($RunMemoryBenchmark) {
    foreach ($mode in @('memory-benchmark-1', 'memory-benchmark-5', 'memory-benchmark-20')) {
        Invoke-ScintillaBenchmark $mode
    }
}

    $passed = $true
    Write-Host "Smoke-тесты Scintilla, включая проверки отказа зависимостей, прошли успешно."
} finally {
    try {
        $env:TEMP = $testRoot; $env:TMP = $testRoot
        if ($isolation) { Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $passed }
    } finally { $env:TEMP = $originalTemp; $env:TMP = $originalTmp }
}
