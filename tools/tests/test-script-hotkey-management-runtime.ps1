[CmdletBinding()]
param([string]$FbeExe = (Join-Path $PSScriptRoot '..\..\out\Release\FBE.exe'),
    [ValidateSet(0,200,300,400,500)][int]$RefreshIterations = 0,
    [switch]$Ribbon)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$FbeExe = (Resolve-Path -LiteralPath $FbeExe).Path
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$installedIsolation = $null
$installedPassed = $false
$portableIsolation = $null
$desktop = $null
$allPassed = $false
$variables = @('FBE_NEXT_TEST_MODE','FBE_NEXT_TEST_SCENARIO','FBE_NEXT_TEST_SETTINGS_DIRECTORY','FBE_NEXT_HOTKEY_TEST_ROOT','FBE_NEXT_HOTKEY_TEST_PHASE','FBE_NEXT_HOTKEY_TEST_REFRESHES','FBE_NEXT_UI_LOCALE')
$saved = @{}; foreach ($name in $variables) { $saved[$name] = [Environment]::GetEnvironmentVariable($name) }
try {
    if ($Ribbon) {
        if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
            Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
        }
        $desktop = [FbeHiddenWindowsDesktop]::new()
    }
    foreach ($mode in 'installed','portable') {
        if ($mode -eq 'installed') {
            $installedIsolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'script-hotkeys' -AbandonedRuntimeSweepDone:$Ribbon
            $directory = $installedIsolation.Root
        } else {
            $portableIsolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'script-hotkeys-portable' -AbandonedRuntimeSweepDone:$Ribbon
            $directory = Join-Path $portableIsolation.Root $mode
            $null = New-Item -ItemType Directory -Path $directory
            Get-ChildItem -LiteralPath $portableIsolation.Root -Force | Where-Object { $_.Name -notin @('.fbe-runtime-owner.json', $mode) } | Move-Item -Destination $directory
        }
        $builtLanguage = Join-Path (Split-Path -Parent $FbeExe) 'Lang'
        if (Test-Path -LiteralPath $builtLanguage) {
            $languageTarget = Join-Path $directory 'Lang'
            $null = New-Item -ItemType Directory -Path $languageTarget -Force
            Copy-Item -Path (Join-Path $builtLanguage '*') -Destination $languageTarget -Recurse -Force
        }
        if ($mode -eq 'portable') { [IO.File]::WriteAllText((Join-Path $directory 'portable.ini'), "[Portable]`r`nDataPath=Data`r`n") }
        if ($Ribbon) {
            $settingsDirectory = Join-Path $directory $(if ($mode -eq 'portable') { 'Data/Settings' } else { 'Profile' })
            $null = New-Item -ItemType Directory -Force -Path $settingsDirectory
            [IO.File]::WriteAllText((Join-Path $settingsDirectory 'Settings.xml'),
                '<FBE><Settings ID="0"><InterfaceStyle>ribbon</InterfaceStyle></Settings></FBE>', [Text.UTF8Encoding]::new($false))
        }
        $scripts = Join-Path $directory 'Data\Scripts'
        $null = New-Item -ItemType Directory -Path (Join-Path $scripts '01_Папка'),(Join-Path $scripts '02_Другая') -Force
        foreach ($path in @('01_Папка\Повтор.js','02_Другая\Повтор.js','Root.js','01_Папка\Длинное название команды для проверки колонки.js')) {
            [IO.File]::WriteAllText((Join-Path $scripts $path), "function Run() { window.external.SetStatusBarText('hotkey-last-ran'); }", [Text.UTF8Encoding]::new($false))
        }
        $document = Join-Path $directory 'fixture.fb2'
        [IO.File]::WriteAllText($document, '<?xml version="1.0" encoding="utf-8"?><FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>prose</genre><author><first-name>Test</first-name><last-name>Author</last-name></author><book-title>Hotkeys</book-title><lang>ru</lang></title-info><document-info><author><first-name>Test</first-name><last-name>Author</last-name></author><id>hotkey-test</id><version>1.0</version></document-info></description><body><section><p>Test</p></section></body></FictionBook>', [Text.UTF8Encoding]::new($false))
        foreach ($phase in 'write','read') {
            if ($mode -eq 'portable' -and $phase -eq 'read') {
                $destination = Join-Path $portableIsolation.Root 'Portable moved with spaces'
                foreach ($path in @($directory,$destination)) {
                    if (-not [IO.Path]::GetFullPath($path).StartsWith($portableIsolation.Root + '\', [StringComparison]::OrdinalIgnoreCase)) { throw 'Unsafe fixture move.' }
                }
                Move-Item -LiteralPath $directory -Destination $destination
                $directory = $destination
            }
            $env:FBE_NEXT_TEST_MODE = '1'; $env:FBE_NEXT_TEST_SCENARIO = 'script-hotkey-management-runtime'
            $env:FBE_NEXT_TEST_SETTINGS_DIRECTORY = Join-Path $directory 'Profile'
            $env:FBE_NEXT_HOTKEY_TEST_ROOT = (Join-Path $directory 'Data\Scripts') + '\'
            $env:FBE_NEXT_HOTKEY_TEST_PHASE = $phase
            $env:FBE_NEXT_HOTKEY_TEST_REFRESHES = [string]$RefreshIterations
            $env:FBE_NEXT_UI_LOCALE = 'ru-RU'
            $report = Join-Path $directory "report-$phase.txt"
            $exe = Join-Path $directory 'FBE.exe'
            $process = if ($desktop) { $desktop.Start($exe, $directory, @("--$mode", '-b', $report, (Join-Path $directory 'fixture.fb2')), $null) }
                else { Start-Process -FilePath $exe -WorkingDirectory $directory -ArgumentList @("--$mode", '-b', ('"' + $report + '"'), ('"' + (Join-Path $directory 'fixture.fb2') + '"')) -PassThru -WindowStyle Hidden }
            $isolation = if ($mode -eq 'installed') { $installedIsolation } else { $portableIsolation }
            $timeout = if ($RefreshIterations) { 600 } else { 90 }
            $code = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario "script-hotkey-$mode-$phase" -Report $report -TimeoutSeconds $timeout
            $text = if (Test-Path -LiteralPath $report) { Get-Content -Raw -LiteralPath $report } else { '<no report>' }
            if ($code -ne 0 -or $text -notmatch '(?m)^result=pass$') { throw "Hotkey $mode/$phase failed ($code):`n$text`nLogs: $directory" }
            Write-Host "Script hotkey management $mode/$phase runtime: PASS"
        }
        if ($mode -eq 'installed') { $installedPassed = $true }
    }
    $allPassed = $true
    Write-Host 'Script hotkey management runtime passed.'
} finally {
    if ($desktop) { $desktop.Dispose() }
    foreach ($name in $variables) { [Environment]::SetEnvironmentVariable($name, $saved[$name]) }
    if ($installedIsolation) { Complete-IsolatedFbeRuntime -Isolation $installedIsolation -Passed $installedPassed }
    if ($portableIsolation) { Complete-IsolatedFbeRuntime -Isolation $portableIsolation -Passed $allPassed -PreserveContents }
}
