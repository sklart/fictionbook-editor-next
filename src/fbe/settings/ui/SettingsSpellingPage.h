#pragma once
#include <atlhost.h>
#include "..\\..\\resource.h"
#include "SettingsPageLifecycle.h"
#include "SettingsTooltips.h"

class CSettingsSpellingPage : public CAxDialogImpl<CSettingsSpellingPage>, public ISettingsPage
{
	friend class CSettingsDlg;
	CString m_legacyDirectory, m_initialDictionaryPath, m_currentDictionaryPath, m_warnedDictionaryPath;
	CButton m_enabled;
	CButton m_highlight;
	CButton m_checkYoUsage;
	CEdit m_dictionary;
	CComboBox m_style;
	CSettingsTooltips m_tooltips;
public:
	explicit CSettingsSpellingPage(const CString& legacyDirectory = CString()) : m_legacyDirectory(legacyDirectory) {}
	enum { IDD = IDD_SETTINGS_SPELLING };
	BEGIN_MSG_MAP(CSettingsSpellingPage)
		MESSAGE_HANDLER(WM_INITDIALOG, OnInitDialog)
		MESSAGE_HANDLER(WM_DRAWITEM, OnDrawPreview)
		COMMAND_HANDLER(IDC_SPELL_STYLE, CBN_SELCHANGE, OnPreviewChanged)
		COMMAND_HANDLER(IDC_SPELL_OCR, BN_CLICKED, OnPreviewChanged)
		COMMAND_HANDLER(IDC_SPELL_MIXED, BN_CLICKED, OnPreviewChanged)
		COMMAND_HANDLER(IDC_BACKGROUNDSPELLCHECK, BN_CLICKED, OnPreviewChanged)
		COMMAND_HANDLER(IDC_SPELL_DEFAULTS, BN_CLICKED, OnDefaults)
		COMMAND_HANDLER(IDOK, BN_CLICKED, OnClickedOK)
		COMMAND_HANDLER(IDCANCEL, BN_CLICKED, OnClickedCancel)
	COMMAND_HANDLER(IDC_USESPELLCHECKER, BN_CLICKED, OnSpellcheckerChanged)
	COMMAND_HANDLER(IDC_DICTPATH, BN_CLICKED, OnBrowseDictionary)
	COMMAND_HANDLER(IDC_CUSTOM_DICT, EN_CHANGE, OnDictionaryChanged)
		CHAIN_MSG_MAP(CAxDialogImpl<CSettingsSpellingPage>)
	END_MSG_MAP()
	LRESULT OnInitDialog(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnClickedOK(WORD, WORD, HWND, BOOL&);
	LRESULT OnClickedCancel(WORD, WORD, HWND, BOOL&);
	LRESULT OnSpellcheckerChanged(WORD, WORD, HWND, BOOL&);
	LRESULT OnBrowseDictionary(WORD, WORD, HWND, BOOL&);
	LRESULT OnDictionaryChanged(WORD, WORD, HWND, BOOL&);
	bool Validate(); bool PrepareCommit(SettingsFileTransaction& files, CString& error); void Commit(); bool CancelChanges();
private:
	LRESULT OnDrawPreview(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnPreviewChanged(WORD, WORD, HWND, BOOL&);
	LRESULT OnDefaults(WORD, WORD, HWND, BOOL&);
	void UpdateDependencies();
	void UpdateDictionaryTooltip();
};
