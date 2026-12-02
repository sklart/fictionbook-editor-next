#pragma once
#include "ScriptBatchJson.h"
#include "../search/SearchTypes.h"
#include <cmath>
#include <limits>

namespace FbeScripts {
struct ScriptingSearchOptions {
    AU::Search::SearchQuery query;
    size_t limit = 0;
    bool dryRun = false;
};

inline ScriptingSearchOptions ParseSearchOptions(const std::vector<CComVariant>& args, bool replace)
{
    using namespace AU::Search;
    using ExtendedDialogs::Take;
    using ExtendedDialogs::Text;
    const CString pattern(args[0].bstrVal, ::SysStringLen(args[0].bstrVal));
    if (pattern.IsEmpty() || !ExtendedDialogs::ValidText(pattern, 65536)) CheckError(E_INVALIDARG);
    ScriptingSearchOptions options;
    options.query.Text = pattern.GetString();
    options.limit = replace ? (std::numeric_limits<size_t>::max)() : 1000;
    const size_t index = replace ? 2 : 1;
    if (args.size() == index) return options;
    const auto json = BatchJson(args[index].bstrVal);
    size_t cursor = 0;
    std::set<std::wstring> keys;
    if (!Take(json, cursor, L'{')) CheckError(E_INVALIDARG);
    if (!Take(json, cursor, L'}')) for (;;) {
        CString key;
        if (!Text(json, cursor, key, 16) || !keys.emplace(std::wstring(key)).second ||
            !Take(json, cursor, L':')) CheckError(E_INVALIDARG);
        if (key == L"scope" || key == L"direction") {
            CString text;
            if (!Text(json, cursor, text, 16)) CheckError(E_INVALIDARG);
            if (key == L"scope") {
                if (text == L"document") options.query.Scope = SearchScope::WholeDocument;
                else if (text == L"section") options.query.Scope = SearchScope::CurrentSection;
                else if (text == L"selection") options.query.Scope = SearchScope::Selection;
                else CheckError(E_INVALIDARG);
            } else if (text == L"backward") options.query.Direction = SearchDirection::Backward;
            else if (text != L"forward") CheckError(E_INVALIDARG);
        } else {
            FbeRuntimeLocalization::JsonSkipWhitespace(json, cursor);
            const size_t start = cursor;
            if (!FbeRuntimeLocalization::JsonSkipValue(json, cursor)) CheckError(E_INVALIDARG);
            const auto value = json.substr(start, cursor - start);
            if (key == L"maxResults") {
                if (value.empty() || value.size() > 5 || value.find_first_not_of(L"0123456789") != std::wstring::npos)
                    CheckError(E_INVALIDARG);
                options.limit = wcstoul(value.c_str(), nullptr, 10);
                if (!options.limit || options.limit > 10000) CheckError(E_INVALIDARG);
            } else {
                if (value != L"true" && value != L"false") CheckError(E_INVALIDARG);
                const bool enabled = value == L"true";
                if (key == L"regex") options.query.Mode = enabled ? SearchMode::Regex : SearchMode::Literal;
                else if (key == L"caseSensitive") options.query.MatchCase = enabled;
                else if (key == L"wholeWord") options.query.WholeWord = enabled;
                else if (key == L"dryRun" && replace) options.dryRun = enabled;
                else CheckError(E_INVALIDARG);
            }
        }
        if (Take(json, cursor, L'}')) break;
        if (!Take(json, cursor, L',')) CheckError(E_INVALIDARG);
    }
    options.query.Multiline = options.query.Mode == SearchMode::Regex;
    return options;
}

inline int ScriptingCoordinate(const CComVariant& input)
{
    const double value = input.vt == VT_R8 ? input.dblVal :
        static_cast<double>(input.vt == VT_I2 ? input.iVal : input.lVal);
    if (!std::isfinite(value) || value < 1 || value > INT_MAX || std::floor(value) != value) CheckError(E_INVALIDARG);
    return static_cast<int>(value);
}
}
