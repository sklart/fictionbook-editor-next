#include "stdafx.h"
#include "ThemeManager.h"
#include "FindResultsPane.h"
#include "FindResultColors.h"
#include "apputils.h"
#include "FBEView.h"
#include "RuntimeLocalization.h"
#include "StartupTrace.h"
#include "UiMetrics.h"
#include <VersionHelpers.h>

namespace {

// The private ListView callback was observed on Win7 SP1 and separately on
// Win11 Win32 in standalone traces during tracking and after release.
constexpr UINT_PTR FocusVisibilityTimer = 43;

bool NeedsThumbReleaseGuard()
{
#if defined(_WIN64)
	return false;
#else
	SYSTEM_INFO system{};
	::GetNativeSystemInfo(&system);
	return system.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64 &&
		ThemeManager::IsWindows11OrLater();
#endif
}

void TraceFindResultsList(HWND list, const wchar_t* phase, UINT message, WPARAM parameter) noexcept
{
	wchar_t details[256]{};
	_snwprintf_s(details, _TRUNCATE,
		L"search_wm=0x%04X; search_arg_low=%u; search_arg_high=%u; search_top=%d; "
		L"search_selected=%d; search_focused_item=%d; search_has_focus=%d; count=%d",
		message, static_cast<unsigned>(LOWORD(parameter)), static_cast<unsigned>(HIWORD(parameter)),
		ListView_GetTopIndex(list),
		ListView_GetNextItem(list, -1, LVNI_SELECTED), ListView_GetNextItem(list, -1, LVNI_FOCUSED),
		::GetFocus() == list, ListView_GetItemCount(list));
	try {
		StartupTrace::Event(L"search", phase, details);
	} catch (...) {
		// Diagnostic failures must not interrupt native ListView processing.
	}
}

}

LRESULT CALLBACK CFindResultsPane::OnListMessage(HWND list, UINT message, WPARAM wParam, LPARAM lParam,
	UINT_PTR id, DWORD_PTR data)
{
	auto& pane = *reinterpret_cast<CFindResultsPane*>(data);
	if (pane.m_win7List)
	{
		switch (message)
		{
		case WM_VSCROLL:
			if (lParam == 0 && LOWORD(wParam) <= SB_BOTTOM) pane.m_userScrolled = true;
			break;
		case WM_MOUSEWHEEL:
			pane.m_userScrolled = true;
			break;
		case WM_KEYDOWN:
			if (wParam == VK_UP || wParam == VK_DOWN || wParam == VK_HOME || wParam == VK_END ||
				wParam == VK_PRIOR || wParam == VK_NEXT || wParam == VK_SPACE || wParam == VK_RETURN)
				pane.m_userScrolled = false;
			break;
		case WM_LBUTTONDOWN:
		case WM_LBUTTONDBLCLK:
		case LVM_ENSUREVISIBLE:
		case LVM_SETITEMCOUNT:
		case LVM_SETITEMSTATE:
			pane.m_userScrolled = false;
			break;
		case WM_TIMER:
			if (wParam == FocusVisibilityTimer && lParam == 0 && pane.m_userScrolled)
			{
				::KillTimer(list, wParam);
				if (pane.m_traceList) TraceFindResultsList(list, L"search.list.superseded_visibility", message, wParam);
				return 0;
			}
			break;
		}
	}
	if (pane.m_guardThumbRelease)
	{
		switch (message)
		{
		case WM_NCLBUTTONDOWN:
			if (wParam == HTVSCROLL) pane.m_thumbRelease.Begin();
			else pane.m_thumbRelease.Reset();
			break;
		case WM_KILLFOCUS:
		case WM_CANCELMODE:
		case WM_LBUTTONDOWN:
		case WM_LBUTTONDBLCLK:
		case WM_MOUSEWHEEL:
		case WM_KEYDOWN:
		case LVM_ENSUREVISIBLE:
		case LVM_SCROLL:
		case LVM_SETITEMSTATE:
		case LVM_SETITEMCOUNT:
			pane.m_thumbRelease.Reset();
			break;
		case WM_TIMER:
			if (wParam == FocusVisibilityTimer && lParam == 0 &&
				pane.m_thumbRelease.ConsumeVisibility(::GetTickCount64(), ListView_GetTopIndex(list)))
			{
				::KillTimer(list, wParam);
				if (pane.m_traceList) TraceFindResultsList(list, L"search.list.superseded_visibility", message, wParam);
				return 0;
			}
			break;
		}
	}
	const bool thumbScroll = pane.m_guardThumbRelease && message == WM_VSCROLL && lParam == 0;
	const auto scrollCode = LOWORD(wParam);
	const int previousTop = thumbScroll && scrollCode == SB_THUMBTRACK ? ListView_GetTopIndex(list) : 0;
	const auto dispatch = [&] {
		const auto result = ::DefSubclassProc(list, message, wParam, lParam);
		if (thumbScroll)
		{
			switch (scrollCode)
			{
			case SB_THUMBTRACK:
				pane.m_thumbRelease.Track(previousTop, ListView_GetTopIndex(list));
				break;
			case SB_THUMBPOSITION:
				pane.m_thumbRelease.Commit();
				break;
			case SB_ENDSCROLL:
				pane.m_thumbRelease.End(::GetTickCount64(), ListView_GetTopIndex(list));
				break;
			default:
				pane.m_thumbRelease.Reset();
				break;
			}
		}
		if (pane.m_guardThumbRelease && message == WM_NCLBUTTONDOWN && wParam == HTVSCROLL)
			pane.m_thumbRelease.FinishTracking();
		return result;
	};
	if (message == WM_NCDESTROY)
		::RemoveWindowSubclass(list, OnListMessage, id);
	if (!pane.m_traceList) return dispatch();

	switch (message)
	{
	case WM_VSCROLL:
	case WM_CAPTURECHANGED:
	case WM_CANCELMODE:
	case WM_MOUSEWHEEL:
	case WM_NCLBUTTONDOWN:
	case WM_NCLBUTTONUP:
	case WM_SETFOCUS:
	case WM_KILLFOCUS:
	case WM_TIMER:
	case WM_WINDOWPOSCHANGED:
	case LVM_ENSUREVISIBLE:
	case LVM_SCROLL:
	case LVM_SETITEMCOUNT:
	case LVM_SETITEMSTATE:
		TraceFindResultsList(list, L"search.list.message.begin", message, wParam);
		{
			const auto result = dispatch();
			TraceFindResultsList(list, L"search.list.message.end", message, wParam);
			return result;
		}
	}
	return dispatch();
}

int CFindResultsPane::Scale(int logicalPixels) const { return UiMetrics::ScaleForDpi(logicalPixels, m_dpi); }

LRESULT CFindResultsPane::OnCreate(UINT, WPARAM, LPARAM, BOOL&)
{
	RECT childBounds = {};
	m_header.Create(m_hWnd, childBounds, NULL, WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOTIFY | static_cast<DWORD>(SS_ENDELLIPSIS), 0, static_cast<UINT>(IDC_STATIC));
	m_close.Create(m_hWnd, childBounds, L"\x00D7", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, IDCANCEL);
	m_list.Create(m_hWnd, childBounds, NULL, WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | LVS_REPORT | LVS_OWNERDATA | LVS_SHOWSELALWAYS | LVS_SINGLESEL, 0, IDC_FIND_RESULTS_LIST);
	wchar_t scrollTrace[2]{};
	m_win7List = ::IsWindows7SP1OrGreater() && !::IsWindows8OrGreater();
	m_traceList = StartupTrace::Enabled() &&
		::GetEnvironmentVariableW(L"FBE_NEXT_SEARCH_SCROLL_TRACE", scrollTrace, _countof(scrollTrace)) == 1 &&
		scrollTrace[0] == L'1';
	m_guardThumbRelease = NeedsThumbReleaseGuard();
	if (m_win7List || m_guardThumbRelease || m_traceList)
		::SetWindowSubclass(m_list, OnListMessage, 1, reinterpret_cast<DWORD_PTR>(this));
	m_status.Create(m_hWnd, childBounds, NULL, WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOTIFY | SS_ENDELLIPSIS, 0, IDC_FIND_RESULTS_STATUS);
	m_list.SetExtendedListViewStyle(LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
	m_tooltips.Initialize(m_hWnd);
	m_tooltips.Add(m_header, L"fbe.dialog.idd_find_results.caption", L"Find results");
	m_tooltips.Add(m_close, L"fbe.dialog.idd_find_results.close", L"Close Results pane");
	m_tooltips.Add(m_status, L"fbe.dialog.idd_find_results.stale", L"Search results are stale. Run Find All again.");
	m_list.InsertColumn(0, FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_find_results.number", L"#"), LVCFMT_RIGHT, Scale(38));
	m_list.InsertColumn(1, FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_find_results.context", L"Context"), LVCFMT_LEFT, Scale(260));
	ApplyDpi();
	return 0;
}

void CFindResultsPane::ApplyDpi()
{
	m_thumbRelease.Reset();
	if (!m_hWnd) return;
	m_dpi = UiMetrics::DpiForWindow(m_hWnd);
	HFONT replacement = UiMetrics::CreateDialogFontForDpi(m_dpi);
	const bool replacementOwned = replacement != NULL;
	if (replacement == NULL) replacement = static_cast<HFONT>(::GetStockObject(DEFAULT_GUI_FONT));
	HFONT previous = m_font;
	const bool previousOwned = m_fontOwned;
	m_font = replacement;
	m_fontOwned = replacementOwned;
	m_header.SetFont(m_font); m_close.SetFont(m_font); m_list.SetFont(m_font); m_status.SetFont(m_font);
	const HWND header = ListView_GetHeader(m_list);
	if (header != NULL) ::SendMessage(header, WM_SETFONT, reinterpret_cast<WPARAM>(m_font), TRUE);
	if (previousOwned && previous != NULL) ::DeleteObject(previous);
	LayoutChildren();
	m_list.Invalidate();
}

void CFindResultsPane::LayoutChildren()
{
	if (!m_list.IsWindow()) return;
	RECT client = {}; GetClientRect(&client);
	const int margin = Scale(6), headerHeight = Scale(22), footerHeight = Scale(19), closeWidth = Scale(24), closeHeight = Scale(20);
	const int width = (std::max)(0, static_cast<int>(client.right - client.left));
	const int height = (std::max)(0, static_cast<int>(client.bottom - client.top));
	m_header.SetWindowPos(HWND_TOP, margin, margin, (std::max)(0, width - 3 * margin - closeWidth), headerHeight, SWP_NOZORDER);
	m_close.SetWindowPos(HWND_TOP, width - margin - closeWidth, margin, closeWidth, closeHeight, SWP_NOZORDER);
	const int listTop = margin + headerHeight + Scale(3), statusTop = (std::max)(listTop, height - margin - footerHeight);
	m_list.SetWindowPos(HWND_TOP, margin, listTop, (std::max)(0, width - 2 * margin), (std::max)(0, statusTop - listTop - Scale(3)), SWP_NOZORDER);
	m_status.SetWindowPos(HWND_TOP, margin, statusTop, (std::max)(0, width - 2 * margin), footerHeight, SWP_NOZORDER);
	const int locationWidth = Scale(m_view && m_view->IsSourceFindResults() ? 116 : 38);
	m_list.SetColumnWidth(0, locationWidth);
	m_list.SetColumnWidth(1, (std::max)(0, width - 2 * margin - locationWidth));
	m_list.Invalidate(FALSE);
}

LRESULT CFindResultsPane::OnSize(UINT, WPARAM, LPARAM, BOOL&) {
	m_thumbRelease.Reset(); LayoutChildren(); return 0; }
LRESULT CFindResultsPane::OnDpiChanged(UINT, WPARAM, LPARAM, BOOL&) { ApplyDpi(); return 0; }
LRESULT CFindResultsPane::OnNcDestroy(UINT, WPARAM, LPARAM, BOOL& handled)
{
	if (m_fontOwned && m_font != NULL) ::DeleteObject(m_font);
	m_font = NULL;
	m_fontOwned = false;
	handled = FALSE;
	return 0;
}

void CFindResultsPane::Attach(CFBEView* view) { if (m_view != view) { m_view = view; m_revision = 0; } Refresh(); }
void CFindResultsPane::Detach(CFBEView* view)
{
	if (view != NULL && view != m_view) return;
	m_view = NULL; m_revision = 0;
	if (m_list.IsWindow()) m_list.SetItemCountEx(0, LVSICF_NOINVALIDATEALL | LVSICF_NOSCROLL);
	if (m_header.IsWindow()) {
		const CString caption = FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_find_results.caption", L"Find results");
		m_header.SetWindowText(caption); m_tooltips.UpdateText(m_header, caption);
	}
	if (m_status.IsWindow()) { m_status.SetWindowText(L""); m_tooltips.UpdateText(m_status, L""); }
}

void CFindResultsPane::UpdateHeader()
{
	if (!m_header.IsWindow()) return;
	CString title = FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_find_results.caption", L"Find results");
	if (m_view != NULL && m_view->AreFindResultsCurrent())
	{
		CString query(m_view->FindResultsQuery()); query.Trim();
		if (!query.IsEmpty()) title += L" \x2014 \x00AB" + query + L"\x00BB \x2014 ";
		CString count; count.Format(FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_find_results.count", L"Found: %Iu"), m_view->FindResultTotalCount());
		title += count;
	}
	m_header.SetWindowText(title);
	m_tooltips.UpdateText(m_header, title);
}

void CFindResultsPane::Refresh()
{
	if (!m_list.IsWindow()) return;
	m_list.SetItemCountEx(0, LVSICF_NOINVALIDATEALL | LVSICF_NOSCROLL); UpdateHeader();
	if (m_view == NULL) { m_status.SetWindowText(L""); m_tooltips.UpdateText(m_status, L""); return; }
	LVCOLUMN column = {};
	column.mask = LVCF_TEXT;
	CString caption = m_view->IsSourceFindResults()
		? FbeLoadRuntimeStringByKey(L"fbe.search.source.location", L"Line:column")
		: FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_find_results.number", L"#");
	column.pszText = caption.GetBuffer();
	m_list.SetColumn(0, &column);
	caption.ReleaseBuffer();
	LayoutChildren();
	if (!m_view->AreFindResultsCurrent()) {
		const CString completion = m_view->FindResultsCompletionStatus();
		const CString status = completion.IsEmpty()
			? FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_find_results.stale", L"Search results are stale. Run Find All again.")
			: completion;
		m_status.SetWindowText(status); m_tooltips.UpdateText(m_status, status);
		return;
	}
	m_revision = m_view->FindResultsRevision();
	const std::size_t count = m_view->FindResultCount();
	const int itemCount = count > static_cast<std::size_t>(INT_MAX) ? INT_MAX : static_cast<int>(count);
	// Virtual mode is essential for broad queries: the ListView requests only
	// visible rows through LVN_GETDISPINFO instead of materializing every hit.
	m_list.SetItemCountEx(itemCount, LVSICF_NOINVALIDATEALL | LVSICF_NOSCROLL);
	m_list.Invalidate();
	CString status = m_view->FindResultsCompletionStatus();
	if (status.IsEmpty())
		status.Format(FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_find_results.count", L"Found: %Iu"), m_view->FindResultTotalCount());
	m_status.SetWindowText(status); m_tooltips.UpdateText(m_status, status);
}

LRESULT CFindResultsPane::OnHide(WORD, WORD, HWND, BOOL&)
{
	m_thumbRelease.Reset();
	// The immediate parent is the nested splitter; the frame owns visibility.
	const HWND frame = ::GetAncestor(m_hWnd, GA_ROOT);
	if (frame != NULL) ::SendMessage(frame, AU::WM_HIDE_FIND_RESULTS_PANE, 0, 0);
	return 0;
}
LRESULT CFindResultsPane::OnItemActivate(int, LPNMHDR header, BOOL&)
{
	m_thumbRelease.Reset();
	const NMLISTVIEW* item = reinterpret_cast<const NMLISTVIEW*>(header);
	if (m_view != NULL && item != NULL && item->iItem >= 0 && (m_revision != m_view->FindResultsRevision() || !m_view->SelectFindResult(static_cast<std::size_t>(item->iItem)))) Refresh();
	return 0;
}

LRESULT CFindResultsPane::OnGetDispInfo(int, LPNMHDR header, BOOL&)
{
	NMLVDISPINFO* info = reinterpret_cast<NMLVDISPINFO*>(header);
	if (info == NULL || m_view == NULL || info->item.iItem < 0 ||
		static_cast<std::size_t>(info->item.iItem) >= m_view->FindResultCount()) return 0;
	if ((info->item.mask & LVIF_TEXT) == 0 || info->item.pszText == NULL || info->item.cchTextMax <= 0) return 0;
	CString text;
	if (info->item.iSubItem == 0) text = m_view->FindResultLocation(static_cast<std::size_t>(info->item.iItem));
	else if (info->item.iSubItem == 1) text = m_view->FindResultPreview(static_cast<std::size_t>(info->item.iItem));
	else return 0;
	::lstrcpyn(info->item.pszText, text, info->item.cchTextMax);
	return 0;
}

LRESULT CFindResultsPane::OnListCustomDraw(int, LPNMHDR header, BOOL&)
{
	NMLVCUSTOMDRAW* draw = reinterpret_cast<NMLVCUSTOMDRAW*>(header);
	if (draw->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
	if (draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) return CDRF_NOTIFYSUBITEMDRAW;
	if (m_view == NULL || draw->nmcd.dwDrawStage != (CDDS_ITEMPREPAINT | CDDS_SUBITEM) || draw->iSubItem != 1) return CDRF_DODEFAULT;
	const int item = static_cast<int>(draw->nmcd.dwItemSpec);
	if (item < 0) return CDRF_DODEFAULT;
	RECT cell = {}; if (!m_list.GetSubItemRect(item, 1, LVIR_BOUNDS, &cell)) return CDRF_DODEFAULT;
	RECT viewport = {}, paintCell = {};
	m_list.GetClientRect(&viewport);
	if (!::IntersectRect(&paintCell, &cell, &viewport)) return CDRF_DODEFAULT;
	cell.left += Scale(3); HDC dc = draw->nmcd.hdc;
	const int savedDc = ::SaveDC(dc);
	if (savedDc == 0) return CDRF_DODEFAULT;
	::IntersectClipRect(dc, paintCell.left, paintCell.top, paintCell.right, paintCell.bottom);
	if (m_font != NULL) ::SelectObject(dc, m_font);
	const bool selected = (m_list.GetItemState(item, LVIS_SELECTED) & LVIS_SELECTED) != 0;
	// Owner-data ListView can repaint a previous row after the selection has
	// moved. Query the control's authoritative state and always erase the whole
	// context cell, so exactly the current selected row stays highlighted.
	::FillRect(dc, &paintCell, ThemeManager::Brush(selected ? THEME_COLOR_SELECTION_BACKGROUND : THEME_COLOR_WINDOW));
	std::vector<AU::Search::SearchRange> highlights;
	AU::Search::SearchRange primary;
	const CString text = m_view->FindResultPreview(static_cast<std::size_t>(item), &highlights, &primary);
	const int length = text.GetLength();
	std::vector<int> positions(static_cast<std::size_t>(length));
	const int width = (std::max)(0L, cell.right - cell.left);
	SIZE size = {};
	int measured = 0;
	if (length != 0)
		::GetTextExtentExPoint(dc, text, length, INT_MAX, &measured, positions.data(), &size);
	SIZE ellipsis = {};
	::GetTextExtentPoint32(dc, L"\x2026", 1, &ellipsis);
	const int ellipsisWidth = ellipsis.cx;
	const auto offsetX = [&](int offset) { return offset ? positions[offset - 1] : 0; };
	const auto boundary = [&](int offset) {
		if (!offset || offset == length) return true;
		const wchar_t ch = text[offset];
		if ((ch >= 0xDC00 && ch <= 0xDFFF) || ch == 0x200D || text[offset - 1] == 0x200D) return false;
		if (ch < 0x80) return true;
		WORD type = 0;
		return !::GetStringTypeW(CT_CTYPE3, &ch, 1, &type) ||
			(type & (C3_NONSPACING | C3_DIACRITIC | C3_VOWELMARK)) == 0;
	};
	const int primaryStart = static_cast<int>(primary.Start);
	const int primaryEnd = static_cast<int>(primary.Start + primary.Length);
	const int pointWidth = primary.Length ? 0 : (std::min)(width, Scale(3));
	int first = 0;
	while (first < primaryStart && offsetX(primaryEnd) - offsetX(first) +
		(first ? ellipsisWidth : 0) + pointWidth > width)
		++first;
	while (first > 0 && !boundary(first)) --first;
	// Spend the whole cell on the match if a leading ellipsis would hide it.
	const bool leading = first > 0 && offsetX(primaryEnd) - offsetX(first) + ellipsisWidth + pointWidth <= width;
	const int contentWidth = (std::max)(0, width - (leading ? ellipsisWidth : 0) - pointWidth);
	int last = first;
	while (last < length && offsetX(last + 1) - offsetX(first) <= contentWidth) ++last;
	while (last > first && !boundary(last)) --last;
	int withEllipsis = last;
	while (withEllipsis > first && offsetX(withEllipsis) - offsetX(first) + ellipsisWidth > contentWidth)
		--withEllipsis;
	while (withEllipsis > first && !boundary(withEllipsis)) --withEllipsis;
	const bool trailing = last < length && withEllipsis >= primaryEnd && ellipsisWidth <= contentWidth;
	if (trailing) last = withEllipsis;
	CString displayed = text.Mid(first, last - first);
	if (leading) displayed.Insert(0, L'\x2026');
	if (trailing) displayed.AppendChar(L'\x2026');
	if (first != 0 || last != length || leading || trailing)
	{
		positions.resize(static_cast<std::size_t>(displayed.GetLength()));
		if (!displayed.IsEmpty())
			::GetTextExtentExPoint(dc, displayed, displayed.GetLength(), INT_MAX, &measured, positions.data(), &size);
	}
	TEXTMETRIC metrics = {};
	::GetTextMetrics(dc, &metrics);
	const long y = cell.top + (cell.bottom - cell.top - metrics.tmHeight) / 2;
	::SetBkMode(dc, TRANSPARENT);
	::SetTextAlign(dc, TA_LEFT | TA_TOP | TA_NOUPDATECP);
	::SetTextColor(dc, selected ? ThemeManager::SelectionTextColor() : ThemeManager::TextColor());
	::ExtTextOut(dc, cell.left, y, ETO_CLIPPED, &cell, displayed, displayed.GetLength(), nullptr);

	const auto highlight = FindResultColors::ResolveHighlight(ThemeManager::IsHighContrast(), ThemeManager::IsDark(), selected);
	const COLORREF background = highlight.background;
	const COLORREF foreground = highlight.foreground;
	const COLORREF pointColor = highlight.point;
	CDCHandle paint(dc);
	const auto x = [&](std::size_t offset) {
		return cell.left + offsetX(static_cast<int>(offset) - first + (leading ? 1 : 0));
	};
	for (const auto& match : highlights)
	{
		// Draw the row's position last. A non-empty adjacent match can start at
		// the same offset and would otherwise paint over the position marker.
		if (!primary.Length && !match.Length && match.Start == primary.Start) continue;
		const std::size_t start = (std::max)(match.Start, static_cast<std::size_t>(first));
		const std::size_t end = (std::min)(match.Start + match.Length, static_cast<std::size_t>(last));
		if (start > end || (match.Length && start == end)) continue;
		const long left = x(start);
		RECT bounds = { left, y, match.Length ? x(end) : left + Scale(3), y + metrics.tmHeight };
		RECT clipped = {};
		if (!::IntersectRect(&clipped, &bounds, &cell)) continue;
		paint.FillSolidRect(&clipped, match.Length ? background : pointColor);
		if (match.Length)
		{
			::SetTextColor(dc, foreground);
			// Use the original run so kerning and shaping agree with the context.
			::ExtTextOut(dc, cell.left, y, ETO_CLIPPED, &clipped, displayed, displayed.GetLength(), nullptr);
		}
	}
	if (!primary.Length && pointWidth > 0 && !highlights.empty() && primaryStart >= first)
	{
		// If a grapheme at the focus will not fit, keep the position visible
		// at the last displayed boundary.
		const long left = (std::min)(x(static_cast<std::size_t>((std::min)(primaryStart, last))), cell.right - pointWidth);
		RECT point = { left, y, left + pointWidth, y + metrics.tmHeight };
		RECT clipped = {};
		if (::IntersectRect(&clipped, &point, &cell)) paint.FillSolidRect(&clipped, pointColor);
	}
	::RestoreDC(dc, savedDc);
	return CDRF_SKIPDEFAULT;
}
