#include <cmath>
#include <locale.h>
#include <optional>

namespace FbeScripts::ReportDialogs {
enum class FieldKind { Text, Number, Multiline, Checkbox, Radio, Select, MultiSelect, File, Folder, Group, Label };
struct Field {
    CString id, label, value;
    FieldKind kind = FieldKind::Text;
    std::vector<CString> choices, defaults;
    bool required = false, checked = false;
    std::optional<double> minimum, maximum;
};
struct Form {
    CString title;
    std::vector<Field> fields;
};

inline double FormNumber(const CString& value)
{
    const std::wstring json(value.GetString(), value.GetLength());
    size_t cursor = 0;
    if (json.empty() || (json[0] != L'-' && (json[0] < L'0' || json[0] > L'9')) ||
        !FbeRuntimeLocalization::JsonSkipValue(json, cursor) || cursor != json.size()) CheckError(E_INVALIDARG);
    auto locale = _create_locale(LC_NUMERIC, "C");
    if (!locale) CheckError(E_OUTOFMEMORY);
    wchar_t* end = nullptr;
    const double number = _wcstod_l(value, &end, locale);
    _free_locale(locale);
    if (!end || *end || !std::isfinite(number)) CheckError(E_INVALIDARG);
    return number;
}

inline Field ParseField(const std::wstring& raw)
{
    auto members = ReadJsonObject(raw);
    const auto take = [&](const wchar_t* key) {
        const auto member = members.find(key);
        if (member == members.end()) return std::wstring();
        auto value = std::move(member->second);
        members.erase(member);
        return value;
    };
    const auto text = [&](const wchar_t* key) {
        const auto value = take(key);
        return value.empty() ? CString() : ReadJsonText(value);
    };
    const auto kindText = text(L"type");
    static const std::map<CString, FieldKind> kinds = {
        {L"text", FieldKind::Text}, {L"number", FieldKind::Number}, {L"multiline", FieldKind::Multiline},
        {L"checkbox", FieldKind::Checkbox}, {L"radio", FieldKind::Radio}, {L"select", FieldKind::Select},
        {L"multiselect", FieldKind::MultiSelect}, {L"file", FieldKind::File}, {L"folder", FieldKind::Folder},
        {L"group", FieldKind::Group}, {L"label", FieldKind::Label}
    };
    const auto kind = kinds.find(kindText);
    if (kind == kinds.end()) CheckError(E_INVALIDARG);
    Field field;
    field.kind = kind->second;
    field.label = text(L"label");
    if (field.label.IsEmpty() || field.label.GetLength() > 512) CheckError(E_INVALIDARG);
    if (field.kind == FieldKind::Group || field.kind == FieldKind::Label) {
        if (!members.empty()) CheckError(E_INVALIDARG);
        return field;
    }
    field.id = text(L"id");
    if (field.id.IsEmpty() || field.id.GetLength() > 128) CheckError(E_INVALIDARG);
    const auto required = take(L"required");
    if (!required.empty() && required != L"true" && required != L"false") CheckError(E_INVALIDARG);
    field.required = required == L"true";
    const auto def = take(L"default");
    if (field.kind == FieldKind::Checkbox) {
        if (!def.empty() && def != L"true" && def != L"false") CheckError(E_INVALIDARG);
        field.checked = def == L"true";
    } else if (field.kind == FieldKind::Select || field.kind == FieldKind::MultiSelect || field.kind == FieldKind::Radio) {
        std::set<CString> choices, selected;
        const auto items = take(L"items");
        if (items.empty()) CheckError(E_INVALIDARG);
        for (const auto& item : ReadJsonArray(items)) {
            const auto value = ReadJsonText(item);
            if (value.IsEmpty() || value.GetLength() > 512 || !choices.insert(value).second) CheckError(E_INVALIDARG);
            field.choices.push_back(value);
        }
        const auto maxChoices = field.kind == FieldKind::Radio ? 8u : 128u;
        if (field.choices.empty() || field.choices.size() > maxChoices) CheckError(E_INVALIDARG);
        if (!def.empty()) {
            const auto defaults = field.kind == FieldKind::MultiSelect ? ReadJsonArray(def) : std::vector<std::wstring>{def};
            for (const auto& item : defaults) {
                const auto value = ReadJsonText(item);
                if (!choices.count(value) || !selected.insert(value).second) CheckError(E_INVALIDARG);
                field.defaults.push_back(value);
            }
        }
    } else if (field.kind == FieldKind::Number) {
        const auto minimum = take(L"min"), maximum = take(L"max");
        if (!minimum.empty()) field.minimum = FormNumber(minimum.c_str());
        if (!maximum.empty()) field.maximum = FormNumber(maximum.c_str());
        if (field.minimum && field.maximum && *field.minimum > *field.maximum) CheckError(E_INVALIDARG);
        if (!def.empty()) {
            const double number = FormNumber(def.c_str());
            if ((field.minimum && number < *field.minimum) || (field.maximum && number > *field.maximum)) CheckError(E_INVALIDARG);
            field.value = def.c_str();
        }
    } else if (!def.empty()) field.value = ReadJsonText(def);
    if (!members.empty() || field.value.GetLength() > 32767) CheckError(E_INVALIDARG);
    return field;
}

inline Form ParseForm(BSTR raw)
{
    Form result;
    std::set<CString> identifiers;
    for (const auto& member : ReadJsonObject(BatchJson(raw))) {
        if (member.first == L"title") result.title = ReadJsonText(member.second);
        else if (member.first == L"fields") {
            for (const auto& rawField : ReadJsonArray(member.second)) {
                auto field = ParseField(rawField);
                if (!field.id.IsEmpty() && !identifiers.insert(field.id).second) CheckError(E_INVALIDARG);
                result.fields.push_back(std::move(field));
            }
        } else CheckError(E_INVALIDARG);
    }
    if (result.fields.empty() || result.fields.size() > 64 || result.title.GetLength() > 512) CheckError(E_INVALIDARG);
    return result;
}

class FormDialog : public CDialogImpl<FormDialog> {
    struct Controls { HWND label = nullptr, value = nullptr, pick = nullptr; std::vector<HWND> radio; };
    static constexpr UINT PickerBase = 5900;
    const Form& form;
    std::vector<Controls> widgets;
    CFont font;
    int start = 0;
    UINT layoutDpi = 96;
    HRESULT error = S_OK;
    HWND status = nullptr;
    int Scale(int value) const { return UiMetrics::ScaleForDpi(value, layoutDpi); }
    int RowHeight(const Field& field) const
    {
        if (field.kind == FieldKind::Multiline || field.kind == FieldKind::MultiSelect) return Scale(78);
        if (field.kind == FieldKind::Radio) return Scale(23 * static_cast<int>(field.choices.size()) + 4);
        return Scale(33);
    }
    void Layout()
    {
        if (!status || widgets.size() != form.fields.size()) return;
        RECT area = {}; GetClientRect(&area);
        const int gap = Scale(8), buttonWidth = Scale(86), height = Scale(25), bottom = area.bottom - height - gap;
        ::MoveWindow(GetDlgItem(IDOK), area.right - 2 * buttonWidth - 2 * gap, bottom, buttonWidth, height, TRUE);
        ::MoveWindow(GetDlgItem(IDCANCEL), area.right - buttonWidth - gap, bottom, buttonWidth, height, TRUE);
        ::MoveWindow(status, gap, bottom, max(1, area.right - 2 * buttonWidth - 4 * gap), height, TRUE);
        const int labelWidth = (std::min)(static_cast<int>(area.right) / 3, Scale(182)), controlLeft = labelWidth + 2 * gap;
        const int controlWidth = max(1, area.right - controlLeft - gap);
        CClientDC dc(m_hWnd);
        const auto oldFont = dc.SelectFont(font);
        std::array<int, 64> heights = {};
        for (size_t i = 0; i < form.fields.size(); ++i) {
            const auto& field = form.fields[i];
            const bool onlyLabel = field.kind == FieldKind::Group || field.kind == FieldKind::Label;
            RECT labelSize = {0, 0, max(1, onlyLabel ? area.right - 2 * gap : labelWidth), 0};
            ::DrawTextW(dc, field.label, field.label.GetLength(), &labelSize, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
            heights[i] = max(RowHeight(field), static_cast<int>(labelSize.bottom) + Scale(13));
        }
        dc.SelectFont(oldFont);
        int lastPage = static_cast<int>(form.fields.size()) - 1;
        int lastPageHeight = heights[static_cast<size_t>(lastPage)];
        while (lastPage > 0 && lastPageHeight + heights[lastPage - 1] <= bottom - gap)
            lastPageHeight += heights[static_cast<size_t>(--lastPage)];
        start = (std::min)(start, lastPage);
        int top = gap, visible = 0;
        for (size_t i = 0; i < widgets.size(); ++i) {
            const auto& input = widgets[i];
            const auto& field = form.fields[i];
            const bool onlyLabel = field.kind == FieldKind::Group || field.kind == FieldKind::Label;
            const int textWidth = max(1, onlyLabel ? area.right - 2 * gap : labelWidth);
            const int row = heights[i];
            const bool show = static_cast<int>(i) >= start && top + row <= bottom;
            const auto position = [&](HWND hwnd, int x, int y, int width, int h) {
                if (!hwnd) return;
                if (show) ::MoveWindow(hwnd, x, y, width, h, TRUE);
                ::ShowWindow(hwnd, show ? SW_SHOWNA : SW_HIDE);
            };
            position(input.label, gap, top + Scale(3), textWidth, row - gap);
            const int pickerWidth = input.pick ? Scale(35) : 0;
            position(input.value, controlLeft, top, max(1, controlWidth - pickerWidth),
                field.kind == FieldKind::Select ? Scale(156) : RowHeight(field) - gap);
            position(input.pick, area.right - gap - pickerWidth, top, pickerWidth, Scale(25));
            for (size_t radio = 0; radio < input.radio.size(); ++radio)
                position(input.radio[radio], controlLeft, top + Scale(23 * static_cast<int>(radio)), controlWidth, Scale(23));
            if (show) { top += row; ++visible; }
        }
        SCROLLINFO scroll = {sizeof(scroll), SIF_RANGE | SIF_POS | SIF_PAGE};
        scroll.nMax = static_cast<int>(form.fields.size()) - 1;
        scroll.nPage = static_cast<UINT>(max(1, visible));
        scroll.nPos = start;
        ::SetScrollInfo(m_hWnd, SB_VERT, &scroll, TRUE);
    }

    Controls CreateField(const Field& field, size_t index)
    {
        Controls controls;
        controls.label = NewControl(m_hWnd, L"STATIC", field.label, SS_LEFT | SS_NOPREFIX, 0);
        if (field.kind == FieldKind::Group) {
            return controls;
        }
        if (field.kind == FieldKind::Label) return controls;
        const auto selected = [&](const CString& value) {
            return std::find(field.defaults.begin(), field.defaults.end(), value) != field.defaults.end();
        };
        const UINT id = 6000 + static_cast<UINT>(index) * 10;
        if (field.kind == FieldKind::Radio) {
            for (size_t choice = 0; choice < field.choices.size(); ++choice) {
                const auto& text = field.choices[choice];
                const auto button = NewControl(m_hWnd, L"BUTTON", text,
                    BS_AUTORADIOBUTTON | WS_TABSTOP | (choice == 0 ? WS_GROUP : 0), id + static_cast<UINT>(choice));
                ::SendMessageW(button, BM_SETCHECK, selected(text) ? BST_CHECKED : BST_UNCHECKED, 0);
                controls.radio.push_back(button);
            }
        } else if (field.kind == FieldKind::Checkbox) {
            controls.value = NewControl(m_hWnd, L"BUTTON", L"", WS_GROUP | WS_TABSTOP | BS_AUTOCHECKBOX, id);
            ::SendMessageW(controls.value, BM_SETCHECK, field.checked ? BST_CHECKED : BST_UNCHECKED, 0);
        } else if (field.kind == FieldKind::Select || field.kind == FieldKind::MultiSelect) {
            const bool multi = field.kind == FieldKind::MultiSelect;
            const DWORD style = multi ? LBS_EXTENDEDSEL | LBS_NOINTEGRALHEIGHT | WS_VSCROLL : CBS_DROPDOWNLIST | WS_VSCROLL;
            controls.value = NewControl(m_hWnd, multi ? L"LISTBOX" : L"COMBOBOX", L"", style | WS_GROUP | WS_TABSTOP, id,
                multi ? WS_EX_CLIENTEDGE : 0);
            for (size_t item = 0; item < field.choices.size(); ++item) {
                const auto& text = field.choices[item];
                ::SendMessageW(controls.value, multi ? LB_ADDSTRING : CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text.GetString()));
                if (selected(text)) ::SendMessageW(controls.value, multi ? LB_SETSEL : CB_SETCURSEL,
                    multi ? TRUE : item, multi ? static_cast<LPARAM>(item) : 0);
            }
        } else {
            const DWORD style = field.kind == FieldKind::Multiline ? ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL : ES_AUTOHSCROLL;
            controls.value = NewControl(m_hWnd, L"EDIT", field.value, style | WS_GROUP | WS_TABSTOP, id, WS_EX_CLIENTEDGE);
            ::SendMessageW(controls.value, EM_SETLIMITTEXT, 32767, 0);
            if (field.kind == FieldKind::File || field.kind == FieldKind::Folder)
                controls.pick = NewControl(m_hWnd, L"BUTTON", L"…", WS_TABSTOP, PickerBase + static_cast<UINT>(index));
        }
        return controls;
    }
public:
    enum { IDD = IDD_ARCHIVE_ENTRY };
    CString result = L"{\"schemaVersion\":1,\"status\":\"cancelled\"}";
    explicit FormDialog(const Form& value) : form(value) {}
    BEGIN_MSG_MAP(FormDialog)
        MESSAGE_HANDLER(WM_INITDIALOG, Init)
        MESSAGE_HANDLER(WM_SIZE, Size)
        MESSAGE_HANDLER(WM_DPICHANGED, Dpi)
        MESSAGE_HANDLER(WM_GETMINMAXINFO, Limits)
        MESSAGE_HANDLER(WM_FBE_THEMECHANGED, Theme)
        MESSAGE_HANDLER(WM_VSCROLL, Scroll)
        COMMAND_RANGE_HANDLER(PickerBase, PickerBase + 63, Pick)
        COMMAND_ID_HANDLER(IDOK, Accept)
        COMMAND_ID_HANDLER(IDCANCEL, Cancel)
    END_MSG_MAP()
    LRESULT Init(UINT, WPARAM, LPARAM, BOOL&)
    {
        try {
            layoutDpi = UiMetrics::DpiForWindow(m_hWnd);
            SetWindowText(form.title);
            ModifyStyle(0, WS_VSCROLL);
            ::ShowWindow(GetDlgItem(IDC_ARCHIVE_ENTRY_MESSAGE), SW_HIDE);
            ::ShowWindow(GetDlgItem(IDC_ARCHIVE_ENTRY_LIST), SW_HIDE);
            SetDlgItemText(IDOK, FbeLoadRuntimeStringByKey(L"fbe.common.ok", L"OK"));
            SetDlgItemText(IDCANCEL, FbeLoadRuntimeStringByKey(L"fbe.common.cancel", L"Cancel"));
            status = NewControl(m_hWnd, L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 0);
            for (size_t i = 0; i < form.fields.size(); ++i) widgets.push_back(CreateField(form.fields[i], i));
            Fonts(m_hWnd, font, layoutDpi);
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
    LRESULT Limits(UINT, WPARAM, LPARAM value, BOOL&) { SetDialogLimits(m_hWnd, *reinterpret_cast<MINMAXINFO*>(value), layoutDpi); return 0; }
    LRESULT Dpi(UINT, WPARAM dpi, LPARAM value, BOOL&) {
        const auto& r = *reinterpret_cast<const RECT*>(value);
        layoutDpi = LOWORD(dpi);
        Fonts(m_hWnd, font, layoutDpi);
        SetWindowPos(nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER);
        Layout(); return 0;
    }
    LRESULT Scroll(UINT, WPARAM instruction, LPARAM child, BOOL&)
    {
        if (child) return 0;
        switch (LOWORD(instruction)) {
        case SB_LINEUP: --start; break;
        case SB_LINEDOWN: ++start; break;
        case SB_PAGEUP: start -= 4; break;
        case SB_PAGEDOWN: start += 4; break;
        case SB_THUMBTRACK: case SB_THUMBPOSITION: start = HIWORD(instruction); break;
        case SB_TOP: start = 0; break;
        case SB_BOTTOM: start = static_cast<int>(form.fields.size()) - 1; break;
        }
        start = (std::clamp)(start, 0, static_cast<int>(form.fields.size()) - 1);
        Layout();
        return 0;
    }
    LRESULT Pick(WORD, WORD id, HWND, BOOL&)
    {
        try {
            const size_t field = static_cast<size_t>(id - PickerBase);
            if (field >= widgets.size()) return 0;
            ModernFileDialog::Request request;
            request.pickFolders = form.fields[field].kind == FieldKind::Folder;
            request.fileMustExist = !request.pickFolders;
            request.pathMustExist = true;
            request.title = form.fields[field].label.GetString();
            const auto selected = ModernFileDialog::Show(m_hWnd, request);
            if (selected.outcome == ModernFileDialog::Outcome::Failed) CheckError(selected.error);
            if (selected.outcome == ModernFileDialog::Outcome::Accepted)
                ::SetWindowTextW(widgets[field].value, selected.paths.front().c_str());
        } catch (const _com_error& e) { error = e.Error(); EndDialog(-1); }
        catch (...) { error = E_FAIL; EndDialog(-1); }
        return 0;
    }
    CString Value(size_t index)
    {
        const auto& field = form.fields[index];
        const auto& controls = widgets[index];
        if (field.kind == FieldKind::Checkbox) {
            const bool checked = ::SendMessageW(controls.value, BM_GETCHECK, 0, 0) == BST_CHECKED;
            if (field.required && !checked) CheckError(E_INVALIDARG);
            return checked ? L"true" : L"false";
        }
        if (field.kind == FieldKind::MultiSelect) {
            CString text = L"[";
            for (size_t item = 0; item < field.choices.size(); ++item) {
                if (::SendMessageW(controls.value, LB_GETSEL, item, 0) <= 0) continue;
                if (text.GetLength() > 1) text += L',';
                text += Quoted(field.choices[item]);
            }
            if (field.required && text.GetLength() == 1) CheckError(E_INVALIDARG);
            return text + L"]";
        }
        if (field.kind == FieldKind::Radio || field.kind == FieldKind::Select) {
            LRESULT selected = -1;
            if (field.kind == FieldKind::Select) selected = ::SendMessageW(controls.value, CB_GETCURSEL, 0, 0);
            else for (size_t i = 0; i < controls.radio.size(); ++i) {
                if (::SendMessageW(controls.radio[i], BM_GETCHECK, 0, 0) == BST_CHECKED) { selected = static_cast<LRESULT>(i); break; }
            }
            if (selected < 0 && field.required) CheckError(E_INVALIDARG);
            return selected < 0 ? CString(L"null") : Quoted(field.choices[static_cast<size_t>(selected)]);
        }
        const CString input = WindowText(controls.value);
        CString trimmed(input); trimmed.Trim();
        if (field.required && trimmed.IsEmpty()) CheckError(E_INVALIDARG);
        if (field.kind == FieldKind::Number) {
            if (trimmed.IsEmpty()) return L"null";
            const double value = FormNumber(trimmed);
            if ((field.minimum && value < *field.minimum) || (field.maximum && value > *field.maximum))
                CheckError(E_INVALIDARG);
            return trimmed;
        }
        if (!trimmed.IsEmpty() && (field.kind == FieldKind::File || field.kind == FieldKind::Folder)) {
            const DWORD attributes = ::GetFileAttributesW(trimmed);
            if (attributes == INVALID_FILE_ATTRIBUTES ||
                ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) != (field.kind == FieldKind::Folder))
                CheckError(E_INVALIDARG);
        }
        return Quoted(input);
    }
    LRESULT Accept(WORD, WORD, HWND, BOOL&)
    {
        size_t index = 0;
        try {
            CString data = L"{\"schemaVersion\":1,\"status\":\"ok\",\"values\":{";
            bool first = true;
            for (; index < form.fields.size(); ++index) {
                const auto& field = form.fields[index];
                if (field.id.IsEmpty()) continue;
                if (!first) data += L',';
                first = false;
                data += Quoted(field.id) + L":" + Value(index);
            }
            result = data + L"}}";
            EndDialog(IDOK);
        } catch (const _com_error& e) {
            if (e.Error() != E_INVALIDARG || index >= form.fields.size()) { error = e.Error(); EndDialog(-1); }
            else {
                start = static_cast<int>(index);
                Layout();
                ::SetWindowTextW(status, (FbeLoadRuntimeStringByKey(L"fbe.scripting.invalid_field", L"Check the field") +
                    L" — " + form.fields[index].label).GetString());
                const auto& controls = widgets[index];
                ::SetFocus(controls.value ? controls.value : controls.radio.front());
            }
        } catch (...) { error = E_FAIL; EndDialog(-1); }
        return 0;
    }
    LRESULT Cancel(WORD, WORD, HWND, BOOL&) { EndDialog(IDCANCEL); return 0; }
    CString Show(HWND owner)
    {
        ExtendedDialogs::ModalScope modal;
        const auto statusCode = DoModal(owner);
        CheckError(error);
        if (statusCode == -1) CheckError(E_FAIL);
        return result;
    }
};
}
