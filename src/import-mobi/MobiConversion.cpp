#include "MobiConversion.h"

#include "../common/epub/EpubZipWriter.h"

#include <filesystem>
#include <memory>
#include <share.h>

namespace FbeMobi {
namespace {

class TemporaryEpub {
public:
    ~TemporaryEpub() { if (path[0]) ::DeleteFileW(path); }
    TemporaryEpub() = default;
    TemporaryEpub(const TemporaryEpub&) = delete;
    TemporaryEpub& operator=(const TemporaryEpub&) = delete;

    wchar_t path[MAX_PATH]{};
};

ImportEpubOptionsV7 EpubOptions(const ImportOptions& import)
{
    ImportEpubOptionsV7 options{};
    auto& layout = options.base.base.base.base;
    auto& base = layout.base.base;
    base.cbSize = sizeof(options);
    base.version = IMPORT_EPUB_API_VERSION_7;
    base.importCover = import.cover;
    base.importImages = import.images;
    base.importNotes = import.notes;
    base.useNavigationTitles = base.importTables = base.importLists = TRUE;
    base.importPoemsEpigraphs = base.importSubtitles = base.splitSectionsByHeadings = TRUE;
    options.base.base.base.unifyImageNames = options.base.base.base.separateCoverName = TRUE;
    options.base.base.unifyNoteNumbers = TRUE;
    options.preserveUnstructuredNames = TRUE;
    if (import.sections != SectionMode::Automatic) {
        base.splitSectionsByHeadings = import.sections == SectionMode::Flat ?
            IMPORT_EPUB_SECTIONS_FLAT : IMPORT_EPUB_SECTIONS_NAVIGATION;
    }
    base.preserveLinks = import.links;
    base.importPageBreaks = base.skipHiddenElements = TRUE;
    base.validateResult = base.useCssSemanticClasses = TRUE;
    base.svgConversionMode = static_cast<LONG>(import.svg);
    layout.base.separatorSubtitles = layout.createTitleBlock = TRUE;
    return options;
}

HRESULT FromPackage(PackageStatus status)
{
    switch (status) {
    case PackageStatus::Ok: return S_OK;
    case PackageStatus::Cancelled: return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    case PackageStatus::SizeLimit: return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
    case PackageStatus::OutOfMemory: return E_OUTOFMEMORY;
    case PackageStatus::UnsupportedBookType:
    case PackageStatus::UnsupportedFont:
    case PackageStatus::UnsupportedMedia:
    case PackageStatus::UnsupportedFlow:
    case PackageStatus::UnsupportedResource:
        return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    case PackageStatus::WriteError: return HRESULT_FROM_WIN32(ERROR_WRITE_FAULT);
    default: return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    }
}

}

HRESULT ConvertMobiFile(const wchar_t* source, const wchar_t* scratchDirectory,
    const PackageLimits& limits, BuildEpubXml convert, const IsCancelled& cancelled,
    PackageResult& package, BSTR* fb2, BSTR* details, const ImportOptions& import, const ImportProgress& progress)
try {
    if (!fb2 || !details || fb2 == details)
        return E_POINTER;
    *fb2 = *details = nullptr;
    package = {PackageStatus::InputError};
    if (!source || !*source || !scratchDirectory || !*scratchDirectory || !convert)
        return E_INVALIDARG;
    if (cancelled && cancelled()) {
        package = {PackageStatus::Cancelled};
        return FromPackage(package.status);
    }
    if (progress)
        progress(ImportPhase::Reading);
    std::unique_ptr<FILE, decltype(&std::fclose)> input(
        _wfsopen(source, L"rb", _SH_DENYWR), std::fclose);
    if (!input)
        return HRESULT_FROM_WIN32(ERROR_OPEN_FAILED);

    TemporaryEpub temp;
    if (!::GetTempFileNameW(scratchDirectory, L"fmo", 0, temp.path)) {
        temp.path[0] = L'\0';
        package = {PackageStatus::WriteError};
        return FromPackage(package.status);
    }
    FbeEpubPackage::ZipWriter zip;
    std::wstring writeError;
    if (!zip.Open(temp.path, &writeError)) {
        package = {PackageStatus::WriteError};
        return FromPackage(package.status);
    }
    if (progress)
        progress(ImportPhase::Extracting);
    package = WriteMobiPackage(input.get(), limits,
        [&](std::string_view path, std::string_view bytes) {
            const auto dot = path.rfind('.');
            const auto extension = dot == std::string_view::npos ? std::string_view{} : path.substr(dot);
            // These raster formats are already compressed.
            const bool store = path == "mimetype" || extension == ".jpg" || extension == ".jpeg" ||
                extension == ".png" || extension == ".gif";
            return zip.AddFileView(path, bytes, &writeError, store);
        }, cancelled, import.allowKf7Fallback);
    if (package.status != PackageStatus::Ok)
        return FromPackage(package.status);
    if (!zip.Close(&writeError)) {
        package.status = PackageStatus::WriteError;
        return FromPackage(package.status);
    }
    if (cancelled && cancelled()) {
        package.status = PackageStatus::Cancelled;
        return FromPackage(package.status);
    }

    ImportEpubOptionsV8 options{};
    options.base = EpubOptions(import);
    auto& header = options.base.base.base.base.base.base.base;
    std::wstring fallbackTitle;
    if (import.metadata) {
        if (!package.title.empty())
            options.base.sourceTitle = package.title.c_str();
    } else {
        fallbackTitle = std::filesystem::path(source).stem().wstring();
        options.base.sourceTitle = fallbackTitle.c_str();
        options.base.base.base.base.base.createTitleBlock = FALSE;
        header.cbSize = sizeof(options);
        header.version = IMPORT_EPUB_API_VERSION_8;
        options.omitSourceMetadata = TRUE;
    }
    if (progress)
        progress(ImportPhase::Converting);
    const HRESULT hr = convert(temp.path, &header, fb2, nullptr, details);
    if (cancelled && cancelled()) {
        ::SysFreeString(*fb2);
        ::SysFreeString(*details);
        *fb2 = *details = nullptr;
        package.status = PackageStatus::Cancelled;
        return FromPackage(package.status);
    }
    if (FAILED(hr) || !::SysStringLen(*fb2)) {
        ::SysFreeString(*fb2);
        *fb2 = nullptr;
        return FAILED(hr) ? hr : E_FAIL;
    }
    return hr;
} catch (const std::bad_alloc&) {
    ::SysFreeString(*fb2);
    ::SysFreeString(*details);
    *fb2 = *details = nullptr;
    package.status = PackageStatus::OutOfMemory;
    return E_OUTOFMEMORY;
}

}
