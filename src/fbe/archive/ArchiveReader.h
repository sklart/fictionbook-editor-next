#pragma once

#include <atlstr.h>
#include <functional>
#include <objidl.h>
#include <vector>

#include "..\\document\\DocumentLocation.h"
#include "ArchiveError.h"

namespace FbeArchive
{
struct Entry
{
    CString path;
    unsigned __int64 uncompressedSize = 0;
    FictionBookFileType documentType = FictionBookFileType::Unknown;
    unsigned int occurrence = 0;
};

// A 512 MiB input cap leaves headroom for MSXML, DOM and editor views in the
// 32-bit process while still allowing image-heavy FictionBook files.
const unsigned __int64 kMaximumDocumentBytes = 512ULL * 1024ULL * 1024ULL;

bool EnumerateFictionBookEntries(const CString& storagePath, std::vector<Entry>& entries, Error& error,
    bool zipOnly = false, const std::function<bool()>& cancel = {});
bool ReadEntry(const CString& storagePath, const Entry& entry, std::vector<unsigned char>& bytes, Error& error,
    bool zipOnly = false, const std::function<bool()>& cancel = {});
// The caller owns the staging path and is responsible for validation and publication.
bool WriteZipDocument(const CString& destination, const Entry& entry, IStream* payload, Error& error,
    const std::function<bool()>& cancel = {});
bool RewriteZipEntry(const CString& storagePath, const Entry& entry,
    const std::vector<unsigned char>& replacement, Error& error);
}
