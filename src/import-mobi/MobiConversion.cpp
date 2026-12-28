#include "MobiConversion.h"

#include "../common/epub/EpubZipWriter.h"

#include <filesystem>
#include <memory>
#include <share.h>

namespace FbeMobi {
namespace {

#ifdef FBE_EPUB_DIRECTORY_PROTOTYPE
class ExpandedPackage {
public:
    ~ExpandedPackage()
    {
        std::error_code ignored;
        if (!directory.empty())
            std::filesystem::remove_all(directory, ignored);
    }

    bool Open(const wchar_t* scratchDirectory)
    {
        GUID id{};
        wchar_t name[40]{};
        if (FAILED(::CoCreateGuid(&id)) || !::StringFromGUID2(id, name, static_cast<int>(std::size(name))))
            return false;
        auto candidate = std::filesystem::path(scratchDirectory) / name;
        std::error_code error;
        if (!std::filesystem::create_directory(candidate, error))
            return false;
        directory = std::move(candidate);
        return true;
    }

    bool Add(std::string_view name, std::string_view bytes) const
    {
        // MobiPackage emits fixed ASCII paths constructed from resource IDs.
        const auto destination = directory / name;
        std::error_code error;
        std::filesystem::create_directories(destination.parent_path(), error);
        if (error)
            return false;
        std::ofstream file(destination, std::ios::binary);
        file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        file.close();
        return file.good();
    }

    std::filesystem::path directory;
};
#endif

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
    base.validateResult = base.useCssSemanticClasses = base.removeFootnoteBacklinks = TRUE;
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
    case PackageStatus::UnsupportedContent: return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    case PackageStatus::WriteError: return HRESULT_FROM_WIN32(ERROR_WRITE_FAULT);
    default: return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    }
}

}

HRESULT ConvertMobiFile(const wchar_t* source, const wchar_t* scratchDirectory,
    const PackageLimits& limits, BuildEpubXml convert, const IsCancelled& cancelled,
    PackageResult& package, BSTR* fb2, BSTR* details, const ImportOptions& import, const ImportProgress& progress
#ifdef FBE_EPUB_DIRECTORY_PROTOTYPE
    , bool expanded
#endif
)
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
    FbeEpubPackage::ZipWriter zip;
    std::wstring writeError;
    const wchar_t* packagePath = temp.path;
#ifdef FBE_EPUB_DIRECTORY_PROTOTYPE
    ExpandedPackage folder;
    if (expanded) {
        if (!folder.Open(scratchDirectory)) {
            package = {PackageStatus::WriteError};
            return FromPackage(package.status);
        }
        packagePath = folder.directory.c_str();
    } else
#endif
    {
        if (!::GetTempFileNameW(scratchDirectory, L"fmo", 0, temp.path)) {
            temp.path[0] = L'\0';
            package = {PackageStatus::WriteError};
            return FromPackage(package.status);
        }
        if (!zip.Open(temp.path, &writeError)) {
            package = {PackageStatus::WriteError};
            return FromPackage(package.status);
        }
    }
    if (progress)
        progress(ImportPhase::Extracting);
    package = WriteMobiPackage(input.get(), limits,
        [&](std::string_view path, std::string_view bytes) {
#ifdef FBE_EPUB_DIRECTORY_PROTOTYPE
            if (expanded)
                return folder.Add(path, bytes);
#endif
            return zip.AddFileView(path, bytes, &writeError, path == "mimetype");
        }, cancelled, import.allowKf7Fallback);
    if (package.status != PackageStatus::Ok)
        return FromPackage(package.status);
    if (packagePath == temp.path && !zip.Close(&writeError)) {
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
    const HRESULT hr = convert(packagePath, &header, fb2, nullptr, details);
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
