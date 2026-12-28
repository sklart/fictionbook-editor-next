#include "../../src/import-mobi/MobiOptionsDialog.h"
#include "../../src/import-mobi/MobiOptionsResource.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

using FbeMobi::BookKind;
using FbeMobi::ProbeStatus;

enum class Action { Confirm, Cancel, Protected };
Action action;
bool passed = false;
unsigned attempts = 0;

std::wstring Text(HWND window)
{
    wchar_t text[256]{};
    GetWindowTextW(window, text, _countof(text));
    return text;
}

void CALLBACK CheckDialog(HWND, UINT, UINT_PTR, DWORD)
{
    if (++attempts > 100)
        std::exit(3);
    const auto dialog = FindWindowW(L"#32770", L"Импорт Mobipocket и Kindle");
    if (!dialog)
        return;
    const auto cover = GetDlgItem(dialog, IDC_MOBI_COVER);
    const auto images = GetDlgItem(dialog, IDC_MOBI_IMAGES);
    const auto import = GetDlgItem(dialog, IDOK);
    const auto sections = GetDlgItem(dialog, IDC_MOBI_SECTIONS);
    const auto svg = GetDlgItem(dialog, IDC_MOBI_SVG);
    if (action == Action::Protected) {
        passed = !IsWindowEnabled(import) && !IsWindowEnabled(cover) && !IsWindowEnabled(sections) &&
            !IsWindowEnabled(svg) &&
            Text(GetDlgItem(dialog, IDC_MOBI_STATUS)) == L"Книга защищена.";
        SendMessageW(dialog, WM_COMMAND, IDOK, 0);
        passed = passed && IsWindow(dialog);
        SendMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
        return;
    }

    passed = Text(GetDlgItem(dialog, IDC_MOBI_KIND)) == L"Kindle (KF8)" &&
        Text(GetDlgItem(dialog, IDC_MOBI_STATUS)) == L"Защита DRM не обнаружена." &&
        Text(GetDlgItem(dialog, IDC_MOBI_SECTION_LABEL)) == L"Вложенность разделов" &&
        IsWindowEnabled(import) && IsDlgButtonChecked(dialog, IDC_MOBI_COVER) == BST_UNCHECKED &&
        SendMessageW(sections, CB_GETCURSEL, 0, 0) == 1;
    SendMessageW(dialog, WM_COMMAND, IDC_MOBI_DEFAULTS, 0);
    passed = passed && IsDlgButtonChecked(dialog, IDC_MOBI_COVER) == BST_CHECKED &&
        SendMessageW(sections, CB_GETCURSEL, 0, 0) == 0 &&
        SendMessageW(svg, CB_GETCURSEL, 0, 0) == 1;
    SendMessageW(sections, CB_SETCURSEL, 2, 0);
    SendMessageW(svg, CB_SETCURSEL, 3, 0);
    SendMessageW(images, BM_CLICK, 0, 0);
    SendMessageW(cover, BM_CLICK, 0, 0);
    passed = passed && !IsWindowEnabled(svg);
    SendMessageW(cover, BM_CLICK, 0, 0);
    passed = passed && IsWindowEnabled(svg);
    SendMessageW(dialog, WM_COMMAND, action == Action::Confirm ? IDOK : IDCANCEL, 0);
}

bool Exercise(Action next)
{
    action = next;
    attempts = 0;
    passed = false;
    const auto timer = SetTimer(nullptr, 0, 50, CheckDialog);
    if (!timer)
        return false;
    const bool protectedBook = action == Action::Protected;
    FbeMobi::ImportOptions options;
    options.cover = false;
    options.sections = FbeMobi::SectionMode::Flat;
    const auto result = FbeMobi::ShowMobiOptions(GetModuleHandleW(nullptr), nullptr,
        {protectedBook ? ProbeStatus::Protected : ProbeStatus::Ok, BookKind::Kf8}, options);
    KillTimer(nullptr, timer);
    if (action == Action::Confirm)
        return passed && result == S_OK && options.cover && !options.images && options.notes && options.links &&
            options.sections == FbeMobi::SectionMode::FromToc && options.svg == FbeMobi::SvgMode::Skip;
    return passed && result == HRESULT_FROM_WIN32(ERROR_CANCELLED) && !options.cover &&
        options.images && options.notes && options.links &&
        options.sections == FbeMobi::SectionMode::Flat && options.svg == FbeMobi::SvgMode::Png;
}

}

int wmain()
{
    const auto original = GetThreadDesktop(GetCurrentThreadId());
    const auto name = L"FBE MOBI options test " + std::to_wstring(GetCurrentProcessId());
    const auto desktop = CreateDesktopW(name.c_str(), nullptr, nullptr, 0,
        DESKTOP_CREATEWINDOW | DESKTOP_READOBJECTS | DESKTOP_WRITEOBJECTS, nullptr);
    if (!desktop || !SetThreadDesktop(desktop)) {
        std::fprintf(stderr, "Cannot use a private desktop: %lu\n", GetLastError());
        if (desktop)
            CloseDesktop(desktop);
        return 2;
    }
    SetEnvironmentVariableW(L"FBE_NEXT_UI_LOCALE", L"ru-RU");
    const bool ok = Exercise(Action::Confirm) && Exercise(Action::Cancel) && Exercise(Action::Protected);
    SetThreadDesktop(original);
    CloseDesktop(desktop);
    if (!ok) {
        std::fprintf(stderr, "MOBI options case failed: %d\n", static_cast<int>(action));
        return 1;
    }
    std::puts("MOBI options, defaults, cancellation and DRM refusal: PASS");
    return 0;
}
