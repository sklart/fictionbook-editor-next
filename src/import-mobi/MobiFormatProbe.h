#pragma once

#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>

namespace FbeMobi {

enum class BookKind { Unknown, PalmDoc, Kf7, Kf8, Hybrid };
enum class ProbeStatus {
    Ok, IoError, ShortHeader, UnsupportedSignature, InvalidRecordTable,
    InvalidHeader, UnsupportedVariant, UnsupportedEncoding, Protected, FixedLayout
};

struct FormatProbeResult {
    ProbeStatus status;
    BookKind kind = BookKind::Unknown;
    uint32_t encoding = 0;
};

struct BookMetadata {
    std::wstring title;
    std::wstring authors;
    std::wstring language;
    uint32_t textRecords = 0;
    std::optional<uint32_t> rasterImages;
    std::wstring kf7Title;
};

// Reads container metadata only and restores the original position on every path.
// The caller keeps exclusive ownership of the stream and must use binary mode.
// On rejection the optional metadata output is empty, including for protected books.
FormatProbeResult ProbeFormat(FILE* source, BookMetadata* metadata = nullptr);
const char* ProbeDiagnostic(ProbeStatus status);

}
