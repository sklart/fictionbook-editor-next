[CmdletBinding()]
param(
    [string]$FbeExe = (Join-Path $PSScriptRoot '../../out/Release/FBE.exe'),
    [ValidateSet('portable', 'installed')][string]$Mode = 'portable'
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
    Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
}
$runtime = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'classic-modeless'
$desktop = $null
$passed = $false
try {
    $scripts = Join-Path $runtime.Root 'probe-scripts'
    $settings = New-IsolatedFbeSettingsSeed -Isolation $runtime -StartupScriptsDirectory $scripts
    $dialog = @"
<!doctype html>
<title>Classic controller test</title>
<script>
window.setTimeout(function () {
    var controller = window.dialogArguments.window;
    try { if (!controller.ProcessBooks()) return; }
    catch (problem) { controller.RecordFailure("ProcessBooks dispatch", problem); return; }
    window.setTimeout(function () {
        try { controller.CreateReport(); }
        catch (problem) { controller.RecordFailure("CreateReport", problem); }
        window.close();
    }, 100);
}, 300);
</script>
"@
    $source = @"
var step = 0, base, cwd;
function check(value, label) { if (!value) throw new Error(label); }
function Run() {
    var api = window.external;
    base = api.GetCurrentScriptDirectory();
    try {
        cwd = new ActiveXObject("Scripting.FileSystemObject").GetAbsolutePathName(".");
        window.showModelessDialog("HTML/classic-controller-test.htm", { window: window }, "dialogWidth:300px;dialogHeight:180px");
        step = 1;
    } catch (problem) {
        api.WriteTextFile(api.CombinePath(base, "run-error.txt"), String(problem.description || problem.message || problem));
        throw problem;
    }
}
function ProcessBooks() {
    try { ProcessBooksCore(); return true; }
    catch (problem) { RecordFailure(bookPhase, problem); return false; }
}
var bookPhase;
function ProcessBooksCore() {
    bookPhase = "callback context after Run";
    var api = window.external;
    check(step === 1 && api.IsBatchMode() && api.GetCurrentScriptDirectory() === base, "callback context after Run");
    var messages = [], original = MsgBox;
    MsgBox = function (message) { messages.push(message); };
    try {
        for (var i = 0; i < 2; ++i) {
            bookPhase = "edit and close book " + i;
            var book = api.CombinePath(base, "book-" + i + ".fb2");
            api.OpenDocument(book);
            check(api.GetDocumentFilePath() === book, "synchronous open");
            var childFailed = false;
            try { apiRunCmd("failing-child.js"); } catch (problem) {
                childFailed = String(problem.description || problem.message).indexOf("intentional child error") >= 0;
            }
            check(childFailed, "propagated child error");
            check(apiRunCmd("editing-child.js"), "child after exception");
            check(api.IsDocumentModified(), "child edit is dirty");
            var refused = false;
            try { api.CloseDocument(); } catch (problem) { refused = true; }
            check(refused && api.GetDocumentFilePath() === book, "keep dirty book");
            api.SaveDocument();
            api.SaveDocumentAs(api.CombinePath(base, "processed-" + i + ".fb2"));
            bookPhase = "close saved book " + i;
            api.CloseDocument();
            bookPhase = "check clean Untitled after book " + i;
            check(api.GetDocumentFilePath() === "" && !api.IsDocumentModified(), "clean Untitled after close");
        }
    } finally { MsgBox = original; }
    bookPhase = "child messages in order";
    check(messages.join(";") === "before failure;edited;before failure;edited", "child messages in order");
    bookPhase = "preserve process cwd";
    check(new ActiveXObject("Scripting.FileSystemObject").GetAbsolutePathName(".") === cwd, "preserve process cwd");
    step = 2;
}
function RecordFailure(phase, problem) {
    var api = window.external;
    var reason = problem && (problem.description || problem.message || problem.number);
    api.WriteTextFile(api.CombinePath(base, "callback-error.txt"), phase + ": " + (reason || "no error details"));
}
function CreateReport() {
    var api = window.external;
    check(step === 2 && api.GetCurrentScriptDirectory() === base, "second callback and persistent state");
    var target = api.CombinePath(base, "callback-report.fb2");
    var restart = new ActiveXObject("Scripting.FileSystemObject").FileExists(target);
    if (restart) target = api.CombinePath(base, "callback-report-restart.fb2");
    var phase = "GetXMLDocument";
    try {
        var xml = api.GetXMLDocument();
        xml.selectSingleNode("//fb:book-title").text = "Report from callback";
        phase = "SetXMLDocument";
        api.SetXMLDocument(xml);
        check(api.IsDocumentModified(), "write report in Untitled");
        phase = "SaveDocumentAs report";
        api.SaveDocumentAs(target);
        phase = "CloseDocument report";
        api.CloseDocument();
        check(api.WriteTextFile(api.CombinePath(base, "callback-result.txt"), "PASS"), "write completion marker");
    } catch (problem) {
        RecordFailure(phase, problem);
    }
}
"@
    $utf8 = [Text.UTF8Encoding]::new($false)
    function Write-ClassicModelessController([string]$Path, [string]$Source) {
        $hash = [Security.Cryptography.SHA256]::Create()
        try { $revision = [BitConverter]::ToString($hash.ComputeHash($utf8.GetBytes($Source))).Replace('-', '').ToLowerInvariant() }
        finally { $hash.Dispose() }
        $card = [ordered]@{
            schema = 1; title = 'Classic modeless test'; version = '1.0'; summary = 'Classic controller'
            description = 'Classic controller'; scope = 'book'; modifiesDocument = $true; requiresSelection = $false
            usage = @(); warnings = @(); authors = @(@{ name = 'Runtime test'; role = 'author' })
            dependencies = @(); dependenciesComplete = $true; batchCompatibility = 'unknown'; executionMode = 'classic-286'
            sourceRevision = @{ algorithm = 'sha256-exclude-fbe-card-v1'; sha256 = $revision; reviewStatus = 'reviewed' }
        }
        $header = '/*<FBE-SCRIPT-CARD version="1">' + [Environment]::NewLine + ($card | ConvertTo-Json -Compress -Depth 6) +
            [Environment]::NewLine + '</FBE-SCRIPT-CARD>*/' + [Environment]::NewLine
        [IO.File]::WriteAllText($Path, $header + $Source, $utf8)
    }
    $controller = Join-Path $scripts 'classic-controller-test.js'
    Write-ClassicModelessController $controller $source
    [IO.File]::WriteAllText((Join-Path $runtime.Root 'HTML/classic-controller-test.htm'), $dialog, $utf8)
    'function Run() { MsgBox("before failure"); throw new Error("intentional child error"); }' |
        Set-Content -LiteralPath (Join-Path $scripts 'failing-child.js') -Encoding utf8
    'function Run() { window.external.BeginUndoUnit(document, "child edit"); var p = document.getElementById("test").firstChild; p.innerText = p.innerText === "Edited by callback" ? "Edited again by callback" : "Edited by callback"; MsgBox("edited"); }' |
        Set-Content -LiteralPath (Join-Path $scripts 'editing-child.js') -Encoding utf8
    $fixture = @"
<?xml version="1.0" encoding="utf-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0">
<description><title-info><genre>prose</genre><author><nickname>Test</nickname></author>
<book-title>Book {0}</book-title><lang>en</lang></title-info>
<document-info><author><nickname>Test</nickname></author><date>2026</date><id>modeless-{0}</id><version>1.0</version></document-info></description>
<body><section id="test"><p>Book {0}</p></section></body></FictionBook>
"@
    foreach ($index in 0, 1) {
        [IO.File]::WriteAllText((Join-Path $scripts "book-$index.fb2"), ($fixture -f $index), $utf8)
    }
    $options = @{
        FBE_NEXT_TEST_MODE = '1'
        FBE_NEXT_TRACE = '1'
        FBE_NEXT_TEST_SCENARIO = 'classic-modeless-runtime'
        FBE_NEXT_TEST_AUTOMATION_SCRIPT = $controller
        FBE_NEXT_TEST_MODELESS_CHECK_RESTART = '1'
        FBE_NEXT_TEST_SETTINGS_DIRECTORY = Split-Path $settings
    }
    $desktop = [FbeHiddenWindowsDesktop]::new()
    $report = Join-Path $runtime.Root 'native-result.txt'
    $process = $desktop.Start($runtime.Exe, $runtime.Root, [string[]]@("--$Mode", '-b', $report), $options)
    $code = Wait-IsolatedFbeProcess -Process $process -Isolation $runtime -Scenario "classic-modeless-$Mode" -Report $report -TimeoutSeconds 60
    $details = if (Test-Path -LiteralPath $report) { Get-Content -Raw -LiteralPath $report } else { 'Missing native report' }
    if ($code -ne 0 -or $details -notmatch 'result=PASS') {
        foreach ($name in 'run-error.txt', 'callback-error.txt') {
            $diagnostic = Join-Path $scripts $name
            if (Test-Path -LiteralPath $diagnostic) { $details += Get-Content -Raw -LiteralPath $diagnostic }
        }
        throw "Classic modeless runtime failed ($code). $details"
    }
    foreach ($index in 0, 1) {
        [xml]$result = Get-Content -Raw -LiteralPath (Join-Path $scripts "processed-$index.fb2")
        if ($result.FictionBook.body.section.p -cne 'Edited again by callback') { throw "Book $index was not saved" }
    }
    foreach ($name in 'callback-report.fb2', 'callback-report-restart.fb2') {
        [xml]$summary = Get-Content -Raw -LiteralPath (Join-Path $scripts $name)
        if ($summary.FictionBook.description.'title-info'.'book-title' -cne 'Report from callback') { throw "Incorrect callback report: $name" }
    }
    Write-Output "Classic modeless callbacks and document changes passed ($Mode)."

    $lifecycleDialog = @"
<!doctype html>
<title>Classic controller lifecycle test</title>
<script>
window.setInterval(function () {
    var args = window.dialogArguments;
    try { args.window.RecordPulse(args.slot); } catch (problem) {}
}, 150);
</script>
"@
    $lifecycleSource = @"
function Run() {
    var offset = window.external.GetCurrentScriptName() === "classic-controller-peer.js" ? 2 : 0;
    window.showModelessDialog("HTML/classic-controller-lifecycle.htm", { window: window, slot: offset + 1 }, "dialogWidth:300px;dialogHeight:180px");
    window.showModelessDialog("HTML/classic-controller-lifecycle.htm", { window: window, slot: offset + 2 }, "dialogWidth:300px;dialogHeight:180px");
}
function RecordPulse(slot) {
    var api = window.external;
    var file = api.CombinePath(api.GetCurrentScriptDirectory(), "pulse-" + slot + ".txt");
    api.WriteTextFile(file, String(slot));
}
function GetBridge() { return window; }
function GetExternalBridge() { return window.external; }
function GetDocumentBridge() { return document; }
"@
    $lifecycle = Join-Path $scripts 'classic-controller-lifecycle.js'
    Write-ClassicModelessController $lifecycle $lifecycleSource
    Write-ClassicModelessController (Join-Path $scripts 'classic-controller-peer.js') $lifecycleSource
    [IO.File]::WriteAllText((Join-Path $runtime.Root 'HTML/classic-controller-lifecycle.htm'), $lifecycleDialog, $utf8)
    $options.FBE_NEXT_TEST_SCENARIO = 'classic-modeless-lifecycle'
    $options.FBE_NEXT_TEST_AUTOMATION_SCRIPT = $lifecycle
    $report = Join-Path $runtime.Root 'lifecycle-result.txt'
    $process = $desktop.Start($runtime.Exe, $runtime.Root, [string[]]@("--$Mode", '-b', $report), $options)
    $code = Wait-IsolatedFbeProcess -Process $process -Isolation $runtime -Scenario "classic-modeless-lifecycle-$Mode" -Report $report -TimeoutSeconds 60
    $details = if (Test-Path -LiteralPath $report) { Get-Content -Raw -LiteralPath $report } else { 'Missing lifecycle report' }
    if ($code -ne 0 -or $details -notmatch 'result=PASS') { throw "Classic modeless lifecycle failed ($code). $details" }
    Write-Output ($details.TrimEnd())
    $passed = $true
    Write-Output "Classic modeless lifecycle passed ($Mode)."
} finally {
    if ($desktop) { $desktop.Dispose() }
    Complete-IsolatedFbeRuntime -Isolation $runtime -Passed $passed
}
