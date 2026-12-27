#pragma once

#include <atlstr.h>
#include <functional>

namespace FB { class Doc; }
class SourceEditorControl;
class SourceViewSession;
enum class EditorSourceOperationResult;
class XmlScriptUndoUnit;

struct XmlScriptDiagnostic
{
	bool valid;
	int line;
	int column;
	CString message;
	HRESULT error = S_OK;
	XmlScriptDiagnostic() : valid(false), line(0), column(0) {}
};

// Editor-owned backend with no COM or MSHTML dispatch surface. The scripting
// adapter exchanges requests without exposing this backend in the public ABI.
class XmlScriptBackend
{
public:
	typedef std::function<void(const CString&)> SynchronizeCallback;
	XmlScriptBackend(FB::Doc*& document, SourceEditorControl& source,
		const std::function<bool()>& sourceIsActive, const SynchronizeCallback& synchronize,
		const std::function<void()>& invalidateSource);
	bool GetSourceText(CString& text) const;
	XmlScriptDiagnostic ValidateSourceText(const CString& text) const;
	XmlScriptDiagnostic ValidateCurrentDocument() const;
	XmlScriptDiagnostic ApplySourceText(const CString& text, const CString& operationName,
		const CString& encoding = CString(), bool contentChanged = true, bool clearHistory = false);
	HRESULT ClearHistory();
	EditorSourceOperationResult CommitSourceProjection(SourceViewSession& session);
	HRESULT ReplaceSourceText(const CString& text);
	bool CanUndoFromSource(bool redo) const;
	bool UndoFromSource(bool redo);
private:
	friend class XmlScriptUndoUnit;
	XmlScriptDiagnostic ApplySnapshot(const CString& text, bool markDocumentDirty, BSTR candidate, bool synchronize);
	HRESULT ReplaceSourceAndClearHistory(const CString& text);
	FB::Doc*& m_document;
	SourceEditorControl& m_source;
	std::function<bool()> m_sourceIsActive;
	SynchronizeCallback m_synchronize;
	std::function<void()> m_invalidateSource;
	GUID m_unrecordedProjection = GUID_NULL;
};
