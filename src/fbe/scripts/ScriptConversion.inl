#include "../../common/ExportFileTransaction.h"
#include "../../common/conversion/ConversionProfile.h"
#include "../../common/conversion/ConversionWorker.h"
#include "../../common/conversion/PluginCatalog.h"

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

std::vector<FbeConversion::PluginDescriptor> Catalog()
{
    if (!ExistingFile(U::GetProgDirFile(L"FBEConvertCLI.exe"))) return {};
    return FbeConversion::ReadPluginCatalog(U::GetProgDirFile(L"Plugins\\plugins.json").GetString());
}

CString Formats(bool importing)
{
    CString json = L"{\"schemaVersion\":1,\"formats\":[\"fb2\",\"fbd\"";
    if (importing) json += L",\"zip\",\"rar\"";
    const auto catalog = Catalog();
    const auto direction = importing ? FbeConversion::Direction::Import : FbeConversion::Direction::Export;
    for (const auto* format : {L"fb3", L"epub"}) {
        if (FbeConversion::FindConverter(catalog, direction, format))
            json += L"," + JsonString(format);
    }
    return json + L"]}";
}

CString Extension(const CString& path)
{
    CString extension(::PathFindExtensionW(path));
    extension.MakeLower();
    return extension;
}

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
    CString File(const CString& leaf)
    {
        const CString path = directory + L"\\" + leaf;
        files.insert(path);
        return path;
    }
};

CString Convert(const CString& source, const CString& target, const Options& options, Workspace& work, CString& diagnostic)
{
    using namespace FbeConversion;
    const CString from = Extension(source);
    const bool importing = target == L".fb2";
    const CString format = importing ? from : target;
    const auto catalog = Catalog();
    if ((!importing && from != L".fb2") || (format != L".fb3" && format != L".epub")
        || !FindConverter(catalog, importing ? Direction::Import : Direction::Export, format.Mid(1).GetString())) {
        CheckError(HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED));
    }
    const CString path = work.File(L"converted" + target);
    Job job;
    job.source = source.GetString();
    job.destination = path.GetString();
    job.sourceFormat = from.Mid(1).GetString();
    job.targetFormat = target.Mid(1).GetString();
    std::wstring settings;
    if (from == L".epub" && !options.epubProfile.IsEmpty())
        settings = L"{\"schemaVersion\":1,\"values\":{\"Preset\":" + ProfileString(options.epubProfile.GetString()) + L"}}";
    if (target == L".epub" && !options.epubVersion.IsEmpty())
        settings = L"{\"schemaVersion\":1,\"values\":{\"EpubVersion\":" + std::wstring(options.epubVersion.GetString()) + L"}}";
    const auto result = RunIsolatedConversion(U::GetProgDirFile(L"FBEConvertCLI.exe").GetString(),
        job, false, FbeScripts::ScriptCancellationRequested, settings);
    diagnostic = result.message.c_str();
    if (result.outcome == Outcome::Cancelled) CheckError(HRESULT_FROM_WIN32(ERROR_CANCELLED));
    if (result.outcome != Outcome::Success && result.outcome != Outcome::Warning)
        CheckError(HRESULT_FROM_WIN32(ERROR_BAD_FORMAT));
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
