#include "../common/conversion/ConversionReport.h"
#include "../common/diagnostics/TraceZone.h"
#include "../common/conversion/ConversionProfile.h"
#include "../common/conversion/ConversionWorker.h"
#include "../common/conversion/ConvertFile.h"
#include "../version.h"
#ifdef __SANITIZE_ADDRESS__
#include "SanitizerProcessObservation.h"
#endif

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <io.h>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {

using namespace FbeConversion;
namespace fs = std::filesystem;

// Exit code 3 belongs to ASan, whose process monitor also sees conversion workers.
enum ExitCode { Success = 0, Warnings = 1, Partial = 2, Cancelled = 4, Failed = 5, Usage = 64 };
volatile LONG cancelRequested = 0;

BOOL WINAPI HandleConsoleSignal(DWORD signal)
{
    if (signal != CTRL_C_EVENT && signal != CTRL_BREAK_EVENT) return FALSE;
    ::InterlockedExchange(&cancelRequested, 1);
    return TRUE;
}

bool IsCancelled()
{
    return ::InterlockedCompareExchange(&cancelRequested, 0, 0) != 0;
}

struct ConsoleCancellation {
    ConsoleCancellation() { ::SetConsoleCtrlHandler(HandleConsoleSignal, TRUE); }
    ~ConsoleCancellation() { ::SetConsoleCtrlHandler(HandleConsoleSignal, FALSE); }
};

struct Apartment {
    HRESULT hr = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ~Apartment() { if (SUCCEEDED(hr)) ::CoUninitialize(); }
};

struct Options {
    PlanRequest request;
    fs::path reportPath;
    fs::path profilePath, saveProfilePath;
    std::vector<std::wstring> settings;
    std::chrono::seconds timeout{};
    unsigned retries = 0, progressEvery = 0;
    bool preserveTimestamp = false;
    bool noReport = false;
    bool quiet = false;
    bool dryRun = false;
    bool failFast = false;
    bool detailed = false;
};

void PrintHelp()
{
    const bool russian = PRIMARYLANGID(::GetUserDefaultUILanguage()) == LANG_RUSSIAN;
    std::wcout << (russian ? L"Консольная конвертация книг FictionBook Editor Next\n\n"
                            : L"FictionBook Editor Next command-line book converter\n\n")
        << L"  FBEConvertCLI import FILE [RESULT.fb2] [OPTIONS]\n"
           L"  FBEConvertCLI import FILE|DIRECTORY ... [OPTIONS]\n"
           L"  FBEConvertCLI export FILE|DIRECTORY ... --format epub,docx [OPTIONS]\n";

    struct HelpOption { const wchar_t* key; const wchar_t* english; const wchar_t* russian; };
    const auto section = [russian](const wchar_t* heading, const HelpOption* options, size_t count) {
        std::wcout << L'\n' << heading << L'\n';
        for (size_t i = 0; i < count; ++i)
            std::wcout << L"  " << options[i].key << L"\n      "
                << (russian ? options[i].russian : options[i].english) << L'\n';
    };
    const HelpOption input[] = {
        {L"--format ID[,ID...]", L"Required for export. For import, restrict input to these formats. Use --formats for IDs.",
            L"Обязателен для экспорта. При импорте ограничивает форматы исходников. Список ID выводит --formats."},
        {L"--recursive", L"Include subdirectories. By default, scan only the specified directories.",
            L"Включить подпапки. По умолчанию просматриваются только указанные папки."},
        {L"--from-list FILE", L"Read UTF-8 paths, one per line. Relative paths start at the list file. Blank lines and # comments are ignored.",
            L"Прочитать список путей в UTF-8, по одному на строку. Относительные пути отсчитываются от папки списка. Пустые строки и комментарии с # пропускаются."},
        {L"--start-index N", L"Start at input book N in the collected list. The first book is 1.",
            L"Начать с книги N в собранном списке. Первая книга имеет номер 1."},
        {L"--limit N", L"Process up to N input books. Zero means no limit.",
            L"Обработать до N исходных книг. Ноль снимает ограничение."},
        {L"--", L"Treat every remaining argument as a path.",
            L"Считать все следующие аргументы путями."},
    };
    section(russian ? L"Исходники" : L"Input", input, _countof(input));
    const HelpOption output[] = {
        {L"--output DIRECTORY", L"Write results to one directory. By default, results are written beside the sources.",
            L"Сохранить результаты в общей папке. По умолчанию они сохраняются рядом с исходниками."},
        {L"--output-file FILE", L"Set the exact output path for one input and one target format.",
            L"Задать точный путь результата для одной книги и одного целевого формата."},
        {L"--preserve-tree", L"Recreate the source folder hierarchy under --output.",
            L"Сохранить структуру исходных папок внутри --output."},
        {L"--skip-existing", L"Keep existing results and mark those jobs skipped. This is the default.",
            L"Сохранить существующие результаты и отметить задания как пропущенные. Это режим по умолчанию."},
        {L"--overwrite", L"Replace existing results after a successful conversion.",
            L"Заменить существующие результаты после успешной конвертации."},
        {L"--rename", L"Choose a free filename if the result already exists.",
            L"Подобрать свободное имя, если результат уже существует."},
        {L"--newer-only", L"Replace a result only when the source has a newer modification time.",
            L"Заменить существующий результат, только если исходник изменён позднее."},
        {L"--preserve-times", L"Copy the source modification time to the result.",
            L"Перенести время изменения исходника в результат."},
    };
    section(russian ? L"Результаты и конфликты имён" : L"Output and existing files", output, _countof(output));
    const HelpOption profiles[] = {
        {L"--profile FILE", L"Load converter settings from a JSON profile.",
            L"Загрузить настройки конвертеров из JSON-профиля."},
        {L"--save-profile FILE", L"Save the profile and command-line overrides to a JSON file.",
            L"Сохранить JSON-профиль вместе с параметрами, заданными в командной строке."},
        {L"--set CONVERTER.OPTION=VALUE", L"Override one setting for this run. Repeat for more settings.",
            L"Задать один параметр на текущий запуск. Ключ можно повторять."},
        {L"--epub-version 2|3", L"Choose the EPUB version for export.",
            L"Выбрать версию EPUB при экспорте."},
        {L"--epub-preset full|text|minimal", L"EPUB import: full uses preset defaults, text omits graphics and tables, minimal also drops notes and links.",
            L"Импорт EPUB: full использует стандартный набор, text убирает графику и таблицы, minimal также отключает примечания и ссылки."},
    };
    section(russian ? L"Настройки конвертеров" : L"Converter settings", profiles, _countof(profiles));
    const HelpOption processing[] = {
        {L"--timeout SECONDS", L"Limit each attempt. Zero means no timeout and is the default.",
            L"Ограничить время каждой попытки в секундах. По умолчанию 0, без ограничения."},
        {L"--retries N", L"Retry a failed job up to N extra times. The default is zero.",
            L"Выполнить до N дополнительных попыток при ошибке. По умолчанию 0."},
        {L"--fail-fast", L"Stop the queue on the first error. Completed results are kept.",
            L"Остановить очередь при первой ошибке. Готовые результаты сохраняются."},
        {L"--dry-run", L"Print the conversion plan without writing results or reports.",
            L"Показать план без записи результатов и отчётов."},
        {L"--progress-every N", L"Print progress every N finished jobs. Zero disables progress messages.",
            L"Выводить прогресс через каждые N завершённых заданий. Ноль отключает эти сообщения."},
        {L"--detailed", L"Print converter messages with the corresponding source paths.",
            L"Выводить сообщения конвертеров вместе с путями исходников."},
        {L"--quiet", L"Suppress the final summary and non-error details. Errors are still printed.",
            L"Скрыть итоговую сводку и подробности без ошибок. Сообщения об ошибках продолжают выводиться."},
        {L"--report FILE", L"Use .json, .csv or .html. By default, write a JSON report in the current directory.",
            L"Записать отчёт в .json, .csv или .html. По умолчанию JSON создаётся в текущей папке."},
        {L"--no-report", L"Do not save a report.",
            L"Не сохранять отчёт."},
    };
    section(russian ? L"Выполнение и отчёты" : L"Processing and reports", processing, _countof(processing));
    const HelpOption informational[] = {
        {L"--formats", L"List installed import and export formats and their extensions.",
            L"Показать доступные форматы импорта и экспорта и их расширения."},
        {L"--version", L"Print the product version. Add --detailed to include the architecture.", L"Показать версию продукта. Ключ --detailed добавляет разрядность."},
        {L"--help, -h", L"Show this help. Also works as import --help or export --help.",
            L"Показать справку. Можно также указать import --help или export --help."},
    };
    section(russian ? L"Справка" : L"Information", informational, _countof(informational));

    std::wcout << (russian ? L"\nПримеры\n" : L"\nExamples\n")
        << L"  FBEConvertCLI import \"Book.epub\" \"Book.fb2\"\n"
           L"  FBEConvertCLI export \"D:\\Books\" --format epub,docx --recursive --output \"D:\\Result\" --preserve-tree\n"
           L"  FBEConvertCLI import --from-list books.txt --epub-preset text --report result.html\n\n"
        << (russian
            ? L"Ctrl+C отменяет очередь и сохраняет готовые результаты.\n"
              L"Коды возврата: 0 — успех, 1 — предупреждения или пропуски, 2 — частичный успех,\n"
              L"4 — отмена, 5 — ошибка, 64 — некорректные аргументы.\n"
            : L"Ctrl+C cancels the queue and keeps completed results.\n"
              L"Exit codes: 0 success, 1 warnings or skips, 2 partial success, 4 cancelled,\n"
              L"5 failed, 64 invalid arguments.\n");
}

void ShowInteractiveLaunchHelp()
{
    PrintHelp();
    const auto input = ::GetStdHandle(STD_INPUT_HANDLE);
    const auto output = ::GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    DWORD processes[2]{};
    if (!::GetConsoleMode(input, &mode) || !::GetConsoleMode(output, &mode)
        || ::GetConsoleProcessList(processes, _countof(processes)) != 1
        || processes[0] != ::GetCurrentProcessId()) return;

    std::wcout << L"\nНажмите любую клавишу для выхода...\n" << std::flush;
    INPUT_RECORD event{};
    DWORD read = 0;
    while (::ReadConsoleInputW(input, &event, 1, &read) && read == 1) {
        if (event.EventType == KEY_EVENT && event.Event.KeyEvent.bKeyDown) return;
    }
}

bool ReadNumber(const wchar_t* text, unsigned& result)
{
    const std::wstring_view value(text);
    if (value.empty() || value.find_first_not_of(L"0123456789") != std::wstring_view::npos) return false;
    errno = 0;
    const auto number = wcstoul(text, nullptr, 10);
    if (errno == ERANGE) return false;
    result = static_cast<unsigned>(number);
    return true;
}

bool AddInputList(const fs::path& listPath, PlanRequest& request)
{
    std::wstring text;
    if (!FbeRuntimeLocalization::ReadUtf8TextFile(listPath.c_str(), text)) return false;
    const auto directory = fs::absolute(listPath).parent_path();
    size_t position = 0;
    while (position < text.size()) {
        const auto lineEnd = text.find(L'\n', position);
        auto value = text.substr(position, lineEnd == std::wstring::npos ? lineEnd : lineEnd - position);
        const auto first = value.find_first_not_of(L" \t\r");
        if (first != std::wstring::npos && value[first] != L'#') {
            value = value.substr(first, value.find_last_not_of(L" \t\r") - first + 1);
            if (value.size() >= 2 && value.front() == L'\"' && value.back() == L'\"')
                value = value.substr(1, value.size() - 2);
            if (!value.empty()) request.inputs.push_back(directory / value);
        }
        if (lineEnd == std::wstring::npos) break;
        position = lineEnd + 1;
    }
    return true;
}

bool Parse(int argc, wchar_t** argv, Options& options)
{
    if (argc < 3) return false;
    const std::wstring_view command(argv[1]);
    if (command == L"export") options.request.direction = Direction::Export;
    else if (command != L"import") return false;
    bool parseOptions = true;
    bool conflictSpecified = false;
    for (int index = 2; index < argc; ++index) {
        const std::wstring_view argument(argv[index]);
        if (parseOptions && argument == L"--") { parseOptions = false; continue; }
        if (!parseOptions || argument.substr(0, 2) != L"--") {
            options.request.inputs.emplace_back(argument);
        } else if (argument == L"--recursive") {
            options.request.recursive = true;
        } else if (argument == L"--preserve-tree") {
            options.request.placement = Placement::PreserveTree;
        } else if (argument == L"--from-list") {
            if (++index == argc || !AddInputList(argv[index], options.request)) return false;
        } else if (argument == L"--start-index" || argument == L"--limit" || argument == L"--timeout"
            || argument == L"--retries" || argument == L"--progress-every") {
            unsigned number = 0;
            if (++index == argc || !ReadNumber(argv[index], number)) return false;
            if (argument == L"--start-index") {
                if (!number) return false;
                options.request.startIndex = number - 1;
            } else if (argument == L"--limit") options.request.limit = number;
            else if (argument == L"--timeout") options.timeout = std::chrono::seconds(number);
            else if (argument == L"--retries") options.retries = number;
            else options.progressEvery = number;
        } else if (argument == L"--preserve-times") {
            options.preserveTimestamp = true;
        } else if (argument == L"--format") {
            if (++index == argc) return false;
            std::wstring_view list(argv[index]);
            for (;;) {
                const auto comma = list.find(L',');
                const auto id = list.substr(0, comma);
                if (id.empty() || id.find_first_of(L" \t") != std::wstring_view::npos) return false;
                options.request.formats.emplace_back(id);
                if (comma == std::wstring_view::npos) break;
                list.remove_prefix(comma + 1);
            }
        } else if (argument == L"--set" || argument == L"--epub-version" || argument == L"--epub-preset") {
            if (++index == argc) return false;
            const std::wstring value(argv[index]);
            if (argument == L"--set") options.settings.push_back(value);
            else if (argument == L"--epub-version" && options.request.direction == Direction::Export
                && (value == L"2" || value == L"3")) options.settings.push_back(L"export-epub.EpubVersion=" + value);
            else if (argument == L"--epub-preset" && options.request.direction == Direction::Import
                && (value == L"full" || value == L"text" || value == L"minimal"))
                options.settings.push_back(L"import-epub.Preset=" + value);
            else return false;
        } else if (argument == L"--output" || argument == L"--output-file" || argument == L"--report"
            || argument == L"--profile" || argument == L"--save-profile") {
            if (++index == argc || std::wstring_view(argv[index]).substr(0, 2) == L"--") return false;
            auto& target = argument == L"--output" ? options.request.outputDirectory
                : argument == L"--output-file" ? options.request.explicitOutput
                : argument == L"--profile" ? options.profilePath
                : argument == L"--save-profile" ? options.saveProfilePath : options.reportPath;
            if (!target.empty() || !argv[index][0]) return false;
            target = argv[index];
        } else if (argument == L"--skip-existing" || argument == L"--overwrite" || argument == L"--rename"
            || argument == L"--newer-only") {
            if (conflictSpecified) return false;
            conflictSpecified = true;
            options.request.conflict = argument == L"--overwrite" ? Conflict::Replace
                : argument == L"--rename" ? Conflict::Rename
                : argument == L"--newer-only" ? Conflict::ReplaceOlder : Conflict::Skip;
        } else if (argument == L"--no-report") {
            options.noReport = true;
        } else if (argument == L"--quiet") {
            options.quiet = true;
        } else if (argument == L"--detailed") {
            options.detailed = true;
        } else if (argument == L"--dry-run") {
            options.dryRun = true;
        } else if (argument == L"--fail-fast") {
            options.failFast = true;
        } else return false;
    }
    if (options.request.inputs.empty() || (options.noReport && !options.reportPath.empty())
        || (options.dryRun && !options.saveProfilePath.empty())) return false;
    if (options.request.placement == Placement::PreserveTree && options.request.outputDirectory.empty()) return false;
    if (!options.request.outputDirectory.empty() && options.request.placement == Placement::NextToSource)
        options.request.placement = Placement::Directory;
    if (options.request.direction == Direction::Import && options.request.inputs.size() == 2
        && !_wcsicmp(options.request.inputs.back().extension().c_str(), L".fb2")) {
        if (!options.request.outputDirectory.empty() || !options.request.explicitOutput.empty()) return false;
        options.request.explicitOutput = options.request.inputs.back();
        options.request.inputs.pop_back();
    }
    return true;
}

fs::path ProgramPath()
{
    std::wstring executable(32768, L'\0');
    const auto length = ::GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
    if (!length || length >= executable.size()) throw std::runtime_error("Could not locate FBEConvertCLI.");
    executable.resize(length);
    return fs::path(executable);
}

bool SelectReportFormat(const fs::path& path, ReportFormat& format)
{
    const auto extension = path.extension();
    if (!_wcsicmp(extension.c_str(), L".json")) format = ReportFormat::Json;
    else if (!_wcsicmp(extension.c_str(), L".csv")) format = ReportFormat::Csv;
    else if (!_wcsicmp(extension.c_str(), L".html")) format = ReportFormat::Html;
    else return false;
    return true;
}

bool ApplySettings(std::wstring& profile, const std::vector<std::wstring>& settings,
    const std::vector<PluginDescriptor>& catalog)
{
    for (const auto& setting : settings) {
        const auto dot = setting.find(L'.');
        const auto equals = setting.find(L'=');
        if (dot == 0 || dot == std::wstring::npos || equals <= dot + 1
            || equals == std::wstring::npos) return false;
        const auto converter = setting.substr(0, dot);
        if (std::none_of(catalog.begin(), catalog.end(), [&](const PluginDescriptor& plugin) {
            return plugin.id == converter.c_str();
        })) return false;
        const auto key = setting.substr(dot + 1, equals - dot - 1);
        const auto value = setting.substr(equals + 1);
        const bool number = !value.empty() && value.find_first_not_of(L"0123456789") == std::wstring::npos;
        const auto encoded = number ? value : ProfileString(value);
        if (!SetConversionOption(profile, converter, key, encoded)) return false;
    }
    return true;
}

int Run(int argc, wchar_t** argv)
{
    FBE_TRACE_ZONE("Batch.Convert");
    Apartment com;
    if (FAILED(com.hr)) return Failed;
    if (argc == 1) { ShowInteractiveLaunchHelp(); return Success; }
    const std::wstring_view command = argv[1];
    if (command == L"--help" || command == L"-h"
        || (argc == 3 && (command == L"import" || command == L"export")
            && (std::wstring_view(argv[2]) == L"--help" || std::wstring_view(argv[2]) == L"-h"))) {
        PrintHelp();
        return Success;
    }
    if (command == L"--version") {
        std::wcout << FBE_VERSION_WSTRING;
        if (argc == 3 && std::wstring_view(argv[2]) == L"--detailed") {
#ifdef _WIN64
            std::wcout << L" x64";
#else
            std::wcout << L" Win32";
#endif
        }
        std::wcout << L'\n';
        return Success;
    }

    const auto program = ProgramPath();
    // Keep missing converters in the plan so their jobs receive a load diagnostic.
    const bool includeMissingModules = command != L"--formats";
    const auto catalog = ReadPluginCatalog(program.parent_path() / L"Plugins" / L"plugins.json", {}, includeMissingModules);
    if (command == L"--worker-convert") {
        if (argc != 8 && argc != 9) return Usage;
        if (argc == 9 && (!::SetEnvironmentVariableW(L"TMP", argv[8]) ||
            !::SetEnvironmentVariableW(L"TEMP", argv[8])))
            return static_cast<int>(SaveWorkerResult({Outcome::Error, L"Could not set the conversion worker temporary directory"}, argv[6]));
        const bool exporting = std::wstring_view(argv[4]) == L"fb2";
        const auto* plugin = FindConverter(catalog, exporting ? Direction::Export : Direction::Import,
            exporting ? argv[5] : argv[4]);
        if (!plugin)
            return static_cast<int>(SaveWorkerResult({Outcome::Error, L"Converter not available"}, argv[6]));
        Job job;
        job.source = argv[2];
        job.destination = argv[3];
        job.sourceFormat = argv[4];
        job.targetFormat = argv[5];
        const auto profile = *argv[7] ? LoadWorkerProfile(argv[7]) : std::wstring();
        if (*argv[7] && profile.empty())
            return static_cast<int>(SaveWorkerResult({Outcome::Error, L"Could not read the conversion profile"}, argv[6]));
        return static_cast<int>(SaveWorkerResult(ConvertFile(*plugin, job, profile), argv[6]));
    }
    const auto formats = AvailableFormats(catalog);
    if (command == L"--formats") {
        for (const auto& format : formats) {
            if (format.canImport) std::wcout << L"import " << format.id << L" (" << format.extension << L")\n";
            if (format.canExport) std::wcout << L"export " << format.id << L" (" << format.extension << L")\n";
        }
        return formats.empty() ? Failed : Success;
    }

    Options options;
    ReportFormat reportFormat = ReportFormat::Json;
    if (!Parse(argc, argv, options) || (!options.reportPath.empty() && !SelectReportFormat(options.reportPath, reportFormat))) {
        PrintHelp();
        return Usage;
    }
    constexpr LPCWSTR emptyProfile = L"{\"schemaVersion\":1,\"converters\":{}}\n";
    std::wstring profile = emptyProfile;
    if (!options.profilePath.empty()) {
        size_t converters = 0;
        if (!FbeRuntimeLocalization::ReadUtf8TextFile(options.profilePath.c_str(), profile)
            || profile.size() > 500 * 1024 || !ProfileConverters(profile, converters)) {
            std::wcerr << L"Invalid conversion profile.\n";
            return Usage;
        }
    }
    if (!ApplySettings(profile, options.settings, catalog)) {
        std::wcerr << L"Invalid converter option.\n";
        return Usage;
    }
    const ConsoleCancellation console;
    auto plan = BuildPlan(formats, options.request, IsCancelled);
    if (std::any_of(plan.diagnostics.begin(), plan.diagnostics.end(),
        [](const Diagnostic& diagnostic) { return diagnostic.issue == Issue::InvalidRequest; })) return Usage;
    if (options.dryRun) {
        for (const auto& job : plan.jobs)
            std::wcout << job.source << L" -> " << job.destination << L'\n';
        if (plan.cancelled) return Cancelled;
        return plan.jobs.empty() ? Failed : plan.diagnostics.empty() ? Success : Warnings;
    }
    if (!options.saveProfilePath.empty() && FAILED(SaveProfile(profile, fs::absolute(options.saveProfilePath)))) {
        std::wcerr << L"Could not save the conversion profile.\n";
        return Failed;
    }

    size_t lastProgress = 0;
    const bool replace = options.request.conflict == Conflict::Replace
        || options.request.conflict == Conflict::ReplaceOlder;
    const auto report = RunPlan(std::move(plan), {
        [&](const Job& job) {
            const auto* plugin = FindConverter(catalog, options.request.direction,
                options.request.direction == Direction::Import ? job.sourceFormat : job.targetFormat);
            if (!plugin) return JobResult{Outcome::Error, L"Converter not available"};
            const auto* key = plugin->id.GetString();
            std::wstring settings;
            if (!ConverterProfile(profile, key, settings))
                return JobResult{Outcome::Error, std::wstring(L"Invalid settings for ") + key};
            unsigned retries = options.retries;
            for (;;) {
                auto result = RunIsolatedConversion(program, job, replace, IsCancelled, settings,
                    options.timeout, options.preserveTimestamp);
                if (result.outcome != Outcome::Error || !retries) return result;
                --retries;
            }
        }, IsCancelled,
        [&](const RunReport& progress, const Job*) {
            if (options.progressEvery && progress.results.size() - lastProgress >= options.progressEvery) {
                lastProgress = progress.results.size();
                std::wcout << L"Processed " << lastProgress << L'\n';
            }
        }
    }, options.failFast);

    size_t converted = 0, errors = report.diagnostics.size(), warnings = 0, skipped = 0;
    for (const auto& item : report.results) {
        const auto status = item.execution.outcome;
        if (status == Outcome::Success || status == Outcome::Warning) ++converted;
        if (status == Outcome::Warning) ++warnings;
        if (status == Outcome::Error) {
            ++errors;
            std::wcerr << item.job.source.native() << L": " << item.execution.message << L'\n';
        } else if (!options.quiet && options.detailed
            && (!item.execution.message.empty() || !item.execution.information.empty())) {
            std::wcout << item.job.source.native() << L'\n';
            if (!item.execution.message.empty()) std::wcout << item.execution.message << L'\n';
            if (!item.execution.information.empty()) std::wcout << item.execution.information << L'\n';
        }
        if (status == Outcome::Skipped) ++skipped;
    }
    if (!options.quiet)
        std::wcout << L"Converted " << converted << L", warnings " << warnings << L", errors "
            << errors << L", skipped " << skipped << L'\n';
    if (options.reportPath.empty()) {
        FILETIME timestamp{};
        ::GetSystemTimeAsFileTime(&timestamp);
        ULARGE_INTEGER ticks{};
        ticks.LowPart = timestamp.dwLowDateTime;
        ticks.HighPart = timestamp.dwHighDateTime;
        options.reportPath = L"fbe-conversion-" + std::to_wstring(ticks.QuadPart)
            + L"-" + std::to_wstring(::GetCurrentProcessId()) + L".json";
    }
    if (!options.noReport
        && FAILED(WriteReport(report, reportFormat, fs::absolute(options.reportPath)))) {
        std::wcerr << L"Could not save report: " << options.reportPath << L'\n';
        ++errors;
    }
    if (report.cancelled) return Cancelled;
    if (errors || report.results.empty()) return converted ? Partial : Failed;
    return warnings || skipped ? Warnings : Success;
}

}

int wmain(int argc, wchar_t** argv)
{
    ::SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
    _setmode(_fileno(stdout), _O_U8TEXT);
    _setmode(_fileno(stderr), _O_U8TEXT);
    try {
#ifdef __SANITIZE_ADDRESS__
        if (!FbeConversion::WaitForSanitizerProcessObservation()) {
            std::wcerr << L"The ASan test runner did not acknowledge the converter process.\n";
            return 70;
        }
#endif
        return Run(argc, argv);
    } catch (const std::exception&) {
        std::wcerr << L"FBEConvertCLI could not complete the request.\n";
        return Failed;
    }
}
