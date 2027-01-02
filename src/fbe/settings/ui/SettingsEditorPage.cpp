#include "stdafx.h"
#include "SettingsEditorPage.h"
#include "EditorFontFamilies.h"
#include "../../../common/win32/FontPreviewCombo.h"
#include "..\\..\\Settings.h"
#include "..\\..\\RuntimeLocalization.h"
#include "..\\..\\ThemeManager.h"
#include "..\\..\\UiMetrics.h"
#include "..\\..\\..\\common\\ModernFileDialog.h"
#include "..\\..\\utils\\utils.h"

extern CSettings _Settings;

namespace
{
struct PreviewGdiplusSession
{
	ULONG_PTR token = 0;
	PreviewGdiplusSession()
	{
		Gdiplus::GdiplusStartupInput input;
		if(Gdiplus::GdiplusStartup(&token, &input, NULL) != Gdiplus::Ok) token = 0;
	}
	~PreviewGdiplusSession() { if(token != 0) Gdiplus::GdiplusShutdown(token); }
	bool Ready() const { return token != 0; }
};

bool PreviewGdiplusReady()
{
	static PreviewGdiplusSession session;
	return session.Ready();
}

bool GetPreviewBitmapFileIdentity(const CString& path, ULONGLONG& size, FILETIME& lastWriteTime)
{
	WIN32_FILE_ATTRIBUTE_DATA attributes = {};
	if(!::GetFileAttributesEx(path, GetFileExInfoStandard, &attributes) ||
		(attributes.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
		return false;
	size = (static_cast<ULONGLONG>(attributes.nFileSizeHigh) << 32) | attributes.nFileSizeLow;
	lastWriteTime = attributes.ftLastWriteTime;
	return true;
}

bool SameFileTime(const FILETIME& left, const FILETIME& right)
{
	return left.dwLowDateTime == right.dwLowDateTime && left.dwHighDateTime == right.dwHighDateTime;
}

HBITMAP LoadPreviewBitmap(const CString& path, bool& hasAlpha)
{
	hasAlpha = false;
	if(!PreviewGdiplusReady()) return NULL;
	Gdiplus::Bitmap source(path);
	GUID format = {};
	if(source.GetRawFormat(&format) != Gdiplus::Ok ||
		(!IsEqualGUID(format, Gdiplus::ImageFormatJPEG) && !IsEqualGUID(format, Gdiplus::ImageFormatPNG))) return NULL;
	const UINT width = source.GetWidth(), height = source.GetHeight();
	if(source.GetLastStatus() != Gdiplus::Ok || width == 0 || height == 0 || width > INT_MAX || height > INT_MAX)
		return NULL;
	if(path.Right(4).CompareNoCase(L".png") != 0)
	{
		HBITMAP bitmap = NULL;
		return source.GetHBITMAP(Gdiplus::Color(255, 255, 255, 255), &bitmap) == Gdiplus::Ok ? bitmap : NULL;
	}
	BITMAPINFO info = {};
	info.bmiHeader.biSize = sizeof(info.bmiHeader);
	info.bmiHeader.biWidth = static_cast<LONG>(width);
	info.bmiHeader.biHeight = -static_cast<LONG>(height);
	info.bmiHeader.biPlanes = 1;
	info.bmiHeader.biBitCount = 32;
	info.bmiHeader.biCompression = BI_RGB;
	void* bits = NULL;
	HBITMAP bitmap = ::CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &bits, NULL, 0);
	if(bitmap == NULL || bits == NULL) { if(bitmap) ::DeleteObject(bitmap); return NULL; }
	Gdiplus::Rect area(0, 0, static_cast<INT>(width), static_cast<INT>(height));
	Gdiplus::BitmapData pixels = {};
	if(source.LockBits(&area, Gdiplus::ImageLockModeRead, PixelFormat32bppPARGB, &pixels) != Gdiplus::Ok)
	{
		::DeleteObject(bitmap);
		return NULL;
	}
	BYTE* target = static_cast<BYTE*>(bits);
	const BYTE* row = static_cast<const BYTE*>(pixels.Scan0);
	const size_t targetStride = static_cast<size_t>(width) * 4;
	for(UINT y = 0; y < height; ++y, target += targetStride, row += pixels.Stride)
		::CopyMemory(target, row, targetStride);
	source.UnlockBits(&pixels);
	hasAlpha = true;
	return bitmap;
}

void SetText(HWND window, int controlId, LPCWSTR key, LPCWSTR fallback)
{
	::SetDlgItemText(window, controlId, FbeLoadRuntimeStringByKey(key, fallback));
}

bool TryParseFontSize(const CString& value, int& size)
{
	CString trimmed(value); trimmed.Trim();
	if(trimmed.IsEmpty()) return false;
	wchar_t* end = NULL;
	const long parsed = wcstol(trimmed, &end, 10);
	if(end == trimmed.GetString() || *end != 0 || parsed < 6 || parsed > 72) return false;
	size = static_cast<int>(parsed);
	return true;
}

}

CSettingsEditorPage::~CSettingsEditorPage()
{
	if(m_cachedBackgroundBitmap) ::DeleteObject(m_cachedBackgroundBitmap);
}

LRESULT CSettingsEditorPage::OnInitDialog(UINT, WPARAM, LPARAM, BOOL&)
{
	FbeApplyRuntimeDialogLocalization(m_hWnd, IDD_SETTINGS_EDITOR);
	m_foreground.SubclassWindow(GetDlgItem(IDC_FG));
	m_background.SubclassWindow(GetDlgItem(IDC_BG));
	m_fonts = GetDlgItem(IDC_FONT);
	FontPreviewCombo::Attach(m_fonts);
	m_fontSize = GetDlgItem(IDC_FONT_SIZE);
	m_previewFontSize = static_cast<int>(_Settings.GetStoredFontSize());
	m_nbspCharacter = GetDlgItem(IDC_NBSP_CHAR);
	CheckDlgButton(IDC_SHOW_SOFT_HYPHENS, _Settings.ShowSoftHyphens() ? BST_CHECKED : BST_UNCHECKED);
	m_backgroundImage = GetDlgItem(IDC_EDITOR_BACKGROUND_IMAGE);
	m_backgroundLayout = GetDlgItem(IDC_EDITOR_BACKGROUND_LAYOUT);
	m_backgroundPreview.SubclassWindow(GetDlgItem(IDC_EDITOR_BACKGROUND_PREVIEW));
	m_backgroundPreview.SetShowSoftHyphens(IsDlgButtonChecked(IDC_SHOW_SOFT_HYPHENS) == BST_CHECKED);
	m_customBackgroundPath = _Settings.GetEditorBackgroundCustomPath();
	m_tooltips.Initialize(m_hWnd);
	m_tooltips.Add(m_fonts, L"fbe.settings.tooltip.editor.font", L"Font used in the visual editor.");
	m_tooltips.Add(m_fontSize, L"fbe.settings.tooltip.editor.font_size", L"Font size used in the visual editor.");
	m_tooltips.Add(m_foreground, L"fbe.settings.tooltip.editor.foreground", L"Text color in the visual editor.");
	m_tooltips.Add(m_background, L"fbe.settings.tooltip.editor.background", L"Background color in the visual editor.");
	for(HWND control : {m_nbspCharacter.m_hWnd, GetDlgItem(IDC_SETTINGS_OTHER_NBSP_LABEL).m_hWnd})
		m_tooltips.Add(control, L"fbe.settings.tooltip.editor.nbsp", L"Changing this with Undo/Redo history can damage history and non-breaking spaces. Save and reopen the book before changing it; history will be cleared.");
	m_tooltips.Add(GetDlgItem(IDC_SHOW_SOFT_HYPHENS), L"fbe.settings.tooltip.editor.soft_hyphens", L"Show a marker at invisible soft hyphens without changing the book.");
	m_tooltips.Add(m_backgroundImage, L"fbe.settings.tooltip.editor.background_image", L"An optional local image used behind the editor text.");
	m_tooltips.Add(m_backgroundLayout, L"fbe.settings.tooltip.editor.background_layout", L"How the selected background image is placed.");
	m_tooltips.Add(m_backgroundPreview, L"fbe.settings.tooltip.editor.background_preview", L"Preview of the selected editor background.");
	const CString automaticColorText = FbeLoadRuntimeStringByKey(
		L"fbe.dialog.idd_setting_next.color_automatic", L"Automatic");
	const CString moreColorsText = FbeLoadRuntimeStringByKey(
		L"fbe.dialog.idd_setting_next.color_more", L"More colors...");
	m_foreground.SetDefaultText(automaticColorText);
	m_foreground.SetCustomText(moreColorsText);
	m_background.SetDefaultText(automaticColorText);
	m_background.SetCustomText(moreColorsText);
	m_background.SetColor(_Settings.GetStoredColorBG());
	m_foreground.SetColor(_Settings.GetStoredColorFG());

	SetText(m_hWnd, IDC_OPTIONS_BODY_GROUP, L"fbe.settings.editor.font_text", L"Font and text");
	SetText(m_hWnd, IDC_OPTIONS_BODY_FONT, L"fbe.dialog.idd_options.font", L"Editor font:");
	SetText(m_hWnd, IDC_OPTIONS_FONT_SIZE, L"fbe.dialog.idd_options.font_size", L"Font size:");
	SetText(m_hWnd, IDC_OPTIONS_FOREGROUND_COLOR, L"fbe.dialog.idd_options.foreground_color", L"Text color:");
	SetText(m_hWnd, IDC_OPTIONS_BACKGROUND_COLOR, L"fbe.dialog.idd_options.background_color", L"Background:");
	SetText(m_hWnd, IDC_SHOW_SOFT_HYPHENS, L"fbe.settings.editor.soft_hyphens", L"Show soft hyphens");
	SetText(m_hWnd, IDC_SETTINGS_OTHER_NBSP_LABEL, L"fbe.settings.editor.nbsp_label", L"Display NBSP as:");
	SetText(m_hWnd, IDC_EDITOR_BACKGROUND_GROUP, L"fbe.settings.editor_background.group", L"Editor background");
	SetText(m_hWnd, IDC_EDITOR_BACKGROUND_IMAGE_LABEL, L"fbe.settings.editor_background.image", L"Background image:");
	SetText(m_hWnd, IDC_EDITOR_BACKGROUND_BROWSE, L"fbe.settings.editor_background.browse", L"Browse...");
	SetText(m_hWnd, IDC_EDITOR_BACKGROUND_LAYOUT_LABEL, L"fbe.settings.editor_background.layout", L"Layout:");
	SetText(m_hWnd, IDC_EDITOR_PREVIEW_GROUP, L"fbe.settings.editor.preview", L"Preview");

	EditorFontFamilies::Fill(m_fonts, _Settings.GetStoredFont());
	const int fontSizes[] = { 8, 9, 10, 11, 12, 13, 14, 15, 16, 18, 20, 22, 24, 26, 28, 36, 48, 72 };
	CString value;
	value.Format(_T("%lu"), static_cast<unsigned long>(_Settings.GetStoredFontSize()));
	m_fontSize.SetWindowText(value);
	for(int i = 0; i < _countof(fontSizes); ++i) { value.Format(_T("%d"), fontSizes[i]); m_fontSize.AddString(value); }
	const wchar_t nbspCharacters[] = { L'\u25A1', L'\u25AB', L'\u25E6', L'\u00A0' };
	const LPCWSTR nbspKeys[] = { L"fbe.settings.nbsp.square", L"fbe.settings.nbsp.small_square", L"fbe.settings.nbsp.circle", L"fbe.settings.nbsp.none" };
	const LPCWSTR nbspLabels[] = { L"□ — square", L"▫ — small square", L"◦ — circle", L"Do not highlight" };
	int nbspIndex = CB_ERR;
	for(int i = 0; i < _countof(nbspCharacters); ++i)
	{
		m_nbspCharacter.AddString(FbeLoadRuntimeStringByKey(nbspKeys[i], nbspLabels[i]));
		if(_Settings.GetNBSPChar() == CString(nbspCharacters[i])) nbspIndex = i;
	}
	if(nbspIndex == CB_ERR) nbspIndex = m_nbspCharacter.AddString(_Settings.GetNBSPChar());
	m_nbspCharacter.SetCurSel(nbspIndex);
	if(m_nbspDisplayLocked) {
		m_nbspCharacter.EnableWindow(FALSE);
		SetText(m_hWnd, IDC_EDITOR_NBSP_HISTORY_HINT, L"fbe.settings.editor.nbsp_history_hint",
			L"Undo/Redo history is present or cannot be checked. Save, close and reopen the book to change this setting.");
		GetDlgItem(IDC_EDITOR_NBSP_HISTORY_HINT).ShowWindow(SW_SHOW);
		m_tooltips.AddDisabledControlArea(m_nbspCharacter, L"fbe.settings.tooltip.editor.nbsp", L"Changing this with Undo/Redo history can damage history and non-breaking spaces. Save and reopen the book before changing it; history will be cleared.");
	}
	m_backgroundImage.AddString(FbeLoadRuntimeStringByKey(L"fbe.settings.editor_background.none", L"None (color only)"));
	EditorBackgrounds::Load(m_builtInBackgrounds);
	for(size_t i = 0; i < m_builtInBackgrounds.size(); ++i)
		m_backgroundImage.AddString(FbeLoadRuntimeStringByKey(m_builtInBackgrounds[i].localizationKey, m_builtInBackgrounds[i].name));
	m_backgroundImage.AddString(FbeLoadRuntimeStringByKey(L"fbe.settings.editor_background.custom", L"Custom image"));
	int backgroundIndex = 0;
	if(_Settings.GetEditorBackgroundKind() == L"builtin")
	{
		m_missingSavedBackground = true;
		for(size_t i = 0; i < m_builtInBackgrounds.size(); ++i)
		{
			if(m_builtInBackgrounds[i].id == _Settings.GetEditorBackgroundId())
			{
				backgroundIndex = static_cast<int>(i + 1);
				m_missingSavedBackground = false;
				break;
			}
		}
	}
	else if(_Settings.GetEditorBackgroundKind() == L"custom")
	{
		backgroundIndex = static_cast<int>(m_builtInBackgrounds.size() + 1);
	}
	if(_Settings.GetEditorBackgroundKind() == L"builtin" && !m_missingSavedBackground)
	{
		CString path;
		if(EditorBackgrounds::ResolveBuiltIn(_Settings.GetEditorBackgroundId(), path)) UpdateCachedBackgroundBitmap(path);
		m_missingSavedBackground = !m_cachedBackgroundBitmap;
	}
	if(m_missingSavedBackground)
		backgroundIndex = m_backgroundImage.AddString(FbeLoadRuntimeStringByKey(L"fbe.settings.editor_background.unavailable", L"Unavailable background"));
	m_backgroundImage.SetCurSel(backgroundIndex);
	m_backgroundLayout.AddString(FbeLoadRuntimeStringByKey(L"fbe.settings.editor_background.tile", L"Tile"));
	m_backgroundLayout.AddString(FbeLoadRuntimeStringByKey(L"fbe.settings.editor_background.center", L"Center"));
	m_backgroundLayout.AddString(FbeLoadRuntimeStringByKey(L"fbe.settings.editor_background.contain", L"Contain"));
	m_backgroundLayout.AddString(FbeLoadRuntimeStringByKey(L"fbe.settings.editor_background.cover", L"Cover"));
	const CString layout = _Settings.GetEditorBackgroundLayout();
	m_backgroundLayout.SetCurSel(layout == L"center" ? 1 : layout == L"contain" ? 2 : layout == L"cover" ? 3 : 0);
	RefreshAutomaticColorDefaults();
	UpdateBackgroundPreview();
	return 1;
}

LRESULT CSettingsEditorPage::OnThemeChanged(UINT, WPARAM, LPARAM, BOOL&)
{
	if(!m_background.IsWindow() || !m_foreground.IsWindow()) return 0;
	// General-page live preview may switch Light/Dark while this page remains
	// open.  Refresh defaults without changing an explicit user swatch.
	RefreshAutomaticColorDefaults();
	UpdateBackgroundPreview();
	return 0;
}

LRESULT CSettingsEditorPage::OnSystemAppearanceChanged(UINT, WPARAM, LPARAM, BOOL&)
{
	RefreshAutomaticColorDefaults();
	UpdateBackgroundPreview();
	return 0;
}

LRESULT CSettingsEditorPage::OnClickedOK(WORD, WORD, HWND, BOOL&)
{
	return ForwardSettingsDialogCommand(m_hWnd, IDOK);
}

bool CSettingsEditorPage::Validate()
{
	CString sizeText(U::GetWindowText(m_fontSize));
	int size = 0;
	if(!TryParseFontSize(sizeText, size))
	{
		MessageBeep(MB_ICONERROR);
		m_fontSize.SetFocus();
		return false;
	}
	if(m_backgroundImage.GetCurSel() == static_cast<int>(m_builtInBackgrounds.size() + 1) &&
		(_Settings.GetEditorBackgroundKind() != L"custom" || m_customBackgroundPath != _Settings.GetEditorBackgroundCustomPath()))
	{
		bool alpha = false;
		HBITMAP decoded = EditorBackgrounds::IsSupportedLocalImage(m_customBackgroundPath) ? LoadPreviewBitmap(m_customBackgroundPath, alpha) : NULL;
		if(!decoded)
		{
			U::MessageBox(m_hWnd, FbeLoadRuntimeStringByKey(L"fbe.settings.editor_background.invalid", L"Cannot read the background. Select an accessible JPEG or PNG image."), FbeLoadRuntimeStringByKey(L"fbe.settings.validation.caption", L"Settings"), MB_OK | MB_ICONERROR);
			m_backgroundImage.SetFocus(); return false;
		}
		::DeleteObject(decoded);
	}
	if(!m_nbspDisplayLocked && U::GetWindowText(m_nbspCharacter).IsEmpty()) { MessageBeep(MB_ICONERROR); m_nbspCharacter.SetFocus(); return false; }
	return true;
}

void CSettingsEditorPage::Commit()
{
	CString sizeText(U::GetWindowText(m_fontSize));
	int size = 0;
	TryParseFontSize(sizeText, size);
	_Settings.SetColorBG(m_background.GetColor());
	_Settings.SetColorFG(m_foreground.GetColor());
	_Settings.SetFont(U::GetWindowText(m_fonts));
	_Settings.SetFontSize(size);
	const CString character = SelectedNbspCharacter();
	if(!m_nbspDisplayLocked) _Settings.SetNBSPChar(character);
	_Settings.SetShowSoftHyphens(IsDlgButtonChecked(IDC_SHOW_SOFT_HYPHENS) == BST_CHECKED);
	const int backgroundIndex = m_backgroundImage.GetCurSel();
	if(backgroundIndex <= 0 || backgroundIndex > static_cast<int>(m_builtInBackgrounds.size() + 1))
	{
		// A removed/unavailable built-in preset may have no row in the current
		// catalogue. Opening Settings and pressing OK must not erase its choice.
		if(!m_missingSavedBackground || m_backgroundSelectionChanged)
			_Settings.SetEditorBackgroundKind(L"none");
	}
	else if(backgroundIndex <= static_cast<int>(m_builtInBackgrounds.size())) { _Settings.SetEditorBackgroundKind(L"builtin"); _Settings.SetEditorBackgroundId(m_builtInBackgrounds[backgroundIndex - 1].id); }
	else _Settings.SetEditorBackgroundKind(L"custom");
	_Settings.SetEditorBackgroundCustomPath(m_customBackgroundPath);
	_Settings.SetEditorBackgroundLayout(SelectedBackgroundLayout());
}

LRESULT CSettingsEditorPage::OnBrowseBackground(WORD, WORD, HWND, BOOL&)
{
	const CString filterLabel = FbeLoadRuntimeStringByKey(L"fbe.settings.editor_background.filter", L"Images (*.png;*.jpg;*.jpeg)");
	const COMDLG_FILTERSPEC filters[] = { { filterLabel, L"*.png;*.jpg;*.jpeg" } };
	ModernFileDialog::Request request; request.title = FbeLoadRuntimeStringByKey(L"fbe.settings.editor_background.choose", L"Choose editor background").GetString();
	request.defaultExtension = L"png"; request.fileMustExist = true; request.pathMustExist = true; request.filters = filters; request.filterCount = _countof(filters);
	const ModernFileDialog::Result result = ModernFileDialog::Show(m_hWnd, request);
	if(result.outcome == ModernFileDialog::Outcome::Accepted && !result.paths.empty())
	{
		const CString path(result.paths.front().c_str());
		bool alpha = false;
		HBITMAP decoded = EditorBackgrounds::IsSupportedLocalImage(path) ? LoadPreviewBitmap(path, alpha) : NULL;
		if(!decoded)
		{
			U::MessageBox(m_hWnd, FbeLoadRuntimeStringByKey(L"fbe.settings.editor_background.invalid", L"Cannot read this background image. Select an accessible JPEG or PNG image."), FbeLoadRuntimeStringByKey(L"fbe.settings.validation.caption", L"Settings"), MB_OK | MB_ICONERROR);
			return 0;
		}
		::DeleteObject(decoded);
		m_customBackgroundPath = path; m_backgroundSelectionChanged = true;
		m_backgroundImage.SetCurSel(static_cast<int>(m_builtInBackgrounds.size() + 1));
		RefreshAutomaticColorDefaults(); UpdateBackgroundPreview();
	}
	return 0;
}

LRESULT CSettingsEditorPage::OnBackgroundSelectionChanged(WORD, WORD controlId, HWND, BOOL&)
{
	if(controlId == IDC_EDITOR_BACKGROUND_IMAGE) m_backgroundSelectionChanged = true;
	RefreshAutomaticColorDefaults();
	UpdateBackgroundPreview();
	return 0;
}
LRESULT CSettingsEditorPage::OnPreviewSettingsChanged(WORD notification, WORD controlId, HWND, BOOL&)
{
	if(controlId == IDC_FONT_SIZE)
	{
		CString value;
		if(notification == CBN_SELCHANGE)
		{
			const int index = m_fontSize.GetCurSel();
			if(index != CB_ERR) m_fontSize.GetLBText(index, value);
		}
		else value = U::GetWindowText(m_fontSize);
		int size = 0;
		if(TryParseFontSize(value, size))
			m_previewFontSize = size;
	}
	UpdateBackgroundPreview();
	return 0;
}
LRESULT CSettingsEditorPage::OnShowSoftHyphensChanged(WORD, WORD, HWND, BOOL&)
{
	m_backgroundPreview.SetShowSoftHyphens(IsDlgButtonChecked(IDC_SHOW_SOFT_HYPHENS) == BST_CHECKED);
	return 0;
}

LRESULT CSettingsEditorPage::OnPreviewColorChanged(int, LPNMHDR, BOOL&)
{
	RefreshAutomaticColorDefaults();
	UpdateBackgroundPreview();
	return 0;
}

CString CSettingsEditorPage::SelectedNbspCharacter() const
{
	const wchar_t characters[] = { L'\u25A1', L'\u25AB', L'\u25E6', L'\u00A0' };
	const int index = m_nbspCharacter.GetCurSel();
	return index >= 0 && index < _countof(characters) ? CString(characters[index]) : U::GetWindowText(m_nbspCharacter);
}

void CSettingsEditorPage::GetSelectedBackground(CString& kind, CString& id) const
{
	kind = L"none";
	id.Empty();
	const int index = m_backgroundImage.GetCurSel();
	if(index > 0 && index <= static_cast<int>(m_builtInBackgrounds.size()))
	{
		kind = L"builtin";
		id = m_builtInBackgrounds[index - 1].id;
	}
	else if(index == static_cast<int>(m_builtInBackgrounds.size() + 1))
		kind = L"custom";
}

CString CSettingsEditorPage::SelectedBackgroundLayout() const
{
	const int index = m_backgroundLayout.GetCurSel();
	return index == 1 ? L"center" : index == 2 ? L"contain" : index == 3 ? L"cover" : L"tile";
}

void CSettingsEditorPage::StageBodyColors(EditorBackgroundColors colors)
{
	m_foreground.SetColor(colors.foreground);
	m_background.SetColor(colors.background);
	RefreshAutomaticColorDefaults();
	UpdateBackgroundPreview();
}

CString CSettingsEditorPage::SelectedFontFamily() const
{
	return U::GetWindowText(m_fonts);
}

void CSettingsEditorPage::StageBodyFontFamily(const CString& family)
{
	const int row = m_fonts.FindStringExact(-1, family);
	if(row == CB_ERR) EditorFontFamilies::Fill(m_fonts, family);
	else m_fonts.SetCurSel(row);
	UpdateBackgroundPreview();
}

void CSettingsEditorPage::StageBodyFontSize(int size)
{
	CString value;
	value.Format(L"%d", size);
	m_fontSize.SetCurSel(m_fontSize.FindStringExact(-1, value));
	m_fontSize.SetWindowText(value);
	m_previewFontSize = size;
	UpdateBackgroundPreview();
}

EditorBackgroundColors CSettingsEditorPage::ResolvePreviewColors(EditorBackgroundColors colors) const
{
	CString kind;
	CString id;
	GetSelectedBackground(kind, id);
	return EditorBackgrounds::ResolveBodyColors(colors.foreground, colors.background, kind, id, ThemeManager::IsHighContrast());
}

void CSettingsEditorPage::RefreshAutomaticColorDefaults()
{
	CString kind, id;
	GetSelectedBackground(kind, id);
	// Each Automatic swatch is independent of that control's explicit value.
	const EditorBackgroundColors background = EditorBackgrounds::ResolveBodyColors(
		m_foreground.GetColor(), CLR_DEFAULT, kind, id, ThemeManager::IsHighContrast());
	const EditorBackgroundColors foreground = EditorBackgrounds::ResolveBodyColors(
		CLR_DEFAULT, m_background.GetColor(), kind, id, ThemeManager::IsHighContrast());
	m_background.SetDefaultColor(background.background);
	m_foreground.SetDefaultColor(foreground.foreground);
	m_background.Invalidate();
	m_foreground.Invalidate();
}

void CSettingsEditorPage::UpdateCachedBackgroundBitmap(const CString& path)
{
	ULONGLONG size = 0;
	FILETIME lastWriteTime = {};
	if(path.IsEmpty() || !GetPreviewBitmapFileIdentity(path, size, lastWriteTime))
	{
		if(m_cachedBackgroundBitmap) ::DeleteObject(m_cachedBackgroundBitmap);
		m_cachedBackgroundBitmap = NULL;
		m_cachedBackgroundHasAlpha = false;
		m_cachedBackgroundPath.Empty();
		m_cachedBackgroundValid = false;
		return;
	}
	if(m_cachedBackgroundValid && m_cachedBackgroundPath.CompareNoCase(path) == 0 &&
		m_cachedBackgroundSize == size && SameFileTime(m_cachedBackgroundLastWriteTime, lastWriteTime)) return;
	if(m_cachedBackgroundBitmap) ::DeleteObject(m_cachedBackgroundBitmap);
	m_cachedBackgroundBitmap = NULL;
	m_cachedBackgroundHasAlpha = false;
	m_cachedBackgroundValid = false;
	m_cachedBackgroundPath.Empty();
	++m_cachedBackgroundLoadCount;
	m_cachedBackgroundBitmap = LoadPreviewBitmap(path, m_cachedBackgroundHasAlpha);
	if(m_cachedBackgroundBitmap != NULL)
	{
		m_cachedBackgroundPath = path;
		m_cachedBackgroundSize = size;
		m_cachedBackgroundLastWriteTime = lastWriteTime;
		m_cachedBackgroundValid = true;
	}
}

void CSettingsEditorPage::UpdateBackgroundPreview()
{
	CString path; const int index = m_backgroundImage.GetCurSel();
	if(index > 0 && index <= static_cast<int>(m_builtInBackgrounds.size())) EditorBackgrounds::ResolveBuiltIn(m_builtInBackgrounds[index - 1].id, path);
	else if(index == static_cast<int>(m_builtInBackgrounds.size() + 1) && EditorBackgrounds::IsSupportedLocalImage(m_customBackgroundPath)) path = m_customBackgroundPath;
	UpdateCachedBackgroundBitmap(path);
	const HBITMAP bitmap = ThemeManager::IsHighContrast() ? NULL : m_cachedBackgroundBitmap;
	const bool bitmapHasAlpha = !ThemeManager::IsHighContrast() && m_cachedBackgroundHasAlpha;
	CString text;
	const bool unavailable = (m_missingSavedBackground && !m_backgroundSelectionChanged) ||
		(index == static_cast<int>(m_builtInBackgrounds.size() + 1) && !m_cachedBackgroundBitmap);
	if(unavailable)
	{
		text = FbeLoadRuntimeStringByKey(L"fbe.settings.editor_background.unavailable_warning", L"The saved background is unavailable. Its setting will be retained.");
		text += L"\r\n";
	}
	// Keep the two scripts and the exact code points of the lookalikes in every locale.
	text += L"Съешь ещё этих мягких французских булок, да выпей чаю.\r\n"
		L"The quick brown fox jumps over the lazy dog.\r\n"
		L"0123456789\r\n"
		L"O0О · AА · BВ · CС · EЕ · HН · KК · MМ · PР · TТ · XХ\r\n";
	if(!unavailable)
	{
		text += FbeLoadRuntimeStringByKey(L"fbe.settings.editor_background.preview_text", L"Sample editor text\r\nThe quick brown fox.");
		text += L"\r\n";
	}
	text += FbeLoadRuntimeStringByKey(L"fbe.settings.editor_background.preview_spaces", L"Space: A B    Non-breaking: A\u00a0B");
	CString nbsp = SelectedNbspCharacter();
	if(nbsp.IsEmpty()) nbsp = _Settings.GetNBSPChar();
	text.Replace(L"\u00a0", nbsp);
	CString font;
	const int fontIndex = m_fonts.GetCurSel();
	if(fontIndex != CB_ERR) m_fonts.GetLBText(fontIndex, font);
	if(font.IsEmpty()) font = U::GetWindowText(m_fonts);
	const EditorBackgroundColors colors = ResolvePreviewColors();
	const bool lowContrast = !ThemeManager::IsHighContrast() &&
		EditorBackgrounds::HasLowTextContrast(colors.foreground, colors.background);
	SetText(m_hWnd, IDC_EDITOR_PREVIEW_GROUP,
		lowContrast ? L"fbe.settings.editor.low_contrast" : L"fbe.settings.editor.preview",
		lowContrast ? L"Preview — low text contrast" : L"Preview");
	CString softHyphenLabel(L"   —   ");
	softHyphenLabel += FbeLoadRuntimeStringByKey(L"fbe.search.symbol.shy", L"Soft hyphen");
	// Match the editor overlay's marker contrast against the effective BODY color.
	const COLORREF light = RGB(120, 215, 255), darkInk = RGB(0, 95, 155);
	const COLORREF softHyphenColor = ThemeManager::IsHighContrast() ? ::GetSysColor(COLOR_HOTLIGHT) :
		(EditorBackgrounds::TextContrastRatio(light, colors.background) >
		 EditorBackgrounds::TextContrastRatio(darkInk, colors.background) ? light : darkInk);
	m_backgroundPreview.SetPreview(bitmap, bitmapHasAlpha, font, m_previewFontSize, colors.foreground, colors.background,
		SelectedBackgroundLayout(), text, softHyphenLabel, softHyphenColor);
}

void CEditorBackgroundPreview::EnsureFontForDpi()
{
	const UINT dpi = UiMetrics::DpiForWindow(m_hWnd);
	if(m_font != NULL && m_fontDpi == dpi) return;
	if(m_font) ::DeleteObject(m_font);
	m_font = ::CreateFont(-::MulDiv(m_size, static_cast<int>(dpi), 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
		DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, m_face);
	m_fontDpi = dpi;
}

void CEditorBackgroundPreview::SetPreview(HBITMAP bitmap, bool bitmapHasAlpha, const CString& face, int size, COLORREF foreground,
	COLORREF background, const CString& layout, const CString& text, const CString& softHyphenLabel, COLORREF softHyphenColor)
{
	if(m_bitmap == bitmap && m_bitmapHasAlpha == bitmapHasAlpha && m_face == face && m_size == size &&
		m_foreground == foreground && m_background == background && m_layout == layout && m_text == text &&
		m_softHyphenLabel == softHyphenLabel && m_softHyphenColor == softHyphenColor) return;
	const bool fontChanged = m_face != face || m_size != size;
	m_bitmap = bitmap;
	m_bitmapHasAlpha = bitmapHasAlpha;
	m_face = face;
	m_size = size;
	m_layout = layout;
	m_foreground = foreground;
	m_background = background;
	m_text = text;
	m_softHyphenLabel = softHyphenLabel;
	m_softHyphenColor = softHyphenColor;
	if(fontChanged)
	{
		if(m_font) ::DeleteObject(m_font);
		m_font = NULL;
		m_fontDpi = 0;
		SetScrollPos(SB_VERT, 0, TRUE);
	}
	Invalidate();
}

void CEditorBackgroundPreview::SetShowSoftHyphens(bool show)
{
	if(m_showSoftHyphens == show) return;
	m_showSoftHyphens = show;
	Invalidate();
}

LRESULT CEditorBackgroundPreview::OnPaint(UINT, WPARAM, LPARAM, BOOL&)
{
	CPaintDC dc(m_hWnd); RECT rc; GetClientRect(&rc);
	const int contentHeight = PaintPreview(dc, rc, GetScrollPos(SB_VERT));
	SCROLLINFO info = { sizeof(info), SIF_RANGE | SIF_PAGE | SIF_DISABLENOSCROLL };
	info.nMax = (std::max)(0, contentHeight - 1);
	info.nPage = static_cast<UINT>(rc.bottom);
	SetScrollInfo(SB_VERT, &info, TRUE);
	if(GetFocus() == m_hWnd && (::SendMessageW(m_hWnd, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS) == 0)
	{
		::InflateRect(&rc, -1, -1);
		::DrawFocusRect(dc, &rc);
	}
	return 0;
}

void CEditorBackgroundPreview::ScrollPreview(int command, int lines)
{
	SCROLLINFO info = { sizeof(info), SIF_ALL };
	if(!GetScrollInfo(SB_VERT, &info)) return;
	const int line = (std::max)(1, ::MulDiv(m_size, static_cast<int>(UiMetrics::DpiForWindow(m_hWnd)), 72));
	int position = info.nPos;
	switch(command)
	{
	case SB_LINEUP: position -= line * lines; break;
	case SB_LINEDOWN: position += line * lines; break;
	case SB_PAGEUP: position -= static_cast<int>(info.nPage); break;
	case SB_PAGEDOWN: position += static_cast<int>(info.nPage); break;
	case SB_THUMBTRACK:
	case SB_THUMBPOSITION: position = info.nTrackPos; break;
	case SB_TOP: position = info.nMin; break;
	case SB_BOTTOM: position = info.nMax; break;
	default: return;
	}
	SetScrollPos(SB_VERT, position, TRUE);
	if(GetScrollPos(SB_VERT) != info.nPos) Invalidate();
}

LRESULT CEditorBackgroundPreview::OnVScroll(UINT, WPARAM wParam, LPARAM, BOOL&)
{
	ScrollPreview(LOWORD(wParam));
	return 0;
}

LRESULT CEditorBackgroundPreview::OnMouseWheel(UINT, WPARAM wParam, LPARAM, BOOL&)
{
	m_wheelDelta += GET_WHEEL_DELTA_WPARAM(wParam);
	const int steps = m_wheelDelta / WHEEL_DELTA;
	m_wheelDelta %= WHEEL_DELTA;
	UINT lines = 3;
	::SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
	if(steps && lines == WHEEL_PAGESCROLL) ScrollPreview(steps > 0 ? SB_PAGEUP : SB_PAGEDOWN);
	else if(steps && lines) ScrollPreview(steps > 0 ? SB_LINEUP : SB_LINEDOWN,
		abs(steps) * static_cast<int>(lines));
	return 0;
}

LRESULT CEditorBackgroundPreview::OnKeyDown(UINT, WPARAM key, LPARAM, BOOL& handled)
{
	switch(key)
	{
	case VK_UP: ScrollPreview(SB_LINEUP); break;
	case VK_DOWN: ScrollPreview(SB_LINEDOWN); break;
	case VK_PRIOR: ScrollPreview(SB_PAGEUP); break;
	case VK_NEXT: ScrollPreview(SB_PAGEDOWN); break;
	case VK_HOME: ScrollPreview(SB_TOP); break;
	case VK_END: ScrollPreview(SB_BOTTOM); break;
	default: handled = FALSE; break;
	}
	return 0;
}

int CEditorBackgroundPreview::PaintPreview(HDC dc, const RECT& rc, int scroll)
{
	HBRUSH brush = ::CreateSolidBrush(m_background);
	::FillRect(dc, &rc, brush); ::DeleteObject(brush);
	if(m_bitmap)
	{
		BITMAP source = {};
		if(::GetObject(m_bitmap, sizeof(source), &source) == sizeof(source) && source.bmWidth > 0 && source.bmHeight > 0)
		{
			HDC sourceDc = ::CreateCompatibleDC(dc);
			if(sourceDc)
			{
				HGDIOBJ previousBitmap = ::SelectObject(sourceDc, m_bitmap);
				const int saved = ::SaveDC(dc);
				::IntersectClipRect(dc, rc.left, rc.top, rc.right, rc.bottom);
				::SetStretchBltMode(dc, HALFTONE);
				::SetBrushOrgEx(dc, 0, 0, NULL);
				const UINT dpi = UiMetrics::DpiForWindow(m_hWnd);
				const int naturalWidth = (std::max)(1, ::MulDiv(source.bmWidth, dpi, 96));
				const int naturalHeight = (std::max)(1, ::MulDiv(source.bmHeight, dpi, 96));
				const int areaWidth = rc.right - rc.left, areaHeight = rc.bottom - rc.top;
				const BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
				auto drawImage = [&](int x, int y, int width, int height)
				{
					if(m_bitmapHasAlpha)
						::AlphaBlend(dc, x, y, width, height, sourceDc, 0, 0,
							source.bmWidth, source.bmHeight, blend);
					else
						::StretchBlt(dc, x, y, width, height, sourceDc, 0, 0,
							source.bmWidth, source.bmHeight, SRCCOPY);
				};
				if(m_layout == L"tile")
				{
					for(int y = 0; y < areaHeight; y += naturalHeight)
						for(int x = 0; x < areaWidth; x += naturalWidth)
							drawImage(x, y, naturalWidth, naturalHeight);
				}
				else
				{
					int width = naturalWidth, height = naturalHeight;
					if(m_layout == L"contain" || m_layout == L"cover")
					{
						const double horizontal = static_cast<double>(areaWidth) / naturalWidth;
						const double vertical = static_cast<double>(areaHeight) / naturalHeight;
						const double scale = m_layout == L"contain" ? (std::min)(horizontal, vertical) : (std::max)(horizontal, vertical);
						width = (std::max)(1, static_cast<int>(naturalWidth * scale + 0.5));
						height = (std::max)(1, static_cast<int>(naturalHeight * scale + 0.5));
					}
					drawImage(rc.left + (areaWidth - width) / 2, rc.top + (areaHeight - height) / 2,
						width, height);
				}
				::RestoreDC(dc, saved);
				::SelectObject(sourceDc, previousBitmap);
				::DeleteDC(sourceDc);
			}
		}
	}
	::SetBkMode(dc, TRANSPARENT); ::SetTextColor(dc, m_foreground);
	EnsureFontForDpi();
	HFONT old = m_font ? static_cast<HFONT>(::SelectObject(dc, m_font)) : NULL;
	RECT text = rc; ::InflateRect(&text, -6, -3);
	TEXTMETRIC metrics = {};
	SIZE letters = {};
	const UINT bodyFlags = DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX;
	RECT measured = text;
	const int bodyHeight = ::IsRectEmpty(&text) || m_text.IsEmpty() ? 0 :
		::DrawTextW(dc, m_text, -1, &measured, bodyFlags | DT_CALCRECT);
	const bool showSample = bodyHeight > 0 && !m_softHyphenLabel.IsEmpty() &&
		::GetTextMetrics(dc, &metrics) && ::GetTextExtentPoint32W(dc, L"AB", 2, &letters) &&
		letters.cx > 0 && letters.cx <= text.right - text.left;
	const int contentHeight = bodyHeight + (showSample ? metrics.tmHeight : 0) + 6;
	const int viewportHeight = rc.bottom - rc.top;
	const int offset = (std::min)(scroll, (std::max)(0, contentHeight - viewportHeight));
	const int saved = ::SaveDC(dc);
	::IntersectClipRect(dc, text.left, text.top, text.right, text.bottom);
	text.top -= offset;
	text.bottom = text.top + bodyHeight;
	if(bodyHeight > 0) ::DrawTextW(dc, m_text, -1, &text, bodyFlags | DT_NOCLIP);
	if(showSample)
	{
		RECT sample = { text.left, text.bottom, text.right, text.bottom + metrics.tmHeight };
		const UINT sampleFlags = DT_LEFT | DT_SINGLELINE | DT_NOPREFIX;
		::DrawText(dc, L"AB", 2, &sample, sampleFlags);
		RECT label = sample;
		label.left += letters.cx;
		if(!::IsRectEmpty(&label)) ::DrawText(dc, m_softHyphenLabel, -1, &label, sampleFlags | DT_END_ELLIPSIS);
		if(m_showSoftHyphens)
		{
			SIZE advance = {};
			if(::GetTextExtentPoint32(dc, L"A", 1, &advance))
			{
				// A and B have identical layout with or without the marker.
				const int x = sample.left + advance.cx;
				const int size = (std::max)(2L, metrics.tmHeight / 5);
				CPen pen;
				if(x - size / 2 >= sample.left && x + size / 2 + 1 < sample.right &&
					sample.top + size <= sample.bottom && pen.CreatePen(PS_SOLID, 1, m_softHyphenColor))
				{
					CDCHandle markerDc(dc);
					const auto previous = markerDc.SelectPen(pen);
					markerDc.MoveTo(x - size / 2, sample.top);
					markerDc.LineTo(x + size / 2 + 1, sample.top);
					markerDc.LineTo(x + size / 2 + 1, sample.top + size);
					markerDc.SelectPen(previous);
				}
			}
		}
	}
	::RestoreDC(dc, saved);
	if(old) ::SelectObject(dc, old);
	::FrameRect(dc, &rc, ThemeManager::IsDark() && !ThemeManager::IsHighContrast() ?
		ThemeManager::Brush(THEME_COLOR_BORDER) : static_cast<HBRUSH>(::GetStockObject(GRAY_BRUSH)));
	return contentHeight;
}

LRESULT CEditorBackgroundPreview::OnDestroy(UINT, WPARAM, LPARAM, BOOL&)
{
	m_bitmap = NULL;
	if(m_font) { ::DeleteObject(m_font); m_font = NULL; }
	return 0;
}

LRESULT CSettingsEditorPage::OnClickedCancel(WORD, WORD, HWND, BOOL&) {
	return ForwardSettingsDialogCommand(m_hWnd, IDCANCEL);
}
bool CSettingsEditorPage::CancelChanges() { return true; }
