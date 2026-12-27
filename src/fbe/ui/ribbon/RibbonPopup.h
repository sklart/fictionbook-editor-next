#pragma once

namespace ThemeManager
{
using PopupGlyph = bool (*)(HDC, UINT, const RECT&, COLORREF);
UINT TrackRibbonPopupMenu(HMENU menu, UINT flags, int x, int y, HWND owner, PopupGlyph ribbonGlyph);
}
