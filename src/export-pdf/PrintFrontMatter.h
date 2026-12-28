#pragma once

#include "PrintBookLayout.h"

namespace FbePrint {

std::wstring_view PrintAnnotationTitle(std::wstring_view language);
HRESULT AddPrintFrontMatter(IDWriteFactory& factory, IDWriteFontCollection* fonts, const BookLayoutOptions& options,
    const PageGeometry& geometry, const PrintBookMetadata& metadata, bool hasAnnotation,
    std::size_t coverBlocks, std::size_t& unnumberedPages, std::size_t& linesLeft,
    std::vector<PrintContentBlock>& blocks, const std::function<bool()>& cancelled);

HRESULT FinishPrintNavigation(IDWriteFactory& factory, IDWriteFontCollection* fonts, const BookLayoutOptions& options,
    std::size_t unnumberedPages, PrintBookPlan& plan, const std::function<bool()>& cancelled);

}
