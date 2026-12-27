#pragma once

#include "PrintBookLayout.h"

namespace FbePrint {

struct PrintPreviewBitmap {
    unsigned width = 0;
    unsigned height = 0;
    unsigned stride = 0;
    // Top-down BGRA with an opaque white paper background.
    std::vector<std::uint8_t> pixels;
};

// Renders one physical page from the final plan. The caller chooses the
// scale and can keep or discard the returned bitmap independently of the plan.
HRESULT RenderPrintPreview(const PrintBookPlan& plan, std::size_t pageIndex, double pixelsPerPoint,
    bool showMargins, PrintPreviewBitmap& result, const std::function<bool()>& cancelled = {});

}
