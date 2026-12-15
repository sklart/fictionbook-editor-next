# CI/CD Optimization & Dependency Update 2.0

Ветка `ci-cd-optimization-2.0` подготовлена от `2d4ef2ba19e8981d868d251618e3fa7d4300513d`. Последняя правка в коде продукта — `cfb8ebf56b62ab4cd1b457ff8edeac5781d38df6`. Единый итоговый FULL прошёл на `596c27d4071784017dda24d633f8552f8e737009`. Контрольные прогоны на `04c0db0d2efeb980c25acd1fddb200d460534c33` сохранены для сопоставления. Изменения размещены в выделенной ветке. Публикация релиза и создание тегов не выполнялись.

## CI/CD

| До | Решение | После | Обоснование |
|---|---|---|---|
| Build | Перестроен | Build | Тег, расписание и ручной FULL используют один gate. Пакет сохраняет независимую проверку состава и содержимого. |
| AddressSanitizer, UndefinedBehaviorSanitizer | Объединены | Sanitizers | Один пользовательский вход, самостоятельные задания и диагностика по каждому санитайзеру. |
| Check embedded scripts, Documentation checks | Объединены | Fast Checks | Документация остаётся на Linux, фактический Microsoft JScript работает на Windows. |
| RC3 isolated acceptance, RC3 release repair | Мигрированы и удалены из дерева | Build, Sanitizers | Уникальные проверки текущего SHA перенесены в постоянные контуры, старые YAML доступны в истории Git. |
| Static Code Analysis, PVS-Studio Analysis, Code Coverage | Сохранены | Те же workflow | Отдельные инструменты, входы, требования к лицензии и форматы отчётов. |
| Engineering Quality performance, Check third-party security, Check third-party updates | Сохранены | Те же workflow | Разное расписание, назначение и набор артефактов. |

| Показатель | Исходная | CI Optimized | Итоговая |
|---|---:|---:|---:|
| Пользовательские workflow в дереве | 13 | 9 | 9 |
| Технические reusable workflow | 0 | 5 | 5 |
| Файлы YAML | 13 | 14 | 14 |
| Строки YAML | 2 824 | 1 864 | 1 966 |
| Уникальные идентификаторы релизного каталога | 341 | 341 | 341 |
| Команды в релизном каталоге | 359 | 359 | 359 |

Основной объём удалённых определений приходится на два RC3 workflow. Сценарии, требующие текущей сборки, перенесены в Build или его диагностику. Конфигурации ASan и UBSan используют общий пользовательский вход и независимые задания. FAST объединяет статические проверки, документацию и скрипты. Релиз по тегу и ручной FULL используют один обязательный итоговый gate. Передача PR-артефакта ограничена редактором, необходимым отдельной проверке Clipboard. Сравнение каталога подтвердило совпадение команд, идентификаторов, контуров, требований и применимости санитайзеров. У трёх проверок уточнены допустимые коды завершения дочернего CLI. [Архитектура](ci-cd-architecture.ru.md) · [Аудит](ci-cd-optimization-2.0-audit.ru.md) · [Карта переноса](evidence/ci-cd-optimization-2.0/test-migration.json)

Исходный STANDARD и оба исходных Focused завершились успешно. Кандидат CI Optimized с прежними инструментами воспроизвёл рассогласование baseline ESLint после PVS-Studio. Его отдельные Release-сборка, упаковка, Clipboard и оба Focused прошли.

| Замер с прогретым кэшем | Baseline | CI Optimized | Final |
|---|---:|---:|---:|
| Наблюдаемое время STANDARD | 93 мин | 73 мин 20 с | 84 мин 33 с |
| Задание Release build | 85 мин 20 с | 65 мин 33 с | 73 мин 47 с |
| Шаг Win32-компиляции | 11 мин 07 с | 7 мин 57 с | 10 мин 26 с |
| Фактические runner-минуты STANDARD и Focused | 147,17 | 124,70 | 139,75 |
| Артефакты GitHub, байт | 263 733 478 | 263 827 622 | 263 757 169 |

Все три Release build восстановили одинаковые ключи PCRE2, Hunspell, image stack и editor runtime на образе 20261207.389.1. Final завершился успешно. Относительно Baseline в этой выборке время сократилось на 9,1%, runner-минуты на 5,0%. Это ниже ориентиров 25–40% и 20–40%. Состав и время запуска задач различаются. Baseline собирает независимые Focused-прогоны, а CI Optimized содержит отказ ESLint. Цифры не дают отдельной оценки влияния каждого изменения. Контрольные пары для холодного кэша и отдельного PR-артефакта имеют статус NOT MEASURED. Все три ручные выборки прошли через передачу полного скомпилированного комплекта. Его выгрузка заняла 12, 8 и 13 секунд, загрузка пакетом 5, 5 и 8 секунд. Этот замер включает сетевую передачу и работу клиента с артефактом. [Метрики и статусы](evidence/ci-cd-optimization-2.0/ci-run-metrics.json) · [Baseline STANDARD](https://github.com/sklart/fictionbook-editor-next/actions/runs/49312149218) · [CI Optimized](https://github.com/sklart/fictionbook-editor-next/actions/runs/49312539190) · [Final STANDARD](https://github.com/sklart/fictionbook-editor-next/actions/runs/49328591138)

## Инструменты и зависимости

| Компонент | Исходная версия | Итоговая версия | Статус | Обоснование |
|---|---|---|---|---|
| Cppcheck | 2.22.0 | 2.23.0 | UPDATED | Контрольные случаи и полный сравнительный анализ прошли на обеих версиях. |
| ESLint | 9.39.1 | 10.17.0 | UPDATED | Сохранён охват и набор fingerprints при запуске на одинаковом коде. |
| Node.js в lint CI | 22.x | 22.24.0 | UPDATED | Чистый npm ci с npm 10.9.9, локальный и CI lint на Windows. |
| LLVM для Clang-Tidy | 23.1.7 | 23.1.7 | UP TO DATE | Использует проверенный официальный архив x64. |
| LLVM для UBSan и Coverage | 21.1.8 | 23.1.7 | UPDATED | Собран совпадающий i386 compiler-rt. Пробы Win32, UBSan Focused и Coverage Short, Selected и Full прошли. Итоговый FULL UBSan фиксируется отдельно. |
| PVS-Studio | 8.02 | 8.02 | BLOCKED | Последняя версия по мониторингу. Для выполнения GitHub Actions требуется секрет `PVS_STUDIO_LICENSE`. |
| OSV-Scanner | 2.7.1 | 2.7.1 | UP TO DATE | Canary успешно выявляет контрольную зависимость. Отчёт проекта сохраняет предупреждения и пробелы инвентаризации. |
| Tracy | 0.15.0 | 0.15.0 | UP TO DATE | Источники и инструменты закреплены согласованными SHA-256. |
| NSIS | 3.13 | 3.13 | UP TO DATE | На дату проверки NSIS 3.13 — последний стабильный релиз. |
| 7-Zip | Из образа runner | Из образа runner | RETAINED | Локальная распаковка проверена на 26.06. Повторяемость входов обеспечивают контрольные суммы архивов. |
| Python | 3.12 в инженерных workflow | 3.12 | RETAINED | Сохранена поддерживаемая ветка для существующего диагностического окружения. |
| Visual Studio / MSVC | VS 2022, v143 / 14.44 | VS 2022, v143 / 14.44 | RETAINED | Обычная и инструментированная сборки используют существующую архитектуру Win32 и текущую конфигурацию SDK. |
| Windows runner | windows-2022 | windows-2022 | RETAINED | Сохранена совместимость инструментов CI с VS 2022. |
| GitHub Actions | Плавающие major-теги | Те же ревизии по SHA | UPDATED | Разрешение шести upstream-тегов подтверждено Git. |
| Actionlint | — | 1.7.12 | UPDATED | SHA-256 Windows и Linux подтверждены метаданными официального релиза. |
| UAC-плагин NSIS | Закреплённый снимок | Закреплённый снимок | RETAINED | Нет проверенного тега и однозначной идентичности в OSV. |

<details>
<summary>Библиотеки, словари и генераторы</summary>

| Компонент | Исходная версия | Итоговая версия | Статус | Обоснование |
|---|---|---|---|---|
| Scintilla | 5.7.0 | 5.7.0 | UP TO DATE | Мониторинг подтвердил совпадение с актуальным опубликованным закреплением. |
| Lexilla | 5.6.0 | 5.6.0 | UP TO DATE | Мониторинг подтвердил совпадение с актуальным опубликованным закреплением. |
| PCRE2 | 10.49 | 10.49 | UP TO DATE | Мониторинг подтвердил совпадение с актуальным опубликованным закреплением. |
| Hunspell | 1.7.6 | 1.7.6 | UP TO DATE | Мониторинг подтвердил совпадение с актуальным опубликованным закреплением. |
| WTL | 10.0.1 | 10.0.1 | UP TO DATE | Мониторинг подтвердил совпадение с актуальным опубликованным закреплением. |
| UPX | 5.3.1 | 5.3.1 | UP TO DATE | Мониторинг подтвердил совпадение с актуальным опубликованным закреплением. |
| libheif | 1.23.7 | 1.23.7 | UP TO DATE | Мониторинг подтвердил совпадение с актуальным опубликованным закреплением. |
| libde265 | 1.1.3 | 1.1.3 | UP TO DATE | Мониторинг подтвердил совпадение с актуальным опубликованным закреплением. |
| libaom (AOM) | 3.15.3 | 3.15.3 | UP TO DATE | Мониторинг подтвердил совпадение с актуальным опубликованным закреплением. |
| libwebp | 1.6.0 | 1.6.0 | UP TO DATE | Мониторинг подтвердил совпадение с актуальным опубликованным закреплением. |
| OpenJPEG | d33cbecc148d | d33cbecc148d | RETAINED | Закрепление содержит актуальный стабильный тег 2.5.4 и опережает его на семь коммитов. |
| zlib | 1.3.2 | 1.3.2 | UP TO DATE | Мониторинг подтвердил совпадение с актуальным опубликованным закреплением. |
| libarchive | 3.8.11 | 3.8.11 | UP TO DATE | Мониторинг подтвердил совпадение с актуальным опубликованным закреплением. |
| Fluent Pin SVGs | a347af95478f | a347af95478f | UP TO DATE | Мониторинг подтвердил совпадение с актуальным опубликованным закреплением. |
| LunaSVG | 3.5.0 | 3.5.0 | UP TO DATE | Мониторинг подтвердил совпадение с актуальным опубликованным закреплением. |
| PlutoVG (vendored by LunaSVG) | 1.3.3 | 1.3.3 | UP TO DATE | Мониторинг подтвердил совпадение с актуальным опубликованным закреплением. |
| Dictionary en_US | 2026.02.25 | 2026.02.25 | UP TO DATE | Мониторинг подтвердил совпадение с актуальным опубликованным закреплением. |
| Dictionary ru_RU | 1.0.9 | 1.0.9 | UP TO DATE | Мониторинг подтвердил совпадение с актуальным опубликованным закреплением. |
| Dictionary uk_UA | 6.8.6 | 6.8.6 | UP TO DATE | Мониторинг подтвердил совпадение с актуальным опубликованным закреплением. |
| Dictionary de_DE | 20161207+frami20170109 | 20161207+frami20170109 | UP TO DATE | Мониторинг подтвердил совпадение с актуальным опубликованным закреплением. |
| Pillow | 13.0.0 | 13.0.0 | UP TO DATE | Мониторинг подтвердил совпадение с актуальным опубликованным закреплением. |
| resvg-py | 0.5.0 | 0.5.0 | UP TO DATE | Мониторинг подтвердил совпадение с актуальным опубликованным закреплением. |
| OxiPNG | 10.2.1 | 10.2.1 | UP TO DATE | Мониторинг подтвердил совпадение с актуальным опубликованным закреплением. |

</details>

Cppcheck обновлён до 2.23.0. Обе версии прошли полный анализ тех же 250 единиц трансляции. Сравнение дало 4 705 и 4 669 сообщений, 19 появлений и 55 исчезновений. Для правил, уровень которых upstream изменил, сохранена серьёзность в gate проекта. Один новый вывод о диапазоне FB3 и неявное преобразование индекса были устранены переходом на итераторы. Строгая сборка ImportFB3 и регрессия в обычном режиме, ASan и UBSan прошли. Целевые Cppcheck и Clang-Tidy с прежними baseline дали ноль новых серьёзных записей. [Сравнение Cppcheck](evidence/ci-cd-optimization-2.0/cppcheck-comparison.json)

ESLint обновлён до 10.17.0, Node.js закреплён на 22.24.0. До правок JScript обе версии дали одинаковые 30 165 диагностик на одинаковом охвате. Предшествующее рассогласование baseline устранено точечными изменениями и проверкой истории карточек. После исправлений осталось 30 130 диагностик. Прошли `npm ci`, lint, отчёт, fingerprints, Microsoft JScript, Node.js-регрессии PVS и npm audit. [Сравнение ESLint](evidence/ci-cd-optimization-2.0/eslint-comparison.json)

UBSan и Coverage переведены на LLVM 23.1.7 с compiler-rt для i386 из закреплённых исходников LLVM. Две независимые пересборки трёх runtime на одной системе дали одинаковые SHA-256. Контрольные UBSan и Coverage прошли локально и на Windows Server 2022. Новый путь распаковки устранил задержку в системном tar при чтении `.tar.xz` на runner. Для извлечения используется 7-Zip с последующей выборкой нужных путей из несжатого tar. [Детали инструментов](development-tools-update-2.0.ru.md) · [Манифест i386](evidence/ci-cd-optimization-2.0/llvm-i386-reproducibility.json) · [Итоговый мониторинг](evidence/ci-cd-optimization-2.0/dependencies-final.json) · [Сравнение контрольных LLVM-проб](evidence/ci-cd-optimization-2.0/llvm-canary-comparison.json)

### Сопоставление диагностики

| Показатель | Исходный инструмент | Новый инструмент | Изменение |
|---|---:|---:|---:|
| Cppcheck, единицы трансляции | 250 | 250 | 0 |
| Cppcheck, warnings | 1 095 | 1 084 | −11 |
| Cppcheck, errors | 90 | 89 | −1 |
| Cppcheck, серьёзные записи по правилам проекта | 105 | 106 | +1 до правки FB3 |
| Cppcheck, шаг анализа на тех же входах | 20 мин 23 с | 29 мин 19 с | +8 мин 56 с в одной паре |
| ESLint, JS / HTML / встроенные блоки | 585 / 72 / 77 | 585 / 72 / 77 | 0 |
| ESLint, диагностики на одинаковых исходниках | 30 165 | 30 165 | 0 |
| Coverage Full, файлы | 550 | 547 | −3 заголовка с нулевым покрытием |
| Coverage Full, покрытие строк | 60,25% | 60,23% | −0,02 п. п. |
| Coverage Full, покрытие функций | 64,38% | 64,46% | +0,08 п. п. |

[Cppcheck](evidence/ci-cd-optimization-2.0/cppcheck-comparison.json) · [ESLint](evidence/ci-cd-optimization-2.0/eslint-comparison.json) · [Coverage](evidence/ci-cd-optimization-2.0/coverage-comparison.json)

## Приёмка

Единый итоговый FULL завершился успешно. GitHub зафиксировал 2 ч 42 мин 37 с от создания до завершения и 403,47 runner-минуты. [Итоговый FULL](https://github.com/sklart/fictionbook-editor-next/actions/runs/49350899980) · [Общий gate](https://github.com/sklart/fictionbook-editor-next/actions/runs/49350899980/job/151991197209)

| Проверка | Статус и доказательство |
|---|---|
| FAST | PASS на GitHub, включая Script Cards, документацию, локализацию и фактический JScript. [FAST](https://github.com/sklart/fictionbook-editor-next/actions/runs/49341741978) |
| STANDARD | PASS. Нативная сборка и регрессия, ASan/UBSan Focused, Description Clipboard, пакет, ESLint и документация. [STANDARD](https://github.com/sklart/fictionbook-editor-next/actions/runs/49328591138) |
| Проверка YAML и контрактов | PASS. Закреплённый actionlint, выбор контура, кэш, зависимости FULL, шаблоны манифеста обновления и коды выхода мониторинга. Локальная модель условия FULL пропустила единственное состояние, где успешны все десять заданий. Реальные отрицательные пробы отклонили отсутствующий EXE, отсутствующие релизные артефакты и неверный SHA-256 инструмента. [Проверки](evidence/ci-cd-optimization-2.0/test-migration.json) |
| Script Cards | PASS. 579 карточек и индекс актуальны. Исторический аудит восстановлен по SHA из Git, классификация Undo и регрессия правила 67 прошли. |
| ASan FULL | PASS. Выполнены все 175 запусков без отказов. Контрольная проба обнаружения ошибки прошла. [Задание](https://github.com/sklart/fictionbook-editor-next/actions/runs/49350899980/job/151871819307) · [Сводка](https://github.com/sklart/fictionbook-editor-next/actions/runs/49350899980/artifacts/16805209181) |
| UBSan FULL | PASS на LLVM 23.1.7. Выполнены те же 175 запусков без отказов. Контрольная проба прошла, включая обнаружение сообщения при нулевом коде выхода. [Задание](https://github.com/sklart/fictionbook-editor-next/actions/runs/49350899980/job/151871819236) · [Сводка](https://github.com/sklart/fictionbook-editor-next/actions/runs/49350899980/artifacts/16798416627) |
| Release Win32, Shell Integration и упаковка | PASS на итоговом SHA. Нативный FULL и 25 P0-сценариев прошли. Проверены Shell Integration x86/x64, portable ZIP, NSIS, чистая установка, обновление с официальной 3.0.11, удаление, сохранение данных и состав архивов. Хеш установленного FBE.exe совпал при чистой установке и обновлении. Проверка install scopes использовала обёртку регистрации. Реальный диалог повышения прав UAC остался вне автоматизированного сценария. Архив задания занимает 151 618 161 байт при исходных 151 685 712 байтах. [Нативный FULL](https://github.com/sklart/fictionbook-editor-next/actions/runs/49350899980/job/151873337389) · [P0](https://github.com/sklart/fictionbook-editor-next/actions/runs/49350899980/artifacts/16804336285) · [Установочные проверки](https://github.com/sklart/fictionbook-editor-next/actions/runs/49350899980/job/151976218805) · [Артефакт](https://github.com/sklart/fictionbook-editor-next/actions/runs/49350899980/artifacts/16805066319) |
| Description Clipboard | PASS на итоговом SHA. Проверены поле описания, сохранение и повторное открытие FB2, последовательность вставок и восстановление Unicode/HTML в буфере обмена. [Журнал](https://github.com/sklart/fictionbook-editor-next/actions/runs/49350899980/job/151976218776) · [Артефакт](https://github.com/sklart/fictionbook-editor-next/actions/runs/49350899980/artifacts/16805326137) |
| DIAGNOSTIC Release | PASS после исправления проверки ожидаемых кодов дочернего Clipboard worker. Повтор подтвердил темы, Stage3C, UI Automation и Clipboard. [Первый прогон](https://github.com/sklart/fictionbook-editor-next/actions/runs/49315525510) · [Повтор](https://github.com/sklart/fictionbook-editor-next/actions/runs/49322719310) |
| Focused ASan и UBSan | Исходный и реорганизованный контуры прошли. Исходный и итоговый прогон каждого санитайзера выполнил одинаковые 10 запусков тестов без отказов. [Сравнение санитайзеров](evidence/ci-cd-optimization-2.0/sanitizer-comparison.json) [Focused](https://github.com/sklart/fictionbook-editor-next/actions/runs/49327857834) |
| Community Runtime | PASS на итоговом SHA. Прошли Script Cards, история поиска и документов, BODY, Replace All, настройки плагинов и все три сценария PVS-Studio JS/MSHTML. Проверены обе пакетные команды, шесть различных значков при 96, 120, 144 и 192 DPI и стабильное число GDI/USER между циклами. Исходный отказ возник из-за устаревшего ожидания количества пунктов после добавления пакетного импорта и экспорта. [Итоговый журнал](https://github.com/sklart/fictionbook-editor-next/actions/runs/49350899980/job/151976218842) · [Артефакт](https://github.com/sklart/fictionbook-editor-next/actions/runs/49350899980/artifacts/16803239604) · [Точечный повтор](https://github.com/sklart/fictionbook-editor-next/actions/runs/49344716017) |
| Исправления Release-тестов в FULL санитайзеров | Исходный UBSan 21.1.8 выполнил все 175 сценариев с пятью отказами. Три проверки ожидали код CLI 5, но каталог его не перечислял. Ещё два отказа исправлены в тестовом драйвере Shell Drop и harness ABI EPUB. Обе тестовые программы собраны на Win32 Release и UBSan. На ASan и UBSan по четыре исправленных сценария прошли. Пятая проверка требует EPUB, который штатно создаётся предыдущим тестом экспорта. Совместная выборка прошла на обоих санитайзерах, включая ABI v1–v6. В исходном ASan FULL отдельно зафиксированы тайм-ауты локализованного диалога FB2 и UI Defects. В контрольном ASan FULL до исправления оснастки повторился только тайм-аут локализованного FB2, через 90 секунд. В адресном повторе с прежними пределами времени все четыре запуска прошли на обоих санитайзерах, включая три варианта UI Defects. В итоговом полном прогоне оба прежних тайм-аута также отсутствовали. [Повтор GUI](https://github.com/sklart/fictionbook-editor-next/actions/runs/49351902260) Пустая выборка отклонена до сборки. [Исходный полный контур](https://github.com/sklart/fictionbook-editor-next/actions/runs/49315370812) · [Первый выборочный повтор](https://github.com/sklart/fictionbook-editor-next/actions/runs/49340821432) · [EPUB ABI c подготовкой входа](https://github.com/sklart/fictionbook-editor-next/actions/runs/49345695261) · [Отказ пустой выборки](https://github.com/sklart/fictionbook-editor-next/actions/runs/49340827593) |
| Coverage | PASS для Full, Short и Selected. Контрольные независимые профили EXE и DLL объединены локально и в GitHub Actions. В первом Short импорт профиля в установленном режиме вернул 0x80070002. При повторе все 12 сценариев Short прошли. Из набора измеряемых файлов исчезли два заголовка диалогов настроек. На исходном LLVM оба имели ноль покрытых строк и функций. Разница Short по строкам составила −0,085 процентного пункта. В Full обе версии выполнили 183 запуска тестов. Строки 60,25% → 60,23%, функции 64,38% → 64,46%, ветви 42,24% → 42,11%. Три исчезнувших заголовка имели ноль покрытых строк и функций. Сопоставимый Selected прошёл с одинаковым набором из 555 файлов. Разница по строкам составила −0,028 процентного пункта. [Сравнение](evidence/ci-cd-optimization-2.0/coverage-comparison.json) · [Первый Short](https://github.com/sklart/fictionbook-editor-next/actions/runs/49327805452) · [Повтор Short](https://github.com/sklart/fictionbook-editor-next/actions/runs/49334269084) · [Selected](https://github.com/sklart/fictionbook-editor-next/actions/runs/49334276218) · [Full](https://github.com/sklart/fictionbook-editor-next/actions/runs/49327811527) |
| Clang-Tidy и Cppcheck | Cppcheck прошёл сравнение. Итоговый статический анализ включает адаптированный gate. [Static Code Analysis](https://github.com/sklart/fictionbook-editor-next/actions/runs/49321734578) |
| PVS-Studio C++ | BLOCKED. Задание остановилось при отсутствии `PVS_STUDIO_LICENSE`. [PVS-Studio](https://github.com/sklart/fictionbook-editor-next/actions/runs/49315561212) |
| Полный Coverage, время | Задание заняло 79 мин 21 с на LLVM 21.1.8 и 113 мин 46 с на LLVM 23.1.7. От первого теста до вывода сводки прошло 63 мин 49 с и 92 мин 50 с соответственно. Подготовка и контрольная проба заняли 41 и 88 секунд. Основная разница наблюдается при выполнении сценариев и формировании отчёта. Одной пары замеров недостаточно для установления влияния компилятора отдельно от runner. [Тайминг по журналам](evidence/ci-cd-optimization-2.0/coverage-comparison.json) |
| Performance Benchmarks | PASS. По три измерения на текстах 1, 5 и 10 МиБ. Медианы обычного Release составили 7,407, 13,280 и 26,747 с, сценарий Tracy прошёл. [GitHub Actions](https://github.com/sklart/fictionbook-editor-next/actions/runs/49315547654) · [Данные](evidence/ci-cd-optimization-2.0/release-performance.json) |
| OSV | FAIL, код 2. Контрольная проба PASS. Проверено 83 компонента, обнаружено пять исторических записей на четырёх компонентах и ноль новых относительно VEX. Для шести обязательных компонентов не подтверждена идентичность в OSV. [GitHub Actions](https://github.com/sklart/fictionbook-editor-next/actions/runs/49321735471) · [Результат](evidence/ci-cd-optimization-2.0/osv-result.json) |
| Мониторинг обновлений | Проверка прошла по контракту. Код 2 означает ручную проверку OpenJPEG. Его pin уже содержит последний стабильный тег. [GitHub Actions](https://github.com/sklart/fictionbook-editor-next/actions/runs/49317494111) |
| Windows 7 SP1 | Runtime BLOCKED в доступном окружении. Локальная PE-проверка прошла, включая обязательное отклонение отсутствующего файла и DLL с недопустимым импортом. |

Размер portable ZIP изменился с 51 815 536 до 51 815 580 байт, установщика с 43 215 865 до 43 217 233 байт. Суммарный размер portable и установщика вырос на 1 412 байт. Архив символов уменьшился на 73 753 байта. Нативный шаг расширенной регрессии на итоговом SHA занял 91 мин 19 с. Этот замер относится к FULL. [Хеши и размеры архивов](evidence/ci-cd-optimization-2.0/acceptance.json)

Отдельный PR из fork и релиз по реальному тегу не создавались. Условия этих событий проверены контрактами выбора контура, зависимостей задач и разрешений. Самостоятельную диспетчеризацию нового workflow Sanitizers API GitHub пока не принимает на рабочей ветке, поскольку определения нет в default branch. Его reusable ASan и UBSan выполнены через ручной вход Build.

Проверки на разных SHA применимы в оговорённых пределах. Между проверками статического анализа, FAST и релизной диагностики и текущим FULL изменена подготовка LLVM для UBSan и Coverage. После ранних прогонов FULL уточнены метаданные ожидаемых выходов CLI, сборка двух тестовых программ, артефакты Coverage и изолированный вход для выборочного повтора санитайзеров. После полных сравнительных прогонов анализаторов и Coverage в коде продукта изменился только обход FB3. Затронутый компонент проверен в строгой Win32 Release-сборке, двумя анализаторами и существующей регрессией в трёх режимах. Параметры Release, код редактора и Shell Integration сохранились. Для сравнения Cppcheck используются одинаковые C++ исходники и список компиляционных входов. Отчёт Performance сохраняет отдельный SHA, образ runner и хеш Release EXE.

### Совместимость с новым master

Во время испытаний в `master` вошли XML Search Engine 2.0 и Weblate Integration 1.0. SHA `master` на момент последней сверки — `e6c5e8be5575bb7980d61c00ac0f48bc8ad15d03`. Пробное объединение с итоговой ревизией в изолированном хранилище Git выявило восемь конфликтов. Они затрагивают Build, скрипт и данные Script Cards, а также тесты Shell Drop и EPUB. В новом master добавлены две XML-регрессии в Community Runtime, их запуск потребуется сохранить при согласовании Build. Weblate добавил собственный `.github/workflows/localization.yml`. Текущие результаты относятся к рабочей ветке от `2d4ef2ba1`. Совместная ревизия с новым master требует собственной проверки. [Пути конфликтов](evidence/ci-cd-optimization-2.0/test-migration.json) · [Новый master на момент сверки](https://github.com/sklart/fictionbook-editor-next/commit/e6c5e8be5575bb7980d61c00ac0f48bc8ad15d03)

[Машиночитаемая приёмка и перечень коммитов](evidence/ci-cd-optimization-2.0/acceptance.json) · [История изменений проверяемой ревизии](https://github.com/sklart/fictionbook-editor-next/compare/2d4ef2ba19e8981d868d251618e3fa7d4300513d...596c27d4071784017dda24d633f8552f8e737009)

**CI/CD OPTIMIZATION 2.0 — ACCEPTED на рабочей ветке.**

**DEVELOPMENT TOOLS & DEPENDENCY UPDATE 2.0 — PARTIALLY ACCEPTED.** Обновлённые инструменты прошли применимые проверки. Мониторинг OSV сохранил FAIL. PVS-Studio C++ и фактический запуск на Windows 7 SP1 ограничены доступным окружением.

**Общий статус — CI/CD OPTIMIZATION & DEPENDENCY UPDATE 2.0 — PARTIALLY ACCEPTED.** Единый FULL подтверждает работоспособность проверенной ветки. Статус READY TO MERGE требует согласования конфликтов с актуальным master и проверки объединённой ревизии.
