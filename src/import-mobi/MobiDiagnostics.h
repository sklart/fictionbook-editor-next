#pragma once

#include "MobiConversion.h"

#include <objidl.h>

namespace FbeMobi {

using ImportPhaseTimes = std::array<ULONGLONG, 3>;

struct ProbeFailureMessage {
    const wchar_t* code{};
    const wchar_t* key{};
    const wchar_t* fallback{};
};

inline ProbeFailureMessage DescribeProbeFailure(ProbeStatus status)
{
    switch (status) {
    case ProbeStatus::Protected:
        return {L"mobi-protected", L"fbe.import_mobi.protected", L"The book is protected."};
    case ProbeStatus::FixedLayout:
        return {L"mobi-fixed-layout", L"fbe.import_mobi.fixed_layout", L"Fixed-layout books are not supported."};
    case ProbeStatus::ShortHeader:
    case ProbeStatus::InvalidHeader:
        return {L"mobi-invalid-header", L"fbe.import_mobi.report.invalid_header",
            L"The Mobipocket book header is missing or invalid."};
    case ProbeStatus::InvalidRecordTable:
        return {L"mobi-invalid-record-table", L"fbe.import_mobi.report.invalid_record_table",
            L"The Mobipocket record table is invalid."};
    case ProbeStatus::UnsupportedEncoding:
        return {L"mobi-unsupported-encoding", L"fbe.import_mobi.report.unsupported_encoding",
            L"The book uses an unsupported text encoding."};
    default:
        return {};
    }
}

HRESULT SaveMobiDiagnostics(const ImportOptions& options, const ImportPhaseTimes& started, ULONGLONG finished,
    const PackageResult& package, HRESULT importResult, IStream* fb2, const IsCancelled& cancelled,
    std::wstring& writtenFiles) noexcept;

}
