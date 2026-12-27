#include "stdafx.h"
#include "../../RuntimeLocalization.h"
#include "../../ThemeManager.h"
#include "../../UiMetrics.h"
#include "../../toolbars/ToolbarFactory.h"
#include "RibbonHost.h"
#include "RibbonGlyphs.h"
#include "RibbonPopup.h"
#include <algorithm>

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

void DrawChromeGlyph(HDC dc, const RECT& rect, COLORREF color, bool pin, bool pointsUp, int size)
{
    const int x = (rect.left + rect.right) / 2;
    const int y = (rect.top + rect.bottom) / 2;
    CPen pen;
    if (!pen.CreatePen(PS_SOLID, max(1, size / 5), color)) return;
    const HGDIOBJ oldPen = ::SelectObject(dc, pen);
    if (pin)
    {
        const POINT head[] = {{x - size, y - size}, {x + size, y - size},
            {x + size / 2, y}, {x + size, y + size / 2},
            {x - size, y + size / 2}, {x - size / 2, y}, {x - size, y - size}};
        const POINT stem[] = {{x, y + size / 2}, {x, y + size + 1}};
        ::Polyline(dc, head, _countof(head));
        ::Polyline(dc, stem, _countof(stem));
    }
    else
    {
        const int offset = pointsUp ? 1 : -1;
        const POINT chevron[] = {{x - size, y + offset * size / 2},
            {x, y - offset * size / 2}, {x + size, y + offset * size / 2}};
        ::Polyline(dc, chevron, _countof(chevron));
    }
    ::SelectObject(dc, oldPen);
}
}

Host::~Host()
{
    if (m_tooltip.IsWindow()) m_tooltip.DestroyWindow();
    if (IsWindow()) DestroyWindow();
}

bool Host::Initialize(HWND parent, Bindings bindings, bool collapsed, int tab, const CString& quickAccess, bool viewButtons)
{
    m_bindings = std::move(bindings);
    m_collapsed = collapsed;
    m_viewButtonsVisible = viewButtons;
    if (tab >= static_cast<int>(Tab::Home) && tab < static_cast<int>(Tab::Table))
        m_tab = m_lastGeneralTab = static_cast<Tab>(tab);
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
    return control.hwnd && ThemeManager::UseButtonCustomDraw(control.hwnd);
}

bool Host::CreateGroup(GroupControls& controls, const Group& group)
{
    controls.group = &group;
    controls.caption.hwnd = ::CreateWindowExW(0, L"STATIC", nullptr, WS_CHILD | SS_CENTER | SS_NOPREFIX,
        0, 0, 0, 0, m_hWnd, nullptr, _Module.GetModuleInstance(), nullptr);
    if (!controls.caption.hwnd) return false;
    for (const Command& command : group.commands)
    {
        controls.buttons.push_back({command, {}, {}});
        auto& control = controls.buttons.back().control;
        if (!CreateButton(control, command.toggle)) return false;
        control.iconCommand = command.id;
        ::SetWindowLongPtrW(control.hwnd, GWLP_ID, static_cast<LONG_PTR>(command.id));
        RegisterScreenTip(control.hwnd);
        if (group.tab == Tab::Home && command.id == ID_EDIT_PASTE)
        {
            auto& alternatives = controls.buttons.back().alternatives;
            if (!CreateButton(alternatives)) return false;
            RegisterScreenTip(alternatives.hwnd);
        }
    }
    return true;
}

bool Host::CreateControls()
{
    // The WTL tooltip wrapper calculates a width and height from this rectangle.
    RECT tooltipBounds = {};
    if (!m_tooltip.Create(m_hWnd, tooltipBounds, nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX)) return false;
    for (auto* control : {&m_file, &m_all, &m_chooseTab, &m_overflow, &m_customize, &m_collapse, &m_tabMenu, &m_viewMenu})
        if (!CreateButton(*control)) return false;
    for (const auto* control : {&m_file, &m_all, &m_chooseTab, &m_overflow, &m_customize, &m_collapse, &m_tabMenu, &m_viewMenu})
        RegisterScreenTip(control->hwnd);
    for (size_t index = 0; index < _countof(m_tabs); ++index)
    {
        if (!CreateButton(m_tabs[index], true)) return false;
        const HWND tab = m_tabs[index].hwnd;
        ::SetWindowLongPtrW(tab, GWL_STYLE, ::GetWindowLongPtrW(tab, GWL_STYLE) | BS_NOTIFY);
        ::SetWindowLongPtrW(m_tabs[index].hwnd, GWLP_ID, static_cast<LONG_PTR>(FirstTabControl + index));
    }
    ::SetWindowLongPtrW(m_file.hwnd, GWLP_ID, FileMenuControl);
    ::SetWindowLongPtrW(m_all.hwnd, GWLP_ID, AllCommandsControl);
    ::SetWindowLongPtrW(m_collapse.hwnd, GWLP_ID, CollapseControl);
    ::SetWindowLongPtrW(m_overflow.hwnd, GWLP_ID, OverflowControl);
    for (auto& button : m_quickButtons)
    {
        if (!CreateButton(button.control)) return false;
        RegisterScreenTip(button.control.hwnd);
    }
    constexpr UINT viewCommands[] = {ID_VIEW_BODY, ID_VIEW_DESC, ID_VIEW_SOURCE};
    static_assert(_countof(viewCommands) == _countof(m_viewButtons));
    for (size_t index = 0; index < _countof(m_viewButtons); ++index)
    {
        auto& button = m_viewButtons[index];
        button.command = *FindCommand(viewCommands[index]);
        if (!CreateButton(button.control, true)) return false;
        button.control.iconCommand = button.command.id;
        RegisterScreenTip(button.control.hwnd);
    }
    size_t buttonCount = _countof(m_tabs) + _countof(m_quickButtons) + _countof(m_viewButtons) + 8;
    for (const Group& group : Groups)
    {
        buttonCount += group.commands.size();
        m_groups.emplace_back();
        if (!CreateGroup(m_groups.back(), group)) return false;
    }
    m_navigation.reserve(buttonCount);
    m_keyTips.reserve(36);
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
    int index = -1;
    const bool hasGlyph = control.iconCommand &&
        (CommandImages(control.iconCommand, false, index) || FindRibbonOutline(control.iconCommand) ||
         ThemeManager::NativeMenuBitmap(control.iconCommand));
    control.width = max(Scale(32), extent.cx + Scale(hasGlyph ? 34 : 14));
}

void Host::RefreshPresentation()
{
    if (!m_ready) return;
    m_dpi = UiMetrics::DpiForWindow(m_hWnd);
    m_row = Scale(27);
    ThemeManager::ApplyToWindow(m_hWnd);
    ThemeManager::ApplyToWindow(m_tooltip);
    m_tooltip.SetMaxTipWidth(Scale(300));
    RefreshImages();
    SetCaption(m_file, TabLabel(Tab::File));
    m_file.width = max(m_file.width, Scale(68));
    SetCaption(m_all, Localize({L"fbe.ribbon.all_commands", L"All commands"}));
    SetCaption(m_viewMenu, Localize({L"fbe.ribbon.views.quick", L"Document views"}));
    for (auto& view : m_viewButtons)
    {
        SetCaption(view.control, m_bindings.label(view.command.id));
        int imageIndex = -1;
        view.control.iconOnly = !ThemeManager::IsHighContrast() &&
            (UsesRibbonViewGlyph(view.command.id) || CommandImages(view.command.id, false, imageIndex));
        if (view.control.iconOnly) view.control.width = Scale(29);
    }
    SetCaption(m_chooseTab, Localize({L"fbe.ribbon.tabs", L"Tabs"}));
    SetCaption(m_overflow, Localize({L"fbe.ribbon.more", L"More commands"}));
    SetCaption(m_customize, Localize({L"fbe.ribbon.quick_access", L"Quick access"}));
    m_customize.iconOnly = !ThemeManager::IsHighContrast();
    if (m_customize.iconOnly) m_customize.width = Scale(27);
    SetCaption(m_collapse, Localize(m_collapsed ? Text{L"fbe.ribbon.expand", L"Expand"} : Text{L"fbe.ribbon.collapse", L"Collapse"}));
    for (size_t index = 0; index < _countof(m_tabs); ++index)
        SetCaption(m_tabs[index], TabLabel(static_cast<Tab>(index)));
    SetCaption(m_tabMenu, TabLabel(m_tab) + L" …");
    for (auto& group : m_groups)
    {
        SetCaption(group.caption, Localize(group.group->label));
        for (auto& button : group.buttons)
        {
            SetCaption(button.control, m_bindings.label(button.command.id));
            if (button.alternatives.hwnd)
            {
                SetCaption(button.alternatives, Localize({L"fbe.ribbon.paste.options", L"Paste options"}));
                button.alternatives.width = ThemeManager::IsHighContrast() ? button.alternatives.width : Scale(21);
            }
        }
    }
    UpdateQuickButtons();
    HideScreenTip();
    m_tooltip.SetMaxTipWidth(Scale(340));
    const bool highContrast = ThemeManager::IsHighContrast();
    ::SetWindowTheme(m_tooltip, highContrast ? nullptr : L" ", highContrast ? nullptr : L" ");
    m_tooltip.SetTipBkColor(highContrast ? ::GetSysColor(COLOR_INFOBK) : ThemeManager::WindowColor());
    m_tooltip.SetTipTextColor(highContrast ? ::GetSysColor(COLOR_INFOTEXT) : ThemeManager::TextColor());
    Arrange();
    Invalidate();
}

void Host::RefreshImages()
{
    m_imageCommands = ToolbarFactory::ToolbarImageCommands(IDR_MAINFRAME);
    m_scriptImageCommands = ToolbarFactory::ToolbarImageCommands(IDR_SCRIPTS);
    const auto refresh = [this](CImageList& images, UINT resource, int size)
    {
        if (images.m_hImageList) images.Destroy();
        ToolbarFactory::CreateCommandToolbarImages(images, resource, m_dpi, size);
    };
    refresh(m_smallImages, IDR_MAINFRAME, 16);
    refresh(m_largeImages, IDR_MAINFRAME, 32);
    refresh(m_smallScriptImages, IDR_SCRIPTS, 16);
    refresh(m_largeScriptImages, IDR_SCRIPTS, 32);
}

HIMAGELIST Host::CommandImages(UINT command, bool large, int& index) const
{
    const auto find = [command, &index](const std::vector<UINT>& commands, HIMAGELIST images) -> HIMAGELIST
    {
        if (!images) return nullptr;
        const auto position = std::find(commands.cbegin(), commands.cend(), command);
        if (position == commands.cend()) return nullptr;
        index = static_cast<int>(position - commands.cbegin());
        return images;
    };
    if (const auto images = find(m_imageCommands, large ? m_largeImages : m_smallImages)) return images;
    return find(m_scriptImageCommands, large ? m_largeScriptImages : m_smallScriptImages);
}

bool Host::DrawCommandGlyph(HDC dc, UINT command, const RECT& rect, bool large, bool disabled) const
{
    int index = -1;
    if (!UsesRibbonViewGlyph(command))
        if (const auto images = CommandImages(command, large, index))
            return ToolbarFactory::DrawToolbarImage(images, index, dc, rect, disabled);

    // Menu-only images are used at their original compact role.
    const HBITMAP image = large || UsesRibbonViewGlyph(command) ? nullptr : ThemeManager::NativeMenuBitmap(command);
    BITMAP bitmap = {};
    CDC memory;
    if (image && ::GetObjectW(image, sizeof(bitmap), &bitmap) && bitmap.bmBitsPixel == 32 &&
        memory.CreateCompatibleDC(dc))
    {
        const HGDIOBJ oldImage = ::SelectObject(memory, image);
        const BLENDFUNCTION blend = {AC_SRC_OVER, 0, static_cast<BYTE>(disabled ? 115 : 255), AC_SRC_ALPHA};
        const BOOL drawn = ::AlphaBlend(dc, rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top,
            memory, 0, 0, bitmap.bmWidth, bitmap.bmHeight, blend);
        ::SelectObject(memory, oldImage);
        if (drawn) return true;
    }

    const COLORREF color = disabled ? ThemeManager::DisabledTextColor() : ThemeManager::TextColor();
    return DrawRibbonOutline(dc, command, rect, color);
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
        int imageIndex = -1;
        button.control.iconOnly = !ThemeManager::IsHighContrast() &&
            (UsesRibbonViewGlyph(button.command.id) || CommandImages(button.command.id, false, imageIndex));
        if (button.control.iconOnly) button.control.width = Scale(29);
        UpdateButton(button);
    }
}

void Host::UpdateButton(const CommandButton& button)
{
    const CommandState state = m_bindings.state(button.command.id);
    const bool enabled = state.enabled;
    if (enabled != (::IsWindowEnabled(button.control.hwnd) != FALSE))
        ::EnableWindow(button.control.hwnd, enabled);
    if (button.alternatives.hwnd)
    {
        const bool available = enabled || m_bindings.state(ID_EDIT_PASTE_TEXT).enabled;
        if (available != (::IsWindowEnabled(button.alternatives.hwnd) != FALSE))
            ::EnableWindow(button.alternatives.hwnd, available);
    }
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
        m_tab = m_lastGeneralTab;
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
    bool enabledView = false;
    for (const auto& view : m_viewButtons)
    {
        UpdateButton(view);
        enabledView |= ::IsWindowEnabled(view.control.hwnd) != FALSE;
    }
    if (enabledView != (::IsWindowEnabled(m_viewMenu.hwnd) != FALSE)) ::EnableWindow(m_viewMenu.hwnd, enabledView);
    if (m_collapsed && !m_transient) return;
    for (const auto& group : m_groups)
        if (group.group->tab == m_tab)
            for (const auto& button : group.buttons) UpdateButton(button);
}

Tab Host::TabForWindow(HWND window) const
{
    for (size_t index = 0; index < _countof(m_tabs); ++index)
        if (m_tabs[index].hwnd == window) return static_cast<Tab>(index);
    return Tab::Count;
}

bool Host::CompactFormattingIcon(UINT command) const
{
    if (ThemeManager::IsHighContrast()) return false;
    switch (command)
    {
    case ID_EDIT_BOLD:
    case ID_EDIT_ITALIC:
    case ID_EDIT_STRIK:
    case ID_EDIT_SUP:
    case ID_EDIT_SUB:
    case ID_EDIT_CODE:
    {
        int index = -1;
        return CommandImages(command, false, index) != nullptr;
    }
    default:
        return false;
    }
}

int Host::ActionRow() const
{
    return Scale(24);
}

int Host::PreferredHeight() const
{
    return Scale(8) + m_row * 2 + ((!m_collapsed || m_transient) ? 3 * ActionRow() + Scale(21) : 0);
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
    const HWND focus = ::GetFocus();
    const bool hadRibbonFocus = focus && ::IsChild(m_hWnd, focus);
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
    const int fileWidth = min(m_file.width, max(0, right - left));
    Show(m_file, left, top, fileWidth, 2 * m_row - gap);
    x += fileWidth + Scale(5);
    int viewWidth = 0;
    for (const auto& view : m_viewButtons) viewWidth += view.control.width + gap;
    int quickWidth = m_customize.width + gap;
    for (size_t index = 0; index < m_quickAccess.size(); ++index) quickWidth += m_quickButtons[index].control.width + gap;
    const bool directViews = m_viewButtonsVisible && x + m_all.width + gap + quickWidth + viewWidth <= right;
    const int viewReserve = !m_viewButtonsVisible ? 0 : (directViews ? viewWidth : m_viewMenu.width + gap);
    const int quickRight = max(x + min(m_all.width, max(0, right - x)), right - viewReserve);
    place(m_all, x, top, quickRight, true);
    place(m_customize, x, top, quickRight);
    for (size_t index = 0; index < _countof(m_quickButtons); ++index)
    {
        auto& control = m_quickButtons[index].control;
        if (index >= m_quickAccess.size()) Show(control, 0, 0, 0, 0);
        else place(control, x, top, quickRight);
    }
    for (auto& view : m_viewButtons)
    {
        if (directViews) place(view.control, x, top, right);
        else Show(view.control, 0, 0, 0, 0);
    }
    if (m_viewButtonsVisible && !directViews) place(m_viewMenu, x, top, right, true);
    else Show(m_viewMenu, 0, 0, 0, 0);

    x = left + fileWidth + Scale(5);
    const int tabsY = top + m_row;
    const CString collapseLabel = Localize(m_transient ? Text{L"fbe.ribbon.pin", L"Pin ribbon"} :
        m_collapsed ? Text{L"fbe.ribbon.expand", L"Expand"} : Text{L"fbe.ribbon.collapse", L"Collapse"});
    if (m_collapse.text != collapseLabel) SetCaption(m_collapse, collapseLabel);
    const int collapseWidth = min(ThemeManager::IsHighContrast() ? m_collapse.width : Scale(32),
        max(0, (right - left) / 2));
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
    if (m_keyTipLevel != KeyTipLevel::Off) ShowKeyTips(m_keyTipLevel);
    if (hadRibbonFocus && !::IsWindowVisible(focus))
    {
        const HWND activeTab = m_tabs[static_cast<size_t>(m_tab)].hwnd;
        const bool headerFocus = focus == m_chooseTab.hwnd || TabForWindow(focus) != Tab::Count;
        HWND replacement = ::IsWindowVisible(m_all.hwnd) ? m_all.hwnd : m_file.hwnd;
        if (headerFocus && ::IsWindowVisible(activeTab)) replacement = activeTab;
        else if (headerFocus && ::IsWindowVisible(m_chooseTab.hwnd)) replacement = m_chooseTab.hwnd;
        else if (::IsWindowVisible(m_overflow.hwnd)) replacement = m_overflow.hwnd;
        ::SetFocus(replacement);
    }
    Invalidate();
}

int Host::LayoutGroup(GroupControls& group, int x, int y, bool arrange)
{
    const int gap = Scale(4);
    const int row = ActionRow();
    const int start = x;
    size_t index = 0;
    while (index < group.buttons.size())
    {
        auto& first = group.buttons[index];
        if (first.command.large && !group.compact)
        {
            const int mainWidth = max(Scale(66), first.control.width);
            const int width = mainWidth + first.alternatives.width;
            if (arrange)
            {
                first.control.iconOnly = false;
                Show(first.control, x, y, mainWidth, row * 3 - gap);
                if (first.alternatives.hwnd)
                    Show(first.alternatives, x + mainWidth, y, first.alternatives.width, row * 3 - gap);
            }
            x += width + gap;
            ++index;
            continue;
        }

        const size_t columnStart = index;
        int width = 0;
        while (index < group.buttons.size() && index - columnStart < 3 &&
            (!group.buttons[index].command.large || group.compact))
        {
            auto& entry = group.buttons[index];
            const bool iconOnly = group.compact && CompactFormattingIcon(entry.command.id);
            if (arrange) entry.control.iconOnly = iconOnly;
            width = max(width, (iconOnly ? Scale(30) : entry.control.width) + entry.alternatives.width);
            ++index;
        }
        if (arrange)
            for (size_t item = columnStart; item < index; ++item)
            {
                auto& entry = group.buttons[item];
                const int itemY = y + static_cast<int>(item - columnStart) * row;
                const int mainWidth = width - entry.alternatives.width;
                Show(entry.control, x, itemY, mainWidth, row - gap);
                if (entry.alternatives.hwnd)
                    Show(entry.alternatives, x + mainWidth, itemY, entry.alternatives.width, row - gap);
            }
        x += width + gap;
    }
    const int width = max(x - start - gap, group.caption.width);
    if (arrange) Show(group.caption, start, y + 3 * row, width, Scale(17));
    return width;
}

void Host::ArrangeGroups(int right, int y)
{
    const int gap = Scale(5);
    const int between = Scale(10);
    int x = gap;
    const bool expanded = !m_collapsed || m_transient;
    const bool tabMenu = m_tab == Tab::File || m_tab == Tab::Scripts || m_tab == Tab::Help;
    const bool showTabMenu = expanded && tabMenu &&
        x + m_tabMenu.width + between + m_overflow.width <= right;

    Show(m_tabMenu, x, y, showTabMenu ? m_tabMenu.width : 0, ActionRow());
    if (showTabMenu) x += m_tabMenu.width + between;

    int total = x;
    for (auto& group : m_groups)
    {
        group.compact = false;
        group.overflowed = false;
        if (expanded && group.group->tab == m_tab) total += LayoutGroup(group, 0, 0, false) + between;
    }
    // Preserve larger, earlier groups for as long as space permits.
    for (auto group = m_groups.rbegin(); total > right && group != m_groups.rend(); ++group)
    {
        if (group->group->tab != m_tab) continue;
        const int naturalWidth = LayoutGroup(*group, 0, 0, false);
        group->compact = true;
        const int compactWidth = LayoutGroup(*group, 0, 0, false);
        if (compactWidth < naturalWidth) total -= naturalWidth - compactWidth;
        else group->compact = false;
    }

    const bool useOverflow = expanded && (total > right || (tabMenu && !showTabMenu));
    const int available = useOverflow ? max(x, right - m_overflow.width - between) : right;
    for (auto& group : m_groups)
    {
        const bool active = expanded && group.group->tab == m_tab;
        const int width = active ? LayoutGroup(group, 0, 0, false) : 0;
        if (active && x + width <= available)
        {
            LayoutGroup(group, x, y, true);
            x += width + between;
            m_groupSeparators.push_back(x - between / 2);
        }
        else
        {
            group.overflowed = active;
            for (auto& button : group.buttons)
            {
                Show(button.control, 0, 0, 0, 0);
                if (button.alternatives.hwnd) Show(button.alternatives, 0, 0, 0, 0);
            }
            Show(group.caption, 0, 0, 0, 0);
        }
    }

    Show(m_overflow, x, y, useOverflow ? max(0, min(m_overflow.width, right - x)) : 0, ActionRow());
}

void Host::SelectTab(Tab tab)
{
    if (!m_bindings.tabAvailable(tab)) return;
    HideScreenTip();
    m_tab = tab;
    if (tab < Tab::Table) m_lastGeneralTab = tab;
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

void Host::ShowViews(HWND anchor)
{
    CMenu popup;
    if (!popup.CreatePopupMenu()) return;
    for (const auto& view : m_viewButtons) AddMenuCommand(popup.m_hMenu, view.command, view.command.id);
    const RECT rect = Anchor(anchor);
    const UINT selected = ThemeManager::TrackRibbonPopupMenu(popup, TPM_RETURNCMD | TPM_NONOTIFY | TPM_LEFTALIGN | TPM_VERTICAL,
        rect.left, rect.bottom, m_hWnd, DrawRibbonViewMenuGlyph);
    for (const auto& view : m_viewButtons)
        if (view.command.id == selected) { Invoke(view.command); return; }
}

bool Host::ShowTabs(HWND anchor)
{
    CMenu popup;
    if (!popup.CreatePopupMenu()) return false;
    for (size_t index = 0; index < _countof(m_tabs); ++index)
    {
        const auto tab = static_cast<Tab>(index);
        if (!m_bindings.tabAvailable(tab)) continue;
        popup.AppendMenuW(MF_STRING | (tab == m_tab ? MF_CHECKED : MF_UNCHECKED), index + 1, MenuText(TabLabel(tab)));
    }
    const UINT selected = Track(popup, anchor);
    if (selected == 0) return false;
    const auto tab = static_cast<Tab>(selected - 1);
    if (!m_bindings.tabAvailable(tab)) return false;
    SelectTab(tab);
    return true;
}

void Host::AddMenuCommand(CMenuHandle menu, const Command& command, UINT item) const
{
    const CommandState state = m_bindings.state(command.id);
    UINT flags = MF_STRING;
    if (!state.enabled) flags |= MF_GRAYED;
    if (command.toggle && state.checked) flags |= MF_CHECKED;
    CString caption = MenuText(m_bindings.label(command.id));
    if (caption.IsEmpty()) caption = MenuText(m_bindings.detail(command.id));
    const CString shortcut = m_bindings.shortcut(command.id);
    if (!shortcut.IsEmpty()) caption += L"\t" + shortcut;
    menu.AppendMenuW(flags, item, caption);
}

void Host::ShowGroups(HWND anchor)
{
    CMenu popup;
    if (!popup.CreatePopupMenu()) return;
    constexpr UINT tabMenu = 1;
    if ((m_tab == Tab::File || m_tab == Tab::Scripts || m_tab == Tab::Help) && !::IsWindowVisible(m_tabMenu.hwnd))
        popup.AppendMenuW(MF_STRING, tabMenu, MenuText(TabLabel(m_tab) + L" …"));
    for (const auto& group : m_groups)
    {
        if (group.group->tab != m_tab || !group.overflowed) continue;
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
    constexpr UINT reset = 1, showViews = 2, invoke = 10, remove = 20, earlier = 30, later = 40, add = 100;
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
    popup.AppendMenuW(MF_STRING | (m_viewButtonsVisible ? MF_CHECKED : MF_UNCHECKED), showViews,
        Localize({L"fbe.ribbon.views.quick", L"Document views"}));
    const UINT selected = Track(popup, anchor);
    if (selected == showViews)
    {
        m_viewButtonsVisible = !m_viewButtonsVisible;
        Arrange();
        return;
    }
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
    HideScreenTip();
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
    HideScreenTip();
    ::SetFocus(::IsWindowVisible(m_all.hwnd) ? m_all.hwnd : m_file.hwnd);
    if (!ThemeManager::IsHighContrast()) ShowKeyTips(KeyTipLevel::Tabs);
}

void Host::ShowKeyTips(KeyTipLevel level)
{
    m_keyTipLevel = level;
    m_keyTips.clear();
    const int firstCommandRow = Scale(4) + 2 * m_row;
    constexpr wchar_t keys[] = L"123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ0";
    size_t index = 0;
    for (HWND button : m_navigation)
    {
        if (level == KeyTipLevel::Off || !::IsWindowVisible(button) || !::IsWindowEnabled(button)) continue;
        POINT position = {};
        ::MapWindowPoints(button, m_hWnd, &position, 1);
        const bool inCommandGroups = position.y >= firstCommandRow;
        if (inCommandGroups != (level == KeyTipLevel::Commands)) continue;
        while (index < _countof(keys) - 1 && !m_bindings.keyTipAvailable(static_cast<WORD>(keys[index]))) ++index;
        if (index == _countof(keys) - 1) break;
        m_keyTips.push_back({button, keys[index++]});
    }
    ::RedrawWindow(m_hWnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

void Host::HideKeyTips()
{
    if (m_keyTipLevel != KeyTipLevel::Off) ShowKeyTips(KeyTipLevel::Off);
}

bool Host::HandleKeyTip(const MSG& message)
{
    if (m_keyTipLevel == KeyTipLevel::Off) return false;
    if (message.wParam == VK_ESCAPE && m_keyTipLevel == KeyTipLevel::Commands)
    {
        ShowKeyTips(KeyTipLevel::Tabs);
        return true;
    }
    if (::GetKeyState(VK_CONTROL) < 0 || ::GetKeyState(VK_MENU) < 0 || ::GetKeyState(VK_SHIFT) < 0 ||
        ::GetKeyState(VK_LWIN) < 0 || ::GetKeyState(VK_RWIN) < 0) return false;
    const auto item = std::find_if(m_keyTips.cbegin(), m_keyTips.cend(), [&message](const KeyTip& tip)
    {
        return static_cast<WPARAM>(tip.key) == message.wParam;
    });
    if (item == m_keyTips.cend()) return false;
    if (message.lParam & (1L << 30)) return true;
    const HWND target = item->target;
    const auto targetTab = TabForWindow(target);
    HideKeyTips();
    if (!::IsWindowVisible(target) || !::IsWindowEnabled(target)) return true;
    if (target == m_chooseTab.hwnd)
    {
        const bool selected = ShowTabs(target);
        ShowKeyTips(selected && (!m_collapsed || m_transient) ? KeyTipLevel::Commands : KeyTipLevel::Tabs);
        return true;
    }
    ::SendMessageW(target, BM_CLICK, 0, 0);
    if (targetTab != Tab::Count && (!m_collapsed || m_transient))
        ShowKeyTips(KeyTipLevel::Commands);
    return true;
}

void Host::DrawKeyTip(HWND button, HDC dc, const RECT& bounds) const
{
    if (m_keyTipLevel == KeyTipLevel::Off || !::IsWindowEnabled(button)) return;
    const auto tip = std::find_if(m_keyTips.cbegin(), m_keyTips.cend(), [button](const KeyTip& entry)
    {
        return entry.target == button;
    });
    if (tip == m_keyTips.cend()) return;
    RECT badge = {bounds.right - Scale(15), bounds.top + Scale(1), bounds.right - Scale(1), bounds.top + Scale(15)};
    ::FillRect(dc, &badge, ThemeManager::Brush(THEME_COLOR_SELECTION_BACKGROUND));
    ::FrameRect(dc, &badge, ThemeManager::Brush(THEME_COLOR_FOCUS));
    const auto oldText = ::SetTextColor(dc, ThemeManager::SelectionTextColor());
    const int oldMode = ::SetBkMode(dc, TRANSPARENT);
    ::DrawTextW(dc, &tip->key, 1, &badge, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    ::SetBkMode(dc, oldMode);
    ::SetTextColor(dc, oldText);
}

bool Host::PreTranslate(MSG& message)
{
    if (!m_ready) return false;
    if (message.message == WM_LBUTTONDOWN || message.message == WM_RBUTTONDOWN) HideKeyTips();
    if (message.message == WM_LBUTTONDOWN || message.message == WM_RBUTTONDOWN ||
        (message.message == WM_KEYDOWN && message.wParam == VK_ESCAPE)) HideScreenTip();
    if (m_transient && message.message == WM_LBUTTONDOWN && !::IsChild(m_hWnd, message.hwnd))
    {
        m_transient = false;
        m_bindings.layoutChanged();
    }
    if (message.message != WM_KEYDOWN) return false;
    const HWND focus = ::GetFocus();
    if (!::IsChild(m_hWnd, focus))
    {
        HideKeyTips();
        if (m_transient)
        {
            m_transient = false;
            m_bindings.layoutChanged();
        }
        return false;
    }
    if (HandleKeyTip(message)) return true;
    if (message.wParam != VK_F10) HideKeyTips();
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

const Command* Host::CommandForWindow(HWND window) const
{
    for (const auto& view : m_viewButtons)
        if (window == view.control.hwnd) return &view.command;
    for (size_t index = 0; index < m_quickAccess.size(); ++index)
        if (window == m_quickButtons[index].control.hwnd) return &m_quickButtons[index].command;
    for (const auto& group : m_groups)
        for (const auto& entry : group.buttons)
            if (window == entry.control.hwnd) return &entry.command;
    return nullptr;
}

const Host::CommandButton* Host::SplitButtonForWindow(HWND window) const
{
    for (const auto& group : m_groups)
        for (const auto& entry : group.buttons)
            if (entry.alternatives.hwnd && (window == entry.control.hwnd || window == entry.alternatives.hwnd))
                return &entry;
    return nullptr;
}

bool Host::IsPasteOptions(HWND window) const
{
    const auto* entry = SplitButtonForWindow(window);
    return entry && window == entry->alternatives.hwnd;
}

void Host::ShowPasteOptions(HWND anchor)
{
    CMenu popup;
    if (!popup.CreatePopupMenu()) return;
    for (const UINT id : {ID_EDIT_PASTE, ID_EDIT_PASTE_TEXT})
        if (const auto* command = FindCommand(id)) AddMenuCommand(popup.m_hMenu, *command, id);
    if (const auto* selected = FindCommand(Track(popup, anchor))) Invoke(*selected);
}

void Host::ToggleCollapse()
{
    HideScreenTip();
    m_collapsed = !m_collapsed;
    m_transient = false;
    SetCaption(m_collapse, Localize(m_collapsed ? Text{L"fbe.ribbon.expand", L"Expand"} : Text{L"fbe.ribbon.collapse", L"Collapse"}));
    m_bindings.layoutChanged();
    Arrange();
    RefreshState();
}

void Host::ShowCommandContextMenu(HWND window, POINT location)
{
    HideScreenTip();
    CMenu popup;
    if (!popup.CreatePopupMenu()) return;
    const auto* command = CommandForWindow(window);
    const UINT id = command ? command->id : 0;
    const auto item = std::find(m_quickAccess.begin(), m_quickAccess.end(), id);
    constexpr UINT add = 1, remove = 2, customize = 3, collapse = 4;
    if (id && item != m_quickAccess.end())
        popup.AppendMenuW(MF_STRING, remove, Localize({L"fbe.ribbon.context.remove", L"Remove from Quick Access"}));
    else if (id && FindCommand(id) && m_quickAccess.size() < MaxQuickAccess)
        popup.AppendMenuW(MF_STRING, add, Localize({L"fbe.ribbon.context.add", L"Add to Quick Access"}));
    if (popup.GetMenuItemCount() > 0) popup.AppendMenuW(MF_SEPARATOR);
    popup.AppendMenuW(MF_STRING, customize, Localize({L"fbe.ribbon.quick_access", L"Quick access"}));
    popup.AppendMenuW(MF_STRING, collapse, Localize(m_collapsed ?
        Text{L"fbe.ribbon.pin", L"Pin ribbon"} : Text{L"fbe.ribbon.collapse", L"Collapse"}));
    if (location.x == -1 && location.y == -1)
    {
        const RECT bounds = Anchor(window);
        location = {bounds.left, bounds.bottom};
    }
    const UINT selected = ThemeManager::TrackPopupMenu(popup, TPM_RETURNCMD | TPM_NONOTIFY | TPM_LEFTALIGN,
        location.x, location.y, m_hWnd);
    switch (selected)
    {
    case add: m_quickAccess.push_back(id); break;
    case remove: m_quickAccess.erase(item); break;
    case customize: ShowQuickAccess(window); return;
    case collapse: ToggleCollapse(); return;
    default: return;
    }
    UpdateQuickButtons();
    Arrange();
}

LRESULT Host::OnContextMenu(UINT, WPARAM wParam, LPARAM lParam, BOOL& handled)
{
    HWND window = reinterpret_cast<HWND>(wParam);
    if (!m_ready || (window != m_hWnd && !::IsChild(m_hWnd, window)))
    {
        handled = FALSE;
        return 0;
    }
    if (window == m_hWnd && static_cast<SHORT>(LOWORD(lParam)) == -1 && ::IsChild(m_hWnd, ::GetFocus()))
        window = ::GetFocus();
    ShowCommandContextMenu(window, {static_cast<SHORT>(LOWORD(lParam)), static_cast<SHORT>(HIWORD(lParam))});
    return 0;
}

LRESULT Host::OnCommand(UINT, WPARAM wParam, LPARAM lParam, BOOL& handled)
{
    if (!m_ready || !lParam)
    {
        handled = FALSE;
        return 0;
    }
    const HWND button = reinterpret_cast<HWND>(lParam);
    const Tab tab = TabForWindow(button);
    if (HIWORD(wParam) == BN_DOUBLECLICKED && tab != Tab::Count && tab == m_tab)
    {
        ToggleCollapse();
        return 0;
    }
    if (HIWORD(wParam) != BN_CLICKED)
    {
        handled = FALSE;
        return 0;
    }

    HideScreenTip();
    if (button == m_file.hwnd) m_bindings.showMenu(Tab::File, Anchor(button));
    else if (button == m_all.hwnd) m_bindings.showMenu(Tab::Count, Anchor(button));
    else if (button == m_tabMenu.hwnd) m_bindings.showMenu(m_tab, Anchor(button));
    else if (button == m_chooseTab.hwnd) ShowTabs(button);
    else if (button == m_overflow.hwnd) ShowGroups(button);
    else if (button == m_customize.hwnd) ShowQuickAccess(button);
    else if (button == m_viewMenu.hwnd) ShowViews(button);
    else if (button == m_collapse.hwnd) ToggleCollapse();
    else if (tab != Tab::Count) SelectTab(tab);
    else if (const auto* command = CommandForWindow(button)) Invoke(*command);
    else if (IsPasteOptions(button)) ShowPasteOptions(button);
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
    const int id = ::GetDlgCtrlID(button);
    const Tab buttonTab = TabForWindow(button);
    const bool tab = buttonTab != Tab::Count;
    const bool contextual = tab && buttonTab >= Tab::Table;
    const auto iconControl = [button](const CommandButton& entry)
    {
        return entry.control.hwnd == button && entry.control.iconOnly;
    };
    const bool iconOnly = std::any_of(std::begin(m_quickButtons), std::end(m_quickButtons), iconControl) ||
        std::any_of(std::begin(m_viewButtons), std::end(m_viewButtons), iconControl) ||
        std::any_of(m_groups.cbegin(), m_groups.cend(), [&iconControl](const GroupControls& group)
        {
            return std::any_of(group.buttons.cbegin(), group.buttons.cend(), iconControl);
        });
    const bool quickMenu = button == m_customize.hwnd && m_customize.iconOnly;
    const auto* split = SplitButtonForWindow(button);
    const bool pasteOptions = split && button == split->alternatives.hwnd;
    const bool collapse = button == m_collapse.hwnd;
    const bool file = button == m_file.hwnd;
    const HDC dc = draw->hdc;
    RECT rect = draw->rc;
    POINT buttonPosition = {};
    ::MapWindowPoints(button, m_hWnd, &buttonPosition, 1);
    ThemeColorRole background = buttonPosition.y < Scale(4) + 2 * m_row ? THEME_COLOR_CONTROL : THEME_COLOR_WINDOW;
    if (pressed || (checked && !tab)) background = THEME_COLOR_PRESSED;
    else if (hovered) background = THEME_COLOR_HOVER;
    else if (checked && tab) background = THEME_COLOR_WINDOW;
    else if (split) background = THEME_COLOR_CONTROL;
    if (file) background = pressed ? THEME_COLOR_PRESSED : hovered ? THEME_COLOR_HOVER : THEME_COLOR_SELECTION_BACKGROUND;
    ::FillRect(dc, &rect, ThemeManager::Brush(background));
    const HBRUSH accent = ThemeManager::Brush(THEME_COLOR_ACCENT);
    if (contextual)
    {
        const RECT marker = {rect.left + Scale(4), rect.top, rect.right - Scale(4), rect.top + Scale(1)};
        ::FillRect(dc, &marker, accent);
    }
    if (tab && checked)
    {
        const RECT marker = {rect.left + Scale(3), rect.bottom - Scale(2), rect.right - Scale(3), rect.bottom};
        ::FillRect(dc, &marker, accent);
    }
    else if (split)
    {
        RECT border = rect;
        if (pasteOptions) border.left -= 1;
        ::FrameRect(dc, &border, ThemeManager::Brush(THEME_COLOR_SEPARATOR));
    }
    else if (button == m_overflow.hwnd || button == m_tabMenu.hwnd || button == m_viewMenu.hwnd)
    {
        ::FrameRect(dc, &rect, ThemeManager::Brush(THEME_COLOR_SEPARATOR));
    }
    if (focused)
    {
        RECT focus = rect;
        ::InflateRect(&focus, -Scale(1), -Scale(1));
        ::FrameRect(dc, &focus, ThemeManager::Brush(THEME_COLOR_FOCUS));
    }

    if (collapse || pasteOptions || quickMenu)
    {
        const COLORREF color = disabled ? ThemeManager::DisabledTextColor() : ThemeManager::TextColor();
        DrawChromeGlyph(dc, rect, color, collapse && m_transient, collapse && !m_collapsed, Scale(5));
        DrawKeyTip(button, dc, draw->rc);
        return CDRF_SKIPDEFAULT;
    }

    const bool large = rect.bottom - rect.top > m_row + Scale(3);
    const bool headerMenu = file || button == m_all.hwnd || button == m_collapse.hwnd || button == m_overflow.hwnd;
    UINT command = !headerMenu && !tab && id > 0 ? static_cast<UINT>(id) : 0;
    for (const auto& view : m_viewButtons)
        if (button == view.control.hwnd) { command = view.command.id; break; }
    ::InflateRect(&rect, -Scale(6), 0);
    const int iconSize = Scale(file ? 18 : (large ? 32 : 16));
    const int iconX = large || iconOnly ? rect.left + (rect.right - rect.left - iconSize) / 2 : rect.left;
    const int iconY = large ? rect.top + Scale(7) : rect.top + (rect.bottom - rect.top - iconSize) / 2;
    const RECT glyph = {iconX, iconY, iconX + iconSize, iconY + iconSize};
    const COLORREF captionColor = disabled ? ThemeManager::DisabledTextColor() :
        (background == THEME_COLOR_SELECTION_BACKGROUND ? ThemeManager::SelectionTextColor() : ThemeManager::TextColor());
    bool drawn = false;
    if (file)
    {
        const HGDIOBJ pen = ::SelectObject(dc, ::GetStockObject(DC_PEN));
        const HGDIOBJ brush = ::SelectObject(dc, ::GetStockObject(NULL_BRUSH));
        const COLORREF oldColor = ::SetDCPenColor(dc, captionColor);
        const int center = (glyph.left + glyph.right) / 2;
        ::Rectangle(dc, glyph.left + Scale(3), glyph.top + Scale(1), glyph.right - Scale(3), glyph.bottom);
        ::MoveToEx(dc, center - Scale(3), glyph.top + Scale(8), nullptr);
        ::LineTo(dc, center + Scale(4), glyph.top + Scale(8));
        ::MoveToEx(dc, center - Scale(3), glyph.top + Scale(12), nullptr);
        ::LineTo(dc, center + Scale(4), glyph.top + Scale(12));
        ::SetDCPenColor(dc, oldColor);
        ::SelectObject(dc, brush);
        ::SelectObject(dc, pen);
        drawn = true;
    }
    else if (command) drawn = DrawCommandGlyph(dc, command, glyph, large, disabled);
    if (iconOnly && drawn)
    {
        DrawKeyTip(button, dc, draw->rc);
        return CDRF_SKIPDEFAULT;
    }
    if (drawn && large) rect.top = glyph.bottom + Scale(2);
    else if (drawn) rect.left = glyph.right + Scale(4);

    wchar_t caption[512] = {};
    ::GetWindowTextW(button, caption, _countof(caption));
    const HFONT font = reinterpret_cast<HFONT>(::SendMessageW(button, WM_GETFONT, 0, 0));
    const HGDIOBJ oldFont = font ? ::SelectObject(dc, font) : nullptr;
    ::SetBkMode(dc, TRANSPARENT);
    ::SetTextColor(dc, captionColor);
    const UINT alignment = large || tab || !command ? DT_CENTER : DT_LEFT;
    ::DrawTextW(dc, caption, -1, &rect,
        alignment | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_HIDEPREFIX);
    DrawKeyTip(button, dc, draw->rc);
    if (oldFont) ::SelectObject(dc, oldFont);
    return CDRF_SKIPDEFAULT;
}

void Host::RegisterScreenTip(HWND window)
{
    CToolInfo tool(TTF_SUBCLASS, window, 0, nullptr, LPSTR_TEXTCALLBACKW);
    ATLVERIFY(m_tooltip.AddTool(&tool));
}

void Host::HideScreenTip()
{
    if (m_tooltip.IsWindow()) m_tooltip.Pop();
}

LRESULT Host::OnToolTip(int, LPNMHDR header, BOOL& handled)
{
    auto* info = reinterpret_cast<NMTTDISPINFOW*>(header);
    const HWND button = reinterpret_cast<HWND>(header->idFrom);
    if (header->hwndFrom != m_tooltip.m_hWnd)
    {
        handled = FALSE;
        return 0;
    }
    const auto* command = CommandForWindow(button);
    CString title;
    m_tooltipText.Empty();
    if (command)
    {
        title = m_bindings.label(command->id);
        m_tooltipText = m_bindings.shortcut(command->id);
        const CString detail = m_bindings.detail(command->id);
        if (!detail.IsEmpty() && detail != title)
        {
            if (!m_tooltipText.IsEmpty()) m_tooltipText += L"\r\n";
            m_tooltipText += detail;
        }
    }
    else
    {
        const auto tip = [this, &title](const Control& control, Text description)
        {
            title = control.text;
            m_tooltipText = Localize(description);
        };
        if (button == m_file.hwnd) tip(m_file, {L"fbe.ribbon.tip.file", L"Open file operations and editor settings."});
        else if (button == m_all.hwnd) tip(m_all, {L"fbe.ribbon.tip.all", L"Browse the full set of editor commands."});
        else if (button == m_customize.hwnd) tip(m_customize, {L"fbe.ribbon.tip.customize", L"Add, remove or reorder Quick Access commands."});
        else if (button == m_viewMenu.hwnd) tip(m_viewMenu, {L"fbe.ribbon.tip.views", L"Choose between the visual text editor, description and source."});
        else if (button == m_chooseTab.hwnd) tip(m_chooseTab, {L"fbe.ribbon.tip.tabs", L"Show the available ribbon tabs."});
        else if (button == m_overflow.hwnd) tip(m_overflow, {L"fbe.ribbon.tip.overflow", L"Open the command groups that do not fit in the current window."});
        else if (button == m_collapse.hwnd) tip(m_collapse, m_collapsed ?
            Text{L"fbe.ribbon.tip.expand", L"Keep the command groups visible above the document."} :
            Text{L"fbe.ribbon.tip.collapse", L"Hide the command groups and keep the tabs available."});
        else if (IsPasteOptions(button))
        {
            title = Localize({L"fbe.ribbon.paste.options", L"Paste options"});
            m_tooltipText = Localize({L"fbe.ribbon.tip.paste_options", L"Choose standard paste or paste as plain text."});
        }
        else
        {
            wchar_t caption[128] = {};
            ::GetWindowTextW(button, caption, _countof(caption));
            title = caption;
        }
    }
    if (m_tooltipText.IsEmpty())
    {
        m_tooltipText = title;
        title.Empty();
    }
    m_tooltip.SetTitle(UINT_PTR{0}, title);
    info->lpszText = const_cast<LPWSTR>(m_tooltipText.GetString());
    return 0;
}
}
