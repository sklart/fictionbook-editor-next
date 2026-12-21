#pragma once

// Shared Windows UI metrics for the native FBE chrome.  The metrics are
// deliberately based on the message font, not on a named font family.
class UiMetrics
{
public:
	static void UpdateForWindow(HWND window);
	static void InvalidateSystemFonts();
	static void Shutdown();

	static HFONT DialogFont();
	static HFONT MenuFont();
	static HFONT DialogFontForWindow(HWND window);
	static HFONT MenuFontForWindow(HWND window);
	static int Scale(int px);
	static int SmallGap();
	static int NormalGap();
	static int LargeGap();
	static int IconSize();
	static int ToolbarHeight();
	static int ToolbarButtonSize(int logicalIconSize, UINT dpi);
	static UINT DpiForWindow(HWND window);
	static int ScaleForDpi(int px, UINT dpi);
	static HFONT CreateDialogFontForDpi(UINT dpi);

private:
	static void EnsureFonts();
	static UINT GetDpi(HWND window);

	static HFONT s_dialogFont;
	static HFONT s_menuFont;
	static UINT s_dpi;
};
