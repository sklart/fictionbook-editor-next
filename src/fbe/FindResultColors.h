#pragma once

#include <windows.h>

namespace FindResultColors
{
struct Highlight
{
    COLORREF background;
    COLORREF foreground;
    COLORREF point;
};

inline Highlight ResolveHighlight(bool highContrast, bool dark, bool selected)
{
    if(highContrast) return {
        ::GetSysColor(selected ? COLOR_WINDOW : COLOR_HIGHLIGHT),
        ::GetSysColor(selected ? COLOR_WINDOWTEXT : COLOR_HIGHLIGHTTEXT),
        ::GetSysColor(selected ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT)
    };
    return dark ? Highlight{RGB(106, 65, 16), RGB(255, 241, 219), RGB(255, 204, 102)}
                : Highlight{RGB(255, 222, 130), RGB(47, 31, 5), RGB(140, 59, 0)};
}
}
