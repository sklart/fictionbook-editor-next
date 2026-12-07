[CmdletBinding()]
param(
    [string]$FbeExe = (Join-Path $PSScriptRoot '../../out/Release/FBE.exe'),
    [switch]$Baseline
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$iso = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'reopen-stabilization' -AbandonedRuntimeSweepDone
$passed = $false
$desktop = $null
try {
    if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
        Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
    }
    $desktop = [FbeHiddenWindowsDesktop]::new()
    $root = Join-Path $iso.Root 'batch'
    $null = New-IsolatedFbeSettingsSeed -Isolation $iso -StartupScriptsDirectory $root
    New-Item -ItemType Directory -Path (Join-Path $root 'dest') | Out-Null
    $book = @'
<?xml version="1.0" encoding="utf-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0">
<description><title-info><genre>prose</genre><author><nickname>Test</nickname></author>
<book-title>Fixture</book-title><lang>en</lang></title-info>
<document-info><author><nickname>Test</nickname></author><date>2026</date><id>reopen-probe</id><version>1.0</version></document-info></description>
<body><section id="test"><p>ORIGINAL</p></section></body></FictionBook>
'@
    $book | Set-Content -LiteralPath (Join-Path $root 'original.fb2') -Encoding utf8
    if (!$Baseline) {
        $canonical = Join-Path $root 'canonical.fb2'
        $book | Set-Content -LiteralPath $canonical -Encoding utf8
        New-Item -ItemType HardLink -Path (Join-Path $root 'alias.fb2') -Target $canonical | Out-Null
    }
    $book.Replace('<book-title>Fixture</book-title><lang>en</lang>', '<lang>en</lang><book-title>Fixture</book-title>') |
        Set-Content -LiteralPath (Join-Path $root 'bad.fb2') -Encoding utf8
    @'
<!DOCTYPE html><html><head><title>Classic modal probe</title>
<script type="text/javascript">window.onload = function() {
    window.returnValue = "CLASSIC-HTML-MARKER";
    window.close();
};</script></head><body>CLASSIC-HTML-MARKER</body></html>
'@ | Set-Content -LiteralPath (Join-Path $iso.Root 'HTML/classic-probe.htm') -Encoding utf8
    @'
function Run() {
    var api = window.external;
    var root = api.GetCurrentScriptDirectory();
    function local(name) { return api.CombinePath(root, name); }
    function check(ok, phase) { if (!ok) throw new Error(phase + " | " + api.GetLastScriptingError()); }
    var results = [], validations = ["normal", "strict", "repair"];
    var modes = @@MODES@@;
    for (var v = 0; v < validations.length; v++) {
        for (var m = 0; m < modes.length; m++) {
            var validation = validations[v], mode = modes[m], label = validation + "/" + mode[0] + "/" + mode[1];
            try {
                var name = "probe-" + v + "-" + m + ".fb2", file = local(name);
                var original = api.ReadTextFile(local("original.fb2")), edited = "EDITED-" + v + "-" + m;
                check(api.WriteTextFile(file, original), "fixture");
                check(api.OpenDocument(file, "discard"), "initial opening");
                check(api.SetXML(api.GetXML().replace("ORIGINAL", edited)) && api.IsDocumentModified(), "prepare edit");
                var path = m === 1 && !@@BASELINE@@ ? "batch\\" + name.toUpperCase() : file.toUpperCase();
                var opened = api.OpenDocument(path, mode[0], validation);
                var current = api.GetXML(), disk = api.ReadTextFile(file), dirty = api.IsDocumentModified();
                var reject = mode[0] === "abort" || mode[1] === "cancel";
                var save = mode[0] === "save" || mode[1] === "yes";
                check(opened === !reject && dirty === reject, "open/dirty outcome " + opened + "/" + dirty);
                check(current.indexOf(reject || save ? edited : "ORIGINAL") >= 0, "book content after transition");
                check(disk.indexOf(save ? edited : "ORIGINAL") >= 0, "disk content");
                results.push(label + " PASS");
            } catch (error) {
                results.push(label + " FAIL " + String(error.description || error.message || error));
            }
        }
    }
    if (!@@BASELINE@@) {
        try {
            var canonical = local("canonical.fb2");
            check(api.OpenDocument(canonical, "discard") &&
                api.SetXML(api.GetXML().replace("ORIGINAL", "ALIAS-SAVE")), "hard-link fixture");
            check(api.OpenDocument(local("alias.fb2"), "save", "strict") && !api.IsDocumentModified() &&
                String(api.GetXML()).indexOf("ALIAS-SAVE") >= 0 &&
                api.ReadTextFile(canonical).indexOf("ALIAS-SAVE") >= 0, "hard-link reopen loads the saved book");
            results.push("strict/hard-link/save PASS");
        } catch (error) { results.push("strict/hard-link/save FAIL " + error.message); }
        try {
            var bad = local("repair-conflict.fb2");
            check(api.WriteTextFile(bad, api.ReadTextFile(local("bad.fb2"))), "bad fixture");
            check(api.OpenDocument(bad, "discard", "normal"), "open bad fixture");
            check(api.SetXML(api.ReadTextFile(local("original.fb2")).replace("ORIGINAL", "UNSAVED-CONFLICT")), "edit bad fixture");
            check(!api.OpenDocument(bad.toUpperCase(), "save", "repair") && api.IsDocumentModified() &&
                api.GetXML().indexOf("UNSAVED-CONFLICT") >= 0 && api.ReadTextFile(bad).indexOf("UNSAVED-CONFLICT") < 0,
                "safe repair conflict");
            results.push("repair/conflict PASS");
        } catch (error) { results.push("repair/conflict FAIL " + error.message); }
    }
    api.WriteTextFile(local("reopen.txt"), results.join("\n"));
    api.NewDocument("discard");
    api.ExitApplication();
}
'@.Replace('@@BASELINE@@', ([bool]$Baseline).ToString().ToLowerInvariant()).
        Replace('@@MODES@@', $(if ($Baseline) { '[["abort",""],["save",""],["discard",""]]' } else {
            '[["abort",""],["save",""],["discard",""],["prompt","yes"],["prompt","no"],["prompt","cancel"]]'
        })) | Set-Content -LiteralPath (Join-Path $root 'reopen.batch.js') -Encoding utf8

    'function Run() { try { window.external.BeginUndoUnit(document, "Child"); } catch (e) { throw new Error("Child begin: " + (e.description || e.message)); } throw new Error("owned child failure"); }' |
        Set-Content -LiteralPath (Join-Path $root 'undo-child.js') -Encoding utf8
    $classic = @'
function Run() {
    var api = window.external, fso = new ActiveXObject("Scripting.FileSystemObject");
    var root = api.GetCurrentScriptDirectory(), results = [];
    function local(name) { return api.CombinePath(root, name); }
    function check(ok, phase) { if (!ok) throw new Error(phase + " | " + api.GetLastScriptingError()); }
    try {
        var cwd = fso.GetAbsolutePathName(".");
        function sameCwd() { return fso.GetAbsolutePathName(".").toLowerCase() === cwd.toLowerCase(); }
        api.OpenDocument("batch\\original.fb2");
        check(sameCwd(), "OpenDocument changed cwd");
        api.SaveDocumentCopy("batch\\classic-copy.fb2");
        check(sameCwd() && fso.FileExists(local("classic-copy.fb2")), "SaveDocumentCopy relative path");
        api.SaveDocumentAs("batch\\dest\\classic-saved.fb2");
        check(sameCwd() && fso.FileExists(local("dest\\classic-saved.fb2")), "SaveDocumentAs changed cwd");
        api.SaveDocument();
        check(sameCwd(), "SaveDocument changed cwd");
        api.CloseDocument();
        check(sameCwd(), "CloseDocument changed cwd");
        api.NewDocument();
        check(sameCwd(), "NewDocument changed cwd");
        results.push("classic working directory PASS");
    } catch (error) { results.push("classic working directory FAIL " + String(error.description || error.message)); }
    try {
        api.OpenDocument(local("original.fb2"));
        var refused = false;
        try { api.EndUndoUnit(document); } catch (e) { refused = true; }
        check(refused, "EndUndoUnit accepted without an owning context");
        api.BeginUndoUnit(document, "Controller edit");
        document.getElementById("test").firstChild.innerText = "CONTROLLER-EDIT";
        refused = false;
        try { api.OpenDocument(local("original.fb2")); } catch (e) { refused = true; }
        check(refused && String(api.GetXML()).indexOf("CONTROLLER-EDIT") >= 0, "document switch with live Undo unit");
        api.EndUndoUnit(document);
        check(document.execCommand("Undo") && String(api.GetXML()).indexOf("ORIGINAL") >= 0, "actual Undo");
        var child = api.RunDocumentScriptEx(local("undo-child.js"));
        check(JSON.parse(child).status === "error" && child.indexOf("owned child failure") >= 0,
            "exception after child-owned Undo: " + child);
        api.BeginUndoUnit(document, "After child failure");
        api.EndUndoUnit(document);
        results.push("classic Undo PASS");
    } catch (error) { results.push("classic Undo FAIL " + String(error.description || error.message)); }
    try {
        check(window.showModalDialog("HTML/classic-probe.htm", "", "") === "CLASSIC-HTML-MARKER",
            "classic controller HTML return value");
        results.push("classic controller HTML PASS");
    } catch (error) { results.push("classic controller HTML FAIL " + String(error.description || error.message)); }
    api.WriteTextFile(local("classic.txt"), results.join("\n"));
    api.NewDocument("discard");
    api.ExitApplication();
}
'@
    $utf8 = [Text.UTF8Encoding]::new($false)
    $hasher = [Security.Cryptography.SHA256]::Create()
    try { $revision = [BitConverter]::ToString($hasher.ComputeHash($utf8.GetBytes($classic))).Replace('-', '').ToLowerInvariant() }
    finally { $hasher.Dispose() }
    $card = [ordered]@{
        schema = 1; title = 'Classic stabilization'; version = '1.0'; summary = 'Runtime test'; description = 'Runtime test'
        scope = 'book'; modifiesDocument = $true; requiresSelection = $false; usage = @(); warnings = @()
        authors = @(@{ name = 'Runtime test'; role = 'author' }); dependencies = @(); dependenciesComplete = $true
        executionMode = 'classic-286'
        sourceRevision = @{ algorithm = 'sha256-exclude-fbe-card-v1'; sha256 = $revision; reviewStatus = 'reviewed' }
    }
    $block = "/*<FBE-SCRIPT-CARD version=""1"">" + [Environment]::NewLine + ($card | ConvertTo-Json -Compress -Depth 6) +
        [Environment]::NewLine + "</FBE-SCRIPT-CARD>*/" + [Environment]::NewLine
    [IO.File]::WriteAllText((Join-Path $root 'classic.js'), $block + $classic, $utf8)
    foreach ($case in @(@{ Script = 'reopen.batch.js'; Result = 'reopen.txt' }, @{ Script = 'classic.js'; Result = 'classic.txt' })) {
        $report = Join-Path $iso.Root ($case.Result + '.native')
        $options = @{
            FBE_NEXT_TEST_MODE = '1'; FBE_NEXT_TEST_SCENARIO = 'document-automation-runtime'
            FBE_NEXT_TEST_AUTOMATION_SCRIPT = Join-Path $root $case.Script
        }
        $process = $desktop.Start($iso.Exe, $iso.Root, @('--portable', '-b', $report), $options)
        $code = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario $case.Script -Report $report -TimeoutSeconds 125
        $result = Get-Content -Raw -LiteralPath (Join-Path $root $case.Result)
        Write-Host $result
        if (!$Baseline -and ($code -ne 0 -or $result -match '(?m) FAIL ')) { throw "$($case.Script) stabilization failed." }
    }
    $passed = $true
} finally {
    if ($desktop) { $desktop.Dispose() }
    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
}
