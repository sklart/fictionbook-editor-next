    struct DescriptionViewport
    {
        RECT work, scrollbar;
        int contentHeight;
        std::vector<PreviewPart> parts;
    };

    DescriptionViewport LayoutDescription(RECT work, UINT dpi) const
    {
        RECT scrollbar = work;
        scrollbar.left = scrollbar.right;
        const auto measure = [&](RECT bounds) {
            return ThemeDesignerSampleParts::DescriptionForm(bounds, dpi, UsesClassicDescription(), work.right - work.left);
        };
        const auto height = [&](const std::vector<PreviewPart>& parts) {
            LONG bottom = work.top;
            for(size_t i = 1; i < parts.size(); ++i)
                if(!::IsRectEmpty(&parts[i].rect)) bottom = max(bottom, parts[i].rect.bottom);
            return static_cast<int>(bottom - work.top) + UiMetrics::ScaleForDpi(4, dpi);
        };
        auto parts = measure(work);
        const int content = height(parts);
        if(m_bodyScrollBar && content > work.bottom - work.top && work.bottom > work.top && work.right > work.left + 1) {
            const LONG width = min(work.right - work.left - 1, static_cast<LONG>(UiMetrics::ScaleForDpi(17, dpi)));
            RECT narrower = work;
            narrower.right -= width;
            auto narrowerParts = measure(narrower);
            const int narrowerHeight = height(narrowerParts);
            scrollbar.left = narrower.right;
            return {narrower, scrollbar, narrowerHeight, std::move(narrowerParts)};
        }
        return {work, scrollbar, content, std::move(parts)};
    }

    bool VerifyPreviewFrameClipping() const
    {
        HDC dc = ::CreateCompatibleDC(NULL); if(!dc) return false;
        HFONT font = reinterpret_cast<HFONT>(::SendMessageW(m_resetChanges, WM_GETFONT, 0, 0));
        HGDIOBJ oldFont = font ? ::SelectObject(dc, font) : NULL;
        const RECT client = {0, 0, 800, 400}; bool valid = true;
        for(int mode : {MainWindow, ControlStates, StatusMessages, BasicColours, Dialogs, Description, Search}) {
            const auto parts = PreviewParts(client.right, client.bottom, mode);
            for(int index = 0; index < static_cast<int>(parts.size()); ++index) {
                const int saved = ::SaveDC(dc); if(!saved) { valid = false; break; }
                PalettePreviewClip::Apply(dc, client, parts, index);
                for(int next = index + 1; next < static_cast<int>(parts.size()); ++next)
                    if(::RectVisible(dc, &parts[next].rect)) valid = false;
                if(*parts[index].text) {
                    const RECT text = PalettePreviewClip::TextBounds(dc, parts[index]);
                    if(::RectVisible(dc, &text)) valid = false;
                }
                if(::PtVisible(dc, -1, 0) || ::PtVisible(dc, client.right, client.bottom - 1)) valid = false;
                ::RestoreDC(dc, saved);
            }
        }
        if(oldFont) ::SelectObject(dc, oldFont); ::DeleteDC(dc); return valid;
    }

    std::vector<PreviewPart> PreviewParts(int width, int height, int mode = 0,
        const DescriptionViewport* description = nullptr) const
    {
        const ThemeDesignerSampleParts::Canvas rect{width, height};
        using ThemeDesignerSampleParts::ForElement;
        if(UsesPreviewFrame(mode)) {
            const auto frame = PreviewFrameAt(width, height, mode);
            auto parts = FrameParts(width, height, mode);
            const ThemeDesignerSampleParts::Canvas workspace{
                max(0L, frame.work.right - frame.work.left), max(0L, frame.work.bottom - frame.work.top),
                frame.work.left, frame.work.top};
            if(mode == Description) {
                const auto own = description ? DescriptionViewport{} : LayoutDescription(frame.work,
                    m_testLayoutDpi ? m_testLayoutDpi : UiMetrics::DpiForWindow(m_preview));
                const auto& layout = description ? *description : own;
                const int offset = layout.scrollbar.left < layout.scrollbar.right ?
                    min(m_descriptionScroll, max(0, layout.contentHeight - static_cast<int>(layout.work.bottom - layout.work.top))) : 0;
                for(size_t index = 0; index < layout.parts.size(); ++index) {
                    auto part = layout.parts[index];
                    if(index != 0) ::OffsetRect(&part.rect, 0, -offset);
                    RECT clipped = {};
                    if(::IntersectRect(&clipped, &part.rect, &layout.work)) {
                        part.rect = clipped;
                        parts.push_back(part);
                    }
                }
            } else if(mode == Search || mode == Dialogs) {
                auto content = ThemeDesignerSampleParts::Search(workspace);
                if(mode == Dialogs) {
                    const LONG left = frame.work.left + 12, right = frame.work.right - 12, top = frame.work.top + 16;
                    const LONG line = frame.menu.bottom - frame.menu.top;
                    content = {
                        {{left, top, right, top + line}, THEME_COLOR_CONTROL, L"Validation", THEME_COLOR_CONTROL, L"fbe.menu.idr_mainframe.file.validate"},
                        {{left, top + line, right, top + 2 * line}, THEME_COLOR_WARNING, L"Missing book title",
                            THEME_COLOR_WARNING, L"fbe.fb2_operations.engine_missing_title"},
                        {{left, top + 2 * line, right, top + 3 * line}, THEME_COLOR_ERROR, L"Invalid language code",
                            THEME_COLOR_ERROR, L"fbe.quality.rule.metadata-invalid-lang"},
                        {{left, top + 3 * line, right, top + 4 * line}, THEME_COLOR_SUCCESS, L"Document is valid",
                            THEME_COLOR_SUCCESS, L"fbe.status.no_errors"}
                    };
                }
                for(auto& part : content) {
                    RECT clipped = {};
                    if(::IntersectRect(&clipped, &part.rect, &frame.work)) {
                        part.rect = clipped;
                        parts.push_back(part);
                    }
                }
            }
            return parts;
        }
        if(mode == Search) return ThemeDesignerSampleParts::Search(rect);
        if(mode == Dialogs) return {
            {rect(0,0,1000,600), THEME_COLOR_WINDOW, L"", THEME_COLOR_WINDOW},
            {rect(22,18,978,582), THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER},
            {rect(26,22,974,578), THEME_COLOR_WINDOW, L"", THEME_COLOR_WINDOW},
            {rect(26,22,974,88), THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL},
            {rect(44,30,960,78), THEME_COLOR_TEXT, L"Find", THEME_COLOR_CONTROL, L"fbe.dialog.idd_find.caption"},
            {rect(50,108,950,156), THEME_COLOR_TEXT, L"Find what", THEME_COLOR_WINDOW, L"fbe.dialog.idd_find.find_what"},
            ForElement(1, {rect(50,165,950,228), THEME_COLOR_FOCUS, L"", THEME_COLOR_FOCUS}),
            ForElement(1, {rect(54,169,946,224), THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL}),
            ForElement(1, {rect(61,173,937,220), THEME_COLOR_TEXT, L"FB2", THEME_COLOR_CONTROL}),
            {rect(50,248,492,298), THEME_COLOR_TEXT, L"Match case", THEME_COLOR_WINDOW, L"fbe.dialog.idd_find.match_case"},
            {rect(514,248,950,298), THEME_COLOR_DISABLED_TEXT, L"Whole word", THEME_COLOR_WINDOW, L"fbe.dialog.idd_find.whole_word"},
            {rect(50,315,492,363), THEME_COLOR_TEXT, L"Up", THEME_COLOR_WINDOW, L"fbe.dialog.idd_find.up"},
            {rect(514,315,950,363), THEME_COLOR_TEXT, L"Down", THEME_COLOR_WINDOW, L"fbe.dialog.idd_find.down"},
            {rect(50,382,335,446), THEME_COLOR_ACCENT, L"Information", THEME_COLOR_ACCENT, L"fbe.quality.severity.info"},
            {rect(357,382,642,446), THEME_COLOR_WARNING, L"Warning", THEME_COLOR_WARNING, L"fbe.quality.severity.warning"},
            {rect(664,382,950,446), THEME_COLOR_ERROR, L"Error", THEME_COLOR_ERROR, L"fbe.quality.severity.error"},
            {rect(54,460,946,464), THEME_COLOR_SEPARATOR, L"", THEME_COLOR_SEPARATOR},
            ForElement(2, {rect(450,485,682,552), THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER}),
            ForElement(2, {rect(454,489,678,548), THEME_COLOR_HOVER, L"", THEME_COLOR_HOVER}),
            ForElement(2, {rect(467,495,671,542), THEME_COLOR_TEXT, L"Find next", THEME_COLOR_HOVER, L"fbe.dialog.idd_find.find_next"}),
            ForElement(3, {rect(718,485,950,552), THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER}),
            ForElement(3, {rect(722,489,946,548), THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL}),
            ForElement(3, {rect(735,495,934,542), THEME_COLOR_TEXT, L"Cancel", THEME_COLOR_CONTROL, L"fbe.dialog.idd_find.cancel"})
        };
        if(mode == BasicColours) {
            std::vector<PreviewPart> parts = {{rect(0,0,1000,600), THEME_COLOR_WINDOW, L"", THEME_COLOR_WINDOW}};
            const int roles[] = {THEME_COLOR_WINDOW, THEME_COLOR_CONTROL, THEME_COLOR_TEXT, THEME_COLOR_ACCENT,
                THEME_COLOR_SELECTION_BACKGROUND, THEME_COLOR_BORDER};
            for(int row = 0; row < static_cast<int>(_countof(roles)); ++row) {
                const int top = 15 + row * 98, bottom = top + 82;
                parts.push_back({rect(20,top,180,bottom), roles[row], L"", roles[row]});
                parts.push_back({rect(210,top,970,bottom), roles[row], L"@role", THEME_COLOR_WINDOW});
            }
            return parts;
        }
        if(mode == 1) return {
            {rect(0,0,1000,600), THEME_COLOR_WINDOW, L"", THEME_COLOR_WINDOW},
            {rect(30,30,970,105), THEME_COLOR_CONTROL, L"Normal", THEME_COLOR_CONTROL},
            {rect(30,125,970,200), THEME_COLOR_HOVER, L"Hover", THEME_COLOR_HOVER},
            {rect(30,220,970,295), THEME_COLOR_PRESSED, L"Pressed", THEME_COLOR_PRESSED},
            {rect(30,315,970,390), THEME_COLOR_FOCUS, L"Focus", THEME_COLOR_FOCUS},
            {rect(30,410,970,485), THEME_COLOR_DISABLED_TEXT, L"Disabled", THEME_COLOR_CONTROL},
            {rect(30,505,970,580), THEME_COLOR_SELECTION_BACKGROUND, L"Selected", THEME_COLOR_SELECTION_BACKGROUND},
            {rect(70,515,930,570), THEME_COLOR_SELECTION_TEXT, L"Selected", THEME_COLOR_SELECTION_BACKGROUND}
        };
        if(mode == 2) return {
            {rect(0,0,1000,600), THEME_COLOR_WINDOW, L"", THEME_COLOR_WINDOW},
            {rect(30,35,970,130), THEME_COLOR_ACCENT, L"Accent", THEME_COLOR_ACCENT},
            {rect(30,150,970,245), THEME_COLOR_ERROR, L"Error", THEME_COLOR_ERROR},
            {rect(30,265,970,360), THEME_COLOR_WARNING, L"Warning", THEME_COLOR_WARNING},
            {rect(30,380,970,475), THEME_COLOR_SUCCESS, L"Success", THEME_COLOR_SUCCESS},
            {rect(30,495,970,575), THEME_COLOR_SECONDARY_TEXT, L"Secondary text", THEME_COLOR_WINDOW}
        };
        return {
            {rect(0,0,1000,600), THEME_COLOR_WINDOW, L"", THEME_COLOR_WINDOW},
            {rect(0,0,1000,65), THEME_COLOR_CONTROL, L"FBE Next", THEME_COLOR_CONTROL},
            {rect(0,68,1000,115), THEME_COLOR_TEXT, L"File   Edit   View   Insert   Scripts", THEME_COLOR_WINDOW},
            {rect(0,118,1000,180), THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL},
            {rect(0,181,1000,186), THEME_COLOR_SEPARATOR, L"", THEME_COLOR_SEPARATOR},
            {rect(0,188,1000,238), THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL},
            {rect(0,239,1000,244), THEME_COLOR_SEPARATOR, L"", THEME_COLOR_SEPARATOR},
            {rect(0,246,300,545), THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER},
            {rect(5,251,294,540), THEME_COLOR_WINDOW, L"", THEME_COLOR_WINDOW},
            {rect(5,251,294,284), THEME_COLOR_CONTROL, L"Scripts", THEME_COLOR_CONTROL},
            {rect(5,284,294,287), THEME_COLOR_SEPARATOR, L"", THEME_COLOR_SEPARATOR},
            ForElement(1, {rect(12,287,288,330), THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER}),
            ForElement(1, {rect(16,291,284,326), THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL}),
            ForElement(1, {rect(24,294,277,323), THEME_COLOR_SECONDARY_TEXT, L"@find-script", THEME_COLOR_CONTROL}),
            {rect(75,336,284,373), THEME_COLOR_SELECTION_BACKGROUND, L"", THEME_COLOR_SELECTION_BACKGROUND},
            {rect(80,339,275,370), THEME_COLOR_SELECTION_TEXT, L"@script0", THEME_COLOR_SELECTION_BACKGROUND},
            {rect(75,375,284,412), THEME_COLOR_HOVER, L"", THEME_COLOR_HOVER},
            {rect(80,378,275,409), THEME_COLOR_TEXT, L"@script1", THEME_COLOR_HOVER},
            {rect(80,417,275,448), THEME_COLOR_TEXT, L"@script2", THEME_COLOR_WINDOW},
            {rect(80,456,275,487), THEME_COLOR_TEXT, L"@script3", THEME_COLOR_WINDOW},
            {rect(320,252,975,294), THEME_COLOR_CONTROL, L"  ID:             \x25BE", THEME_COLOR_CONTROL},
            {rect(320,300,975,340), THEME_COLOR_TEXT, L"Document", THEME_COLOR_WINDOW},
            ForElement(2, {rect(320,346,610,388), THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER}),
            ForElement(2, {rect(324,350,606,384), THEME_COLOR_PRESSED, L"", THEME_COLOR_PRESSED}),
            ForElement(2, {rect(330,350,420,384), THEME_COLOR_TEXT, L"  OK", THEME_COLOR_PRESSED}),
            {rect(630,346,960,388), THEME_COLOR_FOCUS, L"  Focus", THEME_COLOR_FOCUS},
            {rect(320,400,470,440), THEME_COLOR_ACCENT, L"  Accent", THEME_COLOR_ACCENT},
            {rect(485,400,635,440), THEME_COLOR_ERROR, L"  Error", THEME_COLOR_ERROR},
            {rect(650,400,800,440), THEME_COLOR_WARNING, L"  Warning", THEME_COLOR_WARNING},
            {rect(815,400,970,440), THEME_COLOR_SUCCESS, L"  OK", THEME_COLOR_SUCCESS},
            {rect(320,455,610,490), THEME_COLOR_DISABLED_TEXT, L"Disabled", THEME_COLOR_WINDOW},
            {rect(630,450,975,543), THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER},
            {rect(634,454,971,539), THEME_COLOR_WINDOW, L"", THEME_COLOR_WINDOW},
            {rect(634,454,971,482), THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL},
            {rect(641,454,964,482), THEME_COLOR_TEXT, L"Document tree", THEME_COLOR_CONTROL, L"fbe.document_tree.caption"},
            {rect(642,484,965,510), THEME_COLOR_TEXT, L"\x25BE  FictionBook", THEME_COLOR_WINDOW},
            {rect(650,511,966,537), THEME_COLOR_SELECTION_BACKGROUND, L"", THEME_COLOR_SELECTION_BACKGROUND},
            {rect(660,513,960,535), THEME_COLOR_SELECTION_TEXT, L"\x25B8  section", THEME_COLOR_SELECTION_BACKGROUND},
            {rect(0,548,1000,600), THEME_COLOR_CONTROL, L"  FB2                                           UTF-8", THEME_COLOR_CONTROL}
        };
    }

    static RECT PreviewCaptionButton(int width, int height, int index)
    {
        const int titleHeight = MulDiv(height, 65, 600);
        const int buttonWidth = max(10, titleHeight);
        const int right = width - (2 - index) * buttonWidth;
        return { right - buttonWidth, 0, right, titleHeight };
    }

    void LoadPreviewScriptIcons(UINT dpi)
    {
        m_previewScriptIcons.Destroy();
        m_previewScriptNames.clear();
        wchar_t path[MAX_PATH] = {};
        if(!::GetModuleFileNameW(NULL, path, _countof(path))) return;
        CString directory(path); const int slash = directory.ReverseFind(L'\\');
        if(slash < 0) return;
        directory = directory.Left(slash + 1) + L"Scripts\\";
        const wchar_t* names[] = { L"01_Регистр", L"02_Примечания", L"03_Комментарии", L"06_Чистка" };
        const int size = UiMetrics::ScaleForDpi(_Settings.GetScriptIconSize(), _Settings.InterfaceIconDpi(dpi));
        if(!m_previewScriptIcons.Create(size, size, ILC_COLOR32, _countof(names), 1)) return;
        FbeScripts::VisualResources resources;
        for(const wchar_t* name : names) {
            const auto visual = resources.Load(directory, name, false, size);
            if(ToolbarFactory::AddScriptToolbarImage(m_previewScriptIcons, directory + name + L".js",
                visual.icon, visual.bitmap, size) >= 0) m_previewScriptNames.push_back(CString(name).Mid(3));
        }
    }

    void RefreshPreviewCommandImages(bool dark, COLORREF foreground)
    {
        const UINT dpi = _Settings.InterfaceIconDpi(UiMetrics::DpiForWindow(m_preview));
        const int base = _Settings.GetMainToolbarIconSize();
        const int pixels = UiMetrics::ScaleForDpi(base, dpi);
        const ToolbarFactory::GlyphPalette glyphs = {dark && !ThemeManager::IsHighContrast(), foreground};
        if(m_previewIcons && m_previewIconPixels == pixels && m_previewIconPalette.dark == glyphs.dark &&
            (!glyphs.dark || m_previewIconPalette.foreground == glyphs.foreground)) return;
        CImageList images;
        if(!ToolbarFactory::CreateCommandToolbarImages(images, IDR_MAINFRAME, dpi, base, glyphs)) return;
        m_previewIcons.Destroy();
        m_previewIcons.Attach(images.Detach());
        m_previewIconPalette = glyphs;
        m_previewIconPixels = pixels;
    }

    const ComplexThemes::Theme* CurrentComplexTheme() const
    {
        return m_complexIndex >= 0 && m_complexIndex < static_cast<int>(m_page.m_complexThemes.size()) ?
            &m_page.m_complexThemes[m_complexIndex] : nullptr;
    }

    const ComplexThemes::Variant* CurrentComplexVariant() const
    {
        const auto* theme = CurrentComplexTheme();
        if(!theme) return nullptr;
        bool windowsDark = false;
        if(m_complexAppearance == ComplexThemes::Appearance::System) {
            COLORREF colors[THEME_COLOR_COUNT] = {};
            windowsDark = ThemeManager::PreviewColors(INTERFACE_THEME_AUTOMATIC, INTERFACE_PALETTE_CLASSIC, nullptr, colors);
        }
        return ComplexThemes::SelectVariant(*theme, m_complexAppearance, windowsDark);
    }

    ComplexThemes::Variant* EditableComplexVariant() const
    {
        if(!CurrentComplexTheme() || m_complexAppearance == ComplexThemes::Appearance::System) return nullptr;
        auto& theme = m_page.m_complexThemes[m_complexIndex];
        auto& variant = m_complexAppearance == ComplexThemes::Appearance::Dark ? theme.dark : theme.light;
        return variant ? &*variant : nullptr;
    }

    void PaintPreview(HDC target)
    {
        RECT client = {}; ::GetClientRect(m_preview, &client);
        if(client.right <= 0 || client.bottom <= 0) return;
        HDC dc = ::CreateCompatibleDC(target);
        HBITMAP bitmap = dc ? ::CreateCompatibleBitmap(target, client.right, client.bottom) : NULL;
        if(!dc || !bitmap) { if(bitmap) ::DeleteObject(bitmap); if(dc) ::DeleteDC(dc); return; }
        HGDIOBJ oldBitmap = ::SelectObject(dc, bitmap);
        HFONT font = reinterpret_cast<HFONT>(::SendMessageW(m_resetChanges, WM_GETFONT, 0, 0));
        if(!font) font = reinterpret_cast<HFONT>(::SendMessageW(m_hWnd, WM_GETFONT, 0, 0));
        HGDIOBJ oldFont = font ? ::SelectObject(dc, font) : NULL;
        COLORREF colors[THEME_COLOR_COUNT] = {};
        const bool dark = PreviewColors(colors);
        ::SetBkMode(dc, TRANSPARENT);
        const int previewMode = PreviewMode();
        const bool sharedFrame = UsesPreviewFrame(previewMode);
        if(sharedFrame || previewMode == MainWindow) RefreshPreviewCommandImages(dark, colors[THEME_COLOR_TEXT]);
        const auto frame = PreviewFrameAt(client.right, client.bottom, previewMode);
        DescriptionViewport description = {};
        if(previewMode == Description) {
            const UINT dpi = m_testLayoutDpi ? m_testLayoutDpi : UiMetrics::DpiForWindow(m_preview);
            description = LayoutDescription(frame.work, dpi);
            const int page = static_cast<int>(description.work.bottom - description.work.top);
            UpdatePreviewScrollBar(description.scrollbar, description.contentHeight, page,
                UiMetrics::ScaleForDpi(23, dpi), true);
        }
        auto parts = PreviewParts(client.right, client.bottom, previewMode, previewMode == Description ? &description : nullptr);
        for(const auto& part : parts) {
            const bool match = part.surface != PalettePreviewClip::Surface::Palette;
            const auto ink = match ? FindResultColors::ResolveHighlight(ThemeManager::IsHighContrast(), dark,
                part.surface == PalettePreviewClip::Surface::SelectedSearchMatch) : FindResultColors::Highlight{};
            HBRUSH brush = ::CreateSolidBrush(match ? ink.background : colors[part.background]);
            if(brush) { ::FillRect(dc, &part.rect, brush); ::DeleteObject(brush); }
            if(*part.text) {
                ::SetTextColor(dc, colors[part.role == THEME_COLOR_SELECTION_TEXT || part.role == THEME_COLOR_TEXT ||
                    part.role == THEME_COLOR_SECONDARY_TEXT || part.role == THEME_COLOR_DISABLED_TEXT ? part.role : THEME_COLOR_TEXT]);
                if(match) ::SetTextColor(dc, ink.foreground);
                if(part.role == THEME_COLOR_FOCUS || part.role == THEME_COLOR_ACCENT ||
                    part.role == THEME_COLOR_ERROR || part.role == THEME_COLOR_WARNING || part.role == THEME_COLOR_SUCCESS)
                    ::SetTextColor(dc, ReadableInk(colors[part.background]));
                RECT text = part.rect; text.left += 4;
                if(part.treeIcon >= 0) {
                    const UINT dpi = UiMetrics::DpiForWindow(m_preview);
                    const int indent = UiMetrics::ScaleForDpi(18, dpi);
                    const int size = min(static_cast<int>(text.bottom - text.top),
                        UiMetrics::ScaleForDpi(16, _Settings.InterfaceIconDpi(dpi)));
                    text.left += part.treeDepth * indent;
                    if(part.treeExpander) {
                        RECT arrow = {text.left, text.top, text.left + indent, text.bottom};
                        ::DrawTextW(dc, part.treeExpander, -1, &arrow, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                    }
                    text.left += indent;
                    if(m_previewTreeIcons && size > 0) {
                        CIcon icon(m_previewTreeIcons.GetIcon(part.treeIcon, ILD_TRANSPARENT));
                        if(!icon.IsNull()) ::DrawIconEx(dc, text.left, (text.top + text.bottom - size) / 2,
                            icon, size, size, 0, NULL, DI_NORMAL);
                    }
                    text.left += size + UiMetrics::ScaleForDpi(3, dpi);
                }
                CString localized;
                LPCWSTR caption = part.text;
                if(wcscmp(part.text, L"@role") == 0) {
                    m_page.m_paletteRole.GetLBText(part.role, localized); caption = localized;
                    const COLORREF background = colors[THEME_COLOR_WINDOW];
                    ::SetTextColor(dc, ReadableInk(background));
                }
                if(part.captionKey) {
                    localized = FbeLoadRuntimeStringByKey(part.captionKey, part.text);
                    localized.Remove(L'&');
                    caption = localized;
                }
                const bool scriptName = wcsncmp(part.text, L"@script", 7) == 0 && part.text[7] >= L'0' && part.text[7] <= L'3';
                const int scriptIndex = scriptName ? part.text[7] - L'0' : -1;
                if(scriptIndex >= 0 && scriptIndex < static_cast<int>(m_previewScriptNames.size())) {
                    localized = m_previewScriptNames[scriptIndex]; caption = localized;
                } else if(wcscmp(part.text, L"@find-script") == 0) {
                    localized = FbeLoadRuntimeStringByKey(L"fbe.document_tree.scripts.search", L"Find script..."); caption = localized;
                }
                const wchar_t* samples[] = {L"File   Edit   View   Insert   Scripts", L"Scripts", L"  \x25B8  Category", L"Category", L"  \x25B8  Script", L"Document", L"Normal"};
                int sampleIndex = -1;
                for(int i = 0; i < static_cast<int>(_countof(samples)); ++i) if(wcscmp(part.text, samples[i]) == 0) { sampleIndex = i; break; }
                if(sampleIndex >= 0) {
                    CString labels = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.preview_labels", L"File   Edit   View   Insert   Scripts|Scripts|  \x25B8  Category|Category|  \x25B8  Script|Document|Normal");
                    int offset = 0;
                    for(int i = 0; i <= sampleIndex; ++i) localized = labels.Tokenize(L"|", offset);
                    if(!localized.IsEmpty()) caption = localized;
                }
                if(sharedFrame && sampleIndex == 0) {
                    constexpr LPCWSTR menus[][2] = {
                        {L"fbe.menu.idr_mainframe.popup.file", L"File"}, {L"fbe.menu.idr_mainframe.popup.edit", L"Edit"},
                        {L"fbe.menu.idr_mainframe.popup.view", L"View"}, {L"fbe.menu.idr_mainframe.popup.insert", L"Insert"},
                        {L"fbe.menu.idr_mainframe.popup.style", L"Style"}, {L"fbe.menu.idr_mainframe.popup.tools", L"Tools"},
                        {L"fbe.menu.idr_mainframe.popup.scripts", L"Scripts"}, {L"fbe.menu.idr_mainframe.popup.profile", L"Profile"}, {L"fbe.menu.idr_mainframe.popup.help", L"Help"}
                    };
                    localized.Empty();
                    for(const auto& item : menus) {
                        CString label = FbeLoadRuntimeStringByKey(item[0], item[1]);
                        label.Remove(L'&');
                        if(!localized.IsEmpty()) localized += L"   ";
                        localized += label;
                    }
                    caption = localized;
                }
                if(previewMode <= BasicColours && !part.captionKey &&
                    (part.role >= THEME_COLOR_SECONDARY_TEXT && part.role <= THEME_COLOR_SUCCESS) &&
                    sampleIndex < 0 && !scriptName && wcscmp(part.text, L"@role") != 0 && wcscmp(part.text, L"@find-script") != 0 && wcscmp(part.text, L"  \x25B8") != 0) {
                    m_page.m_paletteRole.GetLBText(part.role, localized);
                    if(!localized.IsEmpty()) caption = localized;
                }
                if(previewMode == 1 || previewMode == 2) {
                    RECT sample = text; sample.right = (text.left + text.right) / 2;
                    ::DrawTextW(dc, L"Aa", -1, &sample, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                    text.left = sample.right;
                    const COLORREF plate = ThemeManager::WindowColor();
                    HBRUSH plateBrush = ::CreateSolidBrush(plate);
                    if(plateBrush) { ::FillRect(dc, &text, plateBrush); ::DeleteObject(plateBrush); }
                    ::SetTextColor(dc, ReadableInk(plate));
                    text.left += 4;
                }
                if(previewMode == Dialogs && part.captionKey) {
                    LPCWSTR prefix = nullptr;
                    if(wcscmp(part.text, L"Match case") == 0) prefix = L"\x2611  ";
                    else if(wcscmp(part.text, L"Whole word") == 0) prefix = L"\x2610  ";
                    else if(wcscmp(part.text, L"Up") == 0) prefix = L"\x25CB  ";
                    else if(wcscmp(part.text, L"Down") == 0) prefix = L"\x25C9  ";
                    if(prefix) { localized.Insert(0, prefix); caption = localized; }
                }
                ::DrawTextW(dc, caption, -1, &text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            }
        }
        if(previewMode == Body) {
            const auto body = BodySampleColors();
            CString face = _Settings.GetFont();
            int size = static_cast<int>(_Settings.GetFontSize());
            if(const auto* variant = CurrentComplexVariant(); variant && variant->fonts) {
                if(variant->fonts->bodyFamily)
                    face = variant->fonts->bodyFamily->empty() ? DEFAULT_FONT : variant->fonts->bodyFamily->c_str();
                size = variant->fonts->bodySize.value_or(size);
            }
            RECT work = frame.work;
            if(work.right > work.left && work.bottom > work.top) {
                std::vector<PreviewPart> bodyParts;
                if(m_bookIllustration.IsNull()) {
                    const auto illustration = ThemeDesignerBookSample::Illustration();
                    CComPtr<IStream> stream;
                    if(illustration.bytes) stream.Attach(::SHCreateMemStream(illustration.bytes, illustration.size));
                    if(stream) m_bookIllustration.Load(stream);
                }
                const UINT dpi = UiMetrics::DpiForWindow(m_preview);
                auto layout = ThemeDesignerBodySample::Measure(dc, work.right - work.left, face, size, dpi, m_bookIllustration);
                const LONG height = work.bottom - work.top;
                RECT bar = work;
                bar.left = bar.right;
                if(layout.Height() > height && m_bodyScrollBar) {
                    const LONG width = min(work.right - work.left - 1, static_cast<LONG>(UiMetrics::ScaleForDpi(17, dpi)));
                    work.right -= width;
                    bar.left = work.right;
                    layout = ThemeDesignerBodySample::Measure(dc, work.right - work.left, face, size, dpi, m_bookIllustration);
                }
                UpdatePreviewScrollBar(bar, layout.Height(), height, layout.row, false);
                const int saved = ::SaveDC(dc);
                ::IntersectClipRect(dc, work.left, work.top, work.right, work.bottom);
                ThemeDesignerBodySample::Paint(dc, work, layout, m_bodyScroll, body, face, size, dpi,
                    colors[THEME_COLOR_SELECTION_BACKGROUND], colors[THEME_COLOR_SELECTION_TEXT], m_bookIllustration, bodyParts);
                ::RestoreDC(dc, saved);
                for(auto& part : bodyParts) {
                    RECT clipped = {};
                    if(::IntersectRect(&clipped, &part.rect, &work)) {
                        part.rect = clipped;
                        parts.push_back(part);
                    }
                }
            }
            m_bodyParts = parts;
        }
        if(sharedFrame || previewMode == MainWindow) {
            HPEN pen = ::CreatePen(PS_SOLID, 1, colors[THEME_COLOR_TEXT]);
            if(pen) {
                HGDIOBJ oldPen = ::SelectObject(dc, pen), oldBrush = ::SelectObject(dc, ::GetStockObject(NULL_BRUSH));
                for(int index = 0; index < 3; ++index) {
                    const int titleHeight = frame.title.bottom;
                    const int right = client.right - (2 - index) * titleHeight;
                    const RECT button = sharedFrame ? RECT{right - titleHeight, 0, right, titleHeight} :
                        PreviewCaptionButton(client.right, client.bottom, index);
                    const int centerX = (button.left + button.right) / 2, centerY = (button.top + button.bottom) / 2;
                    const int radius = max(2, min(button.right - button.left, button.bottom - button.top) / 5);
                    if(index == 0) {
                        ::MoveToEx(dc, centerX - radius, centerY + radius / 2, NULL);
                        ::LineTo(dc, centerX + radius + 1, centerY + radius / 2);
                    } else if(index == 1) {
                        ::Rectangle(dc, centerX - radius, centerY - radius, centerX + radius + 1, centerY + radius + 1);
                    } else {
                        ::MoveToEx(dc, centerX - radius, centerY - radius, NULL); ::LineTo(dc, centerX + radius + 1, centerY + radius + 1);
                        ::MoveToEx(dc, centerX + radius, centerY - radius, NULL); ::LineTo(dc, centerX - radius - 1, centerY + radius + 1);
                    }
                }
                ::SelectObject(dc, oldBrush); ::SelectObject(dc, oldPen); ::DeleteObject(pen);
            }
        }
        if((sharedFrame || previewMode == MainWindow) && m_previewIcons.m_hImageList) {
            const int size = sharedFrame ? frame.commandSize : UiMetrics::ScaleForDpi(16, UiMetrics::DpiForWindow(m_preview));
            const int top = sharedFrame ? frame.commands.top : MulDiv(client.bottom, 118, 600);
            const int bottom = sharedFrame ? frame.commands.bottom : MulDiv(client.bottom, 180, 600);
            const int saved = ::SaveDC(dc);
            ::IntersectClipRect(dc, 0, top, client.right, bottom);
            const int capacity = PreviewToolbarCapacity(client.right, size);
            const int limit = sharedFrame ? capacity : min(6, capacity);
            const auto& commands = PreviewToolbarCommands();
            for(int index = 0; index < min(limit, min(m_previewIcons.GetImageCount(), static_cast<int>(commands.size()))); ++index) {
                const RECT cell = PreviewToolbarCell(index, size, top, bottom);
                const bool disabled = sharedFrame && previewMode != Body &&
                    (commands[index] == ID_EDIT_INS_IMAGE || commands[index] == ID_EDIT_INS_INLINEIMAGE);
                ToolbarFactory::DrawToolbarImage(m_previewIcons, index, dc, cell, disabled);
            }
            ::RestoreDC(dc, saved);
        }
        if((sharedFrame || previewMode == MainWindow) && m_previewScriptIcons) {
            const int size = sharedFrame ? frame.scriptSize : UiMetrics::ScaleForDpi(16, UiMetrics::DpiForWindow(m_preview));
            const int top = sharedFrame ? frame.scripts.top : MulDiv(client.bottom, 188, 600);
            const int bottom = sharedFrame ? frame.scripts.bottom : MulDiv(client.bottom, 238, 600);
            const int gap = max(2, size / 5), left = gap * 2;
            const int saved = ::SaveDC(dc); ::IntersectClipRect(dc, 0, top, client.right, bottom);
            for(int index = 0; index < m_previewScriptIcons.GetImageCount(); ++index) {
                const int x = left + index * (size + gap);
                ToolbarFactory::DrawToolbarImage(m_previewScriptIcons, index, dc, {x, top, x + size, bottom}, false);
            }
            ::RestoreDC(dc, saved);
        }
        if(previewMode == 0 && m_previewScriptIcons) {
            const int rowTop[] = {336, 375, 414, 453}, rowBottom[] = {373, 412, 451, 490};
            const int iconX = MulDiv(client.right, 48, 1000);
            const int glyphX = MulDiv(client.right, 24, 1000);
            const int saved = ::SaveDC(dc);
            ::IntersectClipRect(dc, 0, MulDiv(client.bottom, 330, 600), MulDiv(client.right, 300, 1000), MulDiv(client.bottom, 545, 600));
            HPEN pen = ::CreatePen(PS_SOLID, 1, colors[THEME_COLOR_SECONDARY_TEXT]);
            HGDIOBJ oldPen = pen ? ::SelectObject(dc, pen) : NULL;
            HGDIOBJ oldBrush = ::SelectObject(dc, ::GetStockObject(NULL_BRUSH));
            for(int row = 0; row < 4 && row < m_previewScriptIcons.GetImageCount(); ++row) {
                const int top = MulDiv(client.bottom, rowTop[row], 600), bottom = MulDiv(client.bottom, rowBottom[row], 600);
                const int iconSize = max(1, min(UiMetrics::ScaleForDpi(16, UiMetrics::DpiForWindow(m_preview)), bottom - top - 2));
                const int middle = (top + bottom) / 2;
                if(pen) {
                    const int radius = max(2, min(4, (bottom - top - 2) / 3));
                    ::Rectangle(dc, glyphX - radius, middle - radius, glyphX + radius + 1, middle + radius + 1);
                    ::MoveToEx(dc, glyphX - radius + 2, middle, NULL); ::LineTo(dc, glyphX + radius - 1, middle);
                    ::MoveToEx(dc, glyphX, middle - radius + 2, NULL); ::LineTo(dc, glyphX, middle + radius - 1);
                }
                ToolbarFactory::DrawToolbarImage(m_previewScriptIcons, row, dc,
                    {iconX, middle - iconSize / 2, iconX + iconSize, middle + (iconSize + 1) / 2}, false);
            }
            ::SelectObject(dc, oldBrush); if(oldPen) ::SelectObject(dc, oldPen); if(pen) ::DeleteObject(pen);
            ::RestoreDC(dc, saved);
        }
        const int selected = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel();
        int selectedPart = m_selectedPart;
        if(selectedPart < 0 || selectedPart >= static_cast<int>(parts.size()) || parts[selectedPart].role != selected) {
            selectedPart = -1;
            for(int i = static_cast<int>(parts.size()) - 1; i >= 0; --i)
                if(parts[i].role == selected) { selectedPart = i; break; }
        }
        auto framePart = [&](int index, bool isSelected) {
            if(index < 0 || index >= static_cast<int>(parts.size())) return;
            const auto& part = parts[index]; RECT outline = part.rect;
            if(outline.right <= outline.left || outline.bottom <= outline.top) return;
            const int saved = ::SaveDC(dc); if(!saved) return;
            // Later parts are visually on top. Their pixels, including their
            // text, must never be covered by a frame for an underlying part.
            PalettePreviewClip::Apply(dc, client, parts, index);
            const COLORREF background = IsBodyRole(part.background) ? BodySampleColors().background : colors[part.background];
            const COLORREF contrast = ReadableInk(background);
            COLORREF color = isSelected ? contrast : colors[THEME_COLOR_ACCENT];
            if(!isSelected && abs(static_cast<int>(GetRValue(color)) - GetRValue(background)) +
                abs(static_cast<int>(GetGValue(color)) - GetGValue(background)) +
                abs(static_cast<int>(GetBValue(color)) - GetBValue(background)) < 96) color = contrast;
            HBRUSH brush = ::CreateSolidBrush(color);
            if(brush) {
                ::FrameRect(dc, &outline, brush);
                if(isSelected && outline.right - outline.left > 3 && outline.bottom - outline.top > 3) {
                    ::InflateRect(&outline, -1, -1); ::FrameRect(dc, &outline, brush);
                }
                ::DeleteObject(brush);
            }
            ::RestoreDC(dc, saved);
        };
        framePart(selectedPart, true);
        if(m_hoverPart >= 0 && m_hoverPart < static_cast<int>(parts.size()) && m_hoverPart != selectedPart) {
            RECT overlap = {};
            bool separate = selectedPart < 0 || !::IntersectRect(&overlap, &parts[selectedPart].rect, &parts[m_hoverPart].rect);
            if(!separate) {
                const RECT& outer = parts[selectedPart].rect; const RECT& inner = parts[m_hoverPart].rect;
                separate = inner.left >= outer.left + 2 && inner.top >= outer.top + 2 &&
                    inner.right <= outer.right - 2 && inner.bottom <= outer.bottom - 2;
            }
            if(separate) framePart(m_hoverPart, false);
        }
        ::BitBlt(target, 0, 0, client.right, client.bottom, dc, 0, 0, SRCCOPY);
        if(oldFont) ::SelectObject(dc, oldFont);
        ::SelectObject(dc, oldBitmap); ::DeleteObject(bitmap); ::DeleteDC(dc);
    }
    void LoadAttributePreviewRows()
    {
        const HWND owner = ::GetAncestor(m_page.m_hWnd, GA_ROOTOWNER);
        if(!owner) return;
        const HWND rebar = ::FindWindowExW(owner, nullptr, REBARCLASSNAMEW, nullptr);
        if(!rebar) return;
        const auto bandCount = ::SendMessageW(rebar, RB_GETBANDCOUNT, 0, 0);
        for(LRESULT band = 0; band < bandCount; ++band) {
            REBARBANDINFOW info = {};
            info.cbSize = sizeof(info);
            info.fMask = RBBIM_CHILD | RBBIM_STYLE;
            if(!::SendMessageW(rebar, RB_GETBANDINFOW, band, reinterpret_cast<LPARAM>(&info)) ||
                (info.fStyle & RBBS_HIDDEN) || !info.hwndChild)
                continue;
            const HWND bar = info.hwndChild;
            if(!::GetDlgItem(bar, IDC_HREF) && !::GetDlgItem(bar, IDC_IDT) && !::GetDlgItem(bar, IDC_COLSPAN)) continue;
            RECT area = {};
            if(!::GetClientRect(bar, &area) || area.bottom <= 0) continue;
            const UINT dpi = UiMetrics::DpiForWindow(bar);
            const auto logical = [dpi](LONG value) { return ::MulDiv(value, 96, dpi); };
            AttributePreviewRow row{logical(area.bottom), {}};
            for(HWND child = ::GetWindow(bar, GW_CHILD); child; child = ::GetWindow(child, GW_HWNDNEXT)) {
                RECT bounds = {};
                if(!::GetWindowRect(child, &bounds)) continue;
                ::MapWindowPoints(HWND_DESKTOP, bar, reinterpret_cast<POINT*>(&bounds), 2);
                wchar_t className[64] = {};
                ::GetClassNameW(child, className, _countof(className));
                const bool field = _wcsicmp(className, WC_COMBOBOXW) == 0;
                const LONG_PTR style = ::GetWindowLongPtrW(child, GWL_STYLE);
                const LONG_PTR comboStyle = style & 3;
                const bool dropDown = field && (comboStyle == CBS_DROPDOWN || comboStyle == CBS_DROPDOWNLIST);
                CString caption;
                // Read only static labels. Attribute values belong to the
                // open document and are deliberately omitted from the sample.
                if(!field && (style & SS_CENTERIMAGE) && (style & SS_NOPREFIX))
                    CWindow(child).GetWindowText(caption);
                if(field || !caption.IsEmpty()) {
                    row.controls.push_back({{logical(bounds.left), logical(bounds.top),
                        logical(bounds.right), logical(bounds.bottom)}, caption, field, dropDown});
                }
            }
            if(!row.controls.empty()) m_attributePreviewRows.push_back(std::move(row));
        }
    }

    struct PreviewFrame
    {
        RECT title, menu, commands, scripts, attributes, tree, work, status;
        int commandSize, scriptSize;
        size_t attributeCount;
    };

    PreviewFrame PreviewFrameAt(int width, int height, int mode = -1) const
    {
        const UINT dpi = m_testLayoutDpi ? m_testLayoutDpi : UiMetrics::DpiForWindow(m_preview);
        const auto scale = [dpi](int value) { return UiMetrics::ScaleForDpi(value, dpi); };
        const UINT iconDpi = _Settings.InterfaceIconDpi(dpi);
        const int commandSize = UiMetrics::ScaleForDpi(_Settings.GetMainToolbarIconSize(), iconDpi);
        const int scriptSize = UiMetrics::ScaleForDpi(_Settings.GetScriptIconSize(), iconDpi);
        const int title = scale(28), menu = title + scale(23);
        const int commands = menu + commandSize + scale(8);
        const int scripts = commands + scriptSize + scale(8);
        const int status = max(scripts, height - scale(22));
        int attributes = scripts;
        size_t attributeCount = 0;
        for(const auto& row : m_attributePreviewRows) {
            const int next = attributes + scale(row.logicalHeight);
            if(next > status - scale(220)) break;
            attributes = next;
            ++attributeCount;
        }
        if(mode < 0) mode = PreviewMode();
        const bool showTree = _Settings.ViewDocumentTree() &&
            (mode == Body || (mode == Description && _Settings.ShowTreeInDescription()));
        const int tree = showTree ? min(width / 3, scale(165)) : 0;
        const int workLeft = tree > 0 ? tree + scale(1) : 0;
        return {{0, 0, width, title}, {0, title, width, menu}, {0, menu, width, commands},
            {0, commands, width, scripts}, {0, scripts, width, attributes}, {0, attributes, tree, status},
            {workLeft, attributes, width, status}, {0, status, width, height}, commandSize, scriptSize, attributeCount};
    }

    void AppendAttributePreviewParts(std::vector<PreviewPart>& parts, const PreviewFrame& frame) const
    {
        const UINT dpi = m_testLayoutDpi ? m_testLayoutDpi : UiMetrics::DpiForWindow(m_preview);
        const auto scale = [dpi](LONG value) { return ::MulDiv(value, dpi, 96); };
        LONG top = frame.attributes.top;
        int element = 100;
        for(size_t index = 0; index < frame.attributeCount; ++index) {
            const auto& row = m_attributePreviewRows[index];
            const LONG bottom = top + scale(row.logicalHeight);
            parts.push_back({{0, top, frame.attributes.right, bottom}, THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL});
            parts.push_back({{0, bottom - 1, frame.attributes.right, bottom}, THEME_COLOR_SEPARATOR, L"", THEME_COLOR_SEPARATOR});
            for(const auto& control : row.controls) {
                const int group = ++element;
                const auto& logical = control.logicalBounds;
                const RECT bounds = {scale(logical.left), top + scale(logical.top), scale(logical.right), top + scale(logical.bottom)};
                if(bounds.right > frame.attributes.right) continue;
                if(!control.isField) {
                    parts.push_back({bounds, THEME_COLOR_DISABLED_TEXT, control.caption, THEME_COLOR_CONTROL});
                    continue;
                }
                parts.push_back(ThemeDesignerSampleParts::ForElement(group, {bounds, THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER}));
                const RECT field = {bounds.left + 1, bounds.top + 1, bounds.right - 1, bounds.bottom - 1};
                parts.push_back(ThemeDesignerSampleParts::ForElement(group, {field, THEME_COLOR_WINDOW, L"", THEME_COLOR_WINDOW}));
                if(control.hasDropDown) {
                    const RECT button = {max(field.left, field.right - scale(16)), field.top, field.right, field.bottom};
                    parts.push_back(ThemeDesignerSampleParts::ForElement(group, {button, THEME_COLOR_DISABLED_TEXT, L"\x25BE", THEME_COLOR_CONTROL}));
                }
            }
            top = bottom;
        }
    }

    bool UsesPreviewFrame(int mode) const
    {
        return PreviewTabIndex(mode) >= 0 || m_previewContext != -1;
    }

    static const std::vector<UINT>& PreviewToolbarCommands()
    {
        static const auto commands = ToolbarFactory::ToolbarImageCommands(IDR_MAINFRAME);
        return commands;
    }

    static int PreviewToolbarCapacity(int width, int iconSize)
    {
        const int gap = max(2, iconSize / 5);
        return max(0, (width - gap) / (iconSize + gap));
    }

    static RECT PreviewToolbarCell(int index, int iconSize, int top, int bottom)
    {
        const int gap = max(2, iconSize / 5);
        const int left = gap * 2 + index * (iconSize + gap);
        return {left, top, left + iconSize, bottom};
    }

    std::vector<PreviewPart> FrameParts(int width, int height, int mode) const
    {
        const auto frame = PreviewFrameAt(width, height, mode);
        const auto band = [&frame](int top, int height) -> RECT {
            return {frame.tree.left + 5, frame.tree.top + top, frame.tree.right - 2,
                min(frame.tree.bottom, frame.tree.top + top + height)};
        };
        const int row = frame.menu.bottom - frame.menu.top;
        const RECT border = {frame.tree.right, frame.tree.top, frame.work.left, frame.tree.bottom};
        std::vector<PreviewPart> parts = {
            {{0, 0, width, height}, THEME_COLOR_WINDOW, L"", THEME_COLOR_WINDOW},
            {frame.title, THEME_COLOR_CONTROL, L"FBE Next", THEME_COLOR_CONTROL},
            {frame.menu, THEME_COLOR_TEXT, L"File   Edit   View   Insert   Scripts", THEME_COLOR_WINDOW},
            {frame.commands, THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL},
            {frame.scripts, THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL},
            {frame.status, THEME_COLOR_TEXT, L"FB2       UTF-8", THEME_COLOR_CONTROL}
        };
        const UINT activeCommand = mode == Description ? ID_VIEW_DESC : mode == Body ? ID_VIEW_BODY :
            mode == Xml ? ID_VIEW_SOURCE : 0;
        const auto& commands = PreviewToolbarCommands();
        const auto active = std::find(commands.begin(), commands.end(), activeCommand);
        if(active != commands.end()) {
            const int index = static_cast<int>(active - commands.begin());
            if(index < PreviewToolbarCapacity(width, frame.commandSize)) {
                RECT button = PreviewToolbarCell(index, frame.commandSize, frame.commands.top, frame.commands.bottom);
                ::InflateRect(&button, max(2, frame.commandSize / 5) / 2, -1);
                constexpr int element = 90;
                parts.push_back(ThemeDesignerSampleParts::ForElement(element,
                    {button, THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER}));
                ::InflateRect(&button, -1, -1);
                parts.push_back(ThemeDesignerSampleParts::ForElement(element,
                    {button, THEME_COLOR_PRESSED, L"", THEME_COLOR_PRESSED}));
            }
        }
        AppendAttributePreviewParts(parts, frame);
        if(frame.tree.right > frame.tree.left) {
            parts.insert(parts.end(), {
                {frame.tree, THEME_COLOR_WINDOW, L"", THEME_COLOR_WINDOW},
                {border, THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER},
                {band(0, row), THEME_COLOR_TEXT, L"Document tree", THEME_COLOR_CONTROL, L"fbe.document_tree.caption"},
                {band(row, row), THEME_COLOR_TEXT, L"Elements", THEME_COLOR_CONTROL, L"fbe.document_tree.menu.elements"}
            });
            // Descriptor names and icons follow ElementDescMnr.cpp. When an
            // element is hidden, the editor promotes its visible children.
            struct Node { LPCWSTR descriptor; LPCWSTR caption; int icon; int parent; bool enabledByDefault = true; };
            const Node nodes[] = {
                {L"Annotation", L"<annotation>", 12, -1},
                {L"History", L"<history>", 15, -1},
                {L"Body", L"<body>", 0, -1},
                {L"Section", ThemeDesignerBookSample::Title, 0, 2},
                {L"Subtitle", L"<subtitle>", 6, 3},
                {L"Poem", L"<poem>", 3, 3},
                {L"Stanza", L"<stanza>", 3, 5},
                {L"Image", ThemeDesignerBookSample::ImageName, 21, 3},
                {L"Cite", L"<cite>", 9, 3, false},
                {L"Body", L"notes", 0, -1},
                {L"Section", L"<section>", 0, 9}
            };
            bool visible[_countof(nodes)] = {}, expanded[_countof(nodes)] = {};
            int depth[_countof(nodes)] = {};
            for(int index = 0; index < static_cast<int>(_countof(nodes)); ++index) {
                const auto& node = nodes[index];
                visible[index] = _Settings.GetDocTreeItemState(node.descriptor, node.enabledByDefault);
                if(!visible[index]) continue;
                int parent = node.parent;
                while(parent >= 0 && !visible[parent]) parent = nodes[parent].parent;
                if(parent >= 0) {
                    depth[index] = depth[parent] + 1;
                    expanded[parent] = true;
                }
            }
            int nextRow = 2;
            for(int index = 0; index < static_cast<int>(_countof(nodes)); ++index) {
                if(!visible[index]) continue;
                const RECT bounds = band(nextRow++ * row, row);
                if(bounds.bottom <= bounds.top) break;
                const bool selected = index == 2;
                PreviewPart part = {bounds, selected ? THEME_COLOR_SELECTION_TEXT : THEME_COLOR_TEXT,
                    nodes[index].caption, selected ? THEME_COLOR_SELECTION_BACKGROUND : THEME_COLOR_WINDOW};
                part.treeIcon = nodes[index].icon;
                part.treeDepth = depth[index];
                part.treeExpander = expanded[index] ? L"\x25BE" : nullptr;
                parts.push_back(part);
            }
        }
        return parts;
    }
