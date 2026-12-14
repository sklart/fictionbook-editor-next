// 14.12.2026 — sklart. Нативная проверка шести шаблонов PVS-Studio V7020.
function runDescriptionFixtures(api, dir, scripts) {
    var fso = new ActiveXObject("Scripting.FileSystemObject");
    var results = [];

    function check(ok, phase) { if (!ok) throw new Error(phase); }

    function verify(key, fixture, expected, rejected) {
        var name = key + "-" + fixture;
        var copy = api.CombinePath(dir, name);
        var messages = [];
        try {
            fso.CopyFile(api.CombinePath(dir, fixture), copy, true);
            api.OpenDocument(copy);
            var original = api.GetXMLDocument();
            var body = original.selectSingleNode("//*[local-name()='body']").xml;
            var code = api.ReadTextFile(scripts[key]);
            var configured = code.replace(/(var\s+Version_on_off\s*=\s*)0\b/, function (match, setting) {
                return setting + "1";
            });
            check(configured !== code, "включение штатной настройки повышения версии");
            var run = new Function("window", "document", "MsgBox", "AskYesNo", configured + "\nRun();");
            // Берём реальное окно MSHTML, а не интерфейс окна контроллера.
            run(document.parentWindow, document, function (message) { messages.push(message); }, function () { return true; });
            var after = api.GetXMLDocument();
            var info = after.selectSingleNode("//*[local-name()='document-info']");
            var version = info.selectSingleNode("*[local-name()='version']").text;
            var history = info.selectSingleNode("*[local-name()='history']");
            check(version === expected, "ожидалась версия " + expected + ", получена " + version);
            check(history && history.text.indexOf("Общая правка") >= 0, "запись истории добавлена");
            if (rejected) check(history.text.indexOf("v." + rejected) < 0, "отклонённый номер отсутствует");
            else check(history.text.indexOf("v." + expected) >= 0, "история содержит новый номер");
            check(after.selectSingleNode("//*[local-name()='body']").xml === body, "сохранён текст книги");
            check(api.ValidateDocument(), "FB2 соответствует XSD");
            api.SaveDocument();
            api.CloseDocument();
            api.OpenDocument(copy);
            check(api.GetXMLDocument().selectSingleNode("//*[local-name()='document-info']/*[local-name()='version']").text === expected,
                  "номер сохранён после повторного открытия");
            api.CloseDocument();
            results.push(name + " PASS");
        } catch (error) {
            results.push(name + " FAIL " + (error.description || error.message || String(error)) +
                         " | " + messages.join(" | "));
            try { api.EndUndoUnit(document); } catch (ignored) {}
            try {
                if (api.IsDocumentModified()) api.SaveDocument();
                api.CloseDocument();
            } catch (ignoredClose) {}
        }
        api.WriteTextFile(api.CombinePath(dir, "descriptor-result.txt"), results.join("\n"));
    }

    for (var i = 0; i < 6; i++) {
        verify("descriptor" + i, "06-description.fb2", "9.10", "");
        verify("descriptor" + i, "07-description.fb2", "12345678.9", "12345678.10");
    }
    api.WriteTextFile(api.CombinePath(dir, "descriptor-result.txt"), results.join("\n"));
}
