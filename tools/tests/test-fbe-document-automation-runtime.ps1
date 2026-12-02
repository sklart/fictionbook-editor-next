[CmdletBinding()]
param([string]$FbeExe = (Join-Path $PSScriptRoot '../../out/Release/FBE.exe'))
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
# This targeted test only owns the launches below and their fixtures.
$iso = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'document-automation' -AbandonedRuntimeSweepDone
$passed = $false
$variables = @('FBE_NEXT_TEST_MODE', 'FBE_NEXT_TEST_SCENARIO', 'FBE_NEXT_TEST_AUTOMATION_SCRIPT', 'FBE_NEXT_TEST_AUTOMATION_SAVE_FAULT', 'FBE_NEXT_TEST_SETTINGS_DIRECTORY', 'FBE_NEXT_TRACE')
$previous = @{}
foreach ($name in $variables) { $previous[$name] = [Environment]::GetEnvironmentVariable($name) }
try {
    $root = Join-Path $iso.Root 'batch'
    $null = New-IsolatedFbeSettingsSeed -Isolation $iso -StartupScriptsDirectory $root
    $books = @{}
    $fixture = @'
<?xml version="1.0" encoding="utf-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0">
<description><title-info><genre>prose</genre><author><nickname>Test</nickname></author>
<book-title>@@TITLE@@</book-title><lang>ru</lang></title-info>
<document-info><author><nickname>Test</nickname></author><date>2026</date><id>automation-test</id><version>1.0</version></document-info></description>
<body><section id="test"><p>Текст книги</p></section></body>
<binary id="fixture.bin" content-type="application/octet-stream">AQIDBA==</binary>
</FictionBook>
'@
    foreach ($number in 1..10) {
        $file = Join-Path $root ('Книга {0:00}.fb2' -f $number)
        $title = 'Книга ' + $number
        $fixture.Replace('@@TITLE@@', $title) | Set-Content -LiteralPath $file -Encoding utf8
        $books[$file] = (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash
    }
    '<broken>' | Set-Content -LiteralPath (Join-Path $root 'повреждена.fb2') -Encoding utf8
    Compress-Archive -LiteralPath (Join-Path $root 'Книга 01.fb2') -DestinationPath (Join-Path $root 'single.zip')
    $archiveSources = @((Join-Path $root 'Книга 01.fb2'), (Join-Path $root 'Книга 02.fb2'))
    Compress-Archive -LiteralPath $archiveSources -DestinationPath (Join-Path $root 'multiple.zip')
    'function Run() { var e=window.external; if(e.OpenDocument(e.GetDocumentFilePath()) || e.GetLastScriptingError().indexOf("document-controller-required")<0) throw new Error("context diagnostic"); document.getElementById("test").setAttribute("title", "subscript"); }' |
        Set-Content -LiteralPath (Join-Path $root 'child.js') -Encoding utf8
    $script = Join-Path $root 'controller.batch.js'
    $source = @'
function Run() {
    var api = window.external, root = @@ROOT@@;
    function check(ok, phase) {
        if (!ok) throw new Error(phase + " | " + api.GetLastScriptingError() + " | " + api.GetLastSourceDiagnostic());
    }
    function file(name) { return api.CombinePath(root, name); }
    function title(doc) {
        doc.setProperty("SelectionNamespaces", "xmlns:fb='http://www.gribuser.ru/xml/fictionbook/2.0'");
        return doc.selectSingleNode("//fb:book-title");
    }
    try {
        check(api.GetScriptingApiVersion() === "1.6.0" && api.HasScriptingMethod("OpenDocument"), "version");
        check(api.NewDocument() && !api.IsDocumentModified(), "clean Untitled");
        var oldDocument = window.document;
        var counter = 0;
        for (var i = 1; i <= 10; ++i) {
            var filename = "Книга " + (i < 10 ? "0" : "") + i + ".fb2";
            check(api.OpenDocument(file(filename), i === 1 ? "prompt" : "abort"), "open " + i);
            check(window.external === api && window.document !== oldDocument && window.document.getElementById("test"), "MSHTML " + i);
            oldDocument = window.document;
            var xml = api.GetXMLDocument();
            check(title(xml).text === "Книга " + i && api.ValidateXMLDocument(xml), "detached XML " + i);
            check(api.GetXML().indexOf("AQIDBA==") >= 0, "binary " + i);
            check(api.SetXMLDocument(xml) && !api.IsDocumentModified(), "unchanged XML " + i);
            if (i === 1) {
                var differentSpelling = api.GetXML().replace(/encoding="([^"]+)"/i, function(_, encoding) {
                    return "encoding='" + encoding.toUpperCase() + "'";
                });
                check(api.SetXML(differentSpelling) && !api.IsDocumentModified(), "equivalent declaration spelling");
            }
            title(xml).text = "Готово " + i;
            check(title(api.GetXMLDocument()).text === "Книга " + i, "unapplied XML " + i);
            check(api.SetXMLDocument(xml, "Test XML") && api.IsDocumentModified(), "apply XML " + i);
            check(!api.SetXML("<malformed>") && title(api.GetXMLDocument()).text === "Готово " + i, "atomic XML " + i);
            check(!api.OpenDocument(file("missing.fb2"), "discard") && api.IsDocumentModified(), "missing file " + i);
            check(!api.OpenDocument(file("повреждена.fb2"), "discard") && api.IsDocumentModified(), "broken file " + i);
            check(!api.NewDocument() && api.GetLastScriptingError().indexOf("unsaved-changes") >= 0, "abort " + i);
            if (i === 1) {
                check(!api.CloseCurrentDocument("prompt") && api.IsDocumentOpen() && api.IsDocumentModified() &&
                    api.GetLastScriptingError().indexOf("cancelled") >= 0, "cancel prompt");
                var token = api.BeginDocumentUpdate("test", "{}");
                try { check(!api.CloseCurrentDocument("discard"), "transaction lock"); }
                finally { api.EndDocumentUpdate(token); }
                api.BeginUndoUnit(window.document, "test group");
                try { check(!api.CloseCurrentDocument("discard"), "Undo group lock"); }
                finally { api.EndUndoUnit(window.document); }
                check(!api.SetDocumentEncoding("not-an-encoding"), "invalid encoding");
                var legacyEncoding = api.GetXML().replace(/encoding="[^"]+"/i, 'encoding="windows-1251"');
                check(api.SetXML(legacyEncoding) && api.GetDocumentEncoding() === "windows-1251", "Body declaration-only encoding");
                check(api.SetDocumentEncoding("WINDOWS-1251"), "equivalent encoding");
                check(!api.SetXML(api.GetXML().replace("?>", ' standalone="yes"?>')) &&
                    api.GetLastScriptingError().indexOf("unsupported-xml-declaration") >= 0, "standalone rejection");
                check(api.RunDocumentScript(file("child.js")) && window.document.getElementById("test").getAttribute("title") === "subscript", "child script");
            }
            check(api.ValidateDocument() && api.SaveDocumentCopy(file("done" + i + ".fb2")), "save copy " + i);
            check(api.CloseCurrentDocument("discard") && !api.IsDocumentOpen() && window.document === null, "close " + i);
            check(api.ValidateXML(api.ReadTextFile(file("done" + i + ".fb2"), i === 1 ? "windows-1251" : "utf-8")), "standalone XML " + i);
            ++counter;
        }
        check(counter === 10 && oldDocument !== window.document, "loop state");
        check(api.OpenDocument(file("single.zip")) && api.ValidateDocument(), "single archive");
        check(!api.OpenDocument(file("multiple.zip")) && api.IsDocumentOpen() &&
            api.GetLastScriptingError().indexOf("archive-entry-required") >= 0, "ambiguous archive");
        check(api.CloseCurrentDocument(), "close archive");
        check(api.OpenDocument(file("done2.fb2")), "open saved copy");
        var saved = api.GetXMLDocument();
        title(saved).text = "Saved by mode";
        check(api.SetXMLDocument(saved) && api.IsDocumentModified(), "make named book dirty");
        check(api.OpenDocument(file("done2.fb2"), "save") && !api.IsDocumentModified() &&
            title(api.GetXMLDocument()).text === "Saved by mode", "save and reopen named book");
        check(!api.SaveDocumentAs(file("done4.fb2")) && api.GetLastScriptingError().indexOf("already-exists") >= 0,
            "SaveDocumentAs default protects existing file");
        check(api.SaveDocumentAs(file("alias.fb2")) && api.GetDocumentFilePath() === file("alias.fb2"), "SaveDocumentAs alias");
        var alias = api.GetXMLDocument();
        title(alias).text = "Saved by alias";
        check(api.SetXMLDocument(alias) && api.SaveDocument() && !api.IsDocumentModified(), "SaveDocument alias");
        check(api.OpenDocument(file("alias.fb2")) && title(api.GetXMLDocument()).text === "Saved by alias",
            "reopen saved alias");
        check(api.NewDocument() && !api.IsDocumentModified() && api.GetDocumentFilePath() === "", "final Untitled");
        check(api.SetXML(api.ReadTextFile(file("done3.fb2"))) && api.IsDocumentModified(), "edit Untitled");
        check(!api.ExitApplication("save") && api.GetLastScriptingError().indexOf("save-as-required") >= 0, "unnamed save refusal");
        check(api.NewDocument("discard") && !api.IsDocumentModified(), "clean Untitled after discard");
        check(api.ExitApplication(), "deferred exit");
        api.WriteTextFile(file("script-result.txt"), "PASS " + counter);
    } catch (problem) {
        api.WriteTextFile(file("script-result.txt"), String(problem.message || problem));
    }
}
'@
    $quotedRoot = ConvertTo-Json -Compress -InputObject $root
    $source.Replace('@@ROOT@@', $quotedRoot) | Set-Content -LiteralPath $script -Encoding utf8
    $env:FBE_NEXT_TEST_MODE = '1'
    $env:FBE_NEXT_TEST_SCENARIO = 'document-automation-runtime'
    $env:FBE_NEXT_TEST_AUTOMATION_SCRIPT = $script
    $env:FBE_NEXT_TEST_SETTINGS_DIRECTORY = Join-Path $iso.DataPath 'Settings'
    $env:FBE_NEXT_TRACE = '1'
    $report = Join-Path $iso.Root 'native-result.txt'
    $process = Start-Process $iso.Exe -WorkingDirectory $iso.Root -ArgumentList @('--portable', '-b', $report) -WindowStyle Hidden -PassThru
    $code = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario 'document-automation' -Report $report -TimeoutSeconds 75
    $scriptReport = Join-Path $root 'script-result.txt'
    $details = if (Test-Path -LiteralPath $scriptReport) { Get-Content -Raw -LiteralPath $scriptReport } else { 'missing script result' }
    if ($code -ne 0 -or $details -ne 'PASS 10' -or (Get-Content -Raw -LiteralPath $report) -notmatch 'result=PASS') {
        throw "Document automation failed (exit=$code): $details"
    }
    foreach ($file in $books.Keys) {
        if ((Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash -ne $books[$file]) { throw "Original changed: $file" }
    }
    [xml]$result = [Text.Encoding]::GetEncoding(1251).GetString([IO.File]::ReadAllBytes((Join-Path $root 'done1.fb2')))
    if ($result.FictionBook.description.'title-info'.'book-title' -cne 'Готово 1' -or $result.FictionBook.binary.'#text' -cnotmatch 'AQIDBA==') {
        throw 'Cyrillic text or embedded binary changed on save'
    }

    $sourceController = Join-Path $root 'source.batch.js'
    $sourceProbe = @'
function Run() {
    var api = window.external;
    function check(ok, phase) {
        if (!ok) throw new Error(phase + " | " + api.GetLastScriptingError() + " | " + api.GetLastSourceDiagnostic());
    }
    try {
        check(api.GetCurrentViewMode() === "source", "initial Source mode");
        var xml = api.GetXML().replace("Исходный заголовок", "Изменено в Коде");
        check(api.SetXML(xml) && api.IsDocumentModified() && api.GetXML().indexOf("Изменено в Коде") >= 0, "apply in Source");
        var dom = api.GetXMLDocument();
        check(dom.loadXML(api.GetXML().replace(/encoding="[^"]+"/i, 'encoding="windows-1251"')) &&
            api.SetXMLDocument(dom) && api.GetDocumentEncoding() === "windows-1251", "Source DOM declaration-only encoding");
        check(api.SetDocumentEncoding("WINDOWS-1251"), "same Source encoding");
        check(api.GetXML().indexOf('encoding="windows-1251"') >= 0, "Source declaration");
        @@TRANSITION@@
        api.WriteTextFile(@@RESULT@@, "PASS");
    } catch (problem) {
        api.WriteTextFile(@@RESULT@@, String(problem.message || problem));
    }
}
'@
    $nextPath = ConvertTo-Json -Compress -InputObject (Join-Path $root 'Книга 01.fb2')
    $finish = 'check(api.NewDocument() && !api.IsDocumentModified() && api.ExitApplication(), "clean exit");'
    $transitions = [ordered]@{
        new = 'check(api.NewDocument("save") && !api.IsDocumentModified() && api.ExitApplication(), "save then New");'
        open = "check(api.OpenDocument($nextPath, " + '"save") && api.IsDocumentOpen(), "save then Open"); ' + $finish
        close = 'check(api.CloseCurrentDocument("save") && !api.IsDocumentOpen(), "save then Close"); ' + $finish
        exit = 'check(api.ExitApplication("save"), "deferred save then Exit");'
    }
    foreach ($transition in $transitions.Keys) {
        $sourceBook = Join-Path $root "source-$transition.fb2"
        $fixture.Replace('@@TITLE@@', 'Исходный заголовок') | Set-Content -LiteralPath $sourceBook -Encoding utf8
        $sourceReport = Join-Path $root "source-$transition-result.txt"
        $scriptPath = if ($transition -eq 'exit') { Join-Path $root 'source-exit.batch.js' } else { $sourceController }
        $sourceProbe.Replace('@@RESULT@@', (ConvertTo-Json -Compress -InputObject $sourceReport)).
            Replace('@@TRANSITION@@', $transitions[$transition]) | Set-Content -LiteralPath $scriptPath -Encoding utf8
        $env:FBE_NEXT_TEST_AUTOMATION_SCRIPT = $scriptPath
        $report = Join-Path $iso.Root "source-$transition-native-result.txt"
        $process = Start-Process $iso.Exe -WorkingDirectory $iso.Root -ArgumentList @('--portable', '-b', $report, $sourceBook) -WindowStyle Hidden -PassThru
        $code = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario "document-automation-source-$transition" -Report $report -TimeoutSeconds 75
        $details = if (Test-Path -LiteralPath $sourceReport) { Get-Content -Raw -LiteralPath $sourceReport } else { 'missing script result' }
        if ($code -ne 0 -or $details -ne 'PASS' -or (Get-Content -Raw -LiteralPath $report) -notmatch 'result=PASS') {
            throw "Source automation '$transition' failed (exit=$code): $details"
        }
        $savedSource = [Text.Encoding]::GetEncoding(1251).GetString([IO.File]::ReadAllBytes($sourceBook))
        if ($savedSource -cnotmatch 'encoding="windows-1251"' -or $savedSource -cnotmatch 'Изменено в Коде') {
            throw "Source file encoding or contents differ for '$transition'"
        }
    }

    $env:FBE_NEXT_TEST_AUTOMATION_SCRIPT = Join-Path $root 'save-fault.batch.js'
    $saveFaultProbe = @'
function Run() {
    var api = window.external;
    var path = api.GetDocumentFilePath();
    var xml = api.GetXML().replace("source-fault-original", "source-fault-edited");
    var message = "PASS";
    if (api.GetCurrentViewMode() !== "source" || !api.SetXML(xml) || api.NewDocument("save") ||
        api.GetDocumentFilePath() !== path || api.GetXML() !== xml ||
        api.GetLastScriptingError().indexOf(@@ERROR@@) < 0) {
        message = api.GetLastScriptingError() + " | " + api.GetLastSourceDiagnostic();
    }
    api.WriteTextFile(@@RESULT@@, message);
}
'@
    foreach ($phase in 'before-sync', 'write-locked', 'after-write') {
        $env:FBE_NEXT_TEST_AUTOMATION_SAVE_FAULT = $phase
        $phaseBook = Join-Path $root "$phase.fb2"
        $fixture.Replace('@@TITLE@@', 'source-fault-original') | Set-Content -LiteralPath $phaseBook -Encoding utf8
        $before = (Get-FileHash -LiteralPath $phaseBook -Algorithm SHA256).Hash
        $phaseResult = Join-Path $root "$phase-script-result.txt"
        $expectedCode = switch ($phase) {
            'before-sync' { 'source-changes-must-be-applied' }
            'write-locked' { '"hasError":true' }
            'after-write' { 'file-saved-editor-state-pending' }
        }
        $saveFaultProbe.Replace('@@ERROR@@', (ConvertTo-Json -Compress -InputObject $expectedCode)).
            Replace('@@RESULT@@', (ConvertTo-Json -Compress -InputObject $phaseResult)) |
            Set-Content -LiteralPath $env:FBE_NEXT_TEST_AUTOMATION_SCRIPT -Encoding utf8
        $lockedSource = if ($phase -eq 'write-locked') {
            [IO.File]::Open($phaseBook, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read)
        }
        try {
            $report = Join-Path $iso.Root "$phase-native-result.txt"
            $process = Start-Process $iso.Exe -WorkingDirectory $iso.Root -ArgumentList @('--portable', '-b', $report, $phaseBook) -WindowStyle Hidden -PassThru
            $code = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario $phase -Report $report -TimeoutSeconds 75
        } finally { if ($lockedSource) { $lockedSource.Dispose() } }
        $details = if (Test-Path -LiteralPath $phaseResult) { Get-Content -Raw -LiteralPath $phaseResult } else { 'missing script result' }
        if ($code -ne 0 -or $details -ne 'PASS' -or (Get-Content -Raw -LiteralPath $report) -notmatch 'result=PASS') {
            throw "Source save failure phase '$phase' failed (exit=$code): $details"
        }
        if ($phase -eq 'after-write') {
            if ((Get-Content -Raw -LiteralPath $phaseBook) -notmatch 'source-fault-edited') { throw 'Post-write diagnostic without committed data' }
        } elseif ((Get-FileHash -LiteralPath $phaseBook -Algorithm SHA256).Hash -ne $before) {
            throw "Source file changed during phase '$phase'"
        }
    }
    $env:FBE_NEXT_TEST_AUTOMATION_SAVE_FAULT = $null

    $env:FBE_NEXT_TEST_AUTOMATION_SCRIPT = Join-Path $root 'recheck.batch.js'
    $recheck = @'
function Run() {
    var api = window.external;
    if (!api.NewDocument() || !api.ExitApplication() || !api.SetXML(api.ReadTextFile(@@FIXTURE@@))) {
        throw new Error(api.GetLastScriptingError());
    }
}
'@
    $recheck.Replace('@@FIXTURE@@', (ConvertTo-Json -Compress -InputObject (Join-Path $root 'done3.fb2'))) |
        Set-Content -LiteralPath $env:FBE_NEXT_TEST_AUTOMATION_SCRIPT -Encoding utf8
    $report = Join-Path $iso.Root 'recheck-native-result.txt'
    $process = Start-Process $iso.Exe -WorkingDirectory $iso.Root -ArgumentList @('--portable', '-b', $report) -WindowStyle Hidden -PassThru
    $code = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario 'document-automation-exit-recheck' -Report $report -TimeoutSeconds 75
    if ($code -ne 0 -or (Get-Content -Raw -LiteralPath $report) -notmatch 'result=PASS') {
        throw "Exit recheck did not reject changes made after the request (exit=$code)"
    }

    $exampleRoot = Join-Path $iso.Root 'Пакетная обработка'
    $input = Join-Path $exampleRoot 'Исходники'
    $destination = Join-Path $exampleRoot 'Готовое'
    $archive = Join-Path $exampleRoot 'Исходники после обработки'
    foreach ($directory in $input, $destination, $archive) {
        $null = New-Item -ItemType Directory -Force -Path $directory
    }
    foreach ($name in '01 good', '03 conflict', '04 good', '05 locked') {
        $fixture.Replace('@@TITLE@@', " $name ") | Set-Content -LiteralPath (Join-Path $input "$name.fb2") -Encoding utf8
    }
    '<broken>' | Set-Content -LiteralPath (Join-Path $input '02 broken.fb2') -Encoding utf8
    'sentinel' | Set-Content -LiteralPath (Join-Path $destination '03 conflict_DONE.fb2') -Encoding utf8
    $hashes = @{}
    Get-ChildItem -LiteralPath $input -File | ForEach-Object {
        $hashes[$_.Name] = (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash
    }
    $example = Get-Content -LiteralPath (Join-Path $PSScriptRoot '../../docs/examples/batch-processing.batch.js') -Raw
    $env:FBE_NEXT_TEST_AUTOMATION_SCRIPT = Join-Path $root 'example.batch.js'
    $example.Replace('"D:\\Пакетная обработка"', (ConvertTo-Json -Compress -InputObject $exampleRoot)) |
        Set-Content -LiteralPath $env:FBE_NEXT_TEST_AUTOMATION_SCRIPT -Encoding utf8
    $report = Join-Path $iso.Root 'example-native-result.txt'
    $locked = [IO.File]::Open((Join-Path $input '05 locked.fb2'), [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read)
    try {
        $process = Start-Process $iso.Exe -WorkingDirectory $iso.Root -ArgumentList @('--portable', '-b', $report) -WindowStyle Hidden -PassThru
        $code = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario 'document-automation-example' -Report $report -TimeoutSeconds 75
    } finally { $locked.Dispose() }
    if ($code -ne 0 -or (Get-Content -Raw -LiteralPath $report) -notmatch 'result=PASS') {
        throw "Batch example failed (exit=$code)"
    }
    $exampleReport = @(Get-ChildItem -LiteralPath $exampleRoot -Filter '*.txt')
    if ($exampleReport.Count -ne 1) { throw 'Expected one batch report' }
    $summary = Get-Content -Raw -LiteralPath $exampleReport[0].FullName
    if ($summary -notmatch '(?s)Найдено: 5.*Обработано: 2.*Пропущено: 1.*Ошибок: 2.*01 good.*02 broken.*03 conflict.*04 good.*Копия сохранена, обработка не завершена\t05 locked') {
        throw "Unexpected batch report: $summary"
    }
    foreach ($file in $hashes.Keys) {
        $parent = if ($file.EndsWith('good.fb2')) { $archive } else { $input }
        if ((Get-FileHash -LiteralPath (Join-Path $parent $file) -Algorithm SHA256).Hash -ne $hashes[$file]) {
            throw "Batch source changed or ended in the wrong directory: $file"
        }
    }
    if ((Get-Content -LiteralPath (Join-Path $destination '03 conflict_DONE.fb2')) -cne 'sentinel') {
        throw 'Batch overwrote an existing destination'
    }
    if (-not (Test-Path -LiteralPath (Join-Path $destination '05 locked_DONE.fb2'))) {
        throw 'Batch lost the output after a failed move'
    }
    $passed = $true
    Write-Host 'PASS: 10 books, synchronous MSHTML replacement, XML DOM, atomic failure, dirty-state, Windows-1251, deferred exit, batch report and original SHA-256'
} finally {
    foreach ($name in $variables) { [Environment]::SetEnvironmentVariable($name, $previous[$name]) }
    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
}
