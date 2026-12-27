# Приёмка предварительной ленты FBE Next

**Ribbon UI 1.0 — PARTIAL. Включение в 3.2.0 — DEFERRED.**

Работа выполнена в локальной ветке `feature/ribbon-ui-1.0`. База `14ee769503f11c5c6f027cee7eb122e906cc12f6`. Исходники обоих актуальных preview-пакетов зафиксированы на `7ea3843cea400a9323baf8c5e2e65b6d77230758`. Перед подготовкой пакетов проверка рабочей копии 3.1.0-rc подтвердила исходный SHA `85dc1b051b17bb9b45f3839275f659666e5ecef9`. Точка слияния и релиз требуют отдельного решения.

Нативные элементы Win32 используют штатные команды и их состояния из главного окна. Выбор технологии, PoC Windows Ribbon Framework и маршрутизация описаны в [ADR](../architecture/ribbon-ui-1.0.ru.md). Историю всех коммитов ветки показывает `git log --oneline origin/master..feature/ribbon-ui-1.0`. Исходники кандидата включают первоначальную ленту (`66e933c8`), исправление ролей MSAA (`6222404a`), навигацию по кнопкам (`4796a75e`), активацию по F10 (`ee203030`) и исправление начальных размеров окон (`7ea3843c`).

## Что проверено

| Проверка | Статус | Условия и свидетельства |
| --- | --- | --- |
| Release Win32, x64 | PASS | MSVC v143 / VC Tools 14.44. PE machine соответственно 0x014c и 0x8664. Обе сборки с `-StrictFirstPartyWarnings`. [Win32](../../out/ribbon-evidence/build-Win32-7ea3843c.log) · [x64](../../out/ribbon-evidence/build-x64-7ea3843c.log) |
| Core и portable | PASS | Штатная проверка состава, идентичность Core, сверка имён и SHA-256 каждого из 2100 файлов в двух ZIP. [Хеши ZIP и FBE.exe](../../out/ribbon-preview/SHA256-7ea3843c.json) |
| Нативный runtime Win32, x64 | PASS | Windows 11 build 26300, 125% DPI. Девять сценариев на архитектуру, включая Classic, неизвестное значение, запуск с принудительным Classic, имитацию ошибки создания ленты и четыре локали. [Win32](../../out/ribbon-evidence/runtime-Win32-7ea3843c.log) · [x64](../../out/ribbon-evidence/runtime-x64-7ea3843c.log) |
| Команды и FB2 | PASS для сценария | Штатные подменю через «Все команды», Текст / Описание / Код, контексты таблицы и ссылки, выделение и Undo в Коде, жирное начертание и сохранение копии FB2. Исходный FB2 сохранил SHA-256. [Win32](../../out/ribbon-evidence/win32-7ea3843c/ribbon.txt) · [x64](../../out/ribbon-evidence/x64-7ea3843c/ribbon.txt) |
| File Close | PASS | Win32 `6222404a`, Classic и Ribbon в тёмной теме, обычный FB2. Отмена закрытия, невалидный XML, сбой сохранения, успешное сохранение и повторное открытие. [Classic](../../out/ribbon-evidence/file-close-win32-classic.log) · [Ribbon](../../out/ribbon-evidence/file-close-win32-ribbon.log) |
| Перенос настроек Ribbon и QAT | PASS | На preview x64 `6222404a` проверены поля в экспортированных ZIP и повторный импорт после подмены значений в одноразовом portable-профиле. Тот же архив импортирован в чистый установленный профиль с другими значениями. Сошлись режим, сворачивание, вкладка и порядок команд QAT. [Runtime](../../out/ribbon-evidence/profile-ribbon-x64.log) |
| Переключение интерфейса в настройках | PASS | В preview x64 `7ea3843c` проверили Classic → Ribbon → Classic через поле «Стиль интерфейса» в ru-RU и de-DE. На каждом запуске проверяли видимый интерфейс и выбранное значение списка. После применения вид текущего окна сохранялся до перезапуска, после закрытия проверялся Settings.xml. SHA-256 открытого FB2 сохранился. [Runtime](../../out/ribbon-evidence/appearance-7ea3843c.log) · [ru-RU](../../out/ribbon-evidence/appearance-physical-7ea3843c/appearance-ru-RU.png) · [de-DE](../../out/ribbon-evidence/appearance-physical-7ea3843c/appearance-de-DE.png) |
| Изменение состава QAT | PASS | В preview x64 `7ea3843c` переставили «Открыть» перед «Сохранить», удалили «Открыть», добавили «Создать» и сбросили состав. В каждом шаге проверили видимые кнопки по ID и координатам. После закрытия Settings.xml содержал четыре стандартные команды. SHA-256 книги сохранился. [Runtime](../../out/ribbon-evidence/qat-ui-7ea3843c-edits.log) · [Нативное меню](../../out/ribbon-evidence/qat-ui-7ea3843c/quick-access.png) |
| ASan x64 | PASS для сценария | Диагностическая сборка `ee203030`. В манифесте подтверждена инструментация RibbonHost и mainfrm. Пять сценариев, включая навигацию в Ribbon, прошли без отчётов ASan. [Прогон](../../out/ribbon-evidence/runtime-asan-x64-ee203030.log) · [Манифест](../../out/ribbon-evidence/asan-x64-ee203030/fbe-sanitizer.json) |
| UBSan x64, исходный прогон | FAIL на `ee203030` | При создании подсказки Ribbon обёртка WTL передавала в ATL прямоугольник с `CW_USEDEFAULT`. Вычисление ширины вызвало переполнение `LONG`. Исправление `7ea3843c` задаёт допустимые начальные размеры. [Отчёт UBSan](../../out/ribbon-evidence/ubsan-x64-ee203030/ubsan.33772) |
| UBSan x64, повтор | PASS для сценария | Диагностическая сборка `7ea3843c`. Пять сценариев завершились без отчётов UBSan, включая имитацию сбоя вставки ленты и работу в Ribbon. [Прогон](../../out/ribbon-evidence/runtime-ubsan-x64-7ea3843c.log) · [Манифест](../../out/ribbon-evidence/ubsan-x64-7ea3843c/fbe-sanitizer.json) |
| Компактность и доступность | PASS для сценария | Overflow на ширине 460 px, временное раскрытие, Esc, вход по F10, перемещение стрелками, Enter без повтора при удержании и возврат в редактор по Tab/Shift+Tab. MSAA подтвердил имя, роль и доступность двух кнопок QAT. Проверка экранным диктором остаётся открытой. |
| Внешний клиент MSAA | PARTIAL | На скрытом рабочем столе для кнопки «Все команды» подтверждены локализованное имя, роль и доступность. Вызов стандартного действия кнопки свернул и повторно раскрыл ленту. Внешний клиент после F10 не показал фокус на «Все команды». Внутренний тест F10 проверяет фокус в GUI-потоке приложения. [Исходный результат](../../out/ribbon-evidence/accessibility-automation-7ea3843c.log) · [Проверка действия](../../out/ribbon-evidence/accessibility-automation-action-7ea3843c.log) |
| Компактное меню | PASS для сценария | В preview x64 `7ea3843c` на Windows 11 при 125% сузили окно до 460 физических пикселей. Через «Вкладки» открыли «Вид», через «Ещё команды» переключились в Код и обратно в Текст. При ширине 1180 пикселей вернулись прямые вкладки. SHA-256 открытого FB2 сохранился. [Журнал](../../out/ribbon-evidence/compact-actions-7ea3843c.log) · [Вкладки](../../out/ribbon-evidence/compact-actions-7ea3843c/compact-tabs.png) · [Представления](../../out/ribbon-evidence/compact-actions-7ea3843c/overflow-views.png) |
| Каталог и горячие клавиши скриптов | PASS для сценария | Win32 `ee203030` с Ribbon. Фактический запуск последнего скрипта, перечитывание каталога, отсутствующий скрипт, назначение и сохранение клавиш после перезапуска в обоих типах профиля, перенос portable. [Runtime](../../out/ribbon-evidence/script-hotkeys-ribbon-win32-ee203030-retry.log) · [Вкладка и дерево скриптов](../../out/ribbon-evidence/win32-ee203030/scripts-ru.txt.body.png) |
| Светлая, тёмная и пользовательская темы | PASS для сценария | Реальный FBE на скрытом рабочем столе. Проверены en-US, ru-RU, uk-UA и de-DE. Пользовательская палитра применяется к ленте. [Тёмная ru-RU](../../out/ribbon-evidence/x64-7ea3843c/dark-ru.txt.body-selection.png) · [Палитра de-DE](../../out/ribbon-evidence/x64-7ea3843c/palette-de.txt.body.png) |
| Runtime Lang и Weblate | PASS | Экспорт и проверка покрытия привязок. Для каждой из 50 новых строк есть 12 переводов |
| Прямые импорты Win7 | PASS | Проверен FBE.exe из каждого portable-пакета. [Win32](../../out/ribbon-evidence/win7-imports-Win32-7ea3843c.log) · [x64](../../out/ribbon-evidence/win7-imports-x64-7ea3843c.log) |
| Реальный runtime Windows 7 SP1, 100% | PASS для сценария | В гостевой Windows 7 Ultimate x64 build 7601 оба кандидата `7ea3843c` прошли Classic, Ribbon и принудительный Classic. Отчёты зафиксировали 96 DPI. В Ribbon проверены открытие FB2, F10, смена представлений, Undo и сохранение копии с жирным начертанием. Хеш исходной книги сохранился. [Журнал](../../out/ribbon-evidence/guest-Win7-linked-7ea3843c/dpi100/guest.log) · [Win32](../../out/ribbon-evidence/guest-Win7-linked-7ea3843c/dpi100/Win32/ribbon.txt) · [x64](../../out/ribbon-evidence/guest-Win7-linked-7ea3843c/dpi100/x64/ribbon.txt) |
| Реальный runtime Windows 7 SP1, 200% | PARTIAL | Гость Windows 7 Ultimate x64 build 7601, кандидат Win32 `7ea3843c`, настоящий FB2. Classic прошёл, нативная лента и системная контрастная схема отобразились при 192 DPI. Прошли переключение представлений, состояния MSAA, раскрытие и 500 переключений вкладок. Автотест прямых кнопок не прошёл два шага при этой ширине. «Главная» находилась в меню «Вкладки», жирное начертание в «Ещё команды». [Отчёт Ribbon](../../out/ribbon-evidence/guest-Win7-linked-7ea3843c/Win32/ribbon.txt) · [Код](../../out/ribbon-evidence/guest-Win7-linked-7ea3843c/Win32/ribbon.txt.source.png) · [Компактная лента](../../out/ribbon-evidence/guest-Win7-linked-7ea3843c/Win32/ribbon.txt.compact.png) |
| Реальный runtime Windows 10 | NOT RUN | Зарегистрированная тестовая машина содержала пустой диск. Установка в отдельной копии остановлена по указанию экономить место. |
| Контролируемый high contrast | PASS для сценария | В процессе preview x64 `ee203030` обнаружено окно Ribbon. Диагностический флаг перевёл палитру в режим системных цветов и обратно. Проверены цвета окна, контролов и дерева, нативное меню и восстановление пользовательской палитры. Настройки Windows остались прежними. [Системная политика цветов](../../out/ribbon-evidence/contrast-controlled-x64-ee203030.log) |
| Полная матрица DPI и доступности | PARTIAL | Снимки получены на Windows 11 при 125% и в контрастном сеансе Windows 7 при 100% и 200%. Ещё предстоит полностью обойти компактные меню при 200%, проверить 150% и 250%, смену DPI между мониторами и экранный диктор. |
| Полный паритет и нагрузочная матрица | PARTIAL | Адресные сценарии дополняют [инвентаризацию команд](ribbon-command-coverage.csv). Отдельно остались полный обход команд и скриптов, другие модальные сценарии, переключение DPI/тем под нагрузкой и полный набор замеров операций на больших книгах |

## Артефакты

- [Portable Win32](../../out/ribbon-preview/FBE-Ribbon-Preview-Win32-7ea3843c.zip)
- [Portable x64](../../out/ribbon-preview/FBE-Ribbon-Preview-x64-7ea3843c.zip)
- [Нативный Classic на том же FB2](../../out/ribbon-evidence/x64-7ea3843c/classic.txt.classic.png)
- [Лента в Описании](../../out/ribbon-evidence/x64-7ea3843c/ribbon.txt.description.png), [в Коде](../../out/ribbon-evidence/x64-7ea3843c/ribbon.txt.source.png) и [в компактном окне](../../out/ribbon-evidence/x64-7ea3843c/ribbon.txt.compact.png)
- [Контекст таблицы](../../out/ribbon-evidence/x64-7ea3843c/ribbon.txt.table.png) и [контекст ссылки](../../out/ribbon-evidence/x64-7ea3843c/ribbon.txt.link.png)

## Воспроизведение

```powershell
./tools/tests/test-fbe-ribbon-runtime.ps1 -FbeExe <каталог-preview>/FBE.exe -VisualMatrix -EvidenceDirectory out/ribbon-verify
./tools/tests/test-profile-transfer-runtime.ps1 -FbeExe <каталог-preview>/FBE.exe -Ribbon
./tools/tests/test-script-hotkey-management-runtime.ps1 -FbeExe <каталог-preview>/FBE.exe -Ribbon
./tools/tests/check-win7-imports.ps1 -OutputDirectory <каталог-preview> -IncludeNames FBE.exe
./tools/tests/measure-fbe-ribbon-startup.ps1 -BaselineExe <контрольный-master>/FBE.exe -FeatureExe <win32-preview>/FBE.exe -OutputCsv out/startup.csv
./tools/tests/test-fbe-community-transition-performance.ps1 -BaselineExe <контрольный-master>/FBE.exe -CandidateExe <win32-preview>/FBE.exe -SizesMiB 10 -EvidenceDirectory out/ribbon-transition -CompareRibbon
```

Экранные проверки используют скрытый рабочий стол и одноразовый portable-профиль. Сравнение запуска требует Win32-сборок с одинаковыми VC Tools, runtime и набором плагинов.

Для повторения проверки переключателя интерфейса, съёмки настроек и редактирования QAT используется [диагностический сценарий](../../out/ribbon-evidence/test-interface-style-ui.ps1) с параметрами `-FbeExe` и `-OutputDirectory`. Обычный запуск проверяет смену режима после перезапуска, `-ScreenshotOnly` сохраняет снимки настроек, `-QatOnly` проверяет нативное меню быстрого доступа.

Гостевой сценарий использует [CMD-файл и отдельные входные профили](../../out/ribbon-evidence/guest-workflow/run-ribbon-smoke.cmd). Источник Win7 сохранён как существующий снимок, а для теста используется связанная копия с разностным VDI. После проверки запуска связанной копии временная полная копия удалена. На диске F освобождено 10,65 ГиБ. После теста связанную Win7 штатно выключили. Её каталог занимает 0,606 ГиБ, каталог остановленной копии Win10 занимает 0,004 ГиБ.

## Производительность и диагностические сборки

Первоначальный замер `6222404a` включал 500 переключений нативными кнопками с обработкой idle на открытом FB2.

| Архитектура | Медиана | P95 | GDI до и после | USER до и после |
| --- | --- | --- | --- | --- |
| Win32 | 19,274 мс | 29,113 мс | 382 → 376 | 352 → 352 |
| x64 | 12,524 мс | 21,325 мс | 382 → 376 | 351 → 351 |

На `ee203030` во время параллельной сборки прогон Win32 дал P95 54,342 мс. В отдельных повторных запусках после завершения сборок P95 составил 32,407 мс для Win32 и 23,687 мс для x64. Обе повторные серии укладываются в ориентир 50 мс. GDI и USER handles в них снизились. Замер охватывает переключение вкладок на одном документе при неизменных теме и DPI. [Win32](../../out/ribbon-evidence/quiet-Win32-ee203030/ribbon.txt) · [x64](../../out/ribbon-evidence/quiet-x64-ee203030/ribbon.txt)

На `7ea3843c` пятьсот переключений в основном сценарии дали P95 21,969 мс на Win32 и 13,048 мс на x64. GDI handles изменились с 382 до 376 на обеих архитектурах. USER handles снизились с 352 до 351 на Win32 и остались на 351 на x64. [Win32](../../out/ribbon-evidence/win32-7ea3843c/ribbon.txt) · [x64](../../out/ribbon-evidence/x64-7ea3843c/ribbon.txt)

Отдельная серия Win32 сравнивала master с `6222404a` на одном FB2 размером 1451 байт, с одинаковыми VC Tools 14.44, Scintilla/Lexilla и набором плагинов. На Windows 11 build 26300 с Intel Core i5-13400F и примерно 32 ГиБ RAM три режима чередовались в серии. После одного прогревочного круга для каждого режима записано 20 замеров. Готовность измеряли от запуска процесса до метки `postcreate-exit`. Private Bytes снимали через 150 мс после достижения idle. Время включает диагностику и запуск на скрытом рабочем столе.

| Win32 | Медиана запуска | P95 запуска | Медиана Private Bytes |
| --- | --- | --- | --- |
| Master | 6971,57 мс | 7376,36 мс | 191,11 МиБ |
| Feature Classic | 7000,52 мс | 7711,89 мс | 191,41 МиБ |
| Feature Ribbon | 7018,21 мс | 7379,90 мс | 191,19 МиБ |

В этой серии Ribbon добавил 46,64 мс к медиане master и показал практически ту же медиану памяти, что и Feature Classic. [Сырые данные малого FB2](../../out/ribbon-evidence/startup-small-win32.csv) · [Сводка](../../out/ribbon-evidence/startup-summary.json)

В первоначальной серии на FB2 размером 10 486 407 байт было по пять запусков на режим. P95 на таком объёме выборки не рассчитывали.

| Win32, FB2 10 МиБ | Медиана запуска | Медиана Private Bytes |
| --- | --- | --- |
| Master | 16 567,41 мс | 429,22 МиБ |
| Feature Classic | 17 134,84 мс | 406,58 МиБ |
| Feature Ribbon | 16 615,14 мс | 428,96 МиБ |

При снимке через 150 мс после idle разница медиан Classic и Ribbon составила 22,38 МиБ при ориентире 15 МиБ. Диапазон master составил 287,78–435,20 МиБ. Измерение показывает разброс снимков на этой книге и требует повторной проверки после стабилизации. [Сырые данные FB2 10 МиБ](../../out/ribbon-evidence/startup-10mib-win32.csv)

В контрольной серии использовалась та же сборка Win32 и та же книга. После достижения idle снимок снимался через 1,5 с. По пяти запускам медиана Private Bytes составила 371,97 МиБ в Classic и 371,18 МиБ в Ribbon. Превышение ориентира 15 МиБ в этой серии не воспроизвелось. Результат ограничен проверенной книгой и обеими выдержками. [Контрольная серия](../../out/ribbon-evidence/startup-10mib-settled-win32.csv)

На `ee203030` отдельно измерили переключение Текст ↔ Код в Win32. Сравнение использовало документ из 10 486 317 байт с вложенными секциями, ссылками и форматированием, одинаковую сборку runtime Scintilla/Lexilla и один и тот же алгоритм переноса выделения. На каждый режим и вид выделения пришлось пять измерений после прогрева. Сценарий замеряет вызовы штатных переходов в редакторе.

| Переход | Master | Feature Classic | Feature Ribbon |
| --- | ---: | ---: | ---: |
| Текст → Код, каретка | 91,978 мс | 92,235 мс | 86,223 мс |
| Код → Текст, каретка | 13,632 мс | 12,437 мс | 14,251 мс |
| Текст → Код, выделение | 108,126 мс | 101,100 мс | 105,132 мс |
| Код → Текст, выделение | 18,540 мс | 16,219 мс | 17,442 мс |

Все четыре медианы Ribbon в пределах +5% к master. При возврате с кареткой максимальный замер во всех трёх режимах составил около 2 с. В проверке отзывчивости таймаутов не возникло. P95 на пяти повторах не рассчитывали. Замеры редактирования, поиска/замены и полноценного цикла открытия/сохранения остаются открытыми. [Сырые данные и разброс](../../out/ribbon-evidence/transitions-10mib-Win32-ee203030/summary.csv)

На preview x64 `7ea3843c` проверили открытие структурированного FB2 размером 52 429 610 байт, переход Текст → Код → Текст и штатное закрытие. Classic и Ribbon создали одинаковый буфер Source длиной 53 305 508 байт и сохранили SHA-256 исходной книги. После открытия измерено 878,97 МиБ Private Bytes в Classic и 879,87 МиБ в Ribbon, после перехода в Код 1344,91 и 1343,95 МиБ соответственно. Прогон выполнен один раз в каждом режиме. [Журнал](../../out/ribbon-evidence/large-books-7ea3843c.log) · [Измерения и хеши](../../out/ribbon-evidence/large-books-7ea3843c/smoke.csv)

При первых двух прогонах FB2 размером 104 861 594 байта внешний запрос длины буфера Scintilla вернулся без ответа с флагом `SMTO_ABORTIFHUNG`. Штатное закрытие в этих прогонах не подтверждено. Средство изоляции остановило процессы из одноразовых профилей. [Журнал первого повтора](../../out/ribbon-evidence/large-books-100-retry-7ea3843c.log)

Адресный повтор на том же FB2 и preview Ribbon x64 `7ea3843c` прошёл с запросом длины буфера без `SMTO_ABORTIFHUNG`. Текст загрузился за 231,1 с. Окно Кода появилось через 11,4 с, запрос в следующие 5,4 с вернул длину буфера 106 612 364 байта. Возврат в Текст занял 11,2 с. FBE закрылся штатно, SHA-256 исходного FB2 совпал. Private Bytes составили 1506,79 МиБ в Тексте и 2534,83 МиБ в Коде. Это один успешный прогон открытия, переходов и закрытия, без редактирования и сравнения с Classic на 100 МиБ. [Журнал](../../out/ribbon-evidence/large-books-100-blocking-7ea3843c.log) · [Измерения и хеши](../../out/ribbon-evidence/large-books-100-blocking-7ea3843c/smoke.csv) · [Диагностический сценарий](../../out/ribbon-evidence/test-large-book-ribbon-smoke.ps1)

В адресном прогоне Clang-Tidy Win32 отмечено сужение типа при удалении команды QAT. Индекс проверяется до обращения к контейнеру с максимум восемью элементами, поэтому значение всегда представимо в `difference_type`. Остальные предупреждения категории дефектов из этого сравнения находятся в существующих файлах и обработчиках. [Clang-Tidy Win32](../../out/tests/static-analysis/clang-tidy/summary.md). Cppcheck Win32 не зарегистрировал новых потенциальных дефектов с нормальной уверенностью относительно принятого baseline. [Cppcheck Win32](../../out/tests/static-analysis/cppcheck/summary.md)

Прогоны Clang-Tidy и Cppcheck обработали `mainfrm.cpp` и `RibbonHost.cpp` на x64. Сравнение в штатном отчёте завершилось FAIL из-за несовместимого Win32 baseline. Проверка строк патча в сохранённых отчётах не выделила диагностик категории дефектов. [Проверка строк патча](../../out/ribbon-evidence/static-changed-lines.log)
