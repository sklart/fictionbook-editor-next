#include "stdafx.h"
#include "UiMetrics.h"
#include "../common/win32/WindowDpi.h"
#include <vector>

namespace
{
struct FontPair
{
	UINT dpi;
	HFONT dialog;
	HFONT menu;
};

std::vector<FontPair> s_fontPairs;

struct CachedFont
{
	LOGFONTW description;
	HFONT handle;
};

// Controls borrow these handles. Keep distinct fonts valid until shutdown,
// and reuse identical descriptions across system-setting notifications.
std::vector<CachedFont> s_fonts;

bool ReadSystemFonts(UINT dpi, LOGFONTW& dialog, LOGFONTW& menu)
{
	NONCLIENTMETRICSW metrics = {};
	metrics.cbSize = sizeof(metrics);
	using SystemParametersInfoForDpiProc = BOOL (WINAPI*)(UINT, UINT, PVOID, UINT, UINT);
	const auto forDpi = reinterpret_cast<SystemParametersInfoForDpiProc>(
		::GetProcAddress(::GetModuleHandleW(L"user32.dll"), "SystemParametersInfoForDpi"));
	if(forDpi && forDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi))
	{
		dialog = metrics.lfMessageFont;
		menu = metrics.lfMenuFont;
		return true;
	}
	metrics = {};
	metrics.cbSize = sizeof(metrics);
	if(::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0))
	{
		dialog = metrics.lfMessageFont;
		menu = metrics.lfMenuFont;
	}
	else
	{
		if(!::GetObjectW(::GetStockObject(DEFAULT_GUI_FONT), sizeof(dialog), &dialog)) return false;
		menu = dialog;
	}
	const UINT systemDpi = FbeWin32::WindowDpi(nullptr);
	for(LOGFONTW* font : { &dialog, &menu })
	{
		font->lfHeight = ::MulDiv(font->lfHeight, static_cast<int>(dpi), static_cast<int>(systemDpi));
		font->lfWidth = ::MulDiv(font->lfWidth, static_cast<int>(dpi), static_cast<int>(systemDpi));
	}
	return true;
}

HFONT CachedHandle(const LOGFONTW& description)
{
	for(const auto& font : s_fonts)
		if(memcmp(&font.description, &description, sizeof(description)) == 0) return font.handle;
	HFONT handle = ::CreateFontIndirectW(&description);
	if(handle) s_fonts.push_back({ description, handle });
	return handle;
}

const FontPair& FontsForDpi(UINT dpi)
{
	for(const FontPair& fonts : s_fontPairs)
		if(fonts.dpi == dpi) return fonts;

	LOGFONTW dialogFont = {};
	LOGFONTW menuFont = {};
	const bool read = ReadSystemFonts(dpi, dialogFont, menuFont);
	s_fontPairs.push_back({ dpi, read ? CachedHandle(dialogFont) : nullptr, read ? CachedHandle(menuFont) : nullptr });
	return s_fontPairs.back();
}
}

HFONT UiMetrics::s_dialogFont = NULL;
HFONT UiMetrics::s_menuFont = NULL;
UINT UiMetrics::s_dpi = 96;

UINT UiMetrics::GetDpi(HWND window)
{
	return FbeWin32::WindowDpi(window);
}

void UiMetrics::EnsureFonts()
{
	if(s_dialogFont != NULL && s_menuFont != NULL)
		return;
	const FontPair& fonts = FontsForDpi(s_dpi);
	s_dialogFont = fonts.dialog;
	s_menuFont = fonts.menu;
}

void UiMetrics::UpdateForWindow(HWND window)
{
	s_dpi = GetDpi(window);
	s_dialogFont = NULL;
	s_menuFont = NULL;
	EnsureFonts();
}

void UiMetrics::Shutdown()
{
	for(const CachedFont& font : s_fonts) ::DeleteObject(font.handle);
	s_fonts.clear();
	InvalidateSystemFonts();
}

void UiMetrics::InvalidateSystemFonts()
{
	s_fontPairs.clear();
	s_dialogFont = NULL;
	s_menuFont = NULL;
}

HFONT UiMetrics::DialogFont()
{
	EnsureFonts();
	return s_dialogFont != NULL ? s_dialogFont : static_cast<HFONT>(::GetStockObject(DEFAULT_GUI_FONT));
}

HFONT UiMetrics::MenuFont()
{
	EnsureFonts();
	return s_menuFont != NULL ? s_menuFont : DialogFont();
}

HFONT UiMetrics::DialogFontForWindow(HWND window)
{
	const FontPair& fonts = FontsForDpi(GetDpi(window));
	return fonts.dialog != NULL ? fonts.dialog : static_cast<HFONT>(::GetStockObject(DEFAULT_GUI_FONT));
}

HFONT UiMetrics::MenuFontForWindow(HWND window)
{
	const FontPair& fonts = FontsForDpi(GetDpi(window));
	return fonts.menu != NULL ? fonts.menu : DialogFontForWindow(window);
}

int UiMetrics::Scale(int px)
{
	return ::MulDiv(px, static_cast<int>(s_dpi ? s_dpi : 96), 96);
}

int UiMetrics::SmallGap() { return Scale(4); }
int UiMetrics::NormalGap() { return Scale(7); }
int UiMetrics::LargeGap() { return Scale(12); }
int UiMetrics::IconSize() { return Scale(24); }
int UiMetrics::ToolbarHeight() { return ToolbarButtonSize(24, s_dpi); }
int UiMetrics::ToolbarButtonSize(int logicalIconSize, UINT dpi) { return ScaleForDpi(logicalIconSize + 7, dpi); }

UINT UiMetrics::DpiForWindow(HWND window) { return GetDpi(window); }
int UiMetrics::ScaleForDpi(int px, UINT dpi) { return ::MulDiv(px, static_cast<int>(dpi ? dpi : 96), 96); }
HFONT UiMetrics::CreateDialogFontForDpi(UINT dpi)
{
	LOGFONTW font = {}, menu = {};
	return ReadSystemFonts(dpi ? dpi : 96, font, menu) ? ::CreateFontIndirectW(&font) : nullptr;
}
