#pragma once

#include "PrintBookLayout.h"

namespace FbePrint {

HRESULT ShowPrintPreviewDialog(HINSTANCE instance, HWND owner, const PrintNode& book,
    const BookLayoutOptions& initial, PrintBookPlan& accepted,
    const std::function<bool()>& cancelled = {});

}
