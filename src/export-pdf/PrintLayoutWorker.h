#pragma once

#include "PrintBookLayout.h"

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace FbePrint {

class PrintLayoutWorker {
public:
    struct Result {
        std::uint64_t revision;
        HRESULT status;
        PrintBookPlan plan;
    };

    explicit PrintLayoutWorker(const PrintNode& book);
    ~PrintLayoutWorker();
    void Invalidate(std::uint64_t revision);
    void Submit(std::uint64_t revision, BookLayoutOptions options);
    std::optional<Result> Take(std::uint64_t revision);

private:
    struct Request {
        std::uint64_t revision;
        BookLayoutOptions options;
    };
    void Run();

    const PrintNode& book_;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::optional<Request> pending_;
    std::optional<Result> complete_;
    std::atomic<std::uint64_t> revision_{0};
    std::atomic<bool> closing_{false};
    std::thread thread_;
};

}
