#pragma once

#include <windows.h>
#include <algorithm>
#include <vector>

namespace FbeWin32
{
struct DialogFitScale
{
    int numerator = 1;
    int denominator = 1;

    int Apply(int value) const
    {
        return ::MulDiv(value, numerator, denominator);
    }
};

// Reserve the non-client area before fitting the client coordinates and
// fonts. Use a single scale so control proportions and text remain consistent.
inline DialogFitScale CalculateDialogFit(int clientWidth, int clientHeight,
    int availableWidth, int availableHeight)
{
    if (clientWidth <= 0 || clientHeight <= 0 || availableWidth <= 0 || availableHeight <= 0)
        return {};
    DialogFitScale scale;
    if (availableWidth < clientWidth)
        scale = {availableWidth, clientWidth};
    if (availableHeight < clientHeight &&
        static_cast<long long>(availableHeight) * scale.denominator <
        static_cast<long long>(clientHeight) * scale.numerator)
        scale = {availableHeight, clientHeight};
    return scale;
}

class DialogWorkAreaFit
{
public:
    DialogWorkAreaFit() = default;
    DialogWorkAreaFit(const DialogWorkAreaFit&) = delete;
    DialogWorkAreaFit& operator=(const DialogWorkAreaFit&) = delete;
    ~DialogWorkAreaFit()
    {
        for (const auto& font : m_fonts)
            ::DeleteObject(font.scaled);
    }

    int ScaleMetric(int value) const { return m_scale.Apply(value); }

    // Call before establishing the dialog's minimum size or resize anchors.
    // The fitted fonts belong to this dialog and outlive its child controls.
    bool Fit(HWND dialog, SIZE templateClient = {})
    {
        RECT outer{}, client{};
        MONITORINFO monitor{sizeof(monitor)};
        const HWND owner = ::GetWindow(dialog, GW_OWNER);
        if (!::GetWindowRect(dialog, &outer) || !::GetClientRect(dialog, &client) ||
            !::GetMonitorInfoW(::MonitorFromWindow(owner ? owner : dialog,
                MONITOR_DEFAULTTONEAREST), &monitor))
            return false;
        return Fit(dialog, outer, client, monitor.rcWork, templateClient);
    }

    // Also accepts an explicit work area for the native geometry regression test.
    bool Fit(HWND dialog, const RECT& outer, const RECT& client, const RECT& work,
        SIZE templateClient = {})
    {
        if (!m_fonts.empty())
            return false;
        const int frameWidth = outer.right - outer.left - client.right;
        const int frameHeight = outer.bottom - outer.top - client.bottom;
        const int workWidth = work.right - work.left, workHeight = work.bottom - work.top;
        // Win7 can cap the initial client rectangle without moving the
        // controls created from the dialog template.
        const int layoutWidth = (std::max)(client.right, templateClient.cx);
        const int layoutHeight = (std::max)(client.bottom, templateClient.cy);
        m_scale = CalculateDialogFit(layoutWidth, layoutHeight, workWidth - frameWidth, workHeight - frameHeight);
        const int width = m_scale.Apply(layoutWidth) + frameWidth;
        const int height = m_scale.Apply(layoutHeight) + frameHeight;
        if (m_scale.numerator == m_scale.denominator)
        {
            if (width > workWidth || height > workHeight)
                return false;
            const int x = (std::max)(work.left, (std::min)(outer.left, work.right - width));
            const int y = (std::max)(work.top, (std::min)(outer.top, work.bottom - height));
            const bool resize = width != outer.right - outer.left || height != outer.bottom - outer.top;
            if (resize || x != outer.left || y != outer.top)
                return ::SetWindowPos(dialog, nullptr, x, y, width, height,
                    SWP_NOZORDER | SWP_NOACTIVATE | (resize ? 0 : SWP_NOSIZE)) != FALSE;
            return true;
        }

        // Capture every direct child before moving the dialog. Preparing the
        // fonts first also avoids leaving half the controls scaled on failure.
        struct Child { HWND window; RECT rect; HFONT font; };
        std::vector<Child> children;
        for (HWND child = ::GetWindow(dialog, GW_CHILD); child; child = ::GetWindow(child, GW_HWNDNEXT))
        {
            RECT rect{};
            if (!::GetWindowRect(child, &rect))
            {
                ClearPreparedFonts();
                m_scale = {};
                return false;
            }
            ::MapWindowPoints(HWND_DESKTOP, dialog, reinterpret_cast<POINT*>(&rect), 2);
            const auto font = reinterpret_cast<HFONT>(::SendMessageW(child, WM_GETFONT, 0, 0));
            if (font && !ScaledFont(font))
            {
                ClearPreparedFonts();
                m_scale = {};
                return false;
            }
            children.push_back({child, rect, font});
        }
        const int x = work.left + (workWidth - width) / 2;
        const int y = work.top + (workHeight - height) / 2;
        RECT actual{};
        if (!::SetWindowPos(dialog, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE) ||
            !::GetWindowRect(dialog, &actual) || actual.right - actual.left != width || actual.bottom - actual.top != height)
        {
            // Some dialogs impose a minimum/maximum track size even on a
            // programmatic move. Do not shrink their controls in isolation.
            ::SetWindowPos(dialog, nullptr, outer.left, outer.top, outer.right - outer.left,
                outer.bottom - outer.top, SWP_NOZORDER | SWP_NOACTIVATE);
            ClearPreparedFonts();
            m_scale = {};
            return false;
        }
        for (const auto& child : children)
        {
            if (child.font)
                ::SendMessageW(child.window, WM_SETFONT, reinterpret_cast<WPARAM>(ScaledFont(child.font)), FALSE);
            const int left = m_scale.Apply(child.rect.left), top = m_scale.Apply(child.rect.top);
            ::SetWindowPos(child.window, nullptr, left, top,
                (std::max)(1, m_scale.Apply(child.rect.right) - left),
                (std::max)(1, m_scale.Apply(child.rect.bottom) - top),
                SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return true;
    }

private:
    struct ScaledFontEntry { HFONT original; HFONT scaled; };
    std::vector<ScaledFontEntry> m_fonts;
    DialogFitScale m_scale;

    HFONT ScaledFont(HFONT original)
    {
        for (const auto& font : m_fonts)
            if (font.original == original)
                return font.scaled;
        LOGFONTW spec{};
        if (::GetObjectW(original, sizeof(spec), &spec) != static_cast<int>(sizeof(spec)))
            return nullptr;
        spec.lfHeight = m_scale.Apply(spec.lfHeight);
        spec.lfWidth = m_scale.Apply(spec.lfWidth);
        if (!spec.lfHeight)
            spec.lfHeight = -1;
        HFONT scaled = ::CreateFontIndirectW(&spec);
        if (scaled)
            m_fonts.push_back({original, scaled});
        return scaled;
    }

    void ClearPreparedFonts()
    {
        for (const auto& font : m_fonts)
            ::DeleteObject(font.scaled);
        m_fonts.clear();
    }
};
}
