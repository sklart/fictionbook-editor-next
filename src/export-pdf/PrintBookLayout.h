#pragma once

#include "PrintDocument.h"
#include "PrintGlyphRuns.h"
#include "PrintImage.h"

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
};

inline constexpr double TableCellPadding = 3.0;

struct PrintImagePlacement {
    std::shared_ptr<const PrintImage> image;
    double top = 0;
    double captionGap = 0;
};

struct PrintContentBlock {
    std::wstring heading;
    std::size_t headingLevel = 0;
    MeasuredBlock box;
    std::vector<MeasuredLine> lines;
    PrintGlyphLines glyphs;
    std::vector<std::vector<PrintTableCell>> tableRows;
    std::optional<PrintImagePlacement> illustration;
};

struct PrintBookPlan {
    std::wstring title;
    std::vector<PrintContentBlock> blocks;
    std::vector<PlannedPage> pages;
    std::vector<std::wstring> lowResolutionImages;
};

struct BookLayoutOptions {
    PageOptions page;
    ParagraphTypography text;
    std::size_t pageLimit;
    std::size_t lineLimit;
    BreakBefore chapterBreak = BreakBefore::None;
    PrintImageOptions images;
};

HRESULT LayoutPrintBook(IDWriteFactory& factory, IDWriteFontCollection* fonts, const PrintNode& book,
    const BookLayoutOptions& options, PrintBookPlan& result,
    const std::function<bool()>& cancelled = {});

}
