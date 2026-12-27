# Адресная приёмка больших FB2 (№88 и №89)

Из корня репозитория подготовить неизменный корпус. В нём есть вложенные section, ссылки на notes, таблицы, стихи, комментарий, сложные пробелы, дефис/SHY, обложка и 128 отличающихся валидных PNG. `manifest.json` содержит фактический размер, SHA-256 и количество элементов. Обычная версия генератора и прежние параметры продолжают работать.

```powershell
python tools/perf/generate-large-text-corpus.py out/rc-large-book/corpus --sizes 1 5 20 50 100 --rc-complex
python tools/perf/generate-large-text-corpus.py out/rc-large-book/recovery-corpus --sizes 100 --rc-complex --rc-recovery-marker
```

Для №88 использовать обычную сборку Release на обеих архитектурах в неактивном desktop. `-AcceptanceRoundtrip` проверяет открытие, переходы и правки Source, точное изменение текста при вводе, Undo/Redo, XSD и сохранение. Каждый `status.json` должен иметь PASS и exitCode=0. В Win32 выполнить два полных прохода 50 МиБ (`-Repeats 1` включает прогрев и измеряемый проход, оба проверяются). `-Repeats 0` для `-AcceptanceRoundtrip` даёт один полный диагностический процесс.

```powershell
./tools/perf/run-large-text-benchmark.ps1 -FbeExe out/Release/FBE.exe -CorpusDirectory out/rc-large-book/corpus -OutputDirectory out/rc-large-book/win32-small -Scenario workload -AcceptanceRoundtrip -HiddenDesktop -Fixture text-1mib-complex,text-5mib-complex,text-20mib-complex -Repeats 0
./tools/perf/run-large-text-benchmark.ps1 -FbeExe out/Release/FBE.exe -CorpusDirectory out/rc-large-book/corpus -OutputDirectory out/rc-large-book/win32-50 -Scenario workload -AcceptanceRoundtrip -HiddenDesktop -Fixture text-50mib-complex -Repeats 1
./tools/perf/run-large-text-benchmark.ps1 -FbeExe out/x64/Release/FBE.exe -CorpusDirectory out/rc-large-book/corpus -OutputDirectory out/rc-large-book/x64 -Scenario workload -AcceptanceRoundtrip -HiddenDesktop -Fixture text-1mib-complex,text-5mib-complex,text-20mib-complex,text-50mib-complex,text-100mib-complex -Repeats 0 -TimeoutSeconds 1800
```

Независимо проверить каждый выход и повторное открытие, сохранив его как отдельную книгу при помощи `-RoundtripOnly`. `check-rc-large-book-semantics.py` контролирует XSD, изменённый текст, комментарии, значимую whitespace, expanded XML names/attributes, ссылки, ID, MIME, SHA-256 декодированных бинарных данных и заявленную кодировку. Он исключает исключительно форматирование элемент-only контейнеров и лексическое оформление base64. Служебные поля не исключаются автоматически, любое новое фактическое оправданное исключение требует отдельного анализа.

```powershell
python tools/perf/check-rc-large-book-semantics.py --source out/rc-large-book/corpus/text-50mib-complex.fb2 --saved out/rc-large-book/win32-50/text-50mib-complex/baseline-00/roundtrip.fb2 --acceptance-roundtrip --report out/rc-large-book/win32-50/oracle-00.json
python tools/perf/generate-large-text-corpus.py out/rc-large-book/reopen-corpus --existing-only --existing out/rc-large-book/win32-50/text-50mib-complex/baseline-00/roundtrip.fb2
./tools/perf/run-large-text-benchmark.ps1 -FbeExe out/Release/FBE.exe -CorpusDirectory out/rc-large-book/reopen-corpus -OutputDirectory out/rc-large-book/reopen -Scenario workload -RoundtripOnly -HiddenDesktop -Fixture roundtrip -Repeats 1
python tools/perf/check-rc-large-book-semantics.py --source out/rc-large-book/corpus/text-50mib-complex.fb2 --saved out/rc-large-book/win32-50/text-50mib-complex/baseline-00/roundtrip.fb2 --reopened out/rc-large-book/reopen/roundtrip/baseline-00/roundtrip.fb2 --acceptance-roundtrip --report out/rc-large-book/reopen/oracle.json
```

Для №89 ровно четыре сочетания двух видов статистики и двух режимов публикации снимка. `Natural` выполняет настоящую встроенную карточку, записывает HRESULT и скриптовую диагностику. `Injected` выполняет контролируемый JScript с `E_FAIL`. Второй режим доказывает корректное поведение при отказе независимо от того, удалось ли воспроизвести историческую ошибку естественным образом. Исходная задержка, polling и таймер Recovery сохраняются. Снимки A/B, новый процесс и независимый oracle проверяют именно последнюю версию при настоящем прерывании первого процесса, не меняется путь исходной книги.

```powershell
./tools/perf/run-rc-statistics-recovery.ps1 -FbeExe out/x64/Release/FBE.exe -Fixture out/rc-large-book/recovery-corpus/text-100mib-complex.fb2 -OutputDirectory out/rc-large-book/recovery -Mode Natural,Injected -WriteMode Timer,Forced
```

Для повторения отдельной ветви используйте уникальный каталог и `-Mode Natural` либо `Injected`, `-WriteMode Timer` либо `Forced`. Host timeout по умолчанию 1800 с на сложную книгу, штатные deadline/пороговые значения продукта не изменяются. В итоговом `summary.json` `naturalReproduction` отражает `OBSERVED_0x80004005`, `NOT_REPRODUCED`, `DIFFERENT_HRESULT` либо `CONTROLLED_FAILURE`. PASS означает доказанное восстановление после данного запуска, а воспроизведение исходной ошибки подтверждается отдельно. Timing и семантическая проверка дополняют друг друга.
