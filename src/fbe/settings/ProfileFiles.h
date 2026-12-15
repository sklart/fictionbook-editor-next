#pragma once

#include "ProfileArchive.h"
#include "../../common/DiagnosticLog.h"
#include <winternl.h>
#include <climits>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string_view>
#include <vector>

namespace FbeProfile {
namespace ProfileFiles {

struct CloseHandle {
    void operator()(HANDLE handle) const noexcept { ::CloseHandle(handle); }
};
using Handle = std::unique_ptr<void, CloseHandle>;

inline void CheckWin32(BOOL success)
{
    if (!success) CheckError(HRESULT_FROM_WIN32(::GetLastError()));
}

inline bool Missing(HRESULT error)
{
    return error == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) || error == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);
}

inline BY_HANDLE_FILE_INFORMATION Information(HANDLE file, bool directory)
{
    BY_HANDLE_FILE_INFORMATION info = {};
    CheckWin32(::GetFileInformationByHandle(file, &info));
    if ((info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
        !!(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != directory)
        CheckError(HRESULT_FROM_WIN32(ERROR_INVALID_DATA));
    return info;
}

inline void CheckLeaf(std::wstring_view name)
{
    if (name.empty() || name == L"." || name == L".." || name.size() > USHRT_MAX / sizeof(wchar_t) ||
        name.find_first_of(L"\\/:") != name.npos || name.find(L'\0') != name.npos)
        CheckError(HRESULT_FROM_WIN32(ERROR_INVALID_NAME));
}

template<class Function>
Function FindNativeFunction(const char* name)
{
    const FARPROC address = ::GetProcAddress(::GetModuleHandleW(L"ntdll.dll"), name);
    Function result = nullptr;
    static_assert(sizeof(address) == sizeof(result));
    memcpy(&result, &address, sizeof(result));
    return result;
}

inline void CheckNative(NTSTATUS status)
{
    if (status >= 0) return;
    static const auto toDos = FindNativeFunction<ULONG (NTAPI*)(NTSTATUS)>("RtlNtStatusToDosError");
    CheckError(HRESULT_FROM_WIN32(toDos ? toDos(status) : ERROR_NOT_SUPPORTED));
}

inline Handle OpenRelative(HANDLE directory, std::wstring_view name, ACCESS_MASK access, ULONG share,
    ULONG disposition, ULONG options)
{
    CheckLeaf(name);
    static const auto open = FindNativeFunction<decltype(&::NtCreateFile)>("NtCreateFile");
    if (!open) CheckError(HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED));
    const auto length = static_cast<USHORT>(name.size() * sizeof(wchar_t));
    UNICODE_STRING leaf = {length, length, const_cast<PWSTR>(name.data())};
    OBJECT_ATTRIBUTES object = {sizeof(object), directory, &leaf, OBJ_CASE_INSENSITIVE, nullptr, nullptr};
    IO_STATUS_BLOCK result = {};
    HANDLE file = nullptr;
    const auto status = open(&file, access | SYNCHRONIZE, &object, &result, nullptr, FILE_ATTRIBUTE_NORMAL, share,
        disposition, options | FILE_OPEN_REPARSE_POINT | FILE_SYNCHRONOUS_IO_NONALERT, nullptr, 0);
    CheckNative(status);
    return Handle(file);
}

enum class DirectoryMode { Existing, Parents, New };

class Directory {
    std::vector<Handle> m_chain;
public:
    explicit Directory(const std::filesystem::path& input, DirectoryMode mode = DirectoryMode::Existing)
    {
        namespace fs = std::filesystem;
        auto name = input.native();
        if (name.rfind(LR"(\\?\UNC\)", 0) == 0) name = L"\\\\" + name.substr(8);
        else if (name.rfind(LR"(\\?\)", 0) == 0) name.erase(0, 4);
        auto path = fs::path(name).lexically_normal().make_preferred();
        if (path.has_relative_path() && !path.has_filename()) path = path.parent_path();
        auto part = path.begin();
        const auto end = path.end();
        if (!path.is_absolute() || name.rfind(LR"(\\.\)", 0) == 0 || !path.has_root_directory())
            CheckError(HRESULT_FROM_WIN32(ERROR_INVALID_NAME));

        const auto rootName = (part++)->native();
        ++part; // Root separator
        std::wstring root;
        if (rootName.rfind(L"\\\\", 0) == 0) {
            if (part == end) CheckError(HRESULT_FROM_WIN32(ERROR_INVALID_NAME));
            const auto share = (part++)->native();
            CheckLeaf(share);
            root = LR"(\\?\UNC\)" + rootName.substr(2) + L"\\" + share + L"\\";
        } else {
            if (rootName.size() != 2 || rootName[1] != L':') CheckError(HRESULT_FROM_WIN32(ERROR_INVALID_NAME));
            root = LR"(\\?\)" + rootName + L"\\";
        }
        constexpr DWORD share = FILE_SHARE_READ | FILE_SHARE_WRITE;
        const HANDLE volume = ::CreateFileW(root.c_str(), FILE_TRAVERSE | FILE_READ_ATTRIBUTES, share, nullptr,
            OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        CheckWin32(volume != INVALID_HANDLE_VALUE);
        Handle handle(volume);
        Information(handle.get(), true);
        m_chain.push_back(std::move(handle));

        if (mode == DirectoryMode::New && part == end) CheckError(HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS));
        while (part != end) {
            const auto leaf = (part++)->native();
            const ULONG disposition = mode == DirectoryMode::New && part == end ? FILE_CREATE :
                mode == DirectoryMode::Parents ? FILE_OPEN_IF : FILE_OPEN;
            auto child = OpenRelative(get(), leaf, FILE_TRAVERSE | FILE_READ_ATTRIBUTES, share,
                disposition, FILE_DIRECTORY_FILE);
            Information(child.get(), true);
            m_chain.push_back(std::move(child));
        }
    }

    HANDLE get() const noexcept { return m_chain.back().get(); }

    Handle Open(std::wstring_view leaf, ACCESS_MASK access, ULONG share, ULONG disposition = FILE_OPEN,
        ULONG options = 0) const
    {
        auto file = OpenRelative(get(), leaf, access | FILE_READ_ATTRIBUTES, share, disposition,
            options | FILE_NON_DIRECTORY_FILE);
        Information(file.get(), false);
        return file;
    }

    Handle Find(std::wstring_view leaf, ACCESS_MASK access, ULONG share) const
    {
        try { return Open(leaf, access, share); }
        catch (const _com_error& error) { if (!Missing(error.Error())) throw; return {}; }
    }
};

inline Handle Find(const std::filesystem::path& input, ACCESS_MASK access, ULONG share)
{
    auto path = input.lexically_normal().make_preferred();
    try { return Directory(path.parent_path()).Find(path.filename().native(), access, share); }
    catch (const _com_error& error) { if (!Missing(error.Error())) throw; return {}; }
}

inline std::wstring UniqueName()
{
    GUID id = {};
    CheckError(::CoCreateGuid(&id));
    wchar_t text[40] = {};
    if (!::StringFromGUID2(id, text, _countof(text))) CheckError(E_FAIL);
    return std::wstring(L"fbe-") + text + L".tmp";
}

inline BOOL Delete(HANDLE file) noexcept
{
    FILE_DISPOSITION_INFO info = {TRUE};
    return ::SetFileInformationByHandle(file, FileDispositionInfo, &info, sizeof(info));
}

inline void Rename(HANDLE file, const Directory& directory, std::wstring_view name)
{
    CheckLeaf(name);
    const auto length = static_cast<DWORD>(name.size() * sizeof(wchar_t));
    const auto size = static_cast<DWORD>(sizeof(FILE_RENAME_INFO)) + length;
    // Keep the variable-length trailing name aligned for FILE_RENAME_INFO.
    auto storage = std::make_unique<ULONG_PTR[]>((size + sizeof(ULONG_PTR) - 1) / sizeof(ULONG_PTR));
    auto* info = reinterpret_cast<FILE_RENAME_INFO*>(storage.get());
    info->ReplaceIfExists = FALSE;
    info->RootDirectory = directory.get();
    info->FileNameLength = length;
    memcpy(info->FileName, name.data(), length);
    // The Win32 wrapper can reject a relative destination with RootDirectory.
    // Request the native FileRenameInformation operation so the target is opened relative to the handle.
    // The user-mode SDK's partial FILE_INFORMATION_CLASS omits this value.
    // The native ABI passes the information class as a 32-bit integer.
    using SetInformation = NTSTATUS (NTAPI*)(HANDLE, PIO_STATUS_BLOCK, PVOID, ULONG, ULONG);
    static const auto set = FindNativeFunction<SetInformation>("NtSetInformationFile");
    if (!set) CheckError(HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED));
    constexpr ULONG NativeFileRenameInformation = 10;
    IO_STATUS_BLOCK result = {};
    CheckNative(set(file, &result, info, size, NativeFileRenameInformation));
}

class StagedFile {
    Handle m_file;
    bool m_cleanup = true;
public:
    explicit StagedFile(const Directory& directory) : m_file(directory.Open(UniqueName(), GENERIC_WRITE | DELETE,
        0, FILE_CREATE, FILE_WRITE_THROUGH)) {}
    ~StagedFile() { if (m_cleanup) Delete(m_file.get()); }
    HANDLE get() const noexcept { return m_file.get(); }
    void Keep() noexcept { m_cleanup = false; }
    bool Discard() noexcept
    {
        const bool removed = Delete(m_file.get()) != FALSE;
        m_cleanup = false;
        m_file.reset();
        return removed;
    }
};

struct CleanupIssue {
    std::filesystem::path backup;
    DWORD error;
};
using CleanupReport = std::vector<CleanupIssue>;

inline void LogIncompleteCleanup(const CleanupReport& cleanup) noexcept
{
    for (const auto& issue : cleanup)
        FbeDiagnostic::HResult(L"settings", L"PROFILE_CLEANUP", HRESULT_FROM_WIN32(issue.error),
            L"Could not remove a backup after committing profile files");
}

// Every entry retains its checked directory and owns handles to both versions
// until the batch finishes. An original whose rollback is blocked stays backed up.
class Transaction {
    struct Entry {
        std::filesystem::path destination;
        const Directory& directory;
        std::unique_ptr<StagedFile> staged;
        Handle original;
        std::filesystem::path backup;
        bool createOnly;
        bool saved = false;
        bool installed = false;

        Entry(std::filesystem::path path, const Directory& parent, bool write, bool create)
            : destination(std::move(path)), directory(parent),
              staged(write ? std::make_unique<StagedFile>(directory) : nullptr), createOnly(create) {}
    };

    std::map<std::filesystem::path, Directory> m_directories;
    std::vector<Entry> m_entries;

    Entry& Add(const std::filesystem::path& input, bool write, bool create, DirectoryMode mode)
    {
        auto path = input.lexically_normal().make_preferred();
        const auto parent = path.parent_path();
        const auto directory = m_directories.try_emplace(parent, parent, mode).first;
        return m_entries.emplace_back(std::move(path), directory->second, write, create);
    }

    void Rollback(RollbackReport* report) noexcept
    {
        for (auto it = m_entries.rbegin(); it != m_entries.rend(); ++it) {
            const bool removed = !it->installed || it->staged->Discard();
            if (it->saved) {
                try {
                    Rename(it->original.get(), it->directory, it->destination.filename().native());
                    it->saved = false;
                    it->backup.clear();
                } catch (...) { /* Preserve the original backup if the name is unavailable. */ }
            }
            if (report && (!removed || it->saved))
                report->push_back({std::move(it->destination), std::move(it->backup)});
        }
    }

public:
    HANDLE Stage(const std::filesystem::path& path, bool createOnly, DirectoryMode mode = DirectoryMode::Parents)
    {
        return Add(path, true, createOnly, mode).staged->get();
    }

    void Remove(const std::filesystem::path& path) { Add(path, false, false, DirectoryMode::Existing); }

    using VerifyOriginal = std::function<void(const std::filesystem::path&, HANDLE)>;

    CleanupReport Commit(const VerifyOriginal& verify = {}, RollbackReport* rollback = nullptr)
    {
        CleanupReport cleanup;
        // Reserve storage before installing any files. Cleanup failures occur
        // after commit and must not change its outcome.
        cleanup.reserve(m_entries.size());
        if (rollback) {
            rollback->clear();
            rollback->reserve(m_entries.size());
        }
        try { Install(verify); }
        catch (...) {
            Rollback(rollback);
            throw;
        }
        for (auto& entry : m_entries) {
            if (entry.staged) entry.staged->Keep();
            if (entry.saved && !Delete(entry.original.get())) {
                const DWORD error = ::GetLastError();
                cleanup.push_back({std::move(entry.backup), error});
            }
        }
        return cleanup;
    }

private:
    void Install(const VerifyOriginal& verify)
    {
        for (auto& entry : m_entries) {
            const auto leaf = entry.destination.filename();
            entry.original = entry.directory.Find(leaf.native(), DELETE | (verify ? GENERIC_READ : 0), FILE_SHARE_READ);
            if (entry.original) {
                if (entry.createOnly) CheckError(HRESULT_FROM_WIN32(ERROR_FILE_EXISTS));
                if (Information(entry.original.get(), false).dwFileAttributes & FILE_ATTRIBUTE_READONLY)
                    CheckError(HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED));
                const auto backupName = UniqueName();
                entry.backup = entry.destination.parent_path() / backupName;
                Rename(entry.original.get(), entry.directory, backupName);
                entry.saved = true;
            }
            if (verify) verify(entry.destination, entry.original.get());
            if (entry.staged) {
                Rename(entry.staged->get(), entry.directory, leaf.native());
                entry.installed = true;
            }
        }
    }
};

}
}
