// UTF-8. Скопируйте файл в Scripts, настройте каталоги и запустите в FBE Next.
// Пример перемещает успешно обработанные исходники. Сначала используйте копии.
function Run() {
    var api = window.external;
    var root = "D:\\Пакетная обработка";
    var input = api.CombinePath(root, "Исходники");
    var output = api.CombinePath(root, "Готовое");
    var archive = api.CombinePath(root, "Исходники после обработки");
    var userScripts = []; // { id: "UID или полный путь к .js", arguments: {} } для проверенных скриптов.
    var recursive = false;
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

    function exists(path) {
        return api.FileExists(path) || api.DirectoryExists(path);
    }

    function sameDirectory(first, second) {
        api.ClearLastScriptingError();
        var same = api.AreSameDirectory(first, second);
        var error = JSON.parse(api.GetLastScriptingError());
        if (error.hasError) throw new Error("Проверка каталогов: " + error.message);
        return same;
    }

    function checkDirectories() {
        if (sameDirectory(input, output) || sameDirectory(input, archive) || sameDirectory(output, archive)) {
            throw new Error("Каталоги исходников, результатов и архива физически совпадают.");
        }
        if (recursive) {
            // Сопоставляем реальные каталоги обхода, даже если результат или архив задан через junction.
            var dirs = JSON.parse(api.ListDirectories(input,
                '{"recursive":true,"includeHidden":true,"includeSystem":true,"followReparsePoints":false}')).entries;
            for (var j = 0; j < dirs.length; ++j) {
                if (sameDirectory(dirs[j].path, output) || sameDirectory(dirs[j].path, archive)) {
                    throw new Error("Каталог результатов или архива находится внутри каталога исходников: " + dirs[j].path);
                }
            }
        }
    }

    try {
        if (api.IsDocumentOpen() && api.IsDocumentModified()) {
            throw new Error("Текущая книга содержит несохранённые изменения.");
        }
        if (!api.DirectoryExists(output)) check(api.CreateDirectory(output), "Каталог результата");
        if (!api.DirectoryExists(archive)) check(api.CreateDirectory(archive), "Каталог исходников после обработки");
        checkDirectories();
        files = JSON.parse(api.ListFiles(input, JSON.stringify({
            filter: "*.fb2", recursive: recursive, followReparsePoints: false
        }))).entries;
        for (var i = 0; i < files.length; ++i) {
            var name = files[i].name;
            var source = files[i].path;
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
                var before = api.GetFileHash(source);
                check(api.OpenDocument(source), "Открытие");
                opened = true;
                if (userScripts.length) {
                    for (var step = 0; step < userScripts.length; ++step) {
                        var script = userScripts[step];
                        var result = JSON.parse(api.RunDocumentScriptEx(script.id, JSON.stringify({
                            interactive: false, arguments: script.arguments || {}
                        })));
                        if (result.status !== "ok") {
                            var failure = new Error("Скрипт " + script.id + ": " + result.status + " " +
                                String(result.errors && result.errors.length ? result.errors[0].message : ""));
                            failure.cancelled = result.status === "cancelled";
                            throw failure;
                        }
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
                if (JSON.parse(api.GetFileInfo(destination)).file.size <= 0) {
                    throw new Error("Выходной файл отсутствует или пуст.");
                }
                check(api.CloseCurrentDocument("discard"), "Закрытие");
                opened = false;
                if (api.GetFileHash(source) !== before) throw new Error("Исходник изменился до перемещения.");
                check(api.MoveFile(source, moved), "Перемещение");
                movedByThisRun = true;
                var after = api.GetFileHash(moved);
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
                    try { check(api.MoveFile(moved, source), "Возврат исходника"); }
                    catch (rollback) { detail += " | Сбой возврата исходника: " + rollback.message; }
                }
                lines.push((written ? "Копия сохранена, обработка не завершена" : "Ошибка") +
                    "\t" + name + "\t" + detail);
                if (problem.cancelled) break;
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
