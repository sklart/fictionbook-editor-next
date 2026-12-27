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
// Test-only deterministic interruption point. An isolated parent owns both
// events and terminates its exact child after the arrival acknowledgement.
// A bounded wait avoids hanging even when the test controller disappears.
bool WaitAtOrdinaryCrashBoundary(const wchar_t* point)
{
    const bool crash = TestFailure(point);
    bool continueAfterRelease = false;
    if (!crash && wcscmp(point, L"ordinary-marker-committed") == 0) {
        wchar_t mode[4] = {}, sync[4] = {};
        if (::GetEnvironmentVariableW(L"FBE_NEXT_TEST_MODE", mode, _countof(mode)) == 1 && mode[0] == L'1' &&
            ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_CLEANUP_SYNC", sync, _countof(sync)) == 1 && sync[0] == L'1') {
            ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_CLEANUP_SYNC", nullptr);
            continueAfterRelease = true;
        }
    }
    if (!crash && !continueAfterRelease) return true;
    wchar_t arrivedName[128] = {}, releaseName[128] = {};
    const DWORD arrivedLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_CRASH_ARRIVED", arrivedName, _countof(arrivedName));
    const DWORD releaseLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_CRASH_RELEASE", releaseName, _countof(releaseName));
    if (!arrivedLength || arrivedLength >= _countof(arrivedName) || !releaseLength || releaseLength >= _countof(releaseName)) return false;
    CHandle arrived(::OpenEventW(EVENT_MODIFY_STATE, FALSE, arrivedName));
    CHandle release(::OpenEventW(SYNCHRONIZE, FALSE, releaseName));
    if (!arrived || !release || !::SetEvent(arrived)) return false;
    const DWORD released = ::WaitForSingleObject(release, 60000);
    // Crash tests require external termination. Cleanup synchronization instead
    // resumes the real cleanup after the competing backup handle is acquired.
    return continueAfterRelease && released == WAIT_OBJECT_0;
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
    HANDLE Detach() {
        const HANDLE file = m_file;
        m_file = INVALID_HANDLE_VALUE;
        return file;
    }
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

// An ordinary commit has no permanent identity after cleanup. DeleteFile can
// succeed while another shared handle still holds a delete-pending backup.
// Keep the marker until each backup pathname is demonstrably absent.
bool RetireRecoveryBackup(const CString& path, bool requireAbsent)
{
    if (!DeleteIfPresent(path)) return false;
    if (!requireAbsent) return true;
    bool exists = false;
    return ProbeFile(path, exists) && !exists;
}

bool NoPendingBackup(const CString& snapshot, const CString& sidecar)
{
    bool previousSnapshot = false, previousSidecar = false;
    return ProbeFile(snapshot + L".previous", previousSnapshot) &&
        ProbeFile(sidecar + L".previous", previousSidecar) && !previousSnapshot && !previousSidecar;
}

bool ReadFileStamp(const CString& path, FbeRecovery::RecoveryFileStamp& stamp)
{
    stamp = {};
    HANDLE file = ::CreateFileW(path, FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return Missing(::GetLastError());
    const bool read = ::GetFileInformationByHandle(file, &stamp.information) != FALSE;
    ::CloseHandle(file);
    if (!read || (stamp.information.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
        (!stamp.information.nFileIndexHigh && !stamp.information.nFileIndexLow)) return false;
    stamp.present = true;
    return true;
}

bool RetainPreparedStamp(const CString& path, FbeRecovery::RecoveryFileStamp& stamp)
{
    std::shared_ptr<CHandle> held;
    try { held = std::make_shared<CHandle>(); }
    catch (const std::bad_alloc&) { return false; }
    HANDLE file = ::CreateFileW(path, FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    held->Attach(file);
    if (!::GetFileInformationByHandle(file, &stamp.information) ||
        (stamp.information.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
        (!stamp.information.nFileIndexHigh && !stamp.information.nFileIndexLow)) return false;
    stamp.present = true;
    stamp.retainedFile = std::move(held);
    return true;
}

bool ResolveRetainedStamp(FbeRecovery::RecoveryFileStamp& stamp)
{
    if (!stamp.retainedFile) return true;
    BY_HANDLE_FILE_INFORMATION current = {};
    if (!::GetFileInformationByHandle(stamp.retainedFile->m_h, &current) ||
        (current.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return false;
    const auto& original = stamp.information;
    // The prepared object stays open across rename. Reject mutation rather
    // than accepting a new stamp for data that was changed in place. Rename
    // may change creation time, so re-check that field against the pathname.
    if (current.dwVolumeSerialNumber != original.dwVolumeSerialNumber ||
        current.nFileIndexHigh != original.nFileIndexHigh || current.nFileIndexLow != original.nFileIndexLow ||
        current.nFileSizeHigh != original.nFileSizeHigh || current.nFileSizeLow != original.nFileSizeLow ||
        ::CompareFileTime(&current.ftLastWriteTime, &original.ftLastWriteTime) != 0) return false;
    stamp.information = current;
    return true;
}

// Another cooperating instance can retire a marker while this process holds
// its post-publication token. Such a successful deletion may remain pending
// until we close our own handle. Drop only the handle, retaining the stamp;
// the normal pathname comparison still rejects any replacement generation.
void ReleaseDeletePendingStamp(FbeRecovery::RecoveryFileStamp& stamp)
{
    FILE_STANDARD_INFO info = {};
    if (stamp.retainedFile && ::GetFileInformationByHandleEx(stamp.retainedFile->m_h, FileStandardInfo,
            &info, static_cast<DWORD>(sizeof(info))) && info.DeletePending)
        stamp.retainedFile.reset();
}

bool SameFileStamp(const FbeRecovery::RecoveryFileStamp& left, const FbeRecovery::RecoveryFileStamp& right)
{
    if (left.present != right.present) return false;
    if (!left.present) return true;
    const auto& a = left.information;
    const auto& b = right.information;
    return a.dwVolumeSerialNumber == b.dwVolumeSerialNumber &&
        a.nFileIndexHigh == b.nFileIndexHigh && a.nFileIndexLow == b.nFileIndexLow &&
        a.nFileSizeHigh == b.nFileSizeHigh && a.nFileSizeLow == b.nFileSizeLow &&
        ::CompareFileTime(&a.ftCreationTime, &b.ftCreationTime) == 0 &&
        ::CompareFileTime(&a.ftLastWriteTime, &b.ftLastWriteTime) == 0;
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

bool PrepareRecoveryMetadata(const CString& text, const CString& temporary)
{
    if (TestFailure(L"sidecar-create")) return false;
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

bool PrepareArchiveLocation(const DocumentLocation& location, const CString& digest, const CString& temporary)
{
    if (digest.GetLength() != 64) return false;
    CString text;
    text.Format(L"3\r\n%u\r\n%u\r\n%u\r\n%I64u\r\n%I64u\r\n%s\r\n%s\r\n%s\r\n", static_cast<unsigned int>(location.containerKind), location.entryOccurrence,
        static_cast<unsigned int>(location.documentType), location.containerLastWriteTime, location.containerFileSize,
        static_cast<LPCWSTR>(location.storagePath), static_cast<LPCWSTR>(location.entryPath), static_cast<LPCWSTR>(digest));
    return PrepareRecoveryMetadata(text, temporary);
}

// A standalone publication has no archive identity. During retirement of the
// previous archive pair, a short-lived marker commits the exact new FB2.
// Its distinct format must never be treated as an archive location.
constexpr wchar_t OrdinaryMarkerFamily[] = L"FBE-ordinary-commit-";
constexpr wchar_t OrdinaryMarkerHeader[] = L"FBE-ordinary-commit-1\r\n";
constexpr size_t OrdinaryFamilyChars = _countof(OrdinaryMarkerFamily) - 1;
constexpr size_t OrdinaryHeaderChars = _countof(OrdinaryMarkerHeader) - 1;
constexpr size_t OrdinaryMarkerChars = OrdinaryHeaderChars + 64 + 2;

bool PrepareOrdinaryMarker(const CString& digest, const CString& temporary)
{
    if (digest.GetLength() != 64) return false;
    const CString text = CString(OrdinaryMarkerHeader) + digest + L"\r\n";
    return PrepareRecoveryMetadata(text, temporary);
}

enum class OrdinaryMarker { Absent, Committed, Unavailable };

OrdinaryMarker ReadOrdinaryMarker(const CString& sidecar, const CString& snapshot)
{
    HANDLE raw = ::CreateFileW(sidecar, GENERIC_READ, FILE_SHARE_READ, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (raw == INVALID_HANDLE_VALUE)
        return Missing(::GetLastError()) ? OrdinaryMarker::Absent : OrdinaryMarker::Unavailable;
    CHandle file(raw);
    LARGE_INTEGER size = {};
    wchar_t text[OrdinaryMarkerChars] = {};
    constexpr DWORD bytes = static_cast<DWORD>(sizeof(text));
    DWORD read = 0;
    if (!::GetFileSizeEx(file, &size) || !::ReadFile(file, text, bytes, &read, nullptr))
        return OrdinaryMarker::Unavailable;
    constexpr DWORD familyBytes = static_cast<DWORD>(OrdinaryFamilyChars * sizeof(wchar_t));
    const DWORD prefixBytes = read < familyBytes ? read : familyBytes;
    if (!prefixBytes || memcmp(text, OrdinaryMarkerFamily, prefixBytes) != 0)
        return OrdinaryMarker::Absent;
    // A nonempty truncated prefix cannot establish absence of the marker.
    if (read < familyBytes) return OrdinaryMarker::Unavailable;
    // Recognized but unknown-version, invalid or unreadable markers must not
    // trigger rollback or delete either snapshot. Preserve the prior backup.
    if (size.QuadPart != static_cast<LONGLONG>(bytes) || read != bytes ||
        wmemcmp(text, OrdinaryMarkerHeader, OrdinaryHeaderChars) != 0 ||
        text[OrdinaryMarkerChars - 2] != L'\r' || text[OrdinaryMarkerChars - 1] != L'\n')
        return OrdinaryMarker::Unavailable;
    for (size_t i = OrdinaryHeaderChars; i < OrdinaryHeaderChars + 64; ++i)
        if ((text[i] < L'0' || text[i] > L'9') && (text[i] < L'a' || text[i] > L'f')) return OrdinaryMarker::Unavailable;
    const CString expected(text + OrdinaryHeaderChars, 64);
    CString actual;
    if (!FbeRecovery::RecoveryStore::HashSnapshot(snapshot, actual) || actual != expected)
        return OrdinaryMarker::Unavailable;
    return OrdinaryMarker::Committed;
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

bool RecoveryStore::CaptureOwnership(RecoveryOwnership& ownership) const
{
    RecoveryOwnership current;
    if (!ReadFileStamp(SnapshotPath(), current.snapshot) ||
        !ReadFileStamp(ArchiveSidecarPath(), current.sidecar)) return false;
    current.valid = true;
    ownership = current;
    return true;
}

RecoveryStore::OwnershipMatch RecoveryStore::MatchOwnership(const RecoveryOwnership& ownership, bool allowMissing) const
{
    if (!ownership.valid) {
        bool exists = false;
        if (!ProbeFile(SnapshotPath(), exists)) return OwnershipMatch::Unavailable;
        return exists ? OwnershipMatch::Foreign : OwnershipMatch::Match;
    }
    RecoveryOwnership current;
    if (!CaptureOwnership(current)) return OwnershipMatch::Unavailable;
    RecoveryOwnership expected = ownership;
    if (!ResolveRetainedStamp(expected.snapshot) || !ResolveRetainedStamp(expected.sidecar))
        return OwnershipMatch::Unavailable;
    const bool snapshotMatches = (allowMissing && !current.snapshot.present) || SameFileStamp(expected.snapshot, current.snapshot);
    const bool sidecarMatches = (allowMissing && !current.sidecar.present) || SameFileStamp(expected.sidecar, current.sidecar);
    return snapshotMatches && sidecarMatches
        ? OwnershipMatch::Match : OwnershipMatch::Foreign;
}

bool RecoveryStore::RefreshOwnership(RecoveryOwnership& ownership) const
{
    RecoveryOwnership current;
    if (!CaptureOwnership(current)) return false;
    // An empty slot has no owner. Explicit cleanup separately retains its
    // stamp if only metadata remains.
    ownership = current.snapshot.present ? current : RecoveryOwnership();
    return true;
}

bool RecoveryStore::PrepareCommitLocked(RecoveryOwnership* ownership) const
{
    if (ownership) {
        ReleaseDeletePendingStamp(ownership->snapshot);
        ReleaseDeletePendingStamp(ownership->sidecar);
        const OwnershipMatch match = MatchOwnership(*ownership, true);
        if (match == OwnershipMatch::Foreign) *ownership = {};
        if (match != OwnershipMatch::Match) return false;
    }
    if (ownership && ownership->valid) {
        bool exists = false;
        if (!ProbeFile(SnapshotPath(), exists) || (!exists && !NoPendingBackup(SnapshotPath(), ArchiveSidecarPath())))
            return false; // Do not adopt a backup that appeared after our snapshot disappeared.
        // The token was verified under this lock. Drop retained handles before
        // recovery may retire a committed marker or replace a rollback file;
        // otherwise successful DeleteFile could remain delete-pending on us.
        if (exists && (ownership->snapshot.retainedFile || ownership->sidecar.retainedFile) &&
            !RefreshOwnership(*ownership)) return false;
    }
    // Rollback may itself replace the previously claimed FB2 with its backup.
    const bool recovered = RecoverInterruptedArchiveCommitLocked();
    if (ownership && ownership->valid) {
        if (!RefreshOwnership(*ownership)) return false;
    } else if (ownership && MatchOwnership(*ownership) != OwnershipMatch::Match) {
        // Resolving an unowned rollback can bring another document back.
        return false;
    }
    return recovered;
}

RecoveryCleanupResult RecoveryStore::DeleteFiles(RecoveryOwnership* ownership) const
{
    const CString snapshot = SnapshotPath(), sidecar = ArchiveSidecarPath();
    const RecoveryCommitLock lock(snapshot);
    if (!lock) {
        const DWORD error = ::GetLastError();
        return error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION
            ? RecoveryCleanupResult::Busy : RecoveryCleanupResult::Failed;
    }
    if (ownership) {
        if (!ownership->valid) return RecoveryCleanupResult::Foreign;
        ReleaseDeletePendingStamp(ownership->snapshot);
        ReleaseDeletePendingStamp(ownership->sidecar);
        const OwnershipMatch match = MatchOwnership(*ownership, true);
        if (match == OwnershipMatch::Foreign) return RecoveryCleanupResult::Foreign;
        if (match != OwnershipMatch::Match) return RecoveryCleanupResult::Failed;
        bool exists = false;
        if (!ProbeFile(snapshot, exists) || (!exists && !NoPendingBackup(snapshot, sidecar)))
            return RecoveryCleanupResult::Failed;
        if ((ownership->snapshot.retainedFile || ownership->sidecar.retainedFile) && !CaptureOwnership(*ownership))
            return RecoveryCleanupResult::Failed;
    }
    // Never discard an unresolved rollback's backup files on close/save.
    const bool recovered = RecoverInterruptedArchiveCommitLocked();
    if (ownership && !CaptureOwnership(*ownership)) return RecoveryCleanupResult::Failed;
    if (!recovered) return RecoveryCleanupResult::Failed;
    bool existed = false;
    if (!ProbeFile(snapshot, existed)) return RecoveryCleanupResult::Failed;
    // Keep an archive identity as long as its snapshot could not be retired.
    // After partial cleanup retain stamps for the remaining files, so another
    // instance's replacement cannot be mistaken for our pending cleanup.
    if (!DeleteIfPresent(snapshot)) return RecoveryCleanupResult::Failed;
    if (ownership) ownership->snapshot = {};
    if (!DeleteIfPresent(sidecar)) return RecoveryCleanupResult::Failed;
    if (ownership) ownership->sidecar = {};
    if (!DeleteIfPresent(snapshot + L".previous") || !DeleteIfPresent(sidecar + L".previous") ||
        !DeleteIfPresent(snapshot + L".previous.restore.tmp")) return RecoveryCleanupResult::Failed;
    if (ownership) *ownership = {};
    return existed ? RecoveryCleanupResult::Complete : RecoveryCleanupResult::AlreadyAbsent;
}

RecoveryCandidateResult RecoveryStore::ReadRestoreCandidate(RecoveryOwnership& ownership, DocumentLocation& location, bool& archiveBacked) const
{
    const RecoveryCommitLock lock(SnapshotPath());
    if (!lock || !RecoverInterruptedArchiveCommitLocked() || !CaptureOwnership(ownership))
        return RecoveryCandidateResult::Unavailable;
    if (!ownership.snapshot.present) return RecoveryCandidateResult::Missing;
    archiveBacked = ReadArchiveLocation(location);
    return RecoveryCandidateResult::Ready;
}

bool RecoveryStore::ConfirmOwnership(const RecoveryOwnership& ownership) const
{
    const RecoveryCommitLock lock(SnapshotPath());
    return lock && ownership.valid && ownership.snapshot.present && MatchOwnership(ownership) == OwnershipMatch::Match;
}

bool RecoveryStore::AcquireRestoreLease(const RecoveryOwnership& ownership, CHandle& lease) const
{
    if (lease || !ownership.valid || !ownership.snapshot.present) return false;
    RecoveryCommitLock lock(SnapshotPath());
    if (!lock || MatchOwnership(ownership) != OwnershipMatch::Match) return false;
    // Keep this exact snapshot and its archive sidecar stable throughout load.
    // All FBE publications, rollbacks and cleanup use this same nonblocking lock.
    lease.Attach(lock.Detach());
    return true;
}

bool RecoveryStore::InvalidateArchiveLocation() const
{
    const CString snapshot = SnapshotPath(), sidecar = ArchiveSidecarPath();
    const RecoveryCommitLock lock(snapshot);
    if (!lock) return false;
    const OrdinaryMarker ordinary = ReadOrdinaryMarker(sidecar, snapshot);
    if (ordinary == OrdinaryMarker::Unavailable) return false;
    if (ordinary == OrdinaryMarker::Committed) return RecoverInterruptedArchiveCommitLocked();
	if (::DeleteFileW(sidecar)) return true;
	const DWORD error = ::GetLastError();
	return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

bool RecoveryStore::ReplacePreparedSnapshot(const CString& temporaryFile, const CString& destination,
    RecoveryOwnership* ownership) const
{
    const RecoveryCommitLock lock(destination);
    if (!lock || !PrepareCommitLocked(ownership)) return false;
    RecoveryOwnership publication;
    if (ownership && !RetainPreparedStamp(temporaryFile, publication.snapshot)) return false;
    publication.valid = true;
    const bool replaced = ReplacePreparedSnapshotLocked(temporaryFile, destination, ownership ? &publication : nullptr);
    if (ownership && (replaced || ownership->valid) &&
        ((replaced && TestFailure(L"ownership-refresh")) || !RefreshOwnership(*ownership) || (replaced && !ownership->valid))) {
        // A successful rename identifies its exact prepared object. Retain
        // that object; never adopt whatever later occupies the pathname.
        if (replaced) *ownership = std::move(publication);
        else *ownership = {};
        return false;
    }
    return replaced;
}

bool RecoveryStore::ReplacePreparedSnapshotLocked(const CString& temporaryFile, const CString& destination,
    RecoveryOwnership* publicationIdentity) const
{
    const CString sidecar = ArchiveSidecarPath();
    bool priorSnapshot = false, priorIdentityPresent = false;
    if (!ProbeFile(destination, priorSnapshot) || !ProbeFile(sidecar, priorIdentityPresent)) return false;
    if (priorSnapshot && priorIdentityPresent) {
        // Use the existing two-file transaction. Before the marker commits,
        // .previous contains the prior archive snapshot and metadata. After
        // the marker commits, only backup/marker cleanup remains.
        CString digest;
        const CString sidecarTemp = sidecar + L".tmp";
        if (!HashSnapshot(temporaryFile, digest) || !PrepareOrdinaryMarker(digest, sidecarTemp)) return false;
        if (publicationIdentity && !RetainPreparedStamp(sidecarTemp, publicationIdentity->sidecar)) {
            DeleteIfPresent(sidecarTemp);
            return false;
        }
        bool published = false;
        return ReplacePreparedPairLocked(temporaryFile, destination, sidecarTemp, true, published, publicationIdentity);
    }
    // With no prior complete pair, the original single-file commit path
    // suffices. A sidecar without a snapshot cannot be a verified identity.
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
    const CString snapshot = SnapshotPath(), sidecar = ArchiveSidecarPath();
    const RecoveryCommitLock lock(snapshot);
    if (!lock) return false;
    // This low-level test helper can still construct an archive transaction,
    // but may not erase a committed ordinary marker before backup retirement.
    const OrdinaryMarker ordinary = ReadOrdinaryMarker(sidecar, snapshot);
    if (ordinary == OrdinaryMarker::Unavailable ||
        (ordinary == OrdinaryMarker::Committed && !RecoverInterruptedArchiveCommitLocked())) return false;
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
    const DocumentLocation& location, const CString* preparedDigest, bool& published,
    RecoveryOwnership* ownership) const
{
    published = false;
    const RecoveryCommitLock lock(destination);
    if (!lock || !PrepareCommitLocked(ownership)) return false;
    RecoveryOwnership publication;
    if (ownership && !RetainPreparedStamp(temporaryFile, publication.snapshot)) return false;
    publication.valid = true;
    const bool committed = ReplacePreparedArchiveSnapshotLocked(temporaryFile, destination, location, preparedDigest, published,
        ownership ? &publication : nullptr);
    if (ownership && (committed || published || ownership->valid) &&
        (((committed || published) && TestFailure(L"ownership-refresh")) || !RefreshOwnership(*ownership) ||
            ((committed || published) && !ownership->valid))) {
        // A failed sidecar publication only identifies the standalone FB2.
        // A competing/partially rolled-back sidecar must not be adopted.
        if (!committed) publication.sidecar = {};
        if ((committed || published) && publication.valid) *ownership = std::move(publication);
        else *ownership = {};
        return false;
    }
    return committed;
}

bool RecoveryStore::ReplacePreparedArchiveSnapshotLocked(const CString& temporaryFile, const CString& destination,
    const DocumentLocation& location, const CString* preparedDigest, bool& published,
    RecoveryOwnership* publicationIdentity) const
{
    bool prior = false;
    if (!ProbeFile(destination, prior)) return false;
    const CString sidecar = ArchiveSidecarPath(), sidecarTemp = sidecar + L".tmp";
    CString digest;
    const bool haveDigest = preparedDigest ? preparedDigest->GetLength() == 64 : HashSnapshot(temporaryFile, digest);
    const bool prepared = haveDigest && PrepareArchiveLocation(location, preparedDigest ? *preparedDigest : digest, sidecarTemp);
    if (prepared && publicationIdentity && !RetainPreparedStamp(sidecarTemp, publicationIdentity->sidecar)) {
        DeleteIfPresent(sidecarTemp);
        return false;
    }
    // With no preceding recovery the well-formed new FB2 is still useful as
    // a standalone recovery if writing its archive identity fails.
    if (!prior) {
        published = ReplacePreparedSnapshotLocked(temporaryFile, destination, publicationIdentity);
        if (published && prepared && !TestFailure(L"after-snapshot") && !TestFailure(L"sidecar-rename") &&
            ::MoveFileExW(sidecarTemp, sidecar, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
        if (prepared) ::DeleteFileW(sidecarTemp);
        return false;
    }
    if (!prepared) return false; // Previous pair remains untouched.
    return ReplacePreparedPairLocked(temporaryFile, destination, sidecarTemp, false, published, publicationIdentity);
}

bool RecoveryStore::ReplacePreparedPairLocked(const CString& temporaryFile, const CString& destination,
    const CString& sidecarTemp, bool ordinary, bool& published, RecoveryOwnership* publicationIdentity) const
{
    const CString sidecar = ArchiveSidecarPath();
    const CString previousSnapshot = destination + L".previous", previousSidecar = sidecar + L".previous";
    const CString backupStage = temporaryFile + L".previous";
    if (!MakeDurableSnapshotCopy(destination, backupStage) ||
        !::MoveFileExW(backupStage, previousSnapshot, MOVEFILE_WRITE_THROUGH)) {
        ::DeleteFileW(backupStage);
        ::DeleteFileW(sidecarTemp);
        return false;
    }
    if (ordinary && !WaitAtOrdinaryCrashBoundary(L"ordinary-backup-ready")) return false;
    const bool previousIdentity = ::MoveFileExW(sidecar, previousSidecar, MOVEFILE_WRITE_THROUGH) != FALSE;
    if (!previousIdentity && !Missing(::GetLastError())) {
        // Destination and identity are still unchanged, including a locked
        // sidecar. Discard only the redundant backup and uncommitted metadata.
        ::DeleteFileW(previousSnapshot);
        ::DeleteFileW(sidecarTemp);
        return false;
    }
    if (ordinary && !WaitAtOrdinaryCrashBoundary(L"ordinary-sidecar-migrated")) return false;
    if (!::MoveFileExW(temporaryFile, destination, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        // Failed atomically: the preceding FB2 is still at destination. A
        // locked snapshot must not prevent restoring its identity.
        if (!previousIdentity || ::MoveFileExW(previousSidecar, sidecar, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            ::DeleteFileW(previousSnapshot);
        ::DeleteFileW(sidecarTemp);
        return false;
    }
    published = true;
    if (ordinary && !WaitAtOrdinaryCrashBoundary(L"ordinary-after-snapshot")) return false;
    if (!TestFailure(L"after-snapshot") && !TestFailure(L"sidecar-rename") &&
        ::MoveFileExW(sidecarTemp, sidecar, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        // The metadata rename commits either the archive sidecar or the
        // ordinary marker. Remove a committed ordinary marker only after
        // both backups are gone, so interrupted cleanup never rolls back B.
        if (ordinary && !WaitAtOrdinaryCrashBoundary(L"ordinary-marker-committed")) return true;
        if (RetireRecoveryBackup(previousSidecar, ordinary)) {
            if (ordinary && !WaitAtOrdinaryCrashBoundary(L"ordinary-sidecar-backup-retired")) return true;
            if (RetireRecoveryBackup(previousSnapshot, ordinary) && ordinary) {
                if (!WaitAtOrdinaryCrashBoundary(L"ordinary-backups-retired")) return true;
                if (DeleteIfPresent(sidecar) && publicationIdentity) publicationIdentity->sidecar = {};
            }
        }
        return true;
    }
    // The new object is about to be retired. Release the extra handles
    // before native rollback, so this diagnostic token cannot block restore.
    if (publicationIdentity) *publicationIdentity = {};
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
    const OrdinaryMarker ordinary = ReadOrdinaryMarker(sidecar, destination);
    if (ordinary == OrdinaryMarker::Unavailable) return false;
    if (ordinary == OrdinaryMarker::Committed)
        return RetireRecoveryBackup(previousSidecar, true) && RetireRecoveryBackup(previousSnapshot, true) && DeleteIfPresent(sidecar);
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
        if (!WaitAtOrdinaryCrashBoundary(L"ordinary-rollback-snapshot-restored")) return false;
    }
    // Retain the previous FB2 until identity restoration is complete. A
    // second interruption with only the FB2 restored can thus be retried.
    if (identityBackup) {
        if (!::MoveFileExW(previousSidecar, sidecar, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return false;
        if (!WaitAtOrdinaryCrashBoundary(L"ordinary-rollback-identity-restored")) return false;
    } else if (!DeleteIfPresent(sidecar)) return false;
    return DeleteIfPresent(previousSnapshot);
}
}
