#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace FbeFb3 {

inline constexpr std::wstring_view ContactDescriptionPrefix = L"FBE Next FB2 contacts v1:";
inline constexpr std::wstring_view PersonDescriptionPrefix = L"FBE Next FB2 person v2:";
inline constexpr std::wstring_view PersonNameFlags = L"0123456789ABCDEFGHIJKLMNOPQRSTUV";

enum PersonNameFlag : unsigned {
    NicknameOnly = 1u << 0,
    HasNickname = 1u << 1,
    EmptyNickname = 1u << 2,
    EmptyLastName = 1u << 3,
    HasMiddleName = 1u << 4,
};

struct ContactField {
    bool homePage;
    std::wstring_view value;
};

struct PersonDescription {
    std::optional<unsigned> nameFlags;
    std::vector<ContactField> contacts;
};

inline std::wstring BeginPersonDescription(unsigned nameFlags) {
    std::wstring description(PersonDescriptionPrefix);
    description += PersonNameFlags[nameFlags];
    description += L':';
    return description;
}

// Both versions use tagged, length-prefixed UTF-16 fields on each subject.
inline void AppendContactField(std::wstring& description, bool homePage, std::wstring_view value) {
    description += homePage ? L'H' : L'E';
    description += std::to_wstring(value.size());
    description += L':';
    description += value;
}

inline std::optional<PersonDescription> ReadPersonDescription(std::wstring_view description) {
    PersonDescription result;
    if (description.substr(0, PersonDescriptionPrefix.size()) == PersonDescriptionPrefix) {
        description.remove_prefix(PersonDescriptionPrefix.size());
        if (description.size() < 2 || description[1] != L':') return std::nullopt;
        const auto flags = PersonNameFlags.find(description.front());
        if (flags == std::wstring_view::npos ||
            ((flags & EmptyNickname) && !(flags & HasNickname)) ||
            ((flags & NicknameOnly) && (!(flags & HasNickname) || (flags & (EmptyLastName | HasMiddleName))))) {
            return std::nullopt;
        }
        result.nameFlags = static_cast<unsigned>(flags);
        description.remove_prefix(2);
    } else if (description.substr(0, ContactDescriptionPrefix.size()) == ContactDescriptionPrefix) {
        description.remove_prefix(ContactDescriptionPrefix.size());
        if (description.empty()) return std::nullopt;
    } else return std::nullopt;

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
        result.contacts.push_back({type == L'H', description.substr(0, length)});
        description.remove_prefix(length);
    }
    return result;
}

}
