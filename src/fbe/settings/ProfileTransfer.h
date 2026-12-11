#pragma once

#include "ProfileArchive.h"
#include <bitset>
#include <filesystem>
#include <memory>
#include <thread>

class CSettings;

namespace FbeProfile {

using Selection = std::bitset<static_cast<size_t>(Component::Invalid)>;

enum class RestoreMode { Import, Overlay, Exact };

struct RestorePlan {
    std::wstring record;
    std::vector<std::wstring> before;
    std::vector<std::filesystem::path> removals;
};

enum class UnavailableReason { Missing, Removed, InactiveArchive, Unresolved };

struct UnavailableScript {
    CString name, relativePath, uid;
    std::vector<CString> toolbars, hotkeys;
    UnavailableReason reason = UnavailableReason::Missing;
    bool inArchive = false;
    bool inTarget = false;
};

struct AssignmentReport {
    CString scriptsDirectory;
    unsigned conflicts = 0;
    unsigned fromArchive = 0, inTarget = 0, inExternal = 0, lost = 0;
    unsigned fallbackIcons = 0, missingCards = 0;
    std::vector<UnavailableScript> unavailable;
};

// Owns immutable import data while the preview worker is active. The archive
// is handed back only after the worker stops, before any restore planning.
class AssignmentPreview {
public:
    AssignmentPreview(Archive profile, CSettings& settings);
    ~AssignmentPreview();
    AssignmentPreview(const AssignmentPreview&) = delete;
    AssignmentPreview& operator=(const AssignmentPreview&) = delete;

    void Request(Selection selected, RestoreMode mode);
    bool Take(HRESULT& result, AssignmentReport& report);
    bool Pending() const;
    bool Running() const;
    Archive Finish();

private:
    struct State;
    std::shared_ptr<State> m_state;
    std::thread m_worker;
    void Stop();
};

Selection AvailableComponents(const Archive& profile);
void KeepComponents(Archive& profile, Selection selected);
HRESULT CaptureProfile(CSettings& settings, Archive& profile, Selection selected, bool backup = false);
HRESULT ReadFolderProfile(CSettings& settings, const CString& settingsXml, Archive& profile, CString& skipped);
HRESULT PrepareExactRestore(Archive& profile, CSettings& settings, RestorePlan& plan);
HRESULT QueueProfile(Archive profile, CSettings& settings, CString& backup,
    RestoreMode mode = RestoreMode::Import, const RestorePlan* approval = nullptr);
bool HasQueuedProfile();
HRESULT CancelQueuedProfile();
HRESULT ApplyQueuedProfile(CSettings& settings, RollbackReport& rollback);
HRESULT InspectAssignments(const Archive& profile, Selection selected, CSettings& settings, AssignmentReport& report,
    RestoreMode mode = RestoreMode::Import);

}
