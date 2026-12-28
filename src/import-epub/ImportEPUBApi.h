#pragma once

// Stable C ABI for clients which use ImportEPUB.dll without linking to its
// ATL, CString, or CRT implementation.  All strings are UTF-16 and all
// storage is owned by the caller.
#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IMPORT_EPUB_API_VERSION 1u
#define IMPORT_EPUB_API_VERSION_2 2u
#define IMPORT_EPUB_API_VERSION_3 3u
#define IMPORT_EPUB_API_VERSION_4 4u
#define IMPORT_EPUB_API_VERSION_5 5u
#define IMPORT_EPUB_API_VERSION_6 6u
#define IMPORT_EPUB_API_VERSION_7 7u
#define IMPORT_EPUB_API_VERSION_8 8u
#define IMPORT_EPUB_SVG_BACKEND_CCH 128u

// Explicit modes for V6 callers. Values 0 and 1 retain the existing boolean
// contract of splitSectionsByHeadings, and the struct layout stays unchanged.
#define IMPORT_EPUB_SECTIONS_FLAT 0x46424501u
#define IMPORT_EPUB_SECTIONS_NAVIGATION 0x46424502u

typedef struct ImportEpubOptionsV1
{
    DWORD cbSize;
    DWORD version;
    DWORD importCover;
    DWORD importImages;
    DWORD importNotes;
    DWORD useNavigationTitles;
    DWORD repairEncoding;
    DWORD skipServicePages;
    DWORD importTables;
    DWORD importLists;
    DWORD importPoemsEpigraphs;
    DWORD importSubtitles;
    DWORD splitSectionsByHeadings;
    DWORD preserveLinks;
    DWORD cleanTypography;
    DWORD importPageBreaks;
    DWORD skipHiddenElements;
    DWORD validateResult;
    DWORD addDiagnosticSection;
    DWORD writeImportLog;
    DWORD saveFb2Copy;
    DWORD useCssSemanticClasses;
    DWORD removeFootnoteBacklinks;
    DWORD removeServiceSections;
    DWORD writeLogOnWarnings;
    DWORD saveIntermediateFb2OnError;
    DWORD keepTempOnError;
    LONG svgConversionMode;
} ImportEpubOptionsV1;

// V2 is an additive, size-checked extension. V1 callers retain their original
// layout and defaults; older DLLs reject version 2 instead of silently ignoring it.
typedef struct ImportEpubOptionsV2
{
    ImportEpubOptionsV1 base;
    DWORD separatorSubtitles;
} ImportEpubOptionsV2;

typedef struct ImportEpubOptionsV3
{
    ImportEpubOptionsV2 base;
    DWORD createTitleBlock;
} ImportEpubOptionsV3;

typedef struct ImportEpubOptionsV4
{
    ImportEpubOptionsV3 base;
    DWORD unifyImageNames;
    DWORD separateCoverName;
} ImportEpubOptionsV4;

typedef struct ImportEpubOptionsV5
{
    ImportEpubOptionsV4 base;
    DWORD unifyNoteNumbers;
} ImportEpubOptionsV5;

typedef struct ImportEpubOptionsV6
{
    ImportEpubOptionsV5 base;
    DWORD blankBeforeImages;
    DWORD blankAfterImages;
} ImportEpubOptionsV6;

typedef struct ImportEpubOptionsV7
{
    ImportEpubOptionsV6 base;
    // Keep creator names intact and retain unclassified contributors without
    // inferring a translator role from an undifferentiated source field.
    DWORD preserveUnstructuredNames;
    // Optional source title, borrowed for the synchronous call.
    LPCWSTR sourceTitle;
} ImportEpubOptionsV7;

typedef struct ImportEpubOptionsV8
{
    ImportEpubOptionsV7 base;
    // Omit source bibliography while retaining the book structure, text,
    // and independently selected illustration and cover data.
    DWORD omitSourceMetadata;
} ImportEpubOptionsV8;

typedef struct ImportEpubRuntimeStatsV1
{
    DWORD cbSize;
    DWORD version;
    LONG svgImages;
    LONG svgConverted;
    LONG svgPlaceholders;
    LONG svgSkipped;
    wchar_t svgBackend[IMPORT_EPUB_SVG_BACKEND_CCH];
} ImportEpubRuntimeStatsV1;

// Converts epubPath to FB2 XML using the ImportEPUB runtime.  On return, the
// caller owns *fb2Xml and *errorText and releases either non-null value with
// SysFreeString.  BSTR uses the system allocator, so no CRT or C++ allocation
// crosses the ABI.  A failed conversion returns a failed HRESULT and errorText.
// A successful conversion can also return non-null errorText with import
// warnings. The FB2 remains available; callers should surface those warnings.
HRESULT WINAPI ImportEPUB_BuildFb2XmlW(
    LPCWSTR epubPath,
    const ImportEpubOptionsV1* options,
    BSTR* fb2Xml,
    ImportEpubRuntimeStatsV1* runtimeStats,
    BSTR* errorText);

#ifdef __cplusplus
}
#endif
