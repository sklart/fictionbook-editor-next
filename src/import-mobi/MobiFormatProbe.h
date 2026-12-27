#pragma once

#include <cstdint>
#include <cstdio>

namespace FbeMobi {

enum class BookKind { Unknown, PalmDoc, Kf7, Kf8, Hybrid };
enum class ProbeStatus {
    Ok, IoError, ShortHeader, UnsupportedSignature, InvalidRecordTable,
    InvalidHeader, UnsupportedVariant, UnsupportedEncoding, Protected
};

struct FormatProbeResult {
    ProbeStatus status;
    BookKind kind = BookKind::Unknown;
    uint32_t encoding = 0;
};

// Reads container metadata only and restores the original position on every path.
// The caller keeps exclusive ownership of the stream and must use binary mode.
FormatProbeResult ProbeFormat(FILE* source);
const char* ProbeDiagnostic(ProbeStatus status);

}
