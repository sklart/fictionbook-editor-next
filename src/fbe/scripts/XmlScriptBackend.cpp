#include "stdafx.h"
#include "XmlScriptBackend.h"
#include "../apputils.h"
#include "../FBDoc.h"
#include "../source/SourceDocumentTransfer.h"
#include "../source/SourceViewSession.h"
#include "../source/ui/SourceEditorControl.h"
#include "../dom/MarkupUndoUnitScope.h"
#include "../undo/UndoFailureRecovery.h"
#include "../testing/RuntimeTestScenarioMode.h"
#include <algorithm>
#include <climits>
#include <memory>
#include <vector>

namespace
{
constexpr GUID XmlHistoryUnitId = {0xbb37fd7d, 0x9cef, 0x4bec, {0xa8, 0x49, 0x32, 0xee, 0xbb, 0x10, 0xe9, 0xc5}};


BSTR AllocateXmlCandidate(const CString& text, LPCWSTR faultPoint)
{
    return RuntimeTests::ConsumeXmlMemoryFault(faultPoint) ? nullptr :
        ::SysAllocStringLen(text.GetString(), static_cast<UINT>(text.GetLength()));
}

XmlScriptDiagnostic XmlFailure(HRESULT error)
{
    XmlScriptDiagnostic diagnostic;
    diagnostic.error = error;
    return diagnostic;
}

// A failed XML operation must not leave a new redo entry or discard the
// pre-existing redo history. The caller has already successfully undone it.
void RestoreXmlHistory(IOleUndoManager* manager, FbeUndo::HistoryCheckpoint& history)
{
    CComPtr<IEnumOleUndoUnits> list;
    CheckError(manager->EnumRedoable(&list));
    if (!list) CheckError(E_UNEXPECTED);
    CComPtr<IOleUndoUnit> inverse, other;
    const HRESULT next = list->Next(1, &inverse, nullptr);
    CheckError(next);
    if (next == S_OK) {
        GUID clsid = GUID_NULL; LONG id = 0;
        CheckError(inverse->GetUnitType(&clsid, &id));
        if (clsid != XmlHistoryUnitId || list->Next(1, &other, nullptr) != S_FALSE) CheckError(E_UNEXPECTED);
        CheckError(manager->DiscardFrom(inverse));
    }
    CheckError(history.Restore(manager));
}

CComPtr<IOleUndoManager> GetUndoManager(FB::Doc* document)
{
	CComPtr<IOleUndoManager> manager;
	if(document == NULL || !document->m_body.Document()) return manager;
	IServiceProviderPtr provider(document->m_body.Document());
	if(provider) provider->QueryService(SID_SOleUndoManager, IID_IOleUndoManager, reinterpret_cast<void**>(&manager));
	return manager;
}

HRESULT CheckOleHistoryClosed(IOleUndoManager* manager)
{
	if (!manager) return E_NOINTERFACE;
	DWORD state = 0;
	const HRESULT parent = manager->GetOpenParentState(&state);
	if (parent == S_FALSE) return S_OK;
	return FAILED(parent) ? parent : HRESULT_FROM_WIN32(ERROR_BUSY);
}

HRESULT CheckHistoryCanBeCleared(IOleUndoManager* manager, SourceEditorControl& source)
{
	if (source.SendMessage(SCI_GETUNDOSEQUENCE) || source.SendMessage(SCI_GETUNDOTENTATIVE) >= 0)
		return HRESULT_FROM_WIN32(ERROR_BUSY);
	return CheckOleHistoryClosed(manager);
}

HRESULT DiscardXmlOleHistory(IOleUndoManager* manager)
{
	const HRESULT closed = CheckOleHistoryClosed(manager);
	if (FAILED(closed)) return closed;
	if (RuntimeTests::ConsumeXmlMemoryFault(L"discard-xml-history", L"document-automation-runtime")) return E_OUTOFMEMORY;
	const HRESULT discarded = manager->DiscardFrom(nullptr);
	return discarded == S_OK ? S_OK : FAILED(discarded) ? discarded : E_UNEXPECTED;
}

void ClearSourceHistory(SourceEditorControl& source, bool modified)
{
	source.SendMessage(SCI_EMPTYUNDOBUFFER);
	if (modified) source.SendMessage(SCI_SETUNDOSAVEPOINT, static_cast<WPARAM>(-1));
}

HRESULT EncodeSourceReplacement(const CString& text, std::vector<char>& utf8)
{
	const int length = text.GetLength();
	const int byteCount = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, length, nullptr, 0, nullptr, nullptr);
	if (!byteCount) return HRESULT_FROM_WIN32(::GetLastError());
	utf8.resize(static_cast<size_t>(byteCount));
	return ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, length, utf8.data(), byteCount, nullptr, nullptr)
		? S_OK : HRESULT_FROM_WIN32(::GetLastError());
}

HRESULT ReplaceSourceBytes(SourceEditorControl& source, const std::vector<char>& bytes, size_t byteCount)
{
	source.SendMessage(SCI_SETSTATUS, SC_STATUS_OK);
	source.SendMessage(SCI_SETTARGETRANGE, 0, source.SendMessage(SCI_GETLENGTH));
	source.SendMessage(SCI_REPLACETARGETMINIMAL, byteCount, reinterpret_cast<LPARAM>(bytes.data()));
	if (source.SendMessage(SCI_GETSTATUS) != SC_STATUS_OK ||
		source.SendMessage(SCI_GETLENGTH) != static_cast<LRESULT>(byteCount)) return E_FAIL;
	if (!byteCount) return S_OK;
	const auto* actual = reinterpret_cast<const char*>(source.SendMessage(SCI_GETCHARACTERPOINTER));
	return actual && memcmp(actual, bytes.data(), byteCount) == 0 ? S_OK : E_FAIL;
}

CComPtr<IOleUndoUnit> NextXmlHistoryUnit(IOleUndoManager* manager, bool redo)
{
	CComPtr<IOleUndoUnit> unit;
	if (!manager) return unit;
	CComPtr<IEnumOleUndoUnits> history;
	const HRESULT listed = redo ? manager->EnumRedoable(&history) : manager->EnumUndoable(&history);
	if (FAILED(listed) || !history || history->Next(1, &unit, nullptr) != S_OK) return {};
	GUID clsid = GUID_NULL; LONG id = 0;
	if (FAILED(unit->GetUnitType(&clsid, &id)) || clsid != XmlHistoryUnitId) return {};
	return unit;
}

class XmlRecordingBlock : public CComObjectRootEx<CComSingleThreadModel>, public IOleParentUndoUnit
{
public:
	BEGIN_COM_MAP(XmlRecordingBlock)
		COM_INTERFACE_ENTRY(IOleUndoUnit)
		COM_INTERFACE_ENTRY(IOleParentUndoUnit)
	END_COM_MAP()
	STDMETHOD(Do)(IOleUndoManager*) { return E_UNEXPECTED; }
	STDMETHOD(GetDescription)(BSTR* value) { if (!value) return E_POINTER; *value = ::SysAllocString(L"XML internal changes"); return *value ? S_OK : E_OUTOFMEMORY; }
	STDMETHOD(GetUnitType)(CLSID* clsid, LONG* id) { if (!clsid || !id) return E_POINTER; *clsid = CLSID_NULL; *id = 0; return S_OK; }
	STDMETHOD(OnNextAdd)() { return S_OK; }
	STDMETHOD(Open)(IOleParentUndoUnit*) { return S_OK; }
	STDMETHOD(Close)(IOleParentUndoUnit* child, BOOL) { return child == static_cast<IOleParentUndoUnit*>(this) ? S_FALSE : S_OK; }
	STDMETHOD(Add)(IOleUndoUnit*) { return S_OK; }
	STDMETHOD(FindUnit)(IOleUndoUnit*) { return S_FALSE; }
	STDMETHOD(GetParentState)(DWORD* state) { if (!state) return E_POINTER; *state = UAS_BLOCKED; return S_OK; }
};
class XmlRecordingScope
{
	CComPtr<IOleUndoManager> m_manager;
	CComPtr<IOleParentUndoUnit> m_block;
	bool m_open = false;
public:
	explicit XmlRecordingScope(IOleUndoManager* manager) : m_manager(manager) {
		if (!manager) CheckError(E_NOINTERFACE);
		CComObject<XmlRecordingBlock>* raw = nullptr;
		CheckError(CComObject<XmlRecordingBlock>::CreateInstance(&raw)); m_block = raw;
		CheckError(manager->Open(m_block)); m_open = true;
	}
	HRESULT Close() { if (!m_open) return S_OK; const HRESULT hr = m_manager->Close(m_block, FALSE); if (SUCCEEDED(hr)) m_open = false; return hr; }
	~XmlRecordingScope() { Close(); }
};

// Native units retain markup pointers, but not the binary facade binding.
// Payload bytes remain document-owned; XML history retains only weak leases.
struct XmlVisualState
{
	struct Binary { CString id; std::shared_ptr<FbeBinary::BinaryPayloadStore::RetainedPayload> data; };
	std::vector<Binary> binaries;
	FB::Doc::UndoSavepoints savepoints;
	CString saveEncoding;
	static CString BinaryId(MSHTML::IHTMLElementPtr element) {
		MSHTML::IHTMLElementCollectionPtr inputs(MSHTML::IHTMLElement2Ptr(element)->getElementsByTagName(L"INPUT"));
		for(long i=0;inputs && i<inputs->length;++i) {
			MSHTML::IHTMLElementPtr input(inputs->item(_variant_t(i),_variant_t()));
			if(U::scmp(input->id,L"id")==0) return static_cast<const wchar_t*>(MSHTML::IHTMLInputElementPtr(input)->value);
		}
		return CString();
	}
	static MSHTML::IHTMLElementCollectionPtr BinaryElements(FB::Doc* document) {
		MSHTML::IHTMLElementPtr root(MSHTML::IHTMLDocument3Ptr(document->m_body.Document())->getElementById(L"binobj"));
		return root ? MSHTML::IHTMLElement2Ptr(root)->getElementsByTagName(L"DIV") : MSHTML::IHTMLElementCollectionPtr();
	}
	void Capture(FB::Doc* document) {
		savepoints = document->CaptureUndoSavepoints();
		document->ReconcileBinaryStore();
		const auto elements=BinaryElements(document);
		for(long i=0;elements && i<elements->length;++i) {
			MSHTML::IHTMLElementPtr element(elements->item(_variant_t(i),_variant_t()));
			const auto payload = document->m_binaryStore.payloads.Snapshot(element);
			if(payload && payload->vt!=VT_EMPTY) {
				Binary binary; binary.id=BinaryId(element);
				binary.data=document->m_binaryStore.payloads.Retain(payload);
				binaries.push_back(std::move(binary));
			}
		}
	}
	void Restore(FB::Doc* document) const {
		const auto elements=BinaryElements(document);
		for(long i=0;elements && i<elements->length;++i) {
			MSHTML::IHTMLElementPtr element(elements->item(_variant_t(i),_variant_t()));
			const CString id=BinaryId(element);
			for(const auto& binary:binaries) if(binary.id==id) {
				const auto payload = binary.data->Get();
				if(!payload) CheckError(CO_E_OBJNOTCONNECTED);
				CheckError(document->m_binaryStore.payloads.Attach(element));
				CheckError(document->m_binaryStore.payloads.Assign(element,payload));
				break;
			}
		}
		document->m_binaryStore.Invalidate();
		// Re-normalizing here can detach nodes still owned by native Redo units.
		if (!document->m_body.Init(false)) CheckError(E_FAIL);
		if (savepoints.clean) document->m_body.ResetFormChanged();
		if (savepoints.recoveryClean) document->m_body.ResetFormCP();
		document->RestoreUndoSavepoints(savepoints);
		if (!saveEncoding.IsEmpty()) document->SetScriptSaveEncoding(saveEncoding);
	}
};
}

// This unit is deliberately registered with MSHTML's normal undo manager.
// Consequently the ordinary FBE Undo/Redo commands own its lifetime and drive
// both directions; XmlScriptBackend does not maintain a parallel undo stack.
class XmlScriptUndoUnit : public CComObjectRootEx<CComSingleThreadModel>, public IOleParentUndoUnit
{
public:
	BEGIN_COM_MAP(XmlScriptUndoUnit)
		COM_INTERFACE_ENTRY(IOleUndoUnit)
		COM_INTERFACE_ENTRY(IOleParentUndoUnit)
	END_COM_MAP()

	void Initialize(XmlScriptBackend* backend, const CString& before, const CString& after,
		bool beforeWasDirty, const CString& operationName, const XmlVisualState& beforeState, const XmlVisualState& afterState,
		bool synchronize = true)
	{
		m_backend = backend; m_before = before; m_after = after;
		m_documentIdentity = backend && backend->m_document ? backend->m_document->ClipboardIdentity() : GUID_NULL;
		m_beforeWasDirty = beforeWasDirty;
		m_description = operationName.IsEmpty() ? L"Apply XML source" : operationName;
		m_applyBefore = true;
		m_beforeState = beforeState; m_afterState = afterState;
		m_synchronizeView = synchronize;
	}

	STDMETHOD(Do)(IOleUndoManager* manager)
	{
		FB::Doc* owner = FB::Doc::BinaryOwner(m_documentIdentity);
		if(owner == NULL || m_backend == NULL || manager == NULL || m_open || m_backend->m_document != owner) return E_UNEXPECTED;
		CComPtr<IOleParentUndoUnit> inverse;
		bool inverseOpen = false;
		HRESULT failure = E_UNEXPECTED;
		try {
			CComObject<XmlScriptUndoUnit>* raw=nullptr;
			CheckError(CComObject<XmlScriptUndoUnit>::CreateInstance(&raw));
			inverse = raw;
			raw->Initialize(m_backend,m_before,m_after,m_beforeWasDirty,m_description,m_beforeState,m_afterState,m_synchronizeView);
			raw->m_applyBefore=!m_applyBefore;
			CheckError(manager->Open(inverse)); inverseOpen = true;
			HRESULT result=S_OK;
			for(auto unit=m_units.rbegin(); unit!=m_units.rend(); ++unit) { result=(*unit)->Do(manager); if(FAILED(result)) break; }
			const HRESULT closed=manager->Close(inverse,TRUE);
			if (SUCCEEDED(closed)) inverseOpen = false;
			CheckError(result); CheckError(closed);
			{
				XmlRecordingScope suppress(manager);
				if(FB::Doc::BinaryOwner(m_documentIdentity) != owner || m_backend->m_document != owner) CheckError(E_UNEXPECTED);
				(m_applyBefore ? m_beforeState : m_afterState).Restore(m_backend->m_document);
				if (m_synchronizeView && m_backend->m_synchronize) m_backend->m_synchronize(m_applyBefore ? m_before : m_after);
			}
			return S_OK;
		} catch (const _com_error& error) { failure = error.Error(); }
		catch (const CAtlException& error) { failure = error.m_hr; }
		catch (const std::bad_alloc&) { failure = E_OUTOFMEMORY; }
		catch (...) { failure = E_UNEXPECTED; }
		if (inverseOpen) {
			const HRESULT closed = manager->Close(inverse, TRUE);
			if (FAILED(closed)) return closed;
		}
		return failure;
	}

	STDMETHOD(GetDescription)(BSTR* description)
	{
		if(description == NULL) return E_POINTER;
		*description = ::SysAllocStringLen(m_description.GetString(), static_cast<UINT>(m_description.GetLength()));
		return *description ? S_OK : E_OUTOFMEMORY;
	}
	STDMETHOD(GetUnitType)(CLSID* classId, LONG* id)
	{
		if(classId == NULL || id == NULL) return E_POINTER;
		*classId = XmlHistoryUnitId; *id = 0; return S_OK;
	}
	STDMETHOD(OnNextAdd)() { return m_units.empty() ? S_OK : m_units.back()->OnNextAdd(); }
	STDMETHOD(Open)(IOleParentUndoUnit* unit) {
		if(!unit) return E_POINTER;
		if(unit==static_cast<IOleParentUndoUnit*>(this) || FindUnit(unit)==S_OK) return E_INVALIDARG;
		if(m_open) return m_open->Open(unit);
		m_open=unit; return S_OK;
	}
	STDMETHOD(Close)(IOleParentUndoUnit* unit, BOOL commit) {
		if(!m_open) return S_FALSE;
		const HRESULT hr=m_open->Close(unit,commit); if(hr!=S_FALSE) return hr;
		if(m_open.p!=unit) return E_INVALIDARG;
		CComPtr<IOleParentUndoUnit> child(m_open);m_open.Release();
		const HRESULT added=commit ? Add(child) : S_OK;
		if(FAILED(added)) m_open=child;
		return added;
	}
	STDMETHOD(Add)(IOleUndoUnit* unit) {
		if(!unit) return E_POINTER;
		if(unit==static_cast<IOleUndoUnit*>(this)) return E_INVALIDARG;
		if(m_open) return m_open->Add(unit);
		try {m_units.push_back(unit);} catch(const std::bad_alloc&) {return E_OUTOFMEMORY;}
		if(m_units.size()>1) m_units[m_units.size()-2]->OnNextAdd();
		return S_OK;
	}
	STDMETHOD(FindUnit)(IOleUndoUnit* unit) {
		if(!unit) return E_POINTER;
		if(m_open && (m_open.p==unit || m_open->FindUnit(unit)==S_OK)) return S_OK;
		for(const auto& child:m_units) {
			if(child.p==unit) return S_OK;
			CComQIPtr<IOleParentUndoUnit> parent(child);
			if(parent && parent->FindUnit(unit)==S_OK) return S_OK;
		}
		return S_FALSE;
	}
	STDMETHOD(GetParentState)(DWORD* state) { if(!state) return E_POINTER; if(m_open) return m_open->GetParentState(state); *state=UAS_NORMAL; return S_OK; }

private:
	XmlScriptBackend* m_backend = NULL;
	GUID m_documentIdentity = GUID_NULL;
	CString m_before, m_after, m_description;
	bool m_beforeWasDirty = false;
	bool m_applyBefore = true;
	bool m_synchronizeView = true;
	XmlVisualState m_beforeState, m_afterState;
	std::vector<CComPtr<IOleUndoUnit>> m_units;
	CComPtr<IOleParentUndoUnit> m_open;
};

#include "../testing/XmlUndoProtocolTest.inl"

XmlScriptBackend::XmlScriptBackend(FB::Doc*& document, SourceEditorControl& source,
	const std::function<bool()>& sourceIsActive, const SynchronizeCallback& synchronize,
	const std::function<void()>& invalidateSource) :
	m_document(document), m_source(source), m_sourceIsActive(sourceIsActive),
	m_synchronize(synchronize), m_invalidateSource(invalidateSource) {}

bool XmlScriptBackend::CanUndoFromSource(bool redo) const
{
	try {
		return !m_source.SendMessage(SCI_GETMODIFY) && !m_source.SendMessage(SCI_CANUNDO) &&
			!m_source.SendMessage(SCI_CANREDO) &&
			NextXmlHistoryUnit(GetUndoManager(m_document), redo) != nullptr;
	} catch (const _com_error&) { return false; }
}

bool XmlScriptBackend::UndoFromSource(bool redo)
{
	if (m_source.SendMessage(SCI_GETMODIFY) || m_source.SendMessage(SCI_CANUNDO) || m_source.SendMessage(SCI_CANREDO)) return false;
	try {
		const auto manager = GetUndoManager(m_document);
		const auto unit = NextXmlHistoryUnit(manager, redo);
		return unit && SUCCEEDED(redo ? manager->RedoTo(unit) : manager->UndoTo(unit));
	} catch (const _com_error&) { return false; }
}

bool XmlScriptBackend::GetSourceText(CString& text) const
{
	text.Empty(); if(m_document == NULL) return false;
	if(m_sourceIsActive()) { SourceDocumentText source; if(SourceDocumentTransfer::ReadSourceText(m_source, source) != SourceTransitionResult::Success) return false; text = source.text; return true; }
	MSXML2::IXMLDOMDocument2Ptr dom = m_document->CreateDOMForAnalysis();
	if(!dom) return false;
	text = static_cast<const wchar_t*>(_bstr_t(dom->xml));
	return !text.IsEmpty();
}

XmlScriptDiagnostic XmlScriptBackend::ValidateSourceText(const CString& text) const try
{
	XmlScriptDiagnostic diagnostic;
	if(m_document == NULL) { diagnostic.message = L"No document is open."; return diagnostic; }
	CComBSTR candidate;
	candidate.Attach(AllocateXmlCandidate(text, L"validate-bstr"));
	if (!candidate) return XmlFailure(E_OUTOFMEMORY);
	diagnostic.valid = m_document->SetXMLAndValidate(m_source.m_hWnd, true, diagnostic.line, diagnostic.column, &diagnostic.message, candidate);
	return diagnostic;
}
catch (const _com_error& error) { return XmlFailure(error.Error()); }
catch (const CAtlException& error) { return XmlFailure(error.m_hr); }
catch (const std::bad_alloc&) { return XmlFailure(E_OUTOFMEMORY); }
catch (...) { return XmlFailure(E_UNEXPECTED); }

XmlScriptDiagnostic XmlScriptBackend::ValidateCurrentDocument() const
{
	XmlScriptDiagnostic diagnostic;
	try {
		if (!m_document) { diagnostic.error = E_UNEXPECTED; return diagnostic; }
		CComBSTR source;
		if (m_sourceIsActive()) {
			SourceDocumentText current;
			if (SourceDocumentTransfer::ReadSourceText(m_source, current, SourceTextFormat::TextWithUtf8) != SourceTransitionResult::Success) {
				diagnostic.error = E_FAIL; return diagnostic;
			}
			if (current.utf8.size() > 1 && !::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, current.utf8.data(), static_cast<int>(current.utf8.size() - 1), NULL, 0)) {
			diagnostic.message = L"Source contains invalid UTF-8."; return diagnostic;
			}
			source.Attach(current.text.AllocSysString());
			if (!source) { diagnostic.error = E_OUTOFMEMORY; return diagnostic; }
		}
		diagnostic.error = m_document->ValidateForScripting(source, diagnostic.valid, diagnostic.line, diagnostic.column, diagnostic.message);
	} catch (const _com_error& error) { diagnostic.error = error.Error(); }
	catch (const CAtlException& error) { diagnostic.error = error.m_hr; }
	catch (const std::bad_alloc&) { diagnostic.error = E_OUTOFMEMORY; }
	catch (...) { diagnostic.error = E_FAIL; }
	return diagnostic;
}

XmlScriptDiagnostic XmlScriptBackend::ApplySnapshot(const CString& text, bool markDocumentDirty, BSTR candidate, bool synchronize)
{
	XmlScriptDiagnostic diagnostic;
	if(m_document == NULL) { diagnostic.message = L"No document is open."; return diagnostic; }
	if (!candidate) return XmlFailure(E_OUTOFMEMORY);
	const CString savedEncoding = m_document->SaveEncodingCheckpoint();
	try {
		diagnostic.valid = m_document->SetXMLAndValidate(m_source.m_hWnd, false, diagnostic.line, diagnostic.column, &diagnostic.message, candidate);
		if (diagnostic.valid && RuntimeTests::ConsumeXmlMemoryFault(L"apply-atl-after-snapshot")) AtlThrow(E_OUTOFMEMORY);
	} catch (...) {
		m_document->RestoreSaveEncodingCheckpoint(savedEncoding);
		throw;
	}
	m_document->RestoreSaveEncodingCheckpoint(savedEncoding);
	if(!diagnostic.valid) return diagnostic;
	// Keep the on-disk checkpoint and mark the scripted replacement as an edit.
	// The undo unit restores the captured state on replay.
	if(markDocumentDirty) m_document->ResetSavePoint();
	if(synchronize && m_synchronize) m_synchronize(text);
	return diagnostic;
}

HRESULT XmlScriptBackend::ReplaceSourceText(const CString& text)
{
	if (m_source.SendMessage(SCI_GETREADONLY) || !m_source.SendMessage(SCI_GETUNDOCOLLECTION))
		return HRESULT_FROM_WIN32(ERROR_INVALID_STATE);
	std::vector<char> utf8;
	const HRESULT encoded = EncodeSourceReplacement(text, utf8);
	if (FAILED(encoded)) return encoded;
	m_source.SendMessage(SCI_SETSTATUS, SC_STATUS_OK);
	m_source.SendMessage(SCI_ALLOCATE, utf8.size());
	if (m_source.SendMessage(SCI_GETSTATUS) != SC_STATUS_OK) return E_OUTOFMEMORY;
	const auto history = m_source.SendMessage(SCI_GETUNDOCURRENT);
	const HRESULT replaced = ReplaceSourceBytes(m_source, utf8, utf8.size());
	if (FAILED(replaced) && m_source.SendMessage(SCI_GETUNDOCURRENT) != history) m_source.SendMessage(SCI_UNDO);
	return replaced;
}

HRESULT XmlScriptBackend::ClearHistory()
{
	const auto manager = GetUndoManager(m_document);
	const HRESULT ready = CheckHistoryCanBeCleared(manager, m_source);
	if (FAILED(ready)) return ready;
	const bool modified = m_source.SendMessage(SCI_GETMODIFY) != 0;
	const HRESULT discarded = DiscardXmlOleHistory(manager);
	if (SUCCEEDED(discarded)) {
		ClearSourceHistory(m_source, modified);
		if (m_sourceIsActive()) m_unrecordedProjection = m_document->ClipboardIdentity();
	}
	return discarded;
}

HRESULT XmlScriptBackend::ReplaceSourceAndClearHistory(const CString& text)
{
	const auto manager = GetUndoManager(m_document);
	const HRESULT ready = CheckHistoryCanBeCleared(manager, m_source);
	if (FAILED(ready)) return ready;
	if (m_source.SendMessage(SCI_GETREADONLY) || !m_source.SendMessage(SCI_GETUNDOCOLLECTION) ||
		m_source.SendMessage(SCI_GETCHANGEHISTORY)) return HRESULT_FROM_WIN32(ERROR_INVALID_STATE);

	std::vector<char> replacement;
	const HRESULT encoded = EncodeSourceReplacement(text, replacement);
	if (FAILED(encoded)) return encoded;
	const auto length = m_source.SendMessage(SCI_GETLENGTH);
	if (length < 0 || length >= INT_MAX) return HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
	const auto previousSize = static_cast<size_t>(length);
	std::vector<char> previous(previousSize + 1);
	m_source.SendMessage(SCI_GETTEXT, previous.size(), reinterpret_cast<LPARAM>(previous.data()));
	m_source.SendMessage(SCI_SETSTATUS, SC_STATUS_OK);
	m_source.SendMessage(SCI_ALLOCATE, (std::max)(previousSize, replacement.size()));
	if (m_source.SendMessage(SCI_GETSTATUS) != SC_STATUS_OK) return E_OUTOFMEMORY;

	// Retain the old Scintilla stacks until OLE accepts the discard. A normal
	// Scintilla edit would invalidate redo before that operation can succeed.
	const auto anchor = m_source.SendMessage(SCI_GETANCHOR);
	const auto caret = m_source.SendMessage(SCI_GETCURRENTPOS);
	m_source.SendMessage(SCI_SETUNDOCOLLECTION, FALSE);
	HRESULT result = ReplaceSourceBytes(m_source, replacement, replacement.size());
	if (SUCCEEDED(result)) result = DiscardXmlOleHistory(manager);
	if (FAILED(result)) {
		if (FAILED(ReplaceSourceBytes(m_source, previous, previousSize))) result = E_ABORT;
		else m_source.SendMessage(SCI_SETSEL, anchor, caret);
	} else {
		ClearSourceHistory(m_source, true);
		m_unrecordedProjection = m_document->ClipboardIdentity();
	}
	m_source.SendMessage(SCI_SETUNDOCOLLECTION, TRUE);
	return result;
}

EditorSourceOperationResult XmlScriptBackend::CommitSourceProjection(SourceViewSession& session)
{
	if (!m_document || m_unrecordedProjection != m_document->ClipboardIdentity()) {
		m_unrecordedProjection = GUID_NULL;
		return session.CommitSourceDocument();
	}

	// Source is authoritative after an explicit non-undoable replacement.
	// Rebuilding MSHTML from it must not record a route back to the old Body.
	const auto manager = GetUndoManager(m_document);
	if (FAILED(CheckOleHistoryClosed(manager))) return EditorSourceOperationResult::Failed;
	try {
		XmlRecordingScope suppress(manager);
		const auto result = session.CommitSourceDocument();
		if (suppress.Close() != S_OK) return EditorSourceOperationResult::Failed;
		if (result == EditorSourceOperationResult::Success) m_unrecordedProjection = GUID_NULL;
		return result;
	} catch (const _com_error&) {
		return EditorSourceOperationResult::Failed;
	} catch (const CAtlException&) {
		return EditorSourceOperationResult::Failed;
	} catch (const std::bad_alloc&) {
		return EditorSourceOperationResult::Failed;
	}
}

XmlScriptDiagnostic XmlScriptBackend::ApplySourceText(const CString& text, const CString& operationName,
	const CString& encoding, bool contentChanged, bool clearHistory) try
{
	XmlScriptDiagnostic diagnostic = ValidateSourceText(text);
	if(!diagnostic.valid) return diagnostic;
	CString previous;
	const bool documentWasDirty = m_document->DocChanged() || m_source.SendMessage(SCI_GETMODIFY) != 0;
	if(!GetSourceText(previous)) { diagnostic.valid = false; diagnostic.message = L"Could not capture the document before applying XML."; return diagnostic; }
	if(previous == text && encoding.IsEmpty()) {
		if (clearHistory) {
			diagnostic.error = ClearHistory();
			diagnostic.valid = SUCCEEDED(diagnostic.error);
		}
		return diagnostic;
	}
	if (m_sourceIsActive()) {
		// The editable XML is authoritative in Source, as with a typed edit.
		// The normal Source-to-Body transition consumes this buffer.
		diagnostic.error = clearHistory ? ReplaceSourceAndClearHistory(text) : ReplaceSourceText(text);
		diagnostic.valid = SUCCEEDED(diagnostic.error);
		if (!diagnostic.valid) diagnostic.message = L"Could not replace the XML while preserving Source undo history.";
		return diagnostic;
	}

	// Allocate the second candidate before opening the parent undo group.
	CComBSTR candidate;
	if (contentChanged) {
		candidate.Attach(AllocateXmlCandidate(text, L"apply-bstr"));
		if (!candidate) return XmlFailure(E_OUTOFMEMORY);
	}
	CComPtr<IOleUndoManager> manager = GetUndoManager(m_document);
	if (clearHistory) {
		const HRESULT ready = CheckHistoryCanBeCleared(manager, m_source);
		if (FAILED(ready)) return XmlFailure(ready);
	}
	CComObject<XmlScriptUndoUnit>* unit = NULL;
	HRESULT result = manager ? CComObject<XmlScriptUndoUnit>::CreateInstance(&unit) : E_NOINTERFACE;
	CComPtr<IOleUndoUnit> owned(unit);
	XmlVisualState before, after;
	std::unique_ptr<FbeUndo::HistoryCheckpoint> history;
	bool opened = false, committed = false, mutationStarted = false;
	try {
		CheckError(result);
		history = std::make_unique<FbeUndo::HistoryCheckpoint>(manager);
		if(!VerifyXmlUndoParentProtocol()) CheckError(E_UNEXPECTED);
		before.Capture(m_document);
		if (!encoding.IsEmpty()) before.saveEncoding = m_document->EffectiveSaveEncoding();
		unit->Initialize(this, previous, text, documentWasDirty, operationName, before, before, !clearHistory);
		CheckError(manager->Open(unit)); opened=true;
		if (RuntimeTests::ConsumeXmlMemoryFault(L"apply-atl-after-open")) AtlThrow(E_OUTOFMEMORY);
		if (contentChanged) {
			FbeDom::MarkupUndoUnitScope native(m_document->m_body.MarkupServices(), operationName);
			mutationStarted = true;
			diagnostic = ApplySnapshot(text, true, candidate, !clearHistory);
			native.Close();
		}
		if (!diagnostic.valid) CheckError(FAILED(diagnostic.error) ? diagnostic.error : E_FAIL);
		if (!encoding.IsEmpty()) { mutationStarted = true; m_document->SetScriptSaveEncoding(encoding); }
		after.Capture(m_document);
		after.saveEncoding = encoding;
		unit->Initialize(this, previous, text, documentWasDirty, operationName, before, after, !clearHistory);
		CheckError(manager->Close(unit,TRUE)); opened=false; committed=true;
		if (clearHistory) CheckError(DiscardXmlOleHistory(manager));
	} catch (const _com_error& error) { diagnostic.error = error.Error(); }
	catch (const CAtlException& error) { diagnostic.error = error.m_hr; }
	catch (const std::bad_alloc&) { diagnostic.error = E_OUTOFMEMORY; }
	catch (...) { diagnostic.error = E_UNEXPECTED; }
	if (committed && SUCCEEDED(diagnostic.error)) {
		if (clearHistory) {
			ClearSourceHistory(m_source, false);
			if (m_invalidateSource) m_invalidateSource();
		}
		return diagnostic;
	}
	if (opened || committed) {
		try {
			if (mutationStarted) {
				if (opened) CheckError(manager->Close(unit,TRUE));
				CheckError(manager->UndoTo(unit));
				before.Restore(m_document);
				if (!clearHistory && m_synchronize) m_synchronize(previous);
				RestoreXmlHistory(manager, *history);
			} else {
				CheckError(manager->Close(unit,FALSE));
				CheckError(history->Restore(manager));
			}
		} catch (...) {
			diagnostic.valid = false;
			diagnostic.error = E_ABORT;
			diagnostic.message.Empty();
			return diagnostic;
		}
	}
	diagnostic.valid = false;
	if (diagnostic.error != E_OUTOFMEMORY)
		diagnostic.message = L"Could not register the XML operation with the standard undo manager.";
	return diagnostic;
}
catch (const _com_error& error) { return XmlFailure(error.Error()); }
catch (const CAtlException& error) { return XmlFailure(error.m_hr); }
catch (const std::bad_alloc&) { return XmlFailure(E_OUTOFMEMORY); }
catch (...) { return XmlFailure(E_UNEXPECTED); }
