#include "stdafx.h"
#include "Fb2OperationOutput.h"
#include "../RuntimeLocalization.h"
#include "../../common/ExportFileTransaction.h"
#include <optional>
#include <shlwapi.h>

namespace Fb2Operations {
namespace {

Error OutputError(const wchar_t* suffix, const wchar_t* fallback)
{
    const auto key = std::wstring(L"fbe.fb2_operations.output_") + suffix;
    return Error{FbeLoadRuntimeStringByKey(key.c_str(), fallback).GetString()};
}

void CheckCancellation(const Cancel& cancel)
{
    if (cancel && cancel()) throw _com_error(HRESULT_FROM_WIN32(ERROR_CANCELLED));
}

std::wstring AbsoluteFilePath(const std::wstring& path)
{
    if (path.empty() || path.find(L'\0') != std::wstring::npos)
        throw OutputError(L"bad_path", L"Invalid or too long file path.");
    wchar_t buffer[MAX_PATH] = {};
    const DWORD length = ::GetFullPathNameW(path.c_str(), _countof(buffer), buffer, nullptr);
    if (!length || length >= _countof(buffer))
        throw OutputError(L"bad_path", L"Invalid or too long file path.");
    const std::wstring absolute(buffer, length);
    const bool drivePath = absolute.size() >= 3 && absolute[1] == L':' && absolute[2] == L'\\';
    const bool uncPath = absolute.compare(0, 2, L"\\\\") == 0 &&
        absolute.compare(0, 4, L"\\\\?\\") != 0 && absolute.compare(0, 4, L"\\\\.\\") != 0;
    if ((!drivePath && !uncPath) || absolute.find(L':', drivePath ? 2 : 0) != std::wstring::npos)
        throw OutputError(L"regular_path", L"Expected a regular file path.");
    return absolute;
}

bool MissingFile(DWORD error)
{
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

bool SameFile(const BY_HANDLE_FILE_INFORMATION& left, const BY_HANDLE_FILE_INFORMATION& right)
{
    return left.dwVolumeSerialNumber == right.dwVolumeSerialNumber &&
        left.nFileIndexHigh == right.nFileIndexHigh && left.nFileIndexLow == right.nFileIndexLow;
}

BY_HANDLE_FILE_INFORMATION FileIdentity(HANDLE handle)
{
    BY_HANDLE_FILE_INFORMATION info = {};
    if (!::GetFileInformationByHandle(handle, &info))
        throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));
    return info;
}

struct InputFile {
    std::wstring path;
    bool snapshot;
    bool cover = false;
};

struct HandleCloser {
    void operator()(HANDLE handle) const noexcept { ::CloseHandle(handle); }
};
using FileGuard = std::unique_ptr<void, HandleCloser>;

std::vector<InputFile> InputFiles(const std::vector<Source>& inputs, const std::wstring& externalCoverPath)
{
    std::vector<InputFile> files;
    for (const auto& source : inputs) {
        if (!source.path.empty())
            files.push_back({AbsoluteFilePath(source.path), !source.xml.empty()});
    }
    if (!externalCoverPath.empty()) files.push_back({AbsoluteFilePath(externalCoverPath), true, true});
    return files;
}

std::optional<BY_HANDLE_FILE_INFORMATION> ProtectInputs(
    const std::wstring& target, const std::vector<InputFile>& files, bool overwrite,
    std::vector<FileGuard>& guards)
{
    guards.reserve(files.size());
    const DWORD attributes = ::GetFileAttributesW(target.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES && !MissingFile(::GetLastError()))
        throw OutputError(L"inspect", L"Unable to inspect the destination file.");
    if (attributes != INVALID_FILE_ATTRIBUTES &&
        (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))
        throw OutputError(L"regular_destination", L"The destination must be a regular file.");

    const HANDLE opened = ::CreateFileW(target.c_str(), FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    const bool targetExists = opened != INVALID_HANDLE_VALUE;
    if (!targetExists && (attributes != INVALID_FILE_ATTRIBUTES || !MissingFile(::GetLastError())))
        throw OutputError(L"inspect", L"Unable to inspect the destination file.");
    const FileGuard targetHandle(targetExists ? opened : nullptr);
    const auto targetId = targetExists ? FileIdentity(targetHandle.get()) : BY_HANDLE_FILE_INFORMATION{};
    for (const auto& file : files) {
        const auto inputTarget = [&] {
            return file.cover ? OutputError(L"source_cover", L"The destination refers to the selected cover image. Choose another name.") :
                OutputError(L"source", L"The destination refers to an input FB2 file. Choose another name.");
        };
        if (::CompareStringOrdinal(target.c_str(), -1, file.path.c_str(), -1, TRUE) == CSTR_EQUAL)
            throw inputTarget();
        // Keep each input open without FILE_SHARE_DELETE through publication.
        // This also protects a source reached through a new hard-link alias.
        HANDLE input = ::CreateFileW(file.path.c_str(), GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (input == INVALID_HANDLE_VALUE) {
            if (file.snapshot && MissingFile(::GetLastError())) continue;
            throw OutputError(L"protect", L"Unable to protect an input FB2 file during publication.");
        }
        FileGuard guard(input);
        if (targetExists && SameFile(targetId, FileIdentity(guard.get())))
            throw inputTarget();
        guards.push_back(std::move(guard));
    }
    if (!overwrite && targetExists)
        throw OutputError(L"exists", L"The destination already exists.");
    return targetExists ? std::optional<BY_HANDLE_FILE_INFORMATION>(targetId) : std::nullopt;
}

}

struct StagedOutput::State {
    std::wstring target;
    std::vector<InputFile> inputs;
    bool overwrite;
    std::optional<BY_HANDLE_FILE_INFORMATION> existingTarget;
    FbeExport::FileTransaction transaction;

    State(const std::wstring& path, const std::vector<Source>& sources, bool replace, const std::wstring& externalCoverPath)
        : target(AbsoluteFilePath(path)), inputs(InputFiles(sources, externalCoverPath)), overwrite(replace) {}
};

void CheckOutputTarget(const std::wstring& target, const std::vector<Source>& inputs, bool overwrite,
    const std::wstring& externalCoverPath)
{
    std::vector<FileGuard> guards;
    ProtectInputs(AbsoluteFilePath(target), InputFiles(inputs, externalCoverPath), overwrite, guards);
}

StagedOutput::StagedOutput(const Result& result, const std::wstring& target, const std::vector<Source>& inputs,
    const std::wstring& schemaPath, bool overwrite, const Cancel& cancel, std::vector<std::wstring>* warnings,
    const std::atomic_bool* cancelled, const OperationProgress& progress)
    : state_(std::make_unique<State>(target, inputs, overwrite, result.externalCoverPath))
{
    {
        std::vector<FileGuard> guards;
        state_->existingTarget = ProtectInputs(state_->target, state_->inputs, overwrite, guards);
    }
    if (progress) progress(OperationPhase::Validate);
    Validate(result.document, schemaPath, cancel);
    CheckCancellation(cancel);
    std::wstring temporary;
    const auto staged = state_->transaction.Stage(state_->target, temporary);
    if (FAILED(staged)) throw _com_error(staged);
    const bool zip = IsFb2Zip(state_->target);
    FbeExport::FileTransaction rawStage;
    auto xmlPath = temporary;
    if (zip) {
        const auto raw = rawStage.Stage(state_->target, xmlPath);
        if (FAILED(raw)) throw _com_error(raw);
    }
    if (progress) progress(OperationPhase::Write);
    CheckCancellation(cancel);
    if (cancel) {
        CComPtr<IStream> output;
        const auto opened = ::SHCreateStreamOnFileEx(xmlPath.c_str(), STGM_WRITE | STGM_SHARE_EXCLUSIVE | STGM_CREATE,
            0, FALSE, nullptr, &output);
        if (FAILED(opened)) throw _com_error(opened);
        const auto stream = CancellableStream(output, cancel);
        try { result.document->save(_variant_t(static_cast<IUnknown*>(stream))); }
        catch (const _com_error&) {
            CheckCancellation(cancel);
            throw;
        }
        const auto committed = output->Commit(STGC_DEFAULT);
        if (FAILED(committed)) throw _com_error(committed);
    } else result.document->save(xmlPath.c_str());
    CheckCancellation(cancel);
    Source saved{temporary, {}};
    if (zip) {
        CComPtr<IStream> input;
        const auto opened = ::SHCreateStreamOnFileEx(xmlPath.c_str(), STGM_READ | STGM_SHARE_DENY_WRITE,
            0, FALSE, nullptr, &input);
        if (FAILED(opened)) throw _com_error(opened);
        STATSTG info{};
        const auto stat = input->Stat(&info, STATFLAG_NONAME);
        if (FAILED(stat)) throw _com_error(stat);
        const auto name = state_->target.substr(state_->target.find_last_of(L"\\/") + 1);
        FbeArchive::Entry entry;
        entry.path = name.substr(0, name.size() - 4).c_str();
        entry.documentType = FictionBookFileType::Fb2;
        entry.uncompressedSize = info.cbSize.QuadPart;
        FbeArchive::Error error;
        if (!FbeArchive::WriteZipDocument(temporary.c_str(), entry, input, error, cancel)) {
            CheckCancellation(cancel);
            if (error.code == FbeArchive::ErrorCode::EntryTooLarge)
                throw OutputError(L"zip_size", L"The FB2 document exceeds the ZIP size limit.");
            throw OutputError(L"zip_write", L"Could not write the FB2 ZIP archive.");
        }
        saved.archiveEntry = std::move(entry);
    }

    if (progress) progress(OperationPhase::Validate);
    const auto reopened = Load(saved, cancel);
    Validate(reopened, schemaPath, cancel);
    std::vector<std::wstring> ignored;
    ValidateSemantics(reopened, cancel, warnings ? *warnings : ignored, cancelled);
}

StagedOutput::~StagedOutput() = default;

void StagedOutput::Commit(const Cancel& cancel)
{
    std::vector<FileGuard> guards;
    const auto current = ProtectInputs(state_->target, state_->inputs, state_->overwrite, guards);
    const auto& expected = state_->existingTarget;
    if (current.has_value() != expected.has_value() ||
        (current && (!SameFile(*current, *expected) ||
            current->nFileSizeHigh != expected->nFileSizeHigh ||
            current->nFileSizeLow != expected->nFileSizeLow ||
            ::CompareFileTime(&current->ftLastWriteTime, &expected->ftLastWriteTime) != 0)))
        throw OutputError(L"changed", L"The destination changed while preparing the FB2 file.");
    CheckCancellation(cancel);
    const auto committed = state_->transaction.Commit(expected.has_value());
    if (FAILED(committed)) {
        if (const auto* backup = state_->transaction.UnrestoredBackup()) {
            auto error = OutputError(L"restore_failed",
                L"Could not restore the previous file. Backup beside the destination");
            error.message += L" — " + backup->substr(backup->find_last_of(L"\\/") + 1);
            throw error;
        }
        throw _com_error(committed);
    }
}

void WriteOutput(const Result& result, const std::wstring& target, const std::vector<Source>& inputs,
    const std::wstring& schemaPath, bool overwrite, const Cancel& cancel, std::vector<std::wstring>* warnings)
{
    StagedOutput output(result, target, inputs, schemaPath, overwrite, cancel, warnings);
    output.Commit(cancel);
}

}
