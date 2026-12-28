#include "MobiDiagnostics.h"

#include "../common/DiagnosticLog.h"
#include "../common/ExportFileTransaction.h"

#include <atlbase.h>
#include <limits>
#include <locale>
#include <new>
#include <shlwapi.h>
#include <sstream>

namespace FbeMobi {
namespace {

std::wstring BuildLog(const ImportOptions& options, const ImportPhaseTimes& started, ULONGLONG finished,
    const PackageResult& package, HRESULT importResult)
{
    constexpr const wchar_t* kinds[]{L"unknown", L"palmdoc", L"kf7", L"kf8", L"hybrid"};
    constexpr const wchar_t* phases[]{L"reading", L"extracting", L"converting"};
    std::wostringstream log;
    log.imbue(std::locale::classic());
    log << L"ImportMOBI diagnostic log\r\nformat=" << kinds[static_cast<std::size_t>(package.kind)]
        << L"\r\nprobe=" << ProbeDiagnostic(package.probeStatus) << L"\r\npackage=" << PackageDiagnostic(package.status)
        << L"\r\nresult=0x" << std::hex << static_cast<unsigned long>(importResult) << std::dec
        << L"\r\nkf7_fallback_used=" << package.usedKf7Fallback << L"\r\n";
    for (std::size_t i = 0; i < started.size() && started[i]; ++i) {
        const auto end = i + 1 < started.size() && started[i + 1] ? started[i + 1] : finished;
        log << phases[i] << L"_ms=" << end - started[i] << L"\r\n";
    }
    log << L"ImportCover=" << options.cover << L"\r\nImportImages=" << options.images
        << L"\r\nImportNotes=" << options.notes << L"\r\nPreserveLinks=" << options.links
        << L"\r\nImportMetadata=" << options.metadata << L"\r\nAllowKf7Fallback=" << options.allowKf7Fallback
        << L"\r\nSectionMode=" << static_cast<unsigned>(options.sections)
        << L"\r\nSvgMode=" << static_cast<unsigned>(options.svg) << L"\r\n";
    return log.str();
}

HRESULT WriteCopy(IStream& fb2, const std::wstring& temporary)
{
    ATL::CComPtr<IStream> input;
    auto hr = fb2.Clone(&input);
    if (FAILED(hr))
        return hr;
    ATL::CComPtr<IStream> output;
    hr = ::SHCreateStreamOnFileEx(temporary.c_str(), STGM_WRITE | STGM_SHARE_EXCLUSIVE,
        FILE_ATTRIBUTE_NORMAL, FALSE, nullptr, &output);
    if (FAILED(hr))
        return hr;
    ULARGE_INTEGER count{};
    count.QuadPart = (std::numeric_limits<ULONGLONG>::max)();
    ULARGE_INTEGER read{}, written{};
    hr = input->CopyTo(output, count, &read, &written);
    if (FAILED(hr))
        return hr;
    if (!written.QuadPart || written.QuadPart != read.QuadPart)
        return STG_E_WRITEFAULT;
    return output->Commit(STGC_DEFAULT);
}

}

HRESULT SaveMobiDiagnostics(const ImportOptions& options, const ImportPhaseTimes& started, ULONGLONG finished,
    const PackageResult& package, HRESULT importResult, IStream* fb2, const IsCancelled& cancelled,
    std::wstring& writtenFiles) noexcept
try {
    if (!options.writeImportLog && !(options.saveFb2Copy && fb2))
        return S_FALSE;
    constexpr auto cancelledResult = HRESULT_FROM_WIN32(ERROR_CANCELLED);
    if (cancelled && cancelled())
        return cancelledResult;
    const auto root = DeploymentContext::DiagnosticsDirectory();
    if (root.empty())
        return HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);
    const auto directory = root + L"ImportMOBI";
    const int created = ::SHCreateDirectoryExW(nullptr, directory.c_str(), nullptr);
    if (created != ERROR_SUCCESS && created != ERROR_ALREADY_EXISTS && created != ERROR_FILE_EXISTS)
        return HRESULT_FROM_WIN32(created);
    GUID id{};
    const auto guidResult = ::CoCreateGuid(&id);
    if (FAILED(guidResult))
        return guidResult;
    wchar_t token[39]{};
    if (!::StringFromGUID2(id, token, _countof(token)))
        return E_FAIL;
    const auto base = directory + L"\\" + token;
    std::wstring published;
    std::wstring temporary;
    FbeExport::FileTransaction files;
    if (options.writeImportLog) {
        const auto log = base + L".ImportMOBI.log";
        const auto hr = files.Stage(log, temporary);
        if (FAILED(hr))
            return hr;
        if (!FbeDiagnostic::WriteUtf8(temporary, BuildLog(options, started, finished, package, importResult)))
            return STG_E_WRITEFAULT;
        published = log;
    }
    if (options.saveFb2Copy && fb2) {
        const auto copy = base + L".imported.fb2";
        auto hr = files.Stage(copy, temporary);
        if (FAILED(hr))
            return hr;
        hr = WriteCopy(*fb2, temporary);
        if (FAILED(hr))
            return hr;
        if (!published.empty())
            published += L"\r\n";
        published += copy;
    }
    const auto hr = files.Commit(false, [&] { return cancelled && cancelled() ? cancelledResult : S_OK; });
    if (SUCCEEDED(hr))
        writtenFiles.swap(published);
    return hr;
} catch (const std::bad_alloc&) {
    return E_OUTOFMEMORY;
} catch (...) {
    return E_FAIL;
}

}
