# Engineering Quality 2.0

Статус: **IN PROGRESS**. Исходная ревизия `10e73e1b865c0f8165d3c1acdea31b98ea6dec54`.
Рабочая ветка `engineering-quality-2.0`.

| Этап | Статус | Доказательства и оставшиеся критерии |
| --- | --- | --- |
| P0. Безопасность | IN PROGRESS | 13 исходных записей рассмотрены. 7 FIXED, 2 NOT AFFECTED, 4 UNDER INVESTIGATION. Актуальный OSV: 5 записей и 6 неидентифицированных компонентов. Нативные и обе runtime-проверки профиля прошли. |
| P1. Статический анализ | IN PROGRESS | Начальный полный анализ прошёл на исходной ревизии. Получены 4 146 предупреждений Clang-Tidy и 4 703 диагностики Cppcheck. Два подтверждённых дефекта выявлены при проверке соседнего кода. |
| P2. Покрытие | IN PROGRESS | Short PASS. Selected получил профили всех трёх модулей, но завершился с FAIL из-за сценария FBV. Адресная перепроверка запущена. Full ещё впереди. |
| P3. Производительность | IN PROGRESS | На одном изолированном runner запущены последовательные Tracy и Release с одним синтетическим корпусом. |

Build, AddressSanitizer, UndefinedBehaviorSanitizer и Documentation checks
исходной ревизии служат базой для сравнения. Проверки изменённых компонентов
фиксируются отдельно. Фактический запуск программы на Windows 7 SP1 — NOT RUN.
[Build](https://github.com/sklart/fictionbook-editor-next/actions/runs/48089623990),
[ASan](https://github.com/sklart/fictionbook-editor-next/actions/runs/48089623658),
[UBSan](https://github.com/sklart/fictionbook-editor-next/actions/runs/48089623587),
[документация](https://github.com/sklart/fictionbook-editor-next/actions/runs/48089624236).

## P0. Исходные обнаружения

OSV на `aea8bbcd` вернул код `2` и две причины, `incomplete` и
`vulnerabilities`. Получены 13 записей по 7 компонентам, 6 обязательных
компонентов без проверенной идентификации и 0 ошибок сканера. Закреплённые
ссылки на зависимости, lock-файл и скрипт проверки совпадают между этим
прогоном и исходным `10e73e1b`. [Исходный отчёт](https://github.com/sklart/fictionbook-editor-next/actions/runs/48084516705).

На `7ae212359` проверены 93 компонента, получено 5 записей по 4 компонентам
и 0 ошибок сканера. Остались Hunspell, обе записи libheif, PCRE2 и zlib.
Контрольный уязвимый lock-файл обнаружен. Workflow вернул код `2` с обеими
причинами `incomplete` и `vulnerabilities`. Число обязательных компонентов
без распознанной идентификации равно 6. Результат аудита применимости
сохранён для проверенной ревизии в OpenVEX. Проверка OSV продолжает сообщать
все собственные находки. [Отчёт OSV](https://github.com/sklart/fictionbook-editor-next/actions/runs/48129511722),
[реестр применимости](engineering-quality-2.0-vex.json).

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
| [CVE-2026-6192](https://osv.dev/vulnerability/CVE-2026-6192) | NOT AFFECTED | Win32 Release `openjp2.lib` содержит код декодирования и кодирования. Потребитель в поставляемом коде вызывает только декодирование, а утилиты OpenJPEG исключены через `BUILD_CODEC=OFF`. Затронутый вызов находится в ветке кодировщика `t2.c`. Вывод о неприменимости относится к доступному пути FBE. При добавлении кодирования требуется пересмотр. [Потребитель в FBE](../src/fbe/ImageImport.cpp#L375), [сборка](../tools/build/build-openjpeg.ps1), [исправление upstream](https://github.com/uclouvain/openjpeg/commit/839936aa33eb8899bbbd80fda02796bb65068951). |
| [CVE-2026-85091](https://osv.dev/vulnerability/CVE-2026-85091) | UNDER INVESTIGATION | Pin предшествует исправлению `df84af25`. `dumpbin` подтвердил `_gzwrite` и `_gzopen` в Win32 Release `zs.lib`, в `archive.lib` есть ссылки на `deflate` и `inflate`, ссылок на эти два gzip API нет. Исходники FBE и плагинов их тоже не вызывают. Подтверждение на карте линковки поставляемых бинарников остаётся открытым. [Исправление upstream](https://github.com/madler/zlib/commit/df84af25dc1942490e1d1c899a07619152a46148). |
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
| NSIS UAC | Официальный архив AndersK UAC 0.2.4c, SHA‑256 `20e3192af5598568887c16d88de59a52c2ce4a26e42c5fb8bee8105dcbbd1760`. С исходной ревизией форка `1501738b948c3ccd6c058044b4260c2efa1416ac` совпали 11 из 18 файлов, включая историю, лицензию и ANSI DLL. Unicode DLL и изменённые исходники относятся к форку. Текущее Win32 Unicode дерево `fe836704836080b970d3301f2d9220b900a23680`. Автор объявил исходный плагин устаревшим. [Архив и описание upstream](https://nsis.sourceforge.io/UAC_plug-in), [описание форка](../third_party/uac/FBE-REVISION.md). |

Публичный GitHub API не вернул advisories для LunaSVG, PlutoVG и UPX.
Дополнительная сверка по NVD и истории upstream дала следующие результаты.

- Записи NVD по Scintilla относятся к старым лексерам и к обработчику
  макросов Notepad++. Для WTL поиск по названию вернул другие компоненты,
  включая Microsoft ATL и Windows Runtime C++ Template Library.
  [NVD Scintilla](https://nvd.nist.gov/vuln/search/results?query=Scintilla),
  [NVD Windows Template Library](https://nvd.nist.gov/vuln/search/results?query=Windows+Template+Library),
  [история Scintilla](https://www.scintilla.org/ScintillaHistory.html).
- Сверка LunaSVG нашла 12 записей по выпускам 2.3.9, 3.0.0 и 3.0.1.
  Три из них называют функции PlutoVG. В закреплённый PlutoVG 1.3.3
  входят исправления проверок размера поверхности и отказов выделения.
  Применимость остальных исторических записей к текущим реализациям
  остаётся открытой. FBE вызывает растеризацию SVG, а вызовов
  `lunasvg_add_font_face_from_data` в продукте нет.
  [NVD LunaSVG](https://nvd.nist.gov/vuln/search/results?query=LunaSVG),
  [PlutoVG 1.3.3](https://github.com/sammycage/plutovg/releases/tag/v1.3.3),
  [LunaSVG 3.5.0](https://github.com/sammycage/lunasvg/releases/tag/v3.5.0).
- В поиске по UPX найдено 53 совпадения. Современная запись
  CVE-2026-76430 относится к распаковщику ClamAV. FBE использует
  сверенный UPX как инструмент сборки. По запросу `NSIS UAC` NVD вернул
  0 записей. Сверка диапазонов этих реестров сохраняет статус неполного
  охвата OSV. [NVD UPX](https://nvd.nist.gov/vuln/search/results?query=UPX),
  [NVD NSIS UAC](https://nvd.nist.gov/vuln/search/results?query=NSIS+UAC).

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
заменой. Сценарий `stabilization.profile` прошёл в Portable и Installed.
В обоих режимах проверены перенос ZIP v2, отклонение устаревшего плана,
отмена, откат, выбор компонентов и отсутствие автозапуска скриптов.
Проверки атрибутов отклоняют reparse points в проверенных путях. При этом
проверка атрибутов и последующая операция по имени выполняются раздельно.
Динамическая проверка с junction и гарантия при конкурентной замене предка
остаются открытыми. [Журналы Short](https://github.com/sklart/fictionbook-editor-next/actions/runs/48129554590).

## P1. База сравнения

Оба анализатора завершили полный прогон на исходном `10e73e1b` с нулём
инфраструктурных ошибок. Списки пар «исходный файл, проект» совпадают
с историческим baseline. В каждом отчёте 250 единиц трансляции из 11 проектов.
Изменения рассчитаны по идентификаторам диагностик.

| Анализатор | Исторические | Текущие | Сохранившиеся | Новые | Исчезнувшие |
| --- | ---: | ---: | ---: | ---: | ---: |
| Clang-Tidy 23.1.7 | 4 153 | 4 146 | 4 143 | 3 | 10 |
| Cppcheck 2.22.0 | 4 646 | 4 703 | 4 639 | 64 | 7 |
| Cppcheck, error | 88 | 90 | 88 | 2 | 0 |
| Cppcheck, warning | 1 070 | 1 094 | 1 069 | 25 | 1 |

Две новые записи Cppcheck относятся к `MsgWaitForMultipleObjectsEx` в
тестах classic-modeless. Оба вызова передают `nCount=0` и ждут только
сообщения, массив дескрипторов не используется. Новое сужение Clang-Tidy в
проверке альфа-канала преобразует извлечённый байт 0–255 в `int`.
[Контракт Win32](https://learn.microsoft.com/windows/win32/api/winuser/nf-winuser-msgwaitformultipleobjectsex).

Кандидаты baseline подготовлены из успешных полных JSON-отчётов через
`tools/quality/save-static-baseline.py`. Исторические файлы и состояние
PR Gate сохранены. Сверка анализаторов нашла 153 пары разных правил
в одной позиции и 0 совпадений по заданным парам эквивалентных правил.
[Начальный полный анализ](https://github.com/sklart/fictionbook-editor-next/actions/runs/48126024917),
[реестр классификации](engineering-quality-2.0-static-review.ru.md).

В контролируемой проверке обоих анализаторов новая серьёзная диагностика
блокировала проверку при включённом `FailOnNew`. Известная серьёзная и новая
стилевая диагностики давали код `0`. Проверка использовала подстановку
выходных данных инструмента. Положительные и отрицательные пробы нативных
анализаторов прошли в исходном CI. Переменная `FBE_STATIC_ANALYSIS_PR_GATE`
в настройках репозитория не задана.

Два дефекта подтверждены при чтении соседнего кода. В обходе атрибутов
обложки FB2 теперь проверяется `S_OK`, завершение по `S_FALSE` и диапазон
длины перед передачей в CString. Нативный Win32 тест обложек прошёл.
При копировании XML-ссылки из строки состояния проверяется результат
`GlobalLock` и владение объектом после публикации. Консольные проверки
строки состояния и source-contract прошли. `DiscardChanges` также
получил явную ветку отказа при несогласованности сеанса и указателя на
документ. [XmlLite](https://learn.microsoft.com/en-us/previous-versions/windows/desktop/ms752820%28v%3Dvs.85%29),
[GlobalLock](https://learn.microsoft.com/windows/win32/api/winbase/nf-winbase-globallock),
[SetClipboardData](https://learn.microsoft.com/windows/win32/api/winuser/nf-winuser-setclipboarddata).

### Контроллеры, предпросмотр и HiDPI

- Движок немодального контроллера остаётся у сеанса после `Run()`, пока
  открыты окна. Объект `AutomationWindow` держит слабую ссылку на сеанс.
  Защита обхода откладывает повторный опрос и закрытие редактора до
  завершения текущего вызова. Сценарии Portable и Installed прошли,
  включая временные ошибки COM, закрытие окон и повторный запуск.
- Фоновый предпросмотр владеет своим снимком состояния через
  `shared_ptr`. Запросы и ответы защищены mutex, номер поколения
  отбрасывает просроченные ответы, а наблюдение за файлами инвалидирует
  кэш. При закрытии выставляется флаг остановки, увеличивается поколение
  и запрашивается отмена синхронного I/O. После отделения потока состояние
  живёт до его выхода. Замеры отмены и закрытия вынесены в P3.
- Проверка HiDPI проследила владение временными HBITMAP, ImageList
  и замену списков при перестроении панели. Нативный Win32 offscreen-тест
  прошёл для 96–384 DPI и размеров 16/20/24/32. После 20 повторов счётчики
  GDI и USER остались 6→6 и 1→1. Размеры панели прошли на Selected.
  В Full дополнительно включён существующий тест альфа-канала.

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

В прогоне `7ae212359` Short прошёл все 12 сценариев. Сравнение использует
только сопоставимые контуры.

| Метрика | Short `9b1d5b21` | Short `7ae212359` | Разница, п. п. |
| --- | ---: | ---: | ---: |
| Строки | 34,96% | 35,41% | +0,45 |
| Функции | 41,29% | 41,77% | +0,48 |
| Регионы | 28,46% | 28,94% | +0,48 |
| Ветви | 20,48% | 20,93% | +0,45 |

Selected записал профили FBV, FBShell Win32 и ImportEPUBLunaSVG.
FBShell, EPUB SVG, обе конфигурации classic-modeless и выбор размеров панели
прошли. FBV записал профиль, но его тест завершился на проверке кнопок.
Старая проверка выдавала одинаковое сообщение при отсутствии видимой кнопки
и при обрезанном тексте. JSON геометрии остался во временной папке runner.
В адресной перепроверке тест ждёт видимости кнопки, сохраняет JSON в
артефакте и сообщает причины раздельно.
[Short и Selected](https://github.com/sklart/fictionbook-editor-next/actions/runs/48129554590),
[перепроверка FBV](https://github.com/sklart/fictionbook-editor-next/actions/runs/48141123757).

## P3. Производительность

Обычная сборка и Tracy используют Win32 Release и три одинаковых
синтетических книги на 1, 5 и 10 МиБ. Для каждого размера предусмотрены
разогрев и три измерения. Предпросмотр профиля проверяется на обычной
Release в Portable и Installed с исходным порогом 100 мс.
[Изолированные замеры](https://github.com/sklart/fictionbook-editor-next/actions/runs/48140624634).
