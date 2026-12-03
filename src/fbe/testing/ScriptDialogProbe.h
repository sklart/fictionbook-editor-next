#pragma once

namespace ScriptDialogProbe {
inline HWND FindDialog(DWORD editorThread, LPCWSTR caption, HWND owner = nullptr)
{
    struct Probe { LPCWSTR caption; HWND owner; HWND found = nullptr; } probe{caption, owner};
    ::EnumThreadWindows(editorThread, [](HWND window, LPARAM data) -> BOOL {
        auto& probe = *reinterpret_cast<Probe*>(data);
        if (!::IsWindowVisible(window) || (probe.owner && ::GetWindow(window, GW_OWNER) != probe.owner)) return TRUE;
        wchar_t type[16] = {};
        if (!::GetClassNameW(window, type, _countof(type)) || wcscmp(type, L"#32770") != 0) return TRUE;
        if (probe.caption) {
            wchar_t title[100] = {};
            DWORD_PTR length = 0;
            if (!::SendMessageTimeoutW(window, WM_GETTEXT, _countof(title), reinterpret_cast<LPARAM>(title),
                SMTO_ABORTIFHUNG | SMTO_BLOCK, 200, &length) || wcscmp(title, probe.caption) != 0) return TRUE;
        }
        probe.found = window;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&probe));
    return probe.found;
}

inline bool Capture(HWND window, const CString& file)
{
    CImage image;
    RECT rect = {};
    if (!::GetWindowRect(window, &rect) || !image.Create(rect.right - rect.left, rect.bottom - rect.top, 24)) return false;
    const HDC dc = image.GetDC();
    const bool painted = dc && ::PrintWindow(window, dc, 0) != FALSE;
    if (dc) image.ReleaseDC();
    return painted && SUCCEEDED(image.Save(file, Gdiplus::ImageFormatPNG));
}

inline bool CaptureFollowup(HWND window, LPCWSTR name)
{
    wchar_t directory[MAX_PATH] = {};
    const DWORD length = ::GetEnvironmentVariableW(L"FBE_NEXT_FOLLOWUP_CAPTURE_DIR", directory, _countof(directory));
    if (!length) return true;
    return length < _countof(directory) && Capture(window, CString(directory) + L"\\" + name);
}

inline bool NavigateFromDefault(HWND window, DWORD editorThread)
{
    const HWND button = ::GetDlgItem(window, IDOK);
    if (!button) return false;
    ::SendMessageW(window, WM_NEXTDLGCTL, reinterpret_cast<WPARAM>(button), TRUE);
    ::SendMessageW(window, WM_NEXTDLGCTL, 0, FALSE);
    GUITHREADINFO state = {sizeof(state)};
    return ::GetGUIThreadInfo(editorThread, &state) && state.hwndFocus != button &&
        state.hwndFocus && ::IsChild(window, state.hwndFocus);
}

inline bool FindReportText(HWND window)
{
    const HWND search = ::GetDlgItem(window, 5813);
    HWND edit = ::FindWindowExW(window, nullptr, L"Edit", nullptr);
    if (edit == search) edit = ::FindWindowExW(window, edit, L"Edit", nullptr);
    if (!search || !edit) return false;
    const wchar_t value[] = L"Строка 2";
    ::SendMessageW(search, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(value));
    ::SendMessageW(window, WM_COMMAND, MAKEWPARAM(5812, BN_CLICKED), 0);
    DWORD start = 0, end = 0;
    ::SendMessageW(edit, EM_GETSEL, reinterpret_cast<WPARAM>(&start), reinterpret_cast<LPARAM>(&end));
    return start > 0 && end - start == _countof(value) - 1;
}

inline bool TogglePreviewFold(HWND window)
{
    const HWND edit = ::FindWindowExW(window, nullptr, L"RICHEDIT50W", nullptr);
    const HWND toggle = ::GetDlgItem(window, 5814);
    if (!edit || !toggle) return false;
    const auto collapsed = ::GetWindowTextLengthW(edit);
    ::SendMessageW(toggle, BM_CLICK, 0, 0);
    const auto expanded = ::GetWindowTextLengthW(edit);
    ::SendMessageW(toggle, BM_CLICK, 0, 0);
    return collapsed > 0 && expanded > collapsed && ::GetWindowTextLengthW(edit) == collapsed;
}

inline bool ResizeAndCapture(HWND window, UINT dpi, const CString& file)
{
    MONITORINFO area = {sizeof(area)};
    if (!::GetMonitorInfoW(::MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &area)) return false;
    const int width = (std::min)(area.rcWork.right - area.rcWork.left,
        static_cast<LONG>(::MulDiv(640, static_cast<int>(dpi), 96)));
    const int height = (std::min)(area.rcWork.bottom - area.rcWork.top,
        static_cast<LONG>(::MulDiv(450, static_cast<int>(dpi), 96)));
    RECT rect{area.rcWork.left, area.rcWork.top, area.rcWork.left + width, area.rcWork.top + height};
    ::SendMessageW(window, WM_DPICHANGED, MAKEWPARAM(dpi, dpi), reinterpret_cast<LPARAM>(&rect));
    ::RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    RECT actual = {};
    return ::GetWindowRect(window, &actual) && EqualRect(&rect, &actual) && Capture(window, file);
}

inline bool SaveThroughDialog(HWND report, DWORD editorThread, const CString& path)
{
    constexpr UINT saveReport = 5811;
    ::PostMessageW(report, WM_COMMAND, MAKEWPARAM(saveReport, BN_CLICKED), 0);
    HWND fileDialog = nullptr;
    const auto deadline = ::GetTickCount64() + 5000;
    while (!fileDialog && ::GetTickCount64() < deadline) {
        fileDialog = FindDialog(editorThread, nullptr, report);
        if (!fileDialog) ::Sleep(20);
    }
    if (!fileDialog) return false;
    struct Edit { HWND window = nullptr; LONG lowest = LONG_MIN; } edit;
    ::EnumChildWindows(fileDialog, [](HWND child, LPARAM data) -> BOOL {
        auto& edit = *reinterpret_cast<Edit*>(data);
        wchar_t name[24] = {};
        RECT area = {};
        if (::IsWindowVisible(child) && ::GetClassNameW(child, name, _countof(name)) && wcscmp(name, L"Edit") == 0 &&
            ::GetWindowRect(child, &area) && area.top > edit.lowest) {
            edit.window = child;
            edit.lowest = area.top;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&edit));
    if (edit.window) {
        ::SendMessageW(edit.window, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(path.GetString()));
        ::PostMessageW(fileDialog, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), reinterpret_cast<LPARAM>(::GetDlgItem(fileDialog, IDOK)));
        const auto written = ::GetTickCount64() + 5000;
        while (::GetTickCount64() < written) {
            if (::GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) return true;
            if (!::IsWindow(fileDialog) && !::IsWindowEnabled(report)) break;
            ::Sleep(20);
        }
    }
    if (::IsWindow(fileDialog)) ::PostMessageW(fileDialog, WM_COMMAND, MAKEWPARAM(IDCANCEL, BN_CLICKED), 0);
    return false;
}

}
