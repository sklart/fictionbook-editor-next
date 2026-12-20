# Third-Party Dependencies Update 3.0 — FBE Next

**Итоговый статус: `ACCEPTED WITH DOCUMENTED LIMITATIONS`.**

Рабочая ветка `codex/third-party-dependencies-3.0`. Ревизия проверенного продукта `ca0b64c7b76b87808d9fda98f520baa53a1f393c`. Исправление процедуры упаковки CI `4b98e4c5ad3ba46313ae28e4cfa7a2667fc578e7` не меняет исходники продукта, ресурсы, зависимости или состав пакета. Ревизия интеграции с актуальным master `1f9206475f76bf962be0274a0d6def5b224c437f`. Дата 20 декабря 2026 года. Разделы 1–7 фиксируют результаты до синхронизации, раздел 8 — адресную приёмку после интеграции PR №86.

## 1. Итог по шести предупреждениям

| Компонент | Закрепление | Последний стабильный выпуск | Статус |
| --- | --- | --- | --- |
| PCRE2 | `10.50` / `0553d50c83f3862d5100518110f83ff7f7fe3e49` | 10.50 | `UpToDate` |
| OSV-Scanner | 2.8.0 | 2.8.0 | `UpToDate` |
| Tracy source + tools | 0.15.1 | 0.15.1 | `UpToDate` |
| LLVM Clang-Tidy | 23.1.7 | 23.1.8 | `UpdateBlocked`: нет официального Windows x64-пакета |
| LLVM UBSan/Coverage | 23.1.7 и совпадающий i386 compiler-rt | 23.1.8 | `UpdateBlocked`: нет официального Windows x64-пакета |
| OpenJPEG | `d33cbecc148d3affcdf403211fddc2cc5d442379` | v2.5.4 | `ReviewedPin` |

Официальные источники: [PCRE2](https://github.com/PCRE2Project/pcre2/releases/tag/pcre2-10.50), [OSV-Scanner](https://github.com/google/osv-scanner/releases/tag/v2.8.0), [Tracy](https://github.com/wolfpld/tracy/releases/tag/v0.15.1), [LLVM](https://github.com/llvm/llvm-project/releases/tag/llvmorg-23.1.8), [OpenJPEG v2.5.4](https://github.com/uclouvain/openjpeg/releases/tag/v2.5.4).

Контроль монитора шести компонентов на `6c0971a9dbd2` дал код 0 и 3 актуальных версии, 2 блокировки и 1 проверенное закрепление; CI [50619388415](https://github.com/sklart/fictionbook-editor-next/actions/runs/50619388415), повторная проверка `ca0b64c7b76b` также PASS [50620292604](https://github.com/sklart/fictionbook-editor-next/actions/runs/50620292604).

## 2. PCRE2 10.50

Субмодуль обновлён с `6f9d7c1373262c541324a16a358785b33ef116cf`; вложенный SLJIT закреплён на `23d64b71b8f5fa51d774a01459770f7e1b68d371`. Штатная CMake-сборка v143 / 14.44.35207 успешно конфигурирует статическую библиотеку PCRE2-16. `PCRE2_SUPPORT_UNICODE=ON`, `PCRE2_SUPPORT_JIT=ON`, `PCRE2_LINK_SIZE=2`, 8- и 32-битные библиотеки выключены. Изменять CMake-интеграцию не потребовалось. Лицензия SLJIT включена в независимые layout и package manifest.

### Применимость двенадцати исправлений безопасности

Оценка относится к прежнему 10.49 и конфигурации FBE Win32. В 10.50 все перечисленные исправления уже включены официальным тегом. У части дефектов есть дополнительные условия достижимости; отсутствие эксплуатируемости на FBE требует более глубокого доказательства, чем проверка наличия API.

| Бюллетень | Оценка для FBE 10.49 |
| --- | --- |
| [GHSA-xp6h-2mfg-88g9](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-xp6h-2mfg-88g9) | Возможен в JIT при вложенной рекурсии с аргументами захваченных групп и possessive-итерациях; JIT используется редактором. |
| [GHSA-vr8p-cpfq-gccg](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-vr8p-cpfq-gccg) | Связан с последовательностью `pcre2_substitute` и `pcre2_substring_list_get`. FBE применяет собственную подстановку и читает ovector. Эти вызовы в исходниках продукта отсутствуют. |
| [GHSA-pf7j-2p4h-chjw](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-pf7j-2p4h-chjw) | Дефект DFA-поиска `\\X` при частичной UTF-валидации. DFA API в редакторе отсутствует. |
| [GHSA-9j6p-q2hq-x8g6](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-9j6p-q2hq-x8g6) | Бюллетень описывает DFA при ненулевом смещении после невалидного UTF. Upstream PR №1132 затрагивает также интерпретатор `pcre2_match()` при `^` в multiline и `NEWLINE_ANY`/`NEWLINE_ANYCRLF`. PR №1133 ограничен DFA. Применимость к FBE уточнена ниже. |
| [GHSA-mpcf-fc95-ww6h](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-mpcf-fc95-ww6h) | Переполнение при выгрузке списка захватов в 32-битном процессе. FBE получает захваты из ovector, проблемный API отсутствует. |
| [GHSA-33wj-pvmj-x8j8](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-33wj-pvmj-x8j8) | Потенциально относится к Win32-компилятору выражений с `PCRE2_AUTO_CALLOUT`. Дефект требует исключительно большого шаблона, практическая достижимость в редакторе не доказана. |
| [GHSA-q9x7-hgmq-fm6m](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-q9x7-hgmq-fm6m) | Возможен в JIT при possessive диапазонном повторе обратной ссылки. Есть отдельный регрессионный случай. |
| [GHSA-v3wh-xwxv-7vgr](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-v3wh-xwxv-7vgr) | Потенциально относится к Win32 UTF-16 при очень больших регистронезависимых Unicode-классах. Практическая достижимость не доказана. |
| [GHSA-q7wc-m69v-h7mm](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-q7wc-m69v-h7mm) | Потенциально относится к Win32-компиляции больших списков захватов с множеством одинаковых имён. PCRE2 допускает `(?J)`. |
| [GHSA-x6g7-56qr-5xwv](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-x6g7-56qr-5xwv) | Вариант огромных строковых callout требует 64-битного процесса; вариант расширенных классов применим практически к 8-битной библиотеке на Win32. Редактор поставляется с PCRE2-16 Win32; x64 FBShell PCRE2 не использует. |
| [GHSA-46fg-xrp3-pq67](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-46fg-xrp3-pq67) | JIT с группой `{0}` и повторениями соседних групп. При используемой ширине 16 и link size 2 условия повреждения отличаются от 8-битного PoC. Затронутый режим JIT присутствует. |
| [GHSA-x6q9-rrjj-fq64](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-x6q9-rrjj-fq64) | Крайняя итерация утверждения `{65535,}`. Для PCRE2-16 с link size 2 компилятор отклоняет чрезмерный размер; этот вариант повреждения относится к другим конфигурациям. |

#### Уточнение GHSA-9j6p-q2hq-x8g6

- [PR upstream №1132](https://github.com/PCRE2Project/pcre2/pull/1132), коммит `5827ef5d69ed272ffccbbf615d6be994dfb1a710`, ограничивает проверку предыдущего символа при multiline `^` границей проверенного UTF. Изменены и обычный интерпретатор, и DFA. Авторы отдельно отметили различие поведения JIT в пограничном случае. Поэтому исходное утверждение, что вся область исправлений ограничена DFA, было неполным.
- [PR upstream №1133](https://github.com/PCRE2Project/pcre2/pull/1133), коммит `931785d3c6e62a59df92a5aacfa12867721058e4`, ограничивает проверенным UTF обратный просмотр для `\b`, `\B` и вложенных lookbehind в DFA. В собственном коде FBE вызовов `pcre2_dfa_match()` нет, используется `pcre2_match()` с возможным JIT.
- FBE «Код» использует `PCRE2_UTF`, при multiline также `PCRE2_MULTILINE` и `PCRE2_NEWLINE_ANYCRLF`, а поиск может начинаться с ненулевого смещения. Поэтому исправление №1132 релевантно используемому API и режиму. В штатном пути `XmlSearch::BuildSnapshot()` строго декодирует весь UTF-8 через `MB_ERR_INVALID_CHARS`, возвращает ошибку для невалидного входа и передаёт неизменяемый UTF-16 снимок. В «Дизайне» обход начинается с нуля и PCRE2 проверяет UTF до повторного использования результатов валидации. Практическая достижимость чтения за границами на прежней 10.49 в этих штатных путях не установлена. Вывод не распространяется автоматически на любые возможные сторонние вызовы или патологические входы.
- Оба полных SHA исправлений подтверждены как предки закреплённого тега PCRE2 10.50. Исправление доступно на Win32 и x64, отдельный backport не требуется. Официальный [бюллетень](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-9j6p-q2hq-x8g6) считает 10.50 исправленной версией. Уточнение не изменяет строгую общую оценку OSV.

Дополнительно опубликован [GHSA-rfj8-xwmg-p66r](https://github.com/PCRE2Project/pcre2/security/advisories/GHSA-rfj8-xwmg-p66r), относящийся к 10.44–10.46. Прежняя 10.49 находится за пределами затронутых версий.

В `pcre2-match-loop-smoke.cpp` проверяются оба движка по точным диапазонам и числу захватов: отрицательные Unicode-свойства и символьные классы, рекурсия, альтернативы, possessive-квантификаторы, группы с `(*ACCEPT)` и possessive-обратные ссылки. Callout с `PCRE2_ERROR_CALLOUT` продолжает возвращать ожидаемый FBE код. Значения между внутренним диапазоном и `PCRE2_ERROR_CALLOUT_MAX` нормализуются, допустимый пользовательский код сохраняется. Проверки отмены до поиска, во время backtracking, при фоновом счётчике и с лимитом совпадений прошли в реальном XML-сценарии. Отдельно собрана сама PCRE2-16 под ASan (MSVC 14.44) и UBSan (clang-cl + LLD 23.1.7, matching i386 compiler-rt). Оба расширенных smoke-теста PASS, наличие ссылок на `__asan_*` и `__ubsan_handle_*` подтверждено в статических библиотеках. UBSan при компоновке диагностической пробы выдаёт LNK4217 на импортированные символы UCRT; выполнение без ошибок санитайзера. JIT-generated machine code не покрыт инструментированием компилятора.

Сопоставимое A/B: один MSVC 14.44/v143, одинаковый benchmark Win32 Release и настройки PCRE2-16. 10.49 собрана отдельно с исходным SLJIT `de0259c7aaf36aa40cba8014f3fad3edde9307f9`. Пять чередующихся пар замеров после завершения локальных сборок и выключения тестовой VM. Медианы в миллисекундах:

| Сценарий | Режим | 10.49 | 10.50 | Изменение |
| --- | --- | ---: | ---: | ---: |
| find-all-large | без кеша | 2078,376 | 2160,083 | +3,93% |
| find-all-large | кеш | 2069,467 | 2186,759 | +5,67% |
| find-all-large | кеш/JIT | 2057,054 | 2131,901 | +3,64% |
| repeat-single | кеш/JIT | 0,031 | 0,029 | −6,45% |
| groups | кеш/JIT | 0,042 | 0,040 | −4,76% |
| complex | кеш/JIT | 0,040 | 0,039 | −2,50% |

Число совпадений во всех десяти прогонах одинаково (100000 на большой выборке). Замедление на 3,6–5,7% в сценарии массового поиска принято владельцем как документированное ограничение PCRE2 10.50. Остальные замеры имеют субмиллисекундный масштаб; изменению на несколько микросекунд нельзя приписывать гарантированное ускорение. Сохраняется 10.50 для получения исправлений безопасности. Полные исходные CSV и сводка `pcre2-ab-idle.csv`, `pcre2-ab-idle-summary.json`.

## 3. OSV-Scanner 2.8.0

Windows AMD64, SHA-256 `ab2fb619a98d3288f99d275e4076054abf70d0acdc79b27a88c083533d2aed47`. Сверено с digest релиза и фактически скачанным файлом. [Официальный выпуск](https://github.com/google/osv-scanner/releases/tag/v2.8.0).

Две версии сканера проверены на одной ревизии `e68346afca6995489ea8ddb69c5eb756d7722b65` с одинаковыми gitlink и npm lockfile. Canary PASS, строгий код завершения 2 в обоих случаях. Сопоставление имени компонента, версии, SHA, состояния и списка advisory не выявило различий. Проверено 84 компонента, 3 с advisory; 6 обязательных компонентов без достаточного машинного охвата; ошибок сканера 0. Существующий строгий выход сохранён.

- Hunspell — OSV-2022-882.
- libheif — OSV-2020-2308, OSV-2023-1129.
- zlib — CVE-2026-85091. Исторический анализ фиксировал отсутствие проблемных gz API, однако решение было привязано к предыдущим входам продукта. Текущий `product-assessment.json` сохраняет `REVIEW_REQUIRED`.
- Неидентифицированные snapshots: Scintilla, WTL, UPX, LunaSVG, PlutoVG и NSIS UAC fork. Их неполный охват нельзя считать результатом проверки безопасности.

Обе версии сформировали CycloneDX 1.7 с 76 компонентами npm. Новый универсальный `cyclonedx-1` поддерживает развивающуюся схему; upstream обновил extractors osv-scalibr, метаданные и воспроизводимость SBOM. На текущем npm-наборе прироста числа компонентов нет. SARIF 2.1.0 сформирован с кодом 0 на основном lockfile и кодом 1 на canary, четыре правила уязвимостей попали в результат. В данном репозитории workflow публикует JSON/Markdown-артефакты, интеграция загрузки SARIF в Code Scanning отсутствует. Security CI [50619387315](https://github.com/sklart/fictionbook-editor-next/actions/runs/50619387315) закономерно завершился FAIL с указанными остаточными причинами, canary PASS.

## 4. Tracy 0.15.1

- Windows tools SHA-256 `1fd17683dc6b3abe9fab5c61fb9a65d1b752ba642eab4c47fa4096bac9ef6443`.
- Source archive SHA-256 `a76f40ad734dcbf1f0fcb9b010b20be7aa61799ccd1f0cfd9204d741055625a4`.
- Клиент и CLI согласованы по версии 0.15.1. Отдельный Win32-зонд с реальным клиентом, localhost capture и csvexport проверил последовательность размера памяти `0 → 74565 → 0`, наличие зоны, запись и повторное чтение `.tracy` без временных файлов.
- `TRACY_ONLY_LOCALHOST`, `TRACY_NO_BROADCAST` и существующий Win32-контур сохранены. Production layout не содержит диагностический клиент. Пакет `windows-0.15.1.zip` имеет имя без архитектуры. Монитор честно показывает `Unknown` для этого имени; `tracy-capture.exe`, `tracy-csvexport.exe` и `tracy-profiler.exe` проверены по PE Machine `0x8664` (x64). Полный workload профилировщика [Engineering Quality performance](https://github.com/sklart/fictionbook-editor-next/actions/runs/50619386839) PASS. На Win32 записано 9 трасс (тексты 1, 5 и 10 MiB по три повтора), дополнительно сохранена одна трасса Win32-зонда. `fbe-tracy.json` подтверждает версию 0.15.1 и `publishable=false`. Обычная Release-сборка и сравнительные измерения того же корпуса также PASS.

## 5. LLVM и OpenJPEG

Официальные метаданные 23.1.8 содержат Windows `aarch64-pc-windows-msvc` архивы, x64 Windows binary отсутствует. Закрепление 23.1.7, SHA архива, исходники compiler-rt и проверка воспроизводимого i386 receipt сохранены. Linux x64 и Windows ARM64 не удовлетворяют требованию Windows x64. При появлении x64 Windows-пакета монитор автоматически возобновит оценку совместимости. На локальном хосте matching i386 runtime 23.1.7 успешно собран с VC 14.44.35207, SDK 10.0.26100.0, CMake 3.31.6-msvc6, Ninja 1.12.1. Две независимые сборки по одному рецепту на одном локальном пути дали идентичные SHA-256 всех трёх runtime-библиотек. Контрольная coverage-проба EXE/DLL со всеми согласованными инструментами PASS; результат export JSON содержит 3 функции, а production отказал переименованному coverage EXE без манифеста.

OpenJPEG: `git merge-base --is-ancestor` подтвердил наличие исправления `91d08b11a72764f6d199f32fa0c1b1abd4edc2ad` в локальном pin и его отсутствие в peeled SHA тега `v2.5.4` — `6c4a29b00211eb0430fa0e5e890f1ce5c80f409f`. Реестр ReviewedPin содержит точные SHA и тег с причиной сохранения. Смена любого из трёх значений возобновляет проверку. Защита от downgrade и OSV остались независимыми.

## 6. Мониторинг и CI

`UpdateBlocked` и `ReviewedPin` — первичные статусы и отдельные счётчики Summary. Проверка Windows-архитектур учитывает x86, x64, ARM64 и Unknown, исключает файлы метаданных из списка бинарных пакетов. Ошибка сети или отсутствие стабильных метаданных остаётся `Error`. Код 2 при `-FailOnUpdate` используется для доступного обновления/ручной проверки, код 1 — для ошибок. Подтверждённые блокировки и закрепления остаются видимыми, но не порождают повторные предупреждения. Контракты монитора включены в validate и scheduled workflow; Win32 Tracy smoke — в workflow производительности.

Проверены 24 синтетических сценария pipeline обновления, 27 случаев выбора CI-контуров, контракты кешей санитайзеров, дедупликации release pipeline, Summary и JSON. PCRE2 cache key хеширует исходное дерево и рецепт сборки, диагностический cache key зависит от проверенного toolchain lock. Повторная Win32 Release-сборка на `ca0b64c7b76b` подтверждает точный PCRE2, image stack и editor-runtime cache hit. Хеши FBV, FBEConvertCLI, Scintilla, Lexilla сохранились. Хеш FBE.exe изменился при пересборке из-за штатного `buildstamp.c` (дата и время компиляции); полную побайтовую воспроизводимость утверждать нельзя. Build provenance выпущен для новой точной ревизии, независимые Core и Portable verification подтверждены.

## 7. Приёмка

- Windows 11 Pro x64, build 26300 — Win32 Release v143 со строгими предупреждениями PASS, PCRE2 smoke, wrapper, replace, cache, match-loop PASS, Design preset fixtures PASS, пять runtime Design/Source сценариев PASS, Search Engine 2.0 — 63 проверки portable и 63 installed PASS в изолированных профилях, повтор на `ca0b64c7b76b` также PASS (оба профиля).
- Windows 7 SP1 x64 (`6.1.7601`, реальная VM) — на `6c0971a9dbd2` XML-63 PASS, FBV window PASS, PCRE2 Win32 regression PASS; SHA пяти гостевых бинарников совпали с хешами готового portable-пакета. Повторная проверка точного пакета `ca0b64c7b76b` — PASS: 63 XML-утверждения, FBV, PCRE2-проба и пять совпавших SHA-256. Гостевой FBE.exe: `82CE6C31BB0BE3BC9F06B30AB3370920BFE334A538A0E4358238286CB172126A`. Виртуальная машина штатно выключена.
- Дополнительный локальный Full-only `test-portable-gui-state.ps1` на неактивном рабочем столе Windows 11 завершился отказом на последнем сценарии `portable-scripts-reload`: GDI 271 → 277 за три перезагрузки (тест требует `after <= before`). Остальные утверждения этого сценария — стабильность команд плагинов, принятие валидного сценария и отклонение обоих невалидных — PASS. Тот же тест на сохранённом portable `61d720ffa881` с PCRE2 10.49 дал идентичный отчёт 271 → 277, остальные утверждения PASS. SHA-256 исходного FBE.exe `E25179DD682B25CEC4F8A149FFD7A36C5134C03790CD92A712279E1DDFD2D85A`; код сценария и `mainfrm.cpp` идентичны исходной ревизии задачи `2f2793db9`. Это воспроизводимый предшествующий отказ на данном хосте, связанный с GUI/GDI; исправление вне обновления зависимостей. Логи обоих запусков сохранены.
- FBE.sln поддерживает Win32. Поставляемая x64 часть — `FBShell.dll`; сборка v143 и x64 loader smoke PASS, Win7 PE imports PASS как для x64 shell, так и для Win32 Release. x64-редактор не вводился.
- На финальной ревизии локальные controlled canary Clang-Tidy 23.1.7 и Cppcheck 2.23.0 — PASS. Единица трансляции `RegexBackendPcre2.cpp`: Clang-Tidy 62 диагностики, Cppcheck 61, ошибок инфраструктуры 0. Сверка существующих baseline: 2 прежних дефекта `bugprone-narrowing-conversions` и 3 прежних `uninitvar` в `atlimage.h`; новых потенциальных дефектов по этому контуру нет. По одной новой диагностике в `RegexPcre2CodeCache.h` — style (`modernize-use-nullptr`) и maintainability (`useStlAlgorithm`). Baseline не ослаблялся. GitHub Cppcheck по FBE (ревизия `6c0971a9dbd2`, тот же C++ код) — PASS, 175 единиц трансляции, 4089 диагностик, 0 ошибок инфраструктуры, 75 ранее учтённых потенциальных дефектов и 0 новых. 43 новых диагностики непроблемных категорий остаются в отчёте. GitHub Clang-Tidy по FBE — PASS инфраструктуры, 175 единиц трансляции, 3807 диагностик, 378 потенциальных дефектов нормальной уверенности, из них 12 новых относительно существующего baseline. Все 12 — `bugprone-narrowing-conversions` при передаче позиционных/цветовых значений в Win32/Scintilla (`FBEview.cpp`, `SearchReplace.h`, `mainfrm.cpp`, `RuntimeTestXmlSearch.inl`, `XmlSearch.cpp`, `SourceEditorControl.cpp`). Сверка точных исходников показала их идентичность базовой ревизии задачи `2f2793db9df7`; C++-код этих файлов при обновлении зависимостей не менялся. Диагностики не скрыты и baseline не обновлялся.
- Обнаруженный исходный lint-блокер Full — три повторных объявления `var` в скрипте «Ф. И. О. + правка инициалов». Точечное исправление `ca0b64c7b76b`, только повторные объявления без изменения поведения. ESLint, fingerprint, JScript compatibility, PVS JS-регрессии и сверка 580 карточек/индекса PASS. Старый Full и Coverage отменены после запуска проверок новой ревизии.
- В первом полном Build на `ca0b64c7b76b` прошли предшествующие runtime-матрицы и сборочные шаги, включая реальные OLE Clipboard, Search Core, NBSP/Undo, Win32 и x64 shell. Универсальный Full gate остановился на `body-theme-runtime`: Undo восстановил книгу, но Redo toolbar не стал доступен. Тот же сценарий локально прошёл на финальной Release-сборке и дважды на точном CI-бинарнике SHA-256 `8D14100D7CE38B7BE31594EA62B5A51A54DEE3FDFDDFF23CF197C57659D6745D`. Ошибка на hosted runner пока не воспроизводится локально, причина не установлена. В Coverage Full на той же ревизии отдельно подтверждены `release.fbe-body-theme-runtime.1` и `release.search-core-suite.1`, оба завершились кодом 0 и `complete=true`. CI runtime-тест не ослаблялся. После завершения обоих FULL-санитайзеров повторены отказавшие jobs (`attempt=2`) на том же SHA. Повторный Build завершился успешно, включая `body-theme-runtime` и весь `verify-release.ps1 -FullValidation` (job `156240689804`).

| GitHub Actions | Состояние |
| --- | --- |
| [Build Full, включая ASan/UBSan](https://github.com/sklart/fictionbook-editor-next/actions/runs/50620291220) | Первый Build остановился на `body-theme-runtime` (Redo toolbar). Повторный Build / FullValidation PASS. UBSan Full PASS, 175/175, self-test PASS. ASan Full PASS, 175/175, self-test PASS и 6 дополнительных регрессий PASS. Description-paste и community-runtime PASS. Итоговый ручной FULL workflow завершился FAIL вследствие отдельного Package job. Package job остановился на отсутствующей лицензии SLJIT; причина исправлена в следующем CI-коммите. |
| [Coverage Full](https://github.com/sklart/fictionbook-editor-next/actions/runs/50620292567) | PASS: 183 сценария, 59,75% строк, 64,05% функций, 56,36% регионов, 41,76% ветвей; 67 LLVM placeholder mappings. |
| [Статический анализ FBE: Clang-Tidy и Cppcheck](https://github.com/sklart/fictionbook-editor-next/actions/runs/50619387821) | PASS обоих jobs. 12 новых относительно исторического baseline предупреждений Clang-Tidy в неизменённых файлах задокументированы. |
| [Sanitizers Full (до чистки повторных объявлений JScript)](https://github.com/sklart/fictionbook-editor-next/actions/runs/50619387857) | UBSan Full PASS, 175/175. Избыточный ASan на старой ревизии отменён после PASS ASan Full точного финального SHA. |
| [Tracy workload](https://github.com/sklart/fictionbook-editor-next/actions/runs/50619386839) | PASS: Win32-клиент, сохранённые трассы, обычный Release, workload и profile preview |
| [Монитор на исправленной ревизии](https://github.com/sklart/fictionbook-editor-next/actions/runs/50620292604) | PASS, выход 0 |
| [Security на исправленной ревизии](https://github.com/sklart/fictionbook-editor-next/actions/runs/50620271849) | FAIL, выход 2, Canary PASS; известные advisory и неполный охват |

Отдельный Package job на `ca0b64c7b76b` не получил вложенную зависимость PCRE2, поэтому прервался на обязательном файле `pcre2/deps/sljit/LICENSE`. Коммит `4b98e4c5a` добавил инициализацию именно этого вложенного submodule в shallow checkout упаковки и проверку кода возврата Git. Регрессионный контракт unified release pipeline, состав portable, лицензии и Core staging — PASS. Чистая shallow-копия с теми же командами Git получила все 15 обязательных сторонних лицензий из `packaging/layout.json`, включая точный SLJIT `23d64b71b8f5fa51d774a01459770f7e1b68d371` (SHA-256 лицензии `37C7A090FC61388430D63FC97BF8A22FFCE92D3CA2249AAC572CFAF411D3070F`). В [повторном STANDARD CI](https://github.com/sklart/fictionbook-editor-next/actions/runs/50647191791) на `4b98e4c5a` Build и Package завершились PASS. Job [`156307682043`](https://github.com/sklart/fictionbook-editor-next/actions/runs/50647191791/job/156307682043) подтвердил инициализацию лицензий, создание Setup/Portable/Symbols без повторной компиляции, smoke обновления и удаления установщика, независимую проверку архивов и загрузку артефактов. Это закрывает ранее обнаруженный отказ в package checkout.

Артефакты локальной проверки в `out/dependency-update-3`; сырые OSV JSON, отчёты монитора, хеши, CSV benchmark, логи и результаты гостя сохранены отдельно.

## 8. Синхронизация с master и нативным x64

После первоначальной приёмки master обновлён до `584b2704dcad9cc77e63c4279caaefe8f4c70a61`, merge [PR №86](https://github.com/sklart/fictionbook-editor-next/pull/86). Ветка синхронизирована обычным merge `1f9206475f76bf962be0274a0d6def5b224c437f`; наличие PR №86 среди предков подтверждено. Изменения в `.github/workflows/build.yml` объединились с архитектурной матрицей автоматически. В CHANGELOG сохранены оба раздела. В трёх конфликтующих файлах скрипта Ф. И. О. оставлены реализация `restoreTemp` из master и её согласованные метаданные/индекс, поскольку master уже устранил дублирующие объявления. В итоговом сравнении с master отсутствуют изменения в `src`, `FBE.sln`, COM IDL и бинарниках `runtime/Scintilla.dll`, `runtime/Lexilla.dll`. Отличия по 25 файлам ограничивались обновлением зависимостей, их мониторингом, тестами и лицензиями.

Редактор Win32 и нативный x64 получил PCRE2-16 10.50 через архитектурно разделённые CMake/MSBuild каталоги master. Плагины собраны в соответствующих архитектурах. При уточнении анализа GHSA-x6g7-56qr-5xwv теперь существует нативный x64 потребитель PCRE2. Вариант огромных строковых callout требует длины порядка 2^32 UTF-16 code units, тогда как текущий путь компиляции передаёт `CString::GetLength()` (тип int) в `PCRE2_SIZE`. Данный порог не достижим через этот интерфейс. 32-битные арифметические варианты GHSA-33wj-pvmj-x8j8, GHSA-v3wh-xwxv-7vgr, GHSA-mpcf-fc95-ww6h остаются релевантны оценке Win32 с установленными выше условиями. Оба продукта получили все исправления 10.50. Диагностические режимы LLVM/ASan/UBSan/Coverage/Tracy в master по-прежнему явно ограничены Win32.

### Выполнено на объединённой ревизии

- [FAST CI](https://github.com/sklart/fictionbook-editor-next/actions/runs/50651477550) — PASS, validate, lint и documentation. Длительные Build, native-x64, ASan/UBSan и Package jobs в FAST штатно пропущены.
- Адресная локальная проверка контрактов монитора, CI/cache, pipeline дедупликации, Core stage, package layout и лицензий — PASS. Живой строгий монитор: выход 0, те же 3 `UpToDate`, 2 `UpdateBlocked`, 1 `ReviewedPin`.
- [OSV на объединённой ревизии](https://github.com/sklart/fictionbook-editor-next/actions/runs/50651447320) — FAIL с кодом 2, Canary PASS, 84 компонента, 4 ранее зарегистрированных уведомления у 3 зависимостей, новых 0, 6 неполно распознанных, ошибок сканера 0. `REVIEW_REQUIRED`, `productInputsMatch=false` сохранены.
- Win32 Release v143 / 14.44.35207 со строгими предупреждениями — PASS. PCRE2 wrapper, replace, cache, match-loop, все Design presets — PASS. Реальный portable XML Search — 63/63 в изолированном профиле.
- x64 Release v143 / 14.44.35207 со строгими предупреждениями своего кода — PASS. Те же четыре PCRE2-пробы, все Design presets и реальный portable XML Search — PASS (63/63). Сохранены существующие предупреждения поставщиков libheif и PlutoVG, не относящиеся к обновлению PCRE2. Границы MIDL и Plugin API v2 ABI — PASS на Win32 и x64.
- Короткий Win32 capture smoke Tracy 0.15.1 — PASS, сохранена трасса и проверен размер аллокации.
- Отдельная проблема [№92](https://github.com/sklart/fictionbook-editor-next/issues/92) фиксирует воспроизводимый до обновления GDI-отказ холодного полного portable GUI-теста. Для дополнительного адресного сравнения использован уже сформированный тестовый профиль, изолированная копия и только сценарий `portable-scripts-reload`: оба сохранённых бинарника PR №86 `60fe17f74` (Win32/x64) и объединённые Win32/x64 получили идентичный результат `277 → 277`, `result=pass`. Это подтверждает отсутствие ухудшения в данном адресном контуре и не закрывает issue №92.

- Win32 Setup, Portable и Symbols созданы на объединённой ревизии без повторной FullValidation. Core/Integration/Portable, code identity, локальная активация плагинов, независимый `verify-artifacts.ps1` (PE, PDB, значки, SHA-256 и состав) — PASS. Portable ZIP `E1A452C3CAEE8ABF9FACCF0EA4CD83C375442FB0BA4F5E8AE0C96A1F5C645C79`, Setup `9D2031B1EC9416DFE12A184FB5A97475C15AF2571A7DE548E08A9411FAEDCC76`, Symbols ZIP `0DDAA4BC17E6F883CA56EFDEC089FDD45E139E18A0922608D00001CE7B88A114`.

- x64 Setup, Portable и Symbols — PASS тех же независимых проверок, включая разрядность DLL/EXE, соответствие PE/PDB, архитектурные значки, общее shell/MUI и лицензии. Portable ZIP `7FA3BBA42F341DD2D05315F9C78C71AF3DFF2FAE809E24968B9A8850B3C3B775`, Setup `FE4F7245283D036839A98A4929123515C3303CD916B61F2C15507C7C91E3BD0F`, Symbols ZIP `A9EC77D249FE5C5F413DC8794C5A69BC5567369637891749EAD4445C360E40A3`. Шесть локальных артефактов и два SHA256SUMS готовы в `out/artifacts` и `out/x64/artifacts`. Состав установщика проверен независимо от процедуры staging; установка на пользовательскую систему не выполнялась.

### Отложено до предрелизной стадии

По указанию владельца после синхронизации выполняется только FAST, адресная нативная проверка изменённых зависимостей и упаковка. Повторный FullValidation Win32 и x64, ASan Full, UBSan Full, Coverage Full, полные статические анализаторы, расширенный профилировочный workload, повторная матрица ОС и полный installer/migration GUI-контур на объединённой ревизии перенесены на предрелизную стадию. Предыдущие результаты разделов 1–7 и приёмка PR №86 остаются доказательствами для соответствующих SHA, но не заявляются как полный прогон объединённой ревизии.
