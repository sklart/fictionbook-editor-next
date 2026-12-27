[CmdletBinding()]
param(
    [string]$FbeExe = (Join-Path $PSScriptRoot '../../out/Release/FBE.exe'),
    [Parameter(Mandatory)][string]$EvidenceDirectory,
    [switch]$VisualMatrix,
    [string]$CaseName
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
    Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
}
$null = New-Item -ItemType Directory -Force -Path $EvidenceDirectory
$isolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'ribbon' -AbandonedRuntimeSweepDone
$desktop = $null
$passed = $false
try {
    $fixture = Join-Path $isolation.Root 'ribbon.fb2'
    $book = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'fb2-validate-valid-smoke.fb2'))
    $book = $book.Replace('<p>Этот документ', '<p id="ribbon-text">Этот документ')
    $book = $book.Replace('</section>',
        '<p id="ribbon-link"><a l:href="#ribbon-text">Ссылка на начало раздела</a></p><table><tr><td id="ribbon-cell">Глава</td><td>Страница</td></tr><tr><td>Начало</td><td>1</td></tr></table></section>')
    [IO.File]::WriteAllText($fixture, $book, [Text.UTF8Encoding]::new($false))
    $saveCopy = Join-Path $isolation.Root 'ribbon-save.fb2'
    Copy-Item -LiteralPath $fixture -Destination $saveCopy
    $initialHash = (Get-FileHash -LiteralPath $fixture -Algorithm SHA256).Hash
    $scripts = Join-Path $isolation.Root 'RibbonScripts'
    $settings = New-IsolatedFbeSettingsSeed -Isolation $isolation -StartupScriptsDirectory $scripts
    [IO.File]::WriteAllText((Join-Path $scripts 'Ribbon demo.js'), 'function Run() { return; }', [Text.UTF8Encoding]::new($false))
    $seed = [IO.File]::ReadAllText($settings).Replace('</Settings>', '<IntefaceLangID>16506881</IntefaceLangID></Settings>')
    $desktop = [FbeHiddenWindowsDesktop]::new()
    $cases = @(
        @{ Name = 'classic'; Setting = ''; Extra = @(); Expect = 'ribbon-off' },
        @{ Name = 'invalid'; Setting = '<InterfaceStyle>unknown</InterfaceStyle>'; Extra = @(); Expect = 'ribbon-off' },
        @{ Name = 'forced'; Setting = '<InterfaceStyle>ribbon</InterfaceStyle>'; Extra = @('--classic-ui'); Expect = 'ribbon-off' },
        @{ Name = 'fallback'; Setting = '<InterfaceStyle>ribbon</InterfaceStyle>'; Extra = @(); Expect = 'ribbon-fallback' },
        @{ Name = 'ribbon'; Setting = '<InterfaceStyle>ribbon</InterfaceStyle>'; Extra = @(); Expect = 'ribbon-on' }
    )
    if ($VisualMatrix) {
        $paletteDir = Join-Path (Split-Path -Parent $settings) 'InterfaceThemes'
        $null = New-Item -ItemType Directory -Force -Path $paletteDir
        [IO.File]::WriteAllText((Join-Path $paletteDir 'ribbon-audit.json'),
            '{"schemaVersion":1,"id":"ribbon-audit","name":"Ribbon test","base":"light","colors":{"control":"#e6f0ee"}}',
            [Text.UTF8Encoding]::new($false))
        $cases += @(
            @{ Name = 'dark-ru'; Setting = '<InterfaceStyle>ribbon</InterfaceStyle>'; Extra = @(); Expect = 'ribbon-on'; Theme = 2; Language = 0xFBE002 },
            @{ Name = 'palette-de'; Setting = '<InterfaceStyle>ribbon</InterfaceStyle><InterfacePalette>custom:ribbon-audit</InterfacePalette>'; Extra = @(); Expect = 'ribbon-on'; Theme = 1; Language = 0xFBE004 },
            @{ Name = 'light-uk'; Setting = '<InterfaceStyle>ribbon</InterfaceStyle>'; Extra = @(); Expect = 'ribbon-on'; Theme = 1; Language = 0xFBE003 },
            @{ Name = 'scripts-ru'; Setting = '<InterfaceStyle>ribbon</InterfaceStyle><RibbonTab>5</RibbonTab>'; Extra = @(); Expect = 'ribbon-on'; Theme = 1; Language = 0xFBE002; ScriptTree = $true }
        )
    }
    if ($CaseName) {
        $cases = @($cases | Where-Object Name -eq $CaseName)
        if (!$cases.Count) { throw "Unknown Ribbon runtime case '$CaseName' for this run." }
    }
    foreach ($case in $cases) {
        $report = Join-Path $isolation.Root ($case.Name + '.txt')
        $caseSettings = $seed.Replace('</Settings>', ($case.Setting + '</Settings>'))
        if ($case.ContainsKey('Theme')) { $caseSettings = $caseSettings.Replace('<InterfaceTheme>0</InterfaceTheme>', "<InterfaceTheme>$($case.Theme)</InterfaceTheme>") }
        if ($case.ContainsKey('Language')) { $caseSettings = $caseSettings.Replace('<IntefaceLangID>16506881</IntefaceLangID>', "<IntefaceLangID>$($case.Language)</IntefaceLangID>") }
        if ($case.ContainsKey('ScriptTree') -and $case.ScriptTree) { $caseSettings = $caseSettings.Replace('<DocumentTreeScripts>false</DocumentTreeScripts>', '<DocumentTreeScripts>true</DocumentTreeScripts>') }
        [IO.File]::WriteAllText($settings, $caseSettings, [Text.UTF8Encoding]::new($false))
        $arguments = @('--portable') + $case.Extra + @('-b', $report, $fixture)
        $envVars = @{ FBE_NEXT_TEST_MODE = '1'; FBE_NEXT_TEST_SCENARIO = $case.Expect }
        if ($case.Name -eq 'ribbon') { $envVars.FBE_NEXT_RIBBON_SAVE_COPY = $saveCopy }
        $process = $desktop.Start($isolation.Exe, $isolation.Root, $arguments, $envVars)
        $exitCode = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario $case.Name -Report $report -TimeoutSeconds 90
        Get-ChildItem -LiteralPath $isolation.Root -Filter ($case.Name + '.txt*') |
            Copy-Item -Destination $EvidenceDirectory
        $result = if (Test-Path -LiteralPath $report) { Get-Content -LiteralPath $report -Raw } else { 'Missing report' }
        if ($exitCode -ne 0 -or $result -notmatch '(?m)^result=PASS\r?$') {
            throw "Ribbon case $($case.Name) failed ($exitCode): $result"
        }
        if ((Get-FileHash -LiteralPath $fixture -Algorithm SHA256).Hash -ne $initialHash) {
            throw "Ribbon case $($case.Name) changed the FB2 bytes without saving."
        }
        if ($case.Name -eq 'ribbon') {
            [xml]$saved = Get-Content -LiteralPath $saveCopy -Raw
            $strong = $saved.SelectSingleNode('//*[local-name()="p"][@id="ribbon-text"]/*[local-name()="strong"]')
            if (!$strong -or $strong.InnerText -notmatch 'FictionBook Validator') {
                throw 'Ribbon Save did not persist the Body formatting in FB2.'
            }
        }
        Write-Host "$($case.Name): PASS"
    }
    $passed = $true
}
finally {
    if ($desktop) { $desktop.Dispose() }
    Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $passed
}
