#define _ATL_APARTMENT_THREADED
#include <atlbase.h>
#include <atlcom.h>
#include <cstring>
#include <filesystem>

#include "FBE.h"
#include "PrintPdfWriter.h"
#include "PrintPreviewDialog.h"
#include "PrintProfile.h"
#include "PrintResultDialog.h"
#include "PrintSettings.h"
#include "../common/ModernFileDialog.h"
#include "../common/RuntimeLocalizationCommon.h"
#include "../common/conversion/ConversionProfile.h"
#include "../common/conversion/ExplicitExportTarget.h"
#include "../version.h"

extern const CLSID CLSID_ExportPDF = {
    0x01a2b9a6, 0xf8ec, 0x7d6b, {0x85, 0xa6, 0x7d, 0x90, 0x10, 0xe5, 0xe8, 0xd9}};

namespace {

namespace fs = std::filesystem;
class ExportPDFModule final : public CAtlDllModuleT<ExportPDFModule> {};
ExportPDFModule module;

class ExportText {
public:
    const wchar_t* Get(const wchar_t* key, const wchar_t* fallback)
    {
        if (!loaded_) {
            loaded_ = true;
            FbeRuntimeLocalization::LoadBundledPluginRuntimeStringFiles(
                ATL::_AtlBaseModule.GetModuleInstance(), L"fbe.json", strings_);
        }
        const auto found = strings_.find(key);
        return found == strings_.end() ? fallback : found->second.GetString();
    }

private:
    bool loaded_ = false;
    std::map<std::wstring, ATL::CStringW> strings_;
};

HRESULT SelectDestination(HWND owner, BSTR source, fs::path& destination)
{
    const COMDLG_FILTERSPEC filters[] = {{L"PDF (*.pdf)", L"*.pdf"}};
    ModernFileDialog::Request request;
    request.save = request.pathMustExist = request.overwritePrompt = true;
    request.defaultExtension = L"pdf";
    request.filters = filters;
    request.filterCount = _countof(filters);
    request.filterIndex = 1;
    if (source && *source) {
        const fs::path path(source);
        request.initialFolder = path.parent_path().wstring();
        request.initialFileName = path.filename().replace_extension(L".pdf").wstring();
    }
    const auto result = ModernFileDialog::Show(owner, request);
    if (result.outcome == ModernFileDialog::Outcome::Cancelled)
        return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    if (result.outcome == ModernFileDialog::Outcome::Failed)
        return result.error;
    if (result.paths.size() != 1)
        return E_UNEXPECTED;
    destination = result.paths.front();
    return S_OK;
}

HRESULT Report(IFBEPluginHost& host, HRESULT hr, const wchar_t* code, const wchar_t* detail)
{
    if (hr != HRESULT_FROM_WIN32(ERROR_CANCELLED))
        host.ReportMessage(2, CComBSTR(code), CComBSTR(detail));
    return hr;
}

const wchar_t* LayoutError(ExportText& text, HRESULT hr)
{
    switch (hr) {
    case E_NOTIMPL:
        return text.Get(L"fbe.export_pdf.report.unsupported_element", L"The book contains an element that this PDF exporter cannot yet lay out.");
    case DWRITE_E_NOFONT:
        return text.Get(L"fbe.export_pdf.report.font_missing", L"A required PDF font or glyph is unavailable.");
    case FbePrint::UnsuitableCodeFont:
        return text.Get(L"fbe.export_pdf.report.code_font", L"The code font is unavailable or not monospaced. Select an installed monospaced font.");
    case HRESULT_FROM_WIN32(ERROR_INVALID_DATA):
        return text.Get(L"fbe.export_pdf.report.table_grid", L"The book contains an invalid table grid.");
    case HRESULT_FROM_WIN32(ERROR_NOT_FOUND):
        return text.Get(L"fbe.export_pdf.report.image_reference", L"An illustration does not reference a unique embedded FB2 image.");
    case HRESULT_FROM_WIN32(ERROR_BAD_FORMAT):
        return text.Get(L"fbe.export_pdf.report.image_format", L"An embedded FB2 illustration is damaged or has a different image format.");
    case FbePrint::AnimatedPrintImage:
        return text.Get(L"fbe.export_pdf.report.animated_gif", L"An animated GIF has multiple frames. Use a static illustration for printing.");
    case HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED):
        return text.Get(L"fbe.export_pdf.report.image_unsupported", L"Supported embedded illustrations are PNG, JPEG, static GIF and BMP.");
    case HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE):
        return text.Get(L"fbe.export_pdf.report.layout_limit", L"The document exceeds the PDF layout or image size limit.");
    case FbePrint::FootnoteUnsupported:
        return text.Get(L"fbe.export_pdf.report.footnote_graphics", L"A footnote contains a table or image. Select endnotes to print it.");
    case FbePrint::FootnoteTooLarge:
        return text.Get(L"fbe.export_pdf.report.footnote_fit", L"A footnote and its marker do not fit together. Use a larger page or select endnotes.");
    case FbePrint::PrintHeaderDoesNotFit:
        return text.Get(L"fbe.export_pdf.report.header_margin", L"The top margin is too small for the running header.");
    case HRESULT_FROM_WIN32(ERROR_INVALID_PARAMETER):
        return text.Get(L"fbe.export_pdf.report.folio_margin", L"The selected margin is too small for the PDF page number.");
    case HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER):
        return text.Get(L"fbe.export_pdf.report.block_fit", L"A table row or another block does not fit the printable area.");
    default:
        return text.Get(L"fbe.export_pdf.report.layout_failed", L"Could not lay out the document for printing.");
    }
}

HRESULT DocumentFailure(FbePrint::DocumentStatus status)
{
    switch (status) {
    case FbePrint::DocumentStatus::Cancelled: return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    case FbePrint::DocumentStatus::OutOfMemory: return E_OUTOFMEMORY;
    case FbePrint::DocumentStatus::SizeLimit: return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
    case FbePrint::DocumentStatus::UnsupportedElement: return E_NOTIMPL;
    default: return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    }
}

bool SameFile(BSTR source, const fs::path& destination)
{
    if (!source || !*source)
        return false;
    std::error_code error;
    return fs::equivalent(fs::path(source), destination, error);
}

}

class ATL_NO_VTABLE ExportPDFPlugin : public CComObjectRootEx<CComSingleThreadModel>,
    public CComCoClass<ExportPDFPlugin, &CLSID_ExportPDF>, public IFBEPluginInfo2, public IFBEExportPlugin2 {
public:
    DECLARE_NO_REGISTRY()
    BEGIN_COM_MAP(ExportPDFPlugin)
        COM_INTERFACE_ENTRY(IFBEPluginInfo2)
        COM_INTERFACE_ENTRY(IFBEExportPlugin2)
    END_COM_MAP()

    STDMETHOD(GetPluginId)(BSTR* value) override { return String(value, L"export-pdf"); }
    STDMETHOD(GetPluginVersion)(BSTR* value) override { return String(value, FBE_VERSION_WSTRING); }
    STDMETHOD(GetApiVersion)(ULONG* value) override {
        if (!value) return E_POINTER;
        *value = 2;
        return S_OK;
    }
    STDMETHOD(GetCapabilities)(ULONGLONG* value) override {
        if (!value) return E_POINTER;
        constexpr ULONGLONG capabilities = FbeConversion::ExplicitExportTargetCapability;
        // Win32 COM callers may only provide four-byte alignment.
        std::memcpy(reinterpret_cast<unsigned char*>(value), &capabilities, sizeof(capabilities));
        return S_OK;
    }
    STDMETHOD(Export)(IFBEPluginHost* host, BSTR sourceFileName, IFBEDocumentSnapshot* snapshot) override;

private:
    static HRESULT String(BSTR* value, const wchar_t* text) {
        if (!value) return E_POINTER;
        *value = ::SysAllocString(text);
        return *value ? S_OK : E_OUTOFMEMORY;
    }
};

OBJECT_ENTRY_AUTO(CLSID_ExportPDF, ExportPDFPlugin)

STDMETHODIMP ExportPDFPlugin::Export(IFBEPluginHost* host, BSTR sourceFileName, IFBEDocumentSnapshot* snapshot)
try {
    if (!host || !snapshot)
        return E_POINTER;
    CComPtr<IFBECancellationToken> token;
    auto hr = host->GetCancellationToken(&token);
    if (FAILED(hr))
        return hr;
    HRESULT cancellation = S_OK;
    const auto cancelled = [&]() {
        BOOL stop = FALSE;
        cancellation = token ? token->IsCancellationRequested(&stop) : S_OK;
        return stop || FAILED(cancellation);
    };
    if (cancelled())
        return FAILED(cancellation) ? cancellation : HRESULT_FROM_WIN32(ERROR_CANCELLED);

    ExportText text;
    auto options = FbePrint::DefaultBookLayout();
    FbePrint::PrintSettings settings;
    hr = settings.Load(options);
    if (FAILED(hr))
        return Report(*host, hr, L"export-pdf-settings-read",
            text.Get(L"fbe.export_pdf.report.settings_read", L"Could not read the saved PDF settings."));
    CComBSTR profile;
    hr = FbeConversion::ReadProfileOverride(host, profile);
    if (FAILED(hr))
        return hr;
    if (hr == S_OK && (!profile.Length() ||
        !FbePrint::ApplyPrintProfile(std::wstring(profile.m_str, profile.Length()), options)))
        return Report(*host, E_INVALIDARG, L"export-pdf-profile",
            text.Get(L"fbe.export_pdf.report.invalid_profile", L"Invalid or unsupported PDF settings."));

    CComBSTR target;
    hr = FbeConversion::ReadExportTarget(host, target);
    if (FAILED(hr))
        return hr;
    const bool interactive = hr != S_OK;
    HWND owner = nullptr;
    fs::path destination;
    if (interactive) {
        LONGLONG handle = 0;
        hr = host->GetOwnerWindow(&handle);
        if (FAILED(hr))
            return hr;
        owner = reinterpret_cast<HWND>(static_cast<INT_PTR>(handle));
    } else {
        destination = target.m_str;
    }
    CComBSTR snapshotPath;
    hr = snapshot->GetSourceFilePath(&snapshotPath);
    if (FAILED(hr))
        return hr;
    const auto validTarget = [&] {
        return ::CompareStringOrdinal(destination.extension().c_str(), -1, L".pdf", -1, TRUE) == CSTR_EQUAL &&
            !SameFile(sourceFileName, destination) && !SameFile(snapshotPath, destination);
    };
    if (!interactive && !validTarget())
        return Report(*host, E_INVALIDARG, L"export-pdf-target",
            text.Get(L"fbe.export_pdf.report.target", L"Select a separate PDF destination."));

    CComPtr<IFBEProgressSink> progress;
    host->GetProgressSink(&progress);
    if (progress)
        progress->Report(0, 3, CComBSTR(L"PDF"));
    CComPtr<IStream> stream;
    hr = snapshot->OpenXmlStream(&stream);
    if (FAILED(hr))
        return hr;
    const auto parsed = FbePrint::ReadPrintDocument(stream, {384ULL << 20, 2000000}, cancelled);
    stream.Release();
    if (FAILED(cancellation))
        return cancellation;
    if (parsed.status == FbePrint::DocumentStatus::Cancelled)
        return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    if (!parsed.book)
        return Report(*host, DocumentFailure(parsed.status), L"export-pdf-snapshot",
            text.Get(L"fbe.export_pdf.report.snapshot", L"Could not read the FB2 snapshot for printing."));

    if (progress)
        progress->Report(1, 3, CComBSTR(L"PDF"));
    FbePrint::PrintBookPlan plan;
    if (interactive) {
        hr = FbePrint::ShowPrintPreviewDialog(ATL::_AtlBaseModule.GetModuleInstance(), owner,
            *parsed.book, options, plan, settings, cancelled);
    } else {
        CComPtr<IDWriteFactory> factory;
        hr = ::DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(&factory.p));
        if (FAILED(hr))
            return Report(*host, hr, L"export-pdf-directwrite",
                text.Get(L"fbe.export_pdf.report.directwrite", L"Could not initialize DirectWrite."));
        hr = FbePrint::LayoutPrintBook(*factory, nullptr, *parsed.book, options, plan, cancelled);
        if (SUCCEEDED(hr))
            hr = FbePrint::CheckPrintFontEmbedding(*factory, plan, cancelled);
    }
    if (FAILED(cancellation))
        return cancellation;
    if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED))
        return hr;
    if (hr == FbePrint::PrintFontCannotEmbed) {
        std::wstring message = text.Get(L"fbe.export_pdf.report.font_embedding",
            L"A required font cannot be embedded as a PDF subset.");
        if (!plan.problemFontNames.empty())
            message += L" " + plan.problemFontNames;
        return Report(*host, hr, L"export-pdf-font-embedding", message.c_str());
    }
    if (FAILED(hr)) {
        std::wstring message = LayoutError(text, hr);
        if (!plan.problemFontNames.empty())
            message += L" " + plan.problemFontNames;
        return Report(*host, hr, L"export-pdf-layout", message.c_str());
    }
    if (interactive) {
        hr = SelectDestination(owner, sourceFileName, destination);
        if (FAILED(hr))
            return hr;
        if (!validTarget())
            return Report(*host, E_INVALIDARG, L"export-pdf-target",
                text.Get(L"fbe.export_pdf.report.target", L"Select a separate PDF destination."));
    }
    if (progress)
        progress->Report(2, 3, CComBSTR(L"PDF"));
    hr = FbePrint::WritePrintPdf(plan, destination.c_str(), true, cancelled);
    if (FAILED(cancellation))
        return cancellation;
    if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED))
        return hr;
    if (hr == HRESULT_FROM_WIN32(ERROR_DISK_FULL) || hr == HRESULT_FROM_WIN32(ERROR_HANDLE_DISK_FULL))
        return Report(*host, hr, L"export-pdf-disk-full",
            text.Get(L"fbe.export_pdf.report.disk_full", L"There is not enough free space to save the PDF."));
    if (FAILED(hr))
        return Report(*host, hr, L"export-pdf-write", hr == FbePrint::PrintFontCannotEmbed ?
            text.Get(L"fbe.export_pdf.report.font_embedding", L"A required font cannot be embedded as a PDF subset.") :
            text.Get(L"fbe.export_pdf.report.write_failed", L"Could not publish the PDF file."));
    for (const auto& id : plan.lowResolutionImages) {
        const auto message = text.Get(L"fbe.export_pdf.report.image_resolution", L"Effective image resolution below 150 DPI") +
            (L": " + id.substr(0, 100));
        host->ReportMessage(1, CComBSTR(L"export-pdf-image-resolution"), CComBSTR(message.c_str()));
    }
    if (plan.invalidLinkTargets) {
        const auto message = text.Get(L"fbe.export_pdf.report.link_target", L"Invalid or unsupported link destinations left as text") +
            (L": " + std::to_wstring(plan.invalidLinkTargets));
        host->ReportMessage(1, CComBSTR(L"export-pdf-link-target"), CComBSTR(message.c_str()));
    }
    if (progress)
        progress->Report(3, 3, CComBSTR(L"PDF"));
    if (interactive)
        FbePrint::PresentPrintResult(ATL::_AtlBaseModule.GetModuleInstance(), owner, destination);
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
