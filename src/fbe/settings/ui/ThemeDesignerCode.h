#pragma once

#include "../ComplexTheme.h"
#include "../EditorBackgrounds.h"
#include "PalettePreviewContrast.h"
#include "../../XmlSourceThemes.h"
#include "../../EditorEngine.h"
#include "../../RuntimeLocalization.h"
#include "../../source/ui/SourceEditorControl.h"
#include "SciLexer.h"

#include <map>

namespace ThemeDesignerCode
{
using Parameters = std::map<std::wstring, std::wstring>;

struct Snapshot
{
    std::wstring key;
    CString label;
    std::wstring json;
    Parameters parameters;
    bool verified = false;
};

inline std::wstring Colour(COLORREF value)
{
    if(value == CLR_DEFAULT) return L"automatic";
    wchar_t hex[8] = {};
    swprintf_s(hex, L"#%02X%02X%02X", GetRValue(value), GetGValue(value), GetBValue(value));
    return hex;
}

inline void CollectInterfaceColours(Parameters& values, const std::wstring& path, const ThemeManager::CustomPaletteColors& colours,
    ThemeManager::CustomPaletteBase base)
{
    COLORREF effective[THEME_COLOR_COUNT] = {};
    if(std::find(std::begin(colours.colors), std::end(colours.colors), ThemeManager::AutomaticPaletteColor) != std::end(colours.colors)) {
        ThemeManager::CustomPalette palette;
        palette.base = base;
        static_cast<ThemeManager::CustomPaletteColors&>(palette) = colours;
        ThemeManager::PreviewColors(INTERFACE_THEME_AUTOMATIC, INTERFACE_PALETTE_CLASSIC, &palette, effective);
    }
    for(int role = 0; role < THEME_COLOR_COUNT; ++role) {
        if(!colours.present[role]) continue;
        const auto color = colours.colors[role];
        const auto value = color == ThemeManager::AutomaticPaletteColor ?
            L"automatic (" + Colour(effective[role]) + L")" : Colour(color);
        values.emplace(path + ThemeManager::CustomPaletteRoleId(static_cast<ThemeColorRole>(role)), value);
    }
}

inline void CollectVariant(Parameters& values, const wchar_t* name, const ComplexThemes::Variant& variant)
{
    const std::wstring path = std::wstring(name) + L".";
    values.emplace(name, L"present");
    if(variant.interfaceColors) {
        values.emplace(path + L"interface.base", name);
        ThemeManager::CustomPaletteColors colors;
        ComplexThemes::CopyInterfaceColors(*variant.interfaceColors, colors);
        const auto base = wcscmp(name, L"dark") == 0 ? ThemeManager::CustomPaletteBase::Dark : ThemeManager::CustomPaletteBase::Light;
        CollectInterfaceColours(values, path + L"interface.", colors, base);
    }
    if(variant.body) {
        if(variant.body->text) values.emplace(path + L"body.text", Colour(*variant.body->text));
        if(variant.body->background) values.emplace(path + L"body.background", Colour(*variant.body->background));
    }
    if(variant.descriptionLayout)
        values.emplace(path + L"description.layout",
            *variant.descriptionLayout == ComplexThemes::DescriptionLayout::Classic ? L"classic" : L"modern");
    if(variant.xml) {
        if(variant.xml->baseId) values.emplace(path + L"xml.base", *variant.xml->baseId);
        for(int token = 0; token < XML_SRC_STYLE_TOKEN_COUNT; ++token) {
            const auto color = variant.xml->colors[token];
            if(color) values.emplace(path + L"xml.colors." + XmlSourceThemes::StyleTokenId(static_cast<XmlSrcStyleToken>(token)), Colour(*color));
        }
    }
    if(variant.fonts) {
        if(variant.fonts->bodyFamily)
            values.emplace(path + L"fonts.bodyFamily", variant.fonts->bodyFamily->empty() ? L"\"\"" : L"\"" + *variant.fonts->bodyFamily + L"\"");
        if(variant.fonts->xmlFamily)
            values.emplace(path + L"fonts.xmlFamily", variant.fonts->xmlFamily->empty() ? L"\"\"" : L"\"" + *variant.fonts->xmlFamily + L"\"");
        if(variant.fonts->bodySize) values.emplace(path + L"fonts.bodySize", std::to_wstring(*variant.fonts->bodySize));
        if(variant.fonts->xmlSize) values.emplace(path + L"fonts.xmlSize", std::to_wstring(*variant.fonts->xmlSize));
    }
}

inline Snapshot Complex(const ComplexThemes::Theme& theme)
{
    Snapshot result;
    result.key = L"complex:" + theme.id;
    result.label = theme.name.c_str();
    ComplexThemes::Theme parsed;
    std::wstring roundTrip, error;
    result.verified = ComplexThemes::Serialize(theme, result.json, error) &&
        ComplexThemes::Parse(result.json, parsed, error) &&
        ComplexThemes::Serialize(parsed, roundTrip, error) && roundTrip == result.json;
    if(theme.light) CollectVariant(result.parameters, L"light", *theme.light);
    if(theme.dark) CollectVariant(result.parameters, L"dark", *theme.dark);
    return result;
}

// The interface serializer uses compact JSON. This view only adds insignificant whitespace.
inline std::wstring IndentPalette(const std::wstring& compact)
{
    std::wstring text;
    size_t levels = 0;
    bool quoted = false, escaped = false;
    const auto newline = [&] { text += L'\n'; text.append(2 * levels, L' '); };
    for(wchar_t ch : compact) {
        if(quoted) {
            text += ch;
            if(escaped) escaped = false;
            else if(ch == L'\\') escaped = true;
            else if(ch == L'"') quoted = false;
            continue;
        }
        switch(ch) {
        case L'"': quoted = true; text += ch; break;
        case L'{': text += ch; ++levels; newline(); break;
        case L'}': if(levels) --levels; newline(); text += ch; break;
        case L',': text += ch; newline(); break;
        case L':': text += L": "; break;
        default: text += ch; break;
        }
    }
    return text + L'\n';
}

inline Snapshot Interface(const ThemeManager::CustomPalette& palette, std::wstring key = {})
{
    Snapshot result;
    result.key = key.empty() ? L"interface:" + palette.id : std::move(key);
    result.label = palette.name.c_str();
    const auto compact = ThemeManager::SerializeCustomPalette(palette);
    result.json = IndentPalette(compact);
    ThemeManager::CustomPalette parsed;
    std::wstring error;
    result.verified = ThemeManager::ParseCustomPalette(result.json, parsed, error) &&
        ThemeManager::SerializeCustomPalette(parsed) == compact;
    using Base = ThemeManager::CustomPaletteBase;
    const auto collect = [&](const wchar_t* variant, const wchar_t* label, const ThemeManager::CustomPaletteColors& colors, Base base) {
        const auto path = std::wstring(variant) + L".interface.";
        result.parameters.emplace(variant, L"present");
        result.parameters.emplace(path + L"base", label);
        CollectInterfaceColours(result.parameters, path, colors, base);
    };
    switch(palette.base) {
    case Base::Light: collect(L"light", L"light", palette, Base::Light); break;
    case Base::Dark: collect(L"dark", L"dark", palette, Base::Dark); break;
    case Base::Graphite: collect(L"dark", L"graphite", palette, Base::Graphite); break;
    case Base::Navy: collect(L"dark", L"navy", palette, Base::Navy); break;
    case Base::Sepia: collect(L"light", L"sepia", palette, Base::Sepia); break;
    }
    if(palette.systemDarkColors) collect(L"dark", L"dark", *palette.systemDarkColors, Base::Dark);
    return result;
}

struct Difference
{
    size_t added = 0, removed = 0, changed = 0;
    std::wstring text;
};

inline bool SameValue(const std::wstring& name, const std::wstring& first, const std::wstring& second)
{
    if(first == second) return true;
    const auto component = name.rfind(L'.');
    if(component == std::wstring::npos) return false;
    const auto property = name.substr(component + 1);
    return (property == L"bodyFamily" || property == L"xmlFamily") &&
        CString(first.c_str()).CompareNoCase(second.c_str()) == 0;
}

inline Difference Compare(const Parameters& current, const Parameters& reference)
{
    Difference result;
    Parameters all(reference);
    all.insert(current.begin(), current.end());
    for(const auto& item : all) {
        const auto next = current.find(item.first), before = reference.find(item.first);
        if(before == reference.end()) {
            ++result.added;
            result.text += L"+ " + item.first + L" = " + next->second + L"\n";
        } else if(next == current.end()) {
            ++result.removed;
            result.text += L"- " + item.first + L" = " + before->second + L"\n";
        } else if(!SameValue(item.first, next->second, before->second)) {
            ++result.changed;
            result.text += L"! " + item.first + L" = " + before->second + L" → " + next->second + L"\n";
        }
    }
    return result;
}

class Panel
{
    CComboBox m_reference;
    CButton m_copy, m_previous, m_next;
    CStatic m_status;
    SourceEditorControl m_editor;
    std::wstring m_raw;
    std::vector<std::wstring> m_keys;
    std::vector<Snapshot> m_snapshots;
    int m_current = -1;
    int m_differences = 0;

    static CStringA Utf8(const std::wstring& value)
    {
        const int length = static_cast<int>(value.size());
        const int bytes = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), length, nullptr, 0, nullptr, nullptr);
        CStringA encoded;
        if(bytes) {
            ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), length, encoded.GetBuffer(bytes), bytes, nullptr, nullptr);
            encoded.ReleaseBuffer(bytes);
        }
        return encoded;
    }

    bool EnsureEditor()
    {
        if(m_editor.IsWindow()) return true;
        if(!m_editor.Create(m_status.GetParent(), false)) return false;
        m_editor.ModifyStyle(0, WS_TABSTOP);
        m_editor.SetWindowPos(m_status, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        m_editor.Send(SCI_SETCODEPAGE, SC_CP_UTF8);
        m_editor.Send(SCI_SETUNDOCOLLECTION, 0);
        m_editor.Send(SCI_SETREADONLY, 1);
        m_editor.Send(SCI_SETWRAPMODE, SC_WRAP_WORD);
        m_editor.Send(SCI_SETMARGINTYPEN, 0, SC_MARGIN_NUMBER);
        ThemeManager::ApplyToWindow(m_editor.Handle());
        return true;
    }

    void Style(bool compare)
    {
        const auto background = ThemeManager::WindowColor();
        const auto foreground = ThemeManager::TextColor();
        m_editor.Send(SCI_STYLESETBACK, STYLE_DEFAULT, background);
        m_editor.Send(SCI_STYLESETFORE, STYLE_DEFAULT, foreground);
        m_editor.Send(SCI_STYLESETFONT, STYLE_DEFAULT, reinterpret_cast<sptr_t>("Consolas"));
        m_editor.Send(SCI_STYLESETSIZE, STYLE_DEFAULT, 10);
        m_editor.Send(SCI_STYLECLEARALL);
        m_editor.Send(SCI_SETCARETFORE, foreground);
        m_editor.Send(SCI_STYLESETBACK, STYLE_LINENUMBER, ThemeManager::Color(THEME_COLOR_CONTROL));
        m_editor.Send(SCI_STYLESETFORE, STYLE_LINENUMBER, foreground);
        m_editor.Send(SCI_SETILEXER, 0, reinterpret_cast<sptr_t>(CreateEditorLexer(compare ? "diff" : "json")));
        const bool dark = PalettePreviewContrast::ReadableInk(background) == RGB(255, 255, 255);
        const auto tone = [&](int style, ThemeColorRole role, COLORREF lightFallback, COLORREF darkFallback) {
            COLORREF color = ThemeManager::Color(role);
            if(color == foreground || EditorBackgrounds::HasLowTextContrast(color, background))
                color = dark ? darkFallback : lightFallback;
            if(ThemeManager::IsHighContrast() || EditorBackgrounds::HasLowTextContrast(color, background))
                color = foreground;
            m_editor.Send(SCI_STYLESETFORE, style, color);
        };
        if(compare) {
            tone(SCE_DIFF_ADDED, THEME_COLOR_SUCCESS, RGB(31, 107, 57), RGB(149, 228, 166));
            tone(SCE_DIFF_DELETED, THEME_COLOR_ERROR, RGB(160, 42, 52), RGB(255, 166, 168));
            tone(SCE_DIFF_CHANGED, THEME_COLOR_ACCENT, RGB(36, 74, 143), RGB(158, 194, 255));
        } else {
            tone(SCE_JSON_PROPERTYNAME, THEME_COLOR_ACCENT, RGB(36, 74, 143), RGB(158, 194, 255));
            tone(SCE_JSON_STRING, THEME_COLOR_SUCCESS, RGB(31, 107, 57), RGB(149, 228, 166));
            tone(SCE_JSON_NUMBER, THEME_COLOR_WARNING, RGB(119, 68, 134), RGB(232, 179, 243));
            tone(SCE_JSON_KEYWORD, THEME_COLOR_WARNING, RGB(119, 68, 134), RGB(232, 179, 243));
        }
    }

public:
    enum { ReferenceId = 0x7e58, CopyId = 0x7e59, PreviousId = 0x7e5a, NextId = 0x7e5b };

    void EnsureControls(HWND owner, HFONT font, HWND previous)
    {
        if(m_reference) return;
        const auto control = [&](LPCWSTR type, const CString& caption, DWORD style, int id) {
            HWND child = ::CreateWindowExW(0, type, caption, WS_CHILD | style, 0, 0, 1, 1, owner,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), _Module.GetModuleInstance(), NULL);
            if(!child) return child;
            ::SetWindowPos(child, previous, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            previous = child;
            ::SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
            ThemeManager::ApplyToWindow(child);
            return child;
        };
        m_reference = control(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, ReferenceId);
        m_copy = control(L"BUTTON", FbeLoadRuntimeStringByKey(L"fbe.settings.palette.code_copy", L"Copy JSON"), BS_PUSHBUTTON | WS_TABSTOP, CopyId);
        m_previous = control(L"BUTTON", FbeLoadRuntimeStringByKey(L"fbe.settings.palette.code_previous", L"Previous"), BS_PUSHBUTTON | WS_TABSTOP, PreviousId);
        m_next = control(L"BUTTON", FbeLoadRuntimeStringByKey(L"fbe.settings.palette.code_next", L"Next"), BS_PUSHBUTTON | WS_TABSTOP, NextId);
        m_status = control(L"STATIC", L"", SS_LEFT, 0);
    }

    ~Panel() { m_editor.Destroy(); }

    void Show(bool show)
    {
        for(HWND child : {m_reference.m_hWnd, m_copy.m_hWnd, m_previous.m_hWnd, m_next.m_hWnd, m_status.m_hWnd, m_editor.m_hWnd})
            ::ShowWindow(child, show ? SW_SHOWNA : SW_HIDE);
    }

    int Place(int x, int y, int width, int line, int gap, int height)
    {
        auto place = [](HWND child, int left, int top, int extent, int h) {
            ::SetWindowPos(child, nullptr, left, top, extent, h, SWP_NOZORDER | SWP_NOACTIVATE);
        };
        place(m_reference, x, y, width, 9 * line); y += line + gap;
        const int button = (width - 2 * gap) / 3;
        place(m_copy, x, y, button, line);
        place(m_previous, x + button + gap, y, button, line);
        place(m_next, x + 2 * (button + gap), y, width - 2 * (button + gap), line);
        y += line + gap;
        place(m_status, x, y, width, 2 * line); y += 2 * line + gap;
        place(m_editor, x, y, width, height);
        return y + height;
    }

    void Update(std::vector<Snapshot> snapshots, int current)
    {
        const int previous = m_reference.GetCurSel();
        const auto selected = previous > 0 && previous <= static_cast<int>(m_keys.size()) ?
            m_keys[previous - 1] : std::wstring();
        m_snapshots = std::move(snapshots);
        m_current = current;
        m_keys.clear();
        m_reference.ResetContent();
        m_reference.AddString(FbeLoadRuntimeStringByKey(L"fbe.settings.palette.code_no_compare", L"JSON only"));
        int choice = 0;
        for(int index = 0; index < static_cast<int>(m_snapshots.size()); ++index) {
            if(index == m_current) continue;
            const auto& item = m_snapshots[index];
            const int row = m_reference.AddString(item.label);
            if(row < 0) continue;
            m_reference.SetItemData(row, static_cast<DWORD_PTR>(index));
            m_keys.push_back(item.key);
            if(item.key == selected) choice = row;
        }
        m_reference.SetCurSel(choice);
        Render();
    }

    void Render()
    {
        if(m_current < 0 || !EnsureEditor()) return;
        const auto& current = m_snapshots[m_current];
        m_raw = current.json;
        CString status = current.verified ?
            FbeLoadRuntimeStringByKey(L"fbe.settings.palette.code_valid", L"JSON read back successfully.") :
            FbeLoadRuntimeStringByKey(L"fbe.settings.palette.code_invalid", L"The theme did not pass JSON validation.");
        const int reference = m_reference.GetCurSel();
        std::wstring shown = m_raw;
        m_differences = 0;
        if(reference > 0) {
            const auto& other = m_snapshots[m_reference.GetItemData(reference)];
            const auto diff = Compare(current.parameters, other.parameters);
            m_differences = static_cast<int>(diff.added + diff.removed + diff.changed);
            shown = diff.text;
            CString counts;
            counts.Format(FbeLoadRuntimeStringByKey(L"fbe.settings.palette.code_counts", L"Added %u   Removed %u   Changed %u"),
                static_cast<unsigned>(diff.added), static_cast<unsigned>(diff.removed), static_cast<unsigned>(diff.changed));
            status += L"\r\n" + counts;
        }
        m_status.SetWindowText(status);
        m_copy.EnableWindow(!m_raw.empty());
        m_previous.EnableWindow(m_differences > 0);
        m_next.EnableWindow(m_differences > 0);
        Style(reference > 0);
        const auto encoded = Utf8(shown);
        m_editor.Send(SCI_SETREADONLY, 0);
        m_editor.Send(SCI_SETTEXT, 0, reinterpret_cast<sptr_t>(encoded.GetString()));
        m_editor.Send(SCI_SETREADONLY, 1);
        m_editor.Send(SCI_SETMARGINWIDTHN, 0,
            m_editor.Send(SCI_TEXTWIDTH, STYLE_LINENUMBER, reinterpret_cast<sptr_t>("9999")) + 8);
        m_editor.Send(SCI_COLOURISE, 0, -1);
    }

    void Copy()
    {
        const auto encoded = Utf8(m_raw);
        m_editor.Send(SCI_COPYTEXT, encoded.GetLength(), reinterpret_cast<sptr_t>(encoded.GetString()));
    }

    void MoveDifference(int direction)
    {
        if(!m_differences) return;
        const auto line = m_editor.Send(SCI_LINEFROMPOSITION, m_editor.Send(SCI_GETCURRENTPOS));
        const auto target = (min(static_cast<sptr_t>(m_differences - 1), line) + direction + m_differences) % m_differences;
        m_editor.Send(SCI_GOTOLINE, target);
        m_editor.Send(SCI_SETSEL, m_editor.Send(SCI_POSITIONFROMLINE, target), m_editor.Send(SCI_GETLINEENDPOSITION, target));
        m_editor.SetFocus();
    }

    const SourceEditorControl& Editor() const { return m_editor; }
};
}

