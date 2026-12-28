#include "../../src/export-pdf/PrintPreviewDialog.h"
#include "../../src/export-pdf/PreviewResources.h"

#include <cstdio>
#include <cwchar>
#include <string>

namespace {

struct DialogCheck {
    bool cancel;
    bool passed = false;
    unsigned step = 0;
    unsigned ticks = 0;
};

DialogCheck* check = nullptr;

BOOL CALLBACK FindPreview(HWND window, LPARAM data)
{
    if (!GetDlgItem(window, IDC_PDF_CANVAS))
        return TRUE;
    *reinterpret_cast<HWND*>(data) = window;
    return FALSE;
}

void CALLBACK CheckDialog(HWND, UINT, UINT_PTR, DWORD)
{
    HWND dialog = nullptr;
    EnumThreadWindows(GetCurrentThreadId(), FindPreview, reinterpret_cast<LPARAM>(&dialog));
    if (++check->ticks > 120) {
        std::fwprintf(stderr, L"Preview timed out at step %u\n", check->step);
        if (dialog)
            EndDialog(dialog, IDCANCEL);
        else
            PostQuitMessage(0);
        return;
    }
    if (!dialog || !IsWindowEnabled(GetDlgItem(dialog, IDOK)))
        return;
    wchar_t caption[80]{};
    wchar_t page[32]{};
    GetWindowTextW(dialog, caption, _countof(caption));
    GetDlgItemTextW(dialog, IDC_PDF_PAGENUM, page, _countof(page));
    const wchar_t* expected[]{L"1 / 4", L"2 / 4", L"2–3 / 4", L"1 / 4", L"1 / 4"};
    if (std::wcscmp(caption, L"Предпросмотр печати") != 0 ||
        std::wcscmp(page, expected[check->step]) != 0) {
        std::fwprintf(stderr, L"Unexpected preview state at step %u: %ls, %ls\n", check->step, caption, page);
        EndDialog(dialog, IDCANCEL);
        return;
    }
    if (check->cancel) {
        check->passed = true;
        SendMessageW(dialog, WM_CLOSE, 0, 0);
        return;
    }
    switch (check->step++) {
    case 0:
        SendMessageW(dialog, WM_COMMAND, IDC_PDF_NEXT, 0);
        return;
    case 1:
        CheckDlgButton(dialog, IDC_PDF_SPREAD, BST_CHECKED);
        SendMessageW(dialog, WM_COMMAND, IDC_PDF_SPREAD, 0);
        return;
    case 2:
        SendMessageW(dialog, WM_COMMAND, IDC_PDF_PREV, 0);
        return;
    case 3:
        SendDlgItemMessageW(dialog, IDC_PDF_ZOOM, CB_SETCURSEL, 6, 0);
        SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDC_PDF_ZOOM, CBN_SELCHANGE), 0);
        CheckDlgButton(dialog, IDC_PDF_MARGINS, BST_CHECKED);
        SendMessageW(dialog, WM_COMMAND, IDC_PDF_MARGINS, 0);
        return;
    default: {
        const auto canvas = GetDlgItem(dialog, IDC_PDF_CANVAS);
        SCROLLINFO info{sizeof(info), SIF_RANGE | SIF_PAGE | SIF_POS};
        if (!GetScrollInfo(canvas, SB_HORZ, &info) || info.nMax <= static_cast<int>(info.nPage)) {
            std::fwprintf(stderr, L"No horizontal scrolling at 200%% zoom\n");
            EndDialog(dialog, IDCANCEL);
            return;
        }
        SendMessageW(canvas, WM_HSCROLL, SB_LINEDOWN, 0);
        info.fMask = SIF_POS;
        check->passed = GetScrollInfo(canvas, SB_HORZ, &info) && info.nPos > 0;
        SendMessageW(dialog, WM_COMMAND, IDOK, 0);
        return;
    }
    }
}

bool Exercise(const FbePrint::PrintBookPlan& plan, bool cancel)
{
    DialogCheck current{cancel};
    check = &current;
    const auto timer = SetTimer(nullptr, 0, 50, CheckDialog);
    if (!timer)
        return false;
    const auto result = FbePrint::ShowPrintPreviewDialog(GetModuleHandleW(nullptr), nullptr, plan);
    KillTimer(nullptr, timer);
    return current.passed && result == (cancel ? HRESULT_FROM_WIN32(ERROR_CANCELLED) : S_OK);
}

}

int wmain()
{
    const auto original = GetThreadDesktop(GetCurrentThreadId());
    const auto name = L"FBE PDF preview test " + std::to_wstring(GetCurrentProcessId());
    const auto desktop = CreateDesktopW(name.c_str(), nullptr, nullptr, 0,
        DESKTOP_CREATEWINDOW | DESKTOP_READOBJECTS | DESKTOP_WRITEOBJECTS, nullptr);
    if (!desktop || !SetThreadDesktop(desktop)) {
        std::fprintf(stderr, "Cannot use a private desktop: %lu\n", GetLastError());
        if (desktop)
            CloseDesktop(desktop);
        return 2;
    }
    SetEnvironmentVariableW(L"FBE_NEXT_UI_LOCALE", L"ru-RU");
    FbePrint::PrintBookPlan plan;
    const FbePrint::PageGeometry geometry{{420, 595}, 62, 51, 42, 51};
    for (unsigned i = 0; i < 4; ++i)
        plan.pages.push_back({geometry, true, {}});
    const bool passed = Exercise(plan, false) && Exercise(plan, true);
    SetThreadDesktop(original);
    CloseDesktop(desktop);
    if (!passed)
        return 1;
    std::puts("Preview navigation, Russian labels, spread, zoom, scrolling, export and cancel: PASS");
    return 0;
}
