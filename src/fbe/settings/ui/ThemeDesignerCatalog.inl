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

    int CatalogComboIndex(int row) const
    {
        CComboBox list(m_themeList);
        for(int index = 0; index < list.GetCount(); ++index)
            if(static_cast<int>(list.GetItemData(index)) == row) return index;
        return CB_ERR;
    }

    static LRESULT CALLBACK FilterCatalogClick(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
        UINT_PTR subclass, DWORD_PTR data)
    {
        if(message == WM_NCDESTROY) ::RemoveWindowSubclass(window, FilterCatalogClick, subclass);
        if(message == WM_LBUTTONDOWN || message == WM_LBUTTONUP || message == WM_MOUSEMOVE) {
            const LRESULT hit = ::SendMessageW(window, LB_ITEMFROMPOINT, 0, lParam);
            if(!HIWORD(hit) && static_cast<int>(::SendMessageW(reinterpret_cast<HWND>(data),
                CB_GETITEMDATA, LOWORD(hit), 0)) < 0) return 0;
        }
        return ::DefSubclassProc(window, message, wParam, lParam);
    }

    LRESULT OnThemeSelected(WORD notification, WORD, HWND, BOOL&)
    {
        CComboBox list(m_themeList);
        if(notification == CBN_DROPDOWN) {
            COMBOBOXINFO info = {sizeof(info)};
            if(::GetComboBoxInfo(list, &info))
                ::SetWindowSubclass(info.hwndList, FilterCatalogClick, 1, reinterpret_cast<DWORD_PTR>(m_themeList));
            return 0;
        }
        if(notification == CBN_SELENDCANCEL) {
            m_themeComboSelection = CatalogComboIndex(SelectedThemeRow());
            list.SetCurSel(m_themeComboSelection);
            return 0;
        }
        int index = list.GetCurSel();
        int row = static_cast<int>(list.GetItemData(index));
        if(row < 0 && notification == CBN_SELCHANGE && index != CB_ERR) {
            const int step = index >= m_themeComboSelection ? 1 : -1;
            const auto nextLeaf = [&](int direction) {
                for(int next = index + direction; next >= 0 && next < list.GetCount(); next += direction)
                    if(static_cast<int>(list.GetItemData(next)) >= 0) return next;
                return CB_ERR;
            };
            const int next = nextLeaf(step);
            index = next != CB_ERR ? next : nextLeaf(-step);
            row = static_cast<int>(list.GetItemData(index));
            list.SetCurSel(row >= 0 ? index : m_themeComboSelection);
        } else if(row < 0 && notification == CBN_SELENDOK) {
            m_themeComboSelection = CatalogComboIndex(SelectedThemeRow());
            list.SetCurSel(m_themeComboSelection);
        }
        if(row >= 0) {
            m_themeComboSelection = index;
            if(notification == CBN_SELENDOK || !list.GetDroppedState()) SelectTheme(row);
        }
        return 0;
    }

    LRESULT OnThemeTreeChanging(int, LPNMHDR header, BOOL&)
    {
        return reinterpret_cast<const NMTREEVIEWW*>(header)->itemNew.lParam == kEmptyCatalogGroup;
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
    static int CatalogGroupId(ThemeFamily family, ThemeKind kind)
    {
        return -10 - family * ThemeKindCount - kind;
    }

    CatalogTheme ResolveCatalogTheme(int row, int palettes) const
    {
        CatalogTheme entry = {};
        COLORREF colors[THEME_COLOR_COUNT] = {};
        const auto copy = [&](int side) {
            entry.window[side] = colors[THEME_COLOR_WINDOW];
            entry.text[side] = colors[THEME_COLOR_TEXT];
        };
        if(row >= palettes) {
            const auto& theme = m_page.m_complexThemes[row - palettes];
            entry.label = theme.name.c_str();
            entry.family = ComplexTheme;
            entry.kind = theme.light && theme.dark ? DualTheme : theme.dark ? DarkTheme : LightTheme;
            PreviewInterfaceVariant(colors, theme.light ? &*theme.light : theme.dark ? &*theme.dark : nullptr, !theme.light);
            copy(0);
            if(entry.kind == DualTheme) {
                PreviewInterfaceVariant(colors, &*theme.dark, true);
                copy(1);
            }
            return entry;
        }
        m_page.m_interfacePalette.GetLBText(row, entry.label);
        const int customIndex = row - INTERFACE_PALETTE_COUNT;
        if(customIndex >= 0 && customIndex < static_cast<int>(m_page.m_customPalettes.size())) {
            auto palette = m_page.m_customPalettes[customIndex];
            entry.family = UserTheme;
            using Base = ThemeManager::CustomPaletteBase;
            entry.kind = palette.systemDarkColors ? DualTheme :
                (palette.base == Base::Dark || palette.base == Base::Graphite || palette.base == Base::Navy) ? DarkTheme : LightTheme;
            auto darkColors = palette.systemDarkColors;
            palette.systemDarkColors.reset();
            ThemeManager::PreviewColors(entry.kind == DarkTheme ? INTERFACE_THEME_DARK : INTERFACE_THEME_LIGHT,
                INTERFACE_PALETTE_CLASSIC, &palette, colors);
            copy(0);
            if(darkColors) {
                static_cast<ThemeManager::CustomPaletteColors&>(palette) = *darkColors;
                palette.base = Base::Dark;
                ThemeManager::PreviewColors(INTERFACE_THEME_DARK, INTERFACE_PALETTE_CLASSIC, &palette, colors);
                copy(1);
            }
        } else {
            const auto named = CSettingsGeneralPage::PaletteForRow(row);
            entry.family = BuiltInTheme;
            entry.kind = named == INTERFACE_PALETTE_CLASSIC ? SystemTheme :
                (named == INTERFACE_PALETTE_HIGH_CONTRAST_LIGHT || named == INTERFACE_PALETTE_HIGH_CONTRAST_DARK) ? ContrastTheme :
                ThemeManager::NamedPaletteIsDark(named) ? DarkTheme : LightTheme;
            ThemeManager::PreviewColors(INTERFACE_THEME_AUTOMATIC, named, nullptr, colors);
            copy(0);
        }
        return entry;
    }

    static void DrawCatalogSwatch(HDC dc, RECT bounds, const CatalogTheme& theme)
    {
        const int sides = theme.kind == DualTheme ? 2 : 1;
        const LONG width = bounds.right - bounds.left;
        for(int side = 0; side < sides; ++side) {
            RECT half = bounds;
            half.left += width * side / sides;
            half.right = bounds.left + width * (side + 1) / sides;
            ::SetDCBrushColor(dc, theme.window[side]);
            ::FillRect(dc, &half, static_cast<HBRUSH>(::GetStockObject(DC_BRUSH)));
            ::SetTextColor(dc, theme.text[side]);
            ::SetBkMode(dc, TRANSPARENT);
            ::DrawTextW(dc, L"A", 1, &half, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
        ::SetDCBrushColor(dc, RGB(128, 128, 128));
        ::FrameRect(dc, &bounds, static_cast<HBRUSH>(::GetStockObject(DC_BRUSH)));
    }

    void UpdateCatalogImages(UINT dpi)
    {
        m_themeImageDpi = dpi;
        TreeView_SetImageList(m_themeTree, nullptr, TVSIL_NORMAL);
        m_themeImages.Destroy();
        const int width = UiMetrics::ScaleForDpi(28, dpi);
        const int height = UiMetrics::ScaleForDpi(16, dpi);
        CImage bitmap;
        if(!bitmap.Create(width, height, 32) ||
            !m_themeImages.Create(width, height, ILC_COLOR32, static_cast<int>(m_catalogThemes.size()), 1)) return;
        CFont font(UiMetrics::CreateDialogFontForDpi(dpi));
        for(const auto& entry : m_catalogThemes) {
            HDC dc = bitmap.GetDC();
            if(!dc) break;
            const auto previousFont = font.m_hFont ? ::SelectObject(dc, font) : nullptr;
            DrawCatalogSwatch(dc, {0, 0, width, height}, entry);
            if(previousFont) ::SelectObject(dc, previousFont);
            ::GdiFlush();
            bitmap.ReleaseDC();
            // The image list blends 32-bit images using the alpha bytes left untouched by GDI.
            for(int y = 0; y < height; ++y) {
                auto* pixels = static_cast<DWORD*>(bitmap.GetPixelAddress(0, y));
                for(int x = 0; x < width; ++x) pixels[x] |= 0xff000000UL;
            }
            ImageList_Add(m_themeImages, bitmap, nullptr);
        }
        TreeView_SetImageList(m_themeTree, m_themeImages, TVSIL_NORMAL);
    }

    LRESULT OnDrawCatalogItem(UINT, WPARAM, LPARAM param, BOOL& handled)
    {
        const auto& item = *reinterpret_cast<const DRAWITEMSTRUCT*>(param);
        if(item.CtlID != kThemeListId) { handled = FALSE; return 0; }
        const int row = static_cast<int>(item.itemData);
        const bool leaf = item.itemID != static_cast<UINT>(-1) && row >= 0 &&
            row < static_cast<int>(m_catalogThemes.size());
        const bool selected = leaf && (item.itemState & ODS_SELECTED);
        const int saved = ::SaveDC(item.hDC);
        RECT bounds = item.rcItem;
        ::SetDCBrushColor(item.hDC, ThemeManager::Color(selected ? THEME_COLOR_SELECTION_BACKGROUND : THEME_COLOR_WINDOW));
        ::FillRect(item.hDC, &bounds, static_cast<HBRUSH>(::GetStockObject(DC_BRUSH)));
        if(item.itemID != static_cast<UINT>(-1)) {
            const UINT dpi = m_themeImageDpi ? m_themeImageDpi : UiMetrics::DpiForWindow(m_hWnd);
            const bool edit = (item.itemState & ODS_COMBOBOXEDIT) != 0;
            const int inset = leaf ? (edit ? 4 : 20) : row <= -10 ? 12 : 4;
            bounds.left += UiMetrics::ScaleForDpi(inset, dpi);
            if(leaf) {
                const int height = min(static_cast<int>(bounds.bottom - bounds.top), UiMetrics::ScaleForDpi(16, dpi));
                const LONG y = (bounds.top + bounds.bottom - height) / 2;
                const LONG right = bounds.left + UiMetrics::ScaleForDpi(28, dpi);
                DrawCatalogSwatch(item.hDC, {bounds.left, y, right, y + height}, m_catalogThemes[row]);
                bounds.left = right + UiMetrics::ScaleForDpi(5, dpi);
            }
            CString label;
            CComboBox(m_themeList).GetLBText(item.itemID, label);
            ::SetTextColor(item.hDC, ThemeManager::Color(selected ? THEME_COLOR_SELECTION_TEXT : THEME_COLOR_TEXT));
            ::SetBkMode(item.hDC, TRANSPARENT);
            ::DrawTextW(item.hDC, label, label.GetLength(), &bounds, DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
            if(leaf && (item.itemState & ODS_FOCUS)) ::DrawFocusRect(item.hDC, &item.rcItem);
        }
        ::RestoreDC(item.hDC, saved);
        return TRUE;
    }

    void RebuildCatalog()
    {
        CComboBox list(m_themeList);
        for(const auto& group : m_catalogGroups)
            m_catalogExpanded[group.first] = (TreeView_GetItemState(m_themeTree, group.second, TVIS_EXPANDED) & TVIS_EXPANDED) != 0;
        list.ResetContent();
        TreeView_DeleteAllItems(m_themeTree);
        m_catalogGroups.clear();
        m_themeItems.assign(m_catalogThemes.size(), nullptr);
        const auto insert = [&](HTREEITEM parent, LPCWSTR caption, int id, int image = I_IMAGENONE) {
            CString label(caption);
            const int index = list.AddString(label);
            if(index >= 0) list.SetItemData(index, id);
            return InsertTreeItem(m_themeTree, parent, label, id, image);
        };
        const LPCWSTR roots[] = {
            L"fbe.settings.palette.group.builtin", L"fbe.settings.palette.group.custom", L"fbe.settings.palette.group.complex"
        };
        const LPCWSTR rootLabels[] = {L"Built-in themes", L"Custom themes", L"Complex themes"};
        const LPCWSTR groups[] = {
            L"fbe.settings.palette.group.system", L"fbe.settings.palette.group.light", L"fbe.settings.palette.group.dark",
            L"fbe.settings.palette.group.dual", L"fbe.settings.palette.group.contrast"
        };
        const LPCWSTR groupLabels[] = {L"System", L"Light", L"Dark", L"Light and dark variants", L"High contrast"};
        for(int family = 0; family < ThemeFamilyCount; ++family) {
            const int rootId = -2 - family;
            const auto root = insert(TVI_ROOT, FbeLoadRuntimeStringByKey(roots[family], rootLabels[family]), rootId);
            m_catalogGroups[rootId] = root;
            bool empty = true;
            for(int kind = 0; kind < ThemeKindCount; ++kind) {
                HTREEITEM group = nullptr;
                for(int row = 0; row < static_cast<int>(m_catalogThemes.size()); ++row) {
                    const auto& entry = m_catalogThemes[row];
                    if(entry.family != family || entry.kind != kind) continue;
                    if(!group) {
                        const int id = CatalogGroupId(entry.family, entry.kind);
                        group = insert(root, FbeLoadRuntimeStringByKey(groups[kind], groupLabels[kind]), id);
                        m_catalogGroups[id] = group;
                    }
                    m_themeItems[row] = insert(group, entry.label, row, row);
                    empty = false;
                }
            }
            if(empty && family != BuiltInTheme) {
                const CString label = family == UserTheme ?
                    FbeLoadRuntimeStringByKey(L"fbe.settings.palette.group.empty_custom", L"No custom themes.") :
                    FbeLoadRuntimeStringByKey(L"fbe.settings.palette.group.empty_complex", L"No complex themes.");
                insert(root, label, kEmptyCatalogGroup);
            }
        }
        for(const auto& group : m_catalogGroups)
            if(m_catalogExpanded.find(group.first) == m_catalogExpanded.end() || m_catalogExpanded[group.first])
                TreeView_Expand(m_themeTree, group.second, TVE_EXPAND);
    }

    void RefreshThemeList()
    {
        CComboBox list(m_themeList);
        const int palettes = m_page.m_interfacePalette.GetCount();
        const int count = palettes + static_cast<int>(m_page.m_complexThemes.size());
        const UINT dpi = m_testLayoutDpi ? m_testLayoutDpi : UiMetrics::DpiForWindow(m_hWnd);
        bool rebuild = count != static_cast<int>(m_catalogThemes.size());
        bool updateImages = rebuild || dpi != m_themeImageDpi;
        std::vector<CatalogTheme> entries;
        for(int row = 0; row < count; ++row) {
            auto entry = ResolveCatalogTheme(row, palettes);
            if(!rebuild) {
                const auto& before = m_catalogThemes[row];
                rebuild = entry.label != before.label || entry.family != before.family || entry.kind != before.kind;
                updateImages = updateImages || rebuild || !std::equal(entry.window, entry.window + 2, before.window)
                    || !std::equal(entry.text, entry.text + 2, before.text);
            }
            entries.push_back(std::move(entry));
        }
        m_catalogThemes = std::move(entries);
        m_syncingThemes = true;
        if(rebuild) RebuildCatalog();
        if(updateImages) {
            UpdateCatalogImages(dpi);
            list.Invalidate();
        }
        const int accepted = SelectedThemeRow();
        m_themeComboSelection = CatalogComboIndex(accepted);
        list.SetCurSel(m_themeComboSelection);
        if((rebuild || m_themeSynchronizedRow != accepted) && accepted >= 0 && accepted < count) {
            TreeView_SelectItem(m_themeTree, m_themeItems[accepted]);
            if(rebuild && m_themeSynchronizedRow == accepted) {
                for(const auto& group : m_catalogGroups) {
                    const auto state = m_catalogExpanded.find(group.first);
                    if(state != m_catalogExpanded.end() && !state->second)
                        TreeView_Expand(m_themeTree, group.second, TVE_COLLAPSE);
                }
            } else TreeView_EnsureVisible(m_themeTree, m_themeItems[accepted]);
        } else if(accepted >= 0 && accepted < count) {
            const auto group = TreeView_GetParent(m_themeTree, m_themeItems[accepted]);
            const auto root = TreeView_GetParent(m_themeTree, group);
            if((TreeView_GetItemState(m_themeTree, group, TVIS_EXPANDED) & TVIS_EXPANDED) &&
                (TreeView_GetItemState(m_themeTree, root, TVIS_EXPANDED) & TVIS_EXPANDED) &&
                TreeView_GetSelection(m_themeTree) != m_themeItems[accepted])
                TreeView_SelectItem(m_themeTree, m_themeItems[accepted]);
        }
        m_themeSynchronizedRow = accepted;
        m_syncingThemes = false;
    }
    bool BuildPaletteSourceMenu(int role, CMenu& menu) const
    {
        if(!ThemeManager::SupportsAutomaticPaletteColor(static_cast<ThemeColorRole>(role)) || !menu.CreatePopupMenu())
            return false;
        const auto value = InterfaceOverride(role);
        return menu.AppendMenu(MF_STRING | (!value ? MF_CHECKED : 0), 1,
                FbeLoadRuntimeStringByKey(L"fbe.settings.palette.source_inherit", L"Inherit from the base theme")) &&
            menu.AppendMenu(MF_STRING | (value == ThemeManager::AutomaticPaletteColor ? MF_CHECKED : 0), 2,
                FbeLoadRuntimeStringByKey(L"fbe.settings.palette.source_calculate", L"Calculate automatically"));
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
        CMenu sourceMenu;
        if(id == IDC_PALETTE_RESET_COLOR && BuildPaletteSourceMenu(selected, sourceMenu)) {
            const UINT choice = TrackButtonMenu(sourceMenu, GetDlgItem(IDC_PALETTE_RESET_COLOR));
            if(choice && StageSelectedColor(selected, choice == 2 ? ThemeManager::AutomaticPaletteColor : CLR_DEFAULT)) Refresh();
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
