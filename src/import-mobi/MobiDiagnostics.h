#pragma once

#include "MobiConversion.h"

#include <objidl.h>

namespace FbeMobi {

using ImportPhaseTimes = std::array<ULONGLONG, 3>;

HRESULT SaveMobiDiagnostics(const ImportOptions& options, const ImportPhaseTimes& started, ULONGLONG finished,
    const PackageResult& package, HRESULT importResult, IStream* fb2, const IsCancelled& cancelled,
    std::wstring& writtenFiles) noexcept;

}
