#include "ConvertFile.h"

#include "ConversionReport.h"
#include "ExplicitExportTarget.h"
#include "ExplicitImportSource.h"
#include "ConversionProfile.h"
#include "../../version.h"
#include "FBE.h"

#include <atlcom.h>
#include <cstring>
#include <fstream>
#include <limits>
#include <shlwapi.h>

namespace FbeConversion {
namespace {

namespace fs = std::filesystem;

class Module {
public:
    explicit Module(LPCWSTR path)
        : m_handle(::LoadLibraryExW(path, nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32))
    {
        if (m_handle) return;
        m_loadError = ::GetLastError();
        if (m_loadError == ERROR_INVALID_PARAMETER) {
            m_handle = ::LoadLibraryExW(path, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
            m_loadError = m_handle ? ERROR_SUCCESS : ::GetLastError();
        }
    }

    ~Module() { if (m_handle) ::FreeLibrary(m_handle); }
    Module(const Module&) = delete;
    Module& operator=(const Module&) = delete;

    HRESULT Create(REFCLSID id, IUnknown** instance) const
    {
        if (!m_handle) return HRESULT_FROM_WIN32(m_loadError);
        using GetClassObject = HRESULT (STDAPICALLTYPE*)(REFCLSID, REFIID, void**);
        const auto factoryFunction = reinterpret_cast<GetClassObject>(::GetProcAddress(m_handle, "DllGetClassObject"));
        if (!factoryFunction) return E_NOINTERFACE;
        CComPtr<IClassFactory> factory;
        const auto hr = factoryFunction(id, IID_PPV_ARGS(&factory));
        if (FAILED(hr)) return hr;
        return factory->CreateInstance(nullptr, IID_IUnknown, reinterpret_cast<void**>(instance));
    }

    const wchar_t* FailureMessage(LPCWSTR path) const
    {
        if (m_handle) return L"Could not activate the conversion plug-in COM class";

        if (m_loadError == ERROR_MOD_NOT_FOUND || m_loadError == ERROR_DLL_NOT_FOUND
            || m_loadError == ERROR_FILE_NOT_FOUND || m_loadError == ERROR_PATH_NOT_FOUND) {
            if (::GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES)
                return L"A dependency of the conversion plug-in is missing";
            const auto attributesError = ::GetLastError();
            if (attributesError == ERROR_FILE_NOT_FOUND || attributesError == ERROR_PATH_NOT_FOUND)
                return L"The conversion plug-in is missing";
        }

        if (m_loadError == ERROR_BAD_EXE_FORMAT || m_loadError == ERROR_EXE_MACHINE_TYPE_MISMATCH) {
            std::ifstream image(path, std::ios::binary);
            IMAGE_DOS_HEADER dos{};
            DWORD signature{};
            IMAGE_FILE_HEADER header{};
            if (image.read(reinterpret_cast<char*>(&dos), sizeof(dos)) && dos.e_magic == IMAGE_DOS_SIGNATURE
                && dos.e_lfanew >= static_cast<LONG>(sizeof(dos)) && image.seekg(dos.e_lfanew)
                && image.read(reinterpret_cast<char*>(&signature), sizeof(signature)) && signature == IMAGE_NT_SIGNATURE
                && image.read(reinterpret_cast<char*>(&header), sizeof(header))) {
#ifdef _WIN64
                constexpr WORD expected = IMAGE_FILE_MACHINE_AMD64;
#else
                constexpr WORD expected = IMAGE_FILE_MACHINE_I386;
#endif
                if (header.Machine != expected)
                    return L"The conversion plug-in architecture does not match the converter";
            }
            return L"The conversion plug-in or one of its dependencies has an invalid executable format";
        }

        return L"Could not load the conversion plug-in";
    }

private:
    HMODULE m_handle;
    DWORD m_loadError = ERROR_SUCCESS;
};

class ATL_NO_VTABLE FileConversionHost : public CComObjectRootEx<CComSingleThreadModel>,
    public IFBEPluginHost, public IFBEExplicitImportSource, public IFBEExplicitExportTarget,
    public IFBEProgressSink, public IFBECancellationToken, public IFBEDocumentSnapshot,
    public IFBEConversionProfile {
public:
    BEGIN_COM_MAP(FileConversionHost)
        COM_INTERFACE_ENTRY(IFBEPluginHost)
        COM_INTERFACE_ENTRY(IFBEExplicitImportSource)
        COM_INTERFACE_ENTRY(IFBEExplicitExportTarget)
        COM_INTERFACE_ENTRY(IFBEProgressSink)
        COM_INTERFACE_ENTRY(IFBECancellationToken)
        COM_INTERFACE_ENTRY(IFBEDocumentSnapshot)
        COM_INTERFACE_ENTRY(IFBEConversionProfile)
    END_COM_MAP()

    std::wstring source, destination, information, warning, error, profile;

    STDMETHOD(GetHostVersion)(BSTR* value) override { return String(value, FBE_VERSION_WSTRING); }
    STDMETHOD(GetUiLocale)(BSTR* value) override {
        return String(value, FbeRuntimeLocalization::GetPreferredRuntimeLocaleName());
    }
    STDMETHOD(GetOwnerWindow)(LONGLONG* value) override
    {
        if (!value) return E_POINTER;
        // Win32 plug-ins built with MSVC can pass a four-byte-aligned slot
        // for this 64-bit COM value. Copy the representation across the ABI.
        const LONGLONG owner = 0;
        std::memcpy(reinterpret_cast<unsigned char*>(value), &owner, sizeof(owner));
        return S_OK;
    }
    STDMETHOD(GetProgressSink)(IFBEProgressSink** value) override
    {
        if (!value) return E_POINTER;
        *value = this;
        (*value)->AddRef();
        return S_OK;
    }
    STDMETHOD(GetCancellationToken)(IFBECancellationToken** value) override
    {
        if (!value) return E_POINTER;
        *value = this;
        (*value)->AddRef();
        return S_OK;
    }
    STDMETHOD(ReportMessage)(LONG severity, BSTR, BSTR text) override
    {
        if (text && severity >= 0 && severity <= 2) {
            std::wstring* target = severity == 0 ? &information : &warning;
            if (severity == 2) target = &error;
            if (!target->empty()) *target += L'\n';
            target->append(text, ::SysStringLen(text));
        }
        return S_OK;
    }
    STDMETHOD(Trace)(BSTR, BSTR) override { return S_OK; }
    STDMETHOD(Report)(ULONG, ULONG, BSTR) override { return S_OK; }
    STDMETHOD(IsCancellationRequested)(BOOL* value) override
    {
        if (!value) return E_POINTER;
        *value = FALSE;
        return S_OK;
    }
    STDMETHOD(GetImportSource)(BSTR* path, BOOL* showOptions) override
    {
        if (!showOptions) return E_POINTER;
        *showOptions = FALSE;
        return String(path, source.c_str());
    }
    STDMETHOD(GetExportTarget)(BSTR* path) override { return String(path, destination.c_str()); }
    STDMETHOD(GetConversionProfile)(BSTR* settings) override
    {
        if (!settings) return E_POINTER;
        *settings = nullptr;
        return profile.empty() ? S_FALSE : String(settings, profile.c_str());
    }
    STDMETHOD(GetSourceFilePath)(BSTR* path) override { return String(path, source.c_str()); }
    STDMETHOD(GetEncoding)(BSTR* encoding) override { return String(encoding, L""); }
    STDMETHOD(OpenXmlStream)(IStream** stream) override
    {
        return ::SHCreateStreamOnFileEx(source.c_str(), STGM_READ | STGM_SHARE_DENY_WRITE,
            FILE_ATTRIBUTE_NORMAL, FALSE, nullptr, stream);
    }

private:
    static HRESULT String(BSTR* value, LPCWSTR text)
    {
        if (!value) return E_POINTER;
        *value = ::SysAllocString(text);
        return *value ? S_OK : E_OUTOFMEMORY;
    }
};

JobResult Failed(HRESULT hr, const std::wstring& message)
{
    if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return {Outcome::Cancelled, message};
    return {Outcome::Error, message + L" (HRESULT " + std::to_wstring(hr) + L")"};
}

HRESULT WriteStagedBook(IStream& input, const fs::path& destination)
{
    // The parent publishes this staged file only after the worker succeeds.
    CComPtr<IStream> output;
    auto hr = ::SHCreateStreamOnFileEx(destination.c_str(),
        STGM_WRITE | STGM_FAILIFTHERE | STGM_SHARE_EXCLUSIVE,
        FILE_ATTRIBUTE_NORMAL, TRUE, nullptr, &output);
    if (FAILED(hr)) return hr;
    ULARGE_INTEGER length{};
    length.QuadPart = (std::numeric_limits<ULONGLONG>::max)();
    ULARGE_INTEGER read{}, written{};
    hr = input.CopyTo(output, length, &read, &written);
    if (FAILED(hr)) return hr;
    if (!written.QuadPart || written.QuadPart != read.QuadPart) return STG_E_WRITEFAULT;
    return output->Commit(STGC_DEFAULT);
}

DWORD SourceAccessError(const fs::path& path)
{
    const auto file = ::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return ::GetLastError();
    ::CloseHandle(file);
    return ERROR_SUCCESS;
}

}

JobResult ConvertFile(const PluginDescriptor& plugin, const Job& job, const std::wstring& profile)
{
    const Module module(plugin.modulePath);
    CComPtr<IUnknown> instance;
    auto hr = module.Create(plugin.clsid, &instance);
    if (FAILED(hr)) return Failed(hr, module.FailureMessage(plugin.modulePath));
    const CComQIPtr<IFBEPluginInfo2> info(instance);
    const bool exporting = plugin.type == L"Export";
    const auto required = exporting ? ExplicitExportTargetCapability : ExplicitImportSourceCapability;
    ULONG version = 0;
    ULONGLONG capabilities = 0;
    CComBSTR id;
    if (!info || FAILED(info->GetPluginId(&id)) || !id
        || plugin.id != static_cast<BSTR>(id) || FAILED(info->GetApiVersion(&version)) || version != 2
        || FAILED(info->GetCapabilities(&capabilities)) || !(capabilities & required))
        return Failed(E_NOINTERFACE, L"The conversion plug-in does not support non-interactive use");

    auto* raw = new CComObjectNoLock<FileConversionHost>;
    const CComPtr<IFBEPluginHost> host(raw);
    raw->source = job.source.native();
    raw->destination = job.destination.native();
    raw->profile = profile;
    if (exporting) {
        const CComQIPtr<IFBEExportPlugin2> exporter(instance);
        if (!exporter) return Failed(E_NOINTERFACE, L"Missing export interface");
        hr = exporter->Export(host, CComBSTR(raw->source.c_str()), raw);
    } else {
        const CComQIPtr<IFBEImportPlugin2> importer(instance);
        if (!importer) return Failed(E_NOINTERFACE, L"Missing import interface");
        CComBSTR suggested;
        CComPtr<IStream> xml;
        hr = importer->Import(host, &suggested, &xml);
        if (SUCCEEDED(hr)) hr = xml ? WriteStagedBook(*xml.p, job.destination) : STG_E_READFAULT;
    }
    // Archive and XML parsers can report invalid data when Windows denied the read.
    // Confirm an access failure before replacing the plug-in's diagnosis.
    if (FAILED(hr) && hr != HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
        const DWORD error = SourceAccessError(job.source);
        if (error == ERROR_SHARING_VIOLATION || error == ERROR_ACCESS_DENIED
            || error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) {
            raw->error = LocalizedDiagnostics({{Issue::InaccessibleInput, job.source,
                std::error_code(static_cast<int>(error), std::system_category())}});
            hr = HRESULT_FROM_WIN32(error);
        }
    }
    auto result = FAILED(hr) ? Failed(hr, raw->error.empty() ? L"Conversion failed" : raw->error)
        : JobResult{raw->warning.empty() ? Outcome::Success : Outcome::Warning, std::move(raw->warning)};
    result.information = std::move(raw->information);
    return result;
}

}
