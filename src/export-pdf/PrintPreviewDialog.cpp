#include "PrintPreviewDialog.h"
#include "PrintPreview.h"
#include "PreviewResources.h"
#include "../common/RuntimeLocalizationCommon.h"
#include "../common/win32/WindowDpi.h"

#include <commctrl.h>
#include <windowsx.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <new>

namespace FbePrint {
namespace {

constexpr int Padding = 12;
constexpr int Gutter = 14;
constexpr UINT RenderMessage = WM_APP + 17;
constexpr UINT_PTR CanvasSubclass = 1;
constexpr std::array<int, 7> ZoomLevels{0, 25, 50, 75, 100, 150, 200};

struct DialogState {
    const PrintBookPlan& plan;
    const std::function<bool()>& cancelled;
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
    HRESULT error = S_OK;
    SIZE extent{};
    std::array<std::optional<std::size_t>, 2> pages;
    std::array<PrintPreviewBitmap, 2> tiles;
    std::array<RECT, 2> frames{};
};

LPCWSTR Text(const DialogState& state, const wchar_t* key, const wchar_t* fallback)
{
    const auto value = state.strings.find(key);
    return value == state.strings.end() ? fallback : value->second.GetString();
}

void QueueRender(HWND dialog, DialogState& state)
{
    state.rendered = false;
    EnableWindow(GetDlgItem(dialog, IDOK), FALSE);
    if (!state.scheduled) {
        state.scheduled = PostMessageW(dialog, RenderMessage, 0, 0) != FALSE;
        if (!state.scheduled)
            EndDialog(dialog, -2);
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

void SetScrollExtent(HWND canvas, int bar, int length, int visible)
{
    SCROLLINFO info{sizeof(info), SIF_RANGE | SIF_PAGE | SIF_POS | SIF_DISABLENOSCROLL};
    info.nMax = (std::max)(0, length - 1);
    info.nPage = static_cast<UINT>((std::max)(0, visible));
    SetScrollInfo(canvas, bar, &info, TRUE);
}

void Scroll(HWND canvas, int bar, int code, int wheelDelta = 0)
{
    SCROLLINFO info{sizeof(info), SIF_ALL};
    if (!GetScrollInfo(canvas, bar, &info))
        return;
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
    default: return;
    }
    info.fMask = SIF_POS;
    info.nPos = position;
    SetScrollInfo(canvas, bar, &info, TRUE);
    InvalidateRect(canvas, nullptr, FALSE);
}

void Paint(HWND canvas, const DialogState& state)
{
    PAINTSTRUCT paint{};
    const auto dc = BeginPaint(canvas, &paint);
    RECT area{};
    GetClientRect(canvas, &area);
    FillRect(dc, &area, GetSysColorBrush(COLOR_APPWORKSPACE));
    if (state.rendered) {
        const int x = static_cast<int>((std::max)(0L, (area.right - state.extent.cx) / 2)) - ScrollPosition(canvas, SB_HORZ);
        const int y = static_cast<int>((std::max)(0L, (area.bottom - state.extent.cy) / 2)) - ScrollPosition(canvas, SB_VERT);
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
            SetDIBitsToDevice(dc, x + state.frames[i].left, y + state.frames[i].top, bitmap.width,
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
    switch (message) {
    case WM_PAINT: Paint(canvas, state); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_HSCROLL: Scroll(canvas, SB_HORZ, LOWORD(wParam)); return 0;
    case WM_VSCROLL: Scroll(canvas, SB_VERT, LOWORD(wParam)); return 0;
    case WM_MOUSEWHEEL: Scroll(canvas, SB_VERT, -1, GET_WHEEL_DELTA_WPARAM(wParam)); return 0;
    case WM_GETDLGCODE: return DLGC_WANTARROWS;
    case WM_LBUTTONDOWN: SetFocus(canvas); return 0;
    case WM_KEYDOWN:
        switch (wParam) {
        case VK_LEFT: Scroll(canvas, SB_HORZ, SB_LINELEFT); return 0;
        case VK_RIGHT: Scroll(canvas, SB_HORZ, SB_LINERIGHT); return 0;
        case VK_UP: Scroll(canvas, SB_VERT, SB_LINEUP); return 0;
        case VK_DOWN: Scroll(canvas, SB_VERT, SB_LINEDOWN); return 0;
        case VK_PRIOR: Scroll(canvas, SB_VERT, SB_PAGEUP); return 0;
        case VK_NEXT: Scroll(canvas, SB_VERT, SB_PAGEDOWN); return 0;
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
        std::ceil(width * scale) * std::ceil(height * scale) > 16000000)
        return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
    state.tiles = {};
    state.frames = {};
    int x = Padding;
    int maxHeight = 0;
    for (std::size_t i = 0; i < slots; ++i) {
        const auto pixelsWide = static_cast<int>(std::ceil(paper[i].width * scale));
        const auto pixelsHigh = static_cast<int>(std::ceil(paper[i].height * scale));
        state.frames[i] = {x, Padding, x + pixelsWide, Padding + pixelsHigh};
        maxHeight = (std::max)(maxHeight, pixelsHigh);
        if (state.pages[i]) {
            const auto hr = RenderPrintPreview(state.plan, *state.pages[i], scale,
                state.margins, state.tiles[i], state.cancelled);
            if (FAILED(hr))
                return hr;
        }
        x += pixelsWide + (i + 1 < slots ? gap : 0);
    }
    state.extent = {x + Padding, maxHeight + 2 * Padding};
    SetScrollExtent(state.canvas, SB_HORZ, state.extent.cx, area.right);
    SetScrollExtent(state.canvas, SB_VERT, state.extent.cy, area.bottom);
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
        const auto combo = GetDlgItem(dialog, IDC_PDF_ZOOM);
        for (const int zoom : ZoomLevels) {
            const std::wstring name = zoom ? std::to_wstring(zoom) + L"%" :
                Text(*state, L"fbe.export_pdf.preview_fit", L"Fit");
            SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
        }
        SendMessageW(combo, CB_SETCURSEL, 0, 0);
        QueueRender(dialog, *state);
        return TRUE;
    }
    if (!state)
        return FALSE;
    if (message == RenderMessage) {
        state->scheduled = false;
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
    switch (LOWORD(wParam)) {
    case IDOK:
        if (state->rendered)
            EndDialog(dialog, IDOK);
        return TRUE;
    case IDCANCEL: EndDialog(dialog, IDCANCEL); return TRUE;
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
    ChoosePages(*state);
    QueueRender(dialog, *state);
    return TRUE;
} catch (...) {
    EndDialog(dialog, -2);
    return TRUE;
}

}

HRESULT ShowPrintPreviewDialog(HINSTANCE instance, HWND owner, const PrintBookPlan& plan,
    const std::function<bool()>& cancelled)
{
    if (plan.pages.empty())
        return E_INVALIDARG;
    DialogState state{plan, cancelled};
    FbeRuntimeLocalization::LoadBundledPluginRuntimeStringFiles(instance, L"fbe.json", state.strings);
    const auto result = DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_PDF_PREVIEW), owner,
        DialogProc, reinterpret_cast<LPARAM>(&state));
    if (result == IDOK)
        return S_OK;
    if (result == IDCANCEL)
        return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    const auto code = GetLastError();
    return result == -1 && code ? HRESULT_FROM_WIN32(code) : E_FAIL;
}

}
