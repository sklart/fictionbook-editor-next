#include "ScriptBatchJson.h"
#include "ScriptClipboard.h"
#include <numeric>

namespace FbeScripts::ReportDialogs {
enum : UINT { CopyId = 5810, SaveId, SearchId, SearchTextId };

struct Table {
    CString title;
    std::vector<CString> columns;
    std::vector<std::vector<CString>> rows;
};

inline CString Quoted(const CString& value) { return L"\"" + JsonEscape(value) + L"\""; }

inline Table ParseTable(BSTR input)
{
    Table table;
    for (const auto& member : ReadJsonObject(BatchJson(input))) {
        if (member.first == L"title") table.title = ReadJsonText(member.second);
        else if (member.first == L"columns") {
            for (const auto& value : ReadJsonArray(member.second)) table.columns.push_back(ReadJsonText(value));
        } else if (member.first == L"rows") {
            for (const auto& value : ReadJsonArray(member.second)) {
                std::vector<CString> row;
                for (const auto& cell : ReadJsonArray(value)) {
                    if (cell.front() == L'[' || cell.front() == L'{') CheckError(E_INVALIDARG);
                    row.push_back(cell.front() == L'"' ? ReadJsonText(cell) : CString(cell == L"null" ? L"" : cell.c_str()));
                }
                table.rows.push_back(std::move(row));
            }
        } else CheckError(E_INVALIDARG);
    }
    if (table.columns.empty() || table.columns.size() > 64 || table.rows.size() > 10000) CheckError(E_INVALIDARG);
    for (const auto& row : table.rows) if (row.size() != table.columns.size()) CheckError(E_INVALIDARG);
    return table;
}

inline CString JoinRow(const std::vector<CString>& cells, wchar_t delimiter)
{
    CString text;
    bool first = true;
    for (const auto& cell : cells) {
        if (!first) text += delimiter;
        first = false;
        if (cell.Find(delimiter) >= 0 || cell.FindOneOf(L"\"\r\n") >= 0) {
            CString escaped = cell;
            escaped.Replace(L"\"", L"\"\"");
            text += L"\"" + escaped + L"\"";
        } else text += cell;
    }
    return text + L"\r\n";
}

inline CString WindowText(HWND window)
{
    const int length = ::GetWindowTextLengthW(window);
    CString value;
    const int written = ::GetWindowTextW(window, value.GetBuffer(length + 1), length + 1);
    value.ReleaseBuffer(written);
    return value;
}

inline HWND NewControl(HWND parent, LPCWSTR name, LPCWSTR text, DWORD style, UINT id, DWORD extended = 0)
{
    const HWND window = ::CreateWindowExW(extended, name, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 1, 1,
        parent, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id)), ::GetModuleHandleW(nullptr), nullptr);
    if (!window) CheckError(HRESULT_FROM_WIN32(::GetLastError()));
    return window;
}

inline void Fonts(HWND window, CFont& font)
{
    CFont replacement;
    replacement.Attach(UiMetrics::CreateDialogFontForDpi(UiMetrics::DpiForWindow(window)));
    if (!replacement) return;
    for (HWND child = ::GetWindow(window, GW_CHILD); child; child = ::GetWindow(child, GW_HWNDNEXT))
        ::SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(replacement.m_hFont), TRUE);
    font.DeleteObject();
    font.Attach(replacement.Detach());
}

inline void SetDialogLimits(HWND window, MINMAXINFO& limits)
{
    MONITORINFO area = {sizeof(area)};
    if (!::GetMonitorInfoW(::MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &area)) return;
    const auto dpi = UiMetrics::DpiForWindow(window);
    limits.ptMaxTrackSize.x = area.rcWork.right - area.rcWork.left;
    limits.ptMaxTrackSize.y = area.rcWork.bottom - area.rcWork.top;
    limits.ptMinTrackSize.x = (std::min)(limits.ptMaxTrackSize.x, static_cast<LONG>(UiMetrics::ScaleForDpi(410, dpi)));
    limits.ptMinTrackSize.y = (std::min)(limits.ptMaxTrackSize.y, static_cast<LONG>(UiMetrics::ScaleForDpi(250, dpi)));
}

class ReportDialog : public CDialogImpl<ReportDialog> {
    const Table* report;
    const CString title, text;
    std::vector<size_t> order;
    int sortColumn = -1;
    bool descending = false;
    CListViewCtrl list;
    HWND edit = nullptr, searchText = nullptr;
    CFont font;
    HRESULT error = S_OK;
    bool tableMode() const { return report != nullptr; }
    int Scale(int n) const { return UiMetrics::ScaleForDpi(n, UiMetrics::DpiForWindow(m_hWnd)); }
    void Refresh(const std::vector<size_t>& selection)
    {
        list.SetRedraw(FALSE);
        list.DeleteAllItems();
        for (size_t i = 0; i < order.size(); ++i) {
            const auto& row = report->rows[order[i]];
            const int item = list.InsertItem(static_cast<int>(i), row.front());
            for (size_t column = 1; column < row.size(); ++column)
                list.SetItemText(item, static_cast<int>(column), row[column]);
            if (std::find(selection.begin(), selection.end(), order[i]) != selection.end())
                list.SetItemState(item, LVIS_SELECTED, LVIS_SELECTED);
        }
        list.SetRedraw(TRUE);
        list.Invalidate();
    }
    std::vector<size_t> Selection() const
    {
        std::vector<size_t> selected;
        if (tableMode()) for (int item = -1; (item = list.GetNextItem(item, LVNI_SELECTED)) >= 0;)
            selected.push_back(order[static_cast<size_t>(item)]);
        return selected;
    }
    CString Contents(wchar_t delimiter, bool selectedOnly) const
    {
        if (!tableMode()) return text;
        const auto selected = selectedOnly ? Selection() : std::vector<size_t>();
        CString out = JoinRow(report->columns, delimiter);
        for (auto index : selected.empty() ? order : selected) out += JoinRow(report->rows[index], delimiter);
        return out;
    }
    void Layout()
    {
        if (!edit && !list.IsWindow()) return;
        RECT area = {}; GetClientRect(&area);
        const int gap = Scale(8), buttonWidth = Scale(94), height = Scale(25);
        const int bottom = area.bottom - height - gap;
        int top = gap;
        if (!tableMode()) {
            ::MoveWindow(searchText, gap, top, max(1, area.right - buttonWidth - 3 * gap), height, TRUE);
            ::MoveWindow(GetDlgItem(SearchId), area.right - buttonWidth - gap, top, buttonWidth, height, TRUE);
            top += height + gap;
        }
        ::MoveWindow(tableMode() ? list.m_hWnd : edit, gap, top, max(1, area.right - 2 * gap), max(1, bottom - gap - top), TRUE);
        ::MoveWindow(GetDlgItem(CopyId), gap, bottom, buttonWidth, height, TRUE);
        ::MoveWindow(GetDlgItem(SaveId), 2 * gap + buttonWidth, bottom, buttonWidth, height, TRUE);
        ::MoveWindow(GetDlgItem(IDOK), area.right - buttonWidth - gap, bottom, buttonWidth, height, TRUE);
    }
public:
    enum { IDD = IDD_ARCHIVE_ENTRY };
    CString result = L"{\"schemaVersion\":1,\"status\":\"cancelled\"}";
    ReportDialog(const Table* data, const CString& caption, const CString& content)
        : report(data), title(caption), text(content) {}
    BEGIN_MSG_MAP(ReportDialog)
        MESSAGE_HANDLER(WM_INITDIALOG, Init)
        MESSAGE_HANDLER(WM_SIZE, Size)
        MESSAGE_HANDLER(WM_DPICHANGED, Dpi)
        MESSAGE_HANDLER(WM_GETMINMAXINFO, Limits)
        MESSAGE_HANDLER(WM_FBE_THEMECHANGED, Theme)
        NOTIFY_HANDLER(IDC_ARCHIVE_ENTRY_LIST, LVN_COLUMNCLICK, Sort)
        COMMAND_ID_HANDLER(CopyId, Copy)
        COMMAND_ID_HANDLER(SaveId, Save)
        COMMAND_ID_HANDLER(SearchId, Search)
        COMMAND_ID_HANDLER(IDOK, Close)
        COMMAND_ID_HANDLER(IDCANCEL, Close)
    END_MSG_MAP()
    LRESULT Init(UINT, WPARAM, LPARAM, BOOL&)
    {
        try {
            SetWindowText(title);
            ::ShowWindow(GetDlgItem(IDC_ARCHIVE_ENTRY_MESSAGE), SW_HIDE);
            ::ShowWindow(GetDlgItem(IDCANCEL), SW_HIDE);
            SetDlgItemText(IDOK, FbeLoadRuntimeStringByKey(L"fbe.quality.close", L"Close"));
            NewControl(m_hWnd, L"BUTTON", FbeLoadRuntimeStringByKey(L"fbe.quality.copy", L"Copy"), WS_TABSTOP, CopyId);
            NewControl(m_hWnd, L"BUTTON", FbeLoadRuntimeStringByKey(L"fbe.quality.save", L"Save report"), WS_TABSTOP, SaveId);
            if (tableMode()) {
                list.Attach(GetDlgItem(IDC_ARCHIVE_ENTRY_LIST));
                list.ModifyStyle(LVS_SINGLESEL, LVS_SHOWSELALWAYS);
                list.SetExtendedListViewStyle(LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
                for (size_t column = 0; column < report->columns.size(); ++column)
                    list.InsertColumn(static_cast<int>(column), report->columns[column], LVCFMT_LEFT, Scale(146));
                order.resize(report->rows.size());
                std::iota(order.begin(), order.end(), size_t{0});
                Refresh({});
            } else {
                ::ShowWindow(GetDlgItem(IDC_ARCHIVE_ENTRY_LIST), SW_HIDE);
                edit = NewControl(m_hWnd, L"EDIT", text, WS_TABSTOP | ES_READONLY | ES_MULTILINE |
                    ES_AUTOVSCROLL | ES_AUTOHSCROLL | WS_VSCROLL | WS_HSCROLL, 0, WS_EX_CLIENTEDGE);
                searchText = NewControl(m_hWnd, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, SearchTextId, WS_EX_CLIENTEDGE);
                NewControl(m_hWnd, L"BUTTON", FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_find.find_next", L"Find next"), WS_TABSTOP, SearchId);
            }
            Fonts(m_hWnd, font);
            CenterWindow(GetParent());
            Layout();
            ThemeManager::ApplyToWindow(m_hWnd);
        } catch (const _com_error& e) { error = e.Error(); EndDialog(-1); }
        catch (const std::bad_alloc&) { error = E_OUTOFMEMORY; EndDialog(-1); }
        catch (const CAtlException& e) { error = e.m_hr; EndDialog(-1); }
        return TRUE;
    }
    LRESULT Size(UINT, WPARAM, LPARAM, BOOL&) { Layout(); return 0; }
    LRESULT Theme(UINT, WPARAM, LPARAM, BOOL&) { ThemeManager::ApplyToWindow(m_hWnd); return 0; }
    LRESULT Limits(UINT, WPARAM, LPARAM value, BOOL&) { SetDialogLimits(m_hWnd, *reinterpret_cast<MINMAXINFO*>(value)); return 0; }
    LRESULT Dpi(UINT, WPARAM, LPARAM value, BOOL&) {
        const auto& r = *reinterpret_cast<const RECT*>(value);
        SetWindowPos(nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER);
        Fonts(m_hWnd, font); Layout(); return 0;
    }
    LRESULT Sort(int, NMHDR* header, BOOL&)
    {
        const auto column = reinterpret_cast<NMLISTVIEW*>(header)->iSubItem;
        if (column < 0 || static_cast<size_t>(column) >= report->columns.size()) return 0;
        try {
            const auto selected = Selection();
            descending = sortColumn == column && !descending;
            sortColumn = column;
            std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
                const int comparison = report->rows[a][static_cast<size_t>(column)].CompareNoCase(report->rows[b][static_cast<size_t>(column)]);
                return descending ? comparison > 0 : comparison < 0;
            });
            Refresh(selected);
        } catch (...) { error = E_FAIL; EndDialog(-1); }
        return 0;
    }
    LRESULT Copy(WORD, WORD, HWND, BOOL&)
    {
        try {
            CString contents = Contents(L'\t', true);
            if (!tableMode()) {
                DWORD first = 0, last = 0;
                ::SendMessageW(edit, EM_GETSEL, reinterpret_cast<WPARAM>(&first), reinterpret_cast<LPARAM>(&last));
                if (first < last) contents = WindowText(edit).Mid(static_cast<int>(first), static_cast<int>(last - first));
            }
            Clipboard::Operation(m_hWnd, 158, {CComVariant(contents)});
        } catch (...) { error = E_FAIL; EndDialog(-1); }
        return 0;
    }
    LRESULT Save(WORD, WORD, HWND, BOOL&)
    {
        try {
            const COMDLG_FILTERSPEC tableFilters[] = {{L"CSV", L"*.csv"}, {L"TSV", L"*.tsv"}};
            const COMDLG_FILTERSPEC textFilters[] = {{L"TXT", L"*.txt"}};
            ModernFileDialog::Request request;
            request.save = request.pathMustExist = request.overwritePrompt = true;
            request.filters = tableMode() ? tableFilters : textFilters;
            request.filterCount = tableMode() ? _countof(tableFilters) : _countof(textFilters);
            request.defaultExtension = tableMode() ? L"csv" : L"txt";
            request.title = FbeLoadRuntimeStringByKey(L"fbe.quality.save", L"Save report").GetString();
            const auto target = ModernFileDialog::Show(m_hWnd, request);
            if (target.outcome == ModernFileDialog::Outcome::Failed) CheckError(target.error);
            if (target.outcome == ModernFileDialog::Outcome::Accepted) {
                const CString path(target.paths.front().c_str());
                const bool tsv = CString(::PathFindExtensionW(path)).CompareNoCase(L".tsv") == 0;
                if (!WriteScriptText(path, Contents(tsv ? L'\t' : L',', false), L"utf-8-bom")) CheckError(E_FAIL);
            }
        } catch (const _com_error& e) { error = e.Error(); EndDialog(-1); }
        catch (...) { error = E_FAIL; EndDialog(-1); }
        return 0;
    }
    LRESULT Search(WORD, WORD, HWND, BOOL&)
    {
        try {
            CString needle = WindowText(searchText), haystack = WindowText(edit);
            needle.MakeLower(); haystack.MakeLower();
            if (needle.IsEmpty()) return 0;
            DWORD end = 0;
            ::SendMessageW(edit, EM_GETSEL, 0, reinterpret_cast<LPARAM>(&end));
            int hit = haystack.Find(needle, static_cast<int>(end));
            if (hit < 0) hit = haystack.Find(needle);
            if (hit >= 0) {
                ::SetFocus(edit);
                ::SendMessageW(edit, EM_SETSEL, hit, hit + needle.GetLength());
                ::SendMessageW(edit, EM_SCROLLCARET, 0, 0);
            }
        } catch (...) { error = E_FAIL; EndDialog(-1); }
        return 0;
    }
    LRESULT Close(WORD, WORD id, HWND, BOOL&)
    {
        try {
            if (id == IDOK) {
                result = L"{\"schemaVersion\":1,\"status\":\"ok\"";
                if (tableMode()) {
                    result += L",\"selectedRows\":[";
                    bool first = true;
                    for (auto index : Selection()) {
                        if (!first) result += L',';
                        first = false;
                        result += std::to_wstring(index).c_str();
                    }
                    result += L']';
                }
                result += L'}';
            }
            EndDialog(id);
        } catch (...) { error = E_FAIL; EndDialog(-1); }
        return 0;
    }
    CString Show(HWND owner)
    {
        ExtendedDialogs::ModalScope modal;
        const auto status = DoModal(owner);
        CheckError(error);
        if (status == -1) CheckError(E_FAIL);
        return result;
    }
};

inline CString Diff(const CString& before, const CString& after)
{
    // Keep the common prefix and suffix, and show both sides of the changed
    // block. This runs in linear time even when every input line changed.
    const auto split = [](CString text) {
        text.Replace(L"\r\n", L"\n"); text.Replace(L'\r', L'\n');
        std::vector<CString> lines;
        for (int position = 0; ;) {
            const int next = text.Find(L'\n', position);
            lines.push_back(next < 0 ? text.Mid(position) : text.Mid(position, next - position));
            if (next < 0) break;
            position = next + 1;
        }
        return lines;
    };
    const auto a = split(before), b = split(after);
    size_t first = 0, endA = a.size(), endB = b.size();
    while (first < endA && first < endB && a[first] == b[first]) ++first;
    while (first < endA && first < endB && a[endA - 1] == b[endB - 1]) { --endA; --endB; }
    CString output;
    for (size_t i = 0; i < first; ++i) output += L"  " + a[i] + L"\r\n";
    for (size_t i = first; i < endA; ++i) output += L"− " + a[i] + L"\r\n";
    for (size_t i = first; i < endB; ++i) output += L"+ " + b[i] + L"\r\n";
    for (size_t i = endA; i < a.size(); ++i) output += L"  " + a[i] + L"\r\n";
    return output;
}
}
