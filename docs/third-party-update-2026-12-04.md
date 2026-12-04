# Обновление Scintilla и Lexilla от 4 декабря 2026 года

| Библиотека | Версия | Ревизия upstream |
| --- | --- | --- |
| [Scintilla](https://www.scintilla.org/ScintillaHistory.html#Release570) | 5.6.9 → 5.7.0 | `rel-5-7-0`, `d514f026a7346e51b8fcf94c75140b366be35a3d` |
| [Lexilla](https://github.com/ScintillaOrg/lexilla/tree/rel-5-6-0) | 5.5.5 → 5.6.0 | `rel-5-6-0`, `2f60db03e7b309121c45a2534aa60b49f925b304` |

Исходники Scintilla и gitlink Lexilla обновлены штатными скриптами проекта. Публичные заголовки `include/` и тексты лицензий в этих версиях побайтово совпадают с предыдущими. Обновлены сведения о версиях в `THIRD-PARTY-NOTICES.md`. Эталонные DLL собраны для Win32 на MSVC v143 (14.44.35207). Обе библиотеки используют C++20 через свои upstream makefile. Редактор FBE собирается с C++17.

| Файл | SHA-256 |
| --- | --- |
| [`scintilla570.zip`](https://www.scintilla.org/scintilla570.zip) | `3C295E5D84694B35E5CB7094B78FAD617FCC0287390935E381EC2B66D09BB32E` |
| `License.txt` обеих библиотек | `185C5A37521316E940EAD89CBF0B1BA5862D810C7C966E6C6A14A4A515B23625` |
| `runtime/Scintilla.dll` | `DDB7C563F1D84C3F9EA6B9DCA883D5388C9B0EAEFCAC66FB41A6069CDD6CAEC9` |
| `runtime/Lexilla.dll` | `C2CA774E3BC3D7C0AC77CABD5D24E35C25AC9039AC3F53613AF56EC201204298` |

## Профильные проверки

| Проверка | Результат |
| --- | --- |
| Строгая Win32 Release для цели `FBE` с `/WX` | PASS, 0 предупреждений, 0 ошибок |
| Сборка всего решения Win32 Release | PASS, одно предупреждение `C4018` в неизменённом Hunspell (`hashmgr.cxx:175`). Сборка FBE и обновлённых DLL прошла без предупреждений |
| `test-scintilla.ps1` | PASS, загрузка DLL, XML-лексер и негативные сценарии загрузки |
| `test-fbe-source-editor-ui-runtime.ps1` | PASS, поведение редактора исходного XML |
| `test-fbe-xml-source-theme-v1-runtime.ps1` | PASS, импорт и экспорт темы исходного XML |
| `test-editor-runtime-fingerprint.ps1` | PASS, версии DLL и отклонение предыдущих версий |
| `test-third-party-notices.ps1` | PASS, сведения о версиях и лицензиях |
| `check-win7-imports.ps1` | PASS для Release и при отдельной строгой проверке обеих DLL. Существующему `FBV.exe` по-прежнему требуется UCRT |
| Проверка XML-лексера | PASS, теги, кириллица UTF-8, именованные и числовые сущности, незакрытое значение атрибута |
| Запуск FBE в VirtualBox с Windows 7 SP1 (6.1.7601) | PASS, Win32 Release открыл тестовую FB2 и показал кириллицу и сущности в исходном XML. В гостевой системе использовалась высококонтрастная тема. Стили синтаксиса проверялись профильными тестами на основной машине |

Для запуска в Windows 7 использованы `FBE.exe` и DLL из одной сборки Release. Их SHA-256 приведены для воспроизведения проверки.

| Файл из `out/Release` | SHA-256 |
| --- | --- |
| `FBE.exe` | `195C6457C710591E9DC489FD04A320E1FF19B3D1B312E2A31DC22B4AF534B8DF` |
| `Scintilla.dll` | `C3B2B901AB0AE40A6119DE66F26FD6967FEB4E84BE28298CAAB58360DC00F901` |
| `Lexilla.dll` | `936192F9E334A0ABB2D33BCBA525DE9B623CDBCAA29838BE6746EA632F7C6E38` |

Проверки ограничены обновлёнными зависимостями и использующим их редактором XML. В этот прогон не входили FullValidation, стресс-тесты, замеры производительности и полная приёмка релиза.
