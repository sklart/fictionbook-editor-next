# API пользовательских скриптов FictionBook Editor Next

[English reference](#english-reference) · [Українська](#reference-uk-ua) · [Deutsch](#reference-de-de) · [Français](#reference-fr-fr) · [Español](#reference-es-es) · [Italiano](#reference-it-it) · [Polski](#reference-pl-pl) · [Português](#reference-pt-pt) · [Nederlands](#reference-nl-nl) · [Čeština](#reference-cs-cz) · [Български](#reference-bg-bg)

> **Актуальный публичный контракт: API 1.6.0, 185 методов** (`window.external`, включая индексируемое свойство `inflateBlock`). Классический FBE 2.7.9 предоставлял 25 имён. FBE Next добавил 10 имён в типизированный COM-интерфейс и 150 имён в расширенный диспетчер.

Через `window.external` скрипт обращается к API редактора. Обычный `.js` выполняется в Microsoft JScript внутри MSHTML текущей книги. Управляющий `.batch.js` выполняется в отдельном контексте JScript и может открывать, обрабатывать и закрывать книги. После смены книги запрашивайте `window.document` заново. DOM описывает текущее визуальное представление. `GetXMLDocument()` возвращает независимый XML DOM полного FB2/FBD, а Source API предоставляет исходный текст. Сложные параметры и результаты передаются JSON-строками.

Этот документ организован по задачам. В оглавлении перечислены все публичные методы — ссылки ведут непосредственно к описаниям.

## Быстрый старт

Сохраните первый пример в отдельный файл UTF-8 с расширением `.js` в папке пользовательских скриптов. Откройте книгу, выделите текст и запустите файл из меню «Скрипты».

Проверка доступности нового метода при работе с разными версиями редактора:

```javascript
function HasApi(name) {
    try { return window.external.HasScriptingMethod(name); }
    catch (e) { return false; }
}

function Run() {
    if (HasApi("GetSelectionText")) {
        window.external.MsgBox(window.external.GetSelectionText());
    }
}
```

Безопасная группа Undo для старого DOM API:

```javascript
function Run() {
    window.external.BeginUndoUnit(document, "Нормализация разметки");
    try {
        // Изменяйте DOM документа.
    } finally {
        window.external.EndUndoUnit(document);
    }
}
```

При использовании новых методов проверяйте их наличие, а вызовы, способные выдавать COM-ошибки, оборачивайте в `try/catch`. В старом MSHTML **глобальный объект `JSON` может отсутствовать**: строки JSON, возвращаемые API, обрабатывайте совместимым JSON-парсером; не применяйте `eval` к XML книги или произвольным внешним данным.

## Оглавление: все 185 методов

Тематическое оглавление и алфавитный указатель HTML-справочника формируются из [карты категорий](../localization/scripting-api-categories.json).

[Совместимость с API FBE 2.8.6](#fbe-286-compatibility)

[Управляющие скрипты (.batch.js) и пакетная обработка](#document-controller-scripts) · [Примеры управляющих скриптов (.batch.js)](#batch-script-examples)

Переходы привязаны к явным якорям `api-<имя>`; изменение формулировок заголовков не должно ломать ссылки.

[Общие правила](#общие-правила-и-совместимость) · [Практические сценарии](#практические-задачи-и-готовые-решения) · [Ограничения](#ограничения-контракты-и-ошибки)

### Практические примеры использования API

- [Пакетная обработка книг с пользовательским интерфейсом](#practical-api-batch-ui)
- [Окно параметров обработки](#practical-api-form)
- [Табличный отчёт](#practical-api-table)
- [Предпросмотр изменений](#practical-api-preview)
- [Текстовый отчёт](#practical-api-text)
- [Предпросмотр с подтверждением правки](#practical-api-confirm)

- [А. Аудит книги с отчётом](#complex-report)
- [Б. Неразрывные пробелы, пакетный Undo и прогресс](#complex-nbsp)
- [В. Инвентаризация изображений с экспортом TSV](#complex-images)
- [Г. Изменение названия книги через XML/MSXML6](#complex-title)
- [Д. Экспорт выделенной цитаты](#complex-selection)
- [Е. Резервная копия перед правкой](#complex-backup)
- [Ж. Проверка и экспорт Source](#complex-source-export)
- [З. Отчёт о выбранном вложении](#complex-binary-report)
- [И. Безопасный HTML в Clipboard](#complex-safe-clipboard)
- [К. Обработка с сохранением предпочтений](#complex-preferences)

## Общие правила и совместимость

- Заняты DISPIDs **1–35** и **100–249**. Диапазон **36–99** свободен.
- Имена расширенных методов нечувствительны к регистру при поиске через IDispatch. Параметры передаются позиционно, не именованными COM-аргументами.
- `BSTR` соответствует строкам JScript; `BOOL` — `true`/`false`. Из-за различий COM/JScript не полагайтесь на современный синтаксис JavaScript (`let`, `const`, стрелочные функции и т.п.). Примеры ниже используют `var`, `try/finally` и простые функции.
- Всплывающие меню принимают **экранные** координаты `x`/`y` в пикселях.
- Старый `IExternalHelper` и DISPID 1–35 оставлены для совместимости. Новые методы присоединяются к тому же `window.external` через аддитивный `IDispatch`; регистрация нового COM-сервера не требуется.
- Для создания **одного** Undo используйте `BeginUndoUnit`/`EndUndoUnit` или `BeginDocumentUpdate`/`EndDocumentUpdate`. Ни один из этих методов не гарантирует автоматического отката произвольных уже сделанных DOM-правок при исключении. Завершайте открытую группу в `finally`.
- Для изменения XML всей книги берите `GetSourceText` → проверяйте `ValidateSourceText` → вызывайте `ApplySourceText`. Внутри открытого пакета `BeginDocumentUpdate` последняя операция недопустима.
- Часть методов (настройки, закладки, пакетный режим, прогресс, диагностика) требует активного контекста скрипта; вне него возможен `E_UNEXPECTED`. Вложенный запуск скрипта получает собственные контекст, ресурсы и состояние последней ошибки.
- `false` и `null` могут означать ожидаемый отказ или отсутствие данных. Смысл зависит от метода. Ошибки COM ловите в `try/catch`. Для подробностей сразу проверяйте `GetLastScriptingError()`, а после работы с XML также `GetLastSourceDiagnostic()`.
- Пути в текстовом API разрешаются относительно рабочего каталога FBE, **а не** папки скрипта. Для соседних файлов используйте `CombinePath(GetCurrentScriptDirectory(), name)`.

### Границы версий

Классический набор проверен по [IDL FBE 2.7.9](https://github.com/sklart/fictionbook-editor-next/blob/v2.7.9/fbe.idl).

| Версия / DISPID | Реализованные возможности |
|---|---|
| Классический FBE 2.7.9, **1–25** | Undo, разметка, базовые диалоги, изображения и строка состояния. |
| FBE Next, типизированный COM-интерфейс, **26–35** | Путь текущей книги, трассировка, локализация и Source XML. |
| **1.0.0**, **100–118** | Проверка версии и capabilities, контекст скрипта, настройки скрипта, современные диалоги. |
| **1.1.0**, **119–142** | Выделение и закладки, пакетный Undo, прогресс, текстовые файлы и работа с путями. |
| **1.2.0**, **143–146** | Проверка текущего документа, логирование, последняя ошибка API. |
| **1.3.0**, **147–152** | Сведения о вложениях, свободный ID, добавление/замена/удаление с Undo и безопасный экспорт. |
| **1.4.0**, **153–163** | Расширенные диалоги, текстовый/HTML-буфер обмена и стек строки состояния текущего скрипта. |
| **1.5.0**, **164–168** | Сохранение текущей книги, Save As, независимые копии и сериализация без изменения документа. |
| **1.6.0**, **169–246** | Жизненный цикл и XML DOM, кодировка, файловые операции, каталог скриптов, анализ и редактирование книги, поиск, конвертация, формы и отчёты. |

> `GetProgramVersion()` сообщает версию приложения; `GetScriptingApiVersion()` — **версию API**. Проверка только номера приложения недостаточна.

> **Как запускать примеры:** каждый блок «Пример → результат» — самостоятельный JS-скрипт с `function Run()`; сохраните его в отдельный `.js` и запустите внутри FBE Next. Не вставляйте сразу все функции `Run()` в один файл. Примеры, изменяющие книгу или создающие файлы, снабжены предупреждениями. Указанные пути, размеры и значения — образцы: реальные зависят от книги и окружения.

## Справочник методов

<!-- method-source: Версия API, контекст скрипта и окружение -->

<a id="api-getscriptingapiversion"></a>

### `GetScriptingApiVersion()`

**Назначение:** Определяет версию расширенного интерфейса независимо от номера релиза редактора.

**Сигнатура и параметры:** `window.external.GetScriptingApiVersion()`.

DISPID **100** · API 1.0.0.

Параметров нет.

**Возвращаемое значение:** Строка, в актуальной реализации — `"1.6.0"`.

**Особенности, ограничения и ошибки:** В старых версиях метода может не быть: для совместимости проверяйте вызов через `try/catch`.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var v = ext.GetScriptingApiVersion();
    ext.MsgBox('API скриптов: ' + v);
}
```

**Ожидаемый результат:** Окно **«API скриптов: 1.6.0»** в актуальной реализации. Это не номер версии редактора.

<a id="api-hasscriptingmethod"></a>

### `HasScriptingMethod(name)`

**Назначение:** Проверяет, доступен ли публичный метод по строковому имени; сам метод не выполняет.

**Сигнатура и параметры:** `window.external.HasScriptingMethod(name)`.

DISPID **101** · API 1.0.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `name` | Да | Строка: имя публичного метода для проверки доступности. |

**Возвращаемое значение:** `true` или `false`.

**Особенности, ограничения и ошибки:** Проверяет и исходный интерфейс, и расширение. Имя нечувствительно к регистру. При работе со старым FBE отсутствие самого `HasScriptingMethod` перехватывайте через `try/catch`.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var available = ext.HasScriptingMethod('GetSelectionText');
    var planned = ext.HasScriptingMethod('GetClipboardText');
    ext.MsgBox('Выделение: ' + available + '; буфер обмена: ' + planned);
}
```

**Ожидаемый результат:** **«Выделение: true; буфер обмена: true»** для API 1.6.0. Методы не вызываются, проверяется лишь их наличие.

<a id="api-getscriptingcapabilities"></a>

### `GetScriptingCapabilities()`

**Назначение:** Получает сведения о поддерживаемых группах возможностей.

**Сигнатура и параметры:** `window.external.GetScriptingCapabilities()`.

DISPID **102** · API 1.0.0.

Параметров нет.

**Возвращаемое значение:** JSON-строка с `schemaVersion`, `apiVersion` и `capabilities`.

**Особенности, ограничения и ошибки:** В версии 1.6.0 доступны ключи: `scriptContext`, `environment`, `scriptSettings`, `fileDialogs`, `inputBoxEx`, `selection`, `documentUpdate`, `progress`, `textFiles`, `paths`, `documentValidation`, `logging`, `scriptingErrors`, `binaryReadExport`, `binaryObjects`, `extendedDialogs`, `clipboardText`, `clipboardHtml`, `statusStack`, `documentSave`, `documentCopies`, `documentSerialization`, `documentLifecycle`, `documentXml`, `documentEncoding`, `documentController`, `fileOperations`, `scriptCatalog`, `batchScriptContext`, `editorControl`, `bookAnalysis`, `binaryAnalysis`, `textSearch`, `editorNavigation`, `bookMetadataEdit`, `structureEdit`, `conversion`, `binaryManagement`, `scriptFormsAndReports`. Неизвестный ключ не считайте подтверждением возможности.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var caps = ext.GetScriptingCapabilities();
    ext.MsgBox(caps);
}
```

**Ожидаемый результат:** JSON с `"apiVersion":"1.6.0"` и `"capabilities"`, включая `"selection":true`, `"progress":true`, `"scriptingErrors":true` и возможности этапов 3В–3Г. Содержимое может расширяться в новых версиях.

<a id="api-getcurrentscriptpath"></a>

### `GetCurrentScriptPath()`

**Назначение:** Возвращает абсолютный путь выполняемого JS-файла.

**Сигнатура и параметры:** `window.external.GetCurrentScriptPath()`.

DISPID **103** · API 1.0.0.

Параметров нет.

**Возвращаемое значение:** Строка пути или `""`, если нет активного контекста.

**Особенности, ограничения и ошибки:** Вложенный запуск `apiRunCmd` временно переключает путь на вложенный скрипт.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var path = ext.GetCurrentScriptPath();
    ext.MsgBox(path || 'Контекст файла не определён');
}
```

**Ожидаемый результат:** Например, `C:\FBE\Scripts\Check.js`. При обычном запуске зарегистрированного скрипта показывается его путь.

<a id="api-getcurrentscriptdirectory"></a>

### `GetCurrentScriptDirectory()`

**Назначение:** Находит каталог, где лежит выполняемый скрипт.

**Сигнатура и параметры:** `window.external.GetCurrentScriptDirectory()`.

DISPID **104** · API 1.0.0.

Параметров нет.

**Возвращаемое значение:** Абсолютный путь **с завершающим `\`** или `""` без контекста.

**Особенности, ограничения и ошибки:** Подходит для хранения соседних ресурсов. Не путайте с рабочим каталогом FBE.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var dir = ext.GetCurrentScriptDirectory();
    ext.MsgBox('Каталог: ' + dir);
}
```

**Ожидаемый результат:** Например, `C:\FBE\Scripts\` — **с завершающим обратным слешем**.

<a id="api-getcurrentscriptname"></a>

### `GetCurrentScriptName()`

**Назначение:** Получает имя выполняемого JS-файла с расширением, но без каталога.

**Сигнатура и параметры:** `window.external.GetCurrentScriptName()`.

DISPID **105** · API 1.0.0.

Параметров нет.

**Возвращаемое значение:** Строка либо `""` вне контекста.

**Особенности, ограничения и ошибки:** Зависит от активного скриптового контекста; имя вложенного скрипта временно отличается от имени вызывающего.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var name = ext.GetCurrentScriptName();
    ext.MsgBox(name || '(без имени)');
}
```

**Ожидаемый результат:** Для файла `C:\FBE\Scripts\Check.js` выводится **`Check.js`**.

<a id="api-getcurrentscriptid"></a>

### `GetCurrentScriptId()`

**Назначение:** Получает UID скрипта из существующего реестра скриптов.

**Сигнатура и параметры:** `window.external.GetCurrentScriptId()`.

DISPID **106** · API 1.0.0.

Параметров нет.

**Возвращаемое значение:** Строка UID; пустая строка для незарегистрированного скрипта или вне контекста.

**Особенности, ограничения и ошибки:** Не создаёт новый UID и не сканирует всю библиотеку.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var uid = ext.GetCurrentScriptId();
    ext.MsgBox(uid ? 'UID: ' + uid : 'Скрипт не зарегистрирован');
}
```

**Ожидаемый результат:** UID из реестра скриптов; для незарегистрированного файла — «Скрипт не зарегистрирован». Новый UID не создаётся.

<a id="api-getscriptsrootdirectory"></a>

### `GetScriptsRootDirectory()`

**Назначение:** Возвращает настроенный корневой каталог пользовательских скриптов.

**Сигнатура и параметры:** `window.external.GetScriptsRootDirectory()`.

DISPID **107** · API 1.0.0.

Параметров нет.

**Возвращаемое значение:** Абсолютный путь.

**Особенности, ограничения и ошибки:** Завершающий разделитель может присутствовать; для склеивания путей используйте `CombinePath`.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var root = ext.GetScriptsRootDirectory();
    ext.MsgBox('Библиотека скриптов: ' + root);
}
```

**Ожидаемый результат:** Абсолютный путь к настроенному каталогу Scripts; в разных установках он различается.

<a id="api-getinterfacelanguage"></a>

### `GetInterfaceLanguage()`

**Назначение:** Получает активную эффективную локаль интерфейса.

**Сигнатура и параметры:** `window.external.GetInterfaceLanguage()`.

DISPID **108** · API 1.0.0.

Параметров нет.

**Возвращаемое значение:** Строка, например `"ru-RU"` или `"en-US"`.

**Особенности, ограничения и ошибки:** Локаль интерфейса не определяет язык книги и не меняет `<lang>`.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var lang = ext.GetInterfaceLanguage();
    ext.MsgBox('Язык интерфейса: ' + lang);
}
```

**Ожидаемый результат:** Например, **`ru-RU`** при русском интерфейсе или **`en-US`** при английском.

<a id="api-getcurrentviewmode"></a>

### `GetCurrentViewMode()`

**Назначение:** Определяет текущий режим отображения документа.

**Сигнатура и параметры:** `window.external.GetCurrentViewMode()`.

DISPID **109** · API 1.0.0.

Параметров нет.

**Возвращаемое значение:** `"design"` в «Теле», `"source"` в «Коде» или `"description"` в «Описании». Без открытой книги возвращает пустую строку `""`.

**Особенности, ограничения и ошибки:** Метод доступен без открытой книги. Для отдельной проверки наличия открытой книги используйте `IsDocumentOpen()`.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var mode = ext.GetCurrentViewMode();
    if (mode == 'source') ext.MsgBox('Открыт исходный XML');
    else ext.MsgBox('Текущий режим: ' + mode);
}
```

**Ожидаемый результат:** В режиме «Код» — «Открыт исходный XML». В «Теле» и «Описании» пример выводит имя текущего режима. Без открытой книги имя режима пустое.

<a id="api-isdocumentmodified"></a>

### `IsDocumentModified()`

**Назначение:** Проверяет несохранённые изменения в текущем документе.

**Сигнатура и параметры:** `window.external.IsDocumentModified()`.

DISPID **110** · API 1.0.0.

Параметров нет.

**Возвращаемое значение:** `true` или `false`.

**Особенности, ограничения и ошибки:** Учитывает изменения Body, Description и несохранённый текст Source.

См. также · [`SaveDocument()`](#api-savedocument), [`GetDocumentInfo()`](#api-getdocumentinfo).

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var modified = ext.IsDocumentModified();
    ext.MsgBox(modified ? 'Есть несохранённые изменения' : 'Изменений нет');
}
```

**Ожидаемый результат:** После сохранения книги — **«Изменений нет»**; после правки без сохранения — **«Есть несохранённые изменения»**.

<!-- method-source: Файл документа и общие сведения -->

<a id="getdocumentfilepath"></a>

<a id="api-getdocumentfilepath"></a>

### `GetDocumentFilePath()`

**Назначение:** Возвращает абсолютный нормализованный путь к файлу текущей книги.

**Сигнатура и параметры:** `window.external.GetDocumentFilePath()`.

DISPID **26** · FBE Next, типизированный COM-интерфейс.

Параметров нет.

**Возвращаемое значение:** Строка пути или `""` для ещё не сохранённой книги / невозможности нормализации.

**Особенности, ограничения и ошибки:** Чтение пути не сохраняет книгу. Для новой книги возможна пустая строка; архивные пути интерпретируйте с учётом текущего контейнера.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var path = ext.GetDocumentFilePath();
    ext.MsgBox(path || 'Книга ещё не сохранена');
}
```

**Ожидаемый результат:** Например, `D:\Книги\Повесть.fb2`; для новой книги — «Книга ещё не сохранена».

<a id="getdocumentfilename"></a>

<a id="api-getdocumentfilename"></a>

### `GetDocumentFileName()`

**Назначение:** Возвращает имя текущего файла вместе с расширением, без каталога.

**Сигнатура и параметры:** `window.external.GetDocumentFileName()`.

DISPID **27** · FBE Next, типизированный COM-интерфейс.

Параметров нет.

**Возвращаемое значение:** Строка имени либо `""` до первого сохранения.

**Особенности, ограничения и ошибки:** Возвращает имя без каталога. Для выбора типа FB2/FBD внутри ZIP/RAR расширения контейнера недостаточно.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var file = ext.GetDocumentFileName();
    ext.MsgBox(file || '(имени пока нет)');
}
```

**Ожидаемый результат:** Если открыт `D:\Книги\Повесть.fb2`, выводится **`Повесть.fb2`**.

<a id="getdocumentdirectory"></a>

<a id="api-getdocumentdirectory"></a>

### `GetDocumentDirectory()`

**Назначение:** Получает каталог текущей книги.

**Сигнатура и параметры:** `window.external.GetDocumentDirectory()`.

DISPID **28** · FBE Next, типизированный COM-интерфейс.

Параметров нет.

**Возвращаемое значение:** Строка пути без завершающего `\`, кроме корня диска; `""` до сохранения.

**Особенности, ограничения и ошибки:** Используйте для создания отчётов рядом с книгой, предварительно убедившись, что книга сохранена.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var dir = ext.GetDocumentDirectory();
    ext.MsgBox(dir || 'Сначала сохраните книгу');
}
```

**Ожидаемый результат:** Например, `D:\Книги` без завершающего слеша; для новой книги — просьба сохранить.

<a id="getstylepath"></a>

<a id="api-getstylepath"></a>

### `GetStylePath()`

**Назначение:** Возвращает каталог установленной программы FBE.

**Сигнатура и параметры:** `window.external.GetStylePath()`.

DISPID **5** · классический FBE.

Параметров нет.

**Возвращаемое значение:** Строка абсолютного пути, обычно без завершающего `\`.

**Особенности, ограничения и ошибки:** Это расположение приложения, а не каталог текущего скрипта.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var dir = ext.GetStylePath();
    ext.MsgBox('Каталог FBE: ' + dir);
}
```

**Ожидаемый результат:** Например, `C:\Program Files (x86)\FictionBook Editor Next`; это не путь к открытому документу.

<a id="getprogramversion"></a>

<a id="api-getprogramversion"></a>

### `GetProgramVersion()`

**Назначение:** Определяет версию запущенного редактора.

**Сигнатура и параметры:** `window.external.GetProgramVersion()`.

DISPID **22** · классический FBE.

Параметров нет.

**Возвращаемое значение:** Строка вида `"3.0.12"` (значение зависит от релиза).

**Особенности, ограничения и ошибки:** Не используйте вместо `GetScriptingApiVersion` для проверки доступности новых методов.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    ext.MsgBox('Версия приложения: ' + ext.GetProgramVersion());
}
```

**Ожидаемый результат:** Например, **«Версия приложения: 3.0.9»**. Номер зависит от установленного релиза.

<a id="getuuid"></a>

<a id="api-getuuid"></a>

### `GetUUID()`

**Назначение:** Генерирует новый UUID.

**Сигнатура и параметры:** `window.external.GetUUID()`.

DISPID **8** · классический FBE.

Параметров нет.

**Возвращаемое значение:** Строка UUID в верхнем регистре без фигурных скобок.

**Особенности, ограничения и ошибки:** Создание UUID не создаёт и не резервирует файл. Для записи без перезаписи всё равно передавайте `false` в безопасный файловый метод.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var id = ext.GetUUID();
    ext.MsgBox('UUID: ' + id);
}
```

**Ожидаемый результат:** Например, **`E89CE0E8-38D7-4FA4-9052-1CD9650C6D2F`**; при каждом вызове создаётся новое значение.

<a id="getnbsp"></a>

<a id="api-getnbsp"></a>

### `GetNBSP()`

**Назначение:** Получает неразрывный пробел для чтения и редактирования текста книги.

**Сигнатура и параметры:** `window.external.GetNBSP()`.

DISPID **19** · классический FBE.

Параметров нет.

**Возвращаемое значение:** Строка из одного символа U+00A0.

**Особенности, ограничения и ошибки:** Значение совпадает с символом в текстовых узлах DOM и FB2 при любом виде маркера. Для работы с `innerHTML` используйте `&nbsp;` как HTML-форму U+00A0. Существующие переносимые скрипты могут получать символ этим методом и выбирать HTML-форму по его коду.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var nbsp = ext.GetNBSP();
    ext.MsgBox('Иван' + nbsp + 'Иванов; код символа: ' + nbsp.charCodeAt(0));
}
```

**Ожидаемый результат:** Между словами отображается неразрывный пробел с кодом **160**.

<a id="isfastmode"></a>

<a id="api-isfastmode"></a>

### `IsFastMode()`

**Назначение:** Определяет, включён ли быстрый режим просмотра.

**Сигнатура и параметры:** `window.external.IsFastMode()`.

DISPID **15** · классический FBE.

Параметров нет.

**Возвращаемое значение:** `true` или `false`.

**Особенности, ограничения и ошибки:** Читает текущий режим, но не переключает его и не запускает обработку книги.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    ext.MsgBox(ext.IsFastMode() ? 'Быстрый режим включён' : 'Обычный режим');
}
```

**Ожидаемый результат:** Одна из двух указанных строк — в зависимости от текущей настройки.

<a id="getviewwidth"></a>

<a id="api-getviewwidth"></a>

### `GetViewWidth()`

**Назначение:** Возвращает последнюю известную ширину рабочей области редактора.

**Сигнатура и параметры:** `window.external.GetViewWidth()`.

DISPID **20** · классический FBE.

Параметров нет.

**Возвращаемое значение:** Целое число пикселей.

**Особенности, ограничения и ошибки:** Возвращает сохранённую редактором ширину области прокрутки в пикселях; вызов сам не измеряет DOM и не обрабатывает очередь UI.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var pixels = ext.GetViewWidth();
    ext.MsgBox('Ширина рабочей области: ' + pixels + ' px');
}
```

**Ожидаемый результат:** Число пикселей, например **`980 px`**; изменяется при изменении размеров редактора.

<a id="getviewheight"></a>

<a id="api-getviewheight"></a>

### `GetViewHeight()`

**Назначение:** Возвращает последнюю известную высоту рабочей области редактора.

**Сигнатура и параметры:** `window.external.GetViewHeight()`.

DISPID **21** · классический FBE.

Параметров нет.

**Возвращаемое значение:** Целое число пикселей.

**Особенности, ограничения и ошибки:** Возвращает сохранённую редактором высоту области прокрутки в пикселях; значение обновляется при обработке изменений интерфейса.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var pixels = ext.GetViewHeight();
    ext.MsgBox('Высота рабочей области: ' + pixels + ' px');
}
```

**Ожидаемый результат:** Число пикселей, например **`640 px`**; зависит от размеров окна и панелей.

<!-- method-source: Редактирование DOM, Undo и исходный XML -->

<a id="beginundounit"></a>

<a id="api-beginundounit"></a>

### `BeginUndoUnit(document, action)`

**Назначение:** Начинает именованную группу Undo для изменений DOM визуального редактора.

**Сигнатура и параметры:** `window.external.BeginUndoUnit(document, action)`.

DISPID **1** · классический FBE.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `document` | Да | DOM-документ MSHTML текущего представления. |
| `action` | Да | Строка: название операции в истории Undo. |

**Возвращаемое значение:** Результат не используется.

**Особенности, ограничения и ошибки:** `document` — DOM-документ MSHTML. Группа относится к истории отмены визуального DOM в «Теле» и «Описании». Правки исходного текста в Scintilla («Код») в эту группу не входят. Закрывайте группу в `finally`.

**Пример → результат**

**Условие:** Только Design/редактируемый DOM; пример **изменяет** открытый документ.

```javascript
function FirstTextParagraph(root) {
    if (!root) return null;
    var paragraphs = root.getElementsByTagName('P');
    for (var i = 0; i < paragraphs.length; i++) {
        if (paragraphs[i].parentNode.className == 'section' &&
            /\S/.test(paragraphs[i].innerText)) return paragraphs[i];
    }
    return null;
}
function Run() {
    var ext = window.external;
    var root = document.getElementById('fbw_body');
    if (!root) { ext.MsgBox('Переключитесь в режим редактирования'); return; }
    var p = FirstTextParagraph(root);
    if (!p) { ext.MsgBox('Абзацев нет'); return; }
    ext.BeginUndoUnit(document, 'Пометить первый абзац');
    try { ext.SetStyleEx(document, p, 'subtitle'); }
    finally { ext.EndUndoUnit(document); }
    ext.MsgBox('Пометка поставлена. При необходимости нажмите Ctrl+Z.');
}
```

**Ожидаемый результат:** Первый абзац получает класс `subtitle`; правка группируется в **одно Undo**. Не запускайте на рабочей книге без необходимости.

<a id="endundounit"></a>

<a id="api-endundounit"></a>

### `EndUndoUnit(document)`

**Назначение:** Закрывает ранее начатую группу отмены.

**Сигнатура и параметры:** `window.external.EndUndoUnit(document)`.

DISPID **2** · классический FBE.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `document` | Да | DOM-документ MSHTML текущего представления. |

**Возвращаемое значение:** Результат не используется.

**Особенности, ограничения и ошибки:** Передавайте тот же объект `document` MSHTML, что и в `BeginUndoUnit`. Метод закрывает группу истории визуального DOM и не завершает операции отмены в Scintilla («Код»).

**Пример → результат**

**Условие:** Меняет DOM; запускайте в тестовой книге.

```javascript
function FirstTextParagraph(root) {
    if (!root) return null;
    var paragraphs = root.getElementsByTagName('P');
    for (var i = 0; i < paragraphs.length; i++) {
        if (paragraphs[i].parentNode.className == 'section' &&
            /\S/.test(paragraphs[i].innerText)) return paragraphs[i];
    }
    return null;
}
function Run() {
    var ext = window.external;
    var root = document.getElementById('fbw_body');
    if (!root) return;
    var p = FirstTextParagraph(root);
    if (!p) return;
    ext.BeginUndoUnit(document, 'Поставить пометку');
    try { p.appendChild(document.createTextNode(' [демо]')); }
    finally { ext.EndUndoUnit(document); }
    ext.MsgBox('Группа закрыта, Ctrl+Z отменит пометку.');
}
```

**Ожидаемый результат:** В конце первого абзаца появляется текст **` [демо]`**; группа отмены закрывается даже при исключении, а изменение можно отменить.

<a id="inflateblock"></a>

<a id="api-inflateblock"></a>

### `inflateBlock(element)`

**Назначение:** Индексированное COM-свойство расширенного отображения блочного элемента.

**Сигнатура и параметры:** `window.external.inflateBlock(element)`.

DISPID **3** · классический FBE.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `element` | Да | DOM-элемент MSHTML, к которому применяется операция. |

**Возвращаемое значение:** При чтении — `true`/`false`; также поддерживается запись свойства.

**Особенности, ограничения и ошибки:** Используется для совместимости с классическим FBE. Синтаксис записи индексированного COM-свойства зависит от JScript/COM; для массового включения используйте `InflateParagraphs`.

**Пример → результат**

**Условие:** В редакторе должен быть хотя бы один абзац; для массовой работы предпочтителен `InflateParagraphs`.

```javascript
function FirstTextParagraph(root) {
    if (!root) return null;
    var paragraphs = root.getElementsByTagName('P');
    for (var i = 0; i < paragraphs.length; i++) {
        if (paragraphs[i].parentNode.className == 'section' &&
            /\S/.test(paragraphs[i].innerText)) return paragraphs[i];
    }
    return null;
}
function Run() {
    var ext = window.external;
    var root = document.getElementById('fbw_body');
    if (!root) return;
    var p = FirstTextParagraph(root);
    if (!p) return;
    var before = ext.inflateBlock(p);
    ext.inflateBlock(p) = true; // Только Microsoft JScript + COM, не Node.js!
    var after = ext.inflateBlock(p);
    ext.MsgBox('До: ' + before + '; после: ' + after);
}
```

**Ожидаемый результат:** После присваивания значение становится **`true`**. Запись `ext.inflateBlock(p) = true` — допустимый специальный синтаксис индексированного COM-свойства в Microsoft JScript; обычный JS-парсер его отвергнет.

<a id="inflateparagraphs"></a>

<a id="api-inflateparagraphs"></a>

### `InflateParagraphs(element)`

**Назначение:** Включает `inflateBlock` для вложенных элементов `P` указанного контейнера.

**Сигнатура и параметры:** `window.external.InflateParagraphs(element)`.

DISPID **7** · классический FBE.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `element` | Да | DOM-элемент MSHTML, к которому применяется операция. |

**Возвращаемое значение:** Результат не используется.

**Особенности, ограничения и ошибки:** Работает с живым DOM; для одной отменяемой операции обрамляйте правку парой `BeginUndoUnit` / `EndUndoUnit`.

**Пример → результат**

```javascript
function FirstTextParagraph(root) {
    if (!root) return null;
    var paragraphs = root.getElementsByTagName('P');
    for (var i = 0; i < paragraphs.length; i++) {
        if (paragraphs[i].parentNode.className == 'section' &&
            /\S/.test(paragraphs[i].innerText)) return paragraphs[i];
    }
    return null;
}
function Run() {
    var ext = window.external;
    var root = document.getElementById('fbw_body');
    if (!root) return;
    var p = FirstTextParagraph(root);
    if (!p) return;
    ext.InflateParagraphs(root);
    ext.MsgBox('Первый P развёрнут: ' + ext.inflateBlock(p));
}
```

**Ожидаемый результат:** При успешной операции выводится **«Первый P развёрнут: true»**. Вызов применяется ко всем `P` переданного контейнера.

<a id="setstyleex"></a>

<a id="api-setstyleex"></a>

### `SetStyleEx(document, element, style)`

**Назначение:** Устанавливает элементу CSS-класс (атрибут `class`).

**Сигнатура и параметры:** `window.external.SetStyleEx(document, element, style)`.

DISPID **16** · классический FBE.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `document` | Да | DOM-документ MSHTML текущего представления. |
| `element` | Да | DOM-элемент MSHTML, к которому применяется операция. |
| `style` | Да | Строка: имя CSS-класса FBE. |

**Возвращаемое значение:** Результат не используется.

**Особенности, ограничения и ошибки:** Первый аргумент сохранён для совместимости с историческим контрактом.

**Пример → результат**

**Условие:** Изменяет форматирование книги; сначала попробуйте в копии.

```javascript
function FirstTextParagraph(root) {
    if (!root) return null;
    var paragraphs = root.getElementsByTagName('P');
    for (var i = 0; i < paragraphs.length; i++) {
        if (paragraphs[i].parentNode.className == 'section' &&
            /\S/.test(paragraphs[i].innerText)) return paragraphs[i];
    }
    return null;
}
function Run() {
    var ext = window.external;
    var root = document.getElementById('fbw_body');
    if (!root) return;
    var p = FirstTextParagraph(root);
    if (!p) return;
    ext.BeginUndoUnit(document, 'Сделать подзаголовком');
    try { ext.SetStyleEx(document, p, 'subtitle'); }
    finally { ext.EndUndoUnit(document); }
    ext.MsgBox('Новый class: ' + p.className);
}
```

**Ожидаемый результат:** Первый абзац получает класс **`subtitle`**. Переоформление можно отменить штатным Undo.

<a id="api-begindocumentupdate"></a>

### `BeginDocumentUpdate(action, optionsJson)`

**Назначение:** Начинает пакетную правку, возвращая токен группы Undo.

**Сигнатура и параметры:** `window.external.BeginDocumentUpdate(action, optionsJson)`.

DISPID **125** · API 1.1.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `action` | Да | Строка: название операции в истории Undo. |
| `optionsJson` | Да | Строка JSON с параметрами операции; поля, значения по умолчанию и ограничения описаны ниже. |

**Возвращаемое значение:** Строка-токен.

**Особенности, ограничения и ошибки:** `optionsJson`: `"{}"` или `"{\"suspendRedraw\":true}"`. Последний вариант временно приостанавливает перерисовку. Поддерживаются вложенные группы с закрытием в обратном порядке. **Это не транзакционный откат изменений**.

**Пример → результат**

**Условие:** Для старого FBE нужен API 1.1+. Изменяет DOM.

```javascript
function FirstTextParagraph(root) {
    if (!root) return null;
    var paragraphs = root.getElementsByTagName('P');
    for (var i = 0; i < paragraphs.length; i++) {
        if (paragraphs[i].parentNode.className == 'section' &&
            /\S/.test(paragraphs[i].innerText)) return paragraphs[i];
    }
    return null;
}
function Run() {
    var ext = window.external;
    var root = document.getElementById('fbw_body');
    if (!root) return;
    var p = FirstTextParagraph(root);
    if (!p) return;
    var token = ext.BeginDocumentUpdate('Отметить абзац', '{"suspendRedraw":true}');
    try { ext.SetStyleEx(document, p, 'subtitle'); }
    finally { ext.EndDocumentUpdate(token); }
    ext.MsgBox('Пакет завершён; история Undo сохранена');
}
```

**Ожидаемый результат:** Первый абзац получает класс `subtitle`, операция оформляется как **один Undo**, после завершения восстанавливается перерисовка.

<a id="api-enddocumentupdate"></a>

### `EndDocumentUpdate(token)`

**Назначение:** Завершает последнюю открытую пакетную операцию текущего скрипта.

**Сигнатура и параметры:** `window.external.EndDocumentUpdate(token)`.

DISPID **126** · API 1.1.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `token` | Да | Строка: непрозрачный токен, полученный соответствующим методом в этом контексте. |

**Возвращаемое значение:** `true` при успехе.

**Особенности, ограничения и ошибки:** При неправильном порядке закрытия, чужом или устаревшем токене возникает ошибка. Перерисовка восстанавливается и при аварийном завершении контекста.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var token = ext.BeginDocumentUpdate('Пустой демонстрационный пакет', '{}');
    try { ext.SetStatusBarText('Пакет открыт'); }
    finally {
        var closed = ext.EndDocumentUpdate(token);
        ext.MsgBox('EndDocumentUpdate: ' + closed);
    }
}
```

**Ожидаемый результат:** Появляется **«EndDocumentUpdate: true»**; группа закрыта. Поскольку DOM не менялся, полезной Undo-правки не создаётся.

<a id="работа-с-исходным-xml-документа"></a>

<a id="api-getsourcetext"></a>

### `GetSourceText()`

**Назначение:** Читает **полный актуальный XML** книги FB2/FBD, включая `description`, все `body` и `binary`.

**Сигнатура и параметры:** `window.external.GetSourceText()`.

DISPID **32** · FBE Next, типизированный COM-интерфейс.

Параметров нет.

**Возвращаемое значение:** Строка XML.

**Особенности, ограничения и ошибки:** В Source учитывает даже ещё не применённые изменения, не переключая режим редактора. Большие бинарные вложения увеличивают память и объём строки.

См. также · [`GetXML()`](#api-getxml), [`GetXMLDocument()`](#api-getxmldocument), [`ApplySourceText()`](#api-applysourcetext), [`SerializeCurrentDocument()`](#api-serializecurrentdocument).

**Пример → результат**

**Условие:** Большие вложения существенно увеличивают возвращаемую строку.

```javascript
function Run() {
    var ext = window.external;
    var xml = ext.GetSourceText();
    ext.MsgBox('Символов в XML: ' + xml.length +
               '; есть description: ' + (xml.indexOf('<description') >= 0));
}
```

**Ожидаемый результат:** Выводится длина полного XML и признак наличия `description` (обычно **`true`**). Книга не изменяется.

<a id="api-validatesourcetext"></a>

### `ValidateSourceText(xml)`

**Назначение:** Проверяет полный XML FB2/FBD штатным механизмом редактора до изменения книги.

**Сигнатура и параметры:** `window.external.ValidateSourceText(xml)`.

DISPID **33** · FBE Next, типизированный COM-интерфейс.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `xml` | Да | Строка: полный XML FB2/FBD. |

**Возвращаемое значение:** `true` для валидного XML, иначе `false`.

**Особенности, ограничения и ошибки:** Требуется открытая книга. Для проверки XML без книги используйте `ValidateXML()`. После отказа детали доступны через `GetLastSourceDiagnostic()`.

См. также · [`ValidateXML()`](#api-validatexml), [`ValidateCurrentDocument()`](#api-validatecurrentdocument), [`SetXML()`](#api-setxml).

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var valid = ext.ValidateSourceText('Это не XML');
    ext.MsgBox('Проверка: ' + valid);
}
```

**Ожидаемый результат:** Гарантированный отрицательный пример: **«Проверка: false»**. Открытая книга при этом не меняется.

<a id="api-getlastsourcediagnostic"></a>

### `GetLastSourceDiagnostic()`

**Назначение:** Получает подробности последней Source XML-операции.

**Сигнатура и параметры:** `window.external.GetLastSourceDiagnostic()`.

DISPID **34** · FBE Next, типизированный COM-интерфейс.

Параметров нет.

**Возвращаемое значение:** JSON-строка с полями `valid`, `message`, `line`, `column`.

**Особенности, ограничения и ошибки:** Это отдельная диагностика Source API, не путайте с `GetLastScriptingError()`. Глобальный `JSON` доступен не во всех режимах MSHTML.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    ext.ValidateSourceText('Это не XML');
    var json = ext.GetLastSourceDiagnostic();
    ext.MsgBox(json);
}
```

**Ожидаемый результат:** JSON с **`"valid":false`**, сообщением об ошибке и координатами `line`/`column`. Сообщение зависит от штатного парсера.

<a id="api-applysourcetext"></a>

### `ApplySourceText(xml, action)`

**Назначение:** Повторно проверяет и применяет XML целиком, создавая одну операцию Undo/Redo с названием `action`.

**Сигнатура и параметры:** `window.external.ApplySourceText(xml, action)`.

DISPID **35** · FBE Next, типизированный COM-интерфейс.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `xml` | Да | Строка: полный XML FB2/FBD. |
| `action` | Да | Строка: название операции в истории Undo. |

**Возвращаемое значение:** `true` при успешном применении, `false` при отказе.

**Особенности, ограничения и ошибки:** При невалидном XML документ остаётся неизменным. Не вызывайте внутри открытой группы `BeginDocumentUpdate`.

См. также · [`SetXML()`](#api-setxml), [`SetXMLDocument()`](#api-setxmldocument), [`GetSourceText()`](#api-getsourcetext), [`ValidateSourceText()`](#api-validatesourcetext).

**Пример → результат**

**Условие:** Это учебная **точная строковая замена**; для реальных структурных изменений предпочтителен XML-aware подход, например [сценарий Г](#complex-title). Не используйте внутри `BeginDocumentUpdate`.

```javascript
function Run() {
    var ext = window.external;
    var xml = ext.GetSourceText();
    var from = '<book-title>Черновик</book-title>';
    var to = '<book-title>Готово</book-title>';
    if (xml.indexOf(from) < 0) { ext.MsgBox('Нет точного совпадения'); return; }
    var changed = xml.replace(from, to);
    if (!ext.AskYesNo('Заменить название Черновик на Готово?')) return;
    if (!ext.ValidateSourceText(changed)) {
        ext.MsgBox(ext.GetLastSourceDiagnostic()); return;
    }
    var ok = ext.ApplySourceText(changed, 'Переименовать книгу');
    ext.MsgBox('Применение XML: ' + ok);
}
```

**Ожидаемый результат:** Для книги с точно указанной разметкой меняет заголовок на **«Готово»** и добавляет **одно Undo**. Без совпадения или при отмене ничего не делает.

<a id="api-validatecurrentdocument"></a>

### `ValidateCurrentDocument(optionsJson)`

**Назначение:** Выполняет штатную проверку текущего FB2/FBD **без передачи всего XML в JScript**.

**Сигнатура и параметры:** `window.external.ValidateCurrentDocument(optionsJson)`.

DISPID **143** · API 1.2.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `optionsJson` | Да | Строка JSON с параметрами операции; поля, значения по умолчанию и ограничения описаны ниже. |

**Возвращаемое значение:** JSON-строка с `schemaVersion`, `status`, `valid`, `diagnosticsComplete`, `errors`, `warnings`.

**Особенности, ограничения и ошибки:** Параметр обязателен и пока должен быть строкой `"{}"` (можно пробелы). В Source проверяется несохранённый текст; в Design/Description — detached DOM/stream. Не меняет Undo/Redo, выделение, режим и dirty-state. Для структурной проверки FBD действует его собственный контракт.

См. также · [`ValidateDocument()`](#api-validatedocument), [`ValidateXML()`](#api-validatexml), [`ValidateXMLDocument()`](#api-validatexmldocument).

**Пример → результат**

**Условие:** Не затрагивает dirty-state, выделение и Undo; в Source учитываются несохранённые изменения.

```javascript
function Run() {
    var ext = window.external;
    var json = ext.ValidateCurrentDocument('{}');
    ext.MsgBox(json);
}
```

**Ожидаемый результат:** Для корректного FB2, например: `{"schemaVersion":1,"status":"ok","valid":true,"diagnosticsComplete":true,"errors":[],"warnings":[]}`. При ошибке — `valid:false` и сведения о первой ошибке.

<!-- method-source: Выделение и закладки -->

<a id="api-createselectionbookmark"></a>

### `CreateSelectionBookmark()`

**Назначение:** Сохраняет состояние текущего выделения либо каретки.

**Сигнатура и параметры:** `window.external.CreateSelectionBookmark()`.

DISPID **119** · API 1.1.0.

Параметров нет.

**Возвращаемое значение:** Непрозрачный строковый токен.

**Особенности, ограничения и ошибки:** До 128 закладок на контекст. Закладка живёт только во время текущего скрипта; не сохраняйте её в настройках.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var mark = ext.CreateSelectionBookmark();
    ext.MsgBox('Закладка создана: ' + (mark.length > 0));
    ext.ReleaseSelectionBookmark(mark);
}
```

**Ожидаемый результат:** Выводится **`true`**; токен не имеет полезного для пользователя текстового представления и живёт до конца запуска скрипта.

<a id="api-restoreselectionbookmark"></a>

### `RestoreSelectionBookmark(token)`

**Назначение:** Возвращает каретку/выделение к сохранённому состоянию, если оно ещё допустимо.

**Сигнатура и параметры:** `window.external.RestoreSelectionBookmark(token)`.

DISPID **120** · API 1.1.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `token` | Да | Строка: непрозрачный токен, полученный соответствующим методом в этом контексте. |

**Возвращаемое значение:** `true` при успешном восстановлении, иначе `false`.

**Особенности, ограничения и ошибки:** Не переключает режим. Смена документа, версии MSHTML, содержимого Source или значения соответствующих полей Description может инвалидировать закладку.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var mark = ext.CreateSelectionBookmark();
    try {
        var restored = ext.RestoreSelectionBookmark(mark);
        ext.MsgBox('Восстановлено: ' + restored);
    } finally { ext.ReleaseSelectionBookmark(mark); }
}
```

**Ожидаемый результат:** Если между вызовами документ и режим не менялись, **«Восстановлено: true»**; при инвалидированной закладке `false`.

<a id="api-releaseselectionbookmark"></a>

### `ReleaseSelectionBookmark(token)`

**Назначение:** Явно освобождает сохранённую закладку.

**Сигнатура и параметры:** `window.external.ReleaseSelectionBookmark(token)`.

DISPID **121** · API 1.1.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `token` | Да | Строка: непрозрачный токен, полученный соответствующим методом в этом контексте. |

**Возвращаемое значение:** `true` при освобождении, `false` для неизвестной или уже удалённой закладки.

**Особенности, ограничения и ошибки:** Оставшиеся закладки освобождаются автоматически в конце контекста скрипта.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var mark = ext.CreateSelectionBookmark();
    var first = ext.ReleaseSelectionBookmark(mark);
    var second = ext.ReleaseSelectionBookmark(mark);
    ext.MsgBox('Первый вызов: ' + first + '; повторный: ' + second);
}
```

**Ожидаемый результат:** **«Первый вызов: true; повторный: false»**. Это позволяет проверить освобождение временного ресурса.

<a id="api-getselectiontext"></a>

### `GetSelectionText()`

**Назначение:** Получает обычный текст выделения.

**Сигнатура и параметры:** `window.external.GetSelectionText()`.

DISPID **122** · API 1.1.0.

Параметров нет.

**Возвращаемое значение:** Строка, `""` при отсутствии текстового выделения.

**Особенности, ограничения и ошибки:** Работает с выделением Body, Source и полей Description. В Source читает только выделенный диапазон Scintilla, не полный XML.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var selected = ext.GetSelectionText();
    ext.MsgBox(selected ? 'Выделено: ' + selected : 'Текст не выделен');
}
```

**Ожидаемый результат:** При выделении слова «Москва» выводится **«Выделено: Москва»**; без текстового выделения — соответствующее сообщение.

<a id="api-getselectionhtml"></a>

### `GetSelectionHtml()`

**Назначение:** Получает HTML-представление выделения.

**Сигнатура и параметры:** `window.external.GetSelectionHtml()`.

DISPID **123** · API 1.1.0.

Параметров нет.

**Возвращаемое значение:** HTML-строка.

**Особенности, ограничения и ошибки:** Для Source результат содержит HTML-экранированный выбранный исходный текст. Поддерживается также control-выделение.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var html = ext.GetSelectionHtml();
    ext.MsgBox(html || '(нет HTML-выделения)');
}
```

**Ожидаемый результат:** Для выделенного форматированного фрагмента выводится его HTML, например с тегами `<EM>`/`<STRONG>`; в Source — HTML-экранированный текст XML.

<a id="api-getselectioninfo"></a>

### `GetSelectionInfo()`

**Назначение:** Описывает тип и объём текущего выделения без передачи его содержимого.

**Сигнатура и параметры:** `window.external.GetSelectionInfo()`.

DISPID **124** · API 1.1.0.

Параметров нет.

**Возвращаемое значение:** JSON-строка с `schemaVersion`, `view`, `type`, `textLength`, `controlCount`.

**Особенности, ограничения и ошибки:** `view`: `design`, `description`, `source`; `type`: `text`, `control`, `none`; длина измеряется в единицах UTF-16, включая пары для supplementary-символов.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var json = ext.GetSelectionInfo();
    ext.MsgBox(json);
}
```

**Ожидаемый результат:** Для шести выделенных букв в Design — JSON наподобие `{"schemaVersion":1,"view":"design","type":"text","textLength":6,"controlCount":0}`. Книга не изменяется.

<!-- method-source: Диалоги и пользовательский ввод -->

<a id="msgbox"></a>

<a id="api-msgbox"></a>

### `MsgBox(message)`

**Назначение:** Показывает информационное окно с одной кнопкой «ОК».

**Сигнатура и параметры:** `window.external.MsgBox(message)`.

DISPID **9** · классический FBE.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `message` | Да | Строка сообщения. |

**Возвращаемое значение:** Результат не используется.

**Особенности, ограничения и ошибки:** Модальное сообщение приостанавливает выполнение до закрытия. Для выбора нескольких вариантов и явного статуса отмены используйте `ShowMessage`.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    ext.MsgBox('Проверка выполнена: найдено 3 совпадения.');
}
```

**Ожидаемый результат:** Появится модальное информационное окно с приведённым текстом и кнопкой **ОК**.

<a id="askyesno"></a>

<a id="api-askyesno"></a>

### `AskYesNo(message)`

**Назначение:** Запрашивает у пользователя ответ «Да» или «Нет».

**Сигнатура и параметры:** `window.external.AskYesNo(message)`.

DISPID **10** · классический FBE.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `message` | Да | Строка сообщения. |

**Возвращаемое значение:** `true` только при выборе «Да».

**Особенности, ограничения и ошибки:** Выполняйте действие только при результате `true`. Для отдельного статуса отмены используйте `ShowMessage` с `yesnocancel`.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var accepted = ext.AskYesNo('Создать отчёт?');
    ext.MsgBox(accepted ? 'Пользователь согласился' : 'Пользователь отказался');
}
```

**Ожидаемый результат:** Нажатие **«Да»** возвращает `true`, **«Нет»** — `false`; второй диалог это покажет.

<a id="inputbox"></a>

<a id="api-inputbox"></a>

### `InputBox(prompt, title, value)`

**Назначение:** Отображает старое окно ввода текста.

**Сигнатура и параметры:** `window.external.InputBox(prompt, title, value)`.

DISPID **23** · классический FBE.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `prompt` | Да | Строка приглашения. |
| `title` | Да | Строка заголовка окна. |
| `value` | Да | Строка: начальный текст или новое значение. |

**Возвращаемое значение:** Введённая строка после подтверждения; при отмене — `""`.

**Особенности, ограничения и ошибки:** Чтобы отличить отмену от подтверждения пустой строки, сразу вызывайте `GetModalResult()`.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var text = ext.InputBox('Введите автора', 'Метаданные', 'А. Пушкин');
    var ok = (ext.GetModalResult() == 6);
    ext.MsgBox(ok ? 'Введено: ' + text : 'Ввод отменён');
}
```

**Ожидаемый результат:** Если нажать подтверждение, не меняя поле: **«Введено: А. Пушкин»**. При отмене — **«Ввод отменён»**.

<a id="getmodalresult"></a>

<a id="api-getmodalresult"></a>

### `GetModalResult()`

**Назначение:** Возвращает код последнего диалога `InputBox`.

**Сигнатура и параметры:** `window.external.GetModalResult()`.

DISPID **24** · классический FBE.

Параметров нет.

**Возвращаемое значение:** Числовой код: `6` (`IDYES`) при подтверждении, обычно `2` (`IDCANCEL`) при отмене.

**Особенности, ограничения и ошибки:** Это состояние старого InputBox; новый `InputBoxEx` на него не влияет.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var answer = ext.InputBox('Введите число', 'Проверка', '10');
    var code = ext.GetModalResult();
    ext.MsgBox('Код диалога: ' + code);
}
```

**Ожидаемый результат:** Для подтверждения — **`6`** (`IDYES`), для отмены обычно **`2`** (`IDCANCEL`).

<a id="api-selectopenfile"></a>

### `SelectOpenFile(optionsJson)`

**Назначение:** Открывает системный диалог выбора существующего файла или нескольких файлов.

**Сигнатура и параметры:** `window.external.SelectOpenFile(optionsJson)`.

DISPID **115** · API 1.0.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `optionsJson` | Да | Строка JSON с параметрами операции; поля, значения по умолчанию и ограничения описаны ниже. |

**Возвращаемое значение:** JSON-строка `{"status":"ok","path":"..."}` либо с `paths`, при отмене `{"status":"cancelled"}`.

**Особенности, ограничения и ошибки:** Опции: `title`, `initialDirectory`, `initialFileName`, `defaultExtension`, `multiSelect`, `filters`. Выбор не открывает книгу в редакторе.

**Пример → результат**

**Условие:** Метод только выбирает путь, **не открывает книгу** в FBE.

```javascript
function Run() {
    var ext = window.external;
    var json = ext.SelectOpenFile(
        '{"title":"Открыть FB2","filters":[{"name":"Книги FB2","pattern":"*.fb2"}]}');
    ext.MsgBox(json);
}
```

**Ожидаемый результат:** После выбора книги — JSON наподобие `{"status":"ok","path":"D:\\Books\\Book.fb2"}`; при закрытии окна — `{"status":"cancelled"}`.

<a id="api-selectsavefile"></a>

### `SelectSaveFile([title[, initialFolder[, filter[, fileName]]]])`

**Назначение:** Предлагает пользователю выбрать путь для сохранения файла.

**Сигнатура и параметры:** `window.external.SelectSaveFile([title[, initialFolder[, filter[, fileName]]]])` для позиционных строк. Вызов `window.external.SelectSaveFile(optionsJson)` принимает строку с JSON-объектом опций.

DISPID **116** · API 1.0.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `optionsJson` | Да | Строка JSON с параметрами операции; поля, значения по умолчанию и ограничения описаны ниже. |

**Возвращаемое значение:** JSON-строка с `status` и `path` (или `status:"cancelled"`).

**Особенности, ограничения и ошибки:** Сам файл **не записывает**. При существующем файле пользователь должен подтвердить замену. `multiSelect:true` не поддерживается.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var json = ext.SelectSaveFile(
        '{"title":"Куда сохранить отчёт","defaultExtension":"txt"}');
    ext.MsgBox(json);
}
```

**Ожидаемый результат:** После выбора пути — `status:"ok"` и `path`; при отмене — `status:"cancelled"`. **Никакого файла пока не создано.**

<a id="api-selectfolder"></a>

### `SelectFolder([title[, initialFolder]])`

**Назначение:** Выбирает существующий каталог или несколько каталогов.

**Сигнатура и параметры:** `window.external.SelectFolder([title[, initialFolder]])` для позиционных строк. Вызов `window.external.SelectFolder(optionsJson)` принимает строку с JSON-объектом опций.

DISPID **117** · API 1.0.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `optionsJson` | Да | Строка JSON с параметрами операции; поля, значения по умолчанию и ограничения описаны ниже. |

**Возвращаемое значение:** JSON-строка с `status` и `path`/`paths`.

**Особенности, ограничения и ошибки:** Поддерживает `multiSelect`. Поле `filters` для каталогов недопустимо.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var json = ext.SelectFolder('{"title":"Каталог для отчётов"}');
    ext.MsgBox(json);
}
```

**Ожидаемый результат:** При выборе папки — JSON с `status:"ok"` и полем `path`, при отмене — `{"status":"cancelled"}`.

<a id="api-inputboxex"></a>

### `InputBoxEx(optionsJson)`

**Назначение:** Показывает современный диалог ввода с отдельным признаком подтверждения.

**Сигнатура и параметры:** `window.external.InputBoxEx(optionsJson)`.

DISPID **118** · API 1.0.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `optionsJson` | Да | Строка JSON с параметрами операции; поля, значения по умолчанию и ограничения описаны ниже. |

**Возвращаемое значение:** JSON-строка: `{"accepted":true,"value":"..."}` либо `{"accepted":false,"value":""}`.

**Особенности, ограничения и ошибки:** Строковые поля `title`, `prompt`, `value` необязательны. При ошибке возвращается `status:"error"`, `code`, `hresult`, `message`. Старый `GetModalResult()` не изменяется.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var json = ext.InputBoxEx(
        '{"title":"Подпись","prompt":"Введите имя","value":"Михаил"}');
    ext.MsgBox(json);
}
```

**Ожидаемый результат:** При ОК без изменений — `{"accepted":true,"value":"Михаил"}`; при отмене — `{"accepted":false,"value":""}`. Состояние старого `GetModalResult()` не меняется.

<!-- method-source: Описание книги и жанры -->

<a id="genrepopup"></a>

<a id="api-genrepopup"></a>

### `GenrePopup(element, x, y)`

**Назначение:** Открывает меню выбора жанра FB2 в указанной точке экрана.

**Сигнатура и параметры:** `window.external.GenrePopup(element, x, y)`.

DISPID **4** · классический FBE.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `element` | Да | DOM-элемент MSHTML, к которому применяется операция. |
| `x` | Да | Число: горизонтальная координата меню в пикселях. |
| `y` | Да | Число: вертикальная координата меню в пикселях. |

**Возвращаемое значение:** Идентификатор жанра строкой либо `null` при отмене.

**Особенности, ограничения и ошибки:** Координаты `x`/`y` — экранные пиксели, например из `event.screenX/screenY`; первый аргумент оставлен для совместимости.

**Пример → результат**

**Условие:** В реальном обработчике нажатия мыши используйте `event.screenX`/`event.screenY`; центр экрана здесь только для демонстрации.

```javascript
function Run() {
    var ext = window.external;
    var x = Math.floor(window.screen.width / 2);
    var y = Math.floor(window.screen.height / 2);
    var genre = ext.GenrePopup(document.body, x, y);
    ext.MsgBox(genre == null ? 'Жанр не выбран' : 'Код жанра: ' + genre);
}
```

**Ожидаемый результат:** Появляется меню жанров. После выбора, например «Фэнтези», возвращается код жанра (часто `sf_fantasy`); при отмене — `null`.

<a id="getextendedstyle"></a>

<a id="api-getextendedstyle"></a>

### `GetExtendedStyle(elementId)`

**Назначение:** Читает состояние расширенного показа элемента описания по его идентификатору.

**Сигнатура и параметры:** `window.external.GetExtendedStyle(elementId)`.

DISPID **12** · классический FBE.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `elementId` | Да | Строка: ID элемента Description. |

**Возвращаемое значение:** `true` или `false`.

**Особенности, ограничения и ошибки:** Читает настройку отображения дополнительного поля Description; не возвращает CSS-стиль произвольного абзаца.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var shown = ext.GetExtendedStyle('annotation');
    ext.MsgBox('Расширенный показ annotation: ' + shown);
}
```

**Ожидаемый результат:** `true` или `false` в зависимости от сохранённой настройки показа аннотации.

<a id="descshowelement"></a>

<a id="api-descshowelement"></a>

### `DescShowElement(elementId, show)`

**Назначение:** Включает или выключает расширенный показ элемента описания, сохраняя настройку.

**Сигнатура и параметры:** `window.external.DescShowElement(elementId, show)`.

DISPID **13** · классический FBE.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `elementId` | Да | Строка: ID элемента Description. |
| `show` | Да | Логическое значение: показать (`true`) или скрыть (`false`). |

**Возвращаемое значение:** Результат не используется.

**Особенности, ограничения и ошибки:** Работает с известными идентификаторами дополнительных полей Description. Это управление формой, а не произвольное добавление XML-элементов.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var before = ext.GetExtendedStyle('annotation');
    try {
        ext.DescShowElement('annotation', !before);
        ext.MsgBox('Новая настройка: ' + ext.GetExtendedStyle('annotation'));
    } finally { ext.DescShowElement('annotation', before); }
}
```

**Ожидаемый результат:** В окне отображается **значение, противоположное исходному**. Затем настройка возвращается к исходному состоянию.

<a id="descshowmenu"></a>

<a id="api-descshowmenu"></a>

### `DescShowMenu(button, x, y)`

**Назначение:** Показывает меню элементов Description у кнопки в экранной точке.

**Сигнатура и параметры:** `window.external.DescShowMenu(button, x, y)`.

DISPID **14** · классический FBE.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `button` | Да | DOM-элемент кнопки Description. |
| `x` | Да | Число: горизонтальная координата меню в пикселях. |
| `y` | Да | Число: вертикальная координата меню в пикселях. |

**Возвращаемое значение:** Строка ID элемента или пустое значение при отсутствии выбора.

**Особенности, ограничения и ошибки:** Для координат также используется `event.screenX/screenY`.

**Пример → результат**

**Условие:** В обработчике мыши берите экранные координаты из события; здесь выбран центр первичного экрана.

```javascript
function Run() {
    var ext = window.external;
    var x = Math.floor(window.screen.width / 2);
    var y = Math.floor(window.screen.height / 2);
    var chosen = ext.DescShowMenu(document.body, x, y);
    ext.MsgBox(chosen ? 'Выбран элемент: ' + chosen : 'Элемент не выбран');
}
```

**Ожидаемый результат:** Открывается меню элементов Description. При выборе возвращается идентификатор элемента; при закрытии без выбора — пустое значение.

<!-- method-source: Строка состояния, прогресс и отмена -->

<a id="setstatusbartext"></a>

<a id="api-setstatusbartext"></a>

### `SetStatusBarText(text)`

**Назначение:** Устанавливает произвольный текст в строке состояния редактора.

**Сигнатура и параметры:** `window.external.SetStatusBarText(text)`.

DISPID **25** · классический FBE.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `text` | Да | Строка текста. |

**Возвращаемое значение:** Результат не используется.

**Особенности, ограничения и ошибки:** Штатное временное сообщение может смениться контекстным текстом редактора. Для вложенной работы с восстановлением актуального статуса используйте статусный стек API 1.4.0.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    ext.SetStatusBarText('Скрипт: обработано 10 из 20 абзацев');
}
```

**Ожидаемый результат:** Надпись **«Скрипт: обработано 10 из 20 абзацев»** появляется в строке состояния FBE; текст может позднее смениться штатным сообщением.

<a id="api-beginprogress"></a>

### `BeginProgress(title, maximum)`

**Назначение:** Создаёт системное окно прогресса с возможностью отмены.

**Сигнатура и параметры:** `window.external.BeginProgress(title, maximum)`.

DISPID **127** · API 1.1.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `title` | Да | Строка заголовка окна. |
| `maximum` | Да | Число: целое от 1 до 4294967295, общий объём работы. |

**Возвращаемое значение:** Непрозрачный токен.

**Особенности, ограничения и ошибки:** `maximum` — целое от 1 до 4294967295. На UI-потоке может быть одно активное окно; вызовы требуют активного контекста.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var token = ext.BeginProgress('Проверка примера', 3);
    try { ext.SetProgress(token, 1, 'Первый шаг'); }
    finally { ext.EndProgress(token); }
}
```

**Ожидаемый результат:** Открывается стандартное окно прогресса с максимумом **3**, после завершения окна оно закрывается. `token` — внутренний идентификатор, а не числовой процент.

<a id="api-setprogress"></a>

### `SetProgress(token, value, message)`

**Назначение:** Обновляет количество обработанных элементов и подпись в окне прогресса.

**Сигнатура и параметры:** `window.external.SetProgress(token, value, message)`.

DISPID **128** · API 1.1.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `token` | Да | Строка: непрозрачный токен, полученный соответствующим методом в этом контексте. |
| `value` | Да | Число: целое от 0 до заданного `maximum`. |
| `message` | Да | Строка сообщения. |

**Возвращаемое значение:** `true` при успехе.

**Особенности, ограничения и ошибки:** `value` — целое в диапазоне от 0 до `maximum`; метод не приводит к произвольному выполнению очереди UI.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var token = ext.BeginProgress('Обработка страниц', 4);
    try {
        var ok = ext.SetProgress(token, 2, 'Страница 2 из 4');
        ext.MsgBox('Обновление прогресса: ' + ok);
    } finally { ext.EndProgress(token); }
}
```

**Ожидаемый результат:** Прогресс показывает **2 из 4**, подпись «Страница 2 из 4», вызов возвращает **`true`**.

<a id="api-isprogresscancelled"></a>

### `IsProgressCancelled(token)`

**Назначение:** Проверяет, нажал ли пользователь кнопку отмены.

**Сигнатура и параметры:** `window.external.IsProgressCancelled(token)`.

DISPID **129** · API 1.1.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `token` | Да | Строка: непрозрачный токен, полученный соответствующим методом в этом контексте. |

**Возвращаемое значение:** `true` или `false`.

**Особенности, ограничения и ошибки:** Отмена **кооперативная**: именно скрипт должен прекратить работу; уже сделанные изменения автоматически не откатываются.

**Пример → результат**

**Условие:** Это не обработчик событий и не универсальная «отзывчивая пауза»: вызывайте проверку в естественных точках длительного алгоритма.

```javascript
function Run() {
    var ext = window.external;
    var token = ext.BeginProgress('Отмена', 100);
    try {
        var cancelled = ext.IsProgressCancelled(token);
        ext.SetStatusBarText(cancelled ? 'Запрошена отмена' : 'Отмена не запрошена');
    } finally { ext.EndProgress(token); }
}
```

**Ожидаемый результат:** Сразу после открытия обычно **`false`**. Если пользователь успевает нажать «Отмена» и событие доставлено диалогу, последующая проверка выдаст `true`.

<a id="api-endprogress"></a>

### `EndProgress(token)`

**Назначение:** Закрывает окно прогресса и освобождает связанные ресурсы.

**Сигнатура и параметры:** `window.external.EndProgress(token)`.

DISPID **130** · API 1.1.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `token` | Да | Строка: непрозрачный токен, полученный соответствующим методом в этом контексте. |

**Возвращаемое значение:** `true` при успехе.

**Особенности, ограничения и ошибки:** Вызывайте в `finally`; при завершении контекста окно также закрывается автоматически.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var token = ext.BeginProgress('Завершение', 1);
    try { ext.SetProgress(token, 1, 'Готово'); }
    finally { ext.MsgBox('EndProgress: ' + ext.EndProgress(token)); }
}
```

**Ожидаемый результат:** **`EndProgress: true`**; окно прогресса закрыто, ресурсы освобождены.

<!-- method-source: Двоичные вложения, текстовые файлы и пути -->

<a id="getbinarysize"></a>

<a id="api-getbinarysize"></a>

### `GetBinarySize(data)`

**Назначение:** Возвращает размер бинарного содержимого вложения в байтах.

**Сигнатура и параметры:** `window.external.GetBinarySize(data)`.

DISPID **6** · классический FBE.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `data` | Да | Исходное COM-значение `binary.base64data` из DOM FBE, а не текст Base64, путь или результат `String(data)`. |

**Возвращаемое значение:** Целое число.

**Особенности, ограничения и ошибки:** Передавайте `binary.base64data` — **двоичную строку**, а не текст кодировки base64.

**Пример → результат**

**Условие:** Откройте FB2 с хотя бы одним binary-вложением.

```javascript
function Run() {
    var ext = window.external;
    var binbox = document.all.binobj;
    if (!binbox) { ext.MsgBox('Контейнер binary отсутствует'); return; }
    var nodes = binbox.getElementsByTagName('DIV');
    if (!nodes.length) { ext.MsgBox('У книги нет вложений'); return; }
    var data = nodes[0].base64data;
    ext.MsgBox('Размер первого вложения: ' + ext.GetBinarySize(data) + ' Б');
}
```

**Ожидаемый результат:** Если первое вложение занимает **15342 байта**, появится «Размер первого вложения: 15342 Б». Считываются именно декодированные бинарные данные, не текст base64.

<a id="savebinary"></a>

<a id="api-savebinary"></a>

### `SaveBinary(path, data, prompt)`

**Назначение:** Сохраняет двоичные данные в отдельный файл.

**Сигнатура и параметры:** `window.external.SaveBinary(path, data, prompt)`.

DISPID **11** · классический FBE.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `path` | Да | Строка пути к файлу; требования к абсолютности и существованию приведены ниже. |
| `data` | Да | Исходное COM-значение `binary.base64data` из DOM FBE, а не текст Base64, путь или результат `String(data)`. |
| `prompt` | Да | Логическое значение: разрешить диалог выбора файла. |

**Возвращаемое значение:** `true` после полной записи либо `false` при отмене/ошибке.

**Особенности, ограничения и ошибки:** При `prompt = true` открывается стандартный диалог Save As и подтверждение замены. При `prompt = false` файл по `path` создаётся без показа диалога. Если он уже существует, метод не заменяет его и возвращает `false`.

**Пример → результат**

**Условие:** Выберите действительно нужное вложение; расширение и формат файла должны соответствовать его MIME-типу. При `prompt:true` возможно подтверждение перезаписи.

```javascript
function Run() {
    var ext = window.external;
    var binbox = document.all.binobj;
    if (!binbox) return;
    var nodes = binbox.getElementsByTagName('DIV');
    if (!nodes.length) { ext.MsgBox('Вложений нет'); return; }
    var suggestedName = String(nodes[0].all.id.value);
    var ok = ext.SaveBinary(suggestedName, nodes[0].base64data, true);
    ext.MsgBox(ok ? 'Сохранено выбранное вложение' : 'Отменено или ошибка записи');
}
```

**Ожидаемый результат:** Откроется диалог Save As; после подтверждённой записи — **`true`**, при отмене — **`false`**.

<a id="getimagedimsbypath"></a>

<a id="api-getimagedimsbypath"></a>

### `GetImageDimsByPath(path)`

**Назначение:** Читает ширину и высоту изображения по пути.

**Сигнатура и параметры:** `window.external.GetImageDimsByPath(path)`.

DISPID **17** · классический FBE.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `path` | Да | Строка пути к файлу; требования к абсолютности и существованию приведены ниже. |

**Возвращаемое значение:** Строка вида `"640x480"`, либо `""` при ошибке.

**Особенности, ограничения и ошибки:** Читает изображение с диска без добавления в книгу. Перед вызовом проверяйте путь и доступность файла; формат результата сохраняет исторический контракт.

**Пример → результат**

**Условие:** Замените путь на реальный путь к PNG/JPEG или другому поддерживаемому изображению.

```javascript
function Run() {
    var ext = window.external;
    var path = 'C:\\Pictures\\cover.jpg';
    var dims = ext.GetImageDimsByPath(path);
    ext.MsgBox(dims ? 'Размер: ' + dims : 'Нет файла / неподдерживаемый формат');
}
```

**Ожидаемый результат:** Для существующего изображения **600×900** — **`600x900`**. При отсутствии указанного файла — пустая строка и сообщение о невозможности определить размер.

<a id="getimagedimsbydata"></a>

<a id="api-getimagedimsbydata"></a>

### `GetImageDimsByData(data)`

**Назначение:** Определяет размеры изображения по бинарному содержимому.

**Сигнатура и параметры:** `window.external.GetImageDimsByData(data)`.

DISPID **18** · классический FBE.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `data` | Да | Исходное COM-значение `binary.base64data` из DOM FBE, а не текст Base64, путь или результат `String(data)`. |

**Возвращаемое значение:** Строка вида `"640x480"`, либо `""`.

**Особенности, ограничения и ошибки:** Передавайте `base64data`, а не произвольный JS-текст.

**Пример → результат**

**Условие:** Откройте книгу, содержащую изображение в разделе `binary`.

```javascript
function Run() {
    var ext = window.external;
    var binbox = document.all.binobj;
    if (!binbox) return;
    var nodes = binbox.getElementsByTagName('DIV');
    for (var i = 0; i < nodes.length; i++) {
        var type = nodes[i].all.type.value;
        if (type.indexOf('image/') !== 0) continue;
        ext.MsgBox('Первое изображение: ' + ext.GetImageDimsByData(nodes[i].base64data));
        return;
    }
    ext.MsgBox('Изображений среди вложений нет');
}
```

**Ожидаемый результат:** Например, **«Первое изображение: 600x900»**; если вложения не являются изображениями — отдельное сообщение.

<a id="api-getbinaryinfo"></a>

### `GetBinaryInfo(id)`

**Назначение:** Получает фактические сведения о вложении текущей книги без изменения документа.

**Сигнатура и параметры:** `window.external.GetBinaryInfo(id)`.

DISPID **147** · API 1.3.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `id` | Да | Строка: ID вложения без начального `#`. |

**Возвращаемое значение:** JSON-строка с `schemaVersion:1`, `id`, `mimeType`, размером `size` в байтах, `width`, `height` и `referenceCount`.

**Особенности, ограничения и ошибки:** Размер берётся из исходных бинарных данных. Для неподдерживаемого изображения и не-изображения размеры равны `null`; `referenceCount` считает ссылки в теле и описании, включая назначения обложек. `null` означает, что старый хост обнаружил ссылку без определяемого местоположения. Отсутствующий ID вызывает COM-ошибку `0x80070490`. В Source метод явно отклоняется, чтобы не читать устаревший Body. Выделение, dirty-state и Undo/Redo не меняются.

**Пример → результат**

**Условие:** API 1.3.0, режим Design/Description, вложение `обложка.png` существует.

```javascript
function Run() {
    var ext = window.external;
    try {
        ext.MsgBox(ext.GetBinaryInfo('обложка.png'));
    } catch (e) {
        ext.MsgBox('Не удалось получить сведения: ' + e.description);
    }
}
```

**Ожидаемый результат:** Например, `{"schemaVersion":1,"id":"обложка.png","mimeType":"image/png","size":15342,"width":600,"height":800,"referenceCount":1}`. Значения зависят от исходного вложения; байты не передаются строкой в JScript.

<a id="api-generateuniquebinaryid"></a>

### `GenerateUniqueBinaryId(preferredName)`

**Назначение:** Подбирает допустимый свободный XML ID для будущего вложения.

**Сигнатура и параметры:** `window.external.GenerateUniqueBinaryId(preferredName)`.

DISPID **148** · API 1.3.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `preferredName` | Да | Строка: желаемое имя нового ID. |

**Возвращаемое значение:** Строка с нормализованным именем и, при конфликте, суффиксом `_0`, `_1` и т. д.

**Особенности, ограничения и ошибки:** Сохраняет кириллицу и допустимый Unicode, заменяет недопустимые символы и некорректные суррогатные пары. Путь превращается в имя файла. Пустое имя нормализуется в `image`. Метод не создаёт и не резервирует объект; фактическое добавление ещё раз проверит конфликт. В Source возвращает `E_NOTIMPL`.

**Пример → результат**

**Условие:** API 1.3.0, Design/Description; вложение `обложка.png` уже есть, а `обложка.png_0` свободно.

```javascript
function Run() {
    var ext = window.external;
    try {
        ext.MsgBox(ext.GenerateUniqueBinaryId('обложка.png'));
    } catch (e) {
        ext.MsgBox('Не удалось подобрать ID: ' + e.description);
    }
}
```

**Ожидаемый результат:** **`обложка.png_0`**. Книга не меняется; если исходное имя свободно, результатом будет само имя.

<a id="api-addbinaryfromfile"></a>

### `AddBinaryFromFile(path, preferredId[, mimeType])`

**Назначение:** Читает файл и добавляет его исходные байты в текущую книгу.

**Сигнатура и параметры:** `window.external.AddBinaryFromFile(path, preferredId[, mimeType])`.

DISPID **149** · API 1.3.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `path` | Да | Строка пути к файлу; требования к абсолютности и существованию приведены ниже. |
| `preferredId` | Да | Строка: желаемый ID; пустая строка использует имя файла. |
| `mimeType` | Нет | Строка MIME-типа; при отсутствии используется определение по содержимому. |

**Возвращаемое значение:** Фактический ID добавленного объекта строкой.

**Особенности, ограничения и ошибки:** Пустой `preferredId` использует имя файла; конфликт получает свободный суффикс. MIME поддерживаемого изображения определяется по содержимому, для неоднозначного не-изображения его нужно указать явно. Перекодирование не выполняется. Успех создаёт одну операцию штатного Undo и обновляет вложения, размеры изображений и списки обложек. В Source и внутри открытой Undo-группы вызов отклоняется до изменений. Общие лимиты приведены в [ограничениях бинарного API](#binary-api-limits).

**Пример → результат**

**Условие:** API 1.3.0, Design/Description; файл `D:\Images\обложка.png` существует. Метод меняет книгу; сначала проверьте на тестовом FB2/FBD.

```javascript
function Run() {
    var ext = window.external;
    try {
        var id = ext.AddBinaryFromFile('D:\\Images\\обложка.png', 'обложка.png');
        ext.MsgBox('Добавлено вложение: ' + id);
    } catch (e) {
        ext.MsgBox('Добавление не выполнено: ' + e.description);
    }
}
```

**Ожидаемый результат:** **«Добавлено вложение: обложка.png»**, либо ID с суффиксом при конфликте. Книга становится изменённой, Undo удаляет добавленный объект, Redo возвращает его. Сохранение книги на диск автоматически не запускается.

<a id="api-replacebinaryfromfile"></a>

### `ReplaceBinaryFromFile(id, path[, mimeType])`

**Назначение:** Заменяет данные существующего вложения, сохраняя его ID и ссылки в книге.

**Сигнатура и параметры:** `window.external.ReplaceBinaryFromFile(id, path[, mimeType])`.

DISPID **150** · API 1.3.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `id` | Да | Строка: ID вложения без начального `#`. |
| `path` | Да | Строка пути к файлу; требования к абсолютности и существованию приведены ниже. |
| `mimeType` | Нет | Строка MIME-типа; при отсутствии используется определение по содержимому. |

**Возвращаемое значение:** `true` после успешной замены; ошибки выдаются через COM.

**Особенности, ограничения и ошибки:** Проверяет файл, MIME и содержимое так же, как `AddBinaryFromFile`. Используемое изображение нельзя заменить не-изображением. Обновляет размеры, ImagesInfo, списки обложек и отображение изображений. Совпадающие байты и MIME не создают лишнего Undo. Отмена восстанавливает прежние байты и метаданные; Source и открытые Undo-группы не поддерживаются.

**Пример → результат**

**Условие:** API 1.3.0, Design/Description; объект `обложка.png` и файл `D:\Images\новая.png` существуют. Метод меняет книгу; используйте тестовую копию.

```javascript
function Run() {
    var ext = window.external;
    try {
        var ok = ext.ReplaceBinaryFromFile('обложка.png', 'D:\\Images\\новая.png');
        ext.MsgBox('Вложение заменено: ' + ok);
    } catch (e) {
        ext.MsgBox('Замена не выполнена: ' + e.description);
    }
}
```

**Ожидаемый результат:** **«Вложение заменено: true»**. Ссылки по-прежнему указывают на `#обложка.png`, но отображаются новые данные. Одно Undo возвращает прежнее вложение; одинаковый файл не добавляет операцию отмены.

<a id="api-removebinary"></a>

### `RemoveBinary(id[, removeReferences])`

**Назначение:** Удаляет вложение с явным контролем ссылок на него.

**Сигнатура и параметры:** `window.external.RemoveBinary(id[, removeReferences])`.

DISPID **151** · API 1.3.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `id` | Да | Строка: ID вложения без начального `#`. |
| `removeReferences` | Нет | Логическое значение; по умолчанию `false`. Значение `true` разрешает удалить поддерживаемые ссылки. |

**Возвращаемое значение:** `true` при успешном удалении; отсутствие ID и небезопасные ссылки вызывают COM-ошибку.

**Особенности, ограничения и ошибки:** По умолчанию `removeReferences:false`: используемый объект не удаляется. С `true` допускается удалить вместе с ним поддерживаемые блочные/строчные изображения и очистить обложки. Неизвестные типы ссылок и обёртки с дополнительным содержимым приводят к отказу до изменений. Подробные правила — в [ограничениях бинарного API](#binary-api-limits). Объект, ссылки, обложки и выделение восстанавливаются одним Undo; Redo повторяет удаление. Source и открытые Undo-группы отклоняются.

**Пример → результат**

**Условие:** API 1.3.0, Design/Description; объект `unused.png` существует. Метод меняет книгу; используйте тестовую копию.

```javascript
function Run() {
    var ext = window.external;
    try {
        var ok = ext.RemoveBinary('unused.png');
        ext.MsgBox('Вложение удалено: ' + ok);
    } catch (e) {
        ext.MsgBox('Удаление не выполнено: ' + e.description);
    }
}
```

**Ожидаемый результат:** **«Вложение удалено: true»**, если ссылок нет. Если объект используется, вызов выдаст ошибку и сохранит книгу. Передача `true` вторым аргументом — отдельное явное разрешение удалить поддерживаемые изображения/обложки вместе с объектом.

<a id="api-saveallbinaries"></a>

### `SaveAllBinaries(directory[, overwritePolicy])`

**Назначение:** Экспортирует все вложения, включая не-изображения, без изменения книги.

**Сигнатура и параметры:** `window.external.SaveAllBinaries(directory[, overwritePolicy])`.

DISPID **152** · API 1.3.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `directory` | Да | Строка пути к каталогу. |
| `overwritePolicy` | Нет | Строка: `skip` (по умолчанию), `fail` или `replace`. |

**Возвращаемое значение:** JSON-строка с `schemaVersion:1`, `status`, счётчиками `saved`, `skipped`, `errors` и массивом `objects`. Для каждого объекта возвращаются `id`, `fileName`, `status` и `hresult`.

**Особенности, ограничения и ошибки:** Каталог должен существовать. Политика `skip` по умолчанию пропускает существующие файлы; `fail` считает конфликт ошибкой; `replace` разрешает атомарную замену. Байты сохраняются без перекодирования. Имена защищены от выхода за каталог, недопустимых символов, DOS device names и совпадений без учёта регистра. Частичный экспорт имеет `status:"error"`; уже экспортированные файлы не удаляются из-за следующей ошибки. В Source возвращается `E_NOTIMPL`.

**Пример → результат**

**Условие:** API 1.3.0, Design/Description; каталог `D:\Export` существует. Пример создаёт файлы, но не перезаписывает существующие и не меняет книгу.

```javascript
function Run() {
    var ext = window.external;
    try {
        ext.MsgBox(ext.SaveAllBinaries('D:\\Export', 'skip'));
    } catch (e) {
        ext.MsgBox('Экспорт не выполнен: ' + e.description);
    }
}
```

**Ожидаемый результат:** Например, `{"schemaVersion":1,"status":"ok","saved":1,"skipped":0,"errors":0,"objects":[{"id":"обложка.png","fileName":"_обложка.png","status":"saved","hresult":"0x00000000"}]}`. Повторный вызов с `skip` пропустит этот файл. При частичной ошибке нужно проверять `status`, `errors` и результаты объектов, а не считать сам факт получения строки признаком полного успеха.

<a id="api-readtextfile"></a>

### `ReadTextFile(path[, encoding])`

**Назначение:** Читает небольшой текстовый файл с диска.

**Сигнатура и параметры:** `window.external.ReadTextFile(path[, encoding])`.

DISPID **131** · API 1.1.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `path` | Да | Строка пути к файлу; требования к абсолютности и существованию приведены ниже. |
| `encoding` | Нет | Строка имени кодировки; доступные значения и выбор по умолчанию приведены ниже. |

**Возвращаемое значение:** Строка содержимого.

**Особенности, ограничения и ошибки:** Без кодировки распознаются BOM UTF-8/UTF-16LE, иначе читается UTF-8. При неверной кодировке, пути или доступе возникает COM-ошибка.

**Пример → результат**

**Условие:** Не запускайте чтение больших файлов без учёта ограничения 8 МиБ.

```javascript
function Run() {
    var ext = window.external;
    var dir = ext.GetCurrentScriptDirectory();
    var path = ext.CombinePath(dir, 'example.txt');
    if (!ext.FileExists(path)) {
        ext.MsgBox('Положите example.txt рядом со скриптом'); return;
    }
    try { ext.MsgBox(ext.ReadTextFile(path, 'utf-8')); }
    catch (e) { ext.MsgBox('Не удалось прочитать UTF-8 файл'); }
}
```

**Ожидаемый результат:** Если рядом со скриптом находится `example.txt` с текстом **«Привет, FBE!»** в UTF-8, появляется окно с этой строкой.

<a id="api-writetextfile"></a>

### `WriteTextFile(path, text[, encoding])`

**Назначение:** Записывает текстовый файл с атомарной заменой уже существующего файла.

**Сигнатура и параметры:** `window.external.WriteTextFile(path, text[, encoding])`.

DISPID **132** · API 1.1.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `path` | Да | Строка пути к файлу; требования к абсолютности и существованию приведены ниже. |
| `text` | Да | Строка текста. |
| `encoding` | Нет | Строка имени кодировки; доступные значения и выбор по умолчанию приведены ниже. |

**Возвращаемое значение:** `true` при успехе.

**Особенности, ограничения и ошибки:** По умолчанию UTF-8 без BOM. Метод **может перезаписать файл**; безопаснее `WriteTextFileEx` с `overwrite:false`.

**Пример → результат**

**Условие:** Метод умеет **заменять существующий файл**. В примере имя уникально, чтобы не затронуть чужие файлы; учебный файл остаётся в `%TEMP%`.

```javascript
function Run() {
    var ext = window.external;
    var filename = 'fbe-example-' + ext.GetUUID() + '.txt';
    var path = ext.CombinePath(ext.GetTempDirectory(), filename);
    var ok = ext.WriteTextFile(path, 'Строка 1\r\nСтрока 2', 'utf-8');
    ext.MsgBox(ok ? 'Создан файл: ' + path : 'Запись не выполнена');
}
```

**Ожидаемый результат:** Во временном каталоге появляется уникальный UTF-8-файл из двух строк; вызов возвращает **`true`**.

<a id="api-writetextfileex"></a>

### `WriteTextFileEx(path, text, overwrite[, encoding])`

**Назначение:** Записывает текст с явным разрешением или запретом перезаписи.

**Сигнатура и параметры:** `window.external.WriteTextFileEx(path, text, overwrite[, encoding])`.

DISPID **142** · API 1.1.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `path` | Да | Строка пути к файлу; требования к абсолютности и существованию приведены ниже. |
| `text` | Да | Строка текста. |
| `overwrite` | Да | Логическое значение: явное разрешение перезаписи. `false` запрещает замену существующего файла. |
| `encoding` | Нет | Строка имени кодировки; доступные значения и выбор по умолчанию приведены ниже. |

**Возвращаемое значение:** `true` при успехе; при конфликте существующего файла с `overwrite:false` — COM-ошибка.

**Особенности, ограничения и ошибки:** `overwrite:false` использует безопасное создание без замены. `true` — атомарная замена. Относительные пути считаются относительно рабочего каталога FBE.

**Пример → результат**

**Условие:** Файл остаётся во временном каталоге; `overwrite:false` — безопасный вариант для новых скриптов.

```javascript
function Run() {
    var ext = window.external;
    var path = ext.CombinePath(ext.GetTempDirectory(),
                               'fbe-api-' + ext.GetUUID() + '.txt');
    try {
        var ok = ext.WriteTextFileEx(path, 'Новый отчёт', false, 'utf-8');
        ext.MsgBox(ok ? 'Создано без перезаписи: ' + path : 'Ошибка');
    } catch (e) { ext.MsgBox('Не удалось создать файл'); }
}
```

**Ожидаемый результат:** Создаётся новый файл с текстом **«Новый отчёт»**, возвращается **`true`**. При повторном создании **того же** пути с `overwrite:false` возникнет COM-ошибка, старый файл останется целым.

<a id="api-fileexists"></a>

### `FileExists(path)`

**Назначение:** Проверяет наличие доступного обычного файла (не каталога).

**Сигнатура и параметры:** `window.external.FileExists(path)`.

DISPID **133** · API 1.1.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `path` | Да | Строка пути к файлу; требования к абсолютности и существованию приведены ниже. |

**Возвращаемое значение:** `true` или `false`; отсутствие доступа также может дать `false`.

**Особенности, ограничения и ошибки:** Не резервирует файл и не гарантирует отсутствие гонки после проверки. Для запрета перезаписи используйте атомарный файловый метод с `overwrite:false`.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var path = ext.CombinePath(ext.GetCurrentScriptDirectory(), 'example.txt');
    ext.MsgBox('example.txt существует: ' + ext.FileExists(path));
}
```

**Ожидаемый результат:** **`true`** при наличии обычного доступного файла `example.txt` рядом со скриптом и **`false`** при его отсутствии.

<a id="api-directoryexists"></a>

### `DirectoryExists(path)`

**Назначение:** Проверяет наличие доступного каталога.

**Сигнатура и параметры:** `window.external.DirectoryExists(path)`.

DISPID **134** · API 1.1.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `path` | Да | Строка пути к файлу; требования к абсолютности и существованию приведены ниже. |

**Возвращаемое значение:** `true` или `false`.

**Особенности, ограничения и ошибки:** Проверяет существование каталога; не создаёт его и не подтверждает права записи.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var dir = ext.GetCurrentScriptDirectory();
    ext.MsgBox('Каталог скрипта существует: ' + ext.DirectoryExists(dir));
}
```

**Ожидаемый результат:** При штатном запуске скрипта из существующего каталога — **`true`**.

<a id="api-createdirectory"></a>

### `CreateDirectory(path)`

**Назначение:** Создаёт указанный каталог и недостающие родительские каталоги.

**Сигнатура и параметры:** `window.external.CreateDirectory(path)`.

DISPID **135** · API 1.1.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `path` | Да | Строка пути к файлу; требования к абсолютности и существованию приведены ниже. |

**Возвращаемое значение:** `true` также для уже существующего каталога.

**Особенности, ограничения и ошибки:** Ограничения пути зависят от используемого Shell/Windows API, включая MAX_PATH в этой операции.

**Пример → результат**

**Условие:** Созданный учебный каталог не удаляется автоматически; удалите его после проверки.

```javascript
function Run() {
    var ext = window.external;
    var path = ext.CombinePath(ext.GetTempDirectory(), 'FBE-API-Demo-' + ext.GetUUID());
    var created = ext.CreateDirectory(path);
    ext.MsgBox('Каталог создан: ' + created + '\n' + path);
}
```

**Ожидаемый результат:** Создаётся новая папка в `%TEMP%`; выводится **`true`** и её путь.

<a id="api-combinepath"></a>

### `CombinePath(directory, name)`

**Назначение:** Соединяет каталог и имя в нормализованный абсолютный Windows-путь.

**Сигнатура и параметры:** `window.external.CombinePath(directory, name)`.

DISPID **136** · API 1.1.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `directory` | Да | Строка пути к каталогу. |
| `name` | Да | Строка: имя файла для объединения с каталогом. |

**Возвращаемое значение:** Строка пути.

**Особенности, ограничения и ошибки:** Если второй аргумент уже абсолютный, он заменяет первый.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var p = ext.CombinePath('C:\\Books', 'reports\\list.txt');
    ext.MsgBox(p);
}
```

**Ожидаемый результат:** Результат: **`C:\Books\reports\list.txt`** (пути нормализуются; сам файл не создаётся).

<a id="api-getfilename"></a>

### `GetFileName(path)`

**Назначение:** Возвращает последний компонент пути, не обращаясь к диску.

**Сигнатура и параметры:** `window.external.GetFileName(path)`.

DISPID **137** · API 1.1.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `path` | Да | Строка пути к файлу; требования к абсолютности и существованию приведены ниже. |

**Возвращаемое значение:** Строка имени файла.

**Особенности, ограничения и ошибки:** Операция над строкой пути; файл не открывается и его существование не проверяется.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var name = ext.GetFileName('C:\\Books\\Novel.fb2');
    ext.MsgBox(name);
}
```

**Ожидаемый результат:** Строка **`Novel.fb2`**; существование файла на диске не проверяется.

<a id="api-getdirectoryname"></a>

### `GetDirectoryName(path)`

**Назначение:** Возвращает каталог из полного пути.

**Сигнатура и параметры:** `window.external.GetDirectoryName(path)`.

DISPID **138** · API 1.1.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `path` | Да | Строка пути к файлу; требования к абсолютности и существованию приведены ниже. |

**Возвращаемое значение:** Строка без завершающего разделителя, кроме корня, или `""` для имени без каталога.

**Особенности, ограничения и ошибки:** Не проверяет существование каталога. Для объединения частей пути используйте `CombinePath`.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var dir = ext.GetDirectoryName('C:\\Books\\Novel.fb2');
    ext.MsgBox(dir);
}
```

**Ожидаемый результат:** Строка **`C:\Books`**; файл может не существовать.

<a id="api-getextension"></a>

### `GetExtension(path)`

**Назначение:** Выделяет расширение последнего компонента пути.

**Сигнатура и параметры:** `window.external.GetExtension(path)`.

DISPID **139** · API 1.1.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `path` | Да | Строка пути к файлу; требования к абсолютности и существованию приведены ниже. |

**Возвращаемое значение:** Строка с точкой (`".fb2"`) либо `""`.

**Особенности, ограничения и ошибки:** Расширение не доказывает тип или корректность содержимого файла; при сравнении при необходимости приводите строку к нижнему регистру.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var extName = ext.GetExtension('C:\\Books\\Novel.fb2');
    ext.MsgBox(extName);
}
```

**Ожидаемый результат:** Строка **`.fb2`** (с точкой). Для имени без расширения вернётся `""`.

<a id="api-gettempdirectory"></a>

### `GetTempDirectory()`

**Назначение:** Возвращает системную временную папку.

**Сигнатура и параметры:** `window.external.GetTempDirectory()`.

DISPID **140** · API 1.1.0.

Параметров нет.

**Возвращаемое значение:** Строка каталога с завершающим разделителем.

**Особенности, ограничения и ошибки:** Чтение пути не создаёт файл. Временный файл или отчёт нужно создать отдельно и при необходимости удалить после использования.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var dir = ext.GetTempDirectory();
    ext.MsgBox('Временный каталог: ' + dir);
}
```

**Ожидаемый результат:** Реальный путь вроде **`C:\Users\User\AppData\Local\Temp\`** с завершающим разделителем.

<a id="api-gettempfilename"></a>

### `GetTempFileName([prefix[, extension]])`

**Назначение:** Создаёт уникальный пустой файл во временном каталоге.

**Сигнатура и параметры:** `window.external.GetTempFileName([prefix[, extension]])`.

DISPID **141** · API 1.1.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `prefix` | Нет | Строка: префикс имени; по умолчанию `fbe-`. |
| `extension` | Нет | Строка: расширение; по умолчанию `.tmp`. |

**Возвращаемое значение:** Абсолютный путь уже созданного файла.

**Особенности, ограничения и ошибки:** По умолчанию `prefix="fbe-"`, `extension=".tmp"`; файл требуется удалить самому скрипту. Префикс и расширение не должны содержать недопустимые символы пути, каждое ограничено 64 UTF-16 единицами.

**Пример → результат**

**Условие:** Метод **создаёт файл**, а не только придумывает его имя. Удаление временного файла остаётся задачей вызывающего скрипта.

```javascript
function Run() {
    var ext = window.external;
    var path = ext.GetTempFileName('fbe-api-', '.txt');
    ext.MsgBox('Уже создан пустой временный файл: ' + path);
}
```

**Ожидаемый результат:** Возвращается путь уникального **уже существующего пустого** файла `fbe-api-<GUID>.txt` в `%TEMP%`.

<!-- method-source: Настройки пользовательского скрипта -->

<a id="api-getscriptsetting"></a>

### `GetScriptSetting(name, defaultValue)`

**Назначение:** Читает персональную настройку выполняемого скрипта.

**Сигнатура и параметры:** `window.external.GetScriptSetting(name, defaultValue)`.

DISPID **111** · API 1.0.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `name` | Да | Строка: ключ настройки текущего скрипта. |
| `defaultValue` | Да | Строка, число или логическое значение: результат при отсутствии ключа либо несовпадении типа. |

**Возвращаемое значение:** Сохранённое значение совместимого типа или `defaultValue`.

**Особенности, ограничения и ошибки:** Поддерживаются строка, boolean и конечное число. Значение не должно быть объектом/массивом или `null`. При повреждённом/недоступном файле может возвращаться defaultValue.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var limit = ext.GetScriptSetting('docs.demo.limit', 25);
    ext.MsgBox('Лимит: ' + limit);
}
```

**Ожидаемый результат:** Если ключ не записывался, возвращается значение по умолчанию **`25`**; иначе сохранённое числовое значение.

<a id="api-setscriptsetting"></a>

### `SetScriptSetting(name, value)`

**Назначение:** Сохраняет настройку текущего скрипта в отдельном хранилище.

**Сигнатура и параметры:** `window.external.SetScriptSetting(name, value)`.

DISPID **112** · API 1.0.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `name` | Да | Строка: ключ настройки текущего скрипта. |
| `value` | Да | Строка, число или логическое значение; тип сохраняется вместе со значением. |

**Возвращаемое значение:** `true` при успешной атомарной записи, `false` при ошибке доступа или лимите.

**Особенности, ограничения и ошибки:** Имя — непустая строка до 256 UTF-16 единиц; значения: строка до 32768 единиц, конечное число или boolean. Нужен контекст скрипта.

**Пример → результат**

**Условие:** Настройка сохраняется между запусками скрипта, пока её не удалить.

```javascript
function Run() {
    var ext = window.external;
    var ok = ext.SetScriptSetting('docs.demo.enabled', true);
    ext.MsgBox('Настройка сохранена: ' + ok);
}
```

**Ожидаемый результат:** При успешной записи — **`true`**. При последующем запуске того же скрипта `GetScriptSetting` увидит `true`.

<a id="api-removescriptsetting"></a>

### `RemoveScriptSetting(name)`

**Назначение:** Удаляет один ключ настроек текущего скрипта.

**Сигнатура и параметры:** `window.external.RemoveScriptSetting(name)`.

DISPID **113** · API 1.0.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `name` | Да | Строка: ключ настройки текущего скрипта. |

**Возвращаемое значение:** Boolean успеха; отсутствие ключа не считается ошибкой.

**Особенности, ограничения и ошибки:** Удаляет только ключ текущего скрипта. Вне контекста или при ошибке сохранения проверяйте возвращаемое логическое значение.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    ext.SetScriptSetting('docs.demo.enabled', true);
    var removed = ext.RemoveScriptSetting('docs.demo.enabled');
    var value = ext.GetScriptSetting('docs.demo.enabled', false);
    ext.MsgBox('Удалено: ' + removed + '; значение по умолчанию: ' + value);
}
```

**Ожидаемый результат:** При успешных операциях — **«Удалено: true; значение по умолчанию: false»**.

<a id="api-clearscriptsettings"></a>

### `ClearScriptSettings()`

**Назначение:** Удаляет **все** настройки только текущего скрипта.

**Сигнатура и параметры:** `window.external.ClearScriptSettings()`.

DISPID **114** · API 1.0.0.

Параметров нет.

**Возвращаемое значение:** Boolean успеха.

**Особенности, ограничения и ошибки:** Не затрагивает настройки других скриптов и переменные исходных JS-файлов.

**Пример → результат**

**Условие:** Это потенциально разрушительная операция для пользовательских настроек данного `.js`. Перед запуском убедитесь, что это тестовый скрипт.

```javascript
function Run() {
    var ext = window.external;
    if (!ext.AskYesNo('Удалить ВСЕ сохранённые настройки этого скрипта?')) return;
    var ok = ext.ClearScriptSettings();
    ext.MsgBox('Настройки скрипта очищены: ' + ok);
}
```

**Ожидаемый результат:** Только после подтверждения удаляются **все** ключи текущего скрипта. При успехе выводится **`true`**.

<!-- method-source: Диагностика, журнал и локализация -->

<a id="api-isdiagnostictraceenabled"></a>

### `IsDiagnosticTraceEnabled()`

**Назначение:** Проверяет, включена ли штатная диагностическая трассировка редактора.

**Сигнатура и параметры:** `window.external.IsDiagnosticTraceEnabled()`.

DISPID **29** · FBE Next, типизированный COM-интерфейс.

Параметров нет.

**Возвращаемое значение:** `true` или `false`.

**Особенности, ограничения и ошибки:** Проверяет состояние трассировки, но не включает её. Не выводите содержимое книги или Clipboard в диагностические сообщения.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var enabled = ext.IsDiagnosticTraceEnabled();
    ext.MsgBox(enabled ? 'Трассировка включена' : 'Трассировка выключена');
}
```

**Ожидаемый результат:** Одна из двух строк в зависимости от состояния штатной диагностики FBE.

<a id="api-tracescript"></a>

### `TraceScript(code, message)`

**Назначение:** Отправляет диагностическое событие в существующую трассировку.

**Сигнатура и параметры:** `window.external.TraceScript(code, message)`.

DISPID **30** · FBE Next, типизированный COM-интерфейс.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `code` | Да | Строка технического кода события. |
| `message` | Да | Строка сообщения. |

**Возвращаемое значение:** Результат не используется.

**Особенности, ограничения и ошибки:** Код до 32 символов; сообщение проходит политику приватности и ограничено 512 символами. Не предназначено для хранения исходного текста книги.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    ext.TraceScript('API-DEMO', 'Шаг проверки завершён');
    ext.MsgBox('Событие передано подсистеме трассировки');
}
```

**Ожидаемый результат:** При включённой трассировке создаётся диагностическое событие с кодом `API-DEMO`; это **не** запись произвольного текста книги.

<a id="api-getlocalizedstring"></a>

### `GetLocalizedString(key)`

**Назначение:** Получает локализованную строку из существующего каталога интерфейса.

**Сигнатура и параметры:** `window.external.GetLocalizedString(key)`.

DISPID **31** · FBE Next, типизированный COM-интерфейс.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `key` | Да | Строка ключа локализации. |

**Возвращаемое значение:** Строка по ключу.

**Особенности, ограничения и ошибки:** Работает с уже известными редактору ключами; не добавляет переводы произвольному скрипту.

**Пример → результат**

**Условие:** Содержимое локализованных ресурсов зависит от текущего языка и состава каталога.

```javascript
function Run() {
    var ext = window.external;
    var value = ext.GetLocalizedString('fbe.script.run_failed');
    ext.MsgBox(value ? value.substring(0, 160) : '(нет строки по ключу)');
}
```

**Ожидаемый результат:** Для известного ключа редактора выводится локализованный шаблон ошибки запуска скрипта (возможно, с `{path}`). Для неизвестного ключа — пустая строка.

<a id="api-logmessage"></a>

### `LogMessage(level, message)`

**Назначение:** Отправляет событие в штатный диагностический журнал.

**Сигнатура и параметры:** `window.external.LogMessage(level, message)`.

DISPID **144** · API 1.2.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `level` | Да | Строка: уровень `debug`, `info`, `warning` или `error`. |
| `message` | Да | Строка сообщения. |

**Возвращаемое значение:** `true`, если событие принято; `false`, если журнал выключен или достигнут лимит.

**Особенности, ограничения и ошибки:** Уровни: `debug`, `info`, `warning`, `error` (с учётом регистра). Размер сообщения до 512 UTF-16 единиц. **Содержимое сообщения фильтруется политикой приватности**: журнал может содержать только токен контекста, факт сообщения и длину, а не сам текст.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    var accepted = ext.LogMessage('info', 'Проверка API выполнена');
    ext.MsgBox('Сообщение принято журналом: ' + accepted);
}
```

**Ожидаемый результат:** При включённом журнале и соблюдении лимитов — **`true`**; иначе **`false`**. Сам текст события может не сохраняться из-за фильтра приватности.

<a id="api-getlastscriptingerror"></a>

### `GetLastScriptingError()`

**Назначение:** Получает последнюю техническую ошибку новых методов API в текущем контексте.

**Сигнатура и параметры:** `window.external.GetLastScriptingError()`.

DISPID **145** · API 1.2.0.

Параметров нет.

**Возвращаемое значение:** JSON-строка `{"schemaVersion":1,"hasError":false}` либо описание `method`, `hresult`, `code`, `message`.

**Особенности, ограничения и ошибки:** Отслеживает ошибки HRESULT методов DISPID 100–249 и технический отказ `ValidateCurrentDocument`. Ожидаемые отказы API 1.6.0 записываются при возврате `false` или `null`. Старые методы DISPID 1–35 и обычные логические результаты не записываются. Успешные вызовы не стирают ошибку.

**Пример → результат**

**Условие:** Это демонстрация последней COM-ошибки **новых** методов; диагностический вызов намеренно неверный.

```javascript
function Run() {
    var ext = window.external;
    try { ext.GetTempFileName('bad/name', '.tmp'); }
    catch (e) { /* Намеренно вызываем ошибку аргумента. */ }
    var json = ext.GetLastScriptingError();
    ext.MsgBox(json);
}
```

**Ожидаемый результат:** JSON с **`"hasError":true`**, `"method":"GetTempFileName"` и кодом `invalid-argument` (текст на языке Windows).

<a id="api-clearlastscriptingerror"></a>

### `ClearLastScriptingError()`

**Назначение:** Явно сбрасывает сохранённую ошибку новых методов текущего скрипта.

**Сигнатура и параметры:** `window.external.ClearLastScriptingError()`.

DISPID **146** · API 1.2.0.

Параметров нет.

**Возвращаемое значение:** `true` при очистке.

**Особенности, ограничения и ошибки:** Вложенный скрипт имеет собственное состояние и не очищает ошибку родителя.

**Пример → результат**

```javascript
function Run() {
    var ext = window.external;
    try { ext.GetTempFileName('bad/name', '.tmp'); } catch (e) {}
    var cleared = ext.ClearLastScriptingError();
    var json = ext.GetLastScriptingError();
    ext.MsgBox('Очищено: ' + cleared + '\n' + json);
}
```

**Ожидаемый результат:** После очистки: **`true`** и JSON **`{"schemaVersion":1,"hasError":false}`**.

## Практические задачи и готовые решения

Небольшие вызовы отдельных методов приведены **непосредственно в их описаниях**. Ниже — подборка задач, которые требуют нескольких методов API. Полный код и пример результата находятся [в разделе «Практические примеры использования API»](#practical-api-examples).

| Практическая задача | Ключевые методы | Полный скрипт |
|---|---|---|
| Проверить книгу и сохранить отчёт без перезаписи | `ValidateCurrentDocument`, `GetDocumentFileName`, `WriteTextFileEx` | [А. Аудит книги](#complex-report) |
| Массово заменить пробел, сохранив Undo | `GetNBSP`, `BeginDocumentUpdate`, `BeginProgress`, `EndDocumentUpdate` | [Б. Неразрывный пробел](#complex-nbsp) |
| Проанализировать размер и разрешение встроенных изображений | `GetBinarySize`, `GetImageDimsByData`, `SelectFolder` | [В. Таблица изображений](#complex-images) |
| Поменять название в XML с проверкой | `InputBoxEx`, `GetSourceText`, `ValidateSourceText`, `ApplySourceText` | [Г. Название книги](#complex-title) |
| Сохранить выделенный текст с диагностикой ошибок | `GetSelectionText`, `SelectSaveFile`, `WriteTextFileEx` | [Д. Экспорт цитаты](#complex-selection) |

## Ограничения, контракты и ошибки

### Файловые диалоги и InputBoxEx

Диалоги используют текстовый JSON-объект опций размером до **65 536 UTF-16 единиц**. Поля `title`, `initialDirectory`, `initialFileName`, `defaultExtension` (строки), `multiSelect` (boolean) и `filters` (до 32 объектов `{"name":"...","pattern":"*.fb2;*.zip"}`) поддерживаются применительно к соответствующему диалогу. Неизвестные и повторные поля, неверные типы и NUL в строках отклоняются. Для `SelectSaveFile` нельзя задавать `multiSelect:true`, для `SelectFolder` — `filters`.

При успехе результат имеет `status:"ok"` и `path` либо `paths`; при отмене `status:"cancelled"`; при ошибке — `status:"error"`, `code`, `hresult`, `message`. Возможные коды: `invalid-options`, `owner-unavailable`, `dialog-failed`. Текст `message` определяется Windows — **не сравнивайте его строкой**. При выборе файлов и папок редактор не открывает документ и не меняет dirty-state. Выбор места сохранения не записывает файл.

`InputBoxEx` различает подтверждение даже пустого ввода (`accepted:true`) и отмену (`accepted:false`) и не изменяет результат исторического `GetModalResult()`.

### Настройки скриптов

Четыре метода настроек работают только при активном контексте. Хранение выполняется в файле `ScriptSettings.xml` (каталог настроек установленной или portable-версии). Для зарегистрированного скрипта область привязана к его UID; иначе — к нормализованному абсолютному пути, и переименование может создать другую область. Максимум: **1024 настройки на все скрипты**, **1 МиБ сериализованного файла**. Изменения сохраняются посредством временного файла и атомарного переименования; ошибки записи возвращают `false`, без перезаписи повреждённого исходного файла. Старые переменные пользовательских JS и настройки карточек не изменяются.

### Закладки, пакетный Undo, прогресс

Закладки выделения принадлежат только текущему контексту скрипта (до **128** одновременно). После смены режима/документа, изменений DOM или Source они могут стать недействительными. В Source используются позиции Scintilla, корректно преобразуемые между UTF-8 и UTF-16; для снимков Source есть бюджет 64 МиБ на контекст и отдельный бюджет 64 МиБ для Description. Не пытайтесь хранить токены закладок между запусками.

`BeginDocumentUpdate` поддерживает только пустой объект опций или `{"suspendRedraw":true}`; открытые группы закрываются в порядке LIFO. Подавление перерисовки не отключает орфографию и не откладывает обновление дерева; соответствующая оптимизация **не реализована**. Это группировка Undo, а не безопасная транзакция отката. Одновременно допускается только одно активное окно прогресса на UI-поток; пользовательскую отмену необходимо проверять явным вызовом `IsProgressCancelled`.

### Текстовые файлы

Поддерживаемые кодировки: `utf-8`, `utf-8-bom`, `utf-16le` (с BOM при записи), `windows-1251`. При чтении без явно указанной кодировки BOM UTF-8/UTF-16LE распознаётся автоматически, а без BOM применяется UTF-8. Некорректный UTF и символы, которые нельзя представить в Windows-1251, не записываются с потерями.

Предел файла/записанного результата — **8 МиБ**, входного текста — **8 Ми UTF-16 единиц**. Директория назначения должна существовать. Запись проходит через временный файл, сброс на диск и атомарное переименование. `WriteTextFile` заменяет существующий файл; `WriteTextFileEx` требует явного `overwrite`. Повторные попытки предусмотрены для кратковременных конфликтов доступа, но постоянный отказ заканчивается COM-ошибкой.

У `GetTempFileName` префикс и расширение не длиннее 64 UTF-16 единиц; запрещены недопустимые для Windows символы и сегменты путей. Файл создаётся сразу с уникальным GUID в имени; удаление лежит на скрипте.

### Валидация и диагностика API 1.2.0

`ValidateCurrentDocument("{}")` не меняет состояние книги. Типовой успешный ответ:

```json
{"schemaVersion":1,"status":"ok","valid":true,"diagnosticsComplete":true,"errors":[],"warnings":[]}
```

При невалидном XML `status` остаётся `ok`, `valid:false`; штатный обработчик сообщает только первую ошибку (`diagnosticsComplete:false`), `warnings` пока пуст. При техническом отказе — `status:"error"`, `valid:null`, ошибка `no-document`/`validation-unavailable`. В FBD `valid:true` означает корректность структуры FBD, не полную схему FB2. Максимум аргумента `optionsJson` — 1024 UTF-16 единицы, допустим только пустой объект. Source-диагностика (`GetLastSourceDiagnostic`) от этого вызова не затирается.

`LogMessage` принимает уровни `debug`, `info`, `warning`, `error`. Лимиты — **32 события за 1000 мс** на UI-поток и **256 событий** на контекст. При выключенной трассировке или превышении лимита возвращает `false`. Для приватности произвольный текст записи не сохраняется как есть: журнал хранит структурированные сведения, а не содержимое книги, путь скрипта или персональные данные.

`GetLastScriptingError` отслеживает ошибки HRESULT **новых** методов (DISPID 100–249) в текущем контексте, но не обобщает возвраты `false` или ошибки старого интерфейса. Пример состояния:

```json
{"schemaVersion":1,"hasError":true,"method":"WriteTextFileEx","hresult":"0x80070005","code":"access-denied","message":"Отказано в доступе"}
```

Успешный вызов не стирает сохранённую ошибку — очистку выполняет `ClearLastScriptingError()`. Текст `message` локализован средствами Windows; для логики лучше использовать `code`/`hresult`. Вложенные скрипты не разделяют состояние ошибки с родителем. По завершении скрипта сведения уничтожаются.

<a id="binary-api-limits"></a>

### Бинарные объекты API 1.3.0

Все шесть методов требуют открытую книгу в представлении «Тело» или «Описание». В «Коде» они возвращают `E_NOTIMPL` (`0x80004001`). Отказ сохраняет несохранённые изменения в режиме Source («Код»). `AddBinaryFromFile`, `ReplaceBinaryFromFile` и `RemoveBinary` при открытой группе изменений возвращают `E_UNEXPECTED` до изменения книги. Перед вызовом закройте группы `BeginDocumentUpdate` и `BeginUndoUnit`. Из этих шести методов неинтерактивный дочерний запуск блокирует только `SaveAllBinaries`.

Входные файлы читаются без конвертации, с запретом изменения/удаления на время чтения. Допустимы размеры **1 байт — 64 МиБ**; пустые и более крупные файлы отклоняются с `ERROR_FILE_TOO_LARGE`. PNG, JPEG, GIF, BMP и TIFF распознаются по сигнатуре и проверяются CImage. Лимиты изображения — 16384 по каждой оси и 32 миллиона пикселей; явно заданный MIME изображения должен совпадать с содержимым. PDF определяется по заголовку. Для прочих не-изображений неоднозначный MIME задаётся явно, например `application/octet-stream`; произвольные форматы не декодируются. Исходные байты сохраняются без перекодирования. Эти методы не меняют прежний импорт с пользовательскими настройками преобразования.

**Ошибки:** нет файла — `0x80070002`; нет ID — `0x80070490`; неверный MIME/формат — `E_INVALIDARG`; память — `E_OUTOFMEMORY`. Ошибки доступа и блокировки сохраняют Win32/COM HRESULT. GetLastScriptingError регистрирует ошибки вызовов, а успешные вызовы предыдущую ошибку не стирают.

**Удаление ссылок:** `removeReferences:false` не разрешает удалить используемое вложение (`E_ACCESSDENIED`). При `true` поддерживаются только DIV.image и SPAN.image с `href="#id"` в Body, содержащие IMG `src="fbw-internal:#id"` и пробельные узлы, а также выбранные обложки tiCover/stiCover. Удаляются соответствующие обёртки изображений, обложки очищаются. Произвольные ссылки A, неизвестные SELECT, дополнительные узлы внутри обёртки и другие неподдерживаемые ссылки приводят к отказу до изменений. Дополнительно применяется прежняя консервативная проверка BinaryIsReferenced; существующий UI удаления не изменён.

**Undo/Redo:** каждая успешная изменяющая операция создаёт одну единицу штатного IOleUndoManager. Сохраняются исходные SAFEARRAY, метаданные, узлы, позиции изображений, обложки и выделение. Предшествующая история остаётся доступной; новая успешная правка обычным образом заменяет ветку Redo. При ошибке выполняется компенсация и закрываются временные группы. Сохранение между операцией и Undo устанавливает новую точку: Undo делает книгу изменённой, Redo к сохранённому состоянию — чистой. GetBinaryInfo, GenerateUniqueBinaryId и SaveAllBinaries не изменяют книгу, dirty-state или историю.

**Экспорт:** файлы записываются во временный файл в том же каталоге, сбрасываются на диск и атомарно переименовываются. Имена начинаются с `_`; недопустимые Windows-символы заменяются, длинные ID сокращаются до 100 UTF-16 единиц без разрыва пары, совпадения получают суффикс. Это защищает также DOS device names и выход за выбранный каталог. Слишком длинный путь явно отклоняется с `ERROR_FILENAME_EXCED_RANGE`, каталог не усекается. Существующий каталог вместо целевого файла считается ошибкой. `status:"error"` и пообъектные HRESULT обозначают частичную ошибку; успешные файлы сохраняются. StartupTrace не получает исходные байты и имена пользовательских файлов.

### Совместимость с исходным COM-контрактом

Исходный `IExternalHelper` сохраняет IID, типы, порядок vtable и DISPID **1–35**; методы API 1.0.0/1.1.0/1.2.0/1.3.0/1.4.0/1.5.0/1.6.0 доступны через аддитивный `IDispatch` с DISPID **100–249**. Старый typelib не объявляет новые функции, поэтому для вызовов из скриптов следует обращаться через динамический `window.external`, а не ожидать их наличия в прежнем статически типизированном интерфейсе. Вызовы с неверным числом или типами параметров отвергаются через COM-ошибки (`DISP_E_BADPARAMCOUNT`, `DISP_E_TYPEMISMATCH`), вне контекста — где применимо — `E_UNEXPECTED`.

Сверяемые реализации: [`src/contracts/fbe.idl`](../src/contracts/fbe.idl), [`src/fbe/ExternalHelper.cpp`](../src/fbe/ExternalHelper.cpp), [`src/fbe/scripts/ScriptingApi.inl`](../src/fbe/scripts/ScriptingApi.inl), [`src/fbe/scripts/ScriptingStage2.inl`](../src/fbe/scripts/ScriptingStage2.inl) и [`src/fbe/scripts/ScriptingDiagnostics.inl`](../src/fbe/scripts/ScriptingDiagnostics.inl), [`src/fbe/scripts/ScriptingBinary.inl`](../src/fbe/scripts/ScriptingBinary.inl), [`src/fbe/scripts/ScriptBinaryDocument.h`](../src/fbe/scripts/ScriptBinaryDocument.h) и [`src/fbe/scripts/ScriptBinaryEdit.h`](../src/fbe/scripts/ScriptBinaryEdit.h).

<!-- method-source: Диалоги, буфер обмена и статусный стек API 1.4.0 -->

Реализация: [`ScriptExtendedDialogs.h`](../src/fbe/scripts/ScriptExtendedDialogs.h), [`ScriptClipboard.h`](../src/fbe/scripts/ScriptClipboard.h), [`ScriptStatus.h`](../src/fbe/scripts/ScriptStatus.h), [`ScriptingStage3C.inl`](../src/fbe/scripts/ScriptingStage3C.inl). Существующие пути вставки HTML и сохранения книги эти методы не заменяют.

Диалоги, текстовый и HTML-буфер обмена и стек строки состояния, добавленные в **API 1.4.0** (DISPID 153–163), требуют открытую книгу и доступны в «Теле», «Описании» и «Коде». Эти методы не вставляют данные в книгу и не создают операции Undo. Аргументы передаются позиционно как строки `BSTR`. Неверные типы и число аргументов дают COM-ошибку. Строки должны содержать корректный UTF-16 без встроенных NUL.

Диалоги принадлежат главному окну, возвращают фокус после закрытия и блокируют повторный вход через COM до закрытия. Ошибки параметров возвращаются как JSON `{"status":"error","code":"invalid-options","hresult":"0x80070057","message":"..."}` без открытия пустого окна; отказ создания диалога — `dialog-failed`, недоступный владелец — `owner-unavailable`. Отмена является обычным результатом.

<a id="api-showmessage"></a>

### `ShowMessage(message, title, buttons, icon)`

**Назначение:** Показывает сообщение с заданными кнопками и значком.

**Сигнатура и параметры:** `window.external.ShowMessage(message, title, buttons, icon)`.

DISPID **153** · API 1.4.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `message` | Да | Строка сообщения. |
| `title` | Да | Строка заголовка окна. |
| `buttons` | Да | Строка: `ok`, `okcancel`, `yesno` или `yesnocancel`. |
| `icon` | Да | Строка: `none`, `info`, `warning`, `error` или `question`. |

**Возвращаемое значение:** JSON-строка со `status` и `button`; отмена имеет `status:"cancelled"`.

**Особенности, ограничения и ошибки:** Сообщение и заголовок — до 32767 UTF-16 единиц каждый.

`buttons`: `ok`, `okcancel`, `yesno`, `yesnocancel`. `icon`: `none`, `info`, `warning`, `error`, `question`. Используется штатная инфраструктура сообщений и темы FBE.

Подтверждение возвращает `button: "ok"` или `"yes"`; «Нет» не считается отменой. Старые `MsgBox`, `AskYesNo` и `GetModalResult` сохраняют свой контракт.

**Пример → результат**

```javascript
function Run() {
    try {
        var result = window.external.ShowMessage("Продолжить?", "Проверка", "yesnocancel", "question");
        // «Нет»: {"status":"ok","button":"no"}
        // Отмена: {"status":"cancelled","button":"cancel"}
        window.external.MsgBox(result);
    } catch (e) { window.external.MsgBox("Ошибка: " + (e.description || e.message)); }
}
```

**Ожидаемый результат:** После выбора «Нет» возвращается `{"status":"ok","button":"no"}`; Esc или «Отмена» возвращают `{"status":"cancelled","button":"cancel"}`.

<a id="api-selectfromlist"></a>

### `SelectFromList(optionsJson)`

**Назначение:** Предлагает выбрать один элемент по стабильному ID.

**Сигнатура и параметры:** `window.external.SelectFromList(optionsJson)`.

DISPID **154** · API 1.4.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `optionsJson` | Да | Строка JSON с параметрами операции; поля, значения по умолчанию и ограничения описаны ниже. |

**Возвращаемое значение:** JSON-строка: `{"status":"ok","selectedId":"..."}`, отмена или ошибка.

**Особенности, ограничения и ошибки:** Выбор одной строки стандартного Win32-списка с Enter/Esc, клавиатурной навигацией, изменением размера и прокруткой длинных подписей.

`items` обязателен и не пуст. Каждый элемент содержит только `id` и `label`; `id` непустой, уникальный, до 256 UTF-16 единиц. Подпись, заголовок и приглашение — до 4096 единиц; JSON — до 1 МиБ единиц, список — до 2048 элементов. `title`, `prompt`, `selectedId` необязательны. Неизвестный предварительный ID, дубликаты ключей/ID, некорректный Unicode и неизвестные поля дают `invalid-options`. Без предварительного выбора выделяется первый элемент. Возвращается стабильный ID, а не текст или индекс. Отмена: `{"status":"cancelled"}`.

**Пример → результат**

```javascript
function Run() {
    try {
        var result = window.external.SelectFromList(
            '{"title":"Жанр","prompt":"Выберите жанр","items":[' +
            '{"id":"sf","label":"Фантастика"},{"id":"prose","label":"Проза"}],' +
            '"selectedId":"sf"}');
        // Например: {"status":"ok","selectedId":"prose"}
        window.external.MsgBox(result);
    } catch (e) { window.external.MsgBox("Ошибка: " + (e.description || e.message)); }
}
```

**Ожидаемый результат:** При выборе «Проза» возвращается `{"status":"ok","selectedId":"prose"}`; при отмене — `{"status":"cancelled"}`.

<a id="api-selectmultiplefromlist"></a>

### `SelectMultipleFromList(optionsJson)`

**Назначение:** Предлагает выбрать несколько элементов по стабильным ID.

**Сигнатура и параметры:** `window.external.SelectMultipleFromList(optionsJson)`.

DISPID **155** · API 1.4.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `optionsJson` | Да | Строка JSON с параметрами операции; поля, значения по умолчанию и ограничения описаны ниже. |

**Возвращаемое значение:** JSON-строка со `status` и массивом `selectedIds`; допустим пустой выбор.

**Особенности, ограничения и ошибки:** Пределы и структура элементов совпадают с `SelectFromList`; вместо `selectedId` используется необязательный массив `selectedIds`. Допустим пустой выбор; массив `items` должен содержать хотя бы один элемент.

Стандартный список поддерживает Ctrl/Shift и навигацию клавиатурой. ID возвращаются в порядке исходного списка. Подтверждение пустого выбора: `{"status":"ok","selectedIds":[]}`; отмена: `{"status":"cancelled"}`. Отсутствующие и повторяющиеся предварительные ID недопустимы.

**Пример → результат**

```javascript
function Run() {
    try {
        var result = window.external.SelectMultipleFromList(
            '{"title":"Жанры","items":[{"id":"sf","label":"Фантастика"},' +
            '{"id":"prose","label":"Проза"}],"selectedIds":["prose","sf"]}');
        // {"status":"ok","selectedIds":["sf","prose"]}
        window.external.MsgBox(result);
    } catch (e) { window.external.MsgBox("Ошибка: " + (e.description || e.message)); }
}
```

**Ожидаемый результат:** Если подтвердить оба жанра, возвращается `{"status":"ok","selectedIds":["sf","prose"]}` в порядке исходного списка.

<a id="api-choosecolor"></a>

### `ChooseColor(initialColor)`

**Назначение:** Открывает системный диалог выбора цвета.

**Сигнатура и параметры:** `window.external.ChooseColor(initialColor)`.

DISPID **156** · API 1.4.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `initialColor` | Да | Строка цвета в формате `#RRGGBB`. |

**Возвращаемое значение:** JSON-строка с `color` в верхнем регистре либо статусом отмены/ошибки.

**Особенности, ограничения и ошибки:** Регистр входных шестнадцатеричных цифр произвольный; результат нормализован к верхнему регистру.

Используется системный диалог, совместимый с Windows 7. Его оформление остаётся системным; этот метод сам не меняет цвет текста или оформление книги. Неверная строка цвета даёт `invalid-options`.

**Пример → результат**

```javascript
function Run() {
    try {
        var result = window.external.ChooseColor("#3366cc");
        // Подтверждение: {"status":"ok","color":"#3366CC"}
        // Отмена: {"status":"cancelled"}
        window.external.MsgBox(result);
    } catch (e) { window.external.MsgBox("Ошибка: " + (e.description || e.message)); }
}
```

**Ожидаемый результат:** Подтверждение исходного цвета возвращает `{"status":"ok","color":"#3366CC"}`. Книга не меняется.

<a id="api-getclipboardtext"></a>

### `GetClipboardText()`

**Назначение:** Читает Unicode-текст системного буфера обмена.

**Сигнатура и параметры:** `window.external.GetClipboardText()`.

DISPID **157** · API 1.4.0.

Параметров нет.

**Возвращаемое значение:** Строка `BSTR`; `""`, если текстового формата нет.

**Особенности, ограничения и ошибки:** Читает `CF_UNICODETEXT`.

Отсутствие текстового формата возвращает `""`. Занятый буфер, повреждённая/незавершённая строка, неверный Unicode и превышение размера дают COM-ошибку. Метод не меняет буфер. Отмены диалога нет.

**Пример → результат**

```javascript
function Run() {
    try {
        var text = window.external.GetClipboardText();
        // Например: "Первая строка\r\nВторая строка 😀"
        window.external.MsgBox(text);
    } catch (e) { window.external.MsgBox("Ошибка: " + (e.description || e.message)); }
}
```

**Ожидаемый результат:** Если в буфере «Первая строка\r\nВторая строка 😀», показан этот текст с переносом строки. Буфер и книга не меняются.

<a id="api-setclipboardtext"></a>

### `SetClipboardText(text)`

**Назначение:** Публикует Unicode-текст в системном буфере обмена.

**Сигнатура и параметры:** `window.external.SetClipboardText(text)`.

DISPID **158** · API 1.4.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `text` | Да | Строка текста. |

**Возвращаемое значение:** `true` после успешной публикации; отказ вызывает COM-ошибку.

**Особенности, ограничения и ошибки:** Публикуется `CF_UNICODETEXT`. Пустая строка допустима: `SetClipboardText("")` публикует корректный пустой текст.

Предел — 1 МиБ UTF-16 единиц; память включает завершающий NUL. Проверка и подготовка завершаются до замены буфера, поэтому неверный текст сохраняет прежнее содержимое. Ошибка доступа/публикации даёт COM-ошибку. Форматы предыдущего содержимого заменяются, вставка в книгу не производится.

**Пример → результат**

```javascript
function Run() {
    try {
        window.external.SetClipboardText("Привет, мир!\r\n😀");
    } catch (e) { window.external.MsgBox("Ошибка: " + (e.description || e.message)); }
}
```

**Ожидаемый результат:** Буфер содержит «Привет, мир!» и 😀 на следующей строке. Прежнее содержимое заменяется; книга не меняется.

<a id="api-getclipboardhtml"></a>

### `GetClipboardHtml()`

**Назначение:** Читает и очищает HTML-фрагмент из системного буфера.

**Сигнатура и параметры:** `window.external.GetClipboardHtml()`.

DISPID **159** · API 1.4.0.

Параметров нет.

**Возвращаемое значение:** Очищенная HTML-строка либо `""`, если HTML нет.

**Особенности, ограничения и ошибки:** Читает формат `HTML Format`.

Используется общий `ReadClipboardFragment`/`HtmlPasteSanitizer`: проверяются байтовые диапазоны CF_HTML, UTF-8, размер до 2 МиБ и поддерживаемая разметка. Отсутствие HTML возвращает `""`; повреждение, занятость и неподдерживаемый небезопасный фрагмент дают COM-ошибку. `Legacy` не означает безопасность. Чтение не создаёт DOM, не выполняет скрипты и не загружает внешние ресурсы.

**Пример → результат**

```javascript
function Run() {
    try {
        var html = window.external.GetClipboardHtml();
        // Например: "<p><strong>Цитата 😀</strong></p>"
        window.external.MsgBox(html);
    } catch (e) { window.external.MsgBox("Ошибка: " + (e.description || e.message)); }
}
```

**Ожидаемый результат:** Для безопасной цитаты показан, например, `<p><strong>Цитата 😀</strong></p>`. Чтение не вставляет её в книгу.

<a id="api-setclipboardhtml"></a>

### `SetClipboardHtml(html, plainText)`

**Назначение:** Публикует безопасный HTML вместе с его текстовым представлением.

**Сигнатура и параметры:** `window.external.SetClipboardHtml(html, plainText)`.

DISPID **160** · API 1.4.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `html` | Да | Строка HTML-фрагмента для очистки и публикации. |
| `plainText` | Да | Строка: явно заданное текстовое представление HTML. |

**Возвращаемое значение:** `true` после успешной публикации обоих форматов.

**Особенности, ограничения и ошибки:** Публикует нормализованный `HTML Format` и явно переданный `CF_UNICODETEXT` одним OLE `IDataObject`.

Оба аргумента обязательны; текст ограничен 1 МиБ UTF-16 единиц, итоговый CF_HTML вместе с заголовком — 2 МиБ. Смещения вычисляются по UTF-8 байтам. Пустой HTML допустим. Активное содержимое удаляется штатным санитайзером, если возможно безопасное нормализованное представление; опасные URL, неподдерживаемые сложные/внутренние фрагменты и `Legacy` отвергаются. Ошибки проверки и подготовки не меняют прежний буфер. Отказ публикации даёт COM-ошибку. Маркер внутренней копии FBE не выставляется; обычный Ctrl+V и его Undo остаются штатными. Данные буфера не записываются в журнал или файлы диагностики.

**Пример → результат**

```javascript
function Run() {
    try {
        window.external.SetClipboardHtml("<p><b>Цитата 😀</b></p>", "Цитата 😀"); // true
    } catch (e) { window.external.MsgBox("Ошибка: " + (e.description || e.message)); }
}
```

**Ожидаемый результат:** В буфере находятся нормализованный HTML `<p><strong>Цитата 😀</strong></p>` и текст «Цитата 😀». Книга и Undo не меняются.

<a id="api-pushstatusbartext"></a>

### `PushStatusBarText(text)`

**Назначение:** Временно перекрывает текст строки состояния сообщением скрипта.

**Сигнатура и параметры:** `window.external.PushStatusBarText(text)`.

DISPID **161** · API 1.4.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `text` | Да | Строка текста. |

**Возвращаемое значение:** Строковый токен, необходимый для `PopStatusBarText`.

**Особенности, ограничения и ошибки:** Сообщение — до 4096 UTF-16 единиц, в том числе пустое; глубина — до 64 сообщений одного контекста и до 256 во всех активных контекстах потока. Вне контекста — `E_UNEXPECTED`, превышение лимита — COM-ошибка. Соседние поля статусной строки не меняются. Приоритет: инкрементальный поиск → верхнее скриптовое сообщение → актуальное штатное временное сообщение → контекст документа. Очередь общих UI-сообщений вручную не прокачивается.

**Пример → результат**

```javascript
function Run() {
    try {
        var token = window.external.PushStatusBarText("Обработка книги...");
        try {
            // Работа скрипта.
        } finally {
            window.external.PopStatusBarText(token);
        }
    } catch (e) { window.external.MsgBox("Ошибка: " + (e.description || e.message)); }
}
```

**Ожидаемый результат:** Во время работы видно «Обработка книги...», после `finally` возвращается актуальное состояние редактора.

<a id="api-popstatusbartext"></a>

### `PopStatusBarText(token)`

**Назначение:** Снимает верхнее сообщение текущего скрипта из статусного стека.

**Сигнатура и параметры:** `window.external.PopStatusBarText(token)`.

DISPID **162** · API 1.4.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `token` | Да | Строка: непрозрачный токен, полученный соответствующим методом в этом контексте. |

**Возвращаемое значение:** `true`; неверный или не верхний токен вызывает COM-ошибку.

**Особенности, ограничения и ошибки:** Используется порядок LIFO. Чужой, повторный, очищенный или не верхний токен даёт COM-ошибку без изменения стека. Завершение скрипта, включая исключение JScript/COM, автоматически снимает оставшиеся сообщения. Вложенный скрипт владеет собственным стеком и не может снять сообщения родителя. Закрытие/замена документа обнуляет относящиеся к окну сообщения.

**Пример → результат**

```javascript
function Run() {
    try {
        var first = window.external.PushStatusBarText("Первое");
        var second = window.external.PushStatusBarText("Второе");
        window.external.PopStatusBarText(second); // true; снова «Первое»
        window.external.PopStatusBarText(first);  // true; актуальное состояние редактора
    } catch (e) { window.external.MsgBox("Ошибка: " + (e.description || e.message)); }
}
```

**Ожидаемый результат:** После снятия второго сообщения снова видно «Первое», после снятия первого — штатное состояние редактора.

<a id="api-clearstatusbartext"></a>

### `ClearStatusBarText()`

**Назначение:** Очищает все статусные сообщения текущего скрипта.

**Сигнатура и параметры:** `window.external.ClearStatusBarText()`.

DISPID **163** · API 1.4.0.

Параметров нет.

**Возвращаемое значение:** `true`, в том числе для пустого стека.

**Особенности, ограничения и ошибки:** Сообщения родительского скрипта и системное состояние не удаляются; пустой стек допустим. Вне контекста — COM-ошибка. После очистки отображается актуальное состояние, а не сохранённая копия старой надписи. Прежний `SetStatusBarText` сохраняет своё действие; его временное сообщение становится видимым после снятия скриптового перекрытия.

**Пример → результат**

```javascript
function Run() {
    try {
        window.external.PushStatusBarText("Временное сообщение");
        window.external.ClearStatusBarText(); // true
    } catch (e) { window.external.MsgBox("Ошибка: " + (e.description || e.message)); }
}
```

**Ожидаемый результат:** Временное сообщение исчезает; сообщения родительского скрипта и штатное состояние сохраняются.

<a id="document-controller-scripts"></a>

<a id="fbe-286-compatibility"></a>

## Совместимость с API FBE 2.8.6

Таблица охватывает все 19 имён из оригинального Readme FBE 2.8.6. Для обычного управляющего `.js` добавьте в его Script Card поле `"executionMode":"classic-286"` и запустите скрипт из меню в «Теле» или «Описании».

В классическом режиме команды открытия, создания, изменения XML, выбора кодировки и сохранения с классическим набором аргументов возвращают пустое значение. Отказы дают исключение, описание доступно через `e.description` и `e.message`. Методы проверки возвращают `true` при успехе и дают исключение при ошибке XML. Координаты ошибки доступны в сообщении, если валидатор их определил. `OpenDocument(path)` проверяет схему до открытия, а относительные пути отсчитываются от рабочего каталога. Классические `SaveDocumentAs(path)` и `SaveDocumentCopy(path)` могут заменить существующий файл. При передаче расширенных аргументов действуют правила Next.

В управляющем скрипте можно обращаться к текущей книге через `document` и `window.document`. После смены книги получите элементы и выделение заново. Доступны `MsgBox`, `AskYesNo`, `InputBox` и `apiRunCmd(path)`. Последний запускает обычный скрипт в открытой книге. Путь может быть относительным к папке контроллера.

Для `SelectFolder()` и `SelectSaveFile()` отсутствие аргументов, одиночный заголовок и несколько позиционных строк выбирают классический контракт со строковым результатом. Одна строка, которая после пробелов начинается с `{`, выбирает JSON-контракт Next. Чтобы передать такой заголовок позиционно, добавьте второй аргумент `""`. [Рекомендации и примеры пакетного запуска](#document-controller-scripts)

| Метод FBE 2.8.6 | Категория | Механизм FBE Next |
| --- | --- | --- |
| [`GetXMLDocument()`](#api-getxmldocument) | Совместимый по имени с дополнительной функциональностью | XML-бэкенд получает снимок, из которого создаётся независимый DOM MSXML 6. |
| [`GetXML()`](#api-getxml) | Совместимый по имени с дополнительной функциональностью | Механизм [`GetSourceText()`](#api-getsourcetext) с подстановкой кодировки сохранения в декларацию в визуальных режимах. |
| [`SetXMLDocument(doc)`](#api-setxmldocument) | Совместимый по имени с дополнительной функциональностью | Сериализует переданный DOM, проверяет XML и делегирует применение XML-бэкенду. |
| [`SetXML(xml)`](#api-setxml) | Совместимый по имени с дополнительной функциональностью | Проверяет XML, декларацию и кодировку перед применением через механизм [`ApplySourceText(xml, action)`](#api-applysourcetext). |
| [`SaveDocument()`](#api-savedocument) | Обёртка для совместимости | Направляет вызов в обработчик [`SaveCurrentDocument()`](#api-savecurrentdocument). |
| [`SaveDocumentAs(path)`](#api-savedocumentas) | Совместимый по имени с дополнительной функциональностью | Использует обработчик [`SaveCurrentDocumentAs(path, overwrite)`](#api-savecurrentdocumentas) и принимает необязательный `overwrite`. |
| [`SaveDocumentCopy(path)`](#api-savedocumentcopy) | Ранее существовавший метод FBE Next | Записывает отдельную копию. Действующий контракт принимает необязательный `overwrite`. |
| [`OpenDocument(path)`](#api-opendocument) | Самостоятельная реализация | Проверяет входной файл или архив и открывает книгу через контроллер жизненного цикла документа. |
| [`NewDocument()`](#api-newdocument) | Самостоятельная реализация | Создаёт документ из шаблона через контроллер жизненного цикла. |
| [`ValidateDocument()`](#api-validatedocument) | Обёртка для совместимости | Использует общий с [`ValidateCurrentDocument(optionsJson)`](#api-validatecurrentdocument) валидатор текущей книги и возвращает логическое значение. |
| [`ValidateXMLDocument(doc)`](#api-validatexmldocument) | Самостоятельная реализация | Сериализует переданный MSXML DOM и проверяет его штатным валидатором FB2. |
| [`ValidateXML(xml)`](#api-validatexml) | Самостоятельная реализация | Проверяет переданную XML-строку тем же штатным валидатором FB2. |
| [`IsDocumentModified()`](#api-isdocumentmodified) | Ранее существовавший метод FBE Next | Возвращает текущий признак несохранённых изменений редактора. |
| [`GetDocumentEncoding()`](#api-getdocumentencoding) | Самостоятельная реализация | Получает кодировку сохранения с учётом декларации в «Коде». |
| [`SetDocumentEncoding(encoding)`](#api-setdocumentencoding) | Самостоятельная реализация | Проверяет поддержку кодировки и возможность записи книги в ней, затем меняет настройку сохранения или декларацию в буфере «Код». |
| [`SelectFolder()`](#api-selectfolder) | Да | Выбирает существующую папку. JSON-вызов Next поддерживает несколько папок. |
| [`SelectFile()`](#api-selectfile) | Да | Выбирает существующий файл. |
| [`SelectSaveFile()`](#api-selectsavefile) | Да | Выбирает путь записи с подтверждением замены. |
| [`CloseDocument()`](#api-closedocument) | Да | Открывает чистую безымянную книгу и продолжает скрипт. |

### Контракты FBE Next

- **Смена книги.** `OpenDocument(path[, mode[, validation]])` и `NewDocument([mode])` требуют управляющий сценарий `.batch.js` и возвращают `true` после успешного перехода. `NewDocument()` создаёт чистый Untitled без пути. Режим `abort` по умолчанию отказывает при несохранённых изменениях. `save` сохраняет текущую книгу по назначенному пути, `discard` отбрасывает правки, `prompt` запрашивает решение. Для выбора книги в архиве с несколькими записями используйте `prompt`. Открытая Undo-группа или транзакция блокирует смену книги.
- **Сохранение.** `SaveDocument()` требует назначенный путь. У `SaveDocumentAs(path[, overwrite])` и `SaveDocumentCopy(path[, overwrite])` значение по умолчанию — `false`. Для существующей цели передавайте логическое `true` явно. Успешный `SaveDocumentAs()` назначает новый текущий путь. `SaveDocumentCopy()` записывает независимую копию в текущем формате и сохраняет путь, признак изменений и Undo/Redo открытой книги. Все три возвращают `true` при успешной записи. В «Коде» `SaveDocument()` и `SaveDocumentAs()` возвращают отказ при несохранённых правках буфера. Сначала примените его переходом в визуальный режим. `SaveDocumentCopy()` проверяет актуальный буфер и пишет копию, сохраняя состояние редактора.
- **Чтение XML.** `GetXML()` возвращает строку. В «Коде» это текущий буфер, даже если его XML синтаксически повреждён. В «Теле» и «Описании» берётся снимок книги с эффективной кодировкой сохранения в декларации. `GetXMLDocument()` разбирает снимок в отдельный DOM MSXML 6. DTD и внешние ресурсы запрещены. Редактирование этого объекта начнёт действовать в книге после успешного `SetXMLDocument()`. При отказе методы чтения возвращают `null`.
- **Запись XML.** `SetXML(xml[, action])` и `SetXMLDocument(doc[, action])` возвращают `true` после успешной проверки и применения. В визуальных режимах `action` задаёт название Undo-операции, по умолчанию `XML`. В «Коде» изменения идут в Undo Scintilla, а визуальные режимы получают их при переходе из «Кода» или перед сохранением. Поддерживается XML 1.0. Отсутствие `encoding` сохраняет текущую кодировку. Допустимое новое значение меняет кодировку сохранения. Попытка изменить `standalone` или версию XML отклоняется.
- **Проверка.** `ValidateDocument()` возвращает `true` для корректной открытой книги и `false` при ошибке проверки или техническом отказе. В «Коде» проверяется текущий буфер, в «Теле» и «Описании» — текущая книга. Для структурированной диагностики используйте [`ValidateCurrentDocument(optionsJson)`](#api-validatecurrentdocument). `ValidateXML()` и `ValidateXMLDocument()` проверяют аргумент как FB2, в том числе при закрытой книге, и возвращают логическое значение.
- **Кодировка и состояние.** `GetDocumentEncoding()` возвращает строку с именем кодировки либо `null`. `SetDocumentEncoding()` возвращает логическое значение. В «Коде» метод меняет декларацию в буфере, в «Теле» и «Описании» выбирает кодировку последующего сохранения. `IsDocumentModified()` возвращает логический признак изменений, в том числе ручных правок открытого буфера «Код».
- **Отказы и исключения.** Ожидаемые отказы методов совместимости API 1.6.0 дают `false` или `null`. `SaveDocumentCopy()`, `SaveCurrentDocument()` и `SaveCurrentDocumentAs()` передают ошибки записи через COM. Сразу читайте [`GetLastScriptingError()`](#api-getlastscriptingerror), а после XML-операции или `OpenDocument()` — [`GetLastSourceDiagnostic()`](#api-getlastsourcediagnostic), где доступны сообщение, строка и столбец. Неверное число или типы позиционных аргументов дают COM-исключение. Обрабатывайте его через `try/catch`. При `file-saved-editor-state-pending` запись уже состоялась, а состояние редактора требует проверки перед повтором.

### Выбор метода для нового скрипта

Выбирайте API по возможностям, формату результата и требованиям переносимости.

| Задача | Совместимый метод | Возможности FBE Next |
| --- | --- | --- |
| Сохранить книгу | [`SaveDocument()`](#api-savedocument) | [`SaveCurrentDocument()`](#api-savecurrentdocument) |
| Сохранить книгу под другим именем | [`SaveDocumentAs()`](#api-savedocumentas) | [`SaveCurrentDocumentAs(path, overwrite)`](#api-savecurrentdocumentas) |
| Проверить открытую книгу | [`ValidateDocument()`](#api-validatedocument) | [`ValidateCurrentDocument(optionsJson)`](#api-validatecurrentdocument) возвращает структурированный JSON. |
| Получить XML | [`GetXML()`](#api-getxml) | [`GetSourceText()`](#api-getsourcetext) для исходного текста, [`SerializeCurrentDocument()`](#api-serializecurrentdocument) для полного XML с ограничением размера строки. |
| Изменить XML | [`SetXML()`](#api-setxml) | [`ApplySourceText(xml, action)`](#api-applysourcetext) применяет проверенный XML через механизм редактора. |
| Обработать несколько книг | [`OpenDocument()`](#api-opendocument) | [`RunDocumentScriptEx`](#api-rundocumentscriptex), [`CloseCurrentDocument`](#api-closecurrentdocument) и [`ExitApplication`](#api-exitapplication) управляют запуском, закрытием книги и выходом. |

### Перенос в управляющий скрипт

Сохраните пример как `migrate.batch.js` в папке Scripts в UTF-8 с BOM или без него. Управляющий `.batch.js` выполняется в отдельном сеансе JScript и может менять книги. Обычный `.js` работает в MSHTML текущей книги. Для каждой следующей книги получите `window.document` заново, а при работе с XML запросите новый снимок через `GetXMLDocument()`. Существующий `.js` можно запустить через [`RunDocumentScript(path)`](#api-rundocumentscript) или [`RunDocumentScriptEx`](#api-rundocumentscriptex), который возвращает подробный результат. Для запуска дочернего скрипта используйте визуальный режим.

```javascript
function Run() {
    var api = window.external;
    if (!api.OpenDocument("D:\\Books\\Input.fb2"))
        throw new Error(api.GetLastScriptingError());

    // Обработайте открытую книгу.
    if (!api.ValidateDocument())
        throw new Error(api.GetLastSourceDiagnostic());
    try {
        api.SaveDocumentCopy("D:\\Books\\Output.fb2");
    } catch (error) {
        throw new Error(api.GetLastScriptingError());
    }
    if (!api.NewDocument("discard"))
        throw new Error(api.GetLastScriptingError());
}
```

Для следующей книги повторите открытие и обработку с новым путём. Вызывайте `NewDocument("discard")` или `CloseCurrentDocument("discard")` после успешной записи копии, если остаточные правки разрешено отбросить. Для выхода после завершения всех книг вызовите `ExitApplication()` и проверьте результат. При отказе остановите обработку и сохраните диагностику до следующего вызова API.

## Управляющие скрипты и пакетная обработка

В таблицах «Представления» означает активное представление в момент вызова метода. Обычный `.js` запускается из «Тела» или «Описания» и может затем переключить представление. Колонка «Без открытой книги» относится к вызовам из уже запущенного контроллера, например после `CloseCurrentDocument()`. Колонка о запуске без диалогов относится к дочернему `.js` с `interactive:false` в `RunDocumentScriptEx`. Запрет действует даже при аргументах, которые обычно позволяют обойтись без диалога, например `SaveBinary(path, data, false)`. При разрешённом вызове по-прежнему действуют условия остальных колонок и ограничения статьи.

Сохраните управляющий сценарий в UTF-8 (с BOM или без него) с окончанием `.batch.js` в папке Scripts и запустите через меню «Скрипты». Функция `Run()`, её переменные и циклы живут в отдельном сеансе JScript. `window.external` стабилен, а `window.document` возвращает DOM текущей книги или `null` в закрытом состоянии. После смены книги запросите DOM заново. Вызов `RunDocumentScript` запускает обычный скрипт в MSHTML текущей книги со штатными глобальными объектами и диалогами.

Для открытия, закрытия, создания и выхода `abort` используется по умолчанию. При наличии изменений `save` сохраняет по назначенному пути, `discard` продолжает без сохранения, `prompt` показывает штатный диалог, `abort` возвращает отказ. Открытая транзакция или Undo-группа блокирует переход. Ожидаемые отказы дают `false` или `null` для методов чтения. `GetLastScriptingError()` предоставляет код ошибки, `GetLastSourceDiagnostic()` доступные сведения об XML с координатами. Неверное число и типы аргументов приводят к COM-исключениям.

Сигнатуры, результаты вызовов и правила обработки отказов при переносе скриптов собраны в разделе [«Совместимость с API FBE 2.8.6»](#fbe-286-compatibility).

[Пример пакетной обработки](examples/batch-processing.batch.js) читает папку `D:\Пакетная обработка\Исходники`, обрабатывает книги по алфавиту и пишет копии с суффиксом `_DONE` в «Готовое». До открытия первой книги `AreSameDirectory` проверяет физическое равенство исходной, целевой и архивной папок. При рекурсивном режиме сверяются также реальные подкаталоги, а обход пропускает junction и символические ссылки. Исходники перемещаются после проверки записи и SHA-256. В `userScripts` передаются объекты `{id, arguments}` с UID или абсолютным путём и параметрами. При пустом массиве обрабатывается название через XML DOM. После неуспешного дочернего запуска контроллер закрывает изменённую книгу без сохранения. В корне пакета остаётся TXT-отчёт.

### Как проверить совместимость Script Card с пакетным запуском

- `unknown` — исходное состояние. Изменённый хеш, отсутствующая карточка и неподтверждённая положительная оценка возвращают это состояние.
- `interactive` — в проверяемой ревизии требуется пользовательский ввод, например подтверждение каждой правки.
- `safe` — для текущего SHA-256 пройдены адресные сценарии штатного завершения и ошибок без диалогов.
- `conditional` — проверен режим с явно перечисленными в `batchArguments` скалярными значениями, например `{"renumberNotes":true}`. Дополнительные аргументы допустимы, если их обрабатывает сама проверенная ревизия.

Положительная оценка требует `sourceRevision.reviewStatus:"reviewed"`, совпадающего SHA-256 и полного пустого списка внешних зависимостей. В зависимости от формата карточки хеш покрывает файл целиком либо байты за вычетом встроенного комментария карточки. В проверку включайте загрузку и запуск, отсутствие нужных данных, отказы и отмену. Вызовы могут быть скрыты в вспомогательных функциях и внешних компонентах. Для испытания откройте копию книги, вызовите `RunDocumentScriptEx(id, '{"interactive":false,"arguments":{"renumberNotes":true}}')` и проверьте `status`, `result`, `errors`, `documentChanged` и содержимое книги.

MSHTML по-прежнему запускает скрипт в контексте редактора. Редактор перехватывает штатные API диалогов и доступные вызовы текущего окна MSHTML, включая `alert`, `confirm`, `prompt`, `showModalDialog`, `showModelessDialog`, `open` и `print`. При отказе редактор не подставляет ответ пользователя. Любая попытка обращения к заблокированному методу сохраняется в результате, даже если скрипт поймал исключение. Сохранение и экспорт книги, смена документа и вложенный запуск отключены в неинтерактивном дочернем скрипте. Произвольные диалоги ActiveX, отдельные окна и вызовы через сохранённые ссылки на объекты не изолируются. При статусе, отличном от `ok`, сохранение остаётся решением контроллера.

В обычном .js глобальные объекты MSHTML принадлежат текущей книге. В управляющем скрипте используйте явные `window.document` и `window.external`. Методы OpenDocument, NewDocument, CloseCurrentDocument и RunDocumentScript требуют управляющего скрипта (.batch.js). Из обычного скрипта они возвращают false и document-controller-required.

Сохраните существующую функцию Run() обычного скрипта в format.js. В соседнем файле format-all.batch.js откройте книгу, вызовите format.js, запишите копию и оставьте чистый Untitled. Для закрытия редактора вызовите ExitApplication() после обработки.

```javascript
function Run() {
    var api = window.external;
    var formatter = api.CombinePath(api.GetCurrentScriptDirectory(), "format.js");
    if (!api.OpenDocument("D:\\Books\\Input.fb2") ||
        !api.RunDocumentScript(formatter) ||
        !api.SaveDocumentCopy("D:\\Books\\Output.fb2") ||
        !api.NewDocument("discard")) {
        throw new Error(api.GetLastScriptingError());
    }
}
```

<!-- method-source: Жизненный цикл, XML и кодировка API 1.6.0 -->

В режиме save отредактированный буфер «Код» сначала проверяется и согласуется с «Телом», затем сохраняется. Ошибка до записи оставляет буфер и историю. Код file-saved-editor-state-pending означает, что физическая запись завершилась, а смена книги прервана.

XML API поддерживает версию 1.0. Отсутствие encoding сохраняет текущую кодировку. Поддерживаемое новое encoding выбирает кодировку сохранения, как SetDocumentEncoding. Изменение standalone и другие версии отклоняются с кодом unsupported-xml-declaration. В «Коде» SetXML и SetXMLDocument добавляют одну правку в историю Scintilla, поверх ручных правок. «Тело» получает текущий XML при переходе из «Кода» или перед сохранением.

<a id="api-opendocument"></a>

### `OpenDocument(path[, mode[, validation]])`

**Назначение:** Открывает FB2, FBD или архив ZIP/RAR по локальному или UNC-пути. Относительный путь отсчитывается от рабочего каталога. При отказе прежняя книга остаётся открытой.

**Сигнатура и параметры:** `window.external.OpenDocument(path[, mode[, validation]])`.

DISPID **169** · API 1.6.0.

**Возвращаемое значение:** Логическое значение.

**Особенности, ограничения и ошибки:** Для вызова нужен файл `.batch.js`. Для архива с несколькими книгами используйте `prompt`: он показывает выбор записи. Остальные режимы возвращают `archive-entry-required`.

Второй аргумент управляет несохранёнными изменениями: `abort` (по умолчанию), `save`, `discard` или `prompt`. Третий задаёт проверку при открытии:

- `normal` — штатное открытие Next. Это режим по умолчанию для вызовов Next.
- `strict` — проверка FB2 по комплектной XSD до смены книги.
- `repair` — проверка FB2, сортировка элементов в `title-info`, `src-title-info`, `document-info` и `publish-info` по XSD при нарушении порядка и повторная проверка. Исправленная книга открывается с несохранёнными изменениями. При отказе прежняя книга и её правки сохраняются.

Передайте `undefined` вторым аргументом, чтобы выбрать проверку и сохранить режим `abort`. Сразу после вызова `GetLastSourceDiagnostic()` возвращает исходное нарушение, изменённые разделы и результат повторной проверки, если она выполнялась. `OpenDocument()` не записывает исправления в исходный файл. `ValidateXML()` и `ValidateXMLDocument()` по-прежнему проверяют переданный XML без исправлений. В классическом режиме вызов `OpenDocument(path)` сохраняет правила 2.8.6. Если при повторном открытии той же книги правки записаны на диск, редактор загружает сохранённые данные. Если для входного файла уже подготовлено исправление, сначала отдельно сохраните или отбросьте текущие правки.

См. также · [`NewDocument()`](#api-newdocument), [`CloseCurrentDocument()`](#api-closecurrentdocument), [`RunDocumentScript()`](#api-rundocumentscript), [`RunDocumentScriptEx()`](#api-rundocumentscriptex).

**Пример → результат**

```javascript
function Run() {
    return window.external.OpenDocument("D:\\Books\\Пример.fb2");
}
```

**Ожидаемый результат:** Открывает FB2, FBD или архив ZIP/RAR по локальному или UNC-пути. Относительный путь отсчитывается от рабочего каталога. При отказе прежняя книга остаётся открытой.

<a id="api-closecurrentdocument"></a>

### `CloseCurrentDocument([mode])`

**Назначение:** Закрывает книгу. Повторный вызов после закрытия допустим.

**Сигнатура и параметры:** `window.external.CloseCurrentDocument([mode])`.

DISPID **170** · API 1.6.0.

**Возвращаемое значение:** Логическое значение.

**Особенности, ограничения и ошибки:** Для вызова нужен файл `.batch.js`.

**Пример → результат**

```javascript
function Run() {
    return window.external.CloseCurrentDocument();
}
```

**Ожидаемый результат:** Закрывает книгу. Повторный вызов после закрытия допустим.

<a id="api-newdocument"></a>

### `NewDocument([mode])`

**Назначение:** Создаёт чистый Untitled с начальным шаблоном FB2 и пустым путём.

**Сигнатура и параметры:** `window.external.NewDocument([mode])`.

DISPID **171** · API 1.6.0.

**Возвращаемое значение:** Логическое значение.

**Особенности, ограничения и ошибки:** Для вызова нужен файл `.batch.js`.

См. также · [`OpenDocument()`](#api-opendocument), [`CloseCurrentDocument()`](#api-closecurrentdocument), [`ExitApplication()`](#api-exitapplication).

**Пример → результат**

```javascript
function Run() {
    return window.external.NewDocument();
}
```

**Ожидаемый результат:** Создаёт чистый Untitled с начальным шаблоном FB2 и пустым путём.

<a id="api-isdocumentopen"></a>

### `IsDocumentOpen()`

**Назначение:** Возвращает true для открытой книги, включая чистый Untitled.

**Сигнатура и параметры:** `window.external.IsDocumentOpen()`.

DISPID **172** · API 1.6.0.

**Возвращаемое значение:** Логическое значение.

**Особенности, ограничения и ошибки:** Подробности об отказе доступны через GetLastScriptingError.

**Пример → результат**

```javascript
function Run() {
    return window.external.IsDocumentOpen();
}
```

**Ожидаемый результат:** Возвращает true для открытой книги, включая чистый Untitled.

<a id="api-exitapplication"></a>

### `ExitApplication([mode])`

**Назначение:** Принимает запрос на штатный выход. Режим повторно проверяется после выполнения Run.

**Сигнатура и параметры:** `window.external.ExitApplication([mode])`.

DISPID **173** · API 1.6.0.

**Возвращаемое значение:** Логическое значение.

**Особенности, ограничения и ошибки:** Подробности об отказе доступны через GetLastScriptingError.

**Пример → результат**

```javascript
function Run() {
    return window.external.ExitApplication();
}
```

**Ожидаемый результат:** Принимает запрос на штатный выход. Режим повторно проверяется после выполнения Run.

<a id="api-getxml"></a>

### `GetXML()`

**Назначение:** Возвращает полный XML. В режиме «Код» возвращает текущий буфер, в том числе повреждённый XML.

**Сигнатура и параметры:** `window.external.GetXML()`.

DISPID **174** · API 1.6.0.

**Возвращаемое значение:** Значение описанного типа или `null` при отказе.

**Особенности, ограничения и ошибки:** Подробности об отказе доступны через GetLastScriptingError.

См. также · [`GetXMLDocument()`](#api-getxmldocument), [`GetSourceText()`](#api-getsourcetext), [`SerializeCurrentDocument()`](#api-serializecurrentdocument), [`SetXML()`](#api-setxml).

**Пример → результат**

```javascript
function Run() {
    return window.external.GetXML();
}
```

**Ожидаемый результат:** Возвращает полный XML. В режиме «Код» возвращает текущий буфер, в том числе повреждённый XML.

<a id="api-getxmldocument"></a>

### `GetXMLDocument()`

**Назначение:** Возвращает независимый XML DOM MSXML 6. DTD и внешние ресурсы запрещены.

**Сигнатура и параметры:** `window.external.GetXMLDocument()`.

DISPID **175** · API 1.6.0.

**Возвращаемое значение:** Значение описанного типа или `null` при отказе.

**Особенности, ограничения и ошибки:** Подробности об отказе доступны через GetLastScriptingError.

См. также · [`GetXML()`](#api-getxml), [`SetXMLDocument()`](#api-setxmldocument), [`ValidateXMLDocument()`](#api-validatexmldocument), [`GetSourceText()`](#api-getsourcetext).

**Пример → результат**

```javascript
function Run() {
    var xml = window.external.GetXMLDocument();
    if (!xml) return null;
    xml.setProperty("SelectionNamespaces", "xmlns:fb='http://www.gribuser.ru/xml/fictionbook/2.0'");
    return xml.selectSingleNode("//fb:book-title");
}
```

**Ожидаемый результат:** Возвращает независимый XML DOM MSXML 6. DTD и внешние ресурсы запрещены.

<a id="api-setxml"></a>

### `SetXML(xml[, action])`

**Назначение:** Проверяет и применяет XML к книге. Параметр action задаёт подпись операции Undo в «Теле».

**Сигнатура и параметры:** `window.external.SetXML(xml[, action])` или `window.external.SetXML(xml, withUndo[, action])`.

DISPID **176** · API 1.6.0.

**Возвращаемое значение:** Формы Next возвращают логическое значение. Явная Boolean-форма FBE 2.8.7 возвращает `undefined` при успехе и выдаёт исключение с диагностикой при отказе.

**Особенности, ограничения и ошибки:** Второй аргумент формы Next — необязательная строка с именем операции. В форме FBE 2.8.7 второй аргумент имеет тип Boolean, третьим можно передать строку. `true` добавляет одну запись Undo при изменении. Пустое или пропущенное имя даёт `XML document change`. В «Коде» используются стандартные подписи Undo и Redo. `false` после успешного применения очищает Undo и Redo документа во всех видах, в том числе при эквивалентном XML. Эквивалентный вызов не меняет отметку о сохранённости. Имя при `false` игнорируется. Однопараметрический вызов остаётся отменяемым в Next и сохраняет действующий контракт `classic-286`. При открытой группе Undo явная операция отклоняется. Для обычной формы сведения об отказе доступны через GetLastScriptingError.

См. также · [`SetXMLDocument()`](#api-setxmldocument), [`ApplySourceText()`](#api-applysourcetext), [`ValidateXML()`](#api-validatexml), [`GetXML()`](#api-getxml).

**Пример → результат**

```javascript
function Run() {
    return window.external.SetXML(window.external.GetXML());
}
```

**Ожидаемый результат:** Проверяет и применяет XML к книге. Параметр action задаёт подпись операции Undo в «Теле».

<a id="api-setxmldocument"></a>

### `SetXMLDocument(doc[, action])`

**Назначение:** Применяет документ MSXML. Изменения в объекте начинают действовать после вызова.

**Сигнатура и параметры:** `window.external.SetXMLDocument(doc[, action])` или `window.external.SetXMLDocument(doc, withUndo[, action])`.

DISPID **177** · API 1.6.0.

**Возвращаемое значение:** Формы Next возвращают логическое значение. Явная Boolean-форма FBE 2.8.7 возвращает `undefined` при успехе и выдаёт исключение с диагностикой при отказе.

**Особенности, ограничения и ошибки:** Аргумент `doc` — документ MSXML. Правила выбора формы, имени и очистки Undo и Redo совпадают с [SetXML](#api-setxml). При открытой группе Undo явная операция отклоняется.

См. также · [`GetXMLDocument()`](#api-getxmldocument), [`SetXML()`](#api-setxml), [`ApplySourceText()`](#api-applysourcetext), [`ValidateXMLDocument()`](#api-validatexmldocument).

**Пример → результат**

```javascript
function Run() {
    return window.external.SetXMLDocument(window.external.GetXMLDocument());
}
```

**Ожидаемый результат:** Применяет документ MSXML. Изменения в объекте начинают действовать после вызова.

<a id="api-validatexml"></a>

### `ValidateXML(xml)`

**Назначение:** Проверяет внешнюю XML-строку по правилам FB2, в том числе без открытой книги.

**Сигнатура и параметры:** `window.external.ValidateXML(xml)`.

DISPID **178** · API 1.6.0.

**Возвращаемое значение:** Логическое значение.

**Особенности, ограничения и ошибки:** Подробности об отказе доступны через GetLastScriptingError.

См. также · [`ValidateXMLDocument()`](#api-validatexmldocument), [`ValidateDocument()`](#api-validatedocument), [`ValidateSourceText()`](#api-validatesourcetext), [`SetXML()`](#api-setxml).

**Пример → результат**

```javascript
function Run() {
    return window.external.ValidateXML("<wrong/>");
}
```

**Ожидаемый результат:** Проверяет внешнюю XML-строку по правилам FB2, в том числе без открытой книги.

<a id="api-validatexmldocument"></a>

### `ValidateXMLDocument(doc)`

**Назначение:** Проверяет внешний XML DOM по правилам FB2, в том числе без открытой книги.

**Сигнатура и параметры:** `window.external.ValidateXMLDocument(doc)`.

DISPID **179** · API 1.6.0.

**Возвращаемое значение:** Логическое значение.

**Особенности, ограничения и ошибки:** Подробности об отказе доступны через GetLastScriptingError.

См. также · [`ValidateXML()`](#api-validatexml), [`ValidateDocument()`](#api-validatedocument), [`GetXMLDocument()`](#api-getxmldocument), [`SetXMLDocument()`](#api-setxmldocument).

**Пример → результат**

```javascript
function Run() {
    return window.external.ValidateXMLDocument(window.external.GetXMLDocument());
}
```

**Ожидаемый результат:** Проверяет внешний XML DOM по правилам FB2, в том числе без открытой книги.

<a id="api-validatedocument"></a>

### `ValidateDocument()`

**Назначение:** Проверяет открытую книгу. За подробным JSON обращайтесь к ValidateCurrentDocument.

**Сигнатура и параметры:** `window.external.ValidateDocument()`.

DISPID **180** · API 1.6.0.

**Возвращаемое значение:** Логическое значение.

**Особенности, ограничения и ошибки:** Подробности об отказе доступны через GetLastScriptingError.

См. также · [`ValidateCurrentDocument()`](#api-validatecurrentdocument), [`ValidateXML()`](#api-validatexml), [`ValidateXMLDocument()`](#api-validatexmldocument), [`GetLastSourceDiagnostic()`](#api-getlastsourcediagnostic).

**Пример → результат**

```javascript
function Run() {
    return window.external.ValidateDocument();
}
```

**Ожидаемый результат:** Проверяет открытую книгу. За подробным JSON обращайтесь к ValidateCurrentDocument.

<a id="api-savedocument"></a>

### `SaveDocument()`

**Назначение:** Обёртка для совместимости по имени с FBE 2.8.6. Сохраняет книгу через механизм [`SaveCurrentDocument()`](#api-savecurrentdocument). Для Untitled требуется `SaveDocumentAs`.

**Сигнатура и параметры:** `window.external.SaveDocument()`.

DISPID **181** · API 1.6.0.

**Возвращаемое значение:** Логическое значение.

**Особенности, ограничения и ошибки:** Подробности об отказе доступны через GetLastScriptingError.

См. также · [`SaveCurrentDocument()`](#api-savecurrentdocument), [`SaveDocumentAs()`](#api-savedocumentas), [`SaveDocumentCopy()`](#api-savedocumentcopy).

**Пример → результат**

```javascript
function Run() {
    return window.external.SaveDocument();
}
```

**Ожидаемый результат:** Сохраняет книгу через SaveCurrentDocument. Для Untitled требуется SaveDocumentAs.

<a id="api-savedocumentas"></a>

### `SaveDocumentAs(path[, overwrite])`

**Назначение:** Сохраняет книгу через SaveCurrentDocumentAs. Флаг перезаписи по умолчанию false.

**Сигнатура и параметры:** `window.external.SaveDocumentAs(path[, overwrite])`.

DISPID **182** · API 1.6.0.

**Возвращаемое значение:** Логическое значение.

**Особенности, ограничения и ошибки:** Подробности об отказе доступны через GetLastScriptingError.

См. также · [`SaveCurrentDocumentAs()`](#api-savecurrentdocumentas), [`SaveDocument()`](#api-savedocument), [`SaveDocumentCopy()`](#api-savedocumentcopy).

**Пример → результат**

```javascript
function Run() {
    return window.external.SaveDocumentAs("D:\\Books\\Новая книга.fb2");
}
```

**Ожидаемый результат:** Сохраняет книгу через SaveCurrentDocumentAs. Флаг перезаписи по умолчанию false.

<a id="api-getdocumentencoding"></a>

### `GetDocumentEncoding()`

**Назначение:** Возвращает кодировку сохранения. В режиме «Код» учитывает XML-декларацию.

**Сигнатура и параметры:** `window.external.GetDocumentEncoding()`.

DISPID **183** · API 1.6.0.

**Возвращаемое значение:** Значение описанного типа или `null` при отказе.

**Особенности, ограничения и ошибки:** Подробности об отказе доступны через GetLastScriptingError.

См. также · [`SetDocumentEncoding()`](#api-setdocumentencoding), [`GetXML()`](#api-getxml).

**Пример → результат**

```javascript
function Run() {
    return window.external.GetDocumentEncoding();
}
```

**Ожидаемый результат:** Возвращает кодировку сохранения. В режиме «Код» учитывает XML-декларацию.

<a id="api-setdocumentencoding"></a>

### `SetDocumentEncoding(encoding)`

**Назначение:** Устанавливает кодировку сохранения. Проверяет возможность записи без потери текста.

**Сигнатура и параметры:** `window.external.SetDocumentEncoding(encoding)`.

DISPID **184** · API 1.6.0.

**Возвращаемое значение:** Логическое значение.

**Особенности, ограничения и ошибки:** Подробности об отказе доступны через GetLastScriptingError.

См. также · [`GetDocumentEncoding()`](#api-getdocumentencoding), [`SetXML()`](#api-setxml).

**Пример → результат**

```javascript
function Run() {
    return window.external.SetDocumentEncoding("windows-1251");
}
```

**Ожидаемый результат:** Устанавливает кодировку сохранения. Проверяет возможность записи без потери текста.

<a id="api-rundocumentscript"></a>

### `RunDocumentScript(path)`

**Назначение:** Запускает обычный .js по абсолютному пути в MSHTML текущей книги.

**Сигнатура и параметры:** `window.external.RunDocumentScript(path)`.

DISPID **185** · API 1.6.0.

**Возвращаемое значение:** Логическое значение.

**Особенности, ограничения и ошибки:** Для вызова нужен файл `.batch.js`.

**Пример → результат**

```javascript
function Run() {
    return window.external.RunDocumentScript("D:\\Scripts\\Правка.js");
}
```

**Ожидаемый результат:** Запускает обычный .js по абсолютному пути в MSHTML текущей книги.

<!-- method-source: Файлы, скрипты и управление редактором -->

<a id="api-listfiles"></a>

### `ListFiles(directory[, optionsJson])`

**Назначение:** Перечисляет файлы.

**Сигнатура и параметры:** `window.external.ListFiles(directory[, optionsJson])`.
DISPID **186** · API 1.6.0.

**Возвращаемое значение:** JSON с массивом `entries`. Каждый элемент содержит `path`, `name`, `size`, `createdUtc`, `modifiedUtc`, `accessedUtc`, `attributes` и `isDirectory`. Структурированный результат содержит `schemaVersion: 1`.

**Особенности, ограничения и ошибки:** `filter` — маска имени (по умолчанию `*`), `sort` — `name` (по умолчанию), `size` или `date` (дата изменения). Ключи `recursive`, `descending`, `includeHidden`, `includeSystem`, `followReparsePoints` имеют тип boolean и по умолчанию равны `false`. Маска не ограничивает обход подкаталогов. Идентификаторы файловой системы исключают повторы и циклы. Даты в UTC; неизвестные даты представлены `null`. Доступно во всех режимах и без книги. Пути Win32 поддерживают Unicode и UNC в пределах MAX_PATH. Ошибка COM доступна через `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.ListFiles("D:\\Books", '{"filter":"*.fb2","recursive":true}');
}
```

**Ожидаемый результат:** Перечисляет файлы.

<a id="api-listdirectories"></a>

### `ListDirectories(directory[, optionsJson])`

**Назначение:** Перечисляет каталоги.

**Сигнатура и параметры:** `window.external.ListDirectories(directory[, optionsJson])`.
DISPID **187** · API 1.6.0.

**Возвращаемое значение:** JSON в том же формате, что и у `ListFiles`. Структурированный результат содержит `schemaVersion: 1`.

**Особенности, ограничения и ошибки:** `filter` — маска имени (по умолчанию `*`), `sort` — `name` (по умолчанию), `size` или `date` (дата изменения). Ключи `recursive`, `descending`, `includeHidden`, `includeSystem`, `followReparsePoints` имеют тип boolean и по умолчанию равны `false`. Маска не ограничивает обход подкаталогов. Идентификаторы файловой системы исключают повторы и циклы. Даты в UTC; неизвестные даты представлены `null`. Доступно во всех режимах и без книги. Пути Win32 поддерживают Unicode и UNC в пределах MAX_PATH. Ошибка COM доступна через `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.ListDirectories("D:\\Books", '{"recursive":true}');
}
```

**Ожидаемый результат:** Перечисляет каталоги.

<a id="api-copyfile"></a>

### `CopyFile(source, destination[, overwrite])`

**Назначение:** Копирует файл.

**Сигнатура и параметры:** `window.external.CopyFile(source, destination[, overwrite])`.
DISPID **188** · API 1.6.0.

**Возвращаемое значение:** `true` после записи.

**Особенности, ограничения и ошибки:** `overwrite` — логическое значение, по умолчанию `false`. Каталог назначения должен существовать. Ссылки и каталоги в позиции цели отклоняются. Источник и цель должны быть разными физическими файлами. Доступно во всех режимах и без книги. Пути Win32 поддерживают Unicode и UNC в пределах MAX_PATH. Ошибка COM доступна через `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.CopyFile("D:\\Books\\a.fb2", "D:\\Output\\a.fb2");
}
```

**Ожидаемый результат:** Копирует файл.

<a id="api-movefile"></a>

### `MoveFile(source, destination[, overwrite])`

**Назначение:** Перемещает или переименовывает файл.

**Сигнатура и параметры:** `window.external.MoveFile(source, destination[, overwrite])`.
DISPID **189** · API 1.6.0.

**Возвращаемое значение:** `true` после перемещения.

**Особенности, ограничения и ошибки:** `overwrite` — логическое значение, по умолчанию `false`. Каталог назначения должен существовать. Ссылки и каталоги в позиции цели отклоняются. Источник и цель должны быть разными физическими файлами. Между томами редактор проверяет SHA-256 копии перед удалением исходника. Перемещение символической ссылки или другого reparse-объекта отклоняется. Доступно во всех режимах и без книги. Пути Win32 поддерживают Unicode и UNC в пределах MAX_PATH. Ошибка COM доступна через `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.MoveFile("D:\\Books\\a.fb2", "D:\\Output\\a.fb2");
}
```

**Ожидаемый результат:** Перемещает или переименовывает файл.

<a id="api-getfileinfo"></a>

### `GetFileInfo(path)`

**Назначение:** Читает сведения о файле.

**Сигнатура и параметры:** `window.external.GetFileInfo(path)`.
DISPID **190** · API 1.6.0.

**Возвращаемое значение:** JSON с объектом `file` в формате строки `ListFiles`. Структурированный результат содержит `schemaVersion: 1`.

**Особенности, ограничения и ошибки:** Для каталога используйте `ListDirectories` в родительской папке. Доступно во всех режимах и без книги. Пути Win32 поддерживают Unicode и UNC в пределах MAX_PATH. Ошибка COM доступна через `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.GetFileInfo("D:\\Books\\a.fb2");
}
```

**Ожидаемый результат:** Читает сведения о файле.

<a id="api-getfilehash"></a>

### `GetFileHash(path[, algorithm])`

**Назначение:** Вычисляет хеш содержимого файла.

**Сигнатура и параметры:** `window.external.GetFileHash(path[, algorithm])`.
DISPID **191** · API 1.6.0.

**Возвращаемое значение:** Строка из шестнадцатеричных цифр нижнего регистра.

**Особенности, ограничения и ошибки:** Поддерживаются `SHA-256` (по умолчанию), `SHA-512`, `SHA-1` и `MD5`. Допустимы написания без дефиса. Файл читается блоками через Windows CNG. Доступно во всех режимах и без книги. Пути Win32 поддерживают Unicode и UNC в пределах MAX_PATH. Ошибка COM доступна через `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.GetFileHash("D:\\Books\\a.fb2", "SHA-256");
}
```

**Ожидаемый результат:** Вычисляет хеш содержимого файла.

<a id="api-aresamefile"></a>

### `AreSameFile(path1, path2)`

**Назначение:** Сравнивает физические идентификаторы двух файлов.

**Сигнатура и параметры:** `window.external.AreSameFile(path1, path2)`.
DISPID **192** · API 1.6.0.

**Возвращаемое значение:** `true`, если пути ведут к одному файлу.

**Особенности, ограничения и ошибки:** Разные жёсткие ссылки на один файл равны. Оба пути должны существовать. Доступно во всех режимах и без книги. Пути Win32 поддерживают Unicode и UNC в пределах MAX_PATH. Ошибка COM доступна через `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.AreSameFile("D:\\Books\\a.fb2", "D:\\Books\\.\\a.fb2");
}
```

**Ожидаемый результат:** Сравнивает физические идентификаторы двух файлов.

<a id="api-aresamedirectory"></a>

### `AreSameDirectory(path1, path2)`

**Назначение:** Сравнивает физические идентификаторы двух каталогов.

**Сигнатура и параметры:** `window.external.AreSameDirectory(path1, path2)`.
DISPID **193** · API 1.6.0.

**Возвращаемое значение:** `true`, если пути ведут к одному каталогу.

**Особенности, ограничения и ошибки:** Символические ссылки и junction сравниваются по их цели. Оба пути должны существовать. Доступно во всех режимах и без книги. Пути Win32 поддерживают Unicode и UNC в пределах MAX_PATH. Ошибка COM доступна через `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.AreSameDirectory("D:\\Books", "D:\\Books\\.");
}
```

**Ожидаемый результат:** Сравнивает физические идентификаторы двух каталогов.

<a id="api-listscripts"></a>

### `ListScripts([optionsJson])`

**Назначение:** Читает зарегистрированные в редакторе скрипты.

**Сигнатура и параметры:** `window.external.ListScripts([optionsJson])`.
DISPID **194** · API 1.6.0.

**Возвращаемое значение:** JSON с массивом `scripts`. Структурированный результат содержит `schemaVersion: 1`.

**Особенности, ограничения и ошибки:** Доступно во всех режимах и без книги. Элемент содержит `id`, `name`, `path`, `type`, категорию (если есть), а при наличии в Script Card — `title`, `version`, `description` и `authors`. Типы `batch` и `document`. Для `.batch.js` выставляется `batchController`. Совместимость обычного скрипта с запуском без диалогов в реестре не хранится. Необязательный ключ `type` фильтрует результат; `{}` выбирает все типы. Каждая запись содержит эффективный `batchCompatibility`. Для проверенной ревизии возвращается `batchRevision` (SHA-256), а для `conditional` — также `batchArguments`. Остальные поля каталога сохраняются.

**Пример → результат**

```javascript
function Run() {
    return window.external.ListScripts('{"type":"document"}');
}
```

**Ожидаемый результат:** Читает зарегистрированные в редакторе скрипты.

<a id="api-getscriptinfo"></a>

### `GetScriptInfo(id)`

**Назначение:** Читает сведения о зарегистрированном скрипте.

**Сигнатура и параметры:** `window.external.GetScriptInfo(id)`.
DISPID **195** · API 1.6.0.

**Возвращаемое значение:** JSON с объектом `script` или `null` при ошибке. Структурированный результат содержит `schemaVersion: 1`.

**Особенности, ограничения и ошибки:** Доступно во всех режимах и без книги. Элемент содержит `id`, `name`, `path`, `type`, категорию (если есть), а при наличии в Script Card — `title`, `version`, `description` и `authors`. Типы `batch` и `document`. Для `.batch.js` выставляется `batchController`. Совместимость обычного скрипта с запуском без диалогов в реестре не хранится. Передайте постоянный `id`, полученный от `ListScripts` или `GetCurrentScriptId`. Поле `script` содержит `batchCompatibility`. Для проверенной ревизии возвращается `batchRevision` (SHA-256), а для `conditional` — также `batchArguments`.

**Пример → результат**

```javascript
function Run() {
    return window.external.GetScriptInfo(window.external.GetCurrentScriptId());
}
```

**Ожидаемый результат:** Читает сведения о зарегистрированном скрипте.

<a id="api-setcurrentviewmode"></a>

### `SetCurrentViewMode(mode)`

**Назначение:** Переключает представление редактора.

**Сигнатура и параметры:** `window.external.SetCurrentViewMode(mode)`.
DISPID **196** · API 1.6.0.

**Возвращаемое значение:** `true`, если нужное представление активно.

**Особенности, ограничения и ошибки:** Режимы — `design`, `description`, `source`. При недопустимом переходе возвращает `false` и сохраняет активное представление и буфер. Доступно в «Теле», «Описании» и «Коде». При ошибке смотрите `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.SetCurrentViewMode("source");
}
```

**Ожидаемый результат:** Переключает представление редактора.

<a id="api-getdocumentinfo"></a>

### `GetDocumentInfo()`

**Назначение:** Читает состояние текущей книги.

**Сигнатура и параметры:** `window.external.GetDocumentInfo()`.
DISPID **197** · API 1.6.0.

**Возвращаемое значение:** JSON с `open`, `name`, `path`, `format`, `encoding`, `viewMode`, `modified`, `archive` и `canSaveToPath`. Структурированный результат содержит `schemaVersion: 1`.

**Особенности, ограничения и ошибки:** Доступно без книги. `canSaveToPath` описывает выбор команды «Сохранить»; права и доступность файла проверяются при записи. Доступно в «Теле», «Описании» и «Коде». При ошибке смотрите `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.GetDocumentInfo();
}
```

**Ожидаемый результат:** Читает состояние текущей книги.

<a id="api-getdocumentlocation"></a>

### `GetDocumentLocation()`

**Назначение:** Читает расположение текущей книги.

**Сигнатура и параметры:** `window.external.GetDocumentLocation()`.
DISPID **198** · API 1.6.0.

**Возвращаемое значение:** JSON с `open`, `storagePath`, `container` (`none`, `zip`, `rar`), `entryPath` и `entryOccurrence`. Структурированный результат содержит `schemaVersion: 1`.

**Особенности, ограничения и ошибки:** Доступно без книги. У несохранённой книги `storagePath` пуст. Доступно в «Теле», «Описании» и «Коде». При ошибке смотрите `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.GetDocumentLocation();
}
```

**Ожидаемый результат:** Читает расположение текущей книги.

<a id="api-canundo"></a>

### `CanUndo()`

**Назначение:** Проверяет доступность отмены.

**Сигнатура и параметры:** `window.external.CanUndo()`.
DISPID **199** · API 1.6.0.

**Возвращаемое значение:** `true`, если отмена доступна.

**Особенности, ограничения и ошибки:** Без книги возвращает `false`. Доступно в «Теле», «Описании» и «Коде». При ошибке смотрите `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.CanUndo();
}
```

**Ожидаемый результат:** Проверяет доступность отмены.

<a id="api-canredo"></a>

### `CanRedo()`

**Назначение:** Проверяет доступность повтора.

**Сигнатура и параметры:** `window.external.CanRedo()`.
DISPID **200** · API 1.6.0.

**Возвращаемое значение:** `true`, если повтор доступен.

**Особенности, ограничения и ошибки:** Без книги возвращает `false`. Доступно в «Теле», «Описании» и «Коде». При ошибке смотрите `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.CanRedo();
}
```

**Ожидаемый результат:** Проверяет доступность повтора.

<a id="api-undo"></a>

### `Undo()`

**Назначение:** Выполняет штатную отмену.

**Сигнатура и параметры:** `window.external.Undo()`.
DISPID **201** · API 1.6.0.

**Возвращаемое значение:** `true`, если операция выполнена.

**Особенности, ограничения и ошибки:** Открытая группа редактирования блокирует команду. При пустой истории возвращает `false`. Доступно в «Теле», «Описании» и «Коде». При ошибке смотрите `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.Undo();
}
```

**Ожидаемый результат:** Выполняет штатную отмену.

<a id="api-redo"></a>

### `Redo()`

**Назначение:** Выполняет штатный повтор.

**Сигнатура и параметры:** `window.external.Redo()`.
DISPID **202** · API 1.6.0.

**Возвращаемое значение:** `true`, если операция выполнена.

**Особенности, ограничения и ошибки:** Открытая группа редактирования блокирует команду. При пустой истории возвращает `false`. Доступно в «Теле», «Описании» и «Коде». При ошибке смотрите `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.Redo();
}
```

**Ожидаемый результат:** Выполняет штатный повтор.

<a id="api-rundocumentscriptex"></a>

### `RunDocumentScriptEx(idOrPath[, optionsJson])`

**Назначение:** Запускает обычный скрипт с параметрами.

**Сигнатура и параметры:** `window.external.RunDocumentScriptEx(idOrPath[, optionsJson])`.
DISPID **203** · API 1.6.0.

**Возвращаемое значение:** JSON с `status`, `durationMs`, `documentChanged` (`null`, если сравнение недоступно), `errors` и `result`. Структурированный результат содержит `schemaVersion: 1`.

Параметр `collectMessages:true` добавляет к результату массив `messages` со строками из `MsgBox` в порядке вызова, включая сообщения до ошибки скрипта. Остальные диалоги доступны. Вложенный вызов задаёт свой режим. Сочетание с `interactive:false` даёт ошибку параметров.

**Особенности, ограничения и ошибки:** Первый аргумент — ID каталога или абсолютный путь к обычному `.js`. `arguments` — объект, `interactive` по умолчанию `true`. Интерактивный вызов доступен контроллеру и его расширенным дочерним скриптам. Для `interactive:false` запускается текущая проверенная ревизия с `batchCompatibility:safe` либо `conditional` при наличии всех объявленных скалярных аргументов с указанными значениями. `interactive`, `unknown` и отсутствие нужных аргументов дают `needs-interaction` до старта. Перехваченный диалог даёт тот же статус после старта. Проверяйте `documentChanged` и сохраняйте книгу только после `ok`. `cancelled` означает отмену, `error` — ошибку скрипта. В режиме «Код» запуск недоступен. Контракт проверки ревизий описан в разделе [пакетной обработки](#document-controller-scripts).

**Пример → результат**

```javascript
function Run() {
    return window.external.RunDocumentScriptEx("D:\\Scripts\\child.js", '{"arguments":{"enabled":true},"interactive":true}');
}
```

**Ожидаемый результат:** Запускает обычный скрипт с параметрами.

<a id="api-isbatchmode"></a>

### `IsBatchMode()`

**Назначение:** Проверяет пакетный контекст запуска.

**Сигнатура и параметры:** `window.external.IsBatchMode()`.
DISPID **204** · API 1.6.0.

**Возвращаемое значение:** `true` внутри контроллера и его вложенных запусков.

**Особенности, ограничения и ошибки:** Доступно во всех режимах.

**Пример → результат**

```javascript
function Run() {
    return window.external.IsBatchMode();
}
```

**Ожидаемый результат:** Проверяет пакетный контекст запуска.

<a id="api-getscriptarguments"></a>

### `GetScriptArguments()`

**Назначение:** Читает аргументы текущего запуска.

**Сигнатура и параметры:** `window.external.GetScriptArguments()`.
DISPID **205** · API 1.6.0.

**Возвращаемое значение:** Переданный JSON-объект или строка `{}`.

**Особенности, ограничения и ошибки:** Вложенный запуск получает собственные аргументы. Для старого режима MSHTML, где нет глобального `JSON`, используйте совместимый JSON-парсер.

**Пример → результат**

```javascript
function Run() {
    return window.external.GetScriptArguments();
}
```

**Ожидаемый результат:** Читает аргументы текущего запуска.

<a id="api-setscriptresult"></a>

### `SetScriptResult(resultJson)`

**Назначение:** Передаёт результат текущего запуска.

**Сигнатура и параметры:** `window.external.SetScriptResult(resultJson)`.
DISPID **206** · API 1.6.0.

**Возвращаемое значение:** `true` при записи результата, `false` вне расширенного запуска.

**Особенности, ограничения и ошибки:** Принимает одно JSON-значение объёмом до 1 Ми символов и вложенностью до 64. Невалидный JSON вызывает ошибку COM.

**Пример → результат**

```javascript
function Run() {
    return window.external.SetScriptResult('{"processed":1}');
}
```

**Ожидаемый результат:** Передаёт результат текущего запуска.

<!-- method-source: Анализ книги и вложений -->

<a id="api-getdocumentstatistics"></a>

### `GetDocumentStatistics([optionsJson])`

**Назначение:** Подсчитывает слова, символы, абзацы, главы, секции, изображения, примечания, комментарии, ссылки и вложения.

**Сигнатура и параметры:** `window.external.GetDocumentStatistics([optionsJson])`.
DISPID **207** · API 1.6.0.

**Возвращаемое значение:** JSON с `schemaVersion:1`. Поле результата — `statistics`.

**Особенности, ограничения и ошибки:** `scope`: `all` по умолчанию, `main`, `notes`, `comments`, `annotation`. Объём вложений берётся по всей книге. Для слов учитываются последовательности букв и цифр. Доступно в «Теле», «Описании» и «Коде». При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.GetDocumentStatistics('{"scope":"main"}');
}
```

**Ожидаемый результат:** Подсчитывает слова, символы, абзацы, главы, секции, изображения, примечания, комментарии, ссылки и вложения.

<a id="api-getbookmetadata"></a>

### `GetBookMetadata()`

**Назначение:** Читает описание книги.

**Сигнатура и параметры:** `window.external.GetBookMetadata()`.
DISPID **208** · API 1.6.0.

**Возвращаемое значение:** JSON с `schemaVersion:1`. Поле результата — `metadata`.

**Особенности, ограничения и ошибки:** `metadata` включает прежние поля `annotation` (текст) и `series` (плоский список). `annotationXml` содержит самостоятельный элемент FB2 `<annotation>` или `null`. `seriesTree` содержит корневые серии с `source` (`title-info` или `publish-info`), `name`, `number`, необязательными `language` (`xml:lang`) и вложенными `children`. Доступно в «Теле», «Описании» и «Коде».

**Пример → результат**

```javascript
function Run() {
    return window.external.GetBookMetadata();
}
```

**Ожидаемый результат:** Читает описание книги.

<a id="api-inspectdocumentfile"></a>

### `InspectDocumentFile(path[, optionsJson])`

**Назначение:** Анализирует FB2/FBD без открытия в редакторе.

**Сигнатура и параметры:** `window.external.InspectDocumentFile(path[, optionsJson])`.
DISPID **209** · API 1.6.0.

**Возвращаемое значение:** JSON с `schemaVersion:1`.

**Особенности, ограничения и ошибки:** Принимает абсолютный путь к FB2, FBD или ZIP/RAR с одной книгой. Ключи `metadata`, `statistics`, `diagnostics` по умолчанию включены, `structure` и `binaries` выключены. JSON содержит `status`, расположение и запрошенные данные. `structure` добавляет оглавление и для FB2 результат проверки схемы. При невалидном XML `status` = `error`. Доступно без книги. При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.InspectDocumentFile("D:\\Books\\book.fb2", '{"structure":true}');
}
```

**Ожидаемый результат:** Анализирует FB2/FBD без открытия в редакторе.

<a id="api-getdocumentoutline"></a>

### `GetDocumentOutline()`

**Назначение:** Возвращает секции в порядке документа.

**Сигнатура и параметры:** `window.external.GetDocumentOutline()`.
DISPID **210** · API 1.6.0.

**Возвращаемое значение:** JSON с `schemaVersion:1`. Поле результата — `sections`.

**Особенности, ограничения и ошибки:** Каждая запись содержит `id`, `title`, `body` и позиционный `path` в XML. Доступно в «Теле», «Описании» и «Коде». При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.GetDocumentOutline();
}
```

**Ожидаемый результат:** Возвращает секции в порядке документа.

<a id="api-getdocumentlinks"></a>

### `GetDocumentLinks()`

**Назначение:** Перечисляет ссылки и ссылки на изображения.

**Сигнатура и параметры:** `window.external.GetDocumentLinks()`.
DISPID **211** · API 1.6.0.

**Возвращаемое значение:** JSON с `schemaVersion:1`. Поле результата — `links`.

**Особенности, ограничения и ошибки:** Каждая запись содержит `href`, `element`, `id`, `path`, `type` и `internal`. Доступно в «Теле», «Описании» и «Коде». При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.GetDocumentLinks();
}
```

**Ожидаемый результат:** Перечисляет ссылки и ссылки на изображения.

<a id="api-findbrokenlinks"></a>

### `FindBrokenLinks()`

**Назначение:** Находит сломанные ссылки.

**Сигнатура и параметры:** `window.external.FindBrokenLinks()`.
DISPID **212** · API 1.6.0.

**Возвращаемое значение:** JSON с `schemaVersion:1`. Поле результата — `issues`. Записи содержат код проверки, значение атрибута, путь и, при наличии, строку и столбец.

**Особенности, ограничения и ошибки:** Проверяются внутренние ссылки, цели примечаний и ссылки на вложения изображений. Доступно в «Теле», «Описании» и «Коде». При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.FindBrokenLinks();
}
```

**Ожидаемый результат:** Находит сломанные ссылки.

<a id="api-findduplicateids"></a>

### `FindDuplicateIds()`

**Назначение:** Находит повторяющиеся ID.

**Сигнатура и параметры:** `window.external.FindDuplicateIds()`.
DISPID **213** · API 1.6.0.

**Возвращаемое значение:** JSON с `schemaVersion:1`. Поле результата — `issues`. Записи содержат код проверки, значение атрибута, путь и, при наличии, строку и столбец.

**Особенности, ограничения и ошибки:** Записи описывают повторные вхождения ID, включая ID вложений. Доступно в «Теле», «Описании» и «Коде». При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.FindDuplicateIds();
}
```

**Ожидаемый результат:** Находит повторяющиеся ID.

<a id="api-findunreferencedbinaries"></a>

### `FindUnreferencedBinaries()`

**Назначение:** Находит вложения без внутренних ссылок.

**Сигнатура и параметры:** `window.external.FindUnreferencedBinaries()`.
DISPID **214** · API 1.6.0.

**Возвращаемое значение:** JSON с `schemaVersion:1`. Поле результата — `issues`. Записи содержат код проверки, значение атрибута, путь и, при наличии, строку и столбец.

**Особенности, ограничения и ошибки:** Проверяются ссылки на изображения в тексте и описании, а также обычные ссылки на ID вложений. Доступно в «Теле», «Описании» и «Коде». При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.FindUnreferencedBinaries();
}
```

**Ожидаемый результат:** Находит вложения без внутренних ссылок.

<a id="api-getnotes"></a>

### `GetNotes([optionsJson])`

**Назначение:** Перечисляет секции примечаний и комментариев.

**Сигнатура и параметры:** `window.external.GetNotes([optionsJson])`.
DISPID **215** · API 1.6.0.

**Возвращаемое значение:** JSON с `schemaVersion:1`. Поле результата — `notes`.

**Особенности, ограничения и ошибки:** `scope` принимает `all` (по умолчанию), `notes` или `comments`. Старые поля `id`, `title`, `body`, `path` сохраняются. Новые поля `type`, `referenceCount` и `unreferenced` есть всегда. `includeText` включает `text`, `includeReferences` — массив `references` с расположением и адресом ссылок. Оба флага по умолчанию `false`. Только однозначные ссылки входят в счётчик. `diagnostics` по всей книге сообщает о пропущенных, неоднозначных или неверных целях ссылок. Доступно в «Теле», «Описании» и «Коде» без изменения книги.

**Пример → результат**

```javascript
function Run() {
    return window.external.GetNotes('{"scope":"comments"}');
}
```

**Ожидаемый результат:** Перечисляет секции примечаний и комментариев.

<a id="api-listbinaries"></a>

### `ListBinaries([optionsJson])`

**Назначение:** Перечисляет вложения.

**Сигнатура и параметры:** `window.external.ListBinaries([optionsJson])`.
DISPID **216** · API 1.6.0.

**Возвращаемое значение:** JSON с `schemaVersion:1`. Поле результата — `binaries`.

**Особенности, ограничения и ошибки:** Каждая запись содержит `id`, `contentType` и размер `size` в байтах. Необязательный логический `imagesOnly` ограничивает список типом `image/*`. Доступно в «Теле» и «Описании». Вложения читаются из Binary Payload Store. При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.ListBinaries('{"imagesOnly":true}');
}
```

**Ожидаемый результат:** Перечисляет вложения.

<a id="api-getbinaryreferences"></a>

### `GetBinaryReferences(id)`

**Назначение:** Показывает места использования вложения.

**Сигнатура и параметры:** `window.external.GetBinaryReferences(id)`.
DISPID **217** · API 1.6.0.

**Возвращаемое значение:** JSON с `schemaVersion:1`. Поле результата — `references`.

**Особенности, ограничения и ошибки:** Записи содержат тег, HTML ID, класс, индекс узла MSHTML и для обложки подраздел описания. `unknown:true` указывает на ссылку вне типовой структуры редактора. Доступно в «Теле» и «Описании». Вложения читаются из Binary Payload Store. При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.GetBinaryReferences("cover.jpg");
}
```

**Ожидаемый результат:** Показывает места использования вложения.

<a id="api-getbinaryhash"></a>

### `GetBinaryHash(id)`

**Назначение:** Вычисляет SHA-256 вложения.

**Сигнатура и параметры:** `window.external.GetBinaryHash(id)`.
DISPID **218** · API 1.6.0.

**Возвращаемое значение:** Строка SHA-256.

**Особенности, ограничения и ошибки:** Передайте точный ID. Результат — 64 шестнадцатеричные цифры в нижнем регистре. Доступно в «Теле» и «Описании». Вложения читаются из Binary Payload Store. При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.GetBinaryHash("cover.jpg");
}
```

**Ожидаемый результат:** Вычисляет SHA-256 вложения.

<a id="api-findduplicatebinaries"></a>

### `FindDuplicateBinaries()`

**Назначение:** Группирует побайтово одинаковые вложения.

**Сигнатура и параметры:** `window.external.FindDuplicateBinaries()`.
DISPID **219** · API 1.6.0.

**Возвращаемое значение:** JSON с `schemaVersion:1`. Поле результата — `groups`.

**Особенности, ограничения и ошибки:** Группы содержат `sha256` и массив `ids`. После совпадения хеша сравниваются исходные байты. Доступно в «Теле» и «Описании». Вложения читаются из Binary Payload Store. При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.FindDuplicateBinaries();
}
```

**Ожидаемый результат:** Группирует побайтово одинаковые вложения.

<a id="api-getcoverimage"></a>

### `GetCoverImage()`

**Назначение:** Перечисляет все назначения обложек.

**Сигнатура и параметры:** `window.external.GetCoverImage()`.
DISPID **220** · API 1.6.0.

**Возвращаемое значение:** JSON с `schemaVersion:1`. Поле результата — `covers`.

**Особенности, ограничения и ошибки:** Возвращает порядок выбора, ID вложения и `source` (`title-info` или `src-title-info`). Доступно в «Теле» и «Описании». Вложения читаются из Binary Payload Store. При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.GetCoverImage();
}
```

**Ожидаемый результат:** Перечисляет все назначения обложек.

<!-- method-source: Поиск, изменение структуры, конвертация и диалоги -->

<a id="api-findtext"></a>

### `FindText(pattern[, optionsJson])`

**Назначение:** Выбирает ближайшее совпадение.

**Сигнатура и параметры:** `window.external.FindText(pattern[, optionsJson])`.
DISPID **221** · API 1.6.0.

**Возвращаемое значение:** JSON с `schemaVersion:1`.

**Особенности, ограничения и ошибки:** Режим «Тело». Ключи `regex`, `caseSensitive` и `wholeWord` по умолчанию равны `false`. Синтаксис регулярных выражений — PCRE2 редактора. `scope`: `document` (по умолчанию), `section`, `selection`. `direction`: `forward` (по умолчанию) или `backward`. `maxResults` от 1 до 10000. Отсчёт от края выделения. Ответ `matches` содержит до одной записи с `start`, `length` и `text`. Смещения в UTF-16. При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.FindText("слово", '{"wholeWord":true}');
}
```

**Ожидаемый результат:** Выбирает ближайшее совпадение.

<a id="api-findalltext"></a>

### `FindAllText(pattern[, optionsJson])`

**Назначение:** Возвращает найденные совпадения.

**Сигнатура и параметры:** `window.external.FindAllText(pattern[, optionsJson])`.
DISPID **222** · API 1.6.0.

**Возвращаемое значение:** JSON с `schemaVersion:1`.

**Особенности, ограничения и ошибки:** Режим «Тело». Ключи `regex`, `caseSensitive` и `wholeWord` по умолчанию равны `false`. Синтаксис регулярных выражений — PCRE2 редактора. `scope`: `document` (по умолчанию), `section`, `selection`. `direction`: `forward` (по умолчанию) или `backward`. `maxResults` от 1 до 10000. `count` содержит полный счётчик. `matches` по умолчанию ограничен 1000 записями. Выделение сохраняется. При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.FindAllText("[А-Я]+", '{"regex":true,"maxResults":25}');
}
```

**Ожидаемый результат:** Возвращает найденные совпадения.

<a id="api-replacetext"></a>

### `ReplaceText(pattern, replacement[, optionsJson])`

**Назначение:** Заменяет ближайшее совпадение.

**Сигнатура и параметры:** `window.external.ReplaceText(pattern, replacement[, optionsJson])`.
DISPID **223** · API 1.6.0.

**Возвращаемое значение:** JSON с `schemaVersion:1`.

**Особенности, ограничения и ошибки:** Режим «Тело». Доступны `regex` (PCRE2), `caseSensitive`, `wholeWord`, `scope` (`document`, `section`, `selection`), `direction` (`forward`, `backward`) и `maxResults` (1–10000). `dryRun:true` проверяет тот же набор совпадений, что рабочий вызов. `count` — объём поиска, `matched` — совпадения, выбранные для замены, `replaceable` и `skipped` — результат проверки выбранных совпадений. `canApply` относится ко всей выбранной операции. `diagnostics` различает границы абзацев, ошибки regex и групп, недоступное форматирование, пустую замену нулевой длины и ограничение `maxResults`. Предпросмотр сохраняет выделение, документ и историю. Рабочий вызов при ошибке предварительной проверки отклоняется целиком. Изменения образуют одну операцию Undo.

**Пример → результат**

```javascript
function Run() {
    return window.external.ReplaceText("старое", "новое", '{"dryRun":true}');
}
```

**Ожидаемый результат:** Оценивает замену ближайшего совпадения и возвращает JSON с результатом предварительной проверки. Книга остаётся без изменений.

<a id="api-replacealltext"></a>

### `ReplaceAllText(pattern, replacement[, optionsJson])`

**Назначение:** Заменяет все совпадения в области.

**Сигнатура и параметры:** `window.external.ReplaceAllText(pattern, replacement[, optionsJson])`.
DISPID **224** · API 1.6.0.

**Возвращаемое значение:** JSON с `schemaVersion:1`.

**Особенности, ограничения и ошибки:** Режим «Тело». Доступны `regex` (PCRE2), `caseSensitive`, `wholeWord`, `scope` (`document`, `section`, `selection`), `direction` (`forward`, `backward`) и `maxResults` (1–10000). `dryRun:true` проверяет тот же набор совпадений, что рабочий вызов. `count` — объём поиска, `matched` — совпадения, выбранные для замены, `replaceable` и `skipped` — результат проверки выбранных совпадений. `canApply` относится ко всей выбранной операции. `diagnostics` различает границы абзацев, ошибки regex и групп, недоступное форматирование, пустую замену нулевой длины и ограничение `maxResults`. Предпросмотр сохраняет выделение, документ и историю. Рабочий вызов при ошибке предварительной проверки отклоняется целиком. Изменения образуют одну операцию Undo.

**Пример → результат**

```javascript
function Run() {
    return window.external.ReplaceAllText("старое", "новое", '{"dryRun":true}');
}
```

**Ожидаемый результат:** Возвращает число совпадений, оценку возможности замены и диагностику. При `dryRun:true` книга не меняется.

<a id="api-countmatches"></a>

### `CountMatches(pattern[, optionsJson])`

**Назначение:** Подсчитывает совпадения.

**Сигнатура и параметры:** `window.external.CountMatches(pattern[, optionsJson])`.
DISPID **225** · API 1.6.0.

**Возвращаемое значение:** JSON с `schemaVersion:1`.

**Особенности, ограничения и ошибки:** Режим «Тело». Ключи `regex`, `caseSensitive` и `wholeWord` по умолчанию равны `false`. Синтаксис регулярных выражений — PCRE2 редактора. `scope`: `document` (по умолчанию), `section`, `selection`. `direction`: `forward` (по умолчанию) или `backward`. `maxResults` от 1 до 10000. Полный счётчик `count`; выделение сохраняется. При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.CountMatches("слово");
}
```

**Ожидаемый результат:** Подсчитывает совпадения.

<a id="api-gotoelement"></a>

### `GoToElement(id)`

**Назначение:** Переходит к элементу по FB2 ID.

**Сигнатура и параметры:** `window.external.GoToElement(id)`.
DISPID **226** · API 1.6.0.

**Возвращаемое значение:** `true` после выполнения.

**Особенности, ограничения и ошибки:** Режим «Тело». Передайте ID без начального `#`. При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.GoToElement("chapter1");
}
```

**Ожидаемый результат:** Переходит к элементу по FB2 ID.

<a id="api-gotosourceposition"></a>

### `GoToSourcePosition(line, column)`

**Назначение:** Ставит каретку в позицию XML.

**Сигнатура и параметры:** `window.external.GoToSourcePosition(line, column)`.
DISPID **227** · API 1.6.0.

**Возвращаемое значение:** `true` после выполнения.

**Особенности, ограничения и ошибки:** Режим «Код». Строка и столбец нумеруются с единицы. При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.GoToSourcePosition(2, 1);
}
```

**Ожидаемый результат:** Ставит каретку в позицию XML.

<a id="api-selectelement"></a>

### `SelectElement(element)`

**Назначение:** Выделяет текст элемента.

**Сигнатура и параметры:** `window.external.SelectElement(element)`.
DISPID **228** · API 1.6.0.

**Возвращаемое значение:** `true` после выполнения.

**Особенности, ограничения и ошибки:** Передайте элемент текущего DOM в «Теле» или «Описании». При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.SelectElement(window.document.getElementById("chapter1"));
}
```

**Ожидаемый результат:** Выделяет текст элемента.

<a id="api-setbookmetadata"></a>

### `SetBookMetadata(metadataJson)`

**Назначение:** Обновляет переданные поля описания.

**Сигнатура и параметры:** `window.external.SetBookMetadata(metadataJson)`.
DISPID **229** · API 1.6.0.

**Возвращаемое значение:** `true` после выполнения.

**Особенности, ограничения и ошибки:** Схема соответствует `GetBookMetadata().metadata`. `annotationXml` имеет приоритет над `annotation`, а `seriesTree` — над `series`. Укажите только `annotation` для записи обычного текста с переносами строк. `null` удаляет необязательные скалярные поля и аннотацию. Дерево и плоский список серий заменяют обе области серий, включая `publish-info`. При частичном обновлении остальные поля сохраняются. Обратная запись исходных данных сохраняет dirty-state и историю. Фактическое изменение валидируется как FB2 и создаёт одну операцию Undo. Доступно в «Теле», «Описании» и «Коде».

**Пример → результат**

```javascript
function Run() {
    return window.external.SetBookMetadata('{"title":"Новое название","keywords":"история"}');
}
```

**Ожидаемый результат:** Обновляет переданные поля описания.

<a id="api-renameelementid"></a>

### `RenameElementId(oldId, newId)`

**Назначение:** Переименовывает уникальный ID с обновлением внутренних ссылок.

**Сигнатура и параметры:** `window.external.RenameElementId(oldId, newId)`.
DISPID **230** · API 1.6.0.

**Возвращаемое значение:** `true` после выполнения.

**Особенности, ограничения и ошибки:** Для вложений используйте `RenameBinary`. Новый ID должен быть допустимым XML NCName и свободным. Доступно в «Теле», «Описании» и «Коде». Перед применением XML проверяется штатным валидатором. Изменение добавляется одной операцией Undo. При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.RenameElementId("chapter1", "chapter2");
}
```

**Ожидаемый результат:** Переименовывает уникальный ID с обновлением внутренних ссылок.

<a id="api-generateuniqueelementid"></a>

### `GenerateUniqueElementId(prefix)`

**Назначение:** Подбирает свободный XML ID.

**Сигнатура и параметры:** `window.external.GenerateUniqueElementId(prefix)`.
DISPID **231** · API 1.6.0.

**Возвращаемое значение:** Строка с подобранным ID.

**Особенности, ограничения и ошибки:** Учитывает ID элементов и вложений. ID возвращается без резервирования. Доступно в «Теле», «Описании» и «Коде». При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.GenerateUniqueElementId("chapter");
}
```

**Ожидаемый результат:** Подбирает свободный XML ID.

<a id="api-renumbernotes"></a>

### `RenumberNotes([optionsJson])`

**Назначение:** Перенумеровывает числовые подписи сносок или комментариев.

**Сигнатура и параметры:** `window.external.RenumberNotes([optionsJson])`.
DISPID **232** · API 1.6.0.

**Возвращаемое значение:** JSON с `schemaVersion:1`.

**Особенности, ограничения и ошибки:** `scope`: `notes` (по умолчанию) или `comments`. `dryRun:true` даёт счётчики без применения. ID и цели сохраняются. Нечисловые или неразрешимые подписи отклоняются. Доступно в «Теле», «Описании» и «Коде». Перед применением XML проверяется штатным валидатором. Изменение добавляется одной операцией Undo. При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.RenumberNotes('{"scope":"notes","dryRun":true}');
}
```

**Ожидаемый результат:** Возвращает счётчики предполагаемой перенумерации сносок. При `dryRun:true` подписи и ссылки не меняются.

<a id="api-getimportformats"></a>

### `GetImportFormats()`

**Назначение:** Перечисляет форматы импорта текущей сборки.

**Сигнатура и параметры:** `window.external.GetImportFormats()`.
DISPID **233** · API 1.6.0.

**Возвращаемое значение:** JSON с `schemaVersion:1`.

**Особенности, ограничения и ошибки:** Массив `formats` содержит расширения без точки. Доступно в любом режиме и без книги. При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.GetImportFormats();
}
```

**Ожидаемый результат:** Перечисляет форматы импорта текущей сборки.

<a id="api-getexportformats"></a>

### `GetExportFormats()`

**Назначение:** Перечисляет форматы экспорта текущей сборки.

**Сигнатура и параметры:** `window.external.GetExportFormats()`.
DISPID **234** · API 1.6.0.

**Возвращаемое значение:** JSON с `schemaVersion:1`.

**Особенности, ограничения и ошибки:** Массив `formats` содержит расширения без точки. FB3 и EPUB зависят от пакетных конвертеров и ресурсов установленной сборки. При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.GetExportFormats();
}
```

**Ожидаемый результат:** Перечисляет форматы экспорта текущей сборки.

<a id="api-importdocument"></a>

### `ImportDocument(path[, optionsJson])`

**Назначение:** Импортирует книгу и открывает её в редакторе.

**Сигнатура и параметры:** `window.external.ImportDocument(path[, optionsJson])`.
DISPID **235** · API 1.6.0.

**Возвращаемое значение:** `true` после выполнения.

**Особенности, ограничения и ошибки:** Из `.batch.js` передайте абсолютный путь и `mode`: `abort` (по умолчанию), `discard`, `save` или `prompt`. `epubProfile`: `full`, `text` или `minimal`. Для FB2, FBD и архивов действует `OpenDocument`. Преобразованная книга предлагает «Сохранить как». При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.ImportDocument("D:\\Books\\book.epub", '{"mode":"abort","epubProfile":"full"}');
}
```

**Ожидаемый результат:** Импортирует книгу и открывает её в редакторе.

<a id="api-exportdocument"></a>

### `ExportDocument(path[, optionsJson])`

**Назначение:** Экспортирует снимок текущей книги.

**Сигнатура и параметры:** `window.external.ExportDocument(path[, optionsJson])`.
DISPID **236** · API 1.6.0.

**Возвращаемое значение:** `true` после выполнения.

**Особенности, ограничения и ошибки:** Абсолютный путь с расширением формата. `overwrite` по умолчанию `false`. `epubVersion`: строка `2` или `3`. Доступно и в «Коде» для валидного XML. При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.ExportDocument("D:\\Output\\book.epub", '{"epubVersion":"3"}');
}
```

**Ожидаемый результат:** Экспортирует снимок текущей книги.

<a id="api-convertfile"></a>

### `ConvertFile(source, destination[, optionsJson])`

**Назначение:** Преобразует файл без открытия книги.

**Сигнатура и параметры:** `window.external.ConvertFile(source, destination[, optionsJson])`.
DISPID **237** · API 1.6.0.

**Возвращаемое значение:** `true` после выполнения.

**Особенности, ограничения и ошибки:** Абсолютные исходный и целевой пути. Поддерживаются FB2↔FB3 и FB2↔EPUB, а также переход между FB3 и EPUB через FB2. Ключи `overwrite`, `epubVersion`, `epubProfile` как у импорта и экспорта. Доступно без книги. При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.ConvertFile("D:\\Books\\book.fb3", "D:\\Output\\book.fb2");
}
```

**Ожидаемый результат:** Преобразует файл без открытия книги.

<a id="api-normalizedocumentstructure"></a>

### `NormalizeDocumentStructure([optionsJson])`

**Назначение:** Проверяет или удаляет пустые секции.

**Сигнатура и параметры:** `window.external.NormalizeDocumentStructure([optionsJson])`.
DISPID **238** · API 1.6.0.

**Возвращаемое значение:** JSON с `schemaVersion:1`.

**Особенности, ограничения и ошибки:** `removeEmptySections` по умолчанию `true`. Удаляются только секции без атрибутов, содержимого и комментариев, когда у родителя остаётся непустая секция. `dryRun:true` возвращает `emptySections` без изменений. Доступно в «Теле», «Описании» и «Коде». Перед применением XML проверяется штатным валидатором. Изменение добавляется одной операцией Undo. При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.NormalizeDocumentStructure('{"dryRun":true}');
}
```

**Ожидаемый результат:** Проверяет или удаляет пустые секции.

<a id="api-mergesections"></a>

### `MergeSections(first, second)`

**Назначение:** Объединяет смежные секции одного родителя.

**Сигнатура и параметры:** `window.external.MergeSections(first, second)`.
DISPID **239** · API 1.6.0.

**Возвращаемое значение:** `true` после выполнения.

**Особенности, ограничения и ошибки:** В «Коде» передавайте только уникальные ID обеих секций в виде строк. В «Теле» и «Описании» можно также передавать элементы секций MSHTML из текущей книги с ID. У второй секции может быть только атрибут ID, без заголовка, эпиграфа или аннотации. Ссылки второй секции переводятся на первую. Если объединённое содержимое не соответствует FB2, операция отклоняется. Перед применением XML проверяется штатным валидатором. Изменение добавляется одной операцией Undo. При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.MergeSections("chapter1", "chapter2");
}
```

**Ожидаемый результат:** Объединяет смежные секции одного родителя.

<a id="api-renamebinary"></a>

### `RenameBinary(oldId, newId)`

**Назначение:** Меняет ID вложения и связанные ссылки.

**Сигнатура и параметры:** `window.external.RenameBinary(oldId, newId)`.
DISPID **240** · API 1.6.0.

**Возвращаемое значение:** `true` после выполнения.

**Особенности, ограничения и ошибки:** Режимы «Тело» и «Описание». Новый ID должен быть свободным NCName. Исходные байты остаются у того же объекта хранилища. Одна операция Undo. При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.RenameBinary("old.jpg", "new.jpg");
}
```

**Ожидаемый результат:** Меняет ID вложения и связанные ссылки.

<a id="api-setcoverimage"></a>

### `SetCoverImage(id)`

**Назначение:** Добавляет назначение обложки по ID изображения.

**Сигнатура и параметры:** `window.external.SetCoverImage(id)`.
DISPID **241** · API 1.6.0.

**Возвращаемое значение:** `true` после выполнения.

**Особенности, ограничения и ошибки:** Назначение добавляется в `title-info`. Существующие назначения сохраняются. Доступно в «Теле» и «Описании». Одна операция Undo. При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.SetCoverImage("cover.jpg");
}
```

**Ожидаемый результат:** Добавляет назначение обложки по ID изображения.

<a id="api-removecoverimage"></a>

### `RemoveCoverImage([id])`

**Назначение:** Удаляет назначения обложек.

**Сигнатура и параметры:** `window.external.RemoveCoverImage([id])`.
DISPID **242** · API 1.6.0.

**Возвращаемое значение:** `true` после выполнения.

**Особенности, ограничения и ошибки:** Без ID очищает назначения из обоих подразделов. Вложения сохраняются. Доступно в «Теле» и «Описании». Одна операция Undo. При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.RemoveCoverImage("cover.jpg");
}
```

**Ожидаемый результат:** Удаляет назначения обложек.

<a id="api-showform"></a>

### `ShowForm(optionsJson)`

**Назначение:** Показывает форму параметров и возвращает заполненные значения.

**Сигнатура и параметры:** `window.external.ShowForm(optionsJson)`.
DISPID **243** · API 1.6.0.

**Возвращаемое значение:** JSON с `schemaVersion:1`.

**Особенности, ограничения и ошибки:** JSON с `title` и массивом `fields`. Виды `text`, `number`, `multiline`, `checkbox`, `radio`, `select`, `multiselect`, `file`, `folder`, `group`, `label`. Поле имеет `id`, `label`, `type`, необязательные `default` и `required`; выбор использует `items`, а число — `min`/`max`. `group` и `label` требуют только вид и подпись. Ответ `status:ok` содержит `values`; при отмене `status:cancelled`. Доступно во всех режимах и без книги. Требуется интерактивный сеанс. При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.ShowForm('{"title":"Параметры","fields":[{"id":"suffix","label":"Суффикс","type":"text","default":"_DONE","required":true}]}');
}
```

**Ожидаемый результат:** Показывает форму параметров и возвращает заполненные значения.

<a id="api-showtable"></a>

### `ShowTable(optionsJson)`

**Назначение:** Показывает сортируемый табличный отчёт.

**Сигнатура и параметры:** `window.external.ShowTable(optionsJson)`.
DISPID **244** · API 1.6.0.

**Возвращаемое значение:** JSON с `schemaVersion:1`.

**Особенности, ограничения и ошибки:** JSON с `title`, названиями `columns` и массивом строк `rows`. Выделение копируется в TSV, полная таблица сохраняется в CSV или TSV. `selectedRows` — исходные индексы с нуля. Доступно во всех режимах и без книги. Требуется интерактивный сеанс. При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.ShowTable('{"title":"Отчёт","columns":["Файл","Ошибок"],"rows":[["book.fb2",0]]}');
}
```

**Ожидаемый результат:** Показывает сортируемый табличный отчёт.

<a id="api-showtextreport"></a>

### `ShowTextReport(title, text)`

**Назначение:** Показывает текстовый отчёт с поиском.

**Сигнатура и параметры:** `window.external.ShowTextReport(title, text)`.
DISPID **245** · API 1.6.0.

**Возвращаемое значение:** JSON с `schemaVersion:1`.

**Особенности, ограничения и ошибки:** Поддерживает поиск без учёта регистра, копирование и сохранение в UTF-8. До 512 Ки символов. Доступно во всех режимах и без книги. Требуется интерактивный сеанс. При ошибке читайте `GetLastScriptingError()`.

**Пример → результат**

```javascript
function Run() {
    return window.external.ShowTextReport("Отчёт", "Проверено 10 книг");
}
```

**Ожидаемый результат:** Показывает текстовый отчёт с поиском.

<a id="api-showpreview"></a>

### `ShowPreview(before, after[, optionsJson])`

**Назначение:** Показывает построчное представление изменений.

**Сигнатура и параметры:** `window.external.ShowPreview(before, after[, optionsJson])`.
DISPID **246** · API 1.6.0.

**Возвращаемое значение:** JSON с `schemaVersion:1`.

**Особенности, ограничения и ошибки:** Сравнивает строки, отмечает добавления и удаления цветом и знаками `+` и `−`. Параметры `title` и `collapseUnchanged` задают заголовок и начальное состояние сворачивания. Отчёт можно копировать и сохранять в TXT. Результат закрытия содержит `added`, `removed`, `unchanged`, `simplified` и `truncated`. Лимит каждого текста — 262 144 кодовых единицы UTF‑16. При превышении лимита вычислений показывается помеченное упрощённое сравнение. Полный текст отчёта ограничен 921 600 кодовыми единицами для строк сравнения. Усечение помечается в отчёте. Доступно в интерактивном сеансе, книга остаётся без изменений.

**Пример → результат**

```javascript
function Run() {
    return window.external.ShowPreview("Строка 1", "Обновлённая строка 1");
}
```

**Ожидаемый результат:** Показывает построчное представление изменений.

<a id="api-selectfile"></a>

### `SelectFile([title[, initialFolder[, filter]]])`

**Назначение:** Выбирает существующий файл.

**Сигнатура и параметры:** `window.external.SelectFile([title[, initialFolder[, filter]]])`. Все параметры строковые и необязательные.
DISPID **247** · API 1.6.0.

**Возвращаемое значение:** Полный путь либо пустая строка при отмене.

**Особенности, ограничения и ошибки:** Фильтр состоит из пар `название|маска`. Начальная папка должна существовать. Чтобы пропустить промежуточный аргумент, передайте пустую строку.

**Пример → результат**

```javascript
function Run() {
    return window.external.SelectFile("Выберите книгу", "", "Книги FB2|*.fb2");
}
```

**Ожидаемый результат:** Путь к выбранной книге.

<a id="api-selectfiles"></a>

### `SelectFiles([title[, initialFolder[, filter]]])`

**Назначение:** Выбирает несколько существующих файлов.

**Сигнатура и параметры:** `window.external.SelectFiles([title[, initialFolder[, filter]]])`. Аргументы совпадают с [SelectFile](#api-selectfile).
DISPID **248** · API 1.6.0.

**Возвращаемое значение:** COM-массив строк, пустой при отмене. В JScript используйте `new VBArray(value).toArray()`.

**Особенности, ограничения и ошибки:** Диалог возвращает полные пути и оставляет текущую книгу открытой.

**Пример → результат**

```javascript
function Run() {
    return new VBArray(window.external.SelectFiles("Выберите книги", "", "Книги FB2|*.fb2")).toArray();
}
```

**Ожидаемый результат:** Массив путей к выбранным книгам.

<a id="api-closedocument"></a>

### `CloseDocument()`

**Назначение:** Заменяет текущую книгу чистой безымянной книгой.

**Сигнатура и параметры:** `window.external.CloseDocument()`.
DISPID **249** · API 1.6.0.

**Возвращаемое значение:** Отсутствует. При отказе возникает исключение.

**Особенности, ограничения и ошибки:** Метод требует управляющий скрипт. При несохранённых изменениях переход отклоняется. После успешного перехода скрипт продолжает выполнение.

**Пример → результат**

```javascript
function Run() {
    window.external.CloseDocument();
}
```

**Ожидаемый результат:** Открыта чистая безымянная книга.

<!-- method-source: Сохранение и сериализация API 1.5.0 -->

Методы `SaveCurrentDocument`, `SaveCurrentDocumentAs`, `SaveDocumentCopy`, `SerializeCurrentDocument` и `SaveSerializedDocumentCopy` требуют контекст выполняющегося скрипта и открытый документ.
Пакеты `BeginDocumentUpdate`, открытые Undo-группы и повторный вход в сохранение
запрещены. Методы не открывают диалогов: выбор имени выполняется отдельным
`SelectSaveFile()`. Ошибка передаётся COM HRESULT и остаётся доступной через
`GetLastScriptingError()`; успешный вызов не очищает предыдущую ошибку.

| Операция | Текущий путь и savepoint | Undo/Redo | Изменённый Source |
|---|---|---|---|
| Save / Save As | Обновляются после успешной записи | Сохраняются | Отказ до записи; сначала примените Source штатным переключением |
| Copy / файловый экспорт | Сохраняются без изменений | Сохраняются | Читается актуальный Scintilla, без применения к Body |
| Сериализация в строку | Сохраняются без изменений | Сохраняются | Читается актуальный Scintilla |

Снимок использует штатный сериализатор FBE и MSXML6/SAX, включая проверку таблиц,
FBD и бинарных данных. Невалидный Source отклоняется; старый Body вместо него
не подставляется. Снимок не нормализует живой DOM, не меняет выделение, вид,
кодировку и контрольные точки восстановления. Копия не обновляет MRU и рабочий
каталог. Запись готовится во временном файле целевого каталога, проверяется по
объёму и сбрасывается на диск перед созданием или заменой назначения.

`overwrite=false` запрещает замену, в том числе при конкурентном создании файла.
После безопасного отказа, включая конфликт имени при `overwrite:false`,
временный `fbs` удаляется. При неоднозначной ошибке замены, в частности 1176/1177,
завершённый временный результат сохраняется для восстановления: Win32 `ReplaceFileW` не гарантирует полный откат всех отказных
состояний. Не считайте исключение подтверждением, что файл гарантированно не
затронут, если система сообщила частичный результат замены.

Пути должны быть абсолютными, без встроенного NUL или альтернативного потока,
с расширением `.fb2`/`.fbd`. На этом этапе действует ограничение обычных Win32
путей `MAX_PATH`. ZIP/RAR не являются допустимым назначением копии.
Совпадение с исходным файлом/контейнером проверяется также по идентичности файла
Windows, включая hard link и пути через junction. Независимая копия исходного
файла запрещена даже с `overwrite=true`.

<a id="api-savecurrentdocument"></a>

### `SaveCurrentDocument()`

**Назначение:** Сохраняет открытую именованную книгу по текущему пути.

**Сигнатура и параметры:** `window.external.SaveCurrentDocument()`.

DISPID **164** · API 1.5.0.

Параметров нет.

**Возвращаемое значение:** `true` после успешной записи; ошибки передаются через COM.

**Особенности, ограничения и ошибки:** Сохраняет уже именованную книгу через `DocumentSaveController`. Для новой книги
нужен Save As (`save-as-required`). Проверяет доступность и fingerprint файла;
внешние изменения дают ошибку `document-modified-externally`. Для ZIP используется
штатное обновление выбранной записи, сохраняются остальные записи, путь,
occurrence и новый fingerprint. Обратная запись RAR не поддерживается
(`save-not-supported`); используйте Save As в обычный файл.

См. также · [`SaveDocument()`](#api-savedocument), [`SaveCurrentDocumentAs()`](#api-savecurrentdocumentas), [`SaveDocumentCopy()`](#api-savedocumentcopy).

**Пример → результат**

```javascript
function Run() {
    try { window.external.SaveCurrentDocument(); }
    catch (e) { window.external.MsgBox(window.external.GetLastScriptingError()); }
}
```

**Ожидаемый результат:** Валидная именованная книга сохраняется, dirty-state сбрасывается, история Undo/Redo остаётся. При отказе показана диагностика.

<a id="api-savecurrentdocumentas"></a>

### `SaveCurrentDocumentAs(path, overwrite)`

**Назначение:** Сохраняет книгу в обычный FB2/FBD и делает новый путь текущим.

**Сигнатура и параметры:** `window.external.SaveCurrentDocumentAs(path, overwrite)`.

DISPID **165** · API 1.5.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `path` | Да | Строка пути к файлу; требования к абсолютности и существованию приведены ниже. |
| `overwrite` | Да | Логическое значение: явное разрешение перезаписи. `false` запрещает замену существующего файла. |

**Возвращаемое значение:** `true` после успешной записи и обновления состояния документа.

**Особенности, ограничения и ошибки:** Для COM требуются `BSTR` и `VT_BOOL`; число `1` вместо `true` не принимается. После записи обычного FB2/FBD новый файл становится текущим: обновляются путь,
тип, session, fingerprint, savepoint, MRU, заголовок и статус. Save As из ZIP/RAR
сохраняет исходный архив. Формат определяется расширением и проверяется до записи
без удаления элементов. Для совпадающего с текущим файла действуют проверки Save;
при `overwrite=false` существующее назначение отклоняется.

См. также · [`SaveDocumentAs()`](#api-savedocumentas), [`SaveCurrentDocument()`](#api-savecurrentdocument), [`SaveDocumentCopy()`](#api-savedocumentcopy).

**Пример → результат**

```javascript
function Run() {
    window.external.SaveCurrentDocumentAs("D:\\Books\\Новое имя.fb2", false);
}
```

**Ожидаемый результат:** При существующем каталоге `D:\Books` и новом имени создаётся файл «Новое имя.fb2»; он становится текущим. Существующий файл не заменяется.

<a id="api-savedocumentcopy"></a>

### `SaveDocumentCopy(path[, overwrite])`

**Назначение:** Создаёт независимую копию актуальной книги без изменения открытого документа.

**Сигнатура и параметры:** `window.external.SaveDocumentCopy(path[, overwrite])`.

DISPID **166** · API 1.5.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `path` | Да | Строка пути к файлу; требования к абсолютности и существованию приведены ниже. |
| `overwrite` | Нет | Логическое значение. По умолчанию `false`. Замену разрешает только `true`. |

**Возвращаемое значение:** `true` после успешной записи; не означает сброс dirty-state открытой книги.

**Особенности, ограничения и ошибки:** Для COM требуются `BSTR` и `VT_BOOL`; число `1` вместо `true` не принимается. Сохраняет актуальную независимую копию в текущем типе FB2/FBD и кодировке.
Расширение должно совпадать с типом; скрытого преобразования нет. Исходная книга,
её имя, dirty-state, Undo/Redo и восстановление не меняются. Значение `true`
не означает, что открытая книга стала сохранённой.

См. также · [`SaveDocument()`](#api-savedocument), [`SaveDocumentAs()`](#api-savedocumentas), [`SaveSerializedDocumentCopy()`](#api-saveserializeddocumentcopy).

**Пример → результат**

```javascript
function Run() {
    window.external.SaveDocumentCopy("D:\\Books\\Копия.fb2");
}
```

**Ожидаемый результат:** Для открытого FB2 и нового имени создаётся «Копия.fb2». Текущий путь, изменения, выделение и Undo/Redo сохраняются.

<a id="api-serializecurrentdocument"></a>

### `SerializeCurrentDocument()`

**Назначение:** Получает полный актуальный XML книги без сохранения файла.

**Сигнатура и параметры:** `window.external.SerializeCurrentDocument()`.

DISPID **167** · API 1.5.0.

Параметров нет.

**Возвращаемое значение:** Полный XML `BSTR`; при превышении лимита — COM-ошибка без обрезания.

**Особенности, ограничения и ошибки:** XML включает декларацию, description,
всеми body, пространствами имён, ссылками и binary.

Лимит результата — **8 МиБ UTF-16**, то есть 4 194 304 кодовых единицы.
Превышение даёт COM-ошибку `message-too-long`, XML не обрезается.
**Для крупных книг используйте файловый `SaveSerializedDocumentCopy()`**: его
результат не передаёт XML в JScript и не ограничен строковым лимитом. Внутренняя
память Win32 всё равно ограничена; ошибки выделения памяти отклоняют операцию.
Файловый буфер ограничен 512 МиБ; это отдельный предел защиты памяти процесса.

См. также · [`GetXML()`](#api-getxml), [`GetSourceText()`](#api-getsourcetext), [`SaveSerializedDocumentCopy()`](#api-saveserializeddocumentcopy).

**Пример → результат**

```javascript
function Run() {
    var xml = window.external.SerializeCurrentDocument();
    window.external.MsgBox("Символов XML: " + xml.length);
}
```

**Ожидаемый результат:** Окно показывает число символов полного XML. Файл не создаётся, открытая книга и история не меняются.

<a id="api-saveserializeddocumentcopy"></a>

### `SaveSerializedDocumentCopy(path, optionsJson)`

**Назначение:** Экспортирует актуальную книгу с явно выбранными форматом и кодировкой.

**Сигнатура и параметры:** `window.external.SaveSerializedDocumentCopy(path, optionsJson)`.

DISPID **168** · API 1.5.0.

| Параметр | Обязателен | Тип и назначение |
|---|---|---|
| `path` | Да | Строка пути к файлу; требования к абсолютности и существованию приведены ниже. |
| `optionsJson` | Да | Строка JSON с параметрами операции; поля, значения по умолчанию и ограничения описаны ниже. |

**Возвращаемое значение:** `true` после успешной записи независимой копии.

**Особенности, ограничения и ошибки:** Оба параметра строго строковые (`BSTR`).

| Ключ JSON | Допустимые значения | По умолчанию |
|---|---|---|
| `format` | `current`, `fb2`, `fbd` | `current` |
| `encoding` | `current`, `utf-8` | `current` |
| `overwrite` | JSON boolean | `false` |

Пустой объект допустим. Неизвестные/повторяющиеся ключи, другие значения и неверные
типы отклоняются. Формат должен соответствовать расширению. Используются
существующие структурные правила FBD: совместимый экспорт FB2→FBD сохраняет body,
а не удаляет их; описание FBD без обязательного для FB2 body нельзя экспортировать
в FB2 посредством выдуманного содержимого. Кодировка исходной книги не меняется.

В Source `encoding:"current"` использует актуальную кодировку XML-декларации
редактируемого текста; без декларации применяется кодировка открытой книги.
Невалидная декларация или неподдерживаемая MSXML кодировка отклоняется до записи
файла. `SerializeCurrentDocument()` отражает ту же текущую декларацию в `BSTR`;
сам `BSTR` остаётся строкой UTF-16. `encoding:"utf-8"` явно устанавливает декларацию
UTF-8 и записывает байты UTF-8. Эти операции не применяют Source к документу и не
меняют его кодировку, текст, выделение, dirty-state или Undo/Redo.

**Пример → результат**

```javascript
function Run() {
    window.external.SaveSerializedDocumentCopy(
        "D:\\Books\\Экспорт.fb2",
        '{"format":"fb2","encoding":"utf-8","overwrite":false}'
    );
}
```

**Ожидаемый результат:** При существующем каталоге `D:\Books` и совместимом FB2 создаётся новый «Экспорт.fb2» в UTF-8; исходная книга и её кодировка не меняются.

<a id="сложные-скрипты-сочетание-методов-api"></a>
<a id="practical-api-examples"></a>

## Практические примеры использования API

Этот раздел показывает, как сочетать методы API для разработки инструментов редактора. Старые примеры ниже сохраняйте как `.js`: они работают в контексте открытой книги. Управляющие скрипты (.batch.js) могут открывать, обрабатывать и закрывать разные книги, вызывать другие скрипты и вести общий отчёт. См. также [Примеры управляющих скриптов (.batch.js)](#batch-script-examples). Скрипты написаны для **Microsoft JScript**, без `let`, стрелочных функций и `async/await`. Запускайте их по одному. Примеры, меняющие книгу, сначала проверьте на тестовом FB2; сохранение книги на диск не производится автоматически.

> **Чтение JSON.** Несколько новых методов возвращают JSON **строкой**. Там, где результат нужно разобрать, используется `JSON.parse`, если он доступен. Резервный `eval` применяется **только к JSON, непосредственно возвращённому `window.external` в том же вызове**, а не к FB2/XML, внешним файлам или произвольному пользовательскому тексту. Для распространяемого скрипта предпочтительнее включить отдельный проверенный JSON-парсер, не требующий `eval`.

<a id="complex-report"></a>
### Сценарий А. Аудит текущей книги: проверка XML и отчёт без изменения документа

**Задача:** одной командой получить сведения об открытой книге, проверить её валидность и сохранить текстовый отчёт с уникальным именем. Исходный FB2 не меняется. Комбинация: `HasScriptingMethod`, `GetDocumentFileName`, `GetCurrentViewMode`, `IsDocumentModified`, `ValidateCurrentDocument`, `GetSelectionInfo`, `GetDocumentDirectory`, `GetCurrentScriptDirectory`, `CombinePath`, `GetUUID`, `WriteTextFileEx`, `SetStatusBarText`, `GetLastScriptingError`.

```javascript
function HasApi(name) {
    try { return window.external.HasScriptingMethod(name); }
    catch (e) { return false; }
}

function Run() {
    var ext = window.external;
    if (!HasApi('ValidateCurrentDocument') ||
        !HasApi('WriteTextFileEx') || !HasApi('GetSelectionInfo')) {
        ext.MsgBox('Нужен FBE Next с API 1.2.0.');
        return;
    }
    if (!ext.AskYesNo('Проверить книгу и сохранить отчёт?')) return;

    var name = ext.GetDocumentFileName() || '(новая книга)';
    var mode = ext.GetCurrentViewMode();
    var dirty = ext.IsDocumentModified();
    var validation = ext.ValidateCurrentDocument('{}');
    var selection = ext.GetSelectionInfo();

    var report = 'Отчёт FBE Next\r\n' +
        'Книга: ' + name + '\r\n' +
        'Режим: ' + mode + '\r\n' +
        'Несохранённые изменения: ' + dirty + '\r\n' +
        'Валидация: ' + validation + '\r\n' +
        'Информация о выделении: ' + selection + '\r\n';

    // У сохранённой книги отчёт пишется рядом с ней, иначе — рядом со скриптом.
    var dir = ext.GetDocumentDirectory() || ext.GetCurrentScriptDirectory();
    if (!dir) { ext.MsgBox('Не удалось определить каталог отчёта.'); return; }
    var file = 'fbe-audit-' + ext.GetUUID() + '.txt';
    var path = ext.CombinePath(dir, file);

    try {
        ext.WriteTextFileEx(path, report, false, 'utf-8');
        ext.SetStatusBarText('Аудит завершён: ' + name);
        ext.MsgBox('Отчёт сохранён:\n' + path);
    } catch (e) {
        ext.MsgBox('Сбой записи. Диагностика:\n' +
                   ext.GetLastScriptingError());
    }
}
```

**Пример → результат:** если открыта `Повесть.fb2` в режиме Design и есть несохранённые изменения, появится файл `fbe-audit-<UUID>.txt`. В нём будут `Книга: Повесть.fb2`, `Режим: design`, `Несохранённые изменения: true` и JSON результата штатной проверки. **Текст самой книги не экспортируется.** При отказе в правах отчёт не создаётся, книга остаётся неизменной.

<a id="complex-nbsp"></a>
### Сценарий Б. Массовая правка «г. Москва» → «г. Москва» с одним Undo

**Задача:** заменить обычный пробел в строго заданной текстовой последовательности на неразрывный пробел U+00A0, **не уничтожая вложенные теги форматирования**. Комбинация: `GetCurrentViewMode`, `GetNBSP`, `GetScriptSetting`, `AskYesNo`, `BeginDocumentUpdate`, `BeginProgress`, `SetProgress`, `IsProgressCancelled`, `EndProgress`, `EndDocumentUpdate`, `SetStatusBarText`.

```javascript
function ReplaceInTextNodes(node, nbsp) {
    var changed = 0;
    var children = node.childNodes;
    for (var i = 0; i < children.length; i++) {
        var item = children[i];
        if (item.nodeType == 3) { // Текстовый узел, без изменения HTML-тегов.
            var oldText = String(item.nodeValue);
            var matches = oldText.match(/г\. Москва/g);
            if (matches) {
                item.nodeValue = oldText.replace(/г\. Москва/g, 'г.' + nbsp + 'Москва');
                changed += matches.length;
            }
        } else if (item.nodeType == 1) {
            changed += ReplaceInTextNodes(item, nbsp);
        }
    }
    return changed;
}

function Run() {
    var ext = window.external;
    try {
        if (!ext.HasScriptingMethod('BeginDocumentUpdate') ||
            !ext.HasScriptingMethod('BeginProgress')) {
            ext.MsgBox('Требуется API 1.1.0 или новее.');
            return;
        }
    } catch (e) { ext.MsgBox('Новый API недоступен.'); return; }

    if (ext.GetCurrentViewMode() != 'design') {
        ext.MsgBox('Откройте книгу в режиме Design.'); return;
    }
    var enabled = ext.GetScriptSetting('docs.example.fixMoscow', true);
    if (!enabled) { ext.MsgBox('Сценарий отключён в настройках скрипта.'); return; }
    var root = document.getElementById('fbw_body');
    if (!root) return;
    var paragraphs = root.getElementsByTagName('P');
    if (!paragraphs.length) { ext.MsgBox('Нет абзацев.'); return; }
    if (!ext.AskYesNo('Исправить «г. Москва» во всех абзацах книги?')) return;

    var nbsp = ext.GetNBSP();
    var changes = 0;
    var cancelled = false;
    var token = ext.BeginDocumentUpdate('Неразрывный пробел после г.',
                                        '{"suspendRedraw":true}');
    try {
        var progress = null;
        try {
            progress = ext.BeginProgress('Нормализация текста', paragraphs.length);
            for (var i = 0; i < paragraphs.length; i++) {
                if (ext.IsProgressCancelled(progress)) { cancelled = true; break; }
                changes += ReplaceInTextNodes(paragraphs[i], nbsp);
                if (i % 20 == 0 || i + 1 == paragraphs.length) {
                    ext.SetProgress(progress, i + 1, 'Абзац ' + (i + 1));
                }
            }
        } finally {
            if (progress !== null) ext.EndProgress(progress);
        }
    } finally {
        ext.EndDocumentUpdate(token);
    }
    ext.SetStatusBarText('Замен пробела: ' + changes);
    ext.MsgBox('Заменено: ' + changes +
               (cancelled ? '\nОтменено пользователем (частичная правка).' : '') +
               '\nПравку можно отменить одним Ctrl+Z.');
}
```

**Пример → результат:** при наличии трёх совпадений **`г. Москва`** станет **`г. Москва`** (неразрывный пробел); окно покажет **«Заменено: 3»**. `Ctrl+Z` отменит все изменения данной пакетной операции. Если пользователь отменил процесс, уже сделанная часть правок **остаётся**, но также отменяется штатным Undo. Метод `IsProgressCancelled` не выполняет произвольный message pump: в длительных CPU-циклах отклик кнопки отмены может быть не мгновенным.

<a id="complex-images"></a>
### Сценарий В. Инвентаризация изображений FB2 с экспортом TSV

**Задача:** собрать таблицу ID, MIME, размера в байтах и разрешения встроенных изображений, выбрать папку и сохранить TSV для открытия в Excel/Calc. Комбинация: `GetBinarySize`, `GetImageDimsByData`, `GetDocumentFileName`, `SelectFolder`, `CombinePath`, `GetUUID`, `WriteTextFileEx`, `GetLastScriptingError`.

```javascript
function ParseHostJson(value) {
    if (typeof JSON != 'undefined' && JSON && typeof JSON.parse == 'function')
        return JSON.parse(value);
    // Только доверенная JSON-строка, непосредственно возвращённая API FBE.
    return eval('(' + value + ')');
}
function TsvCell(value) {
    return String(value).replace(/[\t\r\n]/g, ' ');
}

function Run() {
    var ext = window.external;
    try {
        if (!ext.HasScriptingMethod('SelectFolder') ||
            !ext.HasScriptingMethod('WriteTextFileEx')) {
            ext.MsgBox('Нужен API 1.1.0 или новее.'); return;
        }
    } catch (e) { ext.MsgBox('Новый API недоступен.'); return; }

    if (!document.all || !document.all.binobj) {
        ext.MsgBox('Контейнер вложений недоступен в этом представлении.'); return;
    }
    var nodes = document.all.binobj.getElementsByTagName('DIV');
    var output = 'ID\tMIME\tРазмер (Б)\tШирина x высота\r\n';
    var images = 0;
    for (var i = 0; i < nodes.length; i++) {
        var binary = nodes[i];
        var mime = String(binary.all.type.value);
        if (mime.toLowerCase().indexOf('image/') != 0) continue;
        var id = String(binary.all.id.value);
        var bytes = ext.GetBinarySize(binary.base64data);
        var dims = ext.GetImageDimsByData(binary.base64data);
        output += TsvCell(id) + '\t' + TsvCell(mime) + '\t' +
                  bytes + '\t' + TsvCell(dims || 'не определено') + '\r\n';
        images++;
    }
    if (!images) { ext.MsgBox('Встроенных изображений нет.'); return; }

    var chosen = ParseHostJson(ext.SelectFolder('{"title":"Куда сохранить список изображений"}'));
    if (chosen.status != 'ok' || !chosen.path) return;
    var path = ext.CombinePath(chosen.path,
                               'fbe-images-' + ext.GetUUID() + '.tsv');
    try {
        ext.WriteTextFileEx(path, output, false, 'utf-8-bom');
        ext.MsgBox('Книга: ' + (ext.GetDocumentFileName() || '(новая)') +
                   '\nИзображений: ' + images + '\nОтчёт: ' + path);
    } catch (e) {
        ext.MsgBox('Не удалось создать отчёт.\n' + ext.GetLastScriptingError());
    }
}
```

**Пример → результат:** для книги с `cover.jpg` (`image/jpeg`, 600×900, 15342 Б) и `illustration.png` программа создаст TSV с двумя строками данных. Кодировка **UTF-8 с BOM** удобна для открытия кириллицы табличными редакторами. Вложенные картинки и сам FB2 **не меняются**; при отмене выбора папки отчёт не сохраняется.

<a id="complex-title"></a>
### Сценарий Г. Изменение названия книги в XML через MSXML6 с валидацией и Undo

**Задача:** запросить новое название, отредактировать именно элемент `description/title-info/book-title`, проверить готовый XML штатным валидатором и применить одной операцией Undo. Используются `GetSourceText`, `InputBoxEx`, `ValidateSourceText`, `GetLastSourceDiagnostic`, `ApplySourceText`, `AskYesNo`, `GetCurrentViewMode` и COM MSXML6 (как во внутреннем JS FBE).

```javascript
function ParseHostJson(value) {
    if (typeof JSON != 'undefined' && JSON && typeof JSON.parse == 'function')
        return JSON.parse(value);
    // Только JSON, сформированный самим API FBE, не ввод пользователя и не XML.
    return eval('(' + value + ')');
}

function Run() {
    var ext = window.external;
    try {
        if (!ext.HasScriptingMethod('InputBoxEx')) {
            ext.MsgBox('Нужен API 1.0.0 или новее.'); return;
        }
    } catch (e) { ext.MsgBox('Новый API недоступен.'); return; }

    var xml = ext.GetSourceText();
    var dom;
    try { dom = new ActiveXObject('Msxml2.DOMDocument.6.0'); }
    catch (e) { ext.MsgBox('MSXML6 недоступен на этом ПК.'); return; }
    dom.async = false;
    dom.validateOnParse = false;
    dom.resolveExternals = false;
    if (!dom.loadXML(xml)) {
        ext.MsgBox('Исходный XML некорректен: ' + dom.parseError.reason);
        return;
    }
    var title = dom.selectSingleNode(
        "/*[local-name()='FictionBook']" +
        "/*[local-name()='description']" +
        "/*[local-name()='title-info']" +
        "/*[local-name()='book-title']");
    if (!title) {
        ext.MsgBox('Тег book-title в title-info не найден (это FB2?).'); return;
    }
    var oldTitle = String(title.text);
    var opts = '{"title":"Название книги","prompt":"Новое название","value":""}';
    var result = ParseHostJson(ext.InputBoxEx(opts));
    if (!result.accepted) return;
    var newTitle = String(result.value).replace(/^\s+|\s+$/g, '');
    if (!newTitle || newTitle == oldTitle) {
        ext.MsgBox('Новое название пустое или не отличается.'); return;
    }
    if (!ext.AskYesNo('Изменить название «' + oldTitle + '» на «' +
                      newTitle + '»?')) return;

    title.text = newTitle; // MSXML экранирует спецсимволы XML сам.
    var updated = dom.xml;
    if (!ext.ValidateSourceText(updated)) {
        ext.MsgBox('Не прошло проверку: ' + ext.GetLastSourceDiagnostic());
        return;
    }
    if (!ext.ApplySourceText(updated, 'Изменить название книги')) {
        ext.MsgBox('Применить XML не удалось: ' + ext.GetLastSourceDiagnostic());
        return;
    }
    ext.MsgBox('Название изменено. Доступен Ctrl+Z; книгу ещё нужно сохранить.');
}
```

**Пример → результат:** для книги с названием «Черновик» пользователь вводит «Готово» и подтверждает; текст `<book-title>` меняется, операция попадает в историю Undo, но **файл на диске сам не сохраняется**. MSXML6 при сериализации `dom.xml` может нормализовать пробелы/форматирование XML и способ представления вложений. Поэтому такой способ подходит, когда вы осознанно допускаете повторную сериализацию **всей книги**. Для точечного редактирования без переписывания остального XML требуется более сложное решение.

<a id="complex-selection"></a>
### Сценарий Д. Экспорт выделенной цитаты в новый TXT с безопасной записью

**Задача:** взять только выделенный текст из Design/Source/Description, запросить имя автора через `InputBoxEx`, предложить путь сохранения, записать UTF-8-файл без перезаписи существующих и показать диагностику ошибки. Комбинация: `GetSelectionText`, `GetSelectionInfo`, `InputBoxEx`, `SelectSaveFile`, `WriteTextFileEx`, `GetDocumentFileName`, `GetLastScriptingError`, `ClearLastScriptingError`.

```javascript
function ParseHostJson(value) {
    if (typeof JSON != 'undefined' && JSON && typeof JSON.parse == 'function')
        return JSON.parse(value);
    // Используйте здесь только JSON, непосредственно полученный от FBE.
    return eval('(' + value + ')');
}

function Run() {
    var ext = window.external;
    try {
        if (!ext.HasScriptingMethod('GetSelectionText') ||
            !ext.HasScriptingMethod('SelectSaveFile') ||
            !ext.HasScriptingMethod('WriteTextFileEx')) {
            ext.MsgBox('Нужен API 1.1.0 или новее.'); return;
        }
    } catch (e) { ext.MsgBox('Новый API недоступен.'); return; }

    var selected = ext.GetSelectionText();
    if (!selected) { ext.MsgBox('Сначала выделите текст.'); return; }
    var selectionInfo = ext.GetSelectionInfo();

    var author = ParseHostJson(ext.InputBoxEx(
        '{"title":"Цитата","prompt":"Укажите автора цитаты","value":""}'));
    if (!author.accepted) return;

    var target = ParseHostJson(ext.SelectSaveFile(
        '{"title":"Сохранить выделенную цитату","defaultExtension":"txt",' +
        '"filters":[{"name":"Текстовый файл","pattern":"*.txt"}]}'));
    if (target.status != 'ok' || !target.path) return;

    var text = 'Книга: ' + (ext.GetDocumentFileName() || '(новая)') + '\r\n' +
               'Автор: ' + author.value + '\r\n' +
               'Сведения о выделении: ' + selectionInfo + '\r\n' +
               '----\r\n' + selected + '\r\n';
    ext.ClearLastScriptingError();
    try {
        ext.WriteTextFileEx(target.path, text, false, 'utf-8');
        ext.MsgBox('Цитата сохранена:\n' + target.path);
    } catch (e) {
        ext.MsgBox('Файл не записан и не перезаписан.\n' +
                   ext.GetLastScriptingError());
    }
}
```

**Пример → результат:** если выделить «В начале было слово», указать автора «Автор книги» и выбрать **новое** имя `citation.txt`, будет создан файл с источником, автором, сведениями о выделении и самой цитатой. Если в диалоге выбран существующий файл, `WriteTextFileEx(..., false)` откажет с COM-ошибкой и **не заменит его**, даже если в системном диалоге ранее было подтверждение существующего имени. Исходная книга не меняется.

<a id="complex-backup"></a>
### Сценарий Е. Резервная копия перед изменением книги

**Задача и методы:** перед оформлением первого непустого обычного абзаца раздела как подзаголовка создать независимую копию: `SaveDocumentCopy`, `GetUUID`, `BeginDocumentUpdate`, `EndDocumentUpdate`, `ShowMessage`, `PushStatusBarText` / `PopStatusBarText`.

**Условия и ограничения:** API 1.5.0, режим Design, непустой обычный абзац раздела, именованный обычный FB2/FBD и доступный для записи каталог книги. Для новой книги и ZIP/RAR сначала выберите обычный файл через Save As. Копия получает текущие несохранённые изменения. Если копию создать нельзя, правка не начинается. `overwrite:false` защищает даже при конфликте уникального имени.

**Пример → результат**

```javascript
function FirstTextParagraph(root) {
    if (!root) return null;
    var paragraphs = root.getElementsByTagName('P');
    for (var i = 0; i < paragraphs.length; i++) {
        if (paragraphs[i].parentNode.className == 'section' &&
            /\S/.test(paragraphs[i].innerText)) return paragraphs[i];
    }
    return null;
}
function HostJson(value) {
    // Только JSON, непосредственно возвращённый FBE, не произвольные данные.
    return eval('(' + value + ')');
}
function Run() {
    var ext = window.external, update = null, status = null;
    try {
        try {
            ext.ClearLastScriptingError();
            if (ext.GetCurrentViewMode() != 'design') {
                ext.MsgBox('Переключитесь в Design.'); return;
            }
            var extension = ext.GetExtension(ext.GetDocumentFileName()).toLowerCase();
            var directory = ext.GetDocumentDirectory();
            if (!directory || (extension != '.fb2' && extension != '.fbd')) {
                ext.MsgBox('Нужна именованная обычная книга FB2/FBD.'); return;
            }
            var body = document.getElementById('fbw_body');
            var p = FirstTextParagraph(body);
            if (!p || p.className == 'subtitle') {
                ext.MsgBox('Нет подходящего абзаца для изменения.'); return;
            }
            var answer = HostJson(ext.ShowMessage(
                'Создать копию и сделать первый абзац подзаголовком?',
                'Резервная копия', 'yesnocancel', 'question'));
            if (answer.status == 'cancelled' || answer.button == 'no') return;
            if (answer.status != 'ok' || answer.button != 'yes')
                throw new Error('Подтверждение недоступно: ' + answer.code);
            status = ext.PushStatusBarText('Создание резервной копии...');
            var backup = ext.CombinePath(directory, 'fbe-backup-' + ext.GetUUID() + extension);
            ext.SaveDocumentCopy(backup, false); // До открытия Undo-группы.
            update = ext.BeginDocumentUpdate('Первый абзац — подзаголовок', '{}');
            ext.SetStyleEx(document, p, 'subtitle');
            ext.MsgBox('Копия: ' + backup + '\nПравка доступна через одно Undo.');
        } finally {
            try { if (update !== null) ext.EndDocumentUpdate(update); }
            finally { if (status !== null) ext.PopStatusBarText(status); }
        }
    } catch (e) {
        ext.MsgBox('Операция остановлена: ' + (e.description || e.message) +
                   '\n' + ext.GetLastScriptingError());
    }
}
```

**Исходные данные → ожидаемый результат:** книга `D:\Books\Черновик.fb2`, первый абзац «Вступление», обычный класс. После «Да» появляется `fbe-backup-<UUID>.fb2` с прежним оформлением, открытый абзац получает `subtitle`. **Меняет книгу и создаёт файл.** Один Undo отменяет оформление, но не удаляет резервную копию. Отмена до подтверждения не создаёт файл. При ошибке после записи копия остаётся; пакетный Undo не обещает автоматического отката частичной правки.

<a id="complex-source-export"></a>
### Сценарий Ж. Проверка и экспорт несохранённого Source в FB2/FBD

**Задача и методы:** проверить текущий редактируемый XML и выгрузить независимую копию: `ValidateCurrentDocument`, `SaveSerializedDocumentCopy`, `GetLastScriptingError`, `SelectSaveFile`, `PushStatusBarText` / `PopStatusBarText`.

**Условия и ограничения:** API 1.5.0, активен Source. Валидатор должен вернуть одновременно `status:"ok"` и `valid:true`. Выбранное расширение определяет формат; FB2→FBD сохраняет body, FBD без body→FB2 отклоняется. В примере явно выбирается UTF-8; `encoding:"current"` вместо него учитывает декларацию Source. Каталог назначения должен существовать. Подтверждение перезаписи в системном диалоге не разрешает замену в API.

**Пример → результат**

```javascript
function HostJson(value) { return eval('(' + value + ')'); } // Только ответ FBE.
function Run() {
    var ext = window.external, status = null;
    try {
        try {
            ext.ClearLastScriptingError();
            if (ext.GetCurrentViewMode() != 'source') {
                ext.MsgBox('Сначала откройте Source и внесите правки.'); return;
            }
            status = ext.PushStatusBarText('Проверка XML Source...');
            var validation = HostJson(ext.ValidateCurrentDocument('{}'));
            if (validation.status != 'ok' || validation.valid !== true) {
                ext.MsgBox('Экспорт отменён: ' +
                    (validation.errors.length ? validation.errors[0].message : 'XML не подтверждён'));
                return;
            }
            var target = HostJson(ext.SelectSaveFile(
                '{"title":"Экспорт Source без перезаписи","defaultExtension":"fb2",' +
                '"filters":[{"name":"FB2 / FBD","pattern":"*.fb2;*.fbd"}]}'));
            if (target.status == 'cancelled') return;
            if (target.status != 'ok' || !target.path) throw new Error('Не выбран путь экспорта');
            var extension = ext.GetExtension(target.path).toLowerCase();
            if (extension != '.fb2' && extension != '.fbd')
                throw new Error('Выберите расширение .fb2 или .fbd');
            var format = extension.substr(1);
            ext.SaveSerializedDocumentCopy(target.path,
                '{"format":"' + format + '","encoding":"utf-8","overwrite":false}');
            ext.MsgBox('Экспорт создан: ' + target.path + '\nSource не применён к Body.');
        } finally { if (status !== null) ext.PopStatusBarText(status); }
    } catch (e) {
        ext.MsgBox('Экспорт не выполнен: ' + (e.description || e.message) +
                   '\n' + ext.GetLastScriptingError());
    }
}
```

**Исходные данные → ожидаемый результат:** в несохранённом Source название изменено с «Черновик» на «Правка». Выбор нового `D:\Export\Правка.fbd` создаёт UTF-8 FBD с названием «Правка» и всеми body. Невалидный XML, несовместимый формат, исходный путь или существующий файл дают отказ. **Книгу не меняет, создаёт только новый файл; Undo не добавляется.** Source, курсор, выделение и dirty-state сохраняются; отмена диалога не создаёт файл.

<a id="complex-binary-report"></a>
### Сценарий З. Интерактивный отчёт о выбранном вложении

**Задача и методы:** выбрать вложение по ID, получить фактические сведения и записать новый отчёт: `SelectFromList`, `GetBinaryInfo`, `WriteTextFileEx`, `GetUUID`, `PushStatusBarText` / `PopStatusBarText`.

**Условия и ограничения:** API 1.4.0+, Design/Description, книга содержит вложения. Список берётся из текущего `binobj`, сведения — через бинарный API; содержимое не декодируется в скрипте. Более 2048 объектов требуют отдельного интерфейса поиска. ID/подписи экранируются как JSON. Значение `referenceCount:null` означает отсутствие достоверного подсчёта, а не ноль ссылок. Отчёт сохраняется в доступный временный каталог и намеренно остаётся там.

**Пример → результат**

```javascript
function HostJson(value) { return eval('(' + value + ')'); } // Только ответ FBE.
function JsonString(value) {
    return '"' + String(value).replace(/[\\"\x00-\x1f]/g, function (c) {
        var hex = c.charCodeAt(0).toString(16);
        return '\\u' + ('0000' + hex).slice(-4);
    }) + '"';
}
function Run() {
    var ext = window.external, status = null;
    try {
        try {
            ext.ClearLastScriptingError();
            if (ext.GetCurrentViewMode() == 'source') {
                ext.MsgBox('Переключитесь в Design или Description.'); return;
            }
            var container = document.getElementById('binobj');
            var nodes = container ? container.getElementsByTagName('DIV') : [];
            if (!nodes.length) { ext.MsgBox('Вложений нет.'); return; }
            if (nodes.length > 2048) throw new Error('Слишком много вложений для этого списка');
            var items = [];
            for (var i = 0; i < nodes.length; i++) {
                var id = String(nodes[i].all.id.value);
                items.push('{"id":' + JsonString(id) + ',"label":' + JsonString(id) + '}');
            }
            var choice = HostJson(ext.SelectFromList(
                '{"title":"Отчёт о вложении","items":[' + items.join(',') + ']}'));
            if (choice.status == 'cancelled') return;
            if (choice.status != 'ok') throw new Error('Выбор не выполнен: ' + choice.code);
            status = ext.PushStatusBarText('Получение сведений о вложении...');
            var info = HostJson(ext.GetBinaryInfo(choice.selectedId));
            var report = 'ID: ' + info.id + '\r\nMIME: ' + info.mimeType +
                '\r\nРазмер: ' + info.size + ' байт\r\nРазмеры: ' +
                (info.width === null ? 'не определены' : info.width + ' x ' + info.height) +
                '\r\nСсылки: ' + (info.referenceCount === null ? 'не подсчитаны' : info.referenceCount) + '\r\n';
            var path = ext.CombinePath(ext.GetTempDirectory(), 'fbe-binary-' + ext.GetUUID() + '.txt');
            ext.WriteTextFileEx(path, report, false, 'utf-8-bom');
            ext.MsgBox('Отчёт создан: ' + path);
        } finally { if (status !== null) ext.PopStatusBarText(status); }
    } catch (e) {
        ext.MsgBox('Отчёт не создан: ' + (e.description || e.message) +
                   '\n' + ext.GetLastScriptingError());
    }
}
```

**Исходные данные → ожидаемый результат:** выбран `cover.png`, `image/png`, 15342 байта, 600×800. Новый `%TEMP%\fbe-binary-<UUID>.txt` содержит эти поля; `referenceCount:null` записывается как «не подсчитаны». **Книгу не меняет, создаёт новый TXT с BOM, Undo не добавляется.** Отмена до выбора не создаёт отчёт; ошибку нельзя принимать за успешный пустой отчёт.

<a id="complex-safe-clipboard"></a>
### Сценарий И. Копирование выделения с безопасным HTML

**Задача и методы:** скопировать выделенный текст с переносами строк в два формата буфера: `GetSelectionText`, `SetClipboardHtml`, `ShowMessage`, `PushStatusBarText` / `PopStatusBarText`.

**Условия и ограничения:** API 1.4.0+, непустое выделение. Предыдущее содержимое **системного Clipboard заменяется только после подтверждения**. Пример намеренно переносит текст и переводы строк, а не исходную сложную HTML-разметку. Спецсимволы экранируются до передачи штатному санитайзеру. Действуют лимиты Clipboard API; при ошибке подготовки буфер сохраняется. Отказ OLE-публикации обрабатывается как ошибка.

**Пример → результат**

```javascript
function HostJson(value) { return eval('(' + value + ')'); } // Только ответ FBE.
function HtmlText(text) {
    return String(text).replace(/&/g, '&amp;').replace(/</g, '&lt;')
        .replace(/>/g, '&gt;').replace(/"/g, '&quot;');
}
function Run() {
    var ext = window.external, status = null;
    try {
        try {
            var text = ext.GetSelectionText();
            if (!text) { ext.ShowMessage('Сначала выделите текст.', 'Копирование', 'ok', 'info'); return; }
            var answer = HostJson(ext.ShowMessage('Заменить буфер обмена выделенным текстом?',
                'Копирование', 'yesnocancel', 'question'));
            if (answer.status == 'cancelled' || answer.button == 'no') return;
            if (answer.status != 'ok' || answer.button != 'yes') throw new Error('Нет подтверждения');
            status = ext.PushStatusBarText('Подготовка безопасного HTML...');
            var html = '<p>' + HtmlText(text).replace(/\r\n|\r|\n/g, '<br>') + '</p>';
            ext.SetClipboardHtml(html, text);
            ext.ShowMessage('Текст и безопасный HTML скопированы.', 'Копирование', 'ok', 'info');
        } finally { if (status !== null) ext.PopStatusBarText(status); }
    } catch (e) {
        ext.ShowMessage('Копирование не выполнено: ' + (e.description || e.message),
            'Копирование', 'ok', 'error');
    }
}
```

**Исходные данные → ожидаемый результат:** выделено `A < B & C` и следующая строка «Цитата». После «Да» текстовый формат содержит исходное выделение, HTML — абзац с `A &lt; B &amp; C` и переносом строки. Текст `<script>` внутри выделения остаётся текстом и не исполняется. **Книгу не меняет, файлов не создаёт, Undo не добавляет; заменяет Clipboard.** «Нет»/«Отмена» оставляют буфер прежним. Локальные автоматические проверки используют изолированный `TestStorage`, а не реальный буфер пользователя.

<a id="complex-preferences"></a>
### Сценарий К. Настраиваемая обработка с сохранением предпочтений

**Задача и методы:** выбрать правила нормализации пробелов, запомнить выбор и применить его одним Undo: `GetScriptSetting`, `SetScriptSetting`, `SelectMultipleFromList`, `BeginDocumentUpdate`, `EndDocumentUpdate`, `GetNBSP` и статусный стек.

**Условия и ограничения:** API 1.4.0+, режим Design. Правила применяются к отдельным текстовым узлам `fbw_body`, сохраняя вложенную разметку; совпадение, разделённое тегом, не изменяется. Наличие U+00A0 проверяйте по `nodeValue` или XML: MSHTML может нормализовать `innerText`. Поддерживаются схлопывание повторных обычных пробелов и неразрывный пробел в «г. Москва». Идентичность файла скрипта определяет область настроек; сохраните пример в постоянный отдельный JS-файл. Настройки записываются до правки, их запись не входит в Undo и не является общей транзакцией с документом.

**Пример → результат**

```javascript
function HostJson(value) { return eval('(' + value + ')'); } // Только ответ FBE.
function Run() {
    var ext = window.external, update = null, status = null;
    try {
        try {
            ext.ClearLastScriptingError();
            if (ext.GetCurrentViewMode() != 'design') { ext.MsgBox('Нужен Design.'); return; }
            var selected = [];
            if (ext.GetScriptSetting('cleanup.spaces', false)) selected.push('spaces');
            if (ext.GetScriptSetting('cleanup.nbsp', true)) selected.push('nbsp');
            var answer = HostJson(ext.SelectMultipleFromList(
                '{"title":"Нормализация пробелов","items":[' +
                '{"id":"spaces","label":"Схлопнуть повторные обычные пробелы"},' +
                '{"id":"nbsp","label":"Неразрывный пробел после г."}],' +
                '"selectedIds":[' + (selected.length ? '"' + selected.join('","') + '"' : '') + ']}'));
            if (answer.status == 'cancelled') return;
            if (answer.status != 'ok') throw new Error('Выбор не выполнен: ' + answer.code);
            var spaces = false, nbsp = false;
            for (var i = 0; i < answer.selectedIds.length; i++) {
                if (answer.selectedIds[i] == 'spaces') spaces = true;
                if (answer.selectedIds[i] == 'nbsp') nbsp = true;
            }
            if (!ext.SetScriptSetting('cleanup.spaces', spaces) ||
                !ext.SetScriptSetting('cleanup.nbsp', nbsp))
                throw new Error('Не удалось сохранить предпочтения; книга не изменена');
            var body = document.getElementById('fbw_body');
            if (!body) return;
            var stack = [body], edits = [], nonbreaking = ext.GetNBSP();
            while (stack.length) {
                var node = stack.pop();
                if (node.nodeType == 3) {
                    var before = node.nodeValue, after = before;
                    if (spaces) after = after.replace(/ {2,}/g, ' ');
                    if (nbsp) after = after.replace(/г\. (?=[А-ЯЁ])/g, 'г.' + nonbreaking);
                    if (after != before) edits.push({node:node, value:after});
                } else {
                    for (var child = node.lastChild; child; child = child.previousSibling) stack.push(child);
                }
            }
            if (!edits.length) { ext.MsgBox('Настройки сохранены; изменений текста нет.'); return; }
            status = ext.PushStatusBarText('Нормализация пробелов...');
            update = ext.BeginDocumentUpdate('Настраиваемая нормализация пробелов', '{"suspendRedraw":true}');
            for (var j = 0; j < edits.length; j++) edits[j].node.nodeValue = edits[j].value;
            ext.MsgBox('Изменено текстовых узлов: ' + edits.length + '. Доступно одно Undo.');
        } finally {
            try { if (update !== null) ext.EndDocumentUpdate(update); }
            finally { if (status !== null) ext.PopStatusBarText(status); }
        }
    } catch (e) {
        ext.MsgBox('Обработка остановлена: ' + (e.description || e.message) +
                   '\n' + ext.GetLastScriptingError());
    }
}
```

**Исходные данные → ожидаемый результат:** абзац `г. Москва  — столица`, выбраны оба правила. Результат — `г. Москва — столица`: после `г.` символ U+00A0 из `GetNBSP()`, перед тире один обычный пробел. Следующий запуск предварительно отмечает оба правила. **Меняет книгу, записывает только настройки, отдельных файлов отчёта не создаёт.** Один Undo возвращает текст, но не предпочтения. Отмена выбора не меняет ни текст, ни настройки; подтверждённый пустой выбор сохраняет выключенные правила и не создаёт Undo. При ошибке посреди правки пакет закрывается, уже сделанное доступно для Undo; автоматический rollback не обещается.

### Краткая таблица проверки составных сценариев

| Сценарий | Меняет книгу | Создаёт файл | Пример ожидаемого результата |
|---|---|---|---|
| А. Аудит книги | Нет | Да, новый TXT | `fbe-audit-<UUID>.txt` со статусом валидации |
| Б. Неразрывные пробелы | **Да**, одно Undo | Нет | 3 замены, Ctrl+Z отменяет результат |
| В. Вложения | Нет | Да, новый TSV | ID, MIME, байты, разрешение изображений |
| Г. Название FB2 | **Да**, одно Undo | Нет | `<book-title>Готово</book-title>` |
| Д. Цитата | Нет | Да, только новый TXT | Текст выделения и метаданные |
| Е. Копия перед правкой | **Да**, одно Undo | Да, новый FB2/FBD | Копия прежнего состояния, затем `subtitle` |
| Ж. Экспорт Source | Нет | Да, новый FB2/FBD | Актуальный XML в UTF-8 без применения к Body |
| З. Выбранное вложение | Нет | Да, новый TXT | ID, MIME, байты и размеры |
| И. Безопасный Clipboard | Нет; заменяет буфер | Нет | Экранированный HTML и исходный текст |
| К. Предпочтения | **Да**, одно Undo | Только хранилище настроек | `г. Москва — столица`, выбор сохранён |

**Что проверять при адаптации:** наличие `HasScriptingMethod`, контекст запуска, режим редактора, отмену диалога, права на каталог, результат `false` и исключения COM. Методы группы Undo не обеспечивают автоматический транзакционный откат уже внесённых изменений; бинарный API используется в сценарии З, сохранение этапа 3Г — в Е и Ж. Отмена Undo не удаляет созданные файлы и не отменяет запись настроек или Clipboard.

<a id="practical-api-batch-ui"></a>

### Пакетная обработка книг с пользовательским интерфейсом

Один полный управляющий скрипт (.batch.js) предоставляет пять сценариев. Скачайте [batch-processing-ui.batch.js](examples/batch-processing-ui.batch.js), сохраните его в папке пользовательских скриптов в UTF-8 и запустите из меню «Скрипты». Начните с копий FB2. ShowForm собирает параметры, каталоги и операции. Укажите существующие папки для исходников и результата, а при перемещении — отдельную существующую папку архива.

| Сценарий | Как запустить | Методы и результат |
| --- | --- | --- |
| Обработка выбранных книг | В поле «Источник» выберите «Выбранные FB2» и укажите несколько книг в системном диалоге. | SelectOpenFile, OpenDocument, ValidateDocument и SaveDocumentCopy. Для каждой успешной книги создаётся отдельная копия с суффиксом _DONE. |
| Обработка папки несколькими скриптами | Выберите «Папка» и отметьте скрипты. При необходимости включите подкаталоги. | ListFiles, ListScripts и RunDocumentScriptEx. Запускаются проверенные safe и conditional с заявленными аргументами, в порядке каталога. Непроверенные и интерактивные скрипты исключаются. Если ревизия уже несовместима или дочерний скрипт завершился ошибкой, книга закрывается без сохранения. |
| Пакет с перемещением исходников | Включите перемещение и выберите папку архива. | AreSameDirectory, SaveDocumentCopy, GetFileHash и MoveFile. Исходник перемещается после проверки копии. SHA-256 сверяется до и после перемещения. При ошибке проверки скрипт пытается вернуть исходник. |
| Пакет с прогрессом и отменой | Нажмите «Отмена» в окне прогресса. | BeginProgress, SetProgress, IsProgressCancelled и EndProgress. Отмена проверяется между книгами, перед дочерним запуском и перед записью. Уже готовые копии остаются. |
| Пакет с итоговым отчётом | Дождитесь завершения или отмените обработку. | WriteTextFileEx записывает TXT в выходную папку, ShowTable показывает итоги с возможностью сохранить CSV или TSV. Результаты дочерних скриптов попадают в детали. |

Можно включить перенумерацию примечаний, удаление только изображений без ссылок и сохранение в выбранной кодировке. Счётчик «Правки» складывает число перенумерованных секций, число удалённых изображений и по единице за каждый дочерний скрипт, изменивший книгу. Конфликты имён пропускаются без перезаписи, включая одноимённые книги из разных подкаталогов. Копия записывается только после успешных шагов и валидации. Если запись прошла, но последующая проверка или перемещение завершилось ошибкой, отчёт сообщает о записанной копии. Отмена не прерывает отдельный вызов API. Рекурсивный обход пропускает точки повторной обработки.

<!-- example-source: examples/batch-processing-ui.batch.js -->

<a id="practical-api-form"></a>

### Окно параметров обработки

Запустите [processing-form.batch.js](examples/processing-form.batch.js) из меню «Скрипты». ShowForm предлагает выбрать несколько операций, обход подкаталогов, кодировку, выходную папку, целочисленный лимит и суффикс результата. Укажите существующую папку и подтвердите форму. Скрипт проверяет путь, диапазон и формат суффикса, запоминает папку и кодировку через GetScriptSetting и SetScriptSetting, затем показывает выбранные параметры через ShowTextReport. При отмене настройки не записываются. Этот пример предназначен для проверки формы и не обрабатывает книги.

<!-- example-source: examples/processing-form.batch.js -->

<a id="practical-api-table"></a>

### Табличный отчёт

Запустите обычный [batch-results-table.js](examples/batch-results-table.js) в открытой книге. ShowTable показывает четыре демонстрационные строки со столбцами «Книга», «Правок» и «Результат». Щёлкните заголовок для сортировки, скопируйте выделенные строки или сохраните таблицу в CSV либо TSV. Данные заданы в скрипте, книга остаётся без изменений.

<!-- example-source: examples/batch-results-table.js -->

<a id="practical-api-preview"></a>

### Предпросмотр изменений

Запустите обычный [preview-changes.js](examples/preview-changes.js) в открытой книге. ShowPreview сравнивает два демонстрационных текста. Две строки удалены, две добавлены, две остаются прежними. Из окна можно скопировать результат или сохранить TXT. Текст примера не берётся из книги и не применяется к ней.

<!-- example-source: examples/preview-changes.js -->

<a id="practical-api-text"></a>

### Текстовый отчёт

Запустите обычный [batch-results-text.js](examples/batch-results-text.js) в открытой книге. ShowTextReport показывает демонстрационный итог по 25 книгам. Найдите «Книга 17» в поле поиска, скопируйте текст или сохраните его в TXT. Пример не сканирует папки.

<!-- example-source: examples/batch-results-text.js -->

<a id="practical-api-confirm"></a>

### Предпросмотр с подтверждением правки

Откройте сохранённую копию FB2 с названием «Черновик» и запустите [preview-and-apply.batch.js](examples/preview-and-apply.batch.js). Скрипт меняет название только в отдельном XML DOM, показывает старое и новое название через ShowPreview и запрашивает подтверждение через ShowMessage. После подтверждения сверяет состояние книги, вызывает ValidateXMLDocument и применяет DOM через SetXMLDocument. При отказе, отмене или неполном предпросмотре книга остаётся прежней. Правка доступна для Undo и сохраняется на диск вручную.

<!-- example-source: examples/preview-and-apply.batch.js -->

<a id="готовые-сценарии-для-контроллера"></a>
<a id="batch-script-examples"></a>

## Примеры управляющих скриптов (.batch.js)

В данном разделе представлены практические примеры совместного использования методов Scripting API для автоматизации различных задач.

Управляющие скрипты с расширением `.batch.js` позволяют последовательно открывать, обрабатывать и закрывать книги, запускать обычные пользовательские скрипты, выполнять файловые операции и формировать отчёты.

Приведённые примеры можно скопировать, адаптировать под свои задачи и сохранить в папке пользовательских скриптов.

Скопируйте нужный пример в отдельный файл с расширением `.batch.js`. Укажите свои абсолютные пути к файлам и каталогам, сохраните файл в UTF-8 с BOM или без него и запустите его из меню «Скрипты». Начните с копий книг. Эти примеры показывают диалоги и рассчитаны на работу в редакторе.

<a id="batch-example-library"></a>

### Аудит библиотеки

Скрипт перечисляет FB2 в папке, читает метаданные и статистику без открытия книг и отмечает файлы, которые не удалось разобрать.

```javascript
function Run() {
    var api = window.external;
    try {
        var files = JSON.parse(api.ListFiles("D:\\Library", '{"filter":"*.fb2","recursive":true}')).entries;
        var rows = [];
        for (var i = 0; i < files.length; ++i) {
            try {
                var book = JSON.parse(api.InspectDocumentFile(files[i].path, '{"diagnostics":false}'));
                if (!book || book.status !== "ok") {
                    rows.push([files[i].name, "Не удалось прочитать", null]);
                } else {
                    rows.push([files[i].name, book.metadata.title, book.statistics.words]);
                }
            } catch (error) {
                rows.push([files[i].name, String(error.message || error), null]);
            }
        }
        for (var offset = 0; offset < rows.length; offset += 1000) {
            var report = JSON.parse(api.ShowTable(JSON.stringify({
                title:"Аудит", columns:["Файл", "Книга", "Слов"], rows:rows.slice(offset, offset + 1000)
            })));
            if (report.status !== "ok") return report;
        }
        if (!rows.length) return api.ShowTextReport("Аудит", "FB2 не найдены.");
    } catch (error) {
        return api.ShowMessage(String(error.message || error), "Аудит", "ok", "error");
    }
}
```

<a id="batch-example-attachments"></a>

### Аудит вложений

Скрипт открывает одну книгу и показывает побайтовые дубликаты и вложения без ссылок. Книга остаётся открытой без изменений.

```javascript
function Run() {
    var api = window.external;
    try {
        if (!api.OpenDocument("D:\\Library\\book.fb2", "abort"))
            throw new Error(api.GetLastScriptingError());
        var groups = JSON.parse(api.FindDuplicateBinaries()).groups;
        var unused = JSON.parse(api.FindUnreferencedBinaries()).issues;
        var rows = [];
        var i;
        for (i = 0; i < groups.length; ++i) rows.push(["Дубликаты", groups[i].ids.join(", ")]);
        for (i = 0; i < unused.length; ++i) rows.push(["Без ссылок", unused[i].value]);
        for (var offset = 0; offset < rows.length; offset += 1000) {
            var report = JSON.parse(api.ShowTable(JSON.stringify({
                title:"Вложения", columns:["Проверка", "ID"], rows:rows.slice(offset, offset + 1000)
            })));
            if (report.status !== "ok") return report;
        }
        if (!rows.length) return api.ShowTextReport("Вложения", "Проблемы не найдены.");
    } catch (error) {
        return api.ShowMessage(String(error.message || error), "Вложения", "ok", "error");
    }
}
```

<a id="batch-example-structure"></a>

### Проверка структуры и сносок

Скрипт собирает повреждённые ссылки и повторные ID, затем запрашивает предварительную оценку перенумерации. Ошибка нумерации выводится отдельной строкой. Книга остаётся открытой без изменений.

```javascript
function Run() {
    var api = window.external;
    try {
        if (!api.OpenDocument("D:\\Library\\book.fb2", "abort"))
            throw new Error(api.GetLastScriptingError());
        var links = JSON.parse(api.FindBrokenLinks()).issues;
        var duplicate = JSON.parse(api.FindDuplicateIds()).issues;
        var notes = JSON.parse(api.GetNotes()).notes;
        var rows = [["Секции сносок и комментариев", notes.length]];
        try {
            var plan = JSON.parse(api.RenumberNotes('{"scope":"notes","dryRun":true}'));
            if (!plan || plan.dryRun !== true) throw new Error(api.GetLastScriptingError());
            rows.push(["Нумерация", plan.numbered]);
        } catch (error) {
            rows.push(["Нумерация", String(error.message || error)]);
        }
        var findings = links.concat(duplicate);
        for (var i = 0; i < findings.length; ++i) {
            var item = findings[i];
            rows.push([item.code, item.value + (item.line > 0 ? " @ " + item.line : "")]);
        }
        for (var offset = 0; offset < rows.length; offset += 1000) {
            var report = JSON.parse(api.ShowTable(JSON.stringify({
                title:"Структура", columns:["Проверка", "Результат"], rows:rows.slice(offset, offset + 1000)
            })));
            if (report.status !== "ok") return report;
        }
    } catch (error) {
        return api.ShowMessage(String(error.message || error), "Структура", "ok", "error");
    }
}
```

<a id="batch-example-replace"></a>

### Массовая замена с предварительной оценкой

Скрипт запрашивает подтверждение только после успешной оценки полного набора совпадений. При отказе или отмене текст остаётся прежним. Применённую замену можно отменить одним Undo. Скрипт оставляет результат в открытой книге для проверки и ручного сохранения.

```javascript
function Run() {
    var api = window.external;
    try {
        if (!api.OpenDocument("D:\\Library\\book.fb2", "abort") || !api.SetCurrentViewMode("design"))
            throw new Error(api.GetLastScriptingError());
        var options = {wholeWord:true, dryRun:true};
        var plan = JSON.parse(api.ReplaceAllText("старое", "новое", JSON.stringify(options)));
        if (!plan || plan.dryRun !== true)
            throw new Error(api.GetLastScriptingError());
        if (!plan.canApply || plan.skipped || plan.count > plan.matched)
            return api.ShowTextReport("Замена", JSON.stringify(plan.diagnostics, null, 2));
        if (!plan.matched) return api.ShowTextReport("Замена", "Совпадений нет.");
        var response = JSON.parse(api.ShowMessage("Совпадений: " + plan.replaceable,
            "Замена", "yesnocancel", "question"));
        if (response.status !== "ok" || response.button !== "yes") return response;
        options.dryRun = false;
        var result = JSON.parse(api.ReplaceAllText("старое", "новое", JSON.stringify(options)));
        if (!result || !result.canApply || result.replaced !== plan.replaceable)
            throw new Error(api.GetLastScriptingError());
        return api.ShowTextReport("Замена", "Заменено: " + result.replaced);
    } catch (error) {
        return api.ShowMessage(String(error.message || error), "Замена", "ok", "error");
    }
}
```

<a id="batch-example-convert"></a>

### Конвертация папки

Скрипт проверяет доступность конвертера EPUB и преобразует книги по одной. Исходники и готовые файлы сохраняются. Ошибка одного файла попадает в отчёт, и обработка продолжается со следующим.

```javascript
function Run() {
    var api = window.external;
    try {
        var formats = JSON.parse(api.GetExportFormats()).formats;
        if (("," + formats.join(",") + ",").indexOf(",epub,") < 0)
            throw new Error("Конвертер EPUB недоступен.");
        var source = "D:\\Library", target = "D:\\EPUB";
        if (!api.DirectoryExists(target) && !api.CreateDirectory(target))
            throw new Error(api.GetLastScriptingError());
        var files = JSON.parse(api.ListFiles(source, '{"filter":"*.fb2"}')).entries;
        var rows = [];
        for (var i = 0; i < files.length; ++i) {
            var output = api.CombinePath(target, files[i].name.replace(/\.fb2$/i, ".epub"));
            try {
                if (!api.ConvertFile(files[i].path, output, '{"epubVersion":"3","overwrite":false}'))
                    throw new Error(api.GetLastScriptingError());
                rows.push([files[i].name, output]);
            } catch (error) {
                rows.push([files[i].name, String(error.message || error)]);
            }
        }
        for (var offset = 0; offset < rows.length; offset += 1000) {
            var report = JSON.parse(api.ShowTable(JSON.stringify({
                title:"EPUB", columns:["Исходник", "Результат"], rows:rows.slice(offset, offset + 1000)
            })));
            if (report.status !== "ok") return report;
        }
        if (!rows.length) return api.ShowTextReport("EPUB", "FB2 не найдены.");
    } catch (error) {
        return api.ShowMessage(String(error.message || error), "EPUB", "ok", "error");
    }
}
```

<a id="batch-example-form"></a>

### Форма параметров и отчёт

Скрипт получает папку и режим обхода, затем показывает число найденных книг. При отмене формы обход не запускается.

```javascript
function Run() {
    var api = window.external;
    try {
        var form = {title:"Настройки", fields:[
            {type:"group", label:"Входные данные"},
            {type:"folder", id:"input", label:"Каталог", required:true},
            {type:"checkbox", id:"recursive", label:"Включить подкаталоги", "default":false}
        ]};
        var request = JSON.parse(api.ShowForm(JSON.stringify(form)));
        if (request.status === "cancelled") return request;
        if (request.status !== "ok" || !api.DirectoryExists(request.values.input))
            throw new Error("Выберите существующий каталог.");
        var options = {filter:"*.fb2", recursive:request.values.recursive};
        var files = JSON.parse(api.ListFiles(request.values.input, JSON.stringify(options))).entries;
        return api.ShowTextReport("Итог", "Найдено книг: " + files.length);
    } catch (error) {
        return api.ShowMessage(String(error.message || error), "Итог", "ok", "error");
    }
}
```

<!-- scripting-api-en-US -->

<a id="english-reference"></a>
<a id="reference-en-us"></a>

# FictionBook Editor Next User Script API Reference


> **Current public contract: API 1.6.0, 185 members** on `window.external`, including the indexed property `inflateBlock`. Classic FBE 2.7.9 exposed 25 members. FBE Next added 10 members to the typed COM interface and 150 to the extended dispatcher.

Scripts call the editor API through `window.external`. An ordinary `.js` runs in Microsoft JScript inside the current book’s MSHTML. A `.batch.js` controller runs in a separate JScript context and can open, process and close books. Fetch `window.document` again after switching books. The DOM represents the active visual view. `GetXMLDocument()` returns a detached XML DOM of the complete FB2/FBD, and the Source API provides its text. Structured parameters and results travel as JSON strings.

The table of contents groups all public methods by task and links directly to their entries. The examples share the same executable code across editions, including the original sample text shown by some scripts.

## Quick start

Save the first example as a UTF-8 `.js` file in the user scripts folder. Open a book, select some text, and run the file from the Scripts menu.

Check for a newer method before using it on multiple versions of the editor:

```javascript
function HasApi(name) {
    try { return window.external.HasScriptingMethod(name); }
    catch (e) { return false; }
}

function Run() {
    if (HasApi("GetSelectionText")) {
        window.external.MsgBox(window.external.GetSelectionText());
    }
}
```

Group changes made through the classic DOM API into one Undo operation:

```javascript
function Run() {
    window.external.BeginUndoUnit(document, "Нормализация разметки");
    try {
        // Make the document DOM changes here.
    } finally {
        window.external.EndUndoUnit(document);
    }
}
```

Check that a newer method is available and wrap calls that can raise COM errors in `try/catch`. Older MSHTML hosts may lack the **global `JSON` object**. Use a compatible JSON parser for strings returned by the API. Never pass book XML or arbitrary external data to `eval`.

## Contents: all 185 methods

The offline contents and alphabetical index are generated from the [category map](../localization/scripting-api-categories.json).

[FBE 2.8.6 API compatibility](#en-fbe-286-compatibility)

[Batch scripts (.batch.js) and batch processing](#en-document-controller-scripts) · [Batch script examples (.batch.js)](#en-batch-script-examples)

The method links use stable anchors that remain valid when headings change.

[General Rules](#general-rules-and-compatibility) · [Practical Scenarios](#practical-tasks-and-recipes) · [Limitations](#limitations-contracts-and-errors)

- [A. Audit Book with Report](#en-complex-report)
- [B. Non-breaking Spaces, Batch Undo and Progress](#en-complex-nbsp)
- [C. Inventory of Images with TSV Export](#en-complex-images)
- [D. Changing Book Name via XML/MSXML6](#en-complex-title)
- [E. Exporting Selected Quote](#en-complex-selection)
- [F. Backup Before Edit](#en-complex-backup)
- [G. Checking and Exporting Source](#en-complex-source-export)
- [H. Report on Selected Attachment](#en-complex-binary-report)
- [I. Safe HTML in Clipboard](#en-complex-safe-clipboard)
- [J. Processing with Preferences Saved](#en-complex-preferences)

### Practical examples of using the API

- [Batch book processing with a user interface](#en-practical-api-batch-ui)
- [Processing options form](#en-practical-api-form)
- [Table report](#en-practical-api-table)
- [Change preview](#en-practical-api-preview)
- [Text report](#en-practical-api-text)
- [Preview and confirm an edit](#en-practical-api-confirm)

## General rules and compatibility

- The public DISPIDs occupy **1–35** and **100–249**. There are no methods in the **36–99** range.
- The extended dispatcher resolves method names case-insensitively through `IDispatch`. Pass arguments by position. Named COM arguments are unsupported.
- COM `BSTR` values become JScript strings and `BOOL` values become `true` or `false`. Use syntax supported by Microsoft JScript. The examples use `var`, `try/finally`, and ordinary functions so they work without modern JavaScript syntax such as `let`, `const`, or arrow functions.
- Popup menus take **screen coordinates** `x` and `y` in pixels.
- The editor retains `IExternalHelper` and DISPIDs 1–35 for compatibility. Additional methods are exposed through `IDispatch` on the same `window.external` object. They require no separate COM registration.
- Use `BeginUndoUnit`/`EndUndoUnit` or `BeginDocumentUpdate`/`EndDocumentUpdate` to group changes into **one Undo operation**. An exception can leave earlier DOM changes applied. Always close an open group in `finally`.
- To edit the complete book XML, read it with `GetSourceText`, check the modified XML with `ValidateSourceText`, and apply it with `ApplySourceText`. Close any open `BeginDocumentUpdate` group before applying it.
- Some methods for settings, bookmarks, batch editing, progress, and diagnostics require an active script context. A call outside that context can fail with `E_UNEXPECTED`. A nested script run gets its own context, resources, and last-error state.
- Depending on the method, `false` and `null` can indicate an expected refusal or missing data. Catch COM exceptions with `try/catch`. Read `GetLastScriptingError()` immediately for details, and check `GetLastSourceDiagnostic()` after XML operations.
- The text-file API resolves relative paths against the working directory of FBE. To reach a file next to the script, use `CombinePath(GetCurrentScriptDirectory(), name)`.

### API version history

Classic set is tested against [IDL FBE 2.7.9](https://github.com/sklart/fictionbook-editor-next/blob/v2.7.9/fbe.idl).

| Version / DISPID | Available features |
| --- | --- |
| Classic FBE 2.7.9, **1–25** | Undo, formatting, basic dialogs, images and status bar. |
| FBE Next, typed COM interface, **26–35** | Current book path, tracing, localization and Source XML. |
| **1.0.0**, **100–118** | Version and capabilities check, script context, script settings, modern dialogs. |
| **1.1.0**, **119–142** | Selection and bookmarks, batch undo, progress, text files and path handling. |
| **1.2.0**, **143–146** | Current document check, logging, last API error. |
| **1.3.0**, **147–152** | Attachment information, free ID, addition/replace/deletion with undo and safe export. |
| **1.4.0**, **153–163** | Advanced dialogs, text/HTML clipboard and current script status stack. |
| **1.5.0**, **164–168** | Saving current book, Save As, independent copies and serialization without changing the document. |
| **1.6.0**, **169–246** | Document lifecycle and XML DOM, encoding, file operations, script catalog, book analysis and editing, search, conversion, forms and reports. |

> `GetProgramVersion()` reports the application version; `GetScriptingApiVersion()` — **API version**. Checking only the application number is insufficient.

> **How to run examples:** each 'Example → result' block is a standalone JS script with `function Run()`; save it in a separate `.js` and run it within FBE Next. Do not paste all functions `Run()` into one file. Examples that modify the book or create files are accompanied by warnings. Specified paths, sizes, and values are samples: real ones depend on the book and environment.

## Method reference

<!-- method-source: API version, script context, and environment -->

<a id="en-api-getscriptingapiversion"></a>

### `GetScriptingApiVersion()`

**Purpose:** Reports the version of the extended scripting interface independently of the editor release.

**Signature and parameters:** `window.external.GetScriptingApiVersion()`.

DISPID **100** · FBE Next API 1.0.0.

Takes no parameters.

**Return value:** String, in the current implementation — `"1.6.0"`.

**Behavior, limitations and errors:** Older editors may lack this method. Use `try/catch` when you need to support them.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var v = ext.GetScriptingApiVersion();
    ext.MsgBox('API скриптов: ' + v);
}
```

**Expected result:** The message box shows **“API скриптов: 1.6.0”** (Script API 1.6.0). The number identifies the scripting API.

<a id="en-api-hasscriptingmethod"></a>

### `HasScriptingMethod(name)`

**Purpose:** Checks whether a public member is available by name without invoking it.

**Signature and parameters:** `window.external.HasScriptingMethod(name)`.

DISPID **101** · FBE Next API 1.0.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `name` | Yes | String: name of the public method to check for availability. |

**Return value:** `true` or `false`.

**Behavior, limitations and errors:** Checks both the source interface and the extension. Name is case-insensitive. When working with the old FBE, if the `HasScriptingMethod` is not available, catch through `try/catch`.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var available = ext.HasScriptingMethod('GetSelectionText');
    var planned = ext.HasScriptingMethod('GetClipboardText');
    ext.MsgBox('Выделение: ' + available + '; буфер обмена: ' + planned);
}
```

**Expected result:** Both availability checks report `true` on API 1.6.0. The sample checks for the two methods without calling either of them.

<a id="en-api-getscriptingcapabilities"></a>

### `GetScriptingCapabilities()`

**Purpose:** Gets information about supported capability groups.

**Signature and parameters:** `window.external.GetScriptingCapabilities()`.

DISPID **102** · FBE Next API 1.0.0.

Takes no parameters.

**Return value:** JSON-string with `schemaVersion`, `apiVersion` and `capabilities`.

**Behavior, limitations and errors:** In version 1.6.0, the keys available are: `scriptContext`, `environment`, `scriptSettings`, `fileDialogs`, `inputBoxEx`, `selection`, `documentUpdate`, `progress`, `textFiles`, `paths`, `documentValidation`, `logging`, `scriptingErrors`, `binaryReadExport`, `binaryObjects`, `extendedDialogs`, `clipboardText`, `clipboardHtml`, `statusStack`, `documentSave`, `documentCopies`, `documentSerialization`, `documentLifecycle`, `documentXml`, `documentEncoding`, `documentController`, `fileOperations`, `scriptCatalog`, `batchScriptContext`, `editorControl`, `bookAnalysis`, `binaryAnalysis`, `textSearch`, `editorNavigation`, `bookMetadataEdit`, `structureEdit`, `conversion`, `binaryManagement`, `scriptFormsAndReports`. Unknown key should not be considered as confirmation of the capability.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var caps = ext.GetScriptingCapabilities();
    ext.MsgBox(caps);
}
```

**Expected result:** The JSON includes `"apiVersion":"1.6.0"` and a `"capabilities"` object, including `"selection":true`, `"progress":true`, and `"scriptingErrors":true`. The current response also covers binary editing, extended dialogs, the clipboard, status stacking, and saving. Later versions may add keys.

<a id="en-api-getcurrentscriptpath"></a>

### `GetCurrentScriptPath()`

**Purpose:** Returns absolute path of the executing JS file.

**Signature and parameters:** `window.external.GetCurrentScriptPath()`.

DISPID **103** · FBE Next API 1.0.0.

Takes no parameters.

**Return value:** Path string or `""` if no active context.

**Behavior, limitations and errors:** Nested launch `apiRunCmd` temporarily switches path to nested script.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var path = ext.GetCurrentScriptPath();
    ext.MsgBox(path || 'Контекст файла не определён');
}
```

**Expected result:** For example, `C:\FBE\Scripts\Check.js`. When a registered script is launched normally, its path is shown.

<a id="en-api-getcurrentscriptdirectory"></a>

### `GetCurrentScriptDirectory()`

**Purpose:** Finds the directory where the executing script resides.

**Signature and parameters:** `window.external.GetCurrentScriptDirectory()`.

DISPID **104** · FBE Next API 1.0.0.

Takes no parameters.

**Return value:** Absolute path **with trailing `\`** or `""` without context.

**Behavior, limitations and errors:** Suitable for storing related resources. Do not confuse with the working directory in FBE.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var dir = ext.GetCurrentScriptDirectory();
    ext.MsgBox('Каталог: ' + dir);
}
```

**Expected result:** For example, `C:\FBE\Scripts\` — **with trailing backslash**.

<a id="en-api-getcurrentscriptname"></a>

### `GetCurrentScriptName()`

**Purpose:** Gets the name of the executing JS file with extension but without directory.

**Signature and parameters:** `window.external.GetCurrentScriptName()`.

DISPID **105** · FBE Next API 1.0.0.

Takes no parameters.

**Return value:** String or `""` out of context.

**Behavior, limitations and errors:** Depends on the active scripting context; name of a nested script temporarily differs from the caller.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var name = ext.GetCurrentScriptName();
    ext.MsgBox(name || '(без имени)');
}
```

**Expected result:** For the file `C:\FBE\Scripts\Check.js`, output **`Check.js`**.

<a id="en-api-getcurrentscriptid"></a>

### `GetCurrentScriptId()`

**Purpose:** Retrieves the UID of an existing script from the script registry.

**Signature and parameters:** `window.external.GetCurrentScriptId()`.

DISPID **106** · FBE Next API 1.0.0.

Takes no parameters.

**Return value:** UID string; empty string for an unregistered script or out of context.

**Behavior, limitations and errors:** Does not create a new UID or scan the entire library.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var uid = ext.GetCurrentScriptId();
    ext.MsgBox(uid ? 'UID: ' + uid : 'Скрипт не зарегистрирован');
}
```

**Expected result:** UID from the script registry; for an unregistered file, «Script not registered». New UID is not created.

<a id="en-api-getscriptsrootdirectory"></a>

### `GetScriptsRootDirectory()`

**Purpose:** Returns the configured root directory for user scripts.

**Signature and parameters:** `window.external.GetScriptsRootDirectory()`.

DISPID **107** · FBE Next API 1.0.0.

Takes no parameters.

**Return value:** Absolute path.

**Behavior, limitations and errors:** Terminating separator may be present; use `CombinePath` for concatenating paths.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var root = ext.GetScriptsRootDirectory();
    ext.MsgBox('Библиотека скриптов: ' + root);
}
```

**Expected result:** Absolute path to the configured Scripts directory; it may differ across installations.

<a id="en-api-getinterfacelanguage"></a>

### `GetInterfaceLanguage()`

**Purpose:** Gets the active effective interface language.

**Signature and parameters:** `window.external.GetInterfaceLanguage()`.

DISPID **108** · FBE Next API 1.0.0.

Takes no parameters.

**Return value:** String, for example `"ru-RU"` or `"en-US"`.

**Behavior, limitations and errors:** Interface locale does not determine the book language and does not change `<lang>`.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var lang = ext.GetInterfaceLanguage();
    ext.MsgBox('Язык интерфейса: ' + lang);
}
```

**Expected result:** For example, `ru-RU` when the Russian interface is active or `en-US` when the English interface is active.

<a id="en-api-getcurrentviewmode"></a>

### `GetCurrentViewMode()`

**Purpose:** Determines the current document display mode.

**Signature and parameters:** `window.external.GetCurrentViewMode()`.

DISPID **109** · FBE Next API 1.0.0.

Takes no parameters.

**Return value:** `"design"` in Body, `"source"` in Source, or `"description"` in Description. Returns the empty string `""` when no book is open.

**Behavior, limitations and errors:** The method is available without an open book. Use `IsDocumentOpen()` to check whether a book is open independently of the view.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var mode = ext.GetCurrentViewMode();
    if (mode == 'source') ext.MsgBox('Открыт исходный XML');
    else ext.MsgBox('Текущий режим: ' + mode);
}
```

**Expected result:** In Source, the example reports that the XML source is open. In Body and Description, it displays the current view name. With no book open, the view name is empty.

<a id="en-api-isdocumentmodified"></a>

### `IsDocumentModified()`

**Purpose:** Checks for unsaved changes in the current document.

**Signature and parameters:** `window.external.IsDocumentModified()`.

DISPID **110** · FBE Next API 1.0.0.

Takes no parameters.

**Return value:** `true` or `false`.

**Behavior, limitations and errors:** Considers changes in the Body, Description, and unsaved Source text.

See also · [`SaveDocument()`](#en-api-savedocument), [`GetDocumentInfo()`](#en-api-getdocumentinfo).

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var modified = ext.IsDocumentModified();
    ext.MsgBox(modified ? 'Есть несохранённые изменения' : 'Изменений нет');
}
```

**Expected result:** After saving the book — «No changes»; after editing without saving — «Unsaved changes exist».

<!-- method-source: Document file and general information -->

<a id="en-getdocumentfilepath"></a>

<a id="en-api-getdocumentfilepath"></a>

### `GetDocumentFilePath()`

**Purpose:** Returns the absolute normalized path to the file of the current book.

**Signature and parameters:** `window.external.GetDocumentFilePath()`.

DISPID **26** · FBE Next, typed COM interface.

Takes no parameters.

**Return value:** Path string or `""` for a book that has not been saved yet or where normalization is impossible.

**Behavior, limitations and errors:** Reading the path does not save the book. For a new book, a blank string may be possible; archive paths are interpreted with respect to the current container.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var path = ext.GetDocumentFilePath();
    ext.MsgBox(path || 'Книга ещё не сохранена');
}
```

**Expected result:** For example, `D:\Книги\Повесть.fb2`; for a new book — «The book has not yet been saved».

<a id="en-getdocumentfilename"></a>

<a id="en-api-getdocumentfilename"></a>

### `GetDocumentFileName()`

**Purpose:** Returns the name of the current file with the extension, without the directory path.

**Signature and parameters:** `window.external.GetDocumentFileName()`.

DISPID **27** · FBE Next, typed COM interface.

Takes no parameters.

**Return value:** The file name string is `""` until the first save.

**Behavior, limitations and errors:** Returns the name without the directory path. For choosing the FB2/FBD type within ZIP/RAR containers, the container extensions are insufficient.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var file = ext.GetDocumentFileName();
    ext.MsgBox(file || '(имени пока нет)');
}
```

**Expected result:** If opened `D:\Книги\Повесть.fb2`, the output is **`Повесть.fb2`**.

<a id="en-getdocumentdirectory"></a>

<a id="en-api-getdocumentdirectory"></a>

### `GetDocumentDirectory()`

**Purpose:** Gets the directory of the current document.

**Signature and parameters:** `window.external.GetDocumentDirectory()`.

DISPID **28** · FBE Next, typed COM interface.

Takes no parameters.

**Return value:** The directory path string is `\` until the first save; `""` does not include a trailing slash; for a new document, save is required.

**Behavior, limitations and errors:** Use for creating reports next to the book, ensuring the book is saved first.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var dir = ext.GetDocumentDirectory();
    ext.MsgBox(dir || 'Сначала сохраните книгу');
}
```

**Expected result:** For example, `D:\Книги` without a trailing slash; for a new document, save is required.

<a id="en-getstylepath"></a>

<a id="en-api-getstylepath"></a>

### `GetStylePath()`

**Purpose:** Returns the path to the installed FBE application.

**Signature and parameters:** `window.external.GetStylePath()`.

DISPID **5** · Classic FBE (2.7.9).

Takes no parameters.

**Return value:** An absolute path string, usually without a trailing `\`.

**Behavior, limitations and errors:** This is the application location, not the directory of the current script.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var dir = ext.GetStylePath();
    ext.MsgBox('Каталог FBE: ' + dir);
}
```

**Expected result:** For example, `C:\Program Files (x86)\FictionBook Editor Next`; this is not the path to the opened document.

<a id="en-getprogramversion"></a>

<a id="en-api-getprogramversion"></a>

### `GetProgramVersion()`

**Purpose:** Determines the version of the running editor.

**Signature and parameters:** `window.external.GetProgramVersion()`.

DISPID **22** · Classic FBE (2.7.9).

Takes no parameters.

**Return value:** A version string, such as `"3.0.12"`, for the installed editor release.

**Behavior, limitations and errors:** Do not use `GetScriptingApiVersion` instead to check for new method availability.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    ext.MsgBox('Версия приложения: ' + ext.GetProgramVersion());
}
```

**Expected result:** The message shows the editor version, for example `3.0.9`. The number depends on the installed release.

<a id="en-getuuid"></a>

<a id="en-api-getuuid"></a>

### `GetUUID()`

**Purpose:** Generates a new UUID.

**Signature and parameters:** `window.external.GetUUID()`.

DISPID **8** · Classic FBE (2.7.9).

Takes no parameters.

**Return value:** UUID in uppercase without curly braces.

**Behavior, limitations and errors:** Generating a UUID neither creates nor reserves a file. To prevent overwriting an existing file, pass `false` to the file-writing method.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var id = ext.GetUUID();
    ext.MsgBox('UUID: ' + id);
}
```

**Expected result:** For example, `E89CE0E8-38D7-4FA4-9052-1CD9650C6D2F`; a new value is created with each call.

<a id="en-getnbsp"></a>

<a id="en-api-getnbsp"></a>

### `GetNBSP()`

**Purpose:** Gets the non-breaking space used to read and edit book text.

**Signature and parameters:** `window.external.GetNBSP()`.

DISPID **19** · Classic FBE (2.7.9).

Takes no parameters.

**Return value:** A string containing the single character U+00A0.

**Behavior, limitations and errors:** This is the character in DOM text nodes and FB2 across all display marker settings. Use `&nbsp;` as the HTML form of U+00A0 when working with `innerHTML`. Portable scripts can get the character through this method and choose its HTML form based on its character code.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var nbsp = ext.GetNBSP();
    ext.MsgBox('Иван' + nbsp + 'Иванов; код символа: ' + nbsp.charCodeAt(0));
}
```

**Expected result:** A non-breaking space with character code **160** appears between the words.

<a id="en-isfastmode"></a>

<a id="en-api-isfastmode"></a>

### `IsFastMode()`

**Purpose:** Determines whether the fast mode is enabled.

**Signature and parameters:** `window.external.IsFastMode()`.

DISPID **15** · Classic FBE (2.7.9).

Takes no parameters.

**Return value:** `true` or `false`.

**Behavior, limitations and errors:** Reads the current mode but does not switch it or launch the book processing.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    ext.MsgBox(ext.IsFastMode() ? 'Быстрый режим включён' : 'Обычный режим');
}
```

**Expected result:** One of the two specified strings depending on the current setting.

<a id="en-getviewwidth"></a>

<a id="en-api-getviewwidth"></a>

### `GetViewWidth()`

**Purpose:** Returns the last known width of the editor's view in pixels.

**Signature and parameters:** `window.external.GetViewWidth()`.

DISPID **20** · Classic FBE (2.7.9).

Takes no parameters.

**Return value:** Integer number of pixels.

**Behavior, limitations and errors:** Returns the saved width of the scrollable area by the editor in pixels; the call does not measure the DOM or process the UI queue.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var pixels = ext.GetViewWidth();
    ext.MsgBox('Ширина рабочей области: ' + pixels + ' px');
}
```

**Expected result:** Number of pixels, for example **`980 px`**; changes when the editor's size changes.

<a id="en-getviewheight"></a>

<a id="en-api-getviewheight"></a>

### `GetViewHeight()`

**Purpose:** Returns the last known height of the editor's view in pixels.

**Signature and parameters:** `window.external.GetViewHeight()`.

DISPID **21** · Classic FBE (2.7.9).

Takes no parameters.

**Return value:** Integer number of pixels.

**Behavior, limitations and errors:** Returns the saved height of the scrollable area by the editor in pixels; the value is updated when UI changes are processed.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var pixels = ext.GetViewHeight();
    ext.MsgBox('Высота рабочей области: ' + pixels + ' px');
}
```

**Expected result:** Number of pixels, for example **`640 px`**; depends on the window size and panels.

<!-- method-source: DOM editing, Undo, and XML source -->

<a id="en-beginundounit"></a>

<a id="en-api-beginundounit"></a>

### `BeginUndoUnit(document, action)`

**Purpose:** Begins a named group of Undo for DOM visual changes in the editor.

**Signature and parameters:** `window.external.BeginUndoUnit(document, action)`.

DISPID **1** · Classic FBE (2.7.9).

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `document` | Yes | MSHTML DOM document of the current representation. |
| `action` | Yes | String: operation name in the Undo history. |

**Return value:** The result is not used.

**Behavior, limitations and errors:** Pass the MSHTML DOM document as `document`. The group belongs to the visual DOM undo history in Body and Description. It does not include edits to the source text in Scintilla (Source view). Close the group in `finally`.

**Example and result**

**Condition:** Only Design/Editable DOM; the example **changes** the open document.

```javascript
function FirstTextParagraph(root) {
    if (!root) return null;
    var paragraphs = root.getElementsByTagName('P');
    for (var i = 0; i < paragraphs.length; i++) {
        if (paragraphs[i].parentNode.className == 'section' &&
            /\S/.test(paragraphs[i].innerText)) return paragraphs[i];
    }
    return null;
}
function Run() {
    var ext = window.external;
    var root = document.getElementById('fbw_body');
    if (!root) { ext.MsgBox('Переключитесь в режим редактирования'); return; }
    var p = FirstTextParagraph(root);
    if (!p) { ext.MsgBox('Абзацев нет'); return; }
    ext.BeginUndoUnit(document, 'Пометить первый абзац');
    try { ext.SetStyleEx(document, p, 'subtitle'); }
    finally { ext.EndUndoUnit(document); }
    ext.MsgBox('Пометка поставлена. При необходимости нажмите Ctrl+Z.');
}
```

**Expected result:** The first paragraph receives the class `subtitle`; edits are grouped into **one Undo**. Do not run on the working book without necessity.

<a id="en-endundounit"></a>

<a id="en-api-endundounit"></a>

### `EndUndoUnit(document)`

**Purpose:** Closes the previously started undo group.

**Signature and parameters:** `window.external.EndUndoUnit(document)`.

DISPID **2** · Classic FBE (2.7.9).

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `document` | Yes | MSHTML DOM document of the current representation. |

**Return value:** The result is not used.

**Behavior, limitations and errors:** Pass the same MSHTML `document` object as in `BeginUndoUnit`. This closes a group in the visual DOM undo history and does not end an undo action in Scintilla (Source view).

**Example and result**

**Condition:** Modifies the DOM; run in a test book.

```javascript
function FirstTextParagraph(root) {
    if (!root) return null;
    var paragraphs = root.getElementsByTagName('P');
    for (var i = 0; i < paragraphs.length; i++) {
        if (paragraphs[i].parentNode.className == 'section' &&
            /\S/.test(paragraphs[i].innerText)) return paragraphs[i];
    }
    return null;
}
function Run() {
    var ext = window.external;
    var root = document.getElementById('fbw_body');
    if (!root) return;
    var p = FirstTextParagraph(root);
    if (!p) return;
    ext.BeginUndoUnit(document, 'Поставить пометку');
    try { p.appendChild(document.createTextNode(' [демо]')); }
    finally { ext.EndUndoUnit(document); }
    ext.MsgBox('Группа закрыта, Ctrl+Z отменит пометку.');
}
```

**Expected result:** At the end of the first paragraph, the text **` [демо]`** appears; the undo group is closed even on exception, and the change can be undone.

<a id="en-inflateblock"></a>

<a id="en-api-inflateblock"></a>

### `inflateBlock(element)`

**Purpose:** Indexed COM-property of the block element display.

**Signature and parameters:** `window.external.inflateBlock(element)`.

DISPID **3** · Classic FBE (2.7.9).

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `element` | Yes | DOM element MSHTML to which the operation is applied. |

**Return value:** When reading — `true`/`false`; also supports property writing.

**Behavior, limitations and errors:** Used for compatibility with classic FBE. The syntax of indexed COM-property recording depends on JScript/COM; for bulk inclusion use `InflateParagraphs`.

**Example and result**

**Condition:** In the editor, there should be at least one paragraph; for bulk work, prefer `InflateParagraphs`.

```javascript
function FirstTextParagraph(root) {
    if (!root) return null;
    var paragraphs = root.getElementsByTagName('P');
    for (var i = 0; i < paragraphs.length; i++) {
        if (paragraphs[i].parentNode.className == 'section' &&
            /\S/.test(paragraphs[i].innerText)) return paragraphs[i];
    }
    return null;
}
function Run() {
    var ext = window.external;
    var root = document.getElementById('fbw_body');
    if (!root) return;
    var p = FirstTextParagraph(root);
    if (!p) return;
    var before = ext.inflateBlock(p);
    ext.inflateBlock(p) = true; // Only Microsoft JScript + COM, not Node.js!
    var after = ext.inflateBlock(p);
    ext.MsgBox('До: ' + before + '; после: ' + after);
}
```

**Expected result:** After assignment, the value becomes **`true`**. Recording `ext.inflateBlock(p) = true` is a valid special syntax for indexed COM-property in Microsoft JScript; ordinary JS parser rejects it.

<a id="en-inflateparagraphs"></a>

<a id="en-api-inflateparagraphs"></a>

### `InflateParagraphs(element)`

**Purpose:** Includes `inflateBlock` for nested elements `P` within the specified container.

**Signature and parameters:** `window.external.InflateParagraphs(element)`.

DISPID **7** · Classic FBE (2.7.9).

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `element` | Yes | DOM element MSHTML to which the operation is applied. |

**Return value:** The result is not used.

**Behavior, limitations and errors:** Works with live DOM; for a single undoable operation, wrap the edit with `BeginUndoUnit` / `EndUndoUnit`.

**Example and result**

```javascript
function FirstTextParagraph(root) {
    if (!root) return null;
    var paragraphs = root.getElementsByTagName('P');
    for (var i = 0; i < paragraphs.length; i++) {
        if (paragraphs[i].parentNode.className == 'section' &&
            /\S/.test(paragraphs[i].innerText)) return paragraphs[i];
    }
    return null;
}
function Run() {
    var ext = window.external;
    var root = document.getElementById('fbw_body');
    if (!root) return;
    var p = FirstTextParagraph(root);
    if (!p) return;
    ext.InflateParagraphs(root);
    ext.MsgBox('Первый P развёрнут: ' + ext.inflateBlock(p));
}
```

**Expected result:** Upon successful operation, the output is **«First P inflated: true»**. The method is applied to all `P` within the passed container.

<a id="en-setstyleex"></a>

<a id="en-api-setstyleex"></a>

### `SetStyleEx(document, element, style)`

**Purpose:** Sets a CSS class to the element (attribute `class`).

**Signature and parameters:** `window.external.SetStyleEx(document, element, style)`.

DISPID **16** · Classic FBE (2.7.9).

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `document` | Yes | MSHTML DOM document of the current representation. |
| `element` | Yes | DOM element MSHTML to which the operation is applied. |
| `style` | Yes | String: name of the CSS class FBE. |

**Return value:** The result is not used.

**Behavior, limitations and errors:** First argument retained for compatibility with historical contract.

**Example and result**

**Condition:** Changes the formatting of the book; try in a copy first.

```javascript
function FirstTextParagraph(root) {
    if (!root) return null;
    var paragraphs = root.getElementsByTagName('P');
    for (var i = 0; i < paragraphs.length; i++) {
        if (paragraphs[i].parentNode.className == 'section' &&
            /\S/.test(paragraphs[i].innerText)) return paragraphs[i];
    }
    return null;
}
function Run() {
    var ext = window.external;
    var root = document.getElementById('fbw_body');
    if (!root) return;
    var p = FirstTextParagraph(root);
    if (!p) return;
    ext.BeginUndoUnit(document, 'Сделать подзаголовком');
    try { ext.SetStyleEx(document, p, 'subtitle'); }
    finally { ext.EndUndoUnit(document); }
    ext.MsgBox('Новый class: ' + p.className);
}
```

**Expected result:** First paragraph receives the class **`subtitle`**. Reparenting can be undone with standard Undo.

<a id="en-api-begindocumentupdate"></a>

### `BeginDocumentUpdate(action, optionsJson)`

**Purpose:** Starts batch editing, returning an undo token.

**Signature and parameters:** `window.external.BeginDocumentUpdate(action, optionsJson)`.

DISPID **125** · FBE Next API 1.1.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `action` | Yes | String: operation name in the Undo history. |
| `optionsJson` | Yes | JSON string with operation parameters; fields, default values, and limitations are described below. |

**Return value:** String-token.

**Behavior, limitations and errors:** `optionsJson`: `"{}"` or `"{\"suspendRedraw\":true}"`. The latter temporarily suspends redrawing. Nested groups can be closed in reverse order. **This is not a transactional rollback of changes**.

**Example and result**

**Condition:** For old FBE, requires API 1.1+. Modifies DOM.

```javascript
function FirstTextParagraph(root) {
    if (!root) return null;
    var paragraphs = root.getElementsByTagName('P');
    for (var i = 0; i < paragraphs.length; i++) {
        if (paragraphs[i].parentNode.className == 'section' &&
            /\S/.test(paragraphs[i].innerText)) return paragraphs[i];
    }
    return null;
}
function Run() {
    var ext = window.external;
    var root = document.getElementById('fbw_body');
    if (!root) return;
    var p = FirstTextParagraph(root);
    if (!p) return;
    var token = ext.BeginDocumentUpdate('Отметить абзац', '{"suspendRedraw":true}');
    try { ext.SetStyleEx(document, p, 'subtitle'); }
    finally { ext.EndDocumentUpdate(token); }
    ext.MsgBox('Пакет завершён; история Undo сохранена');
}
```

**Expected result:** The first paragraph gets the `subtitle` class. The operation creates **one Undo unit**, and redraw is restored afterward.

<a id="en-api-enddocumentupdate"></a>

### `EndDocumentUpdate(token)`

**Purpose:** Ends the current script's last open batch operation.

**Signature and parameters:** `window.external.EndDocumentUpdate(token)`.

DISPID **126** · FBE Next API 1.1.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `token` | Yes | String: opaque token obtained by the corresponding method in this context. |

**Return value:** `true` on success.

**Behavior, limitations and errors:** On incorrect closure order, foreign, or outdated token, an error occurs. Redrawing is restored and the context is terminated on failure.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var token = ext.BeginDocumentUpdate('Пустой демонстрационный пакет', '{}');
    try { ext.SetStatusBarText('Пакет открыт'); }
    finally {
        var closed = ext.EndDocumentUpdate(token);
        ext.MsgBox('EndDocumentUpdate: ' + closed);
    }
}
```

**Expected result:** Shows **EndDocumentUpdate: true**; group is closed. Since the DOM did not change, no useful Undo is created.

<a id="en-работа-с-исходным-xml-документа"></a>

<a id="en-api-getsourcetext"></a>

### `GetSourceText()`

**Purpose:** Reads the **complete current XML** of the FB2/FBD book, including `description` and every `body` and `binary` element.

**Signature and parameters:** `window.external.GetSourceText()`.

DISPID **32** · FBE Next, typed COM interface.

Takes no parameters.

**Return value:** string XML.

**Behavior, limitations and errors:** In Source, it includes even changes that have not yet been applied, without switching the editor mode. Large binary attachments significantly increase memory and the size of the string.

See also · [`GetXML()`](#en-api-getxml), [`GetXMLDocument()`](#en-api-getxmldocument), [`ApplySourceText()`](#en-api-applysourcetext), [`SerializeCurrentDocument()`](#en-api-serializecurrentdocument).

**Example and result**

**Condition:** Large attachments significantly increase the returned string.

```javascript
function Run() {
    var ext = window.external;
    var xml = ext.GetSourceText();
    ext.MsgBox('Символов в XML: ' + xml.length +
               '; есть description: ' + (xml.indexOf('<description') >= 0));
}
```

**Expected result:** Outputs the full XML length and the presence of `description` (usually **`true`**). The book remains unchanged.

<a id="en-api-validatesourcetext"></a>

### `ValidateSourceText(xml)`

**Purpose:** Validates the full XML FB2/FBD using the editor's built-in validation mechanism before changing the book.

**Signature and parameters:** `window.external.ValidateSourceText(xml)`.

DISPID **33** · FBE Next, typed COM interface.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `xml` | Yes | String: full XML FB2/FBD. |

**Return value:** `true` for valid XML, otherwise `false`.

**Behavior, limitations and errors:** Requires an open book. Use `ValidateXML()` to validate XML when no book is open. On failure, see `GetLastSourceDiagnostic()`.

See also · [`ValidateXML()`](#en-api-validatexml), [`ValidateCurrentDocument()`](#en-api-validatecurrentdocument), [`SetXML()`](#en-api-setxml).

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var valid = ext.ValidateSourceText('Это не XML');
    ext.MsgBox('Проверка: ' + valid);
}
```

**Expected result:** Guaranteed negative example: **"Validation: false"**. The open book remains unchanged.

<a id="en-api-getlastsourcediagnostic"></a>

### `GetLastSourceDiagnostic()`

**Purpose:** Gets details of the last Source XML operation.

**Signature and parameters:** `window.external.GetLastSourceDiagnostic()`.

DISPID **34** · FBE Next, typed COM interface.

Takes no parameters.

**Return value:** JSON string with fields `valid`, `message`, `line`, `column`.

**Behavior, limitations and errors:** This is a separate Source API diagnostic, not to be confused with `GetLastScriptingError()`. Global `JSON` is not available in all MSHTML modes.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    ext.ValidateSourceText('Это не XML');
    var json = ext.GetLastSourceDiagnostic();
    ext.MsgBox(json);
}
```

**Expected result:** JSON with **`"valid":false`**, error message and `line`/`column` coordinates. Message depends on the default parser.

<a id="en-api-applysourcetext"></a>

### `ApplySourceText(xml, action)`

**Purpose:** Revalidates and applies the entire XML, creating one Undo/Redo operation named `action`.

**Signature and parameters:** `window.external.ApplySourceText(xml, action)`.

DISPID **35** · FBE Next, typed COM interface.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `xml` | Yes | String: full XML FB2/FBD. |
| `action` | Yes | String: operation name in the Undo history. |

**Return value:** Returns `true` on success, `false` on failure.

**Behavior, limitations and errors:** Leaves invalid XML document unchanged. Do not call within an open `BeginDocumentUpdate` group.

See also · [`SetXML()`](#en-api-setxml), [`SetXMLDocument()`](#en-api-setxmldocument), [`GetSourceText()`](#en-api-getsourcetext), [`ValidateSourceText()`](#en-api-validatesourcetext).

**Example and result**

**Condition:** This is a **literal string substitution**; for real structural changes, prefer an XML-aware approach such as Scenario G (#complex-title). Do not use within `BeginDocumentUpdate`.

```javascript
function Run() {
    var ext = window.external;
    var xml = ext.GetSourceText();
    var from = '<book-title>Черновик</book-title>';
    var to = '<book-title>Готово</book-title>';
    if (xml.indexOf(from) < 0) { ext.MsgBox('Нет точного совпадения'); return; }
    var changed = xml.replace(from, to);
    if (!ext.AskYesNo('Заменить название Черновик на Готово?')) return;
    if (!ext.ValidateSourceText(changed)) {
        ext.MsgBox(ext.GetLastSourceDiagnostic()); return;
    }
    var ok = ext.ApplySourceText(changed, 'Переименовать книгу');
    ext.MsgBox('Применение XML: ' + ok);
}
```

**Expected result:** For a book with precisely specified markup, changes the title to **"Ready"** and adds **one Undo**. Does nothing if there is no match or if the undo is cancelled.

<a id="en-api-validatecurrentdocument"></a>

### `ValidateCurrentDocument(optionsJson)`

**Purpose:** Performs a default validation of the current FB2/FBD document **without passing the entire XML to JScript**.

**Signature and parameters:** `window.external.ValidateCurrentDocument(optionsJson)`.

DISPID **143** · FBE Next API 1.2.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `optionsJson` | Yes | JSON string with operation parameters; fields, default values, and limitations are described below. |

**Return value:** JSON string with `schemaVersion`, `status`, `valid`, `diagnosticsComplete`, `errors`, `warnings`.

**Behavior, limitations and errors:** Parameter is required and currently must be a string `"{}"` (can include spaces). In Source, checks unsaved text; in Design/Description, checks detached DOM/stream. Does not change Undo/Redo, selection, mode and dirty-state. For structural validation of FBD, it follows its own contract.

See also · [`ValidateDocument()`](#en-api-validatedocument), [`ValidateXML()`](#en-api-validatexml), [`ValidateXMLDocument()`](#en-api-validatexmldocument).

**Example and result**

**Condition:** Does not affect dirty-state, selection, and Undo; in Source, considers unsaved changes.

```javascript
function Run() {
    var ext = window.external;
    var json = ext.ValidateCurrentDocument('{}');
    ext.MsgBox(json);
}
```

**Expected result:** For a correct FB2, for example: `{"schemaVersion":1,"status":"ok","valid":true,"diagnosticsComplete":true,"errors":[],"warnings":[]}`. On error, `valid:false` and details about the first error.

<!-- method-source: Selection and bookmarks -->

<a id="en-api-createselectionbookmark"></a>

### `CreateSelectionBookmark()`

**Purpose:** Saves the state of the current selection or cursor.

**Signature and parameters:** `window.external.CreateSelectionBookmark()`.

DISPID **119** · FBE Next API 1.1.0.

Takes no parameters.

**Return value:** Opaque string token.

**Behavior, limitations and errors:** Up to 128 bookmarks per context. The bookmark lives only during the current script; do not save it in settings.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var mark = ext.CreateSelectionBookmark();
    ext.MsgBox('Закладка создана: ' + (mark.length > 0));
    ext.ReleaseSelectionBookmark(mark);
}
```

**Expected result:** Outputs **`true`**; the token has no useful user-readable text representation and lives until the end of the script run.

<a id="en-api-restoreselectionbookmark"></a>

### `RestoreSelectionBookmark(token)`

**Purpose:** Restores caret/selection to saved state, if still valid.

**Signature and parameters:** `window.external.RestoreSelectionBookmark(token)`.

DISPID **120** · FBE Next API 1.1.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `token` | Yes | String: opaque token obtained by the corresponding method in this context. |

**Return value:** `true` on successful restoration, otherwise `false`.

**Behavior, limitations and errors:** The method leaves the active view unchanged. Switching documents, a change to the MSHTML revision, editing Source, or changing the relevant Description field values can invalidate the bookmark.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var mark = ext.CreateSelectionBookmark();
    try {
        var restored = ext.RestoreSelectionBookmark(mark);
        ext.MsgBox('Восстановлено: ' + restored);
    } finally { ext.ReleaseSelectionBookmark(mark); }
}
```

**Expected result:** If the document and view remain the same between calls, the sample shows **“Восстановлено: true”** (restored). An invalidated bookmark returns `false`.

<a id="en-api-releaseselectionbookmark"></a>

### `ReleaseSelectionBookmark(token)`

**Purpose:** Explicitly releases a saved selection bookmark.

**Signature and parameters:** `window.external.ReleaseSelectionBookmark(token)`.

DISPID **121** · FBE Next API 1.1.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `token` | Yes | String: opaque token obtained by the corresponding method in this context. |

**Return value:** `true` if released, or `false` if the bookmark is unknown or has already been released.

**Behavior, limitations and errors:** Any remaining bookmarks are released when the script context ends.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var mark = ext.CreateSelectionBookmark();
    var first = ext.ReleaseSelectionBookmark(mark);
    var second = ext.ReleaseSelectionBookmark(mark);
    ext.MsgBox('Первый вызов: ' + first + '; повторный: ' + second);
}
```

**Expected result:** **"First call: true; subsequent: false"**. This allows checking the release of a temporary resource.

<a id="en-api-getselectiontext"></a>

### `GetSelectionText()`

**Purpose:** Gets the plain text selection.

**Signature and parameters:** `window.external.GetSelectionText()`.

DISPID **122** · FBE Next API 1.1.0.

Takes no parameters.

**Return value:** Line, `""` when there is no text selection.

**Behavior, limitations and errors:** Works with Body, Source and Description field selections. In Source view, it reads only the selected range in Scintilla, not the full XML.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var selected = ext.GetSelectionText();
    ext.MsgBox(selected ? 'Выделено: ' + selected : 'Текст не выделен');
}
```

**Expected result:** If the word "Moscow" is selected, the output is **"Selected: Moscow"**; if there is no text selection, the corresponding message is displayed.

<a id="en-api-getselectionhtml"></a>

### `GetSelectionHtml()`

**Purpose:** Gets the HTML representation of the selection.

**Signature and parameters:** `window.external.GetSelectionHtml()`.

DISPID **123** · FBE Next API 1.1.0.

Takes no parameters.

**Return value:** HTML string.

**Behavior, limitations and errors:** For Source view, the result contains HTML-escaped selected source text. Also supports control-selection.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var html = ext.GetSelectionHtml();
    ext.MsgBox(html || '(нет HTML-выделения)');
}
```

**Expected result:** For the selected formatted fragment, the HTML output is displayed, for example with tags `<EM>`/`<STRONG>`; in Source view — XML-escaped text.

<a id="en-api-getselectioninfo"></a>

### `GetSelectionInfo()`

**Purpose:** Describes the type and amount of the current selection without transferring its content.

**Signature and parameters:** `window.external.GetSelectionInfo()`.

DISPID **124** · FBE Next API 1.1.0.

Takes no parameters.

**Return value:** JSON string with `schemaVersion`, `view`, `type`, `textLength`, `controlCount`.

**Behavior, limitations and errors:** `view`: `design`, `description`, `source`; `type`: `text`, `control`, `none`, length measured in UTF-16 units, including pairs for supplementary characters.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var json = ext.GetSelectionInfo();
    ext.MsgBox(json);
}
```

**Expected result:** For six selected letters in Design view — JSON similar to `{"schemaVersion":1,"view":"design","type":"text","textLength":6,"controlCount":0}`. The book remains unchanged.

<!-- method-source: Dialogs and user input -->

<a id="en-msgbox"></a>

<a id="en-api-msgbox"></a>

### `MsgBox(message)`

**Purpose:** Displays an informational window with one 'OK' button.

**Signature and parameters:** `window.external.MsgBox(message)`.

DISPID **9** · Classic FBE (2.7.9).

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `message` | Yes | message string. |

**Return value:** The result is not used.

**Behavior, limitations and errors:** Modal message pauses execution until closed. Use `ShowMessage` for selecting multiple options and explicit cancellation status.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    ext.MsgBox('Проверка выполнена: найдено 3 совпадения.');
}
```

**Expected result:** Will display a modal information window with the provided text and OK button.

<a id="en-askyesno"></a>

<a id="en-api-askyesno"></a>

### `AskYesNo(message)`

**Purpose:** Asks the user for a Yes or No response.

**Signature and parameters:** `window.external.AskYesNo(message)`.

DISPID **10** · Classic FBE (2.7.9).

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `message` | Yes | message string. |

**Return value:** `true` will only be performed on Yes selection.

**Behavior, limitations and errors:** Perform action only if the result of `true`. Use `ShowMessage` with `yesnocancel` for separate cancellation status.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var accepted = ext.AskYesNo('Создать отчёт?');
    ext.MsgBox(accepted ? 'Пользователь согласился' : 'Пользователь отказался');
}
```

**Expected result:** Pressing **Yes** returns `true`, **No** — `false`; second dialog will show.

<a id="en-inputbox"></a>

<a id="en-api-inputbox"></a>

### `InputBox(prompt, title, value)`

**Purpose:** Displays the old input text window.

**Signature and parameters:** `window.external.InputBox(prompt, title, value)`.

DISPID **23** · Classic FBE (2.7.9).

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `prompt` | Yes | Prompt string. |
| `title` | Yes | Title string. |
| `value` | Yes | Value string: initial text or new value. |

**Return value:** Entered string after confirmation; on cancel — `""`.

**Behavior, limitations and errors:** To distinguish between cancel and empty string confirmation, immediately call `GetModalResult()`.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var text = ext.InputBox('Введите автора', 'Метаданные', 'А. Пушкин');
    var ok = (ext.GetModalResult() == 6);
    ext.MsgBox(ok ? 'Введено: ' + text : 'Ввод отменён');
}
```

**Expected result:** If the confirmation is pressed without changing the field: **«Input: A. Pushkin»**. On cancel: **«Input cancelled»**.

<a id="en-getmodalresult"></a>

<a id="en-api-getmodalresult"></a>

### `GetModalResult()`

**Purpose:** Returns the code of the last dialog `InputBox`.

**Signature and parameters:** `window.external.GetModalResult()`.

DISPID **24** · Classic FBE (2.7.9).

Takes no parameters.

**Return value:** Numerical code: `6` (`IDYES`) for confirmation, usually `2` (`IDCANCEL`) for cancellation.

**Behavior, limitations and errors:** This is the state of the old InputBox; the new `InputBoxEx` does not affect it.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var answer = ext.InputBox('Введите число', 'Проверка', '10');
    var code = ext.GetModalResult();
    ext.MsgBox('Код диалога: ' + code);
}
```

**Expected result:** For confirmation — `6` (`IDYES`), for cancellation usually `2` (`IDCANCEL`).

<a id="en-api-selectopenfile"></a>

### `SelectOpenFile(optionsJson)`

**Purpose:** Opens a system file selection dialog for choosing an existing file or multiple files.

**Signature and parameters:** `window.external.SelectOpenFile(optionsJson)`.

DISPID **115** · FBE Next API 1.0.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `optionsJson` | Yes | JSON string with operation parameters; fields, default values, and limitations are described below. |

**Return value:** JSON-string `{"status":"ok","path":"..."}` or with `paths`, on cancel `{"status":"cancelled"}`.

**Behavior, limitations and errors:** Options: `title`, `initialDirectory`, `initialFileName`, `defaultExtension`, `multiSelect`, `filters`. Selection does not open a book in the editor.

**Example and result**

**Condition:** Method only selects the path, **does not open a book** in FBE.

```javascript
function Run() {
    var ext = window.external;
    var json = ext.SelectOpenFile(
        '{"title":"Открыть FB2","filters":[{"name":"Книги FB2","pattern":"*.fb2"}]}');
    ext.MsgBox(json);
}
```

**Expected result:** After selecting a book — JSON similar to `{"status":"ok","path":"D:\\Books\\Book.fb2"}`; on closing the window — `{"status":"cancelled"}`.

<a id="en-api-selectsavefile"></a>

### `SelectSaveFile([title[, initialFolder[, filter[, fileName]]]])`

**Purpose:** Prompts the user to select a path for saving a file.

**Signature and parameters:** `window.external.SelectSaveFile([title[, initialFolder[, filter[, fileName]]]])` for positional strings. The `window.external.SelectSaveFile(optionsJson)` call accepts a JSON options object as a string.

DISPID **116** · FBE Next API 1.0.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `optionsJson` | Yes | JSON string with operation parameters; fields, default values, and limitations are described below. |

**Return value:** JSON-string with `status` and `path` (or `status:"cancelled"`).

**Behavior, limitations and errors:** Does not save the file itself. When there is an existing file, the user must confirm overwriting. `multiSelect:true` is not supported.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var json = ext.SelectSaveFile(
        '{"title":"Куда сохранить отчёт","defaultExtension":"txt"}');
    ext.MsgBox(json);
}
```

**Expected result:** After choosing the path — `status:"ok"` and `path`; on cancel — `status:"cancelled"`. No file is created yet.

<a id="en-api-selectfolder"></a>

### `SelectFolder([title[, initialFolder]])`

**Purpose:** Chooses an existing directory or multiple directories.

**Signature and parameters:** `window.external.SelectFolder([title[, initialFolder]])` for positional strings. The `window.external.SelectFolder(optionsJson)` call accepts a JSON options object as a string.

DISPID **117** · FBE Next API 1.0.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `optionsJson` | Yes | JSON string with operation parameters; fields, default values, and limitations are described below. |

**Return value:** JSON-string with `status` and `path`/`paths`.

**Behavior, limitations and errors:** Supports `multiSelect`. Field `filters` is not allowed for directories.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var json = ext.SelectFolder('{"title":"Каталог для отчётов"}');
    ext.MsgBox(json);
}
```

**Expected result:** When choosing a folder — JSON with `status:"ok"` and field `path`, on cancel — `{"status":"cancelled"}`.

<a id="en-api-inputboxex"></a>

### `InputBoxEx(optionsJson)`

**Purpose:** Opens a text input dialog that reports confirmation and cancellation separately.

**Signature and parameters:** `window.external.InputBoxEx(optionsJson)`.

DISPID **118** · FBE Next API 1.0.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `optionsJson` | Yes | JSON string with operation parameters; fields, default values, and limitations are described below. |

**Return value:** JSON-string: `{"accepted":true,"value":"..."}` or `{"accepted":false,"value":""}`.

**Behavior, limitations and errors:** String fields `title`, `prompt`, `value` are optional. On error, returns `status:"error"`, `code`, `hresult`, `message`. Old `GetModalResult()` remains unchanged.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var json = ext.InputBoxEx(
        '{"title":"Подпись","prompt":"Введите имя","value":"Михаил"}');
    ext.MsgBox(json);
}
```

**Expected result:** On OK without changes — `{"accepted":true,"value":"Михаил"}`; on cancel — `{"accepted":false,"value":""}`. State of old `GetModalResult()` remains unchanged.

<!-- method-source: Book metadata and genres -->

<a id="en-genrepopup"></a>

<a id="en-api-genrepopup"></a>

### `GenrePopup(element, x, y)`

**Purpose:** Opens a genre popup menu at the specified screen point.

**Signature and parameters:** `window.external.GenrePopup(element, x, y)`.

DISPID **4** · Classic FBE (2.7.9).

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `element` | Yes | DOM element MSHTML to which the operation is applied. |
| `x` | Yes | Number: horizontal coordinate of the menu in pixels. |
| `y` | Yes | Number: vertical coordinate of the menu in pixels. |

**Return value:** Identifier: genre string ID or `null` if cancelled.

**Behavior, limitations and errors:** Coordinates `x`/`y` — screen pixels, e.g. from `event.screenX/screenY`; the first argument is kept for compatibility.

**Example and result**

**Condition:** For real mouse click handler use `event.screenX`/`event.screenY`; center screen here is only for demonstration.

```javascript
function Run() {
    var ext = window.external;
    var x = Math.floor(window.screen.width / 2);
    var y = Math.floor(window.screen.height / 2);
    var genre = ext.GenrePopup(document.body, x, y);
    ext.MsgBox(genre == null ? 'Жанр не выбран' : 'Код жанра: ' + genre);
}
```

**Expected result:** Genre menu appears. After selection, e.g. 'Fantasy', returns genre code (often `sf_fantasy`); if cancelled — `null`.

<a id="en-getextendedstyle"></a>

<a id="en-api-getextendedstyle"></a>

### `GetExtendedStyle(elementId)`

**Purpose:** Reads the state of the expanded display element by its ID.

**Signature and parameters:** `window.external.GetExtendedStyle(elementId)`.

DISPID **12** · Classic FBE (2.7.9).

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `elementId` | Yes | String: ID of the Description element. |

**Return value:** `true` or `false`.

**Behavior, limitations and errors:** Reads the setting for displaying the additional field Description; does not return the CSS style of a random paragraph.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var shown = ext.GetExtendedStyle('annotation');
    ext.MsgBox('Расширенный показ annotation: ' + shown);
}
```

**Expected result:** `true` or `false` depending on the saved display setting.

<a id="en-descshowelement"></a>

<a id="en-api-descshowelement"></a>

### `DescShowElement(elementId, show)`

**Purpose:** Includes or excludes the extended display of the description element, saving the setting.

**Signature and parameters:** `window.external.DescShowElement(elementId, show)`.

DISPID **13** · Classic FBE (2.7.9).

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `elementId` | Yes | String: ID of the Description element. |
| `show` | Yes | Logical value: show (`true`) or hide (`false`). |

**Return value:** The result is not used.

**Behavior, limitations and errors:** Works with known field identifier strings for Description. This is form control, not random XML element addition.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var before = ext.GetExtendedStyle('annotation');
    try {
        ext.DescShowElement('annotation', !before);
        ext.MsgBox('Новая настройка: ' + ext.GetExtendedStyle('annotation'));
    } finally { ext.DescShowElement('annotation', before); }
}
```

**Expected result:** The value is displayed in bold, opposite to the original. Then the setting returns to the original state.

<a id="en-descshowmenu"></a>

<a id="en-api-descshowmenu"></a>

### `DescShowMenu(button, x, y)`

**Purpose:** Displays the Description element menu items at the button screen point.

**Signature and parameters:** `window.external.DescShowMenu(button, x, y)`.

DISPID **14** · Classic FBE (2.7.9).

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `button` | Yes | Description button DOM element. |
| `x` | Yes | Number: horizontal coordinate of the menu in pixels. |
| `y` | Yes | Number: vertical coordinate of the menu in pixels. |

**Return value:** ID element string or empty value if no selection.

**Behavior, limitations and errors:** For coordinates, also use `event.screenX/screenY`.

**Example and result**

**Condition:** Mouse event coordinates are used in the handler; here the center of the primary screen is selected.

```javascript
function Run() {
    var ext = window.external;
    var x = Math.floor(window.screen.width / 2);
    var y = Math.floor(window.screen.height / 2);
    var chosen = ext.DescShowMenu(document.body, x, y);
    ext.MsgBox(chosen ? 'Выбран элемент: ' + chosen : 'Элемент не выбран');
}
```

**Expected result:** Opens the Description element menu. If an item is selected, returns the element ID; if closed without selection, returns an empty value.

<!-- method-source: Status bar, progress, and cancellation -->

<a id="en-setstatusbartext"></a>

<a id="en-api-setstatusbartext"></a>

### `SetStatusBarText(text)`

**Purpose:** Sets arbitrary text in the editor status bar.

**Signature and parameters:** `window.external.SetStatusBarText(text)`.

DISPID **25** · Classic FBE (2.7.9).

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `text` | Yes | Text string. |

**Return value:** The result is not used.

**Behavior, limitations and errors:** Default temporary message may be replaced by context text of the editor. For nested work with restoration of the current status, use the status stack API 1.4.0.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    ext.SetStatusBarText('Скрипт: обработано 10 из 20 абзацев');
}
```

**Expected result:** The label **«Script: processed 10 out of 20 paragraphs»** appears in the FBE status bar; the text may later be replaced by a default message.

<a id="en-api-beginprogress"></a>

### `BeginProgress(title, maximum)`

**Purpose:** Creates a system progress window with the ability to cancel.

**Signature and parameters:** `window.external.BeginProgress(title, maximum)`.

DISPID **127** · FBE Next API 1.1.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `title` | Yes | Title string. |
| `maximum` | Yes | Number: integer from 1 to 4294967295, total work volume. |

**Return value:** Opaque token.

**Behavior, limitations and errors:** `maximum` is an integer from 1 to 4,294,967,295. Only one progress window can be active per UI thread. The calls require an active script context.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var token = ext.BeginProgress('Проверка примера', 3);
    try { ext.SetProgress(token, 1, 'Первый шаг'); }
    finally { ext.EndProgress(token); }
}
```

**Expected result:** Opens a standard progress window with a maximum of **3**, after completion, the window closes. `token` — internal identifier, not a numeric percentage.

<a id="en-api-setprogress"></a>

### `SetProgress(token, value, message)`

**Purpose:** Updates the number of processed elements and the signature in the progress window.

**Signature and parameters:** `window.external.SetProgress(token, value, message)`.

DISPID **128** · FBE Next API 1.1.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `token` | Yes | String: opaque token obtained by the corresponding method in this context. |
| `value` | Yes | Number: integer from 0 to specified `maximum`. |
| `message` | Yes | message string. |

**Return value:** `true` on success.

**Behavior, limitations and errors:** `value` — integer in the range from 0 to `maximum`; method does not lead to arbitrary UI queue execution.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var token = ext.BeginProgress('Обработка страниц', 4);
    try {
        var ok = ext.SetProgress(token, 2, 'Страница 2 из 4');
        ext.MsgBox('Обновление прогресса: ' + ok);
    } finally { ext.EndProgress(token); }
}
```

**Expected result:** Progress shows **2 out of 4**, signature «Page 2 out of 4», call returns **`true`**.

<a id="en-api-isprogresscancelled"></a>

### `IsProgressCancelled(token)`

**Purpose:** Checks if the user pressed the cancel button.

**Signature and parameters:** `window.external.IsProgressCancelled(token)`.

DISPID **129** · FBE Next API 1.1.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `token` | Yes | String: opaque token obtained by the corresponding method in this context. |

**Return value:** `true` or `false`.

**Behavior, limitations and errors:** Cancel is **cooperative**: the script must stop; already made changes are automatically not rolled back.

**Example and result**

**Condition:** This is not an event handler and not a universal 'responsive pause': call the check in natural points of a long algorithm.

```javascript
function Run() {
    var ext = window.external;
    var token = ext.BeginProgress('Отмена', 100);
    try {
        var cancelled = ext.IsProgressCancelled(token);
        ext.SetStatusBarText(cancelled ? 'Запрошена отмена' : 'Отмена не запрошена');
    } finally { ext.EndProgress(token); }
}
```

**Expected result:** Immediately after opening usually **`false`**. If the user manages to press 'Cancel' and the event is delivered to the dialog, the subsequent check will yield `true`.

<a id="en-api-endprogress"></a>

### `EndProgress(token)`

**Purpose:** Closes the progress window and releases associated resources.

**Signature and parameters:** `window.external.EndProgress(token)`.

DISPID **130** · FBE Next API 1.1.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `token` | Yes | String: opaque token obtained by the corresponding method in this context. |

**Return value:** `true` on success.

**Behavior, limitations and errors:** Call in `finally`; the progress window is also closed automatically upon completion.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var token = ext.BeginProgress('Завершение', 1);
    try { ext.SetProgress(token, 1, 'Готово'); }
    finally { ext.MsgBox('EndProgress: ' + ext.EndProgress(token)); }
}
```

**Expected result:** **`EndProgress: true`**; the progress window is closed, resources are released.

<!-- method-source: Binary attachments, text files, and paths -->

<a id="en-getbinarysize"></a>

<a id="en-api-getbinarysize"></a>

### `GetBinarySize(data)`

**Purpose:** Returns the size of the binary content of the attachment in bytes.

**Signature and parameters:** `window.external.GetBinarySize(data)`.

DISPID **6** · Classic FBE (2.7.9).

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `data` | Yes | The original COM value `binary.base64data` from DOM FBE, not text Base64, path or `String(data)`. |

**Return value:** Integer.

**Behavior, limitations and errors:** Pass `binary.base64data` — **binary string**, not text encoding base64.

**Example and result**

**Condition:** Open FB2 with at least one binary attachment.

```javascript
function Run() {
    var ext = window.external;
    var binbox = document.all.binobj;
    if (!binbox) { ext.MsgBox('Контейнер binary отсутствует'); return; }
    var nodes = binbox.getElementsByTagName('DIV');
    if (!nodes.length) { ext.MsgBox('У книги нет вложений'); return; }
    var data = nodes[0].base64data;
    ext.MsgBox('Размер первого вложения: ' + ext.GetBinarySize(data) + ' Б');
}
```

**Expected result:** If the first attachment occupies **15342 bytes**, it will appear as 'First attachment size: 15342 B'. The decoded binary data are read, not text base64.

<a id="en-savebinary"></a>

<a id="en-api-savebinary"></a>

### `SaveBinary(path, data, prompt)`

**Purpose:** Saves binary data to a separate file.

**Signature and parameters:** `window.external.SaveBinary(path, data, prompt)`.

DISPID **11** · Classic FBE (2.7.9).

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `path` | Yes | File path string. See the behavior section for path requirements. |
| `data` | Yes | The original COM value `binary.base64data` from DOM FBE, not text Base64, path or `String(data)`. |
| `prompt` | Yes | Logical value: allow file selection dialog. |

**Return value:** `true` after the complete recording or `false` if the recording is canceled or an error occurs.

**Behavior, limitations and errors:** When `prompt = true`, a standard Save As dialog box and confirmation prompt are opened. When `prompt = false`, the file is created at `path` without displaying the dialog box. If the file already exists, the method does not overwrite it and returns `false`.

**Example and result**

**Condition:** Choose truly necessary attachment; extension and file format should match its MIME type. When `prompt:true`, overwriting confirmation may be shown.

```javascript
function Run() {
    var ext = window.external;
    var binbox = document.all.binobj;
    if (!binbox) return;
    var nodes = binbox.getElementsByTagName('DIV');
    if (!nodes.length) { ext.MsgBox('Вложений нет'); return; }
    var suggestedName = String(nodes[0].all.id.value);
    var ok = ext.SaveBinary(suggestedName, nodes[0].base64data, true);
    ext.MsgBox(ok ? 'Сохранено выбранное вложение' : 'Отменено или ошибка записи');
}
```

**Expected result:** Will open Save As dialog; after confirmed write, or `true`; on cancel, `false`.

<a id="en-getimagedimsbypath"></a>

<a id="en-api-getimagedimsbypath"></a>

### `GetImageDimsByPath(path)`

**Purpose:** Reads image dimensions by path.

**Signature and parameters:** `window.external.GetImageDimsByPath(path)`.

DISPID **17** · Classic FBE (2.7.9).

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `path` | Yes | File path string. See the behavior section for path requirements. |

**Return value:** String in the form `"640x480"`, or `""` on error.

**Behavior, limitations and errors:** Reads an image from the disk without adding it to the book; before calling, ensure the path and availability of the file; the format of the result preserves the historical contract.

**Example and result**

**Condition:** Replace the path with the actual path to a PNG/JPEG or other supported image.

```javascript
function Run() {
    var ext = window.external;
    var path = 'C:\\Pictures\\cover.jpg';
    var dims = ext.GetImageDimsByPath(path);
    ext.MsgBox(dims ? 'Размер: ' + dims : 'Нет файла / неподдерживаемый формат');
}
```

**Expected result:** For existing image **600×900** — **`600x900`**. If the specified file does not exist — an empty string and a message indicating that the size cannot be determined.

<a id="en-getimagedimsbydata"></a>

<a id="en-api-getimagedimsbydata"></a>

### `GetImageDimsByData(data)`

**Purpose:** Determines image sizes by binary content.

**Signature and parameters:** `window.external.GetImageDimsByData(data)`.

DISPID **18** · Classic FBE (2.7.9).

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `data` | Yes | The original COM value `binary.base64data` from DOM FBE, not text Base64, path or `String(data)`. |

**Return value:** String format `"640x480"`, or `""`.

**Behavior, limitations and errors:** Pass `base64data`, not random JS text.

**Example and result**

**Condition:** Open the book containing the image in `binary`.

```javascript
function Run() {
    var ext = window.external;
    var binbox = document.all.binobj;
    if (!binbox) return;
    var nodes = binbox.getElementsByTagName('DIV');
    for (var i = 0; i < nodes.length; i++) {
        var type = nodes[i].all.type.value;
        if (type.indexOf('image/') !== 0) continue;
        ext.MsgBox('Первое изображение: ' + ext.GetImageDimsByData(nodes[i].base64data));
        return;
    }
    ext.MsgBox('Изображений среди вложений нет');
}
```

**Expected result:** For example, **«First image: 600x900»**; if attachments are not images, a separate message.

<a id="en-api-getbinaryinfo"></a>

### `GetBinaryInfo(id)`

**Purpose:** Gets actual information about the current book's binary attachment without changing the document.

**Signature and parameters:** `window.external.GetBinaryInfo(id)`.

DISPID **147** · FBE Next API 1.3.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `id` | Yes | String: ID of the attachment without `#`. |

**Return value:** JSON string with `schemaVersion:1`, `id`, `mimeType`, size in `size` bytes, `width`, `height` and `referenceCount`.

**Behavior, limitations and errors:** Size is taken from the original binary data. For unsupported image and non-image, sizes are `null`; `referenceCount` counts references in the body and description, including cover assignments. `null` indicates a legacy reference without a locatable node. An absent ID triggers COM error `0x80070490`. In Source mode, the method is explicitly rejected to not read outdated Body. Selection, dirty-state and Undo/Redo do not change.

**Example and result**

**Condition:** API 1.3.0, Design/Description mode, attachment `обложка.png` exists.

```javascript
function Run() {
    var ext = window.external;
    try {
        ext.MsgBox(ext.GetBinaryInfo('обложка.png'));
    } catch (e) {
        ext.MsgBox('Не удалось получить сведения: ' + e.description);
    }
}
```

**Expected result:** For example, `{"schemaVersion":1,"id":"обложка.png","mimeType":"image/png","size":15342,"width":600,"height":800,"referenceCount":1}`. Values depend on the original attachment; bytes are not passed as a string in JScript.

<a id="en-api-generateuniquebinaryid"></a>

### `GenerateUniqueBinaryId(preferredName)`

**Purpose:** Chooses a valid free XML ID for future attachment.

**Signature and parameters:** `window.external.GenerateUniqueBinaryId(preferredName)`.

DISPID **148** · FBE Next API 1.3.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `preferredName` | Yes | String: desired name of new ID. |

**Return value:** String with normalized name and, on conflict, suffix `_0`, `_1` etc.

**Behavior, limitations and errors:** Saves Cyrillic and valid Unicode, replaces invalid characters and incorrect surrogate pairs. Path is converted to a file name. An empty name is normalized to `image`. The method does not create or reserve an object; actual addition will still check for conflicts. In Source view returns `E_NOTIMPL`.

**Example and result**

**Condition:** API 1.3.0, Design/Description; a binary attachment `обложка.png` already exists, and `обложка.png_0` is free.

```javascript
function Run() {
    var ext = window.external;
    try {
        ext.MsgBox(ext.GenerateUniqueBinaryId('обложка.png'));
    } catch (e) {
        ext.MsgBox('Не удалось подобрать ID: ' + e.description);
    }
}
```

**Expected result:** **`обложка.png_0`**. The book remains unchanged; if the original name is free, the result will be the name itself.

<a id="en-api-addbinaryfromfile"></a>

### `AddBinaryFromFile(path, preferredId[, mimeType])`

**Purpose:** Reads a file and adds its original bytes to the current book.

**Signature and parameters:** `window.external.AddBinaryFromFile(path, preferredId[, mimeType])`.

DISPID **149** · FBE Next API 1.3.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `path` | Yes | File path string. See the behavior section for path requirements. |
| `preferredId` | Yes | String: desired ID; an empty string uses the file name. |
| `mimeType` | No | String MIME type; defaults to content-type if not specified. |

**Return value:** Actual ID of added object string.

**Behavior, limitations and errors:** Empty `preferredId` uses the file name; conflict gets a free suffix. MIME type for supported image is defined by content, for ambiguous non-image it needs to be specified explicitly. No re-encoding. Success creates one standard Undo operation and updates attachments, image sizes and cover lists. In Source view and within an open Undo group, the call is rejected until changes. General limits are listed in [binary API limitations](#en-binary-api-limits).

**Example and result**

**Condition:** API 1.3.0, Design/Description; file `D:\Images\обложка.png` exists. Method changes the book; first test with FB2/FBD.

```javascript
function Run() {
    var ext = window.external;
    try {
        var id = ext.AddBinaryFromFile('D:\\Images\\обложка.png', 'обложка.png');
        ext.MsgBox('Добавлено вложение: ' + id);
    } catch (e) {
        ext.MsgBox('Добавление не выполнено: ' + e.description);
    }
}
```

**Expected result:** **Added attachment: cover.png**, or ID with suffix on conflict. Book becomes modified, Undo removes the added object, Redo restores it. Saving the book to disk is automatically not triggered.

<a id="en-api-replacebinaryfromfile"></a>

### `ReplaceBinaryFromFile(id, path[, mimeType])`

**Purpose:** Replaces data of existing attachment, preserving its ID and links in the book.

**Signature and parameters:** `window.external.ReplaceBinaryFromFile(id, path[, mimeType])`.

DISPID **150** · FBE Next API 1.3.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `id` | Yes | String: ID of the attachment without `#`. |
| `path` | Yes | File path string. See the behavior section for path requirements. |
| `mimeType` | No | String MIME type; defaults to content-type if not specified. |

**Return value:** `true` after successful substitution; errors are reported through COM.

**Behavior, limitations and errors:** Checks the file, MIME, and content as `AddBinaryFromFile`. The used image cannot be replaced with something that is not an image. Updates the sizes, ImagesInfo, cover lists, and image display. Matching bytes and MIME do not create extra Undo. Undo restores the previous bytes and metadata; Source and open Undo groups are not supported.

**Example and result**

**Condition:** API 1.3.0, Design/Description; the object `обложка.png` and file `D:\Images\новая.png` exist. The method changes the book; use a test copy.

```javascript
function Run() {
    var ext = window.external;
    try {
        var ok = ext.ReplaceBinaryFromFile('обложка.png', 'D:\\Images\\новая.png');
        ext.MsgBox('Вложение заменено: ' + ok);
    } catch (e) {
        ext.MsgBox('Замена не выполнена: ' + e.description);
    }
}
```

**Expected result:** **“Attachment Replaced: true”**. Links still point to `#обложка.png`, but display new data. One Undo returns the previous attachment; identical files do not add a cancel operation.

<a id="en-api-removebinary"></a>

### `RemoveBinary(id[, removeReferences])`

**Purpose:** Removes the attachment with explicit control over references to it.

**Signature and parameters:** `window.external.RemoveBinary(id[, removeReferences])`.

DISPID **151** · FBE Next API 1.3.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `id` | Yes | String: ID of the attachment without `#`. |
| `removeReferences` | No | Boolean value; defaults to `false`. Setting `true` allows deleting supported references. |

**Return value:** Returns `true` on successful removal; absence of ID and unsafe references cause a COM error.

**Behavior, limitations and errors:** The default `removeReferences:false` prevents deletion when the attachment is in use. With `true`, the method can also remove supported block and inline images and clear cover selections. Unsupported links or image wrappers with extra content cause an error before any changes. See the [binary API limitations](#en-binary-api-limits) for details. One Undo restores the object, references, covers, and selection. Redo repeats the removal. The method is unavailable in Source view or while an Undo group is open.

**Example and result**

**Condition:** API 1.3.0, Design/Description; object `unused.png` exists. Method changes the book; use test copy.

```javascript
function Run() {
    var ext = window.external;
    try {
        var ok = ext.RemoveBinary('unused.png');
        ext.MsgBox('Вложение удалено: ' + ok);
    } catch (e) {
        ext.MsgBox('Удаление не выполнено: ' + e.description);
    }
}
```

**Expected result:** The message confirms deletion (`true`) if there are no references. If the attachment is in use, the call raises an error and leaves the book intact. Passing `true` as the second argument explicitly permits removal of supported images and clearing of cover selections along with deletion of the attachment.

<a id="en-api-saveallbinaries"></a>

### `SaveAllBinaries(directory[, overwritePolicy])`

**Purpose:** Exports all attachments, including non-images, without changing the book.

**Signature and parameters:** `window.external.SaveAllBinaries(directory[, overwritePolicy])`.

DISPID **152** · FBE Next API 1.3.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `directory` | Yes | Path string to directory. |
| `overwritePolicy` | No | String: `skip` (default), `fail` or `replace`. |

**Return value:** JSON-string with `schemaVersion:1`, `status`, counters `saved`, `skipped`, `errors` and array `objects`. For each object, returns `id`, `fileName`, `status` and `hresult`.

**Behavior, limitations and errors:** Directory must exist. Policy `skip` default allows existing files; `fail` treats conflicts as an error; `replace` allows atomic replacement. Bytes are saved without reencoding. Names are protected from exceeding the directory, invalid characters, DOS device names and case insensitivity collisions. Partial export has `status:"error"`; already exported files are not deleted due to the following error. In Source returns `E_NOTIMPL`.

**Example and result**

**Condition:** API 1.3.0, Design/Description; directory `D:\Export` exists. Example creates files but does not overwrite existing ones and does not change the book.

```javascript
function Run() {
    var ext = window.external;
    try {
        ext.MsgBox(ext.SaveAllBinaries('D:\\Export', 'skip'));
    } catch (e) {
        ext.MsgBox('Экспорт не выполнен: ' + e.description);
    }
}
```

**Expected result:** For example, `{"schemaVersion":1,"status":"ok","saved":1,"skipped":0,"errors":0,"objects":[{"id":"обложка.png","fileName":"_обложка.png","status":"saved","hresult":"0x00000000"}]}`. Repeated call with `skip` will skip this file. On partial error, need to check `status`, `errors` and object results rather than consider the fact of getting a string as an indicator of full success.

<a id="en-api-readtextfile"></a>

### `ReadTextFile(path[, encoding])`

**Purpose:** Reads small text file from disk.

**Signature and parameters:** `window.external.ReadTextFile(path[, encoding])`.

DISPID **131** · FBE Next API 1.1.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `path` | Yes | File path string. See the behavior section for path requirements. |
| `encoding` | No | String of encoding name; available values and default are listed below. |

**Return value:** line contents

**Behavior, limitations and errors:** Unencoded BOM UTF-8/UTF-16LE are recognized; otherwise, UTF-8 is read. If the encoding, paths, or access are incorrect, a COM error occurs.

**Example and result**

**Condition:** Do not run reading large files without considering the 8 MiB limit.

```javascript
function Run() {
    var ext = window.external;
    var dir = ext.GetCurrentScriptDirectory();
    var path = ext.CombinePath(dir, 'example.txt');
    if (!ext.FileExists(path)) {
        ext.MsgBox('Положите example.txt рядом со скриптом'); return;
    }
    try { ext.MsgBox(ext.ReadTextFile(path, 'utf-8')); }
    catch (e) { ext.MsgBox('Не удалось прочитать UTF-8 файл'); }
}
```

**Expected result:** If near the `example.txt` with text **"Hello, FBE!"** in UTF-8, a window with this line appears.

<a id="en-api-writetextfile"></a>

### `WriteTextFile(path, text[, encoding])`

**Purpose:** Writes a text file with atomic replacement of an existing file.

**Signature and parameters:** `window.external.WriteTextFile(path, text[, encoding])`.

DISPID **132** · FBE Next API 1.1.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `path` | Yes | File path string. See the behavior section for path requirements. |
| `text` | Yes | Text string. |
| `encoding` | No | String of encoding name; available values and default are listed below. |

**Return value:** `true` on success.

**Behavior, limitations and errors:** Defaults to UTF-8 without BOM. Method **can overwrite the file**; safer `WriteTextFileEx` with `overwrite:false`.

**Example and result**

**Condition:** The method can **replace an existing file**. In the example, the name is unique to avoid touching other files; the sample file remains in `%TEMP%`.

```javascript
function Run() {
    var ext = window.external;
    var filename = 'fbe-example-' + ext.GetUUID() + '.txt';
    var path = ext.CombinePath(ext.GetTempDirectory(), filename);
    var ok = ext.WriteTextFile(path, 'Строка 1\r\nСтрока 2', 'utf-8');
    ext.MsgBox(ok ? 'Создан файл: ' + path : 'Запись не выполнена');
}
```

**Expected result:** In a temporary directory, a unique UTF-8 file from two lines appears; the call returns **`true`**.

<a id="en-api-writetextfileex"></a>

### `WriteTextFileEx(path, text, overwrite[, encoding])`

**Purpose:** Writes text with an explicit overwrite or no-overwrite option.

**Signature and parameters:** `window.external.WriteTextFileEx(path, text, overwrite[, encoding])`.

DISPID **142** · FBE Next API 1.1.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `path` | Yes | File path string. See the behavior section for path requirements. |
| `text` | Yes | Text string. |
| `overwrite` | Yes | Logical value: explicit overwrite. `false` prevents replacing an existing file. |
| `encoding` | No | String of encoding name; available values and default are listed below. |

**Return value:** `true` on success. If the file exists and `overwrite:false`, the method raises a COM error.

**Behavior, limitations and errors:** `overwrite:false` creates the file only if no file already exists at the destination. `true` replaces the file atomically. Relative paths resolve against the working directory of FBE.

**Example and result**

**Condition:** The file remains in a temporary directory; `overwrite:false` — safe option for new scripts.

```javascript
function Run() {
    var ext = window.external;
    var path = ext.CombinePath(ext.GetTempDirectory(),
                               'fbe-api-' + ext.GetUUID() + '.txt');
    try {
        var ok = ext.WriteTextFileEx(path, 'Новый отчёт', false, 'utf-8');
        ext.MsgBox(ok ? 'Создано без перезаписи: ' + path : 'Ошибка');
    } catch (e) { ext.MsgBox('Не удалось создать файл'); }
}
```

**Expected result:** Creates a new file with the text **“New Report”**, returns `true`. On repeated creation with `overwrite:false`, a COM-error will occur, leaving the old file intact.

<a id="en-api-fileexists"></a>

### `FileExists(path)`

**Purpose:** Checks for the presence of a regular file (not a directory).

**Signature and parameters:** `window.external.FileExists(path)`.

DISPID **133** · FBE Next API 1.1.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `path` | Yes | File path string. See the behavior section for path requirements. |

**Return value:** Returns `true` or `false`; lack of access also gives `false`.

**Behavior, limitations and errors:** Does not reserve the file and does not guarantee the absence of a race condition after the check. For no-overwrite use the atomic file method with `overwrite:false`.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var path = ext.CombinePath(ext.GetCurrentScriptDirectory(), 'example.txt');
    ext.MsgBox('example.txt существует: ' + ext.FileExists(path));
}
```

**Expected result:** Returns `true` for the presence of a regular available file `example.txt` near the script and `false` for its absence.

<a id="en-api-directoryexists"></a>

### `DirectoryExists(path)`

**Purpose:** Checks for an available directory.

**Signature and parameters:** `window.external.DirectoryExists(path)`.

DISPID **134** · FBE Next API 1.1.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `path` | Yes | File path string. See the behavior section for path requirements. |

**Return value:** `true` or `false`.

**Behavior, limitations and errors:** Checks for the existence of a directory; does not create it or confirm write permissions.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var dir = ext.GetCurrentScriptDirectory();
    ext.MsgBox('Каталог скрипта существует: ' + ext.DirectoryExists(dir));
}
```

**Expected result:** When the script runs normally from an existing directory — **`true`**.

<a id="en-api-createdirectory"></a>

### `CreateDirectory(path)`

**Purpose:** Creates the specified directory and any missing parent directories.

**Signature and parameters:** `window.external.CreateDirectory(path)`.

DISPID **135** · FBE Next API 1.1.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `path` | Yes | File path string. See the behavior section for path requirements. |

**Return value:** Returns `true` if the directory already exists as well.

**Behavior, limitations and errors:** Path limitations depend on the used Shell/Windows API, including MAX_PATH in this operation.

**Example and result**

**Condition:** The created tutorial directory is not automatically deleted; remove it after the check.

```javascript
function Run() {
    var ext = window.external;
    var path = ext.CombinePath(ext.GetTempDirectory(), 'FBE-API-Demo-' + ext.GetUUID());
    var created = ext.CreateDirectory(path);
    ext.MsgBox('Каталог создан: ' + created + '\n' + path);
}
```

**Expected result:** Creates a new folder in `%TEMP%`; outputs **`true`** and its path.

<a id="en-api-combinepath"></a>

### `CombinePath(directory, name)`

**Purpose:** Joins a directory and a file name into a normalized absolute Windows path.

**Signature and parameters:** `window.external.CombinePath(directory, name)`.

DISPID **136** · FBE Next API 1.1.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `directory` | Yes | Path string to directory. |
| `name` | Yes | string: directory name to join with the file name. |

**Return value:** string path.

**Behavior, limitations and errors:** If the second argument is already absolute, it replaces the first.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var p = ext.CombinePath('C:\\Books', 'reports\\list.txt');
    ext.MsgBox(p);
}
```

**Expected result:** Result: **`C:\Books\reports\list.txt`** (paths are normalized; the file itself is not created).

<a id="en-api-getfilename"></a>

### `GetFileName(path)`

**Purpose:** Returns the last component of the path, without accessing the disk.

**Signature and parameters:** `window.external.GetFileName(path)`.

DISPID **137** · FBE Next API 1.1.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `path` | Yes | File path string. See the behavior section for path requirements. |

**Return value:** Path string for a file name.

**Behavior, limitations and errors:** Operation on a path string; the file is not opened and its existence is not verified.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var name = ext.GetFileName('C:\\Books\\Novel.fb2');
    ext.MsgBox(name);
}
```

**Expected result:** String **`Novel.fb2`**; the existence of the file on disk is not verified.

<a id="en-api-getdirectoryname"></a>

### `GetDirectoryName(path)`

**Purpose:** Returns the directory from the full path.

**Signature and parameters:** `window.external.GetDirectoryName(path)`.

DISPID **138** · FBE Next API 1.1.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `path` | Yes | File path string. See the behavior section for path requirements. |

**Return value:** String without a trailing separator, except for the root, or **`""`** for a directory name without a directory; the existence of the directory is not checked.

**Behavior, limitations and errors:** Does not check the existence of the directory. Use `CombinePath` for path component concatenation.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var dir = ext.GetDirectoryName('C:\\Books\\Novel.fb2');
    ext.MsgBox(dir);
}
```

**Expected result:** String **`C:\Books`**; the file may not exist.

<a id="en-api-getextension"></a>

### `GetExtension(path)`

**Purpose:** Extracts the extension of the last component of the path.

**Signature and parameters:** `window.external.GetExtension(path)`.

DISPID **139** · FBE Next API 1.1.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `path` | Yes | File path string. See the behavior section for path requirements. |

**Return value:** String with a dot (`".fb2"`) or `""`.

**Behavior, limitations and errors:** Extension does not prove the type or correctness of the file content; when comparing, ensure the string is in lowercase.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var extName = ext.GetExtension('C:\\Books\\Novel.fb2');
    ext.MsgBox(extName);
}
```

**Expected result:** Returns the extension **`.fb2`** (with a dot). For a name without an extension, it will return `""`.

<a id="en-api-gettempdirectory"></a>

### `GetTempDirectory()`

**Purpose:** Returns the system temporary directory.

**Signature and parameters:** `window.external.GetTempDirectory()`.

DISPID **140** · FBE Next API 1.1.0.

Takes no parameters.

**Return value:** Returns the string directory with a trailing separator.

**Behavior, limitations and errors:** Reading the path does not create a file. A temporary file or report needs to be created separately and may need to be deleted after use.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var dir = ext.GetTempDirectory();
    ext.MsgBox('Временный каталог: ' + dir);
}
```

**Expected result:** The actual path like **`C:\Users\User\AppData\Local\Temp\`** with a trailing separator.

<a id="en-api-gettempfilename"></a>

### `GetTempFileName([prefix[, extension]])`

**Purpose:** Creates a unique empty file in the temporary directory.

**Signature and parameters:** `window.external.GetTempFileName([prefix[, extension]])`.

DISPID **141** · FBE Next API 1.1.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `prefix` | No | String: prefix name; defaults to `fbe-`. |
| `extension` | No | String: extension; defaults to `.tmp`. |

**Return value:** Absolute path of an already created file.

**Behavior, limitations and errors:** Defaults to `prefix="fbe-"`, `extension=".tmp"`; the file needs to be deleted by the script itself. Prefix and extension should not contain invalid path characters, each limited to 64 UTF-16 units.

**Example and result**

**Condition:** Method **creates a file**, not just generates its name. Deleting the temporary file remains the responsibility of the calling script.

```javascript
function Run() {
    var ext = window.external;
    var path = ext.GetTempFileName('fbe-api-', '.txt');
    ext.MsgBox('Уже создан пустой временный файл: ' + path);
}
```

**Expected result:** Returns the path of a unique **already existing empty** file `fbe-api-<GUID>.txt` in `%TEMP%`.

<!-- method-source: Script settings -->

<a id="en-api-getscriptsetting"></a>

### `GetScriptSetting(name, defaultValue)`

**Purpose:** Reads the personal setting of the executing script.

**Signature and parameters:** `window.external.GetScriptSetting(name, defaultValue)`.

DISPID **111** · FBE Next API 1.0.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `name` | Yes | String: key of the current script's setting. |
| `defaultValue` | Yes | String, number or boolean value: result if the key does not exist or type does not match. |

**Return value:** Saved value of compatible type or `defaultValue`.

**Behavior, limitations and errors:** Supports string, boolean and final number. Value should not be an object/array or `null`. Returns defaultValue if the file is damaged/unavailable.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var limit = ext.GetScriptSetting('docs.demo.limit', 25);
    ext.MsgBox('Лимит: ' + limit);
}
```

**Expected result:** If the key was not written, returns the default value **`25`**; otherwise, the saved numeric value.

<a id="en-api-setscriptsetting"></a>

### `SetScriptSetting(name, value)`

**Purpose:** Saves the setting of the current script in a separate storage.

**Signature and parameters:** `window.external.SetScriptSetting(name, value)`.

DISPID **112** · FBE Next API 1.0.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `name` | Yes | String: key of the current script's setting. |
| `value` | Yes | String, number or boolean value; type is saved along with the value. |

**Return value:** Success returns `true`, failure returns `false`.

**Behavior, limitations and errors:** Name — non-empty string up to 256 UTF-16 units; values: string up to 32768 units, final number or boolean. Requires script context.

**Example and result**

**Condition:** Setting is saved between script launches until it is deleted.

```javascript
function Run() {
    var ext = window.external;
    var ok = ext.SetScriptSetting('docs.demo.enabled', true);
    ext.MsgBox('Настройка сохранена: ' + ok);
}
```

**Expected result:** On successful write — `true`. On subsequent launch of the same script, `GetScriptSetting` will see `true`.

<a id="en-api-removescriptsetting"></a>

### `RemoveScriptSetting(name)`

**Purpose:** Removes one setting key from the current script.

**Signature and parameters:** `window.external.RemoveScriptSetting(name)`.

DISPID **113** · FBE Next API 1.0.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `name` | Yes | String: key of the current script's setting. |

**Return value:** Boolean success; absence of key is not considered an error.

**Behavior, limitations and errors:** Removes only the key of the current script. If in context or on save error, check the returned logical value.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    ext.SetScriptSetting('docs.demo.enabled', true);
    var removed = ext.RemoveScriptSetting('docs.demo.enabled');
    var value = ext.GetScriptSetting('docs.demo.enabled', false);
    ext.MsgBox('Удалено: ' + removed + '; значение по умолчанию: ' + value);
}
```

**Expected result:** If operation successful — **"Deleted: true; default value: false"**.

<a id="en-api-clearscriptsettings"></a>

### `ClearScriptSettings()`

**Purpose:** Clear all settings of only the current script.

**Signature and parameters:** `window.external.ClearScriptSettings()`.

DISPID **114** · FBE Next API 1.0.0.

Takes no parameters.

**Return value:** Boolean success.

**Behavior, limitations and errors:** Does not affect settings of other scripts and variables of original JS files.

**Example and result**

**Condition:** Potentially destructive operation for user settings of this `.js`. Ensure this is a test script before proceeding.

```javascript
function Run() {
    var ext = window.external;
    if (!ext.AskYesNo('Удалить ВСЕ сохранённые настройки этого скрипта?')) return;
    var ok = ext.ClearScriptSettings();
    ext.MsgBox('Настройки скрипта очищены: ' + ok);
}
```

**Expected result:** Only after confirmation are all keys of the current script removed. On success, outputs **`true`**.

<!-- method-source: Diagnostics, logging, and localization -->

<a id="en-api-isdiagnostictraceenabled"></a>

### `IsDiagnosticTraceEnabled()`

**Purpose:** Checks if the built-in diagnostic trace is enabled.

**Signature and parameters:** `window.external.IsDiagnosticTraceEnabled()`.

DISPID **29** · FBE Next, typed COM interface.

Takes no parameters.

**Return value:** `true` or `false`.

**Behavior, limitations and errors:** Checks the tracing state but does not enable it. Do not output book contents or Clipboard contents in diagnostic messages.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var enabled = ext.IsDiagnosticTraceEnabled();
    ext.MsgBox(enabled ? 'Трассировка включена' : 'Трассировка выключена');
}
```

**Expected result:** One of two lines depending on the state of FBE built-in tracing.

<a id="en-api-tracescript"></a>

### `TraceScript(code, message)`

**Purpose:** Sends a diagnostic event to the existing tracing.

**Signature and parameters:** `window.external.TraceScript(code, message)`.

DISPID **30** · FBE Next, typed COM interface.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `code` | Yes | String containing the diagnostic event code. |
| `message` | Yes | message string. |

**Return value:** The result is not used.

**Behavior, limitations and errors:** Code up to 32 characters; message is privacy-compliant and limited to 512 characters. Not intended for storing source book text.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    ext.TraceScript('API-DEMO', 'Шаг проверки завершён');
    ext.MsgBox('Событие передано подсистеме трассировки');
}
```

**Expected result:** When tracing is enabled, a diagnostic event with code `API-DEMO` is created; this is **not** a record of arbitrary book text.

<a id="en-api-getlocalizedstring"></a>

### `GetLocalizedString(key)`

**Purpose:** Fetches a localized string from the existing interface catalog.

**Signature and parameters:** `window.external.GetLocalizedString(key)`.

DISPID **31** · FBE Next, typed COM interface.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `key` | Yes | Key string for localization. |

**Return value:** Localized string by key.

**Behavior, limitations and errors:** Works with known keys for the editor; does not add translations to a random script.

**Example and result**

**Condition:** Content of localized resources depends on the current language and catalog composition.

```javascript
function Run() {
    var ext = window.external;
    var value = ext.GetLocalizedString('fbe.script.run_failed');
    ext.MsgBox(value ? value.substring(0, 160) : '(нет строки по ключу)');
}
```

**Expected result:** For known editor keys, outputs a localized template for a script launch error message (possibly with `{path}`); for unknown keys, returns an empty string.

<a id="en-api-logmessage"></a>

### `LogMessage(level, message)`

**Purpose:** Sends a message to the standard diagnostic log.

**Signature and parameters:** `window.external.LogMessage(level, message)`.

DISPID **144** · FBE Next API 1.2.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `level` | Yes | String: `debug`, `info`, `warning`, or `error`. |
| `message` | Yes | message string. |

**Return value:** `true` if the event is accepted, or `false` if logging is disabled or the limit has been reached.

**Behavior, limitations and errors:** Levels: `debug`, `info`, `warning`, `error` (case-sensitive). Message content is limited to 512 UTF-16 units. **Content is filtered by privacy policy**: the log may contain only the context token, fact of the message, and length, not the actual text.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    var accepted = ext.LogMessage('info', 'Проверка API выполнена');
    ext.MsgBox('Сообщение принято журналом: ' + accepted);
}
```

**Expected result:** When the log is enabled and limits are observed — **`true`**; otherwise **`false`**. The actual text of the event may not be saved due to privacy filtering.

<a id="en-api-getlastscriptingerror"></a>

### `GetLastScriptingError()`

**Purpose:** Gets the last technical error of new API methods in the current context.

**Signature and parameters:** `window.external.GetLastScriptingError()`.

DISPID **145** · FBE Next API 1.2.0.

Takes no parameters.

**Return value:** JSON-string `{"schemaVersion":1,"hasError":false}` or description `method`, `hresult`, `code`, `message`.

**Behavior, limitations and errors:** Tracks errors HRESULT methods DISPID 100–249 and technical failures `ValidateCurrentDocument`. Expected API 1.6.0 failures are recorded when returning `false` or `null`. Methods with DISPID 1–35 and ordinary Boolean results are excluded. Successful calls do not clear the error.

**Example and result**

**Condition:** This demonstrates the last COM error of **new** methods; diagnostic call is intentionally incorrect.

```javascript
function Run() {
    var ext = window.external;
    try { ext.GetTempFileName('bad/name', '.tmp'); }
    catch (e) { /* Intentionally calls an argument error. */ }
    var json = ext.GetLastScriptingError();
    ext.MsgBox(json);
}
```

**Expected result:** JSON with **`"hasError":true`**, `"method":"GetTempFileName"` and code `invalid-argument` (text in the Windows language).

<a id="en-api-clearlastscriptingerror"></a>

### `ClearLastScriptingError()`

**Purpose:** Explicitly clears the saved error of new methods in the current script.

**Signature and parameters:** `window.external.ClearLastScriptingError()`.

DISPID **146** · FBE Next API 1.2.0.

Takes no parameters.

**Return value:** `true` Clear last scripting error.

**Behavior, limitations and errors:** Nested script has its own state and does not clear the parent's error.

**Example and result**

```javascript
function Run() {
    var ext = window.external;
    try { ext.GetTempFileName('bad/name', '.tmp'); } catch (e) {}
    var cleared = ext.ClearLastScriptingError();
    var json = ext.GetLastScriptingError();
    ext.MsgBox('Очищено: ' + cleared + '\n' + json);
}
```

**Expected result:** After cleaning: **`true`** and JSON **`{"schemaVersion":1,"hasError":false}`**.

## Practical tasks and recipes

Small calls to individual methods are **directly in their descriptions**. Below is a selection of tasks that require multiple API methods. Full code and example result are [in Practical examples of using the API](#en-practical-api-examples).

| Practical task | Key methods | Full script |
| --- | --- | --- |
| Check the book and save the report without overwriting | `ValidateCurrentDocument`, `GetDocumentFileName`, `WriteTextFileEx` | [Audit book A](#en-complex-report) |
| Mass replace spaces, preserving Undo | `GetNBSP`, `BeginDocumentUpdate`, `BeginProgress`, `EndDocumentUpdate` | [No Break Space B](#en-complex-nbsp) |
| Analyze the size and resolution of embedded images | `GetBinarySize`, `GetImageDimsByData`, `SelectFolder` | [Image Table C](#en-complex-images) |
| Change the name in XML with validation | `InputBoxEx`, `GetSourceText`, `ValidateSourceText`, `ApplySourceText` | Chapter Title (#complex-title) |
| Save selected text with error diagnostics | `GetSelectionText`, `SelectSaveFile`, `WriteTextFileEx` | Export citations (#complex-selection) |

## Limitations, contracts, and errors

### File dialogs and InputBoxEx

Dialogs accept a JSON options object as a string of up to **65,536 UTF-16 code units**. Where applicable, they support the string fields `title`, `initialDirectory`, `initialFileName`, and `defaultExtension`, the Boolean `multiSelect`, and `filters` with up to 32 objects of the form `{"name":"...","pattern":"*.fb2;*.zip"}`. Unknown or duplicate fields, incorrect types, and NUL characters in strings are rejected. `SelectSaveFile` rejects `multiSelect:true`, and `SelectFolder` rejects `filters`.

On success the result contains `status:"ok"` and either `path` or `paths`. Cancellation returns `status:"cancelled"`. Errors contain `status:"error"`, `code`, `hresult`, and `message`. Codes include `invalid-options`, `owner-unavailable`, and `dialog-failed`. Windows supplies the localized `message`. Branch on the code or HRESULT. These dialogs only select paths. They leave the open document, modified flag, and disk contents intact.

`InputBoxEx` returns `accepted:true` when the user confirms an input, including an empty one, and `accepted:false` when the user cancels. It preserves the legacy `GetModalResult()` value.

### Settings for scripts

Four settings methods work only with an active context. Storage is in file `ScriptSettings.xml` (directory for settings is set or portable version). For registered scripts, the scope is bound to their UID; otherwise, it is bound to the normalized absolute path, and renaming may create another scope. Maximum: **1024 settings for all scripts**, **1 MiB serialized file**. Changes are saved through a temporary file and atomic renaming; writing errors return `false` without rewriting the original file. User JS variables and card settings are not changed.

### Bookmarks, batch Undo, and progress

Selection bookmarks belong to the current script context, with up to **128** live bookmarks. Changing view or document, editing the DOM, or editing Source can invalidate them. Source bookmarks use Scintilla positions with UTF-8/UTF-16 conversion. Source snapshots have a 64 MiB budget per context, and Description snapshots have a separate 64 MiB budget. Use bookmark tokens only within the current script run.

`BeginDocumentUpdate` accepts an empty options object or `{"suspendRedraw":true}`. Close groups in last-in, first-out order. Suspending redraw leaves spellchecking and tree updates active. The group creates an Undo unit and does not roll back changes automatically. Only one progress window can be active per UI thread. Call `IsProgressCancelled` explicitly to detect cancellation.

### Text files

Supported encodings are `utf-8`, `utf-8-bom`, `utf-16le` (written with a BOM), and `windows-1251`. A read without an explicit encoding detects a UTF-8 or UTF-16LE BOM and defaults to UTF-8 when there is no BOM. Invalid UTF and characters outside Windows-1251 are rejected instead of being replaced.

Input and output files are limited to **8 MiB**, and input text to **8 Mi UTF-16 code units**. The destination directory must exist. Writes use a temporary file, flush it to disk, and rename it atomically. `WriteTextFile` replaces an existing file. `WriteTextFileEx` takes an explicit `overwrite` argument. Transient sharing failures are retried. A persistent failure raises a COM error.

For `GetTempFileName`, the prefix and extension are each limited to 64 UTF-16 code units. Invalid Windows filename characters and path segments are rejected. The method immediately creates a file with a unique GUID in its name. The script must delete the file when it is finished.

### Text files API 1.2.0

`ValidateCurrentDocument("{}")` does not change the book state. Typical successful response:

```json
{"schemaVersion":1,"status":"ok","valid":true,"diagnosticsComplete":true,"errors":[],"warnings":[]}
```

For invalid XML, `status` is still `ok` and `valid` is `false`. The built-in validator reports only the first error (`diagnosticsComplete:false`), and `warnings` is currently empty. A technical failure returns `status:"error"`, `valid:null`, and either `no-document` or `validation-unavailable`. For FBD, `valid:true` confirms the FBD structure. The `optionsJson` argument is limited to 1,024 UTF-16 code units and accepts only an empty object. The call preserves the diagnostic reported by `GetLastSourceDiagnostic`.

`LogMessage` accepts levels `debug`, `info`, `warning`, `error`. Limits are **32 events in 1000 ms on the UI thread** and **256 events** on the context. When tracing is disabled or the limit is exceeded, it returns `false`. For privacy, arbitrary text recordings are not saved as-is: logs store structured information rather than book contents, script paths, or personal data.

`GetLastScriptingError` tracks errors HRESULT **new** methods (DISPID 100–249) in the current context, but does not generalize returns `false` or old interface errors. Example state:

```json
{"schemaVersion":1,"hasError":true,"method":"WriteTextFileEx","hresult":"0x80070005","code":"access-denied","message":"Отказано в доступе"}
```

A successful call preserves the previous error. Clear it explicitly with `ClearLastScriptingError()`. Windows localizes `message`, so use `code` or `hresult` in control flow. A nested script has separate error state. Error state is discarded when the script ends.

<a id="en-binary-api-limits"></a>

### Binary objects API 1.3.0

All six methods require an open book in Body or Description. They return `E_NOTIMPL` (`0x80004001`) in Source. `AddBinaryFromFile`, `ReplaceBinaryFromFile` and `RemoveBinary` return `E_UNEXPECTED` before changing the book if an update or undo group is open. Close all `BeginDocumentUpdate` and `BeginUndoUnit` groups before calling these methods. Of these six methods, only `SaveAllBinaries` is blocked in a noninteractive child script.

Input files are read without conversion, with prohibition of changing/deleting during reading. Allowed sizes **1 byte — 64 MiB**; empty and larger files are rejected with `ERROR_FILE_TOO_LARGE`. PNG, JPEG, GIF, BMP and TIFF are recognized by signature and checked by CImage. Image limits are 16384 per axis and 32 million pixels; explicitly specified MIME image must match content. PDF is defined by header. For other non-images, ambiguous MIME is set explicitly, e.g. `application/octet-stream`; random formats are not decoded. Original bytes are saved without recoding. These methods do not change previous import with custom transformation settings.

**Errors:** no file — `0x80070002`; no ID — `0x80070490`; wrong MIME/format — `E_INVALIDARG`; memory — `E_OUTOFMEMORY`. Access and lock errors save Win32/COM HRESULT. GetLastScriptingError registers call errors, successful calls do not overwrite previous error.

**Deletion of references:** `removeReferences:false` raises `E_ACCESSDENIED` if the attachment is in use. With `true`, the recognized references are `DIV.image` and `SPAN.image` wrappers in Body with `href="#id"` and containing only the matching `IMG` with `src="fbw-internal:#id"` and whitespace nodes, plus the selected `tiCover` and `stiCover` covers. The method removes recognized wrappers and clears those cover selections. It aborts before changing the document if it encounters arbitrary anchor links, unknown `SELECT` controls, wrappers with extra nodes, or other unsupported references. The existing conservative `BinaryIsReferenced` check still applies.

**Undo/Redo:** Each successful changing operation creates one unit of IOleUndoManager. Saves original SAFEARRAY, metadata, nodes, image positions, covers and selection. Previous history remains available; new successful change normally replaces the Redo branch. On error, compensation is performed and temporary groups are closed. Saving between operation and Undo sets a new point: Undo makes the book dirty, Redo to saved state — clean. GetBinaryInfo, GenerateUniqueBinaryId and SaveAllBinaries do not change the book, dirty-state or history.

**Export:** Files are written to a temporary file in the same directory, flushed to disk and atomically renamed. Names start with `_`; invalid Windows-characters are replaced, long IDs are truncated to 100 UTF-16 units without breaking pair, matches get suffix. This protects also DOS device names and escape from selected directory. Too long path is explicitly rejected with `ERROR_FILENAME_EXCED_RANGE`, directory is not truncated. Existing directory instead of target file is an error. `status:"error"` and per-object HRESULT indicate partial error; successful files are saved. StartupTrace does not get original bytes and user file names.

### Compatibility with original COM contract

Original `IExternalHelper` saves IID, types, order vtable and DISPID **1–35**; API 1.0.0/1.1.0/1.2.0/1.3.0/1.4.0/1.5.0/1.6.0 methods are available through additive `IDispatch` with DISPID **100–249**. Old typelib does not declare new functions, so for calls from scripts should be addressed through dynamic `window.external`, not expecting them in previous statically typed interface. Calls with wrong number or types of parameters are rejected through COM-errors (`DISP_E_BADPARAMCOUNT`, `DISP_E_TYPEMISMATCH`), out of context — where applicable — `E_UNEXPECTED`.

[`src/contracts/fbe.idl`](../src/contracts/fbe.idl), [`src/fbe/ExternalHelper.cpp`](../src/fbe/ExternalHelper.cpp), [`src/fbe/scripts/ScriptingApi.inl`](../src/fbe/scripts/ScriptingApi.inl), [`src/fbe/scripts/ScriptingStage2.inl`](../src/fbe/scripts/ScriptingStage2.inl) and [`src/fbe/scripts/ScriptingDiagnostics.inl`](../src/fbe/scripts/ScriptingDiagnostics.inl), [`src/fbe/scripts/ScriptingBinary.inl`](../src/fbe/scripts/ScriptingBinary.inl), [`src/fbe/scripts/ScriptBinaryDocument.h`](../src/fbe/scripts/ScriptBinaryDocument.h) and [`src/fbe/scripts/ScriptBinaryEdit.h`](../src/fbe/scripts/ScriptBinaryEdit.h) are compatible with the original COM contract.

<!-- method-source: Dialogs, clipboard, and status stack in API 1.4.0 -->

Relevant implementation files include [`ScriptExtendedDialogs.h`](../src/fbe/scripts/ScriptExtendedDialogs.h), [`ScriptClipboard.h`](../src/fbe/scripts/ScriptClipboard.h), [`ScriptStatus.h`](../src/fbe/scripts/ScriptStatus.h), and [`ScriptingStage3C.inl`](../src/fbe/scripts/ScriptingStage3C.inl). The editor retains its existing HTML paste and book-saving workflows.

The dialogs, text and HTML clipboard methods, and status-bar stack added in **API 1.4.0** (DISPIDs 153–163) require an open book and are available in Body, Description and Source. These methods do not insert data into the book or create undo operations. Arguments are positional `BSTR` strings. An incorrect type or argument count results in a COM error. Strings must contain valid UTF-16 without embedded NUL.

Dialogs belong to the main window, return focus after closing and block re-entry through COM until closed. Parameter errors are returned as JSON `{"status":"error","code":"invalid-options","hresult":"0x80070057","message":"..."}` without opening a blank window; failure to create dialog is `dialog-failed`, unavailable owner is `owner-unavailable`. Cancel is a typical result.

<a id="en-api-showmessage"></a>

### `ShowMessage(message, title, buttons, icon)`

**Purpose:** `ShowMessage(message, title, buttons, icon)` displays a message with specified buttons and icon.

**Signature and parameters:** `window.external.ShowMessage(message, title, buttons, icon)`.

DISPID **153** · FBE Next API 1.4.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `message` | Yes | message string. |
| `title` | Yes | Title string. |
| `buttons` | Yes | String: `ok`, `okcancel`, `yesno` or `yesnocancel`. |
| `icon` | Yes | String: `none`, `info`, `warning`, `error` or `question`. |

**Return value:** JSON-string with `status` and `button`; cancellation has `status:"cancelled"`.

**Behavior, limitations and errors:** Message and title — up to 32767 UTF-16 units each.

`buttons` accepts `ok`, `okcancel`, `yesno`, and `yesnocancel`. `icon` accepts `none`, `info`, `warning`, `error`, and `question`. The dialog uses the standard FBE message box and theme infrastructure.

Confirmation returns `button: "ok"` or `"yes"`; «No» is not considered a cancellation. Old `MsgBox`, `AskYesNo` and `GetModalResult` maintain their contract.

**Example and result**

```javascript
function Run() {
    try {
        var result = window.external.ShowMessage("Продолжить?", "Проверка", "yesnocancel", "question");
        // No: {"status":"ok","button":"no"}
        // Cancel: {"status":"cancelled","button":"cancel"}
        window.external.MsgBox(result);
    } catch (e) { window.external.MsgBox("Ошибка: " + (e.description || e.message)); }
}
```

**Expected result:** After choosing «No», `{"status":"ok","button":"no"}`; Esc or «Cancel» return to `{"status":"cancelled","button":"cancel"}`.

<a id="en-api-selectfromlist"></a>

### `SelectFromList(optionsJson)`

**Purpose:** Allows selecting one element by stable ID.

**Signature and parameters:** `window.external.SelectFromList(optionsJson)`.

DISPID **154** · FBE Next API 1.4.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `optionsJson` | Yes | JSON string with operation parameters; fields, default values, and limitations are described below. |

**Return value:** JSON-string: `{"status":"ok","selectedId":"..."}`, cancel or error.

**Behavior, limitations and errors:** Selection of one standard Win32 list line with Enter/Esc, keyboard navigation, resizing and scrolling of long captions.

`items` is required and not empty. Each element contains only `id` and `label`; `id` is non-empty, unique, up to 256 UTF-16 units. Signature, header and invitation — up to 4096 units; JSON — up to 1 MiB units, list — up to 2048 elements. `title`, `prompt`, `selectedId` are optional. Unknown pre-ID, duplicate keys/ID, invalid Unicode and unknown fields give `invalid-options`. Without pre-selection, the first element is selected. Returns stable ID, not text or index. Cancel: `{"status":"cancelled"}`.

**Example and result**

```javascript
function Run() {
    try {
        var result = window.external.SelectFromList(
            '{"title":"Жанр","prompt":"Выберите жанр","items":[' +
            '{"id":"sf","label":"Фантастика"},{"id":"prose","label":"Проза"}],' +
            '"selectedId":"sf"}');
        // For example: {"status":"ok","selectedId":"prose"}
        window.external.MsgBox(result);
    } catch (e) { window.external.MsgBox("Ошибка: " + (e.description || e.message)); }
}
```

**Expected result:** When choosing 'Prose', returns `{"status":"ok","selectedId":"prose"}`; when cancelled, returns `{"status":"cancelled"}`.

<a id="en-api-selectmultiplefromlist"></a>

### `SelectMultipleFromList(optionsJson)`

**Purpose:** Offers to select multiple elements by stable IDs.

**Signature and parameters:** `window.external.SelectMultipleFromList(optionsJson)`.

DISPID **155** · FBE Next API 1.4.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `optionsJson` | Yes | JSON string with operation parameters; fields, default values, and limitations are described below. |

**Return value:** JSON-string with `status` and array `selectedIds`; allows for empty selection.

**Behavior, limitations and errors:** Limits and structure of elements match `SelectFromList`; instead of `selectedId`, an optional array `selectedIds` is used. Allows for empty selection; array `items` must contain at least one element.

Standard list supports Ctrl/Shift and keyboard navigation. IDs are returned in the original list order. Confirmation of empty selection: `{"status":"ok","selectedIds":[]}`; cancellation: `{"status":"cancelled"}`. Missing and repeated provisional IDs are not allowed.

**Example and result**

```javascript
function Run() {
    try {
        var result = window.external.SelectMultipleFromList(
            '{"title":"Жанры","items":[{"id":"sf","label":"Фантастика"},' +
            '{"id":"prose","label":"Проза"}],"selectedIds":["prose","sf"]}');
        // {"status":"ok","selectedIds":["sf","prose"]}
        window.external.MsgBox(result);
    } catch (e) { window.external.MsgBox("Ошибка: " + (e.description || e.message)); }
}
```

**Expected result:** If both genres are confirmed, returns `{"status":"ok","selectedIds":["sf","prose"]}` in the order of the original list.

<a id="en-api-choosecolor"></a>

### `ChooseColor(initialColor)`

**Purpose:** Opens a system color selection dialog.

**Signature and parameters:** `window.external.ChooseColor(initialColor)`.

DISPID **156** · FBE Next API 1.4.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `initialColor` | Yes | Color string in format `#RRGGBB`. |

**Return value:** JSON-string with `color` in uppercase or status of cancellation/error.

**Behavior, limitations and errors:** The input hexadecimal digits register is arbitrary; the result is normalized to the upper case.

Uses a system dialog compatible with Windows 7. Its appearance remains system-dependent; this method does not change the color of text or the appearance of the book. An invalid color line gives `invalid-options`.

**Example and result**

```javascript
function Run() {
    try {
        var result = window.external.ChooseColor("#3366cc");
        // Confirmed: {"status":"ok","color":"#3366CC"}
        // Cancel: {"status":"cancelled"}
        window.external.MsgBox(result);
    } catch (e) { window.external.MsgBox("Ошибка: " + (e.description || e.message)); }
}
```

**Expected result:** Confirmation of the original color returns `{"status":"ok","color":"#3366CC"}`. The book does not change.

<a id="en-api-getclipboardtext"></a>

### `GetClipboardText()`

**Purpose:** Reads Unicode-text from the system clipboard.

**Signature and parameters:** `window.external.GetClipboardText()`.

DISPID **157** · FBE Next API 1.4.0.

Takes no parameters.

**Return value:** string `BSTR`; `""`, if there is no text format.

**Behavior, limitations and errors:** Reads `CF_UNICODETEXT`.

If there is no text format, it returns `""`. A busy buffer, a broken/unfinished line, invalid Unicode, or exceeding size limit gives a COM-error. The method does not modify the buffer. There is no dialog for cancellation.

**Example and result**

```javascript
function Run() {
    try {
        var text = window.external.GetClipboardText();
        // For example: "First line\r\nSecond line 😀"
        window.external.MsgBox(text);
    } catch (e) { window.external.MsgBox("Ошибка: " + (e.description || e.message)); }
}
```

**Expected result:** If the buffer is "First line\r\nSecond line 😀", this text is displayed with a line break. The buffer and book remain unchanged.

<a id="en-api-setclipboardtext"></a>

### `SetClipboardText(text)`

**Purpose:** Publishes Unicode-text to the system clipboard.

**Signature and parameters:** `window.external.SetClipboardText(text)`.

DISPID **158** · FBE Next API 1.4.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `text` | Yes | Text string. |

**Return value:** Returns `true` after successful publication; failure to publish causes a COM-error.

**Behavior, limitations and errors:** Publishes `CF_UNICODETEXT`. An empty string is allowed: `SetClipboardText("")` publishes a valid empty text.

Limit is 1 MiB of UTF-16 units; memory includes the terminating NUL. Validation and preparation are done before the buffer is replaced, so invalid text retains the previous content. Access/distribution errors give a COM-error. Formats of the previous content are replaced, no insertion into the book.

**Example and result**

```javascript
function Run() {
    try {
        window.external.SetClipboardText("Привет, мир!\r\n😀");
    } catch (e) { window.external.MsgBox("Ошибка: " + (e.description || e.message)); }
}
```

**Expected result:** The buffer contains «Hello, world!» and 😀 on the next line. The previous content is replaced; the book remains unchanged.

<a id="en-api-getclipboardhtml"></a>

### `GetClipboardHtml()`

**Purpose:** Reads an HTML fragment from the system clipboard and sanitizes the returned HTML.

**Signature and parameters:** `window.external.GetClipboardHtml()`.

DISPID **159** · FBE Next API 1.4.0.

Takes no parameters.

**Return value:** The sanitized HTML string, or `""` if the clipboard contains no HTML.

**Behavior, limitations and errors:** Reads the format `HTML Format`.

Uses common `ReadClipboardFragment`/`HtmlPasteSanitizer`: checks byte ranges CF_HTML, UTF-8, size up to 2 MiB and supported markup. Absence of HTML returns `""`; corruption, busy and unsupported unsafe fragment give COM-error. `Legacy` does not imply safety. Reading does not create DOM, does not execute scripts and does not load external resources.

**Example and result**

```javascript
function Run() {
    try {
        var html = window.external.GetClipboardHtml();
        // For example: "<p><strong>Цитата 😀</strong></p>".
        window.external.MsgBox(html);
    } catch (e) { window.external.MsgBox("Ошибка: " + (e.description || e.message)); }
}
```

**Expected result:** To display a safe quote, for example, `<p><strong>Цитата 😀</strong></p>` is shown. Reading does not insert it into the book.

<a id="en-api-setclipboardhtml"></a>

### `SetClipboardHtml(html, plainText)`

**Purpose:** Publishes safe HTML together with its plain text representation.

**Signature and parameters:** `window.external.SetClipboardHtml(html, plainText)`.

DISPID **160** · FBE Next API 1.4.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `html` | Yes | HTML string to sanitize and publish. |
| `plainText` | Yes | String: explicitly specified plain text representation of HTML. |

**Return value:** `true` after both formats have been successfully published.

**Behavior, limitations and errors:** Publishes normalized `HTML Format` and explicitly passed `CF_UNICODETEXT` as one OLE `IDataObject`.

Both arguments are required. The plain text is limited to 1 MiB of UTF-16 code units, and the complete CF_HTML payload including its header is limited to 2 MiB. Offsets count UTF-8 bytes. Empty HTML is allowed. The built-in sanitizer removes active content when it can produce a safe normalized fragment. It rejects unsafe URLs, unsupported complex or internal fragments, and `Legacy`. Validation or preparation errors leave the clipboard intact. Failure to publish raises a COM error. The call leaves the internal FBE copy marker unset. Ctrl+V and its Undo still use the standard editor behavior. Clipboard contents are excluded from logs and diagnostic files.

**Example and result**

```javascript
function Run() {
    try {
        window.external.SetClipboardHtml("<p><b>Цитата 😀</b></p>", "Цитата 😀"); // true
    } catch (e) { window.external.MsgBox("Ошибка: " + (e.description || e.message)); }
}
```

**Expected result:** In the buffer are the normalized HTML `<p><strong>Цитата 😀</strong></p>` and the text «Quote 😀». The book and Undo remain unchanged.

<a id="en-api-pushstatusbartext"></a>

### `PushStatusBarText(text)`

**Purpose:** Temporarily overrides the status bar text with a script token.

**Signature and parameters:** `window.external.PushStatusBarText(text)`.

DISPID **161** · FBE Next API 1.4.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `text` | Yes | Text string. |

**Return value:** String token required for `PopStatusBarText`.

**Behavior, limitations and errors:** PushStatusBarText(text) — displays a message up to 4096 UTF-16 units, including empty; depth — up to 64 messages per context and up to 256 active contexts in the thread. Outside of context — `E_UNEXPECTED`, exceeding limit — COM-error. Neighboring fields of the status bar do not change. Priority: incremental search → top-level script message → current temporary message → document context. Queue of general UI messages is not manually processed.

**Example and result**

```javascript
function Run() {
    try {
        var token = window.external.PushStatusBarText("Обработка книги...");
        try {
            // Run the script operation here.
        } finally {
            window.external.PopStatusBarText(token);
        }
    } catch (e) { window.external.MsgBox("Ошибка: " + (e.description || e.message)); }
}
```

**Expected result:** PushStatusBarText(text) — during operation shows 'Processing book...', after `finally` returns to the current editor state.

<a id="en-api-popstatusbartext"></a>

### `PopStatusBarText(token)`

**Purpose:** PopStatusBarText(token) — removes the top message from the current script's status bar stack.

**Signature and parameters:** `window.external.PopStatusBarText(token)`.

DISPID **162** · FBE Next API 1.4.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `token` | Yes | String: opaque token obtained by the corresponding method in this context. |

**Return value:** PopStatusBarText(token) — `true`; invalid or not top token causes COM-error.

**Behavior, limitations and errors:** PopStatusBarText(token) — LIFO order is used. Foreign, repeated, cleared or not top token causes COM-error without changing the stack. Script termination, including JScript/COM exception, automatically removes remaining messages. Nested script owns its own stack and cannot remove messages from parent. Closing or replacing a document clears related window messages.

**Example and result**

```javascript
function Run() {
    try {
        var first = window.external.PushStatusBarText("Первое");
        var second = window.external.PushStatusBarText("Второе");
        window.external.PopStatusBarText(second); // PopStatusBarText(token) (JScript comment) — true; back to 'First'
        window.external.PopStatusBarText(first);  // PopStatusBarText(token) (JScript comment) — true; current editor state
    } catch (e) { window.external.MsgBox("Ошибка: " + (e.description || e.message)); }
}
```

**Expected result:** PopStatusBarText(token) — after removing the second message shows 'First' again, after removing the first shows the current editor state.

<a id="en-api-clearstatusbartext"></a>

### `ClearStatusBarText()`

**Purpose:** ClearStatusBarText() — clears all current script's status messages.

**Signature and parameters:** `window.external.ClearStatusBarText()`.

DISPID **163** · FBE Next API 1.4.0.

Takes no parameters.

**Return value:** ClearStatusBarText() — `true`, including empty stack.

**Behavior, limitations and errors:** ClearStatusBarText() — parent script messages and system state are not cleared; empty stack is allowed. Outside of context — COM-error. After clearing, the current state is displayed, not the saved copy of the old label. Previous `SetStatusBarText` retains its action; its temporary message becomes visible after script scope removal.

**Example and result**

```javascript
function Run() {
    try {
        window.external.PushStatusBarText("Временное сообщение");
        window.external.ClearStatusBarText(); // true
    } catch (e) { window.external.MsgBox("Ошибка: " + (e.description || e.message)); }
}
```

**Expected result:** The temporary message disappears; parent script messages and the default state are preserved.

<a id="en-document-controller-scripts"></a>

<a id="en-fbe-286-compatibility"></a>

## FBE 2.8.6 API compatibility

The table covers all 19 names in the original FBE 2.8.6 Readme. Add `"executionMode":"classic-286"` to the Script Card of a regular controller `.js`, then run it from the script menu in Body or Description.

In classic mode, opening, creating, applying XML, setting the encoding and saving with classic arguments return no value. Failures raise an exception with details in `e.description` and `e.message`. Validation returns `true` on success and raises an exception for invalid XML. The message includes the line and column when available. `OpenDocument(path)` checks the schema before opening. Relative paths are resolved from the working directory. Classic `SaveDocumentAs(path)` and `SaveDocumentCopy(path)` can replace an existing file. Extended arguments use the Next contract.

Use `document` or `window.document` to access the current book. Retrieve elements and selection again after switching books. The controller provides `MsgBox`, `AskYesNo`, `InputBox` and `apiRunCmd(path)`. The last helper runs a regular script in the open book and accepts paths relative to the controller’s folder.

For `SelectFolder()` and `SelectSaveFile()`, no arguments, a title alone or multiple positional strings select the classic string result. A single string beginning with `{` after whitespace selects the Next JSON contract. To use a title beginning with that character, pass `""` as the second positional argument. [Batch examples](#en-document-controller-scripts)

| FBE 2.8.6 method | Category | FBE Next implementation |
| --- | --- | --- |
| [`GetXMLDocument()`](#en-api-getxmldocument) | Same name with additional behavior | The XML backend supplies a snapshot, which is parsed into a detached MSXML 6 DOM. |
| [`GetXML()`](#en-api-getxml) | Same name with additional behavior | Uses the [`GetSourceText()`](#en-api-getsourcetext) backend and sets the save encoding in the declaration in visual modes. |
| [`SetXMLDocument(doc)`](#en-api-setxmldocument) | Same name with additional behavior | Serializes the supplied DOM, validates its XML and applies it through the XML backend. |
| [`SetXML(xml)`](#en-api-setxml) | Same name with additional behavior | Checks XML, its declaration and encoding before applying it through the [`ApplySourceText(xml, action)`](#en-api-applysourcetext) backend. |
| [`SaveDocument()`](#en-api-savedocument) | Compatibility wrapper | Forwards the call to the [`SaveCurrentDocument()`](#en-api-savecurrentdocument) handler. |
| [`SaveDocumentAs(path)`](#en-api-savedocumentas) | Same name with additional behavior | Uses the [`SaveCurrentDocumentAs(path, overwrite)`](#en-api-savecurrentdocumentas) handler and accepts optional `overwrite`. |
| [`SaveDocumentCopy(path)`](#en-api-savedocumentcopy) | Existing FBE Next method | Writes an independent copy. The current contract accepts optional `overwrite`. |
| [`OpenDocument(path)`](#en-api-opendocument) | Standalone implementation | Checks the input file or archive and opens the book through the document lifecycle controller. |
| [`NewDocument()`](#en-api-newdocument) | Standalone implementation | Creates a book from the initial template through the document lifecycle controller. |
| [`ValidateDocument()`](#en-api-validatedocument) | Compatibility wrapper | Shares the current-book validator with [`ValidateCurrentDocument(optionsJson)`](#en-api-validatecurrentdocument) and returns a Boolean. |
| [`ValidateXMLDocument(doc)`](#en-api-validatexmldocument) | Standalone implementation | Serializes the supplied MSXML DOM and checks it with the FB2 validator. |
| [`ValidateXML(xml)`](#en-api-validatexml) | Standalone implementation | Checks the supplied XML string with the same FB2 validator. |
| [`IsDocumentModified()`](#en-api-isdocumentmodified) | Existing FBE Next method | Reports whether the editor has unsaved changes. |
| [`GetDocumentEncoding()`](#en-api-getdocumentencoding) | Standalone implementation | Reads the save encoding, taking the declaration into account in Source. |
| [`SetDocumentEncoding(encoding)`](#en-api-setdocumentencoding) | Standalone implementation | Checks encoding support and whether the book can be written in it, then updates the save encoding or the declaration in the Source buffer. |
| [`SelectFolder()`](#en-api-selectfolder) | Yes | Selects an existing folder. Next JSON calls support multiple folders. |
| [`SelectFile()`](#en-api-selectfile) | Yes | Selects an existing file. |
| [`SelectSaveFile()`](#en-api-selectsavefile) | Yes | Selects a save path and confirms replacement. |
| [`CloseDocument()`](#en-api-closedocument) | Yes | Opens a clean Untitled book and continues the script. |

### FBE Next contracts

- **Switching books.** `OpenDocument(path[, mode[, validation]])` and `NewDocument([mode])` require a batch script (`.batch.js`) and return `true` after a successful transition. `NewDocument()` creates a clean Untitled book with no file path. The default `abort` mode refuses the transition if there are unsaved changes. `save` saves to the assigned path, `discard` drops the edits and `prompt` asks the user. Use `prompt` to choose a book in a multi-entry archive. An open Undo group or transaction blocks the transition.
- **Saving.** `SaveDocument()` requires an assigned path. `SaveDocumentAs(path[, overwrite])` and `SaveDocumentCopy(path[, overwrite])` default to `false`. To replace a target, explicitly pass the Boolean `true`. A successful `SaveDocumentAs()` makes the new path current. `SaveDocumentCopy()` writes an independent copy in the current format and preserves the open book's path, modified state and Undo/Redo history. All three return `true` on successful writing. In Source, `SaveDocument()` and `SaveDocumentAs()` refuse to save a modified buffer. First apply the buffer by switching to a visual mode. `SaveDocumentCopy()` validates the current buffer and writes a copy while preserving the editor state.
- **Reading XML.** `GetXML()` returns a string. In Source, it returns the current buffer even when the XML has syntax errors. Body and Description produce a book snapshot with the effective save encoding in its declaration. `GetXMLDocument()` parses the snapshot into a detached MSXML 6 DOM. DTDs and external resources are prohibited. Edits to that object take effect in the book after a successful `SetXMLDocument()`. Read failures return `null`.
- **Applying XML.** `SetXML(xml[, action])` and `SetXMLDocument(doc[, action])` return `true` after successful validation and application. In visual modes `action` is the Undo label and defaults to `XML`. In Source the change enters Scintilla's Undo history. The visual views receive it on leaving Source or before saving. XML 1.0 is supported. Omitting `encoding` preserves the current encoding. A supported new encoding becomes the save encoding. Attempts to change `standalone` or the XML version are rejected.
- **Validation.** `ValidateDocument()` returns `true` for a valid open book and `false` for invalid content or an operational failure. It checks the current buffer in Source and the current book in Body and Description. Use [`ValidateCurrentDocument(optionsJson)`](#en-api-validatecurrentdocument) for structured diagnostics. `ValidateXML()` and `ValidateXMLDocument()` check the supplied input as FB2 even with no book open and return a Boolean.
- **Encoding and state.** `GetDocumentEncoding()` returns an encoding name or `null`. `SetDocumentEncoding()` returns a Boolean. It changes the buffer declaration in Source and selects the encoding for the next save in Body and Description. `IsDocumentModified()` returns a Boolean and includes pending Source buffer edits.
- **Failures and exceptions.** Expected failures in the API 1.6.0 compatibility methods return `false` or `null`. `SaveDocumentCopy()`, `SaveCurrentDocument()` and `SaveCurrentDocumentAs()` report write errors through COM. Read [`GetLastScriptingError()`](#en-api-getlastscriptingerror) immediately. After an XML operation or `OpenDocument()`, [`GetLastSourceDiagnostic()`](#en-api-getlastsourcediagnostic) can supply a message, line and column. The wrong number or types of positional arguments raise a COM exception. Handle it with `try/catch`. `file-saved-editor-state-pending` means the write succeeded and the editor state needs checking before a retry.

### Choosing a method for new scripts

Choose an API according to the features, return data and portability your script needs.

| Task | Compatible method | FBE Next facilities |
| --- | --- | --- |
| Save the book | [`SaveDocument()`](#en-api-savedocument) | [`SaveCurrentDocument()`](#en-api-savecurrentdocument) |
| Save under a different name | [`SaveDocumentAs()`](#en-api-savedocumentas) | [`SaveCurrentDocumentAs(path, overwrite)`](#en-api-savecurrentdocumentas) |
| Validate the open book | [`ValidateDocument()`](#en-api-validatedocument) | [`ValidateCurrentDocument(optionsJson)`](#en-api-validatecurrentdocument) returns structured JSON. |
| Read XML | [`GetXML()`](#en-api-getxml) | [`GetSourceText()`](#en-api-getsourcetext) for source text, [`SerializeCurrentDocument()`](#en-api-serializecurrentdocument) for the complete current XML, subject to a string size limit. |
| Update XML | [`SetXML()`](#en-api-setxml) | [`ApplySourceText(xml, action)`](#en-api-applysourcetext) applies validated XML through the editor. |
| Process several books | [`OpenDocument()`](#en-api-opendocument) | [`RunDocumentScriptEx`](#en-api-rundocumentscriptex), [`CloseCurrentDocument`](#en-api-closecurrentdocument) and [`ExitApplication`](#en-api-exitapplication) control script execution, book closure and application exit. |

### Porting to a batch script (.batch.js)

Save the example as `migrate.batch.js` in the Scripts folder as UTF-8 with or without a BOM. A `.batch.js` controller runs in its own JScript engine and can switch books. An ordinary `.js` runs in the current book's MSHTML. After each switch, obtain `window.document` again. When editing XML, request a new snapshot with `GetXMLDocument()`. Run existing `.js` files with [`RunDocumentScript(path)`](#en-api-rundocumentscript) or [`RunDocumentScriptEx`](#en-api-rundocumentscriptex), which returns a more detailed result. Use a visual view to run the child script.

```javascript
function Run() {
    var api = window.external;
    if (!api.OpenDocument("D:\\Books\\Input.fb2"))
        throw new Error(api.GetLastScriptingError());

    // Process the open book.
    if (!api.ValidateDocument())
        throw new Error(api.GetLastSourceDiagnostic());
    try {
        api.SaveDocumentCopy("D:\\Books\\Output.fb2");
    } catch (error) {
        throw new Error(api.GetLastScriptingError());
    }
    if (!api.NewDocument("discard"))
        throw new Error(api.GetLastScriptingError());
}
```

For the next book, repeat the open and processing steps with a new path. Use `NewDocument("discard")` or `CloseCurrentDocument("discard")` after writing the copy successfully if it is safe to discard the remaining edits. To quit after all books have been processed, call `ExitApplication()` and check its result. On failure, stop processing and capture the diagnostics before making another operation call.

## Batch scripts (.batch.js) and batch processing

The Views column refers to the active editor view when the method is called. A regular `.js` starts in Body or Description and can then switch views. Without an open book applies to calls from a running controller, for example after `CloseCurrentDocument()`. The noninteractive column applies to a child `.js` started by `RunDocumentScriptEx` with `interactive:false`. A blocked method is rejected even with arguments that normally suppress its dialog, such as `SaveBinary(path, data, false)`. Allowed calls still have to meet the other columns and the requirements in the article.

Save the batch script as UTF-8 (with or without a BOM) with a `.batch.js` suffix in the Scripts folder and run it from the Scripts menu. The controller's `Run()`, variables and loops live in a separate JScript engine. `window.external` stays stable. `window.document` returns the current book's DOM or `null` when no book is open. Fetch it again after switching books. `RunDocumentScript` runs ordinary scripts in the current book's MSHTML with the usual globals and dialogs.

The lifecycle modes are `abort` (default), `save`, `discard` and `prompt`. With unsaved edits, `save` requires an assigned path, `discard` proceeds without saving, `prompt` displays the standard dialog, and `abort` rejects the operation. Open document transactions or Undo groups block the transition. Expected failures return `false` or `null` for getters. Use `GetLastScriptingError()` for error codes and `GetLastSourceDiagnostic()` for available XML information and positions. Invalid argument counts or types raise COM errors.

See [FBE 2.8.6 API compatibility](#en-fbe-286-compatibility) for the signatures, return values and failure handling used when porting scripts.

The [batch-processing example](examples/batch-processing.batch.js) validates FB2, writes `_DONE` copies, verifies SHA-256, moves the originals and writes a TXT report. Before opening a book it uses `AreSameDirectory` to check physical identities of the input, output and archive directories. Recursive mode also checks the actual subdirectories it can visit and skips junctions and symbolic links. The optional `userScripts` array takes `{id, arguments}` objects with a catalog UID or an absolute path. After an unsuccessful child run the controller closes the book without saving.

### Checking Script Card batch compatibility

- `unknown` is the default for missing, changed, or unverified revisions.
- `interactive` identifies a revision that requires user input.
- `safe` identifies a current SHA-256 revision tested for unattended completion and failure paths.
- `conditional` requires the scalar values listed in `batchArguments`, such as `{"renumberNotes":true}`.

Positive compatibility requires `sourceRevision.reviewStatus:"reviewed"`, a matching SHA-256 digest, and a complete, empty external dependency list. A digest covers either the raw file or its bytes excluding the embedded card comment, according to the card format. Review the load and execution paths, missing input, errors and cancellation. Test on a copy by calling `RunDocumentScriptEx(id, '{"interactive":false,"arguments":{"renumberNotes":true}}')`, then check `status`, `result`, `errors`, `documentChanged`, and the contents of the book.

Scripts execute in the MSHTML editor context. FBE intercepts its dialog APIs and available calls in the current MSHTML window, including `alert`, `confirm`, `prompt`, `showModalDialog`, `showModelessDialog`, `open`, and `print`. FBE records blocked calls even if a script catches the exception. An unattended child is prohibited from saving or exporting the book, changing the active document, or launching another child. Isolation does not extend to arbitrary ActiveX dialogs, other windows, or retained object references. The controller decides what to do with the document after any non-`ok` result.

An ordinary .js script uses the current book’s MSHTML globals. In a controller, access `window.document` and `window.external` explicitly. OpenDocument, NewDocument, CloseCurrentDocument and RunDocumentScript require a controller. In an ordinary script they return false and document-controller-required.

Keep the ordinary script’s Run() in format.js. In the adjacent format-all.batch.js file, open a book, call format.js, write a copy and leave a clean Untitled document. Call ExitApplication() after processing to quit the editor.

```javascript
function Run() {
    var api = window.external;
    var formatter = api.CombinePath(api.GetCurrentScriptDirectory(), "format.js");
    if (!api.OpenDocument("D:\\Books\\Input.fb2") ||
        !api.RunDocumentScript(formatter) ||
        !api.SaveDocumentCopy("D:\\Books\\Output.fb2") ||
        !api.NewDocument("discard")) {
        throw new Error(api.GetLastScriptingError());
    }
}
```

<!-- method-source: Document lifecycle, XML and encoding in API 1.6.0 -->

In save mode, an edited Source buffer is validated and synchronized with Design before writing. A pre-write failure preserves the buffer and history. The file-saved-editor-state-pending code means the file was physically written and the document switch stopped.

The XML API supports XML 1.0. Omitting encoding retains the current encoding. Supplying a supported encoding sets the save encoding, like SetDocumentEncoding. Changes to standalone and other XML versions fail with unsupported-xml-declaration. In Source, SetXML and SetXMLDocument add one Scintilla undo action on top of existing edits. Design receives the current XML on leaving Source or before saving.

<a id="en-api-opendocument"></a>

### `OpenDocument(path[, mode[, validation]])`

**Purpose:** Opens FB2, FBD or a ZIP/RAR archive by local or UNC path. Relative paths are resolved from the working directory. Failure leaves the previous book open.

**Signature and parameters:** `window.external.OpenDocument(path[, mode[, validation]])`.

DISPID **169** · FBE Next API 1.6.0.

**Return value:** Boolean.

**Behavior, limitations and errors:** Run from a `.batch.js` file. For a multi-book archive, `prompt` shows the entry picker. Other modes return `archive-entry-required`.

The second argument controls unsaved changes and accepts `abort` (default), `save`, `discard` or `prompt`. The third argument selects validation:

- `normal` uses standard Next opening and is the Next default.
- `strict` validates the FB2 against the bundled XSD before switching books.
- `repair` validates the FB2, sorts elements in `title-info`, `src-title-info`, `document-info` and `publish-info` if they are out of XSD order, and validates again. A repaired book opens with unsaved changes. Failure preserves the previous book and its edits.

Pass `undefined` as the second argument to select validation and retain `abort`. Read `GetLastSourceDiagnostic()` immediately after opening for the original violation, sections changed and the revalidation result when applicable. `OpenDocument()` keeps the source file intact. `ValidateXML()` and `ValidateXMLDocument()` validate the supplied XML without applying repairs. In classic mode, `OpenDocument(path)` follows the 2.8.6 contract. Reopening the same book after saving its edits loads the saved data. When the input already needs repair, save or discard the current edits separately before reopening.

See also · [`NewDocument()`](#en-api-newdocument), [`CloseCurrentDocument()`](#en-api-closecurrentdocument), [`RunDocumentScript()`](#en-api-rundocumentscript), [`RunDocumentScriptEx()`](#en-api-rundocumentscriptex).

**Example and result**

```javascript
function Run() {
    return window.external.OpenDocument("D:\\Books\\Пример.fb2");
}
```

**Expected result:** Opens FB2, FBD or a ZIP/RAR archive by local or UNC path. Relative paths are resolved from the working directory. Failure leaves the previous book open.

<a id="en-api-closecurrentdocument"></a>

### `CloseCurrentDocument([mode])`

**Purpose:** Closes the book. Calling again with no open book is allowed.

**Signature and parameters:** `window.external.CloseCurrentDocument([mode])`.

DISPID **170** · FBE Next API 1.6.0.

**Return value:** Boolean.

**Behavior, limitations and errors:** Run from a `.batch.js` file.

**Example and result**

```javascript
function Run() {
    return window.external.CloseCurrentDocument();
}
```

**Expected result:** Closes the book. Calling again with no open book is allowed.

<a id="en-api-newdocument"></a>

### `NewDocument([mode])`

**Purpose:** Creates a clean Untitled book from the initial FB2 template with no path.

**Signature and parameters:** `window.external.NewDocument([mode])`.

DISPID **171** · FBE Next API 1.6.0.

**Return value:** Boolean.

**Behavior, limitations and errors:** Run from a `.batch.js` file.

See also · [`OpenDocument()`](#en-api-opendocument), [`CloseCurrentDocument()`](#en-api-closecurrentdocument), [`ExitApplication()`](#en-api-exitapplication).

**Example and result**

```javascript
function Run() {
    return window.external.NewDocument();
}
```

**Expected result:** Creates a clean Untitled book from the initial FB2 template with no path.

<a id="en-api-isdocumentopen"></a>

### `IsDocumentOpen()`

**Purpose:** Returns true for an open book, including a clean Untitled.

**Signature and parameters:** `window.external.IsDocumentOpen()`.

DISPID **172** · FBE Next API 1.6.0.

**Return value:** Boolean.

**Behavior, limitations and errors:** GetLastScriptingError reports failure details.

**Example and result**

```javascript
function Run() {
    return window.external.IsDocumentOpen();
}
```

**Expected result:** Returns true for an open book, including a clean Untitled.

<a id="en-api-exitapplication"></a>

### `ExitApplication([mode])`

**Purpose:** Schedules a normal shutdown. The mode is rechecked after Run exits.

**Signature and parameters:** `window.external.ExitApplication([mode])`.

DISPID **173** · FBE Next API 1.6.0.

**Return value:** Boolean.

**Behavior, limitations and errors:** GetLastScriptingError reports failure details.

**Example and result**

```javascript
function Run() {
    return window.external.ExitApplication();
}
```

**Expected result:** Schedules a normal shutdown. The mode is rechecked after Run exits.

<a id="en-api-getxml"></a>

### `GetXML()`

**Purpose:** Returns complete XML. Source returns the current buffer, including malformed XML.

**Signature and parameters:** `window.external.GetXML()`.

DISPID **174** · FBE Next API 1.6.0.

**Return value:** The described value or `null` on failure.

**Behavior, limitations and errors:** GetLastScriptingError reports failure details.

See also · [`GetXMLDocument()`](#en-api-getxmldocument), [`GetSourceText()`](#en-api-getsourcetext), [`SerializeCurrentDocument()`](#en-api-serializecurrentdocument), [`SetXML()`](#en-api-setxml).

**Example and result**

```javascript
function Run() {
    return window.external.GetXML();
}
```

**Expected result:** Returns complete XML. Source returns the current buffer, including malformed XML.

<a id="en-api-getxmldocument"></a>

### `GetXMLDocument()`

**Purpose:** Returns an independent MSXML 6 XML DOM. DTDs and external resources are disabled.

**Signature and parameters:** `window.external.GetXMLDocument()`.

DISPID **175** · FBE Next API 1.6.0.

**Return value:** The described value or `null` on failure.

**Behavior, limitations and errors:** GetLastScriptingError reports failure details.

See also · [`GetXML()`](#en-api-getxml), [`SetXMLDocument()`](#en-api-setxmldocument), [`ValidateXMLDocument()`](#en-api-validatexmldocument), [`GetSourceText()`](#en-api-getsourcetext).

**Example and result**

```javascript
function Run() {
    var xml = window.external.GetXMLDocument();
    if (!xml) return null;
    xml.setProperty("SelectionNamespaces", "xmlns:fb='http://www.gribuser.ru/xml/fictionbook/2.0'");
    return xml.selectSingleNode("//fb:book-title");
}
```

**Expected result:** Returns an independent MSXML 6 XML DOM. DTDs and external resources are disabled.

<a id="en-api-setxml"></a>

### `SetXML(xml[, action])`

**Purpose:** Validates and applies XML to the book. The optional action names the Design Undo operation.

**Signature and parameters:** `window.external.SetXML(xml[, action])` or `window.external.SetXML(xml, withUndo[, action])`.

DISPID **176** · FBE Next API 1.6.0.

**Return value:** The Next forms return a Boolean. The explicit FBE 2.8.7 Boolean form returns `undefined` on success and throws an exception with diagnostics on failure.

**Behavior, limitations and errors:** The Next form accepts an optional string operation name. The FBE 2.8.7 form takes a Boolean second argument and an optional string third argument. `true` adds one Undo action for a real change. An empty or omitted name uses `XML document change`. Source view uses its standard Undo and Redo labels. `false` clears the document's Undo and Redo in all views after success, including an equivalent XML call. An equivalent call preserves the modified flag. The name is ignored with `false`. A one-argument call remains undoable in Next and preserves the existing `classic-286` contract. An open undo group prevents the explicit operation. GetLastScriptingError reports ordinary Next failures.

See also · [`SetXMLDocument()`](#en-api-setxmldocument), [`ApplySourceText()`](#en-api-applysourcetext), [`ValidateXML()`](#en-api-validatexml), [`GetXML()`](#en-api-getxml).

**Example and result**

```javascript
function Run() {
    return window.external.SetXML(window.external.GetXML());
}
```

**Expected result:** Validates and applies XML to the book. The optional action names the Design Undo operation.

<a id="en-api-setxmldocument"></a>

### `SetXMLDocument(doc[, action])`

**Purpose:** Applies an MSXML document. Edits to the object take effect in the book on this call.

**Signature and parameters:** `window.external.SetXMLDocument(doc[, action])` or `window.external.SetXMLDocument(doc, withUndo[, action])`.

DISPID **177** · FBE Next API 1.6.0.

**Return value:** The Next forms return a Boolean. The explicit FBE 2.8.7 Boolean form returns `undefined` on success and throws an exception with diagnostics on failure.

**Behavior, limitations and errors:** `doc` is an MSXML document. See [SetXML](#en-api-setxml) for dispatch, operation naming, and Undo and Redo behavior. An open undo group prevents the explicit operation.

See also · [`GetXMLDocument()`](#en-api-getxmldocument), [`SetXML()`](#en-api-setxml), [`ApplySourceText()`](#en-api-applysourcetext), [`ValidateXMLDocument()`](#en-api-validatexmldocument).

**Example and result**

```javascript
function Run() {
    return window.external.SetXMLDocument(window.external.GetXMLDocument());
}
```

**Expected result:** Applies an MSXML document. Edits to the object take effect in the book on this call.

<a id="en-api-validatexml"></a>

### `ValidateXML(xml)`

**Purpose:** Checks an external XML string against the FB2 rules, including when no book is open.

**Signature and parameters:** `window.external.ValidateXML(xml)`.

DISPID **178** · FBE Next API 1.6.0.

**Return value:** Boolean.

**Behavior, limitations and errors:** GetLastScriptingError reports failure details.

See also · [`ValidateXMLDocument()`](#en-api-validatexmldocument), [`ValidateDocument()`](#en-api-validatedocument), [`ValidateSourceText()`](#en-api-validatesourcetext), [`SetXML()`](#en-api-setxml).

**Example and result**

```javascript
function Run() {
    return window.external.ValidateXML("<wrong/>");
}
```

**Expected result:** Checks an external XML string against the FB2 rules, including when no book is open.

<a id="en-api-validatexmldocument"></a>

### `ValidateXMLDocument(doc)`

**Purpose:** Checks an external XML DOM against the FB2 rules, including when no book is open.

**Signature and parameters:** `window.external.ValidateXMLDocument(doc)`.

DISPID **179** · FBE Next API 1.6.0.

**Return value:** Boolean.

**Behavior, limitations and errors:** GetLastScriptingError reports failure details.

See also · [`ValidateXML()`](#en-api-validatexml), [`ValidateDocument()`](#en-api-validatedocument), [`GetXMLDocument()`](#en-api-getxmldocument), [`SetXMLDocument()`](#en-api-setxmldocument).

**Example and result**

```javascript
function Run() {
    return window.external.ValidateXMLDocument(window.external.GetXMLDocument());
}
```

**Expected result:** Checks an external XML DOM against the FB2 rules, including when no book is open.

<a id="en-api-validatedocument"></a>

### `ValidateDocument()`

**Purpose:** Validates the current book. Use ValidateCurrentDocument for detailed JSON.

**Signature and parameters:** `window.external.ValidateDocument()`.

DISPID **180** · FBE Next API 1.6.0.

**Return value:** Boolean.

**Behavior, limitations and errors:** GetLastScriptingError reports failure details.

See also · [`ValidateCurrentDocument()`](#en-api-validatecurrentdocument), [`ValidateXML()`](#en-api-validatexml), [`ValidateXMLDocument()`](#en-api-validatexmldocument), [`GetLastSourceDiagnostic()`](#en-api-getlastsourcediagnostic).

**Example and result**

```javascript
function Run() {
    return window.external.ValidateDocument();
}
```

**Expected result:** Validates the current book. Use ValidateCurrentDocument for detailed JSON.

<a id="en-api-savedocument"></a>

### `SaveDocument()`

**Purpose:** Provides a name-compatible wrapper for FBE 2.8.6 scripts. It uses the [`SaveCurrentDocument()`](#en-api-savecurrentdocument) handler. Untitled requires `SaveDocumentAs`.

**Signature and parameters:** `window.external.SaveDocument()`.

DISPID **181** · FBE Next API 1.6.0.

**Return value:** Boolean.

**Behavior, limitations and errors:** GetLastScriptingError reports failure details.

See also · [`SaveCurrentDocument()`](#en-api-savecurrentdocument), [`SaveDocumentAs()`](#en-api-savedocumentas), [`SaveDocumentCopy()`](#en-api-savedocumentcopy).

**Example and result**

```javascript
function Run() {
    return window.external.SaveDocument();
}
```

**Expected result:** Saves through SaveCurrentDocument. Untitled requires SaveDocumentAs.

<a id="en-api-savedocumentas"></a>

### `SaveDocumentAs(path[, overwrite])`

**Purpose:** Saves through SaveCurrentDocumentAs. The overwrite flag defaults to false.

**Signature and parameters:** `window.external.SaveDocumentAs(path[, overwrite])`.

DISPID **182** · FBE Next API 1.6.0.

**Return value:** Boolean.

**Behavior, limitations and errors:** GetLastScriptingError reports failure details.

See also · [`SaveCurrentDocumentAs()`](#en-api-savecurrentdocumentas), [`SaveDocument()`](#en-api-savedocument), [`SaveDocumentCopy()`](#en-api-savedocumentcopy).

**Example and result**

```javascript
function Run() {
    return window.external.SaveDocumentAs("D:\\Books\\Новая книга.fb2");
}
```

**Expected result:** Saves through SaveCurrentDocumentAs. The overwrite flag defaults to false.

<a id="en-api-getdocumentencoding"></a>

### `GetDocumentEncoding()`

**Purpose:** Returns the save encoding. In Source, the XML declaration takes precedence.

**Signature and parameters:** `window.external.GetDocumentEncoding()`.

DISPID **183** · FBE Next API 1.6.0.

**Return value:** The described value or `null` on failure.

**Behavior, limitations and errors:** GetLastScriptingError reports failure details.

See also · [`SetDocumentEncoding()`](#en-api-setdocumentencoding), [`GetXML()`](#en-api-getxml).

**Example and result**

```javascript
function Run() {
    return window.external.GetDocumentEncoding();
}
```

**Expected result:** Returns the save encoding. In Source, the XML declaration takes precedence.

<a id="en-api-setdocumentencoding"></a>

### `SetDocumentEncoding(encoding)`

**Purpose:** Sets the save encoding after checking whether the book can be saved without losing text.

**Signature and parameters:** `window.external.SetDocumentEncoding(encoding)`.

DISPID **184** · FBE Next API 1.6.0.

**Return value:** Boolean.

**Behavior, limitations and errors:** GetLastScriptingError reports failure details.

See also · [`GetDocumentEncoding()`](#en-api-getdocumentencoding), [`SetXML()`](#en-api-setxml).

**Example and result**

```javascript
function Run() {
    return window.external.SetDocumentEncoding("windows-1251");
}
```

**Expected result:** Sets the save encoding after checking whether the book can be saved without losing text.

<a id="en-api-rundocumentscript"></a>

### `RunDocumentScript(path)`

**Purpose:** Runs an ordinary .js by absolute path in the current book's MSHTML.

**Signature and parameters:** `window.external.RunDocumentScript(path)`.

DISPID **185** · FBE Next API 1.6.0.

**Return value:** Boolean.

**Behavior, limitations and errors:** Run from a `.batch.js` file.

**Example and result**

```javascript
function Run() {
    return window.external.RunDocumentScript("D:\\Scripts\\Правка.js");
}
```

**Expected result:** Runs an ordinary .js by absolute path in the current book's MSHTML.

<!-- method-source: Files, scripts and editor control -->

<a id="en-api-listfiles"></a>

### `ListFiles(directory[, optionsJson])`

**Purpose:** Lists files.

**Signature and parameters:** `window.external.ListFiles(directory[, optionsJson])`.
DISPID **186** · FBE Next API 1.6.0.

**Return value:** JSON with an `entries` array. Each entry contains `path`, `name`, `size`, `createdUtc`, `modifiedUtc`, `accessedUtc`, `attributes` and `isDirectory`. The structured result has `schemaVersion: 1`.

**Behavior, limitations and errors:** `filter` matches names (default `*`). `sort` accepts `name` (default), `size` or `date` (modification time). The boolean flags `recursive`, `descending`, `includeHidden`, `includeSystem` and `followReparsePoints` default to `false`. The filter does not prune traversal. Filesystem IDs prevent duplicates and cycles. Dates use UTC, with `null` for unavailable timestamps. Available in every view and without a book. Win32 paths support Unicode and UNC within MAX_PATH. See `GetLastScriptingError()` for COM errors.

**Example and result**

```javascript
function Run() {
    return window.external.ListFiles("D:\\Books", '{"filter":"*.fb2","recursive":true}');
}
```

**Expected result:** Lists files.

<a id="en-api-listdirectories"></a>

### `ListDirectories(directory[, optionsJson])`

**Purpose:** Lists directories.

**Signature and parameters:** `window.external.ListDirectories(directory[, optionsJson])`.
DISPID **187** · FBE Next API 1.6.0.

**Return value:** JSON in the same format as `ListFiles`. The structured result has `schemaVersion: 1`.

**Behavior, limitations and errors:** `filter` matches names (default `*`). `sort` accepts `name` (default), `size` or `date` (modification time). The boolean flags `recursive`, `descending`, `includeHidden`, `includeSystem` and `followReparsePoints` default to `false`. The filter does not prune traversal. Filesystem IDs prevent duplicates and cycles. Dates use UTC, with `null` for unavailable timestamps. Available in every view and without a book. Win32 paths support Unicode and UNC within MAX_PATH. See `GetLastScriptingError()` for COM errors.

**Example and result**

```javascript
function Run() {
    return window.external.ListDirectories("D:\\Books", '{"recursive":true}');
}
```

**Expected result:** Lists directories.

<a id="en-api-copyfile"></a>

### `CopyFile(source, destination[, overwrite])`

**Purpose:** Copies a file.

**Signature and parameters:** `window.external.CopyFile(source, destination[, overwrite])`.
DISPID **188** · FBE Next API 1.6.0.

**Return value:** `true` after the file is written.

**Behavior, limitations and errors:** `overwrite` is a boolean and defaults to `false`. The destination directory must exist. Destination links and directories are rejected. Source and destination must be different physical files. Available in every view and without a book. Win32 paths support Unicode and UNC within MAX_PATH. See `GetLastScriptingError()` for COM errors.

**Example and result**

```javascript
function Run() {
    return window.external.CopyFile("D:\\Books\\a.fb2", "D:\\Output\\a.fb2");
}
```

**Expected result:** Copies a file.

<a id="en-api-movefile"></a>

### `MoveFile(source, destination[, overwrite])`

**Purpose:** Moves or renames a file.

**Signature and parameters:** `window.external.MoveFile(source, destination[, overwrite])`.
DISPID **189** · FBE Next API 1.6.0.

**Return value:** `true` after the move.

**Behavior, limitations and errors:** `overwrite` is a boolean and defaults to `false`. The destination directory must exist. Destination links and directories are rejected. Source and destination must be different physical files. For a cross-volume move the editor verifies the staged copy with SHA-256 before deleting the source. Moving a reparse point is rejected. Available in every view and without a book. Win32 paths support Unicode and UNC within MAX_PATH. See `GetLastScriptingError()` for COM errors.

**Example and result**

```javascript
function Run() {
    return window.external.MoveFile("D:\\Books\\a.fb2", "D:\\Output\\a.fb2");
}
```

**Expected result:** Moves or renames a file.

<a id="en-api-getfileinfo"></a>

### `GetFileInfo(path)`

**Purpose:** Reads file information.

**Signature and parameters:** `window.external.GetFileInfo(path)`.
DISPID **190** · FBE Next API 1.6.0.

**Return value:** JSON with a `file` object using the `ListFiles` entry format. The structured result has `schemaVersion: 1`.

**Behavior, limitations and errors:** For a directory use `ListDirectories` in its parent directory. Available in every view and without a book. Win32 paths support Unicode and UNC within MAX_PATH. See `GetLastScriptingError()` for COM errors.

**Example and result**

```javascript
function Run() {
    return window.external.GetFileInfo("D:\\Books\\a.fb2");
}
```

**Expected result:** Reads file information.

<a id="en-api-getfilehash"></a>

### `GetFileHash(path[, algorithm])`

**Purpose:** Hashes file contents.

**Signature and parameters:** `window.external.GetFileHash(path[, algorithm])`.
DISPID **191** · FBE Next API 1.6.0.

**Return value:** A lowercase hexadecimal string.

**Behavior, limitations and errors:** Supports `SHA-256` (default), `SHA-512`, `SHA-1` and `MD5`. The hyphen is optional. The file is read in chunks using Windows CNG. Available in every view and without a book. Win32 paths support Unicode and UNC within MAX_PATH. See `GetLastScriptingError()` for COM errors.

**Example and result**

```javascript
function Run() {
    return window.external.GetFileHash("D:\\Books\\a.fb2", "SHA-256");
}
```

**Expected result:** Hashes file contents.

<a id="en-api-aresamefile"></a>

### `AreSameFile(path1, path2)`

**Purpose:** Compares the physical identities of two files.

**Signature and parameters:** `window.external.AreSameFile(path1, path2)`.
DISPID **192** · FBE Next API 1.6.0.

**Return value:** `true` if both paths refer to the same file.

**Behavior, limitations and errors:** Two hard links to the same file compare equal. Both paths must exist. Available in every view and without a book. Win32 paths support Unicode and UNC within MAX_PATH. See `GetLastScriptingError()` for COM errors.

**Example and result**

```javascript
function Run() {
    return window.external.AreSameFile("D:\\Books\\a.fb2", "D:\\Books\\.\\a.fb2");
}
```

**Expected result:** Compares the physical identities of two files.

<a id="en-api-aresamedirectory"></a>

### `AreSameDirectory(path1, path2)`

**Purpose:** Compares the physical identities of two directories.

**Signature and parameters:** `window.external.AreSameDirectory(path1, path2)`.
DISPID **193** · FBE Next API 1.6.0.

**Return value:** `true` if both paths refer to the same directory.

**Behavior, limitations and errors:** Symbolic links and junctions are compared by their targets. Both paths must exist. Available in every view and without a book. Win32 paths support Unicode and UNC within MAX_PATH. See `GetLastScriptingError()` for COM errors.

**Example and result**

```javascript
function Run() {
    return window.external.AreSameDirectory("D:\\Books", "D:\\Books\\.");
}
```

**Expected result:** Compares the physical identities of two directories.

<a id="en-api-listscripts"></a>

### `ListScripts([optionsJson])`

**Purpose:** Lists scripts registered in the editor.

**Signature and parameters:** `window.external.ListScripts([optionsJson])`.
DISPID **194** · FBE Next API 1.6.0.

**Return value:** JSON with a `scripts` array. The structured result has `schemaVersion: 1`.

**Behavior, limitations and errors:** Available in every view and without a book. Each item has `id`, `name`, `path`, `type`, a category if present, plus `title`, `version`, `description` and `authors` when supplied by its Script Card. Types are `batch` and `document`. A `.batch.js` item has `batchController`. The registry does not track unattended compatibility for ordinary scripts. The optional `type` key filters results. An empty object selects all types. Each entry includes the effective `batchCompatibility`. A verified revision includes `batchRevision` (SHA-256), and a `conditional` entry also includes `batchArguments`. Existing catalog fields are retained.

**Example and result**

```javascript
function Run() {
    return window.external.ListScripts('{"type":"document"}');
}
```

**Expected result:** Lists scripts registered in the editor.

<a id="en-api-getscriptinfo"></a>

### `GetScriptInfo(id)`

**Purpose:** Reads information about a registered script.

**Signature and parameters:** `window.external.GetScriptInfo(id)`.
DISPID **195** · FBE Next API 1.6.0.

**Return value:** JSON with a `script` object, or `null` on error. The structured result has `schemaVersion: 1`.

**Behavior, limitations and errors:** Available in every view and without a book. Each item has `id`, `name`, `path`, `type`, a category if present, plus `title`, `version`, `description` and `authors` when supplied by its Script Card. Types are `batch` and `document`. A `.batch.js` item has `batchController`. The registry does not track unattended compatibility for ordinary scripts. Supply a persistent `id` from `ListScripts` or `GetCurrentScriptId`. The `script` object includes `batchCompatibility`. A verified revision includes `batchRevision` (SHA-256), and a `conditional` entry also includes `batchArguments`.

**Example and result**

```javascript
function Run() {
    return window.external.GetScriptInfo(window.external.GetCurrentScriptId());
}
```

**Expected result:** Reads information about a registered script.

<a id="en-api-setcurrentviewmode"></a>

### `SetCurrentViewMode(mode)`

**Purpose:** Switches the editor view.

**Signature and parameters:** `window.external.SetCurrentViewMode(mode)`.
DISPID **196** · FBE Next API 1.6.0.

**Return value:** `true` if the requested view is active.

**Behavior, limitations and errors:** Modes are `design`, `description` and `source`. A rejected transition returns `false` and preserves the active view and buffer. Available in design, description and source views. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.SetCurrentViewMode("source");
}
```

**Expected result:** Switches the editor view.

<a id="en-api-getdocumentinfo"></a>

### `GetDocumentInfo()`

**Purpose:** Reads the state of the current book.

**Signature and parameters:** `window.external.GetDocumentInfo()`.
DISPID **197** · FBE Next API 1.6.0.

**Return value:** JSON with `open`, `name`, `path`, `format`, `encoding`, `viewMode`, `modified`, `archive` and `canSaveToPath`. The structured result has `schemaVersion: 1`.

**Behavior, limitations and errors:** Available without a book. `canSaveToPath` describes the editor’s Save target. Actual write access is checked during saving. Available in design, description and source views. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.GetDocumentInfo();
}
```

**Expected result:** Reads the state of the current book.

<a id="en-api-getdocumentlocation"></a>

### `GetDocumentLocation()`

**Purpose:** Reads the location of the current book.

**Signature and parameters:** `window.external.GetDocumentLocation()`.
DISPID **198** · FBE Next API 1.6.0.

**Return value:** JSON with `open`, `storagePath`, `container` (`none`, `zip`, `rar`), `entryPath` and `entryOccurrence`. The structured result has `schemaVersion: 1`.

**Behavior, limitations and errors:** Available without a book. An unsaved book has an empty `storagePath`. Available in design, description and source views. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.GetDocumentLocation();
}
```

**Expected result:** Reads the location of the current book.

<a id="en-api-canundo"></a>

### `CanUndo()`

**Purpose:** Checks whether undo is available.

**Signature and parameters:** `window.external.CanUndo()`.
DISPID **199** · FBE Next API 1.6.0.

**Return value:** `true` if undo is available.

**Behavior, limitations and errors:** Returns `false` when no book is open. Available in design, description and source views. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.CanUndo();
}
```

**Expected result:** Checks whether undo is available.

<a id="en-api-canredo"></a>

### `CanRedo()`

**Purpose:** Checks whether redo is available.

**Signature and parameters:** `window.external.CanRedo()`.
DISPID **200** · FBE Next API 1.6.0.

**Return value:** `true` if redo is available.

**Behavior, limitations and errors:** Returns `false` when no book is open. Available in design, description and source views. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.CanRedo();
}
```

**Expected result:** Checks whether redo is available.

<a id="en-api-undo"></a>

### `Undo()`

**Purpose:** Performs the editor’s undo operation.

**Signature and parameters:** `window.external.Undo()`.
DISPID **201** · FBE Next API 1.6.0.

**Return value:** `true` if the operation completed.

**Behavior, limitations and errors:** An open editing group blocks the command. An empty history returns `false`. Available in design, description and source views. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.Undo();
}
```

**Expected result:** Performs the editor’s undo operation.

<a id="en-api-redo"></a>

### `Redo()`

**Purpose:** Performs the editor’s redo operation.

**Signature and parameters:** `window.external.Redo()`.
DISPID **202** · FBE Next API 1.6.0.

**Return value:** `true` if the operation completed.

**Behavior, limitations and errors:** An open editing group blocks the command. An empty history returns `false`. Available in design, description and source views. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.Redo();
}
```

**Expected result:** Performs the editor’s redo operation.

<a id="en-api-rundocumentscriptex"></a>

### `RunDocumentScriptEx(idOrPath[, optionsJson])`

**Purpose:** Runs a document script with arguments.

**Signature and parameters:** `window.external.RunDocumentScriptEx(idOrPath[, optionsJson])`.
DISPID **203** · FBE Next API 1.6.0.

**Return value:** JSON with `status`, `durationMs`, `documentChanged` (`null` when comparison is unavailable), `errors` and `result`. The structured result has `schemaVersion: 1`.

Use `collectMessages:true` to return `MsgBox` strings in the `messages` array in call order, including messages before script errors. Other dialogs remain available. Nested calls select their own mode. Combining this option with `interactive:false` is invalid.

**Behavior, limitations and errors:** Supply a catalog ID or an absolute path to a regular `.js` file. `arguments` is an object and `interactive` defaults to `true`. Interactive calls are available to the controller and its extended child scripts. With `interactive:false`, the verified current revision runs when `batchCompatibility` is `safe`, or when it is `conditional` and the required scalar arguments match. `interactive`, `unknown`, and missing required arguments give `needs-interaction` before the script starts. An intercepted dialog gives the same status after startup. Check `documentChanged` and save only after `ok`. `cancelled` indicates cancellation and `error` indicates script failure. Source view is unavailable for execution. See [batch processing](#en-document-controller-scripts) for the revision policy.

**Example and result**

```javascript
function Run() {
    return window.external.RunDocumentScriptEx("D:\\Scripts\\child.js", '{"arguments":{"enabled":true},"interactive":true}');
}
```

**Expected result:** Runs a document script with arguments.

<a id="en-api-isbatchmode"></a>

### `IsBatchMode()`

**Purpose:** Checks for a batch execution context.

**Signature and parameters:** `window.external.IsBatchMode()`.
DISPID **204** · FBE Next API 1.6.0.

**Return value:** `true` in a controller and its nested runs.

**Behavior, limitations and errors:** Available in every view.

**Example and result**

```javascript
function Run() {
    return window.external.IsBatchMode();
}
```

**Expected result:** Checks for a batch execution context.

<a id="en-api-getscriptarguments"></a>

### `GetScriptArguments()`

**Purpose:** Reads the current run’s arguments.

**Signature and parameters:** `window.external.GetScriptArguments()`.
DISPID **205** · FBE Next API 1.6.0.

**Return value:** The supplied JSON object or the string `{}`.

**Behavior, limitations and errors:** Each nested run receives its own arguments. In a legacy MSHTML mode without the global `JSON` object, use a compatible JSON parser.

**Example and result**

```javascript
function Run() {
    return window.external.GetScriptArguments();
}
```

**Expected result:** Reads the current run’s arguments.

<a id="en-api-setscriptresult"></a>

### `SetScriptResult(resultJson)`

**Purpose:** Returns a result to the caller of the current run.

**Signature and parameters:** `window.external.SetScriptResult(resultJson)`.
DISPID **206** · FBE Next API 1.6.0.

**Return value:** `true` when stored, `false` outside an extended run.

**Behavior, limitations and errors:** Accepts a single JSON value of up to 1 Mi characters and 64 levels of nesting. Invalid JSON raises a COM error.

**Example and result**

```javascript
function Run() {
    return window.external.SetScriptResult('{"processed":1}');
}
```

**Expected result:** Returns a result to the caller of the current run.

<!-- method-source: Book and attachment analysis -->

<a id="en-api-getdocumentstatistics"></a>

### `GetDocumentStatistics([optionsJson])`

**Purpose:** Counts words, characters, paragraphs, chapters, sections, images, notes, comments, links and binaries.

**Signature and parameters:** `window.external.GetDocumentStatistics([optionsJson])`.
DISPID **207** · FBE Next API 1.6.0.

**Return value:** JSON with `schemaVersion:1`. The result field is `statistics`.

**Behavior, limitations and errors:** `scope` accepts `all` (default), `main`, `notes`, `comments` or `annotation`. Binary totals cover the whole book. Words are sequences of letters and digits. Available in design, description and source views. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.GetDocumentStatistics('{"scope":"main"}');
}
```

**Expected result:** Counts words, characters, paragraphs, chapters, sections, images, notes, comments, links and binaries.

<a id="en-api-getbookmetadata"></a>

### `GetBookMetadata()`

**Purpose:** Reads book metadata.

**Signature and parameters:** `window.external.GetBookMetadata()`.
DISPID **208** · FBE Next API 1.6.0.

**Return value:** JSON with `schemaVersion:1`. The result field is `metadata`.

**Behavior, limitations and errors:** `metadata` includes the existing `annotation` (text) and `series` (flattened list). `annotationXml` contains a standalone FB2 `<annotation>` element or `null`. `seriesTree` contains top-level series with `source` (`title-info` or `publish-info`), `name`, `number`, optional `language` (`xml:lang`), and nested `children`. Available in Body, Description, and Source.

**Example and result**

```javascript
function Run() {
    return window.external.GetBookMetadata();
}
```

**Expected result:** Reads book metadata.

<a id="en-api-inspectdocumentfile"></a>

### `InspectDocumentFile(path[, optionsJson])`

**Purpose:** Inspects an FB2/FBD file without opening it in the editor.

**Signature and parameters:** `window.external.InspectDocumentFile(path[, optionsJson])`.
DISPID **209** · FBE Next API 1.6.0.

**Return value:** JSON with `schemaVersion:1`.

**Behavior, limitations and errors:** Supply an absolute path to FB2, FBD or a ZIP/RAR containing one book. Boolean keys `metadata`, `statistics` and `diagnostics` default to true, with `structure` and `binaries` false. JSON includes `status`, location and requested fields. `structure` adds the outline and, for FB2, schema validation. Invalid XML gives `status` = `error`. Available without a book. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.InspectDocumentFile("D:\\Books\\book.fb2", '{"structure":true}');
}
```

**Expected result:** Inspects an FB2/FBD file without opening it in the editor.

<a id="en-api-getdocumentoutline"></a>

### `GetDocumentOutline()`

**Purpose:** Lists sections in document order.

**Signature and parameters:** `window.external.GetDocumentOutline()`.
DISPID **210** · FBE Next API 1.6.0.

**Return value:** JSON with `schemaVersion:1`. The result field is `sections`.

**Behavior, limitations and errors:** Each entry includes `id`, `title`, `body` and a positional XML `path`. Available in design, description and source views. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.GetDocumentOutline();
}
```

**Expected result:** Lists sections in document order.

<a id="en-api-getdocumentlinks"></a>

### `GetDocumentLinks()`

**Purpose:** Lists links and image references.

**Signature and parameters:** `window.external.GetDocumentLinks()`.
DISPID **211** · FBE Next API 1.6.0.

**Return value:** JSON with `schemaVersion:1`. The result field is `links`.

**Behavior, limitations and errors:** Each row includes `href`, `element`, `id`, `path`, `type` and `internal`. Available in design, description and source views. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.GetDocumentLinks();
}
```

**Expected result:** Lists links and image references.

<a id="en-api-findbrokenlinks"></a>

### `FindBrokenLinks()`

**Purpose:** Finds broken links.

**Signature and parameters:** `window.external.FindBrokenLinks()`.
DISPID **212** · FBE Next API 1.6.0.

**Return value:** JSON with `schemaVersion:1`. The result field is `issues`. Rows give the rule code, attribute value, element path and line and column when available.

**Behavior, limitations and errors:** Checks internal links, note targets and image binary references. Available in design, description and source views. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.FindBrokenLinks();
}
```

**Expected result:** Finds broken links.

<a id="en-api-findduplicateids"></a>

### `FindDuplicateIds()`

**Purpose:** Finds duplicate IDs.

**Signature and parameters:** `window.external.FindDuplicateIds()`.
DISPID **213** · FBE Next API 1.6.0.

**Return value:** JSON with `schemaVersion:1`. The result field is `issues`. Rows give the rule code, attribute value, element path and line and column when available.

**Behavior, limitations and errors:** Rows describe subsequent occurrences, including binary IDs. Available in design, description and source views. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.FindDuplicateIds();
}
```

**Expected result:** Finds duplicate IDs.

<a id="en-api-findunreferencedbinaries"></a>

### `FindUnreferencedBinaries()`

**Purpose:** Finds binaries without internal references.

**Signature and parameters:** `window.external.FindUnreferencedBinaries()`.
DISPID **214** · FBE Next API 1.6.0.

**Return value:** JSON with `schemaVersion:1`. The result field is `issues`. Rows give the rule code, attribute value, element path and line and column when available.

**Behavior, limitations and errors:** Checks image references in the text and description, plus ordinary links to binary IDs. Available in design, description and source views. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.FindUnreferencedBinaries();
}
```

**Expected result:** Finds binaries without internal references.

<a id="en-api-getnotes"></a>

### `GetNotes([optionsJson])`

**Purpose:** Lists note and comment sections.

**Signature and parameters:** `window.external.GetNotes([optionsJson])`.
DISPID **215** · FBE Next API 1.6.0.

**Return value:** JSON with `schemaVersion:1`. The result field is `notes`.

**Behavior, limitations and errors:** `scope` accepts `all` (default), `notes`, or `comments`. Existing `id`, `title`, `body`, and `path` fields remain. New `type`, `referenceCount`, and `unreferenced` fields are always present. Set `includeText` for `text` and `includeReferences` for `references` with paths and link targets. Both flags default to `false`. Only unambiguous links contribute to the count. Book-wide `diagnostics` reports missing, ambiguous, and invalid link targets. Available in Body, Description, and Source without changing the book.

**Example and result**

```javascript
function Run() {
    return window.external.GetNotes('{"scope":"comments"}');
}
```

**Expected result:** Lists note and comment sections.

<a id="en-api-listbinaries"></a>

### `ListBinaries([optionsJson])`

**Purpose:** Lists binary attachments.

**Signature and parameters:** `window.external.ListBinaries([optionsJson])`.
DISPID **216** · FBE Next API 1.6.0.

**Return value:** JSON with `schemaVersion:1`. The result field is `binaries`.

**Behavior, limitations and errors:** Rows contain `id`, `contentType` and `size` in bytes. Optional boolean `imagesOnly` restricts results to `image/*`. Available in design and description views. Reads the Binary Payload Store. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.ListBinaries('{"imagesOnly":true}');
}
```

**Expected result:** Lists binary attachments.

<a id="en-api-getbinaryreferences"></a>

### `GetBinaryReferences(id)`

**Purpose:** Locates occurrences of an attachment.

**Signature and parameters:** `window.external.GetBinaryReferences(id)`.
DISPID **217** · FBE Next API 1.6.0.

**Return value:** JSON with `schemaVersion:1`. The result field is `references`.

**Behavior, limitations and errors:** Rows include the tag, HTML ID, class, MSHTML node index and the description subsection for covers. `unknown:true` indicates a reference outside the normal editor structure. Available in design and description views. Reads the Binary Payload Store. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.GetBinaryReferences("cover.jpg");
}
```

**Expected result:** Locates occurrences of an attachment.

<a id="en-api-getbinaryhash"></a>

### `GetBinaryHash(id)`

**Purpose:** Calculates an attachment’s SHA-256.

**Signature and parameters:** `window.external.GetBinaryHash(id)`.
DISPID **218** · FBE Next API 1.6.0.

**Return value:** A SHA-256 string.

**Behavior, limitations and errors:** Supply the exact ID. Returns 64 lowercase hexadecimal digits. Available in design and description views. Reads the Binary Payload Store. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.GetBinaryHash("cover.jpg");
}
```

**Expected result:** Calculates an attachment’s SHA-256.

<a id="en-api-findduplicatebinaries"></a>

### `FindDuplicateBinaries()`

**Purpose:** Groups byte-identical attachments.

**Signature and parameters:** `window.external.FindDuplicateBinaries()`.
DISPID **219** · FBE Next API 1.6.0.

**Return value:** JSON with `schemaVersion:1`. The result field is `groups`.

**Behavior, limitations and errors:** Groups contain `sha256` and an `ids` array. The original bytes are compared after a hash match. Available in design and description views. Reads the Binary Payload Store. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.FindDuplicateBinaries();
}
```

**Expected result:** Groups byte-identical attachments.

<a id="en-api-getcoverimage"></a>

### `GetCoverImage()`

**Purpose:** Lists all cover assignments.

**Signature and parameters:** `window.external.GetCoverImage()`.
DISPID **220** · FBE Next API 1.6.0.

**Return value:** JSON with `schemaVersion:1`. The result field is `covers`.

**Behavior, limitations and errors:** Returns assignments in document order with attachment ID and `source` (`title-info` or `src-title-info`). Available in design and description views. Reads the Binary Payload Store. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.GetCoverImage();
}
```

**Expected result:** Lists all cover assignments.

<!-- method-source: Search, structural editing, conversion and dialogs -->

<a id="en-api-findtext"></a>

### `FindText(pattern[, optionsJson])`

**Purpose:** Selects the nearest match.

**Signature and parameters:** `window.external.FindText(pattern[, optionsJson])`.
DISPID **221** · FBE Next API 1.6.0.

**Return value:** JSON with `schemaVersion:1`.

**Behavior, limitations and errors:** Design view. Boolean flags `regex`, `caseSensitive` and `wholeWord` default to false. Regex uses the editor’s PCRE2 engine. `scope` accepts `document` (default), `section` or `selection`. `direction` accepts `forward` (default) or `backward`. `maxResults` accepts 1 through 10000. Starts at a selection endpoint. `matches` contains at most one row with UTF-16 `start`, `length` and the matched `text`. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.FindText("слово", '{"wholeWord":true}');
}
```

**Expected result:** Selects the nearest match.

<a id="en-api-findalltext"></a>

### `FindAllText(pattern[, optionsJson])`

**Purpose:** Returns matching text.

**Signature and parameters:** `window.external.FindAllText(pattern[, optionsJson])`.
DISPID **222** · FBE Next API 1.6.0.

**Return value:** JSON with `schemaVersion:1`.

**Behavior, limitations and errors:** Design view. Boolean flags `regex`, `caseSensitive` and `wholeWord` default to false. Regex uses the editor’s PCRE2 engine. `scope` accepts `document` (default), `section` or `selection`. `direction` accepts `forward` (default) or `backward`. `maxResults` accepts 1 through 10000. `count` is the full total. `matches` defaults to at most 1000 rows. The selection stays in place. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.FindAllText("[А-Я]+", '{"regex":true,"maxResults":25}');
}
```

**Expected result:** Returns matching text.

<a id="en-api-replacetext"></a>

### `ReplaceText(pattern, replacement[, optionsJson])`

**Purpose:** Replaces the nearest match.

**Signature and parameters:** `window.external.ReplaceText(pattern, replacement[, optionsJson])`.
DISPID **223** · FBE Next API 1.6.0.

**Return value:** JSON with `schemaVersion:1`.

**Behavior, limitations and errors:** Requires Body view. Options include `regex` (PCRE2), `caseSensitive`, `wholeWord`, `scope` (`document`, `section`, `selection`), `direction` (`forward`, `backward`), and `maxResults` (1–10000). `dryRun:true` checks the same set of matches as an actual call. `count` is the full match count, `matched` is the number chosen for replacement, and `replaceable` and `skipped` describe that chosen set. `canApply` covers the entire chosen operation. `diagnostics` distinguishes paragraph boundaries, regex and capture errors, unavailable formatting, zero-length no-ops, and the `maxResults` limit. A dry run preserves selection, content, and history. A preflight failure rejects the entire actual call; successful changes form one undo unit.

**Example and result**

```javascript
function Run() {
    return window.external.ReplaceText("старое", "новое", '{"dryRun":true}');
}
```

**Expected result:** Preflights the nearest replacement and returns the result as JSON. The book remains unchanged.

<a id="en-api-replacealltext"></a>

### `ReplaceAllText(pattern, replacement[, optionsJson])`

**Purpose:** Replaces matches in the requested scope.

**Signature and parameters:** `window.external.ReplaceAllText(pattern, replacement[, optionsJson])`.
DISPID **224** · FBE Next API 1.6.0.

**Return value:** JSON with `schemaVersion:1`.

**Behavior, limitations and errors:** Requires Body view. Options include `regex` (PCRE2), `caseSensitive`, `wholeWord`, `scope` (`document`, `section`, `selection`), `direction` (`forward`, `backward`), and `maxResults` (1–10000). `dryRun:true` checks the same set of matches as an actual call. `count` is the full match count, `matched` is the number chosen for replacement, and `replaceable` and `skipped` describe that chosen set. `canApply` covers the entire chosen operation. `diagnostics` distinguishes paragraph boundaries, regex and capture errors, unavailable formatting, zero-length no-ops, and the `maxResults` limit. A dry run preserves selection, content, and history. A preflight failure rejects the entire actual call; successful changes form one undo unit.

**Example and result**

```javascript
function Run() {
    return window.external.ReplaceAllText("старое", "новое", '{"dryRun":true}');
}
```

**Expected result:** Returns match counts, replacement eligibility and diagnostics. With `dryRun:true`, the book remains unchanged.

<a id="en-api-countmatches"></a>

### `CountMatches(pattern[, optionsJson])`

**Purpose:** Counts matches.

**Signature and parameters:** `window.external.CountMatches(pattern[, optionsJson])`.
DISPID **225** · FBE Next API 1.6.0.

**Return value:** JSON with `schemaVersion:1`.

**Behavior, limitations and errors:** Design view. Boolean flags `regex`, `caseSensitive` and `wholeWord` default to false. Regex uses the editor’s PCRE2 engine. `scope` accepts `document` (default), `section` or `selection`. `direction` accepts `forward` (default) or `backward`. `maxResults` accepts 1 through 10000. `count` is the total. Selection stays in place. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.CountMatches("слово");
}
```

**Expected result:** Counts matches.

<a id="en-api-gotoelement"></a>

### `GoToElement(id)`

**Purpose:** Navigates to an FB2 element by ID.

**Signature and parameters:** `window.external.GoToElement(id)`.
DISPID **226** · FBE Next API 1.6.0.

**Return value:** `true` after completion.

**Behavior, limitations and errors:** Design view. Supply the ID without a leading `#`. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.GoToElement("chapter1");
}
```

**Expected result:** Navigates to an FB2 element by ID.

<a id="en-api-gotosourceposition"></a>

### `GoToSourcePosition(line, column)`

**Purpose:** Moves the caret to an XML position.

**Signature and parameters:** `window.external.GoToSourcePosition(line, column)`.
DISPID **227** · FBE Next API 1.6.0.

**Return value:** `true` after completion.

**Behavior, limitations and errors:** Source view. Line and column numbers are one-based. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.GoToSourcePosition(2, 1);
}
```

**Expected result:** Moves the caret to an XML position.

<a id="en-api-selectelement"></a>

### `SelectElement(element)`

**Purpose:** Selects a DOM element’s text.

**Signature and parameters:** `window.external.SelectElement(element)`.
DISPID **228** · FBE Next API 1.6.0.

**Return value:** `true` after completion.

**Behavior, limitations and errors:** Supply an element from the current design or description DOM. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.SelectElement(window.document.getElementById("chapter1"));
}
```

**Expected result:** Selects a DOM element’s text.

<a id="en-api-setbookmetadata"></a>

### `SetBookMetadata(metadataJson)`

**Purpose:** Updates the supplied metadata fields.

**Signature and parameters:** `window.external.SetBookMetadata(metadataJson)`.
DISPID **229** · FBE Next API 1.6.0.

**Return value:** `true` after completion.

**Behavior, limitations and errors:** Use the schema of `GetBookMetadata().metadata`. `annotationXml` takes precedence over `annotation`, and `seriesTree` over `series`. Supply only `annotation` to write plain text with line breaks. `null` removes optional scalars or the annotation. Either series input replaces series for both metadata sections, including `publish-info`. A partial update preserves other fields. Writing back the original data preserves the dirty state and history. Actual edits are validated as FB2 and create one undo unit. Available in Body, Description, and Source.

**Example and result**

```javascript
function Run() {
    return window.external.SetBookMetadata('{"title":"Новое название","keywords":"история"}');
}
```

**Expected result:** Updates the supplied metadata fields.

<a id="en-api-renameelementid"></a>

### `RenameElementId(oldId, newId)`

**Purpose:** Renames a unique ID and updates internal references.

**Signature and parameters:** `window.external.RenameElementId(oldId, newId)`.
DISPID **230** · FBE Next API 1.6.0.

**Return value:** `true` after completion.

**Behavior, limitations and errors:** Use `RenameBinary` for attachments. The new ID must be an unused XML NCName. Available in design, description and source views. The built-in validator checks XML before applying changes. A change adds one Undo operation. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.RenameElementId("chapter1", "chapter2");
}
```

**Expected result:** Renames a unique ID and updates internal references.

<a id="en-api-generateuniqueelementid"></a>

### `GenerateUniqueElementId(prefix)`

**Purpose:** Finds an unused XML ID.

**Signature and parameters:** `window.external.GenerateUniqueElementId(prefix)`.
DISPID **231** · FBE Next API 1.6.0.

**Return value:** A string with the generated ID.

**Behavior, limitations and errors:** Checks element and attachment IDs. The returned ID is not reserved. Available in design, description and source views. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.GenerateUniqueElementId("chapter");
}
```

**Expected result:** Finds an unused XML ID.

<a id="en-api-renumbernotes"></a>

### `RenumberNotes([optionsJson])`

**Purpose:** Renumbers numeric note or comment labels.

**Signature and parameters:** `window.external.RenumberNotes([optionsJson])`.
DISPID **232** · FBE Next API 1.6.0.

**Return value:** JSON with `schemaVersion:1`.

**Behavior, limitations and errors:** `scope`: `notes` (default) or `comments`. `dryRun:true` reports counts without editing. IDs and destinations are kept. Unsupported labels and unresolved targets are rejected. Available in design, description and source views. The built-in validator checks XML before applying changes. A change adds one Undo operation. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.RenumberNotes('{"scope":"notes","dryRun":true}');
}
```

**Expected result:** Returns the proposed note-renumbering counts. With `dryRun:true`, labels and references remain unchanged.

<a id="en-api-getimportformats"></a>

### `GetImportFormats()`

**Purpose:** Lists import formats available in this build.

**Signature and parameters:** `window.external.GetImportFormats()`.
DISPID **233** · FBE Next API 1.6.0.

**Return value:** JSON with `schemaVersion:1`.

**Behavior, limitations and errors:** The `formats` array contains extensions without dots. Available in any view and without a book. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.GetImportFormats();
}
```

**Expected result:** Lists import formats available in this build.

<a id="en-api-getexportformats"></a>

### `GetExportFormats()`

**Purpose:** Lists export formats available in this build.

**Signature and parameters:** `window.external.GetExportFormats()`.
DISPID **234** · FBE Next API 1.6.0.

**Return value:** JSON with `schemaVersion:1`.

**Behavior, limitations and errors:** The `formats` array contains extensions without dots. FB3 and EPUB depend on the batch converters and installed resources. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.GetExportFormats();
}
```

**Expected result:** Lists export formats available in this build.

<a id="en-api-importdocument"></a>

### `ImportDocument(path[, optionsJson])`

**Purpose:** Imports a book into the editor.

**Signature and parameters:** `window.external.ImportDocument(path[, optionsJson])`.
DISPID **235** · FBE Next API 1.6.0.

**Return value:** `true` after completion.

**Behavior, limitations and errors:** From `.batch.js`, supply an absolute path and `mode`: `abort` (default), `discard`, `save` or `prompt`. `epubProfile` accepts `full`, `text` or `minimal`. FB2, FBD and archives follow `OpenDocument`. A converted book uses Save As. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.ImportDocument("D:\\Books\\book.epub", '{"mode":"abort","epubProfile":"full"}');
}
```

**Expected result:** Imports a book into the editor.

<a id="en-api-exportdocument"></a>

### `ExportDocument(path[, optionsJson])`

**Purpose:** Exports a snapshot of the current book.

**Signature and parameters:** `window.external.ExportDocument(path[, optionsJson])`.
DISPID **236** · FBE Next API 1.6.0.

**Return value:** `true` after completion.

**Behavior, limitations and errors:** Supply an absolute path with the target extension. `overwrite` defaults to false. `epubVersion` is the string `2` or `3`. Also works in source when the XML is valid. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.ExportDocument("D:\\Output\\book.epub", '{"epubVersion":"3"}');
}
```

**Expected result:** Exports a snapshot of the current book.

<a id="en-api-convertfile"></a>

### `ConvertFile(source, destination[, optionsJson])`

**Purpose:** Converts a file without opening it.

**Signature and parameters:** `window.external.ConvertFile(source, destination[, optionsJson])`.
DISPID **237** · FBE Next API 1.6.0.

**Return value:** `true` after completion.

**Behavior, limitations and errors:** Supply absolute source and destination paths. Supports FB2↔FB3 and FB2↔EPUB, plus FB3↔EPUB through FB2. Options `overwrite`, `epubVersion` and `epubProfile` match import/export. Available without a book. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.ConvertFile("D:\\Books\\book.fb3", "D:\\Output\\book.fb2");
}
```

**Expected result:** Converts a file without opening it.

<a id="en-api-normalizedocumentstructure"></a>

### `NormalizeDocumentStructure([optionsJson])`

**Purpose:** Checks for or removes empty sections.

**Signature and parameters:** `window.external.NormalizeDocumentStructure([optionsJson])`.
DISPID **238** · FBE Next API 1.6.0.

**Return value:** JSON with `schemaVersion:1`.

**Behavior, limitations and errors:** `removeEmptySections` defaults to true. Removes sections without attributes, content or comments only when a nonempty sibling is retained. `dryRun:true` reports `emptySections` without changes. Available in design, description and source views. The built-in validator checks XML before applying changes. A change adds one Undo operation. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.NormalizeDocumentStructure('{"dryRun":true}');
}
```

**Expected result:** Checks for or removes empty sections.

<a id="en-api-mergesections"></a>

### `MergeSections(first, second)`

**Purpose:** Merges adjacent sections of the same parent.

**Signature and parameters:** `window.external.MergeSections(first, second)`.
DISPID **239** · FBE Next API 1.6.0.

**Return value:** `true` after completion.

**Behavior, limitations and errors:** In Source view, pass both unique section IDs as strings. In Body and Description, you can also pass MSHTML section elements with IDs from the current book. The second section may only carry its ID attribute and must have no title, epigraph or annotation. Its links are redirected to the first section. Invalid merged FB2 is rejected. The built-in validator checks XML before applying changes. A change adds one Undo operation. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.MergeSections("chapter1", "chapter2");
}
```

**Expected result:** Merges adjacent sections of the same parent.

<a id="en-api-renamebinary"></a>

### `RenameBinary(oldId, newId)`

**Purpose:** Renames an attachment and updates its references.

**Signature and parameters:** `window.external.RenameBinary(oldId, newId)`.
DISPID **240** · FBE Next API 1.6.0.

**Return value:** `true` after completion.

**Behavior, limitations and errors:** Design and description views. The new ID must be an unused NCName. The original bytes stay in the same store object. Adds one Undo operation. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.RenameBinary("old.jpg", "new.jpg");
}
```

**Expected result:** Renames an attachment and updates its references.

<a id="en-api-setcoverimage"></a>

### `SetCoverImage(id)`

**Purpose:** Adds an image as a cover.

**Signature and parameters:** `window.external.SetCoverImage(id)`.
DISPID **241** · FBE Next API 1.6.0.

**Return value:** `true` after completion.

**Behavior, limitations and errors:** Adds an assignment to `title-info`. Existing covers are retained. Design and description views. Adds one Undo operation. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.SetCoverImage("cover.jpg");
}
```

**Expected result:** Adds an image as a cover.

<a id="en-api-removecoverimage"></a>

### `RemoveCoverImage([id])`

**Purpose:** Removes cover assignments.

**Signature and parameters:** `window.external.RemoveCoverImage([id])`.
DISPID **242** · FBE Next API 1.6.0.

**Return value:** `true` after completion.

**Behavior, limitations and errors:** With no ID, clears both description subsections. Leaves attachment bytes in place. Design and description views. Adds one Undo operation. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.RemoveCoverImage("cover.jpg");
}
```

**Expected result:** Removes cover assignments.

<a id="en-api-showform"></a>

### `ShowForm(optionsJson)`

**Purpose:** Shows a form and returns its input values.

**Signature and parameters:** `window.external.ShowForm(optionsJson)`.
DISPID **243** · FBE Next API 1.6.0.

**Return value:** JSON with `schemaVersion:1`.

**Behavior, limitations and errors:** JSON with `title` and `fields`. Types: `text`, `number`, `multiline`, `checkbox`, `radio`, `select`, `multiselect`, `file`, `folder`, `group`, `label`. A field has `id`, `label`, `type`, optional `default` and `required`. Choices use `items`; numbers use `min` and `max`. A `group` or `label` only needs its type and caption. `status:ok` includes `values`. Cancellation returns `status:cancelled`. Available in all views and without a book. Requires an interactive session. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.ShowForm('{"title":"Параметры","fields":[{"id":"suffix","label":"Суффикс","type":"text","default":"_DONE","required":true}]}');
}
```

**Expected result:** Shows a form and returns its input values.

<a id="en-api-showtable"></a>

### `ShowTable(optionsJson)`

**Purpose:** Shows a sortable table report.

**Signature and parameters:** `window.external.ShowTable(optionsJson)`.
DISPID **244** · FBE Next API 1.6.0.

**Return value:** JSON with `schemaVersion:1`.

**Behavior, limitations and errors:** JSON with `title`, `columns` and `rows`. Copy the selection as TSV and save the complete table as CSV or TSV. `selectedRows` holds zero-based input indices. Available in all views and without a book. Requires an interactive session. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.ShowTable('{"title":"Отчёт","columns":["Файл","Ошибок"],"rows":[["book.fb2",0]]}');
}
```

**Expected result:** Shows a sortable table report.

<a id="en-api-showtextreport"></a>

### `ShowTextReport(title, text)`

**Purpose:** Shows a text report with search.

**Signature and parameters:** `window.external.ShowTextReport(title, text)`.
DISPID **245** · FBE Next API 1.6.0.

**Return value:** JSON with `schemaVersion:1`.

**Behavior, limitations and errors:** Supports case-insensitive search, copying and saving as UTF-8. Up to 512 Ki characters. Available in all views and without a book. Requires an interactive session. See `GetLastScriptingError()` on failure.

**Example and result**

```javascript
function Run() {
    return window.external.ShowTextReport("Отчёт", "Проверено 10 книг");
}
```

**Expected result:** Shows a text report with search.

<a id="en-api-showpreview"></a>

### `ShowPreview(before, after[, optionsJson])`

**Purpose:** Shows a line-based preview of changes.

**Signature and parameters:** `window.external.ShowPreview(before, after[, optionsJson])`.
DISPID **246** · FBE Next API 1.6.0.

**Return value:** JSON with `schemaVersion:1`.

**Behavior, limitations and errors:** Compares lines and marks additions and removals with colors and `+` or `−`. Use `title` and `collapseUnchanged` to choose the caption and initial folding state. You can copy the report and save it as TXT. The close result includes `added`, `removed`, `unchanged`, `simplified`, and `truncated`. Each input is limited to 262,144 UTF‑16 code units. The dialog labels a simplified comparison when the computation budget is exceeded. The full report has a budget of 921,600 UTF‑16 code units for comparison lines and indicates truncation. Requires an interactive session and leaves the book unchanged.

**Example and result**

```javascript
function Run() {
    return window.external.ShowPreview("Строка 1", "Обновлённая строка 1");
}
```

**Expected result:** Shows a line-based preview of changes.

<a id="en-api-selectfile"></a>

### `SelectFile([title[, initialFolder[, filter]]])`

**Purpose:** Selects one existing file.

**Signature and parameters:** `window.external.SelectFile([title[, initialFolder[, filter]]])`. All arguments are optional strings.
DISPID **247** · FBE Next API 1.6.0.

**Return value:** The full path, or an empty string on cancellation.

**Behavior, limitations and errors:** Use `label|pattern` pairs for filters. The initial folder must exist. Pass an empty string to skip an intermediate argument.

**Example and result**

```javascript
function Run() {
    return window.external.SelectFile("Выберите книгу", "", "Книги FB2|*.fb2");
}
```

**Expected result:** The path of the selected book.

<a id="en-api-selectfiles"></a>

### `SelectFiles([title[, initialFolder[, filter]]])`

**Purpose:** Selects several existing files.

**Signature and parameters:** `window.external.SelectFiles([title[, initialFolder[, filter]]])`. Arguments follow [SelectFile](#en-api-selectfile).
DISPID **248** · FBE Next API 1.6.0.

**Return value:** A COM array of strings, empty on cancellation. In JScript, use `new VBArray(value).toArray()`.

**Behavior, limitations and errors:** The dialog returns full paths and keeps the current book open.

**Example and result**

```javascript
function Run() {
    return new VBArray(window.external.SelectFiles("Выберите книги", "", "Книги FB2|*.fb2")).toArray();
}
```

**Expected result:** An array containing the selected book paths.

<a id="en-api-closedocument"></a>

### `CloseDocument()`

**Purpose:** Replaces the current book with a clean Untitled book.

**Signature and parameters:** `window.external.CloseDocument()`.
DISPID **249** · FBE Next API 1.6.0.

**Return value:** No return value. A failure raises an exception.

**Behavior, limitations and errors:** Requires a controller script and refuses the transition if the current book has unsaved changes. The controller continues after a successful transition.

**Example and result**

```javascript
function Run() {
    window.external.CloseDocument();
}
```

**Expected result:** A clean Untitled book is open.

<!-- method-source: Saving and serialization in API 1.5.0 -->

`SaveCurrentDocument`, `SaveCurrentDocumentAs`, `SaveDocumentCopy`, `SerializeCurrentDocument` and `SaveSerializedDocumentCopy` require a running script and an open document. They reject calls during a `BeginDocumentUpdate` batch, an open Undo group, or another save operation already in progress. To ask for a filename, call `SelectSaveFile()` separately. A failure raises a COM HRESULT and remains available through `GetLastScriptingError()`. A successful call preserves the previous error.

| Operation | Current path and save point | Undo/Redo | Modified Source |
| --- | --- | --- | --- |
| Save / Save As | Updated after a successful write | Preserved | Fails before writing. Apply Source through the normal editor view switch first. |
| Copy / file export | Unchanged | Preserved | Reads the current Scintilla buffer without applying it to Body |
| Serialization to string | Unchanged | Preserved | Reads the current Scintilla buffer |

Snapshot uses the default FBE serializer and MSXML6/SAX, including table, FBD, and binary data validation. Invalid Source is rejected; the old Body is not substituted. Snapshot does not normalize live DOM, does not change selection, view, encoding, and restore points. Copy does not update MRU and working directory. Recording prepares in a temporary file in the target directory, is verified by size, and is flushed to disk before creation or replacement.

`overwrite=false` prevents replacements, including when creating a file concurrently. After a safe failure, including name conflict during `overwrite:false`, the temporary `fbs` is deleted. In case of an ambiguous replacement error, such as 1176/1177, the completed temporary result is saved for recovery: Win32 `ReplaceFileW` does not guarantee a full rollback of all failed states. Do not consider an exception as proof that the file is guaranteed not to be affected if the system reported a partial result of the replacement.

Paths must be absolute, without embedded NUL or alternative stream, with extension `.fb2`/`.fbd`. At this stage, the restriction of ordinary Win32 paths `MAX_PATH` applies. ZIP/RAR are not valid assignments for a copy. The match with the original file/container is also checked by the Windows file identity, including hard links and paths through junctions. Independent copy of the original file is prohibited even with `overwrite=true`.

<a id="en-api-savecurrentdocument"></a>

### `SaveCurrentDocument()`

**Purpose:** `SaveCurrentDocument()` saves the open named book at the current path.

**Signature and parameters:** `window.external.SaveCurrentDocument()`.

DISPID **164** · FBE Next API 1.5.0.

Takes no parameters.

**Return value:** `true` after successful recording; errors are passed through COM.

**Behavior, limitations and errors:** Saves an already named book via `DocumentSaveController`. For a new book, Save As (`save-as-required`) is required. Checks file availability and fingerprint; external changes give error `document-modified-externally`. For ZIP, uses default update of the selected record, saving other records, path, occurrence, and new fingerprint. Reverse saving to RAR is not supported (`save-not-supported`); use Save As in a regular file.

See also · [`SaveDocument()`](#en-api-savedocument), [`SaveCurrentDocumentAs()`](#en-api-savecurrentdocumentas), [`SaveDocumentCopy()`](#en-api-savedocumentcopy).

**Example and result**

```javascript
function Run() {
    try { window.external.SaveCurrentDocument(); }
    catch (e) { window.external.MsgBox(window.external.GetLastScriptingError()); }
}
```

**Expected result:** A valid named book is saved, dirty-state is cleared, Undo/Redo history remains. On failure, shows diagnostic.

<a id="en-api-savecurrentdocumentas"></a>

### `SaveCurrentDocumentAs(path, overwrite)`

**Purpose:** Saves the book in the usual FB2/FBD and makes the new path current.

**Signature and parameters:** `window.external.SaveCurrentDocumentAs(path, overwrite)`.

DISPID **165** · FBE Next API 1.5.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `path` | Yes | File path string. See the behavior section for path requirements. |
| `overwrite` | Yes | Logical value: explicit overwrite. `false` prevents replacing an existing file. |

**Return value:** `true` after successful saving and updating the document state.

**Behavior, limitations and errors:** For COM, requires `BSTR` and `VT_BOOL`; the number `1` instead of `true` is not accepted. After recording the usual FB2/FBD, the new file becomes current: the path, type, session, fingerprint, savepoint, MRU, header, and status are updated. Save As from ZIP/RAR saves the original archive. The format is determined by the extension and is checked before recording without removing elements. For a matching current file, save handling applies; if `overwrite=false` exists, the existing assignment is rejected.

See also · [`SaveDocumentAs()`](#en-api-savedocumentas), [`SaveCurrentDocument()`](#en-api-savecurrentdocument), [`SaveDocumentCopy()`](#en-api-savedocumentcopy).

**Example and result**

```javascript
function Run() {
    window.external.SaveCurrentDocumentAs("D:\\Books\\Новое имя.fb2", false);
}
```

**Expected result:** When the existing directory `D:\Books` and a new name are provided, a file «New Name.fb2» is created; it becomes the current file. The existing file is not overwritten.

<a id="en-api-savedocumentcopy"></a>

### `SaveDocumentCopy(path[, overwrite])`

**Purpose:** Creates an independent copy of the current book without modifying the open document.

**Signature and parameters:** `window.external.SaveDocumentCopy(path[, overwrite])`.

DISPID **166** · FBE Next API 1.5.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `path` | Yes | File path string. See the behavior section for path requirements. |
| `overwrite` | No | Boolean. Defaults to `false`. Only `true` permits replacement. |

**Return value:** `true` after successful recording; does not mean clearing the dirty-state of an open book.

**Behavior, limitations and errors:** For COM, requires `BSTR` and `VT_BOOL`; `1` number instead of `true` is not accepted. Saves the current independent copy in the current FB2/FBD type and encoding. The extension must match the type; no implicit conversion. The original book, its name, dirty-state, Undo/Redo, and recovery remain unchanged. `true` value does not mean the open book is saved.

See also · [`SaveDocument()`](#en-api-savedocument), [`SaveDocumentAs()`](#en-api-savedocumentas), [`SaveSerializedDocumentCopy()`](#en-api-saveserializeddocumentcopy).

**Example and result**

```javascript
function Run() {
    window.external.SaveDocumentCopy("D:\\Books\\Копия.fb2");
}
```

**Expected result:** For an open FB2 and a new name, a copy is created as «Copy.fb2». The current path, changes, selection, and Undo/Redo are preserved.

<a id="en-api-serializecurrentdocument"></a>

### `SerializeCurrentDocument()`

**Purpose:** Serializes the current document into a full XML book without saving the file.

**Signature and parameters:** `window.external.SerializeCurrentDocument()`.

DISPID **167** · FBE Next API 1.5.0.

Takes no parameters.

**Return value:** The complete XML as a `BSTR`. If it exceeds the limit, the method raises a COM error without truncating it.

**Behavior, limitations and errors:** XML includes the declaration, description, all body, namespaces, links, and binary attachment.

The result limit is **8 MiB UTF-16**, which is 4,194,304 code units. Exceeding this limit results in a COM-error `message-too-long`, and XML is not truncated.
**For large books use file `SaveSerializedDocumentCopy()`**: its result does not pass XML to JScript and is not limited by a string limit. Win32 internal memory is still limited; memory allocation errors reject the operation. File buffer is limited to 512 MiB; this is a separate memory protection process limit.

See also · [`GetXML()`](#en-api-getxml), [`GetSourceText()`](#en-api-getsourcetext), [`SaveSerializedDocumentCopy()`](#en-api-saveserializeddocumentcopy).

**Example and result**

```javascript
function Run() {
    var xml = window.external.SerializeCurrentDocument();
    window.external.MsgBox("Символов XML: " + xml.length);
}
```

**Expected result:** The message box shows the character count of the complete XML. The script creates no file and leaves the open book and its history intact.

<a id="en-api-saveserializeddocumentcopy"></a>

### `SaveSerializedDocumentCopy(path, optionsJson)`

**Purpose:** Exports the current book using an explicit file format and encoding.

**Signature and parameters:** `window.external.SaveSerializedDocumentCopy(path, optionsJson)`.

DISPID **168** · FBE Next API 1.5.0.

| Parameter | Required | Type and purpose |
| --- | --- | --- |
| `path` | Yes | File path string. See the behavior section for path requirements. |
| `optionsJson` | Yes | JSON string with operation parameters; fields, default values, and limitations are described below. |

**Return value:** `true` after a successful independent copy is saved.

**Behavior, limitations and errors:** Both parameters are strict strings (`BSTR`).

| JSON key | Allowed values | @SaveSerializedDocumentCopy(path, optionsJson)@ |
| --- | --- | --- |
| `format` | `current`, `fb2`, `fbd` | `current` |
| `encoding` | `current`, `utf-8` | `current` |
| `overwrite` | JSON boolean | `false` |

The default is an empty object. Unknown/repeated keys, other values, and incorrect types are rejected. The format must match the extension. Existing structural rules of FBD are applied: FBD-compatible export from FB2→FBD retains body and does not delete them; FBD description without required FB2 body cannot be exported to FB2 by pretending content exists. The encoding of the original book is not changed.

In Source `encoding:"current"` uses the current XML declaration encoding of the editable text; without a declaration, the encoding of the open book is applied. An invalid declaration or unsupported MSXML encoding is rejected before writing the file. `SerializeCurrentDocument()` reflects the same current declaration in `BSTR`; itself `BSTR` remains as a UTF-16 string. `encoding:"utf-8"` explicitly sets the declaration to UTF-8 and writes the bytes as UTF-8. These operations do not apply Source to the document and do not change its encoding, text, selection, dirty state, or Undo/Redo.

**Example and result**

```javascript
function Run() {
    window.external.SaveSerializedDocumentCopy(
        "D:\\Books\\Экспорт.fb2",
        '{"format":"fb2","encoding":"utf-8","overwrite":false}'
    );
}
```

**Expected result:** If the existing directory `D:\Books` and a compatible FB2 are created, a new 'Export.fb2' in UTF-8 is created; the original book and its encoding remain unchanged.

<a id="en-complete-scripts-that-combine-api-methods"></a>
<a id="en-practical-api-examples"></a>

## Practical examples of using the API

This section combines API methods to build tools for the editor. Save the original examples below as ordinary `.js` scripts: they run in the context of an open book. Batch scripts (.batch.js) can switch between books, run other scripts and produce a shared report. See also [Batch script examples (.batch.js)](#en-batch-script-examples). Scripts are written for **Microsoft JScript**, without `let`, arrow functions, and `async/await`. Run them one at a time. Examples that change a book, first test on a test FB2; saving a book to disk is not automatically performed.

> **Reading JSON.** Several methods return a JSON string. Use `JSON.parse` where available. The examples fall back to `eval` only for JSON returned directly by `window.external` in the same call. Never pass FB2/XML, external files, or arbitrary user text to that fallback. For a script you distribute, include a tested JSON parser that works without `eval`.

<a id="en-complex-report"></a>
### Scenario A. Validate the current book and write a report

**Task:** Run the command to get information about the open book, check its validity, and save a text report with a unique name. The original FB2 file remains unchanged. Combination: `HasScriptingMethod`, `GetDocumentFileName`, `GetCurrentViewMode`, `IsDocumentModified`, `ValidateCurrentDocument`, `GetSelectionInfo`, `GetDocumentDirectory`, `GetCurrentScriptDirectory`, `CombinePath`, `GetUUID`, `WriteTextFileEx`, `SetStatusBarText`, `GetLastScriptingError`.

```javascript
function HasApi(name) {
    try { return window.external.HasScriptingMethod(name); }
    catch (e) { return false; }
}

function Run() {
    var ext = window.external;
    if (!HasApi('ValidateCurrentDocument') ||
        !HasApi('WriteTextFileEx') || !HasApi('GetSelectionInfo')) {
        ext.MsgBox('Нужен FBE Next с API 1.2.0.');
        return;
    }
    if (!ext.AskYesNo('Проверить книгу и сохранить отчёт?')) return;

    var name = ext.GetDocumentFileName() || '(новая книга)';
    var mode = ext.GetCurrentViewMode();
    var dirty = ext.IsDocumentModified();
    var validation = ext.ValidateCurrentDocument('{}');
    var selection = ext.GetSelectionInfo();

    var report = 'Отчёт FBE Next\r\n' +
        'Книга: ' + name + '\r\n' +
        'Режим: ' + mode + '\r\n' +
        'Несохранённые изменения: ' + dirty + '\r\n' +
        'Валидация: ' + validation + '\r\n' +
        'Информация о выделении: ' + selection + '\r\n';

    // Write the report next to the saved book, or next to the script if the book is unsaved.
    var dir = ext.GetDocumentDirectory() || ext.GetCurrentScriptDirectory();
    if (!dir) { ext.MsgBox('Не удалось определить каталог отчёта.'); return; }
    var file = 'fbe-audit-' + ext.GetUUID() + '.txt';
    var path = ext.CombinePath(dir, file);

    try {
        ext.WriteTextFileEx(path, report, false, 'utf-8');
        ext.SetStatusBarText('Аудит завершён: ' + name);
        ext.MsgBox('Отчёт сохранён:\n' + path);
    } catch (e) {
        ext.MsgBox('Сбой записи. Диагностика:\n' +
                   ext.GetLastScriptingError());
    }
}
```

**Example and result:** If an `Повесть.fb2` is open in Design view and there are unsaved changes, a file `fbe-audit-<UUID>.txt` will appear. In it will be `Книга: Повесть.fb2`, `Режим: design`, `Несохранённые изменения: true` and JSON for the result of the standard check. **The text of the book itself is not exported.** If permission is denied, no report is created and the book remains unchanged.

<a id="en-complex-nbsp"></a>
### Scenario B. Insert non-breaking spaces in one Undo operation

**Task:** Replace a regular space in a strictly defined text sequence with a non-breaking space in FBE, **without destroying embedded formatting tags**. Combination: `GetCurrentViewMode`, `GetNBSP`, `GetScriptSetting`, `AskYesNo`, `BeginDocumentUpdate`, `BeginProgress`, `SetProgress`, `IsProgressCancelled`, `EndProgress`, `EndDocumentUpdate`, `SetStatusBarText`.

```javascript
function ReplaceInTextNodes(node, nbsp) {
    var changed = 0;
    var children = node.childNodes;
    for (var i = 0; i < children.length; i++) {
        var item = children[i];
        if (item.nodeType == 3) { // Text node, without changing HTML tags.
            var oldText = String(item.nodeValue);
            var matches = oldText.match(/г\. Москва/g);
            if (matches) {
                item.nodeValue = oldText.replace(/г\. Москва/g, 'г.' + nbsp + 'Москва');
                changed += matches.length;
            }
        } else if (item.nodeType == 1) {
            changed += ReplaceInTextNodes(item, nbsp);
        }
    }
    return changed;
}

function Run() {
    var ext = window.external;
    try {
        if (!ext.HasScriptingMethod('BeginDocumentUpdate') ||
            !ext.HasScriptingMethod('BeginProgress')) {
            ext.MsgBox('Требуется API 1.1.0 или новее.');
            return;
        }
    } catch (e) { ext.MsgBox('Новый API недоступен.'); return; }

    if (ext.GetCurrentViewMode() != 'design') {
        ext.MsgBox('Откройте книгу в режиме Design.'); return;
    }
    var enabled = ext.GetScriptSetting('docs.example.fixMoscow', true);
    if (!enabled) { ext.MsgBox('Сценарий отключён в настройках скрипта.'); return; }
    var root = document.getElementById('fbw_body');
    if (!root) return;
    var paragraphs = root.getElementsByTagName('P');
    if (!paragraphs.length) { ext.MsgBox('Нет абзацев.'); return; }
    if (!ext.AskYesNo('Исправить «г. Москва» во всех абзацах книги?')) return;

    var nbsp = ext.GetNBSP();
    var changes = 0;
    var cancelled = false;
    var token = ext.BeginDocumentUpdate('Неразрывный пробел после г.',
                                        '{"suspendRedraw":true}');
    try {
        var progress = null;
        try {
            progress = ext.BeginProgress('Нормализация текста', paragraphs.length);
            for (var i = 0; i < paragraphs.length; i++) {
                if (ext.IsProgressCancelled(progress)) { cancelled = true; break; }
                changes += ReplaceInTextNodes(paragraphs[i], nbsp);
                if (i % 20 == 0 || i + 1 == paragraphs.length) {
                    ext.SetProgress(progress, i + 1, 'Абзац ' + (i + 1));
                }
            }
        } finally {
            if (progress !== null) ext.EndProgress(progress);
        }
    } finally {
        ext.EndDocumentUpdate(token);
    }
    ext.SetStatusBarText('Замен пробела: ' + changes);
    ext.MsgBox('Заменено: ' + changes +
               (cancelled ? '\nОтменено пользователем (частичная правка).' : '') +
               '\nПравку можно отменить одним Ctrl+Z.');
}
```

**Example and result:** With three matches, **`г. Москва`** becomes **`г. Москва`** with a non-breaking space, and the message shows **“Заменено: 3”** (three replacements). `Ctrl+Z` undoes every change in the batch. If the user cancels, completed edits remain applied until undone. `IsProgressCancelled` does not pump arbitrary Windows messages, so a busy loop can delay the response to the Cancel button.

<a id="en-complex-images"></a>
### Scenario C. Inventory embedded FB2 images and export a TSV report

**Task:** Scenario C. Inventory of FB2 images with TSV export; collect a table of ID, MIME, size in bytes, and resolution of embedded images, choose a folder and save TSV for opening in Excel/Calc. Combination: `GetBinarySize`, `GetImageDimsByData`, `GetDocumentFileName`, `SelectFolder`, `CombinePath`, `GetUUID`, `WriteTextFileEx`, `GetLastScriptingError`.

```javascript
function ParseHostJson(value) {
    if (typeof JSON != 'undefined' && JSON && typeof JSON.parse == 'function')
        return JSON.parse(value);
    // Use only a trusted JSON string returned directly by the FBE API.
    return eval('(' + value + ')');
}
function TsvCell(value) {
    return String(value).replace(/[\t\r\n]/g, ' ');
}

function Run() {
    var ext = window.external;
    try {
        if (!ext.HasScriptingMethod('SelectFolder') ||
            !ext.HasScriptingMethod('WriteTextFileEx')) {
            ext.MsgBox('Нужен API 1.1.0 или новее.'); return;
        }
    } catch (e) { ext.MsgBox('Новый API недоступен.'); return; }

    if (!document.all || !document.all.binobj) {
        ext.MsgBox('Контейнер вложений недоступен в этом представлении.'); return;
    }
    var nodes = document.all.binobj.getElementsByTagName('DIV');
    var output = 'ID\tMIME\tРазмер (Б)\tШирина x высота\r\n';
    var images = 0;
    for (var i = 0; i < nodes.length; i++) {
        var binary = nodes[i];
        var mime = String(binary.all.type.value);
        if (mime.toLowerCase().indexOf('image/') != 0) continue;
        var id = String(binary.all.id.value);
        var bytes = ext.GetBinarySize(binary.base64data);
        var dims = ext.GetImageDimsByData(binary.base64data);
        output += TsvCell(id) + '\t' + TsvCell(mime) + '\t' +
                  bytes + '\t' + TsvCell(dims || 'не определено') + '\r\n';
        images++;
    }
    if (!images) { ext.MsgBox('Встроенных изображений нет.'); return; }

    var chosen = ParseHostJson(ext.SelectFolder('{"title":"Куда сохранить список изображений"}'));
    if (chosen.status != 'ok' || !chosen.path) return;
    var path = ext.CombinePath(chosen.path,
                               'fbe-images-' + ext.GetUUID() + '.tsv');
    try {
        ext.WriteTextFileEx(path, output, false, 'utf-8-bom');
        ext.MsgBox('Книга: ' + (ext.GetDocumentFileName() || '(новая)') +
                   '\nИзображений: ' + images + '\nОтчёт: ' + path);
    } catch (e) {
        ext.MsgBox('Не удалось создать отчёт.\n' + ext.GetLastScriptingError());
    }
}
```

**Example and result:** For a book with `cover.jpg` (`image/jpeg`, 600×900, 15342 bytes) and `illustration.png`, the program will create a TSV with two rows of data. UTF-8 with BOM encoding is convenient for opening Cyrillic tables with spreadsheet editors. Embedded images and the FB2 itself do not change; if the folder selection is canceled, the report is not saved.

<a id="en-complex-title"></a>
### Scenario D. Change the book title with MSXML6, validation, and Undo

**Task:** request new title, modify exactly element `description/title-info/book-title`, validate ready XML with built-in validator and apply one Undo operation. Used `GetSourceText`, `InputBoxEx`, `ValidateSourceText`, `GetLastSourceDiagnostic`, `ApplySourceText`, `AskYesNo`, `GetCurrentViewMode` and COM MSXML6 (as in internal JS FBE).

```javascript
function ParseHostJson(value) {
    if (typeof JSON != 'undefined' && JSON && typeof JSON.parse == 'function')
        return JSON.parse(value);
    // Parse only JSON produced by the FBE API. Never pass user input or XML here.
    return eval('(' + value + ')');
}

function Run() {
    var ext = window.external;
    try {
        if (!ext.HasScriptingMethod('InputBoxEx')) {
            ext.MsgBox('Нужен API 1.0.0 или новее.'); return;
        }
    } catch (e) { ext.MsgBox('Новый API недоступен.'); return; }

    var xml = ext.GetSourceText();
    var dom;
    try { dom = new ActiveXObject('Msxml2.DOMDocument.6.0'); }
    catch (e) { ext.MsgBox('MSXML6 недоступен на этом ПК.'); return; }
    dom.async = false;
    dom.validateOnParse = false;
    dom.resolveExternals = false;
    if (!dom.loadXML(xml)) {
        ext.MsgBox('Исходный XML некорректен: ' + dom.parseError.reason);
        return;
    }
    var title = dom.selectSingleNode(
        "/*[local-name()='FictionBook']" +
        "/*[local-name()='description']" +
        "/*[local-name()='title-info']" +
        "/*[local-name()='book-title']");
    if (!title) {
        ext.MsgBox('Тег book-title в title-info не найден (это FB2?).'); return;
    }
    var oldTitle = String(title.text);
    var opts = '{"title":"Название книги","prompt":"Новое название","value":""}';
    var result = ParseHostJson(ext.InputBoxEx(opts));
    if (!result.accepted) return;
    var newTitle = String(result.value).replace(/^\s+|\s+$/g, '');
    if (!newTitle || newTitle == oldTitle) {
        ext.MsgBox('Новое название пустое или не отличается.'); return;
    }
    if (!ext.AskYesNo('Изменить название «' + oldTitle + '» на «' +
                      newTitle + '»?')) return;

    title.text = newTitle; // MSXML escapes special XML characters itself.
    var updated = dom.xml;
    if (!ext.ValidateSourceText(updated)) {
        ext.MsgBox('Не прошло проверку: ' + ext.GetLastSourceDiagnostic());
        return;
    }
    if (!ext.ApplySourceText(updated, 'Изменить название книги')) {
        ext.MsgBox('Применить XML не удалось: ' + ext.GetLastSourceDiagnostic());
        return;
    }
    ext.MsgBox('Название изменено. Доступен Ctrl+Z; книгу ещё нужно сохранить.');
}
```

**Example and result:** for a book titled «Draft», user inputs «Ready» and confirms; text `<book-title>` changes, operation goes into Undo history, but **file on disk is not saved**. MSXML6 during serialization `dom.xml` may normalize spaces/formatting of XML and way representations of attachments. Therefore, this approach is suitable when you consciously allow re-serialization of **the entire book**. For precise editing without rewriting the rest of the XML, a more complex solution is required.

<a id="en-complex-selection"></a>
### Scenario E. Export selected text to a new TXT file

**Task:** take only highlighted text from Design/Source/Description, request author name through `InputBoxEx`, suggest save path, write UTF-8-file without overwriting existing and show diagnostic error. Combination: `GetSelectionText`, `GetSelectionInfo`, `InputBoxEx`, `SelectSaveFile`, `WriteTextFileEx`, `GetDocumentFileName`, `GetLastScriptingError`, `ClearLastScriptingError`.

```javascript
function ParseHostJson(value) {
    if (typeof JSON != 'undefined' && JSON && typeof JSON.parse == 'function')
        return JSON.parse(value);
    // Use only JSON returned directly by FBE here.
    return eval('(' + value + ')');
}

function Run() {
    var ext = window.external;
    try {
        if (!ext.HasScriptingMethod('GetSelectionText') ||
            !ext.HasScriptingMethod('SelectSaveFile') ||
            !ext.HasScriptingMethod('WriteTextFileEx')) {
            ext.MsgBox('Нужен API 1.1.0 или новее.'); return;
        }
    } catch (e) { ext.MsgBox('Новый API недоступен.'); return; }

    var selected = ext.GetSelectionText();
    if (!selected) { ext.MsgBox('Сначала выделите текст.'); return; }
    var selectionInfo = ext.GetSelectionInfo();

    var author = ParseHostJson(ext.InputBoxEx(
        '{"title":"Цитата","prompt":"Укажите автора цитаты","value":""}'));
    if (!author.accepted) return;

    var target = ParseHostJson(ext.SelectSaveFile(
        '{"title":"Сохранить выделенную цитату","defaultExtension":"txt",' +
        '"filters":[{"name":"Текстовый файл","pattern":"*.txt"}]}'));
    if (target.status != 'ok' || !target.path) return;

    var text = 'Книга: ' + (ext.GetDocumentFileName() || '(новая)') + '\r\n' +
               'Автор: ' + author.value + '\r\n' +
               'Сведения о выделении: ' + selectionInfo + '\r\n' +
               '----\r\n' + selected + '\r\n';
    ext.ClearLastScriptingError();
    try {
        ext.WriteTextFileEx(target.path, text, false, 'utf-8');
        ext.MsgBox('Цитата сохранена:\n' + target.path);
    } catch (e) {
        ext.MsgBox('Файл не записан и не перезаписан.\n' +
                   ext.GetLastScriptingError());
    }
}
```

**Example and result:** if highlight «At the beginning was the word», indicate author «Author of the book» and choose **new** `citation.txt`, a file with source, author, highlighting details and quote itself will be created. If in the dialog existing file is selected, `WriteTextFileEx(..., false)` refuses with a COM-error and **does not replace** it, even if there was confirmation of existing name in system dialog earlier. Original book remains unchanged.

<a id="en-complex-backup"></a>
### Scenario F. Back up the book before editing

**Task and methods:** before formatting the first non-empty paragraph of the section as a subheading, create independent copy: `SaveDocumentCopy`, `GetUUID`, `BeginDocumentUpdate`, `EndDocumentUpdate`, `ShowMessage`, `PushStatusBarText` / `PopStatusBarText`.

**Conditions and limitations:** API 1.5.0, Design view, non-empty paragraph section, named ordinary FB2/FBD and available for writing book directory. For new book and ZIP/RAR first select ordinary file through Save As. Copy gets current unsaved changes. If copy creation fails, editing does not start. `overwrite:false` protects even in case of unique name conflict.

**Example and result**

```javascript
function FirstTextParagraph(root) {
    if (!root) return null;
    var paragraphs = root.getElementsByTagName('P');
    for (var i = 0; i < paragraphs.length; i++) {
        if (paragraphs[i].parentNode.className == 'section' &&
            /\S/.test(paragraphs[i].innerText)) return paragraphs[i];
    }
    return null;
}
function HostJson(value) {
    // Use only JSON returned directly by FBE. Never pass arbitrary data here.
    return eval('(' + value + ')');
}
function Run() {
    var ext = window.external, update = null, status = null;
    try {
        try {
            ext.ClearLastScriptingError();
            if (ext.GetCurrentViewMode() != 'design') {
                ext.MsgBox('Переключитесь в Design.'); return;
            }
            var extension = ext.GetExtension(ext.GetDocumentFileName()).toLowerCase();
            var directory = ext.GetDocumentDirectory();
            if (!directory || (extension != '.fb2' && extension != '.fbd')) {
                ext.MsgBox('Нужна именованная обычная книга FB2/FBD.'); return;
            }
            var body = document.getElementById('fbw_body');
            var p = FirstTextParagraph(body);
            if (!p || p.className == 'subtitle') {
                ext.MsgBox('Нет подходящего абзаца для изменения.'); return;
            }
            var answer = HostJson(ext.ShowMessage(
                'Создать копию и сделать первый абзац подзаголовком?',
                'Резервная копия', 'yesnocancel', 'question'));
            if (answer.status == 'cancelled' || answer.button == 'no') return;
            if (answer.status != 'ok' || answer.button != 'yes')
                throw new Error('Подтверждение недоступно: ' + answer.code);
            status = ext.PushStatusBarText('Создание резервной копии...');
            var backup = ext.CombinePath(directory, 'fbe-backup-' + ext.GetUUID() + extension);
            ext.SaveDocumentCopy(backup, false); // Before opening the Undo-group
            update = ext.BeginDocumentUpdate('Первый абзац — подзаголовок', '{}');
            ext.SetStyleEx(document, p, 'subtitle');
            ext.MsgBox('Копия: ' + backup + '\nПравка доступна через одно Undo.');
        } finally {
            try { if (update !== null) ext.EndDocumentUpdate(update); }
            finally { if (status !== null) ext.PopStatusBarText(status); }
        }
    } catch (e) {
        ext.MsgBox('Операция остановлена: ' + (e.description || e.message) +
                   '\n' + ext.GetLastScriptingError());
    }
}
```

**Inputs and expected result:** book `D:\Books\Черновик.fb2`, first paragraph "Introduction", normal class. After "Yes" appears `fbe-backup-<UUID>.fb2` with previous formatting, open paragraph receives `subtitle`. **Changes the book and creates a file.** One Undo undoes the formatting but does not delete the backup. Undo before confirmation does not create a file. If an error occurs after writing, the copy remains; batch Undo does not promise an automatic rollback for partial edits.

<a id="en-complex-source-export"></a>
### Scenario G. Validate unsaved Source and export it as FB2 or FBD

**Task and methods:** check current editable XML and export independent copy: `ValidateCurrentDocument`, `SaveSerializedDocumentCopy`, `GetLastScriptingError`, `SelectSaveFile`, `PushStatusBarText` / `PopStatusBarText`.

**Conditions and limitations:** API 1.5.0, active Source. Validator should return simultaneously `status:"ok"` and `valid:true`. The selected extension defines the format; FB2→FBD saves body, FBD without body→FB2 rejected. In the example, UTF-8 is explicitly chosen; `encoding:"current"` instead considers the Source declaration. The target directory must exist. Confirmation of overwrite in system dialog does not allow replacement in API.

**Example and result**

```javascript
function HostJson(value) { return eval('(' + value + ')'); } // Only FBE response.
function Run() {
    var ext = window.external, status = null;
    try {
        try {
            ext.ClearLastScriptingError();
            if (ext.GetCurrentViewMode() != 'source') {
                ext.MsgBox('Сначала откройте Source и внесите правки.'); return;
            }
            status = ext.PushStatusBarText('Проверка XML Source...');
            var validation = HostJson(ext.ValidateCurrentDocument('{}'));
            if (validation.status != 'ok' || validation.valid !== true) {
                ext.MsgBox('Экспорт отменён: ' +
                    (validation.errors.length ? validation.errors[0].message : 'XML не подтверждён'));
                return;
            }
            var target = HostJson(ext.SelectSaveFile(
                '{"title":"Экспорт Source без перезаписи","defaultExtension":"fb2",' +
                '"filters":[{"name":"FB2 / FBD","pattern":"*.fb2;*.fbd"}]}'));
            if (target.status == 'cancelled') return;
            if (target.status != 'ok' || !target.path) throw new Error('Не выбран путь экспорта');
            var extension = ext.GetExtension(target.path).toLowerCase();
            if (extension != '.fb2' && extension != '.fbd')
                throw new Error('Выберите расширение .fb2 или .fbd');
            var format = extension.substr(1);
            ext.SaveSerializedDocumentCopy(target.path,
                '{"format":"' + format + '","encoding":"utf-8","overwrite":false}');
            ext.MsgBox('Экспорт создан: ' + target.path + '\nSource не применён к Body.');
        } finally { if (status !== null) ext.PopStatusBarText(status); }
    } catch (e) {
        ext.MsgBox('Экспорт не выполнен: ' + (e.description || e.message) +
                   '\n' + ext.GetLastScriptingError());
    }
}
```

**Inputs and expected result:** In uncommitted Source, the name is changed from "Draft" to "Edit". Choosing a new `D:\Export\Правка.fbd` creates a UTF-8 FBD with the name "Edit" and all body. Invalid XML, incompatible format, original path or existing file gives refusal. **Does not change the book, only creates a new file; Undo not added.** Source, cursor, selection and dirty-state preserved; cancel dialog does not create a file.

<a id="en-complex-binary-report"></a>
### Scenario H. Write a report for a selected attachment

**Task and methods:** select attachment by ID, get actual information and write new report: `SelectFromList`, `GetBinaryInfo`, `WriteTextFileEx`, `GetUUID`, `PushStatusBarText` / `PopStatusBarText`.

**Conditions and limitations:** API 1.4.0+, Design/Description, the book contains attachments. The list is taken from the current `binobj`, information is through binary API; content is not decoded in the script. More than 2048 objects require separate search interface. IDs/signatures are escaped as JSON. Value `referenceCount:null` means no reliable count, not zero references. The report is saved to a temporary directory and remains there.

**Example and result**

```javascript
function HostJson(value) { return eval('(' + value + ')'); } // Only FBE response.
function JsonString(value) {
    return '"' + String(value).replace(/[\\"\x00-\x1f]/g, function (c) {
        var hex = c.charCodeAt(0).toString(16);
        return '\\u' + ('0000' + hex).slice(-4);
    }) + '"';
}
function Run() {
    var ext = window.external, status = null;
    try {
        try {
            ext.ClearLastScriptingError();
            if (ext.GetCurrentViewMode() == 'source') {
                ext.MsgBox('Переключитесь в Design или Description.'); return;
            }
            var container = document.getElementById('binobj');
            var nodes = container ? container.getElementsByTagName('DIV') : [];
            if (!nodes.length) { ext.MsgBox('Вложений нет.'); return; }
            if (nodes.length > 2048) throw new Error('Слишком много вложений для этого списка');
            var items = [];
            for (var i = 0; i < nodes.length; i++) {
                var id = String(nodes[i].all.id.value);
                items.push('{"id":' + JsonString(id) + ',"label":' + JsonString(id) + '}');
            }
            var choice = HostJson(ext.SelectFromList(
                '{"title":"Отчёт о вложении","items":[' + items.join(',') + ']}'));
            if (choice.status == 'cancelled') return;
            if (choice.status != 'ok') throw new Error('Выбор не выполнен: ' + choice.code);
            status = ext.PushStatusBarText('Получение сведений о вложении...');
            var info = HostJson(ext.GetBinaryInfo(choice.selectedId));
            var report = 'ID: ' + info.id + '\r\nMIME: ' + info.mimeType +
                '\r\nРазмер: ' + info.size + ' байт\r\nРазмеры: ' +
                (info.width === null ? 'не определены' : info.width + ' x ' + info.height) +
                '\r\nСсылки: ' + (info.referenceCount === null ? 'не подсчитаны' : info.referenceCount) + '\r\n';
            var path = ext.CombinePath(ext.GetTempDirectory(), 'fbe-binary-' + ext.GetUUID() + '.txt');
            ext.WriteTextFileEx(path, report, false, 'utf-8-bom');
            ext.MsgBox('Отчёт создан: ' + path);
        } finally { if (status !== null) ext.PopStatusBarText(status); }
    } catch (e) {
        ext.MsgBox('Отчёт не создан: ' + (e.description || e.message) +
                   '\n' + ext.GetLastScriptingError());
    }
}
```

**Inputs and expected result:** selected `cover.png`, `image/png`, 15342 bytes, 600×800. New `%TEMP%\fbe-binary-<UUID>.txt` contains these fields; `referenceCount:null` is recorded as 'not counted'. **The book does not change, creates a new TXT with BOM, Undo is not added.** Undo is not added until selection is cancelled; error is not treated as successful empty report.

<a id="en-complex-safe-clipboard"></a>
### Scenario I. Copy selected text and safe HTML

**Task and methods:** copy the selected text with line breaks into two formats: `GetSelectionText`, `SetClipboardHtml`, `ShowMessage`, `PushStatusBarText` / `PopStatusBarText`.

**Conditions and limitations:** API 1.4.0+, non-empty selection. Previous content of the system Clipboard is replaced only after confirmation. Example intentionally copies text and line breaks, not complex HTML markup. Special characters are escaped before passing to the sanitizing function. Clipboard API limits apply; on error, the buffer is saved. OLE publication failure is treated as an error.

**Example and result**

```javascript
function HostJson(value) { return eval('(' + value + ')'); } // Only FBE response.
function HtmlText(text) {
    return String(text).replace(/&/g, '&amp;').replace(/</g, '&lt;')
        .replace(/>/g, '&gt;').replace(/"/g, '&quot;');
}
function Run() {
    var ext = window.external, status = null;
    try {
        try {
            var text = ext.GetSelectionText();
            if (!text) { ext.ShowMessage('Сначала выделите текст.', 'Копирование', 'ok', 'info'); return; }
            var answer = HostJson(ext.ShowMessage('Заменить буфер обмена выделенным текстом?',
                'Копирование', 'yesnocancel', 'question'));
            if (answer.status == 'cancelled' || answer.button == 'no') return;
            if (answer.status != 'ok' || answer.button != 'yes') throw new Error('Нет подтверждения');
            status = ext.PushStatusBarText('Подготовка безопасного HTML...');
            var html = '<p>' + HtmlText(text).replace(/\r\n|\r|\n/g, '<br>') + '</p>';
            ext.SetClipboardHtml(html, text);
            ext.ShowMessage('Текст и безопасный HTML скопированы.', 'Копирование', 'ok', 'info');
        } finally { if (status !== null) ext.PopStatusBarText(status); }
    } catch (e) {
        ext.ShowMessage('Копирование не выполнено: ' + (e.description || e.message),
            'Копирование', 'ok', 'error');
    }
}
```

**Inputs and expected result:** selected `A < B & C` and the next line 'Quote'. After 'Yes', the text format contains the original selection, HTML is a paragraph with `A &lt; B &amp; C` and line break. Text `<script>` within the selection remains text and is not executed. **The book does not change, no files are created, Undo is not added; replaces the Clipboard.** 'No'/'Cancel' leaves the buffer unchanged. Local automatic checks use isolated `TestStorage`, not the real user buffer.

<a id="en-complex-preferences"></a>
### Scenario J. Apply text normalization and remember the selected rules

**Task and methods:** select the space normalization rules, remember the selection and apply it with a single Undo: `GetScriptSetting`, `SetScriptSetting`, `SelectMultipleFromList`, `BeginDocumentUpdate`, `EndDocumentUpdate`, `GetNBSP` and status stack.

**Conditions and limitations:** API 1.4.0+, Design mode. The rules are applied to individual text nodes `fbw_body`, preserving nested markup; matching, separated by a tag, is not changed. Check for U+00A0 by `nodeValue` or XML: MSHTML may normalize `innerText`. Support for collapsing consecutive ordinary spaces and non-breaking space in "e.g. Moscow". The file script identity defines the scope of settings; save the example as a permanent separate JS file. Settings are recorded before the edit, their recording does not include Undo and is not a general transaction with the document.

**Example and result**

```javascript
function HostJson(value) { return eval('(' + value + ')'); } // Only FBE response.
function Run() {
    var ext = window.external, update = null, status = null;
    try {
        try {
            ext.ClearLastScriptingError();
            if (ext.GetCurrentViewMode() != 'design') { ext.MsgBox('Нужен Design.'); return; }
            var selected = [];
            if (ext.GetScriptSetting('cleanup.spaces', false)) selected.push('spaces');
            if (ext.GetScriptSetting('cleanup.nbsp', true)) selected.push('nbsp');
            var answer = HostJson(ext.SelectMultipleFromList(
                '{"title":"Нормализация пробелов","items":[' +
                '{"id":"spaces","label":"Схлопнуть повторные обычные пробелы"},' +
                '{"id":"nbsp","label":"Неразрывный пробел после г."}],' +
                '"selectedIds":[' + (selected.length ? '"' + selected.join('","') + '"' : '') + ']}'));
            if (answer.status == 'cancelled') return;
            if (answer.status != 'ok') throw new Error('Выбор не выполнен: ' + answer.code);
            var spaces = false, nbsp = false;
            for (var i = 0; i < answer.selectedIds.length; i++) {
                if (answer.selectedIds[i] == 'spaces') spaces = true;
                if (answer.selectedIds[i] == 'nbsp') nbsp = true;
            }
            if (!ext.SetScriptSetting('cleanup.spaces', spaces) ||
                !ext.SetScriptSetting('cleanup.nbsp', nbsp))
                throw new Error('Не удалось сохранить предпочтения; книга не изменена');
            var body = document.getElementById('fbw_body');
            if (!body) return;
            var stack = [body], edits = [], nonbreaking = ext.GetNBSP();
            while (stack.length) {
                var node = stack.pop();
                if (node.nodeType == 3) {
                    var before = node.nodeValue, after = before;
                    if (spaces) after = after.replace(/ {2,}/g, ' ');
                    if (nbsp) after = after.replace(/г\. (?=[А-ЯЁ])/g, 'г.' + nonbreaking);
                    if (after != before) edits.push({node:node, value:after});
                } else {
                    for (var child = node.lastChild; child; child = child.previousSibling) stack.push(child);
                }
            }
            if (!edits.length) { ext.MsgBox('Настройки сохранены; изменений текста нет.'); return; }
            status = ext.PushStatusBarText('Нормализация пробелов...');
            update = ext.BeginDocumentUpdate('Настраиваемая нормализация пробелов', '{"suspendRedraw":true}');
            for (var j = 0; j < edits.length; j++) edits[j].node.nodeValue = edits[j].value;
            ext.MsgBox('Изменено текстовых узлов: ' + edits.length + '. Доступно одно Undo.');
        } finally {
            try { if (update !== null) ext.EndDocumentUpdate(update); }
            finally { if (status !== null) ext.PopStatusBarText(status); }
        }
    } catch (e) {
        ext.MsgBox('Обработка остановлена: ' + (e.description || e.message) +
                   '\n' + ext.GetLastScriptingError());
    }
}
```

**Inputs and expected result:** paragraph `г. Москва  — столица`, both rules are selected. Result — `г. Москва — столица`: after `г.` U+00A0 from `GetNBSP()`, one ordinary space before the hyphen. The next run preselects both rules. **Changes the book, records only settings, no separate report files are created.** One Undo returns the text but not the preferences. Unselecting does not change the text or settings; confirmed empty selection saves disabled rules and does not create Undo. If an error occurs during editing, the batch is closed, what has been done is available for Undo; automatic rollback is not guaranteed.

### Brief table of composite scenario checks

| Scenario | Changes the book | Creates a file | Example of expected result |
| --- | --- | --- | --- |
| A. Book audit | No | Yes, new TXT | `fbe-audit-<UUID>.txt` with validation status |
| B. Non-breaking spaces | Yes, one Undo | No | 3 changes, Ctrl+Z undoes the result |
| C. Attachments | No | Yes, new TSV | ID, MIME, bytes, image resolution |
| D. FB2 title | Yes, one Undo | No | `<book-title>Готово</book-title>` |
| E. Selected quote | No | Yes, only new TXT | Text selection and metadata |
| F. Backup before editing | Yes, one Undo | Yes, new FB2/FBD | Copy previous state, then `subtitle` |
| G. Source export | No | Yes, new FB2/FBD | Current XML in UTF-8 without applying it to Body |
| H. Selected attachment | No | Yes, new TXT | ID, MIME, bytes and sizes |
| I. Safe clipboard | No, but replaces the clipboard contents | No | Escaped HTML and source text |
| J. Preferences | Yes, one Undo | Settings storage only | `г. Москва — столица`, selection saved |

**What to check during adaptation:** Check for `HasScriptingMethod`, confirm the script context and editor view, and handle canceled dialogs, directory permissions, `false` results, and COM exceptions. Closing an Undo group does not automatically roll back changes. The attachment report uses the binary API. The copy and Source export examples use the save API. Undo leaves created files, written settings, and clipboard contents intact.

<a id="en-practical-api-batch-ui"></a>

### Batch book processing with a user interface

One complete batch script (.batch.js) demonstrates five ways of processing books. Download [batch-processing-ui.batch.js](examples/batch-processing-ui.batch.js), save it as UTF-8 in the user scripts folder, and launch it from the Scripts menu. Start with copies of your FB2 files. ShowForm collects the input mode, directories and operations. Use existing source and output folders and a separate existing archive folder if you choose to move originals.

| Scenario | How to run it | Methods and result |
| --- | --- | --- |
| Process selected books | Choose the selected-FB2 input mode and select several books in the file dialog. | SelectOpenFile, OpenDocument, ValidateDocument and SaveDocumentCopy. Each success produces a separate copy with a _DONE suffix. |
| Run several scripts over a folder | Choose folder input and select scripts. Optionally include subfolders. | ListFiles, ListScripts and RunDocumentScriptEx. Reviewed safe and conditional scripts run in catalog order, with the declared arguments. Unknown and interactive scripts are excluded. If a revision becomes incompatible or fails during execution, the book closes without saving. |
| Process books and move originals | Enable the move option and choose the archive folder. | AreSameDirectory, SaveDocumentCopy, GetFileHash and MoveFile. The original is moved after the copy passes validation. Its SHA-256 is checked before and after the move. The script attempts to restore the original if verification fails. |
| Show progress and handle cancellation | Select Cancel in the progress dialog. | BeginProgress, SetProgress, IsProgressCancelled and EndProgress. Cancellation is checked between books, before each child script and before writing. Completed copies remain. |
| Produce a final report | Let processing finish or cancel it. | WriteTextFileEx writes a TXT report to the output folder. ShowTable displays results and can save CSV or TSV. Child script results appear in the details. |

The form also offers note numbering, removal of images without references and a choice of output encoding. The edits column counts numbered sections, removed images and one edit for each child script that changed the book. Name conflicts are skipped without overwriting, including equal names from different subfolders. The script writes book changes only after the steps and validation succeed. If the copy was written before a later verification or move failed, the report identifies it. Cancellation cannot interrupt an individual API call. Recursive traversal skips reparse points.

<!-- example-source: examples/batch-processing-ui.batch.js -->

<a id="en-practical-api-form"></a>

### Processing options form

Run [processing-form.batch.js](examples/processing-form.batch.js) from the Scripts menu. Its ShowForm dialog offers an operation list, subfolder processing, encoding, output folder, integer book limit and output suffix. Select an existing folder and confirm the form. The script validates the path, numeric limits and suffix, remembers the folder and encoding through GetScriptSetting and SetScriptSetting, and displays the selected values with ShowTextReport. Canceling skips settings writes. This example exercises the form without processing any books.

<!-- example-source: examples/processing-form.batch.js -->

<a id="en-practical-api-table"></a>

### Table report

Run the ordinary [batch-results-table.js](examples/batch-results-table.js) script in an open book. ShowTable displays four sample rows with book names, edit counts and results. Click a heading to sort. Copy selected rows or save the table as CSV or TSV. The data comes from the script and the book is unchanged.

<!-- example-source: examples/batch-results-table.js -->

<a id="en-practical-api-preview"></a>

### Change preview

Run the ordinary [preview-changes.js](examples/preview-changes.js) script in an open book. ShowPreview compares two sample texts, showing two removed lines, two added lines and two unchanged lines. Copy the report or save it as TXT. The script neither reads nor applies the sample text to the book.

<!-- example-source: examples/preview-changes.js -->

<a id="en-practical-api-text"></a>

### Text report

Run the ordinary [batch-results-text.js](examples/batch-results-text.js) script in an open book. ShowTextReport displays sample results for 25 books. Search for «Книга 17», copy the text or save it as TXT. The script does not scan any folders.

<!-- example-source: examples/batch-results-text.js -->

<a id="en-practical-api-confirm"></a>

### Preview and confirm an edit

Open a saved FB2 copy titled «Черновик», then run [preview-and-apply.batch.js](examples/preview-and-apply.batch.js). The script edits the title in a detached XML DOM, displays both titles through ShowPreview, then asks for confirmation through ShowMessage. After confirmation it checks that the book is unchanged, calls ValidateXMLDocument and applies the DOM with SetXMLDocument. Declining, canceling or receiving an incomplete preview leaves the book untouched. The applied edit can be undone and is saved manually.

<!-- example-source: examples/preview-and-apply.batch.js -->

<a id="en-controller-examples"></a>
<a id="en-batch-script-examples"></a>

## Batch script examples (.batch.js)

These examples combine Scripting API methods to automate practical tasks.

Batch scripts with the `.batch.js` extension can open, process and close books in sequence, run ordinary user scripts, perform file operations and produce reports.

Copy an example into a separate `.batch.js` file, replace the sample absolute file and folder paths, and save it in the user scripts folder as UTF-8 with or without a BOM. Launch it from the Scripts menu. Start with copies of your books. These examples show dialogs and are intended to run in the editor.

<a id="en-batch-example-library"></a>

### Audit a library

The script lists FB2 files, reads metadata and statistics without opening books, and reports files it could not parse.

```javascript
function Run() {
    var api = window.external;
    try {
        var files = JSON.parse(api.ListFiles("D:\\Library", '{"filter":"*.fb2","recursive":true}')).entries;
        var rows = [];
        for (var i = 0; i < files.length; ++i) {
            try {
                var book = JSON.parse(api.InspectDocumentFile(files[i].path, '{"diagnostics":false}'));
                if (!book || book.status !== "ok") {
                    rows.push([files[i].name, "Не удалось прочитать", null]);
                } else {
                    rows.push([files[i].name, book.metadata.title, book.statistics.words]);
                }
            } catch (error) {
                rows.push([files[i].name, String(error.message || error), null]);
            }
        }
        for (var offset = 0; offset < rows.length; offset += 1000) {
            var report = JSON.parse(api.ShowTable(JSON.stringify({
                title:"Аудит", columns:["Файл", "Книга", "Слов"], rows:rows.slice(offset, offset + 1000)
            })));
            if (report.status !== "ok") return report;
        }
        if (!rows.length) return api.ShowTextReport("Аудит", "FB2 не найдены.");
    } catch (error) {
        return api.ShowMessage(String(error.message || error), "Аудит", "ok", "error");
    }
}
```

<a id="en-batch-example-attachments"></a>

### Audit attachments

The script opens one book and reports byte-identical groups and unreferenced attachments. It leaves the book open and unchanged.

```javascript
function Run() {
    var api = window.external;
    try {
        if (!api.OpenDocument("D:\\Library\\book.fb2", "abort"))
            throw new Error(api.GetLastScriptingError());
        var groups = JSON.parse(api.FindDuplicateBinaries()).groups;
        var unused = JSON.parse(api.FindUnreferencedBinaries()).issues;
        var rows = [];
        var i;
        for (i = 0; i < groups.length; ++i) rows.push(["Дубликаты", groups[i].ids.join(", ")]);
        for (i = 0; i < unused.length; ++i) rows.push(["Без ссылок", unused[i].value]);
        for (var offset = 0; offset < rows.length; offset += 1000) {
            var report = JSON.parse(api.ShowTable(JSON.stringify({
                title:"Вложения", columns:["Проверка", "ID"], rows:rows.slice(offset, offset + 1000)
            })));
            if (report.status !== "ok") return report;
        }
        if (!rows.length) return api.ShowTextReport("Вложения", "Проблемы не найдены.");
    } catch (error) {
        return api.ShowMessage(String(error.message || error), "Вложения", "ok", "error");
    }
}
```

<a id="en-batch-example-structure"></a>

### Check structure and notes

The script gathers broken links and duplicate IDs, then previews note numbering. Numbering errors appear on a separate row. The book remains open and unchanged.

```javascript
function Run() {
    var api = window.external;
    try {
        if (!api.OpenDocument("D:\\Library\\book.fb2", "abort"))
            throw new Error(api.GetLastScriptingError());
        var links = JSON.parse(api.FindBrokenLinks()).issues;
        var duplicate = JSON.parse(api.FindDuplicateIds()).issues;
        var notes = JSON.parse(api.GetNotes()).notes;
        var rows = [["Секции сносок и комментариев", notes.length]];
        try {
            var plan = JSON.parse(api.RenumberNotes('{"scope":"notes","dryRun":true}'));
            if (!plan || plan.dryRun !== true) throw new Error(api.GetLastScriptingError());
            rows.push(["Нумерация", plan.numbered]);
        } catch (error) {
            rows.push(["Нумерация", String(error.message || error)]);
        }
        var findings = links.concat(duplicate);
        for (var i = 0; i < findings.length; ++i) {
            var item = findings[i];
            rows.push([item.code, item.value + (item.line > 0 ? " @ " + item.line : "")]);
        }
        for (var offset = 0; offset < rows.length; offset += 1000) {
            var report = JSON.parse(api.ShowTable(JSON.stringify({
                title:"Структура", columns:["Проверка", "Результат"], rows:rows.slice(offset, offset + 1000)
            })));
            if (report.status !== "ok") return report;
        }
    } catch (error) {
        return api.ShowMessage(String(error.message || error), "Структура", "ok", "error");
    }
}
```

<a id="en-batch-example-replace"></a>

### Preview a bulk replacement

The script requests confirmation after checking the entire set of matches. Declining or canceling leaves the text unchanged. One Undo step reverts an applied replacement. The script leaves the edits open for review and manual saving.

```javascript
function Run() {
    var api = window.external;
    try {
        if (!api.OpenDocument("D:\\Library\\book.fb2", "abort") || !api.SetCurrentViewMode("design"))
            throw new Error(api.GetLastScriptingError());
        var options = {wholeWord:true, dryRun:true};
        var plan = JSON.parse(api.ReplaceAllText("старое", "новое", JSON.stringify(options)));
        if (!plan || plan.dryRun !== true)
            throw new Error(api.GetLastScriptingError());
        if (!plan.canApply || plan.skipped || plan.count > plan.matched)
            return api.ShowTextReport("Замена", JSON.stringify(plan.diagnostics, null, 2));
        if (!plan.matched) return api.ShowTextReport("Замена", "Совпадений нет.");
        var response = JSON.parse(api.ShowMessage("Совпадений: " + plan.replaceable,
            "Замена", "yesnocancel", "question"));
        if (response.status !== "ok" || response.button !== "yes") return response;
        options.dryRun = false;
        var result = JSON.parse(api.ReplaceAllText("старое", "новое", JSON.stringify(options)));
        if (!result || !result.canApply || result.replaced !== plan.replaceable)
            throw new Error(api.GetLastScriptingError());
        return api.ShowTextReport("Замена", "Заменено: " + result.replaced);
    } catch (error) {
        return api.ShowMessage(String(error.message || error), "Замена", "ok", "error");
    }
}
```

<a id="en-batch-example-convert"></a>

### Convert a folder

The script checks for EPUB support and converts books one at a time. It preserves the originals and existing output files. A failed conversion is recorded before the next file is processed.

```javascript
function Run() {
    var api = window.external;
    try {
        var formats = JSON.parse(api.GetExportFormats()).formats;
        if (("," + formats.join(",") + ",").indexOf(",epub,") < 0)
            throw new Error("Конвертер EPUB недоступен.");
        var source = "D:\\Library", target = "D:\\EPUB";
        if (!api.DirectoryExists(target) && !api.CreateDirectory(target))
            throw new Error(api.GetLastScriptingError());
        var files = JSON.parse(api.ListFiles(source, '{"filter":"*.fb2"}')).entries;
        var rows = [];
        for (var i = 0; i < files.length; ++i) {
            var output = api.CombinePath(target, files[i].name.replace(/\.fb2$/i, ".epub"));
            try {
                if (!api.ConvertFile(files[i].path, output, '{"epubVersion":"3","overwrite":false}'))
                    throw new Error(api.GetLastScriptingError());
                rows.push([files[i].name, output]);
            } catch (error) {
                rows.push([files[i].name, String(error.message || error)]);
            }
        }
        for (var offset = 0; offset < rows.length; offset += 1000) {
            var report = JSON.parse(api.ShowTable(JSON.stringify({
                title:"EPUB", columns:["Исходник", "Результат"], rows:rows.slice(offset, offset + 1000)
            })));
            if (report.status !== "ok") return report;
        }
        if (!rows.length) return api.ShowTextReport("EPUB", "FB2 не найдены.");
    } catch (error) {
        return api.ShowMessage(String(error.message || error), "EPUB", "ok", "error");
    }
}
```

<a id="en-batch-example-form"></a>

### Configure a report with a form

The script asks for a folder and a traversal mode, then reports how many books it found. Canceling the form skips the folder scan.

```javascript
function Run() {
    var api = window.external;
    try {
        var form = {title:"Настройки", fields:[
            {type:"group", label:"Входные данные"},
            {type:"folder", id:"input", label:"Каталог", required:true},
            {type:"checkbox", id:"recursive", label:"Включить подкаталоги", "default":false}
        ]};
        var request = JSON.parse(api.ShowForm(JSON.stringify(form)));
        if (request.status === "cancelled") return request;
        if (request.status !== "ok" || !api.DirectoryExists(request.values.input))
            throw new Error("Выберите существующий каталог.");
        var options = {filter:"*.fb2", recursive:request.values.recursive};
        var files = JSON.parse(api.ListFiles(request.values.input, JSON.stringify(options))).entries;
        return api.ShowTextReport("Итог", "Найдено книг: " + files.length);
    } catch (error) {
        return api.ShowMessage(String(error.message || error), "Итог", "ok", "error");
    }
}
```

<!-- scripting-api-uk-UA -->

<a id="reference-uk-ua"></a>

# Довідник API користувацьких скриптів

API 1.6.0 доступний через `window.external` у Microsoft JScript/MSHTML. Він містить 185 публічні імена: 25 із класичного FBE 2.7.9, 10 додаткових у типізованому COM-інтерфейсі FBE Next і 150 в розширеному диспетчері.

Перед викликом розширення перевірте `HasScriptingMethod(name)`. Аргументи передаються за позицією. Кожний приклад із `function Run()` зберігайте в окремому файлі JS.

Звичайний .js виконується в MSHTML поточної книги, а керувальний .batch.js працює в окремому контексті JScript. Методи редактора доступні через window.external.

<a id="uk-ua-batch-script-examples"></a>

## Приклади керувальних скриптів (.batch.js)

Ці приклади поєднують методи Scripting API для роботи з книгами, файлами та звітами. Керувальний скрипт (.batch.js) також може запускати звичайні користувацькі скрипти. Скопіюйте приклад, замініть абсолютні шляхи, збережіть файл у папці користувацьких скриптів у UTF-8 і запустіть його з меню «Скрипти».

<a id="uk-ua-batch-example-library"></a>

### Аудит бібліотеки

<!-- batch-example-code -->

<a id="uk-ua-batch-example-attachments"></a>

### Аудит вкладень

<!-- batch-example-code -->

<a id="uk-ua-batch-example-structure"></a>

### Перевірка структури й виносок

<!-- batch-example-code -->

<a id="uk-ua-batch-example-replace"></a>

### Масова заміна з попередньою оцінкою

<!-- batch-example-code -->

<a id="uk-ua-batch-example-convert"></a>

### Конвертація папки

<!-- batch-example-code -->

<a id="uk-ua-batch-example-form"></a>

### Форма параметрів і звіт

<!-- batch-example-code -->

<a id="uk-ua-practical-api-examples"></a>

## Практичні приклади використання API

Звичайні скрипти працюють із відкритою книгою, а керувальні скрипти автоматизують роботу з кількома книгами. Повні приклади описують запуск, очікуваний результат і обмеження.

- Пакетна обробка книг ([російською](#practical-api-batch-ui) · [англійською](#en-practical-api-batch-ui))
- Форма параметрів ([російською](#practical-api-form) · [англійською](#en-practical-api-form))
- Табличний звіт ([російською](#practical-api-table) · [англійською](#en-practical-api-table))
- Попередній перегляд ([російською](#practical-api-preview) · [англійською](#en-practical-api-preview))
- Текстовий звіт ([російською](#practical-api-text) · [англійською](#en-practical-api-text))
- Підтвердження змін ([російською](#practical-api-confirm) · [англійською](#en-practical-api-confirm))

<a id="uk-ua-fbe-286-compatibility"></a>

## Сумісність з API FBE 2.8.6

Однакові імена полегшують перенесення скриптів. Звірте аргументи, результати та режим редактора. Поведінку FBE 2.8.6 безпосередньо не перевіряли.

| Метод FBE 2.8.6 | Категорія | Реалізація у FBE Next |
| --- | --- | --- |
| [`GetXMLDocument()`](#api-getxmldocument) | Те саме ім’я з додатковою поведінкою | Окремий DOM MSXML 6 зі знімка XML. |
| [`GetXML()`](#api-getxml) | Те саме ім’я з додатковою поведінкою | Вихідний текст з уточненням кодування у декларації. ([`GetSourceText`](#api-getsourcetext)) |
| [`SetXMLDocument(doc)`](#api-setxmldocument) | Те саме ім’я з додатковою поведінкою | Перевіряє DOM і застосовує XML. Назва дії скасування необов’язкова. |
| [`SetXML(xml)`](#api-setxml) | Те саме ім’я з додатковою поведінкою | Перевіряє й застосовує XML-рядок. Назва дії скасування необов’язкова. ([`ApplySourceText`](#api-applysourcetext)) |
| [`SaveDocument()`](#api-savedocument) | Обгортка для сумісності | Зберігає поточну книгу через загальний обробник. ([`SaveCurrentDocument`](#api-savecurrentdocument)) |
| [`SaveDocumentAs(path)`](#api-savedocumentas) | Те саме ім’я з додатковою поведінкою | Зберігає за новим шляхом. Перезапис треба дозволити явно. ([`SaveCurrentDocumentAs`](#api-savecurrentdocumentas)) |
| [`SaveDocumentCopy(path)`](#api-savedocumentcopy) | Наявний метод FBE Next | Записує окрему копію. Типовий режим без перезапису. |
| [`OpenDocument(path)`](#api-opendocument) | Самостійна реалізація | Відкриває книгу з контролера `.batch.js`. Враховує незбережені зміни. |
| [`NewDocument()`](#api-newdocument) | Самостійна реалізація | Створює чистий документ без шляху з контролера `.batch.js`. |
| [`ValidateDocument()`](#api-validatedocument) | Обгортка для сумісності | Булевий результат перевірки поточної книги. ([`ValidateCurrentDocument`](#api-validatecurrentdocument)) |
| [`ValidateXMLDocument(doc)`](#api-validatexmldocument) | Самостійна реалізація | Штатна перевірка FB2 для переданого DOM. |
| [`ValidateXML(xml)`](#api-validatexml) | Самостійна реалізація | Штатна перевірка FB2 для переданого рядка. |
| [`IsDocumentModified()`](#api-isdocumentmodified) | Наявний метод FBE Next | Стан незбережених змін. |
| [`GetDocumentEncoding()`](#api-getdocumentencoding) | Самостійна реалізація | Кодування збереження або декларації в режимі «Код». |
| [`SetDocumentEncoding(encoding)`](#api-setdocumentencoding) | Самостійна реалізація | Перевіряє та встановлює кодування. |
| [`SelectFolder()`](#api-selectfolder) | Так | Вибирає наявну теку. |
| [`SelectFile()`](#api-selectfile) | Так | Вибирає один наявний файл. |
| [`SelectSaveFile()`](#api-selectsavefile) | Так | Вибирає шлях для збереження та запитує підтвердження заміни. |
| [`CloseDocument()`](#api-closedocument) | Так | Відкриває чисту книгу без назви та продовжує виконання скрипту. |

Додайте `"executionMode":"classic-286"` до Script Card керувального `.js`. Класичні команди зміни та збереження завершуються без значення, помилки дають виняток. Перевірка повертає `true` або дає виняток. Позиційні діалоги повертають шлях або порожній рядок. Рядок з об’єктом JSON у `SelectFolder` і `SelectSaveFile` використовує контракт Next.

[Докладні контракти та приклад (російською)](#fbe-286-compatibility) · [Докладні контракти та приклад (англійською)](#en-fbe-286-compatibility)

## Довідник методів

<a id="uk-ua-legacy-category:версія-api-та-середовище-скрипту"></a>

- [`GetScriptingApiVersion`](#api-getscriptingapiversion) — Повертає версію API скриптів як рядок. Поточна версія — `"1.6.0"`.
- [`HasScriptingMethod`](#api-hasscriptingmethod) — Повертає `true`, якщо редактор підтримує публічний метод із заданим ім’ям.
- [`GetScriptingCapabilities`](#api-getscriptingcapabilities) — Повертає JSON із полями `schemaVersion`, `apiVersion` та прапорцями можливостей.
- [`GetCurrentScriptPath`](#api-getcurrentscriptpath) — Повертає абсолютний шлях поточного скрипту або порожній рядок поза контекстом виконання.
- [`GetCurrentScriptDirectory`](#api-getcurrentscriptdirectory) — Повертає шлях до каталогу скрипту з кінцевим роздільником або порожній рядок поза контекстом виконання.
- [`GetCurrentScriptName`](#api-getcurrentscriptname) — Повертає ім’я файла поточного скрипту або порожній рядок поза контекстом виконання.
- [`GetCurrentScriptId`](#api-getcurrentscriptid) — Повертає UID зареєстрованого скрипту або порожній рядок, якщо UID недоступний.
- [`GetScriptsRootDirectory`](#api-getscriptsrootdirectory) — Повертає абсолютний шлях до кореневого каталогу скриптів.
- [`GetInterfaceLanguage`](#api-getinterfacelanguage) — Повертає код мови інтерфейсу, наприклад `en-US`.
- [`GetCurrentViewMode`](#api-getcurrentviewmode) — Повертає `design`, `description` або `source`. Без відкритої книги повертає порожній рядок `""`. Стан книги перевіряйте через `IsDocumentOpen()`.
- [`IsDocumentModified`](#api-isdocumentmodified) — Повертає `true`, якщо відкрита книга має незбережені зміни.

Дивіться також · [`SaveDocument()`](#api-savedocument), [`GetDocumentInfo()`](#api-getdocumentinfo).


<a id="uk-ua-legacy-category:шляхи-документа-та-середовище"></a>

- [`GetDocumentFilePath`](#api-getdocumentfilepath) — Повертає нормалізований шлях поточного файла або порожній рядок, якщо шлях недоступний.
- [`GetDocumentFileName`](#api-getdocumentfilename) — Повертає ім’я поточного файла або порожній рядок, якщо книга не має шляху.
- [`GetDocumentDirectory`](#api-getdocumentdirectory) — Повертає каталог поточного файла без кінцевого роздільника, крім кореня диска. Якщо шлях недоступний, повертає порожній рядок.
- [`GetStylePath`](#api-getstylepath) — Повертає абсолютний шлях до каталогу програми.
- [`GetProgramVersion`](#api-getprogramversion) — Повертає версію редактора як рядок. Версію API повертає `GetScriptingApiVersion()`.
- [`GetUUID`](#api-getuuid) — Створює UUID і повертає його як рядок великими літерами без фігурних дужок.
- [`GetNBSP`](#api-getnbsp) — Повертає нерозривний пробіл U+00A0 незалежно від його відображення.
- [`IsFastMode`](#api-isfastmode) — Повертає, чи є редактор у швидкому режимі.
- [`GetViewWidth`](#api-getviewwidth) — Повертає налаштовану ширину подання в пікселях.
- [`GetViewHeight`](#api-getviewheight) — Повертає налаштовану висоту подання в пікселях.

<a id="uk-ua-legacy-category:редагування-dom-скасування-дій-і-вихідний-xml"></a>

- [`BeginUndoUnit`](#api-beginundounit) — Відкриває іменовану групу в історії скасування змін візуального DOM документа MSHTML. Група не охоплює зміни в редакторі Scintilla в поданні «Код».
- [`EndUndoUnit`](#api-endundounit) — Закриває групу в історії візуального DOM того самого документа MSHTML. Зазвичай викликається в блоці `finally`. На історію Scintilla не впливає.
- [`inflateBlock`](#api-inflateblock) — Зчитує або задає логічну властивість абзацу MSHTML. У Microsoft JScript можна застосувати `window.external.inflateBlock(element) = true`.
- [`InflateParagraphs`](#api-inflateparagraphs) — Робить порожні абзаци в заданому елементі MSHTML видимими.
- [`SetStyleEx`](#api-setstyleex) — Задає CSS-клас елемента MSHTML.
- [`BeginDocumentUpdate`](#api-begindocumentupdate) — Відкриває групу змін і повертає її токен. Приймає назву дії та параметри `{}` або `{"suspendRedraw":true}`. У разі винятку виконані правки зберігаються.
- [`EndDocumentUpdate`](#api-enddocumentupdate) — Закриває останню відкриту групу за токеном із `BeginDocumentUpdate` і повертає `true` після успіху.
- [`GetSourceText`](#api-getsourcetext) — Повертає повний XML FB2/FBD у вигляді рядка.

Дивіться також · [`GetXML()`](#api-getxml), [`GetXMLDocument()`](#api-getxmldocument), [`ApplySourceText()`](#api-applysourcetext), [`SerializeCurrentDocument()`](#api-serializecurrentdocument).

- [`ValidateSourceText`](#api-validatesourcetext) — Перевіряє рядок XML FB2/FBD валідатором відкритої книги. Докладні відомості повертає `GetLastSourceDiagnostic()`.

Дивіться також · [`ValidateXML()`](#api-validatexml), [`ValidateCurrentDocument()`](#api-validatecurrentdocument), [`SetXML()`](#api-setxml).

- [`GetLastSourceDiagnostic`](#api-getlastsourcediagnostic) — Повертає JSON із полями `valid`, `message`, `line` та `column` для останньої операції з XML.
- [`ApplySourceText`](#api-applysourcetext) — Застосовує XML із заданою назвою дії та повертає `true` після успіху. Перед викликом закрийте групу `BeginDocumentUpdate`.

Дивіться також · [`SetXML()`](#api-setxml), [`SetXMLDocument()`](#api-setxmldocument), [`GetSourceText()`](#api-getsourcetext), [`ValidateSourceText()`](#api-validatesourcetext).

- [`ValidateCurrentDocument`](#api-validatecurrentdocument) — Перевіряє відкриту книгу та повертає JSON із полями `status`, `valid`, `diagnosticsComplete`, `errors` і `warnings`. Зазвичай достатньо передати `{}`.

Дивіться також · [`ValidateDocument()`](#api-validatedocument), [`ValidateXML()`](#api-validatexml), [`ValidateXMLDocument()`](#api-validatexmldocument).


<a id="uk-ua-legacy-category:збереження-й-серіалізація"></a>

«Зберегти» та «Зберегти як» оновлюють шлях або точку збереження лише після успіху й відхиляють незастосовані зміни в коді. Копії та серіалізація читають актуальний код без зміни документа, історії скасування, виділення чи кодування. Потрібні відкритий документ і активний скрипт. Закрийте відкриті групи скасування перед викликом.

- [`SaveCurrentDocument`](#api-savecurrentdocument) — Повертає `true` після збереження книги, яка вже має ім’я файла. Для нової книги скористайтеся «Зберегти як». Зміни файла ззовні спричиняють `document-modified-externally`. Запис у ZIP підтримується, зворотний запис у RAR — ні.

Дивіться також · [`SaveDocument()`](#api-savedocument), [`SaveCurrentDocumentAs()`](#api-savecurrentdocumentas), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveCurrentDocumentAs`](#api-savecurrentdocumentas) — Передайте абсолютний шлях до `.fb2` або `.fbd` і логічний параметр `overwrite`. Повертає `true` після запису та зміни поточного шляху. За `overwrite:false` наявний файл залишається без змін.

Дивіться також · [`SaveDocumentAs()`](#api-savedocumentas), [`SaveCurrentDocument()`](#api-savecurrentdocument), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveDocumentCopy`](#api-savedocumentcopy) — Передайте абсолютний шлях до `.fb2` або `.fbd` і логічний параметр `overwrite`. Повертає `true` після запису окремої копії. Поточний файл, його псевдонім і контейнер архіву не можуть бути ціллю.

Дивіться також · [`SaveDocument()`](#api-savedocument), [`SaveDocumentAs()`](#api-savedocumentas), [`SaveSerializedDocumentCopy()`](#api-saveserializeddocumentcopy).

- [`SerializeCurrentDocument`](#api-serializecurrentdocument) — Повертає повний XML FB2/FBD як рядок JScript у UTF-16. Некоректний вихідний XML або перевищення ліміту спричиняє помилку COM.

Дивіться також · [`GetXML()`](#api-getxml), [`GetSourceText()`](#api-getsourcetext), [`SaveSerializedDocumentCopy()`](#api-saveserializeddocumentcopy).

- [`SaveSerializedDocumentCopy`](#api-saveserializeddocumentcopy) — Передайте абсолютний шлях і рядок із JSON-об’єктом. Ключі `format` і `encoding` задають формат та кодування, а логічний `overwrite` дозволяє заміну. Типові значення — `current`, `current` і `false`. Формат має відповідати розширенню. Після запису копії результат — `true`. `format`: `current`, `fb2`, `fbd`. `encoding`: `current`, `utf-8`.

<a id="uk-ua-legacy-category:виділення-та-закладки"></a>

- [`CreateSelectionBookmark`](#api-createselectionbookmark) — Створює закладку поточного виділення і повертає токен, чинний у цьому запуску скрипту.
- [`RestoreSelectionBookmark`](#api-restoreselectionbookmark) — Відновлює виділення за токеном і повертає `true` після успіху.
- [`ReleaseSelectionBookmark`](#api-releaseselectionbookmark) — Видаляє закладку за токеном. Повертає `false`, якщо токен невідомий або закладку вже видалено.
- [`GetSelectionText`](#api-getselectiontext) — Повертає виділений текст або порожній рядок.
- [`GetSelectionHtml`](#api-getselectionhtml) — Повертає HTML виділення. У поданні «Код» повертає екранований текст.
- [`GetSelectionInfo`](#api-getselectioninfo) — Повертає JSON з `schemaVersion`, `view`, `type`, `textLength` і `controlCount`.

<a id="uk-ua-legacy-category:діалоги-й-введення-даних"></a>

Файлові діалоги приймають об’єкт параметрів як рядок JSON. Підтримувані поля залежать від діалогу: `title`, `initialDirectory`, `initialFileName`, `defaultExtension`, `multiSelect` і до 32 фільтрів із `name` та `pattern`. Статуси: `ok`, `cancelled`, `error` (з `code`, `hresult` і `message`). Метод лише вибирає шлях.

- [`MsgBox`](#api-msgbox) — Показує стандартне вікно повідомлення.
- [`AskYesNo`](#api-askyesno) — Показує запитання та повертає `true`, якщо вибрано «Так».
- [`InputBox`](#api-inputbox) — Показує діалог введення з підказкою, заголовком і початковим значенням. Повертає введений текст або порожній рядок. Код відповіді повертає `GetModalResult()`.
- [`GetModalResult`](#api-getmodalresult) — Повертає числовий результат класичного діалогу введення: зазвичай `6` під час підтвердження та `2` під час скасування.
- [`SelectOpenFile`](#api-selectopenfile) — Приймає рядок із параметрами JSON і повертає `path` для одного наявного файла або `paths` за `multiSelect:true`.
- [`SelectSaveFile`](#api-selectsavefile) — Приймає рядок із параметрами JSON і повертає шлях `path`. Windows запитує підтвердження заміни наявного файла. Метод не записує даних і не підтримує множинний вибір.
- [`SelectFolder`](#api-selectfolder) — Приймає рядок із параметрами JSON без фільтрів файлів. Повертає `path` або `paths` для наявних тек.
- [`SelectFile`](#api-selectfile) — Вибирає один наявний файл.
- [`SelectFiles`](#api-selectfiles) — Вибирає кілька файлів. `new VBArray(value).toArray()`.
- [`InputBoxEx`](#api-inputboxex) — Приймає JSON із необов’язковими рядками `title`, `prompt` і `value`. Повертає `accepted` і `value` або відомості про помилку. Значення `GetModalResult()` залишається попереднім.
- [`ShowMessage`](#api-showmessage) — Показує повідомлення із заданим заголовком, набором кнопок та піктограмою. Повертає JSON із полями `status` і `button`.
- [`SelectFromList`](#api-selectfromlist) — Показує список із можливістю вибору одного елемента. Повертає JSON із `selectedId` після підтвердження.
- [`SelectMultipleFromList`](#api-selectmultiplefromlist) — Показує список із можливістю вибрати кілька елементів. Повертає JSON із масивом `selectedIds`, який може бути порожнім.
- [`ChooseColor`](#api-choosecolor) — Відкриває вибір кольору з указаним початковим значенням. Повертає JSON із кольором у форматі `#RRGGBB` або зі статусом скасування чи помилки.

<a id="uk-ua-legacy-category:буфер-обміну"></a>

- [`GetClipboardText`](#api-getclipboardtext) — Повертає текст Unicode з буфера обміну або порожній рядок, якщо тексту немає.
- [`SetClipboardText`](#api-setclipboardtext) — Записує текст Unicode до буфера обміну. Повертає `true` після успіху. Помилка передається через COM.
- [`GetClipboardHtml`](#api-getclipboardhtml) — Повертає очищений HTML-фрагмент із буфера обміну або порожній рядок.
- [`SetClipboardHtml`](#api-setclipboardhtml) — Очищає HTML-фрагмент і записує його до буфера обміну разом із текстовим поданням. Повертає `true` після успіху.

<a id="uk-ua-legacy-category:метадані-книги-та-жанри"></a>

- [`GenrePopup`](#api-genrepopup) — Відкриває меню жанрів за заданими координатами екрана і повертає ID вибраного жанру або `null`.
- [`GetExtendedStyle`](#api-getextendedstyle) — Повертає ознаку показу елемента опису за його ID.
- [`DescShowElement`](#api-descshowelement) — Змінює налаштування видимості елемента опису за його ID.
- [`DescShowMenu`](#api-descshowmenu) — Відкриває меню елементів опису за заданими координатами екрана і повертає ID вибраного елемента.

<a id="uk-ua-legacy-category:рядок-стану-перебіг-і-скасування"></a>

- [`SetStatusBarText`](#api-setstatusbartext) — Задає повідомлення в рядку стану.
- [`BeginProgress`](#api-beginprogress) — Відкриває вікно перебігу операції із заданим заголовком і максимальним значенням. Повертає токен.
- [`SetProgress`](#api-setprogress) — Оновлює значення та повідомлення у вікні за токеном. Повертає `true` після успіху.
- [`IsProgressCancelled`](#api-isprogresscancelled) — Перевіряє за токеном, чи користувач скасував операцію.
- [`EndProgress`](#api-endprogress) — Закриває вікно перебігу операції за токеном і повертає `true`.
- [`PushStatusBarText`](#api-pushstatusbartext) — Додає повідомлення до стека рядка стану та повертає токен для його зняття.
- [`PopStatusBarText`](#api-popstatusbartext) — Знімає верхнє повідомлення за його токеном. Хибний або застарілий токен спричиняє помилку COM.
- [`ClearStatusBarText`](#api-clearstatusbartext) — Очищає стек повідомлень поточного скрипту та повертає `true`.

<a id="uk-ua-legacy-category:вкладення-текстові-файли-та-шляхи"></a>

Текстові файли підтримують `utf-8`, `utf-8-bom`, `utf-16le` і `windows-1251`. Ліміт файла — 8 МіБ. Відносні шляхи обчислюються від робочої теки редактора. Для теки скрипту використовуйте `GetCurrentScriptDirectory()`.

- [`GetBinarySize`](#api-getbinarysize) — Повертає розмір двійкових даних у байтах, наприклад для значення `base64data` вкладення.
- [`SaveBinary`](#api-savebinary) — Записує передані двійкові дані у файл. За `prompt:true` відкриває діалог збереження. Повертає `true` після повного запису.
- [`GetImageDimsByPath`](#api-getimagedimsbypath) — Повертає розміри зображення на диску у вигляді `640x480` або порожній рядок у разі помилки.
- [`GetImageDimsByData`](#api-getimagedimsbydata) — Повертає розміри зображення з переданого SAFEARRAY у вигляді `640x480` або порожній рядок у разі помилки.
- [`GetBinaryInfo`](#api-getbinaryinfo) — Повертає JSON із полями `schemaVersion`, `id`, `mimeType`, розміром `size` у байтах, `width`, `height` і `referenceCount`.
- [`GenerateUniqueBinaryId`](#api-generateuniquebinaryid) — Нормалізує бажане ім’я та повертає вільний ID вкладення. У разі збігу додає суфікс, наприклад `_0`.
- [`AddBinaryFromFile`](#api-addbinaryfromfile) — Додає вкладення з файла з бажаним ID і необов’язковим типом MIME. Повертає фактичний ID. Зміну можна скасувати однією дією.
- [`ReplaceBinaryFromFile`](#api-replacebinaryfromfile) — Замінює дані вкладення за ID вмістом файла. Тип MIME необов’язковий. Після успіху повертає `true`.
- [`RemoveBinary`](#api-removebinary) — Видаляє вкладення за ID. За замовчуванням `removeReferences:false`. Невідомий ID або посилання, які неможливо безпечно видалити, спричиняють помилку COM.
- [`SaveAllBinaries`](#api-saveallbinaries) — Записує вкладення до заданого каталогу з урахуванням політики перезапису. JSON містить лічильники `saved`, `skipped`, `errors` та результат для кожного вкладення.
- [`ReadTextFile`](#api-readtextfile) — Читає текстовий файл. Якщо кодування не вказано, визначає його за BOM, а без BOM використовує UTF-8.
- [`WriteTextFile`](#api-writetextfile) — Записує текст у заданому кодуванні або в UTF-8 за замовчуванням. Наявний файл замінюється. Батьківський каталог має існувати.
- [`WriteTextFileEx`](#api-writetextfileex) — Передайте шлях, текст, логічний `overwrite` і, за потреби, кодування. Метод повертає `true` після запису. За `overwrite:false` наявний або створений паралельно файл спричиняє помилку COM.
- [`FileExists`](#api-fileexists) — Перевіряє, чи існує доступний файл за заданим шляхом.
- [`DirectoryExists`](#api-directoryexists) — Перевіряє, чи існує доступний каталог за заданим шляхом.
- [`CreateDirectory`](#api-createdirectory) — Створює відсутні каталоги. Повертає `true`, якщо цільовий каталог існує або його створено.
- [`CombinePath`](#api-combinepath) — Поєднує каталог з іменем файла або відносним шляхом і повертає абсолютний шлях.
- [`GetFileName`](#api-getfilename) — Повертає останній компонент шляху.
- [`GetDirectoryName`](#api-getdirectoryname) — Повертає частину шляху до каталогу або порожній рядок.
- [`GetExtension`](#api-getextension) — Повертає розширення з крапкою або порожній рядок, якщо розширення немає.
- [`GetTempDirectory`](#api-gettempdirectory) — Повертає шлях до тимчасового каталогу Windows із кінцевим роздільником.
- [`GetTempFileName`](#api-gettempfilename) — Створює унікальний тимчасовий файл і повертає абсолютний шлях. Префікс і розширення необов’язкові. Скрипт сам видаляє файл.

<a id="uk-ua-legacy-category:налаштування-скрипту"></a>

- [`GetScriptSetting`](#api-getscriptsetting) — Повертає збережене значення за рядковим ключем або передане типове значення.
- [`SetScriptSetting`](#api-setscriptsetting) — Атомарно записує значення підтримуваного типу за рядковим ключем. Повертає `true` після успіху.
- [`RemoveScriptSetting`](#api-removescriptsetting) — Видаляє налаштування за рядковим ключем. Відсутній ключ також вважається успіхом.
- [`ClearScriptSettings`](#api-clearscriptsettings) — Видаляє налаштування поточного скрипту і повертає ознаку успіху.

<a id="uk-ua-legacy-category:діагностика-журнал-і-локалізація"></a>

- [`IsDiagnosticTraceEnabled`](#api-isdiagnostictraceenabled) — Перевіряє, чи ввімкнено діагностичне трасування.
- [`TraceScript`](#api-tracescript) — Записує код і повідомлення, якщо діагностичне трасування ввімкнено.
- [`GetLocalizedString`](#api-getlocalizedstring) — Повертає локалізований рядок за ключем.
- [`LogMessage`](#api-logmessage) — Записує повідомлення із заданим рівнем. Повертає `false`, якщо журналювання вимкнено або вичерпано ліміт.
- [`GetLastScriptingError`](#api-getlastscriptingerror) — Повертає JSON із полями `schemaVersion` і `hasError`, а за наявності помилки — також `method`, `hresult`, `code` та `message`.
- [`ClearLastScriptingError`](#api-clearlastscriptingerror) — Очищає останню помилку API поточного скрипту та повертає `true`.

<a id="uk-ua-legacy-category:api-160--автоматизація-документів"></a>

- [`OpenDocument`](#api-opendocument) — Синхронно відкриває книгу FB2 або FBD.

Дивіться також · [`NewDocument()`](#api-newdocument), [`CloseCurrentDocument()`](#api-closecurrentdocument), [`RunDocumentScript()`](#api-rundocumentscript), [`RunDocumentScriptEx()`](#api-rundocumentscriptex).

- [`CloseCurrentDocument`](#api-closecurrentdocument) — Закриває поточну книгу.
- [`CloseDocument`](#api-closedocument) — Відкриває чисту книгу без назви та продовжує виконання скрипту.
- [`NewDocument`](#api-newdocument) — Створює чистий документ за початковим шаблоном FB2.

Дивіться також · [`OpenDocument()`](#api-opendocument), [`CloseCurrentDocument()`](#api-closecurrentdocument), [`ExitApplication()`](#api-exitapplication).

- [`IsDocumentOpen`](#api-isdocumentopen) — Перевіряє, чи відкрито книгу.
- [`ExitApplication`](#api-exitapplication) — Планує штатне завершення роботи редактора.
- [`GetXML`](#api-getxml) — Повертає повний поточний XML.

Дивіться також · [`GetXMLDocument()`](#api-getxmldocument), [`GetSourceText()`](#api-getsourcetext), [`SerializeCurrentDocument()`](#api-serializecurrentdocument), [`SetXML()`](#api-setxml).

- [`GetXMLDocument`](#api-getxmldocument) — Повертає незалежний XML DOM MSXML 6.

Дивіться також · [`GetXML()`](#api-getxml), [`SetXMLDocument()`](#api-setxmldocument), [`ValidateXMLDocument()`](#api-validatexmldocument), [`GetSourceText()`](#api-getsourcetext).

- [`SetXML`](#api-setxml) — Застосовує XML-рядок до поточної книги.

Дивіться також · [`SetXMLDocument()`](#api-setxmldocument), [`ApplySourceText()`](#api-applysourcetext), [`ValidateXML()`](#api-validatexml), [`GetXML()`](#api-getxml).

- [`SetXMLDocument`](#api-setxmldocument) — Застосовує XML DOM до поточної книги.

Дивіться також · [`GetXMLDocument()`](#api-getxmldocument), [`SetXML()`](#api-setxml), [`ApplySourceText()`](#api-applysourcetext), [`ValidateXMLDocument()`](#api-validatexmldocument).

- [`ValidateXML`](#api-validatexml) — Перевіряє XML-рядок за правилами FB2.

Дивіться також · [`ValidateXMLDocument()`](#api-validatexmldocument), [`ValidateDocument()`](#api-validatedocument), [`ValidateSourceText()`](#api-validatesourcetext), [`SetXML()`](#api-setxml).

- [`ValidateXMLDocument`](#api-validatexmldocument) — Перевіряє XML DOM за правилами FB2.

Дивіться також · [`ValidateXML()`](#api-validatexml), [`ValidateDocument()`](#api-validatedocument), [`GetXMLDocument()`](#api-getxmldocument), [`SetXMLDocument()`](#api-setxmldocument).

- [`ValidateDocument`](#api-validatedocument) — Перевіряє поточну книгу.

Дивіться також · [`ValidateCurrentDocument()`](#api-validatecurrentdocument), [`ValidateXML()`](#api-validatexml), [`ValidateXMLDocument()`](#api-validatexmldocument), [`GetLastSourceDiagnostic()`](#api-getlastsourcediagnostic).

- [`SaveDocument`](#api-savedocument) — Зберігає поточну книгу.

Дивіться також · [`SaveCurrentDocument()`](#api-savecurrentdocument), [`SaveDocumentAs()`](#api-savedocumentas), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveDocumentAs`](#api-savedocumentas) — Зберігає книгу за новим шляхом.

Дивіться також · [`SaveCurrentDocumentAs()`](#api-savecurrentdocumentas), [`SaveDocument()`](#api-savedocument), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`GetDocumentEncoding`](#api-getdocumentencoding) — Повертає кодування збереження.

Дивіться також · [`SetDocumentEncoding()`](#api-setdocumentencoding), [`GetXML()`](#api-getxml).

- [`SetDocumentEncoding`](#api-setdocumentencoding) — Установлює кодування збереження.

Дивіться також · [`GetDocumentEncoding()`](#api-getdocumentencoding), [`SetXML()`](#api-setxml).

- [`RunDocumentScript`](#api-rundocumentscript) — Запускає звичайний скрипт для поточної книги.
- [`ListFiles`](#api-listfiles) — Повертає список файлів.
- [`ListDirectories`](#api-listdirectories) — Повертає список каталогів.
- [`CopyFile`](#api-copyfile) — Копіює файл.
- [`MoveFile`](#api-movefile) — Переміщує або перейменовує файл.
- [`GetFileInfo`](#api-getfileinfo) — Читає відомості про файл.
- [`GetFileHash`](#api-getfilehash) — Обчислює контрольну суму вмісту файлу.
- [`AreSameFile`](#api-aresamefile) — Перевіряє, чи два шляхи вказують на той самий файл.
- [`AreSameDirectory`](#api-aresamedirectory) — Перевіряє, чи два шляхи вказують на той самий каталог.
- [`ListScripts`](#api-listscripts) — Повертає список зареєстрованих сценаріїв і відомості про пакетну сумісність.
- [`GetScriptInfo`](#api-getscriptinfo) — Читає відомості про сценарій і перевірену ревізію для пакетного запуску.
- [`SetCurrentViewMode`](#api-setcurrentviewmode) — Змінює режим відображення редактора.
- [`GetDocumentInfo`](#api-getdocumentinfo) — Читає стан поточної книги.
- [`GetDocumentLocation`](#api-getdocumentlocation) — Читає розташування поточної книги.
- [`CanUndo`](#api-canundo) — Перевіряє, чи можна скасувати дію.
- [`CanRedo`](#api-canredo) — Перевіряє, чи можна повторити скасовану дію.
- [`Undo`](#api-undo) — Скасовує дію в редакторі.
- [`Redo`](#api-redo) — Повторює скасовану дію в редакторі.
- [`RunDocumentScriptEx`](#api-rundocumentscriptex) — Запускає скрипт книги з аргументами й перевіряє умови запуску без діалогів. З параметром `collectMessages:true` рядки `MsgBox` повертаються в масиві `messages`, а інші діалоги залишаються доступними. Несумісний з `interactive:false`.
- [`IsBatchMode`](#api-isbatchmode) — Перевіряє, чи скрипт виконується в контексті пакетної обробки.
- [`GetScriptArguments`](#api-getscriptarguments) — Читає аргументи поточного запуску.
- [`SetScriptResult`](#api-setscriptresult) — Передає результат скрипту, який викликав `RunDocumentScriptEx`.
- [`GetDocumentStatistics`](#api-getdocumentstatistics) — Підраховує слова, символи, абзаци, глави, розділи, зображення, примітки, коментарі, посилання та вкладення.
- [`GetBookMetadata`](#api-getbookmetadata) — Читає метадані книги, зокрема вкладені серії та XML анотації.
- [`InspectDocumentFile`](#api-inspectdocumentfile) — Аналізує файл FB2 або FBD без відкриття в редакторі.
- [`GetDocumentOutline`](#api-getdocumentoutline) — Повертає розділи в порядку появи в документі.
- [`GetDocumentLinks`](#api-getdocumentlinks) — Повертає посилання й адреси зображень.
- [`FindBrokenLinks`](#api-findbrokenlinks) — Знаходить пошкоджені посилання.
- [`FindDuplicateIds`](#api-findduplicateids) — Знаходить повторювані ідентифікатори.
- [`FindUnreferencedBinaries`](#api-findunreferencedbinaries) — Знаходить вкладення без внутрішніх посилань.
- [`GetNotes`](#api-getnotes) — Повертає примітки й коментарі, кількість посилань і дані про помилки.
- [`ListBinaries`](#api-listbinaries) — Повертає список двійкових вкладень.
- [`GetBinaryReferences`](#api-getbinaryreferences) — Знаходить місця використання вкладення.
- [`GetBinaryHash`](#api-getbinaryhash) — Обчислює SHA-256 вкладення.
- [`FindDuplicateBinaries`](#api-findduplicatebinaries) — Групує вкладення з однаковим двійковим вмістом.
- [`GetCoverImage`](#api-getcoverimage) — Повертає всі зображення, призначені обкладинками.
- [`FindText`](#api-findtext) — Виділяє найближчий збіг.
- [`FindAllText`](#api-findalltext) — Повертає текст знайдених збігів.
- [`ReplaceText`](#api-replacetext) — Замінює найближчий збіг або попередньо перевіряє заміну.
- [`ReplaceAllText`](#api-replacealltext) — Замінює збіги в заданій області або оцінює допустимість усієї операції.
- [`CountMatches`](#api-countmatches) — Підраховує збіги.
- [`GoToElement`](#api-gotoelement) — Переходить до елемента FB2 за ідентифікатором.
- [`GoToSourcePosition`](#api-gotosourceposition) — Переміщує курсор до заданої позиції в XML.
- [`SelectElement`](#api-selectelement) — Виділяє текст елемента DOM.
- [`SetBookMetadata`](#api-setbookmetadata) — Оновлює задані метадані зі збереженням вкладених серій і XML анотації.
- [`RenameElementId`](#api-renameelementid) — Змінює унікальний ідентифікатор та оновлює внутрішні посилання.
- [`GenerateUniqueElementId`](#api-generateuniqueelementid) — Добирає невикористаний ідентифікатор XML.
- [`RenumberNotes`](#api-renumbernotes) — Перенумеровує числові позначки приміток або коментарів.
- [`GetImportFormats`](#api-getimportformats) — Показує доступні формати імпорту.
- [`GetExportFormats`](#api-getexportformats) — Показує доступні формати експорту.
- [`ImportDocument`](#api-importdocument) — Імпортує книгу в редактор.
- [`ExportDocument`](#api-exportdocument) — Експортує знімок поточної книги.
- [`ConvertFile`](#api-convertfile) — Перетворює файл без відкриття в редакторі.
- [`NormalizeDocumentStructure`](#api-normalizedocumentstructure) — Знаходить або видаляє порожні розділи.
- [`MergeSections`](#api-mergesections) — Об’єднує сусідні розділи зі спільним батьківським елементом. У поданні «Код» передавайте лише ідентифікатори розділів як рядки. Елементи MSHTML з ідентифікатором приймаються в поданнях «Тіло» та «Опис».
- [`RenameBinary`](#api-renamebinary) — Перейменовує вкладення та оновлює посилання на нього.
- [`SetCoverImage`](#api-setcoverimage) — Призначає зображення обкладинкою.
- [`RemoveCoverImage`](#api-removecoverimage) — Скасовує призначення зображень обкладинками.
- [`ShowForm`](#api-showform) — Показує форму та повертає введені значення.
- [`ShowTable`](#api-showtable) — Показує табличний звіт із сортуванням.
- [`ShowTextReport`](#api-showtextreport) — Показує текстовий звіт із пошуком.
- [`ShowPreview`](#api-showpreview) — Порівнює тексти рядок за рядком, показує статистику змін і дає змогу згортати незмінені рядки.

<!-- scripting-api-de-DE -->

<a id="reference-de-de"></a>

# API-Referenz für Benutzerskripte

API 1.6.0 ist über `window.external` in Microsoft JScript/MSHTML verfügbar. Es gibt 185 öffentliche Namen: 25 aus dem klassischen FBE 2.7.9, 10 zusätzliche im typisierten COM-Interface von FBE Next und 150 im erweiterten Dispatcher.

Prüfen Sie vor einem Erweiterungsaufruf `HasScriptingMethod(name)`. Die Argumente werden nach Position übergeben. Jedes Beispiel mit `function Run()` gehört in eine eigene JS-Datei.

Ein gewöhnliches .js läuft im MSHTML des geöffneten Buches. Ein .batch.js läuft in einem eigenen JScript-Kontext. Beide greifen über window.external auf die Editor-API zu.

<a id="de-de-batch-script-examples"></a>

## Beispiele für Stapelskripte (.batch.js)

Die Beispiele kombinieren Methoden der Scripting API zur Verarbeitung von Büchern und Dateien sowie zum Erstellen von Berichten. Ein Stapelskript (.batch.js) kann auch gewöhnliche Benutzerskripte ausführen. Kopieren Sie ein Beispiel, passen Sie die absoluten Pfade an, speichern Sie die Datei im Benutzerskriptordner als UTF-8 und starten Sie sie über das Menü „Skripte“.

<a id="de-de-batch-example-library"></a>

### Bibliothek prüfen

<!-- batch-example-code -->

<a id="de-de-batch-example-attachments"></a>

### Anhänge prüfen

<!-- batch-example-code -->

<a id="de-de-batch-example-structure"></a>

### Struktur und Fußnoten prüfen

<!-- batch-example-code -->

<a id="de-de-batch-example-replace"></a>

### Mehrfachersetzung mit Vorabprüfung

<!-- batch-example-code -->

<a id="de-de-batch-example-convert"></a>

### Ordner konvertieren

<!-- batch-example-code -->

<a id="de-de-batch-example-form"></a>

### Parameterformular und Bericht

<!-- batch-example-code -->

<a id="de-de-practical-api-examples"></a>

## Praxisbeispiele zur API

Gewöhnliche Skripte arbeiten mit dem geöffneten Buch. Stapelskripte verarbeiten mehrere Bücher. Die ausführlichen Beispiele erklären den Start, das erwartete Ergebnis und die Grenzen.

- Stapelverarbeitung von Büchern ([Russisch](#practical-api-batch-ui) · [Englisch](#en-practical-api-batch-ui))
- Parameterformular ([Russisch](#practical-api-form) · [Englisch](#en-practical-api-form))
- Tabellenbericht ([Russisch](#practical-api-table) · [Englisch](#en-practical-api-table))
- Änderungsvorschau ([Russisch](#practical-api-preview) · [Englisch](#en-practical-api-preview))
- Textbericht ([Russisch](#practical-api-text) · [Englisch](#en-practical-api-text))
- Änderung bestätigen ([Russisch](#practical-api-confirm) · [Englisch](#en-practical-api-confirm))

<a id="de-de-fbe-286-compatibility"></a>

## Kompatibilität mit der API von FBE 2.8.6

Gleiche Namen erleichtern die Portierung. Prüfen Sie Argumente, Rückgabewert und Editormodus. Das Verhalten von FBE 2.8.6 wurde nicht direkt geprüft.

| Methode in FBE 2.8.6 | Kategorie | Implementierung in FBE Next |
| --- | --- | --- |
| [`GetXMLDocument()`](#api-getxmldocument) | Gleicher Name mit zusätzlichem Verhalten | Eigenständiges MSXML-6-DOM aus einem XML-Snapshot. |
| [`GetXML()`](#api-getxml) | Gleicher Name mit zusätzlichem Verhalten | Quelltext mit angepasster Kodierungsdeklaration. ([`GetSourceText`](#api-getsourcetext)) |
| [`SetXMLDocument(doc)`](#api-setxmldocument) | Gleicher Name mit zusätzlichem Verhalten | Prüft das DOM und übernimmt das XML. Optionaler Name für Rückgängig. |
| [`SetXML(xml)`](#api-setxml) | Gleicher Name mit zusätzlichem Verhalten | Prüft und übernimmt den XML-Text. Optionaler Name für Rückgängig. ([`ApplySourceText`](#api-applysourcetext)) |
| [`SaveDocument()`](#api-savedocument) | Kompatibilitäts-Wrapper | Speichert das aktuelle Buch über die gemeinsame Speicherfunktion. ([`SaveCurrentDocument`](#api-savecurrentdocument)) |
| [`SaveDocumentAs(path)`](#api-savedocumentas) | Gleicher Name mit zusätzlichem Verhalten | Speichert unter einem neuen Pfad. Überschreiben erfordert Erlaubnis. ([`SaveCurrentDocumentAs`](#api-savecurrentdocumentas)) |
| [`SaveDocumentCopy(path)`](#api-savedocumentcopy) | Bestehende Methode in FBE Next | Schreibt eine unabhängige Kopie. Standardmäßig ohne Überschreiben. |
| [`OpenDocument(path)`](#api-opendocument) | Eigenständige Implementierung | Öffnet ein Buch aus einem `.batch.js`-Controller und berücksichtigt ungespeicherte Änderungen. |
| [`NewDocument()`](#api-newdocument) | Eigenständige Implementierung | Erstellt ein sauberes Dokument ohne Pfad aus einem `.batch.js`-Controller. |
| [`ValidateDocument()`](#api-validatedocument) | Kompatibilitäts-Wrapper | Prüft das aktuelle Buch und gibt einen booleschen Wert zurück. ([`ValidateCurrentDocument`](#api-validatecurrentdocument)) |
| [`ValidateXMLDocument(doc)`](#api-validatexmldocument) | Eigenständige Implementierung | FB2-Prüfung des übergebenen DOM. |
| [`ValidateXML(xml)`](#api-validatexml) | Eigenständige Implementierung | FB2-Prüfung des übergebenen XML-Texts. |
| [`IsDocumentModified()`](#api-isdocumentmodified) | Bestehende Methode in FBE Next | Status ungespeicherter Änderungen. |
| [`GetDocumentEncoding()`](#api-getdocumentencoding) | Eigenständige Implementierung | Speicherkodierung oder Deklaration in der Quelltextansicht. |
| [`SetDocumentEncoding(encoding)`](#api-setdocumentencoding) | Eigenständige Implementierung | Prüft und setzt die Kodierung. |
| [`SelectFolder()`](#api-selectfolder) | Ja | Wählt einen vorhandenen Ordner. |
| [`SelectFile()`](#api-selectfile) | Ja | Wählt eine vorhandene Datei. |
| [`SelectSaveFile()`](#api-selectsavefile) | Ja | Wählt einen Speicherpfad und fragt vor dem Ersetzen nach. |
| [`CloseDocument()`](#api-closedocument) | Ja | Öffnet ein unbenanntes Buch und setzt das Skript fort. |

Setzen Sie `"executionMode":"classic-286"` in der Script Card des steuernden `.js`. Klassische Änderungs- und Speicherbefehle liefern keinen Wert und melden Fehler als Ausnahme. Die Validierung liefert `true` oder eine Ausnahme. Positionsargumente liefern Pfad oder Leerstring. Ein JSON-Objekt als String in `SelectFolder` und `SelectSaveFile` verwendet den Next-Vertrag.

[Verträge und Beispiel auf Russisch](#fbe-286-compatibility) · [Verträge und Beispiel auf Englisch](#en-fbe-286-compatibility)

## Methodenreferenz

<a id="de-de-legacy-category:api-version-und-skriptumgebung"></a>

- [`GetScriptingApiVersion`](#api-getscriptingapiversion) — Gibt die Version der Skript-API als Zeichenfolge zurück, derzeit `"1.6.0"`.
- [`HasScriptingMethod`](#api-hasscriptingmethod) — Gibt `true` zurück, wenn der Editor die öffentliche Methode mit dem angegebenen Namen unterstützt.
- [`GetScriptingCapabilities`](#api-getscriptingcapabilities) — Gibt ein JSON-Objekt mit `schemaVersion`, `apiVersion` und Kennzeichen für die unterstützten Funktionen zurück.
- [`GetCurrentScriptPath`](#api-getcurrentscriptpath) — Gibt den absoluten Pfad des laufenden Skripts zurück. Fehlt der Skriptkontext, ist die Zeichenfolge leer.
- [`GetCurrentScriptDirectory`](#api-getcurrentscriptdirectory) — Gibt das Verzeichnis des laufenden Skripts mit abschließendem Trennzeichen zurück. Fehlt der Skriptkontext, ist die Zeichenfolge leer.
- [`GetCurrentScriptName`](#api-getcurrentscriptname) — Gibt den Dateinamen des laufenden Skripts zurück. Fehlt der Skriptkontext, ist die Zeichenfolge leer.
- [`GetCurrentScriptId`](#api-getcurrentscriptid) — Gibt die registrierte Skript-UID oder eine leere Zeichenfolge zurück, falls keine UID verfügbar ist.
- [`GetScriptsRootDirectory`](#api-getscriptsrootdirectory) — Gibt den absoluten Pfad zum Stammverzeichnis der Skripte zurück.
- [`GetInterfaceLanguage`](#api-getinterfacelanguage) — Gibt die Sprachkennung der Benutzeroberfläche zurück, etwa `de-DE`.
- [`GetCurrentViewMode`](#api-getcurrentviewmode) — Gibt `design`, `description` oder `source` zurück. Ohne geöffnetes Buch gibt die Methode die leere Zeichenfolge `""` zurück. Prüfen Sie mit `IsDocumentOpen()`, ob ein Buch geöffnet ist.
- [`IsDocumentModified`](#api-isdocumentmodified) — Gibt zurück, ob das offene Dokument nicht gespeicherte Änderungen enthält.

Siehe auch · [`SaveDocument()`](#api-savedocument), [`GetDocumentInfo()`](#api-getdocumentinfo).


<a id="de-de-legacy-category:dokumentpfade-und-umgebung"></a>

- [`GetDocumentFilePath`](#api-getdocumentfilepath) — Gibt den normalisierten Pfad des aktuellen Buchs oder eine leere Zeichenfolge zurück, falls kein Pfad verfügbar ist.
- [`GetDocumentFileName`](#api-getdocumentfilename) — Gibt den Dateinamen des aktuellen Buchs oder eine leere Zeichenfolge zurück, falls kein Pfad verfügbar ist.
- [`GetDocumentDirectory`](#api-getdocumentdirectory) — Gibt das Verzeichnis des aktuellen Buchs ohne abschließendes Trennzeichen zurück. Bei einem Laufwerksstamm bleibt das Trennzeichen erhalten. Ist kein Pfad verfügbar, ist die Zeichenfolge leer.
- [`GetStylePath`](#api-getstylepath) — Gibt den absoluten Pfad zum Programmverzeichnis zurück.
- [`GetProgramVersion`](#api-getprogramversion) — Gibt die Programmversion als Zeichenfolge zurück. Die API-Version liefert `GetScriptingApiVersion()`.
- [`GetUUID`](#api-getuuid) — Erzeugt eine UUID und gibt sie als Zeichenfolge in Großbuchstaben ohne geschweifte Klammern zurück.
- [`GetNBSP`](#api-getnbsp) — Gibt das geschützte Leerzeichen U+00A0 unabhängig von seiner Darstellung zurück.
- [`IsFastMode`](#api-isfastmode) — Gibt zurück, ob der Editor im Schnellmodus ist.
- [`GetViewWidth`](#api-getviewwidth) — Gibt die Ansichtsbreite in Pixel zurück.
- [`GetViewHeight`](#api-getviewheight) — Gibt die Ansichtshöhe in Pixel zurück.

<a id="de-de-legacy-category:dom-bearbeitung-rückgängig-und-xml-quelltext"></a>

- [`BeginUndoUnit`](#api-beginundounit) — Öffnet eine benannte Gruppe im Rückgängig-Verlauf des visuellen DOM des übergebenen MSHTML-Dokuments. Änderungen im Scintilla-Editor der Quelltextansicht werden nicht erfasst.
- [`EndUndoUnit`](#api-endundounit) — Schließt die Gruppe im Verlauf des visuellen DOM desselben MSHTML-Dokuments. Rufen Sie die Methode üblicherweise in `finally` auf. Der Scintilla-Verlauf bleibt unberührt.
- [`inflateBlock`](#api-inflateblock) — Liest oder setzt eine boolesche Eigenschaft eines MSHTML-Absatzes. Microsoft JScript unterstützt die Zuweisung `window.external.inflateBlock(element) = true`.
- [`InflateParagraphs`](#api-inflateparagraphs) — Macht leere Absätze im angegebenen MSHTML-Element sichtbar.
- [`SetStyleEx`](#api-setstyleex) — Setzt die CSS-Klasse des angegebenen MSHTML-Elements.
- [`BeginDocumentUpdate`](#api-begindocumentupdate) — Öffnet eine Änderungsgruppe und liefert ihr Token. Erwartet eine Aktionsbezeichnung und `{}` oder `{"suspendRedraw":true}`. Bei einer Ausnahme bleiben bereits ausgeführte Änderungen bestehen.
- [`EndDocumentUpdate`](#api-enddocumentupdate) — Schließt die zuletzt geöffnete Gruppe mit dem von `BeginDocumentUpdate` gelieferten Token. Bei Erfolg ist das Ergebnis `true`.
- [`GetSourceText`](#api-getsourcetext) — Gibt den vollständigen FB2- oder FBD-Quelltext als Zeichenfolge zurück.

Siehe auch · [`GetXML()`](#api-getxml), [`GetXMLDocument()`](#api-getxmldocument), [`ApplySourceText()`](#api-applysourcetext), [`SerializeCurrentDocument()`](#api-serializecurrentdocument).

- [`ValidateSourceText`](#api-validatesourcetext) — Prüft eine FB2- oder FBD-Zeichenfolge mit der Validierung des geöffneten Buchs. Einzelheiten liefert `GetLastSourceDiagnostic()`.

Siehe auch · [`ValidateXML()`](#api-validatexml), [`ValidateCurrentDocument()`](#api-validatecurrentdocument), [`SetXML()`](#api-setxml).

- [`GetLastSourceDiagnostic`](#api-getlastsourcediagnostic) — Gibt Diagnosedaten zum letzten XML-Vorgang als JSON mit `valid`, `message`, `line` und `column` zurück.
- [`ApplySourceText`](#api-applysourcetext) — Übernimmt den XML-Quelltext mit einer Aktionsbezeichnung. Bei Erfolg ist das Ergebnis `true`. Schließen Sie vorher alle mit `BeginDocumentUpdate` geöffneten Gruppen.

Siehe auch · [`SetXML()`](#api-setxml), [`SetXMLDocument()`](#api-setxmldocument), [`GetSourceText()`](#api-getsourcetext), [`ValidateSourceText()`](#api-validatesourcetext).

- [`ValidateCurrentDocument`](#api-validatecurrentdocument) — Prüft das geöffnete Buch und liefert JSON mit `status`, `valid`, `diagnosticsComplete`, `errors` und `warnings`. Als Optionen genügt normalerweise `{}`.

Siehe auch · [`ValidateDocument()`](#api-validatedocument), [`ValidateXML()`](#api-validatexml), [`ValidateXMLDocument()`](#api-validatexmldocument).


<a id="de-de-legacy-category:speichern-und-serialisierung"></a>

„Speichern“ und „Speichern unter“ aktualisieren Pfad oder Speicherpunkt nach Erfolg und lehnen nicht angewandte Änderungen am Quelltext ab. Kopien und Serialisierung lesen den aktuellen Quelltext, ohne Buch, Rückgängig-Verlauf, Auswahl oder Kodierung zu ändern. Alle Methoden erfordern ein geöffnetes Buch und einen aktiven Skriptkontext. Schließen Sie eine offene Rückgängig-Gruppe vor dem Aufruf.

- [`SaveCurrentDocument`](#api-savecurrentdocument) — Gibt nach dem Speichern des bereits benannten Buchs `true` zurück. Ein neues Buch erfordert „Speichern unter“. Externe Änderungen an der Datei führen zu `document-modified-externally`. ZIP-Einträge lassen sich regulär aktualisieren. RAR-Archive unterstützen kein Zurückschreiben.

Siehe auch · [`SaveDocument()`](#api-savedocument), [`SaveCurrentDocumentAs()`](#api-savecurrentdocumentas), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveCurrentDocumentAs`](#api-savecurrentdocumentas) — Erwartet einen absoluten Pfad zu einer `.fb2`- oder `.fbd`-Datei und den booleschen Parameter `overwrite`. Nach Schreiben und Aktualisieren des aktuellen Pfads wird `true` zurückgegeben. Mit `overwrite:false` bleibt eine vorhandene Datei unverändert.

Siehe auch · [`SaveDocumentAs()`](#api-savedocumentas), [`SaveCurrentDocument()`](#api-savecurrentdocument), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveDocumentCopy`](#api-savedocumentcopy) — Erwartet einen absoluten Pfad zu einer `.fb2`- oder `.fbd`-Datei und den booleschen Parameter `overwrite`. Gibt nach dem Schreiben der unabhängigen Kopie `true` zurück. Die aktuelle Datei, ein Alias darauf und ein Archivcontainer sind als Ziele ausgeschlossen.

Siehe auch · [`SaveDocument()`](#api-savedocument), [`SaveDocumentAs()`](#api-savedocumentas), [`SaveSerializedDocumentCopy()`](#api-saveserializeddocumentcopy).

- [`SerializeCurrentDocument`](#api-serializecurrentdocument) — Gibt das vollständige FB2/FBD-XML als UTF-16-Zeichenfolge in JScript zurück. Ungültiger XML-Quelltext oder das Überschreiten des Größenlimits führt zu einem COM-Fehler.

Siehe auch · [`GetXML()`](#api-getxml), [`GetSourceText()`](#api-getsourcetext), [`SaveSerializedDocumentCopy()`](#api-saveserializeddocumentcopy).

- [`SaveSerializedDocumentCopy`](#api-saveserializeddocumentcopy) — Erwartet einen absoluten Zielpfad und eine Zeichenfolge mit einem JSON-Objekt. `format` und `encoding` legen Format und Kodierung fest. Der boolesche Parameter `overwrite` erlaubt das Ersetzen. Standardwerte sind `current`, `current` und `false`. Das Format muss zur Dateiendung passen. Nach dem Schreiben wird `true` zurückgegeben. `format`: `current`, `fb2`, `fbd`. `encoding`: `current`, `utf-8`.

<a id="de-de-legacy-category:auswahl-und-lesezeichen"></a>

- [`CreateSelectionBookmark`](#api-createselectionbookmark) — Legt eine Marke für die aktuelle Auswahl an und gibt ein Token für diesen Skriptlauf zurück.
- [`RestoreSelectionBookmark`](#api-restoreselectionbookmark) — Stellt die Auswahl anhand des Tokens wieder her. Bei Erfolg ist das Ergebnis `true`.
- [`ReleaseSelectionBookmark`](#api-releaseselectionbookmark) — Gibt die Auswahlmarke anhand des Tokens frei. Bei einem unbekannten oder bereits freigegebenen Token ist das Ergebnis `false`.
- [`GetSelectionText`](#api-getselectiontext) — Gibt den ausgewählten Text oder eine leere Zeichenfolge zurück.
- [`GetSelectionHtml`](#api-getselectionhtml) — Gibt die Auswahl als HTML zurück. In der Quelltextansicht werden HTML-Sonderzeichen maskiert.
- [`GetSelectionInfo`](#api-getselectioninfo) — Gibt JSON mit `schemaVersion`, `view`, `type`, `textLength` und `controlCount` zurück.

<a id="de-de-legacy-category:dialoge-und-benutzereingaben"></a>

Dateidialoge erwarten Optionen als JSON-Zeichenfolge. Je nach Dialog sind `title`, `initialDirectory`, `initialFileName`, `defaultExtension`, `multiSelect` und bis zu 32 Filter mit `name` und `pattern` zulässig. Statuswerte: `ok`, `cancelled`, `error` (mit `code`, `hresult` und `message`). Der Dialog wählt nur Pfade aus.

- [`MsgBox`](#api-msgbox) — Zeigt ein einfaches Meldungsfenster an.
- [`AskYesNo`](#api-askyesno) — Stellt eine Ja-Nein-Frage und gibt bei „Ja“ den Wert `true` zurück.
- [`InputBox`](#api-inputbox) — Zeigt ein Eingabefenster mit Aufforderung, Titel und Startwert. Gibt den eingegebenen Text oder beim Abbruch eine leere Zeichenfolge zurück. Den Dialogcode liefert `GetModalResult()`.
- [`GetModalResult`](#api-getmodalresult) — Gibt das numerische Ergebnis des klassischen Eingabedialogs zurück: normalerweise `6` für Bestätigung und `2` für Abbruch.
- [`SelectOpenFile`](#api-selectopenfile) — Erwartet eine JSON-Zeichenfolge mit Optionen. Gibt `path` für eine vorhandene Datei oder `paths` bei `multiSelect:true` zurück.
- [`SelectSaveFile`](#api-selectsavefile) — Erwartet eine JSON-Zeichenfolge mit Optionen und gibt den Zielpfad `path` zurück. Windows fragt vor dem Ersetzen einer vorhandenen Datei nach. Der Dialog unterstützt keine Mehrfachauswahl und schreibt keine Daten.
- [`SelectFolder`](#api-selectfolder) — Erwartet eine JSON-Zeichenfolge mit Optionen ohne Dateifilter. Gibt `path` oder `paths` für vorhandene Ordner zurück.
- [`SelectFile`](#api-selectfile) — Wählt eine vorhandene Datei.
- [`SelectFiles`](#api-selectfiles) — Wählt mehrere Dateien. `new VBArray(value).toArray()`.
- [`InputBoxEx`](#api-inputboxex) — Erwartet JSON mit den optionalen Zeichenfolgen `title`, `prompt` und `value`. Gibt `accepted` und `value` oder ein Fehlerobjekt zurück. Der Wert von `GetModalResult()` bleibt erhalten.
- [`ShowMessage`](#api-showmessage) — Zeigt einen Dialog mit Meldung, Titel, Schaltflächen und Symbol an. Gibt JSON mit `status` und `button` zurück.
- [`SelectFromList`](#api-selectfromlist) — Zeigt eine Liste zur Einzelauswahl an. Nach der Bestätigung enthält das JSON-Ergebnis `selectedId`.
- [`SelectMultipleFromList`](#api-selectmultiplefromlist) — Zeigt eine Liste zur Mehrfachauswahl an. Nach der Bestätigung enthält das JSON-Ergebnis das möglicherweise leere Array `selectedIds`.
- [`ChooseColor`](#api-choosecolor) — Öffnet die Farbauswahl mit dem angegebenen Startwert und liefert JSON mit der Farbe im Format `#RRGGBB` oder mit dem Abbruch- oder Fehlerstatus.

<a id="de-de-legacy-category:zwischenablage"></a>

- [`GetClipboardText`](#api-getclipboardtext) — Liest Unicode-Text aus der Zwischenablage. Fehlt Text, ist die Zeichenfolge leer.
- [`SetClipboardText`](#api-setclipboardtext) — Schreibt Unicode-Text in die Zwischenablage. Bei Erfolg ist das Ergebnis `true`. Fehler werden über COM gemeldet.
- [`GetClipboardHtml`](#api-getclipboardhtml) — Liest ein bereinigtes HTML-Fragment aus der Zwischenablage. Fehlt nutzbares HTML, ist die Zeichenfolge leer.
- [`SetClipboardHtml`](#api-setclipboardhtml) — Bereinigt ein HTML-Fragment und schreibt es zusammen mit seiner Textfassung in die Zwischenablage. Bei Erfolg ist das Ergebnis `true`.

<a id="de-de-legacy-category:buchmetadaten-und-genres"></a>

- [`GenrePopup`](#api-genrepopup) — Öffnet das Genremenü an den angegebenen Bildschirmkoordinaten und gibt die gewählte Genre-ID oder `null` zurück.
- [`GetExtendedStyle`](#api-getextendedstyle) — Liest die Einstellung zur Sichtbarkeit des Beschreibungselements anhand seiner ID.
- [`DescShowElement`](#api-descshowelement) — Ändert die Einstellung zur Sichtbarkeit des Beschreibungselements anhand seiner ID.
- [`DescShowMenu`](#api-descshowmenu) — Öffnet das Menü der Beschreibungselemente an den angegebenen Bildschirmkoordinaten und gibt die gewählte Element-ID zurück.

<a id="de-de-legacy-category:statusleiste-fortschritt-und-abbruch"></a>

- [`SetStatusBarText`](#api-setstatusbartext) — Setzt den Text in der Statusleiste.
- [`BeginProgress`](#api-beginprogress) — Öffnet ein Fortschrittsfenster mit Titel und Maximalwert. Gibt ein Token zurück.
- [`SetProgress`](#api-setprogress) — Aktualisiert anhand des Tokens den Fortschrittswert und die Meldung. Bei Erfolg ist das Ergebnis `true`.
- [`IsProgressCancelled`](#api-isprogresscancelled) — Prüft anhand des Tokens, ob der Benutzer den Vorgang abgebrochen hat.
- [`EndProgress`](#api-endprogress) — Schließt das Fortschrittsfenster anhand des Tokens. Bei Erfolg ist das Ergebnis `true`.
- [`PushStatusBarText`](#api-pushstatusbartext) — Legt eine Meldung auf den Stapel der Statusleiste und gibt ein Token zum Entfernen der Meldung zurück.
- [`PopStatusBarText`](#api-popstatusbartext) — Entfernt die oberste Meldung anhand ihres Tokens. Ein ungültiges oder veraltetes Token führt zu einem COM-Fehler.
- [`ClearStatusBarText`](#api-clearstatusbartext) — Leert den Stapel der Statusmeldungen des laufenden Skripts und gibt `true` zurück.

<a id="de-de-legacy-category:anhänge-textdateien-und-pfade"></a>

Textdateien unterstützen `utf-8`, `utf-8-bom`, `utf-16le` und `windows-1251`. Die Dateigröße ist auf 8 MiB begrenzt. Relative Pfade beziehen sich auf das Arbeitsverzeichnis des Editors. Für das Skriptverzeichnis verwenden Sie `GetCurrentScriptDirectory()`.

- [`GetBinarySize`](#api-getbinarysize) — Gibt die Größe der übergebenen Binärdaten in Byte zurück, etwa für den Wert `base64data` eines Anhangs.
- [`SaveBinary`](#api-savebinary) — Schreibt die übergebenen Binärdaten in eine Datei. Mit `prompt:true` öffnet sich der Speicherdialog. Nach vollständigem Schreiben ist das Ergebnis `true`.
- [`GetImageDimsByPath`](#api-getimagedimsbypath) — Gibt die Abmessungen einer Bilddatei als Zeichenfolge im Format `640x480` zurück. Bei einem Fehler ist die Zeichenfolge leer.
- [`GetImageDimsByData`](#api-getimagedimsbydata) — Gibt die Abmessungen des Bilds aus dem übergebenen SAFEARRAY als Zeichenfolge im Format `640x480` zurück. Bei einem Fehler ist die Zeichenfolge leer.
- [`GetBinaryInfo`](#api-getbinaryinfo) — Gibt JSON mit `schemaVersion`, `id`, `mimeType`, der Größe `size` in Byte, `width`, `height` und `referenceCount` zurück.
- [`GenerateUniqueBinaryId`](#api-generateuniquebinaryid) — Normalisiert den bevorzugten Namen und gibt eine freie Anhang-ID zurück. Bei Konflikten hängt die Methode ein Suffix wie `_0` an.
- [`AddBinaryFromFile`](#api-addbinaryfromfile) — Fügt eine Datei mit der bevorzugten ID und optionalem MIME-Typ als Anhang hinzu. Gibt die tatsächliche ID zurück. Die Änderung lässt sich in einem Schritt rückgängig machen.
- [`ReplaceBinaryFromFile`](#api-replacebinaryfromfile) — Ersetzt die Daten eines Anhangs anhand seiner ID durch den Dateiinhalt. Der MIME-Typ ist optional. Bei Erfolg ist das Ergebnis `true`.
- [`RemoveBinary`](#api-removebinary) — Entfernt einen Anhang anhand seiner ID. Standardmäßig gilt `removeReferences:false`. Eine unbekannte ID oder Verweise, die sich nicht sicher entfernen lassen, führen zu einem COM-Fehler.
- [`SaveAllBinaries`](#api-saveallbinaries) — Exportiert Anhänge in das Zielverzeichnis und berücksichtigt die Überschreibregel. JSON enthält `saved`, `skipped`, `errors` und das Ergebnis für jeden Anhang.
- [`ReadTextFile`](#api-readtextfile) — Liest eine Textdatei. Ohne Angabe der Kodierung wird die BOM ausgewertet. Fehlt sie, wird UTF-8 verwendet.
- [`WriteTextFile`](#api-writetextfile) — Schreibt Text in der angegebenen Kodierung, standardmäßig UTF-8. Eine vorhandene Datei wird ersetzt. Das übergeordnete Verzeichnis muss vorhanden sein.
- [`WriteTextFileEx`](#api-writetextfileex) — Erwartet Pfad, Text, den booleschen Parameter `overwrite` und optional die Kodierung. Nach dem Schreiben wird `true` zurückgegeben. Mit `overwrite:false` löst eine vorhandene oder gleichzeitig angelegte Datei einen COM-Fehler aus.
- [`FileExists`](#api-fileexists) — Prüft, ob unter dem angegebenen Pfad eine zugängliche Datei vorhanden ist.
- [`DirectoryExists`](#api-directoryexists) — Prüft, ob unter dem angegebenen Pfad ein zugängliches Verzeichnis vorhanden ist.
- [`CreateDirectory`](#api-createdirectory) — Erstellt fehlende Verzeichnisse. Gibt `true` zurück, wenn das Zielverzeichnis vorhanden ist oder angelegt wurde.
- [`CombinePath`](#api-combinepath) — Verbindet ein Verzeichnis mit einem Dateinamen oder relativen Pfad und gibt einen absoluten Pfad zurück.
- [`GetFileName`](#api-getfilename) — Gibt die letzte Komponente des angegebenen Pfads zurück.
- [`GetDirectoryName`](#api-getdirectoryname) — Gibt den Verzeichnisteil des Pfads oder eine leere Zeichenfolge zurück.
- [`GetExtension`](#api-getextension) — Gibt die Dateiendung mit vorangestelltem Punkt zurück. Fehlt die Endung, ist die Zeichenfolge leer.
- [`GetTempDirectory`](#api-gettempdirectory) — Gibt den Pfad zum temporären Windows-Verzeichnis mit abschließendem Trennzeichen zurück.
- [`GetTempFileName`](#api-gettempfilename) — Erstellt eine eindeutige temporäre Datei und gibt ihren absoluten Pfad zurück. Präfix und Endung sind optional. Das Skript muss die Datei entfernen.

<a id="de-de-legacy-category:skripteinstellungen"></a>

- [`GetScriptSetting`](#api-getscriptsetting) — Liest die Einstellung anhand ihres Schlüssels. Fehlt sie, liefert die Methode den übergebenen Standardwert.
- [`SetScriptSetting`](#api-setscriptsetting) — Speichert einen unterstützten Wert atomar unter dem angegebenen Schlüssel. Bei Erfolg ist das Ergebnis `true`.
- [`RemoveScriptSetting`](#api-removescriptsetting) — Entfernt eine Einstellung anhand ihres Schlüssels. Ein bereits fehlender Schlüssel gilt als Erfolg.
- [`ClearScriptSettings`](#api-clearscriptsettings) — Entfernt die Einstellungen des laufenden Skripts und gibt den Erfolg als booleschen Wert zurück.

<a id="de-de-legacy-category:diagnose-protokollierung-und-lokalisierung"></a>

- [`IsDiagnosticTraceEnabled`](#api-isdiagnostictraceenabled) — Prüft, ob die Diagnoseprotokollierung aktiv ist.
- [`TraceScript`](#api-tracescript) — Protokolliert den Diagnosecode und die Meldung, wenn die Diagnoseprotokollierung aktiv ist.
- [`GetLocalizedString`](#api-getlocalizedstring) — Gibt die lokalisierte Zeichenfolge zum angegebenen Schlüssel zurück.
- [`LogMessage`](#api-logmessage) — Protokolliert eine Meldung mit der angegebenen Stufe. Gibt bei deaktiviertem Protokoll oder erreichtem Limit `false` zurück.
- [`GetLastScriptingError`](#api-getlastscriptingerror) — Gibt JSON mit `schemaVersion` und `hasError` zurück. Bei einem erfassten Fehler enthält es außerdem `method`, `hresult`, `code` und `message`.
- [`ClearLastScriptingError`](#api-clearlastscriptingerror) — Löscht den letzten API-Fehler des laufenden Skripts und gibt `true` zurück.

<a id="de-de-legacy-category:api-160--dokumentautomatisierung"></a>

- [`OpenDocument`](#api-opendocument) — Öffnet ein FB2- oder FBD-Buch synchron.

Siehe auch · [`NewDocument()`](#api-newdocument), [`CloseCurrentDocument()`](#api-closecurrentdocument), [`RunDocumentScript()`](#api-rundocumentscript), [`RunDocumentScriptEx()`](#api-rundocumentscriptex).

- [`CloseCurrentDocument`](#api-closecurrentdocument) — Schließt das aktuelle Buch.
- [`CloseDocument`](#api-closedocument) — Öffnet ein unbenanntes Buch und setzt das Skript fort.
- [`NewDocument`](#api-newdocument) — Erstellt ein leeres Buch mit der FB2-Vorlage.

Siehe auch · [`OpenDocument()`](#api-opendocument), [`CloseCurrentDocument()`](#api-closecurrentdocument), [`ExitApplication()`](#api-exitapplication).

- [`IsDocumentOpen`](#api-isdocumentopen) — Prüft, ob ein Buch geöffnet ist.
- [`ExitApplication`](#api-exitapplication) — Fordert das reguläre Beenden des Editors nach Ablauf des Skripts an.
- [`GetXML`](#api-getxml) — Gibt das vollständige aktuelle XML zurück.

Siehe auch · [`GetXMLDocument()`](#api-getxmldocument), [`GetSourceText()`](#api-getsourcetext), [`SerializeCurrentDocument()`](#api-serializecurrentdocument), [`SetXML()`](#api-setxml).

- [`GetXMLDocument`](#api-getxmldocument) — Gibt ein unabhängiges XML-DOM von MSXML 6 zurück.

Siehe auch · [`GetXML()`](#api-getxml), [`SetXMLDocument()`](#api-setxmldocument), [`ValidateXMLDocument()`](#api-validatexmldocument), [`GetSourceText()`](#api-getsourcetext).

- [`SetXML`](#api-setxml) — Übernimmt eine XML-Zeichenfolge in das aktuelle Buch.

Siehe auch · [`SetXMLDocument()`](#api-setxmldocument), [`ApplySourceText()`](#api-applysourcetext), [`ValidateXML()`](#api-validatexml), [`GetXML()`](#api-getxml).

- [`SetXMLDocument`](#api-setxmldocument) — Übernimmt ein XML-DOM in das aktuelle Buch.

Siehe auch · [`GetXMLDocument()`](#api-getxmldocument), [`SetXML()`](#api-setxml), [`ApplySourceText()`](#api-applysourcetext), [`ValidateXMLDocument()`](#api-validatexmldocument).

- [`ValidateXML`](#api-validatexml) — Prüft eine XML-Zeichenfolge nach den FB2-Regeln.

Siehe auch · [`ValidateXMLDocument()`](#api-validatexmldocument), [`ValidateDocument()`](#api-validatedocument), [`ValidateSourceText()`](#api-validatesourcetext), [`SetXML()`](#api-setxml).

- [`ValidateXMLDocument`](#api-validatexmldocument) — Prüft ein XML-DOM nach den FB2-Regeln.

Siehe auch · [`ValidateXML()`](#api-validatexml), [`ValidateDocument()`](#api-validatedocument), [`GetXMLDocument()`](#api-getxmldocument), [`SetXMLDocument()`](#api-setxmldocument).

- [`ValidateDocument`](#api-validatedocument) — Prüft das aktuelle Buch.

Siehe auch · [`ValidateCurrentDocument()`](#api-validatecurrentdocument), [`ValidateXML()`](#api-validatexml), [`ValidateXMLDocument()`](#api-validatexmldocument), [`GetLastSourceDiagnostic()`](#api-getlastsourcediagnostic).

- [`SaveDocument`](#api-savedocument) — Speichert das aktuelle Buch.

Siehe auch · [`SaveCurrentDocument()`](#api-savecurrentdocument), [`SaveDocumentAs()`](#api-savedocumentas), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveDocumentAs`](#api-savedocumentas) — Speichert das Buch unter einem neuen Pfad.

Siehe auch · [`SaveCurrentDocumentAs()`](#api-savecurrentdocumentas), [`SaveDocument()`](#api-savedocument), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`GetDocumentEncoding`](#api-getdocumentencoding) — Gibt die Kodierung für das Speichern zurück.

Siehe auch · [`SetDocumentEncoding()`](#api-setdocumentencoding), [`GetXML()`](#api-getxml).

- [`SetDocumentEncoding`](#api-setdocumentencoding) — Legt die Kodierung für das Speichern fest.

Siehe auch · [`GetDocumentEncoding()`](#api-getdocumentencoding), [`SetXML()`](#api-setxml).

- [`RunDocumentScript`](#api-rundocumentscript) — Führt ein reguläres Skript für das aktuelle Buch aus.
- [`ListFiles`](#api-listfiles) — Listet Dateien auf.
- [`ListDirectories`](#api-listdirectories) — Listet Verzeichnisse auf.
- [`CopyFile`](#api-copyfile) — Kopiert eine Datei.
- [`MoveFile`](#api-movefile) — Verschiebt eine Datei oder benennt sie um.
- [`GetFileInfo`](#api-getfileinfo) — Liest Informationen zu einer Datei.
- [`GetFileHash`](#api-getfilehash) — Berechnet die Prüfsumme des Dateiinhalts.
- [`AreSameFile`](#api-aresamefile) — Prüft, ob zwei Pfade auf dieselbe physische Datei zeigen.
- [`AreSameDirectory`](#api-aresamedirectory) — Prüft, ob zwei Pfade auf dasselbe physische Verzeichnis zeigen.
- [`ListScripts`](#api-listscripts) — Listet registrierte Skripte und ihre Eignung für die Stapelverarbeitung auf.
- [`GetScriptInfo`](#api-getscriptinfo) — Liest Informationen zu einem Skript und seine geprüfte Revision für die Stapelverarbeitung.
- [`SetCurrentViewMode`](#api-setcurrentviewmode) — Wechselt die Editoransicht.
- [`GetDocumentInfo`](#api-getdocumentinfo) — Liest den Zustand des aktuellen Buchs.
- [`GetDocumentLocation`](#api-getdocumentlocation) — Liest den Speicherort des aktuellen Buchs.
- [`CanUndo`](#api-canundo) — Prüft, ob eine Aktion rückgängig gemacht werden kann.
- [`CanRedo`](#api-canredo) — Prüft, ob eine rückgängig gemachte Aktion wiederholt werden kann.
- [`Undo`](#api-undo) — Macht eine Aktion im Editor rückgängig.
- [`Redo`](#api-redo) — Wiederholt eine rückgängig gemachte Aktion.
- [`RunDocumentScriptEx`](#api-rundocumentscriptex) — Führt ein Dokumentskript mit Argumenten aus und prüft die Voraussetzungen für einen Start ohne Dialoge. Mit `collectMessages:true` stehen die Texte aus `MsgBox` im Array `messages`. Andere Dialoge bleiben verfügbar. Die Option ist mit `interactive:false` unvereinbar.
- [`IsBatchMode`](#api-isbatchmode) — Prüft, ob ein Skript im Kontext der Stapelverarbeitung läuft.
- [`GetScriptArguments`](#api-getscriptarguments) — Liest die Argumente des aktuellen Aufrufs.
- [`SetScriptResult`](#api-setscriptresult) — Gibt ein Ergebnis an das aufrufende Skript zurück.
- [`GetDocumentStatistics`](#api-getdocumentstatistics) — Zählt Wörter, Zeichen, Absätze, Kapitel, Abschnitte, Bilder, Anmerkungen, Kommentare, Verweise und Anhänge.
- [`GetBookMetadata`](#api-getbookmetadata) — Liest die Metadaten des Buchs einschließlich verschachtelter Reihen und der Anmerkung als XML.
- [`InspectDocumentFile`](#api-inspectdocumentfile) — Analysiert eine FB2- oder FBD-Datei, ohne sie im Editor zu öffnen.
- [`GetDocumentOutline`](#api-getdocumentoutline) — Listet Abschnitte in Dokumentreihenfolge auf.
- [`GetDocumentLinks`](#api-getdocumentlinks) — Listet Verweise und Bildreferenzen auf.
- [`FindBrokenLinks`](#api-findbrokenlinks) — Findet fehlerhafte Verweise.
- [`FindDuplicateIds`](#api-findduplicateids) — Findet doppelte Kennungen.
- [`FindUnreferencedBinaries`](#api-findunreferencedbinaries) — Findet Anhänge, auf die im Dokument nicht verwiesen wird.
- [`GetNotes`](#api-getnotes) — Gibt Anmerkungen und Kommentare, die Anzahl der Verweise und Diagnosen zurück.
- [`ListBinaries`](#api-listbinaries) — Listet binäre Anhänge auf.
- [`GetBinaryReferences`](#api-getbinaryreferences) — Findet die Stellen, an denen ein Anhang verwendet wird.
- [`GetBinaryHash`](#api-getbinaryhash) — Berechnet den SHA-256-Wert eines Anhangs.
- [`FindDuplicateBinaries`](#api-findduplicatebinaries) — Gruppiert Anhänge mit identischem Binärinhalt.
- [`GetCoverImage`](#api-getcoverimage) — Listet die als Buchumschläge zugewiesenen Bilder auf.
- [`FindText`](#api-findtext) — Markiert den nächstgelegenen Treffer.
- [`FindAllText`](#api-findalltext) — Gibt den Text der Treffer zurück.
- [`ReplaceText`](#api-replacetext) — Ersetzt den nächstgelegenen Treffer oder prüft die Ersetzung vorab.
- [`ReplaceAllText`](#api-replacealltext) — Ersetzt Treffer im angegebenen Bereich oder prüft, ob der gesamte Vorgang möglich ist.
- [`CountMatches`](#api-countmatches) — Zählt Treffer.
- [`GoToElement`](#api-gotoelement) — Springt anhand der Kennung zu einem FB2-Element.
- [`GoToSourcePosition`](#api-gotosourceposition) — Setzt die Einfügemarke an eine Position im XML.
- [`SelectElement`](#api-selectelement) — Markiert den Text eines DOM-Elements.
- [`SetBookMetadata`](#api-setbookmetadata) — Aktualisiert angegebene Metadaten und erhält verschachtelte Reihen und die XML-Anmerkung.
- [`RenameElementId`](#api-renameelementid) — Ändert eine eindeutige Kennung und aktualisiert interne Verweise.
- [`GenerateUniqueElementId`](#api-generateuniqueelementid) — Ermittelt eine unbenutzte XML-Kennung.
- [`RenumberNotes`](#api-renumbernotes) — Nummeriert die numerischen Markierungen von Anmerkungen oder Kommentaren neu.
- [`GetImportFormats`](#api-getimportformats) — Listet verfügbare Importformate auf.
- [`GetExportFormats`](#api-getexportformats) — Listet verfügbare Exportformate auf.
- [`ImportDocument`](#api-importdocument) — Importiert ein Buch in den Editor.
- [`ExportDocument`](#api-exportdocument) — Exportiert eine Momentaufnahme des aktuellen Buchs.
- [`ConvertFile`](#api-convertfile) — Konvertiert eine Datei, ohne sie im Editor zu öffnen.
- [`NormalizeDocumentStructure`](#api-normalizedocumentstructure) — Prüft auf leere Abschnitte oder entfernt sie.
- [`MergeSections`](#api-mergesections) — Fügt benachbarte Abschnitte mit demselben übergeordneten Element zusammen. Übergeben Sie in der Quelltextansicht nur Abschnitts-IDs als Zeichenfolgen. In der Text- und Beschreibungsansicht sind auch MSHTML-Elemente mit ID zulässig.
- [`RenameBinary`](#api-renamebinary) — Benennt einen Anhang um und aktualisiert seine Verweise.
- [`SetCoverImage`](#api-setcoverimage) — Weist ein Bild als Buchumschlag zu.
- [`RemoveCoverImage`](#api-removecoverimage) — Entfernt die Zuweisung eines Bildes als Buchumschlag.
- [`ShowForm`](#api-showform) — Zeigt ein Formular und gibt die eingegebenen Werte zurück.
- [`ShowTable`](#api-showtable) — Zeigt einen Bericht als sortierbare Tabelle an.
- [`ShowTextReport`](#api-showtextreport) — Zeigt einen durchsuchbaren Textbericht an.
- [`ShowPreview`](#api-showpreview) — Vergleicht Zeilen, zeigt die Änderungsstatistik an und kann unveränderte Blöcke einklappen.

<!-- scripting-api-fr-FR -->

<a id="reference-fr-fr"></a>

# Référence de l’API des scripts utilisateur

L’API 1.6.0 est accessible via `window.external` dans Microsoft JScript/MSHTML. Elle expose 185 noms publics : 25 du FBE classique 2.7.9, 10 ajouts dans l’interface COM typée de FBE Next et 150 dans son répartiteur étendu.

Avant un appel à une extension, vérifiez `HasScriptingMethod(name)`. Les arguments sont positionnels. Enregistrez chaque exemple contenant `function Run()` dans un fichier JS séparé.

Un .js ordinaire s’exécute dans le MSHTML du livre ouvert. Un .batch.js s’exécute dans un contexte JScript distinct. Les deux appellent l’API de l’éditeur via window.external.

<a id="fr-fr-batch-script-examples"></a>

## Exemples de scripts de traitement par lots (.batch.js)

Ces exemples combinent des méthodes de la Scripting API pour traiter des livres et des fichiers et produire des rapports. Un script de traitement par lots (.batch.js) peut aussi lancer des scripts utilisateur ordinaires. Copiez un exemple, adaptez les chemins absolus, enregistrez le fichier en UTF-8 dans le dossier des scripts utilisateur et lancez-le depuis le menu Scripts.

<a id="fr-fr-batch-example-library"></a>

### Auditer une bibliothèque

<!-- batch-example-code -->

<a id="fr-fr-batch-example-attachments"></a>

### Auditer les pièces jointes

<!-- batch-example-code -->

<a id="fr-fr-batch-example-structure"></a>

### Vérifier la structure et les notes

<!-- batch-example-code -->

<a id="fr-fr-batch-example-replace"></a>

### Prévisualiser un remplacement en masse

<!-- batch-example-code -->

<a id="fr-fr-batch-example-convert"></a>

### Convertir un dossier

<!-- batch-example-code -->

<a id="fr-fr-batch-example-form"></a>

### Formulaire de paramètres et rapport

<!-- batch-example-code -->

<a id="fr-fr-practical-api-examples"></a>

## Exemples pratiques d’utilisation de l’API

Les scripts ordinaires travaillent sur le livre ouvert. Les scripts par lots traitent plusieurs livres. Les exemples détaillés indiquent comment lancer chaque script, le résultat attendu et ses limites.

- Traitement de livres par lots ([russe](#practical-api-batch-ui) · [anglais](#en-practical-api-batch-ui))
- Formulaire de paramètres ([russe](#practical-api-form) · [anglais](#en-practical-api-form))
- Rapport tabulaire ([russe](#practical-api-table) · [anglais](#en-practical-api-table))
- Aperçu des modifications ([russe](#practical-api-preview) · [anglais](#en-practical-api-preview))
- Rapport textuel ([russe](#practical-api-text) · [anglais](#en-practical-api-text))
- Confirmer une modification ([russe](#practical-api-confirm) · [anglais](#en-practical-api-confirm))

<a id="fr-fr-fbe-286-compatibility"></a>

## Compatibilité avec l’API de FBE 2.8.6

Les noms communs facilitent le portage. Vérifiez les arguments, les résultats et le mode de l’éditeur. Le comportement de FBE 2.8.6 n’a pas été vérifié directement.

| Méthode de FBE 2.8.6 | Catégorie | Implémentation dans FBE Next |
| --- | --- | --- |
| [`GetXMLDocument()`](#api-getxmldocument) | Même nom avec un comportement supplémentaire | DOM MSXML 6 indépendant issu d’un instantané XML. |
| [`GetXML()`](#api-getxml) | Même nom avec un comportement supplémentaire | Texte source avec ajustement de l’encodage dans la déclaration. ([`GetSourceText`](#api-getsourcetext)) |
| [`SetXMLDocument(doc)`](#api-setxmldocument) | Même nom avec un comportement supplémentaire | Valide le DOM et applique le XML avec un libellé d’annulation facultatif. |
| [`SetXML(xml)`](#api-setxml) | Même nom avec un comportement supplémentaire | Valide et applique la chaîne XML avec un libellé d’annulation facultatif. ([`ApplySourceText`](#api-applysourcetext)) |
| [`SaveDocument()`](#api-savedocument) | Adaptateur de compatibilité | Enregistre le livre courant via le mécanisme commun. ([`SaveCurrentDocument`](#api-savecurrentdocument)) |
| [`SaveDocumentAs(path)`](#api-savedocumentas) | Même nom avec un comportement supplémentaire | Enregistre sous un nouveau chemin, avec autorisation explicite pour écraser. ([`SaveCurrentDocumentAs`](#api-savecurrentdocumentas)) |
| [`SaveDocumentCopy(path)`](#api-savedocumentcopy) | Méthode existante de FBE Next | Écrit une copie indépendante. L’écrasement est désactivé par défaut. |
| [`OpenDocument(path)`](#api-opendocument) | Implémentation autonome | Ouvre un livre depuis un contrôleur `.batch.js` et traite les modifications non enregistrées. |
| [`NewDocument()`](#api-newdocument) | Implémentation autonome | Crée un document vierge sans chemin depuis un contrôleur `.batch.js`. |
| [`ValidateDocument()`](#api-validatedocument) | Adaptateur de compatibilité | Renvoie le résultat booléen de la validation du livre courant. ([`ValidateCurrentDocument`](#api-validatecurrentdocument)) |
| [`ValidateXMLDocument(doc)`](#api-validatexmldocument) | Implémentation autonome | Valide le DOM fourni avec le validateur FB2. |
| [`ValidateXML(xml)`](#api-validatexml) | Implémentation autonome | Valide la chaîne fournie avec le validateur FB2. |
| [`IsDocumentModified()`](#api-isdocumentmodified) | Méthode existante de FBE Next | Indique si des modifications restent à enregistrer. |
| [`GetDocumentEncoding()`](#api-getdocumentencoding) | Implémentation autonome | Encodage d’enregistrement ou déclaration en mode Source. |
| [`SetDocumentEncoding(encoding)`](#api-setdocumentencoding) | Implémentation autonome | Vérifie et définit l’encodage. |
| [`SelectFolder()`](#api-selectfolder) | Oui | Sélectionne un dossier existant. |
| [`SelectFile()`](#api-selectfile) | Oui | Sélectionne un fichier existant. |
| [`SelectSaveFile()`](#api-selectsavefile) | Oui | Choisit un chemin et demande confirmation avant le remplacement. |
| [`CloseDocument()`](#api-closedocument) | Oui | Ouvre un livre vierge sans titre et poursuit le script. |

Ajoutez `"executionMode":"classic-286"` à la Script Card du `.js` de contrôle. Les commandes classiques de modification et d’enregistrement ne renvoient aucune valeur et lèvent une exception en cas d’erreur. La validation renvoie `true` ou lève une exception. Les dialogues positionnels renvoient un chemin ou une chaîne vide. Une chaîne contenant un objet JSON dans `SelectFolder` ou `SelectSaveFile` utilise le contrat Next.

[Contrats et exemple en russe](#fbe-286-compatibility) · [Contrats et exemple en anglais](#en-fbe-286-compatibility)

## Référence des méthodes

<a id="fr-fr-legacy-category:version-de-lapi-et-environnement-du-script"></a>

- [`GetScriptingApiVersion`](#api-getscriptingapiversion) — Retourne la version d'API de script en tant que chaîne, actuellement `"1.6.0"`.
- [`HasScriptingMethod`](#api-hasscriptingmethod) — Attend le nom d’une méthode publique comme chaîne. Renvoie `true` si l’éditeur prend cette méthode en charge, sinon `false`.
- [`GetScriptingCapabilities`](#api-getscriptingcapabilities) — Renvoie un objet JSON avec `schemaVersion`, `apiVersion` et les indicateurs des fonctionnalités prises en charge.
- [`GetCurrentScriptPath`](#api-getcurrentscriptpath) — Retourne le chemin absolu du script actif, ou une chaîne vide en dehors d'un contexte script.
- [`GetCurrentScriptDirectory`](#api-getcurrentscriptdirectory) — Renvoie le répertoire du script en cours avec le séparateur final, ou une chaîne vide hors contexte d’exécution.
- [`GetCurrentScriptName`](#api-getcurrentscriptname) — Retourne le nom d'affichage du script actif, ou une chaîne vide en dehors d'un contexte du script.
- [`GetCurrentScriptId`](#api-getcurrentscriptid) — Retourne l'UID du script enregistré, ou une chaîne vide pour un script non enregistré ou un contexte absent.
- [`GetScriptsRootDirectory`](#api-getscriptsrootdirectory) — Retourne la racine absolue sous laquelle l'éditeur découvre les scripts.
- [`GetInterfaceLanguage`](#api-getinterfacelanguage) — Renvoie le code de langue de l’interface, par exemple `fr-FR`.
- [`GetCurrentViewMode`](#api-getcurrentviewmode) — Renvoie `design`, `description` ou `source`. Sans livre ouvert, la méthode renvoie la chaîne vide `""`. Utilisez `IsDocumentOpen()` pour vérifier si un livre est ouvert.
- [`IsDocumentModified`](#api-isdocumentmodified) — Retourne si le document ouvert a des modifications non enregistrées.

Voir aussi · [`SaveDocument()`](#api-savedocument), [`GetDocumentInfo()`](#api-getdocumentinfo).


<a id="fr-fr-legacy-category:chemins-du-document-et-environnement"></a>

- [`GetDocumentFilePath`](#api-getdocumentfilepath) — Retourne le parcours de document courant normalisé. Les documents non enregistrés ou un chemin qui ne peut pas être normalisé donnent une chaîne vide.
- [`GetDocumentFileName`](#api-getdocumentfilename) — Retourne le nom du fichier du document actuel, ou une chaîne vide avant le premier enregistrement.
- [`GetDocumentDirectory`](#api-getdocumentdirectory) — Renvoie le répertoire du livre sans séparateur final, sauf à la racine du lecteur. Si le chemin est indisponible, renvoie une chaîne vide.
- [`GetStylePath`](#api-getstylepath) — Retourne le chemin absolu vers le répertoire de styles de l'éditeur.
- [`GetProgramVersion`](#api-getprogramversion) — Renvoie la version de l’application sous forme de chaîne. Pour la version de l’API, utilisez `GetScriptingApiVersion()`.
- [`GetUUID`](#api-getuuid) — Crée un UUID et le renvoie sous forme de chaîne en majuscules sans accolades.
- [`GetNBSP`](#api-getnbsp) — Renvoie l’espace insécable U+00A0 quel que soit son affichage.
- [`IsFastMode`](#api-isfastmode) — Retourne si l'éditeur est en mode rapide.
- [`GetViewWidth`](#api-getviewwidth) — Retourne la largeur de vue en pixels.
- [`GetViewHeight`](#api-getviewheight) — Retourne la hauteur de vue en pixels.

<a id="fr-fr-legacy-category:édition-du-dom-annulation-et-xml-source"></a>

- [`BeginUndoUnit`](#api-beginundounit) — Ouvre un groupe nommé dans l’historique d’annulation du DOM visuel du document MSHTML fourni. Le groupe ne couvre pas les modifications dans Scintilla en mode Source.
- [`EndUndoUnit`](#api-endundounit) — Ferme le groupe dans l’historique du DOM visuel du même document MSHTML. Appelez la méthode de préférence dans `finally`. Elle n’agit pas sur l’historique de Scintilla.
- [`inflateBlock`](#api-inflateblock) — Lire ou définir la propriété Boolean indexée pour un élément paragraphe. Par exemple, attribuer `window.external.inflateBlock(element) = true` dans Microsoft JScript.
- [`InflateParagraphs`](#api-inflateparagraphs) — Rend visibles les paragraphes vides de l’élément MSHTML fourni.
- [`SetStyleEx`](#api-setstyleex) — Passez le document MSHTML, l'élément cible et le nom de style pour appliquer le style étendu de l'éditeur. Il n'y a pas de valeur de retour.
- [`BeginDocumentUpdate`](#api-begindocumentupdate) — Passer une étiquette Undo et JSON `{}` ou `{"suspendRedraw":true}`. Retourne un jeton pour les modifications de groupe. Cela n'annule pas les changements en cas d'exception.
- [`EndDocumentUpdate`](#api-enddocumentupdate) — Passez le jeton retourné par `BeginDocumentUpdate`. Ferme le groupe le plus profond et retourne `true` sur succès.
- [`GetSourceText`](#api-getsourcetext) — Retourne le XML complet FB2/FBD en tant que chaîne.

Voir aussi · [`GetXML()`](#api-getxml), [`GetXMLDocument()`](#api-getxmldocument), [`ApplySourceText()`](#api-applysourcetext), [`SerializeCurrentDocument()`](#api-serializecurrentdocument).

- [`ValidateSourceText`](#api-validatesourcetext) — Passer le candidat XML comme une chaîne. Retourne si le XML passe la validation, avec des détails disponibles via `GetLastSourceDiagnostic()`.

Voir aussi · [`ValidateXML()`](#api-validatexml), [`ValidateCurrentDocument()`](#api-validatecurrentdocument), [`SetXML()`](#api-setxml).

- [`GetLastSourceDiagnostic`](#api-getlastsourcediagnostic) — Renvoie le diagnostic de la dernière opération XML au format JSON avec `valid`, `message`, `line` et `column`.
- [`ApplySourceText`](#api-applysourcetext) — Applique le texte XML au livre avec un libellé d’annulation. Fermez d’abord les groupes ouverts par `BeginDocumentUpdate`.

Voir aussi · [`SetXML()`](#api-setxml), [`SetXMLDocument()`](#api-setxmldocument), [`GetSourceText()`](#api-getsourcetext), [`ValidateSourceText()`](#api-validatesourcetext).

- [`ValidateCurrentDocument`](#api-validatecurrentdocument) — Passer une chaîne d'options JSON, généralement `{}`. Retourne JSON avec `status`, `valid`, `diagnosticsComplete`, `errors` et `warnings` sans modifier le livre.

Voir aussi · [`ValidateDocument()`](#api-validatedocument), [`ValidateXML()`](#api-validatexml), [`ValidateXMLDocument()`](#api-validatexmldocument).


<a id="fr-fr-legacy-category:enregistrement-et-sérialisation"></a>

« Enregistrer » et « Enregistrer sous » actualisent le chemin ou le point de sauvegarde après réussite et refusent les modifications non appliquées du XML source. Les copies et la sérialisation lisent le XML actuel en préservant le livre, l’historique d’annulation, la sélection et l’encodage. Un livre et un script actifs sont requis. Fermez les groupes d’annulation avant l’appel.

- [`SaveCurrentDocument`](#api-savecurrentdocument) — Renvoie `true` après l’enregistrement du livre déjà nommé. Pour un nouveau livre, utilisez « Enregistrer sous ». Une modification externe provoque l’erreur `document-modified-externally`. Les entrées ZIP peuvent être mises à jour. La réécriture d’une archive RAR est exclue.

Voir aussi · [`SaveDocument()`](#api-savedocument), [`SaveCurrentDocumentAs()`](#api-savecurrentdocumentas), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveCurrentDocumentAs`](#api-savecurrentdocumentas) — Attend un chemin absolu `.fb2` ou `.fbd` et le booléen `overwrite`. Renvoie `true` après l’écriture et la mise à jour du chemin courant. Avec `overwrite:false`, un fichier existant reste intact.

Voir aussi · [`SaveDocumentAs()`](#api-savedocumentas), [`SaveCurrentDocument()`](#api-savecurrentdocument), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveDocumentCopy`](#api-savedocumentcopy) — Attend un chemin absolu `.fb2` ou `.fbd` et le booléen `overwrite`. Renvoie `true` après l’écriture d’une copie indépendante. Le fichier courant, un alias de ce fichier et un conteneur d’archive ne peuvent pas servir de destination.

Voir aussi · [`SaveDocument()`](#api-savedocument), [`SaveDocumentAs()`](#api-savedocumentas), [`SaveSerializedDocumentCopy()`](#api-saveserializeddocumentcopy).

- [`SerializeCurrentDocument`](#api-serializecurrentdocument) — Renvoie le XML complet FB2/FBD sous forme de chaîne JScript UTF-16. Un XML source invalide ou un résultat dépassant la limite de taille provoque une erreur COM.

Voir aussi · [`GetXML()`](#api-getxml), [`GetSourceText()`](#api-getsourcetext), [`SaveSerializedDocumentCopy()`](#api-saveserializeddocumentcopy).

- [`SaveSerializedDocumentCopy`](#api-saveserializeddocumentcopy) — Attend un chemin absolu et une chaîne contenant un objet JSON. `format` et `encoding` spécifient le format et l’encodage. Le booléen `overwrite` permet le remplacement. Les valeurs par défaut sont `current`, `current` et `false`. Le format doit correspondre à l’extension. Renvoie `true` après l’écriture de la copie. `format`: `current`, `fb2`, `fbd`. `encoding`: `current`, `utf-8`.

<a id="fr-fr-legacy-category:sélection-et-signets"></a>

- [`CreateSelectionBookmark`](#api-createselectionbookmark) — Retourne un jeton opaque pour la sélection actuelle. Le jeton appartient à cette invocation de script.
- [`RestoreSelectionBookmark`](#api-restoreselectionbookmark) — Passe le jeton. Retourne `true` lorsqu'il est restauré, ou `false` si la sélection ne peut plus être restaurée.
- [`ReleaseSelectionBookmark`](#api-releaseselectionbookmark) — Passe le jeton. Retourne `true` lors de la libération ou `false` pour un jeton inconnu ou déjà libéré.
- [`GetSelectionText`](#api-getselectiontext) — Retourne le texte ordinaire sélectionné, ou une chaîne vide quand aucun texte n'est sélectionné.
- [`GetSelectionHtml`](#api-getselectionhtml) — Renvoie la sélection au format HTML. Dans la vue Source, le texte est échappé.
- [`GetSelectionInfo`](#api-getselectioninfo) — Retour JSON avec `schemaVersion`, `view`, `type`, `textLength` et `controlCount`.

<a id="fr-fr-legacy-category:boîtes-de-dialogue-et-saisie"></a>

Les dialogues de fichiers attendent les options sous forme de chaîne JSON. Selon le dialogue : `title`, `initialDirectory`, `initialFileName`, `defaultExtension`, `multiSelect` et jusqu’à 32 filtres avec `name` et `pattern`. Statuts : `ok`, `cancelled`, `error` (avec `code`, `hresult` et `message`). Les dialogues sélectionnent seulement des chemins.

- [`MsgBox`](#api-msgbox) — Passez une chaîne de messages pour afficher une boîte de messages classique. Il n'y a pas de valeur de retour.
- [`AskYesNo`](#api-askyesno) — Passe une série de questions. Retourne `true` uniquement si l'utilisateur choisit Oui.
- [`InputBox`](#api-inputbox) — Passer les chaînes de prompt, titre et valeur initiale. Retourne le texte entré ou une chaîne vide à l'annulation. Vérifiez `GetModalResult()` pour distinguer les entrées vides de l'annulation.
- [`GetModalResult`](#api-getmodalresult) — Renvoie le résultat numérique du dialogue de saisie classique : généralement `6` pour la confirmation et `2` pour l’annulation.
- [`SelectOpenFile`](#api-selectopenfile) — Attend une chaîne d’options JSON. Renvoie `path` pour un fichier existant ou `paths` si `multiSelect:true`.
- [`SelectSaveFile`](#api-selectsavefile) — Attend une chaîne d’options JSON et renvoie le chemin cible `path`. Windows demande confirmation avant le remplacement d’un fichier existant. Ce dialogue ne permet pas la sélection multiple et n’écrit aucune donnée.
- [`SelectFolder`](#api-selectfolder) — Attend une chaîne d’options JSON sans filtre de fichier. Renvoie `path` ou `paths` pour des dossiers existants.
- [`SelectFile`](#api-selectfile) — Sélectionne un fichier existant.
- [`SelectFiles`](#api-selectfiles) — Sélectionne plusieurs fichiers. `new VBArray(value).toArray()`.
- [`InputBoxEx`](#api-inputboxex) — Passer une chaîne JSON contenant des champs de chaîne optionnels `title`, `prompt` et `value`. Retourne JSON avec `accepted` et `value` à l'achèvement normal, ou un objet d'erreur. Le résultat modal hérité est inchangé.
- [`ShowMessage`](#api-showmessage) — Passez le message, le titre, la disposition des boutons et les chaînes d'icônes. Retourne JSON avec `status` et le `button` sélectionné.
- [`SelectFromList`](#api-selectfromlist) — Passer une chaîne d'objets d'options JSON avec des éléments et leurs identifiants. Retourne un résultat JSON avec `selectedId` sur succès.
- [`SelectMultipleFromList`](#api-selectmultiplefromlist) — Passer une chaîne d'objets d'options JSON avec des éléments et leurs identifiants. Retourne un résultat JSON avec un tableau `selectedIds` éventuellement vide sur succès.
- [`ChooseColor`](#api-choosecolor) — Ouvre le sélecteur avec la couleur initiale indiquée. Renvoie un résultat JSON avec la couleur `#RRGGBB` ou le statut d’annulation ou d’erreur.

<a id="fr-fr-legacy-category:presse-papiers"></a>

- [`GetClipboardText`](#api-getclipboardtext) — Retourne le texte ordinaire Unicode, ou une chaîne vide quand aucun format de texte ordinaire n'est disponible.
- [`SetClipboardText`](#api-setclipboardtext) — Passer le texte Unicode à publier. Retourne `true` sur le succès et soulève une erreur COM sur l'échec.
- [`GetClipboardHtml`](#api-getclipboardhtml) — Retourne un fragment HTML désinfecté comme une chaîne, ou une chaîne vide quand aucun HTML utilisable est disponible.
- [`SetClipboardHtml`](#api-setclipboardhtml) — Nettoie le fragment HTML et le place dans le presse-papiers avec sa version en texte brut. Renvoie `true` en cas de réussite.

<a id="fr-fr-legacy-category:métadonnées-du-livre-et-genres"></a>

- [`GenrePopup`](#api-genrepopup) — Passez l'élément MSHTML et les coordonnées de l'écran en pixels. Retourne l'identifiant de genre choisi, ou `null` à l'annulation.
- [`GetExtendedStyle`](#api-getextendedstyle) — Passez l'identifiant de l'élément comme une chaîne. Retourne si son style étendu est activé.
- [`DescShowElement`](#api-descshowelement) — Modifie le réglage de visibilité de l’élément de description désigné par son identifiant.
- [`DescShowMenu`](#api-descshowmenu) — Passez l'élément bouton de menu et les coordonnées de l'écran en pixels. Retourne l'ID de l'élément choisi ou un résultat vide.

<a id="fr-fr-legacy-category:barre-détat-progression-et-annulation"></a>

- [`SetStatusBarText`](#api-setstatusbartext) — Passez une chaîne pour définir le message classique de la barre d'état. Il n'y a pas de valeur de retour.
- [`BeginProgress`](#api-beginprogress) — Ouvre une fenêtre de progression avec un titre et une valeur maximale. Renvoie un jeton.
- [`SetProgress`](#api-setprogress) — Passez le jeton de progression, la valeur numérique et la chaîne de message. Retourne `true` sur le succès.
- [`IsProgressCancelled`](#api-isprogresscancelled) — Indique, à partir du jeton de progression, si l’utilisateur a annulé l’opération.
- [`EndProgress`](#api-endprogress) — Ferme la fenêtre de progression à l’aide du jeton et renvoie `true`.
- [`PushStatusBarText`](#api-pushstatusbartext) — Passez une chaîne pour l'afficher sur la pile d'état du script actif. Retourne un jeton pour l'avoir fait exploser.
- [`PopStatusBarText`](#api-popstatusbartext) — Passe le jeton pour l'entrée supérieure. Retourne `true`; un jeton invalide ou hors commande provoque une erreur COM.
- [`ClearStatusBarText`](#api-clearstatusbartext) — Vide la pile des messages de la barre d’état du script en cours et renvoie `true`.

<a id="fr-fr-legacy-category:pièces-jointes-fichiers-texte-et-chemins"></a>

Les fichiers texte acceptent `utf-8`, `utf-8-bom`, `utf-16le` et `windows-1251`. Taille maximale : 8 Mio. Les chemins relatifs partent du répertoire de travail de l’éditeur. Pour le répertoire du script, utilisez `GetCurrentScriptDirectory()`.

- [`GetBinarySize`](#api-getbinarysize) — Passez les données de Base64 comme une chaîne. Retourne la taille décodée en octets.
- [`SaveBinary`](#api-savebinary) — Passer la destination, les données Base64 et l'option Boolean. Retourne `true` après une écriture complète ou `false` sur l'annulation ou l'échec.
- [`GetImageDimsByPath`](#api-getimagedimsbypath) — Passez par un chemin d'image. Retourne une chaîne de dimensions telle que `640x480`, ou une chaîne vide sur erreur.
- [`GetImageDimsByData`](#api-getimagedimsbydata) — Passer les données d'image acceptées par la méthode COM. Retourne des dimensions telles que `640x480`, ou une chaîne vide sur erreur.
- [`GetBinaryInfo`](#api-getbinaryinfo) — Renvoie les propriétés de la pièce jointe au format JSON. Le champ `size` donne sa taille en octets.
- [`GenerateUniqueBinaryId`](#api-generateuniquebinaryid) — Normalise le nom souhaité et renvoie un identifiant de pièce jointe disponible, avec un suffixe en cas de conflit.
- [`AddBinaryFromFile`](#api-addbinaryfromfile) — Ajoute une pièce jointe à partir d’un fichier. Accepte un identifiant souhaité et un type MIME facultatif. Renvoie l’identifiant attribué.
- [`ReplaceBinaryFromFile`](#api-replacebinaryfromfile) — Remplace le contenu de la pièce jointe désignée par son identifiant. Le type MIME est facultatif. Renvoie `true` en cas de réussite.
- [`RemoveBinary`](#api-removebinary) — Supprime la pièce jointe désignée par son identifiant. Par défaut, `removeReferences` vaut `false`. Un identifiant inconnu ou des références impossibles à supprimer sans risque provoquent une erreur COM.
- [`SaveAllBinaries`](#api-saveallbinaries) — Passer un répertoire de sortie et optionnellement la politique de suppression. Retourne JSON avec le compte `saved`, `skipped`, `errors` et les résultats par objet.
- [`ReadTextFile`](#api-readtextfile) — Passer un chemin de fichier et optionnellement le codage. Retourne le texte. En cas d'omission, la détection BOM est utilisée et les fichiers sans BOM sont lues comme UTF-8.
- [`WriteTextFile`](#api-writetextfile) — Passez le chemin, le texte et le codage optionnel. Remplace un fichier existant et renvoie `true` sur succès. Le répertoire parent doit exister.
- [`WriteTextFileEx`](#api-writetextfileex) — Attend le chemin, le texte, le booléen `overwrite` et éventuellement l’encodage. Renvoie `true` après l’écriture. Avec `overwrite:false`, un fichier existant ou créé simultanément provoque une erreur COM.
- [`FileExists`](#api-fileexists) — Passez par un chemin. Retourne s'il s'agit d'un fichier existant accessible.
- [`DirectoryExists`](#api-directoryexists) — Passez par un chemin. Retourne s'il s'agit d'un répertoire existant accessible.
- [`CreateDirectory`](#api-createdirectory) — Passez le chemin de l'annuaire demandé. Crée des annuaires manquants et renvoie `true` si le répertoire existe ou est créé avec succès.
- [`CombinePath`](#api-combinepath) — Passez un répertoire et un nom de fichier ou un chemin relatif. Retourne la chaîne de cheminement résultante.
- [`GetFileName`](#api-getfilename) — Renvoie le dernier composant du chemin fourni.
- [`GetDirectoryName`](#api-getdirectoryname) — Passez une chaîne de chemin. Retourne la partie du répertoire, ou une chaîne vide si aucune.
- [`GetExtension`](#api-getextension) — Passez une chaîne de chemin. Retourne l'extension avec son point, ou une chaîne vide si elle est absente.
- [`GetTempDirectory`](#api-gettempdirectory) — Retourne le répertoire temporaire de Windows avec un séparateur à la traîne.
- [`GetTempFileName`](#api-gettempfilename) — En option, passez un préfixe et une extension. Retourne le nom absolu d'un fichier unique nouvellement créé. Le script est responsable de la supprimer.

<a id="fr-fr-legacy-category:paramètres-du-script"></a>

- [`GetScriptSetting`](#api-getscriptsetting) — Renvoie le paramètre enregistré pour la clé chaîne ou la valeur par défaut fournie.
- [`SetScriptSetting`](#api-setscriptsetting) — Passez une clé de chaîne et une valeur prise en charge. Retourne `true` après l'écriture atomique ou `false` sur une défaillance d'accès ou de limite de taille.
- [`RemoveScriptSetting`](#api-removescriptsetting) — Passe-moi une clé à cordes. Retourne un Boolean indiquant le succès; la clé peut déjà être absente.
- [`ClearScriptSettings`](#api-clearscriptsettings) — Supprime les paramètres appartenant à ce script et renvoie un Boolean indiquant le succès.

<a id="fr-fr-legacy-category:diagnostic-journalisation-et-localisation"></a>

- [`IsDiagnosticTraceEnabled`](#api-isdiagnostictraceenabled) — Retourne l'état booléen de la traçabilité diagnostique.
- [`TraceScript`](#api-tracescript) — Donnez-moi un code de diagnostic et un message. Écrit pour le suivi lorsque c'est possible. Il n'y a pas de valeur de retour.
- [`GetLocalizedString`](#api-getlocalizedstring) — Passe-moi une clé à cordes. Retourne la chaîne localisée correspondante.
- [`LogMessage`](#api-logmessage) — Consigne un message au niveau indiqué. Renvoie `false` si la journalisation est désactivée ou si la limite est atteinte.
- [`GetLastScriptingError`](#api-getlastscriptingerror) — Retour JSON avec `schemaVersion` et `hasError`, plus `method`, `hresult`, `code` et `message` quand une erreur a été enregistrée. Les résultats ordinaires de `false` ne le définissent pas.
- [`ClearLastScriptingError`](#api-clearlastscriptingerror) — Efface la dernière erreur API du script actuel et renvoie `true`.

<a id="fr-fr-legacy-category:api-160--automatisation-des-documents"></a>

- [`OpenDocument`](#api-opendocument) — Ouvre un livre FB2 ou FBD de façon synchrone.

Voir aussi · [`NewDocument()`](#api-newdocument), [`CloseCurrentDocument()`](#api-closecurrentdocument), [`RunDocumentScript()`](#api-rundocumentscript), [`RunDocumentScriptEx()`](#api-rundocumentscriptex).

- [`CloseCurrentDocument`](#api-closecurrentdocument) — Ferme le livre courant.
- [`CloseDocument`](#api-closedocument) — Ouvre un livre vierge sans titre et poursuit le script.
- [`NewDocument`](#api-newdocument) — Crée un livre vierge à partir du modèle FB2 initial.

Voir aussi · [`OpenDocument()`](#api-opendocument), [`CloseCurrentDocument()`](#api-closecurrentdocument), [`ExitApplication()`](#api-exitapplication).

- [`IsDocumentOpen`](#api-isdocumentopen) — Indique si un livre est ouvert.
- [`ExitApplication`](#api-exitapplication) — Planifie la fermeture normale de l’éditeur.
- [`GetXML`](#api-getxml) — Renvoie le XML courant complet.

Voir aussi · [`GetXMLDocument()`](#api-getxmldocument), [`GetSourceText()`](#api-getsourcetext), [`SerializeCurrentDocument()`](#api-serializecurrentdocument), [`SetXML()`](#api-setxml).

- [`GetXMLDocument`](#api-getxmldocument) — Renvoie un DOM XML MSXML 6 indépendant.

Voir aussi · [`GetXML()`](#api-getxml), [`SetXMLDocument()`](#api-setxmldocument), [`ValidateXMLDocument()`](#api-validatexmldocument), [`GetSourceText()`](#api-getsourcetext).

- [`SetXML`](#api-setxml) — Applique une chaîne XML au livre courant.

Voir aussi · [`SetXMLDocument()`](#api-setxmldocument), [`ApplySourceText()`](#api-applysourcetext), [`ValidateXML()`](#api-validatexml), [`GetXML()`](#api-getxml).

- [`SetXMLDocument`](#api-setxmldocument) — Applique un DOM XML au livre courant.

Voir aussi · [`GetXMLDocument()`](#api-getxmldocument), [`SetXML()`](#api-setxml), [`ApplySourceText()`](#api-applysourcetext), [`ValidateXMLDocument()`](#api-validatexmldocument).

- [`ValidateXML`](#api-validatexml) — Valide une chaîne XML selon les règles FB2.

Voir aussi · [`ValidateXMLDocument()`](#api-validatexmldocument), [`ValidateDocument()`](#api-validatedocument), [`ValidateSourceText()`](#api-validatesourcetext), [`SetXML()`](#api-setxml).

- [`ValidateXMLDocument`](#api-validatexmldocument) — Valide un DOM XML selon les règles FB2.

Voir aussi · [`ValidateXML()`](#api-validatexml), [`ValidateDocument()`](#api-validatedocument), [`GetXMLDocument()`](#api-getxmldocument), [`SetXMLDocument()`](#api-setxmldocument).

- [`ValidateDocument`](#api-validatedocument) — Valide le livre courant.

Voir aussi · [`ValidateCurrentDocument()`](#api-validatecurrentdocument), [`ValidateXML()`](#api-validatexml), [`ValidateXMLDocument()`](#api-validatexmldocument), [`GetLastSourceDiagnostic()`](#api-getlastsourcediagnostic).

- [`SaveDocument`](#api-savedocument) — Enregistre le livre courant.

Voir aussi · [`SaveCurrentDocument()`](#api-savecurrentdocument), [`SaveDocumentAs()`](#api-savedocumentas), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveDocumentAs`](#api-savedocumentas) — Enregistre le livre à un nouvel emplacement.

Voir aussi · [`SaveCurrentDocumentAs()`](#api-savecurrentdocumentas), [`SaveDocument()`](#api-savedocument), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`GetDocumentEncoding`](#api-getdocumentencoding) — Renvoie l’encodage d’enregistrement.

Voir aussi · [`SetDocumentEncoding()`](#api-setdocumentencoding), [`GetXML()`](#api-getxml).

- [`SetDocumentEncoding`](#api-setdocumentencoding) — Définit l’encodage d’enregistrement.

Voir aussi · [`GetDocumentEncoding()`](#api-getdocumentencoding), [`SetXML()`](#api-setxml).

- [`RunDocumentScript`](#api-rundocumentscript) — Exécute un script ordinaire sur le livre courant.
- [`ListFiles`](#api-listfiles) — Liste les fichiers.
- [`ListDirectories`](#api-listdirectories) — Liste les dossiers.
- [`CopyFile`](#api-copyfile) — Copie un fichier.
- [`MoveFile`](#api-movefile) — Déplace ou renomme un fichier.
- [`GetFileInfo`](#api-getfileinfo) — Lit les informations sur un fichier.
- [`GetFileHash`](#api-getfilehash) — Calcule l’empreinte du contenu d’un fichier.
- [`AreSameFile`](#api-aresamefile) — Vérifie si deux chemins désignent le même fichier physique.
- [`AreSameDirectory`](#api-aresamedirectory) — Vérifie si deux chemins désignent le même dossier physique.
- [`ListScripts`](#api-listscripts) — Liste les scripts enregistrés et leur compatibilité avec le traitement par lots.
- [`GetScriptInfo`](#api-getscriptinfo) — Lit les informations d’un script et sa révision vérifiée pour le traitement par lots.
- [`SetCurrentViewMode`](#api-setcurrentviewmode) — Change le mode d’affichage de l’éditeur.
- [`GetDocumentInfo`](#api-getdocumentinfo) — Lit l’état du livre courant.
- [`GetDocumentLocation`](#api-getdocumentlocation) — Lit l’emplacement du livre courant.
- [`CanUndo`](#api-canundo) — Vérifie si une action peut être annulée.
- [`CanRedo`](#api-canredo) — Vérifie si une action annulée peut être rétablie.
- [`Undo`](#api-undo) — Annule une action dans l’éditeur.
- [`Redo`](#api-redo) — Rétablit une action annulée dans l’éditeur.
- [`RunDocumentScriptEx`](#api-rundocumentscriptex) — Exécute un script de document avec des arguments et vérifie les conditions d’exécution sans dialogue. Avec `collectMessages:true`, les chaînes de `MsgBox` sont renvoyées dans le tableau `messages`. Les autres dialogues restent disponibles. Incompatible avec `interactive:false`.
- [`IsBatchMode`](#api-isbatchmode) — Vérifie si le contexte d’exécution est celui d’un traitement par lots.
- [`GetScriptArguments`](#api-getscriptarguments) — Lit les arguments de l’exécution en cours.
- [`SetScriptResult`](#api-setscriptresult) — Renvoie un résultat au script appelant.
- [`GetDocumentStatistics`](#api-getdocumentstatistics) — Compte les mots, caractères, paragraphes, chapitres, sections, images, notes, commentaires, liens et éléments joints.
- [`GetBookMetadata`](#api-getbookmetadata) — Lit les métadonnées du livre, y compris les séries imbriquées et le XML de l’annotation.
- [`InspectDocumentFile`](#api-inspectdocumentfile) — Analyse un fichier FB2 ou FBD sans l’ouvrir dans l’éditeur.
- [`GetDocumentOutline`](#api-getdocumentoutline) — Liste les sections dans l’ordre du document.
- [`GetDocumentLinks`](#api-getdocumentlinks) — Liste les liens et les références aux images.
- [`FindBrokenLinks`](#api-findbrokenlinks) — Repère les liens rompus.
- [`FindDuplicateIds`](#api-findduplicateids) — Repère les identifiants en double.
- [`FindUnreferencedBinaries`](#api-findunreferencedbinaries) — Repère les éléments joints dépourvus de références internes.
- [`GetNotes`](#api-getnotes) — Renvoie les notes et commentaires, le nombre de références et les diagnostics.
- [`ListBinaries`](#api-listbinaries) — Liste les pièces jointes binaires.
- [`GetBinaryReferences`](#api-getbinaryreferences) — Repère les endroits où une pièce jointe est utilisée.
- [`GetBinaryHash`](#api-getbinaryhash) — Calcule le SHA-256 d’une pièce jointe.
- [`FindDuplicateBinaries`](#api-findduplicatebinaries) — Regroupe les pièces jointes dont les octets sont identiques.
- [`GetCoverImage`](#api-getcoverimage) — Liste les images désignées comme couvertures.
- [`FindText`](#api-findtext) — Sélectionne la correspondance la plus proche.
- [`FindAllText`](#api-findalltext) — Renvoie le texte des correspondances.
- [`ReplaceText`](#api-replacetext) — Remplace la correspondance la plus proche ou vérifie le remplacement au préalable.
- [`ReplaceAllText`](#api-replacealltext) — Remplace les correspondances dans la zone demandée ou vérifie la faisabilité de l’opération entière.
- [`CountMatches`](#api-countmatches) — Compte les correspondances.
- [`GoToElement`](#api-gotoelement) — Accède à un élément FB2 par son identifiant.
- [`GoToSourcePosition`](#api-gotosourceposition) — Place le curseur à une position dans le XML.
- [`SelectElement`](#api-selectelement) — Sélectionne le texte d’un élément du DOM.
- [`SetBookMetadata`](#api-setbookmetadata) — Met à jour les champs fournis en conservant les séries imbriquées et le XML de l’annotation.
- [`RenameElementId`](#api-renameelementid) — Renomme un identifiant unique et met à jour les références internes.
- [`GenerateUniqueElementId`](#api-generateuniqueelementid) — Trouve un identifiant XML inutilisé.
- [`RenumberNotes`](#api-renumbernotes) — Renumérote les repères numériques des notes ou des commentaires.
- [`GetImportFormats`](#api-getimportformats) — Liste les formats d’importation disponibles.
- [`GetExportFormats`](#api-getexportformats) — Liste les formats d’exportation disponibles.
- [`ImportDocument`](#api-importdocument) — Importe un livre dans l’éditeur.
- [`ExportDocument`](#api-exportdocument) — Exporte un instantané du livre courant.
- [`ConvertFile`](#api-convertfile) — Convertit un fichier sans l’ouvrir dans l’éditeur.
- [`NormalizeDocumentStructure`](#api-normalizedocumentstructure) — Repère ou supprime les sections vides.
- [`MergeSections`](#api-mergesections) — Fusionne des sections voisines ayant le même parent. En mode Source, passez uniquement les identifiants des sections sous forme de chaînes. Les vues Corps et Description acceptent aussi les éléments MSHTML dotés d’un identifiant.
- [`RenameBinary`](#api-renamebinary) — Renomme une pièce jointe et met à jour ses références.
- [`SetCoverImage`](#api-setcoverimage) — Attribue une image à la couverture.
- [`RemoveCoverImage`](#api-removecoverimage) — Retire les attributions d’images de couverture.
- [`ShowForm`](#api-showform) — Affiche un formulaire et renvoie les valeurs saisies.
- [`ShowTable`](#api-showtable) — Affiche un rapport sous forme de tableau triable.
- [`ShowTextReport`](#api-showtextreport) — Affiche un rapport textuel avec recherche.
- [`ShowPreview`](#api-showpreview) — Compare les lignes, compte les changements et permet de replier les passages inchangés.

<!-- scripting-api-es-ES -->

<a id="reference-es-es"></a>

# Referencia de la API de scripts de usuario

La API 1.6.0 está disponible como `window.external` en Microsoft JScript/MSHTML. Ofrece 121 nombres públicos: 25 de FBE clásico 2.7.9, 10 añadidos a la interfaz COM tipada de FBE Next y 86 en el despachador ampliado.

Antes de llamar a una extensión, comprueba `HasScriptingMethod(name)`. Los argumentos son posicionales. Guarda cada ejemplo con `function Run()` en un archivo JS independiente.

Un .js ordinario se ejecuta en el MSHTML del libro abierto. Un .batch.js se ejecuta en un contexto JScript separado. Ambos llaman a la API del editor mediante window.external.

<a id="es-es-batch-script-examples"></a>

## Ejemplos de scripts por lotes (.batch.js)

Estos ejemplos combinan métodos de la Scripting API para procesar libros y archivos y generar informes. Un script por lotes (.batch.js) también puede ejecutar scripts de usuario ordinarios. Copia un ejemplo, adapta las rutas absolutas, guarda el archivo en UTF-8 en la carpeta de scripts de usuario y ejecútalo desde el menú Scripts.

<a id="es-es-batch-example-library"></a>

### Auditar una biblioteca

<!-- batch-example-code -->

<a id="es-es-batch-example-attachments"></a>

### Auditar los adjuntos

<!-- batch-example-code -->

<a id="es-es-batch-example-structure"></a>

### Comprobar la estructura y las notas

<!-- batch-example-code -->

<a id="es-es-batch-example-replace"></a>

### Previsualizar un reemplazo masivo

<!-- batch-example-code -->

<a id="es-es-batch-example-convert"></a>

### Convertir una carpeta

<!-- batch-example-code -->

<a id="es-es-batch-example-form"></a>

### Formulario de parámetros e informe

<!-- batch-example-code -->

<a id="es-es-practical-api-examples"></a>

## Ejemplos prácticos de uso de la API

Los scripts ordinarios trabajan con el libro abierto y los scripts por lotes procesan varios libros. Los ejemplos completos explican la ejecución, el resultado esperado y las limitaciones.

- Procesar libros por lotes ([ruso](#practical-api-batch-ui) · [inglés](#en-practical-api-batch-ui))
- Formulario de parámetros ([ruso](#practical-api-form) · [inglés](#en-practical-api-form))
- Informe tabular ([ruso](#practical-api-table) · [inglés](#en-practical-api-table))
- Vista previa de cambios ([ruso](#practical-api-preview) · [inglés](#en-practical-api-preview))
- Informe de texto ([ruso](#practical-api-text) · [inglés](#en-practical-api-text))
- Confirmar un cambio ([ruso](#practical-api-confirm) · [inglés](#en-practical-api-confirm))

<a id="es-es-fbe-286-compatibility"></a>

## Compatibilidad con la API de FBE 2.8.6

Los nombres comunes facilitan la migración. Compruebe los argumentos, el resultado y el modo del editor. El comportamiento de FBE 2.8.6 no se ha verificado directamente.

| Método de FBE 2.8.6 | Categoría | Implementación en FBE Next |
| --- | --- | --- |
| [`GetXMLDocument()`](#api-getxmldocument) | Mismo nombre con comportamiento adicional | DOM de MSXML 6 independiente a partir de una instantánea XML. |
| [`GetXML()`](#api-getxml) | Mismo nombre con comportamiento adicional | Texto fuente con ajuste de la codificación en la declaración. ([`GetSourceText`](#api-getsourcetext)) |
| [`SetXMLDocument(doc)`](#api-setxmldocument) | Mismo nombre con comportamiento adicional | Valida el DOM y aplica el XML con un nombre de deshacer opcional. |
| [`SetXML(xml)`](#api-setxml) | Mismo nombre con comportamiento adicional | Valida y aplica la cadena XML con un nombre de deshacer opcional. ([`ApplySourceText`](#api-applysourcetext)) |
| [`SaveDocument()`](#api-savedocument) | Envoltorio de compatibilidad | Guarda el libro actual mediante el mecanismo común. ([`SaveCurrentDocument`](#api-savecurrentdocument)) |
| [`SaveDocumentAs(path)`](#api-savedocumentas) | Mismo nombre con comportamiento adicional | Guarda en una ruta nueva. Sobrescribir requiere permiso explícito. ([`SaveCurrentDocumentAs`](#api-savecurrentdocumentas)) |
| [`SaveDocumentCopy(path)`](#api-savedocumentcopy) | Método existente de FBE Next | Escribe una copia independiente, sin sobrescribir de forma predeterminada. |
| [`OpenDocument(path)`](#api-opendocument) | Implementación independiente | Abre un libro desde un controlador `.batch.js` y gestiona los cambios sin guardar. |
| [`NewDocument()`](#api-newdocument) | Implementación independiente | Crea un documento limpio sin ruta desde un controlador `.batch.js`. |
| [`ValidateDocument()`](#api-validatedocument) | Envoltorio de compatibilidad | Devuelve un booleano al validar el libro actual. ([`ValidateCurrentDocument`](#api-validatecurrentdocument)) |
| [`ValidateXMLDocument(doc)`](#api-validatexmldocument) | Implementación independiente | Valida el DOM suministrado con el validador de FB2. |
| [`ValidateXML(xml)`](#api-validatexml) | Implementación independiente | Valida la cadena suministrada con el validador de FB2. |
| [`IsDocumentModified()`](#api-isdocumentmodified) | Método existente de FBE Next | Indica si hay cambios sin guardar. |
| [`GetDocumentEncoding()`](#api-getdocumentencoding) | Implementación independiente | Codificación de guardado o declaración en el modo Código. |
| [`SetDocumentEncoding(encoding)`](#api-setdocumentencoding) | Implementación independiente | Comprueba y establece la codificación. |
| [`SelectFolder()`](#api-selectfolder) | Sí | Selecciona una carpeta existente. |
| [`SelectFile()`](#api-selectfile) | Sí | Selecciona un archivo existente. |
| [`SelectSaveFile()`](#api-selectsavefile) | Sí | Elige una ruta y pide confirmación antes de reemplazar un archivo. |
| [`CloseDocument()`](#api-closedocument) | Sí | Abre un libro nuevo sin título y continúa el script. |

Añada `"executionMode":"classic-286"` a la Script Card del `.js` de control. Los comandos clásicos de edición y guardado no devuelven un valor y lanzan una excepción si fallan. La validación devuelve `true` o lanza una excepción. Los diálogos posicionales devuelven una ruta o una cadena vacía. Una cadena con un objeto JSON en `SelectFolder` o `SelectSaveFile` usa el contrato de Next.

[Contratos y ejemplo en ruso](#fbe-286-compatibility) · [Contratos y ejemplo en inglés](#en-fbe-286-compatibility)

## Referencia de métodos

<a id="es-es-legacy-category:versión-de-la-api-y-entorno-del-script"></a>

- [`GetScriptingApiVersion`](#api-getscriptingapiversion) — Retorna la versión de la API de scripting como una cadena, actualmente `"1.6.0"`.
- [`HasScriptingMethod`](#api-hasscriptingmethod) — Recibe el nombre de un método público como cadena. Devuelve `true` si el editor ofrece el método, o `false` en caso contrario.
- [`GetScriptingCapabilities`](#api-getscriptingcapabilities) — Devuelve un objeto JSON con `schemaVersion`, `apiVersion` e indicadores de las funciones disponibles.
- [`GetCurrentScriptPath`](#api-getcurrentscriptpath) — Retorna el camino absoluto del script activo, o una cadena vacía fuera de un contexto de script.
- [`GetCurrentScriptDirectory`](#api-getcurrentscriptdirectory) — Devuelve el directorio del script en ejecución con el separador final o una cadena vacía si no hay contexto de ejecución.
- [`GetCurrentScriptName`](#api-getcurrentscriptname) — Retorna el nombre de la pantalla de script activo, o una cadena vacía fuera de un contexto de script.
- [`GetCurrentScriptId`](#api-getcurrentscriptid) — Retorna el UID del script registrado, o una cadena vacía para un script no registrado o contexto ausente.
- [`GetScriptsRootDirectory`](#api-getscriptsrootdirectory) — Retorna la raíz absoluta bajo la cual el editor descubre los scripts.
- [`GetInterfaceLanguage`](#api-getinterfacelanguage) — Devuelve el código de idioma de la interfaz, por ejemplo `es-ES`.
- [`GetCurrentViewMode`](#api-getcurrentviewmode) — Devuelve `design`, `description` o `source`. Si no hay ningún libro abierto, devuelve la cadena vacía `""`. Usa `IsDocumentOpen()` para comprobar si hay un libro abierto.
- [`IsDocumentModified`](#api-isdocumentmodified) — Retorna si el documento abierto tiene cambios no guardados.

Véase también · [`SaveDocument()`](#api-savedocument), [`GetDocumentInfo()`](#api-getdocumentinfo).


<a id="es-es-legacy-category:rutas-del-documento-y-entorno"></a>

- [`GetDocumentFilePath`](#api-getdocumentfilepath) — Retorna la trayectoria de documento corriente normalizada. Documentos no guardados o un camino que no puede ser normalizado producen una cadena vacía.
- [`GetDocumentFileName`](#api-getdocumentfilename) — Retorna el nombre de archivo del documento actual, o una cadena vacía antes del primer almacenamiento.
- [`GetDocumentDirectory`](#api-getdocumentdirectory) — Devuelve el directorio del libro sin separador final, salvo en la raíz de la unidad. Si la ruta no está disponible, devuelve una cadena vacía.
- [`GetStylePath`](#api-getstylepath) — Retorna el camino absoluto al directorio de estilos del editor.
- [`GetProgramVersion`](#api-getprogramversion) — Devuelve la versión de la aplicación como cadena. Para obtener la versión de la API, use `GetScriptingApiVersion()`.
- [`GetUUID`](#api-getuuid) — Genera un UUID y lo devuelve como cadena en mayúsculas sin llaves.
- [`GetNBSP`](#api-getnbsp) — Devuelve el espacio de no separación U+00A0 con cualquier marcador visual.
- [`IsFastMode`](#api-isfastmode) — Retorna si el editor está en modo rápido.
- [`GetViewWidth`](#api-getviewwidth) — Retorna el ancho de la vista en píxeles.
- [`GetViewHeight`](#api-getviewheight) — Retorna la altura de la vista en píxeles.

<a id="es-es-legacy-category:edición-del-dom-deshacer-y-código-xml"></a>

- [`BeginUndoUnit`](#api-beginundounit) — Abre un grupo con nombre en el historial de deshacer del DOM visual del documento MSHTML indicado. El grupo no incluye los cambios de Scintilla en la vista Código.
- [`EndUndoUnit`](#api-endundounit) — Cierra el grupo del historial del DOM visual del mismo documento MSHTML. Normalmente se llama en `finally`. No afecta al historial de Scintilla.
- [`inflateBlock`](#api-inflateblock) — Leer o configurar la propiedad indexada booleana para un elemento párrafo. Por ejemplo, asignar `window.external.inflateBlock(element) = true` en Microsoft JScript.
- [`InflateParagraphs`](#api-inflateparagraphs) — Hace visibles los párrafos vacíos del elemento MSHTML indicado.
- [`SetStyleEx`](#api-setstyleex) — Pasar el documento MSHTML, el elemento objetivo y el nombre de estilo para aplicar el estilo extendido del editor. No hay valor de retorno.
- [`BeginDocumentUpdate`](#api-begindocumentupdate) — Pasar una etiqueta Undo y JSON `{}` o `{"suspendRedraw":true}`. Retorna un token para la edición de grupos. Esto no revertirá los cambios si se produce una excepción.
- [`EndDocumentUpdate`](#api-enddocumentupdate) — Pasa el token devuelto por `BeginDocumentUpdate`. Cierra el grupo más íntimo y devuelve `true` al éxito.
- [`GetSourceText`](#api-getsourcetext) — Retorna el XML completo FB2/FBD como una cadena.

Véase también · [`GetXML()`](#api-getxml), [`GetXMLDocument()`](#api-getxmldocument), [`ApplySourceText()`](#api-applysourcetext), [`SerializeCurrentDocument()`](#api-serializecurrentdocument).

- [`ValidateSourceText`](#api-validatesourcetext) — Pasar el candidato XML como una cadena. Retorna si el XML pasa la validación, con detalles disponibles a través de `GetLastSourceDiagnostic()`.

Véase también · [`ValidateXML()`](#api-validatexml), [`ValidateCurrentDocument()`](#api-validatecurrentdocument), [`SetXML()`](#api-setxml).

- [`GetLastSourceDiagnostic`](#api-getlastsourcediagnostic) — Devuelve el diagnóstico de la última operación XML en JSON con `valid`, `message`, `line` y `column`.
- [`ApplySourceText`](#api-applysourcetext) — Aplica el texto XML al libro con una etiqueta para deshacer la operación. Cierre antes los grupos abiertos con `BeginDocumentUpdate`.

Véase también · [`SetXML()`](#api-setxml), [`SetXMLDocument()`](#api-setxmldocument), [`GetSourceText()`](#api-getsourcetext), [`ValidateSourceText()`](#api-validatesourcetext).

- [`ValidateCurrentDocument`](#api-validatecurrentdocument) — Pasar una cadena de opciones JSON, típicamente `{}`. Retorna JSON con `status`, `valid`, `diagnosticsComplete`, `errors` y `warnings` sin modificar el libro.

Véase también · [`ValidateDocument()`](#api-validatedocument), [`ValidateXML()`](#api-validatexml), [`ValidateXMLDocument()`](#api-validatexmldocument).


<a id="es-es-legacy-category:guardado-y-serialización"></a>

«Guardar» y «Guardar como» actualizan la ruta o el punto de guardado tras completarse y rechazan cambios de código no aplicados. Las copias y la serialización leen el código actual sin cambiar el libro, el historial, la selección ni la codificación. Hace falta un documento y un script activos. Cierra los grupos de deshacer antes de llamar.

- [`SaveCurrentDocument`](#api-savecurrentdocument) — Devuelve `true` después de guardar un libro que ya tiene nombre de archivo. Para un libro nuevo se requiere «Guardar como». Un cambio externo provoca `document-modified-externally`. Se pueden actualizar entradas ZIP. No se puede volver a escribir en archivos RAR.

Véase también · [`SaveDocument()`](#api-savedocument), [`SaveCurrentDocumentAs()`](#api-savecurrentdocumentas), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveCurrentDocumentAs`](#api-savecurrentdocumentas) — Recibe una ruta absoluta `.fb2` o `.fbd` y el booleano `overwrite`. Devuelve `true` después de escribir y actualizar la ruta actual. Con `overwrite:false` se conserva el archivo existente.

Véase también · [`SaveDocumentAs()`](#api-savedocumentas), [`SaveCurrentDocument()`](#api-savecurrentdocument), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveDocumentCopy`](#api-savedocumentcopy) — Recibe una ruta absoluta `.fb2` o `.fbd` y el booleano `overwrite`. Devuelve `true` después de escribir la copia independiente. El archivo actual, sus alias y los contenedores de archivos comprimidos quedan excluidos como destino.

Véase también · [`SaveDocument()`](#api-savedocument), [`SaveDocumentAs()`](#api-savedocumentas), [`SaveSerializedDocumentCopy()`](#api-saveserializeddocumentcopy).

- [`SerializeCurrentDocument`](#api-serializecurrentdocument) — Devuelve el XML completo FB2/FBD como cadena JScript en UTF-16. Un XML de origen inválido o un resultado que supere el límite de tamaño provoca un error COM.

Véase también · [`GetXML()`](#api-getxml), [`GetSourceText()`](#api-getsourcetext), [`SaveSerializedDocumentCopy()`](#api-saveserializeddocumentcopy).

- [`SaveSerializedDocumentCopy`](#api-saveserializeddocumentcopy) — Recibe una ruta absoluta y una cadena con un objeto JSON. `format` y `encoding` eligen el formato y la codificación. El booleano `overwrite` permite sustituir el archivo. Los valores predeterminados son `current`, `current` y `false`. El formato debe coincidir con la extensión. Devuelve `true` al escribir la copia. `format`: `current`, `fb2`, `fbd`. `encoding`: `current`, `utf-8`.

<a id="es-es-legacy-category:selección-y-marcadores"></a>

- [`CreateSelectionBookmark`](#api-createselectionbookmark) — Retorna un token opaco para la selección actual. El token pertenece a esta invocación de guión.
- [`RestoreSelectionBookmark`](#api-restoreselectionbookmark) — Pasa la ficha. Retorna `true` cuando se restaura, o `false` si la selección ya no se puede restaurar.
- [`ReleaseSelectionBookmark`](#api-releaseselectionbookmark) — Pasa la ficha. Retorna `true` cuando se lanza o `false` por un token desconocido o ya lanzado.
- [`GetSelectionText`](#api-getselectiontext) — Retorna el texto plano seleccionado, o una cadena vacía cuando no se selecciona texto.
- [`GetSelectionHtml`](#api-getselectionhtml) — Devuelve la selección en HTML. En la vista de código fuente devuelve el texto con los caracteres especiales escapados.
- [`GetSelectionInfo`](#api-getselectioninfo) — Retorna JSON con `schemaVersion`, `view`, `type`, `textLength` y `controlCount`.

<a id="es-es-legacy-category:cuadros-de-diálogo-y-entrada-de-datos"></a>

Los diálogos reciben opciones como cadena JSON. Según el diálogo: `title`, `initialDirectory`, `initialFileName`, `defaultExtension`, `multiSelect` y hasta 32 filtros con `name` y `pattern`. Estados: `ok`, `cancelled`, `error` (con `code`, `hresult` y `message`). Los diálogos solo seleccionan rutas.

- [`MsgBox`](#api-msgbox) — Pasar una cadena de mensajes para mostrar una caja de mensajes clásica. No hay valor de retorno.
- [`AskYesNo`](#api-askyesno) — Pasa una cadena de preguntas. Solo devuelve `true` si el usuario elige Sí.
- [`InputBox`](#api-inputbox) — Pasar las cadenas de nombre, título y valor inicial. Retorna el texto ingresado o una cadena vacía al cancelar. Compruebe `GetModalResult()` para distinguir entre entrada vacía y cancelación.
- [`GetModalResult`](#api-getmodalresult) — Devuelve el resultado numérico del diálogo de entrada clásico: normalmente `6` al confirmar y `2` al cancelar.
- [`SelectOpenFile`](#api-selectopenfile) — Recibe una cadena de opciones JSON. Devuelve `path` para un archivo existente o `paths` con `multiSelect:true`.
- [`SelectSaveFile`](#api-selectsavefile) — Recibe una cadena de opciones JSON y devuelve la ruta de destino `path`. Windows pide confirmación al sustituir un archivo existente. El diálogo no admite selección múltiple y no escribe datos.
- [`SelectFolder`](#api-selectfolder) — Recibe una cadena de opciones JSON sin filtros de archivo. Devuelve `path` o `paths` de carpetas existentes.
- [`SelectFile`](#api-selectfile) — Selecciona un archivo existente.
- [`SelectFiles`](#api-selectfiles) — Selecciona varios archivos. `new VBArray(value).toArray()`.
- [`InputBoxEx`](#api-inputboxex) — Pasar una cadena JSON que contiene campos opcionales de cadena `title`, `prompt` y `value`. Retorna JSON con `accepted` y `value` en la finalización normal, o un objeto de error. El resultado modal heredado no ha cambiado.
- [`ShowMessage`](#api-showmessage) — Mensaje de paso, título, diseño del botón y cadenas de iconos. Retorna JSON con `status` y el `button` seleccionado.
- [`SelectFromList`](#api-selectfromlist) — Pasar una cadena de objetos de opciones JSON con elementos y sus ID. Retorna un resultado JSON con `selectedId` en éxito.
- [`SelectMultipleFromList`](#api-selectmultiplefromlist) — Pasar una cadena de objetos de opciones JSON con elementos y sus ID. Retorna un resultado JSON con una matriz `selectedIds` posiblemente vacía en éxito.
- [`ChooseColor`](#api-choosecolor) — Abre el selector con el color inicial indicado. Devuelve un resultado JSON con el color `#RRGGBB` o el estado de cancelación o error.

<a id="es-es-legacy-category:portapapeles"></a>

- [`GetClipboardText`](#api-getclipboardtext) — Retorna texto plano Unicode, o una cadena vacía cuando no hay formato de texto plano disponible.
- [`SetClipboardText`](#api-setclipboardtext) — Pasar el texto de Unicode para publicar. Retorna `true` en el éxito y genera un error COM en el fracaso.
- [`GetClipboardHtml`](#api-getclipboardhtml) — Retorna un fragmento de HTML desinfectado como una cadena, o una cadena vacía cuando no hay HTML utilizable disponible.
- [`SetClipboardHtml`](#api-setclipboardhtml) — Limpia el fragmento HTML y lo copia al portapapeles junto con su versión en texto sin formato. Devuelve `true` si se completa.

<a id="es-es-legacy-category:metadatos-del-libro-y-géneros"></a>

- [`GenrePopup`](#api-genrepopup) — Pasar el elemento MSHTML y las coordenadas de pantalla en píxeles. Retorna la identificación de género elegida, o `null` en la cancelación.
- [`GetExtendedStyle`](#api-getextendedstyle) — Pasar la identificación del elemento como una cadena. Retorna si su estilo extendido está habilitado.
- [`DescShowElement`](#api-descshowelement) — Cambia la visibilidad del elemento de descripción indicado por su identificador.
- [`DescShowMenu`](#api-descshowmenu) — Pasa el elemento del botón del menú y las coordenadas de pantalla en píxeles. Retorna la identificación del elemento elegido o un resultado vacío.

<a id="es-es-legacy-category:barra-de-estado-progreso-y-cancelación"></a>

- [`SetStatusBarText`](#api-setstatusbartext) — Pasar una cadena para establecer el mensaje clásico de barra de estado. No hay valor de retorno.
- [`BeginProgress`](#api-beginprogress) — Abre una ventana de progreso con título y valor máximo. Devuelve un token.
- [`SetProgress`](#api-setprogress) — Pasa el token de progreso, valor numérico y cadena de mensajes. Retorna `true` en el éxito.
- [`IsProgressCancelled`](#api-isprogresscancelled) — Comprueba mediante el token de progreso si el usuario ha cancelado la operación.
- [`EndProgress`](#api-endprogress) — Cierra la ventana de progreso mediante el token y devuelve `true`.
- [`PushStatusBarText`](#api-pushstatusbartext) — Pasa una cadena para mostrarla en la pila de estado del script activo. Le devuelve un token por abrirlo.
- [`PopStatusBarText`](#api-popstatusbartext) — Pasa el token para la entrada superior. Retorna `true`; un token inválido o fuera de orden genera un error COM.
- [`ClearStatusBarText`](#api-clearstatusbartext) — Vacía la pila de mensajes de la barra de estado del script actual y devuelve `true`.

<a id="es-es-legacy-category:adjuntos-archivos-de-texto-y-rutas"></a>

Los archivos de texto admiten `utf-8`, `utf-8-bom`, `utf-16le` y `windows-1251`. El tamaño máximo es 8 MiB. Las rutas relativas parten del directorio de trabajo del editor. Usa `GetCurrentScriptDirectory()` para acceder al directorio del script.

- [`GetBinarySize`](#api-getbinarysize) — Pasa los datos de Base64 como una cadena. Retorna el tamaño decodificado en bytes.
- [`SaveBinary`](#api-savebinary) — Pasa el destino, los datos de Base64 y la opción de llamada booleana. Retorna `true` después de una escritura completa o `false` en cancelación o falla.
- [`GetImageDimsByPath`](#api-getimagedimsbypath) — Pasa un sendero de imagen. Retorna una cadena de dimensiones como `640x480`, o una cadena vacía por error.
- [`GetImageDimsByData`](#api-getimagedimsbydata) — Pasar los datos de imagen aceptados por el método COM. Retorna dimensiones como `640x480`, o una cadena vacía por error.
- [`GetBinaryInfo`](#api-getbinaryinfo) — Devuelve las propiedades del adjunto en JSON. El campo `size` indica el tamaño en bytes.
- [`GenerateUniqueBinaryId`](#api-generateuniquebinaryid) — Normaliza el nombre solicitado y devuelve un identificador de adjunto disponible, con un sufijo si hay conflicto.
- [`AddBinaryFromFile`](#api-addbinaryfromfile) — Añade un adjunto desde un archivo con el identificador deseado y un tipo MIME opcional. Devuelve el identificador asignado.
- [`ReplaceBinaryFromFile`](#api-replacebinaryfromfile) — Sustituye el contenido del adjunto indicado por su identificador. El tipo MIME es opcional. Devuelve `true` si se completa.
- [`RemoveBinary`](#api-removebinary) — Elimina el adjunto indicado por su identificador. El valor predeterminado de `removeReferences` es `false`. Un identificador desconocido o referencias que no se pueden eliminar de forma segura provocan un error COM.
- [`SaveAllBinaries`](#api-saveallbinaries) — Pasar un directorio de salida y opcionalmente la política de sobrescrición. Retorna JSON con cuentas `saved`, `skipped`, `errors` y resultados por objeto.
- [`ReadTextFile`](#api-readtextfile) — Pasar una ruta de archivo y opcionalmente la codificación. Retorna el texto. Si se omite, se utiliza la detección de BOM y los archivos sin BOM se leen como UTF-8.
- [`WriteTextFile`](#api-writetextfile) — Pasa el camino, el texto y la codificación opcional. Sustituye un archivo existente y devuelve `true` al éxito. El directorio padre debe existir.
- [`WriteTextFileEx`](#api-writetextfileex) — Recibe la ruta, el texto, el booleano `overwrite` y opcionalmente la codificación. Devuelve `true` tras escribir. Con `overwrite:false`, un archivo existente o creado simultáneamente provoca un error COM.
- [`FileExists`](#api-fileexists) — Pasa por un camino. Retorna si es un archivo existente accesible.
- [`DirectoryExists`](#api-directoryexists) — Pasa por un camino. Retorna si es un directorio existente accesible.
- [`CreateDirectory`](#api-createdirectory) — Pasar el camino del directorio solicitado. Crea directorios faltantes y devuelve `true` si el directorio existe o se crea con éxito.
- [`CombinePath`](#api-combinepath) — Pasar un directorio y un nombre de archivo o un camino relativo. Retorna la cadena de ruta resultante.
- [`GetFileName`](#api-getfilename) — Devuelve el último componente de la ruta indicada.
- [`GetDirectoryName`](#api-getdirectoryname) — Pasa una cadena de caminos. Retorna la parte del directorio, o una cadena vacía si no.
- [`GetExtension`](#api-getextension) — Pasa una cadena de caminos. Retorna la extensión incluyendo su punto, o una cadena vacía si no está presente.
- [`GetTempDirectory`](#api-gettempdirectory) — Retorna el directorio temporal de Windows con un separador trasero.
- [`GetTempFileName`](#api-gettempfilename) — Opcionalmente pasar un prefijo y una extensión. Regresa el nombre absoluto de un archivo único recientemente creado. El guión es responsable de eliminarlo.

<a id="es-es-legacy-category:configuración-del-script"></a>

- [`GetScriptSetting`](#api-getscriptsetting) — Devuelve el ajuste guardado para la clave de texto o el valor predeterminado indicado.
- [`SetScriptSetting`](#api-setscriptsetting) — Pasar una tecla de cadena y un valor soportado. Retorna `true` después de la escritura atómica o `false` en una falla de acceso o límite de tamaño.
- [`RemoveScriptSetting`](#api-removescriptsetting) — Pasa una llave de cuerda. Retorna un booleano que indica el éxito; la clave ya puede estar ausente.
- [`ClearScriptSettings`](#api-clearscriptsettings) — Elimina las configuraciones que pertenecen a este guión y devuelve un Boolean indicando éxito.

<a id="es-es-legacy-category:diagnóstico-registro-y-localización"></a>

- [`IsDiagnosticTraceEnabled`](#api-isdiagnostictraceenabled) — Retorna el estado booleano de rastreo de diagnóstico.
- [`TraceScript`](#api-tracescript) — Pasa un código de diagnóstico y un mensaje. Escribe para rastrear cuando esté habilitado. No hay valor de retorno.
- [`GetLocalizedString`](#api-getlocalizedstring) — Pasa una llave de cuerda. Retorna la cadena localizada correspondiente.
- [`LogMessage`](#api-logmessage) — Registra un mensaje con el nivel indicado. Devuelve `false` si el registro está deshabilitado o se ha alcanzado el límite.
- [`GetLastScriptingError`](#api-getlastscriptingerror) — Retorna JSON con `schemaVersion` y `hasError`, más `method`, `hresult`, `code` y `message` cuando se registró un error. Los resultados normales de `false` no lo establecen.
- [`ClearLastScriptingError`](#api-clearlastscriptingerror) — Elimina el último error de API del script actual y devuelve `true`.

<a id="es-es-legacy-category:api-160--automatización-de-documentos"></a>

- [`OpenDocument`](#api-opendocument) — Abre de forma síncrona un libro FB2 o FBD.

Véase también · [`NewDocument()`](#api-newdocument), [`CloseCurrentDocument()`](#api-closecurrentdocument), [`RunDocumentScript()`](#api-rundocumentscript), [`RunDocumentScriptEx()`](#api-rundocumentscriptex).

- [`CloseCurrentDocument`](#api-closecurrentdocument) — Cierra el libro actual.
- [`CloseDocument`](#api-closedocument) — Abre un libro nuevo sin título y continúa el script.
- [`NewDocument`](#api-newdocument) — Crea un libro vacío a partir de la plantilla FB2 inicial.

Véase también · [`OpenDocument()`](#api-opendocument), [`CloseCurrentDocument()`](#api-closecurrentdocument), [`ExitApplication()`](#api-exitapplication).

- [`IsDocumentOpen`](#api-isdocumentopen) — Indica si hay un libro abierto.
- [`ExitApplication`](#api-exitapplication) — Programa el cierre normal del editor.
- [`GetXML`](#api-getxml) — Devuelve el XML completo actual.

Véase también · [`GetXMLDocument()`](#api-getxmldocument), [`GetSourceText()`](#api-getsourcetext), [`SerializeCurrentDocument()`](#api-serializecurrentdocument), [`SetXML()`](#api-setxml).

- [`GetXMLDocument`](#api-getxmldocument) — Devuelve un DOM XML independiente de MSXML 6.

Véase también · [`GetXML()`](#api-getxml), [`SetXMLDocument()`](#api-setxmldocument), [`ValidateXMLDocument()`](#api-validatexmldocument), [`GetSourceText()`](#api-getsourcetext).

- [`SetXML`](#api-setxml) — Aplica una cadena XML al libro actual.

Véase también · [`SetXMLDocument()`](#api-setxmldocument), [`ApplySourceText()`](#api-applysourcetext), [`ValidateXML()`](#api-validatexml), [`GetXML()`](#api-getxml).

- [`SetXMLDocument`](#api-setxmldocument) — Aplica un DOM XML al libro actual.

Véase también · [`GetXMLDocument()`](#api-getxmldocument), [`SetXML()`](#api-setxml), [`ApplySourceText()`](#api-applysourcetext), [`ValidateXMLDocument()`](#api-validatexmldocument).

- [`ValidateXML`](#api-validatexml) — Valida una cadena XML según las reglas de FB2.

Véase también · [`ValidateXMLDocument()`](#api-validatexmldocument), [`ValidateDocument()`](#api-validatedocument), [`ValidateSourceText()`](#api-validatesourcetext), [`SetXML()`](#api-setxml).

- [`ValidateXMLDocument`](#api-validatexmldocument) — Valida un DOM XML según las reglas de FB2.

Véase también · [`ValidateXML()`](#api-validatexml), [`ValidateDocument()`](#api-validatedocument), [`GetXMLDocument()`](#api-getxmldocument), [`SetXMLDocument()`](#api-setxmldocument).

- [`ValidateDocument`](#api-validatedocument) — Valida el libro actual.

Véase también · [`ValidateCurrentDocument()`](#api-validatecurrentdocument), [`ValidateXML()`](#api-validatexml), [`ValidateXMLDocument()`](#api-validatexmldocument), [`GetLastSourceDiagnostic()`](#api-getlastsourcediagnostic).

- [`SaveDocument`](#api-savedocument) — Guarda el libro actual.

Véase también · [`SaveCurrentDocument()`](#api-savecurrentdocument), [`SaveDocumentAs()`](#api-savedocumentas), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveDocumentAs`](#api-savedocumentas) — Guarda el libro en una ruta nueva.

Véase también · [`SaveCurrentDocumentAs()`](#api-savecurrentdocumentas), [`SaveDocument()`](#api-savedocument), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`GetDocumentEncoding`](#api-getdocumentencoding) — Devuelve la codificación de guardado.

Véase también · [`SetDocumentEncoding()`](#api-setdocumentencoding), [`GetXML()`](#api-getxml).

- [`SetDocumentEncoding`](#api-setdocumentencoding) — Establece la codificación de guardado.

Véase también · [`GetDocumentEncoding()`](#api-getdocumentencoding), [`SetXML()`](#api-setxml).

- [`RunDocumentScript`](#api-rundocumentscript) — Ejecuta un script ordinario sobre el libro actual.
- [`ListFiles`](#api-listfiles) — Enumera los archivos.
- [`ListDirectories`](#api-listdirectories) — Enumera las carpetas.
- [`CopyFile`](#api-copyfile) — Copia un archivo.
- [`MoveFile`](#api-movefile) — Mueve o cambia el nombre de un archivo.
- [`GetFileInfo`](#api-getfileinfo) — Lee los datos de un archivo.
- [`GetFileHash`](#api-getfilehash) — Calcula la suma de comprobación del contenido de un archivo.
- [`AreSameFile`](#api-aresamefile) — Comprueba si dos rutas apuntan al mismo archivo físico.
- [`AreSameDirectory`](#api-aresamedirectory) — Comprueba si dos rutas apuntan a la misma carpeta física.
- [`ListScripts`](#api-listscripts) — Enumera los scripts registrados y su compatibilidad con el procesamiento por lotes.
- [`GetScriptInfo`](#api-getscriptinfo) — Lee los datos de un script y la revisión comprobada para su ejecución por lotes.
- [`SetCurrentViewMode`](#api-setcurrentviewmode) — Cambia la vista del editor.
- [`GetDocumentInfo`](#api-getdocumentinfo) — Lee el estado del libro actual.
- [`GetDocumentLocation`](#api-getdocumentlocation) — Lee la ubicación del libro actual.
- [`CanUndo`](#api-canundo) — Comprueba si se puede deshacer una acción.
- [`CanRedo`](#api-canredo) — Comprueba si se puede rehacer una acción.
- [`Undo`](#api-undo) — Deshace una acción en el editor.
- [`Redo`](#api-redo) — Rehace una acción en el editor.
- [`RunDocumentScriptEx`](#api-rundocumentscriptex) — Ejecuta un script de documento con argumentos y comprueba las condiciones de ejecución sin diálogos. Con `collectMessages:true`, los textos de `MsgBox` se devuelven en el array `messages`. Los demás diálogos siguen disponibles. Es incompatible con `interactive:false`.
- [`IsBatchMode`](#api-isbatchmode) — Comprueba si la ejecución se encuentra en un contexto de procesamiento por lotes.
- [`GetScriptArguments`](#api-getscriptarguments) — Lee los argumentos de la ejecución actual.
- [`SetScriptResult`](#api-setscriptresult) — Devuelve un resultado al script que hizo la llamada.
- [`GetDocumentStatistics`](#api-getdocumentstatistics) — Cuenta palabras, caracteres, párrafos, capítulos, secciones, imágenes, notas, comentarios, enlaces y adjuntos.
- [`GetBookMetadata`](#api-getbookmetadata) — Lee los metadatos del libro, incluidas las series anidadas y el XML de la anotación.
- [`InspectDocumentFile`](#api-inspectdocumentfile) — Analiza un archivo FB2 o FBD sin abrirlo en el editor.
- [`GetDocumentOutline`](#api-getdocumentoutline) — Enumera las secciones en el orden del documento.
- [`GetDocumentLinks`](#api-getdocumentlinks) — Enumera los enlaces y las referencias a imágenes.
- [`FindBrokenLinks`](#api-findbrokenlinks) — Encuentra enlaces rotos.
- [`FindDuplicateIds`](#api-findduplicateids) — Encuentra identificadores duplicados.
- [`FindUnreferencedBinaries`](#api-findunreferencedbinaries) — Encuentra adjuntos sin referencias internas.
- [`GetNotes`](#api-getnotes) — Devuelve las notas y comentarios, el número de referencias y los diagnósticos.
- [`ListBinaries`](#api-listbinaries) — Enumera los archivos binarios adjuntos.
- [`GetBinaryReferences`](#api-getbinaryreferences) — Localiza los lugares en que se utiliza un adjunto.
- [`GetBinaryHash`](#api-getbinaryhash) — Calcula el SHA-256 de un adjunto.
- [`FindDuplicateBinaries`](#api-findduplicatebinaries) — Agrupa adjuntos con contenido binario idéntico.
- [`GetCoverImage`](#api-getcoverimage) — Enumera las imágenes asignadas como portadas.
- [`FindText`](#api-findtext) — Selecciona la coincidencia más cercana.
- [`FindAllText`](#api-findalltext) — Devuelve el texto de las coincidencias.
- [`ReplaceText`](#api-replacetext) — Reemplaza la coincidencia más cercana o comprueba el reemplazo de antemano.
- [`ReplaceAllText`](#api-replacealltext) — Reemplaza las coincidencias del ámbito indicado o comprueba si se puede aplicar la operación completa.
- [`CountMatches`](#api-countmatches) — Cuenta las coincidencias.
- [`GoToElement`](#api-gotoelement) — Va a un elemento FB2 por su identificador.
- [`GoToSourcePosition`](#api-gotosourceposition) — Sitúa el cursor en una posición del XML.
- [`SelectElement`](#api-selectelement) — Selecciona el texto de un elemento del DOM.
- [`SetBookMetadata`](#api-setbookmetadata) — Actualiza los campos indicados y conserva las series anidadas y el XML de la anotación.
- [`RenameElementId`](#api-renameelementid) — Cambia un identificador único y actualiza las referencias internas.
- [`GenerateUniqueElementId`](#api-generateuniqueelementid) — Busca un identificador XML que no esté en uso.
- [`RenumberNotes`](#api-renumbernotes) — Renumera las etiquetas numéricas de las notas o los comentarios.
- [`GetImportFormats`](#api-getimportformats) — Enumera los formatos disponibles para importar.
- [`GetExportFormats`](#api-getexportformats) — Enumera los formatos disponibles para exportar.
- [`ImportDocument`](#api-importdocument) — Importa un libro en el editor.
- [`ExportDocument`](#api-exportdocument) — Exporta una copia del estado actual del libro.
- [`ConvertFile`](#api-convertfile) — Convierte un archivo sin abrirlo en el editor.
- [`NormalizeDocumentStructure`](#api-normalizedocumentstructure) — Detecta o elimina secciones vacías.
- [`MergeSections`](#api-mergesections) — Combina secciones contiguas con el mismo elemento padre. En la vista Código, pasa solo los identificadores de las secciones como cadenas. En las vistas Cuerpo y Descripción también se aceptan elementos MSHTML con ID.
- [`RenameBinary`](#api-renamebinary) — Cambia el nombre de un adjunto y actualiza sus referencias.
- [`SetCoverImage`](#api-setcoverimage) — Asigna una imagen como portada.
- [`RemoveCoverImage`](#api-removecoverimage) — Quita las asignaciones de imágenes de portada.
- [`ShowForm`](#api-showform) — Muestra un formulario y devuelve los valores introducidos.
- [`ShowTable`](#api-showtable) — Muestra un informe en forma de tabla que puede ordenarse.
- [`ShowTextReport`](#api-showtextreport) — Muestra un informe de texto con búsqueda.
- [`ShowPreview`](#api-showpreview) — Compara el texto línea por línea, muestra estadísticas y permite plegar los bloques sin cambios.

<!-- scripting-api-it-IT -->

<a id="reference-it-it"></a>

# Riferimento API degli script utente

L’API 1.6.0 è disponibile come `window.external` in Microsoft JScript/MSHTML. Espone 185 nomi pubblici: 25 del FBE classico 2.7.9, 10 aggiunti all’interfaccia COM tipizzata di FBE Next e 150 nel dispatcher esteso.

Prima di chiamare un’estensione, verifica `HasScriptingMethod(name)`. Gli argomenti sono posizionali. Salva ogni esempio con `function Run()` in un file JS separato.

Uno .js ordinario viene eseguito nel MSHTML del libro aperto. Uno .batch.js viene eseguito in un contesto JScript separato. Entrambi chiamano l’API dell’editor tramite window.external.

<a id="it-it-batch-script-examples"></a>

## Esempi di script batch (.batch.js)

Questi esempi combinano i metodi della Scripting API per elaborare libri e file e generare rapporti. Uno script batch (.batch.js) può anche eseguire normali script utente. Copia un esempio, adatta i percorsi assoluti, salva il file in UTF-8 nella cartella degli script utente e avvialo dal menu Script.

<a id="it-it-batch-example-library"></a>

### Controllo della biblioteca

<!-- batch-example-code -->

<a id="it-it-batch-example-attachments"></a>

### Controllo degli allegati

<!-- batch-example-code -->

<a id="it-it-batch-example-structure"></a>

### Verifica della struttura e delle note

<!-- batch-example-code -->

<a id="it-it-batch-example-replace"></a>

### Anteprima di una sostituzione in blocco

<!-- batch-example-code -->

<a id="it-it-batch-example-convert"></a>

### Conversione di una cartella

<!-- batch-example-code -->

<a id="it-it-batch-example-form"></a>

### Modulo dei parametri e rapporto

<!-- batch-example-code -->

<a id="it-it-practical-api-examples"></a>

## Esempi pratici di utilizzo dell’API

Gli script ordinari operano sul libro aperto, gli script batch elaborano più libri. Gli esempi completi indicano come avviarli, il risultato atteso e i limiti.

- Elaborazione batch di libri ([russo](#practical-api-batch-ui) · [inglese](#en-practical-api-batch-ui))
- Modulo dei parametri ([russo](#practical-api-form) · [inglese](#en-practical-api-form))
- Resoconto in tabella ([russo](#practical-api-table) · [inglese](#en-practical-api-table))
- Anteprima delle modifiche ([russo](#practical-api-preview) · [inglese](#en-practical-api-preview))
- Resoconto testuale ([russo](#practical-api-text) · [inglese](#en-practical-api-text))
- Confermare una modifica ([russo](#practical-api-confirm) · [inglese](#en-practical-api-confirm))

<a id="it-it-fbe-286-compatibility"></a>

## Compatibilità con l’API di FBE 2.8.6

I nomi in comune facilitano la migrazione. Verificare argomenti, risultati e modalità dell’editor. Il comportamento di FBE 2.8.6 non è stato verificato direttamente.

| Metodo di FBE 2.8.6 | Categoria | Implementazione in FBE Next |
| --- | --- | --- |
| [`GetXMLDocument()`](#api-getxmldocument) | Stesso nome con comportamento aggiuntivo | DOM MSXML 6 indipendente ricavato da un’istantanea XML. |
| [`GetXML()`](#api-getxml) | Stesso nome con comportamento aggiuntivo | Testo sorgente con adeguamento della codifica nella dichiarazione. ([`GetSourceText`](#api-getsourcetext)) |
| [`SetXMLDocument(doc)`](#api-setxmldocument) | Stesso nome con comportamento aggiuntivo | Convalida il DOM e applica l’XML con un’etichetta Annulla facoltativa. |
| [`SetXML(xml)`](#api-setxml) | Stesso nome con comportamento aggiuntivo | Convalida e applica la stringa XML con un’etichetta Annulla facoltativa. ([`ApplySourceText`](#api-applysourcetext)) |
| [`SaveDocument()`](#api-savedocument) | Wrapper di compatibilità | Salva il libro corrente tramite il meccanismo comune. ([`SaveCurrentDocument`](#api-savecurrentdocument)) |
| [`SaveDocumentAs(path)`](#api-savedocumentas) | Stesso nome con comportamento aggiuntivo | Salva su un nuovo percorso. La sovrascrittura richiede un’autorizzazione esplicita. ([`SaveCurrentDocumentAs`](#api-savecurrentdocumentas)) |
| [`SaveDocumentCopy(path)`](#api-savedocumentcopy) | Metodo esistente di FBE Next | Scrive una copia indipendente, senza sovrascrivere per impostazione predefinita. |
| [`OpenDocument(path)`](#api-opendocument) | Implementazione autonoma | Apre un libro da un controller `.batch.js` e gestisce le modifiche non salvate. |
| [`NewDocument()`](#api-newdocument) | Implementazione autonoma | Crea un documento pulito senza percorso da un controller `.batch.js`. |
| [`ValidateDocument()`](#api-validatedocument) | Wrapper di compatibilità | Restituisce un booleano dalla convalida del libro corrente. ([`ValidateCurrentDocument`](#api-validatecurrentdocument)) |
| [`ValidateXMLDocument(doc)`](#api-validatexmldocument) | Implementazione autonoma | Convalida il DOM fornito con il validatore FB2. |
| [`ValidateXML(xml)`](#api-validatexml) | Implementazione autonoma | Convalida la stringa fornita con il validatore FB2. |
| [`IsDocumentModified()`](#api-isdocumentmodified) | Metodo esistente di FBE Next | Indica la presenza di modifiche non salvate. |
| [`GetDocumentEncoding()`](#api-getdocumentencoding) | Implementazione autonoma | Codifica di salvataggio o dichiarazione in modalità Sorgente. |
| [`SetDocumentEncoding(encoding)`](#api-setdocumentencoding) | Implementazione autonoma | Verifica e imposta la codifica. |
| [`SelectFolder()`](#api-selectfolder) | Sì | Seleziona una cartella esistente. |
| [`SelectFile()`](#api-selectfile) | Sì | Seleziona un file esistente. |
| [`SelectSaveFile()`](#api-selectsavefile) | Sì | Sceglie un percorso e chiede conferma prima della sostituzione. |
| [`CloseDocument()`](#api-closedocument) | Sì | Apre un nuovo libro senza titolo e continua lo script. |

Aggiungere `"executionMode":"classic-286"` alla Script Card del `.js` di controllo. I comandi classici di modifica e salvataggio non restituiscono valori e generano eccezioni in caso di errore. La convalida restituisce `true` o genera un’eccezione. I dialoghi posizionali restituiscono il percorso o una stringa vuota. Una stringa con un oggetto JSON in `SelectFolder` o `SelectSaveFile` usa il contratto di Next.

[Contratti ed esempio in russo](#fbe-286-compatibility) · [Contratti ed esempio in inglese](#en-fbe-286-compatibility)

## Riferimento dei metodi

<a id="it-it-legacy-category:versione-dellapi-e-ambiente-dello-script"></a>

- [`GetScriptingApiVersion`](#api-getscriptingapiversion) — Ritorna la versione di scripting API come string, attualmente `"1.6.0"`.
- [`HasScriptingMethod`](#api-hasscriptingmethod) — Richiede il nome di un metodo pubblico come stringa. Restituisce `true` se l’editor supporta il metodo, altrimenti `false`.
- [`GetScriptingCapabilities`](#api-getscriptingcapabilities) — Restituisce un oggetto JSON con `schemaVersion`, `apiVersion` e gli indicatori delle funzionalità disponibili.
- [`GetCurrentScriptPath`](#api-getcurrentscriptpath) — Ritorna il percorso assoluto della script attiva, o una stringa vuota al di fuori di un contesto di script.
- [`GetCurrentScriptDirectory`](#api-getcurrentscriptdirectory) — Restituisce la cartella dello script in esecuzione con il separatore finale oppure una stringa vuota in assenza di un contesto di esecuzione.
- [`GetCurrentScriptName`](#api-getcurrentscriptname) — Ritorna il nome di visualizzazione dello script attivo, o una stringa vuota al di fuori di un contesto dello script.
- [`GetCurrentScriptId`](#api-getcurrentscriptid) — Ritorna l'UID dello script registrato, o una stringa vuota per uno script non registrato o un contesto assente.
- [`GetScriptsRootDirectory`](#api-getscriptsrootdirectory) — Ritorna la radice assoluta sotto la quale l'editore scopre gli script.
- [`GetInterfaceLanguage`](#api-getinterfacelanguage) — Restituisce il codice della lingua dell’interfaccia, ad esempio `it-IT`.
- [`GetCurrentViewMode`](#api-getcurrentviewmode) — Restituisce `design`, `description` o `source`. Se non è aperto alcun libro, restituisce la stringa vuota `""`. Usa `IsDocumentOpen()` per verificare se un libro è aperto.
- [`IsDocumentModified`](#api-isdocumentmodified) — Ritorna se il documento aperto ha modifiche non salvate.

Vedere anche · [`SaveDocument()`](#api-savedocument), [`GetDocumentInfo()`](#api-getdocumentinfo).


<a id="it-it-legacy-category:percorsi-del-documento-e-ambiente"></a>

- [`GetDocumentFilePath`](#api-getdocumentfilepath) — Ritorna il percorso del documento corrente normalizzato. Documenti non salvati o un percorso che non può essere normalizzato producono una stringa vuota.
- [`GetDocumentFileName`](#api-getdocumentfilename) — Ritorna il nome del file del documento corrente, o una stringa vuota prima del primo salvataggio.
- [`GetDocumentDirectory`](#api-getdocumentdirectory) — Restituisce la cartella del libro senza separatore finale, tranne per la radice dell’unità. Se il percorso non è disponibile, restituisce una stringa vuota.
- [`GetStylePath`](#api-getstylepath) — Ritorna il percorso assoluto alla directory di stili dell'editore.
- [`GetProgramVersion`](#api-getprogramversion) — Restituisce la versione dell’applicazione come stringa. Per la versione dell’API, usare `GetScriptingApiVersion()`.
- [`GetUUID`](#api-getuuid) — Genera un UUID e lo restituisce come stringa in maiuscolo senza parentesi graffe.
- [`GetNBSP`](#api-getnbsp) — Restituisce lo spazio non separabile U+00A0 con qualsiasi indicatore visivo.
- [`IsFastMode`](#api-isfastmode) — Ritorna se l'editore è in modalità veloce.
- [`GetViewWidth`](#api-getviewwidth) — Ritorna la larghezza di visualizzazione in pixel.
- [`GetViewHeight`](#api-getviewheight) — Ritorna l'altezza di visualizzazione in pixel.

<a id="it-it-legacy-category:modifica-del-dom-annullamento-e-xml-sorgente"></a>

- [`BeginUndoUnit`](#api-beginundounit) — Apre un gruppo con nome nella cronologia di annullamento del DOM visuale del documento MSHTML indicato. Il gruppo non comprende le modifiche apportate in Scintilla nella vista Codice.
- [`EndUndoUnit`](#api-endundounit) — Chiude il gruppo nella cronologia del DOM visuale dello stesso documento MSHTML. Di solito si chiama in `finally`. Non agisce sulla cronologia di Scintilla.
- [`inflateBlock`](#api-inflateblock) — Leggere o impostare la proprietà indicizzata booleana per un elemento paragrafo. Per esempio, assegnare `window.external.inflateBlock(element) = true` in Microsoft JScript.
- [`InflateParagraphs`](#api-inflateparagraphs) — Rende visibili i paragrafi vuoti nell’elemento MSHTML indicato.
- [`SetStyleEx`](#api-setstyleex) — Passare il documento MSHTML, l'elemento di destinazione e il nome dello stile per applicare lo stile esteso dell'editore. Non c'è valore di ritorno.
- [`BeginDocumentUpdate`](#api-begindocumentupdate) — Passare un'etichetta Undo e JSON `{}` o `{"suspendRedraw":true}`. Ritorna un token per le modifiche di gruppo. Ciò non riduce i cambiamenti se si verifica un'eccezione.
- [`EndDocumentUpdate`](#api-enddocumentupdate) — Passate il token restituito da `BeginDocumentUpdate`. Chiude il gruppo più interno e restituisce `true` al successo.
- [`GetSourceText`](#api-getsourcetext) — Ritorna l'intero XML FB2/FBD come stringhe.

Vedere anche · [`GetXML()`](#api-getxml), [`GetXMLDocument()`](#api-getxmldocument), [`ApplySourceText()`](#api-applysourcetext), [`SerializeCurrentDocument()`](#api-serializecurrentdocument).

- [`ValidateSourceText`](#api-validatesourcetext) — Passare il candidato XML come stringhe. Ritorna se l'XML passa la convalida, con i dettagli disponibili tramite `GetLastSourceDiagnostic()`.

Vedere anche · [`ValidateXML()`](#api-validatexml), [`ValidateCurrentDocument()`](#api-validatecurrentdocument), [`SetXML()`](#api-setxml).

- [`GetLastSourceDiagnostic`](#api-getlastsourcediagnostic) — Restituisce la diagnostica dell’ultima operazione XML in formato JSON con `valid`, `message`, `line` e `column`.
- [`ApplySourceText`](#api-applysourcetext) — Applica il testo XML al libro con un’etichetta per l’annullamento. Prima occorre chiudere i gruppi aperti con `BeginDocumentUpdate`.

Vedere anche · [`SetXML()`](#api-setxml), [`SetXMLDocument()`](#api-setxmldocument), [`GetSourceText()`](#api-getsourcetext), [`ValidateSourceText()`](#api-validatesourcetext).

- [`ValidateCurrentDocument`](#api-validatecurrentdocument) — Passare una stringa di opzioni JSON, tipicamente `{}`. Ritorna JSON con `status`, `valid`, `diagnosticsComplete`, `errors` e `warnings` senza modificare il libro.

Vedere anche · [`ValidateDocument()`](#api-validatedocument), [`ValidateXML()`](#api-validatexml), [`ValidateXMLDocument()`](#api-validatexmldocument).


<a id="it-it-legacy-category:salvataggio-e-serializzazione"></a>

«Salva» e «Salva con nome» aggiornano percorso o punto di salvataggio dopo l’esito positivo e rifiutano modifiche al sorgente ancora da applicare. Copia e serializzazione leggono il sorgente corrente mantenendo libro, cronologia, selezione e codifica. Occorrono un documento e uno script attivi. Chiudi i gruppi di annullamento prima della chiamata.

- [`SaveCurrentDocument`](#api-savecurrentdocument) — Restituisce `true` dopo aver salvato un libro già associato a un file. Per un libro nuovo serve «Salva con nome». Le modifiche esterne causano `document-modified-externally`. Si possono aggiornare le voci ZIP. La riscrittura di un archivio RAR non è supportata.

Vedere anche · [`SaveDocument()`](#api-savedocument), [`SaveCurrentDocumentAs()`](#api-savecurrentdocumentas), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveCurrentDocumentAs`](#api-savecurrentdocumentas) — Richiede un percorso assoluto `.fb2` o `.fbd` e il booleano `overwrite`. Restituisce `true` dopo la scrittura e l’aggiornamento del percorso corrente. Con `overwrite:false` il file esistente rimane intatto.

Vedere anche · [`SaveDocumentAs()`](#api-savedocumentas), [`SaveCurrentDocument()`](#api-savecurrentdocument), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveDocumentCopy`](#api-savedocumentcopy) — Richiede un percorso assoluto `.fb2` o `.fbd` e il booleano `overwrite`. Restituisce `true` dopo aver scritto la copia indipendente. Il file corrente, i suoi alias e i contenitori di archivio non possono essere destinazioni.

Vedere anche · [`SaveDocument()`](#api-savedocument), [`SaveDocumentAs()`](#api-savedocumentas), [`SaveSerializedDocumentCopy()`](#api-saveserializeddocumentcopy).

- [`SerializeCurrentDocument`](#api-serializecurrentdocument) — Restituisce l’intero XML FB2/FBD come stringa JScript UTF-16. Un sorgente XML non valido o un risultato oltre il limite di dimensione causa un errore COM.

Vedere anche · [`GetXML()`](#api-getxml), [`GetSourceText()`](#api-getsourcetext), [`SaveSerializedDocumentCopy()`](#api-saveserializeddocumentcopy).

- [`SaveSerializedDocumentCopy`](#api-saveserializeddocumentcopy) — Richiede un percorso assoluto e una stringa contenente un oggetto JSON. `format` ed `encoding` impostano formato e codifica. Il booleano `overwrite` consente di sostituire il file. I valori predefiniti sono `current`, `current` e `false`. Il formato deve corrispondere all’estensione. Restituisce `true` dopo la scrittura. `format`: `current`, `fb2`, `fbd`. `encoding`: `current`, `utf-8`.

<a id="it-it-legacy-category:selezione-e-segnalibri"></a>

- [`CreateSelectionBookmark`](#api-createselectionbookmark) — Ritorna un token opaco per la selezione corrente. Il token appartiene a questa invocazione.
- [`RestoreSelectionBookmark`](#api-restoreselectionbookmark) — Passate il token. Ritorna `true` quando viene ripristinato, o `false` se la selezione non può più essere ripristinata.
- [`ReleaseSelectionBookmark`](#api-releaseselectionbookmark) — Passate il token. Ritorna `true` quando rilasciato o `false` per un token sconosciuto o già rilasciato.
- [`GetSelectionText`](#api-getselectiontext) — Ritorna il testo semplice selezionato, o una stringa vuota quando non è selezionato alcun testo.
- [`GetSelectionHtml`](#api-getselectionhtml) — Restituisce la selezione in HTML. Nella vista Sorgente applica l’escape ai caratteri speciali del testo.
- [`GetSelectionInfo`](#api-getselectioninfo) — Ritorna JSON con `schemaVersion`, `view`, `type`, `textLength` e `controlCount`.

<a id="it-it-legacy-category:finestre-di-dialogo-e-immissione"></a>

Le finestre di dialogo ricevono le opzioni come stringa JSON. A seconda del dialogo: `title`, `initialDirectory`, `initialFileName`, `defaultExtension`, `multiSelect` e fino a 32 filtri con `name` e `pattern`. Stati: `ok`, `cancelled`, `error` (con `code`, `hresult` e `message`). I dialoghi selezionano solo percorsi.

- [`MsgBox`](#api-msgbox) — Passare una stringa di messaggi per visualizzare una casella di messaggi classica. Non c'è valore di ritorno.
- [`AskYesNo`](#api-askyesno) — Passate una serie di domande. Ritorna `true` solo se l'utente sceglie Sì.
- [`InputBox`](#api-inputbox) — Passate le stringhe di prompt, titolo e valore iniziale. Ritorna il testo inserito o una stringa vuota al cancellamento. Controllare `GetModalResult()` per distinguere l'input vuoto dall'annullamento.
- [`GetModalResult`](#api-getmodalresult) — Restituisce il risultato numerico del dialogo di immissione classico: normalmente `6` per la conferma e `2` per l’annullamento.
- [`SelectOpenFile`](#api-selectopenfile) — Richiede una stringa di opzioni JSON. Restituisce `path` per un file esistente o `paths` con `multiSelect:true`.
- [`SelectSaveFile`](#api-selectsavefile) — Richiede una stringa di opzioni JSON e restituisce il percorso di destinazione `path`. Windows chiede conferma per sostituire un file esistente. Il dialogo non scrive dati e non consente selezioni multiple.
- [`SelectFolder`](#api-selectfolder) — Richiede una stringa di opzioni JSON senza filtri per i file. Restituisce `path` o `paths` per cartelle esistenti.
- [`SelectFile`](#api-selectfile) — Seleziona un file esistente.
- [`SelectFiles`](#api-selectfiles) — Seleziona più file. `new VBArray(value).toArray()`.
- [`InputBoxEx`](#api-inputboxex) — Passare una stringa JSON contenente campi di stringhe opzionali `title`, `prompt` e `value`. Ritorna JSON con `accepted` e `value` al normale completamento, o un oggetto di errore. Il risultato modale in eredità è invariato.
- [`ShowMessage`](#api-showmessage) — Messaggio di passaggio, titolo, layout dei pulsanti e stringhe di icone. Ritorna JSON con `status` e il `button` selezionato.
- [`SelectFromList`](#api-selectfromlist) — Passare una stringa di oggetti di opzioni JSON con gli elementi e i loro ID. Ritorna un risultato JSON con `selectedId` sul successo.
- [`SelectMultipleFromList`](#api-selectmultiplefromlist) — Passare una stringa di oggetti di opzioni JSON con gli elementi e i loro ID. Ritorna un risultato JSON con un array `selectedIds` eventualmente vuoto al successo.
- [`ChooseColor`](#api-choosecolor) — Apre il selettore con il colore iniziale indicato. Restituisce un risultato JSON con il colore `#RRGGBB` o lo stato di annullamento o errore.

<a id="it-it-legacy-category:appunti"></a>

- [`GetClipboardText`](#api-getclipboardtext) — Ritorna il testo semplice Unicode, o una stringa vuota quando non è disponibile alcun formato di testo semplice.
- [`SetClipboardText`](#api-setclipboardtext) — Passare il testo Unicode per la pubblicazione. Ritorna `true` al successo e solleva un errore COM al fallimento.
- [`GetClipboardHtml`](#api-getclipboardhtml) — Ritorna un frammento HTML disinfettato come una stringa, o una stringa vuota quando non è disponibile un HTML utilizzabile.
- [`SetClipboardHtml`](#api-setclipboardhtml) — Ripulisce il frammento HTML e lo copia negli appunti insieme alla versione in testo semplice. Restituisce `true` al termine dell’operazione.

<a id="it-it-legacy-category:metadati-del-libro-e-generi"></a>

- [`GenrePopup`](#api-genrepopup) — Passare l'elemento MSHTML e le coordinate dello schermo in pixel. Ritorna l'ID di genere scelto, o `null` al momento della cancellazione.
- [`GetExtendedStyle`](#api-getextendedstyle) — Passare l'ID dell'elemento come una stringa. Ritorna se il suo stile esteso è abilitato.
- [`DescShowElement`](#api-descshowelement) — Cambia la visibilità dell’elemento di descrizione indicato dall’ID.
- [`DescShowMenu`](#api-descshowmenu) — Passare l'elemento del pulsante del menu e le coordinate dello schermo in pixel. Ritorna l'ID dell'elemento scelto o un risultato vuoto.

<a id="it-it-legacy-category:barra-di-stato-avanzamento-e-annullamento"></a>

- [`SetStatusBarText`](#api-setstatusbartext) — Passare una stringa per impostare il classico messaggio della barra di stato. Non c'è valore di ritorno.
- [`BeginProgress`](#api-beginprogress) — Apre una finestra di avanzamento con titolo e valore massimo. Restituisce un token.
- [`SetProgress`](#api-setprogress) — Passare il token di progresso, il valore numerico e la stringa del messaggio. Ritorna `true` al successo.
- [`IsProgressCancelled`](#api-isprogresscancelled) — Verifica dal token di avanzamento se l’utente ha annullato l’operazione.
- [`EndProgress`](#api-endprogress) — Chiude la finestra di avanzamento tramite il token e restituisce `true`.
- [`PushStatusBarText`](#api-pushstatusbartext) — Passare una stringa per mostrarla nello stack di stato dello script attivo. Ritorna un token per averlo fatto saltare.
- [`PopStatusBarText`](#api-popstatusbartext) — Passate il token per l'entrata superiore. Ritorna `true`; un token invalido o fuori ordine crea un errore COM.
- [`ClearStatusBarText`](#api-clearstatusbartext) — Svuota la pila dei messaggi della barra di stato dello script corrente e restituisce `true`.

<a id="it-it-legacy-category:allegati-file-di-testo-e-percorsi"></a>

I file di testo supportano `utf-8`, `utf-8-bom`, `utf-16le` e `windows-1251`. Il limite è 8 MiB. I percorsi relativi partono dalla cartella di lavoro dell’editor. Per la cartella dello script usa `GetCurrentScriptDirectory()`.

- [`GetBinarySize`](#api-getbinarysize) — Passare i dati di Base64 come stringhe. Ritorna la dimensione decodificata in byte.
- [`SaveBinary`](#api-savebinary) — Passare la destinazione, i dati Base64 e l'opzione di richiesta booleana. Ritorna `true` dopo una scrittura completa o `false` in caso di annullamento o fallimento.
- [`GetImageDimsByPath`](#api-getimagedimsbypath) — Passate un percorso di immagini. Ritorna una stringa di dimensioni come `640x480`, o una stringa vuota in errore.
- [`GetImageDimsByData`](#api-getimagedimsbydata) — Trasmettere i dati di immagine accettati con il metodo COM. Ritorna dimensioni come `640x480`, o una stringa vuota per errore.
- [`GetBinaryInfo`](#api-getbinaryinfo) — Restituisce le proprietà dell’allegato in formato JSON. Il campo `size` indica la dimensione in byte.
- [`GenerateUniqueBinaryId`](#api-generateuniquebinaryid) — Normalizza il nome desiderato e restituisce un ID di allegato disponibile, con un suffisso in caso di conflitto.
- [`AddBinaryFromFile`](#api-addbinaryfromfile) — Aggiunge un allegato da file con l’ID desiderato e un tipo MIME facoltativo. Restituisce l’ID assegnato.
- [`ReplaceBinaryFromFile`](#api-replacebinaryfromfile) — Sostituisce il contenuto dell’allegato indicato dall’ID. Il tipo MIME è facoltativo. Restituisce `true` al termine dell’operazione.
- [`RemoveBinary`](#api-removebinary) — Rimuove l’allegato indicato dall’ID. Il valore predefinito di `removeReferences` è `false`. Un ID sconosciuto o riferimenti che non si possono rimuovere in sicurezza generano un errore COM.
- [`SaveAllBinaries`](#api-saveallbinaries) — Passare una directory di uscita e opzionalmente la politica di sovrascrizione. Ritorna JSON con i conti `saved`, `skipped`, `errors` e risultati per oggetto.
- [`ReadTextFile`](#api-readtextfile) — Passare un percorso di file e, opzionalmente, la codifica. Ritorna il messaggio. Se viene omesso, viene utilizzato il rilevamento BOM e i file senza BOM vengono letti come UTF-8.
- [`WriteTextFile`](#api-writetextfile) — Passare il percorso, il testo e la codifica opzionale. Sostituisce un file esistente e restituisce `true` al successo. La directory madre deve esistere.
- [`WriteTextFileEx`](#api-writetextfileex) — Richiede percorso, testo, booleano `overwrite` e facoltativamente la codifica. Restituisce `true` dopo la scrittura. Con `overwrite:false`, un file esistente o creato nello stesso momento causa un errore COM.
- [`FileExists`](#api-fileexists) — Passate un sentiero. Ritorna se si tratta di un file esistente accessibile.
- [`DirectoryExists`](#api-directoryexists) — Passate un sentiero. Ritorna se si tratta di una directory esistente accessibile.
- [`CreateDirectory`](#api-createdirectory) — Passare il percorso della directory richiesta. Crea directory mancanti e restituisce `true` se la directory esiste o è stata creata con successo.
- [`CombinePath`](#api-combinepath) — Passare una directory e un nome di file o un percorso relativo. Ritorna la stringa di percorso risultante.
- [`GetFileName`](#api-getfilename) — Restituisce l’ultimo componente del percorso indicato.
- [`GetDirectoryName`](#api-getdirectoryname) — Passate una stringa di percorso. Ritorna la porzione di directory, o una stringa vuota se non esiste.
- [`GetExtension`](#api-getextension) — Passate una stringa di percorso. Ritorna l'estensione inclusa il suo punto, o una stringa vuota se assente.
- [`GetTempDirectory`](#api-gettempdirectory) — Ritorna la directory temporanea di Windows con un separatore trail.
- [`GetTempFileName`](#api-gettempfilename) — Passare un prefisso e un'estensione. Ritorna il nome assoluto di un file unico appena creato. La scrittura è responsabile della cancellazione.

<a id="it-it-legacy-category:impostazioni-dello-script"></a>

- [`GetScriptSetting`](#api-getscriptsetting) — Restituisce l’impostazione salvata per la chiave testuale o il valore predefinito fornito.
- [`SetScriptSetting`](#api-setscriptsetting) — Passare una chiave string e un valore supportato. Ritorna `true` dopo la scrittura atomica o `false` in caso di guasto di accesso o limite di dimensioni.
- [`RemoveScriptSetting`](#api-removescriptsetting) — Passami una chiave a corda. Ritorna un Boolean che indica il successo; la chiave potrebbe già essere assente.
- [`ClearScriptSettings`](#api-clearscriptsettings) — Rimuove le impostazioni appartenenti a questa script e restituisce un Boolean che indica il successo.

<a id="it-it-legacy-category:diagnostica-registro-e-localizzazione"></a>

- [`IsDiagnosticTraceEnabled`](#api-isdiagnostictraceenabled) — Ritorna lo stato booleano di tracciamento diagnostico.
- [`TraceScript`](#api-tracescript) — Passate un codice diagnostico e un messaggio. Scrive al tracciamento quando abilitato. Non c'è valore di ritorno.
- [`GetLocalizedString`](#api-getlocalizedstring) — Passami una chiave a corda. Ritorna la corrispondente stringa localizzata.
- [`LogMessage`](#api-logmessage) — Registra un messaggio al livello indicato. Restituisce `false` se la registrazione è disattivata o se è stato raggiunto il limite.
- [`GetLastScriptingError`](#api-getlastscriptingerror) — Ritorna JSON con `schemaVersion` e `hasError`, più `method`, `hresult`, `code` e `message` quando viene registrato un errore. I risultati ordinari di `false` non lo definiscono.
- [`ClearLastScriptingError`](#api-clearlastscriptingerror) — Elimina l'ultimo errore API dello script corrente e restituisce `true`.

<a id="it-it-legacy-category:api-160--automazione-dei-documenti"></a>

- [`OpenDocument`](#api-opendocument) — Apre in modo sincrono un libro FB2 o FBD.

Vedere anche · [`NewDocument()`](#api-newdocument), [`CloseCurrentDocument()`](#api-closecurrentdocument), [`RunDocumentScript()`](#api-rundocumentscript), [`RunDocumentScriptEx()`](#api-rundocumentscriptex).

- [`CloseCurrentDocument`](#api-closecurrentdocument) — Chiude il libro corrente.
- [`CloseDocument`](#api-closedocument) — Apre un nuovo libro senza titolo e continua lo script.
- [`NewDocument`](#api-newdocument) — Crea un libro vuoto dal modello FB2 iniziale.

Vedere anche · [`OpenDocument()`](#api-opendocument), [`CloseCurrentDocument()`](#api-closecurrentdocument), [`ExitApplication()`](#api-exitapplication).

- [`IsDocumentOpen`](#api-isdocumentopen) — Indica se è aperto un libro.
- [`ExitApplication`](#api-exitapplication) — Pianifica la chiusura normale dell’editor.
- [`GetXML`](#api-getxml) — Restituisce l’XML corrente completo.

Vedere anche · [`GetXMLDocument()`](#api-getxmldocument), [`GetSourceText()`](#api-getsourcetext), [`SerializeCurrentDocument()`](#api-serializecurrentdocument), [`SetXML()`](#api-setxml).

- [`GetXMLDocument`](#api-getxmldocument) — Restituisce un DOM XML MSXML 6 indipendente.

Vedere anche · [`GetXML()`](#api-getxml), [`SetXMLDocument()`](#api-setxmldocument), [`ValidateXMLDocument()`](#api-validatexmldocument), [`GetSourceText()`](#api-getsourcetext).

- [`SetXML`](#api-setxml) — Applica una stringa XML al libro corrente.

Vedere anche · [`SetXMLDocument()`](#api-setxmldocument), [`ApplySourceText()`](#api-applysourcetext), [`ValidateXML()`](#api-validatexml), [`GetXML()`](#api-getxml).

- [`SetXMLDocument`](#api-setxmldocument) — Applica un DOM XML al libro corrente.

Vedere anche · [`GetXMLDocument()`](#api-getxmldocument), [`SetXML()`](#api-setxml), [`ApplySourceText()`](#api-applysourcetext), [`ValidateXMLDocument()`](#api-validatexmldocument).

- [`ValidateXML`](#api-validatexml) — Convalida una stringa XML secondo le regole FB2.

Vedere anche · [`ValidateXMLDocument()`](#api-validatexmldocument), [`ValidateDocument()`](#api-validatedocument), [`ValidateSourceText()`](#api-validatesourcetext), [`SetXML()`](#api-setxml).

- [`ValidateXMLDocument`](#api-validatexmldocument) — Convalida un DOM XML secondo le regole FB2.

Vedere anche · [`ValidateXML()`](#api-validatexml), [`ValidateDocument()`](#api-validatedocument), [`GetXMLDocument()`](#api-getxmldocument), [`SetXMLDocument()`](#api-setxmldocument).

- [`ValidateDocument`](#api-validatedocument) — Convalida il libro corrente.

Vedere anche · [`ValidateCurrentDocument()`](#api-validatecurrentdocument), [`ValidateXML()`](#api-validatexml), [`ValidateXMLDocument()`](#api-validatexmldocument), [`GetLastSourceDiagnostic()`](#api-getlastsourcediagnostic).

- [`SaveDocument`](#api-savedocument) — Salva il libro corrente.

Vedere anche · [`SaveCurrentDocument()`](#api-savecurrentdocument), [`SaveDocumentAs()`](#api-savedocumentas), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveDocumentAs`](#api-savedocumentas) — Salva il libro in un nuovo percorso.

Vedere anche · [`SaveCurrentDocumentAs()`](#api-savecurrentdocumentas), [`SaveDocument()`](#api-savedocument), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`GetDocumentEncoding`](#api-getdocumentencoding) — Restituisce la codifica di salvataggio.

Vedere anche · [`SetDocumentEncoding()`](#api-setdocumentencoding), [`GetXML()`](#api-getxml).

- [`SetDocumentEncoding`](#api-setdocumentencoding) — Imposta la codifica di salvataggio.

Vedere anche · [`GetDocumentEncoding()`](#api-getdocumentencoding), [`SetXML()`](#api-setxml).

- [`RunDocumentScript`](#api-rundocumentscript) — Esegue uno script ordinario sul libro corrente.
- [`ListFiles`](#api-listfiles) — Elenca i file.
- [`ListDirectories`](#api-listdirectories) — Elenca le cartelle.
- [`CopyFile`](#api-copyfile) — Copia un file.
- [`MoveFile`](#api-movefile) — Sposta o rinomina un file.
- [`GetFileInfo`](#api-getfileinfo) — Legge le informazioni su un file.
- [`GetFileHash`](#api-getfilehash) — Calcola l’impronta del contenuto di un file.
- [`AreSameFile`](#api-aresamefile) — Verifica se due percorsi indicano lo stesso file fisico.
- [`AreSameDirectory`](#api-aresamedirectory) — Verifica se due percorsi indicano la stessa cartella fisica.
- [`ListScripts`](#api-listscripts) — Elenca gli script registrati e la loro compatibilità con l’elaborazione in batch.
- [`GetScriptInfo`](#api-getscriptinfo) — Legge le informazioni su uno script e la revisione verificata per l’elaborazione in batch.
- [`SetCurrentViewMode`](#api-setcurrentviewmode) — Cambia la vista dell’editor.
- [`GetDocumentInfo`](#api-getdocumentinfo) — Legge lo stato del libro corrente.
- [`GetDocumentLocation`](#api-getdocumentlocation) — Legge la posizione del libro corrente.
- [`CanUndo`](#api-canundo) — Verifica se un’azione può essere annullata.
- [`CanRedo`](#api-canredo) — Verifica se un’azione annullata può essere ripristinata.
- [`Undo`](#api-undo) — Annulla un’azione nell’editor.
- [`Redo`](#api-redo) — Ripristina un’azione annullata nell’editor.
- [`RunDocumentScriptEx`](#api-rundocumentscriptex) — Esegue uno script del documento con argomenti e controlla le condizioni per l’esecuzione senza finestre di dialogo. Con `collectMessages:true`, i testi di `MsgBox` vengono restituiti nell’array `messages`. Gli altri dialoghi restano disponibili. L’opzione è incompatibile con `interactive:false`.
- [`IsBatchMode`](#api-isbatchmode) — Verifica se lo script viene eseguito in un contesto di elaborazione in batch.
- [`GetScriptArguments`](#api-getscriptarguments) — Legge gli argomenti dell’esecuzione corrente.
- [`SetScriptResult`](#api-setscriptresult) — Restituisce un risultato allo script chiamante.
- [`GetDocumentStatistics`](#api-getdocumentstatistics) — Conta parole, caratteri, paragrafi, capitoli, sezioni, immagini, note, commenti, collegamenti e allegati.
- [`GetBookMetadata`](#api-getbookmetadata) — Legge i metadati del libro, comprese le serie annidate e l’XML dell’annotazione.
- [`InspectDocumentFile`](#api-inspectdocumentfile) — Analizza un file FB2 o FBD senza aprirlo nell’editor.
- [`GetDocumentOutline`](#api-getdocumentoutline) — Elenca le sezioni nell’ordine del documento.
- [`GetDocumentLinks`](#api-getdocumentlinks) — Elenca i collegamenti e i riferimenti alle immagini.
- [`FindBrokenLinks`](#api-findbrokenlinks) — Trova i collegamenti interrotti.
- [`FindDuplicateIds`](#api-findduplicateids) — Trova gli identificatori duplicati.
- [`FindUnreferencedBinaries`](#api-findunreferencedbinaries) — Trova gli allegati privi di riferimenti interni.
- [`GetNotes`](#api-getnotes) — Restituisce note e commenti, il numero di riferimenti e la diagnostica.
- [`ListBinaries`](#api-listbinaries) — Elenca gli allegati binari.
- [`GetBinaryReferences`](#api-getbinaryreferences) — Individua i punti in cui è usato un allegato.
- [`GetBinaryHash`](#api-getbinaryhash) — Calcola lo SHA-256 di un allegato.
- [`FindDuplicateBinaries`](#api-findduplicatebinaries) — Raggruppa gli allegati con contenuto binario identico.
- [`GetCoverImage`](#api-getcoverimage) — Elenca le immagini assegnate come copertine.
- [`FindText`](#api-findtext) — Seleziona la corrispondenza più vicina.
- [`FindAllText`](#api-findalltext) — Restituisce il testo delle corrispondenze.
- [`ReplaceText`](#api-replacetext) — Sostituisce la corrispondenza più vicina o verifica prima la sostituzione.
- [`ReplaceAllText`](#api-replacealltext) — Sostituisce le corrispondenze nell’area indicata o verifica se si può applicare l’intera operazione.
- [`CountMatches`](#api-countmatches) — Conta le corrispondenze.
- [`GoToElement`](#api-gotoelement) — Va a un elemento FB2 tramite il suo identificatore.
- [`GoToSourcePosition`](#api-gotosourceposition) — Sposta il cursore in una posizione del codice XML.
- [`SelectElement`](#api-selectelement) — Seleziona il testo di un elemento del DOM.
- [`SetBookMetadata`](#api-setbookmetadata) — Aggiorna i campi indicati conservando le serie annidate e l’XML dell’annotazione.
- [`RenameElementId`](#api-renameelementid) — Rinomina un identificatore univoco e aggiorna i riferimenti interni.
- [`GenerateUniqueElementId`](#api-generateuniqueelementid) — Trova un identificatore XML inutilizzato.
- [`RenumberNotes`](#api-renumbernotes) — Rinumera le etichette numeriche delle note o dei commenti.
- [`GetImportFormats`](#api-getimportformats) — Elenca i formati di importazione disponibili.
- [`GetExportFormats`](#api-getexportformats) — Elenca i formati di esportazione disponibili.
- [`ImportDocument`](#api-importdocument) — Importa un libro nell’editor.
- [`ExportDocument`](#api-exportdocument) — Esporta una copia dello stato attuale del libro.
- [`ConvertFile`](#api-convertfile) — Converte un file senza aprirlo nell’editor.
- [`NormalizeDocumentStructure`](#api-normalizedocumentstructure) — Individua o rimuove le sezioni vuote.
- [`MergeSections`](#api-mergesections) — Unisce sezioni adiacenti con lo stesso elemento padre. Nella vista Codice passa solo gli ID delle sezioni come stringhe. Nelle viste Corpo e Descrizione puoi passare anche elementi MSHTML con un ID.
- [`RenameBinary`](#api-renamebinary) — Rinomina un allegato e aggiorna i relativi riferimenti.
- [`SetCoverImage`](#api-setcoverimage) — Assegna un’immagine alla copertina.
- [`RemoveCoverImage`](#api-removecoverimage) — Rimuove le assegnazioni di immagini alle copertine.
- [`ShowForm`](#api-showform) — Mostra un modulo e restituisce i valori immessi.
- [`ShowTable`](#api-showtable) — Mostra un rapporto in formato tabellare ordinabile.
- [`ShowTextReport`](#api-showtextreport) — Mostra un rapporto testuale con ricerca.
- [`ShowPreview`](#api-showpreview) — Confronta il testo riga per riga, mostra le statistiche e permette di nascondere le righe invariate.

<!-- scripting-api-pl-PL -->

<a id="reference-pl-pl"></a>

# Dokumentacja API skryptów użytkownika

API 1.6.0 jest dostępne jako `window.external` w Microsoft JScript/MSHTML. Obejmuje 185 nazwy publiczne: 25 z klasycznego FBE 2.7.9, 10 dodanych do typowanego interfejsu COM FBE Next oraz 150 w rozszerzonym mechanizmie wywołań.

Przed wywołaniem rozszerzenia sprawdź `HasScriptingMethod(name)`. Argumenty są pozycyjne. Każdy przykład z `function Run()` zapisz w osobnym pliku JS.

Zwykły .js działa w MSHTML otwartej książki. Skrypt .batch.js działa w osobnym kontekście JScript. Oba wywołują API edytora przez window.external.

<a id="pl-pl-batch-script-examples"></a>

## Przykłady skryptów wsadowych (.batch.js)

Te przykłady łączą metody Scripting API do przetwarzania książek i plików oraz tworzenia raportów. Skrypt wsadowy (.batch.js) może też uruchamiać zwykłe skrypty użytkownika. Skopiuj przykład, dostosuj ścieżki bezwzględne, zapisz plik w UTF-8 w folderze skryptów użytkownika i uruchom go z menu Skrypty.

<a id="pl-pl-batch-example-library"></a>

### Audyt biblioteki

<!-- batch-example-code -->

<a id="pl-pl-batch-example-attachments"></a>

### Audyt załączników

<!-- batch-example-code -->

<a id="pl-pl-batch-example-structure"></a>

### Sprawdzanie struktury i przypisów

<!-- batch-example-code -->

<a id="pl-pl-batch-example-replace"></a>

### Podgląd zamiany zbiorczej

<!-- batch-example-code -->

<a id="pl-pl-batch-example-convert"></a>

### Konwersja folderu

<!-- batch-example-code -->

<a id="pl-pl-batch-example-form"></a>

### Formularz parametrów i raport

<!-- batch-example-code -->

<a id="pl-pl-practical-api-examples"></a>

## Praktyczne przykłady użycia API

Zwykłe skrypty działają na otwartej książce, a skrypty wsadowe przetwarzają wiele książek. Pełne przykłady opisują uruchamianie, oczekiwany wynik i ograniczenia.

- Przetwarzanie wsadowe książek ([rosyjski](#practical-api-batch-ui) · [angielski](#en-practical-api-batch-ui))
- Formularz parametrów ([rosyjski](#practical-api-form) · [angielski](#en-practical-api-form))
- Raport tabelaryczny ([rosyjski](#practical-api-table) · [angielski](#en-practical-api-table))
- Podgląd zmian ([rosyjski](#practical-api-preview) · [angielski](#en-practical-api-preview))
- Raport tekstowy ([rosyjski](#practical-api-text) · [angielski](#en-practical-api-text))
- Potwierdzanie zmiany ([rosyjski](#practical-api-confirm) · [angielski](#en-practical-api-confirm))

<a id="pl-pl-fbe-286-compatibility"></a>

## Zgodność z API FBE 2.8.6

Wspólne nazwy ułatwiają przenoszenie skryptów. Sprawdź argumenty, wyniki i tryb edytora. Nie weryfikowano bezpośrednio zachowania FBE 2.8.6.

| Metoda FBE 2.8.6 | Kategoria | Implementacja w FBE Next |
| --- | --- | --- |
| [`GetXMLDocument()`](#api-getxmldocument) | Ta sama nazwa z dodatkowym działaniem | Niezależny DOM MSXML 6 z migawki XML. |
| [`GetXML()`](#api-getxml) | Ta sama nazwa z dodatkowym działaniem | Tekst źródłowy z uzupełnionym kodowaniem w deklaracji. ([`GetSourceText`](#api-getsourcetext)) |
| [`SetXMLDocument(doc)`](#api-setxmldocument) | Ta sama nazwa z dodatkowym działaniem | Sprawdza DOM i stosuje XML. Nazwa operacji cofania jest opcjonalna. |
| [`SetXML(xml)`](#api-setxml) | Ta sama nazwa z dodatkowym działaniem | Sprawdza i stosuje ciąg XML. Nazwa operacji cofania jest opcjonalna. ([`ApplySourceText`](#api-applysourcetext)) |
| [`SaveDocument()`](#api-savedocument) | Funkcja pośrednicząca dla zgodności | Zapisuje bieżącą książkę wspólnym mechanizmem. ([`SaveCurrentDocument`](#api-savecurrentdocument)) |
| [`SaveDocumentAs(path)`](#api-savedocumentas) | Ta sama nazwa z dodatkowym działaniem | Zapisuje pod nową ścieżką. Nadpisanie wymaga jawnej zgody. ([`SaveCurrentDocumentAs`](#api-savecurrentdocumentas)) |
| [`SaveDocumentCopy(path)`](#api-savedocumentcopy) | Istniejąca metoda FBE Next | Zapisuje niezależną kopię, domyślnie bez nadpisywania. |
| [`OpenDocument(path)`](#api-opendocument) | Samodzielna implementacja | Otwiera książkę ze sterownika `.batch.js` i obsługuje niezapisane zmiany. |
| [`NewDocument()`](#api-newdocument) | Samodzielna implementacja | Tworzy czysty dokument bez ścieżki ze sterownika `.batch.js`. |
| [`ValidateDocument()`](#api-validatedocument) | Funkcja pośrednicząca dla zgodności | Zwraca wynik logiczny sprawdzenia bieżącej książki. ([`ValidateCurrentDocument`](#api-validatecurrentdocument)) |
| [`ValidateXMLDocument(doc)`](#api-validatexmldocument) | Samodzielna implementacja | Sprawdza przekazany DOM walidatorem FB2. |
| [`ValidateXML(xml)`](#api-validatexml) | Samodzielna implementacja | Sprawdza przekazany ciąg walidatorem FB2. |
| [`IsDocumentModified()`](#api-isdocumentmodified) | Istniejąca metoda FBE Next | Wskazuje niezapisane zmiany. |
| [`GetDocumentEncoding()`](#api-getdocumentencoding) | Samodzielna implementacja | Kodowanie zapisu lub deklaracja w trybie źródła. |
| [`SetDocumentEncoding(encoding)`](#api-setdocumentencoding) | Samodzielna implementacja | Sprawdza i ustawia kodowanie. |
| [`SelectFolder()`](#api-selectfolder) | Tak | Wybiera istniejący folder. |
| [`SelectFile()`](#api-selectfile) | Tak | Wybiera istniejący plik. |
| [`SelectSaveFile()`](#api-selectsavefile) | Tak | Wybiera ścieżkę zapisu i prosi o potwierdzenie zastąpienia pliku. |
| [`CloseDocument()`](#api-closedocument) | Tak | Otwiera pustą książkę bez tytułu i kontynuuje skrypt. |

Dodaj `"executionMode":"classic-286"` do Script Card sterującego `.js`. Klasyczne polecenia edycji i zapisu kończą się bez wartości lub zgłaszają wyjątek. Walidacja zwraca `true` albo zgłasza wyjątek. Okna z argumentami pozycyjnymi zwracają ścieżkę lub pusty ciąg. Ciąg z obiektem JSON w `SelectFolder` lub `SelectSaveFile` wybiera kontrakt Next.

[Kontrakty i przykład po rosyjsku](#fbe-286-compatibility) · [Kontrakty i przykład po angielsku](#en-fbe-286-compatibility)

## Dokumentacja metod

<a id="pl-pl-legacy-category:wersja-api-i-środowisko-skryptu"></a>

- [`GetScriptingApiVersion`](#api-getscriptingapiversion) — Wraca wersję API skryptów jako ciąg, obecnie `"1.6.0"`.
- [`HasScriptingMethod`](#api-hasscriptingmethod) — Przyjmuje nazwę publicznej metody jako ciąg znaków. Zwraca `true`, jeśli edytor udostępnia metodę, w przeciwnym razie `false`.
- [`GetScriptingCapabilities`](#api-getscriptingcapabilities) — Zwraca obiekt JSON z polami `schemaVersion`, `apiVersion` i flagami obsługiwanych funkcji.
- [`GetCurrentScriptPath`](#api-getcurrentscriptpath) — Wraca absolutną ścieżkę aktywnego skryptu lub pusty ciąg poza kontekstem skryptu.
- [`GetCurrentScriptDirectory`](#api-getcurrentscriptdirectory) — Zwraca katalog uruchomionego skryptu z separatorem na końcu lub pusty ciąg znaków poza kontekstem wykonania.
- [`GetCurrentScriptName`](#api-getcurrentscriptname) — Wraca nazwa wyświetlania aktywnego skryptu lub pusty ciąg poza kontekstem skryptu.
- [`GetCurrentScriptId`](#api-getcurrentscriptid) — Zwraca zarejestrowany UID skryptu lub pusty ciąg dla niezarejestrowanego skryptu lub braku kontekstu.
- [`GetScriptsRootDirectory`](#api-getscriptsrootdirectory) — Zwraca absolutny korzeń, pod którym redaktor odkrywa skrypty.
- [`GetInterfaceLanguage`](#api-getinterfacelanguage) — Zwraca kod języka interfejsu, np. `pl-PL`.
- [`GetCurrentViewMode`](#api-getcurrentviewmode) — Zwraca `design`, `description` lub `source`. Gdy żadna książka nie jest otwarta, zwraca pusty ciąg znaków `""`. Aby sprawdzić, czy książka jest otwarta, użyj `IsDocumentOpen()`.
- [`IsDocumentModified`](#api-isdocumentmodified) — Zwraca, czy otwarty dokument nie zawiera zapisywanych zmian.

Zobacz też · [`SaveDocument()`](#api-savedocument), [`GetDocumentInfo()`](#api-getdocumentinfo).


<a id="pl-pl-legacy-category:ścieżki-dokumentu-i-środowisko"></a>

- [`GetDocumentFilePath`](#api-getdocumentfilepath) — Powraca znormalizowaną bieżącą ścieżkę dokumentu. Niezachowywane dokumenty lub ścieżka, której nie można znormalizować, wywołują pusty łańcuch.
- [`GetDocumentFileName`](#api-getdocumentfilename) — Wraca nazwę pliku bieżącego dokumentu lub pusty ciąg przed pierwszym zapisem.
- [`GetDocumentDirectory`](#api-getdocumentdirectory) — Zwraca katalog książki bez separatora na końcu. Wyjątkiem jest katalog główny dysku. Jeśli ścieżka jest niedostępna, zwraca pusty ciąg znaków.
- [`GetStylePath`](#api-getstylepath) — Wraca absolutną ścieżkę do katalogu stylów edytorów.
- [`GetProgramVersion`](#api-getprogramversion) — Zwraca wersję aplikacji jako ciąg znaków. Wersję API zwraca `GetScriptingApiVersion()`.
- [`GetUUID`](#api-getuuid) — Generuje UUID i zwraca go jako ciąg wielkich liter bez nawiasów klamrowych.
- [`GetNBSP`](#api-getnbsp) — Zwraca spację nierozdzielającą U+00A0 niezależnie od sposobu jej wyświetlania.
- [`IsFastMode`](#api-isfastmode) — Wraca, czy redaktor jest w trybie szybkim.
- [`GetViewWidth`](#api-getviewwidth) — Wraca szerokość widoku w pikselach.
- [`GetViewHeight`](#api-getviewheight) — Powraca wysokość widoku w pikslach.

<a id="pl-pl-legacy-category:edycja-dom-cofanie-operacji-i-źródłowy-xml"></a>

- [`BeginUndoUnit`](#api-beginundounit) — Otwiera nazwaną grupę w historii cofania zmian wizualnego DOM wskazanego dokumentu MSHTML. Grupa nie obejmuje zmian wprowadzonych w edytorze Scintilla w widoku kodu.
- [`EndUndoUnit`](#api-endundounit) — Zamyka grupę w historii wizualnego DOM tego samego dokumentu MSHTML. Metodę zwykle wywołuje się w bloku `finally`. Nie wpływa na historię edytora Scintilla.
- [`inflateBlock`](#api-inflateblock) — Przeczytaj lub ustaw własność indeksowaną Boolean dla elementu paragrafu. Na przykład przypisz `window.external.inflateBlock(element) = true` w Microsoft JScript.
- [`InflateParagraphs`](#api-inflateparagraphs) — Uwidacznia puste akapity we wskazanym elemencie MSHTML.
- [`SetStyleEx`](#api-setstyleex) — Prześlij dokument MSHTML, element docelowy i nazwę stylu, aby zastosować rozszerzony styl edytoru. Nie ma wartości zwrotnej.
- [`BeginDocumentUpdate`](#api-begindocumentupdate) — Prześlij etykietę Undo i JSON `{}` lub `{"suspendRedraw":true}`. Wraca znak dla edycji grupy. W przypadku wystąpienia wyjątku zmiany nie są odwrócone.
- [`EndDocumentUpdate`](#api-enddocumentupdate) — Przekaż token zwrócony przez `BeginDocumentUpdate`. Zamyka najgłębszą grupę i zwraca `true` na sukces.
- [`GetSourceText`](#api-getsourcetext) — Powraca pełny XML FB2/FBD jako ciąg.

Zobacz też · [`GetXML()`](#api-getxml), [`GetXMLDocument()`](#api-getxmldocument), [`ApplySourceText()`](#api-applysourcetext), [`SerializeCurrentDocument()`](#api-serializecurrentdocument).

- [`ValidateSourceText`](#api-validatesourcetext) — Przekaż kandydat XML jako ciąg. Powraca, czy XML przeszedł weryfikację, z informacjami dostępnymi za pośrednictwem `GetLastSourceDiagnostic()`.

Zobacz też · [`ValidateXML()`](#api-validatexml), [`ValidateCurrentDocument()`](#api-validatecurrentdocument), [`SetXML()`](#api-setxml).

- [`GetLastSourceDiagnostic`](#api-getlastsourcediagnostic) — Zwraca diagnostykę ostatniej operacji XML jako JSON z polami `valid`, `message`, `line` i `column`.
- [`ApplySourceText`](#api-applysourcetext) — Stosuje tekst XML w książce z etykietą operacji cofania. Najpierw zamknij grupy otwarte przez `BeginDocumentUpdate`.

Zobacz też · [`SetXML()`](#api-setxml), [`SetXMLDocument()`](#api-setxmldocument), [`GetSourceText()`](#api-getsourcetext), [`ValidateSourceText()`](#api-validatesourcetext).

- [`ValidateCurrentDocument`](#api-validatecurrentdocument) — Prześlij ciąg znaków opcji JSON, zazwyczaj `{}`. Wraca JSON z `status`, `valid`, `diagnosticsComplete`, `errors` i `warnings` bez modyfikacji książki.

Zobacz też · [`ValidateDocument()`](#api-validatedocument), [`ValidateXML()`](#api-validatexml), [`ValidateXMLDocument()`](#api-validatexmldocument).


<a id="pl-pl-legacy-category:zapisywanie-i-serializacja"></a>

„Zapisz” i „Zapisz jako” aktualizują ścieżkę lub punkt zapisu po powodzeniu i odrzucają niezastosowane zmiany źródła. Kopia i serializacja odczytują aktualne źródło bez zmian książki, historii cofania, zaznaczenia ani kodowania. Skrót wymaga otwartego dokumentu i aktywnego skryptu. Przed wywołaniem zamknij grupy cofania.

- [`SaveCurrentDocument`](#api-savecurrentdocument) — Zwraca `true` po zapisaniu książki, która ma już nazwę pliku. Dla nowej książki użyj polecenia „Zapisz jako”. Zewnętrzna zmiana pliku powoduje `document-modified-externally`. Można aktualizować wpisy ZIP. Zapis z powrotem do RAR nie jest obsługiwany.

Zobacz też · [`SaveDocument()`](#api-savedocument), [`SaveCurrentDocumentAs()`](#api-savecurrentdocumentas), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveCurrentDocumentAs`](#api-savecurrentdocumentas) — Przyjmuje bezwzględną ścieżkę `.fb2` lub `.fbd` oraz parametr logiczny `overwrite`. Zwraca `true` po zapisaniu i uaktualnieniu bieżącej ścieżki. Przy `overwrite:false` istniejący plik pozostaje bez zmian.

Zobacz też · [`SaveDocumentAs()`](#api-savedocumentas), [`SaveCurrentDocument()`](#api-savecurrentdocument), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveDocumentCopy`](#api-savedocumentcopy) — Przyjmuje bezwzględną ścieżkę `.fb2` lub `.fbd` oraz parametr logiczny `overwrite`. Zwraca `true` po zapisaniu niezależnej kopii. Bieżący plik, jego alias i kontener archiwum nie mogą być celem.

Zobacz też · [`SaveDocument()`](#api-savedocument), [`SaveDocumentAs()`](#api-savedocumentas), [`SaveSerializedDocumentCopy()`](#api-saveserializeddocumentcopy).

- [`SerializeCurrentDocument`](#api-serializecurrentdocument) — Zwraca pełny XML FB2/FBD jako ciąg JScript w UTF-16. Nieprawidłowy źródłowy XML lub przekroczenie limitu rozmiaru powoduje błąd COM.

Zobacz też · [`GetXML()`](#api-getxml), [`GetSourceText()`](#api-getsourcetext), [`SaveSerializedDocumentCopy()`](#api-saveserializeddocumentcopy).

- [`SaveSerializedDocumentCopy`](#api-saveserializeddocumentcopy) — Przyjmuje bezwzględną ścieżkę docelową i ciąg zawierający obiekt JSON. `format` i `encoding` określają format i kodowanie, a logiczny `overwrite` zezwala na zastąpienie pliku. Wartości domyślne to `current`, `current` i `false`. Format musi odpowiadać rozszerzeniu. Po zapisaniu kopii zwraca `true`. `format`: `current`, `fb2`, `fbd`. `encoding`: `current`, `utf-8`.

<a id="pl-pl-legacy-category:zaznaczenie-i-zakładki"></a>

- [`CreateSelectionBookmark`](#api-createselectionbookmark) — Zwraca nieprzezroczysty token dla bieżącego wyboru. Token należał do tego zapisu.
- [`RestoreSelectionBookmark`](#api-restoreselectionbookmark) — Przekaż znak. Zwraca `true` po przywróceniu, lub `false` jeśli wybór nie może zostać przywrócony.
- [`ReleaseSelectionBookmark`](#api-releaseselectionbookmark) — Przekaż znak. Zwraca `true` po wydaniu lub `false` za nieznany lub już wydany token.
- [`GetSelectionText`](#api-getselectiontext) — Wraca wybrany prosty tekst lub pusty ciąg, gdy nie jest wybrany tekst.
- [`GetSelectionHtml`](#api-getselectionhtml) — Zwraca zaznaczenie w formacie HTML. W widoku kodu źródłowego zabezpiecza znaki specjalne tekstu.
- [`GetSelectionInfo`](#api-getselectioninfo) — Wraca JSON z `schemaVersion`, `view`, `type`, `textLength` i `controlCount`.

<a id="pl-pl-legacy-category:okna-dialogowe-i-wprowadzanie-danych"></a>

Okna plików przyjmują opcje jako ciąg JSON. Zależnie od okna można użyć `title`, `initialDirectory`, `initialFileName`, `defaultExtension`, `multiSelect` i maksymalnie 32 filtrów z `name` i `pattern`. Stany: `ok`, `cancelled`, `error` (z `code`, `hresult` i `message`). Okna służą wyłącznie do wyboru ścieżek.

- [`MsgBox`](#api-msgbox) — Prześlij łańcuch wiadomości, aby wyświetlić klasyczne pole wiadomości. Nie ma wartości zwrotnej.
- [`AskYesNo`](#api-askyesno) — Przekaż pytania. Zwraca `true` tylko wtedy, gdy użytkownik wybierze Tak.
- [`InputBox`](#api-inputbox) — Przesyłka, tytuł i wiersz wartości początkowej. Wraca wprowadzony tekst lub pusty ciąg w przypadku anulowania. Sprawdź `GetModalResult()`, aby odróżnić puste wejście od odwołania.
- [`GetModalResult`](#api-getmodalresult) — Zwraca wynik liczbowy klasycznego okna wprowadzania danych: zwykle `6` po potwierdzeniu i `2` po anulowaniu.
- [`SelectOpenFile`](#api-selectopenfile) — Przyjmuje opcje jako ciąg JSON. Zwraca `path` dla jednego istniejącego pliku lub `paths` przy `multiSelect:true`.
- [`SelectSaveFile`](#api-selectsavefile) — Przyjmuje opcje jako ciąg JSON i zwraca ścieżkę docelową `path`. Windows prosi o potwierdzenie zastąpienia istniejącego pliku. Okno nie zapisuje danych i nie obsługuje wyboru wielokrotnego.
- [`SelectFolder`](#api-selectfolder) — Przyjmuje opcje jako ciąg JSON bez filtrów plików. Zwraca `path` lub `paths` istniejących folderów.
- [`SelectFile`](#api-selectfile) — Wybiera istniejący plik.
- [`SelectFiles`](#api-selectfiles) — Wybiera kilka plików. `new VBArray(value).toArray()`.
- [`InputBoxEx`](#api-inputboxex) — Prześlij ciąg JSON zawierający opcjonalne pola ciągów `title`, `prompt` i `value`. Wraca JSON z `accepted` i `value` przy normalnym zakończeniu lub obiektem błędu. Wynik modalny pozostaje niezmieniony.
- [`ShowMessage`](#api-showmessage) — Przesłanie wiadomości, tytuł, układ przycisków i ciągu znaków ikony. Wraca JSON z `status` i wybranym `button`.
- [`SelectFromList`](#api-selectfromlist) — Prześlij ciąg znaków obiektów opcji JSON z elementami i ich identyfikatorami. Wraca wynik JSON z `selectedId` na sukces.
- [`SelectMultipleFromList`](#api-selectmultiplefromlist) — Prześlij ciąg znaków obiektów opcji JSON z elementami i ich identyfikatorami. Wraca wynik JSON z możliwie pustym arrayem `selectedIds` na sukces.
- [`ChooseColor`](#api-choosecolor) — Otwiera selektor ze wskazanym kolorem początkowym. Zwraca JSON z kolorem `#RRGGBB` albo ze stanem anulowania lub błędu.

<a id="pl-pl-legacy-category:schowek"></a>

- [`GetClipboardText`](#api-getclipboardtext) — Wraca tekst prosty Unicode lub pusty ciąg, gdy nie ma dostępnego formatu tekstu prosty.
- [`SetClipboardText`](#api-setclipboardtext) — Prześlij tekst z Unicode do publikacji. Zwraca `true` w przypadku sukcesu i powoduje błąd COM w przypadku awarii.
- [`GetClipboardHtml`](#api-getclipboardhtml) — Wraca wyodrębniony fragment HTML jako ciąg lub pusty ciąg, gdy nie ma użytecznego HTML.
- [`SetClipboardHtml`](#api-setclipboardhtml) — Oczyszcza fragment HTML i zapisuje go w schowku wraz z wersją tekstową. Zwraca `true` po udanej operacji.

<a id="pl-pl-legacy-category:metadane-książki-i-gatunki"></a>

- [`GenrePopup`](#api-genrepopup) — Prześlij element MSHTML i współrzędne ekranu w pikselach. Wraca wybrany identyfikator gatunku lub `null` w przypadku anulowania.
- [`GetExtendedStyle`](#api-getextendedstyle) — Przekaż identyfikację elementu jako ciąg. Powraca, czy jest włączony jego rozszerzony styl.
- [`DescShowElement`](#api-descshowelement) — Zmienia ustawienie widoczności elementu opisu wskazanego przez identyfikator.
- [`DescShowMenu`](#api-descshowmenu) — Prześlij element przycisku menu i współrzędne ekranu w pikselach. Zwraca wybrany identyfikator elementu lub wynik pusty.

<a id="pl-pl-legacy-category:pasek-stanu-postęp-i-anulowanie"></a>

- [`SetStatusBarText`](#api-setstatusbartext) — Prześlij łańcuch, aby ustawić klasyczną wiadomość z paskiem stanu. Nie ma wartości zwrotnej.
- [`BeginProgress`](#api-beginprogress) — Otwiera okno postępu z tytułem i wartością maksymalną. Zwraca token.
- [`SetProgress`](#api-setprogress) — Prześlij token postępu, wartość numericzną i ciąg wiadomości. Zwraca `true` na sukces.
- [`IsProgressCancelled`](#api-isprogresscancelled) — Sprawdza na podstawie tokena postępu, czy użytkownik anulował operację.
- [`EndProgress`](#api-endprogress) — Zamyka okno postępu za pomocą tokena i zwraca `true`.
- [`PushStatusBarText`](#api-pushstatusbartext) — Prześlij łańcuch, aby wyświetlić go na statusach aktywnego skryptu. Zwraca token za wystawienie.
- [`PopStatusBarText`](#api-popstatusbartext) — Przekaż token na górny wpis. Zwraca `true`; nieważny lub wyłączony token powoduje błąd COM.
- [`ClearStatusBarText`](#api-clearstatusbartext) — Czyści stos komunikatów paska stanu bieżącego skryptu i zwraca `true`.

<a id="pl-pl-legacy-category:załączniki-pliki-tekstowe-i-ścieżki"></a>

Pliki tekstowe obsługują `utf-8`, `utf-8-bom`, `utf-16le` i `windows-1251`. Limit wynosi 8 MiB. Ścieżki względne są liczone od katalogu roboczego edytora. Katalog skryptu zwraca `GetCurrentScriptDirectory()`.

- [`GetBinarySize`](#api-getbinarysize) — Przekaż dane Base64 jako ciąg. Powraca rozkodowany rozmiar w bajtów.
- [`SaveBinary`](#api-savebinary) — Przekaż przeznaczenie, dane Base64 i Boolean prompt. Zwraca `true` po całkowitym zapisanie lub `false` w przypadku anulowania lub awarii.
- [`GetImageDimsByPath`](#api-getimagedimsbypath) — Przekaż ścieżkę obrazu. Wraca łańcuch wymiarowy, taki jak `640x480` lub pusty łańcuch w przypadku błędu.
- [`GetImageDimsByData`](#api-getimagedimsbydata) — Prześlij dane obrazowe przyjęte metodą COM. Zwraca wymiary takie jak `640x480` lub pusty ciąg w przypadku błędu.
- [`GetBinaryInfo`](#api-getbinaryinfo) — Zwraca właściwości załącznika jako JSON. Pole `size` określa rozmiar w bajtach.
- [`GenerateUniqueBinaryId`](#api-generateuniquebinaryid) — Normalizuje wybraną nazwę i zwraca wolny identyfikator załącznika, dodając przyrostek w razie konfliktu.
- [`AddBinaryFromFile`](#api-addbinaryfromfile) — Dodaje załącznik z pliku z wybranym identyfikatorem i opcjonalnym typem MIME. Zwraca rzeczywiście przypisany identyfikator.
- [`ReplaceBinaryFromFile`](#api-replacebinaryfromfile) — Zastępuje zawartość załącznika wskazanego przez identyfikator. Typ MIME jest opcjonalny. Zwraca `true` po udanej operacji.
- [`RemoveBinary`](#api-removebinary) — Usuwa załącznik na podstawie identyfikatora. Domyślna wartość `removeReferences` to `false`. Nieznany identyfikator lub odwołania, których nie da się bezpiecznie usunąć, powodują błąd COM.
- [`SaveAllBinaries`](#api-saveallbinaries) — Przejść katalog wyjściowy i opcjonalnie politykę przepisania. Zwraca JSON z liczbami `saved`, `skipped`, `errors` i wyników na obiekt.
- [`ReadTextFile`](#api-readtextfile) — Prześlij ścieżkę pliku i opcjonalnie kodowanie. Odesłał tekst. W przypadku pominięcia, wykrywanie BOM jest używane, a pliki bez BOM są odczytywane jako UTF-8.
- [`WriteTextFile`](#api-writetextfile) — Prześlij ścieżkę, tekst i opcjonalne kodowanie. Zastępuje istniejący plik i zwraca `true` na sukces. Przepisy rodzice muszą istnieć.
- [`WriteTextFileEx`](#api-writetextfileex) — Przyjmuje ścieżkę, tekst, parametr logiczny `overwrite` i opcjonalnie kodowanie. Zwraca `true` po zapisie. Przy `overwrite:false` istniejący lub równolegle utworzony plik powoduje błąd COM.
- [`FileExists`](#api-fileexists) — Przejmij ścieżkę. Powraca, czy jest to dostępny istniejący plik.
- [`DirectoryExists`](#api-directoryexists) — Przejmij ścieżkę. Powraca, czy jest to dostępny istniejący katalog.
- [`CreateDirectory`](#api-createdirectory) — Przekaż żądaną ścieżkę katalogu. Tworzy brakujące katalogi i zwraca `true`, jeśli katalog istnieje lub został powstał z powodzeniem.
- [`CombinePath`](#api-combinepath) — Prześlij katalog i nazwę pliku lub względną ścieżkę. Powraca powstały ciąg ścieżki.
- [`GetFileName`](#api-getfilename) — Zwraca ostatni składnik podanej ścieżki.
- [`GetDirectoryName`](#api-getdirectoryname) — Przekaż sznurkę ścieżki. Wraca część katalogu lub pusty łańcuch, jeśli nie.
- [`GetExtension`](#api-getextension) — Przekaż sznurkę ścieżki. Wraca rozszerzenie, w tym jego kropkę, lub pusty ciąg, jeśli nie ma.
- [`GetTempDirectory`](#api-gettempdirectory) — Wraca do katalogu tymczasowego systemu Windows z separatorem.
- [`GetTempFileName`](#api-gettempfilename) — Wybór przejść prefiks i przedłużenie. Zwraca absolutną nazwę nowo utworzonego unikalnego pliku. Scenariusz jest odpowiedzialny za jego usunięcie.

<a id="pl-pl-legacy-category:ustawienia-skryptu"></a>

- [`GetScriptSetting`](#api-getscriptsetting) — Zwraca ustawienie zapisane pod kluczem tekstowym albo podaną wartość domyślną.
- [`SetScriptSetting`](#api-setscriptsetting) — Prześlij klawiszek i wspierane wartości. Zwraca `true` po pisaniu atomowym lub `false` w przypadku awarii dostępu lub ograniczenia wielkości.
- [`RemoveScriptSetting`](#api-removescriptsetting) — Przekaż mi klucz. Zwraca boolean wskazujący sukces; klucz może już być nieobecny.
- [`ClearScriptSettings`](#api-clearscriptsettings) — Usunięcie ustawień należących do tego skryptu i przywrócenie Boolean wskazujący sukces.

<a id="pl-pl-legacy-category:diagnostyka-dziennik-i-lokalizacja"></a>

- [`IsDiagnosticTraceEnabled`](#api-isdiagnostictraceenabled) — Wraca do boolejskiego stanu wykrywania diagnostyki.
- [`TraceScript`](#api-tracescript) — Przekaż kod diagnostyczny i wiadomość. Piszę do śledzenia, gdy jest to możliwe. Nie ma wartości zwrotnej.
- [`GetLocalizedString`](#api-getlocalizedstring) — Przekaż mi klucz. Wraca odpowiedni lokalny ciąg.
- [`LogMessage`](#api-logmessage) — Zapisuje komunikat na podanym poziomie. Zwraca `false`, gdy rejestrowanie jest wyłączone lub osiągnięto limit.
- [`GetLastScriptingError`](#api-getlastscriptingerror) — Wraca JSON z `schemaVersion` i `hasError`, plus `method`, `hresult`, `code` i `message`, gdy został zarejestrowany błąd. Zwykłe wyniki `false` nie określają go.
- [`ClearLastScriptingError`](#api-clearlastscriptingerror) — Wyczyszcza ostatni błąd API bieżącego skryptu i zwraca `true`.

<a id="pl-pl-legacy-category:api-160--automatyzacja-dokumentów"></a>

- [`OpenDocument`](#api-opendocument) — Otwiera synchronicznie książkę FB2 lub FBD.

Zobacz też · [`NewDocument()`](#api-newdocument), [`CloseCurrentDocument()`](#api-closecurrentdocument), [`RunDocumentScript()`](#api-rundocumentscript), [`RunDocumentScriptEx()`](#api-rundocumentscriptex).

- [`CloseCurrentDocument`](#api-closecurrentdocument) — Zamyka bieżącą książkę.
- [`CloseDocument`](#api-closedocument) — Otwiera pustą książkę bez tytułu i kontynuuje skrypt.
- [`NewDocument`](#api-newdocument) — Tworzy pustą książkę z początkowego szablonu FB2.

Zobacz też · [`OpenDocument()`](#api-opendocument), [`CloseCurrentDocument()`](#api-closecurrentdocument), [`ExitApplication()`](#api-exitapplication).

- [`IsDocumentOpen`](#api-isdocumentopen) — Sprawdza, czy książka jest otwarta.
- [`ExitApplication`](#api-exitapplication) — Planuje standardowe zamknięcie edytora.
- [`GetXML`](#api-getxml) — Zwraca pełny bieżący XML.

Zobacz też · [`GetXMLDocument()`](#api-getxmldocument), [`GetSourceText()`](#api-getsourcetext), [`SerializeCurrentDocument()`](#api-serializecurrentdocument), [`SetXML()`](#api-setxml).

- [`GetXMLDocument`](#api-getxmldocument) — Zwraca niezależny DOM XML MSXML 6.

Zobacz też · [`GetXML()`](#api-getxml), [`SetXMLDocument()`](#api-setxmldocument), [`ValidateXMLDocument()`](#api-validatexmldocument), [`GetSourceText()`](#api-getsourcetext).

- [`SetXML`](#api-setxml) — Stosuje ciąg XML do bieżącej książki.

Zobacz też · [`SetXMLDocument()`](#api-setxmldocument), [`ApplySourceText()`](#api-applysourcetext), [`ValidateXML()`](#api-validatexml), [`GetXML()`](#api-getxml).

- [`SetXMLDocument`](#api-setxmldocument) — Stosuje DOM XML do bieżącej książki.

Zobacz też · [`GetXMLDocument()`](#api-getxmldocument), [`SetXML()`](#api-setxml), [`ApplySourceText()`](#api-applysourcetext), [`ValidateXMLDocument()`](#api-validatexmldocument).

- [`ValidateXML`](#api-validatexml) — Sprawdza ciąg XML zgodnie z regułami FB2.

Zobacz też · [`ValidateXMLDocument()`](#api-validatexmldocument), [`ValidateDocument()`](#api-validatedocument), [`ValidateSourceText()`](#api-validatesourcetext), [`SetXML()`](#api-setxml).

- [`ValidateXMLDocument`](#api-validatexmldocument) — Sprawdza DOM XML zgodnie z regułami FB2.

Zobacz też · [`ValidateXML()`](#api-validatexml), [`ValidateDocument()`](#api-validatedocument), [`GetXMLDocument()`](#api-getxmldocument), [`SetXMLDocument()`](#api-setxmldocument).

- [`ValidateDocument`](#api-validatedocument) — Sprawdza poprawność bieżącej książki.

Zobacz też · [`ValidateCurrentDocument()`](#api-validatecurrentdocument), [`ValidateXML()`](#api-validatexml), [`ValidateXMLDocument()`](#api-validatexmldocument), [`GetLastSourceDiagnostic()`](#api-getlastsourcediagnostic).

- [`SaveDocument`](#api-savedocument) — Zapisuje bieżącą książkę.

Zobacz też · [`SaveCurrentDocument()`](#api-savecurrentdocument), [`SaveDocumentAs()`](#api-savedocumentas), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveDocumentAs`](#api-savedocumentas) — Zapisuje książkę pod nową ścieżką.

Zobacz też · [`SaveCurrentDocumentAs()`](#api-savecurrentdocumentas), [`SaveDocument()`](#api-savedocument), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`GetDocumentEncoding`](#api-getdocumentencoding) — Zwraca kodowanie zapisu.

Zobacz też · [`SetDocumentEncoding()`](#api-setdocumentencoding), [`GetXML()`](#api-getxml).

- [`SetDocumentEncoding`](#api-setdocumentencoding) — Ustawia kodowanie zapisu.

Zobacz też · [`GetDocumentEncoding()`](#api-getdocumentencoding), [`SetXML()`](#api-setxml).

- [`RunDocumentScript`](#api-rundocumentscript) — Uruchamia zwykły skrypt dla bieżącej książki.
- [`ListFiles`](#api-listfiles) — Wyświetla listę plików.
- [`ListDirectories`](#api-listdirectories) — Wyświetla listę katalogów.
- [`CopyFile`](#api-copyfile) — Kopiuje plik.
- [`MoveFile`](#api-movefile) — Przenosi plik lub zmienia jego nazwę.
- [`GetFileInfo`](#api-getfileinfo) — Odczytuje informacje o pliku.
- [`GetFileHash`](#api-getfilehash) — Oblicza sumę kontrolną zawartości pliku.
- [`AreSameFile`](#api-aresamefile) — Sprawdza, czy dwie ścieżki wskazują ten sam fizyczny plik.
- [`AreSameDirectory`](#api-aresamedirectory) — Sprawdza, czy dwie ścieżki wskazują ten sam fizyczny katalog.
- [`ListScripts`](#api-listscripts) — Wyświetla zarejestrowane skrypty i ich zgodność z przetwarzaniem wsadowym.
- [`GetScriptInfo`](#api-getscriptinfo) — Odczytuje informacje o skrypcie i jego sprawdzonej wersji do przetwarzania wsadowego.
- [`SetCurrentViewMode`](#api-setcurrentviewmode) — Przełącza widok edytora.
- [`GetDocumentInfo`](#api-getdocumentinfo) — Odczytuje stan bieżącej książki.
- [`GetDocumentLocation`](#api-getdocumentlocation) — Odczytuje położenie bieżącej książki.
- [`CanUndo`](#api-canundo) — Sprawdza, czy można cofnąć operację.
- [`CanRedo`](#api-canredo) — Sprawdza, czy można ponowić cofniętą operację.
- [`Undo`](#api-undo) — Cofa operację w edytorze.
- [`Redo`](#api-redo) — Ponawia cofniętą operację.
- [`RunDocumentScriptEx`](#api-rundocumentscriptex) — Uruchamia skrypt dokumentu z argumentami i sprawdza warunki wykonania bez okien dialogowych. Opcja `collectMessages:true` zwraca teksty z `MsgBox` w tablicy `messages`. Pozostałe okna dialogowe są nadal dostępne. Opcja wyklucza się z `interactive:false`.
- [`IsBatchMode`](#api-isbatchmode) — Sprawdza, czy skrypt działa w kontekście przetwarzania wsadowego.
- [`GetScriptArguments`](#api-getscriptarguments) — Odczytuje argumenty bieżącego uruchomienia.
- [`SetScriptResult`](#api-setscriptresult) — Zwraca wynik skryptowi wywołującemu.
- [`GetDocumentStatistics`](#api-getdocumentstatistics) — Zlicza słowa, znaki, akapity, rozdziały, sekcje, obrazy, przypisy, komentarze, odsyłacze i załączniki.
- [`GetBookMetadata`](#api-getbookmetadata) — Odczytuje metadane książki, w tym zagnieżdżone serie i XML adnotacji.
- [`InspectDocumentFile`](#api-inspectdocumentfile) — Analizuje plik FB2 lub FBD bez otwierania go w edytorze.
- [`GetDocumentOutline`](#api-getdocumentoutline) — Wyświetla sekcje w kolejności występowania w dokumencie.
- [`GetDocumentLinks`](#api-getdocumentlinks) — Wyświetla odsyłacze i odwołania do obrazów.
- [`FindBrokenLinks`](#api-findbrokenlinks) — Wykrywa niedziałające odsyłacze.
- [`FindDuplicateIds`](#api-findduplicateids) — Wykrywa powtarzające się identyfikatory.
- [`FindUnreferencedBinaries`](#api-findunreferencedbinaries) — Wykrywa załączniki bez odwołań wewnętrznych.
- [`GetNotes`](#api-getnotes) — Zwraca przypisy i komentarze, liczbę odwołań oraz informacje diagnostyczne.
- [`ListBinaries`](#api-listbinaries) — Wyświetla listę załączników binarnych.
- [`GetBinaryReferences`](#api-getbinaryreferences) — Wskazuje miejsca użycia załącznika.
- [`GetBinaryHash`](#api-getbinaryhash) — Oblicza SHA-256 załącznika.
- [`FindDuplicateBinaries`](#api-findduplicatebinaries) — Grupuje załączniki o identycznej zawartości binarnej.
- [`GetCoverImage`](#api-getcoverimage) — Wyświetla obrazy przypisane jako okładki.
- [`FindText`](#api-findtext) — Zaznacza najbliższe dopasowanie.
- [`FindAllText`](#api-findalltext) — Zwraca tekst znalezionych dopasowań.
- [`ReplaceText`](#api-replacetext) — Zastępuje najbliższe dopasowanie lub przed zmianą sprawdza możliwość zastąpienia.
- [`ReplaceAllText`](#api-replacealltext) — Zastępuje dopasowania w wybranym zakresie lub ocenia wykonalność całej operacji.
- [`CountMatches`](#api-countmatches) — Zlicza dopasowania.
- [`GoToElement`](#api-gotoelement) — Przechodzi do elementu FB2 według identyfikatora.
- [`GoToSourcePosition`](#api-gotosourceposition) — Ustawia kursor w określonym miejscu w kodzie XML.
- [`SelectElement`](#api-selectelement) — Zaznacza tekst elementu DOM.
- [`SetBookMetadata`](#api-setbookmetadata) — Aktualizuje wskazane pola i zachowuje zagnieżdżone serie oraz XML adnotacji.
- [`RenameElementId`](#api-renameelementid) — Zmienia unikatowy identyfikator i aktualizuje odwołania wewnętrzne.
- [`GenerateUniqueElementId`](#api-generateuniqueelementid) — Wyszukuje nieużywany identyfikator XML.
- [`RenumberNotes`](#api-renumbernotes) — Zmienia numerację liczbowych oznaczeń przypisów lub komentarzy.
- [`GetImportFormats`](#api-getimportformats) — Wyświetla dostępne formaty importu.
- [`GetExportFormats`](#api-getexportformats) — Wyświetla dostępne formaty eksportu.
- [`ImportDocument`](#api-importdocument) — Importuje książkę do edytora.
- [`ExportDocument`](#api-exportdocument) — Eksportuje kopię bieżącego stanu książki.
- [`ConvertFile`](#api-convertfile) — Konwertuje plik bez otwierania go w edytorze.
- [`NormalizeDocumentStructure`](#api-normalizedocumentstructure) — Wyszukuje lub usuwa puste sekcje.
- [`MergeSections`](#api-mergesections) — Łączy sąsiadujące sekcje o wspólnym elemencie nadrzędnym. W widoku kodu przekazuj wyłącznie identyfikatory sekcji jako ciągi znaków. W widokach treści i opisu można też przekazywać elementy MSHTML z identyfikatorami.
- [`RenameBinary`](#api-renamebinary) — Zmienia nazwę załącznika i aktualizuje jego odwołania.
- [`SetCoverImage`](#api-setcoverimage) — Przypisuje obraz jako okładkę.
- [`RemoveCoverImage`](#api-removecoverimage) — Usuwa przypisania obrazów jako okładek.
- [`ShowForm`](#api-showform) — Wyświetla formularz i zwraca wprowadzone wartości.
- [`ShowTable`](#api-showtable) — Wyświetla raport w postaci tabeli z możliwością sortowania.
- [`ShowTextReport`](#api-showtextreport) — Wyświetla raport tekstowy z wyszukiwaniem.
- [`ShowPreview`](#api-showpreview) — Porównuje wiersze, pokazuje statystyki zmian i umożliwia zwijanie niezmienionych fragmentów.

<!-- scripting-api-pt-PT -->

<a id="reference-pt-pt"></a>

# Referência da API de scripts de utilizador

A API 1.6.0 está disponível como `window.external` no Microsoft JScript/MSHTML. Inclui 121 nomes públicos: 25 do FBE clássico 2.7.9, 10 adicionados à interface COM tipada do FBE Next e 86 no despachante alargado.

Antes de chamar uma extensão, verifique `HasScriptingMethod(name)`. Os argumentos são posicionais. Guarde cada exemplo com `function Run()` num ficheiro JS separado.

Um .js comum é executado no MSHTML do livro aberto. Um .batch.js é executado num contexto JScript separado. Ambos chamam a API do editor através de window.external.

<a id="pt-pt-batch-script-examples"></a>

## Exemplos de scripts de processamento em lote (.batch.js)

Estes exemplos combinam métodos da Scripting API para processar livros e ficheiros e criar relatórios. Um script de processamento em lote (.batch.js) também pode executar scripts de utilizador comuns. Copie um exemplo, adapte os caminhos absolutos, guarde o ficheiro em UTF-8 na pasta de scripts do utilizador e execute-o no menu Scripts.

<a id="pt-pt-batch-example-library"></a>

### Auditar uma biblioteca

<!-- batch-example-code -->

<a id="pt-pt-batch-example-attachments"></a>

### Auditar anexos

<!-- batch-example-code -->

<a id="pt-pt-batch-example-structure"></a>

### Verificar a estrutura e as notas

<!-- batch-example-code -->

<a id="pt-pt-batch-example-replace"></a>

### Pré-visualizar uma substituição em massa

<!-- batch-example-code -->

<a id="pt-pt-batch-example-convert"></a>

### Converter uma pasta

<!-- batch-example-code -->

<a id="pt-pt-batch-example-form"></a>

### Formulário de parâmetros e relatório

<!-- batch-example-code -->

<a id="pt-pt-practical-api-examples"></a>

## Exemplos práticos de utilização da API

Os scripts comuns trabalham com o livro aberto. Os scripts de processamento em lote tratam vários livros. Os exemplos completos descrevem a execução, o resultado esperado e as limitações.

- Processar livros em lote ([russo](#practical-api-batch-ui) · [inglês](#en-practical-api-batch-ui))
- Formulário de parâmetros ([russo](#practical-api-form) · [inglês](#en-practical-api-form))
- Relatório em tabela ([russo](#practical-api-table) · [inglês](#en-practical-api-table))
- Pré-visualizar alterações ([russo](#practical-api-preview) · [inglês](#en-practical-api-preview))
- Relatório de texto ([russo](#practical-api-text) · [inglês](#en-practical-api-text))
- Confirmar uma alteração ([russo](#practical-api-confirm) · [inglês](#en-practical-api-confirm))

<a id="pt-pt-fbe-286-compatibility"></a>

## Compatibilidade com a API do FBE 2.8.6

Os nomes comuns facilitam a migração de scripts. Verifique os argumentos, os resultados e o modo do editor. O comportamento do FBE 2.8.6 não foi verificado diretamente.

| Método do FBE 2.8.6 | Categoria | Implementação no FBE Next |
| --- | --- | --- |
| [`GetXMLDocument()`](#api-getxmldocument) | Mesmo nome com comportamento adicional | DOM MSXML 6 independente a partir de um instantâneo de XML. |
| [`GetXML()`](#api-getxml) | Mesmo nome com comportamento adicional | Texto fonte com ajuste da codificação na declaração. ([`GetSourceText`](#api-getsourcetext)) |
| [`SetXMLDocument(doc)`](#api-setxmldocument) | Mesmo nome com comportamento adicional | Valida o DOM e aplica o XML com um nome de anulação opcional. |
| [`SetXML(xml)`](#api-setxml) | Mesmo nome com comportamento adicional | Valida e aplica a cadeia XML com um nome de anulação opcional. ([`ApplySourceText`](#api-applysourcetext)) |
| [`SaveDocument()`](#api-savedocument) | Invólucro de compatibilidade | Guarda o livro atual através do mecanismo comum. ([`SaveCurrentDocument`](#api-savecurrentdocument)) |
| [`SaveDocumentAs(path)`](#api-savedocumentas) | Mesmo nome com comportamento adicional | Guarda num novo caminho. A substituição exige autorização explícita. ([`SaveCurrentDocumentAs`](#api-savecurrentdocumentas)) |
| [`SaveDocumentCopy(path)`](#api-savedocumentcopy) | Método existente do FBE Next | Escreve uma cópia independente. Por predefinição, não substitui ficheiros. |
| [`OpenDocument(path)`](#api-opendocument) | Implementação autónoma | Abre um livro a partir de um controlador `.batch.js` e trata as alterações por guardar. |
| [`NewDocument()`](#api-newdocument) | Implementação autónoma | Cria um documento limpo sem caminho a partir de um controlador `.batch.js`. |
| [`ValidateDocument()`](#api-validatedocument) | Invólucro de compatibilidade | Devolve um booleano da validação do livro atual. ([`ValidateCurrentDocument`](#api-validatecurrentdocument)) |
| [`ValidateXMLDocument(doc)`](#api-validatexmldocument) | Implementação autónoma | Valida o DOM fornecido com o validador FB2. |
| [`ValidateXML(xml)`](#api-validatexml) | Implementação autónoma | Valida a cadeia fornecida com o validador FB2. |
| [`IsDocumentModified()`](#api-isdocumentmodified) | Método existente do FBE Next | Indica se há alterações por guardar. |
| [`GetDocumentEncoding()`](#api-getdocumentencoding) | Implementação autónoma | Codificação de gravação ou declaração no modo Código. |
| [`SetDocumentEncoding(encoding)`](#api-setdocumentencoding) | Implementação autónoma | Verifica e define a codificação. |
| [`SelectFolder()`](#api-selectfolder) | Sim | Seleciona uma pasta existente. |
| [`SelectFile()`](#api-selectfile) | Sim | Seleciona um ficheiro existente. |
| [`SelectSaveFile()`](#api-selectsavefile) | Sim | Escolhe um caminho e pede confirmação antes da substituição. |
| [`CloseDocument()`](#api-closedocument) | Sim | Abre um livro vazio sem título e continua o script. |

Adicione `"executionMode":"classic-286"` à Script Card do `.js` de controlo. Os comandos clássicos de edição e gravação terminam sem valor ou lançam uma exceção. A validação devolve `true` ou lança uma exceção. Os diálogos posicionais devolvem o caminho ou uma cadeia vazia. Uma cadeia com um objeto JSON em `SelectFolder` ou `SelectSaveFile` usa o contrato do Next.

[Contratos e exemplo em russo](#fbe-286-compatibility) · [Contratos e exemplo em inglês](#en-fbe-286-compatibility)

## Referência de métodos

<a id="pt-pt-legacy-category:versão-da-api-e-ambiente-do-script"></a>

- [`GetScriptingApiVersion`](#api-getscriptingapiversion) — Devolve a versão da API de scripting como uma cadeia, atualmente `"1.6.0"`.
- [`HasScriptingMethod`](#api-hasscriptingmethod) — Recebe o nome de um método público em texto. Devolve `true` se o editor disponibilizar o método e `false` caso contrário.
- [`GetScriptingCapabilities`](#api-getscriptingcapabilities) — Devolve um objeto JSON com `schemaVersion`, `apiVersion` e indicadores das funcionalidades disponíveis.
- [`GetCurrentScriptPath`](#api-getcurrentscriptpath) — Devolve o caminho absoluto do script ativo, ou uma cadeia vazia fora de um contexto de script.
- [`GetCurrentScriptDirectory`](#api-getcurrentscriptdirectory) — Devolve o diretório do script em execução com o separador final ou uma cadeia vazia fora do contexto de execução.
- [`GetCurrentScriptName`](#api-getcurrentscriptname) — Devolve o nome de exibição de script ativo, ou uma cadeia vazia fora de um contexto de script.
- [`GetCurrentScriptId`](#api-getcurrentscriptid) — Devolve o UID do script registrado, ou uma cadeia vazia para um script não registrado ou contexto ausente.
- [`GetScriptsRootDirectory`](#api-getscriptsrootdirectory) — Devolve a raiz absoluta sob a qual o editor descobre scripts.
- [`GetInterfaceLanguage`](#api-getinterfacelanguage) — Devolve o código do idioma da interface, por exemplo `pt-PT`.
- [`GetCurrentViewMode`](#api-getcurrentviewmode) — Devolve `design`, `description` ou `source`. Sem nenhum livro aberto, devolve a cadeia de caracteres vazia `""`. Utilize `IsDocumentOpen()` para verificar se há um livro aberto.
- [`IsDocumentModified`](#api-isdocumentmodified) — Devolve se o documento aberto tem alterações não salvas.

Consulte também · [`SaveDocument()`](#api-savedocument), [`GetDocumentInfo()`](#api-getdocumentinfo).


<a id="pt-pt-legacy-category:caminhos-do-documento-e-ambiente"></a>

- [`GetDocumentFilePath`](#api-getdocumentfilepath) — Devolve o caminho do documento atual normalizado. Documentos não guardados ou um caminho que não pode ser normalizado produzem uma cadeia vazia.
- [`GetDocumentFileName`](#api-getdocumentfilename) — Devolve o nome do ficheiro do documento atual, ou uma cadeia vazia antes da primeira salvação.
- [`GetDocumentDirectory`](#api-getdocumentdirectory) — Devolve o diretório do livro sem separador final, exceto na raiz da unidade. Se o caminho não estiver disponível, devolve uma cadeia vazia.
- [`GetStylePath`](#api-getstylepath) — Devolve o caminho absoluto para o diretório de estilos do editor.
- [`GetProgramVersion`](#api-getprogramversion) — Devolve a versão da aplicação como cadeia de texto. Para a versão da API, utilize `GetScriptingApiVersion()`.
- [`GetUUID`](#api-getuuid) — Gera um UUID e devolve-o como texto em maiúsculas sem chavetas.
- [`GetNBSP`](#api-getnbsp) — Devolve o espaço inquebrável U+00A0 com qualquer marcador visual.
- [`IsFastMode`](#api-isfastmode) — Devolve se o editor está em modo rápido.
- [`GetViewWidth`](#api-getviewwidth) — Devolve a largura de visão em pixels.
- [`GetViewHeight`](#api-getviewheight) — Devolve a altura de visão em pixels.

<a id="pt-pt-legacy-category:edição-do-dom-anulação-e-código-xml"></a>

- [`BeginUndoUnit`](#api-beginundounit) — Abre um grupo com nome no histórico de anulação do DOM visual do documento MSHTML indicado. O grupo não abrange alterações no editor Scintilla na vista Código.
- [`EndUndoUnit`](#api-endundounit) — Fecha o grupo no histórico do DOM visual do mesmo documento MSHTML. Normalmente é chamado em `finally`. Não afeta o histórico do editor Scintilla.
- [`inflateBlock`](#api-inflateblock) — Leia ou defina a propriedade Boolean indexada para um elemento parágrafo. Por exemplo, atribuir `window.external.inflateBlock(element) = true` no Microsoft JScript.
- [`InflateParagraphs`](#api-inflateparagraphs) — Torna visíveis os parágrafos vazios do elemento MSHTML indicado.
- [`SetStyleEx`](#api-setstyleex) — Passe o documento MSHTML, o elemento-alvo e o nome do estilo para aplicar o estilo extendido do editor. Não há valor de retorno.
- [`BeginDocumentUpdate`](#api-begindocumentupdate) — Passe um rótulo Undo e JSON `{}` ou `{"suspendRedraw":true}`. Devolve um token para edições de agrupamento. Isto não revoga as alterações se ocorrer uma exceção.
- [`EndDocumentUpdate`](#api-enddocumentupdate) — Passe o token devolvido pelo `BeginDocumentUpdate`. Fecha o grupo mais íntimo e devolve `true` em sucesso.
- [`GetSourceText`](#api-getsourcetext) — Devolve o XML completo FB2/FBD como uma cadeia.

Consulte também · [`GetXML()`](#api-getxml), [`GetXMLDocument()`](#api-getxmldocument), [`ApplySourceText()`](#api-applysourcetext), [`SerializeCurrentDocument()`](#api-serializecurrentdocument).

- [`ValidateSourceText`](#api-validatesourcetext) — Passe o candidato XML como uma cadeia. Devolve se o XML aprova a validação, com os detalhes disponíveis através do `GetLastSourceDiagnostic()`.

Consulte também · [`ValidateXML()`](#api-validatexml), [`ValidateCurrentDocument()`](#api-validatecurrentdocument), [`SetXML()`](#api-setxml).

- [`GetLastSourceDiagnostic`](#api-getlastsourcediagnostic) — Devolve o diagnóstico da última operação XML em JSON com `valid`, `message`, `line` e `column`.
- [`ApplySourceText`](#api-applysourcetext) — Aplica o texto XML ao livro com uma etiqueta para anular a operação. Feche primeiro os grupos abertos por `BeginDocumentUpdate`.

Consulte também · [`SetXML()`](#api-setxml), [`SetXMLDocument()`](#api-setxmldocument), [`GetSourceText()`](#api-getsourcetext), [`ValidateSourceText()`](#api-validatesourcetext).

- [`ValidateCurrentDocument`](#api-validatecurrentdocument) — Passe uma cadeia de opções JSON, tipicamente `{}`. Devolve JSON com `status`, `valid`, `diagnosticsComplete`, `errors` e `warnings` sem modificar o livro.

Consulte também · [`ValidateDocument()`](#api-validatedocument), [`ValidateXML()`](#api-validatexml), [`ValidateXMLDocument()`](#api-validatexmldocument).


<a id="pt-pt-legacy-category:gravação-e-serialização"></a>

«Guardar» e «Guardar como» atualizam o caminho ou o ponto de gravação depois de concluídos e rejeitam alterações de código ainda não aplicadas. As cópias e a serialização leem o código atual sem alterar livro, histórico, seleção ou codificação. É necessário um documento aberto e um script ativo. Feche os grupos de anulação antes da chamada.

- [`SaveCurrentDocument`](#api-savecurrentdocument) — Devolve `true` depois de guardar um livro que já tem nome de ficheiro. Para um livro novo, utilize «Guardar como». Alterações externas provocam `document-modified-externally`. É possível atualizar entradas ZIP. A escrita no arquivo RAR original não é suportada.

Consulte também · [`SaveDocument()`](#api-savedocument), [`SaveCurrentDocumentAs()`](#api-savecurrentdocumentas), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveCurrentDocumentAs`](#api-savecurrentdocumentas) — Recebe um caminho absoluto `.fb2` ou `.fbd` e o parâmetro booleano `overwrite`. Devolve `true` depois de gravar e atualizar o caminho atual. Com `overwrite:false`, um ficheiro existente fica intacto.

Consulte também · [`SaveDocumentAs()`](#api-savedocumentas), [`SaveCurrentDocument()`](#api-savecurrentdocument), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveDocumentCopy`](#api-savedocumentcopy) — Recebe um caminho absoluto `.fb2` ou `.fbd` e o parâmetro booleano `overwrite`. Devolve `true` depois de gravar uma cópia independente. O ficheiro atual, um alias do mesmo e um arquivo comprimido não podem ser o destino.

Consulte também · [`SaveDocument()`](#api-savedocument), [`SaveDocumentAs()`](#api-savedocumentas), [`SaveSerializedDocumentCopy()`](#api-saveserializeddocumentcopy).

- [`SerializeCurrentDocument`](#api-serializecurrentdocument) — Devolve todo o XML FB2/FBD como texto JScript em UTF-16. XML de origem inválido ou um resultado acima do limite de tamanho provoca um erro COM.

Consulte também · [`GetXML()`](#api-getxml), [`GetSourceText()`](#api-getsourcetext), [`SaveSerializedDocumentCopy()`](#api-saveserializeddocumentcopy).

- [`SaveSerializedDocumentCopy`](#api-saveserializeddocumentcopy) — Recebe um caminho absoluto e texto com um objeto JSON. `format` e `encoding` definem o formato e a codificação, e `overwrite` permite substituir o destino. Os valores predefinidos são `current`, `current` e `false`. O formato tem de corresponder à extensão. Devolve `true` após gravar a cópia. `format`: `current`, `fb2`, `fbd`. `encoding`: `current`, `utf-8`.

<a id="pt-pt-legacy-category:seleção-e-marcadores"></a>

- [`CreateSelectionBookmark`](#api-createselectionbookmark) — Devolve um token opaco para a seleção atual. O token pertence a esta invocação de script.
- [`RestoreSelectionBookmark`](#api-restoreselectionbookmark) — Passa-me o token. Devolve `true` quando restaurado, ou `false` se a seleção não puder mais ser restaurada.
- [`ReleaseSelectionBookmark`](#api-releaseselectionbookmark) — Passa-me o token. Devolve `true` quando lançado ou `false` para um token desconhecido ou já lançado.
- [`GetSelectionText`](#api-getselectiontext) — Devolve o texto simples selecionado, ou uma cadeia vazia quando nenhum texto é selecionado.
- [`GetSelectionHtml`](#api-getselectionhtml) — Devolve a seleção em HTML. Na vista de código-fonte, converte os carateres especiais em entidades HTML.
- [`GetSelectionInfo`](#api-getselectioninfo) — Devolve JSON com `schemaVersion`, `view`, `type`, `textLength` e `controlCount`.

<a id="pt-pt-legacy-category:caixas-de-diálogo-e-introdução-de-dados"></a>

As caixas de diálogo recebem opções como texto JSON. Consoante a caixa: `title`, `initialDirectory`, `initialFileName`, `defaultExtension`, `multiSelect` e até 32 filtros com `name` e `pattern`. Estados: `ok`, `cancelled`, `error` (com `code`, `hresult` e `message`). As caixas só selecionam caminhos.

- [`MsgBox`](#api-msgbox) — Passe uma cadeia de mensagens para exibir uma caixa de mensagens clássica. Não há valor de retorno.
- [`AskYesNo`](#api-askyesno) — Passa uma cadeia de perguntas. Devolve `true` apenas se o utilizador escolher Sim.
- [`InputBox`](#api-inputbox) — Passar o prompt, título e cadeias de valores iniciais. Devolve o texto inserido ou uma cadeia vazia ao cancelar. Verifique `GetModalResult()` para distinguir entrada vazia de cancelar.
- [`GetModalResult`](#api-getmodalresult) — Devolve o resultado numérico da caixa de introdução clássica: normalmente `6` para confirmação e `2` para cancelamento.
- [`SelectOpenFile`](#api-selectopenfile) — Recebe opções em formato JSON textual. Devolve `path` para um ficheiro existente ou `paths` com `multiSelect:true`.
- [`SelectSaveFile`](#api-selectsavefile) — Recebe opções em formato JSON textual e devolve o caminho de destino `path`. O Windows pede confirmação para substituir um ficheiro existente. A caixa de diálogo não grava dados nem permite seleção múltipla.
- [`SelectFolder`](#api-selectfolder) — Recebe opções em formato JSON textual sem filtros de ficheiros. Devolve `path` ou `paths` para pastas existentes.
- [`SelectFile`](#api-selectfile) — Seleciona um ficheiro existente.
- [`SelectFiles`](#api-selectfiles) — Seleciona vários ficheiros. `new VBArray(value).toArray()`.
- [`InputBoxEx`](#api-inputboxex) — Passe uma cadeia JSON contendo campos opcionais de cadeia `title`, `prompt` e `value`. Devolve JSON com `accepted` e `value` na conclusão normal, ou um objeto de erro. O resultado modal é inalterado.
- [`ShowMessage`](#api-showmessage) — Mensagem de passagem, título, layout do botão e cadeias de ícones. Devolve JSON com `status` e o `button` selecionado.
- [`SelectFromList`](#api-selectfromlist) — Passe uma cadeia de objetos de opções JSON com itens e seus IDs. Devolve um resultado JSON com `selectedId` no sucesso.
- [`SelectMultipleFromList`](#api-selectmultiplefromlist) — Passe uma cadeia de objetos de opções JSON com itens e seus IDs. Devolve um resultado JSON com uma matriz `selectedIds` possivelmente vazia em sucesso.
- [`ChooseColor`](#api-choosecolor) — Abre o seletor com a cor inicial indicada. Devolve um resultado JSON com a cor `#RRGGBB` ou o estado de cancelamento ou erro.

<a id="pt-pt-legacy-category:área-de-transferência"></a>

- [`GetClipboardText`](#api-getclipboardtext) — Devolve texto simples Unicode, ou uma cadeia vazia quando nenhum formato de texto simples está disponível.
- [`SetClipboardText`](#api-setclipboardtext) — Passe o texto de Unicode para publicar. Devolve `true` em sucesso e aumenta um erro COM em falha.
- [`GetClipboardHtml`](#api-getclipboardhtml) — Devolve um fragmento de HTML desinfectado como uma cadeia, ou uma cadeia vazia quando nenhum HTML utilizável está disponível.
- [`SetClipboardHtml`](#api-setclipboardhtml) — Limpa o fragmento HTML e coloca-o na área de transferência juntamente com a versão em texto simples. Devolve `true` em caso de êxito.

<a id="pt-pt-legacy-category:metadados-do-livro-e-géneros"></a>

- [`GenrePopup`](#api-genrepopup) — Passe o elemento MSHTML e as coordenadas da ecrã em pixels. Devolve o ID de gênero escolhido, ou `null` no cancelamento.
- [`GetExtendedStyle`](#api-getextendedstyle) — Passe a identificação do elemento como uma cadeia. Devolve se o seu estilo estendido está habilitado.
- [`DescShowElement`](#api-descshowelement) — Altera a visibilidade do elemento da descrição indicado pelo identificador.
- [`DescShowMenu`](#api-descshowmenu) — Passe o elemento do botão do menu e as coordenadas da ecrã em pixels. Devolve o elemento escolhido ID ou um resultado vazio.

<a id="pt-pt-legacy-category:barra-de-estado-progresso-e-cancelamento"></a>

- [`SetStatusBarText`](#api-setstatusbartext) — Passe uma cadeia para definir a mensagem clássica da barra de status. Não há valor de retorno.
- [`BeginProgress`](#api-beginprogress) — Abre uma janela de progresso com título e valor máximo. Devolve um token.
- [`SetProgress`](#api-setprogress) — Passe o token de progresso, valor numérico e cadeia de mensagens. Devolve `true` em sucesso.
- [`IsProgressCancelled`](#api-isprogresscancelled) — Verifica, através do token de progresso, se o utilizador cancelou a operação.
- [`EndProgress`](#api-endprogress) — Fecha a janela de progresso através do token e devolve `true`.
- [`PushStatusBarText`](#api-pushstatusbartext) — Passe uma cadeia para mostrá-la na pilha de status do script ativo. Devolve um token por o abrir.
- [`PopStatusBarText`](#api-popstatusbartext) — Passa o token para a entrada superior. Devolve `true`; um token inválido ou fora de ordem gera um erro COM.
- [`ClearStatusBarText`](#api-clearstatusbartext) — Esvazia a pilha de mensagens da barra de estado do script atual e devolve `true`.

<a id="pt-pt-legacy-category:anexos-ficheiros-de-texto-e-caminhos"></a>

Os ficheiros de texto suportam `utf-8`, `utf-8-bom`, `utf-16le` e `windows-1251`. O limite é 8 MiB. Os caminhos relativos partem da pasta de trabalho do editor. Para a pasta do script, utilize `GetCurrentScriptDirectory()`.

- [`GetBinarySize`](#api-getbinarysize) — Passar dados Base64 como uma cadeia. Devolve o tamanho decodificado em bytes.
- [`SaveBinary`](#api-savebinary) — Passe o destino, dados Base64 e a opção Boolean. Devolve `true` após uma escrita completa ou `false` em cancelamento ou falha.
- [`GetImageDimsByPath`](#api-getimagedimsbypath) — Passe um caminho de imagem. Devolve uma cadeia de dimensões como `640x480`, ou uma cadeia vazia em erro.
- [`GetImageDimsByData`](#api-getimagedimsbydata) — Passar os dados de imagem aceitos pelo método COM. Devolve dimensões como `640x480`, ou uma cadeia vazia em erro.
- [`GetBinaryInfo`](#api-getbinaryinfo) — Devolve as propriedades do anexo em JSON. O campo `size` indica o tamanho em bytes.
- [`GenerateUniqueBinaryId`](#api-generateuniquebinaryid) — Normaliza o nome pretendido e devolve um identificador de anexo disponível, com um sufixo em caso de conflito.
- [`AddBinaryFromFile`](#api-addbinaryfromfile) — Adiciona um anexo a partir de um ficheiro com o identificador pretendido e um tipo MIME opcional. Devolve o identificador atribuído.
- [`ReplaceBinaryFromFile`](#api-replacebinaryfromfile) — Substitui o conteúdo do anexo indicado pelo identificador. O tipo MIME é opcional. Devolve `true` em caso de êxito.
- [`RemoveBinary`](#api-removebinary) — Remove o anexo pelo identificador. Por predefinição, `removeReferences` é `false`. Um identificador desconhecido ou referências que não possam ser removidas em segurança provocam um erro COM.
- [`SaveAllBinaries`](#api-saveallbinaries) — Passe um diretório de saída e opcionalmente a política de sobreescrita. Devolve JSON com contagens `saved`, `skipped`, `errors` e resultados por objeto.
- [`ReadTextFile`](#api-readtextfile) — Passe um caminho de ficheiro e opcionalmente a codificação. Devolve a mensagem. Se omitido, a detecção de BOM é utilizada e os ficheiros sem um BOM são lidos como UTF-8.
- [`WriteTextFile`](#api-writetextfile) — Passe o caminho, texto e codificação opcional. Substitui um ficheiro existente e devolve `true` em sucesso. O diretório-mãe deve existir.
- [`WriteTextFileEx`](#api-writetextfileex) — Recebe caminho, texto, o booleano `overwrite` e, opcionalmente, a codificação. Devolve `true` após a escrita. Com `overwrite:false`, um ficheiro existente ou criado em simultâneo provoca um erro COM.
- [`FileExists`](#api-fileexists) — Passa um caminho. Devolve se é um ficheiro existente acessível.
- [`DirectoryExists`](#api-directoryexists) — Passa um caminho. Devolve se é um diretório existente acessível.
- [`CreateDirectory`](#api-createdirectory) — Passe o caminho do diretório solicitado. Cria diretórios faltantes e devolve `true` se o diretório existir ou for criado com sucesso.
- [`CombinePath`](#api-combinepath) — Passe um diretório e um nome de ficheiro ou caminho relativo. Devolve a cadeia de caminho resultante.
- [`GetFileName`](#api-getfilename) — Devolve o último componente do caminho indicado.
- [`GetDirectoryName`](#api-getdirectoryname) — Passa uma corda de caminho. Devolve a porção do diretório, ou uma cadeia vazia se nenhuma.
- [`GetExtension`](#api-getextension) — Passa uma corda de caminho. Devolve a extensão incluindo seu ponto, ou uma cadeia vazia se ausente.
- [`GetTempDirectory`](#api-gettempdirectory) — Devolve o diretório temporário do Windows com um separador traseiro.
- [`GetTempFileName`](#api-gettempfilename) — Opcionalmente, passe um prefixo e uma extensão. Devolve o nome absoluto de um ficheiro único recém-criado. O script é responsável por excluí-lo.

<a id="pt-pt-legacy-category:definições-do-script"></a>

- [`GetScriptSetting`](#api-getscriptsetting) — Devolve a definição guardada para a chave de texto ou o valor predefinido indicado.
- [`SetScriptSetting`](#api-setscriptsetting) — Passe uma chave de cadeia e um valor suportado. Devolve `true` após a escrita atômica ou `false` em uma falha de acesso ou limite de tamanho.
- [`RemoveScriptSetting`](#api-removescriptsetting) — Passa-me uma chave de corda. Devolve um Boolean indicando sucesso; a chave pode já estar ausente.
- [`ClearScriptSettings`](#api-clearscriptsettings) — Remove as configurações pertencentes a este script e devolve um Boolean indicando sucesso.

<a id="pt-pt-legacy-category:diagnóstico-registo-e-localização"></a>

- [`IsDiagnosticTraceEnabled`](#api-isdiagnostictraceenabled) — Devolve o estado booleano de rastreamento diagnóstico.
- [`TraceScript`](#api-tracescript) — Passa um código de diagnóstico e mensagem. Escreve para rastreamento quando habilitado. Não há valor de retorno.
- [`GetLocalizedString`](#api-getlocalizedstring) — Passa-me uma chave de corda. Devolve a cadeia localizada correspondente.
- [`LogMessage`](#api-logmessage) — Regista uma mensagem no nível indicado. Devolve `false` se o registo estiver desativado ou tiver sido atingido o limite.
- [`GetLastScriptingError`](#api-getlastscriptingerror) — Devolve JSON com `schemaVersion` e `hasError`, mais `method`, `hresult`, `code` e `message` quando um erro foi registrado. Os resultados normais do `false` não o definem.
- [`ClearLastScriptingError`](#api-clearlastscriptingerror) — Limpa o último erro de API do script atual e devolve `true`.

<a id="pt-pt-legacy-category:api-160--automatização-de-documentos"></a>

- [`OpenDocument`](#api-opendocument) — Abre um livro FB2 ou FBD de forma síncrona.

Consulte também · [`NewDocument()`](#api-newdocument), [`CloseCurrentDocument()`](#api-closecurrentdocument), [`RunDocumentScript()`](#api-rundocumentscript), [`RunDocumentScriptEx()`](#api-rundocumentscriptex).

- [`CloseCurrentDocument`](#api-closecurrentdocument) — Fecha o livro atual.
- [`CloseDocument`](#api-closedocument) — Abre um livro vazio sem título e continua o script.
- [`NewDocument`](#api-newdocument) — Cria um livro vazio a partir do modelo FB2 inicial.

Consulte também · [`OpenDocument()`](#api-opendocument), [`CloseCurrentDocument()`](#api-closecurrentdocument), [`ExitApplication()`](#api-exitapplication).

- [`IsDocumentOpen`](#api-isdocumentopen) — Indica se existe um livro aberto.
- [`ExitApplication`](#api-exitapplication) — Agenda o encerramento normal do editor.
- [`GetXML`](#api-getxml) — Devolve o XML atual completo.

Consulte também · [`GetXMLDocument()`](#api-getxmldocument), [`GetSourceText()`](#api-getsourcetext), [`SerializeCurrentDocument()`](#api-serializecurrentdocument), [`SetXML()`](#api-setxml).

- [`GetXMLDocument`](#api-getxmldocument) — Devolve um DOM XML MSXML 6 independente.

Consulte também · [`GetXML()`](#api-getxml), [`SetXMLDocument()`](#api-setxmldocument), [`ValidateXMLDocument()`](#api-validatexmldocument), [`GetSourceText()`](#api-getsourcetext).

- [`SetXML`](#api-setxml) — Aplica uma cadeia XML ao livro atual.

Consulte também · [`SetXMLDocument()`](#api-setxmldocument), [`ApplySourceText()`](#api-applysourcetext), [`ValidateXML()`](#api-validatexml), [`GetXML()`](#api-getxml).

- [`SetXMLDocument`](#api-setxmldocument) — Aplica um DOM XML ao livro atual.

Consulte também · [`GetXMLDocument()`](#api-getxmldocument), [`SetXML()`](#api-setxml), [`ApplySourceText()`](#api-applysourcetext), [`ValidateXMLDocument()`](#api-validatexmldocument).

- [`ValidateXML`](#api-validatexml) — Valida uma cadeia XML segundo as regras FB2.

Consulte também · [`ValidateXMLDocument()`](#api-validatexmldocument), [`ValidateDocument()`](#api-validatedocument), [`ValidateSourceText()`](#api-validatesourcetext), [`SetXML()`](#api-setxml).

- [`ValidateXMLDocument`](#api-validatexmldocument) — Valida um DOM XML segundo as regras FB2.

Consulte também · [`ValidateXML()`](#api-validatexml), [`ValidateDocument()`](#api-validatedocument), [`GetXMLDocument()`](#api-getxmldocument), [`SetXMLDocument()`](#api-setxmldocument).

- [`ValidateDocument`](#api-validatedocument) — Valida o livro atual.

Consulte também · [`ValidateCurrentDocument()`](#api-validatecurrentdocument), [`ValidateXML()`](#api-validatexml), [`ValidateXMLDocument()`](#api-validatexmldocument), [`GetLastSourceDiagnostic()`](#api-getlastsourcediagnostic).

- [`SaveDocument`](#api-savedocument) — Guarda o livro atual.

Consulte também · [`SaveCurrentDocument()`](#api-savecurrentdocument), [`SaveDocumentAs()`](#api-savedocumentas), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveDocumentAs`](#api-savedocumentas) — Guarda o livro num novo caminho.

Consulte também · [`SaveCurrentDocumentAs()`](#api-savecurrentdocumentas), [`SaveDocument()`](#api-savedocument), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`GetDocumentEncoding`](#api-getdocumentencoding) — Devolve a codificação de gravação.

Consulte também · [`SetDocumentEncoding()`](#api-setdocumentencoding), [`GetXML()`](#api-getxml).

- [`SetDocumentEncoding`](#api-setdocumentencoding) — Define a codificação de gravação.

Consulte também · [`GetDocumentEncoding()`](#api-getdocumentencoding), [`SetXML()`](#api-setxml).

- [`RunDocumentScript`](#api-rundocumentscript) — Executa um script normal sobre o livro atual.
- [`ListFiles`](#api-listfiles) — Lista os ficheiros.
- [`ListDirectories`](#api-listdirectories) — Lista as pastas.
- [`CopyFile`](#api-copyfile) — Copia um ficheiro.
- [`MoveFile`](#api-movefile) — Move ou muda o nome de um ficheiro.
- [`GetFileInfo`](#api-getfileinfo) — Lê informações sobre um ficheiro.
- [`GetFileHash`](#api-getfilehash) — Calcula a soma de verificação do conteúdo de um ficheiro.
- [`AreSameFile`](#api-aresamefile) — Verifica se dois caminhos apontam para o mesmo ficheiro físico.
- [`AreSameDirectory`](#api-aresamedirectory) — Verifica se dois caminhos apontam para a mesma pasta física.
- [`ListScripts`](#api-listscripts) — Lista os scripts registados e a sua compatibilidade com o processamento em lote.
- [`GetScriptInfo`](#api-getscriptinfo) — Lê informações sobre um script e a revisão verificada para processamento em lote.
- [`SetCurrentViewMode`](#api-setcurrentviewmode) — Altera a vista do editor.
- [`GetDocumentInfo`](#api-getdocumentinfo) — Lê o estado do livro atual.
- [`GetDocumentLocation`](#api-getdocumentlocation) — Lê a localização do livro atual.
- [`CanUndo`](#api-canundo) — Verifica se uma ação pode ser anulada.
- [`CanRedo`](#api-canredo) — Verifica se uma ação anulada pode ser refeita.
- [`Undo`](#api-undo) — Anula uma ação no editor.
- [`Redo`](#api-redo) — Refaz uma ação no editor.
- [`RunDocumentScriptEx`](#api-rundocumentscriptex) — Executa um script de documento com argumentos e verifica as condições de execução sem diálogos. Com `collectMessages:true`, os textos de `MsgBox` são devolvidos no array `messages`. Os outros diálogos continuam disponíveis. A opção é incompatível com `interactive:false`.
- [`IsBatchMode`](#api-isbatchmode) — Verifica se a execução decorre num contexto de processamento em lote.
- [`GetScriptArguments`](#api-getscriptarguments) — Lê os argumentos da execução atual.
- [`SetScriptResult`](#api-setscriptresult) — Devolve um resultado ao script que efetuou a chamada.
- [`GetDocumentStatistics`](#api-getdocumentstatistics) — Conta palavras, caracteres, parágrafos, capítulos, secções, imagens, notas, comentários, ligações e anexos.
- [`GetBookMetadata`](#api-getbookmetadata) — Lê os metadados do livro, incluindo as séries aninhadas e o XML da anotação.
- [`InspectDocumentFile`](#api-inspectdocumentfile) — Analisa um ficheiro FB2 ou FBD sem o abrir no editor.
- [`GetDocumentOutline`](#api-getdocumentoutline) — Lista as secções pela ordem do documento.
- [`GetDocumentLinks`](#api-getdocumentlinks) — Lista as ligações e as referências a imagens.
- [`FindBrokenLinks`](#api-findbrokenlinks) — Deteta ligações quebradas.
- [`FindDuplicateIds`](#api-findduplicateids) — Deteta identificadores duplicados.
- [`FindUnreferencedBinaries`](#api-findunreferencedbinaries) — Deteta anexos sem referências internas.
- [`GetNotes`](#api-getnotes) — Devolve notas e comentários, a contagem de referências e os diagnósticos.
- [`ListBinaries`](#api-listbinaries) — Lista os anexos binários.
- [`GetBinaryReferences`](#api-getbinaryreferences) — Localiza os pontos em que um anexo é utilizado.
- [`GetBinaryHash`](#api-getbinaryhash) — Calcula o SHA-256 de um anexo.
- [`FindDuplicateBinaries`](#api-findduplicatebinaries) — Agrupa anexos com conteúdo binário idêntico.
- [`GetCoverImage`](#api-getcoverimage) — Lista as imagens atribuídas como capas.
- [`FindText`](#api-findtext) — Seleciona a correspondência mais próxima.
- [`FindAllText`](#api-findalltext) — Devolve o texto das correspondências.
- [`ReplaceText`](#api-replacetext) — Substitui a correspondência mais próxima ou verifica previamente a substituição.
- [`ReplaceAllText`](#api-replacealltext) — Substitui as correspondências na área indicada ou verifica se toda a operação pode ser aplicada.
- [`CountMatches`](#api-countmatches) — Conta as correspondências.
- [`GoToElement`](#api-gotoelement) — Vai para um elemento FB2 pelo respetivo identificador.
- [`GoToSourcePosition`](#api-gotosourceposition) — Move o cursor para uma posição no XML.
- [`SelectElement`](#api-selectelement) — Seleciona o texto de um elemento do DOM.
- [`SetBookMetadata`](#api-setbookmetadata) — Atualiza os campos indicados, preservando as séries aninhadas e o XML da anotação.
- [`RenameElementId`](#api-renameelementid) — Altera um identificador único e atualiza as referências internas.
- [`GenerateUniqueElementId`](#api-generateuniqueelementid) — Procura um identificador XML que não esteja em uso.
- [`RenumberNotes`](#api-renumbernotes) — Renumera os rótulos numéricos de notas ou comentários.
- [`GetImportFormats`](#api-getimportformats) — Lista os formatos disponíveis para importação.
- [`GetExportFormats`](#api-getexportformats) — Lista os formatos disponíveis para exportação.
- [`ImportDocument`](#api-importdocument) — Importa um livro para o editor.
- [`ExportDocument`](#api-exportdocument) — Exporta uma cópia do estado atual do livro.
- [`ConvertFile`](#api-convertfile) — Converte um ficheiro sem o abrir no editor.
- [`NormalizeDocumentStructure`](#api-normalizedocumentstructure) — Deteta ou remove secções vazias.
- [`MergeSections`](#api-mergesections) — Junta secções adjacentes com o mesmo elemento principal. Na vista Código, passe apenas os identificadores das secções como cadeias de caracteres. Nas vistas Corpo e Descrição também pode passar elementos MSHTML com identificador.
- [`RenameBinary`](#api-renamebinary) — Muda o nome de um anexo e atualiza as respetivas referências.
- [`SetCoverImage`](#api-setcoverimage) — Atribui uma imagem à capa.
- [`RemoveCoverImage`](#api-removecoverimage) — Remove as atribuições de imagens de capa.
- [`ShowForm`](#api-showform) — Apresenta um formulário e devolve os valores introduzidos.
- [`ShowTable`](#api-showtable) — Apresenta um relatório numa tabela que pode ser ordenada.
- [`ShowTextReport`](#api-showtextreport) — Apresenta um relatório de texto com pesquisa.
- [`ShowPreview`](#api-showpreview) — Compara o texto linha a linha, apresenta estatísticas e permite recolher os blocos sem alterações.

<!-- scripting-api-nl-NL -->

<a id="reference-nl-nl"></a>

# API-naslag voor gebruikersscripts

API 1.6.0 is beschikbaar als `window.external` in Microsoft JScript/MSHTML. Er zijn 185 openbare namen: 25 uit klassieke FBE 2.7.9, 10 toevoegingen in de getypeerde COM-interface van FBE Next en 150 in de uitgebreide dispatcher.

Controleer vóór een uitbreidingsaanroep `HasScriptingMethod(name)`. Argumenten worden op volgorde doorgegeven. Sla elk voorbeeld met `function Run()` op in een apart JS-bestand.

Een gewoon .js draait in MSHTML van het geopende boek. Een .batch.js draait in een aparte JScript-context. Beide gebruiken window.external voor de editor-API.

<a id="nl-nl-batch-script-examples"></a>

## Voorbeelden van batchscripts (.batch.js)

Deze voorbeelden combineren methoden van de Scripting API voor het verwerken van boeken en bestanden en het maken van rapporten. Een batchscript (.batch.js) kan ook gewone gebruikersscripts uitvoeren. Kopieer een voorbeeld, pas de absolute paden aan, sla het bestand als UTF-8 op in de map met gebruikersscripts en start het via het menu Scripts.

<a id="nl-nl-batch-example-library"></a>

### Bibliotheek controleren

<!-- batch-example-code -->

<a id="nl-nl-batch-example-attachments"></a>

### Bijlagen controleren

<!-- batch-example-code -->

<a id="nl-nl-batch-example-structure"></a>

### Structuur en voetnoten controleren

<!-- batch-example-code -->

<a id="nl-nl-batch-example-replace"></a>

### Voorbeeldweergave van een bulkvervanging

<!-- batch-example-code -->

<a id="nl-nl-batch-example-convert"></a>

### Een map converteren

<!-- batch-example-code -->

<a id="nl-nl-batch-example-form"></a>

### Parameterformulier en rapport

<!-- batch-example-code -->

<a id="nl-nl-practical-api-examples"></a>

## Praktische voorbeelden van API-gebruik

Gewone scripts werken met het geopende boek. Batchscripts verwerken meerdere boeken. De volledige voorbeelden beschrijven hoe u ze start, wat ze opleveren en welke beperkingen gelden.

- Boeken in batches verwerken ([Russisch](#practical-api-batch-ui) · [Engels](#en-practical-api-batch-ui))
- Parameterformulier ([Russisch](#practical-api-form) · [Engels](#en-practical-api-form))
- Tabelrapport ([Russisch](#practical-api-table) · [Engels](#en-practical-api-table))
- Voorbeeldweergave van wijzigingen ([Russisch](#practical-api-preview) · [Engels](#en-practical-api-preview))
- Tekstrapport ([Russisch](#practical-api-text) · [Engels](#en-practical-api-text))
- Een wijziging bevestigen ([Russisch](#practical-api-confirm) · [Engels](#en-practical-api-confirm))

<a id="nl-nl-fbe-286-compatibility"></a>

## Compatibiliteit met de API van FBE 2.8.6

Dezelfde namen vereenvoudigen het overzetten van scripts. Controleer argumenten, resultaten en editormodus. Het gedrag van FBE 2.8.6 is niet rechtstreeks gecontroleerd.

| Methode van FBE 2.8.6 | Categorie | Implementatie in FBE Next |
| --- | --- | --- |
| [`GetXMLDocument()`](#api-getxmldocument) | Dezelfde naam met extra gedrag | Onafhankelijke MSXML 6-DOM uit een XML-momentopname. |
| [`GetXML()`](#api-getxml) | Dezelfde naam met extra gedrag | Brontekst met aangepaste codering in de declaratie. ([`GetSourceText`](#api-getsourcetext)) |
| [`SetXMLDocument(doc)`](#api-setxmldocument) | Dezelfde naam met extra gedrag | Valideert de DOM en past de XML toe, met optioneel label voor Ongedaan maken. |
| [`SetXML(xml)`](#api-setxml) | Dezelfde naam met extra gedrag | Valideert de XML-tekst en past die toe, met optioneel label voor Ongedaan maken. ([`ApplySourceText`](#api-applysourcetext)) |
| [`SaveDocument()`](#api-savedocument) | Compatibiliteitswrapper | Slaat het huidige boek via de gedeelde opslagfunctie op. ([`SaveCurrentDocument`](#api-savecurrentdocument)) |
| [`SaveDocumentAs(path)`](#api-savedocumentas) | Dezelfde naam met extra gedrag | Slaat op onder een nieuw pad. Overschrijven vereist expliciete toestemming. ([`SaveCurrentDocumentAs`](#api-savecurrentdocumentas)) |
| [`SaveDocumentCopy(path)`](#api-savedocumentcopy) | Bestaande methode van FBE Next | Schrijft een onafhankelijke kopie en overschrijft standaard niets. |
| [`OpenDocument(path)`](#api-opendocument) | Zelfstandige implementatie | Opent een boek vanuit een `.batch.js`-controller en verwerkt niet-opgeslagen wijzigingen. |
| [`NewDocument()`](#api-newdocument) | Zelfstandige implementatie | Maakt vanuit een `.batch.js`-controller een schoon document zonder pad. |
| [`ValidateDocument()`](#api-validatedocument) | Compatibiliteitswrapper | Geeft de validatie van het huidige boek als booleaanse waarde terug. ([`ValidateCurrentDocument`](#api-validatecurrentdocument)) |
| [`ValidateXMLDocument(doc)`](#api-validatexmldocument) | Zelfstandige implementatie | Controleert de opgegeven DOM met de FB2-validator. |
| [`ValidateXML(xml)`](#api-validatexml) | Zelfstandige implementatie | Controleert de opgegeven tekst met de FB2-validator. |
| [`IsDocumentModified()`](#api-isdocumentmodified) | Bestaande methode van FBE Next | Geeft aan of er niet-opgeslagen wijzigingen zijn. |
| [`GetDocumentEncoding()`](#api-getdocumentencoding) | Zelfstandige implementatie | Opslagcodering of de declaratie in de bronmodus. |
| [`SetDocumentEncoding(encoding)`](#api-setdocumentencoding) | Zelfstandige implementatie | Controleert de codering en stelt die in. |
| [`SelectFolder()`](#api-selectfolder) | Ja | Selecteert een bestaande map. |
| [`SelectFile()`](#api-selectfile) | Ja | Selecteert één bestaand bestand. |
| [`SelectSaveFile()`](#api-selectsavefile) | Ja | Kiest een opslagpad en vraagt bevestiging voor vervanging. |
| [`CloseDocument()`](#api-closedocument) | Ja | Opent een leeg boek zonder titel en zet het script voort. |

Voeg `"executionMode":"classic-286"` toe aan de Script Card van het besturende `.js`. Klassieke bewerkings- en opslagopdrachten leveren geen waarde op en geven bij een fout een uitzondering. Validatie geeft `true` of een uitzondering. Positionele dialogen geven een pad of een lege tekenreeks. Met een JSON-object als tekenreeks gebruiken `SelectFolder` en `SelectSaveFile` het Next-contract.

[Contracten en voorbeeld in het Russisch](#fbe-286-compatibility) · [Contracten en voorbeeld in het Engels](#en-fbe-286-compatibility)

## Methodereferentie

<a id="nl-nl-legacy-category:api-versie-en-scriptomgeving"></a>

- [`GetScriptingApiVersion`](#api-getscriptingapiversion) — Terugbrengt de scripting API-versie als een string, momenteel `"1.6.0"`.
- [`HasScriptingMethod`](#api-hasscriptingmethod) — Verwacht de naam van een openbare methode als tekenreeks. Geeft `true` terug als de editor de methode ondersteunt, anders `false`.
- [`GetScriptingCapabilities`](#api-getscriptingcapabilities) — Geeft een JSON-object terug met `schemaVersion`, `apiVersion` en aanduidingen van de ondersteunde functies.
- [`GetCurrentScriptPath`](#api-getcurrentscriptpath) — Brengt het absolute pad van het actieve script of een lege string buiten een scriptcontext terug.
- [`GetCurrentScriptDirectory`](#api-getcurrentscriptdirectory) — Geeft de map van het actieve script terug met afsluitend scheidingsteken, of een lege tekenreeks buiten de uitvoeringscontext.
- [`GetCurrentScriptName`](#api-getcurrentscriptname) — Brengt de naam van het actieve script weer, of een lege lijn buiten een scriptcontext.
- [`GetCurrentScriptId`](#api-getcurrentscriptid) — Brengt het geregistreerde script UID of een lege string voor een niet geregistreerd script of afwezige context terug.
- [`GetScriptsRootDirectory`](#api-getscriptsrootdirectory) — Herstelt de absolute wortel waaronder de editor scripts ontdekt.
- [`GetInterfaceLanguage`](#api-getinterfacelanguage) — Geeft de taalcode van de gebruikersinterface terug, bijvoorbeeld `nl-NL`.
- [`GetCurrentViewMode`](#api-getcurrentviewmode) — Geeft `design`, `description` of `source` terug. Zonder geopend boek geeft de methode de lege tekenreeks `""` terug. Controleer met `IsDocumentOpen()` of er een boek open is.
- [`IsDocumentModified`](#api-isdocumentmodified) — Herstelt of het open document niet is opgeslagen.

Zie ook · [`SaveDocument()`](#api-savedocument), [`GetDocumentInfo()`](#api-getdocumentinfo).


<a id="nl-nl-legacy-category:documentpaden-en-omgeving"></a>

- [`GetDocumentFilePath`](#api-getdocumentfilepath) — Brengt het normale huidige documentpad terug. Niet opgeslagen documenten of een pad dat niet kan worden genormeerd, geven een lege string.
- [`GetDocumentFileName`](#api-getdocumentfilename) — Het geeft de bestandsnaam van het huidige document of een lege string voor de eerste opslag terug.
- [`GetDocumentDirectory`](#api-getdocumentdirectory) — Geeft de map van het boek terug zonder afsluitend scheidingsteken, behalve bij de hoofdmap van een station. Als het pad ontbreekt, is de tekenreeks leeg.
- [`GetStylePath`](#api-getstylepath) — Brengt het absolute pad terug naar de editor stijlen directory.
- [`GetProgramVersion`](#api-getprogramversion) — Geeft de versie van de toepassing terug als tekenreeks. Gebruik `GetScriptingApiVersion()` om de API-versie op te vragen.
- [`GetUUID`](#api-getuuid) — Genereert een UUID en geeft deze terug als tekenreeks in hoofdletters zonder accolades.
- [`GetNBSP`](#api-getnbsp) — Geeft de vaste spatie U+00A0 terug, ongeacht de weergave.
- [`IsFastMode`](#api-isfastmode) — Het geeft terug of de editor in snelle modus is.
- [`GetViewWidth`](#api-getviewwidth) — Brengt de beeldbreedte in pixels terug.
- [`GetViewHeight`](#api-getviewheight) — Het geeft de beeldhoogte in pixels terug.

<a id="nl-nl-legacy-category:dom-bewerken-ongedaan-maken-en-xml-bron"></a>

- [`BeginUndoUnit`](#api-beginundounit) — Opent een groep met een naam in de geschiedenis voor ongedaan maken van het visuele DOM van het opgegeven MSHTML-document. Wijzigingen in Scintilla in de bronweergave vallen erbuiten.
- [`EndUndoUnit`](#api-endundounit) — Sluit de groep in de geschiedenis van het visuele DOM van hetzelfde MSHTML-document. Roep deze methode doorgaans aan in `finally`. Ze heeft geen invloed op de geschiedenis van Scintilla.
- [`inflateBlock`](#api-inflateblock) — Lees of stel de Boolean-indekseerde eigenschap voor een paragraafselement in. Geef bijvoorbeeld `window.external.inflateBlock(element) = true` toe in Microsoft JScript.
- [`InflateParagraphs`](#api-inflateparagraphs) — Maakt lege alinea’s in het opgegeven MSHTML-element zichtbaar.
- [`SetStyleEx`](#api-setstyleex) — Geef het MSHTML-document, het doelelement en de stijlnaam door om de uitgebreide stijl van de editor toe te passen. Er is geen retourwaarde.
- [`BeginDocumentUpdate`](#api-begindocumentupdate) — Geef een Undo-etiket en JSON `{}` of `{"suspendRedraw":true}` door. Brengt een token terug voor groeperingsbewerkingen. Dit doet geen verandering terug als er een uitzondering optreedt.
- [`EndDocumentUpdate`](#api-enddocumentupdate) — Geef de door `BeginDocumentUpdate` geretourneerde token. Sluit de innerste groep en retourneert `true` op succes.
- [`GetSourceText`](#api-getsourcetext) — Terugbrengt de volledige FB2/FBD XML als een string.

Zie ook · [`GetXML()`](#api-getxml), [`GetXMLDocument()`](#api-getxmldocument), [`ApplySourceText()`](#api-applysourcetext), [`SerializeCurrentDocument()`](#api-serializecurrentdocument).

- [`ValidateSourceText`](#api-validatesourcetext) — Geef de kandidaat XML door als een string. Het geeft terug of de XML de validatie slaat, met gegevens beschikbaar via `GetLastSourceDiagnostic()`.

Zie ook · [`ValidateXML()`](#api-validatexml), [`ValidateCurrentDocument()`](#api-validatecurrentdocument), [`SetXML()`](#api-setxml).

- [`GetLastSourceDiagnostic`](#api-getlastsourcediagnostic) — Geeft de diagnose van de laatste XML-bewerking terug als JSON met `valid`, `message`, `line` en `column`.
- [`ApplySourceText`](#api-applysourcetext) — Past de XML-tekst toe op het boek met een label voor ongedaan maken. Sluit eerst de groepen die met `BeginDocumentUpdate` zijn geopend.

Zie ook · [`SetXML()`](#api-setxml), [`SetXMLDocument()`](#api-setxmldocument), [`GetSourceText()`](#api-getsourcetext), [`ValidateSourceText()`](#api-validatesourcetext).

- [`ValidateCurrentDocument`](#api-validatecurrentdocument) — Geef een JSON-opties string door, meestal `{}`. Returneert JSON met `status`, `valid`, `diagnosticsComplete`, `errors` en `warnings` zonder het boek te wijzigen.

Zie ook · [`ValidateDocument()`](#api-validatedocument), [`ValidateXML()`](#api-validatexml), [`ValidateXMLDocument()`](#api-validatexmldocument).


<a id="nl-nl-legacy-category:opslaan-en-serialiseren"></a>

‘Opslaan’ en ‘Opslaan als’ werken pad of opslagpunt bij na succes en weigeren niet-toegepaste bronwijzigingen. Kopiëren en serialiseren lezen de huidige bron en behouden boek, geschiedenis, selectie en codering. Een geopend document en een actief script zijn vereist. Sluit groepen voor ongedaan maken vóór de aanroep.

- [`SaveCurrentDocument`](#api-savecurrentdocument) — Geeft `true` terug nadat het boek met een bestaande bestandsnaam is opgeslagen. Gebruik voor een nieuw boek ‘Opslaan als’. Externe bestandswijzigingen leiden tot `document-modified-externally`. ZIP-items kunnen worden bijgewerkt. Terugschrijven naar een RAR-archief wordt niet ondersteund.

Zie ook · [`SaveDocument()`](#api-savedocument), [`SaveCurrentDocumentAs()`](#api-savecurrentdocumentas), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveCurrentDocumentAs`](#api-savecurrentdocumentas) — Verwacht een absoluut `.fb2`- of `.fbd`-pad en de booleaanse optie `overwrite`. Geeft `true` terug na schrijven en bijwerken van het huidige pad. Met `overwrite:false` blijft een bestaand bestand ongewijzigd.

Zie ook · [`SaveDocumentAs()`](#api-savedocumentas), [`SaveCurrentDocument()`](#api-savecurrentdocument), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveDocumentCopy`](#api-savedocumentcopy) — Verwacht een absoluut `.fb2`- of `.fbd`-pad en de booleaanse optie `overwrite`. Geeft `true` terug nadat de onafhankelijke kopie is geschreven. Het huidige bestand, een alias daarvan en een archiefbestand zijn geen geldige doelen.

Zie ook · [`SaveDocument()`](#api-savedocument), [`SaveDocumentAs()`](#api-savedocumentas), [`SaveSerializedDocumentCopy()`](#api-saveserializeddocumentcopy).

- [`SerializeCurrentDocument`](#api-serializecurrentdocument) — Geeft de volledige FB2/FBD-XML terug als UTF-16-tekenreeks in JScript. Ongeldige XML-bron of overschrijding van de groottelimiet leidt tot een COM-fout.

Zie ook · [`GetXML()`](#api-getxml), [`GetSourceText()`](#api-getsourcetext), [`SaveSerializedDocumentCopy()`](#api-saveserializeddocumentcopy).

- [`SaveSerializedDocumentCopy`](#api-saveserializeddocumentcopy) — Verwacht een absoluut doelpad en een tekenreeks met een JSON-object. `format` en `encoding` stellen formaat en codering in. De booleaanse `overwrite` staat vervangen toe. De standaardwaarden zijn `current`, `current` en `false`. Formaat en extensie moeten overeenkomen. Geeft `true` terug zodra de kopie is geschreven. `format`: `current`, `fb2`, `fbd`. `encoding`: `current`, `utf-8`.

<a id="nl-nl-legacy-category:selectie-en-bladwijzers"></a>

- [`CreateSelectionBookmark`](#api-createselectionbookmark) — Brengt een onduidelijke token terug voor de huidige selectie. Het token behoort tot deze script invocatie.
- [`RestoreSelectionBookmark`](#api-restoreselectionbookmark) — Geef me het teken. Terug brengt `true` wanneer het wordt hersteld, of `false` als de selectie niet langer kan worden hersteld.
- [`ReleaseSelectionBookmark`](#api-releaseselectionbookmark) — Geef me het teken. Returneert `true` wanneer vrijgegeven of `false` voor een onbekende of al vrijgegeven token.
- [`GetSelectionText`](#api-getselectiontext) — Het geeft de geselecteerde gewone tekst of een lege string terug als er geen tekst is geselecteerd.
- [`GetSelectionHtml`](#api-getselectionhtml) — Geeft de selectie terug als HTML. In de broncodeweergave worden speciale tekens in de tekst als HTML-entiteiten weergegeven.
- [`GetSelectionInfo`](#api-getselectioninfo) — Returneert JSON met `schemaVersion`, `view`, `type`, `textLength` en `controlCount`.

<a id="nl-nl-legacy-category:dialoogvensters-en-gebruikersinvoer"></a>

Bestandsvensters verwachten opties als JSON-tekenreeks. Afhankelijk van het venster: `title`, `initialDirectory`, `initialFileName`, `defaultExtension`, `multiSelect` en maximaal 32 filters met `name` en `pattern`. Statuswaarden: `ok`, `cancelled`, `error` (met `code`, `hresult` en `message`). De vensters selecteren alleen paden.

- [`MsgBox`](#api-msgbox) — Geef een berichtstring door om een klassiek berichtvak te weergeven. Er is geen retourwaarde.
- [`AskYesNo`](#api-askyesno) — Geef me een vraag. Keert `true` alleen terug als de gebruiker Ja kiest.
- [`InputBox`](#api-inputbox) — Pass prompt, titel en eerste waarde stringen. Terugstelt de ingegeven tekst of een lege string bij annulering. Controleer `GetModalResult()` om lege input te onderscheiden van annuleren.
- [`GetModalResult`](#api-getmodalresult) — Geeft het numerieke resultaat van het klassieke invoervenster terug: gewoonlijk `6` bij bevestiging en `2` bij annulering.
- [`SelectOpenFile`](#api-selectopenfile) — Verwacht een JSON-tekenreeks met opties. Geeft `path` voor één bestaand bestand terug of `paths` met `multiSelect:true`.
- [`SelectSaveFile`](#api-selectsavefile) — Verwacht een JSON-tekenreeks met opties en geeft het doelpad `path` terug. Windows vraagt bevestiging bij het vervangen van een bestaand bestand. Het venster schrijft geen gegevens en ondersteunt geen meervoudige selectie.
- [`SelectFolder`](#api-selectfolder) — Verwacht een JSON-tekenreeks met opties zonder bestandsfilters. Geeft `path` of `paths` voor bestaande mappen terug.
- [`SelectFile`](#api-selectfile) — Selecteert één bestaand bestand.
- [`SelectFiles`](#api-selectfiles) — Selecteert meerdere bestanden. `new VBArray(value).toArray()`.
- [`InputBoxEx`](#api-inputboxex) — Geef een JSON-string door met optionele stringvelden `title`, `prompt` en `value`. Returneert JSON met `accepted` en `value` bij normale voltooiing, of een foutobject. Het modale resultaat is onveranderd.
- [`ShowMessage`](#api-showmessage) — Voer bericht, titel, knopplossing en icoonstringen. Retourt JSON met `status` en de geselecteerde `button`.
- [`SelectFromList`](#api-selectfromlist) — Geef een JSON-opties objectreeks door met items en hun ID's. Returneert een JSON-resultaat met `selectedId` op succes.
- [`SelectMultipleFromList`](#api-selectmultiplefromlist) — Geef een JSON-opties objectreeks door met items en hun ID's. Returneert een JSON-resultaat met een mogelijk lege `selectedIds`-array op succes.
- [`ChooseColor`](#api-choosecolor) — Opent de kleurkiezer met de opgegeven beginkleur. Geeft JSON terug met de kleur `#RRGGBB` of de annulerings- of foutstatus.

<a id="nl-nl-legacy-category:klembord"></a>

- [`GetClipboardText`](#api-getclipboardtext) — Herstelt Unicode plain text, of een lege string wanneer er geen plain textformaat beschikbaar is.
- [`SetClipboardText`](#api-setclipboardtext) — Geef de Unicode-tekst om te publiceren. Het geeft `true` terug op succes en geeft een COM-fout op mislukking.
- [`GetClipboardHtml`](#api-getclipboardhtml) — Herstelt een gesanaliseerd HTML-fragment als een string, of een lege string wanneer geen bruikbare HTML beschikbaar is.
- [`SetClipboardHtml`](#api-setclipboardhtml) — Schoont het HTML-fragment op en plaatst het samen met de tekstversie op het klembord. Geeft bij succes `true` terug.

<a id="nl-nl-legacy-category:boekmetadata-en-genres"></a>

- [`GenrePopup`](#api-genrepopup) — Geef het MSHTML-element en de schermcoördinaten in pixels door. Terugkeer de gekozen genre-ID, of `null` bij annulering.
- [`GetExtendedStyle`](#api-getextendedstyle) — Geef de element-ID als een string door. Herstelt of de uitgebreide stijl is ingeschakeld.
- [`DescShowElement`](#api-descshowelement) — Wijzigt de zichtbaarheid van het beschrijvingselement met de opgegeven ID.
- [`DescShowMenu`](#api-descshowmenu) — Geef het menu-knop-element en de schermcoördinaten in pixels. De gekozen element-ID of een leeg resultaat.

<a id="nl-nl-legacy-category:statusbalk-voortgang-en-annulering"></a>

- [`SetStatusBarText`](#api-setstatusbartext) — Pas een string door om het klassieke statusbalk bericht in te stellen. Er is geen retourwaarde.
- [`BeginProgress`](#api-beginprogress) — Opent een voortgangsvenster met een titel en maximumwaarde. Geeft een token terug.
- [`SetProgress`](#api-setprogress) — Geef de progressie-token, numerieke waarde en berichtstreng door. `true` terug op succes.
- [`IsProgressCancelled`](#api-isprogresscancelled) — Controleert aan de hand van het voortgangstoken of de gebruiker de bewerking heeft geannuleerd.
- [`EndProgress`](#api-endprogress) — Sluit het voortgangsvenster met het token en geeft `true` terug.
- [`PushStatusBarText`](#api-pushstatusbartext) — Geef een string om het te laten zien op de statusstack van het actieve script. Hij geeft een token terug voor het opblazen.
- [`PopStatusBarText`](#api-popstatusbartext) — Geef me de token voor de bovenste ingang. Terugbrengt `true`; een ongeldige of out-of-order token geeft een COM-fout.
- [`ClearStatusBarText`](#api-clearstatusbartext) — Maakt de stapel met statusbalkmeldingen van het actieve script leeg en geeft `true` terug.

<a id="nl-nl-legacy-category:bijlagen-tekstbestanden-en-paden"></a>

Tekstbestanden ondersteunen `utf-8`, `utf-8-bom`, `utf-16le` en `windows-1251`. De limiet is 8 MiB. Relatieve paden starten in de werkmap van de editor. Gebruik `GetCurrentScriptDirectory()` voor de scriptmap.

- [`GetBinarySize`](#api-getbinarysize) — Geef Base64-gegevens door als een string. De gedecodeerde grootte in bytes.
- [`SaveBinary`](#api-savebinary) — Geef de bestemming, Base64-gegevens en Boolean-optie door. Terug brengt `true` na een volledig schrijven of `false` bij annulering of storing.
- [`GetImageDimsByPath`](#api-getimagedimsbypath) — Ga door een beeldpad. Terugbrengt een afmetingsstring zoals `640x480`, of een lege string op fout.
- [`GetImageDimsByData`](#api-getimagedimsbydata) — Geef de door de COM-methode aanvaarde beeldgegevens door. Terugbrengt afmetingen zoals `640x480`, of een lege string op fout.
- [`GetBinaryInfo`](#api-getbinaryinfo) — Geeft de eigenschappen van de bijlage terug als JSON. Het veld `size` bevat de grootte in bytes.
- [`GenerateUniqueBinaryId`](#api-generateuniquebinaryid) — Normaliseert de gewenste naam en geeft een beschikbare bijlage-ID terug, met een achtervoegsel bij een conflict.
- [`AddBinaryFromFile`](#api-addbinaryfromfile) — Voegt een bestand als bijlage toe met de gewenste ID en een optioneel MIME-type. Geeft de toegekende ID terug.
- [`ReplaceBinaryFromFile`](#api-replacebinaryfromfile) — Vervangt de inhoud van de bijlage met de opgegeven ID. Het MIME-type is optioneel. Geeft bij succes `true` terug.
- [`RemoveBinary`](#api-removebinary) — Verwijdert de bijlage met de opgegeven ID. De standaardwaarde van `removeReferences` is `false`. Een onbekende ID of verwijzingen die niet veilig kunnen worden verwijderd, veroorzaken een COM-fout.
- [`SaveAllBinaries`](#api-saveallbinaries) — Geef een output directory door en opsioneel het overschrijfbeleid. Returneert JSON met getallen `saved`, `skipped`, `errors` en resultaten per object.
- [`ReadTextFile`](#api-readtextfile) — Geef een bestandspad en optionele codering door. De tekst teruggeeft. Bij weglaten wordt BOM-detectie gebruikt en worden bestanden zonder BOM gelezen als UTF-8.
- [`WriteTextFile`](#api-writetextfile) — Geef het pad, tekst en optionele codering door. Vervangt een bestaande bestand en geeft `true` terug op succes. De ouderlijst moet bestaan.
- [`WriteTextFileEx`](#api-writetextfileex) — Verwacht pad, tekst, de booleaanse optie `overwrite` en desgewenst de codering. Geeft `true` terug na schrijven. Met `overwrite:false` veroorzaakt een bestaand of gelijktijdig aangemaakt bestand een COM-fout.
- [`FileExists`](#api-fileexists) — Geef me een pad. Het geeft terug of het een toegankelijk bestaand bestand is.
- [`DirectoryExists`](#api-directoryexists) — Geef me een pad. Het geeft terug of het een toegankelijk bestaande directory is.
- [`CreateDirectory`](#api-createdirectory) — Geef het gevraagde adrespad door. Creëert ontbrekende directories en geeft `true` terug als het directory bestaat of met succes is gemaakt.
- [`CombinePath`](#api-combinepath) — Geef een directory en een bestandsnaam of relatief pad door. De resulterende pathstring teruggeeft.
- [`GetFileName`](#api-getfilename) — Geeft het laatste onderdeel van het opgegeven pad terug.
- [`GetDirectoryName`](#api-getdirectoryname) — Ga door een padstring. Terugbrengt het directory gedeelte, of een lege string als er geen is.
- [`GetExtension`](#api-getextension) — Ga door een padstring. Terugbrengt de uitbreiding met zijn punt, of een lege string indien zij afwezig is.
- [`GetTempDirectory`](#api-gettempdirectory) — Terugbrengt de Windows tijdelijke directory met een achterstapseparator.
- [`GetTempFileName`](#api-gettempfilename) — Als optie geef je een voorvoegsel en een verlengstuk. Terugbrengt de absolute naam van een nieuw gecreëerd uniek bestand. Het script is verantwoordelijk voor het verwijderen.

<a id="nl-nl-legacy-category:scriptinstellingen"></a>

- [`GetScriptSetting`](#api-getscriptsetting) — Geeft de opgeslagen instelling voor de tekstsleutel of de opgegeven standaardwaarde terug.
- [`SetScriptSetting`](#api-setscriptsetting) — Geef een string-sleutel en een ondersteunde waarde door. Terugkeer `true` na de atoomschrijving of `false` bij een toegangs- of groottebeperking.
- [`RemoveScriptSetting`](#api-removescriptsetting) — Geef me een string-sleutel. Brengt een Boolean terug die succes aangeeft; de sleutel kan al afwezig zijn.
- [`ClearScriptSettings`](#api-clearscriptsettings) — Verwijdert de instellingen die tot dit script behoren en geeft een Boolean-indicator terug.

<a id="nl-nl-legacy-category:diagnostiek-logboek-en-lokalisatie"></a>

- [`IsDiagnosticTraceEnabled`](#api-isdiagnostictraceenabled) — Brengt de Booleanse staat van diagnostische opsporing terug.
- [`TraceScript`](#api-tracescript) — Geef me een diagnostische code en bericht. Schrijft op opsporing wanneer ingeschakeld. Er is geen retourwaarde.
- [`GetLocalizedString`](#api-getlocalizedstring) — Geef me een string-sleutel. Terugbrengt de overeenkomstige gelokaliseerde string.
- [`LogMessage`](#api-logmessage) — Registreert een bericht op het opgegeven niveau. Geeft `false` terug als registratie uitstaat of de limiet is bereikt.
- [`GetLastScriptingError`](#api-getlastscriptingerror) — Returneert JSON met `schemaVersion` en `hasError`, plus `method`, `hresult`, `code` en `message` wanneer een fout is opgenomen. Gewone `false`-resultaten stellen het niet vast.
- [`ClearLastScriptingError`](#api-clearlastscriptingerror) — Verwijdert de laatste API-fout van het huidige script en geeft `true` terug.

<a id="nl-nl-legacy-category:api-160--documentautomatisering"></a>

- [`OpenDocument`](#api-opendocument) — Opent synchroon een FB2- of FBD-boek.

Zie ook · [`NewDocument()`](#api-newdocument), [`CloseCurrentDocument()`](#api-closecurrentdocument), [`RunDocumentScript()`](#api-rundocumentscript), [`RunDocumentScriptEx()`](#api-rundocumentscriptex).

- [`CloseCurrentDocument`](#api-closecurrentdocument) — Sluit het huidige boek.
- [`CloseDocument`](#api-closedocument) — Opent een leeg boek zonder titel en zet het script voort.
- [`NewDocument`](#api-newdocument) — Maakt een leeg boek op basis van de FB2-sjabloon.

Zie ook · [`OpenDocument()`](#api-opendocument), [`CloseCurrentDocument()`](#api-closecurrentdocument), [`ExitApplication()`](#api-exitapplication).

- [`IsDocumentOpen`](#api-isdocumentopen) — Geeft aan of een boek open is.
- [`ExitApplication`](#api-exitapplication) — Plant de normale afsluiting van de editor.
- [`GetXML`](#api-getxml) — Retourneert de volledige huidige XML.

Zie ook · [`GetXMLDocument()`](#api-getxmldocument), [`GetSourceText()`](#api-getsourcetext), [`SerializeCurrentDocument()`](#api-serializecurrentdocument), [`SetXML()`](#api-setxml).

- [`GetXMLDocument`](#api-getxmldocument) — Retourneert een onafhankelijk MSXML 6 XML-DOM.

Zie ook · [`GetXML()`](#api-getxml), [`SetXMLDocument()`](#api-setxmldocument), [`ValidateXMLDocument()`](#api-validatexmldocument), [`GetSourceText()`](#api-getsourcetext).

- [`SetXML`](#api-setxml) — Past een XML-tekenreeks toe op het huidige boek.

Zie ook · [`SetXMLDocument()`](#api-setxmldocument), [`ApplySourceText()`](#api-applysourcetext), [`ValidateXML()`](#api-validatexml), [`GetXML()`](#api-getxml).

- [`SetXMLDocument`](#api-setxmldocument) — Past een XML-DOM toe op het huidige boek.

Zie ook · [`GetXMLDocument()`](#api-getxmldocument), [`SetXML()`](#api-setxml), [`ApplySourceText()`](#api-applysourcetext), [`ValidateXMLDocument()`](#api-validatexmldocument).

- [`ValidateXML`](#api-validatexml) — Valideert een XML-tekenreeks volgens de FB2-regels.

Zie ook · [`ValidateXMLDocument()`](#api-validatexmldocument), [`ValidateDocument()`](#api-validatedocument), [`ValidateSourceText()`](#api-validatesourcetext), [`SetXML()`](#api-setxml).

- [`ValidateXMLDocument`](#api-validatexmldocument) — Valideert een XML-DOM volgens de FB2-regels.

Zie ook · [`ValidateXML()`](#api-validatexml), [`ValidateDocument()`](#api-validatedocument), [`GetXMLDocument()`](#api-getxmldocument), [`SetXMLDocument()`](#api-setxmldocument).

- [`ValidateDocument`](#api-validatedocument) — Valideert het huidige boek.

Zie ook · [`ValidateCurrentDocument()`](#api-validatecurrentdocument), [`ValidateXML()`](#api-validatexml), [`ValidateXMLDocument()`](#api-validatexmldocument), [`GetLastSourceDiagnostic()`](#api-getlastsourcediagnostic).

- [`SaveDocument`](#api-savedocument) — Slaat het huidige boek op.

Zie ook · [`SaveCurrentDocument()`](#api-savecurrentdocument), [`SaveDocumentAs()`](#api-savedocumentas), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveDocumentAs`](#api-savedocumentas) — Slaat het boek op een nieuw pad op.

Zie ook · [`SaveCurrentDocumentAs()`](#api-savecurrentdocumentas), [`SaveDocument()`](#api-savedocument), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`GetDocumentEncoding`](#api-getdocumentencoding) — Geeft de opslagcodering terug.

Zie ook · [`SetDocumentEncoding()`](#api-setdocumentencoding), [`GetXML()`](#api-getxml).

- [`SetDocumentEncoding`](#api-setdocumentencoding) — Stelt de opslagcodering in.

Zie ook · [`GetDocumentEncoding()`](#api-getdocumentencoding), [`SetXML()`](#api-setxml).

- [`RunDocumentScript`](#api-rundocumentscript) — Voert een regulier script uit voor het huidige boek.
- [`ListFiles`](#api-listfiles) — Geeft een lijst van bestanden.
- [`ListDirectories`](#api-listdirectories) — Geeft een lijst van mappen.
- [`CopyFile`](#api-copyfile) — Kopieert een bestand.
- [`MoveFile`](#api-movefile) — Verplaatst of hernoemt een bestand.
- [`GetFileInfo`](#api-getfileinfo) — Leest informatie over een bestand.
- [`GetFileHash`](#api-getfilehash) — Berekent een controlesom van de bestandsinhoud.
- [`AreSameFile`](#api-aresamefile) — Controleert of twee paden naar hetzelfde fysieke bestand verwijzen.
- [`AreSameDirectory`](#api-aresamedirectory) — Controleert of twee paden naar dezelfde fysieke map verwijzen.
- [`ListScripts`](#api-listscripts) — Geeft geregistreerde scripts en hun geschiktheid voor batchverwerking weer.
- [`GetScriptInfo`](#api-getscriptinfo) — Leest informatie over een script en de voor batchverwerking gecontroleerde revisie.
- [`SetCurrentViewMode`](#api-setcurrentviewmode) — Wisselt de editorweergave.
- [`GetDocumentInfo`](#api-getdocumentinfo) — Leest de toestand van het huidige boek.
- [`GetDocumentLocation`](#api-getdocumentlocation) — Leest de locatie van het huidige boek.
- [`CanUndo`](#api-canundo) — Controleert of een handeling ongedaan kan worden gemaakt.
- [`CanRedo`](#api-canredo) — Controleert of een ongedaan gemaakte handeling opnieuw kan worden uitgevoerd.
- [`Undo`](#api-undo) — Maakt een handeling in de editor ongedaan.
- [`Redo`](#api-redo) — Voert een ongedaan gemaakte handeling opnieuw uit.
- [`RunDocumentScriptEx`](#api-rundocumentscriptex) — Voert een documentscript met argumenten uit en controleert de voorwaarden voor uitvoering zonder dialoogvensters. Met `collectMessages:true` staan de teksten van `MsgBox` in de array `messages`. Andere dialogen blijven beschikbaar. Deze optie is niet compatibel met `interactive:false`.
- [`IsBatchMode`](#api-isbatchmode) — Controleert of het script wordt uitgevoerd in een batchcontext.
- [`GetScriptArguments`](#api-getscriptarguments) — Leest de argumenten van de huidige uitvoering.
- [`SetScriptResult`](#api-setscriptresult) — Geeft een resultaat terug aan het aanroepende script.
- [`GetDocumentStatistics`](#api-getdocumentstatistics) — Telt woorden, tekens, alinea’s, hoofdstukken, secties, afbeeldingen, noten, opmerkingen, koppelingen en bijlagen.
- [`GetBookMetadata`](#api-getbookmetadata) — Leest boekmetadata, waaronder geneste reeksen en de annotatie in XML.
- [`InspectDocumentFile`](#api-inspectdocumentfile) — Analyseert een FB2- of FBD-bestand zonder het in de editor te openen.
- [`GetDocumentOutline`](#api-getdocumentoutline) — Geeft secties in documentvolgorde weer.
- [`GetDocumentLinks`](#api-getdocumentlinks) — Geeft koppelingen en verwijzingen naar afbeeldingen weer.
- [`FindBrokenLinks`](#api-findbrokenlinks) — Zoekt ongeldige koppelingen.
- [`FindDuplicateIds`](#api-findduplicateids) — Zoekt dubbele identificaties.
- [`FindUnreferencedBinaries`](#api-findunreferencedbinaries) — Zoekt bijlagen zonder interne verwijzingen.
- [`GetNotes`](#api-getnotes) — Geeft noten en opmerkingen, het aantal verwijzingen en diagnostische gegevens terug.
- [`ListBinaries`](#api-listbinaries) — Geeft een lijst van binaire bijlagen.
- [`GetBinaryReferences`](#api-getbinaryreferences) — Zoekt waar een bijlage wordt gebruikt.
- [`GetBinaryHash`](#api-getbinaryhash) — Berekent de SHA-256 van een bijlage.
- [`FindDuplicateBinaries`](#api-findduplicatebinaries) — Groepeert bijlagen met identieke binaire inhoud.
- [`GetCoverImage`](#api-getcoverimage) — Geeft afbeeldingen weer die als boekomslag zijn ingesteld.
- [`FindText`](#api-findtext) — Selecteert de dichtstbijzijnde overeenkomst.
- [`FindAllText`](#api-findalltext) — Geeft de tekst van de gevonden overeenkomsten terug.
- [`ReplaceText`](#api-replacetext) — Vervangt de dichtstbijzijnde overeenkomst of controleert de vervanging vooraf.
- [`ReplaceAllText`](#api-replacealltext) — Vervangt overeenkomsten binnen het opgegeven bereik of controleert of de hele bewerking mogelijk is.
- [`CountMatches`](#api-countmatches) — Telt de overeenkomsten.
- [`GoToElement`](#api-gotoelement) — Gaat naar een FB2-element op basis van de identificatie.
- [`GoToSourcePosition`](#api-gotosourceposition) — Verplaatst de cursor naar een positie in de XML.
- [`SelectElement`](#api-selectelement) — Selecteert de tekst van een DOM-element.
- [`SetBookMetadata`](#api-setbookmetadata) — Werkt opgegeven metadatavelden bij en behoudt geneste reeksen en de XML-annotatie.
- [`RenameElementId`](#api-renameelementid) — Wijzigt een unieke identificatie en werkt interne verwijzingen bij.
- [`GenerateUniqueElementId`](#api-generateuniqueelementid) — Zoekt een ongebruikte XML-identificatie.
- [`RenumberNotes`](#api-renumbernotes) — Hernummert de numerieke markeringen van noten of opmerkingen.
- [`GetImportFormats`](#api-getimportformats) — Geeft de beschikbare importindelingen weer.
- [`GetExportFormats`](#api-getexportformats) — Geeft de beschikbare exportindelingen weer.
- [`ImportDocument`](#api-importdocument) — Importeert een boek in de editor.
- [`ExportDocument`](#api-exportdocument) — Exporteert een momentopname van het huidige boek.
- [`ConvertFile`](#api-convertfile) — Converteert een bestand zonder het in de editor te openen.
- [`NormalizeDocumentStructure`](#api-normalizedocumentstructure) — Vindt of verwijdert lege secties.
- [`MergeSections`](#api-mergesections) — Voegt aangrenzende secties met hetzelfde bovenliggende element samen. Geef in de bronweergave alleen sectie-ID’s als tekenreeksen door. In de tekst- en beschrijvingsweergave zijn ook MSHTML-elementen met een ID toegestaan.
- [`RenameBinary`](#api-renamebinary) — Hernoemt een bijlage en werkt verwijzingen ernaar bij.
- [`SetCoverImage`](#api-setcoverimage) — Wijst een afbeelding toe als boekomslag.
- [`RemoveCoverImage`](#api-removecoverimage) — Verwijdert toewijzingen van afbeeldingen als boekomslag.
- [`ShowForm`](#api-showform) — Toont een formulier en geeft de ingevoerde waarden terug.
- [`ShowTable`](#api-showtable) — Toont een rapport als sorteerbare tabel.
- [`ShowTextReport`](#api-showtextreport) — Toont een tekstverslag waarin u kunt zoeken.
- [`ShowPreview`](#api-showpreview) — Vergelijkt regels, toont wijzigingsstatistieken en kan ongewijzigde blokken inklappen.

<!-- scripting-api-cs-CZ -->

<a id="reference-cs-cz"></a>

# Příručka API uživatelských skriptů

API 1.6.0 je dostupné jako `window.external` v Microsoft JScript/MSHTML. Nabízí 185 veřejných názvů: 25 z klasického FBE 2.7.9, 10 přidaných v typovaném rozhraní COM FBE Next a 150 v rozšířeném dispečeru.

Před voláním rozšíření ověřte `HasScriptingMethod(name)`. Argumenty jsou poziční. Každý příklad s `function Run()` uložte do samostatného souboru JS.

Běžný .js běží v MSHTML otevřené knihy. Dávkový .batch.js běží v samostatném kontextu JScript. Oba volají API editoru přes window.external.

<a id="cs-cz-batch-script-examples"></a>

## Příklady dávkových skriptů (.batch.js)

Tyto příklady kombinují metody Scripting API pro zpracování knih a souborů a tvorbu zpráv. Dávkový skript (.batch.js) může spouštět i běžné uživatelské skripty. Zkopírujte příklad, upravte absolutní cesty, uložte soubor v UTF-8 do složky uživatelských skriptů a spusťte jej z nabídky Skripty.

<a id="cs-cz-batch-example-library"></a>

### Kontrola knihovny

<!-- batch-example-code -->

<a id="cs-cz-batch-example-attachments"></a>

### Kontrola příloh

<!-- batch-example-code -->

<a id="cs-cz-batch-example-structure"></a>

### Kontrola struktury a poznámek pod čarou

<!-- batch-example-code -->

<a id="cs-cz-batch-example-replace"></a>

### Náhled hromadného nahrazení

<!-- batch-example-code -->

<a id="cs-cz-batch-example-convert"></a>

### Převod složky

<!-- batch-example-code -->

<a id="cs-cz-batch-example-form"></a>

### Formulář parametrů a zpráva

<!-- batch-example-code -->

<a id="cs-cz-practical-api-examples"></a>

## Praktické příklady použití API

Běžné skripty pracují s otevřenou knihou. Dávkové skripty zpracovávají více knih. Úplné příklady popisují spuštění, očekávaný výsledek a omezení.

- Dávkové zpracování knih ([ruština](#practical-api-batch-ui) · [angličtina](#en-practical-api-batch-ui))
- Formulář parametrů ([ruština](#practical-api-form) · [angličtina](#en-practical-api-form))
- Tabulková zpráva ([ruština](#practical-api-table) · [angličtina](#en-practical-api-table))
- Náhled změn ([ruština](#practical-api-preview) · [angličtina](#en-practical-api-preview))
- Textová zpráva ([ruština](#practical-api-text) · [angličtina](#en-practical-api-text))
- Potvrzení změny ([ruština](#practical-api-confirm) · [angličtina](#en-practical-api-confirm))

<a id="cs-cz-fbe-286-compatibility"></a>

## Kompatibilita s API FBE 2.8.6

Shodné názvy usnadňují přenos skriptů. Ověřte argumenty, výsledky a režim editoru. Chování FBE 2.8.6 nebylo přímo ověřeno.

| Metoda FBE 2.8.6 | Kategorie | Implementace ve FBE Next |
| --- | --- | --- |
| [`GetXMLDocument()`](#api-getxmldocument) | Stejný název s rozšířeným chováním | Nezávislý DOM MSXML 6 ze snímku XML. |
| [`GetXML()`](#api-getxml) | Stejný název s rozšířeným chováním | Zdrojový text s upraveným kódováním v deklaraci. ([`GetSourceText`](#api-getsourcetext)) |
| [`SetXMLDocument(doc)`](#api-setxmldocument) | Stejný název s rozšířeným chováním | Ověří DOM a použije XML. Název operace Zpět je volitelný. |
| [`SetXML(xml)`](#api-setxml) | Stejný název s rozšířeným chováním | Ověří a použije řetězec XML. Název operace Zpět je volitelný. ([`ApplySourceText`](#api-applysourcetext)) |
| [`SaveDocument()`](#api-savedocument) | Obal pro kompatibilitu | Uloží aktuální knihu pomocí sdíleného mechanismu. ([`SaveCurrentDocument`](#api-savecurrentdocument)) |
| [`SaveDocumentAs(path)`](#api-savedocumentas) | Stejný název s rozšířeným chováním | Uloží knihu na novou cestu. Přepsání vyžaduje výslovný souhlas. ([`SaveCurrentDocumentAs`](#api-savecurrentdocumentas)) |
| [`SaveDocumentCopy(path)`](#api-savedocumentcopy) | Existující metoda FBE Next | Zapíše nezávislou kopii, ve výchozím stavu bez přepsání. |
| [`OpenDocument(path)`](#api-opendocument) | Samostatná implementace | Otevře knihu z řídicího skriptu `.batch.js` a zohlední neuložené změny. |
| [`NewDocument()`](#api-newdocument) | Samostatná implementace | Vytvoří čistý dokument bez cesty z řídicího skriptu `.batch.js`. |
| [`ValidateDocument()`](#api-validatedocument) | Obal pro kompatibilitu | Vrátí logický výsledek kontroly aktuální knihy. ([`ValidateCurrentDocument`](#api-validatecurrentdocument)) |
| [`ValidateXMLDocument(doc)`](#api-validatexmldocument) | Samostatná implementace | Ověří předaný DOM validátorem FB2. |
| [`ValidateXML(xml)`](#api-validatexml) | Samostatná implementace | Ověří předaný řetězec validátorem FB2. |
| [`IsDocumentModified()`](#api-isdocumentmodified) | Existující metoda FBE Next | Oznamuje neuložené změny. |
| [`GetDocumentEncoding()`](#api-getdocumentencoding) | Samostatná implementace | Kódování pro uložení nebo deklarace v režimu zdrojového kódu. |
| [`SetDocumentEncoding(encoding)`](#api-setdocumentencoding) | Samostatná implementace | Ověří a nastaví kódování. |
| [`SelectFolder()`](#api-selectfolder) | Ano | Vybere existující složku. |
| [`SelectFile()`](#api-selectfile) | Ano | Vybere jeden existující soubor. |
| [`SelectSaveFile()`](#api-selectsavefile) | Ano | Vybere cestu pro uložení a vyžádá potvrzení přepsání. |
| [`CloseDocument()`](#api-closedocument) | Ano | Otevře prázdnou knihu bez názvu a pokračuje ve skriptu. |

Přidejte `"executionMode":"classic-286"` do Script Card řídicího `.js`. Klasické příkazy úprav a uložení končí bez návratové hodnoty nebo vyvolají výjimku. Ověření vrací `true` nebo vyvolá výjimku. Dialogy s pozičními argumenty vrátí cestu nebo prázdný řetězec. Řetězec s objektem JSON v `SelectFolder` a `SelectSaveFile` používá kontrakt Next.

[Kontrakty a příklad v ruštině](#fbe-286-compatibility) · [Kontrakty a příklad v angličtině](#en-fbe-286-compatibility)

## Přehled metod

<a id="cs-cz-legacy-category:verze-api-a-prostředí-skriptu"></a>

- [`GetScriptingApiVersion`](#api-getscriptingapiversion) — Vrátí verzi API skriptování jako řetězec, v současné době `"1.6.0"`.
- [`HasScriptingMethod`](#api-hasscriptingmethod) — Přijímá název veřejné metody jako řetězec. Vrací `true`, pokud editor metodu podporuje, jinak `false`.
- [`GetScriptingCapabilities`](#api-getscriptingcapabilities) — Vrátí objekt JSON s poli `schemaVersion`, `apiVersion` a příznaky podporovaných funkcí.
- [`GetCurrentScriptPath`](#api-getcurrentscriptpath) — Vrátí absolutní cestu aktivního skripty nebo prázdný řetězec mimo kontext skripty.
- [`GetCurrentScriptDirectory`](#api-getcurrentscriptdirectory) — Vrátí adresář spuštěného skriptu s koncovým oddělovačem nebo prázdný řetězec mimo kontext spuštění.
- [`GetCurrentScriptName`](#api-getcurrentscriptname) — Vrátí aktivní název zobrazení scénáře nebo prázdný řetězec mimo kontext scénáře.
- [`GetCurrentScriptId`](#api-getcurrentscriptid) — Vrátí registrovaný skript UID nebo prázdný řetězec pro neregistrovaný skript nebo chybějící kontext.
- [`GetScriptsRootDirectory`](#api-getscriptsrootdirectory) — Vrátí absolutní kořen, pod kterým editor objevuje skripty.
- [`GetInterfaceLanguage`](#api-getinterfacelanguage) — Vrátí kód jazyka uživatelského rozhraní, například `cs-CZ`.
- [`GetCurrentViewMode`](#api-getcurrentviewmode) — Vrátí `design`, `description` nebo `source`. Bez otevřené knihy vrátí prázdný řetězec `""`. Otevření knihy ověřte metodou `IsDocumentOpen()`.
- [`IsDocumentModified`](#api-isdocumentmodified) — Vrátí, zda otevřený dokument nemá uložené změny.

Viz také · [`SaveDocument()`](#api-savedocument), [`GetDocumentInfo()`](#api-getdocumentinfo).


<a id="cs-cz-legacy-category:cesty-dokumentu-a-prostředí"></a>

- [`GetDocumentFilePath`](#api-getdocumentfilepath) — Vrací normalizovanou současnou cestu dokumentu. Neschované dokumenty nebo cesta, kterou nelze normalizovat, vytvářejí prázdný řetězec.
- [`GetDocumentFileName`](#api-getdocumentfilename) — Vrátí název souboru aktuálního dokumentu nebo prázdný řetězec před prvním ukládáním.
- [`GetDocumentDirectory`](#api-getdocumentdirectory) — Vrátí adresář knihy bez koncového oddělovače s výjimkou kořenového adresáře jednotky. Pokud cesta není k dispozici, vrátí prázdný řetězec.
- [`GetStylePath`](#api-getstylepath) — Vrací absolutní cestu do adresáře editorských stylů.
- [`GetProgramVersion`](#api-getprogramversion) — Vrátí verzi aplikace jako řetězec. Verzi API vrací `GetScriptingApiVersion()`.
- [`GetUUID`](#api-getuuid) — Vygeneruje UUID a vrátí jej jako řetězec velkých písmen bez složených závorek.
- [`GetNBSP`](#api-getnbsp) — Vrací nezalomitelnou mezeru U+00A0 bez ohledu na způsob zobrazení.
- [`IsFastMode`](#api-isfastmode) — Vrátí, zda je editor v rychlém režimu.
- [`GetViewWidth`](#api-getviewwidth) — Vrátí šířku zobrazení v pikselech.
- [`GetViewHeight`](#api-getviewheight) — Vrátí výšku zobrazení v pikselech.

<a id="cs-cz-legacy-category:úpravy-dom-vrácení-změn-a-zdrojové-xml"></a>

- [`BeginUndoUnit`](#api-beginundounit) — Otevře pojmenovanou skupinu v historii vracení změn vizuálního DOM zadaného dokumentu MSHTML. Skupina nezahrnuje změny v editoru Scintilla v zobrazení kódu.
- [`EndUndoUnit`](#api-endundounit) — Uzavře skupinu v historii vizuálního DOM téhož dokumentu MSHTML. Obvykle se volá v bloku `finally`. Historii editoru Scintilla neovlivní.
- [`inflateBlock`](#api-inflateblock) — Přečtěte nebo nastavíte Booleanskou indexovanou vlastnost pro element odstavce. Například přidělit `window.external.inflateBlock(element) = true` v Microsoft JScript.
- [`InflateParagraphs`](#api-inflateparagraphs) — Zviditelní prázdné odstavce v zadaném prvku MSHTML.
- [`SetStyleEx`](#api-setstyleex) — Přejít dokument MSHTML, cílový element a název stylu, abyste použili editorův rozšířený styl. Neexistuje žádná vrácená hodnota.
- [`BeginDocumentUpdate`](#api-begindocumentupdate) — Přejít označení Undo a JSON `{}` nebo `{"suspendRedraw":true}`. Vrátí token pro úpravy skupin. V případě výjimky se tyto změny neodrážejí.
- [`EndDocumentUpdate`](#api-enddocumentupdate) — Předávejte token, který vrátil `BeginDocumentUpdate`. Zavře nejvnitřnější skupinu a vrátí `true` na úspěch.
- [`GetSourceText`](#api-getsourcetext) — Vrátí kompletní XML FB2/FBD jako řetězec.

Viz také · [`GetXML()`](#api-getxml), [`GetXMLDocument()`](#api-getxmldocument), [`ApplySourceText()`](#api-applysourcetext), [`SerializeCurrentDocument()`](#api-serializecurrentdocument).

- [`ValidateSourceText`](#api-validatesourcetext) — Přejít kandidát XML jako řetězec. Vrátí, zda XML projde validací, s podrobnostmi dostupnými prostřednictvím `GetLastSourceDiagnostic()`.

Viz také · [`ValidateXML()`](#api-validatexml), [`ValidateCurrentDocument()`](#api-validatecurrentdocument), [`SetXML()`](#api-setxml).

- [`GetLastSourceDiagnostic`](#api-getlastsourcediagnostic) — Vrátí diagnostiku poslední operace XML jako JSON s poli `valid`, `message`, `line` a `column`.
- [`ApplySourceText`](#api-applysourcetext) — Použije text XML v knize a pojmenuje akci pro vrácení změn. Nejprve uzavřete skupiny otevřené metodou `BeginDocumentUpdate`.

Viz také · [`SetXML()`](#api-setxml), [`SetXMLDocument()`](#api-setxmldocument), [`GetSourceText()`](#api-getsourcetext), [`ValidateSourceText()`](#api-validatesourcetext).

- [`ValidateCurrentDocument`](#api-validatecurrentdocument) — Přepínáme řetězec možností JSON, obvykle `{}`. Vrací JSON s `status`, `valid`, `diagnosticsComplete`, `errors` a `warnings` bez změny knihy.

Viz také · [`ValidateDocument()`](#api-validatedocument), [`ValidateXML()`](#api-validatexml), [`ValidateXMLDocument()`](#api-validatexmldocument).


<a id="cs-cz-legacy-category:ukládání-a-serializace"></a>

„Uložit“ a „Uložit jako“ po úspěchu aktualizují cestu nebo bod uložení a odmítnou nepoužité změny zdrojového kódu. Kopie a serializace čtou aktuální zdroj bez změny knihy, historie, výběru a kódování. Je nutný otevřený dokument a aktivní skript. Před voláním uzavřete otevřené skupiny pro vrácení změn.

- [`SaveCurrentDocument`](#api-savecurrentdocument) — Po uložení knihy, která již má název souboru, vrací `true`. U nové knihy použijte „Uložit jako“. Změna souboru mimo editor vyvolá `document-modified-externally`. Položky ZIP lze aktualizovat. Zápis zpět do RAR není podporován.

Viz také · [`SaveDocument()`](#api-savedocument), [`SaveCurrentDocumentAs()`](#api-savecurrentdocumentas), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveCurrentDocumentAs`](#api-savecurrentdocumentas) — Přijímá absolutní cestu `.fb2` nebo `.fbd` a logickou hodnotu `overwrite`. Vrací `true` po zápisu a aktualizaci aktuální cesty. Při `overwrite:false` se existující soubor nezmění.

Viz také · [`SaveDocumentAs()`](#api-savedocumentas), [`SaveCurrentDocument()`](#api-savecurrentdocument), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveDocumentCopy`](#api-savedocumentcopy) — Přijímá absolutní cestu `.fb2` nebo `.fbd` a logickou hodnotu `overwrite`. Po zapsání samostatné kopie vrací `true`. Cílem nemůže být aktuální soubor, jeho alias ani archivní kontejner.

Viz také · [`SaveDocument()`](#api-savedocument), [`SaveDocumentAs()`](#api-savedocumentas), [`SaveSerializedDocumentCopy()`](#api-saveserializeddocumentcopy).

- [`SerializeCurrentDocument`](#api-serializecurrentdocument) — Vrací úplné XML FB2/FBD jako řetězec JScript v UTF-16. Neplatný zdrojový XML nebo překročení limitu velikosti vyvolá chybu COM.

Viz také · [`GetXML()`](#api-getxml), [`GetSourceText()`](#api-getsourcetext), [`SaveSerializedDocumentCopy()`](#api-saveserializeddocumentcopy).

- [`SaveSerializedDocumentCopy`](#api-saveserializeddocumentcopy) — Přijímá absolutní cílovou cestu a řetězec s objektem JSON. `format` a `encoding` určují formát a kódování. Logický parametr `overwrite` povoluje nahrazení souboru. Výchozí hodnoty jsou `current`, `current` a `false`. Formát musí odpovídat příponě. Po zápisu vrací `true`. `format`: `current`, `fb2`, `fbd`. `encoding`: `current`, `utf-8`.

<a id="cs-cz-legacy-category:výběr-a-záložky"></a>

- [`CreateSelectionBookmark`](#api-createselectionbookmark) — Vrátí neprůhledný token pro aktuální výběr. Token patří k této výzvě.
- [`RestoreSelectionBookmark`](#api-restoreselectionbookmark) — Dejte mi to znamení. Vrací `true` při obnovení, nebo `false`, pokud výběr již nelze obnovit.
- [`ReleaseSelectionBookmark`](#api-releaseselectionbookmark) — Dejte mi to znamení. Vrací `true` při propuštění nebo `false` za neznámý nebo již propuštěný token.
- [`GetSelectionText`](#api-getselectiontext) — Vrátí vybraný prostý text nebo prázdný řetězec, když není vybrán žádný text.
- [`GetSelectionHtml`](#api-getselectionhtml) — Vrátí výběr ve formátu HTML. V zobrazení zdrojového kódu převádí speciální znaky textu na entity HTML.
- [`GetSelectionInfo`](#api-getselectioninfo) — Vrátí JSON s `schemaVersion`, `view`, `type`, `textLength` a `controlCount`.

<a id="cs-cz-legacy-category:dialogová-okna-a-vstup-uživatele"></a>

Souborové dialogy přijímají volby jako řetězec JSON. Podle dialogu: `title`, `initialDirectory`, `initialFileName`, `defaultExtension`, `multiSelect` a až 32 filtrů s `name` a `pattern`. Stavy: `ok`, `cancelled`, `error` (s `code`, `hresult` a `message`). Dialogy pouze vybírají cesty.

- [`MsgBox`](#api-msgbox) — Přepněte řetězec zpráv, abyste zobrazili klasickou schránku zpráv. Neexistuje žádná vrácená hodnota.
- [`AskYesNo`](#api-askyesno) — Dejte mi řádek otázek. Vrátí `true` pouze v případě, že uživatel zvolí Ano.
- [`InputBox`](#api-inputbox) — Provozní řetězec, název a počáteční hodnota. Vrátí zadaný text nebo prázdný řetězec při zrušení. Zkontrolujte `GetModalResult()`, abyste rozlišovali prázdný vstup od zrušení.
- [`GetModalResult`](#api-getmodalresult) — Vrací číselný výsledek klasického vstupního dialogu: zpravidla `6` při potvrzení a `2` při zrušení.
- [`SelectOpenFile`](#api-selectopenfile) — Přijímá volby jako řetězec JSON. Vrací `path` pro jeden existující soubor nebo `paths` s `multiSelect:true`.
- [`SelectSaveFile`](#api-selectsavefile) — Přijímá volby jako řetězec JSON a vrací cílovou cestu `path`. Windows žádá potvrzení při nahrazení existujícího souboru. Dialog nezapisuje data a nepodporuje vícenásobný výběr.
- [`SelectFolder`](#api-selectfolder) — Přijímá volby jako řetězec JSON bez filtrů souborů. Vrací `path` nebo `paths` existujících složek.
- [`SelectFile`](#api-selectfile) — Vybere jeden existující soubor.
- [`SelectFiles`](#api-selectfiles) — Vybere více souborů. `new VBArray(value).toArray()`.
- [`InputBoxEx`](#api-inputboxex) — Přepisovač jsonova řetězce obsahující volitelné řetězné pole `title`, `prompt` a `value`. Vrátí JSON s `accepted` a `value` při normálním dokončení nebo objektem chyby. Modální výsledek se nezměnil.
- [`ShowMessage`](#api-showmessage) — Poselství, název, rozložení tlačítka a symbolové řetězy. Vrátí JSON s `status` a vybraným `button`.
- [`SelectFromList`](#api-selectfromlist) — Přepínat objektový řetězec opcí JSON s položkami a jejich ID. Vrátí výsledek JSON s `selectedId` na úspěch.
- [`SelectMultipleFromList`](#api-selectmultiplefromlist) — Přepínat objektový řetězec opcí JSON s položkami a jejich ID. Vrátí výsledek JSON s případně prázdnou řádkou `selectedIds` na úspěch.
- [`ChooseColor`](#api-choosecolor) — Otevře výběr barvy se zadanou počáteční hodnotou. Vrátí JSON s barvou `#RRGGBB` nebo stavem zrušení či chyby.

<a id="cs-cz-legacy-category:schránka"></a>

- [`GetClipboardText`](#api-getclipboardtext) — Vrátí Unicode prostý text nebo prázdný řetězec, pokud není k dispozici žádný formát prostého textu.
- [`SetClipboardText`](#api-setclipboardtext) — Přidejte text Unicode k zveřejnění. Vrátí `true` na úspěch a vyvolává chybu COM na selhání.
- [`GetClipboardHtml`](#api-getclipboardhtml) — Vrátí zneškodněný HTML fragment jako řetězec, nebo prázdný řetězec, když není k dispozici žádný použitelný HTML.
- [`SetClipboardHtml`](#api-setclipboardhtml) — Vyčistí fragment HTML a uloží ho do schránky spolu s prostým textem. Při úspěchu vrátí `true`.

<a id="cs-cz-legacy-category:metadata-knihy-a-žánry"></a>

- [`GenrePopup`](#api-genrepopup) — Předávejte MSHTML a souřadnice obrazovky v pikselech. Vrátí vybraný žánr ID, nebo `null` při zrušení.
- [`GetExtendedStyle`](#api-getextendedstyle) — Předávejte identifikaci prvku jako řetězec. Vrací, zda je jeho rozšířený styl povolen.
- [`DescShowElement`](#api-descshowelement) — Přepíná viditelnost prvku popisu podle zadaného ID.
- [`DescShowMenu`](#api-descshowmenu) — Přepněte element tlačítka menu a souřadnice obrazovky v pikselech. Vrátí vybranou identifikaci prvku nebo prázdný výsledek.

<a id="cs-cz-legacy-category:stavový-řádek-průběh-a-zrušení"></a>

- [`SetStatusBarText`](#api-setstatusbartext) — Přepněte řetězec na nastavení klasické zprávy o stavu. Neexistuje žádná vrácená hodnota.
- [`BeginProgress`](#api-beginprogress) — Otevře okno průběhu se zadaným názvem a maximem. Vrátí token.
- [`SetProgress`](#api-setprogress) — Přepínám progress token, číselnou hodnotu a řetězec zpráv. Vrátí `true` na úspěch.
- [`IsProgressCancelled`](#api-isprogresscancelled) — Podle tokenu průběhu zjistí, zda uživatel operaci zrušil.
- [`EndProgress`](#api-endprogress) — Zavře okno průběhu pomocí tokenu a vrátí `true`.
- [`PushStatusBarText`](#api-pushstatusbartext) — Přepněte řetězec, aby se ukázal na stavové zásobce aktivního skripta. Vrátí mi to za to, že jsem ho rozbil.
- [`PopStatusBarText`](#api-popstatusbartext) — Dejte mi token na horní vstup. Vrátí `true`; neplatný nebo mimo řádový token vyvolává chybu COM.
- [`ClearStatusBarText`](#api-clearstatusbartext) — Vyprázdní zásobník zpráv stavového řádku aktuálního skriptu a vrátí `true`.

<a id="cs-cz-legacy-category:přílohy-textové-soubory-a-cesty"></a>

Textové soubory podporují `utf-8`, `utf-8-bom`, `utf-16le` a `windows-1251`. Limit je 8 MiB. Relativní cesty vycházejí z pracovního adresáře editoru. Pro adresář skriptu použijte `GetCurrentScriptDirectory()`.

- [`GetBinarySize`](#api-getbinarysize) — Předávejte data Base64 jako řetězec. Vrátí rozšifrovanou velikost v bajtů.
- [`SaveBinary`](#api-savebinary) — Přejdi cíl, data Base64 a možnost Boolean prompt. Vrátí `true` po úplném zápisu nebo `false` při zrušení nebo selhání.
- [`GetImageDimsByPath`](#api-getimagedimsbypath) — Přepínám cestu obrazu. Vrátí rozměrový řetězec, jako je `640x480`, nebo prázdný řetězec na chybu.
- [`GetImageDimsByData`](#api-getimagedimsbydata) — Předávejte údaje o obraze přijaté metodou COM. Vrátí rozměry jako `640x480` nebo prázdný řetězec na chybu.
- [`GetBinaryInfo`](#api-getbinaryinfo) — Vrátí vlastnosti přílohy ve formátu JSON. Pole `size` udává velikost v bajtech.
- [`GenerateUniqueBinaryId`](#api-generateuniquebinaryid) — Normalizuje požadovaný název a vrátí volné ID přílohy. Při konfliktu přidá příponu.
- [`AddBinaryFromFile`](#api-addbinaryfromfile) — Přidá přílohu ze souboru s požadovaným ID a volitelným typem MIME. Vrátí přidělené ID.
- [`ReplaceBinaryFromFile`](#api-replacebinaryfromfile) — Nahradí obsah přílohy se zadaným ID. Typ MIME je volitelný. Při úspěchu vrátí `true`.
- [`RemoveBinary`](#api-removebinary) — Odstraní přílohu se zadaným ID. Výchozí hodnota `removeReferences` je `false`. Neznámé ID nebo odkazy, které nelze bezpečně odstranit, způsobí chybu COM.
- [`SaveAllBinaries`](#api-saveallbinaries) — Přejít výstupní adresář a volitelně politiku přepisování. Vrátí JSON s počtem `saved`, `skipped`, `errors` a výsledky na objekt.
- [`ReadTextFile`](#api-readtextfile) — Přepínám cestu souboru a případně kódování. Vrací zprávu. V případě vynechání se používá detekce BOM a soubory bez BOM se čtou jako UTF-8.
- [`WriteTextFile`](#api-writetextfile) — Přepínám cestu, text a volitelné kódování. Nahradí existující soubor a vrátí `true` na úspěch. Předchozí adresář musí existovat.
- [`WriteTextFileEx`](#api-writetextfileex) — Přijímá cestu, text, logickou hodnotu `overwrite` a volitelně kódování. Po zápisu vrací `true`. Při `overwrite:false` existující nebo souběžně vytvořený soubor vyvolá chybu COM.
- [`FileExists`](#api-fileexists) — Přejdi po cestě. Vrací, zda se jedná o přístupný existující soubor.
- [`DirectoryExists`](#api-directoryexists) — Přejdi po cestě. Vrátí, zda se jedná o přístupný stávající adresář.
- [`CreateDirectory`](#api-createdirectory) — Přejdi požadovanou cestu adresáře. Vytváří chybějící adresáře a vrací `true`, pokud adresář existuje nebo je úspěšně vytvořen.
- [`CombinePath`](#api-combinepath) — Přidejte adresář a název souboru nebo relativní cestu. Vrátí výsledný řetěz cesty.
- [`GetFileName`](#api-getfilename) — Vrátí poslední součást zadané cesty.
- [`GetDirectoryName`](#api-getdirectoryname) — Přepínám řetězec. Vrátí část adresáře, nebo prázdný řetězec, pokud žádný.
- [`GetExtension`](#api-getextension) — Přepínám řetězec. Vrátí rozšíření včetně jeho bodky, nebo prázdný řetězec, pokud není.
- [`GetTempDirectory`](#api-gettempdirectory) — Vrátí dočasný adresář Windows s odděleným oddělením.
- [`GetTempFileName`](#api-gettempfilename) — Vybírajte předpisu a prodloužení. Vrátí absolutní název nově vytvořeného jedinečného souboru. Psaní je zodpovědné za jeho odstranění.

<a id="cs-cz-legacy-category:nastavení-skriptu"></a>

- [`GetScriptSetting`](#api-getscriptsetting) — Vrátí nastavení uložené pod textovým klíčem nebo zadanou výchozí hodnotu.
- [`SetScriptSetting`](#api-setscriptsetting) — Přepínám stringový klíč a podporovanou hodnotu. Vrátí `true` po atomovém napisu nebo `false` při selhání přístupu nebo omezení velikosti.
- [`RemoveScriptSetting`](#api-removescriptsetting) — Dejte mi klíč. Vrátí booleanské označení úspěchu; klíč může být již chybějící.
- [`ClearScriptSettings`](#api-clearscriptsettings) — Odstraňuje nastavení, které patří k tomuto písmu a vrací booleanské označení úspěchu.

<a id="cs-cz-legacy-category:diagnostika-protokolování-a-lokalizace"></a>

- [`IsDiagnosticTraceEnabled`](#api-isdiagnostictraceenabled) — Vráti Booleův stav diagnostického sledování.
- [`TraceScript`](#api-tracescript) — Dejte mi diagnostický kód a zprávu. Píše na sledování, když je to umožněno. Neexistuje žádná vrácená hodnota.
- [`GetLocalizedString`](#api-getlocalizedstring) — Dejte mi klíč. Vrátí odpovídající lokalizovaný řetězec.
- [`LogMessage`](#api-logmessage) — Zapíše zprávu na zadané úrovni. Vrátí `false`, pokud je protokolování vypnuté nebo byl dosažen limit.
- [`GetLastScriptingError`](#api-getlastscriptingerror) — Vrátí JSON s `schemaVersion` a `hasError`, plus `method`, `hresult`, `code` a `message`, když byla zaznamenána chyba. Obvyklé výsledky `false` ji nezakládají.
- [`ClearLastScriptingError`](#api-clearlastscriptingerror) — Zbavte se poslední chyby API aktuálního scénáře a vrátíte `true`.

<a id="cs-cz-legacy-category:api-160--automatizace-dokumentů"></a>

- [`OpenDocument`](#api-opendocument) — Synchronně otevře knihu FB2 nebo FBD.

Viz také · [`NewDocument()`](#api-newdocument), [`CloseCurrentDocument()`](#api-closecurrentdocument), [`RunDocumentScript()`](#api-rundocumentscript), [`RunDocumentScriptEx()`](#api-rundocumentscriptex).

- [`CloseCurrentDocument`](#api-closecurrentdocument) — Zavře aktuální knihu.
- [`CloseDocument`](#api-closedocument) — Otevře prázdnou knihu bez názvu a pokračuje ve skriptu.
- [`NewDocument`](#api-newdocument) — Vytvoří prázdnou knihu z výchozí šablony FB2.

Viz také · [`OpenDocument()`](#api-opendocument), [`CloseCurrentDocument()`](#api-closecurrentdocument), [`ExitApplication()`](#api-exitapplication).

- [`IsDocumentOpen`](#api-isdocumentopen) — Zjistí, zda je otevřená kniha.
- [`ExitApplication`](#api-exitapplication) — Naplánuje řádné ukončení editoru.
- [`GetXML`](#api-getxml) — Vrátí úplný aktuální XML.

Viz také · [`GetXMLDocument()`](#api-getxmldocument), [`GetSourceText()`](#api-getsourcetext), [`SerializeCurrentDocument()`](#api-serializecurrentdocument), [`SetXML()`](#api-setxml).

- [`GetXMLDocument`](#api-getxmldocument) — Vrátí nezávislý XML DOM MSXML 6.

Viz také · [`GetXML()`](#api-getxml), [`SetXMLDocument()`](#api-setxmldocument), [`ValidateXMLDocument()`](#api-validatexmldocument), [`GetSourceText()`](#api-getsourcetext).

- [`SetXML`](#api-setxml) — Použije řetězec XML na aktuální knihu.

Viz také · [`SetXMLDocument()`](#api-setxmldocument), [`ApplySourceText()`](#api-applysourcetext), [`ValidateXML()`](#api-validatexml), [`GetXML()`](#api-getxml).

- [`SetXMLDocument`](#api-setxmldocument) — Použije XML DOM na aktuální knihu.

Viz také · [`GetXMLDocument()`](#api-getxmldocument), [`SetXML()`](#api-setxml), [`ApplySourceText()`](#api-applysourcetext), [`ValidateXMLDocument()`](#api-validatexmldocument).

- [`ValidateXML`](#api-validatexml) — Ověří řetězec XML podle pravidel FB2.

Viz také · [`ValidateXMLDocument()`](#api-validatexmldocument), [`ValidateDocument()`](#api-validatedocument), [`ValidateSourceText()`](#api-validatesourcetext), [`SetXML()`](#api-setxml).

- [`ValidateXMLDocument`](#api-validatexmldocument) — Ověří XML DOM podle pravidel FB2.

Viz také · [`ValidateXML()`](#api-validatexml), [`ValidateDocument()`](#api-validatedocument), [`GetXMLDocument()`](#api-getxmldocument), [`SetXMLDocument()`](#api-setxmldocument).

- [`ValidateDocument`](#api-validatedocument) — Ověří aktuální knihu.

Viz také · [`ValidateCurrentDocument()`](#api-validatecurrentdocument), [`ValidateXML()`](#api-validatexml), [`ValidateXMLDocument()`](#api-validatexmldocument), [`GetLastSourceDiagnostic()`](#api-getlastsourcediagnostic).

- [`SaveDocument`](#api-savedocument) — Uloží aktuální knihu.

Viz také · [`SaveCurrentDocument()`](#api-savecurrentdocument), [`SaveDocumentAs()`](#api-savedocumentas), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveDocumentAs`](#api-savedocumentas) — Uloží knihu do nové cesty.

Viz také · [`SaveCurrentDocumentAs()`](#api-savecurrentdocumentas), [`SaveDocument()`](#api-savedocument), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`GetDocumentEncoding`](#api-getdocumentencoding) — Vrátí kódování pro uložení.

Viz také · [`SetDocumentEncoding()`](#api-setdocumentencoding), [`GetXML()`](#api-getxml).

- [`SetDocumentEncoding`](#api-setdocumentencoding) — Nastaví kódování pro uložení.

Viz také · [`GetDocumentEncoding()`](#api-getdocumentencoding), [`SetXML()`](#api-setxml).

- [`RunDocumentScript`](#api-rundocumentscript) — Spustí běžný skript pro aktuální knihu.
- [`ListFiles`](#api-listfiles) — Vypíše soubory.
- [`ListDirectories`](#api-listdirectories) — Vypíše složky.
- [`CopyFile`](#api-copyfile) — Zkopíruje soubor.
- [`MoveFile`](#api-movefile) — Přesune nebo přejmenuje soubor.
- [`GetFileInfo`](#api-getfileinfo) — Načte údaje o souboru.
- [`GetFileHash`](#api-getfilehash) — Vypočítá kontrolní součet obsahu souboru.
- [`AreSameFile`](#api-aresamefile) — Ověří, zda dvě cesty odkazují na tentýž fyzický soubor.
- [`AreSameDirectory`](#api-aresamedirectory) — Ověří, zda dvě cesty odkazují na tutéž fyzickou složku.
- [`ListScripts`](#api-listscripts) — Vypíše registrované skripty a jejich kompatibilitu s dávkovým zpracováním.
- [`GetScriptInfo`](#api-getscriptinfo) — Načte údaje o skriptu a jeho ověřenou revizi pro dávkové zpracování.
- [`SetCurrentViewMode`](#api-setcurrentviewmode) — Přepne zobrazení editoru.
- [`GetDocumentInfo`](#api-getdocumentinfo) — Načte stav aktuální knihy.
- [`GetDocumentLocation`](#api-getdocumentlocation) — Načte umístění aktuální knihy.
- [`CanUndo`](#api-canundo) — Ověří, zda lze akci vrátit zpět.
- [`CanRedo`](#api-canredo) — Ověří, zda lze vrácenou akci zopakovat.
- [`Undo`](#api-undo) — Vrátí akci v editoru zpět.
- [`Redo`](#api-redo) — Zopakuje vrácenou akci v editoru.
- [`RunDocumentScriptEx`](#api-rundocumentscriptex) — Spustí skript dokumentu s argumenty a ověří podmínky spuštění bez dialogů. S volbou `collectMessages:true` se texty z `MsgBox` vrátí v poli `messages`. Ostatní dialogy zůstávají dostupné. Tuto volbu nelze kombinovat s `interactive:false`.
- [`IsBatchMode`](#api-isbatchmode) — Ověří, zda skript běží v kontextu dávkového zpracování.
- [`GetScriptArguments`](#api-getscriptarguments) — Načte argumenty aktuálního spuštění.
- [`SetScriptResult`](#api-setscriptresult) — Vrátí výsledek volajícímu skriptu.
- [`GetDocumentStatistics`](#api-getdocumentstatistics) — Spočítá slova, znaky, odstavce, kapitoly, oddíly, obrázky, poznámky, komentáře, odkazy a přílohy.
- [`GetBookMetadata`](#api-getbookmetadata) — Načte metadata knihy včetně vnořených edic a anotace ve formátu XML.
- [`InspectDocumentFile`](#api-inspectdocumentfile) — Analyzuje soubor FB2 nebo FBD bez otevření v editoru.
- [`GetDocumentOutline`](#api-getdocumentoutline) — Vypíše oddíly v pořadí, v jakém jsou v dokumentu.
- [`GetDocumentLinks`](#api-getdocumentlinks) — Vypíše odkazy a odkazy na obrázky.
- [`FindBrokenLinks`](#api-findbrokenlinks) — Najde neplatné odkazy.
- [`FindDuplicateIds`](#api-findduplicateids) — Najde duplicitní identifikátory.
- [`FindUnreferencedBinaries`](#api-findunreferencedbinaries) — Najde přílohy bez interních odkazů.
- [`GetNotes`](#api-getnotes) — Vrátí poznámky a komentáře, počty odkazů a diagnostické údaje.
- [`ListBinaries`](#api-listbinaries) — Vypíše binární přílohy.
- [`GetBinaryReferences`](#api-getbinaryreferences) — Najde místa použití přílohy.
- [`GetBinaryHash`](#api-getbinaryhash) — Vypočítá hodnotu SHA-256 přílohy.
- [`FindDuplicateBinaries`](#api-findduplicatebinaries) — Seskupí přílohy se shodným binárním obsahem.
- [`GetCoverImage`](#api-getcoverimage) — Vypíše obrázky přiřazené jako obálky.
- [`FindText`](#api-findtext) — Vybere nejbližší výskyt hledaného výrazu.
- [`FindAllText`](#api-findalltext) — Vrátí text nalezených výskytů.
- [`ReplaceText`](#api-replacetext) — Nahradí nejbližší výskyt nebo nahrazení předem ověří.
- [`ReplaceAllText`](#api-replacealltext) — Nahradí výskyty v určeném rozsahu nebo ověří proveditelnost celé operace.
- [`CountMatches`](#api-countmatches) — Spočítá výskyty hledaného výrazu.
- [`GoToElement`](#api-gotoelement) — Přejde na prvek FB2 podle identifikátoru.
- [`GoToSourcePosition`](#api-gotosourceposition) — Přesune kurzor na dané místo v XML.
- [`SelectElement`](#api-selectelement) — Vybere text prvku DOM.
- [`SetBookMetadata`](#api-setbookmetadata) — Aktualizuje zadaná pole a zachová vnořené edice i anotaci ve formátu XML.
- [`RenameElementId`](#api-renameelementid) — Změní jedinečný identifikátor a aktualizuje interní odkazy.
- [`GenerateUniqueElementId`](#api-generateuniqueelementid) — Najde nepoužitý identifikátor XML.
- [`RenumberNotes`](#api-renumbernotes) — Přečísluje číselné značky poznámek nebo komentářů.
- [`GetImportFormats`](#api-getimportformats) — Vypíše dostupné formáty pro import.
- [`GetExportFormats`](#api-getexportformats) — Vypíše dostupné formáty pro export.
- [`ImportDocument`](#api-importdocument) — Importuje knihu do editoru.
- [`ExportDocument`](#api-exportdocument) — Exportuje kopii aktuálního stavu knihy.
- [`ConvertFile`](#api-convertfile) — Převede soubor bez otevření v editoru.
- [`NormalizeDocumentStructure`](#api-normalizedocumentstructure) — Najde nebo odstraní prázdné oddíly.
- [`MergeSections`](#api-mergesections) — Sloučí sousední oddíly se stejným nadřazeným prvkem. V zobrazení kódu předávejte pouze identifikátory oddílů jako řetězce. V zobrazení těla a popisu lze předat i prvky MSHTML s identifikátorem.
- [`RenameBinary`](#api-renamebinary) — Přejmenuje přílohu a aktualizuje odkazy na ni.
- [`SetCoverImage`](#api-setcoverimage) — Přiřadí obrázek jako obálku.
- [`RemoveCoverImage`](#api-removecoverimage) — Zruší přiřazení obrázků jako obálek.
- [`ShowForm`](#api-showform) — Zobrazí formulář a vrátí zadané hodnoty.
- [`ShowTable`](#api-showtable) — Zobrazí sestavu v tabulce s možností řazení.
- [`ShowTextReport`](#api-showtextreport) — Zobrazí textovou sestavu s vyhledáváním.
- [`ShowPreview`](#api-showpreview) — Porovná řádky, zobrazí statistiku změn a umožní sbalit nezměněné úseky.

<!-- scripting-api-bg-BG -->

<a id="reference-bg-bg"></a>

# Справочник за API на потребителските скриптове

API 1.6.0 е достъпен като `window.external` в Microsoft JScript/MSHTML. Има 185 публични имена: 25 от класическия FBE 2.7.9, 10 добавени в типизирания COM интерфейс на FBE Next и 150 в разширения диспечер.

Преди извикване на разширение проверете `HasScriptingMethod(name)`. Аргументите се предават по позиция. Запишете всеки пример с `function Run()` в отделен JS файл.

Обикновеният .js работи в MSHTML на отворената книга, а .batch.js се изпълнява в отделен контекст на JScript. И двата използват API на редактора чрез window.external.

<a id="bg-bg-batch-script-examples"></a>

## Примери за скриптове за пакетна обработка (.batch.js)

Тези примери съчетават методи на Scripting API за обработка на книги и файлове и създаване на отчети. Скриптът за пакетна обработка (.batch.js) може да изпълнява и обикновени потребителски скриптове. Копирайте пример, променете абсолютните пътища, запишете файла в UTF-8 в папката за потребителски скриптове и го стартирайте от меню „Скриптове“.

<a id="bg-bg-batch-example-library"></a>

### Проверка на библиотека

<!-- batch-example-code -->

<a id="bg-bg-batch-example-attachments"></a>

### Проверка на прикачени файлове

<!-- batch-example-code -->

<a id="bg-bg-batch-example-structure"></a>

### Проверка на структурата и бележките

<!-- batch-example-code -->

<a id="bg-bg-batch-example-replace"></a>

### Предварителен преглед на масова замяна

<!-- batch-example-code -->

<a id="bg-bg-batch-example-convert"></a>

### Конвертиране на папка

<!-- batch-example-code -->

<a id="bg-bg-batch-example-form"></a>

### Формуляр за параметри и отчет

<!-- batch-example-code -->

<a id="bg-bg-practical-api-examples"></a>

## Практически примери за използване на API

Обикновените скриптове работят с отворената книга, а пакетните скриптове обработват няколко книги. Пълните примери описват стартирането, очаквания резултат и ограниченията.

- Пакетна обработка на книги ([руски](#practical-api-batch-ui) · [английски](#en-practical-api-batch-ui))
- Формуляр за параметри ([руски](#practical-api-form) · [английски](#en-practical-api-form))
- Табличен отчет ([руски](#practical-api-table) · [английски](#en-practical-api-table))
- Предварителен преглед на промени ([руски](#practical-api-preview) · [английски](#en-practical-api-preview))
- Текстов отчет ([руски](#practical-api-text) · [английски](#en-practical-api-text))
- Потвърждение на промяна ([руски](#practical-api-confirm) · [английски](#en-practical-api-confirm))

<a id="bg-bg-fbe-286-compatibility"></a>

## Съвместимост с API на FBE 2.8.6

Еднаквите имена улесняват пренасянето на скриптове. Проверете аргументите, резултата и режима на редактора. Поведението на FBE 2.8.6 не е проверено пряко.

| Метод във FBE 2.8.6 | Категория | Реализация във FBE Next |
| --- | --- | --- |
| [`GetXMLDocument()`](#api-getxmldocument) | Същото име с допълнително поведение | Независим DOM на MSXML 6 от снимка на XML. |
| [`GetXML()`](#api-getxml) | Същото име с допълнително поведение | Изходен текст с коригирано кодиране в декларацията. ([`GetSourceText`](#api-getsourcetext)) |
| [`SetXMLDocument(doc)`](#api-setxmldocument) | Същото име с допълнително поведение | Проверява DOM и прилага XML с незадължително име на операцията за отмяна. |
| [`SetXML(xml)`](#api-setxml) | Същото име с допълнително поведение | Проверява и прилага XML низ с незадължително име на операцията за отмяна. ([`ApplySourceText`](#api-applysourcetext)) |
| [`SaveDocument()`](#api-savedocument) | Обвивка за съвместимост | Запазва текущата книга чрез общия механизъм. ([`SaveCurrentDocument`](#api-savecurrentdocument)) |
| [`SaveDocumentAs(path)`](#api-savedocumentas) | Същото име с допълнително поведение | Запазва по нов път. Презаписването изисква изрично разрешение. ([`SaveCurrentDocumentAs`](#api-savecurrentdocumentas)) |
| [`SaveDocumentCopy(path)`](#api-savedocumentcopy) | Съществуващ метод на FBE Next | Записва независимо копие, по подразбиране без презаписване. |
| [`OpenDocument(path)`](#api-opendocument) | Самостоятелна реализация | Отваря книга от управляващ `.batch.js` и обработва незаписаните промени. |
| [`NewDocument()`](#api-newdocument) | Самостоятелна реализация | Създава чист документ без път от управляващ `.batch.js`. |
| [`ValidateDocument()`](#api-validatedocument) | Обвивка за съвместимост | Връща булев резултат от проверката на текущата книга. ([`ValidateCurrentDocument`](#api-validatecurrentdocument)) |
| [`ValidateXMLDocument(doc)`](#api-validatexmldocument) | Самостоятелна реализация | Проверява подадения DOM с валидатора на FB2. |
| [`ValidateXML(xml)`](#api-validatexml) | Самостоятелна реализация | Проверява подадения низ с валидатора на FB2. |
| [`IsDocumentModified()`](#api-isdocumentmodified) | Съществуващ метод на FBE Next | Показва дали има незаписани промени. |
| [`GetDocumentEncoding()`](#api-getdocumentencoding) | Самостоятелна реализация | Кодиране при запис или декларация в режим „Код“. |
| [`SetDocumentEncoding(encoding)`](#api-setdocumentencoding) | Самостоятелна реализация | Проверява и задава кодирането. |
| [`SelectFolder()`](#api-selectfolder) | Да | Избира съществуваща папка. |
| [`SelectFile()`](#api-selectfile) | Да | Избира един съществуващ файл. |
| [`SelectSaveFile()`](#api-selectsavefile) | Да | Избира път за запис и изисква потвърждение при замяна. |
| [`CloseDocument()`](#api-closedocument) | Да | Отваря празна книга без заглавие и продължава скрипта. |

Добавете `"executionMode":"classic-286"` в Script Card на управляващия `.js`. Класическите команди за редактиране и запис завършват без стойност или извеждат изключение. Проверка връща `true` или извежда изключение. Позиционните диалози връщат път или празен низ. Низ с JSON обект в `SelectFolder` или `SelectSaveFile` използва договора на Next.

[Договори и пример на руски](#fbe-286-compatibility) · [Договори и пример на английски](#en-fbe-286-compatibility)

## Справочник на методите

<a id="bg-bg-legacy-category:версия-на-api-и-среда-на-скрипта"></a>

- [`GetScriptingApiVersion`](#api-getscriptingapiversion) — Връща версията на API за скриптиране като низ, понастоящем `"1.6.0"`.
- [`HasScriptingMethod`](#api-hasscriptingmethod) — Приема име на публичен метод като низ. Връща `true`, когато редакторът поддържа този метод, или `false`.
- [`GetScriptingCapabilities`](#api-getscriptingcapabilities) — Връща JSON обект с полета `schemaVersion`, `apiVersion` и флагове за поддържаните функции.
- [`GetCurrentScriptPath`](#api-getcurrentscriptpath) — Връща абсолютния път на активния сценарий или празна верига извън контекста на сценария.
- [`GetCurrentScriptDirectory`](#api-getcurrentscriptdirectory) — Връща папката на текущия скрипт с краен разделител или празен низ извън контекста на изпълнение.
- [`GetCurrentScriptName`](#api-getcurrentscriptname) — Връща името на дисплея на активния скрипт, или празна верига извън контекста на скрипта.
- [`GetCurrentScriptId`](#api-getcurrentscriptid) — Връща регистрирания скрипт UID, или празна верига за незарегистриран скрипт или отсъстващ контекст.
- [`GetScriptsRootDirectory`](#api-getscriptsrootdirectory) — Връща абсолютния корен, под който редакторът открива скрипти.
- [`GetInterfaceLanguage`](#api-getinterfacelanguage) — Връща кода на езика на интерфейса, например `bg-BG`.
- [`GetCurrentViewMode`](#api-getcurrentviewmode) — Връща `design`, `description` или `source`. Без отворена книга връща празния низ `""`. Проверете дали има отворена книга с `IsDocumentOpen()`.
- [`IsDocumentModified`](#api-isdocumentmodified) — Връща дали откритият документ има неспасени промени.

Вижте също · [`SaveDocument()`](#api-savedocument), [`GetDocumentInfo()`](#api-getdocumentinfo).


<a id="bg-bg-legacy-category:пътища-на-документа-и-среда"></a>

- [`GetDocumentFilePath`](#api-getdocumentfilepath) — Връща нормализирания текущ път на документа. Неспасени документи или път, който не може да бъде нормализиран, дават празна верига.
- [`GetDocumentFileName`](#api-getdocumentfilename) — Връща името на файла на текущия документ или празна верига преди първото записване.
- [`GetDocumentDirectory`](#api-getdocumentdirectory) — Връща папката на книгата без краен разделител, освен ако е главната папка на устройството. Ако пътят не е наличен, връща празен низ.
- [`GetStylePath`](#api-getstylepath) — Връща абсолютния път към каталога за редактиращи стилове.
- [`GetProgramVersion`](#api-getprogramversion) — Връща версията на приложението като низ. За версията на API използвайте `GetScriptingApiVersion()`.
- [`GetUUID`](#api-getuuid) — Генерира UUID и го връща като низ с главни букви без фигурни скоби.
- [`GetNBSP`](#api-getnbsp) — Връща непрекъсваемия интервал U+00A0 независимо от начина на показване.
- [`IsFastMode`](#api-isfastmode) — Връща дали редакторът е в бърз режим.
- [`GetViewWidth`](#api-getviewwidth) — Връща широчината на изображението в пиксели.
- [`GetViewHeight`](#api-getviewheight) — Връща височината на изглед в пиксели.

<a id="bg-bg-legacy-category:редактиране-на-dom-отмяна-и-изходен-xml"></a>

- [`BeginUndoUnit`](#api-beginundounit) — Отваря именувана група в историята за отмяна на визуалния DOM на посочения документ на MSHTML. Групата не обхваща промени в редактора Scintilla в изгледа „Код“.
- [`EndUndoUnit`](#api-endundounit) — Затваря групата в историята на визуалния DOM на същия документ на MSHTML. Обикновено се извиква в блок `finally`. Не засяга историята на Scintilla.
- [`inflateBlock`](#api-inflateblock) — Прочетете или зададете булевото индексирано свойство за елемент на параграф. Например, назначайте `window.external.inflateBlock(element) = true` в Microsoft JScript.
- [`InflateParagraphs`](#api-inflateparagraphs) — Прави празните абзаци в посочения елемент на MSHTML видими.
- [`SetStyleEx`](#api-setstyleex) — Прехвърлете документа MSHTML, целевия елемент и името на стила, за да приложите разширен стил на редактора. Няма връщаемост.
- [`BeginDocumentUpdate`](#api-begindocumentupdate) — Прехвърлете етикета Undo и JSON `{}` или `{"suspendRedraw":true}`. Връща знак за редактиране на групи. Това не отменя промените, ако се появи изключение.
- [`EndDocumentUpdate`](#api-enddocumentupdate) — Предавайте върната от `BeginDocumentUpdate` токен. Затваря най-вътрешната група и връща `true` на успех.
- [`GetSourceText`](#api-getsourcetext) — Връща цялостния XML FB2/FBD като редок.

Вижте също · [`GetXML()`](#api-getxml), [`GetXMLDocument()`](#api-getxmldocument), [`ApplySourceText()`](#api-applysourcetext), [`SerializeCurrentDocument()`](#api-serializecurrentdocument).

- [`ValidateSourceText`](#api-validatesourcetext) — Прехвърлете кандидата XML като низ. Връща дали XML преминава валидацията, с подробности, достъпни чрез `GetLastSourceDiagnostic()`.

Вижте също · [`ValidateXML()`](#api-validatexml), [`ValidateCurrentDocument()`](#api-validatecurrentdocument), [`SetXML()`](#api-setxml).

- [`GetLastSourceDiagnostic`](#api-getlastsourcediagnostic) — Връща диагностиката на последната операция с XML като JSON с полета `valid`, `message`, `line` и `column`.
- [`ApplySourceText`](#api-applysourcetext) — Прилага XML текста към книгата с име на действието за отмяна. Първо затворете групите, отворени с `BeginDocumentUpdate`.

Вижте също · [`SetXML()`](#api-setxml), [`SetXMLDocument()`](#api-setxmldocument), [`GetSourceText()`](#api-getsourcetext), [`ValidateSourceText()`](#api-validatesourcetext).

- [`ValidateCurrentDocument`](#api-validatecurrentdocument) — Прехвърляне на верига от опции JSON, обикновено `{}`. Връща JSON с `status`, `valid`, `diagnosticsComplete`, `errors` и `warnings`, без да се променя книгата.

Вижте също · [`ValidateDocument()`](#api-validatedocument), [`ValidateXML()`](#api-validatexml), [`ValidateXMLDocument()`](#api-validatexmldocument).


<a id="bg-bg-legacy-category:записване-и-сериализация"></a>

„Запиши“ и „Запиши като“ обновяват пътя или точката на запис след успех и отхвърлят неприложени промени на кода. Копията и сериализацията четат текущия код и пазят книгата, историята, маркирането и кодирането. Нужни са отворен документ и активен скрипт. Затворете групите за отмяна преди извикването.

- [`SaveCurrentDocument`](#api-savecurrentdocument) — Връща `true` след запис на книга, която вече има име на файл. За нова книга използвайте „Запиши като“. Външна промяна на файла води до `document-modified-externally`. Записи в ZIP могат да се обновяват. Обратен запис в RAR не се поддържа.

Вижте също · [`SaveDocument()`](#api-savedocument), [`SaveCurrentDocumentAs()`](#api-savecurrentdocumentas), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveCurrentDocumentAs`](#api-savecurrentdocumentas) — Приема абсолютен път до `.fb2` или `.fbd` и булев параметър `overwrite`. Връща `true` след запис и обновяване на текущия път. При `overwrite:false` съществуващият файл остава непроменен.

Вижте също · [`SaveDocumentAs()`](#api-savedocumentas), [`SaveCurrentDocument()`](#api-savecurrentdocument), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveDocumentCopy`](#api-savedocumentcopy) — Приема абсолютен път до `.fb2` или `.fbd` и булев параметър `overwrite`. Връща `true` след запис на независимо копие. Текущият файл, негов псевдоним или архивен контейнер не могат да бъдат цел.

Вижте също · [`SaveDocument()`](#api-savedocument), [`SaveDocumentAs()`](#api-savedocumentas), [`SaveSerializedDocumentCopy()`](#api-saveserializeddocumentcopy).

- [`SerializeCurrentDocument`](#api-serializecurrentdocument) — Връща пълния XML на FB2/FBD като низ на JScript в UTF-16. Невалиден изходен XML или превишен лимит за размера води до грешка COM.

Вижте също · [`GetXML()`](#api-getxml), [`GetSourceText()`](#api-getsourcetext), [`SaveSerializedDocumentCopy()`](#api-saveserializeddocumentcopy).

- [`SaveSerializedDocumentCopy`](#api-saveserializeddocumentcopy) — Приема абсолютен целеви път и низ с обект JSON. `format` и `encoding` задават формата и кодирането. Булевият `overwrite` позволява замяна. Стойностите по подразбиране са `current`, `current` и `false`. Форматът трябва да съответства на разширението. Връща `true` след записа. `format`: `current`, `fb2`, `fbd`. `encoding`: `current`, `utf-8`.

<a id="bg-bg-legacy-category:маркиране-и-отметки"></a>

- [`CreateSelectionBookmark`](#api-createselectionbookmark) — Връща непрозрачен знак за текущия избор. Токенът принадлежи на този скрипт.
- [`RestoreSelectionBookmark`](#api-restoreselectionbookmark) — Предай ми значката. Връща `true` при възстановяване, или `false`, ако избора вече не може да бъде възстановен.
- [`ReleaseSelectionBookmark`](#api-releaseselectionbookmark) — Предай ми значката. Връща `true` при освобождаване или `false` за неизвестен или вече освободен токен.
- [`GetSelectionText`](#api-getselectiontext) — Връща избран прост текст или празен жълт, когато не е избран текст.
- [`GetSelectionHtml`](#api-getselectionhtml) — Връща маркираното съдържание като HTML. В изгледа на изходния код специалните знаци в текста се заменят с HTML означения.
- [`GetSelectionInfo`](#api-getselectioninfo) — Връща JSON с `schemaVersion`, `view`, `type`, `textLength` и `controlCount`.

<a id="bg-bg-legacy-category:диалогови-прозорци-и-въвеждане-на-данни"></a>

Файловите прозорци очакват настройки като низ JSON. Според прозореца: `title`, `initialDirectory`, `initialFileName`, `defaultExtension`, `multiSelect` и до 32 филтъра с `name` и `pattern`. Състояния: `ok`, `cancelled`, `error` (с `code`, `hresult` и `message`). Прозорците само избират пътища.

- [`MsgBox`](#api-msgbox) — Прехвърлете нишка от съобщения, за да покажете класическо поле за съобщения. Няма връщаемост.
- [`AskYesNo`](#api-askyesno) — Изпрати ми попитание. Връща `true` само ако потребителят избере Да.
- [`InputBox`](#api-inputbox) — Продължаване на изпълнението, заглавието и първоначалните стойности. Връща въведен текст или празна верига при отмяна. Проверете `GetModalResult()`, за да разграничите празно въвеждане от отмяна.
- [`GetModalResult`](#api-getmodalresult) — Връща числовия резултат от класическия диалог за въвеждане: обикновено `6` при потвърждение и `2` при отмяна.
- [`SelectOpenFile`](#api-selectopenfile) — Приема настройки като низ JSON. Връща `path` за един съществуващ файл или `paths` при `multiSelect:true`.
- [`SelectSaveFile`](#api-selectsavefile) — Приема настройки като низ JSON и връща целевия път `path`. Windows иска потвърждение преди замяна на съществуващ файл. Прозорецът не записва данни и не позволява множествен избор.
- [`SelectFolder`](#api-selectfolder) — Приема настройки като низ JSON без файлови филтри. Връща `path` или `paths` за съществуващи папки.
- [`SelectFile`](#api-selectfile) — Избира един съществуващ файл.
- [`SelectFiles`](#api-selectfiles) — Избира няколко файла. `new VBArray(value).toArray()`.
- [`InputBoxEx`](#api-inputboxex) — Прехвърлете JSON нишка, съдържаща опционални нишки полета `title`, `prompt` и `value`. Връща JSON с `accepted` и `value` при нормално завършване или обект на грешка. Наследващият модален резултат остава непроменен.
- [`ShowMessage`](#api-showmessage) — Изпращане на съобщение, заглавие, устройство на бутона и вериги на иконите. Връща JSON с `status` и избрания `button`.
- [`SelectFromList`](#api-selectfromlist) — Прехвърляне на JSON опции обектна верига с елементи и техните идентификатори. Връща JSON резултат с `selectedId` на успех.
- [`SelectMultipleFromList`](#api-selectmultiplefromlist) — Прехвърляне на JSON опции обектна верига с елементи и техните идентификатори. Връща JSON резултат с евентуално празен масив `selectedIds` при успех.
- [`ChooseColor`](#api-choosecolor) — Отваря избор на цвят с посочения начален цвят. Връща JSON с цвят `#RRGGBB` или със състояние за отмяна или грешка.

<a id="bg-bg-legacy-category:клипборд"></a>

- [`GetClipboardText`](#api-getclipboardtext) — Връща Unicode обикновен текст или празна верига, когато няма наличен формат на обикновен текст.
- [`SetClipboardText`](#api-setclipboardtext) — Изпратете текста с Unicode, за да бъде публикуван. Връща `true` за успех и повдига COM грешка за неуспех.
- [`GetClipboardHtml`](#api-getclipboardhtml) — Връща дезинфициран HTML фрагмент като жълт, или празен жълт, когато няма използваем HTML.
- [`SetClipboardHtml`](#api-setclipboardhtml) — Почиства HTML фрагмента и го записва в клипборда заедно с текстовия вариант. При успех връща `true`.

<a id="bg-bg-legacy-category:метаданни-на-книгата-и-жанрове"></a>

- [`GenrePopup`](#api-genrepopup) — Прехвърлете елемента MSHTML и координатите на екрана в пиксели. Връща избрания жанър ID, или `null` при отмяна.
- [`GetExtendedStyle`](#api-getextendedstyle) — Предайте идентификатора на елемента като низ. Връща дали е включен разширен стил.
- [`DescShowElement`](#api-descshowelement) — Променя видимостта на елемента на описанието с посочения идентификатор.
- [`DescShowMenu`](#api-descshowmenu) — Прехвърлете елемента на бутона на менюто и координатите на екрана в пиксели. Връща избрания елемент ID или празен резултат.

<a id="bg-bg-legacy-category:лента-на-състоянието-напредък-и-прекратяване"></a>

- [`SetStatusBarText`](#api-setstatusbartext) — Прехвърлете верига, за да зададете класическото съобщение за лентата на състоянието. Няма връщаемост.
- [`BeginProgress`](#api-beginprogress) — Отваря прозорец за напредъка със заглавие и максимална стойност. Връща токен.
- [`SetProgress`](#api-setprogress) — Изпрати знака за напредък, цифрова стойност и верига от съобщения. Връща `true` на успех.
- [`IsProgressCancelled`](#api-isprogresscancelled) — Проверява чрез токена за напредъка дали потребителят е отменил операцията.
- [`EndProgress`](#api-endprogress) — Затваря прозореца за напредъка чрез токена и връща `true`.
- [`PushStatusBarText`](#api-pushstatusbartext) — Прехвърлете нишка, за да я покажете в статия на активния сценарий. Връща знак, че го е пуснал.
- [`PopStatusBarText`](#api-popstatusbartext) — Предай ми значката за горния вход. Връща `true`; недействителен или извънреден токен повдига грешка COM.
- [`ClearStatusBarText`](#api-clearstatusbartext) — Изчиства стека от съобщения в лентата на състоянието за текущия скрипт и връща `true`.

<a id="bg-bg-legacy-category:прикачени-файлове-текстови-файлове-и-пътища"></a>

Текстовите файлове поддържат `utf-8`, `utf-8-bom`, `utf-16le` и `windows-1251`. Ограничението е 8 MiB. Относителните пътища започват от работната папка на редактора. За папката на скрипта използвайте `GetCurrentScriptDirectory()`.

- [`GetBinarySize`](#api-getbinarysize) — Прехвърлете данни от Base64 като низ. Връща декодирания размер в байтове.
- [`SaveBinary`](#api-savebinary) — Изпрати дестинацията, база 64 данни и булеанска възможност. Връща `true` след пълно записване или `false` при отмяна или неуспех.
- [`GetImageDimsByPath`](#api-getimagedimsbypath) — Проверете път на изображенията. Връща размерна верига като `640x480` или празна верига по грешка.
- [`GetImageDimsByData`](#api-getimagedimsbydata) — Предаване на данни за изображения, приети с метода COM. Връща измерения като `640x480` или празна верига при грешка.
- [`GetBinaryInfo`](#api-getbinaryinfo) — Връща свойствата на прикачения файл като JSON. Полето `size` показва размера в байтове.
- [`GenerateUniqueBinaryId`](#api-generateuniquebinaryid) — Нормализира желаното име и връща свободен идентификатор на прикачен файл, като при конфликт добавя наставка.
- [`AddBinaryFromFile`](#api-addbinaryfromfile) — Добавя прикачен файл с желания идентификатор и незадължителен MIME тип. Връща присвоения идентификатор.
- [`ReplaceBinaryFromFile`](#api-replacebinaryfromfile) — Заменя съдържанието на прикачения файл с посочения идентификатор. MIME типът е незадължителен. При успех връща `true`.
- [`RemoveBinary`](#api-removebinary) — Премахва прикачения файл с посочения идентификатор. Стойността на `removeReferences` по подразбиране е `false`. Непознат идентификатор или препратки, които не могат да се премахнат безопасно, водят до грешка в COM.
- [`SaveAllBinaries`](#api-saveallbinaries) — Прехвърлете изходния каталог и опционално политиката за преписване. Връща JSON с броеве `saved`, `skipped`, `errors` и резултати на обект.
- [`ReadTextFile`](#api-readtextfile) — Прехвърлете пътя на файла и опционално кодирането. Връща текста. Ако не се използва, се използва BOM детекция и файлове без BOM се четат като UTF-8.
- [`WriteTextFile`](#api-writetextfile) — Прехвърлете пътя, текста и опционалното кодиране. Заменя съществуващ файл и връща `true` при успех. Родителският каталог трябва да съществува.
- [`WriteTextFileEx`](#api-writetextfileex) — Приема път, текст, булев `overwrite` и незадължително кодиране. Връща `true` след запис. При `overwrite:false` съществуващ или едновременно създаден файл води до грешка COM.
- [`FileExists`](#api-fileexists) — Продължавай по пътя. Връща дали е наличен съществуващ файл.
- [`DirectoryExists`](#api-directoryexists) — Продължавай по пътя. Връща дали е достъпно съществуващо каталог.
- [`CreateDirectory`](#api-createdirectory) — Прехвърлете поискания път към каталога. Създава липсващи директории и връща `true`, ако директорията съществува или е създадена успешно.
- [`CombinePath`](#api-combinepath) — Прехвърлете каталог и име на файла или относителен път. Връща получената последователност на пътя.
- [`GetFileName`](#api-getfilename) — Връща последната част от посочения файлов път.
- [`GetDirectoryName`](#api-getdirectoryname) — Продължавай с пътеката. Връща част от каталога, или празна верига, ако няма.
- [`GetExtension`](#api-getextension) — Продължавай с пътеката. Връща разширението, включително точката му, или празна верига, ако липсва.
- [`GetTempDirectory`](#api-gettempdirectory) — Връща временния каталог на Windows с последващ сепаратор.
- [`GetTempFileName`](#api-gettempfilename) — Избирателно да подадете префикс и удължение. Връща абсолютното име на новосъздаден уникален файл. Сценарийът е отговорен за изтриването му.

<a id="bg-bg-legacy-category:настройки-на-скрипта"></a>

- [`GetScriptSetting`](#api-getscriptsetting) — Връща настройката за текстовия ключ или подадената стойност по подразбиране.
- [`SetScriptSetting`](#api-setscriptsetting) — Прехвърлете клавиша на веригата и поддържана стойност. Връща `true` след атомно записване или `false` при неизправност на достъп или ограничаване на размера.
- [`RemoveScriptSetting`](#api-removescriptsetting) — Предай ми ключа. Връща буленски знак за успех; ключът вече може да е отсъстващ.
- [`ClearScriptSettings`](#api-clearscriptsettings) — Изважда настройките, които принадлежат към този скрипт и връща булен, който показва успех.

<a id="bg-bg-legacy-category:диагностика-дневник-и-локализация"></a>

- [`IsDiagnosticTraceEnabled`](#api-isdiagnostictraceenabled) — Връща буелското състояние на диагностичното проследяване.
- [`TraceScript`](#api-tracescript) — Изпрати диагностичен код и съобщение. Пише за проследяване, когато е включено. Няма връщаемост.
- [`GetLocalizedString`](#api-getlocalizedstring) — Предай ми ключа. Връща съответната локализирана верига.
- [`LogMessage`](#api-logmessage) — Записва съобщение на посоченото ниво. Връща `false`, ако регистрирането е изключено или ограничението е достигнато.
- [`GetLastScriptingError`](#api-getlastscriptingerror) — Връща JSON с `schemaVersion` и `hasError`, плюс `method`, `hresult`, `code` и `message`, когато е регистрирана грешка. Обичайните резултати на `false` не го определят.
- [`ClearLastScriptingError`](#api-clearlastscriptingerror) — Изчиства последната грешка в API на текущия скрипт и връща `true`.

<a id="bg-bg-legacy-category:api-160--автоматизация-на-документи"></a>

- [`OpenDocument`](#api-opendocument) — Отваря синхронно книга във формат FB2 или FBD.

Вижте също · [`NewDocument()`](#api-newdocument), [`CloseCurrentDocument()`](#api-closecurrentdocument), [`RunDocumentScript()`](#api-rundocumentscript), [`RunDocumentScriptEx()`](#api-rundocumentscriptex).

- [`CloseCurrentDocument`](#api-closecurrentdocument) — Затваря текущата книга.
- [`CloseDocument`](#api-closedocument) — Отваря празна книга без заглавие и продължава скрипта.
- [`NewDocument`](#api-newdocument) — Създава празна книга от началния шаблон FB2.

Вижте също · [`OpenDocument()`](#api-opendocument), [`CloseCurrentDocument()`](#api-closecurrentdocument), [`ExitApplication()`](#api-exitapplication).

- [`IsDocumentOpen`](#api-isdocumentopen) — Проверява дали има отворена книга.
- [`ExitApplication`](#api-exitapplication) — Планира нормално затваряне на редактора.
- [`GetXML`](#api-getxml) — Връща пълния текущ XML.

Вижте също · [`GetXMLDocument()`](#api-getxmldocument), [`GetSourceText()`](#api-getsourcetext), [`SerializeCurrentDocument()`](#api-serializecurrentdocument), [`SetXML()`](#api-setxml).

- [`GetXMLDocument`](#api-getxmldocument) — Връща независим XML DOM на MSXML 6.

Вижте също · [`GetXML()`](#api-getxml), [`SetXMLDocument()`](#api-setxmldocument), [`ValidateXMLDocument()`](#api-validatexmldocument), [`GetSourceText()`](#api-getsourcetext).

- [`SetXML`](#api-setxml) — Прилага XML низ към текущата книга.

Вижте също · [`SetXMLDocument()`](#api-setxmldocument), [`ApplySourceText()`](#api-applysourcetext), [`ValidateXML()`](#api-validatexml), [`GetXML()`](#api-getxml).

- [`SetXMLDocument`](#api-setxmldocument) — Прилага XML DOM към текущата книга.

Вижте също · [`GetXMLDocument()`](#api-getxmldocument), [`SetXML()`](#api-setxml), [`ApplySourceText()`](#api-applysourcetext), [`ValidateXMLDocument()`](#api-validatexmldocument).

- [`ValidateXML`](#api-validatexml) — Проверява XML низ според правилата на FB2.

Вижте също · [`ValidateXMLDocument()`](#api-validatexmldocument), [`ValidateDocument()`](#api-validatedocument), [`ValidateSourceText()`](#api-validatesourcetext), [`SetXML()`](#api-setxml).

- [`ValidateXMLDocument`](#api-validatexmldocument) — Проверява XML DOM според правилата на FB2.

Вижте също · [`ValidateXML()`](#api-validatexml), [`ValidateDocument()`](#api-validatedocument), [`GetXMLDocument()`](#api-getxmldocument), [`SetXMLDocument()`](#api-setxmldocument).

- [`ValidateDocument`](#api-validatedocument) — Проверява текущата книга.

Вижте също · [`ValidateCurrentDocument()`](#api-validatecurrentdocument), [`ValidateXML()`](#api-validatexml), [`ValidateXMLDocument()`](#api-validatexmldocument), [`GetLastSourceDiagnostic()`](#api-getlastsourcediagnostic).

- [`SaveDocument`](#api-savedocument) — Записва текущата книга.

Вижте също · [`SaveCurrentDocument()`](#api-savecurrentdocument), [`SaveDocumentAs()`](#api-savedocumentas), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`SaveDocumentAs`](#api-savedocumentas) — Записва книгата на нов път.

Вижте също · [`SaveCurrentDocumentAs()`](#api-savecurrentdocumentas), [`SaveDocument()`](#api-savedocument), [`SaveDocumentCopy()`](#api-savedocumentcopy).

- [`GetDocumentEncoding`](#api-getdocumentencoding) — Връща кодирането за запис.

Вижте също · [`SetDocumentEncoding()`](#api-setdocumentencoding), [`GetXML()`](#api-getxml).

- [`SetDocumentEncoding`](#api-setdocumentencoding) — Задава кодирането за запис.

Вижте също · [`GetDocumentEncoding()`](#api-getdocumentencoding), [`SetXML()`](#api-setxml).

- [`RunDocumentScript`](#api-rundocumentscript) — Изпълнява обикновен скрипт за текущата книга.
- [`ListFiles`](#api-listfiles) — Връща списък с файлове.
- [`ListDirectories`](#api-listdirectories) — Връща списък с папки.
- [`CopyFile`](#api-copyfile) — Копира файл.
- [`MoveFile`](#api-movefile) — Премества или преименува файл.
- [`GetFileInfo`](#api-getfileinfo) — Прочита данни за файл.
- [`GetFileHash`](#api-getfilehash) — Изчислява контролна сума на съдържанието на файла.
- [`AreSameFile`](#api-aresamefile) — Проверява дали два пътя сочат към един и същ файл.
- [`AreSameDirectory`](#api-aresamedirectory) — Проверява дали два пътя сочат към една и съща папка.
- [`ListScripts`](#api-listscripts) — Изброява регистрираните скриптове и съвместимостта им с пакетна обработка.
- [`GetScriptInfo`](#api-getscriptinfo) — Прочита данни за скрипт и за проверената му версия за пакетна обработка.
- [`SetCurrentViewMode`](#api-setcurrentviewmode) — Превключва изгледа на редактора.
- [`GetDocumentInfo`](#api-getdocumentinfo) — Прочита състоянието на текущата книга.
- [`GetDocumentLocation`](#api-getdocumentlocation) — Прочита местоположението на текущата книга.
- [`CanUndo`](#api-canundo) — Проверява дали може да се отмени действие.
- [`CanRedo`](#api-canredo) — Проверява дали може да се повтори отменено действие.
- [`Undo`](#api-undo) — Отменя действие в редактора.
- [`Redo`](#api-redo) — Повтаря отменено действие в редактора.
- [`RunDocumentScriptEx`](#api-rundocumentscriptex) — Изпълнява скрипт за документа с аргументи и проверява условията за работа без диалози. При `collectMessages:true` текстовете от `MsgBox` се връщат в масива `messages`. Останалите диалози са достъпни. Опцията е несъвместима с `interactive:false`.
- [`IsBatchMode`](#api-isbatchmode) — Проверява дали скриптът работи в контекст на пакетна обработка.
- [`GetScriptArguments`](#api-getscriptarguments) — Прочита аргументите на текущото изпълнение.
- [`SetScriptResult`](#api-setscriptresult) — Връща резултат на извикващия скрипт.
- [`GetDocumentStatistics`](#api-getdocumentstatistics) — Брои думи, знаци, абзаци, глави, раздели, изображения, бележки, коментари, връзки и прикачени файлове.
- [`GetBookMetadata`](#api-getbookmetadata) — Прочита метаданните на книгата, включително вложените поредици и XML на анотацията.
- [`InspectDocumentFile`](#api-inspectdocumentfile) — Анализира файл FB2 или FBD, без да го отваря в редактора.
- [`GetDocumentOutline`](#api-getdocumentoutline) — Изброява разделите по реда им в документа.
- [`GetDocumentLinks`](#api-getdocumentlinks) — Изброява връзките и препратките към изображения.
- [`FindBrokenLinks`](#api-findbrokenlinks) — Открива невалидни връзки.
- [`FindDuplicateIds`](#api-findduplicateids) — Открива повтарящи се идентификатори.
- [`FindUnreferencedBinaries`](#api-findunreferencedbinaries) — Открива прикачени файлове без вътрешни препратки.
- [`GetNotes`](#api-getnotes) — Връща бележките и коментарите, броя на препратките и данни за грешките.
- [`ListBinaries`](#api-listbinaries) — Изброява двоичните прикачени файлове.
- [`GetBinaryReferences`](#api-getbinaryreferences) — Открива местата, където се използва прикачен файл.
- [`GetBinaryHash`](#api-getbinaryhash) — Изчислява SHA-256 на прикачен файл.
- [`FindDuplicateBinaries`](#api-findduplicatebinaries) — Групира прикачени файлове с еднакво двоично съдържание.
- [`GetCoverImage`](#api-getcoverimage) — Изброява изображенията, зададени като корици.
- [`FindText`](#api-findtext) — Избира най-близкото съвпадение.
- [`FindAllText`](#api-findalltext) — Връща текста на съвпаденията.
- [`ReplaceText`](#api-replacetext) — Заменя най-близкото съвпадение или проверява замяната предварително.
- [`ReplaceAllText`](#api-replacealltext) — Заменя съвпаденията в зададения обхват или проверява дали цялата операция е допустима.
- [`CountMatches`](#api-countmatches) — Брои съвпаденията.
- [`GoToElement`](#api-gotoelement) — Преминава към елемент на FB2 по неговия идентификатор.
- [`GoToSourcePosition`](#api-gotosourceposition) — Премества курсора до посочената позиция в XML.
- [`SelectElement`](#api-selectelement) — Избира текста на елемент от DOM.
- [`SetBookMetadata`](#api-setbookmetadata) — Обновява избраните метаданни със запазване на вложените поредици и XML на анотацията.
- [`RenameElementId`](#api-renameelementid) — Преименува уникален идентификатор и обновява вътрешните препратки.
- [`GenerateUniqueElementId`](#api-generateuniqueelementid) — Намира свободен идентификатор за XML.
- [`RenumberNotes`](#api-renumbernotes) — Преномерира числовите означения на бележките или коментарите.
- [`GetImportFormats`](#api-getimportformats) — Изброява наличните формати за импортиране.
- [`GetExportFormats`](#api-getexportformats) — Изброява наличните формати за експортиране.
- [`ImportDocument`](#api-importdocument) — Импортира книга в редактора.
- [`ExportDocument`](#api-exportdocument) — Експортира моментно копие на текущата книга.
- [`ConvertFile`](#api-convertfile) — Преобразува файл, без да го отваря в редактора.
- [`NormalizeDocumentStructure`](#api-normalizedocumentstructure) — Проверява за празни раздели или ги премахва.
- [`MergeSections`](#api-mergesections) — Обединява съседни раздели с общ родителски елемент. В изгледа „Код“ подавайте само идентификатори на раздели като низове. В изгледите „Тяло“ и „Описание“ може да подавате и елементи на MSHTML с идентификатор.
- [`RenameBinary`](#api-renamebinary) — Преименува прикачен файл и обновява препратките към него.
- [`SetCoverImage`](#api-setcoverimage) — Задава изображение като корица.
- [`RemoveCoverImage`](#api-removecoverimage) — Премахва назначенията на изображения като корици.
- [`ShowForm`](#api-showform) — Показва формуляр и връща въведените стойности.
- [`ShowTable`](#api-showtable) — Показва табличен отчет с възможност за сортиране.
- [`ShowTextReport`](#api-showtextreport) — Показва текстов отчет с търсене.
- [`ShowPreview`](#api-showpreview) — Показва измененията по редове със статистика и скриване на непроменени блокове.
