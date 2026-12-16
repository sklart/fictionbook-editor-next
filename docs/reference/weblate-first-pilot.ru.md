# Первый перевод и Pull Request в Hosted Weblate

Проект [FictionBook Editor Next](https://hosted.weblate.org/projects/fictionbook-editor-next/) использует ветку приёма weblate/intake. Перед публикацией получите свежие SHA и убедитесь, что `weblate/intake` не содержит чужих коммитов и открытых предложений. [Ветка приёма](https://github.com/sklart/fictionbook-editor-next/tree/weblate/intake).

## 1. Проверить подключение и приём GitHub-событий

Editor использует GitHub via Weblate GitHub App. Исходный репозиторий — `https://github.com/sklart/fictionbook-editor-next.git`, ветка — `weblate/intake`. Plugins и Installer уже связаны с Editor через `weblate://fictionbook-editor-next/editor`. Поле API `linked_component` у обоих указывает на Editor. Поле `repo` возвращает внешний URL общей копии даже при внутренней ссылке. [Поля API Weblate](https://docs.weblate.org/en/latest/api.html#get--api-components-(string-project)-(string-component)-).

1. Под учётной записью сопровождающего откройте Repository maintenance в Editor. Запишите текущий SHA, проверьте наличие неопубликованных коммитов и убедитесь, что в настройках Plugins и Installer видна внутренняя ссылка на Editor.
2. Проверьте подключение репозитория в профиле рабочего пространства Hosted Weblate. Официальное приложение принимает подписанные уведомления на собственном endpoint. Для диагностики передавайте время, SHA, событие и результат доставки. Если журнал доступен только администратору Hosted Weblate, приложите эти данные к запросу поддержки. [Уведомления GitHub App](https://docs.weblate.org/en/latest/admin/code-hosting.html#github-notifications).
3. Используйте первый согласованный fast-forward `weblate/intake` после интеграции CI/CD 2.0 в `master`. Запишите прежний SHA, новый SHA и время push. До сверки оставьте Pull нетронутым. Подтверждение — новый SHA появился в Repository maintenance Editor после события `push` для `refs/heads/weblate/intake`, а Plugins и Installer используют ту же рабочую копию. Повторите проверку после принятия пилота и сверьте значения строк. При необходимости зафиксируйте прежний SHA, время ожидания и время ручного Pull отдельно. Публичный API состояния репозитория отвечает HTTP 403. Сообщение интерфейса о ручном извлечении пока не подтверждено журналом доставки.

## 2. Сверить активную защиту master

Перед публикацией сверьте параметры действующего правила. [Protect master](https://github.com/sklart/fictionbook-editor-next/rules/29624553).

| Параметр | Значение |
|---|---|
| Enforcement status | Active |
| Target branches | Include `refs/heads/master`, без исключений |
| Bypass list | Пустой, в том числе для администраторов и Hosted Weblate GitHub App |
| Require a pull request before merging | Включить |
| Required approvals | 0. Владелец вручную принимает каждый PR, включая PR, созданный им для синхронизации |
| Require review from Code Owners / approval of the most recent reviewable push | Выключить для схемы с одним принимающим владельцем |
| Require status checks to pass | `localization` и `synchronized-for-master`, у обеих проверок источник GitHub Actions (App ID 15368) |
| Require branches to be up to date before merging | Включить |
| Block force pushes / Restrict deletions | Включить оба |
| Restrict updates | Оставить выключенным, чтобы владелец мог сливать прошедшие проверки PR без bypass |
| Auto-merge | Для пилотных PR владелец выбирает слияние вручную |

GitHub не позволяет автору одобрить собственный PR. Ноль обязательных одобрений сохраняет возможность самостоятельного слияния после обязательных проверок. Если появится второй постоянный рецензент, владелец может отдельно согласовать одно обязательное одобрение. `synchronized-for-master` отклоняет сырое предложение к `master`, а строгое обновление базы заставляет повторить проверку актуального дерева. После активации сверьте правило, источник обоих статусов и пустой bypass через GitHub. [Правила GitHub](https://docs.github.com/en/repositories/configuring-branches-and-merges-in-your-repository/managing-rulesets/available-rules-for-rulesets).

## 3. Подготовить контекст строк

Глоссарий отложен на следующий этап. Для дальнейшей вычитки подготовлены [общий TBX](weblate-pilot-glossary-en-ru-uk.tbx), [русский](weblate-pilot-glossary-ru.tbx) и [украинский](weblate-pilot-glossary-uk.tbx) файлы.

Выберите строки из [таблицы контекста](weblate-pilot-context.ru.md). Начните с украинской ошибки COM в FBV и обрезанной подписи удаления внешнего раздела. Добавьте пояснение из последней колонки через Explanation или комментарий к строке. Ключ, английский источник и поля репозитория оставьте как есть. Для пилотных строк с плейсхолдерами пока нет явных форматных флагов в Weblate. При вычитке сравните `%x`, `%s` и `%Iu` с источником вручную. Для `%Iu` отдельно проверьте поддержку спецификатора в Hosted Weblate перед включением форматной проверки. Быстрый Localization checks проверит импорт независимо от настроек Weblate. [Пояснения в Weblate](https://docs.weblate.org/en/latest/user/translating.html#translation-context).

## 4. Провести первую публикацию

1. В [украинском Editor](https://hosted.weblate.org/projects/fictionbook-editor-next/editor/uk/) найдите строку по точному ключу. Сохраните корректный вариант или отправьте suggestion. Рецензент проверяет смысл, формат и мнемонику, одобряет перевод. Для первого пилота согласованы две формулировки Editor: `Помилка COM: %x [%s]` и `При&брати зовнішній розділ`. Остальные строки и Installer перенесены на следующий этап. Для подписи меню сравните сохранённое значение со строкой из таблицы до Commit. В пилоте HTML-исправление заменяло одиночный `&` на `&amp;`. Флаг `discard:auto-safe-html` установлен в поле «Флаги перевода — Украинский» только у ключа `fbe.menu.idr_mainframe.edit.remove_outer_section`. После повторного сохранения Git-экспорт подтвердил исходную мнемонику `&б`. [Переводческие флаги](https://docs.weblate.org/en/latest/admin/checks.html#customizing-behavior-using-flags)
2. Перед Push убедитесь, что CI/CD 2.0 включён в `master` и `weblate/intake` уже получила эти workflows через fast-forward. Проверьте действующую защиту `master` по шагу 2. До выполнения обоих условий пилотный PR не открывайте. В настройках Editor перед публикацией сверьте три параметра: Create merge requests включён, Push on commit и Merge pull requests automatically выключены. Эти значения подтверждены публичным API. Поле Push branch сейчас пустое. Фактические head и base подтвердите в GitHub сразу после публикации. При готовности зафиксируйте отобранные переводы и вручную выполните Commit, затем Push в Repository maintenance Editor. [Публикация через GitHub App](https://docs.weblate.org/en/latest/admin/code-hosting.html#hosted-weblate-github-app).
3. Сохраните реальный URL PR. В GitHub подтвердите base weblate/intake и отдельную head-ветку или fork. В diff допустимы только целевые JSON. Для предложения дождитесь предварительного импорта и отчёта. Если база указана как master, мастер-ветка получила запись напрямую или затронуты английские файлы, остановите публикацию и сначала разберите настройки.
4. Из чистой копии master выполните предварительный импорт, используя подтверждённую базу Git и SHA предложения. Сверьте отчёт с согласованным набором. Примените перевод, проверьте экспорт и быстрый Localization checks по командам ниже. Синхронизированный PR направьте в master. Слияние выполняется после подтверждения владельца. [Команды импортёра](weblate-integration.md).
5. После слияния закройте или архивируйте сырой PR, перенесите принятый коммит в weblate/intake без force push и проверьте автоматическое обновление по шагу 1. Публичную ссылку проекта и приглашение рецензента размещайте после успешного пилота и согласия владельца.

### Проверка Git-базы и импорт

В отдельной чистой копии репозитория `origin` должен указывать на `sklart/fictionbook-editor-next`. Подставьте реальный номер сырого PR. Сначала выполните только часть предпросмотра.

```powershell
$number = Read-Host 'Номер PR из Weblate'
if ($number -notmatch '^[1-9][0-9]*$') { throw 'Ожидался номер PR' }
$pull = gh pr view $number --repo sklart/fictionbook-editor-next --json url,state,baseRefName,headRefOid | ConvertFrom-Json
if ($LASTEXITCODE -or $pull.state -ne 'OPEN' -or $pull.baseRefName -cne 'weblate/intake') { throw 'Проверьте состояние и базу PR' }
if (git status --porcelain) { throw 'Нужна чистая рабочая копия' }

git fetch --no-tags origin refs/heads/master:refs/remotes/origin/master refs/heads/weblate/intake:refs/remotes/origin/weblate/intake
if ($LASTEXITCODE) { throw 'Не удалось получить master и intake' }
git fetch --no-tags origin "refs/pull/$number/head"
if ($LASTEXITCODE) { throw 'Не удалось получить голову PR' }
$incoming = git rev-parse FETCH_HEAD
if ($LASTEXITCODE -or $incoming -cne $pull.headRefOid) { throw 'PR изменился, повторите проверку' }
$bases = @(git merge-base --all origin/weblate/intake $incoming)
if ($LASTEXITCODE -or $bases.Count -ne 1) { throw 'Нет единственной базы перевода' }
$base = $bases[0]
git merge-base --is-ancestor $base origin/master
if ($LASTEXITCODE) { throw 'В master нет подтверждённой базы перевода' }

git switch --detach origin/master
if ($LASTEXITCODE) { throw 'Не удалось открыть актуальный master' }
pwsh -NoProfile -File ./tools/localization/import-weblate.ps1 -BaseRef $base -IncomingRef $incoming -Check
if ($LASTEXITCODE) { throw 'Предпросмотр импорта не прошёл' }
```

Сверьте статус `PASS`, пустой список конфликтов и точный список согласованных ключей и значений. После согласования создайте рабочую ветку и используйте те же SHA в том же сеансе PowerShell.

```powershell
git switch -c codex/weblate-uk-pilot-import
if ($LASTEXITCODE) { throw 'Не удалось создать рабочую ветку' }
pwsh -NoProfile -File ./tools/localization/import-weblate.ps1 -BaseRef $base -IncomingRef $incoming -Apply
if ($LASTEXITCODE) { throw 'Импорт не прошёл' }
pwsh -NoProfile -File ./tools/tests/Invoke-LocalizationChecks.ps1 -BaseRef origin/master
if ($LASTEXITCODE) { throw 'Localization checks не прошёл' }
git diff --stat origin/master
```

Перед отправкой синхронизированного PR проверьте diff и сохраните SHA и URL сырого предложения в описании. После согласованного слияния и закрытия сырого PR получите свежие ссылки `origin/master` и `origin/weblate/intake`. Проверьте, что принятый коммит есть в истории нового `master`, а текущая `origin/weblate/intake` является его предком. Отправьте проверенный SHA в `refs/heads/weblate/intake` обычным `git push origin "<SHA>:refs/heads/weblate/intake"`. При отказе Git остановитесь и проверьте, кто и почему обновил ветку. Время push и оба SHA понадобятся для проверки GitHub App.

После обновления сверяйте и внешний SHA, и последний коммит рабочей копии Editor. Weblate может автоматически объединить исходный коммит приложения и production-импорт, образовав локальный merge-коммит. Если очередь показывает исходящие коммиты, сравните дерево Git-экспорта с принятым SHA и перечень коммитов. При одинаковых деревьях исходящие коммиты не требуют новой публикации. Если нужно выровнять локальную историю, сначала убедитесь, что ожидающих переводов нет, сохраните исходящие коммиты и получите подтверждение владельца на операцию обслуживания репозитория. [Обслуживание репозитория](https://docs.weblate.org/en/latest/admin/continuous.html#repository-maintenance)

### Восстановление общей рабочей копии Editor

1. Если обратное обновление оставило исходящие коммиты, запишите SHA локальной и внешней веток. Сохраните локальные коммиты в Git bundle, проверьте его через `git bundle verify` и запишите SHA-256. Сверьте каждое заполненное значение конвертированных экспортов базы Weblate с каталогами принятого Git-дерева. Снимите состояние очереди, журнала, комментариев и предложений. Выполните адресную операцию обслуживания с подтверждения владельца.
2. «Сбросить и повторно применить переводы» может заново создать очередь. В пилоте она содержала 25 463 записи Editor, все пропущены политикой публикации. При такой очереди повторите сверку экспортов. Любое уникальное значение требует сохранения и отдельного решения до очистки.
3. Если владелец отдельно разрешил «Отменить локальные изменения», временно заблокируйте Editor через «Обслуживание репозитория». Под блокировкой ещё раз проверьте SHA, счётчики и отсутствие новых записей в очереди. Выполните согласованную операцию, дождитесь её завершения и зафиксируйте названия операции и событие журнала.
4. После операции сверяйте нулевые значения трёх счётчиков: ожидающие изменения, исходящие и отсутствующие коммиты. Разблокируйте Editor и подтвердите восстановление доступа. При сбое обслуживания снимите временную блокировку после остановки операции и зафиксируйте состояние для разбирательства.
5. Свежим экспортом из базы проверьте Editor, Plugins и Installer. Сопоставьте снимки журнала, комментариев и предложений. Проверьте прежний SHA `weblate/intake`, отсутствие повторного PR и незапланированных событий отправки или получения обновлений. Дождитесь CI на принятой ревизии и проверьте украинский интерфейс на её Windows-артефакте. При приёмке пилота зафиксируйте точную строку FBV с `%x [%s]` и подчёркивание мнемоники «б» у пункта «Прибрати зовнішній розділ» в режиме клавиатурной навигации. Для проверки вызова команды используйте документ, где пункт доступен, и фиксируйте изменение структуры отдельно.