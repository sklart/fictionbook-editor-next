#pragma once

#include <atlhost.h>
#include "..\\..\\ThemeManager.h"
#include "..\\..\\extras\\ColorButton.h"
#include "..\\..\\resource.h"
#include "SettingsPageLifecycle.h"
#include "SettingsTooltips.h"
#include "..\\EditorBackgrounds.h"

#ifndef WM_DPICHANGED_AFTERPARENT
#define WM_DPICHANGED_AFTERPARENT 0x02E3
#endif

class CEditorBackgroundPreview : public CWindowImpl<CEditorBackgroundPreview, CStatic>
{
	friend class CMainFrame; // Runtime settings/preview regression probes.
	HBITMAP m_bitmap = NULL;
	bool m_bitmapHasAlpha = false;
	HFONT m_font = NULL;
	COLORREF m_foreground = RGB(0, 0, 0);
	COLORREF m_background = RGB(255, 255, 255);
	CString m_text;
	CString m_softHyphenLabel;
	COLORREF m_softHyphenColor = RGB(0, 95, 155);
	bool m_showSoftHyphens = false;
	CString m_face;
	CString m_layout;
	int m_size = 12;
	UINT m_fontDpi = 0;
	int m_wheelDelta = 0;
	void EnsureFontForDpi();
	int PaintPreview(HDC dc, const RECT& rc, int scroll = 0);
	void ScrollPreview(int command, int lines = 1);
public:
	DECLARE_WND_SUPERCLASS(NULL, WC_STATIC)
	BEGIN_MSG_MAP(CEditorBackgroundPreview)
		MESSAGE_HANDLER(WM_PAINT, OnPaint)
		MESSAGE_HANDLER(WM_VSCROLL, OnVScroll)
		MESSAGE_HANDLER(WM_MOUSEWHEEL, OnMouseWheel)
		MESSAGE_HANDLER(WM_LBUTTONDOWN, OnClick)
		MESSAGE_HANDLER(WM_KEYDOWN, OnKeyDown)
		MESSAGE_HANDLER(WM_GETDLGCODE, OnGetDlgCode)
		MESSAGE_HANDLER(WM_SETFOCUS, OnFocusChanged)
		MESSAGE_HANDLER(WM_KILLFOCUS, OnFocusChanged)
		MESSAGE_HANDLER(WM_SIZE, OnFocusChanged)
		MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBackground)
		MESSAGE_HANDLER(WM_DESTROY, OnDestroy)
	END_MSG_MAP()
	void SetPreview(HBITMAP bitmap, bool bitmapHasAlpha, const CString& face, int size, COLORREF foreground, COLORREF background,
		const CString& layout, const CString& text, const CString& softHyphenLabel, COLORREF softHyphenColor);
	void SetShowSoftHyphens(bool show);
	LRESULT OnPaint(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnVScroll(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnMouseWheel(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnClick(UINT, WPARAM, LPARAM, BOOL& handled) { SetFocus(); handled = FALSE; return 0; }
	LRESULT OnKeyDown(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnGetDlgCode(UINT, WPARAM, LPARAM, BOOL&) { return DLGC_WANTARROWS; }
	LRESULT OnFocusChanged(UINT, WPARAM, LPARAM, BOOL& handled) { Invalidate(); handled = FALSE; return 0; }
	LRESULT OnEraseBackground(UINT, WPARAM, LPARAM, BOOL&) { return 1; }
	LRESULT OnDestroy(UINT, WPARAM, LPARAM, BOOL&);
};

class CSettingsEditorPage : public CAxDialogImpl<CSettingsEditorPage>, public ISettingsPage
{
	friend class CMainFrame; // Runtime settings/preview regression probes.
	CColorButton m_foreground;
	CColorButton m_background;
	CComboBox m_fonts;
	CComboBox m_fontSize;
	int m_previewFontSize = 12;
	CComboBox m_nbspCharacter;
	CComboBox m_backgroundImage;
	CComboBox m_backgroundLayout;
	CEditorBackgroundPreview m_backgroundPreview;
	std::vector<EditorBackgroundDescriptor> m_builtInBackgrounds;
	CString m_customBackgroundPath;
	CString m_cachedBackgroundPath;
	HBITMAP m_cachedBackgroundBitmap = NULL;
	bool m_cachedBackgroundHasAlpha = false;
	ULONGLONG m_cachedBackgroundSize = 0;
	FILETIME m_cachedBackgroundLastWriteTime = {};
	bool m_cachedBackgroundValid = false;
	unsigned int m_cachedBackgroundLoadCount = 0;
	bool m_missingSavedBackground = false;
	bool m_backgroundSelectionChanged = false;
	bool m_nbspDisplayLocked = false;
	CSettingsTooltips m_tooltips;

public:
	explicit CSettingsEditorPage(bool nbspDisplayLocked = false) : m_nbspDisplayLocked(nbspDisplayLocked) {}
	~CSettingsEditorPage();
	int CurrentPreviewFontSize() const { return m_previewFontSize; }
	CString SelectedFontFamily() const;
	enum { IDD = IDD_SETTINGS_EDITOR };
	BEGIN_MSG_MAP(CSettingsEditorPage)
		MESSAGE_HANDLER(WM_INITDIALOG, OnInitDialog)
		MESSAGE_HANDLER(WM_FBE_THEMECHANGED, OnThemeChanged)
		MESSAGE_HANDLER(WM_SETTINGCHANGE, OnSystemAppearanceChanged)
		MESSAGE_HANDLER(WM_SYSCOLORCHANGE, OnSystemAppearanceChanged)
		MESSAGE_HANDLER(WM_THEMECHANGED, OnSystemAppearanceChanged)
		MESSAGE_HANDLER(WM_DPICHANGED_AFTERPARENT, OnSystemAppearanceChanged)
		COMMAND_HANDLER(IDOK, BN_CLICKED, OnClickedOK)
		COMMAND_HANDLER(IDCANCEL, BN_CLICKED, OnClickedCancel)
		COMMAND_HANDLER(IDC_EDITOR_BACKGROUND_BROWSE, BN_CLICKED, OnBrowseBackground)
		COMMAND_HANDLER(IDC_EDITOR_BACKGROUND_IMAGE, CBN_SELCHANGE, OnBackgroundSelectionChanged)
		COMMAND_HANDLER(IDC_EDITOR_BACKGROUND_LAYOUT, CBN_SELCHANGE, OnBackgroundSelectionChanged)
		COMMAND_HANDLER(IDC_FONT, CBN_SELCHANGE, OnPreviewSettingsChanged)
		COMMAND_HANDLER(IDC_FONT_SIZE, CBN_SELCHANGE, OnPreviewSettingsChanged)
		COMMAND_HANDLER(IDC_FONT_SIZE, CBN_EDITCHANGE, OnPreviewSettingsChanged)
		COMMAND_HANDLER(IDC_NBSP_CHAR, CBN_SELCHANGE, OnPreviewSettingsChanged)
		COMMAND_HANDLER(IDC_SHOW_SOFT_HYPHENS, BN_CLICKED, OnShowSoftHyphensChanged)
		// CColorButton sends its changes as WM_NOTIFY, not WM_COMMAND.  Keep the
		// click reflected to the control so its picker can open.
		NOTIFY_HANDLER(IDC_FG, CPN_SELCHANGE, OnPreviewColorChanged)
		NOTIFY_HANDLER(IDC_FG, CPN_SELENDOK, OnPreviewColorChanged)
		NOTIFY_HANDLER(IDC_BG, CPN_SELCHANGE, OnPreviewColorChanged)
		NOTIFY_HANDLER(IDC_BG, CPN_SELENDOK, OnPreviewColorChanged)
		REFLECT_NOTIFICATIONS()
		CHAIN_MSG_MAP(CAxDialogImpl<CSettingsEditorPage>)
	END_MSG_MAP()
	LRESULT OnInitDialog(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnThemeChanged(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnSystemAppearanceChanged(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnClickedOK(WORD, WORD, HWND, BOOL&);
	LRESULT OnClickedCancel(WORD, WORD, HWND, BOOL&);
	LRESULT OnBrowseBackground(WORD, WORD, HWND, BOOL&);
	LRESULT OnBackgroundSelectionChanged(WORD, WORD, HWND, BOOL&);
	LRESULT OnPreviewSettingsChanged(WORD, WORD, HWND, BOOL&);
	LRESULT OnShowSoftHyphensChanged(WORD, WORD, HWND, BOOL&);
	LRESULT OnPreviewColorChanged(int, LPNMHDR, BOOL&);
	CString SelectedNbspCharacter() const;
	void GetSelectedBackground(CString& kind, CString& id) const;
	CString SelectedBackgroundLayout() const;
	EditorBackgroundColors BodyColorSettings() const { return {m_foreground.GetColor(), m_background.GetColor()}; }
	void StageBodyColors(EditorBackgroundColors colors);
	void StageBodyFontFamily(const CString& family);
	void StageBodyFontSize(int size);
	EditorBackgroundColors ResolvePreviewColors() const { return ResolvePreviewColors(BodyColorSettings()); }
	EditorBackgroundColors ResolvePreviewColors(EditorBackgroundColors colors) const;
	void RefreshAutomaticColorDefaults();
	void UpdateCachedBackgroundBitmap(const CString& path);
	void UpdateBackgroundPreview();
	bool Validate(); void Commit(); bool CancelChanges();
};
