#pragma once

#include "ProfileArchive.h"
#include <bitset>

class CSettings;

namespace FbeProfile {

using Selection = std::bitset<static_cast<size_t>(Component::Invalid)>;

enum class RestoreMode { Import, Overlay, Exact };

struct AssignmentReport {
    unsigned missingScripts = 0, missingIcons = 0, missingCards = 0;
};

Selection AvailableComponents(const Archive& profile);
void KeepComponents(Archive& profile, Selection selected);
HRESULT CaptureProfile(CSettings& settings, Archive& profile, Selection selected, bool backup = false);
HRESULT ReadFolderProfile(CSettings& settings, const CString& settingsXml, Archive& profile, CString& skipped);
HRESULT QueueProfile(Archive profile, CSettings& settings, CString& backup, RestoreMode mode = RestoreMode::Import);
HRESULT ApplyQueuedProfile(CSettings& settings);
size_t CountDestinationConflicts(const Archive& profile, const CString& currentScripts);
HRESULT CountFilesToRemove(const Archive& profile, CSettings& settings, unsigned& count);
HRESULT InspectAssignments(const Archive& profile, const CString& currentScripts, AssignmentReport& report,
    RestoreMode mode = RestoreMode::Import);

}
