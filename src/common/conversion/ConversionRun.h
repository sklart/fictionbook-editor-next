#pragma once

#include "ConversionPlan.h"

#include <chrono>
#include <functional>

namespace FbeConversion {

enum class Outcome { Pending, Success, Warning, Error, Skipped, Cancelled };

struct JobResult {
    Outcome outcome;
    std::wstring message;
    std::wstring information{};
};

struct Result {
    Job job;
    JobResult execution;
    std::chrono::milliseconds elapsed{};
};

struct RunReport {
    std::vector<Result> results;
    std::vector<Diagnostic> diagnostics;
    bool cancelled = false;
};

struct RunCallbacks {
    std::function<JobResult(const Job&)> convert;
    std::function<bool()> isCancelled;
    std::function<void(const RunReport&, const Job*)> progress;
};

// Runs synchronously on the caller's worker thread. The adapter may share
// isCancelled with a converter or its isolated child process.
RunReport RunPlan(Plan plan, const RunCallbacks& callbacks, bool failFast);

}
