#pragma once

#include "ConversionRun.h"
#include <windows.h>

namespace FbeConversion {

enum class ReportFormat { Html, Csv, Json };

std::wstring LocalizedDiagnostics(const std::vector<Diagnostic>& diagnostics, std::wstring message = {});

// Reports never overwrite an existing file. Callers can choose another name.
HRESULT WriteReport(const RunReport& report, ReportFormat format,
    const std::filesystem::path& destination);

}
