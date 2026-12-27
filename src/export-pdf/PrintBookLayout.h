#pragma once

#include "PrintDocument.h"
#include "PrintGlyphRuns.h"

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

struct PrintContentBlock {
    std::wstring heading;
    std::size_t headingLevel = 0;
    MeasuredBlock box;
    std::vector<MeasuredLine> lines;
    PrintGlyphLines glyphs;
    std::vector<std::vector<PrintTableCell>> tableRows;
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
