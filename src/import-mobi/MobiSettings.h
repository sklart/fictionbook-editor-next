#pragma once

#include "MobiConversion.h"
#include "../common/PluginSettingsStore.h"

namespace FbeMobi {

class MobiSettings {
public:
    HRESULT Load(ImportOptions& options)
    {
        ImportOptions value;
        using FbePluginSettings::ReadDword;
        for (const auto& setting : Content)
            value.*setting.field = ReadDword(store_, setting.name, value.*setting.field ? 1u : 0u) != 0;
        const auto sections = ReadDword(store_, L"SectionMode", static_cast<DWORD>(value.sections));
        const auto svg = ReadDword(store_, L"SvgMode", static_cast<DWORD>(value.svg));
        if (FAILED(store_.Error()))
            return store_.Error();
        if (sections > static_cast<DWORD>(SectionMode::FromToc) || svg > static_cast<DWORD>(SvgMode::Skip))
            return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        value.sections = static_cast<SectionMode>(sections);
        value.svg = static_cast<SvgMode>(svg);
        options = value;
        return S_OK;
    }

    HRESULT Save(const ImportOptions& options)
    {
        for (const auto& setting : Content)
            store_.SetDWORDValue(setting.name, options.*setting.field ? 1u : 0u);
        store_.SetDWORDValue(L"SectionMode", static_cast<DWORD>(options.sections));
        store_.SetDWORDValue(L"SvgMode", static_cast<DWORD>(options.svg));
        return store_.Commit();
    }

private:
    struct ContentSetting {
        const wchar_t* name;
        bool ImportOptions::*field;
    };
    inline static constexpr ContentSetting Content[]{
        {L"ImportCover", &ImportOptions::cover},
        {L"ImportImages", &ImportOptions::images},
        {L"ImportNotes", &ImportOptions::notes},
        {L"PreserveLinks", &ImportOptions::links},
        {L"ImportMetadata", &ImportOptions::metadata},
        {L"AllowKf7Fallback", &ImportOptions::allowKf7Fallback},
    };

    FbePluginSettings::Store store_{L"import-mobi", L"Software\\FBETeam\\FictionBook Editor Next\\ImportMOBI"};
};

}
