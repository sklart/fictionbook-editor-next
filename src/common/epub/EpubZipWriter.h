#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>
#include <zlib.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "../ExportFileTransaction.h"
#endif

namespace FbeEpubPackage {

class Crc32 {
public:
    Crc32() { Init(); }

    std::uint32_t Compute(std::string_view data) const {
        std::uint32_t crc = 0xFFFFFFFFu;
        for (std::uint8_t b : data) {
            crc = table_[(crc ^ b) & 0xFFu] ^ (crc >> 8u);
        }
        return crc ^ 0xFFFFFFFFu;
    }

private:
    void Init() {
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k) {
                c = (c & 1u) ? (0xEDB88320u ^ (c >> 1u)) : (c >> 1u);
            }
            table_[i] = c;
        }
    }

    std::array<std::uint32_t, 256> table_{};
};

class ZipWriter {
public:
    bool Open(const std::filesystem::path& path, std::wstring* error) {
#ifdef _WIN32
        std::wstring temporary;
        if (FAILED(files_.Stage(path.wstring(), temporary))) { SetError(error, L"Cannot stage output EPUB file: " + path.wstring()); return false; }
        out_.open(std::filesystem::path(temporary), std::ios::binary | std::ios::trunc);
#else
        out_.open(path, std::ios::binary | std::ios::trunc);
#endif
        if (!out_) {
            SetError(error, L"Cannot create output EPUB file: " + path.wstring());
            return false;
        }
        return true;
    }

    bool AddFile(const std::string& pathUtf8, const std::vector<std::uint8_t>& data, std::wstring* error, bool store = false) {
        const auto* bytes = data.empty() ? "" : reinterpret_cast<const char*>(data.data());
        return AddFileView(pathUtf8, std::string_view(bytes, data.size()), error, store);
    }

    bool AddFileView(std::string_view pathUtf8, std::string_view data, std::wstring* error, bool store = false) {
        if (!out_) {
            SetError(error, L"ZIP writer is not open");
            return false;
        }
        if (pathUtf8.empty()) {
            SetError(error, L"ZIP entry path is empty");
            return false;
        }
        if constexpr (sizeof(std::size_t) > sizeof(std::uint32_t)) {
            if (data.size() > 0xFFFFFFFFull) {
                SetError(error, L"ZIP64 is not implemented in the built-in writer");
                return false;
            }
        }
        if (pathUtf8.size() > 0xFFFFu) {
            SetError(error, L"ZIP entry path is too long");
            return false;
        }

        Entry e;
        e.path = pathUtf8;
        e.crc = crc_.Compute(data);
        e.size = static_cast<std::uint32_t>(data.size());
        e.method = store ? 0 : 8;
        e.offset = Tell32(error);
        if (error && !error->empty()) return false;

        // Local file header.
        Write32(0x04034b50u);
        Write16(e.method ? 20 : 10);
        Write16(0x0800);      // UTF-8 file names.
        Write16(e.method);
        Write16(0);           // file time.
        Write16(0);           // file date.
        Write32(e.crc);
        Write32(e.method ? 0 : e.size); // patched after streaming raw Deflate
        Write32(e.size);
        Write16(static_cast<std::uint16_t>(e.path.size()));
        Write16(0);           // extra field length. Important for EPUB mimetype.
        out_.write(e.path.data(), static_cast<std::streamsize>(e.path.size()));
        if (e.method) {
            z_stream stream{};
            if (deflateInit2(&stream, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
                SetError(error, L"Cannot initialize EPUB compression"); return false;
            }
            std::array<std::uint8_t, 65536> buffer{};
            std::size_t offset = 0;
            std::uint64_t compressedSize = 0;
            int result = Z_OK;
            while (result != Z_STREAM_END) {
                if (stream.avail_in == 0 && offset < data.size()) {
                    const std::size_t count = (std::min)(data.size() - offset, static_cast<std::size_t>(65536));
                    stream.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(data.data() + offset));
                    stream.avail_in = static_cast<uInt>(count); offset += count;
                }
                stream.next_out = buffer.data(); stream.avail_out = static_cast<uInt>(buffer.size());
                result = deflate(&stream, offset == data.size() ? Z_FINISH : Z_NO_FLUSH);
                const std::size_t produced = buffer.size() - stream.avail_out;
                compressedSize += produced;
                if (compressedSize > 0xFFFFFFFFull || (result != Z_OK && result != Z_STREAM_END)) break;
                if (produced) out_.write(reinterpret_cast<const char*>(buffer.data()), static_cast<std::streamsize>(produced));
                if (!out_) break;
            }
            const int closed = deflateEnd(&stream);
            if (result != Z_STREAM_END || closed != Z_OK || compressedSize > 0xFFFFFFFFull || !out_) {
                SetError(error, L"Failed while compressing EPUB entry"); return false;
            }
            e.compressedSize = static_cast<std::uint32_t>(compressedSize);
            const auto end = out_.tellp();
            if (end < 0 || static_cast<std::uint64_t>(end) > 0xFFFFFFFFull) { SetError(error, L"Built-in ZIP writer does not support ZIP64 output"); return false; }
            out_.seekp(static_cast<std::streamoff>(e.offset) + 18); Write32(e.compressedSize); out_.seekp(end);
        } else if (!data.empty()) {
            out_.write(data.data(), static_cast<std::streamsize>(data.size()));
        }
        if (!e.method) e.compressedSize = e.size;
        if (!out_) {
            SetError(error, L"Failed while writing ZIP local entry");
            return false;
        }

        entries_.push_back(e);
        return true;
    }

    bool Close(std::wstring* error) {
        if (!out_) return true;

        const std::uint32_t centralOffset = Tell32(error);
        if (error && !error->empty()) return false;

        for (const Entry& e : entries_) {
            Write32(0x02014b50u);
            Write16(0x0314);       // version made by: Unix-ish + 2.0.
            Write16(e.method ? 20 : 10);
            Write16(0x0800);       // UTF-8 file names.
            Write16(e.method);
            Write16(0);
            Write16(0);
            Write32(e.crc);
            Write32(e.compressedSize);
            Write32(e.size);
            Write16(static_cast<std::uint16_t>(e.path.size()));
            Write16(0);            // extra length.
            Write16(0);            // comment length.
            Write16(0);            // disk number start.
            Write16(0);            // internal attributes.
            Write32(0);            // external attributes.
            Write32(e.offset);
            out_.write(e.path.data(), static_cast<std::streamsize>(e.path.size()));
        }

        const std::uint32_t centralSize = Tell32(error) - centralOffset;
        if (error && !error->empty()) return false;

        if (entries_.size() > 0xFFFFu) {
            SetError(error, L"Too many ZIP entries for non-ZIP64 writer");
            return false;
        }

        WriteEndOfCentralDirectory(
            static_cast<std::uint16_t>(entries_.size()),
            centralSize,
            centralOffset);

        out_.close();
        if (!out_) {
            SetError(error, L"Failed to finalize ZIP/EPUB file");
            return false;
        }
#ifdef _WIN32
        const HRESULT committed = files_.Commit();
        if (FAILED(committed)) {
            std::wostringstream message;
            message << L"Cannot replace output EPUB file (HRESULT 0x" << std::hex << std::uppercase
                << std::setfill(L'0') << std::setw(8) << static_cast<unsigned long>(committed) << L")";
            SetError(error, message.str()); return false;
        }
#endif
        return true;
    }

private:
#ifdef _WIN32
    FbeExport::FileTransaction files_;
#endif
    struct Entry {
        std::string path;
        std::uint32_t crc = 0;
        std::uint32_t size = 0;
        std::uint32_t compressedSize = 0;
        std::uint16_t method = 0;
        std::uint32_t offset = 0;
    };

    void SetError(std::wstring* error, const std::wstring& message) const {
        if (error) *error = message;
    }

    std::uint32_t Tell32(std::wstring* error) {
        const auto pos = out_.tellp();
        if (pos < 0 || static_cast<std::uint64_t>(pos) > 0xFFFFFFFFull) {
            SetError(error, L"Built-in ZIP writer does not support ZIP64 output");
            return 0;
        }
        return static_cast<std::uint32_t>(pos);
    }

    static void Append16(std::vector<char>& bytes, std::uint16_t v) {
        bytes.push_back(static_cast<char>(v & 0xFFu));
        bytes.push_back(static_cast<char>((v >> 8u) & 0xFFu));
    }

    static void Append32(std::vector<char>& bytes, std::uint32_t v) {
        bytes.push_back(static_cast<char>(v & 0xFFu));
        bytes.push_back(static_cast<char>((v >> 8u) & 0xFFu));
        bytes.push_back(static_cast<char>((v >> 16u) & 0xFFu));
        bytes.push_back(static_cast<char>((v >> 24u) & 0xFFu));
    }

    void WriteEndOfCentralDirectory(std::uint16_t entryCount,
                                    std::uint32_t centralSize,
                                    std::uint32_t centralOffset) {
        std::vector<char> eocd;
        eocd.reserve(22);
        Append32(eocd, 0x06054b50u);
        Append16(eocd, 0); // disk number
        Append16(eocd, 0); // central directory disk
        Append16(eocd, entryCount);
        Append16(eocd, entryCount);
        Append32(eocd, centralSize);
        Append32(eocd, centralOffset);
        Append16(eocd, 0); // comment length
        out_.write(eocd.data(), static_cast<std::streamsize>(eocd.size()));
    }

    void Write16(std::uint16_t v) {
        char b[2] = {
            static_cast<char>(v & 0xFFu),
            static_cast<char>((v >> 8u) & 0xFFu)
        };
        out_.write(b, 2);
    }

    void Write32(std::uint32_t v) {
        char b[4] = {
            static_cast<char>(v & 0xFFu),
            static_cast<char>((v >> 8u) & 0xFFu),
            static_cast<char>((v >> 16u) & 0xFFu),
            static_cast<char>((v >> 24u) & 0xFFu)
        };
        out_.write(b, 4);
    }

    std::ofstream out_;
    std::vector<Entry> entries_;
    Crc32 crc_;
};

}
