# Сервисные инструменты зависимостей

> Отдельная справка о служебных сценариях. Базовые команды сборки находятся в [building.md](../building.md).

Для контроля upstream-обновлений исходников `Scintilla`, `Lexilla`, `PCRE2`
и `Hunspell`, а также `libheif` и `libaom`
добавлены отдельные сервисные сценарии:

```powershell
.\tools\build\check-third-party-updates.ps1
.\tools\build\download-third-party-updates.ps1
.\tools\build\apply-third-party-update.ps1 -Dependency scintilla
.\tools\build\apply-third-party-update-and-test.ps1 -Dependency pcre2
.\tools\build\build-hunspell.ps1
.\tools\build\update-third-party-dependency.ps1 -Dependency aom
.\tools\build\update-third-party-dependency.ps1 -Dependency libheif
```

Первый сценарий показывает локальную и удалённую версии и сообщает, где
доступно обновление. Второй скачивает ZIP-архивы исходников в
`tmp\third-party-updates` и раскладывает их по отдельным каталогам вида
`<dependency>-<version>` вместе с `download-metadata.json`.

При необходимости можно ограничить набор зависимостей:

```powershell
.\tools\build\check-third-party-updates.ps1 -Dependency scintilla,lexilla
.\tools\build\check-third-party-updates.ps1 -Dependency development-tools,resource-tools -FailOnUpdate
.\tools\build\check-third-party-updates.ps1 -Dependency llvm-runtime,pvs-studio
.\tools\build\download-third-party-updates.ps1 -Dependency pcre2,hunspell
```

`Check third-party updates` запускается по понедельникам в 06:15 UTC и вручную.
Параметр `dependencies` принимает список идентификаторов и групп через запятую.
`all` включает библиотеки, словари, инструменты разработки и генераторы ресурсов.
В CI сохраняются четыре раздела Summary и артефакт `third-party-updates`
с результатами, ревизией и датой. Локальный JSON находится в
`out/third-party-updates/summary.json`. Коды завершения `0`, `1` и `2`
соответствуют нормальному завершению, ошибке проверки и наличию обновления
или ручного разбора при `-FailOnUpdate`.

Сообщение о новом выпуске означает, что требуется оценка совместимости.
Установка и смена закреплённой версии выполняются в отдельной задаче.
Git-ревизии вне стабильных тегов, включая OpenJPEG с исправлением
безопасности, требуют проверки происхождения перед сменой тега.
Инструменты разработки исключены из каталога скачивания и применения
обновлений runtime. [Порядок их сопровождения](../engineering-quality.ru.md#обновления-инструментов).

По умолчанию скачиваются только реально более новые версии. Если нужно
принудительно скачать даже уже текущую версию, используйте
`-AllowCurrentVersion`.

Сценарий `apply-third-party-update.ps1` берёт уже скачанный каталог из
`tmp\third-party-updates` (или явный `-SourcePath`), валидирует структуру
исходников, копирует новый вариант в staging, переносит текущую копию
`third_party\<dependency>` в backup и только после этого подменяет рабочий
каталог. Для безопасной примерки используйте `-WhatIf`.

Сценарий `apply-third-party-update-and-test.ps1` автоматизирует следующий шаг:
после раскладки обновления он запускает правильный build/test-контур для этой
зависимости. Сейчас поддерживаются:

- `scintilla` / `lexilla` -> `build-scintilla.ps1` + `test-scintilla.ps1`;
- `pcre2` -> `build-pcre2.ps1` + `test-pcre2.ps1` +
  `test-pcre2-wrapper.ps1` + `test-pcre2-replace.ps1`;
- `hunspell` -> `build-hunspell.ps1` + `test-spellcheck-dictionaries.ps1`;
- `libheif` / `aom` -> общий `build-libheif.ps1` + `test-image-import-native.ps1`
  (Release Win32, v143 / VC Tools 14.44).

Для `libheif` меняется только gitlink `third_party/libheif`: существующие libaom
и libde265 пересобираются как зависимости, но их версии не обновляются.
Git-подмодули обновляются по официальным тегам без распаковки ZIP и подмены
vendor-деревьев. Для уже применённого обновления можно использовать
`apply-third-party-update-and-test.ps1 -Dependency libheif -SkipApply`.
Dirty-файлы и неиндексированный локальный HEAD требуют отдельного рассмотрения;
инициализированный подмодуль не возвращается к старому gitlink перед проверкой.

Для безопасной dry-run проверки orchestration-потока также можно использовать
`-WhatIf`.

Если нужен единый вход на весь цикл `check -> download -> apply -> build ->
test`, используйте:

```powershell
.\tools\build\update-third-party-dependency.ps1 -Dependency scintilla
.\tools\build\update-third-party-dependency.ps1 -Dependency lexilla
.\tools\build\update-third-party-dependency.ps1 -Dependency pcre2
.\tools\build\update-third-party-dependency.ps1 -Dependency hunspell
.\tools\build\update-third-party-dependency.ps1 -Dependency libheif
```

Этот сценарий сам:

- сверяет локальную и upstream-версии;
- при необходимости скачивает ZIP-архив в `tmp\third-party-updates`;
- передаёт распакованный каталог в `apply-third-party-update-and-test.ps1`;
- запускает правильный build/test-контур для выбранной зависимости.

Полезные флаги:

- `-AllowCurrentVersion` — прогнать тот же цикл даже без новой upstream-версии;
- `-ForceDownload` — перескачать архив заново;
- `-ForceApply` — разрешить повторную раскладку даже для той же версии;
- `-WhatIf` — безопасно посмотреть, что именно сценарий собирается сделать.

Изолированные тесты orchestration без сети и настоящих build/apply операций:

```powershell
.\tools\tests\test-third-party-update-pipeline.ps1
```


## Ограничения

Обновление зависимости — отдельная задача, а не часть реорганизации документации. Не повышайте baseline VC Tools/SDK/CRT и не меняйте vendor-исходники автоматически. Для изменений, затрагивающих Windows 7, нужны проверки импортов и реальный runtime-прогон на целевой системе.

Текущий набор редактора: Scintilla 5.7.0 и Lexilla 5.6.0. Обе библиотеки собираются в режиме C++20 через upstream makefiles. UPX 5.3.1 хранится как необязательный инструмент сборки; стандартная сборка сохраняет `EnableUpx=false` и поддерживает `-SkipUpx`. Файлы лицензии находятся в `tools/upx`. UPX 5.3.1 отклоняет тестовый PE с GUARD_CF без принудительного обхода; [сведения о проверке](../upx-5.3.1.md).

Временные каталоги runtime-тестов помечаются владельцем и при следующем тестовом запуске очищаются после аварийного завершения владельца. При ошибке в `out/tests/runtime-failure` сохраняются подходящие диагностические файлы размером не более 5 МиБ каждый и не более 20 МиБ на запуск (максимум 500 файлов); `artifact-summary.txt` показывает число сохранённых и пропущенных файлов. Исполняемые файлы, DLL, дампы и полная копия сборки автоматически не сохраняются. Явный `-KeepArtifacts` оставляет каталог целиком для отдельного расследования.
