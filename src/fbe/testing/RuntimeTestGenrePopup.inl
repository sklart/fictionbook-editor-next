if (IsFbeTestScenario(L"genre-popup-runtime")) {
    struct PopupDriver {
        CString wantedGroup;
        CString wantedLabel;
        bool rendered = false;

        static LRESULT CALLBACK Inspect(HWND window, UINT message, WPARAM wparam, LPARAM lparam,
                                        UINT_PTR, DWORD_PTR data)
        {
            auto& driver = *reinterpret_cast<PopupDriver*>(data);
            if ((message == WM_INITMENU || message == WM_INITMENUPOPUP) && !driver.rendered) {
                const auto menu = reinterpret_cast<HMENU>(wparam);
                for (int group = 0; group < ::GetMenuItemCount(menu); ++group) {
                    const HMENU child = ::GetSubMenu(menu, group);
                    wchar_t caption[256] = {};
                    if (!child || !::GetMenuStringW(menu, group, caption, _countof(caption), MF_BYPOSITION)
                            || driver.wantedGroup != caption)
                        continue;
                    for (int item = 0; item < ::GetMenuItemCount(child); ++item) {
                        if (::GetMenuStringW(child, item, caption, _countof(caption), MF_BYPOSITION)
                                && driver.wantedLabel == caption) {
                            driver.rendered = true;
                            break;
                        }
                    }
                }
            }
            return ::DefSubclassProc(window, message, wparam, lparam);
        }

        static void CALLBACK Dismiss(HWND, UINT, UINT_PTR, DWORD) { ::EndMenu(); }
    };

    const auto variable = [](const wchar_t* name) {
        wchar_t value[MAX_PATH] = {};
        const DWORD length = ::GetEnvironmentVariableW(name, value, _countof(value));
        return length && length < _countof(value) ? CString(value) : CString();
    };
    ShowView(DESC);
    MSHTML::IHTMLDocument3Ptr document(m_doc->m_body.Document());
    MSHTML::IHTMLElement2Ptr field(document ? document->getElementById(L"tiGenre") : nullptr);
    MSHTML::IHTMLElementCollectionPtr buttons(field ? field->getElementsByTagName(L"button") : nullptr);
    MSHTML::IHTMLElementPtr button(buttons && buttons->length >= 3
        ? buttons->item(_variant_t(2L), _variant_t()) : nullptr);
    MSHTML::IHTMLElementCollectionPtr inputs(field ? field->getElementsByTagName(L"input") : nullptr);
    MSHTML::IHTMLInputTextElementPtr genre(inputs && inputs->length > 0
        ? inputs->item(_variant_t(0L), _variant_t()) : nullptr);
    const CString expected = variable(L"FBE_TEST_GENRE_ID");
    const CString original = variable(L"FBE_TEST_GENRE_BEFORE");
    const CString savePath = variable(L"FBE_TEST_GENRE_SAVE");
    const auto snapshot = [&]() {
        const auto xml = m_doc->CreateDOMForAnalysis();
        const MSXML2::IXMLDOMNodePtr node(xml ? xml->selectSingleNode(L"/fb:FictionBook/fb:description/fb:title-info/fb:genre") : nullptr);
        return node ? CString(static_cast<LPCWSTR>(node->text)) : CString();
    };
    const bool before = snapshot() == original;
    ::SetActiveWindow(m_hWnd);
    constexpr UINT_PTR driverId = 0x47454E52;
    PopupDriver driver{variable(L"FBE_TEST_GENRE_GROUP"), variable(L"FBE_TEST_GENRE_LABEL")};
    const bool observed = button && ::SetWindowSubclass(m_hWnd, PopupDriver::Inspect, driverId,
                                                        reinterpret_cast<DWORD_PTR>(&driver)) != FALSE;
    const UINT_PTR timer = observed ? ::SetTimer(m_hWnd, driverId, 100, PopupDriver::Dismiss) : 0;
    const HRESULT click = timer ? button->raw_click() : E_FAIL;
    if (timer) ::KillTimer(m_hWnd, timer);
    if (observed) ::RemoveWindowSubclass(m_hWnd, PopupDriver::Inspect, driverId);
    const bool cancelled = SUCCEEDED(click) && snapshot() == original;

    // Model the Description control's value after GetGenre assigns its returned ID.
    // Native popup selection itself requires a separate interactive desktop test.
    const bool assigned = genre && !expected.IsEmpty() && SUCCEEDED(genre->put_value(_bstr_t(expected.GetString())));
    const bool saved = assigned && snapshot() == expected && !savePath.IsEmpty() && m_doc->Save(savePath);
    const bool passed = before && driver.rendered && cancelled && saved;
    CStringA report;
    report.Format("initial-id=%d\npopup-label=%d\ncancel-preserved-id=%d\ncontrol-id-saved=%d\nresult=%s\n", before,
                  driver.rendered, cancelled, saved, passed ? "PASS" : "FAIL");
    DWORD written = 0;
    output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
    output.Close();
    ::PostQuitMessage(passed && written == static_cast<DWORD>(report.GetLength()) ? 0 : 1);
    return 0;
}
