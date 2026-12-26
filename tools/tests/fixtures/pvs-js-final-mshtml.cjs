// 14.12.2026 — sklart. PVS-Studio L3-031, L3-048.
// Встраивается в контроллер в test-pvs-js-mshtml.ps1 и выполняется в MSHTML.
function runFinalFixtures(api, dir, scripts, check) {
    var answer = true;
    var phase = "подготовка";
    var diagnostics = [];

    function rawText(node) {
        if (node.nodeType == 3) return node.nodeValue;
        var result = "";
        for (var i = 0; i < node.childNodes.length; i++) result += rawText(node.childNodes[i]);
        return result;
    }

    function linkSignature(element) {
        var links = element.getElementsByTagName("A");
        var result = [];
        for (var i = 0; i < links.length; i++) {
            result.push(links[i].getAttribute("href", 2) + "|" + rawText(links[i]));
        }
        return result.join("\n");
    }

    function selectParagraph(paragraph) {
        var range = document.body.createTextRange();
        range.moveToElementText(paragraph);
        range.select();
    }

    function setFixture(filename) {
        api.OpenDocument(api.CombinePath(dir, filename));
    }

    function execute(key) {
        var code = api.ReadTextFile(scripts[key]);
        check(code && code.indexOf("function Run") >= 0, "исходник " + key);
        var run = new Function("window", "document", "MsgBox", "AskYesNo", "confirm", code + "\nRun();");
        diagnostics = [];
        run(window, document, function (message) { diagnostics.push(message); }, function () { return answer; }, function () { return answer; });
    }

    function verse(key, value, label, cancel) {
        phase = label + " / открыть";
        new ActiveXObject("Scripting.FileSystemObject").CopyFile(
            api.CombinePath(dir, "verse-original.fb2"), api.CombinePath(dir, "verse.fb2"), true);
        setFixture("verse.fb2");
        var section = document.getElementById("poem");
        var originalCount = section.getElementsByTagName("P").length;
        var p = section.getElementsByTagName("P")[0];
        p.innerHTML = value;
        api.SaveDocument();
        var original = api.GetXML();
        var originalText = rawText(p);
        var links = linkSignature(p);
        answer = !cancel;
        phase = label + " / выделить";
        selectParagraph(p);
        phase = label + " / выполнить";
        execute(key);
        phase = label + " / проверить";
        answer = true;
        section = document.getElementById("poem");
        if (cancel) {
            check(api.GetXML() === original && !api.IsDocumentModified(), label + " отмена");
        } else {
            var parts = section.getElementsByTagName("P");
            check(parts.length === originalCount + 1, label + " две строки, всего абзацев " + parts.length);
            check(rawText(parts[1]).replace(/^\s+/, "").indexOf("Светлая") === 0, label + " начало второй строки");
            check(rawText(parts[0]) + rawText(parts[1]) === originalText, label + " весь текст");
            check(linkSignature(section) === links, label + " ссылки и текст сносок");
            check(parts[1].getElementsByTagName("A").length === 0, label + " сноски остались до границы");
            if (value.indexOf("<EM>") === 0) {
                check(parts[0].getElementsByTagName("EM").length > 0 &&
                      parts[1].getElementsByTagName("EM").length > 0, label + " продолжение EM");
            }
            if (value.indexOf("<STRONG>") === 0) {
                check(parts[0].getElementsByTagName("STRONG").length > 0 &&
                      parts[1].getElementsByTagName("STRONG").length > 0, label + " продолжение STRONG");
            }
            check(api.ValidateDocument() && api.CanUndo(), label + " FB2, отмена доступна");
            var changed = api.GetXML();
            api.Undo();
            check(api.GetXML() === original, label + " Undo XML");
            api.Redo();
            check(api.GetXML() === changed, label + " Redo XML");
            api.SaveDocument();
            api.CloseDocument();
            setFixture("verse.fb2");
            check(api.ValidateDocument() &&
                  linkSignature(document.getElementById("poem")) === links, label + " повторное открытие");
        }
        api.CloseDocument();
    }

    try {
        var a = '<A class=note href="#n_1">[123]</A>';
        var b = '<A class=note href="#n_2">[2]</A>';
        var beginning = "Синяя птица летит";
        var second = " Светлая музыка звучит.";
        var cases = [
            [beginning + " &amp; тихо" + a + "." + second, "сущность amp"],
            [beginning + "&nbsp;тихо" + a + "." + second, "неразрывный пробел"],
            ["<EM>" + beginning + a + "." + second + "</EM>", "курсив"],
            ["<STRONG>" + beginning + a + "." + second + "</STRONG>", "жирность"],
            ["<EM><STRONG>" + beginning + a + "." + second + "</STRONG></EM>", "вложенное форматирование"],
            [beginning + a + " тихо" + b + "." + second, "две сноски"],
            [beginning + ". " + a + second.substring(1), "сноска на границе строки"],
            [beginning + "." + second, "без сносок"]
        ];
        for (var i = 0; i < cases.length; i++) {
            verse("one", cases[i][0], "один абзац / " + cases[i][1], false);
            verse("many", cases[i][0], "несколько абзацев / " + cases[i][1], false);
        }
        verse("many", beginning + a + "." + second, "несколько абзацев", true);

        phase = "два выбранных абзаца / подготовка";
        new ActiveXObject("Scripting.FileSystemObject").CopyFile(
            api.CombinePath(dir, "verse-original.fb2"), api.CombinePath(dir, "verse.fb2"), true);
        setFixture("verse.fb2");
        var block = document.getElementById("poem");
        var first = block.getElementsByTagName("P")[0];
        var secondParagraph = document.createElement("P");
        first.innerHTML = cases[0][0];
        secondParagraph.innerHTML = cases[4][0];
        block.insertBefore(secondParagraph, first.nextSibling);
        api.SaveDocument();
        var initialXml = api.GetXML();
        var originalLinks = linkSignature(block);
        var startRange = document.body.createTextRange();
        var endRange = document.body.createTextRange();
        startRange.moveToElementText(first);
        endRange.moveToElementText(secondParagraph);
        startRange.setEndPoint("EndToEnd", endRange);
        startRange.select();
        phase = "два выбранных абзаца / результат";
        execute("many");
        var nonempty = 0;
        var resulting = block.getElementsByTagName("P");
        for (var k = 0; k < resulting.length; k++) if (/[^\s\u00A0]/.test(rawText(resulting[k]))) nonempty++;
        check(nonempty === 4 && linkSignature(block) === originalLinks, "два абзаца дали четыре строки с прежними ссылками");
        check(api.ValidateDocument() && api.CanUndo(), "FB2 и Undo после разделения нескольких абзацев");
        api.Undo();
        check(api.GetXML() === initialXml, "Undo возвращает оба исходных абзаца");
        api.CloseDocument();

        phase = "экспорт карты";
        setFixture("map-source.fb2");
        var initial = api.GetXML();
        execute("exportMap");
        check(initial === api.GetXML(), "экспорт карты не изменяет книгу");
        var map = api.ReadTextFile(api.CombinePath(dir, "fb2_reper_map.txt"));
        check(map.indexOf("source-a.png") >= 0 && map.indexOf("source-b.png") >= 0 &&
              map.indexOf("source-c.png") >= 0 && map.indexOf("source-d.png") >= 0 &&
              map.indexOf("source-e.png") >= 0, "карта содержит все пять привязок");
        api.CloseDocument();

        var positions = null;
        for (var repeat = 0; repeat < 2; repeat++) {
            phase = "применение карты " + (repeat + 1);
            setFixture("map-target.fb2");
            var before = api.GetXML();
            execute("applyMap");
            var mapXml = api.GetXML();
            var markers = mapXml.match(/href="#undefined"/g) || [];
            check(markers.length === 5, "пять маркеров при применении карты");
            var anchorA = mapXml.indexOf("Бирюзовый маяк");
            var anchorB = mapXml.indexOf("Старинная гавань");
            var marker = mapXml.indexOf('href="#undefined"');
            var anchorC = mapXml.indexOf("Багряный закат");
            check(anchorA >= 0 && anchorA < marker && marker < anchorB && anchorB < anchorC, "маркер между реперами");
            check((mapXml.substring(anchorA, anchorB).match(/href="#undefined"/g) || []).length === 2, "два маркера между первыми реперами");
            check((mapXml.substring(anchorB, anchorC).match(/href="#undefined"/g) || []).length === 3, "три маркера между последними реперами");
            if (positions === null) positions = mapXml;
            else check(positions === mapXml, "повторное применение к чистой копии даёт тот же XML");
            api.Undo();
            check(before === api.GetXML(), "Undo после применения карты");
            api.CloseDocument();
        }
        phase = "общая статистика / выбор цитаты";
        setFixture("fixture.fb2");
        var statisticsBefore = api.GetXML();
        var statisticsSource = api.ReadTextFile(scripts.statistics);
        var statistics = new Function("window", "document", "MsgBox", "AskYesNo", statisticsSource + "\nRun();");
        var originalTan = Math.tan;
        var originalRandom = Math.random;
        var report = "";
        function captureStatistics(text) { report += String(text); return false; }
        try {
            Math.tan = function () { return 1e-10; };
            Math.random = function () { return 0.5; };
            statistics(window, document, captureStatistics, captureStatistics);
        } finally {
            Math.tan = originalTan;
            Math.random = originalRandom;
        }
        check(report.indexOf("Слов") >= 0, "общая статистика выдала отчёт");
        check(api.GetXML() === statisticsBefore && !api.IsDocumentModified(), "общая статистика оставила книгу без изменений");
        api.CloseDocument();
    } catch (error) {
        throw new Error(phase + ": " + (error.description || error.message || String(error)) + " | " + diagnostics.join(" | "));
    }
}
