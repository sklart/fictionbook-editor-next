// Название: «Разделить несколько слипшихся абзацев стиха на строки» для редактора FBE
// version 3.5
// Идея - TaKir
// Реализация - DeepSeek, TaKir

// Скрипт предназначен для разбивки нескольких длинных выделенных абзацев, 
// на короткие строки по типичным признакам похожести строк на стихи.
// Учитываются заглавные буквы, знаки препинания внутри исходного абзаца,
// а также определенный набор слов и частей речи, написанных с заглавной буквы.

// При выделении всего документа (CTRL+A) - тоже разбивает (удобно для сборников стихов без прозы)

//  Учитывается комплекс признаков "похожести" на стихи:
// Длина строк
// Небольшой перечень слов, которые бывают с заглавной буквы (обычно) только в начале фразы
// Слова из словаря (POETIC_BREAK_WORDS) после пробела
// Знак препинания + пробел + Заглавная буква
// Строчная буква + пробел + Заглавная буква
// Длины строк не должны сильно отличаться (максимально - 2,5-4 раз)
// Исключаются из обработки:
// Пустые строки
// Очень короткие абзацы (< 10 символов без форматирования)
// Недлинные абзацы, набранные КАПСом
// Поддержка отмены действий (Ctrl+Z)

// version 3.4, 15.12.2025
// 14.12.2026 — sklart. Исправлено смещение границ строк после сносок и сущностей, связанное с PVS-Studio (V7009, L3-048).
//======================================

// Получаем символ неразрывного пробела из настроек FBE
var nbspEntity;
try {
    var nbspChar = window.external.GetNBSP();
    if (nbspChar.charCodeAt(0) == 160) {
        nbspEntity = "&nbsp;";
    } else {
        nbspEntity = nbspChar;
    }
} catch(e) {
    nbspEntity = "&nbsp;";
}

// Словарь коротких слов и паттернов для разбивки - ПОЛНАЯ ВЕРСИЯ
var POETIC_BREAK_WORDS = [
    // Местоимения
    "Я", "Ты", "Он", "Она", "Оно", "Они", "Мы", "Вы",
    
    // Притяжательные местоимения
    "Мой", "Моя", "Моё", "Мои",
    "Твой", "Твоя", "Твоё", "Твои",
    "Наш", "Наша", "Наше", "Наши",
    "Свой", "Своя", "Своё", "Свои",
    "Ваш", "Ваша", "Ваше", "Ваши",
    "Его", "Её", "Их",
    
    // Дательные местоимения
    "Мне", "Тебе", "Ему", "Ей", "Нам", "Вам", "Им",
    
    // Предлоги и союзы (короткие)
    "С", "Со", "В", "Во", "К", "Ко", "На", "За", "Из", "От", "До", "По", 
    "О", "Об", "Обо", "У", "При", "Про", "Без", "Сквозь", "Через", "Меж", "Между",
    
    // Союзы
    "Да", "Но", "А", "И", "Или", "Ли", "Не", "Ни", "То", "Же",
    "Чтоб", "Чтобы", "Как", "Что", "Чем", "Бы", "Вот",
    
    // Вопросительные и указательные слова
    "Кто", "Что", "Чей", "Чья", "Чьё", "Чьи",
    "Какой", "Какая", "Какое", "Какие",
    "Который", "Которая", "Которое", "Которые",
    "Сколько", "Столько",
    
    // Наречия места
    "Тут", "Там", "Здесь", "Везде", "Нигде", "Всюду",
    "Далеко", "Близко", "Высоко", "Низко", "Глубоко",
    "Справа", "Слева", "Сверху", "Снизу", "Внутри", "Снаружи",
    "Впереди", "Позади", "Вокруг", "Вблизи", "Вдали",
    
    // Наречия времени
    "Сейчас", "Теперь", "Тогда", "Всегда", "Никогда", "Иногда",
    "Часто", "Редко", "Скоро", "Поздно", "Рано",
    "Сегодня", "Завтра", "Вчера", "Утром", "Вечером", "Ночью",
    "Сразу", "Скоро", "Долго", "Быстро", "Медленно",
    
    // Наречия меры и степени
    "Мало", "Много", "Совсем", "Слишком", "Довольно", "Весьма",
    "Совершенно", "Абсолютно", "Полностью", "Чуть", "Еле", "Едва",
    "Сильно", "Слабо", "Тихо", "Громко", "Ясно", "Темно",
    "Холодно", "Жарко", "Тепло", "Сыро", "Сухо",
    
    // Наречия образа действия
    "Быстро", "Медленно", "Тихо", "Громко", "Ярко", "Тускло",
    "Легко", "Тяжело", "Просто", "Сложно", "Прямо", "Криво",
    "Ровно", "Косо", "Смело", "Трусливо", "Умно", "Глупо",
    "Красиво", "Некрасиво", "Весело", "Грустно", "Серьезно", "Шутя",
    
    // Неопределенные местоимения и наречия (с дефисами)
    "Кто-то", "Что-то", "Чей-то", "Какой-то", "Который-то",
    "Кто-нибудь", "Что-нибудь", "Чей-нибудь", "Какой-нибудь",
    "Кто-либо", "Что-либо", "Чей-либо", "Какой-либо",
    "Кое-кто", "Кое-что", "Кое-какой",
    "Некто", "Нечто", "Некий",
    
    // Наречия с дефисами
    "Куда-то", "Куда-нибудь", "Куда-либо",
    "Где-то", "Где-нибудь", "Где-либо",
    "Когда-то", "Когда-нибудь", "Когда-либо",
    "Как-то", "Как-нибудь", "Как-либо",
    "Откуда-то", "Откуда-нибудь", "Откуда-либо",
    "Почему-то", "Почему-нибудь", "Почему-либо",
    "Зачем-то", "Зачем-нибудь", "Зачем-либо",
    "Отчего-то", "Отчего-нибудь", "Отчего-либо",
    
    // Слова с большой буквы в начале предложения
    "Раз", "Пусть", "Хоть", "Если", "Когда", "Где", "Куда", "Откуда", "Почему", "Зачем",
    "Вдруг", "Внезапно", "Словно", "Будто", "Точно", "Прямо",
    "Ведь", "Хоть", "Даже", "Только", "Лишь", "Едва",
    
    // Частицы
    "Неужели", "Разве", "Вряд", "Едва", "Еле",
    "Пожалуй", "Пускай", "Будто", "Мол", "Дескать",
    
    // Числительные (прописные)
    "Один", "Два", "Три", "Четыре", "Пять",
    "Первым", "Вторым", "Третьим",
    "Однажды", "Дважды", "Трижды",
    
    // Глаголы в повелительном наклонении
    "Смотри", "Слушай", "Иди", "Беги", "Пой", "Плачь", "Смейся",
    "Дай", "Возьми", "Брось", "Оставь", "Забудь", "Помни",
    "Жди", "Зови", "Лети", "Плыви", "Стой", "Лежи",
    
    // Отрицания
    "Нет", "Никак", "Ничуть", "Нисколько", "Нимало",
    
    // Восклицания и междометия
    "О", "Ах", "Ох", "Эх", "Ух", "Ай", "Ой", "Эй",
    "Господи", "Боже", "Черт", "Черт возьми",
    
    // Слова состояния
    "Жаль", "Стыдно", "Страшно", "Весело", "Грустно",
    "Трудно", "Легко", "Можно", "Нельзя", "Надо", "Нужно",
    
    // Сравнения
    "Будто", "Словно", "Точно", "Прямо", "Ровно",
    
    // Вводные слова
    "Кажется", "Пожалуй", "Верно", "Наверно", "Наверное",
    "Конечно", "Безусловно", "Возможно", "Вероятно"
];

function trimString(str) {
    if (!str) return "";
    return str.replace(/^\s+|\s+$/g, '');
}

function isUpperCase(character) {
    return (character >= 'А' && character <= 'Я') || (character >= 'A' && character <= 'Z');
}

function normalizeVerseCharacter(character) {
    if (character == "\u00AD") return "";
    if (character == "\u00A0" || character == nbspEntity ||
        character == "□" || character == "▫" || character == "◦") return " ";
    return character;
}

// PVS-Studio (L3-048): разметка и координаты берутся из одних узлов DOM.
// Сноска целиком остаётся в текущей строке и не занимает позиции при поиске границ.
function isVerseFootnote(node) {
    if (node.nodeType != 1 || node.nodeName != "A") return false;
    var href = node.getAttribute("l:href") || node.getAttribute("href", 2) || "";
    return node.className == "note" || href.indexOf("#n_") == 0 || href.indexOf("#_") == 0;
}

function readVerseText(node) {
    if (isVerseFootnote(node)) return "";
    var text = "";
    if (node.nodeType == 3) {
        for (var i = 0; i < node.nodeValue.length; i++) {
            text += normalizeVerseCharacter(node.nodeValue.charAt(i));
        }
    } else if (node.nodeType == 1) {
        for (var j = 0; j < node.childNodes.length; j++) {
            text += readVerseText(node.childNodes[j]);
        }
    }
    return text;
}

function findBreakPositions(plainText, lines) {
    var positions = [];
    var offset = 0;
    for (var i = 0; i < lines.length; i++) {
        var start = plainText.indexOf(lines[i], offset);
        if (start < 0) return [];
        if (i > 0) positions.push(start);
        offset = start + lines[i].length;
    }
    return positions;
}

function splitVerseParagraph(paragraph, positions) {
    var parts = [paragraph.cloneNode(false)];
    var line = 0;
    var offset = 0;
    var nextBreak = 0;

    function startLine() {
        var part = paragraph.cloneNode(false);
        part.removeAttribute("id");
        parts.push(part);
        line++;
    }

    function target(parent) {
        if (!parent) return parts[line];
        if (parent.line != line) {
            var copy = parent.node.cloneNode(false);
            if (parent.line >= 0) copy.removeAttribute("id");
            target(parent.parent).appendChild(copy);
            parent.copy = copy;
            parent.line = line;
        }
        return parent.copy;
    }

    function copyText(node, parent) {
        var value = node.nodeValue;
        var start = 0;
        for (var i = 0; i < value.length; i++) {
            var length = normalizeVerseCharacter(value.charAt(i)).length;
            if (length && nextBreak < positions.length && offset >= positions[nextBreak]) {
                if (start < i) target(parent).appendChild(document.createTextNode(value.substring(start, i)));
                do { nextBreak++; } while (nextBreak < positions.length && offset >= positions[nextBreak]);
                startLine();
                start = i;
            }
            offset += length;
        }
        if (start < value.length) target(parent).appendChild(document.createTextNode(value.substring(start)));
    }

    function copyNode(node, parent) {
        if (node.nodeType == 3) {
            copyText(node, parent);
        } else if (node.nodeType == 1 && node.nodeName != "A" && node.childNodes.length) {
            var entry = { node: node, parent: parent, line: -1 };
            for (var i = 0; i < node.childNodes.length; i++) {
                copyNode(node.childNodes[i], entry);
            }
        } else {
            // Ссылки и нетекстовые узлы переносятся целиком.
            target(parent).appendChild(node.cloneNode(true));
            offset += readVerseText(node).length;
        }
    }

    for (var i = 0; i < paragraph.childNodes.length; i++) {
        copyNode(paragraph.childNodes[i], null);
    }
    return parts;
}

function getNextWord(text, startPos) {
    var word = "";
    for (var i = startPos; i < text.length; i++) {
        var character = text.charAt(i);
        if (character == ' ' || character == ',' || character == '.' || character == '!' || character == '?') {
            break;
        }
        word += character;
    }
    return word;
}

function isPoeticBreakWord(word) {
    var upperWord = word.toUpperCase();
    
    for (var i = 0; i < POETIC_BREAK_WORDS.length; i++) {
        if (upperWord == POETIC_BREAK_WORDS[i].toUpperCase()) {
            return true;
        }
    }
    
    var hasDash = false;
    for (var d = 0; d < word.length; d++) {
        if (word.charAt(d) == '-') {
            hasDash = true;
            break;
        }
    }
    
    if (hasDash) {
        var parts = [];
        var currentPart = "";
        for (var p = 0; p < word.length; p++) {
            if (word.charAt(p) == '-') {
                if (currentPart) {
                    parts[parts.length] = currentPart;
                    currentPart = "";
                }
            } else {
                currentPart += word.charAt(p);
            }
        }
        if (currentPart) {
            parts[parts.length] = currentPart;
        }
        
        if (parts.length == 2) {
            var firstPart = parts[0];
            var secondPart = parts[1];
            
            var validFirstParts = ["Кто", "Что", "Чей", "Какой", "Который", 
                                  "Куда", "Где", "Когда", "Как", "Откуда", 
                                  "Почему", "Зачем", "Отчего", "Кое"];
            
            var validSecondParts = ["то", "нибудь", "либо", "какой", "чего"];
            
            var firstPartValid = false;
            for (var j = 0; j < validFirstParts.length; j++) {
                if (firstPart.toUpperCase() == validFirstParts[j].toUpperCase()) {
                    firstPartValid = true;
                    break;
                }
            }
            
            var secondPartValid = false;
            for (var k = 0; k < validSecondParts.length; k++) {
                if (secondPart.toLowerCase() == validSecondParts[k].toLowerCase()) {
                    secondPartValid = true;
                    break;
                }
            }
            
            if (firstPartValid && secondPartValid) {
                return true;
            }
        }
    }
    
    return false;
}

function isPotentialBreakPosition(text, pos) {
    if (pos >= text.length - 2) return false;
    
    var character = text.charAt(pos);
    var nextChar = text.charAt(pos + 1);
    var nextNextChar = text.charAt(pos + 2);
    
    if ((character == ',' || character == '.' || character == '!' || character == '?' || character == ';' || character == '…') &&
        (nextChar == ' ' || nextChar == '\r' || nextChar == '\n') &&
        isUpperCase(nextNextChar)) {
        return true;
    }
    
    if (character == ' ' && isUpperCase(nextChar)) {
        return true;
    }
    
    return false;
}

function isSpecialWordBreakPosition(text, pos) {
    if (pos >= text.length - 2) return false;
    
    var character = text.charAt(pos);
    var nextChar = text.charAt(pos + 1);
    
    if (character == ' ' && isUpperCase(nextChar)) {
        var word = getNextWord(text, pos + 1);
        return isPoeticBreakWord(word);
    }
    
    return false;
}

function findNextBreakPosition(text) {
    for (var i = 0; i < text.length; i++) {
        if (isPotentialBreakPosition(text, i)) {
            return i + 1;
        }
    }
    return text.length;
}

function estimateNextLineLength(text) {
    var nextBreak = findNextBreakPosition(text);
    if (nextBreak > 0) {
        return nextBreak;
    }
    return text.length;
}

function isBalancedSplit(line1, remainingText, isSpecialWordBreak) {
    var nextLineLength = estimateNextLineLength(remainingText);
    var currentLength = line1.length;
    var ratio;
    
    if (isSpecialWordBreak) {
        if (currentLength < 3 || nextLineLength < 3) return false;
        ratio = currentLength > nextLineLength ? currentLength / nextLineLength : nextLineLength / currentLength;
        if (ratio > 4) return false;
        return true;
    }
    
    if (currentLength < 10 || nextLineLength < 10) return false;
    ratio = currentLength > nextLineLength ? currentLength / nextLineLength : nextLineLength / currentLength;
    if (ratio > 2.5) return false;
    
    return true;
}

// Разбивает текст на поэтические строки
function splitIntoPoeticLines(text) {
    var lines = [];
    var currentLine = "";
    
    for (var i = 0; i < text.length; i++) {
        var character = text.charAt(i);
        currentLine += character;
        
        if (isPotentialBreakPosition(text, i)) {
            var lineSoFar = trimString(currentLine);
            var remainingText = text.substring(i + 1);
            
            var isSpecialWordBreak = isSpecialWordBreakPosition(text, i);
            
            if (isSpecialWordBreak || isBalancedSplit(lineSoFar, remainingText, isSpecialWordBreak)) {
                if (lineSoFar.length > 0) {
                    lines[lines.length] = lineSoFar;
                    currentLine = "";
                }
            }
        }
    }
    
    var lastLine = trimString(currentLine);
    if (lastLine.length > 0) {
        lines[lines.length] = lastLine;
    }
    
    return lines;
}

function getParagraphsInSelection() {
    var paragraphs = [];
    var selection = document.selection;
    
    if (!selection) return paragraphs;
    
    var range = selection.createRange();
    
    var startRange = range.duplicate();
    startRange.collapse(true);
    var startElement = startRange.parentElement();
    
    var endRange = range.duplicate();
    endRange.collapse(false);
    var endElement = endRange.parentElement();
    
    while (startElement && startElement.nodeName != "P" && startElement.nodeName != "BODY") {
        startElement = startElement.parentNode;
    }
    
    if (!startElement || startElement.nodeName != "P") {
        return paragraphs;
    }
    
    while (endElement && endElement.nodeName != "P" && endElement.nodeName != "BODY") {
        endElement = endElement.parentNode;
    }
    
    if (!endElement || endElement.nodeName != "P") {
        endElement = startElement;
    }
    
    var currentElement = startElement;
    
    while (currentElement) {
        paragraphs[paragraphs.length] = currentElement;
        
        if (currentElement == endElement) {
            break;
        }
        
        var foundNext = false;
        
        var nextSibling = currentElement.nextSibling;
        while (nextSibling) {
            if (nextSibling.nodeName == "P") {
                currentElement = nextSibling;
                foundNext = true;
                break;
            }
            
            if (nextSibling.nodeType == 1) {
                var firstParagraph = findFirstParagraphInElement(nextSibling);
                if (firstParagraph) {
                    currentElement = firstParagraph;
                    foundNext = true;
                    break;
                }
            }
            
            nextSibling = nextSibling.nextSibling;
        }
        
        if (!foundNext) {
            var parent = currentElement.parentNode;
            var nextInParent = null;
            
            while (parent && parent.nodeName != "BODY") {
                var tempElement = currentElement;
                nextInParent = null;
                
                var foundCurrent = false;
                for (var i = 0; i < parent.childNodes.length; i++) {
                    var child = parent.childNodes[i];
                    
                    if (child == tempElement) {
                        foundCurrent = true;
                        continue;
                    }
                    
                    if (foundCurrent) {
                        if (child.nodeName == "P") {
                            nextInParent = child;
                            break;
                        }
                        
                        if (child.nodeType == 1) {
                            var paragraphInSibling = findFirstParagraphInElement(child);
                            if (paragraphInSibling) {
                                nextInParent = paragraphInSibling;
                                break;
                            }
                        }
                    }
                }
                
                if (nextInParent) {
                    currentElement = nextInParent;
                    foundNext = true;
                    break;
                }
                
                currentElement = parent;
                parent = parent.parentNode;
            }
        }
        
        if (!foundNext) {
            break;
        }
    }
    
    return paragraphs;
}

// Находит первый абзац внутри элемента
function findFirstParagraphInElement(element) {
    if (element.nodeName == "P") {
        return element;
    }
    
    for (var i = 0; i < element.childNodes.length; i++) {
        var child = element.childNodes[i];
        if (child.nodeType == 1) {
            var result = findFirstParagraphInElement(child);
            if (result) {
                return result;
            }
        }
    }
    
    return null;
}

// Основная функция разбивки (с упрощенной проверкой коротких абзацев)
function splitParagraph(paragraph) {
    try {
        var normalizedText = readVerseText(paragraph);
        var trimmedText = trimString(normalizedText);
        
        // Анализируем абзац для статистики
        var textLength = trimmedText.length;
        
        if (textLength == 0) {
            return { 
                success: false, 
                error: "Пустой абзац",
                stats: { isEmpty: true, textLength: 0 }
            };
        }
        
        var textLines = splitIntoPoeticLines(normalizedText);
        
        if (textLines.length <= 1) {
            return { 
                success: false, 
                error: "Не удалось разбить на стихотворные строки",
                stats: { isShort: true, textLength: textLength, linesFound: 1 }
            };
        }
        
        var breakPositions = findBreakPositions(normalizedText, textLines);
        
        var parts = splitVerseParagraph(paragraph, breakPositions);
        if (parts.length <= 1) {
            return {
                success: false,
                error: "Не удалось разбить абзац",
                stats: { isShort: true, textLength: textLength, linesFound: 1 }
            };
        }

        return {
            success: true,
            parts: parts,
            lines: parts.length,
            stats: { textLength: textLength, linesFound: parts.length }
        };

    } catch (e) {
        return { 
            success: false, 
            error: "Ошибка: " + e.message,
            stats: { isError: true }
        };
    }
}

// Главная функция с ДЕТАЛЬНОЙ статистикой
function Run() {
    var version = "3.5";
    var scriptName = "Разделить несколько слипшихся абзацев стиха на строки";
    var fullTitle = scriptName + " (версия " + version + ")";
    
    try {
        var paragraphs = getParagraphsInSelection();
        
        if (paragraphs.length == 0) {
            MsgBox(fullTitle + "\n\nКурсор должен быть в абзаце текста или должно быть выделение абзацев", "FBE скрипт");
            return;
        }
        
        var confirmMsg = "Найдено абзацев для обработки: " + paragraphs.length + "\n\nПродолжить разбивку?";
        
        if (!confirm(confirmMsg)) {
            return;
        }
        
        window.external.BeginUndoUnit(document, scriptName);
        
        var startTime = new Date();
        var processed = 0;
        var totalLines = 0;
        
        // Статистика для детального отчета
        var emptyCount = 0;
        var shortCount = 0;
        var errorCount = 0;
        var successCount = 0;
        
        // Для сохранения успешно обработанных абзацев для прокрутки
        var firstProcessedPara = null;
        
        for (var i = 0; i < paragraphs.length; i++) {
            var para = paragraphs[i];
            var result = splitParagraph(para);
            
            if (result.success) {
                var parent = para.parentNode;
                var next = para.nextSibling;
                parent.replaceChild(result.parts[0], para);
                for (var j = 1; j < result.parts.length; j++) {
                    parent.insertBefore(result.parts[j], next);
                }
                para = result.parts[0];

                processed++;
                totalLines += result.lines;
                successCount++;
                
                if (!firstProcessedPara) {
                    firstProcessedPara = para;
                }
            } else {
                // Классифицируем тип ошибки
                if (result.error && result.error.indexOf("Пустой абзац") != -1) {
                    emptyCount++;
                } else if (result.error && (result.error.indexOf("Не удалось разбить") != -1 || 
                                           result.error.indexOf("осталась одна строка") != -1)) {
                    if (result.stats && result.stats.textLength && result.stats.textLength < 30) {
                        shortCount++;
                    } else {
                        errorCount++;
                    }
                } else {
                    errorCount++;
                }
            }
        }
        
        // Снимаем выделение
        try {
            var clearRange = document.body.createTextRange();
            clearRange.collapse();
            clearRange.select();
        } catch (e) {
            // Игнорируем ошибки при снятии выделения
        }
        
        // Прокручиваем к центру первого обработанного абзаца
        var elementToScroll = firstProcessedPara || (paragraphs.length > 0 ? paragraphs[0] : null);
        if (elementToScroll && elementToScroll.scrollIntoView) {
            try {
                elementToScroll.scrollIntoView(false);
                
                var elementTop = 0;
                var element = elementToScroll;
                while (element) {
                    elementTop += element.offsetTop || 0;
                    element = element.offsetParent;
                }
                
                var windowHeight = document.documentElement.clientHeight || document.body.clientHeight || 500;
                var targetScroll = elementTop - Math.floor(windowHeight / 3);
                
                if (document.documentElement && document.documentElement.scrollTop !== undefined) {
                    document.documentElement.scrollTop = targetScroll;
                } else if (document.body && document.body.scrollTop !== undefined) {
                    document.body.scrollTop = targetScroll;
                }
            } catch (scrollError) {
                elementToScroll.scrollIntoView(false);
            }
        }
        
        var endTime = new Date();
        var timeDiff = endTime - startTime;
        
        // Формируем детальную статистику
        var excludedTotal = emptyCount + shortCount + errorCount;
        
        var message = "---------------------------\n" +
                     fullTitle + "\n" +
                     "---------------------------\n\n" +
                     "Обработано абзацев: " + processed + " из " + paragraphs.length + "\n" +
                     "Получено строк: " + totalLines + "\n";
        
        // Показываем детальную статистику исключений только если есть исключения
        if (excludedTotal > 0) {
            message += "\nИсключено из обработки: " + excludedTotal + " абзацев\n";
            message += "Из них:\n";
            
            if (emptyCount > 0) {
                message += "• Пустые строки - " + emptyCount + "\n";
            }
            if (shortCount > 0) {
                message += "• Короткие строки - " + shortCount + "\n";
            }
            if (errorCount > 0) {
                message += "• Ошибки обработки - " + errorCount + "\n";
            }
        }
        
        message += "\n---------------------------\n" +
                  "Время выполнения: " + timeDiff + " мс";
        
        MsgBox(message, "FBE скрипт");
        window.external.EndUndoUnit(document);
        
    } catch (e) {
        try { window.external.EndUndoUnit(document); } catch(e2) {}
        MsgBox(fullTitle + "\n\nОшибка: " + e.message, "FBE скрипт");
    }
}
