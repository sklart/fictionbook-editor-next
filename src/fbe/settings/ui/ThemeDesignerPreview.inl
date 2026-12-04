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

    std::vector<PreviewPart> PreviewParts(int width, int height, int mode = 0) const
    {
        const ThemeDesignerSampleParts::Canvas rect{width, height};
        using ThemeDesignerSampleParts::ForElement;
        if(mode == Description) return ThemeDesignerSampleParts::Description(rect, UsesClassicDescription());
        if(mode == Search) return ThemeDesignerSampleParts::Search(rect);
        if(mode == Body || mode == Xml) return {};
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
        for(HICON icon : m_previewScriptIcons) ::DestroyIcon(icon);
        m_previewScriptIcons.clear();
        m_previewScriptNames.clear();
        wchar_t path[MAX_PATH] = {};
        if(!::GetModuleFileNameW(NULL, path, _countof(path))) return;
        CString directory(path); const int slash = directory.ReverseFind(L'\\');
        if(slash < 0) return;
        directory = directory.Left(slash + 1) + L"Scripts\\";
        const wchar_t* names[] = { L"01_Регистр.ico", L"02_Примечания.ico", L"03_Комментарии.ico", L"06_Чистка.ico" };
        const int size = UiMetrics::ScaleForDpi(16, dpi);
        for(const wchar_t* name : names) {
            HICON icon = static_cast<HICON>(::LoadImageW(NULL, directory + name, IMAGE_ICON, size, size, LR_LOADFROMFILE));
            if(icon) {
                m_previewScriptIcons.push_back(icon);
                CString label(name); label = label.Mid(3); label = label.Left(label.GetLength() - 4);
                m_previewScriptNames.push_back(label);
            }
        }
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
        if(PreviewMode() == Body) {
            const auto body = BodySampleColors();
            CString font = _Settings.GetFont();
            int size = static_cast<int>(_Settings.GetFontSize());
            if(const auto* variant = CurrentComplexVariant(); variant && variant->fonts) {
                if(variant->fonts->bodyFamily)
                    font = variant->fonts->bodyFamily->empty() ? DEFAULT_FONT : variant->fonts->bodyFamily->c_str();
                size = variant->fonts->bodySize.value_or(size);
            }
            ThemeDesignerBodySample::Paint(target, {client.right, client.bottom}, body,
                font, size, UiMetrics::DpiForWindow(m_preview), m_bodyParts);
            const int selected = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel();
            if(IsBodyRole(selected) || m_hoverPart >= 0) {
                HBRUSH outline = ::CreateSolidBrush(ReadableInk(body.background));
                if(outline) {
                    if(m_selectedPart >= 0 && m_selectedPart < static_cast<int>(m_bodyParts.size()) &&
                        m_bodyParts[m_selectedPart].role == selected)
                        ::FrameRect(target, &m_bodyParts[m_selectedPart].rect, outline);
                    if(m_hoverPart >= 0 && m_hoverPart < static_cast<int>(m_bodyParts.size()))
                        ::FrameRect(target, &m_bodyParts[m_hoverPart].rect, outline);
                    ::DeleteObject(outline);
                }
            }
            return;
        }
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
        const auto parts = PreviewParts(client.right, client.bottom, previewMode);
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
        if(previewMode == 0) {
            HPEN pen = ::CreatePen(PS_SOLID, 1, colors[THEME_COLOR_TEXT]);
            if(pen) {
                HGDIOBJ oldPen = ::SelectObject(dc, pen), oldBrush = ::SelectObject(dc, ::GetStockObject(NULL_BRUSH));
                for(int index = 0; index < 3; ++index) {
                    const RECT button = PreviewCaptionButton(client.right, client.bottom, index);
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
        if(previewMode == 0 && m_previewIcons.m_hImageList) {
            const int size = UiMetrics::ScaleForDpi(16, UiMetrics::DpiForWindow(m_preview));
            const int top = MulDiv(client.bottom, 118, 600), bottom = MulDiv(client.bottom, 180, 600);
            const int gap = max(2, size / 5), left = gap * 2;
            const int saved = ::SaveDC(dc);
            ::IntersectClipRect(dc, 0, top, client.right, bottom);
            for(int index = 0; index < min(6, m_previewIcons.GetImageCount()); ++index)
                m_previewIcons.Draw(dc, index, CPoint(left + index * (size + gap), top + (bottom - top - size) / 2), ILD_TRANSPARENT);
            ::RestoreDC(dc, saved);
        }
        if(previewMode == 0 && !m_previewScriptIcons.empty()) {
            const int size = UiMetrics::ScaleForDpi(16, UiMetrics::DpiForWindow(m_preview));
            const int top = MulDiv(client.bottom, 188, 600), bottom = MulDiv(client.bottom, 238, 600);
            const int gap = max(2, size / 5), left = gap * 2;
            const int saved = ::SaveDC(dc); ::IntersectClipRect(dc, 0, top, client.right, bottom);
            for(size_t index = 0; index < m_previewScriptIcons.size(); ++index)
                ::DrawIconEx(dc, left + static_cast<int>(index) * (size + gap), top + (bottom - top - size) / 2,
                    m_previewScriptIcons[index], size, size, 0, NULL, DI_NORMAL);
            ::RestoreDC(dc, saved);
        }
        if(previewMode == 0 && !m_previewScriptIcons.empty()) {
            const int rowTop[] = {336, 375, 414, 453}, rowBottom[] = {373, 412, 451, 490};
            const int iconX = MulDiv(client.right, 48, 1000);
            const int glyphX = MulDiv(client.right, 24, 1000);
            const int saved = ::SaveDC(dc);
            ::IntersectClipRect(dc, 0, MulDiv(client.bottom, 330, 600), MulDiv(client.right, 300, 1000), MulDiv(client.bottom, 545, 600));
            HPEN pen = ::CreatePen(PS_SOLID, 1, colors[THEME_COLOR_SECONDARY_TEXT]);
            HGDIOBJ oldPen = pen ? ::SelectObject(dc, pen) : NULL;
            HGDIOBJ oldBrush = ::SelectObject(dc, ::GetStockObject(NULL_BRUSH));
            for(int row = 0; row < 4 && row < static_cast<int>(m_previewScriptIcons.size()); ++row) {
                const int top = MulDiv(client.bottom, rowTop[row], 600), bottom = MulDiv(client.bottom, rowBottom[row], 600);
                const int iconSize = max(1, min(UiMetrics::ScaleForDpi(16, UiMetrics::DpiForWindow(m_preview)), bottom - top - 2));
                const int middle = (top + bottom) / 2;
                if(pen) {
                    const int radius = max(2, min(4, (bottom - top - 2) / 3));
                    ::Rectangle(dc, glyphX - radius, middle - radius, glyphX + radius + 1, middle + radius + 1);
                    ::MoveToEx(dc, glyphX - radius + 2, middle, NULL); ::LineTo(dc, glyphX + radius - 1, middle);
                    ::MoveToEx(dc, glyphX, middle - radius + 2, NULL); ::LineTo(dc, glyphX, middle + radius - 1);
                }
                ::DrawIconEx(dc, iconX, middle - iconSize / 2, m_previewScriptIcons[row], iconSize, iconSize, 0, NULL, DI_NORMAL);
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
            const COLORREF background = colors[part.background];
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
