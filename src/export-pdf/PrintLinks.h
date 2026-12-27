#pragma once

#include "PrintTextLayout.h"

namespace FbePrint {

struct TextLinkRange {
    UINT32 firstUnit, length;
    std::wstring_view href;
};

struct PrintLinkRange {
    UINT32 firstUnit, length;
    std::size_t target;
};

struct PrintLinkRegion {
    double left, width;
    std::size_t target;
};

using PrintLinkLines = std::vector<std::vector<PrintLinkRegion>>;

struct PrintDestination {
    std::size_t page;
    double x, y;
};

struct PrintLinkTarget {
    std::optional<PrintDestination> destination;
    std::string uri;
};

HRESULT MeasurePrintLinks(const MeasuredParagraph& paragraph, const std::vector<PrintLinkRange>& ranges,
    PrintLinkLines& result);

// Only ASCII URI characters reach the PDF link action. Empty means the
// original address must be left as visible text.
std::string PrintExternalUri(std::wstring_view href);

}
