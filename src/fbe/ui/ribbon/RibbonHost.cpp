#include "stdafx.h"
#include "../../RuntimeLocalization.h"
#include "../../ThemeManager.h"
#include "../../UiMetrics.h"
#include "RibbonHost.h"

namespace FbeRibbon
{
namespace
{
CString Localize(Text text)
{
    return FbeLoadRuntimeStringByKey(text.key, text.fallback);
}

CString TabLabel(Tab tab)
{
    return Localize(TabLabels[static_cast<size_t>(tab)]);
}

CString MenuText(CString text)
{
    text.Replace(L"&", L"&&");
    return text;
}

RECT Anchor(HWND button)
{
    RECT rect = {};
    ::GetWindowRect(button, &rect);
    return rect;
}
}

Host::~Host()
{
    if (IsWindow()) DestroyWindow();
}

bool Host::Initialize(HWND parent, Bindings bindings, bool collapsed, int tab, const CString& quickAccess)
{
    m_bindings = std::move(bindings);
    m_collapsed = collapsed;
    if (tab >= 0 && tab < static_cast<int>(Tab::Table)) m_tab = static_cast<Tab>(tab);
    LoadQuickAccess(quickAccess);
    RECT initialBounds = {};
    if (!Create(parent, initialBounds, nullptr, WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, WS_EX_CONTROLPARENT))
        return false;
    if (!CreateControls())
    {
        DestroyWindow();
        return false;
    }
    m_ready = true;
    RefreshPresentation();
    RefreshState();
    return true;
}

bool Host::CreateButton(Control& control, bool toggle)
{
    const DWORD style = toggle ? BS_CHECKBOX | BS_PUSHLIKE : BS_PUSHBUTTON;
    control.hwnd = ::CreateWindowExW(0, L"BUTTON", nullptr, WS_CHILD | WS_TABSTOP | style, 0, 0, 0, 0,
        m_hWnd, nullptr, _Module.GetModuleInstance(), nullptr);
    return control.hwnd != nullptr;
}

bool Host::CreateGroup(GroupControls& controls, const Group& group)
{
    controls.group = &group;
    controls.caption.hwnd = ::CreateWindowExW(0, L"STATIC", nullptr, WS_CHILD | SS_CENTER | SS_NOPREFIX,
        0, 0, 0, 0, m_hWnd, nullptr, _Module.GetModuleInstance(), nullptr);
    if (!controls.caption.hwnd) return false;
    for (const Command& command : group.commands)
    {
        controls.buttons.push_back({command, {}});
        auto& control = controls.buttons.back().control;
        if (!CreateButton(control, command.toggle)) return false;
        control.iconCommand = command.id;
        ::SetWindowLongPtrW(control.hwnd, GWLP_ID, static_cast<LONG_PTR>(command.id));
        m_tooltip.AddTool(control.hwnd, LPSTR_TEXTCALLBACKW);
    }
    return true;
}

bool Host::CreateControls()
{
    // The WTL tooltip wrapper calculates a width and height from this rectangle.
    RECT tooltipBounds = {};
    if (!m_tooltip.Create(m_hWnd, tooltipBounds, nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX)) return false;
    for (auto* control : {&m_all, &m_chooseTab, &m_overflow, &m_customize, &m_collapse, &m_tabMenu})
        if (!CreateButton(*control)) return false;
    for (size_t index = 0; index < _countof(m_tabs); ++index)
    {
        if (!CreateButton(m_tabs[index], true)) return false;
        ::SetWindowLongPtrW(m_tabs[index].hwnd, GWLP_ID, static_cast<LONG_PTR>(FirstTabControl + index));
    }
    ::SetWindowLongPtrW(m_all.hwnd, GWLP_ID, AllCommandsControl);
    ::SetWindowLongPtrW(m_collapse.hwnd, GWLP_ID, CollapseControl);
    ::SetWindowLongPtrW(m_overflow.hwnd, GWLP_ID, OverflowControl);
    for (auto& button : m_quickButtons)
    {
        if (!CreateButton(button.control)) return false;
        m_tooltip.AddTool(button.control.hwnd, LPSTR_TEXTCALLBACKW);
    }
    size_t buttonCount = _countof(m_tabs) + _countof(m_quickButtons) + 6;
    for (const Group& group : Groups)
    {
        buttonCount += group.commands.size();
        m_groups.emplace_back();
        if (!CreateGroup(m_groups.back(), group)) return false;
    }
    m_navigation.reserve(buttonCount);
    m_groupSeparators.reserve(m_groups.size());
    return true;
}

int Host::Scale(int value) const
{
    return UiMetrics::ScaleForDpi(value, m_dpi);
}

void Host::SetCaption(Control& control, const CString& text)
{
    control.text = text;
    ::SetWindowTextW(control.hwnd, (::GetWindowLongPtrW(control.hwnd, GWL_STYLE) & WS_TABSTOP) ? MenuText(text) : text);
    HFONT font = UiMetrics::DialogFont();
    ::SendMessageW(control.hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
    CClientDC dc(m_hWnd);
    HGDIOBJ oldFont = font ? ::SelectObject(dc, font) : nullptr;
    SIZE extent = {};
    ::GetTextExtentPoint32W(dc, text, text.GetLength(), &extent);
    if (oldFont) ::SelectObject(dc, oldFont);
    control.width = max(Scale(36), extent.cx + Scale(18 + (control.iconCommand ? 20 : 0)));
}

void Host::RefreshPresentation()
{
    if (!m_ready) return;
    m_dpi = UiMetrics::DpiForWindow(m_hWnd);
    m_row = Scale(27);
    ThemeManager::ApplyToWindow(m_hWnd);
    SetCaption(m_all, Localize({L"fbe.ribbon.all_commands", L"All commands"}));
    SetCaption(m_chooseTab, Localize({L"fbe.ribbon.tabs", L"Tabs"}));
    SetCaption(m_overflow, Localize({L"fbe.ribbon.more", L"More commands"}));
    SetCaption(m_customize, Localize({L"fbe.ribbon.quick_access", L"Quick access"}));
    SetCaption(m_collapse, Localize(m_collapsed ? Text{L"fbe.ribbon.expand", L"Expand"} : Text{L"fbe.ribbon.collapse", L"Collapse"}));
    for (size_t index = 0; index < _countof(m_tabs); ++index)
        SetCaption(m_tabs[index], TabLabel(static_cast<Tab>(index)));
    SetCaption(m_tabMenu, TabLabel(m_tab) + L" …");
    for (auto& group : m_groups)
    {
        SetCaption(group.caption, Localize(group.group->label));
        for (auto& button : group.buttons)
            SetCaption(button.control, m_bindings.label(button.command.id));
    }
    UpdateQuickButtons();
    m_tooltip.SetMaxTipWidth(Scale(380));
    Arrange();
    Invalidate();
}

void Host::UpdateQuickButtons()
{
    for (size_t index = 0; index < m_quickAccess.size(); ++index)
    {
        auto& button = m_quickButtons[index];
        button.command = *FindCommand(m_quickAccess[index]);
        button.control.iconCommand = button.command.id;
        const DWORD style = button.command.toggle ? BS_CHECKBOX | BS_PUSHLIKE : BS_PUSHBUTTON;
        ::SendMessageW(button.control.hwnd, BM_SETSTYLE, style, TRUE);
        ::SetWindowLongPtrW(button.control.hwnd, GWLP_ID, static_cast<LONG_PTR>(button.command.id));
        SetCaption(button.control, m_bindings.label(button.command.id));
        UpdateButton(button);
    }
}

void Host::UpdateButton(const CommandButton& button)
{
    const CommandState state = m_bindings.state(button.command.id);
    const bool enabled = state.enabled;
    if (enabled != (::IsWindowEnabled(button.control.hwnd) != FALSE))
        ::EnableWindow(button.control.hwnd, enabled);
    if (button.command.toggle)
    {
        const LRESULT checked = state.checked ? BST_CHECKED : BST_UNCHECKED;
        if (::SendMessageW(button.control.hwnd, BM_GETCHECK, 0, 0) != checked)
        {
            ::SendMessageW(button.control.hwnd, BM_SETCHECK, static_cast<WPARAM>(checked), 0);
            ::InvalidateRect(button.control.hwnd, nullptr, FALSE);
        }
    }
}

void Host::RefreshState()
{
    if (!m_ready) return;
    if (!m_bindings.tabAvailable(m_tab))
    {
        m_tab = Tab::Home;
        SetCaption(m_tabMenu, TabLabel(m_tab) + L" …");
        m_transient = false;
        m_bindings.layoutChanged();
    }
    for (size_t index = 0; index < _countof(m_tabs); ++index)
    {
        const bool available = m_bindings.tabAvailable(static_cast<Tab>(index));
        if (available == (::IsWindowEnabled(m_tabs[index].hwnd) == FALSE))
        {
            ::EnableWindow(m_tabs[index].hwnd, available);
            Arrange();
        }
    }
    for (size_t index = 0; index < m_quickAccess.size(); ++index) UpdateButton(m_quickButtons[index]);
    if (m_collapsed && !m_transient) return;
    for (const auto& group : m_groups)
        if (group.group->tab == m_tab)
            for (const auto& button : group.buttons) UpdateButton(button);
}

int Host::PreferredHeight() const
{
    return Scale(8) + m_row * 2 + ((!m_collapsed || m_transient) ? 2 * m_row + Scale(25) : 0);
}

void Host::Show(Control& control, int x, int y, int width, int height)
{
    const bool shown = width > 0;
    if (!shown)
    {
        if (::GetWindowLongPtrW(control.hwnd, GWL_STYLE) & WS_VISIBLE) ::ShowWindow(control.hwnd, SW_HIDE);
        return;
    }
    ::SetWindowPos(control.hwnd, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    if (::GetWindowLongPtrW(control.hwnd, GWL_STYLE) & WS_TABSTOP) m_navigation.push_back(control.hwnd);
}

void Host::Arrange()
{
    if (!m_ready) return;
    RECT rect = {};
    GetClientRect(&rect);
    int left = Scale(4);
    const int gap = Scale(3);
    const int right = max(left, rect.right - left);
    const int height = m_row - gap;
    m_navigation.clear();
    m_groupSeparators.clear();

    auto place = [&](Control& control, int& x, int y, int limit, bool allowClip = false)
    {
        const int room = limit - x;
        const int width = control.width <= room ? control.width : allowClip ? max(0, room) : 0;
        Show(control, x, y, width, height);
        if (width > 0) x += width + gap;
        return width > 0;
    };

    int x = left;
    const int top = left;
    place(m_all, x, top, right, true);
    place(m_customize, x, top, right);
    for (size_t index = 0; index < _countof(m_quickButtons); ++index)
    {
        auto& control = m_quickButtons[index].control;
        if (index >= m_quickAccess.size()) Show(control, 0, 0, 0, 0);
        else place(control, x, top, right);
    }

    x = left;
    const int tabsY = top + m_row;
    const int collapseWidth = min(m_collapse.width, max(0, (right - left) / 2));
    const int tabsRight = right - collapseWidth - gap;
    int totalTabs = 0;
    for (size_t index = 0; index < _countof(m_tabs); ++index)
        if (m_bindings.tabAvailable(static_cast<Tab>(index))) totalTabs += m_tabs[index].width + gap;
    const bool compact = tabsRight - x < totalTabs;
    if (compact) place(m_chooseTab, x, tabsY, tabsRight, true);
    else Show(m_chooseTab, 0, 0, 0, 0);
    for (size_t index = 0; index < _countof(m_tabs); ++index)
    {
        auto& control = m_tabs[index];
        const Tab tab = static_cast<Tab>(index);
        const bool active = tab == m_tab;
        ::SendMessageW(control.hwnd, BM_SETCHECK, active ? BST_CHECKED : BST_UNCHECKED, 0);
        if ((!compact || active) && m_bindings.tabAvailable(tab))
            place(control, x, tabsY, tabsRight);
        else
            Show(control, 0, 0, 0, 0);
    }
    Show(m_collapse, right - collapseWidth, tabsY, collapseWidth, height);
    ArrangeGroups(right, tabsY + m_row + gap);
    Invalidate();
}

void Host::ArrangeGroups(int right, int y)
{
    const int gap = Scale(4);
    int x = gap;
    const bool expanded = !m_collapsed || m_transient;
    const bool menu = m_tab == Tab::File || m_tab == Tab::Scripts || m_tab == Tab::Help;
    const int available = right - m_overflow.width - gap;
    bool overflow = false;
    if (expanded && menu && x + m_tabMenu.width <= available)
    {
        Show(m_tabMenu, x, y, m_tabMenu.width, m_row - gap);
        x += m_tabMenu.width + gap;
    }
    else Show(m_tabMenu, 0, 0, 0, 0);
    for (auto& group : m_groups)
    {
        const bool active = expanded && group.group->tab == m_tab;
        int buttonWidth = 0;
        const size_t rows = group.group->large ? 1 : 2;
        for (size_t index = 0; index < group.buttons.size(); index += rows)
        {
            const int first = group.buttons[index].control.width;
            const int second = rows == 2 && index + 1 < group.buttons.size() ? group.buttons[index + 1].control.width : 0;
            buttonWidth += max(first, second) + gap;
        }
        const int groupWidth = max(buttonWidth, group.caption.width);
        const bool fits = active && x + groupWidth <= available;
        overflow |= active && !fits;
        const int groupStart = x;
        int column = x;
        for (size_t index = 0; index < group.buttons.size(); index += rows)
        {
            auto& first = group.buttons[index].control;
            Control* second = rows == 2 && index + 1 < group.buttons.size() ? &group.buttons[index + 1].control : nullptr;
            const int width = fits ? max(first.width, second ? second->width : 0) : 0;
            Show(first, column, y, width, (rows == 1 ? 2 * m_row : m_row) - gap);
            if (second) Show(*second, column, y + m_row, width, m_row - gap);
            if (fits) column += width + gap;
        }
        Show(group.caption, groupStart, y + 2 * m_row, fits ? groupWidth : 0, Scale(19));
        if (fits)
        {
            x = groupStart + groupWidth + 2 * gap;
            m_groupSeparators.push_back(x - gap);
        }
    }
    if (expanded && (overflow || menu))
        Show(m_overflow, x, y, min(m_overflow.width, right - x), m_row - gap);
    else
        Show(m_overflow, 0, 0, 0, 0);
}

void Host::SelectTab(Tab tab)
{
    if (!m_bindings.tabAvailable(tab)) return;
    m_tab = tab;
    SetCaption(m_tabMenu, TabLabel(m_tab) + L" …");
    m_transient = m_collapsed;
    m_bindings.layoutChanged();
    Arrange();
    RefreshState();
}

UINT Host::Track(HMENU menu, HWND anchor) const
{
    const RECT rect = Anchor(anchor);
    return ThemeManager::TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_LEFTALIGN | TPM_VERTICAL,
        rect.left, rect.bottom, m_hWnd);
}

void Host::ShowTabs(HWND anchor)
{
    CMenu popup;
    if (!popup.CreatePopupMenu()) return;
    for (size_t index = 0; index < _countof(m_tabs); ++index)
    {
        const auto tab = static_cast<Tab>(index);
        if (!m_bindings.tabAvailable(tab)) continue;
        popup.AppendMenuW(MF_STRING | (tab == m_tab ? MF_CHECKED : MF_UNCHECKED), index + 1, MenuText(TabLabel(tab)));
    }
    const UINT selected = Track(popup, anchor);
    if (selected) SelectTab(static_cast<Tab>(selected - 1));
}

void Host::AddMenuCommand(CMenuHandle menu, const Command& command, UINT item) const
{
    const CommandState state = m_bindings.state(command.id);
    UINT flags = MF_STRING;
    if (!state.enabled) flags |= MF_GRAYED;
    if (command.toggle && state.checked) flags |= MF_CHECKED;
    CString caption = MenuText(m_bindings.label(command.id));
    const CString tooltip = m_bindings.tooltip(command.id);
    if (caption.IsEmpty()) caption = MenuText(tooltip);
    menu.AppendMenuW(flags, item, caption);
}

void Host::ShowGroups(HWND anchor)
{
    CMenu popup;
    if (!popup.CreatePopupMenu()) return;
    constexpr UINT tabMenu = 1;
    if (m_tab == Tab::File || m_tab == Tab::Scripts || m_tab == Tab::Help)
        popup.AppendMenuW(MF_STRING, tabMenu, MenuText(TabLabel(m_tab) + L" …"));
    for (const auto& group : m_groups)
    {
        if (group.group->tab != m_tab) continue;
        CMenu submenu;
        if (!submenu.CreatePopupMenu()) continue;
        for (const auto& button : group.buttons) AddMenuCommand(submenu.m_hMenu, button.command, button.command.id);
        if (popup.AppendMenuW(MF_POPUP, reinterpret_cast<UINT_PTR>(submenu.m_hMenu), MenuText(Localize(group.group->label))))
            submenu.Detach();
    }
    const UINT selected = Track(popup, anchor);
    if (selected == tabMenu) m_bindings.showMenu(m_tab, Anchor(anchor));
    else if (const Command* command = FindCommand(selected)) Invoke(*command);
}

void Host::LoadQuickAccess(const CString& setting)
{
    m_quickAccess.clear();
    if (setting == L"none") return;
    int position = 0;
    while (position >= 0 && m_quickAccess.size() < MaxQuickAccess)
    {
        const CString token = setting.Tokenize(L",", position);
        if (token.IsEmpty() || token.GetLength() > 5 || token.SpanIncluding(L"0123456789") != token) continue;
        const UINT id = static_cast<UINT>(_wtoi(token));
        if (FindCommand(id) && std::find(m_quickAccess.cbegin(), m_quickAccess.cend(), id) == m_quickAccess.cend())
            m_quickAccess.push_back(id);
    }
    if (m_quickAccess.empty()) m_quickAccess.assign(std::begin(DefaultQuickAccess), std::end(DefaultQuickAccess));
}

CString Host::QuickAccessSettings() const
{
    if (m_quickAccess.empty()) return CString(L"none");
    CString result;
    for (UINT id : m_quickAccess) result.AppendFormat(result.IsEmpty() ? L"%u" : L",%u", id);
    return result;
}

void Host::ShowQuickAccess(HWND anchor)
{
    CMenu popup;
    if (!popup.CreatePopupMenu()) return;
    constexpr UINT reset = 1, invoke = 10, remove = 20, earlier = 30, later = 40, add = 100;
    for (size_t index = 0; index < m_quickAccess.size(); ++index)
    {
        const UINT offset = static_cast<UINT>(index);
        const auto& command = *FindCommand(m_quickAccess[index]);
        CMenu submenu;
        if (!submenu.CreatePopupMenu()) continue;
        AddMenuCommand(submenu.m_hMenu, command, invoke + offset);
        submenu.AppendMenuW(MF_SEPARATOR);
        submenu.AppendMenuW(MF_STRING | (index == 0 ? MF_GRAYED : 0), earlier + offset, Localize({L"fbe.ribbon.quick.earlier", L"Move earlier"}));
        submenu.AppendMenuW(MF_STRING | (index + 1 == m_quickAccess.size() ? MF_GRAYED : 0), later + offset, Localize({L"fbe.ribbon.quick.later", L"Move later"}));
        submenu.AppendMenuW(MF_STRING, remove + offset, Localize({L"fbe.ribbon.quick.remove", L"Remove"}));
        if (popup.AppendMenuW(MF_POPUP, reinterpret_cast<UINT_PTR>(submenu.m_hMenu), MenuText(m_bindings.label(command.id))))
            submenu.Detach();
    }
    std::vector<UINT> candidates;
    CMenu additions;
    if (m_quickAccess.size() < MaxQuickAccess && additions.CreatePopupMenu())
    {
        for (const auto& group : Groups)
        {
            CMenu subgroup;
            if (!subgroup.CreatePopupMenu()) continue;
            const size_t start = candidates.size();
            for (const auto& command : group.commands)
            {
                if (std::find(m_quickAccess.begin(), m_quickAccess.end(), command.id) != m_quickAccess.end() ||
                    std::find(candidates.begin(), candidates.end(), command.id) != candidates.end()) continue;
                if (subgroup.AppendMenuW(MF_STRING, add + candidates.size(), MenuText(m_bindings.label(command.id))))
                    candidates.push_back(command.id);
            }
            if (start != candidates.size() && additions.AppendMenuW(MF_POPUP,
                reinterpret_cast<UINT_PTR>(subgroup.m_hMenu), MenuText(Localize(group.label)))) subgroup.Detach();
        }
        if (popup.AppendMenuW(MF_POPUP, reinterpret_cast<UINT_PTR>(additions.m_hMenu),
            Localize({L"fbe.ribbon.quick.add", L"Add command"}))) additions.Detach();
    }
    popup.AppendMenuW(MF_STRING, reset, Localize({L"fbe.ribbon.quick.reset", L"Reset quick access"}));
    const UINT selected = Track(popup, anchor);
    if (selected == reset) LoadQuickAccess(CString());
    else if (selected >= add && selected - add < candidates.size()) m_quickAccess.push_back(candidates[selected - add]);
    else if (selected >= invoke && selected - invoke < m_quickAccess.size())
    {
        Invoke(*FindCommand(m_quickAccess[selected - invoke]));
        return;
    }
    else if (selected >= remove && selected - remove < m_quickAccess.size()) m_quickAccess.erase(m_quickAccess.begin() + (selected - remove));
    else if (selected > earlier && selected - earlier < m_quickAccess.size())
        std::swap(m_quickAccess[selected - earlier], m_quickAccess[selected - earlier - 1]);
    else if (selected >= later && selected - later + 1 < m_quickAccess.size())
        std::swap(m_quickAccess[selected - later], m_quickAccess[selected - later + 1]);
    else return;
    UpdateQuickButtons();
    Arrange();
}

void Host::Invoke(const Command& command)
{
    if (!m_bindings.state(command.id).enabled) return;
    if (m_transient)
    {
        m_transient = false;
        m_bindings.layoutChanged();
    }
    m_bindings.execute(command.id);
}

void Host::FocusMenu()
{
    ::SetFocus(m_all.hwnd);
}

bool Host::PreTranslate(MSG& message)
{
    if (!m_ready) return false;
    if (m_transient && message.message == WM_LBUTTONDOWN && !::IsChild(m_hWnd, message.hwnd))
    {
        m_transient = false;
        m_bindings.layoutChanged();
    }
    if (message.message != WM_KEYDOWN) return false;
    const HWND focus = ::GetFocus();
    if (!::IsChild(m_hWnd, focus))
    {
        if (m_transient)
        {
            m_transient = false;
            m_bindings.layoutChanged();
        }
        return false;
    }
    if (message.wParam != VK_ESCAPE)
    {
        const bool tab = message.wParam == VK_TAB;
        const bool enter = message.wParam == VK_RETURN;
        if (!tab && !enter && message.wParam != VK_LEFT && message.wParam != VK_RIGHT) return false;
        if (::GetKeyState(VK_CONTROL) < 0 || ::GetKeyState(VK_MENU) < 0) return false;
        const auto current = std::find(m_navigation.begin(), m_navigation.end(), focus);
        if (current == m_navigation.end()) return false;
        if (enter)
        {
            if (!(message.lParam & (1L << 30)) && ::IsWindowEnabled(focus))
                ::SendMessageW(focus, BM_CLICK, 0, 0);
            return true;
        }
        const bool back = message.wParam == VK_LEFT || (tab && ::GetKeyState(VK_SHIFT) < 0);
        const int count = static_cast<int>(m_navigation.size());
        const int start = static_cast<int>(current - m_navigation.begin());
        for (int step = 1; step <= count; ++step)
        {
            const int next = start + (back ? -step : step);
            if (tab && (next < 0 || next >= count)) break;
            const HWND target = m_navigation[(next + count) % count];
            if (::IsWindowEnabled(target))
            {
                ::SetFocus(target);
                return true;
            }
        }
        if (!tab) return true;
    }
    if (m_transient)
    {
        m_transient = false;
        m_bindings.layoutChanged();
    }
    m_bindings.focusEditor();
    return true;
}

LRESULT Host::OnSize(UINT, WPARAM, LPARAM, BOOL&)
{
    Arrange();
    return 0;
}

LRESULT Host::OnEraseBackground(UINT, WPARAM wParam, LPARAM, BOOL&)
{
    RECT rect = {};
    GetClientRect(&rect);
    const HDC dc = reinterpret_cast<HDC>(wParam);
    ::FillRect(dc, &rect, ThemeManager::WindowBrush());
    const int headerBottom = min(static_cast<int>(rect.bottom), Scale(4) + 2 * m_row);
    RECT header = {0, 0, rect.right, headerBottom};
    ::FillRect(dc, &header, ThemeManager::ControlBrush());
    const HBRUSH separator = ThemeManager::Brush(THEME_COLOR_SEPARATOR);
    RECT line = {rect.left, headerBottom, rect.right, headerBottom + Scale(1)};
    ::FillRect(dc, &line, separator);
    for (const int x : m_groupSeparators)
    {
        RECT divider = {x, headerBottom + Scale(6), x + Scale(1), rect.bottom - Scale(7)};
        ::FillRect(dc, &divider, separator);
    }
    return 1;
}

LRESULT Host::OnStaticColor(UINT, WPARAM wParam, LPARAM, BOOL&)
{
    const HDC dc = reinterpret_cast<HDC>(wParam);
    ::SetTextColor(dc, ThemeManager::SecondaryTextColor());
    ::SetBkColor(dc, ThemeManager::WindowColor());
    return reinterpret_cast<LRESULT>(ThemeManager::WindowBrush());
}

LRESULT Host::OnCommand(UINT, WPARAM wParam, LPARAM lParam, BOOL& handled)
{
    if (!m_ready || HIWORD(wParam) != BN_CLICKED || !lParam)
    {
        handled = FALSE;
        return 0;
    }
    const HWND button = reinterpret_cast<HWND>(lParam);
    if (button == m_all.hwnd) m_bindings.showMenu(Tab::Count, Anchor(button));
    else if (button == m_tabMenu.hwnd) m_bindings.showMenu(m_tab, Anchor(button));
    else if (button == m_chooseTab.hwnd) ShowTabs(button);
    else if (button == m_overflow.hwnd) ShowGroups(button);
    else if (button == m_customize.hwnd) ShowQuickAccess(button);
    else if (button == m_collapse.hwnd)
    {
        m_collapsed = !m_collapsed;
        m_transient = false;
        SetCaption(m_collapse, Localize(m_collapsed ? Text{L"fbe.ribbon.expand", L"Expand"} : Text{L"fbe.ribbon.collapse", L"Collapse"}));
        m_bindings.layoutChanged();
        Arrange();
        RefreshState();
    }
    else
    {
        for (size_t index = 0; index < _countof(m_tabs); ++index)
            if (button == m_tabs[index].hwnd) { SelectTab(static_cast<Tab>(index)); return 0; }
        for (size_t index = 0; index < m_quickAccess.size(); ++index)
            if (button == m_quickButtons[index].control.hwnd) { Invoke(m_quickButtons[index].command); return 0; }
        for (auto& group : m_groups)
            for (auto& entry : group.buttons)
                if (button == entry.control.hwnd) { Invoke(entry.command); return 0; }
    }
    return 0;
}

LRESULT Host::OnButtonDraw(int, LPNMHDR header, BOOL& handled)
{
    auto* draw = reinterpret_cast<NMCUSTOMDRAW*>(header);
    if (draw->dwDrawStage != CDDS_PREPAINT || ThemeManager::IsHighContrast())
    {
        handled = FALSE;
        return CDRF_DODEFAULT;
    }
    const HWND button = header->hwndFrom;
    const bool disabled = (::IsWindowEnabled(button) == FALSE);
    const bool checked = (::SendMessageW(button, BM_GETCHECK, 0, 0) == BST_CHECKED);
    const bool pressed = (draw->uItemState & CDIS_SELECTED) != 0;
    const bool hovered = (draw->uItemState & CDIS_HOT) != 0;
    const bool focused = ::GetFocus() == button;
    const bool allCommands = button == m_all.hwnd;
    const int id = ::GetDlgCtrlID(button);
    const bool tab = id >= FirstTabControl && id < FirstTabControl + static_cast<int>(Tab::Count);
    const HDC dc = draw->hdc;
    RECT rect = draw->rc;
    POINT buttonPosition = {};
    ::MapWindowPoints(button, m_hWnd, &buttonPosition, 1);
    ThemeColorRole background = buttonPosition.y < Scale(4) + 2 * m_row ? THEME_COLOR_CONTROL : THEME_COLOR_WINDOW;
    if (pressed || (checked && !tab)) background = THEME_COLOR_PRESSED;
    else if (hovered) background = THEME_COLOR_HOVER;
    else if (checked) background = THEME_COLOR_WINDOW;
    if (allCommands && !pressed && !hovered) background = THEME_COLOR_SELECTION_BACKGROUND;
    ::FillRect(dc, &rect, ThemeManager::Brush(background));
    if (tab && checked)
    {
        const RECT marker = {rect.left + Scale(3), rect.bottom - Scale(2), rect.right - Scale(3), rect.bottom};
        ::FillRect(dc, &marker, ThemeManager::Brush(THEME_COLOR_ACCENT));
    }
    else if (button == m_overflow.hwnd || button == m_customize.hwnd || button == m_tabMenu.hwnd)
    {
        ::FrameRect(dc, &rect, ThemeManager::Brush(THEME_COLOR_SEPARATOR));
    }
    if (focused)
    {
        RECT focus = rect;
        ::InflateRect(&focus, -Scale(1), -Scale(1));
        ::FrameRect(dc, &focus, ThemeManager::Brush(THEME_COLOR_FOCUS));
    }

    ::InflateRect(&rect, -Scale(5), 0);
    const bool large = rect.bottom - rect.top > m_row + Scale(3);
    const UINT command = id >= ID_VIEW_SOURCE ? static_cast<UINT>(id) : 0;
    const HBITMAP image = !disabled && command ? ThemeManager::NativeMenuBitmap(command) : nullptr;
    BITMAP bitmap = {};
    if (image && ::GetObjectW(image, sizeof(bitmap), &bitmap) && bitmap.bmBitsPixel == 32)
    {
        CDC memory;
        if (memory.CreateCompatibleDC(dc))
        {
            const HGDIOBJ oldImage = ::SelectObject(memory, image);
            const int size = Scale(large ? 22 : 16);
            const int iconX = large ? rect.left + (rect.right - rect.left - size) / 2 : rect.left + Scale(2);
            const int iconY = large ? rect.top + Scale(5) : rect.top + (rect.bottom - rect.top - size) / 2;
            const BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
            ::AlphaBlend(dc, iconX, iconY, size, size, memory, 0, 0, bitmap.bmWidth, bitmap.bmHeight, blend);
            ::SelectObject(memory, oldImage);
            if (large) rect.top = iconY + size + Scale(1);
            else rect.left += size + Scale(7);
        }
    }

    wchar_t caption[512] = {};
    ::GetWindowTextW(button, caption, _countof(caption));
    const HFONT font = reinterpret_cast<HFONT>(::SendMessageW(button, WM_GETFONT, 0, 0));
    const HGDIOBJ oldFont = font ? ::SelectObject(dc, font) : nullptr;
    ::SetBkMode(dc, TRANSPARENT);
    const COLORREF text = disabled ? ThemeManager::DisabledTextColor() :
        background == THEME_COLOR_SELECTION_BACKGROUND ? ThemeManager::SelectionTextColor() : ThemeManager::TextColor();
    ::SetTextColor(dc, text);
    ::DrawTextW(dc, caption, -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_HIDEPREFIX);
    if (oldFont) ::SelectObject(dc, oldFont);
    return CDRF_SKIPDEFAULT;
}

LRESULT Host::OnToolTip(int, LPNMHDR header, BOOL& handled)
{
    auto* info = reinterpret_cast<NMTTDISPINFOW*>(header);
    const HWND button = reinterpret_cast<HWND>(header->idFrom);
    UINT id = 0;
    for (size_t index = 0; index < m_quickAccess.size(); ++index)
        if (button == m_quickButtons[index].control.hwnd) id = m_quickButtons[index].command.id;
    for (const auto& group : m_groups)
        for (const auto& entry : group.buttons)
            if (button == entry.control.hwnd) id = entry.command.id;
    if (!id)
    {
        handled = FALSE;
        return 0;
    }
    m_tooltipText = m_bindings.tooltip(id);
    info->lpszText = const_cast<LPWSTR>(m_tooltipText.GetString());
    return 0;
}
}
