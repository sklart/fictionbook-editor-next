#pragma once

#include "../RuntimeLocalizationCommon.h"
#include "ConversionPlan.h"
#include <objbase.h>

#include <algorithm>
#include <filesystem>
#include <functional>

namespace FbeConversion {

struct PluginDescriptor {
    CString id, type, module, modulePath, clsidText, menu, menuKey, activation, icon;
    CString format, extension;
    std::vector<Format> alternateFormats;
    CLSID clsid{};
};

using CatalogTrace = std::function<void(const wchar_t* event, const CString& detail)>;

inline std::vector<Format> AvailableFormats(const std::vector<PluginDescriptor>& catalog)
{
    std::vector<Format> formats;
    for (const auto& entry : catalog) {
        if (entry.format.IsEmpty() || entry.extension.IsEmpty()) continue;
        const auto add = [&](const std::wstring& id, const std::wstring& extension) {
            const auto existing = std::find_if(formats.begin(), formats.end(), [&](const Format& format) {
                return format.id == id && format.extension == extension;
            });
            if (existing == formats.end()) {
                formats.push_back({id, extension, entry.type == L"Import", entry.type == L"Export"});
            } else {
                existing->canImport |= entry.type == L"Import";
                existing->canExport |= entry.type == L"Export";
            }
        };
        add(entry.format.GetString(), entry.extension.GetString());
        for (const auto& alternate : entry.alternateFormats) add(alternate.id, alternate.extension);
    }
    return formats;
}

inline const PluginDescriptor* FindConverter(const std::vector<PluginDescriptor>& catalog,
    Direction direction, const std::wstring& format)
{
    const auto candidate = std::find_if(catalog.begin(), catalog.end(), [&](const PluginDescriptor& entry) {
        return entry.type == (direction == Direction::Import ? L"Import" : L"Export")
            && (entry.format == format.c_str() || std::any_of(entry.alternateFormats.begin(),
                entry.alternateFormats.end(), [&](const Format& alternate) { return alternate.id == format; }));
    });
    return candidate == catalog.end() ? nullptr : &*candidate;
}

inline std::vector<PluginDescriptor> ReadPluginCatalog(const std::filesystem::path& manifest,
    const CatalogTrace& trace = {}, bool includeMissingModules = false)
{
    using namespace FbeRuntimeLocalization;
    const auto notify = [&](const wchar_t* event, const CString& detail = CString()) {
        if (trace) trace(event, detail);
    };
    std::wstring json;
    if (!ReadUtf8TextFile(manifest.c_str(), json)) {
        notify(L"manifest-invalid");
        return {};
    }

    size_t schema = 0;
    JsonSkipWhitespace(json, schema);
    if (!JsonFindObjectMember(json, schema, L"schemaVersion", schema)
        || schema >= json.size() || json[schema++] != L'1') {
        notify(L"unsupported-schema");
        return {};
    }
    JsonSkipWhitespace(json, schema);
    if (schema >= json.size() || (json[schema] != L',' && json[schema] != L'}')) {
        notify(L"unsupported-schema");
        return {};
    }
    size_t position = 0;
    if (!JsonFindObjectMember(json, 0, L"plugins", position)) {
        notify(L"manifest-invalid");
        return {};
    }
    JsonSkipWhitespace(json, position);
    if (position >= json.size() || json[position++] != L'[') {
        notify(L"manifest-invalid");
        return {};
    }

    const auto directory = manifest.parent_path();
    std::vector<PluginDescriptor> plugins;
    for (;;) {
        JsonSkipWhitespace(json, position);
        if (position < json.size() && json[position] == L']') break;
        const auto object = position;
        if (!JsonSkipValue(json, position)) {
            notify(L"manifest-invalid");
            return {};
        }
        const auto readAt = [&](size_t objectStart, const wchar_t* name, CString& value) {
            size_t start = 0;
            std::wstring text;
            if (!JsonFindObjectMember(json, objectStart, name, start)
                || !JsonParseString(json, start, text) || text.empty()) return false;
            value = text.c_str();
            return true;
        };
        const auto read = [&](const wchar_t* name, CString& value) { return readAt(object, name, value); };
        PluginDescriptor entry;
        const bool fields = read(L"id", entry.id) && read(L"type", entry.type)
            && read(L"module", entry.module) && read(L"clsid", entry.clsidText)
            && read(L"menu", entry.menu) && read(L"menuKey", entry.menuKey)
            && read(L"activation", entry.activation);
        read(L"icon", entry.icon);
        read(L"format", entry.format);
        read(L"extension", entry.extension);
        size_t alternates = 0;
        if (JsonFindObjectMember(json, object, L"alternateFormats", alternates)
            && alternates < json.size() && json[alternates] == L'[') {
            ++alternates;
            for (;;) {
                JsonSkipWhitespace(json, alternates);
                if (alternates >= json.size() || json[alternates] == L']') break;
                const auto alternate = alternates;
                CString id, extension;
                if (!JsonSkipValue(json, alternates) || !readAt(alternate, L"format", id)
                    || !readAt(alternate, L"extension", extension)) break;
                entry.alternateFormats.push_back({id.GetString(), extension.GetString()});
                JsonSkipWhitespace(json, alternates);
                if (alternates >= json.size() || json[alternates++] != L',') break;
            }
        }
        const bool safeModule = !entry.module.IsEmpty() && entry.module.Find(L"..") < 0
            && entry.module.FindOneOf(L"\\/:") < 0 && entry.module.Right(4).CompareNoCase(L".dll") == 0;
        const bool validClsid = ::CLSIDFromString(entry.clsidText, &entry.clsid) == S_OK;
        bool duplicate = false;
        for (const auto& saved : plugins) {
            duplicate |= entry.id == saved.id || entry.module.CompareNoCase(saved.module) == 0
                || (validClsid && ::InlineIsEqualGUID(entry.clsid, saved.clsid));
        }
        if (!fields || (entry.type != L"Import" && entry.type != L"Export")
            || entry.activation != L"local-com" || !safeModule || !validClsid || duplicate) {
            notify(duplicate ? L"duplicate-plugin-skipped" : L"plugin-skipped", entry.id);
        } else {
            const auto path = directory / entry.module.GetString();
            const auto attributes = ::GetFileAttributesW(path.c_str());
            const bool available = attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
            if (!available) notify(L"module-missing", entry.module);
            if (available || includeMissingModules) {
                entry.modulePath = path.c_str();
                if (available) notify(L"plugin-discovered", entry.id);
                plugins.push_back(std::move(entry));
            }
        }
        JsonSkipWhitespace(json, position);
        if (position < json.size() && json[position] == L',') { ++position; continue; }
        if (position < json.size() && json[position] == L']') break;
        notify(L"manifest-invalid");
        return {};
    }
    notify(L"manifest-loaded");
    return plugins;
}

}
