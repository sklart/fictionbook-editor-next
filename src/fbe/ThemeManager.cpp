#include "stdafx.h"
#include "ui/ribbon/RibbonPopup.h"
#include "testing/RuntimeTestScenarioMode.h"
#include "ThemeManager.h"
#include "ui/PaletteMenuSnapshot.h"
#include "InterfacePopularPalettes.h"
#include "RuntimeLocalization.h"
#include "resource.h"
#include "UiMetrics.h"
#include "Settings.h"
#include "scripts/ScriptMenuBitmap.h"
#include "toolbars/ToolbarBitmapScaling.h"
#include "../common/ModernFileDialog.h"
#include "../common/RuntimeLocalizationCommon.h"
#include "../common/win32/FontPreviewCoverage.h"
#include "settings/SettingsFileTransaction.h"
#include "../common/DeploymentContext.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <array>
#include <set>
#include <vector>

extern CSettings _Settings;

namespace
{
InterfaceTheme g_selected = INTERFACE_THEME_AUTOMATIC;
InterfacePalette g_namedPalette = INTERFACE_PALETTE_CLASSIC;
ThemeManager::CustomPalette g_customPalette;
bool g_customPaletteActive = false;
struct PreviewContext { InterfaceTheme theme; InterfacePalette palette; const ThemeManager::CustomPalette* custom; };
thread_local const PreviewContext* g_previewContext = NULL;
bool g_systemDark = false;
bool g_highContrast = false;
HHOOK g_themeCbtHook = NULL;
HBRUSH g_windowBrush = NULL;
HBRUSH g_controlBrush = NULL;
HBRUSH g_brushes[THEME_COLOR_COUNT] = {};
struct NativeMenuBitmap { HBITMAP image; bool darkOnly; bool preserveColors; };
std::map<UINT, NativeMenuBitmap> g_nativeMenuBitmaps;
ULONGLONG g_nativeMenuGeneration = 0;
const wchar_t kAppliedThemeGenerationProperty[] = L"FBE.AppliedThemeGeneration";
const wchar_t kNativeFileDialogProperty[] = L"FBE.NativeFileDialog";
const wchar_t kOwnedWindowProperty[] = L"FBE.OwnedWindow";
const wchar_t kButtonCustomDrawProperty[] = L"FBE.ButtonCustomDraw";
const UINT kApplyNewThemeChild = WM_APP + 0x147;
DWORD g_paletteGeneration = 1;
ThemeManager::ApplyDiagnostics g_applyDiagnostics = {};
bool g_recordApplyDiagnostics = false;
thread_local std::set<HWND> g_windowsBeingThemed;
std::array<COLORREF, 9> g_systemPalette = {};
bool g_systemPaletteKnown = false;

std::array<COLORREF, 9> SampleSystemPalette()
{
	return { ::GetSysColor(COLOR_WINDOW), ::GetSysColor(COLOR_BTNFACE), ::GetSysColor(COLOR_WINDOWTEXT),
		::GetSysColor(COLOR_BTNTEXT), ::GetSysColor(COLOR_GRAYTEXT), ::GetSysColor(COLOR_HIGHLIGHT),
		::GetSysColor(COLOR_HIGHLIGHTTEXT), ::GetSysColor(COLOR_3DSHADOW),
		::GetSysColor(COLOR_3DLIGHT) };
}

bool UpdateSystemPalette()
{
	const std::array<COLORREF, 9> current = SampleSystemPalette();
	const bool changed = !g_systemPaletteKnown || current != g_systemPalette;
	g_systemPalette = current;
	g_systemPaletteKnown = true;
	return changed;
}

DWORD WindowsBuildNumber()
{
	// A test-only legacy platform probe keeps all dark-mode API paths disabled.
	static const bool legacyProbe = RuntimeTests::IsScenario(L"interface-legacy-platform-runtime");
	if(legacyProbe) return 0;
	static const DWORD build = []() -> DWORD
	{
		HMODULE ntdll = ::GetModuleHandleW(L"ntdll.dll");
		if(ntdll == NULL) return 0;
		typedef LONG (WINAPI* RtlGetVersionFn)(OSVERSIONINFOW*);
		RtlGetVersionFn getVersion = reinterpret_cast<RtlGetVersionFn>(::GetProcAddress(ntdll, "RtlGetVersion"));
		if(getVersion == NULL) return 0;
		OSVERSIONINFOW version = {}; version.dwOSVersionInfoSize = sizeof(version);
		return getVersion(&version) == 0 && version.dwMajorVersion >= 10 ? version.dwBuildNumber : 0;
	}();
	return build;
}

bool SupportsDarkMode() { return WindowsBuildNumber() >= 17763; }

HANDLE AppliedThemeGeneration() { return reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(g_paletteGeneration)); }

void AdvanceThemeGeneration()
{
	if(++g_paletteGeneration == 0) ++g_paletteGeneration;
}

// Keep coloured artwork intact. Only nearly monochrome, predominantly dark
// glyphs need a lighter foreground on the native dark-menu surface.
void AdaptNativeMenuGlyph(HBITMAP bitmap, UINT command)
{
	if(!ThemeManager::IsDark() || ThemeManager::IsHighContrast()) return;
	if(command == ID_STYLE_SUBTITLE) { ThemeManager::AdaptSubtitleGlyph(bitmap); return; }
	DIBSECTION section = {};
	if(::GetObject(bitmap, sizeof(section), &section) != sizeof(section) || !section.dsBm.bmBits || section.dsBm.bmBitsPixel != 32) return;
	DWORD* pixels = static_cast<DWORD*>(section.dsBm.bmBits);
	const int count = section.dsBm.bmWidth * abs(section.dsBmih.biHeight);
	int visible = 0, dark = 0; bool coloured = false; unsigned peak = 0, hueMask = 0;
	for(int i = 0; i < count; ++i) {
		const DWORD p = pixels[i], a = p >> 24;
		if(!a) continue;
		const unsigned r = ((p >> 16) & 255) * 255 / a, g = ((p >> 8) & 255) * 255 / a, b = (p & 255) * 255 / a;
		const unsigned high = (std::max)({r,g,b}), low = (std::min)({r,g,b});
		if(high - low > 12) {
			coloured = true;
			if(r == high) hueMask |= 1;
			if(g == high) hueMask |= 2;
			if(b == high) hueMask |= 4;
		}
		peak = (std::max)(peak, high);
		++visible; if(high < 96) ++dark;
	}
	if(!visible || dark * 4 < visible * 3) return;
	if(coloured) {
		// A dark single-colour mark (for example the green subtitle glyph)
		// is brightened without replacing its hue. Keep brighter artwork intact.
		if(peak >= 128 || (hueMask & (hueMask - 1)) != 0) return;
		for(int i = 0; i < count; ++i) {
			const DWORD p = pixels[i], a = p >> 24;
			const DWORD r = (std::min)(a, ((p >> 16) & 255) * 2), g = (std::min)(a, ((p >> 8) & 255) * 2), b = (std::min)(a, (p & 255) * 2);
			pixels[i] = (a << 24) | (r << 16) | (g << 8) | b;
		}
		return;
	}
	const COLORREF foreground = ThemeManager::TextColor();
	for(int i = 0; i < count; ++i) {
		const DWORD a = pixels[i] >> 24;
		pixels[i] = (a << 24) | ((GetRValue(foreground) * a / 255) << 16) |
			((GetGValue(foreground) * a / 255) << 8) | (GetBValue(foreground) * a / 255);
	}
}

HBITMAP CopyNativeMenuBitmapTopDown(HBITMAP bitmap, int size)
{
	HDC dc = ::CreateCompatibleDC(NULL);
	if(!dc) return NULL;
	BITMAPINFO info = {};
	info.bmiHeader.biSize = sizeof(info.bmiHeader);
	info.bmiHeader.biWidth = size;
	info.bmiHeader.biHeight = -size;
	info.bmiHeader.biPlanes = 1;
	info.bmiHeader.biBitCount = 32;
	void* pixels = NULL;
	HBITMAP copy = ::CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, NULL, 0);
	if(copy && (!pixels || ::GetDIBits(dc, bitmap, 0, size, pixels, &info, DIB_RGB_COLORS) != size)) {
		::DeleteObject(copy);
		copy = NULL;
	}
	::DeleteDC(dc);
	return copy;
}

// Native MIIM_BITMAP state must not escape into WTL's legacy MIIM_TYPE
// owner-draw conversion (the editor deliberately disables Vista menus).
class ScopedNativeMenuBitmaps
{
	struct Saved { HMENU menu; UINT command; HBITMAP bitmap, applied; ULONGLONG generation; };
	std::vector<Saved> m_saved;
public:
	void Apply(HMENU menu, int targetSize, bool manualScale)
	{
		if(menu == NULL) return;
		for(int index = 0; index < ::GetMenuItemCount(menu); ++index)
		{
			// GetMenuItemID returns -1 for popup items even when MIIM_ID was
			// assigned (script folders use exactly that representation).
			MENUITEMINFO info = {}; info.cbSize = sizeof(info); info.fMask = MIIM_ID | MIIM_BITMAP | MIIM_FTYPE;
			if(!::GetMenuItemInfo(menu, index, TRUE, &info)) continue;
			const UINT command = info.wID;
			const auto bitmap = g_nativeMenuBitmaps.find(command);
			if(bitmap != g_nativeMenuBitmaps.end() && (!bitmap->second.darkOnly || (!ThemeManager::IsHighContrast() && (manualScale || ThemeManager::IsDark()))))
			{
				if(!(info.fType & MFT_OWNERDRAW))
				{
					// A script refresh can destroy the caller-owned source while a
					// popup is running. Keep the displayed pixels alive independently.
					CBitmap copy;
					DIBSECTION source = {};
					if((manualScale || ThemeManager::UsesPaletteSurface()) && ::GetObject(bitmap->second.image, sizeof(source), &source) == sizeof(source) &&
						source.dsBm.bmBitsPixel == 32 && source.dsBm.bmWidth > 0 && source.dsBm.bmWidth <= 256 &&
						source.dsBm.bmWidth == abs(source.dsBmih.biHeight) && source.dsBm.bmWidth != targetSize) {
						const int width = source.dsBm.bmWidth;
						const bool thinGlyph = command == ID_STYLE_SUBTITLE || command == ID_EDIT_ADD_TITLE;
						if(bitmap->second.preserveColors || thinGlyph) {
							const HBITMAP image = CopyNativeMenuBitmapTopDown(bitmap->second.image, width);
							copy.Attach(ToolbarBitmapScaling::ScaleHighResolutionAlphaBitmap(image, width, targetSize, thinGlyph));
						} else {
							std::vector<BYTE> mask(static_cast<size_t>(((width + 15) / 16) * 2) * width, 0);
							CBitmap mono(::CreateBitmap(width, width, 1, 1, mask.data()));
							ICONINFO iconInfo = {}; iconInfo.fIcon = TRUE; iconInfo.hbmColor = bitmap->second.image; iconInfo.hbmMask = mono;
							HICON icon = mono.IsNull() ? NULL : ::CreateIconIndirect(&iconInfo);
							if(icon) { copy.Attach(FbeScripts::Detail::CreateMenuBitmap(icon, targetSize)); ::DestroyIcon(icon); }
						}
					}
					if(copy.IsNull()) copy.Attach(static_cast<HBITMAP>(::CopyImage(bitmap->second.image, IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION)));
					if(copy.IsNull()) continue;
					if(!bitmap->second.preserveColors) AdaptNativeMenuGlyph(copy, command);
					m_saved.push_back({menu, command, info.hbmpItem, copy, g_nativeMenuGeneration});
					info.fMask = MIIM_BITMAP; info.hbmpItem = copy.Detach();
					::SetMenuItemInfo(menu, index, TRUE, &info);
				}
			}
			Apply(::GetSubMenu(menu, index), targetSize, manualScale);
		}
	}
	~ScopedNativeMenuBitmaps()
	{
		for(const auto& saved : m_saved)
		{
			// A callback may rebuild a submenu or replace an item's bitmap.
			MENUITEMINFO info = {}; info.cbSize = sizeof(info); info.fMask = MIIM_BITMAP | MIIM_ID;
			int position = -1;
			if(::IsMenu(saved.menu)) {
				const int count = ::GetMenuItemCount(saved.menu);
				for(int index = 0; index < count; ++index) {
					if(::GetMenuItemInfo(saved.menu, index, TRUE, &info) &&
						info.wID == saved.command && info.hbmpItem == saved.applied) { position = index; break; }
				}
			}
			if(position >= 0)
			{
				const INT_PTR value = reinterpret_cast<INT_PTR>(saved.bitmap);
				const bool predefined = value >= -1 && value <= reinterpret_cast<INT_PTR>(HBMMENU_POPUP_MINIMIZE);
				const bool alive = predefined || (saved.generation == g_nativeMenuGeneration && ::GetObjectType(saved.bitmap) == OBJ_BITMAP);
				info.fMask = MIIM_BITMAP; info.hbmpItem = alive ? saved.bitmap : NULL;
				::SetMenuItemInfo(saved.menu, position, TRUE, &info);
			}
			::DeleteObject(saved.applied);
		}
	}
};

bool IsHighContrastEnabled()
{
	// Test only: exercise palette transitions without changing the user's Windows theme.
	static const bool controlled = RuntimeTests::IsScenario(L"interface-high-contrast-runtime") ||
		RuntimeTests::IsScenario(L"fb2-file-icons-runtime");
	if(controlled) {
		wchar_t forced[2] = {};
		if(::GetEnvironmentVariableW(L"FBE_NEXT_TEST_FORCE_HIGH_CONTRAST", forced, _countof(forced)) == 1 &&
			(forced[0] == L'0' || forced[0] == L'1')) return forced[0] == L'1';
	}
	HIGHCONTRAST highContrast = {}; highContrast.cbSize = sizeof(highContrast);
	return ::SystemParametersInfo(SPI_GETHIGHCONTRAST, sizeof(highContrast), &highContrast, 0) &&
		(highContrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
}

bool ReadAppsUseLightTheme()
{
	static const bool controlled = RuntimeTests::IsScenario(L"custom-palette-manage");
	if(controlled) {
		wchar_t forced[2] = {};
		if(::GetEnvironmentVariableW(L"FBE_NEXT_TEST_FORCE_DARK_VARIANT", forced, _countof(forced)) == 1 &&
			(forced[0] == L'0' || forced[0] == L'1')) return forced[0] == L'1';
	}
	DWORD value = 1, valueSize = sizeof(value);
	const LONG result = ::RegGetValueW(HKEY_CURRENT_USER,
		L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
		L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &value, &valueSize);
	return result == ERROR_SUCCESS && value == 0;
}

void RebuildBrushes()
{
	if(g_windowBrush) ::DeleteObject(g_windowBrush);
	if(g_controlBrush) ::DeleteObject(g_controlBrush);
	for(int i = 0; i < THEME_COLOR_COUNT; ++i) if(g_brushes[i]) { ::DeleteObject(g_brushes[i]); g_brushes[i] = NULL; }
	g_windowBrush = ::CreateSolidBrush(ThemeManager::WindowColor());
	g_controlBrush = ::CreateSolidBrush(ThemeManager::ControlColor());
	for(int i = 0; i < THEME_COLOR_COUNT; ++i)
		g_brushes[i] = ::CreateSolidBrush(ThemeManager::Color(static_cast<ThemeColorRole>(i)));
}

typedef HRESULT (WINAPI* DwmSetWindowAttributeFn)(HWND, DWORD, LPCVOID, DWORD);
typedef int (WINAPI* SetPreferredAppModeFn)(int);
typedef BOOL (WINAPI* AllowDarkModeForAppFn)(BOOL);
typedef void (WINAPI* FlushMenuThemesFn)();
typedef BOOL (WINAPI* AdjustWindowRectExForDpiFn)(LPRECT, DWORD, BOOL, DWORD, UINT);

// AdjustWindowRectExForDpi is a Windows 10 API. Resolve it at runtime so the
// editor continues to start on Windows 7, where the classic calculation is
// still the best available approximation.
bool AdjustWindowRectForDpi(RECT* rect, DWORD style, DWORD exStyle, UINT dpi)
{
	HMODULE user32 = ::GetModuleHandleW(L"user32.dll");
	AdjustWindowRectExForDpiFn adjustForDpi = user32 != NULL ?
		reinterpret_cast<AdjustWindowRectExForDpiFn>(::GetProcAddress(user32, "AdjustWindowRectExForDpi")) : NULL;
	if(adjustForDpi != NULL && adjustForDpi(rect, style, FALSE, exStyle, dpi)) return true;
	return ::AdjustWindowRectEx(rect, style, FALSE, exStyle) != FALSE;
}

const UINT_PTR kThemeControlSubclassId = 0x46424554; // "FBET"
const wchar_t kHeaderThemeStateProperty[] = L"FBE.HeaderThemeState";
const wchar_t kPaletteComboOwnerProperty[] = L"FBE.PaletteComboOwner";

struct HeaderThemeState
{
	int hotItem = -1;
	int pressedItem = -1;
	bool trackingMouse = false;
};

bool IsClass(HWND window, LPCWSTR className)
{
	wchar_t actual[64] = {};
	return ::GetClassNameW(window, actual, _countof(actual)) && ::lstrcmpiW(actual, className) == 0;
}

bool IsNativeFileDialogWindow(HWND window)
{
	if(::GetPropW(::GetAncestor(window, GA_ROOT), kOwnedWindowProperty)) return false;
	for(HWND parent = window; parent; parent = ::GetParent(parent)) {
		if(::GetPropW(parent, kOwnedWindowProperty)) return false;
		if(::GetPropW(parent, kNativeFileDialogProperty)) return true;
	}
	const HWND dialog = ModernFileDialog::DialogWindowOnThread();
	return dialog && (window == dialog || ::IsChild(dialog, window));
}

void ApplyPreferredAppMode(bool dark, bool highContrast);

bool IsGroupBox(HWND window)
{
	return IsClass(window, L"Button") &&
		((::GetWindowLongPtrW(window, GWL_STYLE) & BS_TYPEMASK) == BS_GROUPBOX);
}

bool IsRadioButton(HWND window)
{
	if(!IsClass(window, L"Button")) return false;
	const LONG_PTR type = ::GetWindowLongPtrW(window, GWL_STYLE) & BS_TYPEMASK;
	return type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON;
}

bool IsCheckBox(HWND window)
{
	if(!IsClass(window, L"Button")) return false;
	const LONG_PTR type = ::GetWindowLongPtrW(window, GWL_STYLE) & BS_TYPEMASK;
	return type == BS_CHECKBOX || type == BS_AUTOCHECKBOX || type == BS_3STATE || type == BS_AUTO3STATE;
}

bool IsPalettePushButton(HWND window)
{
	if(!IsClass(window, L"Button") || ::GetPropW(window, kButtonCustomDrawProperty)) return false;
	const LONG_PTR style = ::GetWindowLongPtrW(window, GWL_STYLE);
	const LONG_PTR type = style & BS_TYPEMASK;
	return (type == BS_PUSHBUTTON || type == BS_DEFPUSHBUTTON) && !(style & (BS_BITMAP | BS_ICON));
}

bool HasClientEdge(HWND window)
{
	return (::GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_CLIENTEDGE) != 0;
}

void PaintDarkClientEdge(HWND window)
{
	HDC dc = ::GetWindowDC(window);
	if(!dc) return;
	RECT rect = {}; ::GetWindowRect(window, &rect);
	::OffsetRect(&rect, -rect.left, -rect.top);
	const int edge = (std::max)(1, ::GetSystemMetrics(SM_CXEDGE));
	for(int index = 0; index < edge; ++index)
	{
		::FrameRect(dc, &rect, ThemeManager::Brush(THEME_COLOR_BORDER));
		::InflateRect(&rect, -1, -1);
	}
	::ReleaseDC(window, dc);
}

bool UsesClassicSurfacePalette(HWND window)
{
	// Explorer visual styles ignore the colours set through the common-control
	// messages for rebar/toolbar/status surfaces. Disable them only for these
	// surfaces when an FBE palette is active; ordinary controls keep native rendering.
	return IsClass(window, TOOLBARCLASSNAMEW) || IsClass(window, REBARCLASSNAMEW) ||
		IsClass(window, STATUSCLASSNAMEW);
}

bool IsComboBox(HWND window)
{
	return IsClass(window, WC_COMBOBOXW) || IsClass(window, WC_COMBOBOXEXW);
}

bool IsEditableComboInput(HWND control, UINT message)
{
	if(control == NULL) return message == WM_CTLCOLOREDIT;
	if(message == WM_CTLCOLOREDIT)
		return (::GetWindowLongPtrW(control, GWL_STYLE) & ES_READONLY) == 0;
	if(message != WM_CTLCOLORLISTBOX) return false;
	const HWND combo = ::GetParent(control);
	if(!IsComboBox(combo)) return false;
	return (::GetWindowLongPtrW(combo, GWL_STYLE) & CBS_DROPDOWNLIST) != CBS_DROPDOWNLIST;
}

bool IsPaletteControlEnabled(HWND control)
{
	if(control == NULL || ::IsWindowEnabled(control) == FALSE) return false;
	const HWND combo = ::GetParent(control);
	return !IsComboBox(combo) || ::IsWindowEnabled(combo) != FALSE;
}
bool IsComboDropList(HWND window)
{
	// The list opened by a ComboBox is a top-level popup with this private
	// common-control class. It is not included in EnumChildWindows, so it must
	// be themed when CBN_DROPDOWN tells us that it has been created.
	return IsClass(window, L"ComboLBox");
}

bool IsHeader(HWND window)
{
	return IsClass(window, WC_HEADERW);
}

void ApplyComboDropListTheme(HWND combo)
{
	COMBOBOXINFO info = {}; info.cbSize = sizeof(info);
	if(::GetComboBoxInfo(combo, &info) && ::IsWindow(info.hwndList)) {
		::SetPropW(info.hwndList, kPaletteComboOwnerProperty, combo);
		ThemeManager::ApplyToWindow(info.hwndList);
	}
}

HeaderThemeState* HeaderState(HWND window)
{
	HeaderThemeState* state = reinterpret_cast<HeaderThemeState*>(::GetPropW(window, kHeaderThemeStateProperty));
	if(!state)
	{
		state = new HeaderThemeState;
		::SetPropW(window, kHeaderThemeStateProperty, state);
	}
	return state;
}

int HeaderItemAt(HWND window, LPARAM lParam)
{
	HDHITTESTINFO hit = {};
	hit.pt.x = GET_X_LPARAM(lParam); hit.pt.y = GET_Y_LPARAM(lParam);
	return static_cast<int>(::SendMessage(window, HDM_HITTEST, 0, reinterpret_cast<LPARAM>(&hit)));
}

void InvalidateHeaderItem(HWND window, int item)
{
	if(item < 0) return;
	RECT rect = {};
	if(::SendMessage(window, HDM_GETITEMRECT, item, reinterpret_cast<LPARAM>(&rect)))
		::InvalidateRect(window, &rect, FALSE);
}

void PaintDarkHeader(HWND window, HeaderThemeState& state)
{
	PAINTSTRUCT paint = {};
	HDC dc = ::BeginPaint(window, &paint);
	RECT client = {}; ::GetClientRect(window, &client);
	::FillRect(dc, &client, ThemeManager::ControlBrush());
	HFONT font = reinterpret_cast<HFONT>(::SendMessage(window, WM_GETFONT, 0, 0));
	HGDIOBJ oldFont = font ? ::SelectObject(dc, font) : NULL;
	const int itemCount = static_cast<int>(::SendMessage(window, HDM_GETITEMCOUNT, 0, 0));
	for(int item = 0; item < itemCount; ++item)
	{
		RECT rect = {};
		if(!::SendMessage(window, HDM_GETITEMRECT, item, reinterpret_cast<LPARAM>(&rect))) continue;
		const ThemeColorRole surface = item == state.pressedItem ? THEME_COLOR_PRESSED :
			item == state.hotItem ? THEME_COLOR_HOVER : THEME_COLOR_CONTROL;
		::FillRect(dc, &rect, ThemeManager::Brush(surface));

		wchar_t text[512] = {};
		HDITEM headerItem = {}; headerItem.mask = HDI_TEXT | HDI_FORMAT;
		headerItem.pszText = text; headerItem.cchTextMax = _countof(text);
		::SendMessage(window, HDM_GETITEM, item, reinterpret_cast<LPARAM>(&headerItem));
		RECT textRect = rect; textRect.left += 8; textRect.right -= 8;
		const bool sorted = (headerItem.fmt & (HDF_SORTUP | HDF_SORTDOWN)) != 0;
		if(sorted) textRect.right -= 12;
		UINT flags = DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX;
		if((headerItem.fmt & HDF_JUSTIFYMASK) == HDF_RIGHT) flags |= DT_RIGHT;
		else if((headerItem.fmt & HDF_JUSTIFYMASK) == HDF_CENTER) flags |= DT_CENTER;
		else flags |= DT_LEFT;
		::SetBkMode(dc, TRANSPARENT);
		::SetTextColor(dc, ::IsWindowEnabled(window) ? ThemeManager::TextColor() : ThemeManager::DisabledTextColor());
		::DrawTextW(dc, text, -1, &textRect, flags);

		if(sorted)
		{
			const LONG middle = rect.top + (rect.bottom - rect.top) / 2;
			const LONG right = rect.right - 7;
			POINT triangle[3] = {};
			if(headerItem.fmt & HDF_SORTUP) { triangle[0] = { right - 5, middle + 3 }; triangle[1] = { right + 1, middle + 3 }; triangle[2] = { right - 2, middle - 3 }; }
			else { triangle[0] = { right - 5, middle - 3 }; triangle[1] = { right + 1, middle - 3 }; triangle[2] = { right - 2, middle + 3 }; }
			HBRUSH arrow = ::CreateSolidBrush(ThemeManager::SecondaryTextColor());
			HGDIOBJ oldBrush = ::SelectObject(dc, arrow); HGDIOBJ oldPen = ::SelectObject(dc, ::GetStockObject(NULL_PEN));
			::Polygon(dc, triangle, _countof(triangle));
			::SelectObject(dc, oldPen); ::SelectObject(dc, oldBrush); ::DeleteObject(arrow);
		}

		RECT separator = rect; separator.left = separator.right - 1;
		::FillRect(dc, &separator, ThemeManager::Brush(THEME_COLOR_SEPARATOR));
	}
	if(oldFont) ::SelectObject(dc, oldFont);
	::EndPaint(window, &paint);
}

LRESULT HandleDarkHeaderMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	HeaderThemeState* state = HeaderState(window);
	switch(message)
	{
	case WM_MOUSEMOVE:
		{
			const int item = HeaderItemAt(window, lParam);
			if(item != state->hotItem) { InvalidateHeaderItem(window, state->hotItem); state->hotItem = item; InvalidateHeaderItem(window, state->hotItem); }
			if(!state->trackingMouse) { TRACKMOUSEEVENT tracking = { sizeof(tracking), TME_LEAVE, window, 0 }; ::TrackMouseEvent(&tracking); state->trackingMouse = true; }
		}
		break;
	case WM_MOUSELEAVE:
		state->trackingMouse = false; InvalidateHeaderItem(window, state->hotItem); state->hotItem = -1;
		break;
	case WM_LBUTTONDOWN:
		state->pressedItem = HeaderItemAt(window, lParam); InvalidateHeaderItem(window, state->pressedItem);
		break;
	case WM_LBUTTONUP:
	case WM_CANCELMODE:
		InvalidateHeaderItem(window, state->pressedItem); state->pressedItem = -1;
		break;
	case WM_PAINT:
		PaintDarkHeader(window, *state); return 0;
	case WM_THEMECHANGED:
		::InvalidateRect(window, NULL, TRUE);
		break;
	}
	return ::DefSubclassProc(window, message, wParam, lParam);
}

void PaintDarkGroupBoxContent(HWND window, HDC dc)
{
	RECT client = {}; ::GetClientRect(window, &client);
	// Dialog group boxes and the controls inside their borders are siblings.
	// Do not erase those controls when a frame receives its own WM_PAINT.
	const int saved = ::SaveDC(dc);
	HWND parent = ::GetParent(window);
	for(HWND sibling = parent ? ::GetWindow(parent, GW_CHILD) : NULL; sibling; sibling = ::GetWindow(sibling, GW_HWNDNEXT)) {
		if(sibling == window || !(::GetWindowLongPtrW(sibling, GWL_STYLE) & WS_VISIBLE) || IsGroupBox(sibling)) continue;
		RECT bounds = {}, overlap = {};
		if(!::GetWindowRect(sibling, &bounds)) continue;
		::MapWindowPoints(NULL, window, reinterpret_cast<POINT*>(&bounds), 2);
		if(::IntersectRect(&overlap, &client, &bounds)) {
			::ExcludeClipRect(dc, overlap.left, overlap.top, overlap.right, overlap.bottom);
		}
	}
	::FillRect(dc, &client, ThemeManager::WindowBrush());

	wchar_t caption[256] = {};
	::GetWindowTextW(window, caption, _countof(caption));
	HFONT font = reinterpret_cast<HFONT>(::SendMessage(window, WM_GETFONT, 0, 0));
	HGDIOBJ oldFont = font ? ::SelectObject(dc, font) : NULL;
	SIZE textSize = {};
	::GetTextExtentPoint32W(dc, caption, ::lstrlenW(caption), &textSize);

	RECT border = client;
	border.top += (textSize.cy + 1) / 2;
	::FrameRect(dc, &border, ThemeManager::Brush(THEME_COLOR_BORDER));
	RECT captionRect = { 8, 0, (std::min)(client.right - 2, 12 + textSize.cx), textSize.cy };
	::FillRect(dc, &captionRect, ThemeManager::WindowBrush());
	::SetBkMode(dc, TRANSPARENT);
	::SetTextColor(dc, ::IsWindowEnabled(window) ? ThemeManager::TextColor() : ThemeManager::DisabledTextColor());
	::DrawTextW(dc, caption, -1, &captionRect, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
	if(oldFont) ::SelectObject(dc, oldFont);
	if(saved) ::RestoreDC(dc, saved);
}

void PaintDarkGroupBox(HWND window)
{
	PAINTSTRUCT paint = {}; HDC dc = ::BeginPaint(window, &paint);
	if(dc) PaintDarkGroupBoxContent(window, dc);
	::EndPaint(window, &paint);
}

void PaintPaletteTabs(HWND window, HDC dc)
{
	RECT client = {}; ::GetClientRect(window, &client);
	::FillRect(dc, &client, ThemeManager::ControlBrush());
	RECT pane = client; TabCtrl_AdjustRect(window, FALSE, &pane);
	::InflateRect(&pane, 1, 1);
	::FillRect(dc, &pane, ThemeManager::WindowBrush());
	::FrameRect(dc, &pane, ThemeManager::Brush(THEME_COLOR_BORDER));
	HGDIOBJ oldFont = ::SelectObject(dc, reinterpret_cast<HGDIOBJ>(::SendMessageW(window, WM_GETFONT, 0, 0)));
	::SetBkMode(dc, TRANSPARENT); ::SetTextColor(dc, ThemeManager::TextColor());
	const int selected = TabCtrl_GetCurSel(window);
	for(int index = 0; index < TabCtrl_GetItemCount(window); ++index) {
		RECT item = {}; TabCtrl_GetItemRect(window, index, &item);
		::FillRect(dc, &item, index == selected ? ThemeManager::WindowBrush() : ThemeManager::ControlBrush());
		::FrameRect(dc, &item, ThemeManager::Brush(THEME_COLOR_BORDER));
		wchar_t text[512] = {}; TCITEMW info = {}; info.mask = TCIF_TEXT; info.pszText = text; info.cchTextMax = _countof(text);
		TabCtrl_GetItem(window, index, &info);
		::DrawTextW(dc, text, -1, &item, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
		if(index == selected) {
			RECT accent = item; accent.top = accent.bottom - (std::max)(1, ::MulDiv(2, UiMetrics::DpiForWindow(window), 96));
			::FillRect(dc, &accent, ThemeManager::Brush(THEME_COLOR_ACCENT));
			if(::GetFocus() == window && !(::SendMessageW(window, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS)) {
				::InflateRect(&item, -3, -3); ::DrawFocusRect(dc, &item);
			}
		}
	}
	if(oldFont) ::SelectObject(dc, oldFont);
}

bool IsDisabledTextLabel(HWND window)
{
    if(!IsClass(window,L"Static")||::IsWindowEnabled(window))return false;
    const LONG_PTR type=::GetWindowLongPtrW(window,GWL_STYLE)&SS_TYPEMASK;
    return type==SS_LEFT||type==SS_CENTER||type==SS_RIGHT||type==SS_SIMPLE||type==SS_LEFTNOWORDWRAP;
}
void PaintDisabledTextLabel(HWND window,HDC dc)
{
    RECT rect={};::GetClientRect(window,&rect);::FillRect(dc,&rect,ThemeManager::WindowBrush());
    const LONG_PTR style=::GetWindowLongPtrW(window,GWL_STYLE),type=style&SS_TYPEMASK;
    UINT flags=type==SS_CENTER?DT_CENTER:type==SS_RIGHT?DT_RIGHT:DT_LEFT;
    flags|=(type==SS_SIMPLE||type==SS_LEFTNOWORDWRAP)?DT_SINGLELINE:DT_WORDBREAK;
    if(style&SS_CENTERIMAGE)flags=(flags&~DT_WORDBREAK)|DT_SINGLELINE|DT_VCENTER;
    if(style&SS_NOPREFIX)flags|=DT_NOPREFIX;
    std::vector<wchar_t> text(static_cast<size_t>(::GetWindowTextLengthW(window))+1);::GetWindowTextW(window,text.data(),static_cast<int>(text.size()));
    HFONT font=reinterpret_cast<HFONT>(::SendMessage(window,WM_GETFONT,0,0));
    HGDIOBJ old=::SelectObject(dc,font?font:UiMetrics::DialogFontForWindow(window));
    const COLORREF previous=::SetTextColor(dc,ThemeManager::DisabledTextColor());const int mode=::SetBkMode(dc,TRANSPARENT);
    ::DrawTextW(dc,text.data(),-1,&rect,flags);::SetBkMode(dc,mode);::SetTextColor(dc,previous);::SelectObject(dc,old);
}

// Paint over the native non-client scrollbar after Windows has laid it out.
// Hit testing, keyboard input and thumb tracking remain with the tree control.
void PaintTreeScrollbars(HWND window)
{
	RECT windowRect = {}; if(!::GetWindowRect(window, &windowRect)) return;
	HDC dc = ::GetWindowDC(window); if(!dc) return;
	for(LONG id : {static_cast<LONG>(OBJID_VSCROLL), static_cast<LONG>(OBJID_HSCROLL)}) {
		SCROLLBARINFO info = {}; info.cbSize = sizeof(info);
		if(!::GetScrollBarInfo(window, id, &info) || (info.rgstate[0] & STATE_SYSTEM_INVISIBLE)) continue;
		RECT bar = info.rcScrollBar; ::OffsetRect(&bar, -windowRect.left, -windowRect.top);
		if(bar.right <= bar.left || bar.bottom <= bar.top) continue;
		::FillRect(dc, &bar, ThemeManager::ControlBrush());
		const bool vertical = id == OBJID_VSCROLL;
		RECT thumb = bar;
		if(vertical) { thumb.top = bar.top + info.xyThumbTop; thumb.bottom = bar.top + info.xyThumbBottom; }
		else { thumb.left = bar.left + info.xyThumbTop; thumb.right = bar.left + info.xyThumbBottom; }
		if(thumb.right > thumb.left && thumb.bottom > thumb.top) {
			::InflateRect(&thumb, -2, -2); ::FillRect(dc, &thumb, ThemeManager::Brush(THEME_COLOR_BORDER));
		}
		const int arrow = info.dxyLineButton, half = 3;
		HBRUSH brush = ::CreateSolidBrush(ThemeManager::TextColor());
		if(brush) {
			HGDIOBJ oldBrush = ::SelectObject(dc, brush), oldPen = ::SelectObject(dc, ::GetStockObject(NULL_PEN));
			for(int end = 0; end < 2; ++end) {
				const int cx = vertical ? (bar.left + bar.right) / 2 : (end ? bar.right - arrow / 2 : bar.left + arrow / 2);
				const int cy = vertical ? (end ? bar.bottom - arrow / 2 : bar.top + arrow / 2) : (bar.top + bar.bottom) / 2;
				POINT points[3];
				if(vertical) { const int d = end ? 1 : -1; points[0] = {cx-half, cy-d}; points[1] = {cx+half, cy-d}; points[2] = {cx, cy+d*2}; }
				else { const int d = end ? 1 : -1; points[0] = {cx-d, cy-half}; points[1] = {cx-d, cy+half}; points[2] = {cx+d*2, cy}; }
				::Polygon(dc, points, 3);
			}
			::SelectObject(dc, oldPen); ::SelectObject(dc, oldBrush); ::DeleteObject(brush);
		}
	}
	::ReleaseDC(window, dc);
}

const wchar_t kPaletteButtonHotProperty[] = L"FBE.PaletteButtonHot";

// Leave input, automatic group selection and accessibility to the native
// button, while drawing the glyph and caption from the active palette.
void PaintPaletteToggle(HWND window, HDC dc)
{
	const int saved = ::SaveDC(dc);
	RECT client = {}; ::GetClientRect(window, &client);
	::FillRect(dc, &client, ThemeManager::WindowBrush());
	const LONG_PTR style = ::GetWindowLongPtrW(window, GWL_STYLE);
	const bool enabled=::IsWindowEnabled(window)!=FALSE, radio=IsRadioButton(window);
	const bool pressed=enabled && (::SendMessageW(window,BM_GETSTATE,0,0)&BST_PUSHED)!=0;
	const bool hot=enabled && ::GetPropW(window,kPaletteButtonHotProperty)!=NULL;
	const bool focused=::GetFocus()==window;
	const UINT dpi = UiMetrics::DpiForWindow(window);
	const int size = (std::min)(static_cast<int>(client.bottom), UiMetrics::ScaleForDpi(13, dpi));
	const bool right = (style & BS_LEFTTEXT) != 0;
	RECT box = {right ? client.right - size : client.left, (client.bottom - size) / 2,
		right ? client.right : client.left + size, (client.bottom + size) / 2};
	const LRESULT checked = ::SendMessageW(window, BM_GETCHECK, 0, 0);
	const ThemeColorRole fill=pressed?THEME_COLOR_PRESSED:hot?THEME_COLOR_HOVER:THEME_COLOR_CONTROL;
	const COLORREF foreground=enabled?ThemeManager::TextColor():ThemeManager::DisabledTextColor();
	if(radio) {
		HPEN pen=::CreatePen(PS_SOLID,1,ThemeManager::Color(focused?THEME_COLOR_FOCUS:THEME_COLOR_BORDER));
		if(pen) { HGDIOBJ oldPen=::SelectObject(dc,pen),oldBrush=::SelectObject(dc,ThemeManager::Brush(fill));
			::Ellipse(dc,box.left,box.top,box.right,box.bottom); ::SelectObject(dc,oldBrush); ::SelectObject(dc,oldPen); ::DeleteObject(pen); }
		if(checked==BST_CHECKED) { HBRUSH dot=::CreateSolidBrush(foreground); if(dot) {
			RECT inner=box; const int inset=(std::max)(2,UiMetrics::ScaleForDpi(4,dpi)); ::InflateRect(&inner,-inset,-inset);
			HGDIOBJ oldPen=::SelectObject(dc,::GetStockObject(NULL_PEN)),oldBrush=::SelectObject(dc,dot); ::Ellipse(dc,inner.left,inner.top,inner.right,inner.bottom);
			::SelectObject(dc,oldBrush); ::SelectObject(dc,oldPen); ::DeleteObject(dot); } }
	} else {
		::FillRect(dc,&box,ThemeManager::Brush(fill)); ::FrameRect(dc,&box,ThemeManager::Brush(focused?THEME_COLOR_FOCUS:THEME_COLOR_BORDER));
		if(checked!=BST_UNCHECKED) {
			HPEN pen=::CreatePen(PS_SOLID,(std::max)(1,UiMetrics::ScaleForDpi(2,dpi)),foreground);
			if(pen) { HGDIOBJ oldPen=::SelectObject(dc,pen); const int left=box.left+UiMetrics::ScaleForDpi(3,dpi), mid=(box.top+box.bottom)/2;
				::MoveToEx(dc,left,mid,NULL);
				if(checked==BST_INDETERMINATE) ::LineTo(dc,box.right-UiMetrics::ScaleForDpi(3,dpi),mid);
				else { ::LineTo(dc,left+UiMetrics::ScaleForDpi(3,dpi),mid+UiMetrics::ScaleForDpi(3,dpi)); ::LineTo(dc,box.right-UiMetrics::ScaleForDpi(2,dpi),box.top+UiMetrics::ScaleForDpi(3,dpi)); }
				::SelectObject(dc,oldPen); ::DeleteObject(pen); }
		}
	}
	RECT text = client; const int gap = UiMetrics::ScaleForDpi(4, dpi);
	if(right) text.right = box.left - gap; else text.left = box.right + gap;
	const int length = ::GetWindowTextLengthW(window);
	std::vector<wchar_t> caption(static_cast<size_t>(length) + 1, 0);
	::GetWindowTextW(window, caption.data(), length + 1);
	HFONT font = reinterpret_cast<HFONT>(::SendMessageW(window, WM_GETFONT, 0, 0));
	HGDIOBJ old = font ? ::SelectObject(dc, font) : NULL;
	::SetBkMode(dc, TRANSPARENT); ::SetTextColor(dc, foreground);
	UINT flags = (style & BS_MULTILINE) ? DT_WORDBREAK : DT_SINGLELINE | DT_VCENTER;
	flags |= right ? DT_RIGHT : DT_LEFT;
	if(::SendMessageW(window, WM_QUERYUISTATE, 0, 0) & UISF_HIDEACCEL) flags |= DT_HIDEPREFIX;
	if(style & BS_MULTILINE) {
		RECT measured = text;
		const int textHeight = ::DrawTextW(dc, caption.data(), length, &measured, flags | DT_CALCRECT);
		if(textHeight > 0 && textHeight < text.bottom - text.top)
			text.top += (text.bottom - text.top - textHeight) / 2;
	}
	::DrawTextW(dc, caption.data(), length, &text, flags);
	if(focused && !(::SendMessageW(window,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS)) { RECT focus=text; ::DrawFocusRect(dc,&focus); }
	if(old) ::SelectObject(dc, old);
	if(saved) ::RestoreDC(dc, saved);
}

void PaintPalettePushButton(HWND window, HDC dc)
{
	const int saved = ::SaveDC(dc); RECT rect = {}; ::GetClientRect(window, &rect);
	const bool enabled = ::IsWindowEnabled(window) != FALSE;
	const bool pressed = enabled && (::SendMessageW(window, BM_GETSTATE, 0, 0) & BST_PUSHED) != 0;
	const bool hot = enabled && ::GetPropW(window, kPaletteButtonHotProperty) != NULL;
	const bool focused = ::GetFocus() == window;
	const ThemeColorRole fill = pressed ? THEME_COLOR_PRESSED : hot ? THEME_COLOR_HOVER : THEME_COLOR_CONTROL;
	::FillRect(dc, &rect, ThemeManager::Brush(fill));
	::FrameRect(dc, &rect, ThemeManager::Brush(focused ? THEME_COLOR_FOCUS : THEME_COLOR_BORDER));
	RECT text = rect; const int inset = UiMetrics::ScaleForDpi(5, UiMetrics::DpiForWindow(window));
	::InflateRect(&text, -inset, -1);
	if(pressed) ::OffsetRect(&text, UiMetrics::ScaleForDpi(1, UiMetrics::DpiForWindow(window)), UiMetrics::ScaleForDpi(1, UiMetrics::DpiForWindow(window)));
	const int length = ::GetWindowTextLengthW(window); std::vector<wchar_t> caption(static_cast<size_t>(length) + 1, 0);
	::GetWindowTextW(window, caption.data(), length + 1);
	HFONT font = reinterpret_cast<HFONT>(::SendMessageW(window, WM_GETFONT, 0, 0));
	HGDIOBJ old = font ? ::SelectObject(dc, font) : NULL;
	::SetBkMode(dc, TRANSPARENT); ::SetTextColor(dc, enabled ? ThemeManager::TextColor() : ThemeManager::DisabledTextColor());
	const LONG_PTR style = ::GetWindowLongPtrW(window, GWL_STYLE);
	UINT flags = DT_CENTER | ((style & BS_MULTILINE) ? DT_WORDBREAK : DT_SINGLELINE | DT_VCENTER);
	if(::SendMessageW(window, WM_QUERYUISTATE, 0, 0) & UISF_HIDEACCEL) flags |= DT_HIDEPREFIX;
	::DrawTextW(dc, caption.data(), length, &text, flags);
	if(focused && !(::SendMessageW(window, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS)) {
		RECT focus = rect; ::InflateRect(&focus, -inset, -inset); ::DrawFocusRect(dc, &focus);
	}
	if(old) ::SelectObject(dc, old); if(saved) ::RestoreDC(dc, saved);
}

const wchar_t kPaletteComboHotProperty[] = L"FBE.PaletteComboHot";
const wchar_t kPaletteSpinHotProperty[] = L"FBE.PaletteSpinHot";
const wchar_t kPaletteSpinPressedProperty[] = L"FBE.PaletteSpinPressed";

int PaletteSpinPart(HWND window,LPARAM point)
{
	RECT client={}; ::GetClientRect(window,&client); POINT pos={GET_X_LPARAM(point),GET_Y_LPARAM(point)};
	if(!::PtInRect(&client,pos)) return 0;
	return (::GetWindowLongPtrW(window,GWL_STYLE)&UDS_HORZ) ? (pos.x<(client.right-client.left)/2?1:2) : (pos.y<(client.bottom-client.top)/2?1:2);
}

void PaintPaletteSpin(HWND window,HDC dc)
{
	const int saved=::SaveDC(dc); RECT client={}; ::GetClientRect(window,&client);
	const bool enabled=::IsWindowEnabled(window)!=FALSE, horizontal=(::GetWindowLongPtrW(window,GWL_STYLE)&UDS_HORZ)!=0;
	const int hot=enabled?static_cast<int>(reinterpret_cast<INT_PTR>(::GetPropW(window,kPaletteSpinHotProperty))):0;
	int pressed=enabled?static_cast<int>(reinterpret_cast<INT_PTR>(::GetPropW(window,kPaletteSpinPressedProperty))):0;
	if(pressed && ::GetCapture()==window && hot!=pressed) pressed=0;
	for(int part=1;part<=2;++part) {
		RECT item=client;
		if(horizontal) { const LONG mid=(client.left+client.right)/2; if(part==1) item.right=mid; else item.left=mid; }
		else { const LONG mid=(client.top+client.bottom)/2; if(part==1) item.bottom=mid; else item.top=mid; }
		::FillRect(dc,&item,ThemeManager::Brush(pressed==part?THEME_COLOR_PRESSED:hot==part?THEME_COLOR_HOVER:THEME_COLOR_CONTROL));
		::FrameRect(dc,&item,ThemeManager::Brush(THEME_COLOR_BORDER));
		const int cx=(item.left+item.right)/2,cy=(item.top+item.bottom)/2;
		const int half=(std::max)(1,(std::min)(UiMetrics::ScaleForDpi(2,UiMetrics::DpiForWindow(window)),static_cast<int>((std::min)(item.right-item.left,item.bottom-item.top)/3)));
		POINT arrow[3]={}; const int direction=part==1?-1:1;
		if(horizontal) { arrow[0]={cx-direction*half,cy-half}; arrow[1]={cx-direction*half,cy+half}; arrow[2]={cx+direction*half,cy}; }
		else { arrow[0]={cx-half,cy-direction*half}; arrow[1]={cx+half,cy-direction*half}; arrow[2]={cx,cy+direction*half}; }
		HBRUSH brush=::CreateSolidBrush(enabled?ThemeManager::TextColor():ThemeManager::DisabledTextColor());
		if(brush) { HGDIOBJ oldBrush=::SelectObject(dc,brush),oldPen=::SelectObject(dc,::GetStockObject(NULL_PEN)); ::Polygon(dc,arrow,_countof(arrow)); ::SelectObject(dc,oldPen); ::SelectObject(dc,oldBrush); ::DeleteObject(brush); }
	}
	if(saved) ::RestoreDC(dc,saved);
}

bool IsPlainDropDownList(HWND window)
{
	if(!IsClass(window, WC_COMBOBOXW) || IsClass(::GetParent(window), TOOLBARCLASSNAMEW)) return false;
	const LONG_PTR style = ::GetWindowLongPtrW(window, GWL_STYLE);
	if((style & 3) != CBS_DROPDOWNLIST) return false;
	if(!(style & (CBS_OWNERDRAWFIXED | CBS_OWNERDRAWVARIABLE))) return true;
	// These two owner-drawn selectors use plain strings in their closed field;
	// only their popup rows need the page's custom group labels and availability.
	const int id = ::GetDlgCtrlID(window);
	return (style & CBS_HASSTRINGS) && (id == IDC_INTERFACE_THEME || id == IDC_INTERFACE_PALETTE ||
		::GetPropW(window, FontPreviewCoverage::ControlProperty));
}

bool HasPlainComboList(HWND window)
{
	if(!IsClass(window, WC_COMBOBOXW) || IsClass(::GetParent(window), TOOLBARCLASSNAMEW)) return false;
	const LONG_PTR style = ::GetWindowLongPtrW(window, GWL_STYLE);
	const LONG_PTR kind = style & 3;
	return (kind == CBS_DROPDOWN || kind == CBS_DROPDOWNLIST) &&
		!(style & (CBS_OWNERDRAWFIXED | CBS_OWNERDRAWVARIABLE));
}

void PaintPaletteDropDownList(HWND window, HDC dc)
{
	const int saved = ::SaveDC(dc); RECT client = {}; ::GetClientRect(window, &client);
	const bool enabled = ::IsWindowEnabled(window) != FALSE, focused = ::GetFocus() == window;
	const bool opened = enabled && ::SendMessageW(window, CB_GETDROPPEDSTATE, 0, 0) != FALSE;
	const bool hot = enabled && ::GetPropW(window, kPaletteComboHotProperty) != NULL;
	const ThemeColorRole fill = opened ? THEME_COLOR_PRESSED : hot ? THEME_COLOR_HOVER : THEME_COLOR_CONTROL;
	::FillRect(dc, &client, ThemeManager::Brush(fill));
	::FrameRect(dc, &client, ThemeManager::Brush(focused ? THEME_COLOR_FOCUS : THEME_COLOR_BORDER));
	COMBOBOXINFO info = {}; info.cbSize = sizeof(info);
	if(::GetComboBoxInfo(window, &info)) {
		const LRESULT selected = ::SendMessageW(window, CB_GETCURSEL, 0, 0);
		if(::GetPropW(window, FontPreviewCoverage::ControlProperty)) {
			const auto id = static_cast<UINT>(::GetDlgCtrlID(window));
			DRAWITEMSTRUCT item = {ODT_COMBOBOX, id, static_cast<UINT>(selected), 0,
				ODS_COMBOBOXEDIT | (enabled ? 0U : ODS_DISABLED), window, dc, info.rcItem, 0};
			::SendMessageW(::GetParent(window), WM_DRAWITEM, id, reinterpret_cast<LPARAM>(&item));
		} else {
			RECT text = info.rcItem; ::InflateRect(&text, -UiMetrics::ScaleForDpi(3, UiMetrics::DpiForWindow(window)), 0);
			const LRESULT length = selected == CB_ERR ? CB_ERR : ::SendMessageW(window, CB_GETLBTEXTLEN, selected, 0);
			if(length >= 0 && length < 32768) {
				std::vector<wchar_t> caption(static_cast<size_t>(length) + 1, 0);
				if(::SendMessageW(window, CB_GETLBTEXT, selected, reinterpret_cast<LPARAM>(caption.data())) != CB_ERR) {
					HFONT font = reinterpret_cast<HFONT>(::SendMessageW(window, WM_GETFONT, 0, 0));
					HGDIOBJ old = font ? ::SelectObject(dc, font) : NULL;
					::SetBkMode(dc, TRANSPARENT); ::SetTextColor(dc, enabled ? ThemeManager::TextColor() : ThemeManager::DisabledTextColor());
					::DrawTextW(dc, caption.data(), static_cast<int>(length), &text, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX | DT_END_ELLIPSIS);
					if(old) ::SelectObject(dc, old);
				}
			}
		}
		if(info.rcButton.right > info.rcButton.left && info.rcButton.bottom > info.rcButton.top) {
			const int x = (info.rcButton.left + info.rcButton.right) / 2, y = (info.rcButton.top + info.rcButton.bottom) / 2;
			const int half = (std::max)(2, UiMetrics::ScaleForDpi(3, UiMetrics::DpiForWindow(window)));
			POINT arrow[] = {{x-half,y-half/2},{x+half,y-half/2},{x,y+half/2+1}};
			HBRUSH brush = ::CreateSolidBrush(enabled ? ThemeManager::TextColor() : ThemeManager::DisabledTextColor());
			if(brush) { HGDIOBJ oldBrush = ::SelectObject(dc, brush), oldPen = ::SelectObject(dc, ::GetStockObject(NULL_PEN));
				::Polygon(dc, arrow, _countof(arrow)); ::SelectObject(dc, oldPen); ::SelectObject(dc, oldBrush); ::DeleteObject(brush); }
		}
		if(focused && !(::SendMessageW(window, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS)) {
			RECT focus = info.rcItem; ::InflateRect(&focus, -2, -2); ::DrawFocusRect(dc, &focus);
		}
	}
	if(saved) ::RestoreDC(dc, saved);
}

bool IsPlainPaletteList(HWND window)
{
	if(!IsClass(window, WC_LISTBOXW) || IsComboBox(::GetParent(window))) return false;
	const LONG_PTR style = ::GetWindowLongPtrW(window, GWL_STYLE);
	return !(style & (LBS_OWNERDRAWFIXED | LBS_OWNERDRAWVARIABLE | LBS_NOSEL));
}

void PaintPaletteListSelection(HWND window, HDC dc)
{
	const int saved = ::SaveDC(dc);
	const LONG_PTR style = ::GetWindowLongPtrW(window, GWL_STYLE);
	const bool multiple = (style & (LBS_MULTIPLESEL | LBS_EXTENDEDSEL)) != 0;
	const LRESULT count = ::SendMessageW(window, LB_GETCOUNT, 0, 0);
	const LRESULT single = multiple ? LB_ERR : ::SendMessageW(window, LB_GETCURSEL, 0, 0);
	const LRESULT caret = ::SendMessageW(window, LB_GETCARETINDEX, 0, 0);
	const int horizontalOffset = ::GetScrollPos(window, SB_HORZ);
	RECT client = {}; ::GetClientRect(window, &client);
	HFONT font = reinterpret_cast<HFONT>(::SendMessageW(window, WM_GETFONT, 0, 0));
	HGDIOBJ previous = font ? ::SelectObject(dc, font) : NULL;
	::SetBkMode(dc, TRANSPARENT); ::SetTextColor(dc, ThemeManager::SelectionTextColor());
	for(LRESULT index = 0; index < count; ++index) {
		if(multiple ? ::SendMessageW(window, LB_GETSEL, index, 0) <= 0 : index != single) continue;
		RECT row = {}, visible = {};
		if(::SendMessageW(window, LB_GETITEMRECT, index, reinterpret_cast<LPARAM>(&row)) == LB_ERR || !::IntersectRect(&visible, &row, &client)) continue;
		const LRESULT length = ::SendMessageW(window, LB_GETTEXTLEN, index, 0);
		if(length < 0 || length >= 32768) continue;
		std::vector<wchar_t> caption(static_cast<size_t>(length) + 1, 0);
		if(::SendMessageW(window, LB_GETTEXT, index, reinterpret_cast<LPARAM>(caption.data())) == LB_ERR) continue;
		::FillRect(dc, &row, ThemeManager::Brush(THEME_COLOR_SELECTION_BACKGROUND));
		const int rowState = ::SaveDC(dc);
		::IntersectClipRect(dc, row.left, row.top, row.right, row.bottom);
		RECT text = row; text.left += UiMetrics::ScaleForDpi(2, UiMetrics::DpiForWindow(window)) - horizontalOffset;
		::DrawTextW(dc, caption.data(), static_cast<int>(length), &text, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
		if(rowState) ::RestoreDC(dc, rowState);
		if(::GetFocus() == window && index == caret && !(::SendMessageW(window, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS)) ::DrawFocusRect(dc, &row);
	}
	if(previous) ::SelectObject(dc, previous); if(saved) ::RestoreDC(dc, saved);
}

void PaintPaletteComboList(HWND window, HWND combo, HDC dc)
{
	const int saved = ::SaveDC(dc); RECT client = {}; ::GetClientRect(window, &client);
	::FillRect(dc, &client, ThemeManager::ControlBrush());
	HFONT font = reinterpret_cast<HFONT>(::SendMessageW(combo, WM_GETFONT, 0, 0));
	HGDIOBJ old = font ? ::SelectObject(dc, font) : NULL;
	::SetBkMode(dc, TRANSPARENT);
	const LRESULT count = ::SendMessageW(window, LB_GETCOUNT, 0, 0);
	const LRESULT selected = ::SendMessageW(window, LB_GETCURSEL, 0, 0);
	const LRESULT top = ::SendMessageW(window, LB_GETTOPINDEX, 0, 0);
	for(LRESULT index = (std::max)(static_cast<LRESULT>(0), top); index < count; ++index) {
		RECT item = {}; if(::SendMessageW(window, LB_GETITEMRECT, index, reinterpret_cast<LPARAM>(&item)) == LB_ERR || item.top >= client.bottom) break;
		if(item.bottom <= client.top) continue;
		const bool active = index == selected;
		::FillRect(dc, &item, ThemeManager::Brush(active ? THEME_COLOR_SELECTION_BACKGROUND : THEME_COLOR_CONTROL));
		const LRESULT length = ::SendMessageW(combo, CB_GETLBTEXTLEN, index, 0);
		if(length < 0 || length >= 32768) continue;
		std::vector<wchar_t> caption(static_cast<size_t>(length) + 1, 0);
		if(::SendMessageW(combo, CB_GETLBTEXT, index, reinterpret_cast<LPARAM>(caption.data())) == CB_ERR) continue;
		::SetTextColor(dc, active ? ThemeManager::SelectionTextColor() : ThemeManager::TextColor());
		item.left += UiMetrics::ScaleForDpi(3, UiMetrics::DpiForWindow(combo));
		::DrawTextW(dc, caption.data(), static_cast<int>(length), &item, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX | DT_END_ELLIPSIS);
	}
	if(old) ::SelectObject(dc, old); if(saved) ::RestoreDC(dc, saved);
}

void PaintPaletteComboButton(HWND window, HDC dc)
{
	COMBOBOXINFO info = {}; info.cbSize = sizeof(info);
	if(!dc || !::GetComboBoxInfo(window, &info) || info.rcButton.right <= info.rcButton.left || info.rcButton.bottom <= info.rcButton.top) return;
	const bool enabled = ::IsWindowEnabled(window) != FALSE;
	const bool opened = enabled && ::SendMessageW(window, CB_GETDROPPEDSTATE, 0, 0) != FALSE;
	const bool hot = enabled && ::GetPropW(window, kPaletteComboHotProperty) != NULL;
	::FillRect(dc, &info.rcButton, ThemeManager::Brush(opened ? THEME_COLOR_PRESSED : hot ? THEME_COLOR_HOVER : THEME_COLOR_CONTROL));
	const int x = (info.rcButton.left + info.rcButton.right) / 2, y = (info.rcButton.top + info.rcButton.bottom) / 2;
	const int half = (std::max)(2, UiMetrics::ScaleForDpi(3, UiMetrics::DpiForWindow(window)));
	POINT arrow[] = {{x-half,y-half/2},{x+half,y-half/2},{x,y+half/2+1}};
	HBRUSH brush = ::CreateSolidBrush(enabled ? ThemeManager::TextColor() : ThemeManager::DisabledTextColor());
	if(brush) {
		HGDIOBJ oldBrush = ::SelectObject(dc, brush), oldPen = ::SelectObject(dc, ::GetStockObject(NULL_PEN));
		::Polygon(dc, arrow, _countof(arrow)); ::SelectObject(dc, oldPen); ::SelectObject(dc, oldBrush); ::DeleteObject(brush);
	}
}

LRESULT CALLBACK ThemeControlSubclassProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR)
{
	if(message == WM_NCDESTROY)
	{
		if(IsHeader(window)) delete reinterpret_cast<HeaderThemeState*>(::RemovePropW(window, kHeaderThemeStateProperty));
		::RemovePropW(window, kPaletteButtonHotProperty);
		::RemovePropW(window, kButtonCustomDrawProperty);
		::RemovePropW(window, kPaletteComboHotProperty);
		::RemovePropW(window, kPaletteComboOwnerProperty);
		::RemovePropW(window, kPaletteSpinHotProperty);
		::RemovePropW(window, kPaletteSpinPressedProperty);
		::RemovePropW(window, kAppliedThemeGenerationProperty);
		::RemoveWindowSubclass(window, ThemeControlSubclassProc, kThemeControlSubclassId);
		return ::DefSubclassProc(window, message, wParam, lParam);
	}
	if(message == ModernFileDialog::ScopeChangedMessage()) {
		ApplyPreferredAppMode(ThemeManager::IsDark(), ThemeManager::IsHighContrast());
		return 1;
	}
	if(IsNativeFileDialogWindow(window)) return ::DefSubclassProc(window, message, wParam, lParam);
	if(IsClass(window, L"Tree") && ThemeManager::UsesPaletteSurface() &&
		(message == WM_NCPAINT || message == WM_PAINT || message == WM_HSCROLL || message == WM_VSCROLL ||
		 message == WM_NCMOUSEMOVE || message == WM_NCLBUTTONUP || (message == WM_MOUSEMOVE && ::GetCapture() == window))) {
		const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam);
		if(::IsWindow(window)) PaintTreeScrollbars(window);
		return result;
	}
	if(message == WM_PARENTNOTIFY && LOWORD(wParam) == WM_CREATE)
	{
		// Child creation can precede WM_CREATE of the child itself. Apply after
		// it has finished initializing, without traversing an already themed tree.
		::PostMessageW(window, kApplyNewThemeChild, 0, lParam);
	}
	if(message == kApplyNewThemeChild)
	{
		HWND child = reinterpret_cast<HWND>(lParam);
		if(::IsWindow(child) && (::GetParent(child) == window ||
			(wParam == 1 && ::GetWindowThreadProcessId(child, NULL) == ::GetCurrentThreadId()))) ThemeManager::ApplyToWindow(child);
		return 0;
	}
	if(IsHighContrastEnabled()) return ::DefSubclassProc(window, message, wParam, lParam);
	if(ThemeManager::UsesPaletteSurface() && IsClass(window,UPDOWN_CLASSW)) {
		if(message==WM_MOUSEMOVE && ::IsWindowEnabled(window)) {
			const int part=PaletteSpinPart(window,lParam), previous=static_cast<int>(reinterpret_cast<INT_PTR>(::GetPropW(window,kPaletteSpinHotProperty)));
			if(part!=previous) { if(part) ::SetPropW(window,kPaletteSpinHotProperty,reinterpret_cast<HANDLE>(static_cast<INT_PTR>(part))); else ::RemovePropW(window,kPaletteSpinHotProperty); ::InvalidateRect(window,NULL,FALSE); }
			TRACKMOUSEEVENT tracking={sizeof(tracking),TME_LEAVE,window,0}; ::TrackMouseEvent(&tracking);
		} else if(message==WM_MOUSELEAVE) { ::RemovePropW(window,kPaletteSpinHotProperty); ::InvalidateRect(window,NULL,FALSE); }
		if(message==WM_ERASEBKGND) return 1;
		if(message==WM_PAINT) { PAINTSTRUCT paint={}; HDC dc=::BeginPaint(window,&paint); if(dc) PaintPaletteSpin(window,dc); ::EndPaint(window,&paint); return 0; }
		if((message==WM_PRINTCLIENT || message==WM_PRINT) && wParam) { PaintPaletteSpin(window,reinterpret_cast<HDC>(wParam)); return 0; }
		if(message==WM_LBUTTONDOWN) { const int part=PaletteSpinPart(window,lParam); if(part) ::SetPropW(window,kPaletteSpinPressedProperty,reinterpret_cast<HANDLE>(static_cast<INT_PTR>(part))); }
		if(message==WM_LBUTTONUP || message==WM_CANCELMODE || message==WM_CAPTURECHANGED || message==WM_ENABLE) ::RemovePropW(window,kPaletteSpinPressedProperty);
		if(message==WM_LBUTTONDOWN || message==WM_LBUTTONUP || message==WM_CANCELMODE || message==WM_CAPTURECHANGED || message==WM_ENABLE) {
			const LRESULT result=::DefSubclassProc(window,message,wParam,lParam); ::InvalidateRect(window,NULL,FALSE); return result;
		}
	}
	if(ThemeManager::UsesPaletteSurface() && IsPalettePushButton(window)) {
		if(message == WM_MOUSEMOVE && ::IsWindowEnabled(window) && !::GetPropW(window, kPaletteButtonHotProperty)) {
			::SetPropW(window, kPaletteButtonHotProperty, reinterpret_cast<HANDLE>(1));
			TRACKMOUSEEVENT tracking = { sizeof(tracking), TME_LEAVE, window, 0 }; ::TrackMouseEvent(&tracking);
			::InvalidateRect(window, NULL, FALSE);
		} else if(message == WM_MOUSELEAVE) {
			::RemovePropW(window, kPaletteButtonHotProperty); ::InvalidateRect(window, NULL, FALSE);
		}
		if(message == WM_ERASEBKGND) return 1;
		if(message == WM_PAINT) {
			PAINTSTRUCT paint = {}; HDC dc = ::BeginPaint(window, &paint);
			if(dc) PaintPalettePushButton(window, dc); ::EndPaint(window, &paint); return 0;
		}
		if((message == WM_PRINTCLIENT || message == WM_PRINT) && wParam) {
			PaintPalettePushButton(window, reinterpret_cast<HDC>(wParam)); return 0;
		}
		if(message == BM_SETSTATE || message == WM_ENABLE || message == WM_SETFOCUS || message == WM_KILLFOCUS || message == WM_UPDATEUISTATE) {
			const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam);
			::InvalidateRect(window, NULL, FALSE); return result;
		}
	}
	HWND paletteCombo = reinterpret_cast<HWND>(::GetPropW(window, kPaletteComboOwnerProperty));
	if(ThemeManager::UsesPaletteSurface() && paletteCombo && ::IsWindow(paletteCombo) && HasPlainComboList(paletteCombo)) {
		if(message == WM_ERASEBKGND) return 1;
		if(message == WM_PAINT) { PAINTSTRUCT paint = {}; HDC dc = ::BeginPaint(window, &paint);
			if(dc) PaintPaletteComboList(window, paletteCombo, dc); ::EndPaint(window, &paint); return 0; }
		if((message == WM_PRINTCLIENT || message == WM_PRINT) && wParam) { PaintPaletteComboList(window, paletteCombo, reinterpret_cast<HDC>(wParam)); return 0; }
	}
	if(ThemeManager::UsesPaletteSurface() && IsPlainPaletteList(window)) {
		if(message == WM_PAINT || ((message == WM_PRINTCLIENT || message == WM_PRINT) && wParam)) {
			const HDC printDc = message == WM_PAINT ? NULL : reinterpret_cast<HDC>(wParam);
			const int printState = printDc ? ::SaveDC(printDc) : 0;
			const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam);
			if(printState) ::RestoreDC(printDc, printState);
			HDC dc = message == WM_PAINT ? ::GetDC(window) : reinterpret_cast<HDC>(wParam);
			if(dc) { PaintPaletteListSelection(window, dc); if(message == WM_PAINT) ::ReleaseDC(window, dc); }
			return result;
		}
		if(message == WM_KEYDOWN || message == WM_LBUTTONDOWN || message == WM_LBUTTONUP || (message == WM_MOUSEMOVE && (wParam & MK_LBUTTON)) ||
			message == WM_VSCROLL || message == WM_HSCROLL || message == WM_MOUSEWHEEL || message == LB_SETCURSEL || message == LB_SETSEL ||
			message == LB_SETCARETINDEX || message == LB_SELITEMRANGE || message == LB_SELITEMRANGEEX || message == WM_SETFOCUS || message == WM_KILLFOCUS) {
			const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam); ::InvalidateRect(window, NULL, FALSE); return result;
		}
	}
	if(ThemeManager::UsesPaletteSurface() && IsPlainDropDownList(window)) {
		if(message == WM_MOUSEMOVE && ::IsWindowEnabled(window) && !::GetPropW(window, kPaletteComboHotProperty)) {
			::SetPropW(window, kPaletteComboHotProperty, reinterpret_cast<HANDLE>(1));
			TRACKMOUSEEVENT tracking = { sizeof(tracking), TME_LEAVE, window, 0 }; ::TrackMouseEvent(&tracking); ::InvalidateRect(window, NULL, FALSE);
		} else if(message == WM_MOUSELEAVE) { ::RemovePropW(window, kPaletteComboHotProperty); ::InvalidateRect(window, NULL, FALSE); }
		if(message == WM_ERASEBKGND) return 1;
		if(message == WM_PAINT) { PAINTSTRUCT paint = {}; HDC dc = ::BeginPaint(window, &paint);
			if(dc) PaintPaletteDropDownList(window, dc); ::EndPaint(window, &paint); return 0; }
		if((message == WM_PRINTCLIENT || message == WM_PRINT) && wParam) { PaintPaletteDropDownList(window, reinterpret_cast<HDC>(wParam)); return 0; }
		if(message == CB_SETCURSEL || message == CB_SHOWDROPDOWN || message == WM_ENABLE || message == WM_SETFOCUS || message == WM_KILLFOCUS || message == WM_UPDATEUISTATE ||
			message == WM_KEYDOWN || message == WM_CHAR || message == WM_MOUSEWHEEL || message == WM_LBUTTONUP) {
			const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam); ::InvalidateRect(window, NULL, FALSE); return result;
		}
	}
	if(ThemeManager::UsesPaletteSurface() && (IsCheckBox(window) || IsRadioButton(window)) &&
		!(::GetWindowLongPtrW(window,GWL_STYLE)&(BS_PUSHLIKE|BS_BITMAP|BS_ICON))) {
		if(message==WM_MOUSEMOVE && ::IsWindowEnabled(window) && !::GetPropW(window,kPaletteButtonHotProperty)) {
			::SetPropW(window,kPaletteButtonHotProperty,reinterpret_cast<HANDLE>(1));
			TRACKMOUSEEVENT tracking={sizeof(tracking),TME_LEAVE,window,0}; ::TrackMouseEvent(&tracking); ::InvalidateRect(window,NULL,FALSE);
		} else if(message==WM_MOUSELEAVE) { ::RemovePropW(window,kPaletteButtonHotProperty); ::InvalidateRect(window,NULL,FALSE); }
		if(message == WM_ERASEBKGND) return 1;
		if(message == WM_PAINT) {
			PAINTSTRUCT paint = {}; HDC dc = ::BeginPaint(window, &paint);
			if(dc) PaintPaletteToggle(window, dc);
			::EndPaint(window, &paint); return 0;
		}
		if((message == WM_PRINTCLIENT || message == WM_PRINT) && wParam) {
			PaintPaletteToggle(window, reinterpret_cast<HDC>(wParam)); return 0;
		}
		if(message==BM_SETCHECK || message==BM_SETSTATE || message==WM_ENABLE || message==WM_SETFOCUS || message==WM_KILLFOCUS || message==WM_UPDATEUISTATE) {
			const LRESULT result=::DefSubclassProc(window,message,wParam,lParam); ::InvalidateRect(window,NULL,FALSE); return result;
		}
	}
	if(ThemeManager::UsesPaletteSurface() && IsComboBox(window) && !IsClass(::GetParent(window), TOOLBARCLASSNAMEW)) {
		if(message == WM_MOUSEMOVE && ::IsWindowEnabled(window) && !::GetPropW(window, kPaletteComboHotProperty)) {
			::SetPropW(window, kPaletteComboHotProperty, reinterpret_cast<HANDLE>(1));
			TRACKMOUSEEVENT tracking = { sizeof(tracking), TME_LEAVE, window, 0 }; ::TrackMouseEvent(&tracking); ::InvalidateRect(window, NULL, FALSE);
		} else if(message == WM_MOUSELEAVE) { ::RemovePropW(window, kPaletteComboHotProperty); ::InvalidateRect(window, NULL, FALSE); }
		if(message == WM_PAINT || ((message == WM_PRINTCLIENT || message == WM_PRINT) && wParam)) {
			const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam);
			HDC dc = message == WM_PAINT ? ::GetDC(window) : reinterpret_cast<HDC>(wParam);
			if(dc) { PaintPaletteComboButton(window, dc); if(message == WM_PAINT) ::ReleaseDC(window, dc); }
			return result;
		}
		if(message == CB_SHOWDROPDOWN || message == WM_ENABLE) {
			const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam); ::InvalidateRect(window, NULL, FALSE); return result;
		}
	}
    // Disabled STATIC uses COLOR_GRAYTEXT instead of the parent's HDC text
    // colour. Paint only text labels, with the semantic disabled foreground.
    if(ThemeManager::UsesPaletteSurface()&&IsDisabledTextLabel(window)) {
        if(message==WM_ERASEBKGND)return 1;
        if(message==WM_PAINT){PAINTSTRUCT paint={};HDC dc=::BeginPaint(window,&paint);PaintDisabledTextLabel(window,dc);::EndPaint(window,&paint);return 0;}
        if((message==WM_PRINTCLIENT||message==WM_PRINT)&&wParam){PaintDisabledTextLabel(window,reinterpret_cast<HDC>(wParam));return 0;}
    }

	if(ThemeManager::IsDark() && IsClass(window, L"FBEImportEPUBOptionsWindow") && message == WM_ERASEBKGND)
	{
		RECT client = {}; ::GetClientRect(window, &client);
		::FillRect(reinterpret_cast<HDC>(wParam), &client, ThemeManager::WindowBrush());
		return 1;
	}
	if(ThemeManager::IsDark() && IsClass(window, WC_TABCONTROLW) &&
		(::GetPropW(window, L"FBE.PluginOptionsTabs") || ::GetPropW(window, L"FBE.ThemeDesignerTabs"))) {
		if(message == WM_ERASEBKGND) return 1;
		if(message == WM_PAINT) { PAINTSTRUCT paint = {}; HDC dc = ::BeginPaint(window, &paint); PaintPaletteTabs(window, dc); ::EndPaint(window, &paint); return 0; }
		if((message == WM_PRINTCLIENT || message == WM_PRINT) && wParam) { PaintPaletteTabs(window, reinterpret_cast<HDC>(wParam)); return 0; }
	}
	if(ThemeManager::IsDark() && HasClientEdge(window) && message == WM_NCPAINT)
	{
		const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam);
		PaintDarkClientEdge(window);
		return result;
	}
	if(ThemeManager::IsDark() && IsHeader(window)) return HandleDarkHeaderMessage(window, message, wParam, lParam);
	if(message == WM_COMMAND && HIWORD(wParam) == CBN_DROPDOWN)
	{
		HWND combo = reinterpret_cast<HWND>(lParam);
		if(IsComboBox(combo)) ApplyComboDropListTheme(combo);
	}
	if(ThemeManager::UsesPaletteSurface() && IsGroupBox(window))
	{
		if(message == WM_ERASEBKGND) return 1;
		if(message == WM_PAINT) { PaintDarkGroupBox(window); return 0; }
		if((message == WM_PRINTCLIENT || message == WM_PRINT) && wParam) { PaintDarkGroupBoxContent(window, reinterpret_cast<HDC>(wParam)); return 0; }
	}
	if(message == WM_CTLCOLORDLG)
	{
		HDC dc = reinterpret_cast<HDC>(wParam);
		::SetBkColor(dc, ThemeManager::WindowColor());
		::SetTextColor(dc, ThemeManager::TextColor());
		return reinterpret_cast<LRESULT>(ThemeManager::WindowBrush());
	}
	if(message == WM_CTLCOLORSTATIC)
	{
		// Labels are normally painted directly on a dialog/panel.  Using the
		// control brush here leaves visible rectangles behind captions in dark
		// dialogs, so keep them on the owning window background.
		HDC dc = reinterpret_cast<HDC>(wParam);
		HWND control = reinterpret_cast<HWND>(lParam);
		const bool enabled = control == NULL || IsPaletteControlEnabled(control);
		::SetTextColor(dc, enabled ? ThemeManager::TextColor() : ThemeManager::DisabledTextColor());
		::SetBkColor(dc, ThemeManager::WindowColor());
		return reinterpret_cast<LRESULT>(ThemeManager::WindowBrush());
	}
	if(message == WM_CTLCOLOREDIT || message == WM_CTLCOLORLISTBOX || message == WM_CTLCOLORBTN)
	{
		HDC dc = reinterpret_cast<HDC>(wParam);
		HWND control = reinterpret_cast<HWND>(lParam);
		const bool enabled = control == NULL || IsPaletteControlEnabled(control);
		const bool input = (enabled && IsEditableComboInput(control, message)) ||
			(message == WM_CTLCOLORBTN && (IsCheckBox(control) || IsRadioButton(control)));
		::SetTextColor(dc, enabled ? ThemeManager::TextColor() : ThemeManager::DisabledTextColor());
		::SetBkColor(dc, input ? ThemeManager::WindowColor() : ThemeManager::ControlColor());
		return reinterpret_cast<LRESULT>(input ? ThemeManager::WindowBrush() : ThemeManager::ControlBrush());
	}
	return ::DefSubclassProc(window, message, wParam, lParam);
}

void ApplyNativeControlPalette(HWND window)
{
	if(IsClass(window, TOOLTIPS_CLASSW)) {
		const bool highContrast = IsHighContrastEnabled();
		const bool dark = ThemeManager::IsDark() && !highContrast;
		::SendMessage(window, TTM_SETTIPBKCOLOR, dark ? ThemeManager::ControlColor() : ::GetSysColor(COLOR_INFOBK), 0);
		::SendMessage(window, TTM_SETTIPTEXTCOLOR, dark ? ThemeManager::TextColor() : ::GetSysColor(COLOR_INFOTEXT), 0);
		return;
	}
	if(IsHighContrastEnabled()) { ThemeManager::RestoreSystemControlColors(window); return; }
	if(IsClass(window, WC_TREEVIEWW))
	{
		::SendMessage(window, TVM_SETBKCOLOR, 0, ThemeManager::WindowColor());
		::SendMessage(window, TVM_SETTEXTCOLOR, 0, ThemeManager::TextColor());
		::SendMessage(window, TVM_SETLINECOLOR, 0, ThemeManager::SeparatorColor());
	}
	else if(IsClass(window, WC_LISTVIEWW))
	{
		::SendMessage(window, LVM_SETBKCOLOR, 0, ThemeManager::WindowColor());
		::SendMessage(window, LVM_SETTEXTBKCOLOR, 0, ThemeManager::WindowColor());
		::SendMessage(window, LVM_SETTEXTCOLOR, 0, ThemeManager::TextColor());
		HWND header = reinterpret_cast<HWND>(::SendMessage(window, LVM_GETHEADER, 0, 0));
		if(::IsWindow(header)) ThemeManager::ApplyToWindow(header);
	}
	else if(IsClass(window, WC_TABCONTROLW))
	{
		::SendMessage(window, CCM_SETBKCOLOR, 0, ThemeManager::ControlColor());
	}
	else if(IsClass(window, TOOLBARCLASSNAMEW))
	{
		COLORSCHEME colours = {};
		colours.dwSize = sizeof(colours);
		colours.clrBtnHighlight = ThemeManager::HoverColor();
		colours.clrBtnShadow = ThemeManager::BorderColor();
		::SendMessage(window, TB_SETCOLORSCHEME, 0, reinterpret_cast<LPARAM>(&colours));
	}
	else if(IsClass(window, L"Edit"))
		::SendMessage(window, EM_SETBKGNDCOLOR, 0, ThemeManager::ControlColor());
	else if(IsClass(window, STATUSCLASSNAMEW))
		::SendMessage(window, SB_SETBKCOLOR, 0, ThemeManager::ControlColor());
	else if(IsClass(window, REBARCLASSNAMEW))
		::SendMessage(window, RB_SETBKCOLOR, 0, ThemeManager::ControlColor());
}

void ApplyPreferredAppMode(bool dark, bool highContrast)
{
	const DWORD build = WindowsBuildNumber();
	if(build < 17763) return;
	// On 1809 ordinal 135 is AllowDarkModeForApp(BOOL); from 1903 onward
	// it is SetPreferredAppMode(enum). Never cast one variant to the other.
	HMODULE uxtheme = ::LoadLibraryW(L"uxtheme.dll");
	if(!uxtheme) return;
	FARPROC ordinal135 = ::GetProcAddress(uxtheme, MAKEINTRESOURCEA(135));
	if(ordinal135 != NULL)
	{
		if(build < 18362)
			reinterpret_cast<AllowDarkModeForAppFn>(ordinal135)(dark && !highContrast && !ModernFileDialog::IsShowingOnCurrentThread() ? TRUE : FALSE);
		else
			reinterpret_cast<SetPreferredAppModeFn>(ordinal135)(highContrast || ModernFileDialog::IsShowingOnCurrentThread() ? 0 /* Default */ :
			(dark ? 2 /* ForceDark */ : 3 /* ForceLight */));
	}
	// Rebuild popup-menu rendering after changing the preferred app mode.  This
	// export is available only on supported Windows 10/11 builds, so resolving
	// it dynamically keeps the Windows 7 path untouched.
	FlushMenuThemesFn flushMenus = reinterpret_cast<FlushMenuThemesFn>(::GetProcAddress(uxtheme, MAKEINTRESOURCEA(136)));
	if(flushMenus) flushMenus();
	::FreeLibrary(uxtheme);
}

void ApplyModernTitleBar(HWND window, bool dark)
{
	const LONG_PTR style = ::GetWindowLongPtrW(window, GWL_STYLE);
	if(!SupportsDarkMode() || (style & WS_CHILD) != 0 || (style & WS_CAPTION) != WS_CAPTION) return;
	// DwmSetWindowAttribute is absent on older Windows and dwmapi.dll need not
	// have been loaded yet.  Resolve it at the point a real top-level HWND is
	// available; this keeps the Windows 7 path harmless and avoids a light
	// non-client frame briefly appearing on modern Windows.
	HMODULE dwmapi = ::LoadLibraryW(L"dwmapi.dll");
	DwmSetWindowAttributeFn setAttribute = dwmapi ? reinterpret_cast<DwmSetWindowAttributeFn>(::GetProcAddress(dwmapi, "DwmSetWindowAttribute")) : NULL;
	if(setAttribute)
	{
		const BOOL enabled = dark ? TRUE : FALSE;
		// 20 is the documented Windows 10 20H1 attribute; 19 is used by 1809.
		if(FAILED(setAttribute(window, 20, &enabled, sizeof(enabled))))
			setAttribute(window, 19, &enabled, sizeof(enabled));

		// These attributes are supported on Windows 11.  Numeric constants keep
		// the v143/Windows 7 SDK baseline intact; unsupported attributes simply
		// fail and leave the system title bar unchanged.
		const DWORD kDwmBorderColor = 34;
		const DWORD kDwmCaptionColor = 35;
		const DWORD kDwmTextColor = 36;
		const COLORREF kDwmDefaultColor = 0xFFFFFFFF;
		const COLORREF caption = dark ? ThemeManager::WindowColor() : kDwmDefaultColor;
		const COLORREF text = dark ? ThemeManager::TextColor() : kDwmDefaultColor;
		const COLORREF border = dark ? ThemeManager::BorderColor() : kDwmDefaultColor;
		setAttribute(window, kDwmCaptionColor, &caption, sizeof(caption));
		setAttribute(window, kDwmTextColor, &text, sizeof(text));
		setAttribute(window, kDwmBorderColor, &border, sizeof(border));
	}
	if(dwmapi) ::FreeLibrary(dwmapi);
}

void ApplyWindowSurface(HWND window)
{
	if(!::IsWindow(window) || IsNativeFileDialogWindow(window)) return;
	if(::GetPropW(window, kAppliedThemeGenerationProperty) == AppliedThemeGeneration())
	{
		if(g_recordApplyDiagnostics) ++g_applyDiagnostics.skipped;
		return;
	}
	if(!g_windowsBeingThemed.insert(window).second)
	{
		if(g_recordApplyDiagnostics) ++g_applyDiagnostics.reentrant;
		return;
	}
	struct ApplyGuard
	{
		HWND window;
		~ApplyGuard() { g_windowsBeingThemed.erase(window); }
	} guard = { window };
	const DWORD userBefore = g_recordApplyDiagnostics ? ::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS) : 0;
	const bool dark = ThemeManager::IsDark() && !IsHighContrastEnabled();
	if(SupportsDarkMode() && (IsClass(window, WC_TREEVIEWW) || IsClass(window, L"Tree") ||
		((::GetWindowLongPtrW(window, GWL_STYLE) & (WS_CHILD | WS_CAPTION)) == WS_CAPTION))) {
	HMODULE uxtheme = ::LoadLibraryW(L"uxtheme.dll");
	if(uxtheme)
	{
		typedef BOOL (WINAPI* AllowDarkModeForWindowFn)(HWND, BOOL);
		AllowDarkModeForWindowFn allow = reinterpret_cast<AllowDarkModeForWindowFn>(::GetProcAddress(uxtheme, MAKEINTRESOURCEA(133)));
		if(allow) allow(window, dark ? TRUE : FALSE);
		::FreeLibrary(uxtheme);
	}
	}
	::SetWindowSubclass(window, ThemeControlSubclassProc, kThemeControlSubclassId, 0);
	if((ThemeManager::UsesPaletteSurface() && UsesClassicSurfacePalette(window)) ||
		(!dark && ThemeManager::UsesPaletteSurface() && IsComboBox(window)) ||
		(dark && (IsRadioButton(window) || IsCheckBox(window))) ||
		(IsClass(window, TOOLTIPS_CLASSW) && (dark || IsHighContrastEnabled())))
		::SetWindowTheme(window, L" ", L" ");
	else if(dark && IsComboBox(window))
		::SetWindowTheme(window, L"DarkMode_CFD", NULL);
	else if(dark && IsComboDropList(window))
		::SetWindowTheme(window, L"DarkMode_Explorer", NULL);
	else
		::SetWindowTheme(window, dark ? L"DarkMode_Explorer" : L"Explorer", NULL);
	// SetWindowTheme sends WM_THEMECHANGED itself; a second synthetic message
	// can cause controls to rebuild their theme resources twice.
	if(!::IsWindow(window)) return;
	const DWORD userAfterTheme = g_recordApplyDiagnostics ? ::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS) : 0;
	ApplyModernTitleBar(window, dark);
	ApplyNativeControlPalette(window);
	const DWORD userAfterPalette = g_recordApplyDiagnostics ? ::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS) : 0;
	::SendMessageW(window, WM_FBE_THEMECHANGED, 0, 0);
	if(!::IsWindow(window)) return;
	const DWORD userAfterFbe = g_recordApplyDiagnostics ? ::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS) : 0;
	::RedrawWindow(window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME);
	const DWORD userAfterRedraw = g_recordApplyDiagnostics ? ::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS) : 0;
	::SetPropW(window, kAppliedThemeGenerationProperty, AppliedThemeGeneration());
	if(g_recordApplyDiagnostics)
	{
		++g_applyDiagnostics.applied;
		g_applyDiagnostics.themeMessageUser += static_cast<int>(userAfterTheme) - static_cast<int>(userBefore);
		g_applyDiagnostics.nativePaletteUser += static_cast<int>(userAfterPalette) - static_cast<int>(userAfterTheme);
		g_applyDiagnostics.fbeMessageUser += static_cast<int>(userAfterFbe) - static_cast<int>(userAfterPalette);
		g_applyDiagnostics.redrawUser += static_cast<int>(userAfterRedraw) - static_cast<int>(userAfterFbe);
	}
}

BOOL CALLBACK ApplyChild(HWND window, LPARAM)
{
	ApplyWindowSurface(window);
	return TRUE;
}

BOOL CALLBACK ApplyThreadWindow(HWND window, LPARAM)
{
	ThemeManager::ApplyToWindow(window);
	return TRUE;
}

LRESULT CALLBACK ThemeCbtHookProc(int code, WPARAM wParam, LPARAM lParam)
{
	if(code == HCBT_CREATEWND && wParam) {
		HWND window = reinterpret_cast<HWND>(wParam);
		const auto* created = reinterpret_cast<const CBT_CREATEWND*>(lParam);
		if(window == ModernFileDialog::DialogWindowOnThread())
			::SetPropW(window, kNativeFileDialogProperty, reinterpret_cast<HANDLE>(1));
		// Tooltip popups never activate and are not descendants of their owner.
		// Defer until WM_CREATE has completed; the EXE hook also sees plugin DLLs.
		if(created && IsClass(window, TOOLTIPS_CLASSW) && !IsNativeFileDialogWindow(window)) {
			HWND owner = created->lpcs->hwndParent;
			if(owner) owner = ::GetAncestor(owner, GA_ROOTOWNER);
			if(owner) ::PostMessageW(owner, kApplyNewThemeChild, 1, reinterpret_cast<LPARAM>(window));
		}
	}
	if(code == HCBT_ACTIVATE && wParam != 0)
	{
		HWND window = reinterpret_cast<HWND>(wParam);
		if(::GetPropW(window, kOwnedWindowProperty)) ::RemovePropW(window, kNativeFileDialogProperty);
		if(IsNativeFileDialogWindow(window))
			::SetPropW(window, kNativeFileDialogProperty, reinterpret_cast<HANDLE>(1));
		else if(::GetPropW(window, kAppliedThemeGenerationProperty) != AppliedThemeGeneration())
			ThemeManager::ApplyToWindow(window);
	}
	return ::CallNextHookEx(g_themeCbtHook, code, wParam, lParam);
}

void EnsureThemeCbtHook()
{
	if(g_themeCbtHook == NULL)
		g_themeCbtHook = ::SetWindowsHookExW(WH_CBT, ThemeCbtHookProc, NULL, ::GetCurrentThreadId());
}
}

namespace ThemeManager
{
namespace {
const wchar_t* const kCustomRoleNames[THEME_COLOR_COUNT] = {
	L"window", L"control", L"text", L"border", L"separator", L"secondaryText", L"disabledText",
	L"selectionBackground", L"selectionText", L"hover", L"pressed", L"focus", L"accent", L"error", L"warning", L"success"
};
bool JsonStringMember(const std::wstring& text, size_t object, const wchar_t* key, std::wstring& value)
{
	size_t position = 0;
	return FbeRuntimeLocalization::JsonFindObjectMember(text, object, key, position) && FbeRuntimeLocalization::JsonParseString(text, position, value);
}
std::wstring EscapePaletteString(const std::wstring& text)
{
	std::wstring escaped;
	for(wchar_t c : text) {
		if(c == L'\\' || c == L'"') { escaped += L'\\'; escaped += c; }
		else if(c < 0x20 || c == 0x7f) {
			wchar_t code[7] = {}; swprintf_s(code, L"\\u%04X", static_cast<unsigned>(c));
			escaped += code;
		}
		else escaped += c;
	}
	return escaped;
}
}

const wchar_t* CustomPaletteRoleId(ThemeColorRole role)
{
	return role >= 0 && role < THEME_COLOR_COUNT ? kCustomRoleNames[role] : L"";
}

bool SupportsAutomaticPaletteColor(ThemeColorRole role)
{
	switch(role) {
	case THEME_COLOR_BORDER:
	case THEME_COLOR_SEPARATOR:
	case THEME_COLOR_SECONDARY_TEXT:
	case THEME_COLOR_DISABLED_TEXT:
	case THEME_COLOR_SELECTION_TEXT:
	case THEME_COLOR_HOVER:
	case THEME_COLOR_PRESSED:
	case THEME_COLOR_FOCUS:
		return true;
	default:
		return false;
	}
}

bool ParseCustomPalette(const std::wstring& json, CustomPalette& result, std::wstring& error)
{
	error.clear();
	if(json.empty() || json.size() > 65536) { error = L"Theme JSON is empty or too large."; return false; }
	// Bound nesting before invoking the shared recursive JSON parser.
	int depth = 0; bool quoted = false, escaped = false;
	for(wchar_t c : json) {
		if(quoted) { if(escaped) escaped = false; else if(c == L'\\') escaped = true; else if(c == L'"') quoted = false; }
		else if(c == L'"') quoted = true;
		else if(c == L'{' || c == L'[') { if(++depth > 64) { error = L"Theme JSON is too deeply nested."; return false; } }
		else if(c == L'}' || c == L']') { if(--depth < 0) { error = L"Invalid theme JSON."; return false; } }
	}
	size_t end = 0, start = 0;
	FbeRuntimeLocalization::JsonSkipWhitespace(json, start);
	if(start >= json.size() || json[start] != L'{' || !FbeRuntimeLocalization::JsonSkipValue(json, end)) { error = L"Invalid theme JSON."; return false; }
	FbeRuntimeLocalization::JsonSkipWhitespace(json, end);
	if(end != json.size()) { error = L"Unexpected data after theme JSON."; return false; }
	size_t version = 0;
	if(!FbeRuntimeLocalization::JsonFindObjectMember(json, start, L"schemaVersion", version)) { error = L"Missing schema version."; return false; }
	FbeRuntimeLocalization::JsonSkipWhitespace(json, version);
	if(version >= json.size() || json[version++] != L'1') { error = L"Unsupported schema version."; return false; }
	FbeRuntimeLocalization::JsonSkipWhitespace(json, version);
	if(version >= json.size() || (json[version] != L',' && json[version] != L'}')) { error = L"Invalid schema version."; return false; }
	CustomPalette candidate; std::wstring base;
	if(!JsonStringMember(json, start, L"id", candidate.id) || candidate.id.empty() || candidate.id.size() > 64) { error = L"Invalid theme id."; return false; }
	for(wchar_t c : candidate.id) if(!((c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c == L'-' || c == L'_')) { error = L"Invalid theme id."; return false; }
	// Existing custom IDs remain valid even if a new built-in palette uses the
	// same ID: persisted custom selections are separately prefixed with custom:.
	if(candidate.id == L"classic" || candidate.id == L"graphite" || candidate.id == L"navy" || candidate.id == L"sepia") { error = L"Reserved theme id."; return false; }
	if(!JsonStringMember(json, start, L"name", candidate.name) || candidate.name.empty() || candidate.name.size() > 100) { error = L"Invalid theme name."; return false; }
	for(wchar_t c : candidate.name) if(c < 0x20 || c == 0x7f) { error = L"Invalid theme name."; return false; }
	const auto readMetadata = [&](const wchar_t* key, std::wstring& value, size_t limit, bool multiline) {
		size_t position = 0;
		if(!FbeRuntimeLocalization::JsonFindObjectMember(json, start, key, position)) return true;
		if(!FbeRuntimeLocalization::JsonParseString(json, position, value) || value.size() > limit) return false;
		for(wchar_t c : value) {
			if(multiline && (c == L'\r' || c == L'\n')) continue;
			if(c < 0x20 || c == 0x7f) return false;
		}
		return true;
	};
	if(!readMetadata(L"author", candidate.author, 100, false) ||
		!readMetadata(L"description", candidate.description, 1000, true)) { error = L"Invalid theme metadata."; return false; }
	if(!JsonStringMember(json, start, L"base", base)) { error = L"Missing base theme."; return false; }
	if(base == L"light") candidate.base = CustomPaletteBase::Light;
	else if(base == L"dark") candidate.base = CustomPaletteBase::Dark;
	else if(base == L"graphite") candidate.base = CustomPaletteBase::Graphite;
	else if(base == L"navy") candidate.base = CustomPaletteBase::Navy;
	else if(base == L"sepia") candidate.base = CustomPaletteBase::Sepia;
	else { error = L"Unknown base theme."; return false; }
	const auto readColors = [&](size_t colors, CustomPaletteColors& values) {
		FbeRuntimeLocalization::JsonSkipWhitespace(json, colors);
		if(colors >= json.size() || json[colors] != L'{') { error = L"Theme colors must be an object."; return false; }
		for(int role = 0; role < THEME_COLOR_COUNT; ++role) {
			size_t value = 0;
			if(!FbeRuntimeLocalization::JsonFindObjectMember(json, colors, kCustomRoleNames[role], value)) continue;
			std::wstring hex;
			if(!FbeRuntimeLocalization::JsonParseString(json, value, hex)) { error = L"Invalid theme colour."; return false; }
			if(hex == L"automatic" && SupportsAutomaticPaletteColor(static_cast<ThemeColorRole>(role))) {
				values.present[role] = true;
				values.colors[role] = AutomaticPaletteColor;
				continue;
			}
			if(hex.size() != 7 || hex[0] != L'#') { error = L"Invalid theme colour."; return false; }
			int channels[3] = {};
			for(int i = 0; i < 3; ++i) {
				const int hi = FbeRuntimeLocalization::JsonHexValue(hex[1 + 2 * i]), lo = FbeRuntimeLocalization::JsonHexValue(hex[2 + 2 * i]);
				if(hi < 0 || lo < 0) { error = L"Invalid theme colour."; return false; }
				channels[i] = hi * 16 + lo;
			}
			values.present[role] = true;
			values.colors[role] = RGB(channels[0], channels[1], channels[2]);
		}
		return true;
	};
	size_t colors = 0;
	if(FbeRuntimeLocalization::JsonFindObjectMember(json, start, L"colors", colors) && !readColors(colors, candidate)) return false;
	size_t dark = 0;
	if(FbeRuntimeLocalization::JsonFindObjectMember(json, start, L"systemDarkColors", dark)) {
		if(candidate.base != CustomPaletteBase::Light) { error = L"System theme requires a light base."; return false; }
		if(!readColors(dark, candidate.systemDarkColors.emplace())) return false;
	}
	result = candidate;
	return true;
}

std::wstring SerializeCustomPalette(const CustomPalette& palette)
{
	const wchar_t* base = palette.base == CustomPaletteBase::Dark ? L"dark" : palette.base == CustomPaletteBase::Graphite ? L"graphite" :
		palette.base == CustomPaletteBase::Navy ? L"navy" : palette.base == CustomPaletteBase::Sepia ? L"sepia" : L"light";
	std::wstring json = L"{\"schemaVersion\":1,\"id\":\"" + EscapePaletteString(palette.id) + L"\",\"name\":\"" + EscapePaletteString(palette.name) + L"\",\"base\":\"" + base + L"\"";
	if(!palette.author.empty()) json += L",\"author\":\"" + EscapePaletteString(palette.author) + L"\"";
	if(!palette.description.empty()) json += L",\"description\":\"" + EscapePaletteString(palette.description) + L"\"";
	const auto appendColors = [&](const wchar_t* key, const CustomPaletteColors& values) {
		json += L",\""; json += key; json += L"\":{";
		bool first = true;
		for(int role = 0; role < THEME_COLOR_COUNT; ++role) if(values.present[role]) {
			wchar_t color[8] = {};
			const auto value = values.colors[role];
			const wchar_t* encoded = L"";
			if(value == AutomaticPaletteColor) encoded = L"automatic";
			else if(value <= 0xffffff) {
				swprintf_s(color, L"#%02X%02X%02X", GetRValue(value), GetGValue(value), GetBValue(value));
				encoded = color;
			}
			if(!first) json += L",";
			first = false;
			json += L"\""; json += kCustomRoleNames[role]; json += L"\":\""; json += encoded; json += L"\"";
		}
		json += L"}";
	};
	appendColors(L"colors", palette);
	if(palette.systemDarkColors) appendColors(L"systemDarkColors", *palette.systemDarkColors);
	return json + L"}";
}

bool IsValidCustomPaletteId(const std::wstring& id)
{
	CustomPalette probe; probe.id = id; probe.name = L"validation";
	CustomPalette checked; std::wstring error;
	return ParseCustomPalette(SerializeCustomPalette(probe), checked, error) && checked.id == id;
}

namespace {
bool ProfilePaletteDirectory(CString& directory, bool createDirectory, std::wstring& error)
{
	directory = DeploymentContext::SettingsDirectory().c_str();
	if(directory.IsEmpty()) { error = L"Settings directory is unavailable."; return false; }
	if(createDirectory && !::CreateDirectoryW(directory, NULL) && ::GetLastError() != ERROR_ALREADY_EXISTS) { error = L"Settings directory is unavailable."; return false; }
	if(directory.Right(1) != L"\\") directory += L"\\";
	directory += L"InterfaceThemes";
	if(createDirectory && !::CreateDirectoryW(directory, NULL) && ::GetLastError() != ERROR_ALREADY_EXISTS) { error = L"Cannot create theme directory."; return false; }
	const DWORD attributes = ::GetFileAttributesW(directory);
	if(attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY) || (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) { error = L"Theme directory is unavailable or unsafe."; return false; }
	return true;
}
bool ProfilePalettePath(const std::wstring& id, CString& path, bool createDirectory, std::wstring& error)
{
	if(!IsValidCustomPaletteId(id)) { error = L"Invalid theme id."; return false; }
	CString directory;
	if(!ProfilePaletteDirectory(directory, createDirectory, error)) return false;
	path = directory + L"\\" + id.c_str() + L".json";
	const DWORD fileAttributes = ::GetFileAttributesW(path);
	if(fileAttributes != INVALID_FILE_ATTRIBUTES && (fileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) { error = L"Theme file is not a regular file."; return false; }
	return true;
}
}

bool GetProfilePaletteDirectory(CString& directory, bool create, std::wstring& error)
{
	return ProfilePaletteDirectory(directory, create, error);
}

static bool PrepareCustomPaletteFile(const CString& path, const CustomPalette& palette, bool overwrite, SettingsFileTransaction& transaction, std::wstring& error)
{
	error.clear(); CustomPalette checked;
	const std::wstring json = SerializeCustomPalette(palette);
	if(!ParseCustomPalette(json, checked, error) || checked.id != palette.id || checked.name != palette.name || checked.base != palette.base) return false;
	for(int role = 0; role < THEME_COLOR_COUNT; ++role)
		if(checked.present[role] != palette.present[role] || (palette.present[role] && checked.colors[role] != palette.colors[role])) { error = L"Invalid theme colour."; return false; }
	const int length = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, json.data(), static_cast<int>(json.size()), NULL, 0, NULL, NULL);
	if(length <= 0) { error = L"Cannot encode theme as UTF-8."; return false; }
	std::vector<char> bytes(static_cast<size_t>(length));
	if(::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, json.data(), static_cast<int>(json.size()), bytes.data(), length, NULL, NULL) != length) { error = L"Cannot encode theme as UTF-8."; return false; }
	const CString temporary = SettingsFileTransaction::Temporary(path);
	if(temporary.IsEmpty()) { error = L"Cannot create temporary theme file."; return false; }
	transaction.Add(path, temporary, !overwrite);
	HANDLE file = ::CreateFileW(temporary, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if(file == INVALID_HANDLE_VALUE) { error = L"Cannot write theme file."; return false; }
	DWORD written = 0;
	const BOOL ok = ::WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, NULL);
	::CloseHandle(file);
	if(!ok || written != bytes.size()) { error = L"Cannot write theme file."; return false; }
	return true;
}

bool PrepareCustomPaletteSave(const CustomPalette& palette, bool overwrite, SettingsFileTransaction& transaction, std::wstring& error)
{
	CString path;
	if(!ProfilePalettePath(palette.id, path, true, error)) return false;
	return PrepareCustomPaletteFile(path, palette, overwrite, transaction, error);
}

bool ExportCustomPaletteToFile(const CString& path, const CustomPalette& palette, std::wstring& error)
{
	SettingsFileTransaction transaction;
	if(!PrepareCustomPaletteFile(path, palette, true, transaction, error)) return false;
	if(!transaction.Commit()) { error = L"Cannot export theme file."; return false; }
	return true;
}

bool CustomPaletteIdAvailable(const std::wstring& id)
{
	CString directory; std::wstring error;
	if(!IsValidCustomPaletteId(id)) return false;
	if(!ProfilePaletteDirectory(directory, false, error)) {
		const CString settings(DeploymentContext::SettingsDirectory().c_str());
		if(settings.IsEmpty()) return false;
		CString themes(settings); if(themes.Right(1) != L"\\") themes += L"\\";
		themes += L"InterfaceThemes";
		if(::GetFileAttributesW(themes) != INVALID_FILE_ATTRIBUTES) return false;
		const DWORD missing = ::GetLastError();
		return missing == ERROR_FILE_NOT_FOUND || missing == ERROR_PATH_NOT_FOUND;
	}
	const CString path = directory + L"\\" + id.c_str() + L".json";
	return ::GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES && ::GetLastError() == ERROR_FILE_NOT_FOUND;
}

bool SaveCustomPaletteToProfile(const CustomPalette& palette, bool overwrite, std::wstring& error)
{
	SettingsFileTransaction transaction;
	if(!PrepareCustomPaletteSave(palette, overwrite, transaction, error)) return false;
	if(!transaction.Commit()) { error = L"Cannot save theme file."; return false; }
	return true;
}

bool LoadCustomPaletteFromFile(const CString& path, CustomPalette& palette, std::wstring& error)
{
	error.clear();
	WIN32_FILE_ATTRIBUTE_DATA attributes = {};
	if(!::GetFileAttributesExW(path, GetFileExInfoStandard, &attributes) || (attributes.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || attributes.nFileSizeHigh || attributes.nFileSizeLow > 65536) { error = L"Cannot read theme file or file is too large."; return false; }
	std::wstring json; CustomPalette loaded;
	if(!FbeRuntimeLocalization::ReadUtf8TextFile(path, json) || !ParseCustomPalette(json, loaded, error)) { if(error.empty()) error = L"Invalid UTF-8 theme file."; return false; }
	palette = loaded;
	return true;
}

bool LoadCustomPaletteFromProfile(const std::wstring& id, CustomPalette& palette, std::wstring& error)
{
	error.clear(); CString path;
	if(!ProfilePalettePath(id, path, false, error)) return false;
	CustomPalette loaded;
	if(!LoadCustomPaletteFromFile(path, loaded, error)) return false;
	if(loaded.id != id) { error = L"Theme id does not match its filename."; return false; }
	palette = loaded;
	return true;
}

bool PrepareCustomPaletteDelete(const std::wstring& id, SettingsFileTransaction& transaction, std::wstring& error)
{
	error.clear(); CString path;
	if(!ProfilePalettePath(id, path, false, error)) return false;
	if(::GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) { error = L"Theme file does not exist."; return false; }
	transaction.Add(path);
	return true;
}
bool DeleteCustomPaletteFromProfile(const std::wstring& id, std::wstring& error)
{
	SettingsFileTransaction transaction;
	if(!PrepareCustomPaletteDelete(id, transaction, error)) return false;
	if(!transaction.Commit()) { error = L"Cannot delete theme file."; return false; }
	return true;
}
bool OpenCustomPaletteDirectory(HWND owner, std::wstring& error)
{
	CString directory;
	if(!ProfilePaletteDirectory(directory, true, error)) return false;
	if(reinterpret_cast<INT_PTR>(::ShellExecuteW(owner, L"open", directory, NULL, NULL, SW_SHOWNORMAL)) > 32)
		return true;
	error = L"Could not open the theme directory.";
	return false;
}

std::vector<CustomPalette> ListCustomPalettesInProfile()
{
	std::vector<CustomPalette> result;
	CString directory; std::wstring error;
	if(!ProfilePaletteDirectory(directory, false, error)) return result;
	const CString pattern = directory + L"\\*.json";
	WIN32_FIND_DATAW item = {};
	HANDLE search = ::FindFirstFileW(pattern, &item);
	if(search == INVALID_HANDLE_VALUE) return result;
	do {
		if(item.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) continue;
		const std::wstring name(item.cFileName);
		if(name.size() <= 5 || name.compare(name.size() - 5, 5, L".json") != 0) continue;
		const std::wstring id = name.substr(0, name.size() - 5);
		CustomPalette palette;
		if(LoadCustomPaletteFromProfile(id, palette, error)) result.push_back(palette);
	} while(::FindNextFileW(search, &item));
	::FindClose(search);
	std::sort(result.begin(), result.end(), [](const CustomPalette& first, const CustomPalette& second) { return first.id < second.id; });
	return result;
}

namespace
{
struct TaskDialogCallbackState
{
	PFTASKDIALOGCALLBACK callback;
	LONG_PTR callbackData;
};

HRESULT CALLBACK ThemedTaskDialogCallback(HWND window, UINT notification, WPARAM wParam, LPARAM lParam, LONG_PTR reference)
{
	TaskDialogCallbackState* state = reinterpret_cast<TaskDialogCallbackState*>(reference);
	if(notification == TDN_CREATED)
		ApplyToWindow(window);
	return state->callback != NULL ? state->callback(window, notification, wParam, lParam, state->callbackData) : S_OK;
}

struct ThemedMessageButton
{
	UINT id;
	CString text;
};

class ThemedMessageDialog
{
	HWND m_window = NULL;
	HWND m_owner = NULL;
	CString m_message;
	CString m_caption;
	UINT m_type = 0;
	int m_result = 0;
	int m_buttonTop = 0;
	int m_clientHeight = 0;
	int m_dpi = 96;
	int m_clientWidth = 0;
	int m_contentLeft = 0;
	int m_contentTop = 0;
	int m_textWidth = 0;
	int m_iconSize = 0;
	RECT m_workArea = {};
	UINT m_defaultId = IDOK;
	HFONT m_font = NULL;
	HWND m_messageWindow = NULL;
	HWND m_iconWindow = NULL;
	HWND m_previousFocus = NULL;
	bool m_scrollMessage = false;
	std::vector<ThemedMessageButton> m_buttons;
	std::vector<int> m_buttonWidths;
	std::vector<HWND> m_buttonWindows;

	static ATOM RegisterWindowClass()
	{
		static ATOM atom = 0;
		if(atom != 0) return atom;
		WNDCLASSEXW klass = {}; klass.cbSize = sizeof(klass); klass.style = CS_HREDRAW | CS_VREDRAW;
		klass.lpfnWndProc = WindowProc; klass.hInstance = _Module.GetModuleInstance();
		klass.hCursor = ::LoadCursor(NULL, IDC_ARROW); klass.hbrBackground = NULL;
		klass.lpszClassName = L"FBEThemedMessageDialog";
		atom = ::RegisterClassExW(&klass);
		return atom;
	}

	static LPCWSTR IconFor(UINT type)
	{
		switch(type & MB_ICONMASK)
		{
		case MB_ICONHAND: return IDI_ERROR;
		case MB_ICONQUESTION: return IDI_QUESTION;
		case MB_ICONEXCLAMATION: return IDI_WARNING;
		case MB_ICONASTERISK: return IDI_INFORMATION;
		default: return NULL;
		}
	}

	static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
	{
		ThemedMessageDialog* dialog = reinterpret_cast<ThemedMessageDialog*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
		if(message == WM_NCCREATE)
		{
			dialog = static_cast<ThemedMessageDialog*>(reinterpret_cast<LPCREATESTRUCTW>(lParam)->lpCreateParams);
			if(dialog == NULL) return FALSE;
			::SetLastError(ERROR_SUCCESS);
			::SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(dialog));
			if(::GetLastError() != ERROR_SUCCESS) return FALSE;
			dialog->m_window = window;
		}
		if(dialog == NULL) return ::DefWindowProcW(window, message, wParam, lParam);
		switch(message)
		{
		case WM_CREATE: return 0;
		case WM_ERASEBKGND: return 1;
		case WM_PAINT: dialog->Paint(); return 0;
		case WM_COMMAND:
			if(HIWORD(wParam) == BN_CLICKED && dialog->IsButtonCommand(LOWORD(wParam), reinterpret_cast<HWND>(lParam)))
			{
				dialog->Close(static_cast<UINT>(LOWORD(wParam))); return 0;
			}
			break;
		case WM_CLOSE:
			if(const int cancel = dialog->CancelResult()) dialog->Close(static_cast<UINT>(cancel));
			return 0;
		case WM_DPICHANGED:
			dialog->OnDpiChanged(HIWORD(wParam), reinterpret_cast<const RECT*>(lParam));
			return 0;
		case WM_NCDESTROY:
			::SetWindowLongPtrW(window, GWLP_USERDATA, 0);
			dialog->m_window = NULL;
			return ::DefWindowProcW(window, message, wParam, lParam);
		case WM_DESTROY: return 0;
		}
		return ::DefWindowProcW(window, message, wParam, lParam);
	}

	CString ButtonText(UINT id) const
	{
		switch(id)
		{
		case IDOK: return FbeLoadRuntimeString(IDS_MB_OK);
		case IDCANCEL: return FbeLoadRuntimeString(IDS_MB_CANCEL);
		case IDYES: return FbeLoadRuntimeString(IDS_MB_YES);
		case IDNO: return FbeLoadRuntimeString(IDS_MB_NO);
		case IDABORT: return FbeLoadRuntimeString(IDS_MB_ABORT);
		case IDRETRY: return FbeLoadRuntimeString(IDS_MB_RETRY);
		case IDIGNORE: return FbeLoadRuntimeString(IDS_MB_IGNORE);
		case IDCLOSE: return FbeLoadRuntimeString(IDS_MB_CLOSE);
		default: return CString();
		}
	}

	void AddButton(UINT id) { ThemedMessageButton button = { id, ButtonText(id) }; m_buttons.push_back(button); }

	bool BuildButtons()
	{
		switch(m_type & MB_TYPEMASK)
		{
		case MB_OK: AddButton(IDOK); break;
		case MB_OKCANCEL: AddButton(IDOK); AddButton(IDCANCEL); break;
		case MB_YESNO: AddButton(IDYES); AddButton(IDNO); break;
		case MB_YESNOCANCEL: AddButton(IDYES); AddButton(IDNO); AddButton(IDCANCEL); break;
		case MB_RETRYCANCEL: AddButton(IDRETRY); AddButton(IDCANCEL); break;
		case MB_ABORTRETRYIGNORE: AddButton(IDABORT); AddButton(IDRETRY); AddButton(IDIGNORE); break;
		default: return false;
		}
		UINT defaultIndex = 0;
		switch(m_type & MB_DEFMASK) { case MB_DEFBUTTON2: defaultIndex = 1; break; case MB_DEFBUTTON3: defaultIndex = 2; break; case MB_DEFBUTTON4: defaultIndex = 3; break; }
		if(defaultIndex >= m_buttons.size()) return false;
		m_defaultId = m_buttons[defaultIndex].id;
		return true;
	}

	bool MeasureButtonRow()
	{
		m_buttonWidths.clear();
		HDC dc = ::GetDC(m_owner ? m_owner : NULL);
		if(dc == NULL) return false;
		if(m_font == NULL) { ::ReleaseDC(m_owner ? m_owner : NULL, dc); return false; }
		HGDIOBJ old = ::SelectObject(dc, m_font);
		if(old == NULL || old == HGDI_ERROR) { ::ReleaseDC(m_owner ? m_owner : NULL, dc); return false; }
		for(size_t index = 0; index < m_buttons.size(); ++index)
		{
			SIZE extent = {};
			if(!::GetTextExtentPoint32W(dc, m_buttons[index].text, m_buttons[index].text.GetLength(), &extent)) break;
			m_buttonWidths.push_back((std::max)(Scale(76), static_cast<int>(extent.cx) + Scale(30)));
		}
		::SelectObject(dc, old);
		::ReleaseDC(m_owner ? m_owner : NULL, dc);
		return m_buttonWidths.size() == m_buttons.size();
	}

	int ButtonRowWidth() const
	{
		int width = 0;
		for(size_t index = 0; index < m_buttonWidths.size(); ++index) width += m_buttonWidths[index];
		return width + (m_buttonWidths.empty() ? 0 : static_cast<int>(m_buttonWidths.size() - 1) * Scale(8));
	}

	int CancelResult() const
	{
		for(size_t index = 0; index < m_buttons.size(); ++index) if(m_buttons[index].id == IDCANCEL) return IDCANCEL;
		for(size_t index = 0; index < m_buttons.size(); ++index) if(m_buttons[index].id == IDOK && m_buttons.size() == 1) return IDOK;
		return 0;
	}

	bool IsButtonCommand(UINT id, HWND source) const
	{
		if(source == NULL || !::IsWindow(source)) return false;
		for(size_t index = 0; index < m_buttons.size() && index < m_buttonWindows.size(); ++index)
			if(m_buttons[index].id == id && m_buttonWindows[index] == source) return true;
		return false;
	}

	bool CreateControls()
	{
		const int margin = Scale(18);
		const int buttonHeight = Scale(28);
		const int buttonGap = Scale(8);
		const int buttonBottom = Scale(12);
		const int textX = m_contentLeft;
		const int textY = m_contentTop;
		if(LPCWSTR icon = IconFor(m_type))
		{
			m_iconWindow = ::CreateWindowExW(0, WC_STATICW, NULL, WS_CHILD | WS_VISIBLE | SS_ICON,
				margin, textY, m_iconSize, m_iconSize, m_window, NULL, _Module.GetModuleInstance(), NULL);
			if(m_iconWindow == NULL) return false;
			HICON image = static_cast<HICON>(::LoadImageW(NULL, icon, IMAGE_ICON, m_iconSize, m_iconSize, LR_SHARED));
			if(image == NULL) return false;
			::SendMessageW(m_iconWindow, STM_SETICON, reinterpret_cast<WPARAM>(image), 0);
		}
		RECT client = {}; ::GetClientRect(m_window, &client);
		const int contentHeight = m_buttonTop - textY - Scale(12);
		m_messageWindow = ::CreateWindowExW(0, WC_EDITW, m_message,
			WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
			textX, textY, m_textWidth, contentHeight, m_window, NULL, _Module.GetModuleInstance(), NULL);
		if(m_messageWindow == NULL) return false;
		::SendMessageW(m_messageWindow, WM_SETFONT, reinterpret_cast<WPARAM>(m_font), TRUE);
		::ShowScrollBar(m_messageWindow, SB_VERT, m_scrollMessage ? TRUE : FALSE);
		const int totalWidth = ButtonRowWidth();
		int x = client.right - margin - totalWidth;
		for(size_t index = 0; index < m_buttons.size(); ++index)
		{
			const DWORD style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | (m_buttons[index].id == m_defaultId ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON);
			HWND button = ::CreateWindowExW(0, WC_BUTTONW, m_buttons[index].text, style, x, m_buttonTop + buttonBottom, m_buttonWidths[index], buttonHeight,
				m_window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(m_buttons[index].id)), _Module.GetModuleInstance(), NULL);
			if(button == NULL) return false;
			::SendMessageW(button, WM_SETFONT, reinterpret_cast<WPARAM>(m_font), TRUE);
			m_buttonWindows.push_back(button); x += m_buttonWidths[index] + buttonGap;
		}
		ThemeManager::ApplyToWindow(m_window);
		return true;
	}

	void Paint()
	{
		PAINTSTRUCT paint = {}; HDC dc = ::BeginPaint(m_window, &paint);
		if(dc == NULL) return;
		RECT client = {}; ::GetClientRect(m_window, &client);
		RECT content = client; content.bottom = m_buttonTop;
		::FillRect(dc, &content, ThemeManager::WindowBrush());
		RECT buttons = client; buttons.top = m_buttonTop;
		::FillRect(dc, &buttons, ThemeManager::ControlBrush());
		RECT separator = { client.left, m_buttonTop, client.right, m_buttonTop + 1 };
		::FillRect(dc, &separator, ThemeManager::Brush(THEME_COLOR_SEPARATOR));
		::FrameRect(dc, &client, ThemeManager::Brush(THEME_COLOR_BORDER));
		::EndPaint(m_window, &paint);
	}

	int Scale(int value) const { return ::MulDiv(value, m_dpi, 96); }

	bool EnsureClientArea()
	{
		RECT actual = {}; ::GetClientRect(m_window, &actual);
		const int actualWidth = actual.right - actual.left;
		const int actualHeight = actual.bottom - actual.top;
		if(actualWidth == m_clientWidth && actualHeight == m_clientHeight) return true;
		RECT outer = {}; ::GetWindowRect(m_window, &outer);
		if(!::SetWindowPos(m_window, NULL, 0, 0,
			(outer.right - outer.left) + m_clientWidth - actualWidth,
			(outer.bottom - outer.top) + m_clientHeight - actualHeight,
			SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE)) return false;
		::GetClientRect(m_window, &actual);
		return actual.right - actual.left >= m_clientWidth && actual.bottom - actual.top >= m_clientHeight;
	}

	bool MeasureLayout()
	{
		MONITORINFO monitor = {}; monitor.cbSize = sizeof(monitor);
		HMONITOR nearest = ::MonitorFromWindow(::IsWindow(m_window) ? m_window :
			(::IsWindow(m_owner) ? m_owner : ::GetDesktopWindow()), MONITOR_DEFAULTTOPRIMARY);
		if(nearest == NULL || !::GetMonitorInfoW(nearest, &monitor)) return false;
		m_workArea = monitor.rcWork;
		const int margin = Scale(18);
		const int textTop = Scale(22);
		RECT chrome = { 0, 0, 0, 0 };
		if(!AdjustWindowRectForDpi(&chrome, WS_POPUP | WS_CAPTION | WS_SYSMENU, WS_EX_DLGMODALFRAME, static_cast<UINT>(m_dpi))) return false;
		const int maxWidth = m_workArea.right - m_workArea.left - (chrome.right - chrome.left) - Scale(16);
		const int maxHeight = m_workArea.bottom - m_workArea.top - (chrome.bottom - chrome.top) - Scale(16);
		const int minimumButtonWidth = ButtonRowWidth() + margin * 2;
		if(maxWidth < minimumButtonWidth || maxHeight < Scale(100)) return false;
		m_clientWidth = (std::max)(minimumButtonWidth, (std::min)(Scale(520), maxWidth));
		m_iconSize = IconFor(m_type) != NULL ? Scale(32) : 0;
		m_contentLeft = margin + (m_iconSize ? m_iconSize + Scale(16) : 0);
		m_contentTop = textTop;
		m_textWidth = m_clientWidth - m_contentLeft - margin;
		if(m_textWidth < Scale(80)) return false;
		HDC dc = ::GetDC(m_owner ? m_owner : NULL);
		if(dc == NULL) return false;
		if(m_font == NULL) { ::ReleaseDC(m_owner ? m_owner : NULL, dc); return false; }
		HGDIOBJ old = ::SelectObject(dc, m_font);
		if(old == NULL || old == HGDI_ERROR) { ::ReleaseDC(m_owner ? m_owner : NULL, dc); return false; }
		RECT text = { 0, 0, m_textWidth, 0 };
		const int measured = ::DrawTextW(dc, m_message, -1, &text, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
		::SelectObject(dc, old); ::ReleaseDC(m_owner ? m_owner : NULL, dc);
		if(measured == 0 && !m_message.IsEmpty()) return false;
		const int textHeight = (std::max)(Scale(18), static_cast<int>(text.bottom - text.top));
		const int maxContentHeight = maxHeight - m_contentTop - Scale(20 + 12 + 28 + 12);
		if(maxContentHeight < (std::max)(m_iconSize, Scale(18))) return false;
		m_scrollMessage = textHeight > maxContentHeight;
		const int contentHeight = (std::max)(m_iconSize, (std::min)(textHeight, maxContentHeight));
		m_buttonTop = m_contentTop + contentHeight + Scale(20);
		m_clientHeight = m_buttonTop + Scale(12 + 28 + 12);
		return m_clientHeight <= maxHeight;
	}

	void Close(UINT result) { m_result = static_cast<int>(result); if(::IsWindow(m_window)) ::DestroyWindow(m_window); }

	void LayoutControls()
	{
		const int margin = Scale(18);
		const int buttonGap = Scale(8);
		RECT client = {}; ::GetClientRect(m_window, &client);
		if(m_iconWindow != NULL)
		{
			::SetWindowPos(m_iconWindow, NULL, margin, m_contentTop, m_iconSize, m_iconSize, SWP_NOZORDER | SWP_NOACTIVATE);
			if(LPCWSTR icon = IconFor(m_type))
			{
				HICON image = static_cast<HICON>(::LoadImageW(NULL, icon, IMAGE_ICON, m_iconSize, m_iconSize, LR_SHARED));
				if(image != NULL) ::SendMessageW(m_iconWindow, STM_SETICON, reinterpret_cast<WPARAM>(image), 0);
			}
		}
		::SetWindowPos(m_messageWindow, NULL, m_contentLeft, m_contentTop, m_textWidth,
			m_buttonTop - m_contentTop - Scale(12), SWP_NOZORDER | SWP_NOACTIVATE);
		::SendMessageW(m_messageWindow, WM_SETFONT, reinterpret_cast<WPARAM>(m_font), TRUE);
		::ShowScrollBar(m_messageWindow, SB_VERT, m_scrollMessage ? TRUE : FALSE);
		int x = client.right - margin - ButtonRowWidth();
		for(size_t index = 0; index < m_buttonWindows.size(); ++index)
		{
			::SetWindowPos(m_buttonWindows[index], NULL, x, m_buttonTop + Scale(12),
				m_buttonWidths[index], Scale(28), SWP_NOZORDER | SWP_NOACTIVATE);
			::SendMessageW(m_buttonWindows[index], WM_SETFONT, reinterpret_cast<WPARAM>(m_font), TRUE);
			x += m_buttonWidths[index] + buttonGap;
		}
		::InvalidateRect(m_window, NULL, TRUE);
	}

	void OnDpiChanged(UINT dpi, const RECT* suggested)
	{
		if(dpi == 0 || suggested == NULL || m_window == NULL || m_messageWindow == NULL || dpi == static_cast<UINT>(m_dpi)) return;
		HFONT newFont = UiMetrics::CreateDialogFontForDpi(dpi);
		if(newFont == NULL) return;
		const int oldDpi = m_dpi;
		HFONT oldFont = m_font;
		m_dpi = static_cast<int>(dpi);
		m_font = newFont;
		if(!MeasureButtonRow() || !MeasureLayout())
		{
			m_dpi = oldDpi;
			m_font = oldFont;
			::DeleteObject(newFont);
			MeasureButtonRow(); MeasureLayout();
			return;
		}
		RECT outer = { 0, 0, m_clientWidth, m_clientHeight };
		if(!AdjustWindowRectForDpi(&outer, WS_POPUP | WS_CAPTION | WS_SYSMENU, WS_EX_DLGMODALFRAME, dpi))
		{
			m_dpi = oldDpi; m_font = oldFont; ::DeleteObject(newFont);
			MeasureButtonRow(); MeasureLayout();
			return;
		}
		const int width = outer.right - outer.left;
		const int height = outer.bottom - outer.top;
		const int x = (std::max)(m_workArea.left, (std::min)(suggested->left, m_workArea.right - width));
		const int y = (std::max)(m_workArea.top, (std::min)(suggested->top, m_workArea.bottom - height));
		if(!::SetWindowPos(m_window, NULL, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE))
		{
			m_dpi = oldDpi; m_font = oldFont; ::DeleteObject(newFont);
			MeasureButtonRow(); MeasureLayout();
			return;
		}
		EnsureClientArea();
		LayoutControls();
		::DeleteObject(oldFont);
	}

	bool HandleMessage(MSG& message)
	{
		if(message.hwnd != m_window && !::IsChild(m_window, message.hwnd)) return false;
		if(message.message == WM_SYSCHAR)
		{
			wchar_t key = static_cast<wchar_t>(message.wParam);
			::CharUpperBuffW(&key, 1);
			for(size_t index = 0; index < m_buttons.size() && index < m_buttonWindows.size(); ++index)
			{
				const CString& label = m_buttons[index].text;
				for(int character = 0; character + 1 < label.GetLength(); ++character)
				{
					if(label[character] != L'&') continue;
					if(label[character + 1] == L'&') { ++character; continue; }
					wchar_t mnemonic = label[character + 1];
					::CharUpperBuffW(&mnemonic, 1);
					if(mnemonic == key) { ::SendMessageW(m_buttonWindows[index], BM_CLICK, 0, 0); return true; }
				}
			}
			return false;
		}
		if(message.message != WM_KEYDOWN) return false;
		if(message.wParam == VK_TAB && ::GetFocus() == m_messageWindow && !m_buttonWindows.empty())
		{
			const bool reverse = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;
			::SetFocus(reverse ? m_buttonWindows.back() : m_buttonWindows.front());
			return true;
		}
		if(message.wParam == VK_ESCAPE)
		{
			if(const int cancel = CancelResult()) Close(static_cast<UINT>(cancel));
			return true;
		}
		if(message.wParam == VK_RETURN)
		{
			const HWND focused = ::GetFocus();
			for(size_t index = 0; index < m_buttonWindows.size(); ++index)
				if(m_buttonWindows[index] == focused) { ::SendMessageW(focused, BM_CLICK, 0, 0); return true; }
			for(size_t index = 0; index < m_buttons.size(); ++index)
				if(m_buttons[index].id == m_defaultId) { ::SendMessageW(m_buttonWindows[index], BM_CLICK, 0, 0); return true; }
		}
		if(message.wParam == VK_LEFT || message.wParam == VK_RIGHT || message.wParam == VK_UP || message.wParam == VK_DOWN)
		{
			for(size_t index = 0; index < m_buttonWindows.size(); ++index)
				if(m_buttonWindows[index] == ::GetFocus())
				{
					const bool reverse = message.wParam == VK_LEFT || message.wParam == VK_UP;
					::SetFocus(m_buttonWindows[reverse ? (index + m_buttonWindows.size() - 1) % m_buttonWindows.size() :
						(index + 1) % m_buttonWindows.size()]);
					return true;
				}
		}
		return false;
	}

public:
	ThemedMessageDialog(HWND owner, LPCWSTR message, LPCWSTR caption, UINT type) :
		m_owner(owner), m_message(message ? message : L""), m_caption(caption ? caption : L""), m_type(type) {}

	int Show(bool& allowNativeFallback)
	{
		allowNativeFallback = true;
		if(RegisterWindowClass() == 0 || !BuildButtons()) return 0;
		m_dpi = static_cast<int>(UiMetrics::DpiForWindow(m_owner));
		m_font = UiMetrics::CreateDialogFontForDpi(static_cast<UINT>(m_dpi));
		if(m_font == NULL) return 0;
		if(!MeasureButtonRow() || !MeasureLayout()) { ::DeleteObject(m_font); m_font = NULL; return 0; }
		RECT windowRect = { 0, 0, m_clientWidth, m_clientHeight };
		if(!AdjustWindowRectForDpi(&windowRect, WS_POPUP | WS_CAPTION | WS_SYSMENU, WS_EX_DLGMODALFRAME, static_cast<UINT>(m_dpi)))
		{
			::DeleteObject(m_font); m_font = NULL; return 0;
		}
		const int width = windowRect.right - windowRect.left;
		const int height = windowRect.bottom - windowRect.top;
		RECT ownerRect = m_workArea;
		if(::IsWindow(m_owner)) ::GetWindowRect(m_owner, &ownerRect);
		const int x = (std::max)(m_workArea.left, (std::min)(ownerRect.left + ((ownerRect.right - ownerRect.left) - width) / 2, m_workArea.right - width));
		const int y = (std::max)(m_workArea.top, (std::min)(ownerRect.top + ((ownerRect.bottom - ownerRect.top) - height) / 2, m_workArea.bottom - height));
		m_window = ::CreateWindowExW(WS_EX_DLGMODALFRAME, L"FBEThemedMessageDialog", m_caption,
			WS_POPUP | WS_CAPTION | WS_SYSMENU, x, y, width, height, m_owner, NULL, _Module.GetModuleInstance(), this);
		if(!m_window || !EnsureClientArea() || !CreateControls())
		{
			if(::IsWindow(m_window)) ::DestroyWindow(m_window);
			::DeleteObject(m_font); m_font = NULL;
			return 0;
		}
		allowNativeFallback = false;
		if(CancelResult() == 0)
			if(HMENU systemMenu = ::GetSystemMenu(m_window, FALSE)) ::EnableMenuItem(systemMenu, SC_CLOSE, MF_BYCOMMAND | MF_GRAYED);
		const bool enableOwner = ::IsWindow(m_owner) && ::IsWindowEnabled(m_owner);
		m_previousFocus = ::GetFocus();
		if(enableOwner) ::EnableWindow(m_owner, FALSE);
		::ShowWindow(m_window, SW_SHOW); ::UpdateWindow(m_window); ::SetForegroundWindow(m_window);
		for(size_t index = 0; index < m_buttons.size(); ++index)
			if(m_buttons[index].id == m_defaultId) { ::SetFocus(m_buttonWindows[index]); break; }
		MSG message = {};
		bool repostQuit = false;
		int quitCode = 0;
		while(::IsWindow(m_window))
		{
			const BOOL read = ::GetMessageW(&message, NULL, 0, 0);
			if(read <= 0) { repostQuit = read == 0; quitCode = static_cast<int>(message.wParam); break; }
			if(!HandleMessage(message) && !::IsDialogMessageW(m_window, &message)) { ::TranslateMessage(&message); ::DispatchMessageW(&message); }
		}
		if(::IsWindow(m_window)) ::DestroyWindow(m_window);
		if(enableOwner && ::IsWindow(m_owner))
		{
			::EnableWindow(m_owner, TRUE);
			::SetForegroundWindow(m_owner);
			if(::IsWindow(m_previousFocus) && (m_previousFocus == m_owner || ::IsChild(m_owner, m_previousFocus)))
				::SetFocus(m_previousFocus);
		}
		::DeleteObject(m_font); m_font = NULL;
		if(repostQuit) ::PostQuitMessage(quitCode);
		return repostQuit ? 0 : m_result;
	}
};
}

void RestoreSystemControlColors(HWND window)
{
	if(IsClass(window, WC_TREEVIEWW)) {
		::SendMessage(window, TVM_SETBKCOLOR, 0, ::GetSysColor(COLOR_WINDOW));
		::SendMessage(window, TVM_SETTEXTCOLOR, 0, ::GetSysColor(COLOR_WINDOWTEXT));
		::SendMessage(window, TVM_SETLINECOLOR, 0, ::GetSysColor(COLOR_3DSHADOW));
	} else if(IsClass(window, WC_LISTVIEWW)) {
		::SendMessage(window, LVM_SETBKCOLOR, 0, ::GetSysColor(COLOR_WINDOW));
		::SendMessage(window, LVM_SETTEXTBKCOLOR, 0, ::GetSysColor(COLOR_WINDOW));
		::SendMessage(window, LVM_SETTEXTCOLOR, 0, ::GetSysColor(COLOR_WINDOWTEXT));
	} else if(IsClass(window, WC_TABCONTROLW)) {
		::SendMessage(window, CCM_SETBKCOLOR, 0, CLR_DEFAULT);
	} else if(IsClass(window, TOOLBARCLASSNAMEW)) {
		COLORSCHEME colors = {}; colors.dwSize = sizeof(colors);
		colors.clrBtnHighlight = ::GetSysColor(COLOR_BTNHIGHLIGHT);
		colors.clrBtnShadow = ::GetSysColor(COLOR_BTNSHADOW);
		::SendMessage(window, TB_SETCOLORSCHEME, 0, reinterpret_cast<LPARAM>(&colors));
	} else if(IsClass(window, L"Edit")) {
		::SendMessage(window, EM_SETBKGNDCOLOR, TRUE, 0);
	} else if(IsClass(window, STATUSCLASSNAMEW)) {
		::SendMessage(window, SB_SETBKCOLOR, 0, CLR_DEFAULT);
	} else if(IsClass(window, REBARCLASSNAMEW)) {
		::SendMessage(window, RB_SETBKCOLOR, 0, CLR_DEFAULT);
	}
}

// Keep native menu layout and input handling while using the palette's surface.
class ScopedPaletteMenuBackground
{
	struct Saved { HMENU menu; HBRUSH brush; };
	std::vector<Saved> m_saved;
	HBRUSH m_brush;
public:
	ScopedPaletteMenuBackground() : m_brush(::CreateSolidBrush(ThemeManager::ControlColor())) {}
	void Apply(HMENU menu) {
		if(!m_brush || !::IsMenu(menu)) return;
		MENUINFO info = {}; info.cbSize = sizeof(info); info.fMask = MIM_BACKGROUND;
		if(::GetMenuInfo(menu, &info)) {
			m_saved.push_back({menu, info.hbrBack}); info.hbrBack = m_brush;
			::SetMenuInfo(menu, &info);
		}
		for(int i = 0; i < ::GetMenuItemCount(menu); ++i) Apply(::GetSubMenu(menu, i));
	}
	~ScopedPaletteMenuBackground() {
		for(const auto& saved : m_saved) if(::IsMenu(saved.menu)) {
			MENUINFO info = {}; info.cbSize = sizeof(info); info.fMask = MIM_BACKGROUND; info.hbrBack = saved.brush;
			::SetMenuInfo(saved.menu, &info);
		}
		if(m_brush) ::DeleteObject(m_brush);
	}
};

// Render a scoped snapshot without mutating the caller's menu or its bitmaps.
class ScopedPaletteMenuRenderer
{
	struct Item { std::wstring text; HBITMAP bitmap; UINT command; bool separator; bool submenu; };
	std::vector<std::unique_ptr<Item>> m_items;
	std::set<const Item*> m_itemSet;
	HWND m_owner;
	UINT m_dpi;
	int m_iconSize;
	PopupGlyph m_ribbonGlyph;
	PaletteMenuSnapshot* m_snapshot = NULL;
	HHOOK m_measureHook = NULL;
	bool m_installed = false;
	bool m_diagnostics = false;
	static thread_local ScopedPaletteMenuRenderer* s_active;
	static constexpr UINT_PTR subclassId = 0x504d5250;
	static constexpr UINT_PTR popupSubclassId = 0x504d5251;
	static void PaintPopupBorder(HWND window,HDC dc) {
		RECT bounds={}, client={}; POINT origin={}; if(!dc || !::GetWindowRect(window,&bounds) || !::GetClientRect(window,&client) || !::ClientToScreen(window,&origin)) return;
		RECT frame={0,0,bounds.right-bounds.left,bounds.bottom-bounds.top};
		const int saved=::SaveDC(dc); if(!saved) return;
		::OffsetRect(&client,origin.x-bounds.left,origin.y-bounds.top);
		::ExcludeClipRect(dc,client.left,client.top,client.right,client.bottom);
		::FillRect(dc,&frame,ThemeManager::Brush(THEME_COLOR_BORDER)); ::RestoreDC(dc,saved);
	}
	static LRESULT CALLBACK PopupProc(HWND window,UINT message,WPARAM wParam,LPARAM lParam,UINT_PTR,DWORD_PTR) {
		if(message==WM_NCDESTROY) {
			::RemoveWindowSubclass(window,PopupProc,popupSubclassId);
			return ::DefSubclassProc(window,message,wParam,lParam);
		}
		const LRESULT result=::DefSubclassProc(window,message,wParam,lParam);
		if(message==WM_NCPAINT || message==WM_NCACTIVATE) {
			HDC dc=::GetWindowDC(window); if(dc) { PaintPopupBorder(window,dc); ::ReleaseDC(window,dc); }
		} else if(message==WM_PRINT && wParam && (lParam&PRF_NONCLIENT)) PaintPopupBorder(window,reinterpret_cast<HDC>(wParam));
		return result;
	}
	static LRESULT CALLBACK MeasureHook(int code, WPARAM wParam, LPARAM lParam) {
		if(code >= 0 && s_active && lParam) {
			const auto* call = reinterpret_cast<const CWPSTRUCT*>(lParam);
			if(call->message==WM_CREATE && IsClass(call->hwnd,L"#32768"))
				::SetWindowSubclass(call->hwnd,PopupProc,popupSubclassId,0);
			if(s_active->m_diagnostics && call->message == WM_MEASUREITEM) {
				::SetPropW(s_active->m_owner,L"FBE.Test.MenuMeasureTarget",call->hwnd);
				const ULONG_PTR count=reinterpret_cast<ULONG_PTR>(::GetPropW(s_active->m_owner,L"FBE.Test.MenuMeasureThreadCount"));
				::SetPropW(s_active->m_owner,L"FBE.Test.MenuMeasureThreadCount",reinterpret_cast<HANDLE>(count+1));
			}
		}
		return ::CallNextHookEx(NULL,code,wParam,lParam);
	}
	int Scale(int pixels) const { return UiMetrics::ScaleForDpi(pixels, m_dpi); }
	static bool Transform(MENUITEMINFOW& info, const wchar_t* text, void* context) {
		auto* self=static_cast<ScopedPaletteMenuRenderer*>(context);
		auto item=std::make_unique<Item>(); item->text=text; item->bitmap=info.hbmpItem; item->command=info.wID; item->separator=(info.fType&MFT_SEPARATOR)!=0; item->submenu=info.hSubMenu!=NULL;
		Item* pointer=item.get(); self->m_items.push_back(std::move(item)); self->m_itemSet.insert(pointer);
		info.fType=MFT_OWNERDRAW; info.dwItemData=reinterpret_cast<ULONG_PTR>(pointer);
		// The renderer owns the icon drawing; do not leave a second native
		// bitmap on the owner-drawn item.
		info.hbmpItem=NULL;
		return true;
	}
	bool Owns(const Item* item) const { return m_itemSet.find(item)!=m_itemSet.end(); }
	static LRESULT CALLBACK OwnerProc(HWND window,UINT message,WPARAM wParam,LPARAM lParam,UINT_PTR,DWORD_PTR data) {
		auto* self=reinterpret_cast<ScopedPaletteMenuRenderer*>(data);
		if(message==WM_INITMENUPOPUP && self->m_snapshot) {
			HMENU copy=reinterpret_cast<HMENU>(wParam), source=self->m_snapshot->Source(copy);
			if(source && ::IsMenu(source)) {
				const LRESULT result=::DefSubclassProc(window,message,reinterpret_cast<WPARAM>(source),lParam);
				if(!::IsMenu(source) || ::GetMenuItemCount(source)!=::GetMenuItemCount(copy)) { ::EndMenu(); return result; }
				for(int index=0; index<::GetMenuItemCount(copy); ++index) {
					MENUITEMINFOW original={}, cloned={}; original.cbSize=sizeof(original); cloned.cbSize=sizeof(cloned);
					original.fMask=MIIM_ID|MIIM_STATE|MIIM_SUBMENU; cloned.fMask=MIIM_ID|MIIM_SUBMENU;
					if(!::GetMenuItemInfoW(source,index,TRUE,&original) || !::GetMenuItemInfoW(copy,index,TRUE,&cloned) ||
						original.wID!=cloned.wID || (cloned.hSubMenu && self->m_snapshot->Source(cloned.hSubMenu)!=original.hSubMenu) ||
						(!cloned.hSubMenu && original.hSubMenu)) { ::EndMenu(); return result; }
					cloned.fMask=MIIM_STATE; cloned.fState=original.fState; ::SetMenuItemInfoW(copy,index,TRUE,&cloned);
				}
				return result;
			}
		}
		if(message==WM_UNINITMENUPOPUP && self->m_snapshot) {
			HMENU source=self->m_snapshot->Source(reinterpret_cast<HMENU>(wParam));
			if(source && ::IsMenu(source)) return ::DefSubclassProc(window,message,reinterpret_cast<WPARAM>(source),lParam);
		}
		if(message==WM_MENUSELECT && lParam && self->m_snapshot) {
			HMENU source=self->m_snapshot->Source(reinterpret_cast<HMENU>(lParam));
			if(source && ::IsMenu(source)) return ::DefSubclassProc(window,message,wParam,reinterpret_cast<LPARAM>(source));
		}
		// Script refresh may rebuild command IDs and delete source menus while
		// this independent snapshot is open. Close it before dispatching the
		// refresh, so a stale item can never execute a newly assigned command.
		if(message==WM_COMMAND && LOWORD(wParam)==ID_TOOLS_REFRESH_SCRIPTS) {
			::EndMenu();
			return ::DefSubclassProc(window,message,wParam,lParam);
		}
		if(message==WM_MENUCHAR && lParam && self->m_snapshot && self->m_snapshot->Source(reinterpret_cast<HMENU>(lParam))) {
			HMENU menu=reinterpret_cast<HMENU>(lParam); const wchar_t key=static_cast<wchar_t>(LOWORD(wParam));
			int first=-1, next=-1, matches=0, current=-1;
			for(int index=0; index<::GetMenuItemCount(menu); ++index) {
				MENUITEMINFOW info={}; info.cbSize=sizeof(info); info.fMask=MIIM_DATA|MIIM_STATE;
				if(!::GetMenuItemInfoW(menu,index,TRUE,&info)) continue;
				auto* item=reinterpret_cast<Item*>(info.dwItemData); if(!self->Owns(item)) continue;
				if(info.fState&MFS_HILITE) current=index;
				if(item->separator || (info.fState&(MFS_DISABLED|MFS_GRAYED))) continue;
				for(size_t pos=0; pos+1<item->text.size() && item->text[pos]!=L'\t'; ++pos) {
					if(item->text[pos]!=L'&') continue;
					if(item->text[pos+1]==L'&') { ++pos; continue; }
					if(::CompareStringOrdinal(&item->text[pos+1],1,&key,1,TRUE)==CSTR_EQUAL) {
						if(first<0) first=index; if(current>=0 && index>current && next<0) next=index; ++matches;
					}
					break;
				}
			}
			if(matches==1) return MAKELRESULT(first,MNC_EXECUTE);
			if(matches>1) return MAKELRESULT(next>=0?next:first,MNC_SELECT);
			return MAKELRESULT(0,MNC_IGNORE);
		}
		if(message==WM_MEASUREITEM) {
			if(self->m_diagnostics) {
				const ULONG_PTR count=reinterpret_cast<ULONG_PTR>(::GetPropW(window,L"FBE.Test.MenuMeasureMessages"));
				::SetPropW(window,L"FBE.Test.MenuMeasureMessages",reinterpret_cast<HANDLE>(count+1));
			}
			auto* measure=reinterpret_cast<MEASUREITEMSTRUCT*>(lParam); auto* item=reinterpret_cast<Item*>(measure->itemData);
			if(measure->CtlType==ODT_MENU && self->Owns(item)) {
				if(self->m_diagnostics) {
					const ULONG_PTR matched=reinterpret_cast<ULONG_PTR>(::GetPropW(window,L"FBE.Test.MenuMeasureMatched"));
					::SetPropW(window,L"FBE.Test.MenuMeasureMatched",reinterpret_cast<HANDLE>(matched+1));
				}
				HDC dc=::GetDC(window); SIZE labelSize={}, shortcutSize={};
				if(dc) {
					const size_t tab=item->text.find(L'\t');
					const int labelLength=static_cast<int>(tab==std::wstring::npos?item->text.size():tab);
					::GetTextExtentPoint32W(dc,item->text.c_str(),labelLength,&labelSize);
					if(tab!=std::wstring::npos) ::GetTextExtentPoint32W(dc,item->text.c_str()+tab+1,static_cast<int>(item->text.size()-tab-1),&shortcutSize);
					::ReleaseDC(window,dc);
				}
				const bool ribbon = self->m_ribbonGlyph != nullptr;
				const int contentWidth = labelSize.cx + shortcutSize.cx + self->m_iconSize + self->Scale(ribbon ? 76 : 64);
				measure->itemWidth=static_cast<UINT>(ribbon ? (std::max)(contentWidth,self->Scale(236)) : contentWidth);
				measure->itemHeight=static_cast<UINT>(item->separator ? self->Scale(ribbon ? 10 : 8) :
					(std::max)(self->Scale(ribbon ? 29 : 24), self->m_iconSize+self->Scale(8)));
				return TRUE;
			}
		}
		if(message==WM_DRAWITEM) {
			auto* draw=reinterpret_cast<DRAWITEMSTRUCT*>(lParam); auto* item=reinterpret_cast<Item*>(draw->itemData);
			if(draw->CtlType==ODT_MENU && self->Owns(item)) {
				const bool selected=(draw->itemState&ODS_SELECTED)!=0, disabled=(draw->itemState&(ODS_DISABLED|ODS_GRAYED))!=0;
				::FillRect(draw->hDC,&draw->rcItem,ThemeManager::Brush(selected?THEME_COLOR_SELECTION_BACKGROUND:THEME_COLOR_CONTROL));
				const bool ribbon = self->m_ribbonGlyph != nullptr;
				RECT text=draw->rcItem; text.left+=self->m_iconSize+self->Scale(ribbon ? 24 : 14); text.right-=self->Scale(ribbon ? 24 : 18);
				if(item->separator) { RECT line=text; line.top=(line.top+line.bottom)/2; line.bottom=line.top+1; ::FillRect(draw->hDC,&line,ThemeManager::Brush(THEME_COLOR_SEPARATOR)); return TRUE; }
				::SetBkMode(draw->hDC,TRANSPARENT); ::SetTextColor(draw->hDC,disabled?ThemeManager::DisabledTextColor():selected?ThemeManager::SelectionTextColor():ThemeManager::TextColor());
				const size_t tab=item->text.find(L'\t'); const std::wstring label=item->text.substr(0,tab);
				::DrawTextW(draw->hDC,label.c_str(),static_cast<int>(label.size()),&text,DT_SINGLELINE|DT_VCENTER|DT_LEFT);
				if(tab!=std::wstring::npos) {
					if(ribbon && !disabled && !selected) ::SetTextColor(draw->hDC,ThemeManager::SecondaryTextColor());
					const std::wstring shortcut=item->text.substr(tab+1);
					::DrawTextW(draw->hDC,shortcut.c_str(),static_cast<int>(shortcut.size()),&text,DT_SINGLELINE|DT_VCENTER|DT_RIGHT|DT_NOPREFIX);
				}
				const COLORREF foreground=disabled?ThemeManager::DisabledTextColor():selected?ThemeManager::SelectionTextColor():ThemeManager::TextColor();
				if(item->submenu) {
					const int x=draw->rcItem.right-self->Scale(9), y=(draw->rcItem.top+draw->rcItem.bottom)/2, half=(std::max)(2,self->Scale(3));
					POINT arrow[]={{x-half,y-half},{x-half,y+half},{x+half,y}}; HBRUSH brush=::CreateSolidBrush(foreground);
					if(brush) { HGDIOBJ oldBrush=::SelectObject(draw->hDC,brush), oldPen=::SelectObject(draw->hDC,::GetStockObject(NULL_PEN)); ::Polygon(draw->hDC,arrow,_countof(arrow)); ::SelectObject(draw->hDC,oldPen); ::SelectObject(draw->hDC,oldBrush); ::DeleteObject(brush); }
				}
				const int glyphX = draw->rcItem.left + self->Scale(ribbon ? 10 : 5);
				const int glyphY = draw->rcItem.top + (draw->rcItem.bottom-draw->rcItem.top-self->m_iconSize)/2;
				const RECT glyph = {glyphX, glyphY, glyphX+self->m_iconSize, glyphY+self->m_iconSize};
				const bool checked = (draw->itemState & ODS_CHECKED) != 0;
				if(ribbon && checked) {
					RECT frame = glyph;
					::InflateRect(&frame, self->Scale(3), self->Scale(3));
					CBrush outline(::CreateSolidBrush(foreground));
					if(!outline.IsNull()) ::FrameRect(draw->hDC, &frame, outline);
				}
				if(ribbon && !item->submenu && self->m_ribbonGlyph(draw->hDC,item->command,glyph,foreground))
					return TRUE;
				if(checked && !item->bitmap) {
					HPEN pen=::CreatePen(PS_SOLID,(std::max)(1,self->Scale(1)),foreground);
					if(pen) { HGDIOBJ old=::SelectObject(draw->hDC,pen); const int x=draw->rcItem.left+self->Scale(7), y=(draw->rcItem.top+draw->rcItem.bottom)/2;
						::MoveToEx(draw->hDC,x,y,NULL); ::LineTo(draw->hDC,x+self->Scale(3),y+self->Scale(3)); ::LineTo(draw->hDC,x+self->Scale(9),y-self->Scale(4)); ::SelectObject(draw->hDC,old); ::DeleteObject(pen); }
				}
				BITMAP bitmap={}; if(item->bitmap && ::GetObjectW(item->bitmap,sizeof(bitmap),&bitmap)==sizeof(bitmap) && bitmap.bmWidth>0 && bitmap.bmHeight>0) {
					HDC source=::CreateCompatibleDC(draw->hDC); if(source) { HGDIOBJ old=::SelectObject(source,item->bitmap); BLENDFUNCTION blend={AC_SRC_OVER,0,255,AC_SRC_ALPHA};
						::AlphaBlend(draw->hDC,glyphX,glyphY,self->m_iconSize,self->m_iconSize,source,0,0,bitmap.bmWidth,bitmap.bmHeight,blend);
						::SelectObject(source,old); ::DeleteDC(source); }
				}
				return TRUE;
			}
		}
		return ::DefSubclassProc(window,message,wParam,lParam);
	}
public:
	ScopedPaletteMenuRenderer(HWND owner,UINT dpi,int iconSize,PopupGlyph ribbonGlyph):m_owner(owner),m_dpi(dpi),m_iconSize(iconSize),m_ribbonGlyph(ribbonGlyph),m_diagnostics(RuntimeTests::IsScenario(L"ui-defects-runtime") || RuntimeTests::IsScenario(L"interface-high-contrast-runtime")) {
		if(m_diagnostics) { ::RemovePropW(owner,L"FBE.Test.MenuMeasureMessages"); ::RemovePropW(owner,L"FBE.Test.MenuMeasureMatched"); }
	}
	bool Install() {
		if(s_active || !::SetWindowSubclass(m_owner,OwnerProc,subclassId,reinterpret_cast<DWORD_PTR>(this))) return false;
		m_installed=true;
		s_active=this; m_measureHook=::SetWindowsHookExW(WH_CALLWNDPROC,MeasureHook,NULL,::GetCurrentThreadId());
		if(!m_measureHook) return false;
		if(m_diagnostics) ::SetPropW(m_owner,L"FBE.Test.MenuRenderActive",reinterpret_cast<HANDLE>(1));
		return true;
	}
	bool CreateSnapshot(PaletteMenuSnapshot& snapshot, HMENU menu) { m_snapshot=&snapshot; return snapshot.Create(menu,Transform,this); }
	~ScopedPaletteMenuRenderer() { if(!m_installed) return; if(m_measureHook) ::UnhookWindowsHookEx(m_measureHook); if(s_active==this) s_active=NULL; ::RemoveWindowSubclass(m_owner,OwnerProc,subclassId); if(m_diagnostics) { ::RemovePropW(m_owner,L"FBE.Test.MenuMeasureMessages"); ::RemovePropW(m_owner,L"FBE.Test.MenuMeasureMatched"); ::RemovePropW(m_owner,L"FBE.Test.MenuMeasureTarget"); ::RemovePropW(m_owner,L"FBE.Test.MenuMeasureThreadCount"); ::RemovePropW(m_owner,L"FBE.Test.MenuRenderActive"); } }
};
thread_local ScopedPaletteMenuRenderer* ScopedPaletteMenuRenderer::s_active=NULL;

UINT TrackRibbonPopupMenu(HMENU menu, UINT flags, int x, int y, HWND owner, PopupGlyph ribbonGlyph)
{
	if(menu == NULL || !::IsWindow(owner)) return 0;
	const UINT dpi = UiMetrics::DpiForWindow(owner);
	const int iconSize = UiMetrics::ScaleForDpi(16, _Settings.InterfaceIconDpi(dpi));
	ScopedNativeMenuBitmaps bitmaps;
	bitmaps.Apply(menu, iconSize, _Settings.GetInterfaceIconScale() != 0);
	ScopedPaletteMenuBackground background;
	if(UsesPaletteSurface()) background.Apply(menu);
	if(UsesPaletteSurface() || (ribbonGlyph && !IsHighContrast())) {
		ScopedPaletteMenuRenderer renderer(owner,dpi,iconSize,ribbonGlyph);
		PaletteMenuSnapshot snapshot;
		if(renderer.Install() && renderer.CreateSnapshot(snapshot,menu)) {
			const bool diagnostics=RuntimeTests::IsScenario(L"ui-defects-runtime");
			if(diagnostics) {
				::SetPropW(owner,L"FBE.Test.MenuSnapshotRoot",snapshot.Root());
				MENUITEMINFOW debug={}; debug.cbSize=sizeof(debug); debug.fMask=MIIM_FTYPE|MIIM_DATA;
				if(::GetMenuItemInfoW(snapshot.Root(),0,TRUE,&debug)) {
					::SetPropW(owner,L"FBE.Test.MenuSnapshotType",reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(debug.fType)));
					::SetPropW(owner,L"FBE.Test.MenuSnapshotData",reinterpret_cast<HANDLE>(debug.dwItemData));
				}
			}
			const UINT result=::TrackPopupMenuEx(snapshot.Root(),flags|TPM_RETURNCMD,x,y,owner,NULL);
			if(diagnostics) { ::RemovePropW(owner,L"FBE.Test.MenuSnapshotType"); ::RemovePropW(owner,L"FBE.Test.MenuSnapshotData"); ::RemovePropW(owner,L"FBE.Test.MenuSnapshotRoot"); }
			return result;
		}
	}
	return ::TrackPopupMenuEx(menu, flags | TPM_RETURNCMD, x, y, owner, NULL);
}

UINT TrackPopupMenu(HMENU menu, UINT flags, int x, int y, HWND owner)
{
	return TrackRibbonPopupMenu(menu, flags, x, y, owner, nullptr);
}

void AdaptSubtitleGlyph(HBITMAP bitmap)
{
	AdaptSubtitleGlyph(bitmap, IsDark() && !IsHighContrast());
}

void AdaptSubtitleGlyph(HBITMAP bitmap, bool darkPalette)
{
	if(!darkPalette) return;
	DIBSECTION section = {};
	if(::GetObject(bitmap, sizeof(section), &section) != sizeof(section) || !section.dsBm.bmBits || section.dsBm.bmBitsPixel != 32) return;
	DWORD* pixels = static_cast<DWORD*>(section.dsBm.bmBits);
	const int count = section.dsBm.bmWidth * abs(section.dsBmih.biHeight);
	for(int i = 0; i < count; ++i) {
		const DWORD coverage = pixels[i] >> 24;
		// Strengthen the stroke core, with negligible amplification at the edge.
		const DWORD alpha = coverage + ((255 - coverage) * coverage * coverage + 32512) / 65025;
		const DWORD red = (146 * alpha + 127) / 255, green = (235 * alpha + 127) / 255, blue = (165 * alpha + 127) / 255;
		pixels[i] = (alpha << 24) | (red << 16) | (green << 8) | blue;
	}
}

void RegisterNativeMenuBitmap(UINT command, HBITMAP bitmap, bool darkOnly, bool preserveColors)
{
	if(command != 0 && bitmap != NULL) {
		g_nativeMenuBitmaps[command] = {bitmap, darkOnly, preserveColors};
		++g_nativeMenuGeneration;
	}
}

HBITMAP NativeMenuBitmap(UINT command)
{
	const auto entry = g_nativeMenuBitmaps.find(command);
	return entry == g_nativeMenuBitmaps.end() ? NULL : entry->second.image;
}

void UnregisterNativeMenuBitmap(UINT command)
{
	if(g_nativeMenuBitmaps.erase(command)) ++g_nativeMenuGeneration;
}

int MessageBox(HWND owner, LPCWSTR message, LPCWSTR caption, UINT type)
{
	// FBE's custom surface intentionally handles only ordinary in-process
	// messages.  Service/system-modal requests retain their Windows semantics.
	const UINT supportedFlags = MB_TYPEMASK | MB_ICONMASK | MB_DEFMASK;
	if(!IsDark() || IsHighContrastEnabled() || (type & (MB_SYSTEMMODAL | MB_SERVICE_NOTIFICATION)) != 0 ||
		(type & ~supportedFlags) != 0)
		return ::MessageBoxW(owner, message, caption, type);
	switch(type & MB_ICONMASK)
	{
	case 0: case MB_ICONHAND: case MB_ICONQUESTION: case MB_ICONEXCLAMATION: case MB_ICONASTERISK: break;
	default: return ::MessageBoxW(owner, message, caption, type);
	}
	ThemedMessageDialog dialog(owner ? owner : ::GetActiveWindow(), message, caption, type);
	bool allowNativeFallback = false;
	const int result = dialog.Show(allowNativeFallback);
	return allowNativeFallback ? ::MessageBoxW(owner, message, caption, type) : result;
}

HRESULT TaskDialogIndirect(const TASKDIALOGCONFIG& config, int* button, int* radioButton, BOOL* verification)
{
	TaskDialogCallbackState state = { config.pfCallback, config.lpCallbackData };
	TASKDIALOGCONFIG themed = config;
	themed.pfCallback = ThemedTaskDialogCallback;
	themed.lpCallbackData = reinterpret_cast<LONG_PTR>(&state);
	return ::TaskDialogIndirect(&themed, button, radioButton, verification);
}

void SetSelectedTheme(InterfaceTheme theme)
{
	if(theme < INTERFACE_THEME_AUTOMATIC || theme > INTERFACE_THEME_DARK)
		theme = INTERFACE_THEME_AUTOMATIC;
	const bool wasDark = IsDark();
	const bool wasHighContrast = g_highContrast;
	g_selected = theme;
	g_systemDark = ReadAppsUseLightTheme();
	g_highContrast = IsHighContrastEnabled();
	const bool systemPaletteChanged = UpdateSystemPalette();
	const bool effectiveChanged = wasDark != IsDark() || wasHighContrast != g_highContrast;
	const bool needsBrushes = g_windowBrush == NULL;
	EnsureThemeCbtHook();
	if(effectiveChanged || needsBrushes) ApplyPreferredAppMode(IsDark(), g_highContrast);
	if(effectiveChanged || systemPaletteChanged || needsBrushes)
	{
		AdvanceThemeGeneration();
		RebuildBrushes();
	}
}

const wchar_t* NamedPaletteId(InterfacePalette palette)
{
	static const wchar_t* const legacy[] = { L"classic", L"graphite", L"navy", L"sepia" };
	if(palette >= INTERFACE_PALETTE_CLASSIC && palette < INTERFACE_PALETTE_CATPPUCCIN_LATTE) return legacy[palette];
	const int index = static_cast<int>(palette) - INTERFACE_PALETTE_CATPPUCCIN_LATTE;
	return index >= 0 && index < static_cast<int>(_countof(kPopularInterfacePalettes)) ? kPopularInterfacePalettes[index].id : L"classic";
}
const wchar_t* NamedPaletteName(InterfacePalette palette)
{
	const int index = static_cast<int>(palette) - INTERFACE_PALETTE_CATPPUCCIN_LATTE;
	return index >= 0 && index < static_cast<int>(_countof(kPopularInterfacePalettes)) ? kPopularInterfacePalettes[index].name : NamedPaletteId(palette);
}
bool FindNamedPalette(const CString& id, InterfacePalette& palette)
{
	for(int index = 0; index < INTERFACE_PALETTE_COUNT; ++index) if(id == NamedPaletteId(static_cast<InterfacePalette>(index))) {
		palette = static_cast<InterfacePalette>(index); return true;
	}
	return false;
}
bool NamedPaletteIsDark(InterfacePalette palette)
{
	if(palette == INTERFACE_PALETTE_GRAPHITE || palette == INTERFACE_PALETTE_NAVY) return true;
	const int index = static_cast<int>(palette) - INTERFACE_PALETTE_CATPPUCCIN_LATTE;
	return index >= 0 && index < static_cast<int>(_countof(kPopularInterfacePalettes)) && kPopularInterfacePalettes[index].dark;
}
bool CopyNamedPaletteColors(InterfacePalette palette, CustomPalette& destination)
{
	const int index = static_cast<int>(palette) - INTERFACE_PALETTE_CATPPUCCIN_LATTE;
	if(index < 0 || index >= static_cast<int>(_countof(kPopularInterfacePalettes))) return false;
	destination.base = kPopularInterfacePalettes[index].dark ? CustomPaletteBase::Dark : CustomPaletteBase::Light;
	for(int role = 0; role < THEME_COLOR_COUNT; ++role) { destination.present[role] = true; destination.colors[role] = kPopularInterfacePalettes[index].colors[role]; }
	return true;
}

InterfaceTheme GetSelectedTheme() { return g_selected; }
bool IsDarkModeSupported() { return SupportsDarkMode(); }
bool IsSystemDark() { return SupportsDarkMode() && g_systemDark; }
bool UsesSystemDarkVariant(const CustomPalette& palette)
{
	return palette.systemDarkColors && IsSystemDark();
}
bool IsDark() {
	if(!SupportsDarkMode()) return false;
	const CustomPalette* custom = g_previewContext ? g_previewContext->custom : (g_customPaletteActive ? &g_customPalette : NULL);
	const InterfacePalette palette = g_previewContext ? g_previewContext->palette : g_namedPalette;
	const InterfaceTheme theme = g_previewContext ? g_previewContext->theme : g_selected;
	if(custom && custom->base == CustomPaletteBase::Dark) return true;
	if(custom && custom->base == CustomPaletteBase::Light) return UsesSystemDarkVariant(*custom);
	if(palette != INTERFACE_PALETTE_CLASSIC) return NamedPaletteIsDark(palette);
	return theme == INTERFACE_THEME_DARK || (theme == INTERFACE_THEME_AUTOMATIC && g_systemDark);
}
bool UsesPaletteSurface() { return !IsHighContrastEnabled() && (IsDark() || g_customPaletteActive || g_namedPalette != INTERFACE_PALETTE_CLASSIC); }
InterfacePalette GetNamedPalette() { return g_namedPalette; }
bool IsCustomPaletteActive() { return g_customPaletteActive; }
bool GetCustomPalette(CustomPalette& palette) { if(!g_customPaletteActive) return false; palette = g_customPalette; return true; }
bool SetNamedPalette(InterfacePalette palette)
{
	if(palette < INTERFACE_PALETTE_CLASSIC || palette >= INTERFACE_PALETTE_COUNT) return false;
	if(!SupportsDarkMode() && NamedPaletteIsDark(palette)) return false;
	if(palette == g_namedPalette && !g_customPaletteActive) return true;
	const bool wasDark = IsDark();
	g_customPaletteActive = false;
	g_namedPalette = palette;
	if(wasDark != IsDark()) ApplyPreferredAppMode(IsDark(), g_highContrast);
	AdvanceThemeGeneration();
	RebuildBrushes();
	return true;
}
bool SetCustomPalette(const CustomPalette& palette)
{
	CustomPalette validated; std::wstring error;
	if(!ParseCustomPalette(SerializeCustomPalette(palette), validated, error) || validated.id != palette.id ||
		validated.name != palette.name || validated.base != palette.base) return false;
	const auto sameColors = [](const CustomPaletteColors& left, const CustomPaletteColors& right) {
		for(int role = 0; role < THEME_COLOR_COUNT; ++role)
			if(left.present[role] != right.present[role] || (left.present[role] && left.colors[role] != right.colors[role])) return false;
		return true;
	};
	if(!sameColors(validated, palette) ||
		(palette.systemDarkColors && !sameColors(*validated.systemDarkColors, *palette.systemDarkColors))) return false;
	const bool dark = palette.base == CustomPaletteBase::Dark || palette.base == CustomPaletteBase::Graphite || palette.base == CustomPaletteBase::Navy;
	if(dark && !SupportsDarkMode()) return false;
	const bool wasDark = IsDark();
	g_namedPalette = palette.base == CustomPaletteBase::Graphite ? INTERFACE_PALETTE_GRAPHITE :
		palette.base == CustomPaletteBase::Navy ? INTERFACE_PALETTE_NAVY :
		palette.base == CustomPaletteBase::Sepia ? INTERFACE_PALETTE_SEPIA : INTERFACE_PALETTE_CLASSIC;
	g_customPalette = validated;
	g_customPaletteActive = true;
	if(wasDark != IsDark()) ApplyPreferredAppMode(IsDark(), g_highContrast);
	AdvanceThemeGeneration();
	RebuildBrushes();
	return true;
}
bool IsHighContrast() { return g_highContrast; }
bool PreviewColors(InterfaceTheme theme, InterfacePalette palette, const CustomPalette* custom, COLORREF* colors)
{
	if(!colors) return false;
	if(custom) {
		palette = custom->base == CustomPaletteBase::Graphite ? INTERFACE_PALETTE_GRAPHITE :
			custom->base == CustomPaletteBase::Navy ? INTERFACE_PALETTE_NAVY :
			custom->base == CustomPaletteBase::Sepia ? INTERFACE_PALETTE_SEPIA : INTERFACE_PALETTE_CLASSIC;
	}
	const PreviewContext context = { theme, palette, custom };
	const PreviewContext* previous = g_previewContext; g_previewContext = &context;
	const bool dark = IsDark();
	for(int role = 0; role < THEME_COLOR_COUNT; ++role) colors[role] = Color(static_cast<ThemeColorRole>(role));
	g_previewContext = previous;
	return dark;
}
void ResetApplyDiagnostics() { g_applyDiagnostics = {}; g_recordApplyDiagnostics = true; }
ApplyDiagnostics GetApplyDiagnostics() { return g_applyDiagnostics; }
namespace {
COLORREF MixPaletteColor(COLORREF first, COLORREF second, int percent)
{
	const auto channel = [percent](int a, int b) { return (a * (100 - percent) + b * percent + 50) / 100; };
	return RGB(channel(GetRValue(first), GetRValue(second)),
		channel(GetGValue(first), GetGValue(second)), channel(GetBValue(first), GetBValue(second)));
}

double PaletteLuminance(COLORREF color)
{
	const auto linear = [](BYTE value) {
		const double channel = value / 255.0;
		return channel <= 0.04045 ? channel / 12.92 : std::pow((channel + 0.055) / 1.055, 2.4);
	};
	return 0.2126 * linear(GetRValue(color)) + 0.7152 * linear(GetGValue(color)) + 0.0722 * linear(GetBValue(color));
}

COLORREF EnsurePaletteContrast(COLORREF seed, COLORREF surface, double minimum)
{
	const double reference = PaletteLuminance(surface);
	const auto meetsMinimum = [&](COLORREF candidate) {
		const double luminance = PaletteLuminance(candidate);
		return (max(luminance, reference) + 0.05) / (min(luminance, reference) + 0.05) >= minimum;
	};
	if(meetsMinimum(seed)) return seed;

	const COLORREF endpoint = (reference + 0.05) / 0.05 >= 1.05 / (reference + 0.05) ? RGB(0, 0, 0) : RGB(255, 255, 255);
	int first = 1, last = 100;
	while(first < last) {
		const int middle = (first + last) / 2;
		if(meetsMinimum(MixPaletteColor(seed, endpoint, middle))) last = middle;
		else first = middle + 1;
	}
	return MixPaletteColor(seed, endpoint, first);
}

// Only primary, non-calculable roles are read here. An Automatic role cannot
// depend on another Automatic role.
COLORREF DerivePaletteColor(ThemeColorRole role)
{
	switch(role) {
	case THEME_COLOR_BORDER: {
		const auto surface = Color(THEME_COLOR_CONTROL);
		return EnsurePaletteContrast(MixPaletteColor(surface, Color(THEME_COLOR_TEXT), 36), surface, 3.0);
	}
	case THEME_COLOR_SEPARATOR: {
		const auto surface = Color(THEME_COLOR_WINDOW);
		return EnsurePaletteContrast(MixPaletteColor(surface, Color(THEME_COLOR_TEXT), 22), surface, 1.5);
	}
	case THEME_COLOR_SECONDARY_TEXT:
	case THEME_COLOR_DISABLED_TEXT: {
		const auto surface = Color(THEME_COLOR_WINDOW);
		const bool secondary = role == THEME_COLOR_SECONDARY_TEXT;
		return EnsurePaletteContrast(MixPaletteColor(surface, Color(THEME_COLOR_TEXT), secondary ? 72 : 50),
			surface, secondary ? 4.5 : 3.0);
	}
	case THEME_COLOR_SELECTION_TEXT:
		return EnsurePaletteContrast(Color(THEME_COLOR_TEXT), Color(THEME_COLOR_SELECTION_BACKGROUND), 4.5);
	case THEME_COLOR_HOVER:
	case THEME_COLOR_PRESSED: {
		const bool hovered = role == THEME_COLOR_HOVER;
		const int weight = IsDark() ? (hovered ? 17 : 30) : (hovered ? 10 : 22);
		return EnsurePaletteContrast(MixPaletteColor(Color(THEME_COLOR_CONTROL), Color(THEME_COLOR_ACCENT), weight),
			Color(THEME_COLOR_TEXT), 4.5);
	}
	case THEME_COLOR_FOCUS:
		return EnsurePaletteContrast(Color(THEME_COLOR_ACCENT), Color(THEME_COLOR_CONTROL), 3.0);
	default:
		return Color(THEME_COLOR_TEXT);
	}
}
}

COLORREF Color(ThemeColorRole role)
{
	const CustomPalette* custom = g_previewContext ? g_previewContext->custom : (g_customPaletteActive ? &g_customPalette : NULL);
	const InterfacePalette palette = g_previewContext ? g_previewContext->palette : g_namedPalette;
	if(IsHighContrastEnabled())
	{
		switch(role)
		{
		case THEME_COLOR_WINDOW: return ::GetSysColor(COLOR_WINDOW);
		case THEME_COLOR_CONTROL: return ::GetSysColor(COLOR_BTNFACE);
		case THEME_COLOR_TEXT: case THEME_COLOR_SECONDARY_TEXT: return ::GetSysColor(COLOR_WINDOWTEXT);
		case THEME_COLOR_DISABLED_TEXT: return ::GetSysColor(COLOR_GRAYTEXT);
		case THEME_COLOR_BORDER: return ::GetSysColor(COLOR_WINDOWTEXT);
		case THEME_COLOR_SEPARATOR: return ::GetSysColor(COLOR_3DSHADOW);
		case THEME_COLOR_SELECTION_BACKGROUND: case THEME_COLOR_HOVER: case THEME_COLOR_PRESSED:
		case THEME_COLOR_FOCUS: case THEME_COLOR_ACCENT: return ::GetSysColor(COLOR_HIGHLIGHT);
		case THEME_COLOR_SELECTION_TEXT: return ::GetSysColor(COLOR_HIGHLIGHTTEXT);
		default: return ::GetSysColor(COLOR_WINDOWTEXT);
		}
	}
	if(role >= THEME_COLOR_WINDOW && role < THEME_COLOR_COUNT && custom) {
		const CustomPaletteColors& values = UsesSystemDarkVariant(*custom) ? *custom->systemDarkColors : *custom;
		if(values.present[role]) {
			const auto color = values.colors[role];
			if(color != AutomaticPaletteColor) return color;
			if(SupportsAutomaticPaletteColor(role)) return DerivePaletteColor(role);
		}
	}
	if(role >= THEME_COLOR_WINDOW && role < THEME_COLOR_COUNT && palette >= INTERFACE_PALETTE_CATPPUCCIN_LATTE && palette < INTERFACE_PALETTE_COUNT)
		return kPopularInterfacePalettes[palette - INTERFACE_PALETTE_CATPPUCCIN_LATTE].colors[role];
	if(role >= THEME_COLOR_WINDOW && role < THEME_COLOR_COUNT && palette != INTERFACE_PALETTE_CLASSIC)
	{
		// Role order is fixed by ThemeColorRole; preserve the legacy enum values.
		static const COLORREF graphite[THEME_COLOR_COUNT] = {
			RGB(38,38,38), RGB(53,53,53), RGB(235,235,235), RGB(112,112,112), RGB(78,78,78),
			RGB(195,195,195), RGB(153,153,153), RGB(66,85,102), RGB(255,255,255), RGB(70,70,70),
			RGB(86,86,86), RGB(137,194,236), RGB(137,194,236), RGB(255,128,112), RGB(255,194,102), RGB(112,210,142) };
		static const COLORREF navy[THEME_COLOR_COUNT] = {
			RGB(27,38,54), RGB(37,53,73), RGB(232,239,247), RGB(105,128,155), RGB(66,84,106),
			RGB(191,207,224), RGB(150,170,190), RGB(49,83,119), RGB(255,255,255), RGB(49,70,96),
			RGB(60,86,116), RGB(126,196,255), RGB(126,196,255), RGB(255,134,119), RGB(255,199,110), RGB(122,216,164) };
		static const COLORREF sepia[THEME_COLOR_COUNT] = {
			RGB(246,240,225), RGB(238,229,211), RGB(51,42,33), RGB(142,127,107), RGB(196,183,162),
			RGB(93,78,62), RGB(110,97,82), RGB(208,192,164), RGB(44,35,27), RGB(229,216,193),
			RGB(216,199,172), RGB(104,70,42), RGB(104,70,42), RGB(153,42,34), RGB(124,78,0), RGB(35,106,56) };
		return (palette == INTERFACE_PALETTE_GRAPHITE ? graphite : palette == INTERFACE_PALETTE_NAVY ? navy : sepia)[role];
	}
	if(!IsDark())
	{
		switch(role)
		{
		case THEME_COLOR_WINDOW: return ::GetSysColor(COLOR_WINDOW);
		case THEME_COLOR_CONTROL: return ::GetSysColor(COLOR_BTNFACE);
		case THEME_COLOR_TEXT: return ::GetSysColor(COLOR_WINDOWTEXT);
		case THEME_COLOR_BORDER: return ::GetSysColor(COLOR_3DSHADOW);
		case THEME_COLOR_SEPARATOR: return ::GetSysColor(COLOR_3DLIGHT);
		case THEME_COLOR_SECONDARY_TEXT: return ::GetSysColor(COLOR_GRAYTEXT);
		case THEME_COLOR_DISABLED_TEXT: return ::GetSysColor(COLOR_GRAYTEXT);
		case THEME_COLOR_SELECTION_BACKGROUND: return ::GetSysColor(COLOR_HIGHLIGHT);
		case THEME_COLOR_SELECTION_TEXT: return ::GetSysColor(COLOR_HIGHLIGHTTEXT);
		case THEME_COLOR_HOVER: return RGB(229, 241, 251);
		case THEME_COLOR_PRESSED: return RGB(204, 228, 247);
		case THEME_COLOR_FOCUS: case THEME_COLOR_ACCENT: return RGB(0, 120, 215);
		case THEME_COLOR_ERROR: return RGB(196, 43, 28);
		case THEME_COLOR_WARNING: return RGB(156, 99, 0);
		case THEME_COLOR_SUCCESS: return RGB(16, 124, 16);
		default: return ::GetSysColor(COLOR_WINDOW);
		}
	}
	switch(role)
	{
	case THEME_COLOR_WINDOW: return RGB(32, 32, 32);
	case THEME_COLOR_CONTROL: return RGB(45, 45, 45);
	case THEME_COLOR_TEXT: return RGB(230, 230, 230);
	case THEME_COLOR_BORDER: return RGB(92, 92, 92);
	case THEME_COLOR_SEPARATOR: return RGB(62, 62, 62);
	case THEME_COLOR_SECONDARY_TEXT: return RGB(184, 184, 184);
	case THEME_COLOR_DISABLED_TEXT: return RGB(136, 136, 136);
	case THEME_COLOR_SELECTION_BACKGROUND: return RGB(38, 79, 120);
	case THEME_COLOR_SELECTION_TEXT: return RGB(255, 255, 255);
	case THEME_COLOR_HOVER: return RGB(58, 58, 58);
	case THEME_COLOR_PRESSED: return RGB(72, 72, 72);
	case THEME_COLOR_FOCUS: case THEME_COLOR_ACCENT: return RGB(76, 194, 255);
	case THEME_COLOR_ERROR: return RGB(255, 99, 71);
	case THEME_COLOR_WARNING: return RGB(255, 184, 77);
	case THEME_COLOR_SUCCESS: return RGB(98, 202, 125);
	default: return RGB(32, 32, 32);
	}
}
COLORREF WindowColor() { return Color(THEME_COLOR_WINDOW); }
COLORREF TextColor() { return Color(THEME_COLOR_TEXT); }
COLORREF ControlColor() { return Color(THEME_COLOR_CONTROL); }
COLORREF BorderColor() { return Color(THEME_COLOR_BORDER); }
COLORREF SeparatorColor() { return Color(THEME_COLOR_SEPARATOR); }
COLORREF SecondaryTextColor() { return Color(THEME_COLOR_SECONDARY_TEXT); }
COLORREF DisabledTextColor() { return Color(THEME_COLOR_DISABLED_TEXT); }
COLORREF SelectionBackgroundColor() { return Color(THEME_COLOR_SELECTION_BACKGROUND); }
COLORREF SelectionTextColor() { return Color(THEME_COLOR_SELECTION_TEXT); }
COLORREF HoverColor() { return Color(THEME_COLOR_HOVER); }
COLORREF PressedColor() { return Color(THEME_COLOR_PRESSED); }
COLORREF FocusColor() { return Color(THEME_COLOR_FOCUS); }
COLORREF AccentColor() { return Color(THEME_COLOR_ACCENT); }
COLORREF ErrorColor() { return Color(THEME_COLOR_ERROR); }
COLORREF WarningColor() { return Color(THEME_COLOR_WARNING); }
COLORREF SuccessColor() { return Color(THEME_COLOR_SUCCESS); }
HBRUSH Brush(ThemeColorRole role) { if(!g_brushes[role]) RebuildBrushes(); return g_brushes[role]; }
HBRUSH WindowBrush() { if(!g_windowBrush) RebuildBrushes(); return g_windowBrush; }
HBRUSH ControlBrush() { if(!g_controlBrush) RebuildBrushes(); return g_controlBrush; }

bool UseButtonCustomDraw(HWND button)
{
	// Let the native button notify its owner before any palette painting.
	return ::SetPropW(button, kButtonCustomDrawProperty, reinterpret_cast<HANDLE>(1)) != FALSE;
}

void ApplyToWindow(HWND window)
{
	if(!::IsWindow(window) || IsNativeFileDialogWindow(window)) return;
	ApplyWindowSurface(window);
	// EnumChildWindows already visits every descendant. Its callback must not
	// recursively enumerate again; state set on each HWND also suppresses any
	// nested calls made by WM_FBE_THEMECHANGED handlers.
	::EnumChildWindows(window, ApplyChild, 0);
}

void ApplyToAllThreadWindows(DWORD threadId)
{
	if(g_windowBrush == NULL) RebuildBrushes();
	::EnumThreadWindows(threadId, ApplyThreadWindow, 0);
}

bool RefreshSystemTheme()
{
	const bool oldDark = IsDark();
	const bool oldHighContrast = g_highContrast;
	g_systemDark = ReadAppsUseLightTheme();
	g_highContrast = IsHighContrastEnabled();
	const bool effectiveChanged = oldDark != IsDark() || oldHighContrast != g_highContrast;
	const bool systemPaletteChanged = UpdateSystemPalette();
	if(!effectiveChanged && !systemPaletteChanged) return false;
	if(effectiveChanged) ApplyPreferredAppMode(IsDark(), g_highContrast);
	AdvanceThemeGeneration();
	RebuildBrushes();
	ApplyToAllThreadWindows(::GetCurrentThreadId());
	return true;
}
}
