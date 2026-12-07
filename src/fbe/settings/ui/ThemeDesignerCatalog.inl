    void RefreshThemeDetails(bool force = false)
    {
        const auto* palette = CurrentCustomPalette();
        const int row = m_page.m_acceptedPaletteIndex;
        const auto* complex = CurrentComplexTheme();
        const std::wstring id = complex ? L"complex:" + complex->id : palette ? palette->id : std::wstring();
        if(!force && m_detailsRow == row && m_detailsId == id) return;
        m_detailsRow = row;
        m_detailsId = id;
        if(complex) {
            const PaletteDetails::Values values = {complex->name.c_str(), complex->author.c_str(),
                PaletteDetails::DisplayDescription(complex->description)};
            values.Show(m_hWnd, false);
        } else if(palette) PaletteDetails::Values::FromPalette(*palette).Show(m_hWnd, false);
        else {
            PaletteDetails::Values values;
            if(row >= 0) m_page.m_interfacePalette.GetLBText(row, values.name);
            values.Show(m_hWnd, true);
        }
    }

    bool StageComplexDetails(const PaletteDetails::Values& values)
    {
        const auto* theme = CurrentComplexTheme();
        if(!theme) return false;
        if(values.name == theme->name.c_str() && values.author == theme->author.c_str() &&
            values.description == PaletteDetails::DisplayDescription(theme->description)) return true;
        CString title = values.name;
        title.Trim();
        if(title.CompareNoCase(theme->name.c_str()) != 0 && m_page.ComplexThemeNameInUse(title, theme->id)) return false;
        auto candidate = *theme;
        candidate.name = title.GetString();
        candidate.author = values.author.GetString();
        if(values.description != PaletteDetails::DisplayDescription(theme->description)) {
            CString description = values.description;
            description.Replace(L"\r\n", L"\n");
            candidate.description = description.GetString();
        }
        std::wstring json, error;
        if(!ComplexThemes::Serialize(candidate, json, error)) return false;
        m_page.m_complexThemes[m_complexIndex] = std::move(candidate);
        return true;
    }

    bool FlushThemeDetails()
    {
        const auto* complex = CurrentComplexTheme();
        const auto* palette = CurrentCustomPalette();
        if(complex ? m_detailsId != L"complex:" + complex->id : !palette || m_detailsId != palette->id) return true;
        const auto values = PaletteDetails::Values::Read(m_hWnd);
        if(complex ? StageComplexDetails(values) : values.Apply(m_page, *palette)) {
            RefreshThemeDetails(true);
            return true;
        }
        PaletteDetails::WarnInvalid(m_hWnd);
        auto name = GetDlgItem(IDC_PALETTE_DETAILS_NAME);
        if(name.IsWindowVisible()) name.SetFocus();
        return false;
    }

    int SelectedThemeRow() const
    {
        return CurrentComplexTheme() ? m_page.m_interfacePalette.GetCount() + m_complexIndex : m_page.m_acceptedPaletteIndex;
    }

    void SelectTheme(int row)
    {
        const int palettes = m_page.m_interfacePalette.GetCount();
        if(row < 0 || row >= palettes + static_cast<int>(m_page.m_complexThemes.size()) || row == SelectedThemeRow()) return;
        if(!FlushThemeDetails()) {
            RefreshThemeList();
            return;
        }
        if(row >= palettes) m_complexIndex = row - palettes;
        else {
            m_complexIndex = -1;
            if(row != m_page.m_acceptedPaletteIndex) {
                m_page.m_interfacePalette.SetCurSel(row);
                BOOL handled = FALSE;
                m_page.OnInterfacePaletteChanged(CBN_SELCHANGE, IDC_INTERFACE_PALETTE, m_page.m_interfacePalette, handled);
            }
        }
        UpdateXmlColors();
        ConfigureXmlSample();
        Refresh();
        FitLocalizedLayout(false);
    }

    LRESULT OnComplexVariantSelected(WORD, WORD, HWND, BOOL&)
    {
        const int selected = CComboBox(m_complexVariant).GetCurSel();
        if(selected >= 0 && selected <= static_cast<int>(ComplexThemes::Appearance::Dark) && CurrentComplexTheme()) {
            m_complexAppearance = static_cast<ComplexThemes::Appearance>(selected);
            UpdateXmlColors();
            ConfigureXmlSample();
            Refresh();
        }
        return 0;
    }

    LRESULT OnThemeSelected(WORD notification, WORD, HWND, BOOL&)
    {
        const CComboBox list(m_themeList);
        if(notification != CBN_SELCHANGE || !list.GetDroppedState())
            SelectTheme(list.GetCurSel());
        return 0;
    }

    LRESULT OnThemeTreeSelection(int, LPNMHDR header, BOOL&)
    {
        const auto* change = reinterpret_cast<const NMTREEVIEWW*>(header);
        if(!m_syncingThemes && change->itemNew.hItem)
            SelectTheme(static_cast<int>(change->itemNew.lParam));
        return 0;
    }
    UINT TrackButtonMenu(CMenu& menu, HWND button)
    {
        RECT bounds = {};
        ::GetWindowRect(button, &bounds);
        return ThemeManager::TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_RIGHTBUTTON,
            bounds.left, bounds.bottom, m_hWnd);
    }

    void SelectComplexAppearance(ComplexThemes::Appearance appearance)
    {
        CComboBox(m_complexVariant).SetCurSel(static_cast<int>(appearance));
        BOOL handled = FALSE;
        OnComplexVariantSelected(CBN_SELCHANGE, kComplexVariantId, m_complexVariant, handled);
    }

    bool ChangeVariant(bool dark, bool remove)
    {
        const auto* current = CurrentComplexTheme();
        if(!current) return false;
        auto& theme = m_page.m_complexThemes[m_complexIndex];
        auto& variant = dark ? theme.dark : theme.light;
        if(remove) {
            if(!theme.light || !theme.dark) return false;
            variant.reset();
        } else {
            if(variant) return false;
            variant.emplace().interfaceColors.emplace();
        }
        SelectComplexAppearance(dark != remove ? ComplexThemes::Appearance::Dark : ComplexThemes::Appearance::Light);
        return true;
    }

    LRESULT OnVariantActions(WORD, WORD, HWND, BOOL&)
    {
        if(!FlushThemeDetails()) return 0;
        const auto* theme = CurrentComplexTheme();
        if(!theme) return 0;
        CMenu menu;
        if(!menu.CreatePopupMenu()) return 0;
        if(!theme->light) menu.AppendMenu(MF_STRING, 1, FbeLoadRuntimeStringByKey(L"fbe.settings.palette.add_light", L"Add light variant"));
        if(!theme->dark) menu.AppendMenu(MF_STRING, 2, FbeLoadRuntimeStringByKey(L"fbe.settings.palette.add_dark", L"Add dark variant"));
        if(theme->light && theme->dark) {
            menu.AppendMenu(MF_STRING, 3, FbeLoadRuntimeStringByKey(L"fbe.settings.palette.remove_light", L"Remove light variant"));
            menu.AppendMenu(MF_STRING, 4, FbeLoadRuntimeStringByKey(L"fbe.settings.palette.remove_dark", L"Remove dark variant"));
        }
        const UINT choice = TrackButtonMenu(menu, m_variantActions);
        if(choice) ChangeVariant(choice == 2 || choice == 4, choice >= 3);
        return 0;
    }

    static HRESULT CALLBACK SelectThemeTypeForTest(HWND dialog, UINT notification, WPARAM, LPARAM, LONG_PTR choice)
    {
        if(notification == TDN_CREATED) ::PostMessageW(dialog, TDM_CLICK_BUTTON, static_cast<WPARAM>(choice), 0);
        return S_OK;
    }

    LRESULT OnNewTheme(WORD, WORD, HWND, BOOL&)
    {
        if(!FlushThemeDetails()) return 0;
        const CString title = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.new_theme", L"New theme");
        const CString prompt = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.choose_type", L"Choose a theme type");
        const CString interfaceChoice = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.interface_choice", L"Interface theme") + L"\n" +
            FbeLoadRuntimeStringByKey(L"fbe.settings.palette.interface_choice_detail",
                L"Changes windows, menus, toolbars, trees, lists and controls. Book and XML editor styling stay independent.");
        const CString complexChoice = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.complex_choice", L"Complex theme") + L"\n" +
            FbeLoadRuntimeStringByKey(L"fbe.settings.palette.complex_choice_detail",
                L"Can include the interface, Description, Body, XML editor and fonts. Supports light and dark variants and applying selected components.");
        const TASKDIALOG_BUTTON buttons[] = {{1001, interfaceChoice}, {1002, complexChoice}};
        TASKDIALOGCONFIG chooser = {};
        chooser.cbSize = sizeof(chooser);
        chooser.hwndParent = m_hWnd;
        chooser.dwFlags = TDF_USE_COMMAND_LINKS | TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW;
        chooser.dwCommonButtons = TDCBF_CANCEL_BUTTON;
        chooser.pszWindowTitle = title;
        chooser.pszMainInstruction = prompt;
        chooser.pButtons = buttons;
        chooser.cButtons = _countof(buttons);
        chooser.nDefaultButton = 1001;
        if(RuntimeTests::IsScenario(L"custom-palette-manage")) {
            chooser.lpCallbackData = reinterpret_cast<LONG_PTR>(::GetPropW(m_page.m_hWnd, L"FBE.PaletteNewTestChoice"));
            if(chooser.lpCallbackData) chooser.pfCallback = SelectThemeTypeForTest;
        }
        int choice = IDCANCEL;
        if(FAILED(ThemeManager::TaskDialogIndirect(chooser, &choice, nullptr, nullptr))) return 0;
        if(choice == 1001) {
            CPaletteCopyDialog dialog(m_page, true);
            if(dialog.DoModal(m_hWnd) == IDOK) {
                m_complexIndex = -1;
                UpdateXmlColors();
                ConfigureXmlSample();
                Refresh();
                FitLocalizedLayout(false);
            }
        } else if(choice == 1002) {
            CreateComplexTheme(nullptr, FbeLoadRuntimeStringByKey(L"fbe.settings.palette.new_complex", L"New complex theme"),
                ThemeManager::IsSystemDark());
        }
        return 0;
    }

    void CreateComplexTheme(const ComplexThemes::Theme* source, const CString& title, bool dark)
    {
        CPaletteCopyDialog dialog(m_page, title,
            FbeLoadRuntimeStringByKey(L"fbe.settings.palette.complex_name", L"Name of the complex theme:"),
            [&](const CString& name) { return m_page.StageComplexCreate(name, source, dark); }, source != nullptr);
        if(dialog.DoModal(m_hWnd) == IDOK) {
            SelectTheme(m_page.m_interfacePalette.GetCount() + static_cast<int>(m_page.m_complexThemes.size()) - 1);
            SelectComplexAppearance(dark ? ComplexThemes::Appearance::Dark : ComplexThemes::Appearance::Light);
        }
    }

    LRESULT OnCloneTheme(WORD code, WORD, HWND control, BOOL& handled)
    {
        const auto* source = CurrentComplexTheme();
        if(!source) return OnAction(code, IDC_INTERFACE_PALETTE_COPY, control, handled);
        if(FlushThemeDetails())
            CreateComplexTheme(source, FbeLoadRuntimeStringByKey(L"fbe.settings.palette.copy_complex", L"Copy complex theme…"),
                CurrentComplexVariantIsDark());
        return 0;
    }
    void DeleteSelectedComplexTheme()
    {
        const int index = m_complexIndex;
        m_page.m_complexThemes.erase(m_page.m_complexThemes.begin() + index);
        m_complexIndex = -1;
        m_detailsId.clear();
        if(!m_page.m_complexThemes.empty())
            SelectTheme(m_page.m_interfacePalette.GetCount() + min(index, static_cast<int>(m_page.m_complexThemes.size()) - 1));
        else {
            UpdateXmlColors();
            ConfigureXmlSample();
            Refresh();
            FitLocalizedLayout(false);
        }
    }

    LRESULT OnOpenThemeFolder(WORD, WORD, HWND, BOOL&)
    {
        std::wstring error;
        if(!ThemeManager::OpenCustomPaletteDirectory(m_hWnd, error))
            ThemeManager::MessageBox(m_hWnd, FbeLoadRuntimeStringByKey(L"fbe.settings.palette.theme_folder_error", L"Could not open the themes folder."),
                FbeLoadRuntimeStringByKey(L"fbe.settings.validation.caption", L"Settings"), MB_OK | MB_ICONWARNING);
        return 0;
    }
    void RefreshThemeList()
    {
        CComboBox list(m_themeList);
        const int palettes = m_page.m_interfacePalette.GetCount();
        const int count = palettes + static_cast<int>(m_page.m_complexThemes.size());
        const auto labelAt = [&](int row) {
            CString label;
            if(row < palettes) m_page.m_interfacePalette.GetLBText(row, label);
            else label = m_page.m_complexThemes[row - palettes].name.c_str();
            return label;
        };
        m_syncingThemes = true;
        if(count != list.GetCount() || palettes != m_themePaletteRows) {
            m_themePaletteRows = palettes;
            list.ResetContent();
            TreeView_DeleteAllItems(m_themeTree);
            CString builtin = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.group.builtin", L"Built-in themes");
            CString custom = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.group.custom", L"Custom themes");
            HTREEITEM builtinRoot = InsertTreeItem(m_themeTree, TVI_ROOT, builtin, -1, I_IMAGENONE);
            HTREEITEM customRoot = InsertTreeItem(m_themeTree, TVI_ROOT, custom, -1, I_IMAGENONE);
            HTREEITEM complexRoot = nullptr;
            if(palettes < count) {
                CString complex = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.group.complex", L"Complex themes");
                complexRoot = InsertTreeItem(m_themeTree, TVI_ROOT, complex, -1, I_IMAGENONE);
            }
            m_themeItems.clear();
            for(int row = 0; row < count; ++row) {
                CString label = labelAt(row);
                list.AddString(label);
                HTREEITEM root = row >= palettes ? complexRoot : row >= INTERFACE_PALETTE_COUNT ? customRoot : builtinRoot;
                m_themeItems.push_back(root ? InsertTreeItem(m_themeTree, root, label, row, I_IMAGENONE) : nullptr);
            }
            if(builtinRoot) TreeView_Expand(m_themeTree, builtinRoot, TVE_EXPAND);
            if(customRoot) TreeView_Expand(m_themeTree, customRoot, TVE_EXPAND);
            if(complexRoot) TreeView_Expand(m_themeTree, complexRoot, TVE_EXPAND);
        } else {
            for(int row = 0; row < count; ++row) {
                CString label = labelAt(row), current;
                list.GetLBText(row, current);
                if(label == current) continue;
                list.DeleteString(row);
                list.InsertString(row, label);
                if(row < static_cast<int>(m_themeItems.size()) && m_themeItems[row]) {
                    TVITEMW item = {};
                    item.hItem = m_themeItems[row];
                    item.mask = TVIF_TEXT;
                    item.pszText = const_cast<LPWSTR>(label.GetString());
                    TreeView_SetItem(m_themeTree, &item);
                }
            }
        }
        const int accepted = SelectedThemeRow();
        list.SetCurSel(accepted);
        if(accepted >= 0 && accepted < static_cast<int>(m_themeItems.size()) &&
            m_themeItems[accepted] && TreeView_GetSelection(m_themeTree) != m_themeItems[accepted]) {
            TreeView_EnsureVisible(m_themeTree, m_themeItems[accepted]);
            TreeView_SelectItem(m_themeTree, m_themeItems[accepted]);
        }
        m_syncingThemes = false;
    }
    LRESULT OnAction(WORD, WORD id, HWND control, BOOL&)
    {
        if(const auto* complex = CurrentComplexTheme(); complex && id == IDC_PALETTE_EXPORT) {
            if(!FlushThemeDetails()) return 0;
            RefreshThemeList();
            const CString filter = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.complex_filter", L"Complex themes (*.fbestyle)");
            const COMDLG_FILTERSPEC filters[] = {{filter, L"*.fbestyle"}};
            ModernFileDialog::Request request;
            request.save = true; request.pathMustExist = true; request.overwritePrompt = true;
            request.defaultExtension = L"fbestyle"; request.initialFileName = complex->id + L".fbestyle";
            request.filters = filters; request.filterCount = _countof(filters);
            const auto result = ModernFileDialog::Show(m_hWnd, request);
            if(result.outcome != ModernFileDialog::Outcome::Cancelled) {
                std::wstring error;
                if(result.outcome != ModernFileDialog::Outcome::Accepted || result.paths.empty() ||
                    !ComplexThemes::Export(result.paths.front().c_str(), *complex, true, error)) {
                    CString caption = FbeLoadRuntimeStringByKey(L"fbe.settings.validation.caption", L"Settings");
                    CString message = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.complex_export_failed", L"Could not export the complex theme.");
                    if(!error.empty()) { message += L"\n\n"; message += error.c_str(); }
                    MessageBox(message, caption, MB_OK | MB_ICONERROR);
                }
            }
            return 0;
        }
        if(id == IDC_PALETTE_DELETE && CurrentComplexTheme()) {
            const CString question = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.complex_delete_confirm", L"Delete the selected complex theme?");
            if(MessageBox(question, CurrentComplexTheme()->name.c_str(), MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES)
                DeleteSelectedComplexTheme();
            return 0;
        }
        if(id == IDC_PALETTE_RENAME) {
            const auto* palette = CurrentCustomPalette();
            const auto* theme = CurrentComplexTheme();
            if(!palette && !theme) return 0;
            auto name = GetDlgItem(IDC_PALETTE_DETAILS_NAME);
            if(name.IsWindowVisible()) {
                name.SetFocus();
                ::SendMessageW(name, EM_SETSEL, 0, -1);
            } else {
                CPaletteDetailsDialog dialog(PaletteDetails::Values::Read(m_hWnd),
                    [&](const PaletteDetails::Values& values) {
                        return theme ? StageComplexDetails(values) : values.Apply(m_page, *palette);
                    });
                if(dialog.DoModal(m_hWnd) == IDOK) {
                    RefreshThemeDetails(true);
                    Refresh();
                }
            }
            return 0;
        }
        if((id == IDC_INTERFACE_PALETTE_COPY || id == IDC_PALETTE_EXPORT || id == IDC_PALETTE_IMPORT) &&
            !FlushThemeDetails()) return 0;
        if(id == IDC_INTERFACE_PALETTE_COPY && CurrentComplexTheme()) {
            CComplexThemeComponentsDialog chooser(AvailableComplexComponents());
            if(chooser.DoModal(m_hWnd) != IDOK) return 0;
            CString error;
            if(ApplyComplexComponents(chooser.selected, error)) return CloseManager(IDOK);
            CString message = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.complex_apply_failed", L"Could not apply the theme components.");
            if(!error.IsEmpty()) message += CString(L"\n\n") + error;
            MessageBox(message, FbeLoadRuntimeStringByKey(L"fbe.settings.validation.caption", L"Settings"), MB_OK | MB_ICONWARNING);
            return 0;
        }
        const int selected = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel();
        if(id == IDC_PALETTE_RESET_COLOR && ThemeManager::SupportsAutomaticPaletteColor(static_cast<ThemeColorRole>(selected))) {
            const auto value = InterfaceOverride(selected);
            CMenu menu;
            if(menu.CreatePopupMenu()) {
                menu.AppendMenu(MF_STRING | (!value ? MF_CHECKED : 0), 1,
                    FbeLoadRuntimeStringByKey(L"fbe.settings.palette.reset_color", L"Use base colour"));
                menu.AppendMenu(MF_STRING | (value == ThemeManager::AutomaticPaletteColor ? MF_CHECKED : 0), 2,
                    FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_setting_next.color_automatic", L"Automatic"));
                const UINT choice = TrackButtonMenu(menu, GetDlgItem(IDC_PALETTE_RESET_COLOR));
                if(choice && StageSelectedColor(selected, choice == 2 ? ThemeManager::AutomaticPaletteColor : CLR_DEFAULT)) Refresh();
            }
            return 0;
        }
        if((CurrentComplexTheme() || IsBodyRole(selected) || IsXmlRole(selected)) &&
            (id == IDC_PALETTE_CHOOSE_COLOR || id == IDC_PALETTE_RESET_COLOR)) {
            if(id == IDC_PALETTE_RESET_COLOR) StageSelectedColor(selected, CLR_DEFAULT);
            else {
                COLORREF colors[THEME_COLOR_COUNT] = {};
                PreviewColors(colors);
                COLORREF color = PreviewRoleColor(selected, colors);
                if(m_page.ChooseThemeColor(m_hWnd, color) && StageSelectedColor(selected, color)) RecordRecent(color);
            }
            Refresh();
            return 0;
        }
        COLORREF before[THEME_COLOR_COUNT] = {}; PreviewColors(before);
        const int role = m_page.m_paletteRole.GetCurSel();
        BOOL handled = FALSE;
        const size_t complexBefore = m_page.m_complexThemes.size();
        const int palettesBefore = m_page.m_interfacePalette.GetCount();
        switch(id) {
        case IDC_INTERFACE_PALETTE_COPY: m_page.OnCopyPalette(BN_CLICKED, id, control, handled); break;
        case IDC_PALETTE_IMPORT: m_page.OnImportPalette(BN_CLICKED, id, control, handled); break;
        case IDC_PALETTE_EXPORT: m_page.OnExportPalette(BN_CLICKED, id, control, handled); break;
        case IDC_PALETTE_DELETE: m_page.OnDeletePalette(BN_CLICKED, id, control, handled); break;
        case IDC_PALETTE_CHOOSE_COLOR: m_page.OnChoosePaletteColor(BN_CLICKED, id, control, handled); break;
        case IDC_PALETTE_RESET_COLOR: m_page.OnResetPaletteColor(BN_CLICKED, id, control, handled); break;
        }
        if(id == IDC_PALETTE_IMPORT) {
            if(m_page.m_complexThemes.size() > complexBefore)
                SelectTheme(m_page.m_interfacePalette.GetCount() + static_cast<int>(m_page.m_complexThemes.size()) - 1);
            else if(palettesBefore < m_page.m_interfacePalette.GetCount() && CurrentComplexTheme()) {
                m_complexIndex = -1;
                UpdateXmlColors();
                ConfigureXmlSample();
                FitLocalizedLayout(false);
            }
        }
        if(id == IDC_PALETTE_CHOOSE_COLOR && role >= 0 && role < THEME_COLOR_COUNT) {
            COLORREF after[THEME_COLOR_COUNT] = {}; PreviewColors(after);
            if(after[role] != before[role]) RecordRecent(after[role]);
        }
        Refresh(); return 0;
    }
