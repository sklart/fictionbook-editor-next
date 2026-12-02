#include "ScriptExtendedDialogs.h"
#include "../../common/ExportFileTransaction.h"
#include <bcrypt.h>
#include <array>
#include <tuple>

#pragma comment(lib, "bcrypt.lib")

namespace FbeScripts::FileOperations {
namespace {
HRESULT Win32Error()
{
    const DWORD error = ::GetLastError();
    return HRESULT_FROM_WIN32(error ? error : ERROR_GEN_FAILURE);
}

bool Missing(DWORD error)
{
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

struct FileIdentity {
    ULONGLONG volume;
    std::array<BYTE, 16> id;
    bool extended;
    bool operator<(const FileIdentity& other) const
    {
        return std::tie(volume, id, extended) < std::tie(other.volume, other.id, other.extended);
    }
    bool operator==(const FileIdentity& other) const
    {
        return volume == other.volume && id == other.id && extended == other.extended;
    }
};

BY_HANDLE_FILE_INFORMATION ReadInfo(HANDLE handle)
{
    BY_HANDLE_FILE_INFORMATION info = {};
    if (!::GetFileInformationByHandle(handle, &info)) CheckError(Win32Error());
    return info;
}

FileIdentity Identity(HANDLE handle, const BY_HANDLE_FILE_INFORMATION& fallback)
{
    // FileIdInfo is hidden by the Win7 SDK target. The API itself is available
    // on Win7 and rejects this information class, so use the older ID there.
    constexpr auto fileIdInfo = static_cast<FILE_INFO_BY_HANDLE_CLASS>(18);
    FileIdentity id = {};
    struct { ULONGLONG volume; std::array<BYTE, 16> id; } info = {};
    if (::GetFileInformationByHandleEx(handle, fileIdInfo, &info, sizeof(info)))
        return {info.volume, info.id, true};
    const DWORD error = ::GetLastError();
    if (error != ERROR_INVALID_PARAMETER && error != ERROR_NOT_SUPPORTED &&
        error != ERROR_INVALID_FUNCTION && error != ERROR_CALL_NOT_IMPLEMENTED) CheckError(HRESULT_FROM_WIN32(error));
    if (!fallback.nFileIndexHigh && !fallback.nFileIndexLow)
        CheckError(HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED));
    id.volume = fallback.dwVolumeSerialNumber;
    memcpy(id.id.data(), &fallback.nFileIndexLow, sizeof(DWORD));
    memcpy(id.id.data() + sizeof(DWORD), &fallback.nFileIndexHigh, sizeof(DWORD));
    return id;
}

constexpr DWORD ShareAll = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

struct File {
    ATL::CHandle handle;
    BY_HANDLE_FILE_INFORMATION info = {};

    File(const CString& path, bool directory, DWORD access = FILE_READ_ATTRIBUTES,
         DWORD sharing = ShareAll, bool optional = false, DWORD extraFlags = 0)
    {
        const HANDLE opened = ::CreateFileW(path, access, sharing, nullptr, OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS | extraFlags, nullptr);
        if (opened == INVALID_HANDLE_VALUE) {
            const DWORD error = ::GetLastError();
            if (optional && Missing(error)) return;
            CheckError(HRESULT_FROM_WIN32(error));
        }
        handle.Attach(opened);
        info = ReadInfo(opened);
        if (((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) != directory)
            CheckError(HRESULT_FROM_WIN32(directory ? ERROR_DIRECTORY : ERROR_ACCESS_DENIED));
    }

    FileIdentity Id() const { return Identity(handle, info); }
};

CString Path(BSTR raw, bool directory = false)
{
    const CString input(raw, ::SysStringLen(raw));
    if (!ExtendedDialogs::ValidText(input, MAX_PATH - 1) || input.IsEmpty() ||
        input.FindOneOf(L"*?\"<>|") >= 0) CheckError(E_INVALIDARG);
    CString full = AbsoluteScriptPath(input);
    if (full.IsEmpty() || full.GetLength() >= MAX_PATH || full.Left(4) == L"\\\\.\\" ||
        full.Find(L':', 2) >= 0) CheckError(E_INVALIDARG);
    if (directory && full.GetLength() > 3 && full.Right(1) == L"\\") full.TrimRight(L"\\");
    return full;
}

CString ChildPath(const CString& directory, LPCWSTR name)
{
    return directory + (directory.Right(1) == L"\\" ? L"" : L"\\") + name;
}

CString Timestamp(const FILETIME& time)
{
    SYSTEMTIME utc = {};
    if (!time.dwHighDateTime && !time.dwLowDateTime) return L"null";
    if (!::FileTimeToSystemTime(&time, &utc)) CheckError(Win32Error());
    CString result;
    result.Format(L"\"%04u-%02u-%02uT%02u:%02u:%02u.%03uZ\"", static_cast<unsigned>(utc.wYear),
        static_cast<unsigned>(utc.wMonth), static_cast<unsigned>(utc.wDay), static_cast<unsigned>(utc.wHour),
        static_cast<unsigned>(utc.wMinute), static_cast<unsigned>(utc.wSecond), static_cast<unsigned>(utc.wMilliseconds));
    return result;
}

struct Entry {
    CString path, name;
    ULONGLONG size;
    FILETIME created, modified, accessed;
    DWORD attributes;
};

CString EntryJson(const Entry& entry)
{
    CString result;
    result.Format(L"{\"path\":\"%s\",\"name\":\"%s\",\"size\":%llu,\"createdUtc\":%s,"
        L"\"modifiedUtc\":%s,\"accessedUtc\":%s,\"attributes\":%lu,\"isDirectory\":%s}",
        static_cast<LPCWSTR>(JsonEscape(entry.path)), static_cast<LPCWSTR>(JsonEscape(entry.name)), entry.size,
        static_cast<LPCWSTR>(Timestamp(entry.created)), static_cast<LPCWSTR>(Timestamp(entry.modified)),
        static_cast<LPCWSTR>(Timestamp(entry.accessed)), entry.attributes,
        entry.attributes & FILE_ATTRIBUTE_DIRECTORY ? L"true" : L"false");
    return result;
}

ULONGLONG Size(DWORD high, DWORD low) { return (static_cast<ULONGLONG>(high) << 32) | low; }

CString Info(const CString& path)
{
    const File file(path, false);
    const auto& info = file.info;
    const Entry entry = {path, path.Mid(path.ReverseFind(L'\\') + 1), Size(info.nFileSizeHigh, info.nFileSizeLow),
        info.ftCreationTime, info.ftLastWriteTime, info.ftLastAccessTime, info.dwFileAttributes};
    return CString(L"{\"schemaVersion\":1,\"file\":") + EntryJson(entry) + L"}";
}

struct ListOptions {
    CString filter = L"*";
    CString sort = L"name";
    std::map<std::wstring, bool> flags = {{L"recursive", false}, {L"descending", false},
        {L"includeHidden", false}, {L"includeSystem", false}, {L"followReparsePoints", false}};
    bool Enabled(const wchar_t* key) const { return flags.at(key); }
};

ListOptions ParseOptions(BSTR source)
{
    using namespace ExtendedDialogs;
    using FbeRuntimeLocalization::JsonSkipWhitespace;
    if (::SysStringLen(source) > 4096) CheckError(E_INVALIDARG);
    const std::wstring json(source ? source : L"", ::SysStringLen(source));
    ListOptions options;
    std::set<std::wstring> keys;
    size_t cursor = 0;
    if (!Take(json, cursor, L'{')) CheckError(E_INVALIDARG);
    if (!Take(json, cursor, L'}')) for (;;) {
        CString key;
        if (!Text(json, cursor, key, 32) || !keys.emplace(std::wstring(key)).second ||
            !Take(json, cursor, L':')) CheckError(E_INVALIDARG);
        if (key == L"filter") {
            if (!Text(json, cursor, options.filter, 260) || options.filter.IsEmpty() ||
                options.filter.FindOneOf(L"\\/:") >= 0) CheckError(E_INVALIDARG);
        } else if (key == L"sort") {
            if (!Text(json, cursor, options.sort, 8) ||
                (options.sort != L"name" && options.sort != L"size" && options.sort != L"date"))
                CheckError(E_INVALIDARG);
        } else {
            const auto flag = options.flags.find(std::wstring(key));
            if (flag == options.flags.end()) CheckError(E_INVALIDARG);
            JsonSkipWhitespace(json, cursor);
            if (json.compare(cursor, 4, L"true") == 0) { flag->second = true; cursor += 4; }
            else if (json.compare(cursor, 5, L"false") == 0) cursor += 5;
            else CheckError(E_INVALIDARG);
        }
        if (Take(json, cursor, L'}')) break;
        if (!Take(json, cursor, L',')) CheckError(E_INVALIDARG);
    }
    JsonSkipWhitespace(json, cursor);
    if (cursor != json.size()) CheckError(E_INVALIDARG);
    return options;
}

class DirectorySearch {
    HANDLE handle;
public:
    DirectorySearch(const CString& directory, WIN32_FIND_DATAW& entry)
        : handle(::FindFirstFileW(ChildPath(directory, L"*"), &entry))
    {
        if (handle == INVALID_HANDLE_VALUE && ::GetLastError() != ERROR_FILE_NOT_FOUND) CheckError(Win32Error());
    }
    ~DirectorySearch() { if (handle != INVALID_HANDLE_VALUE) ::FindClose(handle); }
    DirectorySearch(const DirectorySearch&) = delete;
    bool HasEntry() const { return handle != INVALID_HANDLE_VALUE; }
    bool Next(WIN32_FIND_DATAW& entry) const
    {
        if (::FindNextFileW(handle, &entry)) return true;
        if (::GetLastError() != ERROR_NO_MORE_FILES) CheckError(Win32Error());
        return false;
    }
};

int CompareText(const CString& a, const CString& b)
{
    const int folded = ::CompareStringOrdinal(a, a.GetLength(), b, b.GetLength(), TRUE);
    return folded == CSTR_EQUAL || !folded ? a.Compare(b) : folded - CSTR_EQUAL;
}

CString List(const CString& root, bool directories, const ListOptions& options)
{
    if (!options.Enabled(L"followReparsePoints")) {
        const DWORD attributes = ::GetFileAttributesW(root);
        if (attributes == INVALID_FILE_ATTRIBUTES) CheckError(Win32Error());
        if (attributes & FILE_ATTRIBUTE_REPARSE_POINT) CheckError(HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED));
    }
    std::set<FileIdentity> visitedDirectories{File(root, true).Id()}, visitedFiles;
    std::vector<CString> pending{root};
    std::vector<Entry> entries;
    for (size_t index = 0; index < pending.size(); ++index) {
        if (ScriptCancellationRequested()) CheckError(HRESULT_FROM_WIN32(ERROR_CANCELLED));
        const CString directory = pending[index];
        WIN32_FIND_DATAW data = {};
        const DirectorySearch search(directory, data);
        if (!search.HasEntry()) continue;
        do {
            if (!wcscmp(data.cFileName, L".") || !wcscmp(data.cFileName, L"..")) continue;
            const DWORD attributes = data.dwFileAttributes;
            if (((attributes & FILE_ATTRIBUTE_HIDDEN) && !options.Enabled(L"includeHidden")) ||
                ((attributes & FILE_ATTRIBUTE_SYSTEM) && !options.Enabled(L"includeSystem")) ||
                ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) && !options.Enabled(L"followReparsePoints"))) continue;
            const bool isDirectory = (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            const bool matches = isDirectory == directories && ::PathMatchSpecW(data.cFileName, options.filter);
            if (!matches && (!isDirectory || !options.Enabled(L"recursive"))) continue;
            const CString path = ChildPath(directory, data.cFileName);
            const File file(path, isDirectory, FILE_READ_ATTRIBUTES, ShareAll, true);
            if (!file.handle.m_h || !(isDirectory ? visitedDirectories : visitedFiles).insert(file.Id()).second) continue;
            if (isDirectory && options.Enabled(L"recursive")) pending.push_back(path);
            if (matches) {
                const auto& info = file.info;
                entries.push_back({path, data.cFileName, Size(info.nFileSizeHigh, info.nFileSizeLow),
                    info.ftCreationTime, info.ftLastWriteTime, info.ftLastAccessTime, attributes});
            }
        } while (search.Next(data));
    }
    const bool descending = options.Enabled(L"descending");
    std::sort(entries.begin(), entries.end(), [&](const Entry& a, const Entry& b) {
        int order = 0;
        if (options.sort == L"size") order = a.size < b.size ? -1 : a.size > b.size;
        if (options.sort == L"date") order = ::CompareFileTime(&a.modified, &b.modified);
        if (!order) order = CompareText(a.name, b.name);
        if (!order) order = CompareText(a.path, b.path);
        return descending ? order > 0 : order < 0;
    });
    CString result = L"{\"schemaVersion\":1,\"entries\":[";
    for (const auto& entry : entries) {
        if (result[result.GetLength() - 1] != L'[') result += L',';
        result += EntryJson(entry);
    }
    return result + L"]}";
}

struct Hash {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    ~Hash()
    {
        if (hash) ::BCryptDestroyHash(hash);
        if (algorithm) ::BCryptCloseAlgorithmProvider(algorithm, 0);
    }
};

void CheckCrypto(NTSTATUS status)
{
    if (!BCRYPT_SUCCESS(status)) CheckError(HRESULT_FROM_NT(status));
}

CString Digest(HANDLE file, LPCWSTR algorithm)
{
    Hash hash;
    CheckCrypto(::BCryptOpenAlgorithmProvider(&hash.algorithm, algorithm, nullptr, 0));
    CheckCrypto(::BCryptCreateHash(hash.algorithm, &hash.hash, nullptr, 0, nullptr, 0, 0));
    BYTE buffer[64 * 1024];
    for (;;) {
        if (ScriptCancellationRequested()) CheckError(HRESULT_FROM_WIN32(ERROR_CANCELLED));
        DWORD read = 0;
        if (!::ReadFile(file, buffer, sizeof(buffer), &read, nullptr)) CheckError(Win32Error());
        if (!read) break;
        CheckCrypto(::BCryptHashData(hash.hash, buffer, read, 0));
    }
    ULONG length = 0, written = 0;
    CheckCrypto(::BCryptGetProperty(hash.algorithm, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&length),
        sizeof(length), &written, 0));
    BYTE digest[64];
    if (length > sizeof(digest)) CheckError(E_UNEXPECTED);
    CheckCrypto(::BCryptFinishHash(hash.hash, digest, length, 0));
    constexpr wchar_t hex[] = L"0123456789abcdef";
    wchar_t result[_countof(digest) * 2 + 1] = {};
    for (ULONG i = 0; i < length; ++i) {
        result[i * 2] = hex[digest[i] >> 4];
        result[i * 2 + 1] = hex[digest[i] & 15];
    }
    return result;
}

LPCWSTR HashAlgorithm(BSTR raw)
{
    const CString name(raw, ::SysStringLen(raw));
    if (!ExtendedDialogs::ValidText(name, 8)) CheckError(E_INVALIDARG);
    if (!name.CompareNoCase(L"SHA-256") || !name.CompareNoCase(L"SHA256")) return BCRYPT_SHA256_ALGORITHM;
    if (!name.CompareNoCase(L"SHA-512") || !name.CompareNoCase(L"SHA512")) return BCRYPT_SHA512_ALGORITHM;
    if (!name.CompareNoCase(L"SHA-1") || !name.CompareNoCase(L"SHA1")) return BCRYPT_SHA1_ALGORITHM;
    if (!name.CompareNoCase(L"MD5")) return BCRYPT_MD5_ALGORITHM;
    CheckError(E_INVALIDARG);
    return nullptr;
}

bool Same(const CString& first, const CString& second, bool directory)
{
    const File a(first, directory), b(second, directory);
    return a.Id() == b.Id();
}

void Transfer(const CString& source, const CString& destination, bool overwrite, bool move)
{
    File input(source, false, GENERIC_READ, FILE_SHARE_READ | (move ? FILE_SHARE_DELETE : 0));
    const FileIdentity sourceId = input.Id();
    const DWORD targetAttributes = ::GetFileAttributesW(destination);
    if (targetAttributes != INVALID_FILE_ATTRIBUTES) {
        if (targetAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))
            CheckError(HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED));
        if (sourceId == File(destination, false).Id()) CheckError(E_INVALIDARG);
        if (!overwrite) CheckError(HRESULT_FROM_WIN32(ERROR_FILE_EXISTS));
    } else if (!Missing(::GetLastError())) CheckError(Win32Error());
    if (move) {
        const DWORD sourceAttributes = ::GetFileAttributesW(source);
        if (sourceAttributes == INVALID_FILE_ATTRIBUTES) CheckError(Win32Error());
        if (sourceAttributes & FILE_ATTRIBUTE_REPARSE_POINT) CheckError(HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED));
        const DWORD flags = MOVEFILE_WRITE_THROUGH | (overwrite ? MOVEFILE_REPLACE_EXISTING : 0);
        if (::MoveFileExW(source, destination, flags)) return;
        if (::GetLastError() != ERROR_NOT_SAME_DEVICE) CheckError(Win32Error());
    }
    FbeExport::FileTransaction transaction;
    std::wstring staged;
    CheckError(transaction.Stage(std::wstring(destination), staged));
    const BOOL copied = ::CopyFileW(source, staged.c_str(), FALSE);
    const HRESULT copyError = copied ? S_OK : Win32Error();
    const DWORD stagedAttributes = ::GetFileAttributesW(staged.c_str());
    const bool readOnly = stagedAttributes != INVALID_FILE_ATTRIBUTES && (stagedAttributes & FILE_ATTRIBUTE_READONLY);
    if (readOnly && !::SetFileAttributesW(staged.c_str(), stagedAttributes & ~FILE_ATTRIBUTE_READONLY))
        CheckError(Win32Error());
    CheckError(copyError);
    const File removal(source, false, move ? DELETE | FILE_READ_ATTRIBUTES : FILE_READ_ATTRIBUTES, FILE_SHARE_READ);
    if (!(sourceId == removal.Id())) CheckError(HRESULT_FROM_WIN32(ERROR_RETRY));
    if (move) {
        if (input.info.dwFileAttributes & FILE_ATTRIBUTE_READONLY)
            CheckError(HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED));
        const File output(CString(staged.c_str()), false, GENERIC_READ, FILE_SHARE_READ);
        if (Digest(input.handle, BCRYPT_SHA256_ALGORITHM) != Digest(output.handle, BCRYPT_SHA256_ALGORITHM))
            CheckError(HRESULT_FROM_WIN32(ERROR_CRC));
    }
    CheckError(transaction.Commit(overwrite, [&] {
        FILE_DISPOSITION_INFO disposition = {TRUE};
        if (move && !::SetFileInformationByHandle(removal.handle, FileDispositionInfo, &disposition, sizeof(disposition)))
            return Win32Error();
        if (!move && readOnly && !::SetFileAttributesW(destination, stagedAttributes)) return Win32Error();
        return S_OK;
    }));
}
}

HRESULT Invoke(DISPID method, WORD flags, DISPPARAMS* parameters, VARIANT* result, UINT* argumentError)
{
    if (!(flags & DISPATCH_METHOD)) return DISP_E_MEMBERNOTFOUND;
    if (parameters && parameters->cNamedArgs) return DISP_E_NONAMEDARGS;
    const bool transfer = method == ScriptCopyFile || method == ScriptMoveFile;
    const bool same = method == AreSameFile || method == AreSameDirectory;
    const UINT required = transfer || same ? 2 : 1;
    const UINT optional = same || method == GetFileInfo ? 0 : 1;
    UINT count = parameters ? parameters->cArgs : 0;
    if (count < required || count > required + optional) return DISP_E_BADPARAMCOUNT;
    if (!parameters->rgvarg) return E_POINTER;
    CComVariant arguments[3];
    for (UINT i = 0; i < count; ++i) {
        CheckError(::VariantCopyInd(&arguments[i], &parameters->rgvarg[count - i - 1]));
        if (i == required && (arguments[i].vt == VT_EMPTY ||
            (arguments[i].vt == VT_ERROR && arguments[i].scode == DISP_E_PARAMNOTFOUND))) {
            --count;
            break;
        }
        if (arguments[i].vt != (i == 2 ? VT_BOOL : VT_BSTR)) {
            if (argumentError) *argumentError = count - i - 1;
            return DISP_E_TYPEMISMATCH;
        }
    }
    CComVariant value;
    const bool directory = method == ListFiles || method == ListDirectories || method == AreSameDirectory;
    const CString path = Path(arguments[0].bstrVal, directory);
    switch (method) {
    case ListFiles: case ListDirectories:
        value = List(path, method == ListDirectories, count == 2 ? ParseOptions(arguments[1].bstrVal) : ListOptions{});
        break;
    case GetFileInfo: value = Info(path); break;
    case GetFileHash: {
        const LPCWSTR algorithm = count == 2 ? HashAlgorithm(arguments[1].bstrVal) : BCRYPT_SHA256_ALGORITHM;
        const File file(path, false, GENERIC_READ, FILE_SHARE_READ, false, FILE_FLAG_SEQUENTIAL_SCAN);
        value = Digest(file.handle, algorithm);
        break;
    }
    case AreSameFile: case AreSameDirectory:
        value = Same(path, Path(arguments[1].bstrVal, directory), directory);
        break;
    case ScriptCopyFile: case ScriptMoveFile:
        Transfer(path, Path(arguments[1].bstrVal), count == 3 && arguments[2].boolVal == VARIANT_TRUE, method == ScriptMoveFile);
        value = true;
        break;
    default: return DISP_E_MEMBERNOTFOUND;
    }
    return result ? value.Detach(result) : S_OK;
}
}
