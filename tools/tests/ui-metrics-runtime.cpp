#include "stdafx.h"
#include "UiMetrics.h"
#include <cstdio>

int wmain(int argc, wchar_t** argv)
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

    // This opt-in test changes non-persisted Windows session settings. Run it
    // only in the isolated acceptance VM, never on a developer's live desktop.
    if(argc == 2 && wcscmp(argv[1], L"--change-system-fonts") == 0) {
        NONCLIENTMETRICSW original = {};
        original.cbSize = sizeof(original);
        const bool read = ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(original), &original, 0) != FALSE;
        check("read_system_fonts", read);
        if(read) {
            struct RestoreOnExit {
                NONCLIENTMETRICSW original;
                bool active = true;
                ~RestoreOnExit() { if(active) ::SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(original), &original, 0); }
            } restore{original};
            NONCLIENTMETRICSW changed = original;
            changed.lfMessageFont.lfWeight = original.lfMessageFont.lfWeight == FW_BOLD ? FW_NORMAL : FW_BOLD;
            changed.lfMenuFont.lfWeight = original.lfMenuFont.lfWeight == FW_BOLD ? FW_NORMAL : FW_BOLD;
            const bool applied = ::SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(changed), &changed, 0) != FALSE;
            check("set_session_fonts", applied);
            if(applied) {
                NONCLIENTMETRICSW actual = {};
                actual.cbSize = sizeof(actual);
                check("changed_system_parameters", ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(actual), &actual, 0) &&
                    actual.lfMessageFont.lfWeight == changed.lfMessageFont.lfWeight &&
                    actual.lfMenuFont.lfWeight == changed.lfMenuFont.lfWeight);
                UiMetrics::InvalidateSystemFonts();
                UiMetrics::UpdateForWindow(nullptr);
                HFONT changedDialog = UiMetrics::DialogFont(), changedMenu = UiMetrics::MenuFont();
                LOGFONTW dialogDescription = {}, menuDescription = {}, borrowed = {};
                const bool newFonts = changedDialog != dialog && changedMenu != menu &&
                    ::GetObjectW(changedDialog, sizeof(dialogDescription), &dialogDescription) == sizeof(dialogDescription) &&
                    ::GetObjectW(changedMenu, sizeof(menuDescription), &menuDescription) == sizeof(menuDescription) &&
                    dialogDescription.lfWeight == changed.lfMessageFont.lfWeight &&
                    menuDescription.lfWeight == changed.lfMenuFont.lfWeight;
                check("changed_system_fonts", newFonts);
                check("old_fonts_still_alive", ::GetObjectW(dialog, sizeof(borrowed), &borrowed) == sizeof(borrowed) &&
                    borrowed.lfWeight == oldDialog.lfWeight && ::GetObjectW(menu, sizeof(borrowed), &borrowed) == sizeof(borrowed) &&
                    borrowed.lfWeight == oldMenu.lfWeight);
            }
            const bool restored = ::SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(original), &original, 0) != FALSE;
            restore.active = !restored;
            check("restore_session_fonts", restored);
            NONCLIENTMETRICSW restoredMetrics = {};
            restoredMetrics.cbSize = sizeof(restoredMetrics);
            check("restored_system_parameters", ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(restoredMetrics), &restoredMetrics, 0) &&
                restoredMetrics.lfMessageFont.lfWeight == original.lfMessageFont.lfWeight &&
                restoredMetrics.lfMenuFont.lfWeight == original.lfMenuFont.lfWeight);
            UiMetrics::InvalidateSystemFonts();
            UiMetrics::UpdateForWindow(nullptr);
            check("restored_font_handles", UiMetrics::DialogFont() == dialog && UiMetrics::MenuFont() == menu);
        }
    }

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
