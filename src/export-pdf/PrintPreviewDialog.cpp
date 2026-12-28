#include "PrintPreviewDialog.h"
#include "PrintPreview.h"
#include "PrintLayoutWorker.h"
#include "PrintPdfWriter.h"
#include "PrintFrontMatter.h"
#include "PrintProfile.h"
#include "PrintSettings.h"
#include "PreviewResources.h"
#include "../common/ModernFileDialog.h"
#include "../common/PluginWindowPlacement.h"
#include "../common/RuntimeLocalizationCommon.h"
#include "../common/win32/WindowDpi.h"

#include <commctrl.h>
#include <windowsx.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <new>
#include <initializer_list>

namespace FbePrint {
namespace {

constexpr int Padding = 12;
constexpr int Gutter = 14;
constexpr UINT RenderMessage = WM_APP + 17;
constexpr UINT_PTR CanvasSubclass = 1;
constexpr UINT_PTR LayoutTimer = 12;
constexpr ULONGLONG LayoutDebounceMs = 180;
constexpr std::array<int, 7> ZoomLevels{0, 25, 50, 75, 100, 150, 200};
constexpr std::array<PageFormat, 7> Papers{PageFormat::A4, PageFormat::A5, PageFormat::A6,
    PageFormat::B5Iso, PageFormat::Letter, PageFormat::SixByNine, PageFormat::Custom};
constexpr std::array<PrintNotesMode, 3> NotesModes{PrintNotesMode::SourceOrder,
    PrintNotesMode::Footnotes, PrintNotesMode::Endnotes};
constexpr std::array<BreakBefore, 3> ChapterBreaks{BreakBefore::None, BreakBefore::NewPage, BreakBefore::Recto};
constexpr std::array<PrintImageQuality, 3> ImageQualities{PrintImageQuality::Original, PrintImageQuality::Balanced,
    PrintImageQuality::Print};
constexpr std::array<FolioPosition, 4> FolioPositions{FolioPosition::BottomCenter, FolioPosition::BottomOuter,
    FolioPosition::TopCenter, FolioPosition::TopOuter};
constexpr std::size_t FontFamilyLimit = 128;
constexpr std::size_t TocTitleLimit = 200;

constexpr struct PresetMenuItem {
    UINT command;
    PrintPreset preset;
    const wchar_t* key;
    const wchar_t* label;
} PresetMenuItems[]{
    {IDM_PDF_PRESET_BOOK_A5, PrintPreset::BookA5, L"fbe.export_pdf.profile_book_a5", L"A5 book (duplex)"},
    {IDM_PDF_PRESET_OFFICE_A4, PrintPreset::OfficeA4, L"fbe.export_pdf.profile_office_a4", L"A4 office printing"},
    {IDM_PDF_PRESET_BOOK_6X9, PrintPreset::BookSixByNine, L"fbe.export_pdf.profile_book_6x9", L"6 × 9 in book"},
    {IDM_PDF_PRESET_ECONOMY_GRAY, PrintPreset::EconomyGray, L"fbe.export_pdf.profile_economy", L"Economy grayscale"},
};

struct DialogState {
    PrintLayoutWorker worker;
    BookLayoutOptions baseline;
    PrintSettings& settings;
    const std::function<bool()>& cancelled;
    std::optional<BookLayoutOptions> submitted;
    PrintBookPlan plan;
    std::uint64_t revision = 0;
    ULONGLONG due = 0;
    bool pending = false;
    bool updating = false;
    std::map<std::wstring, ATL::CStringW> strings;
    HWND canvas = nullptr;
    std::size_t selected = 0;
    std::size_t first = 0;
    std::size_t last = 0;
    int zoom = 0;
    bool spread = false;
    bool margins = false;
    bool rendered = false;
    bool scheduled = false;
    bool resetScroll = false;
    HRESULT error = S_OK;
    unsigned group = 0;
    int parameterScroll = 0;
    bool placementReady = false;
    SIZE extent{};
    std::array<std::optional<std::size_t>, 2> pages;
    std::array<PrintPreviewBitmap, 2> tiles;
    std::array<POINT, 2> tileOrigins{};
};


struct ParameterControl { int id; int x; int y; };
const std::initializer_list<ParameterControl> ParameterGroups[]{
    {
        {IDC_PDF_PAPER_LABEL, 8, 41},
        {IDC_PDF_PAPER, 8, 53},
        {IDC_PDF_CUSTOM_LABEL, 8, 71},
        {IDC_PDF_CUSTOM_WIDTH, 8, 83},
        {IDC_PDF_CUSTOM_HEIGHT, 83, 83},
        {IDC_PDF_LANDSCAPE, 8, 102},
        {IDC_PDF_MIRROR, 8, 118},
        {IDC_PDF_MARGINS_LABEL, 8, 135},
        {IDC_PDF_TOP, 8, 147},
        {IDC_PDF_BOTTOM, 83, 147},
        {IDC_PDF_EDGES_LABEL, 8, 165},
        {IDC_PDF_INNER, 8, 177},
        {IDC_PDF_OUTER, 83, 177},
        {IDC_PDF_GUTTER_LABEL, 8, 197},
        {IDC_PDF_GUTTER, 108, 195},
    },
    {
        {IDC_PDF_FONT_FAMILY_LABEL, 8, 41},
        {IDC_PDF_FONT_FAMILY, 8, 53},
        {IDC_PDF_BODY_SIZE_LABEL, 8, 73},
        {IDC_PDF_BODY_SIZE, 108, 71},
        {IDC_PDF_LINE_SPACING_LABEL, 8, 91},
        {IDC_PDF_LINE_SPACING, 108, 89},
        {IDC_PDF_PARAGRAPH_INDENT_LABEL, 8, 109},
        {IDC_PDF_PARAGRAPH_INDENT, 108, 107},
        {IDC_PDF_PARAGRAPH_SPACING_LABEL, 8, 127},
        {IDC_PDF_PARAGRAPH_SPACING, 108, 125},
        {IDC_PDF_BODY_ALIGNMENT_LABEL, 8, 145},
        {IDC_PDF_BODY_ALIGNMENT, 8, 157},
        {IDC_PDF_CODE_FONT_LABEL, 8, 176},
        {IDC_PDF_CODE_FONT, 8, 188},
        {IDC_PDF_CODE_SIZE_LABEL, 8, 208},
        {IDC_PDF_CODE_SIZE, 108, 206},
        {IDC_PDF_FONT_STYLES, 8, 224},
    },
    {
        {IDC_PDF_COVER, 8, 41},
        {IDC_PDF_TITLE_PAGE, 8, 56},
        {IDC_PDF_SERIES, 8, 71},
        {IDC_PDF_PUBLICATION, 8, 86},
        {IDC_PDF_ANNOTATION, 8, 101},
        {IDC_PDF_CONTENTS, 8, 116},
        {IDC_PDF_TOC_TITLE_LABEL, 8, 133},
        {IDC_PDF_TOC_TITLE, 8, 145},
        {IDC_PDF_TOC_DEPTH_LABEL, 8, 164},
        {IDC_PDF_TOC_DEPTH, 108, 162},
        {IDC_PDF_CHAPTER_BREAK_LABEL, 8, 182},
        {IDC_PDF_CHAPTER_BREAK, 8, 194},
        {IDC_PDF_CHAPTER_LEVEL_LABEL, 113, 182},
        {IDC_PDF_CHAPTER_LEVEL, 113, 194},
        {IDC_PDF_NOTES_LABEL, 8, 213},
        {IDC_PDF_NOTES, 8, 225},
    },
    {
        {IDC_PDF_NUMBERS, 8, 41},
        {IDC_PDF_FOLIO_START_LABEL, 8, 61},
        {IDC_PDF_FOLIO_START, 108, 59},
        {IDC_PDF_FOLIO_POSITION_LABEL, 8, 79},
        {IDC_PDF_FOLIO_POSITION, 8, 91},
        {IDC_PDF_RUNNING_HEADERS, 8, 110},
    },
    {
        {IDC_PDF_IMAGE_QUALITY_LABEL, 8, 41},
        {IDC_PDF_IMAGE_QUALITY, 8, 53},
        {IDC_PDF_IMAGE_GRAY, 8, 76},
        {IDC_PDF_IMAGE_WHITE, 8, 93},
    },
    {
        {IDC_PDF_ADVANCED, 8, 41},
    },
};

RECT DialogUnits(HWND window, int x, int y, int width, int height)
{
    RECT rect{x, y, x + width, y + height};
    MapDialogRect(window, &rect);
    return rect;
}

void Place(HWND dialog, int id, int x, int y, int width, int height)
{
    const auto rect = DialogUnits(dialog, x, y, width, height);
    SetWindowPos(GetDlgItem(dialog, id), nullptr, rect.left, rect.top,
        rect.right - rect.left, rect.bottom - rect.top,
        SWP_NOZORDER | SWP_NOACTIVATE | (width > 0 && height > 0 ? 0 : SWP_NOSIZE));
}

void Arrange(HWND dialog, DialogState& state)
{
    RECT client{};
    GetClientRect(dialog, &client);
    const auto base = DialogUnits(dialog, 0, 0, 4, 8);
    if (!base.right || !base.bottom)
        return;
    const int width = MulDiv(client.right, 4, base.right);
    const int height = MulDiv(client.bottom, 8, base.bottom);
    constexpr int panelTop = 41;
    const int panelBottom = (std::max)(panelTop + 16, height - 58);
    const int pageHeight = panelBottom - panelTop;
    const auto& group = ParameterGroups[state.group];
    const int content = (group.end() - 1)->y + 22 - panelTop;
    state.parameterScroll = std::clamp(state.parameterScroll, 0, (std::max)(0, content - pageHeight));
    const auto bar = GetDlgItem(dialog, IDC_PDF_PARAMETERS_SCROLL);
    Place(dialog, IDC_PDF_PARAMETERS_SCROLL, 157, panelTop, 10, pageHeight);
    SCROLLINFO scroll{sizeof(scroll), SIF_RANGE | SIF_PAGE | SIF_POS, 0, content - 1,
        static_cast<UINT>(pageHeight), state.parameterScroll, 0};
    SetScrollInfo(bar, SB_CTL, &scroll, TRUE);
    ShowWindow(bar, content > pageHeight ? SW_SHOWNA : SW_HIDE);
    for (unsigned index = 0; index < std::size(ParameterGroups); ++index) {
        for (const auto& item : ParameterGroups[index]) {
            const int y = item.y - state.parameterScroll;
            const auto control = GetDlgItem(dialog, item.id);
            const bool show = index == state.group && y >= panelTop && y + 15 <= panelBottom;
            if (show)
                Place(dialog, item.id, item.x, y, 0, 0);
            ShowWindow(control, show ? SW_SHOWNA : SW_HIDE);
        }
    }

    constexpr int previewLeft = 173;
    const int previewWidth = (std::max)(80, width - previewLeft - 8);
    const bool compact = previewWidth < 338;
    const bool narrow = previewWidth < 224;
    const int viewRow = compact ? 25 : 7;
    const int zoomRow = narrow ? 43 : viewRow;
    const int previewTop = (std::max)(viewRow, zoomRow) + 19;
    const int toggleX = compact ? previewLeft : previewLeft + 133;
    const int zoomX = narrow ? previewLeft : previewLeft + previewWidth - 94;

    Place(dialog, IDC_PDF_PREV, previewLeft, 7, 42, 14);
    Place(dialog, IDC_PDF_NEXT, previewLeft + 46, 7, 42, 14);
    Place(dialog, IDC_PDF_PAGENUM, previewLeft + 93, 9, 38, 12);
    Place(dialog, IDC_PDF_SPREAD, toggleX, viewRow, 69, 14);
    Place(dialog, IDC_PDF_MARGINS, toggleX + 70, viewRow, 57, 14);
    Place(dialog, IDC_PDF_ZOOM_LABEL, zoomX, zoomRow + 2, 39, 12);
    Place(dialog, IDC_PDF_ZOOM, zoomX + 40, zoomRow, 54, 105);
    Place(dialog, IDC_PDF_CANVAS, previewLeft, previewTop, previewWidth,
        (std::max)(18, panelBottom - previewTop));

    Place(dialog, IDC_PDF_STATUS, 8, height - 51, (std::max)(105, width - 126), 25);
    Place(dialog, IDC_PDF_LAYOUT_ACTION, width - 115, height - 53, 107, 15);
    Place(dialog, IDC_PDF_REMEMBER, 8, height - 23, (std::max)(90, width - 168), 14);
    Place(dialog, IDOK, width - 155, height - 24, 77, 16);
    Place(dialog, IDCANCEL, width - 73, height - 24, 65, 16);
}

LPCWSTR Text(const DialogState& state, const wchar_t* key, const wchar_t* fallback)
{
    const auto value = state.strings.find(key);
    return value == state.strings.end() ? fallback : value->second.GetString();
}

void FillFontFamilies(HWND combo, bool monospacedOnly = false)
{
    ATL::CComPtr<IDWriteFactory> factory;
    ATL::CComPtr<IDWriteFontCollection> collection;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(&factory.p))) ||
        FAILED(factory->GetSystemFontCollection(&collection)))
        return;
    const auto locale = FbeRuntimeLocalization::GetPreferredRuntimeLocaleName();
    const auto count = collection->GetFontFamilyCount();
    for (UINT32 i = 0; i < count; ++i) {
        ATL::CComPtr<IDWriteFontFamily> family;
        ATL::CComPtr<IDWriteLocalizedStrings> names;
        if (FAILED(collection->GetFontFamily(i, &family)) || (monospacedOnly && !IsMonospacedFamily(*family)) ||
            FAILED(family->GetFamilyNames(&names)))
            continue;
        UINT32 index = 0;
        BOOL found = FALSE;
        if (FAILED(names->FindLocaleName(locale.GetString(), &index, &found)) || !found) {
            if (FAILED(names->FindLocaleName(L"en-US", &index, &found)) || !found)
                index = 0;
        }
        wchar_t name[FontFamilyLimit + 1]{};
        if (SUCCEEDED(names->GetString(index, name, _countof(name))))
            SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name));
    }
}

void QueueRender(HWND dialog, DialogState& state, bool preserveScroll = false)
{
    state.rendered = false;
    EnableWindow(GetDlgItem(dialog, IDOK), FALSE);
    if (state.plan.pages.empty())
        return;
    state.resetScroll = state.resetScroll || !preserveScroll;
    if (!state.scheduled) {
        state.scheduled = PostMessageW(dialog, RenderMessage, 0, 0) != FALSE;
        if (!state.scheduled)
            EndDialog(dialog, -2);
    }
}

void SetNumber(HWND dialog, int id, double value)
{
    char buffer[48];
    const auto number = std::to_chars(buffer, buffer + sizeof(buffer), value);
    if (number.ec != std::errc{})
        return;
    std::wstring text(buffer, number.ptr);
    SetDlgItemTextW(dialog, id, text.c_str());
}

bool ReadNumber(HWND dialog, int id, double& value)
{
    wchar_t buffer[32]{};
    const auto length = GetDlgItemTextW(dialog, id, buffer, _countof(buffer));
    if (length <= 0 || length == _countof(buffer) - 1)
        return false;
    char ascii[32]{};
    for (UINT i = 0; i < length; ++i) {
        if (buffer[i] > 127)
            return false;
        ascii[i] = buffer[i] == L',' ? '.' : static_cast<char>(buffer[i]);
    }
    const auto parsed = std::from_chars(ascii, ascii + length, value);
    return parsed.ec == std::errc{} && parsed.ptr == ascii + length && std::isfinite(value) && value >= 0;
}

bool Checked(HWND dialog, int id)
{
    return IsDlgButtonChecked(dialog, id) == BST_CHECKED;
}

bool ReadFontFamily(HWND dialog, int id, std::wstring& result, bool allowEmpty = false)
{
    const auto font = GetDlgItem(dialog, id);
    const auto length = GetWindowTextLengthW(font);
    if ((!allowEmpty && length == 0) || static_cast<std::size_t>(length) > FontFamilyLimit)
        return false;
    wchar_t family[FontFamilyLimit + 1]{};
    const auto read = GetWindowTextW(font, family, _countof(family));
    if (read != length)
        return false;
    result.assign(family, static_cast<std::size_t>(read));
    return true;
}

constexpr struct FontStyleControls {
    PrintFontStyle BookLayoutOptions::* style;
    int family;
    int size;
} FontStyleRows[]{
    {&BookLayoutOptions::headingFont, IDC_PDF_STYLE_HEADING_FONT, IDC_PDF_STYLE_HEADING_SIZE},
    {&BookLayoutOptions::quoteFont, IDC_PDF_STYLE_QUOTE_FONT, IDC_PDF_STYLE_QUOTE_SIZE},
    {&BookLayoutOptions::footnoteFont, IDC_PDF_STYLE_FOOTNOTE_FONT, IDC_PDF_STYLE_FOOTNOTE_SIZE},
};

INT_PTR CALLBACK FontStylesProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam)
try {
    auto* state = reinterpret_cast<DialogState*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (message == WM_INITDIALOG) {
        state = reinterpret_cast<DialogState*>(lParam);
        SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(state));
        SetWindowTextW(dialog, Text(*state, L"fbe.export_pdf.style_title", L"Text styles"));
        SetDlgItemTextW(dialog, IDC_PDF_STYLE_FAMILY_LABEL,
            Text(*state, L"fbe.export_pdf.style_family", L"Font family"));
        SetDlgItemTextW(dialog, IDC_PDF_STYLE_SIZE_LABEL, Text(*state, L"fbe.export_pdf.style_size", L"Size (pt)"));
        SetDlgItemTextW(dialog, IDC_PDF_STYLE_DEFAULTS_HINT, Text(*state, L"fbe.export_pdf.style_inherit",
            L"Leave the font empty and use 0 pt for defaults."));
        SetDlgItemTextW(dialog, IDC_PDF_STYLE_HEADING_LABEL, Text(*state, L"fbe.export_pdf.style_headings", L"Headings"));
        SetDlgItemTextW(dialog, IDC_PDF_STYLE_QUOTE_LABEL, Text(*state, L"fbe.export_pdf.style_quotes", L"Quotes"));
        SetDlgItemTextW(dialog, IDC_PDF_STYLE_FOOTNOTE_LABEL, Text(*state, L"fbe.export_pdf.layout_footnotes", L"Footnotes"));
        SetDlgItemTextW(dialog, IDOK, Text(*state, L"fbe.messagebox.ok", L"OK"));
        SetDlgItemTextW(dialog, IDCANCEL, Text(*state, L"fbe.messagebox.cancel", L"Cancel"));
        for (const auto& row : FontStyleRows) {
            const auto& style = state->baseline.*row.style;
            const auto combo = GetDlgItem(dialog, row.family);
            SendMessageW(combo, CB_LIMITTEXT, FontFamilyLimit, 0);
            FillFontFamilies(combo);
            SetWindowTextW(combo, style.family.c_str());
            SendDlgItemMessageW(dialog, row.size, EM_SETLIMITTEXT, 16, 0);
            SetNumber(dialog, row.size, style.points);
        }
        return TRUE;
    }
    if (message == WM_CLOSE || (message == WM_COMMAND && LOWORD(wParam) == IDCANCEL)) {
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    }
    if (message != WM_COMMAND || LOWORD(wParam) != IDOK || !state)
        return FALSE;
    auto updated = state->baseline;
    for (const auto& row : FontStyleRows) {
        auto& style = updated.*row.style;
        double points = 0;
        if (!ReadFontFamily(dialog, row.family, style.family, true) ||
            !ReadNumber(dialog, row.size, points) || (points != 0 && (points < 4 || points > 144))) {
            SetDlgItemTextW(dialog, IDC_PDF_STYLE_DEFAULTS_HINT,
                Text(*state, L"fbe.export_pdf.style_size_invalid", L"Enter 0 or a font size from 4 to 144 pt."));
            SetFocus(GetDlgItem(dialog, row.size));
            return TRUE;
        }
        style.points = static_cast<float>(points);
    }
    state->baseline = std::move(updated);
    EndDialog(dialog, IDOK);
    return TRUE;
} catch (...) {
    EndDialog(dialog, -2);
    return TRUE;
}

INT_PTR CALLBACK RunningHeadersProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam)
try {
    auto* state = reinterpret_cast<DialogState*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (message == WM_INITDIALOG) {
        state = reinterpret_cast<DialogState*>(lParam);
        SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(state));
        SetWindowTextW(dialog, Text(*state, L"fbe.export_pdf.headers_title", L"Running headers"));
        SetDlgItemTextW(dialog, IDC_PDF_HEADER_EVEN_LABEL, Text(*state, L"fbe.export_pdf.headers_left", L"Left pages"));
        SetDlgItemTextW(dialog, IDC_PDF_HEADER_ODD_LABEL, Text(*state, L"fbe.export_pdf.headers_right", L"Right pages"));
        SetDlgItemTextW(dialog, IDC_PDF_HEADER_CHAPTER_START,
            Text(*state, L"fbe.export_pdf.headers_opening", L"Show on chapter openings"));
        SetDlgItemTextW(dialog, IDC_PDF_HEADER_HINT, Text(*state, L"fbe.export_pdf.headers_hint",
            L"Fields {author}, {title}, {chapter}, {page}. Leave empty to hide."));
        SetDlgItemTextW(dialog, IDOK, Text(*state, L"fbe.messagebox.ok", L"OK"));
        SetDlgItemTextW(dialog, IDCANCEL, Text(*state, L"fbe.messagebox.cancel", L"Cancel"));
        for (const int id : {IDC_PDF_HEADER_EVEN, IDC_PDF_HEADER_ODD})
            SendDlgItemMessageW(dialog, id, EM_SETLIMITTEXT, PrintHeaderTemplateLimit, 0);
        const auto& navigation = state->baseline.navigation;
        SetDlgItemTextW(dialog, IDC_PDF_HEADER_EVEN, navigation.evenPageHeader.c_str());
        SetDlgItemTextW(dialog, IDC_PDF_HEADER_ODD, navigation.oddPageHeader.c_str());
        CheckDlgButton(dialog, IDC_PDF_HEADER_CHAPTER_START, navigation.headerOnChapterStart ? BST_CHECKED : BST_UNCHECKED);
        return TRUE;
    }
    if (message == WM_CLOSE || (message == WM_COMMAND && LOWORD(wParam) == IDCANCEL)) {
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    }
    if (message != WM_COMMAND || LOWORD(wParam) != IDOK || !state)
        return FALSE;
    const auto read = [&](int id) {
        wchar_t value[PrintHeaderTemplateLimit + 1]{};
        const auto length = GetDlgItemTextW(dialog, id, value, _countof(value));
        return std::wstring(value, length);
    };
    auto even = read(IDC_PDF_HEADER_EVEN);
    auto odd = read(IDC_PDF_HEADER_ODD);
    if (!IsPrintHeaderTemplate(even) || !IsPrintHeaderTemplate(odd)) {
        SetDlgItemTextW(dialog, IDC_PDF_HEADER_HINT, Text(*state, L"fbe.export_pdf.headers_invalid",
            L"Use only {author}, {title}, {chapter} or {page} as fields."));
        return TRUE;
    }
    auto& navigation = state->baseline.navigation;
    navigation.evenPageHeader = std::move(even);
    navigation.oddPageHeader = std::move(odd);
    navigation.headerOnChapterStart = Checked(dialog, IDC_PDF_HEADER_CHAPTER_START);
    EndDialog(dialog, IDOK);
    return TRUE;
} catch (...) {
    EndDialog(dialog, -2);
    return TRUE;
}

INT_PTR CALLBACK AdvancedPrintProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam)
{
    auto* state = reinterpret_cast<DialogState*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (message == WM_INITDIALOG) {
        state = reinterpret_cast<DialogState*>(lParam);
        SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(state));
        SetWindowTextW(dialog, Text(*state, L"fbe.export_pdf.advanced_title", L"Advanced print settings"));
        SetDlgItemTextW(dialog, IDC_PDF_ACTIVE_LINKS,
            Text(*state, L"fbe.export_pdf.advanced_external_links", L"Keep safe &external links active"));
        SetDlgItemTextW(dialog, IDC_PDF_BOOKMARKS,
            Text(*state, L"fbe.export_pdf.advanced_bookmarks", L"Create PDF &bookmarks"));
        SetDlgItemTextW(dialog, IDOK, Text(*state, L"fbe.messagebox.ok", L"OK"));
        SetDlgItemTextW(dialog, IDCANCEL, Text(*state, L"fbe.messagebox.cancel", L"Cancel"));
        CheckDlgButton(dialog, IDC_PDF_ACTIVE_LINKS, state->baseline.activeExternalLinks ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dialog, IDC_PDF_BOOKMARKS, state->baseline.navigation.includeBookmarks ? BST_CHECKED : BST_UNCHECKED);
        return TRUE;
    }
    if (message == WM_CLOSE || (message == WM_COMMAND && LOWORD(wParam) == IDCANCEL)) {
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    }
    if (message != WM_COMMAND || LOWORD(wParam) != IDOK || !state)
        return FALSE;
    state->baseline.activeExternalLinks = Checked(dialog, IDC_PDF_ACTIVE_LINKS);
    state->baseline.navigation.includeBookmarks = Checked(dialog, IDC_PDF_BOOKMARKS);
    EndDialog(dialog, IDOK);
    return TRUE;
}

bool ReadNavigation(HWND dialog, PrintNavigationOptions& navigation)
{
    navigation.includeToc = Checked(dialog, IDC_PDF_CONTENTS);
    navigation.includePageNumbers = Checked(dialog, IDC_PDF_NUMBERS);
    if (navigation.includeToc) {
        double depth = 0;
        if (!ReadNumber(dialog, IDC_PDF_TOC_DEPTH, depth) || depth < 1 || depth > 12 || std::floor(depth) != depth)
            return false;
        navigation.tocDepth = static_cast<unsigned>(depth);
        wchar_t title[TocTitleLimit + 1]{};
        const auto count = static_cast<int>(GetDlgItemTextW(dialog, IDC_PDF_TOC_TITLE, title, _countof(title)));
        if (count != GetWindowTextLengthW(GetDlgItem(dialog, IDC_PDF_TOC_TITLE)))
            return false;
        navigation.tocTitle.assign(title, static_cast<std::size_t>(count));
        if (navigation.tocTitle.find_first_not_of(L" \t\r\n") == std::wstring::npos)
            navigation.tocTitle.clear();
    }
    if (navigation.includePageNumbers) {
        double start = 0;
        const auto position = SendDlgItemMessageW(dialog, IDC_PDF_FOLIO_POSITION, CB_GETCURSEL, 0, 0);
        if (!ReadNumber(dialog, IDC_PDF_FOLIO_START, start) || start < 1 || start > 999999 ||
            std::floor(start) != start || position < 0 || static_cast<std::size_t>(position) >= FolioPositions.size())
            return false;
        navigation.pageNumberStart = static_cast<unsigned>(start);
        navigation.folioPosition = FolioPositions[static_cast<std::size_t>(position)];
    }
    return true;
}

void SetControls(HWND dialog, DialogState& state, const BookLayoutOptions& options)
{
    state.updating = true;
    const auto paper = std::find(Papers.begin(), Papers.end(), options.page.format) - Papers.begin();
    const auto notes = std::find(NotesModes.begin(), NotesModes.end(), options.notes) - NotesModes.begin();
    const auto chapter = std::find(ChapterBreaks.begin(), ChapterBreaks.end(), options.chapterBreak) -
        ChapterBreaks.begin();
    const auto quality = std::find(ImageQualities.begin(), ImageQualities.end(), options.images.quality) -
        ImageQualities.begin();
    SendDlgItemMessageW(dialog, IDC_PDF_PAPER, CB_SETCURSEL, static_cast<WPARAM>(paper), 0);
    SendDlgItemMessageW(dialog, IDC_PDF_NOTES, CB_SETCURSEL, static_cast<WPARAM>(notes), 0);
    SendDlgItemMessageW(dialog, IDC_PDF_CHAPTER_BREAK, CB_SETCURSEL, static_cast<WPARAM>(chapter), 0);
    SendDlgItemMessageW(dialog, IDC_PDF_CHAPTER_LEVEL, CB_SETCURSEL, options.chapterBreakLevel - 1, 0);
    SendDlgItemMessageW(dialog, IDC_PDF_IMAGE_QUALITY, CB_SETCURSEL, static_cast<WPARAM>(quality), 0);
    const auto folio = std::find(FolioPositions.begin(), FolioPositions.end(), options.navigation.folioPosition) -
        FolioPositions.begin();
    SendDlgItemMessageW(dialog, IDC_PDF_FOLIO_POSITION, CB_SETCURSEL, static_cast<WPARAM>(folio), 0);
    SetNumber(dialog, IDC_PDF_FOLIO_START, options.navigation.pageNumberStart);
    SetNumber(dialog, IDC_PDF_TOC_DEPTH, options.navigation.tocDepth);
    SetDlgItemTextW(dialog, IDC_PDF_TOC_TITLE, options.navigation.tocTitle.c_str());
    const auto& page = options.page;
    const auto& m = page.margins;
    SetNumber(dialog, IDC_PDF_CUSTOM_WIDTH, page.custom.width);
    SetNumber(dialog, IDC_PDF_CUSTOM_HEIGHT, page.custom.height);
    SetNumber(dialog, IDC_PDF_TOP, m.top);
    SetNumber(dialog, IDC_PDF_BOTTOM, m.bottom);
    SetNumber(dialog, IDC_PDF_INNER, m.inner);
    SetNumber(dialog, IDC_PDF_OUTER, m.outer);
    SetNumber(dialog, IDC_PDF_GUTTER, m.gutter);
    SetNumber(dialog, IDC_PDF_BODY_SIZE, options.text.fontPoints);
    SetNumber(dialog, IDC_PDF_LINE_SPACING, options.text.lineSpacing);
    SetNumber(dialog, IDC_PDF_PARAGRAPH_INDENT, options.paragraphIndentMm);
    SetNumber(dialog, IDC_PDF_PARAGRAPH_SPACING, options.paragraphSpacingPt);
    SendDlgItemMessageW(dialog, IDC_PDF_BODY_ALIGNMENT, CB_SETCURSEL, options.justifyBody ? 1 : 0, 0);
    SetDlgItemTextW(dialog, IDC_PDF_FONT_FAMILY, options.text.family.c_str());
    SetDlgItemTextW(dialog, IDC_PDF_CODE_FONT, options.text.codeFamily.c_str());
    SetNumber(dialog, IDC_PDF_CODE_SIZE, options.text.codePoints);
    const std::pair<int, bool> controls[]{
        {IDC_PDF_LANDSCAPE, page.landscape}, {IDC_PDF_MIRROR, m.mirror},
        {IDC_PDF_COVER, options.images.includeCover}, {IDC_PDF_CONTENTS, options.navigation.includeToc},
        {IDC_PDF_NUMBERS, options.navigation.includePageNumbers},
        {IDC_PDF_TITLE_PAGE, options.navigation.includeTitlePage},
        {IDC_PDF_ANNOTATION, options.navigation.includeAnnotation}, {IDC_PDF_SERIES, options.navigation.includeSeries},
        {IDC_PDF_PUBLICATION, options.navigation.includePublicationInfo},
        {IDC_PDF_IMAGE_GRAY, options.images.grayscale}, {IDC_PDF_IMAGE_WHITE, options.images.whiteBackground}};
    for (const auto& setting : controls)
        CheckDlgButton(dialog, setting.first, setting.second ? BST_CHECKED : BST_UNCHECKED);
    state.updating = false;
}

bool ReadControls(HWND dialog, BookLayoutOptions& options)
{
    const auto paper = SendDlgItemMessageW(dialog, IDC_PDF_PAPER, CB_GETCURSEL, 0, 0);
    const auto notes = SendDlgItemMessageW(dialog, IDC_PDF_NOTES, CB_GETCURSEL, 0, 0);
    const auto chapter = SendDlgItemMessageW(dialog, IDC_PDF_CHAPTER_BREAK, CB_GETCURSEL, 0, 0);
    const auto chapterLevel = SendDlgItemMessageW(dialog, IDC_PDF_CHAPTER_LEVEL, CB_GETCURSEL, 0, 0);
    const auto quality = SendDlgItemMessageW(dialog, IDC_PDF_IMAGE_QUALITY, CB_GETCURSEL, 0, 0);
    const auto alignment = SendDlgItemMessageW(dialog, IDC_PDF_BODY_ALIGNMENT, CB_GETCURSEL, 0, 0);
    if (paper < 0 || static_cast<std::size_t>(paper) >= Papers.size() ||
        notes < 0 || static_cast<std::size_t>(notes) >= NotesModes.size() ||
        chapter < 0 || static_cast<std::size_t>(chapter) >= ChapterBreaks.size() ||
        chapterLevel < 0 || chapterLevel >= static_cast<LRESULT>(MaxChapterBreakLevel) ||
        quality < 0 || static_cast<std::size_t>(quality) >= ImageQualities.size() || alignment < 0 || alignment > 1)
        return false;
    options.justifyBody = alignment == 1;
    auto& page = options.page;
    page.format = Papers[static_cast<std::size_t>(paper)];
    options.notes = NotesModes[static_cast<std::size_t>(notes)];
    options.chapterBreak = ChapterBreaks[static_cast<std::size_t>(chapter)];
    options.chapterBreakLevel = static_cast<unsigned>(chapterLevel) + 1;
    options.images.quality = ImageQualities[static_cast<std::size_t>(quality)];
    options.images.grayscale = Checked(dialog, IDC_PDF_IMAGE_GRAY);
    options.images.whiteBackground = Checked(dialog, IDC_PDF_IMAGE_WHITE);
    if (page.format == PageFormat::Custom && (!ReadNumber(dialog, IDC_PDF_CUSTOM_WIDTH, page.custom.width) ||
        !ReadNumber(dialog, IDC_PDF_CUSTOM_HEIGHT, page.custom.height)))
        return false;
    auto& m = page.margins;
    double size = 0;
    if (!ReadNumber(dialog, IDC_PDF_TOP, m.top) || !ReadNumber(dialog, IDC_PDF_BOTTOM, m.bottom) ||
        !ReadNumber(dialog, IDC_PDF_INNER, m.inner) || !ReadNumber(dialog, IDC_PDF_OUTER, m.outer) ||
        !ReadNumber(dialog, IDC_PDF_GUTTER, m.gutter) || !ReadNumber(dialog, IDC_PDF_BODY_SIZE, size) ||
        size < 4 || size > 144 || !ReadNumber(dialog, IDC_PDF_LINE_SPACING, options.text.lineSpacing) ||
        options.text.lineSpacing < 1 || options.text.lineSpacing > 3 ||
        !ReadNumber(dialog, IDC_PDF_PARAGRAPH_INDENT, options.paragraphIndentMm) || options.paragraphIndentMm > 50 ||
        !ReadNumber(dialog, IDC_PDF_PARAGRAPH_SPACING, options.paragraphSpacingPt) || options.paragraphSpacingPt > 72)
        return false;
    double codeSize = 0;
    if (!ReadNumber(dialog, IDC_PDF_CODE_SIZE, codeSize) || (codeSize != 0 && (codeSize < 4 || codeSize > 144)) ||
        !ReadFontFamily(dialog, IDC_PDF_FONT_FAMILY, options.text.family) ||
        !ReadFontFamily(dialog, IDC_PDF_CODE_FONT, options.text.codeFamily))
        return false;
    options.text.fontPoints = static_cast<float>(size);
    options.text.codePoints = static_cast<float>(codeSize);
    page.landscape = Checked(dialog, IDC_PDF_LANDSCAPE);
    m.mirror = Checked(dialog, IDC_PDF_MIRROR);
    options.images.includeCover = Checked(dialog, IDC_PDF_COVER);
    if (!ReadNavigation(dialog, options.navigation))
        return false;
    options.navigation.includeTitlePage = Checked(dialog, IDC_PDF_TITLE_PAGE);
    options.navigation.includeAnnotation = Checked(dialog, IDC_PDF_ANNOTATION);
    options.navigation.includeSeries = Checked(dialog, IDC_PDF_SERIES);
    options.navigation.includePublicationInfo = Checked(dialog, IDC_PDF_PUBLICATION);
    const auto geometry = MakePageGeometry(page, 1);
    return geometry && MakePageGeometry(page, 2) && geometry->paper.width <= 14400 && geometry->paper.height <= 14400;
}

void SetLayoutAction(HWND dialog, const DialogState& state, bool calculating)
{
    SetDlgItemTextW(dialog, IDC_PDF_LAYOUT_ACTION, calculating ?
        Text(state, L"fbe.export_pdf.layout_stop", L"&Stop calculation") :
        Text(state, L"fbe.export_pdf.layout_recalculate", L"&Recalculate"));
}

void QueueLayout(HWND dialog, DialogState& state, bool debounce)
{
    if (state.updating)
        return;
    state.worker.Invalidate(++state.revision);
    state.pending = false;
    state.submitted.reset();
    state.due = GetTickCount64() + (debounce ? LayoutDebounceMs : 0);
    state.plan = {};
    state.rendered = false;
    state.error = S_OK;
    SetDlgItemTextW(dialog, IDC_PDF_PAGENUM, L"");
    SetDlgItemTextW(dialog, IDC_PDF_STATUS,
        Text(state, L"fbe.export_pdf.layout_pending", L"Calculating pages…"));
    SetLayoutAction(dialog, state, true);
    EnableWindow(GetDlgItem(dialog, IDOK), FALSE);
    EnableWindow(GetDlgItem(dialog, IDC_PDF_PREV), FALSE);
    EnableWindow(GetDlgItem(dialog, IDC_PDF_NEXT), FALSE);
    const bool custom = SendDlgItemMessageW(dialog, IDC_PDF_PAPER, CB_GETCURSEL, 0, 0) ==
        static_cast<LRESULT>(Papers.size() - 1);
    EnableWindow(GetDlgItem(dialog, IDC_PDF_CUSTOM_WIDTH), custom);
    EnableWindow(GetDlgItem(dialog, IDC_PDF_CUSTOM_HEIGHT), custom);
    const auto chapter = SendDlgItemMessageW(dialog, IDC_PDF_CHAPTER_BREAK, CB_GETCURSEL, 0, 0);
    const bool chapterBreaks = chapter > 0;
    EnableWindow(GetDlgItem(dialog, IDC_PDF_CHAPTER_LEVEL_LABEL), chapterBreaks);
    EnableWindow(GetDlgItem(dialog, IDC_PDF_CHAPTER_LEVEL), chapterBreaks);
    const auto title = Checked(dialog, IDC_PDF_TITLE_PAGE);
    EnableWindow(GetDlgItem(dialog, IDC_PDF_SERIES), title);
    EnableWindow(GetDlgItem(dialog, IDC_PDF_PUBLICATION), title);
    const auto contents = Checked(dialog, IDC_PDF_CONTENTS);
    for (const int id : {IDC_PDF_TOC_TITLE_LABEL, IDC_PDF_TOC_TITLE, IDC_PDF_TOC_DEPTH_LABEL, IDC_PDF_TOC_DEPTH})
        EnableWindow(GetDlgItem(dialog, id), contents);
    const auto numbers = Checked(dialog, IDC_PDF_NUMBERS);
    for (const int id : {IDC_PDF_FOLIO_START_LABEL, IDC_PDF_FOLIO_START, IDC_PDF_FOLIO_POSITION_LABEL,
                         IDC_PDF_FOLIO_POSITION})
        EnableWindow(GetDlgItem(dialog, id), numbers);
    InvalidateRect(state.canvas, nullptr, FALSE);
}

void ToggleLayout(HWND dialog, DialogState& state)
{
    if (!state.due && !state.pending) {
        QueueLayout(dialog, state, false);
        return;
    }

    state.worker.Invalidate(++state.revision);
    state.due = 0;
    state.pending = false;
    state.submitted.reset();
    SetLayoutAction(dialog, state, false);
    SetDlgItemTextW(dialog, IDC_PDF_STATUS,
        Text(state, L"fbe.export_pdf.layout_stopped", L"Calculation stopped."));
}

void ShowProfilesMenu(HWND dialog, DialogState& state)
{
    const std::unique_ptr<std::remove_pointer_t<HMENU>, decltype(&DestroyMenu)> menu(CreatePopupMenu(), DestroyMenu);
    if (!menu)
        return;
    for (const auto& item : PresetMenuItems)
        AppendMenuW(menu.get(), MF_STRING, item.command, Text(state, item.key, item.label));
    AppendMenuW(menu.get(), MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu.get(), MF_STRING, IDM_PDF_LOAD_PROFILE,
        Text(state, L"fbe.export_pdf.profile_load", L"Load print profile..."));
    AppendMenuW(menu.get(), MF_STRING, IDM_PDF_SAVE_PROFILE,
        Text(state, L"fbe.export_pdf.profile_save", L"Save print profile..."));
    RECT anchor{};
    if (GetWindowRect(GetDlgItem(dialog, IDC_PDF_PROFILES), &anchor)) {
        const auto command = TrackPopupMenuEx(menu.get(), TPM_RETURNCMD | TPM_NONOTIFY, anchor.left, anchor.bottom,
            dialog, nullptr);
        if (command)
            SendMessageW(dialog, WM_COMMAND, command, 0);
    }
}

void SetDialogProfile(HWND dialog, DialogState& state, BookLayoutOptions options)
{
    state.baseline = std::move(options);
    SetControls(dialog, state, state.baseline);
    QueueLayout(dialog, state, false);
}

void TransferPrintProfile(HWND dialog, DialogState& state, bool save)
{
    const auto* caption = Text(state, L"fbe.export_pdf.profile_title", L"Print profiles");
    auto options = state.baseline;
    if (save && !ReadControls(dialog, options)) {
        MessageBoxW(dialog, Text(state, L"fbe.export_pdf.layout_invalid", L"Check the page and text settings."),
            caption, MB_OK | MB_ICONWARNING);
        return;
    }
    const COMDLG_FILTERSPEC filter{Text(state, L"fbe.export_pdf.profile_file_type", L"Conversion profiles"), L"*.json"};
    ModernFileDialog::Request request;
    request.save = save;
    request.pathMustExist = true;
    request.fileMustExist = !save;
    request.defaultExtension = L"json";
    request.filters = &filter;
    request.filterCount = 1;
    request.filterIndex = 1;
    request.title = save ? Text(state, L"fbe.export_pdf.profile_save", L"Save print profile...") :
        Text(state, L"fbe.export_pdf.profile_load", L"Load print profile...");
    const auto selected = ModernFileDialog::Show(dialog, request);
    if (selected.outcome == ModernFileDialog::Outcome::Cancelled)
        return;
    auto hr = selected.error;
    if (selected.outcome == ModernFileDialog::Outcome::Accepted && selected.paths.size() == 1) {
        hr = save ? SavePrintProfile(selected.paths.front(), options) : LoadPrintProfile(selected.paths.front(), options);
        if (SUCCEEDED(hr) && !save)
            SetDialogProfile(dialog, state, std::move(options));
    }
    if (FAILED(hr)) {
        const auto* message = !save ? Text(state, L"fbe.export_pdf.profile_load_failed", L"Could not load a print profile.") :
            hr == HRESULT_FROM_WIN32(ERROR_FILE_EXISTS) || hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS) ?
            Text(state, L"fbe.export_pdf.profile_exists", L"A profile already exists at that path. Choose a new name.") :
            Text(state, L"fbe.export_pdf.profile_save_failed", L"Could not save the print profile.");
        MessageBoxW(dialog, message, caption, MB_OK | MB_ICONWARNING);
    }
}

void PollLayout(HWND dialog, DialogState& state)
{
    if (state.cancelled && state.cancelled()) {
        EndDialog(dialog, IDCANCEL);
        return;
    }
    if (state.due && GetTickCount64() >= state.due) {
        state.due = 0;
        auto options = state.baseline;
        if (!ReadControls(dialog, options)) {
            SetLayoutAction(dialog, state, false);
            SetDlgItemTextW(dialog, IDC_PDF_STATUS,
                Text(state, L"fbe.export_pdf.layout_invalid", L"Check the page and text settings."));
            return;
        }
        state.submitted = options;
        state.worker.Submit(state.revision, std::move(options));
        state.pending = true;
    }
    if (state.pending) {
        if (auto result = state.worker.Take(state.revision)) {
            state.pending = false;
            SetLayoutAction(dialog, state, false);
            if (FAILED(result->status) || result->plan.pages.empty()) {
                std::wstring message = result->status == PrintFontCannotEmbed ?
                    Text(state, L"fbe.export_pdf.report.font_embedding", L"A required font cannot be embedded as a PDF subset.") :
                    result->status == DWRITE_E_NOFONT ?
                    Text(state, L"fbe.export_pdf.layout_font_missing", L"The font or a required glyph is unavailable.") :
                    result->status == UnsuitableCodeFont ?
                    Text(state, L"fbe.export_pdf.layout_code_font_unsuitable", L"Select an installed monospaced font for code.") :
                    result->status == AnimatedPrintImage ?
                    Text(state, L"fbe.export_pdf.layout_animated_gif", L"Use a static illustration in place of the animated GIF.") :
                    result->status == HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED) ?
                    Text(state, L"fbe.export_pdf.report.image_unsupported", L"Supported embedded illustrations are PNG, JPEG, static GIF and BMP.") :
                    result->status == FootnoteUnsupported ?
                    Text(state, L"fbe.export_pdf.layout_footnote_graphics", L"A footnote contains graphics. Try Endnotes.") :
                    result->status == FootnoteTooLarge ?
                    Text(state, L"fbe.export_pdf.layout_footnote_fit", L"The footnote does not fit. Try a larger page or Endnotes.") :
                    result->status == PrintHeaderDoesNotFit ?
                    Text(state, L"fbe.export_pdf.headers_margin", L"Increase the top margin for the running header.") :
                    Text(state, L"fbe.export_pdf.layout_failed", L"Cannot lay out the book with these settings.");
                if (!result->plan.problemFontNames.empty())
                    message += L" " + result->plan.problemFontNames;
                SetDlgItemTextW(dialog, IDC_PDF_STATUS, message.c_str());
                return;
            }
            state.plan = std::move(result->plan);
            state.selected = (std::min)(state.selected, state.plan.pages.size() - 1);
            std::wstring warnings;
            if (!state.plan.lowResolutionImages.empty())
                warnings = Text(state, L"fbe.export_pdf.layout_low_dpi", L"Some illustrations have an effective resolution below 150 DPI.");
            if (state.plan.invalidLinkTargets) {
                if (!warnings.empty())
                    warnings += L"\r\n";
                warnings += Text(state, L"fbe.export_pdf.layout_invalid_links", L"Links with invalid or unsupported targets are shown as text.");
            }
            SetDlgItemTextW(dialog, IDC_PDF_STATUS, warnings.c_str());
            QueueRender(dialog, state);
        }
    }
}

void ChoosePages(DialogState& state)
{
    state.pages = {};
    state.first = state.last = state.selected;
    if (!state.spread) {
        state.pages[0] = state.selected;
    } else if (state.selected == 0) {
        state.pages[1] = 0;
    } else {
        const auto left = (state.selected - 1) / 2 * 2 + 1;
        state.first = state.last = left;
        state.pages[0] = left;
        if (left + 1 < state.plan.pages.size()) {
            state.last = left + 1;
            state.pages[1] = state.last;
        }
    }
}

int ScrollPosition(HWND canvas, int bar)
{
    SCROLLINFO info{sizeof(info), SIF_POS};
    GetScrollInfo(canvas, bar, &info);
    return info.nPos;
}

void SetScrollExtent(HWND canvas, int bar, int length, int visible, bool reset = true)
{
    SCROLLINFO info{sizeof(info), SIF_RANGE | SIF_PAGE | SIF_DISABLENOSCROLL};
    if (reset)
        info.fMask |= SIF_POS;
    info.nMax = (std::max)(0, length - 1);
    info.nPage = static_cast<UINT>((std::max)(0, visible));
    SetScrollInfo(canvas, bar, &info, TRUE);
}

bool Scroll(HWND canvas, int bar, int code, int wheelDelta = 0)
{
    SCROLLINFO info{sizeof(info), SIF_ALL};
    if (!GetScrollInfo(canvas, bar, &info))
        return false;
    int position = info.nPos;
    switch (code) {
    case SB_LINEUP: position -= 24; break;
    case SB_LINEDOWN: position += 24; break;
    case SB_PAGEUP: position -= static_cast<int>(info.nPage); break;
    case SB_PAGEDOWN: position += static_cast<int>(info.nPage); break;
    case SB_THUMBTRACK: case SB_THUMBPOSITION: position = info.nTrackPos; break;
    case SB_TOP: position = info.nMin; break;
    case SB_BOTTOM: position = info.nMax; break;
    case -1: position -= 48 * wheelDelta / WHEEL_DELTA; break;
    default: return false;
    }
    const int previous = info.nPos;
    info.fMask = SIF_POS;
    info.nPos = position;
    return SetScrollInfo(canvas, bar, &info, TRUE) != previous;
}

void Paint(HWND canvas, const DialogState& state)
{
    PAINTSTRUCT paint{};
    const auto dc = BeginPaint(canvas, &paint);
    RECT area{};
    GetClientRect(canvas, &area);
    FillRect(dc, &area, GetSysColorBrush(COLOR_APPWORKSPACE));
    if (state.rendered) {
        for (std::size_t i = 0; i < state.tiles.size(); ++i) {
            const auto& bitmap = state.tiles[i];
            if (bitmap.pixels.empty())
                continue;
            BITMAPINFO info{};
            info.bmiHeader.biSize = sizeof(info.bmiHeader);
            info.bmiHeader.biWidth = static_cast<LONG>(bitmap.width);
            info.bmiHeader.biHeight = -static_cast<LONG>(bitmap.height);
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            SetDIBitsToDevice(dc, state.tileOrigins[i].x, state.tileOrigins[i].y, bitmap.width,
                bitmap.height, 0, 0, 0, bitmap.height, bitmap.pixels.data(), &info, DIB_RGB_COLORS);
        }
    } else if (FAILED(state.error)) {
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
        DrawTextW(dc, Text(state, L"fbe.export_pdf.preview_error", L"Cannot render this view. Try Fit."),
            -1, &area, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    EndPaint(canvas, &paint);
}

LRESULT CALLBACK CanvasProc(HWND canvas, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data)
{
    auto& state = *reinterpret_cast<DialogState*>(data);
    const auto scroll = [&](int bar, int code, int wheelDelta = 0) {
        if (Scroll(canvas, bar, code, wheelDelta))
            QueueRender(GetParent(canvas), state, true);
    };
    switch (message) {
    case WM_PAINT: Paint(canvas, state); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_HSCROLL: scroll(SB_HORZ, LOWORD(wParam)); return 0;
    case WM_VSCROLL: scroll(SB_VERT, LOWORD(wParam)); return 0;
    case WM_MOUSEWHEEL: scroll(SB_VERT, -1, GET_WHEEL_DELTA_WPARAM(wParam)); return 0;
    case WM_SIZE: QueueRender(GetParent(canvas), state); break;
    case WM_GETDLGCODE: return DLGC_WANTARROWS;
    case WM_LBUTTONDOWN: SetFocus(canvas); return 0;
    case WM_KEYDOWN:
        switch (wParam) {
        case VK_LEFT: scroll(SB_HORZ, SB_LINELEFT); return 0;
        case VK_RIGHT: scroll(SB_HORZ, SB_LINERIGHT); return 0;
        case VK_UP: scroll(SB_VERT, SB_LINEUP); return 0;
        case VK_DOWN: scroll(SB_VERT, SB_LINEDOWN); return 0;
        case VK_PRIOR: scroll(SB_VERT, SB_PAGEUP); return 0;
        case VK_NEXT: scroll(SB_VERT, SB_PAGEDOWN); return 0;
        }
        break;
    case WM_NCDESTROY: RemoveWindowSubclass(canvas, CanvasProc, id); break;
    }
    return DefSubclassProc(canvas, message, wParam, lParam);
}

HRESULT Render(HWND dialog, DialogState& state)
{
    ChoosePages(state);
    auto label = std::to_wstring(state.first + 1);
    if (state.last != state.first)
        label += L"–" + std::to_wstring(state.last + 1);
    label += L" / " + std::to_wstring(state.plan.pages.size());
    SetDlgItemTextW(dialog, IDC_PDF_PAGENUM, label.c_str());
    EnableWindow(GetDlgItem(dialog, IDC_PDF_PREV), state.first != 0);
    EnableWindow(GetDlgItem(dialog, IDC_PDF_NEXT), state.last + 1 < state.plan.pages.size());

    RECT area{};
    GetClientRect(state.canvas, &area);
    const std::size_t slots = state.spread ? 2 : 1;
    std::array<PageSize, 2> paper{};
    double width = 0, height = 0;
    for (std::size_t i = 0; i < slots; ++i) {
        paper[i] = state.plan.pages[state.pages[i].value_or(state.selected)].geometry.paper;
        width += paper[i].width;
        height = (std::max)(height, paper[i].height);
    }
    const int gap = state.spread ? Gutter : 0;
    double scale = (std::min)((area.right - 2 * Padding - gap) / width, (area.bottom - 2 * Padding) / height);
    if (state.zoom)
        scale = state.zoom * static_cast<double>(FbeWin32::WindowDpi(state.canvas)) / 7200.0;
    if (!std::isfinite(scale) || scale <= 0 ||
        std::ceil(width * scale) > LONG_MAX - 2 * Padding - Gutter - 2 ||
        std::ceil(height * scale) > LONG_MAX - 2 * Padding)
        return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
    std::array<SIZE, 2> pages{};
    state.extent = {2 * Padding + gap, 0};
    for (std::size_t i = 0; i < slots; ++i) {
        pages[i] = {static_cast<LONG>(std::ceil(paper[i].width * scale)),
                    static_cast<LONG>(std::ceil(paper[i].height * scale))};
        state.extent.cx += pages[i].cx;
        state.extent.cy = (std::max)(state.extent.cy, pages[i].cy);
    }
    state.extent.cy += 2 * Padding;
    SetScrollExtent(state.canvas, SB_HORZ, state.extent.cx, area.right, state.resetScroll);
    SetScrollExtent(state.canvas, SB_VERT, state.extent.cy, area.bottom, state.resetScroll);
    state.resetScroll = false;

    LONG x = Padding + (std::max)(0L, (area.right - state.extent.cx) / 2) - ScrollPosition(state.canvas, SB_HORZ);
    const LONG y = Padding + (std::max)(0L, (area.bottom - state.extent.cy) / 2) - ScrollPosition(state.canvas, SB_VERT);
    state.tiles = {};
    for (std::size_t i = 0; i < slots; ++i) {
        if (state.pages[i]) {
            const RECT page{x, y, x + pages[i].cx, y + pages[i].cy};
            RECT visible{};
            if (IntersectRect(&visible, &area, &page)) {
                state.tileOrigins[i] = {visible.left, visible.top};
                OffsetRect(&visible, -x, -y);
                const auto hr = RenderPrintPreview(state.plan, *state.pages[i], scale,
                    state.margins, state.tiles[i], state.cancelled, &visible);
                if (FAILED(hr))
                    return hr;
            }
        }
        if (i + 1 < slots)
            x += pages[i].cx + gap;
    }
    return S_OK;
}

INT_PTR CALLBACK DialogProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam)
try {
    auto* state = reinterpret_cast<DialogState*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (message == WM_INITDIALOG) {
        state = reinterpret_cast<DialogState*>(lParam);
        SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(state));
        state->canvas = GetDlgItem(dialog, IDC_PDF_CANVAS);
        if (!SetWindowSubclass(state->canvas, CanvasProc, CanvasSubclass, reinterpret_cast<DWORD_PTR>(state))) {
            EndDialog(dialog, -2);
            return TRUE;
        }
        SetScrollExtent(state->canvas, SB_HORZ, 0, 0);
        SetScrollExtent(state->canvas, SB_VERT, 0, 0);
        SetWindowTextW(dialog, Text(*state, L"fbe.export_pdf.preview_title", L"Print preview"));
        SetDlgItemTextW(dialog, IDC_PDF_PREV, Text(*state, L"fbe.export_pdf.preview_prev", L"&Previous"));
        SetDlgItemTextW(dialog, IDC_PDF_NEXT, Text(*state, L"fbe.export_pdf.preview_next", L"&Next"));
        SetDlgItemTextW(dialog, IDC_PDF_SPREAD, Text(*state, L"fbe.export_pdf.preview_spread", L"&Spread"));
        SetDlgItemTextW(dialog, IDC_PDF_MARGINS, Text(*state, L"fbe.export_pdf.preview_margins", L"&Margins"));
        SetDlgItemTextW(dialog, IDC_PDF_ZOOM_LABEL, Text(*state, L"fbe.export_pdf.preview_zoom", L"&Zoom"));
        SetDlgItemTextW(dialog, IDOK, Text(*state, L"fbe.export_pdf.preview_export", L"&Export PDF"));
        SetDlgItemTextW(dialog, IDCANCEL, Text(*state, L"fbe.messagebox.cancel", L"Cancel"));
        const wchar_t* groups[]{
            Text(*state, L"fbe.export_pdf.group_page", L"Page"),
            Text(*state, L"fbe.export_pdf.group_text", L"Text"),
            Text(*state, L"fbe.export_pdf.group_structure", L"Structure"),
            Text(*state, L"fbe.export_pdf.group_numbering", L"Page numbers and headers"),
            Text(*state, L"fbe.export_pdf.group_images", L"Images"),
            Text(*state, L"fbe.export_pdf.group_advanced", L"Advanced")
        };
        for (const auto* group : groups)
            SendDlgItemMessageW(dialog, IDC_PDF_GROUP, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(group));
        SendDlgItemMessageW(dialog, IDC_PDF_GROUP, CB_SETCURSEL, 0, 0);
        const auto combo = GetDlgItem(dialog, IDC_PDF_ZOOM);
        for (const int zoom : ZoomLevels) {
            const std::wstring name = zoom ? std::to_wstring(zoom) + L"%" :
                Text(*state, L"fbe.export_pdf.preview_fit", L"Fit");
            SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
        }
        SendMessageW(combo, CB_SETCURSEL, 0, 0);
        const struct { int id; const wchar_t* key; const wchar_t* text; } labels[] = {
            {IDC_PDF_PAPER_LABEL, L"fbe.export_pdf.layout_paper", L"Paper"},
            {IDC_PDF_CUSTOM_LABEL, L"fbe.export_pdf.layout_custom_size", L"Width / height (mm)"},
            {IDC_PDF_LANDSCAPE, L"fbe.export_pdf.layout_landscape", L"Landscape"},
            {IDC_PDF_MIRROR, L"fbe.export_pdf.layout_mirror", L"Mirror margins"},
            {IDC_PDF_MARGINS_LABEL, L"fbe.export_pdf.layout_vertical", L"Top / bottom (mm)"},
            {IDC_PDF_EDGES_LABEL, L"fbe.export_pdf.layout_edges", L"Inner / outer (mm)"},
            {IDC_PDF_GUTTER_LABEL, L"fbe.export_pdf.layout_gutter", L"Gutter (mm)"},
            {IDC_PDF_BODY_SIZE_LABEL, L"fbe.export_pdf.layout_font_size", L"Body size (pt)"},
            {IDC_PDF_FONT_FAMILY_LABEL, L"fbe.export_pdf.layout_font_family", L"Body font"},
            {IDC_PDF_CODE_FONT_LABEL, L"fbe.export_pdf.layout_code_font", L"Code font"},
            {IDC_PDF_CODE_SIZE_LABEL, L"fbe.export_pdf.layout_code_size", L"Code size (pt, 0 = body)"},
            {IDC_PDF_FONT_STYLES, L"fbe.export_pdf.style_open", L"Text styles..."},
            {IDC_PDF_RUNNING_HEADERS, L"fbe.export_pdf.headers_open", L"Headers..."},
            {IDC_PDF_ADVANCED, L"fbe.export_pdf.advanced_open", L"Advanced..."},
            {IDC_PDF_PROFILES, L"fbe.export_pdf.profile_open", L"Profiles..."},
            {IDC_PDF_LINE_SPACING_LABEL, L"fbe.export_pdf.layout_line_spacing", L"Line spacing"},
            {IDC_PDF_PARAGRAPH_INDENT_LABEL, L"fbe.export_pdf.layout_paragraph_indent", L"First line indent (mm)"},
            {IDC_PDF_PARAGRAPH_SPACING_LABEL, L"fbe.export_pdf.layout_paragraph_spacing", L"Paragraph spacing (pt)"},
            {IDC_PDF_BODY_ALIGNMENT_LABEL, L"fbe.export_pdf.layout_body_alignment", L"Body alignment"},
            {IDC_PDF_CHAPTER_BREAK_LABEL, L"fbe.export_pdf.layout_chapter_break", L"Chapter start"},
            {IDC_PDF_CHAPTER_LEVEL_LABEL, L"fbe.export_pdf.layout_chapter_level", L"Level"},
            {IDC_PDF_TITLE_PAGE, L"fbe.export_pdf.layout_title_page", L"Title page"},
            {IDC_PDF_ANNOTATION, L"fbe.export_pdf.layout_annotation", L"Print annotation"},
            {IDC_PDF_SERIES, L"fbe.export_pdf.layout_series", L"Series on title page"},
            {IDC_PDF_PUBLICATION, L"fbe.export_pdf.layout_publication", L"Publication details"},
            {IDC_PDF_IMAGE_QUALITY_LABEL, L"fbe.export_pdf.layout_image_quality", L"Image quality"},
            {IDC_PDF_IMAGE_GRAY, L"fbe.export_pdf.layout_image_gray", L"Grayscale images"},
            {IDC_PDF_IMAGE_WHITE, L"fbe.export_pdf.layout_image_white", L"White image backgrounds"},
            {IDC_PDF_COVER, L"fbe.export_pdf.layout_cover", L"Cover"},
            {IDC_PDF_CONTENTS, L"fbe.export_pdf.layout_contents", L"Contents"},
            {IDC_PDF_NUMBERS, L"fbe.export_pdf.layout_numbers", L"Page numbers"},
            {IDC_PDF_TOC_TITLE_LABEL, L"fbe.export_pdf.layout_toc_title", L"Contents title (optional)"},
            {IDC_PDF_TOC_DEPTH_LABEL, L"fbe.export_pdf.layout_toc_depth", L"TOC depth"},
            {IDC_PDF_FOLIO_START_LABEL, L"fbe.export_pdf.layout_folio_start", L"Start at"},
            {IDC_PDF_FOLIO_POSITION_LABEL, L"fbe.export_pdf.layout_folio_position", L"Number position"},
            {IDC_PDF_NOTES_LABEL, L"fbe.export_pdf.layout_notes", L"Notes"},
            {IDC_PDF_DEFAULTS, L"fbe.export_pdf.layout_defaults", L"Defaults"},
            {IDC_PDF_REMEMBER, L"fbe.export_pdf.layout_remember", L"&Remember print settings"},
        };
        for (const auto& label : labels)
            SetDlgItemTextW(dialog, label.id, Text(*state, label.key, label.text));
        const wchar_t* paperLabels[]{L"A4", L"A5", L"A6", L"B5 (ISO)", L"Letter", L"6 × 9",
            Text(*state, L"fbe.export_pdf.layout_custom", L"Custom")};
        for (const auto* label : paperLabels)
            SendDlgItemMessageW(dialog, IDC_PDF_PAPER, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
        const wchar_t* noteLabels[]{Text(*state, L"fbe.export_pdf.layout_notes_source", L"As in book"),
            Text(*state, L"fbe.export_pdf.layout_footnotes", L"Footnotes"),
            Text(*state, L"fbe.export_pdf.layout_endnotes", L"Endnotes")};
        for (const auto* label : noteLabels)
            SendDlgItemMessageW(dialog, IDC_PDF_NOTES, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
        const wchar_t* chapterLabels[]{Text(*state, L"fbe.export_pdf.layout_chapter_flow", L"Same page"),
            Text(*state, L"fbe.export_pdf.layout_chapter_next", L"New page"),
            Text(*state, L"fbe.export_pdf.layout_chapter_recto", L"Odd-numbered page")};
        for (const auto* label : chapterLabels)
            SendDlgItemMessageW(dialog, IDC_PDF_CHAPTER_BREAK, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
        for (unsigned level = 1; level <= MaxChapterBreakLevel; ++level) {
            const auto label = std::to_wstring(level);
            SendDlgItemMessageW(dialog, IDC_PDF_CHAPTER_LEVEL, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        }
        const wchar_t* qualityLabels[]{
            Text(*state, L"fbe.export_pdf.layout_image_original", L"Original"),
            Text(*state, L"fbe.export_pdf.layout_image_balanced", L"Balanced (up to 180 DPI)"),
            Text(*state, L"fbe.export_pdf.layout_image_print", L"Print (up to 300 DPI)")};
        for (const auto* label : qualityLabels)
            SendDlgItemMessageW(dialog, IDC_PDF_IMAGE_QUALITY, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
        const wchar_t* folioLabels[]{
            Text(*state, L"fbe.export_pdf.layout_folio_bottom_center", L"Bottom center"),
            Text(*state, L"fbe.export_pdf.layout_folio_bottom_outer", L"Bottom outer edge"),
            Text(*state, L"fbe.export_pdf.layout_folio_top_center", L"Top center"),
            Text(*state, L"fbe.export_pdf.layout_folio_top_outer", L"Top outer edge")};
        for (const auto* label : folioLabels)
            SendDlgItemMessageW(dialog, IDC_PDF_FOLIO_POSITION, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
        const wchar_t* alignments[]{Text(*state, L"fbe.export_pdf.layout_body_left", L"Left"),
            Text(*state, L"fbe.export_pdf.layout_body_justify", L"Justified")};
        for (const auto* label : alignments)
            SendDlgItemMessageW(dialog, IDC_PDF_BODY_ALIGNMENT, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
        SendDlgItemMessageW(dialog, IDC_PDF_TOC_TITLE, EM_SETLIMITTEXT, TocTitleLimit, 0);
        SendDlgItemMessageW(dialog, IDC_PDF_TOC_DEPTH, EM_SETLIMITTEXT, 2, 0);
        SendDlgItemMessageW(dialog, IDC_PDF_FOLIO_START, EM_SETLIMITTEXT, 6, 0);
        const auto font = GetDlgItem(dialog, IDC_PDF_FONT_FAMILY);
        SendMessageW(font, CB_LIMITTEXT, FontFamilyLimit, 0);
        FillFontFamilies(font);
        const auto codeFont = GetDlgItem(dialog, IDC_PDF_CODE_FONT);
        SendMessageW(codeFont, CB_LIMITTEXT, FontFamilyLimit, 0);
        FillFontFamilies(codeFont, true);
        for (const int field : {IDC_PDF_CUSTOM_WIDTH, IDC_PDF_CUSTOM_HEIGHT, IDC_PDF_TOP, IDC_PDF_BOTTOM,
            IDC_PDF_INNER, IDC_PDF_OUTER, IDC_PDF_GUTTER, IDC_PDF_BODY_SIZE, IDC_PDF_LINE_SPACING,
            IDC_PDF_PARAGRAPH_INDENT, IDC_PDF_PARAGRAPH_SPACING, IDC_PDF_CODE_SIZE})
            SendDlgItemMessageW(dialog, field, EM_SETLIMITTEXT, 30, 0);
        SetControls(dialog, *state, state->baseline);
        if (!SetTimer(dialog, LayoutTimer, 50, nullptr)) {
            EndDialog(dialog, -2);
            return TRUE;
        }
        FbePluginUi::ReportWindowPlacement(dialog, L"ExportPDF", false,
            Text(*state, L"import_epub.settings.window_error", L"Could not restore or remember the window position."), true);
        state->placementReady = true;
        Arrange(dialog, *state);
        QueueLayout(dialog, *state, false);
        return TRUE;
    }
    if (!state)
        return FALSE;
    if (message == RenderMessage) {
        state->scheduled = false;
        if (state->plan.pages.empty())
            return TRUE;
        state->error = Render(dialog, *state);
        if (state->error == HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
            EndDialog(dialog, IDCANCEL);
        } else {
            state->rendered = SUCCEEDED(state->error);
            EnableWindow(GetDlgItem(dialog, IDOK), state->rendered);
            InvalidateRect(state->canvas, nullptr, FALSE);
        }
        return TRUE;
    }
    if (message == WM_TIMER && wParam == LayoutTimer) {
        PollLayout(dialog, *state);
        return TRUE;
    }
    if (message == WM_GETMINMAXINFO) {
        const auto client = DialogUnits(dialog, 0, 0, 348, 148);
        RECT frame = client;
        AdjustWindowRectEx(&frame, static_cast<DWORD>(GetWindowLongPtrW(dialog, GWL_STYLE)), FALSE,
            static_cast<DWORD>(GetWindowLongPtrW(dialog, GWL_EXSTYLE)));
        auto& limits = *reinterpret_cast<MINMAXINFO*>(lParam);
        MONITORINFO monitor{sizeof(monitor)};
        const auto screen = MonitorFromWindow(dialog, MONITOR_DEFAULTTONEAREST);
        if (GetMonitorInfoW(screen, &monitor)) {
            limits.ptMinTrackSize.x = (std::min)(frame.right - frame.left, monitor.rcWork.right - monitor.rcWork.left);
            limits.ptMinTrackSize.y = (std::min)(frame.bottom - frame.top, monitor.rcWork.bottom - monitor.rcWork.top);
        }
        return TRUE;
    }
    if (message == WM_SIZE && wParam != SIZE_MINIMIZED && state->placementReady) {
        Arrange(dialog, *state);
        return TRUE;
    }
    if (message == WM_VSCROLL && reinterpret_cast<HWND>(lParam) == GetDlgItem(dialog, IDC_PDF_PARAMETERS_SCROLL)) {
        const auto bar = reinterpret_cast<HWND>(lParam);
        SCROLLINFO scroll{sizeof(scroll), SIF_ALL, 0, 0, 0, 0, 0};
        GetScrollInfo(bar, SB_CTL, &scroll);
        switch (LOWORD(wParam)) {
        case SB_LINEUP: state->parameterScroll -= 12; break;
        case SB_LINEDOWN: state->parameterScroll += 12; break;
        case SB_PAGEUP: state->parameterScroll -= static_cast<int>(scroll.nPage); break;
        case SB_PAGEDOWN: state->parameterScroll += static_cast<int>(scroll.nPage); break;
        case SB_THUMBTRACK: case SB_THUMBPOSITION: state->parameterScroll = scroll.nTrackPos; break;
        case SB_TOP: state->parameterScroll = scroll.nMin; break;
        case SB_BOTTOM: state->parameterScroll = scroll.nMax; break;
        default: return TRUE;
        }
        Arrange(dialog, *state);
        return TRUE;
    }
    if (message == WM_DESTROY) {
        KillTimer(dialog, LayoutTimer);
        if (state->placementReady)
            FbePluginUi::ReportWindowPlacement(dialog, L"ExportPDF", true,
                Text(*state, L"import_epub.settings.window_error", L"Could not restore or remember the window position."), true);
        return FALSE;
    }
    if (message == WM_CLOSE) {
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    }
    if (message == WM_DPICHANGED) {
        const auto& bounds = *reinterpret_cast<const RECT*>(lParam);
        SetWindowPos(dialog, nullptr, bounds.left, bounds.top, bounds.right - bounds.left,
            bounds.bottom - bounds.top, SWP_NOZORDER | SWP_NOACTIVATE);
        QueueRender(dialog, *state);
        return FALSE;
    }
    if (message != WM_COMMAND)
        return FALSE;
    for (const auto& item : PresetMenuItems) {
        if (LOWORD(wParam) == item.command) {
            SetDialogProfile(dialog, *state, MakePrintPreset(item.preset));
            return TRUE;
        }
    }
    switch (LOWORD(wParam)) {
    case IDOK:
        if (state->rendered && state->submitted) {
            if (Checked(dialog, IDC_PDF_REMEMBER) &&
                FbePluginSettings::ShowSaveError(dialog, state->settings.Save(*state->submitted),
                    Text(*state, L"export_epub.settings.save_error", L"Could not save plug-in settings. Try again."),
                    Text(*state, L"export_epub.settings.conflict", L"Settings changed. Reopen this dialog.")))
                return TRUE;
            EndDialog(dialog, IDOK);
        }
        return TRUE;
    case IDCANCEL: EndDialog(dialog, IDCANCEL); return TRUE;
    case IDC_PDF_GROUP:
        if (HIWORD(wParam) == CBN_SELCHANGE) {
            const auto index = SendDlgItemMessageW(dialog, IDC_PDF_GROUP, CB_GETCURSEL, 0, 0);
            if (index >= 0 && static_cast<std::size_t>(index) < std::size(ParameterGroups)) {
                state->group = static_cast<unsigned>(index);
                state->parameterScroll = 0;
                Arrange(dialog, *state);
            }
        }
        return TRUE;
    case IDC_PDF_LAYOUT_ACTION:
        if (HIWORD(wParam) == BN_CLICKED)
            ToggleLayout(dialog, *state);
        return TRUE;
    case IDC_PDF_PROFILES:
        ShowProfilesMenu(dialog, *state);
        return TRUE;
    case IDM_PDF_LOAD_PROFILE: case IDM_PDF_SAVE_PROFILE:
        TransferPrintProfile(dialog, *state, LOWORD(wParam) == IDM_PDF_SAVE_PROFILE);
        return TRUE;
    case IDC_PDF_FONT_STYLES:
        if (DialogBoxParamW(reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(dialog, GWLP_HINSTANCE)),
            MAKEINTRESOURCEW(IDD_PDF_FONT_STYLES), dialog, FontStylesProc, reinterpret_cast<LPARAM>(state)) == IDOK)
            QueueLayout(dialog, *state, true);
        return TRUE;
    case IDC_PDF_RUNNING_HEADERS:
        if (DialogBoxParamW(reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(dialog, GWLP_HINSTANCE)),
            MAKEINTRESOURCEW(IDD_PDF_RUNNING_HEADERS), dialog, RunningHeadersProc, reinterpret_cast<LPARAM>(state)) == IDOK)
            QueueLayout(dialog, *state, true);
        return TRUE;
    case IDC_PDF_ADVANCED:
        if (DialogBoxParamW(reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(dialog, GWLP_HINSTANCE)),
            MAKEINTRESOURCEW(IDD_PDF_ADVANCED), dialog, AdvancedPrintProc, reinterpret_cast<LPARAM>(state)) == IDOK)
            QueueLayout(dialog, *state, true);
        return TRUE;
    case IDC_PDF_DEFAULTS:
        SetDialogProfile(dialog, *state, DefaultBookLayout());
        return TRUE;
    case IDC_PDF_PAPER: case IDC_PDF_NOTES: case IDC_PDF_CHAPTER_BREAK: case IDC_PDF_IMAGE_QUALITY:
    case IDC_PDF_FOLIO_POSITION: case IDC_PDF_BODY_ALIGNMENT: case IDC_PDF_CHAPTER_LEVEL:
        if (HIWORD(wParam) == CBN_SELCHANGE)
            QueueLayout(dialog, *state, true);
        return TRUE;
    case IDC_PDF_FONT_FAMILY: case IDC_PDF_CODE_FONT:
        if (HIWORD(wParam) == CBN_SELCHANGE || HIWORD(wParam) == CBN_EDITCHANGE)
            QueueLayout(dialog, *state, true);
        return TRUE;
    case IDC_PDF_LANDSCAPE: case IDC_PDF_MIRROR: case IDC_PDF_COVER: case IDC_PDF_CONTENTS: case IDC_PDF_NUMBERS:
    case IDC_PDF_TITLE_PAGE: case IDC_PDF_ANNOTATION: case IDC_PDF_SERIES: case IDC_PDF_PUBLICATION:
    case IDC_PDF_IMAGE_GRAY: case IDC_PDF_IMAGE_WHITE:
        if (HIWORD(wParam) == BN_CLICKED)
            QueueLayout(dialog, *state, true);
        return TRUE;
    case IDC_PDF_CUSTOM_WIDTH: case IDC_PDF_CUSTOM_HEIGHT: case IDC_PDF_TOP: case IDC_PDF_BOTTOM:
    case IDC_PDF_INNER: case IDC_PDF_OUTER: case IDC_PDF_GUTTER: case IDC_PDF_BODY_SIZE: case IDC_PDF_LINE_SPACING:
    case IDC_PDF_TOC_TITLE: case IDC_PDF_TOC_DEPTH: case IDC_PDF_FOLIO_START:
    case IDC_PDF_PARAGRAPH_INDENT: case IDC_PDF_PARAGRAPH_SPACING: case IDC_PDF_CODE_SIZE:
        if (HIWORD(wParam) == EN_CHANGE)
            QueueLayout(dialog, *state, true);
        return TRUE;
    case IDC_PDF_PREV:
        if (state->first > 0) state->selected = state->first - 1;
        break;
    case IDC_PDF_NEXT:
        if (state->last + 1 < state->plan.pages.size()) state->selected = state->last + 1;
        break;
    case IDC_PDF_SPREAD: state->spread = IsDlgButtonChecked(dialog, IDC_PDF_SPREAD) == BST_CHECKED; break;
    case IDC_PDF_MARGINS: state->margins = IsDlgButtonChecked(dialog, IDC_PDF_MARGINS) == BST_CHECKED; break;
    case IDC_PDF_ZOOM:
        if (HIWORD(wParam) != CBN_SELCHANGE)
            return FALSE;
        if (const auto index = SendDlgItemMessageW(dialog, IDC_PDF_ZOOM, CB_GETCURSEL, 0, 0);
            index >= 0 && static_cast<std::size_t>(index) < ZoomLevels.size())
            state->zoom = ZoomLevels[static_cast<std::size_t>(index)];
        break;
    default: return FALSE;
    }
    // Consecutive commands update the selection before the posted paint job.
    if (!state->plan.pages.empty())
        ChoosePages(*state);
    QueueRender(dialog, *state);
    return TRUE;
} catch (...) {
    EndDialog(dialog, -2);
    return TRUE;
}

}

HRESULT ShowPrintPreviewDialog(HINSTANCE instance, HWND owner, const PrintNode& book,
    const BookLayoutOptions& initial, PrintBookPlan& accepted, PrintSettings& settings,
    const std::function<bool()>& cancelled)
{
    accepted = {};
    DialogState state{PrintLayoutWorker(book), initial, settings, cancelled};
    FbeRuntimeLocalization::LoadBundledPluginRuntimeStringFiles(instance, L"fbe.json", state.strings);
    std::map<std::wstring, ATL::CStringW> settingsStrings;
    FbeRuntimeLocalization::LoadBundledPluginRuntimeStringFiles(instance, L"export-epub.json", settingsStrings);
    state.strings.merge(settingsStrings);
    const auto result = DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_PDF_PREVIEW), owner,
        DialogProc, reinterpret_cast<LPARAM>(&state));
    if (result == IDOK) {
        accepted = std::move(state.plan);
        return S_OK;
    }
    if (result == IDCANCEL)
        return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    const auto code = GetLastError();
    return result == -1 && code ? HRESULT_FROM_WIN32(code) : E_FAIL;
}

}
