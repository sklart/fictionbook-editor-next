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
#include "../scripts/ScriptRegistry.h"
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
    fs::path Approval() const { return settings / L"Profile.pending.approval"; }
    fs::path Backups() const { return settings / L"ProfileBackups"; }
};

bool Selected(Selection selection, Component component)
{
    return component != Component::Invalid && selection.test(static_cast<size_t>(component));
}

fs::path OrdinaryProfilePath(const fs::path& path)
{
    const auto& text = path.native();
    if (text.rfind(LR"(\\?\UNC\)", 0) == 0) return fs::path(L"\\\\" + text.substr(8));
    if (text.rfind(LR"(\\?\)", 0) == 0) return fs::path(text.substr(4));
    return path;
}

fs::path ExtendedProfilePath(const fs::path& input)
{
    auto path = OrdinaryProfilePath(input).lexically_normal().make_preferred();
    if (path.has_relative_path() && !path.has_filename()) path = path.parent_path();
    const auto& name = path.native();
    if (!path.is_absolute()) return path;
    if (name.rfind(LR"(\\.\)", 0) == 0) CheckError(InvalidProfile);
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

CString PathKey(const fs::path& path)
{
    CString key(ExtendedProfilePath(path).c_str());
    key.MakeUpper();
    return key;
}

bool Within(const fs::path& root, const fs::path& path)
{
    CString base = PathKey(root);
    base.TrimRight(L"\\");
    base += L'\\';
    return PathKey(path).Left(base.GetLength()) == base;
}

void CheckDestination(const Location& location, const fs::path& destination)
{
    if (!Within(location.settings, destination) && !Within(location.data, destination)) CheckError(InvalidProfile);
    const auto program = fs::path(DeploymentContext::ExecutableDirectory());
    for (const auto* folder : {L"Scripts", L"HTML", L"ScriptCards", L"Themes", L"InterfaceThemes", L"Plugins"})
        if (Within(program / folder, destination)) CheckError(InvalidProfile);
}

void CheckParentDirectories(const fs::path& directory)
{
    const auto normalized = OrdinaryProfilePath(directory).lexically_normal().make_preferred();
    if (!normalized.is_absolute()) CheckError(InvalidProfile);
    for (auto path = normalized; path != path.root_path(); path = path.parent_path()) {
        // A UNC share itself is not a directory entry on which attributes can be queried.
        if (path.root_name().native().rfind(LR"(\\)", 0) == 0 && path.parent_path() == path.root_path()) break;
        const auto flags = ::GetFileAttributesW(ExtendedProfilePath(path).c_str());
        if (flags == INVALID_FILE_ATTRIBUTES) {
            const auto error = ::GetLastError();
            if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND) CheckError(HRESULT_FROM_WIN32(error));
        } else if (!(flags & FILE_ATTRIBUTE_DIRECTORY) || (flags & FILE_ATTRIBUTE_REPARSE_POINT)) {
            CheckError(InvalidProfile);
        }
    }
}

void EnsureDirectories(const fs::path& directory)
{
    CheckParentDirectories(directory);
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

void StageFile(SettingsFileTransaction& files, const fs::path& path, const std::vector<unsigned char>& bytes,
    bool createOnly = false)
{
    EnsureDirectories(path.parent_path());
    QueryRegularFile(path);
    const CString destination(ExtendedProfilePath(path).c_str());
    const CString temporary = SettingsFileTransaction::Temporary(destination);
    if (temporary.IsEmpty()) CheckError(HRESULT_FROM_WIN32(::GetLastError()));
    files.Add(destination, temporary, createOnly);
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

std::vector<fs::path> FilesToRemove(CSettings& settings, Selection components,
    const Location& location, const fs::path& scripts, const std::map<CString, const Entry*>& destinations)
{
    Archive current;
    CheckError(CaptureProfile(settings, current, components, true));
    std::set<CString> seen;
    std::vector<fs::path> paths;
    for (const auto& file : current.files) {
        if (IsSettingsPart(file) || file.path.rfind(ScriptCardBinding, 0) == 0) continue;
        auto path = ExtendedProfilePath(Destination(location, file.path, scripts));
        const auto key = PathKey(path);
        if (!destinations.count(key) && seen.insert(key).second && QueryRegularFile(path)) {
            CheckDestination(location, path);
            paths.push_back(std::move(path));
        }
    }
    return paths;
}

std::map<std::wstring, std::vector<fs::path>> BoundCardTargets(const Archive& profile, const Location& location,
    const fs::path& scripts)
{
    std::map<std::wstring, std::vector<fs::path>> targets;
    for (const auto& binding : profile.cardBindings) {
        if (scripts.empty()) CheckError(InvalidProfile);
        auto script = scripts / binding.scriptPath;
        const CString card = ScriptCards::ExternalCardPath(script.make_preferred().c_str(), false);
        const fs::path path(card.GetString());
        if (!Within(location.settings / L"ScriptCards", path)) CheckError(InvalidProfile);
        targets[binding.storedPath].push_back(path);
    }
    return targets;
}

struct FileChange {
    fs::path path;
    const Entry* input;
    bool remove;
};

struct Operations {
    fs::path scripts;
    fs::path settingsPath;
    std::wstring settingsBefore;
    std::vector<unsigned char> settingsAfter;
    std::vector<FileChange> files;

    const std::vector<unsigned char>& Contents(const FileChange& change) const
    {
        return change.input ? change.input->bytes : settingsAfter;
    }
};

std::wstring Digest(const std::vector<unsigned char>& bytes)
{
    const unsigned char empty = 0;
    const auto sha = ScriptCardBlock::Sha256Raw(bytes.empty() ? &empty : bytes.data(), bytes.size());
    if (sha.GetLength() != 64) CheckError(E_FAIL);
    return sha.GetString();
}

struct Original {
    std::wstring sha;
    std::vector<unsigned char> bytes;
};

Original ReadOriginal(const fs::path& path)
{
    CheckParentDirectories(path.parent_path());
    if (!QueryRegularFile(path)) return {L"-", {}};
    auto bytes = ReadBytes(path);
    auto sha = Digest(bytes);
    return {std::move(sha), std::move(bytes)};
}

Selection SelectedWithDependencies(const Archive& profile, Selection selected)
{
    if ((Selected(selected, Component::Toolbars) || Selected(selected, Component::Hotkeys)) &&
        Selected(AvailableComponents(profile), Component::ScriptIdentity))
        selected.set(static_cast<size_t>(Component::ScriptIdentity));
    return selected;
}

Operations BuildOperations(const Archive& profile, CSettings& settings, RestoreMode mode,
    bool preview = false, Selection requested = Selection().set())
{
    const Location location;
    Operations result;
    result.settingsPath = ExtendedProfilePath(location.settings / L"Settings.xml");
    const auto settingsBefore = ReadOriginal(result.settingsPath);
    result.settingsBefore = settingsBefore.sha;
    const auto target = LoadSettings(settingsBefore.bytes);
    const auto known = KnownProperties(settings);
    std::map<CString, const Entry*> destinations;
    bool settingsChanged = false;
    const auto components = AvailableComponents(profile) & SelectedWithDependencies(profile, requested);
    const bool exact = mode == RestoreMode::Exact;
    const bool restoreScripts = mode != RestoreMode::Import && profile.backupComponents && Selected(components, Component::Scripts);
    const auto scriptsSetting = target->selectSingleNode(L"/FBE/Settings[@ID='0']/ScriptsFolder");
    const CString storedScripts = restoreScripts ? CString(profile.originalScripts.c_str()) :
        (scriptsSetting ? CString(static_cast<LPCWSTR>(_bstr_t(scriptsSetting->text))) : settings.GetDefaultScriptsFolderStored());
    const fs::path scripts = Selected(components, Component::Scripts) && !restoreScripts ? location.scripts :
        fs::path(FbeSettings::ResolveScriptsFolderPath(storedScripts).GetString());
    result.scripts = ExtendedProfilePath(scripts);
    if (!preview && restoreScripts && (scripts.empty() || !fs::is_directory(ExtendedProfilePath(scripts)))) {
        if (ExtendedProfilePath(scripts) != ExtendedProfilePath(location.scripts))
            CheckError(HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND));
    }
    if (exact) {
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
    const auto boundCards = Selected(components, Component::ScriptIdentity) ?
        BoundCardTargets(profile, location, scripts) : std::map<std::wstring, std::vector<fs::path>>{};
    const auto install = [&](const Entry& file, const fs::path& path) {
        CheckDestination(location, path);
        auto destination = ExtendedProfilePath(path);
        const auto key = PathKey(destination);
        const auto insertion = destinations.emplace(key, &file);
        if (!insertion.second) {
            const auto& existing = *insertion.first->second;
            // Colliding legacy or new card bindings are accepted only if the
            // two entries have identical contents.
            if (!Within(location.settings / L"ScriptCards", path) || existing.bytes != file.bytes)
                CheckError(InvalidProfile);
            return;
        }
        result.files.push_back({std::move(destination), &file, false});
    };
    for (const auto& file : profile.files) {
        const auto component = EntryComponent(file.path);
        if (!Selected(components, component)) continue;
        if (!IsSettingsPart(file)) {
            const auto bindings = boundCards.find(file.path);
            if (bindings != boundCards.end()) {
                for (const auto& path : bindings->second) install(file, path);
                continue;
            }
            const auto destination = Destination(location, file.path, scripts);
            install(file, destination);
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
    if (exact) {
        for (auto& path : FilesToRemove(settings, components, location, scripts, destinations))
            result.files.push_back({std::move(path), nullptr, true});
    }
    if (Selected(components, Component::Scripts)) {
        const auto folder = DeploymentContext::CurrentMode() == DeploymentContext::Mode::Portable ?
            location.scripts.lexically_relative(DeploymentContext::ExecutableDirectory()) : location.scripts;
        SetProperty(target, L"ScriptsFolder", restoreScripts ? storedScripts.GetString() : folder.c_str());
        SetProperty(target, L"CheckScriptsOnStartup", L"0");
        settingsChanged = true;
    }
    if (settingsChanged) {
        result.settingsAfter = SettingsBytes(target);
        result.files.push_back({result.settingsPath, nullptr, false});
    }
    std::sort(result.files.begin(), result.files.end(), [](const FileChange& left, const FileChange& right) {
        return left.path.native() < right.path.native();
    });
    return result;
}

std::vector<unsigned char> TextBytes(std::wstring_view value)
{
    // Local plan records are UTF-16LE and never consumed as ZIP metadata.
    const auto bytes = reinterpret_cast<const unsigned char*>(value.data());
    return {bytes, bytes + value.size() * sizeof(wchar_t)};
}

std::wstring ReadPlanText(const fs::path& path)
{
    const auto bytes = ReadOriginal(path).bytes;
    if (bytes.empty() || bytes.size() % sizeof(wchar_t)) CheckError(InvalidProfile);
    std::wstring result(bytes.size() / sizeof(wchar_t), L'\0');
    memcpy(result.data(), bytes.data(), bytes.size());
    return result;
}

constexpr HRESULT StalePlan = HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH);

void WriteLocalFile(const fs::path& path, const std::vector<unsigned char>& bytes)
{
    SettingsFileTransaction files;
    StageFile(files, path, bytes, true);
    if (!files.Commit()) CheckError(HRESULT_FROM_WIN32(files.Error()));
}

std::wstring NewId()
{
    GUID id = {};
    CheckError(::CoCreateGuid(&id));
    wchar_t text[40] = {};
    if (!::StringFromGUID2(id, text, _countof(text))) CheckError(E_FAIL);
    return text;
}

fs::path RecoveryFolder(const Location& location, const std::wstring& stem)
{
    if (stem.size() != 46 || stem.substr(0, 8) != L"profile-") CheckError(InvalidProfile);
    GUID id = {};
    CheckError(::CLSIDFromString(stem.c_str() + 8, &id));
    return location.Backups() / (stem + L".files");
}

fs::path OriginalPath(const fs::path& folder, size_t index)
{
    return folder / (std::to_wstring(index + 1) + L".bin");
}

RestorePlan DescribeOperations(const Archive& profile, const Operations& operations,
    const fs::path& saveOriginals = {}, const fs::path& verifyOriginals = {})
{
    RestorePlan plan;
    plan.record = L"FBE exact restore 1\r\n" + operations.scripts.native() + L"\r\n" +
        operations.settingsPath.native() + L"\t" + operations.settingsBefore + L"\r\n" +
        std::to_wstring(profile.restoreComponents) + L"\t" + profile.originalScripts + L"\r\n";
    size_t index = 0;
    size_t total = 0;
    for (const auto& change : operations.files) {
        const auto original = ReadOriginal(change.path);
        if (!change.input && !change.remove && original.sha != operations.settingsBefore) CheckError(StalePlan);
        if (original.bytes.size() > MaxProfileBytes - total) CheckError(HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE));
        total += original.bytes.size();
        const auto after = change.remove ? L"-" : Digest(operations.Contents(change));
        const wchar_t* action = change.remove ? L"delete" : original.sha == L"-" ? L"create" : L"replace";
        plan.record += change.path.native() + L"\t" + action + L"\t" + original.sha + L"\t" + after + L"\r\n";
        plan.before.push_back(original.sha);
        if (change.remove) plan.removals.push_back(change.path);
        if (original.sha != L"-") {
            if (!saveOriginals.empty()) WriteLocalFile(OriginalPath(saveOriginals, index), original.bytes);
            if (!verifyOriginals.empty() && ReadOriginal(OriginalPath(verifyOriginals, index)).sha != original.sha)
                CheckError(InvalidProfile);
        }
        ++index;
    }
    return plan;
}

void NormalizeMode(Archive& profile, RestoreMode mode)
{
    profile.restoreComponents = mode == RestoreMode::Import ? 0u :
        static_cast<unsigned>(AvailableComponents(profile).to_ulong());
    profile.removeMissing = mode == RestoreMode::Exact;
    if (profile.removeMissing && !profile.backupComponents) CheckError(InvalidProfile);
    if (mode == RestoreMode::Import) profile.backupComponents = 0;
}

void Apply(const Archive& profile, CSettings& settings, const Location& location)
{
    const auto mode = profile.removeMissing ? RestoreMode::Exact :
        profile.restoreComponents ? RestoreMode::Overlay : RestoreMode::Import;
    const bool approved = QueryRegularFile(location.Approval());
    if (profile.removeMissing != approved) CheckError(StalePlan);
    const auto operations = BuildOperations(profile, settings, mode);
    const auto pending = location.Pending();
    RestorePlan actual;
    fs::path recovery;
    if (profile.removeMissing) {
        const auto receipt = ReadPlanText(location.Approval());
        const auto newline = receipt.find(L'\n');
        if (newline == std::wstring::npos) CheckError(StalePlan);
        const auto stem = receipt.substr(0, newline);
        recovery = RecoveryFolder(location, stem);
        actual = DescribeOperations(profile, operations);
        if (Digest(TextBytes(actual.record)) != receipt.substr(newline + 1) ||
            actual.record != ReadPlanText(recovery / L"plan.txt")) CheckError(StalePlan);
        const auto backup = location.Backups() / (stem + L".zip");
        if (!QueryRegularFile(backup)) CheckError(InvalidProfile);
        Archive verified;
        CheckError(ReadArchive(backup.c_str(), verified));
        if (!verified.backupComponents || verified.restoreComponents || verified.removeMissing) CheckError(InvalidProfile);
        if (DescribeOperations(profile, operations, {}, recovery).record != actual.record) CheckError(StalePlan);
    }

    SettingsFileTransaction files;
    std::map<CString, std::wstring> expected;
    for (size_t i = 0; i < operations.files.size(); ++i) {
        const auto& change = operations.files[i];
        if (change.remove) {
            CheckParentDirectories(change.path.parent_path());
            files.Add(change.path.c_str());
        } else {
            StageFile(files, change.path, operations.Contents(change), profile.removeMissing && actual.before[i] == L"-");
        }
        if (profile.removeMissing) expected.emplace(change.path.c_str(), actual.before[i]);
    }
    if (profile.removeMissing) {
        // Recheck the membership after staging and validate each original once it
        // has been moved out of the way, immediately before installing the replacement.
        if (DescribeOperations(profile, BuildOperations(profile, settings, RestoreMode::Exact)).record != actual.record)
            CheckError(StalePlan);
        files.Add(location.Approval().c_str());
    }
    files.Add(pending.c_str());
    const auto verify = [&](const CString& destination, const CString& moved) {
        const auto target = expected.find(destination);
        if (target == expected.end()) return true;
        try {
            return target->second == (moved.IsEmpty() ? L"-" : ReadOriginal(fs::path(moved.GetString())).sha);
        } catch (const _com_error&) { return false; }
        catch (const CAtlException&) { return false; }
        catch (const fs::filesystem_error&) { return false; }
        catch (const std::bad_alloc&) { return false; }
    };
    if (!(profile.removeMissing ? files.Commit(verify) : files.Commit())) CheckError(HRESULT_FROM_WIN32(files.Error()));
}

void RetireQueuedProfile(const Location& location, HRESULT reason = S_OK)
{
    EnsureDirectories(location.Backups());
    const auto stem = L"cancelled-" + NewId();
    const auto move = [&](const fs::path& source, LPCWSTR extension) {
        if (!QueryRegularFile(source)) return;
        const auto destination = location.Backups() / (stem + extension);
        if (!SettingsFileTransaction::MoveStagedFile(source.c_str(), destination.c_str(), MOVEFILE_WRITE_THROUGH))
            CheckError(HRESULT_FROM_WIN32(::GetLastError()));
    };
    // Move the ZIP first: a partial cancellation must never leave it applicable.
    move(location.Pending(), L".zip");
    move(location.Approval(), L".approval");
    if (FAILED(reason)) {
        CString message;
        message.Format(L"HRESULT=0x%08lX\r\n", static_cast<unsigned long>(reason));
        WriteLocalFile(location.Backups() / (stem + L".failure.txt"), TextBytes(message.GetString()));
    }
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
    selected = SelectedWithDependencies(profile, selected);
    profile.backupComponents &= static_cast<unsigned>(selected.to_ulong());
    if (!Selected(selected, Component::ScriptIdentity)) profile.cardBindings.clear();
    profile.files.erase(std::remove_if(profile.files.begin(), profile.files.end(), [&](const Entry& file) {
        return !Selected(selected, EntryComponent(file.path));
    }), profile.files.end());
}

namespace {

void CaptureCardBindings(Archive& profile, const Location& location, const fs::path& scripts)
{
    if (scripts.empty()) return;
    std::map<CString, const Entry*> stored;
    for (const auto& file : profile.files)
        if (file.path.rfind(L"ScriptCards/", 0) == 0)
            stored.emplace(PathKey(location.settings / file.path), &file);
    if (stored.empty()) return;

    std::set<CString> seen;
    const auto associate = [&](CString relative, const CString& uid) {
        relative.Replace(L'\\', L'/');
        const auto logical = std::wstring(ScriptCardBinding) + relative.GetString() + L".json";
        if (EntryComponent(logical) != Component::ScriptIdentity) return;
        auto script = scripts / relative.GetString();
        const CString card = ScriptCards::ExternalCardPath(script.make_preferred().c_str(), false);
        if (card.IsEmpty()) return;
        const auto match = stored.find(PathKey(fs::path(card.GetString())));
        if (match == stored.end()) return;
        CString key(relative);
        key.MakeUpper();
        if (seen.insert(key).second)
            profile.cardBindings.push_back({match->second->path, relative.GetString(), uid.GetString()});
    };
    const auto registry = location.settings / L"ScriptRegistry.xml";
    if (QueryRegularFile(registry)) {
        const auto doc = LoadProfileXml(ReadBytes(registry));
        const auto nodes = doc->selectNodes(L"/Scripts/Script");
        for (long i = 0; i < nodes->length; ++i) {
            const auto attrs = nodes->item[i]->attributes;
            const auto path = attrs->getNamedItem(L"path");
            const auto uid = attrs->getNamedItem(L"uid");
            if (path) associate(static_cast<LPCWSTR>(_bstr_t(path->text)),
                uid ? CString(static_cast<LPCWSTR>(_bstr_t(uid->text))) : CString());
        }
    }

    const auto root = ExtendedProfilePath(scripts);
    const DWORD attrs = ::GetFileAttributesW(root.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY) || (attrs & FILE_ATTRIBUTE_REPARSE_POINT))
        return;
    for (fs::recursive_directory_iterator item(root), end; item != end; ++item) {
        const DWORD flags = ::GetFileAttributesW(item->path().c_str());
        if (flags == INVALID_FILE_ATTRIBUTES) CheckError(HRESULT_FROM_WIN32(::GetLastError()));
        if (flags & FILE_ATTRIBUTE_REPARSE_POINT) {
            item.disable_recursion_pending();
            continue;
        }
        if (!(flags & FILE_ATTRIBUTE_DIRECTORY) && _wcsicmp(item->path().extension().c_str(), L".js") == 0)
            associate(item->path().lexically_relative(root).generic_wstring().c_str(), CString());
    }
}

}

HRESULT CaptureProfile(CSettings& settings, Archive& profile, Selection selected, bool backup)
try {
    const Location location;
    Archive result{CString(FBE_VERSION_STRING).GetString(), {}};
    result.contentAddressedCards = true;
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
        CaptureCardBindings(result, location, fs::path(settings.GetScriptsFolder().GetString()));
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

HRESULT PrepareExactRestore(Archive& profile, CSettings& settings, RestorePlan& plan)
try {
    NormalizeMode(profile, RestoreMode::Exact);
    plan = DescribeOperations(profile, BuildOperations(profile, settings, RestoreMode::Exact));
    return S_OK;
} catch (const _com_error& error) { return error.Error(); }
catch (const CAtlException& error) { return error.m_hr; }
catch (const fs::filesystem_error&) { return HRESULT_FROM_WIN32(ERROR_READ_FAULT); }
catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }

HRESULT QueueProfile(Archive profile, CSettings& settings, CString& backup, RestoreMode mode, const RestorePlan* approval)
try {
    const Location location;
    EnsureDirectories(location.settings);
    const CHandle lock(LockProfile(location));
    if (QueryRegularFile(location.Pending())) return HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS);
    if (QueryRegularFile(location.Approval())) RetireQueuedProfile(location);
    NormalizeMode(profile, mode);
    if (profile.removeMissing && (!approval || approval->record.empty())) return StalePlan;

    Archive current;
    CheckError(CaptureProfile(settings, current, Selection().set(), true));
    EnsureDirectories(location.Backups());
    const auto stem = L"profile-" + NewId();
    backup = (location.Backups() / (stem + L".zip")).c_str();
    CheckError(WriteArchive(backup, current, false));
    if (profile.removeMissing) {
        Archive verified;
        CheckError(ReadArchive(backup, verified));
        const auto operations = BuildOperations(profile, settings, RestoreMode::Exact);
        if (DescribeOperations(profile, operations).record != approval->record) return StalePlan;
        const auto recovery = RecoveryFolder(location, stem);
        if (!fs::create_directory(recovery)) return HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS);
        if (DescribeOperations(profile, operations, recovery).record != approval->record ||
            DescribeOperations(profile, BuildOperations(profile, settings, RestoreMode::Exact), {}, recovery).record != approval->record)
            return StalePlan;
        WriteLocalFile(recovery / L"plan.txt", TextBytes(approval->record));
        WriteLocalFile(location.Approval(), TextBytes(stem + L"\n" + Digest(TextBytes(approval->record))));
    }
    const HRESULT queued = WriteArchive(location.Pending().c_str(), profile, false);
    if (FAILED(queued) && profile.removeMissing) RetireQueuedProfile(location);
    return queued;
} catch (const _com_error& error) { return error.Error(); }
catch (const CAtlException& error) { return error.m_hr; }
catch (const fs::filesystem_error&) { return HRESULT_FROM_WIN32(ERROR_WRITE_FAULT); }
catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }

bool HasQueuedProfile()
{
    const Location location;
    return ::GetFileAttributesW(location.Pending().c_str()) != INVALID_FILE_ATTRIBUTES;
}

HRESULT CancelQueuedProfile()
try {
    const Location location;
    if (!HasQueuedProfile()) return S_FALSE;
    const CHandle lock(LockProfile(location));
    RetireQueuedProfile(location);
    return S_OK;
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
    const HRESULT result = [&]() -> HRESULT {
        try {
            Archive profile;
            CheckError(ReadArchive(pending.c_str(), profile));
            Apply(profile, settings, location);
            return S_OK;
        } catch (const _com_error& error) { return error.Error(); }
        catch (const CAtlException& error) { return error.m_hr; }
        catch (const fs::filesystem_error&) { return HRESULT_FROM_WIN32(ERROR_WRITE_FAULT); }
        catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }
    }();
    if (FAILED(result)) {
        StartupTrace::HResult(L"settings", L"PROFILE", result, L"Retiring unapplied profile archive");
        RetireQueuedProfile(location, result);
    }
    return result;
} catch (const _com_error& error) { return error.Error(); }
catch (const CAtlException& error) { return error.m_hr; }
catch (const fs::filesystem_error&) { return HRESULT_FROM_WIN32(ERROR_WRITE_FAULT); }
catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }

namespace {

CString SlashPath(CString path)
{
    path.Replace(L'\\', L'/');
    path.MakeLower();
    return path;
}

CString DisplayPath(const fs::path& path)
{
    return OrdinaryProfilePath(path).c_str();
}

bool PossibleScript(const CString& relative)
{
    return EntryComponent(std::wstring(L"Scripts/") + relative.GetString()) == Component::Scripts &&
        (!relative.Right(3).CompareNoCase(L".js") || !relative.Right(4).CompareNoCase(L".vbs"));
}

CString Attribute(const MSXML2::IXMLDOMNodePtr& node, LPCWSTR name)
{
    const auto attr = node->attributes->getNamedItem(name);
    return attr ? CString(static_cast<LPCWSTR>(_bstr_t(attr->text))) : CString();
}

std::vector<FbeScripts::ScriptIdentity> ProfileIdentities(const std::vector<unsigned char>& bytes)
{
    std::vector<FbeScripts::ScriptIdentity> identities;
    if (bytes.empty()) return identities;
    const auto doc = LoadProfileXml(bytes);
    if (!doc->selectSingleNode(L"/Scripts")) CheckError(InvalidProfile);
    const auto nodes = doc->selectNodes(L"/Scripts/Script");
    std::set<CString> uids, paths;
    for (long i = 0; i < nodes->length; ++i) {
        const auto node = nodes->item[i];
        auto uid = Attribute(node, L"uid");
        uid.MakeLower();
        auto path = SlashPath(Attribute(node, L"path"));
        if (uid.IsEmpty() || uid.GetLength() > 128 || !PossibleScript(path) ||
            !uids.insert(uid).second || !paths.insert(path).second) CheckError(InvalidProfile);
        identities.push_back({std::move(uid), std::move(path), Attribute(node, L"fingerprint"), Attribute(node, L"name")});
    }
    return identities;
}

class Projection {
    const Operations& m_operations;
    std::map<CString, const FileChange*> m_changes;

public:
    explicit Projection(const Operations& operations) : m_operations(operations)
    {
        for (const auto& change : operations.files) m_changes.emplace(PathKey(change.path), &change);
    }

    const FileChange* Change(const fs::path& path) const
    {
        const auto found = m_changes.find(PathKey(path));
        return found == m_changes.end() ? nullptr : found->second;
    }

    bool Exists(const fs::path& path) const
    {
        const auto change = Change(path);
        if (change) return !change->remove;
        const DWORD flags = ::GetFileAttributesW(ExtendedProfilePath(path).c_str());
        return flags != INVALID_FILE_ATTRIBUTES && !(flags & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT));
    }

    std::vector<unsigned char> Bytes(const fs::path& path) const
    {
        const auto change = Change(path);
        if (change) return change->remove ? std::vector<unsigned char>{} : m_operations.Contents(*change);
        return Exists(path) ? ReadBytes(path) : std::vector<unsigned char>{};
    }
};

using ScriptPaths = std::map<CString, fs::path>;

ScriptPaths ScriptsUnder(const fs::path& directory)
{
    ScriptPaths result;
    if (directory.empty()) return result;
    const auto root = ExtendedProfilePath(directory);
    const DWORD attributes = ::GetFileAttributesW(root.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY) ||
        (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) return result;
    for (fs::recursive_directory_iterator item(root, fs::directory_options::skip_permission_denied), end; item != end; ++item) {
        const DWORD flags = ::GetFileAttributesW(item->path().c_str());
        if (flags == INVALID_FILE_ATTRIBUTES || (flags & FILE_ATTRIBUTE_REPARSE_POINT)) {
            item.disable_recursion_pending();
            continue;
        }
        if (flags & FILE_ATTRIBUTE_DIRECTORY || _wcsicmp(item->path().extension().c_str(), L".js") != 0) continue;
        const auto relative = SlashPath(item->path().lexically_relative(root).generic_wstring().c_str());
        if (PossibleScript(relative)) result.emplace(relative, item->path());
    }
    return result;
}

void ProjectScripts(ScriptPaths& paths, const Operations& operations)
{
    if (operations.scripts.empty()) return;
    for (const auto& change : operations.files) {
        if (!Within(operations.scripts, change.path) || _wcsicmp(change.path.extension().c_str(), L".js") != 0) continue;
        const auto& root = operations.scripts.native();
        const auto relative = SlashPath(change.path.c_str() + root.size() + 1);
        if (change.remove) paths.erase(relative);
        else paths[relative] = change.path;
    }
}

using ScriptReferences = std::vector<UnavailableScript>;

ScriptReferences ToolbarReferences(const std::vector<unsigned char>& bytes, std::vector<FbeScripts::ScriptIdentity>& identities)
{
    ScriptReferences result;
    if (bytes.empty()) return result;
    const auto doc = LoadProfileXml(bytes);
    if (!doc->selectSingleNode(L"/Toolbars")) CheckError(InvalidProfile);
    const auto nodes = doc->selectNodes(L"/Toolbars/Toolbar/Script");
    std::set<CString> usedPaths, usedUids;
    for (const auto& identity : identities) {
        usedPaths.insert(identity.relativePath);
        usedUids.insert(identity.uid);
    }
    for (long i = 0; i < nodes->length; ++i) {
        const auto node = nodes->item[i];
        auto uid = Attribute(node, L"uid");
        uid.MakeLower();
        auto path = SlashPath(Attribute(node, L"path"));
        if (uid.GetLength() > 128 || (!path.IsEmpty() && !PossibleScript(path))) CheckError(InvalidProfile);
        if (uid.IsEmpty() && path.IsEmpty()) continue;
        auto name = Attribute(node, L"name");
        const auto toolbar = node->parentNode;
        auto label = Attribute(toolbar, L"name");
        if (label.IsEmpty()) label = Attribute(toolbar, L"id");
        if (!uid.IsEmpty() && !path.IsEmpty() && !usedUids.count(uid) && !usedPaths.count(path)) {
            usedUids.insert(uid);
            usedPaths.insert(path);
            identities.push_back({uid, path, CString(), name});
        }
        UnavailableScript reference;
        reference.name = std::move(name);
        reference.relativePath = std::move(path);
        reference.uid = std::move(uid);
        reference.toolbars.push_back(std::move(label));
        result.push_back(std::move(reference));
    }
    return result;
}

void AddHotkeyReferences(ScriptReferences& references, const std::vector<unsigned char>& bytes, const ScriptPaths& target)
{
    if (bytes.empty()) return;
    const auto doc = LoadProfileXml(bytes);
    const auto nodes = doc->selectNodes(L"/FBE/HkGroups/HkGroup[GroupName='Scripts']/Hotkeys/Hotkey");
    for (long i = 0; i < nodes->length; ++i) {
        const auto node = nodes->item[i];
        const auto name = node->selectSingleNode(L"Name");
        const auto accel = node->selectSingleNode(L"Accel");
        if (!name || !accel) continue;
        const auto key = SlashPath(static_cast<LPCWSTR>(_bstr_t(name->text)));
        const CString encoded(static_cast<LPCWSTR>(_bstr_t(accel->text)));
        const int delimiter = encoded.Find(L';');
        if (delimiter < 0) continue;
        const int code = _wtoi(encoded.Mid(delimiter + 1));
        const int modifiers = _wtoi(encoded.Left(delimiter));
        if (code <= 0 || code > USHRT_MAX || modifiers < 0 || modifiers > UCHAR_MAX) continue;
        const ACCEL shortcut{static_cast<BYTE>(modifiers), static_cast<WORD>(code), 0};
        UnavailableScript reference;
        if (key.Left(7) == L"script:") {
            reference.uid = key.Mid(7);
            if (reference.uid.IsEmpty()) continue;
        } else {
            // Legacy hotkeys resolve by the longest unambiguous relative suffix.
            for (const auto& [relative, path] : target) {
                if (key == relative || (key.GetLength() > relative.GetLength() &&
                    key.Right(relative.GetLength()) == relative && key[key.GetLength() - relative.GetLength() - 1] == L'/'))
                    if (reference.relativePath.GetLength() < relative.GetLength()) reference.relativePath = relative;
            }
            if (reference.relativePath.IsEmpty()) {
                const CString leaf = key.Mid(key.ReverseFind(L'/') + 1);
                if (!PossibleScript(leaf)) continue;
                reference.name = key;
            }
        }
        reference.hotkeys.push_back(U::AccelToString(shortcut));
        references.push_back(std::move(reference));
    }
}

using ScriptNames = std::map<CString, CString>;

ScriptNames ResolveProjectedIdentities(const std::vector<FbeScripts::ScriptIdentity>& identities, const ScriptPaths& paths,
    const Projection& projection)
{
    const bool needFingerprints = std::any_of(identities.begin(), identities.end(), [&](const auto& identity) {
        return !identity.fingerprint.IsEmpty() && !paths.count(identity.relativePath);
    });
    std::set<CString> registered;
    for (const auto& identity : identities) registered.insert(identity.relativePath);
    std::vector<FbeScripts::ScriptIdentityCandidate> candidates;
    for (const auto& [relative, path] : paths) {
        CString fingerprint;
        if (needFingerprints && !registered.count(relative)) {
            const auto bytes = projection.Bytes(path);
            fingerprint = FbeScripts::FormatScriptFingerprint(
                FbeScripts::UpdateScriptFingerprint(FbeScripts::ScriptFingerprintSeed, bytes.data(), bytes.size()));
        }
        candidates.push_back({relative, std::move(fingerprint)});
    }
    const auto matches = FbeScripts::MatchScriptIdentities(identities, candidates);
    ScriptNames result;
    for (size_t i = 0; i < matches.size(); ++i)
        if (matches[i] != identities.size()) result.emplace(identities[matches[i]].uid, candidates[i].relativePath);
    return result;
}

}

HRESULT InspectAssignments(const Archive& profile, Selection selected, CSettings& settings, AssignmentReport& report, RestoreMode mode)
try {
    report = {};
    if (selected.none()) return S_OK;
    const Location location;
    const auto operations = BuildOperations(profile, settings, mode, true, selected);
    const Projection projected(operations);
    report.scriptsDirectory = DisplayPath(operations.scripts);
    for (const auto& change : operations.files)
        if (!change.remove && QueryRegularFile(change.path)) ++report.conflicts;

    const auto registry = location.settings / L"ScriptRegistry.xml";
    auto identities = ProfileIdentities(projected.Bytes(registry));
    auto references = ToolbarReferences(projected.Bytes(location.settings / L"Toolbars.xml"), identities);
    const auto installed = ScriptsUnder(operations.scripts);
    auto target = installed;
    ProjectScripts(target, operations);
    AddHotkeyReferences(references, projected.Bytes(location.settings / L"Hotkeys.xml"), target);
    if (references.empty()) return S_OK;

    const auto resolved = ResolveProjectedIdentities(identities, target, projected);
    std::map<CString, const FbeScripts::ScriptIdentity*> byUid;
    for (const auto& identity : identities) byUid.emplace(identity.uid, &identity);
    std::map<CString, UnavailableScript> scripts;
    for (auto& reference : references) {
        CString activePath = reference.relativePath;
        if (!reference.uid.IsEmpty()) {
            const auto match = resolved.find(reference.uid);
            const auto registered = byUid.find(reference.uid);
            // The runtime treats a registered UID as authoritative over a stale toolbar path.
            if (match != resolved.end()) activePath = match->second;
            else if (registered != byUid.end()) activePath = registered->second->relativePath;
            if (reference.name.IsEmpty() && registered != byUid.end()) reference.name = registered->second->name;
        }
        const bool conflictingUid = !reference.uid.IsEmpty() && !resolved.count(reference.uid) && target.count(activePath);
        CString key = conflictingUid || (activePath.IsEmpty() && !reference.uid.IsEmpty()) ? L"uid:" + reference.uid :
            !activePath.IsEmpty() ? L"path:" + activePath : L"legacy:" + reference.name;
        auto& row = scripts[key];
        row.relativePath = activePath;
        if (!reference.uid.IsEmpty()) row.uid = reference.uid;
        if (row.name.IsEmpty()) row.name = reference.name;
        row.toolbars.insert(row.toolbars.end(), reference.toolbars.begin(), reference.toolbars.end());
        row.hotkeys.insert(row.hotkeys.end(), reference.hotkeys.begin(), reference.hotkeys.end());
    }

    const auto stock = fs::path(DeploymentContext::ExecutableDirectory()) / L"Scripts";
    const bool external = PathKey(operations.scripts) != PathKey(location.scripts) &&
        PathKey(operations.scripts) != PathKey(stock);
    std::set<CString> archived;
    for (const auto& file : profile.files)
        if (Selected(selected, Component::Scripts) && file.path.rfind(L"Scripts/", 0) == 0)
            archived.insert(SlashPath(file.path.c_str()));
    const auto originalRoot = fs::path(settings.GetScriptsFolder().GetString());
    const Operations originalOperations;
    const Projection unchanged(originalOperations);
    auto oldIdentities = ProfileIdentities(unchanged.Bytes(registry));
    ToolbarReferences(unchanged.Bytes(location.settings / L"Toolbars.xml"), oldIdentities);
    ScriptNames oldPaths;
    for (const auto& identity : oldIdentities) oldPaths.emplace(identity.uid, identity.relativePath);
    for (auto& [key, row] : scripts) {
        const auto relative = row.relativePath;
        const auto found = target.find(relative);
        const bool available = found != target.end() && (row.uid.IsEmpty() || resolved.count(row.uid) != 0);
        const auto script = operations.scripts / relative.GetString();
        const auto change = projected.Change(script);
        row.inArchive = !relative.IsEmpty() && archived.count(L"scripts/" + relative) != 0;
        row.inTarget = installed.count(relative) != 0;
        if (!available) {
            if (relative.IsEmpty() || (found != target.end() && !row.uid.IsEmpty()))
                row.reason = UnavailableReason::Unresolved;
            else if (change && change->remove) row.reason = UnavailableReason::Removed;
            else if (row.inArchive) row.reason = UnavailableReason::InactiveArchive;
            const auto previous = oldPaths.find(row.uid);
            const auto previousPath = previous == oldPaths.end() ? relative : previous->second;
            if (!originalRoot.empty() && !previousPath.IsEmpty() && unchanged.Exists(originalRoot / previousPath.GetString()))
                ++report.lost;
            if (row.name.IsEmpty()) {
                const CString leaf = relative.Mid(relative.ReverseFind(L'/') + 1);
                row.name = leaf.IsEmpty() ? row.uid : leaf;
            }
            report.unavailable.push_back(std::move(row));
            continue;
        }
        if (change && !change->remove) ++report.fromArchive;
        else if (external) ++report.inExternal;
        else ++report.inTarget;
        auto base = found->second;
        base.replace_extension();
        auto icon = base, bitmap = base;
        if (!projected.Exists(icon += L".ico") && !projected.Exists(bitmap += L".bmp")) ++report.fallbackIcons;
        const auto physicalCard = ScriptCards::ExternalCardPath(DisplayPath(found->second), false);
        if (!physicalCard.IsEmpty() && projected.Exists(physicalCard.GetString())) continue;
        if (PathKey(operations.scripts) == PathKey(stock)) {
            auto bundled = fs::path(DeploymentContext::ExecutableDirectory()) / L"ScriptCards" / relative.GetString();
            if (projected.Exists(bundled.replace_extension(L".json"))) continue;
        }
        const auto bytes = projected.Bytes(found->second);
        ScriptCardBlock::Span span;
        if (bytes.empty() || ScriptCardBlock::Find(bytes.data(), bytes.size(), span) != ScriptCardBlock::Status::Present)
            ++report.missingCards;
    }
    return S_OK;
} catch (const _com_error& error) { return error.Error(); }
catch (const CAtlException& error) { return error.m_hr; }
catch (const fs::filesystem_error&) { return HRESULT_FROM_WIN32(ERROR_READ_FAULT); }
catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }

}
