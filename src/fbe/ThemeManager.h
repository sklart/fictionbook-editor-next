#pragma once
#include <atlstr.h>
#include <optional>
#include <string>
#include <vector>

class SettingsFileTransaction;

// Interface theme is deliberately independent from BODY editor colours.
enum InterfaceTheme
{
	INTERFACE_THEME_AUTOMATIC = 0,
	INTERFACE_THEME_LIGHT,
	INTERFACE_THEME_DARK
};

// Sent after the effective theme changes.  Windows which own custom drawing
// can use it to discard cached colours and repaint.
#define WM_FBE_THEMECHANGED (WM_APP + 0x146)

enum ThemeColorRole
{
	THEME_COLOR_WINDOW = 0,
	THEME_COLOR_CONTROL,
	THEME_COLOR_TEXT,
	THEME_COLOR_BORDER,
	THEME_COLOR_SEPARATOR,
	THEME_COLOR_SECONDARY_TEXT,
	THEME_COLOR_DISABLED_TEXT,
	THEME_COLOR_SELECTION_BACKGROUND,
	THEME_COLOR_SELECTION_TEXT,
	THEME_COLOR_HOVER,
	THEME_COLOR_PRESSED,
	THEME_COLOR_FOCUS,
	THEME_COLOR_ACCENT,
	THEME_COLOR_ERROR,
	THEME_COLOR_WARNING,
	THEME_COLOR_SUCCESS,
	THEME_COLOR_COUNT
};

// Named palettes are separate from the persisted Windows appearance mode.
// Classic preserves the existing Automatic/Light/Dark behaviour.
enum InterfacePalette
{
	INTERFACE_PALETTE_CLASSIC = 0,
	INTERFACE_PALETTE_GRAPHITE,
	INTERFACE_PALETTE_NAVY,
	INTERFACE_PALETTE_SEPIA,
	INTERFACE_PALETTE_CATPPUCCIN_LATTE,
	INTERFACE_PALETTE_CATPPUCCIN_MOCHA,
	INTERFACE_PALETTE_SOLARIZED_DARK,
	INTERFACE_PALETTE_SOLARIZED_LIGHT,
	INTERFACE_PALETTE_EVERFOREST_DARK,
	INTERFACE_PALETTE_EVERFOREST_LIGHT,
	INTERFACE_PALETTE_ROSE_PINE_MOON,
	INTERFACE_PALETTE_DRACULA,
	INTERFACE_PALETTE_CATPPUCCIN_FRAPPE,
	INTERFACE_PALETTE_CATPPUCCIN_MACCHIATO,
	INTERFACE_PALETTE_HIGH_CONTRAST_LIGHT,
	INTERFACE_PALETTE_HIGH_CONTRAST_DARK,
	INTERFACE_PALETTE_FOREST,
	INTERFACE_PALETTE_PLUM,
	INTERFACE_PALETTE_TURQUOISE_LIGHT,
	INTERFACE_PALETTE_TOKYO_NIGHT,
	INTERFACE_PALETTE_TOKYO_NIGHT_STORM,
	INTERFACE_PALETTE_NORD,
	INTERFACE_PALETTE_COUNT
};

namespace ThemeManager
{
	enum class CustomPaletteBase { Light, Dark, Graphite, Navy, Sepia };
	struct CustomPaletteColors
	{
		bool present[THEME_COLOR_COUNT] = {};
		COLORREF colors[THEME_COLOR_COUNT] = {};
	};
	struct CustomPalette : CustomPaletteColors
	{
		std::wstring id, name, author, description;
		CustomPaletteBase base = CustomPaletteBase::Light;
		std::optional<CustomPaletteColors> systemDarkColors;
	};
	bool IsSystemDark();
	bool UsesSystemDarkVariant(const CustomPalette& palette);
	constexpr COLORREF AutomaticPaletteColor = 0xfe000000UL;
	bool SupportsAutomaticPaletteColor(ThemeColorRole role);
	const wchar_t* CustomPaletteRoleId(ThemeColorRole role);
	bool ParseCustomPalette(const std::wstring& json, CustomPalette& result, std::wstring& error);
	std::wstring SerializeCustomPalette(const CustomPalette& palette);
	bool LoadCustomPaletteFromFile(const CString& path, CustomPalette& palette, std::wstring& error);
	bool ExportCustomPaletteToFile(const CString& path, const CustomPalette& palette, std::wstring& error);
	bool CustomPaletteIdAvailable(const std::wstring& id);
	bool PrepareCustomPaletteSave(const CustomPalette& palette, bool overwrite, SettingsFileTransaction& transaction, std::wstring& error);
	bool SaveCustomPaletteToProfile(const CustomPalette& palette, bool overwrite, std::wstring& error);
	bool IsValidCustomPaletteId(const std::wstring& id);
	bool LoadCustomPaletteFromProfile(const std::wstring& id, CustomPalette& palette, std::wstring& error);
	bool PrepareCustomPaletteDelete(const std::wstring& id, SettingsFileTransaction& transaction, std::wstring& error);
	bool DeleteCustomPaletteFromProfile(const std::wstring& id, std::wstring& error);
	std::vector<CustomPalette> ListCustomPalettesInProfile();
	bool GetProfilePaletteDirectory(CString& directory, bool create, std::wstring& error);
	bool OpenCustomPaletteDirectory(HWND owner, std::wstring& error);
	struct ApplyDiagnostics
	{
		ULONGLONG applied;
		ULONGLONG skipped;
		ULONGLONG reentrant;
		LONGLONG themeMessageUser;
		LONGLONG nativePaletteUser;
		LONGLONG fbeMessageUser;
		LONGLONG redrawUser;
	};
	void ResetApplyDiagnostics();
	ApplyDiagnostics GetApplyDiagnostics();
	void SetSelectedTheme(InterfaceTheme theme);
	InterfaceTheme GetSelectedTheme();
	const wchar_t* NamedPaletteId(InterfacePalette palette);
	const wchar_t* NamedPaletteName(InterfacePalette palette);
	bool FindNamedPalette(const CString& id, InterfacePalette& palette);
	bool NamedPaletteIsDark(InterfacePalette palette);
	bool CopyNamedPaletteColors(InterfacePalette palette, CustomPalette& destination);
	bool SetNamedPalette(InterfacePalette palette);
	InterfacePalette GetNamedPalette();
	bool SetCustomPalette(const CustomPalette& palette);
	bool IsCustomPaletteActive();
	bool GetCustomPalette(CustomPalette& palette);
	bool IsDark();
	// FBE-owned surfaces use palette colors independently of native dark mode.
	bool UsesPaletteSurface();
	bool IsDarkModeSupported();
	bool IsHighContrast();
	COLORREF Color(ThemeColorRole role);
	bool PreviewColors(InterfaceTheme theme, InterfacePalette palette, const CustomPalette* custom, COLORREF* colors);
	COLORREF WindowColor();
	COLORREF TextColor();
	COLORREF ControlColor();
	COLORREF BorderColor();
	COLORREF SeparatorColor();
	COLORREF SecondaryTextColor();
	COLORREF DisabledTextColor();
	COLORREF SelectionBackgroundColor();
	COLORREF SelectionTextColor();
	COLORREF HoverColor();
	COLORREF PressedColor();
	COLORREF FocusColor();
	COLORREF AccentColor();
	COLORREF ErrorColor();
	COLORREF WarningColor();
	COLORREF SuccessColor();
	HBRUSH Brush(ThemeColorRole role);
	HBRUSH WindowBrush();
	HBRUSH ControlBrush();

	// Keeps FBE-owned native popups on the effective app palette.  The native
	// renderer remains system-owned in Light and High Contrast.
	UINT TrackPopupMenu(HMENU menu, UINT flags, int x, int y, HWND owner);
	// Registers a bitmap whose lifetime is owned by the caller.  The bitmap is
	// attached recursively immediately before an FBE native popup is shown.
	void RegisterNativeMenuBitmap(UINT command, HBITMAP bitmap, bool darkOnly = false, bool preserveColors = false);
	void AdaptSubtitleGlyph(HBITMAP bitmap);
	void AdaptSubtitleGlyph(HBITMAP bitmap, bool darkPalette);
	HBITMAP NativeMenuBitmap(UINT command);
	void UnregisterNativeMenuBitmap(UINT command);
	// FBE-owned replacement for ordinary confirmation and error message boxes.
	// Light and High Contrast deliberately keep the native system dialog.
	int MessageBox(HWND owner, LPCWSTR message, LPCWSTR caption, UINT type);
	// Applies the theme as soon as a TaskDialog has a valid HWND, while keeping
	// a caller-provided callback and its data intact.
	HRESULT TaskDialogIndirect(const TASKDIALOGCONFIG& config, int* button, int* radioButton, BOOL* verification);

	// Applies the appropriate system theme, DWM title-bar attribute and colours
	// to a window and all its children.  Safe to call on Windows 7.
	void ApplyToWindow(HWND window);
	bool UseButtonCustomDraw(HWND button);
	// Remove application palette overrides when system accessibility colours take precedence.
	void RestoreSystemControlColors(HWND window);
	void ApplyToAllThreadWindows(DWORD threadId);
	// Returns true when the effective theme, contrast mode, or system colours changed.
	bool RefreshSystemTheme();
}
