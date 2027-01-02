#include "stdafx.h"
#include "SettingsSpellingPage.h"
#include "..\\..\\Settings.h"
#include "..\\..\\RuntimeLocalization.h"
#include "..\\..\\UiMetrics.h"
#include "..\\..\\..\\common\\ModernFileDialog.h"
#include "..\\..\\StartupTrace.h"
#include "..\\..\\utils\\utils.h"

extern CSettings _Settings;

namespace { void SetText(HWND window, int id, LPCWSTR key, LPCWSTR fallback) { ::SetDlgItemText(window, id, FbeLoadRuntimeStringByKey(key, fallback)); } }
namespace { void DictionaryError(HWND owner, LPCWSTR key, LPCWSTR fallback) { MessageBeep(MB_ICONERROR); U::MessageBox(owner, FbeLoadRuntimeStringByKey(key, fallback), FbeLoadRuntimeStringByKey(L"fbe.settings.validation.caption", L"Settings"), MB_OK | MB_ICONERROR); } }

LRESULT CSettingsSpellingPage::OnInitDialog(UINT, WPARAM, LPARAM, BOOL&)
{
	FbeApplyRuntimeDialogLocalization(m_hWnd, IDD_SETTINGS_SPELLING);
	m_enabled = GetDlgItem(IDC_USESPELLCHECKER); m_highlight = GetDlgItem(IDC_BACKGROUNDSPELLCHECK);
	m_checkYoUsage = GetDlgItem(IDC_CHECK_RUSSIAN_YO_USAGE); m_dictionary = GetDlgItem(IDC_CUSTOM_DICT);
	m_tooltips.Initialize(m_hWnd);
	m_tooltips.Add(m_enabled, L"fbe.settings.tooltip.spelling.enabled", L"Enables spell checking.");
	m_tooltips.Add(m_highlight, L"fbe.settings.tooltip.spelling.background", L"Marks possible spelling errors while editing.");
	m_tooltips.Add(m_checkYoUsage, L"fbe.settings.spelling.yo.help", L"Checks confirmed Russian ё-for-е mistakes without changing text.");
	m_tooltips.Add(m_dictionary, L"fbe.settings.tooltip.spelling.custom_dictionary", L"File of additional words that should be treated as correct.");
	m_tooltips.Add(GetDlgItem(IDC_DICTPATH), L"fbe.settings.tooltip.spelling.browse", L"Choose a custom dictionary file.");
	m_tooltips.Add(GetDlgItem(IDS_SPELL_CUSTOM_DICT), L"fbe.settings.tooltip.spelling.custom_dictionary", L"File of additional words that should be treated as correct.");
	m_tooltips.AddDisabledControlArea(m_highlight, L"fbe.settings.tooltip.spelling.background", L"Marks possible spelling errors while editing.");
	m_tooltips.AddDisabledControlArea(m_checkYoUsage, L"fbe.settings.spelling.yo.help", L"Checks confirmed Russian ё-for-е mistakes without changing text.");
	m_tooltips.AddDisabledControlArea(m_dictionary, L"fbe.settings.tooltip.spelling.custom_dictionary", L"File of additional words that should be treated as correct.");
	m_tooltips.AddDisabledControlArea(GetDlgItem(IDC_DICTPATH), L"fbe.settings.tooltip.spelling.browse", L"Choose a custom dictionary file.");
	SetText(m_hWnd, IDC_OPTIONS_SPELLCHECK_GROUP, L"fbe.dialog.idd_options.spell_checking", L"Spelling");
	SetText(m_hWnd, IDC_USESPELLCHECKER, L"fbe.dialog.idd_options.use_spellchecker", L"Use spellchecker");
	SetText(m_hWnd, IDC_BACKGROUNDSPELLCHECK, L"fbe.dialog.idd_options.background_spell_check", L"Highlight misspelled words");
	SetText(m_hWnd, IDC_CHECK_RUSSIAN_YO_USAGE, L"fbe.settings.spelling.yo.option", L"Check correct use of «ё»");
	SetText(m_hWnd, IDS_SPELL_CUSTOM_DICT, L"fbe.dialog.idd_options.custom_dict", L"Custom dictionary:");
	SetText(m_hWnd, IDC_DICTPATH, L"fbe.dialog.idd_options.dict_browse", L"...");
	m_enabled.SetCheck(_Settings.GetUseSpellChecker() ? BST_CHECKED : BST_UNCHECKED);
	m_highlight.SetCheck(_Settings.GetHighlightMisspells() ? BST_CHECKED : BST_UNCHECKED);
	m_checkYoUsage.SetCheck(_Settings.GetCheckRussianYoUsage() ? BST_CHECKED : BST_UNCHECKED);
	m_style = GetDlgItem(IDC_SPELL_STYLE);
	SetText(m_hWnd, IDC_SPELL_STYLE_LABEL, L"fbe.settings.spelling.style", L"Error highlighting");
	SetText(m_hWnd, IDC_SPELL_OCR, L"fbe.settings.spelling.ocr", L"Consider common OCR errors");
	SetText(m_hWnd, IDC_SPELL_MIXED, L"fbe.settings.spelling.mixed", L"Detect mixed Cyrillic and Latin");
	SetText(m_hWnd, IDC_SPELL_PREVIEW_LABEL, L"fbe.settings.spelling.preview", L"Preview");
	SetText(m_hWnd, IDC_SPELL_DEFAULTS, L"fbe.settings.spelling.defaults", L"Highlighting defaults");
	m_style.AddString(FbeLoadRuntimeStringByKey(L"fbe.settings.spelling.classic", L"Classic underline"));
	m_style.AddString(FbeLoadRuntimeStringByKey(L"fbe.settings.spelling.letters", L"Highlight suspect letters"));
	m_style.AddString(FbeLoadRuntimeStringByKey(L"fbe.settings.spelling.combined", L"Underline and highlight"));
	const auto options = _Settings.GetSmartSpellcheck();
	m_style.SetCurSel(static_cast<int>(options.style));
	CheckDlgButton(IDC_SPELL_OCR, options.ocr ? BST_CHECKED : BST_UNCHECKED);
	CheckDlgButton(IDC_SPELL_MIXED, options.mixed ? BST_CHECKED : BST_UNCHECKED);
	m_dictionary.SetWindowText(_Settings.GetCustomDict()); UpdateDictionaryTooltip(); UpdateDependencies();
	m_initialDictionaryPath = m_currentDictionaryPath = U::ResolveUserDataFile(_Settings.GetCustomDict());
	return 1;
}
void CSettingsSpellingPage::UpdateDependencies()
{
	const BOOL enabled = m_enabled.GetCheck() == BST_CHECKED;
	m_highlight.EnableWindow(enabled);
	m_checkYoUsage.EnableWindow(enabled);
	m_dictionary.EnableWindow(enabled);
	GetDlgItem(IDC_DICTPATH).EnableWindow(enabled);
	for (int control : {IDC_SPELL_STYLE, IDC_SPELL_STYLE_LABEL, IDC_SPELL_OCR, IDC_SPELL_MIXED, IDC_SPELL_DEFAULTS})
		GetDlgItem(control).EnableWindow(enabled);
	GetDlgItem(IDC_SPELL_PREVIEW).Invalidate();
}

LRESULT CSettingsSpellingPage::OnPreviewChanged(WORD, WORD, HWND, BOOL&)
{
	GetDlgItem(IDC_SPELL_PREVIEW).Invalidate();
	return 0;
}

LRESULT CSettingsSpellingPage::OnDefaults(WORD, WORD, HWND, BOOL&)
{
	m_style.SetCurSel(static_cast<int>(SmartSpellcheck::Style::Classic));
	CheckDlgButton(IDC_SPELL_OCR, BST_UNCHECKED);
	CheckDlgButton(IDC_SPELL_MIXED, BST_UNCHECKED);
	GetDlgItem(IDC_SPELL_PREVIEW).Invalidate();
	return 0;
}

LRESULT CSettingsSpellingPage::OnDrawPreview(UINT, WPARAM control, LPARAM data, BOOL& handled)
{
	if (control != IDC_SPELL_PREVIEW) { handled = FALSE; return 0; }
	const auto& draw = *reinterpret_cast<DRAWITEMSTRUCT*>(data);
	const int saved = ::SaveDC(draw.hDC);
	if (!saved) return 0;
	const bool dark = ThemeManager::IsDark();
	const bool highContrast = ThemeManager::IsHighContrast();
	const auto foreground = highContrast || !dark ? ::GetSysColor(COLOR_WINDOWTEXT) : RGB(238, 238, 238);
	const auto background = highContrast || !dark ? ::GetSysColor(COLOR_WINDOW) : RGB(32, 32, 32);
	const bool active = m_enabled.GetCheck() == BST_CHECKED && m_highlight.GetCheck() == BST_CHECKED;
	const bool mixed = IsDlgButtonChecked(IDC_SPELL_MIXED) == BST_CHECKED;
	const bool ocr = IsDlgButtonChecked(IDC_SPELL_OCR) == BST_CHECKED;
	const auto color = highContrast ? foreground :
		(mixed ? (dark ? RGB(157, 199, 255) : RGB(23, 79, 156)) :
			(dark ? RGB(255, 150, 150) : RGB(168, 18, 41)));
	const auto style = SmartSpellcheck::ParseStyle(m_style.GetCurSel());
	CBrush brush;
	brush.CreateSolidBrush(background);
	::FillRect(draw.hDC, &draw.rcItem, brush);
	::SelectObject(draw.hDC, GetFont());
	::SetBkMode(draw.hDC, TRANSPARENT);
	const CString sample = mixed ? L"\u043a\u043d\u0438\u0433a" : (ocr ? L"b0ok" : L"bok");
	const int suspect = mixed ? sample.GetLength() - 1 : 1;
	SIZE whole{}, prefix{}, letter{};
	::GetTextExtentPoint32W(draw.hDC, sample, sample.GetLength(), &whole);
	::GetTextExtentPoint32W(draw.hDC, sample, suspect, &prefix);
	::GetTextExtentPoint32W(draw.hDC, sample.Mid(suspect, 1), 1, &letter);
	const UINT dpi = UiMetrics::DpiForWindow(m_hWnd);
	const int x = draw.rcItem.left + UiMetrics::ScaleForDpi(4, dpi);
	const int y = draw.rcItem.top + (draw.rcItem.bottom - draw.rcItem.top - whole.cy) / 2;
	::SetTextColor(draw.hDC, foreground);
	::TextOutW(draw.hDC, x, y, sample, sample.GetLength());
	if (active && style != SmartSpellcheck::Style::Classic)
	{
		::SetTextColor(draw.hDC, color);
		::TextOutW(draw.hDC, x + prefix.cx, y, sample.Mid(suspect, 1), 1);
	}
	if (active && (style != SmartSpellcheck::Style::Letters || highContrast))
	{
		const int from = x + (style == SmartSpellcheck::Style::Letters ? prefix.cx : 0);
		const int width = style == SmartSpellcheck::Style::Letters ? letter.cx : whole.cx;
		const int unit = UiMetrics::ScaleForDpi(1, dpi);
		const int baseline = y + whole.cy - unit;
		CBrush accent;
		accent.CreateSolidBrush(color);
		for (int i = 0; i < width; i += unit)
		{
			const int step = i / unit;
			if ((mixed || highContrast) && step % 3 != 0) continue;
			const int wave = !mixed && !highContrast && (step % 4 == 1 || step % 4 == 2) ? unit : 0;
			const RECT mark{from + i, baseline - wave, from + (std::min)(i + unit, width), baseline - wave + unit};
			::FillRect(draw.hDC, &mark, accent);
		}
	}
	::RestoreDC(draw.hDC, saved);
	return TRUE;
}
LRESULT CSettingsSpellingPage::OnSpellcheckerChanged(WORD, WORD, HWND, BOOL&) { UpdateDependencies(); return 0; }
LRESULT CSettingsSpellingPage::OnClickedOK(WORD, WORD, HWND, BOOL&)
{
	return ForwardSettingsDialogCommand(m_hWnd, IDOK);
}
LRESULT CSettingsSpellingPage::OnClickedCancel(WORD, WORD, HWND, BOOL&) {
	return ForwardSettingsDialogCommand(m_hWnd, IDCANCEL);
}
bool CSettingsSpellingPage::Validate()
{
	if(m_enabled.GetCheck() != BST_CHECKED)
		return true;
	CString storedPath; m_dictionary.GetWindowText(storedPath); storedPath.Trim();
	if(storedPath.IsEmpty())
		return true;
	CString path = U::ResolveUserDataFile(storedPath);
	if(::GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES && ::GetLastError() == ERROR_FILE_NOT_FOUND)
	{
		const CString source = U::FindUserDataSource(storedPath, m_legacyDirectory);
		if(!source.IsEmpty()) path = source;
	}
	const DWORD attributes = ::GetFileAttributes(path);
	if(attributes == INVALID_FILE_ATTRIBUTES)
	{
		CString directory(path); ::PathRemoveFileSpec(directory.GetBuffer()); directory.ReleaseBuffer();
		const DWORD directoryAttributes = ::GetFileAttributes(directory);
		if(directoryAttributes != INVALID_FILE_ATTRIBUTES && (directoryAttributes & FILE_ATTRIBUTE_DIRECTORY)) return true;
		DictionaryError(m_hWnd, L"fbe.settings.spelling.parent_missing", L"The custom dictionary parent directory does not exist."); m_dictionary.SetFocus(); return false;
	}
	if(attributes & FILE_ATTRIBUTE_DIRECTORY)
	{
		DictionaryError(m_hWnd, L"fbe.settings.spelling.path_is_directory", L"The selected custom dictionary path is a directory."); m_dictionary.SetFocus(); return false;
	}
	HANDLE file = ::CreateFile(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if(file == INVALID_HANDLE_VALUE) { DictionaryError(m_hWnd, L"fbe.settings.spelling.read_failed", L"The custom dictionary cannot be read."); m_dictionary.SetFocus(); return false; }
	::CloseHandle(file);
	file = ::CreateFile(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if(file == INVALID_HANDLE_VALUE && m_currentDictionaryPath.CompareNoCase(m_initialDictionaryPath) != 0 &&
		m_warnedDictionaryPath.CompareNoCase(m_currentDictionaryPath) != 0)
	{
		m_warnedDictionaryPath = m_currentDictionaryPath;
		U::MessageBox(m_hWnd, FbeLoadRuntimeStringByKey(L"fbe.settings.spelling.read_only_warning", L"This dictionary can be used for checking, but new words cannot be saved to it."), FbeLoadRuntimeStringByKey(L"fbe.settings.validation.caption", L"Settings"), MB_OK | MB_ICONWARNING);
	}
	if(file != INVALID_HANDLE_VALUE) ::CloseHandle(file);
	return true;
}
bool CSettingsSpellingPage::PrepareCommit(SettingsFileTransaction& files, CString& error)
{
	if(m_enabled.GetCheck() != BST_CHECKED) return true;
	CString storedPath; m_dictionary.GetWindowText(storedPath); storedPath.Trim();
	if(storedPath.IsEmpty()) return true;
	const CString path = U::ResolveUserDataFile(storedPath);
	const auto failure = [&](LPCWSTR key, LPCWSTR fallback, DWORD reason) {
		SettingsPreparationFailed(error, path, reason);
		error = FbeLoadRuntimeStringByKey(key, fallback) + L"\n" + error;
		return false;
	};
	if(::GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) return true;
	const DWORD code = ::GetLastError();
	if(code != ERROR_FILE_NOT_FOUND) { return failure(L"fbe.settings.spelling.read_failed", L"The custom dictionary cannot be read.", code); }
	const CString temporary = SettingsFileTransaction::Temporary(path);
	if(temporary.IsEmpty()) { return failure(L"fbe.settings.spelling.create_failed", L"Cannot create the dictionary. Check write access to its folder and free disk space.", ::GetLastError()); }
	files.Add(path, temporary, true);
	const CString source = U::FindUserDataSource(storedPath, m_legacyDirectory);
	if(!source.IsEmpty() && !::CopyFileW(source, temporary, FALSE))
	{
		return failure(L"fbe.settings.spelling.read_failed", L"The custom dictionary cannot be read.", ::GetLastError());
	}
	if(!source.IsEmpty())
	{
		const DWORD attributes = ::GetFileAttributesW(temporary);
		if(attributes == INVALID_FILE_ATTRIBUTES || !::SetFileAttributesW(temporary, attributes & ~FILE_ATTRIBUTE_READONLY))
		{
			return failure(L"fbe.settings.spelling.create_failed", L"Cannot create the dictionary. Check write access to its folder and free disk space.", ::GetLastError());
		}
	}
	return true;
}
void CSettingsSpellingPage::Commit() { _Settings.SetUseSpellChecker(m_enabled.GetCheck() == BST_CHECKED); _Settings.SetHighlightMisspells(m_highlight.GetCheck() == BST_CHECKED); _Settings.SetCheckRussianYoUsage(m_checkYoUsage.GetCheck() == BST_CHECKED);
	_Settings.SetSmartSpellcheck({SmartSpellcheck::ParseStyle(m_style.GetCurSel()),
		IsDlgButtonChecked(IDC_SPELL_OCR) == BST_CHECKED, IsDlgButtonChecked(IDC_SPELL_MIXED) == BST_CHECKED});
	CString path; m_dictionary.GetWindowText(path); path.Trim(); _Settings.SetCustomDict(path); }
bool CSettingsSpellingPage::CancelChanges() { return true; }
LRESULT CSettingsSpellingPage::OnBrowseDictionary(WORD, WORD, HWND, BOOL&)
{
	CString current; m_dictionary.GetWindowText(current); current.Trim();
	const std::wstring dicCaption = std::wstring(FbeLoadRuntimeStringByKey(L"fbe.settings.spelling.filter.dictionary", L"Dictionaries (*.dic)"));
	const std::wstring allCaption = std::wstring(FbeLoadRuntimeStringByKey(L"fbe.settings.spelling.filter.all_files", L"All files (*.*)"));
	const COMDLG_FILTERSPEC filters[] = { { dicCaption.c_str(), L"*.dic" }, { allCaption.c_str(), L"*.*" } };
	ModernFileDialog::Request request;
	request.title = FbeLoadRuntimeStringByKey(L"fbe.settings.spelling.browse_title", L"Choose custom dictionary").GetString();
	request.defaultExtension = L"dic"; request.fileMustExist = true; request.pathMustExist = true;
	request.filters = filters; request.filterCount = _countof(filters); request.filterIndex = 1;
	request.initialFileName = current.GetString();
	const ModernFileDialog::Result result = ModernFileDialog::Show(m_hWnd, request);
	if(result.outcome == ModernFileDialog::Outcome::Accepted && !result.paths.empty()) { m_dictionary.SetWindowText(result.paths.front().c_str()); UpdateDictionaryTooltip(); Validate(); }
	else if(result.outcome == ModernFileDialog::Outcome::Failed) StartupTrace::HResult(L"file-dialog", L"FD106", result.error, L"Browse custom dictionary");
	return 0;
}
LRESULT CSettingsSpellingPage::OnDictionaryChanged(WORD, WORD, HWND, BOOL&)
{
	CString stored; m_dictionary.GetWindowText(stored); stored.Trim();
	const CString resolved = U::ResolveUserDataFile(stored);
	if(resolved.CompareNoCase(m_currentDictionaryPath) != 0) m_warnedDictionaryPath.Empty();
	m_currentDictionaryPath = resolved;
	UpdateDictionaryTooltip();
	return 0;
}
void CSettingsSpellingPage::UpdateDictionaryTooltip()
{
	CString stored; m_dictionary.GetWindowText(stored); stored.Trim();
	const CString resolved = U::ResolveUserDataFile(stored);
	CString text;
	if(!stored.IsEmpty() && stored.CompareNoCase(resolved) != 0)
		text.Format(FbeLoadRuntimeStringByKey(L"fbe.settings.tooltip.spelling.custom_dictionary_dynamic", L"Stored: %s\nActual path: %s"), stored.GetString(), resolved.GetString());
	else
		text.Format(FbeLoadRuntimeStringByKey(L"fbe.settings.tooltip.spelling.custom_dictionary_absolute", L"Path: %s"), resolved.GetString());
	m_tooltips.UpdateText(m_dictionary, text);
}
