#pragma once

#include <cstdint>
#include <array>
#include <atomic>
#include <functional>
#include <map>
#include <string>
#include <vector>

// Include after stdafx.h, which provides the editor's MSXML6 type library.
namespace Fb2Operations {

struct Source {
    std::wstring path;
    std::wstring xml; // Nonempty for a detached snapshot of the open book.
};

struct Error {
    std::wstring message;
};

struct BookInfo {
    std::wstring title, author, language;
    std::vector<std::wstring> sections, warnings;
    size_t noteCount{}, imageCount{};
    uint64_t size{};
};

struct Result {
    MSXML2::IXMLDOMDocument2Ptr document;
    size_t sectionCount{}, noteCount{}, imageCount{}, renamedIds{};
    std::vector<std::wstring> warnings;
};

using Cancel = std::function<bool()>;

MSXML2::IXMLDOMDocument2Ptr Load(const Source& source);
BookInfo Analyze(const Source& source, const Cancel& cancel = {});
Result Merge(const std::vector<Source>& sources, size_t metadataSource, const Cancel& cancel = {});
Result Split(const Source& source, size_t sectionIndex, const Cancel& cancel = {});
Result Split(const Source& source, size_t sectionIndex,
    const std::map<size_t, std::wstring>& outputNames, const Cancel& cancel = {});
void Validate(const MSXML2::IXMLDOMDocument2Ptr& document,
    const std::wstring& schemaPath, const Cancel& cancel = {});
void ValidateSemantics(const MSXML2::IXMLDOMDocument2Ptr& document, const Cancel& cancel,
    std::vector<std::wstring>& warnings, const std::atomic_bool* cancelled = nullptr);
std::array<BYTE, 32> BinarySha256(const std::wstring& base64);

}
