#pragma once

#include "../../common/RuntimeLocalizationCommon.h"
#include <map>
#include <vector>

namespace FbeScripts {
inline std::wstring BatchJson(BSTR source, unsigned maxDepth = 64, unsigned maxLength = 1024 * 1024)
{
    const auto length = ::SysStringLen(source);
    if (!length || length > maxLength) CheckError(E_INVALIDARG);
    std::wstring json(source, length);
    unsigned depth = 0;
    bool quoted = false, escaped = false;
    for (const wchar_t ch : json) {
        if (quoted) {
            if (escaped) escaped = false;
            else if (ch == L'\\') escaped = true;
            else if (ch == L'"') quoted = false;
        } else if (ch == L'"') quoted = true;
        else if (ch == L'{' || ch == L'[') {
            if (++depth > maxDepth) CheckError(E_INVALIDARG);
        } else if (ch == L'}' || ch == L']') {
            if (!depth) CheckError(E_INVALIDARG);
            --depth;
        }
    }
    size_t cursor = 0;
    if (depth || !FbeRuntimeLocalization::JsonSkipValue(json, cursor)) CheckError(E_INVALIDARG);
    FbeRuntimeLocalization::JsonSkipWhitespace(json, cursor);
    if (cursor != json.size()) CheckError(E_INVALIDARG);
    return json;
}

inline bool TakeJsonToken(const std::wstring& json, size_t& cursor, wchar_t token)
{
    FbeRuntimeLocalization::JsonSkipWhitespace(json, cursor);
    if (cursor >= json.size() || json[cursor] != token) return false;
    ++cursor;
    return true;
}

inline std::wstring ReadJsonValue(const std::wstring& json, size_t& cursor)
{
    FbeRuntimeLocalization::JsonSkipWhitespace(json, cursor);
    const size_t start = cursor;
    if (!FbeRuntimeLocalization::JsonSkipValue(json, cursor)) CheckError(E_INVALIDARG);
    return json.substr(start, cursor - start);
}

inline std::map<std::wstring, std::wstring> ReadJsonObject(const std::wstring& json)
{
    size_t cursor = 0;
    std::map<std::wstring, std::wstring> values;
    if (!TakeJsonToken(json, cursor, L'{')) CheckError(E_INVALIDARG);
    if (!TakeJsonToken(json, cursor, L'}')) for (;;) {
        std::wstring key;
        if (!FbeRuntimeLocalization::JsonParseString(json, cursor, key) || !TakeJsonToken(json, cursor, L':') ||
            !values.emplace(std::move(key), ReadJsonValue(json, cursor)).second) CheckError(E_INVALIDARG);
        if (TakeJsonToken(json, cursor, L'}')) break;
        if (!TakeJsonToken(json, cursor, L',')) CheckError(E_INVALIDARG);
    }
    FbeRuntimeLocalization::JsonSkipWhitespace(json, cursor);
    if (cursor != json.size()) CheckError(E_INVALIDARG);
    return values;
}

inline std::vector<std::wstring> ReadJsonArray(const std::wstring& json)
{
    size_t cursor = 0;
    std::vector<std::wstring> values;
    if (!TakeJsonToken(json, cursor, L'[')) CheckError(E_INVALIDARG);
    if (!TakeJsonToken(json, cursor, L']')) for (;;) {
        values.push_back(ReadJsonValue(json, cursor));
        if (TakeJsonToken(json, cursor, L']')) break;
        if (!TakeJsonToken(json, cursor, L',')) CheckError(E_INVALIDARG);
    }
    FbeRuntimeLocalization::JsonSkipWhitespace(json, cursor);
    if (cursor != json.size()) CheckError(E_INVALIDARG);
    return values;
}

inline CString ReadJsonText(const std::wstring& json)
{
    size_t cursor = 0;
    std::wstring value;
    if (!FbeRuntimeLocalization::JsonParseString(json, cursor, value)) CheckError(E_INVALIDARG);
    FbeRuntimeLocalization::JsonSkipWhitespace(json, cursor);
    if (cursor != json.size() || value.find(L'\0') != std::wstring::npos) CheckError(E_INVALIDARG);
    return CString(value.c_str());
}
}
