#include "ConversionPlan.h"

#include <windows.h>
#include <algorithm>
#include <set>
#include <string_view>
#include <utility>

namespace FbeConversion {
namespace {

namespace fs = std::filesystem;

int Compare(std::wstring_view left, std::wstring_view right)
{
    return ::CompareStringOrdinal(left.data(), static_cast<int>(left.size()),
        right.data(), static_cast<int>(right.size()), TRUE);
}

bool SameText(std::wstring_view left, std::wstring_view right)
{
    return Compare(left, right) == CSTR_EQUAL;
}

struct PathLess {
    bool operator()(const fs::path& left, const fs::path& right) const
    {
        return Compare(left.native(), right.native()) == CSTR_LESS_THAN;
    }
};

using Paths = std::set<fs::path, PathLess>;

fs::path Resolve(const fs::path& path, std::error_code& error)
{
    const auto fullPath = fs::absolute(path, error);
    if (error) return {};
    return fs::weakly_canonical(fullPath, error).make_preferred();
}

bool IsWithin(const fs::path& path, const fs::path& parent)
{
    if (parent.empty()) return false;
    auto current = path.begin();
    for (const auto& part : parent) {
        if (current == path.end() || !SameText(current->native(), part.native())) return false;
        ++current;
    }
    return true;
}

struct Input {
    fs::path path;
    fs::path treeRoot;
    std::wstring format;
};

}

std::wstring InputFormat(const std::vector<Format>& formats, const PlanRequest& request,
    const fs::path& path)
{
    const auto extension = path.extension().native();
    if (request.direction == Direction::Export)
        return SameText(extension, L".fb2") ? L"fb2" : L"";
    for (const auto& format : formats) {
        const auto selected = std::any_of(request.formats.begin(), request.formats.end(),
            [&](const std::wstring& id) { return SameText(id, format.id); });
        if (format.canImport && SameText(extension, format.extension)
            && (request.formats.empty() || selected)) return format.id;
    }
    return {};
}

namespace {

void Collect(const std::vector<Format>& formats, const PlanRequest& request, const fs::path& path,
    const fs::path& treeRoot, const fs::path& excludedTree, Plan& plan, Paths& seen, Paths& sources,
    std::vector<Input>& inputs, const std::function<bool()>& isCancelled)
{
    if (isCancelled && isCancelled()) { plan.cancelled = true; return; }
    const auto attributes = ::GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        plan.diagnostics.push_back({Issue::InaccessibleInput, path,
            std::error_code(static_cast<int>(::GetLastError()), std::system_category())});
        return;
    }

    if (!(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        const auto format = InputFormat(formats, request, path);
        if (format.empty() && !treeRoot.empty()) return;
        std::error_code error;
        const auto resolved = Resolve(path, error);
        if (error) {
            plan.diagnostics.push_back({Issue::InaccessibleInput, path, error});
            return;
        }
        sources.insert(resolved);
        if (format.empty()) plan.diagnostics.push_back({Issue::UnsupportedFormat, path, {}});
        else if (seen.insert(resolved).second)
            inputs.push_back({path, treeRoot.empty() ? path.parent_path() : treeRoot, format});
        return;
    }

    if (!treeRoot.empty() && (!request.recursive || IsWithin(path, excludedTree))) return;
    if (attributes & FILE_ATTRIBUTE_REPARSE_POINT) {
        plan.diagnostics.push_back({Issue::ReparseDirectory, path, {}});
        return;
    }

    std::vector<fs::path> children;
    std::error_code error;
    fs::directory_iterator item(path, error), end;
    for (; item != end && !error; item.increment(error)) {
        if (isCancelled && isCancelled()) { plan.cancelled = true; return; }
        children.push_back(item->path());
    }
    if (error) plan.diagnostics.push_back({Issue::InaccessibleInput, path, error});
    std::sort(children.begin(), children.end(), PathLess{});
    for (const auto& child : children) {
        Collect(formats, request, child, treeRoot.empty() ? path : treeRoot, excludedTree,
            plan, seen, sources, inputs, isCancelled);
        if (plan.cancelled) break;
    }
}

fs::path Destination(const Input& input, const Format& target, const PlanRequest& request)
{
    if (!request.explicitOutput.empty()) return request.explicitOutput;
    fs::path directory = input.path.parent_path();
    if (request.placement != Placement::NextToSource) directory = request.outputDirectory;
    if (request.placement == Placement::PreserveTree) {
        const auto relative = input.path.parent_path().lexically_relative(input.treeRoot);
        if (relative != L".") directory /= relative;
    }
    auto name = input.path.filename();
    name.replace_extension(target.extension);
    return directory / name;
}

bool AliasesSource(const fs::path& destination, const Paths& sources, bool exists)
{
    if (sources.find(destination) != sources.end()) return true;
    if (!exists) return false;
    return std::any_of(sources.begin(), sources.end(), [&](const fs::path& source) {
        std::error_code error;
        return fs::equivalent(source, destination, error);
    });
}

void Reserve(Job& job, const Paths& sources, Paths& outputs, Conflict conflict)
{
    const auto requested = job.destination;
    for (unsigned suffix = 1; ; ++suffix) {
        std::error_code error;
        const auto resolved = Resolve(job.destination, error);
        if (!error) {
            const auto status = fs::status(job.destination, error);
            if (error == std::errc::no_such_file_or_directory) error.clear();
            if (!error) {
                const bool exists = fs::exists(status);
                // Rename will try another name for any existing file, even if it
                // is a hard link to an input. Only other policies need that detail.
                const bool aliasesSource = AliasesSource(resolved, sources, exists && conflict != Conflict::Rename);
                const bool reserved = outputs.find(resolved) != outputs.end();
                bool replaceExisting = conflict == Conflict::Replace;
                if (conflict == Conflict::ReplaceOlder && fs::is_regular_file(status)) {
                    const auto sourceTime = fs::last_write_time(job.source, error);
                    if (!error) {
                        const auto outputTime = fs::last_write_time(job.destination, error);
                        replaceExisting = !error && sourceTime > outputTime;
                    }
                }
                if (!aliasesSource && !reserved && (!exists
                    || (replaceExisting && fs::is_regular_file(status)))) {
                    outputs.insert(resolved);
                    return;
                }
                if (conflict != Conflict::Rename) {
                    job.state = JobState::Skipped;
                    const auto issue = aliasesSource ? Issue::SourceCollision
                        : reserved ? Issue::JobCollision : Issue::OutputExists;
                    job.diagnostics.push_back({issue, job.destination, {}});
                    return;
                }
                job.destination = requested.parent_path() /
                    (requested.stem().native() + L" (" + std::to_wstring(suffix + 1)
                        + L")" + requested.extension().native());
                continue;
            }
        }
        job.state = JobState::Invalid;
        job.diagnostics.push_back({Issue::InvalidOutput, job.destination, error});
        return;
    }
}

std::vector<Format> Targets(const std::vector<Format>& formats, const PlanRequest& request, Plan& plan)
{
    std::vector<Format> result;
    for (const auto& id : request.formats) {
        const auto match = std::find_if(formats.begin(), formats.end(), [&](const Format& format) {
            return SameText(format.id, id)
                && (request.direction == Direction::Import ? format.canImport : format.canExport);
        });
        if (match == formats.end()) plan.diagnostics.push_back({Issue::UnsupportedFormat, id, {}});
        else if (std::none_of(result.begin(), result.end(), [&](const Format& format) {
            return SameText(format.id, id);
        })) result.push_back(*match);
    }
    if (request.direction == Direction::Import) return {{L"fb2", L".fb2", false, false}};
    if (result.empty() && plan.diagnostics.empty())
        plan.diagnostics.push_back({Issue::InvalidRequest, {}, {}});
    return result;
}

}

Plan BuildPlan(const std::vector<Format>& formats, const PlanRequest& request,
    const std::function<bool()>& isCancelled)
{
    Plan plan;
    if (request.inputs.empty() || (request.placement != Placement::NextToSource
        && request.outputDirectory.empty()) || (!request.explicitOutput.empty()
        && request.placement != Placement::NextToSource)) {
        plan.diagnostics.push_back({Issue::InvalidRequest, {}, {}});
        return plan;
    }
    const auto targets = Targets(formats, request, plan);
    if (!plan.diagnostics.empty()) return plan;

    fs::path outputRoot;
    if (!request.outputDirectory.empty()) {
        std::error_code error;
        outputRoot = Resolve(request.outputDirectory, error);
        if (error) {
            plan.diagnostics.push_back({Issue::InvalidOutput, request.outputDirectory, error});
            return plan;
        }
    }
    std::vector<Input> inputs;
    Paths seen, sources;
    for (const auto& input : request.inputs) {
        std::error_code error;
        const auto path = fs::absolute(input, error).lexically_normal().make_preferred();
        if (error) plan.diagnostics.push_back({Issue::InaccessibleInput, input, error});
        else {
            const auto root = Resolve(path, error);
            const bool excludeOutput = !error && IsWithin(outputRoot, root)
                && !SameText(outputRoot.native(), root.native());
            Collect(formats, request, path, {}, excludeOutput ? outputRoot : fs::path(),
                plan, seen, sources, inputs, isCancelled);
            if (plan.cancelled) return plan;
        }
    }
    if (!request.explicitOutput.empty() && (inputs.size() != 1 || targets.size() != 1)) {
        plan.diagnostics.push_back({Issue::InvalidRequest, request.explicitOutput, {}});
        return plan;
    }
    Paths outputs;
    size_t count = 0;
    for (size_t index = request.startIndex; index < inputs.size(); ++index) {
        if (request.limit && count == request.limit) break;
        const auto& input = inputs[index];
        if (isCancelled && isCancelled()) { plan.cancelled = true; break; }
        ++count;
        for (const auto& target : targets) {
            Job job;
            job.source = input.path;
            job.sourceFormat = input.format;
            job.targetFormat = target.id;
            std::error_code error;
            job.destination = fs::absolute(Destination(input, target, request), error).lexically_normal();
            if (!error) Reserve(job, sources, outputs, request.conflict);
            else {
                job.state = JobState::Invalid;
                job.diagnostics.push_back({Issue::InvalidOutput, {}, error});
            }
            plan.jobs.push_back(std::move(job));
        }
    }
    return plan;
}

}
