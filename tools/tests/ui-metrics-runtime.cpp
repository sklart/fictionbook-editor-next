#include "stdafx.h"
#include "UiMetrics.h"
#include <cstdio>

int wmain()
{
    bool passed = true;
    const auto check = [&](const char* name, bool ok) {
        std::printf("%s=%d\n", name, ok);
        passed = passed && ok;
    };

    const HANDLE process = ::GetCurrentProcess();
    const DWORD initialGdi = ::GetGuiResources(process, GR_GDIOBJECTS);
    const DWORD initialUser = ::GetGuiResources(process, GR_USEROBJECTS);
    UiMetrics::UpdateForWindow(nullptr);
    const HFONT dialog = UiMetrics::DialogFont();
    const HFONT menu = UiMetrics::MenuFont();
    LOGFONTW oldDialog = {}, oldMenu = {};
    check("initial_fonts", ::GetObjectW(dialog, sizeof(oldDialog), &oldDialog) == sizeof(oldDialog) &&
        ::GetObjectW(menu, sizeof(oldMenu), &oldMenu) == sizeof(oldMenu));

    const DWORD warmGdi = ::GetGuiResources(process, GR_GDIOBJECTS);
    bool stable = true;
    for(int cycle = 0; cycle < 100; ++cycle) {
        UiMetrics::InvalidateSystemFonts();
        UiMetrics::UpdateForWindow(nullptr);
        stable = stable && UiMetrics::DialogFont() == dialog && UiMetrics::MenuFont() == menu;
    }
    check("repeated_settings_refresh", stable && ::GetGuiResources(process, GR_GDIOBJECTS) == warmGdi);
    check("borrowed_font_lifetime", ::GetObjectW(dialog, sizeof(oldDialog), &oldDialog) == sizeof(oldDialog) &&
        ::GetObjectW(menu, sizeof(oldMenu), &oldMenu) == sizeof(oldMenu));

    for(const UINT dpi : {96U, 120U, 144U, 168U, 192U}) {
        HFONT owned = UiMetrics::CreateDialogFontForDpi(dpi);
        LOGFONTW description = {};
        check("owned_dpi_font", owned && ::GetObjectW(owned, sizeof(description), &description) == sizeof(description) &&
            description.lfHeight != 0 && description.lfFaceName[0] != 0);
        if(owned) ::DeleteObject(owned);
        for(const int logical : {16, 20, 24, 32})
            check("toolbar_button_geometry", UiMetrics::ToolbarButtonSize(logical, dpi) == ::MulDiv(logical + 7, dpi, 96));
    }
    UiMetrics::Shutdown();
    check("shutdown_gdi_user", ::GetGuiResources(process, GR_GDIOBJECTS) == initialGdi &&
        ::GetGuiResources(process, GR_USEROBJECTS) == initialUser);
    return passed ? 0 : 1;
}
