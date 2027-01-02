[CmdletBinding()]
param([string]$FbeExe, [int]$TimeoutSeconds = 90, [string]$ImageDirectory)

$ErrorActionPreference = 'Stop'
if (-not $FbeExe) { $FbeExe = Join-Path $PSScriptRoot '../../out/Release/FBE.exe' }
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$isolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'smart-spellcheck'
$passed = $false
$fixture = Join-Path $isolation.Root 'spell.fb2'
$oldMode, $oldScenario, $oldImageDirectory = $env:FBE_NEXT_TEST_MODE, $env:FBE_NEXT_TEST_SCENARIO, $env:FBE_NEXT_TEST_SPELL_PNG_DIR
$oldNextBook = $env:FBE_NEXT_TEST_SPELL_NEXT_FILE
try {
    @'
<?xml version="1.0" encoding="utf-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0">
<description><title-info><genre>prose</genre><author><first-name>T</first-name><last-name>T</last-name></author><book-title>Smart Spellcheck</book-title><lang>ru</lang></title-info><document-info><author><first-name>T</first-name><last-name>T</last-name></author><date value="2000-01-01">2000-01-01</date><id>smart-spellcheck</id><version>1.0</version></document-info></description>
<body><section><p>&#1082;&#1085;<strong>&#1080;&#1075;</strong><emphasis>a</emphasis></p></section></body>
</FictionBook>
'@ | Set-Content -LiteralPath $fixture -Encoding utf8
    $switchSource = Join-Path $isolation.Root 'spell-first.fb2'
    $switchDestination = Join-Path $isolation.Root 'spell-next.fb2'
    $fixtureXml = Get-Content -LiteralPath $fixture -Raw
    $firstText = '<p id="spell-first">&#1082;&#1085;&#1080;&#1075;a. &#1050;&#1085;&#1080;&#1075;&#1072;.</p>'
    $nextText = '<p id="spell-next">&#1082;o&#1088;&#1086;&#1074;&#1072;.</p>'
    $fixtureXml -replace '<p>.*</p>', $firstText | Set-Content -LiteralPath $switchSource -Encoding utf8
    $fixtureXml -replace '<p>.*</p>', $nextText | Set-Content -LiteralPath $switchDestination -Encoding utf8
    $inputHashes = Get-FileHash -LiteralPath $fixture, $switchSource, $switchDestination
    $env:FBE_NEXT_TEST_SPELL_NEXT_FILE = $switchDestination
    $env:FBE_NEXT_TEST_MODE = '1'
    if ($ImageDirectory) {
        $env:FBE_NEXT_TEST_SPELL_PNG_DIR = (New-Item -ItemType Directory -Force $ImageDirectory).FullName
    }
    foreach ($scenario in @('smart-spellcheck-rendering', 'smart-spellcheck-settings-read', 'smart-spellcheck-switch-document')) {
        $env:FBE_NEXT_TEST_SCENARIO = $scenario
        $report = Join-Path $isolation.Root "$scenario.txt"
        $book = if ($scenario -eq 'smart-spellcheck-switch-document') { $switchSource } else { $fixture }
        $arguments = @('--portable', '-b', ('"' + $report + '"'), ('"' + $book + '"'))
        $process = Start-Process -FilePath $isolation.Exe -WorkingDirectory $isolation.Runtime -ArgumentList $arguments -WindowStyle Hidden -PassThru
        $exitCode = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario $scenario -Report $report -TimeoutSeconds $TimeoutSeconds
        $result = if (Test-Path -LiteralPath $report) { Get-Content -Raw -LiteralPath $report } else { '<report missing>' }
        Write-Host $result
        if ($exitCode -ne 0 -or $result -notmatch '(?m)^result=pass\r?$') {
            throw "$scenario failed with exit code $exitCode"
        }
    }
    foreach ($inputHash in $inputHashes) {
        if ((Get-FileHash -LiteralPath $inputHash.Path).Hash -ne $inputHash.Hash) {
            throw "An FB2 changed during diagnosis: $($inputHash.Path)"
        }
    }
    $passed = $true
}
finally {
    $env:FBE_NEXT_TEST_MODE, $env:FBE_NEXT_TEST_SCENARIO, $env:FBE_NEXT_TEST_SPELL_PNG_DIR = $oldMode, $oldScenario, $oldImageDirectory
    $env:FBE_NEXT_TEST_SPELL_NEXT_FILE = $oldNextBook
    Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $passed
}
