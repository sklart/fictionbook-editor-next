#pragma once

#include "RecoveryService.h"

class DocumentSession;
namespace FB { class Doc; }

namespace FbeRecovery
{
struct SnapshotRequest
{
	bool documentChanged = false;
	bool sourceActive = false;
	bool sourceXmlInvalid = false;
	const char* sourceText = NULL;
	size_t sourceTextLength = 0;
	DocumentLocation location;
};

class RecoveryController
{
public:
	bool Save(FB::Doc& document, const SnapshotRequest& request);
	bool BeginBackground(FB::Doc& document, const DocumentLocation& location);
	BackgroundResult FinishBackground(bool applicable, const DocumentLocation& currentLocation, bool preparationApplicable = true);
	bool DeleteIfWritten();
    bool RetryPendingCleanup();
	bool GetRestoreCandidate(bool hasCommandLineArguments, RestoreCandidate& candidate) const;
	bool AcquireRestoreLease(const RestoreCandidate& candidate, CHandle& lease) const;
	void CommitRestoredIdentity(FB::Doc& document, DocumentSession& session, const RestoreCandidate& candidate);
	void CompleteRestore(const RestoreCandidate& candidate);
	CString SnapshotPath() const;

private:
	RecoveryService m_service;
};
}
