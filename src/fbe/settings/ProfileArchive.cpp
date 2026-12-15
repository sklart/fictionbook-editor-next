#include "stdafx.h"
#include "ProfileArchive.h"
#include "ProfileFiles.h"
#include "../scripts/ScriptBatchJson.h"
#include "../scripts/ScriptCardBlock.h"
#include "../scripts/ScriptJson.h"

#ifndef LIBARCHIVE_STATIC
#define LIBARCHIVE_STATIC
#endif
#include <archive.h>
#include <archive_entry.h>
#include <fcntl.h>
#include <io.h>
#include <memory>
#include <set>
#include <stdexcept>
#include <string_view>

namespace FbeProfile {
namespace {

constexpr size_t MaxFiles = 10000;
constexpr size_t MaxManifest = 4 * 1024 * 1024;
constexpr size_t MaxFile = 64 * 1024 * 1024;
constexpr size_t MaxTotal = 512 * 1024 * 1024;
constexpr auto InvalidArchive = HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
constexpr wchar_t ManifestPath[] = L"manifest.json";

// Libarchive borrows the descriptor. This duplicate shares the already checked
// file object, while the transaction keeps its own handle for rename and cleanup.
class ArchiveDescriptor {
    int m_fd;
public:
    ArchiveDescriptor(HANDLE file, int flags)
    {
        const auto process = ::GetCurrentProcess();
        HANDLE duplicate = nullptr;
        ProfileFiles::CheckWin32(::DuplicateHandle(process, file, process, &duplicate, 0, FALSE, DUPLICATE_SAME_ACCESS));
        m_fd = ::_open_osfhandle(reinterpret_cast<intptr_t>(duplicate), flags | _O_BINARY);
        if (m_fd < 0) {
            ::CloseHandle(duplicate);
            CheckError(HRESULT_FROM_WIN32(ERROR_OPEN_FAILED));
        }
    }
    ~ArchiveDescriptor() { ::_close(m_fd); }
    ArchiveDescriptor(const ArchiveDescriptor&) = delete;
    ArchiveDescriptor& operator=(const ArchiveDescriptor&) = delete;
    int get() const noexcept { return m_fd; }
};
constexpr std::wstring_view CardObjects = L"ScriptCards/_objects/";
constexpr std::wstring_view LegacyBindings = L"ScriptCardsForScripts/";

constexpr const wchar_t* ComponentNames[] = {
    L"general", L"appearance", L"toolbars", L"hotkeys", L"scripts", L"script-identity",
    L"dictionaries", L"search-history", L"recent-documents", L"plugins"
};
static_assert(_countof(ComponentNames) == static_cast<size_t>(Component::Invalid));

struct WindowsNameLess {
    bool operator()(const std::wstring& left, const std::wstring& right) const
    {
        return ::CompareStringOrdinal(left.c_str(), static_cast<int>(left.size()), right.c_str(),
            static_cast<int>(right.size()), TRUE) == CSTR_LESS_THAN;
    }
};

bool ReservedName(std::wstring_view part)
{
    const auto base = part.substr(0, part.find(L'.'));
    CString name(base.data(), static_cast<int>(base.size()));
    name.TrimRight(L" ");
    name.MakeUpper();
    if (name == L"CON" || name == L"PRN" || name == L"AUX" || name == L"NUL" ||
        name == L"CONIN$" || name == L"CONOUT$") return true;
    return name.GetLength() == 4 && (name.Left(3) == L"COM" || name.Left(3) == L"LPT") &&
        wcschr(L"0123456789\u00b9\u00b2\u00b3", name[3]);
}

bool SafePath(std::wstring_view path)
{
    if (path.empty() || path.size() >= MAX_PATH || path.back() == L'/') return false;
    for (const wchar_t ch : path)
        if (ch < 32 || wcschr(L"\\:\"<>|?*", ch)) return false;
    while (!path.empty()) {
        const auto slash = path.find(L'/');
        const auto part = path.substr(0, slash);
        if (part.empty() || part.back() == L'.' || part.back() == L' ' || ReservedName(part)) return false;
        if (slash == std::wstring_view::npos) break;
        path.remove_prefix(slash + 1);
    }
    return true;
}

bool Begins(std::wstring_view path, std::wstring_view prefix)
{
    return path.size() > prefix.size() && path.substr(0, prefix.size()) == prefix;
}

std::wstring Extension(const std::wstring& path)
{
    const auto dot = path.rfind(L'.');
    const auto slash = path.rfind(L'/');
    if (dot == std::wstring::npos || (slash != std::wstring::npos && dot < slash)) return {};
    CString extension(path.c_str() + dot); extension.MakeLower();
    return extension.GetString();
}

bool ScriptResource(const std::wstring& extension)
{
    static const std::set<std::wstring> allowed = {
        L".js", L".vbs", L".html", L".htm", L".xsl", L".css", L".ico", L".png",
        L".jpg", L".jpeg", L".gif", L".svg", L".bmp", L".webp", L".json", L".txt", L".xml"
    };
    return allowed.count(extension) != 0;
}

std::string Utf8(std::wstring_view value)
{
    if (value.empty()) return {};
    const int size = static_cast<int>(value.size());
    const int count = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), size, nullptr, 0, nullptr, nullptr);
    if (!count) CheckError(HRESULT_FROM_WIN32(::GetLastError()));
    std::string bytes(count, '\0');
    if (!::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), size, bytes.data(), count, nullptr, nullptr))
        CheckError(HRESULT_FROM_WIN32(::GetLastError()));
    return bytes;
}

CString JsonString(const std::wstring& value)
{
    return L"\"" + FbeScripts::JsonEscape(CString(value.c_str())) + L"\"";
}

std::wstring Hash(const Entry& file)
{
    const unsigned char empty = 0;
    const CString digest = ScriptCardBlock::Sha256Raw(file.bytes.empty() ? &empty : file.bytes.data(), file.bytes.size());
    if (digest.IsEmpty()) CheckError(E_FAIL);
    return digest.GetString();
}

std::set<Component> CheckFiles(const std::vector<Entry>& files)
{
    if (files.size() > MaxFiles) CheckError(InvalidArchive);
    std::set<std::wstring, WindowsNameLess> paths;
    std::set<Component> components;
    size_t total = 0;
    for (const auto& file : files) {
        const auto component = EntryComponent(file.path);
        if (component == Component::Invalid || !paths.insert(file.path).second ||
            file.bytes.size() > MaxFile || file.bytes.size() > MaxTotal - total) CheckError(InvalidArchive);
        components.insert(component);
        total += file.bytes.size();
    }
    // A file name may not also be the parent directory of another entry.
    for (const auto& path : paths)
        for (auto slash = path.find(L'/'); slash != std::wstring::npos; slash = path.find(L'/', slash + 1))
            if (paths.count(path.substr(0, slash))) CheckError(InvalidArchive);
    return components;
}

bool IsStoredCard(const std::wstring& path)
{
    return Begins(path, L"ScriptCards/") && EntryComponent(path) == Component::ScriptIdentity;
}

bool IsScriptPath(const std::wstring& path)
{
    return SafePath(path) && Extension(path) == L".js";
}

std::wstring ObjectPath(const Entry& card)
{
    return std::wstring(CardObjects) + Hash(card) + L".json";
}

struct PackedFile {
    std::wstring path;
    const Entry* input;
};

struct PackedFiles {
    std::vector<PackedFile> files;
    std::map<std::wstring, std::wstring> objectByStorage;
};

PackedFiles PackFiles(const Archive& profile)
{
    PackedFiles result;
    std::map<std::wstring, const Entry*> byHash;
    for (const auto& file : profile.files) {
        if (!profile.contentAddressedCards || !IsStoredCard(file.path)) {
            if (profile.contentAddressedCards && Begins(file.path, LegacyBindings)) CheckError(InvalidArchive);
            result.files.push_back({file.path, &file});
            continue;
        }
        const auto object = ObjectPath(file);
        const auto inserted = byHash.emplace(object, &file);
        if (!inserted.second && inserted.first->second->bytes != file.bytes) CheckError(InvalidArchive);
        result.objectByStorage.emplace(file.path, object);
    }
    for (const auto& [path, entry] : byHash) result.files.push_back({path, entry});
    return result;
}

void AppendCards(CString& json, const Archive& profile, const PackedFiles& packed)
{
    std::multimap<std::wstring, const CardBinding*> byStorage;
    std::set<std::wstring, WindowsNameLess> scripts;
    for (const auto& link : profile.cardBindings) {
        if (!packed.objectByStorage.count(link.storedPath) || !IsScriptPath(link.scriptPath) ||
            link.uid.size() > 128 || link.uid.find(L'\0') != std::wstring::npos ||
            !scripts.insert(link.scriptPath).second) CheckError(InvalidArchive);
        byStorage.emplace(link.storedPath, &link);
    }
    json += L",\"cards\":[";
    bool first = true;
    const auto append = [&](const std::wstring& stored, const std::wstring& object, const CardBinding* link) {
        if (!first) json += L',';
        first = false;
        json += L"{\"file\":" + JsonString(object) + L",\"storedPath\":" + JsonString(stored);
        if (link) {
            json += L",\"scriptPath\":" + JsonString(link->scriptPath);
            if (!link->uid.empty()) json += L",\"uid\":" + JsonString(link->uid);
        }
        json += L"}";
    };
    for (const auto& [stored, object] : packed.objectByStorage) {
        const auto links = byStorage.equal_range(stored);
        if (links.first == links.second) append(stored, object, nullptr);
        for (auto item = links.first; item != links.second; ++item) append(stored, object, item->second);
    }
    json += L"]";
}

std::string MakeManifest(const Archive& profile, const std::set<Component>& components, const PackedFiles& packed)
{
    CString json = profile.contentAddressedCards ? L"{\"formatVersion\":2" : L"{\"formatVersion\":1";
    json += L",\"fbeVersion\":" + JsonString(profile.editorVersion) + L",\"components\":[";
    bool first = true;
    for (const auto component : components) {
        if (!first) json += L',';
        first = false;
        json += JsonString(ComponentNames[static_cast<size_t>(component)]);
    }
    json += L"],\"files\":[";
    first = true;
    for (const auto& file : packed.files) {
        if (!first) json += L',';
        first = false;
        json += L"{\"path\":" + JsonString(file.path) + L",\"sha256\":" + JsonString(Hash(*file.input)) + L"}";
    }
    json += L"]";
    if (profile.contentAddressedCards) AppendCards(json, profile, packed);
    if (profile.backupComponents)
        json += L",\"backupComponents\":" + CString(std::to_wstring(profile.backupComponents).c_str()) +
            L",\"originalScripts\":" + JsonString(profile.originalScripts);
    if (profile.restoreComponents)
        json += L",\"restoreComponents\":" + CString(std::to_wstring(profile.restoreComponents).c_str()) +
            L",\"removeMissing\":" + (profile.removeMissing ? L"true" : L"false");
    json += L"}";
    auto encoded = Utf8(std::wstring_view(json.GetString(), json.GetLength()));
    if (encoded.size() > MaxManifest) CheckError(InvalidArchive);
    return encoded;
}

std::wstring ManifestText(const std::wstring& json)
{
    const auto value = FbeScripts::ReadJsonText(json);
    if (wcslen(value.GetString()) != static_cast<size_t>(value.GetLength())) CheckError(InvalidArchive);
    return value.GetString();
}

void UnpackCards(const std::wstring& json, Archive& profile)
{
    std::map<std::wstring, const Entry*> objects;
    std::vector<Entry> files;
    size_t total = 0;
    for (auto& file : profile.files) {
        if (Begins(file.path, LegacyBindings)) CheckError(InvalidArchive);
        if (IsStoredCard(file.path)) {
            if (file.path != ObjectPath(file) || !objects.emplace(file.path, &file).second) CheckError(InvalidArchive);
        } else {
            total += file.bytes.size();
            files.push_back(std::move(file));
        }
    }

    std::set<std::wstring, WindowsNameLess> scripts;
    std::set<std::wstring> usedObjects;
    std::map<std::wstring, const Entry*, WindowsNameLess> mapped;
    std::set<std::wstring, WindowsNameLess> orphans;
    const auto links = FbeScripts::ReadJsonArray(json);
    if (links.size() > MaxFiles) CheckError(InvalidArchive);
    for (const auto& item : links) {
        const auto ref = FbeScripts::ReadJsonObject(item);
        const bool bound = ref.count(L"scriptPath") != 0;
        const bool uid = ref.count(L"uid") != 0;
        if (ref.size() != 2u + (bound ? 1u : 0u) + (uid ? 1u : 0u) || (uid && !bound)) CheckError(InvalidArchive);
        const auto path = ManifestText(ref.at(L"storedPath"));
        const auto object = objects.find(ManifestText(ref.at(L"file")));
        if (!IsStoredCard(path) || object == objects.end()) CheckError(InvalidArchive);
        usedObjects.insert(object->first);
        const auto mapping = mapped.emplace(path, object->second);
        if (mapping.second) {
            if (object->second->bytes.size() > MaxTotal - total || files.size() >= MaxFiles) CheckError(InvalidArchive);
            total += object->second->bytes.size();
            files.push_back({path, object->second->bytes});
        } else if (mapping.first->second != object->second || mapping.first->first != path || orphans.count(path) || !bound) {
            CheckError(InvalidArchive);
        }
        if (bound) {
            auto script = ManifestText(ref.at(L"scriptPath"));
            auto identity = uid ? ManifestText(ref.at(L"uid")) : std::wstring();
            if (!IsScriptPath(script) || identity.size() > 128 || !scripts.insert(script).second) CheckError(InvalidArchive);
            profile.cardBindings.push_back({path, std::move(script), std::move(identity)});
        } else if (!orphans.insert(path).second) {
            CheckError(InvalidArchive);
        }
    }
    if (usedObjects.size() != objects.size()) CheckError(InvalidArchive);
    CheckFiles(files);
    profile.files = std::move(files);
}

void VerifyManifest(const Entry& manifest, Archive& profile, const std::set<Component>& components)
{
    const int length = static_cast<int>(manifest.bytes.size());
    const char* bytes = reinterpret_cast<const char*>(manifest.bytes.data());
    const int count = ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes, length, nullptr, 0);
    if (!count) CheckError(InvalidArchive);
    std::wstring text(count, L'\0');
    if (!::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes, length, text.data(), count))
        CheckError(InvalidArchive);
    using namespace FbeScripts;
    const CComBSTR input(count, text.data());
    const auto data = ReadJsonObject(BatchJson(input, 8, MaxManifest));
    const bool backup = data.count(L"backupComponents") != 0;
    const bool restoring = data.count(L"restoreComponents") != 0;
    const auto& versionNumber = data.at(L"formatVersion");
    profile.contentAddressedCards = versionNumber == L"2";
    if ((versionNumber != L"1" && !profile.contentAddressedCards) ||
        data.size() != 4u + (backup ? 2u : 0u) + (restoring ? 2u : 0u) + (profile.contentAddressedCards ? 1u : 0u))
        CheckError(InvalidArchive);
    const auto mask = [&](const wchar_t* key) {
        const auto& value = data.at(key);
        const int parsed = _wtoi(value.c_str());
        if (parsed < 1 || parsed >= (1 << static_cast<unsigned>(Component::Invalid)) ||
            value != std::to_wstring(parsed)) CheckError(InvalidArchive);
        return static_cast<unsigned>(parsed);
    };
    if (backup) {
        profile.backupComponents = mask(L"backupComponents");
        for (const auto component : components)
            if (!(profile.backupComponents & (1u << static_cast<unsigned>(component)))) CheckError(InvalidArchive);
        const auto path = ReadJsonText(data.at(L"originalScripts"));
        if (path.GetLength() >= MAX_PATH || wcslen(path.GetString()) != static_cast<size_t>(path.GetLength()))
            CheckError(InvalidArchive);
        profile.originalScripts = path.GetString();
    }
    if (restoring) {
        profile.restoreComponents = mask(L"restoreComponents");
        const auto& remove = data.at(L"removeMissing");
        if ((backup && (profile.restoreComponents & ~profile.backupComponents)) ||
            (remove != L"true" && remove != L"false") || (remove == L"true" && !backup)) CheckError(InvalidArchive);
        profile.removeMissing = remove == L"true";
    }
    const CString version = ReadJsonText(data.at(L"fbeVersion"));
    if (version.IsEmpty() || version.GetLength() > 64) CheckError(InvalidArchive);

    std::set<std::wstring> expectedComponents;
    for (const auto component : components)
        expectedComponents.emplace(ComponentNames[static_cast<size_t>(component)]);
    for (const auto& item : ReadJsonArray(data.at(L"components")))
        if (!expectedComponents.erase(ReadJsonText(item).GetString())) CheckError(InvalidArchive);
    if (!expectedComponents.empty()) CheckError(InvalidArchive);

    std::map<std::wstring, const Entry*> available;
    for (const auto& file : profile.files) available.emplace(file.path, &file);
    for (const auto& item : ReadJsonArray(data.at(L"files"))) {
        const auto metadata = ReadJsonObject(item);
        if (metadata.size() != 2) CheckError(InvalidArchive);
        const auto file = available.find(ReadJsonText(metadata.at(L"path")).GetString());
        if (file == available.end() || Hash(*file->second) != ReadJsonText(metadata.at(L"sha256")).GetString())
            CheckError(InvalidArchive);
        available.erase(file);
    }
    if (!available.empty()) CheckError(InvalidArchive);
    if (profile.contentAddressedCards) UnpackCards(data.at(L"cards"), profile);
    profile.editorVersion = version.GetString();
}

void AddEntry(archive* writer, const std::wstring& path, const void* bytes, size_t size)
{
    const auto name = Utf8(path);
    std::unique_ptr<archive_entry, decltype(&archive_entry_free)> entry(archive_entry_new(), archive_entry_free);
    if (!entry) CheckError(E_OUTOFMEMORY);
    archive_entry_set_pathname_utf8(entry.get(), name.c_str());
    archive_entry_set_filetype(entry.get(), AE_IFREG);
    archive_entry_set_perm(entry.get(), 0600);
    archive_entry_set_size(entry.get(), static_cast<la_int64_t>(size));
    if (archive_write_header(writer, entry.get()) != ARCHIVE_OK) CheckError(E_FAIL);
    const auto* remaining = static_cast<const unsigned char*>(bytes);
    while (size) {
        const auto written = archive_write_data(writer, remaining, size);
        if (written <= 0 || static_cast<size_t>(written) > size) CheckError(E_FAIL);
        remaining += written;
        size -= static_cast<size_t>(written);
    }
    if (archive_write_finish_entry(writer) != ARCHIVE_OK) CheckError(E_FAIL);
}

Entry ReadEntry(archive* reader, archive_entry* header, size_t limit)
{
    const auto size = archive_entry_size(header);
    const auto* name = archive_entry_pathname_w(header);
    if (!name || size < 0 || static_cast<unsigned long long>(size) > limit ||
        archive_entry_filetype(header) != AE_IFREG || archive_entry_symlink(header) || archive_entry_hardlink(header) ||
        archive_entry_is_encrypted(header) != 0) CheckError(InvalidArchive);
    Entry entry{ name, std::vector<unsigned char>(static_cast<size_t>(size)) };
    size_t filled = 0;
    while (filled < entry.bytes.size()) {
        const auto got = archive_read_data(reader, entry.bytes.data() + filled, entry.bytes.size() - filled);
        if (got <= 0) CheckError(InvalidArchive);
        filled += static_cast<size_t>(got);
    }
    // A further read also makes libarchive verify the entry CRC.
    unsigned char extra = 0;
    if (archive_read_data(reader, &extra, 1) != 0) CheckError(InvalidArchive);
    return entry;
}

}

Component EntryComponent(const std::wstring& path)
{
    if (!SafePath(path)) return Component::Invalid;
    if (path == L"Settings/General.xml") return Component::General;
    if (path == L"Settings/Appearance.xml") return Component::Appearance;
    if (path == L"Settings/Toolbars.xml") return Component::Toolbars;
    if (path == L"Settings/ToolbarPreferences.xml") return Component::Toolbars;
    if (path == L"Settings/Hotkeys.xml") return Component::Hotkeys;
    if (path == L"Settings/ScriptRegistry.xml" || path == L"Settings/ScriptSettings.xml")
        return Component::ScriptIdentity;
    if (path == L"Settings/ScriptPreferences.xml") return Component::ScriptIdentity;
    if (path == L"Settings/Words.xml" || path == L"Settings/DictionaryPreferences.xml" ||
        path == L"Settings/ProfileCustom.dic") return Component::Dictionaries;
    if (path == L"Settings/SearchHistory.dat" || path == L"Settings/ReplaceHistory.dat" ||
        path == L"Settings/SearchTemplates.xml") return Component::SearchHistory;
    if (path == L"Settings/MRU.xml" || path == L"Settings/ArchiveMRU.txt" ||
        path == L"Settings/MRUOrder.txt") return Component::RecentDocuments;
    const auto extension = Extension(path);
    if ((Begins(path, L"Themes/") || Begins(path, L"InterfaceThemes/")) &&
        (extension == L".xml" || extension == L".json" || extension == L".fbetheme"))
        return Component::Appearance;
    if (Begins(path, L"Backgrounds/") && ScriptResource(extension) && extension != L".js" && extension != L".vbs")
        return Component::Appearance;
    if ((Begins(path, L"Scripts/") || Begins(path, L"HTML/")) && ScriptResource(extension))
        return Component::Scripts;
    if (Begins(path, L"ScriptCards/") && extension == L".json") return Component::ScriptIdentity;
    constexpr std::wstring_view externalCards = L"ScriptCards/_external/";
    if (Begins(path, externalCards) && path.size() == externalCards.size() + 64 + 18 &&
        path.substr(path.size() - 18) == L".json.fbe-external" &&
        path.find_first_not_of(L"0123456789abcdef", externalCards.size()) == externalCards.size() + 64)
        return Component::ScriptIdentity;
    if (Begins(path, L"ScriptCardsForScripts/") && extension == L".json" &&
        Extension(path.substr(0, path.size() - 5)) == L".js") return Component::ScriptIdentity;
    if (Begins(path, L"Dictionaries/") && (extension == L".dic" || extension == L".aff"))
        return Component::Dictionaries;
    if (Begins(path, L"Plugins/") && extension == L".json" && path.find(L'/', 8) == std::wstring::npos)
        return Component::Plugins;
    return Component::Invalid;
}

HRESULT WriteArchive(const CString& destination, const Archive& profile, bool overwrite, RollbackReport* rollback)
try {
    if (rollback) rollback->clear();
    if (profile.editorVersion.empty() || profile.editorVersion.size() > 64 ||
        profile.editorVersion.find(L'\0') != std::wstring::npos) return E_INVALIDARG;
    const auto components = CheckFiles(profile.files);
    if (components.empty() && !profile.backupComponents) return InvalidArchive;
    const auto packed = PackFiles(profile);
    const auto manifest = MakeManifest(profile, components, packed);
    ProfileFiles::Transaction files;
    const HANDLE temporary = files.Stage(destination.GetString(), !overwrite, ProfileFiles::DirectoryMode::Existing);
    const ArchiveDescriptor output(temporary, _O_WRONLY);
    std::unique_ptr<archive, decltype(&archive_write_free)> writer(archive_write_new(), archive_write_free);
    if (!writer) return E_OUTOFMEMORY;
    if (archive_write_set_format_zip(writer.get()) != ARCHIVE_OK ||
        archive_write_set_options(writer.get(), "hdrcharset=UTF-8") != ARCHIVE_OK ||
        archive_write_open_fd(writer.get(), output.get()) != ARCHIVE_OK) return E_FAIL;
    AddEntry(writer.get(), ManifestPath, manifest.data(), manifest.size());
    for (const auto& file : packed.files)
        AddEntry(writer.get(), file.path, file.input->bytes.data(), file.input->bytes.size());
    if (archive_write_close(writer.get()) != ARCHIVE_OK) return E_FAIL;
    ProfileFiles::CheckWin32(::FlushFileBuffers(temporary));
    ProfileFiles::LogIncompleteCleanup(files.Commit({}, rollback));
    return S_OK;
} catch (const _com_error& error) { return error.Error(); }
catch (const CAtlException& error) { return error.m_hr; }
catch (const std::filesystem::filesystem_error&) { return HRESULT_FROM_WIN32(ERROR_WRITE_FAULT); }
catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }

HRESULT ReadArchive(const CString& source, Archive& profile)
try {
    const auto file = ProfileFiles::Find(source.GetString(), GENERIC_READ, FILE_SHARE_READ);
    if (!file) return InvalidArchive;
    const ArchiveDescriptor input(file.get(), _O_RDONLY);
    std::unique_ptr<archive, decltype(&archive_read_free)> reader(archive_read_new(), archive_read_free);
    if (!reader) return E_OUTOFMEMORY;
    if (archive_read_support_filter_none(reader.get()) != ARCHIVE_OK ||
        archive_read_support_format_zip(reader.get()) != ARCHIVE_OK ||
        archive_read_open_fd(reader.get(), input.get(), 10240) != ARCHIVE_OK) return InvalidArchive;
    Archive candidate;
    Entry manifest;
    size_t total = 0;
    for (;;) {
        archive_entry* header = nullptr;
        const int next = archive_read_next_header(reader.get(), &header);
        if (next == ARCHIVE_EOF) break;
        if (next != ARCHIVE_OK) return InvalidArchive;
        const auto* name = archive_entry_pathname_w(header);
        if (!name) return InvalidArchive;
        if (std::wstring_view(name) == ManifestPath) {
            if (!manifest.path.empty()) return InvalidArchive;
            manifest = ReadEntry(reader.get(), header, MaxManifest);
        } else {
            if (EntryComponent(name) == Component::Invalid || candidate.files.size() >= MaxFiles) return InvalidArchive;
            auto entry = ReadEntry(reader.get(), header, (std::min)(MaxFile, MaxTotal - total));
            total += entry.bytes.size();
            candidate.files.push_back(std::move(entry));
        }
    }
    if (manifest.bytes.empty() || archive_read_close(reader.get()) != ARCHIVE_OK) return InvalidArchive;
    const auto components = CheckFiles(candidate.files);
    VerifyManifest(manifest, candidate, components);
    if (components.empty() && !candidate.backupComponents) return InvalidArchive;
    profile = std::move(candidate);
    return S_OK;
} catch (const _com_error&) { return InvalidArchive; }
catch (const std::out_of_range&) { return InvalidArchive; }
catch (const std::filesystem::filesystem_error&) { return InvalidArchive; }
catch (const CAtlException& error) { return error.m_hr; }
catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }

}
