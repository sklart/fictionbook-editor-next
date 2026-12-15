# FBE Next. Итоговая приёмка 3.0.12

**Приёмочная ревизия `61d720ffa8811b465205fca4560f24537fe32967`.** Отдельная ветка объединяет результаты трёх новых этапов после merge-коммита `2ddef9f8be4a`. Исправление MSHTML Undo включено в эту ревизию. [Интеграционный PR № 78](https://github.com/sklart/fictionbook-editor-next/pull/78), [принятый PR № 76](https://github.com/sklart/fictionbook-editor-next/pull/76).

## Выполненные работы

- [CI/CD Final Integration 2.1](ci-cd-final-integration-2.1.ru.md). Слияние № 76 выполнено с сохранением обоих родителей. Расхождение в длительности PVS исправлено по исходным меткам. Подтверждена маршрутизация Weblate для допустимых PR. Реальный Hosted Pilot выполняется отдельно.
- [Dependency Security Hardening 1.0](dependency-security-hardening-1.0.ru.md). Добавлены инвентаризация, реестр неполного охвата и отдельная продуктовая оценка. Pin библиотек продукта сохранён, в том числе OpenJPEG с исправлением 91d08b11a727. Из инструментов разработки обновлён PVS-Studio Setup до 8.02.113575.2409 с отдельным закреплением хешей двух C++-бинарников. Новых закрытых advisory нет. Три записи Hunspell и HEIF/HEVC сохраняют открытый статус.
- [PVS-Studio C++ Optimization 1.0](pvs-studio-cpp-optimization-1.0.ru.md). Группы анализа сохраняют кратность команд, диагностические результаты и причины отказов. Первый облачный прогон остановился на проверке лицензии. После добавления секрета проверка наличия лицензии прошла, затем сработала проверка версии официального установщика. Новый pin подтверждён подписью и хешами. Лицензированный FBV прошёл 2/2 за 11,63 с анализа, без V006. Полный PVS запущен с тем же движком на дереве тех же исходников. [Первый запуск с секретом](https://github.com/sklart/fictionbook-editor-next/actions/runs/49504949594), [новый полный запуск](https://github.com/sklart/fictionbook-editor-next/actions/runs/49506560065), [отдельный контроль FBV](https://github.com/sklart/fictionbook-editor-next/actions/runs/49529563520), [совпадение дерева исходников](evidence/release-3.0.12-final-acceptance/pvs-input-equivalence.json).
- [Engineering Quality 3.0](engineering-quality-3.0.ru.md). Проверены 17 диагностик Clang-Tidy и 43 диагностики Cppcheck. Исправлена запись MSHTML Undo, возникавшая при открытии на Windows 7. Проверки File Close и пользовательского Undo/Redo прошли с отдельной локальной сборкой на двух ОС.

Комбинация v143/14.44 и Win32 сохранена. Изменения касаются отчётности, управления PVS и инициализации истории документа. Библиотеки продукта, COM-контракты и код упаковки совпадают с принятыми исходниками `2ddef9f8be4a`.

## Проверки точной ревизии

| Контур | Доказательство |
| --- | --- |
| FAST | PASS. [Fast Checks](https://github.com/sklart/fictionbook-editor-next/actions/runs/49501698794) |
| STANDARD | PASS. [PR Build и Description Clipboard](https://github.com/sklart/fictionbook-editor-next/actions/runs/49501698697) |
| FULL, ASan, Release Gate | PASS, включая ASan 175/175 и итоговый gate. [Build FULL](https://github.com/sklart/fictionbook-editor-next/actions/runs/49501718948), [ASan](https://github.com/sklart/fictionbook-editor-next/actions/runs/49501718948/artifacts/16872624477), [Release Gate](https://github.com/sklart/fictionbook-editor-next/actions/runs/49501718948/job/152493296586) |
| UBSan и предрелизный P0 | PASS, 175/175 и 25/25 соответственно. [Build FULL](https://github.com/sklart/fictionbook-editor-next/actions/runs/49501718948) |
| PVS JavaScript, Community Runtime и Description Clipboard | PASS, включая шаг PVS JavaScript regressions in MSHTML. [Community Runtime](https://github.com/sklart/fictionbook-editor-next/actions/runs/49501718948/job/152474533700), [Build FULL](https://github.com/sklart/fictionbook-editor-next/actions/runs/49501718948) |
| Coverage Full | PASS, 183/183. [Code Coverage](https://github.com/sklart/fictionbook-editor-next/actions/runs/49501734131), [счётчики и время](evidence/release-3.0.12-final-acceptance/coverage.json) |
| Clang-Tidy и Cppcheck | [Static Code Analysis](https://github.com/sklart/fictionbook-editor-next/actions/runs/49501734510), [251/251 Clang-Tidy](evidence/release-3.0.12-final-acceptance/clang-tidy-review.json), [251/251 Cppcheck и разбор отличий](evidence/release-3.0.12-final-acceptance/cppcheck-review.json) |
| Localization | PASS. [Localization Checks](https://github.com/sklart/fictionbook-editor-next/actions/runs/49501698612) |
| OSV | [Строгий результат](https://github.com/sklart/fictionbook-editor-next/actions/runs/49501689912), [неизменённый исходный артефакт](https://github.com/sklart/fictionbook-editor-next/actions/runs/49501689912/artifacts/16860386634) |

Отдельное сравнение с принятым merge подтвердило идентичность дерева `runtime` и содержимого всех 763 отслеживаемых файлов JavaScript и HTML. Дополнительное доказательство на приёмочном SHA дают нативные регрессии в MSHTML. [Сверка JavaScript](evidence/release-3.0.12-final-acceptance/javascript.json).

Строгий OSV сохранил FAIL, код 2 и Canary PASS. Первичная оценка потребовала пересмотра после правки Undo. Проверка 14 PDB точного архива символов подтвердила PCRE2-16 и deflate/inflate как положительные контроли. Символы PCRE2-32 и затронутые gzip отсутствуют. Повторная продуктовая оценка на проверенном дереве сохранила два решения NOT AFFECTED, три UNDER INVESTIGATION и шесть пробелов автоматизированного охвата. Итог оценки — REVIEW_REQUIRED. [Оценка продукта](evidence/release-3.0.12-final-acceptance/product-security.json), [проверка символов](evidence/release-3.0.12-final-acceptance/production-symbols.json).

[Сводка обязательных заданий, артефактов и счётчиков](evidence/release-3.0.12-final-acceptance/ci-final.json). Повторный запуск строгого OSV подтвердил совпадение входов продукта с обновлённым реестром. Итог оценки остался REVIEW_REQUIRED, строгий сканер сохранил FAIL с кодом 2, канарейка прошла. [Артефакт повторной оценки](https://github.com/sklart/fictionbook-editor-next/actions/runs/49530047655/artifacts/16874330048), [хеши результатов](evidence/release-3.0.12-final-acceptance/osv-hosted-confirmation.json).

## Сравнительные измерения

| Показатель | Этап 2.1 | Приёмочная ревизия |
| --- | ---: | ---: |
| FULL, длительность | 2 ч 49 мин 12 с | 2 ч 41 мин 27 с |
| STANDARD, длительность | 1 ч 34 мин 37 с | 1 ч 34 мин 33 с |
| Архив редактора STANDARD, байты | 52 653 706 | 52 656 440 |
| Итоговый архив Actions, байты | 152 833 102 | 152 743 674 |

Сравнение основано на независимых hosted runner. [Исходные задания, размеры и времена](evidence/release-3.0.12-final-acceptance/timings.json).

Coverage Full выполнил 183 сценария на обеих ревизиях. Итоговый прогон занял 6 000,85 с против 4 342,61 с. На сборку ушло 1 100,03 с против 740,37 с. Прогоны работали на разных hosted runner, поэтому разница описывает наблюдаемое время заданий. [Два отчёта Coverage](evidence/release-3.0.12-final-acceptance/coverage.json).

## Итоговый пакет Windows 7

Production-архив приёмочного SHA создан заданием Package. В архиве сохранены Portable ZIP, Setup, пакет символов и файл SHA256SUMS.txt. [Архив](https://github.com/sklart/fictionbook-editor-next/actions/runs/49501718948/artifacts/16871352718), [исходные бинарники и манифесты](https://github.com/sklart/fictionbook-editor-next/actions/runs/49501718948/artifacts/16871146182).

**PASS на Windows 7 SP1 x64.** В гостевой системе подтверждены хеши файлов из Portable ZIP и установленных FBE и FBV, чистая установка, обновление с официальной версии 3.0.11 и удаление с сохранением пользовательских настроек и шаблона. FBE и FBV запущены. Пройдены 63 утверждения XML Search, нативное редактирование и повторное открытие FB2, запуск штатного JScript, циклы FB2/EPUB и FB3, русская орфография и сценарий File Close с Undo/Redo. Для обеих Shell DLL проверены эскиз и свойства FB2, а обе разрядности клиента подтвердили WIC 1 fallback. Windows 7 SP1 x86 имеет статус NOT TESTED. Все доступные гостевые системы Windows 7 имеют разрядность x64. [Проверки, хеши и размеры](evidence/release-3.0.12-final-acceptance/windows7.json).

В контрольном пакете master те же проверки подтвердили установку, сохранение настроек и шаблона, работу с FB2/FB3/EPUB, обе Shell DLL и WIC 1. File Close воспроизвёл прежнюю запись Undo. SHA-256 всех трёх файлов итогового пакета совпали с манифестом, строгий аудит PE прошёл для 14 файлов. Хеши Shell DLL также сверены с журналом задания Package. [Отрицательный контроль](evidence/release-3.0.12-final-acceptance/windows7-master-control.json), [хеши Shell в CI](evidence/release-3.0.12-final-acceptance/package-job-shell.json).

Отдельный штатный тест Hunspell прошёл на хосте с точными данными словарей Portable. SHA-256 всех восьми файлов совпали с compiled-артефактом. Проверены четыре языка, включая английский и русский, варианты Unicode-апострофа, подсказки, аффиксы и сохранение пользовательского словаря. Предыдущие два сбоя штатной обёртки остаются в отчёте этапа безопасности. [Проверка точного комплекта словарей](evidence/release-3.0.12-final-acceptance/dictionary-smoke.json).

## Контроль версии и публикации

В репозитории уже существует исторический релиз v3.0.12, опубликованный 27 ноября 2026 года для коммита 15ea10263cf8. Данный комплект 3.0.12 проходит отдельную проверку в Actions. Проверяемый комплект идентифицируется отдельным SHA и архивом Actions. [Исторический релиз](https://github.com/sklart/fictionbook-editor-next/releases/tag/v3.0.12).

## Решения перед публикацией

- Подтвердить решение по трём открытым advisory Hunspell и HEIF/HEVC. Для закрытия записей нужны опубликованная граница исправления, доказанная применимость или отдельно принятое решение о риске. [Оценка безопасности](evidence/release-3.0.12-final-acceptance/product-security.json).
- Для полноценного PVS использовать закреплённые версии и передать сопровождающим анализатор точные диагностические данные двух последовательных V006. После исправления повторить все 251 команду с нулём V006. [Измерения и входы PVS](pvs-studio-cpp-optimization-1.0.ru.md).
- Сохранить привязку решения о публикации к SHA `61d720ffa8811b465205fca4560f24537fe32967` и SHA-256 всех трёх файлов. Версию будущей официальной публикации согласовать отдельно с учётом уже существующего 3.0.12. [Манифест кандидата](evidence/release-3.0.12-final-acceptance/windows7.json).

## Передача владельцу

[Интеграция № 78](https://github.com/sklart/fictionbook-editor-next/pull/78), [Безопасность № 79](https://github.com/sklart/fictionbook-editor-next/pull/79), [PVS-Studio № 80](https://github.com/sklart/fictionbook-editor-next/pull/80), [Engineering Quality № 81](https://github.com/sklart/fictionbook-editor-next/pull/81).
