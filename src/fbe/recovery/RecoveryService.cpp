#include "stdafx.h"
#include "RecoveryService.h"
#include "..\\apputils.h"
#include "..\\FBDoc.h"
#include "..\\StartupTrace.h"
#include "..\\XmlDeclaration.h"
#include "..\\document\\DocumentXmlBytes.h"
#include <atomic>
#include <thread>

namespace FbeRecovery
{
struct RecoveryService::BackgroundSave
{
	CComPtr<IStream> marshaled;
	CString path, schemaPath, temporaryFile, archiveDigest;
	FictionBookFileType type = FictionBookFileType::Unknown;
	DocumentLocation location;
	std::thread worker;
	std::atomic<bool> finished{false};
	bool written = false;
	bool cancelled = false; // Owned and observed by the UI thread only.

	~BackgroundSave()
	{
		if (worker.joinable()) worker.join();
		if (marshaled) {
			LARGE_INTEGER start = {};
			if (SUCCEEDED(marshaled->Seek(start, STREAM_SEEK_SET, nullptr)))
				::CoReleaseMarshalData(marshaled);
		}
		if (!temporaryFile.IsEmpty()) ::DeleteFileW(temporaryFile);
	}

	bool Write()
	{
		if (FAILED(::CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return false;
		struct Apartment { ~Apartment() { ::CoUninitialize(); } } apartment;
		MSXML2::IXMLDOMDocument2* raw = nullptr;
		if (FAILED(::CoGetInterfaceAndReleaseStream(marshaled.Detach(), __uuidof(MSXML2::IXMLDOMDocument2),
			reinterpret_cast<void**>(&raw)))) return false;
		MSXML2::IXMLDOMDocument2Ptr document(raw, false);
		if (!FB::Doc::WriteBackgroundRecovery(document, type, schemaPath, path, temporaryFile)) return false;
		return !location.IsArchive() || RecoveryStore::HashSnapshot(temporaryFile, archiveDigest);
	}

	void Run() noexcept
	{
		try { written = Write(); }
		catch (...) {} // A failed write leaves the previous recovery copy intact.
		finished.store(true, std::memory_order_release);
	}
};

RecoveryService::RecoveryService() : m_written(false) {}
RecoveryService::~RecoveryService() = default;

bool RecoveryService::BeginBackground(FB::Doc& document, const DocumentLocation& location)
{
	if (m_background) return false;
	try {
		const CString path = m_store.SnapshotPath();
		if (!m_written && ::GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) return false;
		m_background = std::make_unique<BackgroundSave>();
		auto& job = *m_background;
		job.path = path;
		job.location = location;
		job.schemaPath = U::GetProgDirFile(L"FictionBook.xsd");
		const auto snapshot = document.PrepareBackgroundRecovery(path, job.type);
		if (snapshot && !job.cancelled) {
			CheckError(::CoMarshalInterThreadInterfaceInStream(__uuidof(MSXML2::IXMLDOMDocument2),
				snapshot.GetInterfacePtr(), &job.marshaled));
			job.worker = std::thread([pending = &job] { pending->Run(); });
			return true;
		}
	} catch (...) {}
	m_background.reset();
	return false;
}

BackgroundResult RecoveryService::FinishBackground(bool applicable, const DocumentLocation& currentLocation)
{
	if (!m_background) return BackgroundResult::Idle;
	// The worker publishes its result, temporary path and digest together.
	if (!m_background->finished.load(std::memory_order_acquire))
		return BackgroundResult::Pending;
	auto job = std::move(m_background);
	const auto& location = job->location;
	if (job->cancelled || !applicable || location.containerKind != currentLocation.containerKind ||
		location.storagePath != currentLocation.storagePath || location.entryPath != currentLocation.entryPath ||
		location.entryOccurrence != currentLocation.entryOccurrence || location.documentType != currentLocation.documentType ||
		location.containerLastWriteTime != currentLocation.containerLastWriteTime ||
		location.containerFileSize != currentLocation.containerFileSize)
		return BackgroundResult::Discarded;
	try {
		if (!job->written || (!m_written && ::GetFileAttributesW(job->path) != INVALID_FILE_ATTRIBUTES) ||
			!CommitPreparedSnapshot(job->temporaryFile, job->path, location, &job->archiveDigest))
			return BackgroundResult::Failed;
		job->temporaryFile.Empty();
		return BackgroundResult::Saved;
	} catch (...) {
		return BackgroundResult::Failed;
	}
}

bool RecoveryService::SaveSourceSnapshot(const CString& filename, const char* sourceText, size_t sourceTextLength, const DocumentLocation& location)
{
	CString temporaryFile;
	HANDLE file = INVALID_HANDLE_VALUE;
	StartupTrace::Event(L"recovery", L"R100", L"source recovery started");
	try
	{
		CString directory(filename);
		const int separator = directory.ReverseFind(L'\\');
		if (separator < 0) directory = L".\\";
		else directory.Delete(separator, directory.GetLength() - separator);
		wchar_t temporaryBuffer[MAX_PATH] = {};
		if (::GetTempFileName(directory, L"fbs", 0, temporaryBuffer) == 0) return false;
		temporaryFile = temporaryBuffer;
		file = ::CreateFile(temporaryFile, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
		if (file == INVALID_HANDLE_VALUE) throw ::GetLastError();
		DWORD written = 0;
		if (sourceTextLength > 0 && (!::WriteFile(file, sourceText, static_cast<DWORD>(sourceTextLength), &written, NULL) || written != static_cast<DWORD>(sourceTextLength))) throw ::GetLastError();
		if (!::FlushFileBuffers(file)) throw ::GetLastError();
		::CloseHandle(file); file = INVALID_HANDLE_VALUE;
		if (!CommitPreparedSnapshot(temporaryFile, filename, location)) throw E_FAIL;
		StartupTrace::Event(L"recovery", L"R110", L"source recovery completed");
		return true;
	}
	catch (...)
	{
		if (file != INVALID_HANDLE_VALUE) ::CloseHandle(file);
		if (!temporaryFile.IsEmpty()) ::DeleteFile(temporaryFile);
		StartupTrace::Error(L"recovery", L"R120", L"source recovery failed");
		return false;
	}
}

static bool PrepareSourceRecovery(FB::Doc* document, const char* sourceText, size_t length,
    std::vector<unsigned char>& encoded) try
{
    if (!document || !sourceText || length == 0 || length > INT_MAX) return false;
    const int chars = ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, sourceText, static_cast<int>(length), NULL, 0);
    if (chars <= 0) return false;
    CComBSTR text(chars);
    if (!text.m_str || ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, sourceText, static_cast<int>(length), text.m_str, chars) != chars) return false;
    bool valid = false; int line = 0, column = 0; CString message;
    const HRESULT result = document->ValidateForScripting(text, valid, line, column, message);
    if (FAILED(result) || !valid) return false;

    // Scintilla always stores UTF-8 bytes, even when the XML declaration
    // contains the user's chosen Save As encoding.
    const auto encoding = FbeExtractXmlDeclarationEncoding(std::wstring_view(text.m_str, static_cast<size_t>(chars)));
    if (encoding.empty() || _wcsicmp(encoding.c_str(), L"utf-8") == 0) return true;
    const auto snapshot = FB::Doc::CreateDetachedScriptingXml();
    snapshot->preserveWhiteSpace = VARIANT_TRUE;
    if (snapshot->loadXML(text.m_str) != VARIANT_TRUE) return false;
    encoded = FbeScripts::DocumentSave::Bytes(snapshot, true);
    return !encoded.empty();
}
catch (const _com_error&) { return false; }
catch (const CAtlException&) { return false; }
catch (const std::bad_alloc&) { return false; }

bool RecoveryService::Save(FB::Doc* document, bool documentChanged, bool sourceActive, bool sourceXmlInvalid,
	const char* sourceText, size_t sourceTextLength, const DocumentLocation& location)
{
	if (!document || !documentChanged) return false;
	// A forced save wins over any pending automatic write. The worker's
	// private output can never be committed after this synchronous save.
	if (m_background) {
        if (!m_background->worker.joinable()) return false;
        m_background->cancelled = true;
        // A running worker owns its private file. Do not join it on the UI
        // thread before the replacement snapshot is even prepared.
        if (m_background->finished.load(std::memory_order_acquire)) m_background.reset();
    }
	const CString snapshotPath(m_store.SnapshotPath());
	if (!m_written && ::GetFileAttributes(snapshotPath) != INVALID_FILE_ATTRIBUTES) return false;
    // Never replace a confirmed recovery copy with malformed source text.
    std::vector<unsigned char> encoded;
    const bool sourceSafe = !sourceActive || (!sourceXmlInvalid && PrepareSourceRecovery(document, sourceText, sourceTextLength, encoded));
    if (!sourceSafe) { StartupTrace::Warning(L"recovery", L"R131", L"source recovery skipped: source validation failed"); return false; }
	if (!encoded.empty()) {
		sourceText = reinterpret_cast<const char*>(encoded.data());
		sourceTextLength = encoded.size();
	}
	// Both synchronous and background writes share the same commit boundary.
    // Archive metadata is prepared before replacing the old recovery pair.
	const bool saved = sourceActive ? SaveSourceSnapshot(snapshotPath, sourceText, sourceTextLength, location) :
        (!sourceXmlInvalid && document->SaveRecoveryCopy(snapshotPath, [this, &location](const CString& temporary, const CString& destination) {
            return CommitPreparedSnapshot(temporary, destination, location);
        }));
	if (!saved && sourceXmlInvalid) StartupTrace::Warning(L"recovery", L"R130", L"source recovery skipped because source XML is invalid");
	return saved;
}

bool RecoveryService::CommitPreparedSnapshot(const CString& temporaryFile, const CString& destination,
    const DocumentLocation& location, const CString* preparedDigest)
{
    if (!location.IsArchive()) {
        return m_store.ReplacePreparedSnapshot(temporaryFile, destination) && FinishWrittenSnapshot();
    }
    bool published = false;
    const bool committed = m_store.ReplacePreparedArchiveSnapshot(temporaryFile, destination, location, preparedDigest, published);
    if (published) m_written = true;
    return committed;
}

bool RecoveryService::FinishWrittenSnapshot()
{
	m_written = true;
	wchar_t testMode[4] = {}, testFault[40] = {};
	if (::GetEnvironmentVariableW(L"FBE_NEXT_TEST_MODE", testMode, _countof(testMode)) == 1 && testMode[0] == L'1' &&
		::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_FAILURE", testFault, _countof(testFault)) && wcscmp(testFault, L"after-snapshot") == 0) {
		::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_FAILURE", nullptr);
		return false;
	}
	return true;
}

void RecoveryService::DeleteIfWritten()
{
	if (m_background) m_background->cancelled = true;
	if (!m_written) return;
	m_store.DeleteFiles();
	m_written = false;
}

bool RecoveryService::GetRestoreCandidate(bool hasCommandLineArguments, RestoreCandidate& candidate) const
{
	if (hasCommandLineArguments) return false;
	if (!m_store.RecoverInterruptedArchiveCommit()) {
		// A second instance may still be publishing, or rollback may need
		// another attempt. Preserve both files and do not offer a racing pair.
		StartupTrace::Warning(L"recovery", L"R132", L"interrupted archive recovery commit retained for retry");
		return false;
	}
	if (!m_store.HasSnapshot()) return false;
	candidate.snapshotPath = m_store.SnapshotPath();
	candidate.archiveBacked = m_store.ReadArchiveLocation(candidate.archiveLocation);
	return true;
}

void RecoveryService::CompleteRestore()
{
	if (m_background) m_background->cancelled = true;
	// Adopt the restored snapshot. Further autosaves may replace it, and
	// the normal successful-save path removes it after committing the book.
	m_written = true;
}

CString RecoveryService::SnapshotPath() const { return m_store.SnapshotPath(); }
}
