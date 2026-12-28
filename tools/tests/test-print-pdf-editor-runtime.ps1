[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FbeExe,
    [Parameter(Mandatory)][string]$EvidenceDirectory,
    [ValidateSet('Win32', 'x64')][string]$Platform = 'x64',
    [ValidateSet('Source', 'Visual')][string]$View = 'Source',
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
$driverSource = Join-Path $PSScriptRoot 'PrintPdfEditorDriver.cpp'
& cl.exe /nologo /std:c++17 /EHsc /utf-8 /W4 /WX "/Fo$evidence\PrintPdfEditorDriver.obj" $driverSource /link user32.lib oleacc.lib ole32.lib oleaut32.lib "/OUT:$driver"
if ($LASTEXITCODE) { throw 'Could not compile the PDF editor driver.' }

$isolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'pdf-editor' -AbandonedRuntimeSweepDone
$desktop = $null
$editor = $null
$passed = $false
try {
    $settings = New-IsolatedFbeSettingsSeed $isolation
    $seed = [IO.File]::ReadAllText($settings).Replace('</Settings>', '<CheckScriptsOnStartup>false</CheckScriptsOnStartup></Settings>')
    [IO.File]::WriteAllText($settings, $seed)
    $fixture = Join-Path $isolation.Root 'pdf-editor.fb2'
    $pdf = [IO.Path]::ChangeExtension($fixture, '.pdf')
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'fb2-validate-valid-smoke.fb2') -Destination $fixture
    $original = (Get-FileHash -LiteralPath $fixture).Hash
    $plugins = Join-Path $isolation.Runtime 'Plugins'
    $catalog = Get-Content -LiteralPath (Join-Path $plugins 'plugins.json') -Raw | ConvertFrom-Json
    $exporters = @($catalog.plugins | Where-Object { $_.type -eq 'Export' -and
        (Test-Path -LiteralPath (Join-Path $plugins $_.module) -PathType Leaf) })
    $index = [Array]::IndexOf([string[]]$exporters.id, 'export-pdf')
    if ($index -lt 0) { throw 'ExportPDF was not found in the staged editor.' }
    @{
        platform = $Platform
        view = $View
        editorSha256 = (Get-FileHash -LiteralPath $isolation.Exe).Hash
        pluginSha256 = (Get-FileHash -LiteralPath (Join-Path $plugins $exporters[$index].module)).Hash
    } | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $evidence 'provenance.json') -Encoding utf8
    $resource = Get-Content -LiteralPath (Join-Path $PSScriptRoot '../../src/fbe/resource.h') -Raw
    $base = [regex]::Match($resource, '(?m)^#define ID_PLUGIN_EXPORT_FIRST\s+(\d+)').Groups[1].Value
    if (!$base) { throw 'Export command range was not found.' }
    $command = [int]$base + $index
    $inputDesktop = [FbeHiddenWindowsDesktop]::InputDesktopName()
    $desktop = [FbeHiddenWindowsDesktop]::new()
    $editor = $desktop.Start($isolation.Exe, $isolation.Runtime, [string[]]@('--portable', $fixture), @{
        FBE_NEXT_TEST_MODE = '1'
        FBE_NEXT_TEST_SETTINGS_DIRECTORY = Join-Path $isolation.DataPath 'Settings'
    })
    $null = $editor.Handle
    $report = Join-Path $evidence 'editor.txt'
    $probe = $desktop.Start($driver, $evidence, [string[]]@($editor.Id, $command, $pdf, $report, $View), @{})
    $null = $probe.Handle
    if (!$probe.WaitForExit(60000)) {
        $probe.Kill()
        $probe.WaitForExit()
        throw "The PDF editor driver timed out. Report: $report"
    }
    if ($probe.ExitCode -ne 0) { throw "The PDF editor driver failed. Report: $report" }
    if ([FbeHiddenWindowsDesktop]::InputDesktopName() -ne $inputDesktop) { throw 'The input desktop changed.' }
    if ((Get-FileHash -LiteralPath $fixture).Hash -ne $original) { throw 'Export modified the original FB2.' }
    Copy-Item -LiteralPath $pdf -Destination $evidence
    $markers = if ($View -eq 'Visual') { @('VISUAL PDF MARKER') } else { @('UNSAVED PDF MARKER', 'PDF REPLACEMENT MARKER') }
    $check = 'import sys, pymupdf; doc=pymupdf.open(sys.argv[1]); text=" ".join(" ".join(page.get_text().split()) for page in doc); assert all(marker in text for marker in sys.argv[2:]), ascii(text)'
    & $Python -c $check $pdf @markers
    if ($LASTEXITCODE) { throw 'The PDF is missing an unsaved edit.' }
    $passed = $true
    Write-Host "Editor PDF snapshot ($View) and undo/redo passed. Evidence: $evidence"
} finally {
    if ($editor -and !$editor.HasExited) { $null = Stop-IsolatedRuntimeProcess $editor }
    try { Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $passed -PreserveContents }
    finally { if ($desktop) { $desktop.Dispose() } }
}
