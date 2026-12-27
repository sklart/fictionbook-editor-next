# Приёмка предварительной ленты FBE Next

**Ribbon UI 1.0 — PARTIAL. Включение в 3.2.0 — DEFERRED.**

Работа выполнена в локальной ветке `feature/ribbon-ui-1.0`. База `14ee769503f11c5c6f027cee7eb122e906cc12f6`. Исходники обоих preview-пакетов зафиксированы на `6222404a2d1bb3d1aba8d442f10b985c1fe3afe5`. Рабочая копия 3.1.0-rc осталась на `85dc1b051b17bb9b45f3839275f659666e5ecef9`. Точка слияния и релиз требуют отдельного решения.

## Что проверено

| Проверка | Статус | Условия и свидетельства |
| --- | --- | --- |
| Release Win32, x64 | PASS | MSVC v143 / VC Tools 14.44. PE machine соответственно 0x014c и 0x8664. Win32 собран с `-StrictFirstPartyWarnings`. [Строгая проверка x64](../../out/ribbon-evidence/strict-x64-6222404a.log) прошла и подтвердила сохранность релизных бинарников |
| Core и portable | PASS | Штатная проверка состава, идентичность Core, сверка имён и SHA-256 каждого файла в ZIP. [Хеши ZIP и FBE.exe](../../out/ribbon-preview/SHA256-6222404a.json) |
| Нативный runtime Win32, x64 | PASS | Windows 11 build 26300, 125% DPI. Восемь сценариев на архитектуру, включая Classic, неизвестное значение, аварийный запуск, имитацию ошибки создания ленты и четыре локали. [Win32](../../out/ribbon-evidence/runtime-win32-6222404a.log) · [x64](../../out/ribbon-evidence/runtime-x64-6222404a.log) |
| Команды и FB2 | PASS для сценария | Штатные подменю через «Все команды», Текст / Описание / Код, контексты таблицы и ссылки, выделение и Undo в Коде, жирное начертание и сохранение копии FB2. Исходный FB2 сохранил SHA-256. [Win32](../../out/ribbon-evidence/win32-6222404a/ribbon.txt) · [x64](../../out/ribbon-evidence/x64-6222404a/ribbon.txt) |
| File Close | PASS | Win32: Classic и Ribbon в тёмной теме, обычный FB2. Отмена закрытия, невалидный XML, сбой сохранения, успешное сохранение и повторное открытие. [Classic](../../out/ribbon-evidence/file-close-win32-classic.log) · [Ribbon](../../out/ribbon-evidence/file-close-win32-ribbon.log) |
| Компактность и доступность | PASS для сценария | Overflow на ширине 460 px, временное раскрытие, Esc, имя, роль и доступность двух кнопок QAT через MSAA. Полная матрица навигации и проверка экранным диктором остаются открытыми. |
| Светлая, тёмная и пользовательская темы | PASS для сценария | Реальный FBE на скрытом рабочем столе. Проверены en-US, ru-RU, uk-UA и de-DE. Пользовательская палитра применяется к ленте. [Тёмная ru-RU](../../out/ribbon-evidence/x64-6222404a/dark-ru.txt.body-selection.png) · [Палитра de-DE](../../out/ribbon-evidence/x64-6222404a/palette-de.txt.body.png) |
| Runtime Lang и Weblate | PASS | Экспорт и проверка покрытия привязок. Для каждой из 50 новых строк есть 12 переводов |
| Прямые импорты Win7 | PASS | Проверен FBE.exe из каждого portable-пакета. [Win32](../../out/ribbon-evidence/win7-imports-win32-6222404a.log) · [x64](../../out/ribbon-evidence/win7-imports-x64-6222404a.log) |
| Реальный runtime Win7 и Win10 | NOT RUN | На хосте отсутствовала среда с этими ОС |
| DPI 100/150/200/250%, смена мониторов, high contrast | NOT RUN | На испытательном экране зафиксировано 125%. Импорты и штатная системная отрисовка не подтверждают визуальную матрицу на других DPI и в high contrast |
| Полный паритет и нагрузочная матрица | PARTIAL | Адресные сценарии дополняют [инвентаризацию команд](ribbon-command-coverage.csv). Отдельно остались полный обход команд и скриптов, модальные сценарии, экспорт и повторный импорт QAT/профиля, переключение DPI/тем под нагрузкой, ASan/UBSan и замеры операций на больших книгах |

## Артефакты

- [Portable Win32](../../out/ribbon-preview/FBE-Ribbon-Preview-Win32-6222404a.zip)
- [Portable x64](../../out/ribbon-preview/FBE-Ribbon-Preview-x64-6222404a.zip)
- [Нативный Classic на том же FB2](../../out/ribbon-evidence/x64-6222404a/classic.txt.classic.png)
- [Лента в Описании](../../out/ribbon-evidence/x64-6222404a/ribbon.txt.description.png), [в Коде](../../out/ribbon-evidence/x64-6222404a/ribbon.txt.source.png) и [в компактном окне](../../out/ribbon-evidence/x64-6222404a/ribbon.txt.compact.png)
- [Контекст таблицы](../../out/ribbon-evidence/x64-6222404a/ribbon.txt.table.png) и [контекст ссылки](../../out/ribbon-evidence/x64-6222404a/ribbon.txt.link.png)

## Воспроизведение

```powershell
./tools/tests/test-fbe-ribbon-runtime.ps1 -FbeExe <каталог-preview>/FBE.exe -VisualMatrix -EvidenceDirectory out/ribbon-verify
./tools/tests/check-win7-imports.ps1 -OutputDirectory <каталог-preview> -IncludeNames FBE.exe
./tools/tests/measure-fbe-ribbon-startup.ps1 -BaselineExe <контрольный-master>/FBE.exe -FeatureExe <win32-preview>/FBE.exe -OutputCsv out/startup.csv
```

Экранные проверки используют скрытый рабочий стол и одноразовый portable-профиль. Сравнение запуска требует Win32-сборок с одинаковыми VC Tools, runtime и набором плагинов.

## Производительность и диагностические сборки

Замер переключения вкладок включал 500 переключений нативными кнопками с обработкой idle на открытом FB2.

| Архитектура | Медиана | P95 | GDI до и после | USER до и после |
| --- | --- | --- | --- | --- |
| Win32 | 19,274 мс | 29,113 мс | 382 → 376 | 352 → 352 |
| x64 | 12,524 мс | 21,325 мс | 382 → 376 | 351 → 351 |

Этот замер проверяет переключение вкладок на одном документе. Он не покрывает полный перебор смен тем, DPI и размеров документов.

Отдельная серия Win32 использовала одинаковый FB2 размером 1451 байт, VC Tools 14.44, Scintilla/Lexilla и набор плагинов. На Windows 11 build 26300 с Intel Core i5-13400F и примерно 32 ГиБ RAM три режима чередовались в серии. После одного прогревочного круга для каждого режима записано 20 замеров. Готовность измеряли от запуска процесса до метки `postcreate-exit`; Private Bytes снимали через 150 мс после достижения idle. Время включает диагностику и запуск на скрытом рабочем столе.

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

В адресном прогоне Clang-Tidy Win32 отмечено сужение типа при удалении команды QAT. Индекс проверяется до обращения к контейнеру с максимум восемью элементами, поэтому значение всегда представимо в `difference_type`. Остальные предупреждения категории дефектов из этого сравнения находятся в существующих файлах и обработчиках. [Clang-Tidy Win32](../../out/tests/static-analysis/clang-tidy/summary.md). Cppcheck Win32 не зарегистрировал новых потенциальных дефектов с нормальной уверенностью относительно принятого baseline. [Cppcheck Win32](../../out/tests/static-analysis/cppcheck/summary.md)

Прогоны Clang-Tidy и Cppcheck обработали `mainfrm.cpp` и `RibbonHost.cpp` на x64. Сравнение в штатном отчёте завершилось FAIL из-за несовместимого Win32 baseline. Проверка строк патча в сохранённых отчётах не выделила диагностик категории дефектов. [Проверка строк патча](../../out/ribbon-evidence/static-changed-lines.log)
