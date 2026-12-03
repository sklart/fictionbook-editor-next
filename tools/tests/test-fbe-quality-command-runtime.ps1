[CmdletBinding()]
param([Parameter(Mandatory)][string]$FbeExe)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$names = 'FBE_NEXT_TEST_MODE', 'FBE_NEXT_TEST_SCENARIO', 'FBE_NEXT_TEST_QUALITY_EXPECT_DETAIL'
$old = @{}
foreach ($name in $names) { $old[$name] = [Environment]::GetEnvironmentVariable($name) }
try {
    foreach ($case in @('clean', 'warning')) {
        $isolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name "quality-command-$case"
        $passed = $false
        try {
            $null = New-IsolatedFbeSettingsSeed -Isolation $isolation -StartupScriptsDirectory (Join-Path $isolation.Root 'empty-scripts')
            $fixture = Join-Path $isolation.DataPath 'fixture.fb2'
            $report = Join-Path $isolation.DataPath 'quality-command.txt'
            $title = if ($case -eq 'clean') { 'Quality command' } else { '' }
            $xml = @"
<?xml version="1.0" encoding="utf-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0">
  <description>
    <title-info><genre>prose</genre><author><nickname>Test</nickname></author><book-title>$title</book-title><lang>en</lang></title-info>
    <document-info><author><nickname>Test</nickname></author><id>quality-command</id><version>1.0</version></document-info>
  </description>
  <body><section><title><p>Chapter</p></title><p>Ordinary paragraph.</p></section></body>
</FictionBook>
"@
            [IO.File]::WriteAllText($fixture, $xml, [Text.UTF8Encoding]::new($false))
            $env:FBE_NEXT_TEST_MODE = '1'
            $env:FBE_NEXT_TEST_SCENARIO = 'quality-command-result'
            $env:FBE_NEXT_TEST_QUALITY_EXPECT_DETAIL = if ($case -eq 'warning') { '1' } else { $null }
            $process = Start-Process -FilePath $isolation.Exe -WorkingDirectory $isolation.Root -ArgumentList @('--portable', '-b', $report, $fixture) -PassThru
            $code = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario "$env:FBE_NEXT_TEST_SCENARIO-$case" -Report $report -TimeoutSeconds 45
            $content = Get-Content -LiteralPath $report -Raw
            if ($code -ne 0 -or $content -notmatch '(?m)^result=pass\r?$') { throw "Quality command ($case): $content" }
            $passed = $true
            Write-Output $content
        } finally {
            Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $passed
        }
    }
} finally {
    foreach ($name in $names) { [Environment]::SetEnvironmentVariable($name, $old[$name]) }
}
