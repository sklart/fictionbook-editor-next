[CmdletBinding()]
param([string]$FbeExe = (Join-Path $PSScriptRoot '../../out/Release/FBE.exe'))

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$repo = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$iso = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'pvs-js-mshtml' -AbandonedRuntimeSweepDone
$variables = @('FBE_NEXT_TEST_MODE', 'FBE_NEXT_TEST_SCENARIO', 'FBE_NEXT_TEST_AUTOMATION_SCRIPT', 'FBE_NEXT_TEST_SETTINGS_DIRECTORY')
$previous = @{}
foreach ($name in $variables) { $previous[$name] = [Environment]::GetEnvironmentVariable($name) }
$desktop = $null
$passed = $false
try {
    if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
        Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
    }
    $desktop = [FbeHiddenWindowsDesktop]::new()
    $fixture = Join-Path $iso.Root 'probe'
    $null = New-IsolatedFbeSettingsSeed -Isolation $iso -StartupScriptsDirectory $fixture
    @"
<?xml version="1.0" encoding="utf-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0">
<description><title-info><genre>prose</genre><author><nickname>Test</nickname></author>
<book-title>MSHTML JS fixture</book-title><lang>ru</lang></title-info>
<document-info><author><nickname>Test</nickname></author><date>2026</date><id>pvs-js-mshtml</id><version>1.0</version></document-info></description>
<body><section id="main"><p>Текст</p></section></body>
</FictionBook>
"@ | Set-Content -LiteralPath (Join-Path $fixture 'fixture.fb2') -Encoding utf8
    $path = Join-Path $repo 'runtime/Scripts/02_Примечания/07_Перенумеровать примечания.js'
    $focus = [regex]::Match([IO.File]::ReadAllText($path),
        'el2=el\.firstChild;\s*whileFlag=true;\s*while \(whileFlag\)[\s\S]*?GoTo\(el\.firstChild\);')
    if (!$focus.Success) { throw 'Не найден блок выбора позиции курсора.' }
    $subtitle = Join-Path $repo 'runtime/Scripts/13_Заголовки, подзаголовки, пустые строки/530_Удаление жирности и курсива в подзаголовках.js'
    Copy-Item -LiteralPath $subtitle -Destination (Join-Path $fixture 'subtitle.js')
    $probe = Join-Path $fixture 'probe.js'
    $code = @"
function Run() {
    var api = window.external;
    var dir = api.GetCurrentScriptDirectory();
    var report = api.CombinePath(dir, "script-result.txt");
    function check(ok, phase) { if (!ok) throw new Error(phase); }
    function target(el) {
        var el2, whileFlag, selected = null;
        function GoTo(element) { selected = element; }
        @@FOCUS@@
        return selected;
    }
    try {
        api.OpenDocument(api.CombinePath(dir, "fixture.fb2"));
        var el = document.createElement("DIV");
        var nested = el.appendChild(document.createElement("DIV"));
        nested.appendChild(document.createElement("P")).innerText = "Вложенный абзац";
        check(target(el) === nested, "nested first child");
        var direct = el.appendChild(document.createElement("P"));
        check(target(el) === direct, "direct paragraph");
        check(target(document.createElement("DIV")) === null, "empty section");

        var fixture = document.createElement("DIV");
        fixture.innerHTML = '<IMG id="pvsImage"><INPUT type="button" id="pvsSave">';
        document.body.appendChild(fixture);
        var image = document.getElementById("pvsImage");
        var save = document.getElementById("pvsSave");
        image.alt = "changed";
        save.setAttribute("onclick", "this.value = 'clicked';");
        image.outerHTML = image.outerHTML;
        save.outerHTML = save.outerHTML;
        var refreshedImage = document.getElementById("pvsImage");
        var refreshedSave = document.getElementById("pvsSave");
        refreshedSave.click();
        check(refreshedImage !== image && refreshedSave !== save, "outerHTML recreates DOM nodes");
        check(refreshedImage.alt === "changed" && refreshedSave.value === "clicked", "updated markup and handler");
        fixture.removeNode(true);
        var paragraph = document.getElementById("main").getElementsByTagName("P")[0];
        paragraph.className = "subtitle";
        paragraph.innerHTML = "<EM>Текст</EM>";
        check(api.ValidateDocument(), "valid FB2 before removing italic markup");
        api.SaveDocument();
        var before = api.GetXML();
        var oldMessage = MsgBox;
        MsgBox = function () {};
        try { check(apiRunCmd(api.CombinePath(dir, "subtitle.js")), "run subtitle script"); }
        finally { MsgBox = oldMessage; }
        var after = api.GetXML();
        check(after !== before && /<subtitle>Текст<\/subtitle>/.test(after), "subtitle markup removed");
        check(api.CanUndo(), "subtitle script has undo");
        api.Undo();
        check(api.GetXML() === before, "undo restores italic markup");
        api.Redo();
        check(api.GetXML() === after, "redo removes italic markup again");
        check(api.ValidateDocument(), "valid FB2 after redo");
        api.SaveDocument();
        api.CloseDocument();
        api.OpenDocument(api.CombinePath(dir, "fixture.fb2"));
        check(api.GetXML() === after && api.ValidateDocument(), "reopen updated FB2");
        api.CloseDocument();
        api.NewDocument();
        check(api.ExitApplication(), "queued exit with a clean unnamed document");
        api.WriteTextFile(report, "PASS");
    } catch (e) {
        api.WriteTextFile(report, e.description || e.message || String(e));
    }
}
"@
    $source = $code.Replace('@@FOCUS@@', $focus.Value)
    $utf8 = [Text.UTF8Encoding]::new($false)
    $sha = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($utf8.GetBytes($source))).ToLowerInvariant()
    $card = @{
        schema = 1; title = 'MSHTML regression'; version = '1.0'; summary = 'MSHTML regression'
        description = 'Checks caret destination and replacement of runtime nodes'; scope = 'Disposable book'
        authors = @(@{ name = 'sklart'; role = 'author' }); modifiesDocument = $true; requiresSelection = $false
        usage = @(); warnings = @(); dependencies = @(); dependenciesComplete = $true
        batchCompatibility = 'unknown'; executionMode = 'classic-286'
        sourceRevision = @{ algorithm = 'sha256-exclude-fbe-card-v1'; sha256 = $sha; reviewStatus = 'reviewed' }
    }
    $serialized = $card | ConvertTo-Json -Compress -Depth 6
    $header = "/*<FBE-SCRIPT-CARD version=`"1`">`r`n$serialized`r`n</FBE-SCRIPT-CARD>*/`r`n"
    [IO.File]::WriteAllText($probe, $header + $source, $utf8)
    $env:FBE_NEXT_TEST_MODE = '1'
    $env:FBE_NEXT_TEST_SCENARIO = 'document-automation-runtime'
    $env:FBE_NEXT_TEST_AUTOMATION_SCRIPT = $probe
    $env:FBE_NEXT_TEST_SETTINGS_DIRECTORY = Join-Path $iso.DataPath 'Settings'
    $native = Join-Path $iso.Root 'native-result.txt'
    $process = $desktop.Start($iso.Exe, $iso.Root, @('--portable', '-b', $native), $null)
    $exitCode = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario 'pvs-js-mshtml' -Report $native -TimeoutSeconds 45
    $result = Get-Content -Raw -LiteralPath (Join-Path $fixture 'script-result.txt')
    if ($exitCode -ne 0 -or $result -cne 'PASS' -or (Get-Content -Raw -LiteralPath $native) -notmatch 'result=PASS') {
        throw "Ошибка проверки MSHTML (код $exitCode). $result"
    }
    $passed = $true
    Write-Host 'PASS: позиции курсора, outerHTML, курсив подзаголовка, Undo/Redo и повторное открытие FB2.'
} finally {
    if ($desktop) { $desktop.Dispose() }
    foreach ($name in $variables) { [Environment]::SetEnvironmentVariable($name, $previous[$name]) }
    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
}
