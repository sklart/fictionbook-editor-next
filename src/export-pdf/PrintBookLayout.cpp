#include "PrintBookLayout.h"

#include <algorithm>
#include <limits>
#include <new>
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

HRESULT CollectText(const PrintNode& node, bool bold, bool italic,
    std::wstring& text, std::vector<InlineStyle>& styles)
{
    switch (node.kind) {
    case Kind::Text:
        if (node.text.empty())
            return S_OK;
        if (node.text.size() > (std::numeric_limits<UINT32>::max)() - text.size())
            return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
        if (bold || italic)
            styles.push_back({static_cast<UINT32>(text.size()), static_cast<UINT32>(node.text.size()), bold, italic});
        text += node.text;
        return S_OK;
    case Kind::Strong: bold = true; break;
    case Kind::Emphasis: italic = true; break;
    case Kind::Style: case Kind::Paragraph: case Kind::Subtitle: case Kind::Verse:
    case Kind::TextAuthor: case Kind::Date: case Kind::Metadata: break;
    default: return E_NOTIMPL;
    }

    for (const auto& child : node.children) {
        const auto hr = CollectText(child, bold, italic, text, styles);
        if (FAILED(hr))
            return hr;
    }
    return S_OK;
}

class Composer {
public:
    Composer(IDWriteFactory& factory, IDWriteFontCollection* fonts, const BookLayoutOptions& options,
        double width, const std::function<bool()>& cancelled)
        : factory_(factory), fonts_(fonts), options_(options), width_(width),
          linesLeft_(options.lineLimit), cancelled_(cancelled)
    {
    }

    HRESULT Visit(const PrintNode& node, std::size_t sectionLevel = 0)
    {
        if (cancelled_ && cancelled_())
            return HRESULT_FROM_WIN32(ERROR_CANCELLED);
        switch (node.kind) {
        case Kind::Description: return ReadMetadata(node);
        case Kind::Binary: case Kind::Stylesheet: return S_OK;
        case Kind::Section:
            if (sectionLevel == 0 && !blocks.empty())
                nextBreak_ = options_.chapterBreak;
            return Children(node, sectionLevel + 1);
        case Kind::Title: return AddTitle(node, sectionLevel);
        case Kind::Subtitle: case Kind::Paragraph: case Kind::Verse: case Kind::TextAuthor: case Kind::Date:
            return AddParagraph(node);
        case Kind::BlankLine: return AddBlankLine();
        case Kind::Book: case Kind::Body: case Kind::Poem: case Kind::Stanza:
        case Kind::Cite: case Kind::Epigraph: case Kind::Annotation: return Children(node, sectionLevel);
        default: return E_NOTIMPL;
        }
    }

    std::wstring title;
    std::vector<PrintContentBlock> blocks;

private:
    HRESULT ReadMetadata(const PrintNode& description)
    {
        const auto* info = FindChild(description, L"title-info");
        const auto* name = info ? FindChild(*info, L"book-title") : nullptr;
        std::vector<InlineStyle> unused;
        return name ? CollectText(*name, false, false, title, unused) : S_OK;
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
        blank.box.lines.push_back(options_.text.fontPoints * options_.text.lineSpacing);
        ApplyBreak(blank.box);
        blocks.push_back(std::move(blank));
        return S_OK;
    }

    HRESULT AddTitle(const PrintNode& node, std::size_t level)
    {
        bool first = true;
        for (const auto& child : node.children) {
            if (child.kind != Kind::Paragraph && child.kind != Kind::BlankLine)
                return E_NOTIMPL;
            const auto hr = child.kind == Kind::BlankLine ? AddBlankLine() :
                AddParagraph(child, true, first ? (std::max)(std::size_t{1}, level) : 0);
            if (FAILED(hr))
                return hr;
            blocks.back().box.keepWithNext = true;
            if (child.kind == Kind::Paragraph)
                first = false;
        }
        return S_OK;
    }

    HRESULT AddParagraph(const PrintNode& node, bool titleLine = false, std::size_t heading = 0)
    {
        std::wstring text;
        std::vector<InlineStyle> styles;
        const bool headline = titleLine || node.kind == Kind::Subtitle;
        auto hr = CollectText(node, headline, false, text, styles);
        if (FAILED(hr))
            return hr;
        if (text.empty())
            return AddBlankLine();
        if (!linesLeft_)
            return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
        auto typography = options_.text;
        if (headline)
            typography.fontPoints *= titleLine ? 1.4f : 1.15f;
        MeasuredParagraph paragraph;
        hr = MeasureParagraph(factory_, fonts_, text, styles, typography, width_, linesLeft_, paragraph);
        if (FAILED(hr))
            return hr;
        PrintContentBlock block;
        hr = CapturePrintGlyphRuns(paragraph, block.glyphs);
        if (FAILED(hr))
            return hr;
        linesLeft_ -= paragraph.lines.size();
        block.box = paragraph.Block();
        block.box.spaceBefore = headline ? 8.0 : node.kind == Kind::Verse ? 0.0 : 4.0;
        block.box.keepWithNext = headline;
        ApplyBreak(block.box);
        block.lines = std::move(paragraph.lines);
        if (heading) {
            block.heading = std::move(text);
            block.headingLevel = heading;
        }
        blocks.push_back(std::move(block));
        return S_OK;
    }

    IDWriteFactory& factory_;
    IDWriteFontCollection* fonts_;
    const BookLayoutOptions& options_;
    double width_;
    std::size_t linesLeft_;
    const std::function<bool()>& cancelled_;
    BreakBefore nextBreak_ = BreakBefore::None;
};

}

HRESULT LayoutPrintBook(IDWriteFactory& factory, IDWriteFontCollection* fonts, const PrintNode& book,
    const BookLayoutOptions& options, PrintBookPlan& result, const std::function<bool()>& cancelled)
try {
    result = {};
    const auto geometry = MakePageGeometry(options.page, 1);
    if (!geometry || book.kind != Kind::Book || !options.lineLimit || !options.pageLimit)
        return E_INVALIDARG;
    Composer compose(factory, fonts, options, geometry->ContentWidth(), cancelled);
    const auto hr = compose.Visit(book);
    if (FAILED(hr))
        return hr;
    std::vector<MeasuredBlock> boxes;
    boxes.reserve(compose.blocks.size());
    for (auto& block : compose.blocks)
        boxes.push_back(std::move(block.box));
    auto plan = Paginate(options.page, boxes, options.pageLimit);
    if (plan.status != PaginationStatus::Ok || plan.pages.empty())
        return plan.status == PaginationStatus::PageLimit ? HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE) : E_FAIL;
    for (std::size_t i = 0; i < boxes.size(); ++i)
        compose.blocks[i].box = std::move(boxes[i]);
    result = {std::move(compose.title), std::move(compose.blocks), std::move(plan.pages)};
    return S_OK;
} catch (const std::bad_alloc&) {
    return E_OUTOFMEMORY;
}

}
