#pragma once

#include "ConversionRun.h"

namespace FbeConversion {

enum class WorkerExit : unsigned { Success = 0, Warning = 1, Cancelled = 4, Error = 5 };

WorkerExit SaveWorkerResult(const JobResult& result, const std::filesystem::path& message);
std::wstring LoadWorkerProfile(const std::filesystem::path& path);

JobResult RunIsolatedConversion(const std::filesystem::path& worker, const Job& job, bool replace,
    const std::function<bool()>& isCancelled, const std::wstring& profile = {},
    std::chrono::seconds timeout = {}, bool preserveTimestamp = false);

}
