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
        // A nonbreaking space is part of the word. Clip an overlong word
        // rather than splitting a phrase joined with NBSP.
        const int nextSpace = space > 0 ? -1 : text.Find(L' ', max(1, fit));
        const int count = space > 0 ? space : nextSpace > 0 ? nextSpace : length;
        lines.push_back(text.Left(count));
        text = text.Mid(count);
        text.TrimLeft(L' ');
    }
    return lines;
}

struct Layout
{
    LONG width;
    LONG em;
    LONG row;
    LONG titleRow;
    LONG padding;
    LONG gap;
    LONG pictureWidth;
    LONG pictureHeight;
    std::vector<CString> annotation, history, note;

    LONG Height() const
    {
        const auto paragraphs = static_cast<LONG>(annotation.size() + history.size() + note.size());
        return width > 0 ? 2 * padding + (8 + paragraphs + (pictureHeight > 0)) * row +
            titleRow + 6 * gap + pictureHeight : 0;
    }
};

inline Layout Measure(HDC dc, LONG width, const CString& face, int pointSize, UINT dpi, const CImage& illustration)
{
    // Both editor stylesheets use a 0.2em body inset, 0.5em block gaps,
    // and a 130% title. Use the actual GDI font height for the document face.
    const LONG em = max(1, ::MulDiv(pointSize, dpi, 72));
    const LONG margin = max(2L, em / 5);
    const LONG gap = max(2L, em / 2);
    HFONT font = CreateSampleFont(face, pointSize, dpi, em + 2, FW_NORMAL, false, false);
    HGDIOBJ previousFont = font ? ::SelectObject(dc, font) : nullptr;
    TEXTMETRICW metrics = {};
    const LONG row = ::GetTextMetricsW(dc, &metrics) ? max(em + 2, metrics.tmHeight) : em + 2;
    const LONG titleRow = ::MulDiv(row, 130, 100) + 2;
    const LONG readingWidth = max(0L, width - 2 * margin);
    // The editor displays this block image at its intrinsic pixel width.
    // The preview only scales it down to fit a narrower viewport.
    const LONG pictureWidth = illustration.IsNull() ? 0 :
        min(readingWidth, static_cast<LONG>(illustration.GetWidth()));
    const LONG pictureHeight = pictureWidth > 0 ? ::MulDiv(pictureWidth, illustration.GetHeight(), illustration.GetWidth()) : 0;
    Layout layout = {readingWidth, em, row, titleRow, margin, gap, pictureWidth, pictureHeight, {}, {}, {}};

    using namespace ThemeDesignerBookSample;
    const LONG indent = min(readingWidth / 5, ::MulDiv(em, 34, 10));
    if(readingWidth > 0) {
        layout.annotation = WrapParagraph(dc, Annotation, max(1L, readingWidth - indent));
        layout.history = WrapParagraph(dc, History, max(1L, readingWidth - indent));
        layout.note = WrapParagraph(dc, CString(L"[1] ") + Note, max(1L, readingWidth - indent));
    }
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
    const LONG em = layout.em;
    const bool highContrast = ThemeManager::IsHighContrast();
    const auto ink = [&](COLORREF css) { return highContrast ? colors.foreground : css; };
    const auto fill = [&](const RECT& area, COLORREF color) {
        const HBRUSH brush = ::CreateSolidBrush(color);
        if(brush) { ::FillRect(dc, &area, brush); ::DeleteObject(brush); }
    };
    LONG y = page.top + layout.padding - offset;
    auto next = [&](LONG height, LONG x, LONG end) {
        const RECT area = {x, y, end, y + height};
        y += height;
        return area;
    };
    using namespace ThemeDesignerBookSample;
    const LONG paragraphLeft = left + min(readingWidth / 5, ::MulDiv(em, 34, 10));
    const auto metadata = [&](const std::vector<CString>& paragraph, COLORREF marker, COLORREF ink) {
        const RECT rule = {left, y, left + 1, y + row * static_cast<LONG>(paragraph.size())};
        fill(rule, highContrast ? colors.foreground : marker);
        for(const auto& text : paragraph)
            line(text, next(row, paragraphLeft, right), pointSize, FW_NORMAL, false, false, DT_LEFT, false,
                highContrast ? colors.foreground : ink);
    };
    // These are the annotation and history treatments used by the editor CSS.
    metadata(layout.annotation, RGB(0, 204, 153), RGB(102, 51, 255));
    y += gap;
    metadata(layout.history, RGB(255, 21, 21), RGB(255, 21, 21));
    y += gap;
    const RECT title = next(layout.titleRow, left, right);
    if(!highContrast) fill(title, RGB(0, 128, 128));
    line(Title, title, MulDiv(pointSize, 130, 100), FW_NORMAL, false, false, DT_CENTER, false, ink(RGB(255, 255, 255)));
    line(Author, next(row, paragraphLeft, right), pointSize, FW_NORMAL, true, false, DT_LEFT, false, ink(RGB(0, 0, 224)));
    line(Subtitle, next(row, left, right), pointSize, FW_BOLD, false, false, DT_CENTER, false, ink(RGB(0, 51, 0)));
    y += gap;
    const LONG verseLeft = left + min(readingWidth / 5, ::MulDiv(em, 42, 10)), verseRight = right;
    const LONG stanza = y;
    const COLORREF verseInk = ink(RGB(0, 102, 0));
    line(Verse, next(row, verseLeft, verseRight), pointSize, FW_NORMAL, false, false, DT_LEFT, false, verseInk);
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
    dwelling.left += line(Dwelling, dwelling, pointSize, FW_NORMAL, false, false, DT_LEFT, false, verseInk);
    if(dwelling.left < dwelling.right) {
        ::OffsetRect(&dwelling, 0, -row / 5);
        line(L"[1]", dwelling, max(1, MulDiv(pointSize, 3, 4)), FW_NORMAL, false, true);
    }
    line(Years, next(row, verseLeft, verseRight), pointSize, FW_NORMAL, false, false, DT_LEFT, false, verseInk);
    fill({left + 1, stanza, left + 2, y}, ink(RGB(0, 0, 0)));
    fill({left + 2 + layout.padding, stanza, left + 3 + layout.padding, y}, ink(RGB(255, 20, 147)));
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
    const LONG quoteLeft = left + min(readingWidth / 4, 5 * em);
    const COLORREF quoteInk = ink(RGB(102, 0, 0));
    fill({left, y, left + 1, y + 2 * row}, quoteInk);
    line(Quote, next(row, quoteLeft, right), pointSize, FW_NORMAL, false, false, DT_LEFT, false, quoteInk);
    line(QuoteEnd, next(row, quoteLeft, right), pointSize, FW_NORMAL, false, false, DT_LEFT, false, quoteInk);
    y += gap;
    for(const auto& text : layout.note)
        line(text, next(row, paragraphLeft, right), pointSize, FW_NORMAL);
}
}
