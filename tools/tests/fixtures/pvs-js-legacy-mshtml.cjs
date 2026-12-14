// 14.12.2026 — sklart. Нативные сценарии перенумерации и диалогов для приёмки PVS-Studio.
function runLegacyFixtures(api, dir, scripts, selection) {
    var fso = new ActiveXObject("Scripting.FileSystemObject");
    var results = [];
    var messages = [];
    var work;
    var sequence = 0;

    function check(ok, phase) { if (!ok) throw new Error(phase); }

    function run(key, answer, minimum) {
        messages = [];
        var scriptPath = scripts[key];
        if (key == "notesRemove" || key == "commentsRemove" || key == "stars") {
            var code = api.ReadTextFile(scriptPath);
            check(code && code.indexOf("function Run") >= 0, "исходник " + key);
            var number = minimum === null ? "null" : '"' + minimum + '"';
            var source = "function Run(){function confirm(){return " + (answer ? "true" : "false") +
                ";} function AskYesNo(){return confirm();} function alert(){}" +
                "function prompt(q,initial){return q.indexOf('минимальное количество строк')>=0?" +
                number + ":initial;} return (function(){\n" + code + "\nreturn Run();})();}";
            scriptPath = api.CombinePath(dir, key + "-dialog-fixture.js");
            api.WriteTextFile(scriptPath, source, "utf-8");
        }
        var previousMessage = MsgBox;
        MsgBox = function (message) { messages.push(message); };
        try { check(apiRunCmd(scriptPath), "запуск " + key); }
        finally { MsgBox = previousMessage; }
    }

    function openCopy(name) {
        work = api.CombinePath(dir, "legacy-working-" + (++sequence) + ".fb2");
        fso.CopyFile(api.CombinePath(dir, name), work, true);
        api.OpenDocument(work);
    }

    function closeCopy() {
        if (api.IsDocumentModified()) api.SaveDocument();
        api.CloseDocument();
    }

    function verifyLinks() {
        var xml = api.GetXMLDocument();
        var hrefs = xml.selectNodes("//*[local-name()='a']/@*[local-name()='href']");
        for (var i = 0; i < hrefs.length; i++) {
            var href = hrefs.item(i).text;
            if (href.charAt(0) === "#") {
                check(xml.selectSingleNode("//*[@id='" + href.substr(1) + "']"), "цель ссылки " + href);
            }
        }
        check(api.ValidateDocument(), "FB2 соответствует XSD");
    }

    function verifyHistory(before, after) {
        check(api.CanUndo(), "Undo доступно");
        api.Undo();
        var undone = api.GetXML();
        if (undone !== before) {
            api.WriteTextFile(api.CombinePath(dir, "undo-expected.fb2"), before, "utf-8");
            api.WriteTextFile(api.CombinePath(dir, "undo-actual.fb2"), undone, "utf-8");
        }
        check(undone === before, "Undo возвращает прежний XML");
        api.Redo();
        check(api.GetXML() === after, "Redo возвращает результат");
    }

    function probe(label, source, checkResult) {
        messages = [];
        try {
            openCopy(source);
            var prior = api.GetXML();
            checkResult(prior);
            closeCopy();
            results.push(label + " PASS");
        } catch (error) {
            results.push(label + " FAIL " + (error.description || error.message || String(error)) +
                         " | " + messages.join(" | "));
            try { api.EndUndoUnit(document); } catch (ignored) {}
            try { closeCopy(); } catch (ignoredClose) {}
        }
        api.WriteTextFile(api.CombinePath(dir, "legacy-result.txt"), results.join("\n"));
    }

    function renumber(key, removes, isComment) {
        probe(key, "flat-notes-comments.fb2", function (before) {
            if (removes) {
                run(key, false, "3");
                check(api.GetXML() === before, "отказ от перенумерации");
            }
            run(key, true, "3");
            var after = api.GetXML();
            check(after !== before, "нумерация изменилась");
            var glyph = isComment ? "c_1" : "n_1";
            check(after.indexOf('id="' + glyph + '"') >= 0, "нумерованный идентификатор " + glyph);
            check(after.indexOf("Текст вложенной сноски.") >= 0 && after.indexOf('href="#kept.png"') >= 0,
                  "текст примечания и иллюстрация");
            var unused = isComment ? "Неиспользуемый комментарий." : "Неиспользуемое примечание.";
            check((after.indexOf(unused) >= 0) !== removes, "сохранение или удаление неиспользуемой цели");
            verifyLinks();
            verifyHistory(before, after);
            api.SaveDocument();
            api.CloseDocument();
            api.OpenDocument(work);
            verifyLinks();
        });
    }

    if (selection === "all") {
        probe("notes-nested", "01-notes-comments.fb2", function () {
            run("notes", true, "3");
            var after = api.GetXML();
            check(after.indexOf('id="nested-note"') >= 0 && after.indexOf('href="#nested-note"') >= 0 &&
                  after.indexOf('href="#kept.png"') >= 0 && after.indexOf("Текст вложенной сноски.") >= 0,
                  "отказ сохранил вложенный раздел, ссылки и иллюстрацию");
            check(messages.join(" ").indexOf("вложенности") >= 0, "сообщение о вложенных секциях");
            verifyLinks();
        });
        renumber("notes", false, false);
        renumber("notesRemove", true, false);
        renumber("notesExtended", false, false);
        renumber("comments", false, true);
        renumber("commentsRemove", true, true);
    }
    if (selection !== "stars") {
        probe("brackets", "02-brackets.fb2", function (before) {
            var note = document.getElementById("n_1").getElementsByTagName("P")[0];
            var range = document.body.createTextRange();
            range.moveToElementText(note);
            range.collapse(true);
            range.move("character", 1);
            range.select();
            run("brackets", true, "3");
            var trace = fso.CreateTextFile(api.CombinePath(dir, "brackets-live.html"), true, true);
            try { trace.Write(document.getElementById("fbw_body").outerHTML); }
            finally { trace.Close(); }
            var after = api.GetXML();
            api.WriteTextFile(api.CombinePath(dir, "brackets-after.fb2"), after || "", "utf-8");
            var xml = api.GetXMLDocument();
            check(xml, "сериализация FB2");
            var mainBody = xml.selectSingleNode("//*[local-name()='body' and not(@name)]");
            check(mainBody && mainBody.text.indexOf("[Текст сноски для переноса.]") >= 0,
                  "текст сноски перенесён в основное тело без временной метки");
            check(!xml.selectSingleNode("//*[local-name()='body' and @name='notes']"), "удалено пустое тело");
            check(after.indexOf("sclexOneNoteIntoBrackets") < 0, "служебных меток нет в XML");
            verifyLinks();
            verifyHistory(before, after);
            api.SaveDocument();
            api.CloseDocument();
            api.OpenDocument(work);
            verifyLinks();
            check(api.GetXML().indexOf("[Текст сноски для переноса.]") >= 0, "перенос сохранён при открытии");
        });
    }
    function stars(label, answer, minimum) {
        var finalXml = null;
        probe(label, "04-poem-stars.fb2", function (before) {
            run("stars", answer, minimum);
            finalXml = api.GetXML();
            if (minimum === null) {
                check(finalXml === before, "отмена ввода сохранила XML");
            } else {
                check(finalXml.indexOf("* * *") >= 0 && finalXml.indexOf("Строка перед звёздами.") >= 0,
                      "звёздочки и текст остались");
                verifyLinks();
                if (before !== finalXml) verifyHistory(before, finalXml);
            }
        });
        return finalXml;
    }
    if (selection !== "brackets") {
        var no = stars("stars-no", false, "3");
        var yes = stars("stars-yes", true, "3");
        stars("stars-cancel", true, null);
        results.push("stars-answers " + (no && yes && no !== yes ? "PASS" : "FAIL диалоги дали одинаковое состояние"));
    }
    api.WriteTextFile(api.CombinePath(dir, "legacy-result.txt"), results.join("\n"));
}
