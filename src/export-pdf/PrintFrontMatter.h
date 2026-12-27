#pragma once

#include "PrintBookLayout.h"

namespace FbePrint {

HRESULT AddPrintFrontMatter(IDWriteFactory& factory, IDWriteFontCollection* fonts, const BookLayoutOptions& options,
    const PageGeometry& geometry, std::wstring_view title, std::wstring_view author, std::wstring_view language,
    std::size_t coverBlocks, std::size_t& unnumberedPages, std::size_t& linesLeft,
    std::vector<PrintContentBlock>& blocks, const std::function<bool()>& cancelled);

HRESULT FinishPrintNavigation(IDWriteFactory& factory, IDWriteFontCollection* fonts, const BookLayoutOptions& options,
    std::size_t unnumberedPages, PrintBookPlan& plan, const std::function<bool()>& cancelled);

}
