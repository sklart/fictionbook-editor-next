function Run() {
    var api = window.external;
    var rows = [], cancelled = false, reportPath = "";

    function check(ok, operation) {
        if (!ok) {
            var detail = JSON.parse(api.GetLastScriptingError());
            throw new Error(operation + (detail.hasError ? ": " + detail.message : ""));
        }
    }

    function exists(path) {
        return api.FileExists(path) || api.DirectoryExists(path);
    }

    function sameDirectory(first, second) {
        api.ClearLastScriptingError();
        var same = api.AreSameDirectory(first, second);
        var error = JSON.parse(api.GetLastScriptingError());
        if (error.hasError) throw new Error(error.message);
        return same;
    }

    function verifyDirectories(source, output, archive, recursive) {
        if (sameDirectory(source, output) || (archive && sameDirectory(source, archive)))
            throw new Error("Исходный каталог совпадает с каталогом результата или архива.");
        if (!recursive) return;
        var directories = JSON.parse(api.ListDirectories(source,
            '{"recursive":true,"includeHidden":true,"includeSystem":true,"followReparsePoints":false}')).entries;
        for (var i = 0; i < directories.length; ++i) {
            if (sameDirectory(directories[i].path, output) || (archive && sameDirectory(directories[i].path, archive)))
                throw new Error("Каталог результата или архива находится внутри каталога обхода.");
        }
    }

    function chooseScripts() {
        var catalog = JSON.parse(api.ListScripts('{"type":"document"}')).scripts;
        var available = [], labels = [], excluded = 0;
        for (var i = 0; i < catalog.length; ++i) {
            var script = catalog[i];
            var compatible = script.batchCompatibility === "safe" ||
                (script.batchCompatibility === "conditional" && script.batchArguments);
            if (!compatible || available.length === 128) {
                ++excluded;
                continue;
            }
            labels.push((available.length + 1) + ". " + String(script.title || script.name).slice(0, 480));
            available.push(script);
        }
        return {available:available, labels:labels, excluded:excluded};
    }

    function form(catalog) {
        var fields = [
            {type:"group", label:"Входные книги"},
            {type:"select", id:"inputMode", label:"Источник", items:["Папка", "Выбранные FB2"], "default":"Папка"},
            {type:"folder", id:"source", label:"Исходная папка", "default":api.GetScriptSetting("source", "")},
            {type:"checkbox", id:"recursive", label:"Обрабатывать вложенные папки", "default":false},
            {type:"group", label:"Операции"},
            {type:"checkbox", id:"numberNotes", label:"Исправлять нумерацию примечаний", "default":false},
            {type:"checkbox", id:"removeImages", label:"Удалять неиспользуемые изображения", "default":false},
            {type:"group", label:"Сохранение"},
            {type:"select", id:"encoding", label:"Кодировка сохранения", items:["UTF-8", "windows-1251"],
                "default":api.GetScriptSetting("encoding", "UTF-8")},
            {type:"folder", id:"output", label:"Выходная папка", required:true, "default":api.GetScriptSetting("output", "")},
            {type:"checkbox", id:"move", label:"Перемещать исходники после проверки результата", "default":false},
            {type:"folder", id:"archive", label:"Папка архива исходников", "default":api.GetScriptSetting("archive", "")},
            {type:"checkbox", id:"remember", label:"Запомнить папки и кодировку", "default":true}
        ];
        if (catalog.labels.length)
            fields.push({type:"multiselect", id:"scripts", label:"Скрипты (в порядке каталога)", items:catalog.labels});
        if (catalog.excluded)
            fields.push({type:"label", label:"Позиций вне списка выбора: " + catalog.excluded});
        if (!catalog.labels.length)
            fields.push({type:"label", label:"В каталоге нет проверенных скриптов для запуска без диалогов."});
        return JSON.parse(api.ShowForm(JSON.stringify({title:"Параметры пакетной обработки", fields:fields})));
    }

    function selectedFiles(values, archive) {
        if (values.inputMode === "Папка") {
            if (!values.source || !api.DirectoryExists(values.source))
                throw new Error("Выберите существующую исходную папку.");
            verifyDirectories(values.source, values.output, archive, values.recursive);
            return JSON.parse(api.ListFiles(values.source, JSON.stringify({
                filter:"*.fb2", recursive:values.recursive, followReparsePoints:false
            }))).entries;
        }
        var picked = JSON.parse(api.SelectOpenFile(JSON.stringify({
            title:"Выберите книги FB2", multiSelect:true, filters:[{name:"Книги FB2", pattern:"*.fb2"}]
        })));
        if (picked.status === "cancelled") return null;
        if (picked.status !== "ok") throw new Error("Ошибка выбора книг.");
        var paths = picked.paths || (picked.path ? [picked.path] : []);
        var selected = [];
        for (var i = 0; i < paths.length; ++i) {
            if (!/\.fb2$/i.test(paths[i]) || !api.FileExists(paths[i]))
                throw new Error("Ожидался существующий файл FB2: " + paths[i]);
            verifyDirectories(api.GetDirectoryName(paths[i]), values.output, archive, false);
            selected.push({path:paths[i], name:api.GetFileName(paths[i])});
        }
        return selected;
    }

    function saveSettings(values) {
        if (!values.remember) return;
        var names = ["source", "output", "archive", "encoding"];
        for (var i = 0; i < names.length; ++i) {
            if (!api.SetScriptSetting(names[i], values[names[i]]))
                throw new Error("Не удалось запомнить настройку " + names[i] + ".");
        }
    }

    function removeImages() {
        var images = JSON.parse(api.ListBinaries('{"imagesOnly":true}')).binaries;
        var unused = JSON.parse(api.FindUnreferencedBinaries()).issues;
        var ids = {};
        for (var i = 0; i < images.length; ++i) ids["id:" + images[i].id] = true;
        var removed = 0;
        for (var j = 0; j < unused.length; ++j) {
            if (!ids["id:" + unused[j].value]) continue;
            check(api.RemoveBinary(unused[j].value, false), "Удаление вложения");
            ++removed;
        }
        return removed;
    }

    function stopIfCancelled(token) {
        if (api.IsProgressCancelled(token)) {
            var stop = new Error("Обработка отменена.");
            stop.cancelled = true;
            throw stop;
        }
    }

    function processBook(file, values, steps, archive, token) {
        var destination = api.CombinePath(values.output, file.name.replace(/\.fb2$/i, "_DONE.fb2"));
        var movedPath = archive ? api.CombinePath(archive, file.name) : "";
        var record = [file.name, 0, "Пропущено", ""];
        if (exists(destination) || (movedPath && exists(movedPath))) {
            record[3] = "Файл назначения уже существует.";
            return record;
        }
        var opened = false, saved = false, moved = false;
        try {
            stopIfCancelled(token);
            var hash = api.GetFileHash(file.path);
            if (!hash) throw new Error("Не удалось вычислить SHA-256 исходника.");
            check(api.OpenDocument(file.path, "abort"), "Открытие книги");
            opened = true;
            check(api.SetCurrentViewMode("design"), "Переход в представление «Тело»");
            if (values.numberNotes) {
                var plan = JSON.parse(api.RenumberNotes('{"scope":"notes","dryRun":false}'));
                if (!plan || plan.dryRun !== false) throw new Error("Перенумерация не выполнена.");
                record[1] += plan.numbered;
            }
            if (values.removeImages) record[1] += removeImages();
            var results = [];
            for (var i = 0; i < steps.length; ++i) {
                stopIfCancelled(token);
                var script = steps[i];
                var result = JSON.parse(api.RunDocumentScriptEx(script.id, JSON.stringify({
                    interactive:false, arguments:script.batchArguments || {}
                })));
                if (result.status !== "ok") {
                    var detail = result.errors && result.errors.length ? ": " + result.errors[0].message : "";
                    var problem = new Error(script.name + " (" + result.status + ")" + detail);
                    problem.cancelled = result.status === "cancelled";
                    throw problem;
                }
                if (result.documentChanged) ++record[1];
                if (result.result !== undefined) results.push(script.name + ": " + JSON.stringify(result.result).slice(0, 512));
            }
            check(api.SetDocumentEncoding(values.encoding), "Установка кодировки");
            check(api.ValidateDocument(), "Валидация FB2");
            stopIfCancelled(token);
            check(api.GetFileHash(file.path) === hash, "Проверка SHA-256 исходника");
            check(api.SaveDocumentCopy(destination, false), "Сохранение проверенной копии");
            saved = true;
            var inspection = JSON.parse(api.InspectDocumentFile(destination,
                '{"structure":true,"metadata":false,"statistics":false}'));
            if (!inspection || inspection.status !== "ok" || !inspection.schema || !inspection.schema.valid)
                throw new Error("Проверка записанной копии не пройдена.");
            check(api.CloseCurrentDocument("discard"), "Закрытие книги");
            opened = false;
            if (movedPath) {
                stopIfCancelled(token);
                check(api.GetFileHash(file.path) === hash, "Проверка SHA-256 перед перемещением");
                check(api.MoveFile(file.path, movedPath, false), "Перемещение исходника");
                moved = true;
                check(api.GetFileHash(movedPath) === hash, "Проверка SHA-256 после перемещения");
            }
            record[2] = "Успешно";
            record[3] = results.join(" | ");
        } catch (error) {
            record[2] = error.cancelled ? "Отменено" : "Ошибка";
            record[3] = (saved ? "Копия уже записана. " : "") + String(error.message || error);
            if (!saved) record[1] = 0;
            if (opened && !api.CloseCurrentDocument("discard")) {
                record[3] += " | Не удалось закрыть книгу без сохранения.";
                cancelled = true;
            }
            if (moved) {
                try { check(api.MoveFile(movedPath, file.path, false), "Возврат исходника"); }
                catch (rollback) { record[3] += " | " + String(rollback.message || rollback); }
            }
            if (error.cancelled) cancelled = true;
        }
        return record;
    }

    function showReport(output) {
        var totals = {"Успешно":0, "Пропущено":0, "Ошибка":0, "Отменено":0};
        for (var i = 0; i < rows.length; ++i) ++totals[rows[i][2]];
        var summary = "Успешно: " + totals["Успешно"] + "; пропущено: " + totals["Пропущено"] +
            "; ошибок: " + totals["Ошибка"] + "; отменено: " + totals["Отменено"] +
            (cancelled ? ". Пакет остановлен." : ".");
        var lines = [summary, "Книга\tПравки\tРезультат\tДетали"];
        for (var j = 0; j < rows.length; ++j)
            lines.push(rows[j].join("\t").replace(/[\r\n]/g, " "));
        reportPath = api.CombinePath(output, "Отчёт-" + api.GetUUID() + ".txt");
        check(api.WriteTextFileEx(reportPath, lines.join("\r\n") + "\r\n", false, "utf-8"), "Сохранение TXT-отчёта");
        if (!rows.length) api.ShowTextReport("Итог", summary + "\r\n" + reportPath);
        for (var offset = 0; offset < rows.length; offset += 1000) {
            var response = JSON.parse(api.ShowTable(JSON.stringify({
                title:"Пакетная обработка. " + summary, columns:["Книга", "Правки", "Результат", "Детали"],
                rows:rows.slice(offset, offset + 1000)
            })));
            if (response.status !== "ok") break;
        }
    }

    try {
        if (api.IsDocumentOpen() && api.IsDocumentModified())
            throw new Error("Сохраните или закройте текущую книгу перед обработкой.");
        var catalog = chooseScripts(), request = form(catalog);
        if (request.status === "cancelled") return request;
        if (request.status !== "ok") throw new Error("Форма не вернула параметры.");
        var values = request.values;
        var archive = values.move ? values.archive : "";
        if (!api.DirectoryExists(values.output) || (values.move && !api.DirectoryExists(archive)))
            throw new Error("Выходная папка и выбранный архив должны существовать.");
        if (archive && sameDirectory(values.output, archive))
            throw new Error("Выходная папка совпадает с архивом.");
        var files = selectedFiles(values, archive);
        if (files === null) return {status:"cancelled"};
        saveSettings(values);
        var steps = [], chosen = values.scripts || [];
        for (var i = 0; i < catalog.labels.length; ++i) {
            for (var j = 0; j < chosen.length; ++j) {
                if (catalog.labels[i] === chosen[j]) steps.push(catalog.available[i]);
            }
        }
        if (files.length) {
            var token = api.BeginProgress("Обработка FB2", files.length);
            try {
                for (var k = 0; k < files.length; ++k) {
                    if (api.IsProgressCancelled(token)) { cancelled = true; break; }
                    check(api.SetProgress(token, k, files[k].name), "Обновление прогресса");
                    rows.push(processBook(files[k], values, steps, archive, token));
                    if (cancelled) break;
                }
                if (!cancelled) check(api.SetProgress(token, files.length, "Готово"), "Завершение прогресса");
            } finally { api.EndProgress(token); }
        }
        showReport(values.output);
        return {status:cancelled ? "cancelled" : "ok", rows:rows, reportPath:reportPath};
    } catch (error) {
        api.ShowMessage(String(error.message || error), "Пакетная обработка", "ok", "error");
        return {status:"error", message:String(error.message || error)};
    }
}
