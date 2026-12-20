# Сборка Win32 и x64

Штатный инструмент разработки — Visual Studio 2022 с v143, VC Tools 14.44 и Windows SDK. Получите закреплённые подмодули командой git submodule update --init --recursive.

~~~powershell
.\tools\build\build.ps1 -Configuration Release -Platform Win32 -SkipUpx
.\tools\build\build.ps1 -Configuration Release -Platform x64 -SkipUpx
~~~

Для Debug передайте -Configuration Debug. Win32 остаётся целью по умолчанию. Выход Win32 находится в out/<Configuration>, выход x64 — в out/x64/<Configuration>. Контракт MIDL генерируется в build/generated/<Platform>/<Configuration>/fbe-api. Деревья статических зависимостей и NMake разделены по архитектуре.

Проверка работы DOCX в обеих архитектурах после сборки выполняется командой .\tools\tests\test-docx-architecture-matrix.ps1. Скрипт проверяет заголовки PE, запускает конвертер с плагинами обеих архитектур и сравнивает содержимое DOCX без учёта дат в core.xml и порядка ZIP-записей.

Подробная информация CLI доступна через FBEConvertCLI.exe --version --detailed. Короткий --version сохраняет версию в виде SemVer. Ограничения текущей проверки перечислены в [отчёте приёмки](native-x64-acceptance.ru.md).
