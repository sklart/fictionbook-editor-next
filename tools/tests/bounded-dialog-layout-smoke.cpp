#include "common/win32/DialogWorkAreaFit.h"
#include <cstdio>
#include <commctrl.h>

namespace
{
struct FixedSize { int width, height; bool enabled = true; };
LRESULT CALLBACK FixedSizeProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
    UINT_PTR, DWORD_PTR data)
{
    const auto& fixed = *reinterpret_cast<FixedSize*>(data);
    if (message == WM_GETMINMAXINFO && fixed.enabled)
    {
        auto& limits = *reinterpret_cast<MINMAXINFO*>(lParam);
        limits.ptMinTrackSize = {fixed.width, fixed.height};
        limits.ptMaxTrackSize = limits.ptMinTrackSize;
        return 0;
    }
    return ::DefSubclassProc(window, message, wParam, lParam);
}

bool ProbeFixedMinimum()
{
    HWND dialog = ::CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPEDWINDOW,
        15, 15, 1000, 700, nullptr, nullptr, ::GetModuleHandleW(nullptr), nullptr);
    if (!dialog) return false;
    RECT outer{}, client{};
    ::GetWindowRect(dialog, &outer);
    ::GetClientRect(dialog, &client);
    FixedSize fixed{static_cast<int>(outer.right - outer.left), static_cast<int>(outer.bottom - outer.top)};
    const RECT work{0, 0, 700, 500};
    FbeWin32::DialogWorkAreaFit fit;
    bool result = ::SetWindowSubclass(dialog, FixedSizeProc, 1, reinterpret_cast<DWORD_PTR>(&fixed)) != FALSE;
    if (result)
    {
        result = !fit.Fit(dialog, outer, client, work) && fit.ScaleMetric(100) == 100;
        fixed.enabled = false;
        result = fit.Fit(dialog, outer, client, work) && result;
        RECT bounds{};
        ::GetWindowRect(dialog, &bounds);
        result = result && bounds.right - bounds.left <= work.right && bounds.bottom - bounds.top <= work.bottom;
        ::RemoveWindowSubclass(dialog, FixedSizeProc, 1);
    }
    ::DestroyWindow(dialog);
    std::printf("fixed track size released before fit=%s\n", result ? "PASS" : "FAIL");
    return result;
}

bool Probe(UINT dpi, int baseWidth, int baseHeight)
{
    const int width = ::MulDiv(baseWidth, dpi, 96);
    const int height = ::MulDiv(baseHeight, dpi, 96);
    HWND dialog = ::CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPEDWINDOW,
        15, 15, width, height, nullptr, nullptr, ::GetModuleHandleW(nullptr), nullptr);
    if (!dialog)
        return false;

    FbeWin32::DialogWorkAreaFit fit;
    RECT outer{}, client{};
    ::GetWindowRect(dialog, &outer);
    ::GetClientRect(dialog, &client);
    const RECT work{0, 0, 1920, 1080};
    const int margin = ::MulDiv(16, dpi, 96);
    HWND button = ::CreateWindowExW(0, L"BUTTON", L"Close", WS_CHILD,
        margin, margin, ::MulDiv(90, dpi, 96), ::MulDiv(25, dpi, 96),
        dialog, nullptr, ::GetModuleHandleW(nullptr), nullptr);
    HWND edit = ::CreateWindowExW(0, L"EDIT", L"Content", WS_CHILD,
        margin, margin * 4, client.right - margin * 2, client.bottom - margin * 5,
        dialog, nullptr, ::GetModuleHandleW(nullptr), nullptr);
    const int fontHeight = -::MulDiv(12, dpi, 96);
    HFONT font = ::CreateFontW(fontHeight, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
        DEFAULT_PITCH, L"Segoe UI");
    bool valid = button && edit && font;
    if (valid)
    {
        ::SendMessageW(button, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        ::SendMessageW(edit, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        valid = fit.Fit(dialog, outer, client, work);
        RECT bounds{}, inner{};
        ::GetWindowRect(dialog, &bounds);
        ::GetClientRect(dialog, &inner);
        valid = valid && bounds.left >= work.left && bounds.top >= work.top &&
            bounds.right <= work.right && bounds.bottom <= work.bottom;
        for (HWND child : {button, edit})
        {
            RECT rect{};
            ::GetWindowRect(child, &rect);
            ::MapWindowPoints(HWND_DESKTOP, dialog, reinterpret_cast<POINT*>(&rect), 2);
            const auto used = reinterpret_cast<HFONT>(::SendMessageW(child, WM_GETFONT, 0, 0));
            LOGFONTW spec{};
            valid = valid && rect.left >= 0 && rect.top >= 0 && rect.right <= inner.right &&
                rect.bottom <= inner.bottom && ::GetObjectW(used, sizeof(spec), &spec) == sizeof(spec) &&
                spec.lfHeight == fit.ScaleMetric(fontHeight);
        }
        std::printf("dpi=%u source=%dx%d fitted=%ldx%ld font=%d result=%s\n",
            dpi, width, height, bounds.right - bounds.left, bounds.bottom - bounds.top,
            fit.ScaleMetric(fontHeight), valid ? "PASS" : "FAIL");
    }
    ::DestroyWindow(dialog);
    if (font) ::DeleteObject(font);
    return valid;
}
}

int main()
{
    // Exercise the arithmetic independently of Windows' own top-level size caps.
    const auto fitWide = FbeWin32::CalculateDialogFit(2760, 1200, 1900, 1020);
    const auto fitTall = FbeWin32::CalculateDialogFit(2100, 1340, 1900, 1020);
    const auto unchanged = FbeWin32::CalculateDialogFit(1725, 750, 1900, 1020);
    bool valid = fitWide.Apply(2760) == 1900 && fitWide.Apply(1200) <= 1020 &&
        fitTall.Apply(1340) == 1020 && fitTall.Apply(2100) <= 1900 && unchanged.Apply(750) == 750;
    valid = ProbeFixedMinimum() && valid;
    for (UINT dpi : {96U, 168U, 240U, 384U})
    {
        valid = Probe(dpi, 690, 300) && valid; // About
        valid = Probe(dpi, 525, 335) && valid; // Validator
    }
    return valid ? 0 : 1;
}
