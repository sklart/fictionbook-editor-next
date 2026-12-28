#define _ATL_APARTMENT_THREADED
#include <atlbase.h>
#include <atlcom.h>
#include <climits>
#include <cstring>
#include <filesystem>
#include <memory>
#include <set>
#include <share.h>
#include <type_traits>
#include <utility>

#include "FBE.h"
#include "MobiConversion.h"
#include "MobiDiagnostics.h"
#include "MobiOptionsDialog.h"
#include "MobiOptionsResource.h"
#include "MobiProgressDialog.h"
#include "MobiSettings.h"
#include "../common/ModernFileDialog.h"
#include "../common/RuntimeLocalizationCommon.h"
#include "../common/conversion/ConversionProfile.h"
#include "../common/conversion/ExplicitImportSource.h"
#include "../version.h"

extern const CLSID CLSID_ImportMOBI = {
    0x01a2b997, 0x3060, 0x73ec, {0xab, 0x78, 0xcb, 0x84, 0x60, 0x4d, 0xd7, 0xf5}};

namespace {

class ImportMOBIModule final : public CAtlDllModuleT<ImportMOBIModule> {};
ImportMOBIModule module;

class ImportText {
public:
    const wchar_t* Get(const wchar_t* key, const wchar_t* fallback)
    {
        if (!loaded_) {
            loaded_ = true;
            FbeRuntimeLocalization::LoadBundledPluginRuntimeStringFiles(
                _AtlBaseModule.GetModuleInstance(), L"fbe.json", strings_);
        }
        const auto found = strings_.find(key);
        return found == strings_.end() ? fallback : found->second.GetString();
    }

private:
    bool loaded_ = false;
    std::map<std::wstring, ATL::CStringW> strings_;
};

void ShowImportNotice(HWND owner, const wchar_t* title, const wchar_t* message, const wchar_t* close)
{
    struct Notice { const wchar_t* title; const wchar_t* message; const wchar_t* close; } notice{title, message, close};
    const auto dialog = [](HWND window, UINT id, WPARAM wParam, LPARAM lParam) -> INT_PTR {
        if (id == WM_INITDIALOG) {
            const auto& text = *reinterpret_cast<const Notice*>(lParam);
            SetWindowTextW(window, text.title);
            SetDlgItemTextW(window, IDC_MOBI_NOTICE_TEXT, text.message);
            SetDlgItemTextW(window, IDOK, text.close);
            SetFocus(GetDlgItem(window, IDOK));
            return FALSE;
        }
        if (id == WM_CLOSE || (id == WM_COMMAND && (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL))) {
            EndDialog(window, IDOK);
            return TRUE;
        }
        return FALSE;
    };
    DialogBoxParamW(_AtlBaseModule.GetModuleInstance(), MAKEINTRESOURCEW(IDD_MOBI_NOTICE), owner,
        dialog, reinterpret_cast<LPARAM>(&notice));
}

HRESULT SelectSource(IFBEPluginHost& host, std::filesystem::path& source, BOOL& showOptions, HWND& owner, ImportText& text)
{
    CComBSTR supplied;
    const auto hr = FbeConversion::ReadImportSource(&host, supplied, showOptions);
    if (FAILED(hr))
        return hr;
    if (hr == S_FALSE)
        showOptions = TRUE;
    if (showOptions) {
        LONGLONG window = 0;
        const auto status = host.GetOwnerWindow(&window);
        if (FAILED(status))
            return status;
        owner = reinterpret_cast<HWND>(static_cast<INT_PTR>(window));
    }
    if (hr == S_OK) {
        if (!supplied.Length())
            return E_INVALIDARG;
        source = supplied.m_str;
        return S_OK;
    }

    const COMDLG_FILTERSPEC filters[] = {
        {text.Get(L"fbe.import_mobi.books", L"Mobipocket, Kindle, PalmDOC"), L"*.mobi;*.azw;*.azw3;*.prc;*.pdb"},
        {L"Mobipocket (*.mobi)", L"*.mobi"},
        {L"Kindle (*.azw, *.azw3)", L"*.azw;*.azw3"},
        {L"PalmDOC (*.prc, *.pdb)", L"*.prc;*.pdb"},
        {text.Get(L"fbe.import_mobi.all_files", L"All files"), L"*.*"},
    };
    ModernFileDialog::Request request;
    request.filters = filters;
    request.filterCount = _countof(filters);
    request.filterIndex = 1;
    request.fileMustExist = true;
    request.pathMustExist = true;
    auto result = ModernFileDialog::Show(owner, request);
    if (result.outcome == ModernFileDialog::Outcome::Cancelled)
        return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    if (result.outcome == ModernFileDialog::Outcome::Failed)
        return result.error;
    if (result.paths.size() != 1)
        return E_UNEXPECTED;
    source = std::move(result.paths.front());
    return S_OK;
}

using Library = std::unique_ptr<std::remove_pointer_t<HMODULE>, decltype(&::FreeLibrary)>;

Library LoadEpubImporter()
{
    std::wstring name(32768, L'\0');
    const auto length = ::GetModuleFileNameW(_AtlBaseModule.GetModuleInstance(), name.data(),
        static_cast<DWORD>(name.size()));
    if (!length || length >= name.size())
        return {nullptr, ::FreeLibrary};
    name.resize(length);
    const auto path = std::filesystem::path(name).parent_path() / L"ImportEPUB.dll";
    auto handle = ::LoadLibraryExW(path.c_str(), nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!handle && ::GetLastError() == ERROR_INVALID_PARAMETER)
        handle = ::LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    return {handle, ::FreeLibrary};
}

FbeMobi::BuildEpubXml ReadEpubApi(HMODULE importer)
{
    if (!importer)
        return nullptr;
    const auto entry = ::GetProcAddress(importer, "ImportEPUB_BuildFb2XmlW");
    FbeMobi::BuildEpubXml convert = nullptr;
    static_assert(sizeof(convert) == sizeof(entry));
    std::memcpy(&convert, &entry, sizeof(convert));
    return convert;
}

HRESULT XmlStream(const CComBSTR& xml, CComPtr<IStream>& result)
{
    if (!xml.Length() || xml.Length() > INT_MAX)
        return STG_E_READFAULT;
    const auto length = static_cast<int>(xml.Length());
    const int size = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, xml.m_str, length,
        nullptr, 0, nullptr, nullptr);
    if (size <= 0)
        return STG_E_READFAULT;
    std::string bytes(static_cast<std::size_t>(size), '\0');
    if (::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, xml.m_str, length,
            bytes.data(), size, nullptr, nullptr) != size)
        return STG_E_READFAULT;
    auto hr = ::CreateStreamOnHGlobal(nullptr, TRUE, &result);
    if (FAILED(hr))
        return hr;
    ULONG written = 0;
    hr = result->Write(bytes.data(), static_cast<ULONG>(size), &written);
    if (FAILED(hr))
        return hr;
    if (written != static_cast<ULONG>(size))
        return STG_E_MEDIUMFULL;
    return result->Seek({}, STREAM_SEEK_SET, nullptr);
}

void ReportFailure(IFBEPluginHost& host, ImportText& text, const FbeMobi::PackageResult& result, const CComBSTR& details)
{
    using FbeMobi::PackageStatus;
    const auto error = [&](const wchar_t* code, const wchar_t* key, const wchar_t* fallback) {
        host.ReportMessage(2, CComBSTR(code), CComBSTR(text.Get(key, fallback)));
    };
    const auto probe = FbeMobi::DescribeProbeFailure(result.probeStatus);
    if (probe.key)
        return error(probe.code, probe.key, probe.fallback);
    switch (result.status) {
    case PackageStatus::SizeLimit:
        return error(L"mobi-size-limit", L"fbe.import_mobi.report.size_limit", L"The book exceeds the import size limit.");
    case PackageStatus::PalmTextLengthMismatch:
        return error(L"mobi-palmdoc-text-length", L"fbe.import_mobi.report.palmdoc_length",
            L"The decoded PalmDOC text length does not match the book header.");
    case PackageStatus::FormatRejected:
        return error(L"mobi-unsupported", L"fbe.import_mobi.report.unsupported", L"Unsupported or invalid Mobipocket book.");
    case PackageStatus::UnsupportedBookType:
        return error(L"mobi-unsupported-book-type", L"fbe.import_mobi.report.unsupported_book_type",
            L"Mobipocket dictionaries and Print Replica books are not supported.");
    case PackageStatus::UnsupportedFont:
        return error(L"mobi-unsupported-font", L"fbe.import_mobi.report.unsupported_font",
            L"The book contains an embedded font that cannot be imported.");
    case PackageStatus::UnsupportedMedia:
        return error(L"mobi-unsupported-media", L"fbe.import_mobi.report.unsupported_media",
            L"The book contains audio or video that cannot be imported.");
    case PackageStatus::UnsupportedFlow:
        return error(L"mobi-unsupported-flow", L"fbe.import_mobi.report.unsupported_flow",
            L"The book contains an unsupported Kindle content stream.");
    case PackageStatus::UnsupportedResource:
        return error(L"mobi-unsupported-resource", L"fbe.import_mobi.report.unsupported_resource",
            L"The book contains a resource of an unsupported type.");
    default:
        break;
    }
    if (details.Length())
        host.ReportMessage(2, CComBSTR(L"mobi-import-failed"), details);
    else
        error(L"mobi-import-failed", L"fbe.import_mobi.report.convert_failed", L"Could not convert the book to FB2.");
}

void ReportContentOptions(IFBEPluginHost& host, ImportText& text, const FbeMobi::ImportOptions& options, FbeMobi::BookKind kind)
{
    const auto report = [&](const wchar_t* code, const wchar_t* key, const wchar_t* fallback) {
        host.ReportMessage(0, CComBSTR(code), CComBSTR(text.Get(key, fallback)));
    };
    if (kind != FbeMobi::BookKind::PalmDoc) {
        if (!options.cover) report(L"mobi-skip-cover", L"fbe.import_mobi.report.skip_cover", L"Cover import disabled.");
        if (!options.images) report(L"mobi-skip-images", L"fbe.import_mobi.report.skip_images", L"Illustration import disabled.");
        if (!options.notes) report(L"mobi-skip-notes", L"fbe.import_mobi.report.skip_notes", L"Note import disabled.");
        if (!options.links) report(L"mobi-skip-links", L"fbe.import_mobi.report.skip_links", L"Link preservation disabled.");
        if ((options.cover || options.images) && options.svg == FbeMobi::SvgMode::Skip)
            report(L"mobi-skip-svg", L"fbe.import_mobi.report.skip_svg", L"SVG import disabled.");
    }
    if (!options.metadata)
        report(L"mobi-skip-metadata", L"fbe.import_mobi.report.skip_metadata", L"Source metadata import disabled.");
}

void ReportDiagnosticFiles(IFBEPluginHost& host, ImportText& text, BOOL showOptions, HWND owner, HRESULT status,
    const std::wstring& writtenFiles) noexcept
try {
    const bool saved = SUCCEEDED(status);
    std::wstring message = saved ? text.Get(L"fbe.import_mobi.diagnostics_saved", L"Saved import diagnostic files.") :
        text.Get(L"fbe.import_mobi.diagnostics_failed", L"Could not save the requested import diagnostic files.");
    if (saved)
        message += L"\r\n\r\n" + writtenFiles;
    host.ReportMessage(saved ? 0 : 1, CComBSTR(saved ? L"mobi-diagnostics-saved" : L"mobi-diagnostics-failed"),
        CComBSTR(message.c_str()));
    if (showOptions)
        ShowImportNotice(owner, text.Get(L"fbe.import_mobi.options_title", L"Import Mobipocket / Kindle"),
            message.c_str(), text.Get(L"fbe.messagebox.close", L"Close"));
} catch (...) { }

bool ReadContentOption(const std::wstring& name, const std::wstring& value, FbeMobi::ImportOptions& options)
{
    const bool enabled = value == L"1" || value == L"true";
    if (!enabled && value != L"0" && value != L"false")
        return false;
    if (name == L"ImportCover") options.cover = enabled;
    else if (name == L"ImportImages") options.images = enabled;
    else if (name == L"ImportNotes") options.notes = enabled;
    else if (name == L"PreserveLinks") options.links = enabled;
    else if (name == L"ImportMetadata") options.metadata = enabled;
    else if (name == L"AllowKf7Fallback") options.allowKf7Fallback = enabled;
    else if (name == L"WriteImportLog") options.writeImportLog = enabled;
    else if (name == L"SaveFb2Copy") options.saveFb2Copy = enabled;
    else return name == L"PreferKf8" && enabled;
    return true;
}

bool ReadMobiOptions(const std::wstring& settings, FbeMobi::ImportOptions& options)
{
    using namespace FbeRuntimeLocalization;
    std::size_t end = 0, version = 0;
    if (!JsonSkipValue(settings, end))
        return false;
    JsonSkipWhitespace(settings, end);
    if (end != settings.size() || !JsonFindObjectMember(settings, 0, L"schemaVersion", version))
        return false;
    end = version;
    if (!JsonSkipValue(settings, end) || std::wstring_view(settings).substr(version, end - version) != L"1")
        return false;
    std::size_t pos = 0;
    if (!JsonFindObjectMember(settings, 0, L"values", pos) || pos >= settings.size() || settings[pos++] != L'{')
        return false;
    std::set<std::wstring> keys;
    JsonSkipWhitespace(settings, pos);
    while (pos < settings.size() && settings[pos] != L'}') {
        std::wstring name;
        if (!JsonParseString(settings, pos, name) || !keys.insert(name).second)
            return false;
        JsonSkipWhitespace(settings, pos);
        if (pos == settings.size() || settings[pos++] != L':')
            return false;
        JsonSkipWhitespace(settings, pos);
        const auto start = pos;
        if (!JsonSkipValue(settings, pos))
            return false;
        std::wstring value;
        const bool stringValue = settings[start] == L'"';
        if (stringValue) {
            std::size_t cursor = start;
            if (!JsonParseString(settings, cursor, value) || cursor != pos)
                return false;
        } else {
            value = settings.substr(start, pos - start);
        }
        if (name == L"SectionMode") {
            if (!stringValue) return false;
            if (value == L"auto") options.sections = FbeMobi::SectionMode::Automatic;
            else if (value == L"flat") options.sections = FbeMobi::SectionMode::Flat;
            else if (value == L"toc") options.sections = FbeMobi::SectionMode::FromToc;
            else return false;
        } else if (name == L"SvgMode") {
            if (!stringValue) return false;
            if (value == L"keep") options.svg = FbeMobi::SvgMode::Keep;
            else if (value == L"png") options.svg = FbeMobi::SvgMode::Png;
            else if (value == L"jpeg") options.svg = FbeMobi::SvgMode::Jpeg;
            else if (value == L"skip") options.svg = FbeMobi::SvgMode::Skip;
            else return false;
        } else if ((stringValue && value != L"true" && value != L"false") ||
            !ReadContentOption(name, value, options)) {
            return false;
        }
        JsonSkipWhitespace(settings, pos);
        if (pos == settings.size() || settings[pos] == L'}')
            break;
        if (settings[pos++] != L',')
            return false;
        JsonSkipWhitespace(settings, pos);
    }
    return pos < settings.size();
}

}

class ATL_NO_VTABLE ImportMOBIPlugin : public CComObjectRootEx<CComSingleThreadModel>,
    public CComCoClass<ImportMOBIPlugin, &CLSID_ImportMOBI>, public IFBEPluginInfo2, public IFBEImportPlugin2 {
public:
    DECLARE_NO_REGISTRY()
    BEGIN_COM_MAP(ImportMOBIPlugin)
        COM_INTERFACE_ENTRY(IFBEPluginInfo2)
        COM_INTERFACE_ENTRY(IFBEImportPlugin2)
    END_COM_MAP()

    STDMETHOD(GetPluginId)(BSTR* value) override { return String(value, L"import-mobi"); }
    STDMETHOD(GetPluginVersion)(BSTR* value) override { return String(value, FBE_VERSION_WSTRING); }
    STDMETHOD(GetApiVersion)(ULONG* value) override {
        if (!value) return E_POINTER;
        *value = 2;
        return S_OK;
    }
    STDMETHOD(GetCapabilities)(ULONGLONG* value) override {
        if (!value) return E_POINTER;
        constexpr ULONGLONG capabilities = FbeConversion::ExplicitImportSourceCapability;
        // Win32 COM callers may only provide four-byte alignment.
        std::memcpy(reinterpret_cast<unsigned char*>(value), &capabilities, sizeof(capabilities));
        return S_OK;
    }
    STDMETHOD(Import)(IFBEPluginHost* host, BSTR* suggestedFileName, IStream** fb2Xml) override;

private:
    static HRESULT String(BSTR* value, const wchar_t* text) {
        if (!value) return E_POINTER;
        *value = ::SysAllocString(text);
        return *value ? S_OK : E_OUTOFMEMORY;
    }
};

OBJECT_ENTRY_AUTO(CLSID_ImportMOBI, ImportMOBIPlugin)

STDMETHODIMP ImportMOBIPlugin::Import(IFBEPluginHost* host, BSTR* suggestedFileName, IStream** fb2Xml)
try {
    if (suggestedFileName) *suggestedFileName = nullptr;
    if (fb2Xml) *fb2Xml = nullptr;
    if (!host || !suggestedFileName || !fb2Xml)
        return E_POINTER;
    CComPtr<IFBECancellationToken> token;
    auto hr = host->GetCancellationToken(&token);
    if (FAILED(hr))
        return hr;
    HRESULT cancelStatus = S_OK;
    const auto cancelled = [&]() {
        BOOL stop = FALSE;
        cancelStatus = token ? token->IsCancellationRequested(&stop) : S_OK;
        return FAILED(cancelStatus) || stop;
    };
    if (cancelled())
        return FAILED(cancelStatus) ? cancelStatus : HRESULT_FROM_WIN32(ERROR_CANCELLED);
    ImportText text;
    FbeMobi::ImportOptions options;
    FbeMobi::MobiSettings settings;
    hr = settings.Load(options);
    if (FAILED(hr)) {
        host->ReportMessage(2, CComBSTR(L"mobi-settings-read"), CComBSTR(text.Get(
            L"fbe.import_mobi.report.settings_read", L"Could not read the saved MOBI settings.")));
        return hr;
    }
    CComBSTR profile;
    hr = FbeConversion::ReadProfileOverride(host, profile);
    if (FAILED(hr))
        return hr;
    if (hr == S_OK && (!profile.Length() ||
        !ReadMobiOptions(std::wstring(profile.m_str, profile.Length()), options))) {
        host->ReportMessage(2, CComBSTR(L"mobi-profile"), CComBSTR(text.Get(
            L"fbe.import_mobi.report.invalid_profile", L"Invalid or unsupported MOBI settings.")));
        return E_INVALIDARG;
    }
    std::filesystem::path source;
    BOOL showOptions = FALSE;
    HWND owner = nullptr;
    hr = SelectSource(*host, source, showOptions, owner, text);
    if (FAILED(hr))
        return hr;
    if (showOptions) {
        FbeMobi::FormatProbeResult probe{FbeMobi::ProbeStatus::IoError};
        FbeMobi::BookMetadata metadata;
        {
            std::unique_ptr<FILE, decltype(&std::fclose)> file(
                _wfsopen(source.c_str(), L"rb", _SH_DENYWR), std::fclose);
            if (file)
                probe = FbeMobi::ProbeFormat(file.get(), &metadata);
        }
        const auto sourceName = source.filename();
        hr = FbeMobi::ShowMobiOptions(_AtlBaseModule.GetModuleInstance(), owner, probe, metadata, options, settings, sourceName.c_str());
        if (FAILED(hr))
            return hr;
    }
    if (cancelled())
        return FAILED(cancelStatus) ? cancelStatus : HRESULT_FROM_WIN32(ERROR_CANCELLED);

    FbeMobi::PackageResult result{FbeMobi::PackageStatus::InputError};
    FbeMobi::ImportPhaseTimes started{};
    const auto saveDiagnostics = [&](HRESULT importResult, IStream* stream = nullptr) {
        std::wstring writtenFiles;
        const auto status = FbeMobi::SaveMobiDiagnostics(options, started, ::GetTickCount64(),
            result, importResult, stream, cancelled, writtenFiles);
        if (status != S_FALSE && status != HRESULT_FROM_WIN32(ERROR_CANCELLED))
            ReportDiagnosticFiles(*host, text, showOptions, owner, status, writtenFiles);
        return status == HRESULT_FROM_WIN32(ERROR_CANCELLED) ? status : importResult;
    };
    const auto importer = LoadEpubImporter();
    const auto convert = ReadEpubApi(importer.get());
    if (!convert) {
        host->ReportMessage(2, CComBSTR(L"mobi-epub-unavailable"), CComBSTR(text.Get(
            L"fbe.import_mobi.report.epub_unavailable", L"Cannot load the installed EPUB conversion component.")));
        return saveDiagnostics(E_NOINTERFACE);
    }
    wchar_t temporary[MAX_PATH]{};
    const DWORD length = ::GetTempPathW(_countof(temporary), temporary);
    if (!length || length >= _countof(temporary))
        return saveDiagnostics(HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME));
    CComPtr<IFBEProgressSink> progress;
    host->GetProgressSink(&progress);
    constexpr FbeMobi::PackageLimits limits{256ULL << 20, 128U << 20, 384U << 20};
    CComBSTR xml, details;
    const auto reportPhase = [&](FbeMobi::ImportPhase phase) {
        if (progress) {
            const wchar_t* stages[]{L"mobi-reading", L"mobi-extracting", L"mobi-converting"};
            const auto stage = static_cast<ULONG>(phase);
            progress->Report(stage, _countof(stages), CComBSTR(stages[stage]));
        }
    };
    const auto job = [&](const FbeMobi::IsCancelled& isCancelled, const FbeMobi::ImportProgress& report) {
        const auto recordPhase = [&](FbeMobi::ImportPhase phase) {
            if (options.writeImportLog)
                started[static_cast<std::size_t>(phase)] = ::GetTickCount64();
            if (report)
                report(phase);
        };
        return FbeMobi::ConvertMobiFile(source.c_str(), temporary, limits, convert, isCancelled,
            result, &xml, &details, options, recordPhase);
    };
    hr = showOptions ? FbeMobi::RunMobiImportWithProgress(_AtlBaseModule.GetModuleInstance(), owner,
        job, cancelled, reportPhase) : job(cancelled, reportPhase);
    if (FAILED(cancelStatus))
        return cancelStatus;
    if (FAILED(hr)) {
        if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED))
            return hr;
        ReportFailure(*host, text, result, details);
        return saveDiagnostics(hr);
    }
    CComPtr<IStream> stream;
    hr = XmlStream(xml, stream);
    if (FAILED(hr))
        return saveDiagnostics(hr);
    CComBSTR name(source.replace_extension(L".fb2").c_str());
    if (!name)
        return E_OUTOFMEMORY;
    hr = saveDiagnostics(S_OK, stream);
    if (FAILED(hr))
        return FAILED(cancelStatus) ? cancelStatus : hr;
    std::wstring notice;
    if (details.Length()) {
        host->ReportMessage(1, CComBSTR(L"mobi-content-warning"), details);
        if (showOptions)
            notice.assign(details.m_str, details.Length());
    }
    if (result.usedKf7Fallback) {
        const auto* message = text.Get(L"fbe.import_mobi.kf7_fallback_used",
            L"KF8 text could not be decoded. Imported the KF7 part.");
        host->ReportMessage(1, CComBSTR(L"mobi-kf7-fallback"), CComBSTR(message));
        if (showOptions) {
            if (!notice.empty())
                notice += L"\r\n";
            notice += message;
        }
    }
    if (!notice.empty())
        ShowImportNotice(owner, text.Get(L"fbe.import_mobi.options_title", L"Import Mobipocket / Kindle"),
            notice.c_str(), text.Get(L"fbe.messagebox.close", L"Close"));
    if (options.metadata && result.asin.front())
        host->ReportMessage(0, CComBSTR(L"mobi-source-asin"),
            CComBSTR((std::wstring(L"ASIN: ") + result.asin.data()).c_str()));
    ReportContentOptions(*host, text, options, result.kind);
    if (progress)
        progress->Report(3, 3, CComBSTR(L"mobi-complete"));
    *suggestedFileName = name.Detach();
    *fb2Xml = stream.Detach();
    return S_OK;
} catch (const ATL::CAtlException& error) {
    return error.m_hr;
} catch (const std::bad_alloc&) {
    return E_OUTOFMEMORY;
} catch (...) {
    return E_FAIL;
}

extern "C" BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID reserved) {
    return module.DllMain(reason, reserved);
}

STDAPI DllCanUnloadNow() { return module.DllCanUnloadNow(); }
STDAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void** object) { return module.DllGetClassObject(clsid, iid, object); }
