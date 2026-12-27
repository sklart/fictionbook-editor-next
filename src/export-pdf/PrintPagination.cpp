#include "PrintPagination.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <utility>

namespace FbePrint {
namespace {

bool ValidBlock(const MeasuredBlock& block)
{
    return !block.lines.empty() && std::isfinite(block.spaceBefore) && block.spaceBefore >= 0 &&
        (block.flow != BlockFlow::RowsWithHeader || block.lines.size() >= 2) &&
        std::all_of(block.lines.begin(), block.lines.end(), [](double height) {
            return std::isfinite(height) && height > 0;
        });
}

double Height(const MeasuredBlock& block, std::size_t first, std::size_t count)
{
    const auto* start = block.lines.data() + first;
    return std::accumulate(start, start + count, 0.0);
}

double RequiredOpening(const std::vector<MeasuredBlock>& blocks, std::size_t index)
{
    double height = 0;
    while (index + 1 < blocks.size() && blocks[index].keepWithNext &&
        blocks[index + 1].breakBefore == BreakBefore::None) {
        height += Height(blocks[index], 0, blocks[index].lines.size()) + blocks[index + 1].spaceBefore;
        ++index;
    }
    const auto& current = blocks[index];
    const auto openingLines = current.flow == BlockFlow::Rows ? std::size_t{1} : std::size_t{2};
    const auto count = current.keepTogether ? current.lines.size() :
        (std::min)(openingLines, current.lines.size());
    return height + Height(current, 0, count);
}

std::size_t FitLines(const MeasuredBlock& block, std::size_t first, double space)
{
    std::size_t end = first;
    while (end < block.lines.size() && block.lines[end] <= space) {
        space -= block.lines[end];
        ++end;
    }
    if (block.keepTogether && end != block.lines.size())
        return 0;
    return end - first;
}

}

PaginationResult Paginate(const PageOptions& options, const std::vector<MeasuredBlock>& blocks,
    std::size_t pageLimit)
{
    using Status = PaginationStatus;
    if (!std::all_of(blocks.begin(), blocks.end(), ValidBlock))
        return {Status::InvalidBlock, {}};
    const auto firstPage = MakePageGeometry(options, 1);
    const auto secondPage = MakePageGeometry(options, 2);
    if (!firstPage || !secondPage)
        return {Status::InvalidGeometry, {}};
    if (blocks.empty())
        return {Status::Ok, {}};
    if (!pageLimit)
        return {Status::PageLimit, {}};

    std::vector<PlannedPage> pages{{*firstPage, false, {}}};
    const auto addPage = [&]() {
        if (pages.size() == pageLimit)
            return false;
        pages.push_back({pages.size() % 2 == 0 ? *firstPage : *secondPage, false, {}});
        return true;
    };
    double used = 0;
    const auto nextPage = [&]() {
        used = 0;
        return addPage();
    };
    const double fullHeight = firstPage->ContentHeight();

    for (std::size_t i = 0; i < blocks.size(); ++i) {
        const auto& block = blocks[i];
        if (block.breakBefore != BreakBefore::None && used > 0 && !nextPage())
            return {Status::PageLimit, {}};
        if (block.breakBefore == BreakBefore::Recto && pages.size() % 2 == 0) {
            pages.back().blank = true;
            if (!nextPage())
                return {Status::PageLimit, {}};
        }

        const bool startsGroup = i == 0 || !blocks[i - 1].keepWithNext ||
            block.breakBefore != BreakBefore::None;
        if (startsGroup && block.keepWithNext && i + 1 < blocks.size() &&
            blocks[i + 1].breakBefore == BreakBefore::None) {
            const double required = RequiredOpening(blocks, i);
            if (required > fullHeight)
                return {Status::ContentDoesNotFit, {}};
            if (used > 0 && required + block.spaceBefore > fullHeight - used && !nextPage())
                return {Status::PageLimit, {}};
        }

        std::size_t firstLine = 0;
        while (firstLine < block.lines.size()) {
            const double gap = firstLine == 0 && used > 0 ? block.spaceBefore : 0;
            const std::size_t remaining = block.lines.size() - firstLine;
            const double repeatedHeader = firstLine > 0 && block.flow == BlockFlow::RowsWithHeader ?
                block.lines.front() : 0;
            auto count = FitLines(block, firstLine, fullHeight - used - gap - repeatedHeader);
            if (!firstLine && count == 1 && block.flow == BlockFlow::RowsWithHeader)
                count = 0;
            if (count < remaining && !block.keepWithNext && block.flow == BlockFlow::Paragraph) {
                if (count == 1 && used > 0 && FitLines(block, firstLine, fullHeight) >= 2)
                    count = 0;
                if (remaining - count == 1 && count >= 3)
                    --count;
            }
            if (count == 0) {
                if (used == 0)
                    return {Status::ContentDoesNotFit, {}};
            } else {
                const double height = Height(block, firstLine, count);
                auto& page = pages.back();
                const double top = page.geometry.top + used + gap;
                if (repeatedHeader > 0)
                    page.fragments.push_back({i, 0, 1, top, repeatedHeader});
                page.fragments.push_back({i, firstLine, count, top + repeatedHeader, height});
                used += gap + repeatedHeader + height;
                firstLine += count;
                if (firstLine == block.lines.size())
                    break;
            }
            if (!nextPage())
                return {Status::PageLimit, {}};
        }
    }
    return {Status::Ok, std::move(pages)};
}

}
