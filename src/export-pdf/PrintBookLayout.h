#pragma once

#include "PrintDocument.h"
#include "PrintGlyphRuns.h"

namespace FbePrint {

struct PrintContentBlock {
    std::wstring heading;
    std::size_t headingLevel = 0;
    MeasuredBlock box;
    std::vector<MeasuredLine> lines;
    PrintGlyphLines glyphs;
};

struct PrintBookPlan {
    std::wstring title;
    std::vector<PrintContentBlock> blocks;
    std::vector<PlannedPage> pages;
};

struct BookLayoutOptions {
    PageOptions page;
    ParagraphTypography text;
    std::size_t pageLimit;
    std::size_t lineLimit;
    BreakBefore chapterBreak = BreakBefore::None;
};

HRESULT LayoutPrintBook(IDWriteFactory& factory, IDWriteFontCollection* fonts, const PrintNode& book,
    const BookLayoutOptions& options, PrintBookPlan& result,
    const std::function<bool()>& cancelled = {});

}
