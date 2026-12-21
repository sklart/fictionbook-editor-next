# Pre-Release Hardening 1.0 — повторная оценка Hunspell и HEIF

Проверка 21 декабря 2026 года, исходный master `d0d558a334d0fb3c3171590bfe600588313d95d9`. Статус трёх оставшихся предупреждений — **UNDER INVESTIGATION**. Эта оценка уточняет [предыдущий отчёт Dependency Security Hardening 1.0](dependency-security-hardening-1.0.ru.md) для Issue №91. Она не изменяет строгий OSV, реестр его исторических результатов или политику выхода при обнаруженной ошибке.

## Закреплённые версии и наличие официальных исправлений

| Компонент | Pin | Последний официальный релиз | Сравнение pin с upstream master |
| --- | --- | --- | --- |
| Hunspell | `15faca15532b34db3106d50f162e5edc2503d6d6` | [v1.7.6](https://github.com/hunspell/hunspell/releases/tag/v1.7.6) | +86 коммитов; связь с OSV-2022-882 в сообщениях не установлена |
| libheif | `12a259a5882dd99d45ec5fc77e296a3b620d1e2e` | [v1.23.7](https://github.com/strukturag/libheif/releases/tag/v1.23.7) | совпадает с текущим master |
| libde265 | `ba62bf4cfb3242f3bf0a45617ff09e35236e4d82` | [v1.1.3](https://github.com/strukturag/libde265/releases/tag/v1.1.3) | +4 коммита; нет ссылки на OSV-2020-2308 |

Теги и сравнения получены независимо через GitHub Releases/latest и Compare API каждого официального репозитория. Все три последних релиза уже закреплены. Установленные upstream исправления связанных дефектов присутствуют в исходниках этих pin, см. ниже. Для трёх конкретных отчётов OSS-Fuzz не найдено удостоверенного отсутствующего исправления или официальной версии, которую можно заменить с подтверждённым эффектом. Переход на произвольное состояние master или неподтверждённый локальный патч не оправдан. Существующие статические настройки Win32/x64 и Windows 7 SP1 сохранены.

## OSV-2022-882, Hunspell

[Запись OSV](https://osv.dev/vulnerability/OSV-2022-882) связывает use-of-uninitialized-value с `SfxEntry::test_condition`, `SfxEntry::add` и `AffixMgr::expand_rootword`. Официальный [YAML](https://github.com/google/oss-fuzz-vulns/blob/main/vulns/hunspell/OSV-2022-882.yaml) не содержит опубликованной фиксирующей ревизии. Исходный инцидент OSS-Fuzz 51218 недоступен при проверке. [Upstream issue #1095](https://github.com/hunspell/hunspell/issues/1095) и [коммит f646de7d](https://github.com/hunspell/hunspell/commit/f646de7d4f75d763c6e1b26cb704c6f322c50fda) подтверждают исправление UB для условия суффикса, которое начинается с `^`. `git merge-base --is-ancestor` подтвердил включение коммита в pin v1.7.6. Но соответствие #1095 первоначальному OSS-Fuzz 51218 публично не установлено.

В FBE путь достижим через `Hunspell_suggest` в `src/fbe/Speller.cpp`; обычный вход — слова из документа и настроенные словари. Новая [upstream политика](https://github.com/hunspell/hunspell/commit/084c589e13a1975d2cbeb353ea8539d83541580f) рассматривает словари как установленные данные, а проверяемое слово как недоверенный ввод. Это не доказательство отсутствия проблемы в FBE: исходная запись не показывает необходимые входные условия. Оставить замечание открытым. Возможный эффект — неопределённое поведение при получении подсказок, включая прекращение работы редактора. Не отключать проверку орфографии и не выдавать подтверждение исправления без связи с исходным инцидентом.

## OSV-2020-2308, libheif / libde265

[Запись OSV](https://osv.dev/vulnerability/OSV-2020-2308) публикует heap-buffer-overflow READ 1 в `derive_collocated_motion_vectors`. Управляемый OSV диапазон относится к libheif Git-истории, тогда как указанная функция реализована в отдельном декодере libde265. FBE вызывает `heif_decode_image` в `src/fbe/ImageImport.cpp`; сборка включает `WITH_LIBDE265=ON`, `WITH_LIBDE265_PLUGIN=OFF` и исключает X265. Путь декодирования статический и существующие ограничения размеров растра не доказывают устранение ошибки внутреннего декодера.

[Коммит d6bf73e7](https://github.com/strukturag/libde265/commit/d6bf73e765b7a23627bfd7a8645c143fd9097995) исправляет проверку индекса заголовка среза в той же функции для [отдельного CVE-2023-27103](https://security-tracker.debian.org/tracker/CVE-2023-27103) / [issue #394](https://github.com/strukturag/libde265/issues/394). Локальная libde265 история является shallow, поэтому локальный отрицательный merge-base результат не достаточен. Официальное [сравнение GitHub](https://github.com/strukturag/libde265/compare/d6bf73e765b7a23627bfd7a8645c143fd9097995...ba62bf4cfb3242f3bf0a45617ff09e35236e4d82) показывает merge-base ровно d6bf73e7, +335 и −0. Исходник pin дополнительно содержит проверку `slice_hdr_idx >= colImg->slices.size()` перед доступом к `slices` в `libde265/motion.cc`. Повторная интеграция указанного патча не нужна. Тождество CVE-2023-27103 и OSS-Fuzz 30568, однако, не подтверждено.

В [обсуждении OSS-Fuzz-vulns #51](https://github.com/google/oss-fuzz-vulns/issues/51) участник сообщает, что [первичная запись 42492835](https://issues.oss-fuzz.com/issues/42492835) помечена Fixed (Verified), а YAML остаётся открытым. Прямой доступ к первичной записи не получен; публичная OSV запись фиксирующего коммита не даёт. Это признак возможного устаревания метаданных, но недостаточное доказательство для снятия замечания с конкретной ревизии. Возможный эффект — чтение за границами буфера при импорте изображения и прерванный импорт/сеанс. Статус оставить открытым.

## OSV-2023-1129, libheif

[Запись OSV](https://osv.dev/vulnerability/OSV-2023-1129) указывает UNKNOWN READ в `HeifPixelImage::overlay`. Диапазон остаётся открытым, включая текущий тег. Участник [обсуждения #51](https://github.com/google/oss-fuzz-vulns/issues/51) сообщает о Fixed (Verified) для [первичной записи 42529955](https://issues.oss-fuzz.com/issues/42529955), прямой просмотр которой требует авторизации. Подтверждённого fixing commit для OSS-Fuzz 63990 нет.

В pin v1.23.7 подтверждено локальным `git merge-base --is-ancestor` включение четырёх связанных защитных коммитов:

- [756b8647](https://github.com/strukturag/libheif/commit/756b8647331c2276d9f0f736f4273c11eb857cb8) — ограничение композиции при отрицательных смещениях, связанное по функции и классу дефекта с [GHSA-j87x-4gmq-cqfq](https://github.com/strukturag/libheif/security/advisories/GHSA-j87x-4gmq-cqfq), исправленным в v1.21.0;
- [22b6266b](https://github.com/strukturag/libheif/commit/22b6266bf03a9f016f84a9b57b80e1dd7c79d64a) — правильный stride альфа-канала ([GHSA-hg7q-rjr2-8x46](https://github.com/strukturag/libheif/security/advisories/GHSA-hg7q-rjr2-8x46), исправлено в v1.22.0);
- [ebe3148d](https://github.com/strukturag/libheif/commit/ebe3148d5d1d931db93168fffb2d6efc9cee59fe) — проверка расположения плоскостей и композиция 16-битных выборок;
- [64a5bba7](https://github.com/strukturag/libheif/commit/64a5bba75ad64aa8c010b8ad61e32091025442b3) — глубина цвета композиции определяется первым исходным изображением.

FBE использует штатный декодер libheif с RGB/RGBA, а формат `iovl` не исключён настройками сборки. Обнаруженные исправления покрывают конкретные ошибки в этой же функции; их эквивалентность первичному UNKNOWN READ не установлена. Повторно применять эти патчи бессмысленно. Возможное чтение за границами при импорте составного изображения остаётся предметом проверки. Не отключать проверки OSV.

## Решение для предрелизной приёмки

Закреплённые исходники и сборочные ключи Hunspell/libheif/libde265 не изменены, поэтому новых тестов изменённых зависимостей в этом направлении не требуется. Проверки Release Win32/x64 и строгого OSV выполняются общим контуром этой задачи. Ручная оценка не заменяет результат сканера; открытые предупреждения сохраняются до появления точных подтверждений от upstream или исправленного диапазона OSV. Нужна воспроизводимая проверка трёх исходных OSS-Fuzz случаев при доступности тестовых входов или официальных fixing commits. Предыдущие вопросы сопровождающим сохранены в [черновике](evidence/final-consolidation/dependency-questions-draft.md); внешних сообщений в рамках этой проверки не отправлялось.
