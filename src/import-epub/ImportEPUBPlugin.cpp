#include "stdafx.h"
#include "../common/PluginSettingsStore.h"
#include "../common/conversion/ExplicitImportSource.h"
#include "../common/conversion/ConversionSettingsDialog.h"
#include "../common/conversion/ConversionProfile.h"
#include "MsxmlImport.h"
#include "ImportEPUBPlugin.h"
#include "ImportEPUBGuids.h"
#include "EpubImport.h"
#include "ImportOptionsDialog.h"
#include "resource.h"
#include "RuntimeLocalization.h"
#include "..\\common\\ModernFileDialog.h"
#include "..\\version.h"

// {3C19F5A2-2EC8-4EC7-B7A9-F4910B4CDD82}
extern const CLSID CLSID_ImportEPUBPlugin =
{ 0x3c19f5a2, 0x2ec8, 0x4ec7, { 0xb7, 0xa9, 0xf4, 0x91, 0x0b, 0x4c, 0xdd, 0x82 } };


class ATL_NO_VTABLE CImportEPUBPlugin :
    public CComObjectRootEx<CComSingleThreadModel>,
    public CComCoClass<CImportEPUBPlugin, &CLSID_ImportEPUBPlugin>,
    public IFBEImportPlugin,
    public IFBEPluginInfo2,
    public IFBEImportPlugin2,
    public IFBEConversionSettingsDialog
{
public:
    CImportEPUBPlugin() = default;

    DECLARE_NO_REGISTRY()

    BEGIN_COM_MAP(CImportEPUBPlugin)
        COM_INTERFACE_ENTRY(IFBEImportPlugin)
        COM_INTERFACE_ENTRY(IFBEPluginInfo2)
        COM_INTERFACE_ENTRY(IFBEImportPlugin2)
        COM_INTERFACE_ENTRY(IFBEConversionSettingsDialog)
    END_COM_MAP()

    // IFBEImportPlugin
    STDMETHOD(Import)(long hWnd, BSTR* filename, IDispatch** document) override;
    STDMETHOD(GetPluginId)(BSTR* value) override;
    STDMETHOD(GetPluginVersion)(BSTR* value) override;
    STDMETHOD(GetApiVersion)(ULONG* value) override;
    STDMETHOD(ShowConversionSettings)(LONGLONG owner) override;
    STDMETHOD(GetCapabilities)(ULONGLONG* value) override;
    STDMETHOD(Import)(IFBEPluginHost* host, BSTR* suggestedFileName, IStream** fb2Xml) override;
};

// Register the class in ATL's object map.
//
// The Windows COM registry tells CoCreateInstance which DLL to load, but after
// that COM calls DllGetClassObject(CLSID_ImportEPUBPlugin, ...). ATL can return
// the class factory only for classes that are present in this object map.
// Without this line FBE sees the menu item, the registry keys look correct,
// but CoCreateInstance still fails with a COM activation error.
OBJECT_ENTRY_AUTO(CLSID_ImportEPUBPlugin, CImportEPUBPlugin)

namespace
{
    CStringW LoadPluginString(UINT stringId, LPCWSTR fallback)
    {
        return LoadImportEpubString(stringId, fallback);
    }

    CStringW XmlEscape(const CStringW& text)
    {
        CStringW s(text);
        s.Replace(L"&",  L"&amp;");
        s.Replace(L"<",  L"&lt;");
        s.Replace(L">",  L"&gt;");
        s.Replace(L"\"", L"&quot;");
        s.Replace(L"'",  L"&apos;");
        return s;
    }

    CStringW FileNameOnly(const CStringW& path)
    {
        int slash1 = path.ReverseFind(L'\\');
        int slash2 = path.ReverseFind(L'/');
        int slash = max(slash1, slash2);
        CStringW name = slash >= 0 ? path.Mid(slash + 1) : path;
        int dot = name.ReverseFind(L'.');
        if (dot > 0)
            name = name.Left(dot);
        return name;
    }

    CStringW ChangeExtensionToFb2(const CStringW& path)
    {
        CStringW out(path);
        int slash1 = out.ReverseFind(L'\\');
        int slash2 = out.ReverseFind(L'/');
        int slash = max(slash1, slash2);
        int dot = out.ReverseFind(L'.');
        if (dot > slash)
            out = out.Left(dot);
        out += L".fb2";
        return out;
    }

    enum
    {
        IDC_FILEDLG_SETTINGS_BUTTON = 7001
    };

    // Event sink for the modern Windows file picker.
    //
    // The user asked for a separate import settings button directly in
    // the file selection window. IFileOpenDialog + IFileDialogCustomize is the
    // cleanest way to do this: the button is part of the standard Windows dialog
    // instead of a separate pop-up shown after every file selection.
    class ATL_NO_VTABLE COpenDialogEvents :
        public CComObjectRootEx<CComSingleThreadModel>,
        public IFileDialogEvents,
        public IFileDialogControlEvents
    {
    public:
        BEGIN_COM_MAP(COpenDialogEvents)
            COM_INTERFACE_ENTRY(IFileDialogEvents)
            COM_INTERFACE_ENTRY(IFileDialogControlEvents)
        END_COM_MAP()

        COpenDialogEvents() : m_owner(nullptr), m_options(nullptr)
        {
        }

        void Init(HWND owner, EpubImportOptions* options)
        {
            m_owner = owner;
            m_options = options;
            m_optionsDialogFailed = false;
        }

        bool OptionsDialogFailed() const { return m_optionsDialogFailed; }

        STDMETHOD(OnFileOk)(IFileDialog*)
        {
            return S_OK;
        }

        STDMETHOD(OnFolderChanging)(IFileDialog*, IShellItem*)
        {
            return S_OK;
        }

        STDMETHOD(OnFolderChange)(IFileDialog* dialog)
        {
            wchar_t probe[2] = {};
            if(!m_fileDialogProbed && FbePluginSettings::RuntimeDialogProbeRequested() &&
                ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_PLUGIN_FILE_DIALOG", probe, _countof(probe)) == 1 && probe[0] == L'1') {
                m_fileDialogProbed = true;
                CComQIPtr<IFileDialogCustomize> customize(dialog);
                if(customize) OnButtonClicked(customize, IDC_FILEDLG_SETTINGS_BUTTON);
                dialog->Close(HRESULT_FROM_WIN32(ERROR_CANCELLED));
            }
            return S_OK;
        }

        STDMETHOD(OnSelectionChange)(IFileDialog*)
        {
            return S_OK;
        }

        STDMETHOD(OnShareViolation)(IFileDialog*, IShellItem*, FDE_SHAREVIOLATION_RESPONSE* response)
        {
            if (response)
                *response = FDESVR_DEFAULT;
            return S_OK;
        }

        STDMETHOD(OnTypeChange)(IFileDialog*)
        {
            return S_OK;
        }

        STDMETHOD(OnOverwrite)(IFileDialog*, IShellItem*, FDE_OVERWRITE_RESPONSE* response)
        {
            if (response)
                *response = FDEOR_DEFAULT;
            return S_OK;
        }

        STDMETHOD(OnItemSelected)(IFileDialogCustomize*, DWORD, DWORD)
        {
            return S_OK;
        }

        STDMETHOD(OnButtonClicked)(IFileDialogCustomize* customize, DWORD controlId)
        {
            if (controlId == IDC_FILEDLG_SETTINGS_BUTTON && m_options)
            {
                HWND owner = m_owner;
                CComPtr<IOleWindow> fileDialogWindow;
                HWND dialogOwner = nullptr;
                if (customize &&
                    SUCCEEDED(customize->QueryInterface(IID_PPV_ARGS(&fileDialogWindow))) &&
                    fileDialogWindow &&
                    SUCCEEDED(fileDialogWindow->GetWindow(&dialogOwner)) &&
                    dialogOwner)
                {
                    owner = dialogOwner;
                }

                // Cancel in the settings dialog only closes that settings dialog.
                // It does not cancel file selection. This is less surprising than
                // closing the whole import operation from a secondary options popup.
                EpubImportOptions edited = *m_options;
                const ImportOptionsDialogResult dialogResult = ShowImportOptionsDialog(owner, edited);
                if (dialogResult == ImportOptionsDialogResult::Confirmed)
                {
                    *m_options = edited;
                }
                else if (dialogResult == ImportOptionsDialogResult::Error)
                {
                    m_optionsDialogFailed = true;
                    CComPtr<IFileDialog> fileDialog;
                    if (customize && SUCCEEDED(customize->QueryInterface(IID_PPV_ARGS(&fileDialog))) && fileDialog)
                        fileDialog->Close(E_FAIL);
                }

                // Some Windows builds reset the standard OK button text after
                // a nested modal dialog is opened from a custom file-dialog
                // control. Restore the custom import button caption immediately.
                if (customize)
                {
                    CComPtr<IFileDialog> fileDialog;
                    if (SUCCEEDED(customize->QueryInterface(IID_PPV_ARGS(&fileDialog))) && fileDialog)
                        fileDialog->SetOkButtonLabel(
                            LoadPluginString(IDS_IMPORT_PLUGIN_FILEDLG_IMPORT_BUTTON, L"Import"));
                }
            }
            return S_OK;
        }

        STDMETHOD(OnCheckButtonToggled)(IFileDialogCustomize*, DWORD, BOOL)
        {
            return S_OK;
        }

        STDMETHOD(OnControlActivating)(IFileDialogCustomize*, DWORD)
        {
            return S_OK;
        }

    private:
        bool m_fileDialogProbed = false;
        HWND m_owner;
        EpubImportOptions* m_options;
        bool m_optionsDialogFailed = false;
    };

    bool SelectEpubFileLegacy(HWND owner, CStringW& outPath, EpubImportOptions& options, bool& optionsDialogFailed)
    {
        wchar_t buffer[MAX_PATH] = L"";

        OPENFILENAMEW ofn = {};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = owner;
        const CString epubFilter = LoadPluginString(IDS_IMPORT_PLUGIN_FILEDLG_FILTER_EPUB, L"EPUB files (*.epub)");
        const CString allFilter = LoadPluginString(IDS_IMPORT_PLUGIN_FILEDLG_FILTER_ALL, L"All files (*.*)");
        CString filter = epubFilter; filter.AppendChar(L'\0'); filter += L"*.epub"; filter.AppendChar(L'\0');
        filter += allFilter; filter.AppendChar(L'\0'); filter += L"*.*"; filter.AppendChar(L'\0'); filter.AppendChar(L'\0');
        ofn.lpstrFilter = filter;
        ofn.lpstrFile = buffer;
        ofn.nMaxFile = _countof(buffer);
        ofn.lpstrDefExt = L"epub";
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;

        if (!GetOpenFileNameW(&ofn))
            return false;

        // Fallback for very old systems where IFileOpenDialog is unavailable:
        // the settings dialog is still available, but it cannot be embedded into
        // the legacy GetOpenFileName dialog.
        EpubImportOptions edited = options;
        const ImportOptionsDialogResult dialogResult = ShowImportOptionsDialog(owner, edited);
        if (dialogResult == ImportOptionsDialogResult::Error)
        {
            optionsDialogFailed = true;
            return false;
        }
        if (dialogResult == ImportOptionsDialogResult::Confirmed)
        {
            options = edited;
        }

        outPath = buffer;
        return true;
    }

    bool SelectEpubFile(HWND owner, CStringW& outPath, EpubImportOptions& options, bool& optionsDialogFailed)
    {
        outPath.Empty();
        optionsDialogFailed = false;

        const std::wstring epubFilter = LoadPluginString(IDS_IMPORT_PLUGIN_FILEDLG_FILTER_EPUB, L"EPUB files (*.epub)").GetString();
        const std::wstring allFilter = LoadPluginString(IDS_IMPORT_PLUGIN_FILEDLG_FILTER_ALL, L"All files (*.*)").GetString();
        const COMDLG_FILTERSPEC filters[] = { { epubFilter.c_str(), L"*.epub" }, { allFilter.c_str(), L"*.*" } };
        CComObject<COpenDialogEvents>* rawEvents = nullptr;
        HRESULT hr = CComObject<COpenDialogEvents>::CreateInstance(&rawEvents);
        if (FAILED(hr) || !rawEvents)
            return SelectEpubFileLegacy(owner, outPath, options, optionsDialogFailed);

        rawEvents->AddRef();
        rawEvents->Init(owner, &options);

        CComPtr<IFileDialogEvents> events;
        hr = rawEvents->QueryInterface(IID_PPV_ARGS(&events));
        rawEvents->Release();
        if (FAILED(hr))
            return SelectEpubFileLegacy(owner, outPath, options, optionsDialogFailed);

        ModernFileDialog::Request request;
        request.iconModule = _AtlBaseModule.GetModuleInstance();
        request.iconResource = IDI_IMPORT_EPUB;
        request.fileMustExist = true;
        request.pathMustExist = true;
        request.title = LoadPluginString(IDS_IMPORT_PLUGIN_FILEDLG_TITLE, L"Import EPUB").GetString();
        request.okButtonLabel = LoadPluginString(IDS_IMPORT_PLUGIN_FILEDLG_IMPORT_BUTTON, L"Import").GetString();
        request.fileNameLabel = LoadPluginString(IDS_IMPORT_PLUGIN_FILEDLG_FILE_LABEL, L"EPUB file:").GetString();
        request.defaultExtension = L"epub";
        request.filters = filters;
        request.filterCount = _countof(filters);
        request.filterIndex = 1;
        request.events = events;
        request.customize = [](IFileDialogCustomize* customize) {
            return customize->AddPushButton(IDC_FILEDLG_SETTINGS_BUTTON,
                LoadPluginString(IDS_IMPORT_PLUGIN_FILEDLG_SETTINGS_BUTTON, L"Import settings..."));
        };
        const ModernFileDialog::Result result = ModernFileDialog::Show(owner, request);
        if (rawEvents->OptionsDialogFailed())
        {
            optionsDialogFailed = true;
            return false;
        }
        if (result.outcome == ModernFileDialog::Outcome::Cancelled)
            return false;
        if (result.outcome != ModernFileDialog::Outcome::Accepted)
            return SelectEpubFileLegacy(owner, outPath, options, optionsDialogFailed);
        outPath = result.paths.front().c_str();
        return !outPath.IsEmpty();
    }

    CStringW BuildDiagnosticFb2Xml(const CStringW& sourcePath, const CStringW& errorText)
    {
        const CStringW bookTitle = FileNameOnly(sourcePath);

        CStringW xml;
        xml += L"<?xml version=\"1.0\"?>\r\n";
        xml += L"<FictionBook xmlns=\"http://www.gribuser.ru/xml/fictionbook/2.0\" ";
        xml += L"xmlns:l=\"http://www.w3.org/1999/xlink\">\r\n";
        xml += L"  <description>\r\n";
        xml += L"    <title-info>\r\n";
        xml += L"      <genre>prose_contemporary</genre>\r\n";
        xml += L"      <author><first-name></first-name><last-name></last-name></author>\r\n";
        xml += L"      <book-title>" + XmlEscape(bookTitle) + L"</book-title>\r\n";
        xml += L"      <annotation>\r\n";
        xml += L"        <p>EPUB could not be imported automatically.</p>\r\n";
        xml += L"        <p>Diagnostic information is shown below.</p>\r\n";
        xml += L"      </annotation>\r\n";
        xml += L"      <lang>ru</lang>\r\n";
        xml += L"    </title-info>\r\n";
        xml += L"    <document-info>\r\n";
        xml += L"      <author><nickname>ImportEPUB skeleton</nickname></author>\r\n";
        xml += L"      <program-used>FBE ImportEPUB skeleton</program-used>\r\n";
        xml += L"      <date></date>\r\n";
        xml += L"      <id>00000000-0000-0000-0000-000000000000</id>\r\n";
        xml += L"      <version>1.0</version>\r\n";
        xml += L"    </document-info>\r\n";
        xml += L"  </description>\r\n";
        xml += L"  <body>\r\n";
        xml += L"    <section>\r\n";
        xml += L"      <title><p>EPUB import</p></title>\r\n";
        xml += L"      <p>The COM plugin is connected correctly, but parsing the selected EPUB failed.</p>\r\n";
        xml += L"      <p>Source file: " + XmlEscape(sourcePath) + L"</p>\r\n";
        xml += L"      <p>Error: " + XmlEscape(errorText) + L"</p>\r\n";
        xml += L"    </section>\r\n";
        xml += L"  </body>\r\n";
        xml += L"</FictionBook>\r\n";
        return xml;
    }

    HRESULT CreateFb2Dom(const CStringW& fb2Xml, IDispatch** document)
    {
        if (!document)
            return E_POINTER;
        *document = nullptr;

        CComPtr<MSXML2::IXMLDOMDocument2> dom;
        // Use the same ProgID style as FBE itself (Msxml2.DOMDocument.6.0).
        // This also gives clearer diagnostics if the MSXML6 32-bit COM class is
        // missing or damaged on the target system.
        HRESULT hr = dom.CoCreateInstance(L"Msxml2.DOMDocument.6.0");
        if (FAILED(hr))
        {
            CStringW msg;
            msg.Format(
                LoadPluginString(
                    IDS_IMPORT_PLUGIN_ERROR_MSXML_CREATE,
                    L"ImportEPUB: failed to create MSXML DOMDocument.6.0.\nHRESULT: 0x%08X"),
                static_cast<unsigned int>(hr));
            ::MessageBoxW(nullptr, msg, L"ImportEPUB", MB_OK | MB_ICONERROR);
            return hr;
        }

        dom->put_async(VARIANT_FALSE);
        dom->put_validateOnParse(VARIANT_FALSE);
        dom->put_resolveExternals(VARIANT_FALSE);
        dom->put_preserveWhiteSpace(VARIANT_TRUE);

        CComBSTR xmlForMsxml(static_cast<LPCWSTR>(fb2Xml));
        VARIANT_BOOL loaded = VARIANT_FALSE;
        HRESULT loadHr = dom->loadXML(xmlForMsxml, &loaded);
        if (FAILED(loadHr) || loaded != VARIANT_TRUE)
        {
            ::MessageBoxW(
                nullptr,
                LoadPluginString(
                    IDS_IMPORT_PLUGIN_ERROR_MSXML_LOAD,
                    L"ImportEPUB: MSXML could not load the generated test FB2 XML."),
                L"ImportEPUB",
                MB_OK | MB_ICONERROR);
            return E_FAIL;
        }

        CComPtr<IDispatch> dispatch;
        hr = dom.QueryInterface(&dispatch);
        if (FAILED(hr))
            return hr;

        *document = dispatch.Detach();
        return S_OK;
    }

    // v2 is a COM ABI boundary: never allow an implementation failure to cross
    // it as a C++ exception.  Keep this deliberately small so the converter's
    // recovery policy stays local to the converter.
    HRESULT ReportImportFailure(IFBEPluginHost* host, HRESULT failure, LPCWSTR message)
    {
        if (SUCCEEDED(failure))
            failure = E_FAIL;
        if (host)
            host->ReportMessage(2, CComBSTR(L"import-failed"), CComBSTR(message));
        return failure;
    }
}

STDMETHODIMP CImportEPUBPlugin::GetPluginId(BSTR* value)
{
    if (!value) return E_POINTER;
    *value = ::SysAllocString(L"import-epub");
    return *value ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP CImportEPUBPlugin::GetPluginVersion(BSTR* value)
{
    if (!value) return E_POINTER;
    *value = ::SysAllocString(FBE_VERSION_WSTRING);
    return *value ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP CImportEPUBPlugin::GetApiVersion(ULONG* value)
{
    if (!value) return E_POINTER;
    *value = 2;
    return S_OK;
}

STDMETHODIMP CImportEPUBPlugin::GetCapabilities(ULONGLONG* value)
{
    if (!value) return E_POINTER;
    *value = FbeConversion::ExplicitImportSourceCapability;
    return S_OK;
}

STDMETHODIMP CImportEPUBPlugin::ShowConversionSettings(LONGLONG owner)
{
    InitImportEpubRuntimeStrings();
    EpubImportOptions options;
    const auto result = ShowImportOptionsDialog(reinterpret_cast<HWND>(static_cast<INT_PTR>(owner)), options);
    if (result == ImportOptionsDialogResult::Confirmed) return S_OK;
    return result == ImportOptionsDialogResult::Cancelled ? HRESULT_FROM_WIN32(ERROR_CANCELLED) : E_FAIL;
}

STDMETHODIMP CImportEPUBPlugin::Import(IFBEPluginHost* host, BSTR* suggestedFileName, IStream** fb2Xml)
{
    // Clear every valid output before checking the rest of the arguments.  A
    // caller may reuse output storage after an E_POINTER result.
    if (suggestedFileName) *suggestedFileName = nullptr;
    if (fb2Xml) *fb2Xml = nullptr;
    if (!host || !suggestedFileName || !fb2Xml) return E_POINTER;

    try
    {
    InitImportEpubRuntimeStrings();

    CComPtr<IFBECancellationToken> cancellation;
    HRESULT hr = host->GetCancellationToken(&cancellation);
    if (FAILED(hr)) return hr;
    BOOL cancelled = FALSE;
    if (cancellation) {
        hr = cancellation->IsCancellationRequested(&cancelled);
        if (FAILED(hr)) return hr;
        if (cancelled) return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    }

    LONGLONG ownerValue = 0;
    hr = host->GetOwnerWindow(&ownerValue);
    if (FAILED(hr)) return ReportImportFailure(host, hr, L"Could not obtain the plugin owner window");
    HWND owner = reinterpret_cast<HWND>(static_cast<INT_PTR>(ownerValue));
    EpubImportOptions options;
    CComBSTR suppliedSettings;
    hr = FbeConversion::ReadProfileOverride(host, suppliedSettings);
    if (FAILED(hr)) return ReportImportFailure(host, hr, L"Could not read the EPUB import profile");
    LoadImportOptions(options, nullptr, suppliedSettings);
    wchar_t fileDialogProbe[2] = {};
    if(FbePluginSettings::RuntimeDialogProbeRequested() &&
        ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_PLUGIN_FILE_DIALOG", fileDialogProbe, _countof(fileDialogProbe)) == 0)
        return ShowImportOptionsDialog(owner, options) == ImportOptionsDialogResult::Confirmed ? S_OK : HRESULT_FROM_WIN32(ERROR_CANCELLED);
    CStringW epubPath;
    CComBSTR suppliedSource;
    BOOL showOptions = FALSE;
    const auto sourceResult = FbeConversion::ReadImportSource(host, suppliedSource, showOptions);
    if (FAILED(sourceResult)) return ReportImportFailure(host, sourceResult, L"Could not obtain the EPUB source");
    const bool explicitSource = sourceResult == S_OK;
    bool optionsDialogFailed = false;
    wchar_t mode[4] = {}, scenario[32] = {}, testPath[MAX_PATH] = {};
    const bool headless = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_MODE", mode, _countof(mode)) == 1 && wcscmp(mode, L"1") == 0 &&
        ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_SCENARIO", scenario, _countof(scenario)) > 0 && wcscmp(scenario, L"import-epub") == 0;
    if (explicitSource) {
        if (!suppliedSource.Length()) return E_INVALIDARG;
        epubPath = static_cast<BSTR>(suppliedSource);
        if (showOptions) {
            const auto response = ShowImportOptionsDialog(owner, options);
            if (response == ImportOptionsDialogResult::Cancelled) return HRESULT_FROM_WIN32(ERROR_CANCELLED);
            if (response == ImportOptionsDialogResult::Error)
                return ReportImportFailure(host, E_FAIL, L"Could not open EPUB import settings");
        }
    } else if (headless) {
        if (::GetEnvironmentVariableW(L"FBE_NEXT_TEST_IMPORT_EPUB_CANCEL", mode, _countof(mode)) == 1 && wcscmp(mode, L"1") == 0)
            return HRESULT_FROM_WIN32(ERROR_CANCELLED);
        if (::GetEnvironmentVariableW(L"FBE_NEXT_TEST_IMPORT_EPUB_PATH", testPath, _countof(testPath)) == 0)
            return ReportImportFailure(host, E_FAIL, L"Test EPUB input path was not supplied");
        epubPath = testPath;
    } else if (!SelectEpubFile(owner, epubPath, options, optionsDialogFailed)) {
        return optionsDialogFailed ? ReportImportFailure(host, E_FAIL, L"Could not open EPUB import settings") :
            HRESULT_FROM_WIN32(ERROR_CANCELLED);
    }

    const DWORD attributes = ::GetFileAttributesW(epubPath);
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        const DWORD error = attributes == INVALID_FILE_ATTRIBUTES ? ::GetLastError() : ERROR_FILE_NOT_FOUND;
        const HRESULT failure = error ? HRESULT_FROM_WIN32(error) : E_FAIL;
        return ReportImportFailure(host, failure, L"EPUB input could not be opened");
    }

    CComPtr<IFBEProgressSink> progress;
    if (SUCCEEDED(host->GetProgressSink(&progress)) && progress) progress->Report(0, 1, CComBSTR(L"importing"));
    CStringW xml, error;
    const bool forceRecoverableFailure = headless &&
        ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_IMPORT_EPUB_FAIL", mode, _countof(mode)) == 1 &&
        wcscmp(mode, L"1") == 0;
    if (forceRecoverableFailure)
        error = L"Test-only recoverable EPUB conversion failure";
    const bool converted = !forceRecoverableFailure && BuildFb2XmlFromEpub(epubPath, options, xml, error);
    if (!converted) {
        if (explicitSource && !showOptions) return ReportImportFailure(host, E_FAIL, error);
        xml = BuildDiagnosticFb2Xml(epubPath, error);
        if (xml.IsEmpty()) return ReportImportFailure(host, E_FAIL, L"ImportEPUB could not create diagnostic FB2");
        host->ReportMessage(1, CComBSTR(L"import-diagnostic"), CComBSTR(error));
    }
    else if (!error.IsEmpty()) host->ReportMessage(1, CComBSTR(L"import-warning"), CComBSTR(error));
    if (converted && explicitSource && !showOptions) {
        const auto stats = GetLastEpubImportRuntimeStats();
        if (stats.svgImages) {
            CStringW summary;
            summary.Format(L"SVG: %d found, %d converted, %d placeholders, %d skipped%s%s",
                stats.svgImages, stats.svgConverted, stats.svgPlaceholders, stats.svgSkipped,
                stats.svgBackend.IsEmpty() ? L"" : L"; backend: ", stats.svgBackend.GetString());
            host->ReportMessage(0, CComBSTR(L"epub-svg-stats"), CComBSTR(summary));
        }
    }
    const int bytes = ::WideCharToMultiByte(CP_UTF8, 0, xml, xml.GetLength(), nullptr, 0, nullptr, nullptr);
    if (bytes <= 0) return ReportImportFailure(host, E_FAIL, L"Could not convert FB2 text to UTF-8");
    CComPtr<IStream> stream;
    hr = ::CreateStreamOnHGlobal(nullptr, TRUE, &stream);
    if (FAILED(hr)) return ReportImportFailure(host, hr, L"Could not create FB2 stream");
    std::string utf8(static_cast<size_t>(bytes), '\0');
    if (!::WideCharToMultiByte(CP_UTF8, 0, xml, xml.GetLength(), &utf8[0], bytes, nullptr, nullptr))
        return ReportImportFailure(host, HRESULT_FROM_WIN32(::GetLastError()), L"Could not convert FB2 text to UTF-8");
    ULONG written = 0;
    hr = stream->Write(utf8.data(), static_cast<ULONG>(utf8.size()), &written);
    if (FAILED(hr) || written != utf8.size()) return ReportImportFailure(host, FAILED(hr) ? hr : E_FAIL, L"Could not write FB2 stream");
    LARGE_INTEGER zero = {};
    hr = stream->Seek(zero, STREAM_SEEK_SET, nullptr);
    if (FAILED(hr)) return ReportImportFailure(host, hr, L"Could not rewind FB2 stream");
    *suggestedFileName = ::SysAllocString(ChangeExtensionToFb2(epubPath));
    if (!*suggestedFileName) return ReportImportFailure(host, E_OUTOFMEMORY, L"Could not allocate suggested FB2 file name");
    *fb2Xml = stream.Detach();
    if (progress) progress->Report(1, 1, CComBSTR(L"imported"));
    return S_OK;
    }
    catch (const _com_error& e)
    {
        return ReportImportFailure(host, e.Error(), L"ImportEPUB encountered a COM error");
    }
    catch (const std::exception&)
    {
        return ReportImportFailure(host, E_FAIL, L"ImportEPUB encountered a standard exception");
    }
    catch (...)
    {
        return ReportImportFailure(host, E_FAIL, L"ImportEPUB encountered an unexpected internal error");
    }
}

STDMETHODIMP CImportEPUBPlugin::Import(long hWnd, BSTR* filename, IDispatch** document)
{
    InitImportEpubRuntimeStrings();

    if (!filename || !document)
        return E_POINTER;

    *filename = nullptr;
    *document = nullptr;

    // The v1 contract represents a cancelled picker as S_FALSE.  Keep the
    // headless regression route strictly within the same test scope as v2 so
    // it never changes a production import or another plugin's test.
    wchar_t testMode[4] = {}, testScenario[32] = {};
    if (::GetEnvironmentVariableW(L"FBE_NEXT_TEST_MODE", testMode, _countof(testMode)) == 1 &&
        wcscmp(testMode, L"1") == 0 &&
        ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_SCENARIO", testScenario, _countof(testScenario)) > 0 &&
        wcscmp(testScenario, L"import-epub") == 0)
    {
        return S_FALSE;
    }

    CStringW stage = LoadPluginString(IDS_IMPORT_PLUGIN_STAGE_PREPARE, L"preparing EPUB import");

    try
    {
        CStringW epubPath;

        // The original FBE import interface passes HWND as "long".
        // This is safe for the classic Win32 FBE build, but in a hypothetical
        // x64 host the handle would be truncated before it reaches the plugin.
        // Therefore the x64 build deliberately opens the dialog without an owner
        // window instead of trying to reconstruct a broken HWND value.
#if defined(_WIN64)
        UNREFERENCED_PARAMETER(hWnd);
        HWND ownerWindow = nullptr;
#else
        HWND ownerWindow = reinterpret_cast<HWND>(static_cast<LONG_PTR>(hWnd));
#endif

        EpubImportOptions options;
        bool optionsDialogFailed = false;
        stage = LoadPluginString(IDS_IMPORT_PLUGIN_STAGE_READ_SETTINGS, L"reading ImportEPUB settings");
        LoadImportOptions(options);
        stage = LoadPluginString(IDS_IMPORT_PLUGIN_STAGE_SELECT_FILE, L"selecting EPUB file");
        if (!SelectEpubFile(ownerWindow, epubPath, options, optionsDialogFailed))
            return optionsDialogFailed ? E_FAIL : S_FALSE;

        const CStringW fb2Path = ChangeExtensionToFb2(epubPath);

        CStringW fb2Xml;
        CStringW importError;
        stage = LoadPluginString(IDS_IMPORT_PLUGIN_STAGE_CONVERT, L"converting EPUB to FB2");
        if (!BuildFb2XmlFromEpub(epubPath, options, fb2Xml, importError))
        {
            CStringW msg;
            msg.Format(
                LoadPluginString(
                    IDS_IMPORT_PLUGIN_WARNING_PARTIAL_IMPORT,
                    L"EPUB could not be fully imported yet.\n\n%s\n\nA diagnostic FB2 document will be opened."),
                importError.GetString());
            ::MessageBoxW(ownerWindow, msg, L"ImportEPUB", MB_OK | MB_ICONWARNING);
            fb2Xml = BuildDiagnosticFb2Xml(epubPath, importError);
        }
        else if (!importError.IsEmpty())
            ::MessageBoxW(ownerWindow, importError, L"ImportEPUB", MB_OK | MB_ICONWARNING);

        stage = LoadPluginString(IDS_IMPORT_PLUGIN_STAGE_CREATE_DOM, L"creating FB2 DOM document");
        HRESULT hr = CreateFb2Dom(fb2Xml, document);
        if (FAILED(hr))
            return hr;

        stage = LoadPluginString(IDS_IMPORT_PLUGIN_STAGE_RETURN_RESULT, L"returning import result to FBE");
        *filename = ::SysAllocString(fb2Path);
        if (!*filename)
        {
            if (*document)
            {
                (*document)->Release();
                *document = nullptr;
            }
            return E_OUTOFMEMORY;
        }

        return S_OK;
    }
    catch (const _com_error& e)
    {
        CStringW message;
        message.Format(
            LoadPluginString(
                IDS_IMPORT_PLUGIN_ERROR_COM,
                L"ImportEPUB stopped the import because of a COM error.\n\nStage: %s\nHRESULT: 0x%08X"),
            stage.GetString(),
            static_cast<unsigned int>(e.Error()));
        ::MessageBoxW(nullptr, message, L"ImportEPUB", MB_OK | MB_ICONERROR);
        return S_FALSE;
    }
    catch (...)
    {
        CStringW message;
        message.Format(
            LoadPluginString(
                IDS_IMPORT_PLUGIN_ERROR_UNEXPECTED,
                L"ImportEPUB stopped the import because of an unexpected error.\n\nStage: %s"),
            stage.GetString());
        ::MessageBoxW(nullptr, message, L"ImportEPUB", MB_OK | MB_ICONERROR);
        return S_FALSE;
    }
}
