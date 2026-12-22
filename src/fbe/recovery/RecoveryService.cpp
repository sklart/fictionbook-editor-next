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
    GUID identity = GUID_NULL;
    FB::Doc* uiDocument = nullptr; // UI-only; dereferenced only after the caller validates identity.
    std::shared_ptr<FB::Doc::BackgroundRecoveryPreparation> preparation;
    bool built = false;
    bool uiStepActive = false;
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

    struct UiStep
    {
        explicit UiStep(bool& value) : active(value) { active = true; }
        ~UiStep() { active = false; }
        bool& active;
    };

    void Cancel()
    {
        cancelled = true;
        if (!uiStepActive && !worker.joinable()) {
            // Leave a small discarded-result tombstone for the next poll, not
            // a preparation retaining a document or its large HTML snapshot.
            preparation.reset();
            uiDocument = nullptr;
            finished.store(true, std::memory_order_release);
        }
    }

    bool MatchesLocation(const DocumentLocation& current) const
    {
        return location.containerKind == current.containerKind && location.storagePath == current.storagePath &&
            location.entryPath == current.entryPath && location.entryOccurrence == current.entryOccurrence &&
            location.documentType == current.documentType && location.containerLastWriteTime == current.containerLastWriteTime &&
            location.containerFileSize == current.containerFileSize;
    }

    void StartWorker(const MSXML2::IXMLDOMDocument2Ptr& snapshot)
    {
        CheckError(::CoMarshalInterThreadInterfaceInStream(__uuidof(MSXML2::IXMLDOMDocument2),
            snapshot.GetInterfacePtr(), &marshaled));
        worker = std::thread([this] { Run(); });
        preparation.reset();
        uiDocument = nullptr;
        if (StartupTrace::Enabled()) StartupTrace::Event(L"recovery", L"R136", L"background worker started");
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

RecoveryService::RecoveryService() = default;
RecoveryService::~RecoveryService() = default;

bool RecoveryService::BeginBackground(FB::Doc& document, const DocumentLocation& location)
{
	if (m_background) return false;
	try {
		if (!RetryPendingCleanup()) return false;
		const CString path = m_store.SnapshotPath();
		if (!m_ownership.valid && ::GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) return false;
		m_background = std::make_unique<BackgroundSave>();
		auto& job = *m_background;
        BackgroundSave::UiStep step(job.uiStepActive);
		job.path = path;
		job.location = location;
        job.identity = document.ClipboardIdentity();
        job.uiDocument = &document;
		job.schemaPath = U::GetProgDirFile(L"FictionBook.xsd");
        // If a staged preparation was interrupted by a real edit, the next
        // attempt for that document uses the uninterrupted capture once.
        // Consequently continuous typing cannot indefinitely postpone recovery.
        const bool immediate = m_immediateRetryIdentity == job.identity;
        m_immediateRetryIdentity = GUID_NULL;
        if (immediate) {
            const auto snapshot = document.PrepareBackgroundRecovery(path, job.type);
            if (snapshot && !job.cancelled) {
                job.StartWorker(snapshot);
                return true;
            }
        } else {
            job.preparation = document.CaptureBackgroundRecoveryPreparation(path, job.type);
            if (job.preparation && !job.cancelled) return true;
        }
	} catch (...) {}
	m_background.reset();
	return false;
}

BackgroundResult RecoveryService::FinishBackground(bool applicable, const DocumentLocation& currentLocation, bool preparationApplicable)
{
	if (!m_background) return BackgroundResult::Idle;
    auto& pending = *m_background;
    // COM/script reentrancy cannot advance or destroy a stage while it runs.
    if (pending.uiStepActive) return BackgroundResult::Pending;
    if (pending.preparation) {
        if (pending.cancelled || !applicable || !pending.MatchesLocation(currentLocation)) {
            m_background.reset();
            return BackgroundResult::Discarded;
        }
        if (!preparationApplicable) {
            m_immediateRetryIdentity = pending.identity;
            m_background.reset();
            return BackgroundResult::Discarded;
        }
        using Result = FB::Doc::RecoveryPreparationResult;
        Result result = Result::Failed;
        try {
            BackgroundSave::UiStep step(pending.uiStepActive);
            if (!pending.built) {
                result = pending.uiDocument->BuildBackgroundRecoveryPreparation(*pending.preparation);
                pending.built = result == Result::Ready;
            } else {
                MSXML2::IXMLDOMDocument2Ptr snapshot;
                result = pending.uiDocument->VerifyBackgroundRecoveryPreparation(*pending.preparation, snapshot);
                if (result == Result::Ready && !pending.cancelled) pending.StartWorker(snapshot);
            }
        } catch (...) { result = Result::Failed; }
        // A cancellation during COM marshalling must not join an already
        // launched worker on the GUI thread; let the usual poll discard it.
        if (pending.worker.joinable()) return BackgroundResult::Pending;
        if (pending.cancelled || result != Result::Ready) {
            if (!pending.cancelled && result == Result::Changed) m_immediateRetryIdentity = pending.identity;
            const bool discard = pending.cancelled || result == Result::Changed;
            m_background.reset();
            return discard ? BackgroundResult::Discarded : BackgroundResult::Failed;
        }
        // Return to the message loop between capture, conversion, live-state
        // verification and worker publication. Never pump messages in a stage.
        return BackgroundResult::Pending;
    }
	// The worker publishes its result, temporary path and digest together.
	if (!pending.finished.load(std::memory_order_acquire)) return BackgroundResult::Pending;
	auto job = std::move(m_background);
	const auto& location = job->location;
	if (job->cancelled || !applicable || !job->MatchesLocation(currentLocation)) return BackgroundResult::Discarded;
	try {
		if (!job->written || (!m_ownership.valid && ::GetFileAttributesW(job->path) != INVALID_FILE_ATTRIBUTES) ||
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
    m_immediateRetryIdentity = GUID_NULL;
	if (m_background) {
        if (m_background->uiStepActive) return false;
        m_background->cancelled = true;
        // A pending UI preparation has no worker and can be discarded now.
        // A running worker owns its private file; never join it before the
        // replacement snapshot has even been prepared.
        if (!m_background->worker.joinable() || m_background->finished.load(std::memory_order_acquire)) m_background.reset();
    }
	if (!RetryPendingCleanup()) return false;
	const CString snapshotPath(m_store.SnapshotPath());
	if (!m_ownership.valid && ::GetFileAttributes(snapshotPath) != INVALID_FILE_ATTRIBUTES) return false;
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
        return m_store.ReplacePreparedSnapshot(temporaryFile, destination, &m_ownership) && FinishWrittenSnapshot();
    }
    bool published = false;
    return m_store.ReplacePreparedArchiveSnapshot(temporaryFile, destination, location, preparedDigest, published, &m_ownership);
}

bool RecoveryService::FinishWrittenSnapshot()
{
	wchar_t testMode[4] = {}, testFault[40] = {};
	if (::GetEnvironmentVariableW(L"FBE_NEXT_TEST_MODE", testMode, _countof(testMode)) == 1 && testMode[0] == L'1' &&
		::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_FAILURE", testFault, _countof(testFault)) && wcscmp(testFault, L"after-snapshot") == 0) {
		::SetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_FAILURE", nullptr);
		return false;
	}
	return true;
}

bool RecoveryService::DeleteIfWritten()
{
    m_immediateRetryIdentity = GUID_NULL;
	if (m_background) m_background->Cancel();
	if (m_ownership.valid) m_cleanupPending = true;
    return RetryPendingCleanup();
}

bool RecoveryService::RetryPendingCleanup()
{
    if (!m_cleanupPending) return true;
    try {
        const auto result = m_store.DeleteFiles(&m_ownership);
        if (result == RecoveryCleanupResult::Complete || result == RecoveryCleanupResult::AlreadyAbsent) {
            m_cleanupPending = false;
            try { StartupTrace::Event(L"recovery", L"R137", L"cleanup completed"); } catch (...) {}
            return true;
        }
        if (result == RecoveryCleanupResult::Foreign) {
            m_ownership = {};
            m_cleanupPending = false;
            StartupTrace::Warning(L"recovery", L"R137", L"cleanup skipped: snapshot identity changed");
        } else {
            StartupTrace::Warning(L"recovery", L"R137", result == RecoveryCleanupResult::Busy
                ? L"cleanup postponed: transaction busy" : L"cleanup postponed: file operation failed");
        }
    } catch (...) {} // A cleanup error must not turn a committed user Save into a failure.
    return false;
}

bool RecoveryService::GetRestoreCandidate(bool hasCommandLineArguments, RestoreCandidate& candidate) const
{
	if (hasCommandLineArguments) return false;
	const auto result = m_store.ReadRestoreCandidate(candidate.ownership, candidate.archiveLocation, candidate.archiveBacked);
    if (result != RecoveryCandidateResult::Ready) {
        if (result == RecoveryCandidateResult::Unavailable)
            StartupTrace::Warning(L"recovery", L"R132", L"interrupted archive recovery commit retained for retry");
        return false;
    }
	candidate.snapshotPath = m_store.SnapshotPath();
	return true;
}

bool RecoveryService::AcquireRestoreLease(const RestoreCandidate& candidate, CHandle& lease) const
{
    try {
        return candidate.snapshotPath == m_store.SnapshotPath() && m_store.AcquireRestoreLease(candidate.ownership, lease);
    } catch (...) {
        return false;
    }
}

void RecoveryService::CompleteRestore(const RestoreCandidate& candidate)
{
    m_immediateRetryIdentity = GUID_NULL;
	if (m_background) m_background->Cancel();
    // Adopt only the previously identified snapshot, not one another process
    // may have published while the user was answering the recovery prompt.
    m_ownership = {};
    m_cleanupPending = false;
    try {
        if (m_store.ConfirmOwnership(candidate.ownership)) {
            m_ownership = candidate.ownership;
            return;
        }
        StartupTrace::Warning(L"recovery", L"R137", L"restore ownership unavailable: snapshot identity changed");
    } catch (...) {} // An adoption failure must not discard the restored document.
}

CString RecoveryService::SnapshotPath() const { return m_store.SnapshotPath(); }
}
