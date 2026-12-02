#include "../../common/ExportFileTransaction.h"

namespace {
namespace ScriptConversion {
struct Options {
    bool overwrite = false;
    CString epubVersion, epubProfile, saveMode = L"abort";
};

Options Parse(const CComVariant* argument, bool importing)
{
    Options result;
    if (!argument) return result;
    using FbeScripts::BatchJson;
    using FbeScripts::ReadJsonObject;
    using FbeScripts::ReadJsonText;
    for (const auto& option : ReadJsonObject(BatchJson(argument->bstrVal))) {
        if (option.first == L"overwrite" && !importing && (option.second == L"true" || option.second == L"false"))
            result.overwrite = option.second == L"true";
        else if (option.first == L"epubVersion" && !importing) {
            result.epubVersion = ReadJsonText(option.second);
            if (result.epubVersion != L"2" && result.epubVersion != L"3") CheckError(E_INVALIDARG);
        } else if (option.first == L"epubProfile") {
            result.epubProfile = ReadJsonText(option.second);
            if (result.epubProfile != L"full" && result.epubProfile != L"text" && result.epubProfile != L"minimal") CheckError(E_INVALIDARG);
        } else if (option.first == L"mode" && importing) {
            result.saveMode = ReadJsonText(option.second);
            if (result.saveMode != L"abort" && result.saveMode != L"save" &&
                result.saveMode != L"discard" && result.saveMode != L"prompt") CheckError(E_INVALIDARG);
        } else CheckError(E_INVALIDARG);
    }
    return result;
}

bool ExistingFile(const CString& path)
{
    const DWORD attributes = ::GetFileAttributesW(path);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

struct Converter {
    LPCWSTR from, to, program, dependency;
};

constexpr Converter Converters[] = {
    {L".fb3", L".fb2", L"ImportFB3Batch.exe", L"FB3Schemas\\fb3_body.xsd"},
    {L".epub", L".fb2", L"ImportEPUBBatch.exe", L"Plugins\\ImportEPUB.dll"},
    {L".fb2", L".fb3", L"ExportFB3Batch.exe", L"FB3Schemas\\fb3_body.xsd"},
    {L".fb2", L".epub", L"ExportEPUBBatch.exe", L"Plugins\\ExportEPUB.dll"},
};

bool Available(const Converter& converter)
{
    return ExistingFile(U::GetProgDirFile(converter.program)) &&
        ExistingFile(U::GetProgDirFile(converter.dependency));
}

CString Formats(bool importing)
{
    CString json = L"{\"schemaVersion\":1,\"formats\":[\"fb2\",\"fbd\"";
    if (importing) json += L",\"zip\",\"rar\"";
    for (const auto& converter : Converters) {
        const bool usesNative = !wcscmp(importing ? converter.to : converter.from, L".fb2");
        if (usesNative && Available(converter))
            json += L"," + JsonString((importing ? converter.from : converter.to) + 1);
    }
    return json + L"]}";
}

CString Extension(const CString& path)
{
    CString extension(::PathFindExtensionW(path));
    extension.MakeLower();
    return extension;
}

CString Quoted(const CString& value) { return L"\"" + value + L"\""; }

class Workspace {
    CString directory;
    std::set<CString> files;
public:
    Workspace()
    {
        wchar_t temp[MAX_PATH] = {}, id[40] = {};
        const DWORD length = ::GetTempPathW(_countof(temp), temp);
        if (!length || length + 64 > _countof(temp)) CheckError(HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME));
        GUID guid = {};
        CheckError(::CoCreateGuid(&guid));
        if (!::StringFromGUID2(guid, id, _countof(id))) CheckError(E_FAIL);
        directory = CString(temp) + L"fbe-convert-" + id;
        if (!::CreateDirectoryW(directory, nullptr)) CheckError(HRESULT_FROM_WIN32(::GetLastError()));
    }
    Workspace(const Workspace&) = delete;
    ~Workspace()
    {
        for (const auto& path : files) ::DeleteFileW(path);
        ::RemoveDirectoryW(directory);
    }
    const CString& Directory() const { return directory; }
    CString File(const CString& leaf)
    {
        const CString path = directory + L"\\" + leaf;
        files.insert(path);
        return path;
    }
};

void Run(const CString& executable, const CString& arguments, CString& diagnostic)
{
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process = {};
    CString command = Quoted(executable) + L" " + arguments;
    if (FbeScripts::ScriptCancellationRequested()) CheckError(HRESULT_FROM_WIN32(ERROR_CANCELLED));
    auto* buffer = command.GetBuffer();
    const BOOL created = ::CreateProcessW(executable, buffer, nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
        nullptr, U::GetProgDir(), &startup, &process);
    const HRESULT launch = created ? S_OK : HRESULT_FROM_WIN32(::GetLastError());
    command.ReleaseBuffer();
    CheckError(launch);
    ATL::CHandle child(process.hProcess), thread(process.hThread);
    DWORD wait = WAIT_TIMEOUT;
    while ((wait = ::WaitForSingleObject(child, 100)) == WAIT_TIMEOUT) {
        if (!FbeScripts::ScriptCancellationRequested()) continue;
        if (::TerminateProcess(child, ERROR_CANCELLED)) ::WaitForSingleObject(child, INFINITE);
        CheckError(HRESULT_FROM_WIN32(ERROR_CANCELLED));
    }
    if (wait != WAIT_OBJECT_0) CheckError(HRESULT_FROM_WIN32(::GetLastError()));
    DWORD status = 0;
    if (!::GetExitCodeProcess(child, &status)) CheckError(HRESULT_FROM_WIN32(::GetLastError()));
    if (status) {
        diagnostic.Format(L"%s returned process status %lu.", ::PathFindFileNameW(executable), status);
        CheckError(HRESULT_FROM_WIN32(ERROR_BAD_FORMAT));
    }
}

CString Convert(const CString& source, const CString& target, const Options& options, Workspace& work, CString& diagnostic)
{
    const CString from = Extension(source);
    const auto converter = std::find_if(std::begin(Converters), std::end(Converters),
        [&](const Converter& item) { return from == item.from && target == item.to; });
    if (converter == std::end(Converters) || !Available(*converter)) CheckError(HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED));
    CString path, arguments;
    if (from == L".fb3" || target == L".fb3") {
        CString name(::PathFindFileNameW(source));
        name = name.Left(name.GetLength() - from.GetLength()) + target;
        path = work.File(name);
        arguments = Quoted(source) + L" --output " + Quoted(work.Directory());
    } else {
        path = work.File(L"converted" + target);
        if (from == L".epub") {
            arguments = Quoted(source) + L" " + Quoted(path);
            if (!options.epubProfile.IsEmpty()) arguments += L" --profile " + options.epubProfile;
        } else {
            arguments = L"--input " + Quoted(source) + L" --output " + Quoted(path);
            if (!options.epubVersion.IsEmpty()) arguments += L" --version " + options.epubVersion;
        }
    }
    Run(U::GetProgDirFile(converter->program), arguments, diagnostic);
    if (!ExistingFile(path)) CheckError(HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND));
    return path;
}

void Publish(const CString& source, const CString& destination, bool overwrite)
{
    FbeExport::FileTransaction transaction;
    std::wstring staged;
    CheckError(transaction.Stage(std::wstring(destination), staged));
    if (!::CopyFileW(source, staged.c_str(), FALSE)) CheckError(HRESULT_FROM_WIN32(::GetLastError()));
    CheckError(transaction.Commit(overwrite));
}

void CheckOutput(const CString& source, const CString& destination, bool overwrite)
{
    if (FbeScripts::DocumentSave::SameFile(source, destination)) CheckError(E_INVALIDARG);
    const DWORD attr = ::GetFileAttributesW(destination);
    if (attr == INVALID_FILE_ATTRIBUTES) {
        const DWORD error = ::GetLastError();
        if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND) CheckError(HRESULT_FROM_WIN32(error));
    } else {
        if (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) CheckError(E_ACCESSDENIED);
        if (!overwrite) CheckError(HRESULT_FROM_WIN32(ERROR_FILE_EXISTS));
    }
}
}
}
