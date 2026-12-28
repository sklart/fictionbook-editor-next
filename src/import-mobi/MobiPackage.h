#pragma once

#include "MobiFormatProbe.h"

#include <array>
#include <cstddef>
#include <functional>
#include <string_view>

namespace FbeMobi {

struct PackageLimits {
    uint64_t sourceBytes;
    std::size_t decodedTextBytes;
    std::size_t packageBytes;
};

enum class PackageStatus {
    Ok, FormatRejected, InputError, SizeLimit, Cancelled, InvalidContent, OutOfMemory,
    WriteError, PalmTextLengthMismatch, UnsupportedBookType, UnsupportedFont,
    UnsupportedMedia, UnsupportedFlow, UnsupportedResource
};

struct PackageResult {
    PackageStatus status;
    ProbeStatus probeStatus = ProbeStatus::Ok;
    BookKind kind = BookKind::Unknown;
    std::array<wchar_t, 11> asin{};
    std::wstring title;
    bool usedKf7Fallback = false;
};

// Entry slices are borrowed only during the call. A failed operation can leave
// partially written entries. The sink must own the staging area and discard it
// after failure. The binary input stream must be opened at byte zero.
using PackageEntrySink = std::function<bool(std::string_view path, std::string_view data)>;
using IsCancelled = std::function<bool()>;
PackageResult WriteMobiPackage(FILE* source, const PackageLimits& limits,
    const PackageEntrySink& sink, const IsCancelled& cancelled = {}, bool allowKf7Fallback = false);

const char* PackageDiagnostic(PackageStatus status);

}
