#include "stdafx.h"
#include "../../testing/RuntimeTestScenarioMode.h"
#include "../../StartupTrace.h"
#include "SettingsGeneralPage.h"
#include "PalettePreviewClip.h"
#include "ThemeDesignerSampleParts.h"
#include "ThemeDesignerBodySample.h"
#include "ThemeDesignerCode.h"
#include "SettingsSourcePage.h"
#include "SettingsEditorPage.h"
#include "EditorFontFamilies.h"
#include "../SettingsDefaults.h"
#include "../../FindResultColors.h"
#include "../../XmlSourceThemes.h"
#include "../../EditorEngine.h"
#include "AppearancePreviewLayout.h"
#include "PalettePreviewContrast.h"
#include "..\\..\\Settings.h"
#include "..\\..\\ThemeManager.h"
#include "..\\..\\UiMetrics.h"
#include "../../toolbars/ToolbarFactory.h"
#include "..\\..\\RuntimeLocalization.h"
#include "..\\..\\res1.h"
#include "..\\..\\apputils.h"
#include "..\\..\\..\\common\\ModernFileDialog.h"
#include <initializer_list>
#include <functional>
#include <algorithm>
#include <cmath>

extern CSettings _Settings;

namespace
{
void TraceThemeDesignerTest(UINT_PTR mode, LPCSTR phase)
{
    LARGE_INTEGER timestamp = {}, frequency = {};
    ::QueryPerformanceCounter(&timestamp);
    ::QueryPerformanceFrequency(&frequency);
    CStringA breadcrumb;
    breadcrumb.Format("theme-designer mode=%Iu phase=%s tick=%I64u qpc=%I64d frequency=%I64d",
        mode, phase, ::GetTickCount64(), timestamp.QuadPart, frequency.QuadPart);
    StartupTrace::AppendTestStartupBreadcrumb(breadcrumb);
}

void SetText(HWND window, int controlId, LPCWSTR key, LPCWSTR fallback)
{
	::SetDlgItemText(window, controlId, FbeLoadRuntimeStringByKey(key, fallback));
}
}

class CPaletteCopyDialog : public CDialogImpl<CPaletteCopyDialog>
{
    CSettingsGeneralPage& m_page;
    CString m_name;
    bool m_inheritColors;
    CString m_title, m_prompt;
    std::function<bool(const CString&)> m_accept;
public:
    explicit CPaletteCopyDialog(CSettingsGeneralPage& page, bool inheritColors = false)
        : m_page(page), m_name(inheritColors ? CString() : page.SuggestedPaletteCopyName()), m_inheritColors(inheritColors) {}
    CPaletteCopyDialog(CSettingsGeneralPage& page, const CString& title, const CString& prompt,
        std::function<bool(const CString&)> accept)
        : m_page(page), m_inheritColors(false), m_title(title), m_prompt(prompt), m_accept(std::move(accept)) {}
    enum { IDD = IDD_SETTINGS_PALETTE_COPY };
    BEGIN_MSG_MAP(CPaletteCopyDialog)
        MESSAGE_HANDLER(WM_INITDIALOG, OnInitDialog)
        MESSAGE_HANDLER(WM_TIMER, OnTimer)
        COMMAND_ID_HANDLER(IDOK, OnCreate)
        COMMAND_ID_HANDLER(IDCANCEL, OnCancel)
    END_MSG_MAP()
    LRESULT OnInitDialog(UINT, WPARAM, LPARAM, BOOL&)
    {
        // This dialog supplies its own action labels; the generic system-dialog
        // localizer must not replace Create with the standard OK caption.
        ::SetPropW(m_hWnd, L"FBE_SKIP_SYSTEM_DIALOG_LOCALIZATION", reinterpret_cast<HANDLE>(1));
        SetWindowText(m_accept ? m_title : m_inheritColors ?
            FbeLoadRuntimeStringByKey(L"fbe.settings.palette.new_theme", L"New theme") :
            FbeLoadRuntimeStringByKey(L"fbe.settings.palette.create_own", L"Create your own theme"));
        SetDlgItemText(IDC_PALETTE_COPY_PROMPT, m_accept ? m_prompt :
            FbeLoadRuntimeStringByKey(L"fbe.settings.palette.copy_name", L"Name of the new interface palette:"));
        SetDlgItemText(IDC_PALETTE_COPY_NAME, m_name);
        SetDlgItemText(IDOK, FbeLoadRuntimeStringByKey(L"fbe.settings.palette.create", L"Create"));
        SetDlgItemText(IDCANCEL, FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_tools_settings.cancel", L"Cancel"));
        ::SendDlgItemMessageW(m_hWnd, IDC_PALETTE_COPY_NAME, EM_SETLIMITTEXT, 100, 0);
        ThemeManager::ApplyToWindow(m_hWnd);
        // Use the constructor's current DPI-aware font, including after it
        // has moved to a monitor with a different scale.
        const HFONT ownerFont = reinterpret_cast<HFONT>(::SendMessageW(GetParent(), WM_GETFONT, 0, 0));
        if(ownerFont) {
            ::SendMessageW(m_hWnd, WM_SETFONT, reinterpret_cast<WPARAM>(ownerFont), FALSE);
            for(HWND child = ::GetWindow(m_hWnd, GW_CHILD); child; child = ::GetWindow(child, GW_HWNDNEXT))
                ::SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(ownerFont), TRUE);
        }
        CenterWindow(GetParent());
        ::SetFocus(GetDlgItem(IDC_PALETTE_COPY_NAME));
        ::SendDlgItemMessageW(m_hWnd, IDC_PALETTE_COPY_NAME, EM_SETSEL, 0, -1);
        const ULONG_PTR testMode = reinterpret_cast<ULONG_PTR>(::GetPropW(m_page.m_hWnd, L"FBE.PaletteManagerTest"));
        if(RuntimeTests::IsScenario(L"custom-palette-manage") && (testMode == 4 || testMode == 5 || testMode == 6)) SetTimer(0x5043, 1);
        return FALSE;
    }
    LRESULT OnTimer(UINT, WPARAM id, LPARAM, BOOL&)
    {
        if(id == 0x5043) {
            KillTimer(id);
            const HFONT font = reinterpret_cast<HFONT>(::SendMessageW(m_hWnd, WM_GETFONT, 0, 0));
            const HFONT parentFont = reinterpret_cast<HFONT>(::SendMessageW(GetParent(), WM_GETFONT, 0, 0));
            LOGFONTW actual = {}, expected = {};
            CString create, cancel; GetDlgItemText(IDOK, create); GetDlgItemText(IDCANCEL, cancel);
            const bool typography = font && parentFont && ::GetObjectW(font, sizeof(actual), &actual) == sizeof(actual) &&
                ::GetObjectW(parentFont, sizeof(expected), &expected) == sizeof(expected) &&
                actual.lfHeight == expected.lfHeight && _wcsicmp(actual.lfFaceName, expected.lfFaceName) == 0 &&
                create == FbeLoadRuntimeStringByKey(L"fbe.settings.palette.create", L"Create") &&
                cancel == FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_tools_settings.cancel", L"Cancel");
            const UINT_PTR detail = (font ? 1U : 0U) | (parentFont ? 2U : 0U) |
                (actual.lfHeight == expected.lfHeight ? 4U : 0U) | (_wcsicmp(actual.lfFaceName, expected.lfFaceName) == 0 ? 8U : 0U) |
                (create == FbeLoadRuntimeStringByKey(L"fbe.settings.palette.create", L"Create") ? 16U : 0U) |
                (cancel == FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_tools_settings.cancel", L"Cancel") ? 32U : 0U);
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteCopyFontDetail", reinterpret_cast<HANDLE>(detail));
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteCopyDialogAudit", reinterpret_cast<HANDLE>(typography ? 1 : 2));
            SetDlgItemText(IDC_PALETTE_COPY_NAME, L"Моя Solarized");
            const ULONG_PTR testMode = reinterpret_cast<ULONG_PTR>(::GetPropW(m_page.m_hWnd, L"FBE.PaletteManagerTest"));
            ::PostMessageW(GetDlgItem(IDC_PALETTE_COPY_NAME), WM_KEYDOWN, testMode == 6 ? VK_ESCAPE : VK_RETURN, 0);
        }
        return 0;
    }
    LRESULT OnCreate(WORD, WORD, HWND, BOOL&)
    {
        GetDlgItemText(IDC_PALETTE_COPY_NAME, m_name); m_name.Trim();
        if(!(m_accept ? m_accept(m_name) : m_page.StagePaletteCopy(m_name, m_inheritColors))) {
            MessageBox(FbeLoadRuntimeStringByKey(L"fbe.settings.palette.copy_invalid_or_duplicate", L"Enter a unique, non-empty name of up to 100 characters without control characters."),
                FbeLoadRuntimeStringByKey(L"fbe.settings.validation.caption", L"Settings"), MB_OK | MB_ICONWARNING);
            ::SetFocus(GetDlgItem(IDC_PALETTE_COPY_NAME));
            return 0;
        }
        EndDialog(IDOK); return 0;
    }
    LRESULT OnCancel(WORD, WORD, HWND, BOOL&) { EndDialog(IDCANCEL); return 0; }
};

namespace PaletteDetails
{
constexpr int fields[] = {IDC_PALETTE_DETAILS_NAME, IDC_PALETTE_DETAILS_AUTHOR, IDC_PALETTE_DETAILS_DESCRIPTION};
constexpr int labels[] = {IDC_PALETTE_DETAILS_NAME_LABEL, IDC_PALETTE_DETAILS_AUTHOR_LABEL, IDC_PALETTE_DETAILS_DESCRIPTION_LABEL};
constexpr int limits[] = {100, 100, 1000};

CString Label(int index)
{
    switch(index) {
    case 0: return FbeLoadRuntimeStringByKey(L"fbe.settings.palette.property_name", L"Name");
    case 1: return FbeLoadRuntimeStringByKey(L"fbe.settings.palette.property_author", L"Author");
    default: return FbeLoadRuntimeStringByKey(L"fbe.settings.palette.property_description", L"Description");
    }
}

CString DisplayDescription(const std::wstring& value)
{
    CString description(value.c_str());
    description.Replace(L"\r\n", L"\n");
    description.Replace(L"\r", L"\n");
    description.Replace(L"\n", L"\r\n");
    return description;
}

struct Values
{
    CString name, author, description;

    static Values Read(HWND window)
    {
        const CWindow form(window);
        Values values;
        form.GetDlgItemText(fields[0], values.name);
        form.GetDlgItemText(fields[1], values.author);
        form.GetDlgItemText(fields[2], values.description);
        return values;
    }

    static Values FromPalette(const ThemeManager::CustomPalette& palette)
    {
        return {palette.name.c_str(), palette.author.c_str(), DisplayDescription(palette.description)};
    }

    void Show(HWND window, bool readOnly) const
    {
        CWindow form(window);
        form.SetDlgItemText(fields[0], name);
        form.SetDlgItemText(fields[1], author);
        form.SetDlgItemText(fields[2], description);
        for(int id : fields) ::SendDlgItemMessageW(window, id, EM_SETREADONLY, readOnly, 0);
    }

    bool Apply(CSettingsGeneralPage& page, const ThemeManager::CustomPalette& previous) const
    {
        if(name == previous.name.c_str() && author == previous.author.c_str() &&
            description == DisplayDescription(previous.description)) return true;
        CString title = name, editedDescription = description;
        title.Trim();
        editedDescription.Replace(L"\r\n", L"\n");
        return page.StagePaletteDetails(title.GetString(), author.GetString(),
            description == DisplayDescription(previous.description) ? previous.description : std::wstring(editedDescription.GetString()));
    }
};

void WarnInvalid(HWND owner)
{
    ThemeManager::MessageBox(owner, FbeLoadRuntimeStringByKey(L"fbe.settings.palette.invalid_properties",
        L"Enter a theme name and remove any control characters from the fields."),
        FbeLoadRuntimeStringByKey(L"fbe.settings.validation.caption", L"Settings"), MB_OK | MB_ICONWARNING);
}
}

class CPaletteDetailsDialog : public CDialogImpl<CPaletteDetailsDialog>
{
    const PaletteDetails::Values m_values;
    const std::function<bool(const PaletteDetails::Values&)> m_accept;
public:
    CPaletteDetailsDialog(const PaletteDetails::Values& values,
        std::function<bool(const PaletteDetails::Values&)> accept) : m_values(values), m_accept(std::move(accept)) {}
    enum { IDD = IDD_SETTINGS_PALETTE_DETAILS };
    BEGIN_MSG_MAP(CPaletteDetailsDialog)
        MESSAGE_HANDLER(WM_INITDIALOG, OnInitDialog)
        COMMAND_ID_HANDLER(IDOK, OnAccept)
        COMMAND_ID_HANDLER(IDCANCEL, OnCancel)
    END_MSG_MAP()
    LRESULT OnInitDialog(UINT, WPARAM, LPARAM, BOOL&)
    {
        SetWindowText(FbeLoadRuntimeStringByKey(L"fbe.settings.palette.properties", L"Theme properties"));
        for(int i = 0; i < _countof(PaletteDetails::fields); ++i) {
            SetDlgItemText(PaletteDetails::labels[i], PaletteDetails::Label(i));
            ::SendDlgItemMessageW(m_hWnd, PaletteDetails::fields[i], EM_SETLIMITTEXT, PaletteDetails::limits[i], 0);
        }
        SetDlgItemText(IDOK, FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_tools_settings.ok", L"OK"));
        SetDlgItemText(IDCANCEL, FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_tools_settings.cancel", L"Cancel"));
        m_values.Show(m_hWnd, false);
        ThemeManager::ApplyToWindow(m_hWnd);
        CenterWindow(GetParent());
        return TRUE;
    }
    LRESULT OnAccept(WORD, WORD, HWND, BOOL&)
    {
        if(m_accept(PaletteDetails::Values::Read(m_hWnd))) EndDialog(IDOK);
        else PaletteDetails::WarnInvalid(m_hWnd);
        return 0;
    }
    LRESULT OnCancel(WORD, WORD, HWND, BOOL&) { EndDialog(IDCANCEL); return 0; }
};

class CComplexThemeComponentsDialog : public CDialogImpl<CComplexThemeComponentsDialog>
{
    static constexpr int kChoices[] = {
        IDC_COMPLEX_INTERFACE, IDC_COMPLEX_BODY, IDC_COMPLEX_DESCRIPTION, IDC_COMPLEX_XML, IDC_COMPLEX_FONTS
    };
    unsigned m_available;

public:
    enum { IDD = IDD_SETTINGS_COMPLEX_COMPONENTS };
    enum Component : unsigned { Interface = 1U, Body = 2U, Description = 4U, Xml = 8U, Fonts = 16U };
    unsigned selected = 0;

    explicit CComplexThemeComponentsDialog(unsigned available) : m_available(available) {}

    BEGIN_MSG_MAP(CComplexThemeComponentsDialog)
        MESSAGE_HANDLER(WM_INITDIALOG, OnInit)
        COMMAND_RANGE_HANDLER(IDC_COMPLEX_INTERFACE, IDC_COMPLEX_FONTS, OnSelection)
        COMMAND_ID_HANDLER(IDOK, OnClose)
        COMMAND_ID_HANDLER(IDCANCEL, OnClose)
    END_MSG_MAP()

    LRESULT OnInit(UINT, WPARAM, LPARAM, BOOL&)
    {
        CenterWindow(GetParent());
        SetWindowText(FbeLoadRuntimeStringByKey(L"fbe.settings.palette.complex_components", L"Apply theme components"));
        SetText(m_hWnd, IDC_COMPLEX_INTERFACE, L"fbe.dialog.idd_options.interface", L"Interface");
        SetText(m_hWnd, IDC_COMPLEX_BODY, L"fbe.settings.palette.body_group", L"Book body");
        SetText(m_hWnd, IDC_COMPLEX_DESCRIPTION, L"fbe.settings.palette.description_group", L"Book description");
        SetText(m_hWnd, IDC_COMPLEX_XML, L"fbe.settings.palette.xml_group", L"XML source");
        SetText(m_hWnd, IDC_COMPLEX_FONTS, L"fbe.settings.palette.complex_fonts", L"Fonts");
        SetText(m_hWnd, IDOK, L"fbe.settings.palette.chooser_apply", L"Apply");
        SetText(m_hWnd, IDCANCEL, L"fbe.dialog.idd_tools_settings.cancel", L"Cancel");
        for(unsigned i = 0; i < _countof(kChoices); ++i) {
            const bool available = (m_available & (1U << i)) != 0;
            CheckDlgButton(kChoices[i], available ? BST_CHECKED : BST_UNCHECKED);
            GetDlgItem(kChoices[i]).EnableWindow(available);
        }
        BOOL handled = FALSE;
        OnSelection(0, 0, nullptr, handled);
        ThemeManager::ApplyToWindow(m_hWnd);
        return TRUE;
    }

    LRESULT OnSelection(WORD, WORD, HWND, BOOL&)
    {
        selected = 0;
        for(unsigned i = 0; i < _countof(kChoices); ++i)
            if(IsDlgButtonChecked(kChoices[i]) == BST_CHECKED) selected |= 1U << i;
        selected &= m_available;
        GetDlgItem(IDOK).EnableWindow(selected != 0);
        return 0;
    }

    LRESULT OnClose(WORD, WORD id, HWND, BOOL&)
    {
        if(id == IDCANCEL || selected) EndDialog(id);
        return 0;
    }
};

class CDesignerFontPanel
{
    std::array<HWND, 3> m_labels = {};
    std::array<HWND, 2> m_sizeLabels = {};
    std::array<HWND, 3> m_samples = {};
    std::array<HFONT, 3> m_fonts = {};
    std::array<int, 2> m_missing = {CB_ERR, CB_ERR};
    std::array<CComboBox, 2> m_families;
    std::array<CComboBox, 2> m_sizes;
    CStatic m_system, m_note;
    bool m_loadedChoices = false;
    enum Family { BodyFamily, XmlFamily };

    static void AddFamilyChoices(CComboBox& combo)
    {
        EditorFontFamilies::Fill(combo, CString());
        combo.InsertString(0, FbeLoadRuntimeStringByKey(L"fbe.settings.palette.font_inherit", L"Inherit editor setting"));
        combo.InsertString(1, FbeLoadRuntimeStringByKey(L"fbe.settings.palette.font_default", L"Default"));
    }

    void SelectFamily(Family family, const std::optional<std::wstring>& value)
    {
        auto& combo = m_families[family];
        int& missing = m_missing[family];
        if(missing != CB_ERR) combo.DeleteString(missing);
        missing = CB_ERR;
        int choice = !value ? 0 : 1;
        if(value && !value->empty()) {
            choice = combo.FindStringExact(1, value->c_str());
            if(choice <= 1) {
                missing = combo.AddString(value->c_str());
                choice = missing;
            }
        }
        combo.SetCurSel(choice);
    }

    std::optional<std::wstring> ReadFamily(Family family) const
    {
        const auto& combo = m_families[family];
        const int row = combo.GetCurSel();
        if(row < 1) return std::nullopt;
        CString name;
        if(row > 1) combo.GetLBText(row, name);
        return std::wstring(name.GetString());
    }

    void SetSample(size_t index, const CString& face, int pointSize, UINT dpi)
    {
        LOGFONTW spec = {};
        // The small swatches show the typeface. The editor preview uses the full size.
        spec.lfHeight = -MulDiv(min(DEFAULT_EDITOR_FONT_SIZE, pointSize), dpi, 72);
        spec.lfCharSet = DEFAULT_CHARSET;
        wcsncpy_s(spec.lfFaceName, face.GetString(), _TRUNCATE);
        HFONT font = ::CreateFontIndirectW(&spec);
        if(!font) return;
        ::SendMessageW(m_samples[index], WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        if(m_fonts[index]) ::DeleteObject(m_fonts[index]);
        m_fonts[index] = font;
    }

public:
    enum { BodyId = 0x7e55, XmlId = 0x7e56, SizeId = 0x7e57, XmlSizeId = 0x7e5c };

    ~CDesignerFontPanel()
    {
        for(HFONT font : m_fonts) if(font) ::DeleteObject(font);
    }

    void EnsureControls(HWND owner, HFONT font, HWND previous)
    {
        if(m_system) return;
        const auto control = [&](LPCWSTR type, const CString& caption, DWORD style, int id = 0) {
            HWND child = ::CreateWindowExW(0, type, caption, WS_CHILD | style, 0, 0, 1, 1, owner,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), _Module.GetModuleInstance(), NULL);
            if(!child) return child;
            ::SetWindowPos(child, previous, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            previous = child;
            ::SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
            ThemeManager::ApplyToWindow(child);
            return child;
        };
        m_labels[0] = control(L"STATIC", FbeLoadRuntimeStringByKey(L"fbe.settings.palette.font_interface", L"Interface font"), SS_LEFT);
        m_labels[1] = control(L"STATIC", FbeLoadRuntimeStringByKey(L"fbe.settings.palette.body_group", L"Book body"), SS_LEFT);
        m_labels[2] = control(L"STATIC", FbeLoadRuntimeStringByKey(L"fbe.settings.palette.xml_group", L"XML source"), SS_LEFT);
        const CString sizeLabel = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.font_shared_size", L"Size (pt)");
        for(HWND& label : m_sizeLabels) label = control(L"STATIC", sizeLabel, SS_LEFT);
        m_system = control(L"STATIC", FbeLoadRuntimeStringByKey(L"fbe.settings.palette.font_system", L"System"), SS_LEFT);
        const DWORD comboStyle = CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL;
        m_families[BodyFamily] = control(WC_COMBOBOXW, L"", comboStyle, BodyId);
        m_families[XmlFamily] = control(WC_COMBOBOXW, L"", comboStyle, XmlId);
        m_sizes[BodyFamily] = control(WC_COMBOBOXW, L"", comboStyle, SizeId);
        m_sizes[XmlFamily] = control(WC_COMBOBOXW, L"", comboStyle, XmlSizeId);
        for(HWND& sample : m_samples)
            sample = control(L"STATIC", L"АБВ абв 0123 &<>\nABC abc 4567 #@!", SS_LEFT | SS_NOPREFIX);
        m_note = control(L"STATIC", L"", SS_LEFT);
    }

    void Show(bool show)
    {
        if(!m_system) return;
        const int command = show ? SW_SHOWNA : SW_HIDE;
        for(HWND control : m_labels) ::ShowWindow(control, command);
        for(HWND control : m_sizeLabels) ::ShowWindow(control, command);
        for(HWND control : m_samples) ::ShowWindow(control, command);
        for(auto& combo : m_families) combo.ShowWindow(command);
        for(auto& combo : m_sizes) combo.ShowWindow(command);
        m_system.ShowWindow(command);
        m_note.ShowWindow(command);
    }

    int Place(int x, int top, int width, int line, int gap)
    {
        auto place = [&](HWND control, int y, int height) {
            ::SetWindowPos(control, NULL, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
        };
        int y = top;
        place(m_labels[0], y, line); y += line;
        place(m_system, y, line); y += line;
        place(m_samples[0], y, 2 * line); y += 2 * line + gap;
        const int sizeWidth = min(width / 2, 6 * line);
        const int sizeX = x + width - sizeWidth;
        const int familyWidth = max(1, width - sizeWidth - gap);
        const UINT flags = SWP_NOZORDER | SWP_NOACTIVATE;
        for(size_t family = 0; family < m_families.size(); ++family) {
            ::SetWindowPos(m_labels[family + 1], NULL, x, y, familyWidth, line, flags);
            ::SetWindowPos(m_sizeLabels[family], NULL, sizeX, y, sizeWidth, line, flags);
            y += line;
            ::SetWindowPos(m_families[family], NULL, x, y, familyWidth, 8 * line, flags);
            ::SetWindowPos(m_sizes[family], NULL, sizeX, y, sizeWidth, 8 * line, flags);
            y += line;
            place(m_samples[family + 1], y, 2 * line + gap); y += 2 * (line + gap);
        }
        place(m_note, y, 3 * line);
        return y + 3 * line;
    }

    void Update(const ComplexThemes::Fonts* fonts, bool editable, const CString& bodyFace, const CString& xmlFace,
        int bodySize, int xmlSize, HFONT interfaceFont, UINT dpi)
    {
        if(!m_loadedChoices) {
            for(auto& combo : m_families) AddFamilyChoices(combo);
            const CString inherit = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.font_size_inherit", L"Inherit");
            for(auto& sizes : m_sizes) sizes.AddString(inherit);
            for(int size = 6; size <= 72; ++size) {
                CString label;
                label.Format(L"%d", size);
                for(auto& sizes : m_sizes) sizes.AddString(label);
            }
            m_loadedChoices = true;
        }
        SelectFamily(BodyFamily, fonts ? fonts->bodyFamily : std::nullopt);
        SelectFamily(XmlFamily, fonts ? fonts->xmlFamily : std::nullopt);
        m_sizes[BodyFamily].SetCurSel(fonts && fonts->bodySize ? *fonts->bodySize - 5 : 0);
        m_sizes[XmlFamily].SetCurSel(fonts && fonts->xmlSize ? *fonts->xmlSize - 5 : 0);
        for(auto& combo : m_families) combo.EnableWindow(editable);
        for(auto& combo : m_sizes) combo.EnableWindow(editable);
        if(interfaceFont) ::SendMessageW(m_samples[0], WM_SETFONT, reinterpret_cast<WPARAM>(interfaceFont), TRUE);
        SetSample(1, m_missing[BodyFamily] == CB_ERR ? bodyFace : CString(DEFAULT_FONT), bodySize, dpi);
        SetSample(2, m_missing[XmlFamily] == CB_ERR ? xmlFace : CString(DEFAULT_SRCFONT), xmlSize, dpi);
        CString note;
        if(m_missing[BodyFamily] != CB_ERR || m_missing[XmlFamily] != CB_ERR)
            note = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.font_missing", L"An unavailable font uses a fallback. The theme retains its name.");
        else if(!editable)
            note = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.font_edit_variant", L"Select an editable light or dark variant to change fonts.");
        m_note.SetWindowText(note);
    }

    ComplexThemes::Fonts Read() const
    {
        ComplexThemes::Fonts fonts;
        fonts.bodyFamily = ReadFamily(BodyFamily);
        fonts.xmlFamily = ReadFamily(XmlFamily);
        const int bodyRow = m_sizes[BodyFamily].GetCurSel();
        const int xmlRow = m_sizes[XmlFamily].GetCurSel();
        if(bodyRow > 0) fonts.bodySize = bodyRow + 5;
        if(xmlRow > 0) fonts.xmlSize = xmlRow + 5;
        return fonts;
    }
};

class CPaletteManagerDialog : public CDialogImpl<CPaletteManagerDialog>
{
    CSettingsGeneralPage& m_page;
    CSettingsTooltips m_tooltips;
    HWND m_preview = NULL;
    CSourcePreviewHost m_xmlSample;
    HWND m_previewTip = NULL;
    CString m_previewTipText;
    HWND m_hex = NULL;
    HWND m_colorInfo = NULL;
    HWND m_variantColors = NULL;
    HWND m_previewMode = NULL;
    HWND m_descriptionLayoutLabel = NULL;
    CComboBox m_descriptionLayoutChoice;
    HWND m_previewTabs = NULL;
    HWND m_inspectorTabs = NULL;
    CDesignerFontPanel m_fontPanel;
    ThemeDesignerCode::Panel m_codePanel;
    HWND m_themeList = NULL;
    HWND m_complexVariant = NULL;
    HWND m_variantActions = NULL;
    int m_complexIndex = -1;
    int m_themePaletteRows = -1;
    std::vector<ComplexThemes::Theme> m_startComplex;
    ComplexThemes::Appearance m_complexAppearance = ComplexThemes::Appearance::System;
    HWND m_themeTree = NULL;
    HWND m_themePath = NULL;
    std::vector<HTREEITEM> m_themeItems;
    bool m_syncingThemes = false;
    int m_detailsRow = -1;
    std::wstring m_detailsId;
    HWND m_newTheme = NULL;
    HWND m_themeFolder = NULL;
    HWND m_paneDividers[2] = {};
    int m_panePreference[2] = {};
    int m_paneWidth[2] = {};
    int m_paneMinimum[2] = {};
    int m_paneMaximum[2] = {};
    int m_dragStartX = 0;
    int m_dragStartWidth = 0;
    HWND m_recent = NULL;
    HWND m_recentLabel = NULL;
    HWND m_roleTree = NULL;
    HWND m_roleFilter = NULL;
    HWND m_changedRoles = NULL;
    bool m_rolesBesidePreview = false;
    bool m_rebuildingRoles = false;
    bool m_roleTreeDirty = false;
    bool m_roleTreeFiltered = false;
    CImageList m_roleImages;
    static constexpr int kFirstXmlRole = ThemeDesignerBodySample::RoleEnd;
    static constexpr SourceEditorColorRole kXmlTokens[] = {
        SourceEditorColorXmlText, SourceEditorColorXmlTagName, SourceEditorColorXmlAttributeName,
        SourceEditorColorXmlAttributeValue, SourceEditorColorXmlComment, SourceEditorColorEditorBackground,
        SourceEditorColorEditorForeground, SourceEditorColorSelectionBackground, SourceEditorColorSelectionForeground,
        SourceEditorColorCurrentLineBackground, SourceEditorColorCaret, SourceEditorColorLineNumber,
        SourceEditorColorMatchingTagBackground, SourceEditorColorMatchingTagBorder, SourceEditorColorXmlTagDelimiter,
        SourceEditorColorXmlEntity, SourceEditorColorXmlCdata,
        SourceEditorColorXmlProcessingInstruction, SourceEditorColorXmlDoctype, SourceEditorColorXmlError, SourceEditorColorXmlWarning
    };
    static_assert(_countof(kXmlTokens) == SourceEditorColorCount - 2, "Active line numbers and XML namespaces have no dedicated style");
    static constexpr int kFirstDetailedXmlRole = kFirstXmlRole + XML_SRC_COLOR_GROUP_COUNT;
    static constexpr int kDesignerRoleCount = kFirstXmlRole + _countof(kXmlTokens);
    CString m_detailedXmlLabels[kDesignerRoleCount - kFirstDetailedXmlRole];
    HTREEITEM m_roleItems[kDesignerRoleCount] = {};
    enum RoleGroup { Basics, Interface, Menus, Trees, Controls, Interaction, Messages, BookBody, XmlSource,
        BookDescription, FindReplace, RoleGroupCount };
    HTREEITEM m_contextRoleItems[2][THEME_COLOR_COUNT] = {};
    RoleGroup m_selectedRoleGroup = RoleGroupCount;
    HTREEITEM m_roleGroups[RoleGroupCount] = {};
    bool m_roleGroupCollapsed[RoleGroupCount] = {};
    COLORREF m_roleColors[kDesignerRoleCount] = {}, m_roleBaseColors[kDesignerRoleCount] = {};
    CSettingsSourcePage::ColorOverrides m_xmlStart = {}, m_xmlDraft = {};
    SourceEditorConfig m_xmlConfig, m_xmlBase;
    HWND m_hoverWindow = nullptr;
    int m_hoverSourceColor = -1;
    EditorBackgroundColors m_bodyStart = {}, m_bodyDraft = {};
    std::vector<PalettePreviewClip::Part> m_bodyParts;
    HWND m_roleDescription = NULL;
    HWND m_resetChanges = NULL;
    HWND m_copy = NULL;
    HWND m_builtinNote = NULL;
    HWND m_helpButton = NULL;
    HWND m_helpText = NULL;
    CImageList m_previewIcons;
    std::vector<HICON> m_previewScriptIcons;
    std::vector<CString> m_previewScriptNames;
    HFONT m_scaledFont = NULL;
    std::vector<COLORREF> m_recentColors;
    std::vector<ThemeManager::CustomPalette> m_startCustom, m_startPending;
    std::vector<std::wstring> m_startNew, m_startDeleted;
    std::vector<CString> m_startLabels;
    int m_startAccepted = 0;
    bool m_startChanged = false;
    bool m_updatingHex = false;
    COLORREF m_currentColor = 0, m_baseColor = 0;
    CString m_baseDescription;
    int m_hoverPart = -1;
    ULONGLONG m_previewHoverStarted = 0;
    int m_selectedPart = -1;
    bool m_layoutActive = false;
    SIZE m_minTrack = {};
    UINT m_testLayoutDpi = 0;
    RECT m_testWorkArea = {0, 0, 1366, 728};
    static constexpr UINT kPreviewSelect = WM_APP + 0x351;
    static constexpr UINT_PTR kPreviewHoverTimer = 1;
    static constexpr UINT kPreviewHoverDelay = 450;
    static constexpr int kPreviewId = 0x7e41;
    static constexpr int kHexId = 0x7e42;
    static constexpr int kPreviewModeId = 0x7e43;
    static constexpr int kRecentId = 0x7e44;
    static constexpr int kRoleTreeId = 0x7e45;
    static constexpr int kResetChangesId = 0x7e46;
    static constexpr int kHelpButtonId = 0x7e47;
    static constexpr int kThemeListId = 0x7e48;
    static constexpr int kNewThemeId = 0x7e49;
    static constexpr int kThemeFolderId = 0x7e4a;
    static constexpr int kRoleFilterId = 0x7e4b;
    static constexpr int kChangedRolesId = 0x7e4c;
    static constexpr int kFirstDividerId = 0x7e4d;
    static constexpr int kThemeTreeId = 0x7e4f;
    static constexpr int kThemePathId = 0x7e50;
    static constexpr int kPreviewTabsId = 0x7e51;
    static constexpr int kComplexVariantId = 0x7e52;
    static constexpr int kVariantActionsId = 0x7e53;
    static constexpr int kInspectorTabsId = 0x7e54;
    static constexpr int kDescriptionLayoutChoiceId = 0x7e5d;
    enum InspectorTab { ColoursTab, FontsTab, CodeTab };
    enum PreviewView { MainWindow, ControlStates, StatusMessages, AllColours, BasicColours, Dialogs, Description, Search, Body, Xml, PreviewViewCount };
    static constexpr int kRoleRowHeight = 22;
    static constexpr int kWidePreviewWidth = 410;
    using PreviewPart = PalettePreviewClip::Part;

    static COLORREF ReadableInk(COLORREF background)
    {
        return PalettePreviewContrast::ReadableInk(background);
    }

#include "ThemeDesignerPreview.inl"

    bool CurrentComplexVariantIsDark() const
    {
        const auto* theme = CurrentComplexTheme();
        return theme && theme->dark && CurrentComplexVariant() == &*theme->dark;
    }

    unsigned AvailableComplexComponents() const
    {
        using Components = CComplexThemeComponentsDialog;
        const auto* variant = CurrentComplexVariant();
        if(!variant) return 0;
        auto* editor = m_page.m_editorPage;
        auto* source = m_page.m_sourcePage;
        unsigned available = 0;
        if(variant->interfaceColors && (m_page.m_darkThemeSupported || !CurrentComplexVariantIsDark()))
            available |= Components::Interface;
        if(variant->body && editor) available |= Components::Body;
        if(variant->descriptionLayout) available |= Components::Description;
        if(variant->xml && source) available |= Components::Xml;
        if(variant->fonts && ((editor && (variant->fonts->bodyFamily || variant->fonts->bodySize)) ||
            (source && (variant->fonts->xmlFamily || variant->fonts->xmlSize)))) available |= Components::Fonts;
        return available;
    }

    const ThemeManager::CustomPalette* CurrentCustomPalette() const
    {
        const int index = m_page.m_acceptedPaletteIndex - INTERFACE_PALETTE_COUNT;
        if(index < 0 || index >= static_cast<int>(m_page.m_customPalettes.size())) return NULL;
        return &m_page.m_customPalettes[index];
    }

    static bool IsBodyRole(int role) { return role == ThemeDesignerBodySample::Background || role == ThemeDesignerBodySample::Text; }

    static bool IsXmlRole(int role) { return role >= kFirstXmlRole && role < kDesignerRoleCount; }

    static SourceEditorColorRole XmlRepresentative(int role) { return kXmlTokens[role - kFirstXmlRole]; }

    static int XmlInspectorRole(SourceEditorColorRole color)
    {
        const auto token = std::find(std::begin(kXmlTokens), std::end(kXmlTokens), color);
        return token == std::end(kXmlTokens) ? -1 : kFirstXmlRole + static_cast<int>(token - std::begin(kXmlTokens));
    }

    void RefreshXmlRoleList()
    {
        CComboBox roles(GetDlgItem(IDC_PALETTE_ROLE));
        const int expected = CurrentComplexTheme() ? kDesignerRoleCount : kFirstDetailedXmlRole;
        const int count = roles.GetCount();
        if(count < expected) {
            for(int role = count; role < expected; ++role) roles.AddString(RoleLabel(role));
        } else if(count > expected) {
            if(roles.GetCurSel() >= expected) roles.SetCurSel(THEME_COLOR_WINDOW);
            for(int role = count - 1; role >= expected; --role) roles.DeleteString(role);
        }
    }

    static COLORREF XmlRoleColor(const SourceEditorConfig& config, int role)
    {
        const auto color = XmlRepresentative(role);
        if(ThemeManager::IsHighContrast()) {
            switch(color) {
            case SourceEditorColorEditorBackground:
            case SourceEditorColorCurrentLineBackground: return ::GetSysColor(COLOR_WINDOW);
            case SourceEditorColorSelectionBackground:
            case SourceEditorColorMatchingTagBackground: return ::GetSysColor(COLOR_HIGHLIGHT);
            case SourceEditorColorSelectionForeground:
            case SourceEditorColorMatchingTagBorder: return ::GetSysColor(COLOR_HIGHLIGHTTEXT);
            case SourceEditorColorXmlError:
            case SourceEditorColorXmlWarning: return ::GetSysColor(COLOR_HOTLIGHT);
            default: return ::GetSysColor(COLOR_WINDOWTEXT);
            }
        }
        return config.colors[color];
    }

    CString RoleLabel(int role) const
    {
        if(role >= kFirstDetailedXmlRole) return m_detailedXmlLabels[role - kFirstDetailedXmlRole];
        if(IsXmlRole(role)) {
            constexpr LPCWSTR keys[] = {L"fbe.dialog.idd_setting_next.source_color_text", L"fbe.dialog.idd_setting_next.source_color_tag",
                L"fbe.dialog.idd_setting_next.source_color_attribute", L"fbe.dialog.idd_setting_next.source_color_string",
                L"fbe.settings.source.comment", L"fbe.dialog.idd_setting_next.source_color_background"};
            constexpr LPCWSTR labels[] = {L"Plain text", L"Tags", L"Attribute names", L"Attribute values", L"Comments", L"Background"};
            const int index = role - kFirstXmlRole;
            CString label = FbeLoadRuntimeStringByKey(keys[index], labels[index]);
            label.TrimRight(L" :");
            return label;
        }
        if(role == ThemeDesignerBodySample::Background)
            return FbeLoadRuntimeStringByKey(L"fbe.settings.palette.body_background", L"Book background");
        if(role == ThemeDesignerBodySample::Text)
            return FbeLoadRuntimeStringByKey(L"fbe.settings.palette.body_text", L"Book text");
        CString label;
        m_page.m_paletteRole.GetLBText(role, label);
        return label;
    }

    LPCWSTR RoleId(int role) const
    {
        if(IsXmlRole(role)) {
            if(CurrentComplexTheme())
                return XmlSourceThemes::StyleTokenId(static_cast<XmlSrcStyleToken>(XmlRepresentative(role)));
            constexpr LPCWSTR ids[] = {L"xml.text", L"xml.tags", L"xml.attribute", L"xml.value", L"xml.comment", L"xml.background"};
            return ids[role - kFirstXmlRole];
        }
        if(IsBodyRole(role)) return role == ThemeDesignerBodySample::Text ? L"body.text" : L"body.background";
        return ThemeManager::CustomPaletteRoleId(static_cast<ThemeColorRole>(role));
    }

    std::optional<COLORREF> InterfaceOverride(int role) const
    {
        if(role < 0 || role >= THEME_COLOR_COUNT) return std::nullopt;
        if(const auto* variant = CurrentComplexVariant())
            return variant->interfaceColors ? (*variant->interfaceColors)[role] : std::nullopt;
        const auto* palette = CurrentCustomPalette();
        if(!palette) return std::nullopt;
        const ThemeManager::CustomPaletteColors& values =
            ThemeManager::UsesSystemDarkVariant(*palette) ? *palette->systemDarkColors : *palette;
        return values.present[role] ? std::optional<COLORREF>(values.colors[role]) : std::nullopt;
    }

    CString RoleOrigin(int role) const
    {
        if(IsXmlRole(role)) {
            if(ThemeManager::IsHighContrast()) return FbeLoadRuntimeStringByKey(L"fbe.settings.palette.system_value", L"(system)");
            const auto* variant = CurrentComplexVariant();
            const bool manual = CurrentComplexTheme() ?
                variant && variant->xml && variant->xml->colors[XmlRepresentative(role)].has_value() :
                role < kFirstDetailedXmlRole && m_xmlDraft[role - kFirstXmlRole] != CLR_DEFAULT;
            return !manual ?
                FbeLoadRuntimeStringByKey(L"fbe.settings.palette.inherited", L"(inherited)") :
                FbeLoadRuntimeStringByKey(L"fbe.settings.palette.manual_value", L"(manual)");
        }
        if(IsBodyRole(role)) {
            if(ThemeManager::IsHighContrast())
                return FbeLoadRuntimeStringByKey(L"fbe.settings.palette.system_value", L"(system)");
            if(BodyRoleColor(BodyPreviewOverrides(), role) == CLR_DEFAULT)
                return FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_setting_next.color_automatic", L"Automatic");
            return FbeLoadRuntimeStringByKey(L"fbe.settings.palette.manual_value", L"(manual)");
        }
        if(CurrentComplexTheme() || CurrentCustomPalette()) {
            const auto color = InterfaceOverride(role);
            if(color == ThemeManager::AutomaticPaletteColor)
                return FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_setting_next.color_automatic", L"Automatic");
            return color ? FbeLoadRuntimeStringByKey(L"fbe.settings.palette.manual_value", L"(manual)") :
                FbeLoadRuntimeStringByKey(L"fbe.settings.palette.inherited", L"(inherited)");
        }
        if(m_page.m_acceptedPaletteIndex == CSettingsGeneralPage::RowForPalette(INTERFACE_PALETTE_CLASSIC) &&
            m_page.m_acceptedThemeIndex == INTERFACE_THEME_AUTOMATIC)
            return FbeLoadRuntimeStringByKey(L"fbe.settings.palette.system_value", L"(system)");
        return FbeLoadRuntimeStringByKey(L"fbe.settings.palette.preview_builtin_value", L"(built-in)");
    }

    CString RoleDescription(int role) const
    {
        if(IsXmlRole(role)) {
            if(role >= kFirstDetailedXmlRole || (CurrentComplexTheme() && XmlRepresentative(role) == SourceEditorColorXmlTagName)) {
                CString usage = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.xml_role_usage", L"XML editor: %s");
                usage.Replace(L"%s", RoleLabel(role));
                return usage;
            }
            constexpr LPCWSTR keys[] = {L"fbe.theme.tooltip.text", L"fbe.theme.tooltip.tag", L"fbe.theme.tooltip.attribute",
                L"fbe.theme.tooltip.value", L"fbe.settings.source.comment", L"fbe.theme.tooltip.background"};
            constexpr LPCWSTR captions[] = {L"XML plain text color.", L"XML tag names and delimiters color.", L"XML attribute names color.",
                L"XML attribute values color.", L"XML comment color.", L"Source editor and preview background color."};
            const int index = role - kFirstXmlRole;
            return FbeLoadRuntimeStringByKey(keys[index], captions[index]);
        }
        if(IsBodyRole(role)) return role == ThemeDesignerBodySample::Text ?
            FbeLoadRuntimeStringByKey(L"fbe.settings.tooltip.editor.foreground", L"Text color in the visual editor.") :
            FbeLoadRuntimeStringByKey(L"fbe.settings.tooltip.editor.background", L"Background color in the visual editor.");
        const int descriptionIndex[] = {0, 1, 2, 3, 3, 2, 2, 4, 4, 5, 5, 5, 6, 7, 7, 7};
        CString descriptions = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.role_descriptions", L"Window backgrounds|Control backgrounds|Text and labels|Borders and separators|Selected items|Control states|Interface accents|Status messages");
        int offset = 0;
        CString description;
        for(int i = 0; i <= descriptionIndex[role]; ++i) description = descriptions.Tokenize(L"|", offset);
        return description;
    }

    bool UsesClassicDescription() const
    {
        if(const auto* variant = CurrentComplexVariant(); variant && variant->descriptionLayout)
            return *variant->descriptionLayout == ComplexThemes::DescriptionLayout::Classic;
        return m_page.m_descriptionLayout.GetCurSel() == 1;
    }

    bool DescriptionChoiceVisible() const { return CurrentComplexTheme() && PreviewMode() == Description; }

    void RefreshDescriptionChoice()
    {
        if(!m_descriptionLayoutChoice) return;
        const auto* variant = CurrentComplexVariant();
        int row = 0;
        if(variant && variant->descriptionLayout) row = UsesClassicDescription() ? 2 : 1;
        m_descriptionLayoutChoice.SetCurSel(row);
        m_descriptionLayoutChoice.EnableWindow(EditableComplexVariant() != nullptr);
    }

    int PreviewMode() const
    {
        const int mode = static_cast<int>(::SendMessageW(m_previewMode, CB_GETCURSEL, 0, 0));
        return mode == AllColours && m_rolesBesidePreview ? MainWindow : mode;
    }

    bool PreviewInterfaceVariant(COLORREF* colors, const ComplexThemes::Variant* variant, bool dark, bool baseOnly = false) const
    {
        if(variant && variant->interfaceColors) {
            ThemeManager::CustomPalette palette;
            palette.base = dark ? ThemeManager::CustomPaletteBase::Dark : ThemeManager::CustomPaletteBase::Light;
            if(!baseOnly) ComplexThemes::CopyInterfaceColors(*variant->interfaceColors, palette);
            return ThemeManager::PreviewColors(dark ? INTERFACE_THEME_DARK : INTERFACE_THEME_LIGHT,
                INTERFACE_PALETTE_CLASSIC, &palette, colors);
        }
        const int index = m_page.m_acceptedPaletteIndex;
        const auto* custom = CurrentCustomPalette();
        return ThemeManager::PreviewColors(static_cast<InterfaceTheme>(m_page.m_acceptedThemeIndex),
            custom ? INTERFACE_PALETTE_CLASSIC : CSettingsGeneralPage::PaletteForRow(index), custom, colors);
    }

    bool PreviewColors(COLORREF* colors, bool complexBase = false) const
    {
        return PreviewInterfaceVariant(colors, CurrentComplexVariant(), CurrentComplexVariantIsDark(), complexBase);
    }

    std::vector<PreviewPart> CurrentPreviewParts() const
    {
        if(PreviewMode() == Body) return m_bodyParts;
        RECT client = {};
        ::GetClientRect(m_preview, &client);
        return PreviewParts(client.right, client.bottom, PreviewMode());
    }

    static int PreviewHitTest(POINT point, const std::vector<PreviewPart>& parts)
    {
        for(int index = static_cast<int>(parts.size()) - 1; index >= 0; --index)
            if(::PtInRect(&parts[index].rect, point))
                return parts[index].surface == PalettePreviewClip::Surface::Palette ? index : -1;
        return -1;
    }

    int PreviewHitTest(POINT point) const { return PreviewHitTest(point, CurrentPreviewParts()); }

    static std::vector<SourceEditorColorRole> XmlIndicatorColors(const SourceEditorControl& editor, sptr_t position)
    {
        if(position < 0 || position >= editor.Send(SCI_GETLENGTH)) return {};
        const auto indicators = static_cast<unsigned int>(editor.Send(SCI_INDICATORALLONFOR, position));
        std::vector<SourceEditorColorRole> colors;
        const auto has = [&](EditorIndicator indicator) { return (indicators & (1u << indicator)) != 0; };
        if(has(EDITOR_INDICATOR_XML_TAG_INVALID) || has(EDITOR_INDICATOR_XML_TAG_MISMATCHED))
            colors.push_back(SourceEditorColorXmlError);
        if(has(EDITOR_INDICATOR_XML_TAG_MISSING_OPENING) || has(EDITOR_INDICATOR_XML_TAG_MISSING_CLOSING))
            colors.push_back(SourceEditorColorXmlWarning);
        if(has(EDITOR_INDICATOR_TAG_MATCH) || has(EDITOR_INDICATOR_TAG_ATTRIBUTE))
            colors.push_back(SourceEditorColorMatchingTagBorder);
        if(has(EDITOR_INDICATOR_TAG_MATCH_BACKGROUND)) colors.push_back(SourceEditorColorMatchingTagBackground);
        return colors;
    }

    std::vector<PreviewPart> DetailedXmlParts(POINT point, const RECT& bounds, int gutter) const
    {
        const auto& editor = m_xmlSample.Editor();
        const auto part = [&](SourceEditorColorRole color, SourceEditorColorRole background) {
            return std::vector<PreviewPart>{{bounds, XmlInspectorRole(color), L"", XmlInspectorRole(background)}};
        };
        if(point.x < gutter) {
            const auto lastLine = editor.Send(SCI_GETLINECOUNT) - 1;
            const auto lastStart = editor.Send(SCI_POSITIONFROMLINE, lastLine);
            const auto lastBottom = editor.Send(SCI_POINTYFROMPOSITION, 0, lastStart) + editor.Send(SCI_TEXTHEIGHT, lastLine);
            return part(point.y < lastBottom ? SourceEditorColorLineNumber : SourceEditorColorEditorBackground,
                SourceEditorColorEditorBackground);
        }
        const auto caret = editor.Send(SCI_GETCURRENTPOS);
        const auto caretTop = editor.Send(SCI_POINTYFROMPOSITION, 0, caret);
        const auto height = editor.Send(SCI_TEXTHEIGHT, editor.Send(SCI_LINEFROMPOSITION, caret));
        const bool currentLine = point.y >= caretTop && point.y < caretTop + height;
        const auto background = currentLine && editor.Send(SCI_GETCARETLINEVISIBLE) ?
            SourceEditorColorCurrentLineBackground : SourceEditorColorEditorBackground;
        const auto position = editor.Send(SCI_CHARPOSITIONFROMPOINTCLOSE, point.x, point.y);
        if(position >= editor.Send(SCI_GETSELECTIONSTART) && position < editor.Send(SCI_GETSELECTIONEND))
            return part(SourceEditorColorSelectionForeground, SourceEditorColorSelectionBackground);
        const auto caretX = editor.Send(SCI_POINTXFROMPOSITION, 0, caret);
        if(currentLine && ::GetFocus() == editor.Handle() && point.x >= caretX && point.x < caretX + editor.Send(SCI_GETCARETWIDTH))
            return part(SourceEditorColorCaret, background);
        if(position < 0 || position >= editor.Send(SCI_GETLENGTH)) return part(background, background);
        const auto colors = XmlIndicatorColors(editor, position);
        const auto characterTop = editor.Send(SCI_POINTYFROMPOSITION, 0, position);
        if(!colors.empty() && point.y >= characterTop + 3 * height / 4 &&
            (colors.front() == SourceEditorColorXmlError || colors.front() == SourceEditorColorXmlWarning))
            return part(colors.front(), background);
        const auto lexical = SourceEditorControl::LexicalColorRole(static_cast<int>(editor.Send(SCI_GETSTYLEAT, position)));
        const auto surface = std::find(colors.begin(), colors.end(), SourceEditorColorMatchingTagBackground) != colors.end() ?
            SourceEditorColorMatchingTagBackground : background;
        return part(lexical == SourceEditorColorCount ? SourceEditorColorEditorForeground : lexical, surface);
    }

    std::vector<PreviewPart> PartsAtPoint(HWND window, POINT point) const
    {
        if(window == m_preview) return CurrentPreviewParts();
        const auto& editor = m_xmlSample.Editor();
        RECT bounds = {};
        ::GetClientRect(window, &bounds);
        if(!::PtInRect(&bounds, point)) return {};
        constexpr int background = kFirstXmlRole + XML_SRC_COLOR_BACKGROUND;
        int gutter = 0;
        for(int margin = 0, count = static_cast<int>(editor.Send(SCI_GETMARGINS)); margin < count; ++margin)
            gutter += static_cast<int>(editor.Send(SCI_GETMARGINWIDTHN, margin));
        if(ThemeManager::IsHighContrast()) return {{bounds, background, L"", background}};
        if(CurrentComplexTheme()) return DetailedXmlParts(point, bounds, gutter);
        if(point.x < gutter) return {{bounds, background, L"", background}};
        const auto position = editor.Send(SCI_CHARPOSITIONFROMPOINTCLOSE, point.x, point.y);
        const auto selectionStart = editor.Send(SCI_GETSELECTIONSTART);
        const auto selectionEnd = editor.Send(SCI_GETSELECTIONEND);
        if(position >= selectionStart && position < selectionEnd) return {};
        const auto caret = editor.Send(SCI_GETCURRENTPOS);
        const auto caretY = editor.Send(SCI_POINTYFROMPOSITION, 0, caret);
        const auto caretLine = editor.Send(SCI_LINEFROMPOSITION, caret);
        const bool currentLine = editor.Send(SCI_GETCARETLINEVISIBLE) && point.y >= caretY &&
            point.y < caretY + editor.Send(SCI_TEXTHEIGHT, caretLine);
        if(position < 0 || position >= editor.Send(SCI_GETLENGTH))
            return currentLine ? std::vector<PreviewPart>() : std::vector<PreviewPart>{{bounds, background, L"", background}};
        const auto color = SourceEditorControl::LexicalColorRole(static_cast<int>(editor.Send(SCI_GETSTYLEAT, position)));
        const auto group = CSettings::GetXmlSrcColorGroup(static_cast<XmlSrcStyleToken>(color));
        if(group == XML_SRC_COLOR_GROUP_COUNT)
            return currentLine ? std::vector<PreviewPart>() : std::vector<PreviewPart>{{bounds, background, L"", background}};
        const int role = kFirstXmlRole + group;
        return {{bounds, role, L"", currentLine ? role : background, nullptr, PalettePreviewClip::Surface::Palette, color}};
    }

    COLORREF PreviewRoleColor(int role, const COLORREF* palette, int sourceColor = -1) const
    {
        if(IsXmlRole(role)) return sourceColor >= 0 ? m_xmlConfig.colors[sourceColor] : XmlRoleColor(m_xmlConfig, role);
        if(IsBodyRole(role)) return BodyRoleColor(BodySampleColors(), role);
        return palette[role];
    }

#include "ThemeDesignerInteraction.inl"

    static COLORREF BodyRoleColor(EditorBackgroundColors colors, int role)
    {
        return role == ThemeDesignerBodySample::Text ? colors.foreground : colors.background;
    }

    EditorBackgroundColors ResolveBodyDraft(EditorBackgroundColors colors) const
    {
        if(m_page.m_editorPage) return m_page.m_editorPage->ResolvePreviewColors(colors);
        return EditorBackgrounds::ResolveBodyColors(colors.foreground, colors.background,
            _Settings.GetEditorBackgroundKind(), _Settings.GetEditorBackgroundId(), ThemeManager::IsHighContrast());
    }

    EditorBackgroundColors BodyVariantOverrides(const ComplexThemes::Variant* variant) const
    {
        auto colors = m_bodyDraft;
        if(variant && variant->body) {
            colors.foreground = variant->body->text.value_or(colors.foreground);
            colors.background = variant->body->background.value_or(colors.background);
        }
        return colors;
    }

    EditorBackgroundColors BodyPreviewOverrides() const { return BodyVariantOverrides(CurrentComplexVariant()); }
    EditorBackgroundColors BodySampleColors() const { return ResolveBodyDraft(BodyPreviewOverrides()); }

    void SetBodyColor(int role, COLORREF color)
    {
        if(role == ThemeDesignerBodySample::Text) m_bodyDraft.foreground = color;
        else m_bodyDraft.background = color;
    }

    COLORREF AutomaticBodyRoleColor(int role) const
    {
        auto base = BodyPreviewOverrides();
        if(role == ThemeDesignerBodySample::Text) base.foreground = CLR_DEFAULT;
        else base.background = CLR_DEFAULT;
        return BodyRoleColor(ResolveBodyDraft(base), role);
    }

    void ResizePane(int pane, int width)
    {
        const int effective = max(m_paneMinimum[pane], min(width, m_paneMaximum[pane]));
        if(effective == m_paneWidth[pane]) return;
        const UINT dpi = UiMetrics::DpiForWindow(m_hWnd);
        m_panePreference[pane] = ::MulDiv(effective, 96, dpi);
        ClearPreviewHover();
        FitLocalizedLayout(false);
    }

    static LRESULT CALLBACK PaneDividerProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR pane, DWORD_PTR data)
    {
        auto* self = reinterpret_cast<CPaletteManagerDialog*>(data);
        switch(message) {
        case WM_GETDLGCODE:
            return DLGC_WANTARROWS;
        case WM_SETCURSOR:
            ::SetCursor(::LoadCursorW(NULL, IDC_SIZEWE));
            return TRUE;
        case WM_LBUTTONDOWN:
            {
                ::SetFocus(window);
                const POINT point = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                POINT screen = point;
                ::ClientToScreen(window, &screen);
                self->m_dragStartX = screen.x;
                self->m_dragStartWidth = self->m_paneWidth[pane];
                ::SetCapture(window);
                return 0;
            }
        case WM_MOUSEMOVE:
            if(::GetCapture() == window) {
                POINT point = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                ::ClientToScreen(window, &point);
                self->ResizePane(static_cast<int>(pane), self->m_dragStartWidth + point.x - self->m_dragStartX);
                return 0;
            }
            break;
        case WM_CANCELMODE:
        case WM_LBUTTONUP:
            if(::GetCapture() == window) ::ReleaseCapture();
            return 0;
        case WM_KEYDOWN:
            if(wParam == VK_LEFT || wParam == VK_RIGHT) {
                const int step = UiMetrics::ScaleForDpi(12, UiMetrics::DpiForWindow(window));
                self->ResizePane(static_cast<int>(pane), self->m_paneWidth[pane] + (wParam == VK_LEFT ? -step : step));
                return 0;
            }
            break;
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
            ::InvalidateRect(window, NULL, FALSE);
            break;
        case WM_PAINT:
        case WM_PRINTCLIENT:
            {
                PAINTSTRUCT paint = {};
                HDC dc = message == WM_PAINT ? ::BeginPaint(window, &paint) : reinterpret_cast<HDC>(wParam);
                RECT area = {};
                ::GetClientRect(window, &area);
                ::FillRect(dc, &area, ThemeManager::Brush(THEME_COLOR_WINDOW));
                const int center = area.right / 2;
                const RECT line = {center, area.top, center + 1, area.bottom};
                const bool focused = ::GetFocus() == window;
                ::FillRect(dc, &line, ThemeManager::Brush(focused ? THEME_COLOR_FOCUS : THEME_COLOR_SEPARATOR));
                if(focused) ::DrawFocusRect(dc, &area);
                if(message == WM_PAINT) ::EndPaint(window, &paint);
                return 0;
            }
        case WM_ERASEBKGND:
            return 1;
        case WM_NCDESTROY:
            ::RemoveWindowSubclass(window, PaneDividerProc, pane);
            break;
        }
        return ::DefSubclassProc(window, message, wParam, lParam);
    }

    static LRESULT CALLBACK ColorInfoProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR data)
    {
        auto* self = reinterpret_cast<CPaletteManagerDialog*>(data);
        if(message == WM_PAINT) {
            PAINTSTRUCT paint = {}; HDC dc = ::BeginPaint(window, &paint);
            RECT bounds = {}; ::GetClientRect(window, &bounds);
            ::FillRect(dc, &bounds, ThemeManager::WindowBrush());
            const int line = max(1, static_cast<int>(bounds.bottom) / 2);
            const int square = max(4, min(line - 4, UiMetrics::ScaleForDpi(20, UiMetrics::DpiForWindow(window))));
            HFONT font = reinterpret_cast<HFONT>(::SendMessageW(window, WM_GETFONT, 0, 0));
            HGDIOBJ oldFont = font ? ::SelectObject(dc, font) : NULL;
            ::SetBkMode(dc, TRANSPARENT); ::SetTextColor(dc, ThemeManager::TextColor());
            for(int row = 0; row < 2; ++row) {
                RECT swatch = { 2, row * line + 2, 2 + square, row * line + 2 + square };
                HBRUSH brush = ::CreateSolidBrush(row == 0 ? self->m_currentColor : self->m_baseColor);
                if(brush) { ::FillRect(dc, &swatch, brush); ::DeleteObject(brush); }
                ::FrameRect(dc, &swatch, reinterpret_cast<HBRUSH>(::GetStockObject(BLACK_BRUSH)));
                RECT text = { square + 8, row * line, bounds.right, (row + 1) * line };
                CString caption;
                if(row == 0) caption = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.current_color", L"Current");
                else caption = self->m_baseDescription;
                ::DrawTextW(dc, caption, -1, &text, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
            }
            if(oldFont) ::SelectObject(dc, oldFont);
            ::EndPaint(window, &paint); return 0;
        }
        if(message == WM_NCDESTROY) ::RemoveWindowSubclass(window, ColorInfoProc, 1);
        return ::DefSubclassProc(window, message, wParam, lParam);
    }
    static LRESULT CALLBACK ContrastWarningProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR)
    {
        if(message == WM_PAINT && ThemeManager::UsesPaletteSurface()) {
            PAINTSTRUCT paint = {}; HDC dc = ::BeginPaint(window, &paint);
            RECT bounds = {}; ::GetClientRect(window, &bounds);
            ::FillRect(dc, &bounds, ThemeManager::WindowBrush());
            const COLORREF background = ThemeManager::WindowColor();
            auto linear = [](BYTE value) { const double v = value / 255.0; return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
            const double luminance = 0.2126 * linear(GetRValue(background)) + 0.7152 * linear(GetGValue(background)) + 0.0722 * linear(GetBValue(background));
            ::SetTextColor(dc, luminance > 0.179 ? RGB(0,0,0) : RGB(255,255,255)); ::SetBkMode(dc, TRANSPARENT);
            HFONT font = reinterpret_cast<HFONT>(::SendMessageW(window, WM_GETFONT, 0, 0));
            HGDIOBJ oldFont = font ? ::SelectObject(dc, font) : NULL;
            const int length = ::GetWindowTextLengthW(window); CString text;
            if(length > 0) { ::GetWindowTextW(window, text.GetBuffer(length + 1), length + 1); text.ReleaseBuffer(); }
            ::DrawTextW(dc, text, text.GetLength(), &bounds, DT_WORDBREAK | DT_NOPREFIX);
            if(oldFont) ::SelectObject(dc, oldFont);
            ::EndPaint(window, &paint); return 0;
        }
        if(message == WM_NCDESTROY) ::RemoveWindowSubclass(window, ContrastWarningProc, 1);
        return ::DefSubclassProc(window, message, wParam, lParam);
    }
public:
    explicit CPaletteManagerDialog(CSettingsGeneralPage& page) : m_page(page) {}
    ~CPaletteManagerDialog()
    {
        m_roleImages.Destroy();
        m_previewIcons.Destroy();
        for(HICON icon : m_previewScriptIcons) ::DestroyIcon(icon);
        if(m_scaledFont) ::DeleteObject(m_scaledFont);
    }
    enum { IDD = IDD_SETTINGS_PALETTE_MANAGER };
    BEGIN_MSG_MAP(CPaletteManagerDialog)
        MESSAGE_HANDLER(WM_INITDIALOG, OnInitDialog)
        MESSAGE_HANDLER(WM_CLOSE, OnClose)
        MESSAGE_HANDLER(WM_TIMER, OnTimer)
        MESSAGE_HANDLER(WM_SIZE, OnSize)
        MESSAGE_HANDLER(WM_ACTIVATE, OnActivate)
        MESSAGE_HANDLER(WM_ENTERSIZEMOVE, OnPreviewDismiss)
        MESSAGE_HANDLER(WM_MOVE, OnPreviewDismiss)
        MESSAGE_HANDLER(WM_CANCELMODE, OnPreviewDismiss)
        MESSAGE_HANDLER(WM_FBE_THEMECHANGED, OnPreviewThemeChanged)
        MESSAGE_HANDLER(WM_MOUSEWHEEL, OnPreviewDismiss)
        MESSAGE_HANDLER(WM_MOUSEHWHEEL, OnPreviewDismiss)
        MESSAGE_HANDLER(WM_GETMINMAXINFO, OnGetMinMaxInfo)
        MESSAGE_HANDLER(WM_DPICHANGED, OnDpiChanged)
        MESSAGE_HANDLER(kPreviewSelect, OnPreviewSelect)
        COMMAND_HANDLER(IDOK, BN_CLICKED, OnOk)
        COMMAND_HANDLER(IDCANCEL, BN_CLICKED, OnCancel)
        COMMAND_HANDLER(IDC_PALETTE_ROLE, CBN_SELCHANGE, OnRoleChanged)
        COMMAND_HANDLER(IDC_PALETTE_IMPORT, BN_CLICKED, OnAction)
        COMMAND_HANDLER(IDC_PALETTE_EXPORT, BN_CLICKED, OnAction)
        COMMAND_HANDLER(IDC_PALETTE_RENAME, BN_CLICKED, OnAction)
        COMMAND_HANDLER(IDC_PALETTE_DELETE, BN_CLICKED, OnAction)
        COMMAND_HANDLER(IDC_INTERFACE_PALETTE_COPY, BN_CLICKED, OnAction)
        COMMAND_HANDLER(IDC_PALETTE_CHOOSE_COLOR, BN_CLICKED, OnAction)
        COMMAND_HANDLER(IDC_PALETTE_RESET_COLOR, BN_CLICKED, OnAction)
        COMMAND_HANDLER(kHexId, EN_CHANGE, OnHexChanged)
        COMMAND_HANDLER(kPreviewModeId, CBN_SELCHANGE, OnPreviewModeChanged)
        COMMAND_HANDLER(kRecentId, CBN_SELCHANGE, OnRecentChanged)
        COMMAND_HANDLER(kDescriptionLayoutChoiceId, CBN_SELCHANGE, OnDescriptionLayoutChoice)
        NOTIFY_HANDLER(kRoleTreeId, TVN_SELCHANGEDW, OnRoleTreeSelection)
        NOTIFY_HANDLER(kPreviewTabsId, TCN_SELCHANGE, OnPreviewTabChanged)
        NOTIFY_HANDLER(kInspectorTabsId, TCN_SELCHANGE, OnInspectorTabChanged)
        COMMAND_HANDLER(CDesignerFontPanel::BodyId, CBN_SELCHANGE, OnFontChoice)
        COMMAND_HANDLER(CDesignerFontPanel::XmlId, CBN_SELCHANGE, OnFontChoice)
        COMMAND_HANDLER(CDesignerFontPanel::SizeId, CBN_SELCHANGE, OnFontChoice)
        COMMAND_HANDLER(CDesignerFontPanel::XmlSizeId, CBN_SELCHANGE, OnFontChoice)
        COMMAND_HANDLER(ThemeDesignerCode::Panel::ReferenceId, CBN_SELCHANGE, OnCodeComparison)
        COMMAND_HANDLER(ThemeDesignerCode::Panel::CopyId, BN_CLICKED, OnCodeCopy)
        COMMAND_HANDLER(ThemeDesignerCode::Panel::PreviousId, BN_CLICKED, OnCodeMove)
        COMMAND_HANDLER(ThemeDesignerCode::Panel::NextId, BN_CLICKED, OnCodeMove)
        COMMAND_HANDLER(kRoleFilterId, EN_CHANGE, OnRoleFilterChanged)
        COMMAND_HANDLER(kChangedRolesId, BN_CLICKED, OnRoleFilterChanged)
        COMMAND_HANDLER(kResetChangesId, BN_CLICKED, OnResetChanges)
        COMMAND_HANDLER(kHelpButtonId, BN_CLICKED, OnHelp)
        COMMAND_HANDLER(kThemeListId, CBN_SELCHANGE, OnThemeSelected)
        COMMAND_HANDLER(kThemeListId, CBN_SELENDOK, OnThemeSelected)
        COMMAND_HANDLER(kComplexVariantId, CBN_SELCHANGE, OnComplexVariantSelected)
        COMMAND_HANDLER(kVariantActionsId, BN_CLICKED, OnVariantActions)
        NOTIFY_HANDLER(kThemeTreeId, TVN_SELCHANGEDW, OnThemeTreeSelection)
        COMMAND_HANDLER(kThemePathId, STN_CLICKED, OnOpenThemeFolder)
        COMMAND_HANDLER(kNewThemeId, BN_CLICKED, OnNewTheme)
        COMMAND_HANDLER(kThemeFolderId, BN_CLICKED, OnOpenThemeFolder)
    END_MSG_MAP()
    LRESULT OnInitDialog(UINT, WPARAM, LPARAM, BOOL&)
    {
        m_page.m_paletteManager = m_hWnd;
        const auto testMode = reinterpret_cast<UINT_PTR>(::GetPropW(m_page.m_hWnd, L"FBE.PaletteManagerTest"));
        LARGE_INTEGER opening[9] = {};
        const auto mark = [&](size_t stage) {
            if(testMode == 23) ::QueryPerformanceCounter(&opening[stage]);
        };
        mark(0);
        m_bodyStart = m_page.m_editorPage ? m_page.m_editorPage->BodyColorSettings() :
            EditorBackgroundColors{_Settings.GetColorFG(), _Settings.GetColorBG()};
        m_bodyDraft = m_bodyStart;
        m_xmlStart.fill(CLR_DEFAULT);
        if(m_page.m_sourcePage) m_xmlStart = m_page.m_sourcePage->SelectedColorOverrides();
        else for(int group = 0; group < XML_SRC_COLOR_GROUP_COUNT; ++group) {
            const auto colorGroup = static_cast<XmlSrcColorGroup>(group);
            if(_Settings.HasXmlSrcCustomColor(colorGroup)) m_xmlStart[group] = _Settings.GetXmlSrcColor(colorGroup);
        }
        m_xmlDraft = m_xmlStart;
        UpdateXmlColors();
        ::SetWindowSubclass(GetDlgItem(IDC_PALETTE_CONTRAST), ContrastWarningProc, 1, 0);
        m_startCustom = m_page.m_customPalettes; m_startPending = m_page.m_pendingPalettes;
        m_startComplex = m_page.m_complexThemes;
        m_startNew = m_page.m_newPaletteIds; m_startDeleted = m_page.m_deletedPaletteIds;
        m_startAccepted = m_page.m_acceptedPaletteIndex; m_startChanged = m_page.m_paletteChanged;
        for(int i = 0; i < m_page.m_interfacePalette.GetCount(); ++i) { CString label; m_page.m_interfacePalette.GetLBText(i, label); m_startLabels.push_back(label); }
        SetWindowText(FbeLoadRuntimeStringByKey(L"fbe.settings.palette.manage", L"Manage colour schemes..."));
        for(const auto& entry : { std::make_pair(IDC_PALETTE_IMPORT, L"fbe.settings.palette.import"),
            std::make_pair(IDC_PALETTE_EXPORT, L"fbe.settings.palette.export"),
            std::make_pair(IDC_PALETTE_RENAME, L"fbe.settings.palette.properties"),
            std::make_pair(IDC_PALETTE_DELETE, L"fbe.settings.palette.delete"),
            std::make_pair(IDC_PALETTE_ROLE_LABEL, L"fbe.settings.palette.role"),
            std::make_pair(IDC_PALETTE_CHOOSE_COLOR, L"fbe.settings.palette.choose_color"),
            std::make_pair(IDC_PALETTE_RESET_COLOR, L"fbe.settings.palette.reset_color") })
            SetDlgItemText(entry.first, FbeLoadRuntimeStringByKey(entry.second));
        SetDlgItemText(IDOK, FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_tools_settings.ok", L"OK"));
        SetDlgItemText(IDCANCEL, FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_tools_settings.cancel", L"Cancel"));
        const auto makeThemeControl = [&](LPCWSTR type, LPCWSTR caption, DWORD style, int id) {
            return ::CreateWindowExW(0, type, caption, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, 0, 0, 1, 1,
                m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), _Module.GetModuleInstance(), NULL);
        };
        m_inspectorTabs = makeThemeControl(WC_TABCONTROLW, L"", TCS_TABS, kInspectorTabsId);
        ::SetPropW(m_inspectorTabs, L"FBE.ThemeDesignerTabs", reinterpret_cast<HANDLE>(1));
        auto addInspectorTab = [&](int index, CString caption) {
            TCITEMW item = {};
            item.mask = TCIF_TEXT;
            item.pszText = const_cast<LPWSTR>(caption.GetString());
            TabCtrl_InsertItem(m_inspectorTabs, index, &item);
        };
        addInspectorTab(ColoursTab, FbeLoadRuntimeStringByKey(L"fbe.settings.palette.colours_tab", L"Colours"));
        addInspectorTab(FontsTab, FbeLoadRuntimeStringByKey(L"fbe.settings.palette.complex_fonts", L"Fonts"));
        addInspectorTab(CodeTab, FbeLoadRuntimeStringByKey(L"fbe.settings.palette.code_tab", L"Code"));
        TabCtrl_SetCurSel(m_inspectorTabs, ColoursTab);
        const HFONT dialogFont = reinterpret_cast<HFONT>(::SendMessageW(m_hWnd, WM_GETFONT, 0, 0));
        m_themeList = makeThemeControl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL, kThemeListId);
        m_complexVariant = makeThemeControl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST, kComplexVariantId);
        ::ShowWindow(m_complexVariant, SW_HIDE);
        m_variantActions = makeThemeControl(L"BUTTON",
            FbeLoadRuntimeStringByKey(L"fbe.settings.palette.variant_actions", L"Variants…"), BS_PUSHBUTTON, kVariantActionsId);
        ::ShowWindow(m_variantActions, SW_HIDE);
        CComboBox variants(m_complexVariant);
        variants.AddString(FbeLoadRuntimeStringByKey(L"fbe.settings.interface_theme.automatic", L"Automatic — follow Windows"));
        variants.AddString(FbeLoadRuntimeStringByKey(L"fbe.settings.interface_theme.light", L"Light"));
        variants.AddString(FbeLoadRuntimeStringByKey(L"fbe.settings.interface_theme.dark", L"Dark"));
        variants.SetCurSel(static_cast<int>(m_complexAppearance));
        ::SendMessageW(m_complexVariant, WM_SETFONT, ::SendMessageW(m_hWnd, WM_GETFONT, 0, 0), FALSE);
        m_themeTree = ::CreateWindowExW(WS_EX_CLIENTEDGE, WC_TREEVIEWW, L"", WS_CHILD | WS_TABSTOP |
            TVS_HASBUTTONS | TVS_LINESATROOT | TVS_SHOWSELALWAYS | TVS_FULLROWSELECT,
            0, 0, 1, 1, m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kThemeTreeId)), _Module.GetModuleInstance(), NULL);
        const CString folder = U::GetSettingsDir() + L"InterfaceThemes";
        m_themePath = ::CreateWindowExW(0, L"STATIC", folder, WS_CHILD | SS_NOPREFIX | SS_PATHELLIPSIS | SS_NOTIFY,
            0, 0, 1, 1, m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kThemePathId)), _Module.GetModuleInstance(), NULL);
        m_newTheme = makeThemeControl(L"BUTTON", FbeLoadRuntimeStringByKey(L"fbe.settings.palette.new_theme", L"New theme"), BS_PUSHBUTTON, kNewThemeId);
        m_themeFolder = makeThemeControl(L"BUTTON", FbeLoadRuntimeStringByKey(L"fbe.settings.palette.theme_folder", L"Themes folder"), BS_PUSHBUTTON, kThemeFolderId);
        for(int i = 0; i < _countof(PaletteDetails::fields); ++i) {
            const HFONT font = reinterpret_cast<HFONT>(::SendMessageW(m_hWnd, WM_GETFONT, 0, 0));
            const HWND label = ::CreateWindowExW(0, L"STATIC", PaletteDetails::Label(i), WS_CHILD | SS_NOPREFIX,
                0, 0, 1, 1, m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(PaletteDetails::labels[i])), _Module.GetModuleInstance(), NULL);
            const DWORD style = i == 2 ? ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL : ES_AUTOHSCROLL;
            const HWND editor = ::CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_TABSTOP | style,
                0, 0, 1, 1, m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(PaletteDetails::fields[i])), _Module.GetModuleInstance(), NULL);
            ::SendMessageW(label, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
            ::SendMessageW(editor, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
            ::SendMessageW(editor, EM_SETLIMITTEXT, PaletteDetails::limits[i], 0);
        }
        const CString dividerLabel = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.pane_divider", L"Resize pane with the arrow keys");
        for(int pane = 0; pane < 2; ++pane) {
            m_paneDividers[pane] = ::CreateWindowExW(0, L"STATIC", dividerLabel, WS_CHILD | WS_TABSTOP | SS_NOTIFY,
                0, 0, 1, 1, m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kFirstDividerId + pane)), _Module.GetModuleInstance(), NULL);
            if(m_paneDividers[pane]) ::SetWindowSubclass(m_paneDividers[pane], PaneDividerProc, pane, reinterpret_cast<DWORD_PTR>(this));
        }
        m_preview = ::CreateWindowExW(WS_EX_CLIENTEDGE, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_NOTIFY,
            0, 0, 1, 1, m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kPreviewId)), _Module.GetModuleInstance(), NULL);
        if(m_preview) ::SetWindowSubclass(m_preview, PreviewProc, 1, reinterpret_cast<DWORD_PTR>(this));
        mark(1);
        ToolbarFactory::CreateCommandToolbarImages(m_previewIcons, IDR_MAINFRAME, UiMetrics::DpiForWindow(m_hWnd), 16);
        LoadPreviewScriptIcons(UiMetrics::DpiForWindow(m_hWnd));
        mark(2);
        m_previewMode = ::CreateWindowExW(0, WC_COMBOBOXW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
            0, 0, 1, 200, m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kPreviewModeId)), _Module.GetModuleInstance(), NULL);
        m_previewTabs = ::CreateWindowExW(0, WC_TABCONTROLW, L"", WS_CHILD | WS_TABSTOP | TCS_MULTILINE | TCS_FOCUSONBUTTONDOWN,
            0, 0, 1, 1, m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kPreviewTabsId)), _Module.GetModuleInstance(), NULL);
        ::SetPropW(m_previewTabs, L"FBE.ThemeDesignerTabs", reinterpret_cast<HANDLE>(1));
        m_descriptionLayoutLabel = ::CreateWindowExW(0, L"STATIC",
            FbeLoadRuntimeStringByKey(L"fbe.settings.appearance.description_group", L"Description layout"), WS_CHILD | SS_NOPREFIX | SS_CENTERIMAGE,
            0, 0, 1, 1, m_hWnd, nullptr, _Module.GetModuleInstance(), nullptr);
        m_descriptionLayoutChoice = makeThemeControl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST, kDescriptionLayoutChoiceId);
        m_descriptionLayoutChoice.ShowWindow(SW_HIDE);
        m_descriptionLayoutChoice.AddString(FbeLoadRuntimeStringByKey(L"fbe.settings.palette.font_inherit", L"Inherit editor setting"));
        m_descriptionLayoutChoice.AddString(FbeLoadRuntimeStringByKey(L"fbe.description.modern", L"Modern"));
        m_descriptionLayoutChoice.AddString(FbeLoadRuntimeStringByKey(L"fbe.description.classic", L"Classic"));
        ::SendMessageW(m_descriptionLayoutLabel, WM_SETFONT, reinterpret_cast<WPARAM>(dialogFont), FALSE);
        m_descriptionLayoutChoice.SetFont(dialogFont);
        const CString modes = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.preview_modes",
            L"Main window|Control states|Messages and accents|All colours|Basic colours|Dialogs|Description|Find and replace|Body|XML source");
        int position = 0;
        for(int view = 0; view < PreviewViewCount; ++view) {
            CString label = modes.Tokenize(L"|", position);
            ::SendMessageW(m_previewMode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.GetString()));
            TCITEMW tab = {};
            tab.mask = TCIF_TEXT;
            tab.pszText = const_cast<LPWSTR>(label.GetString());
            TabCtrl_InsertItem(m_previewTabs, view, &tab);
        }
        ::SendMessageW(m_previewMode, CB_SETCURSEL, MainWindow, 0);
        TabCtrl_SetCurSel(m_previewTabs, MainWindow);
        m_roleFilter = ::CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL,
            0, 0, 1, 1, m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kRoleFilterId)), _Module.GetModuleInstance(), NULL);
        const CString cue = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.filter_roles", L"Filter colours");
        ::SendMessageW(m_roleFilter, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(cue.GetString()));
        ::SendMessageW(m_roleFilter, EM_SETLIMITTEXT, 128, 0);
        m_changedRoles = ::CreateWindowExW(0, L"BUTTON", FbeLoadRuntimeStringByKey(L"fbe.settings.palette.changed_roles", L"Changed only"),
            WS_CHILD | WS_TABSTOP | BS_AUTOCHECKBOX, 0, 0, 1, 1,
            m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kChangedRolesId)), _Module.GetModuleInstance(), NULL);
        m_roleTree = ::CreateWindowExW(WS_EX_CLIENTEDGE, WC_TREEVIEWW, L"", WS_CHILD | WS_TABSTOP |
            TVS_HASBUTTONS | TVS_LINESATROOT | TVS_SHOWSELALWAYS | TVS_FULLROWSELECT,
            0, 0, 1, 1, m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kRoleTreeId)), _Module.GetModuleInstance(), NULL);
        m_hex = ::CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
            0, 0, 1, 1, m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kHexId)), _Module.GetModuleInstance(), NULL);
        m_roleDescription = ::CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_ENDELLIPSIS,
            0, 0, 1, 1, m_hWnd, NULL, _Module.GetModuleInstance(), NULL);
        m_colorInfo = ::CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT,
            0, 0, 1, 1, m_hWnd, NULL, _Module.GetModuleInstance(), NULL);
        if(m_colorInfo) ::SetWindowSubclass(m_colorInfo, ColorInfoProc, 1, reinterpret_cast<DWORD_PTR>(this));
        m_variantColors = ::CreateWindowExW(0, L"STATIC", L"", WS_CHILD | SS_LEFT | SS_ENDELLIPSIS | SS_NOPREFIX,
            0, 0, 1, 1, m_hWnd, nullptr, _Module.GetModuleInstance(), nullptr);
        m_recentLabel = ::CreateWindowExW(0, L"STATIC", FbeLoadRuntimeStringByKey(L"fbe.settings.palette.recent", L"Recent:"), WS_CHILD | WS_VISIBLE | SS_LEFT,
            0, 0, 1, 1, m_hWnd, NULL, _Module.GetModuleInstance(), NULL);
        m_recent = ::CreateWindowExW(0, WC_COMBOBOXW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
            0, 0, 1, 200, m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kRecentId)), _Module.GetModuleInstance(), NULL);
        m_resetChanges = ::CreateWindowExW(0, L"BUTTON", FbeLoadRuntimeStringByKey(L"fbe.settings.palette.reset_changes", L"Reset changes"),
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 1, 1, m_hWnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(kResetChangesId)), _Module.GetModuleInstance(), NULL);
        m_copy = ::CreateWindowExW(0, L"BUTTON", FbeLoadRuntimeStringByKey(L"fbe.settings.palette.create_own", L"Create your own theme"),
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 1, 1, m_hWnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_INTERFACE_PALETTE_COPY)), _Module.GetModuleInstance(), NULL);
        m_builtinNote = ::CreateWindowExW(0, L"STATIC", FbeLoadRuntimeStringByKey(L"fbe.settings.palette.builtin_explanation", L"This is a built-in colour scheme. Create your own theme based on it to make changes."),
            WS_CHILD | SS_LEFT, 0, 0, 1, 1, m_hWnd, NULL, _Module.GetModuleInstance(), NULL);
        m_helpButton = ::CreateWindowExW(0, L"BUTTON", L"?", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
            0, 0, 1, 1, m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kHelpButtonId)), _Module.GetModuleInstance(), NULL);
        const CString helpPath = U::GetSettingsDir() + L"PaletteEditor.ini";
        const bool showHelp = ::GetPrivateProfileIntW(L"Help", L"Seen", 0, helpPath) == 0;
        m_helpText = ::CreateWindowExW(0, L"STATIC", FbeLoadRuntimeStringByKey(L"fbe.settings.palette.first_use_help", L"Choose an area in the preview or a colour sample to change its appearance."),
            WS_CHILD | (showHelp ? WS_VISIBLE : 0) | SS_LEFT, 0, 0, 1, 1, m_hWnd, NULL, _Module.GetModuleInstance(), NULL);
        if(showHelp && m_helpText) ::WritePrivateProfileStringW(L"Help", L"Seen", L"1", helpPath);
        HFONT font = reinterpret_cast<HFONT>(::SendMessageW(m_hWnd, WM_GETFONT, 0, 0));
        if(m_hex) { ::SendMessageW(m_hex, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE); ::SendMessageW(m_hex, EM_SETLIMITTEXT, 7, 0); }
        if(m_colorInfo) ::SendMessageW(m_colorInfo, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        if(m_roleDescription) ::SendMessageW(m_roleDescription, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        if(m_variantColors) ::SendMessageW(m_variantColors, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        if(m_previewMode) ::SendMessageW(m_previewMode, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        if(m_previewTabs) ::SendMessageW(m_previewTabs, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        if(m_roleTree) { ::SendMessageW(m_roleTree, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE); ::SendMessageW(m_roleTree, TVM_SETITEMHEIGHT, UiMetrics::ScaleForDpi(kRoleRowHeight, UiMetrics::DpiForWindow(m_hWnd)), 0); }
        if(m_recent) ::SendMessageW(m_recent, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        if(m_recentLabel) ::SendMessageW(m_recentLabel, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        if(m_resetChanges) ::SendMessageW(m_resetChanges, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        if(m_copy) ::SendMessageW(m_copy, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        if(m_builtinNote) ::SendMessageW(m_builtinNote, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        if(m_helpButton) ::SendMessageW(m_helpButton, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        if(m_helpText) ::SendMessageW(m_helpText, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        for(HWND control : {m_themeList, m_themeTree, m_themePath, m_newTheme, m_themeFolder, m_variantActions, m_inspectorTabs, m_roleFilter, m_changedRoles})
            ::SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        mark(3);
        FitLocalizedLayout();
        mark(4);
        CComboBox roles(GetDlgItem(IDC_PALETTE_ROLE).m_hWnd);
        for(int i = 0; i < m_page.m_paletteRole.GetCount(); ++i) { CString text; m_page.m_paletteRole.GetLBText(i, text); roles.AddString(text); }
        roles.AddString(RoleLabel(ThemeDesignerBodySample::Background));
        roles.AddString(RoleLabel(ThemeDesignerBodySample::Text));
        for(int role = kFirstXmlRole; role < kFirstDetailedXmlRole; ++role) roles.AddString(RoleLabel(role));
        const CString detailed = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.xml_detailed_roles",
            L"Default text|Selection background|Selected text|Current line background|Caret|Line numbers|Matching tag background|Matching tag outline|Tag delimiters|Entities|CDATA sections|Processing instructions|DOCTYPE|XML errors|XML warnings");
        int xmlLabelOffset = 0;
        for(auto& label : m_detailedXmlLabels) label = detailed.Tokenize(L"|", xmlLabelOffset);
        roles.SetCurSel(m_page.m_paletteRole.GetCurSel());
        m_tooltips.Initialize(m_hWnd);
        if(m_preview) {
            m_previewTip = ::CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
                TOOLTIPS_CLASSW, NULL, WS_POPUP | TTS_NOPREFIX | TTS_NOANIMATE | TTS_NOFADE,
                0, 0, 0, 0, m_hWnd, NULL, _Module.GetModuleInstance(), NULL);
            if(m_previewTip) {
                auto tool = PreviewTipTool();
                wchar_t empty[] = L"";
                tool.lpszText = empty;
                ::SendMessageW(m_previewTip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
            }
        }
        m_tooltips.Add(m_themeFolder, L"fbe.settings.palette.theme_folder", L"Themes folder");
        m_tooltips.UpdateText(m_themeFolder, folder);
        m_tooltips.Add(m_themePath, L"fbe.settings.palette.theme_folder", L"Themes folder");
        m_tooltips.UpdateText(m_themePath, folder);
        m_tooltips.Add(m_themeList, L"fbe.settings.tooltip.general.interface_palette", L"Selected colour scheme.");
        m_tooltips.Add(m_roleFilter, L"fbe.settings.palette.filter_roles", L"Filter colours");
        m_tooltips.Add(m_helpButton, L"fbe.settings.palette.first_use_help", L"Choose an area in the preview or a colour sample to change its appearance.");
        m_tooltips.Add(m_hex, L"fbe.settings.tooltip.palette.hex", L"Enter a colour as #RRGGBB.");
        m_tooltips.AddDisabledControlArea(m_hex, L"fbe.settings.tooltip.general.palette_builtin", L"Create a copy of the built-in scheme before editing it.");
        m_tooltips.Add(m_recent, L"fbe.settings.tooltip.palette.recent", L"Choose a recently used colour.");
        m_tooltips.Add(m_roleDescription, L"fbe.settings.tooltip.palette.preview", L"Choose an interface colour by clicking the preview.");
        m_tooltips.Add(m_variantColors, L"fbe.settings.palette.current_color", L"Current");
        m_tooltips.Add(GetDlgItem(IDC_PALETTE_CURRENT), L"fbe.settings.tooltip.general.interface_palette", L"Selected colour scheme.");
        for(int id : {IDC_PALETTE_ROLE, IDC_PALETTE_ROLE_LABEL, IDC_PALETTE_CHOOSE_COLOR, IDC_PALETTE_RESET_COLOR}) {
            m_tooltips.Add(GetDlgItem(id), L"fbe.settings.tooltip.general.palette_color", L"Edit a colour in a custom palette.");
            m_tooltips.AddDisabledControlArea(GetDlgItem(id), L"fbe.settings.tooltip.general.palette_builtin", L"Create a copy of the built-in scheme before editing it.");
        }
        for(const auto& item : {std::make_pair(IDC_PALETTE_IMPORT, L"fbe.settings.tooltip.general.palette_import"),
            std::make_pair(IDC_PALETTE_EXPORT, L"fbe.settings.tooltip.general.palette_export"),
            std::make_pair(IDC_PALETTE_RENAME, L"fbe.settings.palette.properties"),
            std::make_pair(IDC_PALETTE_DELETE, L"fbe.settings.tooltip.general.palette_delete")}) {
            m_tooltips.Add(GetDlgItem(item.first), item.second, L"Manage a custom colour scheme.");
            if(item.first != IDC_PALETTE_IMPORT)
                m_tooltips.AddDisabledControlArea(GetDlgItem(item.first), L"fbe.settings.tooltip.general.palette_builtin", L"Create a copy of the built-in scheme before editing it.");
        }
        mark(5);
        ThemeManager::ApplyToWindow(m_hWnd);
        mark(6);
        Refresh();
        mark(7);
        CenterWindow(GetParent());
        RestoreWindowGeometry();
        PublishAuditMetrics();
        mark(8);
        if(testMode && RuntimeTests::IsScenario(L"custom-palette-manage")) {
            TraceThemeDesignerTest(testMode, "ready");
            if(testMode == 23) {
                LARGE_INTEGER hz = {};
                ::QueryPerformanceFrequency(&hz);
                CStringA timing("theme-designer-init");
                const char* names[] = {"first-controls", "icons", "remaining-controls", "layout", "tooltips", "theme", "refresh", "restore"};
                for(size_t stage = 0; stage < _countof(names); ++stage)
                    timing.AppendFormat(" %s=%.3f", names[stage], (opening[stage + 1].QuadPart - opening[stage].QuadPart) * 1000.0 / hz.QuadPart);
                StartupTrace::AppendTestStartupBreadcrumb(timing.GetString());
            }
            SetTimer(0x504D, 1);
        }
        return TRUE;
    }
#include "ThemeDesignerLayout.inl"

    LRESULT OnPreviewThemeChanged(UINT, WPARAM, LPARAM, BOOL& handled)
    {
        ClearPreviewHover();
        const int role = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel();
        UpdateXmlColors();
        if(m_hex && (IsBodyRole(role) || IsXmlRole(role))) {
            RefreshColorInfo();
            RefreshRoleTree();
        }
        if(m_preview) ::InvalidateRect(m_preview, NULL, FALSE);
        if(PreviewMode() == Xml) ConfigureXmlSample();
        handled = FALSE;
        return 0;
    }
    LRESULT OnPreviewDismiss(UINT, WPARAM, LPARAM, BOOL& handled)
    {
        ClearPreviewHover();
        handled = FALSE;
        return 0;
    }
    LRESULT OnActivate(UINT, WPARAM state, LPARAM, BOOL& handled)
    {
        if(LOWORD(state) == WA_INACTIVE) ClearPreviewHover();
        handled = FALSE;
        return 0;
    }
    LRESULT OnSize(UINT, WPARAM, LPARAM, BOOL& handled)
    {
        ClearPreviewHover();
        m_bodyParts.clear();
        if(m_preview && !m_layoutActive) FitLocalizedLayout(false);
        handled = FALSE;
        return 0;
    }
    LRESULT OnPreviewTabChanged(int, LPNMHDR, BOOL&)
    {
        const int view = TabCtrl_GetCurSel(m_previewTabs);
        if(view >= 0) {
            ::SendMessageW(m_previewMode, CB_SETCURSEL, view, 0);
            BOOL handled = FALSE;
            OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
        }
        return 0;
    }

    void PositionXmlSample()
    {
        if(!m_xmlSample.IsWindow()) return;
        RECT bounds = {};
        ::GetWindowRect(m_preview, &bounds);
        ::MapWindowPoints(NULL, m_hWnd, reinterpret_cast<POINT*>(&bounds), 2);
        ::SetWindowPos(m_xmlSample, NULL, bounds.left, bounds.top, bounds.right - bounds.left, bounds.bottom - bounds.top,
            SWP_NOZORDER | SWP_NOACTIVATE);
    }

    static CString XmlBaseId(const ComplexThemes::Variant& variant)
    {
        if(!variant.xml || !variant.xml->baseId) return {};
        const CString id(variant.xml->baseId->c_str());
        return id == XmlSourceThemes::NormalizeThemeId(id) ? id : CString();
    }

    static COLORREF XmlBaseColor(const CString& id, XmlSrcStyleToken token)
    {
        DWORD color = 0;
        if(XmlSourceThemes::GetThemeColor(id, token, color)) return color;
        return CSettings::GetXmlSrcThemeColor(XML_SRC_COLOR_PALETTE_SYSTEM, token);
    }

    void UpdateXmlColors()
    {
        if(m_page.m_sourcePage) {
            CSettingsSourcePage::ColorOverrides inherited;
            inherited.fill(CLR_DEFAULT);
            m_xmlConfig = m_page.m_sourcePage->SelectedPreviewConfiguration(m_xmlDraft);
            m_xmlBase = m_page.m_sourcePage->SelectedPreviewConfiguration(inherited);
        } else m_xmlConfig = m_xmlBase = _Settings.XmlEditorConfig();
        if(const auto* variant = CurrentComplexVariant()) {
            const CString id = XmlBaseId(*variant);
            if(!id.IsEmpty()) {
                for(int token = 0; token < XML_SRC_STYLE_TOKEN_COUNT; ++token)
                    m_xmlConfig.colors[token] = m_xmlBase.colors[token] = XmlBaseColor(id, static_cast<XmlSrcStyleToken>(token));
            }
            if(variant->xml) {
                for(int token = 0; token < XML_SRC_STYLE_TOKEN_COUNT; ++token)
                    if(variant->xml->colors[token]) m_xmlConfig.colors[token] = *variant->xml->colors[token];
            }
            if(variant->fonts) {
                if(variant->fonts->xmlFamily)
                    m_xmlConfig.fontName = variant->fonts->xmlFamily->empty() ? DEFAULT_SRCFONT : variant->fonts->xmlFamily->c_str();
                m_xmlConfig.fontSize = variant->fonts->xmlSize.value_or(variant->fonts->bodySize.value_or(m_xmlConfig.fontSize));
            }
        }
    }

    void ConfigureXmlSample()
    {
        if(!m_xmlSample.IsWindow()) return;
        SourceEditorConfig config = m_xmlConfig;
        // Keep the user's XML theme and font. Show the features being previewed
        // even if the corresponding toggle is disabled in the editor.
        config.showLineNumbers = true;
        config.syntaxHighlight = true;
        config.tagHighlight = true;
        config.tagHighlightErrors = true;
        config.undoSelectionHistory = false;
        const bool complex = CurrentComplexTheme() != nullptr;
        if(complex) config.caret.mode = TextCaretMode::System;
        m_xmlSample.ApplyConfiguration(config);
        m_xmlSample.Editor().Send(SCI_SETCARETLINEVISIBLEALWAYS, complex);
    }

    bool EnsureXmlSample()
    {
        if(m_xmlSample.IsWindow()) return true;
        const HWND placeholder = ::CreateWindowExW(WS_EX_CLIENTEDGE, L"STATIC", nullptr, WS_CHILD | WS_CLIPCHILDREN,
            0, 0, 1, 1, m_hWnd, nullptr, _Module.GetModuleInstance(), nullptr);
        if(!placeholder) return false;
        static constexpr char sample[] =
            "<?xml version=\"1.0\"?>\r\n"
            "<section id=\"main\">\r\n"
            "  <!-- XML comment -->\r\n"
            "  <p>&amp;</p>\r\n"
            "  <p class=\"body\">A  B \xc2\xa0</p>\r\n"
            "  <em note=\"An attribute value\">Text</em>\r\n"
            "  <broken>\r\n"
            "</section>";
        if(!m_xmlSample.Initialize(placeholder, false, sample)) {
            ::DestroyWindow(placeholder);
            return false;
        }
        auto& editor = m_xmlSample.Editor();
        ::SetWindowSubclass(editor.Handle(), PreviewProc, 1, reinterpret_cast<DWORD_PTR>(this));
        const sptr_t caret = editor.Send(SCI_GETCURRENTPOS);
        editor.Send(SCI_SETSEL, static_cast<uptr_t>(caret + 1), caret);
        PositionXmlSample();
        return true;
    }

    LRESULT OnPreviewModeChanged(WORD, WORD, HWND, BOOL&)
    {
        if(PreviewMode() == Xml) {
            if(EnsureXmlSample()) ConfigureXmlSample();
            else ::SendMessageW(m_previewMode, CB_SETCURSEL, MainWindow, 0);
        }
        TabCtrl_SetCurSel(m_previewTabs, ::SendMessageW(m_previewMode, CB_GETCURSEL, 0, 0));
        RefreshDescriptionChoice();
        if(m_descriptionLayoutChoice &&
            !!(::GetWindowLongPtrW(m_descriptionLayoutChoice, GWL_STYLE) & WS_VISIBLE) != DescriptionChoiceVisible())
            FitLocalizedLayout(false);
        ClearPreviewHover();
        m_selectedPart = -1;
        UpdateRolePanelVisibility();
        if(m_preview) ::InvalidateRect(m_preview, NULL, FALSE);
        return 0;
    }
#include "ThemeDesignerInspector.inl"

#include "ThemeDesignerCatalog.inl"

    void Refresh()
    {
        ClearPreviewHover();
        RefreshThemeList();
        RefreshThemeDetails();
        RefreshDescriptionChoice();
        RefreshXmlRoleList();
        CString current; const int selected = m_page.m_interfacePalette.GetCurSel();
        if(selected >= 0) m_page.m_interfacePalette.GetLBText(selected, current);
        const int customIndex = m_page.m_acceptedPaletteIndex - INTERFACE_PALETTE_COUNT;
        const auto* complex = CurrentComplexTheme();
        const bool editable = !complex && customIndex >= 0 && customIndex < static_cast<int>(m_page.m_customPalettes.size());
        const bool showNote = !editable && !EditableComplexVariant();
        if(m_builtinNote) {
            ::SetWindowTextW(m_builtinNote, complex ?
                FbeLoadRuntimeStringByKey(L"fbe.settings.palette.complex_edit_variant", L"Select an available light or dark variant to edit its colours.") :
                FbeLoadRuntimeStringByKey(L"fbe.settings.palette.builtin_explanation", L"This is a built-in colour scheme. Create your own theme based on it to make changes."));
            if(!!(::GetWindowLongPtrW(m_builtinNote, GWL_STYLE) & WS_VISIBLE) != showNote) {
                ::ShowWindow(m_builtinNote, showNote ? SW_SHOW : SW_HIDE);
                FitLocalizedLayout(false);
            }
        }
        if(editable) {
            LPCWSTR key = L"fbe.settings.interface_theme.light", fallback = L"Light";
            switch(m_page.m_customPalettes[customIndex].base) {
            case ThemeManager::CustomPaletteBase::Dark: key = L"fbe.settings.interface_theme.dark"; fallback = L"Dark"; break;
            case ThemeManager::CustomPaletteBase::Graphite: key = L"fbe.settings.palette.graphite"; fallback = L"Graphite"; break;
            case ThemeManager::CustomPaletteBase::Navy: key = L"fbe.settings.palette.navy"; fallback = L"Dark blue"; break;
            case ThemeManager::CustomPaletteBase::Sepia: key = L"fbe.settings.palette.sepia"; fallback = L"Sepia"; break;
            default: break;
            }
            current += L"   "; current += FbeLoadRuntimeStringByKey(L"fbe.settings.palette.base_color", L"Base:");
            if(m_page.m_customPalettes[customIndex].systemDarkColors) {
                key = L"fbe.settings.interface_theme.automatic";
                fallback = L"Follow Windows";
            }
            current += L" "; current += FbeLoadRuntimeStringByKey(key, fallback);
        }
        if(complex) current = complex->name.c_str();
        SetDlgItemText(IDC_PALETTE_CURRENT, current);
        m_tooltips.UpdateText(GetDlgItem(IDC_PALETTE_CURRENT), current);
        GetDlgItem(IDC_PALETTE_EXPORT).EnableWindow(editable || complex);
        GetDlgItem(IDC_PALETTE_RENAME).EnableWindow(editable || complex);
        GetDlgItem(IDC_PALETTE_DELETE).EnableWindow(editable || complex);
        if(complex)
            SetText(m_hWnd, IDC_INTERFACE_PALETTE_COPY, L"fbe.settings.palette.complex_apply", L"Apply…");
        else SetText(m_hWnd, IDC_INTERFACE_PALETTE_COPY, L"fbe.settings.palette.create_own", L"Create your own theme");
        GetDlgItem(IDC_INTERFACE_PALETTE_COPY).EnableWindow(!complex || AvailableComplexComponents() != 0);
        RefreshColorInfo();
        if(FontsPageVisible()) RefreshFontsPanel(UiMetrics::DpiForWindow(m_hWnd));
        if(CodePageVisible()) RefreshCodePanel();
        if(m_preview) ::InvalidateRect(m_preview, NULL, FALSE);
        m_roleTreeDirty = true;
        if(RolePanelVisible()) RefreshRoleTree();
    }
#include "ThemeDesignerRuntimeTests.inl"

    LRESULT CloseManager(INT_PTR result)
    {
        SaveWindowGeometry();
        m_page.m_paletteManager = NULL;
        EndDialog(result);
        return 0;
    }
    void StageEditorDrafts(bool applyXmlDraft)
    {
        if(m_page.m_editorPage && (m_bodyDraft.foreground != m_bodyStart.foreground || m_bodyDraft.background != m_bodyStart.background))
            m_page.m_editorPage->StageBodyColors(m_bodyDraft);
        if(applyXmlDraft && m_page.m_sourcePage && m_xmlDraft != m_xmlStart)
            m_page.m_sourcePage->StageColorOverrides(m_xmlDraft);
    }

    bool ApplyComplexComponents(unsigned components, CString& error)
    {
        using Components = CComplexThemeComponentsDialog;
        const auto* theme = CurrentComplexTheme();
        const auto* variant = CurrentComplexVariant();
        if(!theme || !variant || !components || (components & ~AvailableComplexComponents())) return false;

        ThemeManager::CustomPalette palette;
        int interfaceRow = CB_ERR;
        if(components & Components::Interface) {
            GUID guid = {};
            wchar_t id[40] = {};
            if(FAILED(::CoCreateGuid(&guid)) || !::StringFromGUID2(guid, id, _countof(id))) return false;
            CString suffix(id);
            suffix.Trim(L"{}");
            suffix.MakeLower();
            palette.id = L"complex-" + std::wstring(suffix.GetString());
            palette.name = theme->name;
            palette.author = theme->author;
            palette.description = theme->description;
            const bool followWindows = m_complexAppearance == ComplexThemes::Appearance::System &&
                theme->light && theme->light->interfaceColors && theme->dark && theme->dark->interfaceColors;
            if(followWindows) {
                ComplexThemes::CopyInterfaceColors(*theme->light->interfaceColors, palette);
                ComplexThemes::CopyInterfaceColors(*theme->dark->interfaceColors, palette.systemDarkColors.emplace());
            } else {
                palette.base = CurrentComplexVariantIsDark() ?
                    ThemeManager::CustomPaletteBase::Dark : ThemeManager::CustomPaletteBase::Light;
                ComplexThemes::CopyInterfaceColors(*variant->interfaceColors, palette);
            }
            ThemeManager::CustomPalette validated;
            std::wstring detail;
            if(!ThemeManager::ParseCustomPalette(ThemeManager::SerializeCustomPalette(palette), validated, detail)) {
                error = detail.c_str();
                return false;
            }
            interfaceRow = m_page.m_interfacePalette.AddString(palette.name.c_str());
            if(interfaceRow < 0) return false;
        }

        const bool watchWindows = m_complexAppearance == ComplexThemes::Appearance::System && theme->light && theme->dark;
        auto* source = m_page.m_sourcePage;
        if((components & Components::Xml) && !watchWindows && !source->StageThemeColors(theme->name.c_str(), m_xmlConfig.colors,
            theme->author.c_str(), theme->description.c_str(), error)) {
            if(interfaceRow >= 0) m_page.m_interfacePalette.DeleteString(interfaceRow);
            return false;
        }
        if(interfaceRow >= 0) {
            m_page.m_customPalettes.push_back(palette);
            m_page.m_pendingPalettes.push_back(palette);
            m_page.m_newPaletteIds.push_back(palette.id);
            m_page.m_interfacePalette.SetCurSel(interfaceRow);
            BOOL handled = FALSE;
            m_page.OnInterfacePaletteChanged(CBN_SELCHANGE, IDC_INTERFACE_PALETTE, m_page.m_interfacePalette, handled);
        }
        if((components & Components::Body) && !watchWindows) {
            m_bodyDraft.foreground = variant->body->text.value_or(m_bodyDraft.foreground);
            m_bodyDraft.background = variant->body->background.value_or(m_bodyDraft.background);
        }
        if((components & Components::Description) && !watchWindows)
            m_page.m_descriptionLayout.SetCurSel(*variant->descriptionLayout == ComplexThemes::DescriptionLayout::Classic ? 1 : 0);
        if((components & Components::Fonts) && !watchWindows) {
            const auto& fonts = *variant->fonts;
            auto* editor = m_page.m_editorPage;
            if(editor && fonts.bodyFamily)
                editor->StageBodyFontFamily(fonts.bodyFamily->empty() ? DEFAULT_FONT : fonts.bodyFamily->c_str());
            if(editor && fonts.bodySize) editor->StageBodyFontSize(*fonts.bodySize);
            if(source && fonts.xmlFamily)
                source->StageFontFamily(fonts.xmlFamily->empty() ? DEFAULT_SRCFONT : fonts.xmlFamily->c_str());
            if(source && fonts.xmlSize) source->StageFontSize(*fonts.xmlSize);
            if(source && editor && fonts.bodySize) {
                if(!fonts.xmlSize) source->StageFontSize(0);
                source->SetPreviewFontSize(*fonts.bodySize);
            }
        }
        StageEditorDrafts(!(components & Components::Xml));
        StageAppearanceLinks(components, watchWindows ? CString(theme->id.c_str()) : CString());
        return true;
    }

    void StageAppearanceLinks(unsigned components, const CString& id)
    {
        using Components = CComplexThemeComponentsDialog;
        const auto stage = [&](ComplexAppearanceComponent component, std::function<bool()> matches) {
            m_page.m_pendingAppearanceLinks[static_cast<size_t>(component)] =
                CSettingsGeneralPage::PendingAppearanceLink{ id, std::move(matches) };
        };
        if(components & Components::Body) {
            const auto body = m_page.m_editorPage->BodyColorSettings();
            stage(ComplexAppearanceComponent::Body, [body] {
                return _Settings.GetStoredColorFG() == body.foreground && _Settings.GetStoredColorBG() == body.background;
            });
        }
        if(components & Components::Description) {
            const bool classic = m_page.m_descriptionLayout.GetCurSel() == 1;
            stage(ComplexAppearanceComponent::Description, [classic] {
                return (_Settings.GetStoredDescriptionLayout() == L"classic") == classic;
            });
        }
        if(components & Components::Xml) {
            const auto* source = m_page.m_sourcePage;
            const auto themeId = source->SelectedThemeId();
            const auto colors = source->SelectedColorOverrides();
            stage(ComplexAppearanceComponent::Xml, [themeId, colors] {
                if(_Settings.GetXmlSrcThemeId() != themeId) return false;
                for(int index = 0; index < XML_SRC_COLOR_GROUP_COUNT; ++index) {
                    const auto group = static_cast<XmlSrcColorGroup>(index);
                    const DWORD value = _Settings.HasXmlSrcCustomColor(group) ? _Settings.GetXmlSrcColor(group) : CLR_DEFAULT;
                    if(colors[index] != value) return false;
                }
                return true;
            });
        }
        if(components & Components::Fonts) {
            const auto* editor = m_page.m_editorPage;
            const auto* source = m_page.m_sourcePage;
            const CString body = editor ? editor->SelectedFontFamily() : _Settings.GetStoredFont();
            const CString xml = source ? source->SelectedFontFamily() : _Settings.GetStoredSrcFont();
            const DWORD size = editor ? static_cast<DWORD>(editor->CurrentPreviewFontSize()) : _Settings.GetStoredFontSize();
            const DWORD xmlSize = source ? source->SelectedFontSize() : _Settings.GetStoredSrcFontSize();
            stage(ComplexAppearanceComponent::Fonts, [body, xml, size, xmlSize] {
                return _Settings.GetStoredFont() == body && _Settings.GetStoredSrcFont() == xml &&
                    _Settings.GetStoredFontSize() == size && _Settings.GetStoredSrcFontSize() == xmlSize;
            });
        }
    }

    LRESULT OnOk(WORD, WORD, HWND, BOOL&)
    {
        if(!FlushThemeDetails()) return 0;
        StageEditorDrafts(true);
        return CloseManager(IDOK);
    }
    LRESULT OnCancel(WORD, WORD, HWND, BOOL&) { return CloseManager(IDCANCEL); }
    LRESULT OnClose(UINT, WPARAM, LPARAM, BOOL&) { return CloseManager(IDCANCEL); }
};

// The chooser stages a selection in the settings page only on Apply or Edit.
// The existing editor remains responsible for advanced palette operations.
class CPaletteChooserDialog : public CDialogImpl<CPaletteChooserDialog>
{
    CSettingsGeneralPage& m_page;
    HWND m_group = NULL, m_list = NULL, m_sample = NULL, m_caption = NULL, m_note = NULL;
    HWND m_edit = NULL, m_copy = NULL;
    int m_row = 0;
    static constexpr int kGroup = 0x7e51, kList = 0x7e52, kSample = 0x7e53;
    static constexpr int kEdit = 0x7e54, kCopy = 0x7e55, kCaption = 0x7e56, kNote = 0x7e57;

    int Scale(int value) const { return UiMetrics::ScaleForDpi(value, UiMetrics::DpiForWindow(m_hWnd)); }
    CString Label(int row) const {
        CString text; if(row >= 0 && row < m_page.m_interfacePalette.GetCount()) m_page.m_interfacePalette.GetLBText(row, text);
        return text;
    }
    void Colors(int row, COLORREF (&colors)[THEME_COLOR_COUNT]) const {
        const int custom = row - INTERFACE_PALETTE_COUNT;
        const ThemeManager::CustomPalette* palette = custom >= 0 && custom < static_cast<int>(m_page.m_customPalettes.size()) ? &m_page.m_customPalettes[custom] : NULL;
        ThemeManager::PreviewColors(static_cast<InterfaceTheme>(m_page.m_acceptedThemeIndex),
            palette ? INTERFACE_PALETTE_CLASSIC : CSettingsGeneralPage::PaletteForRow(row), palette, colors);
    }
    bool IsDark(int row) const {
        COLORREF colors[THEME_COLOR_COUNT] = {}; Colors(row, colors);
        const COLORREF color = colors[THEME_COLOR_WINDOW];
        return 299 * GetRValue(color) + 587 * GetGValue(color) + 114 * GetBValue(color) < 128000;
    }
    void FillList() {
        const int group = static_cast<int>(::SendMessageW(m_group, CB_GETCURSEL, 0, 0));
        ::SendMessageW(m_list, LB_RESETCONTENT, 0, 0);
        int selected = -1;
        for(int row = 0; row < m_page.m_interfacePalette.GetCount(); ++row) {
            if(!m_page.PaletteItemAvailable(row)) continue;
            const bool custom = row >= INTERFACE_PALETTE_COUNT, dark = IsDark(row);
            if((group == 1 && (custom || dark)) || (group == 2 && (custom || !dark)) || (group == 3 && !custom)) continue;
            const CString label = Label(row);
            const LRESULT index = ::SendMessageW(m_list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.GetString()));
            if(index < 0) continue;
            ::SendMessageW(m_list, LB_SETITEMDATA, index, row);
            if(row == m_row) selected = static_cast<int>(index);
        }
        if(selected < 0 && ::SendMessageW(m_list, LB_GETCOUNT, 0, 0) > 0) selected = 0;
        ::SendMessageW(m_list, LB_SETCURSEL, selected, 0);
        m_row = selected >= 0 ? static_cast<int>(::SendMessageW(m_list, LB_GETITEMDATA, selected, 0)) : -1;
        ::EnableWindow(GetDlgItem(IDOK), selected >= 0);
        ::EnableWindow(m_copy, selected >= 0); ::EnableWindow(m_edit, selected >= 0);
        UpdateSample();
    }
    void UpdateSample() {
        CString caption = Label(m_row);
        if(m_row >= 0) {
            caption += L" — ";
            caption += IsDark(m_row) ? FbeLoadRuntimeStringByKey(L"fbe.settings.palette.chooser_dark", L"Dark") : FbeLoadRuntimeStringByKey(L"fbe.settings.palette.chooser_light", L"Light");
        }
        ::SetWindowTextW(m_caption, caption);
        ::InvalidateRect(m_sample, NULL, TRUE);
    }
    bool StageSelection() {
        if(m_row < 0 || m_row >= m_page.m_interfacePalette.GetCount()) return false;
        if(m_row == m_page.m_acceptedPaletteIndex) return true;
        const int previous = m_page.m_acceptedPaletteIndex;
        m_page.m_interfacePalette.SetCurSel(m_row);
        BOOL handled = FALSE; m_page.OnInterfacePaletteChanged(CBN_SELCHANGE, IDC_INTERFACE_PALETTE, m_page.m_interfacePalette, handled);
        if(m_page.m_acceptedPaletteIndex == m_row) return true;
        m_page.m_interfacePalette.SetCurSel(previous); return false;
    }
    static void Fill(HDC dc, RECT rect, COLORREF color) {
        HBRUSH brush = ::CreateSolidBrush(color); if(brush) { ::FillRect(dc, &rect, brush); ::DeleteObject(brush); }
    }
    void DrawSample(const DRAWITEMSTRUCT& item) {
        COLORREF colors[THEME_COLOR_COUNT] = {}; Colors(m_row, colors);
        RECT r = item.rcItem; Fill(item.hDC, r, colors[THEME_COLOR_WINDOW]);
        const int gap = Scale(9), line = Scale(27);
        RECT bar = {r.left, r.top, r.right, r.top + line}; Fill(item.hDC, bar, colors[THEME_COLOR_CONTROL]);
        ::SetBkMode(item.hDC, TRANSPARENT); ::SetTextColor(item.hDC, colors[THEME_COLOR_TEXT]);
        RECT text = bar; text.left += gap; ::DrawTextW(item.hDC, L"FBE Next", -1, &text, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        RECT field = {r.left + gap, bar.bottom + gap, r.right - gap, bar.bottom + gap + line};
        Fill(item.hDC, field, colors[THEME_COLOR_CONTROL]);
        text = field; text.left += gap; ::DrawTextW(item.hDC, Label(m_row), -1, &text, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        RECT selection = {field.left, field.bottom + gap, field.right, field.bottom + gap + line};
        Fill(item.hDC, selection, colors[THEME_COLOR_SELECTION_BACKGROUND]); ::SetTextColor(item.hDC, colors[THEME_COLOR_SELECTION_TEXT]);
        text = selection; text.left += gap; ::DrawTextW(item.hDC, FbeLoadRuntimeStringByKey(L"fbe.settings.palette.chooser_selected", L"Selected item"), -1, &text, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        ::SetTextColor(item.hDC, colors[THEME_COLOR_DISABLED_TEXT]); text.top = selection.bottom + gap; text.bottom = text.top + line;
        ::DrawTextW(item.hDC, FbeLoadRuntimeStringByKey(L"fbe.settings.palette.chooser_disabled", L"Inactive text"), -1, &text, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        ::FrameRect(item.hDC, &r, reinterpret_cast<HBRUSH>(::GetStockObject(GRAY_BRUSH)));
    }
public:
    static constexpr INT_PTR EditResult = 1001;
    explicit CPaletteChooserDialog(CSettingsGeneralPage& page) : m_page(page), m_row(page.m_acceptedPaletteIndex) {}
    enum { IDD = IDD_SETTINGS_PALETTE_MANAGER };
    BEGIN_MSG_MAP(CPaletteChooserDialog)
        MESSAGE_HANDLER(WM_INITDIALOG, OnInit)
        MESSAGE_HANDLER(WM_DRAWITEM, OnDraw)
        MESSAGE_HANDLER(WM_TIMER, OnTimer)
        COMMAND_HANDLER(kGroup, CBN_SELCHANGE, OnGroup)
        COMMAND_HANDLER(kList, LBN_SELCHANGE, OnSelection)
        COMMAND_HANDLER(kList, LBN_DBLCLK, OnApply)
        COMMAND_HANDLER(kEdit, BN_CLICKED, OnEdit)
        COMMAND_HANDLER(kCopy, BN_CLICKED, OnCopy)
        COMMAND_HANDLER(IDOK, BN_CLICKED, OnApply)
        COMMAND_HANDLER(IDCANCEL, BN_CLICKED, OnCancel)
        MESSAGE_HANDLER(WM_CLOSE, OnClose)
    END_MSG_MAP()
    LRESULT OnInit(UINT, WPARAM, LPARAM, BOOL&) {
        ::SetPropW(m_hWnd, L"FBE_SKIP_SYSTEM_DIALOG_LOCALIZATION", reinterpret_cast<HANDLE>(1));
        m_page.m_paletteManager = m_hWnd;
        for(HWND child = ::GetWindow(m_hWnd, GW_CHILD); child; child = ::GetWindow(child, GW_HWNDNEXT)) ::ShowWindow(child, SW_HIDE);
        SetWindowText(FbeLoadRuntimeStringByKey(L"fbe.settings.palette.manage", L"Manage colour schemes"));
        const int gap = Scale(12), line = Scale(30);
        MONITORINFO monitor = { sizeof(monitor) };
        ::GetMonitorInfoW(::MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST), &monitor);
        const int width = min(Scale(760), max(1, static_cast<int>(monitor.rcWork.right - monitor.rcWork.left) - Scale(24)));
        const int height = min(Scale(480), max(1, static_cast<int>(monitor.rcWork.bottom - monitor.rcWork.top) - Scale(64)));
        const int left = min(Scale(300), (width - 3 * gap) / 2);
        RECT window = {0, 0, width, height}; ::AdjustWindowRectEx(&window, static_cast<DWORD>(GetWindowLong(GWL_STYLE)), FALSE, static_cast<DWORD>(GetWindowLong(GWL_EXSTYLE)));
        SetWindowPos(NULL, 0, 0, window.right-window.left, window.bottom-window.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        const HINSTANCE instance = _Module.GetModuleInstance(); HFONT font = reinterpret_cast<HFONT>(SendMessage(WM_GETFONT));
        auto create = [&](LPCWSTR type, LPCWSTR text, DWORD style, int id, int x, int y, int w, int h) -> HWND {
            HWND control = ::CreateWindowExW(0, type, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h, m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance, NULL);
            if(control) ::SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE); return control;
        };
        m_group = create(WC_COMBOBOXW, L"", WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, kGroup, gap, gap, left, Scale(180));
        CString groups = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.chooser_groups", L"All schemes|Light|Dark|User schemes");
        int position = 0; for(int i = 0; i < 4; ++i) { CString label = groups.Tokenize(L"|", position); ::SendMessageW(m_group, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.GetString())); }
        ::SendMessageW(m_group, CB_SETCURSEL, 0, 0);
        m_list = create(L"LISTBOX", L"", WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | WS_BORDER, kList, gap, gap * 2 + line, left, height - line * 3 - gap * 4);
        ::SendMessageW(m_list, LB_SETITEMHEIGHT, 0, Scale(34));
        const int right = left + gap * 2, rightWidth = width - right - gap;
        m_caption = create(L"STATIC", L"", SS_OWNERDRAW, kCaption, right, gap, rightWidth, line);
        const int sampleTop = gap * 2 + line;
        const int sampleHeight = max(1, min(Scale(210), height - sampleTop - 3 * line - 4 * gap));
        m_sample = create(L"STATIC", L"", SS_OWNERDRAW, kSample, right, sampleTop, rightWidth, sampleHeight);
        const int copyTop = sampleTop + sampleHeight + gap;
        m_copy = create(L"BUTTON", FbeLoadRuntimeStringByKey(L"fbe.settings.palette.chooser_copy", L"Create based on this scheme"), WS_TABSTOP | BS_PUSHBUTTON, kCopy, right, copyTop, rightWidth, line);
        m_edit = create(L"BUTTON", FbeLoadRuntimeStringByKey(L"fbe.settings.palette.chooser_edit", L"Edit..."), WS_TABSTOP | BS_PUSHBUTTON, kEdit, right, copyTop + line + gap, rightWidth, line);
        const int noteTop = copyTop + 2 * line + 2 * gap;
        m_note = create(L"STATIC", FbeLoadRuntimeStringByKey(L"fbe.settings.palette.chooser_auto_note", L"Windows mode applies to Classic; other schemes define their own light or dark appearance."), SS_OWNERDRAW, kNote,
            right, noteTop, rightWidth, max(1, height - line - 2 * gap - noteTop));
        SetDlgItemText(IDOK, FbeLoadRuntimeStringByKey(L"fbe.settings.palette.chooser_apply", L"Apply"));
        SetDlgItemText(IDCANCEL, FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_tools_settings.cancel", L"Cancel"));
        ::SetWindowPos(GetDlgItem(IDOK), NULL, width - Scale(210), height - line - gap, Scale(96), line, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        ::SetWindowPos(GetDlgItem(IDCANCEL), NULL, width - Scale(108), height - line - gap, Scale(96), line, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        ModifyStyle(WS_THICKFRAME | WS_MAXIMIZEBOX, 0); ThemeManager::ApplyToWindow(m_hWnd); FillList(); CenterWindow(GetParent());
        if(RuntimeTests::IsScenario(L"custom-palette-manage") && ::GetPropW(m_page.m_hWnd, L"FBE.PaletteChooserTest")) SetTimer(0x5043, 1);
        return TRUE;
    }
    LRESULT OnTimer(UINT, WPARAM timer, LPARAM, BOOL&) {
        if(timer != 0x5043) return 0;
        KillTimer(0x5043);
        const ULONG_PTR mode = reinterpret_cast<ULONG_PTR>(::GetPropW(m_page.m_hWnd, L"FBE.PaletteChooserTest"));
        const int initial = m_page.m_acceptedPaletteIndex;
        bool passed = m_row == initial && ::SendMessageW(m_list, LB_GETCURSEL, 0, 0) >= 0;
        wchar_t capturePath[MAX_PATH] = {};
        const DWORD length = ::GetEnvironmentVariableW(L"FBE_NEXT_PALETTE_CHOOSER_CAPTURE", capturePath, _countof(capturePath));
        if(length > 0 && length < _countof(capturePath)) {
            ::RedrawWindow(m_hWnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
            RECT frame = {}; ::GetWindowRect(m_hWnd, &frame); CImage image;
            bool captured = image.Create(frame.right-frame.left, frame.bottom-frame.top, 32) != FALSE;
            HDC dc = captured ? image.GetDC() : NULL; captured = dc && ::PrintWindow(m_hWnd, dc, 0);
            if(dc) image.ReleaseDC();
            passed = captured && SUCCEEDED(image.Save(capturePath)) && passed;
        }
        ::SendMessageW(m_group, CB_SETCURSEL, 1, 0); FillList();
        passed = ::SendMessageW(m_list, LB_GETCOUNT, 0, 0) > 0 && m_row >= 0 && !IsDark(m_row) && passed;
        ::SendMessageW(m_group, CB_SETCURSEL, 2, 0); FillList();
        if(::SendMessageW(m_list, LB_GETCOUNT, 0, 0) > 0) passed = m_row >= 0 && IsDark(m_row) && passed;
        passed = m_page.m_acceptedPaletteIndex == initial && passed;
        if(mode == 2 && m_row >= 0) passed = StageSelection() && m_page.m_acceptedPaletteIndex == m_row && passed;
        ::SetPropW(m_page.m_hWnd, L"FBE.PaletteChooserResult", reinterpret_cast<HANDLE>(passed ? 1 : 2));
        EndDialog(mode == 2 ? IDOK : IDCANCEL);
        return 0;
    }
    LRESULT OnGroup(WORD, WORD, HWND, BOOL&) { FillList(); return 0; }
    LRESULT OnSelection(WORD, WORD, HWND, BOOL&) {
        const LRESULT index = ::SendMessageW(m_list, LB_GETCURSEL, 0, 0);
        if(index >= 0) { m_row = static_cast<int>(::SendMessageW(m_list, LB_GETITEMDATA, index, 0)); UpdateSample(); }
        return 0;
    }
    LRESULT OnDraw(UINT, WPARAM id, LPARAM parameter, BOOL& handled) {
        const auto* item = reinterpret_cast<const DRAWITEMSTRUCT*>(parameter);
        if(!item) return 0;
        if(id == kSample) { DrawSample(*item); return TRUE; }
        if(id == kCaption || id == kNote) {
            const COLORREF background = ThemeManager::Color(THEME_COLOR_WINDOW);
            Fill(item->hDC, item->rcItem, background);
            const HWND control = id == kCaption ? m_caption : m_note;
            CString text; const int length = ::GetWindowTextLengthW(control);
            if(length > 0) { ::GetWindowTextW(control, text.GetBuffer(length + 1), length + 1); text.ReleaseBuffer(); }
            RECT bounds = item->rcItem; ::SetBkMode(item->hDC, TRANSPARENT); ::SetTextColor(item->hDC, PalettePreviewContrast::ReadableInk(background));
            ::DrawTextW(item->hDC, text, -1, &bounds, (id == kCaption ? DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS : DT_WORDBREAK | DT_END_ELLIPSIS) | DT_NOPREFIX);
            return TRUE;
        }
        if(id != kList) { handled = FALSE; return 0; }
        if(item->itemID == static_cast<UINT>(-1)) return TRUE;
        const int row = static_cast<int>(item->itemData); const bool selected = (item->itemState & ODS_SELECTED) != 0;
        const COLORREF background = ThemeManager::Color(selected ? THEME_COLOR_SELECTION_BACKGROUND : THEME_COLOR_WINDOW);
        Fill(item->hDC, item->rcItem, background);
        COLORREF colors[THEME_COLOR_COUNT] = {}; Colors(row, colors);
        RECT swatch = item->rcItem; ::InflateRect(&swatch, -Scale(4), -Scale(5)); swatch.right = swatch.left + Scale(42);
        Fill(item->hDC, swatch, colors[THEME_COLOR_WINDOW]); RECT control = swatch; control.left += Scale(14); Fill(item->hDC, control, colors[THEME_COLOR_CONTROL]);
        RECT accent = swatch; accent.left = accent.right - Scale(10); Fill(item->hDC, accent, colors[THEME_COLOR_ACCENT]);
        ::FrameRect(item->hDC, &swatch, reinterpret_cast<HBRUSH>(::GetStockObject(GRAY_BRUSH)));
        RECT text = item->rcItem; text.left = swatch.right + Scale(8); ::SetBkMode(item->hDC, TRANSPARENT);
        ::SetTextColor(item->hDC, PalettePreviewContrast::ReadableInk(background));
        ::DrawTextW(item->hDC, Label(row), -1, &text, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        if(item->itemState & ODS_FOCUS) ::DrawFocusRect(item->hDC, &item->rcItem); return TRUE;
    }
    LRESULT OnApply(WORD, WORD, HWND, BOOL&) { if(StageSelection()) EndDialog(IDOK); return 0; }
    LRESULT OnEdit(WORD, WORD, HWND, BOOL&) {
        if(!StageSelection()) return 0;
        if(m_row < INTERFACE_PALETTE_COUNT) {
            const CString message = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.chooser_copy_prompt", L"Built-in schemes cannot be edited. Create a copy?");
            if(MessageBox(message, FbeLoadRuntimeStringByKey(L"fbe.settings.palette.manage", L"Manage colour schemes"), MB_YESNO | MB_ICONQUESTION) != IDYES) return 0;
            return CopyAndEdit();
        }
        EndDialog(EditResult); return 0;
    }
    LRESULT CopyAndEdit() {
        const int previous = m_page.m_acceptedPaletteIndex; BOOL handled = FALSE;
        m_page.OnCopyPalette(BN_CLICKED, IDC_INTERFACE_PALETTE_COPY, m_copy, handled);
        if(m_page.m_acceptedPaletteIndex != previous && m_page.m_acceptedPaletteIndex >= INTERFACE_PALETTE_COUNT) EndDialog(EditResult);
        return 0;
    }
    LRESULT OnCopy(WORD, WORD, HWND, BOOL&) { if(StageSelection()) return CopyAndEdit(); return 0; }
    LRESULT OnCancel(WORD, WORD, HWND, BOOL&) { EndDialog(IDCANCEL); return 0; }
    LRESULT OnClose(UINT, WPARAM, LPARAM, BOOL&) { EndDialog(IDCANCEL); return 0; }
};

INT_PTR CSettingsGeneralPage::ShowPaletteManagement()
{
    INT_PTR result = IDCANCEL;
    const auto prepareEditor = [this]() {
        if(!m_editorPage || !m_sourcePage)
            ::SendMessageW(::GetParent(m_hWnd), WM_FBE_PREPARE_THEME_DESIGNER, reinterpret_cast<WPARAM>(m_hWnd), 0);
    };
    // The existing editor-specific harness exercises its own dialog directly.
    const auto testMode = reinterpret_cast<UINT_PTR>(::GetPropW(m_hWnd, L"FBE.PaletteManagerTest"));
    if(testMode && RuntimeTests::IsScenario(L"custom-palette-manage")) {
        prepareEditor();
        TraceThemeDesignerTest(testMode, "open");
        CPaletteManagerDialog dialog(*this);
        result = dialog.DoModal(m_hWnd);
        TraceThemeDesignerTest(testMode, "closed");
    } else {
        CPaletteChooserDialog chooser(*this);
        result = chooser.DoModal(m_hWnd);
        if(result == CPaletteChooserDialog::EditResult) {
            prepareEditor();
            CPaletteManagerDialog editor(*this);
            result = editor.DoModal(m_hWnd);
        }
    }
    return result;
}

LRESULT CSettingsGeneralPage::OnCopyPalette(WORD, WORD, HWND, BOOL&)
{
	CPaletteCopyDialog dialog(*this);
	dialog.DoModal(m_paletteManager ? m_paletteManager : m_hWnd);
	return 0;
}
