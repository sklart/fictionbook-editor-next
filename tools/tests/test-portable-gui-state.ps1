<# Full-only, deterministic GUI E2E for a materialised portable package. #>
[CmdletBinding()]
param([Parameter(Mandatory)][string]$PackageDirectory,
    [ValidateSet('Win32','x64')][string]$Platform='Win32', [string]$ReportPath,
    [string]$RunId)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'PortableHotkeyFixture.ps1')
& (Join-Path $PSScriptRoot 'test-portable-hotkey-fixture.ps1')
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$package = (Resolve-Path -LiteralPath $PackageDirectory).Path
. (Join-Path $PSScriptRoot '../build/PeBinaryMetrics.ps1')
$machine=if ($Platform -eq 'x64') {'0x8664'} else {'0x014c'}
$packageExe=Join-Path $package 'FBE.exe'
if ((Get-FbePeMetrics -Path $packageExe).machine -ne $machine) { throw 'Portable GUI package has the wrong PE platform.' }
$exeHash=(Get-FileHash -LiteralPath $packageExe).Hash
if (!$RunId) { $RunId=[guid]::NewGuid().ToString('N') }
if ($RunId -notmatch '^[a-f0-9]{32}$') { throw 'Invalid portable GUI run ID.' }
$prefix=if ($Platform -eq 'x64') {'out/x64'} else {'out'}
$testRoot=Join-Path $root "$prefix/tests/portable-gui-state/$RunId"
if (!$ReportPath) { $ReportPath=Join-Path $testRoot 'summary.json' }
if (Test-Path -LiteralPath $testRoot) { throw 'Portable GUI run directory already exists.' }
New-Item -ItemType Directory -Force -Path $testRoot | Out-Null
New-Item -ItemType Directory -Force -Path (Split-Path -Parent ($ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($ReportPath))) | Out-Null
$scenarios=[Collections.Generic.List[string]]::new()
@{schemaVersion=1;status='RUNNING';runId=$RunId;platform=$Platform;machine=$machine;executableSha256=$exeHash} |
    ConvertTo-Json | Set-Content -LiteralPath $ReportPath -Encoding utf8

function Get-FileTreeSnapshot([string]$Directory) {
    if (-not (Test-Path -LiteralPath $Directory -PathType Container)) { return '<absent>' }
    return (Get-ChildItem -LiteralPath $Directory -Recurse -File | Sort-Object FullName | ForEach-Object {
        "$($_.FullName)|$($_.Length)|$($_.LastWriteTimeUtc.Ticks)|$((Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash)"
    }) -join "`n"
}
function Get-RegistrySnapshot([string]$Key) {
    $previousErrorActionPreference = $ErrorActionPreference
    try {
        $ErrorActionPreference = 'Continue'
        $output = & reg.exe query $Key /s 2>&1
    } finally {
        $ErrorActionPreference = $previousErrorActionPreference
    }
    if ($LASTEXITCODE -eq 1) { return '<absent>' }
    if ($LASTEXITCODE -ne 0) { throw "reg.exe query failed for ${Key}: $output" }
    return (($output | ForEach-Object { [string]$_ }) -join "`n").Trim()
}
function Invoke-PortableStateScenario([string]$Scenario) {
    $oldMode = $env:FBE_NEXT_TEST_MODE; $oldScenario = $env:FBE_NEXT_TEST_SCENARIO
    try {
        $env:FBE_NEXT_TEST_MODE = '1'; $env:FBE_NEXT_TEST_SCENARIO = $Scenario
        $process = Start-Process -FilePath (Join-Path $testRoot 'FBE.exe') -ArgumentList @('--portable', $fixture) -WorkingDirectory $testRoot -Wait -PassThru
        if ($process.ExitCode -ne 0) { throw "Portable GUI state scenario $Scenario exited with $($process.ExitCode)." }
        $scenarios.Add($Scenario)
    } finally {
        $env:FBE_NEXT_TEST_MODE = $oldMode; $env:FBE_NEXT_TEST_SCENARIO = $oldScenario
    }
}
function Get-ScriptUid([string]$RelativePath) {
    [xml]$registry = Get-Content -Raw -Encoding Unicode -LiteralPath (Join-Path $settings 'ScriptRegistry.xml')
    $entries = @($registry.Scripts.Script | Where-Object { $_.path -eq $RelativePath })
    if ($entries.Count -ne 1 -or -not $entries[0].uid) { throw "Missing unique script identity: $RelativePath" }
    return [string]$entries[0].uid
}

$registryKeys = @(
    'HKCU\Software\FBETeam\FictionBook Editor Next',
    'HKCU\Software\Classes\FictionBook.2', 'HKCU\Software\Classes\.fb2',
    'HKCU\Software\Classes\TypeLib\{37B16C7D-4400-4D7D-AA35-14C74E265EA4}',
    'HKCU\Software\Classes\CLSID\{3C19F5A2-2EC8-4EC7-B7A9-F4910B4CDD82}',
    'HKCU\Software\Classes\CLSID\{C3098839-EF69-4DE5-B27D-1E80051CA843}',
    'HKCU\Software\Classes\CLSID\{09B5ABFF-177E-4C03-98D0-9EF4E1C9DB56}',
    'HKCU\Software\Classes\CLSID\{36FCFB2D-C3D8-4B81-ABC1-5A09CA846515}'
)
$installedData = Join-Path $env:LOCALAPPDATA 'FBE Next'
$installedBefore = Get-FileTreeSnapshot $installedData
$registryBefore = @{}; foreach ($key in $registryKeys) { $registryBefore[$key] = Get-RegistrySnapshot $key }

Copy-Item -Path (Join-Path $package '*') -Destination $testRoot -Recurse -Force
if ((Get-FileHash -LiteralPath (Join-Path $testRoot 'FBE.exe')).Hash -ne $exeHash) { throw 'Portable GUI test copy differs from the package.' }
$fixture = Join-Path $testRoot 'portable-state-sentinel.fb2'
Copy-Item -LiteralPath (Join-Path $root 'tools\tests\fb2-metadata-cyrillic-smoke.fb2') -Destination $fixture

# The real GUI creates and reloads these values through a test-only,
# self-closing scenario; no SendKeys, timing sleeps, or user profile writes.
Invoke-PortableStateScenario 'portable-state-write'
$data = Join-Path $testRoot 'Data'
$settings = Join-Path $data 'Settings'
foreach ($path in @(
    (Join-Path $settings 'Settings.xml'), (Join-Path $settings 'Hotkeys.xml'),
    (Join-Path $settings 'Words.xml'), (Join-Path $settings 'MRU.xml'), (Join-Path $settings 'Toolbars.xml'),
    (Join-Path $data 'Diagnostics\portable-state-sentinel.txt'),
    (Join-Path $data 'Recovery\Recovery.fb2')
)) { if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Portable GUI did not persist $path." } }
if ((Get-Content -Raw -LiteralPath (Join-Path $settings 'Words.xml')) -notmatch 'portable-state-sentinel') { throw 'Words sentinel was not persisted.' }
if ((Get-Content -Raw -Encoding Unicode -LiteralPath (Join-Path $settings 'MRU.xml')) -notmatch 'portable-state-sentinel\.fb2') { throw 'MRU sentinel was not persisted.' }
$hotkeysXml = Get-Content -Raw -LiteralPath (Join-Path $settings 'Hotkeys.xml')
if ($hotkeysXml -notmatch '<Name>Words</Name>\s*<Accel>13;135</Accel>') { throw 'Hotkeys exact sentinel Ctrl+Shift+F24 was not persisted.' }
$settingsXml = Get-Content -Raw -LiteralPath (Join-Path $settings 'Settings.xml')
if ($settingsXml -notmatch '<Toolbars>[^<]*60160,\d+,731;') { throw 'Toolbar exact sentinel width for the first rebar band was not persisted.' }
$portableToolbarsXml = Get-Content -Raw -Encoding Unicode -LiteralPath (Join-Path $settings 'Toolbars.xml')
[xml]$portableToolbars = $portableToolbarsXml
if ($portableToolbars.Toolbars.version -ne '2' -or
    @($portableToolbars.SelectNodes('/Toolbars/Toolbar[@id="commands" and @kind="commands"]')).Count -ne 1 -or
    @($portableToolbars.SelectNodes('/Toolbars/Toolbar[@id="scripts-main" and @kind="scripts"]')).Count -ne 1) { throw 'Portable toolbar layout was not persisted as versioned structured data.' }
$persistedSnapshot = Get-FileTreeSnapshot $data

Invoke-PortableStateScenario 'portable-state-read'
$report = Get-Content -Raw -LiteralPath (Join-Path $data 'Diagnostics\portable-state-report.txt')
foreach ($state in @('settings','hotkeys','words','locale','mru','toolbar','scripts','diagnostics','recovery')) {
    if ($report -notmatch "(?m)^$state=1$") { throw "Portable state was not read after restart: $state." }
}
if ($report -notmatch '(?m)^result=pass$') { throw "Portable GUI state readback failed:`n$report" }

# Simulate a portable copy which was moved from E: to the current package.
# The old entry must be migrated by its relative script suffix; a missing peer
# must not prevent that migration.
$scriptTemplate = Get-ChildItem -LiteralPath (Join-Path $root 'runtime\Scripts') -Recurse -Filter '*.js' |
    Where-Object { (Get-Content -Raw -LiteralPath $_.FullName) -match 'function\s+Run\s*\(' } |
    Select-Object -First 1
if ($null -eq $scriptTemplate) { throw 'Could not locate a valid script fixture with Run().' }
Copy-Item -LiteralPath $scriptTemplate.FullName -Destination (Join-Path $data 'Scripts\foo.js') -Force
New-Item -ItemType Directory -Path (Join-Path $data 'Scripts\tools') -Force | Out-Null
Copy-Item -LiteralPath $scriptTemplate.FullName -Destination (Join-Path $data 'Scripts\tools\foo.js') -Force
$iconTemplate = Get-ChildItem -LiteralPath (Join-Path $root 'runtime\Scripts') -Recurse -Filter '*.ico' | Select-Object -First 1
if ($null -eq $iconTemplate) { throw 'Could not locate a script icon fixture.' }
Copy-Item -LiteralPath $iconTemplate.FullName -Destination (Join-Path $data 'Scripts\foo.ico') -Force
$legacyHotkeys = [xml]::new()
$legacyHotkeys.PreserveWhitespace = $true
$legacyHotkeys.Load((Join-Path $settings 'Hotkeys.xml'))
$legacyScriptEntries = @"
<Hotkeys>
    <Hotkey><Name>E:\BeforeMove\Scripts\tools\foo.js</Name><Accel>9;120</Accel></Hotkey>
    <Hotkey><Name>E:\BeforeMove\Scripts\missing.js</Name><Accel>9;121</Accel></Hotkey>
</Hotkeys>
"@
Set-PortableLegacyScriptHotkeys -Document $legacyHotkeys -EntriesXml $legacyScriptEntries
$legacyHotkeys.Save((Join-Path $settings 'Hotkeys.xml'))
Invoke-PortableStateScenario 'portable-legacy-hotkey-read'
$legacyReport = Get-Content -Raw -LiteralPath (Join-Path $data 'Diagnostics\portable-state-report.txt')
if ($legacyReport -notmatch '(?m)^legacy-hotkey=1$' -or $legacyReport -notmatch '(?m)^result=pass$') { throw "Moved portable legacy hotkey was not migrated:`n$legacyReport" }
$migratedHotkeys = Get-Content -Raw -LiteralPath (Join-Path $settings 'Hotkeys.xml')
$fooUid = Get-ScriptUid 'tools/foo.js'
if ($migratedHotkeys -notmatch ([regex]::Escape("<Name>script:$fooUid</Name>")) -or $migratedHotkeys -match 'BeforeMove|missing\.js') { throw 'Legacy Hotkeys.xml did not choose the UID of the longest valid relative script suffix.' }

# Exercise a real non-empty customization using a deterministic script catalog.
# Keep foo.js for the independent legacy-hotkey migration case above, but make
# the toolbar fixture independent of the developer's installed Scripts folder.
$testScripts = Join-Path $data 'Scripts\Test'
New-Item -ItemType Directory -Path $testScripts -Force | Out-Null
Copy-Item -LiteralPath $scriptTemplate.FullName -Destination (Join-Path $testScripts 'Alpha.js') -Force
Copy-Item -LiteralPath $scriptTemplate.FullName -Destination (Join-Path $testScripts 'Beta.js') -Force
Invoke-PortableStateScenario 'portable-toolbar-layout-write'
$nonEmptyWriteReport = Get-Content -Raw -LiteralPath (Join-Path $data 'Diagnostics\portable-state-report.txt')
if ($nonEmptyWriteReport -notmatch '(?m)^alpha-catalog=1$' -or $nonEmptyWriteReport -notmatch '(?m)^beta-catalog=1$' -or $nonEmptyWriteReport -notmatch '(?m)^nonempty-command=1$' -or $nonEmptyWriteReport -notmatch '(?m)^nonempty-scripts=1$' -or $nonEmptyWriteReport -notmatch '(?m)^last-script-beta=1$' -or $nonEmptyWriteReport -notmatch '(?m)^result=pass$') { throw "Could not create non-empty portable toolbar fixture:`n$nonEmptyWriteReport" }
$nonEmptyToolbars = Get-Content -Raw -Encoding Unicode -LiteralPath (Join-Path $settings 'Toolbars.xml')
$alphaUid = Get-ScriptUid 'test/alpha.js'; $betaUid = Get-ScriptUid 'test/beta.js'
[xml]$nonEmptyLayout = $nonEmptyToolbars
$scriptItems = @($nonEmptyLayout.SelectNodes('/Toolbars/Toolbar[@id="scripts-main"]/*'))
if ($scriptItems.Count -ne 3 -or $scriptItems[0].LocalName -ne 'Script' -or $scriptItems[0].uid -ne $alphaUid -or
    $scriptItems[1].LocalName -ne 'Separator' -or $scriptItems[2].LocalName -ne 'Script' -or $scriptItems[2].uid -ne $betaUid -or
    $nonEmptyLayout.Toolbars.LastScript.uid -ne $betaUid) { throw 'Scripts toolbar or last script did not persist exact script identities and order.' }
Invoke-PortableStateScenario 'portable-toolbar-layout-read'
$nonEmptyReadReport = Get-Content -Raw -LiteralPath (Join-Path $data 'Diagnostics\portable-state-report.txt')
if ($nonEmptyReadReport -notmatch '(?m)^nonempty-command=1$' -or $nonEmptyReadReport -notmatch '(?m)^nonempty-scripts=1$' -or $nonEmptyReadReport -notmatch '(?m)^last-script-beta=1$' -or $nonEmptyReadReport -notmatch '(?m)^result=pass$') { throw "Non-empty portable toolbar layout was not restored exactly after restart:`n$nonEmptyReadReport" }

# Missing scripts are omitted from the live HWND, while v2 retains their UIDs
# so the customization reconnects when the script returns.
Remove-Item -LiteralPath (Join-Path $testScripts 'Beta.js') -Force
Invoke-PortableStateScenario 'portable-toolbar-missing-script-read'
$missingScriptReport = Get-Content -Raw -LiteralPath (Join-Path $data 'Diagnostics\portable-state-report.txt')
if ($missingScriptReport -notmatch '(?m)^missing-script-safe=1$' -or $missingScriptReport -notmatch '(?m)^result=pass$') { throw "Missing script was not safely handled during toolbar restore:`n$missingScriptReport" }
$missingScriptToolbars = Get-Content -Raw -Encoding Unicode -LiteralPath (Join-Path $settings 'Toolbars.xml')
[xml]$missingLayout = $missingScriptToolbars
if (@($missingLayout.SelectNodes('/Toolbars/Toolbar[@id="scripts-main"]/Script') | Where-Object { $_.uid -eq $betaUid }).Count -ne 1 -or
    @($missingLayout.SelectNodes('/Toolbars/LastScript')).Count -ne 0) { throw 'Unavailable script identity was lost or the unavailable last-script command remained active.' }
Copy-Item -LiteralPath $scriptTemplate.FullName -Destination (Join-Path $testScripts 'Beta.js') -Force
Invoke-PortableStateScenario 'portable-toolbar-returned-script-read'
$restoredReport = Get-Content -Raw -LiteralPath (Join-Path $data 'Diagnostics\portable-state-report.txt')
if ($restoredReport -notmatch '(?m)^nonempty-scripts=1$' -or $restoredReport -notmatch '(?m)^last-script-beta=0$' -or $restoredReport -notmatch '(?m)^result=pass$') { throw "Returned script did not reconnect to its saved UID:`n$restoredReport" }

# An explicitly empty toolbar is a valid customization, not a missing/corrupt
# settings file.  Verify it survives a second real application start.
Invoke-PortableStateScenario 'portable-toolbar-empty-write'
$emptyToolbarXml = Get-Content -Raw -Encoding Unicode -LiteralPath (Join-Path $settings 'Toolbars.xml')
[xml]$emptyLayout = $emptyToolbarXml
foreach ($id in @('commands', 'scripts-main')) {
    $toolbar = @($emptyLayout.SelectNodes("/Toolbars/Toolbar[@id='$id']"))
    if ($toolbar.Count -ne 1 -or $toolbar[0].ChildNodes.Count -ne 0) { throw 'Empty portable toolbars were not serialized explicitly.' }
}
Invoke-PortableStateScenario 'portable-toolbar-empty-read'
$emptyReport = Get-Content -Raw -LiteralPath (Join-Path $data 'Diagnostics\portable-state-report.txt')
if ($emptyReport -notmatch '(?m)^empty-toolbar=1$' -or $emptyReport -notmatch '(?m)^result=pass$') { throw "Empty portable toolbar was replaced by default after restart:`n$emptyReport" }

# A removed script recorded in a saved toolbar must be ignored; it must not
# resurrect the default scripts toolbar.
@"
<Toolbars version="1">
  <Toolbar name="Command">
  </Toolbar>
  <Toolbar name="Scripts">
    <Script path="deleted-script.js" />
  </Toolbar>
</Toolbars>
"@ | Set-Content -LiteralPath (Join-Path $settings 'Toolbars.xml') -Encoding Unicode
Invoke-PortableStateScenario 'portable-toolbar-empty-read'
$deletedScriptReport = Get-Content -Raw -LiteralPath (Join-Path $data 'Diagnostics\portable-state-report.txt')
if ($deletedScriptReport -notmatch '(?m)^empty-toolbar=1$') { throw 'Deleted saved script reset a toolbar to its defaults.' }
$rewrittenToolbars = Get-Content -Raw -Encoding Unicode -LiteralPath (Join-Path $settings 'Toolbars.xml')
if ($rewrittenToolbars -match 'deleted-script\.js') { throw 'Deleted script remained in the saved toolbar after restart.' }

# A truncated portable file must be ignored as a whole: startup keeps defaults
# rather than applying the command section seen before the truncation.
Set-Content -LiteralPath (Join-Path $settings 'Toolbars.xml') -Value '<Toolbars version="1"><Toolbar name="Command"><Command id="1" />' -Encoding Unicode
Invoke-PortableStateScenario 'portable-toolbar-malformed-read'
$malformedReport = Get-Content -Raw -LiteralPath (Join-Path $data 'Diagnostics\portable-state-report.txt')
if ($malformedReport -notmatch '(?m)^defaults-kept=1$' -or $malformedReport -notmatch '(?m)^result=pass$') { throw "Malformed Toolbars.xml partially changed live toolbar state:`n$malformedReport" }

# Exercise all discovery outcomes in one real reload sequence.  The valid
# fixture was copied above; these files must be rejected without retaining an
# Active Scripting runtime between InitPlugins calls.
Set-Content -LiteralPath (Join-Path $data 'Scripts\invalid.js') -Value 'function NotRunnableFixture() { return 1; }' -Encoding utf8
Set-Content -LiteralPath (Join-Path $data 'Scripts\no-run.js') -Value 'function NotRun() { return 1; }' -Encoding utf8
Invoke-PortableStateScenario 'portable-scripts-reload'
$reloadReport = Get-Content -Raw -LiteralPath (Join-Path $data 'Diagnostics\portable-state-report.txt')
if ($reloadReport -notmatch '(?m)^gdi-stable=1$' -or
    $reloadReport -notmatch '(?m)^plugin-commands-stable=1$' -or
    $reloadReport -notmatch '(?m)^valid-run=1$' -or
    $reloadReport -notmatch '(?m)^invalid-js-rejected=1$' -or
    $reloadReport -notmatch '(?m)^no-run-rejected=1$' -or
    $reloadReport -notmatch '(?m)^result=pass$') { throw "Script reload changed the bundled plug-in catalogue, leaked GDI objects or failed script validation:`n$reloadReport" }
if ((Get-FileTreeSnapshot $data) -eq '<absent>' -or $persistedSnapshot -eq '<absent>') { throw 'Portable Data disappeared after restart.' }
if ((Get-FileTreeSnapshot $installedData) -cne $installedBefore) { throw '%LOCALAPPDATA%\FBE Next changed during portable GUI state test.' }
foreach ($key in $registryKeys) {
    if ((Get-RegistrySnapshot $key) -cne $registryBefore[$key]) { throw "Portable GUI changed FBE-owned registry state: $key" }
}
Write-Host 'Portable full-state GUI persistence and isolation passed.'
@{schemaVersion=1;status='PASS';runId=$RunId;platform=$Platform;machine=$machine;executableSha256=$exeHash
    scenarios=$scenarios.ToArray();scriptsReloadSha256=(Get-FileHash -LiteralPath (Join-Path $data 'Diagnostics/portable-state-report.txt')).Hash} |
    ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $ReportPath -Encoding utf8
