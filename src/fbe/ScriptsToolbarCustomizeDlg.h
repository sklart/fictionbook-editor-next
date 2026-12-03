#pragma once

#include "resource.h"
#include "toolbars\\PortableToolbarLayout.h"
#include "toolbars\\ToolbarLayoutAdapter.h"

#include <functional>

class CSettings;

struct ScriptsToolbarCommand
{
	int command;
	CString name;
	CString relativePath;
	TBBUTTON button;
};
struct ScriptsToolbarTarget
{
	CString id;
	CString name;
	HWND toolbar;
	std::vector<PortableToolbarItem> items;
};

class CScriptsToolbarCustomizeDlg : public CDialogImpl<CScriptsToolbarCustomizeDlg>, public CMessageFilter
{
public:
	enum { IDD = IDD_SCRIPTS_TOOLBAR_CUSTOMIZE };
	CScriptsToolbarCustomizeDlg(HWND toolbar, const std::vector<ScriptsToolbarCommand>& available,
		const CSimpleArray<TBBUTTON>& defaults, CSettings& settings, const std::vector<ScriptsToolbarTarget>& panels,
		const std::function<bool(const CString&, const std::vector<PortableToolbarItem>&)>& saveItems, bool showPanelSelector, const CString& caption);
	~CScriptsToolbarCustomizeDlg();
	BOOL PreTranslateMessage(MSG* message);

	BEGIN_MSG_MAP(CScriptsToolbarCustomizeDlg)
		MESSAGE_HANDLER(WM_INITDIALOG, OnInitDialog)
		MESSAGE_HANDLER(WM_SIZE, OnSize)
		MESSAGE_HANDLER(WM_GETMINMAXINFO, OnGetMinMaxInfo)
		MESSAGE_HANDLER(WM_CLOSE, OnWindowClose)
		MESSAGE_HANDLER(WM_TIMER, OnTimer)
		MESSAGE_HANDLER(WM_DPICHANGED, OnDpiChanged)
		MESSAGE_HANDLER(WM_DRAWITEM, OnDrawItem)
		MESSAGE_HANDLER(WM_MEASUREITEM, OnMeasureItem)
		COMMAND_HANDLER(IDC_SCRIPTS_TOOLBAR_SEARCH, EN_CHANGE, OnSearchChanged)
		COMMAND_HANDLER(IDC_SCRIPTS_TOOLBAR_PANEL, CBN_SELCHANGE, OnPanelChanged)
		COMMAND_HANDLER(IDC_SCRIPTS_TOOLBAR_AVAILABLE, LBN_SELCHANGE, OnSelectionChanged)
		COMMAND_HANDLER(IDC_SCRIPTS_TOOLBAR_CURRENT, LBN_SELCHANGE, OnSelectionChanged)
		NOTIFY_CODE_HANDLER(TTN_GETDISPINFOW, OnToolTipText)
		COMMAND_HANDLER(IDC_SCRIPTS_TOOLBAR_AVAILABLE, LBN_DBLCLK, OnAdd)
		COMMAND_HANDLER(IDC_SCRIPTS_TOOLBAR_CURRENT, LBN_DBLCLK, OnRemove)
		COMMAND_ID_HANDLER(IDC_SCRIPTS_TOOLBAR_ADD, OnAdd)
		COMMAND_ID_HANDLER(IDC_SCRIPTS_TOOLBAR_REMOVE, OnRemove)
		COMMAND_ID_HANDLER(IDC_SCRIPTS_TOOLBAR_UP, OnUp)
		COMMAND_ID_HANDLER(IDC_SCRIPTS_TOOLBAR_DOWN, OnDown)
		COMMAND_ID_HANDLER(IDC_SCRIPTS_TOOLBAR_RESET, OnReset)
		COMMAND_ID_HANDLER(IDCANCEL, OnClose)
	END_MSG_MAP()

private:
	HWND m_toolbar;
	const std::vector<ScriptsToolbarCommand>& m_available;
	CSimpleArray<TBBUTTON> m_defaults;
	CSettings& m_settings;
	std::vector<ScriptsToolbarTarget> m_panels;
	std::function<bool(const CString&, const std::vector<PortableToolbarItem>&)> m_saveItems;
	CListBox m_availableList;
	CListBox m_currentList;
	std::vector<DWORD_PTR> m_availableFilterSelection;
	CComboBox m_panelList;
	CToolTipCtrl m_toolTip;
	HIMAGELIST m_scriptImages;
	CString m_toolTipText;
	CSize m_minimumSize;
	HFONT m_dialogFont;
	UINT m_dpi;
	bool m_showPanelSelector;
	CString m_caption;
	bool m_dragging;
	bool m_dragFromAvailable = false;
	bool m_pinnedSeparatorPress = false;
	int m_pinnedSeparatorHeight = 0;
	int m_dragSource;
	int m_dragInsert;
	POINT m_dragStartPoint;
	int m_dragScrollDirection;
	bool m_messageFilterRegistered;
	bool m_ctrlFSmoke;
	int m_ctrlFSmokePhase;
	bool m_ctrlFSmokeDefaultInvoked;
	std::vector<int> m_dragRows;

	LRESULT OnInitDialog(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnSize(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnGetMinMaxInfo(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnWindowClose(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnTimer(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnDpiChanged(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnDrawItem(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnMeasureItem(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnSearchChanged(WORD, WORD, HWND, BOOL&);
	LRESULT OnPanelChanged(WORD, WORD, HWND, BOOL&);
	LRESULT OnSelectionChanged(WORD, WORD, HWND, BOOL&);
	LRESULT OnToolTipText(int, LPNMHDR, BOOL&);
	LRESULT OnAdd(WORD, WORD, HWND, BOOL&);
	LRESULT OnRemove(WORD, WORD, HWND, BOOL&);
	LRESULT OnUp(WORD, WORD, HWND, BOOL&);
	LRESULT OnDown(WORD, WORD, HWND, BOOL&);
	LRESULT OnReset(WORD, WORD, HWND, BOOL&);
	LRESULT OnClose(WORD, WORD, HWND, BOOL&);
	static LRESULT CALLBACK CurrentListSubclassProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR reference);
	static LRESULT CALLBACK AvailableListSubclassProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR reference);

	void PopulateAvailable(const std::vector<DWORD_PTR>* selection = NULL, bool redraw = true);
	void UpdateAvailableRowHeights();
	void UpdatePinnedSeparator();
	CRect PinnedSeparatorRect() const;
	void DrawPinnedSeparator(HDC dc);
	int RowHeight() const;
	void ClearHeaderSelection();
	void PopulateCurrent(const std::vector<DWORD_PTR>* selection = NULL, bool redraw = true, bool eraseBackground = true);
	void RefreshLists(const std::vector<DWORD_PTR>* availableSelection = NULL, const std::vector<DWORD_PTR>* currentSelection = NULL);
	void LayoutControls(int width, int height);
	void UpdateMetrics();
	void UpdateButtonState();
	void DrawListItem(const DRAWITEMSTRUCT& item);
	void DrawDragIndicator(const DRAWITEMSTRUCT& item);
	void UpdateDragInsert(POINT point);
	void InvalidateDragIndicator(int insert);
	void FinishDrag(bool commit, POINT point);
	void UpdateDragScroll(POINT point);
	std::vector<int> GetSelectedRows(const CListBox& list) const;
	std::vector<DWORD_PTR> GetSelectedItemData(const CListBox& list) const;
	void RestoreSelection(CListBox& list, const std::vector<DWORD_PTR>& selection, int topIndex);
	void ActivateList(CListBox& list);
	void FinishAvailableDrag(bool commit, POINT point);
	void FocusSearch();
	bool CommitCurrentItems(const std::vector<PortableToolbarItem>& previous);
	bool ApplyCurrentItemsToRuntimeToolbar();
	std::vector<TBBUTTON> ToolbarCatalog() const;
	CString DisplayName(size_t availableIndex) const;
	std::vector<PortableToolbarItem>& CurrentItems();
	const std::vector<PortableToolbarItem>& CurrentItems() const;
	int CurrentPanelIndex() const;
	bool CurrentItemButton(size_t index, TBBUTTON& button) const;
	bool MoveSelectedButtons(bool down);
	bool MoveDraggedButtons(int insert, std::vector<DWORD_PTR>& selection);
	void RestorePlacement();
	int Scale(int px) const;
	bool ToolbarContainsCommand(int command) const;
	int SelectedAvailableCommand() const;
	void SavePlacement();
	void UnregisterMessageFilter();
	void RunCtrlFSmokePhase();
};

// Internal runtime-test hand-off.  The dialog itself drives the modal smoke so
// the test observes the same CMessageFilter path as an interactive user.
namespace ScriptsToolbarCustomizeRuntimeTest
{
	void ResetCtrlFSmoke();
	CStringA CtrlFSmokeReport();
}
