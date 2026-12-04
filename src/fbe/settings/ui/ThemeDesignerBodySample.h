#pragma once

#include "../EditorBackgrounds.h"
#include "ThemeDesignerSampleParts.h"

namespace ThemeDesignerBodySample
{
enum Role { Background = THEME_COLOR_COUNT, Text, RoleEnd };
// Preview frame elements use positive identifiers.
inline constexpr int VerseSelectionElement = -1;

inline HFONT CreateSampleFont(const CString& face, int pointSize, UINT dpi, LONG height, LONG weight, bool italic, bool link)
{
    LOGFONTW spec = {};
    spec.lfCharSet = DEFAULT_CHARSET;
    spec.lfHeight = -max(1, min(::MulDiv(pointSize, dpi, 72), static_cast<int>(height) - 2));
    spec.lfWeight = weight;
    spec.lfItalic = italic;
    spec.lfUnderline = link;
    wcsncpy_s(spec.lfFaceName, face.GetString(), _TRUNCATE);
    return ::CreateFontIndirectW(&spec);
}

inline std::vector<CString> WrapParagraph(HDC dc, CString text, LONG width)
{
    std::vector<CString> lines;
    while(!text.IsEmpty()) {
        SIZE extent = {};
        int fit = 0;
        const int length = text.GetLength();
        if(!::GetTextExtentExPointW(dc, text, length, width, &fit, nullptr, &extent) || fit >= length) {
            lines.push_back(text);
            break;
        }
        // Prefer ordinary spaces as break points.
        const int space = text.Left(fit + 1).ReverseFind(L' ');
        const int count = space > 0 ? space : max(1, fit);
        lines.push_back(text.Left(count));
        text = text.Mid(count);
        text.TrimLeft(L' ');
    }
    return lines;
}

struct Layout
{
    LONG width;
    LONG verseWidth;
    LONG row;
    LONG padding;
    LONG gap;
    LONG pictureWidth;
    LONG pictureHeight;
    bool compact;
    std::vector<CString> annotation, history, note;

    LONG Height() const
    {
        const auto paragraphs = static_cast<LONG>(annotation.size() + history.size() + note.size());
        return width > 0 ? 2 * padding + (9 + paragraphs + (pictureHeight > 0)) * row +
            (compact ? 5 : 8) * gap + pictureHeight : 0;
    }
};

inline Layout Measure(HDC dc, LONG width, const CString& face, int pointSize, UINT dpi, const CImage& illustration)
{
    const LONG margin = max(4, ::MulDiv(16, dpi, 96));
    const LONG gap = max(2, ::MulDiv(5, dpi, 96));
    const LONG row = max(10, ::MulDiv(pointSize, dpi, 72) + gap);
    const LONG readingWidth = max(0L, min(width - 2 * margin, static_cast<LONG>(::MulDiv(720, dpi, 96))));
    const bool compact = readingWidth < ::MulDiv(480, dpi, 96);
    const LONG pictureWidth = illustration.IsNull() ? 0 :
        min(readingWidth, static_cast<LONG>(::MulDiv(330, dpi, 96)));
    const LONG pictureHeight = pictureWidth > 0 ? ::MulDiv(pictureWidth, illustration.GetHeight(), illustration.GetWidth()) : 0;
    const LONG verseWidth = min(readingWidth, static_cast<LONG>(::MulDiv(410, dpi, 96)));
    Layout layout = {readingWidth, verseWidth, row, compact ? gap : margin, gap, pictureWidth, pictureHeight, compact, {}, {}, {}};
    if(readingWidth <= 0) return layout;

    using namespace ThemeDesignerBookSample;
    HFONT font = CreateSampleFont(face, pointSize, dpi, row, FW_NORMAL, false, false);
    HGDIOBJ previousFont = font ? ::SelectObject(dc, font) : nullptr;
    layout.annotation = WrapParagraph(dc, Annotation, max(1L, readingWidth - gap));
    layout.history = WrapParagraph(dc, History, max(1L, readingWidth - gap));
    if(previousFont) ::SelectObject(dc, previousFont);
    if(font) ::DeleteObject(font);

    font = CreateSampleFont(face, max(8, pointSize - 1), dpi, row, FW_NORMAL, true, false);
    previousFont = font ? ::SelectObject(dc, font) : nullptr;
    layout.note = WrapParagraph(dc, CString(L"[1] ") + Note, verseWidth);
    if(previousFont) ::SelectObject(dc, previousFont);
    if(font) ::DeleteObject(font);
    return layout;
}

inline void Paint(HDC dc, const RECT& page, const Layout& layout, int offset, const EditorBackgroundColors& colors,
    const CString& face, int pointSize, UINT dpi, COLORREF selectedBackground, COLORREF selectedText, const CImage& illustration,
    std::vector<PalettePreviewClip::Part>& parts)
{
    parts.clear();
    parts.push_back({page, Background, L"", Background});
    const HBRUSH paper = ::CreateSolidBrush(colors.background);
    if(paper) {
        ::FillRect(dc, &page, paper);
        ::DeleteObject(paper);
    }
    ::SetBkMode(dc, TRANSPARENT);
    ::SetTextColor(dc, colors.foreground);
    const auto line = [&](LPCWSTR caption, RECT area, int points, LONG weight, bool italic = false, bool link = false,
        UINT alignment = DT_LEFT, bool selected = false, COLORREF blockInk = CLR_DEFAULT) -> LONG {
        HFONT font = CreateSampleFont(face, points, dpi, area.bottom - area.top, weight, italic, link);
        HGDIOBJ previousFont = font ? ::SelectObject(dc, font) : nullptr;
        // The editor styles its superscript a.note in main.css and main_fast.css.
        const COLORREF noteInk = ThemeManager::IsHighContrast() ? ::GetSysColor(COLOR_HOTLIGHT) : RGB(0, 0, 255);
        ::SetTextColor(dc, blockInk != CLR_DEFAULT ? blockInk : selected ? selectedText : link ? noteInk : colors.foreground);
        ::DrawTextW(dc, caption, -1, &area, alignment | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        SIZE extent = {};
        LONG width = 0;
        if(::GetTextExtentPoint32W(dc, caption, lstrlenW(caption), &extent)) {
            width = min(area.right - area.left, extent.cx);
            if(!link && blockInk == CLR_DEFAULT && width > 0) {
                const LONG height = min(area.bottom - area.top, extent.cy);
                const LONG left = area.left + (alignment == DT_CENTER ? (area.right - area.left - width) / 2 : 0);
                const LONG top = (area.top + area.bottom - height) / 2;
                auto part = PalettePreviewClip::Part{{left - 1, top - 1, left + width + 1, top + height + 1},
                    selected ? THEME_COLOR_SELECTION_TEXT : static_cast<int>(Text), L"",
                    selected ? THEME_COLOR_SELECTION_BACKGROUND : static_cast<int>(Background)};
                if(selected) part.element = VerseSelectionElement;
                parts.push_back(part);
            }
        }
        if(previousFont) ::SelectObject(dc, previousFont);
        if(font) ::DeleteObject(font);
        return width;
    };

    const LONG gap = layout.gap, row = layout.row, readingWidth = layout.width;
    if(readingWidth <= 0) return;
    const LONG left = (page.left + page.right - readingWidth) / 2, right = left + readingWidth;
    const bool compact = layout.compact;
    LONG y = page.top + layout.padding - offset;
    auto next = [&](LONG height, LONG x, LONG end) {
        const RECT area = {x, y, end, y + height};
        y += height;
        return area;
    };
    using namespace ThemeDesignerBookSample;
    const auto metadata = [&](const std::vector<CString>& paragraph, COLORREF marker, COLORREF ink) {
        const RECT rule = {left, y, left + 1, y + row * static_cast<LONG>(paragraph.size())};
        const bool highContrast = ThemeManager::IsHighContrast();
        const HBRUSH border = ::CreateSolidBrush(highContrast ? colors.foreground : marker);
        if(border) {
            ::FillRect(dc, &rule, border);
            ::DeleteObject(border);
        }
        for(const auto& text : paragraph)
            line(text, next(row, left + gap, right), pointSize, FW_NORMAL, false, false, DT_LEFT, false,
                highContrast ? colors.foreground : ink);
    };
    // These are the annotation and history treatments used by the editor CSS.
    metadata(layout.annotation, RGB(0, 204, 153), RGB(102, 51, 255));
    metadata(layout.history, RGB(255, 21, 21), RGB(255, 21, 21));
    y += gap;
    line(Title, next(compact ? row : row + gap * 2, left, right),
        pointSize + (compact ? 1 : 6), FW_BOLD, false, false, DT_CENTER);
    line(Author, next(compact ? row : row + gap, left, right), pointSize, FW_NORMAL, true, false, DT_CENTER);
    line(Subtitle, next(row, left, right), pointSize, FW_BOLD, false, false, DT_CENTER);
    y += gap;
    const LONG verseLeft = (left + right - layout.verseWidth) / 2, verseRight = verseLeft + layout.verseWidth;
    line(Verse, next(row, verseLeft, verseRight), pointSize, FW_NORMAL);
    const RECT selection = next(row, verseLeft, verseRight);
    const HBRUSH selectedBrush = ::CreateSolidBrush(selectedBackground);
    if(selectedBrush) {
        ::FillRect(dc, &selection, selectedBrush);
        ::DeleteObject(selectedBrush);
    }
    parts.push_back(ThemeDesignerSampleParts::ForElement(VerseSelectionElement,
        {selection, THEME_COLOR_SELECTION_BACKGROUND, L"", THEME_COLOR_SELECTION_BACKGROUND}));
    line(Sea, selection, pointSize, FW_NORMAL, false, false, DT_LEFT, true);
    RECT dwelling = next(row, verseLeft, verseRight);
    dwelling.left += line(Dwelling, dwelling, pointSize, FW_NORMAL) + gap;
    if(dwelling.left < dwelling.right) {
        ::OffsetRect(&dwelling, 0, -row / 5);
        line(L"[1]", dwelling, max(1, MulDiv(pointSize, 3, 4)), FW_NORMAL, false, true);
    }
    line(Years, next(row, verseLeft, verseRight), pointSize, FW_NORMAL);
    y += gap;
    if(layout.pictureHeight > 0) {
        const LONG pictureLeft = (left + right - layout.pictureWidth) / 2;
        const RECT picture = next(layout.pictureHeight, pictureLeft, pictureLeft + layout.pictureWidth);
        const int previousMode = ::SetStretchBltMode(dc, HALFTONE);
        illustration.StretchBlt(dc, picture, {0, 0, illustration.GetWidth(), illustration.GetHeight()});
        if(previousMode) ::SetStretchBltMode(dc, previousMode);
        line(Illustrator, next(row, left, right), max(8, pointSize - 1), FW_NORMAL, true, false, DT_CENTER);
    }
    y += gap;
    const LONG quoteLeft = min(verseRight - 1, verseLeft + gap * 2);
    const RECT rule = {verseLeft, y, verseLeft + 1, y + 2 * row};
    const HBRUSH border = ::CreateSolidBrush(colors.foreground);
    if(border) {
        ::FillRect(dc, &rule, border);
        ::DeleteObject(border);
    }
    line(Quote, next(row, quoteLeft, verseRight), pointSize, FW_NORMAL, true);
    line(QuoteEnd, next(row, quoteLeft, verseRight), pointSize, FW_NORMAL, true);
    y += gap;
    for(const auto& text : layout.note)
        line(text, next(row, verseLeft, verseRight), max(8, pointSize - 1), FW_NORMAL, true);
}
}
