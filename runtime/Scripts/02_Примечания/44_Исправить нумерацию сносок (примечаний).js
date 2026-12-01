// Скрипт "Исправить нумерацию сносок (примечаний)" для редактора FBE
// version 2.0
// Идея - TaKir
// Реализация - DeepSeek, TaKir

// Скрипт предназначен для проверки и исправления нумерации примечаний (сносок)
// в fb2 документах после перемещения секций.
// Работает со сносками вида: <a class="note" href="#n_12">[12]</a>
// Скрипт исправляет ошибки нумерации сносок (примечаний):
// - сбитый порядок маркеров (1, 38, 2, 39...) — основная задача скрипта
// - дубликаты маркеров (две ссылки на одну секцию)
// - нехватка секций для существующих маркеров (создаются пустые секции)
// - секции без ссылок в тексте (сироты) — переход в середину между соседними маркерами
// - ссылки без секций в разделе notes
// После успешного исправления скрипт формирует отчёт с картой перестановки
// и сохраняет его в txt / буфер обмена согласно настройкам.
// Поддержка отмены действий (Ctrl+Z).

// version 2.0, 28.09.2026
//======================================

function Run() {
    // Название и версия для сообщений
    var scriptName = "Исправить нумерацию сносок (примечаний)";
    var version = "2.0";

    // ==================================================
    // НАСТРОЙКИ СКРИПТА ====== можно менять по необходимости ======
    // ==================================================

    // Настройка: 1 - показывать статистику, 0 - не показывать (тихий режим)
    var showStatistics = 1;

    // Режим работы: 1 - автоматически (без запросов), 0 - с запросами
    var autoFix = 0;

    // Создавать пустые секции для маркеров без секций:
    // 1 - создавать автоматически, 0 - спрашивать пользователя
    // Работает только если нет сирот (секций без ссылок)
    var createMissingSections = 1;

    // Режим записи отчёта о проблемах (для Случая В):
    // 0 - не писать (только MsgBox)
    // 1 - писать в txt рядом с документом
    // 2 - копировать в буфер обмена
    // 3 - писать в txt И копировать в буфер
    var writeReportMode = 3;

    // Минимальное кол-во ошибок, при котором отчёт пишется/копируется
    // даже если writeReportMode = 0 (страховка от потери данных)
    var writeReportMinErrors = 5;

    // Режим записи отчёта об исправлении:
    // 0 - не писать
    // 1 - писать в txt рядом с документом
    // 2 - копировать в буфер обмена
    // 3 - писать в txt И копировать в буфер
    var writeFixReportMode = 3;

    // Длина фрагмента текста (символов) для поиска в отчёте
    var fragmentLength = 100;

    // Максимальное количество проблем для показа в MsgBox
    var maxShowInMsgBox = 10;

    // ==================================================
    // НАЧАЛО ОСНОВНОЙ ЧАСТИ СКРИПТА
    // ==================================================

    var startTime = new Date().getTime();

    // Неразрывный пробел из настроек FBE
    var nbspChar, nbspEntity;
    try {
        nbspChar = window.external.GetNBSP();
        if (nbspChar.charCodeAt(0) == 160) nbspEntity = "&nbsp;";
        else nbspEntity = nbspChar;
    } catch(e) {
        nbspChar = String.fromCharCode(160);
        nbspEntity = "&nbsp;";
    }

    // ==================================================
    // ВСПОМОГАТЕЛЬНЫЕ ФУНКЦИИ
    // ==================================================

    function trimStr(str) {
        return str.replace(/^\s+/, "").replace(/\s+$/, "");
    }

    function normalizeSpaces(str) {
        if (!str) return "";
        var unusual = String.fromCharCode(160) +
                      String.fromCharCode(8194) +
                      String.fromCharCode(8195) +
                      String.fromCharCode(8196) +
                      String.fromCharCode(8197) +
                      String.fromCharCode(8198) +
                      String.fromCharCode(8239) +
                      String.fromCharCode(8201) +
                      String.fromCharCode(8202) +
                      String.fromCharCode(9702) +
                      nbspChar;
        var result = str;
        for (var i = 0; i < unusual.length; i++) {
            var ch = unusual.charAt(i);
            if (ch) {
                var re = new RegExp(ch, "g");
                result = result.replace(re, " ");
            }
        }
        result = result.replace(/&nbsp;/g, " ");
        result = result.replace(/\s+/g, " ");
        return result;
    }

    function getCleanText(el) {
        var txt = "";
        var kids = el.childNodes;
        for (var k = 0; k < kids.length; k++) {
            if (kids[k].nodeType == 3) {
                txt += kids[k].nodeValue;
            } else if (kids[k].nodeType == 1) {
                if (kids[k].nodeName == "BR") txt += " ";
                else txt += getCleanText(kids[k]);
            }
        }
        return txt;
    }

    function getFragment(el, maxLen) {
        if (!el) return "";
        var txt = trimStr(getCleanText(el));
        txt = normalizeSpaces(txt);
        txt = trimStr(txt);
        if (txt.length <= maxLen) return txt;
        return txt.substring(0, maxLen) + "...";
    }

    function getSectionBodyText(section, maxLen) {
        if (!section) return "";
        var parts = [];
        var kids = section.childNodes;
        for (var i = 0; i < kids.length; i++) {
            var child = kids[i];
            if (child.nodeType == 1) {
                if (child.className == "title") continue;
                if (child.nodeName == "P") {
                    var pText = trimStr(normalizeSpaces(getCleanText(child)));
                    if (pText.length > 0) parts.push(pText);
                } else if (child.className == "section" || child.nodeName == "DIV") {
                    var subText = getSectionBodyText(child, maxLen);
                    if (subText.length > 0) parts.push(subText);
                }
            }
        }
        var full = parts.join(" ");
        full = normalizeSpaces(full);
        full = trimStr(full);
        if (full.length <= maxLen) return full;
        return full.substring(0, maxLen) + "...";
    }

    // ==================================================
    // ФУНКЦИЯ: Копирование в буфер
    // ==================================================

    function copyToClipboard(text) {
        try {
            window.clipboardData.setData("Text", text);
            return true;
        } catch(e) {
            return false;
        }
    }

    // ==================================================
    // ФУНКЦИЯ: Получение пути к документу
    // ==================================================

    function getDocumentPath() {
        var folderPath = "";
        var fileName = "";
        var filePath = "";
        try {
            folderPath = window.external.GetDocumentDirectory();
            fileName = window.external.GetDocumentFileName();
            filePath = window.external.GetDocumentFilePath();
        } catch(e) {}
        return { folder: folderPath, file: fileName, full: filePath };
    }

    // ==================================================
    // ФУНКЦИЯ: Формирование имени файла отчёта с датой
    // ==================================================

    function buildReportFileName(prefix) {
        var now = new Date();
        var day = now.getDate();
        var month = now.getMonth() + 1;
        var year = now.getFullYear();
        if (day < 10) day = "0" + day;
        if (month < 10) month = "0" + month;
        var dateStr = day + "-" + month + "-" + year;
        return prefix + "_" + dateStr;
    }

    // ==================================================
    // ФУНКЦИЯ: Запись отчёта в txt файл
    // ==================================================

    function writeReportFile(folderPath, baseName, reportText) {
        try {
            var fso = new ActiveXObject("Scripting.FileSystemObject");

            if (!fso.FolderExists(folderPath)) {
                return { success: false, path: "", error: "Папка не существует" };
            }

            var reportPath = folderPath + "\\" + baseName + ".txt";

            if (fso.FileExists(reportPath)) {
                var counter = 1;
                var found = false;
                while (counter <= 999) {
                    var candidate = folderPath + "\\" + baseName + "_(" + counter + ").txt";
                    if (!fso.FileExists(candidate)) {
                        reportPath = candidate;
                        found = true;
                        break;
                    }
                    counter++;
                }
                if (!found) {
                    return { success: false, path: "", error: "Превышен лимит копий (999)" };
                }
            }

            var file = fso.CreateTextFile(reportPath, true, true);
            file.Write(reportText);
            file.Close();

            return { success: true, path: reportPath, error: "" };
        } catch(e) {
            return { success: false, path: "", error: e.message };
        }
    }

    // ==================================================
    // ФУНКЦИЯ: Запись отчёта о проблемах
    // ==================================================

    function writeProblemReport(reportText) {
        var result = { saved: false, path: "", copied: false };
        var docPath = getDocumentPath();

        if ((writeReportMode == 1 || writeReportMode == 3) && docPath.folder != "") {
            var baseName = buildReportFileName("Отчет по нумерации сносок");
            var fileResult = writeReportFile(docPath.folder, baseName, reportText);
            if (fileResult.success) {
                result.saved = true;
                result.path = fileResult.path;
            }
        }

        if (writeReportMode == 2 || writeReportMode == 3) {
            result.copied = copyToClipboard(reportText);
        }

        return result;
    }

    // ==================================================
    // ФУНКЦИЯ: Запись отчёта об исправлении
    // ==================================================

    function writeFixReport(reportText) {
        var result = { saved: false, path: "", copied: false };
        var docPath = getDocumentPath();

        if ((writeFixReportMode == 1 || writeFixReportMode == 3) && docPath.folder != "") {
            var baseName = buildReportFileName("Отчет об исправлении нумерации сносок");
            var fileResult = writeReportFile(docPath.folder, baseName, reportText);
            if (fileResult.success) {
                result.saved = true;
                result.path = fileResult.path;
            }
        }

        if (writeFixReportMode == 2 || writeFixReportMode == 3) {
            result.copied = copyToClipboard(reportText);
        }

        return result;
    }

    // ==================================================
    // ФУНКЦИЯ: Переход к элементу
    // ==================================================

    function scrollToElement(element) {
        if (!element) return false;
        try {
            var tr = document.body.createTextRange();
            tr.moveToElementText(element);
            tr.select();
            var rect = tr.getBoundingClientRect();
            var correction = rect.bottom - document.documentElement.clientHeight / 2;
            window.scrollBy(0, correction);
            return true;
        } catch(e) {
            return false;
        }
    }

    // ==================================================
    // ФУНКЦИЯ: Поиск "середины" между двумя маркерами
    // Считает суммарную длину текста между маркерами,
    // находит элемент, в котором накопилась половина.
    // ==================================================

    function findMiddlePoint(prevLink, nextLink) {
        if (!prevLink || !nextLink) return null;

        var prevEl = prevLink.element;
        var nextEl = nextLink.element;

        // Определяем источник sourceIndex (у элементов он есть)
        var prevSI = prevEl.sourceIndex;
        var nextSI = nextEl.sourceIndex;

        if (prevSI == null || nextSI == null || prevSI >= nextSI) {
            return null;
        }

        // Собираем все элементы основного раздела с sourceIndex в диапазоне
        var fbwBody = document.getElementById("fbw_body");
        if (!fbwBody) return null;

        // Ищем основной раздел (fbname="")
        var mainBody = null;
        var bodyChildren = fbwBody.childNodes;
        for (var bc = 0; bc < bodyChildren.length; bc++) {
            var ch = bodyChildren[bc];
            if (ch.nodeType == 1 && ch.nodeName == "DIV" && ch.className == "body") {
                var fbname = ch.getAttribute("fbname") || "";
                if (fbname == "") {
                    mainBody = ch;
                    break;
                }
            }
        }
        if (!mainBody) return null;

        // Собираем все P и DIV.title в основном разделе, у которых есть
        // прямой непустой текстовый узел, и чей sourceIndex между маркерами
        var candidates = [];
        var allEls = mainBody.getElementsByTagName("*");
        for (var i = 0; i < allEls.length; i++) {
            var el = allEls[i];
            var nodeName = el.nodeName;
            // Берём P, DIV.title, DIV.text-author, DIV.epigraph-подобные
            // (все элементы, у которых есть прямой текстовый ребёнок)
            if (nodeName != "P" && nodeName != "DIV") continue;

            // Проверяем, есть ли прямой текстовый узел с непустым текстом
            var hasDirectText = false;
            var kids = el.childNodes;
            for (var k = 0; k < kids.length; k++) {
                if (kids[k].nodeType == 3) {
                    var tv = kids[k].nodeValue;
                    if (tv) {
                        var tvNorm = normalizeSpaces(tv);
                        if (trimStr(tvNorm).length > 0) {
                            hasDirectText = true;
                            break;
                        }
                    }
                }
            }
            if (!hasDirectText) continue;

            // Проверяем sourceIndex
            var elSI = el.sourceIndex;
            if (elSI == null) continue;
            if (elSI <= prevSI || elSI >= nextSI) continue;

            // Считаем длину текста в элементе
            var textLen = trimStr(normalizeSpaces(getCleanText(el))).length;
            if (textLen == 0) continue;

            candidates.push({ element: el, length: textLen, sourceIndex: elSI });
        }

        if (candidates.length == 0) return null;

        // Сортируем по sourceIndex (пузырьком — IE6)
        for (var a = 0; a < candidates.length - 1; a++) {
            for (var b = 0; b < candidates.length - 1 - a; b++) {
                if (candidates[b].sourceIndex > candidates[b + 1].sourceIndex) {
                    var tmp = candidates[b];
                    candidates[b] = candidates[b + 1];
                    candidates[b + 1] = tmp;
                }
            }
        }

        // Суммарная длина
        var totalLen = 0;
        for (var t = 0; t < candidates.length; t++) {
            totalLen += candidates[t].length;
        }

        var halfLen = Math.floor(totalLen / 2);
        var acc = 0;
        for (var m = 0; m < candidates.length; m++) {
            acc += candidates[m].length;
            if (acc >= halfLen) {
                return candidates[m].element;
            }
        }

        return candidates[candidates.length - 1].element;
    }

    // ==================================================
    // ФУНКЦИЯ: Поиск ссылок-сносок
    // ==================================================

    function findAllNoteLinks() {
        var links = [];
        var fbwBody = document.getElementById("fbw_body");
        if (!fbwBody) return links;

        var allLinks = fbwBody.getElementsByTagName("A");
        for (var i = 0; i < allLinks.length; i++) {
            var link = allLinks[i];
            var className = link.className || "";
            if (className == "note") {
                var href = link.getAttribute("href") || "";
                var noteMatch = href.match(/#n_(\d+)$/);
                var noteNum = noteMatch ? parseInt(noteMatch[1], 10) : -1;

                var linkText = link.innerHTML || "";
                var textMatch = linkText.match(/\[(\d+)\]/);
                var displayedNum = textMatch ? parseInt(textMatch[1], 10) : noteNum;

                var parentP = link;
                while (parentP && parentP.nodeName != "P" && parentP.nodeName != "BODY") {
                    parentP = parentP.parentNode;
                }

                links.push({
                    element: link,
                    parentP: parentP,
                    href: href,
                    noteNum: noteNum,
                    displayedNum: displayedNum,
                    linkText: linkText
                });
            }
        }

        return links;
    }

    // ==================================================
    // ФУНКЦИЯ: Поиск секций примечаний
    // ==================================================

    function findAllNoteSections() {
        var sections = [];
        var allBodies = document.getElementsByTagName("DIV");

        for (var i = 0; i < allBodies.length; i++) {
            var body = allBodies[i];
            if (body.className == "body") {
                var fbname = body.getAttribute("fbname") || "";
                if (fbname == "notes") {
                    var sectionDivs = body.getElementsByTagName("DIV");
                    for (var j = 0; j < sectionDivs.length; j++) {
                        var section = sectionDivs[j];
                        if (section.className == "section") {
                            var id = section.getAttribute("id") || "";
                            var match = id.match(/^n_(\d+)$/);
                            if (match) {
                                var noteNum = parseInt(match[1], 10);
                                sections.push({
                                    element: section,
                                    id: id,
                                    noteNum: noteNum,
                                    parentBody: body,
                                    domOrder: sections.length
                                });
                            }
                        }
                    }
                    break;
                }
            }
        }

        return sections;
    }

    // ==================================================
    // ФУНКЦИЯ: Анализ
    // ==================================================

    function analyzeNotes(links, sections) {
        var result = {
            totalLinks: links.length,
            totalSections: sections.length,
            countMismatch: false,
            duplicates: [],
            orphans: [],
            brokenLinks: [],
            orderMismatch: false,
            problemsCount: 0,
            problems: []
        };

        var linksByNum = {};
        for (var i = 0; i < links.length; i++) {
            var n = links[i].noteNum;
            if (!linksByNum[n]) linksByNum[n] = [];
            linksByNum[n].push({ link: links[i], index: i });
        }

        var sectionsByNum = {};
        for (var s = 0; s < sections.length; s++) {
            var sn = sections[s].noteNum;
            if (!sectionsByNum[sn]) sectionsByNum[sn] = [];
            sectionsByNum[sn].push(sections[s]);
        }

        for (var num in linksByNum) {
            if (linksByNum.hasOwnProperty(num)) {
                var arr = linksByNum[num];
                if (arr.length > 1) {
                    result.duplicates.push({
                        noteNum: parseInt(num, 10),
                        count: arr.length,
                        positions: arr
                    });
                }
            }
        }

        for (var lbn in linksByNum) {
            if (linksByNum.hasOwnProperty(lbn)) {
                var ln = parseInt(lbn, 10);
                if (!sectionsByNum[ln]) {
                    for (var k = 0; k < linksByNum[ln].length; k++) {
                        result.brokenLinks.push({
                            noteNum: ln,
                            link: linksByNum[ln][k].link
                        });
                    }
                }
            }
        }

        for (var sbn in sectionsByNum) {
            if (sectionsByNum.hasOwnProperty(sbn)) {
                var sn2 = parseInt(sbn, 10);
                if (!linksByNum[sn2]) {
                    var prevLink = null;
                    var nextLink = null;
                    for (var li = 0; li < links.length; li++) {
                        if (links[li].noteNum < sn2) prevLink = links[li];
                        if (links[li].noteNum > sn2 && !nextLink) {
                            nextLink = links[li];
                            break;
                        }
                    }
                    result.orphans.push({
                        noteNum: sn2,
                        section: sectionsByNum[sn2][0],
                        prevLink: prevLink,
                        nextLink: nextLink
                    });
                }
            }
        }

        result.problemsCount = result.duplicates.length +
                               result.orphans.length +
                               result.brokenLinks.length;

        if (result.duplicates.length == 0 &&
            result.brokenLinks.length == 0 &&
            result.orphans.length == 0 &&
            links.length == sections.length &&
            links.length > 0) {
            for (var oi = 0; oi < links.length; oi++) {
                if (links[oi].noteNum != (oi + 1)) {
                    result.orderMismatch = true;
                    break;
                }
            }
        }

        for (var d = 0; d < result.duplicates.length; d++) {
            var dup = result.duplicates[d];
            result.problems.push("Маркер [" + dup.noteNum + "] дублируется — встречается " + dup.count + " раз");
        }
        for (var o = 0; o < result.orphans.length; o++) {
            var orph = result.orphans[o];
            result.problems.push("Текст сноски [" + orph.noteNum + "] не имеет ссылки в тексте");
        }
        for (var b = 0; b < result.brokenLinks.length; b++) {
            var brk = result.brokenLinks[b];
            result.problems.push("Маркер [" + brk.noteNum + "] не имеет текста сноски");
        }

        return result;
    }

    // ==================================================
    // ФУНКЦИЯ: Создание пустых секций
    // ==================================================

    function createEmptySections(analysis, links, sections) {
        var result = { created: [], notesBody: null };

        if (sections.length == 0) return result;

        var notesBody = sections[0].parentBody;
        result.notesBody = notesBody;

        var sortedBroken = [];
        for (var i = 0; i < analysis.brokenLinks.length; i++) {
            sortedBroken.push(analysis.brokenLinks[i].noteNum);
        }
        for (var a = 0; a < sortedBroken.length - 1; a++) {
            for (var b = 0; b < sortedBroken.length - 1 - a; b++) {
                if (sortedBroken[b] > sortedBroken[b + 1]) {
                    var tmp = sortedBroken[b];
                    sortedBroken[b] = sortedBroken[b + 1];
                    sortedBroken[b + 1] = tmp;
                }
            }
        }

        for (var k = 0; k < sortedBroken.length; k++) {
            var num = sortedBroken[k];

            var section = document.createElement("DIV");
            section.className = "section";
            section.setAttribute("id", "n_" + num);

            var titleDiv = document.createElement("DIV");
            titleDiv.className = "title";

            var titleP = document.createElement("P");
            titleP.innerHTML = "" + num;
            titleDiv.appendChild(titleP);
            section.appendChild(titleDiv);

            var emptyP = document.createElement("P");
            section.appendChild(emptyP);

            var insertAfter = null;
            var sectionDivs = notesBody.getElementsByTagName("DIV");
            for (var sd = 0; sd < sectionDivs.length; sd++) {
                var s = sectionDivs[sd];
                if (s.className != "section") continue;
                var sId = s.getAttribute("id") || "";
                var sMatch = sId.match(/^n_(\d+)$/);
                if (sMatch) {
                    var sNum = parseInt(sMatch[1], 10);
                    if (sNum < num) {
                        insertAfter = s;
                    }
                }
            }

            if (insertAfter && insertAfter.nextSibling) {
                notesBody.insertBefore(section, insertAfter.nextSibling);
            } else if (insertAfter) {
                notesBody.appendChild(section);
            } else {
                if (notesBody.firstChild) {
                    notesBody.insertBefore(section, notesBody.firstChild);
                } else {
                    notesBody.appendChild(section);
                }
            }

            try {
                window.external.inflateBlock(emptyP) = true;
            } catch(e) {}

            result.created.push(num);
        }

        return result;
    }

    // ==================================================
    // ФУНКЦИЯ: Отчёт об исправлении
    // ==================================================

    function buildFixReport(links, sections, scriptName, version, elapsedStr, createdSections) {
        var report = "";
        report += "========================================\r\n";
        report += "ОТЧЁТ ОБ ИСПРАВЛЕНИИ НУМЕРАЦИИ СНОСОК\r\n";
        report += "Скрипт \"" + scriptName + "\"\r\n";
        report += "ver. " + version + "\r\n";
        report += "========================================\r\n";
        var now = new Date();
        report += "Дата: " + now.toLocaleDateString() + " " + now.toLocaleTimeString() + "\r\n";
        report += "\r\n";
        report += "Всего маркеров: " + links.length + "\r\n";
        report += "Всего секций: " + sections.length + "\r\n";
        report += "\r\n";

        if (createdSections && createdSections.length > 0) {
            report += "========================================\r\n";
            report += "СОЗДАННЫЕ ПУСТЫЕ СЕКЦИИ (" + createdSections.length + ")\r\n";
            report += "========================================\r\n";
            for (var cs = 0; cs < createdSections.length; cs++) {
                report += "  n_" + createdSections[cs] + " — создана для маркера [" + createdSections[cs] + "]\r\n";
            }
            report += "\r\n";
        }

        report += "========================================\r\n";
        report += "КАРТА ПЕРЕСТАНОВКИ МАРКЕРОВ\r\n";
        report += "(позиция в тексте: старый номер → новый номер)\r\n";
        report += "========================================\r\n";

        var changesCount = 0;
        for (var i = 0; i < links.length; i++) {
            var oldNum = links[i].noteNum;
            var newNum = i + 1;
            if (oldNum != newNum) {
                report += "  Позиция " + newNum + ": маркер [" + oldNum + "] → [" + newNum + "]\r\n";
                changesCount++;
            }
        }
        if (changesCount == 0) {
            report += "  Изменений нет.\r\n";
        }
        report += "\r\n";

        report += "========================================\r\n";
        report += "КАРТА ПЕРЕСТАНОВКИ СЕКЦИЙ\r\n";
        report += "(новый id: старый id)\r\n";
        report += "========================================\r\n";

        var sectionsByNum = {};
        for (var s = 0; s < sections.length; s++) {
            sectionsByNum[sections[s].noteNum] = sections[s];
        }

        for (var l = 0; l < links.length; l++) {
            var oldNumL = links[l].noteNum;
            var newNumL = l + 1;
            if (sectionsByNum[oldNumL]) {
                report += "  n_" + newNumL + " ← n_" + oldNumL + "\r\n";
            } else {
                report += "  n_" + newNumL + " ← (создана пустая)\r\n";
            }
        }
        report += "\r\n";

        report += "========================================\r\n";
        report += "ПОРЯДОК МАРКЕРОВ ДО И ПОСЛЕ\r\n";
        report += "========================================\r\n";
        report += "До (первые 50):\r\n  ";
        for (var k = 0; k < links.length && k < 50; k++) {
            if (k > 0) report += " ";
            report += "[" + links[k].noteNum + "]";
        }
        if (links.length > 50) report += " ...";
        report += "\r\n\r\n";

        report += "После (первые 50):\r\n  ";
        for (var k2 = 0; k2 < links.length && k2 < 50; k2++) {
            if (k2 > 0) report += " ";
            report += "[" + (k2 + 1) + "]";
        }
        if (links.length > 50) report += " ...";
        report += "\r\n\r\n";

        report += "========================================\r\n";
        report += "Время выполнения: " + elapsedStr + " сек.\r\n";
        report += "========================================\r\n";

        return report;
    }

    // ==================================================
    // ФУНКЦИЯ: Определение соседей маркера
    // ==================================================

    function findNeighbors(link, allLinks) {
        var prevNum = -1;
        var nextNum = -1;
        var found = false;

        for (var i = 0; i < allLinks.length; i++) {
            if (allLinks[i].element === link) {
                found = true;
                continue;
            }
            if (!found) {
                prevNum = allLinks[i].noteNum;
            } else if (found && nextNum == -1) {
                nextNum = allLinks[i].noteNum;
            }
        }

        return { prevNum: prevNum, nextNum: nextNum };
    }

    // ==================================================
    // ФУНКЦИЯ: Отчёт о проблемах
    // ==================================================

    function buildReport(analysis, links, sections, scriptName, version) {
        var report = "";
        report += "========================================\r\n";
        report += "ОТЧЁТ О ПРОВЕРКЕ НУМЕРАЦИИ СНОСОК\r\n";
        report += "Скрипт \"" + scriptName + "\"\r\n";
        report += "ver. " + version + "\r\n";
        report += "========================================\r\n";
        var now = new Date();
        report += "Дата: " + now.toLocaleDateString() + " " + now.toLocaleTimeString() + "\r\n";
        report += "\r\n";
        report += "Всего маркеров в тексте: " + analysis.totalLinks + "\r\n";
        report += "Всего примечаний в разделе notes: " + analysis.totalSections + "\r\n";
        report += "\r\n";

        if (analysis.problemsCount == 0) {
            report += "Проблем не обнаружено.\r\n";
            return report;
        }

        report += "========================================\r\n";
        report += "ОБНАРУЖЕННЫЕ ПРОБЛЕМЫ (" + analysis.problemsCount + ")\r\n";
        report += "========================================\r\n\r\n";

        if (analysis.duplicates.length > 0) {
            report += "--- ДУБЛИКАТЫ МАРКЕРОВ ---\r\n\r\n";
            for (var d = 0; d < analysis.duplicates.length; d++) {
                var dup = analysis.duplicates[d];
                report += "Маркер [" + dup.noteNum + "]\r\n";
                report += "Встречается " + dup.count + " раз(а).\r\n\r\n";

                for (var p = 0; p < dup.positions.length; p++) {
                    var pos = dup.positions[p];
                    var neighbors = findNeighbors(pos.link.element, links);
                    report += (p + 1) + "-е вхождение: ";

                    var hasPrev = (neighbors.prevNum != -1);
                    var hasNext = (neighbors.nextNum != -1);

                    if (hasPrev && hasNext) {
                        report += "между [" + neighbors.prevNum + "] и [" + neighbors.nextNum + "]\r\n";
                    } else if (hasPrev && !hasNext) {
                        report += "после [" + neighbors.prevNum + "], в конце текста\r\n";
                    } else if (!hasPrev && hasNext) {
                        report += "в начале текста, перед [" + neighbors.nextNum + "]\r\n";
                    } else {
                        report += "единственный маркер в тексте\r\n";
                    }
                }
                report += "\r\n";

                for (var p2 = 0; p2 < dup.positions.length; p2++) {
                    var pos2 = dup.positions[p2];
                    report += "Вхождение " + (p2 + 1) + ":\r\n";
                    report += getFragment(pos2.link.parentP, fragmentLength) + "\r\n\r\n";
                }

                report += "----------------------------------------\r\n\r\n";
            }
        }

        if (analysis.brokenLinks.length > 0) {
            report += "--- МАРКЕРЫ БЕЗ ТЕКСТА СНОСКИ ---\r\n\r\n";
            for (var b = 0; b < analysis.brokenLinks.length; b++) {
                var brk = analysis.brokenLinks[b];
                report += "Маркер [" + brk.noteNum + "] — нет секции в разделе notes\r\n";
                var neighbors2 = findNeighbors(brk.link.element, links);
                report += "Место в тексте: ";
                if (neighbors2.prevNum != -1 && neighbors2.nextNum != -1) {
                    report += "между [" + neighbors2.prevNum + "] и [" + neighbors2.nextNum + "]\r\n";
                } else if (neighbors2.prevNum != -1) {
                    report += "после [" + neighbors2.prevNum + "], в конце текста\r\n";
                } else if (neighbors2.nextNum != -1) {
                    report += "в начале текста, перед [" + neighbors2.nextNum + "]\r\n";
                } else {
                    report += "единственный маркер в тексте\r\n";
                }
                report += getFragment(brk.link.parentP, fragmentLength) + "\r\n\r\n";
                report += "----------------------------------------\r\n\r\n";
            }
        }

        if (analysis.orphans.length > 0) {
            report += "--- СЕКЦИИ БЕЗ ССЫЛОК В ТЕКСТЕ ---\r\n\r\n";
            for (var o = 0; o < analysis.orphans.length; o++) {
                var orph = analysis.orphans[o];
                report += "Текст сноски [" + orph.noteNum + "] — нет ссылки в тексте\r\n";

                if (orph.prevLink && orph.nextLink) {
                    report += "Предположительное место: между маркером [" +
                              orph.prevLink.noteNum + "] и маркером [" +
                              orph.nextLink.noteNum + "]\r\n";
                } else if (orph.prevLink) {
                    report += "Предположительное место: после маркера [" +
                              orph.prevLink.noteNum + "], в конце текста\r\n";
                } else if (orph.nextLink) {
                    report += "Предположительное место: перед маркером [" +
                              orph.nextLink.noteNum + "], в начале текста\r\n";
                } else {
                    report += "Предположительное место: невозможно определить\r\n";
                }

                report += "Текст сноски [" + orph.noteNum + "] (первые " + fragmentLength + " символов):\r\n";
                report += getSectionBodyText(orph.section.element, fragmentLength) + "\r\n\r\n";
                report += "----------------------------------------\r\n\r\n";
            }
        }

        report += "========================================\r\n";
        report += "КОНЕЦ ОТЧЁТА\r\n";
        report += "========================================\r\n";

        return report;
    }

    // ==================================================
    // ФУНКЦИЯ: Целевой элемент для перехода
    // ==================================================

    function getProblemTarget(problem) {
        if (problem.type == "duplicate") {
            return problem.positions[1].link.element;
        } else if (problem.type == "brokenLink") {
            return problem.link.element;
        } else if (problem.type == "orphan") {
            if (problem.prevLink && problem.nextLink) {
                // Ищем середину между маркерами
                var middle = findMiddlePoint(problem.prevLink, problem.nextLink);
                if (middle) return middle;
                // Fallback — следующий P после prevLink
                if (problem.prevLink.parentP) {
                    var next = problem.prevLink.parentP.nextSibling;
                    while (next && next.nodeType != 1) next = next.nextSibling;
                    if (next) return next;
                    return problem.prevLink.parentP;
                }
            } else if (problem.prevLink && problem.prevLink.parentP) {
                var next2 = problem.prevLink.parentP.nextSibling;
                while (next2 && next2.nodeType != 1) next2 = next2.nextSibling;
                if (next2) return next2;
                return problem.prevLink.parentP;
            } else if (problem.nextLink && problem.nextLink.parentP) {
                var prev = problem.nextLink.parentP.previousSibling;
                while (prev && prev.nodeType != 1) prev = prev.previousSibling;
                if (prev) return prev;
                return problem.nextLink.parentP;
            }
        }
        return null;
    }

    // ==================================================
    // ФУНКЦИЯ: Сообщение перехода
    // ==================================================

    function buildTransitionMessage(problem, problemIndex, totalProblems, links) {
        var msg = "";

        if (problem.type == "duplicate") {
            msg += "Маркер [" + problem.noteNum + "] дублируется в тексте.\r\n\r\n";
            msg += "Выделено второе вхождение маркера [" + problem.noteNum + "] — дубликат.\r\n\r\n";
            var neighbors = findNeighbors(problem.positions[1].link.element, links);
            if (neighbors.prevNum != -1 && neighbors.nextNum != -1) {
                msg += "Оно находится между [" + neighbors.prevNum + "] и [" + neighbors.nextNum + "].\r\n";
            } else if (neighbors.prevNum != -1) {
                msg += "Оно находится после [" + neighbors.prevNum + "], в конце текста.\r\n";
            } else if (neighbors.nextNum != -1) {
                msg += "Оно находится в начале текста, перед [" + neighbors.nextNum + "].\r\n";
            }
        } else if (problem.type == "brokenLink") {
            msg += "Маркер [" + problem.noteNum + "] не имеет текста сноски.\r\n\r\n";
            msg += "Выделен сам маркер [" + problem.noteNum + "] в тексте.\r\n";
        } else if (problem.type == "orphan") {
            msg += "Текст сноски [" + problem.noteNum + "] не имеет ссылки в тексте.\r\n\r\n";
            if (problem.prevLink && problem.nextLink) {
                msg += "Маркер [" + problem.noteNum + "] должен был находиться между\r\n";
                msg += "маркером [" + problem.prevLink.noteNum + "] и маркером [" + problem.nextLink.noteNum + "].\r\n\r\n";
                msg += "Выделен участок примерно в середине текста между этими маркерами —\r\n";
                msg += "там предположительно должно быть место вставки маркера.\r\n";
            } else if (problem.prevLink) {
                msg += "Предыдущий маркер [" + problem.prevLink.noteNum + "] — последний в тексте.\r\n\r\n";
                msg += "Выделен участок после него —\r\n";
                msg += "там предположительно должно быть место вставки маркера.\r\n";
            } else if (problem.nextLink) {
                msg += "Следующий маркер [" + problem.nextLink.noteNum + "] — первый в тексте.\r\n\r\n";
                msg += "Выделен участок перед ним —\r\n";
                msg += "там предположительно должно быть место вставки маркера.\r\n";
            }
        }

        if (totalProblems > 1) {
            msg += "\r\nЭто " + (problemIndex + 1) + "-е проблемное место из " + totalProblems + ".";
        }

        return msg;
    }

    // ==================================================
    // ФУНКЦИЯ: Исправление нумерации
    // ==================================================

    function fixOrderMismatch(links, sections) {
        var result = { fixedLinks: 0, fixedSections: 0 };

        var sectionsByNum = {};
        for (var s = 0; s < sections.length; s++) {
            sectionsByNum[sections[s].noteNum] = sections[s];
        }

        var sectionClones = [];
        for (var i = 0; i < links.length; i++) {
            var oldNum = links[i].noteNum;
            var sec = sectionsByNum[oldNum];
            if (sec) {
                sectionClones.push({
                    oldNum: oldNum,
                    newNum: i + 1,
                    element: sec.element.cloneNode(true)
                });
            }
        }

        for (var l = 0; l < links.length; l++) {
            var link = links[l];
            var newNum = l + 1;
            var newHref = link.href.replace(/#n_\d+$/, "#n_" + newNum);
            link.element.setAttribute("href", newHref);

            var newText = link.linkText.replace(/\[\d+\]/, "[" + newNum + "]");
            link.element.innerHTML = newText;
            result.fixedLinks++;
        }

        var notesBody = sections.length > 0 ? sections[0].parentBody : null;
        if (!notesBody) return result;

        var child = notesBody.firstChild;
        while (child) {
            var nextChild = child.nextSibling;
            if (child.nodeType == 1 && child.className == "section") {
                child.removeNode(true);
            }
            child = nextChild;
        }

        for (var c = 0; c < sectionClones.length; c++) {
            var clone = sectionClones[c];
            var el = clone.element;
            el.setAttribute("id", "n_" + clone.newNum);

            var titleDiv = null;
            var kids = el.childNodes;
            for (var k = 0; k < kids.length; k++) {
                if (kids[k].nodeType == 1 && kids[k].className == "title") {
                    titleDiv = kids[k];
                    break;
                }
            }
            if (titleDiv) {
                var titlePs = titleDiv.getElementsByTagName("P");
                if (titlePs.length > 0) {
                    var oldTitle = titlePs[0].innerHTML || "";
                    var newTitle = oldTitle.replace(/\d+/, clone.newNum);
                    titlePs[0].innerHTML = newTitle;
                }
            }

            notesBody.appendChild(el);
            result.fixedSections++;
        }

        return result;
    }

    // ==================================================
    // ОСНОВНАЯ ЛОГИКА
    // ==================================================

    try {
        window.external.BeginUndoUnit(document, scriptName);

        var links = findAllNoteLinks();
        var sections = findAllNoteSections();

        if (links.length == 0 && sections.length == 0) {
            MsgBox(scriptName + "\r\nver. " + version +
                   "\r\n---------------------------------------\r\n\r\n" +
                   "В документе не найдены сноски (примечания).");
            window.external.EndUndoUnit(document);
            return;
        }

        var analysis = analyzeNotes(links, sections);

        // СЛУЧАЙ А
        if (analysis.problemsCount == 0 && !analysis.orderMismatch) {
            var okMsg = scriptName + "\r\nver. " + version +
                        "\r\n---------------------------------------\r\n\r\n" +
                        "\u2713 Нумерация сносок в порядке!\r\n\r\n" +
                        "Всего маркеров в тексте: " + links.length + "\r\n" +
                        "Всего примечаний в разделе notes: " + sections.length;
            if (showStatistics == 1) MsgBox(okMsg);
            window.external.EndUndoUnit(document);
            return;
        }

        // СЛУЧАЙ Б
        if (analysis.problemsCount == 0 && analysis.orderMismatch) {
            var msgB = scriptName + "\r\nver. " + version +
                       "\r\n---------------------------------------\r\n\r\n" +
                       "АНАЛИЗ СНОСОК:\r\n\r\n" +
                       "\u2022 Всего маркеров в тексте: " + links.length + "\r\n" +
                       "\u2022 Всего примечаний в разделе notes: " + sections.length + "\r\n\r\n" +
                       "ПРОБЛЕМА:\r\n\r\n" +
                       "\u2022 Сбит порядок следования маркеров в тексте\r\n" +
                       "  (например, после [1] идёт [38], вместо [2])\r\n\r\n" +
                       "---------------------------------------\r\n" +
                       "Исправить нумерацию?";

            var shouldFix = (autoFix == 1);
            if (!shouldFix && showStatistics == 1) {
                shouldFix = AskYesNo(msgB);
            }

            if (!shouldFix) {
                var orderReport = buildFixReport(links, sections, scriptName, version, "0,000", null);
                var fixReportResultCancel = writeFixReport(orderReport);

                if (showStatistics == 1) {
                    var cancelMsg = scriptName + "\r\nver. " + version +
                                    "\r\n---------------------------------------\r\n\r\n" +
                                    "Исправление отменено.\r\n\r\n";
                    if (fixReportResultCancel.saved) {
                        cancelMsg += "Отчёт сохранён:\r\n" + fixReportResultCancel.path + "\r\n\r\n";
                    }
                    if (fixReportResultCancel.copied) {
                        cancelMsg += "Карта перестановки скопирована в буфер обмена.";
                    }
                    MsgBox(cancelMsg);
                }

                window.external.EndUndoUnit(document);
                return;
            }

            var fixStart = new Date().getTime();
            var fixResult = fixOrderMismatch(links, sections);
            var fixEnd = new Date().getTime();
            var fixTimeStr = ((fixEnd - fixStart) / 1000).toFixed(3).replace(".", ",");

            var fixReport = buildFixReport(links, sections, scriptName, version, fixTimeStr, null);
            var fixReportResult = writeFixReport(fixReport);

            if (showStatistics == 1) {
                var doneMsg = scriptName + "\r\nver. " + version +
                              "\r\n---------------------------------------\r\n\r\n" +
                              "\u2713 НУМЕРАЦИЯ СНОСОК ИСПРАВЛЕНА\r\n\r\n" +
                              "\u2022 Обновлено маркеров: " + fixResult.fixedLinks + "\r\n" +
                              "\u2022 Перенумеровано примечаний: " + fixResult.fixedSections + "\r\n\r\n";

                if (fixReportResult.saved) {
                    doneMsg += "Отчёт сохранён:\r\n" + fixReportResult.path + "\r\n\r\n";
                }
                if (fixReportResult.copied) {
                    doneMsg += "Отчёт скопирован в буфер обмена.\r\n\r\n";
                }

                doneMsg += "---------------------------------------\r\n";
                doneMsg += "Время выполнения: " + fixTimeStr + " сек.";

                MsgBox(doneMsg);
            }

            window.external.EndUndoUnit(document);
            return;
        }

        // СЛУЧАЙ Г: нехватка секций
        if (analysis.orphans.length == 0 && analysis.brokenLinks.length > 0 && analysis.duplicates.length == 0) {
            var shouldCreate = (createMissingSections == 1);

            var msgG = scriptName + "\r\nver. " + version +
                       "\r\n---------------------------------------\r\n\r\n" +
                       "АНАЛИЗ СНОСОК:\r\n\r\n" +
                       "\u2022 Всего маркеров в тексте: " + links.length + "\r\n" +
                       "\u2022 Всего примечаний в разделе notes: " + sections.length + "\r\n\r\n" +
                       "ПРОБЛЕМА:\r\n\r\n" +
                       "\u2022 Не хватает секций для маркеров: " + analysis.brokenLinks.length + "\r\n\r\n" +
                       "Номера маркеров без секций: ";
            for (var bl = 0; bl < analysis.brokenLinks.length && bl < 20; bl++) {
                if (bl > 0) msgG += ", ";
                msgG += "[" + analysis.brokenLinks[bl].noteNum + "]";
            }
            if (analysis.brokenLinks.length > 20) msgG += " ...";
            msgG += "\r\n\r\n";

            if (createMissingSections == 1) {
                msgG += "Будут созданы пустые секции.\r\n\r\n";
                msgG += "---------------------------------------\r\n";
                msgG += "Создать пустые секции и перенумеровать?";
                if (autoFix != 1 && showStatistics == 1) {
                    shouldCreate = AskYesNo(msgG);
                }
            } else {
                msgG += "---------------------------------------\r\n";
                msgG += "Настройка createMissingSections = 0.\r\n";
                msgG += "Создание секций отключено. Будет показан отчёт.";
                if (showStatistics == 1) MsgBox(msgG);

                var reportG = buildReport(analysis, links, sections, scriptName, version);
                var problemReportG = writeProblemReport(reportG);

                if (showStatistics == 1) {
                    var infoMsgG = scriptName + "\r\nver. " + version +
                                   "\r\n---------------------------------------\r\n\r\n" +
                                   "Для перенумерации не хватает секций.\r\n";
                    if (problemReportG.saved) {
                        infoMsgG += "Отчёт сохранён:\r\n" + problemReportG.path;
                    }
                    if (problemReportG.copied) {
                        infoMsgG += "\r\n\r\nОтчёт скопирован в буфер обмена.";
                    }
                    MsgBox(infoMsgG);
                }
                window.external.EndUndoUnit(document);
                return;
            }

            if (!shouldCreate) {
                var reportG2 = buildReport(analysis, links, sections, scriptName, version);
                var problemReportG2 = writeProblemReport(reportG2);

                if (showStatistics == 1) {
                    var cancelMsgG = scriptName + "\r\nver. " + version +
                                     "\r\n---------------------------------------\r\n\r\n" +
                                     "Создание секций отменено.\r\n";
                    if (problemReportG2.saved) {
                        cancelMsgG += "Отчёт сохранён:\r\n" + problemReportG2.path;
                    }
                    if (problemReportG2.copied) {
                        cancelMsgG += "\r\n\r\nОтчёт скопирован в буфер обмена.";
                    }
                    MsgBox(cancelMsgG);
                }
                window.external.EndUndoUnit(document);
                return;
            }

            var fixStartG = new Date().getTime();
            var createResult = createEmptySections(analysis, links, sections);
            var newSections = findAllNoteSections();
            var fixResultG = fixOrderMismatch(links, newSections);
            var fixEndG = new Date().getTime();
            var fixTimeStrG = ((fixEndG - fixStartG) / 1000).toFixed(3).replace(".", ",");

            var fixReportG = buildFixReport(links, newSections, scriptName, version, fixTimeStrG, createResult.created);
            var fixReportResultG = writeFixReport(fixReportG);

            if (showStatistics == 1) {
                var doneMsgG = scriptName + "\r\nver. " + version +
                               "\r\n---------------------------------------\r\n\r\n" +
                               "\u2713 НУМЕРАЦИЯ СНОСОК ИСПРАВЛЕНА\r\n\r\n" +
                               "\u2022 Создано пустых секций: " + createResult.created.length + "\r\n" +
                               "\u2022 Обновлено маркеров: " + fixResultG.fixedLinks + "\r\n" +
                               "\u2022 Перенумеровано примечаний: " + fixResultG.fixedSections + "\r\n\r\n";

                if (fixReportResultG.saved) {
                    doneMsgG += "Отчёт сохранён:\r\n" + fixReportResultG.path + "\r\n\r\n";
                }
                if (fixReportResultG.copied) {
                    doneMsgG += "Отчёт скопирован в буфер обмена.\r\n\r\n";
                }

                doneMsgG += "---------------------------------------\r\n";
                doneMsgG += "Время выполнения: " + fixTimeStrG + " сек.";

                MsgBox(doneMsgG);
            }

            window.external.EndUndoUnit(document);
            return;
        }

        // СЛУЧАЙ В: другие проблемы (сироты, дубликаты)
        var reportText = buildReport(analysis, links, sections, scriptName, version);

        var analysisMsg = scriptName + "\r\nver. " + version +
                          "\r\n---------------------------------------\r\n\r\n" +
                          "АНАЛИЗ СНОСОК:\r\n\r\n" +
                          "\u2022 Всего маркеров в тексте: " + links.length + "\r\n" +
                          "\u2022 Всего примечаний в разделе notes: " + sections.length + "\r\n\r\n" +
                          "ПРОБЛЕМЫ:\r\n\r\n";

        var showCount = Math.min(analysis.problems.length, maxShowInMsgBox);
        for (var pr = 0; pr < showCount; pr++) {
            analysisMsg += "\u2022 " + analysis.problems[pr] + "\r\n";
        }
        if (analysis.problems.length > maxShowInMsgBox) {
            analysisMsg += "... и еще " + (analysis.problems.length - maxShowInMsgBox) + "\r\n";
        }

        analysisMsg += "\r\n---------------------------------------\r\n";
        analysisMsg += "Всего проблем: " + analysis.problemsCount + "\r\n";
        analysisMsg += "\r\nПереходим примерно в район возможной проблемы...";

        MsgBox(analysisMsg);

        var problemReportResult = writeProblemReport(reportText);

        var allProblems = [];
        for (var di = 0; di < analysis.duplicates.length; di++) {
            var dupI = analysis.duplicates[di];
            allProblems.push({
                type: "duplicate",
                noteNum: dupI.noteNum,
                positions: dupI.positions
            });
        }
        for (var bi = 0; bi < analysis.brokenLinks.length; bi++) {
            var brkI = analysis.brokenLinks[bi];
            allProblems.push({
                type: "brokenLink",
                noteNum: brkI.noteNum,
                link: brkI.link
            });
        }
        for (var oi2 = 0; oi2 < analysis.orphans.length; oi2++) {
            var orphI = analysis.orphans[oi2];
            allProblems.push({
                type: "orphan",
                noteNum: orphI.noteNum,
                section: orphI.section,
                prevLink: orphI.prevLink,
                nextLink: orphI.nextLink
            });
        }

        if (allProblems.length > 0) {
            var firstProblem = allProblems[0];
            var targetElement = getProblemTarget(firstProblem);

            if (targetElement) {
                var scrolled = scrollToElement(targetElement);

                if (scrolled) {
                    var transMsg = scriptName + "\r\nver. " + version +
                                   "\r\n---------------------------------------\r\n\r\n" +
                                   buildTransitionMessage(firstProblem, 0, allProblems.length, links);

                    if (problemReportResult.saved) {
                        transMsg += "\r\n\r\nОтчёт сохранён:\r\n" + problemReportResult.path;
                    }
                    if (problemReportResult.copied) {
                        transMsg += "\r\n\r\nОтчёт скопирован в буфер обмена.";
                    }

                    MsgBox(transMsg);
                }
            }
        }

        window.external.EndUndoUnit(document);

    } catch(e) {
        MsgBox(scriptName + "\r\nver. " + version +
               "\r\n---------------------------------------\r\n\r\n" +
               "Произошла ошибка:\r\n" + e.message);
        try { window.external.EndUndoUnit(document); } catch(e2) {}
    }
}