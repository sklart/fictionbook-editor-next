#include "../../src/export-pdf/PrintPreviewDialog.h"
#include "../../src/export-pdf/PreviewResources.h"

#include <cstdio>
#include <cmath>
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
    if (!dialog)
        return;
    if (check->cancel) {
        check->passed = true;
        SendMessageW(dialog, WM_CLOSE, 0, 0);
        return;
    }
    if (check->step == 5 || check->step == 6) {
        wchar_t status[120]{};
        GetDlgItemTextW(dialog, IDC_PDF_STATUS, status, _countof(status));
        const auto expected = check->step == 5 ? L"Проверьте параметры страницы и текста." :
            L"Шрифт или нужный символ недоступен.";
        if (std::wcscmp(status, expected) != 0)
            return;
        if (IsWindowEnabled(GetDlgItem(dialog, IDOK))) {
            EndDialog(dialog, IDCANCEL);
            return;
        }
        if (check->step++ == 5) {
            SetDlgItemTextW(dialog, IDC_PDF_BODY_SIZE, L"10,5");
            SetDlgItemTextW(dialog, IDC_PDF_FONT_FAMILY, L"FBE Nonexistent Test Family");
            SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDC_PDF_FONT_FAMILY, CBN_EDITCHANGE), 0);
            return;
        }
        const auto font = GetDlgItem(dialog, IDC_PDF_FONT_FAMILY);
        const auto arial = SendMessageW(font, CB_FINDSTRINGEXACT, static_cast<WPARAM>(-1),
            reinterpret_cast<LPARAM>(L"Arial"));
        if (arial == CB_ERR) {
            std::fwprintf(stderr, L"Arial missing from the preview font list\n");
            EndDialog(dialog, IDCANCEL);
            return;
        }
        SendMessageW(font, CB_SETCURSEL, static_cast<WPARAM>(arial), 0);
        SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDC_PDF_FONT_FAMILY, CBN_SELCHANGE), 0);
        SetDlgItemTextW(dialog, IDC_PDF_LINE_SPACING, L"1,75");
        SendDlgItemMessageW(dialog, IDC_PDF_CHAPTER_BREAK, CB_SETCURSEL, 2, 0);
        SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDC_PDF_CHAPTER_BREAK, CBN_SELCHANGE), 0);
        CheckDlgButton(dialog, IDC_PDF_TITLE_PAGE, BST_CHECKED);
        SendMessageW(dialog, WM_COMMAND, IDC_PDF_TITLE_PAGE, 0);
        return;
    }
    if (!IsWindowEnabled(GetDlgItem(dialog, IDOK)))
        return;
    wchar_t caption[80]{};
    wchar_t page[32]{};
    GetWindowTextW(dialog, caption, _countof(caption));
    GetDlgItemTextW(dialog, IDC_PDF_PAGENUM, page, _countof(page));
    const wchar_t* expected[]{L"1 / 4", L"2 / 4", L"2–3 / 4", L"1 / 4", L"1 / 4", L"", L"", L"1 / 9"};
    if (std::wcscmp(caption, L"Предпросмотр печати") != 0 ||
        std::wcscmp(page, expected[check->step]) != 0) {
        std::fwprintf(stderr, L"Unexpected preview state at step %u: %ls, %ls\n", check->step, caption, page);
        EndDialog(dialog, IDCANCEL);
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
    case 4: {
        const auto canvas = GetDlgItem(dialog, IDC_PDF_CANVAS);
        SCROLLINFO info{sizeof(info), SIF_RANGE | SIF_PAGE | SIF_POS};
        if (!GetScrollInfo(canvas, SB_HORZ, &info) || info.nMax <= static_cast<int>(info.nPage)) {
            std::fwprintf(stderr, L"No horizontal scrolling at 200%% zoom\n");
            EndDialog(dialog, IDCANCEL);
            return;
        }
        SendMessageW(canvas, WM_KEYDOWN, VK_RIGHT, 0);
        info.fMask = SIF_POS;
        if (!GetScrollInfo(canvas, SB_HORZ, &info) || info.nPos <= 0) {
            EndDialog(dialog, IDCANCEL);
            return;
        }
        SendDlgItemMessageW(dialog, IDC_PDF_PAPER, CB_SETCURSEL, 0, 0);
        SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDC_PDF_PAPER, CBN_SELCHANGE), 0);
        SendDlgItemMessageW(dialog, IDC_PDF_PAPER, CB_SETCURSEL, 2, 0);
        SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDC_PDF_PAPER, CBN_SELCHANGE), 0);
        CheckDlgButton(dialog, IDC_PDF_LANDSCAPE, BST_CHECKED);
        SendMessageW(dialog, WM_COMMAND, IDC_PDF_LANDSCAPE, 0);
        SetDlgItemTextW(dialog, IDC_PDF_BODY_SIZE, L"250");
        SendMessageW(dialog, WM_COMMAND, IDOK, 0);
        return;
    }
    default:
        check->passed = true;
        SendMessageW(dialog, WM_COMMAND, IDOK, 0);
        return;
    }
}

bool Exercise(const FbePrint::PrintNode& book, bool cancel)
{
    DialogCheck current{cancel};
    check = &current;
    const auto timer = SetTimer(nullptr, 0, 50, CheckDialog);
    if (!timer)
        return false;
    FbePrint::BookLayoutOptions options{
        {}, {L"Segoe UI", L"ru-RU", 11.0f, 1.25, false}, 40, 1000, FbePrint::BreakBefore::NewPage};
    FbePrint::PrintBookPlan plan;
    const auto result = FbePrint::ShowPrintPreviewDialog(GetModuleHandleW(nullptr), nullptr, book, options, plan);
    KillTimer(nullptr, timer);
    if (cancel)
        return current.passed && result == HRESULT_FROM_WIN32(ERROR_CANCELLED) && plan.pages.empty();
    if (!current.passed || FAILED(result) || plan.pages.size() != 9 || plan.blocks.size() != 5)
        return false;
    ATL::CComPtr<IDWriteFactory> factory;
    ATL::CComPtr<IDWriteFontCollection> collection;
    ATL::CComPtr<IDWriteFont> font;
    ATL::CComPtr<IDWriteFontFamily> family;
    ATL::CComPtr<IDWriteLocalizedStrings> names;
    const auto& body = plan.blocks[1];
    if (body.glyphs.empty() || body.glyphs.front().empty() || body.lines.empty())
        return false;
    const auto& run = body.glyphs.front().front();
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(&factory.p))) ||
        FAILED(factory->GetSystemFontCollection(&collection)) ||
        FAILED(collection->GetFontFromFontFace(run.font, &font)) ||
        FAILED(font->GetFontFamily(&family)) || FAILED(family->GetFamilyNames(&names)))
        return false;
    wchar_t familyName[128]{};
    UINT32 index = 0;
    BOOL found = FALSE;
    if (FAILED(names->FindLocaleName(L"en-US", &index, &found)) || !found ||
        FAILED(names->GetString(index, familyName, _countof(familyName))))
        return false;
    FbePrint::MeasuredParagraph reference;
    const auto measure = FbePrint::MeasureParagraph(*factory, collection, L"Текст для печати.", {},
        {L"Arial", L"ru-RU", 10.5f, 1, false}, plan.pages[2].geometry.ContentWidth(),
        100, reference);
    return SUCCEEDED(measure) && reference.lines.size() == 1 && std::wcscmp(familyName, L"Arial") == 0 &&
        std::abs(run.points - 10.5) < 0.01 &&
        std::abs(body.lines.front().height - 1.75 * reference.lines.front().height) < 0.01 &&
        plan.title == L"Тестовая книга" && plan.pages[1].blank && plan.pages[3].blank &&
        std::abs(plan.pages[0].geometry.paper.width - FbePrint::MillimetersToPoints(148)) < 0.01 &&
        std::abs(plan.pages[0].geometry.paper.height - FbePrint::MillimetersToPoints(105)) < 0.01;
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
    using Kind = FbePrint::PrintNodeKind;
    FbePrint::PrintNode body{Kind::Body, L"body", {}, {}, {}};
    for (unsigned i = 0; i < 4; ++i)
        body.children.push_back({Kind::Section, L"section", {}, {}, {
            {Kind::Paragraph, L"p", {}, {}, {{Kind::Text, {}, L"Текст для печати.", {}, {}}}},
        }});
    FbePrint::PrintNode description{Kind::Description, L"description", {}, {}, {
        {Kind::Metadata, L"title-info", {}, {}, {
            {Kind::Metadata, L"book-title", {}, {}, {{Kind::Text, {}, L"Тестовая книга", {}, {}}}},
        }},
    }};
    const FbePrint::PrintNode book{Kind::Book, L"FictionBook", {}, {}, {std::move(description), std::move(body)}};
    const bool passed = Exercise(book, false) && Exercise(book, true);
    SetThreadDesktop(original);
    CloseDesktop(desktop);
    if (!passed)
        return 1;
    std::puts("Preview navigation, zoom, invalid input, coalesced layout, accepted geometry and cancel: PASS");
    return 0;
}
