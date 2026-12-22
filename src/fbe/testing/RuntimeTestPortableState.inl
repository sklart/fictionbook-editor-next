
#include "../settings/hotkeys/HotkeyExport.h"
#include "../settings/ComplexTheme.h"
#include "Script64ResultChecks.h"
#include "RuntimeTestSmallDefects.inl"
#include <ColorDlg.h>

struct ToolbarRedrawProbe { int locks = 0; int unlocks = 0; int depth = 0; int partialPaint = 0; };
static LRESULT CALLBACK ToolbarRedrawProbeProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR ref)
{
	ToolbarRedrawProbe* probe = reinterpret_cast<ToolbarRedrawProbe*>(ref);
	if(message == WM_SETREDRAW) {
		if(wParam == FALSE) { ++probe->locks; ++probe->depth; }
		else { ++probe->unlocks; if(probe->depth > 0) --probe->depth; }
	} else if(probe->depth > 0 && (message == WM_PAINT || message == WM_ERASEBKGND)) ++probe->partialPaint;
	return ::DefSubclassProc(window, message, wParam, lParam);
}

static bool VerifyComplexThemeCodec()
{
    using namespace ComplexThemes;
    const std::wstring input = LR"JSON({
        "format":"fbe-complex-theme","version":1,"id":"paper-and-ink","name":"Бумага и чернила",
        "author":"FBE Next","description":"Два варианта\nКириллица",
        "variants":{
            "light":{"interface":{"window":"#EEE9DD"},"body":{"text":"#183452","background":"automatic"},
                "description":{"layout":"classic"},"xml":{"base":"fbe-light","colors":{"xml.tag.name":"#6249A2"}},
                "fonts":{"bodyFamily":"","bodySize":13,"xmlFamily":"Consolas","xmlSize":19}},
            "dark":{"body":{"background":"#1E2229"},"interface":{"hover":"automatic"}}
        }
    })JSON";
    wchar_t examples[MAX_PATH] = {};
    const DWORD exampleLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_COMPLEX_THEME_EXAMPLES", examples, _countof(examples));
    if(exampleLength >= _countof(examples)) return false;
    Theme theme, restored;
    std::wstring error, json, again;
    if(exampleLength) {
        const CString folder(examples);
        if(!Load(folder + L"\\paper-and-ink.fbestyle", restored, error) ||
            restored.id != L"paper-and-ink" || !restored.light || !restored.dark ||
            !Load(folder + L"\\soot.fbestyle", restored, error) ||
            restored.id != L"soot" || restored.light || !restored.dark) return false;
        const struct { LPCWSTR id; LPCWSTR xml; InterfacePalette palette; } paletteExamples[] = {
            { L"tokyo-night", L"tokyo-night-storm", INTERFACE_PALETTE_TOKYO_NIGHT },
            { L"tokyo-night-storm", L"tokyo-night-storm", INTERFACE_PALETTE_TOKYO_NIGHT_STORM },
            { L"nord", L"nord", INTERFACE_PALETTE_NORD }
        };
        for(const auto& item : paletteExamples) {
            ThemeManager::CustomPalette interfaceColors;
            DWORD background = 0;
            if(!Load(folder + L"\\" + item.id + L".fbestyle", restored, error) ||
                restored.id != item.id || restored.light || !restored.dark || !restored.dark->interfaceColors ||
                !restored.dark->body || !restored.dark->xml || restored.dark->xml->baseId != item.xml ||
                !XmlSourceThemes::GetThemeColor(item.xml, XML_SRC_STYLE_EDITOR_BACKGROUND, background) ||
                !ThemeManager::CopyNamedPaletteColors(item.palette, interfaceColors)) return false;
            for(int role = 0; role < THEME_COLOR_COUNT; ++role)
                if((*restored.dark->interfaceColors)[role] != interfaceColors.colors[role]) return false;
            const auto xmlBackground = restored.dark->xml->colors[XML_SRC_STYLE_EDITOR_BACKGROUND].value_or(background);
            if(restored.dark->body->background != interfaceColors.colors[THEME_COLOR_WINDOW] ||
                xmlBackground != interfaceColors.colors[THEME_COLOR_WINDOW]) return false;
        }
    }
    if(!Parse(input, theme, error) || theme.id != L"paper-and-ink" || theme.description != L"Два варианта\nКириллица" ||
        !theme.light || !theme.dark || !theme.light->interfaceColors || !theme.light->body ||
        !theme.light->xml || !theme.light->fonts || !theme.dark->body) return false;
    const auto& light = *theme.light;
    if((*light.interfaceColors)[THEME_COLOR_WINDOW] != RGB(0xEE, 0xE9, 0xDD) ||
        (*light.interfaceColors)[THEME_COLOR_TEXT] || light.body->background != CLR_DEFAULT ||
        light.descriptionLayout != DescriptionLayout::Classic || light.xml->baseId != L"fbe-light" ||
        light.xml->colors[XML_SRC_STYLE_XML_TAG_NAME] != RGB(0x62, 0x49, 0xA2) ||
        !light.fonts->bodyFamily || !light.fonts->bodyFamily->empty() || light.fonts->bodySize != 13 ||
        light.fonts->xmlSize != 19 ||
        theme.dark->body->text || theme.dark->xml || !theme.dark->interfaceColors ||
        (*theme.dark->interfaceColors)[THEME_COLOR_HOVER] != ThemeManager::AutomaticPaletteColor ||
        SelectVariant(theme, Appearance::System, true) != &*theme.dark ||
        SelectVariant(theme, Appearance::Light, true) != &*theme.light ||
        SelectVariant(theme, Appearance::Dark, false) != &*theme.dark) return false;
    if(!Serialize(theme, json, error) || !Parse(json, restored, error) ||
        !Serialize(restored, again, error) || again != json) return false;

    const std::wstring prefix = LR"JSON({"format":"fbe-complex-theme","version":1,"id":"one","name":"One","variants":)JSON";
    for(const wchar_t* invalid : {
        LR"JSON({"light":{"body":{"text":"#112233","\u0074ext":"#112233"}}}})JSON",
        LR"JSON({"dark":{"interface":{"window":"automatic"}}}})JSON",
        LR"JSON({"dark":{"xml":{"colors":{"xml.badToken":"#112233"}}}}})JSON",
        LR"JSON({"light":{"fonts":{"bodySize":013}}}})JSON",
        LR"JSON({"light":{"fonts":{"xmlSize":73}}}})JSON",
        LR"JSON({"dark":{"description":{"layout":"compact"}}}})JSON",
        LR"JSON({"dark":{"xml":{"base":"../escape"}}}})JSON",
        LR"JSON({"dark":{"xml":{"base":"\ud800"}}}})JSON",
        LR"JSON({"dark":{"body":[{"text":"#112233"}]}}})JSON",
        LR"JSON({}})JSON" }) {
        if(Parse(prefix + invalid, restored, error) || error.empty() || restored.id != theme.id) return false;
    }
    if(!Parse(prefix + LR"JSON({"dark":{"interface":{}}}})JSON", restored, error) ||
        !restored.dark || !restored.dark->interfaceColors ||
        (*restored.dark->interfaceColors)[THEME_COLOR_WINDOW]) return false;
    if(!Parse(prefix + LR"JSON({"dark":{"description":{"layout":"classic"}}}})JSON", restored, error)) return false;
    restored.dark->descriptionLayout.reset();
    if(!Serialize(restored, again, error) || !Parse(again, restored, error) || restored.light || !restored.dark ||
        restored.dark->descriptionLayout || restored.dark->interfaceColors) return false;
    const std::wstring deep = prefix + std::wstring(3000, L'{') + std::wstring(3000, L'}');
    if(Parse(deep, restored, error) || Parse(std::wstring(65537, L' '), restored, error)) return false;
    if(!Parse(prefix + LR"JSON({"light":{"body":{"text":"#F1F2F3"}}}})JSON", restored, error) ||
        restored.dark || SelectVariant(restored, Appearance::Dark, false) != &*restored.light) return false;

    const CString path = U::GetSettingsDir() + L"theme-codec-test.fbestyle";
    if(!Export(path, theme, false, error) || !Load(path, restored, error) ||
        !Serialize(restored, again, error) || again != json) return false;
    theme.name = L"Переименованная тема";
    if(Export(path, theme, false, error) || !Load(path, restored, error) || restored.name != L"Бумага и чернила" ||
        !Export(path, theme, true, error) || !Load(path, restored, error) || restored.name != theme.name) return false;
    HANDLE invalid = ::CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if(invalid == INVALID_HANDLE_VALUE) return false;
    const char badUtf8[] = { '{', '"', static_cast<char>(0xff), '"' };
    DWORD written = 0;
    const bool corrupted = ::WriteFile(invalid, badUtf8, sizeof(badUtf8), &written, nullptr) && written == sizeof(badUtf8);
    ::CloseHandle(invalid);
    const bool rejected = corrupted && !Load(path, restored, error) && !error.empty() && restored.name == theme.name;
    return ::DeleteFileW(path) && rejected;
}

// Test-only OLE parent for the Split undo probe.  It is intentionally kept
// outside production structural code until MSHTML proves this composition.
class CSplitUndoProbeParent : public CComObjectRootEx<CComSingleThreadModel>, public IOleParentUndoUnit {
public:
	BEGIN_COM_MAP(CSplitUndoProbeParent)
		COM_INTERFACE_ENTRY(IOleUndoUnit)
		COM_INTERFACE_ENTRY(IOleParentUndoUnit)
	END_COM_MAP()
	STDMETHOD(Do)(IOleUndoManager* manager) { for (std::vector<CComPtr<IOleUndoUnit>>::reverse_iterator it = m_units.rbegin(); it != m_units.rend(); ++it) { HRESULT hr = (*it)->Do(manager); if (FAILED(hr)) return hr; } return manager ? manager->Add(this) : S_OK; }
	STDMETHOD(GetDescription)(BSTR* description) { if (!description) return E_POINTER; *description = ::SysAllocString(L"split undo probe parent"); return *description ? S_OK : E_OUTOFMEMORY; }
	STDMETHOD(GetUnitType)(CLSID* classId, LONG* id) { if (!classId || !id) return E_POINTER; *classId = CLSID_NULL; *id = 0; return S_OK; }
	STDMETHOD(OnNextAdd)() { return S_OK; }
	STDMETHOD(Open)(IOleParentUndoUnit*) { return S_OK; }
	STDMETHOD(Close)(IOleParentUndoUnit*, BOOL) { return S_OK; }
	STDMETHOD(Add)(IOleUndoUnit* unit) { if (!unit) return E_POINTER; m_units.push_back(unit); return S_OK; }
	STDMETHOD(FindUnit)(IOleUndoUnit* unit) { for (std::vector<CComPtr<IOleUndoUnit>>::const_iterator it = m_units.begin(); it != m_units.end(); ++it) if (it->p == unit) return S_OK; return S_FALSE; }
	STDMETHOD(GetParentState)(DWORD* state) { if (!state) return E_POINTER; *state = 0; return S_OK; }
	long UnitCount() const { return static_cast<long>(m_units.size()); }
private:
	std::vector<CComPtr<IOleUndoUnit>> m_units;
};

class CUndoManagerEnableScope {
public:
	CUndoManagerEnableScope(IOleUndoManager* manager) : m_manager(manager), m_enabled(false) { if (m_manager && SUCCEEDED(m_manager->Enable(FALSE))) m_enabled = true; }
	~CUndoManagerEnableScope() { if (m_enabled) m_manager->Enable(TRUE); }
	bool Active() const { return m_enabled; }
private:
	CComPtr<IOleUndoManager> m_manager;
	bool m_enabled;
};

class CBlockImageUndoProbeUnit : public CComObjectRootEx<CComSingleThreadModel>, public IOleUndoUnit {
public:
	BEGIN_COM_MAP(CBlockImageUndoProbeUnit) COM_INTERFACE_ENTRY(IOleUndoUnit) END_COM_MAP()
	void Initialize(const MSHTML::IHTMLElementPtr& image, const MSHTML::IHTMLElementPtr& anchor) { m_image = image; m_anchor = anchor; m_inserted = true; }
	STDMETHOD(Do)(IOleUndoManager* manager) {
		CUndoManagerEnableScope disabled(manager);
		if (!disabled.Active() || !m_image || !m_anchor) return E_UNEXPECTED;
		if (m_inserted) { if (m_image->parentElement) MSHTML::IHTMLDOMNodePtr(m_image)->removeNode(VARIANT_TRUE); }
		else { MSHTML::IHTMLElement2Ptr(m_anchor)->insertAdjacentElement(L"beforeBegin", m_image); }
		m_inserted = !m_inserted;
		return manager->Add(this);
	}
	STDMETHOD(GetDescription)(BSTR* description) { if (!description) return E_POINTER; *description = ::SysAllocString(L"block image undo probe"); return *description ? S_OK : E_OUTOFMEMORY; }
	STDMETHOD(GetUnitType)(CLSID* classId, LONG* id) { if (!classId || !id) return E_POINTER; *classId = CLSID_NULL; *id = 0; return S_OK; }
	STDMETHOD(OnNextAdd)() { return S_OK; }
private:
	MSHTML::IHTMLElementPtr m_image, m_anchor;
	bool m_inserted;
};

static VOID CALLBACK CloseNavigationPopupForTest(HWND, UINT, UINT_PTR timer, DWORD)
{
	::KillTimer(NULL, timer);
	::EndMenu();
}

static bool g_paletteColorDialogFound = false;
static bool g_paletteColorDialogAccept = false;
static BOOL CALLBACK DrivePaletteColorDialog(HWND window, LPARAM context)
{
    wchar_t className[32] = {};
    ::GetClassNameW(window, className, _countof(className));
    if(wcscmp(className, L"#32770") != 0 || !::GetDlgItem(window, COLOR_RED) || !::GetDlgItem(window, COLOR_GREEN) || !::GetDlgItem(window, COLOR_BLUE)) return TRUE;
    g_paletteColorDialogFound = true;
    const HWND owner = reinterpret_cast<HWND>(context);
    ::KillTimer(owner, 0x7422);
    if(g_paletteColorDialogAccept) {
        ::SetDlgItemInt(window, COLOR_RED, 80, FALSE);
        ::SetDlgItemInt(window, COLOR_GREEN, 90, FALSE);
        ::SetDlgItemInt(window, COLOR_BLUE, 100, FALSE);
    }
    const int command = g_paletteColorDialogAccept ? IDOK : IDCANCEL;
    ::PostMessageW(window, WM_COMMAND, MAKEWPARAM(command, BN_CLICKED), reinterpret_cast<LPARAM>(::GetDlgItem(window, command)));
    return FALSE;
}
static VOID CALLBACK CheckPaletteColorDialogForTest(HWND owner, UINT, UINT_PTR, DWORD)
{
    ::EnumThreadWindows(::GetCurrentThreadId(), DrivePaletteColorDialog, reinterpret_cast<LPARAM>(owner));
}

static bool g_paletteWarningInitialState = false;
static bool g_paletteWarningReasonFound = false;
static bool g_paletteWarningMessageFound = false;
static unsigned g_paletteWarningTicks = 0;

static BOOL CALLBACK FindPaletteWarningText(HWND child, LPARAM)
{
    const int length = ::GetWindowTextLengthW(child);
    if(length > 0 && length < 4096) {
        std::vector<wchar_t> text(static_cast<size_t>(length) + 1);
        ::GetWindowTextW(child, text.data(), length + 1);
        if(CString(text.data()).Find(_Settings.GetInterfacePaletteError()) >= 0) g_paletteWarningReasonFound = true;
        if(CString(text.data()).Find(FbeLoadRuntimeStringByKey(L"fbe.settings.palette.startup_error", L"The selected interface palette could not be loaded. The classic palette is being used.")) >= 0) g_paletteWarningMessageFound = true;
    }
    return TRUE;
}

static BOOL CALLBACK FindPaletteWarningWindow(HWND window, LPARAM context)
{
    const HWND owner = reinterpret_cast<HWND>(context);
    wchar_t className[32] = {};
    ::GetClassNameW(window, className, _countof(className));
    if(::GetWindow(window, GW_OWNER) != owner || wcscmp(className, L"#32770") != 0) return TRUE;
    ::EnumChildWindows(window, FindPaletteWarningText, 0);
    if(!g_paletteWarningReasonFound || !g_paletteWarningMessageFound) return TRUE;
    ::PostMessageW(window, WM_COMMAND, IDOK, 0);
    return FALSE;
}

static VOID CALLBACK CheckPaletteWarningForTest(HWND owner, UINT, UINT_PTR timer, DWORD)
{
    ::EnumThreadWindows(::GetCurrentThreadId(), FindPaletteWarningWindow, reinterpret_cast<LPARAM>(owner));
    if((!g_paletteWarningReasonFound || !g_paletteWarningMessageFound) && ++g_paletteWarningTicks < 100) return;
    ::KillTimer(owner, timer);
    const bool passed = g_paletteWarningInitialState && g_paletteWarningReasonFound && g_paletteWarningMessageFound;
    CStringA report; report.Format("interface-language=%lu\ncustom-palette-settings-missing=%d\npalette-warning=%d\npalette-warning-localized=%d\nresult=%s\n", static_cast<unsigned long>(_Settings.GetEffectiveInterfaceLanguageID()), g_paletteWarningInitialState, g_paletteWarningReasonFound, g_paletteWarningMessageFound, passed ? "pass" : "fail");
    WritePortableStateTestText(CString(DeploymentContext::DiagnosticsDirectory().c_str()) + L"portable-state-report.txt", report);
    ::PostMessageW(owner, WM_CLOSE, 0, 0);
}

void CMainFrame::RunPortableStateTestScenario()
{
    if (IsFbeTestScenario(L"small-defects-runtime")) {
        const CString diagnosticDirectory(DeploymentContext::DiagnosticsDirectory().c_str());
        const CString checkpointPath = diagnosticDirectory + L"small-defects-checkpoints.txt";
        CStringA checkpoints;
        const auto checkpoint = [&](const char* stage) {
            checkpoints.AppendFormat("%s\n", stage);
            if (!WritePortableStateTestText(checkpointPath, checkpoints)) CheckError(E_FAIL);
        };
        bool firstCancel = false, accept = false, secondCancel = false;
        bool colorButton = false, words = false, dispatch = false;
        try {
            checkpoint("scenario-entry");
            ShowWindow(SW_SHOW);
            checkpoint("window-shown");
            checkpoint("dispatch-begin");
            dispatch = CheckMalformedGeneratedIdDispatch();
            checkpoint(dispatch ? "dispatch-pass" : "dispatch-fail");
            checkpoint("colorbutton-begin");
            colorButton = CheckColorButtonCaptureLoss(m_hWnd, firstCancel, accept, secondCancel, checkpoint);
            checkpoint(colorButton ? "colorbutton-pass" : "colorbutton-fail");
            checkpoint("words-begin");
            words = m_doc && CheckWordsCountOverflow(*m_doc, m_hWnd);
            checkpoint(words ? "words-pass" : "words-fail");
        } catch (const _com_error&) {}
        catch (const CAtlException&) {}
        catch (const std::bad_alloc&) {}
        const bool passed = colorButton && words && dispatch;
        CStringA report;
        report.Format("colorbutton-first-capture-loss=%d\ncolorbutton-accept=%d\ncolorbutton-repeated-capture-loss=%d\nwords-count-saturation=%d\ndispatch1005-malformed=%d\nresult=%s\n",
            firstCancel, accept, secondCancel, words, dispatch, passed ? "pass" : "fail");
        const CString path = diagnosticDirectory + L"small-defects-report.txt";
        const bool written = WritePortableStateTestText(path, report);
        ::PostQuitMessage(passed && written ? 0 : 1);
        return;
    }
    const bool paletteCatalogOnly = IsFbeTestScenario(L"popular-palette-catalog-write");
    if(paletteCatalogOnly || IsFbeTestScenario(L"popular-palette-write")) {
        const InterfaceTheme mode = _Settings.GetInterfaceTheme();
        const CString xmlThemeBefore = _Settings.GetStoredXmlSrcThemeId();
        const bool dirtyBefore = DocChanged();
        bool passed = INTERFACE_PALETTE_COUNT - INTERFACE_PALETTE_CATPPUCCIN_LATTE == 18;
        for(int row = 0; row < INTERFACE_PALETTE_COUNT; ++row)
            passed = CSettingsGeneralPage::RowForPalette(CSettingsGeneralPage::PaletteForRow(row)) == row && passed;
        auto luminance = [](COLORREF color) {
            auto linear = [](BYTE value) { const double v = value / 255.0; return v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4); };
            return 0.2126 * linear(GetRValue(color)) + 0.7152 * linear(GetGValue(color)) + 0.0722 * linear(GetBValue(color));
        };
        auto ratio = [&](COLORREF a, COLORREF b) { const double x = luminance(a), y = luminance(b); return ((std::max)(x,y) + 0.05) / ((std::min)(x,y) + 0.05); };
        for(InterfacePalette palette : {INTERFACE_PALETTE_FOREST, INTERFACE_PALETTE_PLUM, INTERFACE_PALETTE_TURQUOISE_LIGHT,
            INTERFACE_PALETTE_TOKYO_NIGHT, INTERFACE_PALETTE_TOKYO_NIGHT_STORM, INTERFACE_PALETTE_NORD}) {
            ThemeManager::CustomPalette colors;
            passed = ThemeManager::CopyNamedPaletteColors(palette, colors) && passed;
            passed = ratio(colors.colors[THEME_COLOR_TEXT], colors.colors[THEME_COLOR_WINDOW]) >= 4.5 &&
                ratio(colors.colors[THEME_COLOR_TEXT], colors.colors[THEME_COLOR_CONTROL]) >= 4.5 &&
                ratio(colors.colors[THEME_COLOR_SELECTION_TEXT], colors.colors[THEME_COLOR_SELECTION_BACKGROUND]) >= 4.5 &&
                ratio(colors.colors[THEME_COLOR_DISABLED_TEXT], colors.colors[THEME_COLOR_CONTROL]) >= 3.0 &&
                ratio(colors.colors[THEME_COLOR_ERROR], colors.colors[THEME_COLOR_WINDOW]) >= 4.5 &&
                ratio(colors.colors[THEME_COLOR_WARNING], colors.colors[THEME_COLOR_WINDOW]) >= 4.5 &&
                ratio(colors.colors[THEME_COLOR_FOCUS], colors.colors[THEME_COLOR_WINDOW]) >= 3.0 && passed;
            if(palette >= INTERFACE_PALETTE_TOKYO_NIGHT)
                passed = ratio(colors.colors[THEME_COLOR_TEXT], colors.colors[THEME_COLOR_HOVER]) >= 4.5 &&
                    ratio(colors.colors[THEME_COLOR_TEXT], colors.colors[THEME_COLOR_PRESSED]) >= 4.5 &&
                    ratio(colors.colors[THEME_COLOR_BORDER], colors.colors[THEME_COLOR_CONTROL]) >= 3.0 &&
                    colors.colors[THEME_COLOR_HOVER] != colors.colors[THEME_COLOR_PRESSED] && passed;
        }
        for(int index = INTERFACE_PALETTE_CATPPUCCIN_LATTE; index < INTERFACE_PALETTE_COUNT; ++index) {
            const InterfacePalette palette = static_cast<InterfacePalette>(index);
            InterfacePalette parsed = INTERFACE_PALETTE_CLASSIC;
            passed = ThemeManager::FindNamedPalette(ThemeManager::NamedPaletteId(palette), parsed) && parsed == palette && passed;
            ThemeManager::CustomPalette copy; copy.id = L"palette-test"; copy.name = L"Palette test";
            passed = ThemeManager::CopyNamedPaletteColors(palette, copy) && passed;
            for(int role = 0; role < THEME_COLOR_COUNT; ++role) passed = copy.present[role] && passed;
            passed = ratio(copy.colors[THEME_COLOR_TEXT], copy.colors[THEME_COLOR_WINDOW]) >= 4.5 &&
                ratio(copy.colors[THEME_COLOR_TEXT], copy.colors[THEME_COLOR_CONTROL]) >= 4.5 &&
                ratio(copy.colors[THEME_COLOR_SELECTION_TEXT], copy.colors[THEME_COLOR_SELECTION_BACKGROUND]) >= 4.5 && passed;
            if(!ThemeManager::IsDarkModeSupported() && ThemeManager::NamedPaletteIsDark(palette))
                passed = !ThemeManager::SetNamedPalette(palette) && passed;
            else {
                passed = ThemeManager::SetNamedPalette(palette) && ThemeManager::GetNamedPalette() == palette &&
                    ThemeManager::IsDark() == ThemeManager::NamedPaletteIsDark(palette) && passed;
                if(!ThemeManager::IsHighContrast()) passed = ThemeManager::Color(THEME_COLOR_WINDOW) == copy.colors[THEME_COLOR_WINDOW] && passed;
                ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
                passed = DocChanged() == dirtyBefore && _Settings.GetStoredXmlSrcThemeId() == xmlThemeBefore && passed;
            }
            ThemeManager::CustomPalette sameId, parsedCustom; std::wstring error;
            sameId.id = ThemeManager::NamedPaletteId(palette); sameId.name = L"Existing custom";
            passed = ThemeManager::ParseCustomPalette(ThemeManager::SerializeCustomPalette(sameId), parsedCustom, error) && parsedCustom.id == sameId.id && passed;
        }
        const DWORD gdiBefore = ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
        for(int iteration = 0; iteration < 20; ++iteration) {
            InterfacePalette palette = static_cast<InterfacePalette>(INTERFACE_PALETTE_CATPPUCCIN_LATTE + iteration % 10);
            if(!ThemeManager::IsDarkModeSupported() && ThemeManager::NamedPaletteIsDark(palette)) palette = INTERFACE_PALETTE_CATPPUCCIN_LATTE;
            passed = ThemeManager::SetNamedPalette(palette) && passed;
            for(int role = 0; role < THEME_COLOR_COUNT; ++role) passed = ThemeManager::Brush(static_cast<ThemeColorRole>(role)) != NULL && passed;
        }
        const DWORD gdiAfter = ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
        passed = gdiAfter <= gdiBefore + 2 && passed;
        ThemeManager::CustomPalette existingCustom; existingCustom.id = L"dracula"; existingCustom.name = L"Existing custom";
        std::wstring customError;
        passed = ThemeManager::SaveCustomPaletteToProfile(existingCustom, false, customError) && passed;
        _Settings.SetInterfacePalette(L"custom:dracula");
        passed = _Settings.GetInterfacePalette() == L"custom:dracula" && ThemeManager::IsCustomPaletteActive() && passed;
        passed = ThemeManager::DeleteCustomPaletteFromProfile(existingCustom.id, customError) && passed;
        _Settings.SetInterfacePalette(L"catppuccin-latte");
        if(ThemeManager::IsDarkModeSupported()) {
            COLORREF previewColors[THEME_COLOR_COUNT] = {};
            const COLORREF actualBefore = ThemeManager::Color(THEME_COLOR_CONTROL);
            ThemeManager::PreviewColors(INTERFACE_THEME_AUTOMATIC, INTERFACE_PALETTE_CATPPUCCIN_MOCHA, NULL, previewColors);
            passed = previewColors[THEME_COLOR_CONTROL] != actualBefore &&
                ThemeManager::Color(THEME_COLOR_CONTROL) == actualBefore &&
                ThemeManager::GetNamedPalette() == INTERFACE_PALETTE_CATPPUCCIN_LATTE && passed;
        }
        auto saveSelection = [&]() {
            const auto persisted = ThemeManager::IsDarkModeSupported() ? INTERFACE_PALETTE_NORD : INTERFACE_PALETTE_SOLARIZED_LIGHT;
            const auto persistedId = ThemeManager::NamedPaletteId(persisted);
            _Settings.SetInterfacePalette(persistedId);
            _Settings.Save();
            return _Settings.GetInterfacePalette() == persistedId && ThemeManager::GetNamedPalette() == persisted &&
                _Settings.GetInterfaceTheme() == mode;
        };
        if(paletteCatalogOnly) {
            passed = saveSelection() && passed;
            WritePortableStateTestText(CString(DeploymentContext::DiagnosticsDirectory().c_str()) + L"portable-state-report.txt",
                passed ? "result=pass\n" : "result=fail\n");
            PostMessage(WM_CLOSE); return;
        }
        CSettingsGeneralPage page;
        const bool corePassed = passed;
        bool focused = false, opened = true, downPreview = true, escaped = true, entered = true, returned = true, copiedOk = true;
        bool modePreview = false, modeEscape = false, modeEnter = false;
        bool dialogCancel = false, dialogCommit = false, dialogReopen = false;
        unsigned int dialogDetails = 0;
        int dialogBeforePalette = -1, dialogAfterPalette = -1;
        int droppedAfterDown = -1, selectedAfterEscape = -1, themeAfterEscape = -1, selectedAfterEnter = -1, themeAfterEnter = -1;
        const bool pageCreated = page.Create(m_hWnd) != NULL;
        passed = pageCreated && passed;
        if(pageCreated) {
            const HWND choice = page.GetDlgItem(IDC_INTERFACE_PALETTE);
            ::ShowWindow(m_hWnd, SW_SHOWNORMAL);
            ::ShowWindow(page.m_hWnd, SW_SHOW);
            ::SetForegroundWindow(m_hWnd);
            const HWND modeChoice = page.GetDlgItem(IDC_INTERFACE_THEME);
            ::SetFocus(modeChoice);
            ::SendMessageW(modeChoice, CB_SHOWDROPDOWN, TRUE, 0);
            ::SendMessageW(modeChoice, WM_KEYDOWN, VK_DOWN, 0);
            ::SendMessageW(modeChoice, WM_KEYUP, VK_DOWN, 0);
            modePreview = ::SendMessageW(modeChoice, CB_GETCURSEL, 0, 0) == INTERFACE_THEME_LIGHT &&
                ThemeManager::GetSelectedTheme() == mode &&
                ::SendMessageW(modeChoice, CB_GETDROPPEDSTATE, 0, 0) && _Settings.GetInterfaceTheme() == mode;
            ::SendMessageW(modeChoice, WM_KEYDOWN, VK_ESCAPE, 0);
            ::SendMessageW(modeChoice, WM_KEYUP, VK_ESCAPE, 0);
            modeEscape = ::SendMessageW(modeChoice, CB_GETCURSEL, 0, 0) == INTERFACE_THEME_AUTOMATIC &&
                ThemeManager::GetSelectedTheme() == INTERFACE_THEME_AUTOMATIC;
            ::SendMessageW(modeChoice, CB_SHOWDROPDOWN, TRUE, 0);
            ::SendMessageW(modeChoice, WM_KEYDOWN, VK_DOWN, 0);
            ::SendMessageW(modeChoice, WM_KEYUP, VK_DOWN, 0);
            ::SendMessageW(modeChoice, WM_KEYDOWN, VK_RETURN, 0);
            ::SendMessageW(modeChoice, WM_KEYUP, VK_RETURN, 0);
            modeEnter = ::SendMessageW(modeChoice, CB_GETCURSEL, 0, 0) == INTERFACE_THEME_LIGHT &&
                ThemeManager::GetSelectedTheme() == mode && _Settings.GetInterfaceTheme() == mode &&
                !::SendMessageW(modeChoice, CB_GETDROPPEDSTATE, 0, 0);
            passed = modePreview && modeEscape && modeEnter && passed;
            // Restore a known state even on failure so later checks remain diagnostic.
            ::SendMessageW(modeChoice, CB_SETCURSEL, INTERFACE_THEME_AUTOMATIC, 0);
            ::SendMessageW(page.m_hWnd, WM_COMMAND, MAKEWPARAM(IDC_INTERFACE_THEME, CBN_SELCHANGE), reinterpret_cast<LPARAM>(modeChoice));
            ::SetFocus(choice);
            focused = ::GetFocus() == choice && ::IsWindowVisible(choice);
            passed = focused && ::SendMessage(choice, CB_GETCURSEL, 0, 0) == CSettingsGeneralPage::RowForPalette(INTERFACE_PALETTE_CATPPUCCIN_LATTE) && passed;
            if(ThemeManager::IsDarkModeSupported()) {
                ::SendMessageW(choice, CB_SHOWDROPDOWN, TRUE, 0);
                opened = ::SendMessageW(choice, CB_GETDROPPEDSTATE, 0, 0) != FALSE;
                passed = opened && passed;
                wchar_t artifactDirectory[32768] = {};
                const DWORD artifactLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_APPEARANCE_ARTIFACT_DIR", artifactDirectory, _countof(artifactDirectory));
                if(artifactLength && artifactLength < _countof(artifactDirectory)) {
                    COMBOBOXINFO info = {}; info.cbSize = sizeof(info); RECT rect = {};
                    const bool available = ::GetComboBoxInfo(choice, &info) && info.hwndList && ::GetWindowRect(info.hwndList, &rect);
                    CImage image; const bool created = available && image.Create(rect.right - rect.left, rect.bottom - rect.top, 32) != FALSE;
                    HDC dc = created ? image.GetDC() : NULL;
                    const bool captured = dc && ::PrintWindow(info.hwndList, dc, 0) != FALSE;
                    if(dc) image.ReleaseDC();
                    const CString path = CString(artifactDirectory) + L"\\palette-groups.bmp";
                    passed = captured && SUCCEEDED(image.Save(path)) && passed;
                }
                ::SendMessageW(choice, WM_KEYDOWN, VK_DOWN, 0);
                ::SendMessageW(choice, WM_KEYUP, VK_DOWN, 0);
                downPreview = ::SendMessage(choice, CB_GETCURSEL, 0, 0) == CSettingsGeneralPage::RowForPalette(INTERFACE_PALETTE_SOLARIZED_LIGHT) &&
                    ThemeManager::GetNamedPalette() == INTERFACE_PALETTE_CATPPUCCIN_LATTE && _Settings.GetInterfacePalette() == L"catppuccin-latte" && ::GetFocus() == choice;
                passed = downPreview && passed;
                droppedAfterDown = static_cast<int>(::SendMessageW(choice, CB_GETDROPPEDSTATE, 0, 0));
                ::SendMessageW(choice, WM_KEYDOWN, VK_ESCAPE, 0);
                ::SendMessageW(choice, WM_KEYUP, VK_ESCAPE, 0);
                selectedAfterEscape = static_cast<int>(::SendMessage(choice, CB_GETCURSEL, 0, 0));
                themeAfterEscape = static_cast<int>(ThemeManager::GetNamedPalette());
                escaped = selectedAfterEscape == CSettingsGeneralPage::RowForPalette(INTERFACE_PALETTE_CATPPUCCIN_LATTE) &&
                    ThemeManager::GetNamedPalette() == INTERFACE_PALETTE_CATPPUCCIN_LATTE;
                passed = escaped && passed;
                ::SendMessageW(choice, CB_SHOWDROPDOWN, TRUE, 0);
                ::SendMessageW(choice, WM_KEYDOWN, VK_DOWN, 0);
                ::SendMessageW(choice, WM_KEYUP, VK_DOWN, 0);
                ::SendMessageW(choice, WM_KEYDOWN, VK_RETURN, 0);
                ::SendMessageW(choice, WM_KEYUP, VK_RETURN, 0);
                selectedAfterEnter = static_cast<int>(::SendMessage(choice, CB_GETCURSEL, 0, 0));
                themeAfterEnter = static_cast<int>(ThemeManager::GetNamedPalette());
                entered = selectedAfterEnter == CSettingsGeneralPage::RowForPalette(INTERFACE_PALETTE_SOLARIZED_LIGHT) &&
                    ThemeManager::GetNamedPalette() == INTERFACE_PALETTE_CATPPUCCIN_LATTE &&
                    !::SendMessageW(choice, CB_GETDROPPEDSTATE, 0, 0);
                ::SetFocus(modeChoice);
                ::SendMessageW(page.m_hWnd, WM_COMMAND, MAKEWPARAM(IDC_INTERFACE_PALETTE, CBN_SELENDCANCEL), reinterpret_cast<LPARAM>(choice));
                entered = entered && ::SendMessageW(choice, CB_GETCURSEL, 0, 0) == CSettingsGeneralPage::RowForPalette(INTERFACE_PALETTE_SOLARIZED_LIGHT) &&
                    ThemeManager::GetNamedPalette() == INTERFACE_PALETTE_CATPPUCCIN_LATTE;
                passed = entered && passed;
                ::SendMessageW(choice, CB_SHOWDROPDOWN, TRUE, 0);
                ::SendMessageW(choice, WM_KEYDOWN, VK_UP, 0);
                ::SendMessageW(choice, WM_KEYUP, VK_UP, 0);
                ::SendMessageW(choice, WM_KEYDOWN, VK_RETURN, 0);
                ::SendMessageW(choice, WM_KEYUP, VK_RETURN, 0);
                returned = ::SendMessage(choice, CB_GETCURSEL, 0, 0) == CSettingsGeneralPage::RowForPalette(INTERFACE_PALETTE_CATPPUCCIN_LATTE) &&
                    ThemeManager::GetNamedPalette() == INTERFACE_PALETTE_CATPPUCCIN_LATTE &&
                    !::SendMessageW(choice, CB_GETDROPPEDSTATE, 0, 0);
                passed = returned && passed;
            }
            copiedOk = page.StagePaletteCopy(L"Catppuccin copy");
            passed = copiedOk && passed;
            ThemeManager::CustomPalette copied, expected;
            passed = !ThemeManager::GetCustomPalette(copied) && ThemeManager::CopyNamedPaletteColors(INTERFACE_PALETTE_CATPPUCCIN_LATTE, expected) && passed;
            passed = page.CancelChanges() && ThemeManager::GetNamedPalette() == INTERFACE_PALETTE_CATPPUCCIN_LATTE && passed;
            page.DestroyWindow();
        }
        if(pageCreated) {
            static HWND dialogOwner = NULL;
            static bool dialogPreview = false;
            static int dialogAction = 0;
            dialogOwner = m_hWnd; dialogPreview = false; dialogAction = 0;
            auto dialogTick = [](HWND, UINT, UINT_PTR timerId, DWORD) {
                ::EnumThreadWindows(::GetCurrentThreadId(), [](HWND window, LPARAM data) -> BOOL {
                    if(::GetWindow(window, GW_OWNER) != dialogOwner || !::IsWindowVisible(window) || !::GetDlgItem(window, IDCANCEL)) return TRUE;
                    struct Controls { HWND mode; HWND palette; } controls{};
                    ::EnumChildWindows(window, [](HWND child, LPARAM result) -> BOOL {
                        auto& found = *reinterpret_cast<Controls*>(result);
                        wchar_t className[32] = {};
                        ::GetClassNameW(child, className, _countof(className));
                        if(_wcsicmp(className, L"ComboBox") != 0) return TRUE;
                        if(::GetDlgCtrlID(child) == IDC_INTERFACE_THEME) found.mode = child;
                        if(::GetDlgCtrlID(child) == IDC_INTERFACE_PALETTE) found.palette = child;
                        return TRUE;
                    }, reinterpret_cast<LPARAM>(&controls));
                    if(!controls.mode || !controls.palette ||
                        !::GetPropW(window, L"FBE_THEME_TEST_SETTINGS_READY") ||
                        ::GetFocus() != ::GetDlgItem(window, IDC_SETTINGS_NAV) ||
                        ::SendMessageW(controls.mode, CB_GETCOUNT, 0, 0) != 3 ||
                        ::SendMessageW(controls.palette, CB_GETCOUNT, 0, 0) < INTERFACE_PALETTE_COUNT) return TRUE;
                    ::KillTimer(NULL, static_cast<UINT_PTR>(data));
                    if(dialogAction == 2) {
                        dialogPreview = ::SendMessageW(controls.mode, CB_GETCURSEL, 0, 0) == INTERFACE_THEME_LIGHT &&
                            ::SendMessageW(controls.palette, CB_GETCURSEL, 0, 0) == CSettingsGeneralPage::RowForPalette(INTERFACE_PALETTE_SEPIA);
                        ::PostMessageW(window, WM_COMMAND, MAKEWPARAM(IDCANCEL, BN_CLICKED), reinterpret_cast<LPARAM>(::GetDlgItem(window, IDCANCEL)));
                        return FALSE;
                    }
                    ::SendMessageW(controls.mode, CB_SETCURSEL, INTERFACE_THEME_LIGHT, 0);
                    ::SendMessageW(::GetParent(controls.mode), WM_COMMAND, MAKEWPARAM(IDC_INTERFACE_THEME, CBN_SELCHANGE), reinterpret_cast<LPARAM>(controls.mode));
                    ::SendMessageW(controls.palette, CB_SETCURSEL, CSettingsGeneralPage::RowForPalette(INTERFACE_PALETTE_SEPIA), 0);
                    ::SendMessageW(::GetParent(controls.palette), WM_COMMAND, MAKEWPARAM(IDC_INTERFACE_PALETTE, CBN_SELCHANGE), reinterpret_cast<LPARAM>(controls.palette));
                    dialogPreview = ThemeManager::GetSelectedTheme() == _Settings.GetInterfaceTheme() && ThemeManager::GetNamedPalette() == INTERFACE_PALETTE_CATPPUCCIN_LATTE;
                    const int button = dialogAction == 1 ? IDOK : IDCANCEL;
                    ::PostMessageW(window, WM_COMMAND, MAKEWPARAM(button, BN_CLICKED), reinterpret_cast<LPARAM>(::GetDlgItem(window, button)));
                    return FALSE;
                }, static_cast<LPARAM>(timerId));
            };
            const UINT_PTR timer = ::SetTimer(NULL, 0, 50, dialogTick);
            if(timer) {
                dialogBeforePalette = static_cast<int>(ThemeManager::GetNamedPalette());
                const bool accepted = ShowSettingsDialog(m_hWnd);
                ::KillTimer(NULL, timer);
                dialogAfterPalette = static_cast<int>(ThemeManager::GetNamedPalette());
                dialogDetails = (!accepted ? 1u : 0u) | (dialogPreview ? 2u : 0u) |
                    (ThemeManager::GetSelectedTheme() == mode ? 4u : 0u) |
                    (ThemeManager::GetNamedPalette() == INTERFACE_PALETTE_CATPPUCCIN_LATTE ? 8u : 0u) |
                    (_Settings.GetInterfaceTheme() == mode ? 16u : 0u) |
                    (_Settings.GetInterfacePalette() == L"catppuccin-latte" ? 32u : 0u);
                dialogCancel = !accepted && dialogPreview && ThemeManager::GetSelectedTheme() == mode &&
                    ThemeManager::GetNamedPalette() == INTERFACE_PALETTE_CATPPUCCIN_LATTE &&
                    _Settings.GetInterfaceTheme() == mode && _Settings.GetInterfacePalette() == L"catppuccin-latte";
            }
            passed = dialogCancel && passed;
            if(dialogCancel) {
                dialogAction = 1; dialogPreview = false;
                const UINT_PTR commitTimer = ::SetTimer(NULL, 0, 50, dialogTick);
                if(commitTimer) {
                    const bool accepted = ShowSettingsDialog(m_hWnd);
                    ::KillTimer(NULL, commitTimer);
                    dialogCommit = accepted && dialogPreview && _Settings.GetInterfaceTheme() == INTERFACE_THEME_LIGHT &&
                        _Settings.GetInterfacePalette() == L"sepia" && ThemeManager::GetNamedPalette() == INTERFACE_PALETTE_SEPIA;
                }
                if(dialogCommit) {
                    dialogAction = 2; dialogPreview = false;
                    const UINT_PTR reopenTimer = ::SetTimer(NULL, 0, 50, dialogTick);
                    if(reopenTimer) {
                        const bool accepted = ShowSettingsDialog(m_hWnd);
                        ::KillTimer(NULL, reopenTimer);
                        dialogReopen = !accepted && dialogPreview && _Settings.GetInterfaceTheme() == INTERFACE_THEME_LIGHT &&
                            _Settings.GetInterfacePalette() == L"sepia";
                    }
                }
                passed = dialogCommit && dialogReopen && passed;
                _Settings.SetInterfaceTheme(mode);
            }
        }
        passed = saveSelection() && passed;
        CStringA report;
        report.Format("core=%d\npage=%d\nmode-preview=%d\nmode-escape=%d\nmode-enter=%d\ndialog-cancel=%d\ndialog-commit=%d\ndialog-reopen=%d\ndialog-details=%u\ndialog-before-palette=%d\ndialog-after-palette=%d\nfocused=%d\nopened=%d\ndown=%d\ndropped-after-down=%d\nescape=%d\nselection-after-escape=%d\ntheme-after-escape=%d\nenter=%d\nselection-after-enter=%d\ntheme-after-enter=%d\nreturn=%d\ncopy=%d\nresult=%s\n", corePassed, pageCreated, modePreview, modeEscape, modeEnter, dialogCancel, dialogCommit, dialogReopen, dialogDetails, dialogBeforePalette, dialogAfterPalette, focused, opened, downPreview, droppedAfterDown, escaped, selectedAfterEscape, themeAfterEscape, entered, selectedAfterEnter, themeAfterEnter, returned, copiedOk, passed ? "pass" : "fail");
        WritePortableStateTestText(CString(DeploymentContext::DiagnosticsDirectory().c_str()) + L"portable-state-report.txt", report);
        PostMessage(WM_CLOSE); return;
    }
    if(IsFbeTestScenario(L"popular-palette-read")) {
        const auto persisted = ThemeManager::IsDarkModeSupported() ? INTERFACE_PALETTE_NORD : INTERFACE_PALETTE_SOLARIZED_LIGHT;
        const bool passed = _Settings.GetInterfacePalette() == ThemeManager::NamedPaletteId(persisted) &&
            ThemeManager::GetNamedPalette() == persisted && _Settings.GetInterfaceTheme() == INTERFACE_THEME_AUTOMATIC;
        WritePortableStateTestText(CString(DeploymentContext::DiagnosticsDirectory().c_str()) + L"portable-state-report.txt", passed ? "popular-palette-read=1\nresult=pass\n" : "popular-palette-read=0\nresult=fail\n");
        PostMessage(WM_CLOSE); return;
    }
    if(IsFbeTestScenario(L"custom-palette-settings-write")) {
        ThemeManager::CustomPalette custom;
        custom.id = L"restart-test"; custom.name = L"Restart test";
        custom.base = ThemeManager::CustomPaletteBase::Sepia;
        custom.present[THEME_COLOR_WINDOW] = true; custom.colors[THEME_COLOR_WINDOW] = RGB(17, 34, 51);
        std::wstring error;
        bool passed = ThemeManager::SaveCustomPaletteToProfile(custom, true, error);
        _Settings.SetInterfacePalette(L"custom:restart-test");
        passed = _Settings.GetInterfacePalette() == L"custom:restart-test" && _Settings.GetInterfacePaletteError().IsEmpty() &&
            ThemeManager::IsCustomPaletteActive() && ThemeManager::Color(THEME_COLOR_WINDOW) == RGB(17, 34, 51) && passed;
        CSettings candidate; candidate.SetDefaults(); candidate.SetInterfacePalette(L"custom:absent");
        passed = candidate.GetInterfacePalette() == L"custom:absent" && ThemeManager::IsCustomPaletteActive() && passed;
        _Settings.Save();
        WritePortableStateTestText(CString(DeploymentContext::DiagnosticsDirectory().c_str()) + L"portable-state-report.txt",
            passed ? "custom-palette-settings-write=1\nresult=pass\n" : "custom-palette-settings-write=0\nresult=fail\n");
        PostMessage(WM_CLOSE); return;
    }
    if(IsFbeTestScenario(L"complex-theme-transfer")) {
        wchar_t source[MAX_PATH] = {}, destination[MAX_PATH] = {};
        const auto sourceLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_THEME_TRANSFER_SOURCE", source, _countof(source));
        const auto destinationLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_THEME_TRANSFER_DESTINATION", destination, _countof(destination));
        const bool importing = sourceLength != 0;
        const CString id(L"paper-and-ink");
        const ComplexAppearanceComponent components[] = {ComplexAppearanceComponent::Body,
            ComplexAppearanceComponent::Description, ComplexAppearanceComponent::Xml, ComplexAppearanceComponent::Fonts};
        bool imported = !importing;
        CString detail;
        if(importing && sourceLength < _countof(source)) {
            CSettingsGeneralPage page;
            SettingsFileTransaction files;
            if(page.Create(m_hWnd) && page.StageComplexImport(source, detail) &&
                page.PrepareCommit(files, detail) && files.Commit()) {
                page.FinishCommit();
                for(const auto component : components) _Settings.SetComplexAppearanceId(component, id);
                imported = _Settings.TrySave(detail);
            }
            if(page.m_hWnd) page.DestroyWindow();
        }
        bool linked = std::all_of(std::begin(components), std::end(components), [&](const auto component) {
            return _Settings.GetComplexAppearanceId(component) == id;
        });
        ComplexThemes::Theme saved;
        std::wstring codecError;
        const bool loaded = ComplexThemes::LoadProfile(id.GetString(), saved, codecError);
        const auto* active = ComplexThemes::SelectVariant(saved, ComplexThemes::Appearance::System, ThemeManager::IsSystemDark());
        linked = linked && active && active->body && active->fonts && active->xml &&
            active->body->background == _Settings.GetColorBG() && active->fonts->bodySize == static_cast<int>(_Settings.GetFontSize()) &&
            _Settings.GetSrcFontSize() == _Settings.GetFontSize() && _Settings.GetDescriptionLayout() == L"modern" &&
            active->xml->colors[XML_SRC_STYLE_XML_TAG_NAME] == _Settings.XmlEditorConfig().colors[SourceEditorColorXmlTagName];
        const bool exported = destinationLength > 0 && destinationLength < _countof(destination) &&
            loaded && saved.light && saved.dark && ComplexThemes::Export(destination, saved, false, codecError);
        const bool passed = imported && linked && exported;
        CStringA report;
        report.Format("theme-mode=%s\ntheme-import=%d\ntheme-links=%d\ntheme-export=%d\nresult=%s\n",
            DeploymentContext::CurrentMode() == DeploymentContext::Mode::Portable ? "portable" : "installed",
            imported, linked, exported, passed ? "pass" : "fail");
        WritePortableStateTestText(CString(DeploymentContext::DiagnosticsDirectory().c_str()) + L"portable-state-report.txt", report);
        PostMessage(WM_CLOSE);
        return;
    }
    if(IsFbeTestScenario(L"custom-palette-manage")) {
        wchar_t measureDesigner[2] = {};
        if(::GetEnvironmentVariableW(L"FBE_NEXT_TEST_MEASURE_THEME_DESIGNER", measureDesigner, _countof(measureDesigner)) == 1 &&
            measureDesigner[0] == L'1') {
            CSettingsGeneralPage page;
            bool passed = page.Create(m_hWnd) != nullptr;
            CStringA report("repeat\tgdi\tuser\tprivate_bytes\r\n");
            if(passed) {
                page.MakeAppearanceOnly();
                for(int repeat = 0; repeat < 6; ++repeat) {
                    ::SetPropW(page.m_hWnd, L"FBE.PaletteManagerTest", reinterpret_cast<HANDLE>(23));
                    BOOL handled = FALSE;
                    page.OnManagePalettes(BN_CLICKED, IDC_PALETTE_MANAGE, nullptr, handled);
                    passed = ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerResult") == reinterpret_cast<HANDLE>(1) && passed;
                    ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerTest");
                    const HANDLE process = ::GetCurrentProcess();
                    PROCESS_MEMORY_COUNTERS_EX memory = {};
                    memory.cb = sizeof(memory);
                    passed = ::GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), memory.cb) && passed;
                    report.AppendFormat("%d\t%lu\t%lu\t%Iu\r\n", repeat, ::GetGuiResources(process, GR_GDIOBJECTS),
                        ::GetGuiResources(process, GR_USEROBJECTS), memory.PrivateUsage);
                }
                page.DestroyWindow();
            }
            report += passed ? "result=pass\r\n" : "result=fail\r\n";
            WritePortableStateTestText(CString(DeploymentContext::DiagnosticsDirectory().c_str()) + L"portable-state-report.txt", report);
            PostMessage(WM_CLOSE);
            return;
        }
        wchar_t clipboardOnly[2] = {};
        if(::GetEnvironmentVariableW(L"FBE_NEXT_TEST_THEME_CODE_CLIPBOARD", clipboardOnly, _countof(clipboardOnly)) == 1 &&
            clipboardOnly[0] == L'1') {
            ComplexThemes::Theme theme;
            theme.id = L"clipboard-test";
            theme.name = L"Тема для проверки";
            theme.author = L"Автор";
            theme.description = L"Проверка буфера обмена";
            theme.light.emplace().body.emplace().text = RGB(0x12, 0x34, 0x56);
            const CString path = U::GetSettingsDir() + L"theme-code-fixture.fbestyle";
            std::wstring exportError;
            CSettingsGeneralPage page;
            CString importError;
            UINT_PTR audit = 0;
            if(page.Create(m_hWnd) && ComplexThemes::Export(path, theme, false, exportError)) {
                if(page.StageComplexImport(path, importError)) {
                    ::SetPropW(page.m_hWnd, L"FBE.PaletteManagerTest", reinterpret_cast<HANDLE>(22));
                    BOOL handled = FALSE;
                    page.OnManagePalettes(BN_CLICKED, IDC_PALETTE_MANAGE, nullptr, handled);
                    audit = reinterpret_cast<UINT_PTR>(::RemovePropW(page.m_hWnd, L"FBE.ComplexCodeClipboardAudit"));
                    ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerTest");
                }
                ::DeleteFileW(path);
            }
            if(page.m_hWnd) page.DestroyWindow();
            const bool passed = audit == 31U;
            CStringA report;
            report.Format("theme-code-clipboard=%d\naudit=%Iu\nresult=%s\n", passed ? 1 : 0, audit, passed ? "pass" : "fail");
            WritePortableStateTestText(CString(DeploymentContext::DiagnosticsDirectory().c_str()) + L"portable-state-report.txt", report);
            PostMessage(WM_CLOSE);
            return;
        }
        bool passed = _Settings.GetInterfacePalette() == L"custom:restart-test" && ThemeManager::IsCustomPaletteActive();
        UINT_PTR dpiFailure = 0, dpiWidth = 0, dpiHeight = 0, dpiControl = 0, dpiTextWidth = 0, dpiTextHeight = 0, dpiBoxWidth = 0, dpiBoxHeight = 0;
        UINT_PTR dpiGdiBefore = 0, dpiGdiAfter = 0, dpiUserBefore = 0, dpiUserAfter = 0;
        bool hexPersisted = false, copyE2e = false;
        unsigned copySteps = 0, copyDialogSteps = 0, copyFontDetail = 0, resizeAudit = 0, toolbarCompare = 0;
        UINT_PTR builtinAudit = 0, customAudit = 0;
        UINT_PTR previewChecks = 0;
        UINT_PTR newThemeAudit = 0;
        bool directDesignerEntry = false;
        UINT_PTR liveTipDelay = 0;
        CStringA builtinDpiDetail;
        const bool dirtyBefore = DocChanged();
        CString bodyBefore;
        bool documentReady = false;
        try {
            if(m_doc && m_doc->m_body.Document() && m_doc->m_body.Document()->body) {
                bodyBefore = static_cast<LPCWSTR>(m_doc->m_body.Document()->body->outerHTML);
                documentReady = true;
            }
        } catch(const _com_error&) {}
        wchar_t referenceDirectory[MAX_PATH] = {};
        const DWORD referenceLength = ::GetEnvironmentVariableW(L"FBE_NEXT_THEME_REAL_FRAMES_DIR",
            referenceDirectory, _countof(referenceDirectory));
        if(documentReady && referenceLength > 0 && referenceLength < _countof(referenceDirectory)) {
            const EditorView originalView = m_editor_view_state.Current();
            const auto originalAppearance = ThemeManager::GetSelectedTheme();
            const auto originalPalette = ThemeManager::GetNamedPalette();
            ThemeManager::CustomPalette originalCustom;
            const bool hadCustom = ThemeManager::GetCustomPalette(originalCustom);
            if(ThemeManager::IsDarkModeSupported()) {
                ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK);
                ThemeManager::SetNamedPalette(INTERFACE_PALETTE_CATPPUCCIN_MOCHA);
                ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
            }
            const auto captureView = [&](EditorView view, LPCWSTR filename) {
                ShowView(view);
                if(m_editor_view_state.Current() != view) return false;
                ::RedrawWindow(m_hWnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
                RECT frame = {}, client = {};
                const HWND active = m_view.GetActiveWnd();
                if(!::GetWindowRect(m_hWnd, &frame) || !::GetClientRect(active, &client)) return false;
                CImage image;
                if(!image.Create(frame.right - frame.left, frame.bottom - frame.top, 24)) return false;
                HDC dc = image.GetDC();
                if(!dc) return false;
                ::SendMessageW(m_hWnd, WM_PRINT, reinterpret_cast<WPARAM>(dc),
                    PRF_NONCLIENT | PRF_CLIENT | PRF_ERASEBKGND | PRF_CHILDREN);
                POINT origin = {};
                ::ClientToScreen(active, &origin);
                const int saved = ::SaveDC(dc);
                if(saved) {
                    ::SetViewportOrgEx(dc, origin.x - frame.left, origin.y - frame.top, nullptr);
                    ::IntersectClipRect(dc, 0, 0, client.right, client.bottom);
                    if(view == SOURCE) {
                        ::SendMessageW(active, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
                    } else {
                        // The live MSHTML control can supply its document drawing without a compositor.
                        const auto html = m_doc->m_body.Document();
                        const CComQIPtr<IViewObject> rendering(html.GetInterfacePtr());
                        if(rendering) {
                            const RECTL bounds = {0, 0, client.right, client.bottom};
                            rendering->Draw(DVASPECT_CONTENT, -1, nullptr, nullptr, nullptr, dc, &bounds, nullptr, nullptr, 0);
                        }
                    }
                    ::RestoreDC(dc, saved);
                }
                image.ReleaseDC();
                return SUCCEEDED(image.Save(CString(referenceDirectory) + L"\\" + filename));
            };
            const bool descriptionFrame = captureView(DESC, L"fbe-description.png");
            const bool bodyFrame = captureView(BODY, L"fbe-body.png");
            const bool sourceFrame = captureView(SOURCE, L"fbe-xml.png");
            ShowView(originalView);
            ThemeManager::SetSelectedTheme(originalAppearance);
            if(hadCustom) ThemeManager::SetCustomPalette(originalCustom);
            else ThemeManager::SetNamedPalette(originalPalette);
            ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
            CStringA referenceReport;
            referenceReport.Format("description=%d\nbody=%d\nxml=%d\n", descriptionFrame, bodyFrame, sourceFrame);
            WritePortableStateTestText(CString(referenceDirectory) + L"\\capture.txt", referenceReport);
        }
        ThemeManager::CustomPalette original, stored; std::wstring error;
        passed = ThemeManager::LoadCustomPaletteFromProfile(L"restart-test", original, error) && passed;
        bool settingsDesignerPassed = false;
        {
            CSettingsDlg settings;
            if(settings.Create(m_hWnd)) {
                const auto findControl = [&](int id) {
                    struct Control { int id; HWND window; } control{id, NULL};
                    ::EnumChildWindows(settings.m_hWnd, [](HWND window, LPARAM data) -> BOOL {
                        auto& target = *reinterpret_cast<Control*>(data);
                        if(::GetDlgCtrlID(window) != target.id) return TRUE;
                        target.window = window;
                        return FALSE;
                    }, reinterpret_cast<LPARAM>(&control));
                    return control.window;
                };
                const HWND navigation = settings.GetDlgItem(IDC_SETTINGS_NAV);
                const HWND manage = findControl(IDC_PALETTE_MANAGE);
                const HWND xmlFont = findControl(IDC_SRCFONT);
                if(navigation && manage && xmlFont) {
                    const auto appearance = static_cast<WPARAM>(SettingsPageId::Appearance);
                    ::SendMessageW(navigation, LB_SETCURSEL, appearance, 0);
                    settings.SendMessage(WM_COMMAND, MAKEWPARAM(IDC_SETTINGS_NAV, LBN_SELCHANGE), reinterpret_cast<LPARAM>(navigation));
                    const bool pagesDeferred = !findControl(IDC_NBSP_CHAR) && ::SendMessageW(xmlFont, CB_GETCOUNT, 0, 0) == 0;
                    const HWND page = ::GetParent(manage);
                    ::SetPropW(page, L"FBE.PaletteManagerTest", reinterpret_cast<HANDLE>(23));
                    ::SendMessageW(page, WM_COMMAND, MAKEWPARAM(IDC_PALETTE_MANAGE, BN_CLICKED), reinterpret_cast<LPARAM>(manage));
                    ::RemovePropW(page, L"FBE.PaletteManagerTest");
                    settingsDesignerPassed = ::RemovePropW(page, L"FBE.PaletteManagerResult") == reinterpret_cast<HANDLE>(1) &&
                        pagesDeferred && findControl(IDC_NBSP_CHAR) && ::SendMessageW(xmlFont, CB_GETCOUNT, 0, 0) > 0;
                }
                settings.DestroyWindow();
            }
        }
        passed = settingsDesignerPassed && passed;
        {
            CSettingsGeneralPage page;
            passed = page.Create(m_hWnd) != NULL && passed;
            if(page.m_hWnd) {
                page.MakeAppearanceOnly(); BOOL handled = FALSE;
                HWND mainSize = page.GetDlgItem(IDC_MAIN_TOOLBAR_ICON_SIZE), scriptSize = page.GetDlgItem(IDC_SCRIPT_ICON_SIZE);
                auto previewHeight = [&]() {
                    RECT bounds = {}; ::GetWindowRect(page.GetDlgItem(IDC_APPEARANCE_ICON_PREVIEW), &bounds);
                    return bounds.bottom - bounds.top;
                };
                ::SendMessageW(mainSize, CB_SETCURSEL, 0, 0); ::SendMessageW(scriptSize, CB_SETCURSEL, 0, 0);
                page.OnIconPreviewChanged(CBN_SELCHANGE, IDC_MAIN_TOOLBAR_ICON_SIZE, mainSize, handled);
                const int baseHeight = previewHeight();
                ::SendMessageW(mainSize, CB_SETCURSEL, 3, 0);
                page.OnIconPreviewChanged(CBN_SELCHANGE, IDC_MAIN_TOOLBAR_ICON_SIZE, mainSize, handled);
                const int mainHeight = previewHeight();
                ::SendMessageW(mainSize, CB_SETCURSEL, 0, 0); ::SendMessageW(scriptSize, CB_SETCURSEL, 3, 0);
                page.OnIconPreviewChanged(CBN_SELCHANGE, IDC_SCRIPT_ICON_SIZE, scriptSize, handled);
                const int scriptHeight = previewHeight();
                passed = baseHeight > 0 && mainHeight > baseHeight && scriptHeight > baseHeight &&
                    abs(mainHeight - scriptHeight) <= 1 && ::SendMessageW(mainSize, CB_GETCURSEL, 0, 0) == 0 && passed;
                // Compare the six rendered preview icons with the ImageList
                // actually attached to the editor's command toolbar.
                const UINT dpi = UiMetrics::DpiForWindow(m_hWnd);
                const int oldMainSize = _Settings.GetMainToolbarIconSize();
                HDC screen = ::GetDC(m_hWnd);
                HDC previewDc = screen ? ::CreateCompatibleDC(screen) : NULL;
                HDC referenceDc = screen ? ::CreateCompatibleDC(screen) : NULL;
                const int canvasWidth = UiMetrics::ScaleForDpi(400, dpi), canvasHeight = UiMetrics::ScaleForDpi(150, dpi);
                HBITMAP previewBitmap = screen ? ::CreateCompatibleBitmap(screen, canvasWidth, canvasHeight) : NULL;
                HBITMAP referenceBitmap = screen ? ::CreateCompatibleBitmap(screen, canvasWidth, canvasHeight) : NULL;
                HGDIOBJ oldPreviewBitmap = previewDc && previewBitmap ? ::SelectObject(previewDc, previewBitmap) : NULL;
                HGDIOBJ oldReferenceBitmap = referenceDc && referenceBitmap ? ::SelectObject(referenceDc, referenceBitmap) : NULL;
                for(int index = 0; index < 4 && oldPreviewBitmap && oldReferenceBitmap; ++index) {
                    const int sizes[] = {16, 20, 24, 32}; const int size = sizes[index];
                    _Settings.SetMainToolbarIconSize(size);
                    if(!RebuildCommandToolbarImages(dpi)) continue;
                    ::SendMessageW(mainSize, CB_SETCURSEL, index, 0); ::SendMessageW(scriptSize, CB_SETCURSEL, 0, 0);
                    DRAWITEMSTRUCT draw = {}; draw.CtlType = ODT_STATIC; draw.CtlID = IDC_APPEARANCE_ICON_PREVIEW;
                    draw.hDC = previewDc; draw.rcItem = {0, 0, canvasWidth, canvasHeight};
                    page.OnDrawThemeItem(WM_DRAWITEM, 0, reinterpret_cast<LPARAM>(&draw), handled);
                    const int pixels = UiMetrics::ScaleForDpi(size, dpi), pad = UiMetrics::ScaleForDpi(5, dpi);
                    const int top = UiMetrics::ScaleForDpi(22, dpi) + UiMetrics::ScaleForDpi(10, dpi) / 2;
                    HIMAGELIST images = reinterpret_cast<HIMAGELIST>(m_CmdToolbar.SendMessage(TB_GETIMAGELIST));
                    bool equal = images && ::ImageList_GetImageCount(images) >= 6;
                    for(int icon = 0; icon < 6 && equal; ++icon) {
                        const int left = pad + icon * (pixels + pad);
                        const COLORREF background = icon == 4 ? ThemeManager::Color(THEME_COLOR_PRESSED) :
                            ::GetPixel(previewDc, canvasWidth - pad * 2, top);
                        HBRUSH brush = ::CreateSolidBrush(background); RECT rect = {left, top, left + pixels, top + pixels};
                        if(!brush) { equal = false; break; }
                        ::FillRect(referenceDc, &rect, brush); ::DeleteObject(brush);
                        equal = ::ImageList_Draw(images, icon, referenceDc, left, top, ILD_TRANSPARENT) != FALSE;
                        for(int y = top; y < top + pixels && equal; ++y) for(int x = left; x < left + pixels; ++x)
                            if(::GetPixel(previewDc, x, y) != ::GetPixel(referenceDc, x, y)) { equal = false; break; }
                    }
                    if(equal) toolbarCompare |= 1U << index;
                }
                _Settings.SetMainToolbarIconSize(oldMainSize);
                const bool restoredToolbar = RebuildCommandToolbarImages(dpi);
                if(oldPreviewBitmap) ::SelectObject(previewDc, oldPreviewBitmap);
                if(oldReferenceBitmap) ::SelectObject(referenceDc, oldReferenceBitmap);
                if(previewBitmap) ::DeleteObject(previewBitmap); if(referenceBitmap) ::DeleteObject(referenceBitmap);
                if(previewDc) ::DeleteDC(previewDc); if(referenceDc) ::DeleteDC(referenceDc); if(screen) ::ReleaseDC(m_hWnd, screen);
                passed = toolbarCompare == 15U && restoredToolbar && passed;
                page.CancelChanges(); page.DestroyWindow();
            }
        }
        {
            CSettingsGeneralPage page;
            passed = page.Create(m_hWnd) != NULL && passed;
            if(page.m_hWnd) {
                HWND palette = page.GetDlgItem(IDC_INTERFACE_PALETTE); BOOL handled = FALSE;
                const int initial = CSettingsGeneralPage::RowForPalette(INTERFACE_PALETTE_CATPPUCCIN_MOCHA);
                ::SendMessageW(palette, CB_SETCURSEL, initial, 0);
                page.OnInterfacePaletteChanged(CBN_SELCHANGE, IDC_INTERFACE_PALETTE, palette, handled);
                const HWND manage = page.GetDlgItem(IDC_PALETTE_MANAGE);
                ::SetPropW(page.m_hWnd, L"FBE.PaletteManagerTest", reinterpret_cast<HANDLE>(24));
                ::SendMessageW(page.m_hWnd, WM_COMMAND, MAKEWPARAM(IDC_PALETTE_MANAGE, BN_CLICKED), reinterpret_cast<LPARAM>(manage));
                directDesignerEntry =
                    reinterpret_cast<UINT_PTR>(::RemovePropW(page.m_hWnd, L"FBE.PaletteDirectEntryResult")) == 1 &&
                    ::SendMessageW(palette, CB_GETCURSEL, 0, 0) == initial;
                passed = directDesignerEntry && passed;
                page.CancelChanges(); page.DestroyWindow();
            }
        }
        {
            CSettingsGeneralPage page;
            passed = page.Create(m_hWnd) != NULL && passed;
            if(page.m_hWnd) {
                HWND palette = page.GetDlgItem(IDC_INTERFACE_PALETTE); BOOL handled = FALSE;
                ::SendMessageW(palette, CB_SETCURSEL, INTERFACE_PALETTE_CLASSIC, 0);
                page.OnInterfacePaletteChanged(CBN_SELCHANGE, IDC_INTERFACE_PALETTE, palette, handled);
                ::SetPropW(page.m_hWnd, L"FBE.PaletteManagerTest", reinterpret_cast<HANDLE>(1));
                page.OnManagePalettes(BN_CLICKED, IDC_PALETTE_MANAGE, NULL, handled);
                builtinAudit = reinterpret_cast<UINT_PTR>(::RemovePropW(page.m_hWnd, L"FBE.PaletteInteractionAudit"));
                const auto failedDpi = reinterpret_cast<UINT_PTR>(::RemovePropW(page.m_hWnd, L"FBE.PaletteDpiFailure"));
                if(failedDpi) {
                    const auto metric = [&](LPCWSTR name) {
                        return reinterpret_cast<UINT_PTR>(::RemovePropW(page.m_hWnd, name));
                    };
                    builtinDpiDetail.Format("built-in-dpi-failure=%Iu work=%Iu frame=%Iux%Iu control=%Iu text=%Iux%Iu box=%Iux%Iu\n",
                        failedDpi, metric(L"FBE.PaletteDpiWorkWidth"), metric(L"FBE.PaletteDpiWidth"), metric(L"FBE.PaletteDpiHeight"),
                        metric(L"FBE.PaletteDpiControl"), metric(L"FBE.PaletteDpiTextWidth"), metric(L"FBE.PaletteDpiTextHeight"),
                        metric(L"FBE.PaletteDpiBoxWidth"), metric(L"FBE.PaletteDpiBoxHeight"));
                }
                passed = reinterpret_cast<ULONG_PTR>(::GetPropW(page.m_hWnd, L"FBE.PaletteManagerResult")) == 1 &&
                    ThemeManager::IsCustomPaletteActive() && passed;
                ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerTest");
                ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerResult");
                page.CancelChanges(); page.DestroyWindow();
            }
        }
        {
            CSettingsGeneralPage page;
            passed = page.Create(m_hWnd) != NULL && passed;
            if(page.m_hWnd) {
                HWND palette = page.GetDlgItem(IDC_INTERFACE_PALETTE); BOOL handled = FALSE;
                ::SendMessageW(palette, CB_SETCURSEL, CSettingsGeneralPage::RowForPalette(INTERFACE_PALETTE_SOLARIZED_LIGHT), 0);
                page.OnInterfacePaletteChanged(CBN_SELCHANGE, IDC_INTERFACE_PALETTE, palette, handled);
                const LRESULT before = ::SendMessageW(palette, CB_GETCOUNT, 0, 0);
                CString existingName;
                CComboBox paletteCombo(palette);
                paletteCombo.GetLBText(paletteCombo.GetCurSel(), existingName);
                CString duplicateName(existingName); duplicateName.MakeUpper();
                const bool invalidNamesRejected = !page.StagePaletteCopy(L"") && !page.StagePaletteCopy(L"   ") &&
                    !page.StagePaletteCopy(duplicateName) && ::SendMessageW(palette, CB_GETCOUNT, 0, 0) == before;
                passed = invalidNamesRejected && passed;
                ::SetPropW(page.m_hWnd, L"FBE.PaletteManagerTest", reinterpret_cast<HANDLE>(6));
                page.OnManagePalettes(BN_CLICKED, IDC_PALETTE_MANAGE, NULL, handled);
                passed = reinterpret_cast<ULONG_PTR>(::GetPropW(page.m_hWnd, L"FBE.PaletteManagerResult")) == 1 &&
                    ::SendMessageW(palette, CB_GETCOUNT, 0, 0) == before && passed;
                ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerResult");
                ::SetPropW(page.m_hWnd, L"FBE.PaletteManagerTest", reinterpret_cast<HANDLE>(4));
                page.OnManagePalettes(BN_CLICKED, IDC_PALETTE_MANAGE, NULL, handled);
                passed = reinterpret_cast<ULONG_PTR>(::GetPropW(page.m_hWnd, L"FBE.PaletteManagerResult")) == 1 &&
                    ::SendMessageW(palette, CB_GETCOUNT, 0, 0) == before && passed;
                ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerTest");
                ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerResult");
                page.CancelChanges(); page.DestroyWindow();
            }
        }
        {
            CSettingsGeneralPage page;
            passed = page.Create(m_hWnd) != NULL && passed;
            if(page.m_hWnd) {
                HWND palette = page.GetDlgItem(IDC_INTERFACE_PALETTE); BOOL handled = FALSE;
                ::SendMessageW(palette, CB_SETCURSEL, CSettingsGeneralPage::RowForPalette(INTERFACE_PALETTE_SOLARIZED_LIGHT), 0);
                page.OnInterfacePaletteChanged(CBN_SELCHANGE, IDC_INTERFACE_PALETTE, palette, handled);
                ::SetPropW(page.m_hWnd, L"FBE.PaletteManagerTest", reinterpret_cast<HANDLE>(5));
                page.OnManagePalettes(BN_CLICKED, IDC_PALETTE_MANAGE, NULL, handled);
                const bool edited = reinterpret_cast<ULONG_PTR>(::GetPropW(page.m_hWnd, L"FBE.PaletteManagerResult")) == 1;
                copyDialogSteps = static_cast<unsigned>(reinterpret_cast<UINT_PTR>(::GetPropW(page.m_hWnd, L"FBE.PaletteCopySteps")));
                copyFontDetail = static_cast<unsigned>(reinterpret_cast<UINT_PTR>(::GetPropW(page.m_hWnd, L"FBE.PaletteCopyFontDetail")));
                ::RemovePropW(page.m_hWnd, L"FBE.PaletteCopySteps");
                ::RemovePropW(page.m_hWnd, L"FBE.PaletteCopyFontDetail");
                ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerTest");
                ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerResult");
                ThemeManager::CustomPalette draft; const bool staged = page.GetStagedCustomPalette(draft);
                std::wstring detail; ThemeManager::CustomPalette readBack;
                const bool notYetSaved = staged && !ThemeManager::LoadCustomPaletteFromProfile(draft.id, readBack, detail);
                SettingsFileTransaction files; CString errorText;
                const bool prepared = staged && page.PrepareCommit(files, errorText);
                if(prepared) page.Commit();
                const bool saved = prepared && files.Commit();
                if(saved) page.FinishCommit();
                const bool reloaded = saved && ThemeManager::LoadCustomPaletteFromProfile(draft.id, readBack, detail) &&
                    readBack.name == L"Моя Solarized" && readBack.author == L"Автор Solarized" &&
                    readBack.description == L"Первая строка\nВторая строка" && readBack.present[THEME_COLOR_WINDOW] &&
                    readBack.colors[THEME_COLOR_WINDOW] == RGB(0x21,0x43,0x65) && readBack.present[THEME_COLOR_ACCENT] &&
                    readBack.colors[THEME_COLOR_ACCENT] == RGB(0xA1,0xB2,0xC3);
                page.DestroyWindow();
                CSettingsGeneralPage reopened; const bool openedAgain = reopened.Create(m_hWnd) != NULL;
                ThemeManager::CustomPalette reopenedPalette;
                const bool selectedAgain = openedAgain && reopened.GetStagedCustomPalette(reopenedPalette) &&
                    reopenedPalette.id == draft.id && reopenedPalette.colors[THEME_COLOR_WINDOW] == RGB(0x21,0x43,0x65) &&
                    reopenedPalette.colors[THEME_COLOR_ACCENT] == RGB(0xA1,0xB2,0xC3) &&
                    reopenedPalette.author == readBack.author && reopenedPalette.description == readBack.description;
                if(openedAgain) { reopened.CancelChanges(); reopened.DestroyWindow(); }
                _Settings.SetInterfacePalette(L"custom:restart-test");
                const bool removed = !saved || ThemeManager::DeleteCustomPaletteFromProfile(draft.id, detail);
                copySteps = (edited ? 1U : 0U) | (staged ? 2U : 0U) | (notYetSaved ? 4U : 0U) |
                    (saved ? 8U : 0U) | (reloaded ? 16U : 0U) | (selectedAgain ? 32U : 0U) | (removed ? 64U : 0U);
                copyE2e = edited && staged && notYetSaved && saved && reloaded && selectedAgain && removed;
                passed = copyE2e && passed;
            }
        }
        {
            CSettingsGeneralPage page;
            CSettingsEditorPage editor;
            CSettingsSourcePage sourcePage;
            passed = page.Create(m_hWnd) != NULL && passed;
            passed = editor.Create(m_hWnd) != NULL && passed;
            passed = sourcePage.Create(m_hWnd) != NULL && passed;
            if(page.m_hWnd && editor.m_hWnd && sourcePage.m_hWnd) {
                page.BindEditorPage(editor);
                page.BindSourcePage(sourcePage);
                const auto bodyColorsBefore = editor.BodyColorSettings();
                const auto sourceColorsBefore = sourcePage.SelectedColorOverrides();
                const COLORREF before = ThemeManager::Color(THEME_COLOR_WINDOW);
                ::SetPropW(page.m_hWnd, L"FBE.PaletteManagerTest", reinterpret_cast<HANDLE>(2));
                BOOL handled = FALSE; page.OnManagePalettes(BN_CLICKED, IDC_PALETTE_MANAGE, NULL, handled);
                dpiFailure = reinterpret_cast<UINT_PTR>(::GetPropW(page.m_hWnd, L"FBE.PaletteDpiFailure"));
                dpiWidth = reinterpret_cast<UINT_PTR>(::GetPropW(page.m_hWnd, L"FBE.PaletteDpiWidth"));
                dpiHeight = reinterpret_cast<UINT_PTR>(::GetPropW(page.m_hWnd, L"FBE.PaletteDpiHeight"));
                dpiControl = reinterpret_cast<UINT_PTR>(::GetPropW(page.m_hWnd, L"FBE.PaletteDpiControl"));
                dpiTextWidth = reinterpret_cast<UINT_PTR>(::GetPropW(page.m_hWnd, L"FBE.PaletteDpiTextWidth")); dpiTextHeight = reinterpret_cast<UINT_PTR>(::GetPropW(page.m_hWnd, L"FBE.PaletteDpiTextHeight"));
                dpiBoxWidth = reinterpret_cast<UINT_PTR>(::GetPropW(page.m_hWnd, L"FBE.PaletteDpiBoxWidth")); dpiBoxHeight = reinterpret_cast<UINT_PTR>(::GetPropW(page.m_hWnd, L"FBE.PaletteDpiBoxHeight"));
                dpiGdiBefore = reinterpret_cast<UINT_PTR>(::GetPropW(page.m_hWnd, L"FBE.PaletteGdiBefore")); dpiGdiAfter = reinterpret_cast<UINT_PTR>(::GetPropW(page.m_hWnd, L"FBE.PaletteGdiAfter"));
                dpiUserBefore = reinterpret_cast<UINT_PTR>(::GetPropW(page.m_hWnd, L"FBE.PaletteUserBefore")); dpiUserAfter = reinterpret_cast<UINT_PTR>(::GetPropW(page.m_hWnd, L"FBE.PaletteUserAfter"));
                customAudit = reinterpret_cast<UINT_PTR>(::RemovePropW(page.m_hWnd, L"FBE.PaletteInteractionAudit"));
                resizeAudit = static_cast<unsigned>(reinterpret_cast<UINT_PTR>(::GetPropW(page.m_hWnd, L"FBE.PaletteResizeAudit")));
                ::RemovePropW(page.m_hWnd, L"FBE.PaletteResizeAudit");
                previewChecks = reinterpret_cast<UINT_PTR>(::RemovePropW(page.m_hWnd, L"FBE.PalettePreviewChecks"));
                liveTipDelay = reinterpret_cast<UINT_PTR>(::RemovePropW(page.m_hWnd, L"FBE.PaletteLiveTipDelay"));
                passed = reinterpret_cast<ULONG_PTR>(::GetPropW(page.m_hWnd, L"FBE.PaletteManagerResult")) == 1 &&
                    ThemeManager::Color(THEME_COLOR_WINDOW) == before && ThemeManager::IsCustomPaletteActive() &&
                    editor.BodyColorSettings().foreground == bodyColorsBefore.foreground &&
                    editor.BodyColorSettings().background == bodyColorsBefore.background &&
                    sourcePage.SelectedColorOverrides() == sourceColorsBefore && passed;
                ::RemovePropW(page.m_hWnd, L"FBE.PaletteDpiFailure");
                ::RemovePropW(page.m_hWnd, L"FBE.PaletteDpiWidth"); ::RemovePropW(page.m_hWnd, L"FBE.PaletteDpiHeight"); ::RemovePropW(page.m_hWnd, L"FBE.PaletteDpiControl");
                ::RemovePropW(page.m_hWnd, L"FBE.PaletteDpiTextWidth"); ::RemovePropW(page.m_hWnd, L"FBE.PaletteDpiTextHeight"); ::RemovePropW(page.m_hWnd, L"FBE.PaletteDpiBoxWidth"); ::RemovePropW(page.m_hWnd, L"FBE.PaletteDpiBoxHeight");
                ::RemovePropW(page.m_hWnd, L"FBE.PaletteGdiBefore"); ::RemovePropW(page.m_hWnd, L"FBE.PaletteGdiAfter"); ::RemovePropW(page.m_hWnd, L"FBE.PaletteUserBefore"); ::RemovePropW(page.m_hWnd, L"FBE.PaletteUserAfter");
                ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerTest");
                ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerResult");
                page.CancelChanges();
            }
            if(page.m_hWnd) page.DestroyWindow();
            if(editor.m_hWnd) editor.DestroyWindow();
            if(sourcePage.m_hWnd) sourcePage.DestroyWindow();
        }
        {
            CSettingsGeneralPage page;
            if(page.Create(m_hWnd)) {
                ::SetPropW(page.m_hWnd, L"FBE.PaletteManagerTest", reinterpret_cast<HANDLE>(25));
                BOOL handled = FALSE;
                page.OnManagePalettes(BN_CLICKED, IDC_PALETTE_MANAGE, nullptr, handled);
                newThemeAudit = reinterpret_cast<UINT_PTR>(::RemovePropW(page.m_hWnd, L"FBE.PaletteNewThemeAudit"));
                page.CancelChanges();
                page.DestroyWindow();
            }
            passed = newThemeAudit == 3 && passed;
        }
        {
            CSettingsGeneralPage page;
            passed = page.Create(m_hWnd) != NULL && passed;
            if(page.m_hWnd) {
                HWND list = page.GetDlgItem(IDC_INTERFACE_PALETTE);
                const int originalRow = static_cast<int>(::SendMessageW(list, CB_GETCURSEL, 0, 0));
                const CString suggested = page.SuggestedPaletteCopyName();
                passed = !suggested.IsEmpty() && page.StagePaletteCopy(suggested) && passed;
                const int row = static_cast<int>(::SendMessageW(list, CB_GETCURSEL, 0, 0));
                wchar_t label[256] = {};
                if(row >= 0) ::SendMessageW(list, CB_GETLBTEXT, row, reinterpret_cast<LPARAM>(label));
                ::SendMessageW(list, CB_SETCURSEL, originalRow, 0);
                passed = page.SuggestedPaletteCopyName() == suggested + L" 2" && passed;
                ::SendMessageW(list, CB_SETCURSEL, row, 0);
                passed = row >= 0 && suggested == label && page.StagePaletteDelete() && passed;
                SettingsFileTransaction files; CString detail;
                passed = page.PrepareCommit(files, detail) && files.Commit() && page.CancelChanges() &&
                    ThemeManager::ListCustomPalettesInProfile().size() == 1 && passed;
                page.DestroyWindow();
            }
        }
        {
            CSettingsGeneralPage page;
            CSettingsEditorPage editor;
            CSettingsSourcePage sourcePage;
            passed = page.Create(m_hWnd) != NULL && passed;
            passed = editor.Create(m_hWnd) != NULL && passed;
            passed = sourcePage.Create(m_hWnd) != NULL && passed;
            if(page.m_hWnd && editor.m_hWnd && sourcePage.m_hWnd) {
                page.BindEditorPage(editor);
                page.BindSourcePage(sourcePage);
                const DWORD storedBodyBackground = _Settings.GetColorBG();
                const DWORD storedXmlTag = _Settings.HasXmlSrcCustomColor(XML_SRC_COLOR_TAG) ?
                    _Settings.GetXmlSrcColor(XML_SRC_COLOR_TAG) : XML_SRC_COLOR_DEFAULT;
                const DWORD effectiveXmlTag = _Settings.GetXmlSrcStyleColor(XML_SRC_STYLE_XML_TAG_NAME);
                ::SetPropW(page.m_hWnd, L"FBE.PaletteManagerTest", reinterpret_cast<HANDLE>(3));
                BOOL handled = FALSE; page.OnManagePalettes(BN_CLICKED, IDC_PALETTE_MANAGE, NULL, handled);
                const bool staged = reinterpret_cast<ULONG_PTR>(::GetPropW(page.m_hWnd, L"FBE.PaletteManagerResult")) == 1;
                ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerTest"); ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerResult");
                const bool unchangedOnDisk = ThemeManager::LoadCustomPaletteFromProfile(original.id, stored, error) &&
                    stored.present[THEME_COLOR_CONTROL] == original.present[THEME_COLOR_CONTROL] &&
                    (!original.present[THEME_COLOR_CONTROL] || stored.colors[THEME_COLOR_CONTROL] == original.colors[THEME_COLOR_CONTROL]);
                SettingsFileTransaction files; CString detail;
                const bool prepared = page.PrepareCommit(files, detail);
                if(prepared) page.Commit();
                const bool committed = prepared && files.Commit();
                if(committed) page.FinishCommit();
                hexPersisted = staged && unchangedOnDisk && committed && ThemeManager::LoadCustomPaletteFromProfile(original.id, stored, error) &&
                    stored.present[THEME_COLOR_CONTROL] && stored.colors[THEME_COLOR_CONTROL] == RGB(0x42,0x68,0x91) &&
                    ThemeManager::Color(THEME_COLOR_CONTROL) == RGB(0x42,0x68,0x91);
                if(!ThemeManager::IsHighContrast()) {
                    passed = editor.BodyColorSettings().background == RGB(0xA0,0xB1,0xC2) &&
                        _Settings.GetColorBG() == storedBodyBackground && passed;
                    editor.Commit();
                    passed = _Settings.GetColorBG() == RGB(0xA0,0xB1,0xC2) && passed;
                    _Settings.SetColorBG(storedBodyBackground);
                    passed = sourcePage.SelectedColorOverrides()[XML_SRC_COLOR_TAG] == RGB(0x62,0x49,0xA2) &&
                        _Settings.GetXmlSrcStyleColor(XML_SRC_STYLE_XML_TAG_NAME) == effectiveXmlTag && passed;
                    sourcePage.Commit();
                    passed = _Settings.GetXmlSrcStyleColor(XML_SRC_STYLE_XML_TAG_NAME) == RGB(0x62,0x49,0xA2) && passed;
                    _Settings.SetXmlSrcColor(XML_SRC_COLOR_TAG, storedXmlTag);
                }
                passed = hexPersisted && passed;
            }
            if(page.m_hWnd) page.DestroyWindow();
            if(editor.m_hWnd) editor.DestroyWindow();
            if(sourcePage.m_hWnd) sourcePage.DestroyWindow();
        }
        {
            CSettingsGeneralPage page;
            passed = page.Create(m_hWnd) != NULL && passed;
            if(page.m_hWnd) {
                passed = ::IsWindowEnabled(page.GetDlgItem(IDC_PALETTE_RENAME)) && ::IsWindowEnabled(page.GetDlgItem(IDC_PALETTE_DELETE)) &&
                    !page.StagePaletteRename(L"") && page.StagePaletteRename(L"Renamed") && passed;
                passed = !page.StagePaletteDetails(L"Renamed", std::wstring(101, L'A'), L"") &&
                    page.StagePaletteDetails(L"Renamed", L"Автор", L"Первая строка\nВторая строка") && passed;
                passed = ThemeManager::LoadCustomPaletteFromProfile(original.id, stored, error) &&
                    stored.name == original.name && stored.author.empty() && stored.description.empty() && passed;
                { SettingsFileTransaction files; CString detail; passed = page.PrepareCommit(files, detail) && passed; }
                passed = page.CancelChanges() && ThemeManager::LoadCustomPaletteFromProfile(original.id, stored, error) && stored.name == original.name && passed;
                page.DestroyWindow();
            }
        }
        {
            CSettingsGeneralPage page;
            passed = page.Create(m_hWnd) != NULL && passed;
            if(page.m_hWnd) {
                passed = page.StagePaletteDetails(L"Renamed", L"Автор \"Темы\"", L"Первая строка\nВторая строка \\") && passed;
                SettingsFileTransaction files; CString detail;
                passed = page.PrepareCommit(files, detail) && passed; page.Commit(); passed = files.Commit() && passed; page.FinishCommit();
                passed = _Settings.GetInterfacePalette() == L"custom:restart-test" && ThemeManager::LoadCustomPaletteFromProfile(original.id, stored, error) &&
                    stored.id == original.id && stored.name == L"Renamed" && stored.colors[THEME_COLOR_WINDOW] == original.colors[THEME_COLOR_WINDOW] &&
                    stored.author == L"Автор \"Темы\"" && stored.description == L"Первая строка\nВторая строка \\" &&
                    stored.colors[THEME_COLOR_CONTROL] == RGB(0x42,0x68,0x91) && passed;
                page.DestroyWindow();
            }
        }
        {
            CSettingsGeneralPage page;
            passed = page.Create(m_hWnd) != NULL && passed;
            if(page.m_hWnd) {
                passed = page.StagePaletteDelete() && ThemeManager::IsCustomPaletteActive() &&
                    !::IsWindowEnabled(page.GetDlgItem(IDC_PALETTE_DELETE)) && ThemeManager::LoadCustomPaletteFromProfile(original.id, stored, error) && passed;
                passed = page.CancelChanges() && ThemeManager::IsCustomPaletteActive() && ThemeManager::LoadCustomPaletteFromProfile(original.id, stored, error) && stored.name == L"Renamed" && passed;
                page.DestroyWindow();
            }
        }
        {
            CSettingsGeneralPage page;
            passed = page.Create(m_hWnd) != NULL && passed;
            if(page.m_hWnd) {
                passed = page.StagePaletteDelete() && passed;
                SettingsFileTransaction files; CString detail;
                passed = page.PrepareCommit(files, detail) && passed;
                const CString existing = CString(DeploymentContext::DiagnosticsDirectory().c_str()) + L"delete-rollback-probe.txt";
                passed = WritePortableStateTestText(existing, "existing") && passed;
                files.Add(existing, CString(), true);
                passed = !files.Commit() && !files.RollbackFailed() && ThemeManager::LoadCustomPaletteFromProfile(original.id, stored, error) && stored.name == L"Renamed" && passed;
                passed = page.CancelChanges() && passed;
                page.DestroyWindow();
            }
        }
        {
            CSettingsGeneralPage page;
            passed = page.Create(m_hWnd) != NULL && passed;
            if(page.m_hWnd) {
                passed = page.StagePaletteDelete() && passed;
                SettingsFileTransaction files; CString detail;
                passed = page.PrepareCommit(files, detail) && passed; page.Commit(); passed = files.Commit() && passed; page.FinishCommit();
                passed = _Settings.GetInterfacePalette() == L"classic" && !ThemeManager::LoadCustomPaletteFromProfile(original.id, stored, error) && passed;
                page.DestroyWindow();
            }
        }
        passed = ThemeManager::SaveCustomPaletteToProfile(original, false, error) && passed;
        _Settings.SetInterfacePalette(L"custom:restart-test"); _Settings.Save();
        // Exercise the actual copy dialog under the other interface theme too.
        // Mode 6 dismisses it with Escape and audits its inherited font and
        // localized action labels without leaving a staged palette behind.
        bool darkCopyPassed = !ThemeManager::IsDarkModeSupported();
        if(ThemeManager::IsDarkModeSupported()) {
            const InterfaceTheme savedTheme = ThemeManager::GetSelectedTheme();
            ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK);
            const bool darkPalette = ThemeManager::SetNamedPalette(INTERFACE_PALETTE_GRAPHITE) && ThemeManager::IsDark();
            ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
            CSettingsGeneralPage page;
            const bool created = page.Create(m_hWnd) != NULL;
            if(created) {
                HWND palette = page.GetDlgItem(IDC_INTERFACE_PALETTE); BOOL handled = FALSE;
                ::SendMessageW(palette, CB_SETCURSEL, CSettingsGeneralPage::RowForPalette(INTERFACE_PALETTE_SOLARIZED_LIGHT), 0);
                page.OnInterfacePaletteChanged(CBN_SELCHANGE, IDC_INTERFACE_PALETTE, palette, handled);
                const LRESULT count = ::SendMessageW(palette, CB_GETCOUNT, 0, 0);
                ::SetPropW(page.m_hWnd, L"FBE.PaletteManagerTest", reinterpret_cast<HANDLE>(6));
                page.OnManagePalettes(BN_CLICKED, IDC_PALETTE_MANAGE, NULL, handled);
                darkCopyPassed = darkPalette && ThemeManager::GetSelectedTheme() == INTERFACE_THEME_DARK && ThemeManager::IsDark() &&
                    reinterpret_cast<ULONG_PTR>(::GetPropW(page.m_hWnd, L"FBE.PaletteManagerResult")) == 1 &&
                    ::SendMessageW(palette, CB_GETCOUNT, 0, 0) == count;
                ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerTest");
                ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerResult");
                page.CancelChanges(); page.DestroyWindow();
            }
            ThemeManager::SetSelectedTheme(savedTheme);
            passed = ThemeManager::SetCustomPalette(original) && passed;
            ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
        }
        passed = darkCopyPassed && passed;
        bool complexImportPassed = true;
        CStringA complexImportAudit;
        const CString complexInput = U::GetSettingsDir() + L"complex-import.fbestyle";
        {
            ComplexThemes::Theme source;
            source.id = L"import-test";
            source.name = L"Import test";
            source.light.emplace().interfaceColors.emplace()[THEME_COLOR_WINDOW] = RGB(0xE2,0xF0,0xDB);
            source.dark.emplace().interfaceColors.emplace()[THEME_COLOR_WINDOW] = RGB(0x28,0x32,0x48);
            source.light->body.emplace().background = RGB(0xFA,0xF5,0xE8);
            source.dark->body.emplace().background = RGB(0x26,0x2C,0x34);
            source.light->xml.emplace().colors[XML_SRC_STYLE_XML_TAG_NAME] = RGB(0x5C,0x32,0x80);
            source.dark->xml.emplace().colors[XML_SRC_STYLE_XML_TAG_NAME] = RGB(0xCA,0xB7,0xFF);
            source.light->descriptionLayout = ComplexThemes::DescriptionLayout::Classic;
            source.light->fonts.emplace().bodyFamily = L"Arial";
            source.light->fonts->bodySize = 21;
            source.light->fonts->xmlFamily = L"Consolas";
            source.light->fonts->xmlSize = 17;
            source.dark->descriptionLayout = ComplexThemes::DescriptionLayout::Classic;
            source.dark->fonts.emplace().bodyFamily = L"Georgia";
            source.dark->fonts->bodySize = 23;
            source.dark->fonts->xmlFamily = L"Courier New";
            std::wstring detail;
            complexImportPassed = ComplexThemes::Export(complexInput, source, false, detail) && complexImportPassed;
        }
        for(const int mode : {7, 8}) {
            CSettingsGeneralPage page;
            complexImportPassed = page.Create(m_hWnd) != NULL && complexImportPassed;
            if(!page.m_hWnd) continue;
            ::SetPropW(page.m_hWnd, L"FBE.PaletteManagerTest", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(mode)));
            BOOL handled = FALSE;
            page.OnManagePalettes(BN_CLICKED, IDC_PALETTE_MANAGE, NULL, handled);
            const bool dialogPassed = ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerResult") == reinterpret_cast<HANDLE>(1);
            ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerTest");
            const auto draftCount = page.ComplexThemeCatalog().size();
            const bool diskUnchanged = ComplexThemes::ListProfile().empty();
            complexImportPassed = dialogPassed && draftCount == (mode == 8 ? 2U : 0U) && diskUnchanged && complexImportPassed;
            SettingsFileTransaction files; CString detail;
            const bool committed = page.PrepareCommit(files, detail) && files.Commit();
            if(committed) page.FinishCommit();
            const auto saved = ComplexThemes::ListProfile();
            CStringA auditRow;
            auditRow.Format("complex-import-mode=%d dialog=%d audit=%Iu draft=%Iu unchanged=%d committed=%d saved=%Iu\n",
                mode, dialogPassed, reinterpret_cast<UINT_PTR>(::RemovePropW(page.m_hWnd, L"FBE.ComplexImportAudit")),
                draftCount, diskUnchanged, committed, saved.size());
            complexImportAudit += auditRow;
            complexImportPassed = committed && saved.size() == draftCount && complexImportPassed;
            for(const auto& item : saved)
                complexImportPassed = item.light && item.dark && complexImportPassed;
            page.DestroyWindow();
        }
        complexImportPassed = ::DeleteFileW(complexInput) && complexImportPassed;
        bool complexApplyPassed = complexImportPassed;
        if(complexImportPassed) {
            const auto originalInterface = _Settings.GetInterfacePalette();
            const auto originalBody = _Settings.GetColorBG();
            const auto originalXml = _Settings.GetXmlSrcThemeId();
            const auto originalDescription = _Settings.GetDescriptionLayout();
            const auto originalSize = _Settings.GetFontSize();
            for(const int mode : {9, 10}) {
                CSettingsGeneralPage page;
                CSettingsEditorPage editor;
                CSettingsSourcePage sourcePage;
                const bool created = page.Create(m_hWnd) && editor.Create(m_hWnd) && sourcePage.Create(m_hWnd);
                complexApplyPassed = created && complexApplyPassed;
                if(created) {
                    page.BindEditorPage(editor);
                    page.BindSourcePage(sourcePage);
                    HWND palette = page.GetDlgItem(IDC_INTERFACE_PALETTE);
                    const LRESULT count = ::SendMessageW(palette, CB_GETCOUNT, 0, 0);
                    const LRESULT layout = ::SendDlgItemMessageW(page, IDC_DESCRIPTION_LAYOUT, CB_GETCURSEL, 0, 0);
                    const auto xmlBefore = sourcePage.SelectedPreviewConfiguration(sourcePage.SelectedColorOverrides());
                    ::SetPropW(page.m_hWnd, L"FBE.PaletteManagerTest", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(mode)));
                    BOOL handled = FALSE;
                    page.OnManagePalettes(BN_CLICKED, IDC_PALETTE_MANAGE, NULL, handled);
                    const bool staged = ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerResult") == reinterpret_cast<HANDLE>(1);
                    ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerTest");
                    const auto xml = sourcePage.SelectedPreviewConfiguration(sourcePage.SelectedColorOverrides());
                    const bool liveUnchanged = originalInterface == _Settings.GetInterfacePalette() && originalBody == _Settings.GetColorBG() &&
                        originalXml == _Settings.GetXmlSrcThemeId() && originalDescription == _Settings.GetDescriptionLayout() &&
                        originalSize == _Settings.GetFontSize();
                    complexApplyPassed = staged && liveUnchanged && editor.BodyColorSettings().background == RGB(0xFA,0xF5,0xE8) &&
                        complexApplyPassed;
                    if(mode == 9) {
                        complexApplyPassed = ::SendMessageW(palette, CB_GETCOUNT, 0, 0) == count &&
                            ::SendDlgItemMessageW(page, IDC_DESCRIPTION_LAYOUT, CB_GETCURSEL, 0, 0) == layout &&
                            editor.CurrentPreviewFontSize() == static_cast<int>(originalSize) &&
                            xml.fontName == xmlBefore.fontName &&
                            xml.colors[SourceEditorColorXmlTagName] == xmlBefore.colors[SourceEditorColorXmlTagName] && complexApplyPassed;
                        page.CancelChanges();
                    } else {
                        complexApplyPassed = ::SendMessageW(palette, CB_GETCOUNT, 0, 0) == count + 1 &&
                            ::SendDlgItemMessageW(page, IDC_DESCRIPTION_LAYOUT, CB_GETCURSEL, 0, 0) == 1 &&
                            editor.CurrentPreviewFontSize() == 21 && xml.fontSize == 17 && xml.fontName == L"Consolas" &&
                            xml.colors[SourceEditorColorXmlTagName] == RGB(0x5C,0x32,0x80) && complexApplyPassed;
                        SettingsFileTransaction files;
                        CString detail;
                        const bool committed = page.PrepareCommit(files, detail) && sourcePage.PrepareCommit(files, detail) && files.Commit();
                        complexApplyPassed = committed && ThemeManager::ListCustomPalettesInProfile().size() == 2 && complexApplyPassed;
                    }
                }
                if(sourcePage.m_hWnd) sourcePage.DestroyWindow();
                if(editor.m_hWnd) editor.DestroyWindow();
                if(page.m_hWnd) page.DestroyWindow();
            }
            XmlSourceThemes::ReloadThemes();
        }
        bool complexEditPassed = complexImportPassed;
        UINT_PTR complexEditAudit = 0;
        for(const int mode : {11, 12}) {
            if(!complexEditPassed) break;
            CSettingsGeneralPage page;
            complexEditPassed = page.Create(m_hWnd) != NULL;
            if(!complexEditPassed) break;
            ::SetPropW(page.m_hWnd, L"FBE.PaletteManagerTest", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(mode)));
            BOOL handled = FALSE;
            page.OnManagePalettes(BN_CLICKED, IDC_PALETTE_MANAGE, NULL, handled);
            const bool edited = ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerResult") == reinterpret_cast<HANDLE>(1);
            complexEditAudit = reinterpret_cast<UINT_PTR>(::RemovePropW(page.m_hWnd, L"FBE.ComplexEditAudit"));
            ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerTest");
            const auto before = ComplexThemes::ListProfile();
            const auto& draft = page.ComplexThemeCatalog();
            complexEditPassed = edited && before.size() == 2 && before.front().name == L"Import test" &&
                draft.size() == 2 && draft.front().name == (mode == 11 ? L"Import test" : L"Edited complex theme");
            SettingsFileTransaction files;
            CString editError;
            const bool committed = page.PrepareCommit(files, editError) && files.Commit();
            const auto after = ComplexThemes::ListProfile();
            complexEditPassed = committed && after.size() == 2 && complexEditPassed;
            if(complexEditPassed) {
                const auto& theme = after.front();
                complexEditPassed = theme.id == L"import-test" &&
                    theme.light->descriptionLayout == ComplexThemes::DescriptionLayout::Classic &&
                    theme.dark->descriptionLayout == (mode == 11 ? ComplexThemes::DescriptionLayout::Classic : ComplexThemes::DescriptionLayout::Modern) &&
                    theme.dark->xml->colors[XML_SRC_STYLE_XML_ENTITY] ==
                        (mode == 11 || ThemeManager::IsHighContrast() ? std::nullopt : std::optional<COLORREF>(RGB(0xc8, 0x88, 0x4f))) &&
                    !theme.dark->xml->colors[XML_SRC_STYLE_XML_TAG_DELIMITER] &&
                    theme.name == (mode == 11 ? L"Import test" : L"Edited complex theme") &&
                    (*theme.light->interfaceColors)[THEME_COLOR_WINDOW] == RGB(0xe2, 0xf0, 0xdb) &&
                    (mode == 11 || (theme.author == L"FBE test" &&
                        theme.description == L"First line\nSecond line" &&
                        (ThemeManager::IsHighContrast() || ((*theme.dark->interfaceColors)[THEME_COLOR_WINDOW] == RGB(0x34, 0x34, 0x5a) &&
                            theme.dark->body->background == CLR_DEFAULT &&
                            theme.dark->xml->colors[XML_SRC_STYLE_XML_TAG_NAME] == RGB(0xc8, 0x98, 0x32)))));
            }
            page.DestroyWindow();
        }
        bool complexSystemPassed = complexEditPassed;
        if(complexSystemPassed) {
            const CString previousPalette = _Settings.GetInterfacePalette();
            const auto bodyBackground = _Settings.GetColorBG();
            const CString previousXml = _Settings.GetXmlSrcThemeId();
            const CString previousLayout = _Settings.GetDescriptionLayout();
            const auto previousSize = _Settings.GetFontSize();
            ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_FORCE_DARK_VARIANT", L"0");
            ThemeManager::RefreshSystemTheme();

            CSettingsGeneralPage page;
            complexSystemPassed = page.Create(m_hWnd) != NULL;
            if(complexSystemPassed) {
                ::SetPropW(page.m_hWnd, L"FBE.PaletteManagerTest", reinterpret_cast<HANDLE>(13));
                BOOL handled = FALSE;
                page.OnManagePalettes(BN_CLICKED, IDC_PALETTE_MANAGE, NULL, handled);
                const bool staged = ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerResult") == reinterpret_cast<HANDLE>(1);
                ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerTest");
                SettingsFileTransaction files;
                CString detail;
                const bool committed = staged && previousPalette == _Settings.GetInterfacePalette() &&
                    page.PrepareCommit(files, detail) && files.Commit();
                if(committed) {
                    page.Commit();
                    page.FinishCommit();
                    const auto currentPalette = _Settings.GetInterfacePalette();
                    _Settings.SetInterfacePalette(currentPalette);
                    ThemeManager::CustomPalette saved;
                    const bool highContrast = ThemeManager::IsHighContrast();
                    const COLORREF expectedDark = highContrast ? RGB(0x28, 0x32, 0x48) : RGB(0x34, 0x34, 0x5a);
                    const bool loaded = ThemeManager::GetCustomPalette(saved) && saved.systemDarkColors &&
                        saved.colors[THEME_COLOR_WINDOW] == RGB(0xe2, 0xf0, 0xdb) &&
                        saved.systemDarkColors->colors[THEME_COLOR_WINDOW] == expectedDark;
                    const COLORREF light = ThemeManager::WindowColor();
                    ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_FORCE_DARK_VARIANT", L"1");
                    const bool switched = ThemeManager::RefreshSystemTheme();
                    const COLORREF dark = ThemeManager::WindowColor();
                    ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_FORCE_DARK_VARIANT", L"0");
                    const bool restored = ThemeManager::RefreshSystemTheme() && ThemeManager::WindowColor() == light;
                    const bool colorsCorrect = !ThemeManager::IsDarkModeSupported() ? dark == light :
                        highContrast ? light == ::GetSysColor(COLOR_WINDOW) && dark == light :
                        switched && restored && light == RGB(0xe2, 0xf0, 0xdb) && dark == RGB(0x34, 0x34, 0x5a);
                    complexSystemPassed = loaded && colorsCorrect && _Settings.GetInterfacePalette() == currentPalette &&
                        _Settings.GetColorBG() == bodyBackground && _Settings.GetXmlSrcThemeId() == previousXml &&
                        _Settings.GetDescriptionLayout() == previousLayout && _Settings.GetFontSize() == previousSize;
                } else complexSystemPassed = false;
                page.DestroyWindow();
            }
            _Settings.SetInterfacePalette(previousPalette);
            ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_FORCE_DARK_VARIANT", nullptr);
            ThemeManager::RefreshSystemTheme();
        }
        bool complexEditorSystemPassed = complexSystemPassed;
        bool themedSelectionPreserved = false, themedCaretPreserved = false, themedHistoryPreserved = false;
        CStringA themeHistoryAudit;
        if(complexEditorSystemPassed) {
            const auto bodyBackground = _Settings.GetStoredColorBG();
            const auto storedSize = _Settings.GetStoredFontSize();
            const CString palette = _Settings.GetInterfacePalette();
            ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_FORCE_DARK_VARIANT", L"0");
            SendMessage(WM_SETTINGCHANGE, 0, 0);
            CSettingsGeneralPage page;
            CSettingsEditorPage editor;
            CSettingsSourcePage sourcePage;
            complexEditorSystemPassed = page.Create(m_hWnd) && editor.Create(m_hWnd) && sourcePage.Create(m_hWnd);
            if(complexEditorSystemPassed) {
                page.BindEditorPage(editor);
                page.BindSourcePage(sourcePage);
                ::SetPropW(page.m_hWnd, L"FBE.PaletteManagerTest", reinterpret_cast<HANDLE>(14));
                BOOL handled = FALSE;
                page.OnManagePalettes(BN_CLICKED, IDC_PALETTE_MANAGE, NULL, handled);
                const bool staged = ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerResult") == reinterpret_cast<HANDLE>(1);
                ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerTest");
                const bool unchangedBeforeCommit = _Settings.GetComplexAppearanceId(ComplexAppearanceComponent::Body).IsEmpty();
                SettingsFileTransaction files;
                CString detail;
                page.Commit();
                editor.Commit();
                sourcePage.Commit();
                page.CommitComplexAppearanceLinks();
                const CString snapshotPath = U::GetSettingsDir() + L"complex-editor-test.xml";
                bool serialized = false;
                {
                    CXMLSerializer serializer(snapshotPath, L"FBE", false);
                    serialized = serializer.Serialize(&_Settings);
                }
                const bool committed = staged && page.PrepareCommit(files, detail) && sourcePage.PrepareCommit(files, detail) && files.Commit();
                if(committed) page.FinishCommit();
                CSettings reloaded;
                const bool loaded = serialized && FbeSettings::Store::LoadFile(reloaded, snapshotPath) > 0;
                ::DeleteFileW(snapshotPath);
                const auto verifySettings = [&](const CSettings& settings, bool dark) {
                    const bool hc = ThemeManager::IsHighContrast();
                    const auto xml = settings.XmlEditorConfig();
                    return settings.GetColorBG() == (dark ? (hc ? RGB(0x26, 0x2c, 0x34) : CLR_DEFAULT) : RGB(0xfa, 0xf5, 0xe8)) &&
                        settings.GetDescriptionLayout() == (dark ? L"modern" : L"classic") &&
                        settings.GetFont() == (dark ? L"Georgia" : L"Arial") && settings.GetFontSize() == (dark ? 23U : 21U) &&
                        xml.fontSize == (dark ? 23 : 17) &&
                        xml.fontName == (dark ? L"Courier New" : L"Consolas") &&
                        xml.colors[SourceEditorColorXmlTagName] == (dark ?
                            (hc ? RGB(0xca, 0xb7, 0xff) : RGB(0xc8, 0x98, 0x32)) : RGB(0x5c, 0x32, 0x80));
                };
                const auto stylesheetContains = [&](LPCWSTR family) {
                    if(!m_doc || !m_doc->m_body.Document()) return false;
                    try {
                        MSHTML::IHTMLDocument3Ptr document(m_doc->m_body.Document());
                        MSHTML::IHTMLStyleElementPtr style(document->getElementById(L"fbe-runtime-body-colors"));
                        return style && style->styleSheet && CString(static_cast<LPCWSTR>(style->styleSheet->cssText)).Find(family) >= 0;
                    } catch(const _com_error&) { return false; }
                };
                bool light = false, dark = false;
                const auto applyLight = [&]() {
                    ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_FORCE_DARK_VARIANT", L"0");
                    SendMessage(WM_SETTINGCHANGE, 0, 0);
                    light = verifySettings(_Settings, false) && verifySettings(reloaded, false) && stylesheetContains(L"Arial");
                };
                const auto applyDark = [&]() {
                    ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_FORCE_DARK_VARIANT", L"1");
                    SendMessage(WM_SETTINGCHANGE, 0, 0);
                    const bool wantDark = ThemeManager::IsDarkModeSupported();
                    dark = verifySettings(_Settings, wantDark) && verifySettings(reloaded, wantDark) &&
                        stylesheetContains(wantDark ? L"Georgia" : L"Arial");
                };
                MSHTML::IHTMLElementPtr book;
                CString initial;
                bool edited = false, variantsApplied = false;
                const bool originallyDirty = DocChanged();
                try {
                    if(m_doc && m_doc->m_body.Document()) {
                        auto& view = m_doc->m_body;
                        MSHTML::IHTMLDocument2Ptr document = view.Document();
                        book = MSHTML::IHTMLDocument3Ptr(document)->getElementById(L"fbw_body");
                        MSHTML::IHTMLElementCollectionPtr paragraphs;
                        if(book) paragraphs = MSHTML::IHTMLElement2Ptr(book)->getElementsByTagName(L"P");
                        MSHTML::IHTMLElementPtr paragraph = paragraphs && paragraphs->length ?
                            MSHTML::IHTMLElementPtr(paragraphs->item(_variant_t(0L), _variant_t())) : nullptr;
                        if(!paragraph || !view.MarkupServices()) CheckError(E_FAIL);
                        const auto html = [&]() { return CString(static_cast<LPCWSTR>(book->innerHTML)); };
                        const auto atStart = [&]() {
                            MSHTML::IHTMLTxtRangePtr range = MSHTML::IHTMLBodyElementPtr(document->body)->createTextRange();
                            range->moveToElementText(paragraph);
                            range->collapse(VARIANT_TRUE);
                            return range;
                        };
                        const auto insert = [&](LPCWSTR text) {
                            FbeDom::MarkupUndoUnitScope unit(view.MarkupServices(), L"Theme document preservation probe");
                            edited = true;
                            atStart()->text = text;
                            unit.Close();
                        };
                        const auto hasHistory = [&]() {
                            OLECMD commands[] = {{IDM_UNDO, 0}, {IDM_REDO, 0}};
                            view.QueryStatus(commands, _countof(commands));
                            return (commands[0].cmdf & OLECMDF_ENABLED) != 0 && (commands[1].cmdf & OLECMDF_ENABLED) != 0;
                        };
                        initial = html();
                        insert(L"A");
                        const CString firstEdit = html();
                        insert(L"B");
                        const CString secondEdit = html();
                        view.OnUndo(0, 0, view, handled);
                        view.SetFocus();
                        auto expected = atStart();
                        expected->moveEnd(L"character", 2);
                        expected->select();
                        const bool seededHistory = hasHistory();
                        const bool seeded = firstEdit != initial && secondEdit != firstEdit && html() == firstEdit &&
                            DocChanged() && seededHistory;
                        themeHistoryAudit.AppendFormat("theme-history-seed=%d:%d:%d:%d:%d\n", firstEdit != initial,
                            secondEdit != firstEdit, html() == firstEdit, DocChanged(), seededHistory);

                        const auto editorStateUnchanged = [&](const char* phase) {
                            MSHTML::IHTMLTxtRangePtr actual(document->selection->createRange());
                            const long start = actual ? expected->compareEndPoints(L"StartToStart", actual) : -2L;
                            const long end = actual ? expected->compareEndPoints(L"EndToEnd", actual) : -2L;
                            const bool content = html() == firstEdit, dirty = DocChanged();
                            themeHistoryAudit.AppendFormat("theme-history-%s=%ld:%ld:%d:%d\n", phase, start, end, content, dirty);
                            return seeded && start == 0 && end == 0 && content && dirty;
                        };
                        const bool selectionSet = editorStateUnchanged("selection-before");
                        applyLight();
                        themedSelectionPreserved = editorStateUnchanged("selection-after") && selectionSet;
                        view.SetFocus();
                        expected = atStart();
                        const bool caretMoved = expected->move(L"character", 2) == 2;
                        expected->select();
                        const auto caretPosition = [&]() {
                            MSHTML::IHTMLTxtRangePtr caret(document->selection->createRange());
                            if(!caret || caret->parentElement() != paragraph || caret->compareEndPoints(L"StartToEnd", caret) != 0)
                                return -1;
                            auto prefix = atStart();
                            if(prefix->compareEndPoints(L"StartToStart", caret) >= 0) return 0;
                            prefix->setEndPoint(L"EndToStart", caret);
                            return static_cast<int>(prefix->text.length());
                        };
                        const int caretBefore = caretPosition();
                        applyDark();
                        const int caretAfter = caretPosition();
                        const bool caretContent = html() == firstEdit, caretDirty = DocChanged();
                        themeHistoryAudit.AppendFormat("theme-history-caret=%d:%d:%d:%d\n", caretBefore, caretAfter, caretContent, caretDirty);
                        themedCaretPreserved = seeded && caretMoved && caretBefore > 0 && caretBefore == caretAfter && caretContent && caretDirty;
                        variantsApplied = true;
                        if(seeded && hasHistory()) {
                            view.OnRedo(0, 0, view, handled);
                            const bool redone = html() == secondEdit;
                            view.OnUndo(0, 0, view, handled);
                            const bool firstUndone = html() == firstEdit;
                            view.OnUndo(0, 0, view, handled);
                            themedHistoryPreserved = redone && firstUndone && html() == initial;
                        }
                    }
                } catch(const _com_error& error) {
                    themeHistoryAudit.AppendFormat("theme-history-error=0x%08lX\n", static_cast<unsigned long>(error.Error()));
                }
                if(edited) {
                    try {
                        if(CString(static_cast<LPCWSTR>(book->innerHTML)) != initial) book->innerHTML = initial.GetString();
                        if(!originallyDirty) m_doc->MarkSavePoint();
                    } catch(const _com_error&) {}
                }
                if(!variantsApplied) {
                    applyLight();
                    applyDark();
                }
                auto independentBody = editor.BodyColorSettings();
                independentBody.background = RGB(0x19, 0x32, 0x52);
                editor.StageBodyColors(independentBody);
                editor.Commit();
                page.CommitComplexAppearanceLinks();
                const bool detached = _Settings.GetColorBG() == RGB(0x19, 0x32, 0x52) &&
                    _Settings.GetComplexAppearanceId(ComplexAppearanceComponent::Body).IsEmpty() &&
                    !_Settings.GetComplexAppearanceId(ComplexAppearanceComponent::Xml).IsEmpty();
                complexEditorSystemPassed = staged && unchangedBeforeCommit && committed && loaded && light && dark && detached &&
                    themedSelectionPreserved && themedCaretPreserved && themedHistoryPreserved &&
                    palette == _Settings.GetInterfacePalette() && storedSize == _Settings.GetStoredFontSize();
                _Settings.SetColorBG(bodyBackground);
                for(size_t i = 0; i < ComplexAppearanceComponentCount; ++i)
                    _Settings.SetComplexAppearanceId(static_cast<ComplexAppearanceComponent>(i), {});
            }
            if(sourcePage.m_hWnd) sourcePage.DestroyWindow();
            if(editor.m_hWnd) editor.DestroyWindow();
            if(page.m_hWnd) page.DestroyWindow();
            ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_FORCE_DARK_VARIANT", nullptr);
            SendMessage(WM_SETTINGCHANGE, 0, 0);
        }
        bool complexCatalogPassed = complexEditorSystemPassed;
        CStringA catalogAudit;
        for(const int mode : {15, 16, 17, 18}) {
            if(!complexCatalogPassed) break;
            CSettingsGeneralPage page;
            complexCatalogPassed = page.Create(m_hWnd) != NULL;
            if(!complexCatalogPassed) break;
            const size_t originalCount = ComplexThemes::ListProfile().size();
            const auto& catalog = page.ComplexThemeCatalog();
            const auto created = std::find_if(catalog.cbegin(), catalog.cend(),
                [](const ComplexThemes::Theme& theme) { return theme.name == L"Created complex test"; });
            if(created != catalog.cend())
                _Settings.SetComplexAppearanceId(ComplexAppearanceComponent::Body, created->id.c_str());
            const CString originalId = _Settings.GetComplexAppearanceId(ComplexAppearanceComponent::Body);
            ::SetPropW(page.m_hWnd, L"FBE.PaletteManagerTest", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(mode)));
            BOOL handled = FALSE;
            page.OnManagePalettes(BN_CLICKED, IDC_PALETTE_MANAGE, NULL, handled);
            const bool staged = ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerResult") == reinterpret_cast<HANDLE>(1);
            ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerTest");
            const size_t expectedCount = mode == 16 ? originalCount + 2 : mode == 18 ? originalCount - 1 : originalCount;
            const bool diskUnchanged = ComplexThemes::ListProfile().size() == originalCount;
            SettingsFileTransaction files;
            CString detail;
            const bool prepared = page.PrepareCommit(files, detail);
            if(prepared) page.CommitComplexAppearanceLinks();
            const bool committed = prepared && files.Commit();
            if(committed) page.FinishCommit();
            const auto saved = ComplexThemes::ListProfile();
            const auto savedCopy = std::find_if(saved.cbegin(), saved.cend(),
                [](const ComplexThemes::Theme& theme) { return theme.name == L"Copied complex test"; });
            const bool copyIntact = mode == 15 || (savedCopy != saved.cend() && savedCopy->light && savedCopy->dark &&
                (ThemeManager::IsHighContrast() || (*savedCopy->dark->interfaceColors)[THEME_COLOR_WINDOW] == RGB(0x24, 0x31, 0x40)));
            const bool links = _Settings.GetComplexAppearanceId(ComplexAppearanceComponent::Body) == (mode == 18 ? CString() : originalId);
            const bool removed = std::none_of(saved.cbegin(), saved.cend(),
                [](const ComplexThemes::Theme& theme) { return theme.name == L"Created complex test"; });
            complexCatalogPassed = staged && diskUnchanged && committed && catalog.size() == expectedCount &&
                saved.size() == expectedCount && copyIntact && links && removed == (mode == 15 || mode == 18);
            CStringA auditRow;
            auditRow.Format("complex-catalog-mode=%d staged=%d window-variants=%Iu draft=%Iu disk=%Iu expected=%Iu commit=%d copy=%d links=%d removed=%d\n",
                mode, staged, reinterpret_cast<UINT_PTR>(::RemovePropW(page.m_hWnd, L"FBE.ComplexCatalogVariantAudit")),
                catalog.size(), saved.size(), expectedCount, committed, copyIntact, links, removed);
            catalogAudit += auditRow;
            _Settings.SetComplexAppearanceId(ComplexAppearanceComponent::Body, {});
            page.DestroyWindow();
        }
        bool complexFontsPassed = complexCatalogPassed;
        UINT_PTR complexFontAudit = 0;
        if(complexFontsPassed) {
            CSettingsGeneralPage page;
            complexFontsPassed = page.Create(m_hWnd) != NULL;
            if(complexFontsPassed) {
                ::SetPropW(page.m_hWnd, L"FBE.PaletteManagerTest", reinterpret_cast<HANDLE>(19));
                BOOL handled = FALSE;
                page.OnManagePalettes(BN_CLICKED, IDC_PALETTE_MANAGE, NULL, handled);
                const bool staged = ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerResult") == reinterpret_cast<HANDLE>(1);
                ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerTest");
                SettingsFileTransaction files;
                CString detail;
                const bool committed = staged && page.PrepareCommit(files, detail) && files.Commit();
                complexFontAudit = reinterpret_cast<UINT_PTR>(::RemovePropW(page.m_hWnd, L"FBE.ComplexFontAudit"));
                if(staged) complexFontAudit |= 256U;
                if(committed) complexFontAudit |= 512U;
                ComplexThemes::Theme saved;
                std::wstring codecError;
                complexFontsPassed = committed && ComplexThemes::LoadProfile(L"import-test", saved, codecError) &&
                    saved.light && saved.light->fonts && saved.light->fonts->bodyFamily == L"Arial" &&
                    saved.light->fonts->xmlFamily && saved.light->fonts->xmlFamily->empty() && saved.light->fonts->bodySize == 25 &&
                    saved.light->fonts->xmlSize == 19 &&
                    saved.dark && saved.dark->fonts && saved.dark->fonts->bodyFamily == L"Georgia";
                page.DestroyWindow();
            }
        }
        bool complexCodePassed = complexFontsPassed;
        UINT_PTR complexCodeAudit = 0;
        if(complexCodePassed) {
            CSettingsGeneralPage page;
            complexCodePassed = page.Create(m_hWnd) != NULL;
            if(complexCodePassed) {
                ::SetPropW(page.m_hWnd, L"FBE.PaletteManagerTest", reinterpret_cast<HANDLE>(20));
                BOOL handled = FALSE;
                page.OnManagePalettes(BN_CLICKED, IDC_PALETTE_MANAGE, NULL, handled);
                complexCodePassed = ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerResult") == reinterpret_cast<HANDLE>(1);
                ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerTest");
                complexCodeAudit = reinterpret_cast<UINT_PTR>(::RemovePropW(page.m_hWnd, L"FBE.ComplexCodeAudit"));
                page.DestroyWindow();
            }
        }
        bool complexAutomaticPassed = complexCodePassed;
        UINT_PTR complexAutomaticAudit = 0;
        if(complexAutomaticPassed) {
            CSettingsGeneralPage page;
            complexAutomaticPassed = page.Create(m_hWnd) != NULL;
            if(complexAutomaticPassed) {
                const CString previousPalette = _Settings.GetInterfacePalette();
                ::SetPropW(page.m_hWnd, L"FBE.PaletteManagerTest", reinterpret_cast<HANDLE>(21));
                BOOL handled = FALSE;
                page.OnManagePalettes(BN_CLICKED, IDC_PALETTE_MANAGE, NULL, handled);
                const bool staged = ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerResult") == reinterpret_cast<HANDLE>(1);
                ::RemovePropW(page.m_hWnd, L"FBE.PaletteManagerTest");
                complexAutomaticAudit = reinterpret_cast<UINT_PTR>(::RemovePropW(page.m_hWnd, L"FBE.ComplexAutomaticAudit"));
                SettingsFileTransaction files;
                CString detail;
                const bool committed = staged && page.PrepareCommit(files, detail) && files.Commit();
                if(committed) { page.Commit(); page.FinishCommit(); }
                ComplexThemes::Theme saved;
                ThemeManager::CustomPalette applied;
                std::wstring errorDetail;
                if(committed && ComplexThemes::LoadProfile(L"import-test", saved, errorDetail) &&
                    saved.light && saved.light->interfaceColors &&
                    (*saved.light->interfaceColors)[THEME_COLOR_HOVER] == ThemeManager::AutomaticPaletteColor &&
                    (*saved.light->interfaceColors)[THEME_COLOR_PRESSED] == RGB(0xc3, 0xd5, 0xe7))
                    complexAutomaticAudit |= 64U;
                if(committed && ThemeManager::GetCustomPalette(applied) && applied.systemDarkColors &&
                    applied.colors[THEME_COLOR_HOVER] == ThemeManager::AutomaticPaletteColor &&
                    applied.systemDarkColors->colors[THEME_COLOR_HOVER] == ThemeManager::AutomaticPaletteColor) {
                    const auto selection = _Settings.GetInterfacePalette();
                    const auto before = ThemeManager::Color(THEME_COLOR_HOVER);
                    _Settings.SetInterfacePalette(selection);
                    if(ThemeManager::Color(THEME_COLOR_HOVER) == before) complexAutomaticAudit |= 128U;
                }
                complexAutomaticPassed = complexAutomaticAudit == 511U;
                _Settings.SetInterfacePalette(previousPalette);
                ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
                page.DestroyWindow();
            }
        }
        passed = complexImportPassed && complexApplyPassed && complexEditPassed && complexSystemPassed &&
            complexEditorSystemPassed && complexCatalogPassed && complexFontsPassed && complexCodePassed &&
            complexAutomaticPassed && passed;
        bool documentPreserved = false;
        try {
            documentPreserved = documentReady && m_doc && m_doc->m_body.Document() && m_doc->m_body.Document()->body &&
                bodyBefore == CString(static_cast<LPCWSTR>(m_doc->m_body.Document()->body->outerHTML)) && dirtyBefore == DocChanged();
        } catch(const _com_error&) {}
        passed = documentPreserved && passed;
        CStringA report; report.Format("custom-palette-manage=%d\ndocument-preserved=%d\nhex-persisted=%d\ncopy-e2e=%d\ninterface-language=%lu\ndpi-failure=%Iu\ndpi-size=%Iux%Iu\ndpi-control=%Iu\ndpi-text=%Iux%Iu box=%Iux%Iu\ndpi-gdi=%Iu:%Iu\ndpi-user=%Iu:%Iu\nresult=%s\n", passed ? 1 : 0, documentPreserved ? 1 : 0, hexPersisted ? 1 : 0, copyE2e ? 1 : 0, static_cast<unsigned long>(_Settings.GetEffectiveInterfaceLanguageID()), dpiFailure, dpiWidth, dpiHeight, dpiControl, dpiTextWidth, dpiTextHeight, dpiBoxWidth, dpiBoxHeight, dpiGdiBefore, dpiGdiAfter, dpiUserBefore, dpiUserAfter, passed ? "pass" : "fail");
        CStringA copyDetail; copyDetail.Format("copy-steps=%u dialog-steps=%u font-detail=%u resize-audit=%u toolbar-compare=%u\n", copySteps, copyDialogSteps, copyFontDetail, resizeAudit, toolbarCompare); report += copyDetail;
        report += directDesignerEntry ? "theme-designer-direct=1\n" : "theme-designer-direct=0\n";
        CStringA interaction; interaction.Format("interaction-audit=%Iu:%Iu\n", builtinAudit, customAudit); report += interaction;
        if(previewChecks != 7U) {
            CStringA detail;
            detail.Format("preview-checks=%Iu\n", previewChecks);
            report += detail;
        }
        if(liveTipDelay) {
            CStringA detail;
            detail.Format("hover-delay-ms=%Iu\n", liveTipDelay);
            report += detail;
        }
        report += builtinDpiDetail;
        report += complexImportPassed ? "complex-theme-import=1\n" : "complex-theme-import=0\n";
        if(!complexImportPassed) report += complexImportAudit;
        report += complexApplyPassed ? "complex-theme-apply=1\n" : "complex-theme-apply=0\n";
        CStringA themeCreation;
        themeCreation.Format("theme-new-type-audit=%Iu\n", newThemeAudit);
        report += themeCreation;
        report += complexEditPassed ? "complex-theme-edit=1\n" : "complex-theme-edit=0\n";
        CStringA editAudit;
        editAudit.Format("complex-theme-edit-audit=%Iu\n", complexEditAudit);
        report += editAudit;
        report += complexSystemPassed ? "complex-theme-system-interface=1\n" : "complex-theme-system-interface=0\n";
        report += complexEditorSystemPassed ? "complex-theme-system-editor=1\n" : "complex-theme-system-editor=0\n";
        report += themedSelectionPreserved ? "theme-selection-preserved=1\n" : "theme-selection-preserved=0\n";
        report += themedCaretPreserved ? "theme-caret-preserved=1\n" : "theme-caret-preserved=0\n";
        report += themedHistoryPreserved ? "theme-history-preserved=1\n" : "theme-history-preserved=0\n";
        if(!themedSelectionPreserved || !themedCaretPreserved || !themedHistoryPreserved) report += themeHistoryAudit;
        report += settingsDesignerPassed ? "theme-settings-designer=1\n" : "theme-settings-designer=0\n";
        report += complexCatalogPassed ? "complex-theme-catalog=1\n" : "complex-theme-catalog=0\n";
        if(!complexCatalogPassed) report += catalogAudit;
        CStringA fontAudit;
        fontAudit.Format("complex-theme-fonts=%d audit=%Iu\n", complexFontsPassed, complexFontAudit);
        report += fontAudit;
        CStringA codeAudit;
        codeAudit.Format("complex-theme-code=%d audit=%Iu\n", complexCodePassed, complexCodeAudit);
        report += codeAudit;
        CStringA automaticAudit;
        automaticAudit.Format("complex-theme-automatic=%d audit=%Iu\n", complexAutomaticPassed, complexAutomaticAudit);
        report += automaticAudit;
        WritePortableStateTestText(CString(DeploymentContext::DiagnosticsDirectory().c_str()) + L"portable-state-report.txt", report.GetString());
        PostMessage(WM_CLOSE); return;
    }
    if(IsFbeTestScenario(L"custom-palette-edit")) {
        bool contrastPassed = true;
        if(!ThemeManager::IsHighContrast()) {
            CSettingsGeneralPage contrastPage;
            contrastPassed = contrastPage.Create(m_hWnd) != NULL;
            if(contrastPage.m_hWnd) {
                for(ThemeColorRole role : {THEME_COLOR_WINDOW, THEME_COLOR_CONTROL, THEME_COLOR_SELECTION_BACKGROUND, THEME_COLOR_HOVER, THEME_COLOR_PRESSED})
                    contrastPassed = contrastPage.StagePaletteColor(role, RGB(255, 255, 255), true) && contrastPassed;
                for(ThemeColorRole role : {THEME_COLOR_TEXT, THEME_COLOR_SELECTION_TEXT, THEME_COLOR_DISABLED_TEXT})
                    contrastPassed = contrastPage.StagePaletteColor(role, RGB(0, 0, 0), true) && contrastPassed;
                CString label; contrastPage.GetDlgItemText(IDC_PALETTE_CONTRAST, label);
                contrastPassed = label == FbeLoadRuntimeStringByKey(L"fbe.settings.palette.contrast_ok", L"Text contrast check passed.") + CString(L" (21.00:1)") && contrastPassed;
                CString suggestion;
                suggestion.Format(FbeLoadRuntimeStringByKey(L"fbe.settings.palette.contrast_suggestion", L"Try text %s on background %s."), L"#000000", L"#FFFFFF");
                contrastPassed = contrastPage.StagePaletteColor(THEME_COLOR_TEXT, RGB(255, 255, 255), true) && contrastPassed;
                contrastPage.GetDlgItemText(IDC_PALETTE_CONTRAST, label);
                contrastPassed = label == FbeLoadRuntimeStringByKey(L"fbe.settings.palette.contrast_low", L"Warning: some text may be difficult to read against its background.") + CString(L" (1.00:1)\n") + suggestion && contrastPassed;
                contrastPassed = contrastPage.StagePaletteColor(THEME_COLOR_TEXT, RGB(119, 119, 119), true) && contrastPassed;
                contrastPage.GetDlgItemText(IDC_PALETTE_CONTRAST, label);
                contrastPassed = label == FbeLoadRuntimeStringByKey(L"fbe.settings.palette.contrast_low", L"Warning: some text may be difficult to read against its background.") + CString(L" (4.48:1)\n") + suggestion && contrastPassed;
                contrastPassed = contrastPage.StagePaletteColor(THEME_COLOR_TEXT, RGB(118, 118, 118), true) && contrastPassed;
                contrastPage.GetDlgItemText(IDC_PALETTE_CONTRAST, label);
                contrastPassed = label == FbeLoadRuntimeStringByKey(L"fbe.settings.palette.contrast_ok", L"Text contrast check passed.") + CString(L" (4.54:1)") && contrastPassed;
                contrastPassed = contrastPage.CancelChanges() && contrastPassed;
                contrastPage.DestroyWindow();
            }
        }
        CSettingsGeneralPage page;
        bool passed = page.Create(m_hWnd) != NULL && ThemeManager::IsCustomPaletteActive() && contrastPassed;
        std::wstring error; ThemeManager::CustomPalette stored;
        if(page.m_hWnd) {
            const HWND roleChoice = page.GetDlgItem(IDC_PALETTE_ROLE);
            const HWND chooseButton = page.GetDlgItem(IDC_PALETTE_CHOOSE_COLOR);
            const HWND resetButton = page.GetDlgItem(IDC_PALETTE_RESET_COLOR);
            passed = roleChoice && chooseButton && resetButton && ::IsWindowEnabled(roleChoice) && ::IsWindowEnabled(chooseButton) &&
                ::SendMessage(roleChoice, CB_GETCOUNT, 0, 0) == THEME_COLOR_COUNT && passed;
            ::SendMessage(roleChoice, CB_SETCURSEL, THEME_COLOR_WINDOW, 0);
            BOOL handled = FALSE;
            g_paletteColorDialogFound = false; g_paletteColorDialogAccept = false;
            const UINT_PTR cancelTimer = ::SetTimer(page.m_hWnd, 0x7422, 100, CheckPaletteColorDialogForTest);
            if(cancelTimer) ::SendMessageW(page.m_hWnd, WM_COMMAND, MAKEWPARAM(IDC_PALETTE_CHOOSE_COLOR, BN_CLICKED), reinterpret_cast<LPARAM>(chooseButton));
            passed = cancelTimer && g_paletteColorDialogFound && ThemeManager::Color(THEME_COLOR_WINDOW) == RGB(17, 34, 51) && passed;
            g_paletteColorDialogFound = false; g_paletteColorDialogAccept = true;
            const UINT_PTR acceptTimer = ::SetTimer(page.m_hWnd, 0x7422, 100, CheckPaletteColorDialogForTest);
            if(acceptTimer) ::SendMessageW(page.m_hWnd, WM_COMMAND, MAKEWPARAM(IDC_PALETTE_CHOOSE_COLOR, BN_CLICKED), reinterpret_cast<LPARAM>(chooseButton));
            ThemeManager::CustomPalette previewDraft;
            passed = acceptTimer && g_paletteColorDialogFound && ThemeManager::Color(THEME_COLOR_WINDOW) == RGB(17, 34, 51) &&
                page.GetStagedCustomPalette(previewDraft) && previewDraft.colors[THEME_COLOR_WINDOW] == RGB(80, 90, 100) && passed;
            page.OnResetPaletteColor(BN_CLICKED, IDC_PALETTE_RESET_COLOR, resetButton, handled);
            ThemeManager::CustomPalette inherited;
            passed = page.GetStagedCustomPalette(inherited) && !inherited.present[THEME_COLOR_WINDOW] && passed;
            passed = page.StagePaletteColor(THEME_COLOR_WINDOW, RGB(80, 90, 100), true) && passed;
            passed = ThemeManager::LoadCustomPaletteFromProfile(L"restart-test", stored, error) && stored.colors[THEME_COLOR_WINDOW] == RGB(17, 34, 51) && passed;
            { SettingsFileTransaction files; CString detail; passed = page.PrepareCommit(files, detail) && passed; }
            passed = page.CancelChanges() && ThemeManager::Color(THEME_COLOR_WINDOW) == RGB(17, 34, 51) && passed;
            passed = ThemeManager::LoadCustomPaletteFromProfile(L"restart-test", stored, error) && stored.colors[THEME_COLOR_WINDOW] == RGB(17, 34, 51) && passed;
            passed = page.StagePaletteColor(THEME_COLOR_WINDOW, RGB(80, 90, 100), true) && passed;
            { SettingsFileTransaction files; CString detail; passed = page.PrepareCommit(files, detail) && passed; page.Commit(); passed = files.Commit() && passed; page.FinishCommit(); }
            passed = ThemeManager::LoadCustomPaletteFromProfile(L"restart-test", stored, error) && stored.colors[THEME_COLOR_WINDOW] == RGB(80, 90, 100) && passed;
            passed = page.StagePaletteColor(THEME_COLOR_WINDOW, RGB(17, 34, 51), true) && passed;
            { SettingsFileTransaction files; CString detail; passed = page.PrepareCommit(files, detail) && passed; page.Commit(); passed = files.Commit() && passed; page.FinishCommit(); }
            passed = ThemeManager::LoadCustomPaletteFromProfile(L"restart-test", stored, error) && stored.colors[THEME_COLOR_WINDOW] == RGB(17, 34, 51) && passed;
            page.DestroyWindow();
        }
        WritePortableStateTestText(CString(DeploymentContext::DiagnosticsDirectory().c_str()) + L"portable-state-report.txt", passed ? "custom-palette-edit=1\nresult=pass\n" : "custom-palette-edit=0\nresult=fail\n");
        PostMessage(WM_CLOSE); return;
    }
    if(IsFbeTestScenario(L"custom-palette-settings-read")) {
        bool passed = _Settings.GetInterfacePalette() == L"custom:restart-test" && _Settings.GetInterfacePaletteError().IsEmpty() &&
            ThemeManager::IsCustomPaletteActive() && ThemeManager::Color(THEME_COLOR_WINDOW) == RGB(17, 34, 51);
        CSettingsGeneralPage page;
        const bool created = page.Create(m_hWnd) != NULL;
        passed = created && passed;
        if(created) {
            const HWND choice = page.GetDlgItem(IDC_INTERFACE_PALETTE);
            BOOL handled = FALSE;
            passed = choice && ::SendMessage(choice, CB_GETCOUNT, 0, 0) == INTERFACE_PALETTE_COUNT + 1 &&
                ::SendMessage(choice, CB_GETCURSEL, 0, 0) == INTERFACE_PALETTE_COUNT && passed;
            passed = page.StagePaletteCopy(L"Derived copy") && passed;
            ThemeManager::CustomPalette derived;
            passed = page.GetStagedCustomPalette(derived) && derived.id != L"restart-test" && derived.base == ThemeManager::CustomPaletteBase::Sepia &&
                derived.present[THEME_COLOR_WINDOW] && derived.colors[THEME_COLOR_WINDOW] == RGB(17, 34, 51) && page.CancelChanges() && passed;
            ::SendMessage(choice, CB_SETCURSEL, CSettingsGeneralPage::RowForPalette(INTERFACE_PALETTE_SEPIA), 0);
            page.OnInterfacePaletteChanged(CBN_SELCHANGE, IDC_INTERFACE_PALETTE, choice, handled);
            passed = ThemeManager::IsCustomPaletteActive() && page.CancelChanges() && ThemeManager::IsCustomPaletteActive() && passed;
            ::SendMessage(choice, CB_SETCURSEL, CSettingsGeneralPage::RowForPalette(INTERFACE_PALETTE_SEPIA), 0);
            page.OnInterfacePaletteChanged(CBN_SELCHANGE, IDC_INTERFACE_PALETTE, choice, handled);
            ::SendMessage(choice, CB_SETCURSEL, INTERFACE_PALETTE_COUNT, 0);
            page.OnInterfacePaletteChanged(CBN_SELCHANGE, IDC_INTERFACE_PALETTE, choice, handled);
            passed = ThemeManager::IsCustomPaletteActive() && passed;
            page.Commit();
            passed = _Settings.GetInterfacePalette() == L"custom:restart-test" && ThemeManager::IsCustomPaletteActive() && passed;
            page.DestroyWindow();
        }
        std::wstring error;
        passed = ThemeManager::DeleteCustomPaletteFromProfile(L"restart-test", error) && passed;
        WritePortableStateTestText(CString(DeploymentContext::DiagnosticsDirectory().c_str()) + L"portable-state-report.txt",
            passed ? "custom-palette-settings-read=1\nresult=pass\n" : "custom-palette-settings-read=0\nresult=fail\n");
        PostMessage(WM_CLOSE); return;
    }
    if(IsFbeTestScenario(L"custom-palette-settings-missing")) {
        g_paletteWarningInitialState = _Settings.GetInterfacePalette() == L"custom:restart-test" && !_Settings.GetInterfacePaletteError().IsEmpty() &&
            !ThemeManager::IsCustomPaletteActive() && ThemeManager::GetNamedPalette() == INTERFACE_PALETTE_CLASSIC &&
            _Settings.GetInterfaceTheme() == INTERFACE_THEME_AUTOMATIC;
        ThemeManager::SetSelectedTheme(INTERFACE_THEME_LIGHT);
        if(!::SetTimer(m_hWnd, 0x7421, 100, CheckPaletteWarningForTest)) {
            WritePortableStateTestText(CString(DeploymentContext::DiagnosticsDirectory().c_str()) + L"portable-state-report.txt", "result=fail\n");
            PostMessage(WM_CLOSE);
        }
        return;
    }
    if(IsFbeTestScenario(L"custom-palette-copy")) {
        bool passed = ThemeManager::ListCustomPalettesInProfile().empty();
        ThemeManager::CustomPalette exported; exported.id = L"import-test"; exported.name = L"Import test";
        exported.base = ThemeManager::CustomPaletteBase::Sepia;
        exported.present[THEME_COLOR_WINDOW] = true; exported.colors[THEME_COLOR_WINDOW] = RGB(20, 30, 40);
        exported.present[THEME_COLOR_TEXT] = true; exported.colors[THEME_COLOR_TEXT] = RGB(230, 220, 210);
        const CString exportPath = CString(DeploymentContext::DiagnosticsDirectory().c_str()) + L"palette-export.json";
        std::wstring ioError; ThemeManager::CustomPalette imported;
        passed = ThemeManager::ExportCustomPaletteToFile(exportPath, exported, ioError) &&
            ThemeManager::LoadCustomPaletteFromFile(exportPath, imported, ioError) && imported.id == exported.id &&
            imported.name == exported.name && imported.base == exported.base && passed;
        for(int role = 0; role < THEME_COLOR_COUNT; ++role)
            passed = imported.present[role] == exported.present[role] && (!exported.present[role] || imported.colors[role] == exported.colors[role]) && passed;
        {
            CSettingsGeneralPage page; CString error;
            passed = page.Create(m_hWnd) != NULL && passed;
            if(page.m_hWnd) {
                passed = page.StagePaletteImport(exportPath, error) && !ThemeManager::IsCustomPaletteActive() && passed;
                passed = !page.StagePaletteImport(exportPath, error) && !error.IsEmpty() && passed;
                passed = page.CancelChanges() && ThemeManager::ListCustomPalettesInProfile().empty() && passed;
                page.DestroyWindow();
            }
        }
        {
            CSettingsGeneralPage page; CString error;
            passed = page.Create(m_hWnd) != NULL && passed;
            if(page.m_hWnd) {
                passed = page.StagePaletteImport(exportPath, error) && passed;
                SettingsFileTransaction transaction; CString detail;
                passed = page.PrepareCommit(transaction, detail) && passed; page.Commit(); passed = transaction.Commit() && passed; page.FinishCommit();
                passed = _Settings.GetInterfacePalette() == L"custom:import-test" && ThemeManager::LoadCustomPaletteFromProfile(exported.id, imported, ioError) &&
                    imported.colors[THEME_COLOR_WINDOW] == exported.colors[THEME_COLOR_WINDOW] && passed;
                page.DestroyWindow(); _Settings.SetInterfacePalette(L"classic");
                passed = ThemeManager::DeleteCustomPaletteFromProfile(exported.id, ioError) && passed;
            }
        }
        HANDLE invalidFile = ::CreateFileW(exportPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if(invalidFile == INVALID_HANDLE_VALUE) passed = false;
        else { const char invalid[] = "{bad"; DWORD written = 0; passed = ::WriteFile(invalidFile, invalid, sizeof(invalid) - 1, &written, NULL) && written == sizeof(invalid) - 1 && passed; ::CloseHandle(invalidFile); }
        passed = !ThemeManager::LoadCustomPaletteFromFile(exportPath, imported, ioError) && !ioError.empty() && passed;
        {
            CSettingsGeneralPage page;
            passed = page.Create(m_hWnd) != NULL && passed;
            if(page.m_hWnd) {
                passed = !::IsWindowEnabled(page.GetDlgItem(IDC_PALETTE_ROLE)) && !::IsWindowEnabled(page.GetDlgItem(IDC_PALETTE_CHOOSE_COLOR)) &&
                    !::IsWindowEnabled(page.GetDlgItem(IDC_PALETTE_RENAME)) && !::IsWindowEnabled(page.GetDlgItem(IDC_PALETTE_DELETE)) &&
                    !page.StagePaletteRename(L"Built-in") && !page.StagePaletteDelete() && passed;
                struct PaletteTooltipSearch { HWND page; HWND found; } tooltipSearch{page.m_hWnd, NULL};
                ::EnumThreadWindows(::GetCurrentThreadId(), [](HWND window, LPARAM data) -> BOOL {
                    PaletteTooltipSearch& search = *reinterpret_cast<PaletteTooltipSearch*>(data);
                    wchar_t name[64] = {}; ::GetClassNameW(window, name, _countof(name));
                    if(wcscmp(name, TOOLTIPS_CLASSW) == 0) {
                        wchar_t text[2048] = {}; CToolInfo info(TTF_IDISHWND, ::GetDlgItem(search.page, IDC_PALETTE_RENAME), 0, NULL, text);
                        if(::SendMessageW(window, TTM_GETTOOLINFOW, 0, reinterpret_cast<LPARAM>(&info))) { search.found = window; return FALSE; }
                    }
                    return TRUE;
                }, reinterpret_cast<LPARAM>(&tooltipSearch));
                for(int id : {IDC_PALETTE_RENAME, IDC_PALETTE_DELETE}) {
                    const CString expected = FbeLoadRuntimeStringByKey(id == IDC_PALETTE_RENAME ? L"fbe.settings.tooltip.general.palette_rename" : L"fbe.settings.tooltip.general.palette_delete");
                    wchar_t text[2048] = {}; CToolInfo info(TTF_IDISHWND, page.GetDlgItem(id), 0, NULL, text);
                    passed = tooltipSearch.found && ::SendMessageW(tooltipSearch.found, TTM_GETTOOLINFOW, 0, reinterpret_cast<LPARAM>(&info)) &&
                        info.lpszText && !expected.IsEmpty() && expected == info.lpszText && passed;
                    RECT expectedRect = {}; ::GetWindowRect(page.GetDlgItem(id), &expectedRect);
                    ::MapWindowPoints(NULL, page.m_hWnd, reinterpret_cast<POINT*>(&expectedRect), 2);
                    bool areaFound = false;
                    const int count = tooltipSearch.found ? static_cast<int>(::SendMessageW(tooltipSearch.found, TTM_GETTOOLCOUNT, 0, 0)) : 0;
                    for(int tool = 0; tool < count; ++tool) {
                        wchar_t areaText[2048] = {}; TOOLINFOW area = {}; area.cbSize = sizeof(area); area.lpszText = areaText;
                        if(::SendMessageW(tooltipSearch.found, TTM_ENUMTOOLSW, tool, reinterpret_cast<LPARAM>(&area)) && area.hwnd == page.m_hWnd &&
                            !(area.uFlags & TTF_IDISHWND) && ::EqualRect(&area.rect, &expectedRect) && area.lpszText && expected == area.lpszText) areaFound = true;
                    }
                    passed = areaFound && passed;
                }
                passed = page.StagePaletteCopy(L"Cancelled copy") && !ThemeManager::IsCustomPaletteActive() && ::IsWindowEnabled(page.GetDlgItem(IDC_PALETTE_ROLE)) && passed;
                {
                    SettingsFileTransaction transaction; CString error;
                    passed = page.PrepareCommit(transaction, error) && ThemeManager::ListCustomPalettesInProfile().empty() && passed;
                }
                passed = page.CancelChanges() && !ThemeManager::IsCustomPaletteActive() && ThemeManager::ListCustomPalettesInProfile().empty() && passed;
                page.DestroyWindow();
            }
        }
        {
            CSettingsGeneralPage page;
            passed = page.Create(m_hWnd) != NULL && passed;
            if(page.m_hWnd) {
                passed = !page.StagePaletteCopy(L"") && page.StagePaletteCopy(L"My copy") && passed;
                const LRESULT countBeforeDuplicate = ::SendDlgItemMessageW(page, IDC_INTERFACE_PALETTE, CB_GETCOUNT, 0, 0);
                passed = !page.StagePaletteCopy(L"my COPY") &&
                    ::SendDlgItemMessageW(page, IDC_INTERFACE_PALETTE, CB_GETCOUNT, 0, 0) == countBeforeDuplicate && passed;
                SettingsFileTransaction transaction; CString error;
                passed = page.PrepareCommit(transaction, error) && ThemeManager::ListCustomPalettesInProfile().empty() && passed;
                page.Commit();
                passed = transaction.Commit() && passed;
                page.FinishCommit();
                const CString id = _Settings.GetInterfacePalette();
                const auto palettes = ThemeManager::ListCustomPalettesInProfile();
                passed = id.Left(7) == L"custom:" && palettes.size() == 1 && palettes[0].name == L"My copy" &&
                    ThemeManager::IsCustomPaletteActive() && _Settings.GetInterfacePaletteError().IsEmpty() && passed;
                page.DestroyWindow();
                _Settings.SetInterfacePalette(L"classic");
                std::wstring deletionError;
                passed = ThemeManager::DeleteCustomPaletteFromProfile(static_cast<LPCWSTR>(id.Mid(7)), deletionError) && passed;
            }
        }
        WritePortableStateTestText(CString(DeploymentContext::DiagnosticsDirectory().c_str()) + L"portable-state-report.txt",
            passed ? "custom-palette-copy=1\nresult=pass\n" : "custom-palette-copy=0\nresult=fail\n");
        PostMessage(WM_CLOSE); return;
    }
    if(IsFbeTestScenario(L"named-palette-settings-write")) {
        const InterfaceTheme original = _Settings.GetInterfaceTheme();
        bool passed = _Settings.GetInterfacePalette() == L"classic" && ThemeManager::GetNamedPalette() == INTERFACE_PALETTE_CLASSIC;
        _Settings.SetInterfacePalette(L"invalid/path");
        passed = _Settings.GetInterfacePalette() == L"classic" && passed;
        _Settings.SetInterfacePalette(L"sepia");
        passed = _Settings.GetInterfacePalette() == L"sepia" && ThemeManager::GetNamedPalette() == INTERFACE_PALETTE_SEPIA &&
            _Settings.GetInterfaceTheme() == original && passed;
        CSettings candidate;
        candidate.SetDefaults();
        candidate.SetInterfacePalette(L"graphite");
        passed = candidate.GetInterfacePalette() == L"graphite" && ThemeManager::GetNamedPalette() == INTERFACE_PALETTE_SEPIA && passed;
        _Settings.Save();
        WritePortableStateTestText(CString(DeploymentContext::DiagnosticsDirectory().c_str()) + L"portable-state-report.txt",
            passed ? "named-palette-settings-write=1\nresult=pass\n" : "named-palette-settings-write=0\nresult=fail\n");
        PostMessage(WM_CLOSE); return;
    }
    if(IsFbeTestScenario(L"named-palette-settings-read")) {
        const bool passed = _Settings.GetInterfacePalette() == L"sepia" && ThemeManager::GetNamedPalette() == INTERFACE_PALETTE_SEPIA &&
            _Settings.GetInterfaceTheme() == INTERFACE_THEME_AUTOMATIC;
        WritePortableStateTestText(CString(DeploymentContext::DiagnosticsDirectory().c_str()) + L"portable-state-report.txt",
            passed ? "named-palette-settings-restart=1\nresult=pass\n" : "named-palette-settings-restart=0\nresult=fail\n");
        PostMessage(WM_CLOSE); return;
    }
    if(IsFbeTestScenario(L"named-palette-core-runtime")) {
        HWND contrastTree = ::CreateWindowExW(0, WC_TREEVIEWW, L"", WS_CHILD, 0, 0, 40, 40, m_hWnd, NULL, _Module.GetModuleInstance(), NULL);
        HWND contrastList = ::CreateWindowExW(0, WC_LISTVIEWW, L"", WS_CHILD, 0, 0, 40, 40, m_hWnd, NULL, _Module.GetModuleInstance(), NULL);
        bool systemColorsRestored = contrastTree && contrastList;
        if(systemColorsRestored) {
            const COLORREF sentinel = RGB(13, 57, 91);
            ::SendMessage(contrastTree, TVM_SETBKCOLOR, 0, sentinel);
            ::SendMessage(contrastTree, TVM_SETTEXTCOLOR, 0, sentinel);
            ::SendMessage(contrastList, LVM_SETBKCOLOR, 0, sentinel);
            ::SendMessage(contrastList, LVM_SETTEXTBKCOLOR, 0, sentinel);
            ::SendMessage(contrastList, LVM_SETTEXTCOLOR, 0, sentinel);
            ThemeManager::RestoreSystemControlColors(contrastTree);
            ThemeManager::RestoreSystemControlColors(contrastList);
            systemColorsRestored = static_cast<COLORREF>(::SendMessage(contrastTree, TVM_GETBKCOLOR, 0, 0)) == ::GetSysColor(COLOR_WINDOW) &&
                static_cast<COLORREF>(::SendMessage(contrastTree, TVM_GETTEXTCOLOR, 0, 0)) == ::GetSysColor(COLOR_WINDOWTEXT) &&
                static_cast<COLORREF>(::SendMessage(contrastList, LVM_GETBKCOLOR, 0, 0)) == ::GetSysColor(COLOR_WINDOW) &&
                static_cast<COLORREF>(::SendMessage(contrastList, LVM_GETTEXTBKCOLOR, 0, 0)) == ::GetSysColor(COLOR_WINDOW) &&
                static_cast<COLORREF>(::SendMessage(contrastList, LVM_GETTEXTCOLOR, 0, 0)) == ::GetSysColor(COLOR_WINDOWTEXT);
        }
        if(contrastTree) ::DestroyWindow(contrastTree);
        if(contrastList) ::DestroyWindow(contrastList);
        ThemeManager::CustomPalette custom, roundTrip;
        std::wstring parseError;
        const std::wstring input = L"{\"schemaVersion\":1,\"id\":\"my-theme\",\"name\":\"Моя тема\",\"base\":\"sepia\",\"colors\":{\"window\":\"#F4F1EA\",\"unknown\":\"ignored\",\"selectionText\":\"#172637\"},\"unknown\":{\"path\":\"ignored\"}}";
        bool jsonPassed = ThemeManager::ParseCustomPalette(input, custom, parseError) && custom.id == L"my-theme" &&
            custom.name == L"Моя тема" && custom.base == ThemeManager::CustomPaletteBase::Sepia &&
            custom.author.empty() && custom.description.empty() &&
            custom.present[THEME_COLOR_WINDOW] && custom.colors[THEME_COLOR_WINDOW] == RGB(244, 241, 234) &&
            !custom.present[THEME_COLOR_CONTROL] && custom.present[THEME_COLOR_SELECTION_TEXT];
        jsonPassed = ThemeManager::ParseCustomPalette(ThemeManager::SerializeCustomPalette(custom), roundTrip, parseError) &&
            roundTrip.id == custom.id && roundTrip.name == custom.name && roundTrip.base == custom.base && jsonPassed;
        for(int role = 0; role < THEME_COLOR_COUNT; ++role)
            jsonPassed = roundTrip.present[role] == custom.present[role] && (!custom.present[role] || roundTrip.colors[role] == custom.colors[role]) && jsonPassed;
        for(const wchar_t* invalid : { L"{}", L"{\"schemaVersion\":2}", L"{\"schemaVersion\":1,\"id\":\"../x\",\"name\":\"x\",\"base\":\"light\"}",
            L"{\"schemaVersion\":1,\"id\":\"my-theme\",\"name\":\"x\",\"base\":\"light\",\"colors\":{\"text\":\"#GG0000\"}}",
            L"{\"schemaVersion\":1,\"id\":\"my-theme\",\"name\":\"x\",\"base\":\"light\",\"author\":{}}",
            L"{\"schemaVersion\":1,\"id\":\"my-theme\",\"name\":\"x\",\"base\":\"light\",\"description\":\"a\\u0000b\"}", L"[]" })
            jsonPassed = !ThemeManager::ParseCustomPalette(invalid, roundTrip, parseError) && !parseError.empty() && jsonPassed;
        jsonPassed = ThemeManager::SaveCustomPaletteToProfile(custom, false, parseError) && jsonPassed;
        jsonPassed = !ThemeManager::SaveCustomPaletteToProfile(custom, false, parseError) && !parseError.empty() && jsonPassed;
        ThemeManager::CustomPalette fromFile;
        jsonPassed = ThemeManager::LoadCustomPaletteFromProfile(custom.id, fromFile, parseError) && fromFile.name == custom.name &&
            fromFile.colors[THEME_COLOR_WINDOW] == custom.colors[THEME_COLOR_WINDOW] && jsonPassed;
        ThemeManager::CustomPalette updated = custom; updated.name = L"Updated";
        CString lockedPath(DeploymentContext::SettingsDirectory().c_str());
        if(lockedPath.Right(1) != L"\\") lockedPath += L"\\";
        lockedPath += L"InterfaceThemes\\my-theme.json";
        const CString tempPattern = lockedPath.Left(lockedPath.ReverseFind(L'\\') + 1) + L"fbe*.tmp";
        auto countTemporaryThemes = [&]() {
            WIN32_FIND_DATAW data = {}; HANDLE search = ::FindFirstFileW(tempPattern, &data); int count = 0;
            if(search != INVALID_HANDLE_VALUE) { do { ++count; } while(::FindNextFileW(search, &data)); ::FindClose(search); }
            return count;
        };
        std::wstring originalJson, afterFailedSave;
        const bool originalRead = FbeRuntimeLocalization::ReadUtf8TextFile(lockedPath, originalJson);
        const int temporaryBefore = countTemporaryThemes();
        HANDLE lock = ::CreateFileW(lockedPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        bool failedSavePreserved = false;
        if(lock != INVALID_HANDLE_VALUE) {
            const bool rejected = !ThemeManager::SaveCustomPaletteToProfile(updated, true, parseError) && !parseError.empty();
            ::CloseHandle(lock);
            failedSavePreserved = rejected && originalRead && FbeRuntimeLocalization::ReadUtf8TextFile(lockedPath, afterFailedSave) &&
                originalJson == afterFailedSave && countTemporaryThemes() == temporaryBefore;
        }
        jsonPassed = failedSavePreserved && jsonPassed;
        const CString secondPath = lockedPath.Left(lockedPath.ReverseFind(L'\\') + 1) + L"palette-transaction-probe.txt";
        auto writeProbe = [](const CString& path, const char* content) {
            HANDLE file = ::CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
            if(file == INVALID_HANDLE_VALUE) return false;
            DWORD written = 0; const DWORD length = static_cast<DWORD>(strlen(content));
            const bool ok = ::WriteFile(file, content, length, &written, NULL) && written == length;
            ::CloseHandle(file); return ok;
        };
        bool batchRollback = writeProbe(secondPath, "before");
        const int batchTemporaryBefore = countTemporaryThemes();
        {
            // Put the palette first: the locked second file forces a rollback after its replacement.
            SettingsFileTransaction batch;
            const CString batchStaged = SettingsFileTransaction::Temporary(secondPath);
            if(batchStaged.IsEmpty()) batchRollback = false;
            else {
                const bool palettePrepared = ThemeManager::PrepareCustomPaletteSave(updated, true, batch, parseError);
                batch.Add(secondPath, batchStaged);
                const bool secondPrepared = writeProbe(batchStaged, "after");
                HANDLE secondLock = ::CreateFileW(secondPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
                if(secondLock == INVALID_HANDLE_VALUE) batchRollback = false;
                else {
                    const bool rejected = palettePrepared && secondPrepared && !batch.Commit();
                    batchRollback = rejected && batch.Error() == ERROR_SHARING_VIOLATION && !batch.RollbackFailed() && batchRollback;
                    ::CloseHandle(secondLock);
                }
            }
        }
        std::wstring secondAfter, paletteAfterBatch;
        batchRollback = FbeRuntimeLocalization::ReadUtf8TextFile(lockedPath, paletteAfterBatch) && paletteAfterBatch == originalJson &&
            FbeRuntimeLocalization::ReadUtf8TextFile(secondPath, secondAfter) && secondAfter == L"before" &&
            countTemporaryThemes() == batchTemporaryBefore && batchRollback;
        ::DeleteFileW(secondPath);
        jsonPassed = batchRollback && jsonPassed;
        jsonPassed = ThemeManager::SaveCustomPaletteToProfile(updated, true, parseError) &&
            ThemeManager::LoadCustomPaletteFromProfile(updated.id, fromFile, parseError) && fromFile.name == L"Updated" && jsonPassed;
        jsonPassed = !ThemeManager::DeleteCustomPaletteFromProfile(L"../bad", parseError) && jsonPassed;
        CString corruptPath(DeploymentContext::SettingsDirectory().c_str());
        if(corruptPath.Right(1) != L"\\") corruptPath += L"\\";
        corruptPath += L"InterfaceThemes\\my-theme.json";
        HANDLE corrupt = ::CreateFileW(corruptPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if(corrupt == INVALID_HANDLE_VALUE) jsonPassed = false;
        else { const char bad[] = "{broken"; DWORD written = 0; jsonPassed = ::WriteFile(corrupt, bad, sizeof(bad) - 1, &written, NULL) && written == sizeof(bad) - 1 && jsonPassed; ::CloseHandle(corrupt); }
        jsonPassed = !ThemeManager::LoadCustomPaletteFromProfile(custom.id, fromFile, parseError) && fromFile.name == L"Updated" && jsonPassed;
        jsonPassed = ThemeManager::ListCustomPalettesInProfile().empty() && jsonPassed;
        jsonPassed = ThemeManager::DeleteCustomPaletteFromProfile(custom.id, parseError) && jsonPassed;
        const InterfaceTheme initialTheme = ThemeManager::GetSelectedTheme();
        const InterfacePalette initialPalette = ThemeManager::GetNamedPalette();
        const COLORREF classicWindow = ThemeManager::WindowColor();
        const bool highContrast = ThemeManager::IsHighContrast();
        const bool complexCodecPassed = VerifyComplexThemeCodec();
        bool passed = initialPalette == INTERFACE_PALETTE_CLASSIC && jsonPassed && systemColorsRestored && complexCodecPassed;
        passed = ThemeManager::SetNamedPalette(INTERFACE_PALETTE_SEPIA) && passed;
        const COLORREF inheritedControl = ThemeManager::ControlColor();
        passed = ThemeManager::SetCustomPalette(custom) && ThemeManager::IsCustomPaletteActive() && passed;
        if(!highContrast) passed = ThemeManager::WindowColor() == RGB(244, 241, 234) && ThemeManager::ControlColor() == inheritedControl && passed;
        CSettingsGeneralPage customPage;
        const bool customPageCreated = customPage.Create(m_hWnd) != NULL;
        passed = customPageCreated && passed;
        if(customPageCreated) {
            const HWND choice = customPage.GetDlgItem(IDC_INTERFACE_PALETTE);
            ::SendMessage(choice, CB_SETCURSEL, INTERFACE_PALETTE_CLASSIC, 0);
            BOOL handled = FALSE;
            customPage.OnInterfacePaletteChanged(CBN_SELCHANGE, IDC_INTERFACE_PALETTE, choice, handled);
            passed = ThemeManager::IsCustomPaletteActive() && customPage.CancelChanges() && ThemeManager::IsCustomPaletteActive() && passed;
            if(!highContrast) passed = ThemeManager::WindowColor() == RGB(244, 241, 234) && passed;
            customPage.DestroyWindow();
        }
        ThemeManager::CustomPalette invalidCustom = custom; invalidCustom.id = L"../bad";
        passed = !ThemeManager::SetCustomPalette(invalidCustom) && ThemeManager::IsCustomPaletteActive() && passed;
        passed = ThemeManager::SetNamedPalette(INTERFACE_PALETTE_CLASSIC) && !ThemeManager::IsCustomPaletteActive() &&
            ThemeManager::WindowColor() == classicWindow && ThemeManager::GetSelectedTheme() == initialTheme && passed;
        CSettingsGeneralPage palettePage;
        const bool pageCreated = palettePage.Create(m_hWnd) != NULL;
        passed = pageCreated && passed;
        if(pageCreated) {
            const HWND choice = palettePage.GetDlgItem(IDC_INTERFACE_PALETTE);
            BOOL handled = FALSE;
            passed = choice && ::SendMessage(choice, CB_GETCOUNT, 0, 0) == INTERFACE_PALETTE_COUNT &&
                ::SendMessage(choice, CB_GETCURSEL, 0, 0) == INTERFACE_PALETTE_CLASSIC && passed;
            ::SendMessage(choice, CB_SETCURSEL, CSettingsGeneralPage::RowForPalette(INTERFACE_PALETTE_SEPIA), 0);
            palettePage.OnInterfacePaletteChanged(CBN_SELCHANGE, IDC_INTERFACE_PALETTE, choice, handled);
            COLORREF preview[THEME_COLOR_COUNT] = {};
            ThemeManager::PreviewColors(initialTheme, INTERFACE_PALETTE_SEPIA, NULL, preview);
            if(!highContrast) passed = preview[THEME_COLOR_WINDOW] != ThemeManager::WindowColor() && passed;
            passed = ThemeManager::GetNamedPalette() == INTERFACE_PALETTE_CLASSIC && _Settings.GetInterfacePalette() == L"classic" && passed;
            passed = palettePage.CancelChanges() && ThemeManager::GetNamedPalette() == INTERFACE_PALETTE_CLASSIC && passed;
            ::SendMessage(choice, CB_SETCURSEL, CSettingsGeneralPage::RowForPalette(INTERFACE_PALETTE_SEPIA), 0);
            palettePage.OnInterfacePaletteChanged(CBN_SELCHANGE, IDC_INTERFACE_PALETTE, choice, handled);
            palettePage.Commit();
            passed = _Settings.GetInterfacePalette() == L"sepia" && ThemeManager::GetNamedPalette() == INTERFACE_PALETTE_SEPIA && passed;
            palettePage.DestroyWindow();
            _Settings.SetInterfacePalette(L"classic");
            ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
        }
        auto contrast = [](COLORREF first, COLORREF second) {
            auto luminance = [](COLORREF color) {
                auto linear = [](BYTE value) { const double channel = value / 255.0; return channel <= 0.04045 ? channel / 12.92 : pow((channel + 0.055) / 1.055, 2.4); };
                return 0.2126 * linear(GetRValue(color)) + 0.7152 * linear(GetGValue(color)) + 0.0722 * linear(GetBValue(color));
            };
            const double a = luminance(first), b = luminance(second);
            return ((std::max)(a, b) + 0.05) / ((std::min)(a, b) + 0.05);
        };
        if(ThemeManager::IsDarkModeSupported()) {
            for(InterfacePalette palette : {INTERFACE_PALETTE_GRAPHITE, INTERFACE_PALETTE_NAVY, INTERFACE_PALETTE_SEPIA}) {
                passed = ThemeManager::SetNamedPalette(palette) && ThemeManager::GetNamedPalette() == palette && passed;
                for(int role = 0; role < THEME_COLOR_COUNT; ++role) passed = ThemeManager::Brush(static_cast<ThemeColorRole>(role)) != NULL && passed;
                if(!highContrast) {
                    passed = ThemeManager::WindowColor() != classicWindow && passed;
                    for(ThemeColorRole background : {THEME_COLOR_WINDOW, THEME_COLOR_CONTROL, THEME_COLOR_HOVER, THEME_COLOR_PRESSED})
                        passed = contrast(ThemeManager::TextColor(), ThemeManager::Color(background)) >= 4.5 && passed;
                    passed = contrast(ThemeManager::SelectionTextColor(), ThemeManager::SelectionBackgroundColor()) >= 4.5 && passed;
                }
            }
        } else {
            passed = !ThemeManager::SetNamedPalette(INTERFACE_PALETTE_GRAPHITE) && ThemeManager::SetNamedPalette(INTERFACE_PALETTE_SEPIA) && passed;
        }
        const InterfacePalette retained = ThemeManager::GetNamedPalette();
        passed = !ThemeManager::SetNamedPalette(static_cast<InterfacePalette>(-1)) && ThemeManager::GetNamedPalette() == retained && passed;
        const DWORD before = ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
        for(int i = 0; i < 20; ++i) passed = ThemeManager::SetNamedPalette(i % 2 ? INTERFACE_PALETTE_CLASSIC : INTERFACE_PALETTE_SEPIA) && passed;
        const DWORD after = ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
        passed = after <= before + 2 && ThemeManager::GetSelectedTheme() == initialTheme && passed;
        passed = ThemeManager::SetNamedPalette(initialPalette) && ThemeManager::WindowColor() == classicWindow && passed;
        CStringA report;
        report.Format("named-palette-core=%d\ncomplex-theme-codec=%d\nresult=%s\n",
            passed, complexCodecPassed, passed ? "pass" : "fail");
        WritePortableStateTestText(CString(DeploymentContext::DiagnosticsDirectory().c_str()) + L"portable-state-report.txt", report);
        PostMessage(WM_CLOSE); return;
    }
    if(IsFbeTestScenario(L"interface-legacy-platform-runtime")) {
        const bool unsupported = !ThemeManager::IsDarkModeSupported();
        ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK);
        const bool noDark = !ThemeManager::IsDark() && !ThemeManager::SetNamedPalette(INTERFACE_PALETTE_GRAPHITE);
        const bool latte = ThemeManager::SetNamedPalette(INTERFACE_PALETTE_CATPPUCCIN_LATTE) && ThemeManager::UsesPaletteSurface();
        const bool sepia = ThemeManager::SetNamedPalette(INTERFACE_PALETTE_SEPIA) && ThemeManager::UsesPaletteSurface();
        ThemeManager::CustomPalette palette; palette.id = L"legacy-light-probe"; palette.name = L"Legacy light probe";
        palette.base = ThemeManager::CustomPaletteBase::Light; palette.present[THEME_COLOR_CONTROL] = true;
        palette.colors[THEME_COLOR_CONTROL] = RGB(177, 213, 231);
        const bool custom = ThemeManager::SetCustomPalette(palette) && ThemeManager::UsesPaletteSurface() && !ThemeManager::IsDark();
        ShowWindow(SW_MAXIMIZE); UpdateLayout(); ::SetForegroundWindow(m_hWnd);
        ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
        ::RedrawWindow(m_hWndStatusBar, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
        RECT rect = {}; ::GetClientRect(m_hWndStatusBar, &rect); HDC dc = ::GetDC(m_hWndStatusBar);
        const COLORREF pixel = dc && rect.bottom > 4 ? ::GetPixel(dc, 2, rect.bottom / 2) : CLR_INVALID;
        if(dc) ::ReleaseDC(m_hWndStatusBar, dc);
        const bool actualPixel = pixel == palette.colors[THEME_COLOR_CONTROL];
        CSettingsGeneralPage page;
        bool policy = page.Create(m_hWnd) != NULL;
        if(policy) {
            const HWND choices = page.GetDlgItem(IDC_INTERFACE_THEME); BOOL handled = FALSE;
            ::SendMessageW(choices, CB_SETCURSEL, INTERFACE_THEME_DARK, 0);
            page.OnInterfaceThemeChanged(CBN_SELCHANGE, IDC_INTERFACE_THEME, choices, handled);
            policy = ::SendMessageW(choices, CB_GETCURSEL, 0, 0) != INTERFACE_THEME_DARK &&
                ::IsWindowVisible(page.GetDlgItem(IDC_INTERFACE_THEME_NOTE)) == FALSE &&
                (::GetWindowLongPtrW(page.GetDlgItem(IDC_INTERFACE_THEME_NOTE), GWL_STYLE) & WS_VISIBLE) != 0;
            page.CancelChanges(); page.DestroyWindow();
        }
        const bool passed = unsupported && noDark && latte && sepia && custom && actualPixel && policy;
        CStringA report; report.Format("unsupported=%d\nno-dark=%d\nlatte=%d\nsepia=%d\ncustom=%d\nactual-pixel=%d\npolicy=%d\nresult=%s\n",
            unsupported, noDark, latte, sepia, custom, actualPixel, policy, passed ? "pass" : "fail");
        WritePortableStateTestText(CString(DeploymentContext::DiagnosticsDirectory().c_str()) + L"portable-state-report.txt", report);
        PostMessage(WM_CLOSE); return;
    }
    if(IsFbeTestScenario(L"interface-high-contrast-runtime")) {
        ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_FORCE_HIGH_CONTRAST", L"0");
        ThemeManager::RefreshSystemTheme();
        ThemeManager::CustomPalette palette;
        palette.id = L"contrast-probe"; palette.name = L"Contrast probe"; palette.base = ThemeManager::CustomPaletteBase::Light;
        palette.present[THEME_COLOR_WINDOW] = palette.present[THEME_COLOR_CONTROL] = palette.present[THEME_COLOR_TEXT] = true;
        palette.colors[THEME_COLOR_WINDOW] = RGB(31, 67, 101); palette.colors[THEME_COLOR_CONTROL] = RGB(91, 137, 181);
        palette.colors[THEME_COLOR_TEXT] = RGB(227, 233, 239);
        const bool applied = ThemeManager::SetCustomPalette(palette);
        ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
        const bool customBefore = applied && ThemeManager::UsesPaletteSurface() &&
            ThemeManager::Color(THEME_COLOR_WINDOW) == palette.colors[THEME_COLOR_WINDOW];
        ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_FORCE_HIGH_CONTRAST", L"1");
        const bool entered = ThemeManager::RefreshSystemTheme() && ThemeManager::IsHighContrast() && !ThemeManager::UsesPaletteSurface();
        const bool systemColors = ThemeManager::WindowColor() == ::GetSysColor(COLOR_WINDOW) &&
            ThemeManager::ControlColor() == ::GetSysColor(COLOR_BTNFACE) && ThemeManager::TextColor() == ::GetSysColor(COLOR_WINDOWTEXT) &&
            ThemeManager::SelectionBackgroundColor() == ::GetSysColor(COLOR_HIGHLIGHT) &&
            ThemeManager::SelectionTextColor() == ::GetSysColor(COLOR_HIGHLIGHTTEXT);
        const HWND tree = m_document_tree.m_tree.m_tree;
        const bool treeSystem = ::IsWindow(tree) && static_cast<COLORREF>(::SendMessageW(tree, TVM_GETBKCOLOR, 0, 0)) == ::GetSysColor(COLOR_WINDOW) &&
            static_cast<COLORREF>(::SendMessageW(tree, TVM_GETTEXTCOLOR, 0, 0)) == ::GetSysColor(COLOR_WINDOWTEXT);
        struct ContrastMenuProbe {
            HWND owner; HMENU menu; bool observed=false, native=false;
            static void CALLBACK Tick(HWND,UINT,UINT_PTR timer,DWORD) {
                ::KillTimer(NULL,timer);
                auto* self=reinterpret_cast<ContrastMenuProbe*>(::GetPropW(PluginOptionsProbe::dialog,L"FBE.HighContrastMenuProbe"));
                if(self) {
                    MENUITEMINFOW info={}; info.cbSize=sizeof(info); info.fMask=MIIM_FTYPE;
                    self->observed=true; self->native=::GetMenuItemInfoW(self->menu,0,TRUE,&info) && !(info.fType&MFT_OWNERDRAW) &&
                        !::GetPropW(self->owner,L"FBE.Test.MenuRenderActive");
                }
                ::EndMenu();
            }
        } menuProbe={m_hWnd,::CreatePopupMenu()};
        bool nativeMenu=false;
        if(menuProbe.menu && ::AppendMenuW(menuProbe.menu,MF_STRING,0xdfe1,L"High contrast menu")) {
            PluginOptionsProbe::dialog=m_hWnd; ::SetPropW(m_hWnd,L"FBE.HighContrastMenuProbe",&menuProbe);
            const UINT_PTR timer=::SetTimer(NULL,0,100,ContrastMenuProbe::Tick);
            RECT bounds={}; ::GetWindowRect(m_hWnd,&bounds);
            if(timer) ThemeManager::TrackPopupMenu(menuProbe.menu,TPM_NONOTIFY,bounds.left+40,bounds.top+40,m_hWnd);
            ::KillTimer(NULL,timer); ::RemovePropW(m_hWnd,L"FBE.HighContrastMenuProbe");
            nativeMenu=timer && menuProbe.observed && menuProbe.native;
        }
        if(menuProbe.menu) ::DestroyMenu(menuProbe.menu);
        const bool retained = ThemeManager::IsCustomPaletteActive();
        ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_FORCE_HIGH_CONTRAST", L"0");
        const bool exited = ThemeManager::RefreshSystemTheme() && !ThemeManager::IsHighContrast() && ThemeManager::UsesPaletteSurface();
        const bool restored = ThemeManager::IsCustomPaletteActive() && ThemeManager::WindowColor() == palette.colors[THEME_COLOR_WINDOW] &&
            ThemeManager::ControlColor() == palette.colors[THEME_COLOR_CONTROL] && ThemeManager::TextColor() == palette.colors[THEME_COLOR_TEXT];

        auto menuCaptionsFit = [&]() {
            HDC dc = ::GetDC(m_MenuBar); if(!dc) return false;
            HFONT font = reinterpret_cast<HFONT>(::SendMessageW(m_MenuBar, WM_GETFONT, 0, 0));
            HGDIOBJ oldFont = font ? ::SelectObject(dc, font) : NULL;
            const int count = m_MenuBar.GetButtonCount();
            const HMENU sourceMenu = m_MenuBar.GetMenu();
            bool fits = sourceMenu && count > 0 && ::GetMenuItemCount(sourceMenu) == count;
            for(int index = 0; index < count; ++index) {
                TBBUTTON button = {}; RECT bounds = {}, measured = {}; wchar_t text[256] = {}, sourceText[256] = {};
                const bool read = ::SendMessageW(m_MenuBar, TB_GETBUTTON, index, reinterpret_cast<LPARAM>(&button)) &&
                    ::SendMessageW(m_MenuBar, TB_GETITEMRECT, index, reinterpret_cast<LPARAM>(&bounds)) &&
                    ::SendMessageW(m_MenuBar, TB_GETBUTTONTEXTW, button.idCommand, reinterpret_cast<LPARAM>(text)) > 0 &&
                    sourceMenu && ::GetMenuStringW(sourceMenu, index, sourceText, _countof(sourceText), MF_BYPOSITION) > 0;
                if(!read || wcscmp(text, sourceText) != 0 || !::DrawTextW(dc, sourceText, -1, &measured, DT_CALCRECT | DT_SINGLELINE) ||
                    measured.right > bounds.right - bounds.left) fits = false;
            }
            if(oldFont) ::SelectObject(dc, oldFont); ::ReleaseDC(m_MenuBar, dc); return fits;
        };
        ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_FORCE_HIGH_CONTRAST", L"1");
        ThemeManager::RefreshSystemTheme();
        const bool captionsBefore = menuCaptionsFit();
        struct SettingsMenuProbe {
            HWND owner; bool posted = false;
            static void CALLBACK Tick(HWND, UINT, UINT_PTR timer, DWORD) {
                auto* self = reinterpret_cast<SettingsMenuProbe*>(::GetPropW(PluginOptionsProbe::dialog, L"FBE.HighContrastSettingsProbe"));
                if(!self) return;
                ::EnumThreadWindows(::GetCurrentThreadId(), [](HWND dialog, LPARAM data) -> BOOL {
                    auto* probe = reinterpret_cast<SettingsMenuProbe*>(data);
                    if(::GetWindow(dialog, GW_OWNER) != probe->owner || !::GetPropW(dialog, L"FBE_THEME_TEST_SETTINGS_READY")) return TRUE;
                    HWND paletteChoice = NULL;
                    ::EnumChildWindows(dialog, [](HWND child, LPARAM target) -> BOOL {
                        if(::GetDlgCtrlID(child) == IDC_INTERFACE_PALETTE) { *reinterpret_cast<HWND*>(target) = child; return FALSE; }
                        return TRUE;
                    }, reinterpret_cast<LPARAM>(&paletteChoice));
                    if(!paletteChoice || !::GetDlgItem(dialog, IDOK)) return TRUE;
                    const int row = CSettingsGeneralPage::RowForPalette(INTERFACE_PALETTE_SEPIA);
                    if(::SendMessageW(paletteChoice, CB_SETCURSEL, row, 0) == CB_ERR) return TRUE;
                    ::SendMessageW(::GetParent(paletteChoice), WM_COMMAND, MAKEWPARAM(IDC_INTERFACE_PALETTE, CBN_SELCHANGE), reinterpret_cast<LPARAM>(paletteChoice));
                    probe->posted = ::PostMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), reinterpret_cast<LPARAM>(::GetDlgItem(dialog, IDOK))) != FALSE;
                    return FALSE;
                }, reinterpret_cast<LPARAM>(self));
                if(self->posted) ::KillTimer(NULL, timer);
            }
        } settingsProbe{m_hWnd};
        PluginOptionsProbe::dialog = m_hWnd; ::SetPropW(m_hWnd, L"FBE.HighContrastSettingsProbe", &settingsProbe);
        const UINT_PTR settingsTimer = ::SetTimer(NULL, 0, 50, SettingsMenuProbe::Tick);
        if(settingsTimer) ::SendMessageW(m_hWnd, WM_COMMAND, MAKEWPARAM(ID_VIEW_OPTIONS, 0), 0);
        if(settingsTimer) ::KillTimer(NULL, settingsTimer);
        ::RemovePropW(m_hWnd, L"FBE.HighContrastSettingsProbe");
        const bool switched = settingsProbe.posted && _Settings.GetInterfacePalette() == L"sepia" && ThemeManager::GetNamedPalette() == INTERFACE_PALETTE_SEPIA;
        const bool menuWidth = captionsBefore && switched && menuCaptionsFit();
        ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_FORCE_HIGH_CONTRAST", NULL); ThemeManager::RefreshSystemTheme();
        const bool passed = customBefore && entered && systemColors && treeSystem && nativeMenu && retained && exited && restored && menuWidth;
        CStringA report; report.Format("custom-before=%d\nentered=%d\nsystem-colors=%d\ntree-system=%d\nnative-menu=%d\nretained=%d\nexited=%d\nrestored=%d\nmenu-width=%d\nresult=%s\n",
            customBefore, entered, systemColors, treeSystem, nativeMenu, retained, exited, restored, menuWidth, passed ? "pass" : "fail");
        WritePortableStateTestText(CString(DeploymentContext::DiagnosticsDirectory().c_str()) + L"portable-state-report.txt", report);
        PostMessage(WM_CLOSE); return;
    }
    if(IsFbeTestScenario(L"interface-theme-policy-runtime")) {
        wchar_t mouseFlag[2] = {};
        const bool checkVisibleTooltip = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_THEME_MOUSE", mouseFlag, _countof(mouseFlag)) && mouseFlag[0] == L'1';
        POINT originalCursor = {};
        const bool cursorSaved = !checkVisibleTooltip || ::GetCursorPos(&originalCursor);
        struct CursorRestore { POINT position; bool active; ~CursorRestore() { if(active) ::SetCursorPos(position.x, position.y); } } cursorRestore{originalCursor, checkVisibleTooltip && cursorSaved};
        if(checkVisibleTooltip) { ShowWindow(SW_SHOWNORMAL); ::SetForegroundWindow(m_hWnd); }
        _Settings.SetInterfaceTheme(INTERFACE_THEME_DARK);
        _Settings.SetInterfacePalette(L"graphite");
        CSettingsGeneralPage fallbackPage(false);
        bool fallbackPreserved = fallbackPage.Create(m_hWnd) != NULL;
        if(fallbackPreserved) {
            fallbackPreserved = ::SendMessage(fallbackPage.GetDlgItem(IDC_INTERFACE_PALETTE), CB_GETCURSEL, 0, 0) == INTERFACE_PALETTE_CLASSIC;
            fallbackPage.Commit();
            fallbackPreserved = _Settings.GetInterfacePalette() == L"graphite" && fallbackPreserved;
            fallbackPage.MakeAppearanceOnly();
            HWND note = fallbackPage.GetDlgItem(IDC_INTERFACE_THEME_NOTE);
            RECT noteClient = {}; ::GetClientRect(note, &noteClient);
            CString noteText; fallbackPage.GetDlgItemText(IDC_INTERFACE_THEME_NOTE, noteText);
            HDC noteDc = ::GetDC(note);
            if(noteDc) {
                HFONT font = reinterpret_cast<HFONT>(::SendMessage(note, WM_GETFONT, 0, 0));
                HGDIOBJ previous = font ? ::SelectObject(noteDc, font) : NULL;
                RECT required = {0, 0, noteClient.right, 0};
                ::DrawTextW(noteDc, noteText, noteText.GetLength(), &required, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
                fallbackPreserved = !noteText.IsEmpty() && required.bottom <= noteClient.bottom && fallbackPreserved;
                if(previous) ::SelectObject(noteDc, previous);
                ::ReleaseDC(note, noteDc);
            } else fallbackPreserved = false;
            fallbackPage.DestroyWindow();
        }
        _Settings.SetInterfacePalette(L"classic");
        CSettingsGeneralPage page(false);
        CStringA comboPixelDiagnostics;
        bool passed = page.Create(m_hWnd) != NULL && fallbackPreserved && cursorSaved;
        if(passed) {
            page.ConfigureInterfaceTheme(false);
            const HWND choice = page.GetDlgItem(IDC_INTERFACE_THEME);
            passed = ::SendMessage(choice, CB_GETCOUNT, 0, 0) == 3 && ::SendMessage(choice, CB_GETCURSEL, 0, 0) == INTERFACE_THEME_LIGHT &&
                ::GetWindowTextLength(page.GetDlgItem(IDC_INTERFACE_THEME_NOTE)) > 0 && passed;
            comboPixelDiagnostics.AppendFormat("theme-initial=%d\n", passed);
            RECT notice = {}, openGroup = {}, interfaceGroup = {};
            ::GetWindowRect(page.GetDlgItem(IDC_INTERFACE_THEME_NOTE), &notice);
            ::GetWindowRect(page.GetDlgItem(IDC_SETTINGS_OTHER_OPEN_GROUP), &openGroup);
            ::GetWindowRect(page.GetDlgItem(IDC_OPTIONS_INTERFACE_GROUP), &interfaceGroup);
            passed = passed && notice.bottom <= openGroup.top && notice.right <= interfaceGroup.right && notice.left >= interfaceGroup.left;
            comboPixelDiagnostics.AppendFormat("theme-layout=%d\n", passed);
            const InterfaceTheme themeBeforeSelection = ThemeManager::GetSelectedTheme();
            page.SendMessage(WM_COMMAND, MAKEWPARAM(IDC_INTERFACE_THEME, CBN_DROPDOWN), reinterpret_cast<LPARAM>(choice));
            ::SendMessage(choice, CB_SETCURSEL, INTERFACE_THEME_AUTOMATIC, 0);
            page.SendMessage(WM_COMMAND, MAKEWPARAM(IDC_INTERFACE_THEME, CBN_SELCHANGE), reinterpret_cast<LPARAM>(choice));
            page.SendMessage(WM_COMMAND, MAKEWPARAM(IDC_INTERFACE_THEME, CBN_SELENDCANCEL), reinterpret_cast<LPARAM>(choice));
            passed = passed && ::SendMessage(choice, CB_GETCURSEL, 0, 0) == INTERFACE_THEME_LIGHT &&
                ThemeManager::GetSelectedTheme() == themeBeforeSelection;
            comboPixelDiagnostics.AppendFormat("theme-cancel-selection=%d\n", passed);
            page.Commit(); passed = passed && _Settings.GetInterfaceTheme() == INTERFACE_THEME_DARK;
            page.CancelChanges(); passed = passed && _Settings.GetInterfaceTheme() == INTERFACE_THEME_DARK;
            comboPixelDiagnostics.AppendFormat("theme-preserve=%d\n", passed);
            ::SendMessage(choice, CB_SETCURSEL, INTERFACE_THEME_AUTOMATIC, 0);
            page.SendMessage(WM_COMMAND, MAKEWPARAM(IDC_INTERFACE_THEME, CBN_SELCHANGE), reinterpret_cast<LPARAM>(choice));
            page.Commit(); passed = passed && _Settings.GetInterfaceTheme() == INTERFACE_THEME_AUTOMATIC;
            comboPixelDiagnostics.AppendFormat("theme-automatic=%d\n", passed);
            _Settings.SetInterfaceTheme(INTERFACE_THEME_DARK); page.ConfigureInterfaceTheme(false);
            page.SendMessage(WM_COMMAND, MAKEWPARAM(IDC_INTERFACE_THEME, CBN_SELENDOK), reinterpret_cast<LPARAM>(choice));
            page.Commit(); passed = passed && _Settings.GetInterfaceTheme() == INTERFACE_THEME_LIGHT;
            comboPixelDiagnostics.AppendFormat("theme-commit=%d\n", passed);
            _Settings.SetInterfaceTheme(INTERFACE_THEME_DARK); page.ConfigureInterfaceTheme(true);
            passed = passed && ::SendMessage(choice, CB_GETCOUNT, 0, 0) == 3 && ::SendMessage(choice, CB_GETCURSEL, 0, 0) == INTERFACE_THEME_DARK;
            page.ConfigureInterfaceTheme(false);
            const HWND paletteChoice = page.GetDlgItem(IDC_INTERFACE_PALETTE);
            comboPixelDiagnostics.AppendFormat("phase-theme=%d\n", passed);
            BOOL handled = FALSE;
            const HFONT originalFont = reinterpret_cast<HFONT>(::SendMessage(paletteChoice, WM_GETFONT, 0, 0));
            const HFONT largeFont = ::CreateFontW(-28, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            if(largeFont) {
                ::SendMessage(paletteChoice, WM_SETFONT, reinterpret_cast<WPARAM>(largeFont), FALSE);
                HDC fontDc = ::GetDC(paletteChoice); HGDIOBJ oldFont = fontDc ? ::SelectObject(fontDc, largeFont) : NULL;
                TEXTMETRICW fontMetrics = {}; const bool measuredFont = fontDc && ::GetTextMetricsW(fontDc, &fontMetrics);
                passed = measuredFont && ::SendMessage(paletteChoice, CB_GETITEMHEIGHT, 0, 0) > fontMetrics.tmHeight && passed;
                if(oldFont) ::SelectObject(fontDc, oldFont); if(fontDc) ::ReleaseDC(paletteChoice, fontDc);
                ::SendMessage(paletteChoice, WM_SETFONT, reinterpret_cast<WPARAM>(originalFont), FALSE);
                ::DeleteObject(largeFont);
            } else passed = false;
            HDC display = ::GetDC(page.m_hWnd), memory = display ? ::CreateCompatibleDC(display) : NULL;
            HBITMAP canvas = display ? ::CreateCompatibleBitmap(display, 300, 30) : NULL;
            HGDIOBJ oldCanvas = memory && canvas ? ::SelectObject(memory, canvas) : NULL;
            if(!memory || !canvas) passed = false;
            else {
                DRAWITEMSTRUCT draw = {}; draw.CtlType = ODT_COMBOBOX; draw.hwndItem = paletteChoice; draw.CtlID = IDC_INTERFACE_PALETTE;
                draw.hDC = memory; draw.rcItem = {0, 0, 300, 30};
                draw.itemID = CSettingsGeneralPage::RowForPalette(INTERFACE_PALETTE_GRAPHITE); page.OnDrawThemeItem(WM_DRAWITEM, 0, reinterpret_cast<LPARAM>(&draw), handled);
                passed = ::GetTextColor(memory) == ThemeManager::DisabledTextColor() && passed;
                draw.itemID = CSettingsGeneralPage::RowForPalette(INTERFACE_PALETTE_SEPIA); page.OnDrawThemeItem(WM_DRAWITEM, 0, reinterpret_cast<LPARAM>(&draw), handled);
                passed = ::GetTextColor(memory) == ThemeManager::TextColor() && passed;
                draw.CtlID = IDC_INTERFACE_THEME; draw.hwndItem = choice; draw.itemID = INTERFACE_THEME_DARK;
                page.OnDrawThemeItem(WM_DRAWITEM, 0, reinterpret_cast<LPARAM>(&draw), handled);
                passed = ::GetTextColor(memory) == ThemeManager::DisabledTextColor() && passed;
            }
            if(oldCanvas) ::SelectObject(memory, oldCanvas);
            if(canvas) ::DeleteObject(canvas); if(memory) ::DeleteDC(memory); if(display) ::ReleaseDC(page.m_hWnd, display);
            struct PolicyTip { HWND control; CString text; } tip{paletteChoice, CString()};
            ::EnumThreadWindows(::GetCurrentThreadId(), [](HWND window, LPARAM data) -> BOOL {
                auto& target = *reinterpret_cast<PolicyTip*>(data);
                wchar_t name[64] = {}; ::GetClassNameW(window, name, _countof(name));
                if(wcscmp(name, TOOLTIPS_CLASSW) != 0) return TRUE;
                wchar_t value[2048] = {}; CToolInfo info(TTF_IDISHWND, target.control, 0, NULL, value);
                if(!::SendMessageW(window, TTM_GETTOOLINFOW, 0, reinterpret_cast<LPARAM>(&info))) return TRUE;
                target.text = info.lpszText; return FALSE;
            }, reinterpret_cast<LPARAM>(&tip));
            const CString unavailableTip = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.unavailable", L"This dark palette requires Windows 10 (1809) or newer.");
            passed = tip.text.Find(unavailableTip) >= 0 && passed;
            comboPixelDiagnostics.AppendFormat("phase-draw=%d\n", passed);
            // Check the actual dropdown tools: light choices must not inherit
            // the explanatory text meant for unavailable dark choices.
            ::ShowWindow(page.m_hWnd, SW_SHOW);
            for(HWND combo : {choice, paletteChoice}) {
                COMBOBOXINFO info = {}; info.cbSize = sizeof(info);
                if(!::GetComboBoxInfo(combo, &info) || !info.hwndList) { passed = false; continue; }
                ::SendMessage(combo, CB_SHOWDROPDOWN, TRUE, 0);
                const int lightIndex = combo == choice ? INTERFACE_THEME_LIGHT : CSettingsGeneralPage::RowForPalette(INTERFACE_PALETTE_CLASSIC);
                const int darkIndex = combo == choice ? INTERFACE_THEME_DARK : CSettingsGeneralPage::RowForPalette(INTERFACE_PALETTE_GRAPHITE);
                for(int index : {lightIndex, darkIndex}) {
                    RECT itemRect = {};
                    if(::SendMessage(info.hwndList, LB_GETITEMRECT, index, reinterpret_cast<LPARAM>(&itemRect)) == LB_ERR) { passed = false; continue; }
                    ::SendMessage(info.hwndList, WM_MOUSEMOVE, 0, MAKELPARAM((itemRect.left + itemRect.right) / 2, (itemRect.top + itemRect.bottom) / 2));
                    PolicyTip listTip{info.hwndList, CString()};
                    ::EnumThreadWindows(::GetCurrentThreadId(), [](HWND window, LPARAM data) -> BOOL {
                        auto& target = *reinterpret_cast<PolicyTip*>(data);
                        wchar_t name[64] = {}; ::GetClassNameW(window, name, _countof(name));
                        if(wcscmp(name, TOOLTIPS_CLASSW) != 0) return TRUE;
                        wchar_t value[2048] = {}; CToolInfo info(TTF_IDISHWND, target.control, 0, NULL, value);
                        if(!::SendMessageW(window, TTM_GETTOOLINFOW, 0, reinterpret_cast<LPARAM>(&info))) return TRUE;
                        target.text = info.lpszText; return FALSE;
                    }, reinterpret_cast<LPARAM>(&listTip));
                    passed = !listTip.text.IsEmpty() && ((listTip.text.Find(unavailableTip) >= 0) == (index == darkIndex)) && passed;
                    if(checkVisibleTooltip && cursorSaved) {
                        POINT screenPoint = {(itemRect.left + itemRect.right) / 2, (itemRect.top + itemRect.bottom) / 2};
                        ::ClientToScreen(info.hwndList, &screenPoint);
                        const bool moved = ::SetCursorPos(screenPoint.x, screenPoint.y) != FALSE;
                        bool visible = false;
                        const ULONGLONG deadline = ::GetTickCount64() + 1800;
                        while(moved && !visible && ::GetTickCount64() < deadline) {
                            MSG message = {};
                            while(::PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) { ::TranslateMessage(&message); ::DispatchMessageW(&message); }
                            std::pair<HWND, bool> current{info.hwndList, false};
                            ::EnumThreadWindows(::GetCurrentThreadId(), [](HWND window, LPARAM data) -> BOOL {
                                auto& result = *reinterpret_cast<std::pair<HWND, bool>*>(data);
                                wchar_t name[64] = {}; ::GetClassNameW(window, name, _countof(name));
                                if(wcscmp(name, TOOLTIPS_CLASSW) != 0 || !::IsWindowVisible(window)) return TRUE;
                                TOOLINFOW tool = {}; tool.cbSize = sizeof(tool);
                                if(::SendMessageW(window, TTM_GETCURRENTTOOLW, 0, reinterpret_cast<LPARAM>(&tool)) &&
                                    (tool.uFlags & TTF_IDISHWND) && reinterpret_cast<HWND>(tool.uId) == result.first) result.second = true;
                                return TRUE;
                            }, reinterpret_cast<LPARAM>(&current));
                            visible = current.second;
                            if(!visible) ::Sleep(10);
                        }
                        passed = moved && visible && passed;
                    }
                }
                ::SendMessage(combo, CB_SHOWDROPDOWN, FALSE, 0);
            }
            comboPixelDiagnostics.AppendFormat("phase-tooltips=%d\n", passed);
            const InterfacePalette paletteBeforeSelection = ThemeManager::GetNamedPalette();
            ::SendMessage(paletteChoice, CB_SETCURSEL, CSettingsGeneralPage::RowForPalette(INTERFACE_PALETTE_CLASSIC), 0);
            page.OnInterfacePaletteChanged(CBN_SELCHANGE, IDC_INTERFACE_PALETTE, paletteChoice, handled);
            ::SendMessage(paletteChoice, WM_KEYDOWN, VK_DOWN, 0);
            passed = ::SendMessage(paletteChoice, CB_GETCURSEL, 0, 0) == CSettingsGeneralPage::RowForPalette(INTERFACE_PALETTE_SEPIA) && ThemeManager::GetNamedPalette() == paletteBeforeSelection && passed;
            ::SendMessage(paletteChoice, WM_KEYDOWN, VK_UP, 0);
            passed = ::SendMessage(paletteChoice, CB_GETCURSEL, 0, 0) == CSettingsGeneralPage::RowForPalette(INTERFACE_PALETTE_CLASSIC) && ThemeManager::GetNamedPalette() == paletteBeforeSelection && passed;
            for(InterfacePalette light : {INTERFACE_PALETTE_SEPIA, INTERFACE_PALETTE_CATPPUCCIN_LATTE}) {
                ::SendMessage(paletteChoice, CB_SETCURSEL, CSettingsGeneralPage::RowForPalette(light), 0);
                page.OnInterfacePaletteChanged(CBN_SELCHANGE, IDC_INTERFACE_PALETTE, paletteChoice, handled);
                passed = ThemeManager::GetNamedPalette() == paletteBeforeSelection && ::SendMessage(paletteChoice, CB_GETCURSEL, 0, 0) == CSettingsGeneralPage::RowForPalette(light) && passed;
            }
            comboPixelDiagnostics.AppendFormat("phase-selection=%d\n", passed);
            // Sample a real, non-owner-drawn settings combo and its popup.
            // Both the unfocused field and the list use the control surface.
            ShowWindow(SW_SHOWNORMAL); ::SetForegroundWindow(m_hWnd);
            passed = ::SetWindowPos(page.m_hWnd, HWND_TOP, 0, 0, 0, 0,
                SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW) != FALSE && passed;
            HWND ordinaryCombo = page.GetDlgItem(IDC_MAIN_TOOLBAR_ICON_SIZE);
            passed = ordinaryCombo && ::IsWindowVisible(ordinaryCombo) &&
                ::SendMessage(ordinaryCombo, CB_GETCOUNT, 0, 0) > 0 && passed;
            // Render the live control offscreen so overlapping windows cannot
            // affect the sampled background, including for a disabled field.
            auto sampleControl = [](HWND window, POINT first, POINT second = POINT{-1, -1}, bool popup = false) {
                std::pair<COLORREF, COLORREF> pixels{CLR_INVALID, CLR_INVALID};
                RECT bounds = {};
                if(!::GetClientRect(window, &bounds) || !::PtInRect(&bounds, first)) return pixels;
                CImage image;
                if(!image.Create(bounds.right, bounds.bottom, 32)) return pixels;
                HDC dc = image.GetDC();
                if(dc) {
                    ::PatBlt(dc, 0, 0, bounds.right, bounds.bottom, BLACKNESS);
                    if(popup) ::PrintWindow(window, dc, PW_CLIENTONLY);
                    else ::SendMessageW(window, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT | PRF_ERASEBKGND);
                    pixels.first = ::GetPixel(dc, first.x, first.y);
                    if(::PtInRect(&bounds, second)) pixels.second = ::GetPixel(dc, second.x, second.y);
                    image.ReleaseDC();
                }
                return pixels;
            };
            for(InterfacePalette light : {INTERFACE_PALETTE_SEPIA, INTERFACE_PALETTE_SOLARIZED_LIGHT, INTERFACE_PALETTE_CATPPUCCIN_LATTE}) {
                ::SendMessage(paletteChoice, CB_SETCURSEL, CSettingsGeneralPage::RowForPalette(light), 0);
                page.OnInterfacePaletteChanged(CBN_SELCHANGE, IDC_INTERFACE_PALETTE, paletteChoice, handled);
                passed = ThemeManager::SetNamedPalette(light) && passed;
                ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
                ::SetFocus(choice); // Measure the unfocused field, outside the selection highlight.
                RECT comboRect = {};
                ::GetClientRect(ordinaryCombo, &comboRect);
                const POINT fieldPoint{comboRect.right - 40, comboRect.bottom / 2};
                COMBOBOXINFO ordinaryInfo = {}; ordinaryInfo.cbSize = sizeof(ordinaryInfo);
                COLORREF comboPixel = CLR_INVALID, arrowPixel = CLR_INVALID, listPixel = CLR_INVALID;
                if(::GetComboBoxInfo(ordinaryCombo, &ordinaryInfo) && ordinaryInfo.hwndList) {
                    const auto pixels = sampleControl(ordinaryCombo, fieldPoint, {ordinaryInfo.rcButton.left + 2, ordinaryInfo.rcButton.top + 2});
                    comboPixel = pixels.first;
                    arrowPixel = pixels.second;
                    ::SendMessageW(ordinaryCombo, CB_SHOWDROPDOWN, TRUE, 0);
                    RECT listRect = {};
                    ::GetClientRect(ordinaryInfo.hwndList, &listRect);
                    listPixel = sampleControl(ordinaryInfo.hwndList, {listRect.right - 15, 5}, {-1, -1}, true).first;
                    ::SendMessageW(ordinaryCombo, CB_SHOWDROPDOWN, FALSE, 0);
                }
                const COLORREF comboExpected = ThemeManager::ControlColor();
                const COLORREF listExpected = ThemeManager::ControlColor();
                COLORREF ownerArrowPixel = CLR_INVALID, ownerFieldPixel = CLR_INVALID;
                COMBOBOXINFO ownerInfo = {}; ownerInfo.cbSize = sizeof(ownerInfo);
                if(::GetComboBoxInfo(paletteChoice, &ownerInfo)) {
                    const auto pixels = sampleControl(paletteChoice, {ownerInfo.rcButton.left + 2, ownerInfo.rcButton.top + 2},
                        {ownerInfo.rcItem.right - 8, ownerInfo.rcItem.bottom - 3});
                    ownerArrowPixel = pixels.first;
                    ownerFieldPixel = pixels.second;
                }
                ::EnableWindow(ordinaryCombo, FALSE);
                const COLORREF disabledPixel = sampleControl(ordinaryCombo, fieldPoint).first;
                ::EnableWindow(ordinaryCombo, TRUE);
                comboPixelDiagnostics.AppendFormat("combo-palette=%d\ncombo-actual=%lu\ncombo-expected=%lu\ncombo-list-actual=%lu\ncombo-list-expected=%lu\ncombo-disabled=%lu\n",
                    static_cast<int>(light), static_cast<unsigned long>(comboPixel), static_cast<unsigned long>(comboExpected),
                    static_cast<unsigned long>(listPixel), static_cast<unsigned long>(listExpected), static_cast<unsigned long>(disabledPixel));
				comboPixelDiagnostics.AppendFormat("combo-arrow=%lu\nowner-arrow=%lu\nowner-field=%lu\n", static_cast<unsigned long>(arrowPixel), static_cast<unsigned long>(ownerArrowPixel), static_cast<unsigned long>(ownerFieldPixel));
                passed = comboPixel == comboExpected && listPixel == listExpected && disabledPixel == comboExpected &&
					arrowPixel == comboExpected && ownerArrowPixel == comboExpected && ownerFieldPixel == comboExpected && passed;
            }
            comboPixelDiagnostics.AppendFormat("phase-colors=%d\n", passed);
            ::SendMessage(choice, CB_SETCURSEL, INTERFACE_THEME_DARK, 0);
            page.OnInterfaceThemeChanged(CBN_SELCHANGE, IDC_INTERFACE_THEME, choice, handled);
            passed = ::SendMessage(choice, CB_GETCURSEL, 0, 0) == INTERFACE_THEME_LIGHT && passed;
            for(InterfacePalette dark : {INTERFACE_PALETTE_GRAPHITE, INTERFACE_PALETTE_NAVY, INTERFACE_PALETTE_DRACULA}) {
                ::SendMessage(paletteChoice, CB_SETCURSEL, CSettingsGeneralPage::RowForPalette(dark), 0);
                page.OnInterfacePaletteChanged(CBN_SELCHANGE, IDC_INTERFACE_PALETTE, paletteChoice, handled);
                passed = ThemeManager::GetNamedPalette() == INTERFACE_PALETTE_CATPPUCCIN_LATTE &&
                    ::SendMessage(paletteChoice, CB_GETCURSEL, 0, 0) == CSettingsGeneralPage::RowForPalette(INTERFACE_PALETTE_CATPPUCCIN_LATTE) && passed;
            }
            comboPixelDiagnostics.AppendFormat("phase-disabled=%d\n", passed);
            passed = page.CancelChanges() && passed;
            page.DestroyWindow();
        }
        _Settings.SetInterfaceTheme(INTERFACE_THEME_AUTOMATIC);
        _Settings.SetInterfacePalette(L"classic");
        const bool automaticDark = ThemeManager::IsDark();
        CSettingsGeneralPage inputPage(true);
        const bool inputPageCreated = inputPage.Create(m_hWnd) != NULL;
        bool keyboardAccepted = false, keyboardCancelled = false, mouseAccepted = false;
        if(inputPageCreated) {
            inputPage.ConfigureInterfaceTheme(true);
            ::SetWindowPos(inputPage, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
            const HWND choice = inputPage.GetDlgItem(IDC_INTERFACE_THEME);
            auto selected = [choice]() { return ::SendMessageW(choice, CB_GETCURSEL, 0, 0); };
            auto key = [choice](WPARAM value) {
                ::SendMessageW(choice, WM_KEYDOWN, value, 0);
                ::SendMessageW(choice, WM_KEYUP, value, 0);
            };
            auto notifyFocusLoss = [&]() {
                ::SetFocus(inputPage.GetDlgItem(IDC_INTERFACE_PALETTE));
                inputPage.SendMessage(WM_COMMAND, MAKEWPARAM(IDC_INTERFACE_THEME, CBN_SELENDCANCEL), reinterpret_cast<LPARAM>(choice));
            };
            ::SetFocus(choice);
            ::SendMessageW(choice, CB_SHOWDROPDOWN, TRUE, 0);
            key(VK_DOWN);
            key(VK_RETURN);
            notifyFocusLoss();
            const bool lightSelected = selected() == INTERFACE_THEME_LIGHT;
            inputPage.Commit();
            keyboardAccepted = lightSelected && _Settings.GetInterfaceTheme() == INTERFACE_THEME_LIGHT &&
                ThemeManager::GetSelectedTheme() == INTERFACE_THEME_LIGHT && !ThemeManager::IsDark();

            ::SetFocus(choice);
            ::SendMessageW(choice, CB_SHOWDROPDOWN, TRUE, 0);
            key(VK_DOWN);
            const bool pendingDark = selected() == INTERFACE_THEME_DARK;
            key(VK_ESCAPE);
            keyboardCancelled = pendingDark && selected() == INTERFACE_THEME_LIGHT &&
                !::SendMessageW(choice, CB_GETDROPPEDSTATE, 0, 0) && _Settings.GetInterfaceTheme() == INTERFACE_THEME_LIGHT;

            ::SendMessageW(choice, CB_SHOWDROPDOWN, TRUE, 0);
            COMBOBOXINFO info = {}; info.cbSize = sizeof(info);
            RECT item = {};
            if(::GetComboBoxInfo(choice, &info) && info.hwndList &&
                ::SendMessageW(info.hwndList, LB_GETITEMRECT, INTERFACE_THEME_DARK, reinterpret_cast<LPARAM>(&item)) != LB_ERR) {
                const LPARAM point = MAKELPARAM((item.left + item.right) / 2, (item.top + item.bottom) / 2);
                ::SendMessageW(info.hwndList, WM_MOUSEMOVE, 0, point);
                ::SendMessageW(info.hwndList, WM_LBUTTONDOWN, MK_LBUTTON, point);
                ::SendMessageW(info.hwndList, WM_LBUTTONUP, 0, point);
                notifyFocusLoss();
                const bool darkSelected = selected() == INTERFACE_THEME_DARK && !::SendMessageW(choice, CB_GETDROPPEDSTATE, 0, 0);
                inputPage.Commit();
                mouseAccepted = darkSelected && _Settings.GetInterfaceTheme() == INTERFACE_THEME_DARK &&
                    ThemeManager::GetSelectedTheme() == INTERFACE_THEME_DARK &&
                    ThemeManager::IsDark() == ThemeManager::IsDarkModeSupported();
            }
            inputPage.DestroyWindow();
        }
        passed = keyboardAccepted && keyboardCancelled && mouseAccepted && passed;
        comboPixelDiagnostics.AppendFormat("theme-automatic-dark=%d\ntheme-keyboard-accept=%d\ntheme-keyboard-cancel=%d\ntheme-mouse-accept=%d\n",
            automaticDark, keyboardAccepted, keyboardCancelled, mouseAccepted);
        _Settings.Save();
        CStringA report; report.Format("interface-language=%lu\ncontrolled-theme-choice-policy=%d\nvisible-tooltip-tested=%d\nresult=%s\n", static_cast<unsigned long>(_Settings.GetEffectiveInterfaceLanguageID()), passed, checkVisibleTooltip, passed ? "pass" : "fail");
        report += comboPixelDiagnostics;
        WritePortableStateTestText(CString(DeploymentContext::DiagnosticsDirectory().c_str()) + L"portable-state-report.txt", report);
        PostMessage(WM_CLOSE); return;
    }
    if(IsFbeTestScenario(L"interface-theme-policy-read")) {
        const bool passed = _Settings.GetInterfaceTheme() == INTERFACE_THEME_DARK && ThemeManager::GetSelectedTheme() == INTERFACE_THEME_DARK;
        CStringA report; report.Format("interface-language=%lu\ntheme-preference-restart=%d\nresult=%s\n", static_cast<unsigned long>(_Settings.GetEffectiveInterfaceLanguageID()), passed, passed ? "pass" : "fail");
        WritePortableStateTestText(CString(DeploymentContext::DiagnosticsDirectory().c_str()) + L"portable-state-report.txt", report);
        PostMessage(WM_CLOSE); return;
    }
    if(IsFbeTestScenario(L"main-toolbar-size-dialog-runtime")) {
        struct RejectDialogMetric {
            UINT message; bool triggered;
            static LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR data) {
                auto& probe = *reinterpret_cast<RejectDialogMetric*>(data);
                if(message == probe.message && !probe.triggered) { probe.triggered = true; return FALSE; }
                return ::DefSubclassProc(window, message, wparam, lparam);
            }
        };
        struct RejectDialogRecovery {
            bool failed = false, refused = false; int detachCount = 0;
            static LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR data) {
                auto& probe = *reinterpret_cast<RejectDialogRecovery*>(data);
                if(message == TB_SETBITMAPSIZE && !probe.failed) { probe.failed = true; return FALSE; }
                if(probe.failed && message == TB_SETIMAGELIST && !lparam && ++probe.detachCount == 2) {
                    probe.refused = true; return ::SendMessage(window, TB_GETIMAGELIST, 0, 0);
                }
                return ::DefSubclassProc(window, message, wparam, lparam);
            }
        };
        static HWND testOwner = NULL;
        static int testAction = 0;
        static bool errorDismissed = false;
        static bool restartWarning = false;
        testOwner = m_hWnd;
        ShowWindow(SW_SHOWNORMAL);
        auto tick = [](HWND, UINT, UINT_PTR, DWORD) {
            ::EnumThreadWindows(::GetCurrentThreadId(), [](HWND window, LPARAM) -> BOOL {
                if(::GetWindow(window, GW_OWNER) != testOwner || !::IsWindowVisible(window)) return TRUE;
                const int dismissId = ::GetDlgItem(window, IDOK) ? IDOK : IDCANCEL;
                if(testAction >= 3 && !::GetDlgItem(window, IDC_SETTINGS_NAV) && ::GetDlgItem(window, dismissId)) {
                    errorDismissed = true;
                    if(testAction == 7) {
                        wchar_t message[2048] = {}; ::GetDlgItemTextW(window, 65535, message, _countof(message));
                        restartWarning = CString(message) == FbeLoadRuntimeStringByKey(L"fbe.settings.main_toolbar_icon_size.restore_failed");
                    }
                    ::PostMessageW(window, WM_COMMAND, MAKEWPARAM(dismissId, BN_CLICKED), reinterpret_cast<LPARAM>(::GetDlgItem(window, dismissId)));
                }
                return TRUE;
            }, 0);
        };
        bool passed = _Settings.GetMainToolbarIconSize() == 32 && _Settings.GetScriptIconSize() == 20;
        for(testAction = 1; testAction <= 7; ++testAction) {
            errorDismissed = false; restartWarning = false;
            ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_TOOLBAR_DIALOG_ACTION", testAction == 1 ? L"cancel" : testAction >= 6 ? L"scriptfail" : testAction >= 3 ? L"failure" : L"apply");
            ToolbarFactory::RebuildFailurePoint() = testAction == 3 ? ToolbarFactory::RebuildFailure::Prepared : ToolbarFactory::RebuildFailure::None;
            RejectDialogMetric metric{testAction == 4 || testAction == 6 ? static_cast<UINT>(TB_SETBITMAPSIZE) : static_cast<UINT>(TB_SETBUTTONSIZE), false};
            RejectDialogRecovery recovery;
            const HWND targetToolbar = testAction >= 6 ? m_ScriptsToolbar.m_hWnd : m_CmdToolbar.m_hWnd;
            const bool subclassed = testAction < 4 || (testAction == 7
                ? ::SetWindowSubclass(targetToolbar, RejectDialogRecovery::Proc, 0x444d4554, reinterpret_cast<DWORD_PTR>(&recovery)) != FALSE
                : ::SetWindowSubclass(targetToolbar, RejectDialogMetric::Proc, 0x444d4554, reinterpret_cast<DWORD_PTR>(&metric)) != FALSE);
            const UINT_PTR timer = ::SetTimer(NULL, 0, 30, tick);
            if(!timer || !subclassed) { if(timer) ::KillTimer(NULL, timer); passed = false; break; }
            const bool accepted = ShowSettingsDialog(m_hWnd);
            ::KillTimer(NULL, timer);
            if(testAction == 7) ::RemoveWindowSubclass(targetToolbar, RejectDialogRecovery::Proc, 0x444d4554);
            else if(testAction >= 4) ::RemoveWindowSubclass(targetToolbar, RejectDialogMetric::Proc, 0x444d4554);
            ToolbarFactory::RebuildFailurePoint() = ToolbarFactory::RebuildFailure::None;
            const int expected = testAction == 1 ? 32 : 16;
            int width = 0, height = 0;
            int scriptWidth = 0, scriptHeight = 0;
            passed = accepted == (testAction != 1) && _Settings.GetMainToolbarIconSize() == expected &&
                _Settings.GetScriptIconSize() == 20 && ::ImageList_GetIconSize(m_commandToolbarImages, &width, &height) &&
                width == UiMetrics::ScaleForDpi(expected, UiMetrics::DpiForWindow(m_hWnd)) && height == width &&
                ::ImageList_GetIconSize(m_scriptsToolbarImages, &scriptWidth, &scriptHeight) &&
                scriptWidth == UiMetrics::ScaleForDpi(20, UiMetrics::DpiForWindow(m_hWnd)) && scriptHeight == scriptWidth &&
                (testAction < 3 || errorDismissed) && (testAction < 4 || (testAction == 7 ? recovery.failed && recovery.refused && restartWarning : metric.triggered)) && passed;
            if(testAction == 7) passed = UpdateScriptToolbarDpiMetrics(UiMetrics::DpiForWindow(m_hWnd)) && passed;
        }
        ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_TOOLBAR_DIALOG_ACTION", NULL);
		CStringA report; report.Format("interface-language=%lu\nmain-toolbar-dialog=%d\nresult=%s\n", static_cast<unsigned long>(_Settings.GetEffectiveInterfaceLanguageID()), passed, passed ? "pass" : "fail");
		WritePortableStateTestText(CString(DeploymentContext::DiagnosticsDirectory().c_str()) + L"portable-state-report.txt", report);
        PostMessage(WM_CLOSE); return;
    }
    if(IsFbeTestScenario(L"main-toolbar-size-setting-write")) {
        bool passed = _Settings.GetMainToolbarIconSize() == 24 && _Settings.GetScriptIconSize() == 16 &&
            _Settings.GetInterfaceIconScale() == 0;
        CSettingsGeneralPage page;
        const bool pageCreated = page.Create(m_hWnd) != NULL;
        passed = pageCreated && passed;
        if(pageCreated) {
            const HWND mainChoice = page.GetDlgItem(IDC_MAIN_TOOLBAR_ICON_SIZE);
            const HWND scriptChoice = page.GetDlgItem(IDC_SCRIPT_ICON_SIZE);
            const HWND scaleChoice = page.GetDlgItem(IDC_INTERFACE_ICON_SCALE);
            struct TooltipSearch { HWND page; HWND found; } tooltipSearch{page.m_hWnd, NULL};
            ::EnumThreadWindows(::GetCurrentThreadId(), [](HWND window, LPARAM data) -> BOOL {
                TooltipSearch& search = *reinterpret_cast<TooltipSearch*>(data);
                wchar_t name[64] = {}; ::GetClassNameW(window, name, _countof(name));
                if(wcscmp(name, TOOLTIPS_CLASSW) == 0) {
                    wchar_t text[2048] = {}; CToolInfo info(TTF_IDISHWND, ::GetDlgItem(search.page, IDC_MAIN_TOOLBAR_ICON_SIZE), 0, NULL, text);
                    if(::SendMessageW(window, TTM_GETTOOLINFOW, 0, reinterpret_cast<LPARAM>(&info))) { search.found = window; return FALSE; }
                }
                return TRUE;
            }, reinterpret_cast<LPARAM>(&tooltipSearch));
            const CString expectedTip = FbeLoadRuntimeStringByKey(L"fbe.settings.tooltip.general.main_toolbar_icon_size");
            for(int id : {IDC_MAIN_TOOLBAR_ICON_SIZE, IDC_MAIN_TOOLBAR_ICON_SIZE_LABEL}) {
                wchar_t text[2048] = {}; CToolInfo info(TTF_IDISHWND, page.GetDlgItem(id), 0, NULL, text);
                passed = tooltipSearch.found && ::SendMessageW(tooltipSearch.found, TTM_GETTOOLINFOW, 0, reinterpret_cast<LPARAM>(&info)) &&
                    info.lpszText && !expectedTip.IsEmpty() && expectedTip == info.lpszText && passed;
            }
            passed = mainChoice && scriptChoice && ::SendMessage(mainChoice, CB_GETCOUNT, 0, 0) == 4 &&
                ::SendMessage(mainChoice, CB_GETCURSEL, 0, 0) == 2 && ::SendMessage(scriptChoice, CB_GETCURSEL, 0, 0) == 0 && passed;
            passed = scaleChoice && ::SendMessage(scaleChoice, CB_GETCOUNT, 0, 0) == 6 &&
                ::SendMessage(scaleChoice, CB_GETCURSEL, 0, 0) == 0 && passed;
            ::SendMessage(mainChoice, CB_SETCURSEL, 0, 0);
            ::SendMessage(scaleChoice, CB_SETCURSEL, 5, 0);
            passed = page.CancelChanges() && _Settings.GetMainToolbarIconSize() == 24 &&
                _Settings.GetInterfaceIconScale() == 0 && passed;
            ::SendMessage(mainChoice, CB_SETCURSEL, 3, 0);
            page.Commit();
            passed = _Settings.GetMainToolbarIconSize() == 32 && _Settings.GetScriptIconSize() == 16 &&
                _Settings.GetInterfaceIconScale() == 200 && passed;
            page.DestroyWindow();
            _Settings.SetMainToolbarIconSize(24);
            _Settings.SetInterfaceIconScale(0);
        }
        const UINT actualDpi = UiMetrics::DpiForWindow(m_hWnd);
        int scriptWidth = 0, scriptHeight = 0;
        passed = ::ImageList_GetIconSize(m_scriptsToolbarImages, &scriptWidth, &scriptHeight) && passed;
        std::vector<int> commands;
        for(int i = 0; i < m_CmdToolbar.GetButtonCount(); ++i) { TBBUTTON button = {}; if(!m_CmdToolbar.GetButton(i, &button)) passed = false; commands.push_back(button.idCommand); }
        for(int size : {16, 20, 24, 32}) {
            _Settings.SetMainToolbarIconSize(size);
            passed = passed && _Settings.GetMainToolbarIconSize() == size && _Settings.GetScriptIconSize() == 16;
            for(UINT dpi : {96U, 120U, 144U, 168U, 192U, 240U, 288U, 384U}) {
                int width = 0, height = 0, sw = 0, sh = 0;
                const bool rebuilt = RebuildCommandToolbarImages(dpi);
                passed = rebuilt && ::ImageList_GetIconSize(m_commandToolbarImages, &width, &height) &&
                    width == UiMetrics::ScaleForDpi(size, dpi) && height == width &&
                    ::ImageList_GetIconSize(m_scriptsToolbarImages, &sw, &sh) && sw == scriptWidth && sh == scriptHeight && passed;
                passed = m_CmdToolbar.GetButtonCount() == static_cast<int>(commands.size()) && passed;
                for(int i = 0; i < m_CmdToolbar.GetButtonCount() && i < static_cast<int>(commands.size()); ++i) {
                    TBBUTTON button = {}; passed = m_CmdToolbar.GetButton(i, &button) && button.idCommand == commands[i] && passed;
                }
            }
        }
        // Exercise the same notification as a move between different-DPI monitors.
        const UINT originalDpi = m_current_dpi ? m_current_dpi : actualDpi;
        // The size matrix above invoked the rebuild directly. Reconcile the
        // current list with the frame DPI before testing the notification path.
        bool mainToolbarDpiNotification = RebuildCommandToolbarImages(originalDpi);
        const UINT firstDpi = originalDpi == 120 ? 144U : 120U;
        CStringA dpiNotificationEvidence;
        for(UINT dpi : {firstDpi, 384U, originalDpi}) {
            SendMessage(WM_DPICHANGED, MAKEWPARAM(dpi, dpi), 0);
            int width = 0, height = 0;
            const int expected = UiMetrics::ScaleForDpi(_Settings.GetMainToolbarIconSize(), _Settings.InterfaceIconDpi(dpi));
            mainToolbarDpiNotification = ::ImageList_GetIconSize(m_commandToolbarImages, &width, &height) &&
                width == expected && height == expected && mainToolbarDpiNotification;
            dpiNotificationEvidence.AppendFormat("main-toolbar-dpi-%u=%dx%d/%d\n", dpi, width, height, expected);
        }
        passed = mainToolbarDpiNotification && passed;
        // Preserve the user's ReBar order and hidden state while rebuilding images.
        struct BandState { UINT id; bool hidden; };
        auto bandStates = [&]() {
            std::vector<BandState> result;
            for(int i = 0; i < static_cast<int>(m_rebar.GetBandCount()); ++i) {
                REBARBANDINFO band = {}; band.cbSize = sizeof(band); band.fMask = RBBIM_ID | RBBIM_STYLE;
                if(!m_rebar.GetBandInfo(i, &band)) { passed = false; break; }
                result.push_back({band.wID, (band.fStyle & RBBS_HIDDEN) != 0});
            }
            return result;
        };
        const int bandCount = static_cast<int>(m_rebar.GetBandCount());
        if(bandCount < 2) passed = false;
        else {
            const std::vector<BandState> originalBands = bandStates();
            const bool moved = m_rebar.SendMessage(RB_MOVEBAND, 0, bandCount - 1) != FALSE;
            const bool hidden = m_rebar.SendMessage(RB_SHOWBAND, bandCount - 1, FALSE) != FALSE;
            const std::vector<BandState> arrangedBands = bandStates();
            bool layoutPreserved = moved && hidden && arrangedBands.size() == originalBands.size() &&
                !arrangedBands.empty() && arrangedBands.back().id == originalBands.front().id && arrangedBands.back().hidden;
            for(int size : {16, 20, 24, 32}) {
                _Settings.SetMainToolbarIconSize(size);
                layoutPreserved = RebuildCommandToolbarImages(actualDpi) && layoutPreserved;
                const std::vector<BandState> currentBands = bandStates();
                layoutPreserved = currentBands.size() == arrangedBands.size() && layoutPreserved;
                for(size_t i = 0; i < currentBands.size() && i < arrangedBands.size(); ++i)
                    layoutPreserved = currentBands[i].id == arrangedBands[i].id && currentBands[i].hidden == arrangedBands[i].hidden && layoutPreserved;
            }
            if(moved && !originalBands.empty()) {
                if(!originalBands.front().hidden) m_rebar.SendMessage(RB_SHOWBAND, bandCount - 1, TRUE);
                m_rebar.SendMessage(RB_MOVEBAND, bandCount - 1, 0);
            }
            const std::vector<BandState> restoredBands = bandStates();
            layoutPreserved = restoredBands.size() == originalBands.size() && layoutPreserved;
            for(size_t i = 0; i < restoredBands.size() && i < originalBands.size(); ++i)
                layoutPreserved = restoredBands[i].id == originalBands[i].id && restoredBands[i].hidden == originalBands[i].hidden && layoutPreserved;
            passed = layoutPreserved && passed;
        }
        // Exercise the two independent image lists while changing the effective palette.
        const bool documentDirtyBefore = DocChanged();
        const InterfacePalette paletteBefore = ThemeManager::GetNamedPalette();
        const InterfaceTheme themeBefore = ThemeManager::GetSelectedTheme();
        ThemeManager::SetSelectedTheme(INTERFACE_THEME_LIGHT);
        ThemeManager::CustomPalette combinedCustom;
        combinedCustom.id = L"combined-test"; combinedCustom.name = L"Combined test";
        combinedCustom.base = ThemeManager::CustomPaletteBase::Light;
        combinedCustom.present[THEME_COLOR_WINDOW] = true;
        combinedCustom.colors[THEME_COLOR_WINDOW] = RGB(240, 236, 225);
        struct CombinedAppearance { int mainSize; int scriptSize; InterfacePalette palette; bool custom; };
        const CombinedAppearance combinations[] = {
            {16, 32, INTERFACE_PALETTE_CLASSIC, false},
            {32, 16, INTERFACE_PALETTE_GRAPHITE, false},
            {24, 20, INTERFACE_PALETTE_SEPIA, false},
            {32, 32, INTERFACE_PALETTE_CLASSIC, true}
        };
        for(const auto& combination : combinations) {
            if(combination.palette == INTERFACE_PALETTE_GRAPHITE && !ThemeManager::IsDarkModeSupported()) continue;
            _Settings.SetMainToolbarIconSize(combination.mainSize);
            _Settings.SetScriptIconSize(combination.scriptSize);
            const bool paletteApplied = combination.custom ? ThemeManager::SetCustomPalette(combinedCustom) : ThemeManager::SetNamedPalette(combination.palette);
            ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
            const bool mainApplied = RebuildCommandToolbarImages(actualDpi);
            const bool scriptsApplied = ApplyScriptIconSize();
            int mainWidth = 0, mainHeight = 0, scriptActualWidth = 0, scriptActualHeight = 0;
            passed = paletteApplied && mainApplied && scriptsApplied &&
                ::ImageList_GetIconSize(m_commandToolbarImages, &mainWidth, &mainHeight) &&
                ::ImageList_GetIconSize(m_scriptsToolbarImages, &scriptActualWidth, &scriptActualHeight) &&
                mainWidth == UiMetrics::ScaleForDpi(combination.mainSize, actualDpi) && mainHeight == mainWidth &&
                scriptActualWidth == UiMetrics::ScaleForDpi(combination.scriptSize, actualDpi) && scriptActualHeight == scriptActualWidth &&
                DocChanged() == documentDirtyBefore && m_CmdToolbar.GetButtonCount() == static_cast<int>(commands.size()) && passed;
            for(int i = 0; i < m_CmdToolbar.GetButtonCount() && i < static_cast<int>(commands.size()); ++i) {
                TBBUTTON button = {}; passed = m_CmdToolbar.GetButton(i, &button) && button.idCommand == commands[i] && passed;
            }
        }
        passed = ThemeManager::SetNamedPalette(paletteBefore) && passed;
        ThemeManager::SetSelectedTheme(themeBefore);
        ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
        _Settings.SetScriptIconSize(16); passed = ApplyScriptIconSize() && passed;
        _Settings.SetMainToolbarIconSize(24); passed = RebuildCommandToolbarImages(actualDpi) && passed;
        const DWORD gdiBefore = ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
        for(int i = 0; i < 20; ++i) { _Settings.SetMainToolbarIconSize(i % 2 ? 24 : 32); passed = RebuildCommandToolbarImages(actualDpi) && passed; }
        const DWORD gdiAfter = ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
        passed = gdiAfter <= gdiBefore + 2 && passed;
        const HIMAGELIST previous = m_CmdToolbar.GetImageList();
        _Settings.SetMainToolbarIconSize(32);
        ToolbarFactory::RebuildFailurePoint() = ToolbarFactory::RebuildFailure::Prepared;
        const bool rejected = !RebuildCommandToolbarImages(actualDpi);
        ToolbarFactory::RebuildFailurePoint() = ToolbarFactory::RebuildFailure::None;
        passed = rejected && m_CmdToolbar.GetImageList() == previous && passed;
        struct RejectToolbarMetric {
            UINT message; bool triggered; int skip = 0;
            static LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR data) {
                auto& probe = *reinterpret_cast<RejectToolbarMetric*>(data);
                if(message == probe.message && !probe.triggered) {
                    if(probe.skip > 0) --probe.skip;
                    else { probe.triggered = true; return FALSE; }
                }
                return ::DefSubclassProc(window, message, wparam, lparam);
            }
        };
        bool metricRollback = true;
        for(UINT message : {static_cast<UINT>(TB_SETBITMAPSIZE), static_cast<UINT>(TB_SETBUTTONSIZE)}) {
            _Settings.SetMainToolbarIconSize(24);
            if(!RebuildCommandToolbarImages(actualDpi)) { metricRollback = false; break; }
            const HIMAGELIST beforeImages = m_CmdToolbar.GetImageList();
            const LRESULT beforeButton = m_CmdToolbar.SendMessage(TB_GETBUTTONSIZE);
            const std::vector<BandState> beforeBands = bandStates();
            std::vector<TBBUTTON> beforeButtons;
            for(int index = 0; index < m_CmdToolbar.GetButtonCount(); ++index) {
                TBBUTTON button = {};
                if(!m_CmdToolbar.GetButton(index, &button)) metricRollback = false;
                beforeButtons.push_back(button);
            }
            int beforeWidth = 0, beforeHeight = 0;
            const bool beforeValid = ::ImageList_GetIconSize(beforeImages, &beforeWidth, &beforeHeight) != FALSE;
            RejectToolbarMetric probe{message, false};
            const bool subclassed = ::SetWindowSubclass(m_CmdToolbar, RejectToolbarMetric::Proc, 0x4d455452, reinterpret_cast<DWORD_PTR>(&probe)) != FALSE;
            _Settings.SetMainToolbarIconSize(32);
            const bool failed = subclassed && !RebuildCommandToolbarImages(actualDpi);
            if(subclassed) ::RemoveWindowSubclass(m_CmdToolbar, RejectToolbarMetric::Proc, 0x4d455452);
            int width = 0, height = 0;
            const std::vector<BandState> afterBands = bandStates();
            bool layoutMatches = afterBands.size() == beforeBands.size() && m_CmdToolbar.GetButtonCount() == static_cast<int>(beforeButtons.size());
            for(size_t index = 0; index < afterBands.size() && index < beforeBands.size(); ++index)
                layoutMatches = layoutMatches && afterBands[index].id == beforeBands[index].id && afterBands[index].hidden == beforeBands[index].hidden;
            for(size_t index = 0; index < beforeButtons.size(); ++index) {
                TBBUTTON button = {};
                layoutMatches = m_CmdToolbar.GetButton(static_cast<int>(index), &button) &&
                    button.idCommand == beforeButtons[index].idCommand && button.iBitmap == beforeButtons[index].iBitmap &&
                    button.fsState == beforeButtons[index].fsState && layoutMatches;
            }
            metricRollback = failed && probe.triggered && beforeValid && m_CmdToolbar.GetImageList() == beforeImages &&
                static_cast<HIMAGELIST>(m_commandToolbarImages) == beforeImages &&
                ::ImageList_GetIconSize(m_CmdToolbar.GetImageList(), &width, &height) &&
                width == beforeWidth && height == beforeHeight && m_CmdToolbar.SendMessage(TB_GETBUTTONSIZE) == beforeButton && layoutMatches && metricRollback;
        }
        passed = metricRollback && passed;
        bool scriptMetricRollback = true;
        for(int stage = 0; stage < 3; ++stage) {
            const UINT message = stage == 0 ? TB_SETBITMAPSIZE : TB_SETBUTTONSIZE;
            _Settings.SetScriptIconSize(16);
            if(!RebuildScriptToolbarImages(m_ScriptsToolbar, m_scriptsToolbarImages, actualDpi)) { scriptMetricRollback = false; break; }
            const HIMAGELIST beforeImages = m_ScriptsToolbar.GetImageList();
            const LRESULT beforeButton = m_ScriptsToolbar.SendMessage(TB_GETBUTTONSIZE);
            RejectToolbarMetric probe{message, false, stage == 2 ? 1 : 0};
            const bool subclassed = ::SetWindowSubclass(m_ScriptsToolbar, RejectToolbarMetric::Proc, 0x534d4554, reinterpret_cast<DWORD_PTR>(&probe)) != FALSE;
            _Settings.SetScriptIconSize(32);
            const bool failed = subclassed && !RebuildScriptToolbarImages(m_ScriptsToolbar, m_scriptsToolbarImages, actualDpi);
            if(subclassed) ::RemoveWindowSubclass(m_ScriptsToolbar, RejectToolbarMetric::Proc, 0x534d4554);
            scriptMetricRollback = failed && probe.triggered && m_ScriptsToolbar.GetImageList() == beforeImages &&
                m_scriptsToolbarImages == beforeImages && m_ScriptsToolbar.SendMessage(TB_GETBUTTONSIZE) == beforeButton && scriptMetricRollback;
        }
        _Settings.SetScriptIconSize(16);
        passed = RebuildScriptToolbarImages(m_ScriptsToolbar, m_scriptsToolbarImages, actualDpi) && scriptMetricRollback && passed;
        _Settings.SetMainToolbarIconSize(-1);
        passed = passed && _Settings.GetMainToolbarIconSize() == 24;
        _Settings.SetMainToolbarIconSize(32);
        _Settings.SetScriptIconSize(20);
        _Settings.SetInterfaceIconScale(175);
        _Settings.Save();
		CStringA report;
		report.Format("interface-language=%lu\nmain-toolbar-dpi-notification=%d\nmain-toolbar-gdi=%lu->%lu\nmain-toolbar-metric-rollback=%d\nscript-toolbar-metric-rollback=%d\nmain-toolbar-setting-write=%d\nresult=%s\n",
			static_cast<unsigned long>(_Settings.GetEffectiveInterfaceLanguageID()), mainToolbarDpiNotification,
			static_cast<unsigned long>(gdiBefore), static_cast<unsigned long>(gdiAfter),
			metricRollback, scriptMetricRollback, passed, passed ? "pass" : "fail");
		report += dpiNotificationEvidence;
		WritePortableStateTestText(CString(DeploymentContext::DiagnosticsDirectory().c_str()) + L"portable-state-report.txt", report);
        PostMessage(WM_CLOSE); return;
    }
    if(IsFbeTestScenario(L"main-toolbar-size-setting-read")) {
        int width = 0, height = 0;
        int scriptWidth = 0, scriptHeight = 0;
        const bool passed = _Settings.GetMainToolbarIconSize() == 32 && _Settings.GetScriptIconSize() == 20 &&
            _Settings.GetInterfaceIconScale() == 175 &&
            ::ImageList_GetIconSize(m_commandToolbarImages, &width, &height) && width == 56 && height == 56 &&
            ::ImageList_GetIconSize(m_scriptsToolbarImages, &scriptWidth, &scriptHeight) && scriptWidth == 35 && scriptHeight == 35;
        _Settings.SetInterfaceIconScale(0);
        _Settings.Save();
		CStringA report; report.Format("interface-language=%lu\nmain-toolbar-setting-restart=%d\nresult=%s\n", static_cast<unsigned long>(_Settings.GetEffectiveInterfaceLanguageID()), passed, passed ? "pass" : "fail");
		WritePortableStateTestText(CString(DeploymentContext::DiagnosticsDirectory().c_str()) + L"portable-state-report.txt", report);
        PostMessage(WM_CLOSE); return;
    }
    if(IsFbeTestScenario(L"main-toolbar-size-dialog-read")) {
        int width = 0, height = 0;
        const int expected = UiMetrics::ScaleForDpi(16, UiMetrics::DpiForWindow(m_hWnd));
        const bool passed = _Settings.GetMainToolbarIconSize() == 16 && _Settings.GetScriptIconSize() == 20 &&
            ::ImageList_GetIconSize(m_commandToolbarImages, &width, &height) && width == expected && height == expected;
        CStringA report; report.Format("interface-language=%lu\nmain-toolbar-dialog-rollback-restart=%d\nresult=%s\n", static_cast<unsigned long>(_Settings.GetEffectiveInterfaceLanguageID()), passed, passed ? "pass" : "fail");
        WritePortableStateTestText(CString(DeploymentContext::DiagnosticsDirectory().c_str()) + L"portable-state-report.txt", report);
        PostMessage(WM_CLOSE); return;
    }
    if(IsFbeTestScenario(L"script-icon-size-read")) {
        int width = 0, height = 0;
        const int expected = UiMetrics::ScaleForDpi(32, UiMetrics::DpiForWindow(m_hWnd));
        const bool passed = _Settings.GetScriptIconSize() == 32 &&
            ::ImageList_GetIconSize(m_scriptsToolbarImages, &width, &height) && width == expected && height == expected;
        WritePortableStateTestText(CString(DeploymentContext::DiagnosticsDirectory().c_str()) + L"portable-state-report.txt",
            passed ? "icon-size-restart=1\nresult=pass\n" : "icon-size-restart=0\nresult=fail\n");
        PostMessage(WM_CLOSE); return;
    }
#include "RuntimeTestScript64.inl"
#include "RuntimeTestNoteCreation.inl"
	const bool ordinaryWrite = IsFbeTestScenario(L"portable-state-write");
	const bool ordinaryRead = IsFbeTestScenario(L"portable-state-read");
	const bool emptyToolbarWrite = IsFbeTestScenario(L"portable-toolbar-empty-write");
	const bool emptyToolbarRead = IsFbeTestScenario(L"portable-toolbar-empty-read");
	const bool toolbarLayoutWrite = IsFbeTestScenario(L"portable-toolbar-layout-write");
	const bool toolbarLayoutRead = IsFbeTestScenario(L"portable-toolbar-layout-read");
	const bool missingScriptRead = IsFbeTestScenario(L"portable-toolbar-missing-script-read");
	const bool returnedScriptRead = IsFbeTestScenario(L"portable-toolbar-returned-script-read");
	const bool malformedToolbarRead = IsFbeTestScenario(L"portable-toolbar-malformed-read");
	const bool scriptsReload = IsFbeTestScenario(L"portable-scripts-reload");
	const bool legacyHotkeyRead = IsFbeTestScenario(L"portable-legacy-hotkey-read");
	const bool hotkeyExport = IsFbeTestScenario(L"hotkey-export-runtime");
	const bool diagnosticCleanup = IsFbeTestScenario(L"portable-diagnostic-cleanup");
	const bool scriptToolbarLifecycle = IsFbeTestScenario(L"script-toolbar-lifecycle-runtime");
	const bool scriptToolbarLifecycleReload = IsFbeTestScenario(L"script-toolbar-lifecycle-reload-runtime");
	const bool scriptToolbarRollbackNoMain = IsFbeTestScenario(L"script-toolbar-rollback-no-main-runtime");
	const bool scriptToolbarRollbackPersisted = IsFbeTestScenario(L"script-toolbar-rollback-persisted-runtime");
	const bool scriptToolbarRollbackPartial = IsFbeTestScenario(L"script-toolbar-rollback-partial-runtime");
	const bool scriptToolbarRuntimeSize = IsFbeTestScenario(L"script-toolbar-runtime-size");
	const bool toolbarLayoutAdapterTransaction = IsFbeTestScenario(L"toolbar-layout-adapter-transaction");
	const bool scriptsToolbarCustomizeCtrlF = IsFbeTestScenario(L"scripts-toolbar-customize-ctrl-f-runtime");
	const bool navigationScriptsRuntime = IsFbeTestScenario(L"navigation-scripts-runtime");
	const bool navigationSearchFavoritesRuntime = IsFbeTestScenario(L"navigation-search-favorites-runtime");
	const bool navigationScriptsMultiRuntime = IsFbeTestScenario(L"navigation-scripts-multiselect-runtime");
	const bool navigationFavoritesReadRuntime = IsFbeTestScenario(L"navigation-favorites-read-runtime");
	const bool navigationViewBarElementsRuntime = IsFbeTestScenario(L"navigation-viewbar-elements-runtime");
	const bool navigationScriptsReloadRuntime = IsFbeTestScenario(L"navigation-scripts-reload-runtime");
	const bool scriptLiveReloadRuntime = IsFbeTestScenario(L"script-live-reload-runtime");
	const bool scriptCardDialogRuntime = IsFbeTestScenario(L"script-card-dialog-runtime");
	const bool scriptCatalogRefreshRuntime = IsFbeTestScenario(L"script-catalog-refresh-runtime");
	const bool scriptStartupValidationOn = IsFbeTestScenario(L"script-startup-validation-on");
	const bool scriptStartupValidationOffWrite = IsFbeTestScenario(L"script-startup-validation-off-write");
	const bool scriptStartupValidationOffRead = IsFbeTestScenario(L"script-startup-validation-off-read");
	if (!ordinaryWrite && !ordinaryRead && !emptyToolbarWrite && !emptyToolbarRead && !toolbarLayoutWrite && !toolbarLayoutRead && !missingScriptRead && !returnedScriptRead && !malformedToolbarRead && !scriptsReload && !legacyHotkeyRead && !hotkeyExport && !diagnosticCleanup && !scriptToolbarLifecycle && !scriptToolbarLifecycleReload && !scriptToolbarRollbackNoMain && !scriptToolbarRollbackPersisted && !scriptToolbarRollbackPartial && !scriptToolbarRuntimeSize && !toolbarLayoutAdapterTransaction && !scriptsToolbarCustomizeCtrlF && !navigationScriptsRuntime && !navigationSearchFavoritesRuntime && !navigationScriptsMultiRuntime && !navigationFavoritesReadRuntime && !navigationViewBarElementsRuntime && !navigationScriptsReloadRuntime && !scriptLiveReloadRuntime && !scriptCardDialogRuntime && !scriptCatalogRefreshRuntime && !scriptStartupValidationOn && !scriptStartupValidationOffWrite && !scriptStartupValidationOffRead)
		return;

	const CString diagnosticsDirectory(DeploymentContext::DiagnosticsDirectory().c_str());
	const CString scriptsDirectory(DeploymentContext::UserScriptsDirectory().c_str());
	const CString diagnosticsMarker(diagnosticsDirectory + L"portable-state-sentinel.txt");
	const CString recoveryMarker(m_recovery.SnapshotPath());
	const CString reportPath(diagnosticsDirectory + L"portable-state-report.txt");
	const WORD portableStateHotkeyFlags = FVIRTKEY | FCONTROL | FSHIFT;
	const WORD portableStateHotkeyKey = VK_F24;
	const int portableStateToolbarWidth = 731;
	const UINT portableStateToolbarBandId = ATL_IDW_BAND_FIRST;
	if (DeploymentContext::CurrentMode() != DeploymentContext::Mode::Portable && !scriptToolbarLifecycle && !scriptToolbarLifecycleReload && !scriptToolbarRollbackNoMain && !scriptToolbarRollbackPersisted && !scriptToolbarRollbackPartial && !scriptToolbarRuntimeSize && !toolbarLayoutAdapterTransaction && !scriptsToolbarCustomizeCtrlF && !navigationScriptsRuntime && !navigationSearchFavoritesRuntime && !navigationScriptsMultiRuntime && !navigationFavoritesReadRuntime && !navigationScriptsReloadRuntime && !scriptLiveReloadRuntime && !scriptCardDialogRuntime && !scriptCatalogRefreshRuntime)
	{
		WritePortableStateTestText(reportPath, "phase=failed\nreason=not-portable\n");
		PostMessage(WM_CLOSE);
		return;
	}
	if(toolbarLayoutAdapterTransaction)
	{
		TBBUTTONS available;
		std::vector<TBBUTTON> catalog;
		std::vector<PortableToolbarItem> previous, actual, candidate;
		const bool catalogReady = GetAvailableButtons(m_CmdToolbar, available);
		if(catalogReady) for(int index = 0; index < available.GetSize(); ++index) catalog.push_back(available[index]);
		const bool capturedPrevious = ToolbarLayoutAdapter::Capture(m_CmdToolbar, previous);
		candidate = previous;
		if(candidate.size() > 1) std::swap(candidate[0], candidate[1]);
		else { PortableToolbarItem separator = {}; separator.separator = true; separator.width = 8; candidate.push_back(separator); }
		auto same = [](const std::vector<PortableToolbarItem>& left, const std::vector<PortableToolbarItem>& right) {
			if(left.size() != right.size()) return false;
			for(size_t index = 0; index < left.size(); ++index)
				if(left[index].separator != right[index].separator || left[index].command != right[index].command || left[index].width != right[index].width) return false;
			return true;
		};
		ToolbarLayoutAdapter::SetTestFailurePointForTest(ToolbarLayoutAdapter::TestFailureBeforeDelete);
		const bool deleteRejected = catalogReady && !ToolbarLayoutAdapter::Apply(m_CmdToolbar, candidate, catalog);
		const bool capturedAfterDelete = ToolbarLayoutAdapter::Capture(m_CmdToolbar, actual);
		const bool deleteRolledBack = capturedAfterDelete && same(previous, actual);
		ToolbarLayoutAdapter::SetTestFailurePointForTest(ToolbarLayoutAdapter::TestFailureBeforeAdd);
		const bool addRejected = catalogReady && !ToolbarLayoutAdapter::Apply(m_CmdToolbar, candidate, catalog);
		const bool capturedAfterAdd = ToolbarLayoutAdapter::Capture(m_CmdToolbar, actual);
		const bool addRolledBack = capturedAfterAdd && same(previous, actual);
		ToolbarLayoutAdapter::SetTestFailurePointForTest(ToolbarLayoutAdapter::TestFailureBeforeRollback);
		const bool rollbackRejected = catalogReady && !ToolbarLayoutAdapter::Apply(m_CmdToolbar, candidate, catalog);
		const bool capturedAfterRollbackFailure = ToolbarLayoutAdapter::Capture(m_CmdToolbar, actual);
		const bool rollbackFailureObserved = capturedAfterRollbackFailure && !same(previous, actual);
		ToolbarLayoutAdapter::SetTestFailurePointForTest(ToolbarLayoutAdapter::TestFailureNone);
		const bool rollbackRecovered = ToolbarLayoutAdapter::Apply(m_CmdToolbar, previous, catalog) && ToolbarLayoutAdapter::Capture(m_CmdToolbar, actual) && same(previous, actual);
		ToolbarRedrawProbe redrawProbe;
		const bool probeInstalled = ::SetWindowSubclass(m_CmdToolbar, ToolbarRedrawProbeProc, 0x4252, reinterpret_cast<DWORD_PTR>(&redrawProbe)) != FALSE;
		const bool wasVisible = ::IsWindowVisible(m_CmdToolbar) != FALSE;
		const bool reordered = probeInstalled && ToolbarLayoutAdapter::Apply(m_CmdToolbar, candidate, catalog) && ToolbarLayoutAdapter::Capture(m_CmdToolbar, actual) && same(candidate, actual);
		const bool restored = reordered && ToolbarLayoutAdapter::Apply(m_CmdToolbar, previous, catalog) && ToolbarLayoutAdapter::Capture(m_CmdToolbar, actual) && same(previous, actual);
		if(probeInstalled) ::RemoveWindowSubclass(m_CmdToolbar, ToolbarRedrawProbeProc, 0x4252);
		const bool redrawAtomic = restored && (!wasVisible || (redrawProbe.locks >= 2 && redrawProbe.locks == redrawProbe.unlocks && redrawProbe.depth == 0 && redrawProbe.partialPaint == 0 && ::IsWindowVisible(m_CmdToolbar)));
		const bool passed = catalogReady && capturedPrevious && !previous.empty() && deleteRejected && deleteRolledBack && addRejected && addRolledBack && rollbackRejected && rollbackFailureObserved && rollbackRecovered && redrawAtomic;
		CStringA report; report.Format("phase=toolbar-layout-adapter-transaction\ncatalog=%d\ndelete-rejected=%d\ndelete-rollback=%d\nadd-rejected=%d\nadd-rollback=%d\nrollback-rejected=%d\nrollback-failure-observed=%d\nrollback-recovered=%d\nresult=%s\n", catalogReady, deleteRejected, deleteRolledBack, addRejected, addRolledBack, rollbackRejected, rollbackFailureObserved, rollbackRecovered, passed ? "pass" : "fail");
		report.AppendFormat("redraw-atomic=%d\nredraw-visible=%d\nredraw-locks=%d\nredraw-partial-paint=%d\n", redrawAtomic, wasVisible, redrawProbe.locks, redrawProbe.partialPaint);
		WritePortableStateTestText(reportPath, report); PostMessage(WM_CLOSE); return;
	}
	if(scriptsToolbarCustomizeCtrlF)
	{
		std::vector<ScriptsToolbarCommand> sample;
		for (int i = 0; i < 4; ++i) { ScriptsToolbarCommand item = {}; item.command = 30000 + i; item.button.iBitmap = -1; sample.push_back(item); }
		sample[0].name = L"Alpha"; sample[0].relativePath = L"z\\alpha.js";
		sample[1].name = L"Zulu"; sample[1].relativePath = L"A\\zulu.js";
		sample[2].name = L"\u0422\u0435\u0441\u0442"; sample[2].relativePath = L"A\\nested\\one.js";
		sample[3].name = L"\u0422\u0435\u0441\u0442"; sample[3].relativePath = L"a\\nested\\two.js";
		ScriptsToolbarTarget target = {}; target.id = L"test"; target.name = L"test";
		CSimpleArray<TBBUTTON> defaults;
		CScriptsToolbarCustomizeDlg sorting(NULL, sample, defaults, _Settings, std::vector<ScriptsToolbarTarget>(1, target),
			[](const CString&, const std::vector<PortableToolbarItem>&) { return true; }, true, CString());
		bool sorted = sorting.Create(m_hWnd) != NULL;
		if (sorted) {
			CListBox list(sorting.GetDlgItem(IDC_SCRIPTS_TOOLBAR_AVAILABLE));
			sorted = list.GetCount() == 5 && list.GetItemData(1) == 1 && list.GetItemData(2) == 2 && list.GetItemData(3) == 3 && list.GetItemData(4) == 0;
			CString firstDuplicate, secondDuplicate;
			list.GetText(2, firstDuplicate); list.GetText(3, secondDuplicate);
			sorted = sorted && firstDuplicate != secondDuplicate && firstDuplicate.Find(L"one.js") >= 0 && secondDuplicate.Find(L"two.js") >= 0;
			::SendMessage(list, LB_SETSEL, TRUE, 2);
			sorting.SetDlgItemText(IDC_SCRIPTS_TOOLBAR_SEARCH, L"zulu");
			sorted = sorted && list.GetCount() == 1 && list.GetItemData(0) == 1 && list.GetSelCount() == 0;
			sorting.SetDlgItemText(IDC_SCRIPTS_TOOLBAR_SEARCH, L"");
			sorted = sorted && list.GetCount() == 5 && list.GetItemData(2) == 2 && ::SendMessage(list, LB_GETSEL, 2, 0) > 0;
			sorting.SetDlgItemText(IDC_SCRIPTS_TOOLBAR_SEARCH, L"nested");
			sorted = sorted && list.GetCount() == 2 && list.GetItemData(0) == 2 && list.GetItemData(1) == 3 && ::SendMessage(list, LB_GETSEL, 0, 0) > 0;
			::SendMessage(list, LB_SETSEL, TRUE, 1);
			::SendMessage(sorting, WM_COMMAND, MAKEWPARAM(IDC_SCRIPTS_TOOLBAR_AVAILABLE, LBN_SELCHANGE), reinterpret_cast<LPARAM>(list.m_hWnd));
			sorting.SetDlgItemText(IDC_SCRIPTS_TOOLBAR_SEARCH, L"two.js");
			sorted = sorted && list.GetCount() == 1 && list.GetItemData(0) == 3 && ::SendMessage(list, LB_GETSEL, 0, 0) > 0;
			sorting.SetDlgItemText(IDC_SCRIPTS_TOOLBAR_SEARCH, L"");
			sorted = sorted && ::SendMessage(list, LB_GETSEL, 2, 0) > 0 && ::SendMessage(list, LB_GETSEL, 3, 0) > 0;
			sorting.SetDlgItemText(IDC_SCRIPTS_TOOLBAR_SEARCH, L"zulu");
			::SendMessage(list, LB_SETSEL, TRUE, 0);
			::SendMessage(sorting, WM_COMMAND, MAKEWPARAM(IDC_SCRIPTS_TOOLBAR_AVAILABLE, LBN_SELCHANGE), reinterpret_cast<LPARAM>(list.m_hWnd));
			sorting.SetDlgItemText(IDC_SCRIPTS_TOOLBAR_SEARCH, L"");
			sorted = sorted && ::SendMessage(list, LB_GETSEL, 1, 0) > 0 && ::SendMessage(list, LB_GETSEL, 2, 0) == 0 && ::SendMessage(list, LB_GETSEL, 3, 0) == 0;
			sorting.DestroyWindow();
		}
		{
			std::vector<ScriptsToolbarCommand> numbered(4);
			for (int i = 0; i < 4; ++i) { numbered[i].command = 31000 + i; numbered[i].button.iBitmap = -1; }
			numbered[0].name = L"Zulu"; numbered[0].relativePath = L"01_Register\\01_Zulu.js";
			numbered[1].name = L"Alpha"; numbered[1].relativePath = L"01_Register\\02_Alpha.js";
			numbered[2].name = L"Alpha"; numbered[2].relativePath = L"02_Notes\\01_Alpha.js";
			numbered[3].name = L"Zulu"; numbered[3].relativePath = L"02_Notes\\02_Zulu.js";
			std::swap(numbered[0], numbered[3]);
			CScriptsToolbarCustomizeDlg numberedDialog(NULL, numbered, defaults, _Settings, std::vector<ScriptsToolbarTarget>(1, target),
				[](const CString&, const std::vector<PortableToolbarItem>&) { return true; }, true, CString());
			const bool created = numberedDialog.Create(m_hWnd) != NULL;
			sorted = sorted && created;
			if (created) {
				CListBox list(numberedDialog.GetDlgItem(IDC_SCRIPTS_TOOLBAR_AVAILABLE));
				sorted = sorted && list.GetCount() == 5 && list.GetItemData(1) == 3 && list.GetItemData(2) == 1 &&
					list.GetItemData(3) == 2 && list.GetItemData(4) == 0;
				numberedDialog.DestroyWindow();
			}
		}
		PortableToolbarItem existing = {}; existing.command = sample[0].command; target.items.push_back(existing);
		std::vector<PortableToolbarItem> savedItems;
		CScriptsToolbarCustomizeDlg insertion(NULL, sample, defaults, _Settings, std::vector<ScriptsToolbarTarget>(1, target),
			[&savedItems](const CString&, const std::vector<PortableToolbarItem>& items) { savedItems = items; return true; }, true, CString());
		bool inserted = insertion.Create(m_hWnd) != NULL;
		bool keyboardMove = false, keyboardModifierAvailable = false; CStringA keyboardDetails;
		bool independentSelection = false;
		if (inserted) {
			CListBox current(insertion.GetDlgItem(IDC_SCRIPTS_TOOLBAR_CURRENT));
			CListBox available(insertion.GetDlgItem(IDC_SCRIPTS_TOOLBAR_AVAILABLE));
			::SendMessage(current, LB_SETSEL, TRUE, 0);
			::SendMessage(available, WM_SETFOCUS, 0, 0);
			::SendMessage(available, LB_SETSEL, TRUE, 1);
			independentSelection = ::SendMessage(current, LB_GETSEL, 0, 0) > 0;
			::SendMessage(current, WM_SETFOCUS, 0, 0);
			independentSelection = independentSelection && ::SendMessage(available, LB_GETSEL, 1, 0) > 0;
			::SendMessage(available, WM_SETFOCUS, 0, 0);
			wchar_t captureDirectory[MAX_PATH] = {};
			const DWORD captureLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TOOLBAR_SELECTION_CAPTURE_DIR", captureDirectory, _countof(captureDirectory));
			if(captureLength > 0 && captureLength < _countof(captureDirectory)) {
				::ShowWindow(insertion, SW_SHOWNOACTIVATE);
				::SendMessage(insertion, WM_COMMAND, MAKEWPARAM(IDC_SCRIPTS_TOOLBAR_AVAILABLE, LBN_SELCHANGE), reinterpret_cast<LPARAM>(available.m_hWnd));
				auto capture = [&](HWND focus, LPCWSTR name) {
					::SetFocus(focus); ::RedrawWindow(insertion, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
					RECT frame = {}; ::GetWindowRect(insertion, &frame); CImage image;
					if(!image.Create(frame.right - frame.left, frame.bottom - frame.top, 32)) return false;
					HDC dc = image.GetDC(); const bool painted = dc && ::PrintWindow(insertion, dc, 0);
					if(dc) image.ReleaseDC();
					return painted && SUCCEEDED(image.Save(CString(captureDirectory) + L"\\" + name));
				};
				const InterfaceTheme originalTheme = ThemeManager::GetSelectedTheme();
				const InterfacePalette originalPalette = ThemeManager::GetNamedPalette();
				ThemeManager::CustomPalette originalCustom; const bool hadCustom = ThemeManager::GetCustomPalette(originalCustom);
				ThemeManager::SetSelectedTheme(INTERFACE_THEME_LIGHT);
				independentSelection = ThemeManager::SetNamedPalette(INTERFACE_PALETTE_SEPIA) && independentSelection;
				ThemeManager::ApplyToWindow(insertion);
				independentSelection = capture(current, L"toolbar-light-current-active.bmp") && capture(available, L"toolbar-light-available-active.bmp") && independentSelection;
				if(ThemeManager::IsDarkModeSupported()) {
					ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK);
					independentSelection = ThemeManager::SetNamedPalette(INTERFACE_PALETTE_CATPPUCCIN_MOCHA) && independentSelection;
					ThemeManager::ApplyToWindow(insertion);
					independentSelection = capture(current, L"toolbar-dark-current-active.bmp") && capture(available, L"toolbar-dark-available-active.bmp") && independentSelection;
				}
				ThemeManager::SetSelectedTheme(originalTheme);
				if(hadCustom) ThemeManager::SetCustomPalette(originalCustom); else ThemeManager::SetNamedPalette(originalPalette);
				ThemeManager::ApplyToWindow(insertion);
				::ShowWindow(insertion, SW_HIDE);
			}
			::SendMessage(insertion, WM_COMMAND, MAKEWPARAM(IDC_SCRIPTS_TOOLBAR_ADD, BN_CLICKED), reinterpret_cast<LPARAM>(insertion.GetDlgItem(IDC_SCRIPTS_TOOLBAR_ADD).m_hWnd));
			inserted = savedItems.size() == 2 && savedItems[0].command == sample[1].command && savedItems[1].command == sample[0].command;
			HWND down = insertion.GetDlgItem(IDC_SCRIPTS_TOOLBAR_DOWN), up = insertion.GetDlgItem(IDC_SCRIPTS_TOOLBAR_UP);
			inserted = inserted && ::IsWindowEnabled(down) && !::IsWindowEnabled(up);
			::SendMessage(down, BM_CLICK, 0, 0);
			inserted = inserted && savedItems.size() == 2 && savedItems[0].command == sample[0].command && savedItems[1].command == sample[1].command;
			inserted = inserted && ::IsWindowEnabled(up) && !::IsWindowEnabled(down);
			::SendMessage(up, BM_CLICK, 0, 0);
			inserted = inserted && savedItems.size() == 2 && savedItems[0].command == sample[1].command && savedItems[1].command == sample[0].command;
			for (int repeat = 0; repeat < 2; ++repeat) {
				::SendMessage(available, WM_SETFOCUS, 0, 0);
				::SendMessage(available, LB_SETSEL, FALSE, -1);
				::SendMessage(available, LB_SETSEL, TRUE, 0);
				::SendMessage(insertion, WM_COMMAND, MAKEWPARAM(IDC_SCRIPTS_TOOLBAR_ADD, BN_CLICKED), reinterpret_cast<LPARAM>(insertion.GetDlgItem(IDC_SCRIPTS_TOOLBAR_ADD).m_hWnd));
			}
			inserted = inserted && savedItems.size() == 4 && savedItems[0].separator && savedItems[1].separator && savedItems[2].command == sample[1].command;
			::SendMessage(current, LB_SETSEL, FALSE, -1);
			::SendMessage(current, LB_SETSEL, TRUE, 0);
			::SendMessage(current, LB_SETSEL, TRUE, 1);
			::SendMessage(insertion, WM_COMMAND, MAKEWPARAM(IDC_SCRIPTS_TOOLBAR_CURRENT, LBN_SELCHANGE), reinterpret_cast<LPARAM>(current.m_hWnd));
			::SendMessage(down, BM_CLICK, 0, 0);
			inserted = inserted && savedItems.size() == 4 && savedItems[0].command == sample[1].command && savedItems[1].separator && savedItems[2].separator && savedItems[3].command == sample[0].command;
			// A disjoint selection may have one item at a boundary while another
			// still moves. Check the model, retained selection and button states.
			::SendMessage(current, LB_SETSEL, FALSE, -1);
			::SendMessage(current, LB_SETSEL, TRUE, 0);
			::SendMessage(current, LB_SETSEL, TRUE, 3);
			::SendMessage(insertion, WM_COMMAND, MAKEWPARAM(IDC_SCRIPTS_TOOLBAR_CURRENT, LBN_SELCHANGE), reinterpret_cast<LPARAM>(current.m_hWnd));
			inserted = inserted && ::IsWindowEnabled(up) && ::IsWindowEnabled(down);
			::SendMessage(up, BM_CLICK, 0, 0);
			inserted = inserted && savedItems.size() == 4 && savedItems[0].command == sample[1].command && savedItems[1].separator && savedItems[2].command == sample[0].command && savedItems[3].separator &&
				::SendMessage(current, LB_GETSEL, 0, 0) > 0 && ::SendMessage(current, LB_GETSEL, 2, 0) > 0;
			::SendMessage(down, BM_CLICK, 0, 0);
			inserted = inserted && savedItems.size() == 4 && savedItems[0].separator && savedItems[1].command == sample[1].command && savedItems[2].separator && savedItems[3].command == sample[0].command &&
				::SendMessage(current, LB_GETSEL, 1, 0) > 0 && ::SendMessage(current, LB_GETSEL, 3, 0) > 0;
			::SendMessage(current, LB_SETSEL, TRUE, -1);
			::SendMessage(insertion, WM_COMMAND, MAKEWPARAM(IDC_SCRIPTS_TOOLBAR_CURRENT, LBN_SELCHANGE), reinterpret_cast<LPARAM>(current.m_hWnd));
			inserted = inserted && !::IsWindowEnabled(up) && !::IsWindowEnabled(down);
			::SendMessage(current, LB_SETSEL, FALSE, -1);
			::SendMessage(current, LB_SETSEL, TRUE, 1);
			::SendMessage(insertion, WM_COMMAND, MAKEWPARAM(IDC_SCRIPTS_TOOLBAR_CURRENT, LBN_SELCHANGE), reinterpret_cast<LPARAM>(current.m_hWnd));
			// GetKeyState reads the active input queue; the modeless test dialog
			// must be visible and focused just like the real modal dialog.
			::ShowWindow(insertion, SW_SHOWNOACTIVATE); ::SetActiveWindow(insertion); ::SetFocus(current);
			BYTE originalKeys[256] = {}, ctrlKeys[256] = {};
			if (::GetKeyboardState(originalKeys)) {
				memcpy(ctrlKeys, originalKeys, sizeof(ctrlKeys)); ctrlKeys[VK_CONTROL] |= 0x80; ctrlKeys[VK_LCONTROL] |= 0x80;
				if (::SetKeyboardState(ctrlKeys)) {
					const int controlState = ::GetKeyState(VK_CONTROL);
					keyboardModifierAvailable = (controlState & 0x8000) != 0;
					if(keyboardModifierAvailable) {
						::SendMessage(current, WM_KEYDOWN, VK_DOWN, 0);
						const bool movedDown = savedItems.size() == 4 && savedItems[0].separator && savedItems[1].separator && savedItems[2].command == sample[1].command && savedItems[3].command == sample[0].command && ::SendMessage(current, LB_GETSEL, 2, 0) > 0;
						::SendMessage(current, WM_KEYDOWN, VK_UP, 0);
						keyboardMove = movedDown && savedItems.size() == 4 && savedItems[0].separator && savedItems[1].command == sample[1].command && savedItems[2].separator && savedItems[3].command == sample[0].command && ::SendMessage(current, LB_GETSEL, 1, 0) > 0;
					}
					keyboardDetails.Format("keyboard-detail=ctrl:%d\n", controlState);
				}
				::SetKeyboardState(originalKeys);
			}
			insertion.DestroyWindow();
		}
		ScriptsToolbarTarget multiTarget = {}; multiTarget.id = L"multi-test"; multiTarget.name = L"multi-test";
		for (int index : {0, 1}) { PortableToolbarItem item = {}; item.command = sample[index].command; multiTarget.items.push_back(item); }
		std::vector<PortableToolbarItem> multiSaved;
		CScriptsToolbarCustomizeDlg multi(NULL, sample, defaults, _Settings, std::vector<ScriptsToolbarTarget>(1, multiTarget),
			[&multiSaved](const CString&, const std::vector<PortableToolbarItem>& items) { multiSaved = items; return true; }, true, CString());
		bool multiInsert = multi.Create(m_hWnd) != NULL;
		if (multiInsert) {
			CListBox current(multi.GetDlgItem(IDC_SCRIPTS_TOOLBAR_CURRENT));
			CListBox available(multi.GetDlgItem(IDC_SCRIPTS_TOOLBAR_AVAILABLE));
			::SendMessage(current, LB_SETSEL, TRUE, 1);
			::SendMessage(available, WM_SETFOCUS, 0, 0);
			::SendMessage(available, LB_SETSEL, TRUE, 1);
			::SendMessage(available, LB_SETSEL, TRUE, 2);
			::SendMessage(multi, WM_COMMAND, MAKEWPARAM(IDC_SCRIPTS_TOOLBAR_ADD, BN_CLICKED), reinterpret_cast<LPARAM>(multi.GetDlgItem(IDC_SCRIPTS_TOOLBAR_ADD).m_hWnd));
			multiInsert = multiSaved.size() == 4 && multiSaved[0].command == sample[0].command && multiSaved[1].command == sample[2].command && multiSaved[2].command == sample[3].command && multiSaved[3].command == sample[1].command &&
				::SendMessage(current, LB_GETSEL, 1, 0) > 0 && ::SendMessage(current, LB_GETSEL, 2, 0) > 0;
			multi.SetDlgItemText(IDC_SCRIPTS_TOOLBAR_SEARCH, L"__filter_excludes_removed_scripts__");
			::SendMessage(multi, WM_COMMAND, MAKEWPARAM(IDC_SCRIPTS_TOOLBAR_REMOVE, BN_CLICKED), reinterpret_cast<LPARAM>(multi.GetDlgItem(IDC_SCRIPTS_TOOLBAR_REMOVE).m_hWnd));
			multiInsert = multiInsert && multiSaved.size() == 2 && multiSaved[0].command == sample[0].command && multiSaved[1].command == sample[1].command &&
				::SendMessage(available, LB_GETSEL, 1, 0) > 0 && ::SendMessage(available, LB_GETSEL, 2, 0) > 0 &&
				::SendMessage(available, LB_GETCARETINDEX, 0, 0) == 1;
			::SendMessage(multi, WM_COMMAND, MAKEWPARAM(IDC_SCRIPTS_TOOLBAR_ADD, BN_CLICKED), reinterpret_cast<LPARAM>(multi.GetDlgItem(IDC_SCRIPTS_TOOLBAR_ADD).m_hWnd));
			multiInsert = multiInsert && multiSaved.size() == 4 && multiSaved[0].command == sample[0].command && multiSaved[1].command == sample[1].command && multiSaved[2].command == sample[2].command && multiSaved[3].command == sample[3].command;
			multi.DestroyWindow();
		}
		bool dragInsert = true; unsigned dragMask = 0; CStringA dragDetails;
		for(int position = 0; position < 6; ++position) {
			ScriptsToolbarTarget dragTarget = {}; dragTarget.id = L"drag-test"; dragTarget.name = L"drag-test";
			if(position != 3) {
				PortableToolbarItem first = {}; first.command = sample[0].command; dragTarget.items.push_back(first);
				if(position != 5) { PortableToolbarItem separator = {}; separator.separator = true; dragTarget.items.push_back(separator); }
				PortableToolbarItem last = {}; last.command = sample[1].command; dragTarget.items.push_back(last);
			}
			std::vector<PortableToolbarItem> dragSaved;
			CScriptsToolbarCustomizeDlg drag(NULL, sample, defaults, _Settings, std::vector<ScriptsToolbarTarget>(1, dragTarget),
				[&dragSaved](const CString&, const std::vector<PortableToolbarItem>& items) { dragSaved = items; return true; }, true, CString());
			if(!drag.Create(m_hWnd)) { dragInsert = false; continue; }
			::ShowWindow(drag, SW_SHOWNOACTIVATE);
			CListBox available(drag.GetDlgItem(IDC_SCRIPTS_TOOLBAR_AVAILABLE)), current(drag.GetDlgItem(IDC_SCRIPTS_TOOLBAR_CURRENT));
			int source = -1; for(int row = 0; row < available.GetCount(); ++row) if(available.GetItemData(row) == 2) { source = row; break; }
			if(source < 0) { dragInsert = false; drag.DestroyWindow(); continue; }
			if(position == 4) {
				::SendMessage(available, LB_SETSEL, TRUE, source);
				for(int row = 0; row < available.GetCount(); ++row) if(available.GetItemData(row) == 3) ::SendMessage(available, LB_SETSEL, TRUE, row);
			}
			CRect sourceRect; available.GetItemRect(source, &sourceRect);
			POINT start = {sourceRect.left + 5, (sourceRect.top + sourceRect.bottom) / 2}, destination = {5, 5};
			if(position == 1 || position == 4 || position == 5) { CRect rect; current.GetItemRect(1, &rect); destination.y = rect.top + 2; }
			else if(position == 2) { CRect rect; current.GetItemRect(2, &rect); destination.y = rect.bottom + 3; }
			::MapWindowPoints(current, available, &destination, 1);
			::SendMessage(available, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(start.x, start.y));
			const int selectedBeforeDrag = static_cast<int>(::SendMessage(available, LB_GETSELCOUNT, 0, 0));
			::SendMessage(available, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(destination.x, destination.y));
			const bool capturedDrag = ::GetCapture() == available.m_hWnd;
			::SendMessage(available, WM_LBUTTONUP, 0, MAKELPARAM(destination.x, destination.y));
			dragDetails.AppendFormat("drag-case-%d=source:%d selected:%d capture:%d start:%ld,%ld dest:%ld,%ld saved:%u\n", position, source, selectedBeforeDrag, capturedDrag, start.x, start.y, destination.x, destination.y, static_cast<unsigned>(dragSaved.size()));
			const int expectedIndex = position == 0 || position == 3 ? 0 : position == 1 || position == 4 || position == 5 ? 1 : 3;
			const size_t expectedSize = position == 3 ? 1U : position == 4 ? 5U : position == 5 ? 3U : 4U;
			const bool casePassed = dragSaved.size() == expectedSize && dragSaved[expectedIndex].command == sample[2].command &&
				(position != 4 || dragSaved[2].command == sample[3].command);
			if(casePassed) dragMask |= 1U << position;
			dragInsert = casePassed && dragInsert;
			drag.DestroyWindow();
		}
		bool inputInsert = true;
		for(int method = 0; method < 2; ++method) {
			ScriptsToolbarTarget inputTarget = {}; inputTarget.id = L"input-test"; inputTarget.name = L"input-test";
			std::vector<PortableToolbarItem> inputSaved;
			CScriptsToolbarCustomizeDlg input(NULL, sample, defaults, _Settings, std::vector<ScriptsToolbarTarget>(1, inputTarget),
				[&inputSaved](const CString&, const std::vector<PortableToolbarItem>& items) { inputSaved = items; return true; }, true, CString());
			if(!input.Create(m_hWnd)) { inputInsert = false; continue; }
			CListBox available(input.GetDlgItem(IDC_SCRIPTS_TOOLBAR_AVAILABLE));
			int source = -1; for(int row = 0; row < available.GetCount(); ++row) if(available.GetItemData(row) == 2) { source = row; break; }
			if(source >= 0) {
				::SendMessage(available, LB_SETSEL, TRUE, source);
				if(method == 0) ::SendMessage(available, WM_KEYDOWN, VK_RETURN, 0);
				else ::SendMessage(input, WM_COMMAND, MAKEWPARAM(IDC_SCRIPTS_TOOLBAR_AVAILABLE, LBN_DBLCLK), reinterpret_cast<LPARAM>(available.m_hWnd));
			}
			inputInsert = source >= 0 && inputSaved.size() == 1 && inputSaved[0].command == sample[2].command && inputInsert;
			input.DestroyWindow();
		}
		std::vector<ScriptsToolbarCommand> longCatalog;
		for(int index = 0; index < 60; ++index) {
			ScriptsToolbarCommand command = {};
			command.command = 30000 + index;
			command.name.Format(L"Script %02d", index);
			command.button.iBitmap = I_IMAGENONE;
			longCatalog.push_back(command);
		}
		std::vector<PortableToolbarItem> pinnedItems;
		ScriptsToolbarTarget pinnedTarget = {}; pinnedTarget.id = L"pinned-test"; pinnedTarget.name = L"pinned-test";
		CScriptsToolbarCustomizeDlg pinned(nullptr, longCatalog, defaults, _Settings, {pinnedTarget},
			[&](const CString&, const std::vector<PortableToolbarItem>& items) { pinnedItems = items; return true; }, true, CString());
		bool pinnedScroll = false, pinnedKeyboard = false, pinnedDrag = false;
		if(pinned.Create(m_hWnd)) {
			::ShowWindow(pinned, SW_SHOWNOACTIVATE);
			CListBox available(pinned.GetDlgItem(IDC_SCRIPTS_TOOLBAR_AVAILABLE));
			CListBox current(pinned.GetDlgItem(IDC_SCRIPTS_TOOLBAR_CURRENT));
			POINT ordinaryOrigin = {}, scrollOrigin = {};
			available.ClientToScreen(&ordinaryOrigin);
			available.SetTopIndex(12);
			available.ClientToScreen(&scrollOrigin);
			const POINT separator = {ordinaryOrigin.x + 12, (ordinaryOrigin.y + scrollOrigin.y) / 2};
			const LPARAM separatorPoint = MAKELPARAM(separator.x, separator.y);
			pinnedScroll = available.GetTopIndex() == 12 &&
				scrollOrigin.y - ordinaryOrigin.y == available.GetItemHeight(0) &&
				available.SendMessage(WM_NCHITTEST, 0, separatorPoint) == HTBORDER;
			pinnedScroll = ScriptDialogProbe::CaptureFollowup(pinned, L"script-separator.png") && pinnedScroll;
			available.SetFocus();
			available.SendMessage(WM_KEYDOWN, VK_HOME);
			available.SendMessage(WM_KEYDOWN, VK_RETURN);
			pinnedKeyboard = pinnedItems.size() == 1 && pinnedItems.front().separator;
			current.SetSel(0, TRUE);
			available.SetTopIndex(12);
			available.SendMessage(WM_NCLBUTTONDOWN, HTBORDER, separatorPoint);
			const bool independent = available.GetTopIndex() == 12 && available.GetSel(0) > 0 && current.GetSel(0) > 0;
			POINT drop = {6, 3};
			::MapWindowPoints(current, available, &drop, 1);
			const LPARAM dropPoint = MAKELPARAM(drop.x, drop.y);
			available.SendMessage(WM_MOUSEMOVE, MK_LBUTTON, dropPoint);
			available.SendMessage(WM_LBUTTONUP, 0, dropPoint);
			pinnedDrag = independent && pinnedItems.size() == 2 && pinnedItems[0].separator && pinnedItems[1].separator;
			pinned.DestroyWindow();
		}
		ScriptsToolbarCustomizeRuntimeTest::ResetCtrlFSmoke();
		ShowScriptsToolbarCustomizeDialog(m_ScriptsToolbar);
		CStringA report = ScriptsToolbarCustomizeRuntimeTest::CtrlFSmokeReport();
		if (!sorted || !inserted || (keyboardModifierAvailable && !keyboardMove) || !multiInsert || !independentSelection || !dragInsert || !inputInsert || !pinnedScroll || !pinnedKeyboard || !pinnedDrag) report.Replace("result=pass", "result=fail");
		report.AppendFormat("separator-pinned-scroll=%d\nseparator-pinned-keyboard=%d\nseparator-pinned-drag=%d\n", pinnedScroll, pinnedKeyboard, pinnedDrag);
		report.AppendFormat("directory-sort=%d\n", sorted);
		report.AppendFormat("insert-before=%d\n", inserted);
		report.AppendFormat("independent-selection=%d\n", independentSelection);
		report.AppendFormat("drag-insert=%d\n", dragInsert);
		report.AppendFormat("drag-insert-mask=%u\n", dragMask);
		report += dragDetails;
		report.AppendFormat("keyboard-and-double-click-insert=%d\n", inputInsert);
		if(keyboardModifierAvailable) report.AppendFormat("keyboard-move=%d\n", keyboardMove);
		else report += "keyboard-move=NOT_RUN (Ctrl state unavailable in isolated input queue)\n";
		report += keyboardDetails;
		report.AppendFormat("multi-insert-remove=%d\n", multiInsert);
		WritePortableStateTestText(reportPath, report);
		PostMessage(WM_CLOSE); return;
	}
	auto currentDefinitions = [&]() { std::vector<ScriptToolbarDefinition> result; for(size_t index = 0; index < m_scriptToolbars.Items().size(); ++index) result.push_back(m_scriptToolbars.Items()[index].definition); return result; };
	auto mainHasDefault = [&]() { TBBUTTON button = {}; return m_ScriptsToolbar.GetButtonCount() > 0 && m_ScriptsToolbar.GetButton(0, &button) && button.idCommand == ID_LAST_SCRIPT; };
	auto findValidationScript = [&](LPCWSTR relativePath) -> const ScriptDescriptor* {
		for(int index = 0; index < m_scripts.Menu().Count(); ++index) {
			const ScriptDescriptor& script = m_scripts.Menu().Item(index);
			if(!script.isFolder && script.relativePath == relativePath) return &script;
		}
		return NULL;
	};
	if(hotkeyExport)
	{
		wchar_t locale[LOCALE_NAME_MAX_LENGTH] = {};
		::GetEnvironmentVariableW(L"FBE_NEXT_TEST_HOTKEY_EXPORT_LOCALE", locale, _countof(locale));
		const bool russian = ::CompareStringOrdinal(locale, -1, L"ru-RU", -1, TRUE) == CSTR_EQUAL;
		_Settings.SetInterfaceLanguage(russian ? FBE_INTERFACE_LANGUAGE_RUSSIAN : FBE_INTERFACE_LANGUAGE_ENGLISH);
		FbePublishRuntimeLocaleName(russian ? L"ru-RU" : L"en-US");
		FbeResetRuntimeLocalization();
		std::vector<CHotkeysGroup> groups(_Settings.m_hotkey_groups);
		for(size_t groupIndex = 0; groupIndex < groups.size(); ++groupIndex)
			if(groups[groupIndex].m_reg_name == L"Scripts")
			{
				groups[groupIndex].m_hotkeys.push_back(CHotkey(L"runtime-export-script", L"Test <Fix> & \"Normalize\"", FCONTROL, ID_LAST_SCRIPT, VK_F9));
				groups[groupIndex].m_hotkeys.push_back(CHotkey(L"runtime-export-unassigned", L"Unassigned <ignore>", FCONTROL, ID_LAST_SCRIPT + 1, 0));
				break;
			}
		const FbeSettings::Hotkeys::ExportData data(FbeSettings::Hotkeys::BuildExportData(groups));
		const CString text(FbeSettings::Hotkeys::BuildTextExport(data));
		const CString html(FbeSettings::Hotkeys::BuildHtmlExport(data, russian ? L"ru-RU" : L"en-US"));
		WritePortableStateTestText(diagnosticsDirectory + L"hotkey-export.txt", CStringA(CW2A(text, CP_UTF8)));
		WritePortableStateTestText(diagnosticsDirectory + L"hotkey-export.html", CStringA(CW2A(html, CP_UTF8)));
		const CString title = russian ? CString(L"Горячие клавиши") : CString(L"Hotkeys");
		const CString command = russian ? CString(L"Команда") : CString(L"Command");
		const CString shortcut = russian ? CString(L"Горячая клавиша") : CString(L"Shortcut");
		const CString edit = russian ? CString(L"Редактировать") : CString(L"Edit");
		const CString merge = russian ? CString(L"Слить") : CString(L"Merge");
		const CString space = russian ? CString(L"Пробел") : CString(L"Space");
		const CString scripts = russian ? CString(L"Скрипты") : CString(L"Scripts");
		const CString plugins = russian ? CString(L"Плагины") : CString(L"Plugins");
		const bool header = text.Find(L"FictionBook Editor Next\r\n" + title + L"\r\n") == 0;
		const bool localizedNames = text.Find(L"\r\n" + edit + L"\r\n") >= 0 && text.Find(merge + L"\tAlt+Delete\r\n") >= 0;
		const bool scriptAndPluginGroups = text.Find(L"\r\n" + scripts + L"\r\n") >= 0 && text.Find(L"Test <Fix> & \"Normalize\"\tCtrl+F9\r\n") >= 0 && text.Find(L"\r\n" + plugins + L"\r\n") >= 0;
		const bool specialKeys = text.Find(space) >= 0 && text.Find(L"Backspace") >= 0 && text.Find(L"Delete") >= 0 && text.Find(L"Insert") >= 0 && text.Find(L"F2") >= 0 && text.Find(L"F7") >= 0 && text.Find(L"F8") >= 0;
		const bool tabs = text.Find(L"\t") >= 0 && text.Find(L"    ") < 0;
		const bool noEmptyGroups = text.Find(L"\r\n\r\n\r\n") < 0 && text.Find(L"Unassigned <ignore>") < 0;
		const bool htmlStructure = html.Find(L"<!doctype html>\r\n<html lang=\"") == 0 && html.Find(L"<meta charset=\"utf-8\">") >= 0 && html.Find(L"<table>") >= 0 && html.Find(L"<thead><tr><th>" + command) >= 0 && html.Find(L"<th>" + shortcut + L"</th>") >= 0 && html.Find(L"</html>") >= 0;
		const bool htmlLocalized = html.Find(L"<h2>" + title + L"</h2>") >= 0 && html.Find(L"<th colspan=\"2\">" + scripts + L"</th>") >= 0 && html.Find(L"<th colspan=\"2\">" + plugins + L"</th>") >= 0 && html.Find(space) >= 0;
		const bool htmlEscaping = html.Find(L"Test &lt;Fix&gt; &amp; &quot;Normalize&quot;") >= 0 && html.Find(L"Unassigned &lt;ignore&gt;") < 0;
		const bool sameData = data.size() > 0 && html.Find(L"<kbd>Ctrl+F9</kbd>") >= 0 && text.Find(L"Ctrl+F9") >= 0;
		const CString exportPath = reportPath + L".txt";
		bool atomicExport = FbeSettings::Hotkeys::WriteUtf8ExportFile(exportPath, L"original");
		HANDLE locked = ::CreateFileW(exportPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
		atomicExport = atomicExport && locked != INVALID_HANDLE_VALUE && !FbeSettings::Hotkeys::WriteUtf8ExportFile(exportPath, L"replacement");
		if(locked != INVALID_HANDLE_VALUE)
		{
			char bytes[32] = {}; DWORD read = 0;
			atomicExport = atomicExport && ::ReadFile(locked, bytes, sizeof(bytes), &read, NULL) && read == 11 && memcmp(bytes + 3, "original", 8) == 0;
			::CloseHandle(locked);
		}
		atomicExport = atomicExport && FbeSettings::Hotkeys::WriteUtf8ExportFile(exportPath, L"replacement");
		::DeleteFileW(exportPath);
		const bool passed = atomicExport && header && localizedNames && scriptAndPluginGroups && specialKeys && tabs && noEmptyGroups && htmlStructure && htmlLocalized && htmlEscaping && sameData;
		CStringA report;
		report.Format("phase=hotkey-export\nlocale=%ls\nheader=%d\nlocalized-names=%d\nscripts-plugins=%d\nspecial-keys=%d\ntabs=%d\nno-empty-groups=%d\nhtml-structure=%d\nhtml-localized=%d\nhtml-escaping=%d\nsame-data=%d\nresult=%s\n",
			locale, header, localizedNames, scriptAndPluginGroups, specialKeys, tabs, noEmptyGroups, htmlStructure, htmlLocalized, htmlEscaping, sameData, passed ? "pass" : "fail");
		WritePortableStateTestText(reportPath, report);
		PostMessage(WM_CLOSE);
		return;
	}	if(scriptLiveReloadRuntime)
	{
		::CreateDirectory(scriptsDirectory, NULL);
		const CString scriptPath = scriptsDirectory + L"live-reload.js";
		const bool documentReady = m_doc != NULL;
		const bool wroteFirst = WritePortableStateTestText(scriptPath, "function Run(){window.external.SetStatusBarText('version-1');}\n");
		if(documentReady && wroteFirst) m_doc->RunScript(scriptPath);
		const bool version1 = m_status_state.EffectiveMainText(false, false, CString()) == L"version-1";
		const bool wroteSecond = WritePortableStateTestText(scriptPath, "function Run(){window.external.SetStatusBarText('version-2');}\n");
		if(documentReady && wroteSecond) m_doc->RunScript(scriptPath);
		const bool version2 = m_status_state.EffectiveMainText(false, false, CString()) == L"version-2";
		CString cp1251Source = L"// \x041F\x0440\x0438\x043C\x0435\x0447\x0430\x043D\x0438\x0435: \x0438\x0441\x0445\x043E\x0434\x043D\x044B\x0439 \x0441\x043A\x0440\x0438\x043F\x0442 \x043D\x0430 \x0440\x0443\x0441\x0441\x043A\x043E\x043C \x044F\x0437\x044B\x043A\x0435.\n";
		for(int index = 0; index < 12; ++index) cp1251Source += L"// \x041F\x0440\x043E\x0432\x0435\x0440\x043A\x0430 \x043A\x043E\x0434\x0438\x0440\x043E\x0432\x043A\x0438 \x0434\x043B\x044F \x0438\x0441\x0442\x043E\x0440\x0438\x0447\x0435\x0441\x043A\x043E\x0433\x043E \x0441\x043A\x0440\x0438\x043F\x0442\x0430.\n";
		cp1251Source += L"function Run(){window.external.SetStatusBarText('\x041F\x0440\x0438\x0432\x0435\x0442 \x0438\x0437 CP1251');}\n";
		const CStringA cp1251Code(CW2A(cp1251Source, 1251));
		const bool wroteCp1251 = WritePortableStateTestText(scriptPath, cp1251Code);
		if(documentReady && wroteCp1251) m_doc->RunScript(scriptPath);
		const CString plainText = m_status_state.EffectiveMainText(false, false, CString());
		const bool plainCp1251 = plainText == L"\x041F\x0440\x0438\x0432\x0435\x0442 \x0438\x0437 CP1251";
		std::string cardScript = "/*<FBE-SCRIPT-CARD version=\"1\">\n{\"schema\":1,\"padding\":\"";
		cardScript.append(1500, 'x');
		cardScript += "\"}\n</FBE-SCRIPT-CARD>*/\n";
		cardScript += cp1251Code.GetString();
		const bool wroteCard = WritePortableStateTestText(scriptPath, cardScript.c_str());
		if(documentReady && wroteCard) m_doc->RunScript(scriptPath);
		const CString cardText = m_status_state.EffectiveMainText(false, false, CString());
		const bool cardCp1251 = cardText == L"\x041F\x0440\x0438\x0432\x0435\x0442 \x0438\x0437 CP1251";
		const bool passed = documentReady && wroteFirst && version1 && wroteSecond && version2 && wroteCp1251 && plainCp1251 && wroteCard && cardCp1251;
		CStringA report; report.Format("phase=script-live-reload\nversion-1=%d\nversion-2=%d\nplain-cp1251=%d\ncard-cp1251=%d\nplain-text=%s\ncard-text=%s\nresult=%s\n",
			version1, version2, plainCp1251, cardCp1251, static_cast<LPCSTR>(CW2A(plainText, CP_UTF8)),
			static_cast<LPCSTR>(CW2A(cardText, CP_UTF8)), passed ? "pass" : "fail");
		WritePortableStateTestText(reportPath, report); PostMessage(WM_CLOSE); return;
	}
	if(scriptCardDialogRuntime)
	{
		FbePublishRuntimeLocaleName(L"ru-RU");
		FbeResetRuntimeLocalization();
		::CreateDirectory(scriptsDirectory, NULL);
		const CString missingPath = scriptsDirectory + L"card-missing.js";
		const CString cardPath = scriptsDirectory + L"card-present.js";
		const bool wroteMissing = WritePortableStateTestText(missingPath, "function Run(){}\n");
		ScriptDescriptor script = {};
		script.name = L"Card test";
		script.path = missingPath;
		script.relativePath = L"Card test.js";
		script.uid = L"card-test-missing";
		CString resourceRoot(scriptsDirectory);
		resourceRoot.TrimRight(L"\\/");
		const int lastSlash = max(resourceRoot.ReverseFind(L'\\'), resourceRoot.ReverseFind(L'/'));
		if(lastSlash >= 0) resourceRoot = resourceRoot.Left(lastSlash);
		int runCount = 0;
		auto openCard = [this, &script, &resourceRoot, &runCount]() {
			return m_script_card_window.ShowScript(m_hWnd, script, resourceRoot,
				[&runCount](const CString&) { ++runCount; });
		};
		auto awaitCard = [this]() {
			const DWORD deadline = ::GetTickCount() + 5000;
			while(m_script_card_window.IsLoading() && static_cast<LONG>(::GetTickCount() - deadline) < 0)
			{
				MSG message = {};
				while(::PeekMessageW(&message, NULL, 0, 0, PM_REMOVE))
				{
					::TranslateMessage(&message);
					::DispatchMessageW(&message);
				}
				::Sleep(10);
			}
			return !m_script_card_window.IsLoading();
		};
		const bool openedMissing = wroteMissing && openCard() && awaitCard();
		const HWND firstWindow = m_script_card_window.m_hWnd;
		const bool missingFallback = openedMissing &&
			m_script_card_window.BodyText().Find(FbeLoadRuntimeStringByKey(L"fbe.script_card.missing",
				L"Detailed information about this script is not available yet.")) >= 0;
		const std::string cardSource =
			"/*<FBE-SCRIPT-CARD version=\"1\">\n"
			"{\"schema\":1,\"title\":\"Card test\",\"summary\":\"Card runtime summary\","
			"\"description\":\"Card runtime description\",\"version\":\"1.0\","
			"\"scope\":\"Current document, including every section, annotation, image caption and nested body selected for processing by this script\",\"modifiesDocument\":false,\"requiresSelection\":false,"
			"\"usage\":[\"Open card\"],\"warnings\":[\"Review changes before running\"],\"dependencies\":[{\"path\":\"card-test-dependency.txt\",\"sha256\":null,\"optional\":true}],"
			"\"settings\":[{\"title\":\"Mode\",\"name\":\"ModeCode\",\"value\":\"safe\","
			"\"expression\":\"+extracting(0)\",\"valueMeaning\":\"fallback value\",\"description\":\"Change mode\"},"
			"{\"name\":\"Second\",\"value\":false,\"expression\":\"false\",\"description\":\"Selection enabled: false \\u2014 \\u043d\\u0435\\u0442, true \\u2014 \\u0434\\u0430.\"},"
			"{\"name\":\"Empty\",\"value\":\"\",\"description\":\"Empty setting\"},"
			"{\"name\":\"Computed\",\"expression\":\"N100(extracting(0))\",\"description\":\"Computed setting\"},"
			"{\"name\":\"Count\",\"value\":42,\"description\":\"Numeric setting\"}],"
			"\"examples\":[{\"before\":\"abc\",\"after\":\"ABC\"}],"
			"\"undo\":{\"status\":\"explicit_calls_found\",\"description\":\"BeginUndoUnit/EndUndoUnit found\"},\"tags\":[\"case\"],"
			"\"authors\":[{\"name\":\"Tester\",\"role\":\"author\"},{\"name\":\"Second author\",\"role\":\"author\"},{\"name\":\"Helper\",\"role\":\"coauthor\"},{\"name\":\"Modifier\",\"role\":\"modifier\"},{\"name\":\"Another\",\"role\":\"modifier\"}],"
			"\"sourceRevision\":{\"algorithm\":\"sha256-exclude-fbe-card-v1\","
			"\"reviewStatus\":\"generated\","
			"\"sha256\":\"b93000a4f6aabe6d01c3db1f2b99000a48756d7181161e50dd4011758dc89c89\"}}"
			"\n</FBE-SCRIPT-CARD>*/\nfunction Run(){}\n";
		const bool wroteCard = WritePortableStateTestText(cardPath, cardSource.c_str());
		script.path = cardPath;
		script.uid = L"card-test-present";
		const bool openedCard = wroteCard && openCard() && awaitCard();
		const bool reused = openedCard && m_script_card_window.m_hWnd == firstWindow;
		const bool rendered = openedCard && m_script_card_window.BodyText().Find(L"Card runtime summary") >= 0;
		const bool structured = openedCard && m_script_card_window.VisualBlockCount() >= 9 &&
			m_script_card_window.HeaderRightText().Find(L"Helper") >= 0 &&
			m_script_card_window.HeaderRightText().Find(FbeLoadRuntimeStringByKey(L"fbe.script_card.role.coauthor", L"Co-author")) >= 0 &&
			m_script_card_window.HeaderRightText().Find(L"Tester — ") >= 0 &&
			m_script_card_window.HeaderRightText().Find(L"Second author — ") >= 0 &&
			m_script_card_window.HeaderRightText().Find(L"Modifier — ") >= 0 &&
			m_script_card_window.HeaderRightText().Find(L"Another — ") >= 0 &&
			m_script_card_window.BodyText().Find(L"Modifier") < 0 &&
			m_script_card_window.BodyText().Find(L"Review changes before running") >= 0;
		RECT originalCardBounds = {};
		::GetWindowRect(m_script_card_window.m_hWnd, &originalCardBounds);
		const int cardDpi = UiMetrics::DpiForWindow(m_script_card_window.m_hWnd);
		::SetWindowPos(m_script_card_window.m_hWnd, NULL, 0, 0,
			UiMetrics::ScaleForDpi(700, cardDpi), UiMetrics::ScaleForDpi(520, cardDpi),
			SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
		const bool canScroll = m_script_card_window.CanScroll();
		const HWND viewport = m_script_card_window.ViewportWindow();
		SCROLLBARINFO scrollBar = { sizeof(scrollBar) };
		const bool scrollGeometry = viewport && ::GetScrollBarInfo(viewport, OBJID_VSCROLL, &scrollBar) &&
			scrollBar.xyThumbBottom > scrollBar.xyThumbTop && !(scrollBar.rgstate[0] & STATE_SYSTEM_INVISIBLE);
		const POINT thumbPoint = { (scrollBar.rcScrollBar.left + scrollBar.rcScrollBar.right) / 2,
			scrollBar.rcScrollBar.top + (scrollBar.xyThumbTop + scrollBar.xyThumbBottom) / 2 };
		const bool thumbHitTest = scrollGeometry && ::SendMessageW(viewport, WM_NCHITTEST, 0,
			MAKELPARAM(thumbPoint.x, thumbPoint.y)) == HTVSCROLL;
		::SendMessageW(viewport, WM_VSCROLL, SB_LINEDOWN, 0);
		const int linePosition = m_script_card_window.ScrollPosition();
		::SendMessageW(viewport, WM_VSCROLL, SB_PAGEDOWN, 0);
		const int pagePosition = m_script_card_window.ScrollPosition();
		::SendMessageW(viewport, WM_VSCROLL, SB_BOTTOM, 0);
		const int bottomPosition = m_script_card_window.ScrollPosition();
		const int thumbTarget = bottomPosition / 2;
		::SendMessageW(viewport, WM_VSCROLL, MAKEWPARAM(SB_THUMBPOSITION, thumbTarget), 0);
		const bool thumbPosition = thumbTarget > 0 && m_script_card_window.ScrollPosition() == thumbTarget;
		::SendMessageW(viewport, WM_VSCROLL, SB_BOTTOM, 0);
		HWND richBlock = ::GetWindow(viewport, GW_CHILD);
		if(richBlock) ::SendMessageW(richBlock, WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), 0);
		const int wheelPosition = m_script_card_window.ScrollPosition();
		if(richBlock) ::SendMessageW(richBlock, WM_KEYDOWN, VK_HOME, 0);
		const int homePosition = m_script_card_window.ScrollPosition();
		if(richBlock) ::SendMessageW(richBlock, WM_KEYDOWN, VK_END, 0);
		const int endPosition = m_script_card_window.ScrollPosition();
		if(richBlock) ::SendMessageW(richBlock, WM_KEYDOWN, VK_PRIOR, 0);
		const int pageUpPosition = m_script_card_window.ScrollPosition();
		const bool responsive = thumbHitTest && thumbPosition && canScroll && linePosition > 0 && pagePosition > linePosition &&
			bottomPosition >= pagePosition && wheelPosition < bottomPosition &&
			homePosition == 0 && endPosition == bottomPosition && pageUpPosition < endPosition;
		::SetWindowPos(m_script_card_window.m_hWnd, NULL, originalCardBounds.left, originalCardBounds.top,
			originalCardBounds.right - originalCardBounds.left, originalCardBounds.bottom - originalCardBounds.top,
			SWP_NOZORDER | SWP_NOACTIVATE);
		::SendMessageW(viewport, WM_VSCROLL, SB_TOP, 0);
		const bool optionalRendered = openedCard &&
			m_script_card_window.BodyText().Find(L"including every section, annotation, image caption and nested body") >= 0 &&
			m_script_card_window.BodyText().Find(L"Mode\r\nModeCode\r\nЗначение по умолчанию: safe") >= 0 &&
			m_script_card_window.BodyText().Find(L"Selection enabled\r\nSecond\r\nЗначение в исходном коде: Нет") >= 0 &&
			m_script_card_window.BodyText().Find(L"false — нет") < 0 &&
			m_script_card_window.BodyText().Find(L"Значение в исходном коде: Пустая строка") >= 0 &&
			m_script_card_window.BodyText().Find(L"Значение: Определяется при выполнении скрипта") >= 0 &&
			m_script_card_window.BodyText().Find(L"Значение в исходном коде: 42") >= 0 &&
			m_script_card_window.BodyText().Find(L"+extracting(") < 0 &&
			m_script_card_window.BodyText().Find(L"N100(") < 0 &&
			m_script_card_window.BodyText().Find(L"Параметры задаются в общих настройках скриптов") >= 0 &&
			m_script_card_window.BodyText().Find(L"\\u0434") < 0 &&
			m_script_card_window.BodyText().Find(L"abc → ABC") >= 0 &&
			m_script_card_window.BodyText().Find(L"Отмена изменений") < 0 &&
			m_script_card_window.BodyText().Find(L"BeginUndoUnit") < 0;
		auto layoutAtWidth = [&](int logicalWidth) {
			::SetWindowPos(m_script_card_window.m_hWnd, NULL, 0, 0,
				UiMetrics::ScaleForDpi(logicalWidth, cardDpi), UiMetrics::ScaleForDpi(520, cardDpi),
				SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
			return m_script_card_window.CharacteristicLayoutRows();
		};
		const int wideCharacteristics = layoutAtWidth(1200);
		HWND characteristicViewport = m_script_card_window.ViewportWindow();
		auto layoutAtViewportWidth = [&](int logicalWidth, UINT dpi) {
			::SetWindowPos(characteristicViewport, NULL, 0, 0,
				UiMetrics::ScaleForDpi(logicalWidth, dpi), UiMetrics::ScaleForDpi(100, dpi),
				SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
			::SendMessageW(characteristicViewport, WM_VSCROLL, SB_TOP, 0);
			::SendMessageW(characteristicViewport, WM_VSCROLL, SB_BOTTOM, 0);
			return m_script_card_window.CharacteristicLayoutRows();
		};
		const int pairedCharacteristics = layoutAtViewportWidth(420, cardDpi);
		// The dialog's minimum tracking width prevents a real 260 px window.
		// Exercise the narrow content viewport directly, as can occur in a host pane.
		const int narrowCharacteristics = layoutAtViewportWidth(260, cardDpi);
		const bool characteristicLayout = wideCharacteristics == 1 && pairedCharacteristics == 2 &&
			narrowCharacteristics == 3 &&
			(::GetWindowLongPtrW(m_script_card_window.ViewportWindow(), GWL_STYLE) & WS_HSCROLL) == 0;
		bool characteristicDpiMatrix = true;
		CStringA characteristicDpiDetails;
		for(const UINT dpi : { 96U, 120U, 144U, 192U })
		{
			RECT suggested = {}; ::GetWindowRect(m_script_card_window.m_hWnd, &suggested);
			::SendMessageW(m_script_card_window.m_hWnd, WM_DPICHANGED, MAKELONG(dpi, dpi), reinterpret_cast<LPARAM>(&suggested));
			const HWND sample = m_script_card_window.GetDlgItem(IDC_SCRIPT_CARD_RUN);
			const HFONT sampleFont = sample ? reinterpret_cast<HFONT>(::SendMessageW(sample, WM_GETFONT, 0, 0)) : NULL;
			LOGFONTW fontInfo = {}; if(sampleFont) ::GetObjectW(sampleFont, sizeof(fontInfo), &fontInfo);
			characteristicDpiDetails.AppendFormat("dpi-%u-font-height=%ld;window-dpi=%u;layout-dpi=%u\n", dpi, fontInfo.lfHeight,
				UiMetrics::DpiForWindow(m_script_card_window.m_hWnd), m_script_card_window.LayoutDpi());
			characteristicDpiMatrix = characteristicDpiMatrix && m_script_card_window.LayoutDpi() == dpi;
			for(const int logicalWidth : { 1200, 1201, 1202, 420, 260 })
			{
				const int actualRows = layoutAtViewportWidth(logicalWidth, dpi);
				const int expectedRows = logicalWidth >= 1200 ? 1 : logicalWidth == 420 ? 2 : 3;
				RECT actualViewport = {}; ::GetClientRect(characteristicViewport, &actualViewport);
				characteristicDpiDetails.AppendFormat("dpi-%u-width-%d=%d/%d;client=%ld;scroll=%d\n",
					dpi, logicalWidth, actualRows, expectedRows, actualViewport.right - actualViewport.left,
					m_script_card_window.ScrollPosition());
				characteristicDpiMatrix = characteristicDpiMatrix && actualRows == expectedRows;
			}
		}
		RECT restoredDpiBounds = {}; ::GetWindowRect(m_script_card_window.m_hWnd, &restoredDpiBounds);
		::SendMessageW(m_script_card_window.m_hWnd, WM_DPICHANGED,
			MAKELONG(cardDpi, cardDpi), reinterpret_cast<LPARAM>(&restoredDpiBounds));
		::SetWindowPos(m_script_card_window.m_hWnd, NULL, originalCardBounds.left, originalCardBounds.top,
			originalCardBounds.right - originalCardBounds.left, originalCardBounds.bottom - originalCardBounds.top,
			SWP_NOZORDER | SWP_NOACTIVATE);
		const bool hashesHidden = openedCard && m_script_card_window.BodyText().Find(L"b93000a4f6") < 0;
		const bool originHidden = openedCard && m_script_card_window.OriginText().IsEmpty() &&
			m_script_card_window.StatusText().IsEmpty() &&
			!::IsWindowVisible(m_script_card_window.WarningWindow());
		const bool windowIcons = openedCard &&
			::SendMessageW(m_script_card_window.m_hWnd, WM_GETICON, ICON_SMALL, 0) != 0 &&
			::SendMessageW(m_script_card_window.m_hWnd, WM_GETICON, ICON_BIG, 0) != 0;
		HWND bodyWindow = m_script_card_window.GetDlgItem(IDC_SCRIPT_CARD_HEADER);
		CHARRANGE headingRange = { 0, 5 };
		::SendMessageW(bodyWindow, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&headingRange));
		CHARFORMAT2W headingFormat = {}; headingFormat.cbSize = sizeof(headingFormat);
		::SendMessageW(bodyWindow, EM_GETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&headingFormat));
		const bool boldHeading = (headingFormat.dwEffects & CFE_BOLD) != 0;
		const bool technicalAbsent = !::IsWindow(m_script_card_window.GetDlgItem(1703)) &&
			!::IsWindow(m_script_card_window.GetDlgItem(1704)) &&
			!::IsWindow(m_script_card_window.GetDlgItem(1705));
		auto clipboardText = [&]() -> CString {
			CString value;
			if(::OpenClipboard(m_script_card_window.m_hWnd)) {
				HANDLE data = ::GetClipboardData(CF_UNICODETEXT);
				if(data) { LPCWSTR text = static_cast<LPCWSTR>(::GlobalLock(data)); if(text) { value = text; ::GlobalUnlock(data); } }
				::CloseClipboard();
			}
			return value;
		};
		wchar_t skipClipboardValue[4] = {};
		const bool clipboardSkipped = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_SKIP_CLIPBOARD", skipClipboardValue, _countof(skipClipboardValue)) == 1 && skipClipboardValue[0] == L'1';
		auto setClipboardText = [this](const wchar_t* value) -> bool {
			const SIZE_T bytes = (wcslen(value) + 1) * sizeof(wchar_t);
			HGLOBAL memory = ::GlobalAlloc(GMEM_MOVEABLE, bytes);
			if (!memory) return false;
			void* target = ::GlobalLock(memory);
			if (!target) { ::GlobalFree(memory); return false; }
			memcpy(target, value, bytes); ::GlobalUnlock(memory);
			if (!::OpenClipboard(m_script_card_window.m_hWnd)) { ::GlobalFree(memory); return false; }
			const bool ok = ::EmptyClipboard() && ::SetClipboardData(CF_UNICODETEXT, memory) != NULL;
			if (ok) memory = NULL;
			const bool closed = ::CloseClipboard() != FALSE;
			if (memory) ::GlobalFree(memory);
			return ok && closed;
		};
		const wchar_t* clipboardSentinel = L"FBE script card clipboard test sentinel";
		const bool clipboardCaptured = !clipboardSkipped && setClipboardText(clipboardSentinel) && clipboardText() == clipboardSentinel;
		const DWORD beforeCopySequence = ::GetClipboardSequenceNumber();
		const HWND copyButton = m_script_card_window.GetDlgItem(IDC_SCRIPT_CARD_COPY);
		const bool copyCommandExecuted = clipboardCaptured && ::IsWindow(copyButton) && ::IsWindowEnabled(copyButton);
		if (copyCommandExecuted) ::SendMessageW(copyButton, BM_CLICK, 0, 0);
		const DWORD copySequence = ::GetClipboardSequenceNumber();
		const CString copied = clipboardCaptured ? clipboardText() : CString();
		const DWORD afterReadSequence = ::GetClipboardSequenceNumber();
		const bool clipboardStillOurs = copySequence != beforeCopySequence &&
			afterReadSequence == copySequence;
		const bool clipboardRestoreAttempted = clipboardCaptured && clipboardStillOurs;
		::SetLastError(ERROR_SUCCESS);
		const bool clipboardRestored = clipboardRestoreAttempted && setClipboardText(clipboardSentinel) && clipboardText() == clipboardSentinel;
		DWORD clipboardRestoreError = clipboardRestored ? ERROR_SUCCESS : ::GetLastError();
		if (!clipboardRestored && clipboardRestoreError == ERROR_SUCCESS)
			clipboardRestoreError = clipboardRestoreAttempted ? ERROR_INVALID_DATA : ERROR_CANCELLED;
		const bool copiedContent = copied.Find(L"Card test") >= 0 && copied.Find(L"1.0") >= 0 &&
			copied.Find(L"Card runtime summary") >= 0 && copied.Find(L"Card runtime description") >= 0 &&
			copied.Find(L"Open card") >= 0 && copied.Find(L"Review changes before running") >= 0 &&
			copied.Find(L"card-test-dependency.txt") >= 0 &&
			copied.Find(L"Tester — ") >= 0 && copied.Find(L"Second author — ") >= 0 &&
			copied.Find(L"Modifier — ") >= 0 && copied.Find(L"Another — ") >= 0 &&
			copied.Find(cardPath) >= 0 && copied.Find(L"b93000a4f6") < 0 &&
			copied.Find(L"Значение по умолчанию: safe") >= 0 && copied.Find(L"+extracting(") < 0;
		const bool copiedDetails = copyCommandExecuted && copiedContent;
		const bool uidUpdated = m_script_card_window.CurrentUid() == script.uid;
		const bool altered = WritePortableStateTestText(cardPath, (cardSource + " ").c_str());
		script.relativePath = L"Иллюстрации/Подраздел/card-present.js";
		const bool reopened = altered && openCard() && awaitCard();
		wchar_t header[512] = {};
		::GetWindowTextW(m_script_card_window.GetDlgItem(IDC_SCRIPT_CARD_HEADER), header, _countof(header));
		const bool categoryShown = CString(header).Find(L"Иллюстрации/Подраздел") >= 0;
		const bool changedWarning = reopened && m_script_card_window.StatusText() ==
			FbeLoadRuntimeStringByKey(L"fbe.script_card.changed", L"⚠ Code changed. Description may be outdated") &&
			::IsWindowVisible(m_script_card_window.WarningWindow());
		auto checkReviewOrigin = [&](const char* review) {
			std::string source = cardSource;
			const std::string marker = "\"reviewStatus\":\"generated\"";
			const size_t position = source.find(marker);
			if(position == std::string::npos) return false;
			source.replace(position, marker.size(), std::string("\"reviewStatus\":\"") + review + "\"");
			return WritePortableStateTestText(cardPath, source.c_str()) && openCard() && awaitCard() &&
				m_script_card_window.OriginText().IsEmpty() && m_script_card_window.StatusText().IsEmpty() &&
				!::IsWindowVisible(m_script_card_window.WarningWindow());
		};
		const bool originStates = checkReviewOrigin("reviewed") && checkReviewOrigin("unknown");
		const bool buttons = ::IsWindow(m_script_card_window.GetDlgItem(IDC_SCRIPT_CARD_RUN)) &&
			::IsWindow(m_script_card_window.GetDlgItem(IDC_SCRIPT_CARD_OPEN)) &&
			::IsWindow(m_script_card_window.GetDlgItem(IDC_SCRIPT_CARD_COPY));
		m_script_card_window.ShowWindow(SW_HIDE);
		_Settings.SetScriptsFolder(scriptsDirectory, true);
		_Settings.SetDocumentTreeScripts(true, true);
		const bool initialized = InitializeScripts();
		RefreshNavigationScriptTree();
		CTreeView& tree = m_document_tree.m_tree.m_tree;
		if(!tree.IsScriptMode()) m_document_tree.m_tree.ToggleScriptMode();
		tree.SetScriptFilter(CString());
		m_document_tree.ShowWindow(SW_SHOW);
		m_document_tree.m_tree.ShowWindow(SW_SHOW);
		tree.ShowWindow(SW_SHOW);
		HTREEITEM selectedItem = tree.FindScriptTreeItem(L"card-missing.js");
		HTREEITEM infoItem = tree.FindScriptTreeItem(L"card-present.js");
		CString infoUid;
		for(int index = 0; index < m_scripts.Menu().Count(); ++index)
			if(m_scripts.Menu().Item(index).relativePath == L"card-present.js") infoUid = m_scripts.Menu().Item(index).uid;
		::SetWindowPos(tree.m_hWnd, NULL, 0, 0, 400, 300, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
		if(infoItem != NULL) tree.EnsureVisible(infoItem);
		if(selectedItem != NULL) tree.SelectItem(selectedItem);
		RECT infoRow = {}, treeClient = {};
		const bool rowVisible = infoItem != NULL && tree.GetItemRect(infoItem, &infoRow, FALSE);
		tree.GetClientRect(&treeClient);
		const int infoX = treeClient.right - UiMetrics::ScaleForDpi(15, UiMetrics::DpiForWindow(tree.m_hWnd));
		const int infoY = (infoRow.top + infoRow.bottom) / 2;
		POINT priorCursor = {};
		::GetCursorPos(&priorCursor);
		POINT infoPoint = { infoX, infoY };
		tree.ClientToScreen(&infoPoint);
		if(rowVisible) {
			::SetCursorPos(infoPoint.x, infoPoint.y);
			::SendMessageW(tree.m_hWnd, WM_MOUSEMOVE, 0, MAKELPARAM(infoX, infoY));
		}
		POINT observedCursor = {};
		::GetCursorPos(&observedCursor);
		const bool cursorPlaced = observedCursor.x == infoPoint.x && observedCursor.y == infoPoint.y;
		const bool previewDelayed = rowVisible && !tree.ScriptPreviewVisible();
		// Isolated runtime desktops can reject SetCursorPos. Advance the same hover timer
		// after its delay before dispatching queued mouse-leave messages in that case.
		if(rowVisible && (!cursorPlaced || ::WindowFromPoint(observedCursor) != tree.m_hWnd)) {
			::Sleep(470);
			::SendMessageW(tree.m_hWnd, WM_MOUSEMOVE, 0, MAKELPARAM(infoX, infoY));
			::SendMessageW(tree.m_hWnd, WM_TIMER, 0x53435001, 0);
			if(!tree.ScriptPreviewVisible()) {
				BOOL handled = FALSE;
				tree.OnScriptPreviewTimer(WM_TIMER, 0x53435001, 0, handled);
			}
		}
		const DWORD previewDeadline = ::GetTickCount() + 900;
		while(rowVisible && !tree.ScriptPreviewVisible() && ::GetTickCount() < previewDeadline) {
			MSG message = {};
			while(::PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) {
				::TranslateMessage(&message);
				::DispatchMessageW(&message);
			}
			::Sleep(10);
		}
		const bool previewShown = tree.ScriptPreviewVisible() && tree.ScriptPreviewUid() == infoUid &&
			tree.ScriptPreviewText().Find(L"Card runtime summary") >= 0;
		const HWND previewWindow = tree.ScriptPreviewWindow();
		const bool previewReusable = previewWindow != NULL && ::IsWindow(previewWindow);
		RECT previewBounds = {};
		const bool previewBoundsValid = previewReusable && ::GetWindowRect(previewWindow, &previewBounds);
		const int previewDpi = UiMetrics::DpiForWindow(tree.m_hWnd);
		const POINT bridgePoint = { infoPoint.x,
			previewBounds.top > infoPoint.y ? previewBounds.top - UiMetrics::ScaleForDpi(2, previewDpi) :
				previewBounds.bottom + UiMetrics::ScaleForDpi(2, previewDpi) };
		const bool previewBridge = previewBoundsValid && tree.ScriptPreviewTransitionContains(bridgePoint);
		const POINT popupPoint = { previewBounds.right - UiMetrics::ScaleForDpi(20, previewDpi),
			previewBounds.top + UiMetrics::ScaleForDpi(23, previewDpi) };
		const POINT emptyPoint = { previewBounds.left - UiMetrics::ScaleForDpi(20, previewDpi),
			(previewBounds.top + previewBounds.bottom) / 2 };
		auto pumpPreviewFor = [](DWORD milliseconds) {
			const DWORD deadline = ::GetTickCount() + milliseconds;
			while(::GetTickCount() < deadline) {
				MSG message = {};
				while(::PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) {
					::TranslateMessage(&message);
					::DispatchMessageW(&message);
				}
				::Sleep(10);
			}
		};
		// WM_TIMER is low priority. Observe the actual hide transition after the
		// 250 ms production timer, including delivery on a busy desktop.
		auto waitForPreviewExit = [&]() {
		    const ULONGLONG deadline = ::GetTickCount64() + 3000;
		    do { pumpPreviewFor(20); }
		    while(tree.ScriptPreviewVisible() && ::GetTickCount64() < deadline);
		};
		::SetCursorPos(bridgePoint.x, bridgePoint.y);
		POINT bridgeCursor = {};
		::GetCursorPos(&bridgeCursor);
		::SendMessageW(tree.m_hWnd, WM_MOUSELEAVE, 0, 0);
		pumpPreviewFor(320);
		const bool previewBridgeTimer = previewBridge && bridgeCursor.x == bridgePoint.x &&
			bridgeCursor.y == bridgePoint.y && tree.ScriptPreviewVisible() && tree.ScriptPreviewUid() == infoUid;
		::SetCursorPos(emptyPoint.x, emptyPoint.y);
		waitForPreviewExit();
		POINT exitCursor = {};
		::GetCursorPos(&exitCursor);
		const bool previewBridgeExit = previewBridgeTimer && exitCursor.x == emptyPoint.x &&
			exitCursor.y == emptyPoint.y && !tree.ScriptPreviewVisible();
		::SetCursorPos(infoPoint.x, infoPoint.y);
		::SendMessageW(tree.m_hWnd, WM_MOUSEMOVE, 0, MAKELPARAM(infoX, infoY));
		::Sleep(470);
		::SendMessageW(tree.m_hWnd, WM_TIMER, 0x53435001, 0);
		::SetCursorPos(bridgePoint.x, bridgePoint.y);
		::SendMessageW(tree.m_hWnd, WM_MOUSELEAVE, 0, 0);
		::SetCursorPos(popupPoint.x, popupPoint.y);
		::SendMessageW(previewWindow, WM_MOUSEMOVE, 0, MAKELPARAM(popupPoint.x - previewBounds.left, popupPoint.y - previewBounds.top));
		pumpPreviewFor(30); // Deliver real pointer input before simulating its departure.
		const bool previewPointerLink = previewBridgeExit && tree.ScriptPreviewVisible() &&
			tree.ScriptPreviewUid() == infoUid && ::WindowFromPoint(popupPoint) == previewWindow;
		::SetCursorPos(emptyPoint.x, emptyPoint.y);
		::SendMessageW(previewWindow, WM_MOUSELEAVE, 0, 0);
		waitForPreviewExit();
		::GetCursorPos(&exitCursor);
		characteristicDpiDetails.AppendFormat("popup-exit-cursor=%ld,%ld target=%ld,%ld visible=%d transition=%d\n",
		    exitCursor.x, exitCursor.y, emptyPoint.x, emptyPoint.y, tree.ScriptPreviewVisible(), tree.ScriptPreviewTransitionContains(exitCursor));
		const bool previewPointerExit = previewPointerLink && exitCursor.x == emptyPoint.x &&
			exitCursor.y == emptyPoint.y && !tree.ScriptPreviewVisible();
		::SetCursorPos(infoPoint.x, infoPoint.y);
		::SendMessageW(tree.m_hWnd, WM_MOUSEMOVE, 0, MAKELPARAM(infoX, infoY));
		::Sleep(470);
		::SendMessageW(tree.m_hWnd, WM_TIMER, 0x53435001, 0);
		const bool previewReopened = tree.ScriptPreviewVisible() && tree.ScriptPreviewUid() == infoUid;
		RECT neighborRow = {};
		const bool neighborVisible = selectedItem != NULL && tree.GetItemRect(selectedItem, &neighborRow, FALSE);
		const int neighborY = (neighborRow.top + neighborRow.bottom) / 2;
		POINT neighborPoint = { infoX, neighborY };
		tree.ClientToScreen(&neighborPoint);
		if(neighborVisible) {
			::SetCursorPos(neighborPoint.x, neighborPoint.y);
			::SendMessageW(tree.m_hWnd, WM_MOUSEMOVE, 0, MAKELPARAM(infoX, neighborY));
			::SetCursorPos(bridgePoint.x, bridgePoint.y);
			::SendMessageW(tree.m_hWnd, WM_MOUSELEAVE, 0, 0);
			::Sleep(470);
			::SendMessageW(tree.m_hWnd, WM_TIMER, 0x53435001, 0);
			::SetCursorPos(popupPoint.x, popupPoint.y);
			::SendMessageW(previewWindow, WM_MOUSEMOVE, 0, MAKELPARAM(popupPoint.x - previewBounds.left, popupPoint.y - previewBounds.top));
		}
		const bool previewPointerCrossing = previewReopened && neighborVisible && tree.ScriptPreviewVisible() &&
			tree.ScriptPreviewUid() == infoUid && tree.ScriptPreviewWindow() == previewWindow;
		BOOL activationHandled = FALSE;
		OnCaretMarkerActivation(WM_ACTIVATEAPP, FALSE, 0, activationHandled);
		const bool previewDeactivated = previewPointerCrossing && !tree.ScriptPreviewVisible();
		::SetCursorPos(infoPoint.x, infoPoint.y);
		::SendMessageW(tree.m_hWnd, WM_MOUSEMOVE, 0, MAKELPARAM(infoX, infoY));
		::Sleep(470);
		::SendMessageW(tree.m_hWnd, WM_TIMER, 0x53435001, 0);
		if(neighborVisible) ::SendMessageW(tree.m_hWnd, WM_MOUSEMOVE, 0, MAKELPARAM(infoX, neighborY));
		const bool previewCrossing = neighborVisible && tree.ScriptPreviewVisible() &&
			tree.ScriptPreviewUid() == infoUid && tree.ScriptPreviewWindow() == previewWindow;
		if(neighborVisible) ::SendMessageW(tree.m_hWnd, WM_MOUSEMOVE, 0, MAKELPARAM(infoX, infoY));
		if(neighborVisible) ::SendMessageW(tree.m_hWnd, WM_MOUSEMOVE, 0, MAKELPARAM(infoX, neighborY));
		::Sleep(470);
		if(neighborVisible) ::SendMessageW(tree.m_hWnd, WM_TIMER, 0x53435001, 0);
		const CString neighborUid = tree.ScriptPreviewUid();
		const bool previewSwitch = previewCrossing && tree.ScriptPreviewVisible() &&
			neighborUid != infoUid && tree.ScriptPreviewWindow() == previewWindow;
		if(previewSwitch) ::SendMessageW(previewWindow, WM_LBUTTONUP, 0,
			MAKELPARAM(UiMetrics::ScaleForDpi(35, previewDpi), UiMetrics::ScaleForDpi(48, previewDpi)));
		const bool previewSurface = previewSwitch && awaitCard() &&
			m_script_card_window.CurrentUid() == neighborUid &&
			tree.GetSelectedItem() == selectedItem && runCount == 0;
		if(rowVisible) ::SendMessageW(tree.m_hWnd, WM_MOUSEMOVE, 0, MAKELPARAM(infoX, infoY));
		::Sleep(470);
		if(rowVisible) ::SendMessageW(tree.m_hWnd, WM_TIMER, 0x53435001, 0);
		const int linkX = previewBounds.right - previewBounds.left - UiMetrics::ScaleForDpi(20, previewDpi);
		const int linkY = UiMetrics::ScaleForDpi(23, previewDpi);
		if(previewBoundsValid) ::SendMessageW(previewWindow, WM_LBUTTONUP, 0, MAKELPARAM(linkX, linkY));
		const bool previewLink = previewBoundsValid && awaitCard() &&
			m_script_card_window.CurrentUid() == infoUid && !tree.ScriptPreviewVisible();
		::SetCursorPos(priorCursor.x, priorCursor.y);
		if(rowVisible) {
			::SendMessageW(tree.m_hWnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(infoX, infoY));
			::SendMessageW(tree.m_hWnd, WM_LBUTTONUP, 0, MAKELPARAM(infoX, infoY));
		}
		const bool infoOpened = initialized && rowVisible && awaitCard() &&
			m_script_card_window.CurrentUid() == infoUid && tree.GetSelectedItem() == selectedItem &&
			m_script_card_window.m_hWnd == firstWindow;
		const bool infoSelectionMatched = tree.GetSelectedItem() == selectedItem;
		if(rowVisible) ::SendMessageW(tree.m_hWnd, WM_LBUTTONDBLCLK, MK_LBUTTON, MAKELPARAM(infoX, infoY));
		const bool infoDoubleClickSafe = runCount == 0;
		if(infoItem != NULL) tree.SelectItem(infoItem);
		const bool contextOpened = infoItem != NULL && tree.ExecuteScriptPopupCommand(NavigationPopupAboutScript) &&
			awaitCard() && m_script_card_window.CurrentUid() == infoUid && m_script_card_window.m_hWnd == firstWindow;
		if(selectedItem != NULL) tree.SetItemState(selectedItem, TVIS_SELECTED, TVIS_SELECTED);
		const bool multiCardDisabled = selectedItem != NULL && !tree.ExecuteScriptPopupCommand(NavigationPopupAboutScript) &&
			m_script_card_window.CurrentUid() == infoUid;
		wchar_t artifactDirectory[MAX_PATH] = {};
		const DWORD artifactLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_ARTIFACT_DIR", artifactDirectory, _countof(artifactDirectory));
		auto captureWindow = [&](HWND window, LPCWSTR filename) -> bool {
			if(artifactLength == 0) return true;
			if(artifactLength >= _countof(artifactDirectory) || !::IsWindow(window)) return false;
			RECT bounds = {};
			if(!::GetWindowRect(window, &bounds)) return false;
			const int width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
			if(width < 100 || height < 20) return false;
			BITMAPINFO info = {};
			info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
			info.bmiHeader.biWidth = width;
			info.bmiHeader.biHeight = -height;
			info.bmiHeader.biPlanes = 1;
			info.bmiHeader.biBitCount = 32;
			void* pixels = NULL;
			HBITMAP bitmap = ::CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &pixels, NULL, 0);
			HDC memory = bitmap ? ::CreateCompatibleDC(NULL) : NULL;
			HGDIOBJ previous = memory ? ::SelectObject(memory, bitmap) : NULL;
			bool saved = false;
			if(pixels && previous && ::PrintWindow(window, memory, 0)) {
				BITMAPFILEHEADER header = {};
				header.bfType = 0x4d42;
				header.bfOffBits = sizeof(header) + sizeof(BITMAPINFOHEADER);
				header.bfSize = header.bfOffBits + width * height * 4;
				const CString path = CString(artifactDirectory) + L"\\" + filename;
				HANDLE file = ::CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
				if(file != INVALID_HANDLE_VALUE) {
					DWORD written = 0;
					saved = ::WriteFile(file, &header, sizeof(header), &written, NULL) && written == sizeof(header) &&
						::WriteFile(file, &info.bmiHeader, sizeof(info.bmiHeader), &written, NULL) && written == sizeof(info.bmiHeader) &&
						::WriteFile(file, pixels, width * height * 4, &written, NULL) && written == static_cast<DWORD>(width * height * 4);
					::CloseHandle(file);
				}
			}
			if(previous) ::SelectObject(memory, previous);
			if(memory) ::DeleteDC(memory);
			if(bitmap) ::DeleteObject(bitmap);
			return saved;
		};
		const bool cardScreenshot = captureWindow(m_script_card_window.m_hWnd, L"script-card.bmp");
		const bool treeScreenshot = captureWindow(tree.m_hWnd, L"script-tree-info.bmp");
		const InterfaceTheme originalTheme = ThemeManager::GetSelectedTheme();
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK);
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
		::RedrawWindow(tree.m_hWnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
		::RedrawWindow(m_script_card_window.m_hWnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
		const bool darkCardScreenshot = captureWindow(m_script_card_window.m_hWnd, L"script-card-dark.bmp");
		const bool darkTreeScreenshot = captureWindow(tree.m_hWnd, L"script-tree-info-dark.bmp");
		ThemeManager::SetSelectedTheme(originalTheme);
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
		const bool infoUidMatched = m_script_card_window.CurrentUid() == infoUid;
		const int infoRunCount = runCount;
		int commentRunCount = 0;
		wchar_t executable[MAX_PATH] = {};
		::GetModuleFileNameW(NULL, executable, _countof(executable));
		CString runtimePath(executable);
		runtimePath = runtimePath.Left(runtimePath.ReverseFind(L'\\'));
		const CString commentPath = runtimePath + L"\\Scripts\\03_Комментарии\\01_Добавить комментарий, остаться на его ссылке.js";
		const ScriptCards::Card commentCard = ScriptCards::LoadFile(commentPath);
		ScriptDescriptor comment = {};
		comment.name = L"Добавить комментарий, остаться на его ссылке";
		comment.path = commentPath;
		comment.relativePath = L"03_Комментарии/01_Добавить комментарий, остаться на его ссылке.js";
		comment.uid = L"comment-card-visual";
		const bool commentOpened = m_script_card_window.ShowScript(m_hWnd, comment, runtimePath,
			[&commentRunCount](const CString&) { ++commentRunCount; }) && awaitCard();
		const bool commentContent = commentOpened && commentCard.state == ScriptCards::State::Current &&
			commentCard.reviewStatus == L"generated" && commentCard.settingRows.size() == 11 &&
			commentCard.settingRows.front().title == L"Шаблон ID комментария" &&
			commentCard.warnings.size() == 1 && commentCard.undo.Find(L"BeginUndoUnit") < 0 &&
			m_script_card_window.HeaderRightText().Find(L"Sclex — Автор") >= 0 &&
			m_script_card_window.BodyText().Find(L"InsideTag") < 0 &&
			m_script_card_window.BodyText().Find(L"Пустая строка") >= 0 &&
			m_script_card_window.BodyText().Find(L"Значение литерала/резервное значение") < 0 &&
			m_script_card_window.BodyText().Find(L"Запуск внешнего приложения") < 0 &&
			m_script_card_window.StatusText().IsEmpty() &&
			!::IsWindowVisible(m_script_card_window.WarningWindow());
		auto readTestFile = [](const CString& path, std::vector<BYTE>& bytes) -> bool {
			HANDLE file = ::CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
				NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
			if (file == INVALID_HANDLE_VALUE) return false;
			LARGE_INTEGER size = {}; DWORD read = 0;
			const bool sized = ::GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart <= 1024 * 1024;
			if (sized) bytes.resize(static_cast<size_t>(size.QuadPart));
			const bool ok = sized && ::ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &read, NULL) && static_cast<size_t>(read) == bytes.size();
			::CloseHandle(file); return ok;
		};
		const CString commentJsonPath = ScriptCards::ExternalCardPath(commentPath);
		std::vector<BYTE> jsBeforeCopy, jsAfterCopy, jsonBeforeCopy, jsonAfterCopy;
		const bool commentFilesCaptured = readTestFile(commentPath, jsBeforeCopy) && readTestFile(commentJsonPath, jsonBeforeCopy);
		bool commentCopyValid = false, commentCopyRestored = false;
		if (!clipboardSkipped && commentOpened && commentFilesCaptured) {
			const DWORD beforeCommentCopy = ::GetClipboardSequenceNumber();
			::SendMessageW(m_script_card_window.GetDlgItem(IDC_SCRIPT_CARD_COPY), BM_CLICK, 0, 0);
			const DWORD afterCommentCopy = ::GetClipboardSequenceNumber();
			const CString commentText = clipboardText();
			commentCopyValid = commentText.Find(comment.name) >= 0 && commentText.Find(L"Sclex") >= 0 &&
				commentText.Find(commentPath) >= 0;
			if (afterCommentCopy != beforeCommentCopy && ::GetClipboardSequenceNumber() == afterCommentCopy)
				commentCopyRestored = setClipboardText(clipboardSentinel) && clipboardText() == clipboardSentinel;
		}
		const bool commentFilesUnchanged = commentFilesCaptured && readTestFile(commentPath, jsAfterCopy) &&
			readTestFile(commentJsonPath, jsonAfterCopy) && jsBeforeCopy == jsAfterCopy && jsonBeforeCopy == jsonAfterCopy;
		::SetWindowPos(m_script_card_window.m_hWnd, NULL, 0, 0,
			UiMetrics::ScaleForDpi(620, cardDpi), UiMetrics::ScaleForDpi(460, cardDpi),
			SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
		const bool commentNarrow = m_script_card_window.CanScroll() &&
			captureWindow(m_script_card_window.m_hWnd, L"comment-card-narrow.bmp");
		::SendMessageW(m_script_card_window.ViewportWindow(), WM_VSCROLL, SB_BOTTOM, 0);
		const bool commentSettings = m_script_card_window.ScrollPosition() > 0 &&
			captureWindow(m_script_card_window.m_hWnd, L"comment-card-settings.bmp");
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK);
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
		const bool commentDark = captureWindow(m_script_card_window.m_hWnd, L"comment-card-settings-dark.bmp");
		ThemeManager::SetSelectedTheme(originalTheme);
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
		const CString alteredComment = scriptsDirectory + L"comment-changed.js";
		const bool commentCopied = ::CopyFileW(commentPath, alteredComment, FALSE) != FALSE;
		// The copied user script has its own external-card identity. Preserve
		// the original expected revision to exercise the Changed warning.
		const CString originalCardPath = ScriptCards::ExternalCardPath(commentPath);
		const CString alteredCardPath = ScriptCards::ExternalCardPath(alteredComment);
		const bool alteredCardCopied = !originalCardPath.IsEmpty() && !alteredCardPath.IsEmpty() &&
			::CopyFileW(originalCardPath, alteredCardPath, FALSE) != FALSE;
		bool commentAltered = false;
		if(commentCopied && alteredCardCopied) {
			HANDLE file = ::CreateFileW(alteredComment, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
			if(file != INVALID_HANDLE_VALUE) { DWORD written = 0; commentAltered = ::WriteFile(file, " ", 1, &written, NULL) && written == 1; ::CloseHandle(file); }
		}
		comment.path = alteredComment;
		const bool commentReopened = commentAltered && m_script_card_window.ShowScript(m_hWnd, comment, runtimePath,
			[&commentRunCount](const CString&) { ++commentRunCount; }) && awaitCard();
		RECT warningBounds = {}, copyBounds = {};
		::GetWindowRect(m_script_card_window.WarningWindow(), &warningBounds);
		::GetWindowRect(m_script_card_window.GetDlgItem(IDC_SCRIPT_CARD_COPY), &copyBounds);
		const bool commentWarning = commentReopened && ::IsWindowVisible(m_script_card_window.WarningWindow()) &&
			warningBounds.right <= copyBounds.left &&
			m_script_card_window.WarningText() == L"⚠ Код изменён. Описание может быть устаревшим" &&
			captureWindow(m_script_card_window.m_hWnd, L"comment-card-changed.bmp");
		TOOLINFOW warningTip = { sizeof(warningTip) };
		wchar_t warningTipText[160] = {};
		warningTip.hwnd = m_script_card_window.m_hWnd;
		warningTip.uId = reinterpret_cast<UINT_PTR>(m_script_card_window.WarningWindow());
		warningTip.lpszText = warningTipText;
		::SendMessageW(m_script_card_window.WarningTooltipWindow(), TTM_GETTEXTW, 0, reinterpret_cast<LPARAM>(&warningTip));
		const bool commentTooltip = CString(warningTipText) == m_script_card_window.WarningText();
		::SetWindowPos(m_script_card_window.m_hWnd, NULL, 0, 0,
			UiMetrics::ScaleForDpi(1100, cardDpi), UiMetrics::ScaleForDpi(460, cardDpi),
			SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
		wchar_t warningLabel[160] = {};
		::GetWindowTextW(m_script_card_window.WarningWindow(), warningLabel, _countof(warningLabel));
		const bool commentWide = CString(warningLabel) == m_script_card_window.WarningText() &&
			captureWindow(m_script_card_window.m_hWnd, L"comment-card-changed-wide.bmp");
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK);
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
		const bool commentChangedDark = ::IsWindowVisible(m_script_card_window.WarningWindow()) &&
			captureWindow(m_script_card_window.m_hWnd, L"comment-card-changed-dark.bmp");
		ThemeManager::SetSelectedTheme(originalTheme);
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
		if(selectedItem != NULL) tree.EnsureVisible(selectedItem);
		RECT missingRow = {};
		const bool missingRowVisible = selectedItem != NULL && tree.GetItemRect(selectedItem, &missingRow, FALSE);
		if(missingRowVisible) {
			RECT missingClient = {};
			tree.GetClientRect(&missingClient);
			const int missingX = missingClient.right - UiMetrics::ScaleForDpi(15, UiMetrics::DpiForWindow(tree.m_hWnd));
			const int missingY = (missingRow.top + missingRow.bottom) / 2;
			POINT missingPoint = { missingX, missingY };
			tree.ClientToScreen(&missingPoint);
			::SetCursorPos(missingPoint.x, missingPoint.y);
			::SendMessageW(tree.m_hWnd, WM_MOUSELEAVE, 0, 0);
			::SendMessageW(tree.m_hWnd, WM_MOUSEMOVE, 0, MAKELPARAM(missingX, missingY));
			::SendMessageW(tree.m_hWnd, WM_TIMER, 0x53435001, 0);
		}
		const bool previewFallback = missingRowVisible && tree.ScriptPreviewVisible() &&
			tree.ScriptPreviewText() == FbeLoadRuntimeStringByKey(L"fbe.script_card.preview_empty", L"No description is available yet.") &&
			tree.ScriptPreviewWindow() == previewWindow;
		const bool fallbackVisible = tree.ScriptPreviewVisible();
		const bool fallbackWindow = tree.ScriptPreviewWindow() == previewWindow;
		const bool fallbackText = tree.ScriptPreviewText() == FbeLoadRuntimeStringByKey(L"fbe.script_card.preview_empty", L"No description is available yet.");
		::SendMessageW(tree.m_hWnd, WM_VSCROLL, SB_LINEDOWN, 0);
		const bool previewScrollHidden = !tree.ScriptPreviewVisible();
		const CString standardPath = runtimePath + L"\\Scripts\\21_Поиск и замена\\36_Стандартизация символов.js";
		const ScriptCards::Card standardCard = ScriptCards::LoadFile(standardPath);
		ScriptDescriptor standard = {};
		standard.name = L"Стандартизация символов";
		standard.path = standardPath;
		standard.relativePath = L"21_Поиск и замена/36_Стандартизация символов.js";
		standard.uid = L"standard-card-runtime";
		const bool standardOpened = m_script_card_window.ShowScript(m_hWnd, standard, runtimePath,
			[&commentRunCount](const CString&) { ++commentRunCount; }) && awaitCard();
		const bool standardValues = standardOpened && !standardCard.settingRows.empty() &&
			standardCard.settingRows.front().title == L"Вид апострофа" &&
			standardCard.settingRows.front().value == L"1" &&
			standardCard.settingRows.front().defaultValue && standardCard.settingRows.front().sharedSetting &&
			m_script_card_window.BodyText().Find(L"Значение по умолчанию: 1") >= 0 &&
			m_script_card_window.BodyText().Find(L"+extracting(") < 0 &&
			m_script_card_window.BodyText().Find(L"N100(") < 0;
		wchar_t formattedCategory[512] = {};
		::GetWindowTextW(m_script_card_window.GetDlgItem(IDC_SCRIPT_CARD_HEADER), formattedCategory, _countof(formattedCategory));
		const bool standardCategory = CString(formattedCategory).Find(L"Поиск и замена") >= 0 &&
			CString(formattedCategory).Find(L"21_") < 0;
		bool cleaningCategory = true;
		bool cleaningValues = true;
		for(const wchar_t* filename : { L"01_Генеральная уборка.js", L"02_Генеральная уборка (версия Александра Ка).js" })
		{
			const CString path = runtimePath + L"\\Scripts\\06_Чистка\\" + filename;
			const ScriptCards::Card parsed = ScriptCards::LoadFile(path);
			ScriptDescriptor cleaning = {};
			cleaning.name = L"Генеральная уборка";
			cleaning.path = path;
			cleaning.relativePath = CString(L"06_Чистка/") + filename;
			cleaning.uid = filename;
			const bool shown = m_script_card_window.ShowScript(m_hWnd, cleaning, runtimePath,
				[&commentRunCount](const CString&) { ++commentRunCount; }) && awaitCard();
			::GetWindowTextW(m_script_card_window.GetDlgItem(IDC_SCRIPT_CARD_HEADER), formattedCategory, _countof(formattedCategory));
			cleaningCategory = cleaningCategory && CString(formattedCategory).Find(L"Чистка") >= 0 &&
				CString(formattedCategory).Find(L"06_") < 0;
			cleaningValues = cleaningValues && shown && !parsed.settingRows.empty() &&
				((wcscmp(filename, L"01_Генеральная уборка.js") == 0 &&
					parsed.settingRows.front().valueKind == ScriptCards::Setting::ValueKind::Boolean &&
					m_script_card_window.BodyText().Find(L"Значение в исходном коде: Да") >= 0) ||
					(wcscmp(filename, L"01_Генеральная уборка.js") != 0 &&
					parsed.settingRows.front().sharedSetting && parsed.settingRows.front().defaultValue &&
					m_script_card_window.BodyText().Find(L"Значение по умолчанию: 0") >= 0));
			if(shown && wcscmp(filename, L"01_Генеральная уборка.js") == 0)
			{
				::SendMessageW(m_script_card_window.ViewportWindow(), WM_VSCROLL, SB_BOTTOM, 0);
				cleaningValues = cleaningValues && captureWindow(m_script_card_window.m_hWnd, L"cleaning-card-settings.bmp");
			}
		}
		for(const wchar_t* filename : { L"01_Генеральная уборка.js", L"09_Генеральная уборка_(ИНОСТРАНКА).js" })
		{
			const CString path = runtimePath + L"\\Scripts\\06_Чистка\\" + filename;
			const ScriptCards::Card parsed = ScriptCards::LoadFile(path);
			const wchar_t* expectedVersion = wcscmp(filename, L"01_Генеральная уборка.js") == 0 ? L"2.10" : L"2.11";
			ScriptDescriptor cleaning = {};
			cleaning.name = L"Генеральная уборка";
			cleaning.path = path;
			cleaning.relativePath = CString(L"06_Чистка/") + filename;
			cleaning.uid = filename;
			const bool shown = m_script_card_window.ShowScript(m_hWnd, cleaning, runtimePath,
				[&commentRunCount](const CString&) { ++commentRunCount; }) && awaitCard();
			wchar_t cleaningHeader[1024] = {};
			::GetWindowTextW(m_script_card_window.GetDlgItem(IDC_SCRIPT_CARD_HEADER), cleaningHeader, _countof(cleaningHeader));
			cleaningValues = cleaningValues && shown && parsed.state == ScriptCards::State::Current &&
				parsed.version == expectedVersion && !parsed.changelog.empty() &&
				CString(cleaningHeader).Find(expectedVersion) >= 0 && m_script_card_window.BodyText().Find(L"правило №67") >= 0;
		}
		ScriptDescriptor longCard = {};
		longCard.name = L"Проверить правильность нумерации заголовков";
		longCard.relativePath = L"13_Заголовки, подзаголовки, пустые строки/615_Проверить правильность нумерации заголовков.js";
		longCard.path = runtimePath + L"\\Scripts\\" + longCard.relativePath;
		longCard.uid = L"long-heading-card";
		const bool longCardOpened = m_script_card_window.ShowScript(m_hWnd, longCard, runtimePath,
			[&commentRunCount](const CString&) { ++commentRunCount; }) && awaitCard();
		const ScriptCards::Card longParsed = ScriptCards::LoadFile(longCard.path);
		if (longCardOpened) ::SendMessageW(m_script_card_window.ViewportWindow(), WM_VSCROLL, SB_BOTTOM, 0);
		const bool longCardCanScroll = m_script_card_window.CanScroll();
		const bool longSettingsFit = longCardOpened && longCardCanScroll && m_script_card_window.SettingsLastLineFits();
		ScriptDescriptor symbols = {};
		symbols.name = L"Спецсимволы";
		symbols.path = runtimePath + L"\\Scripts\\07_Символы\\01_Спецсимволы.js";
		symbols.relativePath = L"07_Символы/01_Спецсимволы.js";
		symbols.uid = L"symbols-category-runtime";
		const bool symbolsOpened = m_script_card_window.ShowScript(m_hWnd, symbols, runtimePath,
			[&commentRunCount](const CString&) { ++commentRunCount; }) && awaitCard();
		::GetWindowTextW(m_script_card_window.GetDlgItem(IDC_SCRIPT_CARD_HEADER), formattedCategory, _countof(formattedCategory));
		const bool categoryFormatted = standardCategory && cleaningCategory && symbolsOpened &&
			CString(formattedCategory).Find(L"Символы") >= 0 && CString(formattedCategory).Find(L"07_") < 0;
		// Metadata-only variants keep the executable hash and exercise rendering
		// without executing any bundled script.
		std::string semanticSource = cardSource;
		const size_t authorsBegin = semanticSource.find("\"authors\":[");
		const size_t authorsEnd = semanticSource.find("],", authorsBegin) + 2;
		semanticSource.replace(authorsBegin, authorsEnd - authorsBegin,
			"\"authors\":[{\"name\":\"Helper\",\"role\":\"modifier\"},{\"name\":\"Helper\",\"role\":\"contributor\"},{\"role\":\"unknown\"}],");
		auto showSemantic = [&](const std::string& source) {
			return WritePortableStateTestText(cardPath, source.c_str()) &&
				m_script_card_window.ShowScript(m_hWnd, script, resourceRoot,
					[&runCount](const CString&) { ++runCount; }) && awaitCard();
		};
		const bool unknownShown = showSemantic(semanticSource) &&
			m_script_card_window.HeaderRightText().Find(L"Автор не установлен") >= 0 &&
			m_script_card_window.HeaderRightText().Find(L"Helper") == m_script_card_window.HeaderRightText().ReverseFind(L'H') &&
			m_script_card_window.HeaderRightText().Find(L"Доработка, Участник разработки") >= 0 &&
			m_script_card_window.BodyText().Find(L"BeginUndoUnit") < 0;
		const size_t undoBegin = semanticSource.find("\"undo\":{");
		const size_t undoEnd = semanticSource.find("},", undoBegin) + 2;
		semanticSource.replace(undoBegin, undoEnd - undoBegin,
			"\"undo\":{\"status\":\"explicit_calls_found\",\"description\":\"\"},");
		const size_t modifiesAt = semanticSource.find("\"modifiesDocument\":false");
		semanticSource.replace(modifiesAt, std::string("\"modifiesDocument\":false").size(), "\"modifiesDocument\":true");
		const bool unverifiedHidden = showSemantic(semanticSource) &&
			m_script_card_window.BodyText().Find(L"Отмена изменений") < 0 &&
			m_script_card_window.BodyText().Find(L"explicit_calls_found") < 0;
		const size_t statusAt = semanticSource.find("explicit_calls_found");
		semanticSource.replace(statusAt, std::string("explicit_calls_found").size(), "verified_single_action");
		const bool verifiedShown = showSemantic(semanticSource) &&
			m_script_card_window.BodyText().Find(L"Изменения можно отменить одним действием (Ctrl+Z)") >= 0;
		const bool metadataSemantics = unknownShown && unverifiedHidden && verifiedShown;
		const bool passed = metadataSemantics && openedMissing && missingFallback && reused && rendered && structured && responsive && optionalRendered &&
			characteristicLayout && characteristicDpiMatrix && standardValues && cleaningValues && longSettingsFit && categoryFormatted &&
			hashesHidden && originHidden && originStates && technicalAbsent && windowIcons && boldHeading &&
			copiedDetails && categoryShown && previewDelayed && previewShown && previewReusable && previewBridge &&
			previewBridgeTimer && previewBridgeExit && previewPointerLink && previewPointerExit && previewPointerCrossing && previewDeactivated &&
			previewCrossing && previewSwitch && previewSurface && previewLink &&
			previewFallback && previewScrollHidden && uidUpdated &&
			changedWarning && buttons && infoOpened && infoSelectionMatched && infoDoubleClickSafe && contextOpened && multiCardDisabled &&
			cardScreenshot && treeScreenshot && darkCardScreenshot && darkTreeScreenshot &&
			commentContent && commentNarrow && commentSettings && commentDark &&
			commentWarning && commentTooltip && commentWide && commentChangedDark &&
			infoUidMatched && infoRunCount == 0 && commentRunCount == 0 &&
			(clipboardSkipped || (commentCopyValid && commentFilesUnchanged));
		CStringA report;
		report.Format("phase=script-card-dialog\nmissing=%d\nreused=%d\nrendered=%d\nstructured=%d\nresponsive=%d\noptional=%d\nhashes-hidden=%d\norigin-hidden=%d\norigin-states-hidden=%d\ntechnical-absent=%d\nwindow-icons=%d\nbold-heading=%d\ncopied-details=%d\ncategory=%d\npreview-delayed=%d\npreview-shown=%d\npreview-reusable=%d\npreview-bridge=%d\npreview-crossing=%d\npreview-switch=%d\npreview-surface=%d\npreview-link=%d\npreview-fallback=%d\nmissing-row=%d\nfallback-visible=%d\nfallback-window=%d\nfallback-text=%d\npreview-scroll-hidden=%d\nuid=%d\nchanged-warning=%d\nbuttons=%d\ninfo-click=%d\ninfo-double-click-safe=%d\ncontext-opens=%d\nmulti-card-disabled=%d\ncomment-content=%d\ncomment-narrow=%d\ncomment-settings=%d\ncomment-dark=%d\ncomment-warning=%d\ncomment-tooltip=%d\ncomment-wide=%d\ncomment-changed-dark=%d\ninfo-initialized=%d\ninfo-item=%d\ninfo-row=%d\ninfo-nodes=%u\ninfo-uid=%d\ninfo-selection=%d\nrun-count=%d\nresult=%s\n",
			missingFallback, reused, rendered, structured, responsive, optionalRendered, hashesHidden, originHidden, originStates, technicalAbsent, windowIcons, boldHeading,
			copiedDetails, categoryShown, previewDelayed, previewShown,
			previewReusable, previewBridge, previewCrossing, previewSwitch, previewSurface, previewLink, previewFallback, missingRowVisible, fallbackVisible, fallbackWindow, fallbackText,
			previewScrollHidden, uidUpdated, changedWarning, buttons, infoOpened,
			infoDoubleClickSafe, contextOpened, multiCardDisabled,
			commentContent, commentNarrow, commentSettings, commentDark, commentWarning, commentTooltip, commentWide, commentChangedDark,
			initialized, infoItem != NULL, rowVisible, static_cast<unsigned>(tree.ScriptTreeNodeCount()),
			infoUidMatched,
			infoSelectionMatched, infoRunCount,
			passed ? "pass" : "fail");
		report.AppendFormat("characteristic-layout=%d\ncharacteristic-dpi-matrix=%d\ncharacteristic-wide=%d\ncharacteristic-paired=%d\ncharacteristic-narrow=%d\nstandard-values=%d\ncleaning-values=%d\n",
			characteristicLayout, characteristicDpiMatrix, wideCharacteristics, pairedCharacteristics, narrowCharacteristics,
			standardValues, cleaningValues);
		report += characteristicDpiDetails;
		report.AppendFormat("thumb-position=%d\nthumb-hit-test=%d\n", thumbPosition, thumbHitTest);
		report.AppendFormat("clipboard-skipped=%d\nclipboard-captured=%d\nclipboard-restored=%d\nclipboard-copy-sequence=%lu\nclipboard-read-sequence=%lu\n",
			clipboardSkipped, clipboardCaptured, clipboardRestored, static_cast<unsigned long>(copySequence), static_cast<unsigned long>(afterReadSequence));
		report.AppendFormat("copy-command-executed=%d\nclipboard-restore-attempted=%d\nclipboard-restore-error=%lu\n",
			copyCommandExecuted, clipboardRestoreAttempted, static_cast<unsigned long>(clipboardRestoreError));
		report.AppendFormat("external-copy-valid=%d\nexternal-copy-files-unchanged=%d\nexternal-copy-restored=%d\n",
			commentCopyValid, commentFilesUnchanged, commentCopyRestored);
		report.AppendFormat("long-settings-fit=%d\n", longSettingsFit);
		report.AppendFormat("long-card-state=%d\nlong-card-opened=%d\nlong-card-scroll=%d\nlong-card-settings=%u\nlong-card-error=%s\n",
			static_cast<int>(longParsed.state), longCardOpened, longCardCanScroll, static_cast<unsigned>(longParsed.settingRows.size()),
			static_cast<LPCSTR>(CStringA(CW2A(longParsed.error, CP_UTF8))));
		report.AppendFormat("category-formatted=%d\nmetadata-semantics=%d\nunknown-author=%d\nunverified-undo-hidden=%d\nverified-undo=%d\n", categoryFormatted, metadataSemantics, unknownShown, unverifiedHidden, verifiedShown);
		report.AppendFormat("preview-bridge-timer=%d\npreview-bridge-exit=%d\npreview-pointer-link=%d\npreview-pointer-exit=%d\npreview-pointer-crossing=%d\npreview-deactivated=%d\n",
			previewBridgeTimer, previewBridgeExit, previewPointerLink, previewPointerExit, previewPointerCrossing, previewDeactivated);
		report.AppendFormat("preview-cursor-placed=%d\npreview-bridge-cursor=%d,%d\npreview-bridge-point=%d,%d\npreview-bridge-current=%d\n",
			cursorPlaced, bridgeCursor.x, bridgeCursor.y, bridgePoint.x, bridgePoint.y, tree.ScriptPreviewTransitionContains(bridgeCursor));
		WritePortableStateTestText(reportPath, report);
		PostMessage(WM_CLOSE);
		return;
	}
	if(scriptCatalogRefreshRuntime)
	{
		_Settings.SetScriptsFolder(scriptsDirectory, true);
		_Settings.SetDocumentTreeScripts(true, true);
		const bool initialized = InitializeScripts();
		auto findScript = [this](LPCWSTR relativePath) -> const ScriptDescriptor* {
			for(int index = 0; index < m_scripts.Menu().Count(); ++index)
				if(!m_scripts.Menu().Item(index).isFolder && m_scripts.Menu().Item(index).relativePath.CompareNoCase(relativePath) == 0) return &m_scripts.Menu().Item(index);
			return NULL;
		};
		const ScriptDescriptor* rootBefore = initialized ? findScript(L"root.js") : NULL;
		const CString rootUid = rootBefore == NULL ? CString() : rootBefore->uid;
		const CString folderA = scriptsDirectory + L"FolderA";
		const CString renamedFolder = scriptsDirectory + L"RenamedFolder";
		const bool changedContents = WritePortableStateTestText(scriptsDirectory + L"Root.js", "function Run(){document.title='catalog-v2';}\n");
		const bool added = WritePortableStateTestText(scriptsDirectory + L"Added.js", "function Run(){}\n");
		const bool kept = WritePortableStateTestText(folderA + L"\\Keep.js", "function Run(){}\n");
		const bool iconChanged = ::CopyFile(scriptsDirectory + L"Root.ico", scriptsDirectory + L"Added.ico", FALSE) != FALSE;
		const bool childRemoved = ::DeleteFile(folderA + L"\\Child.js") != FALSE;
		::DeleteFile(folderA + L"\\Child.bmp");
		const bool folderRenamed = ::MoveFile(folderA, renamedFolder) != FALSE;
		BOOL handled = FALSE;
		OnToolsRefreshScripts(0, ID_TOOLS_REFRESH_SCRIPTS, NULL, handled);
		const ScriptDescriptor* rootAfter = findScript(L"root.js");
		const ScriptDescriptor* addedAfter = findScript(L"added.js");
		const ScriptDescriptor* movedAfter = findScript(L"renamedfolder/folderb/deep.js");
		const ScriptDescriptor* keptAfter = findScript(L"renamedfolder/keep.js");
		const bool removed = findScript(L"foldera/child.js") == NULL && findScript(L"foldera/folderb/deep.js") == NULL;
		bool addedVisual = false;
		for(int index = 0; index < m_scripts.Menu().Count(); ++index)
			if(addedAfter != NULL && &m_scripts.Menu().Item(index) == addedAfter)
				addedVisual = m_scripts.Menu().VisualAt(index).icon != NULL || m_scripts.Menu().VisualAt(index).bitmap != NULL;
		CTreeView& tree = m_document_tree.m_tree.m_tree;
		if(!tree.IsScriptMode()) m_document_tree.m_tree.ToggleScriptMode();
		const bool treeUpdated = tree.IsScriptMode() && tree.FindScriptTreeItem(L"renamedfolder/keep.js") != NULL && tree.FindScriptTreeItem(L"foldera/child.js") == NULL;
		const bool retainedUid = rootBefore != NULL && rootAfter != NULL && rootAfter->uid == rootUid;
		const bool documentAlive = m_doc != NULL;
		const bool passed = initialized && changedContents && added && kept && iconChanged && childRemoved && folderRenamed && rootAfter != NULL && addedAfter != NULL && movedAfter != NULL && keptAfter != NULL && removed && addedVisual && treeUpdated && retainedUid && documentAlive;
		CStringA report; report.Format("phase=script-catalog-refresh\ncontents=%d\nadded=%d\nremoved=%d\nrenamed=%d\nicon=%d\nroot-before=%d\nroot-after=%d\nroot-uid-length=%d\nroot-after-uid-length=%d\nuid=%d\ntree=%d\ndocument=%d\nresult=%s\n", changedContents, addedAfter != NULL, removed, movedAfter != NULL && keptAfter != NULL, addedVisual, rootBefore != NULL, rootAfter != NULL, rootUid.GetLength(), rootAfter == NULL ? 0 : rootAfter->uid.GetLength(), retainedUid, treeUpdated, documentAlive, passed ? "pass" : "fail");
		WritePortableStateTestText(reportPath, report); PostMessage(WM_CLOSE); return;
	}
	if(scriptStartupValidationOn)
	{
		_Settings.SetScriptsFolder(scriptsDirectory, true);
		const bool initialized = InitializeScripts();
		const bool brokenFound = findValidationScript(L"broken.js") != nullptr;
		const bool missingRunFound = findValidationScript(L"missing-run.js") != nullptr;
		const bool controllerFound = findValidationScript(L"broken.batch.js") != nullptr;
		const bool passed = initialized && _Settings.CheckScriptsOnStartup() && !brokenFound && !missingRunFound && controllerFound;
		CStringA report;
		report.Format("phase=script-startup-validation-on\nvalidation-on=%d\nbroken-in-catalog=%d\nmissing-run-in-catalog=%d\ncontroller-in-catalog=%d\nresult=%s\n",
			_Settings.CheckScriptsOnStartup(), brokenFound, missingRunFound, controllerFound, passed ? "pass" : "fail");
		WritePortableStateTestText(reportPath, report); PostMessage(WM_CLOSE); return;
	}
	if(scriptStartupValidationOffWrite)
	{
		_Settings.SetCheckScriptsOnStartup(false, true);
		const bool saved = !_Settings.CheckScriptsOnStartup();
		CStringA report; report.Format("phase=script-startup-validation-off-write\nvalidation-off=%d\nresult=%s\n", saved, saved ? "pass" : "fail");
		WritePortableStateTestText(reportPath, report); PostMessage(WM_CLOSE); return;
	}
	if(scriptStartupValidationOffRead)
	{
		const ScriptDescriptor* broken = findValidationScript(L"broken.js");
		const bool missingRunFound = findValidationScript(L"missing-run.js") != nullptr;
		const bool controllerFound = findValidationScript(L"broken.batch.js") != nullptr;
		const bool ready = !_Settings.CheckScriptsOnStartup() && broken && missingRunFound && controllerFound;
		const bool interactiveRun = ready && m_doc != NULL && !FbeScriptDiagnostics::DialogsSuppressed();
		if(interactiveRun) m_doc->RunScript(broken->path);
		CStringA report;
		report.Format("phase=script-startup-validation-off-read\nvalidation-off=%d\nbroken-in-catalog=%d\nmissing-run-in-catalog=%d\ncontroller-in-catalog=%d\ninteractive-run=%d\ndialogs-suppressed=%d\nresult=%s\n",
			!_Settings.CheckScriptsOnStartup(), broken != nullptr, missingRunFound, controllerFound,
			interactiveRun, FbeScriptDiagnostics::DialogsSuppressed(), interactiveRun ? "pass" : "fail");
		WritePortableStateTestText(reportPath, report); PostMessage(WM_CLOSE); return;
	}
	if(scriptToolbarRuntimeSize)
	{
		const int initialIconSize = _Settings.GetScriptIconSize();
		::CreateDirectory(scriptsDirectory, NULL);
		_Settings.SetScriptsFolder(scriptsDirectory, true);
		const bool fixtureWritten = WritePortableStateTestText(scriptsDirectory + L"RuntimeSize.js", "function Run() { document.title = 'Icon size command passed'; }\n");
		const CString fixtureIcon = scriptsDirectory + L"RuntimeSize.ico";
		const CString bundledIcon = U::GetProgDir() + L"Scripts\\06_\u0427\u0438\u0441\u0442\u043a\u0430.ico";
		const bool fixtureIconCopied = ::CopyFileW(bundledIcon, fixtureIcon, FALSE) != FALSE;
		const bool dualScriptWritten = WritePortableStateTestText(scriptsDirectory + L"DualSidecar.js", "function Run() {}\n");
		const bool dualIconCopied = ::CopyFileW(bundledIcon, scriptsDirectory + L"DualSidecar.ico", FALSE) != FALSE;
		bool dualBitmapWritten = false;
		{
			const CString path = scriptsDirectory + L"DualSidecar.bmp";
			HANDLE file = ::CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
			if(file != INVALID_HANDLE_VALUE) {
				BITMAPFILEHEADER header = {}; BITMAPINFOHEADER info = {}; BYTE pixels[16 * 16 * 3] = {};
				header.bfType = 0x4d42; header.bfOffBits = sizeof(header) + sizeof(info); header.bfSize = header.bfOffBits + sizeof(pixels);
				info.biSize = sizeof(info); info.biWidth = 16; info.biHeight = 16; info.biPlanes = 1; info.biBitCount = 24; info.biCompression = BI_RGB; info.biSizeImage = sizeof(pixels);
				for(size_t index=0; index<sizeof(pixels); index+=3) pixels[index+1] = 200;
				DWORD written = 0;
				dualBitmapWritten = ::WriteFile(file,&header,sizeof(header),&written,NULL) && written == sizeof(header) &&
					::WriteFile(file,&info,sizeof(info),&written,NULL) && written == sizeof(info) &&
					::WriteFile(file,pixels,sizeof(pixels),&written,NULL) && written == sizeof(pixels);
				::CloseHandle(file);
			}
		}
		const bool bitmapOnlyScriptWritten = WritePortableStateTestText(scriptsDirectory + L"BitmapOnly.js", "function Run() {}\n");
		const bool bitmapOnlyCopied = dualBitmapWritten && ::CopyFileW(scriptsDirectory + L"DualSidecar.bmp", scriptsDirectory + L"BitmapOnly.bmp", FALSE) != FALSE;
		const bool rectScriptWritten = WritePortableStateTestText(scriptsDirectory + L"RectBitmap.js", "function Run() {}\n");
		bool rectBitmapWritten = false;
		{
			HANDLE file = ::CreateFileW(scriptsDirectory + L"RectBitmap.bmp", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
			if(file != INVALID_HANDLE_VALUE) {
				BITMAPFILEHEADER header = {}; BITMAPINFOHEADER info = {}; BYTE pixels[16 * 12 * 3] = {};
				header.bfType = 0x4d42; header.bfOffBits = sizeof(header) + sizeof(info); header.bfSize = header.bfOffBits + sizeof(pixels);
				info.biSize = sizeof(info); info.biWidth = 16; info.biHeight = 12; info.biPlanes = 1; info.biBitCount = 24; info.biCompression = BI_RGB; info.biSizeImage = sizeof(pixels);
				for(size_t index=0; index<sizeof(pixels); index+=3) pixels[index+1] = 200;
				DWORD written = 0;
				rectBitmapWritten = ::WriteFile(file,&header,sizeof(header),&written,NULL) && written == sizeof(header) &&
					::WriteFile(file,&info,sizeof(info),&written,NULL) && written == sizeof(info) &&
					::WriteFile(file,pixels,sizeof(pixels),&written,NULL) && written == sizeof(pixels);
				::CloseHandle(file);
			}
		}
		const CString iconFolder = scriptsDirectory + L"IconFolder\\";
		const bool alphaScriptWritten = WritePortableStateTestText(scriptsDirectory + L"AlphaRect.js", "function Run() {}\n");
		bool alphaBitmapWritten = false;
		{
			HANDLE file = ::CreateFileW(scriptsDirectory + L"AlphaRect.bmp", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
			if(file != INVALID_HANDLE_VALUE) {
				BITMAPFILEHEADER header = {}; BITMAPINFOHEADER info = {}; DWORD pixels[16 * 12] = {};
				header.bfType = 0x4d42; header.bfOffBits = sizeof(header) + sizeof(info); header.bfSize = header.bfOffBits + sizeof(pixels);
				info.biSize = sizeof(info); info.biWidth = 16; info.biHeight = 12; info.biPlanes = 1; info.biBitCount = 32; info.biCompression = BI_RGB; info.biSizeImage = sizeof(pixels);
				for(DWORD& pixel : pixels) pixel = 0x8000c800u;
				DWORD written = 0;
				alphaBitmapWritten = ::WriteFile(file,&header,sizeof(header),&written,NULL) && written == sizeof(header) &&
					::WriteFile(file,&info,sizeof(info),&written,NULL) && written == sizeof(info) &&
					::WriteFile(file,pixels,sizeof(pixels),&written,NULL) && written == sizeof(pixels);
				::CloseHandle(file);
			}
		}
		const bool largeRectScriptWritten = WritePortableStateTestText(scriptsDirectory + L"LargeRect.js", "function Run() {}\n");
		bool largeRectWritten = false;
		{
			HANDLE file = ::CreateFileW(scriptsDirectory + L"LargeRect.bmp", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
			if(file != INVALID_HANDLE_VALUE) {
				BITMAPFILEHEADER header = {}; BITMAPINFOHEADER info = {}; BYTE pixels[32 * 24 * 3] = {};
				header.bfType = 0x4d42; header.bfOffBits = sizeof(header) + sizeof(info); header.bfSize = header.bfOffBits + sizeof(pixels);
				info.biSize = sizeof(info); info.biWidth = 32; info.biHeight = 24; info.biPlanes = 1; info.biBitCount = 24; info.biCompression = BI_RGB; info.biSizeImage = sizeof(pixels);
				for(size_t index=0; index<sizeof(pixels); index+=3) pixels[index+1] = 200;
				DWORD written = 0;
				largeRectWritten = ::WriteFile(file,&header,sizeof(header),&written,NULL) && written == sizeof(header) &&
					::WriteFile(file,&info,sizeof(info),&written,NULL) && written == sizeof(info) &&
					::WriteFile(file,pixels,sizeof(pixels),&written,NULL) && written == sizeof(pixels);
				::CloseHandle(file);
			}
		}
		::CreateDirectory(iconFolder, NULL);
		const bool nestedFixtureWritten = WritePortableStateTestText(iconFolder + L"Nested.js", "function Run() {}\n");
		if(!fixtureWritten || !fixtureIconCopied || !dualScriptWritten || !dualIconCopied || !dualBitmapWritten || !bitmapOnlyScriptWritten || !bitmapOnlyCopied || !rectScriptWritten || !rectBitmapWritten || !largeRectScriptWritten || !largeRectWritten || !alphaScriptWritten || !alphaBitmapWritten || !nestedFixtureWritten || !InitializeScripts()) { WritePortableStateTestText(reportPath, "phase=script-toolbar-runtime-size\nreason=initial-reload\nresult=fail\n"); PostMessage(WM_CLOSE); return; }
		CString scriptUid; UINT scriptCommand = 0, dualCommand = 0, bitmapOnlyCommand = 0, rectCommand = 0, largeRectCommand = 0, alphaCommand = 0;
		for(int index = 0; index < m_scripts.Menu().Count(); ++index)
		{
			if(m_scripts.Menu().Item(index).relativePath.CompareNoCase(L"RuntimeSize.js") == 0)
			{ scriptUid = m_scripts.Menu().Item(index).uid; scriptCommand = ID_SCRIPT_BASE + m_scripts.Menu().Item(index).commandId; }
			if(m_scripts.Menu().Item(index).relativePath.CompareNoCase(L"DualSidecar.js") == 0)
				dualCommand = ID_SCRIPT_BASE + m_scripts.Menu().Item(index).commandId;
			if(m_scripts.Menu().Item(index).relativePath.CompareNoCase(L"BitmapOnly.js") == 0)
				bitmapOnlyCommand = ID_SCRIPT_BASE + m_scripts.Menu().Item(index).commandId;
			if(m_scripts.Menu().Item(index).relativePath.CompareNoCase(L"RectBitmap.js") == 0)
				rectCommand = ID_SCRIPT_BASE + m_scripts.Menu().Item(index).commandId;
			if(m_scripts.Menu().Item(index).relativePath.CompareNoCase(L"LargeRect.js") == 0)
				largeRectCommand = ID_SCRIPT_BASE + m_scripts.Menu().Item(index).commandId;
			if(m_scripts.Menu().Item(index).relativePath.CompareNoCase(L"AlphaRect.js") == 0)
				alphaCommand = ID_SCRIPT_BASE + m_scripts.Menu().Item(index).commandId;
		}
		std::vector<ScriptToolbarDefinition> previous = currentDefinitions(), definitions = previous;
		for(int index = 1; index <= 8; ++index) { ScriptToolbarDefinition item; item.id.Format(L"runtime-size-%d", index); item.name.Format(L"Runtime size %d", index); item.visible = true; if(index == 1 && !scriptUid.IsEmpty()) { PortableToolbarItem button = {}; button.scriptUid = scriptUid; item.items.push_back(button); } definitions.push_back(item); }
		RECT stockRect = {}; ::GetWindowRect(m_ScriptsToolbar, &stockRect);
		const int stockHeight = stockRect.bottom - stockRect.top;
		auto oneRow = [&]() {
			int matching = 0;
			for(size_t index = 0; index < m_scriptToolbars.Items().size(); ++index) {
				const ScriptToolbarRuntime& runtime = m_scriptToolbars.Items()[index]; if(runtime.definition.id.Left(13) != L"runtime-size-") continue;
				const int band = m_rebar.IdToIndex(runtime.rebarBandId); RECT toolbarRect = {}, bandRect = {};
				if(runtime.window != NULL && band >= 0 && ::GetWindowRect(runtime.window, &toolbarRect) && m_rebar.GetRect(band, &bandRect) &&
					abs(toolbarRect.bottom - toolbarRect.top - stockHeight) <= ::GetSystemMetrics(SM_CYEDGE) * 2 && abs(bandRect.bottom - bandRect.top - stockHeight) <= ::GetSystemMetrics(SM_CYEDGE) * 2) ++matching;
			}
			return stockHeight > 0 && matching == 8;
		};
		const bool created = ApplyScriptToolbarDefinitions(previous, definitions) && oneRow();
		std::vector<ScriptToolbarDefinition> current = currentDefinitions();
		for(size_t index = 0; index < current.size(); ++index) if(current[index].id == L"runtime-size-1") { PortableToolbarItem item = {}; item.scriptUid = L"runtime-size-missing-uid"; current[index].items.push_back(item); break; }
		const bool added = created && ApplyScriptToolbarDefinitions(definitions, current) && oneRow();
		auto runtimeBandId = [&](const CString& id) { ScriptToolbarRuntime* runtime = m_scriptToolbars.Find(id); return runtime == NULL ? 0U : runtime->rebarBandId; };
		auto duplicateBandIds = [&]() {
			std::vector<UINT> ids;
			int duplicates = 0;
			for(int band = 0; band < static_cast<int>(m_rebar.GetBandCount()); ++band) {
				REBARBANDINFO info = {}; info.cbSize = sizeof(info); info.fMask = RBBIM_ID;
				if(!m_rebar.GetBandInfo(band, &info)) continue;
				for(size_t index = 0; index < ids.size(); ++index) if(ids[index] == info.wID) { ++duplicates; break; }
				ids.push_back(info.wID);
			}
			return duplicates;
		};
		const UINT bandBefore = runtimeBandId(L"runtime-size-2");
		std::vector<ScriptToolbarDefinition> hidden = current;
		for(size_t index = 0; index < hidden.size(); ++index) if(hidden[index].id == L"runtime-size-2") { hidden[index].visible = false; break; }
		const bool hiddenOk = added && ApplyScriptToolbarDefinitions(current, hidden);
		const bool shown = hiddenOk && ApplyScriptToolbarDefinitions(hidden, current);
		const bool showOneRow = shown && oneRow();
		const UINT bandAfter = runtimeBandId(L"runtime-size-2");
		const int duplicateIds = duplicateBandIds();
		const bool restarted = showOneRow && duplicateIds == 0 && InitializeScripts() && oneRow();
		struct RejectScriptMetric {
			bool triggered = false;
			static LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR data) {
				auto& probe = *reinterpret_cast<RejectScriptMetric*>(data);
				if(message == TB_SETBITMAPSIZE && !probe.triggered) { probe.triggered = true; return FALSE; }
				return ::DefSubclassProc(window, message, wparam, lparam);
			}
		};
		bool multiRollback = false;
		bool multiRefusalSafe = true;
		ScriptToolbarRuntime* rejectRuntime = m_scriptToolbars.Find(L"runtime-size-1");
		if(restarted && rejectRuntime && ::IsWindow(rejectRuntime->window)) {
			const UINT dpi = UiMetrics::DpiForWindow(m_hWnd);
			struct ScriptSnapshot { HWND window; int width, height, count; LRESULT buttonSize; std::vector<TBBUTTON> buttons; };
			std::vector<ScriptSnapshot> before;
			auto snapshotToolbar = [&](HWND window, HIMAGELIST images) {
				ScriptSnapshot item{window, 0, 0, ::ImageList_GetImageCount(images), ::SendMessage(window, TB_GETBUTTONSIZE, 0, 0), {}};
				if(!::ImageList_GetIconSize(images, &item.width, &item.height)) return false;
				CToolBarCtrl toolbar = window;
				for(int index = 0; index < toolbar.GetButtonCount(); ++index) { TBBUTTON button = {}; if(!toolbar.GetButton(index, &button)) return false; item.buttons.push_back(button); }
				before.push_back(item); return true;
			};
			bool snapshotsValid = snapshotToolbar(m_ScriptsToolbar, m_scriptsToolbarImages);
			for(const auto& runtime : m_scriptToolbars.Items()) if(runtime.definition.id != L"scripts-main" && ::IsWindow(runtime.window))
				snapshotsValid = snapshotToolbar(runtime.window, runtime.images) && snapshotsValid;
			int oldMainWidth = 0, oldMainHeight = 0, oldCustomWidth = 0, oldCustomHeight = 0;
			const bool oldSizes = ::ImageList_GetIconSize(m_scriptsToolbarImages, &oldMainWidth, &oldMainHeight) &&
				::ImageList_GetIconSize(rejectRuntime->images, &oldCustomWidth, &oldCustomHeight);
			const LRESULT oldMainButtons = m_ScriptsToolbar.SendMessage(TB_GETBUTTONSIZE);
			const LRESULT oldCustomButtons = ::SendMessage(rejectRuntime->window, TB_GETBUTTONSIZE, 0, 0);
			RejectScriptMetric probe;
			const bool subclassed = ::SetWindowSubclass(rejectRuntime->window, RejectScriptMetric::Proc, 0x4d554c54, reinterpret_cast<DWORD_PTR>(&probe)) != FALSE;
			_Settings.SetScriptIconSize(32);
			const bool failed = subclassed && !UpdateScriptToolbarDpiMetrics(dpi);
			if(subclassed) ::RemoveWindowSubclass(rejectRuntime->window, RejectScriptMetric::Proc, 0x4d554c54);
			int mainWidth = 0, mainHeight = 0, customWidth = 0, customHeight = 0;
			multiRollback = failed && probe.triggered && oldSizes &&
				::ImageList_GetIconSize(m_scriptsToolbarImages, &mainWidth, &mainHeight) &&
				::ImageList_GetIconSize(rejectRuntime->images, &customWidth, &customHeight) &&
				mainWidth == oldMainWidth && mainHeight == oldMainHeight && customWidth == oldCustomWidth && customHeight == oldCustomHeight &&
				m_ScriptsToolbar.SendMessage(TB_GETBUTTONSIZE) == oldMainButtons &&
				::SendMessage(rejectRuntime->window, TB_GETBUTTONSIZE, 0, 0) == oldCustomButtons;
			multiRollback = snapshotsValid && before.size() >= 9 && multiRollback;
			for(const auto& item : before) {
				CToolBarCtrl toolbar = item.window;
				const HIMAGELIST images = toolbar.GetImageList();
				int width = 0, height = 0;
				multiRollback = images && ::ImageList_GetIconSize(images, &width, &height) && width == item.width && height == item.height &&
					::ImageList_GetImageCount(images) == item.count && toolbar.SendMessage(TB_GETBUTTONSIZE) == item.buttonSize &&
					toolbar.GetButtonCount() == static_cast<int>(item.buttons.size()) && multiRollback;
				for(size_t index = 0; index < item.buttons.size(); ++index) {
					TBBUTTON button = {};
					multiRollback = toolbar.GetButton(static_cast<int>(index), &button) && button.idCommand == item.buttons[index].idCommand &&
						button.iBitmap == item.buttons[index].iBitmap && button.fsState == item.buttons[index].fsState && multiRollback;
				}
			}
			_Settings.SetScriptIconSize(initialIconSize);
			if(!UpdateScriptToolbarDpiMetrics(dpi)) multiRollback = false;
			struct RejectGroupRestore {
				int mode; bool assigned = false, triggered = false;
				static LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR data) {
					auto& probe = *reinterpret_cast<RejectGroupRestore*>(data);
					if(message == TB_SETIMAGELIST) {
						if(!probe.assigned && lparam) probe.assigned = true;
						else if(probe.assigned && !probe.triggered && ((probe.mode == 0 && !lparam) || (probe.mode == 1 && lparam))) {
							probe.triggered = true;
							return ::SendMessage(window, TB_GETIMAGELIST, 0, 0);
						}
					}
					return ::DefSubclassProc(window, message, wparam, lparam);
				}
			};
			for(int mode = 0; mode < 2; ++mode) {
				RejectScriptMetric failCustom;
				RejectGroupRestore failRestore{mode};
				const bool customHook = ::SetWindowSubclass(rejectRuntime->window, RejectScriptMetric::Proc, 0x4d554c54, reinterpret_cast<DWORD_PTR>(&failCustom)) != FALSE;
				const bool mainHook = ::SetWindowSubclass(m_ScriptsToolbar, RejectGroupRestore::Proc, 0x52455354, reinterpret_cast<DWORD_PTR>(&failRestore)) != FALSE;
				_Settings.SetScriptIconSize(32);
				const bool rejected = customHook && mainHook && !UpdateScriptToolbarDpiMetrics(dpi);
				if(customHook) ::RemoveWindowSubclass(rejectRuntime->window, RejectScriptMetric::Proc, 0x4d554c54);
				if(mainHook) ::RemoveWindowSubclass(m_ScriptsToolbar, RejectGroupRestore::Proc, 0x52455354);
				const HIMAGELIST bound = m_ScriptsToolbar.GetImageList();
				const bool safe = (!bound || (bound == m_scriptsToolbarImages && ::ImageList_GetImageCount(bound) >= 0)) &&
					::GetPropW(m_ScriptsToolbar, L"FBE.Toolbar.ImageRestoreFailed") != NULL;
				multiRefusalSafe = rejected && failCustom.triggered && failRestore.triggered && safe && multiRefusalSafe;
				if(!bound) m_ScriptsToolbar.SetImageList(m_scriptsToolbarImages);
				_Settings.SetScriptIconSize(initialIconSize);
				multiRefusalSafe = UpdateScriptToolbarDpiMetrics(dpi) &&
					!::GetPropW(m_ScriptsToolbar, L"FBE.Toolbar.ImageRestoreFailed") && multiRefusalSafe;
			}
		}
		CStringA matrixDetails;
		matrixDetails.AppendFormat("multi-toolbar-rollback=%d\n", multiRollback);
		matrixDetails.AppendFormat("multi-toolbar-restore-refusal=%d\n", multiRefusalSafe);
		auto greenBitmapAtNativeSize = [&](HIMAGELIST images, int imageIndex, int size, int sourceWidth, int sourceHeight) {
			bool matches = false; HDC screen = ::GetDC(NULL); HDC dc = screen ? ::CreateCompatibleDC(screen) : NULL;
			HBITMAP bitmap = screen ? ::CreateCompatibleBitmap(screen,size,size) : NULL;
			if(dc && bitmap && images && imageIndex >= 0 && imageIndex < ::ImageList_GetImageCount(images)) {
				HGDIOBJ oldBitmap = ::SelectObject(dc,bitmap); RECT cell = {0,0,size,size}; ::FillRect(dc,&cell,static_cast<HBRUSH>(::GetStockObject(BLACK_BRUSH)));
				matches = ::ImageList_Draw(images,imageIndex,dc,0,0,ILD_TRANSPARENT) != FALSE;
				const int offsetX = (size - sourceWidth) / 2, offsetY = (size - sourceHeight) / 2;
				for(int y=0; y<size; ++y) for(int x=0; x<size; ++x) {
					const bool inSource = x >= offsetX && x < offsetX + sourceWidth && y >= offsetY && y < offsetY + sourceHeight;
					if(::GetPixel(dc,x,y) != (inSource ? RGB(0,200,0) : RGB(0,0,0))) matches = false;
				}
				::SelectObject(dc,oldBitmap);
			}
			if(bitmap) ::DeleteObject(bitmap);
			if(dc) ::DeleteDC(dc);
			if(screen) ::ReleaseDC(NULL,screen);
			return matches;
		};
		auto alphaBitmapPixels = [&](HIMAGELIST images, int imageIndex, int size) {
			bool matches = images && imageIndex >= 0 && imageIndex < ::ImageList_GetImageCount(images);
			HDC screen = ::GetDC(NULL); HDC dc = screen ? ::CreateCompatibleDC(screen) : NULL;
			HBITMAP bitmap = screen ? ::CreateCompatibleBitmap(screen,size,size) : NULL;
			if(matches && dc && bitmap) {
				HGDIOBJ old = ::SelectObject(dc,bitmap); RECT cell = {0,0,size,size};
				for(int background : {32, 255}) {
					HBRUSH brush = ::CreateSolidBrush(RGB(background,background,background)); ::FillRect(dc,&cell,brush); ::DeleteObject(brush);
					if(!::ImageList_Draw(images,imageIndex,dc,0,0,ILD_TRANSPARENT)) matches = false;
					const COLORREF pixel = ::GetPixel(dc,size/2,size/2);
					const int expectedOther = (background * 127 + 127) / 255;
					const int expectedGreen = (200 * 128 + background * 127 + 127) / 255;
					matrixDetails.AppendFormat("alpha-detail=%d/%06lx/%06lx\n", background, pixel, ::GetPixel(dc,0,0));
					if(abs(static_cast<int>(GetRValue(pixel))-expectedOther)>2 || abs(static_cast<int>(GetGValue(pixel))-expectedGreen)>2 || abs(static_cast<int>(GetBValue(pixel))-expectedOther)>2 || ::GetPixel(dc,0,0) != RGB(background,background,background)) matches = false;
				}
				::SelectObject(dc,old);
			} else matches = false;
			if(bitmap) ::DeleteObject(bitmap); if(dc) ::DeleteDC(dc); if(screen) ::ReleaseDC(NULL,screen);
			return matches;
		};
		auto compareFixturePixels = [&](HIMAGELIST images, int imageIndex, int size) {
			bool matches = false;
			HICON reference = static_cast<HICON>(::LoadImageW(NULL, fixtureIcon, IMAGE_ICON, size, size, LR_LOADFROMFILE));
			HDC screen = ::GetDC(NULL); HDC actual = screen ? ::CreateCompatibleDC(screen) : NULL; HDC expectedDc = screen ? ::CreateCompatibleDC(screen) : NULL;
			HBITMAP actualBitmap = screen ? ::CreateCompatibleBitmap(screen, size, size) : NULL; HBITMAP expectedBitmap = screen ? ::CreateCompatibleBitmap(screen, size, size) : NULL;
			if(reference && actual && expectedDc && actualBitmap && expectedBitmap && images && imageIndex >= 0 && imageIndex < ::ImageList_GetImageCount(images)) {
				HGDIOBJ oldActual = ::SelectObject(actual, actualBitmap); HGDIOBJ oldExpected = ::SelectObject(expectedDc, expectedBitmap);
				RECT rect = {0, 0, size, size};
				matches = true;
				for(COLORREF background : {RGB(255,255,255), RGB(32,32,32)}) {
					HBRUSH brush = ::CreateSolidBrush(background); ::FillRect(actual, &rect, brush); ::FillRect(expectedDc, &rect, brush); ::DeleteObject(brush);
					if(!::ImageList_Draw(images, imageIndex, actual, 0, 0, ILD_TRANSPARENT) || !::DrawIconEx(expectedDc, 0, 0, reference, size, size, 0, NULL, DI_NORMAL)) matches = false;
					int mismatches = 0, maxError = 0, firstX = -1, firstY = -1; COLORREF firstActual = 0, firstExpected = 0;
					for(int y=0; y<size; ++y) for(int x=0; x<size; ++x) {
						const COLORREF observed = ::GetPixel(actual,x,y), original = ::GetPixel(expectedDc,x,y);
						maxError = (std::max)(maxError, (std::max)(abs(static_cast<int>(GetRValue(observed))-static_cast<int>(GetRValue(original))),
							(std::max)(abs(static_cast<int>(GetGValue(observed))-static_cast<int>(GetGValue(original))), abs(static_cast<int>(GetBValue(observed))-static_cast<int>(GetBValue(original))))));
						if(observed != original) { if(mismatches == 0) { firstX=x; firstY=y; firstActual=observed; firstExpected=original; } ++mismatches; }
					}
					// The two native composition paths can round a channel by one level.
					if(maxError > 1) matches = false;
					matrixDetails.AppendFormat("fixture-pixel-diff=%d/max:%d/%d,%d:%06lx/%06lx;background:%06lx\n", mismatches, maxError, firstX, firstY, firstActual, firstExpected, background);
				}
				::SelectObject(actual,oldActual); ::SelectObject(expectedDc,oldExpected);
			}
			if(actualBitmap) ::DeleteObject(actualBitmap);
			if(expectedBitmap) ::DeleteObject(expectedBitmap);
			if(actual) ::DeleteDC(actual);
			if(expectedDc) ::DeleteDC(expectedDc);
			if(screen) ::ReleaseDC(NULL,screen);
			if(reference) ::DestroyIcon(reference);
			return matches;
		};
		auto metrics = [&](HWND window, UINT dpi, bool requireVisibleScript) {
			if(!::IsWindow(window)) return false;
			const HIMAGELIST images = reinterpret_cast<HIMAGELIST>(::SendMessage(window, TB_GETIMAGELIST, 0, 0));
			int width = 0, height = 0; const int expected = UiMetrics::ScaleForDpi(_Settings.GetScriptIconSize(), dpi);
			const bool imageSizeRead = images != NULL && ::ImageList_GetIconSize(images, &width, &height) != FALSE;
			const LRESULT buttonSize = ::SendMessage(window, TB_GETBUTTONSIZE, 0, 0);
			RECT bounds = {}; ::GetWindowRect(window, &bounds);
			TBBUTTONS catalog; const bool available = GetAvailableButtons(window, catalog);
			bool scriptImage = false; int scriptImageIndex = -1;
			int dualImageIndex = -1, bitmapOnlyIndex = -1, rectIndex = -1, largeRectIndex = -1, alphaIndex = -1;
			for(int index = 0; available && index < catalog.GetSize(); ++index)
			{
				if(catalog[index].idCommand == static_cast<int>(scriptCommand))
				{ scriptImageIndex = catalog[index].iBitmap; scriptImage = scriptImageIndex >= m_scriptsToolbarBaseImageCount && scriptImageIndex < ::ImageList_GetImageCount(images); }
				if(catalog[index].idCommand == static_cast<int>(dualCommand)) dualImageIndex = catalog[index].iBitmap;
				if(catalog[index].idCommand == static_cast<int>(bitmapOnlyCommand)) bitmapOnlyIndex = catalog[index].iBitmap;
				if(catalog[index].idCommand == static_cast<int>(rectCommand)) rectIndex = catalog[index].iBitmap;
				if(catalog[index].idCommand == static_cast<int>(largeRectCommand)) largeRectIndex = catalog[index].iBitmap;
				if(catalog[index].idCommand == static_cast<int>(alphaCommand)) alphaIndex = catalog[index].iBitmap;
			}
			bool scriptPixelsMatch = true;
			bool dualBitmapPreferred = true;
			bool bitmapOnlyCorrect = true;
			bool rectBitmapCorrect = true;
			if(dpi == 96 && _Settings.GetScriptIconSize() == 16) {
				scriptPixelsMatch = scriptImage && compareFixturePixels(images, scriptImageIndex, 16);
				matrixDetails.AppendFormat("fixture-16px-pixels=%d\n", scriptPixelsMatch);
				dualBitmapPreferred = greenBitmapAtNativeSize(images,dualImageIndex,16,16,16);
				bitmapOnlyCorrect = greenBitmapAtNativeSize(images,bitmapOnlyIndex,16,16,16);
				rectBitmapCorrect = greenBitmapAtNativeSize(images,rectIndex,16,16,12);
				matrixDetails.AppendFormat("dual-bitmap-preferred=%d\n", dualBitmapPreferred);
				matrixDetails.AppendFormat("bitmap-only-16=%d\n", bitmapOnlyCorrect);
				matrixDetails.AppendFormat("rect-bitmap-16=%d\n", rectBitmapCorrect);
				matrixDetails.AppendFormat("large-rect-16=%d\n", greenBitmapAtNativeSize(images,largeRectIndex,16,16,12));
				matrixDetails.AppendFormat("alpha-rect-16=%d\n", alphaBitmapPixels(images,alphaIndex,16));
			}
			if(dpi == 120 && _Settings.GetScriptIconSize() == 16) {
				dualBitmapPreferred = compareFixturePixels(images, dualImageIndex, 20);
				bitmapOnlyCorrect = greenBitmapAtNativeSize(images,bitmapOnlyIndex,20,16,16);
				rectBitmapCorrect = greenBitmapAtNativeSize(images,rectIndex,20,16,12);
				matrixDetails.AppendFormat("dual-larger-ico-preferred=%d\n", dualBitmapPreferred);
				matrixDetails.AppendFormat("bitmap-only-20=%d\n", bitmapOnlyCorrect);
				matrixDetails.AppendFormat("rect-bitmap-20=%d\n", rectBitmapCorrect);
				matrixDetails.AppendFormat("large-rect-20=%d\n", greenBitmapAtNativeSize(images,largeRectIndex,20,20,15));
			}
			// Measure the painted glyph, not only the ImageList cell. The source
			// has transparent corners but its painted area must grow with DPI.
			HDC screen = ::GetDC(NULL);
			HDC memory = screen != NULL ? ::CreateCompatibleDC(screen) : NULL;
			HBITMAP bitmap = memory != NULL ? ::CreateCompatibleBitmap(screen, expected, expected) : NULL;
			bool graphicScaled = false;
			if(bitmap != NULL)
			{
				HGDIOBJ oldBitmap = ::SelectObject(memory, bitmap);
				RECT cell = { 0, 0, expected, expected };
				HBRUSH background = ::CreateSolidBrush(RGB(0, 0, 0));
				::FillRect(memory, &cell, background); ::DeleteObject(background);
				if(::ImageList_Draw(images, 0, memory, 0, 0, ILD_TRANSPARENT))
				{
					int left = expected, top = expected, right = -1, bottom = -1;
					for(int y = 0; y < expected; ++y) for(int x = 0; x < expected; ++x)
						if(::GetPixel(memory, x, y) != RGB(0, 0, 0))
						{ left = (std::min)(left, x); top = (std::min)(top, y); right = (std::max)(right, x); bottom = (std::max)(bottom, y); }
					graphicScaled = right - left + 1 >= expected * 3 / 4 && bottom - top + 1 >= expected * 3 / 4;
				}
				::SelectObject(memory, oldBitmap); ::DeleteObject(bitmap);
			}
			if(memory != NULL) ::DeleteDC(memory);
			if(screen != NULL) ::ReleaseDC(NULL, screen);
			const bool visibleScript = !requireVisibleScript || ::SendMessage(window, TB_COMMANDTOINDEX, scriptCommand, 0) >= 0;
			matrixDetails.AppendFormat("metric-%u=%dx%d,button:%dx%d,toolbar:%d,catalog:%d,script-image:%d,visible:%d,graphic:%d\n",
				dpi, width, height, LOWORD(buttonSize), HIWORD(buttonSize), bounds.bottom - bounds.top, available, scriptImage, visibleScript, graphicScaled);
			return imageSizeRead && width == expected && height == expected &&
				LOWORD(buttonSize) >= UiMetrics::ScaleForDpi(_Settings.GetScriptIconSize() + 7, dpi) && HIWORD(buttonSize) >= UiMetrics::ScaleForDpi(_Settings.GetScriptIconSize() + 7, dpi) &&
				bounds.bottom - bounds.top >= HIWORD(buttonSize) && scriptImage && visibleScript && graphicScaled && scriptPixelsMatch && dualBitmapPreferred && bitmapOnlyCorrect && rectBitmapCorrect;
		};
		const UINT dpis[] = { 96, 120, 144, 168, 192 };
		bool dpiMatrix = restarted && scriptCommand != 0 && !scriptUid.IsEmpty();
		HIMAGELIST previousMainImages = m_scriptsToolbarImages;
		std::vector<HIMAGELIST> previousCustomImages;
		for(size_t index = 0; index < m_scriptToolbars.Items().size(); ++index)
			previousCustomImages.push_back(m_scriptToolbars.Items()[index].images);
		for(int logicalSize : {16, 20, 24, 32}) {
		_Settings.SetScriptIconSize(logicalSize);
		for(UINT dpi : dpis)
		{
			const bool refreshed = UpdateScriptToolbarDpiMetrics(dpi);
			bool customMetrics = true, bandMetrics = true, mainBand = false;
			for(size_t index = 0; index < m_scriptToolbars.Items().size(); ++index)
			{
				const ScriptToolbarRuntime& runtime = m_scriptToolbars.Items()[index];
				if(runtime.definition.id.Left(13) != L"runtime-size-") continue;
				customMetrics = customMetrics && runtime.images != previousCustomImages[index] &&
					runtime.images == reinterpret_cast<HIMAGELIST>(::SendMessage(runtime.window, TB_GETIMAGELIST, 0, 0)) &&
					metrics(runtime.window, dpi, runtime.definition.id == L"runtime-size-1");
				previousCustomImages[index] = runtime.images;
				const int band = m_rebar.IdToIndex(runtime.rebarBandId); RECT toolbarRect = {}, bandRect = {};
				bandMetrics = bandMetrics && band >= 0 && ::GetWindowRect(runtime.window, &toolbarRect) && m_rebar.GetRect(band, &bandRect) &&
					abs((toolbarRect.bottom - toolbarRect.top) - (bandRect.bottom - bandRect.top)) <= ::GetSystemMetrics(SM_CYEDGE) * 2;
			}
			for(int band = 0; band < static_cast<int>(m_rebar.GetBandCount()); ++band)
			{
				REBARBANDINFO info = {}; info.cbSize = sizeof(info); info.fMask = RBBIM_CHILD;
				if(!m_rebar.GetBandInfo(band, &info) || info.hwndChild != m_ScriptsToolbar) continue;
				RECT toolbarRect = {}, bandRect = {};
				mainBand = ::GetWindowRect(m_ScriptsToolbar, &toolbarRect) && m_rebar.GetRect(band, &bandRect) &&
					abs((toolbarRect.bottom - toolbarRect.top) - (bandRect.bottom - bandRect.top)) <= ::GetSystemMetrics(SM_CYEDGE) * 2;
				break;
			}
			const bool mainImagesChanged = m_scriptsToolbarImages != previousMainImages;
			const bool mainMetrics = metrics(m_ScriptsToolbar, dpi, false);
			matrixDetails.AppendFormat("dpi-%u=refresh:%d,main-images:%d,main-metrics:%d,custom-metrics:%d,custom-bands:%d,main-band:%d\n",
				dpi, refreshed, mainImagesChanged, mainMetrics, customMetrics, bandMetrics, mainBand);
			dpiMatrix = dpiMatrix && refreshed && mainImagesChanged && mainMetrics && customMetrics && bandMetrics && mainBand;
			previousMainImages = m_scriptsToolbarImages;
		}
		}
		const bool restoredDpi = UpdateScriptToolbarDpiMetrics(UiMetrics::DpiForWindow(m_hWnd));
		CTreeView& iconTree = m_document_tree.m_tree.m_tree;
		_Settings.SetDocumentTreeScripts(true); iconTree.SetScriptMode(true); RefreshNavigationScriptTree();
		_Settings.SetScriptIconSize(16);
		iconTree.UpdateDpiMetrics(96);
		const HTREEITEM fixtureTreeItem = iconTree.FindScriptTreeItem(L"runtimesize.js");
		TVITEMW treeItem = {}; treeItem.mask = TVIF_IMAGE; treeItem.hItem = fixtureTreeItem;
		const bool fixtureTreePixels = fixtureTreeItem && ::SendMessageW(iconTree, TVM_GETITEMW, 0, reinterpret_cast<LPARAM>(&treeItem)) &&
			compareFixturePixels(iconTree.ScriptImageList(), treeItem.iImage, 16);
		matrixDetails.AppendFormat("tree-fixture-16px-pixels=%d\n", fixtureTreePixels);
		const HTREEITEM dualTreeItem = iconTree.FindScriptTreeItem(L"dualsidecar.js");
		TVITEMW dualTree = {}; dualTree.mask = TVIF_IMAGE; dualTree.hItem = dualTreeItem;
		bool treeBitmapPreferred = false;
		HDC treeScreen = ::GetDC(NULL); HDC treeDc = treeScreen ? ::CreateCompatibleDC(treeScreen) : NULL;
		HBITMAP treeBitmap = treeScreen ? ::CreateCompatibleBitmap(treeScreen,16,16) : NULL;
		if(dualTreeItem && ::SendMessageW(iconTree,TVM_GETITEMW,0,reinterpret_cast<LPARAM>(&dualTree)) && treeDc && treeBitmap) {
			HGDIOBJ previousBitmap = ::SelectObject(treeDc,treeBitmap); RECT cell = {0,0,16,16}; ::FillRect(treeDc,&cell,static_cast<HBRUSH>(::GetStockObject(BLACK_BRUSH)));
			treeBitmapPreferred = ::ImageList_Draw(iconTree.ScriptImageList(),dualTree.iImage,treeDc,0,0,ILD_TRANSPARENT) && ::GetPixel(treeDc,8,8) == RGB(0,200,0);
			::SelectObject(treeDc,previousBitmap);
		}
		if(treeBitmap) ::DeleteObject(treeBitmap);
		if(treeDc) ::DeleteDC(treeDc);
		if(treeScreen) ::ReleaseDC(NULL,treeScreen);
		const HTREEITEM bitmapOnlyTreeItem = iconTree.FindScriptTreeItem(L"bitmaponly.js");
		TVITEMW bitmapOnlyTree = {}; bitmapOnlyTree.mask = TVIF_IMAGE; bitmapOnlyTree.hItem = bitmapOnlyTreeItem;
		const bool treeBitmapOnly16 = bitmapOnlyTreeItem && ::SendMessageW(iconTree,TVM_GETITEMW,0,reinterpret_cast<LPARAM>(&bitmapOnlyTree)) &&
			greenBitmapAtNativeSize(iconTree.ScriptImageList(),bitmapOnlyTree.iImage,16,16,16);
		const HTREEITEM rectTreeItem = iconTree.FindScriptTreeItem(L"rectbitmap.js");
		TVITEMW rectTree = {}; rectTree.mask = TVIF_IMAGE; rectTree.hItem = rectTreeItem;
		const bool treeRect16 = rectTreeItem && ::SendMessageW(iconTree,TVM_GETITEMW,0,reinterpret_cast<LPARAM>(&rectTree)) &&
			greenBitmapAtNativeSize(iconTree.ScriptImageList(),rectTree.iImage,16,16,12);
		const HTREEITEM largeRectTreeItem = iconTree.FindScriptTreeItem(L"largerect.js");
		TVITEMW largeRectTree = {}; largeRectTree.mask = TVIF_IMAGE; largeRectTree.hItem = largeRectTreeItem;
		const bool treeLargeRect16 = largeRectTreeItem && ::SendMessageW(iconTree,TVM_GETITEMW,0,reinterpret_cast<LPARAM>(&largeRectTree)) &&
			greenBitmapAtNativeSize(iconTree.ScriptImageList(),largeRectTree.iImage,16,16,12);
		const HTREEITEM alphaTreeItem = iconTree.FindScriptTreeItem(L"alpharect.js");
		TVITEMW alphaTree = {}; alphaTree.mask = TVIF_IMAGE; alphaTree.hItem = alphaTreeItem;
		const bool treeAlpha16 = alphaTreeItem && ::SendMessageW(iconTree,TVM_GETITEMW,0,reinterpret_cast<LPARAM>(&alphaTree)) && alphaBitmapPixels(iconTree.ScriptImageList(),alphaTree.iImage,16);
		matrixDetails.AppendFormat("tree-alpha-rect-16=%d\n", treeAlpha16);
		iconTree.UpdateDpiMetrics(120);
		const bool treeLargeIconPreferred = dualTreeItem && ::SendMessageW(iconTree,TVM_GETITEMW,0,reinterpret_cast<LPARAM>(&dualTree)) &&
			compareFixturePixels(iconTree.ScriptImageList(),dualTree.iImage,20);
		const bool treeBitmapOnly20 = bitmapOnlyTreeItem && ::SendMessageW(iconTree,TVM_GETITEMW,0,reinterpret_cast<LPARAM>(&bitmapOnlyTree)) &&
			greenBitmapAtNativeSize(iconTree.ScriptImageList(),bitmapOnlyTree.iImage,20,16,16);
		const bool treeRect20 = rectTreeItem && ::SendMessageW(iconTree,TVM_GETITEMW,0,reinterpret_cast<LPARAM>(&rectTree)) &&
			greenBitmapAtNativeSize(iconTree.ScriptImageList(),rectTree.iImage,20,16,12);
		const bool treeLargeRect20 = largeRectTreeItem && ::SendMessageW(iconTree,TVM_GETITEMW,0,reinterpret_cast<LPARAM>(&largeRectTree)) &&
			greenBitmapAtNativeSize(iconTree.ScriptImageList(),largeRectTree.iImage,20,20,15);
		matrixDetails.AppendFormat("tree-large-rect-16=%d\ntree-large-rect-20=%d\n", treeLargeRect16, treeLargeRect20);
		matrixDetails.AppendFormat("tree-dual-bitmap=%d\ntree-dual-larger-ico=%d\ntree-bitmap-only-16=%d\ntree-bitmap-only-20=%d\ntree-rect-16=%d\ntree-rect-20=%d\n", treeBitmapPreferred, treeLargeIconPreferred, treeBitmapOnly16, treeBitmapOnly20, treeRect16, treeRect20);
		const UINT actualDpi = UiMetrics::DpiForWindow(m_hWnd);
		auto imageSizeMatches = [](HIMAGELIST list, int expected) {
			int width = 0, height = 0;
			return list != NULL && ::ImageList_GetIconSize(list, &width, &height) && width == expected && height == expected;
		};
		const HFONT treeFont = iconTree.GetFont();
		bool independentScale = true;
		for(int percent : {100, 125, 150, 175, 200}) {
			_Settings.SetInterfaceIconScale(percent);
			for(UINT dpi : {96u, 192u}) {
				const bool refreshed = RebuildCommandToolbarImages(dpi) && UpdateScriptToolbarDpiMetrics(dpi);
				m_document_tree.m_tree.UpdateDpiMetrics(dpi);
				RefreshScriptMenuBitmaps(dpi);
				const int treeSize = MulDiv(16, percent, 100);
				const int commandSize = MulDiv(_Settings.GetMainToolbarIconSize(), percent, 100);
				const HIMAGELIST treeToolbarImages = reinterpret_cast<HIMAGELIST>(
					::SendMessage(m_document_tree.m_tree.BottomToolbarWindow(), TB_GETIMAGELIST, 0, 0));
				bool customToolbars = true;
				for(const auto& runtime : m_scriptToolbars.Items())
					if(runtime.definition.id != L"scripts-main" && ::IsWindow(runtime.window))
						customToolbars = customToolbars && imageSizeMatches(runtime.images, treeSize);
				BITMAP scriptMenuBitmap = {};
				const bool scriptMenuMatches = ::GetObject(ThemeManager::NativeMenuBitmap(scriptCommand),
					sizeof(scriptMenuBitmap), &scriptMenuBitmap) == sizeof(scriptMenuBitmap) &&
					scriptMenuBitmap.bmWidth == treeSize && scriptMenuBitmap.bmHeight == treeSize;
				const bool matches = refreshed && customToolbars && imageSizeMatches(m_commandToolbarImages, commandSize) &&
					imageSizeMatches(m_scriptsToolbarImages, treeSize) && imageSizeMatches(iconTree.ScriptImageList(), treeSize) &&
					imageSizeMatches(iconTree.StructuralImageList(), treeSize) &&
					imageSizeMatches(treeToolbarImages, MulDiv(24, percent, 100)) && iconTree.GetFont() == treeFont &&
					iconTree.GetItemHeight() >= treeSize && scriptMenuMatches;
				independentScale = independentScale && matches;
				matrixDetails.AppendFormat("independent-icon-scale-%d-%u=%d\n", percent, dpi, matches);
			}
		}
		_Settings.SetInterfaceIconScale(0);
		const bool restoredScale = RebuildCommandToolbarImages(actualDpi) && UpdateScriptToolbarDpiMetrics(actualDpi);
		m_document_tree.m_tree.UpdateDpiMetrics(actualDpi);
		RefreshScriptMenuBitmaps(actualDpi);
		matrixDetails.AppendFormat("independent-icon-scale=%d\n", independentScale && restoredScale);
		iconTree.SelectItem(iconTree.FindScriptTreeItem(L"runtimesize.js"));
		const bool favoriteReady = iconTree.ExecuteScriptPopupCommand(NavigationPopupToggleFavorite);
		const HTREEITEM scriptItem = iconTree.FindScriptTreeItem(L"runtimesize.js");
		iconTree.SelectItem(scriptItem);
		const HTREEITEM folderItem = iconTree.FindScriptTreeItem(L"iconfolder");
		if(folderItem) iconTree.Expand(folderItem, TVE_EXPAND);
		auto commands = [&]() {
			std::vector<std::vector<int>> result;
			auto capture = [&](HWND window) {
				std::vector<int> ids; CToolBarCtrl toolbar(window);
				for(int i = 0; i < toolbar.GetButtonCount(); ++i) { TBBUTTON button = {}; toolbar.GetButton(i, &button); ids.push_back(button.idCommand); }
				result.push_back(ids);
			};
			capture(m_ScriptsToolbar);
			for(const auto& runtime : m_scriptToolbars.Items()) if(::IsWindow(runtime.window)) capture(runtime.window);
			return result;
		};
		const auto originalCommands = commands();
		const CString originalFavorites = _Settings.GetFavoriteScripts();
		auto runScript = [&]() {
			if(!m_doc || !scriptCommand) return false;
			m_doc->m_body.Document()->title = L"Before command";
			SendMessage(WM_COMMAND, scriptCommand);
			return CString(static_cast<LPCWSTR>(m_doc->m_body.Document()->title)) == L"Icon size command passed";
		};
		const bool scriptBeforeResize = runScript();
		bool sizesPassed = fixtureTreePixels && treeBitmapPreferred && treeLargeIconPreferred && treeBitmapOnly16 && treeBitmapOnly20 && treeRect16 && treeRect20 && scriptItem != NULL && folderItem != NULL && favoriteReady && iconTree.IsFavoriteScript(scriptUid) && scriptBeforeResize;
		DWORD gdiWarm = 0, userWarm = 0, gdiEnd = 0, userEnd = 0;
		for(int cycle = 0; cycle < 100; ++cycle) {
			const int sizes[] = {20, 24, 32, 16}; const int size = sizes[cycle % 4];
			_Settings.SetScriptIconSize(size);
			sizesPassed = ApplyScriptIconSize() && sizesPassed;
			int width = 0, height = 0;
			const int expected = UiMetrics::ScaleForDpi(size, UiMetrics::DpiForWindow(m_hWnd));
			sizesPassed = ::ImageList_GetIconSize(m_scriptsToolbarImages, &width, &height) && width == expected && height == expected && sizesPassed;
			sizesPassed = ::ImageList_GetIconSize(iconTree.ScriptImageList(), &width, &height) && width == expected && height == expected && sizesPassed;
			sizesPassed = iconTree.GetSelectedItem() == scriptItem && commands() == originalCommands && sizesPassed;
			sizesPassed = folderItem != NULL && (iconTree.GetItemState(folderItem, TVIS_EXPANDED) & TVIS_EXPANDED) != 0 && sizesPassed;
			int treeImage = 0, treeRow = 0, treeIndent = 0; bool expanders = false;
			sizesPassed = iconTree.GetScriptTreeMetrics(treeImage, treeRow, treeIndent, expanders) && treeImage == expected &&
				_Settings.GetFavoriteScripts() == originalFavorites && sizesPassed;
			const HIMAGELIST commandsImages = reinterpret_cast<HIMAGELIST>(m_CmdToolbar.SendMessage(TB_GETIMAGELIST));
			sizesPassed = ::ImageList_GetIconSize(commandsImages, &width, &height) &&
				width == ToolbarFactory::CommandToolbarImageSize(UiMetrics::DpiForWindow(m_hWnd)) && sizesPassed;
			for(const auto& runtime : m_scriptToolbars.Items()) if(runtime.definition.id != L"scripts-main" && ::IsWindow(runtime.window))
				sizesPassed = ::ImageList_GetIconSize(runtime.images, &width, &height) && width == expected && height == expected && sizesPassed;
			if(cycle == 0) matrixDetails.AppendFormat("first-switch=%d,tree-item:%d,script-before:%d\n", sizesPassed, scriptItem != NULL, scriptBeforeResize);
			::GdiFlush();
			if(cycle == 19) { gdiWarm = ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS); userWarm = ::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS); }
		}
		gdiEnd = ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS); userEnd = ::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS);
		const bool scriptAfterResize = runScript();
		matrixDetails.AppendFormat("script-before=%d\nscript-after=%d\n", scriptBeforeResize, scriptAfterResize);
		sizesPassed = sizesPassed && gdiWarm > 0 && userWarm > 0 && gdiEnd <= gdiWarm + 4 && userEnd <= userWarm + 2 && scriptAfterResize;
		_Settings.SetScriptIconSize(32); sizesPassed = ApplyScriptIconSize() && sizesPassed; _Settings.Save();
		const bool refreshedCatalog = InitializeScripts();
		int refreshedWidth = 0, refreshedHeight = 0;
		const int refreshedExpected = UiMetrics::ScaleForDpi(32, UiMetrics::DpiForWindow(m_hWnd));
		const HTREEITEM refreshedFolder = iconTree.FindScriptTreeItem(L"iconfolder");
		const bool catalogPassed = refreshedCatalog && runScript() && commands() == originalCommands && iconTree.IsFavoriteScript(scriptUid) &&
			refreshedFolder != NULL && (iconTree.GetItemState(refreshedFolder, TVIS_EXPANDED) & TVIS_EXPANDED) != 0 &&
			::ImageList_GetIconSize(m_scriptsToolbarImages, &refreshedWidth, &refreshedHeight) && refreshedWidth == refreshedExpected && refreshedHeight == refreshedExpected;
		sizesPassed = catalogPassed && sizesPassed;
		matrixDetails.AppendFormat("catalog-after-resize=%d\n", catalogPassed);
		matrixDetails.AppendFormat("initial-icon-size=%d\nsize-switches=100\nsize-switches-pass=%d\ngdi-warm=%lu\ngdi-end=%lu\nuser-warm=%lu\nuser-end=%lu\n", initialIconSize, sizesPassed, gdiWarm, gdiEnd, userWarm, userEnd);
		const bool passed = created && added && hiddenOk && shown && showOneRow && bandBefore != 0 && bandAfter != 0 && duplicateIds == 0 &&
			restarted && multiRollback && multiRefusalSafe && dpiMatrix && restoredDpi && sizesPassed && independentScale && restoredScale;
		CStringA report; report.Format("phase=script-toolbar-runtime-size\ncreated=%d\nadd-script=%d\nhide-result=%d\nshow-result=%d\nshow-one-row=%d\nband-before=%u\nband-after=%u\nduplicate-band-ids=%d\nhide-show=%d\nrestart=%d\nscript-command=%u\ndpi-matrix=%d\ndpi-restored=%d\nresult=%s\n", created, added, hiddenOk, shown, showOneRow, bandBefore, bandAfter, duplicateIds, hiddenOk && shown, restarted, scriptCommand, dpiMatrix, restoredDpi, passed ? "pass" : "fail");
		report += matrixDetails;
		WritePortableStateTestText(reportPath, report); PostMessage(WM_CLOSE); return;
	}
	if(navigationScriptsReloadRuntime)
	{
		const auto* startupToolbar = m_scriptToolbars.Find(L"navigation-runtime-toolbar");
		const int startupBand = startupToolbar ? m_rebar.IdToIndex(startupToolbar->rebarBandId) : -1;
		REBARBANDINFO startupInfo = {}; startupInfo.cbSize = sizeof(startupInfo); startupInfo.fMask = RBBIM_STYLE;
		const bool startupPosition = startupBand == 1 && m_rebar.GetBandInfo(startupBand, &startupInfo) &&
			(startupInfo.fStyle & RBBS_BREAK) != 0 && (startupInfo.fStyle & RBBS_HIDDEN) == 0;
		const bool initialized = InitializeScripts(); RefreshNavigationScriptTree(); CTreeView& tree = m_document_tree.m_tree.m_tree;
		CString deepUid; for(int index = 0; index < m_scripts.Menu().Count(); ++index) if(m_scripts.Menu().Item(index).relativePath == L"foldera/folderb/deep.js") deepUid = m_scripts.Menu().Item(index).uid;
		PortableToolbarLayout persisted; PortableToolbarStore::Load(persisted); ScriptToolbarDefinition* toolbar = NULL;
		for(size_t toolbarIndex = 0; toolbarIndex < persisted.scriptToolbars.size(); ++toolbarIndex) if(persisted.scriptToolbars[toolbarIndex].id == L"navigation-runtime-toolbar") { toolbar = &persisted.scriptToolbars[toolbarIndex]; break; }
		bool uidRestored = false;
		for(size_t index = 0; toolbar != NULL && toolbar->name == L"Navigation renamed" && index < toolbar->items.size(); ++index) if(toolbar->items[index].scriptUid == deepUid) { uidRestored = true; break; }
		const bool modeRestored = _Settings.DocumentTreeScripts() && tree.IsScriptMode(); const bool treeRestored = tree.ScriptTreeNodeCount() == 5 && tree.FindScriptTreeItem(L"foldera/folderb/deep.js") != NULL;
		const bool restored = initialized && modeRestored && treeRestored && uidRestored && startupPosition;
		CStringA report; report.Format("phase=navigation-scripts-reload\ninitialized=%d\nmode=%d\ntree=%d\nuid=%d\nstartup-band-position=%d\nrestored=%d\nresult=%s\n", initialized, modeRestored, treeRestored, uidRestored, startupPosition, restored, restored ? "pass" : "fail"); WritePortableStateTestText(reportPath, report); PostMessage(WM_CLOSE); return;
	}
	if(navigationViewBarElementsRuntime)
	{
		m_document_tree.m_tree.RefreshLocalizedMenuCaptions();
		const CString expected = FbeLoadRuntimeString(IDS_DOCTREE_MENU_ELEMENTS);
		CString text; int width = 0, measuredWidth = 0, padding = 0, actualHeight = 0, minimumHeight = 0;
		auto viewBarReady = [&]() { return m_document_tree.m_tree.GetViewBarElementProbe(text, width, measuredWidth, padding, actualHeight, minimumHeight) && text == expected && width >= measuredWidth + padding && actualHeight >= minimumHeight; };
		const InterfaceTheme originalTheme = ThemeManager::GetSelectedTheme();
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_LIGHT);
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
		const bool lightBeforeCheckmarks = m_document_tree.m_tree.GetStructureMenuCheckmarkProbe(false);
		const bool lightBefore = viewBarReady() && lightBeforeCheckmarks;
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK);
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
		const bool popupPreparedDark = m_document_tree.m_tree.PrepareViewBarPopupThemeProbe();
		const bool darkCheckmarksAfterPopup = m_document_tree.m_tree.GetStructureMenuCheckmarkProbe(true);
		const bool dpiCheckmarks = m_document_tree.m_tree.VerifyStructureMenuCheckmarkDpiBitmaps();
		const bool dark = ThemeManager::IsDark() && viewBarReady() && darkCheckmarksAfterPopup;
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_LIGHT);
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
		const bool lightAfterCheckmarks = m_document_tree.m_tree.GetStructureMenuCheckmarkProbe(false);
		const bool lightAfter = !ThemeManager::IsDark() && viewBarReady() && lightAfterCheckmarks;
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK);
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
		const bool popupPreparedDarkAgain = m_document_tree.m_tree.PrepareViewBarPopupThemeProbe();
		const bool darkAgainCheckmarks = m_document_tree.m_tree.GetStructureMenuCheckmarkProbe(true);
		ThemeManager::SetSelectedTheme(originalTheme);
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
		const bool passed = lightBefore && dark && popupPreparedDark && dpiCheckmarks && lightAfter && popupPreparedDarkAgain && darkAgainCheckmarks;
		CStringA report; report.Format("phase=navigation-viewbar-elements\nviewbar-elements=%d\nviewbar-light-before=%d\nviewbar-dark=%d\nviewbar-popup-prepared-dark=%d\nviewbar-light-after=%d\nviewbar-popup-prepared-dark-again=%d\nviewbar-checkmarks-light-before=%d\nviewbar-checkmarks-dark-after-popup=%d\nviewbar-checkmarks-light-after=%d\nviewbar-checkmarks-dark-again=%d\nviewbar-checkmarks-dpi-100-125-150-200=%d\nviewbar-width=%d\nviewbar-measured-width=%d\nviewbar-padding=%d\nviewbar-height=%d\nviewbar-minimum-height=%d\nresult=%s\n", passed, lightBefore, dark, popupPreparedDark, lightAfter, popupPreparedDarkAgain, lightBeforeCheckmarks, darkCheckmarksAfterPopup, lightAfterCheckmarks, darkAgainCheckmarks, dpiCheckmarks, width, measuredWidth, padding, actualHeight, minimumHeight, passed ? "pass" : "fail");
		WritePortableStateTestText(reportPath, report); PostMessage(WM_CLOSE); return;
	}
	if(navigationFavoritesReadRuntime)
	{
		_Settings.SetScriptsFolder(scriptsDirectory, true);
		const bool initialized = InitializeScripts();
		RefreshNavigationScriptTree();
		if(!m_document_tree.m_tree.m_tree.IsScriptMode()) m_document_tree.m_tree.ToggleScriptMode();
		CTreeView& tree = m_document_tree.m_tree.m_tree;
		CString uid;
		for(int index = 0; index < m_scripts.Menu().Count(); ++index)
			if(m_scripts.Menu().Item(index).relativePath == L"02_чистка/dashrenamed.js") uid = m_scripts.Menu().Item(index).uid;
		const bool persisted = initialized && !uid.IsEmpty() && tree.IsFavoriteScript(uid) && tree.FavoriteScriptTreeItem(uid) != NULL;
		const bool malformedIgnored = tree.ScriptTreeNodeCount() == 8;
		CStringA report; report.Format("phase=navigation-favorites-read\npersisted=%d\nmalformed-ignored=%d\nresult=%s\n", persisted, malformedIgnored, persisted && malformedIgnored ? "pass" : "fail");
		WritePortableStateTestText(reportPath, report); PostMessage(WM_CLOSE); return;
	}
	if(navigationScriptsMultiRuntime)
	{
		_Settings.SetScriptsFolder(scriptsDirectory, true);
		_Settings.SetFavoriteScripts(CString(), true);
		_Settings.SetDocumentTreeScripts(true, true);
		const bool initialized = InitializeScripts();
		RefreshNavigationScriptTree();
		CTreeView& tree = m_document_tree.m_tree.m_tree;
		if(!tree.IsScriptMode()) m_document_tree.m_tree.ToggleScriptMode();
		tree.SetScriptFilter(L"иллюстрации");
		const bool folderNameExcluded = tree.ScriptTreeNodeCount() == 0;
		tree.SetScriptFilter(L"captions");
		const bool filenameMatch = tree.ScriptTreeNodeCount() == 2 && tree.FindScriptTreeItem(L"иллюстрации/captions.js") != NULL &&
			tree.HasScriptTreeParent(L"иллюстрации/captions.js", L"иллюстрации") && tree.FindScriptTreeItem(L"иллюстрации/move image.js") == NULL;
		tree.SetScriptFilter(CString());
		HTREEITEM a = tree.FindScriptTreeItem(L"a.js"), b = tree.FindScriptTreeItem(L"b.js"), c = tree.FindScriptTreeItem(L"c.js");
		CString uidA, uidB, uidC;
		for(int index = 0; index < m_scripts.Menu().Count(); ++index)
		{
			const ScriptDescriptor& script = m_scripts.Menu().Item(index);
			if(script.relativePath == L"a.js") uidA = script.uid;
			if(script.relativePath == L"b.js") uidB = script.uid;
			if(script.relativePath == L"c.js") uidC = script.uid;
		}
		if(a != NULL) tree.SelectItem(a);
		for(HTREEITEM item : { b, c })
		{
			RECT bounds = {};
			if(item != NULL && tree.GetItemRect(item, &bounds, TRUE))
				::SendMessage(tree.m_hWnd, WM_LBUTTONDOWN, MK_CONTROL, MAKELPARAM(bounds.left + 3, bounds.top + 3));
		}
		const std::vector<const ScriptDescriptor*> selected = tree.SelectedScripts();
		const bool threeSelected = selected.size() == 3 && selected[0]->uid == uidA && selected[1]->uid == uidB && selected[2]->uid == uidC;
		RECT bBounds = {};
		const UINT popupsBefore = tree.ScriptPopupInvocations();
		if(b != NULL && tree.GetItemRect(b, &bBounds, TRUE))
		{
			::SendMessage(tree.m_hWnd, WM_RBUTTONDOWN, MK_RBUTTON, MAKELPARAM(bBounds.left + 3, bBounds.top + 3));
			const UINT_PTR timer = ::SetTimer(NULL, 0, 100, CloseNavigationPopupForTest);
			::SendMessage(tree.m_hWnd, WM_RBUTTONUP, 0, MAKELPARAM(bBounds.left + 3, bBounds.top + 3));
			if(timer != 0) ::KillTimer(NULL, timer);
		}
		const bool rightClickPreserves = threeSelected && tree.ScriptPopupInvocations() == popupsBefore + 1 && tree.SelectedScripts().size() == 3 &&
			!tree.ScriptPopupRunEnabled() && !tree.ScriptPopupOpenEnabled();
		const bool unsafeDisabled = !tree.ExecuteScriptPopupCommand(NavigationPopupRunScript) && !tree.ExecuteScriptPopupCommand(NavigationPopupOpenLocation);
		const bool favoritesAdded = tree.ExecuteScriptPopupCommand(NavigationPopupToggleFavorite) &&
			tree.IsFavoriteScript(uidA) && tree.IsFavoriteScript(uidB) && tree.IsFavoriteScript(uidC);
		a = tree.FindScriptTreeItem(L"a.js");
		if(a != NULL) tree.SelectItem(a);
		const bool oneRemoved = tree.ExecuteScriptPopupCommand(NavigationPopupToggleFavorite) && !tree.IsFavoriteScript(uidA) &&
			tree.IsFavoriteScript(uidB) && tree.IsFavoriteScript(uidC);
		a = tree.FindScriptTreeItem(L"a.js"); b = tree.FindScriptTreeItem(L"b.js"); c = tree.FindScriptTreeItem(L"c.js");
		if(a != NULL) tree.SelectItem(a);
		if(b != NULL) tree.SetItemState(b, TVIS_SELECTED, TVIS_SELECTED);
		if(c != NULL) tree.SetItemState(c, TVIS_SELECTED, TVIS_SELECTED);
		const bool mixedFavoriteAdd = oneRemoved && !tree.SelectedScriptsAreAllFavorites() &&
			tree.ExecuteScriptPopupCommand(NavigationPopupToggleFavorite) && tree.IsFavoriteScript(uidA) &&
			tree.IsFavoriteScript(uidB) && tree.IsFavoriteScript(uidC);
		const HTREEITEM group = tree.FavoriteGroupItem();
		wchar_t groupLabel[128] = {};
		if(group != NULL) tree.GetItemText(group, groupLabel, _countof(groupLabel));
		const bool dedicatedImage = group != NULL && tree.FavoriteImageIndex() == 1 && tree.ScriptTreeImage(group) == tree.FavoriteImageIndex() &&
			tree.ScriptTreeImage(group) != tree.ScriptTreeImage(tree.FindScriptTreeItem(L"a.js")) && CString(groupLabel).Find(L'★') < 0;
		auto iconVisibleOn = [&](COLORREF background) {
			BITMAPINFO info = {}; info.bmiHeader.biSize = sizeof(info.bmiHeader); info.bmiHeader.biWidth = 20; info.bmiHeader.biHeight = -20;
			info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32;
			void* bits = NULL; HBITMAP bitmap = ::CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &bits, NULL, 0);
			HDC dc = bitmap != NULL ? ::CreateCompatibleDC(NULL) : NULL;
			if(dc == NULL) { if(bitmap != NULL) ::DeleteObject(bitmap); return false; }
			HGDIOBJ oldBitmap = ::SelectObject(dc, bitmap);
			HBRUSH brush = ::CreateSolidBrush(background); RECT bounds = { 0, 0, 20, 20 };
			::FillRect(dc, &bounds, brush); ::DeleteObject(brush);
			const bool drawn = ::ImageList_Draw(tree.ScriptImageList(), tree.FavoriteImageIndex(), dc, 0, 0, ILD_TRANSPARENT) != FALSE;
			const COLORREF center = ::GetPixel(dc, 10, 10);
			::SelectObject(dc, oldBitmap); ::DeleteDC(dc); ::DeleteObject(bitmap);
			return drawn && center != background;
		};
		const bool iconLightDark = dedicatedImage && iconVisibleOn(RGB(255, 255, 255)) && iconVisibleOn(RGB(32, 32, 32));
		a = tree.FindScriptTreeItem(L"a.js"); b = tree.FindScriptTreeItem(L"b.js"); c = tree.FindScriptTreeItem(L"c.js");
		if(a != NULL) tree.SelectItem(a);
		if(b != NULL) tree.SetItemState(b, TVIS_SELECTED, TVIS_SELECTED);
		if(c != NULL) tree.SetItemState(c, TVIS_SELECTED, TVIS_SELECTED);
		const UINT popupsBeforeKeyboard = tree.ScriptPopupInvocations();
		const UINT_PTR keyboardTimer = ::SetTimer(NULL, 0, 100, CloseNavigationPopupForTest);
		::SendMessage(tree.m_hWnd, WM_CONTEXTMENU, reinterpret_cast<WPARAM>(tree.m_hWnd), MAKELPARAM(-1, -1));
		if(keyboardTimer != 0) ::KillTimer(NULL, keyboardTimer);
		const bool keyboardContextPreserves = tree.ScriptPopupInvocations() == popupsBeforeKeyboard + 1 && tree.SelectedScripts().size() == 3 &&
			tree.ScriptPopupFavoriteLabel() == FbeLoadRuntimeStringByKey(L"fbe.document_tree.scripts.remove_favorite", L"★ Remove from favorites");
		const HTREEITEM displayFolder = tree.FindScriptTreeItem(L"иллюстрации");
		if(displayFolder != NULL) tree.SetItemState(displayFolder, TVIS_SELECTED, TVIS_SELECTED);
		if(tree.FavoriteGroupItem() != NULL) tree.SetItemState(tree.FavoriteGroupItem(), TVIS_SELECTED, TVIS_SELECTED);
		const bool virtualNodesExcluded = displayFolder != NULL && tree.SelectedScripts().size() == 3;
		if(displayFolder != NULL) tree.SetItemState(displayFolder, 0, TVIS_SELECTED);
		if(tree.FavoriteGroupItem() != NULL) tree.SetItemState(tree.FavoriteGroupItem(), 0, TVIS_SELECTED);
		const bool duplicateRepresentation = tree.FavoriteScriptTreeItem(uidA) != NULL &&
			(tree.SetItemState(tree.FavoriteScriptTreeItem(uidA), TVIS_SELECTED, TVIS_SELECTED), tree.SelectedScripts().size() == 3);
		std::vector<ScriptTreeToolbarTarget> actualTargets;
		for(const auto& toolbar : m_scriptToolbars.Items()) { ScriptTreeToolbarTarget target; target.id = toolbar.definition.id; target.name = toolbar.definition.name; actualTargets.push_back(target); }
		ScriptTreeToolbarTarget firstTarget; firstTarget.id = L"scripts-main"; firstTarget.name = L"Main renamed";
		ScriptTreeToolbarTarget secondTarget; secondTarget.id = L"test-hidden"; secondTarget.name = L"Hidden renamed";
		auto buildToolbarMenu = [&]() { HMENU menu = ::CreatePopupMenu(); if(menu != NULL) tree.AppendScriptToolbarMenu(menu); return menu; };
		tree.SetScriptToolbarTargets(std::vector<ScriptTreeToolbarTarget>{ firstTarget });
		HMENU singleMenu = buildToolbarMenu();
		wchar_t singleLabel[128] = {};
		if(singleMenu != NULL) ::GetMenuString(singleMenu, 0, singleLabel, _countof(singleLabel), MF_BYPOSITION);
		const bool singleMenuDirect = singleMenu != NULL && ::GetMenuItemCount(singleMenu) == 1 && ::GetSubMenu(singleMenu, 0) == NULL && ::GetMenuItemID(singleMenu, 0) == NavigationPopupAddToolbarBase && CString(singleLabel) == firstTarget.name;
		if(singleMenu != NULL) ::DestroyMenu(singleMenu);
		tree.SetScriptToolbarTargets(std::vector<ScriptTreeToolbarTarget>{ firstTarget, secondTarget });
		HMENU multiMenu = buildToolbarMenu();
		wchar_t firstLabel[128] = {}, secondLabel[128] = {};
		if(multiMenu != NULL) { ::GetMenuString(multiMenu, 0, firstLabel, _countof(firstLabel), MF_BYPOSITION); ::GetMenuString(multiMenu, 1, secondLabel, _countof(secondLabel), MF_BYPOSITION); }
		bool multiMenuNamed = multiMenu != NULL && ::GetMenuItemCount(multiMenu) == 2 && ::GetSubMenu(multiMenu, 0) == NULL && CString(firstLabel) == firstTarget.name && CString(secondLabel) == secondTarget.name && ::GetMenuItemID(multiMenu, 0) == NavigationPopupAddToolbarBase && ::GetMenuItemID(multiMenu, 1) == NavigationPopupAddToolbarBase + 1;
		if(multiMenu != NULL) ::DestroyMenu(multiMenu);
		ScriptTreeToolbarTarget thirdTarget; thirdTarget.id = L"third"; thirdTarget.name = L"Third";
		ScriptTreeToolbarTarget fourthTarget; fourthTarget.id = L"fourth"; fourthTarget.name = L"Fourth";
		tree.SetScriptToolbarTargets(std::vector<ScriptTreeToolbarTarget>{ firstTarget, secondTarget, thirdTarget });
		multiMenu = buildToolbarMenu();
		multiMenuNamed = multiMenuNamed && multiMenu != NULL && ::GetMenuItemCount(multiMenu) == 3 && ::GetSubMenu(multiMenu, 0) == NULL && ::GetMenuItemID(multiMenu, 2) == NavigationPopupAddToolbarBase + 2;
		if(multiMenu != NULL) ::DestroyMenu(multiMenu);
		tree.SetScriptToolbarTargets(std::vector<ScriptTreeToolbarTarget>{ firstTarget, secondTarget, thirdTarget, fourthTarget });
		multiMenu = buildToolbarMenu(); HMENU submenu = multiMenu == NULL ? NULL : ::GetSubMenu(multiMenu, 0);
		multiMenuNamed = multiMenuNamed && submenu != NULL && ::GetMenuItemCount(submenu) == 4 && ::GetMenuItemID(submenu, 3) == NavigationPopupAddToolbarBase + 3;
		if(multiMenu != NULL) ::DestroyMenu(multiMenu);
		tree.SetScriptToolbarTargets(actualTargets);
		ScriptToolbarRuntime* mainToolbar = m_scriptToolbars.Find(L"scripts-main");
		const size_t beforeCount = mainToolbar == NULL ? 0 : mainToolbar->definition.items.size();
		const bool invalidCommandRejected = mainToolbar != NULL && !AddScriptsToToolbar(std::vector<CString>{ uidA, L"missing-script-uid" }, L"scripts-main");
		mainToolbar = m_scriptToolbars.Find(L"scripts-main");
		const bool invalidRejected = invalidCommandRejected && mainToolbar != NULL && mainToolbar->definition.items.size() == beforeCount;
		const bool addedToToolbar = mainToolbar != NULL && tree.ExecuteScriptPopupCommand(NavigationPopupAddToolbarBase);
		mainToolbar = m_scriptToolbars.Find(L"scripts-main");
		bool toolbarOrder = addedToToolbar && mainToolbar != NULL && mainToolbar->definition.items.size() == beforeCount + 3;
		if(toolbarOrder)
		{
			const std::vector<PortableToolbarItem>& items = mainToolbar->definition.items;
			toolbarOrder = items[beforeCount].scriptUid == uidA && items[beforeCount + 1].scriptUid == uidB && items[beforeCount + 2].scriptUid == uidC;
		}
		const bool duplicateCommandAccepted = toolbarOrder && tree.ExecuteScriptPopupCommand(NavigationPopupAddToolbarBase);
		mainToolbar = m_scriptToolbars.Find(L"scripts-main");
		const bool noDuplicates = duplicateCommandAccepted && mainToolbar != NULL && mainToolbar->definition.items.size() == beforeCount + 3 &&
			mainToolbar->definition.items[beforeCount].scriptUid == uidA && mainToolbar->definition.items[beforeCount + 1].scriptUid == uidB &&
			mainToolbar->definition.items[beforeCount + 2].scriptUid == uidC;
		PortableToolbarLayout persisted;
		bool toolbarPersisted = noDuplicates && PortableToolbarStore::Load(persisted);
		bool foundPersistedToolbar = false;
		for(size_t index = 0; toolbarPersisted && index < persisted.scriptToolbars.size(); ++index)
			if(persisted.scriptToolbars[index].id == L"scripts-main")
			{
				foundPersistedToolbar = true;
				const std::vector<PortableToolbarItem>& items = persisted.scriptToolbars[index].items;
				toolbarPersisted = items.size() == beforeCount + 3 && items[beforeCount].scriptUid == uidA &&
					items[beforeCount + 1].scriptUid == uidB && items[beforeCount + 2].scriptUid == uidC;
				break;
			}
		toolbarPersisted = toolbarPersisted && foundPersistedToolbar;
		std::vector<ScriptToolbarDefinition> beforeInsert, withInsert;
		for(const auto& toolbar : m_scriptToolbars.Items()) beforeInsert.push_back(toolbar.definition);
		withInsert = beforeInsert;
		ScriptToolbarDefinition insertTarget; insertTarget.id = L"navigation-insertion-test"; insertTarget.name = L"Insertion test"; insertTarget.visible = true;
		PortableToolbarItem separator = {}; separator.separator = true;
		PortableToolbarItem existing = {}; existing.scriptUid = uidC;
		insertTarget.items.push_back(separator); insertTarget.items.push_back(existing); withInsert.push_back(insertTarget);
		bool insertedAtPosition = ApplyScriptToolbarDefinitions(beforeInsert, withInsert) &&
			AddScriptsToToolbar(std::vector<CString>{ uidA, uidB, uidC }, insertTarget.id, 1);
		const ScriptToolbarRuntime* insertionRuntime = m_scriptToolbars.Find(insertTarget.id);
		insertedAtPosition = insertedAtPosition && insertionRuntime != NULL && insertionRuntime->definition.items.size() == 4 &&
			insertionRuntime->definition.items[0].separator && insertionRuntime->definition.items[1].scriptUid == uidA &&
			insertionRuntime->definition.items[2].scriptUid == uidB && insertionRuntime->definition.items[3].scriptUid == uidC;
		PortableToolbarLayout insertedLayout;
		bool insertedPersisted = insertedAtPosition && PortableToolbarStore::Load(insertedLayout);
		bool foundInsert = false;
		for(const auto& toolbar : insertedLayout.scriptToolbars) if(toolbar.id == insertTarget.id)
		{
			foundInsert = true;
			insertedPersisted = insertedPersisted && toolbar.items.size() == 4 && toolbar.items[0].separator &&
				toolbar.items[1].scriptUid == uidA && toolbar.items[2].scriptUid == uidB && toolbar.items[3].scriptUid == uidC;
		}
		insertedPersisted = insertedPersisted && foundInsert;
		std::vector<ScriptToolbarDefinition> beforeDrag, withDrag;
		for(const auto& toolbar : m_scriptToolbars.Items()) beforeDrag.push_back(toolbar.definition);
		withDrag = beforeDrag;
		ScriptToolbarDefinition dragTarget; dragTarget.id = L"navigation-drag-test"; dragTarget.name = L"Drag test"; dragTarget.visible = true;
		dragTarget.items.push_back(separator); dragTarget.items.push_back(existing); withDrag.push_back(dragTarget);
		ScriptToolbarDefinition emptyTarget; emptyTarget.id = L"navigation-empty-drag-test"; emptyTarget.name = L"Empty drag test"; emptyTarget.visible = true; withDrag.push_back(emptyTarget);
		const bool dragSetup = ApplyScriptToolbarDefinitions(beforeDrag, withDrag);
		const ScriptToolbarRuntime* dragRuntime = m_scriptToolbars.Find(dragTarget.id);
		const int dragBand = dragRuntime ? m_rebar.IdToIndex(dragRuntime->rebarBandId) : -1;
		REBARBANDINFO rowBand = {}; rowBand.cbSize = sizeof(rowBand); rowBand.fMask = RBBIM_STYLE;
		bool separateRow = dragBand >= 0 && m_rebar.GetBandInfo(dragBand, &rowBand);
		if(separateRow) {
			rowBand.fStyle |= RBBS_BREAK;
			separateRow = m_rebar.SetBandInfo(dragBand, &rowBand) != FALSE;
			m_rebar.SendMessage(WM_SIZE);
			UpdateLayout();
		}
		RECT firstButton = {}; POINT dragPoint = {};
		const bool dragGeometry = dragSetup && dragRuntime != NULL && ::IsWindowVisible(dragRuntime->window) &&
			::SendMessage(dragRuntime->window, TB_GETITEMRECT, 0, reinterpret_cast<LPARAM>(&firstButton));
		if(dragGeometry) { dragPoint.x = firstButton.left + 1; dragPoint.y = (firstButton.top + firstButton.bottom) / 2; ::ClientToScreen(dragRuntime->window, &dragPoint); ::ScreenToClient(tree.m_hWnd, &dragPoint); }
		POINT hiddenPoint = dragPoint; if(dragGeometry) ::ClientToScreen(tree.m_hWnd, &hiddenPoint);
		if(dragGeometry) ::ShowWindow(dragRuntime->window, SW_HIDE);
		if(dragGeometry) HandleScriptTreeDrag(1, hiddenPoint, std::vector<CString>{ uidA });
		const bool hiddenDropRejected = dragGeometry && dragRuntime->definition.items.size() == 2;
		if(dragGeometry) ::ShowWindow(dragRuntime->window, SW_SHOW);
		a = tree.FindScriptTreeItem(L"a.js"); b = tree.FindScriptTreeItem(L"b.js"); c = tree.FindScriptTreeItem(L"c.js");
		if(a != NULL) tree.SelectItem(a);
		if(b != NULL) tree.SetItemState(b, TVIS_SELECTED, TVIS_SELECTED);
		if(c != NULL) tree.SetItemState(c, TVIS_SELECTED, TVIS_SELECTED);
		NMTREEVIEW dragEvent = {}; dragEvent.itemNew.hItem = a; BOOL dragEventHandled = FALSE;
		if(dragGeometry) tree.OnBegindrag(0, reinterpret_cast<LPNMHDR>(&dragEvent), dragEventHandled);
		BOOL moveHandled = FALSE;
		if(dragGeometry) tree.OnMouseMove(WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(dragPoint.x, dragPoint.y), moveHandled);
		TBINSERTMARK mark = {}; mark.iButton = -2;
		if(dragGeometry) ::SendMessage(dragRuntime->window, TB_GETINSERTMARK, 0, reinterpret_cast<LPARAM>(&mark));
		const bool dragMark = dragGeometry && dragEventHandled && moveHandled && mark.iButton == 0;
		const ScriptToolbarRuntime* secondRuntime = m_scriptToolbars.Find(insertTarget.id);
		RECT secondButton = {}; POINT secondPoint = {};
		const bool secondGeometry = secondRuntime != NULL && ::IsWindowVisible(secondRuntime->window) &&
			::SendMessage(secondRuntime->window, TB_GETITEMRECT, 0, reinterpret_cast<LPARAM>(&secondButton));
		RECT firstRow = {}, secondRow = {};
		const bool differentRows = separateRow && dragGeometry && secondGeometry &&
			::GetWindowRect(dragRuntime->window, &firstRow) && ::GetWindowRect(secondRuntime->window, &secondRow) &&
			(firstRow.bottom <= secondRow.top || secondRow.bottom <= firstRow.top);
		if(secondGeometry) { secondPoint.x = secondButton.left + 1; secondPoint.y = (secondButton.top + secondButton.bottom) / 2; ::ClientToScreen(secondRuntime->window, &secondPoint); ::ScreenToClient(tree.m_hWnd, &secondPoint); tree.OnMouseMove(WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(secondPoint.x, secondPoint.y), moveHandled); }
		TBINSERTMARK oldMark = {}, newMark = {}; oldMark.iButton = newMark.iButton = -2;
		if(dragGeometry) ::SendMessage(dragRuntime->window, TB_GETINSERTMARK, 0, reinterpret_cast<LPARAM>(&oldMark));
		if(secondGeometry) ::SendMessage(secondRuntime->window, TB_GETINSERTMARK, 0, reinterpret_cast<LPARAM>(&newMark));
		const bool dragSwitched = dragMark && secondGeometry && oldMark.iButton == -1 && newMark.iButton == 0;
		if(dragGeometry) tree.OnMouseMove(WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(dragPoint.x, dragPoint.y), moveHandled);
		BOOL cancelHandled = FALSE; if(dragGeometry) tree.OnKeyDown(WM_KEYDOWN, VK_ESCAPE, 0, cancelHandled);
		if(dragGeometry) ::SendMessage(dragRuntime->window, TB_GETINSERTMARK, 0, reinterpret_cast<LPARAM>(&mark));
		const bool dragCanceled = dragMark && cancelHandled && mark.iButton == -1 && dragRuntime->definition.items.size() == 2;
		if(dragGeometry) tree.OnBegindrag(0, reinterpret_cast<LPNMHDR>(&dragEvent), dragEventHandled);
		if(dragGeometry) tree.OnMouseMove(WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(dragPoint.x, dragPoint.y), moveHandled);
		if(dragGeometry && ::GetCapture() == tree.m_hWnd) ::ReleaseCapture();
		if(dragGeometry) ::SendMessage(dragRuntime->window, TB_GETINSERTMARK, 0, reinterpret_cast<LPARAM>(&mark));
		const bool dragCaptureCanceled = dragGeometry && mark.iButton == -1 && dragRuntime->definition.items.size() == 2;
		if(dragGeometry) tree.OnBegindrag(0, reinterpret_cast<LPNMHDR>(&dragEvent), dragEventHandled);
		if(dragGeometry) tree.OnMouseMove(WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(dragPoint.x, dragPoint.y), moveHandled);
		POINT outside = { -32000, -32000 };
		if(dragGeometry) tree.OnMouseMove(WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(outside.x, outside.y), moveHandled);
		if(dragGeometry) ::SendMessage(dragRuntime->window, TB_GETINSERTMARK, 0, reinterpret_cast<LPARAM>(&mark));
		BOOL outsideHandled = FALSE; if(dragGeometry) tree.OnLButtonUp(WM_LBUTTONUP, 0, MAKELPARAM(outside.x, outside.y), outsideHandled);
		const bool dragOutsideCanceled = dragGeometry && outsideHandled && mark.iButton == -1 && dragRuntime->definition.items.size() == 2;
		if(dragGeometry) tree.OnBegindrag(0, reinterpret_cast<LPNMHDR>(&dragEvent), dragEventHandled);
		BOOL dropHandled = FALSE; if(dragGeometry) tree.OnLButtonUp(WM_LBUTTONUP, 0, MAKELPARAM(dragPoint.x, dragPoint.y), dropHandled);
		dragRuntime = m_scriptToolbars.Find(dragTarget.id);
		const bool dragDropped = dragCanceled && dropHandled && dragRuntime != NULL && dragRuntime->definition.items.size() == 4 &&
			dragRuntime->definition.items[0].scriptUid == uidA && dragRuntime->definition.items[1].scriptUid == uidB &&
			dragRuntime->definition.items[2].separator && dragRuntime->definition.items[3].scriptUid == uidC;
		PortableToolbarLayout dragLayout; bool dragPersisted = dragDropped && PortableToolbarStore::Load(dragLayout); bool foundDrag = false;
		for(const auto& toolbar : dragLayout.scriptToolbars) if(toolbar.id == dragTarget.id)
		{
			foundDrag = true; dragPersisted = dragPersisted && toolbar.items.size() == 4 && toolbar.items[0].scriptUid == uidA &&
				toolbar.items[1].scriptUid == uidB && toolbar.items[2].separator && toolbar.items[3].scriptUid == uidC;
		}
		dragPersisted = dragPersisted && foundDrag;
		CString captionsUid;
		for(const auto& script : m_scripts.Menu().Items())
			if(script.relativePath == L"иллюстрации/captions.js") captionsUid = script.uid;
		const auto* betweenRuntime = m_scriptToolbars.Find(insertTarget.id);
		RECT betweenButton = {};
		const bool betweenGeometry = betweenRuntime && !captionsUid.IsEmpty() &&
			::SendMessage(betweenRuntime->window, TB_GETITEMRECT, 2, reinterpret_cast<LPARAM>(&betweenButton));
		POINT betweenPoint = {betweenButton.left + 1, (betweenButton.top + betweenButton.bottom) / 2};
		TBINSERTMARK betweenMark = {};
		betweenMark.iButton = -1;
		if(betweenGeometry) {
			::ClientToScreen(betweenRuntime->window, &betweenPoint);
			HandleScriptTreeDrag(0, betweenPoint, {captionsUid});
			::SendMessage(betweenRuntime->window, TB_GETINSERTMARK, 0, reinterpret_cast<LPARAM>(&betweenMark));
		}
		const bool betweenMarked = betweenGeometry && betweenMark.iButton == 2 && !(betweenMark.dwFlags & TBIMHT_AFTER);
		const bool betweenCaptured = betweenMarked && ScriptDialogProbe::CaptureFollowup(m_hWnd, L"script-tree-drop.png");
		const auto betweenOrderMatches = [&]() {
			const auto* runtime = m_scriptToolbars.Find(insertTarget.id);
			if(!runtime) return false;
			const auto& items = runtime->definition.items;
			return items.size() == 5 && items[0].separator && items[1].scriptUid == uidA &&
				items[2].scriptUid == captionsUid && items[3].scriptUid == uidB && items[4].scriptUid == uidC;
		};
		if(betweenGeometry) HandleScriptTreeDrag(1, betweenPoint, {captionsUid});
		const bool betweenDropped = betweenMarked && betweenOrderMatches();
		if(betweenDropped) HandleScriptTreeDrag(1, betweenPoint, {captionsUid});
		const bool betweenNoDuplicate = betweenDropped && betweenOrderMatches();
		std::vector<ScriptToolbarDefinition> beforeMissing, withMissing;
		for(const auto& panel : m_scriptToolbars.Items()) beforeMissing.push_back(panel.definition);
		withMissing = beforeMissing;
		PortableToolbarItem missing = {}; missing.scriptUid = L"unavailable-alt-test"; missing.relativePath = L"missing/script.js"; missing.scriptName = L"Unavailable";
		for(auto& panel : withMissing) if(panel.id == dragTarget.id) panel.items.push_back(missing);
		const bool missingPrepared = ApplyScriptToolbarDefinitions(beforeMissing, withMissing);
		dragRuntime = m_scriptToolbars.Find(dragTarget.id);
		bool shiftMarker = false, shiftMarkerCleared = false, altClickSafe = false, altInsideSafe = false, altEscapeSafe = false, altCaptureSafe = false, altReleasedSafe = false, altDelete = false, altPersisted = false, altMarker = false, altImage = false;
		BYTE oldKeys[256] = {}, altKeys[256] = {};
		if(dragPersisted && missingPrepared && dragRuntime != NULL && ::GetKeyboardState(oldKeys)) {
			memcpy(altKeys, oldKeys, sizeof(altKeys)); altKeys[VK_MENU] |= 0x80;
			::SetKeyboardState(altKeys);
			const HWND toolbar = dragRuntime->window;
			RECT first = {}, last = {}, client = {};
			const bool geometry = ::SendMessage(toolbar, TB_GETITEMRECT, 0, reinterpret_cast<LPARAM>(&first)) &&
				::SendMessage(toolbar, TB_GETITEMRECT, 3, reinterpret_cast<LPARAM>(&last)) && ::GetClientRect(toolbar, &client);
			const POINT start = { (first.left + first.right) / 2, (first.top + first.bottom) / 2 };
			const POINT inside = { (last.left + last.right) / 2, (last.top + last.bottom) / 2 };
			const POINT beyond = { client.right + 40, client.bottom + 40 };
			if(geometry) {
				::SetKeyboardState(oldKeys);
				::SendMessage(toolbar, WM_LBUTTONDOWN, MK_LBUTTON | MK_SHIFT, MAKELPARAM(start.x, start.y));
				::SendMessage(toolbar, WM_MOUSEMOVE, MK_LBUTTON | MK_SHIFT, MAKELPARAM(last.right - 1, inside.y));
				TBINSERTMARK insertion = {}; insertion.iButton = -2;
				::SendMessage(toolbar, TB_GETINSERTMARK, 0, reinterpret_cast<LPARAM>(&insertion));
				shiftMarker = m_quickToolbarDragging && insertion.iButton == 3 && (insertion.dwFlags & TBIMHT_AFTER) != 0;
				::SendMessage(toolbar, WM_MOUSEMOVE, MK_LBUTTON | MK_SHIFT, MAKELPARAM(beyond.x, beyond.y));
				::SendMessage(toolbar, TB_GETINSERTMARK, 0, reinterpret_cast<LPARAM>(&insertion));
				shiftMarkerCleared = insertion.iButton == -1;
				::SendMessage(toolbar, WM_LBUTTONUP, MK_SHIFT, MAKELPARAM(beyond.x, beyond.y));
				::SetKeyboardState(altKeys);
			}
			auto begin = [&]() { ::SendMessage(toolbar, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(start.x, start.y)); return m_altRemoveToolbar == toolbar; };
			auto move = [&](POINT p) { ::SendMessage(toolbar, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(p.x, p.y)); };
			auto release = [&](POINT p) { ::SendMessage(toolbar, WM_LBUTTONUP, 0, MAKELPARAM(p.x, p.y)); };
			auto count = [&]() { const auto* t = m_scriptToolbars.Find(dragTarget.id); return t == NULL ? 0 : t->definition.items.size(); };
			if(geometry && (::GetKeyState(VK_MENU) & 0x8000)) {
				if(begin()) { release(start); altClickSafe = count() == 5 && m_altRemoveToolbar == NULL; }
				if(begin()) { move(inside); release(inside); altInsideSafe = count() == 5 && m_altRemoveToolbar == NULL; }
				if(begin()) { move(beyond); MSG escape = {}; escape.message = WM_KEYDOWN; escape.wParam = VK_ESCAPE; altEscapeSafe = PreTranslateMessage(&escape) && count() == 5 && m_altRemoveToolbar == NULL && ::GetCapture() != toolbar; }
				if(begin()) { move(beyond); ::ReleaseCapture(); altCaptureSafe = count() == 5 && m_altRemoveToolbar == NULL; }
				if(begin()) { move(beyond); ::SetKeyboardState(oldKeys); release(beyond); altReleasedSafe = count() == 5 && m_altRemoveToolbar == NULL; ::SetKeyboardState(altKeys); }
				if(begin()) {
					move(beyond); altMarker = m_altRemoveDragging && ::GetCursor() == ::LoadCursor(NULL, IDC_NO); altImage = m_altRemoveImage;
					release(beyond); const auto* t = m_scriptToolbars.Find(dragTarget.id);
					altDelete = t != NULL && t->definition.items.size() == 4 && t->definition.items[0].scriptUid == uidB && t->definition.items[1].separator && t->definition.items[2].scriptUid == uidC && t->definition.items[3].scriptUid == missing.scriptUid;
					PortableToolbarLayout saved; if(altDelete && PortableToolbarStore::Load(saved)) for(const auto& panel : saved.scriptToolbars)
						if(panel.id == dragTarget.id) altPersisted = panel.items.size() == 4 && panel.items[0].scriptUid == uidB && panel.items[1].separator && panel.items[2].scriptUid == uidC && panel.items[3].scriptUid == missing.scriptUid;
				}
			}
			CancelScriptToolbarAltRemove(); ::SetKeyboardState(oldKeys);
		}
		const ScriptToolbarRuntime* emptyRuntime = m_scriptToolbars.Find(emptyTarget.id);
		RECT emptyRect = {};
		const bool emptyGeometry = emptyRuntime != NULL && ::IsWindowVisible(emptyRuntime->window) &&
			::GetWindowRect(emptyRuntime->window, &emptyRect) && emptyRect.right > emptyRect.left && emptyRect.bottom > emptyRect.top;
		POINT emptyPoint = { emptyRect.left + (emptyRect.right - emptyRect.left) / 2, emptyRect.top + (emptyRect.bottom - emptyRect.top) / 2 };
		if(emptyGeometry) ::ScreenToClient(tree.m_hWnd, &emptyPoint);
		if(emptyGeometry) tree.OnBegindrag(0, reinterpret_cast<LPNMHDR>(&dragEvent), dragEventHandled);
		if(emptyGeometry) tree.OnMouseMove(WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(emptyPoint.x, emptyPoint.y), moveHandled);
		const bool emptyMark = emptyGeometry && ::IsWindow(m_scriptTreeEmptyMarker) && ::IsWindowVisible(m_scriptTreeEmptyMarker) && ::GetParent(m_scriptTreeEmptyMarker) == emptyRuntime->window;
		const HWND emptyMarkerWindow = m_scriptTreeEmptyMarker;
		if(emptyGeometry) tree.OnMouseMove(WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(emptyPoint.x, emptyPoint.y), moveHandled);
		const bool emptyMarkStable = emptyMark && m_scriptTreeEmptyMarker == emptyMarkerWindow && ::IsWindow(emptyMarkerWindow);
		BOOL emptyCancelHandled = FALSE; if(emptyGeometry) tree.OnKeyDown(WM_KEYDOWN, VK_ESCAPE, 0, emptyCancelHandled);
		const bool emptyMarkCanceled = emptyMarkStable && emptyCancelHandled && !::IsWindow(emptyMarkerWindow) && m_scriptTreeEmptyMarker == NULL && emptyRuntime->definition.items.empty();
		if(emptyGeometry) tree.OnBegindrag(0, reinterpret_cast<LPNMHDR>(&dragEvent), dragEventHandled);
		if(emptyGeometry) tree.OnMouseMove(WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(emptyPoint.x, emptyPoint.y), moveHandled);
		BOOL emptyDropHandled = FALSE; if(emptyGeometry) tree.OnLButtonUp(WM_LBUTTONUP, 0, MAKELPARAM(emptyPoint.x, emptyPoint.y), emptyDropHandled);
		emptyRuntime = m_scriptToolbars.Find(emptyTarget.id);
		const bool emptyDrop = emptyGeometry && emptyDropHandled && emptyRuntime != NULL && emptyRuntime->definition.items.size() == 3 &&
			emptyRuntime->definition.items[0].scriptUid == uidA && emptyRuntime->definition.items[1].scriptUid == uidB && emptyRuntime->definition.items[2].scriptUid == uidC;
		const bool removeAction = tree.SelectedScriptsAreAllFavorites();
		const bool favoritesRemoved = removeAction && tree.ExecuteScriptPopupCommand(NavigationPopupToggleFavorite) &&
			!tree.IsFavoriteScript(uidA) && !tree.IsFavoriteScript(uidB) && !tree.IsFavoriteScript(uidC);
		const bool passed = initialized && folderNameExcluded && filenameMatch && threeSelected && rightClickPreserves && keyboardContextPreserves && unsafeDisabled && favoritesAdded && mixedFavoriteAdd && dedicatedImage && iconLightDark && virtualNodesExcluded && duplicateRepresentation && singleMenuDirect && multiMenuNamed && invalidRejected && toolbarOrder && noDuplicates && toolbarPersisted && insertedAtPosition && insertedPersisted && hiddenDropRejected && dragMark && dragSwitched && dragCanceled && dragCaptureCanceled && dragOutsideCanceled && dragDropped && dragPersisted && differentRows && betweenCaptured && betweenNoDuplicate && shiftMarker && shiftMarkerCleared && altClickSafe && altInsideSafe && altEscapeSafe && altCaptureSafe && altReleasedSafe && altDelete && altPersisted && altMarker && altImage && emptyGeometry && emptyMark && emptyMarkStable && emptyMarkCanceled && emptyDrop && favoritesRemoved;
		CStringA dragReport; dragReport.Format("drag-geometry=%d\ndrag-hidden-rejected=%d\ndrag-mark=%d\ndrag-switched=%d\ndrag-canceled=%d\ndrag-capture-canceled=%d\ndrag-outside-canceled=%d\ndrag-dropped=%d\ndrag-persisted=%d\n", dragGeometry, hiddenDropRejected, dragMark, dragSwitched, dragCanceled, dragCaptureCanceled, dragOutsideCanceled, dragDropped, dragPersisted);
		dragReport.AppendFormat("drag-different-rows=%d\ndrag-row-y=%ld,%ld\ndrag-between-marker=%d\ndrag-between-drop=%d\ndrag-between-no-duplicate=%d\n", differentRows, firstRow.top, secondRow.top, betweenMarked, betweenDropped, betweenNoDuplicate);
		CStringA emptyReport; emptyReport.Format("drag-empty-geometry=%d\ndrag-empty-mark=%d\ndrag-empty-mark-stable=%d\ndrag-empty-canceled=%d\ndrag-empty-drop=%d\n", emptyGeometry, emptyMark, emptyMarkStable, emptyMarkCanceled, emptyDrop); dragReport += emptyReport;
		dragReport.AppendFormat("alt-click-safe=%d\nalt-inside-safe=%d\nalt-escape-safe=%d\nalt-capture-safe=%d\nalt-released-safe=%d\nalt-delete=%d\nalt-persisted=%d\nalt-marker=%d\nalt-image=%d\n", altClickSafe, altInsideSafe, altEscapeSafe, altCaptureSafe, altReleasedSafe, altDelete, altPersisted, altMarker, altImage);
		dragReport.AppendFormat("shift-marker=%d\nshift-marker-cleared=%d\n", shiftMarker, shiftMarkerCleared);
		CStringA report; report.Format("phase=navigation-scripts-multiselect\nfolder-name-excluded=%d\nfilename-match=%d\nthree-selected=%d\nright-click-preserves=%d\nkeyboard-context-preserves=%d\nunsafe-disabled=%d\nfavorites-added=%d\nmixed-favorite-add=%d\ndedicated-image=%d\nicon-light-dark=%d\nvirtual-nodes-excluded=%d\nduplicate-representation=%d\nsingle-menu-direct=%d\nmulti-menu-named=%d\ninvalid-rejected=%d\ntoolbar-order=%d\nno-duplicates=%d\ntoolbar-persisted=%d\ninsert-position=%d\ninsert-persisted=%d\nremove-action=%d\nfavorites-removed=%d\nresult=%s\n",
			folderNameExcluded, filenameMatch, threeSelected, rightClickPreserves, keyboardContextPreserves, unsafeDisabled, favoritesAdded, mixedFavoriteAdd, dedicatedImage, iconLightDark, virtualNodesExcluded, duplicateRepresentation, singleMenuDirect, multiMenuNamed, invalidRejected, toolbarOrder, noDuplicates, toolbarPersisted, insertedAtPosition, insertedPersisted, removeAction, favoritesRemoved, passed ? "pass" : "fail");
		report += dragReport; WritePortableStateTestText(reportPath, report); PostMessage(WM_CLOSE); return;
	}
	if(navigationSearchFavoritesRuntime)
	{
		_Settings.SetScriptsFolder(scriptsDirectory, true);
		_Settings.SetFavoriteScripts(CString(), true);
		const bool initialized = InitializeScripts();
		const bool dashFileAtStart = ::GetFileAttributes(scriptsDirectory + L"02_Чистка\\Dash.js") != INVALID_FILE_ATTRIBUTES;
		const int catalogAtStart = m_scripts.Menu().Count();
		RefreshNavigationScriptTree();
		if(!m_document_tree.m_tree.m_tree.IsScriptMode()) m_document_tree.m_tree.ToggleScriptMode();
		CTreeView& tree = m_document_tree.m_tree.m_tree;
		const bool searchVisible = m_document_tree.m_tree.IsScriptSearchVisible() && ::IsWindow(m_document_tree.m_tree.ScriptSearchWindow());
		HTREEITEM registerFolder = tree.FindScriptTreeItem(L"01_регистр");
		if(registerFolder != NULL) tree.Expand(registerFolder, TVE_EXPAND);
		const UINT discoveryBefore = m_scripts.DiscoveryCount();
		::SetWindowText(m_document_tree.m_tree.ScriptSearchWindow(), L"CASE");
		const bool caseInsensitive = tree.ScriptTreeNodeCount() == 2 && tree.FindScriptTreeItem(L"01_регистр/case.js") != NULL;
		::SetWindowText(m_document_tree.m_tree.ScriptSearchWindow(), L"чистка");
		const bool folderNameExcluded = tree.ScriptTreeNodeCount() == 0 && tree.FindScriptTreeItem(L"02_чистка/cleanup.js") == NULL && tree.FindScriptTreeItem(L"02_чистка/dash.js") == NULL;
		::SetWindowText(m_document_tree.m_tree.ScriptSearchWindow(), L"dash");
		const CString filterAtSearch(tree.ScriptFilter());
		const size_t filteredCount = tree.ScriptTreeNodeCount();
		const bool filteredFolder = tree.FindScriptTreeItem(L"02_чистка") != NULL;
		const bool filteredDash = tree.FindScriptTreeItem(L"02_чистка/dash.js") != NULL;
		const bool filtered = tree.ScriptFilter() == L"dash" && tree.ScriptTreeNodeCount() == 2 &&
			tree.FindScriptTreeItem(L"02_чистка") != NULL && tree.FindScriptTreeItem(L"02_чистка/dash.js") != NULL &&
			tree.FindScriptTreeItem(L"01_регистр") == NULL && tree.FindScriptTreeItem(L"tables.js") == NULL &&
			m_scripts.DiscoveryCount() == discoveryBefore;
		HTREEITEM folder = tree.FindScriptTreeItem(L"02_чистка");
		const bool expanded = folder != NULL && (tree.GetItemState(folder, TVIS_EXPANDED) & TVIS_EXPANDED) != 0;
		const CString addedPath = scriptsDirectory + L"02_Чистка\\DashExtra.js";
		const bool addedFile = WritePortableStateTestText(addedPath, "function Run() { /* added */ }\n");
		const bool addedReload = addedFile && InitializeScripts();
		if(addedReload) RefreshNavigationScriptTree();
		const bool liveAdded = addedReload && tree.ScriptFilter() == L"dash" && tree.ScriptTreeNodeCount() == 3 && tree.FindScriptTreeItem(L"02_чистка/dashextra.js") != NULL;
		const bool deletedFile = addedFile && ::DeleteFile(addedPath) != FALSE;
		const bool deletedReload = deletedFile && InitializeScripts();
		if(deletedReload) RefreshNavigationScriptTree();
		const bool liveRemoved = deletedReload && tree.ScriptTreeNodeCount() == 2 && tree.FindScriptTreeItem(L"02_чистка/dashextra.js") == NULL;
		::SendMessage(m_document_tree.m_tree.ScriptSearchWindow(), WM_KEYDOWN, VK_ESCAPE, 0);
		const size_t clearedCount = tree.ScriptTreeNodeCount();
		registerFolder = tree.FindScriptTreeItem(L"01_регистр");
		const bool cleared = tree.ScriptFilter().IsEmpty() && tree.ScriptTreeNodeCount() == 7 && tree.FindScriptTreeItem(L"tables.js") != NULL &&
			registerFolder != NULL && (tree.GetItemState(registerFolder, TVIS_EXPANDED) & TVIS_EXPANDED) != 0;
		::SendMessage(m_document_tree.m_tree.ScriptSearchWindow(), WM_KEYDOWN, VK_ESCAPE, 0);
		const bool escapeFocus = ::GetFocus() == tree.m_hWnd;
		HTREEITEM dash = tree.FindScriptTreeItem(L"02_чистка/dash.js");
		CString dashUid;
		for(int index = 0; index < m_scripts.Menu().Count(); ++index)
			if(m_scripts.Menu().Item(index).relativePath == L"02_чистка/dash.js") dashUid = m_scripts.Menu().Item(index).uid;
		tree.SelectItem(dash);
		const bool favorite = dash != NULL && !dashUid.IsEmpty() && tree.ExecuteScriptPopupCommand(NavigationPopupToggleFavorite) &&
			tree.IsFavoriteScript(dashUid) && tree.FavoriteScriptTreeItem(dashUid) != NULL && _Settings.GetFavoriteScripts().Find(dashUid) >= 0;
		::SetWindowText(m_document_tree.m_tree.ScriptSearchWindow(), L"dash");
		HTREEITEM localizedFolder = tree.FindScriptTreeItem(L"02_чистка");
		HTREEITEM localizedDash = tree.FindScriptTreeItem(L"02_чистка/dash.js");
		if(localizedFolder != NULL) tree.Expand(localizedFolder, TVE_EXPAND);
		if(localizedDash != NULL) tree.SelectItem(localizedDash);
		const HTREEITEM localizedGroup = tree.FavoriteGroupItem();
		const size_t localizedNodeCount = tree.ScriptTreeNodeCount();
		const UINT localizedDiscoveryCount = m_scripts.DiscoveryCount();
		const CString localizedFavorites(_Settings.GetFavoriteScripts());
		const DWORD originalLanguage = _Settings.GetInterfaceLanguageID();
		auto checkLocalizedScripts = [&](DWORD language, LPCWSTR locale, LPCWSTR cue, LPCWSTR groupText) {
			_Settings.SetInterfaceLanguage(language);
			FbePublishRuntimeLocaleName(locale); FbeResetRuntimeLocalization(); RefreshLocalizedMainFrameUi();
			wchar_t actualCue[128] = {}, actualGroup[128] = {}, searchText[128] = {};
			const HWND search = m_document_tree.m_tree.ScriptSearchWindow();
			const bool cueRead = ::SendMessage(search, EM_GETCUEBANNER, reinterpret_cast<WPARAM>(actualCue), _countof(actualCue)) != FALSE;
			::GetWindowText(search, searchText, _countof(searchText));
			if(localizedGroup != NULL) tree.GetItemText(localizedGroup, actualGroup, _countof(actualGroup));
			return cueRead && wcscmp(actualCue, cue) == 0 && wcscmp(actualGroup, groupText) == 0 &&
				wcscmp(searchText, L"dash") == 0 && tree.ScriptFilter() == L"dash" &&
				tree.FavoriteGroupItem() == localizedGroup && tree.ScriptTreeNodeCount() == localizedNodeCount &&
				tree.FindScriptTreeItem(L"02_чистка") == localizedFolder && tree.FindScriptTreeItem(L"02_чистка/dash.js") == localizedDash &&
				tree.GetSelectedItem() == localizedDash && (tree.GetItemState(localizedFolder, TVIS_EXPANDED) & TVIS_EXPANDED) != 0 &&
				tree.IsFavoriteScript(dashUid) && _Settings.GetFavoriteScripts() == localizedFavorites &&
				m_scripts.DiscoveryCount() == localizedDiscoveryCount;
		};
		const bool localizationReady = favorite && localizedGroup != NULL && localizedFolder != NULL && localizedDash != NULL;
		const bool localizedRussian = localizationReady && checkLocalizedScripts(FBE_INTERFACE_LANGUAGE_RUSSIAN, L"ru-RU", L"Найти скрипт...", L"Избранное");
		const bool localizedEnglish = localizationReady && checkLocalizedScripts(FBE_INTERFACE_LANGUAGE_ENGLISH, L"en-US", L"Find script...", L"Favorites");
		const bool localizedRussianAgain = localizationReady && checkLocalizedScripts(FBE_INTERFACE_LANGUAGE_RUSSIAN, L"ru-RU", L"Найти скрипт...", L"Избранное");
		const bool localizedWithoutRebuild = localizedRussian && localizedEnglish && localizedRussianAgain;
		_Settings.SetInterfaceLanguage(originalLanguage);
		FbePublishRuntimeLocaleName(_Settings.GetInterfaceLocaleName()); FbeResetRuntimeLocalization(); RefreshLocalizedMainFrameUi();
		const bool reloaded = InitializeScripts() && (RefreshNavigationScriptTree(), tree.FavoriteScriptTreeItem(dashUid) != NULL);
		const CString oldPath = scriptsDirectory + L"02_Чистка\\Dash.js";
		const CString renamedPath = scriptsDirectory + L"02_Чистка\\DashRenamed.js";
		const bool moved = ::MoveFile(oldPath, renamedPath) != FALSE;
		const bool renameReloaded = moved && InitializeScripts();
		if(renameReloaded) RefreshNavigationScriptTree();
		const bool renamed = renameReloaded && tree.IsFavoriteScript(dashUid) && tree.FavoriteScriptTreeItem(dashUid) != NULL &&
			tree.FindScriptTreeItem(L"02_чистка/dashrenamed.js") != NULL;
		const CString removedPath = diagnosticsDirectory + L"dash-removed.tmp";
		const bool removedFile = moved && ::MoveFile(renamedPath, removedPath) != FALSE;
		const bool removeReloaded = removedFile && InitializeScripts();
		if(removeReloaded) RefreshNavigationScriptTree();
		const bool removed = removeReloaded && tree.IsFavoriteScript(dashUid) && tree.FavoriteScriptTreeItem(dashUid) == NULL &&
			tree.FindScriptTreeItem(L"02_чистка/dashrenamed.js") == NULL;
		const bool restoredFile = removedFile && ::MoveFile(removedPath, renamedPath) != FALSE;
		const bool restoreReloaded = restoredFile && InitializeScripts();
		if(restoreReloaded) RefreshNavigationScriptTree();
		const bool restored = restoreReloaded && tree.IsFavoriteScript(dashUid) && tree.FavoriteScriptTreeItem(dashUid) != NULL;
		_Settings.SetFavoriteScripts(_Settings.GetFavoriteScripts() + L"broken favorite row\n", true);
		const InterfaceTheme originalTheme = ThemeManager::GetSelectedTheme();
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_LIGHT);
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
		const bool lightSearch = !ThemeManager::IsDark() && m_document_tree.m_tree.IsScriptSearchVisible();
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK);
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
		const bool darkSearch = ThemeManager::IsDark() && m_document_tree.m_tree.IsScriptSearchVisible();
		ThemeManager::SetSelectedTheme(originalTheme);
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
		const bool themes = lightSearch && darkSearch;
		CString catalogPaths;
		for(int index = 0; index < m_scripts.Menu().Count(); ++index) catalogPaths += m_scripts.Menu().Item(index).relativePath + L";";
		m_document_tree.m_tree.ToggleScriptMode();
		const bool hidden = !m_document_tree.m_tree.IsScriptSearchVisible();
		m_document_tree.m_tree.ToggleScriptMode();
		const bool visibleAgain = m_document_tree.m_tree.IsScriptSearchVisible() && tree.FavoriteScriptTreeItem(dashUid) != NULL;
		const bool dpi = UiMetrics::ScaleForDpi(26, 96) == 26 && UiMetrics::ScaleForDpi(26, 192) == 52;
		const bool passed = initialized && searchVisible && caseInsensitive && folderNameExcluded && filtered && expanded && liveAdded && liveRemoved && cleared && escapeFocus && favorite && localizedWithoutRebuild && reloaded && renamed && removed && restored && themes && hidden && visibleAgain && dpi;
		CStringA report; report.Format("phase=navigation-search-favorites\nscripts-directory=%s\ncatalog-paths=%s\ndash-file-at-start=%d\ncatalog-at-start=%d\nsearch-visible=%d\ncase-insensitive=%d\nfolder-name-excluded=%d\nescape-focus=%d\nfilter-at-search=%s\nfiltered-count=%u\nfiltered-folder=%d\nfiltered-dash=%d\ncleared-count=%u\ndash-uid=%s\nfiltered=%d\nexpanded=%d\nlive-added=%d\nlive-removed=%d\ncleared=%d\nfavorite=%d\nlocale-ru=%d\nlocale-en=%d\nlocale-ru-again=%d\nlocale-preserved=%d\nreload=%d\nrename=%d\nremove=%d\nrestore=%d\nthemes=%d\nmode-switch=%d\ndpi-metrics=%d\nresult=%s\n",
			static_cast<LPCSTR>(CW2A(scriptsDirectory, CP_UTF8)), static_cast<LPCSTR>(CW2A(catalogPaths, CP_UTF8)), dashFileAtStart, catalogAtStart, searchVisible, caseInsensitive, folderNameExcluded, escapeFocus, static_cast<LPCSTR>(CW2A(filterAtSearch, CP_UTF8)), static_cast<unsigned>(filteredCount), filteredFolder, filteredDash, static_cast<unsigned>(clearedCount), static_cast<LPCSTR>(CW2A(dashUid, CP_UTF8)), filtered, expanded, liveAdded, liveRemoved, cleared, favorite, localizedRussian, localizedEnglish, localizedRussianAgain, localizedWithoutRebuild, reloaded, renamed, removed, restored, themes, hidden && visibleAgain, dpi, passed ? "pass" : "fail");
		WritePortableStateTestText(reportPath, report); PostMessage(WM_CLOSE); return;
	}
	if(navigationScriptsRuntime)
	{
		_Settings.SetScriptsFolder(scriptsDirectory, true);
		_Settings.SetDocumentTreeScripts(true, true);
		const bool initialized = InitializeScripts();
		// The probe is executed during startup, before a command-line document
		// finishes its usual view activation.  Exercise the normal design-view
		// script command rather than the intentional source-view rejection.
		m_editor_view_state.Reset(EditorView::Body, EditorView::Description);
		RefreshNavigationScriptTree();
		CTreeView& tree = m_document_tree.m_tree.m_tree;
		if(tree.IsScriptMode()) m_document_tree.m_tree.ToggleScriptMode();
		else if(_Settings.DocumentTreeScripts()) { m_document_tree.m_tree.ToggleScriptMode(); m_document_tree.m_tree.ToggleScriptMode(); }
		RECT title = {}, modeButton = {}, closeButton = {}; int initialImage = -1; UINT initialCommand = 0;
		const bool modeButtonReady = !tree.IsScriptMode() && !_Settings.DocumentTreeScripts() && m_document_tree.m_tree.IsModeSelectorVisible() && m_document_tree.m_tree.IsStructuralToolbarVisible() && m_document_tree.GetModeButtonProbe(title, modeButton, closeButton, initialImage, initialCommand) && initialImage == 0 && initialCommand == ID_DOCUMENT_TREE_MODE_SCRIPTS;
		CString viewBarText; int viewBarWidth = 0, viewBarMeasuredWidth = 0, viewBarPadding = 0, viewBarHeight = 0, viewBarMinimumHeight = 0;
		const CString expectedViewBarText = FbeLoadRuntimeString(IDS_DOCTREE_MENU_ELEMENTS);
		const bool viewBarElements = m_document_tree.m_tree.GetViewBarElementProbe(viewBarText, viewBarWidth, viewBarMeasuredWidth, viewBarPadding, viewBarHeight, viewBarMinimumHeight) &&
			viewBarText == expectedViewBarText && viewBarWidth >= viewBarMeasuredWidth + viewBarPadding && viewBarHeight >= viewBarMinimumHeight;
		m_document_tree.m_tree.ToggleScriptMode();
		RECT scriptsTitle = {}, scriptsButton = {}, scriptsClose = {}; int scriptsImage = -1; UINT scriptsCommand = 0;
		const bool switchedScripts = tree.IsScriptMode() && _Settings.DocumentTreeScripts() && !m_document_tree.m_tree.IsModeSelectorVisible() && !m_document_tree.m_tree.IsStructuralToolbarVisible() && m_document_tree.GetModeButtonProbe(scriptsTitle, scriptsButton, scriptsClose, scriptsImage, scriptsCommand) && scriptsImage == 1 && scriptsCommand == ID_DOCUMENT_TREE_MODE_STRUCTURE;
		m_document_tree.m_tree.ToggleScriptMode();
		RECT structureTitle = {}, structureButton = {}, structureClose = {}; int structureImage = -1; UINT structureCommand = 0;
		const bool switchedStructure = !tree.IsScriptMode() && !_Settings.DocumentTreeScripts() && m_document_tree.m_tree.IsModeSelectorVisible() && m_document_tree.m_tree.IsStructuralToolbarVisible() && m_document_tree.GetModeButtonProbe(structureTitle, structureButton, structureClose, structureImage, structureCommand) && structureImage == 0 && structureCommand == ID_DOCUMENT_TREE_MODE_SCRIPTS;
		m_document_tree.m_tree.ToggleScriptMode();
		HTREEITEM folderA = tree.FindScriptTreeItem(L"foldera");
		HTREEITEM child = tree.FindScriptTreeItem(L"foldera/child.js");
		const HTREEITEM folderB = tree.FindScriptTreeItem(L"foldera/folderb");
		const HTREEITEM deep = tree.FindScriptTreeItem(L"foldera/folderb/deep.js");
		const HTREEITEM root = tree.FindScriptTreeItem(L"root.js");
		const bool hierarchy = folderA != NULL && child != NULL && folderB != NULL && deep != NULL && root != NULL &&
			tree.HasScriptTreeParent(L"foldera/child.js", L"foldera") && tree.HasScriptTreeParent(L"foldera/folderb/deep.js", L"foldera/folderb") && tree.ScriptTreeNodeCount() == 5;
		const bool visualMapping = tree.ScriptTreeImage(root) >= 0 && tree.ScriptTreeImage(folderA) >= 0 && tree.ScriptTreeImage(child) >= 0 && tree.ScriptTreeImage(folderB) >= 0 && tree.ScriptTreeImage(deep) >= 0 && tree.ScriptImageList() != tree.StructuralImageList();
		int scriptImageSize = 0, scriptItemHeight = 0, scriptIndent = 0; bool legacyExpanders = false;
		const UINT scriptDpi = UiMetrics::DpiForWindow(tree.m_hWnd);
		const int scriptIconSize = _Settings.GetScriptIconSize();
		const auto expectedScriptRow = [&](UINT dpi) {
			const int height = UiMetrics::ScaleForDpi(scriptIconSize + 4, dpi);
			// Win32 rounds odd row heights down unless TVS_NONEVENHEIGHT is set.
			return (tree.GetStyle() & TVS_NONEVENHEIGHT) != 0 ? height : height & ~1;
		};
		const int expectedImageSize = UiMetrics::ScaleForDpi(scriptIconSize, scriptDpi);
		const bool scriptMetrics = tree.GetScriptTreeMetrics(scriptImageSize, scriptItemHeight, scriptIndent, legacyExpanders) &&
			scriptImageSize == expectedImageSize && scriptItemHeight == expectedScriptRow(scriptDpi) &&
			scriptIndent == UiMetrics::ScaleForDpi((std::max)(20, scriptIconSize), scriptDpi) && legacyExpanders;
		const HWND bottomToolbar = m_document_tree.m_tree.BottomToolbarWindow();
		const UINT bottomCommands[] = { ID_DT_RIGHT_ONE, ID_DT_RIGHT_SMART, ID_DT_LEFT, ID_DT_MERGE, ID_DT_DELETE };
		bool bottomCommandsPreserved = ::SendMessage(bottomToolbar, TB_BUTTONCOUNT, 0, 0) == _countof(bottomCommands) &&
			::SendMessage(bottomToolbar, TB_GETTOOLTIPS, 0, 0) != 0;
		for(size_t index = 0; index < _countof(bottomCommands); ++index)
		{
			TBBUTTON item = {};
			bottomCommandsPreserved = bottomCommandsPreserved && ::SendMessage(bottomToolbar, TB_GETBUTTON, index, reinterpret_cast<LPARAM>(&item)) &&
				item.idCommand == static_cast<int>(bottomCommands[index]);
		}
		int bottomImageWidth = 0, bottomImageHeight = 0;
		const HIMAGELIST bottomImages = reinterpret_cast<HIMAGELIST>(::SendMessage(bottomToolbar, TB_GETIMAGELIST, 0, 0));
		const LRESULT bottomButtonSize = ::SendMessage(bottomToolbar, TB_GETBUTTONSIZE, 0, 0);
		const bool bottomCompact = bottomImages != NULL && ::ImageList_GetIconSize(bottomImages, &bottomImageWidth, &bottomImageHeight) &&
			bottomImageWidth == ToolbarFactory::CommandToolbarImageSize(scriptDpi) && bottomImageHeight == bottomImageWidth &&
			HIWORD(bottomButtonSize) >= bottomImageHeight + UiMetrics::ScaleForDpi(4, scriptDpi);
		bool dpiMatrix = true, dpiIconAlpha = true, narrowToolbar = true;
		int narrowRowsObserved = 0, narrowMaxRight = 0, narrowWidthObserved = 0, toolbarWidthObserved = 0, wrapFlagsObserved = 0;
		const UINT panelDpis[] = { 96, 120, 144, 168, 192 };
		RECT originalPanel = {}; ::GetWindowRect(m_document_tree.m_tree, &originalPanel);
		const int panelHeight = originalPanel.bottom - originalPanel.top;
		const int panelWidth = originalPanel.right - originalPanel.left;
		for(UINT dpi : panelDpis)
		{
			narrowMaxRight = 0; wrapFlagsObserved = 0;
			m_document_tree.m_tree.UpdateDpiMetrics(dpi);
			int image = 0, row = 0, indent = 0; bool expanders = false;
		const int expected = UiMetrics::ScaleForDpi(scriptIconSize, dpi);
		const int toolbarIconSize = ToolbarFactory::CommandToolbarImageSize(dpi);
			int toolbarImageWidth = 0, toolbarImageHeight = 0;
			const HWND toolbar = m_document_tree.m_tree.BottomToolbarWindow();
			const HIMAGELIST toolbarImages = reinterpret_cast<HIMAGELIST>(::SendMessage(toolbar, TB_GETIMAGELIST, 0, 0));
			const LRESULT buttonSize = ::SendMessage(toolbar, TB_GETBUTTONSIZE, 0, 0);
			RECT search = {}; ::GetWindowRect(m_document_tree.m_tree.ScriptSearchWindow(), &search);
			dpiMatrix = dpiMatrix && tree.GetScriptTreeMetrics(image, row, indent, expanders) &&
				image == expected && row == expectedScriptRow(dpi) && indent == UiMetrics::ScaleForDpi((std::max)(20, scriptIconSize), dpi) &&
				::ImageList_GetIconSize(toolbarImages, &toolbarImageWidth, &toolbarImageHeight) &&
				toolbarImageWidth == toolbarIconSize && toolbarImageHeight == toolbarIconSize &&
				LOWORD(buttonSize) >= toolbarIconSize + UiMetrics::ScaleForDpi(7, dpi) &&
				HIWORD(buttonSize) >= toolbarIconSize + UiMetrics::ScaleForDpi(7, dpi) &&
				search.bottom - search.top == UiMetrics::ScaleForDpi(26, dpi);
			for(COLORREF background : { RGB(255, 255, 255), RGB(32, 32, 32) })
			{
				BITMAPINFO info = {}; info.bmiHeader.biSize = sizeof(info.bmiHeader);
				info.bmiHeader.biWidth = expected; info.bmiHeader.biHeight = -expected;
				info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32;
				HBITMAP bitmap = ::CreateDIBSection(NULL, &info, DIB_RGB_COLORS, NULL, NULL, 0);
				HDC dc = bitmap != NULL ? ::CreateCompatibleDC(NULL) : NULL;
				if(dc == NULL) { if(bitmap != NULL) ::DeleteObject(bitmap); dpiIconAlpha = false; continue; }
				HGDIOBJ previous = ::SelectObject(dc, bitmap);
				RECT bounds = { 0, 0, expected, expected };
				HBRUSH fill = ::CreateSolidBrush(background); ::FillRect(dc, &bounds, fill); ::DeleteObject(fill);
				const bool drawn = ::ImageList_Draw(tree.ScriptImageList(), tree.FavoriteImageIndex(), dc, 0, 0, ILD_TRANSPARENT) != FALSE;
				dpiIconAlpha = dpiIconAlpha && drawn && ::GetPixel(dc, expected / 2, expected / 2) != background &&
					::GetPixel(dc, 0, 0) == background;
				::SelectObject(dc, previous); ::DeleteDC(dc); ::DeleteObject(bitmap);
			}
			const int narrowWidth = static_cast<int>(LOWORD(buttonSize)) * 2 + UiMetrics::ScaleForDpi(2, dpi);
			::SetWindowPos(m_document_tree.m_tree, NULL, 0, 0, narrowWidth, panelHeight, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
			const int buttonCount = static_cast<int>(::SendMessage(toolbar, TB_BUTTONCOUNT, 0, 0));
			const int rows = static_cast<int>(::SendMessage(toolbar, TB_GETROWS, 0, 0));
			narrowRowsObserved = rows; narrowWidthObserved = narrowWidth;
			RECT toolbarBounds = {}; ::GetWindowRect(toolbar, &toolbarBounds); toolbarWidthObserved = toolbarBounds.right - toolbarBounds.left;
			for(int first = 0; first < buttonCount; ++first)
			{
				RECT firstRect = {}; ::SendMessage(toolbar, TB_GETITEMRECT, first, reinterpret_cast<LPARAM>(&firstRect));
				TBBUTTON current = {}; ::SendMessage(toolbar, TB_GETBUTTON, first, reinterpret_cast<LPARAM>(&current));
				if(current.fsState & TBSTATE_WRAP) wrapFlagsObserved |= 1 << first;
				narrowMaxRight = (std::max)(narrowMaxRight, static_cast<int>(firstRect.right));
				narrowToolbar = narrowToolbar && firstRect.left >= 0 && firstRect.right <= narrowWidth && firstRect.bottom > firstRect.top;
				for(int second = first + 1; second < buttonCount; ++second)
				{
					RECT secondRect = {}; ::SendMessage(toolbar, TB_GETITEMRECT, second, reinterpret_cast<LPARAM>(&secondRect));
					RECT overlap = {};
					narrowToolbar = narrowToolbar && !::IntersectRect(&overlap, &firstRect, &secondRect);
				}
			}
			narrowToolbar = narrowToolbar && rows >= 3;
			::SetWindowPos(m_document_tree.m_tree, NULL, 0, 0, panelWidth, panelHeight, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
		}
		m_document_tree.m_tree.UpdateDpiMetrics(scriptDpi);
		m_document_tree.m_tree.ToggleScriptMode();
		const LRESULT visibleButtonSize = ::SendMessage(bottomToolbar, TB_GETBUTTONSIZE, 0, 0);
		const int visibleNarrowWidth = static_cast<int>(LOWORD(visibleButtonSize)) * 2 + UiMetrics::ScaleForDpi(2, scriptDpi);
		::SetWindowPos(m_document_tree.m_tree, NULL, 0, 0, visibleNarrowWidth, panelHeight, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
		RECT visibleToolbar = {}, visiblePanel = {};
		::GetWindowRect(bottomToolbar, &visibleToolbar);
		::GetWindowRect(m_document_tree.m_tree, &visiblePanel);
		const bool visibleNarrowToolbar = m_document_tree.m_tree.IsStructuralToolbarVisible() &&
			::SendMessage(bottomToolbar, TB_GETROWS, 0, 0) >= 3 &&
			visibleToolbar.right <= visiblePanel.right && visibleToolbar.bottom <= visiblePanel.bottom;
		narrowToolbar = narrowToolbar && visibleNarrowToolbar;
		::SetWindowPos(m_document_tree.m_tree, NULL, 0, 0, panelWidth, panelHeight, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
		m_document_tree.m_tree.ToggleScriptMode();
		std::vector<ScriptDescriptor> reverseCatalog = m_scripts.Menu().Items(); std::vector<ScriptTreeVisual> reverseVisuals;
		for(int index = 0; index < m_scripts.Menu().Count(); ++index) { ScriptTreeVisual visual; visual.icon = m_scripts.Menu().VisualAt(index).icon; visual.bitmap = m_scripts.Menu().VisualAt(index).bitmap; reverseVisuals.push_back(visual); }
		std::reverse(reverseCatalog.begin(), reverseCatalog.end()); std::reverse(reverseVisuals.begin(), reverseVisuals.end());
		tree.SetScriptCatalog(reverseCatalog, reverseVisuals, std::vector<ScriptTreeToolbarTarget>(), std::function<bool(const std::vector<CString>&, const CString&)>(), std::function<void(const CString&)>(), std::function<void(UINT)>());
		const bool unorderedHierarchy = tree.HasScriptTreeParent(L"foldera/child.js", L"foldera") && tree.HasScriptTreeParent(L"foldera/folderb/deep.js", L"foldera/folderb") && tree.ScriptTreeNodeCount() == 5;
		const bool refreshedImageListBound = tree.GetImageList(TVSIL_NORMAL) == tree.ScriptImageList();
		RefreshNavigationScriptTree();
		const int imagesBefore = tree.ScriptImageCount(); RefreshNavigationScriptTree(); RefreshNavigationScriptTree(); tree.SetScriptMode(false); tree.SetScriptMode(true); const bool imagesStable = tree.ScriptImageCount() == imagesBefore;
		// The fixture scripts deliberately have no UI body.  Probe navigation
		// dispatch without asynchronously executing one while startup closes.
		std::vector<ScriptDescriptor> commandCatalog = m_scripts.Menu().Items(); std::vector<ScriptTreeVisual> commandVisuals; std::vector<ScriptTreeToolbarTarget> commandTargets;
		for(int index = 0; index < m_scripts.Menu().Count(); ++index) { ScriptTreeVisual visual; visual.icon = m_scripts.Menu().VisualAt(index).icon; visual.bitmap = m_scripts.Menu().VisualAt(index).bitmap; commandVisuals.push_back(visual); }
		for(size_t index = 0; index < m_scriptToolbars.Items().size(); ++index) { ScriptTreeToolbarTarget target; target.id = m_scriptToolbars.Items()[index].definition.id; target.name = m_scriptToolbars.Items()[index].definition.name; commandTargets.push_back(target); }
		tree.SetScriptCatalog(commandCatalog, commandVisuals, commandTargets, [this](const std::vector<CString>& uids, const CString& id) { return AddScriptsToToolbar(uids, id); }, std::function<void(const CString&)>(), [this](UINT commandId) { for(int index = 0; index < m_scripts.Menu().Count(); ++index) if(!m_scripts.Menu().Item(index).isFolder && m_scripts.Menu().Item(index).commandId == static_cast<int>(commandId)) { m_scripts.SetLastScript(m_scripts.Menu().Item(index)); break; } });
		folderA = tree.FindScriptTreeItem(L"foldera"); child = tree.FindScriptTreeItem(L"foldera/child.js"); const HTREEITEM refreshedRoot = tree.FindScriptTreeItem(L"root.js"); const HTREEITEM refreshedDeep = tree.FindScriptTreeItem(L"foldera/folderb/deep.js");
		m_scripts.ClearLastScript(); tree.SelectItem(child); BOOL handled = FALSE; tree.OnKeyDown(WM_KEYDOWN, VK_RETURN, 0, handled);
		const ScriptDescriptor* ran = m_scripts.LastScript(); const bool enterRuns = handled && ran != NULL && ran->relativePath == L"foldera/child.js";
		CTreeItem(folderA, &tree).Expand(TVE_EXPAND); m_scripts.ClearLastScript(); CRect childRect; tree.GetItemRect(child, &childRect, TRUE); BOOL doubleClickHandled = FALSE; tree.OnDblClick(WM_LBUTTONDBLCLK, 0, MAKELPARAM(childRect.left + 2, childRect.top + 2), doubleClickHandled);
		ran = m_scripts.LastScript(); const bool doubleClickRuns = ran != NULL && ran->relativePath == L"foldera/child.js";
		m_scripts.ClearLastScript(); tree.SelectItem(folderA); handled = FALSE; tree.OnKeyDown(WM_KEYDOWN, VK_RETURN, 0, handled);
		const bool folderOnly = handled && m_scripts.LastScript() == NULL;
		NMTREEVIEW drag = {}; drag.itemNew.hItem = child; BOOL dragHandled = FALSE; tree.OnBegindrag(0, reinterpret_cast<LPNMHDR>(&drag), dragHandled);
		const bool dragGuarded = dragHandled && !tree.IsStructuralDragActive();
		BOOL cancelDragHandled = FALSE; tree.OnKeyDown(WM_KEYDOWN, VK_ESCAPE, 0, cancelDragHandled);
		const auto& discoveredScripts = m_scripts.Menu().Items();
		const auto rootScript = std::find_if(discoveredScripts.begin(), discoveredScripts.end(),
			[](const ScriptDescriptor& script) { return script.relativePath == L"root.js"; });
		RECT stockButton = {};
		const int stockCount = m_ScriptsToolbar.GetButtonCount();
		bool mainDrop = rootScript != discoveredScripts.end() && stockCount > 0 &&
			m_ScriptsToolbar.GetItemRect(0, &stockButton) != FALSE;
		if(mainDrop) {
			const CString uid = rootScript->uid;
			POINT point = { stockButton.left + 1, (stockButton.top + stockButton.bottom) / 2 };
			::ClientToScreen(m_ScriptsToolbar, &point);
			HandleScriptTreeDrag(0, point, {uid});
			TBINSERTMARK mark = {};
			m_ScriptsToolbar.SendMessage(TB_GETINSERTMARK, 0, reinterpret_cast<LPARAM>(&mark));
			HandleScriptTreeDrag(1, point, {uid});
			HandleScriptTreeDrag(1, point, {uid});
			const auto* main = m_scriptToolbars.Find(L"scripts-main");
			mainDrop = mark.iButton == 0 && !(mark.dwFlags & TBIMHT_AFTER) &&
				m_ScriptsToolbar.GetButtonCount() == stockCount + 1 && main && !main->definition.items.empty() &&
				main->definition.items.front().scriptUid == uid;
		}
		const UINT discoveryBefore = m_scripts.DiscoveryCount();
		std::vector<ScriptToolbarDefinition> previous = currentDefinitions(), changed = previous;
		ScriptToolbarDefinition targetA; targetA.id = L"navigation-runtime-toolbar-a"; targetA.name = L"Navigation runtime A"; targetA.visible = true; changed.push_back(targetA);
		ScriptToolbarDefinition targetB; targetB.id = L"navigation-runtime-toolbar"; targetB.name = L"Navigation runtime B"; targetB.visible = true; changed.push_back(targetB);
		const bool applied = ApplyScriptToolbarDefinitions(previous, changed);
		CString rootUid, deepUid; int childCommand = -1; bool bitmapOnlyChild = false; for(int index = 0; index < m_scripts.Menu().Count(); ++index) { if(m_scripts.Menu().Item(index).relativePath == L"root.js") rootUid = m_scripts.Menu().Item(index).uid; if(m_scripts.Menu().Item(index).relativePath == L"foldera/folderb/deep.js") deepUid = m_scripts.Menu().Item(index).uid; if(m_scripts.Menu().Item(index).relativePath == L"foldera/child.js") { childCommand = m_scripts.Menu().Item(index).commandId; const FbeScripts::VisualResource& visual = m_scripts.Menu().VisualAt(index); bitmapOnlyChild = visual.bitmap != NULL && visual.icon == NULL; } }
		// scripts-main is the first target; the two runtime-created panels follow it.
		tree.SelectItem(refreshedRoot); const bool rootAdded = applied && tree.ExecuteScriptPopupCommand(NavigationPopupAddToolbarBase + 1);
		tree.SelectItem(refreshedDeep); const bool deepAdded = rootAdded && tree.ExecuteScriptPopupCommand(NavigationPopupAddToolbarBase + 2);
		const bool toolbarAdded = rootAdded && deepAdded;
		PortableToolbarLayout persisted; bool uidPersisted = toolbarAdded && PortableToolbarStore::Load(persisted);
		bool rootUidPersisted = false, deepUidPersisted = false; for(size_t index = 0; uidPersisted && index < persisted.scriptToolbars.size(); ++index) { const ScriptToolbarDefinition& toolbar = persisted.scriptToolbars[index]; if(toolbar.id == targetA.id && !toolbar.items.empty()) rootUidPersisted = toolbar.items[0].scriptUid == rootUid; if(toolbar.id == targetB.id && !toolbar.items.empty()) deepUidPersisted = toolbar.items[0].scriptUid == deepUid; } uidPersisted = rootUidPersisted && deepUidPersisted;
		std::vector<ScriptToolbarDefinition> renamed = currentDefinitions(); for(size_t index = 0; index < renamed.size(); ++index) if(renamed[index].id == targetB.id) renamed[index].name = L"Navigation renamed";
		const bool targetRenamed = toolbarAdded && ApplyScriptToolbarDefinitions(currentDefinitions(), renamed) && tree.HasScriptToolbarTarget(targetB.id, L"Navigation renamed");
		std::vector<ScriptToolbarDefinition> deleted = currentDefinitions(); ScriptToolbarDefinition temporary; temporary.id = L"navigation-delete-toolbar"; temporary.name = L"Navigation delete"; deleted.push_back(temporary);
		const bool temporaryAdded = targetRenamed && ApplyScriptToolbarDefinitions(currentDefinitions(), deleted) && tree.HasScriptToolbarTarget(temporary.id, temporary.name);
		deleted = currentDefinitions(); for(std::vector<ScriptToolbarDefinition>::iterator index = deleted.begin(); index != deleted.end(); ++index) if(index->id == temporary.id) { deleted.erase(index); break; }
		std::vector<ScriptToolbarDefinition> withoutA = currentDefinitions(); for(std::vector<ScriptToolbarDefinition>::iterator index = withoutA.begin(); index != withoutA.end(); ++index) if(index->id == targetA.id) { withoutA.erase(index); break; }
		const bool targetDeleted = temporaryAdded && ApplyScriptToolbarDefinitions(currentDefinitions(), deleted) && !tree.HasScriptToolbarTarget(temporary.id, temporary.name) && tree.HasScriptToolbarTarget(targetB.id, L"Navigation renamed");
		const bool targetLive = targetDeleted && ApplyScriptToolbarDefinitions(currentDefinitions(), withoutA) && !tree.HasScriptToolbarTarget(targetA.id, targetA.name) && m_scripts.DiscoveryCount() == discoveryBefore;
		const auto* placedToolbar = m_scriptToolbars.Find(targetB.id);
		const int originalBand = placedToolbar ? m_rebar.IdToIndex(placedToolbar->rebarBandId) : -1;
		REBARBANDINFO placedBand = {}; placedBand.cbSize = sizeof(placedBand); placedBand.fMask = RBBIM_STYLE;
		bool positionSet = originalBand >= 0 && m_rebar.GetBandInfo(originalBand, &placedBand) &&
			(originalBand == 1 || m_rebar.MoveBand(originalBand, 1));
		if(positionSet) {
			placedBand.fStyle |= RBBS_BREAK;
			positionSet = m_rebar.SetBandInfo(1, &placedBand) != FALSE;
			m_rebar.SendMessage(WM_SIZE);
		}
		tree.SetScriptMode(false); m_document_tree.GetDocumentStructure(m_doc->m_body.Document()); HTREEITEM structuralNode = tree.GetRootItem(); NMTREEVIEW structuralDrag = {}; structuralDrag.itemNew.hItem = structuralNode; BOOL structuralDragHandled = FALSE; tree.OnBegindrag(0, reinterpret_cast<LPNMHDR>(&structuralDrag), structuralDragHandled);
		const bool structuralDragWorks = structuralNode != NULL && !structuralDragHandled && tree.IsStructuralDragActive(); tree.SetScriptMode(true);
		// Startup closes this probe before MSHTML has dispatched the script body;
		// command routing itself is covered by the direct tree handler contract.
		CStringA report; const bool passed = initialized && modeButtonReady && viewBarElements && switchedStructure && switchedScripts && hierarchy && visualMapping && scriptMetrics && bottomCommandsPreserved && bottomCompact && dpiMatrix && dpiIconAlpha && narrowToolbar && unorderedHierarchy && refreshedImageListBound && imagesStable && enterRuns && doubleClickRuns && folderOnly && dragGuarded && bitmapOnlyChild && uidPersisted && targetLive && structuralDragWorks && mainDrop && positionSet;
		report.Format("phase=navigation-scripts\nmode-button-window=%d\nmode-button-visible=%d\nmode-button-position-valid=%d\nmode-button-image-initial=%d\nmode-button-image-after-click=%d\nmode-button-image-after-second-click=%d\nmode-button-switch=%d\nviewbar-elements=%d\nviewbar-width=%d\nviewbar-measured-width=%d\nviewbar-padding=%d\nhierarchy=%d\nvisual-mapping=%d\nscript-image-size=%d\nscript-item-height=%d\nscript-indent=%d\nscript-legacy-expanders=%d\nscript-metrics=%d\ndpi-matrix=%d\nnarrow-toolbar=%d\nunordered-hierarchy=%d\nrefreshed-image-list-bound=%d\nimages-stable=%d\nsource-active=%d\nchild-command=%d\nbitmap-only-script=%d\nenter-runs=%d\ndouble-click-runs=%d\nfolder-only=%d\ndrag-guarded=%d\nstructural-drag-works=%d\nroot-added=%d\ndeep-added=%d\nroot-uid-persisted=%d\ndeep-uid-persisted=%d\nuid-persisted=%d\ntoolbar-target-live=%d\nresult=%s\n", modeButtonReady, modeButtonReady, modeButtonReady, initialImage, scriptsImage, structureImage, switchedStructure && switchedScripts, viewBarElements, viewBarWidth, viewBarMeasuredWidth, viewBarPadding, hierarchy, visualMapping, scriptImageSize, scriptItemHeight, scriptIndent, legacyExpanders, scriptMetrics, dpiMatrix, narrowToolbar, unorderedHierarchy, refreshedImageListBound, imagesStable, IsSourceActive(), childCommand, bitmapOnlyChild, enterRuns, doubleClickRuns, folderOnly, dragGuarded, structuralDragWorks, rootAdded, deepAdded, rootUidPersisted, deepUidPersisted, uidPersisted, targetLive, passed ? "pass" : "fail");
		report.AppendFormat("bottom-commands-preserved=%d\nbottom-compact=%d\nbottom-image-size=%dx%d\nbottom-button-size=%dx%d\nbottom-dpi=%u\ndpi-icon-alpha=%d\nvisible-narrow-toolbar=%d\nnarrow-rows=%d\nnarrow-max-right=%d\nnarrow-width=%d\ntoolbar-width=%d\nwrap-flags=%d\n", bottomCommandsPreserved, bottomCompact, bottomImageWidth, bottomImageHeight, LOWORD(bottomButtonSize), HIWORD(bottomButtonSize), scriptDpi, dpiIconAlpha, visibleNarrowToolbar, narrowRowsObserved, narrowMaxRight, narrowWidthObserved, toolbarWidthObserved, wrapFlagsObserved);
		report.AppendFormat("main-toolbar-drop=%d\nband-position-set=%d\n", mainDrop, positionSet);
		WritePortableStateTestText(reportPath, report); PostMessage(WM_CLOSE); return;
	}
	if(scriptToolbarRollbackNoMain)
	{
		::CreateDirectory(scriptsDirectory, NULL); _Settings.SetScriptsFolder(scriptsDirectory, true); InitializeScripts();
		PortableToolbarStore::Snapshot before, after; const bool absentBefore = PortableToolbarStore::CaptureSnapshot(before) && !before.exists;
		std::vector<ScriptToolbarDefinition> previous = currentDefinitions(), candidate = previous;
		ScriptToolbarDefinition custom; custom.id = L"rollback-new-toolbar"; custom.name = L"Rollback candidate"; candidate.push_back(custom);
		m_testFailAfterCustomToolbarCreates = 1; const bool rolledBack = !ApplyScriptToolbarDefinitions(previous, candidate);
		const bool absentAfter = PortableToolbarStore::CaptureSnapshot(after) && !after.exists;
		const bool restarted = InitializeScripts() && mainHasDefault();
		CStringA report; report.Format("phase=script-toolbar-rollback-no-main\nabsent-before=%d\nrollback=%d\nabsent-after=%d\ndefault-main=%d\nresult=%s\n", absentBefore, rolledBack, absentAfter, restarted, absentBefore && rolledBack && absentAfter && restarted ? "pass" : "fail");
		WritePortableStateTestText(reportPath, report); PostMessage(WM_CLOSE); return;
	}
	if(scriptToolbarRollbackPersisted)
	{
		::CreateDirectory(scriptsDirectory, NULL); _Settings.SetScriptsFolder(scriptsDirectory, true);
		PortableToolbarLayout original; original.commandToolbarPresent = true; original.scriptsToolbarPresent = true; original.lastScript = L"persisted-last-script-uid";
		PortableToolbarItem command = {}; command.command = ID_FILE_SAVE; original.commands.push_back(command);
		ScriptToolbarDefinition main; main.id = L"scripts-main"; main.name = L"Persisted main"; main.visible = false; PortableToolbarItem mainItem = {}; mainItem.command = ID_LAST_SCRIPT; main.items.push_back(mainItem); original.scriptToolbars.push_back(main);
		ScriptToolbarDefinition first; first.id = L"persisted-first"; first.name = L"First"; first.visible = false; original.scriptToolbars.push_back(first);
		ScriptToolbarDefinition second; second.id = L"persisted-second"; second.name = L"Second"; second.visible = true; original.scriptToolbars.push_back(second);
		const bool seeded = PortableToolbarStore::Save(original); PortableToolbarStore::Snapshot before, after; const bool captured = seeded && PortableToolbarStore::CaptureSnapshot(before);
		const bool initialized = seeded && InitializeScripts(); std::vector<ScriptToolbarDefinition> previous = currentDefinitions(), candidate = previous;
		ScriptToolbarDefinition extra; extra.id = L"rollback-extra"; extra.name = L"Extra"; candidate.push_back(extra);
		m_testFailAfterCustomToolbarCreates = 1; const bool rolledBack = initialized && !ApplyScriptToolbarDefinitions(previous, candidate);
		const bool exact = PortableToolbarStore::CaptureSnapshot(after) && after.exists && after.text == before.text;
		PortableToolbarLayout restored; const bool loaded = PortableToolbarStore::Load(restored);
		const bool state = loaded && restored.commandToolbarPresent && restored.commands.size() == 1 && restored.commands[0].command == ID_FILE_SAVE && restored.lastScript == original.lastScript && restored.scriptToolbars.size() == 3 && restored.scriptToolbars[0].id == L"scripts-main" && !restored.scriptToolbars[0].visible && restored.scriptToolbars[0].items.size() == 1 && restored.scriptToolbars[0].items[0].command == ID_LAST_SCRIPT && restored.scriptToolbars[1].id == L"persisted-first" && !restored.scriptToolbars[1].visible && restored.scriptToolbars[2].id == L"persisted-second" && restored.scriptToolbars[2].visible;
		CStringA report; report.Format("phase=script-toolbar-rollback-persisted\nseeded=%d\nrollback=%d\nexact=%d\nstate=%d\nresult=%s\n", captured, rolledBack, exact, state, captured && rolledBack && exact && state ? "pass" : "fail");
		WritePortableStateTestText(reportPath, report); PostMessage(WM_CLOSE); return;
	}
	if(scriptToolbarRollbackPartial)
	{
		::CreateDirectory(scriptsDirectory, NULL); _Settings.SetScriptsFolder(scriptsDirectory, true);
		auto makeDefinitions = [&]() { std::vector<ScriptToolbarDefinition> definitions; ScriptToolbarDefinition main; main.id = L"scripts-main"; main.name = L"Scripts"; definitions.push_back(main); for(int index = 1; index <= 3; ++index) { ScriptToolbarDefinition item; item.id.Format(L"partial-toolbar-%d", index); item.name.Format(L"Partial %d", index); item.visible = true; PortableToolbarItem button = {}; button.command = ID_LAST_SCRIPT; item.items.push_back(button); definitions.push_back(item); } return definitions; };
		auto runtimeValid = [&](const std::vector<ScriptToolbarDefinition>& definitions, int bands) {
			int expectedWindows = 0, windows = 0, validBands = 0;
			const std::vector<ScriptToolbarRuntime>& runtimes = m_scriptToolbars.Items();
			if(static_cast<int>(m_rebar.GetBandCount()) != bands || runtimes.size() != definitions.size()) return false;
			for(size_t index = 0; index < runtimes.size(); ++index) {
				const ScriptToolbarRuntime& runtime = runtimes[index]; const ScriptToolbarDefinition& expected = definitions[index];
				if(runtime.definition.id != expected.id || runtime.definition.name != expected.name || runtime.definition.visible != expected.visible || runtime.definition.items.size() != expected.items.size()) return false;
				for(size_t item = 0; item < expected.items.size(); ++item) { const PortableToolbarItem& actual = runtime.definition.items[item]; const PortableToolbarItem& expectedItem = expected.items[item]; if(actual.separator != expectedItem.separator || actual.command != expectedItem.command || actual.width != expectedItem.width || actual.scriptUid != expectedItem.scriptUid || actual.relativePath != expectedItem.relativePath) return false; }
				if(runtime.definition.id == L"scripts-main" || !runtime.definition.visible) continue;
				++expectedWindows;
				if(runtime.window == NULL || !::IsWindow(runtime.window) || runtime.rebarBandId == 0 || m_rebar.IdToIndex(runtime.rebarBandId) < 0) return false;
				++windows; ++validBands;
			}
			return expectedWindows == windows && validBands == expectedWindows;
		};
		PortableToolbarStore::Snapshot absentBefore, absentAfter; const bool noFile = PortableToolbarStore::CaptureSnapshot(absentBefore) && !absentBefore.exists;
		std::vector<ScriptToolbarDefinition> previous = makeDefinitions(); const bool initialNoFile = noFile && InitializeScriptsFromDefinitions(previous, false); const int noFileBands = m_rebar.GetBandCount();
		std::vector<ScriptToolbarDefinition> candidate = previous; ScriptToolbarDefinition extra; extra.id = L"partial-extra"; extra.name = L"Extra"; candidate.push_back(extra); ScriptToolbarDefinition extraSecond; extraSecond.id = L"partial-extra-second"; extraSecond.name = L"Extra second"; candidate.push_back(extraSecond);
		m_testFailAfterCustomToolbarCreates = 2; const bool noFileRollback = initialNoFile && !ApplyScriptToolbarDefinitions(previous, candidate) && PortableToolbarStore::CaptureSnapshot(absentAfter) && !absentAfter.exists && runtimeValid(previous, noFileBands);
		PortableToolbarLayout original; original.commandToolbarPresent = true; original.scriptsToolbarPresent = true; original.lastScript = L"partial-last-script"; original.scriptToolbars = previous; PortableToolbarItem command = {}; command.command = ID_FILE_SAVE; original.commands.push_back(command);
		const bool seeded = PortableToolbarStore::Save(original); PortableToolbarStore::Snapshot persistedBefore, persistedAfter; const bool captured = seeded && PortableToolbarStore::CaptureSnapshot(persistedBefore);
		const bool initialized = seeded && InitializeScripts(); const int persistedBands = m_rebar.GetBandCount();
		m_testFailAfterCustomToolbarCreates = 2; const bool persistedRollback = initialized && !ApplyScriptToolbarDefinitions(currentDefinitions(), candidate) && PortableToolbarStore::CaptureSnapshot(persistedAfter) && persistedAfter.text == persistedBefore.text && runtimeValid(previous, persistedBands);
		const bool stable = persistedRollback && InitializeScripts() && runtimeValid(previous, persistedBands);
		const bool noFileResult = !noFile || noFileRollback;
		CStringA report; report.Format("phase=script-toolbar-rollback-partial\nno-file=%d\npartial-no-file=%d\npersisted=%d\npartial-persisted=%d\nstable=%d\nresult=%s\n", noFile, noFileRollback, captured, persistedRollback, stable, noFileResult && persistedRollback && stable ? "pass" : "fail");
		WritePortableStateTestText(reportPath, report); PostMessage(WM_CLOSE); return;
	}
	if (scriptToolbarLifecycleReload)
	{
		PortableToolbarLayout persisted; const bool loaded = PortableToolbarStore::Load(persisted);
		bool missingPreserved = false; int expected = 0;
		for(size_t index = 0; loaded && index < persisted.scriptToolbars.size(); ++index) {
			const ScriptToolbarDefinition& item = persisted.scriptToolbars[index];
			if(item.id.Left(16) == L"runtime-toolbar-") ++expected;
			if(item.id == L"runtime-toolbar-5" && item.items.size() > 1 && item.items[1].scriptUid == L"runtime-missing-script-uid") missingPreserved = true;
		}
		auto liveCount = [&]() { int count = 0; for(size_t index = 0; index < m_scriptToolbars.Items().size(); ++index) if(m_scriptToolbars.Items()[index].definition.id != L"scripts-main" && m_scriptToolbars.Items()[index].window != NULL && ::IsWindow(m_scriptToolbars.Items()[index].window)) ++count; return count; };
		const auto hiddenAtStartup = [&]() {
			const auto* runtime = m_scriptToolbars.Find(L"runtime-toolbar-2");
			return runtime && !runtime->definition.visible && runtime->window == NULL && runtime->rebarBandId == 0;
		};
		const auto iconSize = [&](const wchar_t* id) {
			const auto* runtime = m_scriptToolbars.Find(id);
			int width = 0, height = 0;
			return runtime && runtime->images && ::ImageList_GetIconSize(runtime->images, &width, &height) && width == 36 && height == 36;
		};
		const bool startupHidden = hiddenAtStartup() && liveCount() == 3;
		const bool startupIcons = _Settings.GetScriptIconSize() == 24 && _Settings.GetInterfaceIconScale() == 150 &&
			iconSize(L"runtime-toolbar-5");
		const UINT bandsBefore = m_rebar.GetBandCount();
		const bool reloaded = InitializeScripts();
		const bool stable = m_rebar.GetBandCount() == bandsBefore;
		const bool reloadPreserved = reloaded && hiddenAtStartup() && liveCount() == 3 && iconSize(L"runtime-toolbar-5");
		std::vector<ScriptToolbarDefinition> current;
		for(const auto& runtime : m_scriptToolbars.Items()) current.push_back(runtime.definition);
		auto visible = current;
		for(auto& panel : visible) if(panel.id == L"runtime-toolbar-2") panel.visible = true;
		const bool shownWithSavedSize = reloadPreserved && ApplyScriptToolbarDefinitions(current, visible) &&
			liveCount() == 4 && iconSize(L"runtime-toolbar-2");
		const bool passed = loaded && expected == 4 && missingPreserved && startupHidden && startupIcons &&
			reloadPreserved && stable && shownWithSavedSize;
		CStringA report;
		report.Format("phase=script-toolbar-lifecycle-reload\nmode=%s\nexpected=%d\nmissing-uid=%d\nreload=%d\nbands-stable=%d\nstartup-hidden=%d\nstartup-icons-36px=%d\nshown-with-saved-icon-size=%d\nresult=%s\n",
			DeploymentContext::CurrentMode() == DeploymentContext::Mode::Portable ? "portable" : "installed", expected, missingPreserved,
			reloadPreserved, stable, startupHidden, startupIcons, shownWithSavedSize, passed ? "pass" : "fail");
		WritePortableStateTestText(reportPath, report); PostMessage(WM_CLOSE); return;
	}
	if (scriptToolbarLifecycle)
	{
		// Use one local fixture so metadata persistence is checked without loading
		// the bundled catalogue during each lifecycle/reload probe.
		::CreateDirectory(scriptsDirectory, NULL);
		WritePortableStateTestText(scriptsDirectory + L"\\Metadata.js", "function Run() {}\r\n");
		_Settings.SetScriptsFolder(scriptsDirectory, true);
		if(!InitializeScripts()) { WritePortableStateTestText(reportPath, "phase=script-toolbar-lifecycle\nreason=initial-reload\nresult=fail\n"); PostMessage(WM_CLOSE); return; }
		const UINT initBefore = m_scripts.InitializeCount(); const UINT discoveryBefore = m_scripts.DiscoveryCount();
		std::vector<ScriptToolbarDefinition> previous;
		for(size_t index = 0; index < m_scriptToolbars.Items().size(); ++index) previous.push_back(m_scriptToolbars.Items()[index].definition);
		std::vector<ScriptToolbarDefinition> definitions = previous;
		ScriptToolbarDefinition* main = NULL;
		for(size_t index = 0; index < definitions.size(); ++index) if(definitions[index].id == L"scripts-main") { main = &definitions[index]; break; }
		if(main == NULL) { ScriptToolbarDefinition item; item.id = L"scripts-main"; item.name = L"Scripts"; definitions.insert(definitions.begin(), item); main = &definitions.front(); }
		const CString defaultNameFormat = FbeLoadRuntimeStringByKey(L"fbe.script_toolbar_manager.default_name");
		ScriptToolbarCollection generatedNames;
		ScriptToolbarDefinition& firstGenerated = generatedNames.Add(generatedNames.NextDefaultName(defaultNameFormat));
		const CString firstGeneratedId = firstGenerated.id, firstGeneratedName = firstGenerated.name;
		ScriptToolbarDefinition& secondGenerated = generatedNames.Add(generatedNames.NextDefaultName(defaultNameFormat));
		const CString secondGeneratedId = secondGenerated.id;
		generatedNames.Rename(secondGeneratedId, L"Correction");
		ScriptToolbarDefinition& replacementGenerated = generatedNames.Add(generatedNames.NextDefaultName(defaultNameFormat));
		const CString replacementGeneratedId = replacementGenerated.id, replacementGeneratedName = replacementGenerated.name;
		ScriptToolbarDefinition& thirdGenerated = generatedNames.Add(generatedNames.NextDefaultName(defaultNameFormat));
		const CString thirdGeneratedId = thirdGenerated.id, thirdGeneratedName = thirdGenerated.name;
		ScriptToolbarCollection deletedNames;
		ScriptToolbarDefinition& firstDeleted = deletedNames.Add(deletedNames.NextDefaultName(defaultNameFormat));
		const CString firstDeletedId = firstDeleted.id;
		ScriptToolbarDefinition& secondDeleted = deletedNames.Add(deletedNames.NextDefaultName(defaultNameFormat));
		const CString secondDeletedId = secondDeleted.id;
		deletedNames.Remove(secondDeletedId);
		ScriptToolbarDefinition& replacementDeleted = deletedNames.Add(deletedNames.NextDefaultName(defaultNameFormat));
		const CString replacementDeletedId = replacementDeleted.id, replacementDeletedName = replacementDeleted.name;
		CString expectedFirst, expectedSecond, expectedThird; expectedFirst.Format(defaultNameFormat, 1); expectedSecond.Format(defaultNameFormat, 2); expectedThird.Format(defaultNameFormat, 3);
		const bool defaultNames = !defaultNameFormat.IsEmpty() && firstGeneratedName == expectedFirst && replacementGeneratedName == expectedSecond && thirdGeneratedName == expectedThird &&
			firstGeneratedId == L"toolbar-1" && secondGeneratedId == L"toolbar-2" && replacementGeneratedId == L"toolbar-3" && thirdGeneratedId == L"toolbar-4" &&
			firstDeletedId == L"toolbar-1" && replacementDeletedId == L"toolbar-2" && replacementDeletedName == expectedSecond;
		CString knownUid;
		for(int index = 0; index < m_scripts.Menu().Count(); ++index) if(!m_scripts.Menu().Item(index).isFolder && !m_scripts.Menu().Item(index).uid.IsEmpty()) { knownUid = m_scripts.Menu().Item(index).uid; break; }
		for(int index = 1; index <= 5; ++index) { ScriptToolbarDefinition item; item.id.Format(L"runtime-toolbar-%d", index); item.name.Format(L"Runtime toolbar %d", index); item.visible = true; definitions.push_back(item); }
		PortableToolbarItem known = {}; known.scriptUid = knownUid.IsEmpty() ? L"runtime-layout-anchor-uid" : knownUid; definitions.back().items.push_back(known);
		PortableToolbarItem missing = {}; missing.scriptUid = L"runtime-missing-script-uid";
		missing.scriptName = L"Последнее известное имя"; missing.relativePath = L"missing/Последний путь.js";
		definitions.back().items.push_back(missing);
		PortableToolbarItem separator = {}; separator.separator = true; separator.width = 9; definitions.back().items.push_back(separator);
		const int initialBands = m_rebar.GetBandCount();
		auto runtimeBandsValid = [&](int expected) {
			int windows = 0, bands = 0;
			for(size_t index = 0; index < m_scriptToolbars.Items().size(); ++index) { const ScriptToolbarRuntime& runtime = m_scriptToolbars.Items()[index]; if(runtime.definition.id == L"scripts-main") continue; if(runtime.window != NULL && ::IsWindow(runtime.window)) { ++windows; if(runtime.rebarBandId != 0 && m_rebar.IdToIndex(runtime.rebarBandId) >= 0) ++bands; } }
			return windows == expected && bands == expected && static_cast<int>(m_rebar.GetBandCount()) == initialBands + expected;
		};
		bool created = ApplyScriptToolbarDefinitions(previous, definitions) && runtimeBandsValid(5);
		ScriptToolbarRuntime* mainRuntime = m_scriptToolbars.Find(L"scripts-main");
		ScriptToolbarRuntime* stableRuntime = m_scriptToolbars.Find(L"runtime-toolbar-4");
		const HWND mainWindow = mainRuntime == NULL ? NULL : mainRuntime->window;
		const UINT mainBand = mainRuntime == NULL ? 0 : mainRuntime->rebarBandId;
		const HWND stableWindow = stableRuntime == NULL ? NULL : stableRuntime->window;
		const UINT stableBand = stableRuntime == NULL ? 0 : stableRuntime->rebarBandId;
		// Every operation receives the definitions actually live before the edit.
		std::vector<ScriptToolbarDefinition> current; for(size_t index = 0; index < m_scriptToolbars.Items().size(); ++index) current.push_back(m_scriptToolbars.Items()[index].definition);
		definitions[1].name = L"Renamed runtime toolbar"; std::swap(definitions[1], definitions[3]);
		bool renamedAndReordered = created && ApplyScriptToolbarDefinitions(current, definitions);
		current.clear(); for(size_t index = 0; index < m_scriptToolbars.Items().size(); ++index) current.push_back(m_scriptToolbars.Items()[index].definition);
		for(size_t index = 0; index < definitions.size(); ++index) if(definitions[index].id == L"runtime-toolbar-2") definitions[index].visible = false;
		bool hidden = renamedAndReordered && ApplyScriptToolbarDefinitions(current, definitions) && runtimeBandsValid(4);
		current.clear(); for(size_t index = 0; index < m_scriptToolbars.Items().size(); ++index) current.push_back(m_scriptToolbars.Items()[index].definition);
		for(size_t index = 0; index < definitions.size(); ++index) if(definitions[index].id == L"runtime-toolbar-2") definitions[index].visible = true;
		bool shown = hidden && ApplyScriptToolbarDefinitions(current, definitions) && runtimeBandsValid(5);
		current.clear(); for(size_t index = 0; index < m_scriptToolbars.Items().size(); ++index) current.push_back(m_scriptToolbars.Items()[index].definition);
		for(std::vector<ScriptToolbarDefinition>::iterator it = definitions.begin(); it != definitions.end(); ++it) if(it->id == L"runtime-toolbar-3") { definitions.erase(it); break; }
		bool deleted = shown && ApplyScriptToolbarDefinitions(current, definitions) && runtimeBandsValid(4);
		mainRuntime = m_scriptToolbars.Find(L"scripts-main"); stableRuntime = m_scriptToolbars.Find(L"runtime-toolbar-4");
		const bool untouchedStable = mainRuntime != NULL && mainRuntime->window == mainWindow && mainRuntime->rebarBandId == mainBand && stableRuntime != NULL && stableRuntime->window == stableWindow && stableRuntime->rebarBandId == stableBand;
		const bool incremental = m_scripts.InitializeCount() == initBefore && m_scripts.DiscoveryCount() == discoveryBefore;
		bool reloads = deleted;
		for(int cycle = 0; cycle < 3 && reloads; ++cycle) reloads = InitializeScripts() && runtimeBandsValid(4);
		PortableToolbarLayout persisted; const bool loaded = PortableToolbarStore::Load(persisted);
		bool missingPreserved = false, orderPreserved = false;
		for(size_t index = 0; loaded && index < persisted.scriptToolbars.size(); ++index) {
			const ScriptToolbarDefinition& item = persisted.scriptToolbars[index];
			if(item.id == L"runtime-toolbar-5" && item.items.size() > 1 && item.items[1].scriptUid == L"runtime-missing-script-uid") missingPreserved = true;
			if(index > 0 && item.id == definitions[1].id) orderPreserved = true;
		}
		bool missingMetadata = false, missingLabel = false;
		for(const auto& toolbar : persisted.scriptToolbars)
			if(toolbar.id == L"runtime-toolbar-5" && toolbar.items.size() > 1) {
				const auto& item = toolbar.items[1];
				missingMetadata = item.scriptName == missing.scriptName && item.relativePath == missing.relativePath;
				const ScriptToolbarRuntime* runtime = m_scriptToolbars.Find(toolbar.id);
				if(runtime != NULL) {
					ScriptsToolbarTarget target = {}; target.id = toolbar.id; target.name = toolbar.name; target.toolbar = runtime->window; target.items = toolbar.items;
					std::vector<ScriptsToolbarCommand> available; CSimpleArray<TBBUTTON> defaults;
					CScriptsToolbarCustomizeDlg dialog(runtime->window, available, defaults, _Settings, std::vector<ScriptsToolbarTarget>(1, target),
						[](const CString&, const std::vector<PortableToolbarItem>&) { return false; }, true, CString(L"Assignment metadata"));
					if(dialog.Create(m_hWnd) != NULL) {
						CListBox list(dialog.GetDlgItem(IDC_SCRIPTS_TOOLBAR_CURRENT)); CString label;
						const int length = list.GetTextLen(1);
						if(length >= 0) { list.GetText(1, label.GetBuffer(length + 1)); label.ReleaseBuffer(); }
						missingLabel = label.Find(missing.scriptName) >= 0 && label.Find(missing.relativePath) >= 0;
						dialog.DestroyWindow();
					}
				}
			}
		bool knownMetadata = false;
		for(const auto& toolbar : persisted.scriptToolbars)
			if(toolbar.id == L"runtime-toolbar-5" && !toolbar.items.empty())
				for(int index = 0; index < m_scripts.Menu().Count(); ++index) {
					const auto& script = m_scripts.Menu().Item(index);
					const auto& item = toolbar.items.front();
					if(script.uid == knownUid && !knownUid.IsEmpty())
						knownMetadata = item.scriptUid == script.uid && item.relativePath == script.relativePath &&
							!item.scriptName.IsEmpty() && (script.name.IsEmpty() || item.scriptName == script.name);
				}
		bool hiddenRenderLight = false, hiddenRenderDark = false;
		const bool darkRenderSupported = ThemeManager::IsDarkModeSupported();
		{
			ScriptToolbarManager visualManager;
			visualManager.Collection().Items().clear();
			ScriptToolbarDefinition visiblePanel; visiblePanel.id = L"visible"; visiblePanel.name = L"Panel"; visiblePanel.visible = true;
			ScriptToolbarDefinition hiddenPanel = visiblePanel; hiddenPanel.id = L"hidden"; hiddenPanel.visible = false;
			visualManager.Collection().Items().push_back(visiblePanel); visualManager.Collection().Items().push_back(hiddenPanel);
			CScriptToolbarManagerDlg visual(visualManager, [](const std::vector<ScriptToolbarDefinition>&, const std::vector<ScriptToolbarDefinition>&) { return true; });
			if(visual.Create(m_hWnd) != NULL) {
				const InterfaceTheme originalTheme = ThemeManager::GetSelectedTheme();
				const InterfacePalette originalPalette = ThemeManager::GetNamedPalette();
				ThemeManager::CustomPalette originalCustom; const bool hadCustom = ThemeManager::GetCustomPalette(originalCustom);
				auto markerPixels = [&](int row, bool selected) {
					CImage image; if(!image.Create(240, 32, 32)) return -1;
					HDC dc = image.GetDC(); if(dc == NULL) return -1;
					const HFONT font = reinterpret_cast<HFONT>(::SendMessage(visual.GetDlgItem(IDC_SCRIPT_PANELS_LIST), WM_GETFONT, 0, 0));
					HGDIOBJ previousFont = font ? ::SelectObject(dc, font) : NULL;
					DRAWITEMSTRUCT draw = {}; draw.CtlID = IDC_SCRIPT_PANELS_LIST; draw.itemID = row; draw.itemState = selected ? ODS_SELECTED : 0;
					draw.hwndItem = visual.GetDlgItem(IDC_SCRIPT_PANELS_LIST); draw.hDC = dc; ::SetRect(&draw.rcItem, 0, 0, 240, 32);
					::SendMessage(visual, WM_DRAWITEM, IDC_SCRIPT_PANELS_LIST, reinterpret_cast<LPARAM>(&draw));
					const COLORREF background = ::GetPixel(dc, 0, 0); int different = 0;
					for(int y = 0; y < 32; ++y) for(int x = 210; x < 240; ++x) if(::GetPixel(dc, x, y) != background) ++different;
					if(previousFont) ::SelectObject(dc, previousFont); image.ReleaseDC(); return different;
				};
				auto checkTheme = [&]() { return markerPixels(0, false) == 0 && markerPixels(1, false) > 0 && markerPixels(0, true) == 0 && markerPixels(1, true) > 0; };
				ThemeManager::SetNamedPalette(INTERFACE_PALETTE_CLASSIC);
				ThemeManager::SetSelectedTheme(INTERFACE_THEME_LIGHT); hiddenRenderLight = !ThemeManager::IsDark() && checkTheme();
				if(darkRenderSupported) { ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK); hiddenRenderDark = ThemeManager::IsDark() && checkTheme(); }
				ThemeManager::SetSelectedTheme(originalTheme);
				if(hadCustom) ThemeManager::SetCustomPalette(originalCustom); else ThemeManager::SetNamedPalette(originalPalette);
				visual.DestroyWindow();
			}
		}
		current.clear();
		for(const auto& runtime : m_scriptToolbars.Items()) current.push_back(runtime.definition);
		auto hiddenForRestart = current;
		for(auto& panel : hiddenForRestart) if(panel.id == L"runtime-toolbar-2") panel.visible = false;
		const bool startupFixture = ApplyScriptToolbarDefinitions(current, hiddenForRestart) && runtimeBandsValid(3);
		_Settings.SetScriptIconSize(24);
		_Settings.SetInterfaceIconScale(150);
		const bool appliedFixtureSize = startupFixture && ApplyScriptIconSize();
		_Settings.Save();
		const bool passed = defaultNames && created && renamedAndReordered && hidden && shown && deleted && incremental && untouchedStable && reloads && loaded && missingPreserved && orderPreserved && missingMetadata && missingLabel && knownMetadata && hiddenRenderLight && (!darkRenderSupported || hiddenRenderDark) && appliedFixtureSize;
		CStringA metadataReport; metadataReport.Format("missing-metadata=%d\nmissing-label=%d\nknown-metadata=%d\n", missingMetadata, missingLabel, knownMetadata);
		metadataReport.AppendFormat("hidden-render-light=%d\nhidden-render-dark-supported=%d\nhidden-render-dark=%s\n", hiddenRenderLight, darkRenderSupported, darkRenderSupported ? (hiddenRenderDark ? "1" : "0") : "NOT_RUN");
		metadataReport.AppendFormat("startup-fixture=%d\n", appliedFixtureSize);
		CStringA report; report.Format("phase=script-toolbar-lifecycle\nmode=%s\ndefault-names=%d\ncreated=%d\nrenamed-reordered=%d\nhidden=%d\nshown=%d\ndeleted=%d\nincremental=%d\nuntouched-stable=%d\nreloads=%d\nmissing-uid=%d\npersistence=%d\nresult=%s\n", DeploymentContext::CurrentMode() == DeploymentContext::Mode::Portable ? "portable" : "installed", defaultNames, created, renamedAndReordered, hidden, shown, deleted, incremental, untouchedStable, reloads, missingPreserved, loaded && orderPreserved, passed ? "pass" : "fail");
		report += metadataReport;
		WritePortableStateTestText(reportPath, report); PostMessage(WM_CLOSE); return;
	}
	if (diagnosticCleanup)
	{
		// This narrow test hook exercises the public cleanup operation after the
		// portable startup trace has been opened.  The PowerShell regression seeds
		// more than ten completed sessions and checks a separate user directory.
		const StartupTrace::DiagnosticLogCleanupResult cleanup = StartupTrace::ClearOldLogSessions();
		CStringA report;
		report.Format("phase=diagnostic-cleanup\nportable=1\nsessions-found=%u\nsessions-deleted=%u\nfiles-deleted=%u\nfiles-failed=%u\nresult=%s\n",
			cleanup.sessionsFound, cleanup.sessionsFullyDeleted, cleanup.filesDeleted, cleanup.filesFailed,
			cleanup.filesFailed == 0 && cleanup.sessionsFailed == 0 && cleanup.sessionsPartiallyDeleted == 0 ? "pass" : "fail");
		WritePortableStateTestText(reportPath, report);
		PostMessage(WM_CLOSE);
		return;
	}

	::CreateDirectory(scriptsDirectory, NULL);
	auto catalogButton = [&](HWND toolbar, int ordinal, TBBUTTON& button) -> bool
	{
		const int catalogIndex = m_aButtons.FindKey(toolbar);
		if(catalogIndex < 0) return false;
		TBBUTTONS catalog = m_aButtons.GetValueAt(catalogIndex);
		int found = 0;
		for(int index = 0; index < catalog.GetSize(); ++index)
			if((catalog[index].fsStyle & TBSTYLE_SEP) == 0 && catalog[index].idCommand != 0)
				if(found++ == ordinal) { button = catalog[index]; return true; }
		return false;
	};
	auto catalogButtonByCommand = [&](HWND toolbar, int command, TBBUTTON& button) -> bool
	{
		const int catalogIndex = m_aButtons.FindKey(toolbar);
		if(catalogIndex < 0) return false;
		TBBUTTONS catalog = m_aButtons.GetValueAt(catalogIndex);
		for(int index = 0; index < catalog.GetSize(); ++index)
			if(catalog[index].idCommand == command) { button = catalog[index]; return true; }
		return false;
	};
	auto hasButtons = [](CToolBarCtrl& toolbar, const TBBUTTON& first, const TBBUTTON& second, const TBBUTTON& third) -> bool
	{
		TBBUTTON current = {};
		return toolbar.GetButtonCount() == 3 &&
			toolbar.GetButton(0, &current) && current.idCommand == first.idCommand &&
			toolbar.GetButton(1, &current) && (current.fsStyle & TBSTYLE_SEP) != 0 && current.iBitmap == second.iBitmap &&
			toolbar.GetButton(2, &current) && current.idCommand == third.idCommand;
	};
	if (emptyToolbarWrite)
	{
		while(m_CmdToolbar.GetButtonCount() > 0) m_CmdToolbar.DeleteButton(0);
		while(m_ScriptsToolbar.GetButtonCount() > 0) m_ScriptsToolbar.DeleteButton(0);
		m_CmdToolbar.AutoSize();
		m_ScriptsToolbar.AutoSize();
		WritePortableStateTestText(reportPath, "phase=toolbar-empty-write\nresult=pass\n");
	}
	else if (emptyToolbarRead)
	{
		const bool empty = m_CmdToolbar.GetButtonCount() == 0 && m_ScriptsToolbar.GetButtonCount() == 0;
		CStringA report;
		report.Format("phase=toolbar-empty-read\nempty-toolbar=%d\nresult=%s\n", empty, empty ? "pass" : "fail");
		WritePortableStateTestText(reportPath, report);
	}
	else if (malformedToolbarRead)
	{
		const bool defaultsKept = m_CmdToolbar.GetButtonCount() > 0 && m_ScriptsToolbar.GetButtonCount() > 0;
		CStringA report;
		report.Format("phase=toolbar-malformed-read\ndefaults-kept=%d\nresult=%s\n", defaultsKept, defaultsKept ? "pass" : "fail");
		WritePortableStateTestText(reportPath, report);
	}
	else if (toolbarLayoutWrite || toolbarLayoutRead || missingScriptRead || returnedScriptRead)
	{
		TBBUTTON commandFirst = {}, commandAdded = {}, alphaButton = {}, betaButton = {}, separator = {};
		separator.iBitmap = 13;
		separator.fsStyle = TBSTYLE_SEP;
		const bool commandCatalogReady = catalogButton(m_CmdToolbar, 0, commandFirst) &&
			catalogButton(m_CmdToolbar, 2, commandAdded);
		int alphaCommand = 0, betaCommand = 0;
		CStringA discoveredScripts;
		for(int index = 0; index < m_scripts.Menu().Count(); ++index)
			if(!m_scripts.Menu().Item(index).isFolder)
			{
				const ScriptDescriptor& script = m_scripts.Menu().Item(index);
				CStringA entry;
				entry.Format("%ls:%d;", static_cast<LPCWSTR>(script.relativePath), script.commandId);
				discoveredScripts += entry;
				if(script.relativePath == L"test/alpha.js") alphaCommand = ID_SCRIPT_BASE + script.commandId;
				if(script.relativePath == L"test/beta.js") betaCommand = ID_SCRIPT_BASE + script.commandId;
		}
		const bool alphaInCatalog = alphaCommand != 0 && catalogButtonByCommand(m_ScriptsToolbar, alphaCommand, alphaButton);
		const bool betaInCatalog = betaCommand != 0 && catalogButtonByCommand(m_ScriptsToolbar, betaCommand, betaButton);
		const bool scriptsCatalogReady = alphaInCatalog && betaInCatalog;
		const bool catalogReady = commandCatalogReady && scriptsCatalogReady;
		if(toolbarLayoutWrite && catalogReady)
		{
			// This mirrors a real customization: remove a default command, add a
			// different one, and retain the resulting order on both toolbar rows.
			while(m_CmdToolbar.GetButtonCount() > 0) m_CmdToolbar.DeleteButton(0);
			m_CmdToolbar.AddButton(&commandAdded);
			m_CmdToolbar.AddButton(&separator);
			m_CmdToolbar.AddButton(&commandFirst);
			while(m_ScriptsToolbar.GetButtonCount() > 0) m_ScriptsToolbar.DeleteButton(0);
			m_ScriptsToolbar.AddButton(&alphaButton);
			m_ScriptsToolbar.AddButton(&separator);
			m_ScriptsToolbar.AddButton(&betaButton);
			for(int index = 0; index < m_scripts.Menu().Count(); ++index)
				if(!m_scripts.Menu().Item(index).isFolder && m_scripts.Menu().Item(index).relativePath == L"test/beta.js")
					m_scripts.SetLastScript(m_scripts.Menu().Item(index));
			m_CmdToolbar.AutoSize();
			m_ScriptsToolbar.AutoSize();
		}
		const bool commandLayout = catalogReady && hasButtons(m_CmdToolbar, commandAdded, separator, commandFirst);
		const bool scriptsLayout = catalogReady && hasButtons(m_ScriptsToolbar, alphaButton, separator, betaButton);
		const ScriptDescriptor* lastScript = m_scripts.LastScript();
		const bool lastScriptIsBeta = lastScript != NULL && lastScript->relativePath == L"test/beta.js";
		TBBUTTON missingSeparator = {};
		const bool missingScriptSafe = alphaInCatalog && m_ScriptsToolbar.GetButtonCount() == 2 &&
			m_ScriptsToolbar.GetButton(0, &alphaButton) && alphaButton.idCommand == alphaCommand &&
			m_ScriptsToolbar.GetButton(1, &missingSeparator) && (missingSeparator.fsStyle & TBSTYLE_SEP) != 0 && !m_scripts.HasLastScript();
		CStringA report;
		report.Format("phase=toolbar-layout-%s\nscript-count=%d\ndiscovered-scripts=%s\nalpha-command=%d\nbeta-command=%d\ncommand-catalog=%d\nalpha-catalog=%d\nbeta-catalog=%d\nnonempty-command=%d\nnonempty-scripts=%d\nlast-script-beta=%d\nmissing-script-safe=%d\nresult=%s\n",
			missingScriptRead ? "missing-script-read" : toolbarLayoutWrite ? "write" : "read", m_scripts.Menu().Count(), static_cast<LPCSTR>(discoveredScripts), alphaCommand, betaCommand, commandCatalogReady, alphaInCatalog, betaInCatalog, commandLayout, scriptsLayout, lastScriptIsBeta, missingScriptSafe,
			missingScriptRead ? (missingScriptSafe ? "pass" : "fail") : commandLayout && scriptsLayout && (returnedScriptRead ? !m_scripts.HasLastScript() : lastScriptIsBeta) ? "pass" : "fail");
		WritePortableStateTestText(reportPath, report);
	}
	else if (scriptsReload)
	{
		_Settings.SetCheckScriptsOnStartup(true, true);
		const DWORD before = ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
		const int importCount = m_plugins.ImportPlugins().GetSize();
		const int exportCount = m_plugins.ExportPlugins().GetSize();
		DWORD after = before;
		bool gdiStable = true, pluginCommandsStable = true;
		for(int reload = 0; reload < 3; ++reload)
		{
			InitializeExtensionUi();
			after = ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
			gdiStable = gdiStable && after <= before;
			pluginCommandsStable = pluginCommandsStable && m_plugins.ImportPlugins().GetSize() == importCount &&
				m_plugins.ExportPlugins().GetSize() == exportCount;
		}
		bool validRun = false, invalidRejected = true, noRunRejected = true;
		for (int index = 0; index < m_scripts.Menu().Count(); ++index)
		{
			const ScriptDescriptor& script = m_scripts.Menu().Item(index);
			if (script.isFolder) continue;
			if (script.relativePath == L"foo.js") validRun = true;
			if (script.relativePath == L"invalid.js") invalidRejected = false;
			if (script.relativePath == L"no-run.js") noRunRejected = false;
		}
		CStringA report;
		const bool passed = gdiStable && pluginCommandsStable && validRun && invalidRejected && noRunRejected;
		report.Format("phase=scripts-reload\ngdi-before=%lu\ngdi-after=%lu\ngdi-stable=%d\nplugin-commands-stable=%d\nvalid-run=%d\ninvalid-js-rejected=%d\nno-run-rejected=%d\nresult=%s\n",
			before, after, gdiStable, pluginCommandsStable, validRun, invalidRejected, noRunRejected, passed ? "pass" : "fail");
		WritePortableStateTestText(reportPath, report);
	}
	else if (legacyHotkeyRead)
	{
		CHotkeysGroup* scripts = _Settings.GetGroupByName(L"Scripts");
		CString identity;
		for(int index = 0; index < m_scripts.Menu().Count(); ++index)
			if(m_scripts.Menu().Item(index).relativePath == L"tools/foo.js") identity = L"script:" + m_scripts.Menu().Item(index).uid;
		CHotkey* foo = scripts && !identity.IsEmpty() ? _Settings.GetHotkeyByName(identity, *scripts) : NULL;
		const bool migrated = foo != NULL && foo->m_accel.fVirt == (FVIRTKEY | FCONTROL) && foo->m_accel.key == VK_F9;
		CStringA report;
		report.Format("phase=legacy-hotkey-read\nlegacy-hotkey=%d\nresult=%s\n", migrated, migrated ? "pass" : "fail");
		WritePortableStateTestText(reportPath, report);
	}
	else if (ordinaryWrite)
	{
		// These deterministic mutations go through the same settings, MRU,
		// toolbar and recovery code that normal UI actions persist on close.
		_Settings.SetSplitterPos(271);
		_Settings.SetShowFullPathInWindowTitle(true);
		_Settings.SetInterfaceLanguage(FBE_INTERFACE_LANGUAGE_RUSSIAN);
		_Settings.SetScriptsFolder(scriptsDirectory, true);
		_Settings.m_words.push_back(WordsItem(L"portable-state-sentinel", 17));
		m_recentDocuments.List().AddToList(U::GetProgDirFile(L"portable-state-sentinel.fb2"));
		if (CHotkeysGroup* tools = _Settings.GetGroupByName(L"Tools"))
			if (CHotkey* hotkey = _Settings.GetHotkeyByName(L"Words", *tools))
			{
				hotkey->m_accel.fVirt = portableStateHotkeyFlags;
				hotkey->m_accel.key = portableStateHotkeyKey;
				_Settings.SaveHotkeyGroups();
			}
		if (m_rebar.GetBandCount() > 0)
		{
			REBARBANDINFO band = {}; band.cbSize = sizeof(band); band.fMask = RBBIM_ID | RBBIM_SIZE | RBBIM_STYLE;
			if (m_rebar.GetBandInfo(0, &band) && band.wID == portableStateToolbarBandId)
			{
				band.cx = portableStateToolbarWidth;
				m_rebar.SetBandInfo(0, &band);
			}
		}
		WritePortableStateTestText(diagnosticsMarker, "portable-state-diagnostics\n");
		WritePortableStateTestText(recoveryMarker, "portable-state-recovery\n");
		WritePortableStateTestText(reportPath, "phase=write\nresult=pass\n");
	}
	else if (ordinaryRead)
	{
		bool wordFound = false, mruFound = false;
		for (size_t index = 0; index < _Settings.m_words.size(); ++index)
			if (_Settings.m_words[index].m_word == L"portable-state-sentinel" && _Settings.m_words[index].m_count == 17) wordFound = true;
		CHotkeysGroup* tools = _Settings.GetGroupByName(L"Tools");
		CHotkey* hotkey = tools ? _Settings.GetHotkeyByName(L"Words", *tools) : NULL;
		const bool hotkeys = hotkey != NULL && hotkey->m_accel.fVirt == portableStateHotkeyFlags &&
			hotkey->m_accel.key == portableStateHotkeyKey;
		for (int index = 0; index < m_recentDocuments.List().m_arrDocs.GetSize(); ++index)
			if (CString(m_recentDocuments.List().m_arrDocs[index].szDocName).Find(L"portable-state-sentinel.fb2") >= 0) mruFound = true;
		const bool settings = _Settings.GetShowFullPathInWindowTitle();
		const bool locale = _Settings.GetInterfaceLocaleName() == L"ru-RU";
		const bool scripts = _Settings.GetScriptsFolder().CompareNoCase(scriptsDirectory) == 0;
		const bool toolbar = HasPortableStateToolbarWidth(_Settings.GetToolbarsSettings(),
			portableStateToolbarBandId, portableStateToolbarWidth);
		const bool diagnostics = ::GetFileAttributes(diagnosticsMarker) != INVALID_FILE_ATTRIBUTES;
		const bool recovery = ::GetFileAttributes(recoveryMarker) != INVALID_FILE_ATTRIBUTES;
		CStringA report;
		report.Format("phase=read\nsettings=%d\nhotkeys=%d\nwords=%d\nlocale=%d\nmru=%d\ntoolbar=%d\nscripts=%d\ndiagnostics=%d\nrecovery=%d\nresult=%s\n",
			settings, hotkeys, wordFound, locale, mruFound, toolbar, scripts, diagnostics, recovery,
			settings && hotkeys && wordFound && locale && mruFound && toolbar && scripts && diagnostics && recovery ? "pass" : "fail");
		WritePortableStateTestText(reportPath, report);
	}
	PostMessage(WM_CLOSE);
}

