# FBE Next. Dependency Security Hardening 1.0

Статус — **PARTIALLY ACCEPTED**. Ветка основана на merge-коммите `2ddef9f8be4a`. Закреплённые версии на этой ревизии сверены с фактическим составом production. Отдельная оценка продукта сохраняет исходный статус, код, SHA-256 и канарейку строгого OSV. [Инвентаризация](evidence/dependency-security-hardening-1.0/inventory.json), [первичная проверка](evidence/dependency-security-hardening-1.0/validation.json).

## Решения по advisory

| Advisory | Решение | Основание |
| --- | --- | --- |
| OSV-2022-882, Hunspell | UNDER INVESTIGATION | Pin 1.7.6 содержит f646de7d4f75 для родственного дефекта #1095. Публичная запись OSV с исходным инцидентом OSS-Fuzz остаётся без известной границы исправления. FBE вызывает штатную функцию подсказок на словах документов и настроенных словарях. |
| OSV-2020-2308, libheif / libde265 | UNDER INVESTIGATION | В Win32 Release декодер libde265 статический, загружаемые плагины отключены. Pin 1.1.3 содержит исправление d6bf73e765b7 для CVE-2023-27103 в той же функции. Связь между двумя отчётами публично не установлена. |
| OSV-2023-1129, libheif | UNDER INVESTIGATION | Pin 1.23.7 содержит upstream-исправление 22b6266bf03a для GHSA-hg7q-rjr2-8x46 и поддерживает overlay. У исходной записи OSV отсутствует опубликованное подтверждение эквивалентности. |
| OSV-2026-343, PCRE2 | NOT AFFECTED в проверенной Win32 Release | Сборка включает PCRE2-16. В 11 PDB точного compiled-артефакта присутствует положительный контроль pcre2_compile_16 в FBE и отсутствует затронутый pcre2_compile_32. |
| CVE-2026-85091, zlib | NOT AFFECTED в проверенной Win32 Release | В тех же PDB есть deflate/inflate и отсутствуют gzopen, gzwrite и gzclearerr. |

[Официальные записи и Git-история](evidence/dependency-security-hardening-1.0/supplemental-coverage.json), [точные PDB](evidence/dependency-security-hardening-1.0/validation.json).

Безопасная проверка штатного импорта на принятой сборке охватила HEIF с поворотами, граничные параметры, отказ повтора свойства поворота и сохранение с повторным открытием FB2. Корпусный тест Hunspell прошёл. Один и тот же тест словарей прошёл в трёх контролируемых TEMP-каталогах, а штатная обёртка воспроизвела сбой повторной замены пользовательского файла. Для расхождения сохраняются обе группы результатов. Диагностическая сборка оснастки семь раз прошла проверку в изолированных каталогах и не захватила отказ ReplaceFile. Причина отказа обёртки остаётся открытой. [Проверки импорта и словарей](evidence/dependency-security-hardening-1.0/validation.json).

На SHA d014437d08ec обе выбранные проверки ASan и обе UBSan прошли. Это импорт изображения с сохранением и повторным открытием, а также прокрутка с проверкой орфографии и сохранением несохранённых правок. Зависимости Hunspell и image stack внутри этих прогонов не инструментированы. В веточном CI строгий OSV сохранил FAIL, код 2 и Canary PASS, а отдельный шаг оценки продукта сформировал REVIEW_REQUIRED с совпадающими входами. [Выбранные ASan/UBSan](https://github.com/sklart/fictionbook-editor-next/actions/runs/49495630091), [OSV](https://github.com/sklart/fictionbook-editor-next/actions/runs/49495625424).

## Охват и обновления

Scintilla, WTL, UPX, LunaSVG, PlutoVG и NSIS UAC fork имеют отдельные записи с точными деревьями, данными NVD, upstream-источниками и локальными отклонениями. Отсутствие результата поиска в одной базе сохраняет статус неполного охвата. Монитор стабильных обновлений выделил OpenJPEG для ручного решения. Pin d33cbecc148d содержит обязательное исправление 91d08b11a727, которое отсутствует в более раннем теге v2.5.4. [Реестр неполного охвата](evidence/dependency-security-hardening-1.0/supplemental-coverage.json), [инвентаризация обновлений](evidence/dependency-security-hardening-1.0/inventory.json).

В итоговом комплекте SHA 61d720ffa881 решения PCRE2 и zlib повторно подтверждены на всех 14 PDB из контрольного production-архива. Проверены положительные контроли символов и отсутствие затронутых функций. Состав библиотек совпал с исходной принятой ревизией. Строгий статус сканера сохранён. [Оценка итоговой сборки](evidence/release-3.0.12-final-acceptance/product-security.json), [символы](evidence/release-3.0.12-final-acceptance/production-symbols.json).

## Контракт отчётности

Шаг строгого OSV сохраняет исходный код завершения и `summary.json`. Следующий шаг выпускает `product-assessment.json`. Доказательное решение привязано к advisory, точному pin, области применения, деревьям исходников и упаковки, дате и крайнему сроку повторной проверки. Смена хотя бы одного из этих проверяемых условий требует нового решения. Любая неподтверждённая обязательная зависимость и неразрешённая запись сохраняют `REVIEW_REQUIRED`. Канарейка с отказом или ошибка сканера дают продуктовый статус `UNVERIFIED`. [Реестр применимости](evidence/dependency-security-hardening-1.0/product-applicability.json).
