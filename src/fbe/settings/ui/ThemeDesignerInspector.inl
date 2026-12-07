    void PlaceRoleTree(int x, int y, int width, int height, int lineHeight, int gap, int changedRolesWidth)
    {
        const int changedWidth = min(changedRolesWidth, max(1, width - gap - width / 4));
        const UINT flags = SWP_NOZORDER | SWP_NOACTIVATE;
        ::SetWindowPos(m_roleFilter, NULL, x, y, max(1, width - changedWidth - gap), lineHeight, flags);
        ::SetWindowPos(m_changedRoles, NULL, x + width - changedWidth, y, max(1, changedWidth), lineHeight, flags);
        ::SetWindowPos(m_roleTree, NULL, x, y + lineHeight + gap, width, max(1, height - lineHeight - gap), flags);
    }

    bool FontsPageVisible() const { return TabCtrl_GetCurSel(m_inspectorTabs) == FontsTab; }
    bool CodePageVisible() const { return TabCtrl_GetCurSel(m_inspectorTabs) == CodeTab; }
    bool ColoursPageVisible() const { return !FontsPageVisible() && !CodePageVisible(); }

    void UpdateInspectorVisibility()
    {
        m_fontPanel.Show(FontsPageVisible());
        m_codePanel.Show(CodePageVisible());
        const int show = ColoursPageVisible() ? SW_SHOWNA : SW_HIDE;
        GetDlgItem(IDC_PALETTE_ROLE_LABEL).ShowWindow(SW_HIDE);
        GetDlgItem(IDC_PALETTE_ROLE).ShowWindow(SW_HIDE);
        for(HWND control : {m_roleDescription, m_hex, m_colorInfo, m_recentLabel, m_recent, GetDlgItem(IDC_PALETTE_CHOOSE_COLOR).m_hWnd,
            GetDlgItem(IDC_PALETTE_RESET_COLOR).m_hWnd, GetDlgItem(IDC_PALETTE_CONTRAST).m_hWnd})
            ::ShowWindow(control, show);
        ::ShowWindow(m_variantColors, ColoursPageVisible() && HasBothVariants() ? SW_SHOWNA : SW_HIDE);
        UpdateRolePanelVisibility();
    }

    void RefreshFontsPanel(UINT dpi)
    {
        const auto* variant = CurrentComplexVariant();
        const auto* fonts = variant && variant->fonts ? &*variant->fonts : nullptr;
        CString body = _Settings.GetFont();
        int size = static_cast<int>(_Settings.GetFontSize());
        if(fonts) {
            if(fonts->bodyFamily) body = fonts->bodyFamily->empty() ? DEFAULT_FONT : fonts->bodyFamily->c_str();
            size = fonts->bodySize.value_or(size);
        }
        const auto font = reinterpret_cast<HFONT>(::SendMessageW(m_hWnd, WM_GETFONT, 0, 0));
        m_fontPanel.EnsureControls(m_hWnd, font, m_inspectorTabs);
        m_fontPanel.Update(fonts, EditableComplexVariant() != nullptr, body, m_xmlConfig.fontName, size, m_xmlConfig.fontSize, font, dpi);
    }

    ThemeDesignerCode::Snapshot BuiltInCode(int row) const
    {
        const auto named = CSettingsGeneralPage::PaletteForRow(row);
        const auto themeId = ThemeManager::NamedPaletteId(named);
        ThemeManager::CustomPalette palette;
        palette.id = L"builtin-" + std::wstring(themeId);
        CString label;
        m_page.m_interfacePalette.GetLBText(row, label);
        palette.name = label.GetString();
        if(!ThemeManager::CopyNamedPaletteColors(named, palette)) {
            palette.base = named == INTERFACE_PALETTE_GRAPHITE ? ThemeManager::CustomPaletteBase::Graphite :
                named == INTERFACE_PALETTE_NAVY ? ThemeManager::CustomPaletteBase::Navy :
                named == INTERFACE_PALETTE_SEPIA ? ThemeManager::CustomPaletteBase::Sepia : ThemeManager::CustomPaletteBase::Light;
            if(named == INTERFACE_PALETTE_CLASSIC)
                palette.systemDarkColors.emplace();
        }
        return ThemeDesignerCode::Interface(palette, L"builtin:" + std::wstring(themeId));
    }

    void RefreshCodePanel()
    {
        const auto font = reinterpret_cast<HFONT>(::SendMessageW(m_hWnd, WM_GETFONT, 0, 0));
        m_codePanel.EnsureControls(m_hWnd, font, m_inspectorTabs);
        std::vector<ThemeDesignerCode::Snapshot> snapshots;
        snapshots.reserve(INTERFACE_PALETTE_COUNT + m_page.m_customPalettes.size() + m_page.m_complexThemes.size());
        for(int row = 0; row < INTERFACE_PALETTE_COUNT; ++row) snapshots.push_back(BuiltInCode(row));
        for(const auto& palette : m_page.m_customPalettes) snapshots.push_back(ThemeDesignerCode::Interface(palette));
        for(const auto& theme : m_page.m_complexThemes) snapshots.push_back(ThemeDesignerCode::Complex(theme));
        m_codePanel.Update(std::move(snapshots), SelectedThemeRow());
    }

    LRESULT OnInspectorTabChanged(int, LPNMHDR, BOOL&)
    {
        ClearPreviewHover();
        if(CodePageVisible()) {
            if(FlushThemeDetails()) {
                RefreshThemeList();
                RefreshCodePanel();
            } else TabCtrl_SetCurSel(m_inspectorTabs, ColoursTab);
        }
        FitLocalizedLayout(false);
        return 0;
    }

    LRESULT OnCodeComparison(WORD, WORD, HWND, BOOL&) { m_codePanel.Render(); return 0; }
    LRESULT OnCodeCopy(WORD, WORD, HWND, BOOL&) { m_codePanel.Copy(); return 0; }
    LRESULT OnCodeMove(WORD, WORD id, HWND, BOOL&)
    {
        m_codePanel.MoveDifference(id == ThemeDesignerCode::Panel::NextId ? 1 : -1);
        return 0;
    }

    LRESULT OnDescriptionLayoutChoice(WORD, WORD, HWND, BOOL&)
    {
        auto* variant = EditableComplexVariant();
        if(!variant || !DescriptionChoiceVisible()) return 0;
        const int row = m_descriptionLayoutChoice.GetCurSel();
        if(row == 0) variant->descriptionLayout.reset();
        else if(row == 1) variant->descriptionLayout = ComplexThemes::DescriptionLayout::Modern;
        else if(row == 2) variant->descriptionLayout = ComplexThemes::DescriptionLayout::Classic;
        Refresh();
        return 0;
    }

    LRESULT OnFontChoice(WORD, WORD, HWND, BOOL&)
    {
        auto* variant = EditableComplexVariant();
        if(!variant || !FontsPageVisible()) return 0;
        auto fonts = m_fontPanel.Read();
        if(fonts.bodyFamily || fonts.xmlFamily || fonts.bodySize || fonts.xmlSize) variant->fonts = std::move(fonts);
        else variant->fonts.reset();
        UpdateXmlColors();
        ConfigureXmlSample();
        RefreshFontsPanel(UiMetrics::DpiForWindow(m_hWnd));
        GetDlgItem(IDC_INTERFACE_PALETTE_COPY).EnableWindow(AvailableComplexComponents() != 0);
        InvalidatePreviewGeometry();
        return 0;
    }

    bool RolePanelVisible() const
    {
        return ColoursPageVisible();
    }

    void UpdateRolePanelVisibility()
    {
        const bool rolesVisible = RolePanelVisible();
        if(rolesVisible && m_roleTreeDirty) RefreshRoleTree();
        for(HWND control : {m_roleFilter, m_changedRoles, m_roleTree})
            ::ShowWindow(control, rolesVisible ? SW_SHOWNA : SW_HIDE);
        const bool xmlVisible = PreviewMode() == Xml && m_xmlSample.IsWindow();
        if(m_xmlSample.IsWindow()) ::ShowWindow(m_xmlSample, xmlVisible ? SW_SHOWNA : SW_HIDE);
        ::ShowWindow(m_preview, SW_SHOWNA);
    }

    static RoleGroup GroupForRole(int role)
    {
        constexpr RoleGroup groups[] = {
            Basics, Controls, Basics, Controls, Menus, Interface, Interface, Trees, Trees,
            Interaction, Interaction, Interaction, Basics, Messages, Messages, Messages
        };
        static_assert(_countof(groups) == THEME_COLOR_COUNT, "Each editable interface role has a group.");
        if(IsXmlRole(role)) return XmlSource;
        return IsBodyRole(role) ? BookBody : groups[role];
    }

    RoleGroup PreviewRoleGroup() const
    {
        const int view = PreviewMode();
        if(view == Description) return BookDescription;
        if(view == Search) return FindReplace;
        return RoleGroupCount;
    }

    static bool IsContextGroup(RoleGroup group) { return group == BookDescription || group == FindReplace; }

    static CString ContextGroupName(RoleGroup group)
    {
        return group == BookDescription ?
            FbeLoadRuntimeStringByKey(L"fbe.settings.palette.description_group", L"Book description") :
            FbeLoadRuntimeStringByKey(L"fbe.settings.palette.search_group", L"Find and replace");
    }

    static bool RoleUsedInContext(int role, RoleGroup group)
    {
        static const auto description = ThemeDesignerSampleParts::Description({1000, 600}, false);
        static const auto search = ThemeDesignerSampleParts::Search({1000, 600});
        const auto& parts = group == BookDescription ? description : search;
        return std::any_of(parts.begin(), parts.end(), [role](const PreviewPart& part) {
            return part.surface == PalettePreviewClip::Surface::Palette && (part.role == role || part.background == role);
        });
    }

    HTREEITEM& RoleRow(int role, RoleGroup group)
    {
        return IsContextGroup(group) ? m_contextRoleItems[group - BookDescription][role] : m_roleItems[role];
    }

    void SelectRoleRow(int role, bool reveal)
    {
        if(role < 0 || role >= kDesignerRoleCount) return;
        if(reveal && m_roleTreeDirty) RefreshRoleTree();
        const RoleGroup group = IsContextGroup(m_selectedRoleGroup) && RoleUsedInContext(role, m_selectedRoleGroup) ?
            m_selectedRoleGroup : GroupForRole(role);
        auto& row = RoleRow(role, group);
        if(!row && reveal) {
            m_rebuildingRoles = true;
            ::SetWindowTextW(m_roleFilter, L"");
            ::SendMessageW(m_changedRoles, BM_SETCHECK, BST_UNCHECKED, 0);
            m_rebuildingRoles = false;
            RefreshRoleTree();
        }
        if(!row) return;
        const HTREEITEM parent = m_roleGroups[group];
        if(reveal) TreeView_EnsureVisible(m_roleTree, row);
        if(TreeView_GetItemState(m_roleTree, parent, TVIS_EXPANDED) & TVIS_EXPANDED)
            TreeView_SelectItem(m_roleTree, row);
    }

    static HTREEITEM InsertTreeItem(HWND tree, HTREEITEM parent, CString& label, LPARAM value, int image)
    {
        TVINSERTSTRUCTW item = {};
        item.hParent = parent;
        item.hInsertAfter = TVI_LAST;
        item.item.mask = TVIF_TEXT | TVIF_PARAM | TVIF_IMAGE | TVIF_SELECTEDIMAGE;
        item.item.pszText = const_cast<LPWSTR>(label.GetString());
        item.item.lParam = value;
        item.item.iImage = item.item.iSelectedImage = image;
        return TreeView_InsertItem(tree, &item);
    }

    bool RoleDiffersFromBase(int role) const
    {
        if(!IsXmlRole(role)) return m_roleColors[role] != m_roleBaseColors[role];
        if(ThemeManager::IsHighContrast()) return false;
        if(CurrentComplexTheme()) return m_roleColors[role] != m_roleBaseColors[role];
        for(int token = 0; token < XML_SRC_STYLE_TOKEN_COUNT; ++token) {
            const auto group = CSettings::GetXmlSrcColorGroup(static_cast<XmlSrcStyleToken>(token));
            if(kFirstXmlRole + group == role && m_xmlConfig.colors[token] != m_xmlBase.colors[token]) return true;
        }
        return false;
    }

    void RefreshRoleTree()
    {
        if(m_rebuildingRoles || !m_roleTree) return;
        m_roleTreeDirty = false;
        PreviewColors(m_roleColors);
        const auto* custom = CurrentCustomPalette();
        if(const auto* variant = CurrentComplexVariant(); variant && variant->interfaceColors) PreviewColors(m_roleBaseColors, true);
        else if(custom) {
            ThemeManager::CustomPalette base;
            base.base = ThemeManager::UsesSystemDarkVariant(*custom) ? ThemeManager::CustomPaletteBase::Dark : custom->base;
            ThemeManager::PreviewColors(static_cast<InterfaceTheme>(m_page.m_acceptedThemeIndex), INTERFACE_PALETTE_CLASSIC, &base, m_roleBaseColors);
        } else {
            std::copy_n(m_roleColors, THEME_COLOR_COUNT, m_roleBaseColors);
        }
        const auto body = BodySampleColors();
        for(int role : {ThemeDesignerBodySample::Background, ThemeDesignerBodySample::Text}) {
            m_roleColors[role] = BodyRoleColor(body, role);
            m_roleBaseColors[role] = AutomaticBodyRoleColor(role);
        }

        for(int role = kFirstXmlRole; role < kDesignerRoleCount; ++role) {
            m_roleColors[role] = XmlRoleColor(m_xmlConfig, role);
            m_roleBaseColors[role] = XmlRoleColor(m_xmlBase, role);
        }

        wchar_t query[129] = {};
        ::GetWindowTextW(m_roleFilter, query, _countof(query));
        CString filter(query);
        filter.Trim().MakeLower();
        const bool changedOnly = ::SendMessageW(m_changedRoles, BM_GETCHECK, 0, 0) == BST_CHECKED;
        if(!m_roleTreeFiltered) {
            for(int group = 0; group < RoleGroupCount; ++group) {
                if(m_roleGroups[group])
                    m_roleGroupCollapsed[group] = !(TreeView_GetItemState(m_roleTree, m_roleGroups[group], TVIS_EXPANDED) & TVIS_EXPANDED);
            }
        }
        m_roleTreeFiltered = changedOnly || !filter.IsEmpty();
        const bool redraw = (::GetWindowLongPtrW(m_roleTree, GWL_STYLE) & WS_VISIBLE) != 0;
        m_rebuildingRoles = true;
        if(redraw) ::SendMessageW(m_roleTree, WM_SETREDRAW, FALSE, 0);
        TreeView_DeleteAllItems(m_roleTree);
        std::fill(std::begin(m_roleGroups), std::end(m_roleGroups), nullptr);
        std::fill(std::begin(m_roleItems), std::end(m_roleItems), nullptr);
        for(auto& rows : m_contextRoleItems) std::fill(std::begin(rows), std::end(rows), nullptr);
        TreeView_SetImageList(m_roleTree, nullptr, TVSIL_NORMAL);
        m_roleImages.Destroy();
        const UINT dpi = m_testLayoutDpi ? m_testLayoutDpi : UiMetrics::DpiForWindow(m_roleTree);
        const int swatchSize = UiMetrics::ScaleForDpi(14, dpi);
        m_roleImages.Create(swatchSize, swatchSize, ILC_COLOR32, kDesignerRoleCount, 0);
        TreeView_SetImageList(m_roleTree, m_roleImages, TVSIL_NORMAL);
        HDC dc = ::GetDC(m_roleTree);
        int icons[kDesignerRoleCount];
        std::fill(std::begin(icons), std::end(icons), I_IMAGENONE);

        CString description = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.role_groups",
            L"Basic colours|Interface|Menus and toolbars|Trees and lists|Controls|Interaction states|Messages and diagnostics");
        int token = 0;
        for(int group = 0; group < RoleGroupCount; ++group) {
            const auto context = static_cast<RoleGroup>(group);
            CString heading;
            if(IsContextGroup(context)) heading = ContextGroupName(context);
            else if(group == BookBody) heading = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.body_group", L"Book body");
            else if(group == XmlSource) heading = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.xml_group", L"XML source");
            else heading = description.Tokenize(L"|", token);
            const int roleCount = CurrentComplexTheme() ? kDesignerRoleCount : kFirstDetailedXmlRole;
            for(int role = 0; role < roleCount; ++role) {
                if(IsContextGroup(context) ? !RoleUsedInContext(role, context) : GroupForRole(role) != group) continue;
                const bool changed = RoleDiffersFromBase(role);
                if(changedOnly && !changed) continue;
                CString label = RoleLabel(role);
                if(!filter.IsEmpty()) {
                    CString matches = label + L" " + RoleId(role) +
                        L" " + RoleDescription(role) + L" " + heading;
                    if(matches.MakeLower().Find(filter) < 0) continue;
                }
                if(!m_roleGroups[group])
                    m_roleGroups[group] = InsertTreeItem(m_roleTree, TVI_ROOT, heading, -1, I_IMAGENONE);
                if(!m_roleGroups[group]) break;

                const COLORREF color = m_roleColors[role];
                CString detail;
                detail.Format(L"   #%02X%02X%02X %s", GetRValue(color), GetGValue(color), GetBValue(color), RoleOrigin(role).GetString());
                label += detail;
                if(changed) {
                    label += L" ";
                    label += FbeLoadRuntimeStringByKey(L"fbe.settings.palette.differs_from_base", L"• Changed");
                }
                int& icon = icons[role];
                if(icon == I_IMAGENONE && dc && m_roleImages.m_hImageList) {
                    const HBITMAP bitmap = CreatePreviewSwatch(dc, color, swatchSize);
                    if(bitmap) {
                        const int position = m_roleImages.Add(bitmap, static_cast<HBITMAP>(NULL));
                        if(position >= 0) icon = position;
                        ::DeleteObject(bitmap);
                    }
                }
                RoleRow(role, context) = InsertTreeItem(m_roleTree, m_roleGroups[group], label, role, icon);
            }
            if(m_roleGroups[group] && (m_roleTreeFiltered || !m_roleGroupCollapsed[group]))
                TreeView_Expand(m_roleTree, m_roleGroups[group], TVE_EXPAND);
        }
        if(dc) ::ReleaseDC(m_roleTree, dc);
        SelectRoleRow(CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel(), false);
        if(redraw) ::SendMessageW(m_roleTree, WM_SETREDRAW, TRUE, 0);
        m_rebuildingRoles = false;
        ::InvalidateRect(m_roleTree, NULL, FALSE);
    }

    LRESULT OnRoleFilterChanged(WORD, WORD, HWND, BOOL&)
    {
        RefreshRoleTree();
        return 0;
    }

    LRESULT OnRoleTreeSelection(int, LPNMHDR header, BOOL&)
    {
        const auto* change = reinterpret_cast<const NMTREEVIEWW*>(header);
        const LPARAM role = change->itemNew.lParam;
        if(!m_rebuildingRoles && change->itemNew.hItem && role >= 0 && role < kDesignerRoleCount) {
            BOOL handled = FALSE;
            const auto parent = TreeView_GetParent(m_roleTree, change->itemNew.hItem);
            const auto group = parent == m_roleGroups[BookDescription] ? BookDescription :
                parent == m_roleGroups[FindReplace] ? FindReplace : RoleGroupCount;
            const int context = group == FindReplace ? Search :
                role == THEME_COLOR_ERROR || role == THEME_COLOR_WARNING || role == THEME_COLOR_SUCCESS ? Dialogs : -1;
            if(change->action != TVC_UNKNOWN && context != m_previewContext) {
                m_previewContext = context;
                UpdatePreviewMode();
            }
            OnPreviewSelect(kPreviewSelect, static_cast<WPARAM>(role), group, handled);
        }
        return 0;
    }
    bool HasBothVariants() const
    {
        const auto* theme = CurrentComplexTheme();
        return theme && theme->light && theme->dark;
    }

    COLORREF ResolvedVariantColor(const ComplexThemes::Variant& variant, bool dark, int role) const
    {
        if(IsBodyRole(role)) return BodyRoleColor(ResolveBodyDraft(BodyVariantOverrides(&variant), &variant, dark), role);
        if(IsXmlRole(role)) {
            const auto token = XmlRepresentative(role);
            if(ThemeManager::IsHighContrast()) return XmlRoleColor(m_xmlConfig, role);
            if(variant.xml && variant.xml->colors[token]) return *variant.xml->colors[token];
            const CString id = XmlBaseId(variant);
            COLORREF colors[THEME_COLOR_COUNT] = {};
            const bool effectiveDark = PreviewInterfaceVariant(colors, &variant, dark);
            if(!id.IsEmpty()) return XmlBaseColor(id, static_cast<XmlSrcStyleToken>(token), effectiveDark);
            const auto config = m_page.m_sourcePage ? m_page.m_sourcePage->SelectedPreviewConfiguration(m_xmlDraft, effectiveDark) :
                _Settings.XmlEditorConfig(effectiveDark);
            return config.colors[token];
        }
        COLORREF colors[THEME_COLOR_COUNT] = {};
        PreviewInterfaceVariant(colors, &variant, dark);
        return colors[role];
    }

    void RefreshVariantColors(int role)
    {
        if(!m_variantColors || !HasBothVariants()) return;
        const auto* theme = CurrentComplexTheme();
        const COLORREF light = ResolvedVariantColor(*theme->light, false, role);
        const COLORREF dark = ResolvedVariantColor(*theme->dark, true, role);
        const auto lightLabel = FbeLoadRuntimeStringByKey(L"fbe.settings.interface_theme.light", L"Light");
        const auto darkLabel = FbeLoadRuntimeStringByKey(L"fbe.settings.interface_theme.dark", L"Dark");
        CString values;
        values.Format(L"%s  #%02X%02X%02X     %s  #%02X%02X%02X", lightLabel.GetString(),
            GetRValue(light), GetGValue(light), GetBValue(light), darkLabel.GetString(), GetRValue(dark), GetGValue(dark), GetBValue(dark));
        ::SetWindowTextW(m_variantColors, values);
        m_tooltips.UpdateText(m_variantColors, values);
    }

    void RefreshColorInfo()
    {
        const int role = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel();
        if(role < 0 || role >= kDesignerRoleCount) return;
        const bool bodyRole = IsBodyRole(role), xmlRole = IsXmlRole(role);
        const bool editable = CurrentComplexTheme() ? EditableComplexVariant() && !ThemeManager::IsHighContrast() :
            (bodyRole || xmlRole ? (bodyRole ? m_page.m_editorPage != nullptr : m_page.m_sourcePage != nullptr) &&
                !ThemeManager::IsHighContrast() : CurrentCustomPalette() != nullptr);
        for(int id : {IDC_PALETTE_CHOOSE_COLOR, IDC_PALETTE_RESET_COLOR, kHexId}) GetDlgItem(id).EnableWindow(editable);
        ::EnableWindow(m_recent, editable && !m_recentColors.empty());
        const auto resetText = bodyRole ? FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_setting_next.color_automatic", L"Automatic") :
            ThemeManager::SupportsAutomaticPaletteColor(static_cast<ThemeColorRole>(role)) ?
                FbeLoadRuntimeStringByKey(L"fbe.settings.palette.colour_source", L"Colour source…") :
                FbeLoadRuntimeStringByKey(L"fbe.settings.palette.reset_color", L"Use base colour");
        SetDlgItemText(IDC_PALETTE_RESET_COLOR, resetText);
        const bool automatic = ThemeManager::SupportsAutomaticPaletteColor(static_cast<ThemeColorRole>(role));
        const CString sourceTip = bodyRole ? FbeLoadRuntimeStringByKey(L"fbe.settings.palette.source_body_tip",
            L"Use the editor’s automatic book colour. To set a fixed colour, use Choose colour.") :
            automatic ? FbeLoadRuntimeStringByKey(L"fbe.settings.palette.source_auto_tip",
                L"Use the base theme’s colour or calculate it from other theme colours. To set a fixed colour, use Choose colour.") :
            FbeLoadRuntimeStringByKey(L"fbe.settings.palette.source_base_tip",
                L"Use the base theme’s colour. Automatic calculation is unavailable for this role. To set a fixed colour, use Choose colour.");
        m_tooltips.UpdateText(GetDlgItem(IDC_PALETTE_RESET_COLOR), sourceTip);
        CString disabledSourceTip;
        if(!editable) {
            if(ThemeManager::IsHighContrast() && (CurrentComplexTheme() || bodyRole || xmlRole))
                disabledSourceTip = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.source_high_contrast_tip",
                    L"The Windows high-contrast palette controls this colour.");
            else if(CurrentComplexTheme())
                disabledSourceTip = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.complex_edit_variant",
                    L"Select an available light or dark variant to edit its colours.");
            else if(bodyRole || xmlRole)
                disabledSourceTip = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.source_unavailable_tip",
                    L"This colour cannot be edited from this window.");
            else
                disabledSourceTip = FbeLoadRuntimeStringByKey(L"fbe.settings.tooltip.general.palette_builtin",
                    L"Create a copy of the built-in scheme before editing it.");
            disabledSourceTip += L"\n\n" + sourceTip;
        }
        m_tooltips.UpdateDisabledControlText(m_disabledSourceTip, disabledSourceTip);

        const CString description = RoleDescription(role);
        if(m_roleDescription) {
            CString usage = description;
            for(RoleGroup group : {BookDescription, FindReplace})
                if(RoleUsedInContext(role, group)) usage += L"\n" + ContextGroupName(group);
            ::SetWindowTextW(m_roleDescription, description);
            m_tooltips.UpdateText(m_roleDescription, usage);
        }
        COLORREF colors[THEME_COLOR_COUNT] = {}; PreviewColors(colors);
        const auto body = BodySampleColors();
        const COLORREF current = PreviewRoleColor(role, colors);
        m_currentColor = m_baseColor = current;
        CString value; value.Format(L"#%02X%02X%02X", GetRValue(current), GetGValue(current), GetBValue(current));
        m_updatingHex = true; ::SetWindowTextW(m_hex, value); m_updatingHex = false;
        const int index = m_page.m_acceptedPaletteIndex - INTERFACE_PALETTE_COUNT;
        CString info, contrast;
        const auto textContrast = [&](int textRole, int backgroundRole, COLORREF foreground, COLORREF background) {
            const double ratio = EditorBackgrounds::TextContrastRatio(foreground, background);
            if(ratio < EditorBackgrounds::MinimumTextContrast)
                contrast.Format(FbeLoadRuntimeStringByKey(L"fbe.settings.palette.contrast_roles",
                    L"%s / %s: %.2f:1. Recommended: %.1f:1 or higher."), RoleLabel(textRole).GetString(),
                    RoleLabel(backgroundRole).GetString(), ratio, EditorBackgrounds::MinimumTextContrast);
        };
        if(bodyRole) {
            m_baseColor = AutomaticBodyRoleColor(role);
            info.Format(L"%s  #%02X%02X%02X",
                FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_setting_next.color_automatic", L"Automatic").GetString(),
                GetRValue(m_baseColor), GetGValue(m_baseColor), GetBValue(m_baseColor));
            textContrast(ThemeDesignerBodySample::Text, ThemeDesignerBodySample::Background, body.foreground, body.background);
        } else if(xmlRole) {
            m_baseColor = XmlRoleColor(m_xmlBase, role);
            info.Format(L"%s  #%02X%02X%02X  %s",
                FbeLoadRuntimeStringByKey(L"fbe.settings.palette.base_color", L"Base:").GetString(),
                GetRValue(m_baseColor), GetGValue(m_baseColor), GetBValue(m_baseColor), RoleOrigin(role).GetString());
            const auto token = XmlRepresentative(role);
            int foregroundRole = role;
            int backgroundRole = XmlInspectorRole(SourceEditorColorEditorBackground);
            if(token == SourceEditorColorEditorBackground || token == SourceEditorColorCurrentLineBackground) {
                foregroundRole = XmlInspectorRole(SourceEditorColorXmlText);
                backgroundRole = role;
            } else if(token == SourceEditorColorSelectionForeground || token == SourceEditorColorSelectionBackground) {
                foregroundRole = XmlInspectorRole(SourceEditorColorSelectionForeground);
                backgroundRole = XmlInspectorRole(SourceEditorColorSelectionBackground);
            }
            if(token != SourceEditorColorMatchingTagBackground && token != SourceEditorColorMatchingTagBorder &&
                token != SourceEditorColorCaret && token != SourceEditorColorXmlWarning)
                textContrast(foregroundRole, backgroundRole,
                    XmlRoleColor(m_xmlConfig, foregroundRole), XmlRoleColor(m_xmlConfig, backgroundRole));
        } else if(const auto* variant = CurrentComplexVariant(); variant && variant->interfaceColors) {
            contrast = m_page.PaletteContrastText(colors);
            PreviewColors(colors, true);
            m_baseColor = colors[role];
            info.Format(L"%s  #%02X%02X%02X  %s",
                FbeLoadRuntimeStringByKey(L"fbe.settings.palette.base_color", L"Base:").GetString(),
                GetRValue(m_baseColor), GetGValue(m_baseColor), GetBValue(m_baseColor), RoleOrigin(role).GetString());
        } else if(index >= 0 && index < static_cast<int>(m_page.m_customPalettes.size())) {
            ThemeManager::CustomPalette base = m_page.m_customPalettes[index];
            const bool dark = ThemeManager::UsesSystemDarkVariant(base);
            if(dark) base.systemDarkColors->present[role] = false;
            else base.present[role] = false;
            ThemeManager::PreviewColors(static_cast<InterfaceTheme>(m_page.m_acceptedThemeIndex), INTERFACE_PALETTE_CLASSIC, &base, colors);
            m_baseColor = colors[role];
            info.Format(L"%s  #%02X%02X%02X", static_cast<LPCWSTR>(FbeLoadRuntimeStringByKey(L"fbe.settings.palette.base_color", L"Base:")),
                GetRValue(colors[role]), GetGValue(colors[role]), GetBValue(colors[role]));
            info += L" ";
            info += RoleOrigin(role);
        }
        else info = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.base_color", L"Base:");
        if(!bodyRole && !xmlRole && !CurrentComplexTheme()) m_page.GetDlgItemText(IDC_PALETTE_CONTRAST, contrast);
        SetDlgItemText(IDC_PALETTE_CONTRAST, contrast);
        m_tooltips.UpdateText(GetDlgItem(IDC_PALETTE_CONTRAST), contrast);
        m_baseDescription = info;
        RefreshVariantColors(role);
        if(m_colorInfo) ::InvalidateRect(m_colorInfo, NULL, FALSE);
    }
    bool StageSelectedColor(int role, COLORREF color)
    {
        if(color == ThemeManager::AutomaticPaletteColor &&
            !ThemeManager::SupportsAutomaticPaletteColor(static_cast<ThemeColorRole>(role))) return false;
        if(CurrentComplexTheme()) {
            auto* variant = EditableComplexVariant();
            if(!variant || ThemeManager::IsHighContrast()) return false;
            const auto overrideColor = color == CLR_DEFAULT ? std::nullopt : std::optional<COLORREF>(color);
            if(IsXmlRole(role)) {
                if(!variant->xml && !overrideColor) return false;
                if(!variant->xml) variant->xml.emplace();
                auto& xml = *variant->xml;
                xml.colors[XmlRepresentative(role)] = overrideColor;
                if(!xml.baseId && std::none_of(xml.colors.begin(), xml.colors.end(), [](const auto& value) { return value.has_value(); }))
                    variant->xml.reset();
                UpdateXmlColors();
                ConfigureXmlSample();
            } else if(IsBodyRole(role)) {
                if(!variant->body) variant->body.emplace();
                auto& field = role == ThemeDesignerBodySample::Text ? variant->body->text : variant->body->background;
                field = color;
            } else {
                if(role < 0 || role >= THEME_COLOR_COUNT || (!variant->interfaceColors && !overrideColor)) return false;
                if(!variant->interfaceColors) variant->interfaceColors.emplace();
                (*variant->interfaceColors)[role] = overrideColor;
            }
            GetDlgItem(IDC_INTERFACE_PALETTE_COPY).EnableWindow(AvailableComplexComponents() != 0);
            return true;
        }
        if(IsXmlRole(role)) {
            if(role >= kFirstDetailedXmlRole || !m_page.m_sourcePage || ThemeManager::IsHighContrast()) return false;
            m_xmlDraft[role - kFirstXmlRole] = color;
            UpdateXmlColors();
            ConfigureXmlSample();
            return true;
        }
        if(IsBodyRole(role)) {
            if(!m_page.m_editorPage || ThemeManager::IsHighContrast()) return false;
            SetBodyColor(role, color);
            return true;
        }
        return role >= 0 && role < THEME_COLOR_COUNT &&
            m_page.StagePaletteColor(static_cast<ThemeColorRole>(role), color, color != CLR_DEFAULT);
    }

    LRESULT OnHexChanged(WORD, WORD, HWND, BOOL&)
    {
        if(m_updatingHex || !::IsWindowEnabled(m_hex)) return 0;
        wchar_t text[8] = {}; ::GetWindowTextW(m_hex, text, _countof(text));
        if(wcslen(text) != 7 || text[0] != L'#') return 0;
        unsigned value = 0;
        for(int i = 1; i < 7; ++i) {
            const wchar_t ch = text[i];
            const int digit = ch >= L'0' && ch <= L'9' ? ch - L'0' : ch >= L'a' && ch <= L'f' ? ch - L'a' + 10 : ch >= L'A' && ch <= L'F' ? ch - L'A' + 10 : -1;
            if(digit < 0) return 0;
            value = (value << 4) | static_cast<unsigned>(digit);
        }
        const int role = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel();
        const COLORREF color = RGB((value >> 16) & 255, (value >> 8) & 255, value & 255);
        if(StageSelectedColor(role, color)) {
            RecordRecent(color);
            DWORD start = 0, end = 0; ::SendMessageW(m_hex, EM_GETSEL, reinterpret_cast<WPARAM>(&start), reinterpret_cast<LPARAM>(&end));
            RefreshColorInfo();
            ::SendMessageW(m_hex, EM_SETSEL, start, end);
            RefreshRoleTree();
            if(m_preview) ::InvalidateRect(m_preview, NULL, FALSE);
        }
        return 0;
    }
    void RecordRecent(COLORREF color)
    {
        m_recentColors.erase(std::remove(m_recentColors.begin(), m_recentColors.end(), color), m_recentColors.end());
        m_recentColors.insert(m_recentColors.begin(), color);
        if(m_recentColors.size() > 6) m_recentColors.resize(6);
        ::SendMessageW(m_recent, CB_RESETCONTENT, 0, 0);
        for(COLORREF recent : m_recentColors) {
            CString label; label.Format(L"#%02X%02X%02X", GetRValue(recent), GetGValue(recent), GetBValue(recent));
            const LRESULT index = ::SendMessageW(m_recent, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.GetString()));
            if(index >= 0) ::SendMessageW(m_recent, CB_SETITEMDATA, static_cast<WPARAM>(index), recent);
        }
        ::SendMessageW(m_recent, CB_SETCURSEL, 0, 0);
        ::EnableWindow(m_recent, TRUE);
    }
    LRESULT OnRecentChanged(WORD, WORD, HWND, BOOL&)
    {
        const int selected = static_cast<int>(::SendMessageW(m_recent, CB_GETCURSEL, 0, 0));
        const int role = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel();
        if(selected >= 0) {
            const COLORREF color = static_cast<COLORREF>(::SendMessageW(m_recent, CB_GETITEMDATA, selected, 0));
            if(StageSelectedColor(role, color)) { RecordRecent(color); Refresh(); }
        }
        return 0;
    }
    LRESULT OnResetChanges(WORD, WORD, HWND, BOOL&)
    {
        m_page.m_customPalettes = m_startCustom; m_page.m_pendingPalettes = m_startPending;
        m_page.m_newPaletteIds = m_startNew; m_page.m_deletedPaletteIds = m_startDeleted;
        m_page.m_acceptedPaletteIndex = m_startAccepted; m_page.m_paletteChanged = m_startChanged;
        m_page.m_complexThemes = m_startComplex;
        m_complexIndex = -1;
        m_bodyDraft = m_bodyStart;
        m_xmlDraft = m_xmlStart;
        UpdateXmlColors();
        ConfigureXmlSample();
        m_page.m_interfacePalette.ResetContent();
        for(const CString& label : m_startLabels) m_page.m_interfacePalette.AddString(label);
        m_page.m_interfacePalette.SetCurSel(m_startAccepted);
        m_page.UpdatePaletteColorControls();
        m_page.GetDlgItem(IDC_APPEARANCE_ICON_PREVIEW).Invalidate();
        RefreshThemeDetails(true);
        Refresh();
        FitLocalizedLayout(false);
        return 0;
    }
    LRESULT OnHelp(WORD, WORD, HWND, BOOL&)
    {
        if(m_helpText) {
            const bool visible = (::GetWindowLongPtrW(m_helpText, GWL_STYLE) & WS_VISIBLE) != 0;
            ::ShowWindow(m_helpText, visible ? SW_HIDE : SW_SHOW);
            FitLocalizedLayout(false);
        }
        return 0;
    }
    LRESULT OnRoleChanged(WORD, WORD, HWND, BOOL& handled)
    {
        const int role = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel();
        return OnPreviewSelect(kPreviewSelect, static_cast<WPARAM>(role), PreviewRoleGroup(), handled);
    }
    LRESULT OnPreviewSelect(UINT, WPARAM role, LPARAM group, BOOL&)
    {
        if(!ColoursPageVisible()) {
            TabCtrl_SetCurSel(m_inspectorTabs, ColoursTab);
            FitLocalizedLayout(false);
        }
        if(role < kDesignerRoleCount) {
            m_selectedRoleGroup = group == BookDescription || group == FindReplace ? static_cast<RoleGroup>(group) : RoleGroupCount;
            CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).SetCurSel(static_cast<int>(role));
            if(role < THEME_COLOR_COUNT) m_page.m_paletteRole.SetCurSel(static_cast<int>(role));
            SelectRoleRow(static_cast<int>(role), true);
            RefreshColorInfo();
            if(m_preview) ::InvalidateRect(m_preview, NULL, FALSE);
        }
        return 0;
    }
