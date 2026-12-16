#include "stdafx.h"
#include "resource.h"
#include "res1.h"

#include "utils.h"
#include "apputils.h"

#include "FBEView.h"
#include "FBDoc.h"
#include "TreeView.h"
#include "RuntimeLocalization.h"
#include "UiMetrics.h"
#include "ThemeManager.h"
#include "toolbars/ToolbarFactory.h"
#include "scripts/ScriptCardParser.h"
#include "scripts/ScriptMenuBitmap.h"
#include "Settings.h"
#include "settings/hotkeys/HotkeyStore.h"
#include <commoncontrols.h>

extern CElementDescMnr _EDMnr;
extern CSettings _Settings;

static WPARAM TreeCommandWParam(WORD command) { return static_cast<WPARAM>(MAKELONG(0, command)); }

namespace
{
const int kFavoriteScriptImageIndex = 1;
int ScriptImageSize() { return _Settings.GetScriptIconSize(); }
int ScriptItemHeight() { return ScriptImageSize() + 4; }
int ScriptIndent() { return (std::max)(20, ScriptImageSize()); }
constexpr UINT_PTR kScriptPreviewShowTimer = 0x53435001;
constexpr UINT_PTR kScriptPreviewHideTimer = 0x53435002;
constexpr UINT kScriptPreviewExitDelayMs = 250;

HBITMAP CreateScriptTreeGlyphBitmap(bool favorite, int size)
{
	BITMAPINFO info = {};
	info.bmiHeader.biSize = sizeof(info.bmiHeader);
	info.bmiHeader.biWidth = size;
	info.bmiHeader.biHeight = -size;
	info.bmiHeader.biPlanes = 1;
	info.bmiHeader.biBitCount = 32;
	void* bits = NULL;
	HBITMAP bitmap = ::CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &bits, NULL, 0);
	HDC dc = bitmap != NULL ? ::CreateCompatibleDC(NULL) : NULL;
	if(dc == NULL) { if(bitmap != NULL) ::DeleteObject(bitmap); return NULL; }
	HGDIOBJ oldBitmap = ::SelectObject(dc, bitmap);
	::SetMapMode(dc, MM_ANISOTROPIC);
	::SetWindowExtEx(dc, 20, 20, NULL);
	::SetViewportExtEx(dc, size, size, NULL);
	RECT canvas = { 0, 0, 20, 20 };
	HBRUSH transparent = ::CreateSolidBrush(RGB(255, 0, 255));
	::FillRect(dc, &canvas, transparent);
	::DeleteObject(transparent);
	HPEN outline = ::CreatePen(PS_SOLID, 1, RGB(67, 53, 32));
	HBRUSH fill = ::CreateSolidBrush(favorite ? RGB(255, 199, 54) : RGB(245, 245, 245));
	HGDIOBJ oldPen = ::SelectObject(dc, outline);
	HGDIOBJ oldBrush = ::SelectObject(dc, fill);
	if(favorite)
	{
		const POINT star[] = { { 10, 2 }, { 12, 7 }, { 18, 7 }, { 14, 11 }, { 16, 17 },
			{ 10, 14 }, { 4, 17 }, { 6, 11 }, { 2, 7 }, { 8, 7 } };
		::Polygon(dc, star, _countof(star));
	}
	else
	{
		::Rectangle(dc, 4, 2, 16, 18);
		::MoveToEx(dc, 7, 7, NULL); ::LineTo(dc, 13, 7);
		::MoveToEx(dc, 7, 10, NULL); ::LineTo(dc, 13, 10);
		::MoveToEx(dc, 7, 13, NULL); ::LineTo(dc, 12, 13);
	}
	::SelectObject(dc, oldBrush);
	::SelectObject(dc, oldPen);
	::DeleteObject(fill);
	::DeleteObject(outline);
	::SelectObject(dc, oldBitmap);
	::DeleteDC(dc);
	DWORD* pixels = static_cast<DWORD*>(bits);
	for(int index = 0; index < size * size; ++index)
		if((pixels[index] & 0x00ffffffu) != RGB(255, 0, 255)) pixels[index] |= 0xff000000u;
	return bitmap;
}
}

namespace
{
bool ScriptVisualsMatch(const std::vector<ScriptTreeVisual>& left, const std::vector<ScriptTreeVisual>& right, size_t itemCount)
{
	for(size_t index = 0; index < itemCount; ++index)
	{
		const HICON leftIcon = index < left.size() ? left[index].icon : NULL;
		const HICON rightIcon = index < right.size() ? right[index].icon : NULL;
		const HBITMAP leftBitmap = index < left.size() ? left[index].bitmap : NULL;
		const HBITMAP rightBitmap = index < right.size() ? right[index].bitmap : NULL;
		if(leftIcon != rightIcon || leftBitmap != rightBitmap) return false;
	}
	return true;
}
}

struct RuntimeTreeMenuBinding
{
	UINT commandId;
	LPCWSTR key;
};

static const RuntimeTreeMenuBinding kDocumentTreeMenuBindings[] = {
	{ ID_DT_VIEW, L"fbe.menu.idr_document_tree.view" },
	{ ID_DT_VIEWSOURCE, L"fbe.menu.idr_document_tree.view_source" },
	{ ID_DT_RIGHT_ONE, L"fbe.menu.idr_document_tree.move_right" },
	{ ID_DT_RIGHT_SMART, L"fbe.menu.idr_document_tree.make_child" },
	{ ID_DT_LEFT, L"fbe.menu.idr_document_tree.move_left" },
	{ ID_DT_DELETE, L"fbe.menu.idr_document_tree.delete" },
};

static void ApplyRuntimeDocumentTreeMenuLocalization(HMENU menu)
{
	if(menu == NULL)
		return;

	const int count = ::GetMenuItemCount(menu);
	for(int i = 0; i < count; ++i)
	{
		const UINT commandId = ::GetMenuItemID(menu, i);
		if(commandId == static_cast<UINT>(-1) || commandId == 0)
			continue;

		for(size_t binding = 0; binding < _countof(kDocumentTreeMenuBindings); ++binding)
		{
			if(kDocumentTreeMenuBindings[binding].commandId != commandId)
				continue;

			CString text = FbeLoadRuntimeStringByKey(kDocumentTreeMenuBindings[binding].key);
			if(!text.IsEmpty())
				::ModifyMenu(menu, i, MF_BYPOSITION | MF_STRING, commandId, text);
			break;
		}
	}
}

// redrawing the tree is _very_ ugly visually, so we first build a copy and compare them
struct TreeNode {
  TreeNode    *parent,*next,*last,*child;
  CString     text;
  int	      img;
  MSHTML::IHTMLElement	*pos;
  TreeNode() : parent(0), next(0), child(0), last(0), img(0), pos(0) { }
  TreeNode(TreeNode *nn,const CString& s,int ii,MSHTML::IHTMLElement *pp) : parent(nn), next(0), last(0), child(0),
    text(s), img(ii), pos(pp)
  {
    if (pos)
      pos->AddRef();
  }
  ~TreeNode() {
    if (pos)
      pos->Release();
    TreeNode *q;
    for (TreeNode *n=child;n;n=q) {
      q=n->next;
      delete n;
    }
  }
  TreeNode *Append(const CString& s,int ii,MSHTML::IHTMLElement *p) {
    TreeNode *n=new TreeNode(this,s,ii,p);
    if (last) {
      last->next=n;
      last=n;
    } else
      last=child=n;
    return n;
  }
};

static bool  SearchUnder(CTreeItem& ret,CTreeItem ii,MSHTML::IHTMLElement *p) {
  CTreeItem   jj(ii.GetChild());
  while (!jj.IsNull()) {
    MSHTML::IHTMLElement    *n=(MSHTML::IHTMLElement *)jj.GetData();
    // IHTMLElement::contains is not a reliable self-match on all MSHTML
    // document modes.  A caret can resolve directly to the structural node.
    if (n && (CComPtr<MSHTML::IHTMLElement>(n).IsEqualObject(p) || n->contains(p))) {
      ret=jj;
      if (jj.HasChildren())
	SearchUnder(ret,jj,p);
      return true;
    }
    jj=jj.GetNextSibling();
  }
  return false;
}

CTreeItem CTreeView::LocatePosition(MSHTML::IHTMLElement *p) {
  CTreeItem   ret(TVI_ROOT,this);
  if (GetCount()==0 || !p)
    return ret; // no items at all

	// Canonical COM identity follows an element even when a DOM edit moves it.
	try {
		for (MSHTML::IHTMLElementPtr current(p); current; current = current->parentElement) {
			CComPtr<IUnknown> identity;
			CheckError(current->QueryInterface(IID_IUnknown, reinterpret_cast<void**>(&identity)));
			const auto found = m_identity_index.find(identity);
			if (found != m_identity_index.end()) {
				++m_tree_index_lookup_count;
				return CTreeItem(found->second, this);
			}
		}
	}
	catch (_com_error&) {}

	++m_tree_linear_fallback_count;
  SearchUnder(ret,ret,p);

  return ret;
}

void CTreeView::EraseStructureItem(HTREEITEM item, MSHTML::IHTMLElement* element)
{
	if (m_identity_index.empty()) return;
	CComPtr<IUnknown> identity;
	if (FAILED(element->QueryInterface(IID_IUnknown, reinterpret_cast<void**>(&identity)))) return;
	const auto found = m_identity_index.find(identity);
	if (found != m_identity_index.end() && found->second == item)
		m_identity_index.erase(found);
}

void CTreeView::UpdateStructureIndex(CTreeItem first, bool insert)
{
	for (CTreeItem item(first); !item.IsNull(); item = item.GetNextSibling())
	{
		auto* element = reinterpret_cast<MSHTML::IHTMLElement*>(item.GetData());
		if (element) {
			if (insert) {
				CComPtr<IUnknown> identity;
				if (SUCCEEDED(element->QueryInterface(IID_IUnknown, reinterpret_cast<void**>(&identity))) && identity)
					m_identity_index[identity] = item;
			} else {
				EraseStructureItem(item, element);
			}
		}
		if (item.HasChildren()) UpdateStructureIndex(item.GetChild(), insert);
	}
}

void CTreeView::RebuildStructureIndex()
{
	m_identity_index.clear();
	if (GetCount()) UpdateStructureIndex(CTreeItem(TVI_ROOT, this).GetChild(), true);
}

void  CTreeView::HighlightItemAtPos(MSHTML::IHTMLElement *p) {
  CTreeItem ii(LocatePosition(p));
  if (ii==m_last_lookup_item && static_cast<HTREEITEM>(ii) == m_current_item)
    return;
  m_last_lookup_item=ii;
  InvalidateStructurePath();
  m_current_item = ii != TVI_ROOT ? static_cast<HTREEITEM>(ii) : NULL;
  m_current_path.clear();
  for(HTREEITEM item = m_current_item; item; item = GetParentItem(item)) m_current_path.insert(item);
  InvalidateStructurePath();
}

void CTreeView::InvalidateStructurePath()
{
	for(HTREEITEM item : m_current_path)
	{
		RECT bounds = {};
		if(GetItemRect(item, &bounds, FALSE)) ::InvalidateRect(m_hWnd, &bounds, TRUE);
	}
}

int CTreeView::StructureHighlight(HTREEITEM item) const
{
	if(m_script_mode || !item || m_current_path.find(item) == m_current_path.end()) return 0;
	HTREEITEM visible = m_current_item;
	for(HTREEITEM parent = GetParentItem(visible); parent; parent = GetParentItem(parent))
		if(!(GetItemState(parent, TVIS_EXPANDED) & TVIS_EXPANDED)) visible = parent;
	return item == visible ? 2 : 1;
}

bool CTreeView::StructureMarkerRect(HTREEITEM item, RECT& bounds) const
{
	const int highlight = StructureHighlight(item);
	if(!highlight || !GetItemRect(item, &bounds, TRUE)) return false;
	// TVM_GETITEMRECT supplies the native text bounds, including horizontal
	// scrolling and indentation. Clip only at the visible client edges.
	RECT client = {};
	GetClientRect(&client);
	const int thickness = highlight == 2 ? UiMetrics::ScaleForDpi(3, UiMetrics::DpiForWindow(m_hWnd)) : UiMetrics::ScaleForDpi(1, UiMetrics::DpiForWindow(m_hWnd));
	bounds.top = (std::max)(bounds.top, bounds.bottom - thickness);
	return ::IntersectRect(&bounds, &bounds, &client) != FALSE;
}

void CTreeView::RefreshStructurePosition(const MSHTML::IHTMLDocument2Ptr& view)
{
	InvalidateStructurePath();
	m_current_item = NULL;
	m_last_lookup_item = NULL;
	m_current_path.clear();
	try {
		MSHTML::IHTMLTxtRangePtr range(view->selection->createRange());
		if(range) HighlightItemAtPos(range->parentElement());
	} catch(_com_error&) {}
}

LRESULT CTreeView::OnCustomDraw(int, LPNMHDR header, BOOL& bHandled)
{
	if(header == NULL || header->code != NM_CUSTOMDRAW) { bHandled = FALSE; return CDRF_DODEFAULT; }
	LPNMTVCUSTOMDRAW draw = reinterpret_cast<LPNMTVCUSTOMDRAW>(header);
	if(draw->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
	const HTREEITEM item = reinterpret_cast<HTREEITEM>(draw->nmcd.dwItemSpec);
	const std::map<HTREEITEM, size_t>::const_iterator scriptNode = m_script_nodes.find(item);
	const bool scriptInfo = m_script_mode && scriptNode != m_script_nodes.end() &&
		scriptNode->second < m_script_items.size() && !m_script_items[scriptNode->second].isFolder;
	const int highlight = StructureHighlight(item);
	if(draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT && highlight)
	{
		if(highlight == 2 && !ThemeManager::IsHighContrast() && !(GetItemState(item, TVIS_SELECTED) & TVIS_SELECTED))
		{
			draw->clrTextBk = ThemeManager::HoverColor();
			draw->clrText = ThemeManager::TextColor();
			return CDRF_NEWFONT | CDRF_NOTIFYPOSTPAINT;
		}
		// A selected current item keeps the native selection background, then
		// receives the accent marker at post-paint below.
		return CDRF_NOTIFYPOSTPAINT;
	}
	if(draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT && scriptInfo) return CDRF_NOTIFYPOSTPAINT;
	if(draw->nmcd.dwDrawStage == CDDS_ITEMPOSTPAINT && highlight)
	{
		RECT bounds = {};
		if(StructureMarkerRect(item, bounds))
		{
			const bool selected = (GetItemState(item, TVIS_SELECTED) & TVIS_SELECTED) != 0;
			const COLORREF color = ThemeManager::IsHighContrast() ? ::GetSysColor(selected ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT) :
				(selected ? ThemeManager::SelectionTextColor() : (highlight == 2 ? ThemeManager::AccentColor() : ThemeManager::SecondaryTextColor()));
			HBRUSH marker = ::CreateSolidBrush(color);
			if(marker) { ::FillRect(draw->nmcd.hdc, &bounds, marker); ::DeleteObject(marker); }
		}
	}
	if(draw->nmcd.dwDrawStage == CDDS_ITEMPOSTPAINT && scriptInfo)
	{
		RECT button = {};
		if(ScriptInfoRect(item, button))
		{
			const bool selected = (GetItemState(item, TVIS_SELECTED) & TVIS_SELECTED) != 0;
			const bool focused = ::GetFocus() == m_hWnd && GetSelectedItem() == item;
			const COLORREF background = selected ? ThemeManager::SelectionBackgroundColor() :
				item == m_current_item ? ThemeManager::HoverColor() : ThemeManager::WindowColor();
			// Native TreeView text is unaware of the right-aligned information button.
			// Repaint its label with a clipped width, keeping the full item text intact.
			RECT label = {};
			if(GetItemRect(item, &label, TRUE))
			{
				RECT client = {};
				GetClientRect(&client);
				RECT backgroundArea = { (std::max)(static_cast<int>(label.left), static_cast<int>(client.left)),
					button.top, client.right, button.bottom };
				HBRUSH textBackground = ::CreateSolidBrush(background);
				if(textBackground)
				{
					::FillRect(draw->nmcd.hdc, &backgroundArea, textBackground);
					::DeleteObject(textBackground);
				}
				RECT textArea = { label.left, button.top,
					button.left - UiMetrics::ScaleForDpi(4, UiMetrics::DpiForWindow(m_hWnd)), button.bottom };
				if(textArea.right > textArea.left)
				{
					CString name = m_script_items[scriptNode->second].name;
					::SetBkMode(draw->nmcd.hdc, TRANSPARENT);
					::SetTextColor(draw->nmcd.hdc, selected ? ThemeManager::SelectionTextColor() : ThemeManager::TextColor());
					::DrawTextW(draw->nmcd.hdc, name, -1, &textArea,
						DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
				}
			}
			HBRUSH backdrop = ::CreateSolidBrush(background);
			if(backdrop) { ::FillRect(draw->nmcd.hdc, &button, backdrop); ::DeleteObject(backdrop); }
			const bool hovered = item == m_script_info_hover || focused;
			const bool pressed = item == m_script_info_pressed && item == m_script_info_hover;
			const int inset = UiMetrics::ScaleForDpi(4, UiMetrics::DpiForWindow(m_hWnd));
			RECT circle = { button.left + inset, button.top + inset, button.right - inset, button.bottom - inset };
			const COLORREF color = selected ? ThemeManager::SelectionTextColor() : ThemeManager::AccentColor();
			HPEN pen = ::CreatePen(PS_SOLID, (std::max)(1, UiMetrics::ScaleForDpi(1, UiMetrics::DpiForWindow(m_hWnd))), color);
			HBRUSH brush = ::CreateSolidBrush(pressed ? ThemeManager::AccentColor() :
				hovered ? ThemeManager::HoverColor() : background);
			if(pen && brush)
			{
				HGDIOBJ oldPen = ::SelectObject(draw->nmcd.hdc, pen);
				HGDIOBJ oldBrush = ::SelectObject(draw->nmcd.hdc, brush);
				::Ellipse(draw->nmcd.hdc, circle.left, circle.top, circle.right, circle.bottom);
				::SelectObject(draw->nmcd.hdc, oldBrush);
				::SelectObject(draw->nmcd.hdc, oldPen);
				RECT iconLabel = circle;
				::SetBkMode(draw->nmcd.hdc, TRANSPARENT);
				::SetTextColor(draw->nmcd.hdc, pressed ? ThemeManager::SelectionTextColor() : color);
				::DrawTextW(draw->nmcd.hdc, L"i", 1, &iconLabel, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
			}
			if(brush) ::DeleteObject(brush);
			if(pen) ::DeleteObject(pen);
		}
	}
	return CDRF_DODEFAULT;
}

bool CTreeView::ScriptInfoRect(HTREEITEM item, RECT& bounds)
{
	if(!m_script_mode || item == NULL) return false;
	const auto found = m_script_nodes.find(item);
	if(found == m_script_nodes.end() || found->second >= m_script_items.size() ||
		m_script_items[found->second].isFolder || !GetItemRect(item, &bounds, FALSE)) return false;
	RECT client = {}; GetClientRect(&client);
	const int side = (std::min)(static_cast<int>(bounds.bottom - bounds.top), UiMetrics::ScaleForDpi(24, UiMetrics::DpiForWindow(m_hWnd)));
	const int margin = UiMetrics::ScaleForDpi(3, UiMetrics::DpiForWindow(m_hWnd));
	bounds.left = client.right - margin - side;
	bounds.right = bounds.left + side;
	bounds.top += ((bounds.bottom - bounds.top) - side) / 2;
	bounds.bottom = bounds.top + side;
	return bounds.left >= client.left;
}

HTREEITEM CTreeView::ScriptInfoAt(POINT point)
{
	if(!m_script_mode) return NULL;
	HTREEITEM item = HitTest(point, NULL);
	RECT bounds = {};
	if(item == NULL)
	{
		for(HTREEITEM visible = TreeView_GetFirstVisible(m_hWnd); visible != NULL;
			visible = TreeView_GetNextVisible(m_hWnd, visible))
		{
			RECT row = {};
			if(!GetItemRect(visible, &row, FALSE)) continue;
			if(point.y >= row.top && point.y < row.bottom) { item = visible; break; }
			if(row.top > point.y) break;
		}
	}
	return ScriptInfoRect(item, bounds) && ::PtInRect(&bounds, point) ? item : NULL;
}

void CTreeView::UpdateScriptInfoHover(HTREEITEM item)
{
	if(item == m_script_info_hover)
	{
		if(item == NULL && m_script_preview.IsVisible())
		{
			POINT cursor = {};
			if(::GetCursorPos(&cursor) && m_script_preview.Contains(cursor))
				KillTimer(kScriptPreviewHideTimer);
			else
				SetTimer(kScriptPreviewHideTimer, kScriptPreviewExitDelayMs);
		}
		return;
	}
	const HTREEITEM previous = m_script_info_hover;
	m_script_info_hover = item;
	KillTimer(kScriptPreviewShowTimer);
	KillTimer(kScriptPreviewHideTimer);
	if(item != NULL)
	{
		SetTimer(kScriptPreviewShowTimer, 450);
	}
	else if(m_script_preview.IsVisible())
	{
		POINT cursor = {};
		if(!::GetCursorPos(&cursor) || !m_script_preview.Contains(cursor))
			SetTimer(kScriptPreviewHideTimer, kScriptPreviewExitDelayMs);
	}
	if(previous) { RECT bounds = {}; if(ScriptInfoRect(previous, bounds)) ::InvalidateRect(m_hWnd, &bounds, FALSE); }
	if(item) { RECT bounds = {}; if(ScriptInfoRect(item, bounds)) ::InvalidateRect(m_hWnd, &bounds, FALSE); }
}

void CTreeView::HideScriptPreview()
{
	KillTimer(kScriptPreviewShowTimer);
	KillTimer(kScriptPreviewHideTimer);
	m_script_preview.Hide();
}

void CTreeView::HideScriptPreviewOnDeactivate()
{
	HideScriptPreview();
	UpdateScriptInfoHover(NULL);
}

CString CTreeView::ScriptPreviewSummary(const ScriptDescriptor& script)
{
	WIN32_FILE_ATTRIBUTE_DATA data = {};
	CString metadataPath(script.path); metadataPath.Replace(L'/', L'\\');
	if(metadataPath.Left(4) != L"\\\\?\\")
	{
		if(metadataPath.Left(2) == L"\\\\") metadataPath = CString(L"\\\\?\\UNC\\") + metadataPath.Mid(2);
		else if(metadataPath.GetLength() >= 3 && metadataPath[1] == L':' && metadataPath[2] == L'\\')
			metadataPath = CString(L"\\\\?\\") + metadataPath;
	}
	if(!::GetFileAttributesExW(metadataPath, GetFileExInfoStandard, &data)) return CString();
	const ULONGLONG size = (static_cast<ULONGLONG>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
	const CString cardPath = ScriptCards::ExternalCardPath(script.path);
	WIN32_FILE_ATTRIBUTE_DATA cardData = {};
	const bool cardExists = !cardPath.IsEmpty() && ::GetFileAttributesExW(cardPath, GetFileExInfoStandard, &cardData);
	// A card editor can preserve its file size and modification time. Read the
	// small external JSON on demand so such edits never leave a stale preview;
	// this does not hash the script during tree enumeration or painting.
	if(cardExists) return ScriptCards::ReadPreviewSummary(script.path);
	const ULONGLONG cardSize = (static_cast<ULONGLONG>(cardData.nFileSizeHigh) << 32) | cardData.nFileSizeLow;
	ScriptPreviewCache& cached = m_script_preview_cache[std::wstring(script.uid.GetString())];
	if(cached.path != script.path || cached.size != size || ::CompareFileTime(&cached.written, &data.ftLastWriteTime) != 0 ||
		cached.cardPath != cardPath || cached.cardExists != cardExists || cached.cardSize != cardSize ||
		::CompareFileTime(&cached.cardWritten, &cardData.ftLastWriteTime) != 0)
	{
		cached.path = script.path;
		cached.written = data.ftLastWriteTime;
		cached.size = size;
		cached.cardPath = cardPath;
		cached.cardWritten = cardData.ftLastWriteTime;
		cached.cardSize = cardSize;
		cached.cardExists = cardExists;
		cached.summary = ScriptCards::ReadPreviewSummary(script.path);
	}
	return cached.summary;
}

bool CTreeView::OpenScriptCardUid(const CString& uid)
{
	if(uid.IsEmpty() || !m_show_script_card) return false;
	for(const ScriptDescriptor& script : m_script_items)
		if(!script.isFolder && script.uid == uid)
		{
			HideScriptPreview();
			m_show_script_card(uid);
			return true;
		}
	return false;
}

LRESULT CTreeView::OnScriptPreviewTimer(UINT, WPARAM timer, LPARAM, BOOL& bHandled)
{
	if(timer == kScriptPreviewShowTimer)
	{
		KillTimer(timer);
		if(m_script_mode && m_script_info_hover)
		{
			RECT bounds = {};
			const auto found = m_script_nodes.find(m_script_info_hover);
			if(found != m_script_nodes.end() && found->second < m_script_items.size() &&
				ScriptInfoRect(m_script_info_hover, bounds))
			{
				const ScriptDescriptor& script = m_script_items[found->second];
				const CString summary = ScriptPreviewSummary(script);
				ClientToScreen(reinterpret_cast<POINT*>(&bounds));
				ClientToScreen(reinterpret_cast<POINT*>(&bounds) + 1);
				m_script_preview.Show(m_hWnd, bounds, script.uid,
					FbeSettings::Hotkeys::CommandTooltip(_Settings.m_hotkey_groups, ID_SCRIPT_BASE + script.commandId, script.name),
					summary.IsEmpty() ? FbeLoadRuntimeStringByKey(L"fbe.script_card.preview_empty", L"No description is available yet.") : summary,
					FbeLoadRuntimeStringByKey(L"fbe.script_card.preview_more", L"More details..."),
					[this](const CString& uid) { OpenScriptCardUid(uid); },
					[this](bool inside) {
						if(inside) { KillTimer(kScriptPreviewShowTimer); KillTimer(kScriptPreviewHideTimer); UpdateScriptInfoHover(NULL); }
						else SetTimer(kScriptPreviewHideTimer, kScriptPreviewExitDelayMs);
					});
			}
		}
		return 0;
	}
	if(timer == kScriptPreviewHideTimer)
	{
		KillTimer(timer);
		POINT cursor = {};
		if(::GetCursorPos(&cursor))
		{
			if(m_script_preview.Contains(cursor)) return 0;
			if(m_script_preview.ContainsTransition(cursor))
			{
				// The pointer may pause in the bridge without another mouse event.
				// Recheck until it reaches the popup or leaves the bridge.
				SetTimer(kScriptPreviewHideTimer, kScriptPreviewExitDelayMs);
				return 0;
			}
		}
		POINT local = cursor; ScreenToClient(&local);
		if(ScriptInfoAt(local) == NULL) m_script_preview.Hide();
		return 0;
	}
	bHandled = FALSE;
	return 0;
}

LRESULT CTreeView::OnScriptPreviewScroll(UINT message, WPARAM, LPARAM, BOOL& bHandled)
{
	HideScriptPreview();
	m_script_info_hover = NULL;
	if(message == WM_SIZE && m_script_mode) ::InvalidateRect(m_hWnd, NULL, FALSE);
	bHandled = FALSE;
	return 0;
}


static void MakeNode(TreeNode* parent, MSHTML::IHTMLDOMNodePtr elem, bool useElementTraversal = true);

static void MakeElementNode(TreeNode* parent, const MSHTML::IHTMLElementPtr& he,
			   const MSHTML::IElementTraversalPtr& traversal)
{
  /*_bstr_t		    nn(he->tagName);
  _bstr_t		    cn(he->className);
  if (U::scmp(nn,L"DIV")==0) {
    // at this point we are interested only in sections/subtitles/poems/stanzas
    int img=0;
    CString txt;
    if (U::scmp(cn,L"poem")==0 || U::scmp(cn,L"stanza")==0) {
      txt=FindTitle(elem);
      img=3;
    } 
	else if (U::scmp(cn,L"body")==0) {
      txt=AU::GetAttrCS(he,L"fbname");
      U::NormalizeInplace(txt);
      if (txt.IsEmpty())
	txt=FindTitle(elem);
      img=0;
    } else if (U::scmp(cn,L"section")==0) {
      txt=FindTitle(elem);
      img=0;
    } else if (U::scmp(cn,L"epigraph")==0 || U::scmp(cn,L"annotation")==0 ||
	       U::scmp(cn,L"history")==0 || U::scmp(cn,L"cite")==0)
    {
      img=0;
    } 
	// Modification by Pilgrim
	else if (U::scmp(cn,L"table")==0 || U::scmp(cn,L"tr")==0 || U::scmp(cn,L"th")==0 || U::scmp(cn,L"td")==0) {
		txt=FindTitle(elem);
		img=3;
	} 
	else if (U::scmp(cn,L"image")==0) {
		txt=GetImageFileName(elem);
		img=3;
	} 	
	else
	{
		elem=elem->firstChild;
		while ((bool)elem) 
		{

			MakeNode(parent,elem);
			elem=elem->nextSibling;
		}
		return;
	}      
    U::NormalizeInplace(txt);
    if (txt.IsEmpty())
      txt.Format(_T("<%s>"),(const TCHAR *)cn);
    parent=parent->Append(txt,img,he);
  } else if (U::scmp(nn,L"P")==0 && U::scmp(cn,L"subtitle")==0) {
    CString txt((const TCHAR *)he->innerText);
    U::NormalizeInplace(txt);
    if (txt.IsEmpty())
      txt=_T("<subtitle>");
    parent=parent->Append(txt,6,he);
  }*/

	_bstr_t cn(he->className);
	CElementDescriptor* ED = 0;
	if(_EDMnr.GetElementDescriptor(he, &ED) && ED->ViewInTree())
	{
		CString txt = ED->GetTitle(he);
		U::NormalizeInplace(txt);
		if(txt.IsEmpty())
			txt.Format(_T("<%s>"), (const TCHAR*)cn);
		parent = parent->Append(txt, ED->GetDTImageID(), he);
	}

	// The tree only uses elements. On MSHTML modes with element traversal,
	// avoid crossing COM for the text and comment nodes between them.
	MSHTML::IHTMLElementPtr child;
	if (traversal && SUCCEEDED(traversal->get_firstElementChild(&child)))
	{
		while (child)
		{
			MSHTML::IElementTraversalPtr siblingTraversal(child);
			MakeElementNode(parent, child, siblingTraversal);
			MSHTML::IHTMLElementPtr next;
			if (!siblingTraversal || FAILED(siblingTraversal->get_nextElementSibling(&next)))
			{
				MSHTML::IHTMLDOMNodePtr node(child);
				for (node = node->nextSibling; node; node = node->nextSibling)
					MakeNode(parent, node, false);
				return;
			}
			child = next;
		}
		return;
	}

	MSHTML::IHTMLDOMNodePtr node(he);
	for (node = node->firstChild; node; node = node->nextSibling)
		MakeNode(parent, node, false);
}

static void MakeNode(TreeNode* parent, MSHTML::IHTMLDOMNodePtr elem, bool useElementTraversal)
{
	if (elem->nodeType != 1) return;
	MSHTML::IHTMLElementPtr he(elem);
	MSHTML::IElementTraversalPtr traversal;
	if (useElementTraversal) traversal = he;
	MakeElementNode(parent, he, traversal);
}

static TreeNode  *GetDocTree(const MSHTML::IHTMLDocument2Ptr& view)
{
  TreeNode	*root=new TreeNode();
  try {
    MakeNode(root,view->body);
  }
  catch (_com_error&) {
  }
  if (!root->child) {
    delete root;
    return NULL;
  }
  return root;
}

static void  CompareTreesAndSet(TreeNode *n, CTreeItem ii, bool& fDisableRedraw,
                                bool presetExpandedDescendants = false) {
  bool	fH1=ii==TVI_ROOT ? ii.m_pTreeView->GetCount()>0 : ii.HasChildren()!=0;
  // walk them one by one and check
  CTreeItem   nc=fH1 ? ii.GetChild() : CTreeItem(NULL,ii.m_pTreeView);
  TreeNode    *ic=n->child;
  CString     text;
  while (ic && nc) {
    int img1=0, img2=0;
    // Read the caption and image together.  One extra character beyond the
    // expected caption distinguishes equality from a longer stored caption.
    const int expectedLength=ic->text.GetLength();
    if (expectedLength <= INT_MAX-2) {
      TVITEM item={}; item.hItem=nc; item.mask=TVIF_TEXT|TVIF_IMAGE|TVIF_SELECTEDIMAGE;
      item.cchTextMax=expectedLength+2; item.pszText=text.GetBufferSetLength(item.cchTextMax); item.pszText[0]=0;
      const BOOL got=ii.m_pTreeView->GetItem(&item); text.ReleaseBuffer();
      if (got) { img1=item.iImage; img2=item.iSelectedImage; }
      else { nc.GetImage(img1,img2); nc.GetText(text); }
    } else { nc.GetImage(img1,img2); nc.GetText(text); }
    if (text!=ic->text || img1!=ic->img) { // differ
      // copy the item here
      if (!fDisableRedraw) {
	ii.m_pTreeView->SetRedraw(FALSE);
	fDisableRedraw=true;
      }
      nc.SetImage(ic->img,ic->img);
      nc.SetText(ic->text);
    } 
    MSHTML::IHTMLElement    *od=(MSHTML::IHTMLElement *)nc.GetData();
    if (od)
      od->Release();
    if (ic->pos)
      ic->pos->AddRef();
    nc.SetData((LPARAM)ic->pos);
    CompareTreesAndSet(ic, nc, fDisableRedraw, presetExpandedDescendants);
    ic=ic->next;
    nc=nc.GetNextSibling();
  }
  CTreeItem next;
  if ((nc || ic) && !fDisableRedraw) {
    ii.m_pTreeView->SetRedraw(FALSE);
    fDisableRedraw=true;
  }
  while (nc) { // remove extra children, staring with ic
    next=nc.GetNextSibling();
    nc.Delete();
    nc=next;
  }
  while (ic) { // append children to ii
    if (presetExpandedDescendants && ii != TVI_ROOT && ic->child) {
      TVINSERTSTRUCT item = {};
      item.hParent = ii;
      item.hInsertAfter = TVI_LAST;
      item.item.mask = TVIF_TEXT | TVIF_IMAGE | TVIF_SELECTEDIMAGE | TVIF_STATE;
      item.item.pszText = const_cast<LPWSTR>(ic->text.GetString());
      item.item.iImage = item.item.iSelectedImage = ic->img;
      item.item.state = item.item.stateMask = TVIS_EXPANDED | TVIS_EXPANDEDONCE;
      nc = ii.m_pTreeView->InsertItem(&item);
    } else {
      nc=ii.AddTail(ic->text,ic->img);
    }
    if (ic->pos)
      ic->pos->AddRef();
    nc.SetData((LPARAM)ic->pos);
    if (ic->child)
      CompareTreesAndSet(ic, nc, fDisableRedraw, presetExpandedDescendants);
    ic=ic->next;
  }
}

void CTreeView::GetDocumentStructure(const MSHTML::IHTMLDocument2Ptr& view, bool presetExpandedDescendants) {
  InvalidateStructurePath();
  m_current_path.clear();
  m_current_item = NULL;
  m_identity_index.clear();
  m_last_lookup_item=0;

  TreeNode  *root=GetDocTree(view);
  if (!root) {
		m_current_item = NULL;
    SetRedraw(FALSE);
    DeleteAllItems();
    SetRedraw(TRUE);
    return;
  }
  bool	fDisableRedraw=false;
  CompareTreesAndSet(root, CTreeItem(TVI_ROOT, this), fDisableRedraw, presetExpandedDescendants && GetCount() == 0);
  if (fDisableRedraw)
    SetRedraw(TRUE);
  delete root;
	RebuildStructureIndex();
	RefreshStructurePosition(view);
}

void CTreeView::UpdateAll()
{
	::SendMessage(m_main_window, WM_COMMAND, TreeCommandWParam(IDN_TREE_UPDATE_ME), (LPARAM)m_hWnd);
}

void  CTreeView::UpdateDocumentStructure(const MSHTML::IHTMLDocument2Ptr& v,MSHTML::IHTMLDOMNodePtr node) {
  MSHTML::IHTMLElementPtr     ce(node);

  /*CTreeItem selected_item = GetFirstSelectedItem();
  MSHTML::IHTMLElementPtr selected_elem;
  if(!selected_item.IsNull() && selected_item.GetData())
  {
	  selected_elem = (MSHTML::IHTMLElement*)selected_item.GetData();
  }*/

  CTreeItem   ii(LocatePosition(ce));

  if (ii==TVI_ROOT) { // huh?
    GetDocumentStructure(v);
    return;
  }

  MSHTML::IHTMLElementPtr   jj((MSHTML::IHTMLElement *)ii.GetData());

  // shortcut for the most common situation
  // all changes confined to a P, which is not in the title
  if (U::scmp(jj->tagName,L"DIV")==0 && U::scmp(node->nodeName,L"P")==0) {
	  MSHTML::IHTMLElementPtr   tn(U::FindTitleNode(jj));
    if (!(bool)tn || (tn!=ce && tn->contains(ce)!=VARIANT_TRUE))
      return;

	// ???? ???????? ????????? ?????? ? ?????????, ?? ?????? ?????? ????? ?????????
	if ((bool)tn && (tn==ce || tn->contains(ce)==VARIANT_TRUE))
	{
		CString txt = (wchar_t*)tn->innerText;
		U::NormalizeInplace(txt);
		if(txt.IsEmpty()) txt.Format(L"<%s>", static_cast<LPCWSTR>(_bstr_t(jj->className)));
		ii.SetText(txt);
		return;
	}
  }

  TreeNode nn;

  try
  {
	MakeNode(&nn,jj);
  }
  catch(_com_error&){ return; }
	if(!nn.child) { GetDocumentStructure(v); return; }
  
  bool	fDisableRedraw=false;
  // check the item itself
  CString text;
  int	  img1,img2;
  ii.GetImage(img1,img2);
  ii.GetText(text);
  if (text!=nn.child->text || img1!=nn.child->img) { // differ
    // copy the item here
    SetRedraw(FALSE);
    fDisableRedraw=true;
    ii.SetImage(nn.child->img,nn.child->img);
    ii.SetText(nn.child->text);
  }

  InvalidateStructurePath();
  m_current_path.clear();
  m_current_item = NULL;
  m_last_lookup_item = NULL;
	UpdateStructureIndex(ii.GetChild(), false);
  CompareTreesAndSet(nn.child,ii,fDisableRedraw);
	UpdateStructureIndex(ii.GetChild(), true);
  if (fDisableRedraw)
    SetRedraw(TRUE);
	RefreshStructurePosition(v);

 /* if((bool)selected_elem)
  {
	  SelectElement(selected_elem);
  }*/
  
}

BOOL CTreeView::PreTranslateMessage(MSG* pMsg)
{
  pMsg;
  return FALSE;
}

LRESULT CTreeView::OnCreate(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
  // "CTreeViewCtrl::OnCreate()"
  LRESULT lRet = DefWindowProc(uMsg, wParam, lParam);
	SendMessage(TVM_SETEXTENDEDSTYLE, TVS_EX_DOUBLEBUFFER, TVS_EX_DOUBLEBUFFER);
  
  // "OnInitialUpdate"
  m_ImageList.CreateFromImage(IDB_STRUCTURE,16,32,RGB(255,0,255),IMAGE_BITMAP);
	const UINT dpi = UiMetrics::DpiForWindow(m_hWnd);
	  m_script_image_size = UiMetrics::ScaleForDpi(ScriptImageSize(), _Settings.InterfaceIconDpi(dpi));
	  m_scriptImageList.Create(m_script_image_size,m_script_image_size,ILC_COLOR32|ILC_MASK,16,8);
  SetImageList(m_ImageList,TVSIL_NORMAL);

  SetScrollTime(1);
  FillEDMnr();
	UpdateDocumentImageScale(dpi);

  
  bHandled = TRUE;
  
  return lRet;
}

LRESULT CTreeView::OnDestroy(UINT /* unused: uMsg */, WPARAM /* unused: wParam */, LPARAM /* unused: lParam */, BOOL& bHandled)
{
	HideScriptPreview();
  SetImageList(NULL,TVSIL_NORMAL);
  m_scriptImageList.Destroy();
	m_scaledDocumentImages.Destroy();
  m_ImageList.Destroy();
/*  delete m_bodyED;
  delete m_sectionED;
  delete m_imageED;
  delete m_poemED;*/
  
  // Say that we didn't handle it so that the treeview and anyone else
  //  interested gets to handle the message
  bHandled = FALSE;
  return 0;
}

LRESULT CTreeView::OnClick(UINT /* unused: uMsg */, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
	UINT hitFlags = 0;
	HitTest(CPoint(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)), &hitFlags);
	if(hitFlags & TVHT_ONITEMBUTTON)
	{
		bHandled = FALSE;
		return 0;
	}
	if(m_script_mode)
	{
		POINT point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
		const HTREEITEM info = ScriptInfoAt(point);
		if(info != NULL)
		{
			m_script_info_pressed = info;
			UpdateScriptInfoHover(info);
			::SetCapture(m_hWnd);
			RECT bounds = {};
			if(ScriptInfoRect(info, bounds)) ::InvalidateRect(m_hWnd, &bounds, FALSE);
			bHandled = TRUE;
			return 0;
		}
	}
	bHandled = SetMultiSelection(static_cast<UINT>(wParam), lParam);
  // check if we are going to hit an item
  /*UINT	  flags=0;
  CTreeItem ii(HitTest(CPoint(LOWORD(lParam),HIWORD(lParam)),&flags));
  if (flags&TVHT_ONITEM && !ii.IsNull()) { // try to select and expand it
    CTreeItem	sel(GetSelectedItem());
    if (sel!=ii)
      ii.Select();
    if (!(ii.GetState(TVIS_EXPANDED)&TVIS_EXPANDED))
      ii.Expand();
    SetFocus();
  } //else*/
    //bHandled=FALSE;
  return 0;
}

LRESULT CTreeView::OnDblClick(UINT /* unused: uMsg */, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
	UINT hitFlags = 0;
	HitTest(CPoint(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)), &hitFlags);
	if(hitFlags & TVHT_ONITEMBUTTON)
	{
		bHandled = TRUE;
		return DefWindowProc(WM_LBUTTONDOWN, wParam, lParam);
	}
	if(m_script_mode)
	{
		POINT point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
		if(ScriptInfoAt(point) != NULL) return 0;
		UINT flags = 0;
		CTreeItem item(HitTest(CPoint(LOWORD(lParam), HIWORD(lParam)), &flags), this);
		if((flags & TVHT_ONITEM) && !item.IsNull())
		{
			SelectItem(item);
			const ScriptDescriptor* script = SelectedScript();
			if(script != NULL && script->isFolder) item.Expand((item.GetState(TVIS_EXPANDED) & TVIS_EXPANDED) ? TVE_COLLAPSE : TVE_EXPAND);
			else RunSelectedScript();
		}
		return 0;
	}
  // check if we double-clicked an already selected item item
  UINT	  flags=0;
  CTreeItem ii(HitTest(CPoint(LOWORD(lParam),HIWORD(lParam)),&flags));
  if (flags&TVHT_ONITEM && !ii.IsNull() && ii==GetSelectedItem())
    ::SendMessage(m_main_window,WM_COMMAND,TreeCommandWParam(IDN_TREE_CLICK),(LPARAM)m_hWnd);
  return 0;
}

namespace {
class TreeExpansionRedraw {
  CTreeView& m_tree;
  bool m_disabled = false;
  bool m_restoreScroll = false;
public:
  explicit TreeExpansionRedraw(CTreeView& tree) : m_tree(tree) {}
  void Suspend() {
    if (m_disabled) return;
    m_disabled = true;
    m_tree.SetRedraw(FALSE);
    // Let the control size its scrollbars once, after all branch states
    // have changed. The previous scroll policy is restored before painting.
    m_restoreScroll = !(m_tree.GetStyle() & TVS_NOSCROLL);
    if (m_restoreScroll) m_tree.ModifyStyle(0, TVS_NOSCROLL);
  }
  ~TreeExpansionRedraw() {
    if (!m_disabled) return;
    if (m_restoreScroll) m_tree.ModifyStyle(TVS_NOSCROLL, 0);
    m_tree.SetRedraw(TRUE);
    m_tree.RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME);
  }
};
}

static void RecursiveExpand(CTreeItem parent, bool recursive, TreeExpansionRedraw& redraw, bool initial) {
  for (CTreeItem ch = parent.GetChild(); !ch.IsNull(); ch = ch.GetNextSibling()) {
    if (!ch.HasChildren())
      continue;
    // On a fresh tree, set the state of hidden descendants before expanding
    // the root with a command. The command exposes the whole visible branch.
    if (initial && recursive) RecursiveExpand(ch, true, redraw, true);
    if (!(ch.GetState(TVIS_EXPANDED)&TVIS_EXPANDED)) {
      redraw.Suspend();
      if (initial && parent != TVI_ROOT) {
        constexpr UINT expanded = TVIS_EXPANDED | TVIS_EXPANDEDONCE;
        ch.SetState(expanded, expanded);
      } else {
        ch.Expand();
      }
    }
    if (!initial && recursive) RecursiveExpand(ch, true, redraw, false);
  }
}

void CTreeView::ExpandBranches(bool recursive, bool initial)
{
  if (!GetCount()) return;
  TreeExpansionRedraw redraw(*this);
  RecursiveExpand(CTreeItem(TVI_ROOT, this), recursive, redraw, initial);
}

LRESULT CTreeView::OnChar(UINT /* unused: uMsg */, WPARAM wParam, LPARAM /* unused: lParam */, BOOL& bHandled)
{
  switch (wParam) {
  case VK_RETURN: // swallow
    break;
  case '*': // expand the entire tree
    ExpandBranches(true);
    break;
  default: // pass to control
    bHandled=FALSE;
  }
  bHandled=FALSE;
  return 0;
}

LRESULT CTreeView::OnKeyDown(UINT /* unused: uMsg */, WPARAM wParam, LPARAM /* unused: lParam */, BOOL& bHandled)
{  
	if(m_script_dragging && wParam == VK_ESCAPE)
	{
		m_script_dragging = false;
		if(m_script_drag_handler) m_script_drag_handler(2, POINT{}, m_script_drag_uids);
		m_script_drag_uids.clear();
		if(::GetCapture() == m_hWnd) ::ReleaseCapture();
		bHandled = TRUE;
		return 0;
	}
	if(!m_script_mode && wParam == 'A' && (GetKeyState(VK_CONTROL) & 0x8000))
	{
		SelectAllVisibleItems();
		bHandled = TRUE;
		return 0;
	}
	if(m_script_mode && wParam == VK_RETURN)
	{
		if((::GetKeyState(VK_MENU) & 0x8000) != 0)
		{
			ShowSelectedScriptCard();
			bHandled = TRUE;
			return 0;
		}
		const ScriptDescriptor* script = SelectedScript();
		if(script != NULL && script->isFolder) {
			CTreeItem item = GetSelectedItem(); item.Expand((item.GetState(TVIS_EXPANDED) & TVIS_EXPANDED) ? TVE_COLLAPSE : TVE_EXPAND);
		} else RunSelectedScript();
		bHandled = TRUE;
		return 0;
	}
	if(m_script_mode && wParam == 'F' && (GetKeyState(VK_CONTROL) & 0x8000) && ::IsWindow(m_script_search_window))
	{
		::SetFocus(m_script_search_window);
		bHandled = TRUE;
		return 0;
	}
  if (wParam==VK_RETURN)
    ::PostMessage(m_main_window,WM_COMMAND,TreeCommandWParam(IDN_TREE_RETURN),(LPARAM)m_hWnd);

  if ( (wParam==VK_UP || wParam==VK_DOWN) && GetKeyState( VK_SHIFT )&0x8000)
	{
		// Initialize the reference item if this is the first shift selection
		if( !m_hItemFirstSel )
		{
			m_hItemFirstSel = GetSelectedItem();
			ClearSelection();
		}

		// Find which item is currently selected
		HTREEITEM hItemPrevSel = GetSelectedItem();

		HTREEITEM hItemNext;
		if ( wParam==VK_UP )
			hItemNext = GetPrevVisibleItem( hItemPrevSel );
		else
			hItemNext = GetNextVisibleItem( hItemPrevSel );

		if ( hItemNext )
		{
			// Determine if we need to reselect previously selected item
			BOOL bReselect =
				!( GetItemState( hItemNext, TVIS_SELECTED ) & TVIS_SELECTED );

			// Select the next item - this will also deselect the previous item
			SelectItem( hItemNext );

			// Reselect the previously selected item
			if ( bReselect )
				SetItemState( hItemPrevSel, TVIS_SELECTED, TVIS_SELECTED );
		}
		bHandled=TRUE;
		return 0;
	}
	else if( wParam >= VK_SPACE )
	{
		m_hItemFirstSel = NULL;
		ClearSelection();
	}
	
  
  bHandled=FALSE;
  return 0;
}

LRESULT CTreeView::OnBegindrag(int /* unused: idCtrl */, LPNMHDR mhdr, BOOL& bHandled)
{
	if(m_script_mode)
	{
		const LPNMTREEVIEW drag = reinterpret_cast<LPNMTREEVIEW>(mhdr);
		const auto found = drag ? m_script_nodes.find(drag->itemNew.hItem) : m_script_nodes.end();
		if(found != m_script_nodes.end() && found->second < m_script_items.size() &&
			!m_script_items[found->second].isFolder && m_script_drag_handler)
		{
			if((GetItemState(drag->itemNew.hItem, TVIS_SELECTED) & TVIS_SELECTED) == 0) SelectItem(drag->itemNew.hItem);
			m_script_drag_uids.clear();
			for(const auto* script : SelectedScripts()) m_script_drag_uids.push_back(script->uid);
			if(!m_script_drag_uids.empty()) { m_script_dragging = true; SetCapture(); }
		}
		bHandled = TRUE;
		return 0;
	}
	LPNMTREEVIEW pnmtv = (LPNMTREEVIEW) mhdr;
	
	m_move_from.m_hTreeItem = pnmtv->itemNew.hItem;	
	
	m_himlDrag = TreeView_CreateDragImage(*this, pnmtv->itemNew.hItem);
	ImageList_BeginDrag(this->m_himlDrag, 0, 0, 0);
	ImageList_DragEnter(*this, pnmtv->ptDrag.x,pnmtv->ptDrag.y);
    SetCapture();
	m_drag = true;
	bHandled = false;
	return 0;
}

LRESULT CTreeView::OnLButtonUp(UINT, WPARAM, LPARAM lParam, BOOL& bHandled)
{
	if(m_script_mode)
	{
		if(m_script_dragging)
		{
			POINT point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
			::ClientToScreen(m_hWnd, &point);
			m_script_dragging = false;
			if(::GetCapture() == m_hWnd) ::ReleaseCapture();
			if(m_script_drag_handler) m_script_drag_handler(1, point, m_script_drag_uids);
			m_script_drag_uids.clear();
			bHandled = TRUE;
			return 0;
		}
		const HTREEITEM pressed = m_script_info_pressed;
		m_script_info_pressed = NULL;
		if(pressed != NULL)
		{
			const POINT point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
			const bool activate = ScriptInfoAt(point) == pressed;
			if(::GetCapture() == m_hWnd) ::ReleaseCapture();
			RECT bounds = {};
			if(ScriptInfoRect(pressed, bounds)) ::InvalidateRect(m_hWnd, &bounds, FALSE);
			if(activate)
			{
				const auto found = m_script_nodes.find(pressed);
				if(found != m_script_nodes.end() && found->second < m_script_items.size())
					OpenScriptCardUid(m_script_items[found->second].uid);
			}
		}
		bHandled = pressed != NULL;
		return 0;
	}
	if(m_drag)
	{
		EndDrag();
		::SendMessage(m_main_window,WM_COMMAND,TreeCommandWParam(IDN_TREE_MOVE_ELEMENT),(LPARAM)m_hWnd);
	}
	bHandled = false;
	return 0;
}

LRESULT CTreeView::OnCaptureChanged(UINT, WPARAM, LPARAM, BOOL& bHandled)
{
	if(m_script_dragging)
	{
		m_script_dragging = false;
		if(m_script_drag_handler) m_script_drag_handler(2, POINT{}, m_script_drag_uids);
		m_script_drag_uids.clear();
	}
	const HTREEITEM pressed = m_script_info_pressed;
	m_script_info_pressed = NULL;
	RECT bounds = {};
	if(pressed != NULL && ScriptInfoRect(pressed, bounds)) ::InvalidateRect(m_hWnd, &bounds, FALSE);
	bHandled = FALSE;
	return 0;
}

LRESULT CTreeView::OnMouseMove(UINT, WPARAM, LPARAM lParam, BOOL& bHandled)
{
	if(m_script_mode)
	{
		if(m_script_dragging)
		{
			POINT point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
			::ClientToScreen(m_hWnd, &point);
			if(m_script_drag_handler) m_script_drag_handler(0, point, m_script_drag_uids);
			bHandled = TRUE;
			return 0;
		}
		TRACKMOUSEEVENT tracking = { sizeof(tracking), TME_LEAVE, m_hWnd, 0 };
		::TrackMouseEvent(&tracking);
		POINT point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
		UpdateScriptInfoHover(ScriptInfoAt(point));
		// Hover bookkeeping must not swallow native scrollbar tracking messages.
		bHandled = FALSE;
		return 0;
	}
	if(m_drag)
	{
		POINTS Pos = MAKEPOINTS(lParam);
		POINT point;
		point.x = Pos.x;
		point.y = Pos.y;

		ImageList_DragMove(Pos.x, Pos.y);
		UINT		flags;
		CTreeItem	hitem(this->HitTest(point, &flags), this);		
		if (!hitem.IsNull())
		{
			if(IsDropChangePosition(flags, hitem))
			{		
				CImageList::DragShowNolock(FALSE);
				if(IsParent(m_move_from, hitem))
				{
					SetItemImage(m_move_to, m_drop_item_nimage, m_drop_item_nimage);	
					GetItemImage(hitem, m_drop_item_nimage, m_drop_item_nimage);
					m_insert_type = CTreeView::none;	
					SelectItem(hitem);
				}
                else if(flags & TVHT_ONITEMICON)
				{
					SetItemImage(m_move_to, m_drop_item_nimage, m_drop_item_nimage);
					GetItemImage(hitem, m_drop_item_nimage, m_drop_item_nimage);
					SetItemImage(hitem, m_drop_item_nimage + 1, m_drop_item_nimage + 1);
					m_insert_type = CTreeView::sibling;
					SelectItem(hitem);
				}
				else if(flags & TVHT_ONITEMLABEL)
				{
					SetItemImage(m_move_to, m_drop_item_nimage, m_drop_item_nimage);
					GetItemImage(hitem, m_drop_item_nimage, m_drop_item_nimage);
					SetItemImage(hitem, m_drop_item_nimage + 2, m_drop_item_nimage + 2);				
					m_insert_type = CTreeView::child;
					SelectItem(hitem);
				}
				else
				{
					SetItemImage(m_move_to, m_drop_item_nimage, m_drop_item_nimage);	
					GetItemImage(hitem, m_drop_item_nimage, m_drop_item_nimage);
					m_insert_type = CTreeView::none;										
				}
				m_move_to.m_hTreeItem = hitem;
				
				CImageList::DragShowNolock(TRUE);
			}
			else
			{
				//SetItemImage(m_move_to, m_drop_item_nimage, m_drop_item_nimage);
			}		
		}
	}
	
	bHandled = false;
	return 0;	
}

LRESULT CTreeView::OnMouseLeave(UINT, WPARAM, LPARAM, BOOL&)
{
	UpdateScriptInfoHover(NULL);
	return 0;
}

LRESULT CTreeView::OnSetCursor(UINT, WPARAM, LPARAM, BOOL& bHandled)
{
	POINT point = {};
	::GetCursorPos(&point);
	ScreenToClient(&point);
	if(ScriptInfoAt(point) != NULL)
	{
		::SetCursor(::LoadCursor(NULL, IDC_HAND));
		bHandled = TRUE;
		return TRUE;
	}
	bHandled = FALSE;
	return FALSE;
}

LRESULT CTreeView::OnRClick(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM lParam, BOOL& bHandled)
{
	if(m_script_mode)
	{
		UINT flags = 0; CTreeItem item(HitTest(CPoint(LOWORD(lParam), HIWORD(lParam)), &flags), this);
		if(!item.IsNull() && (flags & TVHT_ONITEM)) SelectScriptContextItem(item);
		bHandled = TRUE;
		return 0;
	}
	if(m_drag)
	{
		EndDrag();
	}
	UINT flags = 0;
	CTreeItem htItem(HitTest(CPoint(LOWORD(lParam),HIWORD(lParam)),&flags), this);
	if(!htItem.GetState(TVIS_SELECTED))
	{
		ClearSelection();
		SelectItem(htItem);
	}
	bHandled = FALSE;
    return 0;
 }

LRESULT CTreeView::OnContextMenu(UINT /*uMsg*/, WPARAM /* unused: wParam */, LPARAM lParam, BOOL& /*bHandled*/)
{
	if(m_script_mode)
	{
		CPoint point = (CPoint)lParam;
		CTreeItem item;
		if(point.x == -1 && point.y == -1)
		{
			item = GetSelectedItem();
			CRect selected;
			if(item.IsNull() || !GetItemRect(item, &selected, TRUE)) return 0;
			point = selected.CenterPoint(); ClientToScreen(&point);
		}
		else
		{
			CPoint client(point); ScreenToClient(&client);
			item = CTreeItem(HitTest(client, NULL), this);
		}
		if(item.IsNull()) return 0;
		SelectScriptContextItem(item);
		const std::map<HTREEITEM, size_t>::const_iterator target = m_script_nodes.find(item);
		if(target == m_script_nodes.end() || target->second >= m_script_items.size() || m_script_items[target->second].isFolder) return 0;
		const std::vector<const ScriptDescriptor*> scripts = SelectedScripts();
		if(scripts.empty()) return 0;
		++m_script_popup_invocations;
		const bool multiple = scripts.size() > 1;
		const bool allFavorites = SelectedScriptsAreAllFavorites();
		m_script_popup_run_enabled = !multiple;
		m_script_popup_open_enabled = !multiple;
		CMenu menu; menu.CreatePopupMenu();
		menu.AppendMenu(MF_STRING | (multiple ? MF_GRAYED : 0), NavigationPopupRunScript, FbeLoadRuntimeStringByKey(L"fbe.document_tree.scripts.run", L"Run"));
		menu.AppendMenu(MF_STRING | (multiple ? MF_GRAYED : 0), NavigationPopupAboutScript,
			FbeLoadRuntimeStringByKey(L"fbe.script_card.about", L"About script..."));
		menu.AppendMenu(MF_SEPARATOR);
		m_script_popup_favorite_label = FbeLoadRuntimeStringByKey(allFavorites ? L"fbe.document_tree.scripts.remove_favorite" : L"fbe.document_tree.scripts.add_favorite",
			allFavorites ? L"★ Remove from favorites" : L"★ Add to favorites");
		menu.AppendMenu(MF_STRING, NavigationPopupToggleFavorite, m_script_popup_favorite_label);
		menu.AppendMenu(MF_SEPARATOR);
		AppendScriptToolbarMenu(menu);
		menu.AppendMenu(MF_SEPARATOR);
		menu.AppendMenu(MF_STRING | (multiple ? MF_GRAYED : 0), NavigationPopupOpenLocation, FbeLoadRuntimeStringByKey(L"fbe.document_tree.scripts.open_location", L"Open file location"));
		const UINT command = menu.TrackPopupMenu(TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD, point.x, point.y, m_hWnd);
		ExecuteScriptPopupCommand(command);
		return 1;
	}
	CPoint ptMousePos = (CPoint)lParam;
		
	// i	f Shift-F10
	if (ptMousePos.x == -1 && ptMousePos.y == -1)
	{
		ptMousePos = (CPoint)GetMessagePos();		
	}

	ScreenToClient(&ptMousePos);

	UINT uFlags;
	CTreeItem htItem(HitTest( ptMousePos, &uFlags ), this);

	if( htItem.IsNull() )
		return 0;

	//m_hActiveItem = htItem;

	HMENU menu;
	HMENU pPopup;

	// the font popup is stored in a resource
	menu = ::LoadMenu(_Module.GetResourceInstance(), MAKEINTRESOURCEW(IDR_DOCUMENT_TREE));
	pPopup = ::GetSubMenu(menu, 0);
	ApplyRuntimeDocumentTreeMenuLocalization(pPopup);
	ClientToScreen(&ptMousePos);
	::TrackPopupMenu(pPopup, TPM_LEFTALIGN, ptMousePos.x, ptMousePos.y, 0, *this, 0);

	return 1;
}

void CTreeView::SetScriptCatalog(const std::vector<ScriptDescriptor>& items, const std::vector<ScriptTreeVisual>& visuals, const std::vector<ScriptTreeToolbarTarget>& toolbars,
	const std::function<bool(const std::vector<CString>&, const CString&)>& addToToolbar,
	const std::function<void(const CString&)>& openLocation,
	const std::function<void(UINT)>& runScript)
{
	if(m_script_mode && m_script_filter.IsEmpty()) CaptureScriptExpansions();
	LoadFavoriteScripts();
	const bool refreshImages = m_script_images.size() != items.size() || !ScriptVisualsMatch(m_script_visuals, visuals, items.size());
	HideScriptPreview();
	m_script_preview_cache.clear();
	m_script_items = items; m_script_visuals = visuals; m_script_toolbars = toolbars; m_add_scripts_to_toolbar = addToToolbar; m_open_script_location = openLocation; m_run_script = runScript;
	bool rebound = false;
	for(size_t favorite = 0; favorite < m_favorite_scripts.size(); ++favorite)
	{
		const ScriptDescriptor* match = NULL;
		for(size_t index = 0; index < m_script_items.size(); ++index)
			if(!m_script_items[index].isFolder && m_script_items[index].uid == m_favorite_scripts[favorite].first) { match = &m_script_items[index]; break; }
		if(match == NULL && !m_favorite_scripts[favorite].second.IsEmpty())
			for(size_t index = 0; index < m_script_items.size(); ++index)
				if(!m_script_items[index].isFolder && !m_script_items[index].uid.IsEmpty() &&
					m_script_items[index].relativePath.CompareNoCase(m_favorite_scripts[favorite].second) == 0) { match = &m_script_items[index]; break; }
		if(match != NULL && (m_favorite_scripts[favorite].first != match->uid || m_favorite_scripts[favorite].second != match->relativePath))
		{ m_favorite_scripts[favorite] = std::make_pair(match->uid, match->relativePath); rebound = true; }
	}
	if(rebound) SaveFavoriteScripts();
	if(refreshImages)
	{
		PrepareScriptImages();
	}
	if(m_script_mode) RebuildScriptTree();
}

void CTreeView::SetScriptToolbarTargets(const std::vector<ScriptTreeToolbarTarget>& toolbars) { m_script_toolbars = toolbars; }

void CTreeView::AppendScriptToolbarMenu(HMENU menu) const
{
	CString label = FbeLoadRuntimeStringByKey(L"fbe.document_tree.scripts.add_to_toolbar", L"Add to toolbar >");
	if(!m_script_toolbars.empty() && m_script_toolbars.size() <= 3)
	{
		for(size_t index = 0; index < m_script_toolbars.size(); ++index)
			::AppendMenu(menu, MF_STRING, NavigationPopupAddToolbarBase + static_cast<UINT>(index), m_script_toolbars[index].name);
		return;
	}
	HMENU submenu = ::CreatePopupMenu();
	if(submenu == NULL) return;
	for(size_t index = 0; index < m_script_toolbars.size(); ++index)
		::AppendMenu(submenu, MF_STRING, NavigationPopupAddToolbarBase + static_cast<UINT>(index), m_script_toolbars[index].name);
	if(m_script_toolbars.empty())
		::AppendMenu(submenu, MF_STRING | MF_GRAYED, 0, FbeLoadRuntimeStringByKey(L"fbe.document_tree.scripts.no_toolbars", L"No script toolbars"));
	if(!::AppendMenu(menu, MF_POPUP | MF_STRING, reinterpret_cast<UINT_PTR>(submenu), label)) ::DestroyMenu(submenu);
}

void CTreeView::SetScriptFilter(const CString& filter)
{
	CString normalized(filter); normalized.Trim();
	if(normalized == m_script_filter) return;
	if(m_script_filter.IsEmpty() && !normalized.IsEmpty() && m_script_mode) CaptureScriptExpansions();
	m_script_filter = normalized;
	if(m_script_mode) RebuildScriptTree();
}

bool CTreeView::IsFavoriteScript(const CString& uid) const
{
	for(size_t index = 0; index < m_favorite_scripts.size(); ++index)
		if(m_favorite_scripts[index].first == uid) return true;
	return false;
}

HTREEITEM CTreeView::FavoriteScriptTreeItem(const CString& uid) const
{
	if(m_favorite_group == NULL) return NULL;
	for(std::map<HTREEITEM, size_t>::const_iterator item = m_script_nodes.begin(); item != m_script_nodes.end(); ++item)
		if(item->second < m_script_items.size() && m_script_items[item->second].uid == uid && GetParentItem(item->first) == m_favorite_group) return item->first;
	return NULL;
}

HTREEITEM CTreeView::FindScriptTreeItem(const CString& relativePath) const
{
	for(std::map<HTREEITEM, size_t>::const_iterator it = m_script_nodes.begin(); it != m_script_nodes.end(); ++it)
		if(it->second < m_script_items.size() && m_script_items[it->second].relativePath == relativePath &&
			(m_favorite_group == NULL || GetParentItem(it->first) != m_favorite_group)) return it->first;
	return NULL;
}

bool CTreeView::HasScriptTreeParent(const CString& relativePath, const CString& parentRelativePath) const
{
	const HTREEITEM item = FindScriptTreeItem(relativePath);
	const HTREEITEM parent = FindScriptTreeItem(parentRelativePath);
	return item != NULL && parent != NULL && GetParentItem(item) == parent;
}

bool CTreeView::HasScriptToolbarTarget(const CString& id, const CString& name) const
{
	for(size_t index = 0; index < m_script_toolbars.size(); ++index)
		if(m_script_toolbars[index].id == id && m_script_toolbars[index].name == name) return true;
	return false;
}

int CTreeView::ScriptTreeImage(HTREEITEM item) const
{
	int normal = 0, selected = 0;
	return item != NULL && GetItemImage(item, normal, selected) ? normal : -1;
}

bool CTreeView::GetScriptTreeMetrics(int& imageSize, int& itemHeight, int& indent, bool& legacyExpanders) const
{
	imageSize = 0;
	itemHeight = GetItemHeight();
	indent = GetIndent();
	legacyExpanders = m_script_mode;
	if(!m_scriptImageList.IsNull())
	{
		IMAGEINFO image = {};
		if(::ImageList_GetImageInfo(m_scriptImageList, 0, &image))
			imageSize = image.rcImage.right - image.rcImage.left;
	}
	return m_script_mode && imageSize > 0 && itemHeight >= imageSize && indent >= imageSize;
}

bool CTreeView::ExecuteScriptPopupCommand(UINT command)
{
	const std::vector<const ScriptDescriptor*> scripts = SelectedScripts();
	if(scripts.empty()) return false;
	if(command == NavigationPopupRunScript) { if(scripts.size() != 1) return false; RunSelectedScript(); return true; }
	if(command == NavigationPopupAboutScript) return ShowSelectedScriptCard();
	if(command == NavigationPopupToggleFavorite)
	{
		const bool remove = SelectedScriptsAreAllFavorites();
		for(size_t index = 0; index < scripts.size(); ++index)
		{
			const ScriptDescriptor* script = scripts[index];
			if(remove)
			{
				for(std::vector<std::pair<CString, CString> >::iterator item = m_favorite_scripts.begin(); item != m_favorite_scripts.end(); ++item)
					if(item->first == script->uid) { m_favorite_scripts.erase(item); break; }
			}
			else if(!IsFavoriteScript(script->uid)) m_favorite_scripts.push_back(std::make_pair(script->uid, script->relativePath));
		}
		SaveFavoriteScripts(); RebuildScriptTree();
		return true;
	}
	if(command == NavigationPopupOpenLocation) { if(scripts.size() != 1) return false; if(m_open_script_location) m_open_script_location(scripts[0]->path); return true; }
	if(command >= NavigationPopupAddToolbarBase && command - NavigationPopupAddToolbarBase < m_script_toolbars.size())
	{
		std::vector<CString> uids;
		for(size_t index = 0; index < scripts.size(); ++index) uids.push_back(scripts[index]->uid);
		return m_add_scripts_to_toolbar && m_add_scripts_to_toolbar(uids, m_script_toolbars[command - NavigationPopupAddToolbarBase].id);
	}
	return false;
}

bool CTreeView::ShowSelectedScriptCard()
{
	const std::vector<const ScriptDescriptor*> scripts = SelectedScripts();
	return scripts.size() == 1 && OpenScriptCardUid(scripts[0]->uid);
}

void CTreeView::SetScriptMode(bool value)
{
	if(m_script_mode == value) return;
	if(value && m_drag) EndDrag();
	if(value) {
		for (const auto& entry : m_identity_index)
			if (GetItemState(entry.second, TVIS_EXPANDED) & TVIS_EXPANDED)
				m_document_expanded_before_scripts.emplace_back(entry.first);
	}
	if(!value) {
		UpdateScriptInfoHover(NULL);
		HideScriptPreview();
		m_script_info_pressed = NULL;
		if(::GetCapture() == m_hWnd) ::ReleaseCapture();
	}
	// Delete script nodes while their mode still identifies their item data.
	// With no book, UpdateAll is deliberately blocked by the frame.
	DeleteAllItems();
	m_script_nodes.clear(); m_identity_index.clear();
	m_current_path.clear(); m_current_item = NULL; m_last_lookup_item = NULL;
	m_script_mode = value;
	ApplyModeAppearance();
	if(m_script_mode) { SetImageList(m_scriptImageList,TVSIL_NORMAL); RebuildScriptTree(); }
	else {
		SetImageList(StructuralImageList(), TVSIL_NORMAL);
		UpdateAll();
		TreeExpansionRedraw redraw(*this);
		for (const auto& identity : m_document_expanded_before_scripts) {
			const auto item = m_identity_index.find(identity);
			if (item == m_identity_index.end() || !ItemHasChildren(item->second)) continue;
			redraw.Suspend();
			Expand(item->second, TVE_EXPAND);
		}
		m_document_expanded_before_scripts.clear();
	}
}

LRESULT CTreeView::OnInterfaceThemeChanged(UINT, WPARAM, LPARAM, BOOL&)
{
	// The generic child-window theme pass must not override the selected mode.
	ApplyModeAppearance();
	return 0;
}

void CTreeView::ApplyModeAppearance()
{
	if(!IsWindow()) return;
	ModifyStyle(0, TVS_INFOTIP);
	if(m_script_mode)
	{
		// A disabled visual style makes the native tree render the familiar
		// square plus/minus expanders, independently of Explorer chevrons.
		::SetWindowTheme(m_hWnd, L" ", L" ");
		ApplyScriptGeometry(UiMetrics::DpiForWindow(m_hWnd));
	}
	else
	{
		// A null class restores the TreeView default (+/-), not Explorer's
		// structure chevrons. Keep the mode stable across theme/mode changes.
		::SetWindowTheme(m_hWnd, ThemeManager::IsHighContrast() ? NULL :
			(ThemeManager::IsDark() ? L"DarkMode_Explorer" : L"Explorer"), NULL);
		SetItemHeight(-1);
	}
	::RedrawWindow(m_hWnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME);
}

LRESULT CTreeView::OnScriptInfoTip(int, LPNMHDR header, BOOL& handled)
{
	NMTVGETINFOTIP* tip = reinterpret_cast<NMTVGETINFOTIP*>(header);
	const auto found = m_script_nodes.find(tip->hItem);
	if(!m_script_mode || found == m_script_nodes.end() || found->second >= m_script_items.size()) {
		handled = FALSE; return 0;
	}
	const auto& script = m_script_items[found->second];
	const CString text = script.isFolder ? script.name :
		FbeSettings::Hotkeys::CommandTooltip(_Settings.m_hotkey_groups, ID_SCRIPT_BASE + script.commandId, script.name);
	if(tip->pszText && tip->cchTextMax > 0) wcsncpy_s(tip->pszText, static_cast<size_t>(tip->cchTextMax), text, _TRUNCATE);
	return 0;
}

void CTreeView::ApplyScriptGeometry(UINT dpi)
{
	const UINT iconDpi = _Settings.InterfaceIconDpi(dpi);
	int height = UiMetrics::ScaleForDpi(ScriptItemHeight(), iconDpi);
	if(_Settings.GetInterfaceIconScale() != 0)
	{
		CClientDC dc(m_hWnd);
		const HFONT font = GetFont();
		const HFONT previous = font ? dc.SelectFont(font) : NULL;
		TEXTMETRIC metrics = {};
		if(dc.GetTextMetrics(&metrics))
			height = (std::max)(height, static_cast<int>(metrics.tmHeight) + UiMetrics::ScaleForDpi(2, dpi));
		if(previous) dc.SelectFont(previous);
	}
	SetItemHeight(height);
	SetIndent(UiMetrics::ScaleForDpi(ScriptIndent(), iconDpi));
}

void CTreeView::UpdateDocumentImageScale(UINT dpi)
{
	const int size = UiMetrics::ScaleForDpi(16, _Settings.InterfaceIconDpi(dpi));
	if(size == 16)
	{
		if(m_scaledDocumentImages)
		{
			if(!m_script_mode) SetImageList(m_ImageList, TVSIL_NORMAL);
			m_scaledDocumentImages.Destroy();
		}
		return;
	}
	const int count = m_ImageList.GetImageCount();
	int width = 0, height = 0;
	if(m_scaledDocumentImages && m_scaledDocumentImages.GetIconSize(width, height) &&
		width == size && height == size && m_scaledDocumentImages.GetImageCount() == count) return;

	CImageListManaged images;
	if(!images.Create(size, size, ILC_COLOR32, count, 4)) return;
	for(int i = 0; i < count; ++i)
	{
		CIcon icon(m_ImageList.GetIcon(i, ILD_TRANSPARENT));
		CBitmap bitmap(FbeScripts::Detail::CreateMenuBitmap(icon, size));
		if(bitmap.IsNull() || images.Add(bitmap) != i) return;
	}
	if(!m_script_mode) SetImageList(images, TVSIL_NORMAL);
	m_scaledDocumentImages.Destroy();
	m_scaledDocumentImages.Attach(images.Detach());
}

void CTreeView::UpdateDpiMetrics(UINT dpi)
{
	if(!IsWindow()) return;
	if(dpi == 0) dpi = UiMetrics::DpiForWindow(m_hWnd);
	UpdateDocumentImageScale(dpi);
	const int size = UiMetrics::ScaleForDpi(ScriptImageSize(), _Settings.InterfaceIconDpi(dpi));
	if(size != m_script_image_size)
	{
		PrepareScriptImages(dpi);
	}
	if(m_script_mode) ApplyScriptGeometry(dpi);
	else SetItemHeight(-1);
	::RedrawWindow(m_hWnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE);
}

void CTreeView::RebuildScriptTree()
{
	UpdateScriptInfoHover(NULL);
	HideScriptPreview();
	m_script_info_pressed = NULL;
	if(::GetCapture() == m_hWnd) ::ReleaseCapture();
	m_current_item = NULL;
	m_current_path.clear();
	m_last_lookup_item = NULL;
	m_hItemFirstSel = NULL;
	DeleteAllItems(); m_script_nodes.clear(); m_identity_index.clear(); m_favorite_group = NULL;
	for(size_t favorite = 0; favorite < m_favorite_scripts.size(); ++favorite)
		for(size_t index = 0; index < m_script_items.size(); ++index)
		{
			const ScriptDescriptor& script = m_script_items[index];
			if(script.isFolder || script.uid != m_favorite_scripts[favorite].first || !ScriptMatchesFilter(script)) continue;
			if(m_favorite_group == NULL) m_favorite_group = InsertItem(FbeLoadRuntimeStringByKey(L"fbe.document_tree.scripts.favorites", L"Favorites"), m_favorite_image, m_favorite_image, TVI_ROOT, TVI_FIRST);
			const int image = index < m_script_images.size() ? m_script_images[index] : 0;
			HTREEITEM item = InsertItem(script.name, image, image, m_favorite_group, TVI_LAST);
			m_script_nodes[item] = index;
			break;
		}
	if(m_favorite_group != NULL) Expand(m_favorite_group, TVE_EXPAND);
	// The pane caption already identifies Scripts.  Keep catalog descriptors at
	// TVI_ROOT so the tree does not add a redundant synthetic parent node.
	BuildScriptChildren(TVI_ROOT, CString());
}

void CTreeView::RefreshLocalizedScriptGroup()
{
	if(m_script_mode && m_favorite_group != NULL)
		SetItemText(m_favorite_group, FbeLoadRuntimeStringByKey(L"fbe.document_tree.scripts.favorites", L"Favorites"));
}

void CTreeView::CaptureScriptExpansions()
{
	m_expanded_script_paths.clear();
	for(std::map<HTREEITEM, size_t>::const_iterator node = m_script_nodes.begin(); node != m_script_nodes.end(); ++node)
		if(node->second < m_script_items.size() && m_script_items[node->second].isFolder && (GetItemState(node->first, TVIS_EXPANDED) & TVIS_EXPANDED))
			m_expanded_script_paths.insert(m_script_items[node->second].relativePath);
}

bool CTreeView::ScriptMatchesFilter(const ScriptDescriptor& script) const
{
	if(m_script_filter.IsEmpty()) return true;
	if(script.isFolder) return false;
	const int slash = script.relativePath.ReverseFind(L'/');
	const CString fileName = script.relativePath.Mid(slash + 1);
	CString probe(script.name + L"\n" + fileName); probe.MakeLower();
	CString query(m_script_filter); query.MakeLower();
	return probe.Find(query) >= 0;
}

bool CTreeView::ScriptOrDescendantMatches(const ScriptDescriptor& script) const
{
	if(!script.isFolder) return ScriptMatchesFilter(script);
	for(size_t index = 0; index < m_script_items.size(); ++index)
		if(m_script_items[index].parentId == script.id && ScriptOrDescendantMatches(m_script_items[index])) return true;
	return false;
}

void CTreeView::LoadFavoriteScripts()
{
	if(m_favorites_loaded) return;
	m_favorites_loaded = true;
	CString saved(_Settings.GetFavoriteScripts());
	int cursor = 0;
	while(cursor < saved.GetLength())
	{
		const int end = saved.Find(L'\n', cursor);
		CString row = saved.Mid(cursor, end < 0 ? saved.GetLength() - cursor : end - cursor);
		row.TrimRight(L"\r"); cursor = end < 0 ? saved.GetLength() : end + 1;
		const int tab = row.Find(L'\t');
		if(tab != 36 || row.GetLength() > 4096) continue;
		CString uid(row.Left(tab)), path(row.Mid(tab + 1));
		bool valid = true;
		for(int index = 0; index < uid.GetLength(); ++index)
			if((index == 8 || index == 13 || index == 18 || index == 23) ? uid[index] != L'-' : !iswxdigit(uid[index])) { valid = false; break; }
		if(valid && !IsFavoriteScript(uid)) m_favorite_scripts.push_back(std::make_pair(uid, path));
	}
}

void CTreeView::SaveFavoriteScripts()
{
	CString saved;
	for(size_t index = 0; index < m_favorite_scripts.size(); ++index)
		saved += m_favorite_scripts[index].first + L"\t" + m_favorite_scripts[index].second + L"\n";
	_Settings.SetFavoriteScripts(saved, true);
}

void CTreeView::PrepareScriptImages(UINT dpi)
{
	// Preserve the compact tree geometry while rebuilding sidecars at its DPI.
	const int previousSize = m_script_image_size;
	const std::vector<int> previousMapping = m_script_images;
	const int previousFavoriteImage = m_favorite_image;
	const UINT iconDpi = _Settings.InterfaceIconDpi(dpi ? dpi : UiMetrics::DpiForWindow(m_hWnd));
	m_script_image_size = UiMetrics::ScaleForDpi(ScriptImageSize(), iconDpi);
	const HIMAGELIST previousImages = m_scriptImageList.Detach();
	if(!m_scriptImageList.Create(m_script_image_size,m_script_image_size,ILC_COLOR32|ILC_MASK,
		static_cast<int>(m_script_items.size())+2,8))
	{
		if(previousImages != NULL) m_scriptImageList.Attach(previousImages);
		m_script_image_size = previousSize;
		return;
	}
	HBITMAP fallback = CreateScriptTreeGlyphBitmap(false, m_script_image_size);
	if(fallback != NULL) { AddScriptImage(fallback); ::DeleteObject(fallback); }
	HBITMAP favorite = CreateScriptTreeGlyphBitmap(true, m_script_image_size);
	m_favorite_image = favorite != NULL ? AddScriptImage(favorite) : -1;
	if(m_favorite_image != kFavoriteScriptImageIndex) m_favorite_image = -1;
	if(favorite != NULL) ::DeleteObject(favorite);
	m_script_images.assign(m_script_items.size(), 0);
	for(size_t index = 0; index < m_script_items.size() && index < m_script_visuals.size(); ++index)
	{
		const ScriptTreeVisual& visual = m_script_visuals[index];
		const ScriptDescriptor& script = m_script_items[index];
		CString sidecar(script.path);
		while(!sidecar.IsEmpty() && (sidecar[sidecar.GetLength() - 1] == L'\\' || sidecar[sidecar.GetLength() - 1] == L'/'))
			sidecar.Delete(sidecar.GetLength() - 1);
		if(!script.isFolder && sidecar.GetLength() >= 3) sidecar.Delete(sidecar.GetLength() - 3, 3);
		sidecar += L".ico";
		if(visual.bitmap != NULL)
		{
			BITMAP sourceSize = {};
			HICON largerSource = NULL;
			if(::GetObject(visual.bitmap, sizeof(sourceSize), &sourceSize) == sizeof(sourceSize) &&
				(sourceSize.bmWidth < m_script_image_size || sourceSize.bmHeight < m_script_image_size) &&
				::GetFileAttributes(sidecar) != INVALID_FILE_ATTRIBUTES)
				largerSource = static_cast<HICON>(::LoadImage(NULL, sidecar, IMAGE_ICON, m_script_image_size, m_script_image_size, LR_LOADFROMFILE));
			m_script_images[index] = largerSource != NULL ? AddScriptIcon(largerSource) : AddScriptImage(visual.bitmap);
			if(largerSource != NULL) ::DestroyIcon(largerSource);
		}
		else if(visual.icon != NULL)
		{
			HICON source = NULL;
			if(::GetFileAttributes(sidecar) != INVALID_FILE_ATTRIBUTES)
				source = static_cast<HICON>(::LoadImage(NULL, sidecar, IMAGE_ICON, m_script_image_size, m_script_image_size, LR_LOADFROMFILE));
			if(source == NULL && ::GetFileAttributes(script.path) != INVALID_FILE_ATTRIBUTES)
			{
				SHFILEINFOW shell = {};
				const DWORD attributes = script.isFolder ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
				if(::SHGetFileInfoW(script.isFolder ? L"folder" : L"script.js", attributes, &shell, sizeof(shell),
					SHGFI_SYSICONINDEX | SHGFI_USEFILEATTRIBUTES))
				{
					IImageList* images = NULL;
					const int kind = m_script_image_size > 32 ? SHIL_EXTRALARGE : SHIL_LARGE;
					if(SUCCEEDED(::SHGetImageList(kind, IID_IImageList, reinterpret_cast<void**>(&images))))
					{
						images->GetIcon(shell.iIcon, ILD_TRANSPARENT, &source);
						images->Release();
					}
				}
			}
			m_script_images[index] = AddScriptIcon(source != NULL ? source : visual.icon);
			if(source != NULL) ::DestroyIcon(source);
		}
		if(m_script_images[index] < 0) m_script_images[index] = 0;
	}
	if(m_script_mode && IsWindow())
	{
		SetImageList(m_scriptImageList, TVSIL_NORMAL);
		if(reinterpret_cast<HIMAGELIST>(::SendMessage(m_hWnd, TVM_GETIMAGELIST, TVSIL_NORMAL, 0)) !=
			static_cast<HIMAGELIST>(m_scriptImageList))
		{
			SetImageList(previousImages, TVSIL_NORMAL);
			m_scriptImageList.Destroy();
			if(previousImages != NULL) m_scriptImageList.Attach(previousImages);
			m_script_image_size = previousSize;
			m_script_images = previousMapping;
			m_favorite_image = previousFavoriteImage;
			return;
		}
	}
	if(previousImages != NULL) ::ImageList_Destroy(previousImages);
}

int CTreeView::AddScriptImage(HBITMAP bitmap)
{
	if(bitmap == NULL) return -1;
	BITMAP source = {};
	if(::GetObject(bitmap, sizeof(source), &source) != sizeof(source) || source.bmWidth <= 0 || source.bmHeight <= 0 ||
		source.bmWidth > 8192 || source.bmHeight > 8192) return -1;
	if(source.bmWidth == m_script_image_size && source.bmHeight == m_script_image_size)
		return m_scriptImageList.Add(bitmap, RGB(255, 0, 255));
	// Keep small bitmap sidecars at their native resolution. Upscaling a 16px
	// drawing to the tree's DPI cell produces an indistinct icon.
	const int largest = (std::max)(static_cast<int>(source.bmWidth), static_cast<int>(source.bmHeight));
	const int width = largest > m_script_image_size ? (std::max)(1, static_cast<int>(source.bmWidth) * m_script_image_size / largest) : source.bmWidth;
	const int height = largest > m_script_image_size ? (std::max)(1, static_cast<int>(source.bmHeight) * m_script_image_size / largest) : source.bmHeight;
	BITMAPINFO sourceInfo = {}; sourceInfo.bmiHeader.biSize = sizeof(sourceInfo.bmiHeader);
	sourceInfo.bmiHeader.biWidth = source.bmWidth; sourceInfo.bmiHeader.biHeight = -source.bmHeight;
	sourceInfo.bmiHeader.biPlanes = 1; sourceInfo.bmiHeader.biBitCount = 32; sourceInfo.bmiHeader.biCompression = BI_RGB;
	std::vector<DWORD> sourcePixels(static_cast<size_t>(source.bmWidth) * source.bmHeight);
	HDC screen = ::GetDC(NULL);
	const int lines = screen != NULL ? ::GetDIBits(screen, bitmap, 0, source.bmHeight,
		sourcePixels.data(), &sourceInfo, DIB_RGB_COLORS) : 0;
	if(screen != NULL) ::ReleaseDC(NULL, screen);
	if(lines != source.bmHeight) return -1;
	bool hasAlpha = false;
	for(size_t index = 0; index < sourcePixels.size(); ++index)
		if((sourcePixels[index] & 0xff000000u) != 0) { hasAlpha = true; break; }
	BITMAPINFO info = {}; info.bmiHeader.biSize = sizeof(info.bmiHeader);
	info.bmiHeader.biWidth = m_script_image_size; info.bmiHeader.biHeight = -m_script_image_size;
	info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32;
	void* pixels = NULL;
	HBITMAP normalized = ::CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &pixels, NULL, 0);
	if(normalized == NULL || pixels == NULL) { if(normalized != NULL) ::DeleteObject(normalized); return -1; }
	DWORD* imagePixels = static_cast<DWORD*>(pixels);
	for(int index = 0; index < m_script_image_size * m_script_image_size; ++index)
		imagePixels[index] = RGB(255, 0, 255);
	for(int y = 0; y < height; ++y) for(int x = 0; x < width; ++x)
	{
		const DWORD pixel = sourcePixels[static_cast<size_t>(y * source.bmHeight / height) * source.bmWidth +
			static_cast<size_t>(x * source.bmWidth / width)];
		if((pixel & 0x00ffffffu) == RGB(255, 0, 255)) continue;
		imagePixels[(y + (m_script_image_size - height) / 2) * m_script_image_size + x + (m_script_image_size - width) / 2] =
			hasAlpha ? pixel : pixel | 0xff000000u;
	}
	const int image = m_scriptImageList.Add(normalized, RGB(255,0,255));
	::DeleteObject(normalized);
	return image;
}

int CTreeView::AddScriptIcon(HICON icon)
{
	if(icon == NULL) return -1;
	HICON normalized = static_cast<HICON>(::CopyImage(icon, IMAGE_ICON, m_script_image_size, m_script_image_size, 0));
	if(normalized == NULL) return -1;
	const int image = m_scriptImageList.AddIcon(normalized);
	::DestroyIcon(normalized);
	return image;
}

void CTreeView::BuildScriptChildren(HTREEITEM parent, const CString& parentId)
{
	for(size_t index = 0; index < m_script_items.size(); ++index)
	{
		const ScriptDescriptor& script = m_script_items[index];
		if(script.parentId != parentId) continue;
		if(!ScriptOrDescendantMatches(script)) continue;
		const int image = index < m_script_images.size() ? m_script_images[index] : 0;
		CTreeItem item = InsertItem(script.name, image, image, parent, TVI_LAST);
		m_script_nodes[item] = index;
		if(script.isFolder)
		{
			BuildScriptChildren(item, script.id);
			if(m_script_filter.IsEmpty() ? m_expanded_script_paths.find(script.relativePath) != m_expanded_script_paths.end() : true) Expand(item, TVE_EXPAND);
		}
	}
}

const ScriptDescriptor* CTreeView::SelectedScript()
{
	std::map<HTREEITEM, size_t>::const_iterator found = m_script_nodes.find(GetSelectedItem());
	return found == m_script_nodes.end() || found->second >= m_script_items.size() ? NULL : &m_script_items[found->second];
}

std::vector<const ScriptDescriptor*> CTreeView::SelectedScripts() const
{
	std::vector<const ScriptDescriptor*> scripts;
	std::set<CString> seen;
	std::function<void(HTREEITEM)> visit = [&](HTREEITEM item) {
		for(; item != NULL; item = TreeView_GetNextSibling(m_hWnd, item))
		{
			const std::map<HTREEITEM, size_t>::const_iterator found = m_script_nodes.find(item);
			if((GetItemState(item, TVIS_SELECTED) & TVIS_SELECTED) && found != m_script_nodes.end() && found->second < m_script_items.size())
			{
				const ScriptDescriptor& script = m_script_items[found->second];
				if(!script.isFolder && script.commandId > 0 && !script.uid.IsEmpty() && seen.insert(script.uid).second) scripts.push_back(&script);
			}
			visit(TreeView_GetChild(m_hWnd, item));
		}
	};
	visit(TreeView_GetRoot(m_hWnd));
	return scripts;
}

void CTreeView::SelectScriptContextItem(HTREEITEM item)
{
	if(item == NULL || (GetItemState(item, TVIS_SELECTED) & TVIS_SELECTED)) return;
	ClearSelection();
	SelectItem(item);
}

bool CTreeView::SelectedScriptsAreAllFavorites() const
{
	const std::vector<const ScriptDescriptor*> scripts = SelectedScripts();
	if(scripts.empty()) return false;
	for(size_t index = 0; index < scripts.size(); ++index)
		if(!IsFavoriteScript(scripts[index]->uid)) return false;
	return true;
}

void CTreeView::RunSelectedScript()
{
	const std::vector<const ScriptDescriptor*> scripts = SelectedScripts();
	if(scripts.size() == 1)
	{
		const ScriptDescriptor* script = scripts[0];
		if (m_run_script) m_run_script(script->commandId);
		else ::SendMessage(m_main_window, WM_COMMAND, MAKEWPARAM(ID_SCRIPT_BASE + script->commandId, 0), 0);
	}
}


bool CTreeView::IsDropChangePosition(UINT flags, HTREEITEM hitem)
{
	if(hitem != m_move_to.m_hTreeItem)
		return true;

	if(flags & TVHT_ONITEMICON) 
		if(m_insert_type != CTreeView::sibling)
			return true;
		else
			return false;

	if(flags & TVHT_ONITEMLABEL) 
		if (m_insert_type != CTreeView::child)
			return true;
		else
			return false;

	if (m_insert_type != CTreeView::none)
		return true;
	else
		return false;
}

bool CTreeView::IsParent(CTreeItem	parent, CTreeItem child)
{
	if(parent == child)
		return true;
	while((child = child.GetParent()) && !child.IsNull())
	{
        if(parent == child)
			return true;
	}
	return false;
}

bool CTreeView::IsSibling(CTreeItem	item, CTreeItem	sibling)
{
	return (IsOneOfNextSibling(item, sibling) || IsOneOfPrevSibling(item, sibling));
}

bool CTreeView::IsOneOfNextSibling(CTreeItem	item, CTreeItem	sibling)
{
	if(item == sibling)
		return true;
	while((sibling = sibling.GetNextSibling()) && !sibling.IsNull())
	{
        if(item == sibling)
			return true;
	}
	return false;
}
bool CTreeView::IsOneOfPrevSibling(CTreeItem	item, CTreeItem	sibling)
{
	if(item == sibling)
		return true;
	while((sibling = sibling.GetPrevSibling()), !sibling.IsNull())
	{
        if(item == sibling)
			return true;
	}
	return false;
}

void CTreeView::EndDrag()
{
	ImageList_DragLeave(*this);
	ImageList_EndDrag();
	ReleaseCapture();  	
    
	SetItemImage(m_move_to, m_drop_item_nimage, m_drop_item_nimage);
	SelectDropTarget(NULL);
	m_drag = false;	        			
}

LRESULT CTreeView::OnCut(WORD /* unused: wNotifyCode */, WORD /* unused: wID */, HWND /* unused: hWndCtl */, BOOL& /* unused: bHandled */)
{
	if(m_script_mode) return 0;
	// remove last selection
	SetItemState(m_move_from, 0, TVIS_CUT);
	HTREEITEM hitem = GetSelectedItem();
	m_move_from = hitem;
	SetItemState(hitem, TVIS_CUT, TVIS_CUT);	
	return 0;	
}
LRESULT CTreeView::OnPaste(WORD /* unused: wNotifyCode */, WORD /* unused: wID */, HWND /* unused: hWndCtl */, BOOL& /* unused: bHandled */)
{
	if(m_script_mode) return 0;
	// remove selection
	SetItemState(m_move_from, 0, TVIS_CUT);
	m_move_to = GetSelectedItem();
	m_insert_type = CTreeView::child;
	::SendMessage(m_main_window,WM_COMMAND,TreeCommandWParam(IDN_TREE_MOVE_ELEMENT),(LPARAM)m_hWnd);
	return 0;
}
LRESULT CTreeView::OnView(WORD /* unused: wNotifyCode */, WORD /* unused: wID */, HWND /* unused: hWndCtl */, BOOL& /* unused: bHandled */)
{
	if(m_script_mode) return 0;
	::SendMessage(m_main_window,WM_COMMAND,TreeCommandWParam(IDN_TREE_VIEW_ELEMENT),(LPARAM)m_hWnd);
	return 0;
}

LRESULT CTreeView::OnViewSource(WORD /* unused: wNotifyCode */, WORD /* unused: wID */, HWND /* unused: hWndCtl */, BOOL& /* unused: bHandled */)
{
	if(m_script_mode) return 0;
	::SendMessage(m_main_window,WM_COMMAND,TreeCommandWParam(IDN_TREE_VIEW_ELEMENT_SOURCE),(LPARAM)m_hWnd);
	return 0;
}

LRESULT CTreeView::OnDelete(WORD /* unused: wNotifyCode */, WORD /* unused: wID */, HWND /* unused: hWndCtl */, BOOL& /* unused: bHandled */)
{
	if(m_script_mode) return 0;
	::SendMessage(m_main_window,WM_COMMAND,TreeCommandWParam(IDN_TREE_DELETE_ELEMENT),(LPARAM)m_hWnd);
	return 0;
}

LRESULT CTreeView::OnRight(WORD /* unused: wNotifyCode */, WORD /* unused: wID */, HWND /* unused: hWndCtl */, BOOL& /* unused: bHandled */)
{
	if(m_script_mode) return 0;
	//m_move_from = GetSelectedItem();
	
	// ???? ????????? ??????? ?????? ?????? ????????
	HTREEITEM from = GetSelectedItem();
	HTREEITEM item = GetSelectedItem();// = TreeView_GetNextSibling(*this, m_move_from);
	HTREEITEM prevItem = 0;
	item = TreeView_GetNextSibling(*this, item);
	while(item)
	{
		prevItem = item;
		item = TreeView_GetNextSibling(*this, item);
	}

	item = prevItem;

	m_move_to = GetSelectedItem();
	m_insert_type = CTreeView::child;
	item = TreeView_GetPrevSibling(*this, item);
	while(item)
	{
		if(prevItem == from)
			break;

		m_move_from = prevItem;
		::SendMessage(m_main_window,WM_COMMAND,TreeCommandWParam(IDN_TREE_MOVE_ELEMENT),(LPARAM)m_hWnd);
		prevItem = item;
		item = TreeView_GetPrevSibling(*this, item);
	}

	m_move_from = from;
	m_move_to = TreeView_GetPrevSibling(*this, m_move_from);

	if(m_move_to)
	{
		item = TreeView_GetPrevSibling(*this, m_move_from);
		if(!item || ! m_move_from)
			return 0;

		if(TreeView_GetChild(*this, item))
		{
			item = TreeView_GetChild(*this, item);
			while (item)
			{		
				m_move_to = item;
				item = TreeView_GetNextSibling(*this, item);		
			}
			m_insert_type = CTreeView::sibling;
		}
		else
		{
			m_move_to = item;
			m_insert_type = CTreeView::child;
		}
	}
	else
	{

	}
	
	::SendMessage(m_main_window,WM_COMMAND,TreeCommandWParam(IDN_TREE_MOVE_ELEMENT),(LPARAM)m_hWnd);
	return 0;
}

LRESULT CTreeView::OnRightOne(WORD /* unused: wNotifyCode */, WORD /* unused: wID */, HWND /* unused: hWndCtl */, BOOL& /* unused: bHandled */)
{
	if(m_script_mode) return 0;
	::SendMessage(m_main_window,WM_COMMAND,TreeCommandWParam(IDN_TREE_MOVE_ELEMENT_ONE),(LPARAM)m_hWnd);
	/*HTREEITEM item = GetFirstSelectedItem();
	if(!item)
		return 0;

	do
	{
		MoveRightOne(item);		
	}while(item = GetNextSelectedItem(item));*/
	
	return 0;
}


LRESULT CTreeView::OnRightSmart(WORD /* unused: wNotifyCode */, WORD /* unused: wID */, HWND /* unused: hWndCtl */, BOOL& /* unused: bHandled */)
{
	if(m_script_mode) return 0;
	::SendMessage(m_main_window,WM_COMMAND,TreeCommandWParam(IDN_TREE_MOVE_ELEMENT_SMART),(LPARAM)m_hWnd);
	return 0;
}

LRESULT CTreeView::OnLeftOne(WORD /* unused: wNotifyCode */, WORD /* unused: wID */, HWND /* unused: hWndCtl */, BOOL& /* unused: bHandled */)
{
	if(m_script_mode) return 0;
	::SendMessage(m_main_window,WM_COMMAND,TreeCommandWParam(IDN_TREE_MOVE_LEFT_ONE),(LPARAM)m_hWnd);
	return 0;
}

LRESULT CTreeView::OnLeftWithChildren(WORD /* unused: wNotifyCode */, WORD /* unused: wID */, HWND /* unused: hWndCtl */, BOOL& /* unused: bHandled */)
{
	if(m_script_mode) return 0;
	::SendMessage(m_main_window,WM_COMMAND,TreeCommandWParam(IDN_TREE_MOVE_LEFT),(LPARAM)m_hWnd);
	return 0;
}
LRESULT CTreeView::OnMerge(WORD /* unused: wNotifyCode */, WORD /* unused: wID */, HWND /* unused: hWndCtl */, BOOL& /* unused: bHandled */)
{
	if(m_script_mode) return 0;
	::SendMessage(m_main_window, WM_COMMAND, TreeCommandWParam(IDN_TREE_MERGE), (LPARAM)m_hWnd);
	return 0;
}

LRESULT CTreeView::OnLeft(WORD /* unused: wNotifyCode */, WORD /* unused: wID */, HWND /* unused: hWndCtl */, BOOL& /* unused: bHandled */)
{
	if(m_script_mode) return 0;
	::SendMessage(m_main_window,WM_COMMAND,TreeCommandWParam(IDN_TREE_MOVE_LEFT),(LPARAM)m_hWnd);
	/*m_move_from = GetSelectedItem();
	m_move_to = TreeView_GetParent(*this, m_move_from);
	m_insert_type = InsertType::sibling;
	::SendMessage(m_main_window,WM_COMMAND,TreeCommandWParam(IDN_TREE_MOVE_ELEMENT),(LPARAM)m_hWnd);*/
	return 0;
}

bool CTreeView::SetMultiSelection(UINT nFlags, CPoint point)
{
	// Set focus to control if key strokes are needed.
	// Focus is not automatically given to control on lbuttondown

	//m_dwDragStart = GetTickCount();
	
	UINT flag;
	HTREEITEM hItem = HitTest( point, &flag );
	if(!hItem || !(flag & (TVHT_ONITEMICON | TVHT_ONITEMLABEL | TVHT_ONITEMSTATEICON))) return false;
	if(nFlags & (MK_CONTROL | MK_SHIFT)) SetFocus();

	if(nFlags & MK_SHIFT)
	{
		// Shift key is down	

		// Initialize the reference item if this is the first shift selection
		if( !m_hItemFirstSel )
			m_hItemFirstSel = GetSelectedItem();

		// Select new item
		if( GetSelectedItem() == hItem )
			SelectItem( NULL );			// to prevent edit
//		OnLButtonDown(nFlags, point);

		if( m_hItemFirstSel )
		{
			SelectItems( m_hItemFirstSel, hItem, !(BOOL)(nFlags & MK_CONTROL));
			return true;
		}
	}
	else if(nFlags & MK_CONTROL )
	{
		// Control key is down
		if( hItem )
		{			
			// Toggle selection state
			UINT uNewSelState =
				GetItemState(hItem, TVIS_SELECTED) & TVIS_SELECTED ?
							0 : TVIS_SELECTED;

			// The native caret is single-select.  Keep the complete logical
			// selection before moving it and restore every selected item below.
			std::vector<HTREEITEM> selectedItems;
			for(CTreeItem selected(GetRootItem(), this); !selected.IsNull(); selected = GetNextItem(selected))
				if(GetItemState(selected, TVIS_SELECTED) & TVIS_SELECTED) selectedItems.push_back(selected);

			// Select new item
			if( GetSelectedItem() == hItem )
			{
				SelectItem( NULL );		// to prevent edit				
			}
//			OnLButtonDown(nFlags, point);

			// Set proper selection (highlight) state for new item
			SelectItem(hItem);
			SetItemState(hItem, uNewSelState,  TVIS_SELECTED);

			// Restore every pre-existing selection, except an item toggled off.
			for(size_t index = 0; index < selectedItems.size(); ++index)
				if(selectedItems[index] != hItem || uNewSelState != 0)
					SetItemState(selectedItems[index], TVIS_SELECTED, TVIS_SELECTED);

			m_hItemFirstSel = NULL;

			return true;
		}
	}
	else
	{
		// Normal - remove all selection and let default 
		// handler do the rest
		ClearSelection();
		//SelectItem(hItem);
		if(flag & TVHT_ONITEMICON || flag & TVHT_ONITEMLABEL)
		{
			// TVIS_SELECTED alone does not move TreeView's native caret.  Shift
			// ranges and drag notifications must start at the clicked item.
			SelectItem(hItem);
			SetItemState(hItem, TVIS_SELECTED, TVIS_SELECTED);
		}
		m_hItemFirstSel = NULL;
	}
	//		OnLButtonDown(nFlags, point);
	return false;
}

void CTreeView::ClearSelection()
{
	// This can be time consuming for very large trees 
	// and is called every time the user does a normal selection
	// If performance is an issue, it may be better to maintain 
	// a list of selected items
	for (CTreeItem hItem(GetRootItem(), this); hItem!=NULL; hItem=GetNextItem(hItem))
		if ( GetItemState( hItem, TVIS_SELECTED ) & TVIS_SELECTED )
			SetItemState( hItem, 0, TVIS_SELECTED );
}

void CTreeView::SelectAllVisibleItems()
{
	ClearSelection();
	HTREEITEM first = GetRootItem();
	for(HTREEITEM item = first; item != NULL; item = GetNextVisibleItem(item))
		SetItemState(item, TVIS_SELECTED, TVIS_SELECTED);
	if(first != NULL) SelectItem(first);
	// TreeView has one native caret item; preserve the complete logical
	// selection after moving that caret to the first visible item.
	for(HTREEITEM item = first; item != NULL; item = GetNextVisibleItem(item))
		SetItemState(item, TVIS_SELECTED, TVIS_SELECTED);
	m_hItemFirstSel = first;
}

// SelectItems	- Selects items from hItemFrom to hItemTo. Does not
//		- select child item if parent is collapsed. Removes
//		- selection from all other items
// hItemFrom	- item to start selecting from
// hItemTo	- item to end selection at.
BOOL CTreeView::SelectItems(HTREEITEM hItemFrom, HTREEITEM hItemTo, bool clearPrevSelection)
{
	HTREEITEM hItem = GetRootItem();

	// Clear selection upto the first item
	while ( hItem && hItem!=hItemFrom && hItem!=hItemTo )
	{
		hItem = GetNextVisibleItem( hItem );
		if(clearPrevSelection)
		{
			SetItemState( hItem, 0, TVIS_SELECTED );
		}
	}	

	if ( !hItem )
		return FALSE;	// Item is not visible

	SelectItem( hItemTo );

	// Rearrange hItemFrom and hItemTo so that hItemFirst is at top
	if( hItem == hItemTo )
	{
		hItemTo = hItemFrom;
		hItemFrom = hItem;
	}


	// Go through remaining visible items
	BOOL bSelect = TRUE;
	while ( hItem )
	{
		// Select or remove selection depending on whether item
		// is still within the range.
		SetItemState( hItem, bSelect ? TVIS_SELECTED : 0, TVIS_SELECTED );

		// Do we need to start removing items from selection
		if( hItem == hItemTo )
			bSelect = FALSE;

		hItem = GetNextVisibleItem( hItem );
	}

	return TRUE;
}

CTreeItem CTreeView::GetFirstSelectedItem()
{
	for ( CTreeItem hItem(GetRootItem(), this); !hItem.IsNull(); hItem = GetNextItem( hItem ) )
		if ( GetItemState( hItem, TVIS_SELECTED ) & TVIS_SELECTED )
			return hItem;

	return NULL;
}

CTreeItem CTreeView::GetLastSelectedItem()
{
	CTreeItem ret;
	for ( CTreeItem hItem(GetRootItem(), this); !hItem.IsNull(); hItem = GetNextItem( hItem ) )
		if ( GetItemState( hItem, TVIS_SELECTED ) & TVIS_SELECTED )
		{
			ret = hItem;
		}

	return ret;
}

CTreeItem CTreeView::GetNextSelectedItem( CTreeItem hItem )
{
	for ( hItem = GetNextItem( hItem ); !hItem.IsNull(); hItem = GetNextItem( hItem ) )
		if ( GetItemState( hItem, TVIS_SELECTED ) & TVIS_SELECTED )
			return hItem;

	return NULL;
}

CTreeItem CTreeView::GetPrevSelectedItem( CTreeItem hItem )
{
	for ( hItem = GetPrevItem( hItem ); !hItem.IsNull(); hItem = GetPrevItem( hItem ) )
		if ( GetItemState( hItem, TVIS_SELECTED ) & TVIS_SELECTED )
			return hItem;

	return NULL;
}

CTreeItem CTreeView::GetNextItem(CTreeItem hitem)
{
	//????????? ???? ?? child
	CTreeItem child = hitem.GetChild();
	if(!child.IsNull())
		return child;

	// ????????? ???? ?? sibling
	CTreeItem sibling = hitem.GetNextSibling();
	if(!sibling.IsNull())
		return sibling;
	
	// ???? ?????? sibling parent'?
	CTreeItem parent = hitem;
	while(parent = parent.GetParent())
	{
		CTreeItem parent_sibling = parent.GetNextSibling();
		if(parent_sibling)
		{
			return parent_sibling;
		}
	}

	return 0;
}

CTreeItem CTreeView::GetPrevItem(CTreeItem hitem)
{
	// ????????? ???? ?? prev sibling
	CTreeItem sibling = hitem.GetPrevSibling();
	if(!sibling.IsNull())
	{
		// ?????????? ?????? ?????????? ??????
		CTreeItem next_item = sibling;
		CTreeItem ret = sibling;
		while(next_item = GetNextItem(next_item))
		{
			if(next_item == hitem)
				return ret;

			ret = next_item;
		}
		return 0;
	}

	// ????????? ???? ?? parent
	CTreeItem parent = hitem.GetParent();
	if(!parent.IsNull())
	{
		return parent;
	}

	return 0;
}

/*bool CTreeView::MoveRightOne(HTREEITEM item)
{
	// ?????? ???? ???????? ?????? ??????????? ?????
	// ????? ???? ????? ????? ?????? ?????? ????????

	// ???? ?? ????? ??????????? ????, ?? ?? ?????? ??????
	HTREEITEM prev_sibling = GetPrevSiblingItem(item);
	HTREEITEM child = GetChildItem(prev_sibling);
	if(!prev_sibling)
		return false;

	// ?????? ???? ????????? ???????? ?????? ??????????? ?????
	if(!child)
	{
		m_move_to = prev_sibling;
		m_insert_type = InsertType::child;
	}
	else
	{
		m_move_to = GetLastSiblingItem(child);
		m_insert_type = InsertType::sibling;
	}
	m_move_from = item;		
	::SendMessage(m_main_window,WM_COMMAND,TreeCommandWParam(IDN_TREE_MOVE_ELEMENT),(LPARAM)m_hWnd);

	HTREEITEM parent = GetParentItem(item);
	HTREEITEM nextSibling = GetNextSiblingItem(item);		
	
	child = GetChildItem(item);
	if(child)
	{
		m_move_to = item;
		m_insert_type = InsertType::sibling;
		HTREEITEM last_child = GetLastSiblingItem(child);
		HTREEITEM prev_child = 0;
		
        do
		{
			m_move_from = last_child;
			last_child = GetPrevSiblingItem(last_child);
			::SendMessage(m_main_window,WM_COMMAND,TreeCommandWParam(IDN_TREE_MOVE_ELEMENT),(LPARAM)m_hWnd);
		}while(last_child);		
	}
	
	return true;
}*/

CTreeItem CTreeView::GetLastSiblingItem(CTreeItem item)
{
	if(!item)
		return 0;

	CTreeItem ret = item;
	while(item = item.GetNextSibling())
	{
		ret = item;
	}
	return ret;
}

CTreeItem CTreeView::GetNextSelectedSibling(CTreeItem item)
{
	if(item.IsNull())
		return 0;

	CTreeItem next = GetNextSelectedItem(item);
	while(!next.IsNull())
	{
		if(IsSibling(item, next))
			return next;
		next = GetNextSelectedItem(next);
	}
	return 0;
}

void CTreeView::SelectElement(MSHTML::IHTMLElement *p)
{
	CTreeItem item = this->LocatePosition(p);
	SelectItem(item);
}

void CTreeView::ExpandElem(MSHTML::IHTMLElement *p, UINT mode)
{
	CTreeItem item = this->LocatePosition(p);
	Expand(item, mode);
}

void CTreeView::Collapse(CTreeItem item, int level2Collapse, bool mode)
{
	if(item.IsNull())
		item = GetRootItem();// root ? ??? ??? 0 - ?? ???????
    
	do
	{
		if(level2Collapse == 0)
		{
			item.Expand(mode ? TVE_EXPAND : TVE_COLLAPSE);
		}
		else
		{
			CTreeItem child = item.GetChild();
			if(!child.IsNull())
				Collapse(child, level2Collapse - 1, mode);
		}
		item = item.GetNextSibling();
	}while(!item.IsNull());
}

void CTreeView::FillEDMnr()
{
	/*m_bodyED = new CBodyED;
	m_sectionED = new CSectionED;
	m_imageED =new CImageED;
	m_poemED = new CPoemED;
	_EDMnr.AddElementDescriptor(m_bodyED);
	_EDMnr.AddElementDescriptor(m_sectionED);
	_EDMnr.AddElementDescriptor(m_imageED);
	_EDMnr.AddElementDescriptor(m_poemED);*/
}

int CTreeView::AddImage(HANDLE img)
{
	const int index = m_ImageList.Add((HBITMAP)img);
	if(index >= 0) UpdateDocumentImageScale(UiMetrics::DpiForWindow(m_hWnd));
	return index;
}

int CTreeView::AddIcon(HANDLE icon)
{
	const int index = m_ImageList.AddIcon((HICON)icon);
	if(index >= 0) UpdateDocumentImageScale(UiMetrics::DpiForWindow(m_hWnd));
	return index;
}
