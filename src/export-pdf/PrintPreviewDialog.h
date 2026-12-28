#pragma once

#include "PrintBookLayout.h"

namespace FbePrint {

class PrintSettings;
HRESULT ShowPrintPreviewDialog(HINSTANCE instance, HWND owner, const PrintNode& book,
    const BookLayoutOptions& initial, PrintBookPlan& accepted, PrintSettings& settings,
    const std::function<bool()>& cancelled = {});

}
