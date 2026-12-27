__declspec(noinline) LRESULT CMainFrame::RunRibbonRuntime(CAtlFile& output)
{
    const bool expectRibbon = RuntimeTests::IsScenario(L"ribbon-on");
    CStringA report;
    bool passed = true;
    const auto check = [&](bool ok, const char* phase) {
        report.AppendFormat("%s=%s\n", phase, ok ? "PASS" : "FAIL");
        passed &= ok;
    };
    const auto snapshot = [&](const wchar_t* name) {
        RECT bounds = {};
        GetWindowRect(&bounds);
        CImage image;
        if (bounds.right <= bounds.left || bounds.bottom <= bounds.top ||
            !image.Create(bounds.right - bounds.left, bounds.bottom - bounds.top, 24)) return false;
        const HDC dc = image.GetDC();
        if (!dc) return false;
        const bool captured = ::PrintWindow(m_hWnd, dc, 0) != FALSE;
        image.ReleaseDC();
        return captured && SUCCEEDED(image.Save(CString(AU::_ARGS.source_memory_benchmark_path) + name, Gdiplus::ImageFormatPNG));
    };

    SetWindowPos(nullptr, 0, 0, 1180, 760, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    UpdateLayout();
    OnIdle();
    check(m_doc && m_document_session.HasDocument() && !DocChanged(), "open-real-fb2");
    check(static_cast<bool>(m_ribbon) == expectRibbon, "startup-mode");
    const auto visible = [](HWND window) { return (::GetWindowLongPtrW(window, GWL_STYLE) & WS_VISIBLE) != 0; };
    check(visible(m_MenuBar) != expectRibbon && visible(m_CmdToolbar) != expectRibbon, "classic-band-visibility");
    report.AppendFormat("dpi=%u\n", UiMetrics::DpiForWindow(m_hWnd));

    if (!expectRibbon) check(snapshot(L".classic.png"), "capture");
    else if (m_ribbon && m_doc && m_document_session.HasDocument())
    {
        const auto button = [&](int id) -> HWND {
            for (HWND child = ::GetWindow(*m_ribbon, GW_CHILD); child; child = ::GetWindow(child, GW_HWNDNEXT))
                if (::GetDlgCtrlID(child) == id && visible(child)) return child;
            return nullptr;
        };
        const auto click = [&](int id) {
            HWND control = button(id);
            if (!control || !::IsWindowEnabled(control)) return false;
            ::SendMessageW(control, BM_CLICK, 0, 0);
            OnIdle();
            return true;
        };
        const auto accessibleButton = [&](int id, bool enabled) {
            const HWND control = button(id);
            if (!control) return false;
            HMODULE library = ::LoadLibraryW(L"oleacc.dll");
            if (!library) return false;
            using QueryAccessible = HRESULT (WINAPI*)(HWND, DWORD, REFIID, void**);
            const auto query = reinterpret_cast<QueryAccessible>(::GetProcAddress(library, "AccessibleObjectFromWindow"));
            IAccessible* accessible = nullptr;
            bool matched = false;
            if (query && SUCCEEDED(query(control, static_cast<DWORD>(OBJID_CLIENT),
                __uuidof(IAccessible), reinterpret_cast<void**>(&accessible))) && accessible)
            {
                CComVariant self(static_cast<long>(CHILDID_SELF));
                CComVariant state, role;
                CComBSTR name;
                matched = SUCCEEDED(accessible->get_accName(self, &name)) && name.Length() > 0 &&
                    SUCCEEDED(accessible->get_accRole(self, &role)) && role.vt == VT_I4 && role.lVal == ROLE_SYSTEM_PUSHBUTTON &&
                    SUCCEEDED(accessible->get_accState(self, &state)) && state.vt == VT_I4 &&
                    enabled == ((state.lVal & STATE_SYSTEM_UNAVAILABLE) == 0);
                accessible->Release();
            }
            ::FreeLibrary(library);
            return matched;
        };
        check(accessibleButton(ID_FILE_OPEN, true) && accessibleButton(ID_EDIT_UNDO, false), "msaa-quick-access-name-role-state");

        struct MenuProbe
        {
            HMENU root;
            bool matched = false;
            static LRESULT CALLBACK OnMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR data)
            {
                auto& probe = *reinterpret_cast<MenuProbe*>(data);
                if (message == WM_INITMENUPOPUP)
                {
                    const HMENU popup = reinterpret_cast<HMENU>(wParam);
                    probe.matched = ::GetSubMenu(popup, 0) == ::GetSubMenu(probe.root, 0) &&
                        ::GetSubMenu(popup, 6) == ::GetSubMenu(probe.root, 6);
                    ::PostMessageW(window, WM_CANCELMODE, 0, 0);
                }
                return ::DefSubclassProc(window, message, wParam, lParam);
            }
        };
        MenuProbe menuProbe{m_MenuBar.GetMenu()};
        if (::SetWindowSubclass(m_MenuBar, MenuProbe::OnMessage, 1, reinterpret_cast<DWORD_PTR>(&menuProbe)))
        {
            const HMENU scripts = ::GetSubMenu(menuProbe.root, 6);
            const HMENU file = ::GetSubMenu(menuProbe.root, 0);
            const bool opened = click(FbeRibbon::Host::AllCommandsControl);
            ::RemoveWindowSubclass(m_MenuBar, MenuProbe::OnMessage, 1);
            check(opened && menuProbe.matched && ::IsMenu(scripts) && ::IsMenu(file), "all-commands-shared-menus");
        }
        else check(false, "all-commands-shared-menus");

        const int viewTab = FbeRibbon::Host::FirstTabControl + static_cast<int>(FbeRibbon::Tab::View);
        const int homeTab = FbeRibbon::Host::FirstTabControl + static_cast<int>(FbeRibbon::Tab::Home);
        check(!IsBandVisible(ATL_IDW_BAND_FIRST + 3) && !IsBandVisible(ATL_IDW_BAND_FIRST + 4), "irrelevant-context-bands-hidden");
        check(snapshot(L".body.png"), "capture-body");
        auto selectBody = [&](LPCWSTR id, bool selectLink) {
            const auto document = m_doc->m_body.Document();
            const MSHTML::IHTMLDocument3Ptr html(document);
            MSHTML::IHTMLElementPtr target(html->getElementById(id));
            if (selectLink && target)
                target = MSHTML::IHTMLElementPtr(MSHTML::IHTMLDOMNodePtr(target)->firstChild);
            if (!target) return false;
            m_view.SetFocus();
            MSHTML::IHTMLTxtRangePtr range(MSHTML::IHTMLBodyElementPtr(document->body)->createTextRange());
            if (!range) return false;
            range->moveToElementText(target);
            if (FAILED(range->select())) return false;
            InvalidateUi(UiDirtyAll);
            OnIdle();
            return true;
        };
        check(selectBody(L"ribbon-cell", false) && RibbonTabAvailable(FbeRibbon::Tab::Table) &&
            IsBandVisible(ATL_IDW_BAND_FIRST + 4), "table-context");
        check(snapshot(L".table.png"), "capture-table");
        check(selectBody(L"ribbon-link", true) && RibbonTabAvailable(FbeRibbon::Tab::Links) &&
            IsBandVisible(ATL_IDW_BAND_FIRST + 3), "link-context");
        check(snapshot(L".link.png"), "capture-link");
        check(selectBody(L"ribbon-text", false), "select-body-text");
        check(snapshot(L".body-selection.png"), "capture-body-selection");
        check(click(viewTab) && click(ID_VIEW_DESC) && m_editor_view_state.Current() == DESC, "description-button");
        check(snapshot(L".description.png"), "capture-description");
        check(click(ID_VIEW_SOURCE) && IsSourceActive(), "source-button");
        check(snapshot(L".source.png"), "capture-source");
        if (IsSourceActive())
        {
            const auto original = FbeScripts::SourceBytes(m_source);
            m_source.SendMessage(SCI_SETSEL, 15, 25);
            check(click(homeTab), "home-tab");
            check(m_source.SendMessage(SCI_GETANCHOR) == 15 && m_source.SendMessage(SCI_GETCURRENTPOS) == 25 &&
                original == FbeScripts::SourceBytes(m_source) && !DocChanged(), "source-selection-and-content");
            check(!button(ID_EDIT_BOLD) || !::IsWindowEnabled(button(ID_EDIT_BOLD)), "source-format-disabled");
            m_source.SendMessage(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>("ribbon"));
            InvalidateUi(UiDirtyAll);
            OnIdle();
            check(DocChanged() && click(ID_EDIT_UNDO) && FbeScripts::SourceBytes(m_source) == original,
                "source-undo-button");
        }
        check(click(viewTab) && click(ID_VIEW_BODY) && m_editor_view_state.Current() == BODY, "body-button");
        check(!DocChanged(), "returns-clean");

        const auto collapse = FbeRibbon::Host::CollapseControl;
        const int expanded = m_ribbon->PreferredHeight();
        const auto ribbonKey = [&](WPARAM key, LPARAM flags = 0) {
            MSG message = {};
            message.hwnd = ::GetFocus();
            message.message = WM_KEYDOWN;
            message.wParam = key;
            message.lParam = flags;
            return PreTranslateMessage(&message) != FALSE;
        };
        const auto editorHasFocus = [&]() {
            const HWND focused = ::GetFocus();
            return focused == static_cast<HWND>(m_view) || ::IsChild(m_view, focused);
        };
        const HWND allCommands = button(FbeRibbon::Host::AllCommandsControl);
        MSG f10 = {};
        f10.hwnd = ::GetFocus();
        f10.message = WM_SYSKEYDOWN;
        f10.wParam = VK_F10;
        check(PreTranslateMessage(&f10) && ::GetFocus() == allCommands, "f10-focuses-all-commands");
        check(::GetFocus() == allCommands && ribbonKey(VK_RIGHT) &&
            ::IsChild(*m_ribbon, ::GetFocus()) && ::GetFocus() != allCommands &&
            ribbonKey(VK_LEFT) && ::GetFocus() == allCommands, "arrow-focus");
        ::SetFocus(button(collapse));
        check(ribbonKey(VK_RETURN) && m_ribbon->Collapsed() && ribbonKey(VK_RETURN, 1L << 30) &&
            m_ribbon->Collapsed() && ribbonKey(VK_RETURN) && !m_ribbon->Collapsed(), "enter-activates-once");
        m_ribbon->FocusMenu();
        int tabStops = 0;
        while (tabStops < 64 && ::IsChild(*m_ribbon, ::GetFocus()) && ribbonKey(VK_TAB))
            ++tabStops;
        check(tabStops > 1 && tabStops < 64 && editorHasFocus(), "tab-returns-to-editor");
        BYTE keyState[256] = {};
        const bool hasKeyState = ::GetKeyboardState(keyState) != FALSE;
        if (hasKeyState)
        {
            BYTE shiftState[256] = {};
            memcpy(shiftState, keyState, sizeof(shiftState));
            shiftState[VK_SHIFT] |= 0x80;
            m_ribbon->FocusMenu();
            const bool backwards = ::SetKeyboardState(shiftState) && ribbonKey(VK_TAB) && editorHasFocus();
            ::SetKeyboardState(keyState);
            check(backwards, "shift-tab-returns-to-editor");
        }
        else check(false, "shift-tab-returns-to-editor");
        check(click(collapse) && m_ribbon->Collapsed() && m_ribbon->PreferredHeight() < expanded, "collapse-frees-space");
        check(snapshot(L".collapsed.png"), "capture-collapsed");
        check(click(viewTab) && m_ribbon->Collapsed() && m_ribbon->PreferredHeight() == expanded, "temporary-expand");
        MSG escape = {};
        escape.message = WM_KEYDOWN;
        escape.wParam = VK_ESCAPE;
        m_ribbon->FocusMenu();
        check(m_ribbon->PreTranslate(escape) && m_ribbon->PreferredHeight() < expanded, "escape-closes-temporary");
        check(click(collapse) && !m_ribbon->Collapsed(), "expand-restores");
        SetWindowPos(nullptr, 0, 0, 460, 640, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        UpdateLayout();
        check(button(FbeRibbon::Host::OverflowControl) != nullptr, "compact-overflow");
        check(snapshot(L".compact.png"), "capture-compact");
        SetWindowPos(nullptr, 0, 0, 1180, 760, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        UpdateLayout();
        check(click(homeTab), "restore-home");

        const DWORD gdiBefore = ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
        const DWORD userBefore = ::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS);
        LARGE_INTEGER frequency = {};
        ::QueryPerformanceFrequency(&frequency);
        std::vector<double> samples;
        for (int repeat = 0; repeat < 500; ++repeat)
        {
            LARGE_INTEGER start = {}, end = {};
            ::QueryPerformanceCounter(&start);
            const bool switched = click(repeat % 2 == 0 ? viewTab : homeTab);
            ::QueryPerformanceCounter(&end);
            if (!switched) break;
            samples.push_back(static_cast<double>(end.QuadPart - start.QuadPart) * 1000.0 / static_cast<double>(frequency.QuadPart));
        }
        const DWORD gdiAfter = ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
        const DWORD userAfter = ::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS);
        std::sort(samples.begin(), samples.end());
        check(samples.size() == 500 && !DocChanged(), "repeated-tab-switch");
        if (!samples.empty())
            report.AppendFormat("tab-switch-n=%zu median-ms=%.3f p95-ms=%.3f gdi=%lu/%lu user=%lu/%lu\n",
                samples.size(), samples[samples.size() / 2], samples[(samples.size() * 95 - 1) / 100],
                gdiBefore, gdiAfter, userBefore, userAfter);

        wchar_t savePath[MAX_PATH] = {};
        const DWORD saveLength = ::GetEnvironmentVariableW(L"FBE_NEXT_RIBBON_SAVE_COPY", savePath, _countof(savePath));
        if (saveLength && saveLength < _countof(savePath))
        {
            const bool loaded = LoadFile(savePath) == OK;
            check(loaded, "open-save-copy");
            if (loaded)
            {
                check(selectBody(L"ribbon-text", false) && click(ID_EDIT_BOLD) && DocChanged(), "bold-button");
                check(click(ID_FILE_SAVE) && !DocChanged(), "save-button");
            }
        }
    }
    report.AppendFormat("result=%s\n", passed ? "PASS" : "FAIL");
    DWORD written = 0;
    output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
    output.Close();
    ::PostQuitMessage(passed ? 0 : 1);
    return 0;
}
