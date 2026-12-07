#pragma once

#include "../../common/conversion/ConversionPlan.h"
#include <windows.h>

namespace FbeConversion {

using ShowFormatSettings = std::function<HRESULT(HWND)>;
using FindFormatSettings = std::function<ShowFormatSettings(const Format&)>;

void ShowBatchConversion(HWND owner, Direction direction, const std::vector<Format>& formats,
    std::vector<std::filesystem::path> inputs, const std::filesystem::path& worker,
    const FindFormatSettings& findSettings);
bool TestBatchConversion(HWND owner, Direction direction, const std::vector<Format>& formats,
    const std::filesystem::path& input, const std::filesystem::path& outputFolder,
    const std::filesystem::path& worker, const FindFormatSettings& findSettings,
    const std::function<bool(HWND)>& capture);

}
