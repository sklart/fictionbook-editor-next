    TOOLINFOW PreviewTipTool() const
    {
        TOOLINFOW tool = {sizeof(tool)};
        tool.hwnd = m_preview;
        tool.uId = 1;
        tool.uFlags = TTF_TRACK | TTF_ABSOLUTE | TTF_TRANSPARENT;
        return tool;
    }

    void ClearPreviewHover(bool repaint = true)
    {
        if(m_hoverWindow) ::KillTimer(m_hoverWindow, kPreviewHoverTimer);
        if(m_previewTip) {
            const auto tool = PreviewTipTool();
            ::SendMessageW(m_previewTip, TTM_TRACKACTIVATE, FALSE, reinterpret_cast<LPARAM>(&tool));
        }
        if(repaint && m_hoverWindow == m_preview) InvalidatePreviewPart(m_hoverPart);
        m_hoverWindow = nullptr;
        m_hoverPart = -1;
        m_hoverSourceColor = -1;
    }

    void InvalidatePreviewGeometry()
    {
        ClearPreviewHover(false);
        m_selectedPart = -1;
        m_bodyParts.clear();
        if(m_preview) ::InvalidateRect(m_preview, nullptr, FALSE);
    }

    static HBITMAP CreatePreviewSwatch(HDC dc, COLORREF color, int size)
    {
        BITMAPINFO info = {};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = size;
        info.bmiHeader.biHeight = -size;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        void* bits = nullptr;
        HBITMAP bitmap = ::CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, NULL, 0);
        if(!bitmap) return NULL;
        const auto opaquePixel = [](COLORREF value) -> DWORD {
            return 0xff000000UL | (static_cast<DWORD>(GetRValue(value)) << 16) |
                (static_cast<DWORD>(GetGValue(value)) << 8) | GetBValue(value);
        };
        auto* pixel = static_cast<DWORD*>(bits);
        const DWORD border = opaquePixel(ReadableInk(color));
        const DWORD interior = opaquePixel(color);
        for(int y = 0; y < size; ++y) {
            for(int x = 0; x < size; ++x)
                *pixel++ = x == 0 || y == 0 || x == size - 1 || y == size - 1 ? border : interior;
        }
        return bitmap;
    }

    static POINT FitPreviewTip(POINT screen, SIZE offset, SIZE bubble, const RECT* work)
    {
        POINT fitted = {screen.x + offset.cx, screen.y + offset.cy};
        if(!work) return fitted;
        if(fitted.x + bubble.cx > work->right) fitted.x = screen.x - offset.cx - bubble.cx;
        if(fitted.y + bubble.cy > work->bottom) fitted.y = screen.y - offset.cy - bubble.cy;
        fitted.x = max(work->left, min(fitted.x, work->right - bubble.cx));
        fitted.y = max(work->top, min(fitted.y, work->bottom - bubble.cy));
        return fitted;
    }

    bool ShowPreviewTip(POINT screen, const PreviewPart& part)
    {
        if(!m_previewTip) return false;
        COLORREF colors[THEME_COLOR_COUNT] = {};
        PreviewColors(colors);
        const COLORREF color = PreviewRoleColor(part.role, colors, part.sourceColor);
        const CString origin = RoleOrigin(part.role);
        const CString instructions = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.preview_mouse", L"Left click selects the colour. Right click shows the element colours.");
        m_previewTipText.Format(L"#%02X%02X%02X %s\n%s", GetRValue(color), GetGValue(color), GetBValue(color),
            origin.GetString(), instructions.GetString());

        const UINT dpi = UiMetrics::DpiForWindow(m_preview);
        HICON swatch = NULL;
        HDC dc = ::GetDC(m_preview);
        if(dc) {
            const int size = UiMetrics::ScaleForDpi(16, dpi);
            HBITMAP image = CreatePreviewSwatch(dc, color, size);
            const size_t stride = (static_cast<size_t>(size) + 15) / 16 * 2;
            std::vector<BYTE> opaqueMask(stride * size, 0);
            HBITMAP mask = ::CreateBitmap(size, size, 1, 1, opaqueMask.data());
            if(image && mask) {
                ICONINFO info = {TRUE, 0, 0, mask, image};
                swatch = ::CreateIconIndirect(&info);
            }
            if(mask) ::DeleteObject(mask);
            if(image) ::DeleteObject(image);
            ::ReleaseDC(m_preview, dc);
        }
        const CString label = RoleLabel(part.role);
        const auto titleSet = ::SendMessageW(m_previewTip, TTM_SETTITLEW, reinterpret_cast<WPARAM>(swatch), reinterpret_cast<LPARAM>(label.GetString()));
        const bool hasSwatch = swatch && titleSet != FALSE;
        if(swatch) ::DestroyIcon(swatch);
        ::SendMessageW(m_previewTip, TTM_SETMAXTIPWIDTH, 0, UiMetrics::ScaleForDpi(350, dpi));
        auto tool = PreviewTipTool();
        tool.lpszText = const_cast<LPWSTR>(m_previewTipText.GetString());
        ::SendMessageW(m_previewTip, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&tool));
        const SIZE offset = {UiMetrics::ScaleForDpi(12, dpi), UiMetrics::ScaleForDpi(20, dpi)};
        MONITORINFO monitor = {sizeof(monitor)};
        const auto* work = ::GetMonitorInfoW(::MonitorFromPoint(screen, MONITOR_DEFAULTTONEAREST), &monitor) ?
            &monitor.rcWork : nullptr;
        const auto size = ::SendMessageW(m_previewTip, TTM_GETBUBBLESIZE, 0, reinterpret_cast<LPARAM>(&tool));
        POINT position = FitPreviewTip(screen, offset, {LOWORD(size), HIWORD(size)}, work);
        ::SendMessageW(m_previewTip, TTM_TRACKPOSITION, 0, MAKELPARAM(position.x, position.y));
        ::SendMessageW(m_previewTip, TTM_TRACKACTIVATE, TRUE, reinterpret_cast<LPARAM>(&tool));
        RECT actual = {};
        if(work && ::GetWindowRect(m_previewTip, &actual)) {
            position = FitPreviewTip(screen, offset, {actual.right - actual.left, actual.bottom - actual.top}, work);
            if(position.x != actual.left || position.y != actual.top)
                ::SetWindowPos(m_previewTip, nullptr, position.x, position.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return hasSwatch;
    }

    static std::vector<int> PreviewElementRoles(const std::vector<PreviewPart>& parts, int hit)
    {
        const PreviewPart& part = parts[hit];
        std::vector<int> roles = {part.role};
        const auto add = [&](int role) {
            if(std::find(roles.begin(), roles.end(), role) == roles.end()) roles.push_back(role);
        };
        add(part.background);
        if(part.element) {
            for(const auto& item : parts)
                if(item.element == part.element && item.surface == PalettePreviewClip::Surface::Palette)
                    add(item.role);
            return roles;
        }
        int surface = hit;
        if(part.role != part.background) {
            for(int i = hit - 1; i >= 0; --i) {
                RECT overlap = {};
                if(parts[i].role == part.background && ::IntersectRect(&overlap, &part.rect, &parts[i].rect) &&
                    ::EqualRect(&overlap, &part.rect)) {
                    surface = i;
                    break;
                }
            }
        }
        // Match foreground samples that are painted inside the same surface.
        // The entire window is itself a sample and must not collect distinct controls.
        if(surface != 0) {
            const PreviewPart& element = parts[surface];
            for(int i = surface + 1; i < static_cast<int>(parts.size()); ++i) {
                RECT overlap = {};
                if(parts[i].surface == PalettePreviewClip::Surface::Palette &&
                    parts[i].role != parts[i].background && parts[i].background == element.role &&
                    ::IntersectRect(&overlap, &element.rect, &parts[i].rect) && ::EqualRect(&overlap, &parts[i].rect))
                    add(parts[i].role);
            }
        }
        return roles;
    }

    void ShowPreviewRoleMenu(POINT screen, HWND surface = nullptr)
    {
        if(!surface) surface = m_preview;
        POINT point = screen;
        ::ScreenToClient(surface, &point);
        const auto parts = PartsAtPoint(surface, point);
        const int hit = PreviewHitTest(point, parts);
        if(hit < 0) return;
        const HMENU menu = ::CreatePopupMenu();
        if(!menu) return;
        COLORREF colors[THEME_COLOR_COUNT] = {};
        PreviewColors(colors);
        HDC dc = ::GetDC(m_preview);
        const int size = UiMetrics::ScaleForDpi(14, UiMetrics::DpiForWindow(m_preview));
        std::vector<HBITMAP> swatches;
        auto roles = PreviewElementRoles(parts, hit);
        if(surface != m_preview && CurrentComplexTheme() && !ThemeManager::IsHighContrast()) {
            const auto& editor = m_xmlSample.Editor();
            const auto position = editor.Send(SCI_CHARPOSITIONFROMPOINTCLOSE, point.x, point.y);
            for(const auto color : XmlIndicatorColors(editor, position)) {
                const int role = XmlInspectorRole(color);
                if(std::find(roles.begin(), roles.end(), role) == roles.end()) roles.push_back(role);
            }
        }
        for(int role : roles) {
            CString label = RoleLabel(role);
            label.Replace(L"&", L"&&");
            MENUITEMINFOW item = {sizeof(item)};
            item.fMask = MIIM_ID | MIIM_STRING;
            item.wID = static_cast<UINT>(role + 1);
            item.dwTypeData = const_cast<LPWSTR>(label.GetString());
            if(dc) {
                item.hbmpItem = CreatePreviewSwatch(dc,
                    PreviewRoleColor(role, colors, role == parts[hit].role ? parts[hit].sourceColor : -1), size);
                if(item.hbmpItem) {
                    swatches.push_back(item.hbmpItem);
                    item.fMask |= MIIM_BITMAP;
                }
            }
            ::InsertMenuItemW(menu, static_cast<UINT>(-1), TRUE, &item);
        }
        if(dc) ::ReleaseDC(m_preview, dc);
        const UINT choice = ThemeManager::TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screen.x, screen.y, m_hWnd);
        ::DestroyMenu(menu);
        for(HBITMAP bitmap : swatches) ::DeleteObject(bitmap);
        if(choice > 0) ::SendMessageW(m_hWnd, kPreviewSelect, choice - 1, PreviewRoleGroup());
    }

    void InvalidatePreviewPart(int index)
    {
        RECT client = {}; ::GetClientRect(m_preview, &client);
        const auto parts = CurrentPreviewParts();
        if(index >= 0 && index < static_cast<int>(parts.size())) {
            const RECT r = parts[index].rect;
            const int edge = 2;
            const RECT strips[] = {{r.left, r.top, r.right, min(r.bottom, r.top + edge)},
                {r.left, max(r.top, r.bottom - edge), r.right, r.bottom},
                {r.left, r.top, min(r.right, r.left + edge), r.bottom},
                {max(r.left, r.right - edge), r.top, r.right, r.bottom}};
            for(const RECT& strip : strips) ::InvalidateRect(m_preview, &strip, FALSE);
        }
    }

    void UpdatePreviewScrollBar(const RECT& bounds, int content, int page, int line, bool description)
    {
        int& position = description ? m_descriptionScroll : m_bodyScroll;
        int& limit = description ? m_descriptionScrollLimit : m_bodyScrollLimit;
        (description ? m_descriptionScrollPage : m_bodyScrollPage) = page;
        (description ? m_descriptionScrollLine : m_bodyScrollLine) = line;
        limit = bounds.right > bounds.left ? max(0, content - page) : 0;
        position = min(position, limit);
        if(!m_bodyScrollBar) return;
        const bool visible = (::GetWindowLongPtrW(m_bodyScrollBar, GWL_STYLE) & WS_VISIBLE) != 0;
        if(bounds.right <= bounds.left) {
            if(visible) ::ShowWindow(m_bodyScrollBar, SW_HIDE);
            return;
        }
        RECT current = {};
        ::GetWindowRect(m_bodyScrollBar, &current);
        ::MapWindowPoints(HWND_DESKTOP, m_preview, reinterpret_cast<POINT*>(&current), 2);
        if(!visible || !::EqualRect(&bounds, &current))
            ::SetWindowPos(m_bodyScrollBar, nullptr, bounds.left, bounds.top, bounds.right - bounds.left,
                bounds.bottom - bounds.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        SCROLLINFO info = {sizeof(info), SIF_RANGE | SIF_PAGE | SIF_POS | SIF_DISABLENOSCROLL};
        info.nMax = max(0, content - 1);
        info.nPage = static_cast<UINT>(page);
        info.nPos = position;
        ::SetScrollInfo(m_bodyScrollBar, SB_CTL, &info, TRUE);
    }

    void ScrollPreviewTo(int position, bool description)
    {
        int& offset = description ? m_descriptionScroll : m_bodyScroll;
        const int limit = description ? m_descriptionScrollLimit : m_bodyScrollLimit;
        position = max(0, min(position, limit));
        if(position == offset) return;
        offset = position;
        InvalidatePreviewGeometry();
        ::UpdateWindow(m_preview);
    }

    void ScrollBodyTo(int position) { ScrollPreviewTo(position, false); }

    bool ScrollPreviewWheel(WPARAM wParam, LPARAM lParam)
    {
        const int view = PreviewMode();
        const bool description = view == Description;
        const int limit = description ? m_descriptionScrollLimit : m_bodyScrollLimit;
        if((!description && view != Body) || !limit || !m_preview) return false;
        POINT point = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ::ScreenToClient(m_preview, &point);
        RECT client = {};
        ::GetClientRect(m_preview, &client);
        const RECT work = PreviewFrameAt(client.right, client.bottom, view).work;
        if(!::PtInRect(&work, point)) return false;
        UINT lines = 3;
        ::SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
        const int page = description ? m_descriptionScrollPage : m_bodyScrollPage;
        const int line = description ? m_descriptionScrollLine : m_bodyScrollLine;
        const int distance = lines == WHEEL_PAGESCROLL ? page : min(page, static_cast<int>(min(lines, 120U)) * line);
        int& remainder = description ? m_descriptionWheelRemainder : m_bodyWheelRemainder;
        remainder += GET_WHEEL_DELTA_WPARAM(wParam);
        const int steps = remainder / WHEEL_DELTA;
        remainder %= WHEEL_DELTA;
        ScrollPreviewTo((description ? m_descriptionScroll : m_bodyScroll) - steps * distance, description);
        return true;
    }

    static LRESULT CALLBACK PreviewProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR data)
    {
        auto* self = reinterpret_cast<CPaletteManagerDialog*>(data);
        const bool paintedPreview = window == self->m_preview;
        if(paintedPreview && message == WM_SIZE) self->InvalidatePreviewGeometry();
        if(paintedPreview && message == WM_PAINT) { PAINTSTRUCT paint = {}; HDC dc = ::BeginPaint(window, &paint); self->PaintPreview(dc); ::EndPaint(window, &paint); return 0; }
        if(paintedPreview && message == WM_PRINTCLIENT && wParam) { self->PaintPreview(reinterpret_cast<HDC>(wParam)); return 0; }
        if(paintedPreview && message == WM_ERASEBKGND) return 1;
        if(paintedPreview && message == WM_MOUSEWHEEL && self->ScrollPreviewWheel(wParam, lParam)) return 0;
        if(paintedPreview && self->m_bodyScrollBar && message == WM_VSCROLL &&
            reinterpret_cast<HWND>(lParam) == self->m_bodyScrollBar) {
            const bool description = self->PreviewMode() == Description;
            const int line = description ? self->m_descriptionScrollLine : self->m_bodyScrollLine;
            const int page = description ? self->m_descriptionScrollPage : self->m_bodyScrollPage;
            int position = description ? self->m_descriptionScroll : self->m_bodyScroll;
            switch(LOWORD(wParam)) {
            case SB_LINEUP: position -= line; break;
            case SB_LINEDOWN: position += line; break;
            case SB_PAGEUP: position -= page; break;
            case SB_PAGEDOWN: position += page; break;
            case SB_TOP: position = 0; break;
            case SB_BOTTOM: position = description ? self->m_descriptionScrollLimit : self->m_bodyScrollLimit; break;
            case SB_THUMBTRACK:
            case SB_THUMBPOSITION: position = HIWORD(wParam); break;
            }
            self->ScrollPreviewTo(position, description);
            return 0;
        }
        if(message == WM_MOUSEMOVE) {
            POINT point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            const auto parts = self->PartsAtPoint(window, point);
            const int part = PreviewHitTest(point, parts);
            const int sourceColor = part >= 0 ? parts[part].sourceColor : -1;
            const int hoverKey = !paintedPreview && part >= 0 ? parts[part].role : part;
            if(hoverKey != self->m_hoverPart || sourceColor != self->m_hoverSourceColor || window != self->m_hoverWindow) {
                self->ClearPreviewHover();
                self->m_hoverPart = hoverKey;
                self->m_hoverSourceColor = sourceColor;
                if(part >= 0) {
                    self->m_hoverWindow = window;
                    self->m_previewHoverStarted = ::GetTickCount64();
                    ::SetTimer(window, kPreviewHoverTimer, kPreviewHoverDelay, NULL);
                }
                if(paintedPreview) self->InvalidatePreviewPart(part);
            }
            TRACKMOUSEEVENT track = { sizeof(track), TME_LEAVE, window, 0 }; ::TrackMouseEvent(&track);
            return 0;
        }
        if(message == WM_TIMER && wParam == kPreviewHoverTimer) {
            if(self->m_hoverWindow != window) {
                ::KillTimer(window, kPreviewHoverTimer);
                return 0;
            }
            if(::GetTickCount64() - self->m_previewHoverStarted < kPreviewHoverDelay) return 0;
            ::KillTimer(window, kPreviewHoverTimer);
            POINT screen = {};
            if(::GetActiveWindow() == self->m_hWnd && ::GetCursorPos(&screen) && ::WindowFromPoint(screen) == window) {
                POINT point = screen;
                ::ScreenToClient(window, &point);
                const auto parts = self->PartsAtPoint(window, point);
                const int part = PreviewHitTest(point, parts);
                if(part >= 0 && (paintedPreview ? part : parts[part].role) == self->m_hoverPart &&
                    parts[part].sourceColor == self->m_hoverSourceColor) self->ShowPreviewTip(screen, parts[part]);
            }
            return 0;
        }
        if(message == WM_MOUSELEAVE || message == WM_MOUSEWHEEL || message == WM_MOUSEHWHEEL ||
            message == WM_RBUTTONDOWN || message == WM_MBUTTONDOWN || message == WM_CANCELMODE)
            self->ClearPreviewHover();
        if(message == WM_RBUTTONUP) {
            self->ClearPreviewHover();
            POINT screen = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ::ClientToScreen(window, &screen);
            self->ShowPreviewRoleMenu(screen, window);
            return 0;
        }
        if(message == WM_LBUTTONDOWN) {
            POINT point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            self->ClearPreviewHover();
            if(!paintedPreview) {
                const auto& editor = self->m_xmlSample.Editor();
                const auto foldMargin = editor.Send(SCI_GETMARGINWIDTHN, 0) + editor.Send(SCI_GETMARGINWIDTHN, 1);
                if(point.x >= foldMargin && point.x < foldMargin + editor.Send(SCI_GETMARGINWIDTHN, 2))
                    return ::DefSubclassProc(window, message, wParam, lParam);
            }
            const auto parts = self->PartsAtPoint(window, point);
            const int part = PreviewHitTest(point, parts);
            if(part >= 0) {
                if(paintedPreview) self->m_selectedPart = part;
                ::SendMessageW(self->m_hWnd, kPreviewSelect, parts[part].role, self->PreviewRoleGroup());
            }
            return 0;
        }
        if(message == WM_NCDESTROY) ::RemoveWindowSubclass(window, PreviewProc, 1);
        return ::DefSubclassProc(window, message, wParam, lParam);
    }
