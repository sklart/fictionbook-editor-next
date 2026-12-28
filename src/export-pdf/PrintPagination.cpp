#include "PrintPagination.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <utility>
#include <deque>

namespace FbePrint {
namespace {

bool ValidBlock(const MeasuredBlock& block)
{
    return !block.lines.empty() && std::isfinite(block.spaceBefore) && block.spaceBefore >= 0 &&
        (block.footnoteStarts.empty() || block.footnoteStarts.size() == block.lines.size()) &&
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

constexpr double FootnoteRuleSpace = 8;
constexpr double FootnoteGap = 4;

struct NoteDemand {
    double height = 0;
    std::size_t count = 0;
};

class FootnoteBand {
public:
    FootnoteBand(const std::vector<FootnoteLayout>& notes, double height)
        : notes_(notes), fullHeight_(height), limit_(height * 0.45)
    {
        openings_.reserve(notes.size());
        for (const auto& note : notes) {
            double opening = FootnoteGap;
            for (std::size_t i = 0; i < note.openingLines; ++i)
                opening += note.lines[i].gap + note.lines[i].height;
            openings_.push_back(opening);
        }
    }

    void AddDemand(const MeasuredBlock& block, std::size_t first, std::size_t count, NoteDemand& demand) const
    {
        if (block.footnoteStarts.empty())
            return;
        for (std::size_t i = first; i < first + count; ++i) {
            for (const auto note : block.footnoteStarts[i]) {
                demand.height += openings_[note];
                ++demand.count;
            }
        }
    }

    double Reserved(const NoteDemand& extra = {}) const
    {
        return filled_ + demand_.height + extra.height +
            (filled_ == 0 && (demand_.count || extra.count) ? FootnoteRuleSpace : 0);
    }

    bool Fits(double bodyHeight, const NoteDemand& extra = {}) const
    {
        const auto reserved = Reserved(extra);
        return reserved <= limit_ && bodyHeight + reserved <= fullHeight_;
    }

    void Accept(const MeasuredBlock& block, std::size_t first, std::size_t count)
    {
        AddDemand(block, first, count, demand_);
        if (!block.footnoteStarts.empty()) {
            for (std::size_t i = first; i < first + count; ++i)
                starts_.insert(starts_.end(), block.footnoteStarts[i].begin(), block.footnoteStarts[i].end());
        }
    }

    bool Begin()
    {
        filled_ = 0;
        pieces_.clear();
        // Consume queued continuation lines first. A continuation always
        // contains at least one source line in addition to its label.
        while (!pending_.empty()) {
            auto& cursor = pending_.front();
            const auto& note = notes_[cursor.note];
            const auto& line = note.lines[cursor.line];
            const double gap = filled_ == 0 ? FootnoteRuleSpace : FootnoteGap;
            const double minimum = gap + note.continuation.height + line.gap + line.height;
            if (filled_ + minimum > limit_)
                return filled_ != 0;
            filled_ += gap;
            Append(note.continuation);
            Fill(cursor, limit_);
            if (cursor.line < note.lines.size())
                break;
            pending_.pop_front();
        }
        return true;
    }

    void Close(PlannedPage& page, double used)
    {
        // Source lines reserve just the opening of each new note. Once the
        // body is fixed, spend the remaining allowance on note tails.
        double remaining = demand_.height;
        for (const auto note : starts_) {
            remaining -= openings_[note];
            filled_ += filled_ == 0 ? FootnoteRuleSpace + FootnoteGap : FootnoteGap;
            Cursor cursor{note, 0};
            Fill(cursor, (std::min)(limit_, fullHeight_ - used) - remaining, notes_[note].openingLines);
            if (cursor.line < notes_[note].lines.size())
                pending_.push_back(cursor);
        }
        if (!pieces_.empty()) {
            const double top = page.geometry.paper.height - page.geometry.bottom - filled_;
            page.footnoteRule = top + FootnoteRuleSpace / 2;
            for (auto piece : pieces_) {
                piece.top += top;
                page.fragments.push_back(piece);
            }
        }
        demand_ = {};
        starts_.clear();
    }

    bool HasContinuation() const { return filled_ != 0; }
    bool Pending() const { return !pending_.empty(); }

private:
    struct Cursor { std::size_t note, line; };

    void Append(const FootnoteLine& line)
    {
        filled_ += line.gap;
        pieces_.push_back({line.block, line.line, 1, filled_, line.height});
        filled_ += line.height;
    }

    void Fill(Cursor& cursor, double cap, std::size_t required = 0)
    {
        const auto& lines = notes_[cursor.note].lines;
        while (cursor.line < lines.size()) {
            const auto& line = lines[cursor.line];
            if (cursor.line >= required && filled_ + line.gap + line.height > cap)
                break;
            ++cursor.line;
            Append(line);
        }
    }

    const std::vector<FootnoteLayout>& notes_;
    double fullHeight_, limit_;
    std::vector<double> openings_;
    double filled_ = 0;
    NoteDemand demand_;
    std::vector<BlockFragment> pieces_;
    std::vector<std::size_t> starts_;
    std::deque<Cursor> pending_;
};

double RequiredOpening(const std::vector<MeasuredBlock>& blocks, std::size_t index,
    const FootnoteBand& band, NoteDemand& notes)
{
    double height = 0;
    while (index + 1 < blocks.size() && blocks[index].keepWithNext &&
        blocks[index + 1].breakBefore == BreakBefore::None) {
        height += Height(blocks[index], 0, blocks[index].lines.size()) + blocks[index + 1].spaceBefore;
        band.AddDemand(blocks[index], 0, blocks[index].lines.size(), notes);
        ++index;
    }
    const auto& current = blocks[index];
    const auto openingLines = current.flow == BlockFlow::Rows ? std::size_t{1} : std::size_t{2};
    const auto count = current.keepTogether ? current.lines.size() :
        (std::min)(openingLines, current.lines.size());
    band.AddDemand(current, 0, count, notes);
    return height + Height(current, 0, count);
}

}

PaginationResult Paginate(const PageOptions& options, const std::vector<MeasuredBlock>& blocks,
    std::size_t pageLimit, const std::vector<FootnoteLayout>& footnotes)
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

    for (const auto& note : footnotes) {
        const auto validLine = [](const FootnoteLine& line) {
            return std::isfinite(line.height) && line.height > 0 && std::isfinite(line.gap) && line.gap >= 0;
        };
        if (!note.openingLines || note.openingLines > note.lines.size() ||
            !validLine(note.continuation) || !std::all_of(note.lines.begin(), note.lines.end(), validLine))
            return {Status::InvalidBlock, {}};
    }
    std::vector<bool> referenced(footnotes.size(), false);
    for (const auto& block : blocks) {
        for (const auto& line : block.footnoteStarts) {
            for (const auto note : line) {
                if (note >= footnotes.size() || referenced[note])
                    return {Status::InvalidBlock, {}};
                referenced[note] = true;
            }
        }
    }
    if (std::find(referenced.begin(), referenced.end(), false) != referenced.end())
        return {Status::InvalidBlock, {}};

    std::vector<PlannedPage> pages{{*firstPage, false, {}}};
    const double fullHeight = firstPage->ContentHeight();
    FootnoteBand band(footnotes, fullHeight);
    Status failure = Status::PageLimit;
    const auto addPage = [&]() {
        if (pages.size() == pageLimit)
            return false;
        pages.push_back({pages.size() % 2 == 0 ? *firstPage : *secondPage, false, {}});
        return true;
    };
    double used = 0;
    const auto nextPage = [&]() {
        band.Close(pages.back(), used);
        used = 0;
        if (!addPage())
            return false;
        if (band.Begin())
            return true;
        failure = Status::FootnoteDoesNotFit;
        return false;
    };

    for (std::size_t i = 0; i < blocks.size(); ++i) {
        const auto& block = blocks[i];
        if (block.breakBefore != BreakBefore::None && used > 0 && !nextPage())
            return {failure, {}};
        if (block.breakBefore == BreakBefore::Recto && pages.size() % 2 == 0) {
            pages.back().blank = !band.HasContinuation();
            if (!nextPage())
                return {failure, {}};
        }

        const bool startsGroup = i == 0 || !blocks[i - 1].keepWithNext ||
            block.breakBefore != BreakBefore::None;
        if (startsGroup && block.keepWithNext && i + 1 < blocks.size() &&
            blocks[i + 1].breakBefore == BreakBefore::None) {
            NoteDemand notes;
            const double required = RequiredOpening(blocks, i, band, notes);
            if (required > fullHeight)
                return {Status::ContentDoesNotFit, {}};
            while (!band.Fits(used + required + (used > 0 ? block.spaceBefore : 0), notes)) {
                if (used == 0 && !band.HasContinuation())
                    return {Status::FootnoteDoesNotFit, {}};
                if (!nextPage())
                    return {failure, {}};
                if (block.breakBefore == BreakBefore::Recto && pages.size() % 2 == 0) {
                    pages.back().blank = !band.HasContinuation();
                    if (!nextPage())
                        return {failure, {}};
                }
            }
        }

        std::size_t firstLine = 0;
        while (firstLine < block.lines.size()) {
            const double gap = firstLine == 0 && used > 0 ? block.spaceBefore : 0;
            const std::size_t remaining = block.lines.size() - firstLine;
            const double repeatedHeader = firstLine > 0 && block.flow == BlockFlow::RowsWithHeader ?
                block.lines.front() : 0;
            auto count = FitLines(block, firstLine, fullHeight - used - gap - repeatedHeader - band.Reserved());
            if (!block.footnoteStarts.empty()) {
                NoteDemand notes;
                double height = used + gap + repeatedHeader;
                for (std::size_t offset = 0; offset < count; ++offset) {
                    height += block.lines[firstLine + offset];
                    band.AddDemand(block, firstLine + offset, 1, notes);
                    if (!band.Fits(height, notes)) {
                        count = block.keepTogether ? 0 : offset;
                        break;
                    }
                }
            }
            if (!firstLine && count == 1 && block.flow == BlockFlow::RowsWithHeader)
                count = 0;
            if (count < remaining && !block.keepWithNext && block.flow == BlockFlow::Paragraph) {
                if (count == 1 && used > 0 && FitLines(block, firstLine, fullHeight) >= 2)
                    count = 0;
                if (remaining - count == 1 && count >= 3)
                    --count;
            }
            if (count == 0) {
                if (used == 0 && !band.HasContinuation())
                    return {block.footnoteStarts.empty() ? Status::ContentDoesNotFit : Status::FootnoteDoesNotFit, {}};
            } else {
                const double height = Height(block, firstLine, count);
                auto& page = pages.back();
                const double top = page.geometry.top + used + gap;
                if (repeatedHeader > 0)
                    page.fragments.push_back({i, 0, 1, top, repeatedHeader});
                page.fragments.push_back({i, firstLine, count, top + repeatedHeader, height});
                band.Accept(block, firstLine, count);
                used += gap + repeatedHeader + height;
                firstLine += count;
                if (firstLine == block.lines.size())
                    break;
            }
            if (!nextPage())
                return {failure, {}};
            if (!firstLine && block.breakBefore == BreakBefore::Recto && pages.size() % 2 == 0) {
                pages.back().blank = !band.HasContinuation();
                if (!nextPage())
                    return {failure, {}};
            }
        }
    }
    band.Close(pages.back(), used);
    while (band.Pending()) {
        if (!addPage())
            return {Status::PageLimit, {}};
        if (!band.Begin())
            return {Status::FootnoteDoesNotFit, {}};
        band.Close(pages.back(), 0);
    }
    return {Status::Ok, std::move(pages)};
}

}
