#pragma once

#include "WindowDpi.h"
#include <commctrl.h>

#pragma comment(lib, "comctl32.lib")

namespace FbeWin32
{
class WindowIcons
{
public:
    WindowIcons() = default;
    WindowIcons(const WindowIcons&) = delete;
    WindowIcons& operator=(const WindowIcons&) = delete;
    ~WindowIcons()
    {
        if(m_window) {
            ::RemoveWindowSubclass(m_window, WindowProc, SubclassId());
            if(m_small) Send(ICON_SMALL, m_previousSmall);
            if(m_large) Send(ICON_BIG, m_previousLarge);
        }
        if(m_small) ::DestroyIcon(m_small);
        if(m_large) ::DestroyIcon(m_large);
    }

    bool Attach(HWND window, HINSTANCE module, UINT resource)
    {
        if(!window || m_window || !::SetWindowSubclass(window, WindowProc, SubclassId(),
            reinterpret_cast<DWORD_PTR>(this))) return false;
        m_window = window;
        m_module = module;
        m_resource = resource;
        Update(WindowDpi(window));
        return true;
    }

private:
    HWND m_window = nullptr;
    HINSTANCE m_module = nullptr;
    UINT m_resource = 0;
    HICON m_small = nullptr, m_large = nullptr;
    HICON m_previousSmall = nullptr, m_previousLarge = nullptr;

    UINT_PTR SubclassId() const { return reinterpret_cast<UINT_PTR>(this); }

    HICON Send(WPARAM kind, HICON icon) const
    {
        return reinterpret_cast<HICON>(::SendMessageW(m_window, WM_SETICON, kind, reinterpret_cast<LPARAM>(icon)));
    }

    void Load(WPARAM kind, int size, HICON& current, HICON& previous)
    {
        const auto icon = static_cast<HICON>(::LoadImageW(m_module, MAKEINTRESOURCEW(m_resource),
            IMAGE_ICON, size, size, LR_DEFAULTCOLOR));
        if(!icon) return;
        const HICON old = Send(kind, icon);
        if(current) ::DestroyIcon(current);
        else previous = old;
        current = icon;
    }

    void Update(UINT dpi)
    {
        Load(ICON_SMALL, ::MulDiv(16, dpi, 96), m_small, m_previousSmall);
        Load(ICON_BIG, ::MulDiv(32, dpi, 96), m_large, m_previousLarge);
    }

    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
        UINT_PTR subclass, DWORD_PTR data)
    {
        auto& self = *reinterpret_cast<WindowIcons*>(data);
        if(message == WM_DPICHANGED) self.Update(LOWORD(wParam));
        if(message == WM_NCDESTROY) {
            self.m_window = nullptr;
            ::RemoveWindowSubclass(window, WindowProc, subclass);
        }
        return ::DefSubclassProc(window, message, wParam, lParam);
    }
};
}
