# Engineering Quality 2.0

Статус: **IN PROGRESS**. Исходная ревизия `10e73e1b865c0f8165d3c1acdea31b98ea6dec54`.
Рабочая ветка `engineering-quality-2.0`.

| Этап | Статус | Доказательства и оставшиеся критерии |
| --- | --- | --- |
| P0. Безопасность | IN PROGRESS | 13 исходных записей: 7 FIXED, 1 NOT AFFECTED, 5 UNDER INVESTIGATION. Нативные проверки ZIP-профиля, транзакций и импорта изображений прошли. |
| P1. Статический анализ | IN PROGRESS | Начальный полный Clang-Tidy и Cppcheck запущены на исходной ревизии. Классификация и итоговый анализ впереди. |
| P2. Покрытие | IN PROGRESS | Каталог из 341 сценария проверен. Добавлены шесть адресных случаев в Selected и Full. Измерение профилей ожидает CI. |
| P3. Производительность | TODO | Предстоят сопоставимые трассы Tracy и контрольные замеры обычной Release. |

Build, AddressSanitizer, UndefinedBehaviorSanitizer и Documentation checks
исходной ревизии служат базой для сравнения. Проверки изменённых компонентов
фиксируются отдельно. Фактический запуск программы на Windows 7 SP1 — NOT RUN.

## P0. Исходные обнаружения

OSV на `aea8bbcd` вернул код `2` и две причины, `incomplete` и
`vulnerabilities`. Получены 13 записей по 7 компонентам, 6 обязательных
компонентов без проверенной идентификации и 0 ошибок сканера. Закреплённые
ссылки на зависимости, lock-файл и скрипт проверки совпадают между этим
прогоном и исходным `10e73e1b`. [Исходный отчёт](https://github.com/sklart/fictionbook-editor-next/actions/runs/48084516705).

| Компонент | Назначение | Исходная версия или ревизия | Записи |
| --- | --- | --- | --- |
| Hunspell | Runtime | `15faca15532b34db3106d50f162e5edc2503d6d6` | OSV-2022-882 |
| libheif | Runtime | `v1.23.7`, `12a259a5882dd99d45ec5fc77e296a3b620d1e2e` | OSV-2020-2308, OSV-2023-1129 |
| OpenJPEG | Runtime | `6c4a29b00211eb0430fa0e5e890f1ce5c80f409f` | CVE-2026-6192, OSV-2025-219 |
| PCRE2 | Runtime | `6f9d7c1373262c541324a16a358785b33ef116cf` | OSV-2026-343 |
| zlib | Runtime | `da607da739fa6047df13e66a2af6b8bec7c2a498` | CVE-2026-85091 |
| brace-expansion | Инструменты разработки | `1.1.18` через `ESLint → minimatch` | GHSA-6j4f-fj2g-mc7p, GHSA-q2hr-2g5m-vwhr, GHSA-qhr7-859c-m2p7 |
| cross-spawn | Инструменты разработки | `7.0.6` через ESLint | GHSA-ghv9-86vm-4v8m, GHSA-m6qr-m48x-3xhh, GHSA-w3gc-668g-rf8f |

Поставка FBE не включает два транзитивных npm-пакета. Обновление в рамках
разрешённых диапазонов ESLint и minimatch изменило только их записи в
`package-lock.json`. Новые версии `1.1.22` и `7.1.2`. Для всех шести записей
статус FIXED в используемом dev-контуре. `npm ci`, линтер скриптов, проверки
отпечатков и совместимости Microsoft JScript прошли. `npm audit` вернул 0
находок. Результат относится к npm-зависимостям.

| Запись | Исправленная версия на используемой линии | Область |
| --- | --- | --- |
| [GHSA-6j4f-fj2g-mc7p](https://github.com/juliangruber/brace-expansion/security/advisories/GHSA-6j4f-fj2g-mc7p) | `1.1.19` | Исчерпание стека при разборе шаблона |
| [GHSA-qhr7-859c-m2p7](https://github.com/juliangruber/brace-expansion/security/advisories/GHSA-qhr7-859c-m2p7) | `1.1.20` | Исчерпание стека при вложенных группах |
| [GHSA-q2hr-2g5m-vwhr](https://github.com/juliangruber/brace-expansion/security/advisories/GHSA-q2hr-2g5m-vwhr) | `1.1.21` | Избыточная нагрузка CPU при раскрытии шаблона |
| [GHSA-ghv9-86vm-4v8m](https://github.com/moxystudio/node-cross-spawn/security/advisories/GHSA-ghv9-86vm-4v8m) | `7.1.0` | Обработка командных файлов Windows |
| [GHSA-m6qr-m48x-3xhh](https://github.com/moxystudio/node-cross-spawn/security/advisories/GHSA-m6qr-m48x-3xhh) | `7.1.0` | Обработка аргументов Windows |
| [GHSA-w3gc-668g-rf8f](https://github.com/moxystudio/node-cross-spawn/security/advisories/GHSA-w3gc-668g-rf8f) | `7.1.1` | Обработка строки команды Windows |

| Нативная запись | Статус | Доказательства и остаточный риск |
| --- | --- | --- |
| [OSV-2026-343](https://osv.dev/vulnerability/OSV-2026-343) | NOT AFFECTED | Запись относится к `pcre2_compile_32`. Скрипт сборки отключает 8- и 32-битные варианты во всех конфигурациях, а редактор линкует `pcre2-16-static.lib`. В свежей Win32 Release библиотеке `dumpbin` подтвердил `_pcre2_compile_16` и отсутствие `_pcre2_compile_32`. |
| [OSV-2025-219](https://osv.dev/vulnerability/OSV-2025-219) | FIXED | `ImageImport.cpp` вызывает декодер JPEG 2000. Исходный pin предшествовал обоим указанным в OSV коммитам исправления. В `bbf035643` закреплён upstream `d33cbecc`. Win32 Release для OpenJPEG, контракт и штатный консольный тест импорта с JP2/J2K прошли. [Коммит upstream](https://github.com/uclouvain/openjpeg/commit/91d08b11a72764f6d199f32fa0c1b1abd4edc2ad). |
| [CVE-2026-6192](https://osv.dev/vulnerability/CVE-2026-6192) | UNDER INVESTIGATION | Запись относится к кодированию JPEG 2000. Редактор вызывает API декодирования, а сборка исключает утилиты OpenJPEG. Статическая библиотека может содержать код кодирования, который также используется тестом для подготовки обычных изображений. Требуется проверка состава поставляемых бинарников. |
| [CVE-2026-85091](https://osv.dev/vulnerability/CVE-2026-85091) | UNDER INVESTIGATION | Подтверждено отставание pin от исправления `df84af25`. В коде продукта и libarchive не найдено прямых потребителей `gzwrite` или `gzopen`. Профильный ZIP использует `deflate`. Для вывода о применимости требуется сверить реально включённые объекты статической линковки. |
| [OSV-2022-882](https://osv.dev/vulnerability/OSV-2022-882) | UNDER INVESTIGATION | `SfxEntry::test_condition` присутствует в исходниках. Редактор создаёт Hunspell из словарей и проверяет слова. OSV указывает начало диапазона без официального закрытия. Требуется сопоставление причины с текущей реализацией и форматом подключаемых словарей. |
| [OSV-2020-2308](https://osv.dev/vulnerability/OSV-2020-2308) | UNDER INVESTIGATION | Сборка включает статический `libde265`. Указанная функция присутствует в его коде, а редактор декодирует HEIF. Запись OSV привязана к ревизиям libheif и не содержит официального исправления. Требуется установить применимый диапазон для отдельно закреплённой версии libde265. |
| [OSV-2023-1129](https://osv.dev/vulnerability/OSV-2023-1129) | UNDER INVESTIGATION | `HeifPixelImage::overlay` используется при обработке составных изображений. Продукт вызывает `heif_decode_image` с внешними данными. OSV не содержит закрывающего коммита. Требуется сверка поведения `overlay` с актуальными upstream-изменениями. |

### Происхождение компонентов без идентификации OSV

При сравнении текстовых исходников нормализованы только переводы строк.

| Компонент | Сверка |
| --- | --- |
| Scintilla | Все 102 файла проверенного Win32-набора `include`, `src`, `win32` совпали с архивом 5.7.0. SHA‑256 архива `3c295e5d84694b35e5cb7094b78fad617fcc0287390935e381ec2b66d09bb32e`. SHA‑256 поставляемой DLL `ddb7c563f1d84c3f9ea6b9dca883d5388c9b0eaefcac66fb41a6069cdd6caec9`. [Официальный выпуск](https://www.scintilla.org/ScintillaDownload.html). |
| WTL | Сравнены все 20 заголовков с SourceForge `011be908a1122e7bc9fd1106ecc48f22f5f86f00`. 19 совпали. В `atlctrlx.h` отличается локальная инициализация `RECT` из `9a43c3e61`. [Официальный проект](https://wtl.sourceforge.io/). |
| UPX | `tools/upx/upx.exe` побайтно совпал с `upx-5.3.1-win32.zip`. SHA‑256 EXE `3e47c1f34ebe98cfdd3a3c0c1c94cf28fa299b41957b147a5289a0289d6ee7bf`. [Официальный выпуск](https://github.com/upx/upx/releases/tag/v5.3.1). |
| LunaSVG | Совпали все 20 проверенных файлов `include` и `source` с тегом 3.5.0, коммит `83c58df8103dc7dca423dfd824992af94d49bed6`. [Upstream](https://github.com/sammycage/lunasvg/tree/v3.5.0). |
| PlutoVG | Все 21 файл `include` и `source` вложенного каталога совпал с PlutoVG 1.3.3, коммит `bbd91f0d06a71491691b36330f29dffa4af87ccf`. LunaSVG 3.5.0 содержит PlutoVG встроенным деревом `6f46696db1da131749d7f97d9c19d697ff8aeb6b`. [Upstream](https://github.com/sammycage/plutovg/tree/v1.3.3). |
| NSIS UAC | История поставки указывает на форк AndersK UAC 0.2.4c. Исходная ревизия форка `1501738b948c3ccd6c058044b4260c2efa1416ac`, проверяемое дерево `fe836704836080b970d3301f2d9220b900a23680`. Требуется сверка с официальным архивом 0.2.4c. [Описание форка](../third_party/uac/FBE-REVISION.md). |

Публичный GitHub API не вернул опубликованных advisories для LunaSVG,
PlutoVG и UPX. Это наблюдение по одному реестру. Поиск по NVD и истории
исправлений продолжается. Статус неполного охвата OSV сохранён.

### Перенос профилей

Существующий `test-settings-file-transaction.ps1` прошёл на Win32 с v143
и VC Tools 14.44. Консольная проверка охватила временную блокировку чтением,
постоянную блокировку, откат при частичном отказе и конкурентном изменении,
отмену, замену, удаление и очистку фикстуры.

Нативный `test-profile-archive.ps1` прошёл с zlib и libarchive из
закреплённых ревизий. Проверены чтение ZIP v1, дедупликация и привязки
карточек ZIP v2, контрольные суммы и отклонение небезопасного архива.
В `ProfileArchive.cpp` проверяется разрешённый класс пути, тип записи,
уникальность имени без учёта регистра, CRC и SHA-256 по манифесту. Лимиты
составляют 10 000 файлов, 64 МиБ на запись, 512 МиБ суммарно и 4 МиБ для
манифеста. Восстановление сверяет подтверждённый план с текущими файлами
до применения и повторно проверяет перемещённые исходные байты перед
заменой. Runtime-сценарии применения и конкурентного изменения каталога
ещё предстоит подтвердить.

## P1. База сравнения

На исходном `10e73e1b` выполняются оба анализатора. Историческая точка
сравнения содержит 4 153 предупреждения Clang-Tidy и 4 646 диагностик
Cppcheck, включая 88 уровня `error` и 1 070 уровня `warning`.
[Начальный полный анализ](https://github.com/sklart/fictionbook-editor-next/actions/runs/48126024917).

## P2. Каталог и профиль исполнения

В исторический Short входят сценарии конвертации, редактирования и переноса
профиля. Их состав сохранён для повторного измерения. В Selected и Full
добавлены отдельные случаи для FBV, FBShell Win32, EPUB с преобразованием SVG,
немодальных контроллеров в Portable и Installed, а также размера панели.
Каждый случай требует профиль соответствующего модуля. Проверка FBV и
интерфейсные тесты запускаются только на изолированном CI.

Существующий `test-fbv-fixture.ps1` проверяет XML и схему, а `test-fbv-layout-runtime.ps1`
запускает сам валидатор и проверяет окно. Для FBShell выбран Win32 loader,
который загружает DLL напрямую. Для EPUB повторно используется существующая
SVG-фикстура из набора fidelity. Оба консольных сценария прошли на сохранённых
Release-бинарниках. Получение профилей llvm-cov подлежит проверке в CI.
