#pragma once
#include <algorithm>
#include <functional>
#include <vector>

// Same-directory staging; originals remain recoverable until the batch succeeds.
class SettingsFileTransaction
{
    struct Entry { CString destination, temporary, backup; bool hadOriginal = false, installed = false, createOnly = false; };
    DWORD m_error = ERROR_SUCCESS;
    bool m_rollbackFailed = false;
    std::vector<Entry> m_entries;
    void Rollback()
    {
        for(auto it = m_entries.rbegin(); it != m_entries.rend(); ++it)
        {
            if(it->installed) { if(::DeleteFileW(it->destination)) it->installed = false; else m_rollbackFailed = true; }
            if(it->hadOriginal && MoveStagedFile(it->backup, it->destination, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            {
                it->hadOriginal = false; it->installed = false; it->backup.Empty();
            }
            else if(it->hadOriginal) m_rollbackFailed = true;
        }
    }
    bool Fail(DWORD error = ::GetLastError()) { m_error = error; Rollback(); return false; }

public:
    static BOOL MoveStagedFile(const CString& source, const CString& destination, DWORD flags)
    {
        DWORD error = ERROR_SUCCESS;
        const ULONGLONG started = ::GetTickCount64();
        DWORD delay = 10;
        for(;;)
        {
            if(::MoveFileExW(source, destination, flags)) return TRUE;
            error = ::GetLastError();
            if(error != ERROR_ACCESS_DENIED && error != ERROR_SHARING_VIOLATION) break;
            const DWORD sourceAttributes = ::GetFileAttributesW(source);
            const DWORD destinationAttributes = ::GetFileAttributesW(destination);
            if(sourceAttributes == INVALID_FILE_ATTRIBUTES ||
                (sourceAttributes & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
                (destinationAttributes != INVALID_FILE_ATTRIBUTES &&
                 (destinationAttributes & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))) break;
            // A short-lived reader may have opened the freshly closed staging file.
            const ULONGLONG elapsed = ::GetTickCount64() - started;
            if(elapsed >= 1000) break;
            const DWORD remaining = static_cast<DWORD>(1000 - elapsed);
            ::Sleep(delay < remaining ? delay : remaining);
            delay = delay < 100 ? (delay * 2 < 100 ? delay * 2 : 100) : 100;
        }
        ::SetLastError(error);
        return FALSE;
    }
    static CString Temporary(const CString& destination)
    {
        const int separator = (std::max)(destination.ReverseFind(L'\\'), destination.ReverseFind(L'/'));
        const CString directory = separator >= 0 ? destination.Left(separator + 1) : CString(L".");
        wchar_t path[MAX_PATH] = {};
        return ::GetTempFileNameW(directory, L"fbe", 0, path) ? CString(path) : CString();
    }
    void Add(const CString& destination, const CString& temporary = CString(), bool createOnly = false)
    {
        Entry entry; entry.destination = destination; entry.temporary = temporary; entry.createOnly = createOnly;
        m_entries.push_back(entry);
    }
    DWORD Error() const { return m_error; }
    bool RollbackFailed() const { return m_rollbackFailed; }
    // The optional verifier checks the actual original after it has been
    // moved aside, before it is replaced or discarded.
    bool Commit(const std::function<bool(const CString&, const CString&)>& verifyOriginal = {})
    {
        for(Entry& entry : m_entries)
        {
            const DWORD attributes = ::GetFileAttributesW(entry.destination);
            if(attributes != INVALID_FILE_ATTRIBUTES)
            {
                if(entry.createOnly) return Fail(ERROR_FILE_EXISTS);
                if(attributes & FILE_ATTRIBUTE_READONLY) return Fail(ERROR_ACCESS_DENIED);
                entry.backup = Temporary(entry.destination);
                if(entry.backup.IsEmpty() || !MoveStagedFile(entry.destination, entry.backup, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return Fail();
                entry.hadOriginal = true;
            }
            else if(::GetLastError() != ERROR_FILE_NOT_FOUND) return Fail();
            if(verifyOriginal && !verifyOriginal(entry.destination, entry.hadOriginal ? entry.backup : CString()))
                return Fail(ERROR_REVISION_MISMATCH);
            if(!entry.temporary.IsEmpty())
            {
                if(!MoveStagedFile(entry.temporary, entry.destination, MOVEFILE_WRITE_THROUGH)) return Fail();
                entry.temporary.Empty(); entry.installed = true;
            }
        }
        for(Entry& entry : m_entries)
        {
            if(entry.hadOriginal) ::DeleteFileW(entry.backup);
            entry.hadOriginal = false; entry.installed = false;
        }
        return true;
    }
    ~SettingsFileTransaction()
    {
        Rollback();
        for(const auto& entry : m_entries)
        {
            // Keep an original backup if its restoration was blocked externally.
            if(!entry.hadOriginal && !entry.backup.IsEmpty()) ::DeleteFileW(entry.backup);
            if(!entry.temporary.IsEmpty()) ::DeleteFileW(entry.temporary);
        }
    }
};
