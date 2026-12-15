#include "../../src/fbe/stdafx.h"
#include "../../src/fbe/settings/ProfileArchive.h"
#include "../../src/fbe/settings/ProfileFiles.h"

#include <archive.h>
#include <archive_entry.h>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <thread>

namespace {

void Require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

namespace Files = FbeProfile::ProfileFiles;
namespace fs = std::filesystem;

template<class Operation>
bool Refused(Operation operation)
{
    try { operation(); }
    catch (const _com_error&) { return true; }
    return false;
}

void WriteByte(HANDLE file, char value)
{
    DWORD written = 0;
    Require(::WriteFile(file, &value, 1, &written, nullptr) && written == 1, "write staged byte");
}

char ReadByte(HANDLE file)
{
    DWORD count = 0;
    char value = 0;
    Require(file && ::ReadFile(file, &value, 1, &count, nullptr) && count == 1, "read original byte");
    return value;
}

void VerifyRollbackReport(const fs::path& root)
{
    const auto destination = root / L"reported" / L"original.dat";
    const auto value = [](const fs::path& path) { return ReadByte(Files::Find(path, GENERIC_READ, FILE_SHARE_READ).get()); };
    FbeProfile::RollbackReport report;
    {
        Files::Transaction seed;
        WriteByte(seed.Stage(destination, true), 'N');
        seed.Commit({}, &report);
    }
    Require(report.empty(), "successful transaction has no rollback report");
    Require(Refused([&] {
        Files::Transaction transaction;
        transaction.Remove(destination);
        transaction.Commit([](const fs::path&, HANDLE) { CheckError(E_FAIL); }, &report);
    }), "transaction rejects unverifiable original");
    Require(report.empty() && value(destination) == 'N', "successful rollback produces no issue");

    const Files::Directory directory(destination.parent_path());
    Require(Refused([&] {
        Files::Transaction transaction;
        transaction.Remove(destination);
        transaction.Commit([&](const fs::path&, HANDLE original) {
            Require(ReadByte(original) == 'N', "original retained until acceptance");
            const auto occupied = directory.Open(destination.filename().native(), GENERIC_WRITE, 0, FILE_CREATE);
            WriteByte(occupied.get(), 'C');
            CheckError(HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH));
        }, &report);
    }), "rejected transaction leaves a recoverable original when the name is occupied");
    Require(report.size() == 1 && report[0].destination == destination &&
        report[0].backup.parent_path() == destination.parent_path() && report[0].backup != destination,
        "incomplete rollback reports the actual backup and original paths");
    Require(value(report[0].backup) == 'N' && value(destination) == 'C', "reported backup and occupied file remain intact");
    puts("Profile rollback report: original and actual recovery copy verified after rollback refusal.");
}

void VerifyProfileTransactions(const fs::path& root)
{
    const auto managed = root / L"managed";
    const auto outside = root / L"external" / L"outside.dat";
    const auto first = managed / L"first.dat";
    const auto second = managed / L"second.dat";
    {
        Files::Transaction seed;
        WriteByte(seed.Stage(outside, true), 'E');
        WriteByte(seed.Stage(first, true), 'A');
        WriteByte(seed.Stage(second, true), 'B');
        seed.Commit();
    }
    const auto value = [](const fs::path& path) { return ReadByte(Files::Find(path, GENERIC_READ, FILE_SHARE_READ).get()); };
    const Files::Directory directory(managed);
    Require(!::MoveFileExW(managed.c_str(), (root / L"renamed").c_str(), 0), "checked directory is held against ordinary rename");
    Require(Refused([&] { (void)directory.Open(L"../outside.dat", FILE_READ_ATTRIBUTES, FILE_SHARE_READ); }),
        "checked directory accepts only a single leaf");
    Require(Refused([&] { (void)Files::Find(managed, GENERIC_READ, FILE_SHARE_READ); }),
        "directories are not profile files");

    Require(Refused([&] {
        Files::Transaction transaction;
        WriteByte(transaction.Stage(first, false), 'X');
        transaction.Remove(second);
        transaction.Commit([&](const fs::path& path, HANDLE original) {
            Require(ReadByte(original) == (path == first ? 'A' : 'B'), "verification uses the original object");
            if (path == second) CheckError(HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH));
        });
    }), "a rejected original aborts the transaction");
    Require(value(first) == 'A' && value(second) == 'B' && value(outside) == 'E', "rollback restores original data");
    {
        Files::Transaction transaction;
        WriteByte(transaction.Stage(first, false), 'N');
        transaction.Remove(second);
        transaction.Commit();
    }
    Require(value(first) == 'N' && !Files::Find(second, FILE_READ_ATTRIBUTES, FILE_SHARE_READ) && value(outside) == 'E',
        "commit replaces and deletes only verified entries");
    for (const auto& entry : fs::directory_iterator(managed))
        Require(entry.path().extension() != L".tmp", "staged files and successful backups are cleaned up");

    auto longDirectory = root / L"long";
    for (int level = 0; level < 4; ++level) longDirectory /= std::wstring(65, L'a');
    const auto longPath = longDirectory / L"profile.dat";
    Require(longPath.native().size() > MAX_PATH, "exercise extended paths");
    {
        Files::Transaction transaction;
        WriteByte(transaction.Stage(longPath, true), 'L');
        transaction.Commit();
    }
    Require(value(longPath) == 'L', "read and write a long profile path");
    puts("Profile files: checked leaf, original verification, rollback, cleanup, external file and long path passed.");
}

void VerifyCleanupRefusal(const fs::path& root)
{
    const auto destination = root / L"cleanup" / L"original.dat";
    {
        Files::Transaction seed;
        WriteByte(seed.Stage(destination, true), 'O');
        Require(seed.Commit().empty(), "a new file has no backup to clean");
    }
    FbeProfile::RollbackReport rollback;
    Files::CleanupReport cleanup;
    {
        const auto attributes = Files::Find(destination, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_DELETE);
        Require(!!attributes, "retain a metadata-only handle to the original");
        FILE_BASIC_INFO basic = {};
        Require(::GetFileInformationByHandleEx(attributes.get(), FileBasicInfo, &basic, sizeof(basic)), "read original attributes");
        FILE_BASIC_INFO readOnly = basic;
        readOnly.FileAttributes = FILE_ATTRIBUTE_READONLY;

        Files::Transaction transaction;
        WriteByte(transaction.Stage(destination, false), 'R');
        cleanup = transaction.Commit([&](const fs::path&, HANDLE original) {
            Require(ReadByte(original) == 'O', "original is retained during installation");
            Require(::SetFileInformationByHandle(attributes.get(), FileBasicInfo, &readOnly, sizeof(readOnly)),
                "make the retained backup undeletable through its handle");
        }, &rollback);
        Require(::SetFileInformationByHandle(attributes.get(), FileBasicInfo, &basic, sizeof(basic)), "restore original attributes");
    }

    Require(rollback.empty(), "a committed replacement requires no rollback");
    Require(cleanup.size() == 1 && cleanup.front().error != ERROR_SUCCESS &&
        cleanup.front().backup.parent_path() == destination.parent_path() && cleanup.front().backup != destination,
        "cleanup errors identify the actual retained backup separately from rollback");
    const auto value = [](const fs::path& path) {
        return ReadByte(Files::Find(path, GENERIC_READ, FILE_SHARE_READ).get());
    };
    Require(value(destination) == 'R' && value(cleanup.front().backup) == 'O',
        "the committed replacement and the original backup both survive");
    std::printf("Profile committed with retained backup and Win32 cleanup error %lu.\n", cleanup.front().error);
}

void VerifyDirectoryAndStagingFailures(const fs::path& root)
{
    const auto managed = root / L"held-directory";
    const auto original = managed / L"profile.dat";
    const auto displaced = root / L"displaced-directory";
    {
        Files::Transaction seed;
        WriteByte(seed.Stage(original, true), 'N');
        seed.Commit();
    }

    DWORD renameError = ERROR_SUCCESS;
    {
        Files::Transaction transaction;
        WriteByte(transaction.Stage(original, false), 'C');
        transaction.Commit([&](const fs::path&, HANDLE backup) {
            Require(ReadByte(backup) == 'N', "verification keeps the original accessible");
            std::thread concurrentRename([&] {
                if (!::MoveFileExW(managed.c_str(), displaced.c_str(), 0)) renameError = ::GetLastError();
            });
            concurrentRename.join();
            Require(renameError != ERROR_SUCCESS, "the held directory cannot be moved while committing");
        });
    }

    Require(Refused([&] {
        Files::Transaction interrupted;
        WriteByte(interrupted.Stage(original, false), 'X');
        CheckError(HRESULT_FROM_WIN32(ERROR_DISK_FULL));
    }), "simulated staging failure after partial write");
    Require(ReadByte(Files::Find(original, GENERIC_READ, FILE_SHARE_READ).get()) == 'C' && !fs::exists(displaced),
        "staging failure and rename refusal preserve the successfully committed file");
    for (const auto& entry : fs::directory_iterator(managed))
        Require(entry.path().extension() != L".tmp", "partial staging is cleaned up");

    {
        Files::Transaction retry;
        WriteByte(retry.Stage(original, false), 'R');
        Require(retry.Commit().empty(), "a new transaction can commit after interrupted staging");
    }
    Require(ReadByte(Files::Find(original, GENERIC_READ, FILE_SHARE_READ).get()) == 'R',
        "retry installs the intended profile file");

    const auto junction = root / L"linked-directory";
    const auto outside = root / L"junction-target" / L"outside.dat";
    const DWORD attributes = ::GetFileAttributesW(junction.c_str());
    Require(attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT),
        "the native fixture includes a directory reparse point");
    {
        Files::Transaction seed;
        WriteByte(seed.Stage(outside, true, Files::DirectoryMode::Existing), 'E');
        seed.Commit();
    }
    Require(Refused([&] { (void)Files::Directory{junction}; }), "profile directories reject a reparse point");
    Require(Refused([&] {
        Files::Transaction transaction;
        (void)transaction.Stage(junction / L"outside.dat", false);
    }), "staging rejects the linked directory before opening its target");
    Require(ReadByte(Files::Find(outside, GENERIC_READ, FILE_SHARE_READ).get()) == 'E',
        "the synthetic external file is unchanged");
    puts("Profile directory handle, reparse refusal, interrupted staging and retry verified.");
}

std::vector<std::wstring> ZipPaths(const CString& path)
{
    std::unique_ptr<archive, decltype(&archive_read_free)> reader(archive_read_new(), archive_read_free);
    Require(reader && archive_read_support_format_zip(reader.get()) == ARCHIVE_OK &&
        archive_read_open_filename_w(reader.get(), path, 10240) == ARCHIVE_OK, "read ZIP inventory");
    std::vector<std::wstring> names;
    archive_entry* entry = nullptr;
    int status = ARCHIVE_OK;
    while ((status = archive_read_next_header(reader.get(), &entry)) == ARCHIVE_OK)
        names.emplace_back(archive_entry_pathname_w(entry));
    Require(status == ARCHIVE_EOF, "ZIP inventory complete");
    return names;
}

void WriteFixture(const CString& path, const char* manifest, const char* leaf, bool symlink = false)
{
    std::unique_ptr<archive, decltype(&archive_write_free)> writer(archive_write_new(), archive_write_free);
    Require(writer && archive_write_set_format_zip(writer.get()) == ARCHIVE_OK &&
        archive_write_open_filename_w(writer.get(), path) == ARCHIVE_OK, "fixture ZIP open");
    const auto write = [&](const char* name, const char* text, bool link) {
        std::unique_ptr<archive_entry, decltype(&archive_entry_free)> entry(archive_entry_new(), archive_entry_free);
        Require(entry != nullptr, "fixture entry");
        archive_entry_set_pathname(entry.get(), name);
        archive_entry_set_filetype(entry.get(), link ? AE_IFLNK : AE_IFREG);
        archive_entry_set_perm(entry.get(), 0600);
        archive_entry_set_size(entry.get(), link ? 0 : static_cast<la_int64_t>(strlen(text)));
        if (link) archive_entry_set_symlink(entry.get(), "../../outside.js");
        Require(archive_write_header(writer.get(), entry.get()) == ARCHIVE_OK &&
            (link || archive_write_data(writer.get(), text, strlen(text)) == static_cast<la_ssize_t>(strlen(text))) &&
            archive_write_finish_entry(writer.get()) == ARCHIVE_OK, "fixture ZIP entry");
    };
    write("manifest.json", manifest, false);
    write(leaf, "A", symlink);
    Require(archive_write_close(writer.get()) == ARCHIVE_OK, "fixture ZIP close");
}

}

int wmain(int argc, wchar_t** argv)
try {
    Require(argc == 2 || (argc == 3 && std::wstring_view(argv[2]) == L"--rollback-report"),
        "expected isolated output directory and optional --rollback-report");
    const CString root(argv[1]);
    VerifyRollbackReport(root.GetString());
    if (argc == 3) return 0;
    VerifyProfileTransactions(root.GetString());
    VerifyCleanupRefusal(root.GetString());
    VerifyDirectoryAndStagingFailures(root.GetString());
    const CString good = root + L"\\profile.zip";
    const CString bad = root + L"\\invalid.zip";
    const FbeProfile::Archive expected{L"3.0.12", {
        {L"Scripts/Подпапка/Книга.js", {'A', 'B'}},
        {L"Settings/Toolbars.xml", {'<', 'T', '/', '>'}},
        {L"Dictionaries/empty.dic", {}}
    }};
    const auto writeResult = FbeProfile::WriteArchive(good, expected, false);
    if (FAILED(writeResult)) std::fprintf(stderr, "WriteArchive HRESULT 0x%08lX\n", static_cast<unsigned long>(writeResult));
    Require(SUCCEEDED(writeResult), "write profile");
    Require(FAILED(FbeProfile::WriteArchive(good, expected, false)), "overwrite without consent");
    Require(SUCCEEDED(FbeProfile::WriteArchive(good, expected, true)), "overwrite with consent");
    FbeProfile::Archive read;
    Require(SUCCEEDED(FbeProfile::ReadArchive(good, read)), "read profile");
    Require(read.editorVersion == expected.editorVersion && read.files.size() == expected.files.size(), "manifest values");
    for (size_t i = 0; i < read.files.size(); ++i)
        Require(read.files[i].path == expected.files[i].path && read.files[i].bytes == expected.files[i].bytes, "file round trip");
    for (const wchar_t* name : {L"Scripts/../outside.js", L"Scripts/CON.js", L"Scripts/file.js:other",
        L"Scripts/. /file.js", L"Scripts/nested/editor.exe", L"Scripts/other.dll", L"../manifest.json"})
        Require(FbeProfile::EntryComponent(name) == FbeProfile::Component::Invalid, "unsafe entry classification");
    auto collision = expected;
    collision.files.push_back({L"Scripts/Подпапка/книга.JS", {}});
    Require(FAILED(FbeProfile::WriteArchive(bad, collision, false)), "Windows case collision");

    constexpr char validManifest[] = R"({"formatVersion":1,"fbeVersion":"3.0.12","components":["scripts"],
        "files":[{"path":"Scripts/book.js","sha256":"559aead08264d5795d3909718cdd05abd49572e84fe55590eef31a88a08fdffd"}]})";
    WriteFixture(bad, validManifest, "Scripts/book.js");
    Require(SUCCEEDED(FbeProfile::ReadArchive(bad, read)), "independently authored manifest");
    WriteFixture(bad, validManifest, "Scripts/../../book.js");
    Require(FAILED(FbeProfile::ReadArchive(bad, read)), "unsafe archive path");
    WriteFixture(bad, validManifest, "Scripts/book.js", true);
    Require(FAILED(FbeProfile::ReadArchive(bad, read)), "symlink in archive");
    constexpr char badManifest[] = R"({"formatVersion":1,"fbeVersion":"3.0.12","components":["scripts"],
        "files":[{"path":"Scripts/book.js","sha256":"0"}]})";
    WriteFixture(bad, badManifest, "Scripts/book.js");
    Require(FAILED(FbeProfile::ReadArchive(bad, read)), "modified checksum");
    Require(read.files.size() == 1 && read.files[0].bytes.size() == 1 && read.files[0].bytes[0] == 'A',
        "failed import changed the previous result");
    FbeProfile::Archive cards{L"3.0.12", {
        {L"ScriptCards/one.json", {'A'}}, {L"ScriptCards/two.json", {'A'}},
        {L"ScriptCards/orphan.json", {'A'}}, {L"ScriptCards/different.json", {'B'}}
    }};
    cards.contentAddressedCards = true;
    cards.cardBindings = {
        {L"ScriptCards/one.json", L"first/duplicate.js", L"uid-one"},
        {L"ScriptCards/two.json", L"second/duplicate.js", L"uid-two"},
        {L"ScriptCards/different.json", L"third/duplicate.js", L"uid-three"},
        {L"ScriptCards/different.json", L"other.js", L""}
    };
    Require(SUCCEEDED(FbeProfile::WriteArchive(good, cards, true)), "write content-addressed cards");
    const auto paths = ZipPaths(good);
    Require(paths.size() == 3 && paths[0] == L"manifest.json" &&
        paths[1].rfind(L"ScriptCards/_objects/", 0) == 0 &&
        paths[2].rfind(L"ScriptCards/_objects/", 0) == 0 && paths[1] != paths[2], "two unique physical card objects");
    Require(SUCCEEDED(FbeProfile::ReadArchive(good, read)) && read.contentAddressedCards &&
        read.cardBindings.size() == 4 && read.files.size() == 4, "all stores and bindings reconstructed");
    for (const auto& file : cards.files) {
        const auto match = std::find_if(read.files.begin(), read.files.end(), [&](const auto& item) { return item.path == file.path; });
        Require(match != read.files.end() && match->bytes == file.bytes, "orphan or original storage lost");
    }
    for (const auto& link : cards.cardBindings) {
        const auto match = std::find_if(read.cardBindings.begin(), read.cardBindings.end(), [&](const auto& item) {
            return item.storedPath == link.storedPath && item.scriptPath == link.scriptPath && item.uid == link.uid;
        });
        Require(match != read.cardBindings.end(), "script binding lost");
    }
    cards.cardBindings[0].scriptPath = L"../outside.js";
    Require(FAILED(FbeProfile::WriteArchive(bad, cards, true)), "unsafe binding rejected on write");
    constexpr char unsafeCard[] = R"({"formatVersion":2,"fbeVersion":"3.0.12","components":["script-identity"],
      "files":[{"path":"ScriptCards/_objects/559aead08264d5795d3909718cdd05abd49572e84fe55590eef31a88a08fdffd.json","sha256":"559aead08264d5795d3909718cdd05abd49572e84fe55590eef31a88a08fdffd"}],
      "cards":[{"file":"ScriptCards/_objects/559aead08264d5795d3909718cdd05abd49572e84fe55590eef31a88a08fdffd.json","storedPath":"ScriptCards/book.json","scriptPath":"../outside.js"}]})";
    WriteFixture(bad, unsafeCard, "ScriptCards/_objects/559aead08264d5795d3909718cdd05abd49572e84fe55590eef31a88a08fdffd.json");
    Require(FAILED(FbeProfile::ReadArchive(bad, read)), "unsafe binding rejected on read");

    puts("Profile ZIP: v1 compatibility, v2 deduplication and bindings, checksums and unsafe archive rejection passed.");
    return 0;
} catch (const _com_error& error) {
    std::fprintf(stderr, "Profile file HRESULT 0x%08lX\n", static_cast<unsigned long>(error.Error()));
    return 1;
} catch (const std::exception& error) {
    fprintf(stderr, "%s\n", error.what());
    return 1;
}
