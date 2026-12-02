// UTF-8. Скопируйте файл в Scripts, настройте каталоги и запустите в FBE Next.
// Пример перемещает успешно обработанные исходники. Сначала используйте копии.
function Run() {
    var api = window.external;
    var fso = new ActiveXObject("Scripting.FileSystemObject");
    var shell = new ActiveXObject("WScript.Shell");
    var root = "D:\\Пакетная обработка";
    var input = api.CombinePath(root, "Исходники");
    var output = api.CombinePath(root, "Готовое");
    var archive = api.CombinePath(root, "Исходники после обработки");
    var userScripts = []; // Полные пути к обычным .js, пригодным для запуска без диалогов.
    var started = new Date();
    var files = [], lines = [];
    var completed = 0, skipped = 0, errors = 0;
    var allowExit = false;

    function check(ok, operation) {
        if (!ok) {
            throw new Error(operation + ": " + api.GetLastScriptingError() +
                " " + api.GetLastSourceDiagnostic());
        }
    }

    function sha256(path) {
        var executable = shell.ExpandEnvironmentStrings("%SystemRoot%") + "\\System32\\certutil.exe";
        var process = shell.Exec('"' + executable + '" -hashfile "' + path + '" SHA256');
        var result = process.StdOut.ReadAll().split(/\r?\n/);
        if (process.ExitCode !== 0) throw new Error("Сбой SHA-256: " + path);
        for (var j = 0; j < result.length; ++j) {
            var hex = result[j].replace(/\s/g, "");
            if (/^[0-9a-f]{64}$/i.test(hex)) return hex.toLowerCase();
        }
        throw new Error("В выводе certutil нет SHA-256: " + path);
    }

    function exists(path) {
        return api.FileExists(path) || api.DirectoryExists(path);
    }

    try {
        if (api.IsDocumentOpen() && api.IsDocumentModified()) {
            throw new Error("Текущая книга содержит несохранённые изменения.");
        }
        if (!api.DirectoryExists(output)) check(api.CreateDirectory(output), "Каталог результата");
        if (!api.DirectoryExists(archive)) check(api.CreateDirectory(archive), "Каталог исходников после обработки");
        for (var entries = new Enumerator(fso.GetFolder(input).Files); !entries.atEnd(); entries.moveNext()) {
            var file = entries.item();
            if (/\.fb2$/i.test(file.Name)) files.push(String(file.Name));
        }
        files.sort(function (a, b) { return a.toLowerCase().localeCompare(b.toLowerCase()) || a.localeCompare(b); });
        for (var i = 0; i < files.length; ++i) {
            var name = files[i];
            var source = api.CombinePath(input, name);
            var destination = api.CombinePath(output, name.replace(/\.fb2$/i, "_DONE.fb2"));
            var moved = api.CombinePath(archive, name);
            var written = false, opened = false, movedByThisRun = false;
            api.ClearLastScriptingError();
            try {
                if (exists(destination) || exists(moved)) {
                    ++skipped;
                    lines.push("Пропуск\t" + name + "\tФайл назначения уже существует");
                    continue;
                }
                var before = sha256(source);
                check(api.OpenDocument(source), "Открытие");
                opened = true;
                if (userScripts.length) {
                    for (var step = 0; step < userScripts.length; ++step) {
                        check(api.RunDocumentScript(userScripts[step]), "Скрипт " + userScripts[step]);
                    }
                } else {
                    var xml = api.GetXMLDocument();
                    check(xml !== null, "Чтение XML DOM");
                    xml.setProperty("SelectionNamespaces", "xmlns:fb='http://www.gribuser.ru/xml/fictionbook/2.0'");
                    var title = xml.selectSingleNode("/fb:FictionBook/fb:description/fb:title-info/fb:book-title");
                    if (title) title.text = String(title.text).replace(/^\s+|\s+$/g, "");
                    check(api.SetXMLDocument(xml, "Убрать пробелы по краям названия"), "Применение XML");
                }
                check(api.ValidateDocument(), "Валидация FB2");
                check(api.SaveDocumentCopy(destination, false), "Сохранение копии");
                written = true;
                if (!api.FileExists(destination) || fso.GetFile(destination).Size <= 0) {
                    throw new Error("Выходной файл отсутствует или пуст.");
                }
                check(api.CloseCurrentDocument("discard"), "Закрытие");
                opened = false;
                if (sha256(source) !== before) throw new Error("Исходник изменился до перемещения.");
                fso.MoveFile(source, moved);
                movedByThisRun = true;
                var after = sha256(moved);
                if (after !== before) throw new Error("SHA-256 после перемещения отличается.");
                ++completed;
                lines.push("Успех\t" + name + "\tSHA-256 " + after);
            } catch (problem) {
                ++errors;
                var detail = String(problem.message || problem);
                if (opened && !api.CloseCurrentDocument("discard")) {
                    detail += " | Сбой закрытия: " + api.GetLastScriptingError();
                }
                if (movedByThisRun) {
                    try { fso.MoveFile(moved, source); }
                    catch (rollback) { detail += " | Сбой возврата исходника: " + rollback.message; }
                }
                lines.push((written ? "Копия сохранена, обработка не завершена" : "Ошибка") +
                    "\t" + name + "\t" + detail);
            }
        }
        allowExit = api.NewDocument();
        if (!allowExit) {
            ++errors;
            lines.push("Ошибка\tЧистый документ\t" + api.GetLastScriptingError());
        }
    } catch (fatal) {
        ++errors;
        lines.push("Ошибка\tПакет\t" + String(fatal.message || fatal));
    } finally {
        var finished = new Date();
        var report = [
            "Начало: " + started.toLocaleString(),
            "Окончание: " + finished.toLocaleString(),
            "Длительность, мс: " + (finished - started),
            "Найдено: " + files.length,
            "Обработано: " + completed,
            "Пропущено: " + skipped,
            "Ошибок: " + errors
        ].concat(lines).join("\r\n") + "\r\n";
        var reportDir = api.DirectoryExists(root) ? root : api.GetTempDirectory();
        var reportPath = api.CombinePath(reportDir, "Отчёт-" + api.GetUUID() + ".txt");
        check(api.WriteTextFileEx(reportPath, report, false, "utf-8"), "Запись отчёта");
    }
    if (allowExit) check(api.ExitApplication(), "Выход");
}
