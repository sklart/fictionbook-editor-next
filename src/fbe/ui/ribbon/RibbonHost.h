#pragma once

#include <functional>
#include "RibbonCatalog.h"

namespace FbeRibbon
{
struct CommandState
{
    bool enabled = true;
    bool checked = false;
};

struct Bindings
{
    std::function<CString(UINT)> label;
    std::function<CString(UINT)> shortcut;
    std::function<CString(UINT)> detail;
    std::function<bool(WORD)> keyTipAvailable;
    std::function<CommandState(UINT)> state;
    std::function<void(UINT)> execute;
    std::function<void(Tab, const RECT&)> showMenu;
    std::function<bool(Tab)> tabAvailable;
    std::function<void()> layoutChanged;
    std::function<void()> focusEditor;
};

class Host : public CWindowImpl<Host>
{
public:
    DECLARE_WND_CLASS_EX(L"FBE.Ribbon", CS_DBLCLKS, COLOR_BTNFACE)
    static constexpr int FirstTabControl = 100;
    static constexpr int CollapseControl = 120;
    static constexpr int OverflowControl = 121;
    static constexpr int AllCommandsControl = 122;
    static constexpr int FileMenuControl = 123;

    ~Host();
    bool Initialize(HWND parent, Bindings bindings, bool collapsed, int tab, const CString& quickAccess, bool viewButtons);
    void RefreshPresentation();
    void RefreshState();
    int PreferredHeight() const;
    bool PreTranslate(MSG& message);
    bool Collapsed() const { return m_collapsed; }
    Tab SelectedTab() const { return m_tab; }
    bool ViewButtonsVisible() const { return m_viewButtonsVisible; }
    CString QuickAccessSettings() const;
    void FocusMenu();
    void HideScreenTip();
    void HideKeyTips();

    BEGIN_MSG_MAP(Host)
        MESSAGE_HANDLER(WM_SIZE, OnSize)
        MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBackground)
        MESSAGE_HANDLER(WM_CTLCOLORSTATIC, OnStaticColor)
        MESSAGE_HANDLER(WM_COMMAND, OnCommand)
        MESSAGE_HANDLER(WM_CONTEXTMENU, OnContextMenu)
        NOTIFY_CODE_HANDLER(TTN_GETDISPINFOW, OnToolTip)
        NOTIFY_CODE_HANDLER(NM_CUSTOMDRAW, OnButtonDraw)
    END_MSG_MAP()

private:
    enum class KeyTipLevel { Off, Tabs, Commands };
    struct KeyTip { HWND target; wchar_t key; };

    struct Control
    {
        HWND hwnd = nullptr;
        CString text;
        int width = 0;
        UINT iconCommand = 0;
        bool iconOnly = false;
    };
    struct CommandButton
    {
        Command command;
        Control control;
        Control alternatives;
    };
    struct GroupControls
    {
        const Group* group = nullptr;
        Control caption;
        std::vector<CommandButton> buttons;
        bool compact = false;
        bool overflowed = false;
    };

    bool CreateControls();
    bool CreateButton(Control& control, bool toggle = false);
    bool CreateGroup(GroupControls& controls, const Group& group);
    void SetCaption(Control& control, const CString& text);
    void Show(Control& control, int x, int y, int width, int height);
    void Arrange();
    void ArrangeGroups(int width, int y);
    int LayoutGroup(GroupControls& group, int x, int y, bool arrange);
    int ActionRow() const;
    Tab TabForWindow(HWND window) const;
    bool CompactFormattingIcon(UINT command) const;
    void RefreshImages();
    HIMAGELIST CommandImages(UINT command, bool large, int& index) const;
    bool DrawCommandGlyph(HDC dc, UINT command, const RECT& rect, bool large, bool disabled) const;
    void UpdateButton(const CommandButton& button);
    void SelectTab(Tab tab);
    bool ShowTabs(HWND anchor);
    void ShowViews(HWND anchor);
    void ShowGroups(HWND anchor);
    void ShowQuickAccess(HWND anchor);
    void ShowPasteOptions(HWND anchor);
    void ToggleCollapse();
    const Command* CommandForWindow(HWND window) const;
    const CommandButton* SplitButtonForWindow(HWND window) const;
    bool IsPasteOptions(HWND window) const;
    void RegisterScreenTip(HWND window);
    void ShowKeyTips(KeyTipLevel level);
    bool HandleKeyTip(const MSG& message);
    void DrawKeyTip(HWND button, HDC dc, const RECT& bounds) const;
    void ShowCommandContextMenu(HWND window, POINT location);
    void AddMenuCommand(CMenuHandle menu, const Command& command, UINT item) const;
    UINT Track(HMENU menu, HWND anchor) const;
    void LoadQuickAccess(const CString& setting);
    void UpdateQuickButtons();
    void Invoke(const Command& command);
    int Scale(int value) const;

    LRESULT OnSize(UINT, WPARAM, LPARAM, BOOL&);
    LRESULT OnEraseBackground(UINT, WPARAM, LPARAM, BOOL&);
    LRESULT OnStaticColor(UINT, WPARAM, LPARAM, BOOL&);
    LRESULT OnCommand(UINT, WPARAM, LPARAM, BOOL&);
    LRESULT OnContextMenu(UINT, WPARAM, LPARAM, BOOL&);
    LRESULT OnToolTip(int, LPNMHDR, BOOL&);
    LRESULT OnButtonDraw(int, LPNMHDR, BOOL&);

    Bindings m_bindings;
    std::vector<GroupControls> m_groups;
    std::vector<UINT> m_quickAccess;
    std::vector<HWND> m_navigation;
    std::vector<KeyTip> m_keyTips;
    KeyTipLevel m_keyTipLevel = KeyTipLevel::Off;
    std::vector<int> m_groupSeparators;
    CommandButton m_quickButtons[MaxQuickAccess] = {};
    CommandButton m_viewButtons[3] = {};
    Control m_tabs[static_cast<size_t>(Tab::Count)] = {};
    Control m_file, m_all, m_chooseTab, m_overflow, m_customize, m_collapse, m_tabMenu, m_viewMenu;
    CToolTipCtrl m_tooltip;
    CImageList m_smallImages, m_largeImages, m_smallScriptImages, m_largeScriptImages;
    std::vector<UINT> m_imageCommands;
    std::vector<UINT> m_scriptImageCommands;
    CString m_tooltipText;
    Tab m_tab = Tab::Home;
    Tab m_lastGeneralTab = Tab::Home;
    UINT m_dpi = 96;
    int m_row = 28;
    bool m_collapsed = false;
    bool m_viewButtonsVisible = true;
    bool m_transient = false;
    bool m_ready = false;
};
}
