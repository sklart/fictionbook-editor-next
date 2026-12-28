#include "ConversionWorker.h"

#include "../ExportFileTransaction.h"

#include <objbase.h>
#include <fstream>
#include <utility>

namespace FbeConversion {
namespace {

namespace fs = std::filesystem;

struct Handle {
    HANDLE value;
    explicit Handle(HANDLE handle) : value(handle) {}
    ~Handle() { if (value) ::CloseHandle(value); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};

void RemoveStaging(const fs::path& directory)
{
    const auto attributes = ::GetFileAttributesW(directory.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) return;
    if (attributes & FILE_ATTRIBUTE_REPARSE_POINT) {
        ::RemoveDirectoryW(directory.c_str());
        return;
    }
    std::error_code error;
    fs::directory_iterator item(directory, error), end;
    for (; item != end && !error; item.increment(error)) {
        const auto flags = ::GetFileAttributesW(item->path().c_str());
        if (flags == INVALID_FILE_ATTRIBUTES) continue;
        if (flags & FILE_ATTRIBUTE_DIRECTORY) RemoveStaging(item->path());
        else ::DeleteFileW(item->path().c_str());
    }
    ::RemoveDirectoryW(directory.c_str());
}

struct Staging {
    fs::path directory, payload, output, message, scratch;

    explicit Staging(const fs::path& destination, bool isolateTemp)
    {
        GUID id{};
        wchar_t tag[40]{};
        if (FAILED(::CoCreateGuid(&id)) || !::StringFromGUID2(id, tag, _countof(tag))) return;
        const auto name = L".fbe-convert-" + std::wstring(tag);
        const auto local = destination.parent_path() / name;
        // Leave room for the format plugin's own temporary filenames. Final
        // publication still copies into a transaction next to the destination.
        constexpr size_t pluginPathReserve = 48;
        if ((local / L"files" / destination.filename()).native().size() >= MAX_PATH - pluginPathReserve) {
            wchar_t temporary[MAX_PATH]{};
            const auto length = ::GetTempPathW(_countof(temporary), temporary);
            if (length && length < _countof(temporary)) {
                const auto alternate = fs::path(temporary) / name;
                if (alternate.native().size() < local.native().size() && ::CreateDirectoryW(alternate.c_str(), nullptr))
                    directory = alternate;
            }
        }
        if (directory.empty()) {
            if (!::CreateDirectoryW(local.c_str(), nullptr)) return;
            directory = local;
        }
        const auto data = directory / L"files";
        if (!::CreateDirectoryW(data.c_str(), nullptr)) return;
        if (isolateTemp) {
            // The parent must be able to remove the importer's intermediate
            // files even when cancellation terminates the worker immediately.
            wchar_t temporary[MAX_PATH]{};
            const auto length = ::GetTempPathW(_countof(temporary), temporary);
            if (!length || length >= _countof(temporary)) return;
            const auto path = fs::path(temporary) / (name + L"-temp");
            if (!::CreateDirectoryW(path.c_str(), nullptr)) return;
            scratch = path;
        }
        payload = data;
        output = payload / destination.filename();
        message = directory / L"result-message";
    }

    ~Staging()
    {
        if (!scratch.empty()) RemoveStaging(scratch);
        if (!directory.empty()) RemoveStaging(directory);
    }
};

std::wstring QuoteArgument(const std::wstring& value)
{
    std::wstring result = L"\"";
    size_t slashes = 0;
    for (const wchar_t ch : value) {
        if (ch == L'\\') { ++slashes; continue; }
        result.append(ch == L'\"' ? 2 * slashes + 1 : slashes, L'\\');
        slashes = 0;
        result += ch;
    }
    result.append(2 * slashes, L'\\');
    return result + L'\"';
}

std::wstring ReadMessage(const fs::path& path)
{
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) return {};
    const auto bytes = static_cast<std::streamoff>(input.tellg());
    if (bytes < 0 || bytes > 1024 * 1024 || bytes % sizeof(wchar_t)) return {};
    std::wstring text(static_cast<size_t>(bytes) / sizeof(wchar_t), L'\0');
    input.seekg(0);
    input.read(reinterpret_cast<char*>(text.data()), bytes);
    return input ? text : std::wstring();
}

bool WriteWorkerText(const fs::path& path, const std::wstring& text)
{
    std::ofstream output(path, std::ios::binary);
    output.write(reinterpret_cast<const char*>(text.data()),
        static_cast<std::streamsize>(text.size() * sizeof(wchar_t)));
    output.close();
    return output.good();
}

fs::path WorkerInfoPath(fs::path message)
{
    return message += L".info";
}

struct CreatedFolders {
    std::vector<fs::path> paths;
    bool committed = false;
    ~CreatedFolders()
    {
        if (!committed) for (auto it = paths.rbegin(); it != paths.rend(); ++it)
            ::RemoveDirectoryW(it->c_str());
    }
};

HRESULT StagePayload(FbeExport::FileTransaction& transaction, const fs::path& sourceDirectory,
    const fs::path& destinationDirectory, const Job& job, CreatedFolders& folders)
{
    std::error_code error;
    fs::directory_iterator item(sourceDirectory, error), end;
    for (; item != end && !error; item.increment(error)) {
        const auto& input = item->path();
        const auto target = destinationDirectory / input.filename();
        const auto flags = ::GetFileAttributesW(input.c_str());
        if (flags == INVALID_FILE_ATTRIBUTES || (flags & FILE_ATTRIBUTE_REPARSE_POINT))
            return E_ACCESSDENIED;
        if (flags & FILE_ATTRIBUTE_DIRECTORY) {
            if (::CreateDirectoryW(target.c_str(), nullptr)) folders.paths.push_back(target);
            else if (::GetLastError() != ERROR_ALREADY_EXISTS)
                return HRESULT_FROM_WIN32(::GetLastError());
            const auto directoryFlags = ::GetFileAttributesW(target.c_str());
            if (directoryFlags == INVALID_FILE_ATTRIBUTES || !(directoryFlags & FILE_ATTRIBUTE_DIRECTORY)
                || (directoryFlags & FILE_ATTRIBUTE_REPARSE_POINT)) return E_ACCESSDENIED;
            const auto staged = StagePayload(transaction, input, target, job, folders);
            if (FAILED(staged)) return staged;
        } else {
            std::error_code equivalentError;
            if (fs::equivalent(job.source, target, equivalentError)) return E_ACCESSDENIED;
            if (target != job.destination && !_wcsicmp(target.extension().c_str(), job.source.extension().c_str()))
                return E_ACCESSDENIED;
            std::wstring temporary;
            const auto staged = transaction.Stage(target.native(), temporary);
            if (FAILED(staged)) return staged;
            if (!::CopyFileW(input.c_str(), temporary.c_str(), FALSE))
                return HRESULT_FROM_WIN32(::GetLastError());
        }
    }
    return error ? HRESULT_FROM_WIN32(error.value()) : S_OK;
}

HRESULT Publish(const Staging& staging, const Job& job, bool replace, bool preserveTimestamp)
{
    const auto file = ::GetFileAttributesW(staging.output.c_str());
    if (file == INVALID_FILE_ATTRIBUTES || (file & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))
        return STG_E_READFAULT;
    if (preserveTimestamp) {
        std::error_code error;
        const auto timestamp = fs::last_write_time(job.source, error);
        if (!error) fs::last_write_time(staging.output, timestamp, error);
        if (error) return HRESULT_FROM_WIN32(error.value());
    }
    CreatedFolders folders;
    FbeExport::FileTransaction transaction;
    const auto staged = StagePayload(transaction, staging.payload, job.destination.parent_path(), job, folders);
    const auto committed = FAILED(staged) ? staged : transaction.Commit(replace);
    folders.committed = SUCCEEDED(committed);
    return committed;
}

}

WorkerExit SaveWorkerResult(const JobResult& result, const fs::path& message)
{
    if (!WriteWorkerText(message, result.message)) return WorkerExit::Error;
    if (!result.information.empty()) WriteWorkerText(WorkerInfoPath(message), result.information);
    switch (result.outcome) {
    case Outcome::Success: return WorkerExit::Success;
    case Outcome::Warning: return WorkerExit::Warning;
    case Outcome::Cancelled: return WorkerExit::Cancelled;
    default: return WorkerExit::Error;
    }
}

std::wstring LoadWorkerProfile(const fs::path& path)
{
    return ReadMessage(path);
}

JobResult RunIsolatedConversion(const fs::path& worker, const Job& job, bool replace,
    const std::function<bool()>& isCancelled, const std::wstring& profile,
    std::chrono::seconds timeout, bool preserveTimestamp)
{
    if (isCancelled && isCancelled()) return {Outcome::Cancelled, {}};
    std::error_code error;
    fs::create_directories(job.destination.parent_path(), error);
    if (error) return {Outcome::Error, L"Could not create the output directory"};
    const Staging staging(job.destination, job.sourceFormat == L"mobi");
    if (staging.payload.empty()) return {Outcome::Error, L"Could not create the staging directory"};
    fs::path settings;
    if (!profile.empty()) {
        settings = staging.directory / L"profile";
        if (profile.size() > 512 * 1024 || !WriteWorkerText(settings, profile))
            return {Outcome::Error, L"Could not stage the conversion profile"};
    }
    std::wstring command = QuoteArgument(worker.native()) + L" --worker-convert "
        + QuoteArgument(job.source.native()) + L" " + QuoteArgument(staging.output.native())
        + L" " + QuoteArgument(job.sourceFormat) + L" " + QuoteArgument(job.targetFormat)
        + L" " + QuoteArgument(staging.message.native()) + L" " + QuoteArgument(settings.native());
    if (!staging.scratch.empty()) command += L" " + QuoteArgument(staging.scratch.native());

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION processInfo{};
    // The worker exchanges results through files and does not use a console.
    if (!::CreateProcessW(worker.c_str(), command.data(), nullptr, nullptr, FALSE,
        DETACHED_PROCESS | CREATE_SUSPENDED, nullptr, nullptr, &startup, &processInfo))
        return {Outcome::Error, L"Could not start the conversion worker"};
    const Handle process(processInfo.hProcess), thread(processInfo.hThread);
    const Handle group(::CreateJobObjectW(nullptr, nullptr));
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    const bool joined = group.value && ::SetInformationJobObject(group.value, JobObjectExtendedLimitInformation,
        &limits, sizeof(limits)) && ::AssignProcessToJobObject(group.value, process.value);
    const auto stop = [&]() {
        constexpr auto code = static_cast<UINT>(WorkerExit::Cancelled);
        if (!joined || !::TerminateJobObject(group.value, code)) ::TerminateProcess(process.value, code);
        ::WaitForSingleObject(process.value, INFINITE);
    };
    if (::ResumeThread(thread.value) == static_cast<DWORD>(-1)) {
        stop();
        return {Outcome::Error, L"Could not resume the conversion worker"};
    }
    DWORD wait = WAIT_TIMEOUT;
    const auto started = std::chrono::steady_clock::now();
    while ((wait = ::WaitForSingleObject(process.value, 50)) == WAIT_TIMEOUT) {
        if (isCancelled && isCancelled()) {
            stop();
            return {Outcome::Cancelled, {}};
        }
        if (timeout.count() > 0 && std::chrono::steady_clock::now() - started >= timeout) {
            stop();
            return {Outcome::Error, L"Conversion worker exceeded its time limit"};
        }
    }
    DWORD code = 0;
    if (wait != WAIT_OBJECT_0 || !::GetExitCodeProcess(process.value, &code)) {
        stop();
        return {Outcome::Error, L"Could not read the conversion worker status"};
    }
    if (code == static_cast<DWORD>(WorkerExit::Cancelled) || (isCancelled && isCancelled()))
        return {Outcome::Cancelled, ReadMessage(staging.message)};
    auto message = ReadMessage(staging.message);
    if (code != static_cast<DWORD>(WorkerExit::Success) && code != static_cast<DWORD>(WorkerExit::Warning)) {
        if (message.empty()) message = L"Conversion worker failed (exit " + std::to_wstring(code) + L")";
        return {Outcome::Error, std::move(message), ReadMessage(WorkerInfoPath(staging.message))};
    }
    const auto published = Publish(staging, job, replace, preserveTimestamp);
    if (published == HRESULT_FROM_WIN32(ERROR_FILE_EXISTS) || published == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS))
        return {Outcome::Skipped, L"The output file already exists"};
    if (FAILED(published)) return {Outcome::Error, L"Could not commit the converted file"};
    return {code == static_cast<DWORD>(WorkerExit::Success) ? Outcome::Success : Outcome::Warning,
        std::move(message), ReadMessage(WorkerInfoPath(staging.message))};
}

}
