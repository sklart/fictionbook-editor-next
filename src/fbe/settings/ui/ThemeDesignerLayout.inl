    void RestoreWindowGeometry()
    {
        const CString path = U::GetSettingsDir() + L"PaletteEditor.ini";
        wchar_t value[128] = {};
        ::GetPrivateProfileStringW(L"Window", L"PaneWidths", L"", value, _countof(value), path);
        int themeWidth = 0, inspectorWidth = 0;
        if(swscanf_s(value, L"%d %d", &themeWidth, &inspectorWidth) == 2 &&
            themeWidth >= 0 && themeWidth <= 16384 && inspectorWidth >= 0 && inspectorWidth <= 16384) {
            m_panePreference[0] = themeWidth;
            m_panePreference[1] = inspectorWidth;
        }
        ::GetPrivateProfileStringW(L"Window", L"Placement", L"", value, _countof(value), path);
        int left = 0, top = 0, width = 0, height = 0, maximized = 0;
        if(swscanf_s(value, L"%d %d %d %d %d", &left, &top, &width, &height, &maximized) != 5 ||
            width <= 0 || height <= 0 || width > 32767 || height > 32767 ||
            left < -32767 || left > 32767 || top < -32767 || top > 32767)
            return;
        const POINT savedOrigin = {left, top};
        MONITORINFO monitor = {sizeof(monitor)};
        if(!::GetMonitorInfoW(::MonitorFromPoint(savedOrigin, MONITOR_DEFAULTTONEAREST), &monitor))
            return;
        const RECT& work = monitor.rcWork;
        width = min(max(width, static_cast<int>(m_minTrack.cx)), work.right - work.left);
        height = min(max(height, static_cast<int>(m_minTrack.cy)), work.bottom - work.top);
        left = max(work.left, min(left, work.right - width));
        top = max(work.top, min(top, work.bottom - height));
        m_layoutActive = true;
        ::SetWindowPos(m_hWnd, NULL, left, top, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
        if(maximized == 1) ShowWindow(SW_MAXIMIZE);
        m_layoutActive = false;
        FitLocalizedLayout(false);
    }

    void SaveWindowGeometry()
    {
        WINDOWPLACEMENT placement = {sizeof(placement)};
        if(!GetWindowPlacement(&placement)) return;
        const bool maximized = IsZoomed() != FALSE;
        RECT bounds = {};
        if(maximized) {
            bounds = placement.rcNormalPosition;
            MONITORINFO monitor = {sizeof(monitor)};
            if(::GetMonitorInfoW(::MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST), &monitor))
                ::OffsetRect(&bounds, monitor.rcWork.left - monitor.rcMonitor.left, monitor.rcWork.top - monitor.rcMonitor.top);
        } else if(!GetWindowRect(&bounds)) {
            return;
        }
        CString value;
        value.Format(L"%ld %ld %ld %ld %d", bounds.left, bounds.top, bounds.right - bounds.left, bounds.bottom - bounds.top, maximized ? 1 : 0);
        const CString path = U::GetSettingsDir() + L"PaletteEditor.ini";
        const auto writeChanged = [&](LPCWSTR key) {
            wchar_t stored[128] = {};
            ::GetPrivateProfileStringW(L"Window", key, L"", stored, _countof(stored), path);
            if(value != stored) ::WritePrivateProfileStringW(L"Window", key, value, path);
        };
        writeChanged(L"Placement");
        value.Format(L"%d %d", m_panePreference[0], m_panePreference[1]);
        writeChanged(L"PaneWidths");
    }

    void PublishAuditMetrics()
    {
        wchar_t enabled[4] = {};
        if(::GetEnvironmentVariableW(L"FBE_NEXT_SETTINGS_LAYOUT_AUDIT", enabled, _countof(enabled)) != 1 || enabled[0] != L'1') return;
        for(HWND child = ::GetWindow(m_hWnd, GW_CHILD); child; child = ::GetWindow(child, GW_HWNDNEXT)) {
            if(child == m_paneDividers[0] || child == m_paneDividers[1]) continue;
            wchar_t kind[32] = {}; ::GetClassNameW(child, kind, _countof(kind));
            const bool button = _wcsicmp(kind, L"Button") == 0, label = _wcsicmp(kind, L"Static") == 0;
            if(!button && !label) continue;
            const int length = ::GetWindowTextLengthW(child); if(length <= 0) continue;
            CString text; ::GetWindowTextW(child, text.GetBuffer(length + 1), length + 1); text.ReleaseBuffer();
            RECT bounds = {}; ::GetClientRect(child, &bounds);
            const int inset = max(2, static_cast<int>(UiMetrics::DpiForWindow(child) / 48));
            RECT measured = {0, 0, max(1, static_cast<int>(bounds.right) - 2 * inset), 0};
            HDC dc = ::GetDC(child); if(!dc) continue;
            HFONT font = reinterpret_cast<HFONT>(::SendMessageW(child, WM_GETFONT, 0, 0));
            HGDIOBJ previous = font ? ::SelectObject(dc, font) : NULL;
            ::DrawTextW(dc, text, text.GetLength(), &measured, DT_CALCRECT | (label ? DT_WORDBREAK : DT_SINGLELINE));
            if(previous) ::SelectObject(dc, previous); ::ReleaseDC(child, dc);
            ::SetPropW(child, L"FBE_AUDIT_TEXT_WIDTH", reinterpret_cast<HANDLE>(static_cast<INT_PTR>(measured.right + 1)));
            ::SetPropW(child, L"FBE_AUDIT_TEXT_HEIGHT", reinterpret_cast<HANDLE>(static_cast<INT_PTR>(measured.bottom + 1)));
        }
    }
    static CString ContrastLayoutSample()
    {
        CString warning = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.contrast_low",
            L"Warning: some text may be difficult to read against its background.");
        CString suggestion;
        suggestion.Format(FbeLoadRuntimeStringByKey(L"fbe.settings.palette.contrast_suggestion",
            L"Try text %s on background %s."), L"#000000", L"#FFFFFF");
        return warning + L" (1.00:1)\n" + suggestion;
    }

    void FitLocalizedLayout(bool resizeWindow = true)
    {
        if(m_layoutActive) return;
        resizeWindow = resizeWindow && !IsZoomed();
        m_layoutActive = true;
        const UINT dpi = m_testLayoutDpi ? m_testLayoutDpi : UiMetrics::DpiForWindow(m_hWnd);
        const int margin = UiMetrics::ScaleForDpi(dpi >= 144 ? 6 : 8, dpi);
        RECT client = {}, window = {}; ::GetClientRect(m_hWnd, &client); ::GetWindowRect(m_hWnd, &window);
        MONITORINFO monitor = {sizeof(monitor)};
        ::GetMonitorInfoW(::MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST), &monitor);
        if(m_testLayoutDpi) monitor.rcWork = m_testWorkArea;
        const int workHeight = monitor.rcWork.bottom - monitor.rcWork.top - (window.bottom - window.top - client.bottom);
        const bool compact = dpi >= 144 && workHeight < UiMetrics::ScaleForDpi(360, dpi);
        const int gap = max(1, UiMetrics::ScaleForDpi(dpi >= 144 ? 2 : 3, dpi) - (compact ? 1 : 0));
        HDC dc = ::GetDC(m_hWnd);
        HFONT font = reinterpret_cast<HFONT>(::SendMessageW(m_resetChanges, WM_GETFONT, 0, 0));
        if(!font) font = reinterpret_cast<HFONT>(::SendMessageW(m_hWnd, WM_GETFONT, 0, 0));
        HGDIOBJ oldFont = dc && font ? ::SelectObject(dc, font) : NULL;
        int buttonTextWidth = 0, copyTextWidth = 0, labelWidth = 0, detailsLabelWidth = 0, descriptionLabelWidth = 0;
        int changedRolesWidth = UiMetrics::ScaleForDpi(24, dpi);
        int fontHeight = UiMetrics::ScaleForDpi(16, dpi);
        if(dc) {
            TEXTMETRICW metrics = {}; if(::GetTextMetricsW(dc, &metrics)) fontHeight = metrics.tmHeight;
            for(int id : {IDC_PALETTE_IMPORT, IDC_PALETTE_EXPORT, IDC_PALETTE_RENAME, IDC_PALETTE_DELETE,
                IDC_PALETTE_CHOOSE_COLOR, IDC_PALETTE_RESET_COLOR, kResetChangesId, kNewThemeId, kThemeFolderId, kVariantActionsId, IDOK, IDCANCEL}) {
                CString text; GetDlgItemText(id, text); SIZE extent = {};
                if(::GetTextExtentPoint32W(dc, text, text.GetLength(), &extent)) buttonTextWidth = max(buttonTextWidth, static_cast<int>(extent.cx));
            }
            CString copyText; GetDlgItemText(IDC_INTERFACE_PALETTE_COPY, copyText); SIZE copyExtent = {};
            if(::GetTextExtentPoint32W(dc, copyText, copyText.GetLength(), &copyExtent)) copyTextWidth = copyExtent.cx;
            CString changedRolesText; CWindow(m_changedRoles).GetWindowText(changedRolesText);
            SIZE changedRolesExtent = {};
            if(::GetTextExtentPoint32W(dc, changedRolesText, changedRolesText.GetLength(), &changedRolesExtent))
                changedRolesWidth += changedRolesExtent.cx;
            CString text; GetDlgItemText(IDC_PALETTE_ROLE_LABEL, text); SIZE extent = {};
            if(::GetTextExtentPoint32W(dc, text, text.GetLength(), &extent)) labelWidth = extent.cx;
            CWindow(m_descriptionLayoutLabel).GetWindowText(text);
            if(::GetTextExtentPoint32W(dc, text, text.GetLength(), &extent)) descriptionLabelWidth = extent.cx + gap;
            for(int id : PaletteDetails::labels) {
                GetDlgItemText(id, text);
                if(::GetTextExtentPoint32W(dc, text, text.GetLength(), &extent))
                    detailsLabelWidth = max(detailsLabelWidth, static_cast<int>(extent.cx) + margin);
            }
        }
        if(oldFont) ::SelectObject(dc, oldFont); if(dc) ::ReleaseDC(m_hWnd, dc);
        labelWidth += margin; // Leave room for text overhang and static-control padding.
        const int buttonWidth = max(UiMetrics::ScaleForDpi(95, dpi), buttonTextWidth + 2 * margin);
        // At high DPI a 20-DIP minimum for every inspector row can push the
        // dialog below a small work area. Preserve text padding while allowing
        // the rows to use a slightly more compact minimum.
        const int lineHeight = max(UiMetrics::ScaleForDpi(dpi >= 144 ? 18 : 20, dpi), fontHeight + 2 * gap);
        if(m_themeList) {
            CComboBox list(m_themeList);
            list.SetItemHeight(0, lineHeight);
            list.SetItemHeight(-1, lineHeight - 4);
        }
        if(!m_catalogThemes.empty() && m_themeImageDpi != dpi) RefreshThemeList();
        const int screenWidth = monitor.rcWork.right - monitor.rcWork.left - (window.right - window.left - client.right);
        const int desiredWidth = max(UiMetrics::ScaleForDpi(760, dpi), max(static_cast<int>(client.right), max(2 * buttonWidth + 3 * margin,
            labelWidth + UiMetrics::ScaleForDpi(140, dpi) + 3 * margin)));
        const int width = resizeWindow ? min(desiredWidth, max(1, screenWidth)) : max(1, static_cast<int>(client.right));
        const int right = width - margin;
        int y = margin;
        auto place = [&](int id, int x, int top, int w, int h) {
            ::SetWindowPos(GetDlgItem(id), NULL, x, top, max(1, w), max(1, h), SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
        };
        const int minimumInspector = max(2 * buttonWidth + gap, labelWidth + UiMetrics::ScaleForDpi(140, dpi) + gap);
        const int minimumThemes = max(2 * buttonWidth + gap, copyTextWidth + 2 * margin);
        const int dividerWidth = UiMetrics::ScaleForDpi(9, dpi);
        const int minimumPreview = UiMetrics::ScaleForDpi(kWidePreviewWidth, dpi);
        const auto panes = AppearancePreviewLayout::CalculateDesignerPanes(right - margin, dividerWidth,
            {minimumThemes, minimumInspector, minimumPreview},
            UiMetrics::ScaleForDpi(m_panePreference[0], dpi),
            UiMetrics::ScaleForDpi(m_panePreference[1] ? m_panePreference[1] : 340, dpi));
        const bool threeColumns = panes.preview > 0;
        const int compactWidth = max(2, right - margin - dividerWidth);
        const int compactInspectorMinimum = min(minimumInspector, compactWidth / 2);
        const int compactPreviewMinimum = min(minimumPreview, compactWidth - compactInspectorMinimum);
        const int compactInspector = max(compactInspectorMinimum, min(compactWidth - compactPreviewMinimum,
            UiMetrics::ScaleForDpi(m_panePreference[1] ? m_panePreference[1] : 340, dpi)));
        const int managementWidth = panes.themes;
        const int managementRight = threeColumns ? margin + managementWidth : right;
        m_paneWidth[0] = panes.themes;
        m_paneWidth[1] = threeColumns ? panes.inspector : compactInspector;
        m_paneMinimum[0] = minimumThemes;
        m_paneMinimum[1] = threeColumns ? minimumInspector : compactInspectorMinimum;
        const int excess = max(0, panes.preview - minimumPreview);
        m_paneMaximum[0] = panes.themes + excess;
        m_paneMaximum[1] = threeColumns ? panes.inspector + excess : compactWidth - compactPreviewMinimum;

        const bool complex = CurrentComplexTheme() != nullptr;
        GetDlgItem(IDC_PALETTE_CURRENT).ShowWindow(SW_HIDE);
        ::ShowWindow(m_complexVariant, complex ? SW_SHOWNA : SW_HIDE);
        ::ShowWindow(m_variantActions, complex ? SW_SHOWNA : SW_HIDE);
        ::ShowWindow(m_themeTree, threeColumns ? SW_SHOWNA : SW_HIDE);
        ::ShowWindow(m_themeList, threeColumns ? SW_HIDE : SW_SHOWNA);
        if(threeColumns) {
            const int themeTreeHeight = max(4 * lineHeight,
                static_cast<int>(client.bottom) - (complex ? 10 : 8) * (lineHeight + gap) - 3 * margin);
            place(kThemeTreeId, margin, y, managementWidth, themeTreeHeight); y += themeTreeHeight + gap;
            if(complex) {
                place(kComplexVariantId, margin, y, managementWidth, 5 * lineHeight);
                y += lineHeight + gap;
                place(kVariantActionsId, margin, y, managementWidth, lineHeight);
                y += lineHeight + gap;
            }
            place(kNewThemeId, margin, y, (managementWidth - gap) / 2, lineHeight);
            place(kThemeFolderId, margin + (managementWidth + gap) / 2, y, (managementWidth - gap) / 2, lineHeight);
        } else {
            const int actionsLeft = managementRight - 2 * buttonWidth - gap;
            place(kThemeListId, margin, y, actionsLeft - gap - margin, 12 * lineHeight);
            place(kNewThemeId, actionsLeft, y, buttonWidth, lineHeight);
            place(kThemeFolderId, actionsLeft + buttonWidth + gap, y, buttonWidth, lineHeight);
        }
        y += lineHeight + gap;
        const int ids[] = { kCloneThemeId, IDC_PALETTE_DELETE, IDC_PALETTE_IMPORT, IDC_PALETTE_EXPORT };
        const int perRow = threeColumns ? 2 : 4;
        const int actionWidth = (managementRight - margin - (perRow - 1) * gap) / perRow;
        for(int action = 0; action < static_cast<int>(_countof(ids)); ++action) {
            const int x = margin + (action % perRow) * (actionWidth + gap);
            const int top = y + (action / perRow) * (lineHeight + gap);
            place(ids[action], x, top, actionWidth, lineHeight);
        }
        y += static_cast<int>(_countof(ids)) / perRow * (lineHeight + gap);
        if(complex && !threeColumns) {
            place(kComplexVariantId, margin, y, managementRight - margin - buttonWidth - gap, 5 * lineHeight);
            place(kVariantActionsId, managementRight - buttonWidth, y, buttonWidth, lineHeight);
            y += lineHeight + gap;
        }
        const int managementBottom = y + (threeColumns ? lineHeight + gap : 0);
        if(threeColumns) y = margin;
        const int availablePreviewHeight = workHeight - y - lineHeight - 2 * margin;
        // Reserve room for the explanatory text as well as a usable preview.
        // Otherwise the built-in scheme and first-use help can leave a tiny
        // thumbnail even though the monitor has space for a larger dialog.
        const int previewHeight = resizeWindow ? max(UiMetrics::ScaleForDpi(120, dpi), min(UiMetrics::ScaleForDpi(360, dpi), availablePreviewHeight)) :
            max(UiMetrics::ScaleForDpi(120, dpi), static_cast<int>(client.bottom) - y - lineHeight - 2 * margin);
        const int inspectorColumn = managementRight + dividerWidth;
        const int previewWidth = threeColumns ? panes.preview : compactWidth - compactInspector;
        const int previewLeft = right - previewWidth;
        auto staticHeight = [&](HWND control) {
            CString caption; const int length = ::GetWindowTextLengthW(control);
            if(length > 0) { ::GetWindowTextW(control, caption.GetBuffer(length + 1), length + 1); caption.ReleaseBuffer(); }
            RECT measured = {0, 0, previewWidth, 0}; HDC textDc = ::GetDC(control);
            if(textDc) {
                HFONT textFont = reinterpret_cast<HFONT>(::SendMessageW(control, WM_GETFONT, 0, 0));
                HGDIOBJ previous = textFont ? ::SelectObject(textDc, textFont) : NULL;
                ::DrawTextW(textDc, caption, caption.GetLength(), &measured, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
                if(previous) ::SelectObject(textDc, previous); ::ReleaseDC(control, textDc);
            }
            return max(lineHeight, static_cast<int>(measured.bottom) + gap);
        };
        int previewY = y;
        if(m_builtinNote && (::GetWindowLongPtrW(m_builtinNote, GWL_STYLE) & WS_VISIBLE)) {
            const int height = staticHeight(m_builtinNote);
            ::SetWindowPos(m_builtinNote, NULL, previewLeft, previewY, previewWidth, height, SWP_NOZORDER | SWP_NOACTIVATE);
            previewY += height + gap;
        }
        if(threeColumns && complex) place(IDC_INTERFACE_PALETTE_COPY, margin, managementBottom - lineHeight - gap, managementWidth, lineHeight);
        else if(complex) {
            place(IDC_INTERFACE_PALETTE_COPY, previewLeft, previewY, previewWidth, lineHeight);
            previewY += lineHeight + gap;
        }
        const int helpWidth = lineHeight;
        const int selectorWidth = max(1, previewWidth - helpWidth - gap);
        ::ShowWindow(m_previewMode, SW_HIDE);
        ::ShowWindow(m_previewTabs, SW_SHOWNA);
        ::SetWindowPos(m_previewTabs, NULL, previewLeft, previewY, selectorWidth, lineHeight, SWP_NOZORDER | SWP_NOACTIVATE);
        ::SetWindowPos(m_helpButton, NULL, previewLeft + previewWidth - helpWidth, previewY, helpWidth, lineHeight, SWP_NOZORDER | SWP_NOACTIVATE);
        int selectorHeight = lineHeight;
        if(m_previewTabs) {
            RECT activeTab = {};
            for(int view = 0; view < TabCtrl_GetItemCount(m_previewTabs); ++view) {
                RECT item = {};
                if(TabCtrl_GetItemRect(m_previewTabs, view, &item)) activeTab.bottom = max(activeTab.bottom, item.bottom);
            }
            selectorHeight = max(lineHeight, static_cast<int>(activeTab.bottom));
            ::SetWindowPos(m_previewTabs, NULL, 0, 0, selectorWidth, selectorHeight, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        previewY += selectorHeight + gap;
        if(m_descriptionLayoutLabel && m_descriptionLayoutChoice) {
            const bool showDescription = DescriptionChoiceVisible();
            ::ShowWindow(m_descriptionLayoutLabel, showDescription ? SW_SHOWNA : SW_HIDE);
            m_descriptionLayoutChoice.ShowWindow(showDescription ? SW_SHOWNA : SW_HIDE);
            if(showDescription) {
                const int descriptionWidth = min(previewWidth / 2, descriptionLabelWidth);
                const UINT flags = SWP_NOZORDER | SWP_NOACTIVATE;
                ::SetWindowPos(m_descriptionLayoutLabel, nullptr, previewLeft, previewY, descriptionWidth, lineHeight, flags);
                m_descriptionLayoutChoice.SetWindowPos(nullptr, previewLeft + descriptionWidth + gap, previewY,
                    max(1, previewWidth - descriptionWidth - gap), 5 * lineHeight, flags);
                previewY += lineHeight + gap;
            }
        }
        if(m_helpText && (::GetWindowLongPtrW(m_helpText, GWL_STYLE) & WS_VISIBLE)) {
            const int height = staticHeight(m_helpText);
            ::SetWindowPos(m_helpText, NULL, previewLeft, previewY, previewWidth, height, SWP_NOZORDER | SWP_NOACTIVATE);
            previewY += height + gap;
        }
        const int previewAvailableHeight = max(1, y + previewHeight - previewY);
        const UINT previewFlags = SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS;
        ::SetWindowPos(m_preview, NULL, previewLeft, previewY, previewWidth, previewAvailableHeight, previewFlags);
        PositionXmlSample();
        const int previewBottom = y + previewHeight;
        const int inspectorLeft = threeColumns ? inspectorColumn : margin;
        const int inspectorWidth = m_paneWidth[1];
        m_rolesBesidePreview = threeColumns;
        const int minimumRoles = UiMetrics::ScaleForDpi(threeColumns ? 90 : 44, dpi);
        const int variantRowHeight = HasBothVariants() ? lineHeight + gap : 0;
        int contrastHeight = (threeColumns ? 4 : 2) * fontHeight + 2 * margin;
        HDC contrastDc = ::GetDC(m_hWnd);
        if(contrastDc) {
            const HGDIOBJ previousFont = font ? ::SelectObject(contrastDc, font) : nullptr;
            RECT measure = {0, 0, max(1, inspectorWidth), 0};
            const CString warning = ContrastLayoutSample();
            ::DrawTextW(contrastDc, warning, warning.GetLength(), &measure, DT_CALCRECT | DT_WORDBREAK);
            contrastHeight = max(contrastHeight, static_cast<int>(measure.bottom));
            if(previousFont) ::SelectObject(contrastDc, previousFont);
            ::ReleaseDC(m_hWnd, contrastDc);
        }
        const bool inlineDetails = threeColumns;
        if(inlineDetails) detailsLabelWidth = min(detailsLabelWidth, inspectorWidth / 2);
        for(int i = 0; i < _countof(PaletteDetails::fields); ++i) {
            auto field = GetDlgItem(PaletteDetails::fields[i]);
            const bool hadFocus = field.m_hWnd == ::GetFocus();
            GetDlgItem(PaletteDetails::labels[i]).ShowWindow(inlineDetails ? SW_SHOWNA : SW_HIDE);
            field.ShowWindow(inlineDetails ? SW_SHOWNA : SW_HIDE);
            if(!inlineDetails && hadFocus) GetDlgItem(IDC_PALETTE_RENAME).SetFocus();
            if(inlineDetails) {
                const int height = i == 2 ? 2 * lineHeight : lineHeight;
                place(PaletteDetails::labels[i], inspectorLeft, y, detailsLabelWidth, lineHeight);
                place(PaletteDetails::fields[i], inspectorLeft + detailsLabelWidth, y, inspectorWidth - detailsLabelWidth, height);
                y += height + gap;
            }
        }
        GetDlgItem(IDC_PALETTE_RENAME).ShowWindow(inlineDetails ? SW_HIDE : SW_SHOWNA);
        const int propertiesWidth = inlineDetails ? 0 : min(buttonWidth, inspectorWidth / 2);
        if(propertiesWidth) place(IDC_PALETTE_RENAME, inspectorLeft + inspectorWidth - propertiesWidth, y, propertiesWidth, lineHeight);
        place(kInspectorTabsId, inspectorLeft, y, inspectorWidth - propertiesWidth - (propertiesWidth ? gap : 0), lineHeight);
        y += lineHeight + gap;
        if(FontsPageVisible()) {
            RefreshFontsPanel(dpi);
            y = m_fontPanel.Place(inspectorLeft, y, inspectorWidth, lineHeight, gap);
        } else if(CodePageVisible()) {
            const int viewerHeight = max(5 * lineHeight,
                static_cast<int>(client.bottom) - y - 6 * (lineHeight + gap) - 2 * margin);
            y = m_codePanel.Place(inspectorLeft, y, inspectorWidth, lineHeight, gap, viewerHeight);
        } else {
            const int belowRoles = 7 * (lineHeight + gap) + contrastHeight + 2 * margin + variantRowHeight;
            const int rolePanelHeight = max(minimumRoles, static_cast<int>(client.bottom) - y - belowRoles);
            PlaceRoleTree(inspectorLeft, y, inspectorWidth, rolePanelHeight, lineHeight, gap, changedRolesWidth);
            y += rolePanelHeight + gap;
            ::SetWindowPos(m_roleDescription, NULL, inspectorLeft, y, inspectorWidth, lineHeight, SWP_NOZORDER | SWP_NOACTIVATE); y += lineHeight + gap;
            ::SetWindowPos(m_hex, NULL, inspectorLeft, y, inspectorWidth, lineHeight, SWP_NOZORDER | SWP_NOACTIVATE); y += lineHeight + gap;
            ::SetWindowPos(m_colorInfo, NULL, inspectorLeft, y, inspectorWidth, 2 * lineHeight, SWP_NOZORDER | SWP_NOACTIVATE); y += 2 * lineHeight + gap;
            if(variantRowHeight) {
                ::SetWindowPos(m_variantColors, NULL, inspectorLeft, y, inspectorWidth, lineHeight, SWP_NOZORDER | SWP_NOACTIVATE);
                y += variantRowHeight;
            }
            ::SetWindowPos(m_recentLabel, NULL, inspectorLeft, y, inspectorWidth / 2, lineHeight, SWP_NOZORDER | SWP_NOACTIVATE);
            ::SetWindowPos(m_recent, NULL, inspectorLeft + inspectorWidth / 2, y, inspectorWidth - inspectorWidth / 2, 7 * lineHeight, SWP_NOZORDER | SWP_NOACTIVATE); y += lineHeight + gap;
            place(IDC_PALETTE_CHOOSE_COLOR, inspectorLeft, y, (inspectorWidth - gap) / 2, lineHeight);
            place(IDC_PALETTE_RESET_COLOR, inspectorLeft + (inspectorWidth + gap) / 2, y, (inspectorWidth - gap) / 2, lineHeight); y += lineHeight + gap;
            place(IDC_PALETTE_CONTRAST, inspectorLeft, y, inspectorWidth, contrastHeight);
            y += contrastHeight;
        }
        UpdateInspectorVisibility();
        y = max(max(previewBottom, managementBottom), y) + margin;
        for(int pane = 0; pane < 2; ++pane) {
            const bool show = threeColumns || pane == 1;
            ::ShowWindow(m_paneDividers[pane], show ? SW_SHOWNA : SW_HIDE);
            if(show) {
                const int top = threeColumns ? margin : managementBottom;
                place(kFirstDividerId + pane, pane == 0 ? managementRight : previewLeft - dividerWidth,
                    top, dividerWidth, y - margin - top);
            }
        }
        place(kResetChangesId, margin, y, buttonWidth, lineHeight);
        place(IDOK, right - 2 * buttonWidth - gap, y, buttonWidth, lineHeight);
        place(IDCANCEL, right - buttonWidth, y, buttonWidth, lineHeight); y += lineHeight + margin;
        if(resizeWindow) {
            const int targetWidth = width + window.right - window.left - client.right;
            const int targetHeight = y + window.bottom - window.top - client.bottom;
            m_minTrack.cx = min(targetWidth, monitor.rcWork.right - monitor.rcWork.left);
            m_minTrack.cy = min(targetHeight, monitor.rcWork.bottom - monitor.rcWork.top);
            ::SetWindowPos(m_hWnd, NULL, 0, 0, targetWidth, targetHeight, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        m_layoutActive = false;
        // All artwork is positioned relative to the current client size. GDI
        // must not retain the old layout in the overlapping client region.
        InvalidatePreviewGeometry();
    }
    LRESULT OnGetMinMaxInfo(UINT, WPARAM, LPARAM parameter, BOOL& handled)
    {
        auto* limits = reinterpret_cast<MINMAXINFO*>(parameter);
        if(limits && m_minTrack.cx > 0 && m_minTrack.cy > 0) {
            limits->ptMinTrackSize.x = m_minTrack.cx; limits->ptMinTrackSize.y = m_minTrack.cy;
            handled = TRUE;
            return 0;
        }
        handled = FALSE;
        return 0;
    }
    LRESULT OnDpiChanged(UINT, WPARAM value, LPARAM parameter, BOOL&)
    {
        ClearPreviewHover();
        const UINT dpi = HIWORD(value) ? HIWORD(value) : 96;
        m_minTrack = {};
        HFONT font = UiMetrics::CreateDialogFontForDpi(dpi);
        if(font) {
            ::SendMessageW(m_hWnd, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
            for(HWND child = ::GetWindow(m_hWnd, GW_CHILD); child; child = ::GetWindow(child, GW_HWNDNEXT))
                ::SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
            if(m_scaledFont) ::DeleteObject(m_scaledFont);
            m_scaledFont = font;
        }
        LoadPreviewScriptIcons(dpi);
        if(m_roleTree) {
            ::SendMessageW(m_roleTree, TVM_SETITEMHEIGHT, UiMetrics::ScaleForDpi(kRoleRowHeight, dpi), 0);
            RefreshRoleTree();
        }
        const RECT* suggested = reinterpret_cast<const RECT*>(parameter);
        if(suggested) ::SetWindowPos(m_hWnd, NULL, suggested->left, suggested->top,
            suggested->right - suggested->left, suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
        if(m_preview) FitLocalizedLayout(true);
        if(PreviewMode() == Xml) ConfigureXmlSample();
        return 0;
    }
