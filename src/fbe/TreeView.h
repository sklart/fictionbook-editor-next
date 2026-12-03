#ifndef LTREEVIEW_H
#define	LTREEVIEW_H

#include "ElementDescMnr.h"
#include "ThemeManager.h"
#include "scripts\\ScriptUiController.h"
#include <map>
#include <string>
#include "scripts/ScriptCardPreviewPopup.h"
#include <set>
#include <vector>
#include <functional>

struct ScriptTreeToolbarTarget
{
	CString id;
	CString name;
};

struct ScriptTreeVisual
{
	HICON icon;
	HBITMAP bitmap;
	ScriptTreeVisual() : icon(NULL), bitmap(NULL) {}
};

// These values are consumed only by TPM_RETURNCMD in the scripts popup; they
// are never routed through WM_COMMAND or the application's command ranges.
enum NavigationPopupCommand
{
	NavigationPopupRunScript = 1,
	NavigationPopupOpenLocation = 2,
	NavigationPopupToggleFavorite = 3,
	NavigationPopupAboutScript = 4,
	NavigationPopupAddToolbarBase = 100
};

typedef CWinTraits<WS_CHILD|WS_VISIBLE|
		   TVS_HASBUTTONS|TVS_LINESATROOT|TVS_SHOWSELALWAYS,0>
		  CLPTVWinTraits;

class CTreeView : public CWindowImpl<CTreeView, CTreeViewCtrlEx, CLPTVWinTraits>
{
protected:
  WTL::CImageList		m_ImageList;
	WTL::CImageList		m_scaledDocumentImages;
	WTL::CImageList		m_scriptImageList;
	void UpdateDocumentImageScale(UINT dpi);
	void ApplyScriptGeometry(UINT dpi);
  HTREEITEM				m_last_lookup_item;
  HWND					m_main_window;
  bool					m_drag;
  HIMAGELIST			m_himlDrag;
	HTREEITEM				m_current_item;
	std::set<HTREEITEM> m_current_path;
  CTreeItem				m_move_from;
  CTreeItem				m_move_to;
	bool m_script_mode;
	std::vector<ScriptDescriptor> m_script_items;
	std::vector<ScriptTreeVisual> m_script_visuals;
	std::vector<int> m_script_images;
	int m_script_image_size = 0;
	int m_favorite_image = -1;
	std::vector<ScriptTreeToolbarTarget> m_script_toolbars;
	std::map<HTREEITEM, size_t> m_script_nodes;
	HTREEITEM m_favorite_group = NULL;
	CString m_script_filter;
	std::set<CString> m_expanded_script_paths;
	std::vector<std::pair<CString, CString> > m_favorite_scripts;
	bool m_favorites_loaded = false;
	UINT m_script_popup_invocations = 0;
	CString m_script_popup_favorite_label;
	bool m_script_popup_run_enabled = false;
	bool m_script_popup_open_enabled = false;
	HWND m_script_search_window = NULL;
	HTREEITEM m_script_info_hover = NULL;
	HTREEITEM m_script_info_pressed = NULL;
	bool m_script_dragging = false;
	std::vector<CString> m_script_drag_uids;
	std::function<void(int, POINT, const std::vector<CString>&)> m_script_drag_handler;
	ScriptCardPreviewPopup m_script_preview;
	struct ScriptPreviewCache {
		CString path;
		CString summary;
		FILETIME written = {};
		ULONGLONG size = 0;
		CString cardPath;
		FILETIME cardWritten = {};
		ULONGLONG cardSize = 0;
		bool cardExists = false;
	};
	std::map<std::wstring, ScriptPreviewCache> m_script_preview_cache;
	std::function<bool(const std::vector<CString>&, const CString&)> m_add_scripts_to_toolbar;
	std::function<void(const CString&)> m_open_script_location;
	std::function<void(UINT)> m_run_script;
	std::function<void(const CString&)> m_show_script_card;
	// Item lParams retain the COM objects for the lifetime of these keys.
	std::map<IUnknown*, HTREEITEM> m_identity_index;
	std::vector<CComPtr<IUnknown>> m_document_expanded_before_scripts;
  ULONGLONG				m_tree_index_lookup_count;
  ULONGLONG				m_tree_linear_fallback_count;
 // HTREEITEM				m_dragdrop_inserted_item;  
  int					m_drop_item_nimage;

  // for multiple selection
  HTREEITEM m_hItemFirstSel;


public:
  enum InsertType
  {
	  none,
	  child,
	  sibling
  };
  int					m_insert_type;

public:
  DECLARE_WND_SUPERCLASS(_T("Tree"), CTreeViewCtrlEx::GetWndClassName())

  CTreeView() : m_last_lookup_item(0), m_main_window(0), m_drag(false), m_himlDrag(NULL), m_current_item(NULL), m_script_mode(false), m_tree_index_lookup_count(0), m_tree_linear_fallback_count(0), m_drop_item_nimage(0), m_hItemFirstSel(NULL), /*m_dragdrop_inserted_item(0),*/ m_insert_type(CTreeView::none), m_bodyED(NULL), m_sectionED(NULL), m_imageED(NULL), m_poemED(NULL){m_move_from.m_pTreeView = this;m_move_to.m_pTreeView = this;}
    
  BOOL PreTranslateMessage(MSG* pMsg);
  
  BEGIN_MSG_MAP(CTreeView)
    MESSAGE_HANDLER(WM_FBE_THEMECHANGED, OnInterfaceThemeChanged)
	MESSAGE_HANDLER(WM_MOUSEMOVE, OnMouseMove)
		MESSAGE_HANDLER(WM_MOUSELEAVE, OnMouseLeave)
	MESSAGE_HANDLER(WM_TIMER, OnScriptPreviewTimer)
	MESSAGE_HANDLER(WM_VSCROLL, OnScriptPreviewScroll)
	MESSAGE_HANDLER(WM_HSCROLL, OnScriptPreviewScroll)
	MESSAGE_HANDLER(WM_MOUSEWHEEL, OnScriptPreviewScroll)
	MESSAGE_HANDLER(WM_SIZE, OnScriptPreviewScroll)
		MESSAGE_HANDLER(WM_SETCURSOR, OnSetCursor)
    MESSAGE_HANDLER(WM_CREATE, OnCreate)
    MESSAGE_HANDLER(WM_DESTROY, OnDestroy)
    MESSAGE_HANDLER(WM_LBUTTONDOWN, OnClick)
	MESSAGE_HANDLER(WM_RBUTTONDOWN, OnRClick)
    MESSAGE_HANDLER(WM_LBUTTONDBLCLK, OnDblClick)
    MESSAGE_HANDLER(WM_KEYDOWN, OnKeyDown)
	MESSAGE_HANDLER(WM_CHAR, OnChar)
	MESSAGE_HANDLER(WM_LBUTTONUP, OnLButtonUp)
	MESSAGE_HANDLER(WM_CAPTURECHANGED, OnCaptureChanged)
	MESSAGE_HANDLER(WM_CONTEXTMENU, OnContextMenu)

	COMMAND_ID_HANDLER(ID_DOCUMENT_TREE_CUT, OnCut)
	COMMAND_ID_HANDLER(ID_DOCUMENT_TREE_PASTE, OnPaste)
	COMMAND_ID_HANDLER(ID_DT_VIEW, OnView)
	COMMAND_ID_HANDLER(ID_DT_VIEWSOURCE, OnViewSource)

	// Tree toolbar commands
	COMMAND_ID_HANDLER(ID_DT_RIGHT_ONE, OnRightOne)
	COMMAND_ID_HANDLER(ID_DT_RIGHT_SMART, OnRightSmart)
	COMMAND_ID_HANDLER(ID_DT_LEFT, OnLeft)
	COMMAND_ID_HANDLER(ID_DT_MERGE, OnMerge)
	COMMAND_ID_HANDLER(ID_DT_DELETE, OnDelete)

	REFLECTED_NOTIFY_CODE_HANDLER(TVN_BEGINDRAG, OnBegindrag)
    REFLECTED_NOTIFY_CODE_HANDLER(TVN_DELETEITEM, OnDeleteItem)
	REFLECTED_NOTIFY_CODE_HANDLER(NM_CUSTOMDRAW, OnCustomDraw)
	REFLECTED_NOTIFY_CODE_HANDLER(TVN_ITEMEXPANDED, OnItemExpanded)
	REFLECTED_NOTIFY_CODE_HANDLER(TVN_GETINFOTIP, OnScriptInfoTip)
   // REFLECTED_NOTIFY_CODE_HANDLER(NM_RCLICK, OnRClick)
  END_MSG_MAP()
    
  LRESULT OnInterfaceThemeChanged(UINT, WPARAM, LPARAM, BOOL&);
  LRESULT OnCreate(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
	LRESULT OnScriptInfoTip(int, LPNMHDR, BOOL&);
  LRESULT OnDestroy(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
  LRESULT OnClick(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
  LRESULT OnRClick(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
  LRESULT OnDblClick(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
  LRESULT OnKeyDown(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
  LRESULT OnChar(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
  LRESULT OnContextMenu(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
	LRESULT OnCaptureChanged(UINT, WPARAM, LPARAM, BOOL&);
  LRESULT OnCut(WORD wNotifyCode, WORD wID, HWND hWndCtl, BOOL& bHandled);
  LRESULT OnPaste(WORD wNotifyCode, WORD wID, HWND hWndCtl, BOOL& bHandled);
  LRESULT OnView(WORD wNotifyCode, WORD wID, HWND hWndCtl, BOOL& bHandled);
  LRESULT OnViewSource(WORD wNotifyCode, WORD wID, HWND hWndCtl, BOOL& bHandled);
  LRESULT OnDelete(WORD wNotifyCode, WORD wID, HWND hWndCtl, BOOL& bHandled);
  LRESULT OnRight(WORD wNotifyCode, WORD wID, HWND hWndCtl, BOOL& bHandled);
  LRESULT OnLeft(WORD wNotifyCode, WORD wID, HWND hWndCtl, BOOL& bHandled);
  LRESULT OnRightOne(WORD wNotifyCode, WORD wID, HWND hWndCtl, BOOL& bHandled);
  LRESULT OnRightSmart(WORD wNotifyCode, WORD wID, HWND hWndCtl, BOOL& bHandled);
  LRESULT OnRightWithChildren(WORD wNotifyCode, WORD wID, HWND hWndCtl, BOOL& bHandled);
  LRESULT OnLeftOne(WORD wNotifyCode, WORD wID, HWND hWndCtl, BOOL& bHandled);  
  LRESULT OnLeftWithChildren(WORD wNotifyCode, WORD wID, HWND hWndCtl, BOOL& bHandled);
  LRESULT OnMerge(WORD wNotifyCode, WORD wID, HWND hWndCtl, BOOL& bHandled);
	LRESULT OnCustomDraw(int /* unused: idCtrl */, LPNMHDR header, BOOL& bHandled);
	LRESULT OnItemExpanded(int, LPNMHDR, BOOL& bHandled) { InvalidateStructurePath(); bHandled = FALSE; return 0; }
	LRESULT OnMouseLeave(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnScriptPreviewTimer(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnScriptPreviewScroll(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnSetCursor(UINT, WPARAM, LPARAM, BOOL&);
	bool ScriptInfoRect(HTREEITEM item, RECT& bounds);
	HTREEITEM ScriptInfoAt(POINT point);
	void UpdateScriptInfoHover(HTREEITEM item);
	void HideScriptPreview();
	void HideScriptPreviewOnDeactivate();
	CString ScriptPreviewSummary(const ScriptDescriptor& script);
	bool OpenScriptCardUid(const CString& uid);

  
  LRESULT OnDeleteItem(int /* unused: idCtrl */, LPNMHDR pnmh, BOOL& /* unused: bHandled */) {
    NMTREEVIEW	  *tvn=(NMTREEVIEW*)pnmh;
	const HTREEITEM item = tvn->itemOld.hItem;
	if(m_current_path.erase(item)) { InvalidateStructurePath(); m_current_item = NULL; m_current_path.clear(); }
	if(m_last_lookup_item == item) m_last_lookup_item = NULL;
	if(m_hItemFirstSel == item) m_hItemFirstSel = NULL;
	if(m_move_from == item || m_move_to == item) {
		if(m_drag) EndDrag();
		if(m_move_from == item) m_move_from.m_hTreeItem = NULL;
		if(m_move_to == item) m_move_to.m_hTreeItem = NULL;
		m_insert_type = none;
	}
    if (auto* element = reinterpret_cast<MSHTML::IHTMLElement*>(tvn->itemOld.lParam)) {
      EraseStructureItem(item, element);
      element->Release();
    }
    return 0;
  }

  //LRESULT OnRClick(int idCtrl, LPNMHDR pnmh, BOOL& bHandled);

  // get document structure from view
  void GetDocumentStructure(const MSHTML::IHTMLDocument2Ptr& v, bool presetExpandedDescendants = false);
  void ExpandBranches(bool recursive, bool initial = false);
  void ClearDocumentStructure() {
    m_document_expanded_before_scripts.clear();
    if (m_script_mode) return;
    DeleteAllItems();
    m_identity_index.clear(); m_current_path.clear();
    m_current_item = NULL; m_last_lookup_item = NULL;
    InvalidateStructurePath();
  }
  void UpdateDocumentStructure(const MSHTML::IHTMLDocument2Ptr& v,MSHTML::IHTMLDOMNodePtr node);
  void UpdateAll();
  void HighlightItemAtPos(MSHTML::IHTMLElement *p);
  void SetMainwindow(HWND hwnd){m_main_window = hwnd;}
	void SetScriptCatalog(const std::vector<ScriptDescriptor>& items, const std::vector<ScriptTreeVisual>& visuals, const std::vector<ScriptTreeToolbarTarget>& toolbars,
		const std::function<bool(const std::vector<CString>&, const CString&)>& addToToolbar,
		const std::function<void(const CString&)>& openLocation,
		const std::function<void(UINT)>& runScript);
	void SetScriptToolbarTargets(const std::vector<ScriptTreeToolbarTarget>& toolbars);
	void SetScriptDragHandler(const std::function<void(int, POINT, const std::vector<CString>&)>& handler) { m_script_drag_handler = handler; }
	void AppendScriptToolbarMenu(HMENU menu) const;
	void SetScriptCardHandler(const std::function<void(const CString&)>& handler) { m_show_script_card = handler; }
	void SetScriptFilter(const CString& filter);
	const CString& ScriptFilter() const { return m_script_filter; }
	void SetScriptSearchWindow(HWND window) { m_script_search_window = window; }
	bool IsFavoriteScript(const CString& uid) const;
	HTREEITEM FavoriteScriptTreeItem(const CString& uid) const;
	void SetScriptMode(bool value);
	// Scripts use legacy plus/minus expanders and roomier rows without changing
	// the established document-structure tree appearance.
	void ApplyModeAppearance();
	void UpdateDpiMetrics(UINT dpi = 0);
	bool IsScriptMode() const { return m_script_mode; }
	// Runtime regression probes: expose the rendered navigation state without
	// giving callers ownership of the native tree or its image list.
	HTREEITEM FindScriptTreeItem(const CString& relativePath) const;
	bool HasScriptTreeParent(const CString& relativePath, const CString& parentRelativePath) const;
	size_t ScriptTreeNodeCount() const { return m_script_nodes.size(); }
	int ScriptImageCount() const { return m_scriptImageList.GetImageCount(); }
	HIMAGELIST StructuralImageList() const { return m_scaledDocumentImages ? m_scaledDocumentImages.m_hImageList : m_ImageList.m_hImageList; }
	HIMAGELIST ScriptImageList() const { return m_scriptImageList; }
	int ScriptTreeImage(HTREEITEM item) const;
	int FavoriteImageIndex() const { return m_favorite_image; }
	HTREEITEM FavoriteGroupItem() const { return m_favorite_group; }
	void RefreshLocalizedScriptGroup();
	std::vector<const ScriptDescriptor*> SelectedScripts() const;
	void SelectScriptContextItem(HTREEITEM item);
	bool SelectedScriptsAreAllFavorites() const;
	UINT ScriptPopupInvocations() const { return m_script_popup_invocations; }
	const CString& ScriptPopupFavoriteLabel() const { return m_script_popup_favorite_label; }
	bool ScriptPopupRunEnabled() const { return m_script_popup_run_enabled; }
	bool ScriptPopupOpenEnabled() const { return m_script_popup_open_enabled; }
	bool GetScriptTreeMetrics(int& imageSize, int& itemHeight, int& indent, bool& legacyExpanders) const;
	bool IsStructuralDragActive() const { return m_drag; }
	HTREEITEM CurrentStructureItem() const { return m_current_item; }
	ULONGLONG StructureLinearFallbackCount() const { return m_tree_linear_fallback_count; }
	int StructureHighlight(HTREEITEM item) const;
	bool StructureMarkerRect(HTREEITEM item, RECT& bounds) const;
	// Used by the Ctrl+A command and runtime coverage; visible items mirror the
	// native tree's keyboard-selection semantics.
	void SelectAllVisibleItems();
	bool HasScriptToolbarTarget(const CString& id, const CString& name) const;
	bool ExecuteScriptPopupCommand(UINT command);
	bool ShowSelectedScriptCard();
	bool ScriptPreviewVisible() const { return m_script_preview.IsVisible(); }
	bool ScriptPreviewTransitionContains(POINT point) const { return m_script_preview.ContainsTransition(point); }
	HWND ScriptPreviewWindow() const { return m_script_preview.Window(); }
	const CString& ScriptPreviewUid() const { return m_script_preview.Uid(); }
	const CString& ScriptPreviewText() const { return m_script_preview.Summary(); }

  CTreeItem GetMoveElementFrom(){m_move_from.m_pTreeView = this; return m_move_from;}
  CTreeItem GetMoveElementTo(){m_move_to.m_pTreeView = this;return m_move_to;}

  	LRESULT OnLButtonUp(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnMouseMove(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnBegindrag(int idCtrl, LPNMHDR mhdr, BOOL& bHandled);

	CTreeItem GetFirstSelectedItem();
	CTreeItem GetLastSelectedItem();
	CTreeItem GetNextSelectedItem(CTreeItem item);
	CTreeItem GetPrevSelectedItem(CTreeItem	item);

	CTreeItem GetNextSelectedSibling(CTreeItem	item);

	void SelectElement(MSHTML::IHTMLElement *p);
	void ExpandElem(MSHTML::IHTMLElement *p, UINT mode);
	void Collapse(CTreeItem item, int level2Collapse, bool mode);

	int AddImage(HANDLE img);
	int AddIcon(HANDLE icon);
 
protected:
  CTreeItem LocatePosition(MSHTML::IHTMLElement *p);
  void RebuildStructureIndex();
	void RefreshStructurePosition(const MSHTML::IHTMLDocument2Ptr& view);
	void InvalidateStructurePath();
  void UpdateStructureIndex(CTreeItem first, bool insert);
  void EraseStructureItem(HTREEITEM item, MSHTML::IHTMLElement* element);
  bool IsDropChangePosition(UINT flags, HTREEITEM	hitem);
  bool IsParent(CTreeItem	parent, CTreeItem	child);
  bool IsSibling(CTreeItem	item, CTreeItem	sibling);
  bool IsOneOfNextSibling(CTreeItem	item, CTreeItem	sibling);
  bool IsOneOfPrevSibling(CTreeItem	item, CTreeItem	sibling);
  void EndDrag();
  bool SetMultiSelection(UINT nFlags, CPoint point);
  void ClearSelection();
  BOOL SelectItems(HTREEITEM hItemFrom, HTREEITEM hItemTo, bool clearPrevSelection);
  CTreeItem GetNextItem(CTreeItem hitem);
  CTreeItem GetPrevItem(CTreeItem hitem);
  CTreeItem GetLastSiblingItem(CTreeItem hitem);
  bool MoveLeftOne(HTREEITEM hitem);
  bool MoveLeftWithChildren(HTREEITEM hitem);
  bool MoveLeftWithAllNext(HTREEITEM hitem);
  void FillEDMnr();
	void RebuildScriptTree();
	void PrepareScriptImages(UINT dpi = 0);
	int AddScriptImage(HBITMAP bitmap);
	int AddScriptIcon(HICON icon);
	void BuildScriptChildren(HTREEITEM parent, const CString& parentId);
	void CaptureScriptExpansions();
	void LoadFavoriteScripts();
	void SaveFavoriteScripts();
	bool ScriptMatchesFilter(const ScriptDescriptor& script) const;
	bool ScriptOrDescendantMatches(const ScriptDescriptor& script) const;
	const ScriptDescriptor* SelectedScript();
	void RunSelectedScript();

  //bool MoveRightOne(HTREEITEM hitem);
  //bool MoveRightWithChildren(HTREEITEM hitem);
  //bool MoveRightSmart(HTREEITEM hitem);  

  private:
	CElementDescriptor* m_bodyED;
	CElementDescriptor* m_sectionED;
	CElementDescriptor* m_imageED;
	CElementDescriptor* m_poemED;
};

#endif
