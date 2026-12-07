#pragma once

#include <filesystem>
#include <wininet.h>
#include <vector>
#include "../Settings.h"
#include "../utils/utils.h"

extern CSettings _Settings;

namespace FbeScripts {

inline std::filesystem::path UserHtmlDirectory(std::filesystem::path scripts)
{
    while (scripts.has_relative_path() && !scripts.has_filename()) scripts = scripts.parent_path();
    return scripts.empty() ? scripts : scripts.parent_path() / L"HTML";
}

inline std::vector<std::filesystem::path> ScriptHtmlDirectories(std::filesystem::path scripts,
    const std::filesystem::path& program)
{
    if (scripts.empty()) return {program / L"HTML"};
    const auto sibling = UserHtmlDirectory(scripts);
    const auto stock = program / L"HTML";
    if (_wcsicmp(sibling.lexically_normal().c_str(), stock.lexically_normal().c_str()) == 0)
        return {scripts / L"HTML", stock};
    return {sibling, scripts / L"HTML", stock};
}

inline CString ResolveScriptDialogUrl(const CString& url)
{
    if (url.Left(5).CompareNoCase(L"HTML/") && url.Left(5).CompareNoCase(L"HTML\\")) return url;
    if (wcslen(url) != static_cast<size_t>(url.GetLength())) return url;
    const auto suffix = url.FindOneOf(L"?#");
    CString leaf = suffix < 0 ? url.Mid(5) : url.Mid(5, suffix - 5);
    leaf.Replace(L'/', L'\\');
    const std::filesystem::path relative(leaf.GetString());
    if (leaf.IsEmpty() || leaf.FindOneOf(L":*?\"<>|") >= 0 || relative.has_root_path()) return url;
    for (const auto& segment : relative)
        if (segment == L".." || segment == L".") return url;
    const CString program = U::GetProgDir();
    for (const auto& directory : ScriptHtmlDirectories(_Settings.GetScriptsFolder().GetString(), program.GetString())) {
        const auto candidate = directory / relative;
        const DWORD attributes = ::GetFileAttributesW(candidate.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        wchar_t result[INTERNET_MAX_URL_LENGTH] = {};
        DWORD length = _countof(result);
        if (SUCCEEDED(::UrlCreateFromPathW(candidate.c_str(), result, &length, 0)))
            return CString(result) + (suffix < 0 ? CString() : url.Mid(suffix));
    }
    return url;
}

}
