#include "RibbonGlyphs.h"
#include "RibbonPopup.h"

namespace
{
constexpr UINT RibbonBandId = 0xD321;

struct BorrowedMenuRoot
{
    CMenu popup;
    int borrowed = 0;

    ~BorrowedMenuRoot()
    {
        for (int index = 0; index < borrowed; ++index)
            ::RemoveMenu(popup, 0, MF_BYPOSITION);
    }
};

int RibbonMenuPosition(FbeRibbon::Tab tab)
{
    switch (tab)
    {
    case FbeRibbon::Tab::File: return 0;
    case FbeRibbon::Tab::Scripts: return 6;
    case FbeRibbon::Tab::Help: return 8;
    default: return -1;
    }
}
}

CString CMainFrame::RibbonCommandLabel(UINT command) const
{
    switch (command)
    {
    case ID_VIEW_BODY: return FbeLoadRuntimeStringByKey(L"fbe.ribbon.view.body", L"Design");
    case ID_VIEW_DESC: return FbeLoadRuntimeStringByKey(L"fbe.ribbon.view.description", L"Document description");
    case ID_VIEW_SOURCE: return FbeLoadRuntimeStringByKey(L"fbe.ribbon.view.source", L"Source");
    case ID_GOTO_REFERENCE: return FbeLoadRuntimeStringByKey(L"fbe.ribbon.goto_reference", L"Go to reference");
    default: break;
    }
    wchar_t text[MAX_LOAD_STRING + 1] = {};
    if (::GetMenuStringW(m_MenuBar.GetMenu(), command, text, _countof(text), MF_BYCOMMAND))
    {
        if (wchar_t* accelerator = wcschr(text, L'\t')) *accelerator = L'\0';
        CString caption = StripMenuMnemonics(text);
        if (caption.Right(3) == L"...") caption.Truncate(caption.GetLength() - 3);
        return caption;
    }
    if (command == ID_EDIT_CLONE) return FbeLoadRuntimeStringByKey(L"fbe.ribbon.clone", L"Clone container");
    return GetRuntimeToolbarToolTipText(command);
}

FbeRibbon::CommandState CMainFrame::RibbonCommandState(UINT command)
{
    const auto* entry = FbeRibbon::FindCommand(command);
    const bool ready = m_doc && m_document_session.HasDocument() && m_doc->m_body.HasDoc() && !m_document_close_active;
    if (!ready && ((entry && entry->needsDocument) || RequiresOpenDocument(static_cast<WORD>(command)))) return {false, false};
    if (command == ID_LAST_SCRIPT && !m_scripts.LastScript()) return {false, false};
    const DWORD state = UIGetState(static_cast<int>(command));
    return {(state & UPDUI_DISABLED) == 0, (state & UPDUI_CHECKED) != 0};
}

bool CMainFrame::RibbonTabAvailable(FbeRibbon::Tab tab)
{
    if (tab == FbeRibbon::Tab::File) return false; // The corner button owns the file menu.
    if (tab < FbeRibbon::Tab::Table) return true;
    if (!m_doc || !m_document_session.HasDocument() || !m_doc->m_body.HasDoc()) return false;
    switch (tab)
    {
    case FbeRibbon::Tab::Table: return m_editor_view_state.Current() == BODY && !(UIGetState(ID_TABLE_DELETE_TABLE) & UPDUI_DISABLED);
    case FbeRibbon::Tab::Source: return m_editor_view_state.Current() == SOURCE;
    case FbeRibbon::Tab::Description: return m_editor_view_state.Current() == DESC;
    case FbeRibbon::Tab::Links: return m_editor_view_state.Current() == BODY &&
        (m_selection_context.anchor || m_selection_context.image);
    default: return false;
    }
}

void CMainFrame::ShowRibbonMenu(FbeRibbon::Tab tab, const RECT& anchor)
{
    HMENU root = m_MenuBar.GetMenu();
    if (!root) return;
    constexpr UINT flags = TPM_RETURNCMD | TPM_LEFTALIGN | TPM_VERTICAL;
    UINT command = 0;
    const int position = RibbonMenuPosition(tab);
    if (tab == FbeRibbon::Tab::File)
    {
        HMENU file = ::GetSubMenu(root, position);
        BorrowedMenuRoot wrapper;
        if (!file || !wrapper.popup.CreatePopupMenu()) return;
        for (int index = 0; index < ::GetMenuItemCount(file); ++index)
        {
            wchar_t caption[MAX_LOAD_STRING + 1] = {};
            MENUITEMINFOW item = {sizeof(item)};
            item.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_ID | MIIM_SUBMENU | MIIM_STRING | MIIM_BITMAP | MIIM_DATA;
            item.dwTypeData = caption;
            item.cch = _countof(caption);
            if (!::GetMenuItemInfoW(file, index, TRUE, &item)) continue;
            if (!item.hSubMenu && !(item.fType & MFT_SEPARATOR) && !RibbonCommandState(item.wID).enabled)
                item.fState |= MFS_DISABLED;
            if (::InsertMenuItemW(wrapper.popup, wrapper.borrowed, TRUE, &item)) ++wrapper.borrowed;
        }
        CString settings = RibbonCommandLabel(ID_VIEW_OPTIONS);
        settings.Replace(L"&", L"&&");
        const auto state = RibbonCommandState(ID_VIEW_OPTIONS);
        wrapper.popup.AppendMenuW(MF_SEPARATOR);
        wrapper.popup.AppendMenuW(MF_STRING | (state.enabled ? 0 : MF_GRAYED), ID_VIEW_OPTIONS, settings);
        if (ThemeManager::IsHighContrast())
            command = static_cast<UINT>(m_MenuBar.TrackPopupMenu(wrapper.popup, flags, anchor.left, anchor.bottom));
        else
            command = ThemeManager::TrackRibbonPopupMenu(wrapper.popup, flags | TPM_NONOTIFY,
                anchor.left, anchor.bottom, m_hWnd, FbeRibbon::DrawRibbonOutline);
    }
    else if (position >= 0)
    {
        if (HMENU submenu = ::GetSubMenu(root, position))
            command = static_cast<UINT>(m_MenuBar.TrackPopupMenu(submenu, flags, anchor.left, anchor.bottom));
    }
    else
    {
        BorrowedMenuRoot wrapper;
        CMenu& popup = wrapper.popup;
        if (!popup.CreatePopupMenu()) return;
        for (int index = 0; index < ::GetMenuItemCount(root); ++index)
        {
            HMENU submenu = ::GetSubMenu(root, index);
            wchar_t name[MAX_LOAD_STRING + 1] = {};
            if (!submenu || !::GetMenuStringW(root, index, name, _countof(name), MF_BYPOSITION)) continue;
            if (popup.AppendMenu(MF_POPUP, submenu, name)) ++wrapper.borrowed;
        }
        CMenu extra;
        if (extra.CreatePopupMenu())
        {
            const int catalog = m_aButtons.FindKey(m_CmdToolbar);
            if (catalog >= 0)
            {
                const TBBUTTONS& buttons = m_aButtons.GetValueAt(catalog);
                for (int index = 0; index < buttons.GetSize(); ++index)
                {
                    const UINT id = static_cast<UINT>(buttons[index].idCommand);
                    if (!id || (buttons[index].fsStyle & BTNS_SEP) || FindMenuPositionByCommand(root, id) >= 0) continue;
                    CString caption = RibbonCommandLabel(id);
                    if (caption.IsEmpty()) continue;
                    caption.Replace(L"&", L"&&");
                    const auto state = RibbonCommandState(id);
                    extra.AppendMenu(MF_STRING | (state.enabled ? 0 : MF_GRAYED) |
                        (state.checked ? MF_CHECKED : 0), id, caption);
                }
            }
            if (extra.GetMenuItemCount() > 0 && popup.AppendMenu(MF_POPUP, extra.m_hMenu,
                FbeLoadRuntimeStringByKey(L"fbe.ribbon.toolbar_commands", L"Toolbar commands"))) extra.Detach();
        }
        // Commands without a menu item also retain their current hotkey names.
        for (const auto& group : _Settings.m_hotkey_groups)
        {
            const bool dynamicGroup = group.m_reg_name == L"Scripts" || group.m_reg_name == L"Plugins";
            CMenu options;
            if (!options.CreatePopupMenu()) continue;
            for (const auto& hotkey : group.m_hotkeys)
            {
                const UINT id = hotkey.m_accel.cmd;
                if ((dynamicGroup && id != ID_LAST_PLUGIN && id != ID_LAST_SCRIPT) || !id || hotkey.m_name.IsEmpty() || FindMenuPositionByCommand(root, id) >= 0 ||
                    FindMenuPositionByCommand(popup, id) >= 0) continue;
                CString label = hotkey.m_name;
                label.Replace(L"&", L"&&");
                if (hotkey.m_accel.key) label += L"\t" + U::AccelToString(hotkey.m_accel);
                const auto state = RibbonCommandState(id);
                options.AppendMenu(MF_STRING | (state.enabled ? 0 : MF_GRAYED) |
                    (state.checked ? MF_CHECKED : 0), id, label);
            }
            if (options.GetMenuItemCount() > 0 && popup.AppendMenu(MF_POPUP, options.m_hMenu, group.m_name)) options.Detach();
        }
        command = static_cast<UINT>(m_MenuBar.TrackPopupMenu(popup, flags, anchor.left, anchor.bottom));
    }
    if (command) ExecuteRibbonCommand(command);
}

void CMainFrame::ExecuteRibbonCommand(UINT command)
{
    if (!RibbonCommandState(command).enabled) return;
    if (::IsChild(*m_ribbon, ::GetFocus())) m_view.SetFocus();
    SendMessage(WM_COMMAND, MAKEWPARAM(command, 0), 0);
}

void CMainFrame::UpdateRibbonBand()
{
    if (!m_ribbon) return;
    const int band = m_rebar.IdToIndex(RibbonBandId);
    if (band < 0) return;
    REBARBANDINFO info = {};
    info.cbSize = sizeof(info);
    info.fMask = RBBIM_CHILDSIZE;
    info.cxMinChild = static_cast<UINT>(UiMetrics::Scale(100));
    info.cyMinChild = static_cast<UINT>(m_ribbon->PreferredHeight());
    info.cyChild = info.cyMinChild;
    info.cyMaxChild = info.cyMinChild;
    info.cyIntegral = 1;
    m_rebar.SetBandInfo(band, &info);
    UpdateLayout();
}

void CMainFrame::UpdateRibbonContextBands()
{
    const HWND focus = ::GetFocus();
    const bool body = m_document_session.HasDocument() && m_editor_view_state.Current() == BODY;
    const auto focused = [focus](HWND band) { return focus && (focus == band || ::IsChild(band, focus)); };
    const bool hasLink = m_selection_context.anchor || m_selection_context.image;
    const bool hasTable = m_selection_context.table || m_selection_context.tableCell;
    const bool links = m_ribbonLinksVisible.value_or(body && (hasLink || focused(m_contextAttributeBars.LinksBar())));
    const bool table = m_ribbonTableVisible.value_or(body &&
        (hasTable || focused(m_contextAttributeBars.TableBar()) || focused(m_contextAttributeBars.TableBar2())));
    const bool visible[] = {links, table, table};
    bool changed = false;
    for (int index = 0; index < _countof(visible); ++index)
    {
        const int id = ATL_IDW_BAND_FIRST + 3 + index;
        const int band = m_rebar.IdToIndex(id);
        if (band >= 0 && IsBandVisible(id) != visible[index] && m_rebar.ShowBand(band, visible[index]))
        {
            UISetCheck(id, visible[index]);
            changed = true;
        }
    }
    if (changed) UpdateLayout();
}

void CMainFrame::InitializeRibbon()
{
    if (!_Settings.RibbonEnabled() || DeploymentContext::HasCommandLineSwitch(L"--classic-ui")) return;
    const int menuBand = m_rebar.IdToIndex(ATL_IDW_BAND_FIRST);
    const int toolbarBand = m_rebar.IdToIndex(ATL_IDW_BAND_FIRST + 1);
    if (menuBand < 0 || toolbarBand < 0) return;
    REBARBANDINFO toolbarInfo = {};
    toolbarInfo.cbSize = sizeof(toolbarInfo);
    toolbarInfo.fMask = RBBIM_STYLE;
    REBARBANDINFO menuInfo = toolbarInfo;
    if (!m_rebar.GetBandInfo(toolbarBand, &toolbarInfo) || !m_rebar.GetBandInfo(menuBand, &menuInfo)) return;

    std::unique_ptr<FbeRibbon::Host> host;
    try
    {
        host = std::make_unique<FbeRibbon::Host>();
        FbeRibbon::Bindings bindings;
        bindings.label = [this](UINT command) { return RibbonCommandLabel(command); };
        bindings.shortcut = [](UINT command) -> CString {
            for (const auto& group : _Settings.m_hotkey_groups)
                for (const auto& hotkey : group.m_hotkeys)
                    if (hotkey.m_accel.cmd == command && hotkey.m_accel.key)
                        return U::AccelToString(hotkey.m_accel);
            return {};
        };
        bindings.detail = [this](UINT command) -> CString {
            const auto tip = [](LPCWSTR key, LPCWSTR fallback) { return FbeLoadRuntimeStringByKey(key, fallback); };
            if (RequiresOpenDocument(static_cast<WORD>(command)) && !m_document_session.HasDocument())
                return tip(L"fbe.ribbon.tip.no_document", L"Open a book to use this action.");
            switch (command)
            {
            case ID_FILE_SAVE: return tip(L"fbe.ribbon.tip.save", L"Save the current book to its file.");
            case ID_FILE_OPEN: return tip(L"fbe.ribbon.tip.open", L"Open a book for editing.");
            case ID_VIEW_BODY: return tip(L"fbe.ribbon.tip.body", L"Edit the text and structure of the book visually.");
            case ID_VIEW_DESC: return tip(L"fbe.ribbon.tip.description", L"Edit book metadata such as its title and authors.");
            case ID_VIEW_SOURCE: return tip(L"fbe.ribbon.tip.source", L"View and edit the FB2 XML source.");
            case ID_FILE_VALIDATE: return tip(L"fbe.ribbon.tip.validate", L"Check the document against the FB2 schema.");
            case ID_EDIT_BOLD: return tip(L"fbe.ribbon.tip.bold", L"Toggle bold formatting in the visual text editor.");
            case ID_EDIT_FIND: return tip(L"fbe.ribbon.tip.find", L"Open the search dialog for the current editor view.");
            case ID_EDIT_REPLACE: return tip(L"fbe.ribbon.tip.replace", L"Open the dialog to find and replace text.");
            case ID_EDIT_PASTE: return tip(L"fbe.ribbon.tip.paste", L"Insert the current clipboard contents.");
            case ID_EDIT_PASTE_TEXT: return tip(L"fbe.ribbon.tip.paste_text", L"Insert clipboard text without its original formatting.");
            case ID_EDIT_UNDO: return tip(L"fbe.ribbon.tip.undo", L"Undo the most recent available edit.");
            case ID_EDIT_REDO: return tip(L"fbe.ribbon.tip.redo", L"Redo the most recently undone edit.");
            case ID_LAST_SCRIPT:
                if (const auto* script = m_scripts.LastScript())
                    return tip(L"fbe.ribbon.tip.last_script", L"Run the last script used in this editor.") + L"\r\n" + script->name;
                return tip(L"fbe.ribbon.tip.no_script", L"Run a script first to make this action available.");
            default: return GetRuntimeToolbarToolTipText(command);
            }
        };
        bindings.keyTipAvailable = [](WORD key) {
            for (const auto& group : _Settings.m_hotkey_groups)
                for (const auto& hotkey : group.m_hotkeys)
                    if ((hotkey.m_accel.fVirt & FVIRTKEY) && !(hotkey.m_accel.fVirt & (FCONTROL | FALT | FSHIFT)) &&
                        hotkey.m_accel.key == key) return false;
            return true;
        };
        bindings.state = [this](UINT command) { return RibbonCommandState(command); };
        bindings.execute = [this](UINT command) { ExecuteRibbonCommand(command); };
        bindings.showMenu = [this](FbeRibbon::Tab tab, const RECT& anchor) { ShowRibbonMenu(tab, anchor); };
        bindings.tabAvailable = [this](FbeRibbon::Tab tab) { return RibbonTabAvailable(tab); };
        bindings.layoutChanged = [this]() { UpdateRibbonBand(); };
        bindings.focusEditor = [this]() { m_view.SetFocus(); };
        if (!host->Initialize(m_rebar, std::move(bindings), _Settings.RibbonCollapsed(), _Settings.RibbonTab(), _Settings.RibbonQuickAccess(), _Settings.RibbonViewButtons()))
            host.reset();
    }
    catch (const std::bad_alloc&) { host.reset(); }
    catch (const ATL::CAtlException&) { host.reset(); }
    if (!host)
    {
        StartupTrace::Event(L"ribbon", L"RIB001", L"Could not create the ribbon host. Classic remains active.");
        return;
    }

    RECT client = {};
    GetClientRect(&client);
    REBARBANDINFO info = {};
    info.cbSize = sizeof(info);
    info.fMask = RBBIM_STYLE | RBBIM_CHILD | RBBIM_CHILDSIZE | RBBIM_SIZE | RBBIM_ID;
    info.fStyle = RBBS_BREAK | RBBS_NOGRIPPER | RBBS_VARIABLEHEIGHT;
    info.hwndChild = *host;
    info.wID = RibbonBandId;
    info.cx = static_cast<UINT>(max(0L, client.right));
    info.cxMinChild = static_cast<UINT>(UiMetrics::Scale(100));
    info.cyMinChild = static_cast<UINT>(host->PreferredHeight());
    info.cyChild = info.cyMinChild;
    info.cyMaxChild = info.cyMinChild;
    info.cyIntegral = 1;
    if (RuntimeTests::IsScenario(L"ribbon-fallback") || !m_rebar.InsertBand(0, &info))
    {
        host->DestroyWindow();
        StartupTrace::Event(L"ribbon", L"RIB002", L"Could not add the ribbon band. Classic remains active.");
        return;
    }
    const int currentMenu = m_rebar.IdToIndex(ATL_IDW_BAND_FIRST);
    const int currentToolbar = m_rebar.IdToIndex(ATL_IDW_BAND_FIRST + 1);
    if (!m_rebar.ShowBand(currentMenu, FALSE) || !m_rebar.ShowBand(currentToolbar, FALSE))
    {
        m_rebar.ShowBand(currentMenu, (menuInfo.fStyle & RBBS_HIDDEN) == 0);
        m_rebar.ShowBand(currentToolbar, (toolbarInfo.fStyle & RBBS_HIDDEN) == 0);
        m_rebar.DeleteBand(m_rebar.IdToIndex(RibbonBandId));
        host->DestroyWindow();
        StartupTrace::Event(L"ribbon", L"RIB003", L"Could not change main bands. Classic remains active.");
        return;
    }
    m_classicCommandBandHidden = (toolbarInfo.fStyle & RBBS_HIDDEN) != 0;
    m_classicMenuBandHidden = (menuInfo.fStyle & RBBS_HIDDEN) != 0;
    UIEnable(ATL_IDW_BAND_FIRST, FALSE);
    UIEnable(ATL_IDW_BAND_FIRST + 1, FALSE);
    for (int index = 0; index < _countof(m_classicContextBandVisible); ++index)
        m_classicContextBandVisible[index] = IsBandVisible(ATL_IDW_BAND_FIRST + 3 + index);
    m_ribbon = std::move(host);
    UpdateRibbonContextBands();
    UpdateRibbonBand();
    StartupTrace::Event(L"ribbon", L"RIB100", L"Ribbon initialized.");
}
