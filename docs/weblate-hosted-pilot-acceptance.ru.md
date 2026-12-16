# Подключение Hosted Weblate и украинский пилот

## Редакция 3. Результат пилота из двух строк

В авторизованном Editor начальный SHA совпал с GitHub, очередь переводов и исходящих коммитов пуста. Статус Libre в интерфейсе — пробный период. [Editor](https://hosted.weblate.org/projects/fictionbook-editor-next/editor/).

| Проверка | Результат |
|---|---|
| Маршрутизация | PR № 76 влит коммитом `2ddef9f8b`. На `master` подтверждены вызов классификатора из доверенной базы, FAST для перевода и два задания Localization checks. [PR № 76](https://github.com/sklart/fictionbook-editor-next/pull/76) |
| Проверки на CI/CD 2.1 | PR № 78 влит коммитом `d18d64ecf`. На head `a9391bea1` обе проверки локализации завершились success, источник GitHub Actions `15368`. [PR № 78](https://github.com/sklart/fictionbook-editor-next/pull/78) · [Localization checks](https://github.com/sklart/fictionbook-editor-next/actions/runs/49607787316) |
| Защита `master` | GitHub подтвердил активное правило № 29624553 и `protected=true`. Цель — только `refs/heads/master`. Требуются PR, актуальная база, `localization` и `synchronized-for-master`; обязательных одобрений 0. Force push и удаление ветки запрещены. Список bypass пуст. [Ruleset](https://github.com/sklart/fictionbook-editor-next/rules/29624553) |
| SHA до обновления | `master=d69a8ddd6e09de5fe77c0bf7774acf62af00cdc9`, `weblate/intake=e6c5e8be5575bb7980d61c00ac0f48bc8ad15d03`. Подтверждены отношение предка, совпадение `localization/weblate` и исходный SHA общей рабочей копии Editor. |
| Проверки на `master` | На `d69a8ddd6` Fast Checks и Sanitizers прошли. GitHub автоматически отменил Build при появлении более нового push в `master`. Новый Build на `4c4f33ef9` запущен штатным workflow. [Новый Build](https://github.com/sklart/fictionbook-editor-next/actions/runs/49656285376). OSV завершился с FAIL. [Build](https://github.com/sklart/fictionbook-editor-next/actions/runs/49642419415) · [Sanitizers](https://github.com/sklart/fictionbook-editor-next/actions/runs/49642419600) · [Fast Checks](https://github.com/sklart/fictionbook-editor-next/actions/runs/49642419670) · [OSV](https://github.com/sklart/fictionbook-editor-next/actions/runs/49642419594) |
| Фактические PR и изменения Weblate | Входящий PR № 82 создан `app/hosted-weblate` к `weblate/intake`, head `5b35bce210ddbd9aea98c5121dfc16d6dd7bfec4`. Проверка Localization checks прошла, сохранён артефакт предпросмотра с двумя изменениями и нулём ошибок и конфликтов. `synchronized-for-master` ожидаемо пропущен. [PR № 82](https://github.com/sklart/fictionbook-editor-next/pull/82) · [Localization checks](https://github.com/sklart/fictionbook-editor-next/actions/runs/49649332234) |

Первый fast-forward `weblate/intake` с `e6c5e8be5` до `d69a8ddd6` подтверждён в 21:05:30 UTC 15 декабря 2026 года. Weblate зарегистрировал уведомление от `webhook:github-integration` для `weblate/intake` и получение нового внешнего SHA. При первой проверке локальная рабочая ветка Editor ещё показывала исходный SHA. Weblate отклонил ручной Pull, пока шла операция, и затем зарегистрировал объединение рабочей ветки от имени `webhook:github-integration`. Последний коммит рабочей копии стал `d69a8ddd6`, очередь была чистой. [Уведомление](https://hosted.weblate.org/changes/271067757/) · [Получение внешнего SHA](https://hosted.weblate.org/changes/271067759/) · [Автоматическое объединение](https://hosted.weblate.org/changes/271068236/).

При первом сохранении Weblate заменил `При&брати зовнішній розділ` на `При&amp;брати зовнішній розділ`. Для украинского перевода ключа `fbe.menu.idr_mainframe.edit.remove_outer_section` установлен `discard:auto-safe-html`, поскольку это текст Win32 с мнемоникой. Повторное сохранение оставило одиночный `&`. COM сохранился с `%x [%s]`. До отправки Git-экспорт Weblate подтвердил один файл и ровно две согласованные замены. [Подпись меню](https://hosted.weblate.org/translate/fictionbook-editor-next/editor/uk/?checksum=a17c0ddd91902ae4) · [Ошибка COM](https://hosted.weblate.org/translate/fictionbook-editor-next/editor/uk/?checksum=599f34a2af1781fc) · [Локальные флаги](https://docs.weblate.org/en/latest/admin/checks.html#customizing-behavior-using-flags).

OSV у входящего PR сохранил код 2. Сравнение JSON-отчётов с базовым запуском показало те же 83 проверенные позиции, пять ранее известных предупреждений, ноль новых, шесть обязательных компонентов без подтверждённого охвата и ноль ошибок. Различия в отчётах относятся к ревизии, времени и хешу отчёта сканера. [OSV на PR № 82](https://github.com/sklart/fictionbook-editor-next/actions/runs/49649331983) · [OSV на master](https://github.com/sklart/fictionbook-editor-next/actions/runs/49642419594).

Build на входящем PR № 82 завершился успешно. `scope` и `validate` прошли. Сборка, упаковка и полный gate были пропущены для быстрого маршрута. [Build № 82](https://github.com/sklart/fictionbook-editor-next/actions/runs/49649332204).

Синхронизированный PR № 83 к `master` открыт с head `d3e6db80889e68af95254556bb32e8282bd9f243` от базы `d69a8ddd6`. Предпросмотр и применение прошли с двумя строками, SHA предложения зафиксирован. Локально успешно выполнены повторный экспорт, Localization checks и `git diff --check`. Изменены два production-каталога, один украинский JSON и одна строка в RC2 с сохранением UTF-16. Категория `translation-only`. [PR № 83](https://github.com/sklart/fictionbook-editor-next/pull/83).

На PR № 83 быстрый Build завершился успешно. `localization` и `synchronized-for-master` отработали с success. OSV вернул тот же результат, что на `master`: в `summary.json` изменились только SHA и время. Fast Checks, ASan и UBSan прошли на обоих PR. [Sanitizers № 82](https://github.com/sklart/fictionbook-editor-next/actions/runs/49649332037) · [Sanitizers № 83](https://github.com/sklart/fictionbook-editor-next/actions/runs/49650182526). [Build № 83](https://github.com/sklart/fictionbook-editor-next/actions/runs/49650182808) · [Localization checks № 83](https://github.com/sklart/fictionbook-editor-next/actions/runs/49650182421) · [OSV № 83](https://github.com/sklart/fictionbook-editor-next/actions/runs/49650182605).

Количество заполненных значений в `d69a8ddd6` и `d3e6db808` совпадает. В 36 JSON сохранены 35 601 значение: 27 780 Editor, 7 332 Plugins и 489 Installer. Локальная Git-имитация обратного слияния с head Weblate совпала по дереву с синхронизированным PR. Поведение фактического Hosted Weblate после слияния проверяется отдельно.

### Приёмка и обратная синхронизация

Владелец одобрил слияние после успешных Sanitizers и сверки базы. PR № 83 влит в `master` коммитом `4c4f33ef9cbe2a950709807295f6de72c974a0c9` в 21:51:09 UTC 15 декабря 2026 года. PR № 82 закрыт без слияния. На фактическом `master` обе строки точны. Повторный импорт с исходными SHA `d69a8ddd6` и `5b35bce2` вернул ноль изменений, ошибок и конфликтов. Экспорт прошёл, Git-дерево осталось чистым. [Слияние № 83](https://github.com/sklart/fictionbook-editor-next/commit/4c4f33ef9cbe2a950709807295f6de72c974a0c9) · [Закрытый № 82](https://github.com/sklart/fictionbook-editor-next/pull/82).

Второй fast-forward `weblate/intake` с `d69a8ddd6` до `4c4f33ef9` подтверждён в 21:52:38 UTC 15 декабря 2026 года. Событие и объединение в Editor зарегистрированы от `webhook:github-integration`. Weblate создал служебный локальный merge-коммит `a1becfb5afd3399d33df3425de0ce10ae59d65cb` с родителями `5b35bce2` и `4c4f33ef9`. Дерево Weblate побайтно совпало с `master`, а GitHub показал только закрытый PR № 82. В интерфейсе Weblate обе строки сохранили точные значения, включая одиночный `&`. На принятом коммите прошёл Localization checks. Оба исходящих коммита сохранены в проверенном Git bundle с SHA-256 `DD6E85306EEC0C320C1A00DA37AE5215375343E6FD600385C51D9CBA475B67C6`. [Localization checks после слияния](https://github.com/sklart/fictionbook-editor-next/actions/runs/49656285328). Владелец подтвердил адресное восстановление рабочей копии Editor. После операции SHA Editor совпал с `master` и `weblate/intake`, исходящих коммитов и отличий в Git нет. [Сброс рабочей копии](https://hosted.weblate.org/changes/271086419/). [Уведомление](https://hosted.weblate.org/changes/271084578/) · [Получение внешнего SHA](https://hosted.weblate.org/changes/271084579/) · [Автоматическое объединение](https://hosted.weblate.org/changes/271084581/).

Повторное применение добавило в очередь Weblate 25 463 записи, все пропущены действующей политикой коммитов. Это 11 целевых языков Editor по 2 315 строк за вычетом двух одобренных. Сверка конвертированных экспортов базы Weblate со всеми 36 файлами принятого Git-дерева подтвердила 35 601 идентичное заполненное значение в Editor, Plugins и Installer и отсутствие дополнительных непустых значений. Git-экспорт совпал побайтно. [Повторное применение](https://hosted.weblate.org/changes/271086418/).

После проверки Git bundle и сверки всех заполненных значений владелец отдельно разрешил операцию «Отменить локальные изменения». Editor заблокирован для новых переводов в 01:25:07 МСК 16 декабря 2026 года. Под блокировкой очередь оставалась прежней, исходящих и отсутствующих коммитов было по нулю. Сброс к тому же `4c4f33ef9` зарегистрирован в 01:25:36. Доступ переводчиков восстановлен в 01:26:21. После разблокировки Weblate показывал 0 ожидающих изменений, 0 исходящих и 0 отсутствующих коммитов. [Блокировка](https://hosted.weblate.org/changes/271087400/) · [Очистка очереди](https://hosted.weblate.org/changes/271087412/) · [Разблокировка](https://hosted.weblate.org/changes/271087464/).

Повторно выгружены 12 архивов JSON из базы Weblate. Все 36 каталогов и 35 601 заполненное значение совпали с принятым Git-деревом. Сохранены 27 780 значений Editor, 7 332 Plugins и 489 Installer. В украинском Editor остались `Помилка COM: %x [%s]` и `При&брати зовнішній розділ`. В журнале 36 406 записей после обслуживания против 36 367 до него. Все 100 последних записей контрольной выборки сохранены. Поиск по комментариям к переводам, комментариям к исходным строкам и предложениям не нашёл записей в обеих выборках.

Ветка `weblate/intake` осталась на `4c4f33ef9`. История входящих PR содержит только закрытый № 82. После обратного обновления от GitHub App журнал зафиксировал согласованные операции обслуживания. Повторных отправок, обновлений от GitHub App и признаков цикла в наблюдаемом интервале не обнаружено. [Входящие PR](https://github.com/sklart/fictionbook-editor-next/pulls?q=is%3Apr+base%3Aweblate%2Fintake).

На принятой ревизии Fast Checks, Localization checks, ASan и UBSan завершились успешно. OSV на `master` и `weblate/intake` сохранил прежний код 2 и тот же состав находок и ограничений охвата. [Fast Checks](https://github.com/sklart/fictionbook-editor-next/actions/runs/49656285353) · [Localization checks](https://github.com/sklart/fictionbook-editor-next/actions/runs/49656285328) · [Sanitizers](https://github.com/sklart/fictionbook-editor-next/actions/runs/49656285512) · [OSV на master](https://github.com/sklart/fictionbook-editor-next/actions/runs/49656285335) · [OSV на intake](https://github.com/sklart/fictionbook-editor-next/actions/runs/49656571063).

**Hosted Weblate Integration — ACCEPTED.** Сборка Win32, упаковка и проверка буфера обмена завершились успешно на `4c4f33ef9cbe2a950709807295f6de72c974a0c9`. При проверке портативного артефакта сверены SHA-256 ZIP и хеши FBE.exe и FBV.exe с манифестом сборки. [Build и артефакты](https://github.com/sklart/fictionbook-editor-next/actions/runs/49656285376).

В одноразовом профиле `uk-UA` открылся XSD-валидный FB2 с двумя вложенными секциями. В меню «Правка» отображалось «Прибрати зовнішній розділ», при навигации с Alt под буквой «б» отображалась черта мнемоники. В принятом каталоге и экспорте Weblate сохранено точное `&б`. На выбранном абзаце пункт был недоступен, поэтому вызов команды клавишей и изменение дерева документа в этот прогон не проверялись. В украинском ресурсе FBV.exe (ID 108, LANGID 0x0422) прочитано точное значение `Помилка COM: %x [%s]`. Диалог ошибки COM не вызывался.

В авторизованных настройках Plugins и Installer поле «Репозиторий исходного кода» указывает на `weblate://fictionbook-editor-next/editor`. Libre остаётся на пробном периоде. Проверенная ревизия источников для кандидата — `4c4f33ef9`. [Plugins](https://hosted.weblate.org/settings/fictionbook-editor-next/plugins/#vcs) · [Installer](https://hosted.weblate.org/settings/fictionbook-editor-next/installer/#vcs).

Предыдущие прогоны, глоссарий и контекст сохранены ниже. История подготовки доступна в исходной ветке. [Материалы редакции 2](https://github.com/sklart/fictionbook-editor-next/tree/07b5334033d9e2b81613185a7ca7e923b1651639).

## Архив проверки редакции 2

Владелец подтвердил `Помилка COM: %x [%s]` и `При&брати зовнішній розділ`, а также разрешил применить согласованный ruleset после слияния [№ 76](https://github.com/sklart/fictionbook-editor-next/pull/76). Настройки GitHub и переводы пока без изменений. Остальные строки из таблицы переносятся на отдельный этап. Разделы ниже сохраняют протокол первой редакции.

- `master` и `weblate/intake` на `e6c5e8be5`. Исходный кандидат № 76 проверялся на `9e4d9705e3c4` до активации ruleset. Решение по OSV и PVS-Studio остаётся в задаче CI/CD.
- На `f53f1331169a` подтверждены [FULL](https://github.com/sklart/fictionbook-editor-next/actions/runs/49447319385) и [Coverage](https://github.com/sklart/fictionbook-editor-next/actions/runs/49448784923). До текущего head изменились 26 файлов в docs. На текущем head прошли [Build](https://github.com/sklart/fictionbook-editor-next/actions/runs/49470534519), [Fast Checks](https://github.com/sklart/fictionbook-editor-next/actions/runs/49470534668), [Sanitizers](https://github.com/sklart/fictionbook-editor-next/actions/runs/49470534651) и оба задания [Localization checks](https://github.com/sklart/fictionbook-editor-next/actions/runs/49470534624). Источник обоих обязательных статусов — GitHub Actions, App ID `15368`. [OSV завершился с FAIL](https://github.com/sklart/fictionbook-editor-next/actions/runs/49470534633/job/152289458148).
- Локально на `9e4d9705e3c4` сырой пакет меняет ровно две строки в одном украинском JSON и классифицируется как `weblate-proposal`. Check и Apply прошли с двумя изменениями и нулём конфликтов. Синхронизированное дерево меняет четыре ожидаемых файла и классифицируется как `translation-only`. Оба прогона scope выбрали FAST, штатный Localization checks прошёл.
- PowerShell 7 повторно сформировал тот же RC2 байт в байт. В ресурсе изменилась одна строка FBV, в меню сохранилась ровно одна мнемоника `&б`. Повторный импорт показал ноль изменений и конфликтов. Интерфейс приложения на сборке с переводом пока не проверен.
- У Editor срабатывает `auto-safe-html`. Проверку реального сохранения второй строки в Hosted Weblate провести после слияния № 76 и согласованной защиты. Публичный API при повторном обращении к строкам вернул HTTP 429. Если после сохранения значение изменится, остановить Commit и Push и сверить версию текста. [Проверка Unsafe HTML](https://docs.weblate.org/en/latest/user/checks.html#unsafe-html).

Дата сверки — 15 декабря 2026 года. [Репозиторий FictionBook Editor Next](https://github.com/sklart/fictionbook-editor-next).

| Критерий | Статус | Подтверждение или условие |
|---|---|---|
| Репозиторий и синхронизация | PASS | master и [weblate/intake](https://github.com/sklart/fictionbook-editor-next/tree/weblate/intake) на e6c5e8be5575bb7980d61c00ac0f48bc8ad15d03. Экспорт и проверка NSIS совпадают с production. |
| Локальная поставка строк | PASS | 3 020 ключей, 12 языков, 36 плоских JSON, 207 европейских переводов Installer, 639 позиций английского fallback. Эти данные относятся к Git. |
| Защита master | PENDING | Публичный GitHub API вернул пустой список действующих ruleset-правил. Параметры для единственного принимающего владельца подготовлены. Активация требует отдельного согласования. |
| Маршрутизация CI/CD 2.0 | PASS в рабочей ветке | Патч опубликован в `ci-cd-optimization-2.0` и проверен локально. Перед пилотом маршрутизация должна войти в `master`, затем в `weblate/intake`. |
| Профиль Hosted Weblate | PASS | [Проект](https://hosted.weblate.org/projects/fictionbook-editor-next/) доступен через API. Владелец подтвердил установку App для одного репозитория. API подтверждает backend github-app у Editor. |
| Libre-хостинг | PENDING | По сообщению владельца заявка отправлена. Одобрение ожидается. Исходный код опубликован под GPL-3.0-or-later. [Планы Weblate](https://weblate.org/en/hosting/). |
| Импорт компонентов в Hosted Weblate | PASS | Проверено полное совпадение ключей и значений 36 публичных файлов с Git. 36 240 позиций, 35 601 заполнена, 639 пустых позиций Installer остаются без английской подстановки. |
| Автоматическое извлечение | PARTIAL | Editor использует GitHub App. Поле `linked_component` подтверждает, что Plugins и Installer используют рабочую копию Editor. Доставка реального push ожидает проверки в Weblate. |
| Черновики пилотных строк | PASS локально | Все семь черновиков прошли предварительный импорт, применение и повторный импорт в одноразовой локальной копии. Статус человеческой вычитки ожидается. |
| Настоящий PR Weblate | NOT RUN | Адрес появится после согласования правок и разрешённой ручной публикации. |
| Синхронизированный PR в master | NOT RUN | Адрес появится после проверки настоящего предложения. Для слияния требуется отдельное подтверждение владельца. |
| Localization checks | PASS на исходной ревизии и локальном прогоне семи правок | [Прогон на исходном master](https://github.com/sklart/fictionbook-editor-next/actions/runs/49376459911). Прогоны для обоих пилотных PR ожидаются. |
| Повторная синхронизация Hosted Weblate | NOT RUN | Проверить после закрытия исходного PR и переноса принятого коммита master в intake. |
| Глоссарий | PARTIAL | Компонент glossary создан. Через API подтвердили, что он пуст. Три TBX проверены локально. Украинская терминология предварительная до вычитки. |
| Приглашение Vitalii и публичная ссылка | PENDING | Черновик подготовлен. Отправка приглашения и публикация фактической ссылки потребуют согласия. |

## Компоненты

Editor владеет общей рабочей копией и использует GitHub via Hosted Weblate GitHub App. У Plugins и Installer поле `linked_component` указывает на Editor. Значения `vcs=git` у этих двух компонентов и внешний URL `repo` корректны для конфигурации `weblate://fictionbook-editor-next/editor`. Поле `repository_url` — ссылка на API состояния, которое требует доступа. Прежний вывод об отдельных Git-копиях опровергнут публичным API. [Описание полей API Weblate](https://docs.weblate.org/en/latest/api.html#get--api-components-(string-project)-(string-component)-).

| Компонент | `vcs` | `repo` | `linked_component` | Ветка |
|---|---|---|---|---|
| [Editor](https://hosted.weblate.org/api/components/fictionbook-editor-next/editor/) | `github-app` | `https://github.com/sklart/fictionbook-editor-next.git` | пусто | `weblate/intake` |
| [Plugins](https://hosted.weblate.org/api/components/fictionbook-editor-next/plugins/) | `git` | тот же GitHub URL | Editor | `weblate/intake` |
| [Installer](https://hosted.weblate.org/api/components/fictionbook-editor-next/installer/) | `git` | тот же GitHub URL | Editor | `weblate/intake` |

Исходный язык — `en`, формат — простой monolingual JSON. У Editor публичный API подтвердил `vcs_params.create_merge_request=true`, `vcs_params.merge_request_automerge=false`, `push_on_commit=false` и пустое `push_branch`. Фактические head и base определяются по первому разрешённому PR. [GitHub App и его уведомления](https://docs.weblate.org/en/latest/admin/code-hosting.html#github-notifications).

| Компонент | Slug | Маска | Английский базовый файл | Ключей |
|---|---|---|---|---:|
| Editor | editor | localization/weblate/editor/*.json | localization/weblate/editor/en-US.json | 2 315 |
| Plugins | plugins | localization/weblate/plugins/*.json | localization/weblate/plugins/en-US.json | 611 |
| Installer | installer | localization/weblate/installer/*.json | localization/weblate/installer/en-US.json | 94 |

Алиасы с учётом регистра:

    en-US:en,ru-RU:ru,uk-UA:uk,de-DE:de,fr-FR:fr,es-ES:es,it-IT:it,pl-PL:pl,pt-PT:pt,nl-NL:nl,cs-CZ:cs,bg-BG:bg

Сравнение в каждом компоненте подтвердило количество ключей, 12 языков, точные пути файлов, точки в стабильных ключах и отсутствие дублирующих компонентов. Все значения 36 файлов совпали с Git. В Installer есть 94 значения в en-US, ru-RU и uk-UA, по 23 в остальных девяти языках. Отсутствующие 71 значение на язык остаются отсутствующими. Через публичный API подтверждены `translation_review=true`, предложения во всех трёх компонентах и `suggestion_autoaccept=0`. Шесть украинских строк доступны по прямым ссылкам, а болгарская строка Installer имеет пустой перевод. У трёх украинских строк с плейсхолдерами поля `flags` и `extra_flags` пусты. На всех семи строках пока нет предложений и комментариев. Права переводчика и рецензента на отправку и приём предложения и публикацию комментария проверяются при первом входе с соответствующей ролью. [Предложения и комментарии в Weblate](https://docs.weblate.org/en/latest/user/translating.html#suggestions).

## Защита веток и CI/CD 2.0

Параметры ruleset приведены в [инструкции владельцу](reference/weblate-first-pilot.ru.md#2-защитить-master-после-отдельного-согласования). Защита требует PR, обе проверки GitHub Actions и актуальную базу. Force push и удаление ветки блокируются, список bypass пуст. Принимающий владелец сам сливает PR после проверок. Ноль обязательных одобрений позволяет ему провести собственный синхронизирующий PR. Правила репозитория не изменялись. [Правила GitHub](https://docs.github.com/en/repositories/configuring-branches-and-merges-in-your-repository/managing-rulesets/available-rules-for-rulesets).

Маршрутизация в общем Build переиспользует `tools/localization/classify_localization_ci.py` из доверенной ревизии базы и классифицирует реальную разницу Git. Для синхронизированного PR к `master` дополнительно проверяется результат слияния в GitHub. Localization checks выполняет предпросмотр сырого PR и проверку production-каталогов после импорта, включая NSIS для Installer. Остальные workflows, использующие общий scope, сохраняют прежние настройки. [Коммит CI/CD 2.0](https://github.com/sklart/fictionbook-editor-next/commit/eb18831f165fc5e8f15d82a8e0080c23cbd03ca5).

| Сценарий | Контур Build |
|---|---|
| Сырой PR Weblate к `weblate/intake` | FAST |
| Синхронизированный PR с переводом Installer к `master` | FAST |
| Сырой PR к `master` | STANDARD, обязательная проверка `synchronized-for-master` отклоняет его |
| Смешанный diff, отсутствующий коммит или классификатор, общий scope без опции Weblate | STANDARD |
| Тег, расписание, ручной FullValidation | FULL |

Проверены 10 сценариев интеграции PowerShell на одноразовых Git-деревьях и 27 случаев штатного теста контура. Релизные jobs и их зависимости сохранены, длительный Build не запускался. Для GitHub-подтверждения на реальном переводе нужны workflows с этим коммитом в `master` и `weblate/intake`, а также согласованная защита `master`.

Пробное слияние `master` (`e6c5e8be5`) и CI/CD 2.0 (`eb18831f1`) выявило восемь конфликтов. В `.github/workflows/build.yml` конфликтуют два блока `community-runtime`: XML-регрессии из `master` и PVS-регрессии в MSHTML из CI/CD 2.0. В локальном варианте сохранены оба блока, подключение классификатора, точное определение `manual-full-gate` из CI/CD 2.0 и существующий `localization.yml` из `master`. Семь других конфликтов относятся к скриптам, карточкам и тестам импорта. Их разбор относится к интеграции CI/CD 2.0. Ветки `master` и `weblate/intake` пока остаются на исходном SHA.

## Локальный прогон семи правок

Из чистой одноразовой копии `e6c5e8be5` проверены все семь строк из таблицы. Сырое предложение меняет ровно три целевых JSON, классификатор возвращает `weblate-proposal`. `import-weblate.ps1 -Check` и `-Apply` обнаружили семь изменений и ноль конфликтов. Синхронизированное дерево меняет 12 файлов: три проекции, пять production-каталогов, производный NSIS fallback и три ресурса RC2. В проекциях подтверждены ровно семь предложенных значений. Классификатор возвращает `installer-translation-only`.

`Invoke-LocalizationChecks.ps1 -BaseRef e6c5e8be5` завершился успешно. Пройдены повторный экспорт, проверки NSIS, тесты моста и классификатора, а также сверка ресурсов. После прогонов Git-дерево оставалось чистым. Повторный запуск импорта того же предложения завершился с нулём изменений и конфликтов. Этот результат относится к локальному прогону. Повторную синхронизацию реального Hosted Weblate проверят после принятия согласованного PR.

## Материалы и протокол пилота

- [Руководство на русском](reference/translator-guide.md) и [на английском](reference/translator-guide.en.md).
- [Трёхъязычный TBX](reference/weblate-pilot-glossary-en-ru-uk.tbx), отдельные файлы [ru](reference/weblate-pilot-glossary-ru.tbx) и [uk](reference/weblate-pilot-glossary-uk.tbx) для режима Add в соответствующих языках глоссария. По 28 записей. Проверены XML, UTF-8, коды `en`, `ru`, `uk`, уникальность ID и терминов с учётом регистра и нормализации Unicode, а также совпадение двуязычных файлов с трёхъязычным. Украинские значения предварительны до вычитки. [Формат TBX](https://docs.weblate.org/en/latest/formats/tbx.html).
- [Таблица семи пилотных правок и контекст](reference/weblate-pilot-context.ru.md).

После согласования переводов выполнить ручную публикацию. Проверить через GitHub head/base, разрешённые пути и отчёт предпросмотра. Из чистой копии master применить согласованные изменения через импортёр, сверить diff и выполнить Localization checks. Подготовить PR в master и дождаться подтверждения владельца. После слияния проверить состояние исходного PR, обновить intake только движением вперёд и проверить после обновления Hosted Weblate отсутствие повторных изменений и новых предложений. Публикация реальной ссылки в README, документации локализации и руководстве участника выполняется после этого отдельно по подтверждению.

[Пошаговая инструкция владельцу для первого PR, защиты master и диагностики автоматического обновления](reference/weblate-first-pilot.ru.md).
