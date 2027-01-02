#include "stdafx.h"
#include "../common/diagnostics/TraceZone.h"
#include "resource.h"
#include "res1.h"
#include <iostream>
#include <fstream>
#include <vector>
#include "FBE.h"
#include "Speller.h"
#include "SpellParagraphTraversal.h"
#include "RussianYoUsage.h"
#include "RuntimeLocalization.h"
#include "ThemeManager.h"
#include "UiMetrics.h"
#include "StartupTrace.h"
#include "utils.h"

static void SetRuntimeSpellText(HWND dialog, int controlId, LPCWSTR key, LPCWSTR fallback)
{
	const CString text = FbeLoadRuntimeStringByKey(key, fallback);
	if (!text.IsEmpty())
		::SetDlgItemText(dialog, controlId, text);
}

// Delimiters are expressed with Unicode escapes so their code points survive
// source-file encoding changes. Keep this set aligned with the legacy list.
const CString Tokens(L" .,?\u2013!\u2014\u2026\r\n\t\"\u00AB\u00BB\u201C\u201D\u2018\u2019:;<>(){}[]\u00A0\u2003\u2000\u2001\u2002\u2003\u2004\u2005\u2006\u2007\u2008\u2009\u200A\u200B\u202F\u205F\u2060\u3000\u2012\u2013\u2014\u00BA\u25A1\u25AB\u25E6\u201E\u201C");

// spell check dialog initialisation
LRESULT CSpellDialog::OnInitDialog(UINT /* unused: uMsg */, WPARAM /* unused: wParam */, LPARAM /* unused: lParam */, BOOL& /* unused: bHandled */)
{
	FbeApplyRuntimeDialogLocalization(m_hWnd, IDD_SPELL_CHECK);
	m_BadWord = GetDlgItem(IDC_SPELL_BEDWORD);
	m_Replacement = GetDlgItem(IDC_SPELL_REPLACEMENT);
	m_Suggestions = GetDlgItem(IDC_SPELL_SUGG_LIST);
	m_IgnoreContinue = GetDlgItem(IDC_SPELL_IGNORE);
	m_WasSuspended = false;

	SetWindowText(FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_spell_check.caption", L"Spell Check"));
	SetRuntimeSpellText(m_hWnd, IDCANCEL, L"fbe.dialog.idd_spell_check.cancel", L"Cancel");
	SetRuntimeSpellText(m_hWnd, IDC_SPELL_IGNORE, L"fbe.dialog.idd_spell_check.ignore", L"Ignore");
	SetRuntimeSpellText(m_hWnd, IDC_SPELL_IGNOREALL, L"fbe.dialog.idd_spell_check.ignore_all", L"Ignore All");
	SetRuntimeSpellText(m_hWnd, IDC_SPELL_CHANGE, L"fbe.dialog.idd_spell_check.change", L"Change");
	SetRuntimeSpellText(m_hWnd, IDC_SPELL_CHANGEALL, L"fbe.dialog.idd_spell_check.change_all", L"Change All");
	SetRuntimeSpellText(m_hWnd, IDC_SPELL_ADD, L"fbe.dialog.idd_spell_check.add", L"Add");
	SetRuntimeSpellText(m_hWnd, IDC_SPELL_SUGGEST, L"fbe.dialog.idd_spell_check.suggest", L"Suggest");
	SetRuntimeSpellText(m_hWnd, IDC_SPELL_UNDO, L"fbe.dialog.idd_spell_check.undo", L"Undo");

	FitLocalizedControls();
	UpdateData();
	CenterWindow();
	return 1;
}

void CSpellDialog::FitLocalizedControls()
{
	HDC dc = ::GetDC(m_hWnd);
	if(!dc) return;
	const UINT dpi = UiMetrics::DpiForWindow(m_hWnd);
	const int labelGap = UiMetrics::ScaleForDpi(4, dpi);
	const int buttonPadding = UiMetrics::ScaleForDpi(20, dpi);
	auto rect = [this](int id) {
		RECT result = {};
		::GetWindowRect(GetDlgItem(id), &result);
		::MapWindowPoints(NULL, m_hWnd, reinterpret_cast<POINT*>(&result), 2);
		return result;
	};
	auto textWidth = [this, dc](int id, LPCWSTR alternate = NULL) {
		HWND control = GetDlgItem(id);
		wchar_t text[512] = {};
		if(alternate) wcsncpy_s(text, alternate, _TRUNCATE);
		else ::GetWindowTextW(control, text, _countof(text));
		HFONT font = reinterpret_cast<HFONT>(::SendMessage(control, WM_GETFONT, 0, 0));
		HFONT previous = font ? static_cast<HFONT>(::SelectObject(dc, font)) : NULL;
		RECT measure = { 0, 0, 10000, 0 };
		::DrawTextW(dc, text, -1, &measure, DT_CALCRECT | DT_SINGLELINE);
		if(previous) ::SelectObject(dc, previous);
		return static_cast<int>(measure.right - measure.left);
	};
	int labelGrowth = 0;
	for(int id : { IDC_SPELL_NOT_IN_DICTIONARY, IDC_SPELL_CHANGE_TO, IDC_SPELL_SUGGESTIONS })
	{
		const RECT label = rect(id);
		labelGrowth = (std::max)(labelGrowth,
			textWidth(id) + labelGap - static_cast<int>(label.right - label.left));
	}
	labelGrowth = (std::max)(0, labelGrowth);
	const RECT first = rect(IDC_SPELL_IGNORE);
	const RECT second = rect(IDC_SPELL_IGNOREALL);
	int firstWidth = first.right - first.left;
	int secondWidth = second.right - second.left;
	for(int id : { IDC_SPELL_IGNORE, IDC_SPELL_CHANGE, IDC_SPELL_ADD, IDC_SPELL_UNDO })
		firstWidth = (std::max)(firstWidth, textWidth(id) + buttonPadding);
	const CString continueText = FbeLoadCString(IDS_SPELL_CONTINUE);
	firstWidth = (std::max)(firstWidth, textWidth(IDC_SPELL_IGNORE, continueText) + buttonPadding);
	for(int id : { IDC_SPELL_IGNOREALL, IDC_SPELL_CHANGEALL, IDC_SPELL_SUGGEST, IDCANCEL })
		secondWidth = (std::max)(secondWidth, textWidth(id) + buttonPadding);
	::ReleaseDC(m_hWnd, dc);
	const int firstGrowth = firstWidth - (first.right - first.left);
	const int secondGrowth = secondWidth - (second.right - second.left);
	const int growth = labelGrowth + firstGrowth + secondGrowth;
	if(growth <= 0) return;
	auto move = [this, &rect](int id, int offsetX, int extraWidth) {
		const RECT old = rect(id);
		::SetWindowPos(GetDlgItem(id), NULL, old.left + offsetX, old.top,
			old.right - old.left + extraWidth, old.bottom - old.top, SWP_NOZORDER | SWP_NOACTIVATE);
	};
	for(int id : { IDC_SPELL_NOT_IN_DICTIONARY, IDC_SPELL_CHANGE_TO, IDC_SPELL_SUGGESTIONS })
		move(id, 0, labelGrowth);
	for(int id : { IDC_SPELL_BEDWORD, IDC_SPELL_REPLACEMENT })
		move(id, labelGrowth, firstGrowth + secondGrowth);
	move(IDC_SPELL_SUGG_LIST, 0, labelGrowth);
	for(int id : { IDC_SPELL_IGNORE, IDC_SPELL_CHANGE, IDC_SPELL_ADD, IDC_SPELL_UNDO })
		move(id, labelGrowth, firstGrowth);
	for(int id : { IDC_SPELL_IGNOREALL, IDC_SPELL_CHANGEALL, IDC_SPELL_SUGGEST, IDCANCEL })
		move(id, labelGrowth + firstGrowth, secondGrowth);
	RECT window = {};
	::GetWindowRect(m_hWnd, &window);
	::SetWindowPos(m_hWnd, NULL, window.left, window.top, window.right - window.left + growth,
		window.bottom - window.top, SWP_NOZORDER | SWP_NOACTIVATE);
}

LRESULT CSpellDialog::OnActivate(UINT, WPARAM wParam, LPARAM, BOOL&)
{
	if (wParam == WA_INACTIVE)
	{
		CString txt;
		txt = FbeLoadCString(IDS_SPELL_CONTINUE);
		m_IgnoreContinue.SetWindowText (txt);

		GetDlgItem(IDC_SPELL_IGNOREALL).EnableWindow(FALSE);
		GetDlgItem(IDC_SPELL_CHANGE).EnableWindow(FALSE);
		GetDlgItem(IDC_SPELL_CHANGEALL).EnableWindow(FALSE);
		GetDlgItem(IDC_SPELL_ADD).EnableWindow(FALSE);
		m_Replacement.EnableWindow(FALSE);
		m_Suggestions.EnableWindow(FALSE);
		m_WasSuspended = true;

		UpdateWindow();
	}
	return 0;
}

LRESULT CSpellDialog::UpdateData()
{
	SetWindowText(FbeLoadRuntimeStringByKey(
		m_isYoWarning ? L"fbe.spelling.yo.warning" : L"fbe.dialog.idd_spell_check.caption",
		m_isYoWarning ? L"Possible incorrect use of ё" : L"Spell Check"));
	SetRuntimeSpellText(m_hWnd, IDC_SPELL_NOT_IN_DICTIONARY,
		m_isYoWarning ? L"fbe.spelling.yo.word_label" : L"fbe.dialog.idd_spell_check.not_in_dictionary",
		m_isYoWarning ? L"Word:" : L"Not in dictionary:");
	m_BadWord.SetWindowText (m_sBadWord);
	m_Suggestions.ResetContent();
	m_Replacement.SetWindowText(L"");
	m_sReplacement.Empty();
	if (m_strSuggestions)
		for (int i=0; i<m_strSuggestions->GetSize(); i++)
		{
			m_Suggestions.AddString((*m_strSuggestions)[i]);
		}
	if (m_strSuggestions && m_strSuggestions->GetSize() > 0) {
		m_Suggestions.SetCurSel(0);
		m_Replacement.SetWindowText((*m_strSuggestions)[0]);
	}

	if(m_Speller->GetUndoState())
		GetDlgItem(IDC_SPELL_UNDO).EnableWindow(TRUE);
	else
		GetDlgItem(IDC_SPELL_UNDO).EnableWindow(FALSE);

	return 1;
}

LRESULT CSpellDialog::OnSelChange(WORD /* unused: wNotifyCode */, WORD /* unused: wID */, HWND /* unused: hWndCtl */, BOOL& /* unused: bHandled */)
{
	CString strText;
	if (m_Suggestions.GetText(m_Suggestions.GetCurSel(),strText))
		m_Replacement.SetWindowText(strText);
	return 0;
}

// change text to suggested word on doubleclick
LRESULT CSpellDialog::OnSelDblClick(WORD /* unused: wNotifyCode */, WORD /* unused: wID */, HWND /* unused: hWndCtl */, BOOL& bHandled)
{
	CString strText;
	if (m_Suggestions.GetText(m_Suggestions.GetCurSel(),strText))
	{
		m_Replacement.SetWindowText(strText);
		OnChange(0, 0, 0, bHandled);
	}
	return 0;
}

LRESULT CSpellDialog::OnEditChange(WORD /* unused: wNotifyCode */, WORD /* unused: wID */, HWND /* unused: hWndCtl */, BOOL& /* unused: bHandled */)
{
	m_Replacement.GetWindowText(m_sReplacement);
	return 0;
}

LRESULT CSpellDialog::OnCancel(WORD, WORD /* unused: wID */, HWND, BOOL&)
{ 
	ATLASSERT(m_Speller!=NULL);
	m_Speller->EndDocumentCheck();
	return 0;
}

LRESULT CSpellDialog::OnIgnore(WORD, WORD /* unused: wID */, HWND, BOOL&)
{
	ATLASSERT(m_Speller!=NULL);
	if (m_WasSuspended)
	{
		CString txt;
		txt = FbeLoadCString(IDC_SPELL_IGNORE);
		m_IgnoreContinue.SetWindowText (txt);

		GetDlgItem(IDC_SPELL_IGNOREALL).EnableWindow(TRUE);
		GetDlgItem(IDC_SPELL_CHANGE).EnableWindow(TRUE);
		GetDlgItem(IDC_SPELL_CHANGEALL).EnableWindow(TRUE);
		GetDlgItem(IDC_SPELL_ADD).EnableWindow(TRUE);
		m_Replacement.EnableWindow(TRUE);
		m_Suggestions.EnableWindow(TRUE);
		m_WasSuspended = false;

		UpdateWindow();
		m_Speller->StartDocumentCheck();
	}
	else 
		m_Speller->ContinueDocumentCheck();

	return 0;
}

LRESULT CSpellDialog::OnIgnoreAll(WORD, WORD /* unused: wID */, HWND, BOOL&)
{
	ATLASSERT(m_Speller!=NULL);
	m_Speller->IgnoreAll(m_sBadWord);
	m_Speller->ContinueDocumentCheck();
	return 0;
}

LRESULT CSpellDialog::OnChange(WORD, WORD /* unused: wID */, HWND, BOOL&)
{
	ATLASSERT(m_Speller!=NULL);
	m_Speller->BeginUndoUnit(L"replace word");
	m_Speller->Replace(m_sReplacement);
	m_Speller->EndUndoUnit();
	m_Speller->ContinueDocumentCheck();
	return 0;
}

LRESULT CSpellDialog::OnChangeAll(WORD, WORD /* unused: wID */, HWND, BOOL&)
{
	ATLASSERT(m_Speller!=NULL);
	m_Speller->AddReplacement(m_sBadWord,m_sReplacement);
	m_Speller->BeginUndoUnit(L"replace word");
	m_Speller->Replace(m_sReplacement);
	m_Speller->EndUndoUnit();
	m_Speller->ContinueDocumentCheck();
	return 0;
}

LRESULT CSpellDialog::OnAdd(WORD, WORD /* unused: wID */, HWND, BOOL&)
{
	ATLASSERT(m_Speller!=NULL);
	m_Speller->AddToDictionary(m_sBadWord);
	m_Speller->ContinueDocumentCheck();
	return 0;
}

LRESULT CSpellDialog::OnUndo(WORD, WORD /* unused: wID */, HWND, BOOL&)
{
	ATLASSERT(m_Speller!=NULL);
	m_Speller->Undo();
	UpdateData();
	return 0;
}


/////////////////////////////////////////////////////////////////////////////////////////////
//
// CSpeller methods
//
////////////////////////////////////////////////////////////////////////////////////////////

Hunhandle* CSpeller::LoadDictionary(CString dictPath, CString dictName)
{
	USES_CONVERSION;
	Hunhandle* dict = NULL;

	if ( ATLPath::FileExists(dictPath+dictName+L".aff") && ATLPath::FileExists(dictPath+dictName+L".dic"))
	{
		// create dictionary from file
		const CStringA affPath = T2A(dictPath + dictName + L".aff");
		const CStringA dicPath = T2A(dictPath + dictName + L".dic");
		dict = Hunspell_create(affPath, dicPath);
	}
	return dict;
}
UINT CSpeller::DetectDictionaryCodePage(Hunhandle* dict, UINT fallbackCodePage)
{
	if (!dict)
		return fallbackCodePage;
	const char* encoding = Hunspell_get_dic_encoding(dict);
	if (!encoding || !*encoding)
		return fallbackCodePage;
	CStringA encodingName(encoding);
	encodingName.MakeUpper();
	if (encodingName == "UTF-8" || encodingName == "UTF8")
		return CP_UTF8;
	if (encodingName == "KOI8-R")
		return 20866;
	if (encodingName == "WINDOWS-1251" || encodingName == "CP1251")
		return 1251;
	if (encodingName == "ISO8859-1" || encodingName == "ISO-8859-1")
		return 28591;
	if (encodingName == "ISO8859-2" || encodingName == "ISO-8859-2")
		return 28592;
	if (encodingName == "ISO8859-15" || encodingName == "ISO-8859-15")
		return 28605;
	return fallbackCodePage;
}

//
// CSpeller constructor
//
CSpeller::CSpeller(CString dictPath):
	m_prevSelRange(nullptr), m_spell_dlg(nullptr), m_Enabled(true),
	m_HighlightMisspells(false), m_testCheckElementCalls(0), m_testVisitedParagraphs(0), m_testCheckScrollCalls(0), m_prevY(0), m_codePage(CP_UTF8),
	m_frame(nullptr), m_Lang(LANG_EN),
	m_menuSuggestions(nullptr), m_DictPath(dictPath),
	m_CustomDictCodepage(CP_UTF8), splitter(nullptr)
{

	// initialize all dictionaries
	for (int i=LANG_EN; i<=LANG_NONE; i++)
		m_Dictionaries.Add(dicts[i]);

	// but load only English and Russian dictionaries 
	m_Dictionaries[LANG_EN].handle = LoadDictionary(dictPath, dicts[LANG_EN].name);
	 m_Dictionaries[LANG_EN].codepage = DetectDictionaryCodePage(m_Dictionaries[LANG_EN].handle, m_Dictionaries[LANG_EN].codepage);
	 m_Dictionaries[LANG_RU].handle = LoadDictionary(dictPath, dicts[LANG_RU].name);
	 m_Dictionaries[LANG_RU].codepage = DetectDictionaryCodePage(m_Dictionaries[LANG_RU].handle, m_Dictionaries[LANG_RU].codepage);

	// Keep ASCII, typographic, and modifier-letter apostrophes inside tokens.
	// The complete English and Ukrainian word must reach Hunspell.
	splitter = new CSplitter(FbeSpellAlphaExceptions());
}

//
// CSpeller destructor
//
CSpeller::~CSpeller()
{
	EndDocumentCheck();
	delete m_menuSuggestions;
	delete splitter;
	// unload dictionaries
	for (int i=0; i<m_Dictionaries.GetSize(); i++)
		if (m_Dictionaries[i].handle) 
			Hunspell_destroy (m_Dictionaries[i].handle);
}

void CSpeller::AttachDocument(MSHTML::IHTMLDocumentPtr doc)
{
	if (!doc)
	{
		StartupTrace::Warning(L"speller", L"SP100", L"AttachDocument deferred: document is null");
		return;
	}
	// cansel spell check and destroy dialog
	EndDocumentCheck();

	// Segments and styles belong to the previous MSHTML document.
	ClearAllMarks();
	UpdateSmartRenderAppearance(-1);

	// clear collected ID's
	m_uniqIDs.clear();

	// clear (assigned to previous document) service arrays
	m_IgnoreWords.RemoveAll();
	m_ChangeWords.RemoveAll();
	m_ChangeWordsTo.RemoveAll();
	m_yoUsageCache.clear();

	// assign new document: all interfaces and variables
	m_doc2 = MSHTML::IHTMLDocument2Ptr(doc);

	// get web browser component
	MSHTML::IHTMLWindow2Ptr pWin(m_doc2->parentWindow);
	IServiceProviderPtr pISP(pWin);
	pISP->QueryService(IID_IWebBrowserApp, IID_IWebBrowser2,(void **)&m_browser); 

	m_doc3 = MSHTML::IHTMLDocument3Ptr(doc);
	m_doc4 = MSHTML::IHTMLDocument4Ptr(doc);
	m_fbw_body = m_doc3->getElementById(L"fbw_body");
	m_scrollElement = m_doc3->documentElement;
	m_mkc = MSHTML::IMarkupContainer2Ptr(m_doc4);
	m_ims = MSHTML::IMarkupServicesPtr(m_doc4);
	m_ihrs = MSHTML::IHighlightRenderingServicesPtr(m_doc4);
    m_ids = MSHTML::IDisplayServicesPtr(m_doc4);

	// create a render style (wavy red line)
	_bstr_t b;
	m_irs = m_doc4->createRenderStyle(b);
	m_irs->defaultTextSelection = "false";
	m_irs->textBackgroundColor = "transparent";
	m_irs->textColor = "transparent";
	m_irs->textDecoration = "underline";
	m_irs->textDecorationColor = "red";
	m_irs->textUnderlineStyle = "wave";
	m_irsYo = m_doc4->createRenderStyle(b);
	m_irsYo->defaultTextSelection = "false";
	m_irsYo->textBackgroundColor = "transparent";
	m_irsYo->textColor = "transparent";
	m_irsYo->textDecoration = "underline";
	m_irsYo->textUnderlineStyle = "wave";

	// detect document language
	SetDocumentLanguage();
}

void CSpeller::DetachDocument()
{
	try { EndDocumentCheck(); } catch (const _com_error&) { }
	m_prevSelRange = nullptr; m_selRange = nullptr;
	m_impStart = nullptr; m_impEnd = nullptr; m_undoSrv = nullptr;
	ClearAllMarks(); m_uniqIDs.clear(); m_yoUsageCache.clear();
	m_smartLetters.clear();
	UpdateSmartRenderAppearance(-1);
	m_checkedPageParagraphs.clear(); m_dictionaryWordResults.clear();
	m_IgnoreWords.RemoveAll(); m_ChangeWords.RemoveAll(); m_ChangeWordsTo.RemoveAll();
	m_CurrentSpellWord.Empty();
	if (m_menuSuggestions) m_menuSuggestions->RemoveAll();
	m_isRussianDocument = false;
	m_browser = nullptr; m_doc2 = nullptr; m_doc3 = nullptr; m_doc4 = nullptr;
	m_fbw_body = nullptr; m_scrollElement = nullptr; m_irs = nullptr; m_irsYo = nullptr;
	m_mkc = nullptr; m_ims = nullptr; m_ids = nullptr; m_ihrs = nullptr;
}

void CSpeller::SetDocumentLanguage()
{
	if (m_ihrs && !(m_smartOptions == SmartSpellcheck::Options{})) ClearAllMarks();
	m_smartLetters.clear();
	m_checkedPageParagraphs.clear();
	m_dictionaryWordResults.clear();
	m_yoUsageCache.clear();
	m_Lang = LANG_NONE;
	m_isRussianDocument = false;
	MSHTML::IHTMLSelectElementPtr elem = MSHTML::IHTMLDocument3Ptr(m_doc4)->getElementById(L"tiLang");
	if (elem)
	{
		CString lang(static_cast<LPCWSTR>(elem->value));
		for (int i=LANG_EN; i<LANG_NONE; i++)
			if (m_Dictionaries[i].name.Find(lang) == 0)
			{
				// load dictionary (if needed)
				if (!m_Dictionaries[i].handle)
					m_Dictionaries[i].handle = LoadDictionary(m_DictPath, dicts[i].name);
				m_Dictionaries[i].codepage = DetectDictionaryCodePage(m_Dictionaries[i].handle, m_Dictionaries[i].codepage);
				m_Lang = dicts[i].lang;
				m_isRussianDocument = m_Lang == LANG_RU;
				// special hack: for the bilingual spell-check of Russian texts
				// let's select English as a second language 
				// Russian words will be detected automatically
				if (m_Lang == LANG_RU) m_Lang = LANG_EN;
				break;
			}
	}
	// initiate background check
	if (m_Dictionaries[m_Lang].handle) HighlightMisspells();
	// no dictionary or language not supported
	else SetEnabled (false);
}

// 
// Return selected word or word under caret
// 
MSHTML::IHTMLTxtRangePtr CSpeller::GetSelWordRange()
{
	MSHTML::IHTMLTxtRangePtr rng = 0;
	// fetch selection
	MSHTML::IHTMLTxtRangePtr selRange(m_doc2->selection->createRange());
	if (selRange) rng = selRange->duplicate();
	if (rng)
	{
		CString s(static_cast<LPCWSTR>(rng->text));
		if (!s.IsEmpty()) rng->collapse(VARIANT_TRUE);
		rng->expand(L"word");
		return rng;
	}
	else return 0;
}

// 
// Return word under caret
// 
CString CSpeller::GetSelWord()
{
	CString word(L"");
	MSHTML::IHTMLTxtRangePtr range = GetSelWordRange();
	if (range) word.SetString(range->text);
	return word.Trim();
}

//
// Do a spell-check and append popup menu (if nessasary)
// 
static MSHTML::IHTMLElementPtr GetParagraphContainer(MSHTML::IHTMLElementPtr elem);

bool CSpeller::IsMixedSelection(const CString& word)
{
	if (!m_smartOptions.mixed || word.IsEmpty() || m_IgnoreWords.Find(word) >= 0 ||
		FbeCustomDictionaryContains(m_CustomDict, word)) return false;
	const auto range = GetSelWordRange();
	if (!range) return false;
	const auto paragraph = GetParagraphContainer(range->parentElement());
	if (!paragraph) return false;
	const auto prefix = range->duplicate();
	if (FAILED(prefix->moveToElementText(paragraph)) ||
		FAILED(prefix->setEndPoint(L"EndToStart", range))) return false;
	const CString text(static_cast<LPCWSTR>(paragraph->innerText));
	const CString left(static_cast<LPCWSTR>(prefix->text));
	if (text.Left(left.GetLength()) != left) return false;
	int offset = left.GetLength();
	while (offset < text.GetLength() && (text[offset] == L' ' || text[offset] == L'\u00a0')) ++offset;
	if (text.Mid(offset, word.GetLength()) != word) return false;
	return SmartSpellcheck::MixedScript({word.GetString(), static_cast<size_t>(word.GetLength())},
		{text.GetString(), static_cast<size_t>(text.GetLength())}, offset) != 0;
}

void CSpeller::AppendSpellMenu (HMENU menu)
{
	CString word = GetSelWord();
	if (word.IsEmpty()) return;
	
	const SPELL_RESULT category = CheckWord(word);
	const bool mixed = category != SPELL_YO_WARNING && IsMixedSelection(word);
	if (category == SPELL_MISSPELL || category == SPELL_YO_WARNING || mixed)
	{
		CStrings* suggestions = category == SPELL_MISSPELL ? GetSuggestions(word) : new CStrings();
		if(category == SPELL_YO_WARNING)
		{
			CString correction;
			if(CheckRussianYoUsage(word, &correction)) suggestions->Add(correction);
		}
		delete m_menuSuggestions;
		m_menuSuggestions = suggestions;
		const int suggestionCount = m_menuSuggestions->GetSize();
		const int commandCapacity = ID_SPELL_REPLACE_LAST - ID_SPELL_REPLACE_FIRST + 1;
		// Bundled Hunspell supplies up to 15 entries. The OCR candidate budget
		// also fits within the reserved command range.
		if (suggestionCount > commandCapacity) {
			ATLASSERT(FALSE);
			return;
		}
		const int numSuggestions = suggestionCount;

		::AppendMenu(menu, MF_SEPARATOR, 0, NULL);
		if(category == SPELL_YO_WARNING)
		{
			const CString label = FbeLoadRuntimeStringByKey(L"fbe.spelling.yo.warning",
				L"Possible incorrect use of ё");
			::AppendMenu(menu, MF_STRING | MF_GRAYED, 0, label);
		}
		if (mixed)
		{
			const CString label = FbeLoadRuntimeStringByKey(L"fbe.spelling.mixed.warning",
				L"Possible mixture of Cyrillic and Latin letters");
			::AppendMenu(menu, MF_STRING | MF_GRAYED, 0, label);
			m_CurrentSpellWord = word;
		}
		const int primarySuggestionCount = numSuggestions < 8 ? numSuggestions : 8;
		for (int i=0; i<primarySuggestionCount; i++)
			::AppendMenu(menu, MF_STRING, ID_SPELL_REPLACE_FIRST+i, (*m_menuSuggestions)[i]);
		if (numSuggestions > primarySuggestionCount) {
			HMENU moreMenu = ::CreatePopupMenu();
			for (int i=primarySuggestionCount; i<numSuggestions; i++)
				::AppendMenu(moreMenu, MF_STRING, ID_SPELL_REPLACE_FIRST+i, (*m_menuSuggestions)[i]);
			CString moreLabel = FbeLoadRuntimeStringByKey(L"fbe.spelling.menu.more_suggestions", L"More suggestions");
			::AppendMenu(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(moreMenu), moreLabel);
		}
		if (numSuggestions > 0)
			::AppendMenu(menu, MF_SEPARATOR, 0, NULL);

		CString itemName;
		itemName = FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_spell_check.ignore_all", L"Ignore all");
		::AppendMenu(menu, MF_STRING, IDC_SPELL_IGNOREALL, itemName);

		itemName = FbeLoadRuntimeStringByKey(L"fbe.spelling.menu.add_to_dictionary", L"Add to dictionary");
		::AppendMenu(menu, MF_STRING, IDC_SPELL_ADD2DICT, itemName);
	}
}

//
// Replace misspelled word from the correct variant (from popup menu)
//
void CSpeller::Replace(int nIndex)
{
	if (m_menuSuggestions == nullptr || nIndex < 0 || nIndex >= m_menuSuggestions->GetSize()) return;
	MSHTML::IHTMLTxtRangePtr range = GetSelWordRange();
	CString addSpace(static_cast<LPCWSTR>(range->text));
	if (addSpace.Right(1) == L" ") addSpace.SetString(L" "); else addSpace.SetString(L"");
	try
	{ 
		CString replace = FbeRestoreSourceApostropheStyle(m_CurrentSpellWord, (*m_menuSuggestions)[nIndex]);
		 replace = replace + addSpace; 
		_bstr_t b = replace.AllocSysString();
		range->put_text(b);
	}
	catch(...){}
}

//
// Replace misspelled word from the correct variant (from dialog)
//
void CSpeller::Replace(CString word)
{
	if (m_selRange)
	{
		word = FbeRestoreSourceApostropheStyle(m_CurrentSpellWord, word);
		_bstr_t b = word.AllocSysString();
		m_selRange->put_text(b);
	}
}

void CSpeller::IgnoreAll(CString word)
{
	if (word.IsEmpty()) word = GetSelWord();
	if (CheckWord(word) != SPELL_OK || IsMixedSelection(word))
	{
		m_IgnoreWords.Add(FbeRemoveSoftHyphens(word));
		m_yoUsageCache.clear();
		// recheck page
		ClearAllMarks();
		HighlightMisspells();
	}
}

void CSpeller::AddToDictionary()
{
	CString word = GetSelWord();
	if (CheckWord(word) != SPELL_OK || IsMixedSelection(word)) AddToDictionary(word);
}

void CSpeller::AddToDictionary(CString word)
{
	word = FbeRemoveSoftHyphens(word);
	if (word.IsEmpty() || FbeCustomDictionaryContains(m_CustomDict, word)) return;
	Hunhandle* currDict = GetDictionary(word);
	if (!currDict) return;
	// Match spell/suggest apostrophe preparation; Hunspell applies ICONV itself.
	const CStringA encoded = FbeEncodeDictionaryWord(FbePrepareDictionaryWord(word), m_codePage);
	Hunspell_add(currDict, encoded);
	m_dictionaryWordResults.clear();
	m_smartLetters.clear();
	// The persisted spelling retains every original character except SHY.
	m_CustomDict.Add(word);
	m_yoUsageCache.clear();
	CString canonical = FbePrepareDictionaryWord(word);
	canonical.Replace(L"\u0301", L""); canonical.MakeLower();
	if(canonical.Find(L'ё') >= 0) m_yoCustomExceptions.insert(canonical.GetString());
	if(!SaveCustomDict()) U::MessageBox(m_frame, FbeLoadRuntimeStringByKey(L"fbe.spelling.custom_dictionary.save_failed", L"The word was added for this session, but the custom dictionary could not be saved."), FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_spell_check.caption", L"Spell Check"), MB_OK | MB_ICONERROR);
	ClearAllMarks();
	HighlightMisspells();
}

//
// Return dictionary based on word (bi-lingual hack)
//
Hunhandle* CSpeller::GetDictionary(CString word)
{
	// Leading discretionary hyphens do not identify the language of a word.
	if (!word.IsEmpty() && word[0] == L'\u00AD') word.TrimLeft(L'\u00AD');
	// select document dictionary (based on FB2 document settings)
	m_codePage = m_Dictionaries[m_Lang].codepage;
	Hunhandle* currDict = m_Dictionaries[m_Lang].handle;

	// special fix for Russian words at non-Russian document
	if (m_Lang != LANG_RU && m_Lang != LANG_UA && m_Lang != LANG_BY)
	{
		// try to detect Russian language: too dirty but simple
		// 0x0 - English or other latin, 0x4 - Russian
		unsigned char* sData = (unsigned char*)word.GetString();
		const bool ocrLeadingDigit = m_smartOptions.ocr && m_isRussianDocument && word.GetLength() >= 2 &&
			(word[0] == L'0' || word[0] == L'3') && SmartSpellcheck::Script(word[1]) == SmartSpellcheck::Alphabet::Cyrillic;
		if (sData[1] == 0x4 || ocrLeadingDigit)
		{
			// Russian language detected
			currDict = m_Dictionaries[LANG_RU].handle;
			m_codePage = m_Dictionaries[LANG_RU].codepage;
		}
	}
	return currDict;
}

//
// Return suggestions for misspell word
//
CStrings* CSpeller::GetSuggestions(CString word)
{
	word = FbePrepareDictionaryWord(word);

	auto suggestions = std::make_unique<CStrings>();
	Hunhandle* currDict = GetDictionary(word);
	if (!currDict)
		return suggestions.release();

	// Encode using the same normalized input path as SpellCheck.
	CStringA str = FbeEncodeDictionaryWord(word, m_codePage);
	struct HunspellList
	{
		Hunhandle* dictionary;
		char** items = nullptr;
		int count = 0;
		~HunspellList() { if (items) Hunspell_free_list(dictionary, &items, count); }
	} list{currDict};

	if (m_testCountHunspell) ++m_testHunspellCalls.suggest;
	try { list.count = Hunspell_suggest(currDict, &list.items, str); }
	catch(...) { return suggestions.release(); }

	const bool smart = m_smartOptions.ocr || m_smartOptions.style != SmartSpellcheck::Style::Classic;
	if (smart && SmartSpellcheck::SafeOffsets({word.GetString(), static_cast<size_t>(word.GetLength())}))
	{
		std::vector<CString> candidates;
		if (list.items && list.count > 0)
		{
			candidates.reserve(list.count);
			for (int i = 0; i < list.count; ++i)
				candidates.push_back(FbeDecodeDictionaryWord(list.items[i], m_codePage));
		}
		const auto alphabet = currDict == m_Dictionaries[LANG_RU].handle ||
			m_Lang == LANG_UA || m_Lang == LANG_BY || m_Lang == LANG_BG ?
			SmartSpellcheck::Alphabet::Cyrillic : SmartSpellcheck::Alphabet::Latin;
		if (m_smartOptions.ocr)
			for (const auto& value : SmartSpellcheck::OcrCandidates(word.GetString(), alphabet))
			{
				const CString candidate(value.c_str());
				if (std::find(candidates.begin(), candidates.end(), candidate) != candidates.end()) continue;
				if (m_testCountHunspell) ++m_testHunspellCalls.spell;
				if (Hunspell_spell(currDict, FbeEncodeDictionaryWord(candidate, m_codePage)) != 0)
					candidates.push_back(candidate);
			}

		std::vector<std::wstring_view> views;
		for (const auto& candidate : candidates)
			views.emplace_back(candidate.GetString(), candidate.GetLength());
		const auto ranked = SmartSpellcheck::Rank(word.GetString(), views, m_smartOptions.ocr, alphabet);
		if (m_smartLetters.size() >= 512) m_smartLetters.clear();
		m_smartLetters.insert_or_assign(word, SmartSpellcheck::ConfidentLetters(ranked));
		for (const auto& item : ranked) suggestions->Add(candidates[item.index]);
		return suggestions.release();
	}
	if (list.count <= 0 || !list.items)
		return suggestions.release();
	char** p = list.items;
	for (int i=0; i<list.count; i++)
	{
		CString s = FbeDecodeDictionaryWord(*p, m_codePage);
		suggestions->Add(s);
		p++;
	}
	return suggestions.release();
}

//
// Spell check the word
// CString "word" in UTF encoding
// if no "range" assigned, spellcheck is non-interactive
// "suggestions" (if assigned) will be filled by a replacement variants
//
SPELL_RESULT CSpeller::SpellCheck(CString word)
{
	SPELL_RESULT spellResult(SPELL_OK);
	const CString original(word);
	word = FbeRemoveSoftHyphens(word);
	if (word.IsEmpty()) return SPELL_OK;
	Hunhandle* currDict = GetDictionary(word);

	// do spell check
	if (currDict)
	{
		m_CurrentSpellWord = original;
		const bool cacheable = word.GetLength() <= 64;
		const auto found = cacheable ? m_dictionaryWordResults.find(word) : m_dictionaryWordResults.end();
		if (found != m_dictionaryWordResults.end()) {
			spellResult = found->second;
		} else {
			CString checkWord(word);
			if (splitter->AlphaExceptions().Find(word[word.GetLength()-1]) > -1)
				checkWord.Delete(word.GetLength()-1);
			checkWord = FbePrepareDictionaryWord(checkWord);
			checkWord.Replace(L"\u0301", L"");
			// Hunspell's Russian dictionary stores "ё" as "е".
			if (currDict == m_Dictionaries[LANG_RU].handle) checkWord.Replace(L"\u0451", L"\u0435");
			const CStringA encoded = FbeEncodeDictionaryWord(checkWord, m_codePage);
			try {
				if (m_testCountHunspell) ++m_testHunspellCalls.spell;
				spellResult = static_cast<SPELL_RESULT>(Hunspell_spell(currDict, encoded));
				// Ignore and replacement lists apply below on every call.
				if (cacheable) {
					if (m_dictionaryWordResults.size() >= 2048) m_dictionaryWordResults.clear();
					m_dictionaryWordResults.emplace(word, spellResult);
				}
			} catch (...) {}
		}

		if (spellResult != SPELL_OK)
		{
			// check ignore_all list first
			int nIdx = m_IgnoreWords.Find(word);
			if (nIdx > -1)
			{
				spellResult = SPELL_OK;
			}
			else
			{
				// check auto-replacement list
				nIdx = m_ChangeWords.Find(original);
				if (nIdx > -1)
				{
					spellResult = SPELL_CHANGEALL;
				}
				else
				{
					// check in custom dictionary
					if (FbeCustomDictionaryContains(m_CustomDict, word)) spellResult = SPELL_OK;
				}
			}
		}
	}
	return spellResult;
}

void CSpeller::SetSmartSpellcheck(SmartSpellcheck::Options options)
{
	if (m_smartOptions == options) return;
	m_smartOptions = options;
	m_dictionaryWordResults.clear();
	m_smartLetters.clear();
	ClearAllMarks();
	HighlightMisspells();
}

uint32_t CSpeller::AnalyzeMisspelling(const CString& word)
{
	const std::wstring_view text(word.GetString(), word.GetLength());
	if (!SmartSpellcheck::SafeOffsets(text)) return 0;
	const auto found = m_smartLetters.find(word);
	if (found != m_smartLetters.end()) return found->second;
	if (!m_smartBudget) return 0;
	--m_smartBudget;
	Hunhandle* dictionary = GetDictionary(word);
	if (!dictionary) return 0;

	const auto alphabet = dictionary == m_Dictionaries[LANG_RU].handle ||
		m_Lang == LANG_UA || m_Lang == LANG_BY || m_Lang == LANG_BG ?
		SmartSpellcheck::Alphabet::Cyrillic : SmartSpellcheck::Alphabet::Latin;
	const auto variants = SmartSpellcheck::BackgroundCandidates(text, m_smartOptions.ocr, alphabet);
	std::vector<std::wstring_view> accepted;
	for (const auto& variant : variants)
	{
		// Avoid proposing a number, mixed-script token, or identifier as a word.
		if (!std::all_of(variant.begin(), variant.end(), [alphabet](wchar_t c) {
			return SmartSpellcheck::Script(c) == alphabet;
		})) continue;
		if (m_testCountHunspell) ++m_testHunspellCalls.spell;
		if (Hunspell_spell(dictionary, FbeEncodeDictionaryWord(variant.c_str(), m_codePage)) != 0)
			accepted.emplace_back(variant);
	}
	const auto ranked = SmartSpellcheck::Rank(text, accepted, m_smartOptions.ocr, alphabet);
	const uint32_t letters = SmartSpellcheck::ConfidentLetters(ranked);
	if (m_smartLetters.size() >= 512) m_smartLetters.clear();
	m_smartLetters.emplace(word, letters);
	return letters;
}

void CSpeller::SetCheckRussianYoUsage(bool enabled)
{
	if(m_checkRussianYoUsage == enabled) return;
	m_checkRussianYoUsage = enabled;
	m_yoUsageCache.clear();
	if(m_ihrs) ClearAllMarks();
	HighlightMisspells();
}

bool CSpeller::CheckRussianYoUsage(CString word, CString* correction)
{
	if(!m_checkRussianYoUsage || !m_Enabled || !m_isRussianDocument ||
		(word.Find(L'ё') < 0 && word.Find(L'Ё') < 0)) return false;
	Hunhandle* dictionary = GetDictionary(word);
	if(!dictionary || dictionary != m_Dictionaries[LANG_RU].handle ||
		m_IgnoreWords.Find(FbeRemoveSoftHyphens(word)) >= 0 || FbeCustomDictionaryContains(m_CustomDict, word)) return false;
	CString canonical = FbePrepareDictionaryWord(word);
	canonical.Replace(L"\u0301", L"");
	CString key(canonical);
	key.MakeLower();
	const std::wstring cacheKey(key.GetString());
	if(m_yoCustomExceptions.find(cacheKey) != m_yoCustomExceptions.end()) return false;
	auto cached = m_yoUsageCache.find(cacheKey);
	bool warning = false;
	if(cached != m_yoUsageCache.end()) warning = cached->second;
	else
	{
		try
		{
			const CStringA original = FbeEncodeDictionaryWord(canonical, m_codePage);
			if(Hunspell_spell(dictionary, original) == 0)
			{
				CString confirmed;
				if(FbeConfirmedRussianYoCorrection(canonical, confirmed))
				{
					CString normalized(canonical);
					normalized.Replace(L'ё', L'е');
					normalized.Replace(L'Ё', L'Е');
					if(normalized.CompareNoCase(confirmed) == 0)
					{
						const CStringA accepted = FbeEncodeDictionaryWord(normalized, m_codePage);
						warning = Hunspell_spell(dictionary, accepted) != 0;
					}
				}
			}
		}
		catch(...) { warning = false; }
		if(m_yoUsageCache.size() >= 256) m_yoUsageCache.clear();
		m_yoUsageCache.emplace(cacheKey, warning);
	}
	if(warning && correction) *correction = FbePreserveRussianYoCorrectionFormatting(word);
	return warning;
}

SPELL_RESULT CSpeller::CheckWord(CString word)
{
	const SPELL_RESULT result = SpellCheck(word);
	return result == SPELL_OK && CheckRussianYoUsage(word) ? SPELL_YO_WARNING : result;
}

// Adjacent misspellings share one underline segment. Correct words and punctuation
// always split runs; no spelling result or document content is changed.
void CSpeller::MarkWords(MSHTML::IHTMLElementPtr elem, long uniqID, CWords& words,
	const CString& text)
{
	struct Run { int first, last; SPELL_RESULT category; uint32_t letters; bool mixed; };
	const bool classic = m_smartOptions.style == SmartSpellcheck::Style::Classic;
	const std::wstring_view paragraph(text.GetString(), text.GetLength());
	std::vector<Run> runs;
	for (int index = 0; index < words.GetSize(); ++index)
	{
		const CString& word = words.GetValueAt(index);
		const SPELL_RESULT category = CheckWord(word);
		const uint32_t mixedLetters = m_smartOptions.mixed && category != SPELL_YO_WARNING &&
			category != SPELL_CHANGEALL ?
			SmartSpellcheck::MixedScript({word.GetString(), static_cast<size_t>(word.GetLength())},
				paragraph, words.GetKeyAt(index)) : 0;
		const bool mixed = mixedLetters && !FbeCustomDictionaryContains(m_CustomDict, word) &&
			m_IgnoreWords.Find(word) < 0;
		if (category != SPELL_MISSPELL && category != SPELL_YO_WARNING && !mixed) continue;
		const uint32_t letters = mixed ? mixedLetters :
			(!classic && category == SPELL_MISSPELL ? AnalyzeMisspelling(word) : 0);
		bool join = category == SPELL_MISSPELL && !mixed && !letters && !runs.empty() &&
			!runs.back().mixed && !runs.back().letters &&
			runs.back().category == category && runs.back().last == index - 1;
		if (join)
		{
			const int gapStart = words.GetKeyAt(index - 1) + words.GetValueAt(index - 1).GetLength();
			for (int offset = gapStart; offset < words.GetKeyAt(index); ++offset)
				if (text[offset] != L' ' && text[offset] != L'\x00a0') { join = false; break; }
		}
		if (join) runs.back().last = index;
		else runs.push_back({ index, index, category, letters, mixed });
	}
	if (runs.empty()) return;
	MSHTML::IMarkupPointerPtr cursor, limit, start, end, last;
	m_ims->CreateMarkupPointer(&cursor);
	m_ims->CreateMarkupPointer(&limit);
	m_ims->CreateMarkupPointer(&start);
	m_ims->CreateMarkupPointer(&end);
	m_ims->CreateMarkupPointer(&last);
	cursor->MoveAdjacentToElement(elem, MSHTML::ELEM_ADJ_AfterBegin);
	limit->MoveAdjacentToElement(elem, MSHTML::ELEM_ADJ_BeforeEnd);
	int position = 0;
	for (const auto& run : runs)
	{
		// Token offsets increase: traverse each character only once per paragraph.
		for (; position < words.GetKeyAt(run.first); ++position)
			cursor->MoveUnit(MSHTML::MOVEUNIT_NEXTCHAR);
		start->MoveToPointer(cursor);
		end->MoveToPointer(limit);
		_bstr_t firstWord(words.GetValueAt(run.first));
		if (start->findText(firstWord, FINDTEXT_MATCHCASE, end, NULL) == S_FALSE) continue;
		if (run.last != run.first)
		{
			for (; position < words.GetKeyAt(run.last); ++position)
				cursor->MoveUnit(MSHTML::MOVEUNIT_NEXTCHAR);
			last->MoveToPointer(cursor);
			end->MoveToPointer(limit);
			_bstr_t lastWord(words.GetValueAt(run.last));
			if (last->findText(lastWord, FINDTEXT_MATCHCASE, end, NULL) == S_FALSE) continue;
		}
		if (!classic && run.letters &&
			AddLetterMarks(uniqID, start, end, words.GetValueAt(run.first), run.letters, run.mixed))
			continue;
		if (run.category == SPELL_YO_WARNING && m_irsYo)
			m_irsYo->textDecorationColor = ThemeManager::IsHighContrast() ? "WindowText" :
				(ThemeManager::IsDark() ? "#d7ba72" : "#9a6b00");
		const auto mixedStyle = run.mixed ? GetSmartRenderStyle(MixedWord) : MSHTML::IHTMLRenderStylePtr{};
		AddMark(uniqID, start, end, mixedStyle ? mixedStyle :
			(run.category == SPELL_YO_WARNING && m_irsYo ? m_irsYo : m_irs));
	}
}

void CSpeller::UpdateSmartRenderAppearance(int appearance)
{
	if (appearance >= 0)
	{
		if (appearance == m_smartStyleAppearance) return;
		ClearAllMarks();
	}
	for (auto& style : m_smartStyles) style = nullptr;
	m_smartStyleAppearance = appearance;
}

MSHTML::IHTMLRenderStylePtr CSpeller::GetSmartRenderStyle(SmartRenderStyle index)
{
	auto& style = m_smartStyles[index];
	if (style) return style;
	try
	{
		style = m_doc4->createRenderStyle(_bstr_t());
		++m_smartRenderStyleCreations;
		const bool mixed = index == MixedWord || index == MixedLetters || index == MixedBoth;
		const bool highContrast = ThemeManager::IsHighContrast();
		const char* color = highContrast ? "WindowText" :
			(mixed ? (ThemeManager::IsDark() ? "#9dc7ff" : "#174f9c") :
				(ThemeManager::IsDark() ? "#ff9696" : "#a81229"));
		style->defaultTextSelection = "false";
		style->textBackgroundColor = "transparent";
		style->textColor = index == MixedWord ? "transparent" : color;
		if (index == SmartBoth || index == MixedBoth || index == MixedWord || highContrast)
		{
			style->textDecoration = "underline";
			style->textDecorationColor = color;
			style->textUnderlineStyle = mixed || highContrast ? "dotted" : "wave";
		}
	}
	catch (const _com_error&)
	{
		style = nullptr;
	}
	return style;
}

bool CSpeller::AddMark(long id, MSHTML::IMarkupPointer* start, MSHTML::IMarkupPointer* end,
	MSHTML::IHTMLRenderStyle* style)
{
	MSHTML::IDisplayPointerPtr displayStart, displayEnd;
	MSHTML::IHighlightSegmentPtr segment;
	if (FAILED(m_ids->raw_CreateDisplayPointer(&displayStart)) ||
		FAILED(m_ids->raw_CreateDisplayPointer(&displayEnd)) ||
		FAILED(displayStart->raw_MoveToMarkupPointer(start, nullptr)) ||
		FAILED(displayEnd->raw_MoveToMarkupPointer(end, nullptr)) ||
		FAILED(m_ihrs->raw_AddSegment(displayStart, displayEnd, style, &segment)) || !segment)
		return false;
	m_ElementHighlights.emplace(id, segment);
	return true;
}

bool CSpeller::AddLetterMarks(long id, MSHTML::IMarkupPointer* start, MSHTML::IMarkupPointer* end,
	const CString& word, uint32_t letters, bool mixed)
{
	const bool combined = m_smartOptions.style == SmartSpellcheck::Style::Combined;
	MSHTML::IMarkupPointerPtr cursor;
	if (FAILED(m_ims->raw_CreateMarkupPointer(&cursor)) || FAILED(cursor->raw_MoveToPointer(start))) return false;
	std::vector<MSHTML::IMarkupPointerPtr> boundaries;
	boundaries.emplace_back(start);
	bool prior = (letters & 1) != 0;
	int remainingContexts = 128;
	for (int i = 0; i < word.GetLength(); ++i)
	{
		// Traverse UTF-16 text directly. Display caret movement may normalize
		// an endpoint to the other side of a tag and force layout of the page.
		while (true)
		{
			MSHTML::_MARKUP_CONTEXT_TYPE context{};
			MSHTML::IHTMLElementPtr element;
			long length = 1;
			wchar_t character{};
			if (--remainingContexts < 0 ||
				FAILED(cursor->raw_right(TRUE, &context, &element, &length, &character)))
				return false;
			if (context == MSHTML::CONTEXT_TYPE_Text)
			{
				if (length != 1 || character != word[i]) return false;
				break;
			}
			if (context != MSHTML::CONTEXT_TYPE_EnterScope && context != MSHTML::CONTEXT_TYPE_ExitScope)
				return false;
		}
		if (i + 1 == word.GetLength()) break;
		const bool next = (letters & (uint32_t{1} << (i + 1))) != 0;
		if (next == prior) continue;
		MSHTML::IMarkupPointerPtr boundary;
		if (FAILED(m_ims->raw_CreateMarkupPointer(&boundary)) || FAILED(boundary->raw_MoveToPointer(cursor)))
			return false;
		boundaries.push_back(boundary);
		prior = next;
	}
	long equal = FALSE;
	if (FAILED(cursor->raw_IsEqualTo(end, &equal)) || !equal) return false;
	boundaries.emplace_back(end);
	const auto colored = GetSmartRenderStyle(mixed ? (combined ? MixedBoth : MixedLetters) :
		(combined ? SmartBoth : SmartLetters));
	const auto underline = mixed ? GetSmartRenderStyle(MixedWord) : m_irs;
	if (!colored || (combined && !underline)) return false;
	bool marked = (letters & 1) != 0;
	const auto firstNew = m_ElementHighlights.upper_bound(id);
	auto lastExisting = firstNew == m_ElementHighlights.begin() ? m_ElementHighlights.end() : std::prev(firstNew);
	for (size_t i = 1; i < boundaries.size(); ++i, marked = !marked)
	{
		if ((marked || combined) && !AddMark(id, boundaries[i - 1], boundaries[i], marked ? colored : underline))
		{
			auto added = lastExisting == m_ElementHighlights.end() ? m_ElementHighlights.begin() : std::next(lastExisting);
			while (added != firstNew)
			{
				m_ihrs->raw_RemoveSegment(added->second);
				added = m_ElementHighlights.erase(added);
			}
			return false;
		}
	}
	return true;
}

size_t CSpeller::TestHighlightedWords(long elementID, LPCWSTR expectedWord)
{
	MSHTML::IHTMLBodyElementPtr body(m_doc2->body);
	MSHTML::IHTMLTxtRangePtr range(body->createTextRange());
	MSHTML::IMarkupPointerPtr start, end, previousEnd;
	m_ims->CreateMarkupPointer(&start);
	m_ims->CreateMarkupPointer(&end);
	m_ims->CreateMarkupPointer(&previousEnd);
	const auto segments = m_ElementHighlights.equal_range(elementID);
	bool first = true;
	size_t count = 0;
	for (auto segment = segments.first; segment != segments.second; ++segment)
	{
		segment->second->GetPointers(start, end);
		long rightOfPrevious = FALSE;
		if (!first && (FAILED(start->IsRightOf(previousEnd, &rightOfPrevious)) || !rightOfPrevious)) return 0;
		m_ims->MoveRangeToPointers(start, end, range);
		_bstr_t text(range->text);
		CString highlighted(static_cast<const wchar_t*>(text));
		int offset = 0;
		CString word = highlighted.Tokenize(L" \x00a0", offset);
		while (!word.IsEmpty())
		{
			if (word != expectedWord) return 0;
			++count;
			word = highlighted.Tokenize(L" \x00a0", offset);
		}
		previousEnd->MoveToPointer(end);
		first = false;
	}
	return count;
}

//
// Removes all highlights in the document and clear saved highlights
//
void CSpeller::ClearAllMarks()
{
	m_checkedPageParagraphs.clear();
	m_smartVisible.clear();
	for (HIGHLIGHT itr : m_ElementHighlights)
	{
		if (m_ihrs && itr.second) m_ihrs->raw_RemoveSegment(itr.second);
	}
	m_ElementHighlights.clear();
}

//
// Removes highlights for the unique element
//
void CSpeller::ClearMarks (int elemID)
{
	m_checkedPageParagraphs.erase(elemID);
	HIGHLIGHTS::iterator itr, lastElement;

	itr = m_ElementHighlights.find(elemID);
	if (itr != m_ElementHighlights.end())
	{
		lastElement = m_ElementHighlights.upper_bound(elemID);
		for ( ; itr != lastElement; ++itr)
			if (itr->second) 
				m_ihrs->raw_RemoveSegment(itr->second);

		m_ElementHighlights.erase(elemID);
	}
}

//
// Return the paragraph that owns an element. MSHTML can return EM, A, or
// another inline element from hit testing, but spell checking is paragraph based.
//
static MSHTML::IHTMLElementPtr GetParagraphContainer(MSHTML::IHTMLElementPtr element)
{
	while (element)
	{
		if (U::scmp(element->tagName, L"P") == 0)
			return element;
		element = element->parentElement;
	}
	return MSHTML::IHTMLElementPtr();
}

//
// Walk document order to the next paragraph without building a global DOM list.
//
static MSHTML::IHTMLElementPtr GetNextParagraph(
	MSHTML::IHTMLElementPtr element,
	MSHTML::IHTMLElementPtr documentBody)
{
	struct Accessor
	{
		MSHTML::IHTMLDOMNodePtr FirstChild(MSHTML::IHTMLDOMNodePtr node) const { return node->firstChild; }
		MSHTML::IHTMLDOMNodePtr NextSibling(MSHTML::IHTMLDOMNodePtr node) const { return node->nextSibling; }
		MSHTML::IHTMLDOMNodePtr Parent(MSHTML::IHTMLDOMNodePtr node) const { return node->parentNode; }
		bool IsParagraph(MSHTML::IHTMLDOMNodePtr node) const
		{
			MSHTML::IHTMLElementPtr candidate(node);
			return candidate && U::scmp(candidate->tagName, L"P") == 0;
		}
	};
	return MSHTML::IHTMLElementPtr(FbeNextParagraphInDocumentOrder(
		MSHTML::IHTMLDOMNodePtr(element), MSHTML::IHTMLDOMNodePtr(documentBody), Accessor()));
}

//
// Check one paragraph and update its highlights.
//
void CSpeller::CheckElement(MSHTML::IHTMLElementPtr elem, long uniqID)
{
	wchar_t testMode[2] = {};
	const bool collectDiagnostic = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_MODE", testMode, _countof(testMode)) == 1 && testMode[0] == L'1';
	if (collectDiagnostic) ++m_testCheckElementCalls;
	CWords words;
	elem = GetParagraphContainer(elem);
	if (!elem)
		return;
	if (collectDiagnostic) ++m_testVisitedParagraphs;

	CString html(static_cast<LPCWSTR>(elem->innerHTML));
	if (html.Find(L"<DIV") >= 0) return;

	CString innerText(static_cast<LPCWSTR>(elem->innerText));

	const bool empty = CString(innerText).Trim().IsEmpty();
	const bool smart = !(m_smartOptions == SmartSpellcheck::Options{});
	if (smart) UpdateSmartRenderAppearance(ThemeManager::IsHighContrast() ? 2 : static_cast<int>(ThemeManager::IsDark()));
	if (uniqID < 0)
	{
		if (empty && (!smart || m_ElementHighlights.empty())) return;
		const long before = smart && m_mkc ? m_mkc->GetVersionNumber() : -1;
		uniqID = MSHTML::IHTMLUniqueNamePtr(elem)->uniqueNumber;
		if (before >= 0)
		{
			const bool newId = m_uniqIDs.insert(uniqID).second;
			const long after = m_mkc->GetVersionNumber();
			if (newId && after > before && after - before == 1) AdvanceVersionNumber(m_doc2, before, after);
		}
	}
	ClearMarks(uniqID);
	if (empty) return;
	m_smartBudget = 4;
	if (smart) m_smartVisible.insert(uniqID);

	splitter->Split(&innerText, &words);
	MarkWords(elem, uniqID, words, innerText);
}

// 
// Check visible part of the document, run background check if view changed (scrolled)
//
void CSpeller::CheckScroll()
{
	++m_testCheckScrollCalls;
	if (m_scrollElement)
	{
		long Y = m_scrollElement->scrollTop;
		if (Y != m_prevY)
		{
			HighlightMisspells();
			m_prevY = Y;
		}
	}
}

void CSpeller::HighlightMisspells()
{
	if (m_HighlightMisspells && m_Enabled)
		CheckCurrentPage();
}


void CSpeller::CheckCurrentPage()
{
    FBE_TRACE_ZONE("Spelling.CheckPage");
	if (!m_doc2 || !m_doc3 || !m_doc4 || !m_scrollElement || !m_fbw_body)
	{
		StartupTrace::Warning(L"speller", L"SP110", L"CheckCurrentPage skipped: HTML document is not ready");
		return;
	}
	CWords words;
	MSHTML::IHTMLDocument2Ptr versionDocument(m_doc2);
	MSHTML::IMarkupContainer2Ptr versionMarkup(m_mkc);
	const long versionBefore = versionMarkup ? versionMarkup->GetVersionNumber() : -1;
	int yoAppearance = -1;
	const bool smart = !(m_smartOptions == SmartSpellcheck::Options{});
	if ((m_checkRussianYoUsage && m_isRussianDocument) || smart)
		yoAppearance = ThemeManager::IsHighContrast() ? 2 : static_cast<int>(ThemeManager::IsDark());
	if (versionBefore < 0 || versionBefore != m_checkedMarkupVersion || yoAppearance != m_checkedYoAppearance)
		m_checkedPageParagraphs.clear();
	// Render styles are scoped to the document and theme. Switching through
	// Classic must not recreate them on the next visit to an advanced mode.
	if (smart) UpdateSmartRenderAppearance(yoAppearance);
	m_checkedYoAppearance = yoAppearance;
	m_smartBudget = 12;
	std::set<long> visible;
	wchar_t testMode[2] = {};
	const bool collectDiagnostic = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_MODE", testMode, _countof(testMode)) == 1 && testMode[0] == L'1';
	std::pair< std::set<long>::iterator, bool > pr;
	int currNum, numChanges = 0;
	MSHTML::IHTMLElementPtr elem, endElem;

	const long viewportHeight = m_scrollElement->clientHeight;
	// lookup first element on page
	for (int y=10; y<viewportHeight; y+=10)
	{
		elem = GetParagraphContainer(m_doc2->elementFromPoint(63, y));
		if (elem) break;
	}
	// lookup last element on page
	for (int y=viewportHeight; y>10; y-=10)
	{
		endElem = GetParagraphContainer(m_doc2->elementFromPoint(63, y));
		if (endElem) break;
	}

	if (!elem)
		return;

	// If the visible bottom paragraph is known, visit every paragraph through it.
	// A bounded fallback is used only when hit-testing cannot determine it.
	const int fallbackParagraphLimit = 96;
	for (int checked = 0; elem && (endElem || checked < fallbackParagraphLimit); ++checked)
	{
		if (collectDiagnostic) ++m_testVisitedParagraphs;
		currNum = MSHTML::IHTMLUniqueNamePtr(elem)->uniqueNumber;
		if (smart) visible.insert(currNum);
		
		// Getting uniqueNumber from IHTMLUniqueName interface changes
		// the internal HTML document version. We need to correct this
		// issue, because document not really changed
		pr = m_uniqIDs.insert(currNum);
		if (pr.second) numChanges++;

		if (m_checkedPageParagraphs.find(currNum) == m_checkedPageParagraphs.end()) {
			if (collectDiagnostic) ++m_testRecheckedParagraphs;
			CString innerText(static_cast<LPCWSTR>(elem->innerText));
			ClearMarks(currNum);
			if (!innerText.IsEmpty()) {
				splitter->Split(&innerText, &words);
				MarkWords(elem, currNum, words, innerText);
			}
			if (versionBefore >= 0) {
				if (m_checkedPageParagraphs.size() >= 256) m_checkedPageParagraphs.clear();
				m_checkedPageParagraphs.insert(currNum);
			}
		}

		if (elem == endElem)
			break;
		elem = GetNextParagraph(elem, m_fbw_body);
	}
	
	if (smart)
	{
		for (long id : m_smartVisible)
			if (visible.find(id) == visible.end()) ClearMarks(id);
		m_smartVisible.swap(visible);
	}
	if (versionBefore >= 0 && versionMarkup == m_mkc && versionDocument == m_doc2) {
		const long versionAfter = versionMarkup->GetVersionNumber();
		if (versionAfter >= versionBefore && versionAfter - versionBefore == numChanges) {
			m_checkedMarkupVersion = versionAfter;
			if (numChanges) AdvanceVersionNumber(versionDocument, versionBefore, versionAfter);
			return;
		}
	}
	m_checkedPageParagraphs.clear();
	m_checkedMarkupVersion = -1;
}

//
// Serialize custom dictionary
//
void CSpeller::LoadCustomDict()
{
	m_CustomDictLoaded = FbeLoadCustomDictionary(m_CustomDictPath, m_CustomDictCodepage, m_CustomDict);
}

bool CSpeller::SaveCustomDict()
{
	return FbeSaveCustomDictionary(m_CustomDictPath, m_CustomDictCodepage, m_CustomDict, m_CustomDictLoaded);
}

void CSpeller::StartDocumentCheck(MSHTML::IMarkupServices2Ptr undoSrv)
{
	if (!Available() || !m_doc2 || !m_ims || !m_fbw_body || !m_doc2->selection)
		return;

	try
	{
		// save current selection
		if (!m_prevSelRange)
		{
			m_ims->CreateMarkupPointer(&m_impStart);
			m_ims->CreateMarkupPointer(&m_impEnd);

			m_prevSelRange = m_doc2->selection->createRange();
			if (!m_prevSelRange)
				return;
			m_ims->MovePointersToRange(m_prevSelRange, m_impStart, m_impEnd);
		}

		// fetch selection
		CString selType((const wchar_t*)m_doc2->selection->type);
		m_selRange = m_doc2->selection->createRange();
		if (!m_selRange)
			return;

		MSHTML::IHTMLElementPtr elem(m_selRange->parentElement());
		CString tag;
		if (elem)
			tag = (BSTR)elem->tagName;

		// if no caret (no focus) and no text selected, start from the beginning of displayed text
		if (tag.Compare(L"P") && selType.CompareNoCase(L"text"))
		{
			MSHTML::IHTMLElementPtr startElement(m_doc2->elementFromPoint(65, 15));
			if (startElement)
			{
				m_selRange->moveToElementText(startElement);
				m_selRange->collapse(VARIANT_TRUE);
			}
		}
		m_selRange->moveStart(L"word", -1);
//		m_selRange->moveEnd(L"word", 1);

		// create and show spell dialog only after we have a valid selection
		if (!m_spell_dlg)
		{
			m_spell_dlg = new CSpellDialog(this);
			m_undoSrv = undoSrv;
			if (!m_spell_dlg->ShowDialog())
			{
				delete m_spell_dlg;
				m_spell_dlg = 0;
				return;
			}
		}
		else
		{
			m_undoSrv = undoSrv;
		}

		ContinueDocumentCheck();
	}
	catch(...)
	{
		EndDocumentCheck(true);
	}
}

//
// Spellcheck whole document from beginning
// Returns true if some changes was made, or false if no changes
//
void CSpeller::ContinueDocumentCheck()
{
	if (!Available() || !m_selRange || !m_spell_dlg)
	{
		EndDocumentCheck(true);
		return;
	}

	long compareEnd;
	SPELL_RESULT result;
	CString word;
	_bstr_t b;
	bool bHyphen = false;

	// find next misspell word from the beginning or current position
	do
	{
		// shift to the next word 
		m_selRange->move(L"word", 1);
		m_selRange->moveEnd(L"word", 1);

		result = SPELL_OK;
		word.SetString (m_selRange->text);
		word.Trim();
		// special check for hyphen
		if (word.Compare(L"-")==0)
		{
			m_selRange->moveStart(L"word", -1);
			m_selRange->moveEnd(L"word", 1);
			word.SetString (m_selRange->text);
			word.Trim();
			bHyphen = true;
		}

		// if word != words delimiter
		if (word.FindOneOf(Tokens)==-1)
			result = CheckWord(word);

		// select exact word
		if ((result == SPELL_CHANGE) || (result == SPELL_CHANGEALL) ||
			(result == SPELL_MISSPELL) || (result == SPELL_YO_WARNING))
		{
			b = word.AllocSysString();
			m_selRange->findText(b, 1073741824, 2);
			m_selRange->select();
		}

		switch (result)
		{
			case SPELL_CHANGEALL:
			{
				CString replaceStr = FbeRestoreSourceApostropheStyle(word, m_ChangeWordsTo[m_ChangeWords.Find(word)]);
				BeginUndoUnit(L"replace word");
				b = replaceStr.AllocSysString();
				m_selRange->put_text(b);
				EndUndoUnit();
				break;
			}
			case SPELL_MISSPELL:
			case SPELL_YO_WARNING:
			{
				m_spell_dlg->m_sBadWord = word;
				m_spell_dlg->m_isYoWarning = result == SPELL_YO_WARNING;
				delete m_spell_dlg->m_strSuggestions;
				if(result == SPELL_YO_WARNING)
				{
					m_spell_dlg->m_strSuggestions = new CStrings();
					CString correction;
					if(CheckRussianYoUsage(word, &correction))
						m_spell_dlg->m_strSuggestions->Add(correction);
				}
				else m_spell_dlg->m_strSuggestions = GetSuggestions(word);
				m_spell_dlg->UpdateData();
				break;
			}
		}

		// check for end of selection
		if (bHyphen)
		{
			m_selRange->moveStart(L"word", 2);
			m_selRange->moveEnd(L"word", 1);
			bHyphen = false;
		}
		compareEnd = m_selRange->compareEndPoints(L"StartToEnd", m_selRange);
		if (compareEnd == 0)
		{
			m_selRange->move(L"word", 1);
			m_selRange->moveEnd(L"word", 1);
			compareEnd = m_selRange->compareEndPoints(L"StartToEnd", m_selRange);
		}

	} while (result != SPELL_MISSPELL && result != SPELL_YO_WARNING && compareEnd != 0);

	if (!compareEnd)
		EndDocumentCheck(false);
}

void CSpeller::EndDocumentCheck(bool bCancel)
{
	if (m_spell_dlg)
	{
		m_spell_dlg->DestroyWindow();
		m_spell_dlg = 0;
	}
	// display message box
	if (!bCancel)
	{
		U::MessageBox(MB_OK | MB_ICONINFORMATION, IDR_MAINFRAME, IDS_SPELL_CHECK_COMPLETED);
	}
	// restore previous selection
	if (m_prevSelRange)
	{
		m_ims->MoveRangeToPointers(m_impStart, m_impEnd, m_prevSelRange);
		m_prevSelRange->select();

		// delete objects
		m_prevSelRange = 0;
	}
	// delete spell-check selection range
	if (m_selRange) 
	{
		m_selRange = 0;
	}
}
