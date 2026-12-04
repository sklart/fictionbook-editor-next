#include "ConversionRun.h"

#include <utility>

namespace FbeConversion {

RunReport RunPlan(Plan plan, const RunCallbacks& callbacks, bool failFast)
{
    RunReport report;
    report.cancelled = plan.cancelled;
    report.diagnostics = std::move(plan.diagnostics);
    report.results.reserve(plan.jobs.size());
    bool stoppedOnError = false;
    for (auto& job : plan.jobs) {
        Result result{std::move(job), {Outcome::Pending, {}}, {}};
        if (result.job.state == JobState::Skipped) {
            result.execution.outcome = Outcome::Skipped;
        } else if (result.job.state == JobState::Invalid) {
            result.execution.outcome = Outcome::Error;
        } else if (report.cancelled || (callbacks.isCancelled && callbacks.isCancelled())) {
            report.cancelled = true;
            result.execution.outcome = Outcome::Cancelled;
        } else if (!stoppedOnError) {
            if (callbacks.progress) callbacks.progress(report, &result.job);
            const auto start = std::chrono::steady_clock::now();
            result.execution = callbacks.convert(result.job);
            result.elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - start);
            report.cancelled = result.execution.outcome == Outcome::Cancelled;
        }
        stoppedOnError |= failFast && result.execution.outcome == Outcome::Error;
        report.results.push_back(std::move(result));
    }
    if (callbacks.progress) callbacks.progress(report, nullptr);
    return report;
}

}
