#pragma once

#include "PrintTextLayout.h"
#include <optional>

namespace FbePrint {

struct PositionedGlyph {
    UINT16 index;
    double x;
    double y;
};

struct GlyphCluster {
    int utf8Bytes;
    int glyphCount;
};

struct PrintStrike {
    double left, width, top, thickness;
};

struct PrintGlyphRun {
    ATL::CComPtr<IDWriteFontFace> font;
    float points;
    std::string utf8;
    std::vector<PositionedGlyph> glyphs;
    std::vector<GlyphCluster> clusters;
    bool reverseClusters = false;
    std::optional<PrintStrike> strike;
};

using PrintGlyphLines = std::vector<std::vector<PrintGlyphRun>>;

HRESULT CapturePrintGlyphRuns(const MeasuredParagraph& paragraph, PrintGlyphLines& lines);

}
