# PVS-Studio C++ V006. Черновик обращения в поддержку

## Русский

Добрый день. В FBE Next две единицы трансляции Win32 Release (`ArchiveEntryPicker.cpp` и `XmlSearch.cpp`) завершились V006 при последовательном анализе с лимитом 1500 секунд на файл. MSVC завершил препроцессинг обеих команд успешно примерно за секунду на каждую. Можете ли вы подсказать поддерживаемый способ снять профиль движка для одного файла и сообщить, какие диагностические параметры или файлы нужны для исследования задержки?

На той же базе команд прежний C++-парсер достиг лимита 900 секунд. Повтор первого файла с официальной сборкой PVS-Studio также достиг 1500 секунд. Две контрольные команды FBV успешно завершились в том же облачном контуре. Отдельная попытка использовать `PVS-Studio_Cmd` через MSBuild завершилась кодом 128 после успешной регистрации и сборки, до зафиксированной обработки выбранных файлов. Можно ли проверить, какие диагностические данные в этом режиме определяют причину кода 128?

Дополнительный полный прогон GitHub достиг шестичасового лимита. Из 251 команды сохранились контрольные отчёты первых 72. В двух пакетах полностью прошли 48 команд. В третьем пакете четыре V006 затронули `SourceViewDiagnostics.cpp`, `EditorViewController.cpp`, `EditorViewState.cpp` и `EditorViewTransition.cpp`. В сохранившихся списках путей нет двух исходников из последовательного эксперимента. [Данные облачного запуска](pvs-full-49506560065.json).

## English

Hello. Two FBE Next Win32 Release translation units (`ArchiveEntryPicker.cpp` and `XmlSearch.cpp`) reach V006 with one analyzer worker and a 1,500-second limit per file. MSVC preprocessing succeeds for both in about one second each. Could you suggest a supported way to profile a single translation unit in the analyzer and indicate which diagnostic flags or files would help investigate the delay?

The legacy C++ parser reached the 900-second limit on the same compilation inputs. The official PVS-Studio build also reproduced the 1,500-second timeout on the first input. Two FBV control commands completed in the hosted workflow. A separate `PVS-Studio_Cmd` MSBuild probe exited with code 128 after successful registration and build and before either selected file appeared in the trace. Which diagnostics can help identify the cause of exit code 128 in this mode?

A separate full GitHub job hit its six-hour limit. Batch receipts cover the first 72 of 251 compiler commands, including 48 in two passing batches. The third batch recorded four V006 diagnostics for `SourceViewDiagnostics.cpp`, `EditorViewController.cpp`, `EditorViewState.cpp`, and `EditorViewTransition.cpp`. Neither of the two inputs from the sequential experiment appears in the saved batch path lists. [Hosted run evidence](pvs-full-49506560065.json).

## Воспроизведение и приложения

Windows 11 x64, Intel Core i5-13400F, 32 ГиБ. MSVC `14.44.35207` HostX64/x86, Windows SDK `10.0.26100.0`. Цель Win32 Release, C++17. Две команды компиляции даны в формате JSON с заменой локальных корней исходников, Visual Studio, Windows SDK и каталога сгенерированных COM-заголовков. Подтверждённое минимальное ограничение воспроизведения — два исходника штатного проекта с его заголовками и зависимостями. Исходная проверка не выделила автономный пример. [Две обезличенные команды](pvs-support-compile-commands.json).

| Единица | Препроцессинг, МБ | Из них `mshtml.tli` и `mshtml.tlh`, МБ | Время / пиковый рабочий набор | Прежний парсер |
| --- | ---: | ---: | --- | --- |
| ArchiveEntryPicker.cpp | 29,38 | 17,10 | 1506,42 с / ≥3,79 ГБ / V006 | 900 с / ≈2,98 ГБ / V006 |
| XmlSearch.cpp | 30,03 | 17,10 | 1519,81 с / ≥3,51 ГБ / V006 | 900 с / ≈3,02 ГБ / V006 |

Проверка двух исходников проводилась с CompilerCommandsAnalyzer Beta `8.02.113474.98`. Повтор ArchiveEntryPicker с официальным установщиком `8.02.113575.2409` использовал CLI `8.02.113439.95`. SHA-256 установщика начинается на `0a6d7cdb`, CLI — на `cf7db640`, движка — на `bc1e88dd`. Полные значения и подпись приведены в приложении. [Установщик и хеши](../pvs-studio-cpp-optimization-1.0/installer.json), [последовательный прогон](../pvs-studio-cpp-optimization-1.0/heavy-units.json), [официальный повтор](../pvs-studio-cpp-optimization-1.0/stable-archive-probe.json), [прежний парсер](../pvs-studio-cpp-optimization-1.0/old-parser-probe.json), [размеры заголовков](../pvs-studio-cpp-optimization-1.0/preprocessed-origins.json).

Из корня подготовленного Win32 Release checkout можно ограничить область анализа следующей командой. Аргумент `-UseExistingBuild` применим только при готовых зависимостях и базе компиляции для этого дерева.

```powershell
./tools/quality/run-pvs-studio.ps1 -File 'src/fbe/ArchiveEntryPicker.cpp','src/fbe/search/XmlSearch.cpp' -Threads 1 -BatchSize 1 -AnalysisTimeoutSeconds 1500
```

[FBV 2/2 и необработанные диагностики в артефакте](https://github.com/sklart/fictionbook-editor-next/actions/runs/49543272592/artifacts/16881169298), [сводка MSBuild без лицензионных данных](pvs-msbuild-49548494315.json).
