// ============================================================================
// Скрипт «Ф. И. О. + правка инициалов»
// Версия 1.31

// Скрипт "Ф. И. О. + правка инициалов" является расширенной версией скрипта "Фамилия И. О." за авторством  jurgennt. Engine by ©Sclex.
// Добавления и изменения - stokber +- помощь DeepSeek (декабрь 2026)

// Изменения:
// 1. InputBox заменён на HTML-окно.
// 2. Теперь кроме неразрывных пробелов скрипт при ошибках распознавания кириллицы-латиницы будет подставлять наиболее вероятные исправления. Кроме того, свои варианты исправления можно будет выбрать вручную одним кликом.
// 3. В диалоге появилось еще одно поле для отображения абзаца, в котором в данный момент производятся изменения.
// 4. Буквы кириллицы и латиницы в полях диалога отображаются шрифтом различного цвета.
// 5. Теперь счётчик показывает число реальных замен.
// 6. Кнопкам пропуска и замены присвоены горячие клавиши.
// 7. В начале основного скрипта есть настраиваемая переменная edition, которая определяет, что происходит при нажатии «Прервать»:
// edition = 1 (по умолчанию) — «Прервать» отменяет все замены текущего абзаца (Это повторение поведения предыдущего скрипта). Документ в этом абзаце остаётся как был, а их количество не засчитывается в итоговую статистику.
// edition = 2 — «Прервать» доделывает текущий абзац: уже подтверждённые в нём замены записываются в документ и учитываются в статистике. После этого обработка прекращается.
// В обоих случаях ранее завершённые абзацы остаются изменёнными, и их замены учитываются.
// 8. В начале основного скрипта есть настраиваемая переменная "glava", которая определяет, показывать или нет совпадения вида "Глава IV":
// glava = 0 — не показывать.
// glava = 1 — показывать.
// 9. В регулярные выражения добавлены символы цифр 0 и 3 (как неверно распознанные буквы О (кириллица и латиница) и З (кириллица).
// 10. Из окна диалога можно вызвать Справку с более подробной информацией.

// Скрипт "Ф. И. О. + правка инициалов" ищет и исправляет ошибки кириллицы-латиницы ТОЛЬКО в инициалах с еще НЕ проставленными неразрывными пробелами.

//
// Что нового в 1.25:
//   - переменная edition: 1 — «Прервать» отменяет замены текущего абзаца;
//                          2 — «Прервать» доделывает текущий абзац и выходит;
//   - итоговое сообщение учитывает прерывание: если пользователь нажал
//     «Прервать», показывается «Произведено замен: N» (даже если N=0);
//     «ничего не найдено» — только если совпадений не было ВООБЩЕ.
// ============================================================================

var name = "Ф. И. О. + правка инициалов";
var VersionNumber = "1.31";

var ObrabotkaHistory = true;
var ObrabotkaAnnotation = true;

// Расположение HTML-окна при ПЕРВОМ запуске (пока cookie не создана):
//   0 — по центру окна FBE (center:yes)
//   1 — левый верхний угол монитора (по умолчанию)
var dialogCorner = 1;

// Режим визуализации пробелов в поле «Абзац»:
//   1 — белые inline-block пробелы (для всех regex)
//   3 — вариант 1 + гарантированный «хвост» после re70, если пробела нет в данных
// Должно совпадать с переменной variant в HTML/Ф. И. О. + правка инициалов.htm
var variant = 1;

// ★ Что делает «Прервать»:
//   1 — отменить все замены текущего абзаца и их подсчёт (документ в этом абзаце
//       остаётся как был; count откатывается к значению на входе в абзац)
//   2 — доделать текущий абзац (записать уже подтверждённые замены) и выйти,
//       сохранив их в count
var edition = 1;

// 0 — «Глава IV», «Главе IV», «Главы IV» и подобные (совпадения re70)
//     автоматически пропускаются (с сохранением оригинального текста);
// 1 — обработка как обычно (диалог будет показан).
var glava = 0;

var DIALOG_PATH = "HTML/Ф. И. О. + правка инициалов.htm";

var POS_COOKIE = "initials_pos";

// ==================== COOKIE ====================

function readCookie(cname) {
    try {
        var all = document.cookie || "";
        if (!all) return null;
        var parts = all.split(/;\s*/);
        for (var i = 0; i < parts.length; i++) {
            var eq = parts[i].indexOf("=");
            if (eq > 0) {
                var k = parts[i].substring(0, eq);
                if (k == cname) return decodeURIComponent(parts[i].substring(eq + 1));
            }
        }
    } catch (e) {}
    return null;
}

// Формат cookie: L;T;bX;bY
//   L,T — координаты окна, которые мы передаём в dialogLeft/dialogTop
//   bX,bY — эмпирически откалиброванная рамка окна IE6 (по X и Y)
function loadDialogPos() {
    var s = readCookie(POS_COOKIE);
    if (!s) return null;
    var p = s.split(";");
    if (p.length < 2) return null;
    var L = parseInt(p[0], 10),
        T = parseInt(p[1], 10);
    var bX = (p.length >= 3) ? parseInt(p[2], 10) : 0;
    var bY = (p.length >= 4) ? parseInt(p[3], 10) : 0;
    if (isNaN(L) || isNaN(T)) return null;
    if (isNaN(bX)) bX = 0;
    if (isNaN(bY)) bY = 0;
    if (L < 0 || T < 0) return null;
    return {
        left: L,
        top: T,
        borderX: bX,
        borderY: bY
    };
}

function saveDialogPos(L, T, bX, bY) {
    try {
        if (L < 0) L = 0;
        if (T < 0) T = 0;
        if (isNaN(bX)) bX = 0;
        if (isNaN(bY)) bY = 0;
        var val = L + ";" + T + ";" + bX + ";" + bY;
        var expires = new Date();
        expires.setTime(expires.getTime() + 365 * 24 * 60 * 60 * 1000);
        document.cookie = "initials_pos=" + encodeURIComponent(val) +
            "; expires=" + expires.toUTCString() + "; path=/";
    } catch (e) {}
}

// ==================== ПОДСВЕТКА В РЕДАКТОРЕ FBE ====================
function highlightMatch(ptr, matchText) {
    if (!ptr || !matchText) return false;
    try {
        var clean = matchText;
        clean = clean.replace(/&nbsp;/g, ' ').replace(/&#160;/g, ' ')
            .replace(/&lt;/g, '<').replace(/&gt;/g, '>').replace(/&amp;/g, '&');
        var range = document.body.createTextRange();
        range.moveToElementText(ptr);
        if (range.findText(clean)) {
            range.select();
            return true;
        }
        range.moveToElementText(ptr);
        if (range.findText(matchText)) {
            range.select();
            return true;
        }
    } catch (e) {}
    return false;
}

// ==================== ГЛАВНАЯ ФУНКЦИЯ ====================

function Run() {
    var nbspChar, nbspEntity;
    try {
        nbspChar = window.external.GetNBSP();
        nbspEntity = (nbspChar.charCodeAt(0) == 160) ? "&nbsp;" : nbspChar;
    } catch (e) {
        nbspChar = String.fromCharCode(160);
        nbspEntity = "&nbsp;";
    }

    // переменная для исключения сочетаний вида "XX век" для re_70:
    var vek = "(?![ " + nbspEntity + "](?:(?:вв\\\.|в\\\.|ст\\\.)|(?:(?:столетие|столетии|столетию|столетия|столетием|съездом|съезда|съезде|съезду|съезд|веком|века|веке|веку|век)[^а-яё])))";

    // -------- Алфавитные карты для автоконверсии enLat --------
    var ALPHA_RU2EN = {
        'А': 'A',
        'В': 'B',
        'С': 'C',
        'Е': 'E',
        'Н': 'H',
        'К': 'K',
        'М': 'M',
        'О': 'O',
        'Р': 'P',
        'Т': 'T',
        'Х': 'X',
        'У': 'Y',
        'а': 'a',
        'с': 'c',
        'е': 'e',
        'о': 'o',
        'р': 'p',
        'х': 'x',
        'у': 'y',
        'к': 'k',
        'м': 'm',
        '0': 'O'
    };
    var ALPHA_EN2RU = {
        'A': 'А',
        'B': 'В',
        'C': 'С',
        'E': 'Е',
        'H': 'Н',
        'K': 'К',
        'M': 'М',
        'O': 'О',
        'P': 'Р',
        'T': 'Т',
        'X': 'Х',
        'Y': 'У',
        'a': 'а',
        'c': 'с',
        'e': 'е',
        'o': 'о',
        'p': 'р',
        'x': 'х',
        'y': 'у',
        'k': 'к',
        'm': 'м',
        '0': 'О',
        '3': 'З'
    };

    function xlatText(t, map) {
        var o = "";
        for (var i = 0; i < t.length; i++) {
            var c = t.charAt(i),
                r = map[c];
            o += (r === undefined ? c : r);
        }
        return o;
    }

    function autoAlphabet(text) {
        var en = 0,
            ru = 0;
        for (var i = 0; i < text.length; i++) {
            var c = text.charAt(i);
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) en++;
            else if ((c >= 'А' && c <= 'я') || c == 'Ё' || c == 'ё') ru++;
        }
        if (en === 0 && ru === 0) return text;
        if (en >= ru) return xlatText(text, ALPHA_RU2EN);
        return xlatText(text, ALPHA_EN2RU);
    }

    // ==================== РЕГУЛЯРНЫЕ ВЫРАЖЕНИЯ ====================
    // тройные инициалы "до":
    var re10 = new RegExp("^(.*?[^А-яЁёA-z;0-9]){0,1}([А-ЯЁA-Z03][а-яёa-z]{0,1})(\\\.\\\s{0,1})([А-ЯЁA-Z03][а-яёa-z]{0,1})(\\\.\\\s{0,1})([А-ЯЁA-Z03][а-яёa-z]{0,1})(\\\.\\\s{0,1})([А-ЯЁA-Z03][А-яЁёA-z]+)(.*?)$", "g");
    // двойные инициалы "до":
    var re20 = new RegExp("^(.*?[^А-яЁёA-z;0-9]){0,1}([А-ЯЁA-Z03][а-яёa-z]{0,1})(\\\.\\\s{0,1})([А-ЯЁA-Z03][а-яёa-z]{0,1})(\\\.(\\\s|" + nbspEntity + "){0,1})([А-ЯЁA-Z03][А-яёA-z]+)(.*?)$", "g");
    // одинарные инициалы "до":
    var re30 = new RegExp("^(.*?[^А-яЁёA-z;0-9]){0,1}([А-ЯЁA-Z03][а-яёa-z]{0,1})(\\\.\\\s{0,1})([А-ЯЁA-Z03][А-яёA-z]+)(.*?)$", "g");
    // тройные инициалы "после":
    var re40 = new RegExp("^(.*?[^А-яЁёA-z]){0,1}([А-ЯЁA-Z03][а-яёa-z]+) ([А-ЯЁA-Z03][а-яёa-z]{0,1})(\\\.\\\s{0,1})([А-ЯЁA-Z03][а-яёa-z]{0,1})(\\\.\\\s{0,1})([А-ЯЁA-Z03][а-яёa-z]{0,1})\\\.([^&].*?){0,1}$", "g");
    // двойные инициалы "после":
    var re50 = new RegExp("^(.*?[^А-яЁёA-z]){0,1}([А-ЯЁA-Z03][а-яёa-z]+) ([А-ЯЁA-Z03][а-яёa-z]{0,1})(\\\.\\\s{0,1})([А-ЯЁA-Z03][а-яёa-z]{0,1})\\\.([^&].*?){0,1}$", "g");
    // одинарные инициалы "после"
    var re60 = new RegExp("^(.*?[^А-яЁёA-z]){0,1}([А-ЯЁA-Z03][а-яёa-z]+) ([А-ЯЁA-Z03][а-яёa-z]{0,1})\\.([^&].*?){0,1}$", "g");
    // "Екатерины-Людовики":
    var re70 = new RegExp("^(.*?[^А-яЁёA-z\\\d]){0,1}([А-ЯA-Z][а-яёa-z]+) ([IVX]+" + vek + ")([^А-ЯЁа-яёA-Za-z\\\d–—-].*?){0,1}$", "g");

    var HL = "background:#ff0;";
    var TYPES = [{
            re: re10,
            enLat: 1,
            vv: "$2$3$4$5$6$7$8",
            vvv: "$8",
            suggest: "$2." + nbspChar + "$4." + nbspChar + "$6." + nbspChar + "$8",
            yesPre: "$1",
            yesSuf: "$9",
            noPre: "$1$2$3$4$5$6$7",
            noSuf: "$9",
            hl: "$1<span style=\"" + HL + "\">$2$3$4$5$6$7$8</span>$9"
        },
        {
            re: re20,
            enLat: 1,
            vv: "$2$3$4$5$7",
            vvv: "$7",
            suggest: "$2." + nbspChar + "$4." + nbspChar + "$7",
            yesPre: "$1",
            yesSuf: "$8",
            noPre: "$1$2$3$4$5",
            noSuf: "$8",
            hl: "$1<span style=\"" + HL + "\">$2$3$4$5$7</span>$8"
        },
        {
            re: re30,
            enLat: 1,
            vv: "$2$3$4",
            vvv: "$4",
            suggest: "$2." + nbspChar + "$4",
            yesPre: "$1",
            yesSuf: "$5",
            noPre: "$1$2$3",
            noSuf: "$5",
            hl: "$1<span style=\"" + HL + "\">$2$3$4</span>$5"
        },
        {
            re: re40,
            enLat: 1,
            vv: "$2 $3$4$5$6$7.",
            vvv: "$2",
            suggest: "$2" + nbspChar + "$3." + nbspChar + "$5." + nbspChar + "$7.",
            yesPre: "$1",
            yesSuf: "$8",
            noPre: "$1",
            noSuf: " $3$4$5$6$7.$8",
            hl: "$1<span style=\"" + HL + "\">$2 $3$4$5$6$7.</span>$8"
        },
        {
            re: re50,
            enLat: 1,
            vv: "$2 $3$4$5.",
            vvv: "$2",
            suggest: "$2" + nbspChar + "$3." + nbspChar + "$5.",
            yesPre: "$1",
            yesSuf: "$6",
            noPre: "$1",
            noSuf: " $3$4$5.$6",
            hl: "$1<span style=\"" + HL + "\">$2 $3$4$5.</span>$6"
        },
        {
            re: re60,
            enLat: 1,
            vv: "$2 $3.",
            vvv: "$2",
            suggest: "$2" + nbspChar + "$3.",
            yesPre: "$1",
            yesSuf: "$4",
            noPre: "$1",
            noSuf: " $3.$4",
            hl: "$1<span style=\"" + HL + "\">$2 $3.</span>$4"
        },
        {
            re: re70,
            enLat: 0,
            vv: "$2 $3",
            vvv: "$2 $3",
            suggest: "$2" + nbspChar + "$3",
            yesPre: "$1",
            yesSuf: "$4",
            noPre: "$1",
            noSuf: "$4",
            hl: "$1<span style=\"" + HL + "\">$2 $3</span>$4"
        }
    ];

    var re_fin1 = new RegExp("col1\u00A6[0-9]+\u00A6", "g");
    var re_fin2 = new RegExp("col2\u00A6[0-9]+\u00A6", "g");

    var Ts = new Date().getTime();
    var TimeStr = 0;
    var count = 0;
    var Col = new Object();
    var xCol = new Object();
    var NoCol = new Object();
    var YesCol = new Object();
    var k = 0;
    var s = "";
    var wasInterrupted = false; // ★ true, если пользователь нажимал «Прервать»

    // ==================== ДИАЛОГ ====================
    function showDialog(defaultValue, original, paragraphHTML) {
        var saved = loadDialogPos();
        var L = -1,
            T = -1,
            bX = 0,
            bY = 0;

        if (saved) {
            L = saved.left;
            T = saved.top;
            bX = saved.borderX;
            bY = saved.borderY;
        } else if (dialogCorner == 1) {
            L = 0;
            T = 0;
        }

        var opts;
        if (L >= 0 && T >= 0) {
            opts = "dialogLeft:" + L + "px;dialogTop:" + T + "px;" +
                "dialogWidth:580px;dialogHeight:340px;" +
                "resizable:no;status:no;help:no;scroll:no";
        } else {
            opts = "dialogWidth:580px;dialogHeight:340px;center:yes;" +
                "resizable:no;status:no;help:no;scroll:no";
        }

        var args = {
            defaultValue: defaultValue || "",
            original: original || "",
            paragraph: paragraphHTML || "",
            counter: count,
            dialogLeft: L,
            dialogTop: T,
            borderX: bX,
            borderY: bY,
            variant: variant
        };

        var r = null;
        try {
            r = window.showModalDialog(DIALOG_PATH, args, opts);
        } catch (e) {
            try {
                alert("Не удалось открыть диалог:\n" + DIALOG_PATH + "\n\n" + (e.message || e));
            } catch (e2) {}
            r = null;
        }
        if (!r) r = {
            action: "stop",
            value: ""
        };

        // Калибровка рамки IE6 + уточнение позиции (защита от «ползучести»).
        if (typeof r.actualLeft === "number" && r.actualLeft >= 0 &&
            typeof r.dlgLeft === "number" && r.dlgLeft >= 0 &&
            typeof r.actualTop === "number" && r.actualTop >= 0 &&
            typeof r.dlgTop === "number" && r.dlgTop >= 0) {
            if (r.action == "stop" && bX == 0 && bY == 0) {
                return r;
            }
            if (bX == 0 && bY == 0) {
                bX = r.actualLeft - r.dlgLeft;
                bY = r.actualTop - r.dlgTop;
                if (bX < 0 || bX > 30) bX = 0;
                if (bY < 0 || bY > 60) bY = 0;
            } else {
                var realBX = r.actualLeft - r.dlgLeft;
                var realBY = r.actualTop - r.dlgTop;
                if (realBX >= 0 && realBX <= 30) bX = realBX;
                if (realBY >= 0 && realBY <= 60) bY = realBY;
            }
            var newL = r.actualLeft - bX;
            var newT = r.actualTop - bY;
            if (newL < 0) newL = 0;
            if (newT < 0) newT = 0;
            if (newL > 5000) newL = L;
            if (newT > 5000) newT = T;
            saveDialogPos(newL, newT, bX, bY);
        }

        return r;
    }

    // ==================== ОБРАБОТКА ОДНОГО АБЗАЦА ====================
    function HandleP(ptr) {
        s = ptr.innerHTML;

        if (s.search(re10) == -1 && s.search(re20) == -1 && s.search(re30) == -1 &&
            s.search(re40) == -1 && s.search(re50) == -1 && s.search(re60) == -1 &&
            s.search(re70) == -1) return false;

        GoTo(ptr);

        // ★ Счётчик на входе в абзац — для edition=1 (откат при «Прервать»)
        var countBefore = count;

        function restoreTemp(str) {
            for (var z = 0; z < k; z++) {
                var val = Col[z];
                var re = new RegExp((z < 10 ? "col1\u00A6(" : "col2\u00A6(") + z + ")\u00A6", "g");
                (function(v) {
                    str = str.replace(re, function() {
                        return v;
                    });
                })(val);
            }
            return str;
        }

        while (true) {
            var handled = false;
            for (var t = 0; t < TYPES.length; t++) {
                var T = TYPES[t];
                if (s.search(T.re) == -1) continue;
                handled = true;

                var vv = s.replace(T.re, T.vv);
                var vvv = s.replace(T.re, T.vvv);
                var v = s.replace(T.re, T.suggest);
                if (T.enLat == 1) v = autoAlphabet(v);
                var ph = "col" + (k < 10 ? "1" : "2") + "\u00A6" + k + "\u00A6";

                // ★ glava = 0: тихо пропускать «Глава IV», «Глава I.», «Главе IV» и т.п.
                //   Проверяем все типы, которые могут ловить «Глава N»:
                //   re50 (TYPES[4], двойные после), re60 (TYPES[5], одинарные после),
                //   re70 (TYPES[6], «Пётр I»).
                if (glava == 0 && (T === TYPES[4] || T === TYPES[5] || T === TYPES[6]) &&
                    /^Глав[аеыоу]/i.test(vv)) {
                    Col[k] = vvv;
                    xCol[k] = vvv;
                    s = s.replace(T.re, T.noPre + ph + T.noSuf);
                    k++;
                    break;
                }

                if (NoCol[vv] == true) {
                    Col[k] = vvv;
                    xCol[k] = vvv;
                    s = s.replace(T.re, T.noPre + ph + T.noSuf);
                    k++;
                    break;
                }
                if (YesCol[vv] != null) {
                    Col[k] = YesCol[vv];
                    xCol[k] = vvv;
                    s = s.replace(T.re, T.yesPre + ph + T.yesSuf);
                    k++;
                    count++;
                    break;
                }

                var preview = restoreTemp(s.replace(T.re, T.hl));

                if (variant == 3 && T === TYPES[6]) {
                    if (preview.length >= 7 && preview.substr(preview.length - 7) === "</span>") {
                        preview += '<span style="display:inline-block;width:6px;height:16px"></span>';
                    }
                }

                highlightMatch(ptr, vv);
                var r = showDialog(v, vv, preview);

                if (r.action == "stop") {
                    wasInterrupted = true;
                    if (edition == 1) {
                        // ★ edition=1: отменить все замены текущего абзаца и их подсчёт
                        count = countBefore;
                        return "exit";
                    } else {
                        // ★ edition=2: доделать текущий абзац — записать уже подтверждённые
                        //   замены этого абзаца и выйти, сохранив их в count
                        if (s.search(re_fin1) != -1 || s.search(re_fin2) != -1) {
                            for (var z = 0; z < k; z++) {
                                var val = Col[z];
                                var re = new RegExp((z < 10 ? "col1\u00A6(" : "col2\u00A6(") + z + ")\u00A6", "g");
                                (function(v) {
                                    s = s.replace(re, function() {
                                        return v;
                                    });
                                })(val);
                            }
                            k = 0;
                        }
                        ptr.innerHTML = s;
                        return "exit";
                    }
                }

                if (r.action == "yes" || r.action == "yesAll") {
                    if (r.action == "yesAll") YesCol[vv] = r.value;
                    Col[k] = r.value;
                    xCol[k] = vvv;
                    s = s.replace(T.re, T.yesPre + ph + T.yesSuf);
                    k++;
                    count++;
                } else if (r.action == "skip") {
                    Col[k] = vvv;
                    xCol[k] = vvv;
                    s = s.replace(T.re, T.noPre + ph + T.noSuf);
                    k++;
                } else if (r.action == "skipAll") {
                    NoCol[vv] = true;
                    Col[k] = vvv;
                    xCol[k] = vvv;
                    s = s.replace(T.re, T.noPre + ph + T.noSuf);
                    k++;
                }
                break;
            }
            if (!handled) break;
        }

        if (s.search(re_fin1) != -1 || s.search(re_fin2) != -1) {
            for (var z = 0; z < k; z++) {
                var val = Col[z];
                var re = new RegExp((z < 10 ? "col1\u00A6(" : "col2\u00A6(") + z + ")\u00A6", "g");
                (function(v) {
                    s = s.replace(re, function() {
                        return v;
                    });
                })(val);
            }
            k = 0;
        }

        ptr.innerHTML = s;
        return true;
    }

    // ==================== ОБХОД ДОКУМЕНТА ====================
    try {
        window.external.BeginUndoUnit(document, "«Ф. И. О. + правка инициалов»");
    } catch (e) {}

    var body = document.getElementById("fbw_body");
    if (!body) {
        MsgBox("Не найден фрагмент документа #fbw_body.\n" +
            "Установите курсор в текст книги и запустите скрипт снова.");
        return;
    }

    var tr = null;
    try {
        tr = document.selection.createRange();
    } catch (e) {
        tr = null;
    }
    if (!tr) {
        MsgBox("Не удалось определить позицию курсора в тексте.\n" +
            "Щёлкните в тексте книги и запустите скрипт снова.");
        try {
            window.external.EndUndoUnit(document);
        } catch (e) {}
        return;
    }
    tr.collapse();
    var ptr = tr.parentElement();
    if (!ptr || !body.contains(ptr)) {
        MsgBox("Курсор находится вне обрабатываемого фрагмента книги.\n" +
            "Щёлкните в тексте книги и запустите скрипт снова.");
        try {
            window.external.EndUndoUnit(document);
        } catch (e) {}
        return;
    }
    var ptr2 = ptr;
    while (ptr2 && ptr2.nodeName != "BODY" && ptr2.nodeName != "P") ptr2 = ptr2.parentNode;
    if (ptr2 && ptr2.nodeName == "P") ptr = ptr2;

    var ProcessingEnding = false;
    var SaveNext;
    while (!ProcessingEnding && ptr) {
        SaveNext = ptr;
        if (SaveNext.firstChild != null && SaveNext.nodeName != "P" &&
            !(SaveNext.nodeName == "DIV" &&
                ((SaveNext.className == "history" && !ObrabotkaHistory) ||
                    (SaveNext.className == "annotation" && !ObrabotkaAnnotation)))) {
            SaveNext = SaveNext.firstChild;
        } else {
            while (SaveNext && SaveNext != body && SaveNext.nextSibling == null) {
                SaveNext = SaveNext.parentNode;
                if (SaveNext == body) ProcessingEnding = true;
            }
            if (SaveNext && SaveNext != body) SaveNext = SaveNext.nextSibling;
        }
        if (ptr.nodeName == "P")
            if (HandleP(ptr) == "exit") break;
        ptr = SaveNext;
    }

    try {
        window.external.EndUndoUnit(document);
    } catch (e) {}

    // ==================== ИТОГИ ====================
    var Tf = new Date().getTime();
    var Thour = Math.floor((Tf - Ts) / 3600000);
    var Tmin = Math.floor((Tf - Ts) / 60000 - Thour * 60);
    var Tsec = Math.ceil((Tf - Ts) / 1000 - Tmin * 60 - Thour * 3600);
    var Tsec1 = Math.ceil(10 * ((Tf - Ts) / 1000 - Tmin * 60)) / 10;
    var Tsec2 = Math.ceil(100 * ((Tf - Ts) / 1000 - Tmin * 60)) / 100;
    var Tsec3 = Math.ceil(1000 * ((Tf - Ts) / 1000 - Tmin * 60)) / 1000;
    if (Tsec3 < 1 && Tmin < 1) TimeStr = Tsec3 + " сек";
    else if (Tsec2 < 10 && Tmin < 1) TimeStr = Tsec2 + " сек";
    else if (Tsec1 < 30 && Tmin < 1) TimeStr = Tsec1 + " сек";
    else if (Tmin < 1) TimeStr = Tsec + " сек";
    else if (Tmin >= 1 && Thour < 1) TimeStr = Tmin + " мин " + Tsec + " с";
    else TimeStr = Thour + " ч " + Tmin + " мин " + Tsec + " с";

    // ★ Итоговое сообщение:
    //   - count == 0 и НЕ было «Прервать» → «ничего не найдено»;
    //   - count == 0 и было «Прервать»    → «Произведено замен: 0» (прерывание);
    //   - count > 0                        → «Произведено замен: N».
    if (count == 0 && !wasInterrupted) {
        MsgBox(' «' + name + '» v' + VersionNumber + ' \t \n\n' +
            ' От позиции курсора до конца документа ничего не найдено.\n\n' +
            ' Время: ' + TimeStr + '.\n');
    } else {
        MsgBox(' «' + name + '» v' + VersionNumber + ' \t \n\n' +
            ' Произведено замен: ' + count + '\n\n' +
            ' Время: ' + TimeStr + '.\n');
    }
}