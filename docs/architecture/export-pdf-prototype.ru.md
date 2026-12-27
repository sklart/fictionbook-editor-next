# ExportPDF 1.0 для FBE Next 3.2.0

## Этап 0. База и интеграция

Ветка `feature/print-pdf-export-1.0` создана отдельно от импорта, от `develop/3.2.0` на `46d74059ee541732386ab69987bdf731223db921`. Соглашения проекта сохраняют C++17, MSVC v143 14.44, Win32 и x64. В существующем контракте `IFBEExportPlugin2::Export` получает read-only `IFBEDocumentSnapshot`, а CLI передаёт назначение через `IFBEExplicitExportTarget`. Локальная COM-активация и форматный каталог работают через `Plugins/plugins.json`. Отдельные C ABI экспортёров нужны их указанным потребителям. Формальный контракт MIDL текущей базы прошёл штатный v2 ABI fixture на Win32/x64.

`PluginApiV2.cpp` и `PluginExecutionController.cpp` создают snapshot редактора. `ExportFileTransaction.h` и `ConvertFile.cpp` задают штатные пути безопасной публикации. `Fb2Metadata`, `Fb2BinaryInspector`, `Fb2CoverImage`, DOCX и HTML дают существующие способы чтения описания, ресурсов и разбора элементов. Оформление DOCX/HTML полезно как набор соответствий, книжному PDF требуется собственная модель пагинации. `PluginSettingsStore.h` и `PluginOptionsTabs.h` применимы для профилей и UI. Снимок нужно перевести в значения в правильном COM apartment, вёрстку выполнять на рабочем потоке.

## ADR. PDF writer и типографика

| Кандидат | Результат |
|---|---|
| libharu 2.4.6 | Нативная сборка Win32/x64 и PDF smoke прошли. Русский, украинский, польский и чешский текст BMP извлекается. U+1F600 исчезает на обеих архитектурах. Writer отклонён для текущего набора требований. [Upstream](https://github.com/libharu/libharu/releases/tag/v2.4.6) |
| PoDoFo | Альтернатива PDF writer с собственным набором зависимостей. Проверена документация. Его интеграция с готовыми glyph runs и запуск на Win7 не прототипировались. [Upstream](https://github.com/podofo/podofo) |
| Cairo 1.18.6 + DirectWrite | Предпочтительный кандидат. Нативный MSVC proof создал PDF 1.7 с CID/Unicode map, встраиванием трёх начертаний, закладками, ссылкой и геометрией A5. Проверены обычные Unicode-символы и U+1F600. [Cairo](https://www.cairographics.org/) · [DirectWrite](https://learn.microsoft.com/windows/win32/api/dwrite/nn-dwrite-idwritetextlayout) |

Точный архив Cairo 1.18.6: SHA256 `1c767308174337a74694da0f3ec069c271452163a1ef4540964c50c301f157d4`. Лицензии LGPL-2.1 / MPL-1.1. Pixman 0.46.4: SHA256 `d09c44ebc3bd5bee7021c79f922fe8fb2fb57f7320f55e97ff9914d2346a591c`, permissive copyright notice из upstream COPYING. Статический PoC собран MSVC с zlib 1.4 проекта. Форму поставки, тексты лицензий, исходники/релинковку и проверку безопасности зависимостей нужно установить до добавления в release pipeline. Для проб libharu SHA256 `ec8f327520d1d354ce58b5d2af75b64f380cddc522437c169463b39760921348`.

Независимые проверки использовали libqpdf 12.4.2 через pikepdf 10.18.3 и MuPDF. Нативные экземпляры Win32/x64 по 29 852 байта, с проверенным текстом и совпадающими координатами. MediaBox A5 419,53 × 595,28 pt, левые поля 68,03 и 42,52 pt. Сборочные EXE 914 944 B и 1 084 928 B с включённым writer. Размеры не выражают прирост установленного редактора.

Дополнительный эталон из синтетического FB2 построен fpdf2 2.9.0 и HarfBuzz через uharfbuzz 0.57.0. Проверены XSD, таблица, изображение, видимые начертания, NBSP, SHY, арабский образец отдельно, извлечение текста, геометрия, две закладки и внутренняя ссылка. Эталон служит контролем PDF-проверок и выбора backend. Нативный тест пока использует простые glyph clusters и фиксированные координаты. Он подтверждает передачу исходного Unicode через writer. Полная сегментация, layout сложных письменностей и пагинация со сносками остаются задачей B1/B2.

В B1 отдельная модель печати должна сохранять логические абзацы, inline styles, списки, таблицы и идентификаторы. DirectWrite предоставляет метрики и позиционирование, immutable page plan передаёт glyph IDs, кластеры и координаты двум потребителям. Экспорт передаёт текст и кластеры в Cairo, предпросмотр читает ту же геометрию. Нужны bounded пересчёт TOC, распределение примечаний и проверка переполнения. Права встраивания проверяются до выбора лица. В пробе разрешены только известные лица DejaVu Sans с `fsType=0`. Проверка импорта Win7 и фактического запуска нужны до утверждения зависимости и UI.

Первый отдельный модуль B1 — `src/export-pdf/PrintPageGeometry`. Он принимает профиль в миллиметрах, выдаёт геометрию в PDF points, проверяет размеры/поля и применяет припуск ровно один раз. Зеркальность зависит от физического номера страницы. Нативный Cairo proof использует этот модуль. Адресный тест покрывает A5, A4, A6, B5 ISO, Letter, 6×9, пользовательский формат, поворот, обе страницы разворота и ошибки параметров.

Предварительный Win7 SP1 x64 smoke старого прототипа после добавления app-local CRT сгенерировал PDF, который прошёл те же независимые проверки. Win32 сначала остановился из-за отсутствовавших UCRT и MSVCP140. Завершение повторного Win32 запуска не подтверждено. На этапе разработки оставлены только хостовые прогоны, совместимость поставки Win7 проверяется при адресной приёмке.

Планируемые точки изменений — независимый проект `src/export-pdf/ExportPDF.vcxproj`, converter/settings ID `export-pdf`, плагин в runtime и существующих GUI batch/CLI, адресный тестовый контур. Статус продукта — NO-GO до B1/B2/B3 и адресной приёмки.

## Повторение на хосте

`tools/prototypes/export-pdf/run-host-smoke.ps1` принимает корни исходников и сборки Cairo, архивную библиотеку zlib, каталог DejaVu Sans и Python с pikepdf/PyMuPDF. C++ компилируется с `/W4 /WX`. Тест и нативный PDF, PNG и JSON появляются в `out/prototypes/export-pdf`.

Для подготовительной сборки использовались Meson 1.10.0, Ninja 1.13.0 и developer shell v143 той же разрядности. Временный исходный каталог Cairo содержит распакованный Pixman в `subprojects/pixman` и local zlib subproject, который выставляет `zlib_dep` с include из pinned zlib и уже собранным `libzs.lib` с `/MD`. В двух wrap-файлах `directory` соответствует именам этих каталогов. Параметры настройки: `--wrap-mode=nodownload --force-fallback-for=zlib,pixman-1 --buildtype=release --default-library=static -Db_vscrt=md -Dc_args=/D_WIN32_WINNT=0x0601 -Dcpp_args=/D_WIN32_WINNT=0x0601 -Dauto_features=disabled -Ddwrite=enabled -Dzlib=enabled`. Цели Ninja — `src/libcairo.a` и `subprojects/pixman/pixman/libpixman-1.a`.
