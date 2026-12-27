#include "../../src/export-pdf/PrintPagination.h"

#include <cassert>

namespace {
using namespace FbePrint;

MeasuredBlock Block(std::initializer_list<double> lines, BreakBefore before = BreakBefore::None,
    bool keepNext = false, bool keepTogether = false)
{
    return {lines, 0, before, keepNext, keepTogether};
}

}

int main()
{
    using namespace FbePrint;
    PageOptions options;
    options.format = PageFormat::Custom;
    options.custom = {100, 35.28}; // Barely over 100 points.
    options.margins.top = options.margins.bottom = 0;

    const auto widow = Paginate(options, {Block({40}), Block({20, 20, 20, 20})}, 3);
    assert(widow.status == PaginationStatus::Ok && widow.pages.size() == 2);
    assert(widow.pages[0].fragments[1].lineCount == 2);
    assert(widow.pages[1].fragments[0].firstLine == 2);
    assert(widow.pages[1].fragments[0].lineCount == 2);

    const auto heading = Paginate(options, {Block({70}), Block({15}, BreakBefore::None, true),
        Block({10, 10, 10})}, 3);
    assert(heading.status == PaginationStatus::Ok && heading.pages.size() == 2);
    assert(heading.pages[0].fragments.size() == 1);
    assert(heading.pages[1].fragments.size() == 2);
    assert(heading.pages[1].fragments[0].block == 1);
    assert(heading.pages[1].fragments[1].top == 15);

    const std::vector<MeasuredBlock> chapters{Block({60}), Block({20}, BreakBefore::Recto)};
    const auto duplex = Paginate(options, chapters, 3);
    assert(duplex.status == PaginationStatus::Ok && duplex.pages.size() == 3);
    assert(duplex.pages[1].blank && duplex.pages[1].fragments.empty());
    assert(duplex.pages[1].geometry.left == duplex.pages[0].geometry.right);
    assert(duplex.pages[2].geometry.left == duplex.pages[0].geometry.left);
    assert(duplex.pages[2].fragments[0].block == 1);

    const auto oversizedRow = Paginate(options, {Block({55, 55}, BreakBefore::None, false, true)}, 4);
    assert(oversizedRow.status == PaginationStatus::ContentDoesNotFit && oversizedRow.pages.empty());
    auto table = Block({20, 45, 50, 25});
    table.flow = BlockFlow::RowsWithHeader;
    const auto repeatedHeader = Paginate(options, {Block({75}), table}, 4);
    assert(repeatedHeader.status == PaginationStatus::Ok && repeatedHeader.pages.size() == 3);
    assert(repeatedHeader.pages[0].fragments.size() == 1);
    assert(repeatedHeader.pages[1].fragments.back().lineCount == 2);
    const auto& continuation = repeatedHeader.pages[2].fragments;
    assert(continuation.size() == 2);
    assert(continuation[0].firstLine == 0 && continuation[0].lineCount == 1 && continuation[0].top == 0);
    assert(continuation[1].firstLine == 2 && continuation[1].lineCount == 2 && continuation[1].top == 20);
    table.lines.back() = 90;
    const auto tooTallForHeader = Paginate(options, {table}, 4);
    assert(tooTallForHeader.status == PaginationStatus::ContentDoesNotFit && tooTallForHeader.pages.empty());
    const auto limit = Paginate(options, chapters, 2);
    assert(limit.status == PaginationStatus::PageLimit && limit.pages.empty());
    const auto invalid = Paginate(options, {Block({0})}, 2);
    assert(invalid.status == PaginationStatus::InvalidBlock && invalid.pages.empty());

    MeasuredBlock longParagraph;
    longParagraph.lines.assign(301, 10.0);
    const auto longBook = Paginate(options, {longParagraph}, 40);
    assert(longBook.status == PaginationStatus::Ok && longBook.pages.size() == 31);
    std::size_t nextLine = 0;
    for (const auto& page : longBook.pages) {
        assert(!page.blank && page.fragments.size() == 1);
        const auto& text = page.fragments.front();
        assert(text.block == 0 && text.firstLine == nextLine && text.lineCount >= 2);
        assert(text.top + text.height <= page.geometry.paper.height - page.geometry.bottom);
        nextLine += text.lineCount;
    }
    assert(nextLine == longParagraph.lines.size());
}
