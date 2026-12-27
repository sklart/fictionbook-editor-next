[CmdletBinding()]
param([string]$FbeExe = (Join-Path $PSScriptRoot '../../out/Release/FBE.exe'), [switch]$FinalAcceptance, [switch]$InteractiveAcceptance, [switch]$DescriptionAcceptance, [ValidateSet('all','stars','brackets')][string]$InteractiveSelection = 'all')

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
    function Get-CoreScript([string]$Folder, [string]$Pattern) {
        $scriptFolder = Join-Path (Join-Path $iso.Runtime 'Scripts') $Folder
        $matches = @(Get-ChildItem -LiteralPath $scriptFolder -Filter $Pattern -File)
        if ($matches.Count -ne 1) { throw "Не найден единственный скрипт $Folder/$Pattern" }
        return $matches[0].FullName
    }
    Copy-Item -LiteralPath (Get-CoreScript '13_Заголовки, подзаголовки, пустые строки' '530_*.js') -Destination (Join-Path $fixture 'subtitle.js')
    Copy-Item -LiteralPath (Get-CoreScript '19_Обработка форматирования' '58_*.js') -Destination (Join-Path $fixture 'mixed-formatting.js')
    $finalCode = ''
    $finalCall = ''
    if ($FinalAcceptance) {
        $base = Get-Content -LiteralPath (Join-Path $fixture 'fixture.fb2') -Encoding utf8 -Raw
        $oldBody = '<body><section id="main"><p>Текст</p></section></body>'
        $verseBody = '<body><section id="poem"><p>Две строки</p></section></body><body name="notes"><section id="n_1"><p>Текст первой сноски.</p></section><section id="n_2"><p>Текст второй сноски.</p></section></body>'
        $base.Replace($oldBody, $verseBody) | Set-Content -LiteralPath (Join-Path $fixture 'verse-original.fb2') -Encoding utf8
        $inlineRoot = '<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0">'
        $xlinkRoot = '<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:l="http://www.w3.org/1999/xlink">'
        $titleAbove = '<p>Бирюзовый маяк медленно гаснет у дальнего берега, волны несут полосы света.</p>'
        $titleMiddle = '<p>Старинная гавань просыпается под ветром и туманом, на причале звенят канаты.</p>'
        $titleBelow = '<p>Багряный закат освещает пустой горизонт, над морем проплывает одинокая лодка.</p>'
        $sourceBody = '<body><section id="main">' + $titleAbove +
            '<image l:href="#source-a.png"/><image l:href="#source-b.png"/>' + $titleMiddle +
            '<image l:href="#source-c.png"/><image l:href="#source-d.png"/><image l:href="#source-e.png"/>' + $titleBelow + '</section></body>'
        $targetBody = '<body><section id="main">' + $titleAbove + $titleMiddle + $titleBelow + '</section></body>'
        $image = 'iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+jRZsAAAAASUVORK5CYII='
        $sourceBinaries = (('a','b','c','d','e') | ForEach-Object { '<binary id="source-' + $_ + '.png" content-type="image/png">' + $image + '</binary>' }) -join ''
        $targetBinary = '<binary id="undefined" content-type="image/png">' + $image + '</binary>'
        $base.Replace($inlineRoot, $xlinkRoot).Replace($oldBody, $sourceBody + $sourceBinaries) |
            Set-Content -LiteralPath (Join-Path $fixture 'map-source.fb2') -Encoding utf8
        $base.Replace($inlineRoot, $xlinkRoot).Replace($oldBody, $targetBody + $targetBinary) |
            Set-Content -LiteralPath (Join-Path $fixture 'map-target.fb2') -Encoding utf8
        $scripts = @{}
        foreach ($entry in @(
            @{ Key = 'one'; Folder = '09_Стихи'; Pattern = '50_*.js' },
            @{ Key = 'many'; Folder = '09_Стихи'; Pattern = '55_*.js' },
            @{ Key = 'exportMap'; Folder = '05_Иллюстрации'; Pattern = '48_*.js' },
            @{ Key = 'applyMap'; Folder = '05_Иллюстрации'; Pattern = '49_*.js' },
            @{ Key = 'statistics'; Folder = '10_Статистика'; Pattern = '07_*.js' }
        )) {
            $scripts[$entry.Key] = Get-CoreScript $entry.Folder $entry.Pattern
        }
        $finalCode = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'fixtures/pvs-js-final-mshtml.cjs') -Encoding utf8 -Raw
        $finalCall = 'runFinalFixtures(api, dir, ' + ($scripts | ConvertTo-Json -Compress) + ', check);'
    }

    if ($InteractiveAcceptance) {
        foreach ($name in @('01-notes-comments.fb2', '02-brackets.fb2', '04-poem-stars.fb2', '06-description.fb2', '07-description.fb2')) {
            Copy-Item -LiteralPath (Join-Path $PSScriptRoot ('fixtures/pvs-js/' + $name)) -Destination (Join-Path $fixture $name)
        }
        $nested = Get-Content -LiteralPath (Join-Path $fixture '01-notes-comments.fb2') -Encoding utf8 -Raw
        $flat = $nested.Replace('<section id="nested-note">', '').Replace('<image l:href="#kept.png"/></section></section>', '<image l:href="#kept.png"/></section>')
        $flat = $flat.Replace('<p>Отдельная ссылка в конец вложенной секции<a l:href="#nested-note">перейти</a>.</p>', '')
        $flat | Set-Content -LiteralPath (Join-Path $fixture 'flat-notes-comments.fb2') -Encoding utf8
        $legacyScripts = @{}
        foreach ($entry in @(
            @{ Key = 'notes'; Folder = '02_Примечания'; Pattern = '07_*.js' },
            @{ Key = 'notesRemove'; Folder = '02_Примечания'; Pattern = '08_*.js' },
            @{ Key = 'notesExtended'; Folder = '02_Примечания'; Pattern = '09_*.js' },
            @{ Key = 'comments'; Folder = '03_Комментарии'; Pattern = '07_*.js' },
            @{ Key = 'commentsRemove'; Folder = '03_Комментарии'; Pattern = '08_*.js' },
            @{ Key = 'brackets'; Folder = '17_Перенос примечаний в скобки'; Pattern = '03_*.js' },
            @{ Key = 'stars'; Folder = '09_Стихи'; Pattern = '11_*.js' }
        )) {
            $legacyScripts[$entry.Key] = Get-CoreScript $entry.Folder $entry.Pattern
        }
        $finalCode += Get-Content -LiteralPath (Join-Path $PSScriptRoot 'fixtures/pvs-js-legacy-mshtml.cjs') -Encoding utf8 -Raw
        $finalCall += 'runLegacyFixtures(api, dir, ' + ($legacyScripts | ConvertTo-Json -Compress) + ', ' + ($InteractiveSelection | ConvertTo-Json -Compress) + ');'
    }

    if ($DescriptionAcceptance) {
        foreach ($name in @('06-description.fb2', '07-description.fb2')) {
            Copy-Item -LiteralPath (Join-Path $PSScriptRoot ('fixtures/pvs-js/' + $name)) -Destination (Join-Path $fixture $name)
        }
        $descScripts = @{}
        for ($i = 0; $i -lt 6; $i++) {
            $descScripts["descriptor$i"] = Get-CoreScript '22_Дескрипшен' ('0{0}_*.js' -f $i)
        }
        $finalCode += Get-Content -LiteralPath (Join-Path $PSScriptRoot 'fixtures/pvs-js-descriptor-mshtml.cjs') -Encoding utf8 -Raw
        $finalCall += 'runDescriptionFixtures(api, dir, ' + ($descScripts | ConvertTo-Json -Compress) + ');'
    }

    $probe = Join-Path $fixture 'probe.js'
    $code = @"
@@FINAL_CODE@@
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
        paragraph.innerHTML = "<EM>Курсив</EM>";
        var main = paragraph.parentNode;
        var boldSubtitle = main.appendChild(document.createElement("P"));
        boldSubtitle.className = "subtitle";
        boldSubtitle.innerHTML = "<STRONG>Жирный</STRONG>";
        var mixedSubtitle = main.appendChild(document.createElement("P"));
        mixedSubtitle.className = "subtitle";
        mixedSubtitle.innerHTML = "<EM><STRONG>Два начертания</STRONG></EM>";
        check(api.ValidateDocument(), "valid FB2 before removing subtitle markup");
        api.SaveDocument();
        var before = api.GetXML();
        var oldMessage = MsgBox;
        MsgBox = function () {};
        try { check(apiRunCmd(api.CombinePath(dir, "subtitle.js")), "run subtitle script"); }
        finally { MsgBox = oldMessage; }
        var after = api.GetXML();
        check(after !== before && /<subtitle>Курсив<\/subtitle>[\s\S]*<subtitle>Жирный<\/subtitle>[\s\S]*<subtitle>Два начертания<\/subtitle>/.test(after), "subtitle markup removed");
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

        main = document.getElementById("main");
        var formatted = main.appendChild(document.createElement("P"));
        formatted.innerHTML = "<STRONG>Первое <EM>второе</EM> третье</STRONG> и <EM>четвёртое <STRONG>пятое</STRONG> шестое</EM>.";
        api.SaveDocument();
        before = api.GetXML();
        var range = document.body.createTextRange();
        range.moveToElementText(formatted);
        range.moveStart("character", 2);
        range.collapse(true);
        range.select();
        check(apiRunCmd(api.CombinePath(dir, "mixed-formatting.js")), "run mixed formatting script");
        after = api.GetXML();
        check(after !== before, "combined formatting changed");
        check(/<p><strong>Первое <\/strong>второе<strong> третье<\/strong> и <emphasis>четвёртое <\/emphasis>пятое<emphasis> шестое<\/emphasis>\.<\/p>/.test(after), "text and individual font styles preserved");
        api.Undo();
        check(api.GetXML() === before, "undo restores mixed formatting");
        api.Redo();
        check(api.GetXML() === after && api.ValidateDocument(), "redo restores valid FB2 without combined formatting");
        api.SaveDocument();
        api.CloseDocument();
        api.OpenDocument(api.CombinePath(dir, "fixture.fb2"));
        check(api.GetXML() === after && api.ValidateDocument(), "reopen FB2 without combined formatting");
        api.CloseDocument();
        @@FINAL_CALL@@
        api.NewDocument();
        check(api.ExitApplication(), "queued exit with a clean unnamed document");
        api.WriteTextFile(report, "PASS");
    } catch (e) {
        api.WriteTextFile(report, e.description || e.message || String(e));
    }
}
"@
    $source = $code.Replace('@@FOCUS@@', $focus.Value).Replace('@@FINAL_CODE@@', $finalCode).Replace('@@FINAL_CALL@@', $finalCall)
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
    $exitCode = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario 'pvs-js-mshtml' -Report $native -TimeoutSeconds $(if ($FinalAcceptance -or $InteractiveAcceptance -or $DescriptionAcceptance) { 120 } else { 45 })
    $result = Get-Content -Raw -LiteralPath (Join-Path $fixture 'script-result.txt')
    if ($exitCode -ne 0 -or $result -cne 'PASS' -or (Get-Content -Raw -LiteralPath $native) -notmatch 'result=PASS') {
        throw "Ошибка проверки MSHTML (код $exitCode). $result"
    }
    if ($InteractiveAcceptance) {
        $legacyResult = @(Get-Content -LiteralPath (Join-Path $fixture 'legacy-result.txt') -Encoding utf8)
        $legacyResult | Write-Host
        $expectedLegacy = switch ($InteractiveSelection) {
            'stars' { 4 }
            'brackets' { 1 }
            default { 11 }
        }
        if ($legacyResult.Count -ne $expectedLegacy -or ($legacyResult -match ' FAIL ')) {
            throw 'Часть интерактивных сценариев требует проверки, см. legacy-result.txt.'
        }
    }
    if ($DescriptionAcceptance) {
        $descResult = @(Get-Content -LiteralPath (Join-Path $fixture 'descriptor-result.txt') -Encoding utf8)
        $descResult | Write-Host
        if ($descResult.Count -ne 12 -or ($descResult -match ' FAIL ')) {
            throw 'Часть шаблонов дескрипшена требует проверки, см. descriptor-result.txt.'
        }
    }
    $passed = $true
    if ($FinalAcceptance) { Write-Host 'PASS: реперная карта, стихи со сносками и общая статистика в MSHTML.' }
    Write-Host 'PASS: позиции курсора, outerHTML, оформление подзаголовков и абзацев, Undo/Redo и повторное открытие FB2.'
} finally {
    if ($desktop) { $desktop.Dispose() }
    foreach ($name in $variables) { [Environment]::SetEnvironmentVariable($name, $previous[$name]) }
    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
}
