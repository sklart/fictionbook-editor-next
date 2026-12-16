# Измерение Win32 и x64

Эталон для сравнения — исходный Win32 с коммита `769c1173df4551831e7dcc2adcd910a14626bd17`. Он собран с v143 / VC Tools 14.44 и без UPX. Сравнение включает итоговый Win32 и итоговый x64 из одной ревизии. Для сопоставимых измерений используйте один компьютер, один синтетический корпус и одинаковые параметры запуска.

Подготовьте корпус для размеров 1, 5, 10, 25, 50 и 100 МиБ. Сохраните манифест корпуса с хешами исходных FB2. Выполните прогрев и пять измеряемых повторов на основных размерах. Сохраняйте журналы, отдельные результаты каждой операции и число повторов на стрессовых размерах.

~~~powershell
.\tools\perf\run-large-text-benchmark.ps1 -FbeExe $baselineExe -CandidateExe $candidateExe `
    -CorpusDirectory $corpus -OutputDirectory $output -Scenario workload `
    -Fixture text-1mib,text-5mib,text-10mib,text-25mib -HiddenDesktop -Repeats 5
~~~

Полный сценарий workload включает редактирование, проверку перехода в тело, Undo/Redo, XSD и сохранение. Для измерения открытия и сохранения используйте `-RoundtripOnly`. Для 100 МиБ сохраняйте исход каждой операции, включая тайм-ауты и ошибки.

Для приёмки 50 МиБ используйте отдельный FB2 с иллюстрацией. Сценарий `-AcceptanceRoundtrip` применяет правку XML, проверяет её в «Теле», проверяет Undo и Redo следующего ввода, валидирует XSD, сохраняет книгу и дожидается закрытия редактора.

~~~powershell
python .\tools\perf\generate-large-text-corpus.py $acceptanceCorpus --sizes 50 --with-acceptance-image
.\tools\perf\run-large-text-benchmark.ps1 -FbeExe $candidateExe `
    -CorpusDirectory $acceptanceCorpus -OutputDirectory $acceptanceOutput -Scenario workload `
    -AcceptanceRoundtrip -Fixture text-50mib-with-image -HiddenDesktop -TraceWorkloadPhases -Repeats 3 -TimeoutSeconds 1600
~~~

Откройте каждый из трёх сохранённых FB2 новым процессом. Проверьте два тела, разделы и ссылки, текст `SourcZe edit Last Unicode paragraph` в абзаце `perf-last` и SHA-256 декодированного вложения `acceptance.png`. Ожидаемый SHA-256 вложения — `e3dfdd9c55ab8463eab8f0fb6eba370ff3d6badf800de2d13bebca187b3deb49`.

Измеритель определяет архитектуру по заголовку PE запущенного файла. При анализе `VirtualQueryEx` верхняя граница Win32 сохраняет историческое окно в 4 ГиБ. Для x64 используется максимальный пользовательский адрес ОС. Сопоставляйте зарезервированную, подтверждённую и свободную память с учётом этого различия адресных пространств. Методика прежних сценариев содержит описание метрик. [Phase D](performance-large-text-phase-d.md)

Результаты испытаний и сравнительные показатели вносятся в [отчёт приёмки](native-x64-acceptance.ru.md).
