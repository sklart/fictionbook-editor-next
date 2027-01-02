#ifndef SPELLER_H
#define SPELLER_H

#include <map>
#include <set>
#include <string>
#include <atlutil.h>
#include "utils.h"
#include "ModelessDialog.h"
#include "Splitter.h"
#include "SpellText.h"
#include "SmartSpellcheck.h"
#include "CustomDictionaryIO.h"

struct SpellVersionAdjustment {
	IUnknown* document;
	long before;
	long after;
};

// Hunspell API function prototypes
#ifdef __cplusplus
extern "C" {
#endif
#include "hunspell.h"
#ifdef __cplusplus
}
#endif

enum SPELL_RESULT
{
	SPELL_MISSPELL = 0,
	SPELL_OK = 1,
	SPELL_IGNORE,
	SPELL_IGNOREALL,
	SPELL_CHANGE,
	SPELL_CHANGEALL,
	SPELL_ADD,
	SPELL_UNDO,
	SPELL_CANCEL,
	SPELL_YO_WARNING
};

// TODO: hardcoded set of dictionaries should be changed
enum SPELL_LANG
{
	LANG_EN = 0,
	LANG_RU,
	LANG_DE,
	LANG_FR,
	LANG_ES,
	LANG_UA,
	LANG_CZ,
	LANG_BY,
	LANG_BG,
	LANG_PL,
	LANG_IT,
	LANG_NONE
};

struct DICT
{
	Hunhandle* handle;
	SPELL_LANG lang;
	CString name;
	int codepage;
};

// currently supported dictionaries
const DICT dicts[] = { 
	{0, LANG_EN, CString("en_US"), CP_UTF8},	// UTF-8
	{0, LANG_RU, CString("ru_RU"), 20866},		// KOI8-R
	{0, LANG_DE, CString("de_DE"), 28591},		// ISO 8859-1 Latin 1
	{0, LANG_FR, CString("fr_FR"), CP_UTF8},	// UTF-8
	{0, LANG_ES, CString("es_ES"), 28591},		// ISO 8859-1 Latin 1
	{0, LANG_UA, CString("uk_UA"), CP_UTF8},	// UTF-8
	{0, LANG_CZ, CString("cs_CZ"), 28592},		// ISO 8859-1 Latin 2
	{0, LANG_BY, CString("be_BY"), 1251},		// Win-1251
	{0, LANG_BG, CString("bg_BG"), 1251},		// Win-1251
	{0, LANG_PL, CString("pl_PL"), 28592},		// ISO 8859-1 Latin 2
	{0, LANG_IT, CString("it_IT"), 28605},		// ISO 8859-15 Latin 9
	{0, LANG_NONE, CString(""), 0}				// unsupported language
};

typedef CSimpleArray<CString> CStrings;

class CSpeller;

class CSpellDialog: public CModelessDialogImpl<CSpellDialog>
{
public:
	enum { IDD = IDD_SPELL_CHECK };

	CString m_sBadWord;
	CString m_sReplacement;
	bool m_isYoWarning = false;
	CStrings* m_strSuggestions;

	CSpellDialog(CSpeller* parent): m_strSuggestions(NULL), m_Speller(parent), m_RetCode(0), m_WasSuspended(false) {}

	BEGIN_MSG_MAP(CSpellDlg)
		MESSAGE_HANDLER(WM_INITDIALOG, OnInitDialog)
		MESSAGE_HANDLER(WM_ACTIVATE, OnActivate)
		COMMAND_ID_HANDLER(IDC_SPELL_IGNORE, OnIgnore)
		COMMAND_ID_HANDLER(IDC_SPELL_IGNOREALL, OnIgnoreAll)
		COMMAND_ID_HANDLER(IDC_SPELL_CHANGE, OnChange)
		COMMAND_ID_HANDLER(IDC_SPELL_CHANGEALL, OnChangeAll)
		COMMAND_ID_HANDLER(IDC_SPELL_ADD, OnAdd)
		COMMAND_ID_HANDLER(IDC_SPELL_UNDO, OnUndo)
		COMMAND_ID_HANDLER(IDCANCEL, OnCancel)
		COMMAND_HANDLER(IDC_SPELL_REPLACEMENT, EN_CHANGE, OnEditChange)
		COMMAND_HANDLER(IDC_SPELL_SUGG_LIST, LBN_SELCHANGE, OnSelChange)
		COMMAND_HANDLER(IDC_SPELL_SUGG_LIST, LBN_DBLCLK, OnSelDblClick)
	END_MSG_MAP()

	LRESULT UpdateData();

private:
	CSpeller* m_Speller;
	int m_RetCode;

	bool m_WasSuspended;

	CEdit m_BadWord;
	CEdit m_Replacement;
	CListBox m_Suggestions;
	// buttons
	CButton m_IgnoreContinue;

	LRESULT OnInitDialog(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnActivate(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnIgnore(WORD, WORD wID, HWND, BOOL&);
	LRESULT OnIgnoreAll(WORD, WORD wID, HWND, BOOL&);
	LRESULT OnChange(WORD, WORD wID, HWND, BOOL&);
	LRESULT OnChangeAll(WORD, WORD wID, HWND, BOOL&);
	LRESULT OnAdd(WORD, WORD wID, HWND, BOOL&);
	LRESULT OnUndo(WORD, WORD wID, HWND, BOOL&);
	LRESULT OnSelChange(WORD wNotifyCode, WORD wID, HWND hWndCtl, BOOL& bHandled);
	LRESULT OnSelDblClick(WORD wNotifyCode, WORD wID, HWND hWndCtl, BOOL& bHandled);
	LRESULT OnEditChange(WORD wNotifyCode, WORD wID, HWND hWndCtl, BOOL& bHandled);
	LRESULT OnCancel(WORD, WORD wID, HWND, BOOL&);
	void FitLocalizedControls();
};

typedef std::pair<long, MSHTML::IHighlightSegmentPtr> HIGHLIGHT;
typedef std::multimap<long, MSHTML::IHighlightSegmentPtr> HIGHLIGHTS;

// tokens to tokenize string to separate words
extern const CString Tokens;
																																														   
class CSpeller																																											   
{																																														   
public:
	CSpeller(CString dictPath = L"..\\Dict");
	~CSpeller();
	void AttachDocument(MSHTML::IHTMLDocumentPtr doc);
	void DetachDocument();
	void SetFrame(HWND frame) { m_frame = frame; }
	inline bool Available() { return (m_Dictionaries[m_Lang].handle != NULL); }
	inline bool Enabled() { return m_Enabled; }
	void SetDocumentLanguage();
	void SetEnabled (bool Enabled)
	{ 
		if (m_Enabled != Enabled)
		{
			m_Enabled = Enabled;
			if (!m_Enabled)
				ClearAllMarks();
			else
				HighlightMisspells();
		}
	}
	void SetCustomDictionary(CString pathToDictionary, UINT codePage)
	{
		const bool changed = m_CustomDictPath.CompareNoCase(pathToDictionary) != 0 ||
			m_CustomDictCodepage != codePage;
		m_CustomDictPath = pathToDictionary;
		m_CustomDictCodepage = codePage;
		LoadCustomDict();
		m_checkedPageParagraphs.clear();
		m_yoUsageCache.clear();
		m_smartLetters.clear();
		m_yoCustomExceptions.clear();
		for(int index = 0; index < m_CustomDict.GetSize(); ++index)
		{
			CString canonical = FbePrepareDictionaryWord(m_CustomDict[index]);
			canonical.Replace(L"\u0301", L"");
			canonical.MakeLower();
			if(canonical.Find(L'ё') >= 0) m_yoCustomExceptions.insert(canonical.GetString());
		}
		if(changed && (m_checkRussianYoUsage || !(m_smartOptions == SmartSpellcheck::Options{})) && m_HighlightMisspells && m_ihrs)
		{
			ClearAllMarks();
			HighlightMisspells();
		}
	}
	
	void StartDocumentCheck(MSHTML::IMarkupServices2Ptr undoSrv = NULL);
	void ContinueDocumentCheck();
	void EndDocumentCheck(bool bCancel = true);

	// undo support
	void Undo()
	{
		if (m_browser)
		{
			IOleCommandTargetPtr ct(m_browser);
			if (ct)
				ct->Exec(&CGID_MSHTML, IDM_UNDO, 0, NULL, NULL);
		}
	}
	bool GetUndoState()
	{
		if (!m_browser) return false;
		IOleCommandTargetPtr ct(m_browser);
		return QueryUndoState(ct.GetInterfacePtr());
	}
	void BeginUndoUnit(const wchar_t *name)
	{
		ATLASSERT(m_undoSrv);
		m_undoSrv->BeginUndoUnit((wchar_t *)name);
	}
	void EndUndoUnit()
	{
		ATLASSERT(m_undoSrv);
		m_undoSrv->EndUndoUnit();
	}

	void CheckScroll();
	void CheckElement(MSHTML::IHTMLElementPtr elem, long uniqID);
	void ResetTestDiagnostics() { m_testCheckElementCalls = 0; m_testVisitedParagraphs = 0; m_testCheckScrollCalls = 0; m_testRecheckedParagraphs = 0; }
	struct HunspellCalls { int spell = 0, suggest = 0; };
	void StartTestHunspellCount() { m_testCountHunspell = true; m_testHunspellCalls = {}; }
	HunspellCalls EndTestHunspellCount() { m_testCountHunspell = false; return m_testHunspellCalls; }
	long GetTestCheckElementCalls() const { return m_testCheckElementCalls; }
	long GetTestVisitedParagraphs() const { return m_testVisitedParagraphs; }
	long GetTestCheckScrollCalls() const { return m_testCheckScrollCalls; }
	long GetTestRecheckedParagraphs() const { return m_testRecheckedParagraphs; }
	void ResetPageCacheForTest() { m_checkedPageParagraphs.clear(); }
	size_t GetTestHighlightCount() const { return m_ElementHighlights.size(); }
	size_t GetTestHighlightCount(long elementID) const { return m_ElementHighlights.count(elementID); }
	size_t TestHighlightedWords(long elementID, LPCWSTR expectedWord);
	void CheckCurrentPage();
	// main function
	SPELL_RESULT SpellCheck(CString word);
	SPELL_RESULT CheckWord(CString word);
	void SetCheckRussianYoUsage(bool enabled);
	void SetSmartSpellcheck(SmartSpellcheck::Options options);
	unsigned GetTestSmartRenderStyleCreations() const { return m_smartRenderStyleCreations; }
	bool CheckRussianYoUsage(CString word, CString* correction = nullptr);
	CStrings* GetSuggestions(CString word);
	void ClearMarks(int elemID);
	void ClearAllMarks();
	// SeNS
	void SetHighlightMisspells(bool Enabled)
	{
		if (Enabled != m_HighlightMisspells)
		{
			m_HighlightMisspells = Enabled;
			if (!m_HighlightMisspells) 
				ClearAllMarks();
			else
				HighlightMisspells();
		}
	}
	void HighlightMisspells();
	void AdvanceVersionNumber(IUnknown* document, long before, long after)
	{
		SpellVersionAdjustment adjustment = { document, before, after };
		::SendMessage(m_frame, WM_COMMAND, MAKEWPARAM(ID_VER_ADVANCE, 0), reinterpret_cast<LPARAM>(&adjustment));
	}

	// popup menu service
	void AppendSpellMenu (HMENU menu);
	void Replace(int nIndex);
	void Replace(CString word);
	void IgnoreAll(CString word = CString(""));
	void AddToDictionary();
	void AddToDictionary(CString word);

	void AddReplacement(CString badWord, CString goodWord)
	{
		m_ChangeWords.Add(badWord);
		m_ChangeWordsTo.Add(goodWord);
		m_checkedPageParagraphs.clear();
	}

protected:
	friend struct NewDocumentRuntimeProbe;
	friend struct SpellerUndoStateRuntimeProbe;
	static bool QueryUndoState(IOleCommandTarget* target)
	{
		if (!target) return false;
		OLECMD cmd = { IDM_UNDO, 0 };
		const HRESULT status = target->QueryStatus(&CGID_MSHTML, 1, &cmd, nullptr);
		return SUCCEEDED(status) && (cmd.cmdf & OLECMDF_ENABLED) != 0;
	}
	SHD::IWebBrowser2Ptr m_browser;
	MSHTML::IHTMLDocument2Ptr m_doc2;
	MSHTML::IHTMLDocument3Ptr m_doc3;
	MSHTML::IHTMLDocument4Ptr m_doc4;
	MSHTML::IHTMLElementPtr m_fbw_body;
	MSHTML::IHTMLElement2Ptr m_scrollElement;
	MSHTML::IHTMLRenderStylePtr m_irs;
	MSHTML::IHTMLRenderStylePtr m_irsYo;
	enum SmartRenderStyle { SmartLetters, SmartBoth, MixedLetters, MixedBoth, MixedWord, SmartRenderStyles };
	MSHTML::IHTMLRenderStylePtr m_smartStyles[SmartRenderStyles];
	int m_smartStyleAppearance = -1;
	unsigned m_smartRenderStyleCreations = 0;
	void UpdateSmartRenderAppearance(int appearance);
	SmartSpellcheck::Options m_smartOptions;
	std::map<CString, uint32_t> m_smartLetters;
	std::set<long> m_smartVisible;
	int m_smartBudget = 0;
	uint32_t AnalyzeMisspelling(const CString& word);
	MSHTML::IHTMLRenderStylePtr GetSmartRenderStyle(SmartRenderStyle style);
	bool AddMark(long id, MSHTML::IMarkupPointer* start, MSHTML::IMarkupPointer* end,
		MSHTML::IHTMLRenderStyle* style);
	bool AddLetterMarks(long id, MSHTML::IMarkupPointer* start, MSHTML::IMarkupPointer* end,
		const CString& word, uint32_t letters, bool mixed);
	MSHTML::IMarkupContainer2Ptr m_mkc;
	MSHTML::IMarkupServicesPtr m_ims;
	MSHTML::IDisplayServicesPtr m_ids;
	MSHTML::IHighlightRenderingServicesPtr m_ihrs;

	// for document checking
	MSHTML::IHTMLTxtRangePtr m_prevSelRange;
	MSHTML::IHTMLTxtRangePtr m_selRange;
	MSHTML::IMarkupPointerPtr m_impStart;
	MSHTML::IMarkupPointerPtr m_impEnd;
	MSHTML::IMarkupServices2Ptr m_undoSrv;

	CSpellDialog* m_spell_dlg;

	bool m_Enabled;
	bool m_HighlightMisspells;
	bool m_checkRussianYoUsage = false;
	bool m_isRussianDocument = false;
	std::map<std::wstring, bool> m_yoUsageCache;
	std::set<std::wstring> m_yoCustomExceptions;
	std::map<CString, SPELL_RESULT> m_dictionaryWordResults;
	std::set<long> m_checkedPageParagraphs;
	long m_checkedMarkupVersion = -1;
	int m_checkedYoAppearance = -1;
	long m_testCheckElementCalls;
	long m_testVisitedParagraphs;
	long m_testCheckScrollCalls;
	long m_testRecheckedParagraphs = 0;
	bool m_testCountHunspell = false;
	HunspellCalls m_testHunspellCalls;
	int m_prevY, m_codePage;
	HWND m_frame;
	SPELL_LANG m_Lang;
	CSimpleArray<DICT> m_Dictionaries;
	CStrings m_IgnoreWords;
	CStrings m_ChangeWords;
	CStrings m_ChangeWordsTo;
	CStrings m_CustomDict;
	CStrings* m_menuSuggestions;
	std::set<long> m_uniqIDs;
	HIGHLIGHTS m_ElementHighlights;

	CString m_DictPath;
	CString m_CurrentSpellWord;
	CString m_CustomDictPath;
	DWORD	m_CustomDictCodepage;
	bool m_CustomDictLoaded = false;
	Hunhandle* LoadDictionary(CString dictPath, CString dictName);
	UINT DetectDictionaryCodePage(Hunhandle* dict, UINT fallbackCodePage);
	Hunhandle* GetDictionary(CString word);
	void LoadCustomDict();
	bool SaveCustomDict();
	MSHTML::IHTMLTxtRangePtr GetSelWordRange();
	CString GetSelWord();
	bool IsMixedSelection(const CString& word);

	CSplitter* splitter;
	void MarkWords(MSHTML::IHTMLElementPtr elem, long uniqID, CWords& words, const CString& text);
};

#endif
