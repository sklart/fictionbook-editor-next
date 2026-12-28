[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FbeExe,
    [Parameter(Mandatory)][string]$EvidenceDirectory,
    [string]$ExportPdfDll,
    [ValidateSet('Win32', 'x64')][string]$Platform = 'x64',
    [ValidateSet('portable', 'installed')][string]$Mode = 'portable',
    [string]$Python = 'python.exe'
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
    Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
}
$evidence = (New-Item -ItemType Directory -Force $EvidenceDirectory).FullName
$driver = Join-Path $evidence 'PrintPdfEditorDriver.exe'
$arch = if ($Platform -eq 'Win32') { 'x86' } else { 'x64' }
. (Join-Path $PSScriptRoot '../build/Import-VsDevEnvironment.ps1') -Arch $arch -PlatformToolset v143 -VcVarsVersion 14.44
& cl.exe /nologo /std:c++17 /EHsc /utf-8 /W4 /WX "/Fo$evidence\PrintPdfEditorDriver.obj" (
    Join-Path $PSScriptRoot 'PrintPdfEditorDriver.cpp'
) /link user32.lib shell32.lib oleacc.lib ole32.lib oleaut32.lib "/OUT:$driver"
if ($LASTEXITCODE) { throw 'Could not compile the PDF editor driver.' }

$iso = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name "pdf-batch-$Mode" -AbandonedRuntimeSweepDone
$desktop = $null
$editor = $null
$passed = $false
try {
    $worker = Join-Path $iso.Runtime 'FBEConvertCLI.exe'
    if ($ExportPdfDll) {
        Copy-Item -LiteralPath $ExportPdfDll -Destination (Join-Path $iso.Runtime 'Plugins/ExportPDF.dll') -Force
    }
    $settings = New-IsolatedFbeSettingsSeed $iso
    $seed = [IO.File]::ReadAllText($settings).Replace('</Settings>', '<CheckScriptsOnStartup>false</CheckScriptsOnStartup></Settings>')
    [IO.File]::WriteAllText($settings, $seed)
    $inputs = Join-Path $iso.Root 'books'
    $cliOutput = Join-Path $evidence 'cli'
    $guiOutput = Join-Path $evidence 'gui'
    New-Item -ItemType Directory -Force $inputs, $cliOutput, $guiOutput | Out-Null
    $active = Join-Path $iso.Root 'current.fb2'
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'fb2-validate-valid-smoke.fb2') -Destination $active
    $first = Join-Path $inputs '01-first.fb2'
    $bad = Join-Path $inputs '02-damaged.fb2'
    $last = Join-Path $inputs '03-книга.fb2'
    Copy-Item -LiteralPath $active -Destination $first
    [IO.File]::WriteAllText($last, [IO.File]::ReadAllText($active).Replace('Smoke</p>', 'Вторая книга</p>'))
    [IO.File]::WriteAllText($bad, '<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><body><section')
    $sources = @($first, $bad, $last)
    $hashes = @(Get-FileHash -LiteralPath (@($active) + $sources) | ForEach-Object Hash)

    $profile = Join-Path $evidence 'profile.json'
    $values = @{ PagePreset = 'a5'; MirrorMargins = 1; GutterMm = 4.25; BodyFontPt = 12.25; IncludePageNumbers = 1 }
    @{ schemaVersion = 1; converters = @{ 'export-pdf' = $values } } |
        ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $profile -Encoding utf8
    $formats = @(& $worker --formats | ForEach-Object {
        if ($_ -match '^export ([a-z0-9-]+) ') { $Matches[1] }
    })
    if ($LASTEXITCODE -or 'pdf' -notin $formats) { throw 'The PDF format is unavailable.' }
    $preferences = @{ Conflict = 2; Placement = 0 }
    foreach ($format in $formats) { $preferences["Format.$format"] = [int]($format -eq 'pdf') }
    $settingsDir = Split-Path -Parent $settings
    $pluginSettings = Join-Path $settingsDir 'Plugins'
    New-Item -ItemType Directory -Force $pluginSettings | Out-Null
    $suffix = if ($Mode -eq 'installed') { '.profile.json' } else { '.json' }
    $stored = $values.Clone()
    $stored.GutterMm = '4.25'
    $stored.BodyFontPt = '12.25'
    foreach ($item in @{ 'export-pdf' = $stored; 'batch-export' = $preferences }.GetEnumerator()) {
        @{ schemaVersion = 1; values = $item.Value } | ConvertTo-Json -Depth 4 |
            Set-Content -LiteralPath (Join-Path $pluginSettings ($item.Key + $suffix)) -Encoding utf8
    }
    $previousPdf = Join-Path $evidence 'previous.pdf'
    & $worker export $active --format pdf --profile $profile --output-file $previousPdf --no-report
    if ($LASTEXITCODE -ne 0) { throw 'Could not prepare the previous PDF.' }
    $previousHash = (Get-FileHash -LiteralPath $previousPdf).Hash
    Copy-Item -LiteralPath $previousPdf -Destination (Join-Path $inputs '02-damaged.pdf')
    Copy-Item -LiteralPath $previousPdf -Destination (Join-Path $cliOutput '02-damaged.pdf')
    if ($Mode -eq 'installed') { Remove-Item -LiteralPath (Join-Path $iso.Runtime 'portable.ini') }

    $inputDesktop = [FbeHiddenWindowsDesktop]::InputDesktopName()
    $desktop = [FbeHiddenWindowsDesktop]::new()
    $report = Join-Path $evidence 'editor.txt'
    $startup = Join-Path $evidence 'startup.txt'
    $editor = $desktop.Start($iso.Exe, $iso.Runtime, [string[]]@("--$Mode", $active), @{
        FBE_NEXT_TEST_MODE = '1'
        FBE_NEXT_TEST_SETTINGS_DIRECTORY = $settingsDir
        FBE_NEXT_TEST_STARTUP_BREADCRUMB = $startup
    })
    $null = $editor.Handle
    $ready = $false
    $deadline = [DateTime]::UtcNow.AddSeconds(35)
    while (!$editor.HasExited -and [DateTime]::UtcNow -lt $deadline) {
        if ((Test-Path -LiteralPath $startup) -and
            (Get-Content -LiteralPath $startup -Raw) -match '(?m)^run-message-loop-start\s*$') {
            $ready = $true
            break
        }
        Start-Sleep -Milliseconds 100
    }
    if (!$ready) { throw "Editor startup timed out. Evidence: $startup" }
    $probe = $desktop.Start($driver, $evidence, [string[]](@('--batch', $editor.Id, $report) + $sources), @{})
    if (!$probe.WaitForExit(45000)) {
        $probe.Kill()
        $probe.WaitForExit()
        throw "The batch driver timed out. Evidence: $report"
    }
    if ($probe.ExitCode -ne 0) { throw "The batch driver failed. Evidence: $report" }
    if ((Wait-IsolatedFbeProcess -Process $editor -Isolation $iso -Scenario 'pdf-batch' -Report $report -TimeoutSeconds 12) -ne 0) {
        throw 'The batch editor did not exit successfully.'
    }
    if ([FbeHiddenWindowsDesktop]::InputDesktopName() -ne $inputDesktop) { throw 'The input desktop changed.' }

    $cliReport = Join-Path $evidence 'cli-report.json'
    $previousMode = $env:FBE_NEXT_TEST_MODE
    $previousDirectory = $env:FBE_NEXT_TEST_SETTINGS_DIRECTORY
    try {
        $env:FBE_NEXT_TEST_MODE = '1'
        $env:FBE_NEXT_TEST_SETTINGS_DIRECTORY = $settingsDir
        & $worker export @sources --format pdf --profile $profile --output $cliOutput --overwrite --report $cliReport
        if ($LASTEXITCODE -ne 2) { throw 'Expected a partly successful PDF batch.' }
    } finally {
        $env:FBE_NEXT_TEST_MODE = $previousMode
        $env:FBE_NEXT_TEST_SETTINGS_DIRECTORY = $previousDirectory
    }
    $jobs = (Get-Content -LiteralPath $cliReport -Raw | ConvertFrom-Json).jobs
    $errors = @($jobs | Where-Object status -eq 'error')
    if ($jobs.Count -ne 3 -or $errors.Count -ne 1 -or (Split-Path -Leaf $errors[0].source) -ne '02-damaged.fb2') {
        throw 'Unexpected PDF batch report.'
    }
    if (Compare-Object $hashes @(Get-FileHash -LiteralPath (@($active) + $sources) | ForEach-Object Hash)) {
        throw 'A source FB2 was modified.'
    }
    foreach ($folder in $inputs, $cliOutput) {
        if ((Get-FileHash -LiteralPath (Join-Path $folder '02-damaged.pdf')).Hash -ne $previousHash) {
            throw 'The previous PDF for the damaged FB2 was changed.'
        }
    }
    $guiFiles = @(Get-ChildItem -LiteralPath $inputs -File)
    if ($guiFiles.Count -ne 6) { throw 'Unexpected output formats in the GUI batch.' }
    Copy-Item -LiteralPath (Join-Path $inputs '01-first.pdf'), (Join-Path $inputs '03-книга.pdf') -Destination $guiOutput
    $analysis = @'
from pathlib import Path
import sys
import pikepdf
import pymupdf

root = Path(sys.argv[1])
for name in ('01-first.pdf', '03-книга.pdf'):
    paths = [root / kind / name for kind in ('gui', 'cli')]
    for path in paths:
        with pikepdf.open(path, attempt_recovery=False) as doc:
            assert len(doc.pages) == 1 and not doc.check_pdf_syntax(), path
            _, _, width, height = map(float, doc.pages[0].MediaBox)
            assert abs(width - 148 * 72 / 25.4) < 0.1 and abs(height - 210 * 72 / 25.4) < 0.1, path
    with pymupdf.open(paths[0]) as gui, pymupdf.open(paths[1]) as cli:
        expected, actual = gui[0].get_text('words'), cli[0].get_text('words')
        assert expected and any('документ' in word[4] for word in expected), name
        for left, right in zip(expected, actual, strict=True):
            assert left[4] == right[4] and max(abs(left[i] - right[i]) for i in range(4)) < 0.05, name
print('GUI and CLI PDF size, text and word positions matched.')
'@
    $analysis | & $Python - $evidence
    if ($LASTEXITCODE) { throw 'GUI and CLI produced different PDF content.' }
    $passed = $true
    Write-Host "PDF batch ($Platform, $Mode) passed. Evidence: $evidence"
} finally {
    if ($editor -and !$editor.HasExited) { $null = Stop-IsolatedRuntimeProcess $editor }
    try { Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed -PreserveContents }
    finally { if ($desktop) { $desktop.Dispose() } }
}
$global:LASTEXITCODE = 0
