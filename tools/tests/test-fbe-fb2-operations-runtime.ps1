[CmdletBinding()]
param([Parameter(Mandatory)][string]$FbeExe, [int]$TimeoutSeconds = 90, [string[]]$CorpusBooks, [string]$SplitCorpusBook)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$isolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'fb2-operations'
$passed = $false
$oldMode = $env:FBE_NEXT_TEST_MODE
$oldScenario = $env:FBE_NEXT_TEST_SCENARIO
$oldCorpus1 = $env:FBE_FB2_OPERATIONS_CORPUS_1
$oldCorpus2 = $env:FBE_FB2_OPERATIONS_CORPUS_2
$oldSplitCorpus = $env:FBE_FB2_OPERATIONS_SPLIT_CORPUS
$oldZipFixture = $env:FBE_FB2_OPERATIONS_ZIP_FIXTURE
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
    $zipFixture = Join-Path $isolation.Root 'fixture.fb2.zip'
    $fixtureText = Get-Content -LiteralPath $fixture -Raw
    $zipStream = [IO.File]::Open($zipFixture, [IO.FileMode]::CreateNew)
    try {
        $zip = [IO.Compression.ZipArchive]::new($zipStream, [IO.Compression.ZipArchiveMode]::Create, $true)
        try {
            $zipEntries = @(
                @('books/one.fb2', 'Archive first'),
                @('books/one.fb2', 'Archive duplicate'),
                @('books/two.fb2', 'Archive second'),
                @('../outside.fb2', 'Traversal entry'),
                @('metadata.fbd', 'Non-FB2 entry')
            )
            foreach ($pair in $zipEntries) {
                $entryStream = $zip.CreateEntry($pair[0]).Open()
                $writer = [IO.StreamWriter]::new($entryStream, [Text.UTF8Encoding]::new($false))
                try { $writer.Write($fixtureText.Replace('<book-title>Fixture</book-title>', "<book-title>$($pair[1])</book-title>")) }
                finally { $writer.Dispose() }
            }
        } finally { $zip.Dispose() }
    } finally { $zipStream.Dispose() }
    $zipHash = (Get-FileHash -LiteralPath $zipFixture).Hash
    $env:FBE_FB2_OPERATIONS_ZIP_FIXTURE = $zipFixture
    $env:FBE_FB2_OPERATIONS_CORPUS_1 = $null
    $env:FBE_FB2_OPERATIONS_CORPUS_2 = $null
    $env:FBE_FB2_OPERATIONS_SPLIT_CORPUS = $null
    $corpusHashes = @()
    if ($CorpusBooks) {
        if ($CorpusBooks.Count -ne 2) { throw 'Specify two FB2 files for the corpus probe.' }
        $corpusFiles = @($CorpusBooks | ForEach-Object { (Resolve-Path -LiteralPath $_).Path })
        $corpusHashes = @(Get-FileHash -LiteralPath $corpusFiles)
        $env:FBE_FB2_OPERATIONS_CORPUS_1 = $corpusFiles[0]
        $env:FBE_FB2_OPERATIONS_CORPUS_2 = $corpusFiles[1]
    }
    if ($SplitCorpusBook) {
        $splitCorpusFile = (Resolve-Path -LiteralPath $SplitCorpusBook).Path
        $corpusHashes += Get-FileHash -LiteralPath $splitCorpusFile
        $env:FBE_FB2_OPERATIONS_SPLIT_CORPUS = $splitCorpusFile
    }
    $env:FBE_NEXT_TEST_MODE = '1'
    $env:FBE_NEXT_TEST_SCENARIO = 'fb2-operations-runtime'
    $process = Start-Process $isolation.Exe -WorkingDirectory $isolation.Root -ArgumentList @('--portable', '-b', $report, $fixture) -WindowStyle Hidden -PassThru
    $exitCode = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario $env:FBE_NEXT_TEST_SCENARIO -Report $report -TimeoutSeconds $TimeoutSeconds
    $evidence = Get-Content -LiteralPath $report -Raw
    if ((Get-FileHash -LiteralPath $fixture).Hash -ne $hash) { throw 'Input bytes changed during the scenario.' }
    if ((Get-FileHash -LiteralPath $zipFixture).Hash -ne $zipHash) { throw 'The source ZIP archive was modified.' }
    foreach ($inputHash in $corpusHashes) {
        if ((Get-FileHash -LiteralPath $inputHash.Path).Hash -ne $inputHash.Hash) { throw 'A corpus input was modified.' }
    }
    if ($exitCode -ne 0 -or $evidence -notmatch '(?m)^result=PASS\r?$') { throw "FB2 operations scenario failed: $evidence" }

    $batchFolder = Join-Path $isolation.Root 'CLI план'
    $batchSource = Join-Path $batchFolder 'Исходные книги'
    $batchOutput = Join-Path $batchFolder 'Готовые книги'
    $null = New-Item -ItemType Directory -Path $batchSource, $batchOutput -Force
    $firstSource = Join-Path $batchSource 'Книга 1.fb2'
    $secondSource = Join-Path $batchSource 'Книга 2.fb2'
    Copy-Item -LiteralPath $fixture -Destination $firstSource
    $fixtureText.Replace('Fixture</book-title>', 'Other book</book-title>').Replace('test-fixture</id>', 'test-fixture-2</id>') |
        Set-Content -LiteralPath $secondSource -Encoding UTF8
    $batchHashes = Get-FileHash -LiteralPath $firstSource, $secondSource
    $profilesPath = Join-Path $batchFolder 'Профили.json'
    '{"schemaVersion":1,"profiles":[{"name":"Мои книги","mode":"merge","folder":"","pattern":"","links":"strict"},{"name":"Мои книги","mode":"split","folder":"","pattern":"{n}.fb2","links":"strict"}]}' |
        Set-Content -LiteralPath $profilesPath -Encoding UTF8
    $planPath = Join-Path $batchFolder 'План.json'
    @{
        schemaVersion = 1
        profilesFile = 'Профили.json'
        profile = 'Мои книги'
        grouping = 'folders'
        sourceFolder = 'Исходные книги'
        destination = 'Готовые книги'
    } | ConvertTo-Json | Set-Content -LiteralPath $planPath -Encoding UTF8

    $cli = Join-Path $PSScriptRoot '..\fb2-batch.ps1'
    $preview = & $cli -FbeExe $isolation.Exe -ProfilesFile $profilesPath -Profile 'Мои книги' -Grouping folders -SourceFolder $batchSource -Destination $batchOutput
    if ($LASTEXITCODE -ne 0 -or $preview -notmatch 'Книга 2\.fb2' -or @(Get-ChildItem -LiteralPath $batchOutput -Force).Count) {
        throw "The CLI profile preview failed or wrote a result. $preview"
    }
    $stopName = 'Local\FBE.Fb2Batch.Test.' + [Guid]::NewGuid().ToString('N')
    $stop = [Threading.EventWaitHandle]::new($true, [Threading.EventResetMode]::ManualReset, $stopName)
    try {
        $startup = [Diagnostics.ProcessStartInfo]::new($isolation.Exe)
        $startup.UseShellExecute = $false
        $startup.CreateNoWindow = $true
        $startup.RedirectStandardError = $true
        $startup.Arguments = ('--fb2-batch', $profilesPath, 'Мои книги', 'folders', $batchSource, $batchOutput, 'run', $stopName |
            ForEach-Object { '"' + $_ + '"' }) -join ' '
        $cancelledBatch = [Diagnostics.Process]::Start($startup)
        try {
            if (-not $cancelledBatch.WaitForExit($TimeoutSeconds * 1000) -or $cancelledBatch.ExitCode -ne 3 -or
                @(Get-ChildItem -LiteralPath $batchOutput -Force).Count) {
                throw 'The CLI cancellation signal failed to stop publication.'
            }
        } finally { $cancelledBatch.Dispose() }
    } finally { $stop.Dispose() }
    $publication = & $cli -FbeExe $isolation.Exe -PlanFile $planPath -Run
    $outputs = @(Get-ChildItem -LiteralPath $batchOutput -File -Filter '*.fb2')
    if ($LASTEXITCODE -ne 0 -or $outputs.Count -ne 1 -or $publication -notmatch [regex]::Escape($outputs[0].Name)) {
        throw "The CLI JSON plan failed to publish the result. $publication"
    }
    $resultHash = Get-FileHash -LiteralPath $outputs[0].FullName
    $conflict = & $cli -FbeExe $isolation.Exe -PlanFile $planPath -Run
    if ($LASTEXITCODE -ne 1 -or -not $conflict -or @(Get-ChildItem -LiteralPath $batchOutput -Force).Count -ne 1) {
        throw "The CLI did not report the existing result as a conflict. $conflict"
    }
    foreach ($expectedHash in @($batchHashes) + $resultHash) {
        if ((Get-FileHash -LiteralPath $expectedHash.Path).Hash -ne $expectedHash.Hash) {
            throw "The CLI changed an existing file. $($expectedHash.Path)"
        }
    }

    $splitInput = Join-Path $batchFolder 'Книга на части'
    $splitOutput = Join-Path $batchFolder 'Части книги'
    $null = New-Item -ItemType Directory -Path $splitInput, $splitOutput -Force
    $splitSource = Join-Path $splitInput 'Две главы.fb2'
    $fixtureText.Replace('</body>', '<section><p>Second chapter.</p></section></body>') |
        Set-Content -LiteralPath $splitSource -Encoding UTF8
    $splitHash = (Get-FileHash -LiteralPath $splitSource).Hash
    $splitReport = & $cli -FbeExe $isolation.Exe -ProfilesFile $profilesPath -Profile 'Мои книги' -Grouping split -SourceFolder $splitInput -Destination $splitOutput -Run
    if ($LASTEXITCODE -ne 0 -or @(Get-ChildItem -LiteralPath $splitOutput -File -Filter '*.fb2').Count -ne 2 -or
        (Get-FileHash -LiteralPath $splitSource).Hash -ne $splitHash) {
        throw "The CLI split failed or changed the input. $splitReport"
    }

    $passed = $true
    Write-Output $evidence
    Write-Output 'batch_cli=PASS'
} finally {
    $env:FBE_NEXT_TEST_MODE = $oldMode
    $env:FBE_NEXT_TEST_SCENARIO = $oldScenario
    $env:FBE_FB2_OPERATIONS_CORPUS_1 = $oldCorpus1
    $env:FBE_FB2_OPERATIONS_CORPUS_2 = $oldCorpus2
    $env:FBE_FB2_OPERATIONS_SPLIT_CORPUS = $oldSplitCorpus
    $env:FBE_FB2_OPERATIONS_ZIP_FIXTURE = $oldZipFixture
    Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $passed
}
