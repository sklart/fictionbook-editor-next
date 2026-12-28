#pragma once

#include "MobiConversion.h"

namespace FbeMobi {

class MobiSettings;
HRESULT ShowMobiOptions(HINSTANCE instance, HWND owner, FormatProbeResult probe,
    const BookMetadata& metadata, ImportOptions& options, MobiSettings& settings, const wchar_t* source = nullptr);

}
