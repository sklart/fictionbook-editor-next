// FBEView.h : interface of the CFBEView class
//
/////////////////////////////////////////////////////////////////////////////

#include <atlcrack.h>
#include <memory>
#if !defined(AFX_FBEVIEW_H__E0C71279_419D_4273_93E3_57F6A57C7CFE__INCLUDED_)
#define AFX_FBEVIEW_H__E0C71279_419D_4273_93E3_57F6A57C7CFE__INCLUDED_

#if _MSC_VER >= 1000
#pragma once
#pragma warning(disable : 4996)
#endif // _MSC_VER >= 1000

#include "resource.h"
#include "RuntimeLocalization.h"
#include "Settings.h"
#include "UiMetrics.h"
#include "..\\common\\ModernFileDialog.h"
#include "StartupTrace.h"
#include "BinaryFileSave.h"
#include "BinarySaveNotification.h"
#include "search\\DesignSearchController.h"
#include "search/XmlSearch.h"
#include "navigation\\LinkNavigationState.h"
#include "structure\\BodyStructuralEditor.h"

namespace FB { class Doc; }
struct PendingHtmlPaste;
struct DeferredHtmlPaste;

extern CSettings _Settings;


class CTableDlg : public CDialogImpl<CTableDlg>,
	public CWinDataExchange<CTableDlg> {
    void FitLocalizedLayout()
    {
        const UINT dpi = UiMetrics::DpiForWindow(m_hWnd);
        const int gap = UiMetrics::ScaleForDpi(6, dpi);
        const int padding = UiMetrics::ScaleForDpi(12, dpi);
        auto bounds = [this](int id) {
            CRect rect;
            ::GetWindowRect(GetDlgItem(id), &rect);
            ::MapWindowPoints(NULL, m_hWnd, reinterpret_cast<POINT*>(&rect), 2);
            return rect;
        };
        auto place = [this](int id, const CRect& rect) {
            ::SetWindowPos(GetDlgItem(id), NULL, rect.left, rect.top, rect.Width(), rect.Height(),
                SWP_NOZORDER | SWP_NOACTIVATE);
        };
        auto textHeight = [this](int id, int width) {
            HWND control = GetDlgItem(id);
            const int length = ::GetWindowTextLengthW(control);
            CString caption;
            ::GetWindowTextW(control, caption.GetBuffer(length + 1), length + 1);
            caption.ReleaseBuffer();
            HDC dc = ::GetDC(control);
            if(!dc) return 0;
            HFONT font = reinterpret_cast<HFONT>(::SendMessage(control, WM_GETFONT, 0, 0));
            HGDIOBJ previous = font ? ::SelectObject(dc, font) : NULL;
            RECT text = { 0, 0, max(1, width), 0 };
            ::DrawTextW(dc, caption, caption.GetLength(), &text, DT_CALCRECT | DT_WORDBREAK);
            TEXTMETRIC metrics = {};
            ::GetTextMetricsW(dc, &metrics);
            int height = static_cast<int>(text.bottom - text.top);
            // BS_MULTILINE reserves additional horizontal space for the check
            // glyph; its rendered text can wrap after DrawText's estimate.
            if(id == IDC_CHECK_TABLE_TITLE) height = max(height, 2 * metrics.tmHeight);
            if(previous) ::SelectObject(dc, previous);
            ::ReleaseDC(control, dc);
            return height;
        };
        auto textWidth = [this](int id) {
            HWND control = GetDlgItem(id);
            const int length = ::GetWindowTextLengthW(control);
            CString caption;
            ::GetWindowTextW(control, caption.GetBuffer(length + 1), length + 1);
            caption.ReleaseBuffer();
            HDC dc = ::GetDC(control);
            if(!dc) return 0;
            HFONT font = reinterpret_cast<HFONT>(::SendMessage(control, WM_GETFONT, 0, 0));
            HGDIOBJ previous = font ? ::SelectObject(dc, font) : NULL;
            SIZE text = {};
            ::GetTextExtentPoint32W(dc, caption, caption.GetLength(), &text);
            if(previous) ::SelectObject(dc, previous);
            ::ReleaseDC(control, dc);
            return static_cast<int>(text.cx);
        };

        CRect header = bounds(IDC_CHECK_TABLE_TITLE);
        const int glyphWidth = UiMetrics::ScaleForDpi(40, dpi);
        header.bottom = header.top + max(header.Height(),
            textHeight(IDC_CHECK_TABLE_TITLE, header.Width() - glyphWidth) + padding);
        place(IDC_CHECK_TABLE_TITLE, header);

        CRect rows = bounds(IDC_TABLE_ROWS_LABEL);
        rows.top = max(rows.top, header.bottom + gap);
        rows.bottom = rows.top + max(rows.Height(), textHeight(IDC_TABLE_ROWS_LABEL, rows.Width()) + padding);
        place(IDC_TABLE_ROWS_LABEL, rows);
        CRect rowEdit = bounds(IDC_EDIT_TABLE_ROWS), rowSpin = bounds(IDC_SPIN_TABLE_ROWS);
        rowEdit.OffsetRect(0, rows.top + (rows.Height() - rowEdit.Height()) / 2 - rowEdit.top);
        rowSpin.OffsetRect(0, rowEdit.top - rowSpin.top);
        place(IDC_EDIT_TABLE_ROWS, rowEdit);
        place(IDC_SPIN_TABLE_ROWS, rowSpin);

        CRect columns = bounds(IDC_TABLE_COLUMNS_LABEL);
        columns.top = max(columns.top, rows.bottom + gap);
        columns.bottom = columns.top + max(columns.Height(), textHeight(IDC_TABLE_COLUMNS_LABEL, columns.Width()) + padding);
        place(IDC_TABLE_COLUMNS_LABEL, columns);
        CRect columnEdit = bounds(IDC_EDIT_TABLE_COLUMNS), columnSpin = bounds(IDC_SPIN_TABLE_COLUMNS);
        columnEdit.OffsetRect(0, columns.top + (columns.Height() - columnEdit.Height()) / 2 - columnEdit.top);
        columnSpin.OffsetRect(0, columnEdit.top - columnSpin.top);
        place(IDC_EDIT_TABLE_COLUMNS, columnEdit);
        place(IDC_SPIN_TABLE_COLUMNS, columnSpin);

        RECT client = {}, window = {};
        ::GetClientRect(m_hWnd, &client);
        ::GetWindowRect(m_hWnd, &window);
        CRect ok = bounds(IDOK), cancel = bounds(IDCANCEL);
        const int buttonRightMargin = client.right - max(ok.right, cancel.right);
        const int buttonPadding = UiMetrics::ScaleForDpi(8, dpi);
        const int buttonWidth = max(max(max(ok.Width(), cancel.Width()),
            UiMetrics::ScaleForDpi(80, dpi)),
            max(textWidth(IDOK), textWidth(IDCANCEL)) + 2 * buttonPadding);
        ok.right = ok.left + buttonWidth;
        cancel.right = cancel.left + buttonWidth;
        place(IDOK, ok);
        place(IDCANCEL, cancel);
        const int requiredWidth = max(client.right, ok.right + buttonRightMargin);
        const int requiredHeight = columns.bottom + gap;
        if(requiredWidth > client.right || requiredHeight > client.bottom)
            ::SetWindowPos(m_hWnd, NULL, 0, 0,
                window.right - window.left + requiredWidth - client.right,
                window.bottom - window.top + max(0, requiredHeight - client.bottom),
                SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
public:
	enum { IDD = IDD_TABLE };

	CButton	m_chekTitle;
	CEdit m_eRows;
	CUpDownCtrl m_udRows;
	CEdit m_eColumns;
	CUpDownCtrl m_udColumns;

	int m_nRows;
	int m_nColumns;
	bool m_bTitle;

	BEGIN_MSG_MAP(CTableDlg)
		MESSAGE_HANDLER(WM_INITDIALOG, OnInitDialog)
		COMMAND_ID_HANDLER(IDOK, OnOK)
		COMMAND_ID_HANDLER(IDCANCEL, OnCloseCmd)
		REFLECT_NOTIFICATIONS() // Forward reflected control notifications.
	END_MSG_MAP()

	// DDX map follows.
	BEGIN_DDX_MAP(CTableDlg)
		DDX_INT(IDC_EDIT_TABLE_ROWS, m_nRows)
		DDX_INT(IDC_EDIT_TABLE_COLUMNS, m_nColumns)
	END_DDX_MAP()

	LRESULT OnInitDialog(UINT, WPARAM, LPARAM, BOOL&) {
		FbeApplyRuntimeDialogLocalization(m_hWnd, IDD_TABLE);
		::SetDlgItemText(m_hWnd, IDCANCEL,
			FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_table.cancel", L"Cancel"));
		FitLocalizedLayout();
		m_nRows = 1;
		m_nColumns = 2;
		m_bTitle = true;

		m_chekTitle	= GetDlgItem(IDC_CHECK_TABLE_TITLE);
		m_eRows		= GetDlgItem(IDC_EDIT_TABLE_ROWS);
		m_udRows	= GetDlgItem(IDC_SPIN_TABLE_ROWS);
		m_eColumns = GetDlgItem(IDC_EDIT_TABLE_COLUMNS);
		m_udColumns = GetDlgItem(IDC_SPIN_TABLE_COLUMNS);

		m_chekTitle.SetCheck(1);
		m_eRows.SetWindowText(_T("1"));
		m_eRows.SetSelAll(TRUE);
		m_eRows.SetFocus();

		m_udRows.SetRange(1, 1000);
		m_udRows.SetPos(1);
		m_eColumns.SetWindowText(_T("2"));
		m_udColumns.SetRange(1, 1000);
		m_udColumns.SetPos(2);

		return 0;
	}
	LRESULT OnOK(WORD, WORD wID, HWND, BOOL&) {
		if (!DoDataExchange(TRUE)) return 0;
		if (m_nRows < 1 || m_nColumns < 1) return 0;
		m_bTitle = false;
		if(m_chekTitle.GetCheck() == BST_CHECKED) {
			m_bTitle = true;
		}
		
		EndDialog(wID);
		return IDOK;
	}

	LRESULT OnCloseCmd(WORD, WORD wID, HWND, BOOL&) {
		EndDialog(wID);
		return IDCANCEL;
	}

};

static void CenterChildWindow(CWindow parent, CWindow child)
{
	RECT rcParent, rcChild;
	parent.GetWindowRect(&rcParent);
	child.GetWindowRect(&rcChild);
	int parentW = rcParent.right - rcParent.left;;
	int parentH = rcParent.bottom - rcParent.top;
	int childW = rcChild.right - rcChild.left;
	int childH = rcChild.bottom - rcChild.top;
	child.MoveWindow(rcParent.left + parentW/2 - childW/2, rcParent.top + parentH/2 - childH/2, childW, childH);
}

class CAddImageDlg : public CDialogImpl<CAddImageDlg>
{
    void FitLocalizedLayout()
    {
        const UINT dpi = UiMetrics::DpiForWindow(m_hWnd);
        const int gap = UiMetrics::ScaleForDpi(8, dpi);
        const int padding = UiMetrics::ScaleForDpi(8, dpi);
        RECT client = {};
        ::GetClientRect(m_hWnd, &client);
        auto bounds = [this](int id) {
            CRect rect;
            ::GetWindowRect(GetDlgItem(id), &rect);
            ::MapWindowPoints(NULL, m_hWnd, reinterpret_cast<POINT*>(&rect), 2);
            return rect;
        };
        auto place = [this](int id, const CRect& rect) {
            ::SetWindowPos(GetDlgItem(id), NULL, rect.left, rect.top, rect.Width(), rect.Height(),
                SWP_NOZORDER | SWP_NOACTIVATE);
        };
        auto measure = [this](int id, int width, bool wrap) {
            HWND control = GetDlgItem(id);
            const int length = ::GetWindowTextLengthW(control);
            CString caption;
            ::GetWindowTextW(control, caption.GetBuffer(length + 1), length + 1);
            caption.ReleaseBuffer();
            HDC dc = ::GetDC(control);
            if(!dc) return CSize(0, 0);
            HFONT font = reinterpret_cast<HFONT>(::SendMessage(control, WM_GETFONT, 0, 0));
            HGDIOBJ previous = font ? ::SelectObject(dc, font) : NULL;
            RECT text = { 0, 0, max(1, width), 0 };
            ::DrawTextW(dc, caption, caption.GetLength(), &text,
                DT_CALCRECT | (wrap ? DT_WORDBREAK : DT_SINGLELINE));
            if(previous) ::SelectObject(dc, previous);
            ::ReleaseDC(control, dc);
            return CSize(text.right - text.left, text.bottom - text.top);
        };
        CRect prompt = bounds(IDS_ADD_CLEARIMG_TEXT);
        prompt.right = client.right - gap;
        prompt.bottom = prompt.top + max(prompt.Height(), measure(IDS_ADD_CLEARIMG_TEXT, prompt.Width(), true).cy + padding);
        place(IDS_ADD_CLEARIMG_TEXT, prompt);

        CRect yes = bounds(IDYES), no = bounds(IDCANCEL), askAgain = bounds(IDC_ADDIMAGE_ASKAGAIN);
        no.right = client.right - gap;
        no.left = no.right - max(no.Width(), measure(IDCANCEL, 10000, false).cx + 2 * padding);
        yes.right = no.left - gap;
        yes.left = yes.right - max(yes.Width(), measure(IDYES, 10000, false).cx + 2 * padding);
        const int buttonTextHeight = max(measure(IDYES, 10000, false).cy,
            measure(IDCANCEL, 10000, false).cy);
        yes.bottom = yes.top + max(UiMetrics::ScaleForDpi(24, dpi),
            max(yes.Height(), buttonTextHeight + padding));
        yes.OffsetRect(0, max(0, prompt.bottom + gap - yes.top));
        no.top = yes.top;
        no.bottom = no.top + yes.Height();
        place(IDYES, yes);
        place(IDCANCEL, no);

        askAgain.top = max(askAgain.top, yes.bottom + gap);
        askAgain.right = client.right - gap;
        const int checkWidth = askAgain.Width() - UiMetrics::ScaleForDpi(24, dpi);
        askAgain.bottom = askAgain.top + max(askAgain.Height(),
            measure(IDC_ADDIMAGE_ASKAGAIN, checkWidth, true).cy + padding);
        place(IDC_ADDIMAGE_ASKAGAIN, askAgain);

        RECT window = {};
        ::GetWindowRect(m_hWnd, &window);
        const int requiredClientHeight = askAgain.bottom + gap;
        if(requiredClientHeight > client.bottom)
            ::SetWindowPos(m_hWnd, NULL, 0, 0, window.right - window.left,
                window.bottom - window.top + requiredClientHeight - client.bottom,
                SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
public:
	enum { IDD = IDD_ADDIMAGE };
	BEGIN_MSG_MAP(CAddImageDlg)
		MESSAGE_HANDLER(WM_INITDIALOG, OnInitDialog)
		COMMAND_ID_HANDLER(IDYES, OnBtnClicked)
		COMMAND_ID_HANDLER(IDCANCEL, OnBtnClicked)
	END_MSG_MAP()

	LRESULT OnInitDialog(UINT, WPARAM, LPARAM, BOOL&)
	{
		// This is an editor dialog, not a system MessageBox.  Its IDCANCEL
		// control is semantically the "No" choice, so the global CBT hook must
		// not replace its localized caption with the generic Cancel string on
		// activation.
		::SetProp(m_hWnd, L"FBE_SKIP_SYSTEM_DIALOG_LOCALIZATION", reinterpret_cast<HANDLE>(1));
		FbeApplyRuntimeDialogLocalization(m_hWnd, IDD_ADDIMAGE);
		::SetWindowText(m_hWnd, FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_addimage.caption", L"Image insertion"));
		::SetDlgItemText(m_hWnd, IDYES, FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_addimage.yes", L"Insert"));
		::SetDlgItemText(m_hWnd, IDCANCEL, FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_addimage.no", L"No"));
		FitLocalizedLayout();
		::CenterChildWindow(GetParent(), m_hWnd);
		CButton btn(GetDlgItem(IDC_ADDIMAGE_ASKAGAIN));
		btn.SetCheck(!_Settings.GetInsImageAsking());
		return 0;
	}

	LRESULT OnBtnClicked(WORD, WORD wID, HWND, BOOL&)
	{
		_Settings.SetIsInsClearImage(wID == IDYES ? true : false);
		_Settings.SetInsImageAsking(!IsDlgButtonChecked(IDC_ADDIMAGE_ASKAGAIN));
		return EndDialog(wID);
	}
};

template<class T, int chgID>
class ATL_NO_VTABLE CHTMLChangeSink: public MSHTML::IHTMLChangeSink
{
protected:
public:
	// IUnknown
	STDMETHOD(QueryInterface)(REFIID iid,void **ppvObject)
	{
		if(iid == IID_IUnknown || iid == IID_IHTMLChangeSink)
		{
			*ppvObject = this;
			return S_OK;
		}

		return E_NOINTERFACE;
	}
	STDMETHOD_(ULONG, AddRef)() { return 1; }
	STDMETHOD_(ULONG, Release)() { return 1; }

	// IHTMLChangeSink
	STDMETHOD(raw_Notify)()
	{
		T* pT = static_cast<T*>(this);
		pT->EditorChanged(chgID);
		return S_OK;
	}
};

typedef CWinTraits<WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0>
		  CFBEViewWinTraits;

enum { FWD_SINK, BACK_SINK, RANGE_SINK, SEARCH_RANGE_SINK };

class CFindDlgBase;
class FRBase;
namespace AU {
enum : UINT {
	WM_SHOW_FIND_RESULTS_PANE = WM_APP + 42,
	WM_HIDE_FIND_RESULTS_PANE = WM_APP + 43,
	WM_REFRESH_FIND_RESULTS_PANE = WM_APP + 44,
	WM_DETACH_FIND_RESULTS_PANE = WM_APP + 45,
	WM_FINALIZE_REPLACE_ALL_COMPLETION = WM_APP + 46,
	WM_FINALIZE_DROP = WM_APP + 47,
	WM_FINALIZE_HTML_PASTE = WM_APP + 48,
	WM_DESCRIPTION_FOCUS_CHANGED = WM_APP + 49,
	WM_REFRESH_NBSP_MARKERS = WM_APP + 50,
	WM_SEARCH_DIALOG_CLOSED = WM_APP + 51
};
}
class CSearchHighlightOverlay;

// mshtml.tlb imports HTMLElementEvents2 without a named DIID constant.
// Give the ATL event sink a stable IID with external linkage.
extern const IID DIID_FBEHTMLElementEvents2;
extern const IID DIID_FBEHTMLWindowEvents2;

class CFBEView : public CWindowImpl<CFBEView, CAxWindow, CFBEViewWinTraits>, public CIdleHandler,
		 public IDispEventSimpleImpl<0, CFBEView, &DIID_DWebBrowserEvents2>,
		 public IDispEventSimpleImpl<0, CFBEView, &DIID_HTMLDocumentEvents2>,
		 public IDispEventSimpleImpl<1, CFBEView, &DIID_FBEHTMLElementEvents2>,
		 public IDispEventSimpleImpl<2, CFBEView, &DIID_FBEHTMLWindowEvents2>,
		 public IDispEventSimpleImpl<0, CFBEView, &DIID_HTMLTextContainerEvents2>,
		 public CHTMLChangeSink<CFBEView,RANGE_SINK>,
		 public CHTMLChangeSink<CFBEView,SEARCH_RANGE_SINK>
{
protected:
  typedef IDispEventSimpleImpl<0, CFBEView, &DIID_DWebBrowserEvents2> BrowserEvents;
  typedef IDispEventSimpleImpl<0, CFBEView, &DIID_HTMLDocumentEvents2> DocumentEvents;
	  typedef IDispEventSimpleImpl<1, CFBEView, &DIID_FBEHTMLElementEvents2> ScrollEvents;
	  typedef IDispEventSimpleImpl<2, CFBEView, &DIID_FBEHTMLWindowEvents2> WindowScrollEvents;
  typedef IDispEventSimpleImpl<0, CFBEView, &DIID_HTMLTextContainerEvents2> TextEvents;
  typedef CHTMLChangeSink<CFBEView,FWD_SINK>	  ForwardSink;
  typedef CHTMLChangeSink<CFBEView,BACK_SINK>	  BackwardSink;
  typedef CHTMLChangeSink<CFBEView,RANGE_SINK>	  RangeSink;
  typedef CHTMLChangeSink<CFBEView,SEARCH_RANGE_SINK> SearchRangeSink;

  HWND			    m_frame;
  CComPtr<IDocHostUIHandlerDispatch> m_browserDropHandler;
  const CString		   *m_document_filename;
  const bool			   *m_document_namevalid;
	FB::Doc* m_ownerDocument = NULL;

public:
  CString m_file_name, m_file_path;
  // changed by SeNS
  DWORD			    m_dirtyRangeCookie;
  DWORD                     m_searchDirtyRangeCookie = 0;
  MSHTML::IMarkupServices2Ptr  m_mk_srv;

protected:
  SHD::IWebBrowser2Ptr	    m_browser;
  MSHTML::IHTMLDocument2Ptr m_hdoc;
  MSHTML::IHTMLDocument2Ptr m_external_binding_document;
	MSHTML::IHTMLElementPtr m_scroll_event_element;
	MSHTML::IHTMLWindow2Ptr m_scroll_event_window;
  MSHTML::IMarkupContainer2Ptr m_mkc;

  int			    m_ignore_changes;
  int			    m_enable_paste;
  HRESULT m_htmlPasteCallbackFailure=S_OK;
  std::shared_ptr<PendingHtmlPaste> m_pendingHtmlPaste;
  std::shared_ptr<DeferredHtmlPaste> m_activeHtmlPaste;
  UINT_PTR m_htmlPasteGeneration = 0;
  struct ClipboardPasteProbe {
    bool reached = false;
    bool html = false;
    bool readable = false;
    bool internal = false;
    bool sameDocument = false;
    bool prepared = false;
    bool range = false;
  };
  ClipboardPasteProbe* m_clipboardPasteProbe = nullptr;
  int m_htmlPasteCallbackDepth = 0;
  int m_htmlPasteDrainDepth = 0;
  CMessageLoop* m_pasteIdleLoop = nullptr;
	MSHTML::IHTMLDOMNodePtr m_pending_drop_normalization_scope;
	CString m_drop_source_html, m_drop_target_html;
	bool m_internal_drag = false, m_drop_received = false, m_drag_mouse_armed = false;
	MSHTML::IHTMLDOMNodePtr m_drag_source_scope;
	long m_drop_version = -1;
	UINT_PTR m_drop_generation = 0;
	bool m_drop_undo_open = false;
	CComPtr<IOleUndoManager> m_drop_undo_manager;
	CComPtr<IOleParentUndoUnit> m_drop_undo_parent;

  bool			    m_normalize:1;
  bool			    m_complete:1;
  bool			    m_initialized:1;

  MSHTML::IHTMLElementPtr   m_cur_sel;
  MSHTML::IHTMLElementPtr   m_context_table_cell;
  MSHTML::IHTMLElementPtr   m_table_selection_anchor;
  std::vector<MSHTML::IHTMLElementPtr> m_table_selection_cells;
  bool                      m_table_selection_dragging;
  bool                      m_table_logical_selection = false;
  long                      m_table_selection_version = -1;
  long                      m_table_arrow_row = -1;
  long                      m_table_arrow_column = -1;
  MSHTML::IHTMLInputTextElementPtr m_cur_input;
  MSHTML::IHTMLTextAreaElementPtr m_cur_textarea;
  _bstr_t		    m_cur_val;
  bool			    m_form_changed;
  bool			    m_form_cp;

  CString		    m_nav_url;
  CString           m_last_browser_event;
  ULONGLONG         m_navigation_started;
  bool              m_navigation_failed;
	long              m_navigation_status;
	FBELinkNavigation::LinkNavigationState m_link_navigation_state;

  static _ATL_FUNC_INFO DocumentCompleteInfo;
  static _ATL_FUNC_INFO BeforeNavigateInfo;
  static _ATL_FUNC_INFO NavigateErrorInfo;
  static _ATL_FUNC_INFO	EventInfo;
  static _ATL_FUNC_INFO	VoidEventInfo;
  static _ATL_FUNC_INFO VoidInfo;

	enum
	{
		FRF_REVERSE	= 1,
		FRF_WHOLE	= 2,
		FRF_CASE	= 4,
		FRF_REGEX	= 8,
		FRF_UNICODE_PROPERTIES = 16,
		FRF_DISTINGUISH_SPACES = 32
	};

	struct FindReplaceOptions
	{
		CString		pattern;
		CString		replacement;
		AU::ReMatch	match;
		int			flags; // IHTMLTxtRange::findText() flags
		int			replNum;
		bool		hasMatch;
		bool		fRegexp;
		bool		unicodeProperties;
		AU::Search::SearchScope scope;

		FindReplaceOptions() : match(NULL), flags(0), replNum(0), hasMatch(false), fRegexp(false), unicodeProperties(false), scope(AU::Search::SearchScope::WholeDocument) { }
		~FindReplaceOptions() { ClearMatch(); }

		void ClearMatch()
		{
			delete match;
			match = NULL;
			hasMatch = false;
		}
	};

	FindReplaceOptions m_fo;
	AU::Search::XmlSearch m_xml_search;
	HWND m_xml_search_source = nullptr;
	AU::Search::XmlSearchQuery m_xml_results_query;
	AU::Search::XmlSearchQuery m_xml_last_query;
	AU::Search::SearchRange m_xml_last_hit;
	LRESULT m_xml_dialog_anchor = -1;
	LRESULT m_xml_dialog_caret = -1;
	bool m_xml_has_last_hit = false;
	std::vector<AU::Search::SearchRange> m_xml_results;
	std::size_t m_xml_result_count = 0;
	std::uint64_t m_xml_result_revision = 0;
	bool m_xml_results_valid = false;
	AU::Search::XmlSearchMode m_xml_mode = AU::Search::XmlSearchMode::Text;
	bool m_xml_multiline = true;
	bool m_xml_dotall = false;
	bool m_xml_ucp = true;
	AU::Search::XmlSearchQuery SourceSearchQuery() const;
	bool FindSourceNext(HWND source, bool forwardOnly, bool showError,
		const AU::Search::SearchRange* guard, bool fromStart = false);
	bool ReplaceSource(HWND source, bool all, std::size_t& count, AU::Search::SearchRange& changed);
	void SelectSourceHit(HWND source, const AU::Search::XmlSearchQuery& query, const AU::Search::SearchRange& range);
	CString m_last_search_error;
	bool m_last_search_error_is_regexp;
	CString m_last_reported_source_error;
	MSHTML::IHTMLTxtRangePtr m_is_start;
	// Native Design search snapshots use transient offsets. A Selection scope
	// also retains this live MSHTML range so it can be remapped after a replace.
	MSHTML::IHTMLTxtRangePtr m_selection_search_scope;
	DesignSearchController m_design_search;
	// A completed Replace All invalidates snapshot offsets. Keep a short
	// presentation-only result so an open Results pane does not call that
	// successful operation "stale".
	CString m_find_results_completion_status;
	CString m_search_navigation_notice;
	CSearchHighlightOverlay* m_search_highlight_overlay;
	CSearchHighlightOverlay* m_nbsp_overlay = nullptr;
	CSearchHighlightOverlay* m_shy_overlay = nullptr;
	SearchDocumentAdapter::SoftHyphenRectCache m_shyRectCache;
	long m_shyCacheWidth = 0, m_shyCacheHeight = 0;
	bool m_destroying_overlays = false;
	bool m_nbspRefreshPending = false;
	bool m_search_highlights_active = false;
	bool m_search_overlay_app_active = true;
	HWND m_source_search_window = nullptr;
	int m_source_search_position = -1;
	CString m_source_search_pattern;
	int m_source_search_flags = 0;

	struct pElAdjacent
	{
		MSHTML::IHTMLElementPtr elem;
		_bstr_t innerText;

		pElAdjacent(MSHTML::IHTMLElementPtr pElem) : elem(pElem), innerText(pElem->innerText)
		{
		}
	};

	friend class CFindDlgBase;
	friend class CMainFrame;
	friend class FRBase;
	friend class CViewFindDlg;
	friend class CReplaceDlgBase;
	friend class CViewReplaceDlg;
	friend class CSciFindDlg;
	friend class CSciReplaceDlg;
	friend class FRBase;

	int TextOffset(MSHTML::IHTMLTxtRange *rng, AU::ReMatch rm, CString txt = L"", CString htmlTxt = L"");

	void SelMatch(MSHTML::IHTMLTxtRange* tr, AU::ReMatch rm);
	void PositionFoundRange(MSHTML::IHTMLTxtRange* range, bool positional = false);
	void FindAgain(bool previous);
	bool DoSearchNative(bool fMore, AU::Search::SearchMode mode, bool fromScopeStart = false,
		const MSHTML::IHTMLTxtRangePtr& positionReplacement = {}, bool previous = false);
	AU::Search::SearchQuery DesignSearchQuery(AU::Search::SearchMode mode) const;
	bool CanReuseDocumentSearch(const AU::Search::SearchQuery& query, std::uint64_t generation) const;
	bool RebuildDocumentSearch(const AU::Search::SearchQuery& query, MSHTML::IHTMLTxtRangePtr selection, std::wstring* errorText = NULL, bool* expressionError = NULL);
	void EnsureDesignSearchSnapshot(std::uint64_t generation);
	void AdvanceSearchDocumentGeneration(bool refreshFindResultsPane = true, bool waitForDirtyRange = false);
	std::uint64_t SearchDocumentGeneration() const { return m_design_search.Generation(); }
	long m_searchSnapshotMarkupVersion = -1;
	bool HasSavedSearchScope() const { return m_design_search.HasValidScope(m_fo.scope); }
	void RefreshSearchHighlights();
	void QueueNbspMarkerRefresh();
	void InvalidateSoftHyphenGeometry() { m_shyRectCache.Clear(); }
	LRESULT OnRefreshNbspMarkers(UINT, WPARAM, LPARAM, BOOL&);
	std::size_t VisibleNbspMarkerCountForTest() const;
	std::size_t VisibleSoftHyphenMarkerCountForTest() const;
	bool CaptureSoftHyphenViewForTest(LPCWSTR file) const;
	std::vector<RECT> VisibleNbspMarkerRectsForTest() const;
	void ClearSearchHighlights();
	void RefreshSourceSearchPoint();
	void NotifySearchContinuation(bool onlyMatch, bool previous);
	void UpdateSearchHighlightsForScroll();
	bool TryGetViewportSearchRange(std::size_t* start, std::size_t* end);
	bool HasTextSelection();
	void ResetSearchScope();
	MSHTML::IHTMLElementPtr SelectionContainerImp();

public:
	CFindDlgBase*			m_find_dlg;
	CReplaceDlgBase*		m_replace_dlg;

	SHD::IWebBrowser2Ptr	Browser()
	{
		return m_browser;
	}

	MSHTML::IHTMLDocument2Ptr Document()
	{
		return m_hdoc;
	}
	MSHTML::IMarkupServices2Ptr MarkupServices() { return m_mk_srv; }

  bool			    HasDoc() { return m_hdoc; }
  IDispatchPtr	    Script(){ return MSHTML::IHTMLDocumentPtr(m_hdoc)->Script; }
  CString		    NavURL() { return m_nav_url; }
  CString           LastBrowserEvent() { return m_last_browser_event; }
  void              BeginNavigationTrace() { m_navigation_started = ::GetTickCount64(); m_last_browser_event = L"Navigate"; m_navigation_failed = false; m_navigation_status = 0; }
  bool              NavigationFailed() const { return m_navigation_failed; }
  long              NavigationStatus() const { return m_navigation_status; }

  bool			    Loaded() { bool cmp=m_complete; m_complete=false; return cmp; }
  bool			    Init(bool normalizeDom = true, bool sourceTransition = false);

	long			    GetVersionNumber() { return m_mkc ? m_mkc->GetVersionNumber() : -1; }
	const CString& LastSearchError() const { return m_last_search_error; }
	bool LastSearchErrorIsRegexp() const { return m_last_search_error_is_regexp; }

  void			    BeginUndoUnit(const wchar_t *name) 
  { 
	  m_mk_srv->BeginUndoUnit((wchar_t *)name); 
  }
  void			    EndUndoUnit() 
  { 
	  m_mk_srv->EndUndoUnit();
  }

  DECLARE_WND_SUPERCLASS(NULL, CAxWindow::GetWndClassName())

  CFBEView(HWND frame, bool fNorm) : m_frame(frame), m_document_filename(NULL), m_document_namevalid(NULL), m_dirtyRangeCookie(0), m_ignore_changes(0), m_enable_paste(0),
	 m_normalize(fNorm), m_complete(false), m_initialized(false), m_startMatch(0), m_endMatch(0),
	 m_form_changed(false), m_form_cp(false), m_table_selection_dragging(false), m_last_browser_event(L"none"), m_navigation_started(0), m_navigation_failed(false), m_navigation_status(0), m_find_dlg(0), m_replace_dlg(0), m_last_search_error_is_regexp(false), m_search_highlight_overlay(NULL), m_file_path(), m_file_name() { }
  ~CFBEView();
  HRESULT SetExternalDispatch(IDispatch* external);

  BOOL PreTranslateMessage(MSG* pMsg);
  BOOL OnIdle();
  LRESULT OnDeferredHtmlPaste(UINT, WPARAM, LPARAM, BOOL&);

  BEGIN_MSG_MAP(CFBEView)
    MESSAGE_HANDLER(WM_COMMAND, OnTableSelectionCommand)
    MESSAGE_HANDLER(WM_CREATE, OnCreate)
    MESSAGE_HANDLER(WM_SETFOCUS, OnFocus)
    MESSAGE_HANDLER(WM_SIZE, OnSize)
	MESSAGE_HANDLER(AU::WM_REFRESH_NBSP_MARKERS, OnRefreshNbspMarkers)
	MESSAGE_HANDLER(AU::WM_FINALIZE_REPLACE_ALL_COMPLETION, OnFinalizeReplaceAllCompletion)
	MESSAGE_HANDLER(AU::WM_FINALIZE_DROP, OnFinalizeDrop)
	MESSAGE_HANDLER(AU::WM_FINALIZE_HTML_PASTE, OnDeferredHtmlPaste)

    // editing commands
    COMMAND_ID_HANDLER(ID_EDIT_UNDO, OnUndo)
    COMMAND_ID_HANDLER(ID_EDIT_REDO, OnRedo)
    COMMAND_ID_HANDLER(ID_EDIT_CUT, OnCut)
    COMMAND_ID_HANDLER(ID_EDIT_COPY, OnCopy)
    COMMAND_ID_HANDLER(ID_EDIT_PASTE, OnPaste)
	COMMAND_ID_HANDLER(ID_EDIT_PASTE_TEXT, OnPaste)
	COMMAND_ID_HANDLER(ID_EDIT_PASTE2, OnPaste)
    COMMAND_ID_HANDLER(ID_EDIT_BOLD, OnBold)
    COMMAND_ID_HANDLER(ID_EDIT_ITALIC, OnItalic)
    COMMAND_ID_HANDLER(ID_EDIT_FIND, OnFind)
    COMMAND_ID_HANDLER(ID_EDIT_FINDNEXT, OnFindNext)
    COMMAND_ID_HANDLER(ID_EDIT_REPLACE, OnReplace)
	COMMAND_ID_HANDLER(ID_EDIT_STRIK, OnStrik)
	COMMAND_ID_HANDLER(ID_EDIT_SUP, OnSup)
	COMMAND_ID_HANDLER(ID_EDIT_SUB, OnSub)
	COMMAND_ID_HANDLER(ID_EDIT_CODE, OnCode)

    COMMAND_ID_HANDLER(ID_STYLE_LINK, OnStyleLink)
    COMMAND_ID_HANDLER(ID_STYLE_NOTE, OnStyleFootnote)
    COMMAND_ID_HANDLER(ID_STYLE_NOLINK, OnStyleNolink)

    COMMAND_ID_HANDLER(ID_STYLE_NORMAL, OnStyleNormal)
    COMMAND_ID_HANDLER(ID_STYLE_TEXTAUTHOR, OnStyleTextAuthor)
    COMMAND_ID_HANDLER(ID_STYLE_SUBTITLE, OnStyleSubtitle)

    COMMAND_ID_HANDLER(ID_EDIT_ADD_TITLE, OnEditAddTitle)
    COMMAND_ID_HANDLER(ID_EDIT_ADD_BODY, OnEditAddBody)
    COMMAND_ID_HANDLER(ID_EDIT_ADD_EPIGRAPH, OnEditAddEpigraph)
    COMMAND_ID_HANDLER(ID_EDIT_ADD_TA, OnEditAddTA)
    COMMAND_ID_HANDLER(ID_EDIT_CLONE, OnEditClone)
    COMMAND_ID_HANDLER(ID_EDIT_ADD_IMAGE, OnEditAddImage)
    COMMAND_ID_HANDLER(ID_EDIT_ADD_ANN,OnEditAddAnn)
	COMMAND_ID_HANDLER(ID_EDIT_INS_IMAGE, OnEditInsImage)
	COMMAND_ID_HANDLER(ID_EDIT_INS_INLINEIMAGE, OnEditInsImage)

    COMMAND_ID_HANDLER(ID_EDIT_SPLIT, OnEditSplit)
    COMMAND_ID_HANDLER(ID_EDIT_MERGE, OnEditMerge)
    COMMAND_ID_HANDLER(ID_EDIT_REMOVE_OUTER_SECTION, OnEditRemoveOuter)

    COMMAND_ID_HANDLER(ID_EDIT_INS_POEM, OnEditInsPoem)
    COMMAND_ID_HANDLER(ID_EDIT_INS_CITE, OnEditInsCite)
	COMMAND_ID_HANDLER_EX(ID_INSERT_TABLE, OnEditInsertTable)
	COMMAND_ID_HANDLER(ID_TABLE_INSERT_ROW_ABOVE, OnTableInsertRowAbove)
	COMMAND_ID_HANDLER(ID_TABLE_INSERT_ROW_BELOW, OnTableInsertRowBelow)
	COMMAND_ID_HANDLER(ID_TABLE_DELETE_TABLE, OnTableDeleteTable)
	COMMAND_RANGE_HANDLER(ID_TABLE_SELECT_ROW, ID_TABLE_SELECT_TABLE, OnTableSelect)
	COMMAND_ID_HANDLER(ID_TABLE_DELETE_ROW, OnTableDeleteRow)
	COMMAND_ID_HANDLER(ID_TABLE_INSERT_COLUMN_LEFT, OnTableInsertColumnLeft)
	COMMAND_ID_HANDLER(ID_TABLE_INSERT_COLUMN_RIGHT, OnTableInsertColumnRight)
	COMMAND_ID_HANDLER(ID_TABLE_DELETE_COLUMN, OnTableDeleteColumn)
	COMMAND_ID_HANDLER(ID_TABLE_TOGGLE_HEADER_CELL, OnTableToggleHeaderCell)
	COMMAND_ID_HANDLER(ID_TABLE_MAKE_HEADER_CELLS, OnTableMakeHeaderCells)
	COMMAND_ID_HANDLER(ID_TABLE_MAKE_NORMAL_CELLS, OnTableMakeNormalCells)

    COMMAND_ID_HANDLER(ID_VIEW_HTML, OnViewHTML)
	COMMAND_ID_HANDLER(ID_SAVEIMG_AS, OnSaveImageAs)
    COMMAND_RANGE_HANDLER(ID_SEL_BASE,ID_SEL_BASE+99, OnSelectElement)
  END_MSG_MAP()

	BEGIN_SINK_MAP(CFBEView)
		SINK_ENTRY_INFO(0, DIID_DWebBrowserEvents2, DISPID_DOCUMENTCOMPLETE, &CFBEView::OnDocumentComplete, &DocumentCompleteInfo)
		SINK_ENTRY_INFO(0, DIID_DWebBrowserEvents2, DISPID_BEFORENAVIGATE2, &CFBEView::OnBeforeNavigate, &BeforeNavigateInfo)
		SINK_ENTRY_INFO(0, DIID_DWebBrowserEvents2, DISPID_NAVIGATEERROR, &CFBEView::OnNavigateError, &NavigateErrorInfo)
		SINK_ENTRY_INFO(0, DIID_HTMLDocumentEvents2, DISPID_HTMLDOCUMENTEVENTS2_ONSELECTIONCHANGE, &CFBEView::OnSelChange, &VoidEventInfo)
		SINK_ENTRY_INFO(0, DIID_HTMLDocumentEvents2, DISPID_HTMLDOCUMENTEVENTS2_ONCONTEXTMENU, &CFBEView::OnContextMenu, &EventInfo)
		SINK_ENTRY_INFO(0, DIID_HTMLDocumentEvents2, DISPID_HTMLDOCUMENTEVENTS2_ONCLICK, &CFBEView::OnClick, &EventInfo)
		SINK_ENTRY_INFO(0, DIID_HTMLDocumentEvents2, DISPID_HTMLDOCUMENTEVENTS2_ONMOUSEDOWN, &CFBEView::OnMouseDown, &EventInfo)
		SINK_ENTRY_INFO(0, DIID_HTMLDocumentEvents2, DISPID_HTMLDOCUMENTEVENTS2_ONMOUSEMOVE, &CFBEView::OnMouseMove, &EventInfo)
		SINK_ENTRY_INFO(0, DIID_HTMLDocumentEvents2, DISPID_HTMLDOCUMENTEVENTS2_ONMOUSEUP, &CFBEView::OnMouseUp, &EventInfo)
		SINK_ENTRY_INFO(0, DIID_HTMLDocumentEvents2, DISPID_HTMLDOCUMENTEVENTS2_ONKEYDOWN, &CFBEView::OnKeyDown, &EventInfo)
		SINK_ENTRY_INFO(0, DIID_HTMLDocumentEvents2, DISPID_HTMLDOCUMENTEVENTS2_ONKEYUP, &CFBEView::OnKeyUp, &EventInfo)
		SINK_ENTRY_INFO(0, DIID_HTMLDocumentEvents2, DISPID_HTMLDOCUMENTEVENTS2_ONFOCUSIN, &CFBEView::OnFocusIn, &VoidEventInfo)
		SINK_ENTRY_INFO(1, DIID_FBEHTMLElementEvents2, DISPID_HTMLELEMENTEVENTS2_ONSCROLL, &CFBEView::OnScroll, &VoidEventInfo)
		SINK_ENTRY_INFO(2, DIID_FBEHTMLWindowEvents2, DISPID_HTMLWINDOWEVENTS2_ONSCROLL, &CFBEView::OnWindowScroll, &VoidEventInfo)
		SINK_ENTRY_INFO(0, DIID_HTMLTextContainerEvents2, DISPID_HTMLELEMENTEVENTS2_ONPASTE, &CFBEView::OnRealPaste, &EventInfo)
		SINK_ENTRY_INFO(0, DIID_HTMLTextContainerEvents2, DISPID_HTMLELEMENTEVENTS2_ONDRAGSTART, &CFBEView::OnDragStart, &EventInfo)
		SINK_ENTRY_INFO(0, DIID_HTMLTextContainerEvents2, DISPID_HTMLELEMENTEVENTS2_ONDRAGENTER, &CFBEView::OnDragHover, &EventInfo)
		SINK_ENTRY_INFO(0, DIID_HTMLTextContainerEvents2, DISPID_HTMLELEMENTEVENTS2_ONDRAGOVER, &CFBEView::OnDragHover, &EventInfo)
		SINK_ENTRY_INFO(0, DIID_HTMLTextContainerEvents2, DISPID_HTMLELEMENTEVENTS2_ONDRAGLEAVE, &CFBEView::OnDragLeave, &VoidEventInfo)
		SINK_ENTRY_INFO(0, DIID_HTMLTextContainerEvents2, DISPID_HTMLELEMENTEVENTS2_ONDROP, &CFBEView::OnDragDrop, &EventInfo)
		SINK_ENTRY_INFO(0, DIID_HTMLTextContainerEvents2, DISPID_HTMLELEMENTEVENTS2_ONDRAGEND, &CFBEView::OnDragEnd, &VoidEventInfo)
	END_SINK_MAP()

  LRESULT OnCreate(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
  LRESULT OnSize(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnFinalizeReplaceAllCompletion(UINT, WPARAM, LPARAM, BOOL&);
  LRESULT OnFocus(UINT, WPARAM, LPARAM, BOOL&) 
  {
    // pass to document
    if (HasDoc())
      MSHTML::IHTMLDocument4Ptr(Document())->focus();
    return 0;
  }

	// editing commands
	LRESULT ExecCommand(int cmd);
	LRESULT ExecCommandCore(int cmd, bool& sectionStructureUndo);
	void QueryStatus(OLECMD *cmd, int ncmd);
	CString QueryCmdText(int cmd);

  LRESULT OnUndo(WORD, WORD, HWND, BOOL&);
  LRESULT OnTableSelectionCommand(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnRedo(WORD, WORD, HWND, BOOL&) { return ExecCommand(IDM_REDO); }
	LRESULT OnCut(WORD, WORD, HWND, BOOL&);
	LRESULT OnCopy(WORD, WORD, HWND, BOOL&);
	LRESULT OnPaste(WORD, WORD, HWND, BOOL&);
	bool FlushPendingHtmlPasteForViewChange();
	LRESULT OnBold(WORD, WORD, HWND, BOOL&) { return ExecCommand(IDM_BOLD); }
	LRESULT OnItalic(WORD, WORD, HWND, BOOL&) { return ExecCommand(IDM_ITALIC); }
	LRESULT OnStrik(WORD, WORD, HWND, BOOL&) { return ExecCommand(IDM_STRIKETHROUGH); }
	LRESULT OnSup(WORD, WORD, HWND, BOOL&) { return ExecCommand(IDM_SUPERSCRIPT); }
	LRESULT OnSub(WORD, WORD, HWND, BOOL&) { return ExecCommand(IDM_SUBSCRIPT); }
	LRESULT OnCode(WORD, WORD, HWND, BOOL&);

  LRESULT OnFind(WORD, WORD, HWND, BOOL&);
  LRESULT OnFindNext(WORD, WORD, HWND, BOOL&);
  LRESULT OnReplace(WORD, WORD, HWND, BOOL&);
  void SeedSearchPatternFromSelection();
  LRESULT OnStyleLink(WORD, WORD, HWND, BOOL&);
  LRESULT OnStyleFootnote(WORD, WORD, HWND, BOOL&);
  LRESULT OnStyleNolink(WORD, WORD, HWND, BOOL&) { return ExecCommand(IDM_UNLINK); }
  LRESULT OnStyleNormal(WORD, WORD, HWND, BOOL&)
  {
	  BeginUndoUnit(L"normal style");
	  U::ChangeAttribute(SelectionStructCon(), L"class", L"normal");
	  EndUndoUnit();

	  return 0;
  }
  LRESULT OnStyleTextAuthor(WORD, WORD, HWND, BOOL&) { Call(L"StyleTextAuthor",SelectionStructCon()); return 0; }
  LRESULT OnStyleSubtitle(WORD, WORD, HWND, BOOL&) { Call(L"StyleSubtitle",SelectionStructCon()); return 0; }
  LRESULT OnViewHTML(WORD, WORD, HWND, BOOL&) {
    IOleCommandTargetPtr  ct(m_browser);
    if (ct)
      ct->Exec(&CGID_MSHTML, IDM_VIEWSOURCE, 0, NULL, NULL);
    return 0;
  }
	LRESULT OnSelectElement(WORD, WORD, HWND, BOOL&);
	LRESULT OnEditAddTitle(WORD, WORD, HWND, BOOL&)	{ Call(L"AddTitle", SelectionStructCon()); return 0; }
	LRESULT OnEditAddEpigraph(WORD, WORD, HWND, BOOL&) { Call(L"AddEpigraph", SelectionStructCon()); return 0; }
	LRESULT OnEditAddBody(WORD, WORD, HWND, BOOL&) { Call(L"AddBody"); return 0; }
	LRESULT OnEditAddTA(WORD, WORD, HWND, BOOL&) { Call(L"AddTA",SelectionStructCon()); return 0; }
	LRESULT OnEditClone(WORD, WORD, HWND, BOOL&) { Call(L"CloneContainer",SelectionStructCon()); return 0; }
	LRESULT OnEditAddImage(WORD, WORD, HWND, BOOL&) { Call(L"AddImage", SelectionStructCon()); return 0; }
	LRESULT OnEditInsImage(WORD, WORD, HWND, BOOL&);
	LRESULT OnEditInsInlineImage(WORD, WORD, HWND, BOOL&);
	LRESULT OnEditAddAnn(WORD, WORD, HWND, BOOL&) { Call(L"AddAnnotation", SelectionStructCon()); return 0; }
	LRESULT OnEditMerge(WORD, WORD, HWND, BOOL&) { Call(L"MergeContainers", SelectionStructCon()); return 0; }
	LRESULT OnEditSplit(WORD, WORD, HWND, BOOL&) { SplitContainer(false); return 0; }
	LRESULT OnEditInsPoem(WORD, WORD, HWND, BOOL&) { InsertPoem(false); return 0; }
	LRESULT OnEditInsCite(WORD, WORD, HWND, BOOL&) { InsertCite(false); return 0; }
	LRESULT OnEditRemoveOuter(WORD, WORD, HWND, BOOL&) { Call(L"RemoveOuterContainer",SelectionStructCon()); return 0; }
	LRESULT OnSaveImageAs(WORD, WORD, HWND, BOOL&)
	{
		CString src;
		MSHTML::IHTMLImgElementPtr image = MSHTML::IHTMLDOMNodePtr(SelectionContainer())->firstChild;
		src = image->src.GetBSTR();
		src.Delete(src.Find(L"fbw-internal:#"), 14);

		_variant_t data;
		try
		{
			CComDispatchDriver dd(Script());
			_variant_t arg(src);
			if(!SUCCEEDED(dd.Invoke1(L"GetImageData", &arg, &data)) || data.vt == VT_EMPTY)
				return 0;
		}
		catch (_com_error&)
		{
			return 0;
		}

		const CString allFiles = FbeLoadRuntimeStringByKey(L"fbe.file_filter.all", L"All files");
		const COMDLG_FILTERSPEC filters[] = { { L"JPEG", L"*.jpg" }, { L"PNG", L"*.png" }, { allFiles, L"*.*" } };
		ModernFileDialog::Request request;
		request.save = true; request.pathMustExist = true; request.overwritePrompt = true;
		request.defaultExtension = L"jpg"; request.initialFileName = src.GetString();
		request.initialFolder = m_file_path.GetString(); request.filters = filters; request.filterCount = _countof(filters); request.filterIndex = 1;
		const ModernFileDialog::Result dialogResult = ModernFileDialog::Show(m_hWnd, request);
		if (dialogResult.outcome == ModernFileDialog::Outcome::Failed)
			StartupTrace::HResult(L"file-dialog", L"FD105", dialogResult.error, L"Save image dialog");
		if(dialogResult.outcome == ModernFileDialog::Outcome::Accepted)
		{
			const CString outputPath(dialogResult.paths.front().c_str());
			long lowerBound = 0, upperBound = -1;
			void* bytes = NULL;
			if ((data.vt & VT_ARRAY) && data.parray != NULL &&
				::SafeArrayGetLBound(data.parray, 1, &lowerBound) == S_OK &&
				::SafeArrayGetUBound(data.parray, 1, &upperBound) == S_OK &&
				upperBound >= lowerBound && ::SafeArrayAccessData(data.parray, &bytes) == S_OK)
			{
				const DWORD byteCount = static_cast<DWORD>(upperBound - lowerBound + 1);
				DWORD error = ERROR_SUCCESS;
				if (!BinaryFileSave::WriteAtomically(outputPath, bytes, byteCount,
					BinaryFileSave::ExistingFilePolicy::ReplaceExisting, &error))
				{
					CString message;
					message.Format(L"OnSaveImageAs failed (error %lu)", error);
					StartupTrace::Error(L"binary-save", L"B511", message);
					ShowBinarySaveFailure(m_hWnd, outputPath, error);
				}
				::SafeArrayUnaccessData(data.parray);
			}
			else
				StartupTrace::Error(L"binary-save", L"B512", L"OnSaveImageAs received invalid binary data");
		}

		return 0;
	}

  // Modification by Pilgrim
  LRESULT OnEditInsertTable(WORD wNotifyCode, WORD wID, HWND hWndCtl);
  LRESULT OnTableInsertRowAbove(WORD, WORD, HWND, BOOL&);
  LRESULT OnTableInsertRowBelow(WORD, WORD, HWND, BOOL&);
  LRESULT OnTableDeleteTable(WORD, WORD, HWND, BOOL&);
  LRESULT OnTableDeleteRow(WORD, WORD, HWND, BOOL&);
  LRESULT OnTableInsertColumnLeft(WORD, WORD, HWND, BOOL&);
  LRESULT OnTableInsertColumnRight(WORD, WORD, HWND, BOOL&);
  LRESULT OnTableDeleteColumn(WORD, WORD, HWND, BOOL&);
	LRESULT OnTableToggleHeaderCell(WORD, WORD, HWND, BOOL&);
	LRESULT OnTableMakeHeaderCells(WORD, WORD, HWND, BOOL&);
	LRESULT OnTableSelect(WORD, WORD, HWND, BOOL&);
	LRESULT OnTableMakeNormalCells(WORD, WORD, HWND, BOOL&);

  bool	CheckCommand(WORD wID);
  bool	CheckSetCommand(WORD wID);

	// Searching
#ifdef FBE_SOURCE_MEMORY_BENCHMARK
	void SetSourceBenchmarkQuery(const CString& pattern) { m_fo.ClearMatch(); m_fo.pattern = pattern; m_xml_mode = AU::Search::XmlSearchMode::Text; m_fo.flags = 0; m_fo.scope = AU::Search::SearchScope::WholeDocument; }
#endif
	bool	CanFindNext()
	{
		return !m_fo.pattern.IsEmpty();
	}

	void	CancelIncSearch();
	void	StartIncSearch();

	void	StopIncSearch()
	{
		if(m_is_start)
			m_is_start.Release();
	}

	bool	DoIncSearch(const CString& str, bool fMore)
	{
		++m_ignore_changes;
		m_fo.pattern = str;
		bool ret = DoSearch(fMore);
		--m_ignore_changes;
		return ret;
	}

	bool DoSearch(bool fMore=true);
	bool DoSearchFromScopeStart();
	bool DoFindAll(bool showResults=true, CString* errorText=NULL, HWND dialog=NULL);
	CString SearchResultStatus();
	CString SourceCountStatus();
	bool CancelSourceCount() { return m_xml_search.CancelCount(); }
	void RetireActiveSourceCount() { m_xml_search.RetireActiveCount(); }
	std::uint64_t SourceSearchRevision() const { return m_xml_search.Revision(); }
	bool IsXmlRegexp() const { return m_xml_mode == AU::Search::XmlSearchMode::Pcre2 || m_xml_mode == AU::Search::XmlSearchMode::Scintilla; }
	CString FindAllResultStatus();
	std::size_t FindResultCount() const;
	std::size_t FindResultTotalCount() const { return m_xml_search_source ? m_xml_result_count : FindResultCount(); }
	bool IsSourceFindResults() const { return m_xml_search_source != nullptr; }
	CString FindResultPreview(std::size_t index, std::vector<AU::Search::SearchRange>* highlights = nullptr,
		AU::Search::SearchRange* primary = nullptr) const;
	CString FindResultsQuery() const { return m_xml_search_source ? m_xml_results_query.Pattern : m_fo.pattern; }
	CString FindResultLocation(std::size_t index) const;
	void SetSourceSearchWindow(HWND source);
	void InvalidateSourceSearch();
	bool RememberSourceDialogSelection(HWND source);
	void ObserveSourceDialogSelection(HWND source);
	void ClearSourceSearchResults(bool refresh = true);
	CString FindResultsCompletionStatus() const { return m_find_results_completion_status; }
	void SetFindResultsCompletionStatus(const CString& status);
	bool AreFindResultsCurrent();
	bool HasNavigableFindResults();
	std::uint64_t FindResultsRevision() const;
	bool SelectFindResult(std::size_t index);
	void RepositionSearchOverlay();
	void SetSearchOverlayApplicationActive(bool active);
	void CancelPendingSearchReplacement();
	void ShowFindResults(HWND dialog=NULL);
	bool DoSearchStd(bool fMore=true);
	bool DoSearchRegexp(bool fMore=true);
	void DoReplace(MSHTML::IHTMLTxtRangePtr& positionReplacement);
	// Returns the committed replacement count; -2 means that preview was
	// cancelled and -1 means that the native query/mapping failed.
	int ReplaceAllSearchCore(CString* errorText=NULL, HWND dialog=NULL);
	CString RunScriptingSearch(const AU::Search::SearchQuery& query, const CString& replacement,
		bool select, bool replace, bool dryRun, size_t limit, bool includeMatches);
	struct ReplacementAssessment {
		size_t replaceable = 0, crossParagraph = 0, invalidRange = 0, invalidCapture = 0;
		size_t unavailableFormatting = 0, zeroLengthNoOp = 0;
		bool CanApply() const { return !(crossParagraph || invalidRange || invalidCapture || unavailableFormatting); }
	};
	int ApplySearchReplacements(DocumentSearchCoordinator& coordinator, std::uint64_t generation, size_t first,
		size_t count, const CString& replacement, bool regex, CString* errorText,
		ReplacementAssessment* assessment = nullptr, bool dryRun = false);
	// Internal runtime regression setup; refuses use outside its named test.
	bool ConfigureReplaceAllRuntimeTest(const CString& pattern, const CString& replacement, bool regexp);
	bool PasteCapturedTextRuntimeTest(const CString& text);
	std::size_t SearchSnapshotBuildCountForTest() const { return m_design_search.Coordinator().GetSnapshotBuildCountForTest(); }
	int GlobalReplace(MSHTML::IHTMLElementPtr elem = NULL, CString cntTag = L"P");
	int ToolWordsGlobalReplace(MSHTML::IHTMLElementPtr fbw_body, int* pIndex = NULL, int* globIndex = NULL, bool find = false, CString cntTag = L"P");

	// Shared DOM adapter for document-level binary insertion and editor commands.
	// ImageImport deliberately stays independent of MSHTML and SAFEARRAYs.
	HRESULT AddImportedBinary(const BYTE* data, size_t size, const CString& logicalFileName,
		const CString& mimeType, _variant_t* checkedId = NULL);
	HRESULT AddImage(const CString& filename, bool bInline = false, MSHTML::IHTMLElementPtr* inserted = nullptr,
		MSHTML::IHTMLElement* afterImage = nullptr);

	CString LastSearchPattern()
	{
		return m_fo.pattern;
	}

	int ReplaceAllRe(const CString& re, const CString& str, MSHTML::IHTMLElementPtr elem = NULL, CString cntTag = L"P")
	{
		m_fo.pattern = re;
		m_fo.replacement = str;
		m_fo.fRegexp = true;
		m_fo.flags = 0;
		return GlobalReplace(elem, cntTag);
	}

	int ReplaceToolWordsRe( const CString& re,
							const CString& str,
							MSHTML::IHTMLElementPtr fbw_body,
							bool replace = false,
							CString cntTag = L"P",
							int* pIndex = NULL,
							int* globIndex = NULL,
							int replNum = 0
							)
	{
		m_fo.pattern = re;
		m_fo.replacement = str;
		m_fo.fRegexp = true;
		m_fo.flags = FRF_CASE | FRF_WHOLE;
		m_fo.replNum = replNum;
		return ToolWordsGlobalReplace(fbw_body, pIndex, globIndex, !replace, cntTag);
	}

  // searching in scintilla
  void ResetScintillaSearchError(HWND src);
  bool ReportScintillaRegexError(HWND src);
  void OpenDropUndoGroup(CComPtr<IOleUndoManager>& manager, CComPtr<IOleParentUndoUnit>& parent);
  void PasteCapturedImageForTest(const CString& fragment);
  static HRESULT CloseDropUndoGroup(IOleUndoManager* manager, IOleParentUndoUnit* parent, bool commit);
  static HRESULT RollbackDropUndoGroup(IOleUndoManager* manager, IOleParentUndoUnit* parent);
  static bool VerifyDropUndoContractForTest();
  bool SciFindNext(HWND src, bool fFwdOnly, bool fBarf, bool skipCurrentZeroLength = false,
    int zeroLengthGuardStart = -1, int zeroLengthGuardEnd = -1);

  // utilities
  CString		    SelPath();
  void			    GoTo(MSHTML::IHTMLElement *e,bool fScroll=true);
  MSHTML::IHTMLElementPtr SelectionContainer()
  {
    StartupTrace::CountUiSelectionContainerQuery();
    if (m_cur_sel)
      return m_cur_sel;
    return SelectionContainerImp();
  }

  bool GetSelectionInfo(MSHTML::IHTMLElementPtr* begin, MSHTML::IHTMLElementPtr* end, int* beginChar, int* endChar, MSHTML::IHTMLTxtRangePtr range);

  bool SelectionHasTags(wchar_t* elem);
  MSHTML::IHTMLElementPtr   SelectionAnchor();
  MSHTML::IHTMLElementPtr   SelectionAnchor(MSHTML::IHTMLElementPtr cur);
  MSHTML::IHTMLElementPtr   SelectionStructCon();
  MSHTML::IHTMLElementPtr	SelectionStructNearestCon();
  MSHTML::IHTMLElementPtr   SelectionStructCode();
  MSHTML::IHTMLElementPtr   SelectionStructImage();
  MSHTML::IHTMLElementPtr   SelectionStructSection();
	MSHTML::IHTMLElementPtr   SelectionStructTable();
	MSHTML::IHTMLElementPtr   SelectionStructTableCon();
	// The table-drag handler records this before a command-bar click can make
	// MSHTML's transient selection unavailable.  UI snapshots may reuse it
	// without issuing another SelectionContainer query.
	MSHTML::IHTMLElementPtr   TableSelectionAnchor() const { return m_table_selection_anchor; }
	size_t TableSelectionCountForTest() const { return m_table_selection_cells.size(); }
	CStringA TableStructuralSnapshot();
	static void ResetTableGridBuildCountForTest();
	static long TableGridBuildCountForTest();
	bool SelectTableLogicalRangeForTest(long firstRow, long firstColumn, long lastRow, long lastColumn);
	bool DeleteTableLogicalColumnForTest(long column);
  MSHTML::IHTMLElementPtr   SelectionsStyleT();
  MSHTML::IHTMLElementPtr	SelectionsStyleTB(_bstr_t& style);
  MSHTML::IHTMLElementPtr   SelectionsStyle();
  MSHTML::IHTMLElementPtr	SelectionsStyleB(_bstr_t& style);
  MSHTML::IHTMLElementPtr   SelectionsColspan();
  MSHTML::IHTMLElementPtr	SelectionsColspanB(_bstr_t& colspan);
  MSHTML::IHTMLElementPtr   SelectionsRowspan();
  MSHTML::IHTMLElementPtr	SelectionsRowspanB(_bstr_t& rowspan);
  MSHTML::IHTMLElementPtr   SelectionsAlignTR();
  MSHTML::IHTMLElementPtr   SelectionsAlignTRB(_bstr_t& align);
  MSHTML::IHTMLElementPtr   SelectionsAlign();
  MSHTML::IHTMLElementPtr   SelectionsAlignB(_bstr_t& align);
  MSHTML::IHTMLElementPtr   SelectionsVAlign();
  MSHTML::IHTMLElementPtr   SelectionsVAlignB(_bstr_t& valign);

  void                NormalizeDetachedForRecovery(MSHTML::IHTMLDOMNodePtr dom);
  void			    Normalize(MSHTML::IHTMLDOMNodePtr dom, bool normalizeLinks = true, bool preferBranches = false, long provedVersion = -1, bool provedLinksClean = false);
  MSHTML::IHTMLDOMNodePtr ResolveNormalizationScope();
  void			    NormalizeScope(MSHTML::IHTMLDOMNodePtr dom);
  MSHTML::IHTMLDOMNodePtr   GetChangedNode();
  void			    ImgSetURL(IDispatch *elem,const CString& url);

  bool			    SplitContainer(bool fCheck);
  FbeStructure::StructuralOperationResult SplitContainerResult(bool fCheck, FbeStructure::SplitFailurePoint failurePoint = FbeStructure::SplitFailurePoint::None);
//  MSHTML::IHTMLDOMNodePtr	  ChangeAttribute(MSHTML::IHTMLElementPtr elem, const wchar_t* attrib, const wchar_t* value);
  bool				InsertPoem(bool fCheck);
  bool				InsertCite(bool fCheck);
  FbeStructure::StructuralOperationResult InsertPoemResult(bool fCheck, FbeStructure::CitePoemFailurePoint failurePoint = FbeStructure::CitePoemFailurePoint::None);
  FbeStructure::StructuralOperationResult InsertCiteResult(bool fCheck, FbeStructure::CitePoemFailurePoint failurePoint = FbeStructure::CitePoemFailurePoint::None);
  bool				InsertTable(bool fCheck, bool bTitle=true, int nrows=1, int ncolumns=2);
	bool				MoveTableCell(bool reverse);
	bool MoveTableCaretWithArrow(long key);
	MSHTML::IHTMLElementPtr TableCaretCell(MSHTML::IHTMLTxtRangePtr* range = nullptr);
	bool PlaceTableCaret(const MSHTML::IHTMLElementPtr& cell, bool atEnd = false);
	void ClearTableSelection();
	bool ClearStaleTableSelection();
	bool MakeSelectedTableCells(const wchar_t* targetName);
  long				InsertCode();
  bool				GoToFootnote(bool fCheck);
  bool				GoToReference(bool fCheck);
	bool				ReturnToLinkNavigationOrigin();
	void				ClearLinkNavigationHistory();
	bool				NavigateInternalLink(MSHTML::IHTMLElementPtr link, const CString& targetId);
  // script calls
  IDispatchPtr	Call(const wchar_t *name);
  bool		bCall(const wchar_t *name, int nParams, VARIANT* params);
  bool		bCall(const wchar_t *name);
  IDispatchPtr	Call(const wchar_t *name,IDispatch *pDisp);
  bool		bCall(const wchar_t *name,IDispatch *pDisp);

  // binary objects
  _variant_t	GetBinary(const wchar_t *id);

  // change notifications
  void	EditorChanged(int id);

  // external helper
  void                SetDocumentFilePathSource(const CString* filename, const bool* namevalid)
  {
    m_document_filename = filename;
    m_document_namevalid = namevalid;
  }
	void SetOwningDocument(FB::Doc* document) { m_ownerDocument = document; }
  IDispatchPtr         CreateHelper();

  // DWebBrowserEvents2
  void __stdcall  OnDocumentComplete(IDispatch *pDisp,VARIANT *vtUrl);
  void __stdcall  OnNavigateError(IDispatch *pDisp, VARIANT *vtUrl, VARIANT *vtFrame, VARIANT *vtStatusCode, VARIANT_BOOL *fCancel);
  void __stdcall  OnBeforeNavigate(IDispatch *pDisp,VARIANT *vtUrl,VARIANT *vtFlags,
				   VARIANT *vtTargetFrame,VARIANT *vtPostData,
				   VARIANT *vtHeaders,VARIANT_BOOL *fCancel);

  // HTMLDocumentEvents2
  void __stdcall	  OnSelChange(IDispatch *evt);
	void __stdcall OnScroll(IDispatch *evt);
	void __stdcall OnWindowScroll(IDispatch*) { QueueNbspMarkerRefresh(); }
  VARIANT_BOOL __stdcall  OnContextMenu(IDispatch *evt);
  VARIANT_BOOL __stdcall  OnClick(IDispatch *evt);
	VARIANT_BOOL __stdcall  OnMouseDown(IDispatch *evt);
	VARIANT_BOOL __stdcall  OnMouseMove(IDispatch *evt);
	VARIANT_BOOL __stdcall  OnMouseUp(IDispatch *evt);
	VARIANT_BOOL __stdcall  OnKeyDown(IDispatch *evt);
	VARIANT_BOOL __stdcall  OnKeyUp(IDispatch *evt);
  void __stdcall	  OnFocusIn(IDispatch *evt);

	// HTMLTextContainerEvents2
	VARIANT_BOOL __stdcall OnRealPaste(IDispatch *evt);
	VARIANT_BOOL __stdcall OnDragStart(IDispatch*);
	VARIANT_BOOL __stdcall OnDragHover(IDispatch*);
	void __stdcall OnDragLeave(IDispatch*);
	VARIANT_BOOL __stdcall OnDragDrop(IDispatch*);
	void __stdcall OnDragEnd(IDispatch*);
	LRESULT OnFinalizeDrop(UINT, WPARAM, LPARAM, BOOL&);

  // form changes
  bool	    IsFormChanged();
  void      MarkDescriptionFormChanged();
  HRESULT   SetGeneratedDocumentId(BSTR value);
  void	    ResetFormChanged();
  bool	    IsFormCP();
  void	    ResetFormCP();

  // extract currently selected text
  _bstr_t   Selection();
	bool CloseFindDialog(CFindDlgBase* dlg);
	bool CloseFindDialog(CReplaceDlgBase* dlg);
	bool IsFindDialogOpen() const;
	bool IsReplaceDialogOpen() const;
	void SyncSearchOptionsToOpenDialogs(FRBase* source);
	void InvalidateSpaceSearchResults();
	void RefreshOpenSearchPresetPanels(FRBase* source);

private:
	void ResetPendingDrop();
	HRESULT NormalizeWithoutUndo(MSHTML::IHTMLDOMNodePtr dom, bool normalizeLinks = true, bool preferBranches = false, long provedVersion = -1, bool provedLinksClean = false);
	// added by SeNS
	int m_startMatch, m_endMatch;
};

/////////////////////////////////////////////////////////////////////////////

//{{AFX_INSERT_LOCATION}}
// Microsoft Visual C++ will insert additional declarations immediately before the previous line.

#endif // !defined(AFX_FBEVIEW_H__E0C71279_419D_4273_93E3_57F6A57C7CFE__INCLUDED_)
