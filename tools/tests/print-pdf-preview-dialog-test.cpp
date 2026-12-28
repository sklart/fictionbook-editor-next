#include "../../src/export-pdf/PrintPreviewDialog.h"
#include "../../src/export-pdf/PrintPreview.h"
#include "../../src/export-pdf/PrintPdfWriter.h"
#include "../../src/export-pdf/PreviewResources.h"
#include "../../src/export-pdf/PrintProfile.h"
#include "../../src/export-pdf/PrintResultDialog.h"
#include "../../src/export-pdf/PrintSettings.h"
#include "../../src/common/ModernFileDialog.h"
#include "print-pdf-reference-fonts.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <string>

namespace {

struct DialogCheck {
    bool cancel;
    bool passed = false;
    unsigned step = 0;
    unsigned ticks = 0;
    unsigned restartAt = 0;
};

DialogCheck* check = nullptr;

BOOL CALLBACK FindPreview(HWND window, LPARAM data)
{
    if (!GetDlgItem(window, IDC_PDF_CANVAS))
        return TRUE;
    *reinterpret_cast<HWND*>(data) = window;
    return FALSE;
}

BOOL CALLBACK FindFontStyles(HWND window, LPARAM data)
{
    if (!GetDlgItem(window, IDC_PDF_STYLE_HEADING_FONT))
        return TRUE;
    *reinterpret_cast<HWND*>(data) = window;
    return FALSE;
}

BOOL CALLBACK FindRunningHeaders(HWND window, LPARAM data)
{
    if (!GetDlgItem(window, IDC_PDF_HEADER_ODD))
        return TRUE;
    *reinterpret_cast<HWND*>(data) = window;
    return FALSE;
}

BOOL CALLBACK FindAdvancedPrint(HWND window, LPARAM data)
{
    if (!GetDlgItem(window, IDC_PDF_BOOKMARKS))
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
        CheckDlgButton(dialog, IDC_PDF_REMEMBER, BST_CHECKED);
        SendMessageW(dialog, WM_CLOSE, 0, 0);
        return;
    }
    if (check->restartAt) {
        wchar_t status[80]{};
        wchar_t action[80]{};
        GetDlgItemTextW(dialog, IDC_PDF_STATUS, status, _countof(status));
        GetDlgItemTextW(dialog, IDC_PDF_LAYOUT_ACTION, action, _countof(action));
        if (IsWindowEnabled(GetDlgItem(dialog, IDOK)) ||
            GetWindowTextLengthW(GetDlgItem(dialog, IDC_PDF_PAGENUM)) ||
            std::wcscmp(status, L"Расчёт остановлен.") || std::wcscmp(action, L"&Пересчитать")) {
            std::fwprintf(stderr, L"Stopped preview published a stale result or lost its restart command\n");
            EndDialog(dialog, IDCANCEL);
            return;
        }
        // Even a direct export command cannot accept a stopped calculation.
        SendMessageW(dialog, WM_COMMAND, IDOK, 0);
        if (check->ticks < check->restartAt)
            return;
        check->restartAt = 0;
        SendDlgItemMessageW(dialog, IDC_PDF_LAYOUT_ACTION, BM_CLICK, 0, 0);
        return;
    }
    if (check->step == 5 || check->step == 6) {
        wchar_t status[120]{};
        GetDlgItemTextW(dialog, IDC_PDF_STATUS, status, _countof(status));
        const auto expected = check->step == 5 ? L"Проверьте параметры страницы и текста." :
            L"Шрифт или нужный символ недоступен. FBE Nonexistent Test Family";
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
        const auto code = GetDlgItem(dialog, IDC_PDF_CODE_FONT);
        const auto courier = SendMessageW(code, CB_FINDSTRINGEXACT, static_cast<WPARAM>(-1),
            reinterpret_cast<LPARAM>(L"Courier New"));
        if (courier == CB_ERR) {
            std::fwprintf(stderr, L"Courier New missing from the preview code font list\n");
            EndDialog(dialog, IDCANCEL);
            return;
        }
        SendMessageW(code, CB_SETCURSEL, static_cast<WPARAM>(courier), 0);
        SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDC_PDF_CODE_FONT, CBN_SELCHANGE), 0);
        SetDlgItemTextW(dialog, IDC_PDF_CODE_SIZE, L"9,5");
        SetDlgItemTextW(dialog, IDC_PDF_PARAGRAPH_INDENT, L"3,5");
        SetDlgItemTextW(dialog, IDC_PDF_PARAGRAPH_SPACING, L"7,5");
        SendDlgItemMessageW(dialog, IDC_PDF_BODY_ALIGNMENT, CB_SETCURSEL, 1, 0);
        SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDC_PDF_BODY_ALIGNMENT, CBN_SELCHANGE), 0);
        SendDlgItemMessageW(dialog, IDC_PDF_CHAPTER_BREAK, CB_SETCURSEL, 2, 0);
        SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDC_PDF_CHAPTER_BREAK, CBN_SELCHANGE), 0);
        if (!IsWindowEnabled(GetDlgItem(dialog, IDC_PDF_CHAPTER_LEVEL))) {
            EndDialog(dialog, IDCANCEL);
            return;
        }
        SendDlgItemMessageW(dialog, IDC_PDF_CHAPTER_LEVEL, CB_SETCURSEL, 1, 0);
        SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDC_PDF_CHAPTER_LEVEL, CBN_SELCHANGE), 0);
        CheckDlgButton(dialog, IDC_PDF_TITLE_PAGE, BST_CHECKED);
        SendMessageW(dialog, WM_COMMAND, IDC_PDF_TITLE_PAGE, 0);
        if (!IsWindowEnabled(GetDlgItem(dialog, IDC_PDF_SERIES))) {
            EndDialog(dialog, IDCANCEL);
            return;
        }
        for (const int id : {IDC_PDF_ANNOTATION, IDC_PDF_SERIES, IDC_PDF_PUBLICATION}) {
            CheckDlgButton(dialog, id, BST_CHECKED);
            SendMessageW(dialog, WM_COMMAND, id, 0);
        }
        SendDlgItemMessageW(dialog, IDC_PDF_IMAGE_QUALITY, CB_SETCURSEL, 1, 0);
        SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDC_PDF_IMAGE_QUALITY, CBN_SELCHANGE), 0);
        CheckDlgButton(dialog, IDC_PDF_IMAGE_GRAY, BST_CHECKED);
        SendMessageW(dialog, WM_COMMAND, IDC_PDF_IMAGE_GRAY, 0);
        CheckDlgButton(dialog, IDC_PDF_IMAGE_WHITE, BST_CHECKED);
        SendMessageW(dialog, WM_COMMAND, IDC_PDF_IMAGE_WHITE, 0);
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
        SendDlgItemMessageW(dialog, IDC_PDF_LAYOUT_ACTION, BM_CLICK, 0, 0);
        {
            wchar_t action[80]{};
            GetDlgItemTextW(dialog, IDC_PDF_LAYOUT_ACTION, action, _countof(action));
            if (IsWindowEnabled(GetDlgItem(dialog, IDOK)) || std::wcscmp(action, L"&Остановить расчёт")) {
                EndDialog(dialog, IDCANCEL);
                return;
            }
        }
        SendDlgItemMessageW(dialog, IDC_PDF_LAYOUT_ACTION, BM_CLICK, 0, 0);
        check->restartAt = check->ticks + 7;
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
        CheckDlgButton(dialog, IDC_PDF_REMEMBER, BST_CHECKED);
        SendMessageW(dialog, WM_COMMAND, IDOK, 0);
        return;
    }
}

bool CheckPreviewRegion(const FbePrint::PrintBookPlan& plan)
{
    FbePrint::PrintPreviewBitmap page, crop;
    constexpr RECT region{24, 24, 214, 124};
    if (FAILED(FbePrint::RenderPrintPreview(plan, 2, 1, true, page)) ||
        FAILED(FbePrint::RenderPrintPreview(plan, 2, 1, true, crop, {}, &region)) ||
        crop.width != 190 || crop.height != 100 || crop.stride != crop.width * 4)
        return false;
    for (unsigned row = 0; row < crop.height; ++row) {
        const auto first = crop.pixels.begin() + row * crop.stride;
        const auto expected = page.pixels.begin() + (row + region.top) * page.stride + region.left * 4;
        if (!std::equal(first, first + crop.stride, expected))
            return false;
    }
    constexpr RECT invalid{-1, 0, 4, 4};
    return std::any_of(crop.pixels.begin(), crop.pixels.end(), [](auto channel) { return channel < 255; }) &&
        FbePrint::RenderPrintPreview(plan, 2, 50, true, page) == HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE) &&
        SUCCEEDED(FbePrint::RenderPrintPreview(plan, 2, 50, true, crop, {}, &region)) && crop.width == 190 &&
        FbePrint::RenderPrintPreview(plan, 2, 1, true, crop, {}, &invalid) == E_INVALIDARG && crop.pixels.empty();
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
    options.navigation.tocTitle = L"Содержание книги";
    options.page.margins.gutter = 3.125;
    FbePrint::PrintBookPlan plan;
    FbePrint::PrintSettings settings;
    const auto result = FbePrint::ShowPrintPreviewDialog(GetModuleHandleW(nullptr), nullptr, book, options, plan, settings);
    KillTimer(nullptr, timer);
    if (cancel)
        return current.passed && result == HRESULT_FROM_WIN32(ERROR_CANCELLED) && plan.pages.empty();
    if (!current.passed || FAILED(result) || plan.pages.size() != 9 || plan.blocks.size() != 5) {
        std::fprintf(stderr, "Preview acceptance failed: step %u, HRESULT 0x%08lx, %zu pages, %zu blocks\n",
            current.step, static_cast<unsigned long>(result), plan.pages.size(), plan.blocks.size());
        return false;
    }
    if (!CheckPreviewRegion(plan)) {
        std::fputs("Visible preview region differs from the full-size reference\n", stderr);
        return false;
    }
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
        !run.glyphs.empty() && std::abs(run.glyphs.front().x - FbePrint::MillimetersToPoints(3.5)) < 0.01 &&
        body.box.spaceBefore == 7.5 &&
        std::abs(body.lines.front().height - 1.75 * reference.lines.front().height) < 0.01 &&
        plan.metadata.title == L"Тестовая книга" && plan.pages[1].blank && plan.pages[3].blank &&
        std::abs(plan.pages[0].geometry.paper.width - FbePrint::MillimetersToPoints(148)) < 0.01 &&
        std::abs(plan.pages[0].geometry.paper.height - FbePrint::MillimetersToPoints(105)) < 0.01;
}

void CALLBACK CheckLargePreview(HWND, UINT, UINT_PTR, DWORD)
{
    HWND dialog = nullptr;
    EnumThreadWindows(GetCurrentThreadId(), FindPreview, reinterpret_cast<LPARAM>(&dialog));
    if (++check->ticks > 120) {
        std::fprintf(stderr, "Large preview timed out at step %u\n", check->step);
        if (dialog)
            EndDialog(dialog, IDCANCEL);
        return;
    }
    if (!dialog || !IsWindowEnabled(GetDlgItem(dialog, IDOK)))
        return;
    const auto canvas = GetDlgItem(dialog, IDC_PDF_CANVAS);
    if (check->step++ == 0) {
        SendDlgItemMessageW(dialog, IDC_PDF_ZOOM, CB_SETCURSEL, 6, 0);
        SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDC_PDF_ZOOM, CBN_SELCHANGE), 0);
        CheckDlgButton(dialog, IDC_PDF_SPREAD, BST_CHECKED);
        SendMessageW(dialog, WM_COMMAND, IDC_PDF_SPREAD, 0);
        SendMessageW(dialog, WM_COMMAND, IDC_PDF_NEXT, 0);
        return;
    }
    SCROLLINFO horizontal{sizeof(horizontal), SIF_RANGE | SIF_PAGE | SIF_POS};
    SCROLLINFO vertical = horizontal;
    if (!GetScrollInfo(canvas, SB_HORZ, &horizontal) || !GetScrollInfo(canvas, SB_VERT, &vertical) ||
        static_cast<long long>(horizontal.nMax) * vertical.nMax < 16000000 ||
        horizontal.nMax <= static_cast<int>(horizontal.nPage) ||
        vertical.nMax <= static_cast<int>(vertical.nPage)) {
        std::fprintf(stderr, "Large preview did not expose its scroll range: %ld x %ld, viewport %u x %u\n",
            static_cast<long>(horizontal.nMax), static_cast<long>(vertical.nMax), horizontal.nPage, vertical.nPage);
        EndDialog(dialog, IDCANCEL);
        return;
    }
    if (check->step == 2) {
        SendMessageW(canvas, WM_HSCROLL, SB_RIGHT, 0);
        SendMessageW(canvas, WM_VSCROLL, SB_BOTTOM, 0);
        return;
    }
    check->passed = horizontal.nPos == horizontal.nMax - static_cast<int>(horizontal.nPage) + 1 &&
        vertical.nPos == vertical.nMax - static_cast<int>(vertical.nPage) + 1;
    if (!check->passed)
        std::fprintf(stderr, "Large preview did not scroll to the end of the spread: %d / %d, %d / %d\n",
            horizontal.nPos, horizontal.nMax - static_cast<int>(horizontal.nPage) + 1,
            vertical.nPos, vertical.nMax - static_cast<int>(vertical.nPage) + 1);
    SendMessageW(dialog, WM_COMMAND, IDOK, 0);
}

bool ExerciseLargePreview(const FbePrint::PrintNode& book)
{
    DialogCheck current{};
    const auto timer = SetTimer(nullptr, 0, 50, CheckLargePreview);
    if (!timer)
        return false;
    check = &current;
    auto options = FbePrint::DefaultBookLayout();
    options.page.format = FbePrint::PageFormat::Custom;
    options.page.custom = {800, 1200};
    options.chapterBreak = FbePrint::BreakBefore::NewPage;
    FbePrint::PrintBookPlan plan;
    FbePrint::PrintSettings settings;
    const auto result = FbePrint::ShowPrintPreviewDialog(GetModuleHandleW(nullptr), nullptr, book, options, plan, settings);
    KillTimer(nullptr, timer);
    check = nullptr;
    const bool passed = current.passed && SUCCEEDED(result) && plan.pages.size() >= 3 &&
        std::abs(plan.pages.front().geometry.paper.width - FbePrint::MillimetersToPoints(800)) < 0.01 &&
        std::abs(plan.pages.front().geometry.paper.height - FbePrint::MillimetersToPoints(1200)) < 0.01;
    if (!passed)
        std::fprintf(stderr, "Large preview acceptance failed: step %u, HRESULT 0x%08lx, %zu pages\n",
            current.step, static_cast<unsigned long>(result), plan.pages.size());
    return passed;
}

bool CaptionFits(HWND control, const std::wstring& text, int width, UINT flags, int option = -1)
{
    HDC dc = GetDC(control);
    if (!dc)
        return false;
    const auto font = reinterpret_cast<HFONT>(SendMessageW(control, WM_GETFONT, 0, 0));
    const auto oldFont = font ? SelectObject(dc, font) : nullptr;
    RECT measured{};
    const auto height = DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &measured,
        DT_CALCRECT | DT_SINGLELINE | flags);
    if (oldFont)
        SelectObject(dc, oldFont);
    ReleaseDC(control, dc);
    if (height <= 0 || measured.right > width) {
        std::fwprintf(stderr, L"PDF control %d, option %d needs %ld px, has %d px\n",
            GetDlgCtrlID(control), option, measured.right, width);
        return false;
    }
    return true;
}

BOOL CALLBACK CheckControlCaption(HWND control, LPARAM output)
{
    wchar_t kind[32]{};
    GetClassNameW(control, kind, _countof(kind));
    const auto style = GetWindowLongPtrW(control, GWL_STYLE);
    auto& passed = *reinterpret_cast<bool*>(output);
    if (std::wcscmp(kind, L"ComboBox") == 0 && (style & 3) == CBS_DROPDOWNLIST) {
        COMBOBOXINFO info{sizeof(info)};
        if (!GetComboBoxInfo(control, &info)) {
            passed = false;
            return TRUE;
        }
        const auto count = SendMessageW(control, CB_GETCOUNT, 0, 0);
        for (int index = 0; index < count; ++index) {
            const auto length = SendMessageW(control, CB_GETLBTEXTLEN, index, 0);
            if (length <= 0) {
                passed = false;
                continue;
            }
            std::wstring value(static_cast<std::size_t>(length) + 1, L'\0');
            SendMessageW(control, CB_GETLBTEXT, index, reinterpret_cast<LPARAM>(value.data()));
            value.resize(static_cast<std::size_t>(length));
            const auto width = static_cast<int>(info.rcItem.right - info.rcItem.left) - 2;
            passed = CaptionFits(control, value, width, DT_NOPREFIX, index) && passed;
        }
    } else if (std::wcscmp(kind, L"Static") == 0 || std::wcscmp(kind, L"Button") == 0) {
        const auto length = GetWindowTextLengthW(control);
        if (!length || GetDlgCtrlID(control) == IDC_PDF_STATUS || GetDlgCtrlID(control) == IDC_PDF_PAGENUM)
            return TRUE;
        std::wstring value(static_cast<std::size_t>(length) + 1, L'\0');
        GetWindowTextW(control, value.data(), length + 1);
        value.resize(static_cast<std::size_t>(length));
        RECT area{};
        GetClientRect(control, &area);
        const auto button = std::wcscmp(kind, L"Button") == 0;
        const auto checkbox = button && (style & BS_TYPEMASK) == BS_AUTOCHECKBOX;
        const auto inset = checkbox ? GetSystemMetrics(SM_CXMENUCHECK) + 4 : button ? 6 : 0;
        passed = CaptionFits(control, value, static_cast<int>(area.right) - inset, 0) && passed;
    }
    return TRUE;
}

void CALLBACK CheckLocalizedPreview(HWND, UINT, UINT_PTR, DWORD)
{
    HWND dialog = nullptr;
    EnumThreadWindows(GetCurrentThreadId(), FindPreview, reinterpret_cast<LPARAM>(&dialog));
    if (++check->ticks > 120) {
        if (dialog)
            EndDialog(dialog, IDCANCEL);
        return;
    }
    if (!dialog)
        return;
    check->passed = true;
    EnumChildWindows(dialog, CheckControlCaption, reinterpret_cast<LPARAM>(&check->passed));
    const auto action = GetDlgItem(dialog, IDC_PDF_LAYOUT_ACTION);
    SendMessageW(action, BM_CLICK, 0, 0);
    CheckControlCaption(action, reinterpret_cast<LPARAM>(&check->passed));
    SendMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
}

bool ExerciseLocalizedPreview(const FbePrint::PrintNode& book)
{
    bool passed = true;
    for (const auto* locale : {L"en-US", L"ru-RU", L"uk-UA", L"de-DE", L"fr-FR", L"es-ES",
         L"it-IT", L"nl-NL", L"pl-PL", L"pt-PT", L"cs-CZ", L"bg-BG"}) {
        SetEnvironmentVariableW(L"FBE_NEXT_UI_LOCALE", locale);
        DialogCheck current{};
        const auto timer = SetTimer(nullptr, 0, 30, CheckLocalizedPreview);
        if (!timer)
            return false;
        check = &current;
        FbePrint::PrintBookPlan plan;
        FbePrint::PrintSettings settings;
        const auto result = FbePrint::ShowPrintPreviewDialog(GetModuleHandleW(nullptr), nullptr, book,
            FbePrint::DefaultBookLayout(), plan, settings);
        KillTimer(nullptr, timer);
        check = nullptr;
        if (!current.passed || result != HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
            std::fwprintf(stderr, L"PDF preview captions failed for %ls\n", locale);
            passed = false;
        }
    }
    return passed;
}

void CALLBACK CheckNavigationDialog(HWND, UINT, UINT_PTR, DWORD)
{
    HWND dialog = nullptr;
    EnumThreadWindows(GetCurrentThreadId(), FindPreview, reinterpret_cast<LPARAM>(&dialog));
    HWND fontStyles = nullptr;
    if (check->step == 4)
        EnumThreadWindows(GetCurrentThreadId(), FindFontStyles, reinterpret_cast<LPARAM>(&fontStyles));
    HWND runningHeaders = nullptr;
    if (check->step == 6)
        EnumThreadWindows(GetCurrentThreadId(), FindRunningHeaders, reinterpret_cast<LPARAM>(&runningHeaders));
    HWND advanced = nullptr;
    if (check->step == 8 || check->step == 10)
        EnumThreadWindows(GetCurrentThreadId(), FindAdvancedPrint, reinterpret_cast<LPARAM>(&advanced));
    if (++check->ticks > 120) {
        std::fwprintf(stderr, L"Navigation settings timed out at step %u\n", check->step);
        if (fontStyles)
            EndDialog(fontStyles, IDCANCEL);
        if (runningHeaders)
            EndDialog(runningHeaders, IDCANCEL);
        if (advanced)
            EndDialog(advanced, IDCANCEL);
        if (dialog)
            EndDialog(dialog, IDCANCEL);
        else
            PostQuitMessage(0);
        return;
    }
    if (!dialog)
        return;
    const auto enabled = [&](int id) { return IsWindowEnabled(GetDlgItem(dialog, id)) != FALSE; };
    if (check->step == 0 && enabled(IDOK)) {
        if (enabled(IDC_PDF_TOC_TITLE) || enabled(IDC_PDF_TOC_DEPTH) || enabled(IDC_PDF_FOLIO_START) ||
            enabled(IDC_PDF_FOLIO_POSITION)) {
            EndDialog(dialog, IDCANCEL);
            return;
        }
        for (const int option : {IDC_PDF_CONTENTS, IDC_PDF_NUMBERS}) {
            CheckDlgButton(dialog, option, BST_CHECKED);
            SendMessageW(dialog, WM_COMMAND, option, 0);
        }
        if (!enabled(IDC_PDF_TOC_TITLE) || !enabled(IDC_PDF_TOC_DEPTH) || !enabled(IDC_PDF_FOLIO_START) ||
            !enabled(IDC_PDF_FOLIO_POSITION)) {
            EndDialog(dialog, IDCANCEL);
            return;
        }
        SetDlgItemTextW(dialog, IDC_PDF_TOC_DEPTH, L"13");
        ++check->step;
    } else if (check->step == 1) {
        wchar_t status[120]{};
        GetDlgItemTextW(dialog, IDC_PDF_STATUS, status, _countof(status));
        if (std::wcscmp(status, L"Проверьте параметры страницы и текста.") != 0)
            return;
        if (enabled(IDOK)) {
            EndDialog(dialog, IDCANCEL);
            return;
        }
        SetDlgItemTextW(dialog, IDC_PDF_TOC_TITLE, L"Указатель глав");
        SetDlgItemTextW(dialog, IDC_PDF_TOC_DEPTH, L"1");
        SetDlgItemTextW(dialog, IDC_PDF_FOLIO_START, L"17");
        SendDlgItemMessageW(dialog, IDC_PDF_FOLIO_POSITION, CB_SETCURSEL, 3, 0);
        SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDC_PDF_FOLIO_POSITION, CBN_SELCHANGE), 0);
        SetDlgItemTextW(dialog, IDC_PDF_CODE_FONT, L"Segoe UI");
        SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDC_PDF_CODE_FONT, CBN_EDITCHANGE), 0);
        ++check->step;
    } else if (check->step == 2) {
        wchar_t status[120]{};
        GetDlgItemTextW(dialog, IDC_PDF_STATUS, status, _countof(status));
        if (std::wcscmp(status, L"Выберите установленный моноширинный шрифт для кода. Segoe UI") != 0)
            return;
        if (enabled(IDOK)) {
            EndDialog(dialog, IDCANCEL);
            return;
        }
        SetDlgItemTextW(dialog, IDC_PDF_CODE_FONT, L"Consolas");
        SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDC_PDF_CODE_FONT, CBN_EDITCHANGE), 0);
        ++check->step;
    } else if (check->step == 3 && enabled(IDOK)) {
        ++check->step;
        PostMessageW(dialog, WM_COMMAND, IDC_PDF_FONT_STYLES, 0);
    } else if (fontStyles) {
        SetDlgItemTextW(fontStyles, IDC_PDF_STYLE_HEADING_SIZE, L"3");
        SendMessageW(fontStyles, WM_COMMAND, IDOK, 0);
        wchar_t hint[120]{};
        GetDlgItemTextW(fontStyles, IDC_PDF_STYLE_DEFAULTS_HINT, hint, _countof(hint));
        if (std::wcscmp(hint, L"Введите 0 или кегль от 4 до 144 пт.") != 0) {
            EndDialog(fontStyles, IDCANCEL);
            EndDialog(dialog, IDCANCEL);
            return;
        }
        SetDlgItemTextW(fontStyles, IDC_PDF_STYLE_HEADING_FONT, L"Arial");
        SetDlgItemTextW(fontStyles, IDC_PDF_STYLE_HEADING_SIZE, L"17");
        SetDlgItemTextW(fontStyles, IDC_PDF_STYLE_QUOTE_FONT, L"Georgia");
        SetDlgItemTextW(fontStyles, IDC_PDF_STYLE_QUOTE_SIZE, L"12,5");
        SetDlgItemTextW(fontStyles, IDC_PDF_STYLE_FOOTNOTE_FONT, L"Courier New");
        SetDlgItemTextW(fontStyles, IDC_PDF_STYLE_FOOTNOTE_SIZE, L"8");
        ++check->step;
        SendMessageW(fontStyles, WM_COMMAND, IDOK, 0);
    } else if (check->step == 5 && enabled(IDOK)) {
        ++check->step;
        PostMessageW(dialog, WM_COMMAND, IDC_PDF_RUNNING_HEADERS, 0);
    } else if (runningHeaders) {
        SetDlgItemTextW(runningHeaders, IDC_PDF_HEADER_EVEN, L"{unknown}");
        SendMessageW(runningHeaders, WM_COMMAND, IDOK, 0);
        wchar_t hint[120]{};
        GetDlgItemTextW(runningHeaders, IDC_PDF_HEADER_HINT, hint, _countof(hint));
        if (std::wcscmp(hint, L"Используйте поля {author}, {title}, {chapter} или {page}.") != 0) {
            EndDialog(runningHeaders, IDCANCEL);
            EndDialog(dialog, IDCANCEL);
            return;
        }
        SetDlgItemTextW(runningHeaders, IDC_PDF_HEADER_EVEN, L"Л {page}");
        SetDlgItemTextW(runningHeaders, IDC_PDF_HEADER_ODD, L"П {chapter}");
        CheckDlgButton(runningHeaders, IDC_PDF_HEADER_CHAPTER_START, BST_CHECKED);
        ++check->step;
        SendMessageW(runningHeaders, WM_COMMAND, IDOK, 0);
    } else if ((check->step == 7 || check->step == 9) && enabled(IDOK)) {
        ++check->step;
        PostMessageW(dialog, WM_COMMAND, IDC_PDF_ADVANCED, 0);
    } else if (advanced) {
        wchar_t caption[80]{};
        GetWindowTextW(advanced, caption, _countof(caption));
        if (std::wcscmp(caption, L"Дополнительные параметры печати") != 0 ||
            IsDlgButtonChecked(advanced, IDC_PDF_ACTIVE_LINKS) != BST_CHECKED ||
            IsDlgButtonChecked(advanced, IDC_PDF_BOOKMARKS) != BST_CHECKED) {
            EndDialog(advanced, IDCANCEL);
            EndDialog(dialog, IDCANCEL);
            return;
        }
        CheckDlgButton(advanced, IDC_PDF_ACTIVE_LINKS, BST_UNCHECKED);
        CheckDlgButton(advanced, IDC_PDF_BOOKMARKS, BST_UNCHECKED);
        SendMessageW(advanced, WM_COMMAND, check->step++ == 8 ? IDCANCEL : IDOK, 0);
    } else if (check->step == 11 && enabled(IDOK)) {
        wchar_t status[250]{};
        GetDlgItemTextW(dialog, IDC_PDF_STATUS, status, _countof(status));
        if (!std::wcsstr(status, L"Ссылки с неверными или неподдерживаемыми адресами оставлены как текст.")) {
            EndDialog(dialog, IDCANCEL);
            return;
        }
        CheckDlgButton(dialog, IDC_PDF_REMEMBER, BST_CHECKED);
        check->passed = true;
        SendMessageW(dialog, WM_COMMAND, IDOK, 0);
    }
}

bool ExerciseNavigation(FbePrint::PrintNode book)
{
    using Kind = FbePrint::PrintNodeKind;
    const auto title = [](const wchar_t* text) -> FbePrint::PrintNode {
        return {Kind::Title, L"title", {}, {}, {
            {Kind::Paragraph, L"p", {}, {}, {{Kind::Text, {}, text, {}, {}}}},
        }};
    };
    auto& chapter = book.children[1].children.front();
    chapter.children.insert(chapter.children.begin(), title(L"Глава"));
    chapter.children[1].children.front().children.push_back({Kind::Image, L"image", {},
        {{L"href", L"http://www.w3.org/1999/xlink", L"#test-icon"}}, {}});
    chapter.children.push_back({Kind::Section, L"section", {}, {}, {
        title(L"Подраздел"),
        {Kind::Paragraph, L"p", {}, {}, {
            {Kind::Code, L"code", {}, {}, {{Kind::Text, {}, L"Wi  m0", {}, {}}}},
            {Kind::Link, L"a", {}, {{L"href", L"http://www.w3.org/1999/xlink", L"https://example.test/"}}, {
                {Kind::Text, {}, L" Адрес", {}, {}},
            }},
            {Kind::Link, L"a", {}, {{L"href", L"http://www.w3.org/1999/xlink", L"#absent"}}, {
                {Kind::Text, {}, L" Пропуск", {}, {}},
            }},
        }},
    }});
    book.children.push_back({Kind::Binary, L"binary", {},
        {{L"id", {}, L"test-icon"}, {L"content-type", {}, L"image/png"}}, {
            {Kind::Text, {}, L"iVBORw0KGgoAAAANSUhEUgAAABAAAAAICAIAAAB/FOjAAAAAGElEQVR4n"
                L"GM8JaXGQApgIkk1w6gGBqIAAKO3ARqyxbRwAAAAAElFTkSuQmCC", {}, {}},
        }});
    FbePrint::PrintSettings settings;
    auto saved = FbePrint::DefaultBookLayout();
    if (settings.Load(saved) != S_OK)
        return false;
    DialogCheck current{};
    check = &current;
    const auto timer = SetTimer(nullptr, 0, 50, CheckNavigationDialog);
    if (!timer)
        return false;
    FbePrint::PrintBookPlan plan;
    const auto result = FbePrint::ShowPrintPreviewDialog(GetModuleHandleW(nullptr), nullptr, book,
        FbePrint::DefaultBookLayout(), plan, settings);
    KillTimer(nullptr, timer);
    if (!current.passed || result != S_OK || plan.pages.size() < 2 || plan.blocks.size() < 2 ||
        plan.folios.empty() || !plan.folios.front() || !plan.blocks[1].toc || plan.includeBookmarks ||
        plan.invalidLinkTargets != 1 || std::any_of(plan.linkTargets.begin(), plan.linkTargets.end(),
            [](const FbePrint::PrintLinkTarget& link) { return !link.uri.empty(); }))
        return false;
    std::size_t contentsRows = 0;
    std::size_t inlineImages = 0;
    for (const auto& block : plan.blocks) {
        contentsRows += block.toc.has_value() ? 1U : 0U;
        for (const auto& line : block.inlineImages)
            inlineImages += line.size();
    }
    std::string contentsTitle, firstNumber;
    for (const auto& line : plan.blocks.front().glyphs) {
        for (const auto& run : line) {
            if (run.points != 17)
                return false;
            contentsTitle += run.utf8;
        }
    }
    const auto& folio = *plan.folios.front();
    for (const auto& run : folio.glyphs)
        firstNumber += run.utf8;
    if (plan.runningHeaders.size() != plan.pages.size() || plan.runningHeaders.front() || !plan.runningHeaders[1])
        return false;
    std::string firstHeader;
    for (const auto& run : plan.runningHeaders[1]->glyphs)
        firstHeader += run.utf8;
    return contentsRows == 1 && inlineImages == 1 && contentsTitle == u8"Указатель глав" && firstNumber == "17" &&
        firstHeader == u8"Л 18" &&
        folio.top < plan.pages.front().geometry.top &&
        FbePrint::PrintSettings().Load(saved) == S_OK && saved.navigation.includeToc &&
        !saved.navigation.includeBookmarks && !saved.activeExternalLinks &&
        saved.navigation.tocDepth == 1 && saved.navigation.tocTitle == L"Указатель глав" &&
        saved.navigation.includePageNumbers && saved.navigation.pageNumberStart == 17 &&
        saved.navigation.folioPosition == FbePrint::FolioPosition::TopOuter &&
        saved.headingFont.family == L"Arial" && saved.headingFont.points == 17 &&
        saved.quoteFont.family == L"Georgia" && saved.quoteFont.points == 12.5 &&
        saved.footnoteFont.family == L"Courier New" && saved.footnoteFont.points == 8 &&
        saved.navigation.evenPageHeader == L"Л {page}" && saved.navigation.oddPageHeader == L"П {chapter}" &&
        saved.navigation.headerOnChapterStart;
}

void CALLBACK CheckPresetDialog(HWND, UINT, UINT_PTR, DWORD)
{
    HWND dialog = nullptr;
    EnumThreadWindows(GetCurrentThreadId(), FindPreview, reinterpret_cast<LPARAM>(&dialog));
    if (++check->ticks > 120) {
        if (dialog)
            EndDialog(dialog, IDCANCEL);
        else
            PostQuitMessage(0);
        return;
    }
    if (!dialog || !IsWindowEnabled(GetDlgItem(dialog, IDOK)))
        return;
    if (check->step++ == 0) {
        SendMessageW(dialog, WM_COMMAND, IDM_PDF_PRESET_ECONOMY_GRAY, 0);
        return;
    }
    check->passed = SendDlgItemMessageW(dialog, IDC_PDF_PAPER, CB_GETCURSEL, 0, 0) == 0 &&
        !IsWindowEnabled(GetDlgItem(dialog, IDC_PDF_CHAPTER_LEVEL)) &&
        IsDlgButtonChecked(dialog, IDC_PDF_IMAGE_GRAY) == BST_CHECKED &&
        IsDlgButtonChecked(dialog, IDC_PDF_IMAGE_WHITE) == BST_CHECKED &&
        IsDlgButtonChecked(dialog, IDC_PDF_MIRROR) == BST_UNCHECKED &&
        IsDlgButtonChecked(dialog, IDC_PDF_CONTENTS) == BST_CHECKED &&
        IsDlgButtonChecked(dialog, IDC_PDF_NUMBERS) == BST_CHECKED;
    CheckDlgButton(dialog, IDC_PDF_REMEMBER, BST_CHECKED);
    SendMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
}

bool ExercisePresets(const FbePrint::PrintNode& book, const std::filesystem::path& remembered)
{
    FbePrint::PrintSettings settings;
    DialogCheck current{};
    check = &current;
    const auto timer = SetTimer(nullptr, 0, 50, CheckPresetDialog);
    if (!timer)
        return false;
    FbePrint::PrintBookPlan plan;
    const auto result = FbePrint::ShowPrintPreviewDialog(GetModuleHandleW(nullptr), nullptr, book,
        FbePrint::DefaultBookLayout(), plan, settings);
    KillTimer(nullptr, timer);
    if (result != HRESULT_FROM_WIN32(ERROR_CANCELLED) || !current.passed ||
        !plan.pages.empty() || std::filesystem::exists(remembered))
        return false;

    auto options = FbePrint::MakePrintPreset(FbePrint::PrintPreset::BookSixByNine);
    options.headingFont = {L"Arial", 16.25f};
    options.chapterBreakLevel = 3;
    options.navigation.evenPageHeader = L"Л {page}";
    options.navigation.tocTitle.clear();
    const auto path = remembered.parent_path().parent_path() / L"print-profile-test.json";
    std::filesystem::create_directories(path.parent_path());
    if (FbePrint::SavePrintProfile(path, options) != S_OK ||
        SUCCEEDED(FbePrint::SavePrintProfile(path, FbePrint::DefaultBookLayout())))
        return false;
    auto loaded = FbePrint::DefaultBookLayout();
    loaded.navigation.tocTitle = L"Старое оглавление";
    if (FbePrint::LoadPrintProfile(path, loaded) != S_OK || loaded.page.format != FbePrint::PageFormat::SixByNine ||
        loaded.paragraphIndentMm != 5 || !loaded.navigation.includeToc || !loaded.page.margins.mirror ||
        !loaded.navigation.tocTitle.empty() || loaded.headingFont.family != L"Arial" ||
        loaded.headingFont.points != 16.25f || loaded.chapterBreakLevel != 3 ||
        loaded.navigation.evenPageHeader != L"Л {page}")
        return false;
    const auto invalid = path.parent_path() / L"wrong-converter-test.json";
    std::ofstream file(invalid, std::ios::binary);
    file << R"({"schemaVersion":1,"converters":{"import-mobi":{"ImportImages":1}}})";
    file.close();
    return file.good() && FAILED(FbePrint::LoadPrintProfile(invalid, loaded)) &&
        loaded.page.format == FbePrint::PageFormat::SixByNine && !std::filesystem::exists(remembered);
}

struct ProfilePickerCheck {
    std::filesystem::path path;
    unsigned step = 0;
    unsigned ticks = 0;
    bool folderRequested = false;
};

ProfilePickerCheck* profilePicker = nullptr;

void CALLBACK CheckProfilePicker(HWND, UINT, UINT_PTR, DWORD)
{
    auto& test = *profilePicker;
    const auto chooser = ModernFileDialog::DialogWindowOnThread();
    HWND dialog = nullptr;
    EnumThreadWindows(GetCurrentThreadId(), FindPreview, reinterpret_cast<LPARAM>(&dialog));
    if (++test.ticks > 300) {
        if (test.ticks == 301)
            std::fwprintf(stderr, L"Print profile picker timed out at step %u: %ls\n", test.step, test.path.c_str());
        if (chooser)
            PostMessageW(chooser, WM_COMMAND, IDCANCEL, 0);
        else if (dialog) {
            const auto popup = GetLastActivePopup(dialog);
            if (popup != dialog)
                PostMessageW(popup, WM_CLOSE, 0, 0);
            else
                EndDialog(dialog, IDCANCEL);
        }
        return;
    }
    if (chooser) {
        if (test.step != 1 && test.step != 3 && test.step != 5)
            return;
        auto* picker = reinterpret_cast<IFileDialog*>(
            GetPropW(ModernFileDialog::ScopeWindow(), L"FBE.ScopeDialog"));
        if (!picker)
            return;
        if (!test.folderRequested) {
            ATL::CComPtr<IShellItem> folder;
            if (SUCCEEDED(ModernFileDialog::CreateShellItemFromPath(test.path.parent_path().c_str(), &folder)))
                test.folderRequested = SUCCEEDED(picker->SetFolder(folder));
            return;
        }
        ATL::CComPtr<IShellItem> current;
        ATL::CComHeapPtr<wchar_t> folderPath;
        if (FAILED(picker->GetFolder(&current)) || FAILED(current->GetDisplayName(SIGDN_FILESYSPATH, &folderPath)) ||
            std::filesystem::path(static_cast<const wchar_t*>(folderPath)) != test.path.parent_path() ||
            FAILED(picker->SetFileName(test.path.filename().c_str())))
            return;
        const auto button = test.step == 3 ? IDCANCEL : IDOK;
        test.folderRequested = false;
        ++test.step;
        PostMessageW(chooser, WM_COMMAND, button, 0);
        return;
    }
    if (!dialog || ModernFileDialog::IsShowingOnCurrentThread() || !IsWindowEnabled(GetDlgItem(dialog, IDOK)))
        return;
    const auto paper = SendDlgItemMessageW(dialog, IDC_PDF_PAPER, CB_GETCURSEL, 0, 0);
    switch (test.step) {
    case 0:
        SetDlgItemTextW(dialog, IDC_PDF_GUTTER, L"4,25");
        test.step = 1;
        PostMessageW(dialog, WM_COMMAND, IDM_PDF_SAVE_PROFILE, 0);
        break;
    case 2:
        if (std::filesystem::exists(test.path)) {
            test.step = 3;
            SendMessageW(dialog, WM_COMMAND, IDM_PDF_PRESET_OFFICE_A4, 0);
            PostMessageW(dialog, WM_COMMAND, IDM_PDF_LOAD_PROFILE, 0);
        }
        break;
    case 4:
        if (paper == 0) {
            test.step = 5;
            PostMessageW(dialog, WM_COMMAND, IDM_PDF_LOAD_PROFILE, 0);
        }
        break;
    case 6:
        if (paper == 5) {
            test.step = 7;
            PostMessageW(dialog, WM_COMMAND, IDOK, 0);
        }
        break;
    }
}

bool ExerciseProfilePicker(const FbePrint::PrintNode& book, const std::filesystem::path& remembered)
{
    const auto initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(initialized))
        return false;
    struct Apartment { ~Apartment() { CoUninitialize(); } } apartment;
    auto options = FbePrint::MakePrintPreset(FbePrint::PrintPreset::BookSixByNine);
    ProfilePickerCheck test{std::filesystem::absolute(remembered.parent_path().parent_path()) / L"Печатный профиль.json"};
    std::filesystem::create_directories(test.path.parent_path());
    profilePicker = &test;
    const auto timer = SetTimer(nullptr, 0, 50, CheckProfilePicker);
    if (!timer)
        return false;
    FbePrint::PrintSettings settings;
    FbePrint::PrintBookPlan plan;
    const auto result = FbePrint::ShowPrintPreviewDialog(GetModuleHandleW(nullptr), nullptr, book,
        options, plan, settings);
    KillTimer(nullptr, timer);
    profilePicker = nullptr;
    auto saved = FbePrint::DefaultBookLayout();
    if (result != S_OK || test.step != 7 || plan.pages.empty() || std::filesystem::exists(remembered) ||
        FbePrint::LoadPrintProfile(test.path, saved) != S_OK || saved.page.format != FbePrint::PageFormat::SixByNine ||
        saved.page.margins.gutter != 4.25 || !saved.page.margins.mirror)
        return false;
    const auto& page = plan.pages.front().geometry;
    const auto expected = FbePrint::MakePageGeometry(saved.page, 1);
    if (!expected || page.paper.width != expected->paper.width || page.paper.height != expected->paper.height ||
        page.left != expected->left || page.right != expected->right)
        return false;
    const auto output = test.path.parent_path() / L"profile-picker.pdf";
    return FbePrint::WritePrintPdf(plan, output.c_str(), false) == S_OK;
}

bool CheckInstalledSettings()
{
    const auto root = DeploymentContext::TestRegistryPath();
    if (root.empty() || !DeploymentContext::RegistryPersistenceAllowed())
        return false;
    const auto keyPath = root + L"\\Software\\FBETeam\\FictionBook Editor Next\\ExportPDF";
    ATL::CRegKey key;
    if (key.Open(HKEY_CURRENT_USER, root.c_str(), KEY_READ) != ERROR_FILE_NOT_FOUND)
        return false;
    FbePrint::PrintSettings settings;
    auto options = FbePrint::DefaultBookLayout();
    if (settings.Load(options) != S_OK || options.page.format != FbePrint::PageFormat::A5 ||
        key.Open(HKEY_CURRENT_USER, keyPath.c_str(), KEY_READ) != ERROR_FILE_NOT_FOUND)
        return false;
    options.page.format = FbePrint::PageFormat::Letter;
    options.text.lineSpacing = 1.375;
    options.navigation.tocTitle = L"Главы";
    options.notes = FbePrint::PrintNotesMode::Endnotes;
    auto read = FbePrint::DefaultBookLayout();
    if (settings.Save(options) != S_OK || FbePrint::PrintSettings().Load(read) != S_OK ||
        read.page.format != options.page.format || read.text.lineSpacing != options.text.lineSpacing ||
        read.navigation.tocTitle != options.navigation.tocTitle || read.notes != options.notes)
        return false;
    wchar_t stored[16]{};
    ULONG length = _countof(stored);
    if (key.Open(HKEY_CURRENT_USER, keyPath.c_str(), KEY_READ) != ERROR_SUCCESS ||
        key.QueryStringValue(L"LineSpacing", stored, &length) != ERROR_SUCCESS || std::wcscmp(stored, L"1.375"))
        return false;
    key.Close();
    const auto defaults = FbePrint::DefaultBookLayout();
    read = defaults;
    return settings.Save(defaults) == S_OK && FbePrint::PrintSettings().Load(read) == S_OK &&
        read.navigation.tocTitle.empty() && read.page.format == defaults.page.format &&
        !std::filesystem::exists(std::filesystem::path(DeploymentContext::SettingsDirectory()) / L"Plugins/export-pdf.json");
}

bool CheckResultDialog()
{
    using FbePrint::PrintResultAction;
    constexpr struct { int command; PrintResultAction action; } cases[]{
        {IDCANCEL, PrintResultAction::Close},
        {IDC_PDF_RESULT_OPEN_PDF, PrintResultAction::OpenPdf},
        {IDC_PDF_RESULT_OPEN_FOLDER, PrintResultAction::OpenFolder},
    };
    const std::filesystem::path destination = L"C:\\Проверка пути\\готовая книга.pdf";
    static int command = 0;
    static bool valid = false;
    static unsigned ticks = 0;
    for (const auto& test : cases) {
        command = test.command;
        valid = false;
        ticks = 0;
        const auto timer = SetTimer(nullptr, 0, 50, [](HWND, UINT, UINT_PTR, DWORD) {
            if (++ticks > 120)
                std::exit(3);
            const auto dialog = FindWindowW(L"#32770", L"PDF сохранён");
            if (!dialog)
                return;
            wchar_t path[256]{};
            GetDlgItemTextW(dialog, IDC_PDF_RESULT_PATH, path, _countof(path));
            valid = std::wcscmp(path, L"C:\\Проверка пути\\готовая книга.pdf") == 0 &&
                LOWORD(SendMessageW(dialog, DM_GETDEFID, 0, 0)) == IDCANCEL &&
                IsWindowEnabled(GetDlgItem(dialog, IDC_PDF_RESULT_OPEN_PDF)) &&
                IsWindowEnabled(GetDlgItem(dialog, IDC_PDF_RESULT_OPEN_FOLDER));
            SendMessageW(dialog, WM_COMMAND, static_cast<WPARAM>(command), 0);
        });
        if (!timer)
            return false;
        const auto action = FbePrint::ChoosePrintResultAction(GetModuleHandleW(nullptr), nullptr, destination);
        KillTimer(nullptr, timer);
        if (!valid || action != test.action)
            return false;
    }
    return true;
}

}

static bool CheckFontEmbedding(const wchar_t* restricted, const wchar_t* printable,
    const std::filesystem::path& output)
{
    using namespace FbePrint;
    ATL::CComPtr<IDWriteFactory> factory;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory),
        reinterpret_cast<IUnknown**>(&factory.p))))
        return false;
    PrintBookPlan plan;
    for (const auto* path : {printable, restricted}) {
        ATL::CComPtr<IDWriteFontFile> file;
        PrintGlyphRun run{};
        if (FAILED(factory->CreateFontFileReference(path, nullptr, &file)))
            return false;
        IDWriteFontFile* files[] = {file};
        if (FAILED(factory->CreateFontFace(DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, files, 0,
            DWRITE_FONT_SIMULATIONS_NONE, &run.font)))
            return false;
        const UINT32 codePoint = L'A';
        UINT16 glyph = 0;
        if (FAILED(run.font->GetGlyphIndices(&codePoint, 1, &glyph)) || !glyph)
            return false;
        run.points = 12;
        run.utf8 = "A";
        run.glyphs.push_back({glyph, 0, 0});
        run.clusters.push_back({1, 1});
        PrintContentBlock block{};
        block.lines.push_back({0, 1, 0, 0, 12, 16, false});
        block.glyphs.push_back({std::move(run)});
        const auto geometry = MakePageGeometry({}, plan.pages.size() + 1);
        plan.pages.push_back({*geometry, false, {{plan.blocks.size(), 0, 1, geometry->top, 16}}, {}});
        plan.blocks.push_back(std::move(block));
    }

    const std::string sentinel = "prior PDF";
    {
        std::ofstream file(output, std::ios::binary);
        if (!(file << sentinel))
            return false;
    }
    if (CheckPrintFontEmbedding(*factory, plan) != PrintFontCannotEmbed ||
        WritePrintPdf(plan, output.c_str(), true) != PrintFontCannotEmbed)
        return false;
    {
        std::ifstream file(output, std::ios::binary);
        const std::string contents{std::istreambuf_iterator<char>(file), {}};
        if (contents != sentinel)
            return false;
    }
    plan.pages.pop_back();
    return CheckPrintFontEmbedding(*factory, plan) == S_OK &&
        WritePrintPdf(plan, output.c_str(), true) == S_OK;
}

int wmain(int argc, wchar_t** argv)
{
    if (argc == 4 && std::wstring_view(argv[1]) == L"--reference-fonts") {
        if (!CheckReferenceFonts(argv[2], argv[3])) {
            std::fputs("Print PDF reference fonts check failed\n", stderr);
            return 1;
        }
        std::puts("Private serif, sans and monospaced fonts in print PDF: PASS");
        return 0;
    }
    if (argc == 5 && std::wstring_view(argv[1]) == L"--embedding") {
        if (!CheckFontEmbedding(argv[2], argv[3], argv[4])) {
            std::fputs("Print PDF font embedding check failed\n", stderr);
            return 1;
        }
        std::puts("PDF font embedding, late-page rejection and destination preservation: PASS");
        return 0;
    }
    if (argc == 2 && std::wstring_view(argv[1]) == L"--installed") {
        if (!CheckInstalledSettings()) {
            std::fputs("Isolated installed PDF settings check failed\n", stderr);
            return 1;
        }
        std::puts("PDF settings in isolated installed registry: PASS");
        return 0;
    }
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
            {Kind::Section, L"section", {}, {}, {
                {Kind::Paragraph, L"p", {}, {}, {{Kind::Text, {}, L"Текст для печати.", {}, {}}}},
            }},
        }});
    FbePrint::PrintNode description{Kind::Description, L"description", {}, {}, {
        {Kind::Metadata, L"title-info", {}, {}, {
            {Kind::Metadata, L"book-title", {}, {}, {{Kind::Text, {}, L"Тестовая книга", {}, {}}}},
        }},
    }};
    const FbePrint::PrintNode book{Kind::Book, L"FictionBook", {}, {}, {std::move(description), std::move(body)}};
    const auto saved = std::filesystem::path(DeploymentContext::SettingsDirectory()) / L"Plugins/export-pdf.json";
    if (argc == 2 && std::wstring_view(argv[1]) == L"--localized-options") {
        const bool passed = ExerciseLocalizedPreview(book);
        SetThreadDesktop(original);
        CloseDesktop(desktop);
        if (passed)
            std::puts("PDF preview captions and choices in all 12 locales: PASS");
        return passed ? 0 : 1;
    }
    if (argc == 2 && std::wstring_view(argv[1]) == L"--profile-picker") {
        const bool passed = ExerciseProfilePicker(book, saved);
        SetThreadDesktop(original);
        CloseDesktop(desktop);
        if (!passed)
            return 1;
        std::puts("Native print profile picker save, cancel and reload: PASS");
        return 0;
    }
    auto defaults = FbePrint::DefaultBookLayout();
    FbePrint::PrintSettings stale;
    auto reloaded = defaults;
    const bool passed = stale.Load(defaults) == S_OK && ExercisePresets(book, saved) && Exercise(book, true) &&
        !std::filesystem::exists(saved) && Exercise(book, false) && std::filesystem::exists(saved) &&
        stale.Save(defaults) == HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH) &&
        FbePrint::PrintSettings().Load(reloaded) == S_OK &&
        reloaded.page.format == FbePrint::PageFormat::A6 && reloaded.page.landscape &&
        reloaded.page.margins.gutter == 3.125 && reloaded.text.family == L"Arial" &&
        reloaded.text.fontPoints == 10.5f && reloaded.text.lineSpacing == 1.75 &&
        reloaded.text.codeFamily == L"Courier New" && reloaded.text.codePoints == 9.5f &&
        reloaded.paragraphIndentMm == 3.5 && reloaded.paragraphSpacingPt == 7.5 && reloaded.justifyBody &&
        reloaded.chapterBreak == FbePrint::BreakBefore::Recto && reloaded.chapterBreakLevel == 2 &&
        reloaded.navigation.includeTitlePage &&
        reloaded.navigation.tocTitle == L"Содержание книги" &&
        reloaded.navigation.includeAnnotation && reloaded.navigation.includeSeries &&
        reloaded.navigation.includePublicationInfo &&
        reloaded.images.quality == FbePrint::PrintImageQuality::Balanced &&
        reloaded.images.grayscale && reloaded.images.whiteBackground && ExerciseNavigation(book) &&
        ExerciseLargePreview(book) && CheckResultDialog() && ExerciseLocalizedPreview(book);
    SetThreadDesktop(original);
    CloseDesktop(desktop);
    if (!passed)
        return 1;
    std::puts("Preview, typography, portable settings roundtrip, cancellation and revision check: PASS");
    std::puts("PDF preview captions and choices in all 12 locales: PASS");
    return 0;
}
