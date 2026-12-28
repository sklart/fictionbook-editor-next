#pragma once

#include "PrintDocument.h"
#include "PrintGlyphRuns.h"
#include "PrintImage.h"
#include "PrintLinks.h"
#include "PrintNotes.h"

#include <memory>

namespace FbePrint {

struct PrintTableCell {
    double left;
    double top;
    double width;
    double height;
    double textTop;
    bool header;
    std::vector<MeasuredLine> lines;
    PrintGlyphLines glyphs;
    PrintInlineImageLines inlineImages;
    PrintLinkLines links;
};

inline constexpr double TableCellPadding = 3.0;

struct PrintImagePlacement {
    std::shared_ptr<const PrintImage> image;
    double top = 0;
    double captionGap = 0;
};

struct PrintAnchor {
    std::wstring id;
    std::size_t line;
    double x, y;
};

struct PrintTocRow {
    std::size_t chapterBlock;
    double columnWidth;
    double leaderStart = 0;
    double leaderEnd = 0;
    std::vector<PrintGlyphRun> number;
};

struct PrintFolio {
    double top;
    MeasuredLine line;
    std::vector<PrintGlyphRun> glyphs;
};

struct PrintContentBlock {
    std::wstring heading;
    std::size_t headingLevel = 0;
    MeasuredBlock box;
    std::vector<MeasuredLine> lines;
    PrintGlyphLines glyphs;
    PrintInlineImageLines inlineImages;
    PrintLinkLines links;
    std::vector<std::vector<PrintTableCell>> tableRows;
    std::optional<PrintImagePlacement> illustration;
    std::vector<PrintAnchor> anchors;
    std::optional<PrintTocRow> toc;
    double textLeft = 0;
    double continuationIndent = 0;
    double textTop = 0;
    bool frontMatter = false;
    double TextLeft(std::size_t line) const { return textLeft + (line ? continuationIndent : 0); }
};

struct PrintBookMetadata {
    std::wstring title;
    std::wstring author;
    std::wstring subject;
    std::wstring keywords;
    std::wstring language;
    std::vector<std::wstring> series;
    std::vector<std::wstring> publication;
};

struct PrintBookPlan {
    PrintBookMetadata metadata;
    std::vector<PrintContentBlock> blocks;
    std::vector<PlannedPage> pages;
    std::vector<std::wstring> lowResolutionImages;
    std::vector<PrintLinkTarget> linkTargets;
    std::size_t invalidLinkTargets = 0;
    std::vector<std::optional<PrintFolio>> folios;
    std::vector<std::optional<PrintFolio>> runningHeaders;
    std::wstring rejectedFontNames;
    bool includeBookmarks = true;
};

enum class FolioPosition { BottomCenter, BottomOuter, TopCenter, TopOuter };
inline constexpr HRESULT PrintHeaderDoesNotFit = MAKE_HRESULT(SEVERITY_ERROR, FACILITY_ITF, 0x705);

struct PrintNavigationOptions {
    bool includeTitlePage = false;
    bool includeToc = false;
    bool includePageNumbers = false;
    unsigned tocDepth = 3;
    unsigned pageNumberStart = 1;
    FolioPosition folioPosition = FolioPosition::BottomCenter;
    std::wstring tocTitle;
    bool includeAnnotation = false;
    bool includeSeries = false;
    bool includePublicationInfo = false;
    std::wstring evenPageHeader;
    std::wstring oddPageHeader;
    bool headerOnChapterStart = false;
    bool includeBookmarks = true;
};

struct PrintFontStyle {
    std::wstring family;
    float points = 0;

    void Apply(ParagraphTypography& text, float inheritedPoints) const
    {
        if (!family.empty())
            text.family = family;
        text.fontPoints = points > 0 ? points : inheritedPoints;
    }
};

inline constexpr unsigned MaxChapterBreakLevel = 12;

struct BookLayoutOptions {
    PageOptions page;
    ParagraphTypography text;
    std::size_t pageLimit;
    std::size_t lineLimit;
    BreakBefore chapterBreak = BreakBefore::None;
    PrintImageOptions images;
    bool activeExternalLinks = true;
    PrintNavigationOptions navigation;
    PrintNotesMode notes = PrintNotesMode::SourceOrder;
    double paragraphIndentMm = 0;
    double paragraphSpacingPt = 4;
    bool justifyBody = false;
    PrintFontStyle headingFont{};
    PrintFontStyle quoteFont{};
    PrintFontStyle footnoteFont{};
    unsigned chapterBreakLevel = 1;
};

HRESULT LayoutPrintBook(IDWriteFactory& factory, IDWriteFontCollection* fonts, const PrintNode& book,
    const BookLayoutOptions& options, PrintBookPlan& result,
    const std::function<bool()>& cancelled = {});

}
