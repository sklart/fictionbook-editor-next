#pragma once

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

struct Archive {
    std::wstring editorVersion;
    std::vector<Entry> files;
    unsigned backupComponents = 0;
    std::wstring originalScripts;
    unsigned restoreComponents = 0;
    bool removeMissing = false;
};

Component EntryComponent(const std::wstring& path);
HRESULT WriteArchive(const CString& destination, const Archive& profile, bool overwrite);
HRESULT ReadArchive(const CString& source, Archive& profile);

}
