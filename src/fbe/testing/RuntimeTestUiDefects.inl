if(IsFbeTestScenario(L"fb2-file-icons-runtime") || IsFbeTestScenario(L"fb2-file-icons-restored")) {
    const bool restored = IsFbeTestScenario(L"fb2-file-icons-restored");
    bool passed = true;
    CStringA report;
    const auto check = [&](const char* name, bool ok) {
        report.AppendFormat("%s=%d\n", name, ok);
        passed = passed && ok;
    };
    const UINT merge = ID_FILE_MERGE_FB2, split = ID_FILE_SPLIT_FB2;
    const HMENU fileMenu = ::GetSubMenu(m_MenuBar.GetMenu(), 0);
    check("file_menu_commands", FindMenuPositionByCommand(fileMenu, merge) >= 0 &&
        FindMenuPositionByCommand(fileMenu, split) >= 0 && !RequiresOpenDocument(merge) && !RequiresOpenDocument(split));
    check("tooltips", !GetRuntimeToolbarToolTipText(merge).IsEmpty() && !GetRuntimeToolbarToolTipText(split).IsEmpty());
    const auto present = [this](UINT command) { return m_CmdToolbar.CommandToIndex(command) >= 0; };
    if(restored) {
        check("layout_restored", !present(merge) && present(split));
    } else {
        const auto has = [](const TBBUTTONS& buttons, UINT command) {
            for(int i = 0; i < buttons.GetSize(); ++i)
                if(buttons[i].idCommand == static_cast<int>(command)) return true;
            return false;
        };
        TBBUTTONS catalog, defaults;
        check("catalog", GetAvailableButtons(m_CmdToolbar, catalog) && has(catalog, merge) && has(catalog, split));
        check("defaults", GetDefaultButtons(m_CmdToolbar, defaults) && has(defaults, merge) && !has(defaults, split) &&
            present(merge) && !present(split));
        std::vector<PortableToolbarItem> layout;
        const bool captured = ToolbarLayoutAdapter::Capture(m_CmdToolbar, layout);
        std::vector<TBBUTTON> available;
        for(int i = 0; i < catalog.GetSize(); ++i) available.push_back(catalog[i]);
        const auto apply = [&] {
            return ToolbarLayoutAdapter::Apply(m_CmdToolbar, layout, available) && UpdateCommandToolbarItems(layout);
        };
        PortableToolbarItem added = {};
        added.command = static_cast<int>(split);
        layout.push_back(added);
        check("customize", captured && apply() && present(split));
        const auto graphics = [this](UINT dpi) {
            const int expectedSize = UiMetrics::ScaleForDpi(_Settings.GetMainToolbarIconSize(), dpi);
            if(!RebuildCommandToolbarImages(dpi)) return false;
            const HIMAGELIST images = m_CmdToolbar.GetImageList();
            int width = 0, height = 0;
            if(!::ImageList_GetIconSize(images, &width, &height) || width != expectedSize || height != expectedSize)
                return false;
            UpdateFb2FileMenuIcons(m_MenuBar, ATL::_AtlBaseModule.GetModuleInstance(), dpi);
            int priorImage = -1;
            std::vector<DWORD> priorPixels;
            for(const auto& item : kFb2FileCommandImages) {
                const LRESULT bitmapIndex = m_CmdToolbar.SendMessage(TB_GETBITMAP, item.command);
                if(bitmapIndex < 0 || bitmapIndex >= ::ImageList_GetImageCount(images) || bitmapIndex == priorImage)
                    return false;
                priorImage = static_cast<int>(bitmapIndex);
                const HBITMAP menuBitmap = ThemeManager::NativeMenuBitmap(item.command);
                const int size = UiMetrics::ScaleForDpi(16, dpi);
                DIBSECTION section = {};
                ::GdiFlush();
                if(::GetObjectW(menuBitmap, sizeof(section), &section) != sizeof(section) ||
                    !section.dsBm.bmBits || section.dsBm.bmWidth != size ||
                    abs(section.dsBmih.biHeight) != size || section.dsBm.bmBitsPixel != 32)
                    return false;
                const DWORD* begin = static_cast<const DWORD*>(section.dsBm.bmBits);
                const std::vector<DWORD> pixels(begin, begin + size * size);
                const bool visible = std::any_of(pixels.begin(), pixels.end(), [](DWORD value) { return (value >> 24) != 0; });
                const bool smooth = std::any_of(pixels.begin(), pixels.end(), [](DWORD value) {
                    const DWORD alpha = value >> 24;
                    return alpha > 0 && alpha < 255;
                });
                if((pixels.front() >> 24) || !visible || !smooth || pixels == priorPixels) return false;
                priorPixels = pixels;
            }
            return true;
        };
        const auto exercise = [&](InterfacePalette palette) {
            if(!ThemeManager::SetNamedPalette(palette)) return false;
            bool ok = true;
            for(const int size : {16, 20, 24, 32}) {
                _Settings.SetMainToolbarIconSize(size);
                for(const UINT dpi : {96U, 144U, 192U}) ok = graphics(dpi) && ok;
            }
            return ok;
        };
        const InterfacePalette original = ThemeManager::GetNamedPalette();
        const int oldSize = _Settings.GetMainToolbarIconSize();
        check("light_dpi", exercise(INTERFACE_PALETTE_CATPPUCCIN_LATTE));
        check("dark_dpi", exercise(INTERFACE_PALETTE_GRAPHITE));
        wchar_t contrastValue[8] = {};
        const DWORD oldContrast = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_FORCE_HIGH_CONTRAST", contrastValue, _countof(contrastValue));
        ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_FORCE_HIGH_CONTRAST", L"1");
        ThemeManager::RefreshSystemTheme();
        check("high_contrast_dpi", ThemeManager::IsHighContrast() && exercise(INTERFACE_PALETTE_GRAPHITE));
        ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_FORCE_HIGH_CONTRAST", oldContrast ? contrastValue : nullptr);
        ThemeManager::RefreshSystemTheme();
        const DWORD before = ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
        bool rebuilt = true;
        for(int i = 0; i < 12; ++i) rebuilt = graphics(i % 2 ? 96 : 192) && rebuilt;
        const DWORD after = ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
        check("gdi_rebuild", rebuilt && before && after && after <= before + 2);
        _Settings.SetMainToolbarIconSize(32);
        const UINT dpi = UiMetrics::DpiForWindow(m_hWnd);
        const bool largeIcons = RebuildCommandToolbarImages(dpi);
        ScriptsToolbarTarget target = {};
        target.toolbar = m_CmdToolbar;
        target.items = layout;
        target.items.erase(std::remove_if(target.items.begin(), target.items.end(), [split](const PortableToolbarItem& item) {
            return item.command == static_cast<int>(split);
        }), target.items.end());
        ScriptsToolbarCommand splitCommand = {};
        splitCommand.command = ID_FILE_SPLIT_FB2;
        splitCommand.name = GetRuntimeToolbarToolTipText(split);
        CScriptsToolbarCustomizeDlg customize(m_CmdToolbar, {splitCommand}, defaults, _Settings, {target},
            [](const CString&, const std::vector<PortableToolbarItem>&) { return true; }, false, CString());
        bool spacedRows = false, availableCommand = false;
        if(largeIcons && customize.Create(m_hWnd)) {
            const int expected = UiMetrics::ScaleForDpi(32, dpi) +
                UiMetrics::ScaleForDpi(8, UiMetrics::DpiForWindow(customize));
            const HWND list = customize.GetDlgItem(IDC_SCRIPTS_TOOLBAR_CURRENT);
            spacedRows = ::SendMessageW(list, LB_GETITEMHEIGHT, 0, 0) == expected;
            const HWND availableList = customize.GetDlgItem(IDC_SCRIPTS_TOOLBAR_AVAILABLE);
            availableCommand = ::SendMessageW(availableList, LB_FINDSTRINGEXACT, static_cast<WPARAM>(-1),
                reinterpret_cast<LPARAM>(splitCommand.name.GetString())) != LB_ERR;
            customize.DestroyWindow();
        }
        check("customize_command_icon_spacing", spacedRows);
        check("customize_available_command", availableCommand);
        _Settings.SetMainToolbarIconSize(oldSize);
        ThemeManager::SetNamedPalette(original);
        check("restore_dpi", graphics(UiMetrics::DpiForWindow(m_hWnd)));
        layout.erase(std::remove_if(layout.begin(), layout.end(), [merge](const PortableToolbarItem& item) {
            return item.command == static_cast<int>(merge);
        }), layout.end());
        check("layout_saved", apply() && !present(merge) && present(split));
    }
    report.AppendFormat("result=%s\n", passed ? "PASS" : "FAIL");
    DWORD written = 0;
    output.Write(report, report.GetLength(), &written);
    output.Close();
    ::PostQuitMessage(passed ? 0 : 1);
    return 0;
}
if (IsFbeTestScenario(L"quality-icon-theme-runtime")) {
    const InterfacePalette original = ThemeManager::GetNamedPalette();
    auto draw = [&](bool adapted, bool live) {
        std::vector<DWORD> result;
        HIMAGELIST list = live ? static_cast<HIMAGELIST>(m_CmdToolbar.GetImageList()) : ::ImageList_Create(32, 32, ILC_COLOR32, 1, 1);
        HICON icon = live ? nullptr : static_cast<HICON>(::LoadImageW(_Module.GetResourceInstance(), MAKEINTRESOURCEW(IDI_FB2_QUALITY), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR));
        int index = -1;
        if (live) { TBBUTTON button = {}; const int position = m_CmdToolbar.CommandToIndex(ID_FILE_QUALITY_CHECK); if (position >= 0 && m_CmdToolbar.GetButton(position, &button)) index = button.iBitmap; }
        else if (list && icon) index = adapted ? AddFb2FileToolbarIcon(list, _Module.GetResourceInstance(), IDI_FB2_QUALITY, 32) : ::ImageList_AddIcon(list, icon);
        BITMAPINFO info = {}; info.bmiHeader.biSize = sizeof(info.bmiHeader); info.bmiHeader.biWidth = 32; info.bmiHeader.biHeight = -32; info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32;
        void* bits = nullptr; HBITMAP bitmap = ::CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0); HDC dc = ::CreateCompatibleDC(nullptr);
        if (bitmap && bits && dc && index >= 0) {
            HGDIOBJ previous = ::SelectObject(dc, bitmap);
            if (previous && previous != HGDI_ERROR) {
                DWORD* pixels = static_cast<DWORD*>(bits); std::fill(pixels, pixels + 1024, 0x00232323);
                if (::ImageList_Draw(list, index, dc, 0, 0, ILD_TRANSPARENT)) { ::GdiFlush(); result.assign(pixels, pixels + 1024); }
                ::SelectObject(dc, previous);
            }
        }
        if (dc) ::DeleteDC(dc); if (bitmap) ::DeleteObject(bitmap); if (icon) ::DestroyIcon(icon); if (list && !live) ::ImageList_Destroy(list);
        return result;
    };
    const bool lightSet = ThemeManager::SetNamedPalette(INTERFACE_PALETTE_CATPPUCCIN_LATTE);
    const auto lightOriginal = draw(false, false), lightAdapted = draw(true, false);
    const int oldSize = _Settings.GetMainToolbarIconSize(); _Settings.SetMainToolbarIconSize(32);
    const bool lightRebuilt = RebuildCommandToolbarImages(96); const auto lightLive = draw(true, true);
    const bool darkSet = ThemeManager::SetNamedPalette(INTERFACE_PALETTE_GRAPHITE);
    const auto darkOriginal = draw(false, false), darkAdapted = draw(true, false);
    const bool darkRebuilt = RebuildCommandToolbarImages(96); const auto darkLive = draw(true, true);
    unsigned brighter = 0, drawn = 0;
    if (darkOriginal.size() == darkAdapted.size()) for (size_t i = 0; i < darkOriginal.size(); ++i) {
        const DWORD a = darkOriginal[i], b = darkAdapted[i];
        if ((a & 0x00ffffff) != 0x00232323) ++drawn;
        const int sumA = static_cast<int>((a & 255) + ((a >> 8) & 255) + ((a >> 16) & 255));
        const int sumB = static_cast<int>((b & 255) + ((b >> 8) & 255) + ((b >> 16) & 255));
        if (sumB > sumA + 60) ++brighter;
    }
    ThemeManager::SetNamedPalette(original); _Settings.SetMainToolbarIconSize(oldSize); RebuildCommandToolbarImages(UiMetrics::DpiForWindow(m_hWnd));
    const bool liveMatches = lightRebuilt && darkRebuilt && lightLive == lightAdapted && darkLive == darkAdapted;
    const bool lightAdaptedPixels = !lightOriginal.empty() && lightOriginal.size() == lightAdapted.size() && lightOriginal != lightAdapted;
    const bool passed = lightSet && darkSet && lightAdaptedPixels && brighter >= 5 && liveMatches;
    CStringA report; report.Format("result=%s\nlight_adapted=%d\ndark_brighter_pixels=%u\ndrawn=%u\nlive_toolbar=%d\n", passed ? "PASS" : "FAIL", lightAdaptedPixels, brighter, drawn, liveMatches);
    DWORD written = 0; output.Write(report, report.GetLength(), &written); output.Close(); ::PostQuitMessage(passed ? 0 : 1); return 0;
}
if(IsFbeTestScenario(L"plugin-menu-icons-runtime")) {
    const auto guiResources = []() {
        ::GdiFlush();
        const HANDLE process = ::GetCurrentProcess();
        return std::pair<DWORD, DWORD>(::GetGuiResources(process, GR_GDIOBJECTS),
            ::GetGuiResources(process, GR_USEROBJECTS));
    };
    // Measure the idle control before exercising any menu operations. During
    // startup, unrelated system components can still allocate USER objects.
    // Require two seconds of unchanged counts before taking a resource sample.
    // Shell modal dialogs also need queued activation and teardown dispatched.
    const auto settleResources = [&](CStringA& report, bool dispatchMessages = false) {
        const char* phase = dispatchMessages ? "dialog_idle" : "idle";
        auto previous = guiResources();
        const ULONGLONG started = ::GetTickCount64();
        ULONGLONG stableSince = started;
        report.AppendFormat("%s_start gdi=%lu user=%lu\n", phase, previous.first, previous.second);
        while(::GetTickCount64() - started < 10000) {
            if(dispatchMessages) {
                MSG pending = {};
                if(::PeekMessageW(&pending, nullptr, 0, 0, PM_REMOVE)) {
                    if(pending.message == WM_QUIT) {
                        ::PostQuitMessage(static_cast<int>(pending.wParam));
                        report.AppendFormat("%s_quit=1\n", phase);
                        return false;
                    }
                    ::TranslateMessage(&pending);
                    ::DispatchMessageW(&pending);
                } else {
                    ::MsgWaitForMultipleObjectsEx(0, nullptr, 25, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                }
            } else {
                ::Sleep(25);
            }
            const auto current = guiResources();
            const ULONGLONG now = ::GetTickCount64();
            if(current != previous) {
                report.AppendFormat("%s_change elapsed-ms=%llu gdi=%lu->%lu user=%lu->%lu\n",
                    phase, now - started, previous.first, current.first, previous.second, current.second);
                previous = current;
                stableSince = now;
            }
            if(now - stableSince >= 2000) {
                report.AppendFormat("%s_stable elapsed-ms=%llu gdi=%lu user=%lu\n",
                    phase, now - started, current.first, current.second);
                return true;
            }
        }
        report.AppendFormat("%s_stability_timeout=1\n", phase);
        return false;
    };
    wchar_t resourcePhase[32] = {};
    if(::GetEnvironmentVariableW(L"FBE_NEXT_TEST_MENU_RESOURCE_PHASE", resourcePhase, _countof(resourcePhase))) {
        CStringA report;
        const UINT dpi = UiMetrics::DpiForWindow(m_hWnd);
        const HINSTANCE module = ATL::_AtlBaseModule.GetModuleInstance();
        const auto phase = CStringW(resourcePhase);
        bool known = phase == L"idle" || phase == L"standard" || phase == L"native" ||
            phase == L"native-rebuild" || phase == L"fonts" || phase == L"setting" ||
            phase == L"theme" || phase == L"combined";
        auto refresh = [&]() {
            if(phase == L"standard" || phase == L"combined") UpdateStandardSvgMenuIcons(m_MenuBar);
            if(phase == L"native" || phase == L"combined") RegisterCommandBarNativeMenuBitmaps(m_MenuBar, dpi, m_plugins, true);
            if(phase == L"native-rebuild") {
                RebuildOwnedNativeMenuBitmaps(module, dpi);
                RegisterCommandBarNativeMenuBitmaps(m_MenuBar, dpi, m_plugins);
            }
            if(phase == L"fonts") {
                UiMetrics::InvalidateSystemFonts();
                UiMetrics::UpdateForWindow(m_hWnd);
                m_MenuBar.ApplyUiFont();
            }
            if(phase == L"setting") SendMessage(WM_SETTINGCHANGE, SPI_SETNONCLIENTMETRICS, 0);
            if(phase == L"theme") SendMessage(WM_FBE_THEMECHANGED, 0, 0);
        };
        const bool settledMode = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_MENU_RESOURCE_SETTLED", nullptr, 0) > 0;
        const bool settledOk = !settledMode || settleResources(report);
        const auto initial = guiResources();
        auto previous = initial;
        bool unchanged = true;
        const ULONGLONG started = ::GetTickCount64();
        report.AppendFormat("phase=%ls cycle=0 gdi=%lu user=%lu\n", resourcePhase, initial.first, initial.second);
        for(int cycle = 1; known && settledOk && cycle <= 100; ++cycle) {
            const auto before = guiResources();
            refresh();
            const auto after = guiResources();
            ::Sleep(10);
            const auto settled = guiResources();
            unchanged = unchanged && before == initial && after == initial && settled == initial;
            if(before != previous || after != before || settled != after)
                report.AppendFormat("change cycle=%d before=%lu/%lu after=%lu/%lu settled=%lu/%lu\n",
                    cycle, before.first, before.second, after.first, after.second, settled.first, settled.second);
            previous = settled;
            if(cycle == 10 || cycle == 30 || cycle == 60 || cycle == 100)
                report.AppendFormat("phase=%ls cycle=%d gdi=%lu user=%lu elapsed-ms=%llu\n",
                    resourcePhase, cycle, settled.first, settled.second, ::GetTickCount64() - started);
        }
        const bool passed = known && settledOk && unchanged;
        report.AppendFormat("result=%s\n", passed ? "PASS" : "FAIL");
        DWORD written = 0;
        output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
        output.Close();
        ::PostQuitMessage(passed ? 0 : 1);
        return 0;
    }
    CStringA report;
    const bool idleReady = settleResources(report);
    const HMENU file = ::GetSubMenu(m_MenuBar.GetMenu(), 0);
    const FilePluginMenus positions = FindFilePluginMenus(file);
    const HMENU importMenu = positions.importPosition >= 0 ? ::GetSubMenu(file, positions.importPosition) : nullptr;
    const HMENU exportMenu = positions.exportPosition >= 0 ? ::GetSubMenu(file, positions.exportPosition) : nullptr;
    const auto hasBatchCommand = [](HMENU menu, int pluginCount, UINT command) {
        return ::GetMenuItemCount(menu) == pluginCount + 1 && ::GetMenuItemID(menu, pluginCount) == command;
    };
    const bool importLayout = hasBatchCommand(importMenu, 2, ID_FILE_BATCH_IMPORT);
    const bool exportLayout = hasBatchCommand(exportMenu, 4, ID_FILE_BATCH_EXPORT);
    report.AppendFormat("import_layout=%d export_layout=%d\n", importLayout, exportLayout);
    bool passed = idleReady && importLayout && exportLayout;
    const HINSTANCE module = ATL::_AtlBaseModule.GetModuleInstance();
    for(UINT dpi : {96U, 120U, 144U, 168U, 192U}) {
        RebuildOwnedNativeMenuBitmaps(module, dpi);
        RegisterCommandBarNativeMenuBitmaps(m_MenuBar, dpi, m_plugins);
        const int size = UiMetrics::ScaleForDpi(16, dpi);
        CImageList svgImages;
        const bool svgReady = ToolbarFactory::CreateCommandToolbarImages(svgImages, IDR_MAINFRAME, dpi, 16);
        CImageListManaged svgOwner(svgImages.Detach());
        const auto svgCommands = ToolbarFactory::ToolbarImageCommands(IDR_MAINFRAME);
        const auto menuCommands = ToolbarFactory::ToolbarImageCommands(IDR_MAINFRAME_SMALL);
        unsigned matched = 0, legacy = 0;
        for(const UINT command : menuCommands) {
            const auto cell = std::find(svgCommands.begin(), svgCommands.end(), command);
            const HBITMAP actual = ThemeManager::NativeMenuBitmap(command);
            DIBSECTION bitmap = {};
            if(::GetObjectW(actual, sizeof(bitmap), &bitmap) != sizeof(bitmap) ||
                bitmap.dsBm.bmWidth != size || abs(bitmap.dsBmih.biHeight) != size ||
                bitmap.dsBm.bmBitsPixel != 32 || !bitmap.dsBm.bmBits) continue;
            if(cell == svgCommands.end()) { ++legacy; continue; }
            if(!svgReady) continue;
            CIcon source(::ImageList_GetIcon(svgOwner, static_cast<int>(cell - svgCommands.begin()), ILD_TRANSPARENT));
            CBitmap expected(FbeScripts::Detail::CreateMenuBitmap(source, size));
            DIBSECTION expectedBitmap = {};
            if(::GetObjectW(expected, sizeof(expectedBitmap), &expectedBitmap) != sizeof(expectedBitmap) ||
                !expectedBitmap.dsBm.bmBits) continue;
            ::GdiFlush();
            const auto* pixels = static_cast<const DWORD*>(bitmap.dsBm.bmBits);
            if(memcmp(pixels, expectedBitmap.dsBm.bmBits, size * size * sizeof(DWORD)) == 0 &&
                std::any_of(pixels, pixels + size * size, [](DWORD pixel) { return (pixel >> 24) != 0; })) ++matched;
        }
        report.AppendFormat("menu_dpi=%u svg_matched=%u legacy_retained=%u\n", dpi, matched, legacy);
        passed = matched == 25 && legacy == 10 && passed;
        std::set<std::vector<DWORD>> images;
        for(HMENU menu : {importMenu, exportMenu}) {
            const UINT batchCommand = menu == importMenu ? ID_FILE_BATCH_IMPORT : ID_FILE_BATCH_EXPORT;
            for(int index = 0; index < ::GetMenuItemCount(menu); ++index) {
                const UINT command = ::GetMenuItemID(menu, index);
                if(command == batchCommand) continue;
                CIcon icon(m_plugins.LoadMenuIcon(command, size));
                CBitmap expected(FbeScripts::Detail::CreateMenuBitmap(icon, size));
                const HBITMAP actual = ThemeManager::NativeMenuBitmap(command);
                DIBSECTION bitmap = {}, expectedBitmap = {};
                ::GdiFlush();
                if(::GetObjectW(actual, sizeof(bitmap), &bitmap) != sizeof(bitmap) ||
                    ::GetObjectW(expected, sizeof(expectedBitmap), &expectedBitmap) != sizeof(expectedBitmap) ||
                    bitmap.dsBm.bmWidth != size || abs(bitmap.dsBmih.biHeight) != size ||
                    bitmap.dsBm.bmBitsPixel != 32 || !bitmap.dsBm.bmBits || !expectedBitmap.dsBm.bmBits) continue;
                const auto* pixels = static_cast<const DWORD*>(bitmap.dsBm.bmBits);
                const int count = size * size;
                if(memcmp(pixels, expectedBitmap.dsBm.bmBits, count * sizeof(DWORD)) == 0 &&
                    std::any_of(pixels, pixels + count, [](DWORD pixel) { return (pixel >> 24) != 0; }))
                    images.emplace(pixels, pixels + count);
            }
        }
        report.AppendFormat("dpi=%u size=%d distinct_icons=%u\n", dpi, size, static_cast<unsigned>(images.size()));
        passed = images.size() == 6 && passed;
    }

    const UINT dpi = UiMetrics::DpiForWindow(m_hWnd);
    RebuildOwnedNativeMenuBitmaps(module, dpi);
    RegisterCommandBarNativeMenuBitmaps(m_MenuBar, dpi, m_plugins);
    const auto refreshMenus = [&]() {
        UpdateStandardSvgMenuIcons(m_MenuBar);
        RegisterCommandBarNativeMenuBitmaps(m_MenuBar, dpi, m_plugins, true);
    };
    // Deferred window cleanup can release USER objects during the loop.
    constexpr auto menuResourcesStable = [](std::pair<DWORD, DWORD> initial, std::pair<DWORD, DWORD> current) {
        return current.first == initial.first && current.second <= initial.second;
    };
    static_assert(menuResourcesStable({2289, 795}, {2289, 794}));
    static_assert(!menuResourcesStable({2289, 795}, {2289, 796}));
    static_assert(!menuResourcesStable({2289, 795}, {2290, 794}));
    const auto menuInitial = guiResources();
    for(int cycle = 1; cycle <= 100; ++cycle) {
        refreshMenus();
        const auto current = guiResources();
        passed = menuResourcesStable(menuInitial, current) && passed;
        if(cycle == 10 || cycle == 30 || cycle == 60 || cycle == 100 || current != menuInitial)
            report.AppendFormat("menu_refresh cycle=%d gdi=%lu->%lu user=%lu->%lu\n",
                cycle, menuInitial.first, current.first, menuInitial.second, current.second);
    }
    wchar_t captures[MAX_PATH] = {};
    const DWORD captureLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_ARTIFACT_DIR", captures, _countof(captures));
    if(captureLength > 0 && captureLength < _countof(captures) && importMenu && exportMenu) {
        ShowWindow(SW_SHOWNORMAL);
        UpdateWindow();
        PluginOptionsProbe::captures = captures;
        struct PopupCapture {
            static void CALLBACK Tick(HWND, UINT, UINT_PTR timer, DWORD) {
                ::KillTimer(NULL, timer);
                ::EnumThreadWindows(::GetCurrentThreadId(), [](HWND window, LPARAM) -> BOOL {
                    wchar_t className[16] = {};
                    ::GetClassNameW(window, className, _countof(className));
                    if(wcscmp(className, L"#32768") != 0 || !::IsWindowVisible(window)) return TRUE;
                    Captured() = PluginOptionsProbe::Capture(window, L"menu");
                    return FALSE;
                }, 0);
                ::EndMenu();
            }
            static bool& Captured() { static bool value = false; return value; }
        };
        RECT bounds = {};
        m_MenuBar.GetWindowRect(&bounds);
        for(InterfaceTheme theme : {INTERFACE_THEME_LIGHT, INTERFACE_THEME_DARK}) {
            ThemeManager::SetSelectedTheme(theme);
            ThemeManager::ApplyToWindow(m_hWnd);
            for(HMENU menu : {importMenu, exportMenu}) {
                PluginOptionsProbe::prefix = menu == importMenu ? L"import" : L"export";
                PluginOptionsProbe::prefix += theme == INTERFACE_THEME_LIGHT ? L"-light" : L"-dark";
                PopupCapture::Captured() = false;
                ::SetForegroundWindow(m_hWnd);
                ::SetActiveWindow(m_hWnd);
                const UINT_PTR timer = ::SetTimer(NULL, 0, 120, PopupCapture::Tick);
                if(timer) {
                    ThemeManager::TrackPopupMenu(menu, TPM_NONOTIFY, bounds.left + 32, bounds.bottom, m_hWnd);
                    ::KillTimer(NULL, timer);
                }
                report.AppendFormat("capture=%ls success=%d\n", PluginOptionsProbe::prefix.c_str(), PopupCapture::Captured());
                passed = PopupCapture::Captured() && passed;
            }
        }
        PluginOptionsProbe::captures.clear();
    }
    if(::GetEnvironmentVariableW(L"FBE_NEXT_TEST_PLUGIN_FILE_ICONS", nullptr, 0) > 0) {
        struct DialogProbe {
            HWND file = nullptr;
            const PluginUiController* plugins = nullptr;
            UINT command = 0;
            unsigned ticks = 0, settingsOpened = 0;
            bool wantsSettings = false, settingsRequested = false;
            bool fileIcon = false, settingsIcon = true, captured = true;
            bool checkingNotice = false, noticeIcon = false;

            bool Matches(HWND window, UINT windowDpi) const {
                if(::GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_DLGMODALFRAME) return false;
                for(const WPARAM kind : {WPARAM(ICON_SMALL), WPARAM(ICON_BIG)}) {
                    const int size = UiMetrics::ScaleForDpi(kind == ICON_SMALL ? 16 : 32, windowDpi);
                    CIcon expectedIcon(plugins->LoadMenuIcon(command, size));
                    const auto icon = reinterpret_cast<HICON>(::SendMessageW(window, WM_GETICON, kind, 0));
                    ICONINFO info = {};
                    if(!icon || !::GetIconInfo(icon, &info)) return false;
                    CBitmap color(info.hbmColor), mask(info.hbmMask);
                    BITMAP shape = {};
                    if(::GetObjectW(color, sizeof(shape), &shape) != sizeof(shape) ||
                        shape.bmWidth != size || shape.bmHeight != size) return false;
                    CBitmap actual(FbeScripts::Detail::CreateMenuBitmap(icon, size));
                    CBitmap expected(FbeScripts::Detail::CreateMenuBitmap(expectedIcon, size));
                    DIBSECTION left = {}, right = {};
                    ::GdiFlush();
                    if(::GetObjectW(actual, sizeof(left), &left) != sizeof(left) ||
                        ::GetObjectW(expected, sizeof(right), &right) != sizeof(right) ||
                        !left.dsBm.bmBits || !right.dsBm.bmBits ||
                        memcmp(left.dsBm.bmBits, right.dsBm.bmBits, size * size * sizeof(DWORD)) != 0)
                        return false;
                }
                return true;
            }

            bool CheckDpi(HWND window) const {
                const UINT original = UiMetrics::DpiForWindow(window);
                if(!Matches(window, original)) return false;
                RECT bounds = {};
                ::GetWindowRect(window, &bounds);
                bool matched = true;
                for(const UINT target : {96U, 120U, 144U, 192U, original}) {
                    ::SendMessageW(window, WM_DPICHANGED, MAKEWPARAM(target, target), reinterpret_cast<LPARAM>(&bounds));
                    matched = Matches(window, target) && matched;
                }
                return matched;
            }

            void Capture(HWND window, LPCWSTR suffix) {
                if(!PluginOptionsProbe::captures.empty())
                    captured = PluginOptionsProbe::Capture(window, suffix) && captured;
            }

            static void CALLBACK Tick(HWND owner, UINT, UINT_PTR, DWORD) {
                auto* probe = reinterpret_cast<DialogProbe*>(::GetPropW(owner, L"FBE.Test.PluginFileIcon"));
                if(!probe) return;
                ++probe->ticks;
                if(probe->checkingNotice) {
                    ::EnumThreadWindows(::GetCurrentThreadId(), [](HWND window, LPARAM data) -> BOOL {
                        auto& dialog = *reinterpret_cast<DialogProbe*>(data);
                        wchar_t type[32] = {}, caption[32] = {};
                        ::GetClassNameW(window, type, _countof(type));
                        ::GetWindowTextW(window, caption, _countof(caption));
                        if(!::GetWindow(window, GW_OWNER) || !::IsWindowVisible(window) ||
                            wcscmp(caption, L"Plugin notification") != 0 ||
                            (wcscmp(type, L"#32770") != 0 && wcscmp(type, L"FBEThemedMessageDialog") != 0)) return TRUE;
                        if(!::SendMessageW(window, WM_GETICON, ICON_SMALL, 0) && dialog.ticks < 20) return FALSE;
                        dialog.Capture(window, L"notice");
                        dialog.noticeIcon = dialog.CheckDpi(window);
                        const HWND button = ::GetDlgItem(window, IDOK);
                        if(button)
                            ::PostMessageW(window, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), reinterpret_cast<LPARAM>(button));
                        else
                            ::PostMessageW(window, WM_CLOSE, 0, 0);
                        return FALSE;
                    }, reinterpret_cast<LPARAM>(probe));
                    return;
                }
                const HWND file = ModernFileDialog::DialogWindowOnThread();
                if(!file || !::IsWindowVisible(file)) {
                    if(probe->ticks >= 20) {
                        ::EnumThreadWindows(::GetCurrentThreadId(), [](HWND window, LPARAM data) -> BOOL {
                            if(window != reinterpret_cast<HWND>(data) && ::IsWindowVisible(window) &&
                                (::GetWindowLongPtrW(window, GWL_STYLE) & WS_CAPTION) == WS_CAPTION)
                                ::PostMessageW(window, WM_CLOSE, 0, 0);
                            return TRUE;
                        }, reinterpret_cast<LPARAM>(owner));
                    }
                    return;
                }
                if(probe->settingsRequested && !::IsWindowEnabled(file)) {
                    ::EnumThreadWindows(::GetCurrentThreadId(), [](HWND window, LPARAM data) -> BOOL {
                        auto& dialog = *reinterpret_cast<DialogProbe*>(data);
                        if(window == dialog.file || !::GetWindow(window, GW_OWNER) || !::IsWindowVisible(window) ||
                            (::GetWindowLongPtrW(window, GWL_STYLE) & WS_CAPTION) != WS_CAPTION) return TRUE;
                        if(dialog.settingsOpened == 0) dialog.Capture(window, L"settings");
                        dialog.settingsIcon = dialog.CheckDpi(window) && dialog.settingsIcon;
                        ++dialog.settingsOpened;
                        dialog.settingsRequested = false;
                        ::PostMessageW(window, WM_CLOSE, 0, 0);
                        return FALSE;
                    }, reinterpret_cast<LPARAM>(probe));
                    return;
                }
                if(!probe->file) {
                    probe->fileIcon = probe->Matches(file, UiMetrics::DpiForWindow(file));
                    if(!probe->fileIcon && probe->ticks < 15) return;
                    probe->file = file;
                    probe->Capture(file, L"file");
                }
                if(probe->wantsSettings && probe->settingsOpened < 2 && probe->ticks < 30) {
                    if(probe->settingsRequested) return;
                    HWND button = nullptr;
                    ::EnumChildWindows(file, [](HWND child, LPARAM data) -> BOOL {
                        wchar_t type[16] = {}, text[120] = {};
                        ::GetClassNameW(child, type, _countof(type));
                        if(_wcsicmp(type, L"Button") != 0) return TRUE;
                        ::GetWindowTextW(child, text, _countof(text));
                        CString caption(text);
                        caption.MakeLower();
                        if(caption.Find(L"options") < 0 && caption.Find(L"settings") < 0 &&
                            caption.Find(L"настройки") < 0 && caption.Find(L"параметры") < 0) return TRUE;
                        *reinterpret_cast<HWND*>(data) = child;
                        return FALSE;
                    }, reinterpret_cast<LPARAM>(&button));
                    if(button) {
                        probe->settingsRequested = true;
                        ::SetActiveWindow(file);
                        ::PostMessageW(button, BM_CLICK, 0, 0);
                    }
                    return;
                }
                ::KillTimer(owner, 0x4649);
                probe->fileIcon = probe->CheckDpi(file) && probe->fileIcon;
                ::PostMessageW(file, WM_CLOSE, 0, 0);
            }
        };
        const auto originalTheme = ThemeManager::GetSelectedTheme();
        if(captureLength > 0 && captureLength < _countof(captures))
            PluginOptionsProbe::captures = captures;
        for(const auto theme : {INTERFACE_THEME_LIGHT, INTERFACE_THEME_DARK}) {
            ThemeManager::SetSelectedTheme(theme);
            ThemeManager::ApplyToWindow(m_hWnd);
            std::pair<DWORD, DWORD> baseline = {};
            // The first pass initializes Shell helpers. Two settled passes
            // then establish the warmed ceiling. A further pass confirms
            // any excess against that same ceiling.
            constexpr int referencePasses = 3;
            for(int cycle = 0; cycle <= referencePasses + 1; ++cycle) {
                for(HMENU menu : {importMenu, exportMenu}) {
                    const UINT batchCommand = menu == importMenu ? ID_FILE_BATCH_IMPORT : ID_FILE_BATCH_EXPORT;
                    for(int index = 0; index < ::GetMenuItemCount(menu); ++index) {
                        const UINT command = ::GetMenuItemID(menu, index);
                        if(command == batchCommand) continue;
                        const auto& clsids = menu == importMenu ? m_plugins.ImportPlugins() : m_plugins.ExportPlugins();
                        const PluginDescriptor* plugin = index < clsids.GetSize() ? m_plugins.Manager().FindPlugin(clsids[index]) : nullptr;
                        if(!plugin) { passed = false; continue; }
                        const bool settings = plugin->id != L"export-fb3" && plugin->id != L"import-fb3";
                        PluginOptionsProbe::prefix = static_cast<LPCWSTR>(plugin->id);
                        PluginOptionsProbe::prefix += theme == INTERFACE_THEME_LIGHT ? L"-light" : L"-dark";
                        DialogProbe probe;
                        probe.plugins = &m_plugins;
                        probe.command = command;
                        probe.wantsSettings = settings;
                        CStringA stage;
                        stage.Format("opening=%ls theme=%d cycle=%d\n", static_cast<LPCWSTR>(plugin->id),
                            static_cast<int>(theme), cycle);
                        DWORD stageBytes = 0;
                        output.Write(stage, static_cast<DWORD>(stage.GetLength()), &stageBytes);
                        output.Flush();
                        ::SetPropW(m_hWnd, L"FBE.Test.PluginFileIcon", &probe);
                        const auto timer = ::SetTimer(m_hWnd, 0x4649, 100, DialogProbe::Tick);
                        if(timer) {
                            SendMessage(WM_COMMAND, command);
                            ::KillTimer(m_hWnd, timer);
                        }
                        probe.checkingNotice = true;
                        probe.ticks = 0;
                        const auto noticeTimer = ::SetTimer(m_hWnd, 0x4649, 100, DialogProbe::Tick);
                        if(noticeTimer) {
                            PluginNoticeIcons icons(m_hWnd, plugin);
                            ThemeManager::MessageBox(m_hWnd, L"Plugin notification icon test", L"Plugin notification",
                                MB_OK | MB_ICONINFORMATION);
                            ::KillTimer(m_hWnd, noticeTimer);
                        }
                        ::RemovePropW(m_hWnd, L"FBE.Test.PluginFileIcon");
                        const bool settingsPassed = !settings || (probe.settingsIcon && probe.settingsOpened == 2);
                        report.AppendFormat("plugin=%ls theme=%d cycle=%d file=%d settings=%d opened=%u notice=%d capture=%d\n",
                            static_cast<LPCWSTR>(plugin->id), static_cast<int>(theme), cycle,
                            probe.fileIcon, settingsPassed, probe.settingsOpened, probe.noticeIcon, probe.captured);
                        passed = probe.fileIcon && settingsPassed && probe.noticeIcon && probe.captured && passed;
                    }
                }
                if(!settleResources(report, true)) {
                    passed = false;
                    break;
                }
                const auto current = guiResources();
                if(cycle < referencePasses) {
                    baseline.first = (std::max)(baseline.first, current.first);
                    if(cycle > 0) baseline.second = (std::max)(baseline.second, current.second);
                    continue;
                }
                const bool gdiExceeded = current.first > baseline.first;
                const bool userExceeded = current.second > baseline.second;
                report.AppendFormat("theme=%d gdi=%lu->%lu user=%lu->%lu confirmation=%d\n",
                    static_cast<int>(theme), baseline.first, current.first, baseline.second, current.second,
                    cycle > referencePasses);
                if(!gdiExceeded && !userExceeded) break;
                if(cycle > referencePasses) passed = false;
            }
        }
        ThemeManager::SetSelectedTheme(originalTheme);
        PluginOptionsProbe::captures.clear();
    }
    report.AppendFormat("result=%s\n", passed ? "PASS" : "FAIL");
    DWORD written = 0;
    output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
    output.Close();
    ::PostQuitMessage(passed ? 0 : 1);
    return 0;
}

if (IsFbeTestScenario(L"ui-defects-runtime")) {
    bool passed = true; CStringA report;
    const auto started = ::GetTickCount64();
    auto stage = [&](const char* name, int iteration) { CStringA line; line.Format("stage=%s:%d elapsed-ms=%llu\n",name,iteration,::GetTickCount64()-started); DWORD written=0; output.Write(line,line.GetLength(),&written); output.Flush(); };
    auto check = [&](const char* name, bool ok) {report.AppendFormat("%s=%d\n",name,ok);passed=ok&&passed;};
    ShowWindow(SW_SHOWNORMAL);
    wchar_t requested[16]={};::GetEnvironmentVariableW(L"FBE_NEXT_TEST_REQUESTED_THEME",requested,_countof(requested));
    check("requested_theme_applied",requested[0]&&ThemeManager::GetSelectedTheme()==_wtoi(requested));
    const auto checkSettings = [&]() {
        for(int reopen=0;reopen<2;++reopen) {
            stage("settings",reopen);
            ::RemovePropW(m_hWnd,L"FBE_UI_DEFECTS_SETTINGS");
            BOOL handled=FALSE;OnViewOptions(0,ID_VIEW_OPTIONS,NULL,handled);
            check("settings_caret",::GetPropW(m_hWnd,L"FBE_UI_DEFECTS_SETTINGS")==reinterpret_cast<HANDLE>(1));
        }
    };
    const auto finish = [&]() {
        report.AppendFormat("result=%s\n",passed?"PASS":"FAIL");
        DWORD written=0;output.Write(report,report.GetLength(),&written);output.Close();
        ::PostQuitMessage(passed?0:1);
        return 0;
    };
    wchar_t uiPart[16]={};
    ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_UI_DEFECTS_PART",uiPart,_countof(uiPart));
    if(wcscmp(uiPart,L"settings")==0) {
        checkSettings();
        return finish();
    }
    const CString initialXml(static_cast<LPCWSTR>(m_doc->CreateDOMForAnalysis()->xml));const bool initialDirty=DocChanged();
    std::vector<wchar_t> captures(32768);::GetEnvironmentVariableW(L"FBE_NEXT_TEST_ARTIFACT_DIR",captures.data(),static_cast<DWORD>(captures.size()));
    PluginOptionsProbe::captures=captures.data();PluginOptionsProbe::dialog=m_hWnd;
    auto showTools=[&](HMENU menu,const std::wstring& name) {
        PluginOptionsProbe::prefix=name;::RemovePropW(m_hWnd,L"FBE.MenuCapture");
        // The stress loop applies several synchronous changes in one dispatch.
        // Return to the message pump before testing a popup on an inactive frame.
        // Use the existing capture budget, including the time spent activating it.
        const auto started = ::GetTickCount64();
        const HWND previousForeground = ::GetForegroundWindow();
        wchar_t previousForegroundClass[64] = {};
        ::GetClassNameW(previousForeground, previousForegroundClass, _countof(previousForegroundClass));
        bool activated = false;
        do {
            MSG pending = {};
            while(::PeekMessageW(&pending, nullptr, 0, 0, PM_REMOVE)) {
                if(pending.message == WM_QUIT) {
                    ::PostQuitMessage(static_cast<int>(pending.wParam));
                    check("menu_owner_active", false);
                    return;
                }
                ::TranslateMessage(&pending);
                ::DispatchMessageW(&pending);
                if(::GetTickCount64() - started >= 1000) break;
            }
            ::SetForegroundWindow(m_hWnd);
            ::SetActiveWindow(m_hWnd);
            activated = ::GetForegroundWindow() == m_hWnd && ::GetActiveWindow() == m_hWnd;
            if(!activated) ::MsgWaitForMultipleObjectsEx(0, nullptr, 15, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        } while(!activated && ::GetTickCount64() - started < 1000);
        report.AppendFormat("menu_owner_before=%ls activation_ms=%llu\n", previousForegroundClass, ::GetTickCount64()-started);
        check("menu_owner_active", activated);
        if(!activated) return;
        struct MenuProbe { ULONGLONG started; unsigned ticks=0, visible=0; static void CALLBACK Tick(HWND,UINT,UINT_PTR,DWORD) {
            auto* self=reinterpret_cast<MenuProbe*>(::GetPropW(PluginOptionsProbe::dialog,L"FBE.MenuCaptureProbe"));
            if(!self) { ::EndMenu(); return; }
            ++self->ticks;
            ::EnumThreadWindows(::GetCurrentThreadId(),[](HWND window,LPARAM data)->BOOL {
                wchar_t kind[32]={};::GetClassNameW(window,kind,_countof(kind));
                if(!wcscmp(kind,L"#32768")&&::IsWindowVisible(window)) {
                    ++reinterpret_cast<MenuProbe*>(data)->visible;
                    if(PluginOptionsProbe::Capture(window,L"tools")) { ::SetPropW(PluginOptionsProbe::dialog,L"FBE.MenuCapture",reinterpret_cast<HANDLE>(1)); return FALSE; }
                }return TRUE;
            },reinterpret_cast<LPARAM>(self));
            if(::GetPropW(PluginOptionsProbe::dialog,L"FBE.MenuCapture") || ::GetTickCount64()-self->started>2000) ::EndMenu();
        }} probe={started};
        ::SetPropW(m_hWnd,L"FBE.MenuCaptureProbe",&probe);
        const UINT_PTR timer=::SetTimer(NULL,0,120,MenuProbe::Tick);check("menu_timer",timer!=0);
        RECT bounds={};m_MenuBar.GetWindowRect(&bounds);
        MSG pendingMouse={}; const bool hasPendingMouse=::PeekMessageW(&pendingMouse,NULL,WM_MOUSEFIRST,WM_MOUSELAST,PM_NOREMOVE)!=FALSE;
        report.AppendFormat("menu_capture_context=%ls foreground=%p active=%p focus=%p capture=%p pending_mouse=%u\n",name.c_str(),::GetForegroundWindow(),::GetActiveWindow(),::GetFocus(),::GetCapture(),hasPendingMouse?pendingMouse.message:0);
        if(timer) ThemeManager::TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,bounds.left,bounds.bottom,m_hWnd);
        report.AppendFormat("menu_capture_wait_ms=%llu ticks=%u visible=%u\n",::GetTickCount64()-probe.started,probe.ticks,probe.visible);
        ::KillTimer(NULL,timer);::RemovePropW(m_hWnd,L"FBE.MenuCaptureProbe");check("menu_display_capture",::GetPropW(m_hWnd,L"FBE.MenuCapture")!=NULL);
    };
    auto toolsMenu = [&]() {
        HMENU menu=::GetSubMenu(m_MenuBar.GetMenu(),5);
        int count=0,options=0,position=-1;
        for(int i=0;i<::GetMenuItemCount(menu);++i)if(::GetMenuItemID(menu,i)==ID_VIEW_OPTIONS)++options;
        check("settings_once",options==1);
        for(int i=0;i<::GetMenuItemCount(menu);++i)if(::GetMenuItemID(menu,i)==ID_TOOLS_REFRESH_SCRIPTS){++count;position=i;}
        check("refresh_once",count==1);
        check("refresh_neighbors",position==2&&::GetMenuItemID(menu,position-1)==ID_VIEW_OPTIONS&&::GetMenuItemID(menu,position+2)==ID_TOOLS_SPELLCHECK);
        for(int i=0;i<::GetMenuItemCount(menu);++i){
            wchar_t text[1024]={};MENUITEMINFO info={};info.cbSize=sizeof(info);info.fMask=MIIM_FTYPE|MIIM_STRING|MIIM_ID;info.dwTypeData=text;info.cch=_countof(text);
            check("menu_info",::GetMenuItemInfo(menu,i,TRUE,&info)!=FALSE);
            if(!(info.fType&MFT_SEPARATOR))check("tools_caption",text[0]!=0&&!(info.fType&MFT_OWNERDRAW));
        }
        wchar_t caption[1024]={};::GetMenuString(menu,ID_TOOLS_REFRESH_SCRIPTS,caption,_countof(caption),MF_BYCOMMAND);
        check("refresh_translation",CString(caption).Find(FbeLoadRuntimeStringByKey(L"fbe.menu.idr_mainframe.tools.refresh_scripts"))==0);
        for(const auto& neighbor:{std::make_pair(ID_TOOLS_WORDS,L"fbe.menu.idr_mainframe.tools.words"),std::make_pair(ID_VIEW_OPTIONS,L"fbe.menu.idr_mainframe.tools.options"),std::make_pair(ID_TOOLS_SPELLCHECK,L"fbe.menu.idr_mainframe.tools.spellcheck")}) {
            wchar_t text[1024]={};::GetMenuStringW(menu,neighbor.first,text,_countof(text),MF_BYCOMMAND);
            check("neighbor_translation",CString(text).Find(FbeLoadRuntimeStringByKey(neighbor.second))==0);
        }
        return menu;
    };
    HMENU tools=toolsMenu();
    auto metadata=[&]() {MENUITEMINFO info={};info.cbSize=sizeof(info);info.fMask=MIIM_BITMAP|MIIM_STATE|MIIM_ID|MIIM_FTYPE|MIIM_DATA|MIIM_SUBMENU;check("refresh_metadata_read",::GetMenuItemInfoW(tools,ID_TOOLS_REFRESH_SCRIPTS,FALSE,&info)!=FALSE);return info;};
    const auto original=metadata();
#include "RuntimeTestMenuBitmapLifetime.inl"
#include "RuntimeTestMainMenu.inl"
    showTools(tools,L"startup");
    {
        auto& tree=m_document_tree.m_tree.m_tree;
        tree.SetScriptMode(true);
        check("scripts_classic_before_theme",::GetWindowTheme(tree)==NULL);
        ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK);ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
        check("scripts_classic_after_theme",::GetWindowTheme(tree)==NULL);
        report.AppendFormat("script_theme_after_refresh=%p\n",::GetWindowTheme(tree));
        const InterfacePalette savedTreePalette=ThemeManager::GetNamedPalette(); ThemeManager::CustomPalette savedTreeCustom;
        const bool hadTreeCustom=ThemeManager::GetCustomPalette(savedTreeCustom);
        for(int index=0;index<160;++index) {
            wchar_t caption[48]={}; swprintf_s(caption,L"Scrollbar probe %03d",index);
            TVINSERTSTRUCTW item={}; item.hParent=TVI_ROOT; item.hInsertAfter=TVI_LAST; item.item.mask=TVIF_TEXT; item.item.pszText=caption;
            ::SendMessageW(tree,TVM_INSERTITEMW,0,reinterpret_cast<LPARAM>(&item));
        }
        ThemeManager::SetSelectedTheme(INTERFACE_THEME_LIGHT); ThemeManager::SetNamedPalette(INTERFACE_PALETTE_SEPIA);
        ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
        ::RedrawWindow(tree,NULL,NULL,RDW_INVALIDATE|RDW_FRAME|RDW_UPDATENOW);
        SCROLLBARINFO scrollbar={}; scrollbar.cbSize=sizeof(scrollbar); RECT windowRect={};
        bool lightTrack=false;
        if(::GetScrollBarInfo(tree,OBJID_VSCROLL,&scrollbar) && !(scrollbar.rgstate[0]&STATE_SYSTEM_INVISIBLE) && ::GetWindowRect(tree,&windowRect)) {
            HDC dc=::GetWindowDC(tree);
            if(dc) {
                const int x=(scrollbar.rcScrollBar.left+scrollbar.rcScrollBar.right)/2-windowRect.left;
                const int y=scrollbar.rcScrollBar.bottom-scrollbar.dxyLineButton-3-windowRect.top;
                const COLORREF actual=::GetPixel(dc,x,y); lightTrack=actual==ThemeManager::ControlColor();
                report.AppendFormat("scripts_light_scroll_track_actual=%lu expected=%lu\n",static_cast<unsigned long>(actual),static_cast<unsigned long>(ThemeManager::ControlColor()));
                ::ReleaseDC(tree,dc);
            }
        }
        check("scripts_light_scrollbar_palette",lightTrack);
        if(hadTreeCustom) ThemeManager::SetCustomPalette(savedTreeCustom); else ThemeManager::SetNamedPalette(savedTreePalette);
        tree.SetScriptMode(false);
        m_document_tree.GetDocumentStructure(m_doc->m_body.Document());
        // GetWindowTheme only observes an existing handle opened by the control.
        // Resolve the theme for the current TreeView class after restoring the mode.
        const HTHEME structureTheme = ::OpenThemeData(tree, L"TreeView");
        check("structure_themed_after_mode_switch",!::IsAppThemed()||structureTheme!=NULL);
        if(structureTheme) ::CloseThemeData(structureTheme);
    }
    const InterfaceTheme sequence[]={INTERFACE_THEME_LIGHT,INTERFACE_THEME_DARK,INTERFACE_THEME_LIGHT,INTERFACE_THEME_DARK,INTERFACE_THEME_LIGHT,INTERFACE_THEME_DARK,INTERFACE_THEME_AUTOMATIC,INTERFACE_THEME_LIGHT,INTERFACE_THEME_DARK,INTERFACE_THEME_AUTOMATIC};
    const DWORD savedLanguage=_Settings.GetInterfaceLanguageID();
    for(int iteration=0;iteration<40;++iteration) {
        stage("refresh-before",iteration);
        if(iteration%2==0)SendMessage(WM_COMMAND,ID_TOOLS_REFRESH_SCRIPTS);
        stage("theme",iteration);
        ThemeManager::SetSelectedTheme(sequence[iteration%_countof(sequence)]);ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
        stage("locale",iteration);
        _Settings.SetInterfaceLanguage(iteration%3==1?1033:1049);
        FbePublishRuntimeLocaleName(_Settings.GetInterfaceLocaleName());
        stage("locale-reset",iteration);
        FbeResetRuntimeLocalization();
        stage("locale-refresh-ui",iteration);
        RefreshLocalizedMainFrameUi();
        stage("locale-rebuild-hotkeys",iteration);
        RebuildRuntimeHotkeys();
        stage("refresh-after",iteration);
        if(iteration%2)SendMessage(WM_COMMAND,ID_TOOLS_REFRESH_SCRIPTS);
        stage("menu",iteration);
        toolsMenu();const auto now=metadata();
        check("menu_metadata_preserved",now.wID==original.wID&&now.fType==original.fType&&now.dwItemData==original.dwItemData&&now.hSubMenu==original.hSubMenu&&now.hbmpItem==original.hbmpItem);
        check("refresh_enabled",!(now.fState&(MFS_DISABLED|MFS_GRAYED)));
        if(iteration<10)showTools(tools,L"cycle-"+std::to_wstring(iteration));
    }
    stage("restore",0);
    _Settings.SetInterfaceLanguage(savedLanguage);FbePublishRuntimeLocaleName(_Settings.GetInterfaceLocaleName());FbeResetRuntimeLocalization();RefreshLocalizedMainFrameUi();
    ThemeManager::SetSelectedTheme(static_cast<InterfaceTheme>(_wtoi(requested)));ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
    check("theme_document_preserved",initialXml==CString(static_cast<LPCWSTR>(m_doc->CreateDOMForAnalysis()->xml))&&initialDirty==DocChanged());
    // Localization must preserve the command's state and bitmap metadata.
    ::EnableMenuItem(tools,ID_TOOLS_REFRESH_SCRIPTS,MF_BYCOMMAND|MF_GRAYED);
    RefreshLocalizedMainFrameUi();
    check("localization_preserves_state",(::GetMenuState(tools,ID_TOOLS_REFRESH_SCRIPTS,MF_BYCOMMAND)&MF_GRAYED)!=0);
    ::EnableMenuItem(tools,ID_TOOLS_REFRESH_SCRIPTS,MF_BYCOMMAND|MF_ENABLED);
    RebuildRuntimeHotkeys();toolsMenu();
    for(int cycle=0;cycle<2;++cycle) {
        m_MenuBar.SendMessage(WM_INITMENUPOPUP,reinterpret_cast<WPARAM>(tools),0);
        toolsMenu();
        SendMessage(WM_COMMAND,ID_TOOLS_REFRESH_SCRIPTS);toolsMenu();
    }
    const DWORD language=_Settings.GetInterfaceLanguageID();
    _Settings.SetInterfaceLanguage(language==1049?1033:1049);
    FbePublishRuntimeLocaleName(_Settings.GetInterfaceLocaleName());
    FbeResetRuntimeLocalization();RefreshLocalizedMainFrameUi();RebuildRuntimeHotkeys();toolsMenu();
    _Settings.SetInterfaceLanguage(language);FbePublishRuntimeLocaleName(_Settings.GetInterfaceLocaleName());FbeResetRuntimeLocalization();RefreshLocalizedMainFrameUi();
    if(wcscmp(uiPart,L"menu")!=0) checkSettings();
    m_doc->MarkSavePoint();m_source.SendMessage(SCI_SETSAVEPOINT);
    stage("close",0);
    SendMessage(WM_COMMAND,ID_FILE_CLOSE);OnIdle();
    check("closed_session",!m_document_session.HasDocument());
    for(UINT command:{ID_VIEW_DESC,ID_VIEW_BODY,ID_VIEW_SOURCE}) {
        const LRESULT state=m_CmdToolbar.SendMessage(TB_GETSTATE,command,0);
        check("closed_mode_state",state!=-1&&(state&(TBSTATE_ENABLED|TBSTATE_CHECKED|TBSTATE_PRESSED))==0);
        CClientDC display(m_CmdToolbar);CDC paint;paint.CreateCompatibleDC(display);
        CBitmap bitmap;bitmap.CreateCompatibleBitmap(display,32,32);HBITMAP old=paint.SelectBitmap(bitmap);paint.FillSolidRect(0,0,32,32,RGB(255,255,255));
        NMTBCUSTOMDRAW draw={};draw.nmcd.hdr.hwndFrom=m_CmdToolbar;draw.nmcd.dwDrawStage=CDDS_ITEMPREPAINT;
        draw.nmcd.hdc=paint;draw.nmcd.rc={0,0,32,32};draw.nmcd.dwItemSpec=command;draw.nmcd.uItemState=CDIS_DISABLED;
        BOOL handled=FALSE;check("disabled_mode_renderer",OnCommandToolbarCustomDraw(0,&draw.nmcd.hdr,handled)==CDRF_SKIPDEFAULT);
        bool gray=true;for(int y=0;y<32;++y)for(int x=0;x<32;++x){const COLORREF pixel=paint.GetPixel(x,y);gray=gray&&GetRValue(pixel)==GetGValue(pixel)&&GetGValue(pixel)==GetBValue(pixel);}
        check("disabled_mode_grayscale",gray);paint.SelectBitmap(old);
        SendMessage(WM_COMMAND,command);
        check("closed_mode_inert",!m_document_session.HasDocument()&&m_view.GetActiveWnd()==NULL);
    }
    toolsMenu();check("refresh_without_book",!(::GetMenuState(tools,ID_TOOLS_REFRESH_SCRIPTS,MF_BYCOMMAND)&MF_GRAYED));
    PluginOptionsProbe::dialog=m_hWnd;showTools(tools,L"closed");
    route(5,L"closed-commandbar");::RemovePropW(m_hWnd,L"FBE.MenuRoute");::RemoveWindowSubclass(m_hWnd,MenuRouteProbe::Commands,0x4d525450);
    ::RemoveWindowSubclass(m_MenuBar,MenuRouteProbe::MenuLoop,0x4d524c50);::RemoveWindowSubclass(m_MenuBar.GetParent(),MenuRouteProbe::MenuLoop,0x4d524c50);
    return finish();
}
