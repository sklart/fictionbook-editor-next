#include "MobiFormatProbe.h"

#include <array>
#include <cstring>
#include <limits>
#include <optional>

namespace FbeMobi {
namespace {

constexpr uint32_t DatabaseHeader = 78;
constexpr uint32_t RecordEntry = 8;
constexpr uint32_t TextHeader = 16;
constexpr uint32_t MobiMinimumHeader = 24;
constexpr uint32_t ExthFlagOffset = 112;
constexpr uint32_t DrmOffset = 148;
constexpr uint32_t ExthBoundaryTag = 121;
constexpr uint32_t Unset = (std::numeric_limits<uint32_t>::max)();

uint32_t Read16(const unsigned char* bytes)
{
    return (static_cast<uint32_t>(bytes[0]) << 8) | bytes[1];
}

uint32_t Read32(const unsigned char* bytes)
{
    return (Read16(bytes) << 16) | Read16(bytes + 2);
}

struct Record {
    uint32_t first;
    uint32_t last;

    uint32_t Size() const { return last - first; }
};

template<size_t Size>
bool ReadAt(FILE* source, uint32_t offset, std::array<unsigned char, Size>& bytes)
{
    return _fseeki64(source, offset, SEEK_SET) == 0 &&
        std::fread(bytes.data(), 1, bytes.size(), source) == bytes.size();
}

template<size_t Size>
bool ReadRecord(FILE* source, Record record, uint32_t offset, std::array<unsigned char, Size>& bytes)
{
    return offset <= record.Size() && bytes.size() <= record.Size() - offset &&
        ReadAt(source, record.first + offset, bytes);
}

std::optional<Record> RecordAt(FILE* source, uint32_t index, uint32_t count, uint32_t length)
{
    const uint32_t entryOffset = DatabaseHeader + index * RecordEntry;
    std::array<unsigned char, 4> first{};
    std::array<unsigned char, 4> last{};
    if (!ReadAt(source, entryOffset, first) ||
        (index + 1 < count && !ReadAt(source, entryOffset + RecordEntry, last)))
        return std::nullopt;
    const Record record{Read32(first.data()), index + 1 < count ? Read32(last.data()) : length};
    if (record.first < DatabaseHeader + count * RecordEntry ||
        record.last > length || record.first >= record.last)
        return std::nullopt;
    return record;
}

struct Header {
    uint32_t version = 0;
    uint32_t encoding = 0;
    uint32_t textRecords = 0;
    std::optional<uint32_t> secondHeader;
};

ProbeStatus ReadExth(FILE* source, Record record, uint32_t offset, Header& result)
{
    std::array<unsigned char, 12> header{};
    if (!ReadRecord(source, record, offset, header) || std::memcmp(header.data(), "EXTH", 4))
        return ProbeStatus::InvalidHeader;
    const uint32_t size = Read32(header.data() + 4);
    const uint32_t entries = Read32(header.data() + 8);
    if (size < header.size() || size > record.Size() - offset ||
        entries > (size - header.size()) / 8 || entries > (std::numeric_limits<uint16_t>::max)())
        return ProbeStatus::InvalidHeader;
    const uint32_t end = offset + size;
    uint32_t position = offset + static_cast<uint32_t>(header.size());
    for (uint32_t index = 0; index != entries; ++index) {
        std::array<unsigned char, 8> entry{};
        if (end - position < entry.size() || !ReadRecord(source, record, position, entry))
            return ProbeStatus::InvalidHeader;
        const uint32_t entrySize = Read32(entry.data() + 4);
        if (entrySize < entry.size() || entrySize > end - position)
            return ProbeStatus::InvalidHeader;
        if (Read32(entry.data()) == ExthBoundaryTag) {
            std::array<unsigned char, 4> value{};
            if (result.secondHeader || entrySize != entry.size() + value.size() ||
                !ReadRecord(source, record, position + static_cast<uint32_t>(entry.size()), value))
                return ProbeStatus::InvalidHeader;
            result.secondHeader = Read32(value.data());
        }
        position += entrySize;
    }
    return ProbeStatus::Ok;
}

ProbeStatus ReadHeader(FILE* source, Record record, bool palm, Header& result)
{
    std::array<unsigned char, TextHeader> text{};
    if (!ReadRecord(source, record, 0, text))
        return ProbeStatus::InvalidHeader;
    if (Read16(text.data() + 12) != 0)
        return ProbeStatus::Protected;
    const auto compression = Read16(text.data());
    if (compression != 1 && compression != 2 && (palm || compression != 17480))
        return ProbeStatus::UnsupportedVariant;
    result.textRecords = Read16(text.data() + 8);
    if (!result.textRecords || !Read32(text.data() + 4) || !Read16(text.data() + 10))
        return ProbeStatus::InvalidHeader;
    if (palm)
        return ProbeStatus::Ok;

    std::array<unsigned char, MobiMinimumHeader> mobi{};
    if (!ReadRecord(source, record, TextHeader, mobi) || std::memcmp(mobi.data(), "MOBI", 4))
        return ProbeStatus::InvalidHeader;
    const uint32_t length = Read32(mobi.data() + 4);
    const uint32_t available = record.Size() - TextHeader;
    // Older MOBI headers can leave the length field at zero.
    if ((length == 0 && Read32(mobi.data() + 20) > 3) ||
        (length != 0 && (length < MobiMinimumHeader || length > available)))
        return ProbeStatus::InvalidHeader;

    if (length >= DrmOffset + 8) {
        std::array<unsigned char, 8> drm{};
        if (!ReadRecord(source, record, TextHeader + DrmOffset, drm))
            return ProbeStatus::IoError;
        const uint32_t address = Read32(drm.data());
        const uint32_t count = Read32(drm.data() + 4);
        if (address != Unset && address != 0 && count != 0 && count != Unset)
            return ProbeStatus::Protected;
    }

    result.encoding = Read32(mobi.data() + 12);
    result.version = Read32(mobi.data() + 20);
    if (!result.version || result.version > 8)
        return ProbeStatus::UnsupportedVariant;
    if (result.encoding != 65001 && result.encoding != 1252)
        return ProbeStatus::UnsupportedEncoding;

    if (length >= ExthFlagOffset + 4) {
        std::array<unsigned char, 4> flags{};
        if (!ReadRecord(source, record, TextHeader + ExthFlagOffset, flags))
            return ProbeStatus::IoError;
        if (Read32(flags.data()) & 0x40)
            return ReadExth(source, record, TextHeader + length, result);
    }
    return ProbeStatus::Ok;
}

FormatProbeResult Inspect(FILE* source)
{
    if (_fseeki64(source, 0, SEEK_END) != 0)
        return {ProbeStatus::IoError};
    const auto fileLength = _ftelli64(source);
    if (fileLength < 0)
        return {ProbeStatus::IoError};
    if (fileLength > Unset)
        return {ProbeStatus::UnsupportedVariant};
    const auto length = static_cast<uint32_t>(fileLength);

    std::array<unsigned char, DatabaseHeader> header{};
    if (length < DatabaseHeader)
        return {ProbeStatus::ShortHeader};
    if (!ReadAt(source, 0, header))
        return {ProbeStatus::IoError};
    const auto* signature = header.data() + 60;
    const bool palm = std::memcmp(signature, "TEXtREAd", 8) == 0;
    if ((!palm && std::memcmp(signature, "BOOKMOBI", 8)) ||
        (Read16(header.data() + 32) & 1))
        return {ProbeStatus::UnsupportedSignature};

    const uint32_t count = Read16(header.data() + 76);
    const uint32_t tableEnd = DatabaseHeader + count * RecordEntry;
    if (count < 2 || tableEnd >= length || Read32(header.data() + 72) != 0)
        return {ProbeStatus::InvalidRecordTable};
    // Palm database limits the number of records to a 16-bit count.
    uint32_t previous = 0;
    if (_fseeki64(source, DatabaseHeader, SEEK_SET) != 0)
        return {ProbeStatus::IoError};
    for (uint32_t index = 0; index != count; ++index) {
        std::array<unsigned char, RecordEntry> entry{};
        if (std::fread(entry.data(), 1, entry.size(), source) != entry.size())
            return {ProbeStatus::IoError};
        const uint32_t offset = Read32(entry.data());
        if (offset >= length || offset < tableEnd || offset <= previous)
            return {ProbeStatus::InvalidRecordTable};
        previous = offset;
    }

    const auto firstRecord = RecordAt(source, 0, count, length);
    if (!firstRecord)
        return {ProbeStatus::InvalidRecordTable};
    Header first;
    const auto status = ReadHeader(source, *firstRecord, palm, first);
    if (status != ProbeStatus::Ok)
        return {status};
    if (first.textRecords >= count)
        return {ProbeStatus::InvalidRecordTable};
    if (palm)
        return {ProbeStatus::Ok, BookKind::PalmDoc};
    if (!first.secondHeader || *first.secondHeader == Unset)
        return {ProbeStatus::Ok, first.version == 8 ? BookKind::Kf8 : BookKind::Kf7, first.encoding};

    const uint32_t second = *first.secondHeader;
    if (first.version == 8 || second <= first.textRecords + 1 || second >= count - 1)
        return {ProbeStatus::InvalidHeader};
    const auto boundaryRecord = RecordAt(source, second - 1, count, length);
    const auto secondRecord = RecordAt(source, second, count, length);
    std::array<unsigned char, 8> boundary{};
    if (!boundaryRecord || !secondRecord || !ReadRecord(source, *boundaryRecord, 0, boundary) ||
        std::memcmp(boundary.data(), "BOUNDARY", 8))
        return {ProbeStatus::InvalidHeader};
    Header newer;
    const auto secondStatus = ReadHeader(source, *secondRecord, false, newer);
    if (secondStatus != ProbeStatus::Ok)
        return {secondStatus};
    if (newer.version != 8 || newer.textRecords >= count - second ||
        (newer.secondHeader && *newer.secondHeader != Unset))
        return {ProbeStatus::InvalidHeader};
    return {ProbeStatus::Ok, BookKind::Hybrid, newer.encoding};
}

}

FormatProbeResult ProbeFormat(FILE* source)
{
    if (!source)
        return {ProbeStatus::IoError};
    const auto position = _ftelli64(source);
    if (position < 0)
        return {ProbeStatus::IoError};
    const auto result = Inspect(source);
    return _fseeki64(source, position, SEEK_SET) == 0 ? result : FormatProbeResult{ProbeStatus::IoError};
}

const char* ProbeDiagnostic(ProbeStatus status)
{
    switch (status) {
    case ProbeStatus::Ok: return "ok";
    case ProbeStatus::IoError: return "io-error";
    case ProbeStatus::ShortHeader: return "short-header";
    case ProbeStatus::UnsupportedSignature: return "unsupported-signature";
    case ProbeStatus::InvalidRecordTable: return "bad-record-table";
    case ProbeStatus::InvalidHeader: return "invalid-header";
    case ProbeStatus::UnsupportedVariant: return "unsupported-variant";
    case ProbeStatus::UnsupportedEncoding: return "unsupported-encoding";
    case ProbeStatus::Protected: return "protected";
    }
    return "invalid-probe-status";
}

}
