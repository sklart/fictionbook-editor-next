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
    // Indexed by body line or row group. Each note starts at its first
    // reference, even if subsequent markers also link to that note.
    std::vector<std::vector<std::size_t>> footnoteStarts;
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
    std::optional<double> footnoteRule;
};

struct FootnoteLine {
    std::size_t block, line;
    double height, gap;
};

struct FootnoteLayout {
    std::vector<FootnoteLine> lines;
    std::size_t openingLines;
    FootnoteLine continuation;
};

enum class PaginationStatus { Ok, InvalidGeometry, InvalidBlock, ContentDoesNotFit, FootnoteDoesNotFit, PageLimit };

struct PaginationResult {
    PaginationStatus status;
    std::vector<PlannedPage> pages;
};

// Fonts, line breaking and measured footnotes are inputs to this stage. All
// coordinates refer to physical pages, starting at one. Empty results on error
// prevent preview and export from publishing a truncated book.
PaginationResult Paginate(const PageOptions& options, const std::vector<MeasuredBlock>& blocks,
    std::size_t pageLimit, const std::vector<FootnoteLayout>& footnotes = {});

}
