#pragma once

#include "..\\document\\DocumentLocation.h"

namespace FbeRecovery
{
class RecoveryStore
{
public:
	CString SnapshotPath() const;
	CString ArchiveSidecarPath() const;
	bool HasSnapshot() const;
	void DeleteFiles() const;
	bool InvalidateArchiveLocation() const;
	bool ReplacePreparedSnapshot(const CString& temporaryFile, const CString& destination) const;
	static bool HashSnapshot(const CString& path, CString& result);
	bool WriteArchiveLocation(const DocumentLocation& location, const CString* preparedDigest = nullptr) const;
	bool ReadArchiveLocation(DocumentLocation& location) const;
};
}
