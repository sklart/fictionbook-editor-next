#include "MobiFormatProbe.h"

#include <windows.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <optional>
#include <string_view>

namespace FbeMobi {
namespace {

constexpr uint32_t DatabaseHeader = 78;
constexpr uint32_t RecordEntry = 8;
constexpr uint32_t TextHeader = 16;
constexpr uint32_t MobiMinimumHeader = 24;
constexpr uint32_t FullNameOffset = 68;
constexpr uint32_t FirstImageOffset = 92;
constexpr uint32_t ExthFlagOffset = 112;
constexpr uint32_t DrmOffset = 148;
constexpr uint32_t ExthBoundaryTag = 121;
constexpr uint32_t ExthFixedLayoutTag = 122;
constexpr uint32_t ExthAuthorTag = 100;
constexpr uint32_t ExthTitleTag = 503;
constexpr uint32_t ExthLanguageTag = 524;
constexpr uint32_t Unset = (std::numeric_limits<uint32_t>::max)();
constexpr uint32_t MaximumMetadataBytes = 512;
constexpr uint32_t MaximumImageProbeRecords = 4096;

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

struct TextField {
    uint32_t offset = 0;
    uint32_t size = 0;
};

struct Header {
    uint32_t version = 0;
    uint32_t encoding = 0;
    uint32_t textRecords = 0;
    std::optional<uint32_t> secondHeader;
    uint32_t mobiLength = 0;
    TextField title;
    TextField language;
    std::array<TextField, 8> authors{};
    std::size_t authorCount = 0;
    bool fixedLayout = false;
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
        const auto tag = Read32(entry.data());
        const TextField field{position + static_cast<uint32_t>(entry.size()),
            entrySize - static_cast<uint32_t>(entry.size())};
        if (tag == ExthBoundaryTag) {
            std::array<unsigned char, 4> value{};
            if (result.secondHeader || entrySize != entry.size() + value.size() ||
                !ReadRecord(source, record, position + static_cast<uint32_t>(entry.size()), value))
                return ProbeStatus::InvalidHeader;
            result.secondHeader = Read32(value.data());
        } else if (field.size && field.size <= MaximumMetadataBytes) {
            if (tag == ExthFixedLayoutTag && !result.fixedLayout) {
                char flag[MaximumMetadataBytes];
                if (_fseeki64(source, record.first + field.offset, SEEK_SET) != 0 ||
                    std::fread(flag, 1, field.size, source) != field.size)
                    return ProbeStatus::IoError;
                const std::string_view value(flag, field.size);
                constexpr std::string_view padding(" \t\r\n\0", 5);
                const auto first = value.find_first_not_of(padding);
                const auto last = value.find_last_not_of(padding);
                result.fixedLayout = first != std::string_view::npos && last - first == 3 &&
                    _strnicmp(value.data() + first, "true", 4) == 0;
            } else if (tag == ExthTitleTag && !result.title.size)
                result.title = field;
            else if (tag == ExthLanguageTag && !result.language.size)
                result.language = field;
            else if (tag == ExthAuthorTag && result.authorCount < result.authors.size())
                result.authors[result.authorCount++] = field;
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
    result.mobiLength = length;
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

std::wstring DecodeMetadata(const char* bytes, uint32_t size, uint32_t encoding)
{
    const auto end = std::find(bytes, bytes + size, '\0');
    std::array<wchar_t, MaximumMetadataBytes> value{};
    const auto length = MultiByteToWideChar(encoding, encoding == CP_UTF8 ? MB_ERR_INVALID_CHARS : 0,
        bytes, static_cast<int>(end - bytes), value.data(), static_cast<int>(value.size()));
    if (length <= 0)
        return {};
    for (int i = 0; i < length; ++i) {
        auto& ch = value[static_cast<std::size_t>(i)];
        if (ch < 32 || (ch >= 0x7f && ch <= 0x9f) || ch == 0x2028 || ch == 0x2029)
            ch = L' ';
    }
    return std::wstring(value.data(), static_cast<std::size_t>(length));
}

std::wstring ReadTextField(FILE* source, Record record, TextField field, uint32_t encoding)
{
    if (!field.size || field.size > MaximumMetadataBytes || field.offset > record.Size() ||
        field.size > record.Size() - field.offset)
        return {};
    char bytes[MaximumMetadataBytes];
    if (_fseeki64(source, record.first + field.offset, SEEK_SET) != 0 ||
        std::fread(bytes, 1, field.size, source) != field.size)
        return {};
    return DecodeMetadata(bytes, field.size, encoding);
}

void ReadMetadata(FILE* source, Record record, const Header& header, BookMetadata& metadata)
{
    metadata.textRecords = header.textRecords;
    metadata.title = ReadTextField(source, record, header.title, header.encoding);
    metadata.language = ReadTextField(source, record, header.language, header.encoding);
    std::array<unsigned char, 12> fields{};
    if (header.mobiLength >= FullNameOffset + fields.size() &&
        ReadRecord(source, record, TextHeader + FullNameOffset, fields)) {
        if (metadata.title.empty())
            metadata.title = ReadTextField(source, record,
                {Read32(fields.data()), Read32(fields.data() + 4)}, header.encoding);
        if (metadata.language.empty()) {
            wchar_t name[LOCALE_NAME_MAX_LENGTH]{};
            const auto locale = Read32(fields.data() + 8);
            if (locale && locale <= 0xffff && LCIDToLocaleName(locale, name, _countof(name),
                    LOCALE_ALLOW_NEUTRAL_NAMES) > 0)
                metadata.language = name;
        }
    }
    for (std::size_t i = 0; i < header.authorCount; ++i) {
        auto author = ReadTextField(source, record, header.authors[i], header.encoding);
        if (!author.empty()) {
            if (!metadata.authors.empty()) metadata.authors += L", ";
            metadata.authors += author;
        }
    }
}

std::optional<uint32_t> CountRasterImages(FILE* source, Record headerRecord, const Header& header,
    uint32_t recordCount, uint32_t length)
{
    std::array<unsigned char, 4> index{};
    if (header.mobiLength < FirstImageOffset + index.size() ||
        !ReadRecord(source, headerRecord, TextHeader + FirstImageOffset, index))
        return {};
    auto first = Read32(index.data());
    if (first == Unset)
        first = header.textRecords + 1;
    const auto end = header.secondHeader && *header.secondHeader != Unset ?
        *header.secondHeader - 1 : recordCount;
    if (first <= header.textRecords || first > end || end - first > MaximumImageProbeRecords)
        return {};
    uint32_t images = 0;
    for (auto i = first; i < end; ++i) {
        const auto record = RecordAt(source, i, recordCount, length);
        if (!record)
            return {};
        std::array<unsigned char, 8> prefix{};
        const auto size = (std::min)(record->Size(), static_cast<uint32_t>(prefix.size()));
        if (size < 4)
            continue;
        if (_fseeki64(source, record->first, SEEK_SET) != 0 ||
            std::fread(prefix.data(), 1, size, source) != size)
            return {};
        if (std::memcmp(prefix.data(), "\xe9\x8e\x0d\x0a", 4) == 0 ||
            (size == 8 && std::memcmp(prefix.data(), "BOUNDARY", 8) == 0))
            break;
        const auto bmpSize = static_cast<uint32_t>(prefix[2]) | (static_cast<uint32_t>(prefix[3]) << 8) |
            (static_cast<uint32_t>(prefix[4]) << 16) | (static_cast<uint32_t>(prefix[5]) << 24);
        if (std::memcmp(prefix.data(), "\xff\xd8\xff", 3) == 0 ||
            std::memcmp(prefix.data(), "GIF8", 4) == 0 ||
            (size == 8 && std::memcmp(prefix.data(), "\x89PNG\r\n\x1a\n", 8) == 0) ||
            (size >= 6 && std::memcmp(prefix.data(), "BM", 2) == 0 && bmpSize == record->Size()))
            ++images;
    }
    return images;
}

FormatProbeResult Inspect(FILE* source, BookMetadata* metadata)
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
    if (palm) {
        if (metadata) {
            metadata->title = DecodeMetadata(reinterpret_cast<const char*>(header.data()), 32, CP_UTF8);
            metadata->textRecords = first.textRecords;
            metadata->rasterImages = 0;
        }
        return {ProbeStatus::Ok, BookKind::PalmDoc};
    }

    // Standalone KF8 files can carry an EXTH 121 index left over from a hybrid.
    // Match libmobi's boundary check, while rejecting an actual hybrid marker
    // in a file whose first header already identifies itself as KF8.
    if (first.version == 8 && first.secondHeader && *first.secondHeader != Unset) {
        const auto second = *first.secondHeader;
        if (second == 0 || second > count)
            return {ProbeStatus::InvalidHeader};
        const auto record = RecordAt(source, second - 1, count, length);
        if (!record)
            return {ProbeStatus::InvalidHeader};
        std::array<unsigned char, 8> marker{};
        if (record->Size() >= marker.size()) {
            if (!ReadRecord(source, *record, 0, marker))
                return {ProbeStatus::IoError};
            if (std::memcmp(marker.data(), "BOUNDARY", marker.size()) == 0)
                return {ProbeStatus::InvalidHeader};
        }
        first.secondHeader.reset();
    }
    if (!first.secondHeader || *first.secondHeader == Unset) {
        const auto kind = first.version == 8 ? BookKind::Kf8 : BookKind::Kf7;
        if (first.fixedLayout)
            return {ProbeStatus::FixedLayout, kind, first.encoding};
        if (metadata) {
            ReadMetadata(source, *firstRecord, first, *metadata);
            metadata->rasterImages = CountRasterImages(source, *firstRecord, first, count, length);
        }
        return {ProbeStatus::Ok, kind, first.encoding};
    }

    const uint32_t second = *first.secondHeader;
    if (second <= first.textRecords + 1 || second >= count - 1)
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
    if (first.fixedLayout || newer.fixedLayout)
        return {ProbeStatus::FixedLayout, BookKind::Hybrid, newer.encoding};
    if (metadata) {
        ReadMetadata(source, *secondRecord, newer, *metadata);
        BookMetadata legacy;
        ReadMetadata(source, *firstRecord, first, legacy);
        metadata->kf7Title.swap(legacy.title);
        if (metadata->title.empty()) metadata->title = metadata->kf7Title;
        if (metadata->authors.empty()) metadata->authors.swap(legacy.authors);
        if (metadata->language.empty()) metadata->language.swap(legacy.language);
        metadata->rasterImages = CountRasterImages(source, *firstRecord, first, count, length);
    }
    return {ProbeStatus::Ok, BookKind::Hybrid, newer.encoding};
}

}

FormatProbeResult ProbeFormat(FILE* source, BookMetadata* metadata)
{
    if (metadata)
        *metadata = {};
    if (!source)
        return {ProbeStatus::IoError};
    const auto position = _ftelli64(source);
    if (position < 0)
        return {ProbeStatus::IoError};
    try {
        const auto result = Inspect(source, metadata);
        if (_fseeki64(source, position, SEEK_SET) == 0)
            return result;
    } catch (...) {
        _fseeki64(source, position, SEEK_SET);
        if (metadata) *metadata = {};
        throw;
    }
    if (metadata) *metadata = {};
    return {ProbeStatus::IoError};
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
    case ProbeStatus::FixedLayout: return "fixed-layout";
    }
    return "invalid-probe-status";
}

}
