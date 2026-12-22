#include "../stdafx.h"
#include "../../common/diagnostics/TraceZone.h"
#include "SourceViewSession.h"
#include "SourceDocumentTransfer.h"
#include "SourceViewDiagnostics.h"
#include "ui/SourceEditorControl.h"
#include "../apputils.h"
#include "../utils/utils.h"
#include "../FBDoc.h"
#include "Scintilla.h"
#include "../view/EditorSelectionState.h"
#include "../testing/RuntimeTestScenarioMode.h"
#include <algorithm>
#include <memory>
#include <optional>
#include "../binary/BinaryMemoryAttribution.h"

SourceViewSession::SourceViewSession(SourceEditorControl& source, FB::Doc*& document,
	EditorSelectionState& selection, IBodySourceSelectionMapper& selectionMapper) :
	m_source(source), m_document(document), m_selection(selection), m_selectionMapper(selectionMapper),
	m_memoryProfilingEnabled(false), m_documentChanged(false)
{
}

void SourceViewSession::SetInterfaceLanguage(const CString& language)
{
	m_interfaceLanguage = language;
}

void SourceViewSession::SetSourceEncoding(const CString& encoding)
{
	m_sourceEncoding = encoding;
}

void SourceViewSession::SetMemoryProfilingEnabled(bool enabled)
{
	m_memoryProfilingEnabled = enabled;
}

bool SourceViewSession::DocumentChanged() const
{
	return m_documentChanged;
}

const SourceDocumentApplyResult& SourceViewSession::LastApplyResult() const
{
	return m_lastApplyResult;
}

void SourceViewSession::BeginSaveSynchronization()
{
	if (!m_preSaveBodyClean) m_preSaveBodyClean = !m_document->DocChanged();
}

bool SourceViewSession::IsModified() const
{
	if (m_source.SendMessage(SCI_GETMODIFY)) return true;
	return m_preSaveBodyClean ? !*m_preSaveBodyClean : m_document->DocChanged();
}

EditorSourceOperationResult SourceViewSession::CommitSourceDocument()
{
	FBE_TRACE_ZONE("Source.CommitDocument");
	FbeSourceDiagnostics::SourceViewPhaseProfiler profiler(m_memoryProfilingEnabled &&
		RuntimeTests::IsScenario(L"large-text-workload"));
	profiler.Mark("source commit started", L"SV110");
	m_documentChanged = false;
	m_lastApplyResult = SourceDocumentApplyResult();
	m_selection.BodySource().sourceToBodyTransferred = false;
	const bool sourceModified = m_source.SendMessage(SCI_GETMODIFY) != 0;
	// If a save failed after synchronizing Body and the user has undone Source
	// back to its save point, rebuild Body from that restored buffer too.
	const bool restoreBaseline = !sourceModified && m_preSaveBodyClean.has_value();
	const bool sourceChanged = sourceModified || restoreBaseline;
	const auto& transferred = m_selection.BodySource();
	if (!sourceChanged && m_serializedBufferCurrent && m_savedXml &&
		m_serializedSourceCache.xml == m_savedXml && !m_document->DocRelChanged() &&
		!m_document->SourceProjectionCheckpointDisplaced() &&
		m_originalBodySelectionVersion >= 0 && m_document->m_body.GetVersionNumber() == m_originalBodySelectionVersion &&
		transferred.bodyToSourceTransferred && m_selection.BodyRange() &&
		m_source.SendMessage(SCI_GETSELECTIONSTART) == transferred.sourceStart &&
		m_source.SendMessage(SCI_GETSELECTIONEND) == transferred.sourceEnd)
	{
		// Both views still describe the same document and the same selection.
		// Returning to the original live HTML range avoids reparsing the XML
		// just to reconstruct an endpoint that has not moved.
		m_selection.BodySource().sourceToBodyTransferred = true;
		m_selection.BodySource().sourceToBodyApproximate = false;
		m_lastApplyResult.result = SourceTransitionResult::Success;
		m_document->MarkDocCPIfChanged();
		profiler.Mark("unchanged source and original body selection reused", L"SV117");
		return EditorSourceOperationResult::Success;
	}
	constexpr sptr_t largeSourceBytes = 32 * 1024 * 1024;
	const bool largeEditedSource = sourceChanged &&
		(m_source.SendMessage(SCI_GETLENGTH) >= largeSourceBytes ||
			RuntimeTests::IsScenario(L"body-source-transition-runtime"));
	if (sourceChanged) {
		// The cached serialization describes the old source. Release it
		// before reading the edited buffer and building the candidate DOM.
		m_serializedSourceCache = SourceSerializedTextCache();
		InvalidateSerializedBuffer();
		// An edited buffer cannot reuse the old DOM. Free it before parsing
		// at every size; undoing an unsuccessful edit reparses when needed.
		m_savedXml = nullptr;
	}
	SourceDocumentText sourceDocument;
	const auto format = sourceChanged || !m_savedXml ? SourceTextFormat::XmlInput : SourceTextFormat::Text;
	const CString* knownText = m_serializedBufferCurrent && m_serializedSourceCache.xml == m_savedXml &&
		format == SourceTextFormat::Text ? &m_serializedSourceCache.text : nullptr;
	if(SourceDocumentTransfer::ReadSourceText(m_source, sourceDocument, format, knownText) != SourceTransitionResult::Success)
		return EditorSourceOperationResult::Failed;
	profiler.Mark(knownText ? "cached source selection read" : "UTF-8 to UTF-16 conversion and selection read",
		knownText ? L"SV111" : L"SV112");
	// Two independent one-shot test faults around DOM commit; only this TU uses them.
	const auto consumeSelectionMemoryFault = [](const wchar_t* variable) {
		wchar_t fault[4] = {};
		if (!RuntimeTests::IsScenario(L"body-source-transition-runtime") ||
			::GetEnvironmentVariableW(variable, fault, _countof(fault)) != 1 || fault[0] != L'1') return false;
		return ::SetEnvironmentVariableW(variable, nullptr) != FALSE;
	};
	std::optional<SourceBodySelection> prepared;
	if (largeEditedSource) {
		try {
			if (consumeSelectionMemoryFault(L"FBE_NEXT_TEST_SOURCE_SELECTION_OOM_PRE")) throw std::bad_alloc();
			prepared = m_selectionMapper.PrepareSourceSelection(sourceDocument);
		}
		catch (const std::bad_alloc&) {
			// If the selection index cannot be built yet, retain the buffer
			// and map it after the visual transition, as for smaller files.
		}
	}
	if (prepared) profiler.Mark("source selection index prepared", L"SV113");
	m_lastApplyResult = SourceDocumentTransfer::ApplySourceDocument(
		*m_document, sourceDocument, sourceChanged,
		prepared.has_value(), m_savedXml, m_interfaceLanguage);
	if(m_lastApplyResult.result == SourceTransitionResult::InvalidSource)
		return EditorSourceOperationResult::InvalidSource;
	if(m_lastApplyResult.result != SourceTransitionResult::Success)
		return EditorSourceOperationResult::Failed;
	profiler.Mark("source document application complete", L"SV114");
	m_documentChanged = m_lastApplyResult.documentChanged;
	// Clear ranges of the replaced HTML before mapping the new DOM. Clearing
	// them in the frame afterwards discards the freshly restored Source caret.
	if (m_documentChanged) m_selection.ClearHtmlRanges();
	if (!prepared) {
		try {
			if (consumeSelectionMemoryFault(L"FBE_NEXT_TEST_SOURCE_SELECTION_OOM_POST")) throw std::bad_alloc();
			prepared = m_selectionMapper.PrepareSourceSelection(sourceDocument);
		}
		catch (const std::bad_alloc&) {
			// The document is already committed. A selection index is optional:
			// do not report the committed edit as failed or reuse an old range.
			m_selection.BodyRange() = nullptr;
			m_selection.BodySource().sourceToBodyApproximate = false;
		}
		if (prepared) profiler.Mark("source selection index prepared", L"SV113");
	}
	if (prepared)
		m_selectionMapper.MapSourceSelectionToBody(*m_document, m_savedXml, *prepared, m_selection);
	// A save can apply a moved Source selection while remaining in Source. The
	// new BodyRange is no longer paired with the original Body-to-Source bytes.
	m_selection.BodySource().bodyToSourceTransferred = false;
	m_originalBodySelectionVersion = -1;
	profiler.Mark("source selection mapping complete", L"SV115");
	// A replaced XML snapshot cannot hit the serialization cache on the next entry.
	if (m_serializedSourceCache.xml != m_savedXml) {
		m_serializedSourceCache = SourceSerializedTextCache();
		InvalidateSerializedBuffer();
	}
	else if (!m_serializedBufferCurrent && format == SourceTextFormat::Text &&
		sourceDocument.text == m_serializedSourceCache.text)
	{
		// An actual read proves that Undo returned the buffer to its original
		// serialization. Keep its styling and fold state on the next entry.
		m_serializedBufferCurrent = true;
	}
	m_document->MarkDocCPIfChanged(m_documentChanged);
	if (restoreBaseline) {
		if (*m_preSaveBodyClean) m_document->MarkSavePoint();
		else m_document->ResetSavePoint();
		m_preSaveBodyClean.reset();
	}
	profiler.Mark("source commit complete", L"SV116");
	return EditorSourceOperationResult::Success;
}

void SourceViewSession::ResetDocument()
{
	m_savedXml = nullptr;
	m_serializedSourceCache = SourceSerializedTextCache();
	InvalidateSerializedBuffer();
	m_documentChanged = false;
	m_lastApplyResult = SourceDocumentApplyResult();
	m_preSaveBodyClean.reset();
	m_originalBodySelectionVersion = -1;
}

bool SourceViewSession::NeedsSourceProjection() const
{
	return !m_savedXml || m_document->DocRelChanged() || m_document->SourceProjectionCheckpointDisplaced();
}

EditorSourceOperationResult SourceViewSession::PrepareSourceDocument(EditorView previous)
{
	return PrepareSourceDocument(previous, nullptr);
}

EditorSourceOperationResult SourceViewSession::PrepareSourceDocument(EditorView previous, const FB::SourceCanonicalProof* sourceProof)
{
	FBE_TRACE_ZONE("Source.PrepareDocument");
	std::unique_ptr<FbeSourceDiagnostics::SourceViewPhaseProfiler> phaseProfiler;
	if(m_memoryProfilingEnabled)
		phaseProfiler.reset(new FbeSourceDiagnostics::SourceViewPhaseProfiler(true));
	if(phaseProfiler) phaseProfiler->Mark("source preparation started", L"SV100");
	m_documentChanged = false;
	m_selection.BodySource().bodyToSourceTransferred = false;
	m_originalBodySelectionVersion = -1;
	const bool transferBodySelection = previous == EditorView::Body;
	if (m_savedXml && m_serializedSourceCache.xml == m_savedXml && m_document->SourceProjectionCheckpointDisplaced()) {
		m_serializedSourceCache = SourceSerializedTextCache();
		m_savedXml = nullptr;
		InvalidateSerializedBuffer();
	}
	bool bodyChanged = m_document->DocRelChanged();
	if (bodyChanged && m_savedXml && m_serializedSourceCache.xml == m_savedXml &&
		m_document->ReconcileSourceProjectionCheckpoint()) {
		bodyChanged = false;
		if (phaseProfiler) phaseProfiler->Mark("source projection content unchanged", L"SV095");
	}
	const bool refreshBuffer = !m_serializedBufferCurrent || !m_savedXml || m_serializedSourceCache.xml != m_savedXml ||
		m_serializedSourceCache.encoding != m_sourceEncoding ||
		m_serializedSourceCache.documentType != static_cast<int>(m_document->GetDocumentFileType()) ||
		bodyChanged;
	if (phaseProfiler) {
		if (bodyChanged) phaseProfiler->Mark("markup or form checkpoint changed", L"SV092");
		else if (refreshBuffer) phaseProfiler->Mark("source projection needs buffer refresh", L"SV093");
		else phaseProfiler->Mark("source projection still current", L"SV094");
	}
	if (refreshBuffer) InvalidateSerializedBuffer();
	CString sourceText;
	if(SourceDocumentTransfer::PrepareSerializedSource(*m_document, m_savedXml,
		m_sourceEncoding, m_serializedSourceCache, sourceText, sourceProof) != SourceTransitionResult::Success)
		return EditorSourceOperationResult::Failed;
	if(phaseProfiler) phaseProfiler->Mark("serialized source preparation", L"SV101");
	if(refreshBuffer)
	{
		const int length = sourceText.GetLength();
		const int byteCount = length ? ::WideCharToMultiByte(CP_UTF8, 0, sourceText,
			length, nullptr, 0, nullptr, nullptr) : 0;
		if (length && !byteCount) return EditorSourceOperationResult::Failed;
		wchar_t blockSetting[2] = {};
		const bool blocks = RuntimeTests::IsScenario(L"large-text-workload") &&
			::GetEnvironmentVariableW(L"FBE_PHASE_D_SOURCE_BLOCKS", blockSetting, _countof(blockSetting)) == 1 &&
			blockSetting[0] == L'1';
		constexpr int blockUnits = 256 * 1024;
		if(phaseProfiler) phaseProfiler->Mark("UTF-8 size calculation", L"SV102");
		m_source.SendMessage(SCI_SETSTATUS, SC_STATUS_OK);
		m_source.SendMessage(SCI_CLEARALL);
		if(phaseProfiler) phaseProfiler->Mark("SCI_CLEARALL", L"SV103");
		int lineCount = 1;
		for (int index = 0; index < sourceText.GetLength(); ++index)
			if (sourceText[index] == L'\n') ++lineCount;
		m_source.SendMessage(SCI_ALLOCATELINES, lineCount);
		if(phaseProfiler) phaseProfiler->Mark("line count estimation and SCI_ALLOCATELINES", L"SV104");
		if (blocks) m_source.SendMessage(SCI_ALLOCATE, byteCount);
		std::vector<char> buffer(blocks ? (std::min)(byteCount, 3 * blockUnits) : byteCount);
		FBE_C41_POINT("source_utf8_vector_live", static_cast<unsigned long long>(buffer.size()));
		FbeSourceDiagnostics::TraceLargeTextMemory(L"SM120");
		const wchar_t* xml = sourceText;
		for (int start = 0; start < length; )
		{
			if (m_source.SendMessage(SCI_GETSTATUS) != SC_STATUS_OK) return EditorSourceOperationResult::Failed;
			int end = blocks ? start + (std::min)(blockUnits, length - start) : length;
			if (end < length)
			{
				const wchar_t before = xml[end - 1], after = xml[end];
				const bool splitSurrogate = before >= 0xD800 && before <= 0xDBFF &&
					after >= 0xDC00 && after <= 0xDFFF;
				if (splitSurrogate || (before == L'\r' && after == L'\n')) --end;
			}
			const int written = ::WideCharToMultiByte(CP_UTF8, 0, xml + start, end - start,
				buffer.data(), static_cast<int>(buffer.size()), nullptr, nullptr);
			if (!written) return EditorSourceOperationResult::Failed;
			if(phaseProfiler) phaseProfiler->Mark("UTF-16 to UTF-8 conversion", L"SV105");
			m_source.SendMessage(SCI_APPENDTEXT, written, reinterpret_cast<LPARAM>(buffer.data()));
			if(phaseProfiler) phaseProfiler->Mark("SCI_APPENDTEXT", L"SV106");
			FBE_C41_POINT("source_scintilla_and_utf8_vector_live", static_cast<unsigned long long>(buffer.size()));
			start = end;
		}
		FbeSourceDiagnostics::TraceLargeTextMemory(L"SM121");
		if (m_source.SendMessage(SCI_GETSTATUS) != SC_STATUS_OK || m_source.SendMessage(SCI_GETLENGTH) != byteCount)
			return EditorSourceOperationResult::Failed;
		m_serializedBufferCurrent = true;
	}
	FBE_C41_POINT("source_utf8_vector_released", 0);
	if (transferBodySelection)
	{
		m_selectionMapper.MapBodySelectionToSource(*m_document, m_savedXml, m_source,
			sourceText, m_selection, phaseProfiler.get());
	}
	m_source.SendMessage(SCI_EMPTYUNDOBUFFER);
	m_preSaveBodyClean.reset();
	if(phaseProfiler) phaseProfiler->Mark("SCI_EMPTYUNDOBUFFER", L"SV109");
	m_document->MarkDocCPIfChanged();
	if (refreshBuffer) m_document->RecordSourceProjectionCheckpoint();
	if (m_selection.BodySource().bodyToSourceTransferred)
		m_originalBodySelectionVersion = m_document->m_body.GetVersionNumber();
	return EditorSourceOperationResult::Success;
}
