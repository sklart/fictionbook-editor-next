#pragma once

#include "MobiPackage.h"
#include "../import-epub/ImportEPUBApi.h"

namespace FbeMobi {

using BuildEpubXml = decltype(&ImportEPUB_BuildFb2XmlW);

enum class ImportPhase { Reading, Extracting, Converting };
using ImportProgress = std::function<void(ImportPhase)>;

enum class SectionMode { Automatic, Flat, FromToc };
enum class SvgMode { Keep, Png, Jpeg, Skip };

struct ImportOptions {
    bool cover = true;
    bool images = true;
    bool notes = true;
    bool links = true;
    SectionMode sections = SectionMode::Automatic;
    SvgMode svg = SvgMode::Png;
    bool metadata = true;
    bool allowKf7Fallback = false;
};

// Runs in the calling thread's COM apartment. The caller keeps the trusted
// ImportEPUB module loaded and owns both returned BSTRs (SysFreeString).
// The temporary EPUB is removed before return, including on failure or cancel.
HRESULT ConvertMobiFile(const wchar_t* source, const wchar_t* scratchDirectory,
    const PackageLimits& limits, BuildEpubXml convert, const IsCancelled& cancelled,
    PackageResult& package, BSTR* fb2, BSTR* details, const ImportOptions& options = {},
    const ImportProgress& progress = {}
#ifdef FBE_EPUB_DIRECTORY_PROTOTYPE
    , bool expanded = false
#endif
);

}
