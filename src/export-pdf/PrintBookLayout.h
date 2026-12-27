#pragma once

#include "PrintDocument.h"
#include "PrintGlyphRuns.h"
#include "PrintImage.h"
#include "PrintLinks.h"

#include <memory>

namespace FbePrint {

struct PrintTableCell {
    double left;
    double top;
    double width;
    double height;
    double textTop;
    bool header;
    std::vector<MeasuredLine> lines;
    PrintGlyphLines glyphs;
    PrintLinkLines links;
};

inline constexpr double TableCellPadding = 3.0;

struct PrintImagePlacement {
    std::shared_ptr<const PrintImage> image;
    double top = 0;
    double captionGap = 0;
};

struct PrintAnchor {
    std::wstring id;
    std::size_t line;
    double x, y;
};

struct PrintContentBlock {
    std::wstring heading;
    std::size_t headingLevel = 0;
    MeasuredBlock box;
    std::vector<MeasuredLine> lines;
    PrintGlyphLines glyphs;
    PrintLinkLines links;
    std::vector<std::vector<PrintTableCell>> tableRows;
    std::optional<PrintImagePlacement> illustration;
    std::vector<PrintAnchor> anchors;
};

struct PrintBookPlan {
    std::wstring title;
    std::vector<PrintContentBlock> blocks;
    std::vector<PlannedPage> pages;
    std::vector<std::wstring> lowResolutionImages;
    std::vector<PrintLinkTarget> linkTargets;
    std::size_t invalidLinkTargets = 0;
};

struct BookLayoutOptions {
    PageOptions page;
    ParagraphTypography text;
    std::size_t pageLimit;
    std::size_t lineLimit;
    BreakBefore chapterBreak = BreakBefore::None;
    PrintImageOptions images;
    bool activeExternalLinks = true;
};

HRESULT LayoutPrintBook(IDWriteFactory& factory, IDWriteFontCollection* fonts, const PrintNode& book,
    const BookLayoutOptions& options, PrintBookPlan& result,
    const std::function<bool()>& cancelled = {});

}
