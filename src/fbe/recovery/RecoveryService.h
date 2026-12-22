#pragma once

#include "RecoveryStore.h"
#include <memory>

namespace FB { class Doc; }

namespace FbeRecovery
{
struct RestoreCandidate
{
	CString snapshotPath;
	DocumentLocation archiveLocation;
	bool archiveBacked;
    RecoveryOwnership ownership;
};

enum class BackgroundResult { Idle, Pending, Saved, Failed, Discarded };

class RecoveryService
{
public:
	RecoveryService();
	~RecoveryService();
	bool Save(FB::Doc* document, bool documentChanged, bool sourceActive, bool sourceXmlInvalid,
		const char* sourceText, size_t sourceTextLength, const DocumentLocation& location);
	bool BeginBackground(FB::Doc& document, const DocumentLocation& location);
	BackgroundResult FinishBackground(bool applicable, const DocumentLocation& currentLocation, bool preparationApplicable = true);
	bool DeleteIfWritten();
    bool RetryPendingCleanup();
	bool GetRestoreCandidate(bool hasCommandLineArguments, RestoreCandidate& candidate) const;
	bool AcquireRestoreLease(const RestoreCandidate& candidate, CHandle& lease) const;
	void CompleteRestore(const RestoreCandidate& candidate);
	CString SnapshotPath() const;

private:
	struct BackgroundSave;
	bool CommitPreparedSnapshot(const CString& temporaryFile, const CString& destination,
		const DocumentLocation& location, const CString* preparedDigest = nullptr);
	bool FinishWrittenSnapshot();
	bool SaveSourceSnapshot(const CString& filename, const char* sourceText, size_t sourceTextLength, const DocumentLocation& location);
	RecoveryStore m_store;
	RecoveryOwnership m_ownership;
    bool m_cleanupPending = false;
	std::unique_ptr<BackgroundSave> m_background;
	GUID m_immediateRetryIdentity = GUID_NULL;
};
}
