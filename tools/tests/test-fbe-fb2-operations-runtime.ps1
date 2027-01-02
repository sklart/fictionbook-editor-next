[CmdletBinding()]
param([Parameter(Mandatory)][string]$FbeExe, [int]$TimeoutSeconds = 90, [string[]]$CorpusBooks,
    [string]$SplitCorpusBook, [switch]$BatchOnly, [switch]$KeepArtifacts,
    [ValidateRange(1,600)][int]$LocalizedLayoutTimeoutSeconds = $TimeoutSeconds)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
function Assert-Fb2Serialization([IO.Stream]$Stream) {
    $reader = [IO.StreamReader]::new($Stream, [Text.UTF8Encoding]::new($false, $true), $false, 1024, $true)
    try { $serialized = $reader.ReadToEnd() }
    finally { $reader.Dispose() }
    if (!$serialized.StartsWith('<?xml version="1.0" encoding="UTF-8"?>', [StringComparison]::Ordinal)) {
        throw 'Expected an XML 1.0 UTF-8 declaration before all other bytes, without a BOM.'
    }
    $document = [Xml.XmlDocument]::new()
    $document.PreserveWhitespace = $true
    $document.LoadXml($serialized)
    if ($document.DocumentElement.LocalName -cne 'FictionBook' -or
        $document.DocumentElement.NamespaceURI -cne 'http://www.gribuser.ru/xml/fictionbook/2.0') {
        throw 'The output root is outside the FB2 namespace.'
    }
    $document
}

$isolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'fb2-operations'
$passed = $false
$oldMode = $env:FBE_NEXT_TEST_MODE
$oldScenario = $env:FBE_NEXT_TEST_SCENARIO
$oldCorpus1 = $env:FBE_FB2_OPERATIONS_CORPUS_1
$oldCorpus2 = $env:FBE_FB2_OPERATIONS_CORPUS_2
$oldSplitCorpus = $env:FBE_FB2_OPERATIONS_SPLIT_CORPUS
$oldZipFixture = $env:FBE_FB2_OPERATIONS_ZIP_FIXTURE
$oldBatchOnly = $env:FBE_FB2_OPERATIONS_BATCH_ONLY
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
    $brokenLinkFixture = "$report.broken-link.fb2"
    $brokenLinkXml = $fixtureText.Replace('</body>',
        '<section id="c5_70"><p>Correct target.</p></section></body>').Replace(
        '<p>Original source file.</p>', '<p>See <a l:href="#c0_70"><strong>70</strong></a>.</p>')
    [IO.File]::WriteAllText($brokenLinkFixture, $brokenLinkXml, [Text.UTF8Encoding]::new($false))
    $brokenLinkHash = (Get-FileHash -LiteralPath $brokenLinkFixture).Hash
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
    $roots = "$report.roots"
    foreach ($name in 'source', 'original', 'alternate', 'recreated') {
        $null = New-Item -ItemType Directory -Path (Join-Path $roots $name) -Force
    }
    $rootBook = Join-Path $roots 'source\one.fb2'
    $rootZip = Join-Path $roots 'source\two.fb2.zip'
    $rootXml = $fixtureText.Replace('</body>', '<section><p>Second chapter.</p></section></body>')
    Set-Content -LiteralPath $rootBook -Value $rootXml -Encoding UTF8
    $rootArchive = [IO.Compression.ZipFile]::Open($rootZip, [IO.Compression.ZipArchiveMode]::Create)
    try {
        $rootWriter = [IO.StreamWriter]::new($rootArchive.CreateEntry('two.fb2').Open(), [Text.UTF8Encoding]::new($false))
        try { $rootWriter.Write($rootXml) } finally { $rootWriter.Dispose() }
    } finally {
        $rootArchive.Dispose()
    }
    $sentinels = foreach ($name in 'original', 'alternate') {
        $path = Join-Path $roots "$name\previous.fb2"
        Copy-Item -LiteralPath $fixture -Destination $path
        $path
    }
    $beforeRoots = Get-FileHash -Algorithm SHA256 -LiteralPath (@($rootBook, $rootZip) + $sentinels)
    $links = @{
        'out-source' = 'original'; 'out-source-next' = 'source'
        'out-other' = 'original'; 'out-other-next' = 'alternate'
        'source-link' = 'source'; 'source-link-next' = 'alternate'
        'partial' = 'original'; 'partial-next' = 'alternate'
    }
    try {
        foreach ($name in $links.Keys) {
            $null = New-Item -ItemType Junction -Path (Join-Path $roots $name) -Target (Join-Path $roots $links[$name])
        }
        $env:FBE_FB2_OPERATIONS_BATCH_ONLY = if ($BatchOnly) { '1' } else { $null }
        $env:FBE_NEXT_TEST_MODE = '1'
        $env:FBE_NEXT_TEST_SCENARIO = 'fb2-operations-runtime'
        $process = Start-Process $isolation.Exe -WorkingDirectory $isolation.Root -ArgumentList @('--portable', '-b', $report, $fixture) -WindowStyle Hidden -PassThru
        $exitCode = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario $env:FBE_NEXT_TEST_SCENARIO -Report $report -TimeoutSeconds $TimeoutSeconds
        $evidence = Get-Content -LiteralPath $report -Raw
        if ((Get-FileHash -LiteralPath $fixture).Hash -ne $hash) { throw 'Input bytes changed during the scenario.' }
        if ((Get-FileHash -LiteralPath $brokenLinkFixture).Hash -ne $brokenLinkHash) { throw 'Link repair changed the source file.' }
        if ((Get-FileHash -LiteralPath $zipFixture).Hash -ne $zipHash) { throw 'The source ZIP archive was modified.' }
        foreach ($inputHash in $corpusHashes) {
            if ((Get-FileHash -LiteralPath $inputHash.Path).Hash -ne $inputHash.Hash) { throw 'A corpus input was modified.' }
        }
        if ($exitCode -ne 0 -or $evidence -notmatch '(?m)^result=PASS\r?$') { throw "FB2 operations scenario failed: $evidence" }
        if (!$BatchOnly) {
            $archiveFile = [IO.File]::OpenRead("$report.compressed.fb2.zip")
            try {
                $archive = [IO.Compression.ZipArchive]::new($archiveFile, [IO.Compression.ZipArchiveMode]::Read)
                try {
                    if ($archive.Entries.Count -ne 1) { throw 'Expected exactly one FB2 in the output ZIP.' }
                    $entryStream = $archive.Entries[0].Open()
                    try { $null = Assert-Fb2Serialization $entryStream }
                    finally { $entryStream.Dispose() }
                } finally { $archive.Dispose() }
            } finally { $archiveFile.Dispose() }
        }
        if ($evidence -notmatch '(?m)^batch-directory-changes-and-partial-publication=1\r?$') { throw 'Directory change regressions did not run.' }
        foreach ($original in $beforeRoots) {
            if ((Get-FileHash -Algorithm SHA256 -LiteralPath $original.Path).Hash -ne $original.Hash) {
                throw "The directory changes modified an existing file. $($original.Path)"
            }
        }
        if (@(Get-ChildItem -LiteralPath (Join-Path $roots 'source') -File -Force).Count -ne 2 -or
            @(Get-ChildItem -LiteralPath (Join-Path $roots 'alternate') -File -Force).Count -ne 1 -or
            @(Get-ChildItem -LiteralPath (Join-Path $roots 'original') -File -Force).Count -ne 6 -or
            @(Get-ChildItem -LiteralPath (Join-Path $roots 'recreated') -Force).Count -ne 0) {
            throw 'A staged file leaked, or a result was published into a different directory.'
        }
    } finally {
        foreach ($item in Get-ChildItem -LiteralPath $roots -Directory -Force) {
            if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { [IO.Directory]::Delete($item.FullName) }
        }
    }
    if (-not $BatchOnly) {
        # The 24 localized dialogs have a separate process budget so ASan can
        # cover all twelve languages without changing the other operations.
        $layoutReport = "$report.localized-layout.txt"
        $env:FBE_NEXT_TEST_SCENARIO = 'fb2-operations-localized-layout'
        $process = Start-Process $isolation.Exe -WorkingDirectory $isolation.Root -ArgumentList @('--portable', '-b', $layoutReport, $fixture) -WindowStyle Hidden -PassThru
        $exitCode = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario $env:FBE_NEXT_TEST_SCENARIO -Report $layoutReport -TimeoutSeconds $LocalizedLayoutTimeoutSeconds
        $layoutEvidence = Get-Content -LiteralPath $layoutReport -Raw
        if ($exitCode -ne 0 -or $layoutEvidence -notmatch '(?m)^result=PASS\r?$' -or
            ([regex]::Matches($layoutEvidence, '(?m)^fb2-dialog-localized-layout-[a-z]{2}-[A-Z]{2}=1\r?$')).Count -ne 12) {
            throw "Localized layout did not pass for all twelve languages: $layoutEvidence"
        }
        Write-Output $layoutEvidence
        $quickRoot = "$report.quick-folder"
        foreach ($name in 'Book 2.fb2', 'Book 10.fb2', 'nested\Book 1.fb2') {
            if ((Get-FileHash -LiteralPath (Join-Path "$quickRoot\Collection" $name)).Hash -ne $hash) {
                throw "Quick merge changed a source book: $name"
            }
        }
        if ((Get-FileHash -LiteralPath "$quickRoot\Collection\Book 3.fb2.zip").Hash -ne $zipHash -or
            (Get-FileHash -LiteralPath "$quickRoot\Repair\Book 10.fb2").Hash -ne $brokenLinkHash) {
            throw 'Quick merge changed the source ZIP or the book with a broken link.'
        }
        Write-Output 'quick_inputs_sha256=PASS'
        $quickOpenReport = "$report.quick-open"
        $oldOpenPath = $env:FBE_NEXT_TEST_SUCCESSFUL_OPEN_PATH
        try {
            $env:FBE_NEXT_TEST_SUCCESSFUL_OPEN_PATH = "$quickRoot\Collection.fb2"
            $env:FBE_NEXT_TEST_SCENARIO = 'successful-open-runtime'
            $process = Start-Process $isolation.Exe -WorkingDirectory $isolation.Root -ArgumentList @('--portable', '-b', $quickOpenReport, $fixture) -WindowStyle Hidden -PassThru
            $exitCode = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario $env:FBE_NEXT_TEST_SCENARIO -Report $quickOpenReport -TimeoutSeconds $TimeoutSeconds
            $quickOpenEvidence = Get-Content -LiteralPath $quickOpenReport -Raw
            if ($exitCode -ne 0 -or $quickOpenEvidence -notmatch '(?m)^valid=1\r?$') {
                throw "The editor could not open the quick merge result: $quickOpenEvidence"
            }
            Write-Output 'quick_result_reopened_in_editor=PASS'
        } finally { $env:FBE_NEXT_TEST_SUCCESSFUL_OPEN_PATH = $oldOpenPath }
        $historyReport = "$report.history-restored"
        $env:FBE_NEXT_TEST_SCENARIO = 'fb2-operations-split-history-restored'
        $process = Start-Process $isolation.Exe -WorkingDirectory $isolation.Root -ArgumentList @('--portable', '-b', $historyReport, $fixture) -WindowStyle Hidden -PassThru
        $exitCode = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario $env:FBE_NEXT_TEST_SCENARIO -Report $historyReport -TimeoutSeconds $TimeoutSeconds
        $historyEvidence = Get-Content -LiteralPath $historyReport -Raw
        if ($exitCode -ne 0 -or $historyEvidence -notmatch '(?m)^split-template-history-and-profile-after-restart=1\r?$') {
            throw "Split template history was not restored after restarting FBE: $historyEvidence"
        }
        $env:FBE_NEXT_TEST_SCENARIO = 'fb2-operations-runtime'
        Write-Output $historyEvidence
    }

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
    $rootOptions = @{ FbeExe = $isolation.Exe; ProfilesFile = $profilesPath; Profile = 'Мои книги'; Grouping = 'folders' }
    $junction = Join-Path $batchFolder 'Псевдоним исходных'
    $null = New-Item -ItemType Junction -Path $junction -Target $batchSource
    try {
        Push-Location -LiteralPath $batchFolder
        try {
            foreach ($destination in $batchSource, '.\Исходные книги\..\ИСХОДНЫЕ КНИГИ\', $junction) {
                foreach ($publish in $false, $true) {
                    $rejected = & $cli @rootOptions -SourceFolder $batchSource -Destination $destination -Run:$publish
                    if ($LASTEXITCODE -ne 2 -or $rejected) { throw "An identical directory was accepted: $destination" }
                }
            }
        } finally { Pop-Location }
    } finally { [IO.Directory]::Delete($junction) }
    if (@(Get-ChildItem -LiteralPath $batchSource -Force).Count -ne 2) { throw 'Rejecting equal folders changed the source directory.' }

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
        $startup.RedirectStandardOutput = $true
        $startup.Environment['FBE_NEXT_UI_LOCALE'] = 'en-US'
        $startup.Arguments = ('--fb2-batch', $profilesPath, 'Мои книги', 'folders', $batchSource, $batchOutput, 'run', $stopName |
            ForEach-Object { '"' + $_ + '"' }) -join ' '
        $cancelledBatch = [Diagnostics.Process]::Start($startup)
        try {
            $cancelOutput = $cancelledBatch.StandardOutput.ReadToEndAsync()
            $cancelError = $cancelledBatch.StandardError.ReadToEndAsync()
            if (-not $cancelledBatch.WaitForExit($TimeoutSeconds * 1000) -or $cancelledBatch.ExitCode -ne 3 -or
                $cancelOutput.GetAwaiter().GetResult().Trim() -or
                $cancelError.GetAwaiter().GetResult().Trim() -cne 'Operation cancelled.' -or
                @(Get-ChildItem -LiteralPath $batchOutput -Force).Count) {
                throw 'The CLI cancellation signal failed to stop publication.'
            }
            Write-Output "fb2-cli-cancelled-pid=$($cancelledBatch.Id)"
        } finally { $cancelledBatch.Dispose() }
    } finally { $stop.Dispose() }
    $publication = & $cli -FbeExe $isolation.Exe -PlanFile $planPath -Run
    $outputs = @(Get-ChildItem -LiteralPath $batchOutput -File -Filter '*.fb2')
    if ($LASTEXITCODE -ne 0 -or $outputs.Count -ne 1 -or $publication -notmatch [regex]::Escape($outputs[0].Name)) {
        throw "The CLI JSON plan failed to publish the result. $publication"
    }
    $mergeStream = [IO.File]::OpenRead($outputs[0].FullName)
    try { $null = Assert-Fb2Serialization $mergeStream }
    finally { $mergeStream.Dispose() }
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

    if (-not $BatchOnly) {
        $notesSource = Join-Path $batchFolder 'notes-sources'
        $notesResult = Join-Path $batchFolder 'notes-result'
        $null = New-Item -ItemType Directory -Path $notesSource, $notesResult
        foreach ($index in 1, 2) {
            $withNote = $fixtureText.Replace('Fixture</book-title>', "Work $index</book-title>").Replace(
                'test-fixture</id>', "work-$index</id>").Replace('</title-info>',
                "<translator><nickname>Translator $index</nickname></translator></title-info>").Replace(
                'Original source file.</p>', 'Text <a type="note" l:href="#note">[1]</a>.</p>').Replace('</body>',
                '</body><body name="notes"><section id="note"><title><p>1</p></title><p>Note text.</p></section></body>')
            Set-Content -LiteralPath (Join-Path $notesSource "$index.fb2") -Value $withNote -Encoding UTF8
        }
        $noteHashes = Get-ChildItem -LiteralPath $notesSource -File | Get-FileHash -Algorithm SHA256
        $version2 = Join-Path $batchFolder 'options-v2.json'
        '{"schemaVersion":2,"profiles":[{"name":"Notes and bibliography","mode":"merge","folder":"","pattern":"","titlePattern":"","sort":1,"mergeLayout":0,"annotation":0,"mergeCover":0,"otherCovers":0,"styles":0,"deduplicate":0,"splitMode":0,"splitContext":0,"splitCover":0,"depth":1,"sizeMiB":1,"links":0,"confirmOverwrite":1,"sourceBooks":2,"renumberNotes":1}]}' |
            Set-Content -LiteralPath $version2 -Encoding UTF8
        $noteReport = & $cli -FbeExe $isolation.Exe -ProfilesFile $version2 -Profile 'Notes and bibliography' -Grouping folders -SourceFolder $notesSource -Destination $notesResult -Run
        $noteOutputs = @(Get-ChildItem -LiteralPath $notesResult -File -Filter '*.fb2')
        if ($LASTEXITCODE -ne 0 -or $noteOutputs.Count -ne 1) { throw "The CLI v2 profile failed: $noteReport" }
        [xml]$noteBook = Get-Content -LiteralPath $noteOutputs[0].FullName -Raw -Encoding UTF8
        $ns = [Xml.XmlNamespaceManager]::new($noteBook.NameTable)
        $ns.AddNamespace('f', $noteBook.DocumentElement.NamespaceURI)
        $labels = @($noteBook.SelectNodes('//f:a[@type="note"]', $ns) | ForEach-Object InnerText)
        $records = @($noteBook.SelectNodes('//f:custom-info[@info-type="FBE Next source book (v1)"]', $ns) | ForEach-Object InnerText)
        if (($labels -join ',') -ne '[1],[2]' -or $records.Count -ne 2 -or
            $records[0] -notmatch 'Translator 1' -or $records[1] -notmatch 'Translator 2') {
            throw 'The v2 profile did not preserve source bibliography or renumber notes.'
        }
        foreach ($original in $noteHashes) {
            if ((Get-FileHash -LiteralPath $original.Path -Algorithm SHA256).Hash -ne $original.Hash) {
                throw "The v2 batch profile changed a source book: $($original.Path)"
            }
        }
        Write-Output 'batch_cli_profile_v2_bibliography_and_notes=PASS'
    }

    $nestedOutput = Join-Path $batchSource 'Results'
    $similarFolder = Join-Path $batchSource 'Results-old'
    $null = New-Item -ItemType Directory -Path $nestedOutput, $similarFolder
    $subBook1 = Join-Path $similarFolder 'Подкаталог 1.fb2'
    $subBook2 = Join-Path $similarFolder 'Подкаталог 2.fb2'
    Copy-Item -LiteralPath $firstSource -Destination $subBook1
    Copy-Item -LiteralPath $secondSource -Destination $subBook2
    $subHashes = Get-FileHash -LiteralPath $subBook1, $subBook2
    $nestedRun = & $cli @rootOptions -SourceFolder $batchSource -Destination $nestedOutput -Run
    $nestedResults = @(Get-ChildItem -LiteralPath $nestedOutput -File)
    if ($LASTEXITCODE -ne 0 -or $nestedResults.Count -ne 2 -or $nestedRun -notmatch 'Подкаталог 2\.fb2') {
        throw "Batch excluded a source subfolder or failed to publish. $nestedRun"
    }
    $nestedHashes = Get-FileHash -LiteralPath $nestedResults.FullName
    $outputAlias = Join-Path $batchFolder 'Псевдоним результата'
    $null = New-Item -ItemType Junction -Path $outputAlias -Target $nestedOutput
    try {
        $rerun = & $cli @rootOptions -SourceFolder $batchSource -Destination $outputAlias -Run
        if ($LASTEXITCODE -ne 1 -or $rerun -notmatch 'Подкаталог 2\.fb2' -or
            $rerun -match [regex]::Escape($nestedOutput + '\') -or
            @(Get-ChildItem -LiteralPath $nestedOutput -Force).Count -ne 2) {
            throw "Batch scanned the contents of its nested output folder. $rerun"
        }
    } finally { [IO.Directory]::Delete($outputAlias) }
    foreach ($expectedHash in @($batchHashes) + @($subHashes) + @($nestedHashes)) {
        if ((Get-FileHash -LiteralPath $expectedHash.Path).Hash -ne $expectedHash.Hash) {
            throw "A nested batch run changed an existing file. $($expectedHash.Path)"
        }
    }

    $splitInput = Join-Path $batchFolder 'Книга на части'
    $splitOutput = Join-Path $batchFolder 'Части книги'
    $null = New-Item -ItemType Directory -Path $splitInput, $splitOutput -Force
    $splitSource = Join-Path $splitInput 'Две главы.fb2'
    ('<?xml version="1.0" encoding="UTF-8"?>' + "<?head retained?>`n" +
        $fixtureText.Replace('</body>', '<section><p>Second chapter.</p></section></body>') + '<?tail retained?>') |
        Set-Content -LiteralPath $splitSource -Encoding UTF8
    $splitHash = (Get-FileHash -LiteralPath $splitSource).Hash
    $splitReport = & $cli -FbeExe $isolation.Exe -ProfilesFile $profilesPath -Profile 'Мои книги' -Grouping split -SourceFolder $splitInput -Destination $splitOutput -Run
    if ($LASTEXITCODE -ne 0 -or @(Get-ChildItem -LiteralPath $splitOutput -File -Filter '*.fb2').Count -ne 2 -or
        (Get-FileHash -LiteralPath $splitSource).Hash -ne $splitHash) {
        throw "The CLI split failed or changed the input. $splitReport"
    }
    foreach ($splitFile in Get-ChildItem -LiteralPath $splitOutput -File -Filter '*.fb2') {
        $splitStream = [IO.File]::OpenRead($splitFile.FullName)
        try {
            $splitDocument = Assert-Fb2Serialization $splitStream
            if ($splitDocument.SelectNodes("/processing-instruction('head')[following-sibling::*]").Count -ne 1 -or
                $splitDocument.SelectNodes("/processing-instruction('tail')[preceding-sibling::*]").Count -ne 1) {
                throw 'Split changed the order of document-level processing instructions.'
            }
        } finally { $splitStream.Dispose() }
    }

    $seriesInput = Join-Path $batchFolder 'Серии'
    $seriesOutput = Join-Path $batchFolder 'Результаты серий'
    $null = New-Item -ItemType Directory -Path $seriesInput, $seriesOutput
    $seriesBooks = @(
        @{ file = 'b-two'; series = 'Shelf?'; number = '2' },
        @{ file = 'a-ten'; series = 'Shelf?'; number = '10' },
        @{ file = 'c-invalid'; series = 'Shelf?'; number = 'invalid' },
        @{ file = 'd-unnumbered'; series = 'Shelf?' },
        @{ file = 'e-other-one'; series = 'Shelf*'; number = '1' },
        @{ file = 'f-other-two'; series = 'Shelf*'; number = '2' },
        @{ file = 'g-without-series' }
    )
    foreach ($entry in $seriesBooks) {
        $sequence = if ($entry['series']) {
            $number = if ($entry['number']) { ' number="' + $entry['number'] + '"' }
            '<sequence name="' + $entry['series'] + '"' + $number + '/>'
        } else { '' }
        $path = Join-Path $seriesInput ($entry.file + '.fb2')
        $fixtureText.Replace('Fixture</book-title>', "$($entry.file)</book-title>").Replace('</title-info>', "$sequence</title-info>") |
            Set-Content -LiteralPath $path -Encoding UTF8
    }
    $seriesOptions = $rootOptions.Clone()
    $seriesOptions.Grouping = 'series'
    $seriesReport = & $cli @seriesOptions -SourceFolder $seriesInput -Destination $seriesOutput -Run
    if ($LASTEXITCODE -ne 1 -or $seriesReport -notmatch '(?m)^g-without-series\.fb2 — ' -or
        $seriesReport -notmatch '(?s)b-two\.fb2.*a-ten\.fb2.*c-invalid\.fb2.*d-unnumbered\.fb2' -or
        @(Get-ChildItem -LiteralPath $seriesOutput -File -Filter '*.fb2').Count -ne 2) {
        throw "Batch series numeric ordering, unknown numbers, grouping or filename disambiguation failed. $seriesReport"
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
    $env:FBE_FB2_OPERATIONS_BATCH_ONLY = $oldBatchOnly
    Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $passed -KeepArtifacts:$KeepArtifacts -PreserveContents:$KeepArtifacts
}

# Expected nonzero CLI results must not leak into the CI step's exit status.
exit 0
