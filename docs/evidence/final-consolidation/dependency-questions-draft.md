# Черновики запросов сопровождающим зависимостей

## Hunspell

Hello. We ship Hunspell 1.7.6 at `15faca15532b34db3106d50f162e5edc2503d6d6` in FBE Next. The public record OSV-2022-882 still lists this release and provides no fixing commit. Is OSS-Fuzz issue 51218 covered by the fix `f646de7d4f75` for Hunspell issue 1095? If the reports are distinct, can you provide the first corrected release or a fixing commit for 51218? [OSV-2022-882](https://osv.dev/vulnerability/OSV-2022-882), [Hunspell issue 1095](https://github.com/hunspell/hunspell/issues/1095).

## libheif

Hello. FBE Next ships libheif 1.23.7 at `12a259a5882dd99d45ec5fc77e296a3b620d1e2e` with a statically linked libde265 decoder. The OSV ranges for OSS-Fuzz issues 30568 and 63990 remain open. A contributor reported both tracker entries as fixed. For issue 63990, could you confirm whether `22b6266bf03a` covers the original report and give the first corrected release or commit? For issue 30568, can you confirm the responsible component and the corrected libheif or libde265 revision? [OSV-2020-2308](https://osv.dev/vulnerability/OSV-2020-2308), [OSV-2023-1129](https://osv.dev/vulnerability/OSV-2023-1129), [discussion of OSS-Fuzz metadata](https://github.com/google/oss-fuzz-vulns/issues/51).

## libde265

Hello. FBE Next ships libde265 1.1.3 through libheif. The public record OSV-2020-2308 refers to OSS-Fuzz issue 30568 and tracks libheif revisions. Does the libde265 commit `d6bf73e765b7` for CVE-2023-27103 cover that original report? If it is a separate issue, could you identify the fixing libde265 commit or first unaffected release? [OSV-2020-2308](https://osv.dev/vulnerability/OSV-2020-2308), [CVE-2023-27103](https://nvd.nist.gov/vuln/detail/CVE-2023-27103).

## Основание для запросов

На 15.12.2026 в трёх опубликованных OSV-записях есть события `introduced`, границы `fixed` отсутствуют. Для двух записей libheif есть сообщение участника `google/oss-fuzz-vulns` о статусе Fixed (Verified). Карточку 42492835 в этом сеансе открыть не удалось. Карточка 42529955 потребовала входа. Прямого подтверждения исправляющих коммитов нет. Для Win32 Release сохраняется UNDER INVESTIGATION. [Записи и оценка применимости](../../dependency-security-hardening-1.0.ru.md).
