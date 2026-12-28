#include "PrintBookLayout.h"
#include "PrintFrontMatter.h"

#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <new>
#include <numeric>
#include <set>
#include <tuple>
#include <utility>

namespace FbePrint {
namespace {

using Kind = PrintNodeKind;

const PrintNode* FindChild(const PrintNode& parent, std::wstring_view name)
{
    const auto it = std::find_if(parent.children.begin(), parent.children.end(),
        [&](const PrintNode& node) { return node.name == name; });
    return it == parent.children.end() ? nullptr : &*it;
}

void AppendMetadataText(const PrintNode& node, std::wstring& text, bool& separator)
{
    if (node.kind == Kind::Image || node.kind == Kind::Binary || node.kind == Kind::Stylesheet)
        return;
    if (node.kind == Kind::Text) {
        for (const auto ch : node.text) {
            if (ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n') {
                separator = true;
                continue;
            }
            if (separator && !text.empty())
                text += L' ';
            text += ch;
            separator = false;
        }
        return;
    }
    const bool block = node.kind == Kind::Paragraph || node.kind == Kind::Verse ||
        node.kind == Kind::Subtitle || node.kind == Kind::TextAuthor || node.kind == Kind::BlankLine ||
        node.kind == Kind::Cell || node.kind == Kind::HeaderCell;
    separator = separator || block;
    for (const auto& child : node.children)
        AppendMetadataText(child, text, separator);
    separator = separator || block;
}

std::wstring MetadataText(const PrintNode& parent, std::wstring_view name)
{
    std::wstring text;
    bool separator = false;
    if (const auto* node = FindChild(parent, name))
        AppendMetadataText(*node, text, separator);
    return text;
}

void AppendMetadataValue(std::wstring& destination, std::wstring_view value, std::wstring_view separator)
{
    if (!value.empty()) {
        if (!destination.empty())
            destination.append(separator);
        destination.append(value);
    }
}

std::wstring_view Attribute(const PrintNode& node, std::wstring_view name, std::wstring_view nameSpace = {})
{
    const auto it = std::find_if(node.attributes.begin(), node.attributes.end(), [&](const PrintAttribute& attr) {
        return attr.nameSpace == nameSpace && attr.name == name;
    });
    return it == node.attributes.end() ? std::wstring_view{} : std::wstring_view{it->value};
}

bool ParseSpan(std::wstring_view text, std::size_t limit, std::size_t& span)
{
    span = 1;
    if (text.empty())
        return true;
    const auto first = text.find_first_not_of(L" \t\r\n");
    if (first == text.npos)
        return false;
    text = text.substr(first, text.find_last_not_of(L" \t\r\n") - first + 1);
    if (text.front() == L'+')
        text.remove_prefix(1);
    std::size_t value = 0;
    for (const wchar_t ch : text) {
        if (ch < L'0' || ch > L'9' || value > limit / 10)
            return false;
        value = value * 10 + static_cast<std::size_t>(ch - L'0');
    }
    if (!value || value > limit)
        return false;
    span = value;
    return true;
}

struct TableSlot {
    const PrintNode* node;
    std::size_t row, rowEnd, column, columnEnd;
};

struct TableGrid {
    std::vector<TableSlot> cells;
    std::size_t columns = 0;
    std::size_t headerRows = 0;
};

HRESULT ReadGrid(const PrintNode& table, TableGrid& grid, const std::function<bool()>& cancelled)
{
    const auto invalidTable = HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    std::array<std::size_t, 128> occupiedUntil{};
    const auto rows = table.children.size();
    for (std::size_t row = 0; row < rows; ++row) {
        if (cancelled && cancelled())
            return HRESULT_FROM_WIN32(ERROR_CANCELLED);
        const auto& source = table.children[row];
        if (source.kind != Kind::Row || source.children.empty())
            return invalidTable;
        bool header = row == grid.headerRows;
        std::size_t column = 0;
        for (const auto& cell : source.children) {
            if (cell.kind != Kind::Cell && cell.kind != Kind::HeaderCell)
                return invalidTable;
            header = header && cell.kind == Kind::HeaderCell;
            while (column < occupiedUntil.size() && occupiedUntil[column] > row)
                ++column;
            std::size_t across = 0, down = 0;
            if (column == occupiedUntil.size() ||
                !ParseSpan(Attribute(cell, L"colspan"), occupiedUntil.size() - column, across) ||
                !ParseSpan(Attribute(cell, L"rowspan"), rows - row, down))
                return invalidTable;
            const auto end = column + across;
            for (std::size_t col = column; col < end; ++col) {
                if (occupiedUntil[col] > row)
                    return invalidTable;
                occupiedUntil[col] = row + down;
            }
            grid.cells.push_back({&cell, row, row + down, column, end});
            column = end;
        }
        grid.columns = (std::max)(grid.columns, column);
        if (header)
            ++grid.headerRows;
    }
    return rows ? S_OK : invalidTable;
}

struct InlineImageReference {
    UINT32 textPosition;
    const PrintNode* node;
};

HRESULT CollectText(const PrintNode& node, InlineStyle style,
    std::wstring& text, std::vector<InlineStyle>& styles, std::vector<TextLinkRange>* links = nullptr,
    const PrintNotes* notes = nullptr, std::vector<InlineImageReference>* images = nullptr)
{
    const auto addStyle = [&](std::size_t length) {
        if (style.bold || style.italic || style.strike || style.script != ScriptPosition::Normal || style.code) {
            style.firstUnit = static_cast<UINT32>(text.size());
            style.length = static_cast<UINT32>(length);
            styles.push_back(style);
        }
    };
    switch (node.kind) {
    case Kind::Text:
        if (node.text.empty())
            return S_OK;
        if (node.text.size() > (std::numeric_limits<UINT32>::max)() - text.size())
            return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
        addStyle(node.text.size());
        text += node.text;
        return S_OK;
    case Kind::Strong: style.bold = true; break;
    case Kind::Emphasis: style.italic = true; break;
    case Kind::Strike: style.strike = true; break;
    case Kind::Subscript: style.script = ScriptPosition::Subscript; break;
    case Kind::Superscript: style.script = ScriptPosition::Superscript; break;
    case Kind::Code: style.code = true; break;
    case Kind::Image:
        if (!images)
            return E_NOTIMPL;
        if (text.size() >= (std::numeric_limits<UINT32>::max)())
            return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
        images->push_back({static_cast<UINT32>(text.size()), &node});
        text += L'\uFFFC';
        return S_OK;
    case Kind::Style: case Kind::Paragraph: case Kind::Subtitle: case Kind::Verse:
    case Kind::TextAuthor: case Kind::Date: case Kind::Metadata: case Kind::HeaderCell: case Kind::Cell:
    case Kind::Link: break;
    default: return E_NOTIMPL;
    }

    const auto start = text.size();
    const auto firstStyle = styles.size();
    const bool link = node.kind == Kind::Link;
    for (const auto& child : node.children) {
        const auto hr = CollectText(child, style, text, styles, link ? nullptr : links, notes, images);
        if (FAILED(hr))
            return hr;
    }
    if (link && links) {
        auto href = Attribute(node, L"href", L"http://www.w3.org/1999/xlink");
        if (const auto* note = notes ? notes->Reference(node) : nullptr) {
            const auto marker = std::wstring_view(text).substr(start);
            if (marker.empty() || PrintNotes::IsNumericMarker(marker)) {
                text.resize(start);
                styles.resize(firstStyle);
            } else {
                text += L' ';
            }
            if (note->label.size() > (std::numeric_limits<UINT32>::max)() - text.size())
                return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
            addStyle(note->label.size());
            text += note->label;
            href = note->forwardHref;
        }
        if (text.size() > start)
            links->push_back({static_cast<UINT32>(start), static_cast<UINT32>(text.size() - start), href});
    }
    return S_OK;
}

class Composer {
public:
    Composer(IDWriteFactory& factory, IDWriteFontCollection* fonts, const BookLayoutOptions& options,
        const PageGeometry& geometry, const std::function<bool()>& cancelled)
        : factory_(factory), fonts_(fonts), options_(options), width_(geometry.ContentWidth()),
          height_(geometry.ContentHeight()),
          linesLeft_(options.lineLimit), cancelled_(cancelled)
    {
    }

    HRESULT Visit(const PrintNode& node, std::size_t sectionLevel = 0)
    {
        if (cancelled_ && cancelled_())
            return HRESULT_FROM_WIN32(ERROR_CANCELLED);
        if (notes_.IsMoved(node))
            return S_OK;
        const auto before = blocks.size();
        const auto hr = VisitContent(node, sectionLevel);
        if (SUCCEEDED(hr) && blocks.size() > before)
            AddAnchor(node, blocks[before]);
        return hr;
    }

    PrintBookMetadata metadata;
    std::vector<PrintContentBlock> blocks;
    std::vector<std::wstring> lowResolutionImages;

    HRESULT ResolveLinks(const std::vector<PlannedPage>& pages, std::vector<PrintLinkTarget>& targets,
        std::size_t& invalid);

    HRESULT AddFrontMatter(const PageGeometry& geometry, std::size_t& unnumberedPages)
    {
        return AddPrintFrontMatter(factory_, fonts_, options_, geometry, metadata, hasAnnotation_,
            coverBlocks_, unnumberedPages, linesLeft_, blocks, cancelled_);
    }

    HRESULT AddFootnotes(std::size_t bodyBlocks, std::vector<FootnoteLayout>& layout);

private:
    static void AddAnchor(const PrintNode& node, PrintContentBlock& block, std::size_t line = 0,
        double x = 0, double y = 0)
    {
        const auto id = Attribute(node, L"id");
        if (!id.empty())
            block.anchors.push_back({std::wstring(id), line, x, y});
    }

    HRESULT CaptureLinks(const MeasuredParagraph& paragraph, const std::vector<TextLinkRange>& linkRanges,
        PrintLinkLines& positions)
    {
        std::vector<PrintLinkRange> ranges;
        ranges.reserve(linkRanges.size());
        for (const auto& range : linkRanges) {
            const auto target = addressIndices_.try_emplace(range.href, addresses_.size());
            if (target.second)
                addresses_.push_back(range.href);
            ranges.push_back({range.firstUnit, range.length, target.first->second});
        }
        return MeasurePrintLinks(paragraph, ranges, positions);
    }

    HRESULT VisitContent(const PrintNode& node, std::size_t sectionLevel)
    {
        switch (node.kind) {
        case Kind::Description: return ReadMetadata(node);
        case Kind::Binary: case Kind::Stylesheet: return S_OK;
        case Kind::Section: {
            auto first = blocks.size();
            const auto level = sectionLevel + 1;
            const auto hr = Children(node, level);
            if (SUCCEEDED(hr) && first < blocks.size() && sectionBreaks_ && !footnoteText_ &&
                level == options_.chapterBreakLevel && options_.chapterBreak != BreakBefore::None) {
                // A parent section can contain a title followed immediately by its first child section.
                // Start that title on the same page as the child instead of leaving it behind.
                while (first && !blocks[first - 1].frontMatter && blocks[first - 1].box.keepWithNext &&
                    blocks[first].box.breakBefore == BreakBefore::None)
                    --first;
                auto& pageBreak = blocks[first].box.breakBefore;
                if (pageBreak != BreakBefore::Recto)
                    pageBreak = options_.chapterBreak;
            }
            return hr;
        }
        case Kind::Title: return AddTitle(node, sectionLevel);
        case Kind::Subtitle: case Kind::Paragraph: case Kind::Verse: case Kind::TextAuthor: case Kind::Date:
            return AddParagraph(node);
        case Kind::BlankLine: return AddBlankLine();
        case Kind::Table: return AddTable(node);
        case Kind::Image: return AddImage(node, false);
        case Kind::Book: return VisitBook(node);
        case Kind::Poem: case Kind::Stanza: case Kind::Cite: case Kind::Epigraph:
            return AddLiteraryBlock(node, sectionLevel);
        case Kind::Body: case Kind::Annotation: return Children(node, sectionLevel);
        default: return E_NOTIMPL;
        }
    }

    HRESULT VisitBook(const PrintNode& book)
    {
        for (const auto& node : book.children) {
            if (node.kind != Kind::Binary)
                continue;
            const auto id = Attribute(node, L"id");
            if (id.empty())
                continue;
            const auto found = binaries_.emplace(id, &node);
            if (!found.second)
                found.first->second = nullptr;
        }
        if (options_.notes == PrintNotesMode::SourceOrder)
            return Children(book, 0);
        const bool atEnd = options_.notes == PrintNotesMode::Endnotes;
        auto hr = notes_.Prepare(book, atEnd, cancelled_);
        if (FAILED(hr))
            return hr;
        if (notes_.Ordered().empty())
            return Children(book, 0);
        const PrintNode* originalTitle = nullptr;
        for (const auto& node : book.children) {
            if (PrintNotes::IsNotesBody(node)) {
                if (atEnd && !originalTitle)
                    originalTitle = FindChild(node, L"title");
            } else if (!PrintNotes::IsCommentsBody(node)) {
                hr = Visit(node);
                if (FAILED(hr))
                    return hr;
            }
        }
        sectionBreaks_ = false;
        if (atEnd) {
            hr = AddEndnotes(originalTitle);
            if (FAILED(hr))
                return hr;
        }
        for (const auto& node : book.children) {
            if (!PrintNotes::IsNotesBody(node) && !PrintNotes::IsCommentsBody(node))
                continue;
            if (!atEnd && PrintNotes::IsNotesBody(node) &&
                std::all_of(node.children.begin(), node.children.end(), [&](const PrintNode& child) {
                    return child.kind == Kind::Title || notes_.IsMoved(child);
                }))
                continue;
            for (const auto& child : node.children) {
                if (&child != originalTitle) {
                    hr = Visit(child, 1);
                    if (FAILED(hr))
                        return hr;
                }
            }
        }
        return S_OK;
    }

    HRESULT AddEndnotes(const PrintNode* originalTitle)
    {
        PrintNode generated{Kind::Title, L"title", {}, {}, {
            {Kind::Paragraph, L"p", {}, {}, {{Kind::Text, {}, std::wstring(PrintNotes::Heading(metadata.language)), {}, {}}}},
        }};
        nextBreak_ = BreakBefore::NewPage;
        auto hr = AddTitle(originalTitle ? *originalTitle : generated, 1);
        if (FAILED(hr))
            return hr;
        for (const auto& note : notes_.Ordered()) {
            hr = AddNote(note);
            if (FAILED(hr))
                return hr;
        }
        return S_OK;
    }

    HRESULT AddNote(const PrintEndnote& note)
    {
        if (cancelled_ && cancelled_())
            return HRESULT_FROM_WIN32(ERROR_CANCELLED);
        const PrintNode marker{Kind::Paragraph, L"p", {}, {}, {
            {Kind::Strong, L"strong", {}, {}, {{Kind::Text, {}, note.label, {}, {}}}},
        }};
        const auto before = blocks.size();
        auto hr = AddParagraph(marker, false, nullptr, note.backwardHref);
        if (FAILED(hr))
            return hr;
        AddAnchor(*note.section, blocks.back());
        blocks.back().anchors.push_back({note.forwardHref.substr(1), 0, 0, 0});
        for (const auto& child : note.section->children) {
            if (child.kind == Kind::Title && child.children.size() == 1) {
                std::wstring oldNumber;
                std::vector<InlineStyle> unused;
                if (SUCCEEDED(CollectText(child.children.front(), {}, oldNumber, unused)) &&
                    PrintNotes::IsNumericMarker(oldNumber)) {
                    AddAnchor(child, blocks[before]);
                    AddAnchor(child.children.front(), blocks[before]);
                    continue;
                }
            }
            hr = Visit(child, 2);
            if (FAILED(hr))
                return hr;
        }
        blocks[before].box.keepWithNext = blocks.size() > before + 1;
        return S_OK;
    }

    HRESULT ReadMetadata(const PrintNode& description)
    {
        const auto* info = FindChild(description, L"title-info");
        if (!info)
            return S_OK;
        metadata.title = MetadataText(*info, L"book-title");
        metadata.subject = MetadataText(*info, L"annotation");
        metadata.keywords = MetadataText(*info, L"keywords");
        metadata.language = MetadataText(*info, L"lang");
        for (const auto& entry : info->children) {
            if (entry.name != L"author")
                continue;
            if (cancelled_ && cancelled_())
                return HRESULT_FROM_WIN32(ERROR_CANCELLED);
            std::wstring name;
            for (const auto* field : {L"first-name", L"middle-name", L"last-name"})
                AppendMetadataValue(name, MetadataText(entry, field), L" ");
            if (name.empty())
                name = MetadataText(entry, L"nickname");
            AppendMetadataValue(metadata.author, name, L", ");
        }
        const auto* publication = FindChild(description, L"publish-info");
        if (options_.navigation.includeTitlePage && options_.navigation.includeSeries) {
            std::set<std::wstring> seen;
            const auto collectSeries = [&](const PrintNode& parent) -> HRESULT {
                std::vector<const PrintNode*> pending{&parent};
                while (!pending.empty()) {
                    if (cancelled_ && cancelled_())
                        return HRESULT_FROM_WIN32(ERROR_CANCELLED);
                    const auto* entry = pending.back();
                    pending.pop_back();
                    for (auto child = entry->children.rbegin(); child != entry->children.rend(); ++child)
                        if (child->name == L"sequence")
                            pending.push_back(&*child);
                    if (entry == &parent)
                        continue;
                    std::wstring label(Attribute(*entry, L"name"));
                    const auto number = Attribute(*entry, L"number");
                    if (!label.empty() && !number.empty()) {
                        label += L" (";
                        label.append(number);
                        label += L')';
                    }
                    if (!label.empty() && seen.insert(label).second)
                        metadata.series.push_back(std::move(label));
                }
                return S_OK;
            };
            auto hr = collectSeries(*info);
            if (SUCCEEDED(hr) && publication)
                hr = collectSeries(*publication);
            if (FAILED(hr))
                return hr;
        }
        if (publication && options_.navigation.includeTitlePage && options_.navigation.includePublicationInfo) {
            auto sourceTitle = MetadataText(*publication, L"book-name");
            if (!sourceTitle.empty() && sourceTitle != metadata.title)
                metadata.publication.push_back(std::move(sourceTitle));
            std::wstring imprint;
            for (const auto* field : {L"publisher", L"city", L"year"})
                AppendMetadataValue(imprint, MetadataText(*publication, field), L", ");
            if (!imprint.empty())
                metadata.publication.push_back(std::move(imprint));
            const auto isbn = MetadataText(*publication, L"isbn");
            if (!isbn.empty())
                metadata.publication.push_back(L"ISBN " + isbn);
        }
        const auto* cover = options_.images.includeCover ? FindChild(*info, L"coverpage") : nullptr;
        if (cover) {
            for (const auto& child : cover->children) {
                if (child.kind != Kind::Image)
                    return HRESULT_FROM_WIN32(ERROR_BAD_FORMAT);
                const auto hr = AddImage(child, true);
                if (FAILED(hr))
                    return hr;
                AddAnchor(child, blocks.back());
                ++coverBlocks_;
                nextBreak_ = BreakBefore::NewPage;
            }
        }
        if (options_.navigation.includeAnnotation) {
            if (const auto* annotation = FindChild(*info, L"annotation"); annotation && !annotation->children.empty())
                return AddAnnotation(*annotation);
        }
        return S_OK;
    }

    HRESULT AddAnnotation(const PrintNode& annotation)
    {
        const PrintNode heading{Kind::Paragraph, L"p", {}, {}, {
            {Kind::Text, {}, std::wstring(PrintAnnotationTitle(metadata.language)), {}, {}},
        }};
        const auto first = blocks.size();
        nextBreak_ = BreakBefore::NewPage;
        auto hr = AddParagraph(heading, true);
        if (FAILED(hr))
            return hr;
        blocks.back().box.keepWithNext = true;
        hr = Visit(annotation);
        if (FAILED(hr))
            return hr;
        for (auto block = blocks.begin() + static_cast<std::ptrdiff_t>(first); block != blocks.end(); ++block)
            block->frontMatter = true;
        hasAnnotation_ = true;
        nextBreak_ = options_.chapterBreakLevel == 1 && options_.chapterBreak == BreakBefore::Recto ?
            BreakBefore::Recto : BreakBefore::NewPage;
        return S_OK;
    }

    HRESULT Children(const PrintNode& node, std::size_t sectionLevel)
    {
        for (const auto& child : node.children) {
            const auto hr = Visit(child, sectionLevel);
            if (FAILED(hr))
                return hr;
        }
        return S_OK;
    }

    HRESULT AddLiteraryBlock(const PrintNode& node, std::size_t sectionLevel)
    {
        const auto previous = literary_;
        const auto first = blocks.size();
        if (node.kind != Kind::Stanza) {
            const double indent = node.kind == Kind::Epigraph ? 30 :
                node.kind == Kind::Poem ? 18 : 12;
            literary_.left = (std::min)(literary_.left + indent, width_ * 0.30);
            literary_.right = (std::min)(literary_.right + 12, width_ * 0.20);
            literary_.italic = literary_.italic || node.kind == Kind::Cite || node.kind == Kind::Epigraph;
        }
        const auto hr = Children(node, sectionLevel);
        literary_ = previous;
        if (SUCCEEDED(hr) && first < blocks.size()) {
            const auto gap = node.kind == Kind::Stanza ? 6.0 : 4.0;
            blocks[first].box.spaceBefore += gap;
            if (node.kind == Kind::Stanza && blocks.size() > first + 1)
                blocks[first].box.keepWithNext = true;
        }
        return hr;
    }

    void ApplyBreak(MeasuredBlock& block)
    {
        block.breakBefore = nextBreak_;
        nextBreak_ = BreakBefore::None;
    }

    HRESULT AddBlankLine()
    {
        if (!linesLeft_)
            return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
        --linesLeft_;
        PrintContentBlock blank;
        blank.box.lines.push_back(TextTypography().fontPoints * options_.text.lineSpacing);
        ApplyBreak(blank.box);
        blocks.push_back(std::move(blank));
        return S_OK;
    }

    HRESULT AddTitle(const PrintNode& node, std::size_t level)
    {
        std::optional<std::size_t> first;
        std::wstring heading;
        for (const auto& child : node.children) {
            if (child.kind != Kind::Paragraph && child.kind != Kind::BlankLine)
                return E_NOTIMPL;
            const auto hr = child.kind == Kind::BlankLine ? AddBlankLine() :
                AddParagraph(child, true, &heading);
            if (FAILED(hr))
                return hr;
            blocks.back().box.keepWithNext = true;
            AddAnchor(child, blocks.back());
            if (!first && !heading.empty())
                first = blocks.size() - 1;
        }
        if (first && !footnoteText_ && !literary_.left) {
            blocks[*first].heading = std::move(heading);
            blocks[*first].headingLevel = (std::max)(std::size_t{1}, level);
        }
        return S_OK;
    }

    HRESULT LoadImage(const PrintNode& node, double width, double height, bool cover,
        std::shared_ptr<const PrintImage>& output)
    {
        if (cancelled_ && cancelled_())
            return HRESULT_FROM_WIN32(ERROR_CANCELLED);
        const auto href = Attribute(node, L"href", L"http://www.w3.org/1999/xlink");
        if (href.size() < 2 || href.front() != L'#')
            return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
        const auto id = href.substr(1);
        const auto record = binaries_.find(id);
        if (record == binaries_.end() || !record->second)
            return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);

        const auto key = std::make_tuple(id, width, height, cover);
        auto cached = images_.find(key);
        if (cached == images_.end()) {
            auto image = std::make_shared<PrintImage>();
            const auto hr = DecodePrintImage(*record->second, Attribute(*record->second, L"content-type"),
                options_.images, width, height, cover, imageMemoryLeft_, *image);
            if (FAILED(hr))
                return hr;
            if (cancelled_ && cancelled_())
                return HRESULT_FROM_WIN32(ERROR_CANCELLED);
            imageMemoryLeft_ -= image->pixels.size() + image->originalJpeg.size();
            cached = images_.emplace(key, std::move(image)).first;
        }
        output = cached->second;
        if (output->sourceDpi < 150 && warnedImages_.insert(id).second)
            lowResolutionImages.emplace_back(id);
        return S_OK;
    }

    HRESULT LoadInlineImages(const std::vector<InlineImageReference>& references, double width, double height,
        std::vector<InlineImage>& images)
    {
        images.reserve(references.size());
        for (const auto& reference : references) {
            auto& entry = images.emplace_back();
            entry.textPosition = reference.textPosition;
            const auto hr = LoadImage(*reference.node, width, height, false, entry.image);
            if (FAILED(hr))
                return hr;
        }
        return S_OK;
    }

    HRESULT AddImage(const PrintNode& node, bool cover)
    {
        PrintContentBlock block;
        const auto caption = Attribute(node, L"title");
        double captionHeight = 0;
        if (!caption.empty()) {
            if (!linesLeft_)
                return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
            auto typography = TextTypography();
            typography.fontPoints *= 0.9f;
            MeasuredParagraph paragraph;
            auto hr = MeasureParagraph(factory_, fonts_, caption, {}, typography, width_, linesLeft_, paragraph);
            if (SUCCEEDED(hr))
                hr = paragraph.layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            if (SUCCEEDED(hr))
                hr = CapturePrintGlyphRuns(paragraph, block.glyphs);
            if (FAILED(hr))
                return hr;
            for (const auto& line : paragraph.lines)
                captionHeight += line.height;
            linesLeft_ -= paragraph.lines.size();
            block.lines = std::move(paragraph.lines);
        }
        const double gap = captionHeight > 0 ? 4 : 0;
        const double spaceBefore = cover ? 0 : 6;
        double availableHeight = height_ - captionHeight - gap;
        if (!cover && nextBreak_ == BreakBefore::None) {
            double followingGap = spaceBefore;
            for (auto it = blocks.rbegin(); it != blocks.rend() && it->box.keepWithNext; ++it) {
                availableHeight -= std::accumulate(it->box.lines.begin(), it->box.lines.end(), followingGap);
                if (it->box.breakBefore != BreakBefore::None)
                    break;
                followingGap = it->box.spaceBefore;
            }
        }
        if (availableHeight < 1 || width_ < 1)
            return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
        std::shared_ptr<const PrintImage> image;
        const auto hr = LoadImage(node, width_, availableHeight - 0.01, cover, image);
        if (FAILED(hr))
            return hr;
        const double totalHeight = (std::min)(height_, image->height + captionHeight + gap);
        const double top = cover ? (height_ - totalHeight) / 2 : 0;
        block.illustration = PrintImagePlacement{image, top, gap};
        block.box.lines.push_back(cover ? height_ : totalHeight);
        block.box.spaceBefore = spaceBefore;
        block.box.keepTogether = true;
        ApplyBreak(block.box);
        blocks.push_back(std::move(block));
        return S_OK;
    }

    HRESULT MeasureCell(const PrintNode& node, double width, PrintTableCell& cell, double& height)
    {
        if (!linesLeft_)
            return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
        std::wstring text;
        std::vector<InlineStyle> styles;
        std::vector<TextLinkRange> links;
        std::vector<InlineImageReference> references;
        auto hr = CollectText(node, {0, 0, cell.header, false}, text, styles, &links, &notes_, &references);
        if (FAILED(hr))
            return hr;
        const auto typography = TextTypography();
        std::vector<InlineImage> images;
        hr = LoadInlineImages(references, width, typography.fontPoints, images);
        if (FAILED(hr))
            return hr;
        MeasuredParagraph paragraph;
        hr = MeasureParagraph(factory_, fonts_, text, styles, typography, width, linesLeft_, paragraph, images);
        if (FAILED(hr))
            return hr;
        const auto alignment = Attribute(node, L"align");
        if (alignment == L"center" || alignment == L"right") {
            hr = paragraph.layout->SetTextAlignment(alignment == L"center" ?
                DWRITE_TEXT_ALIGNMENT_CENTER : DWRITE_TEXT_ALIGNMENT_TRAILING);
            if (FAILED(hr))
                return hr;
        }
        DWRITE_TEXT_METRICS metrics{};
        hr = paragraph.layout->GetMetrics(&metrics);
        if (FAILED(hr) || metrics.width > width + 0.01)
            return FAILED(hr) ? hr : HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
        hr = CapturePrintGlyphRuns(paragraph, cell.glyphs);
        if (SUCCEEDED(hr))
            hr = PositionPrintInlineImages(paragraph, images, cell.inlineImages);
        if (SUCCEEDED(hr))
            hr = CaptureLinks(paragraph, links, cell.links);
        if (FAILED(hr))
            return hr;
        for (const auto& line : paragraph.lines)
            height += line.height;
        linesLeft_ -= paragraph.lines.size();
        cell.lines = std::move(paragraph.lines);
        return S_OK;
    }

    HRESULT AddTable(const PrintNode& node)
    {
        const auto rows = node.children.size();
        if (rows > linesLeft_)
            return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
        TableGrid grid;
        auto hr = ReadGrid(node, grid, cancelled_);
        if (FAILED(hr))
            return hr;
        const double columnWidth = width_ / static_cast<double>(grid.columns);
        std::vector<double> rowHeights(rows, 2 * TableCellPadding);
        std::vector<double> textHeights(grid.cells.size(), 0);
        std::vector<PrintTableCell> measured;
        measured.reserve(grid.cells.size());
        bool repeatHeader = grid.headerRows > 0 && grid.headerRows < rows;
        for (std::size_t i = 0; i < grid.cells.size(); ++i) {
            if (cancelled_ && cancelled_())
                return HRESULT_FROM_WIN32(ERROR_CANCELLED);
            const auto& slot = grid.cells[i];
            PrintTableCell cell{};
            cell.header = slot.node->kind == Kind::HeaderCell;
            cell.left = static_cast<double>(slot.column) * columnWidth;
            cell.width = static_cast<double>(slot.columnEnd - slot.column) * columnWidth;
            if (cell.width <= 2 * TableCellPadding)
                return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
            hr = MeasureCell(*slot.node, cell.width - 2 * TableCellPadding, cell, textHeights[i]);
            if (FAILED(hr))
                return hr;
            if (slot.row < grid.headerRows && slot.rowEnd > grid.headerRows)
                repeatHeader = false;
            if (slot.rowEnd == slot.row + 1)
                rowHeights[slot.row] = (std::max)(rowHeights[slot.row], textHeights[i] + 2 * TableCellPadding);
            measured.push_back(std::move(cell));
        }
        // Extend the last row of each span after measuring single-row cells.
        // Extending later spans can only increase the space already available.
        for (std::size_t i = 0; i < grid.cells.size(); ++i) {
            const auto& slot = grid.cells[i];
            double needed = textHeights[i] + 2 * TableCellPadding;
            for (std::size_t row = slot.row; row < slot.rowEnd; ++row)
                needed -= rowHeights[row];
            if (needed > 0)
                rowHeights[slot.rowEnd - 1] += needed;
        }
        std::vector<double> offsets(rows + 1, 0);
        for (std::size_t row = 0; row < rows; ++row)
            offsets[row + 1] = offsets[row] + rowHeights[row];
        PrintContentBlock block;
        block.box.flow = repeatHeader ? BlockFlow::RowsWithHeader : BlockFlow::Rows;
        block.box.spaceBefore = 4;
        ApplyBreak(block.box);
        std::size_t index = 0;
        for (std::size_t row = 0; row < rows;) {
            std::size_t end = row == 0 && repeatHeader ? grid.headerRows : row + 1;
            auto& group = block.tableRows.emplace_back();
            for (; index < grid.cells.size() && grid.cells[index].row < end; ++index) {
                const auto& slot = grid.cells[index];
                end = (std::max)(end, slot.rowEnd);
                auto& cell = measured[index];
                cell.top = offsets[slot.row] - offsets[row];
                cell.height = offsets[slot.rowEnd] - offsets[slot.row];
                const auto valign = Attribute(*slot.node, L"valign");
                const double space = (std::max)(0.0, cell.height - 2 * TableCellPadding - textHeights[index]);
                cell.textTop = TableCellPadding + (valign == L"middle" ? space * 0.5 : valign == L"bottom" ? space : 0);
                AddAnchor(*slot.node, block, block.box.lines.size(), cell.left, cell.top);
                group.push_back(std::move(cell));
            }
            block.box.lines.push_back(offsets[end] - offsets[row]);
            row = end;
        }
        blocks.push_back(std::move(block));
        return S_OK;
    }

    HRESULT AddParagraph(const PrintNode& node, bool titleLine = false, std::wstring* heading = nullptr,
        std::wstring_view wholeParagraphLink = {})
    {
        std::wstring text;
        std::vector<InlineStyle> styles;
        std::vector<TextLinkRange> links;
        std::vector<InlineImageReference> references;
        const bool headline = titleLine || node.kind == Kind::Subtitle;
        const bool attribution = node.kind == Kind::TextAuthor && literary_.left > 0;
        auto hr = CollectText(node, {0, 0, headline, literary_.italic || attribution}, text, styles, &links, &notes_,
            &references);
        if (FAILED(hr))
            return hr;
        if (text.empty())
            return AddBlankLine();
        if (!wholeParagraphLink.empty()) {
            links.clear();
            links.push_back({0, static_cast<UINT32>(text.size()), wholeParagraphLink});
        }
        if (!linesLeft_)
            return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
        auto typography = TextTypography();
        if (headline) {
            if (footnoteText_ || literary_.italic)
                typography.fontPoints *= footnoteText_ ? 1.1f : titleLine ? 1.4f : 1.15f;
            else
                options_.headingFont.Apply(typography, typography.fontPoints * (titleLine ? 1.4f : 1.15f));
        }
        const bool bodyParagraph = !headline && !footnoteText_ && !literary_.left && node.kind == Kind::Paragraph;
        if (bodyParagraph) {
            typography.firstLineIndent = MillimetersToPoints(options_.paragraphIndentMm);
            typography.justify = options_.justifyBody;
        }
        MeasuredParagraph paragraph;
        const auto available = width_ - literary_.left - literary_.right;
        const auto hanging = node.kind == Kind::Verse ? (std::min)(8.0, available * 0.1) : 0.0;
        const auto width = available - hanging;
        std::vector<InlineImage> images;
        hr = LoadInlineImages(references, width - typography.firstLineIndent, typography.fontPoints, images);
        if (FAILED(hr))
            return hr;
        hr = MeasureParagraph(factory_, fonts_, text, styles, typography, width, linesLeft_, paragraph, images);
        if (SUCCEEDED(hr) && attribution)
            hr = paragraph.layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        if (FAILED(hr))
            return hr;
        PrintContentBlock block;
        block.textLeft = literary_.left;
        block.continuationIndent = hanging;
        hr = CapturePrintGlyphRuns(paragraph, block.glyphs);
        if (SUCCEEDED(hr))
            hr = PositionPrintInlineImages(paragraph, images, block.inlineImages);
        if (SUCCEEDED(hr))
            hr = CaptureLinks(paragraph, links, block.links);
        if (FAILED(hr))
            return hr;
        linesLeft_ -= paragraph.lines.size();
        block.box = paragraph.Block();
        block.box.spaceBefore = bodyParagraph ? options_.paragraphSpacingPt :
            headline ? 8.0 : node.kind == Kind::Verse ? 0.0 : 4.0;
        block.box.keepWithNext = headline;
        ApplyBreak(block.box);
        block.lines = std::move(paragraph.lines);
        if (heading) {
            for (auto reference = references.rbegin(); reference != references.rend(); ++reference)
                text.replace(reference->textPosition, 1, Attribute(*reference->node, L"alt"));
            const auto first = text.find_first_not_of(L" \t\r\n");
            if (first != text.npos) {
                if (!heading->empty())
                    *heading += L' ';
                heading->append(text, first, text.find_last_not_of(L" \t\r\n") - first + 1);
            }
        }
        blocks.push_back(std::move(block));
        return S_OK;
    }

    ParagraphTypography TextTypography() const
    {
        auto text = options_.text;
        if (footnoteText_)
            options_.footnoteFont.Apply(text, (std::clamp)(text.fontPoints * 0.82f, 7.0f, 12.0f));
        else if (literary_.italic)
            options_.quoteFont.Apply(text, text.fontPoints);
        return text;
    }

    IDWriteFactory& factory_;
    IDWriteFontCollection* fonts_;
    const BookLayoutOptions& options_;
    double width_;
    double height_;
    std::size_t linesLeft_;
    const std::function<bool()>& cancelled_;
    BreakBefore nextBreak_ = BreakBefore::None;
    struct LiteraryTypography {
        double left = 0, right = 0;
        bool italic = false;
    } literary_;
    std::map<std::wstring_view, const PrintNode*> binaries_;
    std::map<std::tuple<std::wstring_view, double, double, bool>, std::shared_ptr<const PrintImage>> images_;
    std::set<std::wstring_view> warnedImages_;
    std::map<std::wstring_view, std::size_t> addressIndices_;
    std::vector<std::wstring_view> addresses_;
    std::size_t imageMemoryLeft_ = 128U << 20;
    std::size_t coverBlocks_ = 0;
    bool hasAnnotation_ = false;
    PrintNotes notes_;
    bool footnoteText_ = false;
    bool sectionBreaks_ = true;
};

HRESULT Composer::AddFootnotes(std::size_t bodyBlocks, std::vector<FootnoteLayout>& layout)
{
    const auto& notes = notes_.Ordered();
    if (options_.notes != PrintNotesMode::Footnotes || notes.empty())
        return S_OK;
    const auto containsGraphic = [&](const auto& visit, const PrintNode& node) -> bool {
        return node.kind == Kind::Image || node.kind == Kind::Table ||
            std::any_of(node.children.begin(), node.children.end(),
                [&](const PrintNode& child) { return !notes_.IsMoved(child) && visit(visit, child); });
    };
    footnoteText_ = true;
    nextBreak_ = BreakBefore::None;
    for (const auto& note : notes) {
        if (containsGraphic(containsGraphic, *note.section))
            return FootnoteUnsupported;
        const auto start = blocks.size();
        auto hr = AddNote(note);
        if (FAILED(hr))
            return hr;
        auto& placement = layout.emplace_back();
        placement.openingLines = 0;
        for (std::size_t i = start; i < blocks.size(); ++i) {
            const auto& box = blocks[i].box;
            for (std::size_t line = 0; line < box.lines.size(); ++line)
                placement.lines.push_back({i, line, box.lines[line], line == 0 && i != start ? box.spaceBefore : 0});
            if (!placement.openingLines && !box.keepWithNext)
                placement.openingLines = placement.lines.size() - box.lines.size() + 1;
        }
        if (!placement.openingLines)
            placement.openingLines = placement.lines.size();
        const auto continuation = blocks.size();
        const PrintNode label{Kind::Paragraph, L"p", {}, {}, {{Kind::Text, {},
            note.label + L" — " + std::wstring(PrintNotes::Continuation(metadata.language)), {}, {}}}};
        hr = AddParagraph(label);
        if (FAILED(hr))
            return hr;
        if (blocks.back().box.lines.size() != 1)
            return FootnoteTooLarge;
        placement.continuation = {continuation, 0, blocks.back().box.lines.front(), 0};
    }
    footnoteText_ = false;
    const auto noNote = notes.size();
    std::vector<std::size_t> noteByTarget(addresses_.size(), noNote);
    for (std::size_t i = 0; i < notes.size(); ++i) {
        const auto target = addressIndices_.find(notes[i].forwardHref);
        if (target != addressIndices_.end())
            noteByTarget[target->second] = i;
    }
    std::vector<bool> attached(notes.size(), false);
    for (std::size_t b = 0; b < bodyBlocks; ++b) {
        auto& block = blocks[b];
        if (block.toc)
            continue;
        const auto bind = [&](const std::vector<PrintLinkRegion>& regions, std::size_t line) {
            for (const auto& region : regions) {
                const auto note = noteByTarget[region.target];
                if (note == noNote || attached[note])
                    continue;
                attached[note] = true;
                if (block.box.footnoteStarts.empty())
                    block.box.footnoteStarts.resize(block.box.lines.size());
                block.box.footnoteStarts[line].push_back(note);
            }
        };
        for (std::size_t i = 0; i < block.links.size(); ++i)
            bind(block.links[i], i);
        for (std::size_t i = 0; i < block.tableRows.size(); ++i)
            for (const auto& cell : block.tableRows[i])
                for (const auto& line : cell.links)
                    bind(line, i);
    }
    return std::all_of(attached.begin(), attached.end(), [](bool found) { return found; }) ? S_OK : E_UNEXPECTED;
}

HRESULT Composer::ResolveLinks(const std::vector<PlannedPage>& pages, std::vector<PrintLinkTarget>& targets,
    std::size_t& invalid)
{
    if (addresses_.empty())
        return S_OK;
    struct Placement {
        const PrintAnchor* anchor;
        PrintDestination position;
        bool ambiguous = false;
    };
    std::map<std::wstring_view, Placement> placements;
    const auto& endnotes = notes_.Ordered();
    const auto noNote = endnotes.size();
    std::vector<std::size_t> noteByTarget(addresses_.size(), noNote);
    std::vector<std::optional<PrintDestination>> sources(endnotes.size());
    for (std::size_t i = 0; i < endnotes.size(); ++i) {
        const auto target = addressIndices_.find(endnotes[i].forwardHref);
        if (target != addressIndices_.end())
            noteByTarget[target->second] = i;
    }
    const auto rememberSources = [&](const std::vector<PrintLinkRegion>& regions,
        std::size_t page, double left, double top) {
        for (const auto& region : regions) {
            const auto note = noteByTarget[region.target];
            if (note != noNote && !sources[note])
                sources[note] = PrintDestination{page, left + region.left, top};
        }
    };
    for (auto& block : blocks) {
        std::sort(block.anchors.begin(), block.anchors.end(),
            [](const PrintAnchor& a, const PrintAnchor& b) { return a.line < b.line; });
    }
    for (std::size_t i = 0; i < pages.size(); ++i) {
        if (cancelled_ && cancelled_())
            return HRESULT_FROM_WIN32(ERROR_CANCELLED);
        const auto& page = pages[i];
        for (const auto& fragment : page.fragments) {
            const auto& block = blocks[fragment.block];
            auto anchor = std::lower_bound(block.anchors.begin(), block.anchors.end(), fragment.firstLine,
                [](const PrintAnchor& seed, std::size_t line) { return seed.line < line; });
            double top = fragment.top;
            auto line = fragment.firstLine;
            for (; anchor != block.anchors.end() && anchor->line < fragment.firstLine + fragment.lineCount; ++anchor) {
                if (anchor->line != line) {
                    top = std::accumulate(block.box.lines.data() + line,
                        block.box.lines.data() + anchor->line, top);
                    line = anchor->line;
                }
                const auto entry = placements.try_emplace(anchor->id,
                    Placement{&*anchor, {i + 1, page.geometry.left + block.TextLeft(line) + anchor->x,
                        top + anchor->y}});
                // Repeated table headers keep the destination of their first occurrence.
                if (!entry.second && entry.first->second.anchor != &*anchor)
                    entry.first->second.ambiguous = true;
            }
            if (endnotes.empty() || block.toc)
                continue;
            top = fragment.top + block.textTop;
            for (line = fragment.firstLine; line < fragment.firstLine + fragment.lineCount; ++line) {
                if (!block.links.empty())
                    rememberSources(block.links[line], i + 1, page.geometry.left + block.TextLeft(line), top);
                if (!block.tableRows.empty()) {
                    for (const auto& cell : block.tableRows[line]) {
                        double cellTop = top + cell.top + cell.textTop;
                        for (std::size_t row = 0; row < cell.links.size(); ++row) {
                            rememberSources(cell.links[row], i + 1,
                                page.geometry.left + cell.left + TableCellPadding, cellTop);
                            cellTop += cell.lines[row].height;
                        }
                    }
                }
                top += block.box.lines[line];
            }
        }
    }
    for (std::size_t i = 0; i < endnotes.size(); ++i) {
        if (sources[i]) {
            const auto id = std::wstring_view(endnotes[i].backwardHref).substr(1);
            placements.emplace(id, Placement{nullptr, *sources[i]});
        }
    }
    for (const auto address : addresses_) {
        PrintLinkTarget target;
        if (!address.empty() && address.front() == L'#') {
            const auto found = placements.find(address.substr(1));
            if (found != placements.end() && !found->second.ambiguous)
                target.destination = found->second.position;
            else
                ++invalid;
        } else {
            auto uri = PrintExternalUri(address);
            if (uri.empty())
                ++invalid;
            else if (options_.activeExternalLinks)
                target.uri = std::move(uri);
        }
        targets.push_back(std::move(target));
    }
    return S_OK;
}

}

HRESULT LayoutPrintBook(IDWriteFactory& factory, IDWriteFontCollection* fonts, const PrintNode& book,
    const BookLayoutOptions& options, PrintBookPlan& result, const std::function<bool()>& cancelled)
try {
    result = {};
    const auto geometry = MakePageGeometry(options.page, 1);
    if (!geometry || book.kind != Kind::Book || !options.lineLimit || !options.pageLimit ||
        !options.chapterBreakLevel || options.chapterBreakLevel > MaxChapterBreakLevel)
        return E_INVALIDARG;
    const auto layoutFailure = [&](HRESULT error) {
        if (error == UnsuitableCodeFont) {
            result.problemFontNames = options.text.codeFamily;
            return error;
        }
        if (error != DWRITE_E_NOFONT)
            return error;
        ATL::CComPtr<IDWriteFontCollection> collection(fonts);
        if (!collection && FAILED(factory.GetSystemFontCollection(&collection)))
            return error;
        std::set<std::wstring_view> seen;
        for (const auto* family : {&options.text.family, &options.headingFont.family,
            &options.quoteFont.family, &options.footnoteFont.family}) {
            UINT32 index = 0;
            BOOL exists = FALSE;
            if (family->empty() || !seen.insert(*family).second ||
                FAILED(collection->FindFamilyName(family->c_str(), &index, &exists)) || exists)
                continue;
            if (!result.problemFontNames.empty())
                result.problemFontNames += L", ";
            result.problemFontNames += *family;
        }
        return error;
    };
    Composer compose(factory, fonts, options, *geometry, cancelled);
    auto hr = compose.Visit(book);
    std::size_t unnumberedPages = 0;
    if (SUCCEEDED(hr))
        hr = compose.AddFrontMatter(*geometry, unnumberedPages);
    if (FAILED(hr))
        return layoutFailure(hr);
    const auto bodyBlocks = compose.blocks.size();
    std::vector<FootnoteLayout> footnotes;
    hr = compose.AddFootnotes(bodyBlocks, footnotes);
    if (FAILED(hr))
        return layoutFailure(hr);
    std::vector<MeasuredBlock> boxes;
    boxes.reserve(bodyBlocks);
    for (std::size_t i = 0; i < bodyBlocks; ++i)
        boxes.push_back(std::move(compose.blocks[i].box));
    auto plan = Paginate(options.page, boxes, options.pageLimit, footnotes);
    if (plan.status == PaginationStatus::FootnoteDoesNotFit)
        return FootnoteTooLarge;
    if (plan.status == PaginationStatus::ContentDoesNotFit)
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    if (plan.status != PaginationStatus::Ok || plan.pages.empty())
        return plan.status == PaginationStatus::PageLimit ? HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE) : E_FAIL;
    for (std::size_t i = 0; i < boxes.size(); ++i)
        compose.blocks[i].box = std::move(boxes[i]);
    std::vector<PrintLinkTarget> links;
    std::size_t invalidLinks = 0;
    const auto resolved = compose.ResolveLinks(plan.pages, links, invalidLinks);
    if (FAILED(resolved))
        return resolved;
    PrintBookPlan bookPlan{std::move(compose.metadata), std::move(compose.blocks), std::move(plan.pages),
        std::move(compose.lowResolutionImages), std::move(links), invalidLinks};
    bookPlan.includeBookmarks = options.navigation.includeBookmarks;
    hr = FinishPrintNavigation(factory, fonts, options, unnumberedPages, bookPlan, cancelled);
    if (FAILED(hr))
        return layoutFailure(hr);
    result = std::move(bookPlan);
    return S_OK;
} catch (const std::bad_alloc&) {
    return E_OUTOFMEMORY;
}

}
