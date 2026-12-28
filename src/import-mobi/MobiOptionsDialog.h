#pragma once

#include "MobiConversion.h"

namespace FbeMobi {

HRESULT ShowMobiOptions(HINSTANCE instance, HWND owner, FormatProbeResult probe,
    const BookMetadata& metadata, ImportOptions& options);

}
