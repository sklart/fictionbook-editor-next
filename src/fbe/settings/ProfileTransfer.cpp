#include "stdafx.h"
#include "ProfileTransfer.h"
#include "SettingsFileTransaction.h"
#include "SettingsNormalization.h"
#include "SettingsPaths.h"
#include "../Settings.h"
#include "../utils/utils.h"
#include "../../common/DeploymentContext.h"
#include "../../common/PluginSettingsStore.h"
#include "../../version.h"
#include "../scripts/ScriptJson.h"
#include "../scripts/ScriptCardBlock.h"
#include "../scripts/ScriptCardParser.h"
#include "../scripts/ScriptHtmlResources.h"
#include "../StartupTrace.h"
#include "EditorBackgrounds.h"

#include <filesystem>
#include <map>
#include <set>

namespace FbeProfile {
namespace {

namespace fs = std::filesystem;
constexpr size_t MaxFileSize = 64 * 1024 * 1024;
constexpr size_t MaxProfileBytes = 512 * 1024 * 1024;
constexpr size_t MaxProfileFiles = 10000;
constexpr HRESULT InvalidProfile = HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
constexpr std::wstring_view ScriptCardBinding = L"ScriptCardsForScripts/";

const std::map<Component, std::wstring> SettingsParts = {
    {Component::General, L"Settings/General.xml"},
    {Component::Appearance, L"Settings/Appearance.xml"},
    {Component::Toolbars, L"Settings/ToolbarPreferences.xml"},
    {Component::ScriptIdentity, L"Settings/ScriptPreferences.xml"},
    {Component::Dictionaries, L"Settings/DictionaryPreferences.xml"}
};

fs::path ProfileDataRoot()
{
    auto data = fs::path(DeploymentContext::MutableContentRoot()).lexically_normal();
    auto program = fs::path(DeploymentContext::ExecutableDirectory()).lexically_normal();
    if (!data.has_filename()) data = data.parent_path();
    if (!program.has_filename()) program = program.parent_path();
    // DataPath can name "." or one of the packaged resource folders.
    if (!program.empty() && (!_wcsicmp(data.c_str(), program.c_str()) ||
        !_wcsicmp(data.c_str(), (program / L"Scripts").c_str()) ||
        !_wcsicmp(data.c_str(), (program / L"HTML").c_str())))
        data = program / L"Data";
    return data;
}

struct Location {
    fs::path settings = DeploymentContext::SettingsDirectory();
    fs::path data = ProfileDataRoot();
    fs::path scripts = data / L"Scripts";

    fs::path Html() const { return FbeScripts::UserHtmlDirectory(scripts); }
    fs::path Pending() const { return settings / L"Profile.pending.zip"; }
};

bool Selected(Selection selection, Component component)
{
    return component != Component::Invalid && selection.test(static_cast<size_t>(component));
}

fs::path ExtendedProfilePath(fs::path path)
{
    path = path.lexically_normal().make_preferred();
    const auto& name = path.native();
    if (!path.is_absolute() || name.rfind(LR"(\\?\)", 0) == 0) return path;
    if (name.rfind(LR"(\\)", 0) == 0) return fs::path(LR"(\\?\UNC\)") += name.substr(2);
    return fs::path(LR"(\\?\)") += name;
}

bool QueryRegularFile(const fs::path& path)
{
    const DWORD attributes = ::GetFileAttributesW(ExtendedProfilePath(path).c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        const auto error = ::GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return false;
        CheckError(HRESULT_FROM_WIN32(error));
    }
    if (attributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) CheckError(InvalidProfile);
    return true;
}

std::vector<unsigned char> ReadBytes(const fs::path& path)
{
    CHandle file(::CreateFileW(ExtendedProfilePath(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    if (file.m_h == INVALID_HANDLE_VALUE) {
        const auto error = ::GetLastError();
        file.Detach();
        CheckError(HRESULT_FROM_WIN32(error));
    }
    BY_HANDLE_FILE_INFORMATION info = {};
    if (!::GetFileInformationByHandle(file, &info)) CheckError(HRESULT_FROM_WIN32(::GetLastError()));
    if (info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY) ||
        info.nFileSizeHigh || info.nFileSizeLow > MaxFileSize) CheckError(InvalidProfile);
    std::vector<unsigned char> bytes(info.nFileSizeLow);
    DWORD read = 0;
    if (!bytes.empty() && (!::ReadFile(file, bytes.data(), info.nFileSizeLow, &read, nullptr) || read != info.nFileSizeLow))
        CheckError(HRESULT_FROM_WIN32(ERROR_READ_FAULT));
    return bytes;
}

class Capture {
    Archive& m_profile;
    Selection m_selected;
    size_t m_bytes = 0;
    std::set<CString> m_htmlPaths;
public:
    Capture(Archive& profile, Selection selected) : m_profile(profile), m_selected(selected) {}

    void Add(std::wstring logical, std::vector<unsigned char> bytes)
    {
        if (!Selected(m_selected, EntryComponent(logical))) return;
        if (m_profile.files.size() >= MaxProfileFiles || bytes.size() > MaxProfileBytes - m_bytes)
            CheckError(HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE));
        m_bytes += bytes.size();
        m_profile.files.push_back({std::move(logical), std::move(bytes)});
    }

    void File(const fs::path& physical, const std::wstring& logical)
    {
        if (!Selected(m_selected, EntryComponent(logical)) || !QueryRegularFile(physical)) return;
        if (logical.rfind(L"HTML/", 0) == 0) {
            CString key(logical.c_str());
            key.MakeUpper();
            if (!m_htmlPaths.insert(key).second) return;
        }
        Add(logical, ReadBytes(physical));
    }

    void Tree(const fs::path& physical, const std::wstring& logical, bool skipHtml = false)
    {
        const auto root = ExtendedProfilePath(physical);
        const auto attributes = ::GetFileAttributesW(root.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES) {
            const auto error = ::GetLastError();
            if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return;
            CheckError(HRESULT_FROM_WIN32(error));
        }
        if (!(attributes & FILE_ATTRIBUTE_DIRECTORY) || (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) CheckError(InvalidProfile);
        for (fs::recursive_directory_iterator item(root), end; item != end; ++item) {
            const auto relative = item->path().lexically_relative(root).generic_wstring();
            const DWORD flags = ::GetFileAttributesW(item->path().c_str());
            if (flags == INVALID_FILE_ATTRIBUTES) CheckError(HRESULT_FROM_WIN32(::GetLastError()));
            const auto leaf = item->path().filename();
            const bool excluded = (flags & FILE_ATTRIBUTE_DIRECTORY) &&
                (!_wcsicmp(leaf.c_str(), L"Logs") || !_wcsicmp(leaf.c_str(), L"Cache") ||
                 !_wcsicmp(leaf.c_str(), L"Temp") || !_wcsicmp(leaf.c_str(), L"Recovery"));
            if (flags & FILE_ATTRIBUTE_REPARSE_POINT ||
                excluded || (skipHtml && _wcsicmp(relative.c_str(), L"HTML") == 0)) {
                if (flags & FILE_ATTRIBUTE_DIRECTORY) item.disable_recursion_pending();
                continue;
            }
            if (!(flags & FILE_ATTRIBUTE_DIRECTORY)) File(item->path(), logical + L"/" + relative);
        }
    }
};

MSXML2::IXMLDOMDocument2Ptr SettingsDocument()
{
    auto doc = U::CreateDocument();
    doc->async = VARIANT_FALSE;
    doc->validateOnParse = VARIANT_FALSE;
    doc->resolveExternals = VARIANT_FALSE;
    doc->setProperty(L"ProhibitDTD", _variant_t(true));
    return doc;
}

MSXML2::IXMLDOMDocument2Ptr LoadProfileXml(const std::vector<unsigned char>& bytes)
{
    auto doc = SettingsDocument();
    if (bytes.empty()) {
        if (doc->loadXML(L"<FBE><Settings ID='0'/></FBE>") != VARIANT_TRUE) CheckError(E_FAIL);
    } else {
        CComPtr<IStream> input;
        input.Attach(::SHCreateMemStream(bytes.data(), static_cast<UINT>(bytes.size())));
        if (!input) CheckError(E_OUTOFMEMORY);
        if (doc->load(_variant_t(static_cast<IUnknown*>(input.p))) != VARIANT_TRUE) CheckError(InvalidProfile);
    }
    return doc;
}

MSXML2::IXMLDOMDocument2Ptr LoadSettings(const std::vector<unsigned char>& bytes)
{
    const auto doc = LoadProfileXml(bytes);
    if (!doc->selectSingleNode(L"/FBE/Settings[@ID='0']")) CheckError(InvalidProfile);
    return doc;
}

std::vector<unsigned char> SettingsBytes(const MSXML2::IXMLDOMDocument2Ptr& doc)
{
    const auto first = doc->firstChild;
    if (first && first->nodeType == MSXML2::NODE_PROCESSING_INSTRUCTION &&
        _bstr_t(first->nodeName) == _bstr_t(L"xml")) doc->removeChild(first);
    // The existing Settings deserializer expects a processing instruction before the root element.
    const CString xml = CString(L"<?xml version=\"1.0\" encoding=\"utf-8\"?>\r\n") +
        static_cast<const wchar_t*>(_bstr_t(doc->xml));
    const CW2A utf8(xml, CP_UTF8);
    const char* text = utf8;
    return std::vector<unsigned char>(text, text + strlen(text));
}

Component PropertyComponent(const CString& name)
{
    if (name == L"ScriptsFolder" || name == L"CheckScriptsOnStartup" || name == L"CustomDict" ||
        name == L"EditorBackgroundCustomPath") return Component::Invalid;
    if (name == L"CustomDictCodePage") return Component::Dictionaries;
    if (name == L"ScriptCommandIds") return Component::ScriptIdentity;
    if (name == L"Toolbars" || name.Find(L"Toolbar") >= 0) return Component::Toolbars;
    if (name.Left(5) == L"Color" || name.Left(4) == L"Font" || name.Left(7) == L"SrcFont" ||
        name.Left(11) == L"XMLSrcColor" || name == L"XMLSrcThemeId" || name.Find(L"Theme") >= 0 ||
        name.Find(L"Palette") >= 0 || name.Left(16) == L"EditorBackground" ||
        name.Left(9) == L"TextCaret") return Component::Appearance;
    return Component::General;
}

using PropertyNames = std::set<CString>;
PropertyNames KnownProperties(CSettings& settings)
{
    std::vector<CString> names;
    settings.GetProperties(names);
    return PropertyNames(names.begin(), names.end());
}

void CopyProperty(const MSXML2::IXMLDOMDocument2Ptr& target, const MSXML2::IXMLDOMNodePtr& source)
{
    const MSXML2::IXMLDOMDocument3Ptr importer(target);
    const auto destination = target->selectSingleNode(L"/FBE/Settings[@ID='0']");
    const auto name = source->nodeName;
    const auto previous = destination->selectSingleNode(name);
    const auto copy = importer->importNode(source, VARIANT_TRUE);
    if (previous) destination->replaceChild(copy, previous);
    else destination->appendChild(copy);
}

void SetProperty(const MSXML2::IXMLDOMDocument2Ptr& doc, const wchar_t* name, const wchar_t* value)
{
    const MSXML2::IXMLDOMNodePtr settings = doc->selectSingleNode(L"/FBE/Settings[@ID='0']");
    auto node = settings->selectSingleNode(name);
    if (!node) node = settings->appendChild(doc->createElement(name));
    node->text = _bstr_t(value);
}

void ExportSettings(Capture& capture, const std::vector<unsigned char>& source, const PropertyNames& known,
    bool classic = false)
{
    if (source.empty()) return;
    const auto doc = LoadSettings(source);
    if (classic) {
        const auto oldTitle = doc->selectSingleNode(L"/FBE/Settings[@ID='0']/ShowFullPathInTitle");
        if (oldTitle) SetProperty(doc, L"ShowFullPathInWindowTitle", _bstr_t(oldTitle->text));
    }
    std::map<Component, MSXML2::IXMLDOMDocument2Ptr> sections;
    const auto list = doc->selectNodes(L"/FBE/Settings[@ID='0']/*");
    for (long i = 0; i < list->length; ++i) {
        const auto node = list->item[i];
        const CString name(static_cast<const wchar_t*>(_bstr_t(node->nodeName)));
        const auto component = PropertyComponent(name);
        if (component == Component::Invalid || !known.count(name)) continue;
        auto& section = sections[component];
        if (!section) section = LoadSettings({});
        CopyProperty(section, node);
    }
    for (const auto& section : sections) capture.Add(SettingsParts.at(section.first), SettingsBytes(section.second));
}

void ExportPlugins(Capture& capture, const Location& location)
{
    if (!DeploymentContext::RegistryPersistenceAllowed()) {
        capture.Tree(location.settings / L"Plugins", L"Plugins");
        return;
    }
    // Enumerate only the dedicated preference keys of supported Next plugins.
    static constexpr struct { const wchar_t* name; const wchar_t* subkey; } plugins[] = {
        {L"export-docx", L"ExportDOCX"}, {L"export-html", L"PluginSettings\\ExportHTML"},
        {L"export-epub", L"Plugins\\ExportEPUB"}, {L"import-epub", L"ImportEPUB"},
        {L"plugin-windows", L"PluginWindowPlacement"}, {L"batch-export", L"BatchConversion\\Export"},
        {L"batch-import", L"BatchConversion\\Import"}
    };
    for (const auto& plugin : plugins) {
        const std::wstring logical = std::wstring(L"Plugins/") + plugin.name + L".json";
        const fs::path stored = FbePluginSettings::ProfileOverridePath(plugin.name);
        if (QueryRegularFile(stored)) {
            capture.File(stored, logical);
            continue;
        }
        std::wstring registry = DeploymentContext::TestRegistryPath();
        if (registry.empty() && !DeploymentContext::TestSettingsDirectory().empty()) continue;
        if (!registry.empty()) registry += L"\\";
        registry += L"Software\\FBETeam\\FictionBook Editor Next\\";
        registry += plugin.subkey;
        CRegKey key;
        const LONG opened = key.Open(HKEY_CURRENT_USER, registry.c_str(), KEY_READ);
        if (opened == ERROR_FILE_NOT_FOUND || opened == ERROR_PATH_NOT_FOUND) continue;
        if (opened != ERROR_SUCCESS) CheckError(HRESULT_FROM_WIN32(opened));
        CString json = L"{\"schemaVersion\":1,\"values\":{";
        bool first = true;
        for (DWORD i = 0;; ++i) {
            wchar_t name[512] = {};
            wchar_t data[32768] = {};
            DWORD nameLength = _countof(name), bytes = sizeof(data), type = 0;
            const LONG result = ::RegEnumValueW(key, i, name, &nameLength, nullptr, &type,
                reinterpret_cast<BYTE*>(data), &bytes);
            if (result == ERROR_NO_MORE_ITEMS) break;
            if (result == ERROR_MORE_DATA) continue;
            if (result != ERROR_SUCCESS) CheckError(HRESULT_FROM_WIN32(result));
            CString value;
            if (type == REG_DWORD && bytes == sizeof(DWORD)) {
                DWORD number;
                memcpy(&number, data, sizeof(number));
                value.Format(L"%lu", number);
            } else if (type == REG_SZ && bytes >= sizeof(wchar_t) && bytes % sizeof(wchar_t) == 0 &&
                wcsnlen(data, bytes / sizeof(wchar_t)) + 1 == bytes / sizeof(wchar_t)) {
                value = L"\"" + FbeScripts::JsonEscape(data) + L"\"";
            } else continue;
            if (!first) json += L',';
            first = false;
            json += L"\"" + FbeScripts::JsonEscape(name) + L"\":" + value;
        }
        json += L"}}";
        if (!first) {
            const CW2A utf8(json, CP_UTF8);
            const auto* start = reinterpret_cast<const unsigned char*>(static_cast<const char*>(utf8));
            capture.Add(logical, std::vector<unsigned char>(start, start + strlen(static_cast<const char*>(utf8))));
        }
    }
}

fs::path Destination(const Location& location, const std::wstring& logical, const fs::path& scripts)
{
    const auto slash = logical.find(L'/');
    const auto dir = logical.substr(0, slash);
    const auto leaf = logical.substr(slash + 1);
    if (dir == L"Settings") return location.settings / leaf;
    if (dir == L"Plugins" && DeploymentContext::RegistryPersistenceAllowed())
        return FbePluginSettings::ProfileOverridePath(fs::path(leaf).stem().wstring());
    if (dir == L"ScriptCards" || dir == L"Plugins" || dir == L"Themes" || dir == L"InterfaceThemes")
        return location.settings / dir / leaf;
    if (dir == L"ScriptCardsForScripts") {
        if (scripts.empty()) CheckError(InvalidProfile);
        const auto script = scripts / leaf.substr(0, leaf.size() - 5);
        const auto card = ScriptCards::ExternalCardPath(script.c_str(), false);
        if (card.IsEmpty()) CheckError(InvalidProfile);
        return card.GetString();
    }
    if (dir == L"Scripts") return location.scripts / leaf;
    if (dir == L"HTML") return location.Html() / leaf;
    return location.data / dir / leaf;
}

void EnsureDirectories(const fs::path& directory)
{
    for (auto path = directory; !path.empty(); path = path.parent_path()) {
        const auto flags = ::GetFileAttributesW(ExtendedProfilePath(path).c_str());
        if (flags != INVALID_FILE_ATTRIBUTES &&
            (!(flags & FILE_ATTRIBUTE_DIRECTORY) || (flags & FILE_ATTRIBUTE_REPARSE_POINT))) CheckError(InvalidProfile);
        if (path == path.root_path()) break;
    }
    if (!fs::exists(ExtendedProfilePath(directory))) fs::create_directories(ExtendedProfilePath(directory));
}

HANDLE LockProfile(const Location& location)
{
    const auto path = location.settings / L"Profile.lock";
    const HANDLE lock = ::CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
        OPEN_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (lock == INVALID_HANDLE_VALUE) CheckError(HRESULT_FROM_WIN32(::GetLastError()));
    return lock;
}

void StageFile(SettingsFileTransaction& files, const fs::path& path, const std::vector<unsigned char>& bytes)
{
    EnsureDirectories(path.parent_path());
    QueryRegularFile(path);
    const CString destination(ExtendedProfilePath(path).c_str());
    const CString temporary = SettingsFileTransaction::Temporary(destination);
    if (temporary.IsEmpty()) CheckError(HRESULT_FROM_WIN32(::GetLastError()));
    files.Add(destination, temporary);
    CHandle handle(::CreateFileW(temporary, GENERIC_WRITE, 0, nullptr, TRUNCATE_EXISTING, FILE_FLAG_WRITE_THROUGH, nullptr));
    if (handle.m_h == INVALID_HANDLE_VALUE) {
        const auto error = ::GetLastError(); handle.Detach(); CheckError(HRESULT_FROM_WIN32(error));
    }
    DWORD written = 0;
    if (!bytes.empty() && (!::WriteFile(handle, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) ||
        written != bytes.size())) CheckError(HRESULT_FROM_WIN32(ERROR_WRITE_FAULT));
    if (!::FlushFileBuffers(handle)) CheckError(HRESULT_FROM_WIN32(::GetLastError()));
}

bool IsSettingsPart(const Entry& file)
{
    const auto section = SettingsParts.find(EntryComponent(file.path));
    return section != SettingsParts.end() && file.path == section->second;
}

std::vector<fs::path> FilesToRemove(const Archive& profile, CSettings& settings, Selection components,
    const Location& location, const fs::path& scripts)
{
    // Only managed destinations captured in backup mode are eligible for removal.
    const auto normalizedPath = [&](const Entry& file) {
        return ExtendedProfilePath(Destination(location, file.path, scripts));
    };
    const auto keyFor = [](const fs::path& path) {
        CString key(path.c_str());
        key.MakeUpper();
        return key;
    };
    std::set<CString> retained;
    for (const auto& file : profile.files)
        if (!IsSettingsPart(file)) retained.insert(keyFor(normalizedPath(file)));

    Archive current;
    CheckError(CaptureProfile(settings, current, components, true));
    std::vector<fs::path> paths;
    for (const auto& file : current.files) {
        // Bindings can refer to cards for scripts in external directories.
        if (IsSettingsPart(file) || file.path.rfind(ScriptCardBinding, 0) == 0) continue;
        auto path = normalizedPath(file);
        if (retained.insert(keyFor(path)).second && QueryRegularFile(path))
            paths.push_back(std::move(path));
    }
    return paths;
}

void Apply(const Archive& profile, CSettings& settings, const fs::path& pending)
{
    const Location location;
    const auto settingsPath = location.settings / L"Settings.xml";
    const auto target = LoadSettings(QueryRegularFile(settingsPath) ? ReadBytes(settingsPath) : std::vector<unsigned char>{});
    const auto known = KnownProperties(settings);
    SettingsFileTransaction files;
    std::map<CString, const Entry*> destinations;
    bool settingsChanged = false;
    const auto components = profile.restoreComponents ? Selection(profile.restoreComponents) : AvailableComponents(profile);
    const bool restoreScripts = profile.restoreComponents && profile.backupComponents && Selected(components, Component::Scripts);
    const auto scriptsSetting = target->selectSingleNode(L"/FBE/Settings[@ID='0']/ScriptsFolder");
    const CString storedScripts = restoreScripts ? CString(profile.originalScripts.c_str()) :
        (scriptsSetting ? CString(static_cast<LPCWSTR>(_bstr_t(scriptsSetting->text))) : settings.GetDefaultScriptsFolderStored());
    const fs::path scripts = Selected(components, Component::Scripts) && !restoreScripts ? location.scripts :
        fs::path(FbeSettings::ResolveScriptsFolderPath(storedScripts).GetString());
    if (restoreScripts && (scripts.empty() || !fs::is_directory(ExtendedProfilePath(scripts)))) {
        if (ExtendedProfilePath(scripts) != ExtendedProfilePath(location.scripts))
            CheckError(HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND));
    }
    if (profile.removeMissing) {
        const auto properties = target->selectNodes(L"/FBE/Settings[@ID='0']/*");
        for (long index = properties->length; index > 0; --index) {
            const auto node = properties->item[index - 1];
            const CString name(static_cast<LPCWSTR>(_bstr_t(node->nodeName)));
            if (known.count(name) && Selected(components, PropertyComponent(name))) {
                node->parentNode->removeChild(node);
                settingsChanged = true;
            }
        }
    }
    AssignmentReport assignments;
    CheckError(InspectAssignments(profile, settings.GetScriptsFolder(), assignments,
        restoreScripts ? RestoreMode::Overlay : RestoreMode::Import));
    for (const auto& file : profile.files) {
        const auto component = EntryComponent(file.path);
        if (!IsSettingsPart(file)) {
            const auto destination = Destination(location, file.path, scripts);
            CString key(ExtendedProfilePath(destination).c_str());
            key.MakeUpper();
            const auto insertion = destinations.emplace(key, &file);
            if (!insertion.second) {
                const auto& existing = *insertion.first->second;
                if ((file.path.rfind(ScriptCardBinding, 0) != 0 && existing.path.rfind(ScriptCardBinding, 0) != 0) ||
                    existing.bytes != file.bytes) CheckError(InvalidProfile);
                continue;
            }
            StageFile(files, destination, file.bytes);
            if (file.path == L"Settings/ProfileCustom.dic") {
                SetProperty(target, L"CustomDict", L"ProfileCustom.dic");
                settingsChanged = true;
            }
            if (file.path.rfind(L"Backgrounds/ProfileBackground.", 0) == 0) {
                SetProperty(target, L"EditorBackgroundCustomPath", destination.c_str());
                settingsChanged = true;
            }
            continue;
        }
        if (file.bytes.empty()) CheckError(InvalidProfile);
        const auto source = LoadSettings(file.bytes);
        const auto nodes = source->selectNodes(L"/FBE/Settings[@ID='0']/*");
        for (long i = 0; i < nodes->length; ++i) {
            const auto node = nodes->item[i];
            const CString name(static_cast<const wchar_t*>(_bstr_t(node->nodeName)));
            if (PropertyComponent(name) != component || !known.count(name)) CheckError(InvalidProfile);
            CopyProperty(target, node);
        }
        settingsChanged = true;
    }
    if (profile.removeMissing) {
        for (const auto& path : FilesToRemove(profile, settings, components, location, scripts)) {
            EnsureDirectories(path.parent_path());
            files.Add(path.c_str());
        }
    }
    if (Selected(components, Component::Scripts)) {
        const auto folder = DeploymentContext::CurrentMode() == DeploymentContext::Mode::Portable ?
            location.scripts.lexically_relative(DeploymentContext::ExecutableDirectory()) : location.scripts;
        SetProperty(target, L"ScriptsFolder", restoreScripts ? storedScripts.GetString() : folder.c_str());
        SetProperty(target, L"CheckScriptsOnStartup", L"0");
        settingsChanged = true;
    }
    if (settingsChanged) StageFile(files, settingsPath, SettingsBytes(target));
    files.Add(pending.c_str());
    if (!files.Commit()) CheckError(HRESULT_FROM_WIN32(files.Error()));
}

}

Selection AvailableComponents(const Archive& profile)
{
    Selection available(profile.backupComponents);
    for (const auto& file : profile.files) {
        const auto component = EntryComponent(file.path);
        if (component != Component::Invalid) available.set(static_cast<size_t>(component));
    }
    return available;
}

void KeepComponents(Archive& profile, Selection selected)
{
    if ((Selected(selected, Component::Toolbars) || Selected(selected, Component::Hotkeys)) &&
        Selected(AvailableComponents(profile), Component::ScriptIdentity))
        selected.set(static_cast<size_t>(Component::ScriptIdentity));
    profile.backupComponents &= static_cast<unsigned>(selected.to_ulong());
    profile.files.erase(std::remove_if(profile.files.begin(), profile.files.end(), [&](const Entry& file) {
        return !Selected(selected, EntryComponent(file.path));
    }), profile.files.end());
}

HRESULT CaptureProfile(CSettings& settings, Archive& profile, Selection selected, bool backup)
try {
    const Location location;
    Archive result{CString(FBE_VERSION_STRING).GetString(), {}};
    if (backup) {
        result.backupComponents = static_cast<unsigned>(selected.to_ulong());
        const auto stored = settings.GetScriptsFolderStored();
        result.originalScripts = (stored.IsEmpty() ? settings.GetDefaultScriptsFolderStored() : stored).GetString();
    }
    Capture capture(result, selected);
    const auto settingsPath = location.settings / L"Settings.xml";
    if (QueryRegularFile(settingsPath)) ExportSettings(capture, ReadBytes(settingsPath), KnownProperties(settings));
    for (const auto* name : {L"Toolbars.xml", L"Hotkeys.xml", L"ScriptRegistry.xml", L"ScriptSettings.xml",
        L"Words.xml", L"SearchHistory.dat", L"ReplaceHistory.dat", L"MRU.xml", L"ArchiveMRU.txt", L"MRUOrder.txt"})
        capture.File(location.settings / name, std::wstring(L"Settings/") + name);
    if (Selected(selected, Component::Appearance)) {
        capture.Tree(location.settings / L"Themes", L"Themes");
        capture.Tree(location.settings / L"InterfaceThemes", L"InterfaceThemes");
        const CString custom = settings.GetEditorBackgroundCustomPath();
        if (settings.GetEditorBackgroundKind() == L"custom" && EditorBackgrounds::IsSupportedLocalImage(custom)) {
            const fs::path path(custom.GetString());
            capture.File(path, L"Backgrounds/ProfileBackground" + path.extension().wstring());
        }
    }
    if (Selected(selected, Component::Scripts)) {
        const fs::path scripts(settings.GetScriptsFolder().GetString());
        if (backup) {
            capture.Tree(location.scripts, L"Scripts");
            capture.Tree(location.Html(), L"HTML");
        } else if (!scripts.empty()) {
            capture.Tree(scripts, L"Scripts", true);
            for (const auto& html : FbeScripts::ScriptHtmlDirectories(scripts, DeploymentContext::ExecutableDirectory()))
                capture.Tree(html, L"HTML");
        }
    }
    if (Selected(selected, Component::ScriptIdentity)) {
        capture.Tree(location.settings / L"ScriptCards", L"ScriptCards");
        const auto registry = location.settings / L"ScriptRegistry.xml";
        const fs::path scripts(settings.GetScriptsFolder().GetString());
        if (!scripts.empty() && QueryRegularFile(registry)) {
            const auto doc = LoadProfileXml(ReadBytes(registry));
            const auto nodes = doc->selectNodes(L"/Scripts/Script/@path");
            for (long i = 0; i < nodes->length; ++i) {
                CString relative = static_cast<LPCWSTR>(_bstr_t(nodes->item[i]->text));
                relative.Replace(L'\\', L'/');
                const auto logical = std::wstring(ScriptCardBinding) + relative.GetString() + L".json";
                if (EntryComponent(logical) != Component::ScriptIdentity) continue;
                auto script = scripts / relative.GetString();
                const auto card = ScriptCards::ExternalCardPath(script.make_preferred().c_str(), false);
                if (!card.IsEmpty()) capture.File(card.GetString(), logical);
            }
        }
    }
    if (Selected(selected, Component::Dictionaries)) {
        capture.Tree(location.data / L"Dictionaries", L"Dictionaries");
        const fs::path dictionary(settings.GetCustomDict().GetString());
        if (!dictionary.empty()) capture.File(dictionary.is_absolute() ? dictionary : location.settings / dictionary,
            L"Settings/ProfileCustom.dic");
    }
    if (Selected(selected, Component::Plugins)) ExportPlugins(capture, location);
    profile = std::move(result);
    return profile.files.empty() && !profile.backupComponents ? S_FALSE : S_OK;
} catch (const _com_error& error) { return error.Error(); }
catch (const CAtlException& error) { return error.m_hr; }
catch (const fs::filesystem_error&) { return HRESULT_FROM_WIN32(ERROR_READ_FAULT); }
catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }

HRESULT ReadFolderProfile(CSettings& settings, const CString& settingsXml, Archive& profile, CString& skipped)
try {
    const fs::path settingsPath(settingsXml.GetString());
    if (_wcsicmp(settingsPath.filename().c_str(), L"Settings.xml") != 0) return E_INVALIDARG;
    const auto known = KnownProperties(settings);
    const auto bytes = ReadBytes(settingsPath);
    const auto doc = LoadSettings(bytes);
    const auto settingsDir = settingsPath.parent_path();
    const bool next = fs::exists(settingsDir / L"ScriptRegistry.xml") ||
        doc->selectSingleNode(L"/FBE/Settings[@ID='0']/ScriptCommandIds") ||
        doc->selectSingleNode(L"/FBE/Settings[@ID='0']/ShowFullPathInWindowTitle");
    Archive result{next ? L"Next" : L"2.8.6", {}};
    Capture capture(result, Selection().set());
    ExportSettings(capture, bytes, known, !next);
    auto program = settingsDir;
    if (_wcsicmp(settingsDir.filename().c_str(), L"Data") == 0) program = settingsDir.parent_path();
    if (next && _wcsicmp(settingsDir.filename().c_str(), L"Settings") == 0) {
        const auto candidate = settingsDir.parent_path().parent_path();
        const auto marker = candidate / L"portable.ini";
        if (QueryRegularFile(marker)) {
            wchar_t dataFolder[MAX_PATH] = {};
            ::GetPrivateProfileStringW(L"Portable", L"DataPath", L"Data", dataFolder, _countof(dataFolder), marker.c_str());
            if (_wcsicmp(settingsDir.parent_path().filename().c_str(), dataFolder) == 0) program = candidate;
        }
    }
    capture.File(settingsDir / L"Hotkeys.xml", L"Settings/Hotkeys.xml");
    capture.File(settingsDir / L"Words.xml", L"Settings/Words.xml");
    if (next) {
        for (const auto* name : {L"Toolbars.xml", L"ScriptRegistry.xml", L"ScriptSettings.xml", L"SearchHistory.dat",
            L"ReplaceHistory.dat", L"MRU.xml", L"ArchiveMRU.txt", L"MRUOrder.txt"})
            capture.File(settingsDir / name, std::wstring(L"Settings/") + name);
        capture.Tree(settingsDir / L"ScriptCards", L"ScriptCards");
        capture.Tree(settingsDir / L"Themes", L"Themes");
        capture.Tree(settingsDir / L"InterfaceThemes", L"InterfaceThemes");
        capture.Tree(settingsDir / L"Plugins", L"Plugins");
    }
    const auto userData = program == settingsDir ? settingsDir : settingsDir.parent_path();
    const auto userScripts = userData / L"Scripts";
    const auto scriptRoot = next && fs::exists(userScripts) ? userScripts : program / L"Scripts";
    capture.Tree(scriptRoot, L"Scripts", true);
    for (const auto& html : FbeScripts::ScriptHtmlDirectories(scriptRoot, program))
        capture.Tree(html, L"HTML");
    if (next) capture.Tree(userData / L"Dictionaries", L"Dictionaries");
    const auto nodes = doc->selectNodes(L"/FBE/Settings[@ID='0']/*");
    for (long i = 0; i < nodes->length; ++i) {
        const CString name(static_cast<const wchar_t*>(_bstr_t(nodes->item[i]->nodeName)));
        if (name != L"ShowFullPathInTitle" && (PropertyComponent(name) == Component::Invalid || !known.count(name)))
            skipped += (skipped.IsEmpty() ? L"" : L", ") + name;
    }
    if (!next)
        for (const auto* file : {L"Toolbars.xml", L"History.xml", L"Colors.xml"})
            if (fs::exists(settingsDir / file)) skipped += (skipped.IsEmpty() ? L"" : L", ") + CString(file);
    profile = std::move(result);
    return profile.files.empty() ? S_FALSE : S_OK;
} catch (const _com_error& error) { return error.Error(); }
catch (const CAtlException& error) { return error.m_hr; }
catch (const fs::filesystem_error&) { return HRESULT_FROM_WIN32(ERROR_READ_FAULT); }
catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }

HRESULT QueueProfile(Archive profile, CSettings& settings, CString& backup, RestoreMode mode)
try {
    const Location location;
    EnsureDirectories(location.settings);
    const CHandle lock(LockProfile(location));
    if (fs::exists(location.Pending())) return HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS);
    profile.restoreComponents = mode == RestoreMode::Import ? 0u :
        static_cast<unsigned>(AvailableComponents(profile).to_ulong());
    profile.removeMissing = mode == RestoreMode::Exact;
    if (profile.removeMissing && !profile.backupComponents) return InvalidProfile;
    if (mode == RestoreMode::Import) profile.backupComponents = 0;
    Archive current;
    const auto saved = CaptureProfile(settings, current, Selection().set(), true);
    if (FAILED(saved)) StartupTrace::HResult(L"settings", L"PROFILE", saved, L"Could not capture the current profile");
    CheckError(saved);
    if (saved == S_OK) {
        const auto backups = location.settings / L"ProfileBackups";
        EnsureDirectories(backups);
        GUID id = {};
        CheckError(::CoCreateGuid(&id));
        wchar_t guid[40] = {};
        if (!::StringFromGUID2(id, guid, _countof(guid))) return E_FAIL;
        backup = (backups / (std::wstring(L"profile-") + guid + L".zip")).c_str();
        CheckError(WriteArchive(backup, current, false));
    }
    return WriteArchive(location.Pending().c_str(), profile, false);
} catch (const _com_error& error) { return error.Error(); }
catch (const CAtlException& error) { return error.m_hr; }
catch (const fs::filesystem_error&) { return HRESULT_FROM_WIN32(ERROR_WRITE_FAULT); }
catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }

HRESULT ApplyQueuedProfile(CSettings& settings)
try {
    const Location location;
    const auto pending = location.Pending();
    if (!QueryRegularFile(pending)) return S_FALSE;
    const CHandle lock(LockProfile(location));
    if (!QueryRegularFile(pending)) return S_FALSE;
    Archive profile;
    CheckError(ReadArchive(pending.c_str(), profile));
    Apply(profile, settings, pending);
    return S_OK;
} catch (const _com_error& error) { return error.Error(); }
catch (const CAtlException& error) { return error.m_hr; }
catch (const fs::filesystem_error&) { return HRESULT_FROM_WIN32(ERROR_WRITE_FAULT); }
catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }

size_t CountDestinationConflicts(const Archive& profile, const CString& currentScripts)
{
    const Location location;
    const auto scripts = Selected(AvailableComponents(profile), Component::Scripts) || currentScripts.IsEmpty() ?
        location.scripts : fs::path(currentScripts.GetString());
    return static_cast<size_t>(std::count_if(profile.files.begin(), profile.files.end(), [&](const Entry& file) {
        const auto section = SettingsParts.find(EntryComponent(file.path));
        const auto destination = section != SettingsParts.end() && file.path == section->second ?
            location.settings / L"Settings.xml" : Destination(location, file.path, scripts);
        return ::GetFileAttributesW(ExtendedProfilePath(destination).c_str()) != INVALID_FILE_ATTRIBUTES;
    }));
}

HRESULT CountFilesToRemove(const Archive& profile, CSettings& settings, unsigned& count)
try {
    if (!profile.backupComponents) return InvalidProfile;
    const auto components = AvailableComponents(profile);
    const auto scripts = Selected(components, Component::Scripts) ?
        FbeSettings::ResolveScriptsFolderPath(profile.originalScripts.c_str()) : settings.GetScriptsFolder();
    count = static_cast<unsigned>(FilesToRemove(profile, settings, components, Location{},
        fs::path(scripts.GetString())).size());
    return S_OK;
} catch (const _com_error& error) { return error.Error(); }
catch (const CAtlException& error) { return error.m_hr; }
catch (const fs::filesystem_error&) { return HRESULT_FROM_WIN32(ERROR_READ_FAULT); }
catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }

HRESULT InspectAssignments(const Archive& profile, const CString& currentScripts, AssignmentReport& report, RestoreMode mode)
try {
    report = {};
    std::map<CString, CString> identities, paths;
    std::map<CString, const Entry*> archived;
    std::set<CString> assignments;
    const auto attribute = [](const MSXML2::IXMLDOMNodePtr& node, const wchar_t* name) {
        const auto attr = node->attributes->getNamedItem(name);
        return attr ? CString(static_cast<const wchar_t*>(_bstr_t(attr->text))) : CString();
    };
    for (const auto& file : profile.files) {
        CString name(file.path.c_str());
        name.MakeLower();
        archived.emplace(name, &file);
        const bool registry = file.path == L"Settings/ScriptRegistry.xml";
        if (!registry && file.path != L"Settings/Toolbars.xml") continue;
        if (file.bytes.empty()) return InvalidProfile;
        const auto doc = LoadProfileXml(file.bytes);
        if (!doc->selectSingleNode(registry ? L"/Scripts" : L"/Toolbars")) return InvalidProfile;
        const auto nodes = doc->selectNodes(L"//Script[@uid]");
        for (long i = 0; i < nodes->length; ++i) {
            const auto node = nodes->item[i];
            CString uid = attribute(node, L"uid");
            CString relative = attribute(node, L"path");
            if (uid.IsEmpty() || uid.GetLength() > 128 || (registry && relative.IsEmpty()))
                return InvalidProfile;
            uid.MakeLower();
            if (!registry) assignments.insert(uid);
            if (relative.IsEmpty()) continue;
            relative.Replace(L'\\', L'/');
            if (EntryComponent(std::wstring(L"Scripts/") + relative.GetString()) != Component::Scripts ||
                (relative.Right(3).CompareNoCase(L".js") && relative.Right(4).CompareNoCase(L".vbs"))) return InvalidProfile;
            relative.MakeLower();
            const auto mappedUid = identities.emplace(uid, relative);
            const auto mappedPath = paths.emplace(relative, uid);
            if (mappedUid.first->second != relative || mappedPath.first->second != uid) return InvalidProfile;
        }
    }
    const Location location;
    const bool incomingScripts = Selected(AvailableComponents(profile), Component::Scripts);
    const CString activeScripts = mode != RestoreMode::Import && profile.backupComponents && incomingScripts ?
        FbeSettings::ResolveScriptsFolderPath(profile.originalScripts.c_str()) : currentScripts;
    const fs::path scripts = (mode == RestoreMode::Import && incomingScripts) || activeScripts.IsEmpty() ?
        location.scripts : fs::path(activeScripts.GetString());
    const auto hasFile = [&](const CString& entry, const fs::path& fallback) {
        return archived.count(entry) || (!fallback.empty() && QueryRegularFile(fallback));
    };
    for (const auto& uid : assignments) {
        const auto identity = identities.find(uid);
        if (identity == identities.end()) { ++report.missingScripts; continue; }
        const auto& file = identity->second;
        const CString entry = L"scripts/" + file;
        if (!hasFile(entry, scripts / file.GetString())) { ++report.missingScripts; continue; }
        const CString base = file.Left(file.ReverseFind(L'.'));
        if (!hasFile(L"scripts/" + base + L".ico", scripts / (base + L".ico").GetString()) &&
            !hasFile(L"scripts/" + base + L".png", scripts / (base + L".png").GetString())) ++report.missingIcons;
        auto scriptPath = scripts / file.GetString();
        const auto physicalCard = ScriptCards::ExternalCardPath(scriptPath.make_preferred().c_str(), false);
        if (!hasFile(L"scriptcardsforscripts/" + file + L".json", physicalCard.GetString()) &&
            !archived.count(L"scriptcards/" + base + L".json")) {
            const auto script = archived.find(entry);
            ScriptCardBlock::Span span;
            const bool embedded = script != archived.end() && ScriptCardBlock::Find(script->second->bytes.data(),
                script->second->bytes.size(), span) == ScriptCardBlock::Status::Present;
            if (!embedded) ++report.missingCards;
        }
    }
    return S_OK;
} catch (const _com_error& error) { return error.Error(); }
catch (const CAtlException& error) { return error.m_hr; }
catch (const fs::filesystem_error&) { return HRESULT_FROM_WIN32(ERROR_READ_FAULT); }
catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }

}
