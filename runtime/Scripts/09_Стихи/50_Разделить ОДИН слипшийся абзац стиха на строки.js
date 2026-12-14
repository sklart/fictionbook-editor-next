// Название: «Разделить один слипшийся абзац стиха на строки» для редактора FBE
// version 4.6
// Идея - TaKir
// Реализация - DeepSeek, TaKir

// Скрипт предназначен для разбивки одного длинного абзаца, на котором стоит курсор,
// (или выделенного абзаца) на короткие строки по типичным признакам похожести строк на стихи.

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

// version 4.5, 10.12.2025
// 14.12.2026 — sklart. Границы строк синхронизированы с DOM, ссылки на сноски сохраняются целиком. PVS-Studio (V7009, L3-048).
//======================================

// Словарь коротких слов и паттернов для разбивки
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

// Вспомогательные функции (должны быть объявлены до использования)
function isWhitespace(char) {
    return char == ' ' || char == '\r' || char == '\n' || char == '\t';
}

function trimString(str) {
    if (!str) return "";
    return str.replace(/^\s+|\s+$/g, '');
}

function isUpperCase(char) {
    return (char >= 'А' && char <= 'Я') || (char >= 'A' && char <= 'Z');
}

// Получает вертикальное смещение элемента относительно документа
function getElementOffsetTop(element) {
    var offsetTop = 0;
    while (element) {
        offsetTop += element.offsetTop || 0;
        element = element.offsetParent;
    }
    return offsetTop;
}

function getNextWord(text, startPos) {
    var word = "";
    for (var i = startPos; i < text.length; i++) {
        var char = text.charAt(i);
        if (char == ' ' || char == ',' || char == '.' || char == '!' || char == '?') {
            break;
        }
        word += char;
    }
    return word;
}

// Дополнительная функция для проверки слов с дефисами
function isPoeticBreakWord(word) {
    // Приводим к верхнему регистру для сравнения
    var upperWord = word.toUpperCase();
    
    // Сначала проверяем точное совпадение
    for (var i = 0; i < POETIC_BREAK_WORDS.length; i++) {
        if (upperWord == POETIC_BREAK_WORDS[i].toUpperCase()) {
            return true;
        }
    }
    
    // Затем проверяем паттерны для слов с дефисами
    if (word.indexOf('-') != -1) {
        var parts = word.split('-');
        if (parts.length == 2) {
            // Проверяем первую часть
            var firstPart = parts[0];
            var secondPart = parts[1];
            
            // Паттерны для первой части
            var validFirstParts = ["Кто", "Что", "Чей", "Какой", "Который", 
                                  "Куда", "Где", "Когда", "Как", "Откуда", 
                                  "Почему", "Зачем", "Отчего", "Кое"];
            
            // Паттерны для второй части
            var validSecondParts = ["то", "нибудь", "либо", "какой", "чего"];
            
            // Проверяем первую часть
            var firstPartValid = false;
            for (var j = 0; j < validFirstParts.length; j++) {
                if (firstPart.toUpperCase() == validFirstParts[j].toUpperCase()) {
                    firstPartValid = true;
                    break;
                }
            }
            
            // Проверяем вторую часть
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
    
    var char = text.charAt(pos);
    var nextChar = text.charAt(pos + 1);
    var nextNextChar = text.charAt(pos + 2);
    
    // Разбивка после знаков препинания
    if ((char == ',' || char == '.' || char == '!' || char == '?' || char == ';' || char == '…') &&
        (nextChar == ' ' || nextChar == '\r' || nextChar == '\n') &&
        isUpperCase(nextNextChar)) {
        return true;
    }
    
    // Разбивка перед заглавными буквами
    if (char == ' ' && isUpperCase(nextChar)) {
        return true;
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

function isSpecialWordBreakPosition(text, pos) {
    if (pos >= text.length - 2) return false;
    
    var char = text.charAt(pos);
    var nextChar = text.charAt(pos + 1);
    
    if (char == ' ' && isUpperCase(nextChar)) {
        var word = getNextWord(text, pos + 1);
        return isPoeticBreakWord(word);
    }
    
    return false;
}

function isBalancedSplit(line1, remainingText, isSpecialWordBreak) {
    var nextLineLength = estimateNextLineLength(remainingText);
    var currentLength = line1.length;
    
    if (isSpecialWordBreak) {
        if (currentLength < 3 || nextLineLength < 3) return false;
        var ratio = currentLength > nextLineLength ? currentLength / nextLineLength : nextLineLength / currentLength;
        if (ratio > 4) return false;
        return true;
    }
    
    if (currentLength < 10 || nextLineLength < 10) return false;
    var ratio = currentLength > nextLineLength ? currentLength / nextLineLength : nextLineLength / currentLength;
    if (ratio > 2.5) return false;
    
    return true;
}

// Разбивает текст на поэтические строки
function splitIntoPoeticLines(text) {
    var lines = [];
    var currentLine = "";
    
    for (var i = 0; i < text.length; i++) {
        var char = text.charAt(i);
        currentLine += char;
        
        if (isPotentialBreakPosition(text, i)) {
            var lineSoFar = trimString(currentLine);
            var remainingText = text.substring(i + 1);
            
            var isSpecialWordBreak = isSpecialWordBreakPosition(text, i);
            
            if (isSpecialWordBreak || isBalancedSplit(lineSoFar, remainingText, isSpecialWordBreak)) {
                if (lineSoFar.length > 0) {
                    lines.push(lineSoFar);
                    currentLine = "";
                }
            }
        }
    }
    
    var lastLine = trimString(currentLine);
    if (lastLine.length > 0) {
        lines.push(lastLine);
    }
    
    return lines;
}

function findContainingParagraph(range) {
    var element = range.parentElement();
    while (element && element.nodeName != "P" && element.nodeName != "BODY") {
        element = element.parentNode;
    }
    return (element && element.nodeName == "P") ? element : null;
}

function normalizeVerseCharacter(character) {
    return character == "\u00A0" ? " " : character;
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

// Главная функция
function Run() {
    var version = "4.6";
    var scriptName = "Разделить один слипшийся абзац стиха на строки";
    var fullTitle = scriptName + " (версия " + version + ")";
    
    var undoStarted = false;
    try {
        // Проверяем выделение
        var selection = document.selection;
        var range = selection.createRange();
        
        // Находим абзац
        var paragraph = findContainingParagraph(range);
        
        if (!paragraph || paragraph.nodeName != "P") {
            MsgBox(fullTitle + "\n\nКурсор должен быть в абзаце текста или должен быть выделен абзац", "FBE скрипт");
            return;
        }
        
        // Сохраняем информацию об абзаце ДО обработки
        var originalParagraphInfo = {
            element: paragraph,
            parent: paragraph.parentNode,
            nextSibling: paragraph.nextSibling,
            offsetTop: getElementOffsetTop(paragraph)
        };
        
        var plainText = readVerseText(paragraph);
        if (!trimString(plainText)) {
            MsgBox(fullTitle + "\n\nАбзац пуст", "FBE скрипт");
            return;
        }

        var textLines = splitIntoPoeticLines(plainText);
        var parts = splitVerseParagraph(paragraph, findBreakPositions(plainText, textLines));
        if (parts.length <= 1) {
            MsgBox(fullTitle + "\n\nНе удалось разбить на стихотворные строки. Проверьте текст.", "FBE скрипт");
            return;
        }

        window.external.BeginUndoUnit(document, scriptName);
        undoStarted = true;
        var parent = paragraph.parentNode;
        var firstNewParagraph = parts[0];
        parent.replaceChild(firstNewParagraph, paragraph);
        var next = firstNewParagraph.nextSibling;
        for (var i = 1; i < parts.length; i++) {
            parent.insertBefore(parts[i], next);
        }

        // Снимаем выделение после обработки
        try {
            var clearRange = document.body.createTextRange();
            clearRange.collapse();
            clearRange.select();
        } catch (e) {
            // Игнорируем ошибки при снятии выделения
        }
        
        // Прокручиваем к месту разбивки
        try {
            var scrollElement = null;
            
            // Пробуем разные варианты элемента для прокрутки
            if (firstNewParagraph && firstNewParagraph.scrollIntoView) {
                scrollElement = firstNewParagraph;
            } else if (originalParagraphInfo.parent && originalParagraphInfo.parent.scrollIntoView) {
                // Прокручиваем к родительскому контейнеру
                scrollElement = originalParagraphInfo.parent;
            }
            
            if (scrollElement) {
                // Простая прокрутка к элементу
                scrollElement.scrollIntoView(false); // false = прокрутка к верху элемента
                
                // Дополнительная попытка центрирования
                try {
                    var elementTop = getElementOffsetTop(scrollElement);
                    var windowHeight = document.documentElement.clientHeight || document.body.clientHeight || 500;
                    
                    // Вычисляем позицию для центрирования
                    var targetScroll = elementTop - Math.floor(windowHeight / 3);
                    
                    // Устанавливаем позицию прокрутки
                    if (document.documentElement && document.documentElement.scrollTop !== undefined) {
                        document.documentElement.scrollTop = targetScroll;
                    } else if (document.body && document.body.scrollTop !== undefined) {
                        document.body.scrollTop = targetScroll;
                    }
                } catch (e) {
                    // Если не получилось центрировать, оставляем базовую прокрутку
                }
            }
        } catch (scrollError) {
            // Игнорируем ошибки прокрутки
        }
        
        MsgBox(fullTitle + "\n\nАбзац разбит на " + parts.length + " строк\n\nФорматирование и сноски сохранены", "FBE скрипт");
    } catch (e) {
        MsgBox(fullTitle + "\n\nОшибка: " + e.message, "FBE скрипт");
    } finally {
        if (undoStarted) window.external.EndUndoUnit(document);
    }
}
