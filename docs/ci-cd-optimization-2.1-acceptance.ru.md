# FBE Next. CI/CD Optimization 2.1

Функциональный код зафиксирован в `1009b30271a63067787fe8744db9206c23437b88`. Итоговый граф проверен на `f53f1331169a6aefd1b58be8ee1cb234c391a3b9`. Черновой [PR № 76](https://github.com/sklart/fictionbook-editor-next/pull/76) направлен в `master`. Отчёт [этапа 2.0](ci-cd-optimization-2.0-acceptance.ru.md) сохраняет результаты предыдущей ревизии.

## Интеграция

Merge-коммит `c076ab3e2bf8b7d502c0ef311a6605139d897e9a` имеет два родителя, `eb18831f165fc5e8f15d82a8e0080c23cbd03ca5` и `e6c5e8be5575bb7980d61c00ac0f48bc8ad15d03`. Общий предок — `2d4ef2ba19e8981d868d251618e3fa7d4300513d`. История обеих веток сохранена. Разрешение восьми конфликтов сохранило закреплённые версии зависимостей, публичный COM-контракт и исходные Win32 runtime DLL. Проверенная релизная сборка использовала v143 и Visual C++ 14.44.35207.

Итоговый каталог содержит 344 идентификатора и 364 команды. Две регрессии XML и три сценария PVS JavaScript/MSHTML исполняются в Community Runtime. Для прежних идентификаторов сохранены команды, оснастка, таймауты и изоляция. Локальные XML-прогоны дали 63 утверждения нативного теста и 9 проверок счётчиков, истории и жизненного цикла. Проведены проверки встроенных Script Cards для всех 579 карточек. [Сверка интеграции](evidence/ci-cd-optimization-2.1/master-integration.json), [сверка каталога](evidence/ci-cd-optimization-2.1/test-migration.json).

Проверка Weblate на PR прошла вместе с заданием `synchronized-for-master`. Безопасный контур проверяет допустимые локализационные изменения относительно доверенного классификатора базовой ветки и повторно проверяет дерево слияния. При изменениях генераторов, ресурсов и общих функций работает STANDARD. [Localization checks](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447329284).

| Конфликт | Решение |
| --- | --- |
| `.github/workflows/build.yml` | В Community Runtime сохранены оба набора проверок, отчёты XML и закрепление Actions на SHA. |
| Карточка «Циклическое изменение регистра» | Отпечаток пересчитан по объединённому скрипту с одной декларацией `s`. |
| Карточка разделения слипшихся строк стихотворения | Сохранены метаданные карточки и пересчитан отпечаток объединённого скрипта. |
| JScript разделения слипшихся строк | Отдельная переменная для соседнего абзаца, одна декларация `ratio` и синтаксис Microsoft JScript. |
| `runtime/Scripts/script-cards.index.json` | Штатный генератор пересобрал индекс 579 карточек из исходников и внешних карточек. |
| Проверка Shell Import Drop | Явные `/Fo` и `/OUT`, библиотеки после `/link`, строгие предупреждения сохранены. |
| Проверка версий EPUB ABI | Явные выходные файлы компилятора, флаг `/Zc:wchar_t-` согласован с DLL, публичный тип функции сохранён. |
| Матрица предрелизного импорта EPUB | Для отказа требуются код 5, диагностика и отсутствие FB2. Успешный результат разбирается как FictionBook XML. |

## Регрессионные проверки

Отказ импорта в трёх EPUB-сценариях требует конкретного кода 5, соответствующей входу диагностики и отсутствия созданного FB2. Успешный импорт проверяется разбором FictionBook XML и наличием обеих глав. Санитайзеры учитывают только подтверждённые отказы экземпляров инструментированного `FBEConvertCLI.exe` в конкретном успешном сценарии. ASan и UBSan подтвердили четыре отказа для диагностических копий, один для сценария пакетного преобразования и 26 для предрелизной матрицы импорта. Отсутствие результата, неожиданные коды и диагностические ошибки по-прежнему приводят к отказу.

EPUB ABI V1–V6 использует оснастку экспорта, включая кириллицу. Ручной выбор ABI без предшествующего экспорта завершился в `scope` до начала сборки с точным сообщением о недостающем сценарии. Локальные Win32-проверки импортера, пакетного интерфейса и Shell Drop прошли. [Выбор семи допущенных сценариев](https://github.com/sklart/fictionbook-editor-next/actions/runs/49411542086), [отрицательный выбор ABI](https://github.com/sklart/fictionbook-editor-next/actions/runs/49406793371).

Первый FULL и PR STANDARD остановились в Search Core. Унаследованный тест выбирал регулярный поиск через признак Design, а XML Engine 2.0 использует отдельный режим. При открытии окно дополнительно восстанавливало настройки XML из профиля. Тест теперь явно выбирает режим совместимости Scintilla и проверяет его вместе с прежним поиском и сохранением запроса при многострочном выделении. Нативно прошли сценарии жизненного цикла окна, совпадений нулевой длины, XML Engine 2.0 и весь Search Core. [Отказ первого FULL](https://github.com/sklart/fictionbook-editor-next/actions/runs/49408465020), [повторный FULL](https://github.com/sklart/fictionbook-editor-next/actions/runs/49415809062).


Во втором FULL сборка, релизные архивы, Community Runtime, Description Clipboard и UBSan завершились успешно. ASan выполнил 175 запусков, три завершились ошибкой. BODY Theme проверил Undo, но кнопка Redo не стала доступной. FB2 Operations не уложился в 90 секунд на локализованной раскладке. UI Defects завершил 40 циклов меню и вошёл в восстановление на 287-й секунде при бюджете 300 с. В отчётах трёх случаев отсутствуют стеки AddressSanitizer. Общий gate завершился ошибкой, публикация пропущена. Исходный отказ и повтор с прежними лимитами сохранены в доказательствах. [Предшествующий FULL](https://github.com/sklart/fictionbook-editor-next/actions/runs/49415809062), [выборочный повтор](https://github.com/sklart/fictionbook-editor-next/actions/runs/49442902309).


Точечный повтор подтвердил в ASan оба таймаута, а BODY Theme и две остальные UI-оснастки прошли. UBSan прошёл эти пять запусков с прежними лимитами. Изолированный замер ASan проверил все 24 диалога локализации за 102,73 с. В двух hosted-прогонах 40 циклов UI завершились к 273-й и 287-й секунде. Локально переход от восстановления до закрытия занимал ещё около 19 с. Лимит ASan для процесса локализации составляет 150 с, для стресс-проверки меню — 360 с. Весь локальный сценарий FB2 с уточнённым лимитом прошёл, включая 12 локалей, повторное открытие и пакетные операции. В обычной сборке и UBSan действуют прежние пределы. Проверки диалогов, все 40 циклов, критерии Redo, коды завершения и общий предел рабочей задачи сохранены. На контрольном SHA оба санитайзера прошли по пять целевых запусков. В режиме DIAGNOSTIC эти запуски образуют выборку из полного каталога. [Подтверждённый повтор](https://github.com/sklart/fictionbook-editor-next/actions/runs/49442902309), [проверка исправления](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447324133).

Изменение обхода дочерних секций в Fb3Import.cpp сохраняет порядок заголовка, эпиграфов, аннотации и вложенных секций. Исходник совпадает с версией входящей рабочей ветки. Нативно прошли импорт, drop, правка, сохранение, повторное открытие и экспорт в Portable и установленном редакторе. Отдельный сценарий подтвердил эквивалентность пакетного импорта FB3 в GUI и CLI. Сохранены авторство и история четырёх затронутых JScript. Сверены версии 1.5, 1.23, 3.5 и 1.03, SHA-256 исходных байтов, метаданные карточек и индекс. Сценарии PVS JavaScript в Microsoft JScript прошли в Community Runtime. [Исходники, карточки и журналы](evidence/ci-cd-optimization-2.1/static-analysis.json).

## Безопасность и зависимости

OSV-Scanner подтвердил обнаружение уязвимой контрольной оснастки. Строгий результат OSV — `FAIL`, код 2. Проверено 83 позиции, обнаружено пять известных предупреждений по четырём библиотекам и шесть обязательных компонентов без подтверждённого охвата. Новых предупреждений и ошибок сканера нет. Независимый npm audit по lockfile итогового SHA проверил 76 зависимостей и не сообщил уязвимостей. [Запуск OSV](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447329293), [разбор](evidence/ci-cd-optimization-2.1/security-triage.json).

| Запись | Применимость в FBE |
| --- | --- |
| OSV-2022-882 | Открыта. `Hunspell_suggest` обрабатывает слова из документа с установленными словарями. В коде присутствуют путь n-грамм и затронутая проверка суффикса. Подтверждённой границы исправления нет. |
| OSV-2020-2308 | Открыта. FBE принимает HEIF, а libheif использует статический libde265 1.1.3. Границы предупреждения OSV для libheif ещё требуется сопоставить с отдельным pin декодера. |
| OSV-2023-1129 | Открыта. В закреплённую ревизию входят изменения композиции overlay. Для исходного предупреждения отсутствует опубликованная привязка к закрывающему коммиту. |
| OSV-2026-343 | NOT AFFECTED для Win32 Release. Сборка включает PCRE2-16. Аудит публичных символов подтвердил `pcre2_compile_16` и отсутствие `pcre2_compile_32`. |
| CVE-2026-85091 | NOT AFFECTED для Win32 Release. В публичных символах 11 проверенных PDB отсутствуют `gzopen` и `gzwrite`. Потребители сжатия используют `deflate` и `inflate`. Решение следует пересмотреть при добавлении gzip API или изменении поставки zlib. |

Идентичность Scintilla, WTL, UPX, LunaSVG, PlutoVG и форка NSIS UAC сверена по точным Git-деревьям и ранее проверенным исходникам или архивам. Все шесть остаются в категории неполного охвата OSV. Исходный UAC 0.2.4c и локальный Unicode-форк учитываются раздельно. [Инвентаризация](evidence/ci-cd-optimization-2.1/dependency-identity.json), [символы Win32 Release](evidence/ci-cd-optimization-2.1/security-pdb-symbols.json).

Мониторинг обновлений вернул код 2 по контракту ручной проверки OpenJPEG. Pin `d33cbecc148d` на семь коммитов впереди `v2.5.4` и включает исправление декодера `91d08b11a727`. Переход на тег убрал бы это исправление. В Win32 Release подтверждён API декодирования. Выбор версий оставлен прежним. [Проверка обновлений](https://github.com/sklart/fictionbook-editor-next/actions/runs/49432961925).


## Изменения этапа 2.1

- Интеграция объединила изменения master в настройках Weblate, поиске по XML, нативных тестах и отчётах о безопасности. Все восемь конфликтов перечислены с решениями в машиночитаемом отчёте. [Merge-коммит](https://github.com/sklart/fictionbook-editor-next/commit/c076ab3e2bf8b7d502c0ef311a6605139d897e9a), [решения по конфликтам](evidence/ci-cd-optimization-2.1/master-integration.json).
- Изменения после интеграции затронули `.github/workflows/build.yml`, `.github/workflows/coverage.yml`, штатные регрессии EPUB и XML поиска, общий декодер миниатюр и проект FBV Win32 Release. [Сравнение с коммитом интеграции](https://github.com/sklart/fictionbook-editor-next/compare/c076ab3e2bf8b7d502c0ef311a6605139d897e9a...f53f1331169a6aefd1b58be8ee1cb234c391a3b9).
- ПО для Windows 7 зафиксировано на функциональной ревизии. Далее отдельные правки добавили проверку передачи PR-артефакта, короткий путь NSIS в PR и измеренные лимиты двух сценариев ASan. [Релизная ревизия](https://github.com/sklart/fictionbook-editor-next/commit/1009b30271a63067787fe8744db9206c23437b88), [ревизия PR](https://github.com/sklart/fictionbook-editor-next/commit/7ae57a76c755716036d2958a45e3f8bf4c37ce89).

## Архитектура и история workflow

В ветке 15 файлов workflow, включая 10 с собственными триггерами и пять reusable. Объём YAML в интегрированном master составлял 2969 строк и 144 079 байт. В ветке до объединения было 2011 строк и 97 682 байта, после проверки PR-артефакта — 2263 строки и 110 748 байт. Отдельная локализация сохраняет проверку синхронизации, а повторяемые контуры сборки и проверок используют reusable-задания. PR запускает Build STANDARD и отдельные ASan/UBSan. Ручной FULL выполняет собственный обязательный набор на явно указанный SHA. FAST продолжает давать независимый ранний результат в PR. Упаковка следует за сборкой и берёт её идентифицированный артефакт; Description Clipboard в PR получает отдельный артефакт редактора. Архив исключает PDB, файлы компоновщика, валидатор, пакетный конвертер и Shell DLL. До передачи проверяются хеши FBE, Scintilla и Lexilla из Common Core и Runtime Build Provenance. Получатель проверяет SHA извлечённой ветки слияния и повторно вычисляет три хеша.

Содержимое `master` и исторические записи GitHub учитываются раздельно. После будущего слияния следует подтвердить штатную ручную диспетчеризацию новых пользовательских входов на default branch. В default branch 14 определений, из них 10 пользовательских и четыре reusable. GitHub API показывает 32 регистрации. 16 отсутствуют в обеих ветках и остаются в API со статусом active. История запусков сохранена. [Архитектура CI/CD](ci-cd-architecture.ru.md), [аудит регистрации](evidence/ci-cd-optimization-2.1/workflow-history.json).


Первый PR нашёл расхождение между прямым вызовом NSIS и штатной сборкой установщика, которая передаёт три проверенных SHA-256. После перехода на штатную сборку NSIS зафиксировал ограничение длины пути до существующей карточки. Короткий каталог runner уменьшил максимальную длину полного имени с 262 до 196 символов. Состав входа и сценарий установки сохранены. [Разбор двух отказов](evidence/ci-cd-optimization-2.1/pr-installer-scope.json).

В реальном PR короткий путь NSIS отработал успешно. Архив редактора содержит 2662 файла и занимает 52 653 714 байт. Проверка не обнаружила отладочных и промежуточных файлов или лишних исполняемых модулей. В PR upload занял 7 с, download — 4 с. Полный `compiled` на том же дереве занимал 111 703 110 байт, upload занял 12 с, download — 5 с. PR-архив меньше на 52,86%. Время передачи — по одному наблюдению, пропускная способность сети не контролировалась. Description Clipboard подтвердил метаданные и восстановление буфера. SHA-256 реально использованного FBE совпал с Build Provenance. [Сборка PR](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447329357), [протокол передачи](evidence/ci-cd-optimization-2.1/pr-artifact-comparison.json).

## Производительность

| Показатель | Исходное состояние | Этап 2.0 | Этап 2.1 | Изменение |
| --- | ---: | ---: | ---: | --- |
| STANDARD, наблюдаемое время | 93:00 | 84:33 | 80:15 для полного PR STANDARD | NOT COMPARABLE между ручным STANDARD и PR с различными наборами тестов |
| STANDARD, минуты runner | 147,17 | 139,75 | 79,93 по завершённым заданиям PR | NOT COMPARABLE без совпадающего успешного набора |
| Артефакты STANDARD, байт | 263 733 478 | 263 757 169 | 53 972 603 суммарно на PR, включая 52 653 714 для редактора | Уменьшение измеряется отдельно от суммарного объёма workflow |
| FAST на PR, настенное время | NOT MEASURED | NOT MEASURED | 85 с, диапазон 78–87 с, 4 запуска | Замер на одинаковом типе события |
| FAST на PR, минуты runner | NOT MEASURED | NOT MEASURED | 1,79, диапазон 1,78–1,87, 4 запуска | Замер на одинаковом типе события |
| Холодный и тёплый hosted STANDARD | NOT MEASURED | NOT MEASURED для холодного | Все четыре кэша восстановлены в наблюдавшихся прогонах | Нет сопоставимой холодной пары. Локальные измерения отдельных кэшей ниже |
| Coverage Full | LLVM 21.1.8, 183/183 | LLVM 23.1.7, 183/183 | LLVM 23.1.7, 183/183 на итоговом SHA | Состав полного контура сохранён. Исторический и текущий полный wall time не используется для вывода о скорости компилятора |
| Cppcheck Full, локальная пара | 2.22.0 | 2.23.0 | 280,33 / 267,62 с для 251 команды | На этой машине разница 12,71 с. Один полный прогон каждой версии |

Фазы успешного Coverage Full на интеграционной ревизии заняли 1221,74 с для сборки и 5281,96 с для сценариев. Подготовка отчёта заняла 47,82 с, включая 43,26 с на объединение 656 профилей редактора. Все сценарии дали 4,45 ГБ сырых профилей. Запись профилей входит во время сценариев. Отдельный хронометраж записи имеет статус NOT MEASURED. [Coverage Full](https://github.com/sklart/fictionbook-editor-next/actions/runs/49415806643), [этапы и метрики](evidence/ci-cd-optimization-2.1/coverage-performance.json).

На контрольной ревизии в трёх измеряемых Release-повторах после одного прогрева медианы операции «открыть, сохранить, закрыть» составили 6,62, 15,56 и 32,11 с для 1, 5 и 10 МиБ. На промежуточной ревизии с тем же образом runner и моделью процессора медианы составили 7,10, 15,76 и 32,34 с. Исторический профиль этапа 2.0 использовал другую модель процессора. Сравнение абсолютных результатов с этапом 2.0 имеет статус NOT COMPARABLE. [Замеры Release и Profile Preview](evidence/ci-cd-optimization-2.1/release-benchmark-baseline.json).

[Замеры CI/CD](evidence/ci-cd-optimization-2.1/ci-performance-comparison.json), [передача состояния редактора](evidence/ci-cd-optimization-2.1/pr-artifact-comparison.json).

На одной машине Cppcheck 2.22.0 и 2.23.0 обработали по 251 единице трансляции из одной базы команд Win32 Release. Полные прогоны дали 280,33 и 267,62 с соответственно. В короткой чередующейся серии из четырёх замеров медианы для девяти файлов составили 12,59 и 13,27 с. Полный анализ 2.23.0 дал 4685 замечаний против 4723, без новых записей уровня error относительно парного локального прогона 2.22.0. Сравнение исторических 20:23 и 29:19 с локальными абсолютными временами имеет статус NOT COMPARABLE. Данные не подтверждают замедление на всех конфигурациях.

В локальном повторе на уже подготовленных входах `--cppcheck-build-dir` сохранил отпечатки диагностик и сократил стадию анализатора с 32,39 с до 3,10 и 1,06 с для двух прогретых запусков. В полный CI этот кэш пока не включён. Для переноса требуется проверка инвалидации входов и времени с учётом обязательной препроцессорной стадии. Анализ по-прежнему использует штатный Win32-фронтенд и четыре независимых потока на единицах трансляции. [Измерения Cppcheck](evidence/ci-cd-optimization-2.1/cppcheck-performance.json), [руководство Cppcheck](https://cppcheck.sourceforge.io/manual.html#cppcheck-build-folder).

У исторических LLVM Full совпали 547 исходных путей. На общем множестве Line coverage изменилось с 60,27288% до 60,23352%, Function coverage — с 64,39479% до 64,46153%, Branch coverage — с 42,23580% до 42,10852%. Три выпавших заголовка давали суммарно 59 непокрытых строк и по одному непокрытому `ProcessWindowMessage`. Эти три группы есть в dump llvm-cov 21.1.8 и отсутствуют в dump 23.1.7. Заголовки и фильтр отчёта между историческими ревизиями совпадают. Результат указывает на изменение отображения инстанцированных обработчиков WTL в компиляторе и отчёте. [Пересчёт по файлам](evidence/ci-cd-optimization-2.1/coverage-file-comparison.json).

Локальная конфигурация i386 compiler-rt воспроизвела опубликованные SHA-256 трёх библиотек с LLVM 23.1.7, MSVC 14.44.35207, SDK 10.0.26100.0 и прежним рецептом. Проверки инструментированного EXE и DLL прошли. Совпадение относится к зафиксированному рецепту и конфигурации сборки. [Исходное доказательство воспроизводимости](evidence/ci-cd-optimization-2.0/llvm-i386-reproducibility.json).

Первый замер Selected выполнил пять одинаковых рабочих сценариев на обеих версиях. Общая длительность составила 1927,61 и 1918,64 с. Результат NOT COMPARABLE для скорости LLVM из-за отказа Search Core, разных моделей процессоров и отсутствия повторов. В четырёх одинаковых сценариях сырые профили с LLVM 23.1.7 занимали около одной девятой объёма LLVM 21.1.8 при том же количестве файлов. Для следующего замера добавлен необязательный `paired_comparison`, который запускает те же явные идентификаторы второй версией на том же runner. Второй компилятор получает прогретые общие зависимости и собственную пересборку инструментированных объектов. [Исходные прогоны](evidence/ci-cd-optimization-2.1/coverage-performance.json), [парный запуск](https://github.com/sklart/fictionbook-editor-next/actions/runs/49415811853).


В обратном порядке обе версии завершили все шесть сценариев на одном AMD EPYC 7763 с образом runner 20261207.389.1. Сырые профили сократились с 9,17 до 1,02 ГБ, на 88,91%. Время сценариев составило 1166,92 с на LLVM 21.1.8 и 1150,61 с на LLVM 23.1.7. Построение отчёта заняло 10,75 и 14,06 с соответственно. Время подготовки инструментированных бинарников зависит от порядка прогрева общих зависимостей. Эти измерения подтверждают экономию диска и работоспособность LLVM 23.1.7. Изменение общего времени исторического FULL по ним не объясняется. [Парный прогон в обратном порядке](https://github.com/sklart/fictionbook-editor-next/actions/runs/49428308008).

Холодная подготовка Scintilla/Lexilla на одной машине заняла 23,96 и 22,16 с, проверка прогретого локального кэша — 0,09 и 0,07 с. Пересборка compiler-rt из заранее проверенных архивов заняла 56,21 с. Две проверки готовых библиотек заняли 2,65 и 0,72 с. Во всех трёх запусках совпали SHA-256 трёх библиотек. Для совокупного времени всего hosted STANDARD холодная пара имеет статус NOT MEASURED. В первых фактических FULL и PR STANDARD все четыре кэша были восстановлены по точным ключам. [Результаты кэшей](evidence/ci-cd-optimization-2.1/cache-comparison.json).

На итоговом SHA Coverage Full завершил все 183 вызова с кодом 0. Сборка заняла 740,37 с, сценарии — 3564,66 с, отчёт — 35,26 с. Собрано 2134 сырых профиля общим объёмом 4,43 ГБ. Образ runner совпал с прежним. Модель процессора и условия выполнения полного прогона независимо не контролировались, поэтому замер подтверждает полноту и фактическую длительность именно этого запуска. [Итоговый Coverage Full](https://github.com/sklart/fictionbook-editor-next/actions/runs/49448784923), [артефакт 16841662623](https://github.com/sklart/fictionbook-editor-next/actions/runs/49448784923/artifacts/16841662623).

## Отдельные инженерные проверки

Лицензированный локальный PVS-Studio C++ прошёл четыре команды компиляции для изменённых файлов FBE, FBShell и FBV. Диагностика V1048 относится к прежнему макросу обработки WM_INITDIALOG. В полном двухпоточном прогоне запланировали 251 команду. Через 3 часа 38 минут 38 секунд запуск достиг 85 начатых единиц. Тринадцать файлов получили V006 после индивидуального лимита в 20 минут. Прогон с неполным охватом остановлен, журналы и промежуточные файлы сохранены. Полный C++-анализ имеет статус BLOCKED. Прежняя попытка с автоматическим числом потоков исчерпала память. Сопоставление полного результата с принятым C++ baseline остаётся открытым. Отдельный интерфейс MSBuild завершился с кодом 128 до анализа. Локальная лицензия работает в CompilerCommandsAnalyzer. [Протокол PVS-Studio](evidence/ci-cd-optimization-2.1/pvs-studio.json), [диагностика V006](https://pvs-studio.com/en/docs/warnings/v006/), [коды интерфейса MSBuild](https://pvs-studio.com/en/docs/manual/0035/).

Полный Clang-Tidy и Cppcheck обработали по 251 команде компиляции без инфраструктурных ошибок. При действующем baseline у Clang-Tidy было 17 новых замечаний, из них 12 с категорией потенциального дефекта и обычной уверенностью. Все 12 относятся к преобразованиям размеров, позиций или цветов в знаковые аргументы Windows. Затронутые исходные файлы совпадают с интегрированным `master`. Проверены ограничения размера Scintilla и типы значений. Изменения baseline и подавлений для приёмки не вносились. Cppcheck добавил четыре предупреждения и 39 замечаний стиля, без новых дефектов обычной уверенности. [Данные анализа](evidence/ci-cd-optimization-2.1/static-analysis.json).

В изолированной Windows 7 SP1 x64 локальный FBE прошёл 63 нативные проверки XML, открыл и сохранил файл после изменения в реальном окне Scintilla, затем повторно открыл тот же файл с сохранённой правкой. Штатный встроенный скрипт очистки подзаголовков выполнился в MSHTML. FBV проверил FB2 с отдельным набором локальных DLL Microsoft. При исходном запуске загрузчик сообщил об отсутствии `MSVCP140.dll`. Промежуточный Win32 FBV унаследовал динамическую CRT-зависимость из `master`. Длинный сценарий File Close дошёл до нативных сохранений и остановился на пустой истории открытия. [Доказательства Windows 7](evidence/ci-cd-optimization-2.1/windows7-smoke.json).


На промежуточной сборке обоих Shell DLL чтение FB2 и извлечение PNG прошли, а активация COM-фабрики WIC завершилась ошибкой. Windows SDK по умолчанию выбирал новую фабрику, которая на Windows 7 SP1 доступна с Platform Update. Исправление повторяет вызов с идентификатором WIC 1 при отсутствии регистрации современной фабрики. Оба штатных клиента получили миниатюру и завершились кодом 0. Win32 FBV использует статическую CRT по аналогии с x64 и проверил штатный FB2 на той же системе без дополнительных DLL. Строгий аудит импортов трёх новых файлов прошёл без предупреждений UCRT. [Microsoft WIC](https://learn.microsoft.com/en-gb/windows/win32/wic/what-s-new-in-wic-for-windows-8-1), [хеши бинарников и журналов](evidence/ci-cd-optimization-2.1/windows7-smoke.json).

Чистая установка, обновление с официальной версии 3.0.11, удаление и сохранение пользовательского шаблона прошли на локальном установщике с исправлениями. Установленные FBE и FBV сверены с хешами релизного stage. Повторный запуск расширенного File Close на предке master дал побайтово тот же отчёт об ошибке MSHTML Undo после второго импорта. Обычное сохранение и повторное открытие FB2 прошли в GUI на исправленной сборке. Архив с функциональной ревизией `1009b30271a63` получен из GitHub Actions. Установщик и Portable ZIP сверены с манифестом SHA-256. В Windows 7 прошли чистая установка, обновление с 3.0.11, удаление, сохранение шаблона, запуск FBE и FBV, сохранение и повторное открытие, XML Search и встроенный скрипт. Клиенты x86 и x64 получили миниатюру и заголовок через `IPropertyStore`. Строгий PE-аудит прошли пять корневых файлов Portable, семь плагинов и обе Shell DLL. [Происхождение архива](https://github.com/sklart/fictionbook-editor-next/actions/runs/49432695152), [протокол Windows 7](evidence/ci-cd-optimization-2.1/windows7-smoke.json).


Пакет итогового SHA f53f1331169a прошёл тот же нативный контур в Windows 7 SP1. FBE и FBV из Portable и после установки совпали с исходным compiled-артефактом. Миниатюра и заголовок через Property Store проверены для двух DLL с SHA-256, указанными в production-установщике. Строгий аудит включил 14 файлов и прошёл без предупреждений. [Итоговый архив 16843304683](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/artifacts/16843304683), [хеши и журналы Windows 7](evidence/ci-cd-optimization-2.1/windows7-smoke.json).

Обязательный gate требует success от десяти заданий. Локальная проверка выражения подтвердила отказ для failure, cancelled и skipped по каждому заданию. Реальный запрос артефакта с чужим SHA завершился ошибкой. Релизные манифесты Stable и Prerelease проверены на временных оснастках. В PR сборка передаёт редактор, а документация, скрипты, санитайзеры и синхронизация Weblate имеют свои статусы. Ручной FULL выполняет собственный обязательный набор. [Матрица release gate и наблюдения](evidence/ci-cd-optimization-2.1/release-gate.json).

На функциональной ревизии 1009b30271a63 единый FULL завершился успешно. ASan и UBSan прошли по 175 запусков. Предрелизная матрица P0 прошла 25 проверок. Build, Package, Community Runtime и Description Clipboard выполнились в том же графе. Обязательный gate завершился с PASS, шаг Publish пропущен в ручном прогоне без релизного тега. [Единый FULL функциональной ревизии](https://github.com/sklart/fictionbook-editor-next/actions/runs/49432695152), [протокол gate и контрольные суммы](evidence/ci-cd-optimization-2.1/release-gate.json).

## Итоговая проверка

GitHub API указывает голову PR. Фактическое дерево синтетического слияния `aab9da235011` совпадает с деревом `f53f1331169a`. Проверки статического анализа и производительности выполнены на функциональной ревизии. Последующие изменения затрагивают оснастку тестов и шаги PR.

| Проверка | SHA | Результат | Доказательство |
| --- | --- | --- | --- |
| Actionlint | `f53f1331169a` | PASS | [матрица](evidence/ci-cd-optimization-2.1/final-validation.json) |
| Контракты CI/CD | `f53f1331169a` | PASS | [матрица](evidence/ci-cd-optimization-2.1/final-validation.json) |
| Классификация изменений | `f53f1331169a` | PASS | [Actions 49447329342](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447329342/job/152211772810) |
| FAST | `f53f1331169a` | PASS | [Actions 49447329342](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447329342/job/152211773308) |
| STANDARD | `f53f1331169a` | PASS | [Actions 49447329357](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447329357/job/152213087703) |
| Единый FULL | `f53f1331169a` | PASS | [Actions 49447319385](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/job/152287967932) |
| DIAGNOSTIC ASan | `f53f1331169a` | PASS | [Actions 49447324133](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447324133/job/152211881565) |
| DIAGNOSTIC UBSan | `f53f1331169a` | PASS | [Actions 49447324133](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447324133/job/152211881706) |
| Win32 Release | `f53f1331169a` | PASS | [Actions 49447319385](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/job/152212866591) |
| Shell Integration x86 | `f53f1331169a` | PASS | [Actions 49447319385](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/job/152212866591) |
| Shell Integration x64 | `f53f1331169a` | PASS | [Actions 49447319385](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/job/152212866591) |
| Проверка содержимого Shell Integration | `f53f1331169a` | PASS | [Actions 49447319385](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/job/152212866591) |
| XML Search Engine 2.0 | `f53f1331169a` | PASS | [Actions 49447319385](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/job/152212866591) |
| Weblate, безопасный контур PR | `f53f1331169a` | PASS | [Actions 49447329284](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447329284/job/152213255348) |
| Community Runtime | `f53f1331169a` | PASS | [Actions 49447319385](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/job/152269708767) |
| Description Clipboard FULL | `f53f1331169a` | PASS | [Actions 49447319385](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/job/152269708887) |
| Description Clipboard PR | `f53f1331169a` | PASS | [Actions 49447329357](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447329357/job/152246495979) |
| ASan Focused | `f53f1331169a` | PASS | [Actions 49447329492](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447329492/job/152211959620) |
| ASan Full | `f53f1331169a` | PASS | [Actions 49447319385](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/job/152211873148) |
| UBSan Focused | `f53f1331169a` | PASS | [Actions 49447329492](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447329492/job/152211959518) |
| UBSan Full | `f53f1331169a` | PASS | [Actions 49447319385](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/job/152211873106) |
| Clang-Tidy по baseline | `1009b30271a6` | PASS | [Actions 49432831099](https://github.com/sklart/fictionbook-editor-next/actions/runs/49432831099/job/152162060394) |
| Cppcheck по baseline | `1009b30271a6` | PASS | [Actions 49432831099](https://github.com/sklart/fictionbook-editor-next/actions/runs/49432831099/job/152162059919) |
| ESLint по baseline | `f53f1331169a` | PASS | [Actions 49447319385](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/job/152211873136) |
| Microsoft JScript | `f53f1331169a` | PASS | [Actions 49447319385](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/job/152211873136) |
| Script Cards | `f53f1331169a` | PASS | [Actions 49447319385](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/job/152211872826) |
| Code Coverage | `f53f1331169a` | PASS | [Actions 49448784923](https://github.com/sklart/fictionbook-editor-next/actions/runs/49448784923/job/152216737346) |
| Performance Benchmarks | `1009b30271a6` | PASS | [Actions 49432830511](https://github.com/sklart/fictionbook-editor-next/actions/runs/49432830511/job/152162058869) |
| Documentation checks | `f53f1331169a` | PASS | [Actions 49447319385](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/job/152211873144) |
| Portable ZIP | `f53f1331169a` | PASS | [Actions 49447319385](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385), [артефакт 16843304683](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/artifacts/16843304683), [протокол](evidence/ci-cd-optimization-2.1/windows7-smoke.json) |
| NSIS Installer | `f53f1331169a` | PASS | [Actions 49447319385](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385), [артефакт 16843304683](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/artifacts/16843304683), [протокол](evidence/ci-cd-optimization-2.1/windows7-smoke.json) |
| NSIS smoke на PR | `f53f1331169a` | PASS | [Actions 49447329357](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447329357/job/152213087703) |
| Чистая установка | `f53f1331169a` | PASS | [Actions 49447319385](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385), [артефакт 16843304683](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/artifacts/16843304683), [протокол](evidence/ci-cd-optimization-2.1/windows7-smoke.json) |
| Обновление с версии 3.0.11 | `f53f1331169a` | PASS | [Actions 49447319385](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385), [артефакт 16843304683](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/artifacts/16843304683), [протокол](evidence/ci-cd-optimization-2.1/windows7-smoke.json) |
| Удаление | `f53f1331169a` | PASS | [Actions 49447319385](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385), [артефакт 16843304683](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/artifacts/16843304683), [протокол](evidence/ci-cd-optimization-2.1/windows7-smoke.json) |
| Сохранение пользовательских данных | `f53f1331169a` | PASS | [Actions 49447319385](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385), [артефакт 16843304683](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/artifacts/16843304683), [протокол](evidence/ci-cd-optimization-2.1/windows7-smoke.json) |
| Build Provenance | `aab9da235011` | PASS | [Actions 49447329357](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447329357), [протокол](evidence/ci-cd-optimization-2.1/pr-artifact-comparison.json) |
| Релизный gate | `f53f1331169a` | PASS | [Actions 49447319385](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/job/152287967932) |
| Publish | `f53f1331169a` | SKIPPED | [Actions 49447319385](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/job/152288003388) |
| OSV Canary | `aab9da235011` | PASS | [Actions 49447329293](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447329293), [артефакт 16837091564](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447329293/artifacts/16837091564), [протокол](evidence/ci-cd-optimization-2.1/security-triage.json) |
| OSV Security, строгий выход | `f53f1331169a` | FAIL | [Actions 49447329293](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447329293/job/152211772645) |
| Dependency Updates по контракту | `1009b30271a6` | PASS BY CONTRACT | [Actions 49432961925](https://github.com/sklart/fictionbook-editor-next/actions/runs/49432961925), [протокол](evidence/ci-cd-optimization-2.1/security-triage.json) |
| Dependency Updates, строгий выход | `1009b30271a6` | FAIL | [Actions 49432961925](https://github.com/sklart/fictionbook-editor-next/actions/runs/49432961925/job/152162513190) |
| PVS-Studio C++ | `39dc4accabec` | BLOCKED | [протокол](evidence/ci-cd-optimization-2.1/pvs-studio.json) |
| Windows 7 PE / импорты | `f53f1331169a` | PASS | [Actions 49447319385](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385), [артефакт 16843304683](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/artifacts/16843304683), [протокол](evidence/ci-cd-optimization-2.1/windows7-smoke.json) |
| Windows 7 SP1 Runtime | `f53f1331169a` | PASS | [Actions 49447319385](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385), [артефакт 16843304683](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/artifacts/16843304683), [протокол](evidence/ci-cd-optimization-2.1/windows7-smoke.json) |

Дата отчёта — 15 декабря 2026 года. Единый FULL на f53f1331169a прошёл ASan 175/175, UBSan 175/175 и предрелизный P0 25/25. Обязательный gate подтвердил успех всех десяти заданий. Настенное время составило 2 ч 49 мин 12 с, суммарное время runner — 413,22 мин. Упаковка использовала артефакт той же сборки. Publish пропущен в ручном прогоне без релизного тега. [Итоговый FULL](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385), [релизный gate](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/job/152287967932), [сводка ASan](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/artifacts/16847400459), [сводка UBSan](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385/artifacts/16842287473).

## Решение о готовности

**CI/CD OPTIMIZATION & DEPENDENCY UPDATE 2.1 — READY TO MERGE WITH DOCUMENTED LIMITATIONS**

| Контур | Решение |
| --- | --- |
| MASTER INTEGRATION 2.1 | ACCEPTED |
| CI/CD OPTIMIZATION 2.1 | ACCEPTED |
| DEVELOPMENT TOOLS & DEPENDENCY UPDATE 2.1 | PARTIALLY ACCEPTED |
| SECURITY TRIAGE 2.1 | PARTIALLY ACCEPTED |
| FINAL RELEASE VALIDATION | ACCEPTED |

Строгий OSV сохранил FAIL с кодом 2. Применимость трёх advisory к поставке остаётся открытой, шесть обязательных компонентов остаются за пределами подтверждённого охвата. Две записи подтверждены как NOT AFFECTED в проверенной Win32 Release. Строгий мониторинг обновлений вернул код 2 для ручного решения по OpenJPEG. Действующий контракт разрешает этот исход после сверки pin и исправления. [Ведомость безопасности и обновлений](evidence/ci-cd-optimization-2.1/security-triage.json).

Полный PVS-Studio C++ имеет статус BLOCKED после повторных V006. Для следующей попытки нужен выделенный лицензированный C++ runner с зафиксированной версией анализатора, той же базой 251 команды и сохранением промежуточных данных для файлов с V006. Итоговый Windows 7 SP1 Runtime и строгий PE-аудит имеют статус PASS. Расширенный File Close отдельно воспроизвёл прежнюю ошибку MSHTML Undo на контрольной сборке предка master. [PVS-Studio C++](evidence/ci-cd-optimization-2.1/pvs-studio.json), [Windows 7 SP1](evidence/ci-cd-optimization-2.1/windows7-smoke.json).

Ускорение исторического STANDARD имеет статус NOT COMPARABLE, совокупное время hosted STANDARD с холодным кэшем — NOT MEASURED. Сохраняются результаты точных замеров FAST, размеров артефактов и парного LLVM. Решение о слиянии требует оценки владельцем проекта оставшихся рисков Hunspell и libheif, неполного охвата OSV и полного C++-анализа. [Машиночитаемое решение](evidence/ci-cd-optimization-2.1/acceptance.json), [полная матрица](evidence/ci-cd-optimization-2.1/final-validation.json).
