[CmdletBinding()]
param(
    [string]$FbeExe = (Join-Path $PSScriptRoot '../../out/Release/FBE.exe'),
    [switch]$HiddenDesktop,
    [string]$TaKirScript,
    [string]$TaKirBook
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
# This targeted test only owns the launches below and their fixtures.
$iso = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'document-automation' -AbandonedRuntimeSweepDone
$passed = $false
$cycle = $null
$crossVolume = ''
$desktop = $null
function Start-AutomationTestProcess {
    param([string[]]$ProcessArguments)
    if ($desktop) { return $desktop.Start($iso.Exe, $iso.Root, $ProcessArguments, $null) }
    Start-Process $iso.Exe -WorkingDirectory $iso.Root -ArgumentList $ProcessArguments -WindowStyle Hidden -PassThru
}
$variables = @('FBE_NEXT_TEST_MODE', 'FBE_NEXT_TEST_SCENARIO', 'FBE_NEXT_TEST_AUTOMATION_SCRIPT', 'FBE_NEXT_TEST_AUTOMATION_SAVE_FAULT', 'FBE_NEXT_TEST_SETTINGS_DIRECTORY', 'FBE_NEXT_TRACE')
$previous = @{}
foreach ($name in $variables) { $previous[$name] = [Environment]::GetEnvironmentVariable($name) }
try {
    if ($HiddenDesktop) {
        if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
            Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
        }
        $desktop = [FbeHiddenWindowsDesktop]::new()
    }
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
    $fixture.Replace('@@TITLE@@', 'Encoding').Replace('Текст книги', 'Encoding sample') |
        Set-Content -LiteralPath (Join-Path $root 'encoding.fb2') -Encoding utf8
    Compress-Archive -LiteralPath (Join-Path $root 'Книга 01.fb2') -DestinationPath (Join-Path $root 'single.zip')
    $archiveSources = @((Join-Path $root 'Книга 01.fb2'), (Join-Path $root 'Книга 02.fb2'))
    Compress-Archive -LiteralPath $archiveSources -DestinationPath (Join-Path $root 'multiple.zip')
    'function Run() { var e=window.external; if(e.OpenDocument(e.GetDocumentFilePath()) || e.GetLastScriptingError().indexOf("document-controller-required")<0) throw new Error("context diagnostic"); document.getElementById("test").setAttribute("title", "subscript"); }' |
        Set-Content -LiteralPath (Join-Path $root 'child.js') -Encoding utf8
    @'
function Run() {
    var api = window.external;
    if (!api.IsBatchMode() || api.GetScriptArguments() !== '{"step":2}') throw new Error("nested arguments");
    api.SetScriptResult('["inner",2]');
}
'@ | Set-Content -LiteralPath (Join-Path $root 'child-inner.js') -Encoding utf8
    @'
function Run() {
    var api = window.external;
    var args = api.GetScriptArguments();
    if (!api.IsBatchMode() || (args !== '{"step":1}' && args !== '{}')) throw new Error("outer arguments");
    if (args !== '{}') {
        var nested = api.RunDocumentScriptEx(api.CombinePath(api.GetCurrentScriptDirectory(), "child-inner.js"), '{"arguments":{"step":2}}');
        if (nested.indexOf('"status":"ok"') < 0 || nested.indexOf('"result":["inner",2]') < 0 ||
            api.GetScriptArguments() !== args) throw new Error("nested result");
    }
    if (!api.SetScriptResult(args)) throw new Error("outer result");
}
'@ | Set-Content -LiteralPath (Join-Path $root 'child-outer.js') -Encoding utf8
    @'
function Run() {
    var api = window.external;
    if (api.GetScriptArguments() === '{"inner":true}') {
        MsgBox("Nested");
        throw new Error("After nested message");
    }
    MsgBox("First\nстрока");
    var inner = api.RunDocumentScriptEx(api.GetCurrentScriptPath(),
        '{"arguments":{"inner":true},"collectMessages":true}');
    if (inner.indexOf('"status":"error"') < 0 || inner.indexOf('After nested message') < 0 ||
        inner.indexOf('"messages":["Nested"]') < 0)
        throw new Error("Nested message result: " + inner);
    api.MsgBox("Last");
}
'@ | Set-Content -LiteralPath (Join-Path $root 'child-messages.js') -Encoding utf8
    'function Run() { throw new Error("test child failure"); }' |
        Set-Content -LiteralPath (Join-Path $root 'child-error.js') -Encoding utf8
    function Write-ReviewedBatchScript([string]$name, [string]$code, [string]$compatibility, [string]$executionMode) {
        $utf8 = [Text.UTF8Encoding]::new($false)
        $hash = [Security.Cryptography.SHA256]::Create()
        try { $revision = [BitConverter]::ToString($hash.ComputeHash($utf8.GetBytes($code))).Replace('-', '').ToLowerInvariant() }
        finally { $hash.Dispose() }
        $card = [ordered]@{
            schema = 1; title = $name; version = '1.0'; summary = $name
            description = $name; scope = 'book'; modifiesDocument = $true; requiresSelection = $false
            usage = @(); warnings = @(); authors = @(@{ name = 'Runtime test'; role = 'author' })
            dependencies = @(); dependenciesComplete = $true
            batchCompatibility = $compatibility
            sourceRevision = @{ algorithm = 'sha256-exclude-fbe-card-v1'; sha256 = $revision; reviewStatus = 'reviewed' }
        }
        if ($executionMode) { $card.executionMode = $executionMode }
        $block = "/*<FBE-SCRIPT-CARD version=`"1`">`r`n" + ($card | ConvertTo-Json -Compress -Depth 6) +
            "`r`n</FBE-SCRIPT-CARD>*/`r`n"
        [IO.File]::WriteAllText((Join-Path $root $name), $block + $code, $utf8)
    }
    Write-ReviewedBatchScript 'child-safe.js' 'function Run() { window.external.SetScriptResult("42"); }' 'safe'
    Write-ReviewedBatchScript 'child-interactive.js' 'function Run() { window.external.SetScriptResult("false"); }' 'interactive'
    Write-ReviewedBatchScript 'child-prompt.js' @'
function Run() {
    var api = window.external;
    document.getElementById("test").firstChild.innerText = "Изменение перед диалогом";
    try { window.prompt("Forbidden"); } catch (denied) {}
    try { api.SaveDocumentCopy(api.CombinePath(api.GetCurrentScriptDirectory(), "dialog-result.fb2")); }
    catch (denied) {}
}
'@ 'safe'
    Write-ReviewedBatchScript 'child-dialog.js' 'function Run() { window.external.ShowMessage("Forbidden", "Probe"); }' 'safe'
    $classicA = $fixture.Replace('@@TITLE@@', 'Classic A')
    $classicB = $fixture.Replace('@@TITLE@@', 'Classic B').Replace('id="test"', 'id="second"')
    $classicA | Set-Content -LiteralPath (Join-Path $root 'classic-a.fb2') -Encoding utf8
    $classicB | Set-Content -LiteralPath (Join-Path $root 'classic-b.fb2') -Encoding utf8
    $classicA.Replace('<genre>prose</genre>', '<unknown/>') |
        Set-Content -LiteralPath (Join-Path $root 'classic-invalid.fb2') -Encoding utf8
    'function Run() { document.getElementById("second").firstChild.innerText = "Edited by classic child"; MsgBox("classic child message"); }' |
        Set-Content -LiteralPath (Join-Path $root 'classic-child.js') -Encoding utf8
    foreach ($name in 'classic-copy.fb2', 'classic-out.fb2') {
        'destination existed' | Set-Content -LiteralPath (Join-Path $root $name) -Encoding utf8
    }
    Write-ReviewedBatchScript 'classic.js' @'
function Run() {
    var api = window.external;
    var base = api.GetCurrentScriptDirectory();
    var report = api.CombinePath(base, "classic-result.txt");
    function path(name) { return api.CombinePath(base, name); }
    function check(ok, phase) { if (!ok) throw new Error(phase); }
    function throwsWithDescription(operation, phase) {
        try { operation(); }
        catch (e) {
            check(e.description && e.message, phase + " exception details");
            return e.description;
        }
        throw new Error(phase + " did not throw");
    }
    try {
        check(api.IsBatchMode() && api.GetCurrentScriptName() === "classic.js", "plain .js controller");
        check(api.HasScriptingMethod("SelectFile") && api.HasScriptingMethod("SelectFiles") &&
              api.HasScriptingMethod("CloseDocument"), "new method names");
        check(typeof api.OpenDocument("batch\\classic-a.fb2") === "undefined", "relative path and void open");
        check(document.getElementById("test") && api.ValidateDocument() && !api.IsDocumentModified(), "first book");
        var old = window.document;
        var schemaError = throwsWithDescription(function () { api.OpenDocument("batch\\classic-invalid.fb2"); }, "strict open");
        check(schemaError.indexOf("validation") >= 0 && schemaError.indexOf("line") >= 0 && schemaError.indexOf("column") >= 0 &&
              window.document === old && document.getElementById("test"), "strict open preserves previous book");
        throwsWithDescription(function () { api.ValidateXML("<wrong>"); }, "malformed XML");
        check(typeof api.OpenDocument(path("classic-b.fb2")) === "undefined" && window.document !== old &&
              document.getElementById("second") && !document.getElementById("test"), "live document after switch");
        var oldMessage = MsgBox, messages = [];
        MsgBox = function (message) { messages.push(message); };
        try { check(apiRunCmd(path("classic-child.js")), "apiRunCmd executes child"); }
        finally { MsgBox = oldMessage; }
        check(messages.length === 1 && messages[0] === "classic child message" && api.IsDocumentModified() &&
              api.GetXML().indexOf("Edited by classic child") >= 0, "apiRunCmd runs on the second book");
        throwsWithDescription(function () { api.CloseDocument(); }, "close refuses unsaved edits");
        throwsWithDescription(function () { api.NewDocument(); }, "new refuses unsaved edits");
        check(typeof api.SaveDocumentCopy("batch\\classic-copy.fb2") === "undefined" && api.IsDocumentModified() &&
              api.GetDocumentFilePath() === path("classic-b.fb2"), "overwrite copy keeps path and dirty status");
        check(typeof api.SaveDocumentAs("batch\\classic-out.fb2") === "undefined" && !api.IsDocumentModified() &&
              api.GetDocumentFilePath() === path("classic-out.fb2"), "overwrite save as changes path");
        var dom = api.GetXMLDocument();
        dom.selectSingleNode("//fb:book-title").text = "Changed classic title";
        check(api.ValidateXMLDocument(dom) && typeof api.SetXMLDocument(dom) === "undefined" &&
              api.IsDocumentModified() && api.CanUndo(), "XML update is undoable");
        check(typeof api.SetDocumentEncoding("utf-8") === "undefined" &&
              typeof api.SaveDocument() === "undefined" && !api.IsDocumentModified(), "classic save");
        check(typeof api.CloseDocument() === "undefined" &&
              !api.IsDocumentModified() && api.GetDocumentFilePath() === "" && api.IsDocumentOpen(), "clean Untitled");
        check(typeof api.NewDocument() === "undefined" && api.ExitApplication(), "controller continues after close and new");
        api.WriteTextFile(report, "PASS");
    } catch (e) {
        api.WriteTextFile(report, (e.description || e.message || String(e)) + " | " +
            api.GetLastScriptingError() + " | " + api.GetLastSourceDiagnostic());
    }
}
'@ 'unknown' 'classic-286'
    $filesRoot = Join-Path $root 'Проверка файлов'
    $nestedDirectory = New-Item -ItemType Directory -Force -Path (Join-Path $filesRoot 'Вложение')
    [IO.File]::WriteAllText((Join-Path $filesRoot 'А б.txt'), 'abc', [Text.UTF8Encoding]::new($false))
    [IO.File]::WriteAllText((Join-Path $nestedDirectory.FullName 'Я.txt'), 'longer', [Text.UTF8Encoding]::new($false))
    [IO.File]::WriteAllText((Join-Path $filesRoot 'hidden.txt'), 'a')
    [IO.File]::SetAttributes((Join-Path $filesRoot 'hidden.txt'), [IO.FileAttributes]::Hidden)
    $null = New-Item -ItemType HardLink -Path (Join-Path $filesRoot 'А дубль.txt') -Target (Join-Path $filesRoot 'А б.txt')
    $cycle = Join-Path $nestedDirectory.FullName 'Цикл'
    $null = New-Item -ItemType Junction -Path $cycle -Target $filesRoot
    $build = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../build'))
    if ([IO.Path]::GetPathRoot($build) -ne [IO.Path]::GetPathRoot($root)) {
        $crossVolume = Join-Path $build ('scripting-cross-volume-' + [guid]::NewGuid().ToString('N'))
        $null = [IO.Directory]::CreateDirectory($crossVolume)
    }
    $png = 'iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVQIHWP4z8DwHwAFgAI/ScLttAAAAABJRU5ErkJggg=='
    [IO.File]::WriteAllBytes((Join-Path $root 'cover.png'), [Convert]::FromBase64String($png))
    $convert = $fixture.Replace('@@TITLE@@', 'Книга конвертации').Replace('<binary id="fixture.bin" content-type="application/octet-stream">AQIDBA==</binary>', '')
    $convert | Set-Content -LiteralPath (Join-Path $root 'convert.fb2') -Encoding utf8
    $structure = $convert.Replace('<body><section id="test"><p>Текст книги</p></section></body>',
        '<body><section id="one"><p>Начало <a xmlns:l="http://www.w3.org/1999/xlink" l:href="#two">переход</a> <a xmlns:l="http://www.w3.org/1999/xlink" l:href="#note-a" type="note">[9]</a></p></section><section id="two"><p>Конец</p></section><section/></body><body name="notes"><section id="note-a"><title><p>9</p></title><p>Сноска</p></section></body>')
    $structure | Set-Content -LiteralPath (Join-Path $root 'structure.fb2') -Encoding utf8
    $notesFixture = $structure.Replace('>[9]</a>', '>[9]</a> <a xmlns:l="http://www.w3.org/1999/xlink" l:href="#note-a" type="note">[9]</a> <a xmlns:l="http://www.w3.org/1999/xlink" l:href="#comment-a">комментарий</a>').
        Replace('</FictionBook>', '<body name="comments"><section id="comment-a"><title><p>Комм. 1</p></title><p>Текст</p></section><section id="comment-unused"><p>Свободный</p></section></body></FictionBook>')
    [IO.File]::WriteAllText((Join-Path $root 'notes-diagnostics.fb2'), $notesFixture, [Text.UTF8Encoding]::new($false))
    $annotation = '<annotation id="summary" xml:lang="ru"><p>Текст <emphasis>курсив</emphasis> <strong>жирный</strong> <a l:href="#test">ссылка</a></p><empty-line/><p><image l:href="#picture.png" alt="Рисунок"/></p></annotation>'
    $metadataBook = $convert.Replace('<FictionBook xmlns=', '<FictionBook xmlns:l="http://www.w3.org/1999/xlink" xmlns=').
        Replace('</book-title><lang>ru</lang>', '</book-title>' + $annotation + '<lang>ru</lang><sequence name="Мир книг"><sequence name="Цикл" number="3" xml:lang="ru"><sequence name="Трилогия"/></sequence></sequence>').
        Replace('</document-info></description>', '</document-info><publish-info><city>Город</city><sequence name="Серия издательства"><sequence name="Подсерия" number="5"/></sequence></publish-info><custom-info info-type="custom">Сохранить</custom-info></description>').
        Replace('</FictionBook>', '<binary id="picture.png" content-type="image/png">' + $png + '</binary></FictionBook>')
    [IO.File]::WriteAllText((Join-Path $root 'metadata.fb2'), $metadataBook, [Text.UTF8Encoding]::new($false))
    $script = Join-Path $root 'controller.batch.js'
    $source = @'
function Run() {
    var api = window.external, root = @@ROOT@@, runtime = @@RUNTIME@@;
    function check(ok, phase) {
        if (!ok) throw new Error(phase + " | " + api.GetLastScriptingError() + " | " + api.GetLastSourceDiagnostic());
    }
    function file(name) { return api.CombinePath(root, name); }
    function title(doc) {
        return doc.selectSingleNode("//fb:book-title");
    }
    function checksFileOperations() {
        var folder = file("Проверка файлов");
        function local(name) { return api.CombinePath(folder, name); }
        var a = local("А б.txt"), hardlink = local("А дубль.txt"), b = local("Копия.txt"), moved = local("Смена.txt");
        var files = JSON.parse(api.ListFiles(folder, '{"filter":"*.txt","recursive":true,"sort":"size","descending":true}'));
        check(files.schemaVersion === 1 && files.entries.length === 2 && files.entries[0].name === "Я.txt",
              "unicode hierarchical enumeration");
        files = JSON.parse(api.ListFiles(folder, '{"filter":"*.txt","recursive":true,"includeHidden":true,"followReparsePoints":true}'));
        check(files.entries.length === 3 && JSON.parse(api.ListDirectories(folder, '{"recursive":true,"followReparsePoints":true}')).entries.length === 1,
              "hidden, directory and cycle policy");
        check(api.AreSameFile(a, hardlink) && !api.AreSameFile(a, local("hidden.txt")) &&
              api.AreSameDirectory(folder, folder + "\\") &&
              api.AreSameDirectory(folder, local("Вложение\\Цикл")), "physical identity");
        var sha = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
        check(api.GetFileHash(a) === sha && api.GetFileHash(a, "MD5") === "900150983cd24fb0d6963f7d28e17f72" &&
              api.GetFileHash(a, "sha-1") === "a9993e364706816aba3e25717850c26c9cd0d89d" &&
              api.GetFileHash(a, "SHA-512") === "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f",
              "Windows CNG known answers");
        check(JSON.parse(api.GetFileInfo(a)).file.size === 3 && api.CopyFile(a, b) &&
              api.GetFileHash(b) === sha && !api.AreSameFile(a, b), "copy and metadata");
        var rejected = false;
        try { api.CopyFile(local("hidden.txt"), b); }
        catch (error) { rejected = api.GetLastScriptingError().indexOf("already-exists") >= 0; }
        check(rejected && api.GetFileHash(b) === sha, "copy no overwrite");
        rejected = false;
        try { api.MoveFile(a, b); }
        catch (error) { rejected = api.GetLastScriptingError().indexOf("already-exists") >= 0; }
        check(rejected && api.FileExists(a) && api.GetFileHash(b) === sha, "move no overwrite");
        rejected = false;
        try { api.CopyFile(a, hardlink, true); } catch (error) { rejected = true; }
        check(rejected && api.FileExists(a) && api.GetFileHash(hardlink) === sha, "same-file protection");
        check(api.CopyFile(local("Вложение\\Я.txt"), b, true) && api.GetFileHash(b) !== sha &&
              api.MoveFile(b, moved) && !api.FileExists(b), "copy overwrite and move");
        rejected = false;
        try { api.ListFiles(folder, '{"recursive":"true"}'); } catch (error) { rejected = true; }
        check(rejected, "list types");
        var cross = @@CROSS@@;
        if (cross) {
            var origin = local("cross-source.txt"), target = api.CombinePath(cross, "cross.txt");
            check(api.CopyFile(a, origin) && api.WriteTextFile(target, "previous") &&
                  api.MoveFile(origin, target, true) && !api.FileExists(origin) &&
                  api.GetFileHash(target) === sha, "cross-volume verified overwrite");
        }
    }
    try {
        check(api.GetScriptingApiVersion() === "1.6.0" && api.HasScriptingMethod("OpenDocument"), "version");
        check(api.HasScriptingMethod("GetFileHash") && JSON.parse(api.GetScriptingCapabilities()).capabilities.fileOperations,
              "file capabilities");
        checksFileOperations();
        check(api.NewDocument() && !api.IsDocumentModified(), "clean Untitled");
        check(JSON.parse(api.GetDocumentInfo()).open && !JSON.parse(api.GetDocumentInfo()).canSaveToPath &&
              JSON.parse(api.GetDocumentLocation()).storagePath === "", "untitled document info");
        var inspected = JSON.parse(api.InspectDocumentFile(file("Книга 01.fb2"), '{"structure":true,"binaries":true}'));
        check(inspected.status === "ok" && inspected.metadata.title === "Книга 1" &&
              inspected.metadata.authors[0].nickname === "Test" && inspected.statistics.words === 2 &&
              inspected.statistics.binaryBytes === 4 && inspected.binaries[0].id === "fixture.bin" &&
              inspected.outline[0].id === "test" && inspected.schema.valid &&
              JSON.parse(api.InspectDocumentFile(file("повреждена.fb2"))).status === "error" &&
              JSON.parse(api.InspectDocumentFile(file("single.zip"), '{"diagnostics":false}')).container === "zip" &&
              !api.IsDocumentModified(), "offline file inspection");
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
                var stats = JSON.parse(api.GetDocumentStatistics('{"scope":"main"}')).statistics;
                check(stats.words === 2 && stats.characters === 11 && stats.paragraphs === 1 &&
                      stats.sections === 1 && stats.binaryBytes === 4 && JSON.parse(api.GetBookMetadata()).metadata.title === "Книга 1" &&
                      JSON.parse(api.GetDocumentOutline()).sections[0].id === "test" &&
                      JSON.parse(api.GetDocumentLinks()).links.length === 0 &&
                      JSON.parse(api.FindBrokenLinks()).issues.length === 0 &&
                      JSON.parse(api.FindDuplicateIds()).issues.length === 0 &&
                      JSON.parse(api.FindUnreferencedBinaries()).issues[0].value === "fixture.bin" &&
                      JSON.parse(api.GetNotes()).notes.length === 0, "live book analysis " + JSON.stringify(stats) +
                      " " + api.GetBookMetadata() + " " + api.GetDocumentOutline() + " " + api.GetDocumentLinks() +
                      " " + api.FindBrokenLinks() + " " + api.FindDuplicateIds() + " " + api.FindUnreferencedBinaries());
                var expectedBinaryHash = "9f64a747e1b97f131fabb6b447296c9b6f0201e79fb3c5356e6c77e89b6a806a";
                check(JSON.parse(api.ListBinaries()).binaries[0].size === 4 &&
                      JSON.parse(api.ListBinaries('{"imagesOnly":true}')).binaries.length === 0 &&
                      api.GetBinaryHash("fixture.bin") === expectedBinaryHash &&
                      JSON.parse(api.FindDuplicateBinaries()).groups.length === 0 &&
                      JSON.parse(api.GetCoverImage()).covers.length === 0 &&
                      JSON.parse(api.GetBinaryReferences("fixture.bin")).references.length === 0,
                      "payload store reads");
                check(api.GoToElement("test") && api.SelectElement(window.document.getElementById("test")) &&
                      JSON.parse(api.FindText("Текст", '{"wholeWord":true}')).matches[0].text === "Текст" &&
                      JSON.parse(api.FindAllText("Т[е]кст", '{"regex":true}')).count === 1 &&
                      JSON.parse(api.CountMatches("книги")).count === 1, "design navigation and search");
                var previousSearchXml = api.GetXML();
                var previousSelection = api.GetSelectionText(), previousUndo = api.CanUndo(), previousRedo = api.CanRedo();
                var previousDirty = api.IsDocumentModified();
                var planned = JSON.parse(api.ReplaceAllText("Текст", "Рассказ", '{"dryRun":true}'));
                check(planned.matched === 1 && planned.replaceable === 1 && planned.canApply &&
                      planned.replaced === 0 && api.GetXML() === previousSearchXml, "dry run");
                var invalidGroup = JSON.parse(api.ReplaceAllText("Т(екст)", "$2", '{"dryRun":true,"regex":true}'));
                check(!invalidGroup.canApply && invalidGroup.skipped === 1 &&
                      invalidGroup.diagnostics[0].code === "invalid-capture" && api.GetXML() === previousSearchXml,
                      "invalid group preflight " + JSON.stringify(invalidGroup));
                var invalidRegex = JSON.parse(api.ReplaceAllText("(", "", '{"dryRun":true,"regex":true}'));
                var zero = JSON.parse(api.ReplaceText("(?=Текст)", "", '{"dryRun":true,"regex":true}'));
                var formatting = JSON.parse(api.ReplaceText("Т(екст)", "\\S$1\\Q", '{"dryRun":true,"regex":true}'));
                check(!invalidRegex.canApply && invalidRegex.diagnostics[0].code === "invalid-regex" &&
                      zero.canApply && zero.replaceable === 0 && zero.diagnostics[0].code === "zero-length-no-op" &&
                      formatting.canApply && formatting.replaceable === 1 && api.GetXML() === previousSearchXml &&
                      api.GetSelectionText() === previousSelection && api.CanUndo() === previousUndo &&
                      api.CanRedo() === previousRedo && api.IsDocumentModified() === previousDirty,
                      "regex preflight without changes " + JSON.stringify([invalidRegex, zero, formatting]));
                var replaced = JSON.parse(api.ReplaceAllText("Т(екст)", "Другой $1", '{"regex":true}'));
                check(replaced.replaced === 1 && api.GetXML().indexOf("Другой екст") >= 0 &&
                      JSON.parse(api.CountMatches("Текст")).count === 0 &&
                      api.CanUndo() && api.Undo() && api.GetXML() === previousSearchXml &&
                      JSON.parse(api.CountMatches("Текст")).count === 1, "native replacement, search cache and single undo");
                check(api.SetBookMetadata('{"title":"Временное","authors":[{"nickname":"Первый"},{"nickname":"Второй"}],"isbn":"1234"}') &&
                      JSON.parse(api.GetBookMetadata()).metadata.authors.length === 2 &&
                      JSON.parse(api.GetBookMetadata()).metadata.isbn === "1234" &&
                      api.Undo() && JSON.parse(api.GetBookMetadata()).metadata.title === "Книга 1", "metadata patch and undo");
                var art = api.AddBinaryFromFile(file("cover.png"), "art.png", "image/png");
                var artHash = api.GetBinaryHash(art);
                check(api.SetCoverImage(art) && JSON.parse(api.GetCoverImage()).covers[0].id === art &&
                      JSON.parse(api.GetBinaryInfo(art)).referenceCount === 1, "cover assignment and reference count");
                var other = api.AddBinaryFromFile(file("cover.png"), "other.png", "image/png");
                check(JSON.parse(api.FindDuplicateBinaries()).groups[0].ids.length === 2 &&
                      api.SetCoverImage(other) && JSON.parse(api.GetCoverImage()).covers.length === 2,
                      "byte-identical group and second cover");
                check(api.RenameBinary(art, "new.png") && api.GetBinaryHash("new.png") === artHash &&
                      JSON.parse(api.GetCoverImage()).covers[0].id === "new.png" && api.Undo() &&
                      JSON.parse(api.GetCoverImage()).covers[0].id === art && api.Redo() &&
                      api.RemoveCoverImage("new.png") && JSON.parse(api.GetCoverImage()).covers[0].id === other &&
                      api.GetBinaryHash("new.png") === artHash, "rename with cover reference, undo and remove cover");
                for (var edit = 0; edit < 6; ++edit) check(api.Undo(), "binary undo " + edit);
                check(!api.IsDocumentModified(), "binary edits undo to savepoint");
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
                var scripts = JSON.parse(api.ListScripts('{"type":"document"}')).scripts;
                var childId = "";
                for (var s = 0; s < scripts.length; ++s) {
                    if (scripts[s].path === file("child-outer.js")) childId = scripts[s].id;
                }
                check(childId && JSON.parse(api.GetScriptInfo(childId)).script.path === file("child-outer.js"), "script catalog");
                var managed = JSON.parse(api.RunDocumentScriptEx(childId, '{"arguments":{"step":1}}'));
                check(managed.status === "ok" && managed.result.step === 1 && managed.documentChanged === false, "nested batch result");
                managed = JSON.parse(api.RunDocumentScriptEx(childId));
                check(managed.status === "ok" && typeof managed.result.step === "undefined" &&
                      api.IsBatchMode() && api.GetScriptArguments() === '{}', "batch context isolation");
                managed = JSON.parse(api.RunDocumentScriptEx(file("child-messages.js"), '{"collectMessages":true}'));
                check(managed.status === "ok" && managed.messages.length === 2 &&
                      managed.messages[0] === "First\nстрока" && managed.messages[1] === "Last",
                      "collected messages and restoration after nested error " + JSON.stringify(managed));
                check(JSON.parse(api.RunDocumentScriptEx(file("child-messages.js"),
                      '{"interactive":false,"collectMessages":true}')).status === "error", "conflicting interaction options");
                check(JSON.parse(api.RunDocumentScriptEx(file("child-error.js"))).status === "error" &&
                      JSON.parse(api.RunDocumentScriptEx(file("child-error.js"), '{"interactive":false}')).status === "needs-interaction",
                      "batch failure and interaction");
                var safeId = "", interactiveId = "";
                for (s = 0; s < scripts.length; ++s) {
                    if (scripts[s].path === file("child-safe.js")) safeId = scripts[s].id;
                    if (scripts[s].path === file("child-interactive.js")) interactiveId = scripts[s].id;
                }
                var unattended = '{"interactive":false}';
                check(safeId && JSON.parse(api.GetScriptInfo(safeId)).script.batchCompatibility === "safe" &&
                      interactiveId && JSON.parse(api.GetScriptInfo(interactiveId)).script.batchCompatibility === "interactive" &&
                      JSON.parse(api.RunDocumentScriptEx(interactiveId, unattended)).status === "needs-interaction", "card batch compatibility");
                managed = JSON.parse(api.RunDocumentScriptEx(safeId, unattended));
                check(managed.status === "ok" && managed.result === 42 && managed.documentChanged === false,
                      "checked batch script " + JSON.stringify(managed));
                managed = JSON.parse(api.RunDocumentScriptEx(file("child-dialog.js"), unattended));
                check(managed.status === "needs-interaction" && managed.errors[0].message.indexOf("ShowMessage") >= 0,
                      "blocked native dialog " + JSON.stringify(managed));
                var beforeDialog = api.GetXML();
                managed = JSON.parse(api.RunDocumentScriptEx(file("child-prompt.js"), unattended));
                check(managed.status === "needs-interaction" && managed.errors[0].message.indexOf("prompt") >= 0 &&
                      managed.documentChanged && !api.FileExists(file("dialog-result.fb2")) && api.SetXML(beforeDialog),
                      "blocked MSHTML dialog after partial edit " + JSON.stringify(managed));
                check(api.WriteTextFileEx(file("child-safe.js"), 'function Run() {}', true, "utf-8") &&
                      JSON.parse(api.GetScriptInfo(safeId)).script.batchCompatibility === "unknown" &&
                      JSON.parse(api.RunDocumentScriptEx(safeId, unattended)).status === "needs-interaction", "changed batch revision");
                check(api.SetCurrentViewMode("description") && api.GetCurrentViewMode() === "description" &&
                      api.SetCurrentViewMode("source") && JSON.parse(api.GetDocumentInfo()).viewMode === "source" &&
                      api.GoToSourcePosition(2, 1),
                      "view API");
                var beforeUndo = api.GetXML(), candidate = beforeUndo.replace("Готово 1", "Проверка истории");
                check(candidate !== beforeUndo && api.SetXML(candidate) && api.CanUndo() && api.Undo() && api.GetXML() === beforeUndo &&
                      api.CanRedo() && api.Redo() && api.GetXML().indexOf("Проверка истории") >= 0 && api.Undo() &&
                      api.SetCurrentViewMode("design"), "editor undo and redo");
            }
            check(api.ValidateDocument() && api.SaveDocumentCopy(file("done" + i + ".fb2")), "save copy " + i);
            check(api.CloseCurrentDocument("discard") && !api.IsDocumentOpen() && window.document === null, "close " + i);
            check(api.ValidateXML(api.ReadTextFile(file("done" + i + ".fb2"), i === 1 ? "windows-1251" : "utf-8")), "standalone XML " + i);
            ++counter;
        }
        check(counter === 10 && oldDocument !== window.document, "loop state");
        var encodings = [
            ["utf-8", "Ё € 漢"], ["utf-16", "Ё € 漢"], ["windows-1251", "Ё"],
            ["windows-1252", "€"], ["iso-8859-1", "é"], ["iso-8859-2", "Ł"],
            ["iso-8859-5", "Ж"], ["iso-8859-15", "€"], ["koi8-r", "Я"]
        ];
        for (var n = 0; n < encodings.length; ++n) {
            var encodingName = encodings[n][0];
            var sample = encodings[n][1];
            var encodedPath = file(encodingName + ".fb2");
            check(api.OpenDocument(file("encoding.fb2")), "encoding source " + encodingName);
            var snapshot = api.GetXMLDocument();
            title(snapshot).text = sample;
            check(api.SetXMLDocument(snapshot), "apply sample in " + encodingName);
            check(api.SetDocumentEncoding(encodingName.toUpperCase()) &&
                  api.GetDocumentEncoding().toLowerCase() === encodingName, "select " + encodingName);
            check(api.SaveDocumentAs(encodedPath), "save in " + encodingName);
            check(api.OpenDocument(encodedPath) && api.ValidateDocument() &&
                  api.GetDocumentEncoding().toLowerCase() === encodingName && title(api.GetXMLDocument()).text === sample &&
                  api.GetXML().indexOf("AQIDBA==") >= 0, "round trip in " + encodingName);
        }
        check(api.OpenDocument(file("single.zip")) && api.ValidateDocument(), "single archive");
        var location = JSON.parse(api.GetDocumentLocation());
        check(location.storagePath === file("single.zip") && location.container === "zip" &&
              location.entryPath.indexOf(".fb2") >= 0, "archive location");
        check(!api.OpenDocument(file("multiple.zip")) && api.IsDocumentOpen() &&
            api.GetLastScriptingError().indexOf("archive-entry-required") >= 0, "ambiguous archive");
        check(api.CloseCurrentDocument(), "close archive");
        check(api.OpenDocument(file("metadata.fb2")), "open formatted metadata fixture");
        check(api.GetXMLDocument().selectSingleNode("//fb:annotation//fb:a/@xlink:href").text === "#test",
            "detached XML XPath namespaces");
        var metadata = JSON.parse(api.GetBookMetadata()).metadata;
        function checkMetadata(m) {
            check(m.series.length === 5 && m.seriesTree.length === 2 &&
                  m.seriesTree[0].children[0].number === "3" && m.seriesTree[0].children[0].language === "ru" &&
                  m.seriesTree[0].children[0].children[0].name === "Трилогия" &&
                  m.seriesTree[1].source === "publish-info" && m.seriesTree[1].children[0].number === "5" &&
                  /<emphasis>курсив<\/emphasis>/.test(m.annotationXml) &&
                  /<strong>жирный<\/strong>/.test(m.annotationXml) &&
                  /empty-line/.test(m.annotationXml) && m.annotationXml.indexOf("#picture.png") >= 0 &&
                  m.annotationXml.indexOf("Рисунок") >= 0 && m.annotationXml.indexOf("#test") >= 0,
                  "formatted metadata " + JSON.stringify(m));
        }
        checkMetadata(metadata);
        var beforeMetadata = api.GetXML(), canUndoMetadata = api.CanUndo();
        check(api.SetBookMetadata(JSON.stringify(metadata)) && api.GetXML() === beforeMetadata &&
              !api.IsDocumentModified() && api.CanUndo() === canUndoMetadata, "metadata read-write no-op");
        check(api.SetBookMetadata('{"title":"Новый заголовок"}'), "partial metadata edit");
        var patchedMetadata = JSON.parse(api.GetBookMetadata()).metadata;
        checkMetadata(patchedMetadata);
        check(patchedMetadata.title === "Новый заголовок" && api.GetXML().indexOf("Сохранить") >= 0 &&
              api.GetXML().indexOf("<city>Город</city>") >= 0 && api.Undo(), "preserve unrelated metadata");
        metadata.seriesTree[0].children[0].number = "4";
        metadata.annotationXml = metadata.annotationXml.replace("курсив", "новый курсив");
        check(api.SetBookMetadata(JSON.stringify(metadata)), "write nested series and structured annotation");
        patchedMetadata = JSON.parse(api.GetBookMetadata()).metadata;
        check(patchedMetadata.seriesTree[0].children[0].number === "4" && patchedMetadata.series.length === 5 &&
              patchedMetadata.annotationXml.indexOf("новый курсив") >= 0 && api.ValidateDocument() &&
              api.CloseCurrentDocument("discard"), "structured metadata validation");
        check(api.OpenDocument(file("structure.fb2")) && api.SetCurrentViewMode("source") &&
              api.SetXML(api.ReadTextFile(file("structure.fb2"))), "open structural fixture without visual placeholders");
        var originalStructure = api.GetXML(), notePlan = JSON.parse(api.RenumberNotes('{"dryRun":true}'));
        var noteUsage = JSON.parse(api.GetNotes('{"scope":"notes","includeText":true,"includeReferences":true}'));
        check(noteUsage.notes.length === 1 && noteUsage.notes[0].type === "note" && !noteUsage.notes[0].unreferenced &&
              noteUsage.notes[0].referenceCount === 1 && noteUsage.notes[0].references[0].href === "#note-a" &&
              noteUsage.notes[0].text.indexOf("Сноска") >= 0 && !noteUsage.diagnostics.length &&
              api.GetXML() === originalStructure, "note usage " + JSON.stringify(noteUsage));
        check(api.SetXML(originalStructure.replace("#two", "#missing\" type=\"note")),
              "install fixture with missing note");
        var invalidNotes = JSON.parse(api.GetNotes()).diagnostics;
        check(invalidNotes.length === 1 && invalidNotes[0].code === "missing-note" &&
              invalidNotes[0].id === "missing" && api.SetXML(originalStructure), "missing note diagnostics");
        check(notePlan.numbered === 1 && api.GetXML() === originalStructure &&
              JSON.parse(api.RenumberNotes()).numbered === 1 && api.GetXML().indexOf("[1]") >= 0, "renumber notes");
        check(api.GenerateUniqueElementId("one") !== "one" && api.RenameElementId("two", "renamed") &&
              api.GetXML().indexOf("#renamed") >= 0, "rename ID and links");
        var emptyPlan = JSON.parse(api.NormalizeDocumentStructure('{"dryRun":true}'));
        check(emptyPlan.emptySections === 1 && JSON.parse(api.NormalizeDocumentStructure()).emptySections === 1,
              "normalize empty section " + JSON.stringify(emptyPlan));
        check(api.MergeSections("one", "renamed") && api.GetXML().indexOf("#one") >= 0 &&
              api.GetXML().indexOf("Конец") >= 0 && api.ValidateDocument(), "merge and validate");
        check(api.CloseCurrentDocument("discard"), "close structural fixture");
        check(api.OpenDocument(file("notes-diagnostics.fb2")), "open notes diagnostics");
        var allNotes = JSON.parse(api.GetNotes('{"includeReferences":true}'));
        var comments = JSON.parse(api.GetNotes('{"scope":"comments"}'));
        check(allNotes.notes.length === 3 && allNotes.notes[0].referenceCount === 2 && allNotes.notes[0].references.length === 2 &&
              comments.notes.length === 2 && comments.notes[0].type === "comment" &&
              comments.notes[0].referenceCount === 1 && comments.notes[1].unreferenced &&
              !api.IsDocumentModified(), "repeated references and comments " + JSON.stringify(allNotes));
        window.document.getElementById("two").setAttribute("id", "note-a");
        var duplicates = JSON.parse(api.GetNotes());
        check(duplicates.diagnostics.length === 2 && duplicates.diagnostics[0].code === "ambiguous-note-reference" &&
              duplicates.diagnostics[0].candidateCount === 2 && duplicates.notes[0].referenceCount === 0 &&
              api.CloseCurrentDocument("discard"), "ambiguous references " + JSON.stringify(duplicates));
        check(api.OpenDocument(file("structure.fb2")), "open notes for bundled batch scripts");
        var crossPattern = "Начало[\\s\\S]*?Конец|Сноска";
        var beforeCross = api.GetXML(), crossOptions = '{"regex":true,"dryRun":true}';
        var crossPlan = JSON.parse(api.ReplaceAllText(crossPattern, "замена", crossOptions));
        var rejected = false;
        try { rejected = !api.ReplaceAllText(crossPattern, "замена", '{"regex":true}'); }
        catch (refused) { rejected = true; }
        check(crossPlan.count === 2 && crossPlan.replaceable === 1 && !crossPlan.canApply &&
              crossPlan.diagnostics[0].code === "cross-paragraph" && rejected && api.GetXML() === beforeCross &&
              !api.IsDocumentModified(), "atomic cross-paragraph refusal " + JSON.stringify(crossPlan));
        var paragraphBreak = JSON.parse(api.ReplaceAllText("\\n", "_", '{"regex":true,"dryRun":true,"maxResults":1}'));
        check(paragraphBreak.matched === 1 && !paragraphBreak.canApply &&
              paragraphBreak.diagnostics[0].code === "cross-paragraph" &&
              paragraphBreak.diagnostics[1].code === "max-results", "synthetic paragraph separator " + JSON.stringify(paragraphBreak));
        var notesDir = api.CombinePath(runtime, "Scripts\\02_Примечания");
        var numbering = api.CombinePath(notesDir, "07_Перенумеровать примечания.js");
        var punctuating = api.CombinePath(notesDir, "42_Расставить точки в конце абзацев примечаний и комментариев.js");
        var interactiveNote = api.CombinePath(notesDir, "45_Уменьшить номера сносок в ссылках на 1.js");
        check(JSON.parse(api.RunDocumentScriptEx(numbering, '{"interactive":false}')).status === "needs-interaction" &&
              JSON.parse(api.RunDocumentScriptEx(interactiveNote, '{"interactive":false}')).status === "needs-interaction",
              "bundled conditional and interactive refusals");
        var numbered = JSON.parse(api.RunDocumentScriptEx(numbering, '{"interactive":false,"arguments":{"renumberNotes":true}}'));
        check(numbered.status === "ok" && numbered.result.numbered === 1 && api.GetXML().indexOf("[1]") >= 0,
              "bundled renumber " + JSON.stringify(numbered));
        var punctuated = JSON.parse(api.RunDocumentScriptEx(punctuating, '{"interactive":false,"arguments":{"punctuateNotes":true}}'));
        check(punctuated.status === "ok" && punctuated.result.notes === 1 && api.GetXML().indexOf("Сноска.") >= 0 &&
              api.CloseCurrentDocument("discard"), "bundled punctuation " + JSON.stringify(punctuated));
        var importer = JSON.parse(api.GetImportFormats()).formats.join(",");
        var exporter = JSON.parse(api.GetExportFormats()).formats.join(",");
        check(importer.indexOf("fb3") >= 0 && importer.indexOf("epub") >= 0 &&
              exporter.indexOf("fb3") >= 0 && exporter.indexOf("epub") >= 0, "converter discovery");
        var fb3 = file("conversion.fb3"), epub = file("conversion.epub");
        var originalHash = api.GetFileHash(file("convert.fb2"));
        check(api.ConvertFile(file("convert.fb2"), fb3) && api.ConvertFile(fb3, file("roundtrip.fb2")) &&
              !api.ConvertFile(file("convert.fb2"), fb3) && api.GetFileHash(file("convert.fb2")) === originalHash &&
              !api.IsDocumentOpen(), "detached FB3 converter");
        check(api.ImportDocument(fb3) && api.IsDocumentOpen() && api.IsDocumentModified() &&
              api.ExportDocument(epub) && api.IsDocumentModified() && api.CloseCurrentDocument("discard") &&
              api.ImportDocument(epub) && api.ValidateDocument() && api.CloseCurrentDocument("discard"), "editor import and EPUB roundtrip");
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
    $source.Replace('@@ROOT@@', $quotedRoot).Replace('@@RUNTIME@@', (ConvertTo-Json -Compress -InputObject $iso.Root)).
        Replace('@@CROSS@@', (ConvertTo-Json -Compress -InputObject $crossVolume)) |
        Set-Content -LiteralPath $script -Encoding utf8
    $env:FBE_NEXT_TEST_MODE = '1'
    $env:FBE_NEXT_TEST_SCENARIO = 'document-automation-runtime'
    $env:FBE_NEXT_TEST_AUTOMATION_SCRIPT = $script
    $env:FBE_NEXT_TEST_SETTINGS_DIRECTORY = Join-Path $iso.DataPath 'Settings'
    $env:FBE_NEXT_TRACE = '1'
    $report = Join-Path $iso.Root 'native-result.txt'
    $process = Start-AutomationTestProcess -ProcessArguments @('--portable', '-b', $report)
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
    $env:FBE_NEXT_TEST_AUTOMATION_SCRIPT = Join-Path $root 'classic.js'
    $report = Join-Path $iso.Root 'classic-native-result.txt'
    $process = Start-AutomationTestProcess -ProcessArguments @('--portable', '-b', $report)
    $code = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario 'classic-document-automation' -Report $report -TimeoutSeconds 75
    $classicReport = Join-Path $root 'classic-result.txt'
    $details = if (Test-Path -LiteralPath $classicReport) { Get-Content -Raw -LiteralPath $classicReport } else { 'missing script result' }
    if ($code -ne 0 -or $details -ne 'PASS' -or (Get-Content -Raw -LiteralPath $report) -notmatch 'result=PASS') {
        throw "Classic automation failed (exit=$code): $details"
    }
    [xml]$classicCopy = Get-Content -Raw -LiteralPath (Join-Path $root 'classic-copy.fb2')
    [xml]$classicOutput = Get-Content -Raw -LiteralPath (Join-Path $root 'classic-out.fb2')
    if ($classicCopy.FictionBook.body.section.p -cne 'Edited by classic child' -or
        $classicOutput.FictionBook.description.'title-info'.'book-title' -cne 'Changed classic title' -or
        (Get-Content -Raw -LiteralPath (Join-Path $root 'classic-b.fb2')) -notmatch 'Текст книги') {
        throw 'Classic save, copy or source file contents are incorrect'
    }
    if ($TaKirScript -or $TaKirBook) {
        if (!$HiddenDesktop -or !$TaKirScript -or !$TaKirBook) {
            throw 'Pass both TaKir inputs and -HiddenDesktop.'
        }
        $takirRoot = Join-Path $iso.Root 'takir'
        $booksDir = (New-Item -ItemType Directory -Path (Join-Path $takirRoot 'books') -Force).FullName
        $takirOriginal = Join-Path $booksDir 'incoming.fb2'
        Copy-Item -LiteralPath $TaKirBook -Destination $takirOriginal
        $takirOriginalHash = (Get-FileHash -LiteralPath $takirOriginal -Algorithm SHA256).Hash
        $classicA | Set-Content -LiteralPath (Join-Path $booksDir 'sample.fb2') -Encoding utf8
        'function Run() { MsgBox("TaKir child marker"); }' |
            Set-Content -LiteralPath (Join-Path $root 'takir-child.js') -Encoding utf8
        $takirSource = Get-Content -Raw -LiteralPath $TaKirScript -Encoding utf8
        if ($takirSource -notmatch 'var _scriptVersion = "2\.5"' -or
            $takirSource -notmatch 'var _cleanupScripts = \[' -or
            $takirSource -notmatch 'if \(_runCleanup == 1 && scriptsDir == ""\)') {
            throw 'The acceptance contour expects the TaKir 2.5 controller.'
        }
        # Use the sender's batch logic with sandbox paths and a deterministic child script.
        $takirSource = $takirSource -replace '(?m)^var _rootDir = .*;',
            ('var _rootDir = ' + (ConvertTo-Json -Compress -InputObject $takirRoot).Replace('$', '$$') + ';')
        $takirSource = $takirSource.Replace('var _addDate = 1;', 'var _addDate = 0;').
            Replace('var _showStatistics = 1;', 'var _showStatistics = 0;').
            Replace('if (_runCleanup == 1 && scriptsDir == "")',
                'scriptsDir = api.GetCurrentScriptDirectory(); if (_runCleanup == 1 && scriptsDir == "")')
        $takirSource = $takirSource -replace '(?ms)^var _cleanupScripts = \[.*?^\];',
            'var _cleanupScripts = ["takir-child.js"];'
        $takirSource += @'

var runTaKir = Run;
Run = function () {
    MsgBox = function () {};
    runTaKir();
    window.external.ExitApplication();
};
'@
        Write-ReviewedBatchScript 'takir.js' $takirSource 'unknown' 'classic-286'
        $env:FBE_NEXT_TEST_AUTOMATION_SCRIPT = Join-Path $root 'takir.js'
        $report = Join-Path $iso.Root 'takir-native-result.txt'
        $process = Start-AutomationTestProcess -ProcessArguments @('--portable', '-b', $report)
        $code = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario 'takir-2.5' -Report $report -TimeoutSeconds 75
        $takirLog = Get-ChildItem -LiteralPath $takirRoot -Filter '*.txt' -File | Select-Object -First 1
        $details = if ($takirLog) { Get-Content -Raw -LiteralPath $takirLog.FullName } else { 'missing TaKir report' }
        if ($code -ne 0 -or $details -notmatch 'Обработано копий: 2' -or
            $details -notmatch 'Сообщений от скриптов: 2' -or $details -notmatch 'Ошибок: 0' -or
            (Get-FileHash -LiteralPath $takirOriginal -Algorithm SHA256).Hash -ne $takirOriginalHash) {
            throw "TaKir automation failed (exit=$code): $details"
        }
        foreach ($name in 'incoming_DONE.fb2', 'sample_DONE.fb2') {
            $copy = [Xml.XmlDocument]::new()
            $copy.Load((Join-Path $booksDir $name))
            if ($copy.DocumentElement.LocalName -ne 'FictionBook') { throw "Invalid TaKir output: $name" }
        }
        Write-Host 'PASS: TaKir 2.5 controller, two books, two collected messages and original SHA-256'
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
        $process = Start-AutomationTestProcess -ProcessArguments @('--portable', '-b', $report, $sourceBook)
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
            $process = Start-AutomationTestProcess -ProcessArguments @('--portable', '-b', $report, $phaseBook)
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
    $process = Start-AutomationTestProcess -ProcessArguments @('--portable', '-b', $report)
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
        $process = Start-AutomationTestProcess -ProcessArguments @('--portable', '-b', $report)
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

    $probeName = '06 guard.fb2'
    $probeBook = Join-Path $input $probeName
    [IO.File]::WriteAllText($probeBook, $fixture.Replace('@@TITLE@@', 'Batch guard'), [Text.UTF8Encoding]::new($false))
    $probeHash = (Get-FileHash -LiteralPath $probeBook).Hash
    $configured = $example.Replace('"D:\\Пакетная обработка"', (ConvertTo-Json -Compress -InputObject $exampleRoot))
    function Invoke-BatchExampleProbe([string]$name, [string]$configuredExample) {
        $controller = Join-Path $root "example-$name.batch.js"
        $env:FBE_NEXT_TEST_AUTOMATION_SCRIPT = $controller
        $report = Join-Path $iso.Root "$name-native-result.txt"
        [IO.File]::WriteAllText($controller, $configuredExample, [Text.UTF8Encoding]::new($true))
        $previousReports = @(Get-ChildItem -LiteralPath $exampleRoot -Filter '*.txt' | Select-Object -ExpandProperty FullName)
        $process = Start-AutomationTestProcess -ProcessArguments @('--portable', '-b', $report)
        $code = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario $name -Report $report -TimeoutSeconds 75
        $logs = @(Get-ChildItem -LiteralPath $exampleRoot -Filter '*.txt' | Where-Object FullName -NotIn $previousReports)
        if ($logs.Count -ne 1 -or $code -notin 0,1) { throw "Batch probe $name produced no report (exit=$code)" }
        if (!(Test-Path -LiteralPath $probeBook) -or (Get-FileHash -LiteralPath $probeBook).Hash -cne $probeHash -or
            (Test-Path -LiteralPath (Join-Path $destination '06 guard_DONE.fb2'))) {
            throw "Batch probe $name changed the original or published a partial result"
        }
        Get-Content -LiteralPath $logs[0].FullName -Raw -Encoding utf8
    }
    $same = $configured.Replace('var output = api.CombinePath(root, "Готовое");', 'var output = input;')
    if ((Invoke-BatchExampleProbe 'same' $same) -notmatch '(?s)Найдено: 0.*Каталоги .* физически совпадают') {
        throw 'Same-directory preflight failed'
    }
    $aliasPath = Join-Path $exampleRoot 'junction-probe'
    $null = New-Item -ItemType Junction -Path $aliasPath -Target $input
    try {
        $alias = $configured.Replace('"Готовое"', '"junction-probe"')
        if ((Invoke-BatchExampleProbe 'alias' $alias) -notmatch '(?s)Найдено: 0.*Каталоги .* физически совпадают') {
            throw 'Junction identity preflight failed'
        }
    } finally { [IO.Directory]::Delete($aliasPath, $false) }
    $nestedOutput = New-Item -ItemType Directory -Path (Join-Path $input 'nested-results')
    $null = New-Item -ItemType Junction -Path $aliasPath -Target $nestedOutput.FullName
    try {
        $nested = $configured.Replace('"Готовое"', '"junction-probe"').Replace('recursive = false;', 'recursive = true;')
        if ((Invoke-BatchExampleProbe 'recursive' $nested) -notmatch '(?s)Найдено: 0.*находится внутри каталога исходников') {
            throw 'Recursive output preflight failed'
        }
    } finally { [IO.Directory]::Delete($aliasPath, $false) }
    Write-ReviewedBatchScript 'child-batch-failure.js' 'function Run() { throw new Error("reviewed batch failure"); }' 'safe'
    $steps = ConvertTo-Json -Compress -InputObject @(@{ id = Join-Path $root 'child-batch-failure.js' })
    $failing = $configured.Replace('var userScripts = [];', "var userScripts = $steps;")
    if ((Invoke-BatchExampleProbe 'child-failure' $failing) -notmatch 'child-batch-failure\.js: error .*reviewed batch failure') {
        throw 'Batch child failure was not diagnosed'
    }
    if ((Invoke-BatchExampleProbe 'cancel' $failing) -notmatch 'child-batch-failure\.js: cancelled') {
        throw 'Batch cancellation was not diagnosed'
    }

    $env:FBE_NEXT_TEST_AUTOMATION_SCRIPT = Join-Path $root 'api-dialogs.batch.js'
    @'
function Run() {
    var api = window.external;
    function check(ok, phase) { if (!ok) throw new Error(phase + " | " + api.GetLastScriptingError()); }
    try {
        var fields = [
            {id:"title",label:"Title",type:"text","default":"Книга",required:true},
            {id:"count",label:"Count",type:"number",min:1,max:10,"default":3},
            {id:"enabled",label:"Enabled",type:"checkbox","default":true},
            {id:"mode",label:"Mode",type:"select",items:["a","b"],"default":"b"},
            {id:"choices",label:"Choices",type:"multiselect",items:["a","b"],"default":["a","b"]},
            {id:"variant",label:"Variant",type:"radio",items:["a","b"],"default":"b"},
            {type:"group",label:"Other fields"},
            {id:"notes",type:"multiline",label:"Notes","default":"Line 1\r\nLine 2"},
            {id:"folder",type:"folder",label:"Folder","default":@@ROOT@@},
            {id:"file",type:"file",label:"File","default":api.CombinePath(@@ROOT@@,"convert.fb2")},
            {type:"label",label:"Information"}
        ];
        var form = JSON.parse(api.ShowForm(JSON.stringify({title:"Scripting form probe",fields:fields})));
        check(form.status === "ok" && form.values.count === 7 && form.values.enabled &&
              form.values.title === "Книга" && form.values.mode === "b" && form.values.variant === "b" &&
              form.values.choices.join(",") === "a,b" && form.values.notes.indexOf("Line 2") >= 0 &&
              form.values.file.indexOf("convert.fb2") >= 0, "form validation and values");
        check(JSON.parse(api.ShowForm(JSON.stringify({title:"Scripting form cancel",fields:fields}))).status === "cancelled",
              "cancel");
        var table = JSON.parse(api.ShowTable('{"title":"Scripting table probe","columns":["File","Errors"],"rows":[["z",0],["a",1]]}'));
        check(table.status === "ok" && table.selectedRows[0] === 1, "table sort and stable selected index");
        check(JSON.parse(api.ShowTextReport("Scripting report probe","Line 1\r\nLine 2")).status === "ok",
              "text report");
        var preview = JSON.parse(api.ShowPreview("header\nold title\nsame\nold text\nend",
            "header\nnew title\nsame\nnew text\nend",'{"title":"Scripting preview probe"}'));
        check(preview.status === "ok" && preview.added === 2 && preview.removed === 2 &&
              preview.unchanged === 3 && !preview.simplified && !preview.truncated, "diff preview " + JSON.stringify(preview));
        var manyLines = new Array(262145).join("\n");
        var limitedPreview = JSON.parse(api.ShowPreview(manyLines, manyLines,
            '{"title":"Scripting preview limit","collapseUnchanged":true}'));
        check(limitedPreview.status === "ok" && limitedPreview.unchanged === 262145 &&
              limitedPreview.truncated && !limitedPreview.simplified, "bounded preview export " + JSON.stringify(limitedPreview));
        check(api.ExitApplication(), "exit");
        api.WriteTextFile(api.CombinePath(@@ROOT@@,"api-dialogs-result.txt"), "PASS");
    } catch (error) {
        api.WriteTextFile(api.CombinePath(@@ROOT@@,"api-dialogs-result.txt"), String(error.message || error));
    }
}
'@.Replace('@@ROOT@@', $quotedRoot) | Set-Content -LiteralPath $env:FBE_NEXT_TEST_AUTOMATION_SCRIPT -Encoding utf8
    $report = Join-Path $iso.Root 'api-dialogs-native-result.txt'
    $process = Start-AutomationTestProcess -ProcessArguments @('--portable', '-b', $report)
    $code = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario 'document-automation-dialogs' -Report $report -TimeoutSeconds 75
    $dialogResult = Get-Content -Raw -LiteralPath (Join-Path $root 'api-dialogs-result.txt')
    if ($code -ne 0 -or $dialogResult -cne 'PASS') { throw "Scripting dialogs failed: $dialogResult" }

    $paragraphCount = 10000
    $paragraphs = '<p>needle Example body paragraph for the native and JScript search benchmark.</p>' * $paragraphCount
    $large = $convert.Replace('<p>Текст книги</p>', $paragraphs)
    $large | Set-Content -LiteralPath (Join-Path $root 'search-scale.fb2') -Encoding utf8
    $env:FBE_NEXT_TEST_AUTOMATION_SCRIPT = Join-Path $root 'search-scale.batch.js'
    @'
function Run() {
    var api = window.external, root = @@ROOT@@;
    function local(name) { return api.CombinePath(root, name); }
    function check(ok, phase) { if (!ok) throw new Error(phase + " | " + api.GetLastScriptingError()); }
    function nativeCount() { return JSON.parse(api.CountMatches("needle", '{"caseSensitive":true}')).count; }
    function jscriptCount() {
        var list = window.document.getElementById("fbw_body").getElementsByTagName("P");
        var size = list.length, count = 0;
        for (var index = 0; index < size; ++index) {
            var value = String(list.item(index).innerText);
            for (var at = value.indexOf("needle"); at >= 0; at = value.indexOf("needle", at + 6)) ++count;
        }
        return count;
    }
    try {
        check(api.OpenDocument(local("search-scale.fb2")), "open large fixture");
        var first = new Date();
        check(nativeCount() === @@COUNT@@, "cold native match count");
        var coldNative = new Date() - first;
        first = new Date();
        check(jscriptCount() === @@COUNT@@, "cold JScript match count");
        var coldJs = new Date() - first;
        var nativeMs = [], jsMs = [];
        for (var i = 0; i < 3; ++i) {
            var start = new Date();
            for (var pass = 0; pass < 10; ++pass) check(nativeCount() === @@COUNT@@, "native match count");
            nativeMs.push((new Date() - start) / 10);
            start = new Date();
            check(jscriptCount() === @@COUNT@@, "JScript match count");
            jsMs.push(new Date() - start);
        }
        check(!api.IsDocumentModified() && api.NewDocument() && api.ExitApplication(), "preserve large fixture");
        api.WriteTextFile(local("search-scale-result.txt"), JSON.stringify({
            matches:@@COUNT@@, coldNativeMs:coldNative, coldJscriptMs:coldJs, nativeMs:nativeMs, jscriptMs:jsMs
        }));
    } catch (error) {
        api.WriteTextFile(local("search-scale-result.txt"), String(error.message || error));
    }
}
'@.Replace('@@ROOT@@', $quotedRoot).Replace('@@COUNT@@', [string]$paragraphCount) |
        Set-Content -LiteralPath $env:FBE_NEXT_TEST_AUTOMATION_SCRIPT -Encoding utf8
    $report = Join-Path $iso.Root 'search-scale-native-result.txt'
    $process = Start-AutomationTestProcess -ProcessArguments @('--portable', '-b', $report)
    $code = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario 'document-automation-search-scale' -Report $report -TimeoutSeconds 75
    $scale = Get-Content -Raw -LiteralPath (Join-Path $root 'search-scale-result.txt')
    if ($code -ne 0) { throw "Search comparison failed: $scale" }
    Write-Host "SEARCH SCALE: $scale"
    $passed = $true
    Write-Host 'PASS: 10 books, synchronous MSHTML replacement, XML DOM, atomic failure, dirty-state, Windows-1251, deferred exit, batch report and original SHA-256'
} finally {
    if ($desktop) { $desktop.Dispose() }
    foreach ($name in $variables) { [Environment]::SetEnvironmentVariable($name, $previous[$name]) }
    if ($cycle -and (Test-Path -LiteralPath $cycle)) { [IO.Directory]::Delete($cycle, $false) }
    if ($crossVolume -and (Test-Path -LiteralPath $crossVolume)) {
        [IO.File]::Delete((Join-Path $crossVolume 'cross.txt'))
        [IO.Directory]::Delete($crossVolume, $false)
    }
    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
}
