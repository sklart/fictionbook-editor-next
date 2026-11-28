[CmdletBinding()]
param([Parameter(Mandatory)][string]$FbeExe, [int]$TimeoutSeconds = 90, [string[]]$CorpusBooks)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$isolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'fb2-operations'
$passed = $false
$oldMode = $env:FBE_NEXT_TEST_MODE
$oldScenario = $env:FBE_NEXT_TEST_SCENARIO
$oldCorpus1 = $env:FBE_FB2_OPERATIONS_CORPUS_1
$oldCorpus2 = $env:FBE_FB2_OPERATIONS_CORPUS_2
try {
    $null = New-IsolatedFbeSettingsSeed -Isolation $isolation
    $fixture = Join-Path $isolation.Root 'fixture.fb2'
    $report = Join-Path $isolation.Root 'report.txt'
    @'
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:l="http://www.w3.org/1999/xlink">
<description><title-info><genre>prose</genre><author><nickname>Test</nickname></author><book-title>Fixture</book-title><lang>en</lang></title-info>
<document-info><author><nickname>Test</nickname></author><date>2026-01-01</date><id>test-fixture</id><version>1.0</version></document-info></description>
<body><section><image l:href="#fixture.png"/><p>Original source file.</p></section></body>
<binary id="fixture.png" content-type="image/png">iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+jD1sAAAAASUVORK5CYII=</binary>
</FictionBook>
'@ | Set-Content -LiteralPath $fixture -Encoding UTF8
    $hash = (Get-FileHash -LiteralPath $fixture).Hash
    $env:FBE_FB2_OPERATIONS_CORPUS_1 = $null
    $env:FBE_FB2_OPERATIONS_CORPUS_2 = $null
    $corpusHashes = @()
    if ($CorpusBooks) {
        if ($CorpusBooks.Count -ne 2) { throw 'Specify two FB2 files for the corpus probe.' }
        $corpusFiles = @($CorpusBooks | ForEach-Object { (Resolve-Path -LiteralPath $_).Path })
        $corpusHashes = @(Get-FileHash -LiteralPath $corpusFiles)
        $env:FBE_FB2_OPERATIONS_CORPUS_1 = $corpusFiles[0]
        $env:FBE_FB2_OPERATIONS_CORPUS_2 = $corpusFiles[1]
    }
    $env:FBE_NEXT_TEST_MODE = '1'
    $env:FBE_NEXT_TEST_SCENARIO = 'fb2-operations-runtime'
    $process = Start-Process $isolation.Exe -WorkingDirectory $isolation.Root -ArgumentList @('--portable', '-b', $report, $fixture) -WindowStyle Hidden -PassThru
    $exitCode = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario $env:FBE_NEXT_TEST_SCENARIO -Report $report -TimeoutSeconds $TimeoutSeconds
    $evidence = Get-Content -LiteralPath $report -Raw
    if ((Get-FileHash -LiteralPath $fixture).Hash -ne $hash) { throw 'Input bytes changed during the scenario.' }
    foreach ($inputHash in $corpusHashes) {
        if ((Get-FileHash -LiteralPath $inputHash.Path).Hash -ne $inputHash.Hash) { throw 'A corpus input was modified.' }
    }
    if ($exitCode -ne 0 -or $evidence -notmatch '(?m)^result=PASS\r?$') { throw "FB2 operations scenario failed: $evidence" }
    $passed = $true
    Write-Output $evidence
} finally {
    $env:FBE_NEXT_TEST_MODE = $oldMode
    $env:FBE_NEXT_TEST_SCENARIO = $oldScenario
    $env:FBE_FB2_OPERATIONS_CORPUS_1 = $oldCorpus1
    $env:FBE_FB2_OPERATIONS_CORPUS_2 = $oldCorpus2
    Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $passed
}
