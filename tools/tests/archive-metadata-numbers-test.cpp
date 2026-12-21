#include "../../src/fbe/stdafx.h"
#include "../../src/fbe/document/ArchiveRecentDocuments.h"
#include "../../src/fbe/recovery/RecoveryStore.h"
#include "../../src/common/DeploymentContext.h"
#include <limits>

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
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 3 || wcscmp(argv[1], L"--installed") != 0) return 2;
    ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_MODE", L"1");
    ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_SETTINGS_DIRECTORY", argv[2]);
    const std::wstring directory = DeploymentContext::RecoveryDirectory();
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
    ::RemoveDirectoryW(directory.c_str());
    if (failures) { fprintf(stderr, "%d checks failed\n", failures); return 1; }
    puts("Archive metadata numeric regression passed.");
    return 0;
}
