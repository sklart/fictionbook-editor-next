#pragma once

#include "../EditorBackgrounds.h"
#include "../../RuntimeLocalization.h"
#include "ThemeDesignerSampleParts.h"

namespace ThemeDesignerBodySample
{
enum Role { Background = THEME_COLOR_COUNT, Text, RoleEnd };

inline void Paint(HDC dc, const ThemeDesignerSampleParts::Canvas& rect, const EditorBackgroundColors& colors,
    const CString& face, int pointSize, UINT dpi, std::vector<PalettePreviewClip::Part>& parts)
{
    const RECT page = rect(0,0,1000,600);
    parts.clear();
    parts.push_back({page, Background, L"", Background});
    const HBRUSH paper = ::CreateSolidBrush(colors.background);
    if(paper) {
        ::FillRect(dc, &page, paper);
        ::DeleteObject(paper);
    }
    ::SetBkMode(dc, TRANSPARENT);
    ::SetTextColor(dc, colors.foreground);
    LOGFONTW spec = {};
    spec.lfCharSet = DEFAULT_CHARSET;
    wcsncpy_s(spec.lfFaceName, face.GetString(), _TRUNCATE);
    CString labels = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.sample_body",
        L"A sample book|Chapter one|The road bent toward the river.|The lights on the shore grew brighter.|"
        L"A passage quoted from the book.|The reeds stirred in the wind.|A light still shone on the far bank.|"
        L"See note [1]|[1] Sample footnote|Illustration");
    int offset = 0;
    const auto line = [&](RECT area, int points, LONG weight, bool italic = false, bool link = false, UINT alignment = DT_LEFT,
        LPCWSTR explicitText = nullptr) -> LONG {
        const CString caption = explicitText ? CString(explicitText) : labels.Tokenize(L"|", offset);
        spec.lfHeight = -max(1, min(::MulDiv(points, dpi, 72), static_cast<int>(area.bottom - area.top) - 2));
        spec.lfWeight = weight;
        spec.lfItalic = italic;
        spec.lfUnderline = link;
        HFONT font = ::CreateFontIndirectW(&spec);
        HGDIOBJ previousFont = font ? ::SelectObject(dc, font) : nullptr;
        // The editor styles its superscript a.note in main.css and main_fast.css.
        const COLORREF noteInk = ThemeManager::IsHighContrast() ? ::GetSysColor(COLOR_HOTLIGHT) : RGB(0, 0, 255);
        ::SetTextColor(dc, link ? noteInk : colors.foreground);
        ::DrawTextW(dc, caption, -1, &area, alignment | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        SIZE extent = {};
        LONG width = 0;
        if(::GetTextExtentPoint32W(dc, caption, caption.GetLength(), &extent)) {
            width = min(area.right - area.left, extent.cx);
            if(!link && width > 0) {
                const LONG height = min(area.bottom - area.top, extent.cy);
                const LONG left = area.left + (alignment == DT_CENTER ? (area.right - area.left - width) / 2 : 0);
                const LONG top = (area.top + area.bottom - height) / 2;
                parts.push_back({{left - 1, top - 1, left + width + 1, top + height + 1}, Text, L"", Background});
            }
        }
        if(previousFont) ::SelectObject(dc, previousFont);
        if(font) ::DeleteObject(font);
        return width;
    };

    line(rect(60,25,940,92), pointSize + 6, FW_BOLD, false, false, DT_CENTER);
    line(rect(60,94,940,150), pointSize + 2, FW_BOLD, false, false, DT_CENTER);
    line(rect(80,161,930,206), pointSize, FW_NORMAL);
    line(rect(80,207,930,252), pointSize, FW_NORMAL);
    line(rect(105,270,656,319), pointSize, FW_NORMAL, true);
    line(rect(105,343,656,389), pointSize, FW_NORMAL, true);
    line(rect(105,388,656,434), pointSize, FW_NORMAL, true);
    RECT note = rect(80,456,650,505);
    const CString noteText = labels.Tokenize(L"|", offset);
    const int reference = noteText.Right(3) == L"[1]" ? noteText.GetLength() - 3 : -1;
    if(reference < 0) line(note, pointSize, FW_NORMAL, false, false, DT_LEFT, noteText);
    else {
        const CString caption = noteText.Left(reference);
        note.left += line(note, pointSize, FW_NORMAL, false, false, DT_LEFT, caption);
        if(note.left < note.right) {
            ::OffsetRect(&note, 0, -(note.bottom - note.top) / 5);
            line(note, max(1, MulDiv(pointSize, 3, 4)), FW_NORMAL, false, true, DT_LEFT, L"[1]");
        }
    }
    line(rect(80,513,650,559), max(8, pointSize - 1), FW_NORMAL);
    line(rect(677,500,929,548), max(8, pointSize - 1), FW_NORMAL, true, false, DT_CENTER);

    const RECT picture = rect(677,269,929,498);
    const auto point = [&](int x, int y) -> POINT {
        const RECT scaled = rect(x, y, x, y);
        return {scaled.left, scaled.top};
    };
    const POINT hills[] = {
        point(677, 448), point(746, 352), point(803, 421), point(857, 305), point(929, 427),
        {picture.right, picture.bottom}, {picture.left, picture.bottom}
    };
    const HBRUSH landscape = ::CreateSolidBrush(colors.foreground);
    if(landscape) {
        HGDIOBJ previousBrush = ::SelectObject(dc, landscape);
        HGDIOBJ previousPen = ::SelectObject(dc, ::GetStockObject(NULL_PEN));
        ::Polygon(dc, hills, static_cast<int>(_countof(hills)));
        ::SelectObject(dc, previousPen);
        ::SelectObject(dc, previousBrush);
        ::FrameRect(dc, &picture, landscape);
        ::DeleteObject(landscape);
    }

    line(rect(80,557,650,596), pointSize, FW_NORMAL, false, false, DT_LEFT, L"A\x00A0" L"B  ·  NBSP");
}
}
