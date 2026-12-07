#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <system_error>
#include <vector>

namespace FbeConversion {

enum class Direction { Import, Export };
enum class Conflict { Skip, Rename, Replace, ReplaceOlder };
enum class Placement { NextToSource, Directory, PreserveTree };

struct Format {
    std::wstring id;
    std::wstring extension; // Includes the leading dot.
    bool canImport = false;
    bool canExport = false;
};

struct PlanRequest {
    Direction direction = Direction::Import;
    std::vector<std::filesystem::path> inputs;
    std::vector<std::wstring> formats;
    Placement placement = Placement::NextToSource;
    std::filesystem::path outputDirectory;
    std::filesystem::path explicitOutput;
    Conflict conflict = Conflict::Skip;
    size_t startIndex = 0;
    size_t limit = 0;
    bool recursive = false;
};

enum class Issue {
    InvalidRequest, UnsupportedFormat, InaccessibleInput, ReparseDirectory,
    InvalidOutput, OutputExists, SourceCollision, JobCollision
};

struct Diagnostic {
    Issue issue;
    std::filesystem::path path;
    std::error_code error;
};

enum class JobState { Ready, Skipped, Invalid };

struct Job {
    std::filesystem::path source;
    std::filesystem::path destination;
    std::wstring sourceFormat;
    std::wstring targetFormat;
    JobState state = JobState::Ready;
    std::vector<Diagnostic> diagnostics;
};

struct Plan {
    std::vector<Job> jobs;
    std::vector<Diagnostic> diagnostics;
    bool cancelled = false;
};

std::wstring InputFormat(const std::vector<Format>& formats, const PlanRequest& request,
    const std::filesystem::path& path);

Plan BuildPlan(const std::vector<Format>& formats, const PlanRequest& request,
    const std::function<bool()>& isCancelled = {});

}
