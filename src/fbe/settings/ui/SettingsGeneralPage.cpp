#include "stdafx.h"
#include "../../testing/RuntimeTestScenarioMode.h"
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
const InterfacePalette kPaletteRows[] = {
	INTERFACE_PALETTE_CLASSIC,
	INTERFACE_PALETTE_SEPIA, INTERFACE_PALETTE_CATPPUCCIN_LATTE, INTERFACE_PALETTE_SOLARIZED_LIGHT, INTERFACE_PALETTE_EVERFOREST_LIGHT, INTERFACE_PALETTE_TURQUOISE_LIGHT,
	INTERFACE_PALETTE_GRAPHITE, INTERFACE_PALETTE_NAVY, INTERFACE_PALETTE_CATPPUCCIN_MOCHA, INTERFACE_PALETTE_SOLARIZED_DARK,
	INTERFACE_PALETTE_EVERFOREST_DARK, INTERFACE_PALETTE_ROSE_PINE_MOON, INTERFACE_PALETTE_DRACULA,
	INTERFACE_PALETTE_CATPPUCCIN_FRAPPE, INTERFACE_PALETTE_CATPPUCCIN_MACCHIATO, INTERFACE_PALETTE_FOREST, INTERFACE_PALETTE_PLUM,
	INTERFACE_PALETTE_TOKYO_NIGHT, INTERFACE_PALETTE_TOKYO_NIGHT_STORM, INTERFACE_PALETTE_NORD,
	INTERFACE_PALETTE_HIGH_CONTRAST_LIGHT, INTERFACE_PALETTE_HIGH_CONTRAST_DARK
};
static_assert(_countof(kPaletteRows) == INTERFACE_PALETTE_COUNT, "Every built-in palette must be listed");
BOOL CALLBACK FindPreviewMenuBar(HWND window, LPARAM parameter)
{
	wchar_t className[32] = {};
	if(!::GetClassNameW(window, className, _countof(className)) || _wcsicmp(className, TOOLBARCLASSNAMEW) != 0) return TRUE;
	const HMENU menu = reinterpret_cast<HMENU>(::SendMessageW(window, CBRM_GETMENU, 0, 0));
	if(!::IsMenu(menu)) return TRUE;
	*reinterpret_cast<HMENU*>(parameter) = menu;
	return FALSE;
}

struct InterfaceLanguageChoice
{
	DWORD languageId;
	UINT stringId;
	LPCWSTR localeName;
};

const InterfaceLanguageChoice kInterfaceLanguages[] = {
	{ FBE_INTERFACE_LANGUAGE_AUTO, IDS_LANG_SYSTEM_DEFAULT, NULL },
	{ FBE_INTERFACE_LANGUAGE_ENGLISH, IDS_LANG_ENGLISH, L"en-US" },
	{ FBE_INTERFACE_LANGUAGE_RUSSIAN, IDS_LANG_RUSSIAN, L"ru-RU" },
	{ FBE_INTERFACE_LANGUAGE_UKRAINIAN, IDS_LANG_UKRAINIAN, L"uk-UA" },
	{ FBE_INTERFACE_LANGUAGE_GERMAN, IDS_LANG_GERMAN, L"de-DE" },
	{ FBE_INTERFACE_LANGUAGE_FRENCH, IDS_LANG_FRENCH, L"fr-FR" },
	{ FBE_INTERFACE_LANGUAGE_SPANISH, IDS_LANG_SPANISH, L"es-ES" },
	{ FBE_INTERFACE_LANGUAGE_ITALIAN, IDS_LANG_ITALIAN, L"it-IT" },
	{ FBE_INTERFACE_LANGUAGE_POLISH, IDS_LANG_POLISH, L"pl-PL" },
	{ FBE_INTERFACE_LANGUAGE_PORTUGUESE, IDS_LANG_PORTUGUESE, L"pt-PT" },
	{ FBE_INTERFACE_LANGUAGE_DUTCH, IDS_LANG_DUTCH, L"nl-NL" },
	{ FBE_INTERFACE_LANGUAGE_CZECH, IDS_LANG_CZECH, L"cs-CZ" },
	{ FBE_INTERFACE_LANGUAGE_BULGARIAN, IDS_LANG_BULGARIAN, L"bg-BG" },
};

void SetText(HWND window, int controlId, LPCWSTR key, LPCWSTR fallback)
{
	::SetDlgItemText(window, controlId, FbeLoadRuntimeStringByKey(key, fallback));
}
const wchar_t* PaletteId(int index)
{
	return ThemeManager::NamedPaletteId(static_cast<InterfacePalette>(index));
}

bool ChooseThemeColor(HWND owner, COLORREF& color)
{
	static COLORREF customColors[16] = {};
	CHOOSECOLORW chooser = {sizeof(chooser)};
	chooser.hwndOwner = owner;
	chooser.rgbResult = color;
	chooser.lpCustColors = customColors;
	chooser.Flags = CC_RGBINIT | CC_FULLOPEN;
	if(!::ChooseColorW(&chooser)) return false;
	color = chooser.rgbResult;
	return true;
}
}

InterfacePalette CSettingsGeneralPage::PaletteForRow(int row)
{
	return row >= 0 && row < INTERFACE_PALETTE_COUNT ? kPaletteRows[row] : INTERFACE_PALETTE_CLASSIC;
}
int CSettingsGeneralPage::RowForPalette(InterfacePalette palette)
{
	for(int row = 0; row < INTERFACE_PALETTE_COUNT; ++row) if(kPaletteRows[row] == palette) return row;
	return 0;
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
    std::array<HWND, 4> m_labels = {};
    std::array<HWND, 3> m_samples = {};
    std::array<HFONT, 3> m_fonts = {};
    std::array<int, 2> m_missing = {CB_ERR, CB_ERR};
    std::array<CComboBox, 2> m_families;
    CComboBox m_size;
    CStatic m_system, m_note;
    bool m_loadedFamilies = false;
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
    enum { BodyId = 0x7e55, XmlId = 0x7e56, SizeId = 0x7e57 };

    ~CDesignerFontPanel()
    {
        for(HFONT font : m_fonts) if(font) ::DeleteObject(font);
    }

    void Create(HWND owner, HFONT font)
    {
        const auto control = [&](LPCWSTR type, const CString& caption, DWORD style, int id = 0) {
            HWND child = ::CreateWindowExW(0, type, caption, WS_CHILD | style, 0, 0, 1, 1, owner,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), _Module.GetModuleInstance(), NULL);
            ::SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
            return child;
        };
        m_labels[0] = control(L"STATIC", FbeLoadRuntimeStringByKey(L"fbe.settings.palette.font_interface", L"Interface font"), SS_LEFT);
        m_labels[1] = control(L"STATIC", FbeLoadRuntimeStringByKey(L"fbe.settings.palette.body_group", L"Book body"), SS_LEFT);
        m_labels[2] = control(L"STATIC", FbeLoadRuntimeStringByKey(L"fbe.settings.palette.xml_group", L"XML source"), SS_LEFT);
        m_labels[3] = control(L"STATIC", FbeLoadRuntimeStringByKey(L"fbe.settings.palette.font_shared_size", L"Editor size (pt)"), SS_LEFT);
        m_system = control(L"STATIC", FbeLoadRuntimeStringByKey(L"fbe.settings.palette.font_system", L"System"), SS_LEFT);
        const DWORD comboStyle = CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL;
        m_families[BodyFamily] = control(WC_COMBOBOXW, L"", comboStyle, BodyId);
        m_families[XmlFamily] = control(WC_COMBOBOXW, L"", comboStyle, XmlId);
        m_size = control(WC_COMBOBOXW, L"", comboStyle, SizeId);
        m_size.AddString(FbeLoadRuntimeStringByKey(L"fbe.settings.palette.font_inherit", L"Inherit editor setting"));
        for(int size = 6; size <= 72; ++size) {
            CString label; label.Format(L"%d", size);
            if(size == DEFAULT_EDITOR_FONT_SIZE)
                label = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.font_default", L"Default") + L" (" + label + L")";
            m_size.AddString(label);
        }
        for(HWND& sample : m_samples)
            sample = control(L"STATIC", L"АБВ абв 0123 &<>\nABC abc 4567 #@!", SS_LEFT | SS_NOPREFIX);
        m_note = control(L"STATIC", L"", SS_LEFT);
    }

    void Show(bool show)
    {
        const int command = show ? SW_SHOWNA : SW_HIDE;
        for(HWND control : m_labels) ::ShowWindow(control, command);
        for(HWND control : m_samples) ::ShowWindow(control, command);
        for(auto& combo : m_families) combo.ShowWindow(command);
        m_size.ShowWindow(command);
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
        for(size_t family = 0; family < m_families.size(); ++family) {
            place(m_labels[family + 1], y, line); y += line;
            place(m_families[family], y, 8 * line); y += line;
            place(m_samples[family + 1], y, 2 * line + gap); y += 2 * (line + gap);
        }
        place(m_labels[3], y, line); y += line;
        place(m_size, y, 8 * line); y += line + gap;
        place(m_note, y, 3 * line);
        return y + 3 * line;
    }

    void Update(const ComplexThemes::Fonts* fonts, bool editable, const CString& bodyFace, const CString& xmlFace,
        int size, HFONT interfaceFont, UINT dpi)
    {
        if(!m_loadedFamilies) {
            for(auto& combo : m_families) AddFamilyChoices(combo);
            m_loadedFamilies = true;
        }
        SelectFamily(BodyFamily, fonts ? fonts->bodyFamily : std::nullopt);
        SelectFamily(XmlFamily, fonts ? fonts->xmlFamily : std::nullopt);
        m_size.SetCurSel(fonts && fonts->bodySize ? *fonts->bodySize - 5 : 0);
        for(auto& combo : m_families) combo.EnableWindow(editable);
        m_size.EnableWindow(editable);
        if(interfaceFont) ::SendMessageW(m_samples[0], WM_SETFONT, reinterpret_cast<WPARAM>(interfaceFont), TRUE);
        SetSample(1, m_missing[BodyFamily] == CB_ERR ? bodyFace : CString(DEFAULT_FONT), size, dpi);
        SetSample(2, m_missing[XmlFamily] == CB_ERR ? xmlFace : CString(DEFAULT_SRCFONT), size, dpi);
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
        const int row = m_size.GetCurSel();
        if(row > 0) fonts.bodySize = row + 5;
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
    static constexpr int kDescriptionLayoutChoiceId = 0x7e55;
    enum InspectorTab { ColoursTab, FontsTab, CodeTab };
    enum PreviewView { MainWindow, ControlStates, StatusMessages, AllColours, BasicColours, Dialogs, Description, Search, Body, Xml, PreviewViewCount };
    static constexpr int kRoleRowHeight = 22;
    static constexpr int kWidePreviewWidth = 410;
    using PreviewPart = PalettePreviewClip::Part;

    static COLORREF ReadableInk(COLORREF background)
    {
        return PalettePreviewContrast::ReadableInk(background);
    }

    bool VerifyPreviewFrameClipping() const
    {
        HDC dc = ::CreateCompatibleDC(NULL); if(!dc) return false;
        HFONT font = reinterpret_cast<HFONT>(::SendMessageW(m_resetChanges, WM_GETFONT, 0, 0));
        HGDIOBJ oldFont = font ? ::SelectObject(dc, font) : NULL;
        const RECT client = {0, 0, 800, 400}; bool valid = true;
        for(int mode : {MainWindow, ControlStates, StatusMessages, BasicColours, Dialogs, Description, Search}) {
            const auto parts = PreviewParts(client.right, client.bottom, mode);
            for(int index = 0; index < static_cast<int>(parts.size()); ++index) {
                const int saved = ::SaveDC(dc); if(!saved) { valid = false; break; }
                PalettePreviewClip::Apply(dc, client, parts, index);
                for(int next = index + 1; next < static_cast<int>(parts.size()); ++next)
                    if(::RectVisible(dc, &parts[next].rect)) valid = false;
                if(*parts[index].text) {
                    const RECT text = PalettePreviewClip::TextBounds(dc, parts[index]);
                    if(::RectVisible(dc, &text)) valid = false;
                }
                if(::PtVisible(dc, -1, 0) || ::PtVisible(dc, client.right, client.bottom - 1)) valid = false;
                ::RestoreDC(dc, saved);
            }
        }
        if(oldFont) ::SelectObject(dc, oldFont); ::DeleteDC(dc); return valid;
    }

    std::vector<PreviewPart> PreviewParts(int width, int height, int mode = 0) const
    {
        const ThemeDesignerSampleParts::Canvas rect{width, height};
        if(mode == Description) return ThemeDesignerSampleParts::Description(rect, UsesClassicDescription());
        if(mode == Search) return ThemeDesignerSampleParts::Search(rect);
        if(mode == Body || mode == Xml) return {};
        if(mode == Dialogs) return {
            {rect(0,0,1000,600), THEME_COLOR_WINDOW, L"", THEME_COLOR_WINDOW},
            {rect(22,18,978,582), THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER},
            {rect(26,22,974,578), THEME_COLOR_WINDOW, L"", THEME_COLOR_WINDOW},
            {rect(26,22,974,88), THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL},
            {rect(44,30,960,78), THEME_COLOR_TEXT, L"Find", THEME_COLOR_CONTROL, L"fbe.dialog.idd_find.caption"},
            {rect(50,108,950,156), THEME_COLOR_TEXT, L"Find what", THEME_COLOR_WINDOW, L"fbe.dialog.idd_find.find_what"},
            {rect(50,165,950,228), THEME_COLOR_FOCUS, L"", THEME_COLOR_FOCUS},
            {rect(54,169,946,224), THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL},
            {rect(61,173,937,220), THEME_COLOR_TEXT, L"FB2", THEME_COLOR_CONTROL},
            {rect(50,248,492,298), THEME_COLOR_TEXT, L"Match case", THEME_COLOR_WINDOW, L"fbe.dialog.idd_find.match_case"},
            {rect(514,248,950,298), THEME_COLOR_DISABLED_TEXT, L"Whole word", THEME_COLOR_WINDOW, L"fbe.dialog.idd_find.whole_word"},
            {rect(50,315,492,363), THEME_COLOR_TEXT, L"Up", THEME_COLOR_WINDOW, L"fbe.dialog.idd_find.up"},
            {rect(514,315,950,363), THEME_COLOR_TEXT, L"Down", THEME_COLOR_WINDOW, L"fbe.dialog.idd_find.down"},
            {rect(50,382,335,446), THEME_COLOR_ACCENT, L"Information", THEME_COLOR_ACCENT, L"fbe.quality.severity.info"},
            {rect(357,382,642,446), THEME_COLOR_WARNING, L"Warning", THEME_COLOR_WARNING, L"fbe.quality.severity.warning"},
            {rect(664,382,950,446), THEME_COLOR_ERROR, L"Error", THEME_COLOR_ERROR, L"fbe.quality.severity.error"},
            {rect(54,460,946,464), THEME_COLOR_SEPARATOR, L"", THEME_COLOR_SEPARATOR},
            {rect(450,485,682,552), THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER},
            {rect(454,489,678,548), THEME_COLOR_HOVER, L"", THEME_COLOR_HOVER},
            {rect(467,495,671,542), THEME_COLOR_TEXT, L"Find next", THEME_COLOR_HOVER, L"fbe.dialog.idd_find.find_next"},
            {rect(718,485,950,552), THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER},
            {rect(722,489,946,548), THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL},
            {rect(735,495,934,542), THEME_COLOR_TEXT, L"Cancel", THEME_COLOR_CONTROL, L"fbe.dialog.idd_find.cancel"}
        };
        if(mode == BasicColours) {
            std::vector<PreviewPart> parts = {{rect(0,0,1000,600), THEME_COLOR_WINDOW, L"", THEME_COLOR_WINDOW}};
            const int roles[] = {THEME_COLOR_WINDOW, THEME_COLOR_CONTROL, THEME_COLOR_TEXT, THEME_COLOR_ACCENT,
                THEME_COLOR_SELECTION_BACKGROUND, THEME_COLOR_BORDER};
            for(int row = 0; row < static_cast<int>(_countof(roles)); ++row) {
                const int top = 15 + row * 98, bottom = top + 82;
                parts.push_back({rect(20,top,180,bottom), roles[row], L"", roles[row]});
                parts.push_back({rect(210,top,970,bottom), roles[row], L"@role", THEME_COLOR_WINDOW});
            }
            return parts;
        }
        if(mode == 1) return {
            {rect(0,0,1000,600), THEME_COLOR_WINDOW, L"", THEME_COLOR_WINDOW},
            {rect(30,30,970,105), THEME_COLOR_CONTROL, L"Normal", THEME_COLOR_CONTROL},
            {rect(30,125,970,200), THEME_COLOR_HOVER, L"Hover", THEME_COLOR_HOVER},
            {rect(30,220,970,295), THEME_COLOR_PRESSED, L"Pressed", THEME_COLOR_PRESSED},
            {rect(30,315,970,390), THEME_COLOR_FOCUS, L"Focus", THEME_COLOR_FOCUS},
            {rect(30,410,970,485), THEME_COLOR_DISABLED_TEXT, L"Disabled", THEME_COLOR_CONTROL},
            {rect(30,505,970,580), THEME_COLOR_SELECTION_BACKGROUND, L"Selected", THEME_COLOR_SELECTION_BACKGROUND},
            {rect(70,515,930,570), THEME_COLOR_SELECTION_TEXT, L"Selected", THEME_COLOR_SELECTION_BACKGROUND}
        };
        if(mode == 2) return {
            {rect(0,0,1000,600), THEME_COLOR_WINDOW, L"", THEME_COLOR_WINDOW},
            {rect(30,35,970,130), THEME_COLOR_ACCENT, L"Accent", THEME_COLOR_ACCENT},
            {rect(30,150,970,245), THEME_COLOR_ERROR, L"Error", THEME_COLOR_ERROR},
            {rect(30,265,970,360), THEME_COLOR_WARNING, L"Warning", THEME_COLOR_WARNING},
            {rect(30,380,970,475), THEME_COLOR_SUCCESS, L"Success", THEME_COLOR_SUCCESS},
            {rect(30,495,970,575), THEME_COLOR_SECONDARY_TEXT, L"Secondary text", THEME_COLOR_WINDOW}
        };
        return {
            {rect(0,0,1000,600), THEME_COLOR_WINDOW, L"", THEME_COLOR_WINDOW},
            {rect(0,0,1000,65), THEME_COLOR_CONTROL, L"FBE Next", THEME_COLOR_CONTROL},
            {rect(0,68,1000,115), THEME_COLOR_TEXT, L"File   Edit   View   Insert   Scripts", THEME_COLOR_WINDOW},
            {rect(0,118,1000,180), THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL},
            {rect(0,181,1000,186), THEME_COLOR_SEPARATOR, L"", THEME_COLOR_SEPARATOR},
            {rect(0,188,1000,238), THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL},
            {rect(0,239,1000,244), THEME_COLOR_SEPARATOR, L"", THEME_COLOR_SEPARATOR},
            {rect(0,246,300,545), THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER},
            {rect(5,251,294,540), THEME_COLOR_WINDOW, L"", THEME_COLOR_WINDOW},
            {rect(5,251,294,284), THEME_COLOR_CONTROL, L"Scripts", THEME_COLOR_CONTROL},
            {rect(5,284,294,287), THEME_COLOR_SEPARATOR, L"", THEME_COLOR_SEPARATOR},
            {rect(12,287,288,330), THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER},
            {rect(16,291,284,326), THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL},
            {rect(24,294,277,323), THEME_COLOR_SECONDARY_TEXT, L"@find-script", THEME_COLOR_CONTROL},
            {rect(75,336,284,373), THEME_COLOR_SELECTION_BACKGROUND, L"", THEME_COLOR_SELECTION_BACKGROUND},
            {rect(80,339,275,370), THEME_COLOR_SELECTION_TEXT, L"@script0", THEME_COLOR_SELECTION_BACKGROUND},
            {rect(75,375,284,412), THEME_COLOR_HOVER, L"", THEME_COLOR_HOVER},
            {rect(80,378,275,409), THEME_COLOR_TEXT, L"@script1", THEME_COLOR_HOVER},
            {rect(80,417,275,448), THEME_COLOR_TEXT, L"@script2", THEME_COLOR_WINDOW},
            {rect(80,456,275,487), THEME_COLOR_TEXT, L"@script3", THEME_COLOR_WINDOW},
            {rect(320,252,975,294), THEME_COLOR_CONTROL, L"  ID:             \x25BE", THEME_COLOR_CONTROL},
            {rect(320,300,975,340), THEME_COLOR_TEXT, L"Document", THEME_COLOR_WINDOW},
            {rect(320,346,610,388), THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER},
            {rect(324,350,606,384), THEME_COLOR_PRESSED, L"", THEME_COLOR_PRESSED},
            {rect(330,350,420,384), THEME_COLOR_TEXT, L"  OK", THEME_COLOR_PRESSED},
            {rect(630,346,960,388), THEME_COLOR_FOCUS, L"  Focus", THEME_COLOR_FOCUS},
            {rect(320,400,470,440), THEME_COLOR_ACCENT, L"  Accent", THEME_COLOR_ACCENT},
            {rect(485,400,635,440), THEME_COLOR_ERROR, L"  Error", THEME_COLOR_ERROR},
            {rect(650,400,800,440), THEME_COLOR_WARNING, L"  Warning", THEME_COLOR_WARNING},
            {rect(815,400,970,440), THEME_COLOR_SUCCESS, L"  OK", THEME_COLOR_SUCCESS},
            {rect(320,455,610,490), THEME_COLOR_DISABLED_TEXT, L"Disabled", THEME_COLOR_WINDOW},
            {rect(630,450,975,543), THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER},
            {rect(634,454,971,539), THEME_COLOR_WINDOW, L"", THEME_COLOR_WINDOW},
            {rect(634,454,971,482), THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL},
            {rect(641,454,964,482), THEME_COLOR_TEXT, L"Document tree", THEME_COLOR_CONTROL, L"fbe.document_tree.caption"},
            {rect(642,484,965,510), THEME_COLOR_TEXT, L"\x25BE  FictionBook", THEME_COLOR_WINDOW},
            {rect(650,511,966,537), THEME_COLOR_SELECTION_BACKGROUND, L"", THEME_COLOR_SELECTION_BACKGROUND},
            {rect(660,513,960,535), THEME_COLOR_SELECTION_TEXT, L"\x25B8  section", THEME_COLOR_SELECTION_BACKGROUND},
            {rect(0,548,1000,600), THEME_COLOR_CONTROL, L"  FB2                                           UTF-8", THEME_COLOR_CONTROL}
        };
    }

    static RECT PreviewCaptionButton(int width, int height, int index)
    {
        const int titleHeight = MulDiv(height, 65, 600);
        const int buttonWidth = max(10, titleHeight);
        const int right = width - (2 - index) * buttonWidth;
        return { right - buttonWidth, 0, right, titleHeight };
    }

    void LoadPreviewScriptIcons(UINT dpi)
    {
        for(HICON icon : m_previewScriptIcons) ::DestroyIcon(icon);
        m_previewScriptIcons.clear();
        m_previewScriptNames.clear();
        wchar_t path[MAX_PATH] = {};
        if(!::GetModuleFileNameW(NULL, path, _countof(path))) return;
        CString directory(path); const int slash = directory.ReverseFind(L'\\');
        if(slash < 0) return;
        directory = directory.Left(slash + 1) + L"Scripts\\";
        const wchar_t* names[] = { L"01_Регистр.ico", L"02_Примечания.ico", L"03_Комментарии.ico", L"06_Чистка.ico" };
        const int size = UiMetrics::ScaleForDpi(16, dpi);
        for(const wchar_t* name : names) {
            HICON icon = static_cast<HICON>(::LoadImageW(NULL, directory + name, IMAGE_ICON, size, size, LR_LOADFROMFILE));
            if(icon) {
                m_previewScriptIcons.push_back(icon);
                CString label(name); label = label.Mid(3); label = label.Left(label.GetLength() - 4);
                m_previewScriptNames.push_back(label);
            }
        }
    }

    const ComplexThemes::Theme* CurrentComplexTheme() const
    {
        return m_complexIndex >= 0 && m_complexIndex < static_cast<int>(m_page.m_complexThemes.size()) ?
            &m_page.m_complexThemes[m_complexIndex] : nullptr;
    }

    const ComplexThemes::Variant* CurrentComplexVariant() const
    {
        const auto* theme = CurrentComplexTheme();
        if(!theme) return nullptr;
        bool windowsDark = false;
        if(m_complexAppearance == ComplexThemes::Appearance::System) {
            COLORREF colors[THEME_COLOR_COUNT] = {};
            windowsDark = ThemeManager::PreviewColors(INTERFACE_THEME_AUTOMATIC, INTERFACE_PALETTE_CLASSIC, nullptr, colors);
        }
        return ComplexThemes::SelectVariant(*theme, m_complexAppearance, windowsDark);
    }

    ComplexThemes::Variant* EditableComplexVariant() const
    {
        if(!CurrentComplexTheme() || m_complexAppearance == ComplexThemes::Appearance::System) return nullptr;
        auto& theme = m_page.m_complexThemes[m_complexIndex];
        auto& variant = m_complexAppearance == ComplexThemes::Appearance::Dark ? theme.dark : theme.light;
        return variant ? &*variant : nullptr;
    }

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
            (source && variant->fonts->xmlFamily))) available |= Components::Fonts;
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

    TOOLINFOW PreviewTipTool() const
    {
        TOOLINFOW tool = {sizeof(tool)};
        tool.hwnd = m_preview;
        tool.uId = 1;
        tool.uFlags = TTF_TRACK | TTF_ABSOLUTE | TTF_TRANSPARENT;
        return tool;
    }

    void ClearPreviewHover()
    {
        if(m_hoverWindow) ::KillTimer(m_hoverWindow, kPreviewHoverTimer);
        if(m_previewTip && ::IsWindowVisible(m_previewTip)) {
            const auto tool = PreviewTipTool();
            ::SendMessageW(m_previewTip, TTM_TRACKACTIVATE, FALSE, reinterpret_cast<LPARAM>(&tool));
        }
        if(m_hoverWindow == m_preview) InvalidatePreviewPart(m_hoverPart);
        m_hoverWindow = nullptr;
        m_hoverPart = -1;
        m_hoverSourceColor = -1;
    }

    static HBITMAP CreatePreviewSwatch(HDC dc, COLORREF color, int size)
    {
        BITMAPINFO info = {};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = size;
        info.bmiHeader.biHeight = -size;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        void* bits = nullptr;
        HBITMAP bitmap = ::CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, NULL, 0);
        if(!bitmap) return NULL;
        const auto opaquePixel = [](COLORREF value) -> DWORD {
            return 0xff000000UL | (static_cast<DWORD>(GetRValue(value)) << 16) |
                (static_cast<DWORD>(GetGValue(value)) << 8) | GetBValue(value);
        };
        auto* pixel = static_cast<DWORD*>(bits);
        const DWORD border = opaquePixel(ReadableInk(color));
        const DWORD interior = opaquePixel(color);
        for(int y = 0; y < size; ++y) {
            for(int x = 0; x < size; ++x)
                *pixel++ = x == 0 || y == 0 || x == size - 1 || y == size - 1 ? border : interior;
        }
        return bitmap;
    }

    bool ShowPreviewTip(POINT screen, const PreviewPart& part)
    {
        if(!m_previewTip) return false;
        COLORREF colors[THEME_COLOR_COUNT] = {};
        PreviewColors(colors);
        const COLORREF color = PreviewRoleColor(part.role, colors, part.sourceColor);
        const CString origin = RoleOrigin(part.role);
        const CString instructions = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.preview_mouse", L"Left click selects the colour. Right click shows the element colours.");
        m_previewTipText.Format(L"#%02X%02X%02X %s\n%s", GetRValue(color), GetGValue(color), GetBValue(color),
            origin.GetString(), instructions.GetString());

        const UINT dpi = UiMetrics::DpiForWindow(m_preview);
        HICON swatch = NULL;
        HDC dc = ::GetDC(m_preview);
        if(dc) {
            const int size = UiMetrics::ScaleForDpi(16, dpi);
            HBITMAP image = CreatePreviewSwatch(dc, color, size);
            const size_t stride = (static_cast<size_t>(size) + 15) / 16 * 2;
            std::vector<BYTE> opaqueMask(stride * size, 0);
            HBITMAP mask = ::CreateBitmap(size, size, 1, 1, opaqueMask.data());
            if(image && mask) {
                ICONINFO info = {TRUE, 0, 0, mask, image};
                swatch = ::CreateIconIndirect(&info);
            }
            if(mask) ::DeleteObject(mask);
            if(image) ::DeleteObject(image);
            ::ReleaseDC(m_preview, dc);
        }
        const CString label = RoleLabel(part.role);
        const auto titleSet = ::SendMessageW(m_previewTip, TTM_SETTITLEW, reinterpret_cast<WPARAM>(swatch), reinterpret_cast<LPARAM>(label.GetString()));
        const bool hasSwatch = swatch && titleSet != FALSE;
        if(swatch) ::DestroyIcon(swatch);
        ::SendMessageW(m_previewTip, TTM_SETMAXTIPWIDTH, 0, UiMetrics::ScaleForDpi(350, dpi));
        auto tool = PreviewTipTool();
        tool.lpszText = const_cast<LPWSTR>(m_previewTipText.GetString());
        ::SendMessageW(m_previewTip, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&tool));
        const int offsetX = UiMetrics::ScaleForDpi(12, dpi), offsetY = UiMetrics::ScaleForDpi(20, dpi);
        MONITORINFO monitor = {sizeof(monitor)};
        const bool hasWorkArea = ::GetMonitorInfoW(::MonitorFromPoint(screen, MONITOR_DEFAULTTONEAREST), &monitor) != FALSE;
        const auto fit = [&](int width, int height) -> POINT {
            POINT fitted = {screen.x + offsetX, screen.y + offsetY};
            if(!hasWorkArea) return fitted;
            const auto& work = monitor.rcWork;
            if(fitted.x + width > work.right) fitted.x = screen.x - offsetX - width;
            if(fitted.y + height > work.bottom) fitted.y = screen.y - offsetY - height;
            fitted.x = max(work.left, min(fitted.x, work.right - width));
            fitted.y = max(work.top, min(fitted.y, work.bottom - height));
            return fitted;
        };
        const auto size = ::SendMessageW(m_previewTip, TTM_GETBUBBLESIZE, 0, reinterpret_cast<LPARAM>(&tool));
        POINT position = fit(LOWORD(size), HIWORD(size));
        ::SendMessageW(m_previewTip, TTM_TRACKPOSITION, 0, MAKELPARAM(position.x, position.y));
        ::SendMessageW(m_previewTip, TTM_TRACKACTIVATE, TRUE, reinterpret_cast<LPARAM>(&tool));
        RECT actual = {};
        if(hasWorkArea && ::GetWindowRect(m_previewTip, &actual)) {
            position = fit(actual.right - actual.left, actual.bottom - actual.top);
            if(position.x != actual.left || position.y != actual.top)
                ::SetWindowPos(m_previewTip, nullptr, position.x, position.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return hasSwatch;
    }

    static std::vector<int> PreviewElementRoles(const std::vector<PreviewPart>& parts, int hit)
    {
        const PreviewPart& part = parts[hit];
        std::vector<int> roles = {part.role};
        const auto add = [&](int role) {
            if(std::find(roles.begin(), roles.end(), role) == roles.end()) roles.push_back(role);
        };
        add(part.background);
        int surface = hit;
        if(part.role != part.background) {
            for(int i = hit - 1; i >= 0; --i) {
                RECT overlap = {};
                if(parts[i].role == part.background && ::IntersectRect(&overlap, &part.rect, &parts[i].rect) &&
                    ::EqualRect(&overlap, &part.rect)) {
                    surface = i;
                    break;
                }
            }
        }
        // Match foreground samples that are painted inside the same surface.
        // The entire window is itself a sample and must not collect distinct controls.
        if(surface != 0) {
            const PreviewPart& element = parts[surface];
            for(int i = surface + 1; i < static_cast<int>(parts.size()); ++i) {
                RECT overlap = {};
                if(parts[i].surface == PalettePreviewClip::Surface::Palette &&
                    parts[i].role != parts[i].background && parts[i].background == element.role &&
                    ::IntersectRect(&overlap, &element.rect, &parts[i].rect) && ::EqualRect(&overlap, &parts[i].rect))
                    add(parts[i].role);
            }
        }
        return roles;
    }

    void ShowPreviewRoleMenu(POINT screen, HWND surface = nullptr)
    {
        if(!surface) surface = m_preview;
        POINT point = screen;
        ::ScreenToClient(surface, &point);
        const auto parts = PartsAtPoint(surface, point);
        const int hit = PreviewHitTest(point, parts);
        if(hit < 0) return;
        const HMENU menu = ::CreatePopupMenu();
        if(!menu) return;
        COLORREF colors[THEME_COLOR_COUNT] = {};
        PreviewColors(colors);
        HDC dc = ::GetDC(m_preview);
        const int size = UiMetrics::ScaleForDpi(14, UiMetrics::DpiForWindow(m_preview));
        std::vector<HBITMAP> swatches;
        auto roles = PreviewElementRoles(parts, hit);
        if(surface != m_preview && CurrentComplexTheme() && !ThemeManager::IsHighContrast()) {
            const auto& editor = m_xmlSample.Editor();
            const auto position = editor.Send(SCI_CHARPOSITIONFROMPOINTCLOSE, point.x, point.y);
            for(const auto color : XmlIndicatorColors(editor, position)) {
                const int role = XmlInspectorRole(color);
                if(std::find(roles.begin(), roles.end(), role) == roles.end()) roles.push_back(role);
            }
        }
        for(int role : roles) {
            CString label = RoleLabel(role);
            label.Replace(L"&", L"&&");
            MENUITEMINFOW item = {sizeof(item)};
            item.fMask = MIIM_ID | MIIM_STRING;
            item.wID = static_cast<UINT>(role + 1);
            item.dwTypeData = const_cast<LPWSTR>(label.GetString());
            if(dc) {
                item.hbmpItem = CreatePreviewSwatch(dc,
                    PreviewRoleColor(role, colors, role == parts[hit].role ? parts[hit].sourceColor : -1), size);
                if(item.hbmpItem) {
                    swatches.push_back(item.hbmpItem);
                    item.fMask |= MIIM_BITMAP;
                }
            }
            ::InsertMenuItemW(menu, static_cast<UINT>(-1), TRUE, &item);
        }
        if(dc) ::ReleaseDC(m_preview, dc);
        const UINT choice = ThemeManager::TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screen.x, screen.y, m_hWnd);
        ::DestroyMenu(menu);
        for(HBITMAP bitmap : swatches) ::DeleteObject(bitmap);
        if(choice > 0) ::SendMessageW(m_hWnd, kPreviewSelect, choice - 1, PreviewRoleGroup());
    }

    void InvalidatePreviewPart(int index)
    {
        RECT client = {}; ::GetClientRect(m_preview, &client);
        const auto parts = CurrentPreviewParts();
        if(index >= 0 && index < static_cast<int>(parts.size())) {
            const RECT r = parts[index].rect;
            const int edge = 2;
            const RECT strips[] = {{r.left, r.top, r.right, min(r.bottom, r.top + edge)},
                {r.left, max(r.top, r.bottom - edge), r.right, r.bottom},
                {r.left, r.top, min(r.right, r.left + edge), r.bottom},
                {max(r.left, r.right - edge), r.top, r.right, r.bottom}};
            for(const RECT& strip : strips) ::InvalidateRect(m_preview, &strip, FALSE);
        }
    }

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

    void PaintPreview(HDC target)
    {
        RECT client = {}; ::GetClientRect(m_preview, &client);
        if(client.right <= 0 || client.bottom <= 0) return;
        if(PreviewMode() == Body) {
            const auto body = BodySampleColors();
            CString font = _Settings.GetFont();
            int size = static_cast<int>(_Settings.GetFontSize());
            if(const auto* variant = CurrentComplexVariant(); variant && variant->fonts) {
                if(variant->fonts->bodyFamily)
                    font = variant->fonts->bodyFamily->empty() ? DEFAULT_FONT : variant->fonts->bodyFamily->c_str();
                size = variant->fonts->bodySize.value_or(size);
            }
            ThemeDesignerBodySample::Paint(target, {client.right, client.bottom}, body,
                font, size, UiMetrics::DpiForWindow(m_preview), m_bodyParts);
            const int selected = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel();
            if(IsBodyRole(selected) || m_hoverPart >= 0) {
                HBRUSH outline = ::CreateSolidBrush(ReadableInk(body.background));
                if(outline) {
                    if(m_selectedPart >= 0 && m_selectedPart < static_cast<int>(m_bodyParts.size()) &&
                        m_bodyParts[m_selectedPart].role == selected)
                        ::FrameRect(target, &m_bodyParts[m_selectedPart].rect, outline);
                    if(m_hoverPart >= 0 && m_hoverPart < static_cast<int>(m_bodyParts.size()))
                        ::FrameRect(target, &m_bodyParts[m_hoverPart].rect, outline);
                    ::DeleteObject(outline);
                }
            }
            return;
        }
        HDC dc = ::CreateCompatibleDC(target);
        HBITMAP bitmap = dc ? ::CreateCompatibleBitmap(target, client.right, client.bottom) : NULL;
        if(!dc || !bitmap) { if(bitmap) ::DeleteObject(bitmap); if(dc) ::DeleteDC(dc); return; }
        HGDIOBJ oldBitmap = ::SelectObject(dc, bitmap);
        HFONT font = reinterpret_cast<HFONT>(::SendMessageW(m_resetChanges, WM_GETFONT, 0, 0));
        if(!font) font = reinterpret_cast<HFONT>(::SendMessageW(m_hWnd, WM_GETFONT, 0, 0));
        HGDIOBJ oldFont = font ? ::SelectObject(dc, font) : NULL;
        COLORREF colors[THEME_COLOR_COUNT] = {};
        const bool dark = PreviewColors(colors);
        ::SetBkMode(dc, TRANSPARENT);
        const int previewMode = PreviewMode();
        const auto parts = PreviewParts(client.right, client.bottom, previewMode);
        for(const auto& part : parts) {
            const bool match = part.surface != PalettePreviewClip::Surface::Palette;
            const auto ink = match ? FindResultColors::ResolveHighlight(ThemeManager::IsHighContrast(), dark,
                part.surface == PalettePreviewClip::Surface::SelectedSearchMatch) : FindResultColors::Highlight{};
            HBRUSH brush = ::CreateSolidBrush(match ? ink.background : colors[part.background]);
            if(brush) { ::FillRect(dc, &part.rect, brush); ::DeleteObject(brush); }
            if(*part.text) {
                ::SetTextColor(dc, colors[part.role == THEME_COLOR_SELECTION_TEXT || part.role == THEME_COLOR_TEXT ||
                    part.role == THEME_COLOR_SECONDARY_TEXT || part.role == THEME_COLOR_DISABLED_TEXT ? part.role : THEME_COLOR_TEXT]);
                if(match) ::SetTextColor(dc, ink.foreground);
                if(part.role == THEME_COLOR_FOCUS || part.role == THEME_COLOR_ACCENT ||
                    part.role == THEME_COLOR_ERROR || part.role == THEME_COLOR_WARNING || part.role == THEME_COLOR_SUCCESS)
                    ::SetTextColor(dc, ReadableInk(colors[part.background]));
                RECT text = part.rect; text.left += 4;
                CString localized;
                LPCWSTR caption = part.text;
                if(wcscmp(part.text, L"@role") == 0) {
                    m_page.m_paletteRole.GetLBText(part.role, localized); caption = localized;
                    const COLORREF background = colors[THEME_COLOR_WINDOW];
                    ::SetTextColor(dc, ReadableInk(background));
                }
                if(part.captionKey) {
                    localized = FbeLoadRuntimeStringByKey(part.captionKey, part.text);
                    localized.Remove(L'&');
                    caption = localized;
                }
                const bool scriptName = wcsncmp(part.text, L"@script", 7) == 0 && part.text[7] >= L'0' && part.text[7] <= L'3';
                const int scriptIndex = scriptName ? part.text[7] - L'0' : -1;
                if(scriptIndex >= 0 && scriptIndex < static_cast<int>(m_previewScriptNames.size())) {
                    localized = m_previewScriptNames[scriptIndex]; caption = localized;
                } else if(wcscmp(part.text, L"@find-script") == 0) {
                    localized = FbeLoadRuntimeStringByKey(L"fbe.document_tree.scripts.search", L"Find script..."); caption = localized;
                }
                const wchar_t* samples[] = {L"File   Edit   View   Insert   Scripts", L"Scripts", L"  \x25B8  Category", L"Category", L"  \x25B8  Script", L"Document", L"Normal"};
                int sampleIndex = -1;
                for(int i = 0; i < static_cast<int>(_countof(samples)); ++i) if(wcscmp(part.text, samples[i]) == 0) { sampleIndex = i; break; }
                if(sampleIndex >= 0) {
                    CString labels = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.preview_labels", L"File   Edit   View   Insert   Scripts|Scripts|  \x25B8  Category|Category|  \x25B8  Script|Document|Normal");
                    int offset = 0;
                    for(int i = 0; i <= sampleIndex; ++i) localized = labels.Tokenize(L"|", offset);
                    if(!localized.IsEmpty()) caption = localized;
                }
                if(previewMode <= BasicColours && !part.captionKey &&
                    (part.role >= THEME_COLOR_SECONDARY_TEXT && part.role <= THEME_COLOR_SUCCESS) &&
                    sampleIndex < 0 && !scriptName && wcscmp(part.text, L"@role") != 0 && wcscmp(part.text, L"@find-script") != 0 && wcscmp(part.text, L"  \x25B8") != 0) {
                    m_page.m_paletteRole.GetLBText(part.role, localized);
                    if(!localized.IsEmpty()) caption = localized;
                }
                if(previewMode == 1 || previewMode == 2) {
                    RECT sample = text; sample.right = (text.left + text.right) / 2;
                    ::DrawTextW(dc, L"Aa", -1, &sample, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                    text.left = sample.right;
                    const COLORREF plate = ThemeManager::WindowColor();
                    HBRUSH plateBrush = ::CreateSolidBrush(plate);
                    if(plateBrush) { ::FillRect(dc, &text, plateBrush); ::DeleteObject(plateBrush); }
                    ::SetTextColor(dc, ReadableInk(plate));
                    text.left += 4;
                }
                if(previewMode == Dialogs && part.captionKey) {
                    LPCWSTR prefix = nullptr;
                    if(wcscmp(part.text, L"Match case") == 0) prefix = L"\x2611  ";
                    else if(wcscmp(part.text, L"Whole word") == 0) prefix = L"\x2610  ";
                    else if(wcscmp(part.text, L"Up") == 0) prefix = L"\x25CB  ";
                    else if(wcscmp(part.text, L"Down") == 0) prefix = L"\x25C9  ";
                    if(prefix) { localized.Insert(0, prefix); caption = localized; }
                }
                ::DrawTextW(dc, caption, -1, &text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            }
        }
        if(previewMode == 0) {
            HPEN pen = ::CreatePen(PS_SOLID, 1, colors[THEME_COLOR_TEXT]);
            if(pen) {
                HGDIOBJ oldPen = ::SelectObject(dc, pen), oldBrush = ::SelectObject(dc, ::GetStockObject(NULL_BRUSH));
                for(int index = 0; index < 3; ++index) {
                    const RECT button = PreviewCaptionButton(client.right, client.bottom, index);
                    const int centerX = (button.left + button.right) / 2, centerY = (button.top + button.bottom) / 2;
                    const int radius = max(2, min(button.right - button.left, button.bottom - button.top) / 5);
                    if(index == 0) {
                        ::MoveToEx(dc, centerX - radius, centerY + radius / 2, NULL);
                        ::LineTo(dc, centerX + radius + 1, centerY + radius / 2);
                    } else if(index == 1) {
                        ::Rectangle(dc, centerX - radius, centerY - radius, centerX + radius + 1, centerY + radius + 1);
                    } else {
                        ::MoveToEx(dc, centerX - radius, centerY - radius, NULL); ::LineTo(dc, centerX + radius + 1, centerY + radius + 1);
                        ::MoveToEx(dc, centerX + radius, centerY - radius, NULL); ::LineTo(dc, centerX - radius - 1, centerY + radius + 1);
                    }
                }
                ::SelectObject(dc, oldBrush); ::SelectObject(dc, oldPen); ::DeleteObject(pen);
            }
        }
        if(previewMode == 0 && m_previewIcons.m_hImageList) {
            const int size = UiMetrics::ScaleForDpi(16, UiMetrics::DpiForWindow(m_preview));
            const int top = MulDiv(client.bottom, 118, 600), bottom = MulDiv(client.bottom, 180, 600);
            const int gap = max(2, size / 5), left = gap * 2;
            const int saved = ::SaveDC(dc);
            ::IntersectClipRect(dc, 0, top, client.right, bottom);
            for(int index = 0; index < min(6, m_previewIcons.GetImageCount()); ++index)
                m_previewIcons.Draw(dc, index, CPoint(left + index * (size + gap), top + (bottom - top - size) / 2), ILD_TRANSPARENT);
            ::RestoreDC(dc, saved);
        }
        if(previewMode == 0 && !m_previewScriptIcons.empty()) {
            const int size = UiMetrics::ScaleForDpi(16, UiMetrics::DpiForWindow(m_preview));
            const int top = MulDiv(client.bottom, 188, 600), bottom = MulDiv(client.bottom, 238, 600);
            const int gap = max(2, size / 5), left = gap * 2;
            const int saved = ::SaveDC(dc); ::IntersectClipRect(dc, 0, top, client.right, bottom);
            for(size_t index = 0; index < m_previewScriptIcons.size(); ++index)
                ::DrawIconEx(dc, left + static_cast<int>(index) * (size + gap), top + (bottom - top - size) / 2,
                    m_previewScriptIcons[index], size, size, 0, NULL, DI_NORMAL);
            ::RestoreDC(dc, saved);
        }
        if(previewMode == 0 && !m_previewScriptIcons.empty()) {
            const int rowTop[] = {336, 375, 414, 453}, rowBottom[] = {373, 412, 451, 490};
            const int iconX = MulDiv(client.right, 48, 1000);
            const int glyphX = MulDiv(client.right, 24, 1000);
            const int saved = ::SaveDC(dc);
            ::IntersectClipRect(dc, 0, MulDiv(client.bottom, 330, 600), MulDiv(client.right, 300, 1000), MulDiv(client.bottom, 545, 600));
            HPEN pen = ::CreatePen(PS_SOLID, 1, colors[THEME_COLOR_SECONDARY_TEXT]);
            HGDIOBJ oldPen = pen ? ::SelectObject(dc, pen) : NULL;
            HGDIOBJ oldBrush = ::SelectObject(dc, ::GetStockObject(NULL_BRUSH));
            for(int row = 0; row < 4 && row < static_cast<int>(m_previewScriptIcons.size()); ++row) {
                const int top = MulDiv(client.bottom, rowTop[row], 600), bottom = MulDiv(client.bottom, rowBottom[row], 600);
                const int iconSize = max(1, min(UiMetrics::ScaleForDpi(16, UiMetrics::DpiForWindow(m_preview)), bottom - top - 2));
                const int middle = (top + bottom) / 2;
                if(pen) {
                    const int radius = max(2, min(4, (bottom - top - 2) / 3));
                    ::Rectangle(dc, glyphX - radius, middle - radius, glyphX + radius + 1, middle + radius + 1);
                    ::MoveToEx(dc, glyphX - radius + 2, middle, NULL); ::LineTo(dc, glyphX + radius - 1, middle);
                    ::MoveToEx(dc, glyphX, middle - radius + 2, NULL); ::LineTo(dc, glyphX, middle + radius - 1);
                }
                ::DrawIconEx(dc, iconX, middle - iconSize / 2, m_previewScriptIcons[row], iconSize, iconSize, 0, NULL, DI_NORMAL);
            }
            ::SelectObject(dc, oldBrush); if(oldPen) ::SelectObject(dc, oldPen); if(pen) ::DeleteObject(pen);
            ::RestoreDC(dc, saved);
        }
        const int selected = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel();
        int selectedPart = m_selectedPart;
        if(selectedPart < 0 || selectedPart >= static_cast<int>(parts.size()) || parts[selectedPart].role != selected) {
            selectedPart = -1;
            for(int i = static_cast<int>(parts.size()) - 1; i >= 0; --i)
                if(parts[i].role == selected) { selectedPart = i; break; }
        }
        auto framePart = [&](int index, bool isSelected) {
            if(index < 0 || index >= static_cast<int>(parts.size())) return;
            const auto& part = parts[index]; RECT outline = part.rect;
            if(outline.right <= outline.left || outline.bottom <= outline.top) return;
            const int saved = ::SaveDC(dc); if(!saved) return;
            // Later parts are visually on top. Their pixels, including their
            // text, must never be covered by a frame for an underlying part.
            PalettePreviewClip::Apply(dc, client, parts, index);
            const COLORREF background = colors[part.background];
            const COLORREF contrast = ReadableInk(background);
            COLORREF color = isSelected ? contrast : colors[THEME_COLOR_ACCENT];
            if(!isSelected && abs(static_cast<int>(GetRValue(color)) - GetRValue(background)) +
                abs(static_cast<int>(GetGValue(color)) - GetGValue(background)) +
                abs(static_cast<int>(GetBValue(color)) - GetBValue(background)) < 96) color = contrast;
            HBRUSH brush = ::CreateSolidBrush(color);
            if(brush) {
                ::FrameRect(dc, &outline, brush);
                if(isSelected && outline.right - outline.left > 3 && outline.bottom - outline.top > 3) {
                    ::InflateRect(&outline, -1, -1); ::FrameRect(dc, &outline, brush);
                }
                ::DeleteObject(brush);
            }
            ::RestoreDC(dc, saved);
        };
        framePart(selectedPart, true);
        if(m_hoverPart >= 0 && m_hoverPart < static_cast<int>(parts.size()) && m_hoverPart != selectedPart) {
            RECT overlap = {};
            bool separate = selectedPart < 0 || !::IntersectRect(&overlap, &parts[selectedPart].rect, &parts[m_hoverPart].rect);
            if(!separate) {
                const RECT& outer = parts[selectedPart].rect; const RECT& inner = parts[m_hoverPart].rect;
                separate = inner.left >= outer.left + 2 && inner.top >= outer.top + 2 &&
                    inner.right <= outer.right - 2 && inner.bottom <= outer.bottom - 2;
            }
            if(separate) framePart(m_hoverPart, false);
        }
        ::BitBlt(target, 0, 0, client.right, client.bottom, dc, 0, 0, SRCCOPY);
        if(oldFont) ::SelectObject(dc, oldFont);
        ::SelectObject(dc, oldBitmap); ::DeleteObject(bitmap); ::DeleteDC(dc);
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

    static LRESULT CALLBACK PreviewProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR data)
    {
        auto* self = reinterpret_cast<CPaletteManagerDialog*>(data);
        const bool paintedPreview = window == self->m_preview;
        if(paintedPreview && message == WM_PAINT) { PAINTSTRUCT paint = {}; HDC dc = ::BeginPaint(window, &paint); self->PaintPreview(dc); ::EndPaint(window, &paint); return 0; }
        if(paintedPreview && message == WM_ERASEBKGND) return 1;
        if(message == WM_MOUSEMOVE) {
            POINT point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            const auto parts = self->PartsAtPoint(window, point);
            const int part = PreviewHitTest(point, parts);
            const int sourceColor = part >= 0 ? parts[part].sourceColor : -1;
            const int hoverKey = !paintedPreview && part >= 0 ? parts[part].role : part;
            if(hoverKey != self->m_hoverPart || sourceColor != self->m_hoverSourceColor || window != self->m_hoverWindow) {
                self->ClearPreviewHover();
                self->m_hoverPart = hoverKey;
                self->m_hoverSourceColor = sourceColor;
                if(part >= 0) {
                    self->m_hoverWindow = window;
                    self->m_previewHoverStarted = ::GetTickCount64();
                    ::SetTimer(window, kPreviewHoverTimer, kPreviewHoverDelay, NULL);
                }
                if(paintedPreview) self->InvalidatePreviewPart(part);
            }
            TRACKMOUSEEVENT track = { sizeof(track), TME_LEAVE, window, 0 }; ::TrackMouseEvent(&track);
            return 0;
        }
        if(message == WM_TIMER && wParam == kPreviewHoverTimer) {
            if(::GetTickCount64() - self->m_previewHoverStarted < kPreviewHoverDelay) return 0;
            ::KillTimer(window, kPreviewHoverTimer);
            POINT screen = {};
            if(::GetActiveWindow() == self->m_hWnd && ::GetCursorPos(&screen) && ::WindowFromPoint(screen) == window) {
                POINT point = screen;
                ::ScreenToClient(window, &point);
                const auto parts = self->PartsAtPoint(window, point);
                const int part = PreviewHitTest(point, parts);
                if(part >= 0 && (paintedPreview ? part : parts[part].role) == self->m_hoverPart &&
                    parts[part].sourceColor == self->m_hoverSourceColor) self->ShowPreviewTip(screen, parts[part]);
            }
            return 0;
        }
        if(message == WM_MOUSELEAVE || message == WM_MOUSEWHEEL || message == WM_MOUSEHWHEEL ||
            message == WM_RBUTTONDOWN || message == WM_MBUTTONDOWN || message == WM_CANCELMODE)
            self->ClearPreviewHover();
        if(message == WM_RBUTTONUP) {
            self->ClearPreviewHover();
            POINT screen = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ::ClientToScreen(window, &screen);
            self->ShowPreviewRoleMenu(screen, window);
            return 0;
        }
        if(message == WM_LBUTTONDOWN) {
            POINT point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            self->ClearPreviewHover();
            const auto parts = self->PartsAtPoint(window, point);
            const int part = PreviewHitTest(point, parts);
            if(part >= 0) {
                if(paintedPreview) self->m_selectedPart = part;
                ::SendMessageW(self->m_hWnd, kPreviewSelect, parts[part].role, self->PreviewRoleGroup());
            }
            return 0;
        }
        if(message == WM_NCDESTROY) ::RemoveWindowSubclass(window, PreviewProc, 1);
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
        m_fontPanel.Create(m_hWnd, dialogFont);
        m_codePanel.Create(m_hWnd, dialogFont);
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
        ToolbarFactory::CreateCommandToolbarImages(m_previewIcons, IDR_MAINFRAME, UiMetrics::DpiForWindow(m_hWnd), 16);
        LoadPreviewScriptIcons(UiMetrics::DpiForWindow(m_hWnd));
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
        FitLocalizedLayout();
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
        ThemeManager::ApplyToWindow(m_hWnd); Refresh(); CenterWindow(GetParent());
        RestoreWindowGeometry();
        PublishAuditMetrics();
        if(RuntimeTests::IsScenario(L"custom-palette-manage") && ::GetPropW(m_page.m_hWnd, L"FBE.PaletteManagerTest")) SetTimer(0x504D, 1);
        return TRUE;
    }
    void RestoreWindowGeometry()
    {
        const CString path = U::GetSettingsDir() + L"PaletteEditor.ini";
        wchar_t value[128] = {};
        ::GetPrivateProfileStringW(L"Window", L"PaneWidths", L"", value, _countof(value), path);
        int themeWidth = 0, inspectorWidth = 0;
        if(swscanf_s(value, L"%d %d", &themeWidth, &inspectorWidth) == 2 &&
            themeWidth >= 0 && themeWidth <= 16384 && inspectorWidth >= 0 && inspectorWidth <= 16384) {
            m_panePreference[0] = themeWidth;
            m_panePreference[1] = inspectorWidth;
        }
        ::GetPrivateProfileStringW(L"Window", L"Placement", L"", value, _countof(value), path);
        int left = 0, top = 0, width = 0, height = 0, maximized = 0;
        if(swscanf_s(value, L"%d %d %d %d %d", &left, &top, &width, &height, &maximized) != 5 ||
            width <= 0 || height <= 0 || width > 32767 || height > 32767 ||
            left < -32767 || left > 32767 || top < -32767 || top > 32767)
            return;
        const POINT savedOrigin = {left, top};
        MONITORINFO monitor = {sizeof(monitor)};
        if(!::GetMonitorInfoW(::MonitorFromPoint(savedOrigin, MONITOR_DEFAULTTONEAREST), &monitor))
            return;
        const RECT& work = monitor.rcWork;
        width = min(max(width, static_cast<int>(m_minTrack.cx)), work.right - work.left);
        height = min(max(height, static_cast<int>(m_minTrack.cy)), work.bottom - work.top);
        left = max(work.left, min(left, work.right - width));
        top = max(work.top, min(top, work.bottom - height));
        ::SetWindowPos(m_hWnd, NULL, left, top, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
        if(maximized == 1) ShowWindow(SW_MAXIMIZE);
        FitLocalizedLayout(false);
    }

    void SaveWindowGeometry()
    {
        WINDOWPLACEMENT placement = {sizeof(placement)};
        if(!GetWindowPlacement(&placement)) return;
        const bool maximized = IsZoomed() != FALSE;
        RECT bounds = {};
        if(maximized) {
            bounds = placement.rcNormalPosition;
            MONITORINFO monitor = {sizeof(monitor)};
            if(::GetMonitorInfoW(::MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST), &monitor))
                ::OffsetRect(&bounds, monitor.rcWork.left - monitor.rcMonitor.left, monitor.rcWork.top - monitor.rcMonitor.top);
        } else if(!GetWindowRect(&bounds)) {
            return;
        }
        CString value;
        value.Format(L"%ld %ld %ld %ld %d", bounds.left, bounds.top, bounds.right - bounds.left, bounds.bottom - bounds.top, maximized ? 1 : 0);
        const CString path = U::GetSettingsDir() + L"PaletteEditor.ini";
        ::WritePrivateProfileStringW(L"Window", L"Placement", value, path);
        value.Format(L"%d %d", m_panePreference[0], m_panePreference[1]);
        ::WritePrivateProfileStringW(L"Window", L"PaneWidths", value, path);
    }

    void PublishAuditMetrics()
    {
        wchar_t enabled[4] = {};
        if(::GetEnvironmentVariableW(L"FBE_NEXT_SETTINGS_LAYOUT_AUDIT", enabled, _countof(enabled)) != 1 || enabled[0] != L'1') return;
        for(HWND child = ::GetWindow(m_hWnd, GW_CHILD); child; child = ::GetWindow(child, GW_HWNDNEXT)) {
            if(child == m_paneDividers[0] || child == m_paneDividers[1]) continue;
            wchar_t kind[32] = {}; ::GetClassNameW(child, kind, _countof(kind));
            const bool button = _wcsicmp(kind, L"Button") == 0, label = _wcsicmp(kind, L"Static") == 0;
            if(!button && !label) continue;
            const int length = ::GetWindowTextLengthW(child); if(length <= 0 || child == m_themePath) continue;
            CString text; ::GetWindowTextW(child, text.GetBuffer(length + 1), length + 1); text.ReleaseBuffer();
            RECT bounds = {}; ::GetClientRect(child, &bounds);
            const int inset = max(2, static_cast<int>(UiMetrics::DpiForWindow(child) / 48));
            RECT measured = {0, 0, max(1, static_cast<int>(bounds.right) - 2 * inset), 0};
            HDC dc = ::GetDC(child); if(!dc) continue;
            HFONT font = reinterpret_cast<HFONT>(::SendMessageW(child, WM_GETFONT, 0, 0));
            HGDIOBJ previous = font ? ::SelectObject(dc, font) : NULL;
            ::DrawTextW(dc, text, text.GetLength(), &measured, DT_CALCRECT | (label ? DT_WORDBREAK : DT_SINGLELINE));
            if(previous) ::SelectObject(dc, previous); ::ReleaseDC(child, dc);
            ::SetPropW(child, L"FBE_AUDIT_TEXT_WIDTH", reinterpret_cast<HANDLE>(static_cast<INT_PTR>(measured.right + 1)));
            ::SetPropW(child, L"FBE_AUDIT_TEXT_HEIGHT", reinterpret_cast<HANDLE>(static_cast<INT_PTR>(measured.bottom + 1)));
        }
    }
    void FitLocalizedLayout(bool resizeWindow = true)
    {
        if(m_layoutActive) return;
        resizeWindow = resizeWindow && !IsZoomed();
        m_layoutActive = true;
        const UINT dpi = m_testLayoutDpi ? m_testLayoutDpi : UiMetrics::DpiForWindow(m_hWnd);
        const int margin = UiMetrics::ScaleForDpi(dpi >= 144 ? 6 : 8, dpi);
        const int gap = UiMetrics::ScaleForDpi(dpi >= 144 ? 2 : 3, dpi);
        HDC dc = ::GetDC(m_hWnd);
        HFONT font = reinterpret_cast<HFONT>(::SendMessageW(m_resetChanges, WM_GETFONT, 0, 0));
        if(!font) font = reinterpret_cast<HFONT>(::SendMessageW(m_hWnd, WM_GETFONT, 0, 0));
        HGDIOBJ oldFont = dc && font ? ::SelectObject(dc, font) : NULL;
        int buttonTextWidth = 0, copyTextWidth = 0, labelWidth = 0, detailsLabelWidth = 0, descriptionLabelWidth = 0;
        int fontHeight = UiMetrics::ScaleForDpi(16, dpi);
        if(dc) {
            TEXTMETRICW metrics = {}; if(::GetTextMetricsW(dc, &metrics)) fontHeight = metrics.tmHeight;
            for(int id : {IDC_PALETTE_IMPORT, IDC_PALETTE_EXPORT, IDC_PALETTE_RENAME, IDC_PALETTE_DELETE,
                IDC_PALETTE_CHOOSE_COLOR, IDC_PALETTE_RESET_COLOR, kResetChangesId, kNewThemeId, kThemeFolderId, kVariantActionsId, IDOK, IDCANCEL}) {
                CString text; GetDlgItemText(id, text); SIZE extent = {};
                if(::GetTextExtentPoint32W(dc, text, text.GetLength(), &extent)) buttonTextWidth = max(buttonTextWidth, static_cast<int>(extent.cx));
            }
            CString copyText; GetDlgItemText(IDC_INTERFACE_PALETTE_COPY, copyText); SIZE copyExtent = {};
            if(::GetTextExtentPoint32W(dc, copyText, copyText.GetLength(), &copyExtent)) copyTextWidth = copyExtent.cx;
            CString text; GetDlgItemText(IDC_PALETTE_ROLE_LABEL, text); SIZE extent = {};
            if(::GetTextExtentPoint32W(dc, text, text.GetLength(), &extent)) labelWidth = extent.cx;
            CWindow(m_descriptionLayoutLabel).GetWindowText(text);
            if(::GetTextExtentPoint32W(dc, text, text.GetLength(), &extent)) descriptionLabelWidth = extent.cx + gap;
            for(int id : PaletteDetails::labels) {
                GetDlgItemText(id, text);
                if(::GetTextExtentPoint32W(dc, text, text.GetLength(), &extent))
                    detailsLabelWidth = max(detailsLabelWidth, static_cast<int>(extent.cx) + margin);
            }
        }
        if(oldFont) ::SelectObject(dc, oldFont); if(dc) ::ReleaseDC(m_hWnd, dc);
        labelWidth += margin; // Leave room for text overhang and static-control padding.
        const int buttonWidth = max(UiMetrics::ScaleForDpi(95, dpi), buttonTextWidth + 2 * margin);
        // At high DPI a 20-DIP minimum for every inspector row can push the
        // dialog below a small work area. Preserve text padding while allowing
        // the rows to use a slightly more compact minimum.
        const int lineHeight = max(UiMetrics::ScaleForDpi(dpi >= 144 ? 18 : 20, dpi), fontHeight + 2 * gap);
        RECT client = {}, window = {}; ::GetClientRect(m_hWnd, &client); ::GetWindowRect(m_hWnd, &window);
        MONITORINFO monitor = { sizeof(monitor) };
        ::GetMonitorInfoW(::MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST), &monitor);
        if(m_testLayoutDpi) monitor.rcWork = { 0, 0, 1366, 728 };
        const int screenWidth = monitor.rcWork.right - monitor.rcWork.left - (window.right - window.left - client.right);
        const int desiredWidth = max(UiMetrics::ScaleForDpi(760, dpi), max(static_cast<int>(client.right), max(2 * buttonWidth + 3 * margin,
            labelWidth + UiMetrics::ScaleForDpi(140, dpi) + 3 * margin)));
        const int width = resizeWindow ? min(desiredWidth, max(1, screenWidth)) : max(1, static_cast<int>(client.right));
        const int right = width - margin;
        int y = margin;
        auto place = [&](int id, int x, int top, int w, int h) {
            ::SetWindowPos(GetDlgItem(id), NULL, x, top, max(1, w), max(1, h), SWP_NOZORDER | SWP_NOACTIVATE);
        };
        const int minimumInspector = max(2 * buttonWidth + gap, labelWidth + UiMetrics::ScaleForDpi(140, dpi) + gap);
        const int minimumThemes = max(2 * buttonWidth + gap, copyTextWidth + 2 * margin);
        const int dividerWidth = UiMetrics::ScaleForDpi(9, dpi);
        const int minimumPreview = UiMetrics::ScaleForDpi(kWidePreviewWidth, dpi);
        const auto panes = AppearancePreviewLayout::CalculateDesignerPanes(right - margin, dividerWidth,
            {minimumThemes, minimumInspector, minimumPreview},
            UiMetrics::ScaleForDpi(m_panePreference[0], dpi),
            UiMetrics::ScaleForDpi(m_panePreference[1] ? m_panePreference[1] : 340, dpi));
        const bool threeColumns = panes.preview > 0;
        const int managementWidth = panes.themes;
        const int managementRight = threeColumns ? margin + managementWidth : right;
        m_paneWidth[0] = panes.themes;
        m_paneWidth[1] = panes.inspector;
        m_paneMinimum[0] = minimumThemes;
        m_paneMinimum[1] = minimumInspector;
        const int excess = max(0, panes.preview - minimumPreview);
        m_paneMaximum[0] = panes.themes + excess;
        m_paneMaximum[1] = panes.inspector + excess;

        const bool complex = CurrentComplexTheme() != nullptr;
        GetDlgItem(IDC_PALETTE_CURRENT).ShowWindow(threeColumns && !complex ? SW_SHOWNA : SW_HIDE);
        ::ShowWindow(m_complexVariant, complex ? SW_SHOWNA : SW_HIDE);
        ::ShowWindow(m_variantActions, complex ? SW_SHOWNA : SW_HIDE);
        ::ShowWindow(m_themeTree, threeColumns ? SW_SHOWNA : SW_HIDE);
        ::ShowWindow(m_themePath, threeColumns ? SW_SHOWNA : SW_HIDE);
        ::ShowWindow(m_themeList, threeColumns ? SW_HIDE : SW_SHOWNA);
        if(threeColumns) {
            const int themeTreeHeight = max(4 * lineHeight,
                min(UiMetrics::ScaleForDpi(450, dpi), static_cast<int>(client.bottom) - (complex ? 10 : 9) * (lineHeight + gap) - 3 * margin));
            place(kThemeTreeId, margin, y, managementWidth, themeTreeHeight); y += themeTreeHeight + gap;
            place(IDC_PALETTE_CURRENT, margin, y, managementWidth, lineHeight);
            if(complex) place(kComplexVariantId, margin, y, managementWidth, 5 * lineHeight);
            y += lineHeight + gap;
            if(complex) {
                place(kVariantActionsId, margin, y, managementWidth, lineHeight);
                y += lineHeight + gap;
            }
            place(kThemePathId, margin, y, managementWidth, lineHeight); y += lineHeight + gap;
            place(kNewThemeId, margin, y, (managementWidth - gap) / 2, lineHeight);
            place(kThemeFolderId, margin + (managementWidth + gap) / 2, y, (managementWidth - gap) / 2, lineHeight);
        } else {
            const int actionsLeft = managementRight - 2 * buttonWidth - gap;
            place(kThemeListId, margin, y, actionsLeft - gap - margin, 12 * lineHeight);
            place(kNewThemeId, actionsLeft, y, buttonWidth, lineHeight);
            place(kThemeFolderId, actionsLeft + buttonWidth + gap, y, buttonWidth, lineHeight);
        }
        y += lineHeight + gap;
        const int ids[] = { IDC_PALETTE_IMPORT, IDC_PALETTE_EXPORT, IDC_PALETTE_RENAME, IDC_PALETTE_DELETE };
        const int perRow = threeColumns ? 2 : 4;
        const int actionWidth = (managementRight - margin - (perRow - 1) * gap) / perRow;
        for(int action = 0; action < static_cast<int>(_countof(ids)); ++action) {
            const int x = margin + (action % perRow) * (actionWidth + gap);
            const int top = y + (action / perRow) * (lineHeight + gap);
            place(ids[action], x, top, actionWidth, lineHeight);
        }
        y += static_cast<int>(_countof(ids)) / perRow * (lineHeight + gap);
        if(complex && !threeColumns) {
            place(kComplexVariantId, margin, y, managementRight - margin - buttonWidth - gap, 5 * lineHeight);
            place(kVariantActionsId, managementRight - buttonWidth, y, buttonWidth, lineHeight);
            y += lineHeight + gap;
        }
        const int managementBottom = y + (threeColumns ? lineHeight + gap : 0);
        if(threeColumns) y = margin;
        const int workHeight = monitor.rcWork.bottom - monitor.rcWork.top - (window.bottom - window.top - client.bottom);
        const int availablePreviewHeight = workHeight - y - lineHeight - 2 * margin;
        // Reserve room for the explanatory text as well as a usable preview.
        // Otherwise the built-in scheme and first-use help can leave a tiny
        // thumbnail even though the monitor has space for a larger dialog.
        const int previewHeight = resizeWindow ? max(UiMetrics::ScaleForDpi(120, dpi), min(UiMetrics::ScaleForDpi(360, dpi), availablePreviewHeight)) :
            max(UiMetrics::ScaleForDpi(120, dpi), static_cast<int>(client.bottom) - y - lineHeight - 2 * margin);
        const int inspectorColumn = managementRight + dividerWidth;
        const int previewWidth = threeColumns ? panes.preview :
            min((right - margin) * 2 / 3,
                max(max(UiMetrics::ScaleForDpi(220, dpi), copyTextWidth + 2 * margin), right - margin - minimumInspector - gap));
        const int previewLeft = threeColumns ? right - previewWidth : margin;
        auto staticHeight = [&](HWND control) {
            CString caption; const int length = ::GetWindowTextLengthW(control);
            if(length > 0) { ::GetWindowTextW(control, caption.GetBuffer(length + 1), length + 1); caption.ReleaseBuffer(); }
            RECT measured = {0, 0, previewWidth, 0}; HDC textDc = ::GetDC(control);
            if(textDc) {
                HFONT textFont = reinterpret_cast<HFONT>(::SendMessageW(control, WM_GETFONT, 0, 0));
                HGDIOBJ previous = textFont ? ::SelectObject(textDc, textFont) : NULL;
                ::DrawTextW(textDc, caption, caption.GetLength(), &measured, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
                if(previous) ::SelectObject(textDc, previous); ::ReleaseDC(control, textDc);
            }
            return max(lineHeight, static_cast<int>(measured.bottom) + gap);
        };
        int previewY = y;
        if(m_builtinNote && (::GetWindowLongPtrW(m_builtinNote, GWL_STYLE) & WS_VISIBLE)) {
            const int height = staticHeight(m_builtinNote);
            ::SetWindowPos(m_builtinNote, NULL, previewLeft, previewY, previewWidth, height, SWP_NOZORDER | SWP_NOACTIVATE);
            previewY += height + gap;
        }
        if(threeColumns) place(IDC_INTERFACE_PALETTE_COPY, margin, managementBottom - lineHeight - gap, managementWidth, lineHeight);
        else {
            place(IDC_INTERFACE_PALETTE_COPY, previewLeft, previewY, previewWidth, lineHeight);
            previewY += lineHeight + gap;
        }
        const int helpWidth = lineHeight;
        const int selectorWidth = max(1, previewWidth - helpWidth - gap);
        const bool tabsVisible = threeColumns && m_previewTabs;
        const HWND activeSelector = tabsVisible ? m_previewTabs : m_previewMode;
        const HWND hiddenSelector = tabsVisible ? m_previewMode : m_previewTabs;
        const bool transferFocus = hiddenSelector && ::GetFocus() == hiddenSelector;
        ::ShowWindow(hiddenSelector, SW_HIDE);
        ::ShowWindow(activeSelector, SW_SHOWNA);
        ::SetWindowPos(activeSelector, NULL, previewLeft, previewY, selectorWidth, 8 * lineHeight, SWP_NOZORDER | SWP_NOACTIVATE);
        if(transferFocus) ::SetFocus(activeSelector);
        ::SetWindowPos(m_helpButton, NULL, previewLeft + previewWidth - helpWidth, previewY, helpWidth, lineHeight, SWP_NOZORDER | SWP_NOACTIVATE);
        int selectorHeight = lineHeight;
        if(tabsVisible) {
            RECT activeTab = {};
            for(int view = 0; view < PreviewViewCount; ++view) {
                RECT item = {};
                if(TabCtrl_GetItemRect(m_previewTabs, view, &item)) activeTab.bottom = max(activeTab.bottom, item.bottom);
            }
            selectorHeight = max(lineHeight, static_cast<int>(activeTab.bottom));
            ::SetWindowPos(m_previewTabs, NULL, 0, 0, selectorWidth, selectorHeight, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        previewY += selectorHeight + gap;
        if(m_descriptionLayoutLabel && m_descriptionLayoutChoice) {
            const bool showDescription = DescriptionChoiceVisible();
            ::ShowWindow(m_descriptionLayoutLabel, showDescription ? SW_SHOWNA : SW_HIDE);
            m_descriptionLayoutChoice.ShowWindow(showDescription ? SW_SHOWNA : SW_HIDE);
            if(showDescription) {
                const int descriptionWidth = min(previewWidth / 2, descriptionLabelWidth);
                const UINT flags = SWP_NOZORDER | SWP_NOACTIVATE;
                ::SetWindowPos(m_descriptionLayoutLabel, nullptr, previewLeft, previewY, descriptionWidth, lineHeight, flags);
                m_descriptionLayoutChoice.SetWindowPos(nullptr, previewLeft + descriptionWidth + gap, previewY,
                    max(1, previewWidth - descriptionWidth - gap), 5 * lineHeight, flags);
                previewY += lineHeight + gap;
            }
        }
        if(m_helpText && (::GetWindowLongPtrW(m_helpText, GWL_STYLE) & WS_VISIBLE)) {
            const int height = staticHeight(m_helpText);
            ::SetWindowPos(m_helpText, NULL, previewLeft, previewY, previewWidth, height, SWP_NOZORDER | SWP_NOACTIVATE);
            previewY += height + gap;
        }
        // The preview artwork uses a 1000:600 coordinate system. Keep that
        // aspect ratio when the dialog is resized so its controls do not
        // stretch independently in the horizontal and vertical directions.
        const int previewAvailableHeight = max(1, y + previewHeight - previewY);
        RECT edge = {0, 0, 100, 100};
        ::AdjustWindowRectEx(&edge, static_cast<DWORD>(::GetWindowLongPtrW(m_preview, GWL_STYLE)), FALSE,
            static_cast<DWORD>(::GetWindowLongPtrW(m_preview, GWL_EXSTYLE)));
        const int edgeWidth = max(0, static_cast<int>(edge.right - edge.left - 100));
        const int edgeHeight = max(0, static_cast<int>(edge.bottom - edge.top - 100));
        const int clientWidth = max(1, previewWidth - edgeWidth);
        const int clientHeight = max(1, previewAvailableHeight - edgeHeight);
        const int canvasWidth = max(1, min(clientWidth, MulDiv(clientHeight, 1000, 600)));
        const int canvasHeight = max(1, min(clientHeight, MulDiv(canvasWidth, 600, 1000)));
        ::SetWindowPos(m_preview, NULL, previewLeft, previewY, canvasWidth + edgeWidth, canvasHeight + edgeHeight, SWP_NOZORDER | SWP_NOACTIVATE);
        PositionXmlSample();
        const int previewBottom = y + previewHeight;
        const int inspectorLeft = threeColumns ? inspectorColumn : margin + previewWidth + gap;
        const int inspectorWidth = threeColumns ? panes.inspector : right - inspectorLeft;
        m_rolesBesidePreview = threeColumns;
        const int detailsHeight = 4 * lineHeight + 3 * gap;
        const int minimumRoles = UiMetrics::ScaleForDpi(90, dpi);
        const int variantRowHeight = HasBothVariants() ? lineHeight + gap : 0;
        const int inspectorTail = 9 * (lineHeight + gap) + 4 * fontHeight + 4 * margin + variantRowHeight;
        const bool inlineDetails = threeColumns && detailsLabelWidth + UiMetrics::ScaleForDpi(100, dpi) < inspectorWidth &&
            client.bottom >= y + detailsHeight + minimumRoles + inspectorTail;
        for(int i = 0; i < _countof(PaletteDetails::fields); ++i) {
            auto field = GetDlgItem(PaletteDetails::fields[i]);
            const bool hadFocus = field.m_hWnd == ::GetFocus();
            GetDlgItem(PaletteDetails::labels[i]).ShowWindow(inlineDetails ? SW_SHOWNA : SW_HIDE);
            field.ShowWindow(inlineDetails ? SW_SHOWNA : SW_HIDE);
            if(!inlineDetails && hadFocus) GetDlgItem(IDC_PALETTE_RENAME).SetFocus();
            if(inlineDetails) {
                const int height = i == 2 ? 2 * lineHeight : lineHeight;
                place(PaletteDetails::labels[i], inspectorLeft, y, detailsLabelWidth, lineHeight);
                place(PaletteDetails::fields[i], inspectorLeft + detailsLabelWidth, y, inspectorWidth - detailsLabelWidth, height);
                y += height + gap;
            }
        }
        place(kInspectorTabsId, inspectorLeft, y, inspectorWidth, lineHeight);
        y += lineHeight + gap;
        if(FontsPageVisible()) {
            y = m_fontPanel.Place(inspectorLeft, y, inspectorWidth, lineHeight, gap);
            RefreshFontsPanel(dpi);
        } else if(CodePageVisible()) {
            const int viewerHeight = max(5 * lineHeight,
                static_cast<int>(client.bottom) - y - 6 * (lineHeight + gap) - 2 * margin);
            y = m_codePanel.Place(inspectorLeft, y, inspectorWidth, lineHeight, gap, viewerHeight);
        } else {
            if(threeColumns) {
                const int rolePanelHeight = min(UiMetrics::ScaleForDpi(225, dpi),
                    max(minimumRoles, static_cast<int>(client.bottom) - UiMetrics::ScaleForDpi(340, dpi) -
                        (inlineDetails ? detailsHeight : 0) - variantRowHeight));
                PlaceRoleTree(inspectorLeft, y, inspectorWidth, rolePanelHeight, lineHeight, gap);
                y += rolePanelHeight + gap;
            } else {
                PlaceRoleTree(previewLeft, previewY, previewWidth, y + previewHeight - previewY, lineHeight, gap);
            }
            RECT combo = {}; ::GetWindowRect(GetDlgItem(IDC_PALETTE_ROLE), &combo);
            place(IDC_PALETTE_ROLE, inspectorLeft, y, inspectorWidth, combo.bottom - combo.top); y += lineHeight + gap;
            ::SetWindowPos(m_roleDescription, NULL, inspectorLeft, y, inspectorWidth, lineHeight, SWP_NOZORDER | SWP_NOACTIVATE); y += lineHeight + gap;
            ::SetWindowPos(m_hex, NULL, inspectorLeft, y, inspectorWidth, lineHeight, SWP_NOZORDER | SWP_NOACTIVATE); y += lineHeight + gap;
            ::SetWindowPos(m_colorInfo, NULL, inspectorLeft, y, inspectorWidth, 2 * lineHeight, SWP_NOZORDER | SWP_NOACTIVATE); y += 2 * lineHeight + gap;
            if(variantRowHeight) {
                ::SetWindowPos(m_variantColors, NULL, inspectorLeft, y, inspectorWidth, lineHeight, SWP_NOZORDER | SWP_NOACTIVATE);
                y += variantRowHeight;
            }
            ::SetWindowPos(m_recentLabel, NULL, inspectorLeft, y, inspectorWidth / 2, lineHeight, SWP_NOZORDER | SWP_NOACTIVATE);
            ::SetWindowPos(m_recent, NULL, inspectorLeft + inspectorWidth / 2, y, inspectorWidth - inspectorWidth / 2, 7 * lineHeight, SWP_NOZORDER | SWP_NOACTIVATE); y += lineHeight + gap;
            place(IDC_PALETTE_CHOOSE_COLOR, inspectorLeft, y, (inspectorWidth - gap) / 2, lineHeight);
            place(IDC_PALETTE_RESET_COLOR, inspectorLeft + (inspectorWidth + gap) / 2, y, (inspectorWidth - gap) / 2, lineHeight); y += lineHeight + gap;
            place(IDC_PALETTE_CONTRAST, inspectorLeft, y, inspectorWidth, 4 * fontHeight + 2 * margin);
            y += 4 * fontHeight + 2 * margin;
        }
        UpdateInspectorVisibility();
        y = max(max(previewBottom, managementBottom), y) + margin;
        for(int pane = 0; pane < 2; ++pane) {
            ::ShowWindow(m_paneDividers[pane], threeColumns ? SW_SHOWNA : SW_HIDE);
            if(threeColumns) place(kFirstDividerId + pane, pane == 0 ? managementRight : previewLeft - dividerWidth,
                margin, dividerWidth, y - 2 * margin);
        }
        place(kResetChangesId, margin, y, buttonWidth, lineHeight);
        place(IDOK, right - 2 * buttonWidth - gap, y, buttonWidth, lineHeight);
        place(IDCANCEL, right - buttonWidth, y, buttonWidth, lineHeight); y += lineHeight + margin;
        if(resizeWindow) {
            const int targetWidth = width + window.right - window.left - client.right;
            const int targetHeight = y + window.bottom - window.top - client.bottom;
            m_minTrack.cx = min(targetWidth, monitor.rcWork.right - monitor.rcWork.left);
            m_minTrack.cy = min(targetHeight, monitor.rcWork.bottom - monitor.rcWork.top);
            ::SetWindowPos(m_hWnd, NULL, 0, 0, targetWidth, targetHeight, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        m_layoutActive = false;
    }
    LRESULT OnGetMinMaxInfo(UINT, WPARAM, LPARAM parameter, BOOL& handled)
    {
        auto* limits = reinterpret_cast<MINMAXINFO*>(parameter);
        if(limits && m_minTrack.cx > 0 && m_minTrack.cy > 0) {
            limits->ptMinTrackSize.x = m_minTrack.cx; limits->ptMinTrackSize.y = m_minTrack.cy;
            handled = TRUE;
            return 0;
        }
        handled = FALSE;
        return 0;
    }
    LRESULT OnDpiChanged(UINT, WPARAM value, LPARAM parameter, BOOL&)
    {
        ClearPreviewHover();
        const UINT dpi = HIWORD(value) ? HIWORD(value) : 96;
        m_minTrack = {};
        HFONT font = UiMetrics::CreateDialogFontForDpi(dpi);
        if(font) {
            ::SendMessageW(m_hWnd, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
            for(HWND child = ::GetWindow(m_hWnd, GW_CHILD); child; child = ::GetWindow(child, GW_HWNDNEXT))
                ::SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
            if(m_scaledFont) ::DeleteObject(m_scaledFont);
            m_scaledFont = font;
        }
        m_previewIcons.Destroy();
        ToolbarFactory::CreateCommandToolbarImages(m_previewIcons, IDR_MAINFRAME, dpi, 16);
        LoadPreviewScriptIcons(dpi);
        if(m_roleTree) {
            ::SendMessageW(m_roleTree, TVM_SETITEMHEIGHT, UiMetrics::ScaleForDpi(kRoleRowHeight, dpi), 0);
            RefreshRoleTree();
        }
        const RECT* suggested = reinterpret_cast<const RECT*>(parameter);
        if(suggested) ::SetWindowPos(m_hWnd, NULL, suggested->left, suggested->top,
            suggested->right - suggested->left, suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
        if(m_preview) { FitLocalizedLayout(true); ::InvalidateRect(m_preview, NULL, FALSE); }
        if(PreviewMode() == Xml) ConfigureXmlSample();
        return 0;
    }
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
                m_xmlConfig.fontSize = variant->fonts->bodySize.value_or(m_xmlConfig.fontSize);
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
        RefreshRoleTree();
        if(m_preview) ::InvalidateRect(m_preview, NULL, FALSE);
        return 0;
    }
    void PlaceRoleTree(int x, int y, int width, int height, int lineHeight, int gap)
    {
        const int changedWidth = min(width / 2, UiMetrics::ScaleForDpi(150, UiMetrics::DpiForWindow(m_hWnd)));
        const UINT flags = SWP_NOZORDER | SWP_NOACTIVATE;
        ::SetWindowPos(m_roleFilter, NULL, x, y, max(1, width - changedWidth - gap), lineHeight, flags);
        ::SetWindowPos(m_changedRoles, NULL, x + width - changedWidth, y, max(1, changedWidth), lineHeight, flags);
        ::SetWindowPos(m_roleTree, NULL, x, y + lineHeight + gap, width, max(1, height - lineHeight - gap), flags);
    }

    bool FontsPageVisible() const { return TabCtrl_GetCurSel(m_inspectorTabs) == FontsTab; }
    bool CodePageVisible() const { return TabCtrl_GetCurSel(m_inspectorTabs) == CodeTab; }
    bool ColoursPageVisible() const { return !FontsPageVisible() && !CodePageVisible(); }

    void UpdateInspectorVisibility()
    {
        m_fontPanel.Show(FontsPageVisible());
        m_codePanel.Show(CodePageVisible());
        const int show = ColoursPageVisible() ? SW_SHOWNA : SW_HIDE;
        GetDlgItem(IDC_PALETTE_ROLE_LABEL).ShowWindow(SW_HIDE);
        for(HWND control : {GetDlgItem(IDC_PALETTE_ROLE).m_hWnd, m_roleDescription, m_hex, m_colorInfo, m_recentLabel, m_recent, GetDlgItem(IDC_PALETTE_CHOOSE_COLOR).m_hWnd,
            GetDlgItem(IDC_PALETTE_RESET_COLOR).m_hWnd, GetDlgItem(IDC_PALETTE_CONTRAST).m_hWnd})
            ::ShowWindow(control, show);
        ::ShowWindow(m_variantColors, ColoursPageVisible() && HasBothVariants() ? SW_SHOWNA : SW_HIDE);
        UpdateRolePanelVisibility();
    }

    void RefreshFontsPanel(UINT dpi)
    {
        const auto* variant = CurrentComplexVariant();
        const auto* fonts = variant && variant->fonts ? &*variant->fonts : nullptr;
        CString body = _Settings.GetFont();
        int size = static_cast<int>(_Settings.GetFontSize());
        if(fonts) {
            if(fonts->bodyFamily) body = fonts->bodyFamily->empty() ? DEFAULT_FONT : fonts->bodyFamily->c_str();
            size = fonts->bodySize.value_or(size);
        }
        const auto font = reinterpret_cast<HFONT>(::SendMessageW(m_hWnd, WM_GETFONT, 0, 0));
        m_fontPanel.Update(fonts, EditableComplexVariant() != nullptr, body, m_xmlConfig.fontName, size, font, dpi);
    }

    ThemeDesignerCode::Snapshot BuiltInCode(int row) const
    {
        const auto named = CSettingsGeneralPage::PaletteForRow(row);
        const auto themeId = ThemeManager::NamedPaletteId(named);
        ThemeManager::CustomPalette palette;
        palette.id = L"builtin-" + std::wstring(themeId);
        CString label;
        m_page.m_interfacePalette.GetLBText(row, label);
        palette.name = label.GetString();
        if(!ThemeManager::CopyNamedPaletteColors(named, palette)) {
            palette.base = named == INTERFACE_PALETTE_GRAPHITE ? ThemeManager::CustomPaletteBase::Graphite :
                named == INTERFACE_PALETTE_NAVY ? ThemeManager::CustomPaletteBase::Navy :
                named == INTERFACE_PALETTE_SEPIA ? ThemeManager::CustomPaletteBase::Sepia : ThemeManager::CustomPaletteBase::Light;
            if(named == INTERFACE_PALETTE_CLASSIC)
                palette.systemDarkColors.emplace();
        }
        return ThemeDesignerCode::Interface(palette, L"builtin:" + std::wstring(themeId));
    }

    void RefreshCodePanel()
    {
        std::vector<ThemeDesignerCode::Snapshot> snapshots;
        snapshots.reserve(INTERFACE_PALETTE_COUNT + m_page.m_customPalettes.size() + m_page.m_complexThemes.size());
        for(int row = 0; row < INTERFACE_PALETTE_COUNT; ++row) snapshots.push_back(BuiltInCode(row));
        for(const auto& palette : m_page.m_customPalettes) snapshots.push_back(ThemeDesignerCode::Interface(palette));
        for(const auto& theme : m_page.m_complexThemes) snapshots.push_back(ThemeDesignerCode::Complex(theme));
        m_codePanel.Update(std::move(snapshots), SelectedThemeRow());
    }

    LRESULT OnInspectorTabChanged(int, LPNMHDR, BOOL&)
    {
        ClearPreviewHover();
        if(CodePageVisible()) {
            if(FlushThemeDetails()) {
                RefreshThemeList();
                RefreshCodePanel();
            } else TabCtrl_SetCurSel(m_inspectorTabs, ColoursTab);
        }
        FitLocalizedLayout(false);
        return 0;
    }

    LRESULT OnCodeComparison(WORD, WORD, HWND, BOOL&) { m_codePanel.Render(); return 0; }
    LRESULT OnCodeCopy(WORD, WORD, HWND, BOOL&) { m_codePanel.Copy(); return 0; }
    LRESULT OnCodeMove(WORD, WORD id, HWND, BOOL&)
    {
        m_codePanel.MoveDifference(id == ThemeDesignerCode::Panel::NextId ? 1 : -1);
        return 0;
    }

    LRESULT OnDescriptionLayoutChoice(WORD, WORD, HWND, BOOL&)
    {
        auto* variant = EditableComplexVariant();
        if(!variant || !DescriptionChoiceVisible()) return 0;
        const int row = m_descriptionLayoutChoice.GetCurSel();
        if(row == 0) variant->descriptionLayout.reset();
        else if(row == 1) variant->descriptionLayout = ComplexThemes::DescriptionLayout::Modern;
        else if(row == 2) variant->descriptionLayout = ComplexThemes::DescriptionLayout::Classic;
        m_selectedPart = -1;
        Refresh();
        return 0;
    }

    LRESULT OnFontChoice(WORD, WORD, HWND, BOOL&)
    {
        auto* variant = EditableComplexVariant();
        if(!variant || !FontsPageVisible()) return 0;
        auto fonts = m_fontPanel.Read();
        if(fonts.bodyFamily || fonts.xmlFamily || fonts.bodySize) variant->fonts = std::move(fonts);
        else variant->fonts.reset();
        UpdateXmlColors();
        ConfigureXmlSample();
        RefreshFontsPanel(UiMetrics::DpiForWindow(m_hWnd));
        GetDlgItem(IDC_INTERFACE_PALETTE_COPY).EnableWindow(AvailableComplexComponents() != 0);
        if(m_preview) ::InvalidateRect(m_preview, nullptr, FALSE);
        return 0;
    }

    void UpdateRolePanelVisibility()
    {
        const bool allColors = ::SendMessageW(m_previewMode, CB_GETCURSEL, 0, 0) == AllColours;
        const bool rolesVisible = ColoursPageVisible() && (m_rolesBesidePreview || allColors);
        for(HWND control : {m_roleFilter, m_changedRoles, m_roleTree})
            ::ShowWindow(control, rolesVisible ? SW_SHOWNA : SW_HIDE);
        const bool xmlVisible = PreviewMode() == Xml && m_xmlSample.IsWindow();
        if(m_xmlSample.IsWindow()) ::ShowWindow(m_xmlSample, xmlVisible ? SW_SHOWNA : SW_HIDE);
        ::ShowWindow(m_preview, xmlVisible || (rolesVisible && !m_rolesBesidePreview) ? SW_HIDE : SW_SHOWNA);
    }

    static RoleGroup GroupForRole(int role)
    {
        constexpr RoleGroup groups[] = {
            Basics, Controls, Basics, Controls, Menus, Interface, Interface, Trees, Trees,
            Interaction, Interaction, Interaction, Basics, Messages, Messages, Messages
        };
        static_assert(_countof(groups) == THEME_COLOR_COUNT, "Each editable interface role has a group.");
        if(IsXmlRole(role)) return XmlSource;
        return IsBodyRole(role) ? BookBody : groups[role];
    }

    RoleGroup PreviewRoleGroup() const
    {
        const int view = PreviewMode();
        if(view == Description) return BookDescription;
        if(view == Search) return FindReplace;
        return RoleGroupCount;
    }

    static bool IsContextGroup(RoleGroup group) { return group == BookDescription || group == FindReplace; }

    static CString ContextGroupName(RoleGroup group)
    {
        return group == BookDescription ?
            FbeLoadRuntimeStringByKey(L"fbe.settings.palette.description_group", L"Book description") :
            FbeLoadRuntimeStringByKey(L"fbe.settings.palette.search_group", L"Find and replace");
    }

    static bool RoleUsedInContext(int role, RoleGroup group)
    {
        static const auto description = ThemeDesignerSampleParts::Description({1000, 600}, false);
        static const auto search = ThemeDesignerSampleParts::Search({1000, 600});
        const auto& parts = group == BookDescription ? description : search;
        return std::any_of(parts.begin(), parts.end(), [role](const PreviewPart& part) {
            return part.surface == PalettePreviewClip::Surface::Palette && (part.role == role || part.background == role);
        });
    }

    HTREEITEM& RoleRow(int role, RoleGroup group)
    {
        return IsContextGroup(group) ? m_contextRoleItems[group - BookDescription][role] : m_roleItems[role];
    }

    void SelectRoleRow(int role, bool reveal)
    {
        if(role < 0 || role >= kDesignerRoleCount) return;
        const RoleGroup group = IsContextGroup(m_selectedRoleGroup) && RoleUsedInContext(role, m_selectedRoleGroup) ?
            m_selectedRoleGroup : GroupForRole(role);
        auto& row = RoleRow(role, group);
        if(!row && reveal) {
            m_rebuildingRoles = true;
            ::SetWindowTextW(m_roleFilter, L"");
            ::SendMessageW(m_changedRoles, BM_SETCHECK, BST_UNCHECKED, 0);
            m_rebuildingRoles = false;
            RefreshRoleTree();
        }
        if(!row) return;
        const HTREEITEM parent = m_roleGroups[group];
        if(reveal) TreeView_EnsureVisible(m_roleTree, row);
        if(TreeView_GetItemState(m_roleTree, parent, TVIS_EXPANDED) & TVIS_EXPANDED)
            TreeView_SelectItem(m_roleTree, row);
    }

    static HTREEITEM InsertTreeItem(HWND tree, HTREEITEM parent, CString& label, LPARAM value, int image)
    {
        TVINSERTSTRUCTW item = {};
        item.hParent = parent;
        item.hInsertAfter = TVI_LAST;
        item.item.mask = TVIF_TEXT | TVIF_PARAM | TVIF_IMAGE | TVIF_SELECTEDIMAGE;
        item.item.pszText = const_cast<LPWSTR>(label.GetString());
        item.item.lParam = value;
        item.item.iImage = item.item.iSelectedImage = image;
        return TreeView_InsertItem(tree, &item);
    }

    bool RoleDiffersFromBase(int role) const
    {
        if(!IsXmlRole(role)) return m_roleColors[role] != m_roleBaseColors[role];
        if(ThemeManager::IsHighContrast()) return false;
        if(CurrentComplexTheme()) return m_roleColors[role] != m_roleBaseColors[role];
        for(int token = 0; token < XML_SRC_STYLE_TOKEN_COUNT; ++token) {
            const auto group = CSettings::GetXmlSrcColorGroup(static_cast<XmlSrcStyleToken>(token));
            if(kFirstXmlRole + group == role && m_xmlConfig.colors[token] != m_xmlBase.colors[token]) return true;
        }
        return false;
    }

    void RefreshRoleTree()
    {
        if(m_rebuildingRoles || !m_roleTree) return;
        PreviewColors(m_roleColors);
        const auto* custom = CurrentCustomPalette();
        if(const auto* variant = CurrentComplexVariant(); variant && variant->interfaceColors) PreviewColors(m_roleBaseColors, true);
        else if(custom) {
            ThemeManager::CustomPalette base;
            base.base = ThemeManager::UsesSystemDarkVariant(*custom) ? ThemeManager::CustomPaletteBase::Dark : custom->base;
            ThemeManager::PreviewColors(static_cast<InterfaceTheme>(m_page.m_acceptedThemeIndex), INTERFACE_PALETTE_CLASSIC, &base, m_roleBaseColors);
        } else {
            std::copy_n(m_roleColors, THEME_COLOR_COUNT, m_roleBaseColors);
        }
        const auto body = BodySampleColors();
        for(int role : {ThemeDesignerBodySample::Background, ThemeDesignerBodySample::Text}) {
            m_roleColors[role] = BodyRoleColor(body, role);
            m_roleBaseColors[role] = AutomaticBodyRoleColor(role);
        }

        for(int role = kFirstXmlRole; role < kDesignerRoleCount; ++role) {
            m_roleColors[role] = XmlRoleColor(m_xmlConfig, role);
            m_roleBaseColors[role] = XmlRoleColor(m_xmlBase, role);
        }

        wchar_t query[129] = {};
        ::GetWindowTextW(m_roleFilter, query, _countof(query));
        CString filter(query);
        filter.Trim().MakeLower();
        const bool changedOnly = ::SendMessageW(m_changedRoles, BM_GETCHECK, 0, 0) == BST_CHECKED;
        if(!m_roleTreeFiltered) {
            for(int group = 0; group < RoleGroupCount; ++group) {
                if(m_roleGroups[group])
                    m_roleGroupCollapsed[group] = !(TreeView_GetItemState(m_roleTree, m_roleGroups[group], TVIS_EXPANDED) & TVIS_EXPANDED);
            }
        }
        m_roleTreeFiltered = changedOnly || !filter.IsEmpty();
        const bool redraw = (::GetWindowLongPtrW(m_roleTree, GWL_STYLE) & WS_VISIBLE) != 0;
        m_rebuildingRoles = true;
        if(redraw) ::SendMessageW(m_roleTree, WM_SETREDRAW, FALSE, 0);
        TreeView_DeleteAllItems(m_roleTree);
        std::fill(std::begin(m_roleGroups), std::end(m_roleGroups), nullptr);
        std::fill(std::begin(m_roleItems), std::end(m_roleItems), nullptr);
        for(auto& rows : m_contextRoleItems) std::fill(std::begin(rows), std::end(rows), nullptr);
        TreeView_SetImageList(m_roleTree, nullptr, TVSIL_NORMAL);
        m_roleImages.Destroy();
        const UINT dpi = m_testLayoutDpi ? m_testLayoutDpi : UiMetrics::DpiForWindow(m_roleTree);
        const int swatchSize = UiMetrics::ScaleForDpi(14, dpi);
        m_roleImages.Create(swatchSize, swatchSize, ILC_COLOR32, kDesignerRoleCount, 0);
        TreeView_SetImageList(m_roleTree, m_roleImages, TVSIL_NORMAL);
        HDC dc = ::GetDC(m_roleTree);
        int icons[kDesignerRoleCount];
        std::fill(std::begin(icons), std::end(icons), I_IMAGENONE);

        CString description = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.role_groups",
            L"Basic colours|Interface|Menus and toolbars|Trees and lists|Controls|Interaction states|Messages and diagnostics");
        int token = 0;
        for(int group = 0; group < RoleGroupCount; ++group) {
            const auto context = static_cast<RoleGroup>(group);
            CString heading;
            if(IsContextGroup(context)) heading = ContextGroupName(context);
            else if(group == BookBody) heading = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.body_group", L"Book body");
            else if(group == XmlSource) heading = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.xml_group", L"XML source");
            else heading = description.Tokenize(L"|", token);
            const int roleCount = CurrentComplexTheme() ? kDesignerRoleCount : kFirstDetailedXmlRole;
            for(int role = 0; role < roleCount; ++role) {
                if(IsContextGroup(context) ? !RoleUsedInContext(role, context) : GroupForRole(role) != group) continue;
                const bool changed = RoleDiffersFromBase(role);
                if(changedOnly && !changed) continue;
                CString label = RoleLabel(role);
                if(!filter.IsEmpty()) {
                    CString matches = label + L" " + RoleId(role) +
                        L" " + RoleDescription(role) + L" " + heading;
                    if(matches.MakeLower().Find(filter) < 0) continue;
                }
                if(!m_roleGroups[group])
                    m_roleGroups[group] = InsertTreeItem(m_roleTree, TVI_ROOT, heading, -1, I_IMAGENONE);
                if(!m_roleGroups[group]) break;

                const COLORREF color = m_roleColors[role];
                CString detail;
                detail.Format(L"   #%02X%02X%02X %s", GetRValue(color), GetGValue(color), GetBValue(color), RoleOrigin(role).GetString());
                label += detail;
                if(changed) {
                    label += L" ";
                    label += FbeLoadRuntimeStringByKey(L"fbe.settings.palette.differs_from_base", L"• Changed");
                }
                int& icon = icons[role];
                if(icon == I_IMAGENONE && dc && m_roleImages.m_hImageList) {
                    const HBITMAP bitmap = CreatePreviewSwatch(dc, color, swatchSize);
                    if(bitmap) {
                        const int position = m_roleImages.Add(bitmap, static_cast<HBITMAP>(NULL));
                        if(position >= 0) icon = position;
                        ::DeleteObject(bitmap);
                    }
                }
                RoleRow(role, context) = InsertTreeItem(m_roleTree, m_roleGroups[group], label, role, icon);
            }
            if(m_roleGroups[group] && (m_roleTreeFiltered || !m_roleGroupCollapsed[group]))
                TreeView_Expand(m_roleTree, m_roleGroups[group], TVE_EXPAND);
        }
        if(dc) ::ReleaseDC(m_roleTree, dc);
        SelectRoleRow(CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel(), false);
        if(redraw) ::SendMessageW(m_roleTree, WM_SETREDRAW, TRUE, 0);
        m_rebuildingRoles = false;
        ::InvalidateRect(m_roleTree, NULL, FALSE);
    }

    LRESULT OnRoleFilterChanged(WORD, WORD, HWND, BOOL&)
    {
        RefreshRoleTree();
        return 0;
    }

    LRESULT OnRoleTreeSelection(int, LPNMHDR header, BOOL&)
    {
        const auto* change = reinterpret_cast<const NMTREEVIEWW*>(header);
        const LPARAM role = change->itemNew.lParam;
        if(!m_rebuildingRoles && change->itemNew.hItem && role >= 0 && role < kDesignerRoleCount) {
            BOOL handled = FALSE;
            const auto parent = TreeView_GetParent(m_roleTree, change->itemNew.hItem);
            const auto group = parent == m_roleGroups[BookDescription] ? BookDescription :
                parent == m_roleGroups[FindReplace] ? FindReplace : RoleGroupCount;
            OnPreviewSelect(kPreviewSelect, static_cast<WPARAM>(role), group, handled);
        }
        return 0;
    }
    void RefreshThemeDetails(bool force = false)
    {
        const auto* palette = CurrentCustomPalette();
        const int row = m_page.m_acceptedPaletteIndex;
        const auto* complex = CurrentComplexTheme();
        const std::wstring id = complex ? L"complex:" + complex->id : palette ? palette->id : std::wstring();
        if(!force && m_detailsRow == row && m_detailsId == id) return;
        m_detailsRow = row;
        m_detailsId = id;
        if(complex) {
            const PaletteDetails::Values values = {complex->name.c_str(), complex->author.c_str(),
                PaletteDetails::DisplayDescription(complex->description)};
            values.Show(m_hWnd, false);
        } else if(palette) PaletteDetails::Values::FromPalette(*palette).Show(m_hWnd, false);
        else {
            PaletteDetails::Values values;
            if(row >= 0) m_page.m_interfacePalette.GetLBText(row, values.name);
            values.Show(m_hWnd, true);
        }
    }

    bool StageComplexDetails(const PaletteDetails::Values& values)
    {
        const auto* theme = CurrentComplexTheme();
        if(!theme) return false;
        if(values.name == theme->name.c_str() && values.author == theme->author.c_str() &&
            values.description == PaletteDetails::DisplayDescription(theme->description)) return true;
        CString title = values.name;
        title.Trim();
        if(title.CompareNoCase(theme->name.c_str()) != 0 && m_page.ComplexThemeNameInUse(title, theme->id)) return false;
        auto candidate = *theme;
        candidate.name = title.GetString();
        candidate.author = values.author.GetString();
        if(values.description != PaletteDetails::DisplayDescription(theme->description)) {
            CString description = values.description;
            description.Replace(L"\r\n", L"\n");
            candidate.description = description.GetString();
        }
        std::wstring json, error;
        if(!ComplexThemes::Serialize(candidate, json, error)) return false;
        m_page.m_complexThemes[m_complexIndex] = std::move(candidate);
        return true;
    }

    bool FlushThemeDetails()
    {
        const auto* complex = CurrentComplexTheme();
        const auto* palette = CurrentCustomPalette();
        if(complex ? m_detailsId != L"complex:" + complex->id : !palette || m_detailsId != palette->id) return true;
        const auto values = PaletteDetails::Values::Read(m_hWnd);
        if(complex ? StageComplexDetails(values) : values.Apply(m_page, *palette)) {
            RefreshThemeDetails(true);
            return true;
        }
        PaletteDetails::WarnInvalid(m_hWnd);
        auto name = GetDlgItem(IDC_PALETTE_DETAILS_NAME);
        if(name.IsWindowVisible()) name.SetFocus();
        return false;
    }

    int SelectedThemeRow() const
    {
        return CurrentComplexTheme() ? m_page.m_interfacePalette.GetCount() + m_complexIndex : m_page.m_acceptedPaletteIndex;
    }

    void SelectTheme(int row)
    {
        const int palettes = m_page.m_interfacePalette.GetCount();
        if(row < 0 || row >= palettes + static_cast<int>(m_page.m_complexThemes.size()) || row == SelectedThemeRow()) return;
        if(!FlushThemeDetails()) {
            RefreshThemeList();
            return;
        }
        if(row >= palettes) m_complexIndex = row - palettes;
        else {
            m_complexIndex = -1;
            if(row != m_page.m_acceptedPaletteIndex) {
                m_page.m_interfacePalette.SetCurSel(row);
                BOOL handled = FALSE;
                m_page.OnInterfacePaletteChanged(CBN_SELCHANGE, IDC_INTERFACE_PALETTE, m_page.m_interfacePalette, handled);
            }
        }
        UpdateXmlColors();
        ConfigureXmlSample();
        Refresh();
        FitLocalizedLayout(false);
    }

    LRESULT OnComplexVariantSelected(WORD, WORD, HWND, BOOL&)
    {
        const int selected = CComboBox(m_complexVariant).GetCurSel();
        if(selected >= 0 && selected <= static_cast<int>(ComplexThemes::Appearance::Dark) && CurrentComplexTheme()) {
            m_complexAppearance = static_cast<ComplexThemes::Appearance>(selected);
            UpdateXmlColors();
            ConfigureXmlSample();
            Refresh();
        }
        return 0;
    }

    LRESULT OnThemeSelected(WORD notification, WORD, HWND, BOOL&)
    {
        const CComboBox list(m_themeList);
        if(notification != CBN_SELCHANGE || !list.GetDroppedState())
            SelectTheme(list.GetCurSel());
        return 0;
    }

    LRESULT OnThemeTreeSelection(int, LPNMHDR header, BOOL&)
    {
        const auto* change = reinterpret_cast<const NMTREEVIEWW*>(header);
        if(!m_syncingThemes && change->itemNew.hItem)
            SelectTheme(static_cast<int>(change->itemNew.lParam));
        return 0;
    }
    UINT TrackButtonMenu(CMenu& menu, HWND button)
    {
        RECT bounds = {};
        ::GetWindowRect(button, &bounds);
        return ThemeManager::TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_RIGHTBUTTON,
            bounds.left, bounds.bottom, m_hWnd);
    }

    void SelectComplexAppearance(ComplexThemes::Appearance appearance)
    {
        CComboBox(m_complexVariant).SetCurSel(static_cast<int>(appearance));
        BOOL handled = FALSE;
        OnComplexVariantSelected(CBN_SELCHANGE, kComplexVariantId, m_complexVariant, handled);
    }

    bool ChangeVariant(bool dark, bool remove)
    {
        const auto* current = CurrentComplexTheme();
        if(!current) return false;
        auto& theme = m_page.m_complexThemes[m_complexIndex];
        auto& variant = dark ? theme.dark : theme.light;
        if(remove) {
            if(!theme.light || !theme.dark) return false;
            variant.reset();
        } else {
            if(variant) return false;
            variant.emplace().interfaceColors.emplace();
        }
        SelectComplexAppearance(dark != remove ? ComplexThemes::Appearance::Dark : ComplexThemes::Appearance::Light);
        return true;
    }

    LRESULT OnVariantActions(WORD, WORD, HWND, BOOL&)
    {
        if(!FlushThemeDetails()) return 0;
        const auto* theme = CurrentComplexTheme();
        if(!theme) return 0;
        CMenu menu;
        if(!menu.CreatePopupMenu()) return 0;
        if(!theme->light) menu.AppendMenu(MF_STRING, 1, FbeLoadRuntimeStringByKey(L"fbe.settings.palette.add_light", L"Add light variant"));
        if(!theme->dark) menu.AppendMenu(MF_STRING, 2, FbeLoadRuntimeStringByKey(L"fbe.settings.palette.add_dark", L"Add dark variant"));
        if(theme->light && theme->dark) {
            menu.AppendMenu(MF_STRING, 3, FbeLoadRuntimeStringByKey(L"fbe.settings.palette.remove_light", L"Remove light variant"));
            menu.AppendMenu(MF_STRING, 4, FbeLoadRuntimeStringByKey(L"fbe.settings.palette.remove_dark", L"Remove dark variant"));
        }
        const UINT choice = TrackButtonMenu(menu, m_variantActions);
        if(choice) ChangeVariant(choice == 2 || choice == 4, choice >= 3);
        return 0;
    }

    LRESULT OnNewTheme(WORD, WORD, HWND, BOOL&)
    {
        if(!FlushThemeDetails()) return 0;
        const auto* source = CurrentComplexTheme();
        CMenu menu;
        if(!menu.CreatePopupMenu()) return 0;
        const auto interfaceTitle = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.new_interface", L"New interface scheme…");
        const auto complexTitle = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.new_complex", L"New complex theme…");
        const auto copyTitle = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.copy_complex", L"Copy complex theme…");
        menu.AppendMenu(MF_STRING, 1, interfaceTitle);
        menu.AppendMenu(MF_STRING, 2, complexTitle);
        if(source) menu.AppendMenu(MF_STRING, 3, copyTitle);
        const UINT choice = TrackButtonMenu(menu, m_newTheme);
        if(choice == 1) {
            CPaletteCopyDialog dialog(m_page, true);
            if(dialog.DoModal(m_hWnd) == IDOK) {
                m_complexIndex = -1;
                UpdateXmlColors();
                ConfigureXmlSample();
                Refresh();
                FitLocalizedLayout(false);
            }
        } else if(choice == 2 || choice == 3) {
            const bool dark = choice == 3 ? CurrentComplexVariantIsDark() : ThemeManager::IsSystemDark();
            CPaletteCopyDialog dialog(m_page, choice == 2 ? complexTitle : copyTitle,
                FbeLoadRuntimeStringByKey(L"fbe.settings.palette.complex_name", L"Name of the complex theme:"),
                [&](const CString& name) { return m_page.StageComplexCreate(name, choice == 3 ? source : nullptr, dark); });
            if(dialog.DoModal(m_hWnd) == IDOK) {
                SelectTheme(m_page.m_interfacePalette.GetCount() + static_cast<int>(m_page.m_complexThemes.size()) - 1);
                SelectComplexAppearance(dark ? ComplexThemes::Appearance::Dark : ComplexThemes::Appearance::Light);
            }
        }
        return 0;
    }
    void DeleteSelectedComplexTheme()
    {
        const int index = m_complexIndex;
        m_page.m_complexThemes.erase(m_page.m_complexThemes.begin() + index);
        m_complexIndex = -1;
        m_detailsId.clear();
        if(!m_page.m_complexThemes.empty())
            SelectTheme(m_page.m_interfacePalette.GetCount() + min(index, static_cast<int>(m_page.m_complexThemes.size()) - 1));
        else {
            UpdateXmlColors();
            ConfigureXmlSample();
            Refresh();
            FitLocalizedLayout(false);
        }
    }

    LRESULT OnOpenThemeFolder(WORD, WORD, HWND, BOOL&)
    {
        std::wstring error;
        if(!ThemeManager::OpenCustomPaletteDirectory(m_hWnd, error))
            ThemeManager::MessageBox(m_hWnd, FbeLoadRuntimeStringByKey(L"fbe.settings.palette.theme_folder_error", L"Could not open the themes folder."),
                FbeLoadRuntimeStringByKey(L"fbe.settings.validation.caption", L"Settings"), MB_OK | MB_ICONWARNING);
        return 0;
    }
    void RefreshThemeList()
    {
        CComboBox list(m_themeList);
        const int palettes = m_page.m_interfacePalette.GetCount();
        const int count = palettes + static_cast<int>(m_page.m_complexThemes.size());
        const auto labelAt = [&](int row) {
            CString label;
            if(row < palettes) m_page.m_interfacePalette.GetLBText(row, label);
            else label = m_page.m_complexThemes[row - palettes].name.c_str();
            return label;
        };
        m_syncingThemes = true;
        if(count != list.GetCount() || palettes != m_themePaletteRows) {
            m_themePaletteRows = palettes;
            list.ResetContent();
            TreeView_DeleteAllItems(m_themeTree);
            CString builtin = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.group.builtin", L"Built-in themes");
            CString custom = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.group.custom", L"Custom themes");
            HTREEITEM builtinRoot = InsertTreeItem(m_themeTree, TVI_ROOT, builtin, -1, I_IMAGENONE);
            HTREEITEM customRoot = InsertTreeItem(m_themeTree, TVI_ROOT, custom, -1, I_IMAGENONE);
            HTREEITEM complexRoot = nullptr;
            if(palettes < count) {
                CString complex = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.group.complex", L"Complex themes");
                complexRoot = InsertTreeItem(m_themeTree, TVI_ROOT, complex, -1, I_IMAGENONE);
            }
            m_themeItems.clear();
            for(int row = 0; row < count; ++row) {
                CString label = labelAt(row);
                list.AddString(label);
                HTREEITEM root = row >= palettes ? complexRoot : row >= INTERFACE_PALETTE_COUNT ? customRoot : builtinRoot;
                m_themeItems.push_back(root ? InsertTreeItem(m_themeTree, root, label, row, I_IMAGENONE) : nullptr);
            }
            if(builtinRoot) TreeView_Expand(m_themeTree, builtinRoot, TVE_EXPAND);
            if(customRoot) TreeView_Expand(m_themeTree, customRoot, TVE_EXPAND);
            if(complexRoot) TreeView_Expand(m_themeTree, complexRoot, TVE_EXPAND);
        } else {
            for(int row = 0; row < count; ++row) {
                CString label = labelAt(row), current;
                list.GetLBText(row, current);
                if(label == current) continue;
                list.DeleteString(row);
                list.InsertString(row, label);
                if(row < static_cast<int>(m_themeItems.size()) && m_themeItems[row]) {
                    TVITEMW item = {};
                    item.hItem = m_themeItems[row];
                    item.mask = TVIF_TEXT;
                    item.pszText = const_cast<LPWSTR>(label.GetString());
                    TreeView_SetItem(m_themeTree, &item);
                }
            }
        }
        const int accepted = SelectedThemeRow();
        list.SetCurSel(accepted);
        if(accepted >= 0 && accepted < static_cast<int>(m_themeItems.size()) &&
            m_themeItems[accepted] && TreeView_GetSelection(m_themeTree) != m_themeItems[accepted]) {
            TreeView_EnsureVisible(m_themeTree, m_themeItems[accepted]);
            TreeView_SelectItem(m_themeTree, m_themeItems[accepted]);
        }
        m_syncingThemes = false;
    }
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
        RefreshRoleTree();
    }
    bool HasBothVariants() const
    {
        const auto* theme = CurrentComplexTheme();
        return theme && theme->light && theme->dark;
    }

    COLORREF ResolvedVariantColor(const ComplexThemes::Variant& variant, bool dark, int role) const
    {
        if(IsBodyRole(role)) return BodyRoleColor(ResolveBodyDraft(BodyVariantOverrides(&variant)), role);
        if(IsXmlRole(role)) {
            const auto token = XmlRepresentative(role);
            if(ThemeManager::IsHighContrast()) return XmlRoleColor(m_xmlConfig, role);
            if(variant.xml && variant.xml->colors[token]) return *variant.xml->colors[token];
            const CString id = XmlBaseId(variant);
            if(!id.IsEmpty()) return XmlBaseColor(id, static_cast<XmlSrcStyleToken>(token));
            const auto config = m_page.m_sourcePage ? m_page.m_sourcePage->SelectedPreviewConfiguration(m_xmlDraft) : _Settings.XmlEditorConfig();
            return config.colors[token];
        }
        COLORREF colors[THEME_COLOR_COUNT] = {};
        PreviewInterfaceVariant(colors, &variant, dark);
        return colors[role];
    }

    void RefreshVariantColors(int role)
    {
        if(!m_variantColors || !HasBothVariants()) return;
        const auto* theme = CurrentComplexTheme();
        const COLORREF light = ResolvedVariantColor(*theme->light, false, role);
        const COLORREF dark = ResolvedVariantColor(*theme->dark, true, role);
        const auto lightLabel = FbeLoadRuntimeStringByKey(L"fbe.settings.interface_theme.light", L"Light");
        const auto darkLabel = FbeLoadRuntimeStringByKey(L"fbe.settings.interface_theme.dark", L"Dark");
        CString values;
        values.Format(L"%s  #%02X%02X%02X     %s  #%02X%02X%02X", lightLabel.GetString(),
            GetRValue(light), GetGValue(light), GetBValue(light), darkLabel.GetString(), GetRValue(dark), GetGValue(dark), GetBValue(dark));
        ::SetWindowTextW(m_variantColors, values);
        m_tooltips.UpdateText(m_variantColors, values);
    }

    void RefreshColorInfo()
    {
        const int role = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel();
        if(role < 0 || role >= kDesignerRoleCount) return;
        const bool bodyRole = IsBodyRole(role), xmlRole = IsXmlRole(role);
        const bool editable = CurrentComplexTheme() ? EditableComplexVariant() && !ThemeManager::IsHighContrast() :
            (bodyRole || xmlRole ? (bodyRole ? m_page.m_editorPage != nullptr : m_page.m_sourcePage != nullptr) &&
                !ThemeManager::IsHighContrast() : CurrentCustomPalette() != nullptr);
        for(int id : {IDC_PALETTE_CHOOSE_COLOR, IDC_PALETTE_RESET_COLOR, kHexId}) GetDlgItem(id).EnableWindow(editable);
        ::EnableWindow(m_recent, editable && !m_recentColors.empty());
        const auto resetText = bodyRole ? FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_setting_next.color_automatic", L"Automatic") :
            ThemeManager::SupportsAutomaticPaletteColor(static_cast<ThemeColorRole>(role)) ?
                FbeLoadRuntimeStringByKey(L"fbe.settings.palette.colour_source", L"Colour source…") :
                FbeLoadRuntimeStringByKey(L"fbe.settings.palette.reset_color", L"Use base colour");
        SetDlgItemText(IDC_PALETTE_RESET_COLOR, resetText);
        const CString description = RoleDescription(role);
        if(m_roleDescription) {
            CString usage = description;
            for(RoleGroup group : {BookDescription, FindReplace})
                if(RoleUsedInContext(role, group)) usage += L"\n" + ContextGroupName(group);
            ::SetWindowTextW(m_roleDescription, description);
            m_tooltips.UpdateText(m_roleDescription, usage);
        }
        COLORREF colors[THEME_COLOR_COUNT] = {}; PreviewColors(colors);
        const auto body = BodySampleColors();
        const COLORREF current = PreviewRoleColor(role, colors);
        m_currentColor = m_baseColor = current;
        CString value; value.Format(L"#%02X%02X%02X", GetRValue(current), GetGValue(current), GetBValue(current));
        m_updatingHex = true; ::SetWindowTextW(m_hex, value); m_updatingHex = false;
        const int index = m_page.m_acceptedPaletteIndex - INTERFACE_PALETTE_COUNT;
        CString info, contrast;
        if(bodyRole) {
            m_baseColor = AutomaticBodyRoleColor(role);
            info.Format(L"%s  #%02X%02X%02X  %s",
                FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_setting_next.color_automatic", L"Automatic").GetString(),
                GetRValue(m_baseColor), GetGValue(m_baseColor), GetBValue(m_baseColor), RoleOrigin(role).GetString());
            if(EditorBackgrounds::HasLowTextContrast(body.foreground, body.background))
                contrast = FbeLoadRuntimeStringByKey(L"fbe.settings.editor.low_contrast", L"Preview — low text contrast");
        } else if(xmlRole) {
            m_baseColor = XmlRoleColor(m_xmlBase, role);
            info.Format(L"%s  #%02X%02X%02X  %s",
                FbeLoadRuntimeStringByKey(L"fbe.settings.palette.base_color", L"Base:").GetString(),
                GetRValue(m_baseColor), GetGValue(m_baseColor), GetBValue(m_baseColor), RoleOrigin(role).GetString());
            const auto token = XmlRepresentative(role);
            COLORREF foreground = current;
            COLORREF background = XmlRoleColor(m_xmlConfig, XmlInspectorRole(SourceEditorColorEditorBackground));
            if(token == SourceEditorColorEditorBackground || token == SourceEditorColorCurrentLineBackground) {
                foreground = XmlRoleColor(m_xmlConfig, XmlInspectorRole(SourceEditorColorXmlText));
                background = current;
            } else if(token == SourceEditorColorSelectionForeground || token == SourceEditorColorSelectionBackground) {
                foreground = XmlRoleColor(m_xmlConfig, XmlInspectorRole(SourceEditorColorSelectionForeground));
                background = XmlRoleColor(m_xmlConfig, XmlInspectorRole(SourceEditorColorSelectionBackground));
            }
            if(token != SourceEditorColorMatchingTagBackground && token != SourceEditorColorMatchingTagBorder &&
                token != SourceEditorColorCaret && token != SourceEditorColorXmlWarning &&
                EditorBackgrounds::HasLowTextContrast(foreground, background))
                contrast = FbeLoadRuntimeStringByKey(L"fbe.settings.editor.low_contrast", L"Preview — low text contrast");
        } else if(const auto* variant = CurrentComplexVariant(); variant && variant->interfaceColors) {
            PreviewColors(colors, true);
            m_baseColor = colors[role];
            info.Format(L"%s  #%02X%02X%02X  %s",
                FbeLoadRuntimeStringByKey(L"fbe.settings.palette.base_color", L"Base:").GetString(),
                GetRValue(m_baseColor), GetGValue(m_baseColor), GetBValue(m_baseColor), RoleOrigin(role).GetString());
        } else if(index >= 0 && index < static_cast<int>(m_page.m_customPalettes.size())) {
            ThemeManager::CustomPalette base = m_page.m_customPalettes[index];
            const bool dark = ThemeManager::UsesSystemDarkVariant(base);
            if(dark) base.systemDarkColors->present[role] = false;
            else base.present[role] = false;
            ThemeManager::PreviewColors(static_cast<InterfaceTheme>(m_page.m_acceptedThemeIndex), INTERFACE_PALETTE_CLASSIC, &base, colors);
            m_baseColor = colors[role];
            info.Format(L"%s  #%02X%02X%02X", static_cast<LPCWSTR>(FbeLoadRuntimeStringByKey(L"fbe.settings.palette.base_color", L"Base:")),
                GetRValue(colors[role]), GetGValue(colors[role]), GetBValue(colors[role]));
            info += L" ";
            info += RoleOrigin(role);
        }
        else info = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.base_color", L"Base:");
        if(!bodyRole && !xmlRole && !CurrentComplexTheme()) m_page.GetDlgItemText(IDC_PALETTE_CONTRAST, contrast);
        SetDlgItemText(IDC_PALETTE_CONTRAST, contrast);
        m_baseDescription = info;
        RefreshVariantColors(role);
        if(m_colorInfo) ::InvalidateRect(m_colorInfo, NULL, FALSE);
    }
    bool StageSelectedColor(int role, COLORREF color)
    {
        if(color == ThemeManager::AutomaticPaletteColor &&
            !ThemeManager::SupportsAutomaticPaletteColor(static_cast<ThemeColorRole>(role))) return false;
        if(CurrentComplexTheme()) {
            auto* variant = EditableComplexVariant();
            if(!variant || ThemeManager::IsHighContrast()) return false;
            const auto overrideColor = color == CLR_DEFAULT ? std::nullopt : std::optional<COLORREF>(color);
            if(IsXmlRole(role)) {
                if(!variant->xml && !overrideColor) return false;
                if(!variant->xml) variant->xml.emplace();
                auto& xml = *variant->xml;
                xml.colors[XmlRepresentative(role)] = overrideColor;
                if(!xml.baseId && std::none_of(xml.colors.begin(), xml.colors.end(), [](const auto& value) { return value.has_value(); }))
                    variant->xml.reset();
                UpdateXmlColors();
                ConfigureXmlSample();
            } else if(IsBodyRole(role)) {
                if(!variant->body) variant->body.emplace();
                auto& field = role == ThemeDesignerBodySample::Text ? variant->body->text : variant->body->background;
                field = color;
            } else {
                if(role < 0 || role >= THEME_COLOR_COUNT || (!variant->interfaceColors && !overrideColor)) return false;
                if(!variant->interfaceColors) variant->interfaceColors.emplace();
                (*variant->interfaceColors)[role] = overrideColor;
            }
            GetDlgItem(IDC_INTERFACE_PALETTE_COPY).EnableWindow(AvailableComplexComponents() != 0);
            return true;
        }
        if(IsXmlRole(role)) {
            if(role >= kFirstDetailedXmlRole || !m_page.m_sourcePage || ThemeManager::IsHighContrast()) return false;
            m_xmlDraft[role - kFirstXmlRole] = color;
            UpdateXmlColors();
            ConfigureXmlSample();
            return true;
        }
        if(IsBodyRole(role)) {
            if(!m_page.m_editorPage || ThemeManager::IsHighContrast()) return false;
            SetBodyColor(role, color);
            return true;
        }
        return role >= 0 && role < THEME_COLOR_COUNT &&
            m_page.StagePaletteColor(static_cast<ThemeColorRole>(role), color, color != CLR_DEFAULT);
    }

    LRESULT OnHexChanged(WORD, WORD, HWND, BOOL&)
    {
        if(m_updatingHex || !::IsWindowEnabled(m_hex)) return 0;
        wchar_t text[8] = {}; ::GetWindowTextW(m_hex, text, _countof(text));
        if(wcslen(text) != 7 || text[0] != L'#') return 0;
        unsigned value = 0;
        for(int i = 1; i < 7; ++i) {
            const wchar_t ch = text[i];
            const int digit = ch >= L'0' && ch <= L'9' ? ch - L'0' : ch >= L'a' && ch <= L'f' ? ch - L'a' + 10 : ch >= L'A' && ch <= L'F' ? ch - L'A' + 10 : -1;
            if(digit < 0) return 0;
            value = (value << 4) | static_cast<unsigned>(digit);
        }
        const int role = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel();
        const COLORREF color = RGB((value >> 16) & 255, (value >> 8) & 255, value & 255);
        if(StageSelectedColor(role, color)) {
            RecordRecent(color);
            DWORD start = 0, end = 0; ::SendMessageW(m_hex, EM_GETSEL, reinterpret_cast<WPARAM>(&start), reinterpret_cast<LPARAM>(&end));
            RefreshColorInfo();
            ::SendMessageW(m_hex, EM_SETSEL, start, end);
            RefreshRoleTree();
            if(m_preview) ::InvalidateRect(m_preview, NULL, FALSE);
        }
        return 0;
    }
    void RecordRecent(COLORREF color)
    {
        m_recentColors.erase(std::remove(m_recentColors.begin(), m_recentColors.end(), color), m_recentColors.end());
        m_recentColors.insert(m_recentColors.begin(), color);
        if(m_recentColors.size() > 6) m_recentColors.resize(6);
        ::SendMessageW(m_recent, CB_RESETCONTENT, 0, 0);
        for(COLORREF recent : m_recentColors) {
            CString label; label.Format(L"#%02X%02X%02X", GetRValue(recent), GetGValue(recent), GetBValue(recent));
            const LRESULT index = ::SendMessageW(m_recent, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.GetString()));
            if(index >= 0) ::SendMessageW(m_recent, CB_SETITEMDATA, static_cast<WPARAM>(index), recent);
        }
        ::SendMessageW(m_recent, CB_SETCURSEL, 0, 0);
        ::EnableWindow(m_recent, TRUE);
    }
    LRESULT OnRecentChanged(WORD, WORD, HWND, BOOL&)
    {
        const int selected = static_cast<int>(::SendMessageW(m_recent, CB_GETCURSEL, 0, 0));
        const int role = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel();
        if(selected >= 0) {
            const COLORREF color = static_cast<COLORREF>(::SendMessageW(m_recent, CB_GETITEMDATA, selected, 0));
            if(StageSelectedColor(role, color)) { RecordRecent(color); Refresh(); }
        }
        return 0;
    }
    LRESULT OnResetChanges(WORD, WORD, HWND, BOOL&)
    {
        m_page.m_customPalettes = m_startCustom; m_page.m_pendingPalettes = m_startPending;
        m_page.m_newPaletteIds = m_startNew; m_page.m_deletedPaletteIds = m_startDeleted;
        m_page.m_acceptedPaletteIndex = m_startAccepted; m_page.m_paletteChanged = m_startChanged;
        m_page.m_complexThemes = m_startComplex;
        m_complexIndex = -1;
        m_bodyDraft = m_bodyStart;
        m_xmlDraft = m_xmlStart;
        UpdateXmlColors();
        ConfigureXmlSample();
        m_page.m_interfacePalette.ResetContent();
        for(const CString& label : m_startLabels) m_page.m_interfacePalette.AddString(label);
        m_page.m_interfacePalette.SetCurSel(m_startAccepted);
        m_page.UpdatePaletteColorControls();
        m_page.GetDlgItem(IDC_APPEARANCE_ICON_PREVIEW).Invalidate();
        RefreshThemeDetails(true);
        Refresh();
        FitLocalizedLayout(false);
        return 0;
    }
    LRESULT OnHelp(WORD, WORD, HWND, BOOL&)
    {
        if(m_helpText) {
            const bool visible = (::GetWindowLongPtrW(m_helpText, GWL_STYLE) & WS_VISIBLE) != 0;
            ::ShowWindow(m_helpText, visible ? SW_HIDE : SW_SHOW);
            FitLocalizedLayout(false);
        }
        return 0;
    }
    LRESULT OnRoleChanged(WORD, WORD, HWND, BOOL& handled)
    {
        const int role = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel();
        return OnPreviewSelect(kPreviewSelect, static_cast<WPARAM>(role), PreviewRoleGroup(), handled);
    }
    LRESULT OnPreviewSelect(UINT, WPARAM role, LPARAM group, BOOL&)
    {
        if(!ColoursPageVisible()) {
            TabCtrl_SetCurSel(m_inspectorTabs, ColoursTab);
            FitLocalizedLayout(false);
        }
        if(role < kDesignerRoleCount) {
            m_selectedRoleGroup = group == BookDescription || group == FindReplace ? static_cast<RoleGroup>(group) : RoleGroupCount;
            CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).SetCurSel(static_cast<int>(role));
            if(role < THEME_COLOR_COUNT) m_page.m_paletteRole.SetCurSel(static_cast<int>(role));
            SelectRoleRow(static_cast<int>(role), true);
            RefreshColorInfo();
            if(m_preview) ::InvalidateRect(m_preview, NULL, FALSE);
        }
        return 0;
    }
    LRESULT OnAction(WORD, WORD id, HWND control, BOOL&)
    {
        if(const auto* complex = CurrentComplexTheme(); complex && id == IDC_PALETTE_EXPORT) {
            if(!FlushThemeDetails()) return 0;
            RefreshThemeList();
            const CString filter = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.complex_filter", L"Complex themes (*.fbestyle)");
            const COMDLG_FILTERSPEC filters[] = {{filter, L"*.fbestyle"}};
            ModernFileDialog::Request request;
            request.save = true; request.pathMustExist = true; request.overwritePrompt = true;
            request.defaultExtension = L"fbestyle"; request.initialFileName = complex->id + L".fbestyle";
            request.filters = filters; request.filterCount = _countof(filters);
            const auto result = ModernFileDialog::Show(m_hWnd, request);
            if(result.outcome != ModernFileDialog::Outcome::Cancelled) {
                std::wstring error;
                if(result.outcome != ModernFileDialog::Outcome::Accepted || result.paths.empty() ||
                    !ComplexThemes::Export(result.paths.front().c_str(), *complex, true, error)) {
                    CString caption = FbeLoadRuntimeStringByKey(L"fbe.settings.validation.caption", L"Settings");
                    CString message = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.complex_export_failed", L"Could not export the complex theme.");
                    if(!error.empty()) { message += L"\n\n"; message += error.c_str(); }
                    MessageBox(message, caption, MB_OK | MB_ICONERROR);
                }
            }
            return 0;
        }
        if(id == IDC_PALETTE_DELETE && CurrentComplexTheme()) {
            const CString question = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.complex_delete_confirm", L"Delete the selected complex theme?");
            if(MessageBox(question, CurrentComplexTheme()->name.c_str(), MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES)
                DeleteSelectedComplexTheme();
            return 0;
        }
        if(id == IDC_PALETTE_RENAME) {
            const auto* palette = CurrentCustomPalette();
            const auto* theme = CurrentComplexTheme();
            if(!palette && !theme) return 0;
            auto name = GetDlgItem(IDC_PALETTE_DETAILS_NAME);
            if(name.IsWindowVisible()) {
                name.SetFocus();
                ::SendMessageW(name, EM_SETSEL, 0, -1);
            } else {
                CPaletteDetailsDialog dialog(PaletteDetails::Values::Read(m_hWnd),
                    [&](const PaletteDetails::Values& values) {
                        return theme ? StageComplexDetails(values) : values.Apply(m_page, *palette);
                    });
                if(dialog.DoModal(m_hWnd) == IDOK) {
                    RefreshThemeDetails(true);
                    Refresh();
                }
            }
            return 0;
        }
        if((id == IDC_INTERFACE_PALETTE_COPY || id == IDC_PALETTE_EXPORT || id == IDC_PALETTE_IMPORT) &&
            !FlushThemeDetails()) return 0;
        if(id == IDC_INTERFACE_PALETTE_COPY && CurrentComplexTheme()) {
            CComplexThemeComponentsDialog chooser(AvailableComplexComponents());
            if(chooser.DoModal(m_hWnd) != IDOK) return 0;
            CString error;
            if(ApplyComplexComponents(chooser.selected, error)) return CloseManager(IDOK);
            CString message = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.complex_apply_failed", L"Could not apply the theme components.");
            if(!error.IsEmpty()) message += CString(L"\n\n") + error;
            MessageBox(message, FbeLoadRuntimeStringByKey(L"fbe.settings.validation.caption", L"Settings"), MB_OK | MB_ICONWARNING);
            return 0;
        }
        const int selected = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel();
        if(id == IDC_PALETTE_RESET_COLOR && ThemeManager::SupportsAutomaticPaletteColor(static_cast<ThemeColorRole>(selected))) {
            const auto value = InterfaceOverride(selected);
            CMenu menu;
            if(menu.CreatePopupMenu()) {
                menu.AppendMenu(MF_STRING | (!value ? MF_CHECKED : 0), 1,
                    FbeLoadRuntimeStringByKey(L"fbe.settings.palette.reset_color", L"Use base colour"));
                menu.AppendMenu(MF_STRING | (value == ThemeManager::AutomaticPaletteColor ? MF_CHECKED : 0), 2,
                    FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_setting_next.color_automatic", L"Automatic"));
                const UINT choice = TrackButtonMenu(menu, GetDlgItem(IDC_PALETTE_RESET_COLOR));
                if(choice && StageSelectedColor(selected, choice == 2 ? ThemeManager::AutomaticPaletteColor : CLR_DEFAULT)) Refresh();
            }
            return 0;
        }
        if((CurrentComplexTheme() || IsBodyRole(selected) || IsXmlRole(selected)) &&
            (id == IDC_PALETTE_CHOOSE_COLOR || id == IDC_PALETTE_RESET_COLOR)) {
            if(id == IDC_PALETTE_RESET_COLOR) StageSelectedColor(selected, CLR_DEFAULT);
            else {
                COLORREF colors[THEME_COLOR_COUNT] = {};
                PreviewColors(colors);
                COLORREF color = PreviewRoleColor(selected, colors);
                if(ChooseThemeColor(m_hWnd, color) && StageSelectedColor(selected, color)) RecordRecent(color);
            }
            Refresh();
            return 0;
        }
        COLORREF before[THEME_COLOR_COUNT] = {}; PreviewColors(before);
        const int role = m_page.m_paletteRole.GetCurSel();
        BOOL handled = FALSE;
        const size_t complexBefore = m_page.m_complexThemes.size();
        const int palettesBefore = m_page.m_interfacePalette.GetCount();
        switch(id) {
        case IDC_INTERFACE_PALETTE_COPY: m_page.OnCopyPalette(BN_CLICKED, id, control, handled); break;
        case IDC_PALETTE_IMPORT: m_page.OnImportPalette(BN_CLICKED, id, control, handled); break;
        case IDC_PALETTE_EXPORT: m_page.OnExportPalette(BN_CLICKED, id, control, handled); break;
        case IDC_PALETTE_DELETE: m_page.OnDeletePalette(BN_CLICKED, id, control, handled); break;
        case IDC_PALETTE_CHOOSE_COLOR: m_page.OnChoosePaletteColor(BN_CLICKED, id, control, handled); break;
        case IDC_PALETTE_RESET_COLOR: m_page.OnResetPaletteColor(BN_CLICKED, id, control, handled); break;
        }
        if(id == IDC_PALETTE_IMPORT) {
            if(m_page.m_complexThemes.size() > complexBefore)
                SelectTheme(m_page.m_interfacePalette.GetCount() + static_cast<int>(m_page.m_complexThemes.size()) - 1);
            else if(palettesBefore < m_page.m_interfacePalette.GetCount() && CurrentComplexTheme()) {
                m_complexIndex = -1;
                UpdateXmlColors();
                ConfigureXmlSample();
                FitLocalizedLayout(false);
            }
        }
        if(id == IDC_PALETTE_CHOOSE_COLOR && role >= 0 && role < THEME_COLOR_COUNT) {
            COLORREF after[THEME_COLOR_COUNT] = {}; PreviewColors(after);
            if(after[role] != before[role]) RecordRecent(after[role]);
        }
        Refresh(); return 0;
    }
    bool VerifyInteractivePreview(PreviewView view, int x, int y, ThemeColorRole expected)
    {
        const int original = static_cast<int>(::SendMessageW(m_previewMode, CB_GETCURSEL, 0, 0));
        const int role = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel();
        BOOL handled = FALSE;
        if(::IsWindowVisible(m_previewTabs)) {
            TabCtrl_SetCurSel(m_previewTabs, view);
            NMHDR notice = {m_previewTabs, kPreviewTabsId, TCN_SELCHANGE};
            ::SendMessageW(m_hWnd, WM_NOTIFY, kPreviewTabsId, reinterpret_cast<LPARAM>(&notice));
        } else {
            ::SendMessageW(m_previewMode, CB_SETCURSEL, view, 0);
            OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
        }
        RECT canvas = {};
        ::GetClientRect(m_preview, &canvas);
        const POINT sample = {MulDiv(canvas.right, x, 1000), MulDiv(canvas.bottom, y, 600)};
        const auto parts = CurrentPreviewParts();
        const int hit = PreviewHitTest(sample, parts);
        COLORREF before[THEME_COLOR_COUNT] = {}, after[THEME_COLOR_COUNT] = {};
        PreviewColors(before);
        const auto group = PreviewRoleGroup();
        if(IsContextGroup(group)) ::SetWindowTextW(m_roleFilter, L"no-matching-role");
        ::SendMessageW(m_preview, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(sample.x, sample.y));
        PreviewColors(after);
        const POINT fixedMatch = {MulDiv(canvas.right, 170, 1000), MulDiv(canvas.bottom, 328, 600)};
        const bool valid = PreviewMode() == view && TabCtrl_GetCurSel(m_previewTabs) == view &&
            hit >= 0 && parts[hit].role == expected &&
            CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel() == expected &&
            (!IsContextGroup(group) || (TreeView_GetSelection(m_roleTree) == RoleRow(expected, group) &&
                RoleRow(expected, group) != nullptr && ::GetWindowTextLengthW(m_roleFilter) == 0 &&
                m_tooltips.RegisteredText(m_roleDescription).Find(ContextGroupName(group)) >= 0)) &&
            (view != Search || PreviewHitTest(fixedMatch, parts) == -1) &&
            std::equal(std::begin(before), std::end(before), std::begin(after));
        ::SendMessageW(m_previewMode, CB_SETCURSEL, original, 0);
        OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
        ::SendMessageW(m_hWnd, kPreviewSelect, role, 0);
        return valid;
    }

    bool VerifyInteractivePreviews()
    {
        return VerifyInteractivePreview(Dialogs, 500, 412, THEME_COLOR_WARNING) &&
            VerifyInteractivePreview(Description, 312, 151, UsesClassicDescription() ? THEME_COLOR_FOCUS : THEME_COLOR_BORDER) &&
            VerifyInteractivePreview(Search, 500, 330, THEME_COLOR_SELECTION_TEXT);
    }

    bool VerifyReadOnlyPreviews()
    {
        const int original = static_cast<int>(::SendMessageW(m_previewMode, CB_GETCURSEL, 0, 0));
        const int selected = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel();
        BOOL handled = FALSE;
        ::SendMessageW(m_previewMode, CB_SETCURSEL, Body, 0);
        OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
        RECT client = {};
        ::GetClientRect(m_preview, &client);
        CImage image;
        bool validBody = false;
        if(image.Create(client.right, client.bottom, 24)) {
            HDC dc = image.GetDC();
            if(dc) {
                PaintPreview(dc);
                const auto parts = CurrentPreviewParts();
                validBody = PreviewMode() == Body && parts.size() > 1 &&
                    ::GetPixel(dc, 2, 2) == BodySampleColors().background;
                if(parts.size() > 1) {
                    const RECT text = parts[1].rect;
                    const POINT point = {(text.left + text.right) / 2, (text.top + text.bottom) / 2};
                    const int hit = PreviewHitTest(point, parts);
                    const bool link = hit > 0 && parts[hit].role == ThemeDesignerBodySample::Text &&
                        PreviewElementRoles(parts, hit) == std::vector<int>{ThemeDesignerBodySample::Text, ThemeDesignerBodySample::Background};
                    POINT screen = point;
                    ::ClientToScreen(m_preview, &screen);
                    validBody = link && ShowPreviewTip(screen, parts[hit]) && validBody;
                    ClearPreviewHover();
                    ::SendMessageW(m_preview, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(point.x, point.y));
                    validBody = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel() == ThemeDesignerBodySample::Text &&
                        m_roleItems[ThemeDesignerBodySample::Text] && validBody;
                    if(m_page.m_editorPage && !ThemeManager::IsHighContrast()) {
                        const DWORD originalColor = _Settings.GetColorFG();
                        ::SetWindowTextW(m_hex, L"#234567");
                        validBody = BodySampleColors().foreground == RGB(0x23,0x45,0x67) &&
                            _Settings.GetColorFG() == originalColor && validBody;
                        OnAction(BN_CLICKED, IDC_PALETTE_RESET_COLOR, nullptr, handled);
                        validBody = m_bodyDraft.foreground == CLR_DEFAULT &&
                            BodySampleColors().foreground == AutomaticBodyRoleColor(ThemeDesignerBodySample::Text) && validBody;
                    }
                }
                image.ReleaseDC();
            }
        }

        ::SendMessageW(m_previewMode, CB_SETCURSEL, Xml, 0);
        OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
        const auto& editor = m_xmlSample.Editor();
        bool validXml = false;
        if(editor.IsWindow()) {
            const auto originalLength = editor.Send(SCI_GETLENGTH);
            const auto anchor = editor.Send(SCI_GETANCHOR);
            const auto caret = editor.Send(SCI_GETCURRENTPOS);
            editor.Send(SCI_REPLACESEL, 0, reinterpret_cast<sptr_t>("unexpected edit"));
            validXml = PreviewMode() == Xml && ::IsWindowVisible(editor.Handle()) && !::IsWindowVisible(m_preview) &&
                editor.Send(SCI_GETREADONLY) && editor.Send(SCI_GETLENGTH) == originalLength && originalLength > 0 &&
                editor.Send(SCI_GETMARGINWIDTHN, 0) > 0 &&
                anchor != caret &&
                editor.Send(SCI_STYLEGETBACK, STYLE_DEFAULT) == static_cast<sptr_t>(
                    ThemeManager::IsHighContrast() ? ::GetSysColor(COLOR_WINDOW) : m_xmlConfig.colors[SourceEditorColorEditorBackground]);
            // Scintilla collapses its sample selection even when the document
            // refuses the edit. Preserve the selection shown by this preview.
            editor.Send(SCI_SETSEL, static_cast<uptr_t>(anchor), caret);
            if(m_page.m_sourcePage && !ThemeManager::IsHighContrast()) {
                const auto before = m_page.m_sourcePage->SelectedColorOverrides();
                constexpr int tagRole = kFirstXmlRole + XML_SRC_COLOR_TAG;
                bool hitTag = false;
                for(sptr_t pos = 0; pos < originalLength && !hitTag; ++pos) {
                    const int style = static_cast<int>(editor.Send(SCI_GETSTYLEAT, pos));
                    if(SourceEditorControl::LexicalColorRole(style) != SourceEditorColorXmlTagName) continue;
                    const POINT point = {static_cast<LONG>(editor.Send(SCI_POINTXFROMPOSITION, 0, pos)) + 2,
                        static_cast<LONG>(editor.Send(SCI_POINTYFROMPOSITION, 0, pos)) + 4};
                    const auto parts = PartsAtPoint(editor.Handle(), point);
                    const int hit = PreviewHitTest(point, parts);
                    if(hit < 0 || parts[hit].role != tagRole) continue;
                    hitTag = true;
                    POINT screen = point;
                    ::ClientToScreen(editor.Handle(), &screen);
                    validXml = ShowPreviewTip(screen, parts[hit]) && validXml;
                    ClearPreviewHover();
                    ::SendMessageW(editor.Handle(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(point.x, point.y));
                    validXml = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel() == tagRole &&
                        m_roleItems[tagRole] && editor.Send(SCI_GETANCHOR) == anchor && editor.Send(SCI_GETCURRENTPOS) == caret && validXml;
                    ::SetWindowTextW(m_hex, L"#6249A2");
                    validXml = static_cast<COLORREF>(editor.Send(SCI_STYLEGETFORE, style)) == RGB(0x62,0x49,0xA2) &&
                        before == m_page.m_sourcePage->SelectedColorOverrides() && validXml;
                    OnAction(BN_CLICKED, IDC_PALETTE_RESET_COLOR, nullptr, handled);
                    validXml = m_xmlDraft[XML_SRC_COLOR_TAG] == CLR_DEFAULT &&
                        static_cast<COLORREF>(editor.Send(SCI_STYLEGETFORE, style)) == m_xmlBase.colors[SourceEditorColorXmlTagName] && validXml;
                }
                validXml = hitTag && validXml;
            }
        }
        ::SendMessageW(m_previewMode, CB_SETCURSEL, original, 0);
        OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
        OnPreviewSelect(kPreviewSelect, static_cast<WPARAM>(selected), 0, handled);
        return validBody && validXml;
    }

    bool VerifyPaneDividers()
    {
        RECT original = {};
        ::GetWindowRect(m_hWnd, &original);
        MONITORINFO monitor = {sizeof(monitor)};
        if(!::GetMonitorInfoW(::MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST), &monitor)) return false;
        const int savedThemes = m_panePreference[0], savedInspector = m_panePreference[1];
        const int expanded = monitor.rcWork.right - monitor.rcWork.left;
        const int expandedHeight = monitor.rcWork.bottom - monitor.rcWork.top;
        ::SetWindowPos(m_hWnd, NULL, 0, 0, expanded, expandedHeight, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        bool valid = true;
        if(m_rolesBesidePreview) {
            const int accepted = m_page.m_acceptedPaletteIndex;
            const int other = accepted == 0 ? 1 : 0;
            const bool haveThemes = accepted >= 0 && accepted < static_cast<int>(m_themeItems.size()) &&
                other < static_cast<int>(m_themeItems.size()) && m_themeItems[accepted] && m_themeItems[other];
            valid = haveThemes && ::IsWindowVisible(m_themeTree) && ::IsWindowVisible(m_themePath) &&
                !::IsWindowVisible(m_themeList) && VerifyInteractivePreviews();
            if(haveThemes) {
                COLORREF originalColors[THEME_COLOR_COUNT] = {}, restoredColors[THEME_COLOR_COUNT] = {};
                PreviewColors(originalColors);
                const HTREEITEM acceptedParent = TreeView_GetParent(m_themeTree, m_themeItems[accepted]);
                const HTREEITEM builtinRoot = TreeView_GetRoot(m_themeTree);
                const HTREEITEM customRoot = TreeView_GetNextSibling(m_themeTree, builtinRoot);
                valid = acceptedParent == (accepted < INTERFACE_PALETTE_COUNT ? builtinRoot : customRoot) &&
                    builtinRoot && customRoot && valid;
                const auto name = GetDlgItem(IDC_PALETTE_DETAILS_NAME);
                const auto author = GetDlgItem(IDC_PALETTE_DETAILS_AUTHOR);
                const auto description = GetDlgItem(IDC_PALETTE_DETAILS_DESCRIPTION);
                const bool verifyDetails = name.IsWindowVisible() && CurrentCustomPalette();
                const auto originalDetails = PaletteDetails::Values::Read(m_hWnd);
                if(verifyDetails) {
                    const PaletteDetails::Values edited = {L"Проверка оформления", L"Автор", L"Первая строка\r\nВторая строка"};
                    edited.Show(m_hWnd, false);
                    RECT preview = {}, field = {}, filter = {};
                    ::GetWindowRect(m_preview, &preview);
                    ::GetWindowRect(description, &field);
                    ::GetWindowRect(m_roleFilter, &filter);
                    valid = author.IsWindowVisible() && description.IsWindowVisible() &&
                        field.right < preview.left && field.bottom <= filter.top && valid;
                    ::SetWindowPos(m_hWnd, NULL, 0, 0, expanded, UiMetrics::ScaleForDpi(300, UiMetrics::DpiForWindow(m_hWnd)),
                        SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                    valid = !name.IsWindowVisible() && PaletteDetails::Values::Read(m_hWnd).description == edited.description && valid;
                    ::SetWindowPos(m_hWnd, NULL, 0, 0, expanded, expandedHeight, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                }
                TreeView_SelectItem(m_themeTree, m_themeItems[other]);
                valid = m_page.m_acceptedPaletteIndex == other && valid;
                if(verifyDetails) valid = (name.GetStyle() & ES_READONLY) && valid;
                TreeView_SelectItem(m_themeTree, m_themeItems[accepted]);
                if(verifyDetails) {
                    const auto values = PaletteDetails::Values::Read(m_hWnd);
                    const auto* palette = CurrentCustomPalette();
                    valid = name.IsWindowVisible() && !(name.GetStyle() & ES_READONLY) && palette &&
                        values.name == L"Проверка оформления" && values.author == L"Автор" &&
                        values.description == L"Первая строка\r\nВторая строка" &&
                        palette->description == L"Первая строка\nВторая строка" && valid;
                    originalDetails.Show(m_hWnd, false);
                    valid = FlushThemeDetails() && valid;
                    Refresh();
                }
                PreviewColors(restoredColors);
                valid = m_page.m_acceptedPaletteIndex == accepted &&
                    std::equal(std::begin(originalColors), std::end(originalColors), std::begin(restoredColors)) && valid;
            }
            for(int pane = 0; pane < 2; ++pane) {
                HWND divider = m_paneDividers[pane];
                const int oldWidth = m_paneWidth[pane];
                const int otherWidth = m_paneWidth[1 - pane];
                const bool canGrow = oldWidth < m_paneMaximum[pane];
                const bool canShrink = oldWidth > m_paneMinimum[pane];
                valid = ::IsWindowVisible(divider) && valid;
                if(canGrow || canShrink) {
                    ::SendMessageW(divider, WM_KEYDOWN, canGrow ? VK_RIGHT : VK_LEFT, 0);
                    valid = (canGrow ? m_paneWidth[pane] > oldWidth : m_paneWidth[pane] < oldWidth) &&
                        m_paneWidth[1 - pane] == otherWidth && valid;
                }
            }
        }
        m_panePreference[0] = savedThemes;
        m_panePreference[1] = savedInspector;
        ::SetWindowPos(m_hWnd, NULL, 0, 0, original.right - original.left, original.bottom - original.top,
            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        FitLocalizedLayout(false);
        return valid;
    }

    bool VerifySimulatedDpiLayout()
    {
        RECT original = {}; ::GetWindowRect(m_hWnd, &original);
        const HFONT dialogFont = reinterpret_cast<HFONT>(::SendMessageW(m_hWnd, WM_GETFONT, 0, 0));
        std::vector<std::pair<HWND, HFONT>> fonts;
        for(HWND child = ::GetWindow(m_hWnd, GW_CHILD); child; child = ::GetWindow(child, GW_HWNDNEXT))
            fonts.emplace_back(child, reinterpret_cast<HFONT>(::SendMessageW(child, WM_GETFONT, 0, 0)));
        bool valid = true;
        UINT failedDpi = 0;
        for(UINT dpi : {96U, 120U, 144U, 192U}) {
            HFONT font = UiMetrics::CreateDialogFontForDpi(dpi);
            if(!font) { valid = false; failedDpi = dpi; break; }
            ::SendMessageW(m_hWnd, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
            for(const auto& item : fonts) ::SendMessageW(item.first, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
            m_testLayoutDpi = dpi; FitLocalizedLayout(true);
            RECT frame = {}, client = {}; ::GetWindowRect(m_hWnd, &frame); ::GetClientRect(m_hWnd, &client);
            bool fits = frame.right - frame.left <= 1366 && frame.bottom - frame.top <= 728;
            const int previousRole = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel();
            for(int role = 0; role < THEME_COLOR_COUNT; ++role) {
                ::SendMessageW(m_hWnd, kPreviewSelect, role, 0);
                wchar_t description[256] = {}; ::GetWindowTextW(m_roleDescription, description, _countof(description));
                RECT area = {}; ::GetClientRect(m_roleDescription, &area);
                HDC descriptionDc = ::GetDC(m_roleDescription);
                HGDIOBJ oldDescriptionFont = descriptionDc ? ::SelectObject(descriptionDc, font) : NULL;
                SIZE measured = {}; const bool measuredOk = descriptionDc && description[0] &&
                    ::GetTextExtentPoint32W(descriptionDc, description, static_cast<int>(wcslen(description)), &measured);
                if(oldDescriptionFont) ::SelectObject(descriptionDc, oldDescriptionFont);
                if(descriptionDc) ::ReleaseDC(m_roleDescription, descriptionDc);
                fits = measuredOk && measured.cx <= area.right && measured.cy <= area.bottom && fits;
            }
            ::SendMessageW(m_hWnd, kPreviewSelect, previousRole, 0);
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteDpiWidth", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(frame.right - frame.left)));
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteDpiHeight", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(frame.bottom - frame.top)));
            ::RemovePropW(m_page.m_hWnd, L"FBE.PaletteDpiControl");
            for(const auto& item : fonts) if(::IsWindowVisible(item.first)) {
                RECT bounds = {}; ::GetWindowRect(item.first, &bounds);
                ::MapWindowPoints(NULL, m_hWnd, reinterpret_cast<POINT*>(&bounds), 2);
                if(bounds.left < 0 || bounds.top < 0 || bounds.right > client.right || bounds.bottom > client.bottom)
                    ::SetPropW(m_page.m_hWnd, L"FBE.PaletteDpiControl", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(::GetDlgCtrlID(item.first))));
                fits = bounds.left >= 0 && bounds.top >= 0 && bounds.right <= client.right && bounds.bottom <= client.bottom && fits;
                if(item.first == m_paneDividers[0] || item.first == m_paneDividers[1]) continue;
                wchar_t kind[32] = {}; ::GetClassNameW(item.first, kind, _countof(kind));
                const bool button = _wcsicmp(kind, L"Button") == 0, label = _wcsicmp(kind, L"Static") == 0;
                const int length = ::GetWindowTextLengthW(item.first);
                if((button || label) && length > 0 && item.first != m_themePath) {
                    CString text; ::GetWindowTextW(item.first, text.GetBuffer(length + 1), length + 1); text.ReleaseBuffer();
                    HDC dc = ::GetDC(item.first); HGDIOBJ oldFont = dc ? ::SelectObject(dc, font) : NULL;
                    RECT measured = {0, 0, max(1, static_cast<int>(bounds.right - bounds.left)), 0};
                    const bool contrastLabel = ::GetDlgCtrlID(item.first) == IDC_PALETTE_CONTRAST;
                    const bool wrap = contrastLabel || item.first == m_builtinNote || item.first == m_helpText;
                    if(contrastLabel) {
                        text = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.contrast_low", L"Warning: some text may be difficult to read against its background.");
                        CString suggestion;
                        suggestion.Format(FbeLoadRuntimeStringByKey(L"fbe.settings.palette.contrast_suggestion", L"Try text %s on background %s."), L"#000000", L"#FFFFFF");
                        text += L" (1.00:1)\n"; text += suggestion;
                    }
                    if(dc) ::DrawTextW(dc, text, text.GetLength(), &measured, DT_CALCRECT | (wrap ? DT_WORDBREAK : DT_SINGLELINE));
                    if(oldFont) ::SelectObject(dc, oldFont); if(dc) ::ReleaseDC(item.first, dc);
                    const int inset = button ? UiMetrics::ScaleForDpi(12, dpi) : 0;
                    const bool textFits = measured.right + inset <= bounds.right - bounds.left && measured.bottom <= bounds.bottom - bounds.top;
                    if(!textFits) {
                        ::SetPropW(m_page.m_hWnd, L"FBE.PaletteDpiControl", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(::GetDlgCtrlID(item.first))));
                        ::SetPropW(m_page.m_hWnd, L"FBE.PaletteDpiTextWidth", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(measured.right + inset)));
                        ::SetPropW(m_page.m_hWnd, L"FBE.PaletteDpiTextHeight", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(measured.bottom)));
                        ::SetPropW(m_page.m_hWnd, L"FBE.PaletteDpiBoxWidth", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(bounds.right - bounds.left)));
                        ::SetPropW(m_page.m_hWnd, L"FBE.PaletteDpiBoxHeight", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(bounds.bottom - bounds.top)));
                    }
                    fits = textFits && fits;
                }
            }
            ::SendMessageW(m_hWnd, WM_SETFONT, reinterpret_cast<WPARAM>(dialogFont), FALSE);
            for(const auto& item : fonts) ::SendMessageW(item.first, WM_SETFONT, reinterpret_cast<WPARAM>(item.second), FALSE);
            ::DeleteObject(font);
            if(!fits) { valid = false; failedDpi = dpi; break; }
        }
        m_testLayoutDpi = 0; m_minTrack = {};
        ::SetWindowPos(m_hWnd, NULL, original.left, original.top, original.right - original.left, original.bottom - original.top, SWP_NOZORDER | SWP_NOACTIVATE);
        FitLocalizedLayout(true);
        ::SetPropW(m_page.m_hWnd, L"FBE.PaletteDpiFailure", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(failedDpi)));
        return valid;
    }
    static bool CapturePaletteWindow(HWND window, const CString& path)
    {
        RECT frame = {};
        if(!::GetWindowRect(window, &frame)) return false;
        CImage image;
        if(!image.Create(frame.right - frame.left, frame.bottom - frame.top, 32)) return false;
        HDC dc = image.GetDC();
        // Ask the compositor for the complete window where supported.
        constexpr UINT renderFullContent = 2;
        const bool painted = dc && (::PrintWindow(window, dc, renderFullContent) || ::PrintWindow(window, dc, 0));
        if(dc) image.ReleaseDC();
        return painted && SUCCEEDED(image.Save(path));
    }

    bool CapturePreviewTip(const CString& path, COLORREF swatch) const
    {
        RECT frame = {};
        if(!::IsWindowVisible(m_previewTip) || !::GetWindowRect(m_previewTip, &frame)) return false;
        const int width = frame.right - frame.left, height = frame.bottom - frame.top;
        if(width <= 0 || height <= 0) return false;
        CImage image;
        if(!image.Create(width, height, 24)) return false;
        HDC dc = image.GetDC();
        if(!dc) return false;
        const auto containsContent = [&]() {
            unsigned samplePixels = 0, textPixels = 0;
            const auto ink = static_cast<COLORREF>(::SendMessageW(m_previewTip, TTM_GETTIPTEXTCOLOR, 0, 0));
            for(int y = 4; y < height - 4; ++y) {
                for(int x = 4; x < width - 4; ++x) {
                    const auto pixel = ::GetPixel(dc, x, y);
                    if(x < width / 4 && y < height / 2 && pixel == swatch) ++samplePixels;
                    if(x > width / 4 && pixel != CLR_INVALID &&
                        std::abs(GetRValue(pixel) - GetRValue(ink)) < 45 &&
                        std::abs(GetGValue(pixel) - GetGValue(ink)) < 45 &&
                        std::abs(GetBValue(pixel) - GetBValue(ink)) < 45) ++textPixels;
                }
            }
            return samplePixels >= 9 && textPixels >= 12;
        };
        bool captured = ::PrintWindow(m_previewTip, dc, 0) && containsContent();
        if(!captured) {
            // Some themed tooltip windows omit their frame or title in WM_PRINT.
            ::SetWindowPos(m_previewTip, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            ::RedrawWindow(m_previewTip, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW);
            ::GdiFlush();
            HDC desktop = ::GetDC(nullptr);
            if(desktop) {
                captured = ::BitBlt(dc, 0, 0, width, height, desktop, frame.left, frame.top, SRCCOPY | CAPTUREBLT) && containsContent();
                ::ReleaseDC(nullptr, desktop);
            }
        }
        image.ReleaseDC();
        return captured && SUCCEEDED(image.Save(path));
    }

    struct PreviewMenuCapture {
        CString path;
        bool captured = false;
        int attempts = 0;
    };

    static BOOL CALLBACK FindPreviewPopup(HWND window, LPARAM value)
    {
        wchar_t className[16] = {};
        ::GetClassNameW(window, className, _countof(className));
        if(!::IsWindowVisible(window) || wcscmp(className, L"#32768") != 0) return TRUE;
        auto& request = *reinterpret_cast<PreviewMenuCapture*>(value);
        request.captured = CapturePaletteWindow(window, request.path);
        return !request.captured;
    }

    static void CALLBACK CapturePreviewPopup(HWND owner, UINT, UINT_PTR timer, DWORD)
    {
        auto* request = reinterpret_cast<PreviewMenuCapture*>(::GetPropW(owner, L"FBE.PreviewMenuCapture"));
        if(!request) { ::KillTimer(owner, timer); return; }
        ::EnumThreadWindows(::GetCurrentThreadId(), FindPreviewPopup, reinterpret_cast<LPARAM>(request));
        if(request->captured || ++request->attempts >= 10) {
            ::KillTimer(owner, timer);
            ::EndMenu();
        }
    }

    bool CapturePaletteExamples(const CString& directory)
    {
        const int index = m_page.m_acceptedPaletteIndex - INTERFACE_PALETTE_COUNT;
        if(index < 0 || index >= static_cast<int>(m_page.m_customPalettes.size())) return false;
        const auto originalPalettes = m_page.m_customPalettes, originalPending = m_page.m_pendingPalettes;
        const bool originalChanged = m_page.m_paletteChanged;
        const int originalThemeIndex = m_page.m_acceptedThemeIndex;
        const InterfaceTheme activeTheme = ThemeManager::GetSelectedTheme();
        const InterfacePalette activePalette = ThemeManager::GetNamedPalette();
        ThemeManager::CustomPalette activeCustom;
        const bool hadCustom = ThemeManager::GetCustomPalette(activeCustom);
        auto capture = [&](LPCWSTR name) {
            ::RedrawWindow(m_hWnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
            return CapturePaletteWindow(m_hWnd, directory + L"\\" + name);
        };
        auto selectRole = [&](ThemeColorRole role) { ::SendMessageW(m_hWnd, kPreviewSelect, role, 0); };
        ThemeManager::CustomPalette draft = originalPalettes[index];
        bool ok = ThemeManager::CopyNamedPaletteColors(INTERFACE_PALETTE_CATPPUCCIN_MOCHA, draft);
        draft.name = L"Catppuccin Mocha";
        m_page.m_customPalettes[index] = draft; m_page.m_acceptedThemeIndex = INTERFACE_THEME_DARK;
        ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK); ok = ThemeManager::SetCustomPalette(draft) && ok;
        ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId()); Refresh();
        SetDlgItemText(IDC_PALETTE_CURRENT, L"Catppuccin Mocha");
        selectRole(THEME_COLOR_CONTROL); ok = capture(L"mocha-control.bmp") && ok;
        selectRole(THEME_COLOR_TEXT); ok = capture(L"mocha-text.bmp") && ok;
        selectRole(THEME_COLOR_SELECTION_BACKGROUND); ok = capture(L"mocha-selection.bmp") && ok;
        draft = originalPalettes[index];
        ok = ThemeManager::CopyNamedPaletteColors(INTERFACE_PALETTE_SOLARIZED_LIGHT, draft) && ok;
        draft.name = L"Solarized Light";
        m_page.m_customPalettes[index] = draft; m_page.m_acceptedThemeIndex = INTERFACE_THEME_LIGHT;
        ThemeManager::SetSelectedTheme(INTERFACE_THEME_LIGHT); ok = ThemeManager::SetCustomPalette(draft) && ok;
        ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId()); Refresh();
        SetDlgItemText(IDC_PALETTE_CURRENT, L"Solarized Light");
        selectRole(THEME_COLOR_CONTROL); ok = capture(L"solarized-control.bmp") && ok;
        draft = originalPalettes[index]; draft.name = L"Sepia"; draft.base = ThemeManager::CustomPaletteBase::Sepia;
        for(int role = 0; role < THEME_COLOR_COUNT; ++role) draft.present[role] = false;
        m_page.m_customPalettes[index] = draft; m_page.m_acceptedThemeIndex = INTERFACE_THEME_LIGHT;
        ThemeManager::SetSelectedTheme(INTERFACE_THEME_LIGHT); ok = ThemeManager::SetCustomPalette(draft) && ok;
        ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId()); Refresh(); SetDlgItemText(IDC_PALETTE_CURRENT, L"Sepia");
        selectRole(THEME_COLOR_CONTROL); ::SetWindowTextW(m_hex, L"#D8C9AF");
        ok = capture(L"sepia-custom.bmp") && ok;
        ::SetWindowTextW(m_hex, L"#A0C8D0"); ok = capture(L"sepia-hex.bmp") && ok;
        BOOL handled = FALSE; OnAction(BN_CLICKED, IDC_PALETTE_RESET_COLOR, GetDlgItem(IDC_PALETTE_RESET_COLOR), handled);
        SetDlgItemText(IDC_PALETTE_CURRENT, L"Sepia");
        ok = capture(L"sepia-reset.bmp") && ok;
        // Candidate comparisons use the real manager controls and the editor's
        // preview before any candidate is added to the built-in catalogue.
        struct Candidate { LPCWSTR name; LPCWSTR file; bool dark; COLORREF colors[THEME_COLOR_COUNT]; };
        const Candidate candidates[] = {
            { L"Forest", L"candidate-forest.bmp", true, { RGB(19,38,31), RGB(29,55,43), RGB(229,241,228), RGB(92,151,120), RGB(65,103,80), RGB(195,220,199), RGB(158,184,164), RGB(54,102,75), RGB(255,255,255), RGB(40,73,55), RGB(54,102,75), RGB(144,210,168), RGB(144,210,168), RGB(255,162,157), RGB(255,209,122), RGB(160,224,164) } },
            { L"Plum", L"candidate-plum.bmp", true, { RGB(48,28,42), RGB(68,39,56), RGB(248,232,239), RGB(171,111,143), RGB(112,69,91), RGB(224,194,210), RGB(205,172,190), RGB(112,52,77), RGB(255,255,255), RGB(86,48,68), RGB(112,52,77), RGB(244,166,197), RGB(244,166,197), RGB(255,167,170), RGB(255,211,147), RGB(178,224,174) } },
            { L"Turquoise", L"candidate-turquoise.bmp", false, { RGB(230,247,245), RGB(207,233,229), RGB(20,65,66), RGB(40,119,116), RGB(145,196,190), RGB(44,89,88), RGB(75,121,119), RGB(31,105,103), RGB(255,255,255), RGB(187,222,217), RGB(158,205,198), RGB(0,95,94), RGB(0,95,94), RGB(154,34,52), RGB(122,68,0), RGB(17,102,64) } }
        };
        for(const Candidate& candidate : candidates) {
            draft = originalPalettes[index]; draft.name = candidate.name;
            draft.base = candidate.dark ? ThemeManager::CustomPaletteBase::Dark : ThemeManager::CustomPaletteBase::Light;
            for(int role = 0; role < THEME_COLOR_COUNT; ++role) { draft.present[role] = true; draft.colors[role] = candidate.colors[role]; }
            m_page.m_customPalettes[index] = draft; m_page.m_acceptedThemeIndex = candidate.dark ? INTERFACE_THEME_DARK : INTERFACE_THEME_LIGHT;
            ThemeManager::SetSelectedTheme(static_cast<InterfaceTheme>(m_page.m_acceptedThemeIndex));
            ok = ThemeManager::SetCustomPalette(draft) && ok; ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId()); Refresh();
            SetDlgItemText(IDC_PALETTE_CURRENT, candidate.name); selectRole(THEME_COLOR_CONTROL); ok = capture(candidate.file) && ok;
        }
        const LPCWSTR previewFiles[] = {L"interface.png", L"control-states.png", L"messages.png", L"all-colours.png",
            L"basic-colours.png", L"dialogs.png", L"description.png", L"search.png", L"body.png", L"xml.png"};
        const LPCWSTR contentFiles[] = {L"main-preview-content.png", nullptr, nullptr, nullptr, nullptr,
            L"dialog-preview-content.png", L"description-preview-content.png", L"search-preview-content.png",
            L"body-preview-content.png", L"xml-preview-content.png"};
        static_assert(_countof(contentFiles) == PreviewViewCount, "Each preview has a capture slot");
        for(int mode = 0; mode < static_cast<int>(_countof(previewFiles)); ++mode) {
            ::SendMessageW(m_previewMode, CB_SETCURSEL, mode, 0);
            OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
            ok = capture(previewFiles[mode]) && ok;
            if(contentFiles[mode]) {
                RECT canvas = {};
                HWND content = mode == Xml ? m_xmlSample.Editor().Handle() : m_preview;
                ::GetClientRect(content, &canvas);
                CImage image;
                if(image.Create(canvas.right, canvas.bottom, 24)) {
                    HDC dc = image.GetDC();
                    if(dc) {
                        if(mode == Xml)
                            ::SendMessageW(content, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
                        else PaintPreview(dc);
                        image.ReleaseDC();
                        ok = SUCCEEDED(image.Save(directory + L"\\" + contentFiles[mode])) && ok;
                    }
                }
            }
        }
        ::SendMessageW(m_previewMode, CB_SETCURSEL, 0, 0);
        OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
        const bool restoredAfterCapture = !IsZoomed();
        if(restoredAfterCapture) ShowWindow(SW_MAXIMIZE);
        if(m_rolesBesidePreview) {
            PaletteDetails::Values values = {L"Turquoise Light", L"FBE Next", L"Светлая схема\r\nОбразец многострочного описания"};
            values.Show(m_hWnd, false);
            ok = capture(L"wide-designer.png") && ok;
            RefreshThemeDetails(true);
        }
        if(restoredAfterCapture) ShowWindow(SW_RESTORE);
        RECT canvas = {};
        ::GetClientRect(m_preview, &canvas);
        const auto parts = CurrentPreviewParts();
        POINT point = {MulDiv(canvas.right, 100, 1000), MulDiv(canvas.bottom, 350, 600)};
        const int hit = PreviewHitTest(point, parts);
        if(hit >= 0) {
            ::ClientToScreen(m_preview, &point);
            COLORREF colors[THEME_COLOR_COUNT] = {};
            PreviewColors(colors);
            auto tipPart = parts[hit];
            tipPart.role = tipPart.background;
            if(ShowPreviewTip(point, tipPart))
                CapturePreviewTip(directory + L"\\hover-tooltip.png", PreviewRoleColor(tipPart.role, colors));
            ClearPreviewHover();
            PreviewMenuCapture menu = {directory + L"\\role-menu.png"};
            if(::SetPropW(m_hWnd, L"FBE.PreviewMenuCapture", &menu)) {
                constexpr UINT_PTR screenshotTimer = 0x7e99;
                if(::SetTimer(m_hWnd, screenshotTimer, 50, CapturePreviewPopup)) {
                    ShowPreviewRoleMenu(point);
                    ::KillTimer(m_hWnd, screenshotTimer);
                }
                ::RemovePropW(m_hWnd, L"FBE.PreviewMenuCapture");
            }
        }
        if(ThemeManager::IsDarkModeSupported()) {
            const int accepted = m_page.m_acceptedPaletteIndex;
            const int selected = m_page.m_interfacePalette.GetCurSel();
            const bool maximize = !IsZoomed();
            if(maximize) ShowWindow(SW_MAXIMIZE);
            m_page.m_acceptedThemeIndex = INTERFACE_THEME_DARK;
            ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK);
            for(InterfacePalette named : {INTERFACE_PALETTE_TOKYO_NIGHT, INTERFACE_PALETTE_TOKYO_NIGHT_STORM, INTERFACE_PALETTE_NORD}) {
                const int row = CSettingsGeneralPage::RowForPalette(named);
                m_page.m_acceptedPaletteIndex = row;
                m_page.m_interfacePalette.SetCurSel(row);
                ok = ThemeManager::SetNamedPalette(named) && ok;
                ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
                Refresh();
                const CString filename = CString(ThemeManager::NamedPaletteId(named)) + L".png";
                ok = capture(filename) && ok;
            }
            m_page.m_acceptedPaletteIndex = accepted;
            m_page.m_interfacePalette.SetCurSel(selected);
            if(maximize) ShowWindow(SW_RESTORE);
        }
        m_page.m_customPalettes = originalPalettes; m_page.m_pendingPalettes = originalPending;
        m_page.m_paletteChanged = originalChanged; m_page.m_acceptedThemeIndex = originalThemeIndex;
        ThemeManager::SetSelectedTheme(activeTheme);
        if(hadCustom) ThemeManager::SetCustomPalette(activeCustom); else ThemeManager::SetNamedPalette(activePalette);
        ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId()); Refresh();
        return ok;
    }
    LRESULT OnTimer(UINT, WPARAM id, LPARAM, BOOL&)
    {
        if(id != 0x504D) return 0;
        KillTimer(id);
        const ULONG_PTR mode = reinterpret_cast<ULONG_PTR>(::GetPropW(m_page.m_hWnd, L"FBE.PaletteManagerTest"));
        const bool editable = ::IsWindowEnabled(GetDlgItem(IDC_PALETTE_CHOOSE_COLOR)) != FALSE;
        if(mode == 21) {
            const auto draft = std::find_if(m_page.m_complexThemes.cbegin(), m_page.m_complexThemes.cend(),
                [](const ComplexThemes::Theme& theme) { return theme.id == L"import-test"; });
            bool valid = draft != m_page.m_complexThemes.cend();
            UINT_PTR automaticAudit = 0;
            if(valid) {
                SelectTheme(m_page.m_interfacePalette.GetCount() + static_cast<int>(draft - m_page.m_complexThemes.cbegin()));
                SelectComplexAppearance(ComplexThemes::Appearance::Light);
                auto* variant = EditableComplexVariant();
                if(!variant || !variant->interfaceColors) {
                    ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(2));
                    return CloseManager(IDCANCEL);
                }
                const bool highContrast = ThemeManager::IsHighContrast();
                const auto stage = [&](ThemeColorRole role, COLORREF value) {
                    if(!highContrast) return StageSelectedColor(role, value);
                    (*variant->interfaceColors)[role] = value;
                    return true;
                };
                const auto marker = ThemeManager::AutomaticPaletteColor;
                const auto manual = RGB(0xc3, 0xd5, 0xe7);
                if(stage(THEME_COLOR_TEXT, RGB(0x10, 0x10, 0x10)) &&
                    stage(THEME_COLOR_CONTROL, RGB(0xed, 0xed, 0xed)) &&
                    stage(THEME_COLOR_ACCENT, RGB(0x29, 0x4a, 0xa2)) &&
                    stage(THEME_COLOR_PRESSED, manual) && stage(THEME_COLOR_HOVER, marker)) automaticAudit |= 1U;
                COLORREF before[THEME_COLOR_COUNT] = {}, after[THEME_COLOR_COUNT] = {};
                PreviewColors(before);
                const auto semanticBefore = ThemeDesignerCode::Complex(*CurrentComplexTheme());
                stage(THEME_COLOR_ACCENT, RGB(0xb5, 0x2d, 0x38));
                PreviewColors(after);
                const auto semanticAfter = ThemeDesignerCode::Complex(*CurrentComplexTheme());
                if(highContrast ? before[THEME_COLOR_HOVER] == ::GetSysColor(COLOR_HIGHLIGHT) :
                    (before[THEME_COLOR_HOVER] != after[THEME_COLOR_HOVER] && after[THEME_COLOR_PRESSED] == manual &&
                        !EditorBackgrounds::HasLowTextContrast(after[THEME_COLOR_TEXT], after[THEME_COLOR_HOVER])))
                    automaticAudit |= 2U;
                const auto difference = ThemeDesignerCode::Compare(semanticAfter.parameters, semanticBefore.parameters);
                if(semanticAfter.verified && semanticAfter.json.find(L"\"hover\": \"automatic\"") != std::wstring::npos &&
                    (highContrast || difference.text.find(L"light.interface.hover") != std::wstring::npos))
                    automaticAudit |= 4U;
                if(stage(THEME_COLOR_HOVER, manual) && InterfaceOverride(THEME_COLOR_HOVER) == manual &&
                    stage(THEME_COLOR_HOVER, marker) && InterfaceOverride(THEME_COLOR_HOVER) == marker)
                    automaticAudit |= 8U;
                SelectComplexAppearance(ComplexThemes::Appearance::Dark);
                variant = EditableComplexVariant();
                if(variant && variant->interfaceColors && stage(THEME_COLOR_HOVER, marker)) automaticAudit |= 16U;
                SelectComplexAppearance(ComplexThemes::Appearance::System);
                CString error;
                if(ApplyComplexComponents(CComplexThemeComponentsDialog::Interface, error)) automaticAudit |= 32U;
                valid = automaticAudit == 63U;
            }
            ::SetPropW(m_page.m_hWnd, L"FBE.ComplexAutomaticAudit", reinterpret_cast<HANDLE>(automaticAudit));
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(valid ? 1 : 2));
            return CloseManager(valid ? IDOK : IDCANCEL);
        }
        if(mode == 20) {
            const auto draft = std::find_if(m_page.m_complexThemes.cbegin(), m_page.m_complexThemes.cend(),
                [](const ComplexThemes::Theme& theme) { return theme.id == L"import-test"; });
            bool valid = draft != m_page.m_complexThemes.cend();
            UINT_PTR codeAudit = 0;
            if(valid) {
                SelectTheme(m_page.m_interfacePalette.GetCount() + static_cast<int>(draft - m_page.m_complexThemes.cbegin()));
                TabCtrl_SetCurSel(m_inspectorTabs, CodeTab);
                BOOL handled = FALSE;
                OnInspectorTabChanged(kInspectorTabsId, nullptr, handled);
                const auto& editor = m_codePanel.Editor();
                const auto read = [&]() {
                    CStringA text;
                    const int length = static_cast<int>(editor.Send(SCI_GETLENGTH));
                    editor.Send(SCI_GETTEXT, length + 1, reinterpret_cast<sptr_t>(text.GetBuffer(length + 1)));
                    text.ReleaseBuffer();
                    return text;
                };
                const auto json = read();
                const int format = json.Find("\"format\"");
                if(format >= 0 && editor.Send(SCI_GETSTYLEAT, format + 2) == SCE_JSON_PROPERTYNAME) codeAudit |= 1U;
                if(editor.Send(SCI_GETREADONLY) && editor.Send(SCI_GETMARGINWIDTHN, 0) > 0) codeAudit |= 2U;
                if(GetDlgItem(ThemeDesignerCode::Panel::CopyId).IsWindowEnabled()) codeAudit |= 4U;
                CComboBox reference(GetDlgItem(ThemeDesignerCode::Panel::ReferenceId));
                const int alternate = reference.FindStringExact(-1, L"Import test (2)");
                wchar_t directory[MAX_PATH] = {};
                const DWORD length = ::GetEnvironmentVariableW(L"FBE_NEXT_PALETTE_EXAMPLES_DIR", directory, _countof(directory));
                const bool capture = length > 0 && length < _countof(directory);
                ThemeManager::CustomPalette activeCustom;
                const bool hadCustom = ThemeManager::GetCustomPalette(activeCustom);
                const auto named = ThemeManager::GetNamedPalette();
                if(capture) {
                    ThemeManager::SetNamedPalette(INTERFACE_PALETTE_CATPPUCCIN_LATTE);
                    ThemeManager::ApplyToWindow(m_hWnd);
                    ShowWindow(SW_MAXIMIZE);
                    FitLocalizedLayout(false);
                    m_codePanel.Render();
                    valid = CapturePaletteWindow(m_hWnd, CString(directory) + L"\\theme-code.png") && valid;
                }
                if(alternate > 0) {
                    reference.SetCurSel(alternate);
                    OnCodeComparison(CBN_SELCHANGE, ThemeDesignerCode::Panel::ReferenceId, reference, handled);
                    const auto changes = read();
                    if(changes.Find("light.fonts.bodySize") >= 0 &&
                        (ThemeManager::IsHighContrast() || changes.Find("dark.interface.window") >= 0)) codeAudit |= 8U;
                    m_codePanel.MoveDifference(1);
                    const auto next = editor.Send(SCI_GETCURRENTPOS);
                    m_codePanel.MoveDifference(-1);
                    if(next > 0 && editor.Send(SCI_GETCURRENTPOS) < next) codeAudit |= 16U;
                    if(capture) valid = CapturePaletteWindow(m_hWnd, CString(directory) + L"\\theme-comparison.png") && valid;
                }
                if(capture) {
                    if(hadCustom) ThemeManager::SetCustomPalette(activeCustom);
                    else ThemeManager::SetNamedPalette(named);
                    ThemeManager::ApplyToWindow(m_hWnd);
                }
                const ThemeDesignerCode::Parameters active = {{L"light.body.background", L"automatic"}, {L"dark.fonts.size", L"12"}};
                const ThemeDesignerCode::Parameters base = {{L"light.body.background", L"#112233"}, {L"light.body.text", L"#FFEEDD"}};
                const auto diff = ThemeDesignerCode::Compare(active, base);
                if(diff.added == 1 && diff.removed == 1 && diff.changed == 1 && diff.text.find(L"automatic") != std::wstring::npos)
                    codeAudit |= 32U;
                valid = valid && codeAudit == 63U;
            }
            ::SetPropW(m_page.m_hWnd, L"FBE.ComplexCodeAudit", reinterpret_cast<HANDLE>(codeAudit));
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(valid ? 1 : 2));
            return CloseManager(valid ? IDOK : IDCANCEL);
        }
        if(mode == 19) {
            const auto draft = std::find_if(m_page.m_complexThemes.cbegin(), m_page.m_complexThemes.cend(),
                [](const ComplexThemes::Theme& theme) { return theme.id == L"import-test"; });
            if(draft == m_page.m_complexThemes.cend()) {
                ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(2));
                return CloseManager(IDCANCEL);
            }
            SelectTheme(m_page.m_interfacePalette.GetCount() + static_cast<int>(draft - m_page.m_complexThemes.cbegin()));
            SelectComplexAppearance(ComplexThemes::Appearance::Light);
            TabCtrl_SetCurSel(m_inspectorTabs, FontsTab);
            FitLocalizedLayout(false);
            auto* variant = EditableComplexVariant();
            const auto select = [&](int control, int row) {
                if(row == CB_ERR) return false;
                CComboBox combo(GetDlgItem(control));
                combo.SetCurSel(row);
                BOOL handled = FALSE;
                OnFontChoice(CBN_SELCHANGE, static_cast<WORD>(control), combo, handled);
                return true;
            };
            bool valid = variant && variant->fonts &&
                (::GetWindowLongPtrW(GetDlgItem(CDesignerFontPanel::BodyId), GWL_STYLE) & WS_VISIBLE) &&
                !(::GetWindowLongPtrW(m_hex, GWL_STYLE) & WS_VISIBLE);
            UINT_PTR fontAudit = valid ? 1U : 0U;
            if(valid) {
                variant->fonts->bodyFamily = L"FBE Missing Font 991";
                RefreshFontsPanel(UiMetrics::DpiForWindow(m_hWnd));
                const CComboBox family(GetDlgItem(CDesignerFontPanel::BodyId));
                const auto originalFont = _Settings.GetFont();
                if(family.GetCurSel() == family.FindStringExact(1, L"FBE Missing Font 991")) fontAudit |= 2U;
                if(select(CDesignerFontPanel::SizeId, 20) && variant->fonts->bodyFamily == L"FBE Missing Font 991") fontAudit |= 4U;
                if(select(CDesignerFontPanel::BodyId, 1) && variant->fonts->bodyFamily && variant->fonts->bodyFamily->empty()) fontAudit |= 8U;
                if(select(CDesignerFontPanel::BodyId, 0) && !variant->fonts->bodyFamily) fontAudit |= 16U;
                if(select(CDesignerFontPanel::BodyId, family.FindStringExact(1, L"Arial"))) fontAudit |= 32U;
                if(select(CDesignerFontPanel::XmlId, 1) && m_xmlConfig.fontName == DEFAULT_SRCFONT) fontAudit |= 64U;
                if(m_xmlConfig.fontSize == 25 && _Settings.GetFont() == originalFont) fontAudit |= 128U;
                valid = fontAudit == 255U;
                wchar_t directory[MAX_PATH] = {};
                const DWORD length = ::GetEnvironmentVariableW(L"FBE_NEXT_PALETTE_EXAMPLES_DIR", directory, _countof(directory));
                if(length > 0 && length < _countof(directory)) {
                    const auto named = ThemeManager::GetNamedPalette();
                    ThemeManager::CustomPalette custom;
                    const bool hadCustom = ThemeManager::GetCustomPalette(custom);
                    ThemeManager::SetNamedPalette(INTERFACE_PALETTE_CATPPUCCIN_LATTE);
                    ThemeManager::ApplyToWindow(m_hWnd);
                    ShowWindow(SW_MAXIMIZE);
                    CComboBox(m_previewMode).SetCurSel(Body);
                    BOOL handled = FALSE;
                    OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
                    FitLocalizedLayout(false);
                    ::RedrawWindow(m_hWnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
                    valid = CapturePaletteWindow(m_hWnd, CString(directory) + L"\\font-options.png") && valid;
                    if(hadCustom) ThemeManager::SetCustomPalette(custom);
                    else ThemeManager::SetNamedPalette(named);
                    ThemeManager::ApplyToWindow(m_hWnd);
                }
                TabCtrl_SetCurSel(m_inspectorTabs, ColoursTab);
                FitLocalizedLayout(false);
                valid = (::GetWindowLongPtrW(m_hex, GWL_STYLE) & WS_VISIBLE) && valid;
            }
            ::SetPropW(m_page.m_hWnd, L"FBE.ComplexFontAudit", reinterpret_cast<HANDLE>(fontAudit));
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(valid ? 1 : 2));
            return CloseManager(valid ? IDOK : IDCANCEL);
        }
        if(mode == 15 || mode == 16) {
            const size_t count = m_page.m_complexThemes.size();
            bool valid = m_page.StageComplexCreate(L"Created complex test", nullptr, false);
            if(valid) {
                SelectTheme(m_page.m_interfacePalette.GetCount() + static_cast<int>(count));
                const auto* theme = CurrentComplexTheme();
                RECT button = {};
                const bool initial = theme && theme->light && !theme->dark &&
                    (::GetWindowLongPtrW(m_variantActions, GWL_STYLE) & WS_VISIBLE) &&
                    ::GetWindowRect(m_variantActions, &button) && button.right - button.left > 1;
                const bool variants = theme && !ChangeVariant(false, true) && ChangeVariant(true, false) &&
                    !ChangeVariant(true, false) && ChangeVariant(false, true) && !ChangeVariant(true, true) &&
                    ChangeVariant(false, false);
                valid = initial && variants;
                const UINT_PTR stage = (initial ? 1U : 0U) | (variants ? 2U : 0U);
                ::SetPropW(m_page.m_hWnd, L"FBE.ComplexCatalogVariantAudit", reinterpret_cast<HANDLE>(stage));
                const auto createdId = theme ? theme->id : std::wstring();
                const COLORREF background = RGB(0x24, 0x31, 0x40);
                SelectComplexAppearance(ComplexThemes::Appearance::Dark);
                if(!ThemeManager::IsHighContrast()) valid = StageSelectedColor(THEME_COLOR_WINDOW, background) && valid;
                valid = valid && !m_page.StageComplexCreate(L"Created complex test", theme, false) &&
                    m_page.StageComplexCreate(L"Copied complex test", theme, false);
                if(valid) {
                    const auto& copied = m_page.m_complexThemes.back();
                    valid = copied.id != createdId && copied.light && copied.dark &&
                        (ThemeManager::IsHighContrast() || (*copied.dark->interfaceColors)[THEME_COLOR_WINDOW] == background);
                }
            }
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(valid ? 1 : 2));
            return CloseManager(valid && mode == 16 ? IDOK : IDCANCEL);
        }
        if(mode == 17 || mode == 18) {
            const auto draft = std::find_if(m_page.m_complexThemes.cbegin(), m_page.m_complexThemes.cend(),
                [](const ComplexThemes::Theme& theme) { return theme.name == L"Created complex test"; });
            const bool valid = draft != m_page.m_complexThemes.cend();
            if(valid) {
                SelectTheme(m_page.m_interfacePalette.GetCount() + static_cast<int>(draft - m_page.m_complexThemes.cbegin()));
                DeleteSelectedComplexTheme();
            }
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(valid ? 1 : 2));
            return CloseManager(valid && mode == 18 ? IDOK : IDCANCEL);
        }
        if(mode == 13 || mode == 14) {
            SelectTheme(m_page.m_interfacePalette.GetCount());
            CString error;
            using Components = CComplexThemeComponentsDialog;
            const unsigned selected = mode == 13 ? Components::Interface :
                Components::Body | Components::Description | Components::Xml | Components::Fonts;
            const bool valid = m_complexAppearance == ComplexThemes::Appearance::System &&
                ApplyComplexComponents(selected, error);
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(valid ? 1 : 2));
            return CloseManager(valid ? IDOK : IDCANCEL);
        }
        if(mode == 11 || mode == 12) {
            SelectTheme(m_page.m_interfacePalette.GetCount());
            const bool previewOnly = !::IsWindowEnabled(m_hex);
            CComboBox(m_previewMode).SetCurSel(Description);
            BOOL handled = FALSE;
            OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
            const bool systemReadOnly = ::IsWindowVisible(m_descriptionLayoutChoice) && !m_descriptionLayoutChoice.IsWindowEnabled();
            SelectComplexAppearance(ComplexThemes::Appearance::Dark);
            const auto selectLayout = [&](int row) {
                m_descriptionLayoutChoice.SetCurSel(row);
                ::SendMessageW(m_hWnd, WM_COMMAND, MAKEWPARAM(kDescriptionLayoutChoiceId, CBN_SELCHANGE),
                    reinterpret_cast<LPARAM>(m_descriptionLayoutChoice.m_hWnd));
            };
            const auto fieldsFollowLayout = [&](bool classic) {
                const auto parts = PreviewParts(1000, 600, Description);
                LONG title = -1, genre = -1;
                for(const auto& part : parts) {
                    if(wcscmp(part.text, L"Title") == 0) title = part.rect.top;
                    if(wcscmp(part.text, L"Genre") == 0) genre = part.rect.top;
                }
                return title >= 0 && genre >= 0 && (genre < title) == classic;
            };
            wchar_t directory[MAX_PATH] = {};
            const DWORD directoryLength = ::GetEnvironmentVariableW(L"FBE_NEXT_PALETTE_EXAMPLES_DIR", directory, _countof(directory));
            const bool capture = mode == 12 && directoryLength > 0 && directoryLength < _countof(directory);
            if(capture) ShowWindow(SW_MAXIMIZE);
            const auto snapshot = [&](LPCWSTR name) {
                if(!capture) return true;
                ::RedrawWindow(m_hWnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
                return CapturePaletteWindow(m_hWnd, CString(directory) + L"\\" + name);
            };
            const auto actualLayout = _Settings.GetDescriptionLayout();
            const auto* variant = EditableComplexVariant();
            const bool classic = m_descriptionLayoutChoice.IsWindowEnabled() && m_descriptionLayoutChoice.GetCurSel() == 2 &&
                fieldsFollowLayout(true) && snapshot(L"description-classic.png");
            selectLayout(0);
            const bool inherited = variant && !variant->descriptionLayout && fieldsFollowLayout(m_page.m_descriptionLayout.GetCurSel() == 1);
            selectLayout(1);
            const bool modern = variant && variant->descriptionLayout == ComplexThemes::DescriptionLayout::Modern &&
                fieldsFollowLayout(false) && snapshot(L"description-modern.png");
            SelectComplexAppearance(ComplexThemes::Appearance::Light);
            const bool lightUnaffected = m_descriptionLayoutChoice.GetCurSel() == 2 && fieldsFollowLayout(true);
            SelectComplexAppearance(ComplexThemes::Appearance::Dark);
            const bool descriptionPassed = systemReadOnly && classic && inherited && modern && lightUnaffected &&
                _Settings.GetDescriptionLayout() == actualLayout && m_descriptionLayoutChoice.GetCurSel() == 1;
            const bool highContrast = ThemeManager::IsHighContrast();
            bool xmlTokensPassed = true;
            UINT_PTR xmlEditAudit = descriptionPassed ? 1U : 0U;
            if(!highContrast) {
                CComboBox(m_previewMode).SetCurSel(Xml);
                OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
                auto& editor = m_xmlSample.Editor();
                const auto length = static_cast<size_t>(editor.Send(SCI_GETLENGTH));
                std::string example(length + 1, '\0');
                editor.Send(SCI_GETTEXT, example.size(), reinterpret_cast<sptr_t>(example.data()));
                const auto found = example.find("&amp;");
                xmlTokensPassed = m_xmlSample.IsWindow() && found != std::string::npos;
                if(xmlTokensPassed) {
                    xmlEditAudit |= 2U;
                    const auto position = static_cast<sptr_t>(found + 1);
                    editor.Send(SCI_SCROLLRANGE, position + 1, position);
                    const int entityStyle = static_cast<int>(editor.Send(SCI_GETSTYLEAT, position));
                    const int entityRole = XmlInspectorRole(SourceEditorColorXmlEntity);
                    const auto left = editor.Send(SCI_POINTXFROMPOSITION, 0, position);
                    const auto right = editor.Send(SCI_POINTXFROMPOSITION, 0, position + 1);
                    const POINT entityPoint = {static_cast<LONG>((left + right) / 2),
                        static_cast<LONG>(editor.Send(SCI_POINTYFROMPOSITION, 0, position) +
                            editor.Send(SCI_TEXTHEIGHT, editor.Send(SCI_LINEFROMPOSITION, position)) / 2)};
                    const auto parts = PartsAtPoint(editor.Handle(), entityPoint);
                    const int hit = PreviewHitTest(entityPoint, parts);
                    const auto gutter = PartsAtPoint(editor.Handle(), {2, entityPoint.y});
                    const auto foreground = RGB(0xc8, 0x88, 0x4f);
                    const auto originalTag = m_xmlConfig.colors[SourceEditorColorXmlTagName];
                    ::SendMessageW(editor.Handle(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(entityPoint.x, entityPoint.y));
                    if(hit >= 0 && parts[hit].role == entityRole) xmlEditAudit |= 4U;
                    if(!gutter.empty() && gutter.front().role == XmlInspectorRole(SourceEditorColorLineNumber)) xmlEditAudit |= 8U;
                    if(CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel() == entityRole &&
                        wcscmp(RoleId(entityRole), L"xml.entity") == 0) xmlEditAudit |= 16U;
                    if(StageSelectedColor(entityRole, foreground) &&
                        editor.Send(SCI_STYLEGETFORE, entityStyle) == static_cast<sptr_t>(foreground)) xmlEditAudit |= 32U;
                    if(m_xmlConfig.colors[SourceEditorColorXmlTagName] == originalTag) xmlEditAudit |= 64U;
                    xmlTokensPassed = (xmlEditAudit & 126U) == 126U;
                    Refresh();
                    if(capture) {
                        const auto previousAppearance = ThemeManager::GetSelectedTheme();
                        const auto previousPalette = ThemeManager::GetNamedPalette();
                        ThemeManager::CustomPalette custom;
                        const bool hadCustom = ThemeManager::GetCustomPalette(custom);
                        ThemeManager::SetSelectedTheme(INTERFACE_THEME_LIGHT);
                        ThemeManager::SetNamedPalette(INTERFACE_PALETTE_SOLARIZED_LIGHT);
                        ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
                        Refresh();
                        SelectRoleRow(entityRole, true);
                        xmlTokensPassed = snapshot(L"xml-tokens.png") && xmlTokensPassed;
                        ThemeManager::SetSelectedTheme(previousAppearance);
                        if(hadCustom) ThemeManager::SetCustomPalette(custom);
                        else ThemeManager::SetNamedPalette(previousPalette);
                        ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
                        Refresh();
                    }
                }
            }
            CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).SetCurSel(THEME_COLOR_WINDOW);
            RefreshColorInfo();
            const bool editableVariant = (::IsWindowEnabled(m_hex) != FALSE) == !highContrast;
            if(!highContrast) {
                ::SetWindowTextW(m_hex, L"#34345A");
                StageSelectedColor(ThemeDesignerBodySample::Background, CLR_DEFAULT);
                StageSelectedColor(kFirstXmlRole + XML_SRC_COLOR_TAG, RGB(0xc8, 0x98, 0x32));
            }
            CString pair;
            CWindow(m_variantColors).GetWindowText(pair);
            const bool pairedValues = ::IsWindowVisible(m_variantColors) &&
                (highContrast || (pair.Find(L"#E2F0DB") >= 0 && pair.Find(L"#34345A") >= 0));
            SetDlgItemText(IDC_PALETTE_DETAILS_NAME, L"Edited complex theme");
            SetDlgItemText(IDC_PALETTE_DETAILS_AUTHOR, L"FBE test");
            SetDlgItemText(IDC_PALETTE_DETAILS_DESCRIPTION, L"First line\r\nSecond line");
            const bool metadata = FlushThemeDetails();
            const auto* theme = CurrentComplexTheme();
            const bool valid = previewOnly && editableVariant && descriptionPassed && xmlTokensPassed && pairedValues && metadata && theme &&
                theme->name == L"Edited complex theme" && theme->author == L"FBE test" &&
                theme->description == L"First line\nSecond line" &&
                (*theme->light->interfaceColors)[THEME_COLOR_WINDOW] == RGB(0xe2, 0xf0, 0xdb) &&
                (highContrast || ((*theme->dark->interfaceColors)[THEME_COLOR_WINDOW] == RGB(0x34, 0x34, 0x5a) &&
                    theme->dark->body->background == CLR_DEFAULT &&
                    theme->dark->xml->colors[XML_SRC_STYLE_XML_TAG_NAME] == RGB(0xc8, 0x98, 0x32) &&
                    theme->dark->xml->colors[XML_SRC_STYLE_XML_ENTITY] == RGB(0xc8, 0x88, 0x4f) &&
                    !theme->dark->xml->colors[XML_SRC_STYLE_XML_TAG_DELIMITER]));
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(valid ? 1 : 2));
            ::SetPropW(m_page.m_hWnd, L"FBE.ComplexEditAudit", reinterpret_cast<HANDLE>(xmlEditAudit));
            return CloseManager(valid && mode == 12 ? IDOK : IDCANCEL);
        }
        if(mode == 9 || mode == 10) {
            SelectTheme(m_page.m_interfacePalette.GetCount());
            m_complexAppearance = ComplexThemes::Appearance::Light;
            UpdateXmlColors();
            using Components = CComplexThemeComponentsDialog;
            const unsigned all = Components::Interface | Components::Body | Components::Description | Components::Xml | Components::Fonts;
            CString error;
            const bool valid = AvailableComplexComponents() == all && ::IsWindowEnabled(m_copy) &&
                ApplyComplexComponents(mode == 9 ? Components::Body : all, error);
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(valid ? 1 : 2));
            return CloseManager(valid ? IDOK : IDCANCEL);
        }
        if(mode == 7 || mode == 8) {
            const CString path = U::GetSettingsDir() + L"complex-import.fbestyle";
            const size_t count = m_page.m_complexThemes.size();
            const auto oldInterface = _Settings.GetInterfacePalette();
            const auto oldBody = _Settings.GetColorBG();
            const auto oldXml = _Settings.GetXmlSrcThemeId();
            CString error;
            bool valid = m_page.StageComplexImport(path, error);
            if(mode == 8) valid = m_page.StageComplexImport(path, error) && valid;
            if(valid) {
                SelectTheme(m_page.m_interfacePalette.GetCount() + static_cast<int>(m_page.m_complexThemes.size()) - 1);
                const auto* theme = CurrentComplexTheme();
                COLORREF light[THEME_COLOR_COUNT] = {}, dark[THEME_COLOR_COUNT] = {};
                const auto selectVariant = [&](ComplexThemes::Appearance appearance) {
                    ::SendMessageW(m_complexVariant, CB_SETCURSEL, static_cast<int>(appearance), 0);
                    ::SendMessageW(m_hWnd, WM_COMMAND, MAKEWPARAM(kComplexVariantId, CBN_SELCHANGE),
                        reinterpret_cast<LPARAM>(m_complexVariant));
                };
                wchar_t directory[MAX_PATH] = {};
                const DWORD directoryLength = ::GetEnvironmentVariableW(L"FBE_NEXT_PALETTE_EXAMPLES_DIR", directory, _countof(directory));
                const bool capture = mode == 8 && directoryLength > 0 && directoryLength < _countof(directory);
                if(capture) ShowWindow(SW_MAXIMIZE);
                const auto snapshot = [&](LPCWSTR name) {
                    if(!capture) return true;
                    ::RedrawWindow(m_hWnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
                    return CapturePaletteWindow(m_hWnd, CString(directory) + L"\\" + name);
                };
                selectVariant(ComplexThemes::Appearance::Light);
                const bool lightSnapshot = snapshot(L"complex-import-light.png");
                PreviewColors(light);
                const auto lightBody = BodySampleColors().background;
                const auto lightXml = m_xmlConfig.colors[SourceEditorColorXmlTagName];
                selectVariant(ComplexThemes::Appearance::Dark);
                const bool darkSnapshot = snapshot(L"complex-import-dark.png");
                PreviewColors(dark);
                valid = lightSnapshot && darkSnapshot && theme && theme->light && theme->dark &&
                    theme->id == (mode == 8 ? L"import-test-2" : L"import-test") &&
                    theme->name == (mode == 8 ? L"Import test (2)" : L"Import test") &&
                    m_page.m_complexThemes.size() == count + (mode == 8 ? 2 : 1) &&
                    ::IsWindowVisible(m_complexVariant) &&
                    (::IsWindowEnabled(m_hex) != FALSE) == !ThemeManager::IsHighContrast() &&
                    (ThemeManager::IsHighContrast() || (light[THEME_COLOR_WINDOW] == RGB(0xE2,0xF0,0xDB) &&
                        dark[THEME_COLOR_WINDOW] == RGB(0x28,0x32,0x48) && lightBody == RGB(0xFA,0xF5,0xE8) &&
                        BodySampleColors().background == RGB(0x26,0x2C,0x34))) &&
                    lightXml == RGB(0x5C,0x32,0x80) &&
                    m_xmlConfig.colors[SourceEditorColorXmlTagName] == RGB(0xCA,0xB7,0xFF) &&
                    _Settings.GetInterfacePalette() == oldInterface && _Settings.GetColorBG() == oldBody &&
                    _Settings.GetXmlSrcThemeId() == oldXml;
            }
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(valid ? 1 : 2));
            PostMessage(WM_COMMAND, MAKEWPARAM(mode == 8 ? IDOK : IDCANCEL, BN_CLICKED), 0);
            return 0;
        }
        if(mode == 4 || mode == 5 || mode == 6) {
            const bool offered = !editable && m_builtinNote &&
                (::GetWindowLongPtrW(m_builtinNote, GWL_STYLE) & WS_VISIBLE) && ::IsWindowEnabled(m_copy);
            const int countBefore = m_page.m_interfacePalette.GetCount();
            ::SendMessageW(m_copy, BM_CLICK, 0, 0);
            if(mode == 6) {
                const bool cancelled = reinterpret_cast<ULONG_PTR>(::GetPropW(m_page.m_hWnd, L"FBE.PaletteCopyDialogAudit")) == 1 &&
                    m_page.m_interfacePalette.GetCount() == countBefore && !::IsWindowEnabled(m_hex);
                ::RemovePropW(m_page.m_hWnd, L"FBE.PaletteCopyDialogAudit");
                ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(offered && cancelled ? 1 : 2));
                PostMessage(WM_COMMAND, MAKEWPARAM(IDCANCEL, BN_CLICKED), reinterpret_cast<LPARAM>(GetDlgItem(IDCANCEL).m_hWnd));
                return 0;
            }
            const ULONG_PTR copyDialogAudit = reinterpret_cast<ULONG_PTR>(::GetPropW(m_page.m_hWnd, L"FBE.PaletteCopyDialogAudit"));
            const bool created = copyDialogAudit == 1 &&
                ::IsWindowEnabled(GetDlgItem(IDC_PALETTE_CHOOSE_COLOR)) &&
                ::IsWindowEnabled(m_hex) && !(::GetWindowLongPtrW(m_builtinNote, GWL_STYLE) & WS_VISIBLE);
            ::RemovePropW(m_page.m_hWnd, L"FBE.PaletteCopyDialogAudit");
            bool edited = true;
            if(mode == 5 && created) {
                RECT bounds = {}; ::GetClientRect(m_preview, &bounds);
                const POINT window = {MulDiv(bounds.right, 987, 1000), MulDiv(bounds.bottom, 525, 600)};
                const POINT accent = {MulDiv(bounds.right, 400, 1000), MulDiv(bounds.bottom, 420, 600)};
                ::SendMessageW(m_preview, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(window.x, window.y));
                edited = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel() == THEME_COLOR_WINDOW;
                ::SetWindowTextW(m_hex, L"#214365");
                ::SendMessageW(m_preview, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(accent.x, accent.y));
                edited = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel() == THEME_COLOR_ACCENT && edited;
                ::SetWindowTextW(m_hex, L"#A1B2C3");
                COLORREF colors[THEME_COLOR_COUNT] = {}; PreviewColors(colors);
                edited = colors[THEME_COLOR_WINDOW] == RGB(0x21,0x43,0x65) &&
                    colors[THEME_COLOR_ACCENT] == RGB(0xA1,0xB2,0xC3) && edited;
                SetDlgItemText(IDC_PALETTE_DETAILS_AUTHOR, L"Автор Solarized");
                SetDlgItemText(IDC_PALETTE_DETAILS_DESCRIPTION, L"Первая строка\r\nВторая строка");
            }
            if(mode == 5) {
                const unsigned audit = (offered ? 1U : 0U) | (created ? 2U : 0U) | (edited ? 4U : 0U) |
                    (copyDialogAudit == 1 ? 8U : 0U) | (::IsWindowEnabled(GetDlgItem(IDC_PALETTE_CHOOSE_COLOR)) ? 16U : 0U) |
                    (::IsWindowEnabled(m_hex) ? 32U : 0U) | (!(::GetWindowLongPtrW(m_builtinNote, GWL_STYLE) & WS_VISIBLE) ? 64U : 0U);
                ::SetPropW(m_page.m_hWnd, L"FBE.PaletteCopySteps", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(audit)));
            }
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(offered && created && edited ? 1 : 2));
            const int command = mode == 5 ? IDOK : IDCANCEL;
            PostMessage(WM_COMMAND, MAKEWPARAM(command, BN_CLICKED), reinterpret_cast<LPARAM>(GetDlgItem(command).m_hWnd));
            return 0;
        }
        if(mode == 3) {
            const COLORREF globalBefore = ThemeManager::Color(THEME_COLOR_CONTROL);
            ::SendMessageW(m_hWnd, kPreviewSelect, THEME_COLOR_CONTROL, 0);
            ::SetWindowTextW(m_hex, L"#426891");
            COLORREF colors[THEME_COLOR_COUNT] = {}; PreviewColors(colors);
            bool changed = editable && colors[THEME_COLOR_CONTROL] == RGB(0x42,0x68,0x91) &&
                ThemeManager::Color(THEME_COLOR_CONTROL) == globalBefore;
            if(m_page.m_editorPage && !ThemeManager::IsHighContrast()) {
                const auto original = m_page.m_editorPage->BodyColorSettings();
                ::SendMessageW(m_hWnd, kPreviewSelect, ThemeDesignerBodySample::Background, 0);
                ::SetWindowTextW(m_hex, L"#A0B1C2");
                changed = m_bodyDraft.background == RGB(0xA0,0xB1,0xC2) &&
                    m_page.m_editorPage->BodyColorSettings().background == original.background && changed;
            }
            if(m_page.m_sourcePage && !ThemeManager::IsHighContrast()) {
                const auto original = m_page.m_sourcePage->SelectedColorOverrides();
                ::SendMessageW(m_hWnd, kPreviewSelect, kFirstXmlRole + XML_SRC_COLOR_TAG, 0);
                ::SetWindowTextW(m_hex, L"#6249A2");
                changed = m_xmlConfig.colors[SourceEditorColorXmlTagName] == RGB(0x62,0x49,0xA2) &&
                    m_page.m_sourcePage->SelectedColorOverrides() == original && changed;
            }
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(changed ? 1 : 2));
            PostMessage(WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), reinterpret_cast<LPARAM>(GetDlgItem(IDOK).m_hWnd));
            return 0;
        }
        bool passed = mode == 1 && !editable;
        unsigned audit = 0;
        const auto checkpoint = [&](unsigned bit) { if(passed) audit |= bit; };
        if(mode == 1 && !editable) {
            passed = ReadableInk(RGB(120,120,120)) == RGB(0,0,0) &&
                ReadableInk(RGB(110,110,110)) == RGB(255,255,255) && passed;
            const bool helpInitiallyVisible = m_helpText && (::GetWindowLongPtrW(m_helpText, GWL_STYLE) & WS_VISIBLE);
            if(m_helpButton && m_helpText) {
                ::SendMessageW(m_helpButton, BM_CLICK, 0, 0);
                const bool helpAfterClick = (::GetWindowLongPtrW(m_helpText, GWL_STYLE) & WS_VISIBLE) != 0;
                passed = helpInitiallyVisible != helpAfterClick && passed;
                ::SendMessageW(m_helpButton, BM_CLICK, 0, 0);
            } else passed = false;
            RECT field = {}; ::GetWindowRect(m_hex, &field);
            POINT center = {(field.left + field.right) / 2, (field.top + field.bottom) / 2};
            ::ScreenToClient(m_hWnd, &center);
            passed = !::IsWindowEnabled(m_hex) && m_tooltips.TextAtOwnerPoint(center) ==
                FbeLoadRuntimeStringByKey(L"fbe.settings.tooltip.general.palette_builtin", L"Create a copy of the built-in scheme before editing it.") && passed;
            const bool builtinVisible = m_builtinNote && (::GetWindowLongPtrW(m_builtinNote, GWL_STYLE) & WS_VISIBLE);
            if(m_helpText && !helpInitiallyVisible) ::SendMessageW(m_helpButton, BM_CLICK, 0, 0);
            const bool dpiLayoutPassed = VerifySimulatedDpiLayout();
            if(m_helpText && !helpInitiallyVisible) ::SendMessageW(m_helpButton, BM_CLICK, 0, 0);
            passed = builtinVisible && dpiLayoutPassed && passed;
        }
        if(mode == 2 && editable) {
            const bool clippingPassed = VerifyPreviewFrameClipping();
            const CString hexTip = m_tooltips.RegisteredText(m_hex);
            const CString recentTip = m_tooltips.RegisteredText(m_recent);
            const bool tooltipTexts = hexTip == FbeLoadRuntimeStringByKey(L"fbe.settings.tooltip.palette.hex", L"Enter a colour as #RRGGBB.") &&
                recentTip == FbeLoadRuntimeStringByKey(L"fbe.settings.tooltip.palette.recent", L"Choose a recently used colour.") &&
                hexTip.Find(L"#RRGGBB") >= 0 && hexTip != recentTip;
            const int index = m_page.m_acceptedPaletteIndex - INTERFACE_PALETTE_COUNT;
            COLORREF before[THEME_COLOR_COUNT] = {}, after[THEME_COLOR_COUNT] = {};
            ThemeManager::PreviewColors(static_cast<InterfaceTheme>(m_page.m_acceptedThemeIndex), INTERFACE_PALETTE_CLASSIC, &m_page.m_customPalettes[index], before);
            ::SendMessageW(m_hWnd, WM_COMMAND, MAKEWPARAM(IDC_PALETTE_RESET_COLOR, BN_CLICKED),
                reinterpret_cast<LPARAM>(GetDlgItem(IDC_PALETTE_RESET_COLOR).m_hWnd));
            ThemeManager::PreviewColors(static_cast<InterfaceTheme>(m_page.m_acceptedThemeIndex), INTERFACE_PALETTE_CLASSIC, &m_page.m_customPalettes[index], after);
            passed = clippingPassed && tooltipTexts && after[THEME_COLOR_WINDOW] != before[THEME_COLOR_WINDOW];
            const int customRow = m_page.m_acceptedPaletteIndex;
            CComboBox(m_themeList).SetCurSel(0);
            BOOL selectionHandled = FALSE;
            OnThemeSelected(CBN_SELENDOK, kThemeListId, m_themeList, selectionHandled);
            passed = !::IsWindowEnabled(m_hex) && m_page.m_acceptedPaletteIndex == 0 && passed;
            CComboBox(m_themeList).SetCurSel(customRow);
            OnThemeSelected(CBN_SELENDOK, kThemeListId, m_themeList, selectionHandled);
            COLORREF switched[THEME_COLOR_COUNT] = {};
            PreviewColors(switched);
            passed = ::IsWindowEnabled(m_hex) && m_page.m_acceptedPaletteIndex == customRow &&
                std::equal(std::begin(after), std::end(after), std::begin(switched)) && passed;
        }
        checkpoint(1);
        if(m_preview) {
            RECT bounds = {}; ::GetClientRect(m_preview, &bounds);
            const auto parts = PreviewParts(bounds.right, bounds.bottom);
            const POINT selectedText = {MulDiv(bounds.right, 100, 1000), MulDiv(bounds.bottom, 350, 600)};
            const int selectedHit = PreviewHitTest(selectedText, parts);
            if(selectedHit >= 0) {
                const auto roles = PreviewElementRoles(parts, selectedHit);
                passed = roles == std::vector<int>{THEME_COLOR_SELECTION_TEXT, THEME_COLOR_SELECTION_BACKGROUND} && passed;
                POINT screen = selectedText;
                ::ClientToScreen(m_preview, &screen);
                m_hoverPart = selectedHit;
                const bool hasSwatch = ShowPreviewTip(screen, parts[selectedHit]);
                CString label;
                m_page.m_paletteRole.GetLBText(THEME_COLOR_SELECTION_TEXT, label);
                wchar_t titleText[128] = {};
                TTGETTITLE title = {sizeof(title), 0, _countof(titleText), titleText};
                ::SendMessageW(m_previewTip, TTM_GETTITLE, 0, reinterpret_cast<LPARAM>(&title));
                const CString mouseInstructions = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.preview_mouse");
                passed = hasSwatch && ::IsWindowVisible(m_previewTip) && label == titleText &&
                    !mouseInstructions.IsEmpty() && m_previewTipText.Find(mouseInstructions) > 0 &&
                    m_previewTipText[0] == L'#' && passed;
                ::SendMessageW(m_preview, WM_MOUSELEAVE, 0, 0);
                passed = !::IsWindowVisible(m_previewTip) && m_hoverPart == -1 && passed;
                MONITORINFO monitor = {sizeof(monitor)};
                if(::GetMonitorInfoW(::MonitorFromPoint(screen, MONITOR_DEFAULTTONEAREST), &monitor)) {
                    const auto& work = monitor.rcWork;
                    const POINT anchors[] = {{work.left + 1, work.top + 1}, {work.right - 2, work.bottom - 2}};
                    for(const auto anchor : anchors) {
                        RECT tip = {};
                        passed = ShowPreviewTip(anchor, parts[selectedHit]) && ::GetWindowRect(m_previewTip, &tip) &&
                            tip.left >= work.left && tip.right <= work.right && tip.top >= work.top && tip.bottom <= work.bottom &&
                            !::PtInRect(&tip, anchor) && passed;
                        ClearPreviewHover();
                    }
                } else passed = false;
            } else {
                passed = false;
            }
            checkpoint(2);
            POINT hits[THEME_COLOR_COUNT] = {};
            bool found[THEME_COLOR_COUNT] = {};
            int remaining = THEME_COLOR_COUNT;
            for(int y = 0; y < bounds.bottom && remaining; ++y) for(int x = 0; x < bounds.right && remaining; ++x) {
                POINT point = {x, y};
                for(auto part = parts.rbegin(); part != parts.rend(); ++part) if(::PtInRect(&part->rect, point)) {
                    if(!found[part->role]) { found[part->role] = true; hits[part->role] = point; --remaining; }
                    break;
                }
            }
            const int originalRole = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel();
            COLORREF beforeSelection[THEME_COLOR_COUNT] = {}; PreviewColors(beforeSelection);
            ::RedrawWindow(m_preview, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
            for(const auto& target : {std::make_pair(321, THEME_COLOR_BORDER), std::make_pair(350, THEME_COLOR_TEXT),
                std::make_pair(580, THEME_COLOR_PRESSED)}) {
                const POINT point = {MulDiv(bounds.right, target.first, 1000), MulDiv(bounds.bottom, 365, 600)};
                ::SendMessageW(m_preview, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(point.x, point.y));
                passed = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel() == target.second && passed;
            }
            for(int role = 0; role < THEME_COLOR_COUNT; ++role) {
                if(!found[role]) { passed = false; continue; }
                ::SendMessageW(m_preview, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(hits[role].x, hits[role].y));
                passed = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel() == role &&
                    m_page.m_paletteRole.GetCurSel() == role && passed;
            }
            COLORREF afterSelection[THEME_COLOR_COUNT] = {}; PreviewColors(afterSelection);
            for(int role = 0; role < THEME_COLOR_COUNT; ++role) passed = beforeSelection[role] == afterSelection[role] && passed;
            checkpoint(4);
            CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).SetCurSel(originalRole);
            m_page.m_paletteRole.SetCurSel(originalRole);
            if(mode == 2 && editable) {
                ::SendMessageW(m_hWnd, kPreviewSelect, THEME_COLOR_TEXT, 0);
                wchar_t textDescription[256] = {}; ::GetWindowTextW(m_roleDescription, textDescription, _countof(textDescription));
                ::RedrawWindow(m_preview, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
                HDC markerDc = ::GetDC(m_preview);
                int textPart = -1;
                for(int i = static_cast<int>(parts.size()) - 1; i >= 0; --i)
                    if(parts[i].role == THEME_COLOR_TEXT) { textPart = i; break; }
                COLORREF previewColors[THEME_COLOR_COUNT] = {}; PreviewColors(previewColors);
                if(textPart >= 0 && markerDc) {
                    const COLORREF background = previewColors[parts[textPart].background];
                    const COLORREF expected = ReadableInk(background);
                    passed = ::GetPixel(markerDc, parts[textPart].rect.left, parts[textPart].rect.top) == expected && passed;
                } else passed = false;
                if(markerDc) ::ReleaseDC(m_preview, markerDc);
                const POINT hover = {MulDiv(bounds.right, 900, 1000), MulDiv(bounds.bottom, 145, 600)};
                const int hoverPart = PreviewHitTest(hover);
                ::SendMessageW(m_preview, WM_MOUSEMOVE, 0, MAKELPARAM(hover.x, hover.y));
                passed = hoverPart >= 0 && m_hoverPart == hoverPart && passed;
                ::SendMessageW(m_preview, WM_MOUSELEAVE, 0, 0);
                passed = m_hoverPart == -1 && passed;
                ::SendMessageW(m_hWnd, kPreviewSelect, THEME_COLOR_CONTROL, 0);
                wchar_t controlDescription[256] = {}; ::GetWindowTextW(m_roleDescription, controlDescription, _countof(controlDescription));
                passed = textDescription[0] && controlDescription[0] && wcscmp(textDescription, controlDescription) != 0 && passed;
                ::SetWindowTextW(m_hex, L"#123456");
                COLORREF colors[THEME_COLOR_COUNT] = {}; PreviewColors(colors);
                ::RedrawWindow(m_preview, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
                HDC dc = ::GetDC(m_preview);
                const COLORREF pixel = dc ? ::GetPixel(dc, MulDiv(bounds.right, 900, 1000), MulDiv(bounds.bottom, 145, 600)) : CLR_INVALID;
                bool captionButtons = dc != NULL;
                for(int index = 0; index < 3 && dc; ++index) {
                    const RECT button = PreviewCaptionButton(bounds.right, bounds.bottom, index);
                    const int x = (button.left + button.right) / 2, y = (button.top + button.bottom) / 2;
                    const int radius = max(2, min(button.right - button.left, button.bottom - button.top) / 5);
                    const int sampleY = index == 0 ? y + radius / 2 : index == 1 ? y - radius : y;
                    captionButtons = ::GetPixel(dc, x, sampleY) == colors[THEME_COLOR_TEXT] && captionButtons;
                }
                bool scriptToolbar = dc && m_previewScriptIcons.size() >= 3 &&
                    ::GetPixel(dc, MulDiv(bounds.right, 900, 1000), MulDiv(bounds.bottom, 210, 600)) == colors[THEME_COLOR_CONTROL];
                if(scriptToolbar) {
                    const int size = UiMetrics::ScaleForDpi(16, UiMetrics::DpiForWindow(m_preview));
                    const int gap = max(2, size / 5), top = MulDiv(bounds.bottom, 188, 600), bottom = MulDiv(bounds.bottom, 238, 600);
                    const int iconTop = top + (bottom - top - size) / 2;
                    for(int icon = 0; icon < 3; ++icon) {
                        bool visible = false;
                        for(int y = max(top + 2, iconTop); y < min(bottom - 2, iconTop + size); ++y)
                            for(int x = gap * 2 + icon * (size + gap); x < gap * 2 + icon * (size + gap) + size; ++x)
                                if(::GetPixel(dc, x, y) != colors[THEME_COLOR_CONTROL]) visible = true;
                        scriptToolbar = visible && scriptToolbar;
                    }
                }
                if(dc) ::ReleaseDC(m_preview, dc);
                passed = colors[THEME_COLOR_CONTROL] == RGB(0x12, 0x34, 0x56) && pixel == colors[THEME_COLOR_CONTROL] && captionButtons && scriptToolbar && passed;
                ::SendMessageW(m_hWnd, kPreviewSelect, THEME_COLOR_ACCENT, 0);
                ::SendMessageW(m_recent, CB_SETCURSEL, 0, 0);
                BOOL recentHandled = FALSE; OnRecentChanged(CBN_SELCHANGE, kRecentId, m_recent, recentHandled);
                PreviewColors(colors);
                passed = ::SendMessageW(m_recent, CB_GETCOUNT, 0, 0) > 0 && colors[THEME_COLOR_ACCENT] == RGB(0x12, 0x34, 0x56) && passed;
                ::SetWindowTextW(m_hex, L"#XYZ123");
                PreviewColors(colors);
                passed = colors[THEME_COLOR_ACCENT] == RGB(0x12, 0x34, 0x56) && passed;
                CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).SetCurSel(originalRole);
                m_page.m_paletteRole.SetCurSel(originalRole);
            }
            for(int previewMode = 1; previewMode <= 2; ++previewMode) {
                ::SendMessageW(m_previewMode, CB_SETCURSEL, previewMode, 0);
                const int expected = previewMode == 1 ? THEME_COLOR_HOVER : THEME_COLOR_ERROR;
                POINT sample = {MulDiv(bounds.right, 500, 1000), MulDiv(bounds.bottom, 160, 600)};
                ::SendMessageW(m_preview, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(sample.x, sample.y));
                passed = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel() == expected && passed;
            }
            ::SendMessageW(m_previewMode, CB_SETCURSEL, 4, 0);
            const int basicRoles[] = {THEME_COLOR_WINDOW, THEME_COLOR_CONTROL, THEME_COLOR_TEXT,
                THEME_COLOR_ACCENT, THEME_COLOR_SELECTION_BACKGROUND, THEME_COLOR_BORDER};
            COLORREF basicColors[THEME_COLOR_COUNT] = {}; PreviewColors(basicColors);
            for(int row = 0; row < static_cast<int>(_countof(basicRoles)); ++row) {
                const POINT sample = {MulDiv(bounds.right, 100, 1000), MulDiv(bounds.bottom, 55 + row * 98, 600)};
                ::SendMessageW(m_preview, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(sample.x, sample.y));
                ::RedrawWindow(m_preview, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
                HDC sampleDc = ::GetDC(m_preview);
                passed = CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel() == basicRoles[row] && sampleDc &&
                    ::GetPixel(sampleDc, sample.x, sample.y) == basicColors[basicRoles[row]] && passed;
                if(sampleDc) ::ReleaseDC(m_preview, sampleDc);
            }
            checkpoint(8);
            ::SendMessageW(m_previewMode, CB_SETCURSEL, 3, 0);
            BOOL handled = FALSE; OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
            const HWND selector = ::IsWindowVisible(m_previewTabs) ? m_previewTabs : m_previewMode;
            auto tabOrderValid = [&](bool expectRoleList) {
                std::vector<HWND> forward, backward;
                auto collect = [&](bool reverse, std::vector<HWND>& order) {
                    HWND current = selector;
                    for(int step = 0; step < 64; ++step) {
                        current = ::GetNextDlgTabItem(m_hWnd, current, reverse ? TRUE : FALSE);
                        if(!current) return false;
                        if(current == selector) return true;
                        if(std::find(order.begin(), order.end(), current) != order.end()) return false;
                        order.push_back(current);
                    }
                    return false;
                };
                if(!collect(false, forward) || !collect(true, backward) || forward.size() != backward.size() ||
                    !std::equal(forward.begin(), forward.end(), backward.rbegin())) return false;
                for(HWND required : {GetDlgItem(IDOK).m_hWnd, GetDlgItem(IDCANCEL).m_hWnd, m_hex, m_resetChanges})
                    if(::IsWindowVisible(required) && ::IsWindowEnabled(required) && std::find(forward.begin(), forward.end(), required) == forward.end()) return false;
                return (std::find(forward.begin(), forward.end(), m_roleTree) != forward.end()) == expectRoleList;
            };
            passed = tabOrderValid(true) && passed;
            const HWND previousFocus = ::GetFocus();
            ::SetFocus(selector);
            MSG tab = {}; tab.hwnd = selector; tab.message = WM_KEYDOWN; tab.wParam = VK_TAB;
            const bool tabHandled = ::IsDialogMessageW(m_hWnd, &tab) != FALSE;
            passed = tabHandled && ::GetFocus() == m_roleFilter && passed;
            ::SetFocus(m_roleTree);
            passed = ::IsWindowVisible(m_roleTree) && (::IsWindowVisible(m_preview) != FALSE) == m_rolesBesidePreview && passed;
            COLORREF keyboardBefore[THEME_COLOR_COUNT] = {}, keyboardAfter[THEME_COLOR_COUNT] = {};
            PreviewColors(keyboardBefore);
            for(int role = 0; role < THEME_COLOR_COUNT; ++role) {
                const HTREEITEM item = m_roleItems[role];
                const HTREEITEM previous = TreeView_GetPrevVisible(m_roleTree, item);
                if(!item || !previous) { passed = false; continue; }
                TreeView_SelectItem(m_roleTree, previous);
                ::SendMessageW(m_roleTree, WM_KEYDOWN, VK_DOWN, 0);
                ::SendMessageW(m_roleTree, WM_KEYUP, VK_DOWN, 0);
                passed = TreeView_GetSelection(m_roleTree) == item &&
                    CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).GetCurSel() == role && passed;
            }
            TreeView_Expand(m_roleTree, m_roleGroups[Trees], TVE_COLLAPSE);
            RefreshRoleTree();
            passed = !(TreeView_GetItemState(m_roleTree, m_roleGroups[Trees], TVIS_EXPANDED) & TVIS_EXPANDED) && passed;
            ::SendMessageW(m_hWnd, kPreviewSelect, THEME_COLOR_SELECTION_TEXT, 0);
            passed = TreeView_GetSelection(m_roleTree) == m_roleItems[THEME_COLOR_SELECTION_TEXT] &&
                (TreeView_GetItemState(m_roleTree, m_roleGroups[Trees], TVIS_EXPANDED) & TVIS_EXPANDED) && passed;
            const auto roleCount = [&]() {
                return std::count_if(std::begin(m_roleItems), std::end(m_roleItems), [](HTREEITEM item) { return item != nullptr; });
            };
            checkpoint(16);
            ::SetWindowTextW(m_roleFilter, L"selectionBackground");
            passed = roleCount() == 1 && m_roleItems[THEME_COLOR_SELECTION_BACKGROUND] &&
                TreeView_GetParent(m_roleTree, m_roleItems[THEME_COLOR_SELECTION_BACKGROUND]) == m_roleGroups[Trees] && passed;
            ::SendMessageW(m_hWnd, kPreviewSelect, THEME_COLOR_TEXT, 0);
            passed = ::GetWindowTextLengthW(m_roleFilter) == 0 &&
                roleCount() == kFirstDetailedXmlRole && passed;
            ::SendMessageW(m_changedRoles, BM_SETCHECK, BST_CHECKED, 0);
            RefreshRoleTree();
            const auto changedCount = roleCount();
            passed = changedCount < THEME_COLOR_COUNT && (editable || changedCount == 0) && passed;
            ::SendMessageW(m_changedRoles, BM_SETCHECK, BST_UNCHECKED, 0);
            RefreshRoleTree();
            PreviewColors(keyboardAfter);
            for(int role = 0; role < THEME_COLOR_COUNT; ++role)
                passed = keyboardBefore[role] == keyboardAfter[role] && passed;
            ::SendMessageW(m_previewMode, CB_SETCURSEL, 0, 0);
            OnPreviewModeChanged(CBN_SELCHANGE, kPreviewModeId, m_previewMode, handled);
            passed = (::IsWindowVisible(m_roleTree) != FALSE) == m_rolesBesidePreview &&
                ::IsWindowVisible(m_preview) && tabOrderValid(m_rolesBesidePreview) && passed;
            checkpoint(32);
            if(previousFocus && ::IsWindow(previousFocus)) ::SetFocus(previousFocus);
            CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).SetCurSel(originalRole);
            m_page.m_paletteRole.SetCurSel(originalRole);
            RECT window = {}, oldPreview = {}, newPreview = {};
            MINMAXINFO limits = {}; ::SendMessageW(m_hWnd, WM_GETMINMAXINFO, 0, reinterpret_cast<LPARAM>(&limits));
            passed = limits.ptMinTrackSize.x == m_minTrack.cx && limits.ptMinTrackSize.y == m_minTrack.cy &&
                m_minTrack.cx > 0 && m_minTrack.cy > 0 && passed;
            ::GetWindowRect(m_hWnd, &window); ::GetWindowRect(m_preview, &oldPreview);
            const bool startedWide = m_rolesBesidePreview;
            auto previewKeepsProportions = [&]() {
                RECT area = {}; ::GetClientRect(m_preview, &area);
                const int width = area.right - area.left, height = area.bottom - area.top;
                const POINT accent = {MulDiv(width, 400, 1000), MulDiv(height, 420, 600)};
                const auto parts = PreviewParts(width, height);
                const int hit = PreviewHitTest(accent);
                return width > 0 && height > 0 && abs(width * 600 - height * 1000) <= 1000 &&
                    hit >= 0 && hit < static_cast<int>(parts.size()) && parts[hit].role == THEME_COLOR_ACCENT;
            };
            unsigned resizeAudit = previewKeepsProportions() ? 1U : 0U;
            ::SetWindowPos(m_hWnd, NULL, 0, 0, window.right - window.left + 200, window.bottom - window.top,
                SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            if(previewKeepsProportions()) resizeAudit |= 2U;
            ::SetWindowPos(m_hWnd, NULL, 0, 0, window.right - window.left, window.bottom - window.top + 100,
                SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            if(previewKeepsProportions()) resizeAudit |= 4U;
            ::SetPropW(m_page.m_hWnd, L"FBE.PaletteResizeAudit", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(resizeAudit)));
            passed = resizeAudit == 7U && passed;
            ::SetWindowPos(m_hWnd, NULL, 0, 0, window.right - window.left + 80, window.bottom - window.top + 60,
                SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            ::GetWindowRect(m_preview, &newPreview);
            if(startedWide == m_rolesBesidePreview) {
                passed = newPreview.right - newPreview.left > oldPreview.right - oldPreview.left &&
                    newPreview.bottom - newPreview.top > oldPreview.bottom - oldPreview.top && passed;
            } else {
                const int minimum = UiMetrics::ScaleForDpi(300, UiMetrics::DpiForWindow(m_hWnd));
                passed = newPreview.right - newPreview.left >= minimum && previewKeepsProportions() && passed;
            }
            checkpoint(128);
            ::SetWindowPos(m_hWnd, NULL, 0, 0, window.right - window.left, window.bottom - window.top,
                SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            passed = VerifyInteractivePreviews() && VerifyReadOnlyPreviews() && VerifyPaneDividers() && passed;
            const DWORD gdiBefore = ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
            for(int iteration = 0; iteration < 40; ++iteration) {
                ::SendMessageW(m_hWnd, kPreviewSelect, iteration % THEME_COLOR_COUNT, 0);
                ::RedrawWindow(m_preview, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
            }
            const DWORD gdiAfter = ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
            passed = gdiAfter <= gdiBefore + 2 && passed;
            checkpoint(256);
            CComboBox(GetDlgItem(IDC_PALETTE_ROLE)).SetCurSel(originalRole);
            m_page.m_paletteRole.SetCurSel(originalRole);
            RefreshColorInfo();
            if(mode == 2 && editable) {
                const int originalIndex = m_startAccepted - INTERFACE_PALETTE_COUNT;
                COLORREF expected[THEME_COLOR_COUNT] = {}, actual[THEME_COLOR_COUNT] = {};
                if(originalIndex < 0 || originalIndex >= static_cast<int>(m_startCustom.size())) passed = false;
                else {
                    ThemeManager::PreviewColors(static_cast<InterfaceTheme>(m_page.m_acceptedThemeIndex), INTERFACE_PALETTE_CLASSIC, &m_startCustom[originalIndex], expected);
                    BOOL resetHandled = FALSE; OnResetChanges(BN_CLICKED, kResetChangesId, m_resetChanges, resetHandled);
                    PreviewColors(actual);
                    for(int role = 0; role < THEME_COLOR_COUNT; ++role) passed = expected[role] == actual[role] && passed;
                }
            }
            checkpoint(512);
            if(mode == 2) {
                const DWORD beforeDpi = ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
                const DWORD beforeDpiUser = ::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS);
                passed = VerifySimulatedDpiLayout() && passed;
                RECT suggested = {}; ::GetWindowRect(m_hWnd, &suggested);
                for(int iteration = 0; iteration < 30; ++iteration) {
                    const UINT dpi = iteration % 2 ? 96 : 120;
                    m_testLayoutDpi = dpi;
                    ::SendMessageW(m_hWnd, WM_DPICHANGED, MAKEWPARAM(dpi, dpi), reinterpret_cast<LPARAM>(&suggested));
                    passed = m_scaledFont && reinterpret_cast<HFONT>(::SendMessageW(m_resetChanges, WM_GETFONT, 0, 0)) == m_scaledFont &&
                        ::SendMessageW(m_roleTree, TVM_GETITEMHEIGHT, 0, 0) == (UiMetrics::ScaleForDpi(kRoleRowHeight, dpi) & ~1) && passed;
                }
                m_testLayoutDpi = 0;
                const UINT actualDpi = UiMetrics::DpiForWindow(m_hWnd);
                ::SendMessageW(m_hWnd, WM_DPICHANGED, MAKEWPARAM(actualDpi, actualDpi), reinterpret_cast<LPARAM>(&suggested));
                const DWORD afterDpi = ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
                const DWORD afterDpiUser = ::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS);
                ::SetPropW(m_page.m_hWnd, L"FBE.PaletteGdiBefore", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(beforeDpi)));
                ::SetPropW(m_page.m_hWnd, L"FBE.PaletteGdiAfter", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(afterDpi)));
                ::SetPropW(m_page.m_hWnd, L"FBE.PaletteUserBefore", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(beforeDpiUser)));
                ::SetPropW(m_page.m_hWnd, L"FBE.PaletteUserAfter", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(afterDpiUser)));
                passed = afterDpi <= beforeDpi + 2 && afterDpiUser <= beforeDpiUser + 2 && passed;
            }
            wchar_t capturePath[MAX_PATH] = {};
            const DWORD captureLength = ::GetEnvironmentVariableW(L"FBE_NEXT_PALETTE_PREVIEW_CAPTURE", capturePath, _countof(capturePath));
            if(mode == 2 && captureLength > 0 && captureLength < _countof(capturePath)) {
                RECT frame = {}; ::GetWindowRect(m_hWnd, &frame);
                CImage image;
                if(image.Create(frame.right - frame.left, frame.bottom - frame.top, 32)) {
                    HDC dc = image.GetDC();
                    const bool captured = dc && ::PrintWindow(m_hWnd, dc, 0);
                    if(dc) image.ReleaseDC();
                    if(captured) image.Save(capturePath);
                }
            }
            wchar_t artifactDirectory[MAX_PATH] = {};
            const DWORD artifactLength = ::GetEnvironmentVariableW(L"FBE_NEXT_PALETTE_EXAMPLES_DIR", artifactDirectory, _countof(artifactDirectory));
            if(mode == 2 && artifactLength > 0 && artifactLength < _countof(artifactDirectory))
                passed = CapturePaletteExamples(artifactDirectory) && passed;
        } else passed = false;
        checkpoint(64);
        ::SetPropW(m_page.m_hWnd, L"FBE.PaletteInteractionAudit", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(audit)));
        ::SetPropW(m_page.m_hWnd, L"FBE.PaletteManagerResult", reinterpret_cast<HANDLE>(passed ? 1 : 2));
        PostMessage(WM_COMMAND, MAKEWPARAM(IDCANCEL, BN_CLICKED), reinterpret_cast<LPARAM>(GetDlgItem(IDCANCEL).m_hWnd));
        return 0;
    }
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
            if(source && editor && fonts.bodySize) source->SetPreviewFontSize(*fonts.bodySize);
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
            stage(ComplexAppearanceComponent::Fonts, [body, xml, size] {
                return _Settings.GetStoredFont() == body && _Settings.GetStoredSrcFont() == xml &&
                    _Settings.GetStoredFontSize() == size;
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

LRESULT CSettingsGeneralPage::OnInitDialog(UINT, WPARAM, LPARAM, BOOL&)
{
	FbeApplyRuntimeDialogLocalization(m_hWnd, IDD_SETTINGS_GENERAL);
	m_language = GetDlgItem(IDC_LANG);
	m_originalTheme = _Settings.GetInterfaceTheme();
	m_interfaceTheme = GetDlgItem(IDC_INTERFACE_THEME);
	m_interfacePalette = GetDlgItem(IDC_INTERFACE_PALETTE);
	m_interfacePalette.SetDroppedWidth(UiMetrics::ScaleForDpi(450, UiMetrics::DpiForWindow(m_hWnd)));
	::SetWindowSubclass(m_interfaceTheme, ThemeComboSubclassProc, 1, reinterpret_cast<DWORD_PTR>(this));
	::SetWindowSubclass(m_interfacePalette, ThemeComboSubclassProc, 1, reinterpret_cast<DWORD_PTR>(this));
	UpdateThemeComboItemHeight(m_interfaceTheme); UpdateThemeComboItemHeight(m_interfacePalette);
	m_paletteRole = GetDlgItem(IDC_PALETTE_ROLE);
	m_originalPalette = ThemeManager::GetNamedPalette();
	m_originalCustomPaletteActive = ThemeManager::GetCustomPalette(m_originalCustomPalette);
	for(int index = 0; index < INTERFACE_PALETTE_COUNT; ++index)
		if(_Settings.GetInterfacePalette() == PaletteId(index)) m_acceptedPaletteIndex = index;
	m_scriptIconSize = GetDlgItem(IDC_SCRIPT_ICON_SIZE);
	m_mainToolbarIconSize = GetDlgItem(IDC_MAIN_TOOLBAR_ICON_SIZE);
	m_interfaceIconScale = GetDlgItem(IDC_INTERFACE_ICON_SCALE);
	m_genreCatalog = GetDlgItem(IDC_GENRE_CATALOG);
	m_descriptionLayout = GetDlgItem(IDC_DESCRIPTION_LAYOUT);
	SetText(m_hWnd, IDC_DESCRIPTION_LAYOUT_LABEL, L"fbe.description.layout", L"Description layout:");
	SetText(m_hWnd, IDC_SHOW_TREE_IN_DESCRIPTION, L"fbe.settings.tree_in_description", L"Show document tree in Description");
	CheckDlgButton(IDC_SHOW_TREE_IN_DESCRIPTION, _Settings.ShowTreeInDescription() ? BST_CHECKED : BST_UNCHECKED);
	SetText(m_hWnd, IDC_DOCUMENT_TREE_EXPANSION_LABEL, L"fbe.settings.document_tree.expansion", L"Expand tree when opening a book:");
	CComboBox treeExpansion(GetDlgItem(IDC_DOCUMENT_TREE_EXPANSION));
	treeExpansion.AddString(FbeLoadRuntimeStringByKey(L"fbe.settings.document_tree.full", L"Expand all branches"));
	treeExpansion.AddString(FbeLoadRuntimeStringByKey(L"fbe.settings.document_tree.first_level", L"Expand only the first level"));
	treeExpansion.AddString(FbeLoadRuntimeStringByKey(L"fbe.settings.document_tree.collapsed", L"Keep collapsed"));
	treeExpansion.SetCurSel(static_cast<int>(_Settings.GetDocumentTreeExpansion()));
	m_descriptionLayout.AddString(FbeLoadRuntimeStringByKey(L"fbe.description.modern", L"Modern"));
	m_descriptionLayout.AddString(FbeLoadRuntimeStringByKey(L"fbe.description.classic", L"Classic"));
	m_descriptionLayout.SetCurSel(_Settings.GetStoredDescriptionLayout() == L"classic" ? 1 : 0);
	m_defaultEncoding = GetDlgItem(IDC_DEFAULT_ENC);
	m_keepEncoding = GetDlgItem(IDC_KEEP);
	m_restorePosition = GetDlgItem(IDC_RESTORE_POS);
	m_updateChannel = GetDlgItem(IDC_UPDATE_CHANNEL);
	m_tooltips.Initialize(m_hWnd);
	m_tooltips.Add(m_language, L"fbe.settings.tooltip.general.language", L"Interface language. System default uses the Windows language.");
	for(HWND control : {m_interfaceTheme.m_hWnd, GetDlgItem(IDC_INTERFACE_THEME_LABEL).m_hWnd})
		m_tooltips.Add(control, L"fbe.settings.tooltip.general.interface_theme", L"Automatic follows Windows for the Classic scheme. Other schemes set their own light or dark appearance.");
	for(HWND control : {m_interfacePalette.m_hWnd, GetDlgItem(IDC_INTERFACE_PALETTE_LABEL).m_hWnd})
		m_tooltips.Add(control, L"fbe.settings.tooltip.general.interface_palette", L"Choose interface colours independently of the Windows mode. High Contrast uses system colours.");
	m_tooltips.Add(GetDlgItem(IDC_INTERFACE_PALETTE_COPY), L"fbe.settings.tooltip.general.palette_copy", L"Create a copy of the selected palette. It is saved when you confirm settings.");
	m_tooltips.Add(GetDlgItem(IDC_PALETTE_MANAGE), L"fbe.settings.tooltip.general.palette_manage", L"Import, export and edit custom colour schemes.");
	m_tooltips.Add(GetDlgItem(IDC_APPEARANCE_THEME_PREVIEW), L"fbe.settings.tooltip.general.interface_palette", L"Preview the selected interface colours.");
	m_tooltips.Add(GetDlgItem(IDC_APPEARANCE_ICON_PREVIEW), L"fbe.settings.tooltip.general.main_toolbar_icon_size", L"Preview the selected toolbar icon sizes.");
	m_tooltips.Add(GetDlgItem(IDC_PALETTE_IMPORT), L"fbe.settings.tooltip.general.palette_import", L"Import a JSON palette. It is saved when you confirm settings.");
	m_tooltips.Add(GetDlgItem(IDC_PALETTE_EXPORT), L"fbe.settings.tooltip.general.palette_export", L"Export the selected custom palette to a JSON file.");
	m_tooltips.Add(GetDlgItem(IDC_PALETTE_RENAME), L"fbe.settings.tooltip.general.palette_rename", L"Rename the selected custom palette. The change is saved when you confirm settings.");
	m_tooltips.Add(GetDlgItem(IDC_PALETTE_DELETE), L"fbe.settings.tooltip.general.palette_delete", L"Delete the selected custom palette when you confirm settings. Cancel keeps it.");
	m_tooltips.AddDisabledControlArea(GetDlgItem(IDC_PALETTE_RENAME), L"fbe.settings.tooltip.general.palette_rename", L"Rename the selected custom palette. The change is saved when you confirm settings.");
	m_tooltips.AddDisabledControlArea(GetDlgItem(IDC_PALETTE_DELETE), L"fbe.settings.tooltip.general.palette_delete", L"Delete the selected custom palette when you confirm settings. Cancel keeps it.");
	for(HWND control : {m_paletteRole.m_hWnd, GetDlgItem(IDC_PALETTE_ROLE_LABEL).m_hWnd, GetDlgItem(IDC_PALETTE_CHOOSE_COLOR).m_hWnd, GetDlgItem(IDC_PALETTE_RESET_COLOR).m_hWnd})
		m_tooltips.Add(control, L"fbe.settings.tooltip.general.palette_color", L"Edit a colour in a custom palette. Use the base colour to restore inheritance; Cancel discards changes.");
	m_tooltips.Add(GetDlgItem(IDC_PALETTE_CONTRAST), L"fbe.settings.tooltip.general.palette_contrast", L"Shows the lowest contrast of normal text against the window, control, selection, hover and pressed backgrounds.");
	for(HWND control : {m_descriptionLayout.m_hWnd, GetDlgItem(IDC_DESCRIPTION_LAYOUT_LABEL).m_hWnd})
		m_tooltips.Add(control, L"fbe.settings.tooltip.general.description_layout", L"Choose the Description layout. Modern uses compact, collapsible sections; Classic keeps the familiar FictionBook Editor field order. This does not change FB2 data.");
	for(HWND control : {m_scriptIconSize.m_hWnd, GetDlgItem(IDC_SCRIPT_ICON_SIZE_LABEL).m_hWnd})
		m_tooltips.Add(control, L"fbe.settings.tooltip.general.script_icon_size", L"Sets the base icon size in the script tree and script toolbars. Available sizes: 16, 20, 24 and 32 pixels.");
	for(HWND control : {m_mainToolbarIconSize.m_hWnd, GetDlgItem(IDC_MAIN_TOOLBAR_ICON_SIZE_LABEL).m_hWnd})
		m_tooltips.Add(control, L"fbe.settings.tooltip.general.main_toolbar_icon_size", L"Sets the base size of the main toolbar icons independently of script icons.");
	for(HWND control : {m_interfaceIconScale.m_hWnd, GetDlgItem(IDC_INTERFACE_ICON_SCALE_LABEL).m_hWnd})
		m_tooltips.Add(control, L"fbe.settings.tooltip.general.interface_icon_scale", L"Follow the Windows scale or set a fixed scale for interface icons.");
	m_tooltips.Add(m_genreCatalog, L"fbe.settings.tooltip.general.genre_catalog", L"Selects genres available when editing book metadata.");
	m_tooltips.Add(m_restorePosition, L"fbe.settings.tooltip.general.restore_position", L"Restores the saved reading or editing position when reopening a document.");
	m_tooltips.Add(m_defaultEncoding, L"fbe.settings.tooltip.general.default_encoding", L"Encoding used when saving if the original encoding is not kept.");
	m_tooltips.Add(m_keepEncoding, L"fbe.settings.tooltip.general.keep_encoding", L"Keeps the encoding in which the document was opened whenever possible.");
	m_tooltips.Add(m_updateChannel, L"fbe.settings.tooltip.general.update_channel", L"Controls which application versions are offered by the built-in updater.");
	m_tooltips.Add(GetDlgItem(IDC_CREATE_BACKUP_FILE), L"fbe.settings.tooltip.general.backup", L"Creates a .bak copy before saving an existing file.");
	m_tooltips.Add(GetDlgItem(IDC_SHOW_FULL_PATH_IN_WINDOW_TITLE), L"fbe.settings.tooltip.general.full_path", L"Shows the complete file path in the application window title.");
	m_tooltips.Add(GetDlgItem(IDC_SHOW_TREE_IN_DESCRIPTION), L"fbe.settings.tooltip.general.tree_in_description", L"Allows the document tree to be shown in Description when the tree is enabled.");

	SetText(m_hWnd, IDC_OPTIONS_INTERFACE_GROUP, L"fbe.dialog.idd_options.interface", L"Interface");
	SetText(m_hWnd, IDC_OPTIONS_LANGUAGE_LABEL, L"fbe.dialog.idd_options.language", L"Language:");
	SetText(m_hWnd, IDC_INTERFACE_THEME_LABEL, L"fbe.dialog.idd_options.interface_theme", L"Interface theme:");
	SetText(m_hWnd, IDC_INTERFACE_PALETTE_LABEL, L"fbe.settings.interface_palette", L"Interface palette:");
	SetText(m_hWnd, IDC_INTERFACE_PALETTE_COPY, L"fbe.settings.palette.copy", L"Create copy...");
	SetText(m_hWnd, IDC_PALETTE_MANAGE, L"fbe.settings.palette.configure", L"Configure colour schemes...");
	SetText(m_hWnd, IDC_PALETTE_IMPORT, L"fbe.settings.palette.import", L"Import...");
	SetText(m_hWnd, IDC_PALETTE_EXPORT, L"fbe.settings.palette.export", L"Export...");
	SetText(m_hWnd, IDC_PALETTE_RENAME, L"fbe.settings.palette.rename", L"Rename...");
	SetText(m_hWnd, IDC_PALETTE_DELETE, L"fbe.settings.palette.delete", L"Delete");
	SetText(m_hWnd, IDC_PALETTE_ROLE_LABEL, L"fbe.settings.palette.role", L"Colour role:");
	SetText(m_hWnd, IDC_PALETTE_CHOOSE_COLOR, L"fbe.settings.palette.choose_color", L"Choose colour...");
	SetText(m_hWnd, IDC_PALETTE_RESET_COLOR, L"fbe.settings.palette.reset_color", L"Use base colour");
	SetText(m_hWnd, IDC_SCRIPT_ICON_SIZE_LABEL, L"fbe.settings.script_icon_size", L"Script icon size:");
	SetText(m_hWnd, IDC_MAIN_TOOLBAR_ICON_SIZE_LABEL, L"fbe.settings.main_toolbar_icon_size", L"Main toolbar icon size:");
	SetText(m_hWnd, IDC_INTERFACE_ICON_SCALE_LABEL, L"fbe.settings.interface_icon_scale", L"Interface icon scale:");
	SetText(m_hWnd, IDC_OPTIONS_GENRE_CATALOG_LABEL, L"fbe.dialog.idd_options.genre_catalog", L"Genre catalog:");
	SetText(m_hWnd, IDC_SETTINGS_OTHER_OPEN_GROUP, L"fbe.dialog.idd_setting_other.open_file", L"Open file");
	SetText(m_hWnd, IDC_RESTORE_POS, L"fbe.dialog.idd_setting_other.restore_position", L"Restore position");
	SetText(m_hWnd, IDC_SETTINGS_OTHER_SAVE_GROUP, L"fbe.dialog.idd_setting_other.save_file", L"Saving");
	SetText(m_hWnd, IDC_SETTINGS_OTHER_ENCODING, L"fbe.dialog.idd_setting_other.default_encoding", L"Default encoding:");
	SetText(m_hWnd, IDC_KEEP, L"fbe.dialog.idd_setting_other.keep_manual", L"Keep original encoding");
	SetText(m_hWnd, IDC_FBE_NEXT_SAVING_GROUP, L"fbe.dialog.idd_setting_next.saving", L"Backup");
	SetText(m_hWnd, IDC_CREATE_BACKUP_FILE, L"fbe.dialog.idd_setting_next.create_backup_file", L"Create a backup copy (.bak) when saving an existing file");
	SetText(m_hWnd, IDC_FBE_NEXT_WINDOW_TITLE_GROUP, L"fbe.dialog.idd_setting_next.window_title", L"Window title");
	SetText(m_hWnd, IDC_SHOW_FULL_PATH_IN_WINDOW_TITLE, L"fbe.dialog.idd_setting_next.show_full_path_in_window_title", L"Show full file path in the window title");
	SetText(m_hWnd, IDC_FBE_NEXT_UPDATES_GROUP, L"fbe.dialog.idd_setting_next.updates", L"Updates");
	SetText(m_hWnd, IDC_UPDATE_CHANNEL_LABEL, L"fbe.dialog.idd_setting_next.update_channel", L"Update channel:");
	ConfigureInterfaceTheme(m_darkThemeSupported);
	for(int row = 0; row < INTERFACE_PALETTE_COUNT; ++row) {
		const InterfacePalette index = PaletteForRow(row);
		if(index == INTERFACE_PALETTE_CLASSIC) m_interfacePalette.AddString(FbeLoadRuntimeStringByKey(L"fbe.settings.palette.classic", L"Classic (Windows mode)"));
		else if(index == INTERFACE_PALETTE_GRAPHITE) m_interfacePalette.AddString(FbeLoadRuntimeStringByKey(L"fbe.settings.palette.graphite", L"Graphite"));
		else if(index == INTERFACE_PALETTE_NAVY) m_interfacePalette.AddString(FbeLoadRuntimeStringByKey(L"fbe.settings.palette.navy", L"Dark blue"));
		else if(index == INTERFACE_PALETTE_SEPIA) m_interfacePalette.AddString(FbeLoadRuntimeStringByKey(L"fbe.settings.palette.sepia", L"Sepia"));
		else if(index == INTERFACE_PALETTE_HIGH_CONTRAST_LIGHT)
			m_interfacePalette.AddString(FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_setting_next.source_palette.high_contrast_light", L"High contrast light"));
		else if(index == INTERFACE_PALETTE_HIGH_CONTRAST_DARK)
			m_interfacePalette.AddString(FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_setting_next.source_palette.high_contrast_dark", L"High contrast dark"));
		else m_interfacePalette.AddString(ThemeManager::NamedPaletteName(index));
	}
	m_acceptedPaletteIndex = RowForPalette(static_cast<InterfacePalette>(m_acceptedPaletteIndex));
	m_complexThemes = ComplexThemes::ListProfile();
	m_loadedComplexThemes = m_complexThemes;
	for(const ThemeManager::CustomPalette& palette : ThemeManager::ListCustomPalettesInProfile()) {
		const CString label(palette.name.c_str());
		const int index = m_interfacePalette.AddString(label);
		if(index < 0) break;
		m_customPalettes.push_back(palette);
		if(_Settings.GetInterfacePalette() == CString(L"custom:") + palette.id.c_str()) m_acceptedPaletteIndex = index;
	}
	// Keep an unavailable stored preference untouched while showing the usable fallback.
	if(!PaletteItemAvailable(m_acceptedPaletteIndex)) m_acceptedPaletteIndex = INTERFACE_PALETTE_CLASSIC;
	m_interfacePalette.SetCurSel(m_acceptedPaletteIndex);
	CString roles = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.roles", L"Window|Control|Text|Border|Separator|Secondary text|Disabled text|Selection background|Selection text|Hover|Pressed|Focus|Accent|Error|Warning|Success");
	int rolePosition = 0;
	for(int role = 0; role < THEME_COLOR_COUNT; ++role) m_paletteRole.AddString(roles.Tokenize(L"|", rolePosition));
	m_paletteRole.SetCurSel(0);
	UpdatePaletteColorControls();
	FitLocalizedLayout();
	::ShowWindow(GetDlgItem(IDC_DESCRIPTION_LAYOUT_LABEL), SW_HIDE);
	::ShowWindow(GetDlgItem(IDC_DESCRIPTION_LAYOUT), SW_HIDE);

	m_language.SetDroppedWidth(320);
	const DWORD currentLanguage = _Settings.GetInterfaceLanguageID();
	int selectedLanguage = 0;
	bool currentLanguagePresent = false;
	wchar_t text[MAX_LOAD_STRING + 1];
	for(int i = 0; i < _countof(kInterfaceLanguages); ++i)
	{
		if(kInterfaceLanguages[i].localeName && !FbeIsRuntimeLocaleInstalled(kInterfaceLanguages[i].localeName))
			continue;
		if(FbeLoadString(_Module.GetResourceInstance(), kInterfaceLanguages[i].stringId, text, MAX_LOAD_STRING))
		{
			const int item = m_language.AddString(text);
			m_language.SetItemData(item, kInterfaceLanguages[i].languageId);
			if(kInterfaceLanguages[i].languageId == currentLanguage) { selectedLanguage = item; currentLanguagePresent = true; }
		}
	}
	if(!currentLanguagePresent)
	{
		for(int i = 0; i < _countof(kInterfaceLanguages); ++i)
			if(kInterfaceLanguages[i].languageId == currentLanguage && FbeLoadString(_Module.GetResourceInstance(), kInterfaceLanguages[i].stringId, text, MAX_LOAD_STRING))
			{
				selectedLanguage = m_language.AddString(text);
				m_language.SetItemData(selectedLanguage, currentLanguage);
				break;
			}
	}
	m_language.SetCurSel(selectedLanguage);
	for(int size : {16, 20, 24, 32}) {
		CString iconText; iconText.Format(L"%d \x00d7 %d", size, size);
		const int index = m_scriptIconSize.AddString(iconText); m_scriptIconSize.SetItemData(index, size);
		if(size == _Settings.GetScriptIconSize()) m_scriptIconSize.SetCurSel(index);
		const int mainIndex = m_mainToolbarIconSize.AddString(iconText); m_mainToolbarIconSize.SetItemData(mainIndex, size);
		if(size == _Settings.GetMainToolbarIconSize()) m_mainToolbarIconSize.SetCurSel(mainIndex);
	}
	for (int percent : {0, 100, 125, 150, 175, 200}) {
		CString label;
		if (percent) label.Format(L"%d%%", percent);
		else label = FbeLoadRuntimeStringByKey(L"fbe.settings.interface_icon_scale.windows", L"As in Windows");
		const int index = m_interfaceIconScale.AddString(label);
		m_interfaceIconScale.SetItemData(index, percent);
		if (percent == _Settings.GetInterfaceIconScale()) m_interfaceIconScale.SetCurSel(index);
	}
	m_genreCatalog.AddString(FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_options.genre_catalog.standard", L"Standard"));
	m_genreCatalog.AddString(FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_options.genre_catalog.librusec", L"Librusec"));
	m_genreCatalog.SetCurSel(_Settings.GetGenreCatalog() == GenreCatalog::Librusec ? 1 : 0);

	if(FbeLoadString(_Module.GetResourceInstance(), IDS_ENCODINGS, text, _countof(text)))
	{
		for(TCHAR* encoding = text; *encoding; )
		{
			size_t length = _tcscspn(encoding, _T(","));
			if(encoding[length]) encoding[length++] = _T('\0');
			if(*encoding) m_defaultEncoding.AddString(encoding);
			encoding += length;
		}
	}
	int encodingIndex = m_defaultEncoding.SelectString(0, _Settings.GetDefaultEncoding());
	if(encodingIndex == CB_ERR) encodingIndex = m_defaultEncoding.AddString(_Settings.GetDefaultEncoding());
	m_defaultEncoding.SetCurSel(encodingIndex);
	m_keepEncoding.SetCheck(_Settings.KeepEncoding() ? BST_CHECKED : BST_UNCHECKED);
	m_restorePosition.SetCheck(_Settings.RestoreFilePosition() ? BST_CHECKED : BST_UNCHECKED);
	CheckDlgButton(IDC_CREATE_BACKUP_FILE, _Settings.GetCreateBackupFile() ? BST_CHECKED : BST_UNCHECKED);
	CheckDlgButton(IDC_SHOW_FULL_PATH_IN_WINDOW_TITLE, _Settings.GetShowFullPathInWindowTitle() ? BST_CHECKED : BST_UNCHECKED);
	m_updateChannel.AddString(FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_setting_next.update_channel.stable", L"Stable versions (recommended)"));
	m_updateChannel.AddString(FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_setting_next.update_channel.prerelease", L"Prerelease versions (Beta / RC)"));
	m_updateChannel.SetCurSel(_Settings.GetUpdateChannel() == UpdateChannel::Prerelease ? 1 : 0);
	return 1;
}

void CSettingsGeneralPage::FitLocalizedLayout()
{
	const UINT dpi = UiMetrics::DpiForWindow(m_hWnd);
	const int margin = UiMetrics::ScaleForDpi(8, dpi);
	const int gap = UiMetrics::ScaleForDpi(8, dpi);
	const int padding = UiMetrics::ScaleForDpi(10, dpi);
	const int rowGap = UiMetrics::ScaleForDpi(2, dpi);
	const int minimumTextHeight = UiMetrics::ScaleForDpi(26, dpi);
	auto bounds = [this](int id) {
		CRect result;
		::GetWindowRect(GetDlgItem(id), &result);
		::MapWindowPoints(NULL, m_hWnd, reinterpret_cast<POINT*>(&result), 2);
		return result;
	};
	auto place = [this](int id, const CRect& rect) {
		::SetWindowPos(GetDlgItem(id), NULL, rect.left, rect.top, rect.Width(), rect.Height(),
			SWP_NOZORDER | SWP_NOACTIVATE);
	};
	auto measure = [this](int id, int width, bool wrap) {
		HWND control = GetDlgItem(id);
		CString caption;
		const int length = ::GetWindowTextLengthW(control);
		::GetWindowTextW(control, caption.GetBuffer(length + 1), length + 1);
		caption.ReleaseBuffer();
		HDC dc = ::GetDC(control);
		if(!dc) return CSize(0, 0);
		HFONT font = reinterpret_cast<HFONT>(::SendMessage(control, WM_GETFONT, 0, 0));
		HGDIOBJ previous = font ? ::SelectObject(dc, font) : NULL;
		RECT text = { 0, 0, max(1, width), 0 };
		::DrawTextW(dc, caption, caption.GetLength(), &text,
			DT_CALCRECT | (wrap ? DT_WORDBREAK : DT_SINGLELINE));
		if(previous) ::SelectObject(dc, previous);
		::ReleaseDC(control, dc);
		return CSize(text.right - text.left, text.bottom - text.top);
	};
	int offset = 0;
	auto shift = [&](int groupId, std::initializer_list<int> children) {
		CRect group = bounds(groupId);
		group.OffsetRect(0, offset);
		place(groupId, group);
		for(int id : children) { CRect rect = bounds(id); rect.OffsetRect(0, offset); place(id, rect); }
	};
	auto grow = [&](int groupId, std::initializer_list<int> children) {
		CRect group = bounds(groupId);
		int bottom = group.bottom;
		for(int id : children) bottom = max(bottom, bounds(id).bottom + margin);
		const int growth = bottom - group.bottom;
		if(growth > 0) { group.bottom = bottom; place(groupId, group); offset += growth; }
	};
	auto fitLabelCombo = [&](int labelId, int comboId, int comboLeft, int comboRight) {
		CRect label = bounds(labelId), combo = bounds(comboId);
		label.right = comboLeft - gap;
		const CSize text = measure(labelId, label.Width(), true);
		label.bottom = label.top + max(minimumTextHeight, max(label.Height(), text.cy + padding));
		combo.left = comboLeft;
		combo.right = max(comboLeft, comboRight);
		place(labelId, label); place(comboId, combo);
	};
	auto separateRows = [&](int previousLabelId, int previousComboId, int nextLabelId, int nextComboId) {
		const int previousBottom = max(bounds(previousLabelId).bottom, bounds(previousComboId).bottom);
		CRect label = bounds(nextLabelId), combo = bounds(nextComboId);
		const int move = max(0, previousBottom + rowGap - min(label.top, combo.top));
		if(move > 0) { label.OffsetRect(0, move); combo.OffsetRect(0, move); place(nextLabelId, label); place(nextComboId, combo); }
	};
	auto fitCheckbox = [&](int groupId, int controlId, bool multiline) {
		CRect group = bounds(groupId), check = bounds(controlId);
		check.right = group.right - margin;
		const CSize text = measure(controlId, check.Width() - UiMetrics::ScaleForDpi(24, dpi), multiline);
		const int singleLineHeight = measure(controlId, 10000, false).cy;
		const int minimumHeight = (multiline ? 2 : 1) * singleLineHeight + padding;
		check.bottom = check.top + max(check.Height(), max(text.cy + padding, minimumHeight));
		place(controlId, check);
	};
	shift(IDC_OPTIONS_INTERFACE_GROUP, { IDC_OPTIONS_LANGUAGE_LABEL, IDC_LANG,
		IDC_OPTIONS_GENRE_CATALOG_LABEL, IDC_GENRE_CATALOG, IDC_INTERFACE_THEME_LABEL, IDC_INTERFACE_THEME,
		IDC_INTERFACE_PALETTE_LABEL, IDC_INTERFACE_PALETTE, IDC_INTERFACE_PALETTE_COPY, IDC_PALETTE_IMPORT, IDC_PALETTE_EXPORT, IDC_PALETTE_RENAME, IDC_PALETTE_DELETE, IDC_PALETTE_ROLE_LABEL, IDC_PALETTE_ROLE, IDC_PALETTE_CHOOSE_COLOR, IDC_PALETTE_RESET_COLOR, IDC_PALETTE_CONTRAST, IDC_MAIN_TOOLBAR_ICON_SIZE_LABEL, IDC_MAIN_TOOLBAR_ICON_SIZE, IDC_SCRIPT_ICON_SIZE_LABEL, IDC_SCRIPT_ICON_SIZE, IDC_INTERFACE_ICON_SCALE_LABEL, IDC_INTERFACE_ICON_SCALE, IDC_DESCRIPTION_LAYOUT_LABEL, IDC_DESCRIPTION_LAYOUT });
	const CRect interfaceGroup = bounds(IDC_OPTIONS_INTERFACE_GROUP);
	int comboLeft = bounds(IDC_LANG).left;
	for(int id : { IDC_OPTIONS_LANGUAGE_LABEL, IDC_OPTIONS_GENRE_CATALOG_LABEL,
		IDC_INTERFACE_THEME_LABEL, IDC_INTERFACE_PALETTE_LABEL, IDC_PALETTE_ROLE_LABEL, IDC_MAIN_TOOLBAR_ICON_SIZE_LABEL, IDC_SCRIPT_ICON_SIZE_LABEL, IDC_INTERFACE_ICON_SCALE_LABEL, IDC_DESCRIPTION_LAYOUT_LABEL, IDC_SETTINGS_OTHER_ENCODING, IDC_UPDATE_CHANNEL_LABEL })
		comboLeft = max(comboLeft, bounds(id).left + measure(id, 10000, false).cx + gap);
	comboLeft = min(comboLeft, interfaceGroup.right - margin - UiMetrics::ScaleForDpi(130, dpi));
	const int interfaceComboRight = interfaceGroup.right - margin;
	fitLabelCombo(IDC_OPTIONS_LANGUAGE_LABEL, IDC_LANG, comboLeft, interfaceComboRight);
	fitLabelCombo(IDC_OPTIONS_GENRE_CATALOG_LABEL, IDC_GENRE_CATALOG, comboLeft, interfaceComboRight);
	fitLabelCombo(IDC_INTERFACE_THEME_LABEL, IDC_INTERFACE_THEME, comboLeft, interfaceComboRight);
	fitLabelCombo(IDC_INTERFACE_PALETTE_LABEL, IDC_INTERFACE_PALETTE, comboLeft, interfaceComboRight);
	fitLabelCombo(IDC_PALETTE_ROLE_LABEL, IDC_PALETTE_ROLE, comboLeft, interfaceComboRight);
	fitLabelCombo(IDC_MAIN_TOOLBAR_ICON_SIZE_LABEL, IDC_MAIN_TOOLBAR_ICON_SIZE, comboLeft, interfaceComboRight);
	fitLabelCombo(IDC_SCRIPT_ICON_SIZE_LABEL, IDC_SCRIPT_ICON_SIZE, comboLeft, interfaceComboRight);
	fitLabelCombo(IDC_INTERFACE_ICON_SCALE_LABEL, IDC_INTERFACE_ICON_SCALE, comboLeft, interfaceComboRight);
	fitLabelCombo(IDC_DESCRIPTION_LAYOUT_LABEL, IDC_DESCRIPTION_LAYOUT, comboLeft, interfaceComboRight);
	separateRows(IDC_OPTIONS_LANGUAGE_LABEL, IDC_LANG, IDC_OPTIONS_GENRE_CATALOG_LABEL, IDC_GENRE_CATALOG);
	separateRows(IDC_OPTIONS_GENRE_CATALOG_LABEL, IDC_GENRE_CATALOG, IDC_INTERFACE_THEME_LABEL, IDC_INTERFACE_THEME);
	separateRows(IDC_INTERFACE_THEME_LABEL, IDC_INTERFACE_THEME, IDC_INTERFACE_PALETTE_LABEL, IDC_INTERFACE_PALETTE);
	CRect copyButton = bounds(IDC_INTERFACE_PALETTE_COPY);
	const int copyButtonHeight = copyButton.Height();
	copyButton.left = comboLeft;
	copyButton.right = interfaceComboRight;
	copyButton.top = max(bounds(IDC_INTERFACE_PALETTE_LABEL).bottom, bounds(IDC_INTERFACE_PALETTE).bottom) + rowGap;
	copyButton.bottom = copyButton.top + max(copyButtonHeight, measure(IDC_INTERFACE_PALETTE_COPY, copyButton.Width(), false).cy + padding);
	place(IDC_INTERFACE_PALETTE_COPY, copyButton);
	CRect importButton = bounds(IDC_PALETTE_IMPORT), exportButton = bounds(IDC_PALETTE_EXPORT);
	const int actionHeight = max(importButton.Height(), exportButton.Height());
	const int actionTop = copyButton.bottom + rowGap;
	const int actionMiddle = comboLeft + (interfaceComboRight - comboLeft) / 2;
	importButton.SetRect(comboLeft, actionTop, actionMiddle - gap / 2, actionTop + actionHeight);
	exportButton.SetRect(actionMiddle + gap / 2, actionTop, interfaceComboRight, actionTop + actionHeight);
	place(IDC_PALETTE_IMPORT, importButton); place(IDC_PALETTE_EXPORT, exportButton);
	CRect renameButton = bounds(IDC_PALETTE_RENAME), deleteButton = bounds(IDC_PALETTE_DELETE);
	const int editHeight = max(renameButton.Height(), deleteButton.Height());
	const int editTop = max(importButton.bottom, exportButton.bottom) + rowGap;
	renameButton.SetRect(comboLeft, editTop, actionMiddle - gap / 2, editTop + editHeight);
	deleteButton.SetRect(actionMiddle + gap / 2, editTop, interfaceComboRight, editTop + editHeight);
	place(IDC_PALETTE_RENAME, renameButton); place(IDC_PALETTE_DELETE, deleteButton);
	separateRows(IDC_PALETTE_RENAME, IDC_PALETTE_DELETE, IDC_PALETTE_ROLE_LABEL, IDC_PALETTE_ROLE);
	CRect choose = bounds(IDC_PALETTE_CHOOSE_COLOR), reset = bounds(IDC_PALETTE_RESET_COLOR);
	const int buttonHeight = max(choose.Height(), reset.Height());
	const int buttonTop = max(bounds(IDC_PALETTE_ROLE_LABEL).bottom, bounds(IDC_PALETTE_ROLE).bottom) + rowGap;
	choose.SetRect(comboLeft, buttonTop, interfaceComboRight, buttonTop + buttonHeight);
	reset.SetRect(comboLeft, choose.bottom + rowGap, interfaceComboRight, choose.bottom + rowGap + buttonHeight);
	place(IDC_PALETTE_CHOOSE_COLOR, choose); place(IDC_PALETTE_RESET_COLOR, reset);
	CRect contrast = bounds(IDC_PALETTE_CONTRAST);
	contrast.left = interfaceGroup.left + margin; contrast.right = interfaceComboRight;
	contrast.top = reset.bottom + rowGap; contrast.bottom = contrast.top + 3 * minimumTextHeight + padding;
	place(IDC_PALETTE_CONTRAST, contrast);
	separateRows(IDC_PALETTE_CONTRAST, IDC_PALETTE_CONTRAST, IDC_MAIN_TOOLBAR_ICON_SIZE_LABEL, IDC_MAIN_TOOLBAR_ICON_SIZE);
	separateRows(IDC_MAIN_TOOLBAR_ICON_SIZE_LABEL, IDC_MAIN_TOOLBAR_ICON_SIZE, IDC_SCRIPT_ICON_SIZE_LABEL, IDC_SCRIPT_ICON_SIZE);
	separateRows(IDC_SCRIPT_ICON_SIZE_LABEL, IDC_SCRIPT_ICON_SIZE, IDC_INTERFACE_ICON_SCALE_LABEL, IDC_INTERFACE_ICON_SCALE);
	separateRows(IDC_INTERFACE_ICON_SCALE_LABEL, IDC_INTERFACE_ICON_SCALE, IDC_DESCRIPTION_LAYOUT_LABEL, IDC_DESCRIPTION_LAYOUT);
	grow(IDC_OPTIONS_INTERFACE_GROUP, { IDC_DESCRIPTION_LAYOUT_LABEL, IDC_DESCRIPTION_LAYOUT });
	if(!m_darkThemeSupported) {
		CRect note = bounds(IDC_INTERFACE_THEME_NOTE);
		note.left = interfaceGroup.left + margin; note.right = interfaceGroup.right - margin;
		note.top = max(bounds(IDC_DESCRIPTION_LAYOUT_LABEL).bottom, bounds(IDC_DESCRIPTION_LAYOUT).bottom) + rowGap;
		note.bottom = note.top + max(minimumTextHeight, measure(IDC_INTERFACE_THEME_NOTE, note.Width(), true).cy + padding);
		place(IDC_INTERFACE_THEME_NOTE, note);
		grow(IDC_OPTIONS_INTERFACE_GROUP, {IDC_INTERFACE_THEME_NOTE});
	}
	shift(IDC_SETTINGS_OTHER_OPEN_GROUP, { IDC_RESTORE_POS });
	fitCheckbox(IDC_SETTINGS_OTHER_OPEN_GROUP, IDC_RESTORE_POS, false);
	grow(IDC_SETTINGS_OTHER_OPEN_GROUP, { IDC_RESTORE_POS });
	shift(IDC_SETTINGS_OTHER_SAVE_GROUP, { IDC_SETTINGS_OTHER_ENCODING, IDC_DEFAULT_ENC, IDC_KEEP });
	const CRect savingGroup = bounds(IDC_SETTINGS_OTHER_SAVE_GROUP);
	fitLabelCombo(IDC_SETTINGS_OTHER_ENCODING, IDC_DEFAULT_ENC, comboLeft, savingGroup.right - margin);
	CRect keep = bounds(IDC_KEEP);
	const int keepMove = max(0, max(bounds(IDC_SETTINGS_OTHER_ENCODING).bottom,
		bounds(IDC_DEFAULT_ENC).bottom) + rowGap - keep.top);
	if(keepMove > 0) { keep.OffsetRect(0, keepMove); place(IDC_KEEP, keep); }
	fitCheckbox(IDC_SETTINGS_OTHER_SAVE_GROUP, IDC_KEEP, false);
	grow(IDC_SETTINGS_OTHER_SAVE_GROUP, { IDC_KEEP });
	shift(IDC_FBE_NEXT_SAVING_GROUP, { IDC_CREATE_BACKUP_FILE });
	fitCheckbox(IDC_FBE_NEXT_SAVING_GROUP, IDC_CREATE_BACKUP_FILE, true);
	grow(IDC_FBE_NEXT_SAVING_GROUP, { IDC_CREATE_BACKUP_FILE });
	shift(IDC_FBE_NEXT_WINDOW_TITLE_GROUP, { IDC_SHOW_FULL_PATH_IN_WINDOW_TITLE });
	fitCheckbox(IDC_FBE_NEXT_WINDOW_TITLE_GROUP, IDC_SHOW_FULL_PATH_IN_WINDOW_TITLE, true);
	grow(IDC_FBE_NEXT_WINDOW_TITLE_GROUP, { IDC_SHOW_FULL_PATH_IN_WINDOW_TITLE });
	shift(IDC_FBE_NEXT_UPDATES_GROUP, { IDC_UPDATE_CHANNEL_LABEL, IDC_UPDATE_CHANNEL });
	const CRect updatesGroup = bounds(IDC_FBE_NEXT_UPDATES_GROUP);
	fitLabelCombo(IDC_UPDATE_CHANNEL_LABEL, IDC_UPDATE_CHANNEL, comboLeft, updatesGroup.right - margin);
	grow(IDC_FBE_NEXT_UPDATES_GROUP, { IDC_UPDATE_CHANNEL_LABEL, IDC_UPDATE_CHANNEL });
	RECT client = {}, window = {};
	::GetClientRect(m_hWnd, &client); ::GetWindowRect(m_hWnd, &window);
	const int requiredHeight = bounds(IDC_FBE_NEXT_UPDATES_GROUP).bottom + margin;
	if(requiredHeight > client.bottom)
		::SetWindowPos(m_hWnd, NULL, 0, 0, window.right - window.left,
			requiredHeight + (window.bottom - window.top - client.bottom),
			SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void CSettingsGeneralPage::MakeAppearanceOnly()
{
    // The common page owns these controls and values after the split.
    for(int id : { IDC_OPTIONS_LANGUAGE_LABEL, IDC_LANG, IDC_OPTIONS_GENRE_CATALOG_LABEL, IDC_GENRE_CATALOG,
        IDC_SETTINGS_OTHER_OPEN_GROUP, IDC_RESTORE_POS, IDC_SETTINGS_OTHER_SAVE_GROUP, IDC_SETTINGS_OTHER_ENCODING,
        IDC_DEFAULT_ENC, IDC_KEEP, IDC_FBE_NEXT_SAVING_GROUP, IDC_CREATE_BACKUP_FILE,
        IDC_FBE_NEXT_WINDOW_TITLE_GROUP, IDC_SHOW_FULL_PATH_IN_WINDOW_TITLE, IDC_FBE_NEXT_UPDATES_GROUP,
        IDC_UPDATE_CHANNEL_LABEL, IDC_UPDATE_CHANNEL }) {
        HWND control = GetDlgItem(id); if(control) ::DestroyWindow(control);
    }
    for(int id : { IDC_PALETTE_IMPORT, IDC_PALETTE_EXPORT, IDC_PALETTE_RENAME, IDC_PALETTE_DELETE,
        IDC_PALETTE_ROLE_LABEL, IDC_PALETTE_ROLE, IDC_PALETTE_CHOOSE_COLOR, IDC_PALETTE_RESET_COLOR, IDC_PALETTE_CONTRAST })
        ::ShowWindow(GetDlgItem(id), SW_HIDE);
    SetText(m_hWnd, IDC_OPTIONS_INTERFACE_GROUP, L"fbe.settings.appearance.colour_group", L"Colour scheme");
    SetText(m_hWnd, IDC_APPEARANCE_TOOLBARS_GROUP, L"fbe.settings.appearance.toolbars_group", L"Toolbars");
    SetText(m_hWnd, IDC_APPEARANCE_DESCRIPTION_GROUP, L"fbe.settings.document_tree.group", L"Document tree");
    const UINT dpi = UiMetrics::DpiForWindow(m_hWnd);
    const int margin = UiMetrics::ScaleForDpi(8, dpi), gap = UiMetrics::ScaleForDpi(6, dpi);
    const int titleHeight = UiMetrics::ScaleForDpi(22, dpi);
    int line = UiMetrics::ScaleForDpi(29, dpi);
    RECT group = {}; ::GetWindowRect(GetDlgItem(IDC_OPTIONS_INTERFACE_GROUP), &group);
    ::MapWindowPoints(NULL, m_hWnd, reinterpret_cast<POINT*>(&group), 2);
    const int left = group.left + margin;
    const int labelIds[] = {IDC_INTERFACE_THEME_LABEL, IDC_INTERFACE_PALETTE_LABEL, IDC_MAIN_TOOLBAR_ICON_SIZE_LABEL,
        IDC_SCRIPT_ICON_SIZE_LABEL, IDC_INTERFACE_ICON_SCALE_LABEL, IDC_DESCRIPTION_LAYOUT_LABEL, IDC_DOCUMENT_TREE_EXPANSION_LABEL};
    int labelWidth = 0, buttonWidth = 0, comboWidth = UiMetrics::ScaleForDpi(130, dpi);
    HDC dc = ::GetDC(m_hWnd);
    HFONT font = reinterpret_cast<HFONT>(::SendMessage(m_hWnd, WM_GETFONT, 0, 0));
    HGDIOBJ oldFont = dc && font ? ::SelectObject(dc, font) : NULL;
    if(dc) {
        TEXTMETRICW metrics = {};
        if(::GetTextMetricsW(dc, &metrics)) line = max(line, static_cast<int>(metrics.tmHeight) + 2 * margin);
        for(int id : labelIds) {
            CString text; GetDlgItemText(id, text); SIZE extent = {};
            if(::GetTextExtentPoint32W(dc, text, text.GetLength(), &extent)) labelWidth = max(labelWidth, static_cast<int>(extent.cx));
        }
        for(int id : {IDC_PALETTE_MANAGE}) {
            CString text; GetDlgItemText(id, text); SIZE extent = {};
            if(::GetTextExtentPoint32W(dc, text, text.GetLength(), &extent)) buttonWidth = max(buttonWidth, static_cast<int>(extent.cx) + 2 * margin);
        }
        CComboBox treeExpansion(GetDlgItem(IDC_DOCUMENT_TREE_EXPANSION));
        for (int item = 0; item < treeExpansion.GetCount(); ++item) {
            CString text; treeExpansion.GetLBText(item, text); SIZE extent = {};
            if (::GetTextExtentPoint32W(dc, text, text.GetLength(), &extent))
                comboWidth = max(comboWidth, static_cast<int>(extent.cx) + UiMetrics::ScaleForDpi(30, dpi));
        }
    }
    if(oldFont) ::SelectObject(dc, oldFont); if(dc) ::ReleaseDC(m_hWnd, dc);
    const int neededWidth = max(labelWidth + gap + comboWidth, buttonWidth) + 2 * margin;
    group.right = max(group.right, group.left + neededWidth);
    const int right = group.right - margin, comboLeft = left + labelWidth + gap;
    int y = group.top + titleHeight;
    auto row = [&](int label, int combo) {
        RECT field = {}; ::GetWindowRect(GetDlgItem(combo), &field);
        ::SetWindowPos(GetDlgItem(label), NULL, left, y, max(1, comboLeft - left - gap), line,
            SWP_NOZORDER | SWP_NOACTIVATE);
        ::SetWindowPos(GetDlgItem(combo), NULL, comboLeft, y, max(1, right - comboLeft), field.bottom - field.top,
            SWP_NOZORDER | SWP_NOACTIVATE);
        y += line + gap;
    };
    auto place = [&](int id, int x, int top, int width, int height) {
        ::SetWindowPos(GetDlgItem(id), NULL, x, top, max(1, width), max(1, height), SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    };
    row(IDC_INTERFACE_THEME_LABEL, IDC_INTERFACE_THEME);
    row(IDC_INTERFACE_PALETTE_LABEL, IDC_INTERFACE_PALETTE);
    ::ShowWindow(GetDlgItem(IDC_INTERFACE_PALETTE_COPY), SW_HIDE);
    place(IDC_PALETTE_MANAGE, left, y, right - left, line);
    y += line + gap;
    ::ShowWindow(GetDlgItem(IDC_APPEARANCE_THEME_PREVIEW), SW_HIDE);
    if(!m_darkThemeSupported) {
        HWND note = GetDlgItem(IDC_INTERFACE_THEME_NOTE);
        CString caption; GetDlgItemText(IDC_INTERFACE_THEME_NOTE, caption);
        RECT measured = { 0, 0, max(1, right - left), 0 };
        HDC noteDc = ::GetDC(note);
        if(noteDc) {
            HFONT noteFont = reinterpret_cast<HFONT>(::SendMessage(note, WM_GETFONT, 0, 0));
            HGDIOBJ previous = noteFont ? ::SelectObject(noteDc, noteFont) : NULL;
            ::DrawTextW(noteDc, caption, caption.GetLength(), &measured, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
            if(previous) ::SelectObject(noteDc, previous);
            ::ReleaseDC(note, noteDc);
        }
        const int height = max(line, static_cast<int>(measured.bottom - measured.top) + margin);
        place(IDC_INTERFACE_THEME_NOTE, left, y, right - left, height); y += height + gap;
    }
    const int colourBottom = y + margin;
    place(IDC_OPTIONS_INTERFACE_GROUP, group.left, group.top, group.right - group.left, colourBottom - group.top);
    const int toolbarTop = colourBottom + gap; y = toolbarTop + titleHeight;
    row(IDC_MAIN_TOOLBAR_ICON_SIZE_LABEL, IDC_MAIN_TOOLBAR_ICON_SIZE);
    row(IDC_SCRIPT_ICON_SIZE_LABEL, IDC_SCRIPT_ICON_SIZE);
    row(IDC_INTERFACE_ICON_SCALE_LABEL, IDC_INTERFACE_ICON_SCALE);
    const int iconPreviewHeight = DesiredIconPreviewHeight(dpi);
    place(IDC_APPEARANCE_ICON_PREVIEW, left, y, right - left, iconPreviewHeight);
    y += iconPreviewHeight + margin;
    place(IDC_APPEARANCE_TOOLBARS_GROUP, group.left, toolbarTop, group.right - group.left, y - toolbarTop);
    const int descriptionTop = y + gap;
    y = descriptionTop + titleHeight;
    place(IDC_SHOW_TREE_IN_DESCRIPTION, left, y, right - left, line * 2);
    y += line * 2;
    place(IDC_DOCUMENT_TREE_EXPANSION_LABEL, left, y, comboLeft - left - gap, line);
    place(IDC_DOCUMENT_TREE_EXPANSION, comboLeft, y, right - comboLeft, line * 5);
    y += line + margin;
    place(IDC_APPEARANCE_DESCRIPTION_GROUP, group.left, descriptionTop, group.right - group.left, y - descriptionTop);
    // The experimental Description layouts are not exposed in 3.0.11.
    for(int id : {IDC_DESCRIPTION_LAYOUT_LABEL, IDC_DESCRIPTION_LAYOUT})
        ::ShowWindow(GetDlgItem(id), SW_HIDE);
    // Group boxes are siblings of their fields. Keep them behind the fields
    // and clip their custom background painting around higher siblings.
    for(int id : {IDC_OPTIONS_INTERFACE_GROUP, IDC_APPEARANCE_TOOLBARS_GROUP, IDC_APPEARANCE_DESCRIPTION_GROUP}) {
        HWND frame = GetDlgItem(id);
        ::SetWindowLongPtrW(frame, GWL_STYLE, ::GetWindowLongPtrW(frame, GWL_STYLE) | WS_CLIPSIBLINGS);
        ::SetWindowPos(frame, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    RECT client = {}, window = {}; ::GetClientRect(m_hWnd, &client); ::GetWindowRect(m_hWnd, &window);
    const int requiredHeight = y + margin, requiredWidth = group.right + margin;
    ::SetWindowPos(m_hWnd, NULL, 0, 0, requiredWidth + window.right - window.left - client.right,
        requiredHeight + window.bottom - window.top - client.bottom, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

UINT CSettingsGeneralPage::PreviewIconDpi(UINT systemDpi) const
{
    const int selected = m_interfaceIconScale.GetCurSel();
    const int percent = selected == CB_ERR ? 0 : static_cast<int>(m_interfaceIconScale.GetItemData(selected));
    return CSettings::InterfaceIconDpi(systemDpi, percent);
}

int CSettingsGeneralPage::DesiredIconPreviewHeight(UINT dpi) const
{
    const int mainSelection = m_mainToolbarIconSize.GetCurSel(), scriptSelection = m_scriptIconSize.GetCurSel();
    const int mainSize = mainSelection == CB_ERR ? 16 : static_cast<int>(m_mainToolbarIconSize.GetItemData(mainSelection));
    const int scriptSize = scriptSelection == CB_ERR ? 16 : static_cast<int>(m_scriptIconSize.GetItemData(scriptSelection));
    return AppearancePreviewLayout::Calculate(dpi, mainSize, scriptSize, PreviewIconDpi(dpi)).totalHeight;
}

LRESULT CSettingsGeneralPage::OnIconPreviewChanged(WORD, WORD, HWND, BOOL&)
{
    if(::SendMessageW(::GetParent(m_hWnd), WM_FBE_APPEARANCE_PREVIEW_LAYOUT, reinterpret_cast<WPARAM>(m_hWnd), 0) != 1)
        MakeAppearanceOnly();
    GetDlgItem(IDC_APPEARANCE_ICON_PREVIEW).Invalidate();
    return 0;
}

LRESULT CSettingsGeneralPage::OnClickedOK(WORD, WORD, HWND, BOOL&)
{
	return ForwardSettingsDialogCommand(m_hWnd, IDOK);
}

LRESULT CSettingsGeneralPage::OnClickedCancel(WORD, WORD, HWND, BOOL&)
{
	return ForwardSettingsDialogCommand(m_hWnd, IDCANCEL);
}

void CSettingsGeneralPage::UpdateThemeComboItemHeight(HWND window)
{
	HDC dc = ::GetDC(window); if(!dc) return;
	HFONT font = reinterpret_cast<HFONT>(::SendMessage(window, WM_GETFONT, 0, 0));
	HGDIOBJ previous = font ? ::SelectObject(dc, font) : NULL;
	TEXTMETRICW metrics = {}; const bool measured = ::GetTextMetricsW(dc, &metrics) != FALSE;
	if(previous) ::SelectObject(dc, previous);
	::ReleaseDC(window, dc);
	if(measured) ::SendMessage(window, CB_SETITEMHEIGHT, 0, metrics.tmHeight + UiMetrics::ScaleForDpi(6, UiMetrics::DpiForWindow(window)));
}

LRESULT CALLBACK CSettingsGeneralPage::ThemeComboSubclassProc(HWND window, UINT message, WPARAM key, LPARAM parameter, UINT_PTR id, DWORD_PTR data)
{
	CSettingsGeneralPage* page = reinterpret_cast<CSettingsGeneralPage*>(data);
	if(message == WM_NCDESTROY) {
		::RemoveWindowSubclass(window, ThemeComboSubclassProc, id);
		return ::DefSubclassProc(window, message, key, parameter);
	}
	if(message == WM_SETFONT) {
		const LRESULT result = ::DefSubclassProc(window, message, key, parameter);
		UpdateThemeComboItemHeight(window);
		if(page && window == page->m_interfacePalette.m_hWnd)
			::SendMessageW(window, CB_SETDROPPEDWIDTH, UiMetrics::ScaleForDpi(450, UiMetrics::DpiForWindow(window)), 0);
		return result;
	}
	if(page && !page->m_darkThemeSupported && message == WM_KEYDOWN && (key == VK_UP || key == VK_DOWN)) {
		const int count = static_cast<int>(::SendMessage(window, CB_GETCOUNT, 0, 0));
		const int current = static_cast<int>(::SendMessage(window, CB_GETCURSEL, 0, 0));
		const int step = key == VK_DOWN ? 1 : -1;
		const bool mode = window == page->m_interfaceTheme.m_hWnd;
		for(int index = current + step; index >= 0 && index < count; index += step) {
			if(mode ? index != INTERFACE_THEME_DARK : page->PaletteItemAvailable(index)) {
				::SendMessage(window, CB_SETCURSEL, index, 0);
				::SendMessage(page->m_hWnd, WM_COMMAND, MAKEWPARAM(::GetDlgCtrlID(window), CBN_SELCHANGE), reinterpret_cast<LPARAM>(window));
				break;
			}
		}
		return 0;
	}
	return ::DefSubclassProc(window, message, key, parameter);
}

LRESULT CALLBACK CSettingsGeneralPage::ThemeListSubclassProc(HWND window, UINT message, WPARAM key, LPARAM parameter, UINT_PTR id, DWORD_PTR data)
{
	CSettingsGeneralPage* page = reinterpret_cast<CSettingsGeneralPage*>(data);
	if(message == WM_NCDESTROY) {
		::RemoveWindowSubclass(window, ThemeListSubclassProc, id);
		return ::DefSubclassProc(window, message, key, parameter);
	}
	if(page && message == WM_MOUSEMOVE) {
		const LRESULT hit = ::SendMessage(window, LB_ITEMFROMPOINT, 0, parameter);
		const int index = HIWORD(hit) ? -1 : LOWORD(hit);
		const bool themeList = id == 1;
		const bool unavailable = !page->m_darkThemeSupported && index >= 0 &&
			(themeList ? index == INTERFACE_THEME_DARK : !page->PaletteItemAvailable(index));
		const CString text = unavailable ?
			FbeLoadRuntimeStringByKey(L"fbe.settings.palette.unavailable", L"This dark palette requires Windows 10 (1809) or newer.") :
			(themeList ? FbeLoadRuntimeStringByKey(L"fbe.settings.tooltip.general.interface_theme", L"Automatic follows the Windows app theme.") :
				FbeLoadRuntimeStringByKey(L"fbe.settings.tooltip.general.interface_palette", L"Choose interface colours independently of the Windows mode. High Contrast uses system colours."));
		page->m_tooltips.UpdateText(window, text);
	}
	return ::DefSubclassProc(window, message, key, parameter);
}

bool CSettingsGeneralPage::PaletteItemAvailable(int index) const
{
	if(m_darkThemeSupported) return true;
	if(index >= 0 && index < INTERFACE_PALETTE_COUNT)
		return !ThemeManager::NamedPaletteIsDark(PaletteForRow(index));
	const int custom = index - INTERFACE_PALETTE_COUNT;
	if(custom < 0 || custom >= static_cast<int>(m_customPalettes.size())) return false;
	const auto base = m_customPalettes[custom].base;
	return base != ThemeManager::CustomPaletteBase::Dark && base != ThemeManager::CustomPaletteBase::Graphite && base != ThemeManager::CustomPaletteBase::Navy;
}

LRESULT CSettingsGeneralPage::OnDrawThemeItem(UINT, WPARAM, LPARAM parameter, BOOL& handled)
{
	const DRAWITEMSTRUCT* item = reinterpret_cast<const DRAWITEMSTRUCT*>(parameter);
	if(item && (item->CtlID == IDC_APPEARANCE_THEME_PREVIEW || item->CtlID == IDC_APPEARANCE_ICON_PREVIEW)) {
		const int saved = ::SaveDC(item->hDC); const RECT bounds = item->rcItem;
		COLORREF colors[THEME_COLOR_COUNT] = {};
		const int paletteIndex = m_acceptedPaletteIndex;
		const ThemeManager::CustomPalette* custom = paletteIndex >= INTERFACE_PALETTE_COUNT && paletteIndex - INTERFACE_PALETTE_COUNT < static_cast<int>(m_customPalettes.size()) ? &m_customPalettes[paletteIndex - INTERFACE_PALETTE_COUNT] : NULL;
		ThemeManager::PreviewColors(static_cast<InterfaceTheme>(m_acceptedThemeIndex), custom ? INTERFACE_PALETTE_CLASSIC : PaletteForRow(paletteIndex), custom, colors);
		HBRUSH controlBrush = ::CreateSolidBrush(colors[THEME_COLOR_CONTROL]);
		HBRUSH borderBrush = ::CreateSolidBrush(colors[THEME_COLOR_BORDER]);
		if(!controlBrush || !borderBrush) { if(controlBrush) ::DeleteObject(controlBrush); if(borderBrush) ::DeleteObject(borderBrush); if(saved) ::RestoreDC(item->hDC, saved); return TRUE; }
		::FillRect(item->hDC, &bounds, controlBrush);
		::FrameRect(item->hDC, &bounds, borderBrush);
		const UINT dpi = UiMetrics::DpiForWindow(m_hWnd);
		const int padding = UiMetrics::ScaleForDpi(5, dpi);
		if(item->CtlID == IDC_APPEARANCE_THEME_PREVIEW) {
			::FillRect(item->hDC, &bounds, controlBrush);
			::FrameRect(item->hDC, &bounds, borderBrush);
			// Render the real owner window, which is behind this owned settings
			// dialog, so the sample follows the current live preview.
			const HWND owner = ::GetAncestor(m_hWnd, GA_ROOTOWNER);
			RECT window = {};
			if(owner && owner != ::GetAncestor(m_hWnd, GA_ROOT) && ::GetWindowRect(owner, &window)) {
				const int width = window.right - window.left, height = window.bottom - window.top;
				if(width > 0 && height > 0 && width <= 8192 && height <= 8192) {
					HDC memory = ::CreateCompatibleDC(item->hDC);
					HBITMAP bitmap = memory ? ::CreateCompatibleBitmap(item->hDC, width, height) : NULL;
					if(bitmap) {
						HGDIOBJ previous = ::SelectObject(memory, bitmap);
						if(::PrintWindow(owner, memory, 0)) {
							::SetStretchBltMode(item->hDC, HALFTONE);
							::StretchBlt(item->hDC, bounds.left + padding, bounds.top + padding,
								bounds.right - bounds.left - 2 * padding, bounds.bottom - bounds.top - 2 * padding,
								memory, 0, 0, width, (std::max)(1, height / 2), SRCCOPY);
						}
						::SelectObject(memory, previous); ::DeleteObject(bitmap);
					}
					if(memory) ::DeleteDC(memory);
				}
			}
		} else {
			const int mainSelection = m_mainToolbarIconSize.GetCurSel();
			const int scriptSelection = m_scriptIconSize.GetCurSel();
			const int mainSize = mainSelection == CB_ERR ? 16 : static_cast<int>(m_mainToolbarIconSize.GetItemData(mainSelection));
			const int scriptSize = scriptSelection == CB_ERR ? 16 : static_cast<int>(m_scriptIconSize.GetItemData(scriptSelection));
			const auto metrics = AppearancePreviewLayout::Calculate(dpi, mainSize, scriptSize, PreviewIconDpi(dpi));
			const int scriptPixels = metrics.scriptPixels;
			const int menuHeight = metrics.menuHeight;
			const int mainPixels = metrics.mainPixels;
			const int middle = bounds.top + menuHeight + metrics.mainRowHeight;
			RECT menu = {bounds.left + 1, bounds.top + 1, bounds.right - 1, bounds.top + menuHeight};
			RECT upper = {bounds.left + 1, menu.bottom, bounds.right - 1, middle};
			RECT lower = {bounds.left + 1, middle, bounds.right - 1, bounds.bottom - 1};
			::FillRect(item->hDC, &menu, controlBrush);
			::FillRect(item->hDC, &upper, controlBrush);
			::FillRect(item->hDC, &lower, controlBrush);
			// Match the separate rebar rows and their small drag handles.  Derive
			// both edges from the preview palette, not the currently applied theme.
			auto mix = [](COLORREF a, COLORREF b, int weight) -> COLORREF {
				return RGB((GetRValue(a) * (100 - weight) + GetRValue(b) * weight) / 100,
					(GetGValue(a) * (100 - weight) + GetGValue(b) * weight) / 100,
					(GetBValue(a) * (100 - weight) + GetBValue(b) * weight) / 100);
			};
			const int edge = (std::max)(1, UiMetrics::ScaleForDpi(1, dpi));
			// Rebar band edges use BORDER in the main window. Some palettes set
			// SEPARATOR equal to the panel background, making those edges invisible.
			HBRUSH separatorBrush = ::CreateSolidBrush(colors[THEME_COLOR_BORDER]);
			HBRUSH highlightBrush = ::CreateSolidBrush(mix(colors[THEME_COLOR_CONTROL], colors[THEME_COLOR_TEXT], 18));
			HBRUSH pressedBrush = ::CreateSolidBrush(colors[THEME_COLOR_PRESSED]);
			if(separatorBrush && highlightBrush && pressedBrush) {
				for(int y : {menu.bottom - edge, upper.bottom - edge}) {
					RECT line = {bounds.left + 1, y, bounds.right - 1, y + edge};
					::FillRect(item->hDC, &line, separatorBrush);
				}
				for(const RECT& row : {menu, upper, lower}) {
					for(int y = row.top + padding; y + edge < row.bottom - padding; y += 3 * edge) {
						RECT dot = {bounds.left + edge * 2, y, bounds.left + edge * 3, y + edge};
						::FillRect(item->hDC, &dot, separatorBrush);
					}
				}
			}
			HMENU resourceMenu = NULL;
			const HWND owner = ::GetAncestor(m_hWnd, GA_ROOTOWNER);
			if(owner) ::EnumChildWindows(owner, FindPreviewMenuBar, reinterpret_cast<LPARAM>(&resourceMenu));
			const bool ownsMenu = resourceMenu == NULL;
			if(ownsMenu) resourceMenu = ::LoadMenuW(_Module.GetResourceInstance(), MAKEINTRESOURCEW(IDR_MAINFRAME));
			if(resourceMenu) {
				::SetBkMode(item->hDC, TRANSPARENT); ::SetTextColor(item->hDC, colors[THEME_COLOR_TEXT]);
				HFONT font = reinterpret_cast<HFONT>(::SendMessage(m_hWnd, WM_GETFONT, 0, 0));
				HGDIOBJ oldFont = font ? ::SelectObject(item->hDC, font) : NULL;
				int x = bounds.left + padding;
				const wchar_t* keys[] = { L"fbe.menu.idr_mainframe.popup.file", L"fbe.menu.idr_mainframe.popup.edit",
					L"fbe.menu.idr_mainframe.popup.view", L"fbe.menu.idr_mainframe.popup.insert", L"fbe.menu.idr_mainframe.popup.style",
					L"fbe.menu.idr_mainframe.popup.tools", L"fbe.menu.idr_mainframe.popup.scripts", L"fbe.menu.idr_mainframe.popup.help" };
				for(int index = 0; index < ::GetMenuItemCount(resourceMenu) && x < bounds.right - padding; ++index) {
					wchar_t fallback[128] = {}; ::GetMenuStringW(resourceMenu, index, fallback, _countof(fallback), MF_BYPOSITION);
					const CString caption = index < static_cast<int>(_countof(keys)) ? FbeLoadRuntimeStringByKey(keys[index], fallback) : CString(fallback);
					RECT text = {x, menu.top, bounds.right - padding, menu.bottom};
					RECT measure = text; ::DrawTextW(item->hDC, caption, caption.GetLength(), &measure, DT_SINGLELINE | DT_CALCRECT);
					::DrawTextW(item->hDC, caption, caption.GetLength(), &text, DT_SINGLELINE | DT_VCENTER);
					x += measure.right - measure.left + padding * 2;
				}
				if(oldFont) ::SelectObject(item->hDC, oldFont);
				if(ownsMenu) ::DestroyMenu(resourceMenu);
			}
			CImageList images;
			if(ToolbarFactory::CreateCommandToolbarImages(images, IDR_MAINFRAME, dpi, mainSize)) {
				for(int index = 0; index < (std::min)(6, images.GetImageCount()); ++index) {
					const int x = bounds.left + padding + index * (mainPixels + padding);
					const int y = upper.top + (upper.bottom - upper.top - mainPixels) / 2;
					if(index == 4 && separatorBrush && highlightBrush && pressedBrush) {
						RECT button = {x - edge, y - edge, x + mainPixels + edge, y + mainPixels + edge};
						::FillRect(item->hDC, &button, pressedBrush);
						::FrameRect(item->hDC, &button, borderBrush);
						RECT bottom = {button.left + edge, button.bottom - edge, button.right, button.bottom};
						RECT right = {button.right - edge, button.top + edge, button.right, button.bottom};
						::FillRect(item->hDC, &bottom, highlightBrush); ::FillRect(item->hDC, &right, highlightBrush);
					}
					images.Draw(item->hDC, index, CPoint(x, y), ILD_TRANSPARENT);
					if(index == 2 && separatorBrush) {
						RECT divider = {x + mainPixels + padding / 2, upper.top + edge * 2,
							x + mainPixels + padding / 2 + edge, upper.bottom - edge * 2};
						::FillRect(item->hDC, &divider, separatorBrush);
					}
				}
			}
			wchar_t path[MAX_PATH] = {};
			if(::GetModuleFileNameW(NULL, path, _countof(path))) {
				CString directory(path); const int slash = directory.ReverseFind(L'\\');
				if(slash >= 0) {
					directory = directory.Left(slash + 1) + L"Scripts\\";
					const wchar_t* names[] = {L"01_Регистр.ico", L"06_Чистка.ico"};
					for(int index = 0; index < static_cast<int>(_countof(names)); ++index) {
						HICON icon = static_cast<HICON>(::LoadImageW(NULL, directory + names[index], IMAGE_ICON, scriptPixels, scriptPixels, LR_LOADFROMFILE));
						if(icon) { ::DrawIconEx(item->hDC, bounds.left + padding + index * (scriptPixels + padding), lower.top + (lower.bottom - lower.top - scriptPixels) / 2, icon, scriptPixels, scriptPixels, 0, NULL, DI_NORMAL); ::DestroyIcon(icon); }
					}
				}
			}
			if(separatorBrush) ::DeleteObject(separatorBrush);
			if(highlightBrush) ::DeleteObject(highlightBrush);
			if(pressedBrush) ::DeleteObject(pressedBrush);
		}
		if(saved) ::RestoreDC(item->hDC, saved); ::DeleteObject(controlBrush); ::DeleteObject(borderBrush); return TRUE;
	}
	if(!item || (item->CtlID != IDC_INTERFACE_THEME && item->CtlID != IDC_INTERFACE_PALETTE)) { handled = FALSE; return 0; }
	const bool selected = (item->itemState & ODS_SELECTED) != 0;
	const int index = item->itemID == static_cast<UINT>(-1) ? -1 : static_cast<int>(item->itemID);
	const bool available = index < 0 || (item->CtlID == IDC_INTERFACE_THEME ? m_darkThemeSupported || index != INTERFACE_THEME_DARK : PaletteItemAvailable(index));
	const COLORREF background = selected ? ThemeManager::SelectionBackgroundColor() :
		((item->itemState & ODS_COMBOBOXEDIT) && ThemeManager::UsesPaletteSurface()) ? ThemeManager::WindowColor() : ThemeManager::ControlColor();
	const COLORREF foreground = !available ? ThemeManager::DisabledTextColor() : selected ? ThemeManager::SelectionTextColor() : ThemeManager::TextColor();
	::SetBkColor(item->hDC, background); ::SetTextColor(item->hDC, foreground);
	::ExtTextOutW(item->hDC, 0, 0, ETO_OPAQUE, &item->rcItem, NULL, 0, NULL);
	if(index >= 0) {
		CComboBox combo(item->hwndItem); CString text; combo.GetLBText(index, text);
		RECT rect = item->rcItem; rect.left += UiMetrics::ScaleForDpi(4, UiMetrics::DpiForWindow(m_hWnd)); rect.right -= 2;
		if(item->CtlID == IDC_INTERFACE_PALETTE && !(item->itemState & ODS_COMBOBOXEDIT) && (index == 1 || index == RowForPalette(INTERFACE_PALETTE_GRAPHITE) || index == RowForPalette(INTERFACE_PALETTE_HIGH_CONTRAST_LIGHT) || index == INTERFACE_PALETTE_COUNT)) {
			const wchar_t* key = index == 1 ? L"fbe.settings.palette.group.light" : index == RowForPalette(INTERFACE_PALETTE_GRAPHITE) ? L"fbe.settings.palette.group.dark" : index == RowForPalette(INTERFACE_PALETTE_HIGH_CONTRAST_LIGHT) ? L"fbe.settings.palette.group.contrast" : L"fbe.settings.palette.group.custom";
			const wchar_t* fallback = index == 1 ? L"Light themes" : index == RowForPalette(INTERFACE_PALETTE_GRAPHITE) ? L"Dark themes" : index == RowForPalette(INTERFACE_PALETTE_HIGH_CONTRAST_LIGHT) ? L"High contrast themes" : L"Custom themes";
			const CString label = FbeLoadRuntimeStringByKey(key, fallback);
			RECT group = rect; group.left = rect.left + (rect.right - rect.left) / 2;
			::SetTextColor(item->hDC, !available ? ThemeManager::DisabledTextColor() : selected ? ThemeManager::SelectionTextColor() : ThemeManager::SecondaryTextColor());
			::DrawTextW(item->hDC, label, label.GetLength(), &group, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_END_ELLIPSIS | DT_NOPREFIX);
			rect.right = group.left - UiMetrics::ScaleForDpi(4, UiMetrics::DpiForWindow(m_hWnd));
			RECT line = item->rcItem; line.bottom = line.top + 1;
			::FillRect(item->hDC, &line, ThemeManager::Brush(THEME_COLOR_BORDER));
			::SetTextColor(item->hDC, foreground);
		}
		::DrawTextW(item->hDC, text, text.GetLength(), &rect, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
	}
	if(item->itemState & ODS_FOCUS) ::DrawFocusRect(item->hDC, &item->rcItem);
	return TRUE;
}

void CSettingsGeneralPage::ConfigureInterfaceTheme(bool darkThemeSupported)
{
	m_darkThemeSupported = darkThemeSupported;
	m_originalTheme = _Settings.GetInterfaceTheme();
	m_preserveUnavailableDark = !darkThemeSupported && m_originalTheme == INTERFACE_THEME_DARK;
	m_interfaceTheme.ResetContent();
	m_interfaceTheme.AddString(FbeLoadRuntimeStringByKey(L"fbe.settings.interface_theme.automatic", L"Automatic \x2014 follow Windows"));
	m_interfaceTheme.AddString(FbeLoadRuntimeStringByKey(L"fbe.settings.interface_theme.light", L"Light"));
	m_interfaceTheme.AddString(FbeLoadRuntimeStringByKey(L"fbe.settings.interface_theme.dark", L"Dark"));
	m_acceptedThemeIndex = m_preserveUnavailableDark ? INTERFACE_THEME_LIGHT : static_cast<int>(m_originalTheme);
	m_interfaceTheme.SetCurSel(m_acceptedThemeIndex);
	UpdateThemeNotice();
}

void CSettingsGeneralPage::UpdateThemeNotice()
{
	const bool supported = m_darkThemeSupported;
	CString notice;
	if(!supported) {
		notice = FbeLoadRuntimeStringByKey(L"fbe.settings.interface_theme.unavailable", L"The dark interface theme requires Windows 10 (1809) or newer. This system uses the standard light appearance.");
		if(m_preserveUnavailableDark) notice += L" " + FbeLoadRuntimeStringByKey(L"fbe.settings.interface_theme.preserved", L"Your saved dark preference is preserved until you choose another theme.");
	}
	::SetDlgItemText(m_hWnd, IDC_INTERFACE_THEME_NOTE, notice);
	::ShowWindow(GetDlgItem(IDC_INTERFACE_THEME_NOTE), supported ? SW_HIDE : SW_SHOW);
	CString themeTip = FbeLoadRuntimeStringByKey(L"fbe.settings.tooltip.general.interface_theme", L"Automatic follows the Windows app theme.");
	CString paletteTip = FbeLoadRuntimeStringByKey(L"fbe.settings.tooltip.general.interface_palette", L"Choose interface colours independently of the Windows mode. High Contrast uses system colours.");
	if(!supported) {
		themeTip += L" " + FbeLoadRuntimeStringByKey(L"fbe.settings.interface_theme.unavailable", L"The dark interface theme requires Windows 10 (1809) or newer. This system uses the standard light appearance.");
		paletteTip += L" " + FbeLoadRuntimeStringByKey(L"fbe.settings.palette.unavailable", L"This dark palette requires Windows 10 (1809) or newer.");
		if(!m_unavailableListTooltips) {
			for(HWND combo : {m_interfaceTheme.m_hWnd, m_interfacePalette.m_hWnd}) {
				COMBOBOXINFO info = {}; info.cbSize = sizeof(info);
				if(::GetComboBoxInfo(combo, &info) && info.hwndList) {
					const bool themeList = combo == m_interfaceTheme.m_hWnd;
					m_tooltips.Add(info.hwndList, themeList ? L"fbe.settings.tooltip.general.interface_theme" : L"fbe.settings.tooltip.general.interface_palette",
						themeList ? L"Automatic follows the Windows app theme." : L"Choose interface colours independently of the Windows mode. High Contrast uses system colours.");
					::SetWindowSubclass(info.hwndList, ThemeListSubclassProc, themeList ? 1 : 2, reinterpret_cast<DWORD_PTR>(this));
				}
			}
			m_unavailableListTooltips = true;
		}
	}
	for(HWND control : {m_interfaceTheme.m_hWnd, GetDlgItem(IDC_INTERFACE_THEME_LABEL).m_hWnd}) m_tooltips.UpdateText(control, themeTip);
	for(HWND control : {m_interfacePalette.m_hWnd, GetDlgItem(IDC_INTERFACE_PALETTE_LABEL).m_hWnd}) m_tooltips.UpdateText(control, paletteTip);
	m_interfaceTheme.Invalidate(); m_interfacePalette.Invalidate();
}

LRESULT CSettingsGeneralPage::OnInterfaceThemeChanged(WORD notification, WORD, HWND, BOOL&)
{
	if(m_closing) return 0;
	const int selection = m_interfaceTheme.GetCurSel();
	if(!m_darkThemeSupported && selection == INTERFACE_THEME_DARK) { m_interfaceTheme.SetCurSel(m_acceptedThemeIndex); return 0; }
	if(selection >= INTERFACE_THEME_AUTOMATIC && selection <= INTERFACE_THEME_DARK)
	{
		const bool keepDropdown = !m_cancellingThemeDropdown && notification != CBN_SELENDOK && m_interfaceTheme.GetDroppedState() != FALSE;
		const bool hadFocus = ::GetFocus() == m_interfaceTheme.m_hWnd;
		m_acceptedThemeIndex = selection;
		if(!m_cancellingThemeDropdown && (notification == CBN_SELENDOK || !m_interfaceTheme.GetDroppedState())) {
			m_preserveUnavailableDark = false;
			UpdateThemeNotice();
		}
		GetDlgItem(IDC_APPEARANCE_ICON_PREVIEW).Invalidate();
		if(keepDropdown && !m_interfaceTheme.GetDroppedState()) {
			if(hadFocus) m_interfaceTheme.SetFocus();
			m_reopeningThemeDropdown = true;
			m_interfaceTheme.ShowDropDown(TRUE);
			m_reopeningThemeDropdown = false;
		}
	}
	return 0;
}

LRESULT CSettingsGeneralPage::OnThemeDropdown(WORD, WORD, HWND, BOOL&)
{
	if(!m_reopeningThemeDropdown) {
		m_themeDropdownStart = m_acceptedThemeIndex;
		m_themePreservedBeforeDropdown = m_preserveUnavailableDark;
	}
	return 0;
}

LRESULT CSettingsGeneralPage::OnThemeDropdownCancel(WORD, WORD, HWND, BOOL&)
{
	if(m_closing) return 0;
	if(m_themeDropdownStart < INTERFACE_THEME_AUTOMATIC || m_themeDropdownStart > INTERFACE_THEME_DARK) return 0;
	m_interfaceTheme.SetCurSel(m_themeDropdownStart);
	m_preserveUnavailableDark = m_themePreservedBeforeDropdown;
	BOOL handled = FALSE;
	m_cancellingThemeDropdown = true;
	OnInterfaceThemeChanged(CBN_SELCHANGE, IDC_INTERFACE_THEME, m_interfaceTheme, handled);
	m_cancellingThemeDropdown = false;
	m_themeDropdownStart = -1;
	UpdateThemeNotice();
	return 0;
}

LRESULT CSettingsGeneralPage::OnPaletteDropdown(WORD, WORD, HWND, BOOL&)
{
	if(!m_reopeningPaletteDropdown) {
		m_paletteDropdownStart = m_acceptedPaletteIndex;
		m_paletteChangedBeforeDropdown = m_paletteChanged;
	}
	return 0;
}

LRESULT CSettingsGeneralPage::OnPaletteDropdownCancel(WORD, WORD, HWND, BOOL&)
{
	if(m_closing || m_applyingPalettePreview || m_reopeningPaletteDropdown) return 0;
	if(m_paletteDropdownStart < 0 || m_paletteDropdownStart >= m_interfacePalette.GetCount()) return 0;
	m_interfacePalette.SetCurSel(m_paletteDropdownStart);
	BOOL handled = FALSE;
	m_cancellingPaletteDropdown = true;
	OnInterfacePaletteChanged(CBN_SELCHANGE, IDC_INTERFACE_PALETTE, m_interfacePalette, handled);
	m_cancellingPaletteDropdown = false;
	m_paletteChanged = m_paletteChangedBeforeDropdown;
	m_paletteDropdownStart = -1;
	return 0;
}

LRESULT CSettingsGeneralPage::OnPaletteDropdownAccept(WORD, WORD, HWND, BOOL&)
{
	if(!m_applyingPalettePreview && !m_reopeningPaletteDropdown) m_paletteDropdownStart = -1;
	return 0;
}

LRESULT CSettingsGeneralPage::OnInterfacePaletteChanged(WORD, WORD, HWND, BOOL&)
{
	if(m_closing) return 0;
	const int selection = m_interfacePalette.GetCurSel();
	if(selection < 0 || selection >= INTERFACE_PALETTE_COUNT + static_cast<int>(m_customPalettes.size())) return 0;
	const bool keepDropdown = !m_cancellingPaletteDropdown && m_interfacePalette.GetDroppedState() != FALSE;
	const bool hadFocus = ::GetFocus() == m_interfacePalette.m_hWnd;
	bool applied = false;
	if(selection < INTERFACE_PALETTE_COUNT) {
		if(m_darkThemeSupported || !ThemeManager::NamedPaletteIsDark(PaletteForRow(selection)))
			applied = true;
	} else {
		ThemeManager::CustomPalette palette; std::wstring error;
		const std::wstring& id = m_customPalettes[selection - INTERFACE_PALETTE_COUNT].id;
		bool loaded = false;
		for(const auto& pending : m_pendingPalettes) if(pending.id == id) { palette = pending; loaded = true; break; }
		if(!loaded) loaded = ThemeManager::LoadCustomPaletteFromProfile(id, palette, error);
		if(!loaded) {
			m_interfacePalette.SetCurSel(m_acceptedPaletteIndex);
			CString message = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.load_failed", L"Could not load the selected interface palette.");
			if(!error.empty()) { message += L"\n\n"; message += error.c_str(); }
			MessageBox(message, FbeLoadRuntimeStringByKey(L"fbe.settings.validation.caption", L"Settings"), MB_OK | MB_ICONWARNING);
			return 0;
		}
		const bool dark = palette.base == ThemeManager::CustomPaletteBase::Dark || palette.base == ThemeManager::CustomPaletteBase::Graphite || palette.base == ThemeManager::CustomPaletteBase::Navy;
		if(m_darkThemeSupported || !dark) { m_customPalettes[selection - INTERFACE_PALETTE_COUNT] = palette; applied = true; }
	}
	if(!applied) {
		m_interfacePalette.SetCurSel(m_acceptedPaletteIndex);
		return 0;
	}
	m_acceptedPaletteIndex = selection;
	UpdatePaletteColorControls();
	m_paletteChanged = true;
	m_applyingPalettePreview = true;
	GetDlgItem(IDC_APPEARANCE_ICON_PREVIEW).Invalidate();
	// Retheming native controls can close an open combo popup. Keep keyboard
	// navigation active without replacing the selection captured on opening.
	if(keepDropdown && !m_interfacePalette.GetDroppedState()) {
		if(hadFocus) m_interfacePalette.SetFocus();
		m_reopeningPaletteDropdown = true;
		m_interfacePalette.ShowDropDown(TRUE);
		m_reopeningPaletteDropdown = false;
	}
	m_applyingPalettePreview = false;
	return 0;
}

LRESULT CSettingsGeneralPage::OnPaletteThemeChanged(UINT, WPARAM, LPARAM, BOOL& handled)
{
	if(GetDlgItem(IDC_APPEARANCE_THEME_PREVIEW).IsWindow()) GetDlgItem(IDC_APPEARANCE_THEME_PREVIEW).Invalidate();
	if(GetDlgItem(IDC_APPEARANCE_ICON_PREVIEW).IsWindow()) GetDlgItem(IDC_APPEARANCE_ICON_PREVIEW).Invalidate();
	if(GetDlgItem(IDC_PALETTE_CONTRAST).IsWindow()) UpdatePaletteContrast();
	handled = FALSE;
	return 0;
}

void CSettingsGeneralPage::UpdatePaletteColorControls()
{
	const bool editable = m_acceptedPaletteIndex >= INTERFACE_PALETTE_COUNT && m_acceptedPaletteIndex - INTERFACE_PALETTE_COUNT < static_cast<int>(m_customPalettes.size());
	for(int id : {IDC_PALETTE_ROLE_LABEL, IDC_PALETTE_ROLE, IDC_PALETTE_CHOOSE_COLOR, IDC_PALETTE_RESET_COLOR, IDC_PALETTE_EXPORT, IDC_PALETTE_RENAME, IDC_PALETTE_DELETE}) GetDlgItem(id).EnableWindow(editable);
	UpdatePaletteContrast();
}

void CSettingsGeneralPage::UpdatePaletteContrast()
{
	const int customIndex = m_acceptedPaletteIndex - INTERFACE_PALETTE_COUNT;
	if(customIndex < 0 || customIndex >= static_cast<int>(m_customPalettes.size())) { SetDlgItemText(IDC_PALETTE_CONTRAST, L""); return; }
	COLORREF colors[THEME_COLOR_COUNT] = {};
	ThemeManager::PreviewColors(static_cast<InterfaceTheme>(m_acceptedThemeIndex), INTERFACE_PALETTE_CLASSIC, &m_customPalettes[customIndex], colors);
	auto luminance = [](COLORREF color) {
		auto channel = [](BYTE value) { const double v = value / 255.0; return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
		return 0.2126 * channel(GetRValue(color)) + 0.7152 * channel(GetGValue(color)) + 0.0722 * channel(GetBValue(color));
	};
	auto contrast = [&](ThemeColorRole foreground, ThemeColorRole background) {
		const double a = luminance(colors[foreground]), b = luminance(colors[background]);
		return ((std::max)(a, b) + 0.05) / ((std::min)(a, b) + 0.05);
	};
	const std::pair<ThemeColorRole, ThemeColorRole> pairs[] = {
		{THEME_COLOR_TEXT, THEME_COLOR_WINDOW}, {THEME_COLOR_TEXT, THEME_COLOR_CONTROL},
		{THEME_COLOR_SELECTION_TEXT, THEME_COLOR_SELECTION_BACKGROUND}, {THEME_COLOR_TEXT, THEME_COLOR_HOVER},
		{THEME_COLOR_TEXT, THEME_COLOR_PRESSED}};
	double minimum = contrast(pairs[0].first, pairs[0].second);
	ThemeColorRole worstBackground = pairs[0].second;
	for(const auto& pair : pairs) {
		const double value = contrast(pair.first, pair.second);
		if(value < minimum) { minimum = value; worstBackground = pair.second; }
	}
	CString message = minimum >= 4.5 ?
		FbeLoadRuntimeStringByKey(L"fbe.settings.palette.contrast_ok", L"Text contrast check passed.") :
		FbeLoadRuntimeStringByKey(L"fbe.settings.palette.contrast_low", L"Warning: some text may be difficult to read against its background.");
	CString ratio; ratio.Format(L" (%.2f:1)", minimum); message += ratio;
	if(minimum < 4.5) {
		const COLORREF background = colors[worstBackground];
		const COLORREF ink = PalettePreviewContrast::ReadableInk(background);
		CString foregroundHex, backgroundHex;
		foregroundHex.Format(L"#%02X%02X%02X", GetRValue(ink), GetGValue(ink), GetBValue(ink));
		backgroundHex.Format(L"#%02X%02X%02X", GetRValue(background), GetGValue(background), GetBValue(background));
		CString suggestion;
		suggestion.Format(FbeLoadRuntimeStringByKey(L"fbe.settings.palette.contrast_suggestion", L"Try text %s on background %s."),
			foregroundHex.GetString(), backgroundHex.GetString());
		message += L"\n"; message += suggestion;
	}
	SetDlgItemText(IDC_PALETTE_CONTRAST, message);
}

LRESULT CSettingsGeneralPage::OnChoosePaletteColor(WORD, WORD, HWND, BOOL&)
{
	const int role = m_paletteRole.GetCurSel();
	const int index = m_acceptedPaletteIndex - INTERFACE_PALETTE_COUNT;
	if(role < 0 || role >= THEME_COLOR_COUNT || index < 0 || index >= static_cast<int>(m_customPalettes.size())) return 0;
	COLORREF colors[THEME_COLOR_COUNT] = {};
	ThemeManager::PreviewColors(static_cast<InterfaceTheme>(m_acceptedThemeIndex), INTERFACE_PALETTE_CLASSIC, &m_customPalettes[index], colors);
	COLORREF color = colors[role];
	if(ChooseThemeColor(m_paletteManager ? m_paletteManager : m_hWnd, color))
		StagePaletteColor(static_cast<ThemeColorRole>(role), color, true);
	return 0;
}

LRESULT CSettingsGeneralPage::OnResetPaletteColor(WORD, WORD, HWND, BOOL&)
{
	const int role = m_paletteRole.GetCurSel();
	if(role >= 0 && role < THEME_COLOR_COUNT) StagePaletteColor(static_cast<ThemeColorRole>(role), 0, false);
	return 0;
}

bool CSettingsGeneralPage::StagePaletteCopy(const CString& name, bool inheritColors)
{
	CString trimmed(name); trimmed.Trim();
	if(trimmed.IsEmpty() || trimmed != name) return false;
	for(int index = 0; index < m_interfacePalette.GetCount(); ++index) {
		CString existing; m_interfacePalette.GetLBText(index, existing);
		existing.Trim();
		if(existing.CompareNoCase(name) == 0) return false;
	}
	const int selection = m_interfacePalette.GetCurSel();
	if(selection < 0 || selection >= INTERFACE_PALETTE_COUNT + static_cast<int>(m_customPalettes.size())) return false;
	ThemeManager::CustomPalette copy;
	if(selection >= INTERFACE_PALETTE_COUNT) { copy = m_customPalettes[selection - INTERFACE_PALETTE_COUNT]; }
	else if(ThemeManager::CopyNamedPaletteColors(PaletteForRow(selection), copy)) {}
	else copy.base = PaletteForRow(selection) == INTERFACE_PALETTE_GRAPHITE ? ThemeManager::CustomPaletteBase::Graphite :
		PaletteForRow(selection) == INTERFACE_PALETTE_NAVY ? ThemeManager::CustomPaletteBase::Navy :
		PaletteForRow(selection) == INTERFACE_PALETTE_SEPIA ? ThemeManager::CustomPaletteBase::Sepia :
		ThemeManager::IsDark() ? ThemeManager::CustomPaletteBase::Dark : ThemeManager::CustomPaletteBase::Light;
	if(inheritColors) {
		copy.author.clear();
		copy.description.clear();
		if(copy.systemDarkColors) *copy.systemDarkColors = {};
		for(int role = 0; role < THEME_COLOR_COUNT; ++role) {
			copy.present[role] = false;
			copy.colors[role] = 0;
		}
	}
	GUID guid = {};
	wchar_t text[40] = {};
	if(FAILED(::CoCreateGuid(&guid)) || !::StringFromGUID2(guid, text, _countof(text))) return false;
	CString id(text); id.Trim(L"{}"); id.MakeLower(); id = (inheritColors ? L"theme-" : L"copy-") + id;
	copy.id = static_cast<LPCWSTR>(id); copy.name = static_cast<LPCWSTR>(name);
	ThemeManager::CustomPalette validated; std::wstring error;
	if(!ThemeManager::ParseCustomPalette(ThemeManager::SerializeCustomPalette(copy), validated, error) || validated.name != copy.name) return false;
	const CString label(name);
	const int index = m_interfacePalette.AddString(label);
	if(index < 0) return false;
	m_customPalettes.push_back(copy); m_pendingPalettes.push_back(copy); m_newPaletteIds.push_back(copy.id);
	m_interfacePalette.SetCurSel(index);
	BOOL handled = FALSE;
	OnInterfacePaletteChanged(CBN_SELCHANGE, IDC_INTERFACE_PALETTE, m_interfacePalette, handled);
	return m_acceptedPaletteIndex == index;
}

bool CSettingsGeneralPage::StagePaletteColor(ThemeColorRole role, COLORREF color, bool custom)
{
	const int index = m_interfacePalette.GetCurSel() - INTERFACE_PALETTE_COUNT;
	if(index < 0 || index >= static_cast<int>(m_customPalettes.size()) || role < 0 || role >= THEME_COLOR_COUNT) return false;
	if(custom && color > 0xffffff &&
		(color != ThemeManager::AutomaticPaletteColor || !ThemeManager::SupportsAutomaticPaletteColor(role))) return false;
	ThemeManager::CustomPalette draft = m_customPalettes[index];
	ThemeManager::CustomPaletteColors& values =
		ThemeManager::UsesSystemDarkVariant(draft) ? *draft.systemDarkColors : draft;
	values.present[role] = custom;
	values.colors[role] = color;
	UpdatePaletteDraft(index, draft);
	UpdatePaletteContrast();
	GetDlgItem(IDC_APPEARANCE_ICON_PREVIEW).Invalidate();
	return true;
}

bool CSettingsGeneralPage::StagePaletteImport(const CString& path, CString& error)
{
	ThemeManager::CustomPalette imported; std::wstring detail;
	if(!ThemeManager::LoadCustomPaletteFromFile(path, imported, detail)) { error = detail.c_str(); return false; }
	for(const auto& palette : m_customPalettes) if(palette.id == imported.id) {
		error = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.id_exists", L"A palette with this ID already exists."); return false;
	}
	if(!ThemeManager::CustomPaletteIdAvailable(imported.id)) {
		error = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.id_exists", L"A palette with this ID already exists or its destination is unavailable."); return false;
	}
	const bool dark = imported.base == ThemeManager::CustomPaletteBase::Dark || imported.base == ThemeManager::CustomPaletteBase::Graphite || imported.base == ThemeManager::CustomPaletteBase::Navy;
	if(dark && !m_darkThemeSupported) {
		error = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.unavailable", L"This dark palette requires Windows 10 (1809) or newer."); return false;
	}
	const CString label(imported.name.c_str());
	const int index = m_interfacePalette.AddString(label);
	if(index < 0) { error = L"Cannot add palette to the list."; return false; }
	m_customPalettes.push_back(imported); m_pendingPalettes.push_back(imported); m_newPaletteIds.push_back(imported.id);
	m_interfacePalette.SetCurSel(index); m_acceptedPaletteIndex = index; m_paletteChanged = true;
	UpdatePaletteColorControls(); GetDlgItem(IDC_APPEARANCE_ICON_PREVIEW).Invalidate();
	return true;
}

bool CSettingsGeneralPage::ComplexThemeNameInUse(const CString& name, const std::wstring& exceptId) const
{
    CString display(name);
    display.Trim();
    for(int row = 0; row < m_interfacePalette.GetCount(); ++row) {
        CString existing;
        m_interfacePalette.GetLBText(row, existing);
        if(existing.Trim().CompareNoCase(display) == 0) return true;
    }
    return std::any_of(m_complexThemes.begin(), m_complexThemes.end(), [&](const ComplexThemes::Theme& theme) {
        return theme.id != exceptId && CString(theme.name.c_str()).Trim().CompareNoCase(display) == 0;
    });
}

bool CSettingsGeneralPage::StageComplexCreate(const CString& name, const ComplexThemes::Theme* source, bool dark)
{
    if(ComplexThemeNameInUse(name)) return false;
    GUID guid = {};
    wchar_t buffer[40] = {};
    if(FAILED(::CoCreateGuid(&guid)) || !::StringFromGUID2(guid, buffer, _countof(buffer))) return false;
    CString id(buffer);
    id.Trim(L"{}");
    id.MakeLower();
    ComplexThemes::Theme theme;
    if(source) theme = *source;
    else (dark ? theme.dark : theme.light).emplace().interfaceColors.emplace();
    theme.id = L"complex-" + std::wstring(id.GetString());
    theme.name = name.GetString();
    std::wstring json, error;
    if(!ComplexThemes::Serialize(theme, json, error) ||
        ComplexThemes::GetProfileIdStatus(theme.id) != ComplexThemes::ProfileIdStatus::Available) return false;
    m_complexThemes.push_back(std::move(theme));
    return true;
}

bool CSettingsGeneralPage::StageComplexImport(const CString& path, CString& error)
{
	ComplexThemes::Theme imported;
	std::wstring detail;
	if(!ComplexThemes::Load(path, imported, detail)) { error = detail.c_str(); return false; }
	const auto idUsed = [&](const std::wstring& id) {
		return std::any_of(m_complexThemes.begin(), m_complexThemes.end(),
			[&](const ComplexThemes::Theme& theme) { return theme.id == id; });
	};
	const auto originalId = imported.id;
	const auto originalName = imported.name;
	for(int copy = 1; copy <= 10000; ++copy) {
		const auto status = ComplexThemes::GetProfileIdStatus(imported.id);
		if(status == ComplexThemes::ProfileIdStatus::Unavailable) break;
		const bool changeId = status == ComplexThemes::ProfileIdStatus::Reserved || idUsed(imported.id);
		const bool changeName = ComplexThemeNameInUse(imported.name.c_str());
		if(!changeId && !changeName) {
			m_complexThemes.push_back(std::move(imported));
			return true;
		}
		const auto number = std::to_wstring(copy + 1);
		if(changeId) imported.id = originalId.substr(0, 63 - number.size()) + L"-" + number;
		if(changeName) {
			const std::wstring suffix = L" (" + number + L")";
			imported.name = originalName.substr(0, 100 - suffix.size());
			if(!imported.name.empty() && imported.name.back() >= 0xd800 && imported.name.back() <= 0xdbff) imported.name.pop_back();
			imported.name += suffix;
		}
	}
	error = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.id_exists", L"A palette with this ID already exists or its destination is unavailable.");
	return false;
}

LRESULT CSettingsGeneralPage::OnImportPalette(WORD, WORD, HWND, BOOL&)
{
	const CString filter = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.json_filter", L"Interface palettes (*.json)");
	const CString complexFilter = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.complex_filter", L"Complex themes (*.fbestyle)");
	const CString allThemes = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.all_theme_files", L"Theme files (*.json, *.fbestyle)");
	const COMDLG_FILTERSPEC filters[] = {{allThemes, L"*.json;*.fbestyle"}, {complexFilter, L"*.fbestyle"}, {filter, L"*.json"}};
	ModernFileDialog::Request request; request.fileMustExist = true; request.pathMustExist = true;
	request.filters = m_paletteManager ? filters : &filters[_countof(filters) - 1];
	request.filterCount = m_paletteManager ? _countof(filters) : 1;
	const auto result = ModernFileDialog::Show(m_paletteManager ? m_paletteManager : m_hWnd, request);
	if(result.outcome == ModernFileDialog::Outcome::Failed) {
		CString detail; detail.Format(L"0x%08X", static_cast<unsigned>(result.error));
		MessageBox(FbeLoadRuntimeStringByKey(L"fbe.settings.palette.load_failed", L"Could not load the selected interface palette.") + L"\n\n" + detail,
			FbeLoadRuntimeStringByKey(L"fbe.settings.validation.caption", L"Settings"), MB_OK | MB_ICONERROR); return 0;
	}
	if(result.outcome != ModernFileDialog::Outcome::Accepted || result.paths.empty()) return 0;
	CString error;
	const CString path(result.paths.front().c_str());
	const bool complex = m_paletteManager && _wcsicmp(::PathFindExtensionW(path), L".fbestyle") == 0;
	if(!(complex ? StageComplexImport(path, error) : StagePaletteImport(path, error))) {
		CString message = complex ?
			FbeLoadRuntimeStringByKey(L"fbe.settings.palette.complex_load_failed", L"Could not import the complex theme.") :
			FbeLoadRuntimeStringByKey(L"fbe.settings.palette.load_failed", L"Could not load the selected interface palette.");
		if(!error.IsEmpty()) message += L"\n\n" + error;
		MessageBox(message, FbeLoadRuntimeStringByKey(L"fbe.settings.validation.caption", L"Settings"), MB_OK | MB_ICONWARNING);
	}
	return 0;
}

LRESULT CSettingsGeneralPage::OnExportPalette(WORD, WORD, HWND, BOOL&)
{
	const int index = m_acceptedPaletteIndex - INTERFACE_PALETTE_COUNT;
	if(index < 0 || index >= static_cast<int>(m_customPalettes.size())) return 0;
	const ThemeManager::CustomPalette palette = m_customPalettes[index];
	const CString filter = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.json_filter", L"Interface palettes (*.json)");
	const COMDLG_FILTERSPEC filters[] = {{filter, L"*.json"}};
	ModernFileDialog::Request request; request.save = true; request.pathMustExist = true; request.overwritePrompt = true;
	request.defaultExtension = L"json"; request.initialFileName = palette.id + L".json"; request.filters = filters; request.filterCount = _countof(filters);
	const auto result = ModernFileDialog::Show(m_paletteManager ? m_paletteManager : m_hWnd, request);
	if(result.outcome == ModernFileDialog::Outcome::Failed) {
		CString detail; detail.Format(L"0x%08X", static_cast<unsigned>(result.error));
		MessageBox(FbeLoadRuntimeStringByKey(L"fbe.settings.palette.export_failed", L"Could not export the interface palette.") + L"\n\n" + detail,
			FbeLoadRuntimeStringByKey(L"fbe.settings.validation.caption", L"Settings"), MB_OK | MB_ICONERROR); return 0;
	}
	if(result.outcome != ModernFileDialog::Outcome::Accepted || result.paths.empty()) return 0;
	std::wstring error;
	if(!ThemeManager::ExportCustomPaletteToFile(result.paths.front().c_str(), palette, error)) {
		CString message = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.export_failed", L"Could not export the interface palette.");
		if(!error.empty()) { message += L"\n\n"; message += error.c_str(); }
		MessageBox(message, FbeLoadRuntimeStringByKey(L"fbe.settings.validation.caption", L"Settings"), MB_OK | MB_ICONERROR);
	}
	return 0;
}

bool CSettingsGeneralPage::StagePaletteRename(const CString& name)
{
	const int selection = m_interfacePalette.GetCurSel();
	const int index = selection - INTERFACE_PALETTE_COUNT;
	if(index < 0 || index >= static_cast<int>(m_customPalettes.size())) return false;
	const auto& palette = m_customPalettes[index];
	return StagePaletteDetails(name.GetString(), palette.author, palette.description);
}

bool CSettingsGeneralPage::StagePaletteDetails(const std::wstring& name, const std::wstring& author, const std::wstring& description)
{
	const int selection = m_interfacePalette.GetCurSel();
	const int index = selection - INTERFACE_PALETTE_COUNT;
	if(index < 0 || index >= static_cast<int>(m_customPalettes.size())) return false;
	const auto& previous = m_customPalettes[index];
	ThemeManager::CustomPalette draft = previous;
	draft.name = name;
	draft.author = author;
	draft.description = description;
	ThemeManager::CustomPalette validated; std::wstring error;
	if(!ThemeManager::ParseCustomPalette(ThemeManager::SerializeCustomPalette(draft), validated, error)) return false;
	if(previous.name != draft.name) {
		const CString oldLabel(previous.name.c_str());
		const CString label(draft.name.c_str());
		m_interfacePalette.DeleteString(selection);
		const int inserted = m_interfacePalette.InsertString(selection, label);
		if(inserted != selection) {
			if(inserted >= 0) m_interfacePalette.DeleteString(inserted);
			m_interfacePalette.InsertString(selection, oldLabel); m_interfacePalette.SetCurSel(selection);
			return false;
		}
		m_interfacePalette.SetCurSel(selection);
	} else if(previous.author == draft.author && previous.description == draft.description) return true;
	UpdatePaletteDraft(index, draft);
	return true;
}

void CSettingsGeneralPage::UpdatePaletteDraft(int index, const ThemeManager::CustomPalette& draft)
{
	auto pending = std::find_if(m_pendingPalettes.begin(), m_pendingPalettes.end(),
		[&](const ThemeManager::CustomPalette& value) { return value.id == draft.id; });
	if(pending == m_pendingPalettes.end()) m_pendingPalettes.push_back(draft);
	else *pending = draft;
	m_customPalettes[index] = draft;
	m_paletteChanged = true;
}

bool CSettingsGeneralPage::StagePaletteDelete()
{
	const int selection = m_interfacePalette.GetCurSel();
	const int index = selection - INTERFACE_PALETTE_COUNT;
	if(index < 0 || index >= static_cast<int>(m_customPalettes.size())) return false;
	const std::wstring id = m_customPalettes[index].id;
	const auto created = std::find(m_newPaletteIds.begin(), m_newPaletteIds.end(), id);
	if(created == m_newPaletteIds.end()) m_deletedPaletteIds.push_back(id);
	else m_newPaletteIds.erase(created);
	m_pendingPalettes.erase(std::remove_if(m_pendingPalettes.begin(), m_pendingPalettes.end(), [&](const ThemeManager::CustomPalette& value) { return value.id == id; }), m_pendingPalettes.end());
	m_customPalettes.erase(m_customPalettes.begin() + index);
	m_interfacePalette.DeleteString(selection);
	m_interfacePalette.SetCurSel(INTERFACE_PALETTE_CLASSIC);
	BOOL handled = FALSE;
	OnInterfacePaletteChanged(CBN_SELCHANGE, IDC_INTERFACE_PALETTE, m_interfacePalette, handled);
	return true;
}

LRESULT CSettingsGeneralPage::OnRenamePalette(WORD, WORD, HWND, BOOL&)
{
	const int index = m_acceptedPaletteIndex - INTERFACE_PALETTE_COUNT;
	if(index < 0 || index >= static_cast<int>(m_customPalettes.size())) return 0;
	const ThemeManager::CustomPalette palette = m_customPalettes[index];
	CString name(palette.name.c_str());
	if(AU::InputBoxOwned(name, FbeLoadRuntimeStringByKey(L"fbe.settings.palette.rename", L"Rename..."),
		FbeLoadRuntimeStringByKey(L"fbe.settings.palette.rename_name", L"New name of the interface palette:"), m_paletteManager ? m_paletteManager : m_hWnd) != IDYES) return 0;
	name.Trim();
	if(!StagePaletteRename(name)) MessageBox(FbeLoadRuntimeStringByKey(L"fbe.settings.palette.rename_failed", L"Could not rename the palette. Enter a name of up to 100 characters without control characters."),
		FbeLoadRuntimeStringByKey(L"fbe.settings.validation.caption", L"Settings"), MB_OK | MB_ICONWARNING);
	return 0;
}

LRESULT CSettingsGeneralPage::OnDeletePalette(WORD, WORD, HWND, BOOL&)
{
	StagePaletteDelete();
	return 0;
}

LRESULT CSettingsGeneralPage::OnManagePalettes(WORD, WORD, HWND, BOOL&)
{
    const auto customBefore = m_customPalettes, pendingBefore = m_pendingPalettes;
    const auto complexBefore = m_complexThemes;
    const auto newBefore = m_newPaletteIds, deletedBefore = m_deletedPaletteIds;
    const int acceptedBefore = m_acceptedPaletteIndex;
    const bool changedBefore = m_paletteChanged;
    std::vector<CString> labels;
    for(int i = 0; i < m_interfacePalette.GetCount(); ++i) { CString value; m_interfacePalette.GetLBText(i, value); labels.push_back(value); }
    INT_PTR result = IDCANCEL;
    // The existing editor-specific harness exercises its own dialog directly.
    if(RuntimeTests::IsScenario(L"custom-palette-manage") && ::GetPropW(m_hWnd, L"FBE.PaletteManagerTest")) {
        CPaletteManagerDialog dialog(*this);
        result = dialog.DoModal(m_hWnd);
    } else {
        CPaletteChooserDialog chooser(*this);
        result = chooser.DoModal(m_hWnd);
        if(result == CPaletteChooserDialog::EditResult) {
            CPaletteManagerDialog editor(*this);
            result = editor.DoModal(m_hWnd);
        }
    }
    m_paletteManager = NULL;
    if(result != IDOK) {
        m_customPalettes = customBefore; m_pendingPalettes = pendingBefore;
        m_complexThemes = complexBefore;
        m_newPaletteIds = newBefore; m_deletedPaletteIds = deletedBefore;
        m_acceptedPaletteIndex = acceptedBefore; m_paletteChanged = changedBefore;
        m_interfacePalette.ResetContent();
        for(const CString& label : labels) m_interfacePalette.AddString(label);
        m_interfacePalette.SetCurSel(acceptedBefore);
        UpdatePaletteColorControls(); GetDlgItem(IDC_APPEARANCE_ICON_PREVIEW).Invalidate();
    }
    return 0;
}

CString CSettingsGeneralPage::SuggestedPaletteCopyName() const
{
	CString original;
	const int selection = m_interfacePalette.GetCurSel();
	if(selection < 0) return CString();
	m_interfacePalette.GetLBText(selection, original);
	CString prefix = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.copy_prefix", L"Copy of ");
	CString base = prefix + original;
	if(base.GetLength() > 96) base = base.Left(96);
	CString name(base);
	for(int number = 2; ; ++number) {
		bool exists = false;
		for(int index = 0; index < m_interfacePalette.GetCount(); ++index) {
			CString existing; m_interfacePalette.GetLBText(index, existing);
			existing.Trim();
			if(existing.CompareNoCase(name) == 0) { exists = true; break; }
		}
		if(!exists) break;
		name.Format(L"%s %d", base.GetString(), number);
	}
	return name;
}

LRESULT CSettingsGeneralPage::OnCopyPalette(WORD, WORD, HWND, BOOL&)
{
	CPaletteCopyDialog dialog(*this);
	dialog.DoModal(m_paletteManager ? m_paletteManager : m_hWnd);
	return 0;
}

bool CSettingsGeneralPage::PrepareCommit(SettingsFileTransaction& files, CString& error)
{
	for(const auto& original : m_loadedComplexThemes) {
		const auto draft = std::find_if(m_complexThemes.cbegin(), m_complexThemes.cend(),
			[&](const ComplexThemes::Theme& theme) { return theme.id == original.id; });
		std::wstring detail;
		const bool prepared = draft == m_complexThemes.cend() ? ComplexThemes::PrepareProfileDelete(original, files, detail) :
			ComplexThemes::PrepareProfileUpdate(*draft, original, files, detail);
		if(!prepared) { error = detail.c_str(); return false; }
	}
	for(const auto& draft : m_complexThemes) {
		if(std::any_of(m_loadedComplexThemes.cbegin(), m_loadedComplexThemes.cend(),
			[&](const ComplexThemes::Theme& original) { return draft.id == original.id; })) continue;
		std::wstring detail;
		if(!ComplexThemes::PrepareProfileImport(draft, files, detail)) { error = detail.c_str(); return false; }
	}
	for(const auto& id : m_deletedPaletteIds) {
		std::wstring detail;
		if(!ThemeManager::PrepareCustomPaletteDelete(id, files, detail)) { error = detail.c_str(); return false; }
	}
	for(const auto& palette : m_pendingPalettes) {
		std::wstring detail;
		const bool created = std::find(m_newPaletteIds.begin(), m_newPaletteIds.end(), palette.id) != m_newPaletteIds.end();
		if(!ThemeManager::PrepareCustomPaletteSave(palette, !created, files, detail)) { error = detail.c_str(); return false; }
	}
	return true;
}

void CSettingsGeneralPage::CommitComplexAppearanceLinks()
{
	for(size_t i = 0; i < m_pendingAppearanceLinks.size(); ++i) {
		const auto component = static_cast<ComplexAppearanceComponent>(i);
		if(const auto& pending = m_pendingAppearanceLinks[i]) {
			const bool available = !pending->id.IsEmpty() && std::any_of(m_complexThemes.cbegin(), m_complexThemes.cend(),
				[&](const ComplexThemes::Theme& theme) { return theme.id == pending->id.GetString(); });
			_Settings.SetComplexAppearanceId(component,
				available && pending->matchesIndependentDraft() ? pending->id : CString());
		}
		const CString linkedId = _Settings.GetComplexAppearanceId(component);
		if(linkedId.IsEmpty()) continue;
		const bool wasLoaded = std::any_of(m_loadedComplexThemes.cbegin(), m_loadedComplexThemes.cend(),
			[&](const ComplexThemes::Theme& original) { return original.id == linkedId.GetString(); });
		if(wasLoaded && std::none_of(m_complexThemes.cbegin(), m_complexThemes.cend(),
			[&](const ComplexThemes::Theme& draft) { return draft.id == linkedId.GetString(); }))
			_Settings.SetComplexAppearanceId(component, {});
	}
}

void CSettingsGeneralPage::FinishCommit()
{
	m_loadedComplexThemes = m_complexThemes;
	_Settings.ReloadComplexAppearance();
	if(m_paletteChanged && m_acceptedPaletteIndex >= INTERFACE_PALETTE_COUNT)
		_Settings.SetInterfacePalette(CString(L"custom:") + m_customPalettes[m_acceptedPaletteIndex - INTERFACE_PALETTE_COUNT].id.c_str());
	if(m_paletteChanged) ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
}

bool CSettingsGeneralPage::Validate() { return true; }
void CSettingsGeneralPage::Commit()
{
	_Settings.SetShowTreeInDescription(IsDlgButtonChecked(IDC_SHOW_TREE_IN_DESCRIPTION) == BST_CHECKED);
	const int treeExpansion = CComboBox(GetDlgItem(IDC_DOCUMENT_TREE_EXPANSION)).GetCurSel();
	if (treeExpansion >= 0 && treeExpansion <= static_cast<int>(DocumentTreeExpansion::Collapsed))
		_Settings.SetDocumentTreeExpansion(static_cast<DocumentTreeExpansion>(treeExpansion));
	if(m_paletteChanged) {
		if(m_acceptedPaletteIndex < INTERFACE_PALETTE_COUNT) _Settings.SetInterfacePalette(PaletteId(PaletteForRow(m_acceptedPaletteIndex)));
		else {
			const auto& selected = m_customPalettes[m_acceptedPaletteIndex - INTERFACE_PALETTE_COUNT];
			_Settings.SetInterfacePalette(CString(L"custom:") + selected.id.c_str());
			for(const auto& pending : m_pendingPalettes) if(pending.id == selected.id) { ThemeManager::SetCustomPalette(pending); break; }
		}
	}
	const int iconSize = m_scriptIconSize.GetCurSel();
	if(iconSize != CB_ERR) _Settings.SetScriptIconSize(static_cast<int>(m_scriptIconSize.GetItemData(iconSize)));
	const int mainIconSize = m_mainToolbarIconSize.GetCurSel();
	if(mainIconSize != CB_ERR) _Settings.SetMainToolbarIconSize(static_cast<int>(m_mainToolbarIconSize.GetItemData(mainIconSize)));
	const int iconScale = m_interfaceIconScale.GetCurSel();
	if(iconScale != CB_ERR) _Settings.SetInterfaceIconScale(static_cast<int>(m_interfaceIconScale.GetItemData(iconScale)));
	const int interfaceTheme = m_interfaceTheme.GetCurSel();
	if(interfaceTheme >= INTERFACE_THEME_AUTOMATIC && interfaceTheme <= INTERFACE_THEME_DARK &&
		(!m_preserveUnavailableDark || interfaceTheme != INTERFACE_THEME_LIGHT))
		_Settings.SetInterfaceTheme(static_cast<InterfaceTheme>(interfaceTheme));
	else if(m_preserveUnavailableDark) ThemeManager::SetSelectedTheme(m_originalTheme);
	_Settings.SetDescriptionLayout(m_descriptionLayout.GetCurSel() == 1 ? L"classic" : L"modern");
}
bool CSettingsGeneralPage::CancelChanges()
{
	m_closing = true;
	m_themeDropdownStart = -1;
	m_paletteDropdownStart = -1;
	m_closing = false;
	return true;
}
