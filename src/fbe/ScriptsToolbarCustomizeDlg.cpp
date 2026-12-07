#include "stdafx.h"
#include "../common/diagnostics/CoverageLambda.h"
#include "toolbars/ScriptToolbarItemText.h"
#include "ScriptsToolbarCustomizeDlg.h"
#include "Settings.h"
#include "RuntimeLocalization.h"
#include "ThemeManager.h"
#include "UiMetrics.h"
#include "testing\\RuntimeTestScenarioMode.h"
#include "utils.h"

namespace
{
	const DWORD_PTR kSeparatorItem = static_cast<DWORD_PTR>(-1);
	const DWORD_PTR kGroupHeaderItem = static_cast<DWORD_PTR>(-2);
	const wchar_t kSkipSystemDialogLocalizationProperty[] = L"FBE_SKIP_SYSTEM_DIALOG_LOCALIZATION";
	const UINT_PTR kCtrlFSmokeTimer = 0x5346;

	struct CtrlFSmokeState
	{
		int testedControls = 0;
		int handledCtrlF = 0;
		int focusedSearch = 0;
		int selectedSearch = 0;
		int dialogSurvived = 0;
		int defaultInvoked = 0;
		int filterUnregistered = 0;
		bool active = false;
		bool iconRowsFit = false;
		int catalogScriptCount = 0;
		int catalogMissingPaths = 0;
		bool catalogOrder = true;
		int groupHeaders = 0;
		bool groupHeadersShort = true;
		bool groupHeadersUnselectable = true;
		bool groupHeadersFilter = false;
		bool groupHeadersInput = false;
	} g_ctrlFSmoke;

	UINT DpiForTargetMonitor(HMONITOR monitor, UINT fallback)
	{
		typedef HRESULT (WINAPI* GetDpiForMonitorProc)(HMONITOR, int, UINT*, UINT*);
		HMODULE shcore = ::LoadLibraryW(L"Shcore.dll");
		if(shcore == NULL) return fallback;
		GetDpiForMonitorProc getDpiForMonitor = reinterpret_cast<GetDpiForMonitorProc>(::GetProcAddress(shcore, "GetDpiForMonitor"));
		UINT x = fallback, y = fallback;
		const bool ok = getDpiForMonitor != NULL && SUCCEEDED(getDpiForMonitor(monitor, 0, &x, &y)) && x != 0;
		::FreeLibrary(shcore);
		return ok ? x : fallback;
	}
}

CScriptsToolbarCustomizeDlg::CScriptsToolbarCustomizeDlg(HWND toolbar,
	const std::vector<ScriptsToolbarCommand>& available, const CSimpleArray<TBBUTTON>& defaults,
	CSettings& settings, const std::vector<ScriptsToolbarTarget>& panels,
	const std::function<bool(const CString&, const std::vector<PortableToolbarItem>&)>& saveItems, bool showPanelSelector, const CString& caption) : m_toolbar(toolbar), m_available(available), m_defaults(defaults), m_settings(settings), m_panels(panels), m_saveItems(saveItems), m_showPanelSelector(showPanelSelector), m_caption(caption), m_scriptImages(NULL), m_dialogFont(NULL), m_dpi(96), m_dragging(false), m_dragSource(-1), m_dragInsert(-1), m_dragStartPoint{}, m_dragScrollDirection(0), m_messageFilterRegistered(false), m_ctrlFSmoke(false), m_ctrlFSmokePhase(0), m_ctrlFSmokeDefaultInvoked(false)
{
}

CScriptsToolbarCustomizeDlg::~CScriptsToolbarCustomizeDlg()
{
	UnregisterMessageFilter();
	if(m_dialogFont != NULL) ::DeleteObject(m_dialogFont);
}

BOOL CScriptsToolbarCustomizeDlg::PreTranslateMessage(MSG* message)
{
	if(message != NULL && message->message == WM_KEYDOWN && message->wParam == 'F' &&
		(::GetKeyState(VK_CONTROL) & 0x8000)) {
		FocusSearch();
		return TRUE;
	}
	return FALSE;
}

void CScriptsToolbarCustomizeDlg::UnregisterMessageFilter()
{
	if(!m_messageFilterRegistered) return;
	CMessageLoop* loop = _Module.GetMessageLoop();
	if(loop != NULL) loop->RemoveMessageFilter(this);
	m_messageFilterRegistered = false;
}

LRESULT CScriptsToolbarCustomizeDlg::OnInitDialog(UINT, WPARAM, LPARAM, BOOL&)
{
	::SetProp(m_hWnd, kSkipSystemDialogLocalizationProperty, reinterpret_cast<HANDLE>(1));
	if(CMessageLoop* loop = _Module.GetMessageLoop()) { loop->AddMessageFilter(this); m_messageFilterRegistered = true; }
	m_scriptImages = reinterpret_cast<HIMAGELIST>(::SendMessage(m_toolbar, TB_GETIMAGELIST, 0, 0));
	UpdateMetrics();
	FbeApplyRuntimeDialogLocalization(m_hWnd, IDD);
	if(!m_caption.IsEmpty()) SetWindowText(m_caption);
	m_availableList = GetDlgItem(IDC_SCRIPTS_TOOLBAR_AVAILABLE);
	m_currentList = GetDlgItem(IDC_SCRIPTS_TOOLBAR_CURRENT);
	m_panelList = GetDlgItem(IDC_SCRIPTS_TOOLBAR_PANEL);
	// Apply the same native listbox/scrollbar/client-edge treatment as the
	// rest of the FBE-owned dialogs.  Light and High Contrast stay system-led.
	ThemeManager::ApplyToWindow(m_hWnd);
	for(size_t index = 0; index < m_panels.size(); ++index) m_panelList.AddString(m_panels[index].name);
	if(m_panelList.GetCount() == 0) m_panelList.AddString(FbeLoadRuntimeStringByKey(L"fbe.scripts_toolbar_customize.main", L"Scripts"));
	if(!m_showPanelSelector) {
		::ShowWindow(GetDlgItem(IDC_SCRIPTS_TOOLBAR_PANEL_LABEL), SW_HIDE);
		::ShowWindow(GetDlgItem(IDC_SCRIPTS_TOOLBAR_PANEL), SW_HIDE);
		SetDlgItemText(IDC_SCRIPTS_TOOLBAR_AVAILABLE_LABEL, FbeLoadRuntimeStringByKey(L"fbe.toolbar_customize.available_commands", L"Available commands:"));
	}
	int selectedPanel = 0; for(size_t index = 0; index < m_panels.size(); ++index) if(m_panels[index].toolbar == m_toolbar) { selectedPanel = static_cast<int>(index); break; }
	m_panelList.SetCurSel(selectedPanel);
	::SetWindowSubclass(m_availableList, AvailableListSubclassProc, 1, reinterpret_cast<DWORD_PTR>(this));
	::SetWindowSubclass(m_currentList, CurrentListSubclassProc, 1, reinterpret_cast<DWORD_PTR>(this));
	RECT tipBounds = {};
	m_toolTip.Create(m_hWnd, tipBounds); m_toolTip.Activate(TRUE);
	m_toolTip.AddTool(m_availableList, LPSTR_TEXTCALLBACKW, NULL, 1);
	m_toolTip.AddTool(m_currentList, LPSTR_TEXTCALLBACKW, NULL, 2);
	CRect client;
	RestorePlacement();
	GetClientRect(client); LayoutControls(client.Width(), client.Height());
	RefreshLists();
	UpdateButtonState();
	m_ctrlFSmoke = RuntimeTests::IsScenario(L"scripts-toolbar-customize-ctrl-f-runtime");
	if(m_ctrlFSmoke) {
		CString previousDirectory, previousPath;
		CString firstHeader;
		int firstHeaderRow = -1;
		for(int row = 0; row < m_availableList.GetCount(); ++row) {
			const DWORD_PTR data = m_availableList.GetItemData(row);
			if(data == kGroupHeaderItem) {
				++g_ctrlFSmoke.groupHeaders;
				if(firstHeader.IsEmpty()) { m_availableList.GetText(row, firstHeader); firstHeaderRow = row; }
				g_ctrlFSmoke.groupHeadersShort = g_ctrlFSmoke.groupHeadersShort &&
					::SendMessage(m_availableList, LB_GETITEMHEIGHT, row, 0) < Scale((std::max)(28, m_settings.GetScriptIconSize() + 8));
				::SendMessage(m_availableList, LB_SETSEL, TRUE, row);
				ClearHeaderSelection();
				g_ctrlFSmoke.groupHeadersUnselectable = g_ctrlFSmoke.groupHeadersUnselectable &&
					::SendMessage(m_availableList, LB_GETSEL, row, 0) == 0;
				continue;
			}
			if(data == kSeparatorItem || data >= m_available.size()) continue;
			const ScriptsToolbarCommand& item = m_available[static_cast<size_t>(data)];
			if(item.command <= ID_SCRIPT_BASE || item.command >= ID_LAST_SCRIPT) continue;
			++g_ctrlFSmoke.catalogScriptCount;
			if(item.relativePath.IsEmpty()) { ++g_ctrlFSmoke.catalogMissingPaths; continue; }
			CString path(item.relativePath); path.Replace(L'/', L'\\');
			const int slash = path.ReverseFind(L'\\');
			const CString directory = slash < 0 ? CString() : path.Left(slash);
			const int dirOrder = previousDirectory.CompareNoCase(directory);
			if(!previousPath.IsEmpty() && (dirOrder > 0 || (dirOrder == 0 && previousPath.CompareNoCase(path) > 0)))
				g_ctrlFSmoke.catalogOrder = false;
			previousDirectory = directory; previousPath = path;
		}
		if(firstHeaderRow > 0 && firstHeaderRow + 1 < m_availableList.GetCount()) {
			m_availableList.SetTopIndex(firstHeaderRow);
			CRect headerRect; m_availableList.GetItemRect(firstHeaderRow, &headerRect);
			const LPARAM point = MAKELPARAM(headerRect.left + Scale(8), (headerRect.top + headerRect.bottom) / 2);
			::SendMessage(m_availableList, WM_LBUTTONDOWN, MK_LBUTTON, point);
			::SendMessage(m_availableList, WM_LBUTTONUP, 0, point);
			const bool clickIgnored = ::SendMessage(m_availableList, LB_GETSEL, firstHeaderRow, 0) == 0;
			::SendMessage(m_availableList, LB_SETSEL, FALSE, -1);
			::SendMessage(m_availableList, LB_SETCARETINDEX, firstHeaderRow - 1, FALSE);
			::SendMessage(m_availableList, LB_SETSEL, TRUE, firstHeaderRow - 1);
			::SendMessage(m_availableList, WM_KEYDOWN, VK_DOWN, 0);
			g_ctrlFSmoke.groupHeadersInput = clickIgnored &&
				::SendMessage(m_availableList, LB_GETSEL, firstHeaderRow, 0) == 0 &&
				::SendMessage(m_availableList, LB_GETCARETINDEX, 0, 0) == firstHeaderRow + 1 &&
				::SendMessage(m_availableList, LB_GETSEL, firstHeaderRow + 1, 0) > 0;
			::SendMessage(m_availableList, LB_SETSEL, FALSE, -1);
			m_availableFilterSelection.clear(); m_availableList.SetTopIndex(0);
		}
		if(!firstHeader.IsEmpty()) {
			SetDlgItemText(IDC_SCRIPTS_TOOLBAR_SEARCH, firstHeader);
			for(int row = 0; row + 1 < m_availableList.GetCount(); ++row)
				if(m_availableList.GetItemData(row) == kGroupHeaderItem && m_availableList.GetItemData(row + 1) < m_available.size())
					g_ctrlFSmoke.groupHeadersFilter = true;
			SetDlgItemText(IDC_SCRIPTS_TOOLBAR_SEARCH, L"");
		}
		::SetTimer(m_hWnd, kCtrlFSmokeTimer, 1, NULL);
	}
	return TRUE;
}

std::vector<int> CScriptsToolbarCustomizeDlg::GetSelectedRows(const CListBox& list) const
{
	std::vector<int> rows; const int count = list.GetCount();
	for(int i = 0; i < count; ++i) if(::SendMessage(list, LB_GETSEL, i, 0) > 0 &&
		(list.m_hWnd != m_availableList.m_hWnd || list.GetItemData(i) != kGroupHeaderItem)) rows.push_back(i);
	return rows;
}
std::vector<DWORD_PTR> CScriptsToolbarCustomizeDlg::GetSelectedItemData(const CListBox& list) const
{
	std::vector<DWORD_PTR> selection; const std::vector<int> rows = GetSelectedRows(list);
	for(size_t i = 0; i < rows.size(); ++i) selection.push_back(list.GetItemData(rows[i]));
	return selection;
}
void CScriptsToolbarCustomizeDlg::RestoreSelection(CListBox& list, const std::vector<DWORD_PTR>& selection, int topIndex)
{
	::SendMessage(list, LB_SETSEL, FALSE, -1);
	for(int i = 0; i < list.GetCount(); ++i)
		for(size_t j = 0; j < selection.size(); ++j) if(list.GetItemData(i) == selection[j]) { ::SendMessage(list, LB_SETSEL, TRUE, i); break; }
	if(list.m_hWnd != m_availableList.m_hWnd && list.GetSelCount() == 0 && !selection.empty()) list.SetCurSel(min(list.GetCount() - 1, max(0, topIndex)));
	if(list.GetCount() > 0) list.SetTopIndex(min(list.GetCount() - 1, max(0, topIndex)));
}
void CScriptsToolbarCustomizeDlg::ActivateList(CListBox& list)
{
	// Each list owns its selection. Repaint both when focus moves so the
	// inactive selection remains visible without looking like the active one.
	list.Invalidate();
	(list.m_hWnd == m_availableList.m_hWnd ? m_currentList : m_availableList).Invalidate();
	if(m_pinnedSeparatorHeight) m_availableList.RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_FRAME);
}
void CScriptsToolbarCustomizeDlg::PopulateAvailable(const std::vector<DWORD_PTR>* selected, bool redraw)
{
	if(selected != NULL) m_availableFilterSelection = *selected;
	CString search; GetDlgItemText(IDC_SCRIPTS_TOOLBAR_SEARCH, search); search.MakeLower();
	const int top = m_availableList.GetTopIndex(); const std::vector<DWORD_PTR> saved = selected != NULL ? *selected : GetSelectedItemData(m_availableList);
	if(redraw) ::SendMessage(m_availableList, WM_SETREDRAW, FALSE, 0);
	m_availableList.ResetContent();
	const CString separator = FbeLoadRuntimeStringByKey(L"fbe.scripts_toolbar_customize.separator", L"--- Separator ---");
	CString separatorProbe(separator); separatorProbe.MakeLower();
	if(search.IsEmpty() || separatorProbe.Find(search) >= 0) {
		const int row = m_availableList.AddString(separator);
		m_availableList.SetItemData(row, kSeparatorItem);
	}
	std::vector<size_t> ordered;
	for(size_t i = 0; i < m_available.size(); ++i) ordered.push_back(i);
	std::stable_sort(ordered.begin(), ordered.end(), [this](size_t left, size_t right) {
		auto directory = FBE_COVERAGE_LAMBDA(CString path) {
			path.Replace(L'/', L'\\');
			const int slash = path.ReverseFind(L'\\');
			return slash < 0 ? CString() : path.Left(slash);
		};
		const int byDirectory = directory(m_available[left].relativePath).CompareNoCase(directory(m_available[right].relativePath));
		if(byDirectory != 0) return byDirectory < 0;
		const int byPath = m_available[left].relativePath.CompareNoCase(m_available[right].relativePath);
		if(byPath != 0) return byPath < 0;
		const int byName = m_available[left].name.CompareNoCase(m_available[right].name);
		if(byName != 0) return byName < 0;
		const int exactPath = m_available[left].relativePath.Compare(m_available[right].relativePath);
		return exactPath != 0 ? exactPath < 0 : m_available[left].command < m_available[right].command;
	});
	CString lastDirectory;
	for(size_t orderedIndex = 0; orderedIndex < ordered.size(); ++orderedIndex) {
		const size_t i = ordered[orderedIndex];
		if(ToolbarContainsCommand(m_available[i].command)) continue;
		CString name(m_available[i].name); CString path(m_available[i].relativePath); CString probe(name + L"\n" + path); probe.MakeLower();
		if(!search.IsEmpty() && probe.Find(search) < 0) continue;
		if(m_showPanelSelector && !path.IsEmpty()) {
			path.Replace(L'/', L'\\'); const int slash = path.ReverseFind(L'\\');
			const CString directory = slash < 0 ? CString() : path.Left(slash);
			if(!directory.IsEmpty() && directory.CompareNoCase(lastDirectory) != 0) {
				CString absolute = m_settings.GetScriptsFolder();
				if(!absolute.IsEmpty() && absolute[absolute.GetLength()-1] != L'\\') absolute += L'\\';
				absolute += directory;
				WIN32_FIND_DATAW found = {}; HANDLE handle = ::FindFirstFileW(absolute, &found);
				if(handle != INVALID_HANDLE_VALUE) {
					::FindClose(handle);
					if(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
						CString title(found.cFileName); const int underscore = title.Find(L'_');
						bool numbered = underscore > 0;
						for(int c = 0; numbered && c < underscore; ++c) numbered = title[c] >= L'0' && title[c] <= L'9';
						if(numbered && underscore + 1 < title.GetLength()) title = title.Mid(underscore + 1);
						const int header = m_availableList.AddString(title);
						m_availableList.SetItemData(header, kGroupHeaderItem);
					}
				}
				lastDirectory = directory;
			}
		}
		const int row = m_availableList.AddString(DisplayName(i)); m_availableList.SetItemData(row, static_cast<DWORD_PTR>(i));
	}
	UpdateAvailableRowHeights();
	RestoreSelection(m_availableList, saved, top);
	UpdatePinnedSeparator();
	if(redraw) { ::SendMessage(m_availableList, WM_SETREDRAW, TRUE, 0); m_availableList.RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW); }
}

void CScriptsToolbarCustomizeDlg::UpdateAvailableRowHeights()
{
	if(!::IsWindow(m_availableList)) return;
	const int normal = RowHeight();
	for(int row = 0; row < m_availableList.GetCount(); ++row)
		::SendMessage(m_availableList, LB_SETITEMHEIGHT, row, m_availableList.GetItemData(row) == kGroupHeaderItem ? Scale(18) : normal);
	UpdatePinnedSeparator();
}

void CScriptsToolbarCustomizeDlg::UpdatePinnedSeparator()
{
	// The separator remains item zero for native list selection and keyboard
	// navigation. Reserve space above the scrolling client only while item
	// zero is offscreen. Each script then has exactly one clickable row.
	const int height = m_showPanelSelector && m_availableList.GetTopIndex() > 0 &&
		m_availableList.GetItemData(0) == kSeparatorItem ? RowHeight() : 0;
	if(height == m_pinnedSeparatorHeight) return;
	m_pinnedSeparatorHeight = height;
	m_availableList.SetWindowPos(NULL, 0, 0, 0, 0,
		SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
	m_availableList.RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME);
}

CRect CScriptsToolbarCustomizeDlg::PinnedSeparatorRect() const
{
	CRect client;
	m_availableList.GetClientRect(client);
	m_availableList.ClientToScreen(client);
	return CRect(client.left, client.top - m_pinnedSeparatorHeight, client.right, client.top);
}

void CScriptsToolbarCustomizeDlg::DrawPinnedSeparator(HDC dc)
{
	if(!dc || !m_pinnedSeparatorHeight) return;
	CRect bounds;
	m_availableList.GetWindowRect(bounds);
	CRect row = PinnedSeparatorRect();
	row.OffsetRect(-bounds.left, -bounds.top);
	DRAWITEMSTRUCT item = {};
	item.CtlType = ODT_LISTBOX;
	item.CtlID = IDC_SCRIPTS_TOOLBAR_AVAILABLE;
	item.itemState = m_availableList.GetSel(0) > 0 ? ODS_SELECTED : 0;
	item.hwndItem = m_availableList;
	item.hDC = dc;
	item.rcItem = row;
	const HGDIOBJ oldFont = ::SelectObject(dc, m_availableList.GetFont());
	DrawListItem(item);
	if(oldFont) ::SelectObject(dc, oldFont);
}

int CScriptsToolbarCustomizeDlg::RowHeight() const
{
	int iconWidth = 0, iconHeight = 0;
	if(!m_scriptImages || !::ImageList_GetIconSize(m_scriptImages, &iconWidth, &iconHeight))
		iconHeight = Scale(m_showPanelSelector ? m_settings.GetScriptIconSize() : m_settings.GetMainToolbarIconSize());
	return (std::max)(Scale(28), iconHeight + Scale(8));
}

void CScriptsToolbarCustomizeDlg::ClearHeaderSelection()
{
	for(int row = 0; row < m_availableList.GetCount(); ++row)
		if(m_availableList.GetItemData(row) == kGroupHeaderItem && ::SendMessage(m_availableList, LB_GETSEL, row, 0) > 0)
			::SendMessage(m_availableList, LB_SETSEL, FALSE, row);
}

CString CScriptsToolbarCustomizeDlg::DisplayName(size_t availableIndex) const
{
	if(availableIndex >= m_available.size()) return CString();
	const ScriptsToolbarCommand& item = m_available[availableIndex];
	if(item.relativePath.IsEmpty()) return item.name;
	int duplicates = 0;
	for(size_t index = 0; index < m_available.size(); ++index)
		if(m_available[index].name.CompareNoCase(item.name) == 0) ++duplicates;
	if(duplicates < 2) return item.name;
	// Titles need not be unique even inside a single directory.  Include the
	// filename as well so the user can distinguish such scripts before adding.
	return item.name + L" — " + item.relativePath;
}

void CScriptsToolbarCustomizeDlg::PopulateCurrent(const std::vector<DWORD_PTR>* selected, bool redraw, bool eraseBackground)
{
	const int top = m_currentList.GetTopIndex(); const std::vector<DWORD_PTR> saved = selected != NULL ? *selected : GetSelectedItemData(m_currentList);
	if(redraw) ::SendMessage(m_currentList, WM_SETREDRAW, FALSE, 0);
	m_currentList.ResetContent(); const std::vector<PortableToolbarItem>& items = CurrentItems();
	for(size_t i = 0; i < items.size(); ++i) {
		if(items[i].separator) {
			const int row = m_currentList.AddString(FbeLoadRuntimeStringByKey(L"fbe.scripts_toolbar_customize.separator", L"--- Separator ---"));
			m_currentList.SetItemData(row, static_cast<DWORD_PTR>(i));
			continue;
		}
		TBBUTTON button = {}; const bool known = CurrentItemButton(i, button);
		CString name;
		for(size_t j = 0; known && j < m_available.size(); ++j) if(m_available[j].command == button.idCommand) { name = DisplayName(j); break; }
		if(name.IsEmpty() && !items[i].scriptUid.IsEmpty()) name = ScriptToolbarItemText::UnavailableLabel(items[i], FbeLoadRuntimeStringByKey(
			L"fbe.scripts_toolbar_customize.unavailable_script", L"Unavailable script"));
		if(name.IsEmpty()) name.Format(FbeLoadRuntimeStringByKey(
			L"fbe.scripts_toolbar_customize.unknown_command", L"Command %d"), items[i].command);
		const int row = m_currentList.AddString(name); m_currentList.SetItemData(row, static_cast<DWORD_PTR>(i));
	}
	RestoreSelection(m_currentList, saved, top);
	if(redraw) { ::SendMessage(m_currentList, WM_SETREDRAW, TRUE, 0); m_currentList.RedrawWindow(NULL, NULL, RDW_INVALIDATE | (eraseBackground ? RDW_ERASE : 0) | RDW_UPDATENOW); }
}
void CScriptsToolbarCustomizeDlg::RefreshLists(const std::vector<DWORD_PTR>* availableSelection, const std::vector<DWORD_PTR>* currentSelection)
{
	::SendMessage(m_availableList, WM_SETREDRAW, FALSE, 0); ::SendMessage(m_currentList, WM_SETREDRAW, FALSE, 0);
	PopulateAvailable(availableSelection, false); PopulateCurrent(currentSelection, false);
	::SendMessage(m_availableList, WM_SETREDRAW, TRUE, 0); ::SendMessage(m_currentList, WM_SETREDRAW, TRUE, 0);
	m_availableList.RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
	m_currentList.RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
}

bool CScriptsToolbarCustomizeDlg::ToolbarContainsCommand(int command) const
{
	const std::vector<PortableToolbarItem>& items = CurrentItems();
	for(size_t index = 0; index < items.size(); ++index)
		if(!items[index].separator && items[index].command == command) return true;
	return false;
}

int CScriptsToolbarCustomizeDlg::SelectedAvailableCommand() const
{
	const int row = m_availableList.GetCurSel(); if(row < 0) return 0;
	const DWORD_PTR item = m_availableList.GetItemData(row);
	if(item == kSeparatorItem) return -1;
	return item < m_available.size() ? m_available[item].command : 0;
}

LRESULT CScriptsToolbarCustomizeDlg::OnSearchChanged(WORD, WORD, HWND, BOOL&) {
	if(m_availableFilterSelection.empty()) m_availableFilterSelection = GetSelectedItemData(m_availableList);
	const std::vector<DWORD_PTR> selection = m_availableFilterSelection;
	PopulateAvailable(&selection); UpdateButtonState(); return 0;
}
LRESULT CScriptsToolbarCustomizeDlg::OnPanelChanged(WORD, WORD, HWND, BOOL&) { const int index = m_panelList.GetCurSel(); if(index >= 0 && index < static_cast<int>(m_panels.size())) { m_availableFilterSelection = GetSelectedItemData(m_availableList); m_toolbar = m_panels[index].toolbar; std::vector<DWORD_PTR> empty; RefreshLists(NULL, &empty); UpdateButtonState(); } return 0; }
LRESULT CScriptsToolbarCustomizeDlg::OnSelectionChanged(WORD, WORD id, HWND, BOOL&) { if(id == IDC_SCRIPTS_TOOLBAR_AVAILABLE) { ClearHeaderSelection(); m_availableFilterSelection = GetSelectedItemData(m_availableList); } UpdateButtonState(); return 0; }
LRESULT CScriptsToolbarCustomizeDlg::OnToolTipText(int, LPNMHDR hdr, BOOL& bHandled)
{
	LPNMTTDISPINFO info = reinterpret_cast<LPNMTTDISPINFO>(hdr);
	POINT point = {}; ::GetCursorPos(&point);
	CListBox list = info->hdr.idFrom == 1 ? m_availableList : m_currentList;
	list.ScreenToClient(&point); BOOL outside = FALSE; const int row = list.ItemFromPoint(point, outside);
	if(outside || row < 0) { bHandled = FALSE; return 0; }
	m_toolTipText.Empty();
	if(info->hdr.idFrom == 1) {
		const DWORD_PTR item = m_availableList.GetItemData(row);
		if(item == kSeparatorItem) m_toolTipText = FbeLoadRuntimeStringByKey(L"fbe.scripts_toolbar_customize.separator", L"--- Separator ---");
		else if(item < m_available.size()) { m_toolTipText = m_available[item].name; if(!m_available[item].relativePath.IsEmpty()) m_toolTipText += L"\n" + m_available[item].relativePath; }
	} else {
		const size_t itemIndex = static_cast<size_t>(m_currentList.GetItemData(row)); TBBUTTON button = {};
		if(itemIndex < CurrentItems().size() && CurrentItems()[itemIndex].separator) m_toolTipText = FbeLoadRuntimeStringByKey(L"fbe.scripts_toolbar_customize.separator", L"--- Separator ---");
		else if(CurrentItemButton(itemIndex, button)) {
			for(size_t i = 0; i < m_available.size(); ++i)
				if(m_available[i].command == button.idCommand) { m_toolTipText = m_available[i].name; if(!m_available[i].relativePath.IsEmpty()) m_toolTipText += L"\n" + m_available[i].relativePath; break; }
		} else if(itemIndex < CurrentItems().size() && !CurrentItems()[itemIndex].scriptUid.IsEmpty())
			m_toolTipText = ScriptToolbarItemText::UnavailableDetails(CurrentItems()[itemIndex], FbeLoadRuntimeStringByKey(L"fbe.scripts_toolbar_customize.unavailable_script", L"Unavailable script"));
	}
	if(m_toolTipText.IsEmpty()) { bHandled = FALSE; return 0; }
	info->lpszText = const_cast<LPWSTR>(static_cast<LPCWSTR>(m_toolTipText));
	return 0;
}
LRESULT CScriptsToolbarCustomizeDlg::OnAdd(WORD, WORD, HWND, BOOL&)
{
	const std::vector<int> rows = GetSelectedRows(m_availableList); if(rows.empty()) return 0;
	const std::vector<PortableToolbarItem> previous = CurrentItems(); std::vector<DWORD_PTR> currentSelection;
	const std::vector<int> selectedCurrent = GetSelectedRows(m_currentList);
	size_t insert = selectedCurrent.empty() ? CurrentItems().size() : static_cast<size_t>(m_currentList.GetItemData(selectedCurrent.front()));
	if(insert > CurrentItems().size()) insert = CurrentItems().size();
	for(size_t rowIndex = 0; rowIndex < rows.size(); ++rowIndex) {
		const DWORD_PTR item = m_availableList.GetItemData(rows[rowIndex]);
		if(item == kSeparatorItem) { PortableToolbarItem separator = {}; separator.separator = true; separator.width = 8; CurrentItems().insert(CurrentItems().begin() + insert, separator); currentSelection.push_back(insert++); continue; }
		if(item >= m_available.size() || ToolbarContainsCommand(m_available[item].command)) continue;
		PortableToolbarItem command = {}; command.command = m_available[item].command;
		command.relativePath = m_available[item].relativePath;
		CurrentItems().insert(CurrentItems().begin() + insert, command); currentSelection.push_back(insert++);
	}
	if(!currentSelection.empty() && CommitCurrentItems(previous)) { std::vector<DWORD_PTR> empty; RefreshLists(&empty, &currentSelection); UpdateButtonState(); }
	return 0;
}
LRESULT CScriptsToolbarCustomizeDlg::OnRemove(WORD, WORD, HWND, BOOL&)
{
	std::vector<int> rows = GetSelectedRows(m_currentList); if(rows.empty()) return 0;
	const std::vector<PortableToolbarItem> previous = CurrentItems();
	std::vector<DWORD_PTR> availableSelection;
	DWORD_PTR firstScript = static_cast<DWORD_PTR>(LB_ERR);
	for(int row : rows) {
		const size_t itemIndex = static_cast<size_t>(m_currentList.GetItemData(row));
		if(itemIndex >= CurrentItems().size()) continue;
		const auto& removed = CurrentItems()[itemIndex];
		if(removed.separator) { availableSelection.push_back(kSeparatorItem); continue; }
		CString path = removed.relativePath;
		path.Replace(L'\\', L'/');
		if(path.IsEmpty()) {
			// Older layouts and built-in commands can carry only a command ID.
			const auto known = std::find_if(m_available.begin(), m_available.end(),
				[&](const ScriptsToolbarCommand& command) { return command.command == removed.command; });
			if(known == m_available.end()) continue;
			path = known->relativePath;
			path.Replace(L'\\', L'/');
			if(path.IsEmpty()) { availableSelection.push_back(static_cast<DWORD_PTR>(known - m_available.begin())); continue; }
		}
		for(size_t i = 0; i < m_available.size(); ++i) {
			CString candidate = m_available[i].relativePath;
			candidate.Replace(L'\\', L'/');
			if(candidate.CompareNoCase(path) != 0) continue;
			availableSelection.push_back(i);
			if(firstScript == static_cast<DWORD_PTR>(LB_ERR)) firstScript = i;
			break;
		}
	}
	for(std::vector<int>::reverse_iterator it = rows.rbegin(); it != rows.rend(); ++it) CurrentItems().erase(CurrentItems().begin() + static_cast<int>(m_currentList.GetItemData(*it)));
	if(!CommitCurrentItems(previous)) return 0;
	const std::vector<DWORD_PTR> empty;
	RefreshLists(&availableSelection, &empty);
	if(firstScript != static_cast<DWORD_PTR>(LB_ERR)) {
		auto findRow = [&]() {
			for(int row = 0; row < m_availableList.GetCount(); ++row)
				if(m_availableList.GetItemData(row) == firstScript) return row;
			return LB_ERR;
		};
		int row = findRow();
		if(row == LB_ERR && GetDlgItem(IDC_SCRIPTS_TOOLBAR_SEARCH).GetWindowTextLength() > 0) {
			SetDlgItemText(IDC_SCRIPTS_TOOLBAR_SEARCH, L"");
			row = findRow();
		}
		if(row != LB_ERR) m_availableList.SendMessage(LB_SETCARETINDEX, row, FALSE);
	}
	UpdateButtonState();
	return 0;
}
int CScriptsToolbarCustomizeDlg::CurrentPanelIndex() const
{
	const int index = m_panelList.GetCurSel(); return index >= 0 && index < static_cast<int>(m_panels.size()) ? index : 0;
}
std::vector<PortableToolbarItem>& CScriptsToolbarCustomizeDlg::CurrentItems() { return m_panels[CurrentPanelIndex()].items; }
const std::vector<PortableToolbarItem>& CScriptsToolbarCustomizeDlg::CurrentItems() const { return m_panels[CurrentPanelIndex()].items; }
bool CScriptsToolbarCustomizeDlg::CurrentItemButton(size_t index, TBBUTTON& button) const
{
	if(index >= CurrentItems().size() || CurrentItems()[index].separator) return false;
	for(size_t available = 0; available < m_available.size(); ++available)
		if(m_available[available].command == CurrentItems()[index].command) { button = m_available[available].button; button.idCommand = m_available[available].command; return true; }
	return false;
}
bool CScriptsToolbarCustomizeDlg::ApplyCurrentItemsToRuntimeToolbar()
{
	const int panel = CurrentPanelIndex();
	if(panel < 0 || panel >= static_cast<int>(m_panels.size())) return false;
	// A hidden script toolbar has no HWND projection.  Its definition is still
	// editable and persistence is the transaction's first observable change.
	if(!::IsWindow(m_panels[panel].toolbar)) return true;
	m_toolbar = m_panels[panel].toolbar;
	return ToolbarLayoutAdapter::Apply(m_toolbar, CurrentItems(), ToolbarCatalog());
}

std::vector<TBBUTTON> CScriptsToolbarCustomizeDlg::ToolbarCatalog() const
{
	std::vector<TBBUTTON> catalog;
	for(size_t index = 0; index < m_available.size(); ++index) {
		TBBUTTON button = m_available[index].button;
		button.idCommand = m_available[index].command;
		catalog.push_back(button);
	}
	return catalog;
}
bool CScriptsToolbarCustomizeDlg::CommitCurrentItems(const std::vector<PortableToolbarItem>& previous)
{
	if(ApplyCurrentItemsToRuntimeToolbar() && (!m_saveItems || m_saveItems(m_panels[CurrentPanelIndex()].id, CurrentItems()))) return true;
	CurrentItems() = previous; ApplyCurrentItemsToRuntimeToolbar();
	U::MessageBox(m_hWnd, FbeLoadRuntimeStringByKey(L"fbe.script_toolbar_manager.save_failed", L"Failed to save toolbar settings."), FbeLoadRuntimeStringByKey(L"fbe.script_toolbar_manager.caption", L"FictionBook Editor"), MB_OK | MB_ICONERROR);
	return false;
}
bool CScriptsToolbarCustomizeDlg::MoveSelectedButtons(bool down)
{
	const int count = m_currentList.GetCount(); std::vector<unsigned char> selected(count, 0); const std::vector<int> rows = GetSelectedRows(m_currentList);
	if(rows.empty()) return false;
	for(size_t rowIndex = 0; rowIndex < rows.size(); ++rowIndex) selected[rows[rowIndex]] = 1;
	const std::vector<PortableToolbarItem> previous = CurrentItems(); std::vector<PortableToolbarItem> buttons = CurrentItems();
	bool moved = false;
	if(down) {
		for(int index = count - 2; index >= 0; --index) if(selected[index] && !selected[index + 1]) { std::swap(buttons[index], buttons[index + 1]); std::swap(selected[index], selected[index + 1]); moved = true; }
	} else {
		for(int upIndex = 1; upIndex < count; ++upIndex) if(selected[upIndex] && !selected[upIndex - 1]) { std::swap(buttons[upIndex], buttons[upIndex - 1]); std::swap(selected[upIndex], selected[upIndex - 1]); moved = true; }
	}
	if(!moved) return false;
	CurrentItems() = buttons; if(!CommitCurrentItems(previous)) return false; std::vector<DWORD_PTR> selection;
	for(int i = 0; i < count; ++i) if(selected[i]) selection.push_back(i);
	PopulateCurrent(&selection, true, false); return true;
}
LRESULT CScriptsToolbarCustomizeDlg::OnUp(WORD, WORD, HWND, BOOL&)
{
	MoveSelectedButtons(false); UpdateButtonState(); return 0;
}
LRESULT CScriptsToolbarCustomizeDlg::OnDown(WORD, WORD, HWND, BOOL&)
{
	MoveSelectedButtons(true); UpdateButtonState(); return 0;
}
LRESULT CScriptsToolbarCustomizeDlg::OnReset(WORD, WORD, HWND, BOOL&)
{
	const std::vector<PortableToolbarItem> previous = CurrentItems(); std::vector<PortableToolbarItem> target;
	// User-created panels intentionally reset to an empty definition.  Only the
	// stable main panel owns the legacy IDR_SCRIPTS default (ID_LAST_SCRIPT).
	if(m_panels[CurrentPanelIndex()].id == L"scripts-main" || m_panels[CurrentPanelIndex()].id == L"commands-main")
		for(int index = 0; index < m_defaults.GetSize(); ++index) { PortableToolbarItem item = {}; item.separator = (m_defaults[index].fsStyle & TBSTYLE_SEP) != 0; item.command = m_defaults[index].idCommand; item.width = item.separator ? 8 : 0; target.push_back(item); }
	bool unchanged = target.size() == previous.size();
	for(size_t index = 0; unchanged && index < target.size(); ++index)
		unchanged = target[index].separator == previous[index].separator && target[index].command == previous[index].command &&
			target[index].width == previous[index].width && target[index].relativePath == previous[index].relativePath && target[index].scriptUid == previous[index].scriptUid;
	if(unchanged) return 0;
	const bool clearUserPanel = m_panels[CurrentPanelIndex()].id != L"scripts-main" && m_panels[CurrentPanelIndex()].id != L"commands-main";
	const CString prompt = FbeLoadRuntimeStringByKey(clearUserPanel ? L"fbe.scripts_toolbar_customize.reset_clear_confirm" : L"fbe.scripts_toolbar_customize.reset_defaults_confirm",
		clearUserPanel ? L"Clear this toolbar?" : L"Restore the default toolbar buttons?");
	if(U::MessageBox(m_hWnd, prompt, FbeLoadRuntimeStringByKey(L"fbe.script_toolbar_manager.caption", L"FictionBook Editor"), MB_YESNO | MB_ICONWARNING) != IDYES) return 0;
	CurrentItems() = target;
	if(CommitCurrentItems(previous)) { RefreshLists(); UpdateButtonState(); } return 0;
}
void CScriptsToolbarCustomizeDlg::LayoutControls(int width, int height)
{
	const int gap = Scale(8), buttonWidth = Scale(88), buttonColumn = buttonWidth;
	const int labelWidth = Scale(52), controlHeight = Scale(24);
	const int top = Scale(64), bottom = Scale(42);
	const int listWidth = (width - buttonColumn - gap * 4) / 2;
	const int left = gap, buttonsLeft = left + listWidth + gap, right = buttonsLeft + buttonColumn + gap;
	const int listHeight = (std::max)(Scale(120), height - top - bottom);
	HDWP defer = ::BeginDeferWindowPos(14); const UINT flags = SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOREDRAW;
	defer = ::DeferWindowPos(defer, GetDlgItem(IDC_SCRIPTS_TOOLBAR_SEARCH_LABEL), NULL, left, gap, labelWidth, controlHeight, flags);
	defer = ::DeferWindowPos(defer, GetDlgItem(IDC_SCRIPTS_TOOLBAR_SEARCH), NULL, left + labelWidth, gap, listWidth - labelWidth, controlHeight, flags);
	if(m_showPanelSelector) {
		defer = ::DeferWindowPos(defer, GetDlgItem(IDC_SCRIPTS_TOOLBAR_PANEL_LABEL), NULL, right, gap, labelWidth, controlHeight, flags);
		defer = ::DeferWindowPos(defer, GetDlgItem(IDC_SCRIPTS_TOOLBAR_PANEL), NULL, right + labelWidth, gap, listWidth - labelWidth, controlHeight, flags);
	}
	defer = ::DeferWindowPos(defer, GetDlgItem(IDC_SCRIPTS_TOOLBAR_AVAILABLE_LABEL), NULL, left, Scale(38), listWidth, Scale(18), flags);
	defer = ::DeferWindowPos(defer, GetDlgItem(IDC_SCRIPTS_TOOLBAR_CURRENT_LABEL), NULL, right, Scale(38), listWidth, Scale(18), flags);
	defer = ::DeferWindowPos(defer, m_availableList, NULL, left, top, listWidth, listHeight, flags);
	defer = ::DeferWindowPos(defer, m_currentList, NULL, right, top, listWidth, listHeight, flags);
	defer = ::DeferWindowPos(defer, GetDlgItem(IDC_SCRIPTS_TOOLBAR_ADD), NULL, buttonsLeft, top + Scale(24), buttonWidth, Scale(25), flags);
	defer = ::DeferWindowPos(defer, GetDlgItem(IDC_SCRIPTS_TOOLBAR_REMOVE), NULL, buttonsLeft, top + Scale(56), buttonWidth, Scale(25), flags);
	defer = ::DeferWindowPos(defer, GetDlgItem(IDC_SCRIPTS_TOOLBAR_UP), NULL, buttonsLeft, top + Scale(112), buttonWidth, Scale(25), flags);
	defer = ::DeferWindowPos(defer, GetDlgItem(IDC_SCRIPTS_TOOLBAR_DOWN), NULL, buttonsLeft, top + Scale(144), buttonWidth, Scale(25), flags);
	defer = ::DeferWindowPos(defer, GetDlgItem(IDC_SCRIPTS_TOOLBAR_RESET), NULL, buttonsLeft, top + Scale(216), buttonWidth, Scale(26), flags);
	defer = ::DeferWindowPos(defer, GetDlgItem(IDCANCEL), NULL, width - gap - buttonWidth, height - bottom + gap, buttonWidth, Scale(26), flags);
	if(defer != NULL) ::EndDeferWindowPos(defer);
	if(m_availableList.IsWindow()) UpdatePinnedSeparator();
	RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}
LRESULT CScriptsToolbarCustomizeDlg::OnSize(UINT, WPARAM, LPARAM lParam, BOOL&) { LayoutControls(LOWORD(lParam), HIWORD(lParam)); return 0; }
LRESULT CScriptsToolbarCustomizeDlg::OnGetMinMaxInfo(UINT, WPARAM, LPARAM lParam, BOOL&)
{
	MINMAXINFO* info = reinterpret_cast<MINMAXINFO*>(lParam);
	info->ptMinTrackSize.x = m_minimumSize.cx;
	info->ptMinTrackSize.y = m_minimumSize.cy;
	return 0;
}
void CScriptsToolbarCustomizeDlg::RestorePlacement()
{
	WINDOWPLACEMENT placement = {}; placement.length = sizeof(placement);
	HMONITOR monitor = NULL;
	if(m_settings.GetScriptsToolbarCustomizePlacement(placement))
	{
		placement.showCmd = SW_SHOWNORMAL;
		monitor = ::MonitorFromRect(&placement.rcNormalPosition, MONITOR_DEFAULTTONULL);
	}
	if(monitor == NULL) monitor = ::MonitorFromWindow(GetParent() != NULL ? static_cast<HWND>(GetParent()) : m_hWnd, MONITOR_DEFAULTTONEAREST);
	MONITORINFO info = {}; info.cbSize = sizeof(info);
	if(monitor == NULL || !::GetMonitorInfo(monitor, &info)) { CenterWindow(GetParent()); return; }
	const CSize logical = m_settings.GetScriptsToolbarCustomizeSize();
	const UINT targetDpi = DpiForTargetMonitor(monitor, UiMetrics::DpiForWindow(m_hWnd));
	const CRect work(info.rcWork);
	const int logicalWidth = (std::max)(1, static_cast<int>(logical.cx));
	const int logicalHeight = (std::max)(1, static_cast<int>(logical.cy));
	const int width = (std::min)(UiMetrics::ScaleForDpi(logicalWidth, targetDpi), static_cast<int>(work.Width()));
	const int height = (std::min)(UiMetrics::ScaleForDpi(logicalHeight, targetDpi), static_cast<int>(work.Height()));
	int left = work.left + (work.Width() - width) / 2, top = work.top + (work.Height() - height) / 2;
	if(placement.rcNormalPosition.right > placement.rcNormalPosition.left && placement.rcNormalPosition.bottom > placement.rcNormalPosition.top) {
		left = (std::max)(work.left, (std::min)(placement.rcNormalPosition.left, work.right - width));
		top = (std::max)(work.top, (std::min)(placement.rcNormalPosition.top, work.bottom - height));
	}
	SetWindowPos(NULL, left, top, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
}
void CScriptsToolbarCustomizeDlg::SavePlacement()
{
	WINDOWPLACEMENT placement = {}; placement.length = sizeof(placement); GetWindowPlacement(&placement);
	placement.showCmd = SW_SHOWNORMAL; placement.flags = 0;
	const CRect rect(placement.rcNormalPosition); const int scale96 = max(1, Scale(96));
	m_settings.SetScriptsToolbarCustomizeSize(CSize(MulDiv(rect.Width(), 96, scale96), MulDiv(rect.Height(), 96, scale96)));
	m_settings.SetScriptsToolbarCustomizePlacement(placement, true);
}
void CScriptsToolbarCustomizeDlg::UpdateMetrics()
{
	m_dpi = UiMetrics::DpiForWindow(m_hWnd);
	if(m_dialogFont != NULL) ::DeleteObject(m_dialogFont);
	m_dialogFont = UiMetrics::CreateDialogFontForDpi(m_dpi);
	const WPARAM font = reinterpret_cast<WPARAM>(m_dialogFont != NULL ? m_dialogFont : ::GetStockObject(DEFAULT_GUI_FONT));
	::SendMessage(m_hWnd, WM_SETFONT, font, TRUE);
	const UINT controls[] = { IDC_SCRIPTS_TOOLBAR_SEARCH_LABEL, IDC_SCRIPTS_TOOLBAR_SEARCH, IDC_SCRIPTS_TOOLBAR_PANEL_LABEL, IDC_SCRIPTS_TOOLBAR_PANEL, IDC_SCRIPTS_TOOLBAR_AVAILABLE_LABEL,
		IDC_SCRIPTS_TOOLBAR_CURRENT_LABEL, IDC_SCRIPTS_TOOLBAR_AVAILABLE, IDC_SCRIPTS_TOOLBAR_CURRENT, IDC_SCRIPTS_TOOLBAR_ADD,
		IDC_SCRIPTS_TOOLBAR_REMOVE, IDC_SCRIPTS_TOOLBAR_UP, IDC_SCRIPTS_TOOLBAR_DOWN, IDC_SCRIPTS_TOOLBAR_RESET, IDCANCEL };
	for(int i = 0; i < _countof(controls); ++i) ::SendMessage(GetDlgItem(controls[i]), WM_SETFONT, font, TRUE);
	::SendMessage(GetDlgItem(IDC_SCRIPTS_TOOLBAR_CURRENT), LB_SETITEMHEIGHT, 0, RowHeight());
	UpdateAvailableRowHeights();
	m_minimumSize = CSize(Scale(560), Scale(330));
}
int CScriptsToolbarCustomizeDlg::Scale(int px) const { return UiMetrics::ScaleForDpi(px, m_dpi); }
void CScriptsToolbarCustomizeDlg::UpdateButtonState()
{
	const std::vector<int> available = GetSelectedRows(m_availableList), current = GetSelectedRows(m_currentList);
	bool canUp = false, canDown = false; const int count = m_currentList.GetCount();
	std::vector<bool> selected(count, false); for(size_t i = 0; i < current.size(); ++i) selected[current[i]] = true;
	for(int i = 0; i < count; ++i) if(selected[i]) { if(i > 0 && !selected[i - 1]) canUp = true; if(i + 1 < count && !selected[i + 1]) canDown = true; }
	GetDlgItem(IDC_SCRIPTS_TOOLBAR_ADD).EnableWindow(!available.empty());
	GetDlgItem(IDC_SCRIPTS_TOOLBAR_REMOVE).EnableWindow(!current.empty());
	GetDlgItem(IDC_SCRIPTS_TOOLBAR_UP).EnableWindow(canUp);
	GetDlgItem(IDC_SCRIPTS_TOOLBAR_DOWN).EnableWindow(canDown);
}
void CScriptsToolbarCustomizeDlg::DrawListItem(const DRAWITEMSTRUCT& item)
{
	if(item.itemID == static_cast<UINT>(-1)) return;
	const int savedDc = ::SaveDC(item.hDC); ::IntersectClipRect(item.hDC, item.rcItem.left, item.rcItem.top, item.rcItem.right, item.rcItem.bottom);
	const bool available = item.CtlID == IDC_SCRIPTS_TOOLBAR_AVAILABLE;
	CDCHandle dc(item.hDC); CRect rect(item.rcItem);
	const DWORD_PTR data = ::SendMessage(item.hwndItem, LB_GETITEMDATA, item.itemID, 0);
	const bool groupHeader = available && data == kGroupHeaderItem;
	const bool selected = !groupHeader && (item.itemState & ODS_SELECTED) != 0;
	const bool activeSelection = selected && ::GetFocus() == item.hwndItem;
	const bool disabled = (item.itemState & ODS_DISABLED) != 0 || ::IsWindowEnabled(item.hwndItem) == FALSE;
	const bool themed = ThemeManager::IsDark() && !ThemeManager::IsHighContrast();
	// Keep owner-drawn rows on the same ControlColor surface as the listbox's
	// unused area, so a short list does not split into two Dark backgrounds.
	const COLORREF background = themed ? (activeSelection ? ThemeManager::SelectionBackgroundColor() : ThemeManager::ControlColor()) :
		::GetSysColor(activeSelection ? COLOR_HIGHLIGHT : COLOR_WINDOW);
	const COLORREF textColor = themed ? (disabled ? ThemeManager::DisabledTextColor() :
		(activeSelection ? ThemeManager::SelectionTextColor() : ThemeManager::TextColor())) :
		::GetSysColor(disabled ? COLOR_GRAYTEXT : (activeSelection ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT));
	dc.FillSolidRect(rect, background);
	if(selected && !activeSelection) {
		RECT outline = item.rcItem;
		::InflateRect(&outline, -Scale(1), -Scale(1));
		HBRUSH brush = ::CreateSolidBrush(themed ? ThemeManager::FocusColor() : ::GetSysColor(COLOR_HIGHLIGHT));
		if(brush) {
			for(int edge = 0; edge < Scale(1) && outline.right > outline.left && outline.bottom > outline.top; ++edge) {
				::FrameRect(item.hDC, &outline, brush); ::InflateRect(&outline, -1, -1);
			}
			::DeleteObject(brush);
		}
	}
	dc.SetTextColor(textColor);
	dc.SetBkMode(TRANSPARENT);
	const int textLength = static_cast<int>(::SendMessage(item.hwndItem, LB_GETTEXTLEN, item.itemID, 0));
	CString text; LPWSTR textBuffer = text.GetBuffer(textLength); ::SendMessage(item.hwndItem, LB_GETTEXT, item.itemID, reinterpret_cast<LPARAM>(textBuffer)); text.ReleaseBuffer();
	if(groupHeader) {
		const COLORREF muted = themed ? ThemeManager::DisabledTextColor() : ::GetSysColor(COLOR_GRAYTEXT);
		dc.SetTextColor(muted);
		CRect label(rect); label.left += Scale(8); label.right -= Scale(8);
		SIZE extent = {}; ::GetTextExtentPoint32W(item.hDC, text, text.GetLength(), &extent);
		const int textWidth = (std::min)(static_cast<int>(extent.cx), (std::max)(0, label.Width() - Scale(24)));
		CRect textRect(label); textRect.left = label.right - textWidth;
		dc.DrawText(text, -1, textRect, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_END_ELLIPSIS | DT_NOPREFIX);
		const int lineRight = textRect.left - Scale(8);
		if(lineRight > label.left) dc.FillSolidRect(label.left, (label.top + label.bottom) / 2, lineRight - label.left, Scale(1), muted);
		::RestoreDC(item.hDC, savedDc); return;
	}
	const bool separator = (available && data == kSeparatorItem) ||
		(!available && data < CurrentItems().size() && CurrentItems()[static_cast<size_t>(data)].separator);
	TBBUTTON button = {}; bool drawIcon = false;
	if(available && data != kSeparatorItem && data < m_available.size()) { button = m_available[data].button; drawIcon = button.iBitmap >= 0; }
	if(!available && CurrentItemButton(static_cast<size_t>(data), button)) drawIcon = button.iBitmap >= 0;
	const int leftPadding = Scale(8), iconGap = Scale(8), rightPadding = Scale(8);
	int iconArea = Scale(20);
	if(drawIcon && m_scriptImages != NULL && !separator)
	{
		int iconWidth = 0, iconHeight = 0;
		if(::ImageList_GetIconSize(m_scriptImages, &iconWidth, &iconHeight))
		{
			// Preserve native image-list pixels: small legacy images gain breathing
			// room from the row, instead of being aggressively stretched.
			iconArea = (std::max)(iconArea, iconWidth);
			const int iconX = rect.left + leftPadding + (iconArea - iconWidth) / 2;
			const int iconY = rect.top + (rect.Height() - iconHeight) / 2;
			ImageList_Draw(m_scriptImages, button.iBitmap, item.hDC, iconX, iconY, ILD_TRANSPARENT);
		}
	}
	rect.left += leftPadding;
	rect.right -= rightPadding;
	if(!separator) rect.left += iconArea + iconGap;
	dc.DrawText(text, -1, rect, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX | (separator ? DT_CENTER : 0));
	DrawDragIndicator(item);
	::RestoreDC(item.hDC, savedDc);
}
void CScriptsToolbarCustomizeDlg::DrawDragIndicator(const DRAWITEMSTRUCT& item)
{
	if(!m_dragging || item.CtlID != IDC_SCRIPTS_TOOLBAR_CURRENT) return;
	const int count = m_currentList.GetCount();
	if(m_dragInsert != static_cast<int>(item.itemID) && !(m_dragInsert == count && item.itemID + 1 == static_cast<UINT>(count))) return;
	const int y = m_dragInsert == count ? item.rcItem.bottom - Scale(2) : item.rcItem.top;
	const COLORREF indicator = ThemeManager::IsDark() && !ThemeManager::IsHighContrast() ?
		ThemeManager::SelectionBackgroundColor() : ::GetSysColor(COLOR_HIGHLIGHT);
	CDCHandle(item.hDC).FillSolidRect(item.rcItem.left, y, item.rcItem.right - item.rcItem.left, Scale(2), indicator);
}
void CScriptsToolbarCustomizeDlg::UpdateDragInsert(POINT point)
{
	CRect client; m_currentList.GetClientRect(client); const int count = m_currentList.GetCount();
	int insert = 0;
	if(point.y >= client.bottom) insert = count;
	else if(point.y > 0) {
		BOOL outside = FALSE; const int item = m_currentList.ItemFromPoint(point, outside);
		if(!outside && item >= 0) { CRect rect; m_currentList.GetItemRect(item, &rect); insert = point.y < (rect.top + rect.bottom) / 2 ? item : item + 1; }
		else if(count > 0) { CRect last; m_currentList.GetItemRect(count - 1, &last); if(point.y >= last.bottom) insert = count; }
	}
	if(insert != m_dragInsert) { InvalidateDragIndicator(m_dragInsert); m_dragInsert = insert; InvalidateDragIndicator(m_dragInsert); }
	UpdateDragScroll(point);
}
void CScriptsToolbarCustomizeDlg::InvalidateDragIndicator(int insert)
{
	const int count = m_currentList.GetCount();
	if(insert < 0 || count == 0 || insert > count) return;
	CRect row; if(m_currentList.GetItemRect(insert == count ? count - 1 : insert, &row) == LB_ERR) return;
	const int y = insert == count ? row.bottom - Scale(2) : row.top;
	CRect strip(row.left, y - Scale(1), row.right, y + Scale(3));
	::InvalidateRect(m_currentList, &strip, FALSE);
}
void CScriptsToolbarCustomizeDlg::UpdateDragScroll(POINT point)
{
	CRect client; m_currentList.GetClientRect(client); const int edge = Scale(18);
	const int direction = point.y < edge ? -1 : (point.y >= client.bottom - edge ? 1 : 0);
	if(direction == m_dragScrollDirection) return;
	m_dragScrollDirection = direction;
	if(direction == 0) m_currentList.KillTimer(1); else m_currentList.SetTimer(1, 80);
}
void CScriptsToolbarCustomizeDlg::FinishDrag(bool commit, POINT point)
{
	if(!m_dragging) return;
	m_currentList.KillTimer(1); m_dragScrollDirection = 0;
	CRect client; m_currentList.GetClientRect(client);
	if(commit && client.PtInRect(point) && m_dragSource >= 0 && m_dragInsert >= 0) {
		std::vector<DWORD_PTR> selection; if(MoveDraggedButtons(m_dragInsert, selection)) PopulateCurrent(&selection, true, false);
		UpdateButtonState();
	}
	InvalidateDragIndicator(m_dragInsert); m_dragging = false; m_dragSource = m_dragInsert = -1; m_dragRows.clear();
	if(::GetCapture() == m_currentList) ::ReleaseCapture();
}
void CScriptsToolbarCustomizeDlg::FinishAvailableDrag(bool commit, POINT point)
{
	if(!m_dragging || !m_dragFromAvailable) return;
	m_currentList.KillTimer(1); m_dragScrollDirection = 0;
	CRect client; m_currentList.GetClientRect(client);
	if(commit && client.PtInRect(point) && m_dragInsert >= 0) {
		::SendMessage(m_currentList, LB_SETSEL, FALSE, -1);
		if(m_dragInsert < m_currentList.GetCount()) ::SendMessage(m_currentList, LB_SETSEL, TRUE, m_dragInsert);
		BOOL handled = FALSE; OnAdd(0, 0, m_availableList, handled);
	}
	InvalidateDragIndicator(m_dragInsert); m_dragging = false; m_dragFromAvailable = false; m_dragSource = m_dragInsert = -1; m_dragRows.clear();
	UpdateButtonState();
	if(::GetCapture() == m_availableList) ::ReleaseCapture();
}
bool CScriptsToolbarCustomizeDlg::MoveDraggedButtons(int insert, std::vector<DWORD_PTR>& selection)
{
	const int count = m_currentList.GetCount(); if(m_dragRows.empty() || insert < 0 || insert > count) return false;
	std::vector<bool> selected(count, false); for(size_t i = 0; i < m_dragRows.size(); ++i) selected[m_dragRows[i]] = true;
	const std::vector<PortableToolbarItem> original = CurrentItems(); std::vector<PortableToolbarItem> moved;
	int destination = insert; for(int i = 0; i < insert; ++i) if(selected[i]) --destination;
	std::vector<PortableToolbarItem> reordered; reordered.reserve(count);
	for(int i = 0; i < count; ++i) if(selected[i]) moved.push_back(original[i]); else reordered.push_back(original[i]);
	destination = max(0, min(destination, static_cast<int>(reordered.size())));
	reordered.insert(reordered.begin() + destination, moved.begin(), moved.end());
	bool changed = false;
	for(int i = 0; i < count; ++i) if(reordered[i].separator != original[i].separator || reordered[i].command != original[i].command || reordered[i].width != original[i].width || reordered[i].scriptUid != original[i].scriptUid) { changed = true; break; }
	if(!changed) return false;
	CurrentItems() = reordered; if(!CommitCurrentItems(original)) return false; for(size_t i = 0; i < moved.size(); ++i) selection.push_back(destination + static_cast<int>(i));
	return true;
}
LRESULT CALLBACK CScriptsToolbarCustomizeDlg::CurrentListSubclassProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR reference)
{
	CScriptsToolbarCustomizeDlg* dialog = reinterpret_cast<CScriptsToolbarCustomizeDlg*>(reference);
	if(dialog == NULL) return ::DefSubclassProc(window, message, wParam, lParam);
	CListBox list(window);
	switch(message)
	{
	case WM_NCLBUTTONDOWN:
		// Native scrollbar tracking must not inherit a stale row drag candidate.
		dialog->m_dragSource = -1;
		break;
	case WM_LBUTTONDOWN:
		{
			dialog->ActivateList(list);
			POINT point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) }; BOOL outside = FALSE; const int row = list.ItemFromPoint(point, outside);
			dialog->m_dragSource = outside ? -1 : row; dialog->m_dragStartPoint = point; dialog->m_dragInsert = -1;
			dialog->m_dragRows = outside ? std::vector<int>() : dialog->GetSelectedRows(list);
			if(!outside && std::find(dialog->m_dragRows.begin(), dialog->m_dragRows.end(), row) == dialog->m_dragRows.end()) { dialog->m_dragRows.clear(); dialog->m_dragRows.push_back(row); }
		}
		break;
	case WM_SETFOCUS:
		dialog->ActivateList(list);
		break;
	case WM_KILLFOCUS:
		list.Invalidate();
		break;
	case WM_MOUSEMOVE:
		if(!(wParam & MK_LBUTTON) && !dialog->m_dragging) dialog->m_dragSource = -1;
		if((wParam & MK_LBUTTON) && dialog->m_dragSource >= 0 && !dialog->m_dragging)
		{
			const int threshold = max(2, ::GetSystemMetrics(SM_CXDRAG));
			if(abs(GET_X_LPARAM(lParam) - dialog->m_dragStartPoint.x) >= threshold || abs(GET_Y_LPARAM(lParam) - dialog->m_dragStartPoint.y) >= threshold)
			{
				dialog->m_dragging = true; ::SetCapture(window); dialog->UpdateDragInsert(POINT{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) });
				return 0;
			}
		}
		if(dialog->m_dragging) { dialog->UpdateDragInsert(POINT{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) }); return 0; }
		break;
	case WM_LBUTTONUP:
		if(dialog->m_dragging) { dialog->FinishDrag(true, POINT{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) }); return 0; }
		dialog->m_dragSource = -1;
		break;
	case WM_KEYDOWN:
		if(wParam == 'F' && (::GetKeyState(VK_CONTROL) & 0x8000)) { dialog->FocusSearch(); return 0; }
		if(wParam == 'A' && (::GetKeyState(VK_CONTROL) & 0x8000)) { ::SendMessage(window, LB_SETSEL, TRUE, -1); dialog->UpdateButtonState(); return 0; }
		if((wParam == VK_UP || wParam == VK_DOWN) && (::GetKeyState(VK_CONTROL) & 0x8000)) { dialog->MoveSelectedButtons(wParam == VK_DOWN); dialog->UpdateButtonState(); return 0; }
		if(wParam == VK_DELETE) { BOOL handled = FALSE; dialog->OnRemove(0, 0, window, handled); return 0; }
		if(wParam == VK_ESCAPE && dialog->m_dragging) { POINT point = {}; dialog->FinishDrag(false, point); return 0; }
		break;
	case WM_TIMER:
		if(wParam == 1 && dialog->m_dragging && dialog->m_dragScrollDirection != 0)
		{
			::SendMessage(window, WM_VSCROLL, dialog->m_dragScrollDirection < 0 ? SB_LINEUP : SB_LINEDOWN, 0);
			POINT point = {}; ::GetCursorPos(&point); ::ScreenToClient(window, &point); dialog->UpdateDragInsert(point); return 0;
		}
		break;
	}
	return ::DefSubclassProc(window, message, wParam, lParam);
}
LRESULT CALLBACK CScriptsToolbarCustomizeDlg::AvailableListSubclassProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR reference)
{
	CScriptsToolbarCustomizeDlg* dialog = reinterpret_cast<CScriptsToolbarCustomizeDlg*>(reference);
	if(dialog == NULL) return ::DefSubclassProc(window, message, wParam, lParam);
	CListBox list(window);
	if(message == WM_NCCALCSIZE) {
		const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam);
		// In both forms the proposed client RECT is the first field.
		auto* client = reinterpret_cast<RECT*>(lParam);
		client->top = (std::min)(client->bottom, client->top + dialog->m_pinnedSeparatorHeight);
		return result;
	}
	if(message == WM_NCPAINT || message == WM_PRINT) {
		const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam);
		if(dialog->m_pinnedSeparatorHeight && message == WM_NCPAINT) {
			CWindowDC dc(window);
			dialog->DrawPinnedSeparator(dc);
		} else if(message == WM_PRINT && (lParam & PRF_NONCLIENT)) dialog->DrawPinnedSeparator(reinterpret_cast<HDC>(wParam));
		return result;
	}
	if(dialog->m_pinnedSeparatorHeight && (message == WM_NCHITTEST || message == WM_NCLBUTTONDOWN || message == WM_NCLBUTTONDBLCLK)) {
		POINT point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
		if(dialog->PinnedSeparatorRect().PtInRect(point)) {
			if(message == WM_NCHITTEST) return HTBORDER;
			const int top = list.GetTopIndex();
			::SetFocus(window);
			const bool extend = (::GetKeyState(VK_CONTROL) & 0x8000) != 0;
			if(!extend) list.SetSel(-1, FALSE);
			list.SetSel(0, !extend || list.GetSel(0) <= 0);
			::DefSubclassProc(window, LB_SETCARETINDEX, 0, FALSE);
			::DefSubclassProc(window, LB_SETTOPINDEX, top, 0);
			::SendMessage(dialog->m_hWnd, WM_COMMAND, MAKEWPARAM(IDC_SCRIPTS_TOOLBAR_AVAILABLE, LBN_SELCHANGE), reinterpret_cast<LPARAM>(window));
			list.RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_FRAME);
			if(message == WM_NCLBUTTONDBLCLK) {
				BOOL handled = FALSE;
				dialog->OnAdd(0, 0, window, handled);
				return 0;
			}
			list.ScreenToClient(&point);
			dialog->m_dragStartPoint = point;
			dialog->m_dragSource = 0;
			dialog->m_dragRows.clear();
			dialog->m_pinnedSeparatorPress = true;
			::SetCapture(window);
			return 0;
		}
	}
	if(message == WM_LBUTTONDOWN || message == WM_SETFOCUS) dialog->ActivateList(list);
	if(message == WM_KILLFOCUS) list.RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_FRAME);
	if(message == WM_LBUTTONDOWN) {
		POINT point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) }; BOOL outside = FALSE;
		const int row = list.ItemFromPoint(point, outside);
		if(!outside && row >= 0 && list.GetItemData(row) == kGroupHeaderItem) { dialog->m_dragSource = -1; return 0; }
		dialog->m_dragSource = outside ? -1 : row; dialog->m_dragStartPoint = point;
		dialog->m_dragRows.clear();
		if(!outside && !(wParam & (MK_CONTROL | MK_SHIFT)) && ::SendMessage(window, LB_GETSEL, row, 0) > 0) {
			const std::vector<int> selected = dialog->GetSelectedRows(list);
			if(selected.size() > 1) dialog->m_dragRows = selected;
		}
	}
	if(message == WM_MOUSEMOVE) {
		if((wParam & MK_LBUTTON) && dialog->m_dragSource >= 0 && !dialog->m_dragging &&
			(abs(GET_X_LPARAM(lParam) - dialog->m_dragStartPoint.x) >= max(2, ::GetSystemMetrics(SM_CXDRAG)) ||
			 abs(GET_Y_LPARAM(lParam) - dialog->m_dragStartPoint.y) >= max(2, ::GetSystemMetrics(SM_CYDRAG)))) {
			if(!dialog->m_dragRows.empty()) {
				::SendMessage(window, LB_SETSEL, FALSE, -1);
				for(int row : dialog->m_dragRows) ::SendMessage(window, LB_SETSEL, TRUE, row);
			}
			// The native listbox can synchronously send WM_CAPTURECHANGED while
			// transferring its own capture. Start our drag after that transition.
			::SetCapture(window); dialog->m_dragging = true; dialog->m_dragFromAvailable = true;
		}
		if(dialog->m_dragging && dialog->m_dragFromAvailable) {
			POINT point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
			::MapWindowPoints(window, dialog->m_currentList, &point, 1);
			CRect client; dialog->m_currentList.GetClientRect(client);
			if(client.PtInRect(point)) dialog->UpdateDragInsert(point);
			else { dialog->m_currentList.KillTimer(1); dialog->m_dragScrollDirection = 0; dialog->InvalidateDragIndicator(dialog->m_dragInsert); dialog->m_dragInsert = -1; }
			return 0;
		}
	}
	if(message == WM_LBUTTONUP && dialog->m_dragging && dialog->m_dragFromAvailable) {
		POINT point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
		dialog->m_pinnedSeparatorPress = false;
		::MapWindowPoints(window, dialog->m_currentList, &point, 1); dialog->FinishAvailableDrag(true, point); return 0;
	}
	if(dialog->m_pinnedSeparatorPress && message == WM_LBUTTONUP) {
		dialog->m_pinnedSeparatorPress = false;
		dialog->m_dragSource = -1;
		if(::GetCapture() == window) ::ReleaseCapture();
		return 0;
	}
	if(message == WM_LBUTTONUP && !dialog->m_dragging) dialog->m_dragSource = -1;
	if((message == WM_CANCELMODE || message == WM_CAPTURECHANGED) && dialog->m_dragging && dialog->m_dragFromAvailable) {
		POINT point = {}; dialog->FinishAvailableDrag(false, point);
	}
	if(message == WM_CANCELMODE || message == WM_CAPTURECHANGED) {
		dialog->m_pinnedSeparatorPress = false;
		dialog->m_dragSource = -1;
	}
	if(message == WM_KEYDOWN && wParam == VK_ESCAPE && dialog->m_dragging && dialog->m_dragFromAvailable) { POINT point = {}; dialog->FinishAvailableDrag(false, point); return 0; }
	if(message == WM_KEYDOWN && wParam == 'F' && (::GetKeyState(VK_CONTROL) & 0x8000)) { dialog->FocusSearch(); return 0; }
	if(message == WM_KEYDOWN && wParam == 'A' && (::GetKeyState(VK_CONTROL) & 0x8000)) { ::SendMessage(window, LB_SETSEL, TRUE, -1); dialog->ClearHeaderSelection(); dialog->m_availableFilterSelection = dialog->GetSelectedItemData(list); dialog->UpdateButtonState(); return 0; }
	if(message == WM_KEYDOWN && wParam == VK_RETURN) { BOOL handled = FALSE; dialog->OnAdd(0, 0, window, handled); return 0; }
	if(message == WM_LBUTTONDBLCLK) {
		POINT point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) }; BOOL outside = FALSE;
		const int row = list.ItemFromPoint(point, outside);
		if(!outside && row >= 0 && list.GetItemData(row) == kGroupHeaderItem) return 0;
	}
	if(message == WM_KEYDOWN && (wParam == VK_UP || wParam == VK_DOWN || wParam == VK_HOME || wParam == VK_END || wParam == VK_PRIOR || wParam == VK_NEXT)) {
		const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam);
		dialog->ClearHeaderSelection();
		int row = static_cast<int>(::SendMessage(window, LB_GETCARETINDEX, 0, 0));
		const bool onHeader = row >= 0 && row < list.GetCount() && list.GetItemData(row) == kGroupHeaderItem;
		const int direction = (wParam == VK_UP || wParam == VK_END || wParam == VK_PRIOR) ? -1 : 1;
		while(row >= 0 && row < list.GetCount() && list.GetItemData(row) == kGroupHeaderItem) row += direction;
		if(row >= 0 && row < list.GetCount()) {
			::SendMessage(window, LB_SETCARETINDEX, row, FALSE);
			if(onHeader && !(::GetKeyState(VK_CONTROL) & 0x8000)) {
				::SendMessage(window, LB_SETSEL, TRUE, row);
				::SendMessage(dialog->m_hWnd, WM_COMMAND, MAKEWPARAM(IDC_SCRIPTS_TOOLBAR_AVAILABLE, LBN_SELCHANGE), reinterpret_cast<LPARAM>(window));
			}
		}
		dialog->UpdatePinnedSeparator();
		if(dialog->m_pinnedSeparatorHeight) list.RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_FRAME);
		dialog->UpdateButtonState(); return result;
	}
	const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam);
	if(message == WM_VSCROLL || message == WM_MOUSEWHEEL || message == WM_LBUTTONDOWN ||
		message == WM_MOUSEMOVE || message == WM_TIMER || message == LB_SETTOPINDEX ||
		message == LB_SETCARETINDEX || message == WM_CHAR) dialog->UpdatePinnedSeparator();
	if(dialog->m_pinnedSeparatorHeight && (message == LB_SETSEL || message == WM_KEYDOWN))
		list.RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_FRAME);
	return result;
}

void CScriptsToolbarCustomizeDlg::FocusSearch()
{
	HWND search = GetDlgItem(IDC_SCRIPTS_TOOLBAR_SEARCH);
	::SetFocus(search); ::SendMessage(search, EM_SETSEL, 0, -1);
}
LRESULT CScriptsToolbarCustomizeDlg::OnDrawItem(UINT, WPARAM, LPARAM lParam, BOOL&) { DrawListItem(*reinterpret_cast<DRAWITEMSTRUCT*>(lParam)); return TRUE; }
LRESULT CScriptsToolbarCustomizeDlg::OnMeasureItem(UINT, WPARAM, LPARAM lParam, BOOL&) { reinterpret_cast<MEASUREITEMSTRUCT*>(lParam)->itemHeight = RowHeight(); return TRUE; }
LRESULT CScriptsToolbarCustomizeDlg::OnWindowClose(UINT, WPARAM, LPARAM, BOOL&) { if(m_ctrlFSmoke) { ::KillTimer(m_hWnd, kCtrlFSmokeTimer); g_ctrlFSmoke.defaultInvoked = m_ctrlFSmokeDefaultInvoked ? 1 : 0; } UnregisterMessageFilter(); if(m_ctrlFSmoke) g_ctrlFSmoke.filterUnregistered = !m_messageFilterRegistered ? 1 : 0; ::RemoveProp(m_hWnd, kSkipSystemDialogLocalizationProperty); SavePlacement(); EndDialog(IDCANCEL); return 0; }
LRESULT CScriptsToolbarCustomizeDlg::OnDpiChanged(UINT, WPARAM, LPARAM lParam, BOOL&)
{
	const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
	if(suggested) SetWindowPos(NULL, suggested->left, suggested->top, suggested->right - suggested->left, suggested->bottom - suggested->top, SWP_NOACTIVATE | SWP_NOZORDER);
	UpdateMetrics(); CRect client; GetClientRect(client); LayoutControls(client.Width(), client.Height());
	return 0;
}
LRESULT CScriptsToolbarCustomizeDlg::OnClose(WORD, WORD, HWND, BOOL&) { if(m_ctrlFSmoke) m_ctrlFSmokeDefaultInvoked = true; UnregisterMessageFilter(); ::RemoveProp(m_hWnd, kSkipSystemDialogLocalizationProperty); SavePlacement(); EndDialog(IDCANCEL); return 0; }

LRESULT CScriptsToolbarCustomizeDlg::OnTimer(UINT, WPARAM timer, LPARAM, BOOL&)
{
	if(!m_ctrlFSmoke || timer != kCtrlFSmokeTimer) return 0;
	RunCtrlFSmokePhase();
	return 0;
}

void CScriptsToolbarCustomizeDlg::RunCtrlFSmokePhase()
{
	int width = 0, height = 0;
	const int rowHeight = RowHeight();
	if(m_availableList.GetCount() > 0 && m_availableList.GetItemData(0) != kGroupHeaderItem)
		g_ctrlFSmoke.iconRowsFit = ::ImageList_GetIconSize(m_scriptImages, &width, &height) &&
			::SendMessage(GetDlgItem(IDC_SCRIPTS_TOOLBAR_AVAILABLE), LB_GETITEMHEIGHT, 0, 0) == rowHeight &&
			::SendMessage(GetDlgItem(IDC_SCRIPTS_TOOLBAR_CURRENT), LB_GETITEMHEIGHT, 0, 0) == rowHeight && rowHeight >= height + Scale(8);
	const UINT controls[] = { IDC_SCRIPTS_TOOLBAR_RESET, IDC_SCRIPTS_TOOLBAR_PANEL, IDCANCEL, IDC_SCRIPTS_TOOLBAR_ADD, IDC_SCRIPTS_TOOLBAR_REMOVE };
	const int controlCount = _countof(controls);
	if((m_ctrlFSmokePhase & 1) == 0)
	{
		const int controlIndex = m_ctrlFSmokePhase / 2;
		if(controlIndex >= controlCount) { ::PostMessage(m_hWnd, WM_CLOSE, 0, 0); return; }
		HWND control = GetDlgItem(controls[controlIndex]);
		if(control == NULL || !::IsWindowEnabled(control)) { m_ctrlFSmokePhase += 2; return; }
		HWND search = GetDlgItem(IDC_SCRIPTS_TOOLBAR_SEARCH);
		::SetWindowText(search, L"Ctrl+F smoke");
		::SetFocus(control);
		BYTE keyboardState[256] = {}, ctrlFState[256] = {};
		::GetKeyboardState(keyboardState);
		memcpy(ctrlFState, keyboardState, sizeof(ctrlFState));
		ctrlFState[VK_CONTROL] |= 0x80;
		::SetKeyboardState(ctrlFState);
		MSG message = {}; message.hwnd = control; message.message = WM_KEYDOWN; message.wParam = 'F';
		CMessageLoop* loop = _Module.GetMessageLoop();
		if(loop != NULL && loop->PreTranslateMessage(&message)) ++g_ctrlFSmoke.handledCtrlF;
		::SetKeyboardState(keyboardState);
		++m_ctrlFSmokePhase;
		return;
	}

	HWND search = GetDlgItem(IDC_SCRIPTS_TOOLBAR_SEARCH);
	DWORD first = 0, last = 0;
	::SendMessage(search, EM_GETSEL, reinterpret_cast<WPARAM>(&first), reinterpret_cast<LPARAM>(&last));
	const int length = ::GetWindowTextLength(search);
	++g_ctrlFSmoke.testedControls;
	if(::GetFocus() == search) ++g_ctrlFSmoke.focusedSearch;
	if(first == 0 && last == static_cast<DWORD>(length) && length > 0) ++g_ctrlFSmoke.selectedSearch;
	if(::IsWindow(m_hWnd)) ++g_ctrlFSmoke.dialogSurvived;
	++m_ctrlFSmokePhase;
}

namespace ScriptsToolbarCustomizeRuntimeTest
{
	void ResetCtrlFSmoke()
	{
		g_ctrlFSmoke = CtrlFSmokeState();
		g_ctrlFSmoke.active = true;
	}

	CStringA CtrlFSmokeReport()
	{
		const bool passed = g_ctrlFSmoke.active && g_ctrlFSmoke.iconRowsFit && g_ctrlFSmoke.testedControls >= 3 &&
			g_ctrlFSmoke.catalogScriptCount >= 2 && g_ctrlFSmoke.catalogMissingPaths == 0 && g_ctrlFSmoke.catalogOrder &&
			g_ctrlFSmoke.groupHeaders > 0 && g_ctrlFSmoke.groupHeadersShort && g_ctrlFSmoke.groupHeadersUnselectable && g_ctrlFSmoke.groupHeadersFilter && g_ctrlFSmoke.groupHeadersInput &&
			g_ctrlFSmoke.handledCtrlF == g_ctrlFSmoke.testedControls &&
			g_ctrlFSmoke.focusedSearch == g_ctrlFSmoke.testedControls &&
			g_ctrlFSmoke.selectedSearch == g_ctrlFSmoke.testedControls &&
			g_ctrlFSmoke.dialogSurvived == g_ctrlFSmoke.testedControls &&
			g_ctrlFSmoke.defaultInvoked == 0 && g_ctrlFSmoke.filterUnregistered != 0;
		CStringA report;
		report.Format("phase=scripts-toolbar-customize-ctrl-f\ncontrols=%d\nctrl-f-handled=%d\nfocus-search=%d\nsearch-selection=%d\ndialog-survived=%d\ndefault-invoked=%d\nmessage-filter-unregistered=%d\nresult=%s\n",
			g_ctrlFSmoke.testedControls, g_ctrlFSmoke.handledCtrlF, g_ctrlFSmoke.focusedSearch, g_ctrlFSmoke.selectedSearch,
			g_ctrlFSmoke.dialogSurvived, g_ctrlFSmoke.defaultInvoked, g_ctrlFSmoke.filterUnregistered, passed ? "pass" : "fail");
		report.AppendFormat("icon-rows-fit=%d\n", g_ctrlFSmoke.iconRowsFit);
		report.AppendFormat("catalog-scripts=%d\ncatalog-missing-paths=%d\ncatalog-order=%d\n",
			g_ctrlFSmoke.catalogScriptCount, g_ctrlFSmoke.catalogMissingPaths, g_ctrlFSmoke.catalogOrder);
		report.AppendFormat("group-headers=%d\ngroup-headers-short=%d\ngroup-headers-unselectable=%d\ngroup-headers-filter=%d\ngroup-headers-input=%d\n",
			g_ctrlFSmoke.groupHeaders, g_ctrlFSmoke.groupHeadersShort, g_ctrlFSmoke.groupHeadersUnselectable, g_ctrlFSmoke.groupHeadersFilter, g_ctrlFSmoke.groupHeadersInput);
		return report;
	}
}
