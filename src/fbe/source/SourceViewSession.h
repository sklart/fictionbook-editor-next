#pragma once

#include <atlstr.h>
#include <msxml6.h>
#include <optional>
#include <vector>
#include "../view/EditorViewController.h"
#include "SourceDocumentTransfer.h"

class SourceEditorControl;
class EditorSelectionState;
namespace FB { class Doc; }
namespace FbeSourceDiagnostics { class SourceViewPhaseProfiler; }

struct SourceBodySelection
{
	struct Endpoint {
		std::vector<int> path;
		int offset = 0;
		bool exact = false;
	};
	Endpoint begin, end;
	bool valid = false;
	bool caret = true;
};

class IBodySourceSelectionMapper
{
public:
	virtual ~IBodySourceSelectionMapper() = default;
	virtual SourceBodySelection PrepareSourceSelection(const SourceDocumentText& source) = 0;
	virtual void MapSourceSelectionToBody(FB::Doc& document,
		MSXML2::IXMLDOMDocumentPtr xml, const SourceBodySelection& source,
		EditorSelectionState& selection) = 0;
	virtual void MapBodySelectionToSource(FB::Doc& document,
		MSXML2::IXMLDOMDocumentPtr xml, SourceEditorControl& source,
		const CString& serializedSource, EditorSelectionState& selection,
		FbeSourceDiagnostics::SourceViewPhaseProfiler* profiler) = 0;
};

// Source-specific state and conversion boundary.  Presentation, document
// identity and validation UI remain with the application frame.
class SourceViewSession : public IEditorSourceExchange
{
public:
	SourceViewSession(SourceEditorControl& source, FB::Doc*& document,
		EditorSelectionState& selection, IBodySourceSelectionMapper& selectionMapper);

	EditorSourceOperationResult CommitSourceDocument() override;
	EditorSourceOperationResult PrepareSourceDocument(EditorView previous) override;
	EditorSourceOperationResult PrepareSourceDocument(EditorView previous, const FB::SourceCanonicalProof* sourceProof);

	void SetInterfaceLanguage(const CString& language);
	void SetSourceEncoding(const CString& encoding);
	void SetMemoryProfilingEnabled(bool enabled);
	bool DocumentChanged() const;
	bool NeedsSourceProjection() const;
	// Read-only snapshot reuse for the native performance probe; no XML clone.
	MSXML2::IXMLDOMDocumentPtr DiagnosticSelectionSnapshot() const { return m_savedXml; }
	const SourceDocumentApplyResult& LastApplyResult() const;
	void ResetDocument();
	void InvalidateSerializedBuffer() { m_serializedBufferCurrent = false; }
	void BeginSaveSynchronization();
	void FinishSaveSynchronization() { m_preSaveBodyClean.reset(); }
	bool IsModified() const;
#ifdef FBE_BINARY_STORE_MEMORY_ATTRIBUTION
    unsigned long long DiagnosticCachedTextBytes() const { return static_cast<unsigned long long>(m_serializedSourceCache.text.GetLength()) * sizeof(wchar_t); }
    unsigned long long DiagnosticCachedTextCapacityBytes() const { return static_cast<unsigned long long>(m_serializedSourceCache.text.GetAllocLength()) * sizeof(wchar_t); }
    bool DiagnosticSavedXmlLive() const { return static_cast<bool>(m_savedXml); }
    bool DiagnosticSerializedXmlLive() const { return static_cast<bool>(m_serializedSourceCache.xml); }
#endif

private:
	SourceEditorControl& m_source;
	FB::Doc*& m_document;
	EditorSelectionState& m_selection;
	IBodySourceSelectionMapper& m_selectionMapper;
	MSXML2::IXMLDOMDocumentPtr m_savedXml;
	SourceSerializedTextCache m_serializedSourceCache;
	bool m_serializedBufferCurrent = false;
	long m_originalBodySelectionVersion = -1;
	CString m_interfaceLanguage;
	CString m_sourceEncoding;
	bool m_memoryProfilingEnabled;
	bool m_documentChanged;
	std::optional<bool> m_preSaveBodyClean;
	SourceDocumentApplyResult m_lastApplyResult;
};
