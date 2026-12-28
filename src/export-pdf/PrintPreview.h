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

// Renders a physical page or a rectangle within it, using pixel coordinates
// at the caller's scale. An omitted region renders the whole page.
HRESULT RenderPrintPreview(const PrintBookPlan& plan, std::size_t pageIndex, double pixelsPerPoint,
    bool showMargins, PrintPreviewBitmap& result, const std::function<bool()>& cancelled = {},
    const RECT* region = nullptr);

}
