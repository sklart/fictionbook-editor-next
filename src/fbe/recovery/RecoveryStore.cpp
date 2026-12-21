#include "stdafx.h"
#include "RecoveryStore.h"
#include "../utils/UnsignedDecimal.h"
#include "..\\..\\common\\DeploymentContext.h"
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")

namespace {
bool TestFailure(const wchar_t* point)
{
	wchar_t mode[4] = {}, fault[40] = {};
	if (::GetEnvironmentVariableW(L"FBE_NEXT_TEST_MODE", mode, _countof(mode)) != 1 || mode[0] != L'1' ||
		!::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_FAILURE", fault, _countof(fault)) || wcscmp(fault, point) != 0) return false;
	::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_FAILURE", nullptr);
	return true;
}
// A second FBE process must not recover an archive transaction that is
// still active. The OS releases this exclusive handle on process exit.
class RecoveryCommitLock
{
public:
    explicit RecoveryCommitLock(const CString& destination)
        : m_file(::CreateFileW(destination + L".transaction.lock", GENERIC_WRITE | DELETE, 0, nullptr,
              OPEN_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr)) {}
    ~RecoveryCommitLock() { if (m_file != INVALID_HANDLE_VALUE) ::CloseHandle(m_file); }
    explicit operator bool() const { return m_file != INVALID_HANDLE_VALUE; }
    RecoveryCommitLock(const RecoveryCommitLock&) = delete;
    RecoveryCommitLock& operator=(const RecoveryCommitLock&) = delete;
private:
    HANDLE m_file;
};

bool Missing(DWORD error)
{
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

bool ProbeFile(const CString& path, bool& exists)
{
    const DWORD attributes = ::GetFileAttributesW(path);
    exists = attributes != INVALID_FILE_ATTRIBUTES;
    return exists ? (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0 : Missing(::GetLastError());
}

bool DeleteIfPresent(const CString& path)
{
    return ::DeleteFileW(path) != FALSE || Missing(::GetLastError());
}

// Recovery snapshots are immutable once flushed. A same-volume hard link
// retains the former bytes without doubling a large FB2 on NTFS; FAT and
// other filesystems without hard links use a private flushed copy instead.
bool MakeDurableSnapshotCopy(const CString& source, const CString& destination)
{
    if (::CreateHardLinkW(destination, source, nullptr)) return true;
    if (!::CopyFileW(source, destination, TRUE)) return false;
    HANDLE file = ::CreateFileW(destination, GENERIC_WRITE, FILE_SHARE_READ, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    const bool flushed = file != INVALID_HANDLE_VALUE && ::FlushFileBuffers(file) != FALSE;
    if (file != INVALID_HANDLE_VALUE) ::CloseHandle(file);
    if (!flushed) ::DeleteFileW(destination);
    return flushed;
}

bool PrepareArchiveLocation(const DocumentLocation& location, const CString& digest, const CString& temporary)
{
    if (digest.GetLength() != 64 || TestFailure(L"sidecar-create")) return false;
    CString text;
    text.Format(L"3\r\n%u\r\n%u\r\n%u\r\n%I64u\r\n%I64u\r\n%s\r\n%s\r\n%s\r\n", static_cast<unsigned int>(location.containerKind), location.entryOccurrence,
        static_cast<unsigned int>(location.documentType), location.containerLastWriteTime, location.containerFileSize,
        static_cast<LPCWSTR>(location.storagePath), static_cast<LPCWSTR>(location.entryPath), static_cast<LPCWSTR>(digest));
    HANDLE file = ::CreateFileW(temporary, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    bool ok = !TestFailure(L"sidecar-write") && ::WriteFile(file, text.GetString(), text.GetLength() * sizeof(wchar_t), &written, nullptr) &&
        written == static_cast<DWORD>(text.GetLength() * sizeof(wchar_t));
    if (ok && (TestFailure(L"sidecar-flush") || !::FlushFileBuffers(file))) ok = false;
    ::CloseHandle(file);
    if (!ok) ::DeleteFileW(temporary);
    return ok;
}
}

namespace FbeRecovery
{
bool RecoveryStore::HashSnapshot(const CString& path, CString& result)
{
	result.Empty();
	HANDLE file = ::CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_HANDLE_VALUE) return false;
	BCRYPT_ALG_HANDLE algorithm = NULL; BCRYPT_HASH_HANDLE hash = NULL;
	bool ok = BCRYPT_SUCCESS(::BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, NULL, 0)) &&
		BCRYPT_SUCCESS(::BCryptCreateHash(algorithm, &hash, NULL, 0, NULL, 0, 0));
	BYTE buffer[65536], digest[32]; DWORD count = 0;
	while (ok) {
		if (!::ReadFile(file, buffer, sizeof(buffer), &count, NULL)) { ok = false; break; }
		if (!count) break;
		ok = BCRYPT_SUCCESS(::BCryptHashData(hash, buffer, count, 0));
	}
	if (ok) ok = BCRYPT_SUCCESS(::BCryptFinishHash(hash, digest, sizeof(digest), 0));
	if (hash) ::BCryptDestroyHash(hash);
	if (algorithm) ::BCryptCloseAlgorithmProvider(algorithm, 0);
	::CloseHandle(file);
	if (!ok) return false;
	const wchar_t* hex = L"0123456789abcdef";
	for (BYTE value : digest) { result.AppendChar(hex[value >> 4]); result.AppendChar(hex[value & 15]); }
	return true;
}
CString RecoveryStore::SnapshotPath() const
{
	CString directory(DeploymentContext::RecoveryDirectory().c_str());
	::CreateDirectory(directory, NULL);
	return directory + L"Recovery.fb2";
}

CString RecoveryStore::ArchiveSidecarPath() const
{
	return CString(DeploymentContext::RecoveryDirectory().c_str()) + L"Recovery.archive.txt";
}

bool RecoveryStore::HasSnapshot() const
{
	const DWORD attributes = ::GetFileAttributes(SnapshotPath());
	return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

void RecoveryStore::DeleteFiles() const
{
    const RecoveryCommitLock lock(SnapshotPath());
    // Never discard an unresolved rollback's backup files on close/save.
    if (!lock || !RecoverInterruptedArchiveCommitLocked()) return;
	::DeleteFile(SnapshotPath());
	::DeleteFile(ArchiveSidecarPath());
	::DeleteFileW(SnapshotPath() + L".previous");
	::DeleteFileW(ArchiveSidecarPath() + L".previous");
	::DeleteFileW(SnapshotPath() + L".previous.restore.tmp");
}

bool RecoveryStore::InvalidateArchiveLocation() const
{
    const RecoveryCommitLock lock(SnapshotPath());
    if (!lock) return false;
	if (::DeleteFileW(ArchiveSidecarPath())) return true;
	const DWORD error = ::GetLastError();
	return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

bool RecoveryStore::ReplacePreparedSnapshot(const CString& temporaryFile, const CString& destination) const
{
    const RecoveryCommitLock lock(destination);
    if (!lock || !RecoverInterruptedArchiveCommitLocked()) return false;
    return ReplacePreparedSnapshotLocked(temporaryFile, destination);
}

bool RecoveryStore::ReplacePreparedSnapshotLocked(const CString& temporaryFile, const CString& destination) const
{
	const CString sidecar = ArchiveSidecarPath();
	const CString priorIdentity = temporaryFile + L".location";
	const bool hadIdentity = ::MoveFileExW(sidecar, priorIdentity, MOVEFILE_WRITE_THROUGH) != FALSE;
	if (!hadIdentity) {
		const DWORD error = ::GetLastError();
		if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND) return false;
	}
	if (!::MoveFileExW(temporaryFile, destination, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
		if (hadIdentity) ::MoveFileExW(priorIdentity, sidecar, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
		return false;
	}
	if (hadIdentity) ::DeleteFileW(priorIdentity);
	return true;
}

bool RecoveryStore::WriteArchiveLocation(const DocumentLocation& location, const CString* preparedDigest) const
{
    // Low-level metadata helper retained for native contract tests. Actual
    // recovery commits use ReplacePreparedArchiveSnapshot, which backs up
    // the preceding pair before publishing any replacement.
    const RecoveryCommitLock lock(SnapshotPath());
    if (!lock) return false;
    CString computedDigest;
    if (!preparedDigest && !HashSnapshot(SnapshotPath(), computedDigest)) return false;
    const CString& digest = preparedDigest ? *preparedDigest : computedDigest;
    const CString path = ArchiveSidecarPath(), temporary = path + L".tmp";
    if (!PrepareArchiveLocation(location, digest, temporary)) return false;
    if (!TestFailure(L"sidecar-rename") && ::MoveFileExW(temporary, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    ::DeleteFileW(temporary);
    return false;
}

bool RecoveryStore::ReplacePreparedArchiveSnapshot(const CString& temporaryFile, const CString& destination,
    const DocumentLocation& location, const CString* preparedDigest, bool& published) const
{
    published = false;
    const RecoveryCommitLock lock(destination);
    if (!lock || !RecoverInterruptedArchiveCommitLocked()) return false;
    bool prior = false;
    if (!ProbeFile(destination, prior)) return false;
    const CString sidecar = ArchiveSidecarPath(), sidecarTemp = sidecar + L".tmp";
    const CString previousSnapshot = destination + L".previous", previousSidecar = sidecar + L".previous";
    CString digest;
    const bool haveDigest = preparedDigest ? preparedDigest->GetLength() == 64 : HashSnapshot(temporaryFile, digest);
    const bool prepared = haveDigest && PrepareArchiveLocation(location, preparedDigest ? *preparedDigest : digest, sidecarTemp);
    // With no preceding recovery the well-formed new FB2 is still useful as
    // a standalone recovery if writing its archive identity fails.
    if (!prior) {
        published = ReplacePreparedSnapshotLocked(temporaryFile, destination);
        if (published && prepared && !TestFailure(L"after-snapshot") && !TestFailure(L"sidecar-rename") &&
            ::MoveFileExW(sidecarTemp, sidecar, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
        if (prepared) ::DeleteFileW(sidecarTemp);
        return false;
    }
    if (!prepared) return false; // Previous pair remains untouched.

    const CString backupStage = temporaryFile + L".previous";
    if (!MakeDurableSnapshotCopy(destination, backupStage) ||
        !::MoveFileExW(backupStage, previousSnapshot, MOVEFILE_WRITE_THROUGH)) {
        ::DeleteFileW(backupStage);
        ::DeleteFileW(sidecarTemp);
        return false;
    }
    const bool previousIdentity = ::MoveFileExW(sidecar, previousSidecar, MOVEFILE_WRITE_THROUGH) != FALSE;
    if (!previousIdentity && !Missing(::GetLastError())) {
        // Destination and identity are still unchanged, including a locked
        // sidecar. Discard only the redundant backup and uncommitted metadata.
        ::DeleteFileW(previousSnapshot);
        ::DeleteFileW(sidecarTemp);
        return false;
    }
    if (!::MoveFileExW(temporaryFile, destination, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        // Failed atomically: the preceding FB2 is still at destination. A
        // locked snapshot must not prevent restoring its identity.
        if (!previousIdentity || ::MoveFileExW(previousSidecar, sidecar, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            ::DeleteFileW(previousSnapshot);
        ::DeleteFileW(sidecarTemp);
        return false;
    }
    published = true;
    if (!TestFailure(L"after-snapshot") && !TestFailure(L"sidecar-rename") &&
        ::MoveFileExW(sidecarTemp, sidecar, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        // Remove the backup identity first; interrupted cleanup remains
        // recognizable by the backup FB2 and a valid current pair.
        if (DeleteIfPresent(previousSidecar)) DeleteIfPresent(previousSnapshot);
        return true;
    }
    ::DeleteFileW(sidecarTemp);
    // If rollback itself cannot complete, retain both backup files for the
    // next launch; the current FB2 is still usable independently of identity.
    if (RecoverInterruptedArchiveCommitLocked()) published = false;
    return false;
}
static bool ReadArchiveLocationFrom(const CString& path, const CString& snapshot, DocumentLocation& location)
{
	location = DocumentLocation();
	HANDLE file = ::CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_HANDLE_VALUE) return false;
	const DWORD length = ::GetFileSize(file, NULL);
	if (length == INVALID_FILE_SIZE || length > 16 * 1024 || (length % sizeof(wchar_t)) != 0) { ::CloseHandle(file); return false; }
	std::vector<wchar_t> text(length / sizeof(wchar_t) + 1, 0); DWORD read = 0;
	const BOOL ok = ::ReadFile(file, &text[0], length, &read, NULL); ::CloseHandle(file);
	if (!ok || read != length) return false;
	std::vector<CString> fields; int position = 0;
	while (position >= 0) { CString field = CString(&text[0]).Tokenize(L"\n", position); field.TrimRight(L"\r"); fields.push_back(field); }
	while (!fields.empty() && fields.back().IsEmpty()) fields.pop_back();
	if (fields.size() != 9 || fields[0] != L"3") return false;
	CString digest;
	if (fields[8].GetLength() != 64 || !RecoveryStore::HashSnapshot(snapshot, digest) || fields[8] != digest) return false;
	unsigned int kind = 0, occurrence = 0, type = 0;
	unsigned __int64 lastWriteTime = 0, fileSize = 0;
	if (!FbeNumbers::ParseUnsignedDecimal(fields[1], kind) || !FbeNumbers::ParseUnsignedDecimal(fields[2], occurrence) ||
		!FbeNumbers::ParseUnsignedDecimal(fields[3], type) || !FbeNumbers::ParseUnsignedDecimal(fields[4], lastWriteTime) ||
		!FbeNumbers::ParseUnsignedDecimal(fields[5], fileSize)) return false;
	if (kind != static_cast<unsigned int>(DocumentContainerKind::Zip) && kind != static_cast<unsigned int>(DocumentContainerKind::Rar)) return false;
	if (type > static_cast<unsigned int>(FictionBookFileType::Fbd) || fields[6].IsEmpty() || fields[7].IsEmpty()) return false;
	location.containerKind = static_cast<DocumentContainerKind>(kind); location.entryOccurrence = occurrence;
	location.documentType = static_cast<FictionBookFileType>(type); location.containerLastWriteTime = lastWriteTime; location.containerFileSize = fileSize;
	location.storagePath = fields[6]; location.entryPath = fields[7];
	return location.documentType != FictionBookFileType::Unknown;
}

bool RecoveryStore::ReadArchiveLocation(DocumentLocation& location) const
{
    return ReadArchiveLocationFrom(ArchiveSidecarPath(), SnapshotPath(), location);
}

bool RecoveryStore::RecoverInterruptedArchiveCommit() const
{
    const CString destination = SnapshotPath();
    const RecoveryCommitLock lock(destination);
    return lock && RecoverInterruptedArchiveCommitLocked();
}

bool RecoveryStore::RecoverInterruptedArchiveCommitLocked() const
{
    const CString destination = SnapshotPath(), sidecar = ArchiveSidecarPath();
    const CString previousSnapshot = destination + L".previous", previousSidecar = sidecar + L".previous";
    bool snapshotBackup = false, identityBackup = false;
    if (!ProbeFile(previousSnapshot, snapshotBackup) || !ProbeFile(previousSidecar, identityBackup)) return false;
    if (!snapshotBackup && !identityBackup) return true;
    DocumentLocation identity;
    if (ReadArchiveLocationFrom(sidecar, destination, identity)) {
        // Either the preceding pair was never replaced, or the new pair was
        // committed before interruption. Both are digest-verified.
        return DeleteIfPresent(previousSidecar) && DeleteIfPresent(previousSnapshot);
    }
    if (!snapshotBackup) {
        // An orphaned previous identity may only be restored when its digest
        // validates the FB2 actually present, never by location alone.
        return ReadArchiveLocationFrom(previousSidecar, destination, identity) &&
            ::MoveFileExW(previousSidecar, sidecar, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
    }
    CString previousDigest, currentDigest;
    const bool alreadyRestored = HashSnapshot(previousSnapshot, previousDigest) && HashSnapshot(destination, currentDigest) &&
        previousDigest == currentDigest;
    if (!alreadyRestored) {
        const CString restore = previousSnapshot + L".restore.tmp";
        if (!DeleteIfPresent(restore) || !MakeDurableSnapshotCopy(previousSnapshot, restore)) return false;
        if (!::MoveFileExW(restore, destination, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            ::DeleteFileW(restore);
            return false;
        }
    }
    // Retain the previous FB2 until identity restoration is complete. A
    // second interruption with only the FB2 restored can thus be retried.
    if (identityBackup) {
        if (!::MoveFileExW(previousSidecar, sidecar, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return false;
    } else if (!DeleteIfPresent(sidecar)) return false;
    return DeleteIfPresent(previousSnapshot);
}
}
