#pragma once

#include "../RuntimeLocalizationCommon.h"
#include "../ExportFileTransaction.h"
#include <atlbase.h>
#include <oaidl.h>
#include <filesystem>
#include <fstream>

// Host-supplied settings are scoped to one converter invocation.
MIDL_INTERFACE("D79B528B-4368-4409-B212-319510B1BCBE")
IFBEConversionProfile : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetConversionProfile(BSTR* settings) = 0;
};

namespace FbeConversion {

inline HRESULT ReadProfileOverride(IUnknown* host, ATL::CComBSTR& settings)
{
    if (!host) return S_FALSE;
    ATL::CComPtr<IFBEConversionProfile> profile;
    const auto hr = host->QueryInterface(IID_PPV_ARGS(&profile));
    if (hr == E_NOINTERFACE) return S_FALSE;
    if (FAILED(hr)) return hr;
    return profile->GetConversionProfile(&settings);
}

inline bool ProfileConverters(const std::wstring& profile, size_t& converters)
{
    using namespace FbeRuntimeLocalization;
    size_t schema = 0, end = 0;
    if (!JsonFindObjectMember(profile, 0, L"schemaVersion", schema)
        || schema >= profile.size() || profile[schema++] != L'1') return false;
    JsonSkipWhitespace(profile, schema);
    if (schema >= profile.size() || (profile[schema] != L',' && profile[schema] != L'}')) return false;
    if (!JsonFindObjectMember(profile, 0, L"converters", converters)) return false;
    if (converters >= profile.size() || profile[converters] != L'{' || !JsonSkipValue(profile, end)) return false;
    JsonSkipWhitespace(profile, end);
    return end == profile.size();
}

inline bool ConverterProfile(const std::wstring& profile, LPCWSTR id, std::wstring& settings)
{
    using namespace FbeRuntimeLocalization;
    size_t converters = 0, section = 0;
    if (!ProfileConverters(profile, converters)) return false;
    if (!JsonFindObjectMember(profile, converters, id, section)) return true;
    if (section >= profile.size() || profile[section] != L'{') return false;
    size_t end = section;
    if (!JsonSkipValue(profile, end)) return false;
    settings = L"{\"schemaVersion\":1,\"values\":" + profile.substr(section, end - section) + L"}";
    return true;
}

inline std::wstring ProfileString(std::wstring_view value)
{
    constexpr wchar_t hex[] = L"0123456789abcdef";
    std::wstring result = L"\"";
    for (const auto ch : value) {
        if (ch == L'\"' || ch == L'\\') result += L'\\';
        if (ch < 32) {
            result += L"\\u00";
            result += hex[ch >> 4];
            result += hex[ch & 15];
        } else {
            result += ch;
        }
    }
    return result + L'\"';
}

inline bool PutProfileMember(std::wstring& profile, size_t object, const std::wstring& name,
    const std::wstring& value)
{
    using namespace FbeRuntimeLocalization;
    size_t position = 0;
    if (JsonFindObjectMember(profile, object, name.c_str(), position)) {
        auto end = position;
        if (!JsonSkipValue(profile, end)) return false;
        profile.replace(position, end - position, value);
        return true;
    }
    if (object >= profile.size() || profile[object] != L'{') return false;
    position = object + 1;
    JsonSkipWhitespace(profile, position);
    if (position >= profile.size()) return false;
    profile.insert(position, ProfileString(name) + L':' + value
        + (profile[position] == L'}' ? L"" : L","));
    return true;
}

inline bool SetConversionOption(std::wstring& profile, const std::wstring& converter,
    const std::wstring& name, const std::wstring& jsonValue)
{
    size_t converters = 0, section = 0;
    if (!ProfileConverters(profile, converters)) return false;
    if (!FbeRuntimeLocalization::JsonFindObjectMember(profile, converters, converter.c_str(), section)) {
        if (!PutProfileMember(profile, converters, converter, L"{}")
            || !FbeRuntimeLocalization::JsonFindObjectMember(profile, converters, converter.c_str(), section))
            return false;
    }
    return PutProfileMember(profile, section, name, jsonValue);
}

inline HRESULT SaveProfile(const std::wstring& profile, const std::filesystem::path& path)
{
    const int size = static_cast<int>(profile.size());
    const auto count = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, profile.data(), size,
        nullptr, 0, nullptr, nullptr);
    if (!count) return HRESULT_FROM_WIN32(::GetLastError());
    std::string bytes(static_cast<size_t>(count), '\0');
    if (!::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, profile.data(), size,
        bytes.data(), count, nullptr, nullptr)) return HRESULT_FROM_WIN32(::GetLastError());
    FbeExport::FileTransaction file;
    std::wstring provisional;
    const auto staged = file.Stage(path.native(), provisional);
    if (FAILED(staged)) return staged;
    std::ofstream output(std::filesystem::path(provisional), std::ios::binary);
    output.write(bytes.data(), count);
    output.close();
    return output ? file.Commit(false) : STG_E_WRITEFAULT;
}

}
