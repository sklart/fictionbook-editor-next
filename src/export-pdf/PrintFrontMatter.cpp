#include "PrintFrontMatter.h"

#include <algorithm>
#include <array>
#include <cwctype>
#include <iterator>
#include <numeric>

namespace FbePrint {
namespace {

constexpr double TocColumnGap = 9;
constexpr double DotGap = 3;
constexpr double MarginClearance = 4;
constexpr std::array<std::wstring_view, 4> HeaderFields{L"author", L"title", L"chapter", L"page"};

bool ParseHeader(std::wstring_view text, const std::array<std::wstring_view, HeaderFields.size()>& values,
    std::wstring* result)
{
    if (text.size() > PrintHeaderTemplateLimit || text.find(L'\0') != text.npos)
        return false;
    constexpr std::size_t limit = 4096;
    const auto append = [&](std::wstring_view part) {
        if (!result)
            return;
        for (const wchar_t unit : part) {
            if (result->size() == limit)
                break;
            if (std::iswspace(unit)) {
                if (!result->empty() && result->back() != L' ')
                    result->push_back(L' ');
            } else {
                result->push_back(unit);
            }
        }
    };
    while (!text.empty()) {
        const auto first = text.find_first_of(L"{}\r\n");
        append(text.substr(0, first));
        if (first == text.npos)
            break;
        if (text[first] != L'{')
            return false;
        const auto end = text.find(L'}', first + 1);
        if (end == text.npos)
            return false;
        const auto field = text.substr(first + 1, end - first - 1);
        const auto found = std::find(HeaderFields.begin(), HeaderFields.end(), field);
        if (found == HeaderFields.end())
            return false;
        append(values[static_cast<std::size_t>(found - HeaderFields.begin())]);
        text.remove_prefix(end + 1);
    }
    if (result && !result->empty()) {
        const wchar_t last = result->back();
        if (last == L' ' || (last >= 0xD800 && last <= 0xDBFF))
            result->pop_back();
    }
    return true;
}

struct FrontMatterLabels { std::wstring_view code, contents, annotation; };

FrontMatterLabels Labels(std::wstring_view language)
{
    language = language.substr(0, language.find_first_of(L"-_"));
    constexpr FrontMatterLabels titles[]{
        {L"ru", L"Оглавление", L"Аннотация"}, {L"uk", L"Зміст", L"Анотація"},
        {L"de", L"Inhaltsverzeichnis", L"Kurzbeschreibung"}, {L"fr", L"Table des matières", L"Résumé"},
        {L"es", L"Índice", L"Resumen"}, {L"it", L"Indice", L"Sinossi"},
        {L"nl", L"Inhoudsopgave", L"Samenvatting"}, {L"pl", L"Spis treści", L"Streszczenie"},
        {L"pt", L"Índice", L"Resumo"}, {L"cs", L"Obsah", L"Anotace"}, {L"bg", L"Съдържание", L"Анотация"},
    };
    for (const auto& entry : titles)
        if (language == entry.code)
            return entry;
    return {L"en", L"Contents", L"Summary"};
}

HRESULT AppendFrontText(IDWriteFactory& factory, IDWriteFontCollection* fonts, std::wstring_view text,
    const ParagraphTypography& typography, double width, bool bold, bool centered, PrintContentBlock& block,
    std::size_t& linesLeft)
{
    if (!linesLeft)
        return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
    std::vector<InlineStyle> styles;
    if (bold)
        styles.push_back({0, static_cast<UINT32>(text.size()), true, false});
    MeasuredParagraph paragraph;
    auto hr = MeasureParagraph(factory, fonts, text, styles, typography, width, linesLeft, paragraph);
    if (SUCCEEDED(hr) && centered)
        hr = paragraph.layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    PrintGlyphLines glyphs;
    if (SUCCEEDED(hr))
        hr = CapturePrintGlyphRuns(paragraph, glyphs);
    if (FAILED(hr))
        return hr;
    for (std::size_t i = 0; i < paragraph.lines.size(); ++i) {
        block.box.lines.push_back(paragraph.lines[i].height);
        block.lines.push_back(paragraph.lines[i]);
        block.glyphs.push_back(std::move(glyphs[i]));
    }
    linesLeft -= paragraph.lines.size();
    return S_OK;
}

HRESULT TitlePage(IDWriteFactory& factory, IDWriteFontCollection* fonts, const PrintBookMetadata& metadata,
    const BookLayoutOptions& options, const PageGeometry& geometry,
    PrintContentBlock& block, std::size_t& linesLeft)
{
    auto typography = options.text;
    options.headingFont.Apply(typography, typography.fontPoints * 1.8f);
    auto hr = AppendFrontText(factory, fonts, metadata.title, typography, geometry.ContentWidth(),
        true, true, block, linesLeft);
    if (FAILED(hr))
        return hr;
    const auto appendLine = [&](std::wstring_view text) {
        return AppendFrontText(factory, fonts, text, options.text, geometry.ContentWidth(), false, true,
            block, linesLeft);
    };
    const auto addGap = [&] {
        block.lines.push_back({0, 0, 0, 0, 0, 10, false});
        block.box.lines.push_back(10);
        block.glyphs.emplace_back();
    };
    if (!metadata.author.empty()) {
        addGap();
        hr = appendLine(metadata.author);
        if (FAILED(hr))
            return hr;
    }
    for (const auto* group : {&metadata.series, &metadata.publication}) {
        if (group->empty())
            continue;
        addGap();
        for (const auto& line : *group) {
            hr = appendLine(line);
            if (FAILED(hr))
                return hr;
        }
    }
    const double height = std::accumulate(block.box.lines.begin(), block.box.lines.end(), 0.0);
    if (height > geometry.ContentHeight())
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    block.textTop = (geometry.ContentHeight() - height) / 2;
    block.box.breakBefore = BreakBefore::NewPage;
    block.box.keepTogether = true;
    return S_OK;
}

HRESULT PageColumnWidth(IDWriteFactory& factory, IDWriteFontCollection* fonts, const BookLayoutOptions& options,
    double width, double& column)
{
    double widest = 0;
    for (wchar_t digit = L'0'; digit <= L'9'; ++digit) {
        MeasuredParagraph paragraph;
        auto hr = MeasureParagraph(factory, fonts, std::wstring_view(&digit, 1), {}, options.text, width, 1, paragraph);
        DWRITE_TEXT_METRICS metrics{};
        if (SUCCEEDED(hr))
            hr = paragraph.layout->GetMetrics(&metrics);
        if (FAILED(hr))
            return hr;
        widest = (std::max)(widest, static_cast<double>(metrics.width));
    }
    // Reserve the largest label before pagination. Updating page numbers can
    // never change the line breaks or the number of pages in the contents.
    const auto digits = std::to_wstring(options.pageLimit + options.navigation.pageNumberStart - 1).size();
    column = widest * static_cast<double>(digits) + TocColumnGap;
    return S_OK;
}

HRESULT TocEntry(IDWriteFactory& factory, IDWriteFontCollection* fonts, const BookLayoutOptions& options,
    const PrintContentBlock& heading, std::size_t chapter, double width, double column,
    PrintContentBlock& row, std::size_t& linesLeft)
{
    row.textLeft = static_cast<double>(heading.headingLevel - 1) * 9;
    const double titleWidth = width - column - row.textLeft;
    if (titleWidth <= options.text.fontPoints * 2)
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    if (!linesLeft)
        return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
    MeasuredParagraph measured;
    auto hr = MeasureParagraph(factory, fonts, heading.heading, {}, options.text, titleWidth, linesLeft, measured);
    if (SUCCEEDED(hr))
        hr = CapturePrintGlyphRuns(measured, row.glyphs);
    if (SUCCEEDED(hr)) {
        const auto units = static_cast<UINT32>(heading.heading.size());
        hr = MeasurePrintLinks(measured, {{0, units, 0}}, row.links);
    }
    if (FAILED(hr))
        return hr;
    double lastRight = row.textLeft;
    for (auto& regions : row.links) {
        for (auto& region : regions)
            region.left += row.textLeft;
    }
    if (!row.links.empty()) {
        for (const auto& region : row.links.back())
            lastRight = (std::max)(lastRight, region.left + region.width);
    }
    row.toc = PrintTocRow{chapter, column, lastRight + DotGap};
    linesLeft -= measured.lines.size();
    row.box = measured.Block();
    row.box.spaceBefore = 2;
    row.lines = std::move(measured.lines);
    return S_OK;
}

std::wstring PageNumber(std::size_t physical, std::size_t frontPages, const PrintNavigationOptions& options)
{
    return std::to_wstring(physical - frontPages + options.pageNumberStart);
}

HRESULT UpdateTocRow(IDWriteFactory& factory, IDWriteFontCollection* fonts, const BookLayoutOptions& options,
    const PrintDestination& location, std::size_t frontPages, double width, PrintBookPlan& plan,
    PrintContentBlock& block)
{
    auto& row = *block.toc;
    MeasuredParagraph number;
    auto hr = MeasureParagraph(factory, fonts, PageNumber(location.page - 1, frontPages, options.navigation),
        {}, options.text, row.columnWidth, 1, number);
    if (SUCCEEDED(hr))
        hr = number.layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
    DWRITE_TEXT_METRICS metrics{};
    if (SUCCEEDED(hr))
        hr = number.layout->GetMetrics(&metrics);
    PrintGlyphLines glyphs;
    if (SUCCEEDED(hr))
        hr = CapturePrintGlyphRuns(number, glyphs);
    if (FAILED(hr))
        return hr;
    row.number = std::move(glyphs.front());
    const double numberLeft = width - row.columnWidth + metrics.left;
    row.leaderEnd = numberLeft - DotGap;
    const auto target = plan.linkTargets.size();
    plan.linkTargets.push_back({location, {}});
    for (auto& regions : block.links) {
        for (auto& region : regions)
            region.target = target;
    }
    auto& last = block.links.back();
    const double start = last.empty() ? numberLeft : last.front().left;
    last.clear();
    last.push_back({start, width - start, target});
    return S_OK;
}

HRESULT BuildFolios(IDWriteFactory& factory, IDWriteFontCollection* fonts, const BookLayoutOptions& options,
    std::size_t frontPages, PrintBookPlan& plan, const std::function<bool()>& cancelled)
{
    const auto& navigation = options.navigation;
    const bool top = navigation.folioPosition == FolioPosition::TopCenter ||
        navigation.folioPosition == FolioPosition::TopOuter;
    const bool outer = navigation.folioPosition == FolioPosition::TopOuter ||
        navigation.folioPosition == FolioPosition::BottomOuter;
    auto typography = options.text;
    typography.fontPoints = (std::clamp)(typography.fontPoints * 0.8f, 7.0f, 12.0f);
    typography.rightToLeft = false;
    plan.folios.resize(plan.pages.size());
    for (std::size_t i = frontPages; i < plan.pages.size(); ++i) {
        if (cancelled && cancelled())
            return HRESULT_FROM_WIN32(ERROR_CANCELLED);
        const auto& page = plan.pages[i];
        if (page.blank)
            continue;
        const auto& pageBox = page.geometry;
        MeasuredParagraph label;
        auto hr = MeasureParagraph(factory, fonts, PageNumber(i, frontPages, navigation), {}, typography,
            pageBox.ContentWidth(), 1, label);
        if (SUCCEEDED(hr))
            hr = label.layout->SetTextAlignment(!outer ? DWRITE_TEXT_ALIGNMENT_CENTER :
                i % 2 == 0 ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING);
        PrintGlyphLines glyphs;
        if (SUCCEEDED(hr))
            hr = CapturePrintGlyphRuns(label, glyphs);
        if (FAILED(hr))
            return hr;
        const auto& line = label.lines.front();
        const double margin = top ? pageBox.top : pageBox.bottom;
        if (line.height + MarginClearance > margin)
            return HRESULT_FROM_WIN32(ERROR_INVALID_PARAMETER);
        const double y = (top ? 0 : pageBox.paper.height - margin) + (margin - line.height) / 2;
        plan.folios[i] = PrintFolio{y, line, std::move(glyphs.front())};
    }
    return S_OK;
}

HRESULT MeasureHeader(IDWriteFactory& factory, IDWriteFontCollection* fonts, std::wstring_view text,
    const ParagraphTypography& typography, double width, MeasuredParagraph& label)
{
    const auto measure = [&](std::wstring_view candidate, MeasuredParagraph& output, bool& fits) -> HRESULT {
        const auto hr = MeasureParagraph(factory, fonts, candidate, {}, typography, width, candidate.size() + 1, output);
        if (FAILED(hr))
            return hr;
        DWRITE_TEXT_METRICS metrics{};
        const auto bounds = output.layout->GetMetrics(&metrics);
        fits = output.lines.size() == 1 && metrics.width <= width;
        return bounds;
    };
    bool fits = false;
    auto hr = measure(text, label, fits);
    if (FAILED(hr) || fits)
        return hr;
    std::vector<DWRITE_CLUSTER_METRICS> clusters(text.size());
    UINT32 count = 0;
    hr = label.layout->GetClusterMetrics(clusters.data(), static_cast<UINT32>(clusters.size()), &count);
    if (FAILED(hr))
        return hr;
    std::vector<std::size_t> ends{0};
    for (UINT32 i = 0; i < count; ++i) {
        const auto next = ends.back() + clusters[i].length;
        if (next > label.lines.front().length)
            break;
        ends.push_back(next);
    }
    hr = measure(L"…", label, fits);
    if (FAILED(hr) || !fits)
        return FAILED(hr) ? hr : HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    // Measure the ellipsis with the retained glyphs. Cutting at a DirectWrite
    // cluster boundary preserves surrogate pairs and combining marks.
    for (std::size_t low = 1, high = ends.size(); low < high;) {
        const auto middle = low + (high - low) / 2;
        std::wstring candidate(text.substr(0, ends[middle]));
        while (!candidate.empty() && candidate.back() == L' ')
            candidate.pop_back();
        candidate += L'…';
        MeasuredParagraph shortened;
        hr = measure(candidate, shortened, fits);
        if (FAILED(hr))
            return hr;
        if (fits) {
            label = std::move(shortened);
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    return S_OK;
}

HRESULT BuildRunningHeaders(IDWriteFactory& factory, IDWriteFontCollection* fonts, const BookLayoutOptions& options,
    std::size_t frontPages, PrintBookPlan& plan, const std::function<bool()>& cancelled)
{
    const auto& navigation = options.navigation;
    const bool topFolio = navigation.folioPosition == FolioPosition::TopCenter ||
        navigation.folioPosition == FolioPosition::TopOuter;
    auto typography = options.text;
    typography.fontPoints = (std::clamp)(typography.fontPoints * 0.8f, 7.0f, 12.0f);
    plan.runningHeaders.resize(plan.pages.size());
    std::wstring_view chapter;
    for (std::size_t i = frontPages; i < plan.pages.size(); ++i) {
        if (cancelled && cancelled())
            return HRESULT_FROM_WIN32(ERROR_CANCELLED);
        const auto& page = plan.pages[i];
        if (page.blank)
            continue;
        bool body = false;
        std::wstring_view opening;
        for (const auto& fragment : page.fragments) {
            const auto& block = plan.blocks[fragment.block];
            if (block.frontMatter)
                continue;
            body = true;
            if (!fragment.firstLine && block.headingLevel == 1 && !block.heading.empty()) {
                if (opening.empty())
                    opening = block.heading;
                chapter = block.heading;
            }
        }
        if (!body || (!opening.empty() && !navigation.headerOnChapterStart))
            continue;
        const auto& pattern = i % 2 == 0 ? navigation.oddPageHeader : navigation.evenPageHeader;
        const auto pageNumber = PageNumber(i, frontPages, navigation);
        std::wstring text;
        if (!ParseHeader(pattern, {plan.metadata.author, plan.metadata.title,
            opening.empty() ? chapter : opening, pageNumber}, &text))
            return E_INVALIDARG;
        if (text.empty())
            continue;
        const auto& box = page.geometry;
        MeasuredParagraph label;
        auto hr = MeasureHeader(factory, fonts, text, typography, box.ContentWidth(), label);
        if (SUCCEEDED(hr))
            hr = label.layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        PrintGlyphLines glyphs;
        if (SUCCEEDED(hr))
            hr = CapturePrintGlyphRuns(label, glyphs);
        if (FAILED(hr))
            return hr;
        const auto& line = label.lines.front();
        auto* folio = topFolio && !plan.folios.empty() && plan.folios[i] ? &*plan.folios[i] : nullptr;
        const auto band = folio ? box.top / 2 : box.top;
        if (line.height + MarginClearance > band || (folio && folio->line.height + MarginClearance > band))
            return PrintHeaderDoesNotFit;
        if (folio)
            folio->top = band + (band - folio->line.height) / 2;
        plan.runningHeaders[i] = PrintFolio{(band - line.height) / 2, line, std::move(glyphs.front())};
    }
    return S_OK;
}

}

bool IsPrintHeaderTemplate(std::wstring_view text)
{
    return ParseHeader(text, {}, nullptr);
}

std::wstring_view PrintAnnotationTitle(std::wstring_view language)
{
    return Labels(language).annotation;
}

HRESULT AddPrintFrontMatter(IDWriteFactory& factory, IDWriteFontCollection* fonts, const BookLayoutOptions& options,
    const PageGeometry& geometry, const PrintBookMetadata& metadata, bool hasAnnotation,
    std::size_t coverBlocks, std::size_t& unnumberedPages, std::size_t& linesLeft,
    std::vector<PrintContentBlock>& blocks, const std::function<bool()>& cancelled)
{
    const auto& navigation = options.navigation;
    unnumberedPages = coverBlocks;
    std::vector<PrintContentBlock> front;
    if (navigation.includeTitlePage && !metadata.title.empty()) {
        auto hr = TitlePage(factory, fonts, metadata, options, geometry, front.emplace_back(), linesLeft);
        if (FAILED(hr))
            return hr;
        ++unnumberedPages;
    }
    if (navigation.includeToc) {
        std::vector<std::size_t> chapters;
        for (std::size_t i = coverBlocks; i < blocks.size(); ++i) {
            const auto& chapter = blocks[i];
            if (chapter.headingLevel && chapter.headingLevel <= navigation.tocDepth && !chapter.heading.empty())
                chapters.push_back(i);
        }
        if (!chapters.empty()) {
            auto typography = options.text;
            options.headingFont.Apply(typography, typography.fontPoints * 1.4f);
            const auto caption = navigation.tocTitle.empty() ? Labels(metadata.language).contents :
                std::wstring_view(navigation.tocTitle);
            auto& heading = front.emplace_back();
            auto hr = AppendFrontText(factory, fonts, caption, typography, geometry.ContentWidth(),
                true, false, heading, linesLeft);
            if (FAILED(hr))
                return hr;
            heading.box.keepWithNext = true;
            heading.box.breakBefore = BreakBefore::NewPage;
            const auto inserted = front.size() + chapters.size();
            double column = 0;
            hr = PageColumnWidth(factory, fonts, options, geometry.ContentWidth(), column);
            if (FAILED(hr))
                return hr;
            for (const auto chapter : chapters) {
                if (cancelled && cancelled())
                    return HRESULT_FROM_WIN32(ERROR_CANCELLED);
                hr = TocEntry(factory, fonts, options, blocks[chapter], chapter + inserted, geometry.ContentWidth(),
                    column, front.emplace_back(), linesLeft);
                if (FAILED(hr))
                    return hr;
            }
        }
    }
    if (!front.empty()) {
        for (auto& block : front)
            block.frontMatter = true;
        if (coverBlocks < blocks.size()) {
            auto& firstBreak = blocks[coverBlocks].box.breakBefore;
            if (!hasAnnotation && options.chapterBreakLevel == 1 && options.chapterBreak == BreakBefore::Recto)
                firstBreak = BreakBefore::Recto;
            else if (firstBreak == BreakBefore::None)
                firstBreak = BreakBefore::NewPage;
        }
        blocks.insert(blocks.begin() + static_cast<std::ptrdiff_t>(coverBlocks),
            std::make_move_iterator(front.begin()), std::make_move_iterator(front.end()));
    }
    return S_OK;
}

HRESULT FinishPrintNavigation(IDWriteFactory& factory, IDWriteFontCollection* fonts, const BookLayoutOptions& options,
    std::size_t unnumberedPages, PrintBookPlan& plan, const std::function<bool()>& cancelled)
{
    if (options.navigation.includeToc) {
        std::vector<std::optional<PrintDestination>> chapters(plan.blocks.size());
        for (std::size_t i = 0; i < plan.pages.size(); ++i) {
            const auto& page = plan.pages[i];
            for (const auto& fragment : page.fragments) {
                if (!fragment.firstLine && plan.blocks[fragment.block].headingLevel)
                    chapters[fragment.block] = PrintDestination{i + 1, page.geometry.left, fragment.top};
            }
        }
        for (auto& block : plan.blocks) {
            if (!block.toc)
                continue;
            if (cancelled && cancelled())
                return HRESULT_FROM_WIN32(ERROR_CANCELLED);
            const auto& chapter = chapters[block.toc->chapterBlock];
            if (!chapter || chapter->page <= unnumberedPages)
                return E_UNEXPECTED;
            const auto hr = UpdateTocRow(factory, fonts, options, *chapter, unnumberedPages,
                plan.pages.front().geometry.ContentWidth(), plan, block);
            if (FAILED(hr))
                return hr;
        }
    }
    if (options.navigation.includePageNumbers) {
        const auto hr = BuildFolios(factory, fonts, options, unnumberedPages, plan, cancelled);
        if (FAILED(hr))
            return hr;
    }
    if (!options.navigation.evenPageHeader.empty() || !options.navigation.oddPageHeader.empty())
        return BuildRunningHeaders(factory, fonts, options, unnumberedPages, plan, cancelled);
    return S_OK;
}

}
