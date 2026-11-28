#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace FbeFb3 {

inline constexpr std::wstring_view ContactDescriptionPrefix = L"FBE Next FB2 contacts v1:";

struct ContactField {
    bool homePage;
    std::wstring_view value;
};

// The description contains tagged, length-prefixed UTF-16 fields. Keeping
// them on the subject also keeps contacts separate for people with the same ID.
inline void AppendContactField(std::wstring& description, bool homePage, std::wstring_view value) {
    if (description.empty()) description += ContactDescriptionPrefix;
    description += homePage ? L'H' : L'E';
    description += std::to_wstring(value.size());
    description += L':';
    description += value;
}

inline std::optional<std::vector<ContactField>> ReadContactFields(std::wstring_view description) {
    if (description.substr(0, ContactDescriptionPrefix.size()) != ContactDescriptionPrefix) return std::nullopt;
    description.remove_prefix(ContactDescriptionPrefix.size());
    std::vector<ContactField> fields;
    while (!description.empty()) {
        const wchar_t type = description.front();
        description.remove_prefix(1);
        if (type != L'H' && type != L'E') return std::nullopt;
        const auto delimiter = description.find(L':');
        if (delimiter == 0 || delimiter == std::wstring_view::npos) return std::nullopt;
        const auto digits = description.substr(0, delimiter);
        description.remove_prefix(delimiter + 1);
        size_t length = 0;
        for (const wchar_t digit : digits) {
            if (digit < L'0' || digit > L'9') return std::nullopt;
            const auto value = static_cast<size_t>(digit - L'0');
            if (value > description.size() || length > (description.size() - value) / 10) return std::nullopt;
            length = length * 10 + value;
        }
        fields.push_back({type == L'H', description.substr(0, length)});
        description.remove_prefix(length);
    }
    if (fields.empty()) return std::nullopt;
    return fields;
}

}
