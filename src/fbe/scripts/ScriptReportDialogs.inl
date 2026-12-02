#include "ScriptBatchJson.h"
#include "ScriptClipboard.h"
#include "ScriptLineDiff.h"
#include <richedit.h>
#include <numeric>

namespace FbeScripts::ReportDialogs {
enum : UINT { CopyId = 5810, SaveId, SearchId, SearchTextId, FoldId };

struct DiffColorRun {
    DiffKind kind;
    LONG start, end;
};

inline CString DiffText(const LineDiff& diff, bool fold, std::vector<DiffColorRun>& colors)
{
    CString output;
    output.Format(FbeLoadRuntimeStringByKey(L"fbe.scripting.preview.statistics",
        L"Added: %Iu   Removed: %Iu   Unchanged: %Iu"), diff.added, diff.removed, diff.equal);
    output += L"\r\n";
    if (diff.simplified) output += FbeLoadRuntimeStringByKey(L"fbe.scripting.preview.simplified",
        L"Simplified comparison: the change limit was reached.") + L"\r\n";
    output += L"\r\n";
    if (!fold)
        output.Preallocate(output.GetLength() + static_cast<int>((std::min)(diff.reportCharacters, DiffReportCharacterBudget)) + 128);
    LONG position = output.GetLength() - (diff.simplified ? 3 : 2);
    size_t characters = 0;
    bool truncated = false;
    const auto append = [&](const CString& value, DiffKind kind) {
        const auto length = static_cast<size_t>(value.GetLength()) + 2;
        if (truncated || characters + length > DiffReportCharacterBudget) {
            truncated = true;
            return;
        }
        characters += length;
        const auto start = position;
        output += value + L"\r\n";
        position += value.GetLength() + 1; // RichEdit uses a single character per line break.
        if (kind == DiffKind::Equal) return;
        if (!colors.empty() && colors.back().end == start && colors.back().kind == kind)
            colors.back().end = position;
        else colors.push_back({kind, start, position});
    };
    for (size_t i = 0; i < diff.lines.size() && !truncated;) {
        const auto& line = diff.lines[i];
        if (fold && line.kind == DiffKind::Equal) {
            size_t end = i + 1;
            while (end < diff.lines.size() && diff.lines[end].kind == DiffKind::Equal) ++end;
            if (end - i > 8) {
                for (int n = 0; n < 3; ++n) append(L"  " + diff.lines[i++].text, DiffKind::Equal);
                CString hidden;
                hidden.Format(FbeLoadRuntimeStringByKey(L"fbe.scripting.preview.hidden_lines",
                    L"… %Iu unchanged lines …"), end - i - 3);
                append(hidden, DiffKind::Omitted);
                i = end - 3;
            }
            while (i < end && !truncated) append(L"  " + diff.lines[i++].text, DiffKind::Equal);
            continue;
        }
        append((line.kind == DiffKind::Added ? L"+ " : (line.kind == DiffKind::Removed ? L"− " : L"  ")) +
            line.text, line.kind);
        ++i;
    }
    if (truncated) output += FbeLoadRuntimeStringByKey(L"fbe.scripting.preview.truncated",
        L"The report ends here because it reached the text limit.") + L"\r\n";
    return output;
}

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

inline void Fonts(HWND window, CFont& font, UINT dpi)
{
    CFont replacement;
    replacement.Attach(UiMetrics::CreateDialogFontForDpi(dpi));
    if (!replacement) return;
    for (HWND child = ::GetWindow(window, GW_CHILD); child; child = ::GetWindow(child, GW_HWNDNEXT))
        ::SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(replacement.m_hFont), TRUE);
    font.DeleteObject();
    font.Attach(replacement.Detach());
}

inline void SetDialogLimits(HWND window, MINMAXINFO& limits, UINT dpi)
{
    MONITORINFO area = {sizeof(area)};
    if (!::GetMonitorInfoW(::MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &area)) return;
    limits.ptMaxTrackSize.x = area.rcWork.right - area.rcWork.left;
    limits.ptMaxTrackSize.y = area.rcWork.bottom - area.rcWork.top;
    limits.ptMinTrackSize.x = (std::min)(limits.ptMaxTrackSize.x, static_cast<LONG>(UiMetrics::ScaleForDpi(410, dpi)));
    limits.ptMinTrackSize.y = (std::min)(limits.ptMaxTrackSize.y, static_cast<LONG>(UiMetrics::ScaleForDpi(250, dpi)));
}

class ReportDialog : public CDialogImpl<ReportDialog> {
    const Table* report;
    const LineDiff* preview;
    const CString title, text;
    std::vector<size_t> order;
    std::vector<DiffColorRun> diffColors;
    int sortColumn = -1;
    bool descending = false, foldUnchanged;
    UINT layoutDpi = 96;
    CListViewCtrl list;
    HWND edit = nullptr, searchText = nullptr;
    CFont font;
    HMODULE richEdit = nullptr;
    HRESULT error = S_OK;
    bool tableMode() const { return report != nullptr; }
    int Scale(int n) const { return UiMetrics::ScaleForDpi(n, layoutDpi); }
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
        if (preview) {
            std::vector<DiffColorRun> ignored;
            return DiffText(*preview, false, ignored);
        }
        if (!tableMode()) return text;
        const auto selected = selectedOnly ? Selection() : std::vector<size_t>();
        CString out = JoinRow(report->columns, delimiter);
        for (auto index : selected.empty() ? order : selected) out += JoinRow(report->rows[index], delimiter);
        return out;
    }
    void ColorDiff()
    {
        if (!preview || !edit) return;
        CHARRANGE selection = {};
        POINT scroll = {};
        ::SendMessageW(edit, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&selection));
        ::SendMessageW(edit, EM_GETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&scroll));
        ::SendMessageW(edit, WM_SETREDRAW, FALSE, 0);
        ::SendMessageW(edit, EM_SETREADONLY, FALSE, 0);
        const bool contrast = ThemeManager::IsHighContrast();
        const COLORREF normal = contrast ? ::GetSysColor(COLOR_WINDOWTEXT) : ThemeManager::TextColor();
        ::SendMessageW(edit, EM_SETBKGNDCOLOR, 0, contrast ? ::GetSysColor(COLOR_WINDOW) : ThemeManager::WindowColor());
        CHARFORMAT2W format = {};
        format.cbSize = sizeof(format);
        format.dwMask = CFM_COLOR;
        format.crTextColor = normal;
        ::SendMessageW(edit, EM_SETCHARFORMAT, SCF_DEFAULT, reinterpret_cast<LPARAM>(&format));
        ::SendMessageW(edit, EM_SETCHARFORMAT, SCF_ALL, reinterpret_cast<LPARAM>(&format));
        if (!contrast) for (const auto& run : diffColors) {
            const CHARRANGE range{run.start, run.end};
            ::SendMessageW(edit, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&range));
            format.crTextColor = run.kind == DiffKind::Added ? ThemeManager::SuccessColor() :
                (run.kind == DiffKind::Removed ? ThemeManager::ErrorColor() : ThemeManager::SecondaryTextColor());
            ::SendMessageW(edit, EM_SETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&format));
        }
        ::SendMessageW(edit, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&selection));
        ::SendMessageW(edit, EM_SETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&scroll));
        ::SendMessageW(edit, EM_SETREADONLY, TRUE, 0);
        ::SendMessageW(edit, WM_SETREDRAW, TRUE, 0);
        ::InvalidateRect(edit, nullptr, TRUE);
    }
    void RenderDiff()
    {
        diffColors.clear();
        const auto body = DiffText(*preview, foldUnchanged, diffColors);
        ::SetWindowTextW(edit, body);
        ColorDiff();
    }
    void Layout()
    {
        if (!edit && !list.IsWindow()) return;
        RECT area = {}; GetClientRect(&area);
        const int gap = Scale(8), buttonWidth = Scale(114), height = Scale(32);
        const int bottom = area.bottom - height - gap;
        int top = gap;
        if (!tableMode()) {
            ::MoveWindow(searchText, gap, top, max(1, area.right - buttonWidth - 3 * gap), height, TRUE);
            ::MoveWindow(GetDlgItem(SearchId), area.right - buttonWidth - gap, top, buttonWidth, height, TRUE);
            top += height + gap;
        }
        if (preview) {
            ::MoveWindow(GetDlgItem(FoldId), gap, top, max(1, area.right - 2 * gap), height, TRUE);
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
    ReportDialog(const Table* data, const CString& caption, const CString& content,
        const LineDiff* comparison = nullptr, bool fold = false)
        : report(data), preview(comparison), title(caption), text(content), foldUnchanged(fold) {}
    ~ReportDialog() { if (richEdit) ::FreeLibrary(richEdit); }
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
        COMMAND_ID_HANDLER(FoldId, Fold)
        COMMAND_ID_HANDLER(IDOK, Close)
        COMMAND_ID_HANDLER(IDCANCEL, Close)
    END_MSG_MAP()
    LRESULT Init(UINT, WPARAM, LPARAM, BOOL&)
    {
        try {
            layoutDpi = UiMetrics::DpiForWindow(m_hWnd);
            SetWindowText(title);
            ::ShowWindow(GetDlgItem(IDC_ARCHIVE_ENTRY_MESSAGE), SW_HIDE);
            ::ShowWindow(GetDlgItem(IDCANCEL), SW_HIDE);
            SetDlgItemText(IDOK, FbeLoadRuntimeStringByKey(L"fbe.quality.close", L"Close"));
            NewControl(m_hWnd, L"BUTTON", FbeLoadRuntimeStringByKey(L"fbe.quality.copy", L"Copy"), WS_TABSTOP | BS_MULTILINE, CopyId);
            NewControl(m_hWnd, L"BUTTON", FbeLoadRuntimeStringByKey(L"fbe.quality.save", L"Save report"), WS_TABSTOP | BS_MULTILINE, SaveId);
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
                if (preview) {
                    richEdit = ::LoadLibraryExW(L"Msftedit.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
                    if (!richEdit) CheckError(HRESULT_FROM_WIN32(::GetLastError()));
                    NewControl(m_hWnd, L"BUTTON", FbeLoadRuntimeStringByKey(L"fbe.scripting.preview.fold",
                        L"Hide long unchanged blocks"), WS_TABSTOP | BS_AUTOCHECKBOX, FoldId);
                    CheckDlgButton(FoldId, foldUnchanged ? BST_CHECKED : BST_UNCHECKED);
                }
                edit = NewControl(m_hWnd, preview ? L"RICHEDIT50W" : L"EDIT", text, WS_TABSTOP | ES_READONLY | ES_MULTILINE |
                    ES_AUTOVSCROLL | ES_AUTOHSCROLL | WS_VSCROLL | WS_HSCROLL, 0, WS_EX_CLIENTEDGE);
                if (preview) ::SendMessageW(edit, EM_EXLIMITTEXT, 0, DiffReportCharacterBudget + 4096);
                searchText = NewControl(m_hWnd, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, SearchTextId, WS_EX_CLIENTEDGE);
                NewControl(m_hWnd, L"BUTTON", FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_find.find_next", L"Find next"),
                    WS_TABSTOP | BS_MULTILINE, SearchId);
            }
            Fonts(m_hWnd, font, layoutDpi);
            CenterWindow(GetParent());
            Layout();
            ThemeManager::ApplyToWindow(m_hWnd);
            if (preview) RenderDiff();
        } catch (const _com_error& e) { error = e.Error(); EndDialog(-1); }
        catch (const std::bad_alloc&) { error = E_OUTOFMEMORY; EndDialog(-1); }
        catch (const CAtlException& e) { error = e.m_hr; EndDialog(-1); }
        return TRUE;
    }
    LRESULT Size(UINT, WPARAM, LPARAM, BOOL&) { Layout(); return 0; }
    LRESULT Theme(UINT, WPARAM, LPARAM, BOOL&) { ThemeManager::ApplyToWindow(m_hWnd); ColorDiff(); return 0; }
    LRESULT Limits(UINT, WPARAM, LPARAM value, BOOL&) { SetDialogLimits(m_hWnd, *reinterpret_cast<MINMAXINFO*>(value), layoutDpi); return 0; }
    LRESULT Dpi(UINT, WPARAM dpi, LPARAM value, BOOL&) {
        const auto& r = *reinterpret_cast<const RECT*>(value);
        const UINT formerDpi = layoutDpi;
        layoutDpi = LOWORD(dpi);
        if (list.IsWindow() && formerDpi != layoutDpi)
            for (size_t i = 0; i < report->columns.size(); ++i) {
                const int column = static_cast<int>(i);
                list.SetColumnWidth(column, ::MulDiv(list.GetColumnWidth(column), layoutDpi, formerDpi));
            }
        Fonts(m_hWnd, font, layoutDpi);
        SetWindowPos(nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER);
        Layout();
        ColorDiff();
        return 0;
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
                if (first < last) {
                    contents = WindowText(edit);
                    if (preview) contents.Replace(L"\r\n", L"\r");
                    contents = contents.Mid(static_cast<int>(first), static_cast<int>(last - first));
                    if (preview) contents.Replace(L"\r", L"\r\n");
                }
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
            if (preview) haystack.Replace(L"\r\n", L"\r");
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
    LRESULT Fold(WORD, WORD, HWND, BOOL&)
    {
        try {
            foldUnchanged = IsDlgButtonChecked(FoldId) == BST_CHECKED;
            RenderDiff();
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
                if (preview) {
                    CString fields;
                    fields.Format(L",\"added\":%zu,\"removed\":%zu,\"unchanged\":%zu,\"simplified\":%s,\"truncated\":%s",
                        preview->added, preview->removed, preview->equal, preview->simplified ? L"true" : L"false",
                        preview->reportCharacters > DiffReportCharacterBudget ? L"true" : L"false");
                    result += fields;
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

}
