# Усиление контроля зависимостей (#91)

Исходная ревизия `396316dcfa4201a4f76a92cb6f66e90f8a98a609` уже содержит обновление PCRE2 10.50. Адресный официальный OSV API на точном pin `0553d50c83f3862d5100518110f83ff7f7fe3e49` вернул пустой результат. Прежняя OSV-2026-343 устранена предыдущим обновлением.

## zlib

Обновлён gitlink с `da607da739fa6047df13e66a2af6b8bec7c2a498` (1.3.2) на `99623ef7097352da7993ba614161fd6a311e046e` (1.4). [Релиз](https://github.com/madler/zlib/releases/tag/v1.4) содержит [официальный исправляющий коммит](https://github.com/madler/zlib/commit/df84af25dc1942490e1d1c899a07619152a46148), что подтверждено upstream compare API (ahead 109, behind 0). [CVE-2026-85091](https://osv.dev/vulnerability/CVE-2026-85091) в старом pin присутствует, в новом точном pin отсутствует по OSV querybatch. Версия в THIRD-PARTY-NOTICES и тесте обновлена. zlib 1.4 добавляет префикс `lib` статической библиотеке Windows. Штатный build-zlib обеспечивает совместимость существующих потребителей через копию новой библиотеки под ранее ожидаемым именем.

## Идентификация vendored-компонентов

Проверены Git blob SHA исходников относительно официальных release-деревьев. В LunaSVG и PlutoVG все upstream-файлы include/source совпали, для UPX сверены digest zip и SHA-256 извлечённого EXE. Адресный OSV API по трём точным upstream Git SHA вернул пустой ответ. Это проверенный источник идентификации и дополнительный результат поиска, но не полноценное доказательство отсутствия дефектов.

| Компонент | Upstream Git SHA | Точное дерево FBE | Сверка |
| --- | --- | --- | --- |
| [LunaSVG 3.5.0](https://github.com/sammycage/lunasvg/tree/v3.5.0) | `83c58df8103dc7dca423dfd824992af94d49bed6` | `17b573035fcd621e79a0bdbe4b8ce89d701082e5` | 20/20 include/source, дополнительные локальные MSBuild-файлы |
| [PlutoVG 1.3.3](https://github.com/sammycage/plutovg/tree/v1.3.3) | `bbd91f0d06a71491691b36330f29dffa4af87ccf` | `43be619bdd8a671c0f94396e5e9d2fae6ab89f2a` | 22/22 include/source |
| [UPX 5.3.1](https://github.com/upx/upx/releases/tag/v5.3.1) | `19d7042e774bf70860c266a5770dc2f9b6729dac` | `fbb5cb9d834e4520fad4bbeed62a3af6ccf4c032` | Архив `2241AD04F82F801BA47AA58C3FE8A01E9EA3235389B1950122BF2C0E2585787F`, payload и bundled EXE `3E47C1F34EBE98CFDD3A3C0C1C94CF28FA299B41957B147A5289A0289D6EE7BF` |

Scintilla, WTL, UAC fork имеют независимую проверку происхождения и ограничения, описанные в [supplemental coverage](evidence/dependency-security-hardening-1.0/supplemental-coverage.json). Для них не найден подтверждённый Git SHA или идентификатор пакета именно этой OSV-базы. Строгий результат остаётся incomplete.

## Оставшиеся предупреждения

На закреплённых последних стабильных версиях Hunspell 1.7.6 и libheif 1.23.7 официальный OSV API подтверждает следующие записи. У каждой отсутствует событие `fixed`. Предыдущая проверка на схожие upstream-исправления не установила эквивалентность инцидентов. [Незакрытая upstream проблема передачи метаданных OSS-Fuzz](https://github.com/google/oss-fuzz-vulns/issues/51) описывает в том числе устаревшие сведения о libheif. Без подтверждённой границы исправления статус сохраняется.

- [OSV-2022-882](https://osv.dev/vulnerability/OSV-2022-882) — Hunspell `15faca15532b34db3106d50f162e5edc2503d6d6`, OSS-Fuzz 51218, `SfxEntry::test_condition`.
- [OSV-2020-2308](https://osv.dev/vulnerability/OSV-2020-2308) — libheif `12a259a5882dd99d45ec5fc77e296a3b620d1e2e`, OSS-Fuzz 30568, `derive_collocated_motion_vectors`.
- [OSV-2023-1129](https://osv.dev/vulnerability/OSV-2023-1129) — тот же pin libheif, OSS-Fuzz 63990, `HeifPixelImage::overlay`.

Raw querybatch сохранены в [проверке upstream pins](evidence/native-x64-hardening-osv/upstream-query.json) и [проверке оставшихся зависимостей](evidence/native-x64-hardening-osv/remaining-query.json). Проверка не вводит исключений для известных предупреждений, и итоговый строгий OSV должен завершиться с ошибкой до устранения оставшихся ограничений.

Похожие официальные изменения уже входят в текущие release pins, что проверено через GitHub compare API (ahead, behind 0):

- Hunspell [f646de7d4f75](https://github.com/hunspell/hunspell/commit/f646de7d4f75d763c6e1b26cb704c6f322c50fda), UB в условии SFX, issue #1095. Нет подтверждённой связи с OSS-Fuzz 51218.
- libheif [22b6266bf03a](https://github.com/strukturag/libheif/commit/22b6266bf03a9f016f84a9b57b80e1dd7c79d64a), исправление overlay GHSA-hg7q-rjr2-8x46. Связь с OSS-Fuzz 63990 не установлена.
- libde265 [d6bf73e765b7](https://github.com/strukturag/libde265/commit/d6bf73e765b7a23627bfd7a8645c143fd9097995), проверка индекса slice header (#394). Нет утверждённой связи с OSS-Fuzz 30568.

Для трёх оставшихся предупреждений нет независимой подтверждённой security-правки или опубликованной фиксирующей версии. Остаются три обязательные зависимости с неполной идентификацией.

Три доказанных vendor-идентификатора включены в существующий строгий OSV API querybatch. Допуск действует только при точном совпадении версии, Git-дерева и чистого vendor checkout. Другие версии или изменения возвращают unrecognized; advisory и ошибки сканера сохраняют прежние ненулевые коды завершения. Регрессионный тест проверяет три точных случая, неизвестную версию, неизвестный компонент и изменённый vendor checkout. Все восемь комбинаций прежнего контракта выхода и ошибка запуска сканера прошли; контракт продуктовой оценки также прошёл.

## Адресные проверки

- Штатная Release-сборка статической zlib на v143 / MSVC 14.44 для Win32 и x64 завершилась успешно. Адресная программа C на обеих архитектурах подтвердила `zlibVersion() == 1.4` и побайтный roundtrip 64 КиБ через `compress2`/`uncompress`.
- SHA-256 `zs.lib` и upstream-имени `libzs.lib` совпали Win32 `260EAFD14A44AA71CA0BC45230DC2E365A03168B31B517204B9E4FC848EB689E`, x64 `26495C7C62B9A160540F1E065703FDEA1C914D1C3C8BD4600ACD2CF6F371460B`.
- Win32 `test-profile-archive.ps1` прошёл, включая rollback, проверку reparse, ZIP v1/v2, checksums и отклонение небезопасного архива; `test-third-party-notices.ps1` прошёл.
- Единственный полный строгий OSV-скан выполняется после интеграции вместе со штатным CI. Предварительные адресные OSV API результаты зафиксированы выше.
