#include "../../src/common/conversion/ConversionPlan.h"
#include "../../src/common/conversion/ConversionRun.h"
#include "../../src/common/conversion/ConversionReport.h"
#include "../../src/common/conversion/ConversionWorker.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace fs = std::filesystem;
using namespace FbeConversion;

namespace {

void Require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

void Touch(const fs::path& path)
{
    fs::create_directories(path.parent_path());
    std::ofstream file(path);
    file << "existing";
    Require(file.good(), "could not write fixture");
}

void TestImport(const std::vector<Format>& formats, const fs::path& root)
{
    const auto flat = root / L"Книга.epub";
    const auto nested = root / L"sub" / L"Книга.FB3";
    const auto output = root / L"result";
    Touch(flat);
    Touch(nested);
    Touch(output / L"ignore.epub");
    Touch(root / L"unrelated.txt");
    Touch(output / L"Книга.fb2");

    PlanRequest request;
    request.inputs = {flat, root, nested, root / L"missing.epub", root / L"unrelated.txt"};
    request.placement = Placement::PreserveTree;
    request.outputDirectory = output;
    request.recursive = true;
    auto plan = BuildPlan(formats, request);
    Require(plan.diagnostics.size() == 2, "expected missing and unsupported diagnostics");
    Require(plan.jobs.size() == 2, "expected deduplication and exclusion of outputs");
    Require(plan.jobs[0].state == JobState::Skipped, "skip should protect an existing result");
    Require(plan.jobs[1].sourceFormat == L"fb3" && plan.jobs[1].targetFormat == L"fb2",
        "format detection should be case-insensitive");
    Require(plan.jobs[1].destination == output / L"sub" / L"Книга.fb2", "preserve tree placement");

    request.conflict = Conflict::Rename;
    request.placement = Placement::Directory;
    plan = BuildPlan(formats, request);
    Require(plan.jobs[0].destination == output / L"Книга (2).fb2", "rename existing result");
    Require(plan.jobs[1].destination == output / L"Книга (3).fb2", "rename queued collision");

    request.conflict = Conflict::Replace;
    plan = BuildPlan(formats, request);
    Require(plan.jobs[0].state == JobState::Ready && plan.jobs[1].state == JobState::Skipped,
        "replace should not allow two jobs to share a destination");

    request.formats = {L"EPUB"};
    request.inputs = {root};
    request.recursive = false;
    plan = BuildPlan(formats, request, [] { return true; });
    Require(plan.cancelled && plan.jobs.empty(), "planning should respect cancellation");
    plan = BuildPlan(formats, request);
    Require(plan.jobs.size() == 1 && plan.jobs[0].source == flat, "filter formats without recursion");

    request = {};
    request.inputs = {flat};
    request.conflict = Conflict::Replace;
    request.explicitOutput = flat;
    plan = BuildPlan(formats, request);
    Require(plan.jobs.size() == 1 && plan.jobs[0].state == JobState::Skipped
        && plan.jobs[0].diagnostics.front().issue == Issue::SourceCollision,
        "explicit output must not overwrite its input");

    const auto alias = root / L"source-alias.fb2";
    fs::create_hard_link(flat, alias);
    request.explicitOutput = alias;
    plan = BuildPlan(formats, request);
    Require(plan.jobs.size() == 1 && plan.jobs[0].state == JobState::Skipped
        && plan.jobs[0].diagnostics.front().issue == Issue::SourceCollision,
        "explicit output must not overwrite a hard link to its input");
    request.conflict = Conflict::Rename;
    plan = BuildPlan(formats, request);
    Require(plan.jobs.size() == 1 && plan.jobs[0].state == JobState::Ready
        && plan.jobs[0].destination == root / L"source-alias (2).fb2",
        "rename should choose a distinct output when the requested name hard-links to the input");
}

void TestExport(const std::vector<Format>& formats, const fs::path& root)
{
    Touch(root / L"Book.FB2");
    Touch(root / L"sub" / L"Other.fb2");
    Touch(root / L"sub" / L"ignore.fbd");
    PlanRequest request;
    request.direction = Direction::Export;
    request.inputs = {root};
    request.formats = {L"EPUB", L"docx", L"epub", L"fb3", L"html"};
    request.recursive = true;
    const auto plan = BuildPlan(formats, request);
    Require(plan.diagnostics.empty() && plan.jobs.size() == 8,
        "two FB2 inputs should produce eight jobs across four formats");
    Require(std::all_of(plan.jobs.begin(), plan.jobs.end(),
        [](const Job& job) { return job.state == JobState::Ready && job.sourceFormat == L"fb2"; }),
        "all export jobs should be ready");
    Require(plan.jobs[3].destination == root / L"Book.html", "HTML output name");

    size_t calls = 0;
    const auto convert = [&](const Job&) {
        return JobResult{++calls == 1 ? Outcome::Error : Outcome::Success, {}};
    };
    auto report = RunPlan(plan, {convert, {}, {}}, false);
    Require(calls == 8 && report.results.back().execution.outcome == Outcome::Success,
        "continue after a conversion error by default");

    calls = 0;
    report = RunPlan(plan, {convert, {}, {}}, true);
    Require(calls == 1 && report.results.back().execution.outcome == Outcome::Pending,
        "fail-fast should leave later jobs unattempted in the report");

    calls = 0;
    report = RunPlan(plan, {
        [&](const Job&) { ++calls; return JobResult{Outcome::Warning, L"Книга, \"<tag>&\"\nsecond line", L"inventory-only"}; },
        [&]() { return calls == 1; }, {}
    }, false);
    Require(calls == 1 && report.cancelled && report.results.front().execution.outcome == Outcome::Warning
        && report.results.back().execution.outcome == Outcome::Cancelled,
        "cancel remaining jobs while preserving completed results");
    const auto json = root / L"report.json";
    Require(SUCCEEDED(WriteReport(report, ReportFormat::Json, json)), "write JSON report");
    Require(WriteReport(report, ReportFormat::Json, json) == HRESULT_FROM_WIN32(ERROR_FILE_EXISTS),
        "do not replace an existing report");
    Require(SUCCEEDED(WriteReport(report, ReportFormat::Csv, root / L"report.csv")), "write CSV report");
    Require(SUCCEEDED(WriteReport(report, ReportFormat::Html, root / L"report.html")), "write HTML report");
}

void TestWorker(const fs::path& executable, const fs::path& root)
{
    const auto source = root / L"Книга.epub";
    const auto target = root / L"Книга.fb2";
    Touch(source);
    Touch(target);
    Job job;
    job.source = source;
    job.destination = target;
    job.sourceFormat = L"crash";
    job.targetFormat = L"fb2";
    const auto original = fs::file_size(target);
    Require(RunIsolatedConversion(executable, job, true, {}).outcome == Outcome::Error
        && fs::file_size(target) == original, "worker failure should preserve an existing result");
    job.sourceFormat = L"wait";
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(200);
    Require(RunIsolatedConversion(executable, job, true, [&]() {
        return std::chrono::steady_clock::now() >= until;
    }).outcome == Outcome::Cancelled && fs::file_size(target) == original,
        "cancelling an isolated worker should preserve an existing result");
    job.sourceFormat = L"epub";
    Require(RunIsolatedConversion(executable, job, false, {}).outcome == Outcome::Skipped
        && fs::file_size(target) == original, "publication should enforce skip at commit time");
    const auto result = RunIsolatedConversion(executable, job, true, {});
    Require(result.outcome == Outcome::Warning && result.message == L"worker warning"
        && result.information == L"worker inventory" && fs::file_size(target) == 1,
        "publish both worker messages without attaching a console");
    for (const auto& entry : fs::directory_iterator(root))
        Require(!entry.is_directory(), "worker must clean temporary directories");
}

}

int wmain(int argc, wchar_t** argv)
{
    if (argc == 8 && std::wstring_view(argv[1]) == L"--worker-convert") {
        if (std::wstring_view(argv[4]) == L"crash") ::ExitProcess(0xC0000005);
        if (std::wstring_view(argv[4]) == L"wait") ::Sleep(10000);
        std::ofstream{fs::path(argv[3])} << 'x';
        const auto inventory = ::GetConsoleCP() ? L"worker inventory (console attached)" : L"worker inventory";
        return static_cast<int>(SaveWorkerResult({Outcome::Warning, L"worker warning", inventory}, argv[6]));
    }
    if (argc != 2) return 2;
    try {
        const std::vector<Format> formats = {
            {L"epub", L".epub", true, true}, {L"fb3", L".fb3", true, true},
            {L"docx", L".docx", false, true}, {L"html", L".html", false, true}
        };
        const fs::path root(argv[1]);
        TestImport(formats, root / L"import");
        TestExport(formats, root / L"export");
        TestWorker(fs::absolute(argv[0]), root / L"worker");
        std::cout << "Conversion planning checks passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
