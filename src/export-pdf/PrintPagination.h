#pragma once

#include "PrintPageGeometry.h"

#include <vector>

namespace FbePrint {

enum class BreakBefore { None, NewPage, Recto };
enum class BlockFlow { Paragraph, Rows, RowsWithHeader };

struct MeasuredBlock {
    // Consecutive line-box heights or indivisible rows, in PDF points.
    std::vector<double> lines;
    double spaceBefore = 0;
    BreakBefore breakBefore = BreakBefore::None;
    bool keepWithNext = false;
    bool keepTogether = false;
    BlockFlow flow = BlockFlow::Paragraph;
};

struct BlockFragment {
    std::size_t block;
    std::size_t firstLine;
    std::size_t lineCount;
    double top;
    double height;
};

struct PlannedPage {
    PageGeometry geometry;
    bool blank = false;
    std::vector<BlockFragment> fragments;
};

enum class PaginationStatus { Ok, InvalidGeometry, InvalidBlock, ContentDoesNotFit, PageLimit };

struct PaginationResult {
    PaginationStatus status;
    std::vector<PlannedPage> pages;
};

// Fonts, line breaking and note reservations are inputs to this stage. All
// coordinates refer to physical pages, starting at one. Empty results on error
// prevent preview and export from publishing a truncated book.
PaginationResult Paginate(const PageOptions& options, const std::vector<MeasuredBlock>& blocks,
    std::size_t pageLimit);

}
