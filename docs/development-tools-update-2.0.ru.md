# Инструменты разработки и зависимости FBE Next

| Компонент | Исходная версия | Итоговая версия | Статус | Доказательство |
|---|---|---|---|---|
| Cppcheck | 2.22.0 | 2.23.0 | UPDATED | Две версии прошли контрольные случаи. Полный сравнительный анализ публикуется отдельно. |
| ESLint | 9.39.1 | 10.17.0 | UPDATED | Сохранён охват и набор fingerprints при запуске на одинаковом коде. |
| Node.js в lint CI | 22.x | 22.24.0 | UPDATED | Чистый npm ci с npm 10.9.9, локальный и CI lint на Windows. |
| LLVM для Clang-Tidy | 23.1.7 | 23.1.7 | UP TO DATE | Использует проверенный официальный архив x64. |
| LLVM для UBSan и Coverage | 21.1.8 | 23.1.7 | UPDATED | Собран совпадающий i386 compiler-rt. Штатные пробы UBSan и Coverage прошли локально, итоговый полный прогон фиксируется отдельно. |
| PVS-Studio | 8.02 | 8.02 | BLOCKED | Последняя версия по мониторингу. Для выполнения GitHub Actions требуется секрет `PVS_STUDIO_LICENSE`. |
| OSV-Scanner | 2.7.1 | 2.7.1 | UP TO DATE | Canary успешно выявляет контрольную зависимость. Отчёт проекта сохраняет предупреждения и пробелы инвентаризации. |
| Tracy | 0.15.0 | 0.15.0 | UP TO DATE | Источники и инструменты закреплены согласованными SHA-256. |
| OpenJPEG | `d33cbecc148d` | `d33cbecc148d` | RETAINED | Закреплённый upstream-коммит на семь коммитов впереди последнего тега 2.5.4 и содержит его. |
| NSIS | 3.13 | 3.13 | UP TO DATE | На дату проверки NSIS 3.13 — последний стабильный релиз. |
| 7-Zip | Из образа runner | Из образа runner | RETAINED | Локальная распаковка проверена на 26.06. Повторяемость входов обеспечивают контрольные суммы архивов. |
| Python | 3.12 в инженерных workflow | 3.12 | RETAINED | Сохранена поддерживаемая ветка для существующего диагностического окружения. |
| Visual Studio / MSVC | VS 2022, v143 / 14.44 | VS 2022, v143 / 14.44 | RETAINED | Обычная и инструментированная сборки используют существующую архитектуру Win32 и текущую конфигурацию SDK. |
| Windows runner | windows-2022 | windows-2022 | RETAINED | Сохранена совместимость инструментов CI с VS 2022. |
| GitHub Actions | Плавающие major-теги | Те же ревизии по SHA | UPDATED | Разрешение шести upstream-тегов подтверждено Git. |
| Actionlint | — | 1.7.12 | UPDATED | SHA-256 Windows и Linux подтверждены метаданными официального релиза. |
| UAC-плагин NSIS | Закреплённый снимок | Закреплённый снимок | RETAINED | Нет проверенного тега и однозначной идентичности в OSV. |

Исходные и актуальные версии библиотек, словарей и генераторов приведены в [исходном отчёте](evidence/ci-cd-optimization-2.0/dependencies-baseline.json). Scintilla, Lexilla, PCRE2, Hunspell, WTL, UPX, libheif, libde265, libaom, libwebp, zlib, libarchive, LunaSVG, PlutoVG, словари, Pillow, resvg-py и OxiPNG сохранены после проверки мониторинга. Подключены [точные закрепления Actions](evidence/ci-cd-optimization-2.0/action-pins.json). [Сравнение OpenJPEG](https://github.com/uclouvain/openjpeg/compare/v2.5.4...d33cbecc148d3affcdf403211fddc2cc5d442379) · [NSIS](https://nsis.sourceforge.io/Download) · [7-Zip](https://www.7-zip.org/download.html) · [Образы GitHub](https://github.com/actions/runner-images)

## Cppcheck и ESLint

Установщик Cppcheck 2.23.0 для x64 получен из официального релиза. SHA-256 `538b608bf1db0cea30b08a8b56bdff45ac6e3a434c95418968e5a28fea5ad943`. Authenticode сообщил `NotSigned`. Сборочная проверка распаковывает MSI и CAB в рабочий каталог, затем проверяет `--version`, обнаружение контрольного дефекта и сообщение о недопустимом входе. Набор правил и baseline Cppcheck сохранены. [Cppcheck 2.23.0](https://github.com/cppcheck-opensource/cppcheck/releases/tag/2.23.0)

ESLint 9.39.1 и 10.17.0 дали одинаковый результат на исходном коде. Оба охватили 585 JS-файлов, 72 HTML-файла с 77 блоками и 30 165 диагностик с одинаковыми fingerprints. Расхождение с историческим baseline шло от правок PVS-Studio, существовавших на исходном SHA. Точечные правки убрали случайные повторные объявления, глобальную переменную обхода и зарезервированный в ECMAScript 3 идентификатор. В baseline удалены 36 разобранных устаревших записей. Новых записей принято ноль. После исправлений осталось 30 130 диагностик. `npm audit` сообщил ноль уязвимостей в текущей npm-выборке. [Сравнение ESLint](evidence/ci-cd-optimization-2.0/eslint-comparison.json) · [Руководство по миграции](https://eslint.org/docs/latest/use/migrate-to-10.0.0)

Установщик редактора не зависит от Node.js. Для разработки выбрана одна точная версия в CI и диапазоны поддерживаемых веток 22, 24 и 26 в `package.json`. Уровень ECMAScript встроенных скриптов сохранён. Локально пройдены ESLint, отчёт, fingerprints, извлечение JavaScript из HTML, COM indexed properties и фактический Microsoft JScript. Обе Node.js-регрессии предыдущего этапа PVS включены в FAST, существующие сценарии MSHTML добавлены в FULL. [Выпуск Node.js 22.24.0](https://nodejs.org/uk/blog/release/v22.24.0)

## LLVM x64 и Win32

Официальные Windows x64 tar.zst и MSI LLVM 23.1.7 проверены по опубликованным SHA-256 и спискам файлов. В них присутствуют `clang-cl`, `lld-link`, `llvm-cov`, `llvm-profdata` и runtime x86_64. Требуемые три i386-библиотеки отсутствуют в обоих пакетах и в проверенном Windows x64 установщике LLVM 22.1.8. Сам x64 Clang 23.1.7 компилирует инструментированный объект COFF `0x014c` для `i686-pc-windows-msvc`. 
 
`prepare-ubsan-llvm.ps1` использует общую закреплённую поставку LLVM 23.1.7 для Clang-Tidy, UBSan и Coverage. Скрипт проверяет SHA-256 официального монорепозитория LLVM, извлекает compiler-rt с его CMake-файлами и собирает три цели `clang_rt.ubsan_standalone-i386`, `clang_rt.ubsan_standalone_cxx-i386` и `clang_rt.profile-i386`. Хост — x64 Clang, компилятор использует интерфейс clang-cl, архиватор — llvm-lib, генератор — Ninja из VS 2022. Целевой SDK и версия VC Tools записываются с версиями LLVM, CMake и Ninja и SHA-256 каждого результата. Вариант NMake с GNU-интерфейсом остановился на несовместимом вызове архиватора. Вариант Ninja с интерфейсом clang-cl собрал три библиотеки без изменений upstream. [Релиз LLVM](https://github.com/llvm/llvm-project/releases/tag/llvmorg-23.1.7)

Чистая локальная подготовка, включая распаковку LLVM, заняла 116,3 с. Проверка и повторное использование заняли 1,1 с на той же системе. Фиксированный путь сборки и `/Brepro` дали одинаковый SHA-256 всех трёх библиотек в двух независимых пересборках на одной машине. Проверка побайтового совпадения между разными абсолютными путями и образами runner не проводилась. Контрольный Coverage собрал независимые профили EXE и DLL, объединил их и сформировал отчёт. Проверка упаковки отвергла переименованный инструментированный EXE. Контрольный UBSan подтвердил штатное выполнение и диагностику overflow, shift, alignment, null и несовпадающей сигнатуры, включая классификацию сообщения при нулевом exit code.

Для сравнения ImageImport A/B и исторического сценария на 32-разрядном хосте сохранён LLVM 21.1.8 с прежними официальными пакетами. Production Release по-прежнему компилируется обычным v143. При обновлении LLVM закрепите два upstream-архива в `tools/quality/toolchain.json`, выполните обе штатные пробы, Focused и FULL UBSan и сравните Coverage на одном каталоге тестов. При проверке новых архивов учитывайте подпись или аттестацию upstream, если она доступна. Для текущей миграции применена сверка SHA-256 из метаданных официальных релизов. Независимая проверка подписи LLVM не выполнялась.

[Манифест локальной сборки и повторной проверки](evidence/ci-cd-optimization-2.0/llvm-i386-reproducibility.json) · [Инвентаризация зависимостей итогового кандидата](evidence/ci-cd-optimization-2.0/dependencies-final.json)
