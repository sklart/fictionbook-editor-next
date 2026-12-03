[CmdletBinding()]
param(
    [string]$FbeExe = (Join-Path $PSScriptRoot '../../out/Release/FBE.exe'),
    [ValidateSet('portable', 'installed')][string[]]$Modes = @('portable', 'installed'),
    [int]$TimeoutSeconds = 60
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$names = @('FBE_NEXT_TEST_MODE', 'FBE_NEXT_TEST_SCENARIO', 'FBE_NEXT_TEST_SETTINGS_DIRECTORY',
    'FBE_NEXT_TEST_AUTOMATION_SCRIPT', 'FBE_NEXT_TEST_STARTUP_BREADCRUMB')
$saved = @{}; foreach ($name in $names) { $saved[$name] = [Environment]::GetEnvironmentVariable($name, 'Process') }

foreach ($mode in $Modes) {
    $iso = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'tree-opening'
    $passed = $false
    try {
        $settings = New-IsolatedFbeSettingsSeed -Isolation $iso -StartupScriptsDirectory (Join-Path $iso.Root 'probe-scripts')
        $fixture = Join-Path $iso.Root 'opening.fb2'
        $fixtureXml = @'
<?xml version="1.0" encoding="utf-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:l="http://www.w3.org/1999/xlink">
  <description><title-info><genre>prose</genre><author><nickname>Test</nickname></author>
    <book-title>Tree opening</book-title><lang>en</lang></title-info>
    <document-info><author><nickname>Test</nickname></author><program-used>FBE test</program-used>
      <date value="2026-12-03">2026-12-03</date><id>tree-opening</id><version>1.0</version></document-info>
  </description>
  <body><section id="outer"><title><p>Outer</p></title>
    <section id="nested"><title><p id="nested-title">Nested</p></title>
      <p>Text<a type="note" l:href="#note">1</a></p>
      <poem id="poem"><stanza><v>A verse</v><v>Another verse</v></stanza></poem>
      <table id="table"><tr><td>A cell</td></tr></table>
    </section>
  </section></body>
  <body name="notes"><section id="note"><p>A note</p></section></body>
</FictionBook>
'@
        [IO.File]::WriteAllText($fixture, $fixtureXml)
        $secondFixture = $fixtureXml.Replace('Tree opening', 'Second book').Replace('  </section></body>',
            '  </section><section id="second-only"><title><p>Second-book branch</p></title><section><p>Child</p></section></section></body>')
        [IO.File]::WriteAllText((Join-Path $iso.Root 'opening-second.fb2'), $secondFixture)
        $controller = Join-Path $iso.Root 'open-fixture.batch.js'
        $quotedFixture = ConvertTo-Json -InputObject $fixture -Compress
        [IO.File]::WriteAllText($controller, "function Run() { return window.external.OpenDocument($quotedFixture, 'discard'); }")
        $env:FBE_NEXT_TEST_MODE = '1'
        $env:FBE_NEXT_TEST_SCENARIO = 'document-tree-opening-runtime'
        $env:FBE_NEXT_TEST_AUTOMATION_SCRIPT = $controller
        $env:FBE_NEXT_TEST_SETTINGS_DIRECTORY = if ($mode -eq 'installed') { Split-Path -Parent $settings } else { $null }

        foreach ($run in 0, 1) {
            # Start with a visible tree and the implicit default. Save first-level
            # through the editor, then restart in the same profile with the tree hidden.
            [xml]$profile = Get-Content -LiteralPath $settings -Raw -Encoding UTF8
            $section = $profile.SelectSingleNode('/FBE/Settings[@ID="0"]')
            $treeVisibility = $section.SelectSingleNode('ViewDocumentTree')
            if (!$treeVisibility) { $treeVisibility = $section.AppendChild($profile.CreateElement('ViewDocumentTree')) }
            $treeVisibility.InnerText = if ($run -eq 0) { 'true' } else { 'false' }
            $profile.Save($settings)
            $report = Join-Path $iso.Root "opening-$run.log"
            $env:FBE_NEXT_TEST_STARTUP_BREADCRUMB = Join-Path $iso.Root "opening-$run-startup.log"
            Set-IsolatedRuntimeStage $iso "$mode/document-tree-opening/$run"
            $arguments = @("--$mode", '-b', ('"' + $report + '"'), ('"' + $fixture + '"'))
            $process = Start-Process -FilePath $iso.Exe -WorkingDirectory $iso.Root -WindowStyle Hidden -PassThru -ArgumentList $arguments
            $wait = @{ Process = $process; Isolation = $iso; Scenario = $env:FBE_NEXT_TEST_SCENARIO
                Report = $report; TimeoutSeconds = $TimeoutSeconds }
            $exitCode = Wait-IsolatedFbeProcess @wait
            $text = if (Test-Path -LiteralPath $report) { Get-Content -LiteralPath $report -Raw } else { '<missing report>' }
            if ($exitCode -ne 0 -or $text -notmatch '(?m)^result=pass\r?$' -or
                $text -notmatch "(?m)^startup_mode=$run\r?$" -or ($run -eq 1 -and $text -notmatch '(?m)^deferred=1\r?$')) {
                throw ("Document tree opening failed ($mode, run $run, exit $exitCode)" + [Environment]::NewLine + $text)
            }
            Write-Host $text
        }
        Write-Host "Document tree opening and settings persistence passed ($mode)."
        $passed = $true
    } finally {
        foreach ($name in $names) { [Environment]::SetEnvironmentVariable($name, $saved[$name], 'Process') }
        Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
    }
}
