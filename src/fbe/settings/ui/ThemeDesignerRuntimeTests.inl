    bool PreviewTipHasCurrentTool() const
    {
        TOOLINFOW active = {sizeof(active)};
        return m_previewTip && ::SendMessageW(m_previewTip, TTM_GETCURRENTTOOLW, 0,
            reinterpret_cast<LPARAM>(&active)) && active.hwnd == m_preview && active.uId == PreviewTipTool().uId;
    }

    static bool PreviewTipVisibilityTestAvailable()
    {
        USEROBJECTFLAGS station = {};
        if(!::GetUserObjectInformationW(::GetProcessWindowStation(), UOI_FLAGS, &station, sizeof(station), nullptr))
            return true; // An unknown environment must still satisfy the visibility check.
        if(!(station.dwFlags & WSF_VISIBLE)) return false;
        const HDESK input = ::OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
        if(!input) return true;
        wchar_t currentName[256] = {}, inputName[256] = {};
        const bool different = ::GetUserObjectInformationW(::GetThreadDesktop(::GetCurrentThreadId()), UOI_NAME,
            currentName, sizeof(currentName), nullptr) &&
            ::GetUserObjectInformationW(input, UOI_NAME, inputName, sizeof(inputName), nullptr) &&
            wcscmp(currentName, inputName) != 0;
        ::CloseDesktop(input);
        return !different;
    }

    static bool PreviewControlShown(HWND control)
    {
        return (::GetWindowLongPtrW(control, GWL_STYLE) & WS_VISIBLE) != 0;
    }

    bool VerifyPreviewTipActivity(HWND surface, POINT point, const PreviewPart& part)
    {
        POINT screen = point;
        if(!::ClientToScreen(surface, &screen)) return false;
        ClearPreviewHover();
        ::SendMessageW(surface, WM_MOUSEMOVE, 0, MAKELPARAM(point.x, point.y));
        const int expectedHover = surface == m_preview ? PreviewHitTest(point, PartsAtPoint(surface, point)) : part.role;
        const bool hit = expectedHover >= 0 && m_hoverPart == expectedHover && m_hoverWindow == surface &&
            m_hoverSourceColor == part.sourceColor;
        const bool started = ShowPreviewTip(screen, part) && PreviewTipHasCurrentTool();
        ::SendMessageW(surface, WM_MOUSELEAVE, 0, 0);
        return hit && started && !PreviewTipHasCurrentTool() && !m_hoverWindow && m_hoverPart == -1;
    }

    bool VerifyPreviewToolbarPalettes()
    {
        if(ThemeManager::IsHighContrast()) return true;
        struct OwnedImages : CImageList { ~OwnedImages() { Destroy(); } };
        const auto commands = ToolbarFactory::ToolbarImageCommands(IDR_MAINFRAME);
        const auto measure = [](HIMAGELIST images, int index, int size) {
            CImage tile;
            std::vector<COLORREF> pixels;
            if(!tile.Create(size, size, 24)) return pixels;
            HDC dc = tile.GetDC();
            if(!dc) return pixels;
            const RECT rect = {0, 0, size, size};
            ::FillRect(dc, &rect, static_cast<HBRUSH>(::GetStockObject(BLACK_BRUSH)));
            if(ToolbarFactory::DrawToolbarImage(images, index, dc, rect, false)) {
                for(int y = 0; y < size; ++y)
                    for(int x = 0; x < size; ++x) pixels.push_back(::GetPixel(dc, x, y));
            }
            tile.ReleaseDC();
            return pixels;
        };
        constexpr COLORREF lightInk = RGB(235, 230, 245);
        for(const int size : {16, 20, 24, 32}) {
            OwnedImages light, dark;
            if(!ToolbarFactory::CreateCommandToolbarImages(light, IDR_MAINFRAME, 96, size, {false, RGB(0, 0, 0)}) ||
                !ToolbarFactory::CreateCommandToolbarImages(dark, IDR_MAINFRAME, 96, size, {true, lightInk})) return false;
            for(const UINT command : {ID_FILE_OPEN, ID_EDIT_BOLD, ID_EDIT_ITALIC, ID_EDIT_SUP, ID_EDIT_SUB}) {
                const auto item = std::find(commands.begin(), commands.end(), command);
                if(item == commands.end()) return false;
                const int index = static_cast<int>(item - commands.begin());
                const auto original = measure(light, index, size);
                const auto adapted = measure(dark, index, size);
                if(original.empty() || adapted.empty() || ((original == adapted) != (command == ID_FILE_OPEN))) return false;
            }
        }
        const UINT dpi = _Settings.InterfaceIconDpi(UiMetrics::DpiForWindow(m_preview));
        const int base = _Settings.GetMainToolbarIconSize();
        const int size = UiMetrics::ScaleForDpi(base, dpi);
        const ToolbarFactory::GlyphPalette app = {ThemeManager::IsDark(), ThemeManager::TextColor()};
        RefreshPreviewCommandImages(app.dark, app.foreground);
        OwnedImages editor;
        if(!ToolbarFactory::CreateCommandToolbarImages(editor, IDR_MAINFRAME, dpi, base)) return false;
        for(int index = 0; index < editor.GetImageCount(); ++index) {
            const auto actual = measure(m_previewIcons, index, size);
            if(actual.empty() || actual != measure(editor, index, size)) return false;
        }
        return true;
    }

    bool VerifyInteractivePreview(PreviewView view, int x, int y, ThemeColorRole expected)
    {
        const int original = static_cast<int>(::SendMessageW(m_previewMode, CB_GETCURSEL, 0, 0));
        const int role = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel();
        BOOL handled = FALSE;
        const int tab = PreviewTabIndex(view);
        if(tab >= 0 && PreviewControlShown(m_previewTabs)) {
            TabCtrl_SetCurSel(m_previewTabs, tab);
            NMHDR notice = {m_previewTabs, kPreviewTabsId, TCN_SELCHANGE};
            ::SendMessageW(m_hWnd, WM_NOTIFY, kPreviewTabsId, reinterpret_cast<LPARAM>(&notice));
        } else {
            ::SendMessageW(m_previewMode, CB_SETCURSEL, view, 0);
            OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
        }
        RECT canvas = {};
        ::GetClientRect(m_preview, &canvas);
        POINT sample = {MulDiv(canvas.right, x, 1000), MulDiv(canvas.bottom, y, 600)};
        const auto parts = CurrentPreviewParts();
        if(view == Description) {
            const auto part = std::find_if(parts.begin(), parts.end(), [expected](const PreviewPart& item) {
                return item.element > 0 && item.role == expected;
            });
            if(part != parts.end()) sample = {part->rect.left, (part->rect.top + part->rect.bottom) / 2};
        }
        const int hit = PreviewHitTest(sample, parts);
        COLORREF before[THEME_COLOR_COUNT] = {}, after[THEME_COLOR_COUNT] = {};
        PreviewColors(before);
        const auto group = PreviewRoleGroup();
        if(IsContextGroup(group)) ::SetWindowTextW(m_roleFilter, L"no-matching-role");
        const bool tip = view != Description || (hit >= 0 && VerifyPreviewTipActivity(m_preview, sample, parts[hit]));
        ::SendMessageW(m_preview, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(sample.x, sample.y));
        PreviewColors(after);
        const POINT fixedMatch = {MulDiv(canvas.right, 170, 1000), MulDiv(canvas.bottom, 328, 600)};
        const bool valid = PreviewMode() == view && (tab < 0 || TabCtrl_GetCurSel(m_previewTabs) == tab) &&
            hit >= 0 && parts[hit].role == expected && tip &&
            CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel() == expected &&
            (!IsContextGroup(group) || (TreeView_GetSelection(m_roleTree) == RoleRow(expected, group) &&
                RoleRow(expected, group) != nullptr && ::GetWindowTextLengthW(m_roleFilter) == 0 &&
                m_tooltips.RegisteredText(m_roleDescription).Find(ContextGroupName(group)) >= 0)) &&
            (view != Search || PreviewHitTest(fixedMatch, parts) == -1) &&
            std::equal(std::begin(before), std::end(before), std::begin(after));
        ::SendMessageW(m_previewMode, CB_SETCURSEL, original, 0);
        OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
        ::SendMessageW(m_hWnd, kPreviewSelect, role, 0);
        return valid;
    }

    bool VerifyInteractivePreviews()
    {
        const auto verifyRoles = [&](PreviewView view, POINT point, std::vector<int> expected) {
            const auto parts = PreviewParts(1000, 600, view);
            if(view == Description) {
                const auto part = std::find_if(parts.begin(), parts.end(), [&](const PreviewPart& item) {
                    return item.element == point.x && item.role == expected.front();
                });
                if(part != parts.end()) point = {(part->rect.left + part->rect.right) / 2, (part->rect.top + part->rect.bottom) / 2};
            }
            const int hit = PreviewHitTest(point, parts);
            if(hit < 0) return false;
            auto roles = PreviewElementRoles(parts, hit);
            if(roles.empty() || roles.front() != expected.front()) return false;
            std::sort(roles.begin(), roles.end());
            std::sort(expected.begin(), expected.end());
            return roles == expected;
        };
        return VerifyInteractivePreview(Dialogs, 500, 412, THEME_COLOR_WARNING) &&
            VerifyInteractivePreview(Description, 312, 151, THEME_COLOR_FOCUS) &&
            VerifyInteractivePreview(Search, 500, 330, THEME_COLOR_SELECTION_TEXT) &&
            verifyRoles(MainWindow, {700, 520}, {THEME_COLOR_SELECTION_TEXT, THEME_COLOR_SELECTION_BACKGROUND}) &&
            verifyRoles(Dialogs, {500, 168}, {THEME_COLOR_FOCUS, THEME_COLOR_CONTROL, THEME_COLOR_TEXT}) &&
            verifyRoles(Dialogs, {500, 171}, {THEME_COLOR_CONTROL, THEME_COLOR_TEXT, THEME_COLOR_FOCUS}) &&
            verifyRoles(Dialogs, {500, 190}, {THEME_COLOR_TEXT, THEME_COLOR_CONTROL, THEME_COLOR_FOCUS}) &&
            verifyRoles(Dialogs, {500, 520}, {THEME_COLOR_TEXT, THEME_COLOR_HOVER, THEME_COLOR_BORDER}) &&
            verifyRoles(Description, {1, 0}, {THEME_COLOR_TEXT, THEME_COLOR_WINDOW, THEME_COLOR_BORDER}) &&
            verifyRoles(Description, {6, 0}, {THEME_COLOR_TEXT, THEME_COLOR_CONTROL, THEME_COLOR_BORDER}) &&
            verifyRoles(Search, {500, 115}, {THEME_COLOR_TEXT, THEME_COLOR_CONTROL, THEME_COLOR_BORDER}) &&
            verifyRoles(Search, {500, 330}, {THEME_COLOR_SELECTION_TEXT, THEME_COLOR_SELECTION_BACKGROUND});
    }

    bool VerifyReadOnlyPreviews()
    {
        const int original = static_cast<int>(::SendMessageW(m_previewMode, CB_GETCURSEL, 0, 0));
        const int selected = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel();
        BOOL handled = FALSE;
        ::SendMessageW(m_previewMode, CB_SETCURSEL, Body, 0);
        OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
        RECT client = {};
        ::GetClientRect(m_preview, &client);
        CImage image;
        bool validBody = false;
        if(image.Create(client.right, client.bottom, 24)) {
            HDC dc = image.GetDC();
            if(dc) {
                PaintPreview(dc);
                auto parts = CurrentPreviewParts();
                const auto workspace = PreviewFrameAt(client.right, client.bottom).work;
                const auto isBodyText = [](const PreviewPart& part) {
                    return part.role == ThemeDesignerBodySample::Text;
                };
                auto bodyText = std::find_if(parts.begin(), parts.end(), isBodyText);
                if(bodyText == parts.end() && m_bodyScrollLimit > 0) {
                    ScrollBodyTo(m_bodyScrollLimit);
                    PaintPreview(dc);
                    parts = CurrentPreviewParts();
                    bodyText = std::find_if(parts.begin(), parts.end(), isBodyText);
                }
                validBody = PreviewMode() == Body && bodyText != parts.end() &&
                    ::GetPixel(dc, workspace.left + 2, workspace.top + 2) == BodySampleColors().background;
                if(bodyText != parts.end()) {
                    const RECT text = bodyText->rect;
                    const POINT point = {(text.left + text.right) / 2, (text.top + text.bottom) / 2};
                    const int hit = PreviewHitTest(point, parts);
                    const bool link = hit > 0 && parts[hit].role == ThemeDesignerBodySample::Text &&
                        PreviewElementRoles(parts, hit) == std::vector<int>{ThemeDesignerBodySample::Text, ThemeDesignerBodySample::Background};
                    validBody = link && VerifyPreviewTipActivity(m_preview, point, parts[hit]) && validBody;
                    ::SendMessageW(m_preview, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(point.x, point.y));
                    validBody = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel() == ThemeDesignerBodySample::Text &&
                        m_roleItems[ThemeDesignerBodySample::Text] && validBody;
                    if(m_page.m_editorPage && !ThemeManager::IsHighContrast()) {
                        const DWORD originalColor = _Settings.GetColorFG();
                        ::SetWindowTextW(m_hex, L"#234567");
                        validBody = BodySampleColors().foreground == RGB(0x23,0x45,0x67) &&
                            _Settings.GetColorFG() == originalColor && validBody;
                        OnAction(BN_CLICKED, IDC_PALETTE_RESET_COLOR, nullptr, handled);
                        validBody = m_bodyDraft.foreground == CLR_DEFAULT &&
                            BodySampleColors().foreground == AutomaticBodyRoleColor(ThemeDesignerBodySample::Text) && validBody;
                    }
                }
                ScrollBodyTo(0);
                image.ReleaseDC();
            }
        }

        const bool validBodyScroll = VerifyBodyPreviewScroll();
        const bool validDescriptionScroll = VerifyDescriptionScroll();
        ::SendMessageW(m_previewMode, CB_SETCURSEL, Xml, 0);
        OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
        const auto& editor = m_xmlSample.Editor();
        bool validXml = false;
        if(editor.IsWindow()) {
            const auto originalLength = editor.Send(SCI_GETLENGTH);
            const auto anchor = editor.Send(SCI_GETANCHOR);
            const auto caret = editor.Send(SCI_GETCURRENTPOS);
            editor.Send(SCI_REPLACESEL, 0, reinterpret_cast<sptr_t>("unexpected edit"));
            const auto shown = [](HWND window) { return (::GetWindowLongPtrW(window, GWL_STYLE) & WS_VISIBLE) != 0; };
            validXml = PreviewMode() == Xml && shown(m_xmlSample.m_hWnd) && shown(editor.Handle()) && shown(m_preview) &&
                editor.Send(SCI_GETREADONLY) && editor.Send(SCI_GETLENGTH) == originalLength && originalLength > 0 &&
                editor.Send(SCI_GETMARGINWIDTHN, 0) > 0 &&
                anchor != caret &&
                editor.Send(SCI_STYLEGETBACK, STYLE_DEFAULT) == static_cast<sptr_t>(
                    ThemeManager::IsHighContrast() ? ::GetSysColor(COLOR_WINDOW) : m_xmlConfig.colors[SourceEditorColorEditorBackground]);
            // Scintilla collapses its sample selection even when the document
            // refuses the edit. Preserve the selection shown by this preview.
            editor.Send(SCI_SETSEL, static_cast<uptr_t>(anchor), caret);
            const auto foldLine = m_xmlIllustrationLine;
            bool foldWorks = foldLine >= 0 && !editor.Send(SCI_GETLINEVISIBLE, foldLine + 1);
            if(foldWorks) {
                const auto first = editor.Send(SCI_GETFIRSTVISIBLELINE);
                editor.Send(SCI_SETFIRSTVISIBLELINE, editor.Send(SCI_VISIBLEFROMDOCLINE, foldLine));
                const auto header = editor.Send(SCI_POSITIONFROMLINE, foldLine);
                const auto y = editor.Send(SCI_POINTYFROMPOSITION, 0, header) + editor.Send(SCI_TEXTHEIGHT, foldLine) / 2;
                const auto x = editor.Send(SCI_GETMARGINWIDTHN, 0) + editor.Send(SCI_GETMARGINWIDTHN, 1) +
                    editor.Send(SCI_GETMARGINWIDTHN, 2) / 2;
                const auto click = [&]() {
                    ::SendMessageW(editor.Handle(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
                    ::SendMessageW(editor.Handle(), WM_LBUTTONUP, 0, MAKELPARAM(x, y));
                };
                click();
                foldWorks = editor.Send(SCI_GETLINEVISIBLE, foldLine + 1) != 0;
                click();
                foldWorks = foldWorks && !editor.Send(SCI_GETLINEVISIBLE, foldLine + 1);
                editor.Send(SCI_SETFIRSTVISIBLELINE, first);
            }
            if(!foldWorks) TraceThemeDesignerTest(2, "xml-illustration-fold");
            validXml = validXml && foldWorks && editor.Send(SCI_GETREADONLY) && editor.Send(SCI_GETLENGTH) == originalLength;
            if(m_page.m_sourcePage && !ThemeManager::IsHighContrast()) {
                const auto before = m_page.m_sourcePage->SelectedColorOverrides();
                constexpr int tagRole = kFirstXmlRole + XML_SRC_COLOR_TAG;
                bool hitTag = false;
                for(sptr_t pos = 0; pos < originalLength && !hitTag; ++pos) {
                    const int style = static_cast<int>(editor.Send(SCI_GETSTYLEAT, pos));
                    if(SourceEditorControl::LexicalColorRole(style) != SourceEditorColorXmlTagName) continue;
                    const POINT point = {static_cast<LONG>(editor.Send(SCI_POINTXFROMPOSITION, 0, pos)) + 2,
                        static_cast<LONG>(editor.Send(SCI_POINTYFROMPOSITION, 0, pos)) + 4};
                    const auto parts = PartsAtPoint(editor.Handle(), point);
                    const int hit = PreviewHitTest(point, parts);
                    if(hit < 0 || parts[hit].role != tagRole) continue;
                    hitTag = true;
                    validXml = VerifyPreviewTipActivity(editor.Handle(), point, parts[hit]) && validXml;
                    ::SendMessageW(editor.Handle(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(point.x, point.y));
                    validXml = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel() == tagRole &&
                        m_roleItems[tagRole] && editor.Send(SCI_GETANCHOR) == anchor && editor.Send(SCI_GETCURRENTPOS) == caret && validXml;
                    ::SetWindowTextW(m_hex, L"#6249A2");
                    validXml = static_cast<COLORREF>(editor.Send(SCI_STYLEGETFORE, style)) == RGB(0x62,0x49,0xA2) &&
                        before == m_page.m_sourcePage->SelectedColorOverrides() && validXml;
                    OnAction(BN_CLICKED, IDC_PALETTE_RESET_COLOR, nullptr, handled);
                    validXml = m_xmlDraft[XML_SRC_COLOR_TAG] == CLR_DEFAULT &&
                        static_cast<COLORREF>(editor.Send(SCI_STYLEGETFORE, style)) == m_xmlBase.colors[SourceEditorColorXmlTagName] && validXml;
                }
                validXml = hitTag && validXml;
            }
        }
        ::SendMessageW(m_previewMode, CB_SETCURSEL, original, 0);
        OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
        OnPreviewSelect(kPreviewSelect, static_cast<WPARAM>(selected), 0, handled);
        if(!validBody) TraceThemeDesignerTest(2, "read-only-body-failed");
        if(!validXml) TraceThemeDesignerTest(2, "read-only-xml-failed");
        if(!validBodyScroll) TraceThemeDesignerTest(2, "body-scroll-failed");
        return validBody && validBodyScroll && validDescriptionScroll && validXml;
    }

    bool VerifyDescriptionScroll()
    {
        if(CurrentComplexTheme() || !m_page.m_descriptionLayout.IsWindow()) return false;
        RECT original = {}, client = {};
        if(!::GetWindowRect(m_preview, &original) || !::GetClientRect(m_preview, &client)) return false;
        BOOL handled = FALSE;
        const int originalLayout = m_page.m_descriptionLayout.GetCurSel();
        ::SendMessageW(m_previewMode, CB_SETCURSEL, Description, 0);
        OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
        const auto initial = PreviewFrameAt(client.right, client.bottom, Description);
        const LONG chrome = original.bottom - original.top - (initial.work.bottom - initial.work.top);
        const UINT dpi = UiMetrics::DpiForWindow(m_preview);
        const auto resize = [&](int height) {
            ::SetWindowPos(m_preview, nullptr, 0, 0, original.right - original.left, height,
                SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
            RECT viewport = {};
            ::GetClientRect(m_preview, &viewport);
            CImage bitmap;
            if(!bitmap.Create(viewport.right, viewport.bottom, 24)) return false;
            HDC dc = bitmap.GetDC();
            if(!dc) return false;
            PaintPreview(dc);
            bitmap.ReleaseDC();
            return true;
        };
        const auto scroll = [&](int command) {
            ::SendMessageW(m_preview, WM_VSCROLL, MAKEWPARAM(command, 0), reinterpret_cast<LPARAM>(m_bodyScrollBar));
        };
        wchar_t directory[MAX_PATH] = {};
        const DWORD length = ::GetEnvironmentVariableW(L"FBE_NEXT_THEME_CATALOG_CAPTURE_DIR", directory, _countof(directory));
        const bool capture = length > 0 && length < _countof(directory);
        const int compactHeight = chrome + UiMetrics::ScaleForDpi(118, dpi);
        bool valid = true;
        for(int layout : {0, 1}) {
            m_page.m_descriptionLayout.SetCurSel(layout);
            valid = resize(compactHeight) && valid;
            scroll(SB_TOP);
            SCROLLINFO top = {sizeof(top), SIF_RANGE | SIF_POS | SIF_PAGE};
            valid = ::GetScrollInfo(m_bodyScrollBar, SB_CTL, &top) && top.nPos == 0 &&
                top.nMax + 1 > static_cast<int>(top.nPage) && valid;
            const auto links = CurrentPreviewParts();
            const auto isLanguageValue = [](const PreviewPart& part) { return part.element == 4 && wcscmp(part.text, L"Русский (ru)") == 0; };
            valid = std::none_of(links.begin(), links.end(), isLanguageValue) && valid;
            scroll(SB_BOTTOM);
            valid = resize(compactHeight) && valid;
            SCROLLINFO bottom = {sizeof(bottom), SIF_POS};
            valid = ::GetScrollInfo(m_bodyScrollBar, SB_CTL, &bottom) && bottom.nPos == m_descriptionScrollLimit &&
                bottom.nPos > 0 && valid;
            RECT shortClient = {};
            ::GetClientRect(m_preview, &shortClient);
            const auto frame = PreviewFrameAt(shortClient.right, shortClient.bottom, Description);
            const auto parts = CurrentPreviewParts();
            const auto link = std::find_if(parts.begin(), parts.end(), isLanguageValue);
            if(link != parts.end()) {
                const POINT point = {(link->rect.left + link->rect.right) / 2, (link->rect.top + link->rect.bottom) / 2};
                const int hit = PreviewHitTest(point, parts);
                valid = link->rect.bottom <= frame.status.top && hit >= 0 && parts[hit].element == 4 && valid;
                ::SendMessageW(m_preview, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(point.x, point.y));
                valid = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel() == link->role && valid;
            } else valid = false;
            if(capture) valid = CaptureDesignerPreview(CString(directory) +
                (layout ? L"\\description-classic-scrolled.png" : L"\\description-modern-scrolled.png")) && valid;
            scroll(SB_PAGEUP);
            valid = m_descriptionScroll < bottom.nPos && valid;
            valid = resize(chrome + UiMetrics::ScaleForDpi(1350, dpi)) &&
                !(::GetWindowLongPtrW(m_bodyScrollBar, GWL_STYLE) & WS_VISIBLE) && m_descriptionScroll == 0 && valid;
        }
        m_page.m_descriptionLayout.SetCurSel(originalLayout);
        valid = resize(original.bottom - original.top) && valid;
        if(!valid) TraceThemeDesignerTest(2, "description-scroll-or-hit-test");
        return valid;
    }

    bool VerifyBodyPreviewScroll()
    {
        if(!m_bodyScrollBar) return false;
        RECT original = {}, client = {};
        if(!::GetWindowRect(m_preview, &original) || !::GetClientRect(m_preview, &client) ||
            client.right <= 0 || client.bottom <= 0) return false;
        const auto frame = PreviewFrameAt(client.right, client.bottom, Body);
        const int height = min(original.bottom - original.top, frame.work.top + 6 * m_bodyScrollLine +
            frame.status.bottom - frame.status.top + original.bottom - original.top - client.bottom);
        const auto resize = [&](int size) {
            ::SetWindowPos(m_preview, nullptr, 0, 0, original.right - original.left, size,
                SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
            ::RedrawWindow(m_preview, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
        };
        const auto scroll = [&](int command) {
            ::SendMessageW(m_preview, WM_VSCROLL, MAKEWPARAM(command, 0), reinterpret_cast<LPARAM>(m_bodyScrollBar));
        };
        const auto paint = [&] {
            RECT viewport = {};
            ::GetClientRect(m_preview, &viewport);
            CImage bitmap;
            if(!bitmap.Create(viewport.right, viewport.bottom, 24)) return false;
            HDC dc = bitmap.GetDC();
            if(!dc) return false;
            // Force the actual preview painter even on a non-interactive
            // station where Windows can skip pending WM_PAINT messages.
            ::SendMessageW(m_preview, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
            bitmap.ReleaseDC();
            return true;
        };
        resize(height);
        scroll(SB_TOP);
        const bool topPainted = paint();
        SCROLLINFO initial = {sizeof(initial), SIF_RANGE | SIF_PAGE | SIF_POS};
        const bool top = topPainted && ::GetScrollInfo(m_bodyScrollBar, SB_CTL, &initial) &&
            (initial.nMax + 1 > static_cast<int>(initial.nPage)) && initial.nPos == 0;
        if(!top) TraceThemeDesignerTest(2, "body-scroll-start-range");
        wchar_t directory[MAX_PATH] = {};
        const DWORD length = ::GetEnvironmentVariableW(L"FBE_NEXT_PALETTE_EXAMPLES_DIR", directory, _countof(directory));
        const bool capture = length > 0 && length < _countof(directory);
        const bool topFrame = !capture || CaptureDesignerPreview(CString(directory) + L"\\body-compact-top.png");
        scroll(SB_PAGEDOWN);
        bool selectionPainted = paint();
        auto selectionParts = CurrentPreviewParts();
        const auto selectionVisible = [](const PreviewPart& part) {
            return part.element == ThemeDesignerBodySample::VerseSelectionElement && part.role == THEME_COLOR_SELECTION_TEXT;
        };
        while(selectionPainted && m_bodyScroll < m_bodyScrollLimit &&
            std::none_of(selectionParts.begin(), selectionParts.end(), selectionVisible)) {
            const int before = m_bodyScroll;
            scroll(SB_LINEDOWN);
            if(m_bodyScroll <= before) break;
            selectionPainted = paint();
            selectionParts = CurrentPreviewParts();
        }
        const auto rolesMatch = [&](int role, int other) {
            for(int index = 0; index < static_cast<int>(selectionParts.size()); ++index) {
                if(selectionParts[index].element == ThemeDesignerBodySample::VerseSelectionElement &&
                    selectionParts[index].role == role)
                    return PreviewElementRoles(selectionParts, index) == std::vector<int>{role, other};
            }
            return false;
        };
        const bool selectionMenu = selectionPainted &&
            rolesMatch(THEME_COLOR_SELECTION_BACKGROUND, THEME_COLOR_SELECTION_TEXT) &&
            rolesMatch(THEME_COLOR_SELECTION_TEXT, THEME_COLOR_SELECTION_BACKGROUND);
        if(!selectionMenu) TraceThemeDesignerTest(2, "body-scroll-selection-menu");
        scroll(SB_BOTTOM);
        const bool bottomPainted = paint();
        SCROLLINFO bottom = {sizeof(bottom), SIF_POS};
        const bool atBottom = bottomPainted && ::GetScrollInfo(m_bodyScrollBar, SB_CTL, &bottom) &&
            bottom.nPos == m_bodyScrollLimit && bottom.nPos > 0;
        if(!atBottom) TraceThemeDesignerTest(2, "body-scroll-end-position");
        bool valid = top && topFrame && selectionMenu && atBottom;
        const auto parts = CurrentPreviewParts();
        const auto text = std::find_if(parts.rbegin(), parts.rend(), [](const PreviewPart& part) {
            return part.role == ThemeDesignerBodySample::Text;
        });
        if(text != parts.rend()) {
            const POINT hit = {(text->rect.left + text->rect.right) / 2, (text->rect.top + text->rect.bottom) / 2};
            ::SendMessageW(m_preview, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(hit.x, hit.y));
            const bool hitText = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel() == ThemeDesignerBodySample::Text;
            if(!hitText) TraceThemeDesignerTest(2, "body-scroll-text-hit");
            valid = hitText && valid;
        } else {
            TraceThemeDesignerTest(2, "body-scroll-text-missing");
            valid = false;
        }
        if(capture) valid = CaptureDesignerPreview(CString(directory) + L"\\body-compact-bottom.png") && valid;
        scroll(SB_PAGEUP);
        const bool pageUp = m_bodyScroll < bottom.nPos;
        if(!pageUp) TraceThemeDesignerTest(2, "body-scroll-page-up");
        resize(original.bottom - original.top);
        scroll(SB_TOP);
        return pageUp && valid;
    }

    UINT_PTR VerifyLivePreviewTipDelay(POINT client)
    {
        POINT screen = client;
        POINT previous = {};
        if(!::ClientToScreen(m_preview, &screen) || !::GetCursorPos(&previous)) return 0;
        ::SetActiveWindow(m_hWnd);
        if(::WindowFromPoint(screen) != m_preview || !::SetCursorPos(screen.x, screen.y)) return 0;
        ClearPreviewHover();
        ::SendMessageW(m_preview, WM_MOUSEMOVE, 0, MAKELPARAM(client.x, client.y));
        const auto started = m_previewHoverStarted;
        const auto deadline = started + 1800;
        bool quit = false;
        while(m_hoverWindow == m_preview && !::IsWindowVisible(m_previewTip) && ::GetTickCount64() < deadline) {
            MSG pending = {};
            while(::PeekMessageW(&pending, nullptr, 0, 0, PM_REMOVE)) {
                if(pending.message == WM_QUIT) {
                    ::PostQuitMessage(static_cast<int>(pending.wParam));
                    quit = true;
                    break;
                }
                ::TranslateMessage(&pending);
                ::DispatchMessageW(&pending);
            }
            if(quit) break;
            if(!::IsWindowVisible(m_previewTip)) ::MsgWaitForMultipleObjectsEx(0, nullptr, 10, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        }
        const UINT_PTR elapsed = !quit && ::IsWindowVisible(m_previewTip) ?
            static_cast<UINT_PTR>(::GetTickCount64() - started) : 0;
        ::SendMessageW(m_preview, WM_MOUSEWHEEL, 0, 0);
        const bool hidden = !::IsWindowVisible(m_previewTip) && !m_hoverWindow;
        ClearPreviewHover();
        ::SetCursorPos(previous.x, previous.y);
        return hidden ? elapsed : 0U;
    }

    bool VerifyThemeCatalog()
    {
        const int palettes = m_page.m_interfacePalette.GetCount();
        const int selected = SelectedThemeRow();
        CComboBox list(m_themeList);
        const auto groupFor = [&](int row) { return TreeView_GetParent(m_themeTree, m_themeItems[row]); };
        bool valid = !m_catalogThemes.empty() &&
            ImageList_GetImageCount(m_themeImages) == static_cast<int>(m_catalogThemes.size());
        CClientDC swatchDC(m_themeTree);
        IMAGEINFO swatchAtlas = {};
        BITMAP dimensions = {};
        BITMAPINFO dib = {};
        std::vector<DWORD> pixels;
        if(ImageList_GetImageInfo(m_themeImages, 0, &swatchAtlas) &&
            ::GetObjectW(swatchAtlas.hbmImage, sizeof(dimensions), &dimensions) && dimensions.bmWidth > 0 && dimensions.bmHeight > 0) {
            pixels.resize(static_cast<size_t>(dimensions.bmWidth) * dimensions.bmHeight);
            dib.bmiHeader.biSize = sizeof(dib.bmiHeader);
            dib.bmiHeader.biWidth = dimensions.bmWidth;
            dib.bmiHeader.biHeight = -dimensions.bmHeight;
            dib.bmiHeader.biPlanes = 1;
            dib.bmiHeader.biBitCount = 32;
            if(::GetDIBits(swatchDC, swatchAtlas.hbmImage, 0, dimensions.bmHeight, pixels.data(), &dib, DIB_RGB_COLORS)
                != dimensions.bmHeight) pixels.clear();
        }
        const auto check = [&](bool passed, LPCSTR phase) {
            if(!passed && valid) TraceThemeDesignerTest(2, phase);
            valid = passed && valid;
        };
        check(!pixels.empty(), "catalog-thumbnail-image-data");
        for(int row = 0; row < static_cast<int>(m_catalogThemes.size()); ++row) {
            const auto& theme = m_catalogThemes[row];
            const auto group = m_catalogGroups.find(CatalogGroupId(theme.family, theme.kind));
            check(group != m_catalogGroups.end() && group->second == groupFor(row), "catalog-tree-category");
            const int item = CatalogComboIndex(row);
            CString caption;
            if(item == CB_ERR) check(false, "catalog-combo-missing-row");
            else {
                list.GetLBText(item, caption);
                check(caption == theme.label, "catalog-combo-caption");
            }
            if(!pixels.empty()) {
                IMAGEINFO info = {};
                bool matches = ImageList_GetImageInfo(m_themeImages, row, &info) && info.hbmImage == swatchAtlas.hbmImage;
                const RECT bounds = info.rcImage;
                const int sides = theme.kind == DualTheme ? 2 : 1;
                for(int side = 0; side < sides && matches; ++side) {
                    const LONG width = bounds.right - bounds.left;
                    const LONG left = bounds.left + width * side / sides;
                    const LONG right = bounds.left + width * (side + 1) / sides;
                    unsigned matchesWindow = 0;
                    for(LONG y = bounds.top + 1; y < bounds.bottom - 1; ++y)
                        for(LONG x = left + 1; x < right - 1; ++x) {
                            const DWORD pixel = pixels[static_cast<size_t>(y) * dimensions.bmWidth + x];
                            if(RGB(pixel >> 16, pixel >> 8, pixel) == theme.window[side]) ++matchesWindow;
                        }
                    matches = matchesWindow >= 3;
                }
                check(matches, "catalog-thumbnail-window-colours");
            }
            if(row < INTERFACE_PALETTE_COUNT) {
                const auto named = CSettingsGeneralPage::PaletteForRow(row);
                const auto kind = named == INTERFACE_PALETTE_CLASSIC ? SystemTheme :
                    named == INTERFACE_PALETTE_HIGH_CONTRAST_LIGHT || named == INTERFACE_PALETTE_HIGH_CONTRAST_DARK ?
                    ContrastTheme : ThemeManager::NamedPaletteIsDark(named) ? DarkTheme : LightTheme;
                valid = theme.family == BuiltInTheme && theme.kind == kind && valid;
                COLORREF colors[THEME_COLOR_COUNT] = {};
                ThemeManager::PreviewColors(INTERFACE_THEME_AUTOMATIC, named, nullptr, colors);
                valid = theme.window[0] == colors[THEME_COLOR_WINDOW] && theme.text[0] == colors[THEME_COLOR_TEXT] && valid;
            } else if(row >= palettes) {
                const auto& complex = m_page.m_complexThemes[row - palettes];
                valid = theme.family == ComplexTheme &&
                    theme.kind == (complex.light && complex.dark ? DualTheme : complex.dark ? DarkTheme : LightTheme) && valid;
            } else {
                const auto& custom = m_page.m_customPalettes[row - INTERFACE_PALETTE_COUNT];
                const auto paletteKind = custom.systemDarkColors ? DualTheme :
                    custom.base == ThemeManager::CustomPaletteBase::Light || custom.base == ThemeManager::CustomPaletteBase::Sepia ?
                    LightTheme : DarkTheme;
                valid = theme.family == UserTheme && theme.kind == paletteKind && valid;
            }
        }
        if(selected < 0 || selected >= static_cast<int>(m_themeItems.size())) return false;
        const auto group = groupFor(selected);
        const auto item = m_themeItems[selected];
        const auto appearance = m_complexAppearance;
        TreeView_Expand(m_themeTree, group, TVE_COLLAPSE);
        RefreshThemeList();
        check(!(TreeView_GetItemState(m_themeTree, group, TVIS_EXPANDED) & TVIS_EXPANDED) &&
            selected == SelectedThemeRow() && m_complexAppearance == appearance, "catalog-preserved-state");
        TreeView_Expand(m_themeTree, group, TVE_EXPAND);
        TreeView_SelectItem(m_themeTree, item);
        const int complexRootIndex = CatalogComboIndex(-2 - ComplexTheme);
        if(m_page.m_complexThemes.empty()) {
            const auto root = m_catalogGroups.find(-2 - ComplexTheme);
            const auto empty = root == m_catalogGroups.end() ? nullptr : TreeView_GetChild(m_themeTree, root->second);
            if(empty) TreeView_SelectItem(m_themeTree, empty);
            check(empty && TreeView_GetSelection(m_themeTree) != empty && complexRootIndex != CB_ERR &&
                static_cast<int>(list.GetItemData(complexRootIndex + 1)) == kEmptyCatalogGroup, "catalog-empty-placeholder");
        }
        BOOL handled = FALSE;
        list.SetCurSel(CatalogComboIndex(-2 - BuiltInTheme));
        OnThemeSelected(CBN_SELCHANGE, kThemeListId, m_themeList, handled);
        check(static_cast<int>(list.GetItemData(list.GetCurSel())) >= 0, "catalog-keyboard-selection");
        SelectTheme(selected);
        RefreshThemeList();
        if(!valid) TraceThemeDesignerTest(2, "catalog-model-or-navigation");
        return valid;
    }

    void CaptureThemeCatalogWindow(LPCWSTR fullName, bool dropdown)
    {
        wchar_t directory[MAX_PATH] = {};
        const DWORD length = ::GetEnvironmentVariableW(L"FBE_NEXT_THEME_CATALOG_CAPTURE_DIR", directory, _countof(directory));
        if(!length || length >= _countof(directory)) return;
        const CString folder(directory);
        const auto activeTheme = ThemeManager::GetSelectedTheme();
        const auto activePalette = ThemeManager::GetNamedPalette();
        ThemeManager::CustomPalette activeCustom;
        const bool hadCustom = ThemeManager::GetCustomPalette(activeCustom);
        const auto apply = [&](InterfaceTheme appearance, InterfacePalette palette) {
            ThemeManager::SetSelectedTheme(appearance);
            ThemeManager::SetNamedPalette(palette);
            ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
            ::RedrawWindow(m_hWnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_ALLCHILDREN);
        };
        apply(INTERFACE_THEME_LIGHT, INTERFACE_PALETTE_SOLARIZED_LIGHT);
        if(!CapturePaletteWindow(m_hWnd, folder + L"/" + fullName, true))
            TraceThemeDesignerTest(2, "catalog-window-capture-unavailable");
        if(dropdown) {
            CComboBox list(m_themeList);
            list.ShowDropDown(TRUE);
            list.SetTopIndex(0);
            COMBOBOXINFO info = {sizeof(info)};
            const bool captured = list.GetDroppedState() && ::GetComboBoxInfo(list, &info) &&
                CapturePaletteWindow(info.hwndList, folder + L"/catalog-dropdown.png", true);
            list.ShowDropDown(FALSE);
            if(!captured) TraceThemeDesignerTest(2, "catalog-dropdown-capture-unavailable");
        } else {
            apply(INTERFACE_THEME_DARK, INTERFACE_PALETTE_CATPPUCCIN_MOCHA);
            if(!CapturePaletteWindow(m_hWnd, folder + L"/catalog-full-dark.png", true))
                TraceThemeDesignerTest(2, "catalog-dark-capture-unavailable");
        }
        ThemeManager::SetSelectedTheme(activeTheme);
        if(hadCustom) ThemeManager::SetCustomPalette(activeCustom);
        else ThemeManager::SetNamedPalette(activePalette);
        ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());

    }

    bool VerifyPaneDividers()
    {
        RECT original = {};
        ::GetWindowRect(m_hWnd, &original);
        MONITORINFO monitor = {sizeof(monitor)};
        if(!::GetMonitorInfoW(::MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST), &monitor)) return false;
        const int savedThemes = m_panePreference[0], savedInspector = m_panePreference[1];
        const int expanded = monitor.rcWork.right - monitor.rcWork.left;
        const int expandedHeight = monitor.rcWork.bottom - monitor.rcWork.top;
        ::SetWindowPos(m_hWnd, NULL, 0, 0, expanded, expandedHeight, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        bool valid = true;
        const auto check = [&](bool passed, LPCSTR phase) {
            if(!passed) TraceThemeDesignerTest(2, phase);
            valid = passed && valid;
        };
        const auto shown = [](HWND window) { return (::GetWindowLongPtrW(window, GWL_STYLE) & WS_VISIBLE) != 0; };
        if(m_rolesBesidePreview) {
            CaptureThemeCatalogWindow(L"catalog-full.png", false);
            const int accepted = m_page.m_acceptedPaletteIndex;
            const int other = accepted == 0 ? 1 : 0;
            const bool haveThemes = accepted >= 0 && accepted < static_cast<int>(m_themeItems.size()) &&
                other < static_cast<int>(m_themeItems.size()) && m_themeItems[accepted] && m_themeItems[other];
            check(haveThemes && shown(m_themeTree) && shown(m_themeFolder) &&
                !shown(m_themeList) && VerifyInteractivePreviews(), "pane-wide-theme-controls");
            if(haveThemes) {
                COLORREF originalColors[THEME_COLOR_COUNT] = {}, restoredColors[THEME_COLOR_COUNT] = {};
                PreviewColors(originalColors);
                const HTREEITEM acceptedParent = TreeView_GetParent(m_themeTree, m_themeItems[accepted]);
                const HTREEITEM builtinRoot = TreeView_GetRoot(m_themeTree);
                const HTREEITEM customRoot = TreeView_GetNextSibling(m_themeTree, builtinRoot);
                check(TreeView_GetParent(m_themeTree, acceptedParent) == (accepted < INTERFACE_PALETTE_COUNT ? builtinRoot : customRoot) &&
                    builtinRoot && customRoot, "pane-theme-groups");
                const auto name = GetDlgItem(IDC_PALETTE_DETAILS_NAME);
                const auto author = GetDlgItem(IDC_PALETTE_DETAILS_AUTHOR);
                const auto description = GetDlgItem(IDC_PALETTE_DETAILS_DESCRIPTION);
                const bool verifyDetails = shown(name) && CurrentCustomPalette();
                const auto originalDetails = PaletteDetails::Values::Read(m_hWnd);
                if(verifyDetails) {
                    const PaletteDetails::Values edited = {L"Проверка оформления", L"Автор", L"Первая строка\r\nВторая строка"};
                    edited.Show(m_hWnd, false);
                    RECT preview = {}, field = {}, filter = {};
                    ::GetWindowRect(m_preview, &preview);
                    ::GetWindowRect(description, &field);
                    ::GetWindowRect(m_roleFilter, &filter);
                    check(shown(author) && shown(description) &&
                        field.right < preview.left && field.bottom <= filter.top, "pane-wide-details-bounds");
                    const UINT dpi = UiMetrics::DpiForWindow(m_hWnd);
                    const int compactWidth = UiMetrics::ScaleForDpi(780, dpi);
                    const HTREEITEM selectedRole = TreeView_GetSelection(m_roleTree);
                    const int beforePreview = PreviewMode();
                    const int beforeInspector = TabCtrl_GetCurSel(m_inspectorTabs);
                    const LONG savedMinWidth = m_minTrack.cx;
                    m_minTrack.cx = min(savedMinWidth, static_cast<LONG>(compactWidth));
                    ::SetWindowPos(m_hWnd, NULL, 0, 0, compactWidth, expandedHeight,
                        SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                    m_minTrack.cx = savedMinWidth;
                    CaptureThemeCatalogWindow(L"catalog-compact.png", true);
                    RECT previewBounds = {}, inspectorBounds = {}, compactDivider = {};
                    ::GetWindowRect(m_preview, &previewBounds);
                    ::GetWindowRect(m_inspectorTabs, &inspectorBounds);
                    ::GetWindowRect(m_paneDividers[1], &compactDivider);
                    check(!m_rolesBesidePreview && !shown(name) && shown(GetDlgItem(IDC_PALETTE_RENAME)) &&
                        shown(m_themeList) && !shown(m_themeTree) && shown(m_paneDividers[1]) &&
                        inspectorBounds.right <= compactDivider.left && compactDivider.right <= previewBounds.left,
                        "pane-compact-order");
                    check(PaletteDetails::Values::Read(m_hWnd).description == edited.description &&
                        m_page.m_acceptedPaletteIndex == accepted && TreeView_GetSelection(m_roleTree) == selectedRole &&
                        PreviewMode() == beforePreview && TabCtrl_GetCurSel(m_inspectorTabs) == beforeInspector,
                        "pane-compact-state");
                    const int inspector = m_paneWidth[1];
                    if(inspector > m_paneMinimum[1] || inspector < m_paneMaximum[1]) {
                        ::SendMessageW(m_paneDividers[1], WM_KEYDOWN, inspector < m_paneMaximum[1] ? VK_RIGHT : VK_LEFT, 0);
                        check(m_paneWidth[1] != inspector, "pane-compact-divider-step");
                    }
                    m_panePreference[1] = savedInspector;
                    ::SetWindowPos(m_hWnd, NULL, 0, 0, expanded, expandedHeight, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                }
                TraceThemeDesignerTest(2, "theme-switch-start");
                TreeView_SelectItem(m_themeTree, m_themeItems[other]);
                ::UpdateWindow(m_preview);
                TraceThemeDesignerTest(2, "theme-switch-ready");
                check(m_page.m_acceptedPaletteIndex == other, "pane-select-built-in");
                if(verifyDetails) check((name.GetStyle() & ES_READONLY) != 0, "pane-built-in-details-read-only");
                TreeView_SelectItem(m_themeTree, m_themeItems[accepted]);
                if(verifyDetails) {
                    const auto values = PaletteDetails::Values::Read(m_hWnd);
                    const auto* palette = CurrentCustomPalette();
                    check(shown(name) && !(name.GetStyle() & ES_READONLY) && palette &&
                        values.name == L"Проверка оформления" && values.author == L"Автор" &&
                        values.description == L"Первая строка\r\nВторая строка" &&
                        palette->description == L"Первая строка\nВторая строка", "pane-custom-details-preserved");
                    originalDetails.Show(m_hWnd, false);
                    check(FlushThemeDetails(), "pane-flush-theme-details");
                    Refresh();
                }
                PreviewColors(restoredColors);
                check(m_page.m_acceptedPaletteIndex == accepted &&
                    std::equal(std::begin(originalColors), std::end(originalColors), std::begin(restoredColors)), "pane-theme-restored");
            }
            for(int pane = 0; pane < 2; ++pane) {
                HWND divider = m_paneDividers[pane];
                const int oldWidth = m_paneWidth[pane];
                const int otherWidth = m_paneWidth[1 - pane];
                const bool canGrow = oldWidth < m_paneMaximum[pane];
                const bool canShrink = oldWidth > m_paneMinimum[pane];
                check(shown(divider), "pane-divider-visible");
                if(canGrow || canShrink) {
                    ::SendMessageW(divider, WM_KEYDOWN, canGrow ? VK_RIGHT : VK_LEFT, 0);
                    check((canGrow ? m_paneWidth[pane] > oldWidth : m_paneWidth[pane] < oldWidth) &&
                        m_paneWidth[1 - pane] == otherWidth, pane == 0 ? "pane-theme-divider-step" : "pane-inspector-divider-step");
                }
            }
        }
        m_panePreference[0] = savedThemes;
        m_panePreference[1] = savedInspector;
        ::SetWindowPos(m_hWnd, NULL, 0, 0, original.right - original.left, original.bottom - original.top,
            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        FitLocalizedLayout(false);
        return valid;
    }

    bool VerifySimulatedDpiLayout(LONG workWidth = 1366, LONG workHeight = 728)
    {
        RECT original = {}; ::GetWindowRect(m_hWnd, &original);
        const HFONT dialogFont = reinterpret_cast<HFONT>(::SendMessageW(m_hWnd, WM_GETFONT, 0, 0));
        std::vector<std::pair<HWND, HFONT>> fonts;
        for(HWND child = ::GetWindow(m_hWnd, GW_CHILD); child; child = ::GetWindow(child, GW_HWNDNEXT))
            fonts.emplace_back(child, reinterpret_cast<HFONT>(::SendMessageW(child, WM_GETFONT, 0, 0)));
        bool valid = true;
        UINT failedDpi = 0;
        const auto previousWorkArea = m_testWorkArea;
        m_testWorkArea = {0, 0, workWidth, workHeight};
        if(workWidth > previousWorkArea.right) {
            m_testLayoutDpi = 96;
            ::SetWindowPos(m_hWnd, nullptr, 0, 0, MulDiv(workWidth, 4, 5), MulDiv(workHeight, 4, 5),
                SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE);
        }
        for(UINT dpi : {96U, 120U, 144U, 192U}) {
            HFONT font = UiMetrics::CreateDialogFontForDpi(dpi);
            if(!font) { valid = false; failedDpi = dpi; break; }
            ::SendMessageW(m_hWnd, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
            for(const auto& item : fonts) ::SendMessageW(item.first, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
            m_testLayoutDpi = dpi; FitLocalizedLayout(true);
            RECT frame = {}, client = {}; ::GetWindowRect(m_hWnd, &frame); ::GetClientRect(m_hWnd, &client);
            bool fits = frame.right - frame.left <= workWidth && frame.bottom - frame.top <= workHeight;
            const int previousRole = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel();
            for(int role = 0; role < THEME_COLOR_COUNT; ++role) {
                ::SendMessageW(m_hWnd, kPreviewSelect, role, 0);
                wchar_t description[256] = {}; ::GetWindowTextW(m_roleDescription, description, _countof(description));
                RECT area = {}; ::GetClientRect(m_roleDescription, &area);
                HDC descriptionDc = ::GetDC(m_roleDescription);
                HGDIOBJ oldDescriptionFont = descriptionDc ? ::SelectObject(descriptionDc, font) : NULL;
                SIZE measured = {}; const bool measuredOk = descriptionDc && description[0] &&
                    ::GetTextExtentPoint32W(descriptionDc, description, static_cast<int>(wcslen(description)), &measured);
                if(oldDescriptionFont) ::SelectObject(descriptionDc, oldDescriptionFont);
                if(descriptionDc) ::ReleaseDC(m_roleDescription, descriptionDc);
                fits = measuredOk && measured.cx <= area.right && measured.cy <= area.bottom && fits;
            }
            ::SendMessageW(m_hWnd, kPreviewSelect, previousRole, 0);
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteDpiWidth", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(frame.right - frame.left)));
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteDpiHeight", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(frame.bottom - frame.top)));
            ::RemovePropW(m_page.m_hWnd, L"FBE.PaletteDpiControl");
            for(const auto& item : fonts) if(PreviewControlShown(item.first)) {
                RECT bounds = {}; ::GetWindowRect(item.first, &bounds);
                ::MapWindowPoints(NULL, m_hWnd, reinterpret_cast<POINT*>(&bounds), 2);
                if(bounds.left < 0 || bounds.top < 0 || bounds.right > client.right || bounds.bottom > client.bottom)
                    ::SetPropW(m_page.m_hWnd, L"FBE.PaletteDpiControl", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(::GetDlgCtrlID(item.first))));
                fits = bounds.left >= 0 && bounds.top >= 0 && bounds.right <= client.right && bounds.bottom <= client.bottom && fits;
                if(item.first == m_paneDividers[0] || item.first == m_paneDividers[1]) continue;
                wchar_t kind[32] = {}; ::GetClassNameW(item.first, kind, _countof(kind));
                const bool button = _wcsicmp(kind, L"Button") == 0, label = _wcsicmp(kind, L"Static") == 0;
                const int length = ::GetWindowTextLengthW(item.first);
                if((button || label) && length > 0) {
                    CString text; ::GetWindowTextW(item.first, text.GetBuffer(length + 1), length + 1); text.ReleaseBuffer();
                    HDC dc = ::GetDC(item.first); HGDIOBJ oldFont = dc ? ::SelectObject(dc, font) : NULL;
                    RECT measured = {0, 0, max(1, static_cast<int>(bounds.right - bounds.left)), 0};
                    const bool contrastLabel = ::GetDlgCtrlID(item.first) == IDC_PALETTE_CONTRAST;
                    const bool wrap = contrastLabel || item.first == m_builtinNote || item.first == m_helpText;
                    if(contrastLabel) text = ContrastLayoutSample();
                    if(dc) ::DrawTextW(dc, text, text.GetLength(), &measured, DT_CALCRECT | (wrap ? DT_WORDBREAK : DT_SINGLELINE));
                    if(oldFont) ::SelectObject(dc, oldFont); if(dc) ::ReleaseDC(item.first, dc);
                    const int inset = button ? UiMetrics::ScaleForDpi(12, dpi) : 0;
                    const bool textFits = measured.right + inset <= bounds.right - bounds.left && measured.bottom <= bounds.bottom - bounds.top;
                    if(!textFits) {
                        ::SetPropW(m_page.m_hWnd, L"FBE.PaletteDpiControl", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(::GetDlgCtrlID(item.first))));
                        ::SetPropW(m_page.m_hWnd, L"FBE.PaletteDpiTextWidth", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(measured.right + inset)));
                        ::SetPropW(m_page.m_hWnd, L"FBE.PaletteDpiTextHeight", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(measured.bottom)));
                        ::SetPropW(m_page.m_hWnd, L"FBE.PaletteDpiBoxWidth", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(bounds.right - bounds.left)));
                        ::SetPropW(m_page.m_hWnd, L"FBE.PaletteDpiBoxHeight", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(bounds.bottom - bounds.top)));
                    }
                    fits = textFits && fits;
                }
            }
            ::SendMessageW(m_hWnd, WM_SETFONT, reinterpret_cast<WPARAM>(dialogFont), FALSE);
            for(const auto& item : fonts) ::SendMessageW(item.first, WM_SETFONT, reinterpret_cast<WPARAM>(item.second), FALSE);
            ::DeleteObject(font);
            if(!fits) { valid = false; failedDpi = dpi; break; }
        }
        m_testWorkArea = previousWorkArea;
        m_testLayoutDpi = 0; m_minTrack = {};
        ::SetWindowPos(m_hWnd, NULL, original.left, original.top, original.right - original.left, original.bottom - original.top, SWP_NOZORDER | SWP_NOACTIVATE);
        FitLocalizedLayout(true);
        ::SetPropW(m_page.m_hWnd, L"FBE.PaletteDpiFailure", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(failedDpi)));
        ::SetPropW(m_page.m_hWnd, L"FBE.PaletteDpiWorkWidth", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(workWidth)));
        return valid;
    }
    static bool CapturePaletteWindow(HWND window, const CString& path, bool requireContent = false)
    {
        RECT frame = {};
        if(!::GetWindowRect(window, &frame)) return false;
        CImage image;
        if(!image.Create(frame.right - frame.left, frame.bottom - frame.top, 32)) return false;
        HDC dc = image.GetDC();
        // Ask the compositor for the complete window where supported.
        constexpr UINT renderFullContent = 2;
        bool painted = dc && (::PrintWindow(window, dc, renderFullContent) || ::PrintWindow(window, dc, 0));
        if(dc && requireContent) {
            const int width = image.GetWidth(), height = image.GetHeight();
            const auto hasContent = [&]() {
                const COLORREF background = ::GetPixel(dc, 0, 0);
                for(int y = 0; y < height; y += 8)
                    for(int x = 0; x < width; x += 8)
                        if(::GetPixel(dc, x, y) != background) return true;
                return false;
            };
            painted = painted && hasContent();
            if(!painted) {
                // Private window stations may have no compositor surface.
                // Ask the dialog and its controls to render into the same DC.
                ::PatBlt(dc, 0, 0, width, height, BLACKNESS);
                ::SendMessageW(window, WM_PRINT, reinterpret_cast<WPARAM>(dc),
                    PRF_NONCLIENT | PRF_CLIENT | PRF_ERASEBKGND | PRF_CHILDREN);
                painted = hasContent();
            }
        }
        if(dc) image.ReleaseDC();
        return painted && SUCCEEDED(image.Save(path));
    }

    bool CapturePreviewTip(const CString& path, COLORREF swatch) const
    {
        RECT frame = {};
        if(!::IsWindowVisible(m_previewTip) || !::GetWindowRect(m_previewTip, &frame)) return false;
        const int width = frame.right - frame.left, height = frame.bottom - frame.top;
        if(width <= 0 || height <= 0) return false;
        CImage image;
        if(!image.Create(width, height, 24)) return false;
        HDC dc = image.GetDC();
        if(!dc) return false;
        const auto containsContent = [&]() {
            unsigned samplePixels = 0, textPixels = 0;
            const auto ink = static_cast<COLORREF>(::SendMessageW(m_previewTip, TTM_GETTIPTEXTCOLOR, 0, 0));
            for(int y = 4; y < height - 4; ++y) {
                for(int x = 4; x < width - 4; ++x) {
                    const auto pixel = ::GetPixel(dc, x, y);
                    if(x < width / 4 && y < height / 2 && pixel == swatch) ++samplePixels;
                    if(x > width / 4 && pixel != CLR_INVALID &&
                        std::abs(GetRValue(pixel) - GetRValue(ink)) < 45 &&
                        std::abs(GetGValue(pixel) - GetGValue(ink)) < 45 &&
                        std::abs(GetBValue(pixel) - GetBValue(ink)) < 45) ++textPixels;
                }
            }
            return samplePixels >= 9 && textPixels >= 12;
        };
        bool captured = ::PrintWindow(m_previewTip, dc, 0) && containsContent();
        if(!captured) {
            // Some themed tooltip windows omit their frame or title in WM_PRINT.
            ::SetWindowPos(m_previewTip, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            ::RedrawWindow(m_previewTip, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW);
            ::GdiFlush();
            HDC desktop = ::GetDC(nullptr);
            if(desktop) {
                captured = ::BitBlt(dc, 0, 0, width, height, desktop, frame.left, frame.top, SRCCOPY | CAPTUREBLT) && containsContent();
                ::ReleaseDC(nullptr, desktop);
            }
        }
        image.ReleaseDC();
        return captured && SUCCEEDED(image.Save(path));
    }

    struct PreviewMenuCapture {
        CString path;
        bool captured = false;
        int attempts = 0;
    };

    static BOOL CALLBACK FindPreviewPopup(HWND window, LPARAM value)
    {
        wchar_t className[16] = {};
        ::GetClassNameW(window, className, _countof(className));
        if(!::IsWindowVisible(window) || wcscmp(className, L"#32768") != 0) return TRUE;
        auto& request = *reinterpret_cast<PreviewMenuCapture*>(value);
        request.captured = CapturePaletteWindow(window, request.path);
        return !request.captured;
    }

    static void CALLBACK CapturePreviewPopup(HWND owner, UINT, UINT_PTR timer, DWORD)
    {
        auto* request = reinterpret_cast<PreviewMenuCapture*>(::GetPropW(owner, L"FBE.PreviewMenuCapture"));
        if(!request) { ::KillTimer(owner, timer); return; }
        ::EnumThreadWindows(::GetCurrentThreadId(), FindPreviewPopup, reinterpret_cast<LPARAM>(request));
        if(request->captured || ++request->attempts >= 10) {
            ::KillTimer(owner, timer);
            ::EndMenu();
        }
    }

    bool CapturePaletteExamples(const CString& directory)
    {
        const int index = m_page.m_acceptedPaletteIndex - INTERFACE_PALETTE_COUNT;
        if(index < 0 || index >= static_cast<int>(m_page.m_customPalettes.size())) return false;
        const auto originalPalettes = m_page.m_customPalettes, originalPending = m_page.m_pendingPalettes;
        const bool originalChanged = m_page.m_paletteChanged;
        const int originalThemeIndex = m_page.m_acceptedThemeIndex;
        const InterfaceTheme activeTheme = ThemeManager::GetSelectedTheme();
        const InterfacePalette activePalette = ThemeManager::GetNamedPalette();
        ThemeManager::CustomPalette activeCustom;
        const bool hadCustom = ThemeManager::GetCustomPalette(activeCustom);
        auto capture = [&](LPCWSTR name) {
            ::RedrawWindow(m_hWnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
            return CapturePaletteWindow(m_hWnd, directory + L"\\" + name);
        };
        auto selectRole = [&](ThemeColorRole role) { ::SendMessageW(m_hWnd, kPreviewSelect, role, 0); };
        ThemeManager::CustomPalette draft = originalPalettes[index];
        bool ok = ThemeManager::CopyNamedPaletteColors(INTERFACE_PALETTE_CATPPUCCIN_MOCHA, draft);
        draft.name = L"Catppuccin Mocha";
        m_page.m_customPalettes[index] = draft; m_page.m_acceptedThemeIndex = INTERFACE_THEME_DARK;
        ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK); ok = ThemeManager::SetCustomPalette(draft) && ok;
        ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId()); Refresh();
        SetDlgItemText(IDC_PALETTE_CURRENT, L"Catppuccin Mocha");
        selectRole(THEME_COLOR_CONTROL); ok = capture(L"mocha-control.bmp") && ok;
        selectRole(THEME_COLOR_TEXT); ok = capture(L"mocha-text.bmp") && ok;
        selectRole(THEME_COLOR_SELECTION_BACKGROUND); ok = capture(L"mocha-selection.bmp") && ok;
        draft = originalPalettes[index];
        ok = ThemeManager::CopyNamedPaletteColors(INTERFACE_PALETTE_SOLARIZED_LIGHT, draft) && ok;
        draft.name = L"Solarized Light";
        m_page.m_customPalettes[index] = draft; m_page.m_acceptedThemeIndex = INTERFACE_THEME_LIGHT;
        ThemeManager::SetSelectedTheme(INTERFACE_THEME_LIGHT); ok = ThemeManager::SetCustomPalette(draft) && ok;
        ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId()); Refresh();
        SetDlgItemText(IDC_PALETTE_CURRENT, L"Solarized Light");
        selectRole(THEME_COLOR_CONTROL); ok = capture(L"solarized-control.bmp") && ok;
        draft = originalPalettes[index]; draft.name = L"Sepia"; draft.base = ThemeManager::CustomPaletteBase::Sepia;
        for(int role = 0; role < THEME_COLOR_COUNT; ++role) draft.present[role] = false;
        m_page.m_customPalettes[index] = draft; m_page.m_acceptedThemeIndex = INTERFACE_THEME_LIGHT;
        ThemeManager::SetSelectedTheme(INTERFACE_THEME_LIGHT); ok = ThemeManager::SetCustomPalette(draft) && ok;
        ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId()); Refresh(); SetDlgItemText(IDC_PALETTE_CURRENT, L"Sepia");
        selectRole(THEME_COLOR_CONTROL); ::SetWindowTextW(m_hex, L"#D8C9AF");
        ok = capture(L"sepia-custom.bmp") && ok;
        ::SetWindowTextW(m_hex, L"#A0C8D0"); ok = capture(L"sepia-hex.bmp") && ok;
        BOOL handled = FALSE; OnAction(BN_CLICKED, IDC_PALETTE_RESET_COLOR, GetDlgItem(IDC_PALETTE_RESET_COLOR), handled);
        SetDlgItemText(IDC_PALETTE_CURRENT, L"Sepia");
        ok = capture(L"sepia-reset.bmp") && ok;
        // Candidate comparisons use the real manager controls and the editor's
        // preview before any candidate is added to the built-in catalogue.
        struct Candidate { LPCWSTR name; LPCWSTR file; bool dark; COLORREF colors[THEME_COLOR_COUNT]; };
        const Candidate candidates[] = {
            { L"Forest", L"candidate-forest.bmp", true, { RGB(19,38,31), RGB(29,55,43), RGB(229,241,228), RGB(92,151,120), RGB(65,103,80), RGB(195,220,199), RGB(158,184,164), RGB(54,102,75), RGB(255,255,255), RGB(40,73,55), RGB(54,102,75), RGB(144,210,168), RGB(144,210,168), RGB(255,162,157), RGB(255,209,122), RGB(160,224,164) } },
            { L"Plum", L"candidate-plum.bmp", true, { RGB(48,28,42), RGB(68,39,56), RGB(248,232,239), RGB(171,111,143), RGB(112,69,91), RGB(224,194,210), RGB(205,172,190), RGB(112,52,77), RGB(255,255,255), RGB(86,48,68), RGB(112,52,77), RGB(244,166,197), RGB(244,166,197), RGB(255,167,170), RGB(255,211,147), RGB(178,224,174) } },
            { L"Turquoise", L"candidate-turquoise.bmp", false, { RGB(230,247,245), RGB(207,233,229), RGB(20,65,66), RGB(40,119,116), RGB(145,196,190), RGB(44,89,88), RGB(75,121,119), RGB(31,105,103), RGB(255,255,255), RGB(187,222,217), RGB(158,205,198), RGB(0,95,94), RGB(0,95,94), RGB(154,34,52), RGB(122,68,0), RGB(17,102,64) } }
        };
        for(const Candidate& candidate : candidates) {
            draft = originalPalettes[index]; draft.name = candidate.name;
            draft.base = candidate.dark ? ThemeManager::CustomPaletteBase::Dark : ThemeManager::CustomPaletteBase::Light;
            for(int role = 0; role < THEME_COLOR_COUNT; ++role) { draft.present[role] = true; draft.colors[role] = candidate.colors[role]; }
            m_page.m_customPalettes[index] = draft; m_page.m_acceptedThemeIndex = candidate.dark ? INTERFACE_THEME_DARK : INTERFACE_THEME_LIGHT;
            ThemeManager::SetSelectedTheme(static_cast<InterfaceTheme>(m_page.m_acceptedThemeIndex));
            ok = ThemeManager::SetCustomPalette(draft) && ok; ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId()); Refresh();
            SetDlgItemText(IDC_PALETTE_CURRENT, candidate.name); selectRole(THEME_COLOR_CONTROL); ok = capture(candidate.file) && ok;
        }
        const LPCWSTR previewFiles[] = {L"interface.png", L"control-states.png", L"messages.png", L"all-colours.png",
            L"basic-colours.png", L"dialogs.png", L"description.png", L"search.png", L"body.png", L"xml.png"};
        const LPCWSTR contentFiles[] = {L"main-preview-content.png", nullptr, nullptr, nullptr, nullptr,
            L"dialog-preview-content.png", L"description-preview-content.png", L"search-preview-content.png",
            L"body-preview-content.png", L"xml-preview-content.png"};
        static_assert(_countof(contentFiles) == PreviewViewCount, "Each preview has a capture slot");
        for(int mode = 0; mode < static_cast<int>(_countof(previewFiles)); ++mode) {
            ::SendMessageW(m_previewMode, CB_SETCURSEL, mode, 0);
            OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
            ok = capture(previewFiles[mode]) && ok;
            if(contentFiles[mode]) {
                RECT canvas = {};
                HWND content = mode == Xml ? m_xmlSample.Editor().Handle() : m_preview;
                ::GetClientRect(content, &canvas);
                CImage image;
                if(image.Create(canvas.right, canvas.bottom, 24)) {
                    HDC dc = image.GetDC();
                    if(dc) {
                        if(mode == Xml)
                            ::SendMessageW(content, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
                        else PaintPreview(dc);
                        image.ReleaseDC();
                        ok = SUCCEEDED(image.Save(directory + L"\\" + contentFiles[mode])) && ok;
                    }
                }
            }
        }
        ::SendMessageW(m_previewMode, CB_SETCURSEL, 0, 0);
        OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
        const bool restoredAfterCapture = !IsZoomed();
        if(restoredAfterCapture) ShowWindow(SW_MAXIMIZE);
        if(m_rolesBesidePreview) {
            PaletteDetails::Values values = {L"Turquoise Light", L"FBE Next", L"Светлая схема\r\nОбразец многострочного описания"};
            values.Show(m_hWnd, false);
            ok = capture(L"wide-designer.png") && ok;
            RefreshThemeDetails(true);
        }
        if(restoredAfterCapture) ShowWindow(SW_RESTORE);
        const auto captureMenu = [&](POINT screen, LPCWSTR name) {
            PreviewMenuCapture menu = {directory + L"\\" + name};
            if(::SetPropW(m_hWnd, L"FBE.PreviewMenuCapture", &menu)) {
                constexpr UINT_PTR screenshotTimer = 0x7e99;
                if(::SetTimer(m_hWnd, screenshotTimer, 50, CapturePreviewPopup)) {
                    ShowPreviewRoleMenu(screen);
                    ::KillTimer(m_hWnd, screenshotTimer);
                }
                ::RemovePropW(m_hWnd, L"FBE.PreviewMenuCapture");
            }
            return menu.captured;
        };
        RECT canvas = {};
        ::GetClientRect(m_preview, &canvas);
        const auto parts = CurrentPreviewParts();
        POINT point = {MulDiv(canvas.right, 100, 1000), MulDiv(canvas.bottom, 350, 600)};
        const int hit = PreviewHitTest(point, parts);
        if(hit >= 0) {
            ::ClientToScreen(m_preview, &point);
            COLORREF colors[THEME_COLOR_COUNT] = {};
            PreviewColors(colors);
            auto tipPart = parts[hit];
            tipPart.role = tipPart.background;
            if(ShowPreviewTip(point, tipPart))
                CapturePreviewTip(directory + L"\\hover-tooltip.png", PreviewRoleColor(tipPart.role, colors));
            ClearPreviewHover();
            captureMenu(point, L"role-menu.png");
        }
        ::SendMessageW(m_previewMode, CB_SETCURSEL, Dialogs, 0);
        OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
        ::GetClientRect(m_preview, &canvas);
        POINT field = {MulDiv(canvas.right, 500, 1000), MulDiv(canvas.bottom, 190, 600)};
        ::ClientToScreen(m_preview, &field);
        captureMenu(field, L"field-role-menu.png");
        ::SendMessageW(m_previewMode, CB_SETCURSEL, MainWindow, 0);
        OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
        if(ThemeManager::IsDarkModeSupported()) {
            const int accepted = m_page.m_acceptedPaletteIndex;
            const int selected = m_page.m_interfacePalette.GetCurSel();
            const bool maximize = !IsZoomed();
            if(maximize) ShowWindow(SW_MAXIMIZE);
            m_page.m_acceptedThemeIndex = INTERFACE_THEME_DARK;
            ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK);
            for(InterfacePalette named : {INTERFACE_PALETTE_TOKYO_NIGHT, INTERFACE_PALETTE_TOKYO_NIGHT_STORM, INTERFACE_PALETTE_NORD}) {
                const int row = CSettingsGeneralPage::RowForPalette(named);
                m_page.m_acceptedPaletteIndex = row;
                m_page.m_interfacePalette.SetCurSel(row);
                ok = ThemeManager::SetNamedPalette(named) && ok;
                ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
                Refresh();
                const CString filename = CString(ThemeManager::NamedPaletteId(named)) + L".png";
                ok = capture(filename) && ok;
            }
            m_page.m_acceptedPaletteIndex = accepted;
            m_page.m_interfacePalette.SetCurSel(selected);
            if(maximize) ShowWindow(SW_RESTORE);
        }
        m_page.m_customPalettes = originalPalettes; m_page.m_pendingPalettes = originalPending;
        m_page.m_paletteChanged = originalChanged; m_page.m_acceptedThemeIndex = originalThemeIndex;
        ThemeManager::SetSelectedTheme(activeTheme);
        if(hadCustom) ThemeManager::SetCustomPalette(activeCustom); else ThemeManager::SetNamedPalette(activePalette);
        ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId()); Refresh();
        return ok;
    }
    bool CaptureDesignerPreview(const CString& path)
    {
        RECT area = {};
        ::GetClientRect(m_preview, &area);
        CImage image;
        if(!image.Create(area.right, area.bottom, 24)) return false;
        HDC dc = image.GetDC();
        if(!dc) return false;
        ::SendMessageW(m_preview, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
        HWND child = nullptr;
        if(PreviewMode() == Xml && m_xmlSample.Editor().IsWindow())
            child = m_xmlSample.Editor().Handle();
        else if((PreviewMode() == Body || PreviewMode() == Description) && m_bodyScrollBar &&
            (::GetWindowLongPtrW(m_bodyScrollBar, GWL_STYLE) & WS_VISIBLE))
            child = m_bodyScrollBar;
        if(child) {
            POINT offset = {};
            ::MapWindowPoints(child, m_preview, &offset, 1);
            RECT content = {};
            ::GetClientRect(child, &content);
            const int saved = ::SaveDC(dc);
            ::SetViewportOrgEx(dc, offset.x, offset.y, nullptr);
            ::IntersectClipRect(dc, 0, 0, content.right, content.bottom);
            ::SendMessageW(child, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
            ::RestoreDC(dc, saved);
        }
        image.ReleaseDC();
        return SUCCEEDED(image.Save(path));
    }

    bool VerifyDirectDesignerEntry()
    {
        if(!m_preview || SelectedThemeRow() != m_startAccepted ||
            TabCtrl_GetItemCount(m_previewTabs) != static_cast<int>(_countof(kPreviewViews)))
            return false;
        COLORREF palette[THEME_COLOR_COUNT] = {};
        const bool dark = PreviewColors(palette);
        const auto body = BodySampleColors();
        const auto draft = BodyPreviewOverrides();
        const bool bodiesAutomatic = draft.foreground == CLR_DEFAULT && draft.background == CLR_DEFAULT &&
            !m_page.m_editorPage && _Settings.GetEditorBackgroundKind() != L"builtin";
        const bool xmlAutomatic = !m_page.m_sourcePage &&
            XmlSourceThemes::GetPaletteForThemeId(_Settings.GetXmlSrcThemeId()) == XML_SRC_COLOR_PALETTE_SYSTEM &&
            _Settings.GetComplexAppearanceId(ComplexAppearanceComponent::Xml).IsEmpty() &&
            !_Settings.HasXmlSrcCustomColor(XML_SRC_COLOR_BACKGROUND);
        const bool automaticColorsMatch = ThemeManager::IsHighContrast() ||
            ((!bodiesAutomatic || !dark || (body.foreground == palette[THEME_COLOR_TEXT] && body.background == palette[THEME_COLOR_WINDOW])) &&
            (!xmlAutomatic || m_xmlConfig.colors[SourceEditorColorEditorBackground] == CSettings::GetXmlSrcThemeColor(
                dark ? XML_SRC_COLOR_PALETTE_FBE_DARK : XML_SRC_COLOR_PALETTE_FBE_LIGHT, XML_SRC_STYLE_EDITOR_BACKGROUND)));
        if(!automaticColorsMatch) TraceThemeDesignerTest(24, "automatic-editor-colors");
        RECT original = {};
        WINDOWPLACEMENT placement = {sizeof(placement)};
        MONITORINFO monitor = {sizeof(monitor)};
        if(!GetWindowPlacement(&placement) ||
            !::GetMonitorInfoW(::MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST), &monitor))
            return false;
        if(IsZoomed()) ShowWindow(SW_RESTORE);
        GetWindowRect(&original);
        const auto track = m_minTrack;
        const int roomWidth = monitor.rcWork.right - monitor.rcWork.left;
        const int roomHeight = monitor.rcWork.bottom - monitor.rcWork.top;
        const auto before = PreviewFrameAt(1000, 700);
        wchar_t directory[MAX_PATH] = {};
        const DWORD length = ::GetEnvironmentVariableW(L"FBE_NEXT_PALETTE_EXAMPLES_DIR", directory, _countof(directory));
        const bool capture = length > 0 && length < _countof(directory);
        const auto screenshot = [&](LPCWSTR name) {
            if(!capture) return;
            if(!CapturePaletteWindow(m_hWnd, CString(directory) + L"\\" + name, true))
                TraceThemeDesignerTest(24, "full-window-capture-unavailable");
        };
        const auto resizeFrame = [&](int frameIndex) {
            const int position = frameIndex <= 3 ? frameIndex : 6 - frameIndex;
            const int width = min(roomWidth, max(track.cx, original.right - original.left) + position * roomWidth / 12);
            const int height = min(roomHeight, max(track.cy, original.bottom - original.top) + position * roomHeight / 12);
            ::SetWindowPos(m_hWnd, nullptr, monitor.rcWork.left, monitor.rcWork.top, width, height,
                SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
            ::UpdateWindow(m_preview);
        };
        // Measure repeat resizes after native controls have populated their
        // drawing caches. Capture DIBs separately from the resource count.
        for(int frameIndex = 0; frameIndex < 7; ++frameIndex) resizeFrame(frameIndex);
        const DWORD gdi = ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
        const DWORD user = ::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS);
        bool valid = true;
        LONG buttonHeight = 0;
        for(int frameIndex = 0; frameIndex < 7; ++frameIndex) {
            resizeFrame(frameIndex);
            RECT client = {};
            ::GetClientRect(m_preview, &client);
            const auto frame = PreviewFrameAt(client.right, client.bottom);
            const auto parts = CurrentPreviewParts();
            const POINT hitPoint = {frame.title.right / 2, frame.title.bottom / 2};
            const int hit = PreviewHitTest(hitPoint, parts);
            const auto button = std::find_if(parts.begin(), parts.end(), [](const PreviewPart& part) {
                return part.element == 6 && part.role == THEME_COLOR_BORDER;
            });
            const LONG height = button != parts.end() ? button->rect.bottom - button->rect.top : 0;
            if(frameIndex == 0) buttonHeight = height;
            valid = valid && height > 0 && height == buttonHeight && frame.title.bottom == before.title.bottom && frame.menu.bottom == before.menu.bottom &&
                frame.commands.bottom == before.commands.bottom && frame.scripts.bottom == before.scripts.bottom &&
                frame.status.bottom == client.bottom && frame.work.bottom > frame.work.top &&
                hit >= 0 && parts[hit].role == THEME_COLOR_CONTROL;
        }
        const bool resourcesStable = ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS) <= gdi + 2 &&
            ::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS) <= user + 2;
        if(!resourcesStable) TraceThemeDesignerTest(24, "resize-resource-count");
        if(capture) {
            for(int frameIndex = 0; frameIndex < 7; ++frameIndex) {
                resizeFrame(frameIndex);
                CString filename;
                filename.Format(L"resize-%02d.png", frameIndex);
                valid = CaptureDesignerPreview(CString(directory) + L"\\" + filename) && valid;
            }
        }
        ShowWindow(SW_MAXIMIZE);
        RECT maximized = {};
        ::GetClientRect(m_preview, &maximized);
        const auto maximizedFrame = PreviewFrameAt(maximized.right, maximized.bottom);
        if(capture && m_attributePreviewRows.empty()) TraceThemeDesignerTest(24, "no-attribute-bands");
        valid = maximizedFrame.attributeCount == m_attributePreviewRows.size() && valid;
        screenshot(L"designer-maximized.png");
        const LPCWSTR previews[] = {L"preview-description.png", L"preview-body.png", L"preview-xml.png"};
        for(int tab = 0; tab < static_cast<int>(_countof(kPreviewViews)); ++tab) {
            TabCtrl_SetCurSel(m_previewTabs, tab);
            BOOL handled = FALSE;
            OnPreviewTabChanged(0, nullptr, handled);
            RECT client = {};
            ::GetClientRect(m_preview, &client);
            const auto view = kPreviewViews[tab];
            const auto frame = PreviewFrameAt(client.right, client.bottom, view);
            const bool expectedTree = _Settings.ViewDocumentTree() &&
                (view == Body || (view == Description && _Settings.ShowTreeInDescription()));
            valid = PreviewMode() == view && (frame.work.left > 0) == expectedTree && valid;
            if(capture) valid = CaptureDesignerPreview(CString(directory) + L"\\" + previews[tab]) && valid;
        }
        TabCtrl_SetCurSel(m_previewTabs, 0);
        BOOL handled = FALSE;
        OnPreviewTabChanged(0, nullptr, handled);
        ShowWindow(SW_RESTORE);
        ::SetWindowPos(m_hWnd, nullptr, original.left, original.top, original.right - original.left,
            original.bottom - original.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
        screenshot(L"designer-restored.png");
        SetWindowPlacement(&placement);
        return valid && resourcesStable && automaticColorsMatch;
    }

    LRESULT OnTimer(UINT, WPARAM id, LPARAM, BOOL&)
    {
        if(id != 0x504D) return 0;
        KillTimer(id);
        const ULONG_PTR mode = reinterpret_cast<ULONG_PTR>(::GetPropW(m_page.m_hWnd, L"FBE.PaletteManagerTest"));
        if(mode == 25) {
            BOOL handled = FALSE;
            const size_t complexCount = m_page.m_complexThemes.size();
            const auto selectNewType = [&](int type) {
                if(!::SetPropW(m_page.m_hWnd, L"FBE.PaletteNewTestChoice",
                    reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(type)))) return false;
                OnNewTheme(BN_CLICKED, kNewThemeId, m_newTheme, handled);
                ::RemovePropW(m_page.m_hWnd, L"FBE.PaletteNewTestChoice");
                return true;
            };
            const bool interfaceChosen = selectNewType(1001);
            const auto* palette = CurrentCustomPalette();
            const bool interfaceCreated = interfaceChosen && palette && palette->name == L"UX interface creation test" &&
                std::none_of(std::begin(palette->present), std::end(palette->present), [](bool present) { return present; }) &&
                m_page.m_complexThemes.size() == complexCount;
            const bool complexChosen = selectNewType(1002);
            const auto* complex = CurrentComplexTheme();
            const bool complexCreated = complexChosen && complex && complex->name == L"UX complex creation test" &&
                m_page.m_complexThemes.size() == complexCount + 1;
            const UINT_PTR audit = (interfaceCreated ? 1U : 0U) | (complexCreated ? 2U : 0U);
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteNewThemeAudit", reinterpret_cast<HANDLE>(audit));
            return CloseManager(IDCANCEL);
        }
        if(mode == 24) {
            const bool valid = VerifyDirectDesignerEntry();
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteDirectEntryResult", reinterpret_cast<HANDLE>(valid ? 1 : 2));
            return CloseManager(IDCANCEL);
        }
        if(mode == 23) {
            TraceThemeDesignerTest(mode, "preview-start");
            ::SendMessageW(m_previewMode, CB_SETCURSEL, 1, 0);
            ::SendMessageW(m_hWnd, WM_COMMAND, MAKEWPARAM(kPreviewModeId, CBN_SELCHANGE), reinterpret_cast<LPARAM>(m_previewMode));
            RECT area = {};
            ::GetClientRect(m_preview, &area);
            CImage image;
            HDC dc = image.Create(area.right, area.bottom, 24) ? image.GetDC() : nullptr;
            if(dc) {
                PaintPreview(dc);
                image.ReleaseDC();
            }
            const bool valid = dc && ::SendMessageW(m_previewMode, CB_GETCURSEL, 0, 0) == 1;
            TraceThemeDesignerTest(mode, "preview-ready");
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(valid ? 1 : 2));
            PostMessage(WM_COMMAND, MAKEWPARAM(IDCANCEL, BN_CLICKED), 0);
            return 0;
        }
        const bool editable = ::IsWindowEnabled(GetDlgItem(IDC_PALETTE_CHOOSE_COLOR)) != FALSE;
        if(mode == 21) {
            const auto draft = std::find_if(m_page.m_complexThemes.cbegin(), m_page.m_complexThemes.cend(),
                [](const ComplexThemes::Theme& theme) { return theme.id == L"import-test"; });
            bool valid = draft != m_page.m_complexThemes.cend();
            UINT_PTR automaticAudit = 0;
            if(valid) {
                SelectTheme(m_page.m_interfacePalette.GetCount() + static_cast<int>(draft - m_page.m_complexThemes.cbegin()));
                SelectComplexAppearance(ComplexThemes::Appearance::Light);
                auto* variant = EditableComplexVariant();
                if(!variant || !variant->interfaceColors) {
                    ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(2));
                    return CloseManager(IDCANCEL);
                }
                const bool highContrast = ThemeManager::IsHighContrast();
                const auto stage = [&](ThemeColorRole role, COLORREF value) {
                    if(!highContrast) return StageSelectedColor(role, value);
                    (*variant->interfaceColors)[role] = value == CLR_DEFAULT ? std::nullopt : std::optional<COLORREF>(value);
                    return true;
                };
                const auto marker = ThemeManager::AutomaticPaletteColor;
                const auto manual = RGB(0xc3, 0xd5, 0xe7);
                if(stage(THEME_COLOR_TEXT, RGB(0x10, 0x10, 0x10)) &&
                    stage(THEME_COLOR_CONTROL, RGB(0xed, 0xed, 0xed)) &&
                    stage(THEME_COLOR_ACCENT, RGB(0x29, 0x4a, 0xa2)) &&
                    stage(THEME_COLOR_PRESSED, manual) && stage(THEME_COLOR_HOVER, marker)) automaticAudit |= 1U;
                COLORREF before[THEME_COLOR_COUNT] = {}, after[THEME_COLOR_COUNT] = {};
                PreviewColors(before);
                const auto semanticBefore = ThemeDesignerCode::Complex(*CurrentComplexTheme());
                stage(THEME_COLOR_ACCENT, RGB(0xb5, 0x2d, 0x38));
                PreviewColors(after);
                const auto semanticAfter = ThemeDesignerCode::Complex(*CurrentComplexTheme());
                if(highContrast ? before[THEME_COLOR_HOVER] == ::GetSysColor(COLOR_HIGHLIGHT) :
                    (before[THEME_COLOR_HOVER] != after[THEME_COLOR_HOVER] && after[THEME_COLOR_PRESSED] == manual &&
                        !EditorBackgrounds::HasLowTextContrast(after[THEME_COLOR_TEXT], after[THEME_COLOR_HOVER])))
                    automaticAudit |= 2U;
                const auto difference = ThemeDesignerCode::Compare(semanticAfter.parameters, semanticBefore.parameters);
                if(semanticAfter.verified && semanticAfter.json.find(L"\"hover\": \"automatic\"") != std::wstring::npos &&
                    (highContrast || difference.text.find(L"light.interface.hover") != std::wstring::npos))
                    automaticAudit |= 4U;
                if(stage(THEME_COLOR_HOVER, manual) && InterfaceOverride(THEME_COLOR_HOVER) == manual &&
                    stage(THEME_COLOR_HOVER, marker) && InterfaceOverride(THEME_COLOR_HOVER) == marker)
                    automaticAudit |= 8U;
                CMenu computed, inherited, unavailable;
                const bool computedChecked = BuildPaletteSourceMenu(THEME_COLOR_HOVER, computed) &&
                    computed.GetMenuState(2, MF_BYCOMMAND) == MF_CHECKED && computed.GetMenuState(1, MF_BYCOMMAND) == 0;
                wchar_t directory[MAX_PATH] = {};
                const DWORD length = ::GetEnvironmentVariableW(L"FBE_NEXT_THEME_CATALOG_CAPTURE_DIR", directory, _countof(directory));
                if(computedChecked && length > 0 && length < _countof(directory)) {
                    constexpr UINT_PTR colourSourceTimer = 71;
                    PreviewMenuCapture request = {CString(directory) + L"/colour-source.png"};
                    ::SetPropW(m_hWnd, L"FBE.PreviewMenuCapture", &request);
                    if(::SetTimer(m_hWnd, colourSourceTimer, 80, CapturePreviewPopup)) {
                        TrackButtonMenu(computed, GetDlgItem(IDC_PALETTE_RESET_COLOR));
                        ::KillTimer(m_hWnd, colourSourceTimer);
                    }
                    ::RemovePropW(m_hWnd, L"FBE.PreviewMenuCapture");
                    if(!request.captured) TraceThemeDesignerTest(21, "colour-source-capture-unavailable");
                }
                const bool inheritedChecked = stage(THEME_COLOR_HOVER, CLR_DEFAULT) &&
                    BuildPaletteSourceMenu(THEME_COLOR_HOVER, inherited) &&
                    inherited.GetMenuState(1, MF_BYCOMMAND) == MF_CHECKED && inherited.GetMenuState(2, MF_BYCOMMAND) == 0;
                if(computedChecked && inheritedChecked && !BuildPaletteSourceMenu(THEME_COLOR_WINDOW, unavailable) &&
                    stage(THEME_COLOR_HOVER, marker)) automaticAudit |= 256U;
                SelectComplexAppearance(ComplexThemes::Appearance::Dark);
                variant = EditableComplexVariant();
                if(variant && variant->interfaceColors && stage(THEME_COLOR_HOVER, marker)) automaticAudit |= 16U;
                SelectComplexAppearance(ComplexThemes::Appearance::System);
                CString error;
                if(ApplyComplexComponents(CComplexThemeComponentsDialog::Interface, error)) automaticAudit |= 32U;
                valid = automaticAudit == 319U;
            }
            ::SetPropW(m_page.m_hWnd, L"FBE.ComplexAutomaticAudit", reinterpret_cast<HANDLE>(automaticAudit));
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(valid ? 1 : 2));
            return CloseManager(valid ? IDOK : IDCANCEL);
        }
        if(mode == 22) {
            UINT_PTR audit = 0;
            USEROBJECTFLAGS station = {};
            if(::GetUserObjectInformationW(::GetProcessWindowStation(), UOI_FLAGS, &station,
                sizeof(station), nullptr) && !(station.dwFlags & WSF_VISIBLE)) {
                audit |= 1U;
                const auto draft = std::find_if(m_page.m_complexThemes.cbegin(), m_page.m_complexThemes.cend(),
                    [](const ComplexThemes::Theme& theme) { return theme.id == L"clipboard-test"; });
                if(draft != m_page.m_complexThemes.cend()) {
                    SelectTheme(m_page.m_interfacePalette.GetCount() + static_cast<int>(draft - m_page.m_complexThemes.cbegin()));
                    TabCtrl_SetCurSel(m_inspectorTabs, CodeTab);
                    BOOL handled = FALSE;
                    OnInspectorTabChanged(kInspectorTabsId, nullptr, handled);
                    const auto& editor = m_codePanel.Editor();
                    const auto length = static_cast<int>(editor.Send(SCI_GETLENGTH));
                    CStringA text;
                    editor.Send(SCI_GETTEXT, length + 1, reinterpret_cast<sptr_t>(text.GetBuffer(length + 1)));
                    text.ReleaseBuffer(length);
                    CString shown(CA2W(text, CP_UTF8));
                    shown.Replace(L"\r\n", L"\n");
                    if(editor.Send(SCI_GETREADONLY)) audit |= 2U;

                    const auto sequence = ::GetClipboardSequenceNumber();
                    GetDlgItem(ThemeDesignerCode::Panel::CopyId).SendMessage(BM_CLICK);
                    CString copied;
                    if(::GetClipboardSequenceNumber() != sequence && ::OpenClipboard(m_hWnd)) {
                        const HGLOBAL data = ::GetClipboardData(CF_UNICODETEXT);
                        const auto* characters = data ? static_cast<const wchar_t*>(::GlobalLock(data)) : nullptr;
                        if(characters) {
                            const auto size = ::GlobalSize(data) / sizeof(wchar_t);
                            const auto* end = wmemchr(characters, L'\0', size);
                            if(end && end - characters <= INT_MAX)
                                copied.SetString(characters, static_cast<int>(end - characters));
                            ::GlobalUnlock(data);
                        }
                        ::CloseClipboard();
                    }
                    CString normalized(copied);
                    normalized.Replace(L"\r\n", L"\n");
                    if(!copied.IsEmpty() && normalized == shown) audit |= 4U;
                    ComplexThemes::Theme parsed;
                    std::wstring detail;
                    if(ComplexThemes::Parse(copied.GetString(), parsed, detail) && parsed.id == draft->id &&
                        parsed.name == draft->name && parsed.author == draft->author && parsed.description == draft->description)
                        audit |= 8U;

                    const CString path = U::GetSettingsDir() + L"theme-code-roundtrip.fbestyle";
                    const CStringA utf8(CW2A(copied, CP_UTF8));
                    CAtlFile file;
                    if(!utf8.IsEmpty() && SUCCEEDED(file.Create(path, GENERIC_WRITE, 0, CREATE_NEW))) {
                        const bool written = SUCCEEDED(file.Write(utf8, static_cast<DWORD>(utf8.GetLength())));
                        file.Close();
                        CString error;
                        if(written && m_page.StageComplexImport(path, error)) {
                            const auto& imported = m_page.m_complexThemes.back();
                            if(imported.id == L"clipboard-test-2" && imported.name == parsed.name + L" (2)" &&
                                imported.author == parsed.author && imported.description == parsed.description &&
                                imported.light && imported.light->body && imported.light->body->text == RGB(0x12, 0x34, 0x56))
                                audit |= 16U;
                        }
                        ::DeleteFileW(path);
                    }
                }
            }
            ::SetPropW(m_page.m_hWnd, L"FBE.ComplexCodeClipboardAudit", reinterpret_cast<HANDLE>(audit));
            return CloseManager(IDCANCEL);
        }
        if(mode == 20) {
            const auto draft = std::find_if(m_page.m_complexThemes.cbegin(), m_page.m_complexThemes.cend(),
                [](const ComplexThemes::Theme& theme) { return theme.id == L"import-test"; });
            bool valid = draft != m_page.m_complexThemes.cend();
            UINT_PTR codeAudit = 0;
            if(valid) {
                SelectTheme(m_page.m_interfacePalette.GetCount() + static_cast<int>(draft - m_page.m_complexThemes.cbegin()));
                TabCtrl_SetCurSel(m_inspectorTabs, CodeTab);
                BOOL handled = FALSE;
                OnInspectorTabChanged(kInspectorTabsId, nullptr, handled);
                const auto& editor = m_codePanel.Editor();
                const auto read = [&]() {
                    CStringA text;
                    const int length = static_cast<int>(editor.Send(SCI_GETLENGTH));
                    editor.Send(SCI_GETTEXT, length + 1, reinterpret_cast<sptr_t>(text.GetBuffer(length + 1)));
                    text.ReleaseBuffer();
                    return text;
                };
                const auto json = read();
                const int format = json.Find("\"format\"");
                if(format >= 0 && editor.Send(SCI_GETSTYLEAT, format + 2) == SCE_JSON_PROPERTYNAME) codeAudit |= 1U;
                if(editor.Send(SCI_GETREADONLY) && editor.Send(SCI_GETMARGINWIDTHN, 0) > 0) codeAudit |= 2U;
                if(GetDlgItem(ThemeDesignerCode::Panel::CopyId).IsWindowEnabled()) codeAudit |= 4U;
                CComboBox reference(GetDlgItem(ThemeDesignerCode::Panel::ReferenceId));
                const int alternate = reference.FindStringExact(-1, L"Import test (2)");
                wchar_t directory[MAX_PATH] = {};
                const DWORD length = ::GetEnvironmentVariableW(L"FBE_NEXT_PALETTE_EXAMPLES_DIR", directory, _countof(directory));
                const bool capture = length > 0 && length < _countof(directory);
                ThemeManager::CustomPalette activeCustom;
                const bool hadCustom = ThemeManager::GetCustomPalette(activeCustom);
                const auto named = ThemeManager::GetNamedPalette();
                if(capture) {
                    ThemeManager::SetNamedPalette(INTERFACE_PALETTE_CATPPUCCIN_LATTE);
                    ThemeManager::ApplyToWindow(m_hWnd);
                    ShowWindow(SW_MAXIMIZE);
                    FitLocalizedLayout(false);
                    m_codePanel.Render();
                    valid = CapturePaletteWindow(m_hWnd, CString(directory) + L"\\theme-code.png") && valid;
                }
                if(alternate > 0) {
                    reference.SetCurSel(alternate);
                    OnCodeComparison(CBN_SELCHANGE, ThemeDesignerCode::Panel::ReferenceId, reference, handled);
                    const auto changes = read();
                    if(changes.Find("light.fonts.bodySize") >= 0 &&
                        (ThemeManager::IsHighContrast() || changes.Find("dark.interface.window") >= 0)) codeAudit |= 8U;
                    m_codePanel.MoveDifference(1);
                    const auto next = editor.Send(SCI_GETCURRENTPOS);
                    m_codePanel.MoveDifference(-1);
                    if(next > 0 && editor.Send(SCI_GETCURRENTPOS) < next) codeAudit |= 16U;
                    if(capture) valid = CapturePaletteWindow(m_hWnd, CString(directory) + L"\\theme-comparison.png") && valid;
                }
                if(capture) {
                    if(hadCustom) ThemeManager::SetCustomPalette(activeCustom);
                    else ThemeManager::SetNamedPalette(named);
                    ThemeManager::ApplyToWindow(m_hWnd);
                }
                const ThemeDesignerCode::Parameters active = {{L"light.body.background", L"automatic"}, {L"dark.fonts.size", L"12"}};
                const ThemeDesignerCode::Parameters base = {{L"light.body.background", L"#112233"}, {L"light.body.text", L"#FFEEDD"}};
                const auto diff = ThemeDesignerCode::Compare(active, base);
                if(diff.added == 1 && diff.removed == 1 && diff.changed == 1 && diff.text.find(L"automatic") != std::wstring::npos)
                    codeAudit |= 32U;
                valid = valid && codeAudit == 63U;
            }
            ::SetPropW(m_page.m_hWnd, L"FBE.ComplexCodeAudit", reinterpret_cast<HANDLE>(codeAudit));
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(valid ? 1 : 2));
            return CloseManager(valid ? IDOK : IDCANCEL);
        }
        if(mode == 19) {
            const auto draft = std::find_if(m_page.m_complexThemes.cbegin(), m_page.m_complexThemes.cend(),
                [](const ComplexThemes::Theme& theme) { return theme.id == L"import-test"; });
            if(draft == m_page.m_complexThemes.cend()) {
                ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(2));
                return CloseManager(IDCANCEL);
            }
            SelectTheme(m_page.m_interfacePalette.GetCount() + static_cast<int>(draft - m_page.m_complexThemes.cbegin()));
            SelectComplexAppearance(ComplexThemes::Appearance::Light);
            TabCtrl_SetCurSel(m_inspectorTabs, FontsTab);
            FitLocalizedLayout(false);
            auto* variant = EditableComplexVariant();
            const auto select = [&](int control, int row) {
                if(row == CB_ERR) return false;
                CComboBox combo(GetDlgItem(control));
                combo.SetCurSel(row);
                ::SendMessageW(m_hWnd, WM_COMMAND, MAKEWPARAM(control, CBN_SELCHANGE),
                    reinterpret_cast<LPARAM>(combo.m_hWnd));
                return true;
            };
            bool valid = variant && variant->fonts &&
                (::GetWindowLongPtrW(GetDlgItem(CDesignerFontPanel::BodyId), GWL_STYLE) & WS_VISIBLE) &&
                !(::GetWindowLongPtrW(m_hex, GWL_STYLE) & WS_VISIBLE);
            UINT_PTR fontAudit = valid ? 1U : 0U;
            if(valid) {
                variant->fonts->bodyFamily = L"FBE Missing Font 991";
                RefreshFontsPanel(UiMetrics::DpiForWindow(m_hWnd));
                const CComboBox family(GetDlgItem(CDesignerFontPanel::BodyId));
                const auto originalFont = _Settings.GetFont();
                if(family.GetCurSel() == family.FindStringExact(1, L"FBE Missing Font 991")) fontAudit |= 2U;
                if(select(CDesignerFontPanel::SizeId, 20) && variant->fonts->bodyFamily == L"FBE Missing Font 991") fontAudit |= 4U;
                if(select(CDesignerFontPanel::BodyId, 1) && variant->fonts->bodyFamily && variant->fonts->bodyFamily->empty()) fontAudit |= 8U;
                if(select(CDesignerFontPanel::BodyId, 0) && !variant->fonts->bodyFamily) fontAudit |= 16U;
                if(select(CDesignerFontPanel::BodyId, family.FindStringExact(1, L"Arial"))) fontAudit |= 32U;
                if(select(CDesignerFontPanel::XmlId, 1) && m_xmlConfig.fontName == DEFAULT_SRCFONT) fontAudit |= 64U;
                if(select(CDesignerFontPanel::XmlSizeId, 0) && m_xmlConfig.fontSize == 25 &&
                    _Settings.GetFont() == originalFont) fontAudit |= 128U;
                if(select(CDesignerFontPanel::XmlSizeId, 14) && m_xmlConfig.fontSize == 19 &&
                    variant->fonts->bodySize == 25 && variant->fonts->xmlSize == 19) fontAudit |= 1024U;
                valid = fontAudit == (255U | 1024U);
                wchar_t directory[MAX_PATH] = {};
                const DWORD length = ::GetEnvironmentVariableW(L"FBE_NEXT_PALETTE_EXAMPLES_DIR", directory, _countof(directory));
                if(length > 0 && length < _countof(directory)) {
                    const auto named = ThemeManager::GetNamedPalette();
                    ThemeManager::CustomPalette custom;
                    const bool hadCustom = ThemeManager::GetCustomPalette(custom);
                    ThemeManager::SetNamedPalette(INTERFACE_PALETTE_CATPPUCCIN_LATTE);
                    ThemeManager::ApplyToWindow(m_hWnd);
                    ShowWindow(SW_MAXIMIZE);
                    CComboBox(m_previewMode).SetCurSel(Body);
                    BOOL handled = FALSE;
                    OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
                    FitLocalizedLayout(false);
                    ::RedrawWindow(m_hWnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
                    valid = CapturePaletteWindow(m_hWnd, CString(directory) + L"\\font-options.png") && valid;
                    if(hadCustom) ThemeManager::SetCustomPalette(custom);
                    else ThemeManager::SetNamedPalette(named);
                    ThemeManager::ApplyToWindow(m_hWnd);
                }
                TabCtrl_SetCurSel(m_inspectorTabs, ColoursTab);
                FitLocalizedLayout(false);
                valid = (::GetWindowLongPtrW(m_hex, GWL_STYLE) & WS_VISIBLE) && valid;
            }
            ::SetPropW(m_page.m_hWnd, L"FBE.ComplexFontAudit", reinterpret_cast<HANDLE>(fontAudit));
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(valid ? 1 : 2));
            return CloseManager(valid ? IDOK : IDCANCEL);
        }
        if(mode == 15 || mode == 16) {
            const size_t count = m_page.m_complexThemes.size();
            bool valid = m_page.StageComplexCreate(L"Created complex test", nullptr, false);
            if(valid) {
                SelectTheme(m_page.m_interfacePalette.GetCount() + static_cast<int>(count));
                const auto* theme = CurrentComplexTheme();
                RECT button = {};
                const bool initial = theme && theme->light && !theme->dark &&
                    (::GetWindowLongPtrW(m_variantActions, GWL_STYLE) & WS_VISIBLE) &&
                    ::GetWindowRect(m_variantActions, &button) && button.right - button.left > 1;
                const bool variants = theme && !ChangeVariant(false, true) && ChangeVariant(true, false) &&
                    !ChangeVariant(true, false) && ChangeVariant(false, true) && !ChangeVariant(true, true) &&
                    ChangeVariant(false, false);
                valid = initial && variants;
                const UINT_PTR stage = (initial ? 1U : 0U) | (variants ? 2U : 0U);
                ::SetPropW(m_page.m_hWnd, L"FBE.ComplexCatalogVariantAudit", reinterpret_cast<HANDLE>(stage));
                const auto createdId = theme ? theme->id : std::wstring();
                const COLORREF background = RGB(0x24, 0x31, 0x40);
                SelectComplexAppearance(ComplexThemes::Appearance::Dark);
                if(!ThemeManager::IsHighContrast()) valid = StageSelectedColor(THEME_COLOR_WINDOW, background) && valid;
                valid = valid && !m_page.StageComplexCreate(L"Created complex test", theme, false) &&
                    m_page.StageComplexCreate(L"Copied complex test", theme, false);
                if(valid) {
                    const auto& copied = m_page.m_complexThemes.back();
                    valid = copied.id != createdId && copied.light && copied.dark &&
                        (ThemeManager::IsHighContrast() || (*copied.dark->interfaceColors)[THEME_COLOR_WINDOW] == background);
                }
            }
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(valid ? 1 : 2));
            return CloseManager(valid && mode == 16 ? IDOK : IDCANCEL);
        }
        if(mode == 17 || mode == 18) {
            const auto draft = std::find_if(m_page.m_complexThemes.cbegin(), m_page.m_complexThemes.cend(),
                [](const ComplexThemes::Theme& theme) { return theme.name == L"Created complex test"; });
            const bool valid = draft != m_page.m_complexThemes.cend();
            if(valid) {
                SelectTheme(m_page.m_interfacePalette.GetCount() + static_cast<int>(draft - m_page.m_complexThemes.cbegin()));
                DeleteSelectedComplexTheme();
            }
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(valid ? 1 : 2));
            return CloseManager(valid && mode == 18 ? IDOK : IDCANCEL);
        }
        if(mode == 13 || mode == 14) {
            SelectTheme(m_page.m_interfacePalette.GetCount());
            CString error;
            using Components = CComplexThemeComponentsDialog;
            const unsigned selected = mode == 13 ? Components::Interface :
                Components::Body | Components::Description | Components::Xml | Components::Fonts;
            const bool valid = m_complexAppearance == ComplexThemes::Appearance::System &&
                ApplyComplexComponents(selected, error);
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(valid ? 1 : 2));
            return CloseManager(valid ? IDOK : IDCANCEL);
        }
        if(mode == 11 || mode == 12) {
            SelectTheme(m_page.m_interfacePalette.GetCount());
            const bool previewOnly = !::IsWindowEnabled(m_hex);
            CComboBox(m_previewMode).SetCurSel(Description);
            BOOL handled = FALSE;
            OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
            const bool systemReadOnly = DescriptionChoiceVisible() &&
                (::GetWindowLongPtrW(m_descriptionLayoutChoice, GWL_STYLE) & WS_VISIBLE) &&
                !m_descriptionLayoutChoice.IsWindowEnabled();
            SelectComplexAppearance(ComplexThemes::Appearance::Dark);
            const auto selectLayout = [&](int row) {
                m_descriptionLayoutChoice.SetCurSel(row);
                ::SendMessageW(m_hWnd, WM_COMMAND, MAKEWPARAM(kDescriptionLayoutChoiceId, CBN_SELCHANGE),
                    reinterpret_cast<LPARAM>(m_descriptionLayoutChoice.m_hWnd));
            };
            const auto fieldsFollowLayout = [&](bool classic) {
                const auto parts = PreviewParts(1600, 900, Description);
                LONG title = -1, genre = -1;
                bool match = false, sourceLanguage = false;
                for(const auto& part : parts) {
                    if(wcscmp(part.text, L"Title") == 0) title = part.rect.top;
                    if(wcscmp(part.text, L"Genre") == 0) genre = part.rect.top;
                    if(wcscmp(part.text, L"Match (%)") == 0) match = true;
                    if(wcscmp(part.text, L"Source language") == 0) sourceLanguage = true;
                }
                return title >= 0 && genre >= 0 && (genre < title) == classic &&
                    match == classic && sourceLanguage == classic;
            };
            wchar_t directory[MAX_PATH] = {};
            const DWORD directoryLength = ::GetEnvironmentVariableW(L"FBE_NEXT_PALETTE_EXAMPLES_DIR", directory, _countof(directory));
            const bool capture = mode == 12 && directoryLength > 0 && directoryLength < _countof(directory);
            if(capture) ShowWindow(SW_MAXIMIZE);
            const auto snapshot = [&](LPCWSTR name) {
                if(!capture) return true;
                ::RedrawWindow(m_hWnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
                return CaptureDesignerPreview(CString(directory) + L"\\" + name);
            };
            const auto actualLayout = _Settings.GetDescriptionLayout();
            const auto* variant = EditableComplexVariant();
            const bool classic = m_descriptionLayoutChoice.IsWindowEnabled() && m_descriptionLayoutChoice.GetCurSel() == 2 &&
                fieldsFollowLayout(true) && snapshot(L"description-classic.png");
            selectLayout(0);
            const bool inherited = variant && !variant->descriptionLayout && fieldsFollowLayout(m_page.m_descriptionLayout.GetCurSel() == 1);
            selectLayout(1);
            const bool modern = variant && variant->descriptionLayout == ComplexThemes::DescriptionLayout::Modern &&
                fieldsFollowLayout(false) && snapshot(L"description-modern.png");
            SelectComplexAppearance(ComplexThemes::Appearance::Light);
            const bool lightUnaffected = m_descriptionLayoutChoice.GetCurSel() == 2 && fieldsFollowLayout(true);
            SelectComplexAppearance(ComplexThemes::Appearance::Dark);
            const bool descriptionPassed = systemReadOnly && classic && inherited && modern && lightUnaffected &&
                _Settings.GetDescriptionLayout() == actualLayout && m_descriptionLayoutChoice.GetCurSel() == 1;
            const bool highContrast = ThemeManager::IsHighContrast();
            bool xmlTokensPassed = true;
            UINT_PTR xmlEditAudit = descriptionPassed ? 1U : 0U;
            if(!highContrast) {
                CComboBox(m_previewMode).SetCurSel(Xml);
                OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
                auto& editor = m_xmlSample.Editor();
                const auto length = static_cast<size_t>(editor.Send(SCI_GETLENGTH));
                std::string example(length + 1, '\0');
                editor.Send(SCI_GETTEXT, example.size(), reinterpret_cast<sptr_t>(example.data()));
                constexpr char entity[] = "&#160;";
                const auto found = example.find(entity);
                xmlTokensPassed = m_xmlSample.IsWindow() && found != std::string::npos;
                if(xmlTokensPassed) {
                    xmlEditAudit |= 2U;
                    const auto start = static_cast<sptr_t>(found);
                    const auto end = start + static_cast<sptr_t>(sizeof(entity) - 1);
                    const auto line = editor.Send(SCI_LINEFROMPOSITION, start);
                    const HWND xmlWindow = editor.Handle();
                    // Resolve pending wraps before scrolling. The paint normally arrives after switching tabs.
                    editor.Send(SCI_ENSUREVISIBLE, line);
                    editor.Send(SCI_SCROLLRANGE, end - 1, start);
                    ::RedrawWindow(xmlWindow, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
                    const int entityStyle = static_cast<int>(editor.Send(SCI_GETSTYLEAT, start));
                    const int entityRole = XmlInspectorRole(SourceEditorColorXmlEntity);
                    const auto halfHeight = editor.Send(SCI_TEXTHEIGHT, line) / 2;
                    const auto gutterY = static_cast<LONG>(editor.Send(SCI_POINTYFROMPOSITION, 0, start) + halfHeight);
                    const auto gutter = PartsAtPoint(xmlWindow, {2, gutterY});
                    RECT client = {};
                    ::GetClientRect(xmlWindow, &client);
                    for(auto position = start; position < end; ++position) {
                        const auto top = editor.Send(SCI_POINTYFROMPOSITION, 0, position);
                        if(top != editor.Send(SCI_POINTYFROMPOSITION, 0, position + 1)) continue;
                        const auto left = editor.Send(SCI_POINTXFROMPOSITION, 0, position);
                        const auto right = editor.Send(SCI_POINTXFROMPOSITION, 0, position + 1);
                        if(right <= left) continue;
                        const POINT point = {static_cast<LONG>(left + (right - left) / 2), static_cast<LONG>(top + halfHeight)};
                        if(!::PtInRect(&client, point) ||
                            editor.Send(SCI_CHARPOSITIONFROMPOINTCLOSE, point.x, point.y) != position) continue;
                        const auto parts = PartsAtPoint(xmlWindow, point);
                        const int hit = PreviewHitTest(point, parts);
                        if(hit < 0 || parts[hit].role != entityRole) continue;
                        xmlEditAudit |= 4U;
                        ::SendMessageW(xmlWindow, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(point.x, point.y));
                        if(CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel() == entityRole &&
                            wcscmp(RoleId(entityRole), L"xml.entity") == 0) xmlEditAudit |= 16U;
                        break;
                    }
                    const auto foreground = RGB(0xc8, 0x88, 0x4f);
                    const auto originalTag = m_xmlConfig.colors[SourceEditorColorXmlTagName];
                    if(!gutter.empty() && gutter.front().role == XmlInspectorRole(SourceEditorColorLineNumber)) xmlEditAudit |= 8U;
                    if(StageSelectedColor(entityRole, foreground) &&
                        editor.Send(SCI_STYLEGETFORE, entityStyle) == static_cast<sptr_t>(foreground)) xmlEditAudit |= 32U;
                    if(m_xmlConfig.colors[SourceEditorColorXmlTagName] == originalTag) xmlEditAudit |= 64U;
                    xmlTokensPassed = (xmlEditAudit & 126U) == 126U;
                    Refresh();
                    if(capture) {
                        const auto previousAppearance = ThemeManager::GetSelectedTheme();
                        const auto previousPalette = ThemeManager::GetNamedPalette();
                        ThemeManager::CustomPalette custom;
                        const bool hadCustom = ThemeManager::GetCustomPalette(custom);
                        ThemeManager::SetSelectedTheme(INTERFACE_THEME_LIGHT);
                        ThemeManager::SetNamedPalette(INTERFACE_PALETTE_SOLARIZED_LIGHT);
                        ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
                        Refresh();
                        SelectRoleRow(entityRole, true);
                        xmlTokensPassed = snapshot(L"xml-tokens.png") && xmlTokensPassed;
                        ThemeManager::SetSelectedTheme(previousAppearance);
                        if(hadCustom) ThemeManager::SetCustomPalette(custom);
                        else ThemeManager::SetNamedPalette(previousPalette);
                        ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
                        Refresh();
                    }
                }
            }
            CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).SetCurSel(THEME_COLOR_WINDOW);
            RefreshColorInfo();
            const bool editableVariant = (::IsWindowEnabled(m_hex) != FALSE) == !highContrast;
            if(!highContrast) {
                ::SetWindowTextW(m_hex, L"#34345A");
                StageSelectedColor(ThemeDesignerBodySample::Background, CLR_DEFAULT);
                StageSelectedColor(kFirstXmlRole + XML_SRC_COLOR_TAG, RGB(0xc8, 0x98, 0x32));
            }
            CString pair;
            CWindow(m_variantColors).GetWindowText(pair);
            const bool pairedValues = ColoursPageVisible() && HasBothVariants() &&
                (::GetWindowLongPtrW(m_variantColors, GWL_STYLE) & WS_VISIBLE) &&
                (highContrast || (pair.Find(L"#E2F0DB") >= 0 && pair.Find(L"#34345A") >= 0));
            SetDlgItemText(IDC_PALETTE_DETAILS_NAME, L"Edited complex theme");
            SetDlgItemText(IDC_PALETTE_DETAILS_AUTHOR, L"FBE test");
            SetDlgItemText(IDC_PALETTE_DETAILS_DESCRIPTION, L"First line\r\nSecond line");
            const bool metadata = FlushThemeDetails();
            const auto* theme = CurrentComplexTheme();
            if(!previewOnly) TraceThemeDesignerTest(mode, "complex-system-read-only-failed");
            if(!editableVariant) TraceThemeDesignerTest(mode, "complex-editable-variant-failed");
            if(!pairedValues) TraceThemeDesignerTest(mode, "complex-paired-values-failed");
            if(!metadata) TraceThemeDesignerTest(mode, "complex-metadata-failed");
            const bool valid = previewOnly && editableVariant && descriptionPassed && xmlTokensPassed && pairedValues && metadata && theme &&
                theme->name == L"Edited complex theme" && theme->author == L"FBE test" &&
                theme->description == L"First line\nSecond line" &&
                (*theme->light->interfaceColors)[THEME_COLOR_WINDOW] == RGB(0xe2, 0xf0, 0xdb) &&
                (highContrast || ((*theme->dark->interfaceColors)[THEME_COLOR_WINDOW] == RGB(0x34, 0x34, 0x5a) &&
                    theme->dark->body->background == CLR_DEFAULT &&
                    theme->dark->xml->colors[XML_SRC_STYLE_XML_TAG_NAME] == RGB(0xc8, 0x98, 0x32) &&
                    theme->dark->xml->colors[XML_SRC_STYLE_XML_ENTITY] == RGB(0xc8, 0x88, 0x4f) &&
                    !theme->dark->xml->colors[XML_SRC_STYLE_XML_TAG_DELIMITER]));
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(valid ? 1 : 2));
            ::SetPropW(m_page.m_hWnd, L"FBE.ComplexEditAudit", reinterpret_cast<HANDLE>(xmlEditAudit));
            return CloseManager(valid && mode == 12 ? IDOK : IDCANCEL);
        }
        if(mode == 9 || mode == 10) {
            SelectTheme(m_page.m_interfacePalette.GetCount());
            m_complexAppearance = ComplexThemes::Appearance::Light;
            UpdateXmlColors();
            using Components = CComplexThemeComponentsDialog;
            const unsigned all = Components::Interface | Components::Body | Components::Description | Components::Xml | Components::Fonts;
            CString error;
            const bool valid = AvailableComplexComponents() == all && ::IsWindowEnabled(m_copy) &&
                ApplyComplexComponents(mode == 9 ? Components::Body : all, error);
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(valid ? 1 : 2));
            return CloseManager(valid ? IDOK : IDCANCEL);
        }
        if(mode == 7 || mode == 8) {
            const CString path = U::GetSettingsDir() + L"complex-import.fbestyle";
            const size_t count = m_page.m_complexThemes.size();
            const auto oldInterface = _Settings.GetInterfacePalette();
            const auto oldBody = _Settings.GetColorBG();
            const auto oldXml = _Settings.GetXmlSrcThemeId();
            CString error;
            bool valid = m_page.StageComplexImport(path, error);
            if(mode == 8) valid = m_page.StageComplexImport(path, error) && valid;
            UINT_PTR importAudit = valid ? 1U : 0U;
            if(valid) {
                SelectTheme(m_page.m_interfacePalette.GetCount() + static_cast<int>(m_page.m_complexThemes.size()) - 1);
                const auto* theme = CurrentComplexTheme();
                COLORREF light[THEME_COLOR_COUNT] = {}, dark[THEME_COLOR_COUNT] = {};
                const auto selectVariant = [&](ComplexThemes::Appearance appearance) {
                    TraceThemeDesignerTest(mode, "variant-switch-start");
                    ::SendMessageW(m_complexVariant, CB_SETCURSEL, static_cast<int>(appearance), 0);
                    ::SendMessageW(m_hWnd, WM_COMMAND, MAKEWPARAM(kComplexVariantId, CBN_SELCHANGE),
                        reinterpret_cast<LPARAM>(m_complexVariant));
                    ::UpdateWindow(m_preview);
                    TraceThemeDesignerTest(mode, "variant-switch-ready");
                };
                wchar_t directory[MAX_PATH] = {};
                const DWORD directoryLength = ::GetEnvironmentVariableW(L"FBE_NEXT_PALETTE_EXAMPLES_DIR", directory, _countof(directory));
                const bool capture = mode == 8 && directoryLength > 0 && directoryLength < _countof(directory);
                if(capture) ShowWindow(SW_MAXIMIZE);
                const auto snapshot = [&](LPCWSTR name) {
                    if(!capture) return true;
                    ::RedrawWindow(m_hWnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
                    return CapturePaletteWindow(m_hWnd, CString(directory) + L"\\" + name);
                };
                selectVariant(ComplexThemes::Appearance::Light);
                const bool lightSnapshot = snapshot(L"complex-import-light.png");
                PreviewColors(light);
                const auto lightBody = BodySampleColors().background;
                const auto lightXml = m_xmlConfig.colors[SourceEditorColorXmlTagName];
                selectVariant(ComplexThemes::Appearance::Dark);
                const bool darkSnapshot = snapshot(L"complex-import-dark.png");
                PreviewColors(dark);
                if(lightSnapshot && darkSnapshot) importAudit |= 2U;
                if(theme && theme->light && theme->dark &&
                    theme->id == (mode == 8 ? L"import-test-2" : L"import-test") &&
                    theme->name == (mode == 8 ? L"Import test (2)" : L"Import test") &&
                    m_page.m_complexThemes.size() == count + (mode == 8 ? 2 : 1)) importAudit |= 4U;
                if((::GetWindowLongPtrW(m_complexVariant, GWL_STYLE) & WS_VISIBLE) &&
                    (::IsWindowEnabled(m_hex) != FALSE) == !ThemeManager::IsHighContrast()) importAudit |= 8U;
                if(ThemeManager::IsHighContrast() || (light[THEME_COLOR_WINDOW] == RGB(0xE2,0xF0,0xDB) &&
                        dark[THEME_COLOR_WINDOW] == RGB(0x28,0x32,0x48) && lightBody == RGB(0xFA,0xF5,0xE8) &&
                        BodySampleColors().background == RGB(0x26,0x2C,0x34))) importAudit |= 16U;
                if(lightXml == RGB(0x5C,0x32,0x80) &&
                    m_xmlConfig.colors[SourceEditorColorXmlTagName] == RGB(0xCA,0xB7,0xFF)) importAudit |= 32U;
                if(_Settings.GetInterfacePalette() == oldInterface && _Settings.GetColorBG() == oldBody &&
                    _Settings.GetXmlSrcThemeId() == oldXml) importAudit |= 64U;
                valid = importAudit == 127U;
            }
            ::SetPropW(m_page.m_hWnd, L"FBE.ComplexImportAudit", reinterpret_cast<HANDLE>(importAudit));
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(valid ? 1 : 2));
            PostMessage(WM_COMMAND, MAKEWPARAM(mode == 8 ? IDOK : IDCANCEL, BN_CLICKED), 0);
            return 0;
        }
        if(mode == 4 || mode == 5 || mode == 6) {
            const HWND copy = GetDlgItem(kCloneThemeId);
            const bool offered = !editable && m_builtinNote &&
                (::GetWindowLongPtrW(m_builtinNote, GWL_STYLE) & WS_VISIBLE) &&
                (::GetWindowLongPtrW(copy, GWL_STYLE) & WS_VISIBLE) && ::IsWindowEnabled(copy);
            const int countBefore = m_page.m_interfacePalette.GetCount();
            ::SendMessageW(copy, BM_CLICK, 0, 0);
            if(mode == 6) {
                const bool cancelled = reinterpret_cast<ULONG_PTR>(::GetPropW(m_page.m_hWnd, L"FBE.PaletteCopyDialogAudit")) == 1 &&
                    m_page.m_interfacePalette.GetCount() == countBefore && !::IsWindowEnabled(m_hex);
                ::RemovePropW(m_page.m_hWnd, L"FBE.PaletteCopyDialogAudit");
                ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(offered && cancelled ? 1 : 2));
                PostMessage(WM_COMMAND, MAKEWPARAM(IDCANCEL, BN_CLICKED), reinterpret_cast<LPARAM>(GetDlgItem(IDCANCEL).m_hWnd));
                return 0;
            }
            const ULONG_PTR copyDialogAudit = reinterpret_cast<ULONG_PTR>(::GetPropW(m_page.m_hWnd, L"FBE.PaletteCopyDialogAudit"));
            const bool created = copyDialogAudit == 1 &&
                ::IsWindowEnabled(GetDlgItem(IDC_PALETTE_CHOOSE_COLOR)) &&
                ::IsWindowEnabled(m_hex) && !(::GetWindowLongPtrW(m_builtinNote, GWL_STYLE) & WS_VISIBLE);
            ::RemovePropW(m_page.m_hWnd, L"FBE.PaletteCopyDialogAudit");
            bool edited = true;
            if(mode == 5 && created) {
                BOOL handled = FALSE;
                ::SendMessageW(m_previewMode, CB_SETCURSEL, MainWindow, 0);
                OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
                RECT bounds = {}; ::GetClientRect(m_preview, &bounds);
                const POINT window = {MulDiv(bounds.right, 987, 1000), MulDiv(bounds.bottom, 525, 600)};
                const POINT accent = {MulDiv(bounds.right, 400, 1000), MulDiv(bounds.bottom, 420, 600)};
                ::SendMessageW(m_preview, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(window.x, window.y));
                edited = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel() == THEME_COLOR_WINDOW;
                ::SetWindowTextW(m_hex, L"#214365");
                ::SendMessageW(m_preview, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(accent.x, accent.y));
                edited = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel() == THEME_COLOR_ACCENT && edited;
                ::SetWindowTextW(m_hex, L"#A1B2C3");
                COLORREF colors[THEME_COLOR_COUNT] = {}; PreviewColors(colors);
                edited = colors[THEME_COLOR_WINDOW] == RGB(0x21,0x43,0x65) &&
                    colors[THEME_COLOR_ACCENT] == RGB(0xA1,0xB2,0xC3) && edited;
                SetDlgItemText(IDC_PALETTE_DETAILS_AUTHOR, L"Автор Solarized");
                SetDlgItemText(IDC_PALETTE_DETAILS_DESCRIPTION, L"Первая строка\r\nВторая строка");
            }
            if(mode == 5) {
                const unsigned audit = (offered ? 1U : 0U) | (created ? 2U : 0U) | (edited ? 4U : 0U) |
                    (copyDialogAudit == 1 ? 8U : 0U) | (::IsWindowEnabled(GetDlgItem(IDC_PALETTE_CHOOSE_COLOR)) ? 16U : 0U) |
                    (::IsWindowEnabled(m_hex) ? 32U : 0U) | (!(::GetWindowLongPtrW(m_builtinNote, GWL_STYLE) & WS_VISIBLE) ? 64U : 0U);
                ::SetPropW(m_page.m_hWnd, L"FBE.PaletteCopySteps", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(audit)));
            }
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(offered && created && edited ? 1 : 2));
            const int command = mode == 5 ? IDOK : IDCANCEL;
            PostMessage(WM_COMMAND, MAKEWPARAM(command, BN_CLICKED), reinterpret_cast<LPARAM>(GetDlgItem(command).m_hWnd));
            return 0;
        }
        if(mode == 3) {
            const COLORREF globalBefore = ThemeManager::Color(THEME_COLOR_CONTROL);
            ::SendMessageW(m_hWnd, kPreviewSelect, THEME_COLOR_CONTROL, 0);
            ::SetWindowTextW(m_hex, L"#426891");
            COLORREF colors[THEME_COLOR_COUNT] = {}; PreviewColors(colors);
            bool changed = editable && colors[THEME_COLOR_CONTROL] == RGB(0x42,0x68,0x91) &&
                ThemeManager::Color(THEME_COLOR_CONTROL) == globalBefore;
            if(m_page.m_editorPage && !ThemeManager::IsHighContrast()) {
                const auto original = m_page.m_editorPage->BodyColorSettings();
                ::SendMessageW(m_hWnd, kPreviewSelect, ThemeDesignerBodySample::Background, 0);
                ::SetWindowTextW(m_hex, L"#A0B1C2");
                changed = m_bodyDraft.background == RGB(0xA0,0xB1,0xC2) &&
                    m_page.m_editorPage->BodyColorSettings().background == original.background && changed;
            }
            if(m_page.m_sourcePage && !ThemeManager::IsHighContrast()) {
                const auto original = m_page.m_sourcePage->SelectedColorOverrides();
                ::SendMessageW(m_hWnd, kPreviewSelect, kFirstXmlRole + XML_SRC_COLOR_TAG, 0);
                ::SetWindowTextW(m_hex, L"#6249A2");
                changed = m_xmlConfig.colors[SourceEditorColorXmlTagName] == RGB(0x62,0x49,0xA2) &&
                    m_page.m_sourcePage->SelectedColorOverrides() == original && changed;
            }
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(changed ? 1 : 2));
            PostMessage(WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), reinterpret_cast<LPARAM>(GetDlgItem(IDOK).m_hWnd));
            return 0;
        }
        bool passed = mode == 1 && !editable;
        unsigned audit = 0;
        const auto checkpoint = [&](unsigned bit) { if(passed) audit |= bit; };
        const auto checkInteraction = [&](bool valid, LPCSTR phase) {
            if(!valid) TraceThemeDesignerTest(mode, phase);
            passed = passed && valid;
        };
        if(mode == 1 && !editable) {
            passed = ReadableInk(RGB(120,120,120)) == RGB(0,0,0) &&
                ReadableInk(RGB(110,110,110)) == RGB(255,255,255) && passed;
            const bool helpInitiallyVisible = m_helpText && (::GetWindowLongPtrW(m_helpText, GWL_STYLE) & WS_VISIBLE);
            if(m_helpButton && m_helpText) {
                ::SendMessageW(m_helpButton, BM_CLICK, 0, 0);
                const bool helpAfterClick = (::GetWindowLongPtrW(m_helpText, GWL_STYLE) & WS_VISIBLE) != 0;
                passed = helpInitiallyVisible != helpAfterClick && passed;
                ::SendMessageW(m_helpButton, BM_CLICK, 0, 0);
            } else passed = false;
            RECT field = {}; ::GetWindowRect(m_hex, &field);
            POINT center = {(field.left + field.right) / 2, (field.top + field.bottom) / 2};
            ::ScreenToClient(m_hWnd, &center);
            passed = !::IsWindowEnabled(m_hex) && m_tooltips.TextAtOwnerPoint(center) ==
                FbeLoadRuntimeStringByKey(L"fbe.settings.tooltip.general.palette_builtin", L"Create a copy of the built-in scheme before editing it.") && passed;
            const bool builtinVisible = m_builtinNote && (::GetWindowLongPtrW(m_builtinNote, GWL_STYLE) & WS_VISIBLE);
            if(m_helpText && !helpInitiallyVisible) ::SendMessageW(m_helpButton, BM_CLICK, 0, 0);
            const bool dpiLayoutPassed = VerifySimulatedDpiLayout() && VerifySimulatedDpiLayout(2560, 1400);
            if(m_helpText && !helpInitiallyVisible) ::SendMessageW(m_helpButton, BM_CLICK, 0, 0);
            passed = builtinVisible && dpiLayoutPassed && passed;
        }
        if(mode == 2 && editable) {
            const bool clippingPassed = VerifyPreviewFrameClipping();
            const CString hexTip = m_tooltips.RegisteredText(m_hex);
            const CString recentTip = m_tooltips.RegisteredText(m_recent);
            const bool tooltipTexts = hexTip == FbeLoadRuntimeStringByKey(L"fbe.settings.tooltip.palette.hex", L"Enter a colour as #RRGGBB.") &&
                recentTip == FbeLoadRuntimeStringByKey(L"fbe.settings.tooltip.palette.recent", L"Up to six colours shared by all roles in this window.") &&
                recentTip == m_tooltips.RegisteredText(m_recentLabel) &&
                m_tooltips.RegisteredText(GetDlgItem(IDC_PALETTE_RESET_COLOR)) ==
                    FbeLoadRuntimeStringByKey(L"fbe.settings.palette.source_base_tip",
                        L"Use the base theme’s colour. Automatic calculation is unavailable for this role. To set a fixed colour, use Choose colour.") &&
                hexTip.Find(L"#RRGGBB") >= 0 && hexTip != recentTip;
            const int index = m_page.m_acceptedPaletteIndex - INTERFACE_PALETTE_COUNT;
            COLORREF before[THEME_COLOR_COUNT] = {}, after[THEME_COLOR_COUNT] = {};
            ThemeManager::PreviewColors(static_cast<InterfaceTheme>(m_page.m_acceptedThemeIndex), INTERFACE_PALETTE_CLASSIC, &m_page.m_customPalettes[index], before);
            ::SendMessageW(m_hWnd, WM_COMMAND, MAKEWPARAM(IDC_PALETTE_RESET_COLOR, BN_CLICKED),
                reinterpret_cast<LPARAM>(GetDlgItem(IDC_PALETTE_RESET_COLOR).m_hWnd));
            ThemeManager::PreviewColors(static_cast<InterfaceTheme>(m_page.m_acceptedThemeIndex), INTERFACE_PALETTE_CLASSIC, &m_page.m_customPalettes[index], after);
            passed = clippingPassed && tooltipTexts && after[THEME_COLOR_WINDOW] != before[THEME_COLOR_WINDOW];
            const int customRow = m_page.m_acceptedPaletteIndex;
            CComboBox(m_themeList).SetCurSel(CatalogComboIndex(0));
            BOOL selectionHandled = FALSE;
            OnThemeSelected(CBN_SELENDOK, kThemeListId, m_themeList, selectionHandled);
            passed = !::IsWindowEnabled(m_hex) && m_page.m_acceptedPaletteIndex == 0 && passed;
            CComboBox(m_themeList).SetCurSel(CatalogComboIndex(customRow));
            OnThemeSelected(CBN_SELENDOK, kThemeListId, m_themeList, selectionHandled);
            COLORREF switched[THEME_COLOR_COUNT] = {};
            PreviewColors(switched);
            passed = ::IsWindowEnabled(m_hex) && m_page.m_acceptedPaletteIndex == customRow &&
                std::equal(std::begin(after), std::end(after), std::begin(switched)) && passed;
        }
        checkpoint(1);
        ::SendMessageW(m_previewMode, CB_SETCURSEL, MainWindow, 0);
        BOOL previewHandled = FALSE;
        OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, previewHandled);
        if(m_preview) {
            RECT bounds = {}; ::GetClientRect(m_preview, &bounds);
            const auto parts = PreviewParts(bounds.right, bounds.bottom);
            const POINT selectedText = {MulDiv(bounds.right, 100, 1000), MulDiv(bounds.bottom, 350, 600)};
            const int selectedHit = PreviewHitTest(selectedText, parts);
            if(selectedHit >= 0) {
                const auto roles = PreviewElementRoles(parts, selectedHit);
                checkInteraction(roles == std::vector<int>{THEME_COLOR_SELECTION_TEXT, THEME_COLOR_SELECTION_BACKGROUND}, "hover-roles");
                POINT screen = selectedText;
                ::ClientToScreen(m_preview, &screen);
                TraceThemeDesignerTest(mode, "hover-start");
                ::SendMessageW(m_preview, WM_MOUSEMOVE, 0, MAKELPARAM(selectedText.x, selectedText.y));
                ::UpdateWindow(m_preview);
                TraceThemeDesignerTest(mode, "hover-ready");
                checkInteraction(m_hoverWindow == m_preview && m_hoverPart == selectedHit, "hover-hit");
                ClearPreviewHover();
                m_hoverPart = selectedHit;
                const bool hasSwatch = ShowPreviewTip(screen, parts[selectedHit]);
                CString label;
                m_page.m_paletteRole.GetLBText(THEME_COLOR_SELECTION_TEXT, label);
                wchar_t titleText[128] = {};
                TTGETTITLE title = {sizeof(title), 0, _countof(titleText), titleText};
                ::SendMessageW(m_previewTip, TTM_GETTITLE, 0, reinterpret_cast<LPARAM>(&title));
                const CString mouseInstructions = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.preview_mouse");
                COLORREF tipColors[THEME_COLOR_COUNT] = {};
                PreviewColors(tipColors);
                const COLORREF selectedColor = tipColors[THEME_COLOR_SELECTION_TEXT];
                CString expectedTip;
                expectedTip.Format(L"#%02X%02X%02X %s\n%s", GetRValue(selectedColor), GetGValue(selectedColor), GetBValue(selectedColor),
                    RoleOrigin(THEME_COLOR_SELECTION_TEXT).GetString(), mouseInstructions.GetString());
                checkInteraction(hasSwatch, "hover-swatch");
                checkInteraction(PreviewTipHasCurrentTool(), "hover-tooltip-current-tool");
                const bool canCheckVisibility = PreviewTipVisibilityTestAvailable();
                if(canCheckVisibility) checkInteraction(::IsWindowVisible(m_previewTip) != FALSE, "hover-tooltip-visibility");
                else TraceThemeDesignerTest(mode, "hover-tooltip-visibility PENDING MANUAL (no input desktop)");
                checkInteraction(label == titleText && !mouseInstructions.IsEmpty() && m_previewTipText == expectedTip,
                    "hover-tooltip-content");
                ::SendMessageW(m_preview, WM_MOUSELEAVE, 0, 0);
                checkInteraction(!PreviewTipHasCurrentTool() && !::IsWindowVisible(m_previewTip) && !m_hoverWindow &&
                    m_hoverPart == -1, "hover-tooltip-mouseleave");
                wchar_t measureHover[2] = {};
                if(canCheckVisibility && mode == 2 && ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_MEASURE_THEME_HOVER", measureHover,
                    _countof(measureHover)) == 1 && measureHover[0] == L'1') {
                    const UINT_PTR delay = VerifyLivePreviewTipDelay(selectedText);
                    ::SetPropW(m_page.m_hWnd, L"FBE.PaletteLiveTipDelay", reinterpret_cast<HANDLE>(delay));
                    passed = delay >= kPreviewHoverDelay && delay < 1500U && passed;
                }
                for(const UINT message : {WM_ENTERSIZEMOVE, WM_MOVE, WM_CANCELMODE}) {
                    m_hoverPart = selectedHit;
                    const bool shown = ShowPreviewTip(screen, parts[selectedHit]);
                    ::SendMessageW(m_hWnd, message, 0, 0);
                    checkInteraction(shown && !PreviewTipHasCurrentTool() && !::IsWindowVisible(m_previewTip) && m_hoverPart == -1,
                        "hover-tooltip-window-event");
                }
                MONITORINFO monitor = {sizeof(monitor)};
                if(::GetMonitorInfoW(::MonitorFromPoint(screen, MONITOR_DEFAULTTONEAREST), &monitor)) {
                    const auto& work = monitor.rcWork;
                    const POINT anchors[] = {{work.left + 1, work.top + 1}, {work.right - 2, work.bottom - 2}};
                    for(const auto anchor : anchors) {
                        RECT tip = {};
                        checkInteraction(ShowPreviewTip(anchor, parts[selectedHit]) && ::GetWindowRect(m_previewTip, &tip) &&
                            tip.left >= work.left && tip.right <= work.right && tip.top >= work.top && tip.bottom <= work.bottom &&
                            !::PtInRect(&tip, anchor), "hover-tooltip-monitor-fit");
                        ClearPreviewHover();
                    }
                } else checkInteraction(false, "hover-monitor-unavailable");
                const RECT negativeWork = {-2560, -1440, 0, -40};
                const SIZE offset = {24, 40}, bubble = {440, 130};
                const auto topLeft = FitPreviewTip({-2559, -1439}, offset, bubble, &negativeWork);
                const auto bottomRight = FitPreviewTip({-2, -42}, offset, bubble, &negativeWork);
                passed = topLeft.x == -2535 && topLeft.y == -1399 &&
                    bottomRight.x == -466 && bottomRight.y == -212 && passed;
            } else {
                checkInteraction(false, "hover-no-hit");
            }
            checkpoint(2);
            POINT hits[THEME_COLOR_COUNT] = {};
            bool found[THEME_COLOR_COUNT] = {};
            int remaining = THEME_COLOR_COUNT;
            for(int y = 0; y < bounds.bottom && remaining; ++y) for(int x = 0; x < bounds.right && remaining; ++x) {
                POINT point = {x, y};
                for(auto part = parts.rbegin(); part != parts.rend(); ++part) if(::PtInRect(&part->rect, point)) {
                    if(!found[part->role]) { found[part->role] = true; hits[part->role] = point; --remaining; }
                    break;
                }
            }
            const int originalRole = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel();
            COLORREF beforeSelection[THEME_COLOR_COUNT] = {}; PreviewColors(beforeSelection);
            ::RedrawWindow(m_preview, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
            for(const auto& target : {std::make_pair(321, THEME_COLOR_BORDER), std::make_pair(350, THEME_COLOR_TEXT),
                std::make_pair(580, THEME_COLOR_PRESSED)}) {
                const POINT point = {MulDiv(bounds.right, target.first, 1000), MulDiv(bounds.bottom, 365, 600)};
                ::SendMessageW(m_preview, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(point.x, point.y));
                passed = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel() == target.second && passed;
            }
            for(int role = 0; role < THEME_COLOR_COUNT; ++role) {
                if(!found[role]) { passed = false; continue; }
                ::SendMessageW(m_preview, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(hits[role].x, hits[role].y));
                passed = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel() == role &&
                    m_page.m_paletteRole.GetCurSel() == role && passed;
            }
            COLORREF afterSelection[THEME_COLOR_COUNT] = {}; PreviewColors(afterSelection);
            for(int role = 0; role < THEME_COLOR_COUNT; ++role) passed = beforeSelection[role] == afterSelection[role] && passed;
            checkpoint(4);
            CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).SetCurSel(originalRole);
            m_page.m_paletteRole.SetCurSel(originalRole);
            if(mode == 2 && editable) {
                ::SendMessageW(m_hWnd, kPreviewSelect, THEME_COLOR_TEXT, 0);
                wchar_t textDescription[256] = {}; ::GetWindowTextW(m_roleDescription, textDescription, _countof(textDescription));
                CImage renderedPreview;
                HDC dc = renderedPreview.Create(bounds.right, bounds.bottom, 24) ? renderedPreview.GetDC() : nullptr;
                if(dc) PaintPreview(dc);
                int textPart = -1;
                for(int i = static_cast<int>(parts.size()) - 1; i >= 0; --i)
                    if(parts[i].role == THEME_COLOR_TEXT) { textPart = i; break; }
                COLORREF previewColors[THEME_COLOR_COUNT] = {}; PreviewColors(previewColors);
                if(textPart >= 0 && dc) {
                    const COLORREF background = previewColors[parts[textPart].background];
                    const COLORREF expected = ReadableInk(background);
                    checkInteraction(::GetPixel(dc, parts[textPart].rect.left, parts[textPart].rect.top) == expected,
                        "preview-selection-marker");
                } else checkInteraction(false, "preview-selection-marker-unavailable");
                const POINT hover = {MulDiv(bounds.right, 900, 1000), MulDiv(bounds.bottom, 145, 600)};
                const int hoverPart = PreviewHitTest(hover);
                ::SendMessageW(m_preview, WM_MOUSEMOVE, 0, MAKELPARAM(hover.x, hover.y));
                passed = hoverPart >= 0 && m_hoverPart == hoverPart && passed;
                ::SendMessageW(m_preview, WM_MOUSELEAVE, 0, 0);
                passed = m_hoverPart == -1 && passed;
                ::SendMessageW(m_hWnd, kPreviewSelect, THEME_COLOR_CONTROL, 0);
                wchar_t controlDescription[256] = {}; ::GetWindowTextW(m_roleDescription, controlDescription, _countof(controlDescription));
                passed = textDescription[0] && controlDescription[0] && wcscmp(textDescription, controlDescription) != 0 && passed;
                ::SetWindowTextW(m_hex, L"#123456");
                COLORREF colors[THEME_COLOR_COUNT] = {}; PreviewColors(colors);
                if(dc) PaintPreview(dc);
                const COLORREF pixel = dc ? ::GetPixel(dc, MulDiv(bounds.right, 900, 1000), MulDiv(bounds.bottom, 145, 600)) : CLR_INVALID;
                bool captionButtons = dc != NULL;
                for(int index = 0; index < 3 && dc; ++index) {
                    const RECT button = PreviewCaptionButton(bounds.right, bounds.bottom, index);
                    const int x = (button.left + button.right) / 2, y = (button.top + button.bottom) / 2;
                    const int radius = max(2, min(button.right - button.left, button.bottom - button.top) / 5);
                    const int sampleY = index == 0 ? y + radius / 2 : index == 1 ? y - radius : y;
                    captionButtons = ::GetPixel(dc, x, sampleY) == colors[THEME_COLOR_TEXT] && captionButtons;
                }
                bool scriptToolbar = dc && m_previewScriptIcons && m_previewScriptIcons.GetImageCount() >= 3 &&
                    ::GetPixel(dc, MulDiv(bounds.right, 900, 1000), MulDiv(bounds.bottom, 210, 600)) == colors[THEME_COLOR_CONTROL];
                if(scriptToolbar) {
                    const int size = UiMetrics::ScaleForDpi(16, UiMetrics::DpiForWindow(m_preview));
                    const int gap = max(2, size / 5), top = MulDiv(bounds.bottom, 188, 600), bottom = MulDiv(bounds.bottom, 238, 600);
                    const int iconTop = top + (bottom - top - size) / 2;
                    for(int icon = 0; icon < 3; ++icon) {
                        bool visible = false;
                        for(int y = max(top + 2, iconTop); y < min(bottom - 2, iconTop + size); ++y)
                            for(int x = gap * 2 + icon * (size + gap); x < gap * 2 + icon * (size + gap) + size; ++x)
                                if(::GetPixel(dc, x, y) != colors[THEME_COLOR_CONTROL]) visible = true;
                        scriptToolbar = visible && scriptToolbar;
                    }
                }
                if(dc) renderedPreview.ReleaseDC();
                checkInteraction(colors[THEME_COLOR_CONTROL] == RGB(0x12, 0x34, 0x56) && pixel == colors[THEME_COLOR_CONTROL],
                    "preview-control-color");
                checkInteraction(captionButtons, "preview-caption-buttons");
                checkInteraction(scriptToolbar, "preview-script-toolbar");
                checkInteraction(VerifyPreviewToolbarPalettes(), "preview-toolbar-palette-matching");
                ::SendMessageW(m_hWnd, kPreviewSelect, THEME_COLOR_ACCENT, 0);
                ::SendMessageW(m_recent, CB_SETCURSEL, 0, 0);
                BOOL recentHandled = FALSE; OnRecentChanged(CBN_SELCHANGE, kRecentId, m_recent, recentHandled);
                PreviewColors(colors);
                passed = ::SendMessageW(m_recent, CB_GETCOUNT, 0, 0) > 0 && colors[THEME_COLOR_ACCENT] == RGB(0x12, 0x34, 0x56) && passed;
                ::SetWindowTextW(m_hex, L"#XYZ123");
                PreviewColors(colors);
                passed = colors[THEME_COLOR_ACCENT] == RGB(0x12, 0x34, 0x56) && passed;
                CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).SetCurSel(originalRole);
                m_page.m_paletteRole.SetCurSel(originalRole);
            }
            for(int previewMode = 1; previewMode <= 2; ++previewMode) {
                ::SendMessageW(m_previewMode, CB_SETCURSEL, previewMode, 0);
                const int expected = previewMode == 1 ? THEME_COLOR_HOVER : THEME_COLOR_ERROR;
                POINT sample = {MulDiv(bounds.right, 500, 1000), MulDiv(bounds.bottom, 160, 600)};
                ::SendMessageW(m_preview, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(sample.x, sample.y));
                passed = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel() == expected && passed;
            }
            ::SendMessageW(m_previewMode, CB_SETCURSEL, 4, 0);
            const int basicRoles[] = {THEME_COLOR_WINDOW, THEME_COLOR_CONTROL, THEME_COLOR_TEXT,
                THEME_COLOR_ACCENT, THEME_COLOR_SELECTION_BACKGROUND, THEME_COLOR_BORDER};
            COLORREF basicColors[THEME_COLOR_COUNT] = {}; PreviewColors(basicColors);
            CImage basicPreview;
            HDC sampleDc = basicPreview.Create(bounds.right, bounds.bottom, 24) ? basicPreview.GetDC() : nullptr;
            for(int row = 0; row < static_cast<int>(_countof(basicRoles)); ++row) {
                const POINT sample = {MulDiv(bounds.right, 100, 1000), MulDiv(bounds.bottom, 55 + row * 98, 600)};
                ::SendMessageW(m_preview, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(sample.x, sample.y));
                if(sampleDc) PaintPreview(sampleDc);
                passed = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel() == basicRoles[row] && sampleDc &&
                    ::GetPixel(sampleDc, sample.x, sample.y) == basicColors[basicRoles[row]] && passed;
            }
            if(sampleDc) basicPreview.ReleaseDC();
            checkpoint(8);
            ::SendMessageW(m_previewMode, CB_SETCURSEL, 3, 0);
            BOOL handled = FALSE; OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
            const HWND selector = m_previewTabs;
            auto tabOrderValid = [&](bool expectRoleList) {
                std::vector<HWND> forward, backward;
                auto collect = [&](bool reverse, std::vector<HWND>& order) {
                    HWND current = selector;
                    for(int step = 0; step < 64; ++step) {
                        current = ::GetNextDlgTabItem(m_hWnd, current, reverse ? TRUE : FALSE);
                        if(!current) return false;
                        if(current == selector) return true;
                        if(std::find(order.begin(), order.end(), current) != order.end()) return false;
                        order.push_back(current);
                    }
                    return false;
                };
                if(!collect(false, forward) || !collect(true, backward) || forward.size() != backward.size() ||
                    !std::equal(forward.begin(), forward.end(), backward.rbegin())) return false;
                for(HWND required : {GetDlgItem(IDOK).m_hWnd, GetDlgItem(IDCANCEL).m_hWnd, m_hex, m_resetChanges})
                    if(PreviewControlShown(required) && ::IsWindowEnabled(required) &&
                        std::find(forward.begin(), forward.end(), required) == forward.end()) return false;
                return (std::find(forward.begin(), forward.end(), m_roleTree) != forward.end()) == expectRoleList;
            };
            checkInteraction(tabOrderValid(true), "keyboard-tab-order");
            checkInteraction(::GetNextDlgTabItem(m_hWnd, selector, FALSE) == m_roleFilter, "keyboard-tab-target");
            const HWND previousFocus = ::GetFocus();
            if(PreviewTipVisibilityTestAvailable()) {
                ::SetFocus(selector);
                MSG tab = {}; tab.hwnd = selector; tab.message = WM_KEYDOWN; tab.wParam = VK_TAB;
                const bool tabHandled = ::IsDialogMessageW(m_hWnd, &tab) != FALSE;
                checkInteraction(tabHandled && ::GetFocus() == m_roleFilter, "keyboard-tab-to-filter");
            }
            ::SetFocus(m_roleTree);
            checkInteraction(PreviewControlShown(m_roleTree) && PreviewControlShown(m_preview), "keyboard-panels-visible");
            COLORREF keyboardBefore[THEME_COLOR_COUNT] = {}, keyboardAfter[THEME_COLOR_COUNT] = {};
            PreviewColors(keyboardBefore);
            bool keyboardRoles = true;
            for(int role = 0; role < THEME_COLOR_COUNT; ++role) {
                const HTREEITEM item = m_roleItems[role];
                const HTREEITEM previous = TreeView_GetPrevVisible(m_roleTree, item);
                if(!item || !previous) { keyboardRoles = false; continue; }
                TreeView_SelectItem(m_roleTree, previous);
                ::SendMessageW(m_roleTree, WM_KEYDOWN, VK_DOWN, 0);
                ::SendMessageW(m_roleTree, WM_KEYUP, VK_DOWN, 0);
                keyboardRoles = TreeView_GetSelection(m_roleTree) == item &&
                    CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel() == role && keyboardRoles;
            }
            checkInteraction(keyboardRoles, "keyboard-role-navigation");
            TreeView_Expand(m_roleTree, m_roleGroups[Trees], TVE_COLLAPSE);
            RefreshRoleTree();
            checkInteraction(!(TreeView_GetItemState(m_roleTree, m_roleGroups[Trees], TVIS_EXPANDED) & TVIS_EXPANDED),
                "keyboard-tree-collapse");
            ::SendMessageW(m_hWnd, kPreviewSelect, THEME_COLOR_SELECTION_TEXT, 0);
            checkInteraction(TreeView_GetSelection(m_roleTree) == m_roleItems[THEME_COLOR_SELECTION_TEXT] &&
                (TreeView_GetItemState(m_roleTree, m_roleGroups[Trees], TVIS_EXPANDED) & TVIS_EXPANDED),
                "keyboard-tree-reveal-role");
            const auto roleCount = [&]() {
                return std::count_if(std::begin(m_roleItems), std::end(m_roleItems), [](HTREEITEM item) { return item != nullptr; });
            };
            checkpoint(16);
            TraceThemeDesignerTest(mode, "filter-start");
            ::SetWindowTextW(m_roleFilter, L"selectionBackground");
            ::UpdateWindow(m_roleTree);
            TraceThemeDesignerTest(mode, "filter-ready");
            passed = roleCount() == 1 && m_roleItems[THEME_COLOR_SELECTION_BACKGROUND] &&
                TreeView_GetParent(m_roleTree, m_roleItems[THEME_COLOR_SELECTION_BACKGROUND]) == m_roleGroups[Trees] && passed;
            ::SendMessageW(m_hWnd, kPreviewSelect, THEME_COLOR_TEXT, 0);
            passed = ::GetWindowTextLengthW(m_roleFilter) == 0 &&
                roleCount() == kFirstDetailedXmlRole && passed;
            ::SendMessageW(m_changedRoles, BM_SETCHECK, BST_CHECKED, 0);
            RefreshRoleTree();
            const auto changedCount = roleCount();
            passed = changedCount < THEME_COLOR_COUNT && (editable || changedCount == 0) && passed;
            ::SendMessageW(m_changedRoles, BM_SETCHECK, BST_UNCHECKED, 0);
            RefreshRoleTree();
            PreviewColors(keyboardAfter);
            for(int role = 0; role < THEME_COLOR_COUNT; ++role)
                passed = keyboardBefore[role] == keyboardAfter[role] && passed;
            m_previewContext = -1;
            ::SendMessageW(m_previewMode, CB_SETCURSEL, 0, 0);
            OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
            checkInteraction(PreviewControlShown(m_roleTree) && PreviewControlShown(m_preview) && tabOrderValid(true),
                "keyboard-reflow-tab-order");
            checkpoint(32);
            if(previousFocus && ::IsWindow(previousFocus)) ::SetFocus(previousFocus);
            CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).SetCurSel(originalRole);
            m_page.m_paletteRole.SetCurSel(originalRole);
            RECT window = {}, oldPreview = {}, newPreview = {};
            MINMAXINFO limits = {}; ::SendMessageW(m_hWnd, WM_GETMINMAXINFO, 0, reinterpret_cast<LPARAM>(&limits));
            passed = limits.ptMinTrackSize.x == m_minTrack.cx && limits.ptMinTrackSize.y == m_minTrack.cy &&
                m_minTrack.cx > 0 && m_minTrack.cy > 0 && passed;
            ::GetWindowRect(m_hWnd, &window); ::GetWindowRect(m_preview, &oldPreview);
            const bool startedWide = m_rolesBesidePreview;
            RECT initialCanvas = {};
            ::GetClientRect(m_preview, &initialCanvas);
            const auto initialFrame = PreviewFrameAt(initialCanvas.right, initialCanvas.bottom);
            auto previewKeepsFrameMetrics = [&]() {
                RECT area = {}; ::GetClientRect(m_preview, &area);
                const int width = area.right - area.left, height = area.bottom - area.top;
                const auto frame = PreviewFrameAt(width, height);
                const auto parts = PreviewParts(width, height, Description);
                const POINT title = {width / 2, frame.title.bottom / 2};
                const int hit = PreviewHitTest(title, parts);
                return width > 0 && frame.work.bottom > frame.work.top && frame.status.bottom == height &&
                    frame.title.bottom == initialFrame.title.bottom && frame.menu.bottom == initialFrame.menu.bottom &&
                    frame.commands.bottom == initialFrame.commands.bottom && frame.scripts.bottom == initialFrame.scripts.bottom &&
                    hit >= 0 && parts[hit].role == THEME_COLOR_CONTROL;
            };
            unsigned resizeAudit = previewKeepsFrameMetrics() ? 1U : 0U;
            ::SetWindowPos(m_hWnd, NULL, 0, 0, window.right - window.left + 200, window.bottom - window.top,
                SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            if(previewKeepsFrameMetrics()) resizeAudit |= 2U;
            ::SetWindowPos(m_hWnd, NULL, 0, 0, window.right - window.left, window.bottom - window.top + 100,
                SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            if(previewKeepsFrameMetrics()) resizeAudit |= 4U;
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteResizeAudit", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(resizeAudit)));
            passed = resizeAudit == 7U && passed;
            ::SetWindowPos(m_hWnd, NULL, 0, 0, window.right - window.left + 80, window.bottom - window.top + 60,
                SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            ::GetWindowRect(m_preview, &newPreview);
            if(startedWide == m_rolesBesidePreview) {
                passed = newPreview.right - newPreview.left > oldPreview.right - oldPreview.left &&
                    newPreview.bottom - newPreview.top > oldPreview.bottom - oldPreview.top && passed;
            } else {
                const int minimum = UiMetrics::ScaleForDpi(300, UiMetrics::DpiForWindow(m_hWnd));
                passed = newPreview.right - newPreview.left >= minimum && previewKeepsFrameMetrics() && passed;
            }
            checkpoint(128);
            ::SetWindowPos(m_hWnd, NULL, 0, 0, window.right - window.left, window.bottom - window.top,
                SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            const bool links = VerifyInteractivePreviews();
            const bool readOnly = VerifyReadOnlyPreviews();
            const bool dividers = VerifyPaneDividers();
            passed = VerifyThemeCatalog() && passed;
            const UINT_PTR previewChecks = (links ? 1U : 0U) | (readOnly ? 2U : 0U) | (dividers ? 4U : 0U);
            ::SetPropW(m_page.m_hWnd, L"FBE.PalettePreviewChecks", reinterpret_cast<HANDLE>(previewChecks));
            passed = previewChecks == 7U && passed;
            const DWORD gdiBefore = ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
            for(int iteration = 0; iteration < 40; ++iteration) {
                ::SendMessageW(m_hWnd, kPreviewSelect, iteration % THEME_COLOR_COUNT, 0);
                ::RedrawWindow(m_preview, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
            }
            const DWORD gdiAfter = ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
            passed = gdiAfter <= gdiBefore + 2 && passed;
            checkpoint(256);
            CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).SetCurSel(originalRole);
            m_page.m_paletteRole.SetCurSel(originalRole);
            RefreshColorInfo();
            if(mode == 2 && editable) {
                const int originalIndex = m_startAccepted - INTERFACE_PALETTE_COUNT;
                COLORREF expected[THEME_COLOR_COUNT] = {}, actual[THEME_COLOR_COUNT] = {};
                if(originalIndex < 0 || originalIndex >= static_cast<int>(m_startCustom.size())) passed = false;
                else {
                    ThemeManager::PreviewColors(static_cast<InterfaceTheme>(m_page.m_acceptedThemeIndex), INTERFACE_PALETTE_CLASSIC, &m_startCustom[originalIndex], expected);
                    BOOL resetHandled = FALSE; OnResetChanges(BN_CLICKED, kResetChangesId, m_resetChanges, resetHandled);
                    PreviewColors(actual);
                    for(int role = 0; role < THEME_COLOR_COUNT; ++role) passed = expected[role] == actual[role] && passed;
                }
            }
            checkpoint(512);
            if(mode == 2) {
                const DWORD beforeDpi = ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
                const DWORD beforeDpiUser = ::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS);
                passed = VerifySimulatedDpiLayout() && passed;
                RECT suggested = {}; ::GetWindowRect(m_hWnd, &suggested);
                for(int iteration = 0; iteration < 30; ++iteration) {
                    const UINT dpi = iteration % 2 ? 96 : 120;
                    m_testLayoutDpi = dpi;
                    ::SendMessageW(m_hWnd, WM_DPICHANGED, MAKEWPARAM(dpi, dpi), reinterpret_cast<LPARAM>(&suggested));
                    passed = m_scaledFont && reinterpret_cast<HFONT>(::SendMessageW(m_resetChanges, WM_GETFONT, 0, 0)) == m_scaledFont &&
                        ::SendMessageW(m_roleTree, TVM_GETITEMHEIGHT, 0, 0) == (UiMetrics::ScaleForDpi(kRoleRowHeight, dpi) & ~1) && passed;
                }
                m_testLayoutDpi = 0;
                const UINT actualDpi = UiMetrics::DpiForWindow(m_hWnd);
                ::SendMessageW(m_hWnd, WM_DPICHANGED, MAKEWPARAM(actualDpi, actualDpi), reinterpret_cast<LPARAM>(&suggested));
                const DWORD afterDpi = ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
                const DWORD afterDpiUser = ::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS);
                ::SetPropW(m_page.m_hWnd, L"FBE.PaletteGdiBefore", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(beforeDpi)));
                ::SetPropW(m_page.m_hWnd, L"FBE.PaletteGdiAfter", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(afterDpi)));
                ::SetPropW(m_page.m_hWnd, L"FBE.PaletteUserBefore", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(beforeDpiUser)));
                ::SetPropW(m_page.m_hWnd, L"FBE.PaletteUserAfter", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(afterDpiUser)));
                passed = afterDpi <= beforeDpi + 2 && afterDpiUser <= beforeDpiUser + 2 && passed;
            }
            wchar_t capturePath[MAX_PATH] = {};
            const DWORD captureLength = ::GetEnvironmentVariableW(L"FBE_NEXT_PALETTE_PREVIEW_CAPTURE", capturePath, _countof(capturePath));
            if(mode == 2 && captureLength > 0 && captureLength < _countof(capturePath)) {
                RECT frame = {}; ::GetWindowRect(m_hWnd, &frame);
                CImage image;
                if(image.Create(frame.right - frame.left, frame.bottom - frame.top, 32)) {
                    HDC dc = image.GetDC();
                    const bool captured = dc && ::PrintWindow(m_hWnd, dc, 0);
                    if(dc) image.ReleaseDC();
                    if(captured) image.Save(capturePath);
                }
            }
            wchar_t artifactDirectory[MAX_PATH] = {};
            const DWORD artifactLength = ::GetEnvironmentVariableW(L"FBE_NEXT_PALETTE_EXAMPLES_DIR", artifactDirectory, _countof(artifactDirectory));
            if(mode == 2 && artifactLength > 0 && artifactLength < _countof(artifactDirectory))
                passed = CapturePaletteExamples(artifactDirectory) && passed;
        } else passed = false;
        checkpoint(64);
        ::SetPropW(m_page.m_hWnd, L"FBE.PaletteInteractionAudit", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(audit)));
        ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(passed ? 1 : 2));
        PostMessage(WM_COMMAND, MAKEWPARAM(IDCANCEL, BN_CLICKED), reinterpret_cast<LPARAM>(GetDlgItem(IDCANCEL).m_hWnd));
        return 0;
    }
