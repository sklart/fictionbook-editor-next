#pragma once

#include "PrintBookLayout.h"

namespace FbePrint {

HRESULT ShowPrintPreviewDialog(HINSTANCE instance, HWND owner, const PrintBookPlan& plan,
    const std::function<bool()>& cancelled = {});

}
