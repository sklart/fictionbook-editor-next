#pragma once

#include <atlbase.h>
#include <memory>
#include "..\\document\\DocumentLocation.h"

namespace FbeRecovery
{
// In-memory identity of a snapshot and its metadata. Operations on a claimed
// slot compare both stamps under the transaction lock before changing files.
struct RecoveryFileStamp
{
    bool present = false;
    BY_HANDLE_FILE_INFORMATION information = {};
    // Pin the prepared file object until a pathname stamp can be verified.
    std::shared_ptr<CHandle> retainedFile;
};

struct RecoveryOwnership
{
    bool valid = false;
    RecoveryFileStamp snapshot;
    RecoveryFileStamp sidecar;
};

enum class RecoveryCleanupResult { Complete, AlreadyAbsent, Busy, Failed, Foreign };
enum class RecoveryCandidateResult { Ready, Missing, Unavailable };

class RecoveryStore
{
public:
	CString SnapshotPath() const;
	CString ArchiveSidecarPath() const;
	bool HasSnapshot() const;
	RecoveryCleanupResult DeleteFiles(RecoveryOwnership* ownership = nullptr) const;
    RecoveryCandidateResult ReadRestoreCandidate(RecoveryOwnership& ownership, DocumentLocation& location, bool& archiveBacked) const;
    bool ConfirmOwnership(const RecoveryOwnership& ownership) const;
    bool AcquireRestoreLease(const RecoveryOwnership& ownership, CHandle& lease) const;
	bool InvalidateArchiveLocation() const;
	bool ReplacePreparedSnapshot(const CString& temporaryFile, const CString& destination,
        RecoveryOwnership* ownership = nullptr) const;
	bool ReplacePreparedArchiveSnapshot(const CString& temporaryFile, const CString& destination,
		const DocumentLocation& location, const CString* preparedDigest, bool& published,
        RecoveryOwnership* ownership = nullptr) const;
	bool RecoverInterruptedArchiveCommit() const;
	static bool HashSnapshot(const CString& path, CString& result);
	bool WriteArchiveLocation(const DocumentLocation& location, const CString* preparedDigest = nullptr) const;
	bool ReadArchiveLocation(DocumentLocation& location) const;

private:
    enum class OwnershipMatch { Match, Foreign, Unavailable };
    bool CaptureOwnership(RecoveryOwnership& ownership) const;
    OwnershipMatch MatchOwnership(const RecoveryOwnership& ownership, bool allowMissing = false) const;
    bool PrepareCommitLocked(RecoveryOwnership* ownership) const;
    bool RefreshOwnership(RecoveryOwnership& ownership) const;
    bool ReplacePreparedArchiveSnapshotLocked(const CString& temporaryFile, const CString& destination,
        const DocumentLocation& location, const CString* preparedDigest, bool& published,
        RecoveryOwnership* publicationIdentity) const;
    bool ReplacePreparedPairLocked(const CString& temporaryFile, const CString& destination,
        const CString& sidecarTemp, bool ordinary, bool& published, RecoveryOwnership* publicationIdentity) const;
	bool ReplacePreparedSnapshotLocked(const CString& temporaryFile, const CString& destination,
        RecoveryOwnership* publicationIdentity) const;
	bool RecoverInterruptedArchiveCommitLocked() const;
};
}
