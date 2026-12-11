#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace FbeProfile {

enum class Component {
    General, Appearance, Toolbars, Hotkeys, Scripts, ScriptIdentity,
    Dictionaries, SearchHistory, RecentDocuments, Plugins, Invalid
};

struct Entry {
    std::wstring path;
    std::vector<unsigned char> bytes;
};

struct CardBinding {
    std::wstring storedPath;
    std::wstring scriptPath;
    std::wstring uid;
};

struct Archive {
    std::wstring editorVersion;
    std::vector<Entry> files;
    unsigned backupComponents = 0;
    std::wstring originalScripts;
    unsigned restoreComponents = 0;
    bool removeMissing = false;
    bool contentAddressedCards = false;
    std::vector<CardBinding> cardBindings;
};

Component EntryComponent(const std::wstring& path);
struct RollbackIssue {
    std::filesystem::path destination;
    std::filesystem::path backup;
};
using RollbackReport = std::vector<RollbackIssue>;

HRESULT WriteArchive(const CString& destination, const Archive& profile, bool overwrite, RollbackReport* rollback = nullptr);
HRESULT ReadArchive(const CString& source, Archive& profile);

}
