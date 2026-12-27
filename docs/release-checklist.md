# Чек-лист выпуска

> Тип: Действующая инструкция. Предрелизная проверка Win32 и x64.

Это рабочий порядок подготовки нового выпуска, а не отчёт о том, что проверки уже выполнены. Записывайте commit, версию EXE, SHA-256, ОС и фактический результат каждого применимого пункта.

## Перед сборкой

Проверьте `src/version.h` и выполните штатную синхронизацию версии. Убедитесь, что выбранная ревизия, submodules, локализация и рабочее дерево соответствуют содержимому выпуска. Незакоммиченные изменения нельзя незаметно выдавать за результат чистого тега.

Сверьте [TODO](todo.md), [статус проверок](testing/verification-status.md) и открытые блокирующие issues. Исторический PASS, результат по исходникам и настоящий runtime PASS — разные основания.

## Проверка реализации

Для кандидата фиксируйте SHA ручного Build FULL, результаты его обязательных заданий, идентификаторы Portable ZIP и NSIS, а также доказательства проверки чистой установки, обновления, удаления и пользовательских данных. Сверяйте происхождение пакетных файлов с SHA сборки. Результаты отдельных инженерных workflow добавляйте к приёмке кандидата. [Граф CI/CD](ci-cd-architecture.ru.md), [пример приёмки 2.1](ci-cd-optimization-2.1-acceptance.ru.md).

```powershell
# В одноразовой Windows-среде после принятия версии кандидата.
$version = '3.1.0-rc'
foreach ($platform in 'Win32','x64') {
    pwsh -NoProfile -File ./tools/build/build.ps1 -Configuration Release -Platform $platform -ReleaseVersion $version
    if ($LASTEXITCODE) { throw "Build failed: $platform" }
}
foreach ($platform in 'Win32','x64') {
    pwsh -NoProfile -File ./tools/build/build-shell-integration.ps1 -Platform $platform -SkipUpx
    if ($LASTEXITCODE) { throw "Shell build failed: $platform" }
}
pwsh -NoProfile -File ./tools/build/build-fbv-verb-mui.ps1
if ($LASTEXITCODE) { throw 'FBV MUI build failed' }
# Для локального FULL сохранить hosted receipts успешного Build того же SHA в
# out/tests/required-ci-runtime/clipboard-ole.json и out/x64/tests/required-ci-runtime/clipboard-ole.json.
# Скрипт проверяет текущий EXE и build provenance: несовпадающий бинарник блокирует FULL.
# Проверить только необходимые рабочие профили, не включать регистрацию COM на рабочей системе.
foreach ($platform in 'Win32','x64') {
    $prefix = if ($platform -eq 'x64') { 'out/x64' } else { 'out' }
    $verification = [guid]::NewGuid().ToString('N')
    pwsh -NoProfile -File ./tools/build/verify-release.ps1 -Configuration Release -Platform $platform -ReleaseVersion $version -FullValidation -AllowUserComRegistration -VerificationReport "$prefix/build-provenance/ReleaseVerification-Release.json" -VerificationId $verification
    if ($LASTEXITCODE) { throw "FULL failed: $platform" }
}
pwsh -NoProfile -File ./tools/tests/test-docx-architecture-matrix.ps1 -Configuration Release -ReleaseVersion $version
if ($LASTEXITCODE) { throw 'DOCX architecture matrix failed' }
```

Перед tag/релизом выполните весь обязательный FULL-контур и запишите результаты [ручной регрессии](testing/manual-regression.md) отдельно. Windows 10 до следующего выпуска не является обязательным ручным gate: пользователь проверит опубликованную версию (POST-RELEASE). Недоступные Windows 7, DPI/locale и High Contrast отмечаются NOT RUN/DEFERRED. В автоматический контур входят редактирование и сохранение, Undo/Redo, ZIP/RAR, поиск и массовая замена, таблицы, скрипты, диагностика, импорт/экспорт и installed/portable-изоляция. Реальный OLE Clipboard требует отдельного GitHub-hosted logon; локально можно принять только проверенное свидетельство успешного Build того же SHA, не выдавая его за локальный запуск.

Изменения поиска требуют [regex-проверок](testing/regex-regression.md), орфографии — [проверок словарей](testing/spellcheck.md), системной интеграции — [Shell-матрицы](testing/shell-integration.md). Проверку Windows 7, интерактивного UAC и переходов между мониторами записывайте как `NOT RUN`, пока её не выполнили в соответствующей среде.

Для следующего предварительного выпуска после опубликованного v3.0.12 используйте [единый отчёт приёмки](final-consolidation-acceptance.ru.md). Рабочее обозначение — `3.1.0-rc`, тег — `v3.1.0-rc` после утверждения. Перед сборкой по утверждённому тегу задайте базовую версию `3.1.0` и проверьте, что имена Setup, Portable и Symbols сохраняют суффикс `-rc`. Для Win32 и x64 Release действуют следующие проверки. Базовая версия и суффикс — после согласования владельцем.

- Согласуйте одну итоговую ревизию релизного кандидата. На её SHA выполните [GitHub Actions Build](../.github/workflows/build.yml) на ветке с `full_validation: true`, `diagnostic: none` и `rehearsal_version: 3.1.0-rc` после принятия базы версии. При пустом `rehearsal_version` выполняется обычный FULL. Введённую версию проверяют против `src/version.h`; веточная репетиция не создаёт тег и не имеет прав публикации. Зафиксируйте результат обоих редакторов. Обычный Build после слияния служит проверкой интеграции.
- На том же SHA зафиксируйте результаты Build (Win32), Native x64, ASan FULL, UBSan FULL, Script lint, Documentation checks, Package, Community Runtime и Description Paste. В Pull/Push ветки публикация отключена; на ручном FULL сохраняются пакеты и кандидат manifest как артефакты. Используйте результаты заданий единого полного прогона. Повтор нужен при сбое или отсутствии результата на согласованной ревизии.
- Проверьте блокеры компиляции и тестов EPUB ABI, отказов CLI, Shell Drop, ESLint, аннотаций XML и позиционной замены по [отчёту финальной проверки](xml-search-engine-2.0-pre-release-blockers.ru.md). Свяжите результаты с SHA кандидата.
- Завершите PVS-Studio обеих архитектур на той же ревизии после исправлений. Сверьте полный экспорт, классификацию L1–L3 и повторный анализ. Запишите фактические результаты Clang-Tidy и Cppcheck.
- Подтвердите пользовательскую приёмку [многострочного поиска и замены](xml-search-engine-2.0-acceptance.ru.md), включая пример TaKir, ввод с клавиатуры, счётчик на больших FB2, отмену и историю. Запишите фактические результаты Windows 7 SP1 125%, Windows 10 и Windows 11 100%/150%, Portable и Installed, светлой и тёмной тем, высокого контраста и двух мониторов с разным DPI.
- Включите в приёмку результаты Script lint и Community Runtime актуальной сборки. Локальная приёмка исправлений JavaScript после анализа PVS-Studio уже проведена. [Результаты приёмки](pvs-studio-js-quality-1.0-acceptance.ru.md)
- На NSIS-кандидатах обеих архитектур в изолированной Windows-среде проверьте чистую установку, запуск установленной версии, обновление с официальной версии 3.0.12 и деинсталляцию. Сравните SHA-256 изменённого пользователем `blank.fb2` до и после обновления и деинсталляции. Используйте [существующий установочный тест](../tools/tests/test-embedded-template-installer.ps1).
- На подготовленной Windows 7 SP1 запустите совместимый Win32 установленный редактор и создайте книгу из встроенного шаблона.
- Проверьте фактический первый клавиатурный ввод в новой книге с естественным фокусом и положением каретки.

Для документационных правок отдельно проверяются локальные ссылки, якоря, отсутствие ссылок на диск разработчика и сохранность защищённых данных тестов. В сопровождении этого пакета есть отдельный Python-проверяющий и workflow; это не замена проверкам приложения.

## Сборка артефактов

```powershell
# Только после получения обеих проверок FULL на согласованной ревизии.
$tag = 'v3.1.0-rc'
foreach ($platform in 'Win32','x64') {
    $prefix = if ($platform -eq 'x64') { 'out/x64' } else { 'out' }
    $receiptPath = "$prefix/build-provenance/ReleaseVerification-Release.json"
    $verification = (Get-Content -LiteralPath $receiptPath -Raw | ConvertFrom-Json).verificationId
    pwsh -NoProfile -File ./tools/build/create-release.ps1 -Configuration Release -Platform $platform -ReleaseTag $tag -Prerelease -FullValidation -SkipBuild -SkipPropertyHandlerBuild -SkipFbvVerbMuiBuild -SkipReleaseVerification -VerificationReport $receiptPath -VerificationId $verification
    if ($LASTEXITCODE) { throw "Packaging failed: $platform" }
    pwsh -NoProfile -File ./tools/build/verify-artifacts.ps1 -Platform $platform -ReleaseTag $tag
    if ($LASTEXITCODE) { throw "Artifact verification failed: $platform" }
}
pwsh -NoProfile -File ./tools/build/new-update-manifest-candidate.ps1 -ArtifactsRoot out/artifacts -X64ArtifactsRoot out/x64/artifacts -OutputPath out/release/update.xml -ReleaseTag $tag -IncludeX64
if ($LASTEXITCODE) { throw 'Manifest generation failed' }
pwsh -NoProfile -File ./tools/build/validate-update-manifest.ps1 -ManifestPath out/release/update.xml -ExpectedReleaseTag $tag -RequireX64 -Feed PrereleaseFeed
if ($LASTEXITCODE) { throw 'Manifest validation failed' }
pwsh -NoProfile -File ./tools/build/new-release-notes.ps1 -Version $tag -OutputPath out/RELEASE_NOTES.md
if ($LASTEXITCODE) { throw 'Release notes generation failed' }
```

Проверьте отдельно `out/artifacts` (Win32) и `out/x64/artifacts` (x64): setup, portable, symbols и `SHA256SUMS.txt`. CI формирует третий каталог `out/release-collection/artifacts` только после проверки двух исходных закрытых наборов. Сверяются все имена и хеши, отсутствие лишних файлов и дублированных строк контрольных сумм; manifest сверяется с собранными setup и portable перед публикацией. Для 3.0.9 основная линия имеет имена `FictionBookEditorNext-3.0.9-win32-*`. Для следующих версий и prerelease точные имена определяются release-скриптом и manifest, а не ручной догадкой по тегу.

Проверьте происхождение и независимую валидацию Core/Integration stages. Portable получается из Core; вход NSIS формируется из Core **и** Integration. Сам по себе готовый portable ZIP не подтверждает полноту installer-интеграции.

Редактор, CLI и плагины выпускаются отдельно в Win32 и x64. Отдельно проверяйте PE каждого нативного комплекта, двухархитектурную интеграцию Shell и восемь DOCX matrix случаев с текущими provenance и сравнением нормализованных DOCX частей. В FULL на обеих архитектурах проверяйте 25 верхних P0, 10 вложенных binary-dirty, 63 XML Search, 10 XML Count, полный OLE и Portable GUI, отдельно обязательные сценарии Save/Recovery, включая отказ очистки и повторный старт. Исторические `-win7-` aliases выпуска 3.0.8 RC1 не являются текущей самостоятельной сборочной линией и не включаются в обязательный перечень новых артефактов.

## Метаданные и публикация

Теги `vX.Y.Z` обозначают стабильный выпуск; prerelease-теги содержат суффикс. В истории проекта встречаются `-rc.1` и `-rc2`: не переименовывайте опубликованные теги ради унификации.

Сборка артефактов сама по себе не должна публиковать рабочий update feed. Tag workflow готовит candidate manifest; публикация обновляет нужный feed только после появления соответствующих release-артефактов. Для prerelease меняется prerelease-feed, для стабильного выпуска — feeds согласно действующему workflow.

Проверьте candidate через `validate-update-manifest.ps1` с параметрами актуального сценария. URL, версия и SHA-256 feed должны указывать на установщик **этого же** опубликованного тега. Сохраните соответствующий `symbols.zip` для разбора дампов.

**Текст GitHub Release — действующий источник пользовательских примечаний.** Файл в `docs/release-notes` является сопровождаемым конспектом/начальным текстом. `new-release-notes.ps1` не должен стирать вручную отредактированное body существующего Release. При актуализации репозиторного конспекта сверяйте основные изменения и ограничения, но не подменяйте механизм публикации автоматическим перезаписыванием.

В [каталоге выпусков](release-notes/README.md) должны присутствовать отдельные записи опубликованных RC. Для 3.0.8 сохранены только реально опубликованные RC1/RC2; стабильный выпуск не создаётся.

## Основания остановить публикацию

Неустранённая ошибка обязательного gate; потеря данных или нарушение сохранения/Undo в применимом ручном сценарии; неполный/неверный пакет; отсутствие обязательного provenance; несовпадение версии, URL или хеша manifest; ошибочное объявление непроведённых проверок успешными.

Не превращайте любой `NOT RUN` в автоматический FAIL, но явно решайте, допустим ли конкретный пробел покрытия для данного релиза. Такое решение должно быть записано, а не подразумеваться.

## Основания

- [tools/build/create-release.ps1](https://github.com/sklart/fictionbook-editor-next/blob/1ad7c507d1edcd0ca132589fe5a9f16a5574253d/tools/build/create-release.ps1)
- [tools/build/new-release-notes.ps1](https://github.com/sklart/fictionbook-editor-next/blob/1ad7c507d1edcd0ca132589fe5a9f16a5574253d/tools/build/new-release-notes.ps1)
- [docs/release-checklist.md](https://github.com/sklart/fictionbook-editor-next/blob/1ad7c507d1edcd0ca132589fe5a9f16a5574253d/docs/release-checklist.md)
- [docs/architecture/runtime-packaging.md](https://github.com/sklart/fictionbook-editor-next/blob/1ad7c507d1edcd0ca132589fe5a9f16a5574253d/docs/architecture/runtime-packaging.md)
