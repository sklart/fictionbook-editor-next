#pragma once

#include <cstdint>
#include <atlctrls.h>
#include "resource.h"
#include "FindResultsThumbRelease.h"
#include "settings\\ui\\SettingsTooltips.h"

class CFBEView;

// A child of CMainFrame, never an owned popup. It owns presentation state only;
// offsets, snapshots and revisions remain in CFBEView's coordinator.
class CFindResultsPane : public CWindowImpl<CFindResultsPane>
{
public:
	DECLARE_WND_CLASS_EX(L"FBEFindResultsPane", CS_DBLCLKS, COLOR_WINDOW)
	BEGIN_MSG_MAP(CFindResultsPane)
		MESSAGE_HANDLER(WM_CREATE, OnCreate)
		MESSAGE_HANDLER(WM_SIZE, OnSize)
        MESSAGE_HANDLER(WM_DPICHANGED, OnDpiChanged)
        MESSAGE_HANDLER(WM_NCDESTROY, OnNcDestroy)
		COMMAND_ID_HANDLER(IDCANCEL, OnHide)
		NOTIFY_HANDLER(IDC_FIND_RESULTS_LIST, LVN_ITEMACTIVATE, OnItemActivate)
		NOTIFY_HANDLER(IDC_FIND_RESULTS_LIST, LVN_GETDISPINFO, OnGetDispInfo)
		NOTIFY_HANDLER(IDC_FIND_RESULTS_LIST, NM_CUSTOMDRAW, OnListCustomDraw)
	END_MSG_MAP()

	void Attach(CFBEView* view);
	void Detach(CFBEView* view = NULL);
	void Refresh();
	void ApplyDpi();
	CFBEView* AttachedView() const { return m_view; }

private:
	static LRESULT CALLBACK OnListMessage(HWND list, UINT message, WPARAM wParam, LPARAM lParam,
		UINT_PTR id, DWORD_PTR data);
	void UpdateHeader();
	void LayoutChildren();
	int Scale(int logicalPixels) const;
	LRESULT OnCreate(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnSize(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnDpiChanged(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnNcDestroy(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnHide(WORD, WORD, HWND, BOOL&);
	LRESULT OnItemActivate(int, LPNMHDR, BOOL&);
	LRESULT OnGetDispInfo(int, LPNMHDR, BOOL&);
	LRESULT OnListCustomDraw(int, LPNMHDR, BOOL&);
	CFBEView* m_view = NULL;
	CStatic m_header;
	CButton m_close;
	CListViewCtrl m_list;
	CStatic m_status;
	CSettingsTooltips m_tooltips;
	HFONT m_font = NULL;
	bool m_fontOwned = false;
	bool m_traceList = false;
	bool m_win7List = false;
	bool m_userScrolled = false;
	bool m_guardThumbRelease = false;
	ThumbReleaseState m_thumbRelease;
	UINT m_dpi = 96;
	std::uint64_t m_revision = 0;
};
