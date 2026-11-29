#pragma once

#include "Fb2Operations.h"
#include <atomic>
#include <memory>

namespace Fb2Operations {

void CheckOutputTarget(const std::wstring& target, const std::vector<Source>& inputs, bool overwrite,
    const std::wstring& externalCoverPath = {});

// Keep these objects until all selected parts are staged. Destroying an
// uncommitted object removes its temporary file.
class StagedOutput {
public:
    StagedOutput(const Result& result, const std::wstring& target, const std::vector<Source>& inputs,
        const std::wstring& schemaPath, bool overwrite, const Cancel& cancel = {},
        std::vector<std::wstring>* warnings = nullptr, const std::atomic_bool* cancelled = nullptr,
        const OperationProgress& progress = {});
    ~StagedOutput();
    void Commit(const Cancel& cancel = {});

private:
    struct State;
    std::unique_ptr<State> state_;
};

void WriteOutput(const Result& result, const std::wstring& target, const std::vector<Source>& inputs,
    const std::wstring& schemaPath, bool overwrite, const Cancel& cancel = {},
    std::vector<std::wstring>* warnings = nullptr);

}
