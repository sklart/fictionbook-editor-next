#include "../../src/fbe/stdafx.h"
#include "../../src/fbe/settings/ProfileArchive.h"

#include <archive.h>
#include <archive_entry.h>
#include <cstdio>
#include <memory>
#include <stdexcept>

namespace {

void Require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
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
    Require(argc == 2, "expected isolated output directory");
    const CString root(argv[1]);
    const CString good = root + L"\\profile.zip";
    const CString bad = root + L"\\invalid.zip";
    const FbeProfile::Archive expected{L"3.0.12", {
        {L"Scripts/Подпапка/Книга.js", {'A', 'B'}},
        {L"Settings/Toolbars.xml", {'<', 'T', '/', '>'}},
        {L"Dictionaries/empty.dic", {}}
    }};
    Require(SUCCEEDED(FbeProfile::WriteArchive(good, expected, false)), "write profile");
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
} catch (const std::exception& error) {
    fprintf(stderr, "%s\n", error.what());
    return 1;
}
