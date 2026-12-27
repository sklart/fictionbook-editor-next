#include "../../src/fbe/stdafx.h"
#include "../../src/fbe/document/ArchiveRecentDocuments.h"
#include "../../src/fbe/recovery/RecoveryStore.h"
#include "../../src/common/DeploymentContext.h"
#include <limits>
#include <thread>

namespace {
int failures = 0;
void Check(bool value, const char* message) {
    if (!value) { fprintf(stderr, "FAIL: %s\n", message); ++failures; }
}

void WriteSidecar(const CString& path, const std::vector<CString>& fields) {
    CString text;
    for (const auto& field : fields) text += field + L"\r\n";
    const DWORD size = static_cast<DWORD>(text.GetLength() * sizeof(wchar_t));
    HANDLE file = ::CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) { Check(false, "create isolated sidecar"); return; }
    DWORD written = 0;
    Check(::WriteFile(file, text.GetString(), size, &written, nullptr) && written == size, "write isolated sidecar");
    ::CloseHandle(file);
}
bool TerminateAtOrdinaryBoundary(const wchar_t* profile, const wchar_t* stage, bool sameBytes, bool rollbackOnly = false)
{
    GUID id = {};
    wchar_t token[40] = {}, executable[MAX_PATH] = {};
    const DWORD pathLength = ::GetModuleFileNameW(nullptr, executable, _countof(executable));
    if (FAILED(::CoCreateGuid(&id)) || !::StringFromGUID2(id, token, _countof(token)) ||
        !pathLength || pathLength >= _countof(executable)) return false;
    CString arrivedName, releaseName;
    arrivedName.Format(L"Local\\FbeRecoveryCrash-%s-arrived", token);
    releaseName.Format(L"Local\\FbeRecoveryCrash-%s-release", token);
    CHandle arrived(::CreateEventW(nullptr, TRUE, FALSE, arrivedName));
    const DWORD arrivedError = ::GetLastError();
    CHandle release(::CreateEventW(nullptr, TRUE, FALSE, releaseName));
    const DWORD releaseError = ::GetLastError();
    if (!arrived || !release || arrivedError == ERROR_ALREADY_EXISTS || releaseError == ERROR_ALREADY_EXISTS) return false;
    CString command;
    command.Format(L"\"%s\" --installed \"%s\" %s %s %s \"%s\" \"%s\"", executable, profile,
        rollbackOnly ? L"--ordinary-rollback-child" : L"--ordinary-crash-child", stage, sameBytes ? L"same" : L"different",
        static_cast<LPCWSTR>(arrivedName), static_cast<LPCWSTR>(releaseName));
    STARTUPINFOW startup = {};
    startup.cb = static_cast<DWORD>(sizeof(startup));
    PROCESS_INFORMATION process = {};
    const BOOL created = ::CreateProcessW(executable, command.GetBuffer(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process);
    command.ReleaseBuffer();
    if (!created) return false;
    CHandle child(process.hProcess), thread(process.hThread);
    const HANDLE waits[] = {arrived, child};
    const DWORD event = ::WaitForMultipleObjects(static_cast<DWORD>(_countof(waits)), waits, FALSE, 20000);
    const DWORD expectedExit = 0x41520001;
    const BOOL killed = ::TerminateProcess(child, expectedExit);
    if (::WaitForSingleObject(child, 10000) != WAIT_OBJECT_0) return false;
    DWORD exitCode = 0;
    return event == WAIT_OBJECT_0 && killed && ::GetExitCodeProcess(child, &exitCode) && exitCode == expectedExit;
}
bool RunOrdinaryRetirementChild(const wchar_t* profile, DWORD& exitCode)
{
    wchar_t executable[MAX_PATH] = {};
    const DWORD length = ::GetModuleFileNameW(nullptr, executable, _countof(executable));
    if (!length || length >= _countof(executable)) return false;
    CString command;
    command.Format(L"\"%s\" --installed \"%s\" --ordinary-retirement-child", executable, profile);
    STARTUPINFOW startup = {};
    startup.cb = static_cast<DWORD>(sizeof(startup));
    PROCESS_INFORMATION process = {};
    const BOOL created = ::CreateProcessW(executable, command.GetBuffer(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process);
    command.ReleaseBuffer();
    if (!created) return false;
    CHandle child(process.hProcess), thread(process.hThread);
    if (::WaitForSingleObject(child, 20000) != WAIT_OBJECT_0) {
        ::TerminateProcess(child, 0x41520002);
        ::WaitForSingleObject(child, 10000);
        return false;
    }
    return ::GetExitCodeProcess(child, &exitCode) != FALSE;
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 3 && argc != 4 && argc != 8) return 2;
    if (wcscmp(argv[1], L"--installed") != 0) return 2;
    ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_MODE", L"1");
    ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_SETTINGS_DIRECTORY", argv[2]);
    const std::wstring directory = DeploymentContext::RecoveryDirectory();
    if (argc == 4) {
        if (wcscmp(argv[3], L"--ordinary-retirement-child") != 0 || directory != std::wstring(argv[2]) + L"\\Recovery\\") return 2;
        FbeRecovery::RecoveryStore store;
        FbeRecovery::RecoveryOwnership observed;
        DocumentLocation location;
        bool archiveBacked = false;
        const auto result = store.ReadRestoreCandidate(observed, location, archiveBacked);
        if (result == FbeRecovery::RecoveryCandidateResult::Unavailable) return 21;
        if (result == FbeRecovery::RecoveryCandidateResult::Ready && !archiveBacked && observed.valid && observed.snapshot.present) return 20;
        return 22;
    }
    if (argc == 8) {
        const bool rollbackOnly = wcscmp(argv[3], L"--ordinary-rollback-child") == 0;
        if ((!rollbackOnly && wcscmp(argv[3], L"--ordinary-crash-child") != 0) || directory != std::wstring(argv[2]) + L"\\Recovery\\") return 2;
        FbeRecovery::RecoveryStore store;
        FbeRecovery::RecoveryOwnership ownership;
        DocumentLocation location;
        bool archiveBacked = false;
        if (rollbackOnly) {
            if (!::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_FAILURE", argv[4]) ||
                !::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_CRASH_ARRIVED", argv[6]) ||
                !::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_CRASH_RELEASE", argv[7])) return 5;
            store.ReadRestoreCandidate(ownership, location, archiveBacked);
            return 6; // A rollback crash case must terminate externally.
        }
        if (store.ReadRestoreCandidate(ownership, location, archiveBacked) != FbeRecovery::RecoveryCandidateResult::Ready ||
            !archiveBacked || !store.ConfirmOwnership(ownership)) return 3;
        const CString prepared = store.SnapshotPath() + L".crash-prepared";
        HANDLE rawFile = ::CreateFileW(prepared, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (rawFile == INVALID_HANDLE_VALUE) return 4;
        CHandle file(rawFile);
        if (wcscmp(argv[5], L"same") != 0 && wcscmp(argv[5], L"different") != 0) return 4;
        const char* newBytes = wcscmp(argv[5], L"same") == 0 ? "abc" : "ordinary new generation";
        const DWORD byteCount = static_cast<DWORD>(strlen(newBytes));
        DWORD written = 0;
        if (!::WriteFile(file, newBytes, byteCount, &written, nullptr) || written != byteCount ||
            !::FlushFileBuffers(file)) return 4;
        file.Close();
        if (!::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_FAILURE", argv[4]) ||
            !::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_CRASH_ARRIVED", argv[6]) ||
            !::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_CRASH_RELEASE", argv[7])) return 5;
        store.ReplacePreparedSnapshot(prepared, store.SnapshotPath(), &ownership);
        return 6; // A successful regression must terminate the child externally.
    }
    Check(directory == std::wstring(argv[2]) + L"\\Recovery\\", "isolated recovery directory");
    if (failures) return 2;
    Check(::CreateDirectoryW(directory.c_str(), nullptr) != FALSE, "create fixture directory");
    if (failures) return 2;

    unsigned int value = 17;
    Check(FbeArchiveRecentDocuments::ParseUnsigned(L"0", value) && value == 0, "zero occurrence");
    Check(FbeArchiveRecentDocuments::ParseUnsigned(L"4294967295", value) && value == UINT_MAX, "maximum occurrence");
    const wchar_t* invalid[] = { L"", L"9999999999999999999999999999", L"-1", L"+1", L" 1", L"1 ", L"1x", L"1.5" };
    for (const wchar_t* text : invalid) {
        value = 17;
        Check(!FbeArchiveRecentDocuments::ParseUnsigned(text, value) && value == 17, "reject invalid occurrence without changing output");
    }
    value = 17;
    Check(!FbeArchiveRecentDocuments::ParseUnsigned(L"4294967296", value) && value == 17, "reject 32-bit overflow");
    const CString embedded(L"1\0x", 3);
    value = 17;
    Check(!FbeArchiveRecentDocuments::ParseUnsigned(embedded, value) && value == 17, "reject embedded null");

    DocumentLocation original;
    original.containerKind = DocumentContainerKind::Zip;
    original.storagePath = L"C:\\fixture\\book.zip";
    original.entryPath = L"book.fb2";
    original.documentType = FictionBookFileType::Fb2;
    original.entryOccurrence = UINT_MAX;
    original.containerLastWriteTime = (std::numeric_limits<unsigned __int64>::max)();
    original.containerFileSize = original.containerLastWriteTime;
    DocumentLocation parsed;
    Check(FbeArchiveRecentDocuments::ParseKey(FbeArchiveRecentDocuments::Key(original), parsed) &&
        FbeArchiveRecentDocuments::SameIdentity(original, parsed), "MRU maximum occurrence round trip");
    Check(!FbeArchiveRecentDocuments::ParseKey(L"\x1e" L"archive\t1\t4294967296\tC:\\fixture\\book.zip\tbook.fb2", parsed), "MRU key overflow");

    FbeRecovery::RecoveryStore store;
    HANDLE snapshot = ::CreateFileW(store.SnapshotPath(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD snapshotWritten = 0;
    Check(snapshot != INVALID_HANDLE_VALUE && ::WriteFile(snapshot, "abc", 3, &snapshotWritten, nullptr) && snapshotWritten == 3, "create recovery snapshot");
    if (snapshot != INVALID_HANDLE_VALUE) ::CloseHandle(snapshot);
    Check(store.WriteArchiveLocation(original), "write valid recovery metadata");
    Check(store.ReadArchiveLocation(parsed) && FbeArchiveRecentDocuments::SameIdentity(original, parsed) &&
        parsed.containerLastWriteTime == original.containerLastWriteTime && parsed.containerFileSize == original.containerFileSize,
        "recovery maximum values round trip");
    const std::vector<CString> valid = { L"3", L"1", L"0", L"0", L"0", L"18446744073709551615", L"C:\\fixture\\book.zip", L"book.fb2", L"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad" };
    auto legacy = valid; legacy[0] = L"2"; legacy.pop_back();
    WriteSidecar(store.ArchiveSidecarPath(), legacy);
    Check(!store.ReadArchiveLocation(parsed), "legacy identity is not trusted");
    auto mismatched = valid; mismatched[8].SetAt(0, L'0');
    WriteSidecar(store.ArchiveSidecarPath(), mismatched);
    Check(!store.ReadArchiveLocation(parsed), "snapshot hash mismatch is not trusted");
    WriteSidecar(store.ArchiveSidecarPath(), valid);
    HANDLE locked = ::CreateFileW(store.ArchiveSidecarPath(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(locked != INVALID_HANDLE_VALUE && !store.InvalidateArchiveLocation(), "locked sidecar cannot be invalidated");
    if (locked != INVALID_HANDLE_VALUE) ::CloseHandle(locked);
    Check(store.ReadArchiveLocation(parsed), "locked sidecar remains usable after failed invalidation");
    // The synchronous and background paths share the prepared-file commit.
    // A replacement failure must leave the preceding snapshot and identity usable.
    CString prepared = store.SnapshotPath() + L".prepared";
    HANDLE staged = ::CreateFileW(prepared, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD stagedWritten = 0;
    Check(staged != INVALID_HANDLE_VALUE && ::WriteFile(staged, "abc", 3, &stagedWritten, nullptr) && stagedWritten == 3, "prepare recovery replacement");
    if (staged != INVALID_HANDLE_VALUE) ::CloseHandle(staged);
    HANDLE lockedSnapshot = ::CreateFileW(store.SnapshotPath(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(lockedSnapshot != INVALID_HANDLE_VALUE && !store.ReplacePreparedSnapshot(prepared, store.SnapshotPath()), "locked snapshot rejects prepared replacement");
    if (lockedSnapshot != INVALID_HANDLE_VALUE) ::CloseHandle(lockedSnapshot);
    Check(store.ReadArchiveLocation(parsed), "failed replacement preserves previous snapshot identity");
    Check(store.ReplacePreparedSnapshot(prepared, store.SnapshotPath()), "prepared recovery replacement succeeds after unlocking");
    Check(!store.ReadArchiveLocation(parsed), "successful replacement invalidates preceding identity even with identical bytes");
    Check(store.WriteArchiveLocation(original), "write identity after successful replacement");
    Check(store.InvalidateArchiveLocation(), "invalidate old identity before writing");
    HANDLE blockedTemp = ::CreateFileW(store.ArchiveSidecarPath() + L".tmp", GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    Check(blockedTemp != INVALID_HANDLE_VALUE && !store.WriteArchiveLocation(original), "sidecar temporary file failure is reported");
    if (blockedTemp != INVALID_HANDLE_VALUE) ::CloseHandle(blockedTemp);
    Check(!store.ReadArchiveLocation(parsed), "sidecar write failure leaves no trusted identity");
    HANDLE blockedTarget = ::CreateFileW(store.ArchiveSidecarPath(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(blockedTarget != INVALID_HANDLE_VALUE && !store.WriteArchiveLocation(original), "sidecar rename failure is reported");
    if (blockedTarget != INVALID_HANDLE_VALUE) ::CloseHandle(blockedTarget);
    Check(!store.ReadArchiveLocation(parsed), "failed sidecar rename leaves no trusted identity");
    Check(store.InvalidateArchiveLocation(), "remove blocked target fixture");
    Check(store.WriteArchiveLocation(original), "retry writes current identity");
    snapshot = ::CreateFileW(store.SnapshotPath(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(snapshot != INVALID_HANDLE_VALUE && ::WriteFile(snapshot, "abd", 3, &snapshotWritten, nullptr) && snapshotWritten == 3, "change snapshot");
    if (snapshot != INVALID_HANDLE_VALUE) ::CloseHandle(snapshot);
    Check(!store.ReadArchiveLocation(parsed), "changed snapshot rejects old identity");
    snapshot = ::CreateFileW(store.SnapshotPath(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(snapshot != INVALID_HANDLE_VALUE && ::WriteFile(snapshot, "abc", 3, &snapshotWritten, nullptr) && snapshotWritten == 3, "restore snapshot fixture");
    if (snapshot != INVALID_HANDLE_VALUE) ::CloseHandle(snapshot);
    for (size_t field = 1; field <= 5; ++field) {
        for (const wchar_t* text : invalid) {
            auto fields = valid;
            fields[field] = text;
            WriteSidecar(store.ArchiveSidecarPath(), fields);
            Check(!store.ReadArchiveLocation(parsed) && parsed.storagePath.IsEmpty() && !parsed.IsArchive(), "reject malformed recovery metadata atomically");
        }
    }
    for (size_t field : { size_t(4), size_t(5) }) {
        auto fields = valid;
        fields[field] = L"18446744073709551616";
        WriteSidecar(store.ArchiveSidecarPath(), fields);
        Check(!store.ReadArchiveLocation(parsed), "reject 64-bit overflow");
    }
    auto fields = valid;
    fields[2] = L"4294967296";
    WriteSidecar(store.ArchiveSidecarPath(), fields);
    Check(!store.ReadArchiveLocation(parsed), "reject recovery occurrence overflow");
    WriteSidecar(store.ArchiveSidecarPath(), valid);
    Check(store.ReadArchiveLocation(parsed) && parsed.entryOccurrence == 0 && parsed.containerLastWriteTime == 0 &&
        parsed.containerFileSize == (std::numeric_limits<unsigned __int64>::max)(), "read valid zero and maximum metadata after invalid records");
    // The full archive transaction must preserve the previous pair for every
    // write fault, even after publishing the prepared FB2.
    const CString oldDigest(L"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    const CString newLocationPath(L"C:\\fixture\\new-book.zip");
    DocumentLocation newer = original;
    newer.storagePath = newLocationPath;
    auto writeSnapshot = [&](const CString& path, const char* text) {
        HANDLE file = ::CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return false;
        DWORD written = 0;
        const DWORD length = static_cast<DWORD>(strlen(text));
        const bool ok = ::WriteFile(file, text, length, &written, nullptr) && written == length && ::FlushFileBuffers(file);
        ::CloseHandle(file);
        return ok;
    };
    auto previousPair = [&]() {
        CString hash;
        return FbeRecovery::RecoveryStore::HashSnapshot(store.SnapshotPath(), hash) && hash == oldDigest &&
            store.ReadArchiveLocation(parsed) && FbeArchiveRecentDocuments::SameIdentity(original, parsed);
    };
    const CString backupSnapshot = store.SnapshotPath() + L".previous";
    const CString backupIdentity = store.ArchiveSidecarPath() + L".previous";
    for (const wchar_t* fault : {L"sidecar-create", L"sidecar-write", L"sidecar-flush", L"sidecar-rename", L"after-snapshot"}) {
        store.DeleteFiles();
        Check(writeSnapshot(store.SnapshotPath(), "abc") && store.WriteArchiveLocation(original) &&
            writeSnapshot(prepared, "new data"), "prepare archive transaction fault fixture");
        ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_FAILURE", fault);
        bool published = false;
        Check(!store.ReplacePreparedArchiveSnapshot(prepared, store.SnapshotPath(), newer, nullptr, published) &&
            !published && previousPair(), "archive transaction fault preserves previous snapshot and identity");
        Check(!::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_FAILURE", nullptr, 0), "fault consumed");
        Check(::GetFileAttributesW(backupSnapshot) == INVALID_FILE_ATTRIBUTES &&
            ::GetFileAttributesW(backupIdentity) == INVALID_FILE_ATTRIBUTES, "successful rollback removes backups");
        ::DeleteFileW(prepared);
    }
    store.DeleteFiles();
    Check(writeSnapshot(prepared, "new data"), "prepare fresh archive recovery");
    ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_FAILURE", L"sidecar-create");
    bool freshPublished = false;
    Check(!store.ReplacePreparedArchiveSnapshot(prepared, store.SnapshotPath(), newer, nullptr, freshPublished) &&
        freshPublished && store.HasSnapshot() && !store.ReadArchiveLocation(parsed),
        "fresh archive identity failure retains usable standalone recovery");

    // Simulate process loss after replacing the FB2, before publishing its
    // identity. The previous pair remains recoverable even if rollback needs
    // to wait for another process to release its read handle.
    store.DeleteFiles();
    Check(writeSnapshot(store.SnapshotPath(), "abc") && store.WriteArchiveLocation(original) &&
        ::CopyFileW(store.SnapshotPath(), backupSnapshot, TRUE) &&
        ::MoveFileExW(store.ArchiveSidecarPath(), backupIdentity, MOVEFILE_WRITE_THROUGH) &&
        writeSnapshot(store.SnapshotPath(), "new data"), "simulate interrupted replacement");
    HANDLE activeCommit = ::CreateFileW(store.SnapshotPath() + L".transaction.lock", GENERIC_WRITE, 0, nullptr,
        OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(activeCommit != INVALID_HANDLE_VALUE && !store.RecoverInterruptedArchiveCommit() &&
        ::GetFileAttributesW(backupSnapshot) != INVALID_FILE_ATTRIBUTES &&
        ::GetFileAttributesW(backupIdentity) != INVALID_FILE_ATTRIBUTES, "active commit is not rolled back by a second opener");
    store.DeleteFiles();
    Check(::GetFileAttributesW(backupSnapshot) != INVALID_FILE_ATTRIBUTES &&
        ::GetFileAttributesW(backupIdentity) != INVALID_FILE_ATTRIBUTES, "active commit is not deleted by a second opener");
    if (activeCommit != INVALID_HANDLE_VALUE) ::CloseHandle(activeCommit); // stale lock pathname must be reusable
    HANDLE lockedNew = ::CreateFileW(store.SnapshotPath(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(lockedNew != INVALID_HANDLE_VALUE && !store.RecoverInterruptedArchiveCommit() &&
        ::GetFileAttributesW(backupSnapshot) != INVALID_FILE_ATTRIBUTES &&
        ::GetFileAttributesW(backupIdentity) != INVALID_FILE_ATTRIBUTES, "locked rollback retains backup pair");
    store.DeleteFiles();
    Check(::GetFileAttributesW(backupSnapshot) != INVALID_FILE_ATTRIBUTES &&
        ::GetFileAttributesW(backupIdentity) != INVALID_FILE_ATTRIBUTES, "failed rollback protects backup on cleanup");
    if (lockedNew != INVALID_HANDLE_VALUE) ::CloseHandle(lockedNew);
    Check(store.RecoverInterruptedArchiveCommit() && previousPair(), "retry interrupted replacement restores old verified pair");

    // Process loss after the second atomic rename must keep the new valid
    // pair and only finish cleanup of the preceding backup.
    Check(::CopyFileW(store.SnapshotPath(), backupSnapshot, TRUE) &&
        ::MoveFileExW(store.ArchiveSidecarPath(), backupIdentity, MOVEFILE_WRITE_THROUGH) &&
        writeSnapshot(store.SnapshotPath(), "new data") && store.WriteArchiveLocation(newer), "simulate interrupted cleanup");
    Check(store.RecoverInterruptedArchiveCommit() && store.ReadArchiveLocation(parsed) &&
        FbeArchiveRecentDocuments::SameIdentity(newer, parsed), "verified new archive pair survives interrupted cleanup");
    Check(::GetFileAttributesW(backupSnapshot) == INVALID_FILE_ATTRIBUTES &&
        ::GetFileAttributesW(backupIdentity) == INVALID_FILE_ATTRIBUTES, "interrupted cleanup removes backups");
    store.DeleteFiles();

    // Cleanup is retryable and may not discard the identity of a snapshot
    // which could not be retired. Track the exact file generation across it.
    using FbeRecovery::RecoveryCandidateResult;
    using FbeRecovery::RecoveryCleanupResult;
    FbeRecovery::RecoveryOwnership owned;
    bool archiveBacked = false;
    auto ownPreviousPair = [&]() {
        return writeSnapshot(store.SnapshotPath(), "abc") && store.WriteArchiveLocation(original) &&
            store.ReadRestoreCandidate(owned, parsed, archiveBacked) == RecoveryCandidateResult::Ready &&
            archiveBacked && store.ConfirmOwnership(owned);
    };
    // A restore prompt may stay open while a second instance publishes.
    // Reject the old candidate, then hold the new pair stable while loading.
    Check(ownPreviousPair(), "capture archive pair before recovery prompt");
    Check(writeSnapshot(prepared, "replacement during prompt") &&
        store.ReplacePreparedSnapshot(prepared, store.SnapshotPath()) && store.WriteArchiveLocation(newer),
        "second publisher replaces recovery during prompt");
    CHandle restoreLease;
    Check(!store.AcquireRestoreLease(owned, restoreLease) && !restoreLease,
        "stale restore candidate cannot acquire loading lease");
    FbeRecovery::RecoveryOwnership latest;
    Check(store.ReadRestoreCandidate(latest, parsed, archiveBacked) == RecoveryCandidateResult::Ready &&
        archiveBacked && FbeArchiveRecentDocuments::SameIdentity(newer, parsed) &&
        store.AcquireRestoreLease(latest, restoreLease) && restoreLease,
        "matching bytes and archive identity acquire loading lease");
    Check(writeSnapshot(prepared, "replacement during load") &&
        !store.ReplacePreparedSnapshot(prepared, store.SnapshotPath()) && !store.WriteArchiveLocation(original) &&
        store.DeleteFiles(&latest) == RecoveryCleanupResult::Busy,
        "loading lease excludes publication, sidecar change and cleanup");
    Check(store.ReadArchiveLocation(parsed) && FbeArchiveRecentDocuments::SameIdentity(newer, parsed),
        "archive identity remains paired with loaded snapshot");
    restoreLease.Close();
    Check(store.ConfirmOwnership(latest) && store.DeleteFiles(&latest) == RecoveryCleanupResult::Complete,
        "released loading lease permits independent ownership adoption and cleanup");
    ::DeleteFileW(prepared);

    Check(ownPreviousPair(), "claim previous archive recovery for cleanup");
    HANDLE lockedDelete = ::CreateFileW(store.SnapshotPath(), GENERIC_READ, FILE_SHARE_READ,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(lockedDelete != INVALID_HANDLE_VALUE, "lock snapshot deletion");
    Check(store.DeleteFiles(&owned) == RecoveryCleanupResult::Failed && owned.valid && previousPair(),
        "blocked snapshot deletion retains ownership and intact archive pair");
    if (lockedDelete != INVALID_HANDLE_VALUE) ::CloseHandle(lockedDelete);
    Check(store.DeleteFiles(&owned) == RecoveryCleanupResult::Complete && !owned.valid && !store.HasSnapshot(),
        "unlocked snapshot cleanup removes owned pair and relinquishes ownership");

    Check(ownPreviousPair(), "claim archive recovery for transaction lock");
    HANDLE cleanupLock = ::CreateFileW(store.SnapshotPath() + L".transaction.lock", GENERIC_WRITE, 0,
        nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(cleanupLock != INVALID_HANDLE_VALUE, "lock transaction cleanup");
    Check(store.DeleteFiles(&owned) == RecoveryCleanupResult::Busy && owned.valid && previousPair(),
        "busy transaction leaves owned recovery pair intact");
    if (cleanupLock != INVALID_HANDLE_VALUE) ::CloseHandle(cleanupLock);
    Check(store.DeleteFiles(&owned) == RecoveryCleanupResult::Complete && !owned.valid && !store.HasSnapshot(),
        "unlocked transaction can retry cleanup");

    Check(ownPreviousPair(), "claim archive recovery for sidecar deletion lock");
    CString sidecarDigest, remainingSidecarDigest;
    Check(FbeRecovery::RecoveryStore::HashSnapshot(store.ArchiveSidecarPath(), sidecarDigest), "hash identity before cleanup");
    HANDLE lockedIdentity = ::CreateFileW(store.ArchiveSidecarPath(), GENERIC_READ, FILE_SHARE_READ,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(lockedIdentity != INVALID_HANDLE_VALUE, "lock archive identity deletion");
    Check(store.DeleteFiles(&owned) == RecoveryCleanupResult::Failed && owned.valid &&
        FbeRecovery::RecoveryStore::HashSnapshot(store.ArchiveSidecarPath(), remainingSidecarDigest) &&
        sidecarDigest == remainingSidecarDigest && !store.HasSnapshot() && !owned.snapshot.present && owned.sidecar.present,
        "partial cleanup preserves remaining identity and retry ownership");
    if (lockedIdentity != INVALID_HANDLE_VALUE) ::CloseHandle(lockedIdentity);
    const auto partialRetry = store.DeleteFiles(&owned);
    Check(partialRetry == RecoveryCleanupResult::AlreadyAbsent &&
        !owned.valid && !store.HasSnapshot() && ::GetFileAttributesW(store.ArchiveSidecarPath()) == INVALID_FILE_ATTRIBUTES,
        "partial cleanup removes remaining owned metadata after unlock");

    Check(ownPreviousPair(), "claim recovery before pending cleanup and foreign replacement");
    HANDLE blockedCleanup = ::CreateFileW(store.SnapshotPath() + L".transaction.lock", GENERIC_WRITE, 0,
        nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(blockedCleanup != INVALID_HANDLE_VALUE && store.DeleteFiles(&owned) == RecoveryCleanupResult::Busy,
        "simulate pending cleanup before releasing slot lock");
    if (blockedCleanup != INVALID_HANDLE_VALUE) ::CloseHandle(blockedCleanup);
    Check(writeSnapshot(prepared, "foreign data") && store.ReplacePreparedSnapshot(prepared, store.SnapshotPath()) &&
        store.WriteArchiveLocation(newer), "replace current slot outside the original owner");
    CString foreignDigest, foreignSidecarDigest, actualForeignDigest, actualForeignSidecarDigest;
    Check(FbeRecovery::RecoveryStore::HashSnapshot(store.SnapshotPath(), foreignDigest) && foreignDigest != oldDigest &&
        FbeRecovery::RecoveryStore::HashSnapshot(store.ArchiveSidecarPath(), foreignSidecarDigest), "identify foreign pair");
    Check(!store.ConfirmOwnership(owned) && store.DeleteFiles(&owned) == RecoveryCleanupResult::Foreign,
        "stale cleanup token cannot claim or retire a replaced slot");
    Check(writeSnapshot(prepared, "new owned attempt") && !store.ReplacePreparedSnapshot(prepared, store.SnapshotPath(), &owned),
        "stale owner may not overwrite foreign snapshot");
    FbeRecovery::RecoveryOwnership unowned;
    bool foreignPublished = false;
    Check(!store.ReplacePreparedSnapshot(prepared, store.SnapshotPath(), &unowned) &&
        !store.ReplacePreparedArchiveSnapshot(prepared, store.SnapshotPath(), original, nullptr, foreignPublished, &unowned) &&
        !foreignPublished, "unowned writers cannot overwrite an occupied slot");
    Check(FbeRecovery::RecoveryStore::HashSnapshot(store.SnapshotPath(), actualForeignDigest) && actualForeignDigest == foreignDigest &&
        FbeRecovery::RecoveryStore::HashSnapshot(store.ArchiveSidecarPath(), actualForeignSidecarDigest) && actualForeignSidecarDigest == foreignSidecarDigest &&
        store.ReadArchiveLocation(parsed) && FbeArchiveRecentDocuments::SameIdentity(newer, parsed), "foreign snapshot and archive metadata preserved");
    ::DeleteFileW(prepared);
    Check(store.ReadRestoreCandidate(unowned, parsed, archiveBacked) == RecoveryCandidateResult::Ready &&
        archiveBacked && store.DeleteFiles(&unowned) == RecoveryCleanupResult::Complete && !unowned.valid,
        "only the newly identified recovery can be explicitly retired");

    Check(writeSnapshot(prepared, "abc") && store.ReplacePreparedSnapshot(prepared, store.SnapshotPath(), &unowned) &&
        unowned.valid && unowned.snapshot.present && store.ConfirmOwnership(unowned), "publication claims a previously empty slot");
    Check(store.DeleteFiles(&unowned) == RecoveryCleanupResult::Complete && !unowned.valid && !store.HasSnapshot(),
        "successful cleanup of newly published snapshot");

    // Fail exactly the post-publication pathname-stamp read. The new
    // snapshot is already on disk: a subsequent write must be able to
    // prove ownership and advance, without trusting a foreign file at the path.
    FbeRecovery::RecoveryOwnership pendingOwnership;
    ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_FAILURE", L"ownership-refresh");
    Check(writeSnapshot(prepared, "ordinary A") &&
        !store.ReplacePreparedSnapshot(prepared, store.SnapshotPath(), &pendingOwnership) && pendingOwnership.valid &&
        !::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_FAILURE", nullptr, 0), "ordinary publication stamp fault consumed");
    CString ordinaryDigest, nextDigest;
    Check(store.HashSnapshot(store.SnapshotPath(), ordinaryDigest) && store.ConfirmOwnership(pendingOwnership) &&
        writeSnapshot(prepared, "ordinary B") && store.ReplacePreparedSnapshot(prepared, store.SnapshotPath(), &pendingOwnership) &&
        store.HashSnapshot(store.SnapshotPath(), nextDigest) && nextDigest != ordinaryDigest,
        "ordinary stamp retry advances exact owned generation");
    Check(store.DeleteFiles(&pendingOwnership) == RecoveryCleanupResult::Complete, "ordinary recovered generation cleanup");
    bool archivePublished = false;
    ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_FAILURE", L"ownership-refresh");
    Check(writeSnapshot(prepared, "archive A") && !store.ReplacePreparedArchiveSnapshot(prepared, store.SnapshotPath(), original,
        nullptr, archivePublished, &pendingOwnership) && archivePublished && pendingOwnership.valid &&
        !::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_FAILURE", nullptr, 0) && store.ConfirmOwnership(pendingOwnership),
        "archive publication owns both exact files after stamp fault");
    Check(writeSnapshot(prepared, "archive B") && store.ReplacePreparedArchiveSnapshot(prepared, store.SnapshotPath(), newer,
        nullptr, archivePublished, &pendingOwnership) && store.ReadArchiveLocation(parsed) &&
        FbeArchiveRecentDocuments::SameIdentity(newer, parsed), "archive stamp retry advances snapshot and sidecar together");
    Check(store.DeleteFiles(&pendingOwnership) == RecoveryCleanupResult::Complete, "archive recovered generation cleanup");
    ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_FAILURE", L"ownership-refresh");
    CString pendingDigest, preparedDigest, replacedDigest, preservedDigest;
    const CString pendingPath = store.SnapshotPath();
    const bool pendingPublished = writeSnapshot(prepared, "pending generation") &&
        !store.ReplacePreparedSnapshot(prepared, pendingPath, &pendingOwnership) && pendingOwnership.valid &&
        pendingOwnership.snapshot.retainedFile && !::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_FAILURE", nullptr, 0) &&
        store.ConfirmOwnership(pendingOwnership) && store.HashSnapshot(pendingPath, pendingDigest) &&
        writeSnapshot(prepared, "pending generation") && store.HashSnapshot(prepared, preparedDigest) && preparedDigest == pendingDigest;
    Check(pendingPublished, "pending same-byte fixture has exact retained ownership and independent prepared bytes");
    if (!pendingPublished) return 1;

    // Legacy MoveFileEx can reject replacing an already opened destination
    // even with FILE_SHARE_DELETE. Do not mistake a failed foreign mutation
    // for a stale ownership token. Capture the native result immediately.
    const BOOL replacedOpenTarget = ::MoveFileExW(prepared, pendingPath, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    const DWORD replaceError = replacedOpenTarget ? ERROR_SUCCESS : ::GetLastError();
    printf("foreign same-byte ReplaceExisting success=%d win32-error=%lu\n", replacedOpenTarget != FALSE,
        static_cast<unsigned long>(replaceError));
    CString retiredPath;
    if (!replacedOpenTarget) {
        CString actualPrepared, actualPending;
        const bool sharingBlocked = replaceError == ERROR_ACCESS_DENIED || replaceError == ERROR_SHARING_VIOLATION ||
            replaceError == ERROR_LOCK_VIOLATION;
        const bool blockedSafely = sharingBlocked && store.ConfirmOwnership(pendingOwnership) &&
            store.HashSnapshot(pendingPath, actualPending) && actualPending == pendingDigest &&
            store.HashSnapshot(prepared, actualPrepared) && actualPrepared == preparedDigest;
        Check(blockedSafely, "blocked open-target replacement leaves exact owned snapshot and prepared bytes unchanged");
        if (!blockedSafely) return 1;
        GUID id = {};
        wchar_t token[40] = {};
        if (FAILED(::CoCreateGuid(&id)) || !::StringFromGUID2(id, token, _countof(token))) return 1;
        retiredPath = pendingPath + L".foreign-retired-" + token;
        // Rename the open old object as a source to a unique unused name;
        // there is no open destination to replace. Its retained handle stays
        // alive while an independent same-byte object occupies the slot.
        const BOOL renamedOld = ::MoveFileExW(pendingPath, retiredPath, MOVEFILE_WRITE_THROUGH);
        const DWORD renameError = renamedOld ? ERROR_SUCCESS : ::GetLastError();
        printf("foreign same-byte MoveFileEx-no-replace success=%d win32-error=%lu\n", renamedOld != FALSE,
            static_cast<unsigned long>(renameError));
        const DWORD attributes = ::GetFileAttributesW(pendingPath);
        const DWORD missingError = attributes == INVALID_FILE_ATTRIBUTES ? ::GetLastError() : ERROR_SUCCESS;
        CString retiredDigest;
        const bool retiredExactly = renamedOld && attributes == INVALID_FILE_ATTRIBUTES &&
            (missingError == ERROR_FILE_NOT_FOUND || missingError == ERROR_PATH_NOT_FOUND) &&
            pendingOwnership.snapshot.retainedFile && store.HashSnapshot(retiredPath, retiredDigest) && retiredDigest == pendingDigest;
        Check(retiredExactly, "rename old pending file to a unique retired path without closing its token");
        if (!retiredExactly) return 1;
        const bool sameByteForeignPublished = store.ReplacePreparedSnapshot(prepared, pendingPath);
        Check(sameByteForeignPublished, "publish independent same-byte generation into the actually vacated slot");
        if (!sameByteForeignPublished) return 1;
    }

    FbeRecovery::RecoveryOwnership foreignOwner;
    const auto& originalToken = pendingOwnership.snapshot.information;
    const bool identifiedForeign = store.ReadRestoreCandidate(foreignOwner, parsed, archiveBacked) == RecoveryCandidateResult::Ready &&
        !archiveBacked && foreignOwner.valid && foreignOwner.snapshot.present && store.ConfirmOwnership(foreignOwner) &&
        store.HashSnapshot(pendingPath, replacedDigest) && replacedDigest == pendingDigest &&
        (foreignOwner.snapshot.information.dwVolumeSerialNumber != originalToken.dwVolumeSerialNumber ||
         foreignOwner.snapshot.information.nFileIndexHigh != originalToken.nFileIndexHigh ||
         foreignOwner.snapshot.information.nFileIndexLow != originalToken.nFileIndexLow);
    Check(identifiedForeign, "new same-byte generation has a different native file identity");
    if (!identifiedForeign) return 1;
    const bool foreignRejected = !store.ConfirmOwnership(pendingOwnership) &&
        writeSnapshot(prepared, "must not overwrite") && !store.ReplacePreparedSnapshot(prepared, pendingPath, &pendingOwnership) &&
        store.HashSnapshot(pendingPath, preservedDigest) && preservedDigest == replacedDigest && store.ConfirmOwnership(foreignOwner);
    Check(foreignRejected, "post-publication token never accepts actual foreign same-byte generation");
    if (!foreignRejected) return 1; // Preserve failed fixture and all named objects.
    pendingOwnership = {};
    if (!retiredPath.IsEmpty() && !::DeleteFileW(retiredPath)) return 1;
    ::DeleteFileW(prepared);
    if (store.DeleteFiles(&foreignOwner) != RecoveryCleanupResult::Complete) return 1;

    Check(ownPreviousPair(), "claim previous snapshot before same-content replacement");
    Check(writeSnapshot(prepared, "abc") && store.ReplacePreparedSnapshot(prepared, store.SnapshotPath()) &&
        store.WriteArchiveLocation(original) && previousPair(), "replace slot with identical contents and identity text");
    Check(!store.ConfirmOwnership(owned) && store.DeleteFiles(&owned) == RecoveryCleanupResult::Foreign && previousPair(),
        "same-content foreign replacement is not the former file generation");
    Check(store.ReadRestoreCandidate(unowned, parsed, archiveBacked) == RecoveryCandidateResult::Ready &&
        store.DeleteFiles(&unowned) == RecoveryCleanupResult::Complete, "explicitly claim and retire identical replacement");

    Check(ownPreviousPair() && ::DeleteFileW(store.SnapshotPath()) &&
        writeSnapshot(backupSnapshot, "different backup"), "prepare possible foreign rollback after owned snapshot disappeared");
    Check(store.DeleteFiles(&owned) == RecoveryCleanupResult::Failed && owned.valid && !store.HasSnapshot() &&
        ::GetFileAttributesW(backupSnapshot) != INVALID_FILE_ATTRIBUTES, "pending cleanup must not adopt a newly appeared backup");
    Check(::DeleteFileW(backupSnapshot) && store.DeleteFiles(&owned) == RecoveryCleanupResult::AlreadyAbsent,
        "cleanup can retry after independent backup is removed");
    Check(ownPreviousPair() && ::DeleteFileW(store.SnapshotPath()) &&
        store.DeleteFiles(&owned) == RecoveryCleanupResult::AlreadyAbsent && !owned.valid &&
        ::GetFileAttributesW(store.ArchiveSidecarPath()) == INVALID_FILE_ATTRIBUTES,
        "already-absent snapshot permits cleanup of the matching remaining owned identity");
    struct CrashStage { const wchar_t* name; bool committed; };
    const CrashStage crashStages[] = {
        {L"ordinary-backup-ready", false}, {L"ordinary-sidecar-migrated", false},
        {L"ordinary-after-snapshot", false}, {L"ordinary-marker-committed", true},
        {L"ordinary-sidecar-backup-retired", true}, {L"ordinary-backups-retired", true}
    };
    const CString expectedPath = store.SnapshotPath() + L".crash-expected";
    const CString childPrepared = store.SnapshotPath() + L".crash-prepared";
    for (const bool sameBytes : {false, true}) {
        for (const auto& stage : crashStages) {
            Check(ownPreviousPair(), "archive recovery fixture before ordinary transition crash");
            CString priorSnapshot, priorSidecar, expectedNew, actualSnapshot, actualSidecar;
            const bool preparedForCrash = store.HashSnapshot(store.SnapshotPath(), priorSnapshot) &&
                store.HashSnapshot(store.ArchiveSidecarPath(), priorSidecar) &&
                writeSnapshot(expectedPath, sameBytes ? "abc" : "ordinary new generation") &&
                store.HashSnapshot(expectedPath, expectedNew);
            const bool childTerminated = preparedForCrash && TerminateAtOrdinaryBoundary(argv[2], stage.name, sameBytes);
            Check(childTerminated, "ordinary WAL marker reached and the exact child externally terminated");
            if (!childTerminated) return 1;
            // At the two-sided publication boundary, reproduce a genuine
            // transient sharing failure before accepting the next startup.
            if (!sameBytes && wcscmp(stage.name, L"ordinary-after-snapshot") == 0) {
                CHandle blocked(::CreateFileW(store.SnapshotPath(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
                FbeRecovery::RecoveryOwnership unavailable;
                const bool failed = blocked.m_h != INVALID_HANDLE_VALUE && store.ReadRestoreCandidate(unavailable, parsed, archiveBacked) == RecoveryCandidateResult::Unavailable &&
                    ::GetFileAttributesW(backupSnapshot) != INVALID_FILE_ATTRIBUTES && ::GetFileAttributesW(backupIdentity) != INVALID_FILE_ATTRIBUTES;
                if (blocked.m_h == INVALID_HANDLE_VALUE) blocked.Detach();
                Check(failed, "pending B rollback preserves both backups while current FB2 is locked");
                if (!failed) return 1;
                blocked.Close();
            }
            if (!sameBytes && wcscmp(stage.name, L"ordinary-marker-committed") == 0) {
                HANDLE rawBackup = ::CreateFileW(backupSnapshot, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (rawBackup == INVALID_HANDLE_VALUE) return 1;
                CHandle blocked(rawBackup);
                FbeRecovery::RecoveryOwnership unavailable;
                CString retainedBackup;
                const bool failed = store.ReadRestoreCandidate(unavailable, parsed, archiveBacked) == RecoveryCandidateResult::Unavailable &&
                    store.HashSnapshot(backupSnapshot, retainedBackup) && retainedBackup == priorSnapshot &&
                    ::GetFileAttributesW(store.ArchiveSidecarPath()) != INVALID_FILE_ATTRIBUTES;
                Check(failed, "committed B keeps marker while previous snapshot cannot be retired");
                if (!failed) return 1;
            }
            FbeRecovery::RecoveryOwnership restored;
            const bool ready = store.ReadRestoreCandidate(restored, parsed, archiveBacked) == RecoveryCandidateResult::Ready &&
                store.HashSnapshot(store.SnapshotPath(), actualSnapshot);
            const bool expectedState = stage.committed ?
                (!archiveBacked && actualSnapshot == expectedNew && ::GetFileAttributesW(store.ArchiveSidecarPath()) == INVALID_FILE_ATTRIBUTES) :
                (archiveBacked && actualSnapshot == priorSnapshot && FbeArchiveRecentDocuments::SameIdentity(original, parsed) &&
                    store.HashSnapshot(store.ArchiveSidecarPath(), actualSidecar) && actualSidecar == priorSidecar);
            const bool cleaned = ::GetFileAttributesW(backupSnapshot) == INVALID_FILE_ATTRIBUTES &&
                ::GetFileAttributesW(backupIdentity) == INVALID_FILE_ATTRIBUTES;
            Check(ready && expectedState && cleaned, "ordinary WAL restart recovers A before commit and standalone B after commit");
            if (!ready || !expectedState || !cleaned || failures) return 1;
            if (store.DeleteFiles(&restored) != RecoveryCleanupResult::Complete) return 1;
            // Test-created private files only, after the exact oracle passes.
            ::DeleteFileW(expectedPath);
            ::DeleteFileW(childPrepared);
            ::DeleteFileW(store.ArchiveSidecarPath() + L".tmp");
            printf("ordinary crash boundary %ls / %ls PASS\n", stage.name, sameBytes ? L"same" : L"different");
        }
    }
    const auto definitelyMissing = [](const CString& path) {
        if (::GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) return false;
        const DWORD error = ::GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
    };
    // Crash the real rollback a second time at each restoration rename,
    // instead of treating a manually constructed state as recovery evidence.
    for (const bool restoreIdentity : {false, true}) {
        if (!ownPreviousPair()) return 1;
        CString originalSnapshot, originalSidecar, expectedB, actualB, retainedA, retainedIdentity;
        if (!store.HashSnapshot(store.SnapshotPath(), originalSnapshot) || !store.HashSnapshot(store.ArchiveSidecarPath(), originalSidecar) ||
            !writeSnapshot(expectedPath, "ordinary new generation") || !store.HashSnapshot(expectedPath, expectedB) || expectedB == originalSnapshot) return 1;
        const bool firstCrash = TerminateAtOrdinaryBoundary(argv[2], L"ordinary-after-snapshot", false) &&
            store.HashSnapshot(store.SnapshotPath(), actualB) && actualB == expectedB && definitelyMissing(store.ArchiveSidecarPath()) &&
            store.HashSnapshot(backupSnapshot, retainedA) && retainedA == originalSnapshot &&
            store.HashSnapshot(backupIdentity, retainedIdentity) && retainedIdentity == originalSidecar;
        Check(firstCrash, "first crash leaves actual pending B and exact previous A pair");
        if (!firstCrash) return 1;
        const wchar_t* stage = restoreIdentity ? L"ordinary-rollback-identity-restored" : L"ordinary-rollback-snapshot-restored";
        const bool secondCrash = TerminateAtOrdinaryBoundary(argv[2], stage, false, true);
        CString restoredBeforeRetry, identityBeforeRetry, oldCopy;
        const bool intermediateSnapshot = secondCrash && store.HashSnapshot(store.SnapshotPath(), restoredBeforeRetry) &&
            restoredBeforeRetry == originalSnapshot && store.HashSnapshot(backupSnapshot, oldCopy) && oldCopy == originalSnapshot;
        const bool intermediateIdentity = restoreIdentity ?
            (definitelyMissing(backupIdentity) && store.HashSnapshot(store.ArchiveSidecarPath(), identityBeforeRetry) && identityBeforeRetry == originalSidecar) :
            (definitelyMissing(store.ArchiveSidecarPath()) && store.HashSnapshot(backupIdentity, identityBeforeRetry) && identityBeforeRetry == originalSidecar);
        Check(intermediateSnapshot && intermediateIdentity, "second external termination occurred after the exact native rollback rename");
        if (!intermediateSnapshot || !intermediateIdentity) return 1;
        FbeRecovery::RecoveryOwnership restored;
        CString finalSnapshot, finalIdentity;
        const bool complete = store.ReadRestoreCandidate(restored, parsed, archiveBacked) == RecoveryCandidateResult::Ready &&
            archiveBacked && FbeArchiveRecentDocuments::SameIdentity(original, parsed) && store.ConfirmOwnership(restored) &&
            store.HashSnapshot(store.SnapshotPath(), finalSnapshot) && finalSnapshot == originalSnapshot &&
            store.HashSnapshot(store.ArchiveSidecarPath(), finalIdentity) && finalIdentity == originalSidecar &&
            definitelyMissing(backupSnapshot) && definitelyMissing(backupIdentity);
        Check(complete, "next restart after a repeated rollback crash restores the exact former archive pair");
        if (!complete || failures || store.DeleteFiles(&restored) != RecoveryCleanupResult::Complete) return 1;
        ::DeleteFileW(expectedPath);
        ::DeleteFileW(childPrepared);
        ::DeleteFileW(store.ArchiveSidecarPath() + L".tmp");
        printf("ordinary repeated rollback %ls PASS\n", stage);
    }
    const auto beginCommittedOrdinary = [&]() {
        return ownPreviousPair() && writeSnapshot(expectedPath, "ordinary new generation") &&
            TerminateAtOrdinaryBoundary(argv[2], L"ordinary-marker-committed", false);
    };
    const auto verifyAndCleanCommittedOrdinary = [&]() {
        FbeRecovery::RecoveryOwnership restored;
        CString actual, expected;
        const bool ready = store.ReadRestoreCandidate(restored, parsed, archiveBacked) == RecoveryCandidateResult::Ready &&
            !archiveBacked && store.HashSnapshot(store.SnapshotPath(), actual) && store.HashSnapshot(expectedPath, expected) && actual == expected &&
            definitelyMissing(store.ArchiveSidecarPath()) && definitelyMissing(backupSnapshot) && definitelyMissing(backupIdentity);
        if (!ready || store.DeleteFiles(&restored) != RecoveryCleanupResult::Complete) return false;
        ::DeleteFileW(expectedPath);
        ::DeleteFileW(childPrepared);
        ::DeleteFileW(store.ArchiveSidecarPath() + L".tmp");
        return true;
    };
    // A torn, recognizable prefix must preserve B and both backups until the
    // exact marker can be restored. Legacy numeric sidecar formats remain distinct.
    if (!beginCommittedOrdinary()) return 1;
    CString markerBefore, markerAfter, expectedNew, snapshotBefore, snapshotAfter, previousBefore, previousAfter, sidecarBefore, sidecarAfter;
    if (!store.HashSnapshot(store.ArchiveSidecarPath(), markerBefore) || !store.HashSnapshot(expectedPath, expectedNew) ||
        !store.HashSnapshot(store.SnapshotPath(), snapshotBefore) || !store.HashSnapshot(backupSnapshot, previousBefore) ||
        !store.HashSnapshot(backupIdentity, sidecarBefore)) return 1;
    const wchar_t truncated[] = L"FBE-ordinary-";
    HANDLE rawMarker = ::CreateFileW(store.ArchiveSidecarPath(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (rawMarker == INVALID_HANDLE_VALUE) return 1;
    CHandle tornMarker(rawMarker);
    const DWORD truncatedBytes = static_cast<DWORD>(sizeof(truncated) - sizeof(wchar_t));
    DWORD truncatedWritten = 0;
    if (!::WriteFile(tornMarker, truncated, truncatedBytes, &truncatedWritten, nullptr) || truncatedWritten != truncatedBytes ||
        !::FlushFileBuffers(tornMarker)) return 1;
    tornMarker.Close();
    FbeRecovery::RecoveryOwnership unavailableMarker;
    const bool refusedTornMarker = store.ReadRestoreCandidate(unavailableMarker, parsed, archiveBacked) == RecoveryCandidateResult::Unavailable &&
        store.HashSnapshot(store.SnapshotPath(), snapshotAfter) && snapshotAfter == snapshotBefore &&
        store.HashSnapshot(backupSnapshot, previousAfter) && previousAfter == previousBefore &&
        store.HashSnapshot(backupIdentity, sidecarAfter) && sidecarAfter == sidecarBefore;
    Check(refusedTornMarker, "truncated ordinary marker preserves committed B and both backups");
    if (!refusedTornMarker) return 1;
    WriteSidecar(store.ArchiveSidecarPath(), {CString(L"FBE-ordinary-commit-1"), expectedNew});
    const bool restoredMarker = store.HashSnapshot(store.ArchiveSidecarPath(), markerAfter) && markerAfter == markerBefore && verifyAndCleanCommittedOrdinary();
    Check(restoredMarker, "restoring the exact ordinary marker permits committed B retry");
    if (!restoredMarker || failures) return 1;

    // A recognized marker with a different version, malformed hexadecimal
    // digest or valid-but-wrong digest cannot establish a committed B.
    for (const int invalidKind : {0, 1, 2}) {
        if (!beginCommittedOrdinary()) return 1;
        CString markerHash, bHash, previousHash, previousIdentity, expectedDigest;
        if (!store.HashSnapshot(store.ArchiveSidecarPath(), markerHash) || !store.HashSnapshot(store.SnapshotPath(), bHash) ||
            !store.HashSnapshot(backupSnapshot, previousHash) || !store.HashSnapshot(backupIdentity, previousIdentity) ||
            !store.HashSnapshot(expectedPath, expectedDigest) || expectedDigest.GetLength() != 64 || bHash != expectedDigest) return 1;
        CString badDigest = expectedDigest;
        if (invalidKind == 1) badDigest.SetAt(0, L'g');
        if (invalidKind == 2) badDigest.SetAt(0, badDigest[0] == L'0' ? L'1' : L'0');
        WriteSidecar(store.ArchiveSidecarPath(), {CString(invalidKind == 0 ? L"FBE-ordinary-commit-2" : L"FBE-ordinary-commit-1"), badDigest});
        CString badMarker, badMarkerAfter, bAfter, invalidMarkerPreviousAfter, previousIdentityAfter;
        if (!store.HashSnapshot(store.ArchiveSidecarPath(), badMarker) || badMarker == markerHash) return 1;
        FbeRecovery::RecoveryOwnership unavailable;
        const bool refused = store.ReadRestoreCandidate(unavailable, parsed, archiveBacked) == RecoveryCandidateResult::Unavailable &&
            store.HashSnapshot(store.ArchiveSidecarPath(), badMarkerAfter) && badMarkerAfter == badMarker &&
            store.HashSnapshot(store.SnapshotPath(), bAfter) && bAfter == bHash &&
            store.HashSnapshot(backupSnapshot, invalidMarkerPreviousAfter) && invalidMarkerPreviousAfter == previousHash &&
            store.HashSnapshot(backupIdentity, previousIdentityAfter) && previousIdentityAfter == previousIdentity;
        Check(refused, "unknown version or malformed/mismatched marker digest preserves B and both A backups exactly");
        if (!refused) return 1;
        WriteSidecar(store.ArchiveSidecarPath(), {CString(L"FBE-ordinary-commit-1"), expectedDigest});
        CString restoredHash;
        const bool retry = store.HashSnapshot(store.ArchiveSidecarPath(), restoredHash) && restoredHash == markerHash && verifyAndCleanCommittedOrdinary();
        Check(retry, "exact marker repair restores the committed B cleanup path");
        if (!retry || failures) return 1;
        printf("ordinary invalid marker kind %d PASS\n", invalidKind);
    }

    for (const bool retainIdentity : {true, false}) {
        if (!beginCommittedOrdinary()) return 1;
        const CString& heldPath = retainIdentity ? backupIdentity : backupSnapshot;
        HANDLE rawBackup = ::CreateFileW(heldPath, FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (rawBackup == INVALID_HANDLE_VALUE) return 1;
        CHandle competing(rawBackup);
        FbeRecovery::RecoveryOwnership observed;
        const auto result = store.ReadRestoreCandidate(observed, parsed, archiveBacked);
        FILE_STANDARD_INFO heldInfo = {};
        const bool haveInfo = ::GetFileInformationByHandleEx(competing, FileStandardInfo, &heldInfo,
            static_cast<DWORD>(sizeof(heldInfo))) != FALSE;
        const bool backupGone = definitelyMissing(heldPath);
        const bool markerPresent = ::GetFileAttributesW(store.ArchiveSidecarPath()) != INVALID_FILE_ATTRIBUTES;
        const bool deferred = result == RecoveryCandidateResult::Unavailable && markerPresent;
        const bool completed = result == RecoveryCandidateResult::Ready && !archiveBacked && backupGone &&
            !markerPresent && definitelyMissing(backupSnapshot) && definitelyMissing(backupIdentity);
        // Filesystems can remove the directory entry immediately despite the
        // retained object. Either that observation or actual DeletePending is
        // required. A non-retired pathname must never coexist with a lost marker.
        const bool transitionSafe = haveInfo && (heldInfo.DeletePending || backupGone) && (deferred || completed) &&
            (backupGone || (deferred && (!retainIdentity || !definitelyMissing(backupSnapshot))));
        Check(transitionSafe, "competing share-delete handle cannot retire ordinary marker before backup path");
        if (!transitionSafe) return 1;
        competing.Close();
        const bool committedAfterRelease = verifyAndCleanCommittedOrdinary();
        Check(committedAfterRelease, "ordinary commit resolves to standalone B after competing handle release");
        if (!committedAfterRelease || failures) return 1;
        printf("ordinary retained backup %ls / %ls PASS\n", retainIdentity ? L"identity" : L"snapshot", backupGone ? L"name absent" : L"delete pending");
    }
    // A real retained post-publication token can pin the committed marker
    // after another instance retires its name. Synchronize at the actual
    // native commit, block backup retirement with a real sharing handle and
    // let that cleanup run. Then release the blocker and invoke an independent
    // process through ReadRestoreCandidate while the owner's handles remain.
    for (const bool cleanupOwner : {false, true}) {
        if (!ownPreviousPair()) return 1;
        CString originalDigest, expectedB, actualB, retainedBackup, markerDigest, expectedMarker;
        if (!store.HashSnapshot(store.SnapshotPath(), originalDigest) || !writeSnapshot(prepared, "owned marker B") ||
            !store.HashSnapshot(prepared, expectedB) || expectedB == originalDigest) return 1;
        GUID id = {};
        wchar_t token[40] = {};
        if (FAILED(::CoCreateGuid(&id)) || !::StringFromGUID2(id, token, _countof(token))) return 1;
        CString arrivedName, releaseName;
        arrivedName.Format(L"Local\\FbeRecoveryCleanup-%s-arrived", token);
        releaseName.Format(L"Local\\FbeRecoveryCleanup-%s-release", token);
        CHandle arrived(::CreateEventW(nullptr, TRUE, FALSE, arrivedName));
        const DWORD arrivedError = ::GetLastError();
        CHandle release(::CreateEventW(nullptr, TRUE, FALSE, releaseName));
        const DWORD releaseError = ::GetLastError();
        if (!arrived || !release || arrivedError == ERROR_ALREADY_EXISTS || releaseError == ERROR_ALREADY_EXISTS) return 1;
        if (!::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_FAILURE", L"ownership-refresh") ||
            !::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_CLEANUP_SYNC", L"1") ||
            !::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_CRASH_ARRIVED", arrivedName) ||
            !::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_CRASH_RELEASE", releaseName)) return 1;
        CHandle blockedBackup;
        DWORD waitResult = WAIT_FAILED, lockError = ERROR_SUCCESS;
        BOOL resumed = FALSE;
        std::thread blocker([&]() {
            waitResult = ::WaitForSingleObject(arrived, 20000);
            if (waitResult == WAIT_OBJECT_0) {
                HANDLE rawBackup = ::CreateFileW(backupSnapshot, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (rawBackup == INVALID_HANDLE_VALUE) lockError = ::GetLastError();
                else blockedBackup.Attach(rawBackup);
            }
            resumed = ::SetEvent(release);
        });
        bool reportedFailure = false, threw = false;
        try { reportedFailure = !store.ReplacePreparedSnapshot(prepared, store.SnapshotPath(), &owned); }
        catch (...) { threw = true; }
        blocker.join();
        const bool syncConsumed = !::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_CLEANUP_SYNC", nullptr, 0);
        const bool refreshConsumed = !::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_FAILURE", nullptr, 0);
        ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_CLEANUP_SYNC", nullptr);
        ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_FAILURE", nullptr);
        ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_CRASH_ARRIVED", nullptr);
        ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_CRASH_RELEASE", nullptr);
        const bool actualBlock = !threw && reportedFailure && syncConsumed && refreshConsumed && waitResult == WAIT_OBJECT_0 &&
            lockError == ERROR_SUCCESS && blockedBackup && resumed;
        printf("ordinary retained marker setup wait=%lu lock-error=%lu resumed=%d refresh-consumed=%d\n",
            static_cast<unsigned long>(waitResult), static_cast<unsigned long>(lockError), resumed != FALSE, refreshConsumed);
        Check(actualBlock, "real backup-sharing blocker acquired before native cleanup and post-refresh fault consumed");
        if (!actualBlock) return 1;
        WriteSidecar(expectedPath, {CString(L"FBE-ordinary-commit-1"), expectedB});
        BY_HANDLE_FILE_INFORMATION bIdentity = {}, markerIdentity = {};
        const bool pendingB = owned.valid && owned.snapshot.retainedFile && owned.sidecar.retainedFile &&
            ::GetFileInformationByHandle(owned.snapshot.retainedFile->m_h, &bIdentity) &&
            ::GetFileInformationByHandle(owned.sidecar.retainedFile->m_h, &markerIdentity) && store.ConfirmOwnership(owned) &&
            store.HashSnapshot(store.SnapshotPath(), actualB) && actualB == expectedB &&
            store.HashSnapshot(backupSnapshot, retainedBackup) && retainedBackup == originalDigest && definitelyMissing(backupIdentity) &&
            store.HashSnapshot(store.ArchiveSidecarPath(), markerDigest) && store.HashSnapshot(expectedPath, expectedMarker) && markerDigest == expectedMarker;
        Check(pendingB, "owned pending ordinary B pins exact committed marker and blocked old snapshot backup");
        if (!pendingB || failures) return 1;
        blockedBackup.Close();
        DWORD childExit = 0;
        const bool childFinished = RunOrdinaryRetirementChild(argv[2], childExit);
        FILE_STANDARD_INFO markerStandard = {};
        const bool markerInfo = ::GetFileInformationByHandleEx(owned.sidecar.retainedFile->m_h, FileStandardInfo,
            &markerStandard, static_cast<DWORD>(sizeof(markerStandard))) != FALSE;
        const bool markerGone = definitelyMissing(store.ArchiveSidecarPath());
        HANDLE rawB = ::CreateFileW(store.SnapshotPath(), FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (rawB == INVALID_HANDLE_VALUE) return 1;
        CHandle currentB(rawB);
        BY_HANDLE_FILE_INFORMATION currentBIdentity = {};
        const bool sameB = ::GetFileInformationByHandle(currentB, &currentBIdentity) &&
            currentBIdentity.dwVolumeSerialNumber == bIdentity.dwVolumeSerialNumber &&
            currentBIdentity.nFileIndexHigh == bIdentity.nFileIndexHigh && currentBIdentity.nFileIndexLow == bIdentity.nFileIndexLow;
        currentB.Close();
        printf("ordinary competing retirement child=%lu marker-info=%d delete-pending=%d name-absent=%d\n",
            static_cast<unsigned long>(childExit), markerInfo, markerStandard.DeletePending != FALSE, markerGone);
        const bool competingRetired = childFinished && markerInfo && (markerStandard.DeletePending || markerGone) &&
            ((childExit == 20 && markerGone) || (childExit == 21 && markerStandard.DeletePending)) &&
            definitelyMissing(backupSnapshot) && definitelyMissing(backupIdentity) && sameB &&
            store.HashSnapshot(store.SnapshotPath(), actualB) && actualB == expectedB;
        Check(competingRetired, "independent process really retires marker while old token pins it and B remains the same object");
        if (!competingRetired) return 1;
        if (cleanupOwner) {
            const bool cleaned = store.DeleteFiles(&owned) == RecoveryCleanupResult::Complete && !owned.valid &&
                definitelyMissing(store.SnapshotPath()) && definitelyMissing(store.ArchiveSidecarPath());
            Check(cleaned, "owner cleanup releases its delete-pending marker token and retires only its exact B");
            if (!cleaned) return 1;
        } else {
            CString expectedC, actualC;
            const bool advanced = writeSnapshot(prepared, "owner generation C") && store.HashSnapshot(prepared, expectedC) &&
                store.ReplacePreparedSnapshot(prepared, store.SnapshotPath(), &owned) && owned.valid &&
                !owned.snapshot.retainedFile && !owned.sidecar.retainedFile && store.ConfirmOwnership(owned) &&
                store.HashSnapshot(store.SnapshotPath(), actualC) && actualC == expectedC && actualC != expectedB &&
                definitelyMissing(store.ArchiveSidecarPath()) && definitelyMissing(backupSnapshot) && definitelyMissing(backupIdentity) &&
                (owned.snapshot.information.dwVolumeSerialNumber != bIdentity.dwVolumeSerialNumber ||
                 owned.snapshot.information.nFileIndexHigh != bIdentity.nFileIndexHigh || owned.snapshot.information.nFileIndexLow != bIdentity.nFileIndexLow);
            Check(advanced, "owner publication releases delete-pending marker and commits exact next generation C");
            if (!advanced || store.DeleteFiles(&owned) != RecoveryCleanupResult::Complete) return 1;
        }
        ::DeleteFileW(expectedPath);
        printf("ordinary retained marker owner %ls PASS\n", cleanupOwner ? L"cleanup" : L"publication");
    }
    store.DeleteFiles();
    ::RemoveDirectoryW(directory.c_str());
    if (failures) { fprintf(stderr, "%d checks failed\n", failures); return 1; }
    puts("Archive metadata numeric regression passed.");
    return 0;
}
