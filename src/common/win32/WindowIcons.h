#pragma once

#include "WindowDpi.h"
#include <commctrl.h>

#pragma comment(lib, "comctl32.lib")

namespace FbeWin32
{
class WindowIcons
{
public:
    using Loader = HICON (*)(const void*, int);

    WindowIcons() = default;
    WindowIcons(const WindowIcons&) = delete;
    WindowIcons& operator=(const WindowIcons&) = delete;
    ~WindowIcons()
    {
        if(m_window) {
            ::RemoveWindowSubclass(m_window, WindowProc, SubclassId());
            ::RemovePropW(m_window, Property());
            if(m_small) Send(ICON_SMALL, m_previousSmall);
            if(m_large) Send(ICON_BIG, m_previousLarge);
            if(m_modalFrameRemoved)
                SetModalFrame(true);
        }
        ReleaseIcons();
    }

    bool Attach(HWND window, HINSTANCE module, UINT resource)
    {
        if(m_window) return false;
        m_module = module;
        m_resource = resource;
        return Attach(window, this, LoadResource);
    }

    bool Attach(HWND window, const void* context, Loader loader)
    {
        if(!window || !loader || m_window || ::GetPropW(window, Property()) ||
            !::SetWindowSubclass(window, WindowProc, SubclassId(), reinterpret_cast<DWORD_PTR>(this))) return false;
        if(!::SetPropW(window, Property(), this)) {
            ::RemoveWindowSubclass(window, WindowProc, SubclassId());
            return false;
        }
        m_window = window;
        m_context = context;
        m_loader = loader;
        Update(WindowDpi(window));
        if(m_small && (::GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_DLGMODALFRAME))
            m_modalFrameRemoved = SetModalFrame(false);
        return true;
    }

private:
    HWND m_window = nullptr;
    HINSTANCE m_module = nullptr;
    UINT m_resource = 0;
    const void* m_context = nullptr;
    Loader m_loader = nullptr;
    HICON m_small = nullptr, m_large = nullptr;
    HICON m_previousSmall = nullptr, m_previousLarge = nullptr;
    bool m_modalFrameRemoved = false;
    UINT m_dpi = 0;

    static LPCWSTR Property() { return L"FBE.WindowIcons"; }
    UINT_PTR SubclassId() const { return reinterpret_cast<UINT_PTR>(this); }

    void ReleaseIcons()
    {
        if(m_small) ::DestroyIcon(m_small);
        if(m_large) ::DestroyIcon(m_large);
        m_small = m_large = m_previousSmall = m_previousLarge = nullptr;
        m_modalFrameRemoved = false;
        m_dpi = 0;
    }

    static HICON LoadResource(const void* context, int size)
    {
        const auto& self = *static_cast<const WindowIcons*>(context);
        return static_cast<HICON>(::LoadImageW(self.m_module, MAKEINTRESOURCEW(self.m_resource),
            IMAGE_ICON, size, size, LR_DEFAULTCOLOR));
    }

    bool SetModalFrame(bool enabled)
    {
        const LONG_PTR style = ::GetWindowLongPtrW(m_window, GWL_EXSTYLE);
        const LONG_PTR updated = enabled ? style | WS_EX_DLGMODALFRAME : style & ~static_cast<LONG_PTR>(WS_EX_DLGMODALFRAME);
        if(updated == style) return true;
        ::SetLastError(ERROR_SUCCESS);
        if(!::SetWindowLongPtrW(m_window, GWL_EXSTYLE, updated) && ::GetLastError() != ERROR_SUCCESS)
            return false;
        // Keep the dialog template and all other styles. Windows suppresses
        // the caption icon whenever the modal-frame extended style is set.
        ::SetWindowPos(m_window, nullptr, 0, 0, 0, 0,
            SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
        return true;
    }

    HICON Send(WPARAM kind, HICON icon) const
    {
        return reinterpret_cast<HICON>(::SendMessageW(m_window, WM_SETICON, kind, reinterpret_cast<LPARAM>(icon)));
    }

    void Load(WPARAM kind, int size, HICON& current, HICON& previous)
    {
        const HICON icon = m_loader(m_context, size);
        if(!icon) return;
        const HICON old = Send(kind, icon);
        if(current) ::DestroyIcon(current);
        else previous = old;
        current = icon;
    }

    void Update(UINT dpi)
    {
        if(!dpi || dpi == m_dpi) return;
        Load(ICON_SMALL, ::MulDiv(16, dpi, 96), m_small, m_previousSmall);
        Load(ICON_BIG, ::MulDiv(32, dpi, 96), m_large, m_previousLarge);
        m_dpi = dpi;
    }

    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
        UINT_PTR subclass, DWORD_PTR data)
    {
        auto& self = *reinterpret_cast<WindowIcons*>(data);
        // WM_DPICHANGED is hidden by the Windows 7 SDK target macro, but can be delivered by modern Windows.
        constexpr UINT dpiChangedMessage = 0x02E0;
        if(message == dpiChangedMessage) self.Update(LOWORD(wParam));
        if(message == WM_NCDESTROY) {
            self.m_window = nullptr;
            ::RemovePropW(window, Property());
            ::RemoveWindowSubclass(window, WindowProc, subclass);
            const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam);
            self.ReleaseIcons();
            return result;
        }
        return ::DefSubclassProc(window, message, wParam, lParam);
    }
};
}
