[CmdletBinding()]
param([Parameter(Mandatory)][string]$FbeExe)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$isolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'table-keyboard-selection'
$oldMode = $env:FBE_NEXT_TEST_MODE
$oldScenario = $env:FBE_NEXT_TEST_SCENARIO
$passed = $false
try {
    $null = New-IsolatedFbeSettingsSeed -Isolation $isolation -StartupScriptsDirectory (Join-Path $isolation.Root 'empty-scripts')
    $fixture = Join-Path $isolation.DataPath 'fixture.fb2'
    $report = Join-Path $isolation.DataPath 'table-keyboard.txt'
    $xml = @'
<?xml version="1.0" encoding="utf-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0">
  <description>
    <title-info><genre>prose</genre><author><nickname>Test</nickname></author><book-title>Table navigation</book-title><lang>en</lang></title-info>
    <document-info><author><nickname>Test</nickname></author><id>table-navigation</id><version>1.0</version></document-info>
  </description>
  <body><section><table id="logical-table">
    <tr><th id="a" rowspan="2"/><th id="b"/><th id="c"/></tr>
    <tr><td id="d" colspan="2"/></tr>
    <tr><td id="e">Text</td><td id="f"/><td id="g"/></tr>
    <tr><td id="h">First</td><td id="i">Second</td><td id="j">Third</td></tr>
  </table></section></body>
</FictionBook>
'@
    [IO.File]::WriteAllText($fixture, $xml, [Text.UTF8Encoding]::new($false))
    $env:FBE_NEXT_TEST_MODE = '1'
    $env:FBE_NEXT_TEST_SCENARIO = 'table-keyboard-selection'
    $process = Start-Process -FilePath $isolation.Exe -WorkingDirectory $isolation.Root -ArgumentList @('--portable', '-b', $report, $fixture) -PassThru
    $code = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario $env:FBE_NEXT_TEST_SCENARIO -Report $report -TimeoutSeconds 45
    $content = Get-Content -LiteralPath $report -Raw
    if ($code -ne 0 -or $content -notmatch '(?m)^result=pass\r?$') { throw $content }
    $passed = $true
    Write-Output $content
} finally {
    $env:FBE_NEXT_TEST_MODE = $oldMode
    $env:FBE_NEXT_TEST_SCENARIO = $oldScenario
    Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $passed
}
