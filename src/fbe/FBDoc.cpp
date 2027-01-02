// Doc.cpp: implementation of the Doc class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include <initializer_list>
#include <limits>
#include "../common/diagnostics/TraceZone.h"
#include "../common/diagnostics/CoverageLambda.h"
#include "../version.h"
#include "ImageImport.h"
#include "BinaryId.h"
#include "FictionBookFileType.h"
#include "RuntimeLocalization.h"
#include "resource.h"
#include "res1.h"

#include "utils.h"
#include "apputils.h"

#include "FBDoc.h"
#include "document/NewDocumentMetadata.h"
#include "settings/ProfileFiles.h"
#include "dom/MshtmlTagSnapshot.h"
#include "view/VisualDomNormalizer.h"
#include "scripts/ScriptExecutionContext.h"
#include "Scintilla.h"
#include "Settings.h"
#include "ThemeManager.h"
#include "settings\\EditorBackgrounds.h"
#include "ElementDescMnr.h"
#include "StartupTrace.h"
#include "scripts/ScriptBinaryDocument.h"
#include "scripts/ScriptDocumentResources.h"
#include "scripts/ScriptBinaryEdit.h"
#include "binary/BinaryDocumentStore.inl"
#include "BackupFileCommit.h"
#include "testing/RuntimeTestScenarioMode.h"
#include <chrono>
#include <atlenc.h>
#include <new>
#include <psapi.h>
#include <shlwapi.h>
#include <set>
#include <vector>

extern CElementDescMnr _EDMnr;

extern CSettings _Settings;

namespace FB {

static void ApplyRuntimeBodyColors(MSHTML::IHTMLDocument2Ptr document);
static void ApplyRuntimeTableTheme(MSHTML::IHTMLDocument2Ptr document);
static void ApplyRuntimeScrollbarTheme(MSHTML::IHTMLDocument2Ptr document);

static bool IsHighContrastEnabled()
{
	// The unattended runtime regression uses this switch to exercise the same
	// accessibility branch without changing the machine-wide Windows setting.
	wchar_t testMode[4] = {}, forced[4] = {};
	if(::GetEnvironmentVariable(L"FBE_NEXT_TEST_MODE", testMode, _countof(testMode)) == 1 && testMode[0] == L'1' &&
		::GetEnvironmentVariable(L"FBE_NEXT_TEST_FORCE_HIGH_CONTRAST", forced, _countof(forced)) == 1 && forced[0] == L'1')
		return true;
	HIGHCONTRAST highContrast = {}; highContrast.cbSize = sizeof(highContrast);
	return ::SystemParametersInfo(SPI_GETHIGHCONTRAST, sizeof(highContrast), &highContrast, 0) &&
		(highContrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
}

static void ApplyEditorBackground(MSHTML::IHTMLStylePtr& style)
{
	MSHTML::IHTMLCSSStyleDeclarationPtr css(style);
	auto setBackgroundSize = [&css, &style](const wchar_t* value) {
		_variant_t setting(value);
		if(css != NULL) { _variant_t priority; css->setProperty(L"background-size", &setting, &priority); }
		// Older document modes do not round-trip this CSS3 property through
		// cssText, but retain it as a style attribute for the renderer.
		style->setAttribute(L"background-size", setting, 0);
	};
	style->backgroundImage = L"none";
	style->backgroundRepeat = L"repeat";
	style->backgroundPosition = L"0 0";
	setBackgroundSize(L"auto");
	style->backgroundAttachment = L"scroll";
	if(IsHighContrastEnabled()) return;
	CString path;
	if(_Settings.GetEditorBackgroundKind() == L"builtin") EditorBackgrounds::ResolveBuiltIn(_Settings.GetEditorBackgroundId(), path);
	else if(_Settings.GetEditorBackgroundKind() == L"custom" && EditorBackgrounds::IsSupportedLocalImage(_Settings.GetEditorBackgroundCustomPath())) path = _Settings.GetEditorBackgroundCustomPath();
	if(path.IsEmpty()) return;
	const CString uri = U::UrlFromPath(path); if(uri.IsEmpty()) return;
	// UrlCreateFromPath percent-escapes reserved path characters; quoting keeps
	// the URI intact for CSS even when a local path contains parentheses or spaces.
	CString image; image.Format(L"url(\"%s\")", static_cast<LPCWSTR>(uri));
	style->backgroundImage = static_cast<LPCWSTR>(image);
	style->backgroundAttachment = L"fixed";
	const CString layout = _Settings.GetEditorBackgroundLayout();
	if(layout == L"center") { style->backgroundRepeat = L"no-repeat"; style->backgroundPosition = L"center center"; }
	else if(layout == L"contain") { style->backgroundRepeat = L"no-repeat"; style->backgroundPosition = L"center center"; setBackgroundSize(L"contain"); }
	else if(layout == L"cover") { style->backgroundRepeat = L"no-repeat"; style->backgroundPosition = L"center center"; setBackgroundSize(L"cover"); }
}

// Журнал не содержит имён и путей книг: для диагностики достаточно факта
// наличия файла и результата операции.
static void TraceDocumentEvent(const wchar_t* code, const wchar_t* operation, const CString& filename)
{
	CString trace;
	trace.Format(L"%s; file-present=%d", operation, filename.IsEmpty() ? 0 : 1);
	StartupTrace::Event(L"document", code, trace);
}

static void TraceRecoveryEvent(const wchar_t* code, const wchar_t* operation, const CString& filename)
{
	CString trace;
	trace.Format(L"%s; file-present=%d", operation, filename.IsEmpty() ? 0 : 1);
	StartupTrace::Event(L"recovery", code, trace);
}

static void TraceOptionalDiagnosticWarning(const wchar_t* code, HRESULT result, const wchar_t* operation)
{
	static volatile LONG unknownNameWarnings[5] = {};
	int warningIndex = -1;
	if (wcscmp(code, L"J011") == 0) warningIndex = 0;
	else if (wcscmp(code, L"J013") == 0) warningIndex = 1;
	else if (wcscmp(code, L"J115") == 0) warningIndex = 2;
	else if (wcscmp(code, L"J117") == 0) warningIndex = 3;
	else if (wcscmp(code, L"J119") == 0) warningIndex = 4;
	if (result == DISP_E_UNKNOWNNAME && warningIndex >= 0 && ::InterlockedExchange(&unknownNameWarnings[warningIndex], 1) != 0)
		return;
	CString details;
	details.Format(L"hr=0x%08lX; %s unavailable", static_cast<unsigned long>(result), operation);
	StartupTrace::Warning(L"diagnostic", code, details);
}

static void TraceScriptStageSnapshot(const wchar_t* code, const wchar_t* name, BSTR stage)
{
	CString details;
	details.Format(L"%s=%s", name, (LPCWSTR)StartupTrace::SanitizeLogText(stage, 32));
	// Keep the actual J stage intact for crash diagnostics: this is a C++ query result.
	StartupTrace::Event(L"document", code, details);
}

static bool DispatchHasMember(IDispatch* dispatch, const wchar_t* name)
{
	if (!dispatch || !name || !*name) return false;
	LPOLESTR names[1] = { const_cast<LPOLESTR>(name) };
	DISPID dispid = DISPID_UNKNOWN;
	return SUCCEEDED(dispatch->GetIDsOfNames(IID_NULL, names, 1, LOCALE_SYSTEM_DEFAULT, &dispid));
}

static CString GetDiagnosticFaultInjection()
{
	if (!StartupTrace::Enabled())
		return CString();
	wchar_t testMode[4] = {};
	const DWORD testModeLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_MODE", testMode, _countof(testMode));
	if (testModeLength != 1 || testMode[0] != L'1')
		return CString();
	wchar_t value[64] = {};
	const DWORD length = ::GetEnvironmentVariable(L"FBE_NEXT_FAULT_INJECT", value, _countof(value));
	if (!length || length >= _countof(value))
		return CString();
	const CString point(value);
	static const wchar_t* const allowed[] = {
		L"get-extended-style", L"inflate-paragraphs", L"css-restore-failure",
		L"api-load-return-false", L"api-load-exception", L"api-load-private-exception", L"first-set-external",
		L"second-set-external", L"optional-diagnostic-api-missing", L"navigate-error",
		L"document-complete-timeout", L"controlled-load-failure+css-restore-failure",
		L"drop-row-after-normalize", L"change-colspan-after-normalize", L"table-snapshot-atl-oom",
		L"drop-serialized-row-during-analysis", L"recovery-reentrant-new", L"post-save-checkpoint-atl-oom", L"post-save-install-atl-oom"
	};
	for (UINT index = 0; index < _countof(allowed); ++index)
		if (point.CompareNoCase(allowed[index]) == 0)
			return point;
	return CString();
}

static void ApplyDiagnosticFaultInjection(MSHTML::IHTMLDocument2Ptr document)
{
	const CString point = GetDiagnosticFaultInjection();
	if (point.IsEmpty() || !document)
		return;
	try
	{
		MSHTML::IHTMLWindow2Ptr window(document->parentWindow);
		if (!window)
		{
			StartupTrace::HResult(L"fault", L"FI001", E_NOINTERFACE, L"fault injection window unavailable");
			return;
		}
		CString script;
		script.Format(L"window.fbeNextFaultInjection='%s';", (LPCWSTR)point);
		window->execScript(_bstr_t(script), _bstr_t(L"JScript"));
		StartupTrace::HResult(L"fault", L"FI002", S_OK, L"fault injection flag applied");
		CString details; details.Format(L"point=%s", (LPCWSTR)point);
		StartupTrace::Event(L"fault", L"FI000", details);
	}
	catch (const _com_error& error)
	{
		StartupTrace::HResult(L"fault", L"FI003", error.Error(), L"fault injection flag");
	}
}

static void TraceHtmlDocumentState(MSHTML::IHTMLDocument2Ptr document)
{
	try
	{
		if (!document)
		{
			StartupTrace::Error(L"webbrowser", L"WB300", L"HTML document unavailable");
			return;
		}
		MSHTML::IHTMLDocument4Ptr document4(document);
		_bstr_t url(document4 ? document4->URLUnencoded : L"");
		_bstr_t readyState(document->readyState);
		MSHTML::IHTMLDocument5Ptr document5(document);
		MSHTML::IHTMLDocument6Ptr document6(document);
		_bstr_t compatMode(document5 ? document5->compatMode : L"(unknown)");
		_variant_t documentModeValue(document6 ? document6->documentMode : _variant_t());
		long documentMode = documentModeValue.vt == VT_I4 ? documentModeValue.lVal : -1;
		_bstr_t charset(document->charset);
		MSHTML::IHTMLDocument3Ptr document3(document);
		const bool hasBody = (bool)document->body;
		const bool hasCss = document3 && (bool)document3->getElementById(L"css");
		const bool hasFbwDesc = document3 && (bool)document3->getElementById(L"fbw_desc");
		const bool hasFbwBody = document3 && (bool)document3->getElementById(L"fbw_body");
		const bool hasUserCmd = document3 && (bool)document3->getElementById(L"userCmd");
		MSHTML::IHTMLWindow2Ptr window(document->parentWindow);
		MSHTML::IOmNavigatorPtr navigator = window ? window->navigator : NULL;
		_bstr_t userAgent(navigator ? navigator->userAgent : L"");
		_bstr_t appVersion(navigator ? navigator->appVersion : L"");
		IDispatchPtr external = window ? window->external : NULL;
		UINT externalTypeInfoCount = 0;
		const HRESULT externalTypeInfoResult = external ? external->GetTypeInfoCount(&externalTypeInfoCount) : E_NOINTERFACE;
		const wchar_t* const externalType = external ? L"object" : L"undefined";
		IDispatchPtr script(MSHTML::IHTMLDocumentPtr(document)->Script);
		const bool hasApiLoadFB2 = DispatchHasMember(script, L"apiLoadFB2");
		const bool hasApiSetDiagnosticTrace = DispatchHasMember(script, L"apiSetDiagnosticTraceEnabled");
		const bool hasApiOperationStage = DispatchHasMember(script, L"apiGetDiagnosticOperationStage");
		const bool hasApiFailureStage = DispatchHasMember(script, L"apiGetDiagnosticFailureStage");
		const bool hasApiLastTraceEvent = DispatchHasMember(script, L"apiGetDiagnosticLastTraceEvent");
		const bool hasApiBridgeState = DispatchHasMember(script, L"apiGetDiagnosticTraceBridgeState");
		CString trace;
		trace.Format(L"url=%s; ready-state=%s; document-mode=%ld; compat-mode=%s; charset=%s; body=%d; css=%d; fbw_desc=%d; fbw_body=%d; userCmd=%d; user-agent=%s; app-version=%s; external=%d; typeof-window.external=%s; external-typeinfo=%u; external-typeinfo-hr=0x%08lX; apiLoadFB2=%d; apiSetDiagnosticTraceEnabled=%d; apiGetDiagnosticOperationStage=%d; apiGetDiagnosticFailureStage=%d; apiGetDiagnosticLastTraceEvent=%d; apiGetDiagnosticTraceBridgeState=%d",
			(LPCWSTR)StartupTrace::RedactPath((const wchar_t*)url), (const wchar_t*)readyState,
			documentMode, (const wchar_t*)compatMode, (const wchar_t*)charset,
			hasBody ? 1 : 0, hasCss ? 1 : 0, hasFbwDesc ? 1 : 0, hasFbwBody ? 1 : 0, hasUserCmd ? 1 : 0, (LPCWSTR)StartupTrace::SanitizeLogText((const wchar_t*)userAgent, 256), (LPCWSTR)StartupTrace::SanitizeLogText((const wchar_t*)appVersion, 256),
			external ? 1 : 0, externalType, externalTypeInfoCount, static_cast<unsigned long>(externalTypeInfoResult), hasApiLoadFB2 ? 1 : 0,
			hasApiSetDiagnosticTrace ? 1 : 0, hasApiOperationStage ? 1 : 0, hasApiFailureStage ? 1 : 0, hasApiLastTraceEvent ? 1 : 0, hasApiBridgeState ? 1 : 0);
		StartupTrace::Event(L"webbrowser", L"WB310", trace);
	}
	catch (_com_error& error)
	{
		StartupTrace::HResult(L"webbrowser", L"WB320", error.Error(), L"HTML document state");
	}
}// namespaces
const _bstr_t	  FBNS(L"http://www.gribuser.ru/xml/fictionbook/2.0");
const _bstr_t	  XLINKNS(L"http://www.w3.org/1999/xlink");
const _bstr_t	  NEWLINE(L"\n");

// document list
CSimpleMap<Doc*,Doc*>	Doc::m_active_docs;
Doc* FB::Doc::m_active_doc;
bool FB::Doc::m_fast_mode;

Doc   *Doc::LocateDocument(const wchar_t *id) {
  if (!id || *id < L'0' || *id > L'9')
    return nullptr;
  wchar_t* end = nullptr;
  const auto value = wcstoull(id, &end, 10);
  if (*end || value >= (std::numeric_limits<ULONG_PTR>::max)())
    return nullptr;
  return m_active_docs.Lookup(reinterpret_cast<Doc*>(static_cast<ULONG_PTR>(value)));
}

// initialize a new Doc
Doc::Doc(HWND hWndFrame) :
     m_binaryStore(StartupTrace::Enabled()),
     m_filename(_T("Untitled.fb2")), m_namevalid(false), m_file_type(FictionBookFileType::Fb2),
//	     m_desc(hWndFrame,false),
		 m_body(hWndFrame, true), m_editor(m_body),
	     m_frame(hWndFrame),
//		 m_desc_ver(-1),
		 m_body_ver(-1),
//	     m_desc_cp(-1),
		 m_body_cp(-1),
	     m_encoding(_T("utf-8")),
	     m_last_save_error(S_OK),
	     m_serialization_unsafe(false),
	     m_save_transaction_active(false)
{
	  ::CoCreateGuid(&m_clipboard_identity);
	  m_editor.SetDocumentFilePathSource(&m_filename, &m_namevalid);
	  m_editor.SetOwningDocument(this);
  m_active_docs.Add(this,this);
}

// destroy a Doc
Doc::~Doc() {
  TraceBinaryStore();
  m_binaryStore.Clear();
  // destroy windows explicitly
//  if (m_desc.IsWindow())
//    m_desc.DestroyWindow();
  if (m_editor.IsWindow())
	 m_editor.DestroyWindow();
  m_active_docs.Remove(this);
}

bool Doc::CaptureBodyHtml(_bstr_t& html) {
	try {
		MSHTML::IHTMLDocument2Ptr document(m_editor.Document());
		MSHTML::IHTMLElementPtr body(document ? MSHTML::IHTMLElementPtr(document->all->item(L"fbw_body")) : MSHTML::IHTMLElementPtr());
		if (!body) return false;
		html = body->innerHTML;
		return true;
	} catch (const _com_error&) { return false; }
	catch (const CAtlException&) { return false; }
	catch (const std::bad_alloc&) { return false; }
}

static bool SameCapturedBodyHtml(const _bstr_t& left, const _bstr_t& right)
{
	const unsigned int length = left.length();
	return length == right.length() && (length == 0 ||
		std::char_traits<wchar_t>::compare(static_cast<LPCWSTR>(left), static_cast<LPCWSTR>(right), length) == 0);
}

bool Doc::CaptureBodyCheckpoint(_bstr_t& html, const _bstr_t* reusable) {
	_bstr_t captured;
	if (!CaptureBodyHtml(captured)) {
		html = _bstr_t();
		return false;
	}
	// Adopt the MSHTML BSTR rather than allocating and copying another full HTML document.
	html = reusable && SameCapturedBodyHtml(*reusable, captured) ? *reusable : captured;
	return true;
}

bool Doc::CaptureDescriptionState(CString& state, bool allowLegacy) {
	state.Empty();
	// Compare the complete Description markup and live control values; binary
	// payloads are guarded separately by their document-owned revision.
	if (!allowLegacy && (m_binaryLegacyDepth || m_binaryStore.Dirty())) return false;
	try {
		MSHTML::IHTMLDocument3Ptr document(m_editor.Document());
		MSHTML::IHTMLElementPtr description(document ? document->getElementById(L"fbw_desc") : NULL);
		if (!description) return false;
		MSHTML::IHTMLElementCollectionPtr controls(MSHTML::IHTMLElement2Ptr(description)->getElementsByTagName(L"*"));
		if (!controls) return false;
		auto append = [&](const _bstr_t& value) {
			CString length; length.Format(L"%u:", value.length()); state += length;
			state.Append(static_cast<LPCWSTR>(value), static_cast<int>(value.length()));
		};
		for (long index = 0; index < controls->length; ++index) {
			IDispatchPtr element(controls->item(_variant_t(index), _variant_t()));
			MSHTML::IHTMLInputElementPtr input(element);
			if (input) { append(_bstr_t(input->value)); append(_bstr_t(input->checked ? L"1" : L"0")); continue; }
			MSHTML::IHTMLTextAreaElementPtr area(element);
			if (area) { append(_bstr_t(area->value)); continue; }
			MSHTML::IHTMLSelectElementPtr select(element);
			if (select) append(_bstr_t(select->value));
		}
		// The root's display style changes when switching views and is not FB2 data.
		append(_bstr_t(description->innerHTML));
		return true;
	} catch (const _com_error&) { state.Empty(); return false; }
	catch (const CAtlException&) { state.Empty(); return false; }
	catch (const std::bad_alloc&) { state.Empty(); return false; }
}

bool Doc::DocChanged(bool reconcileTemplate) {
	if (m_script_encoding_override && m_encoding.CompareNoCase(m_saved_script_encoding) != 0) return true;
	const bool formChanged = m_editor.IsFormChanged();
	const long currentVersion = m_editor.GetVersionNumber();
	if (reconcileTemplate && m_hasNewTemplateBaseline && !m_newTemplateEdited && (formChanged || m_body_ver != currentVersion)) {
		// A delayed MSHTML initialization can change the version after New.
		// Compare the complete detached FB2, including metadata and binaries,
		// before accepting a new savepoint; never hide a real edit.
		const CString baseline = m_newTemplateXml;
		m_newTemplateEdited = true;
		_bstr_t currentBody;
		if (!formChanged && m_hasSavedBodyHtml && CaptureBodyHtml(currentBody) && SameCapturedBodyHtml(currentBody, m_savedBodyHtml)) {
			try {
				const auto snapshot = CreateDOMForAnalysis();
				if (snapshot && CString(static_cast<LPCWSTR>(snapshot->xml)) == baseline) {
					MarkSavePoint();
					m_newTemplateXml = baseline;
					m_hasNewTemplateBaseline = true;
					return false;
				}
			} catch (const _com_error&) { } catch (const std::bad_alloc&) { }
		}
	}
	if (m_scriptDescriptionCheckArmed && m_binaryLegacyDepth) {
		CString current;
		if (!CaptureDescriptionState(current, true) || current != m_scriptSavedDescription) return true;
	}
	return m_body_ver != m_editor.GetVersionNumber() || formChanged || !SavedBinaryMatches();
}

CString Doc::EffectiveSaveEncoding() const
{
	return (m_script_encoding_override || _Settings.KeepEncoding()) ? m_encoding : _Settings.GetDefaultEncoding();
}

void Doc::SetScriptSaveEncoding(const CString& encoding)
{
	if (EffectiveSaveEncoding().CompareNoCase(encoding) == 0) return;
	if (!m_script_encoding_override) m_saved_script_encoding = EffectiveSaveEncoding();
	m_encoding = encoding;
	m_script_encoding_override = true;
}

bool Doc::SavedBinaryMatches()
{
    if (!m_savedBinarySnapshotValid) return false;
    RecoveryBinarySnapshot current;
    return CaptureRecoveryBinaries(current) && SameRecoveryBinaries(m_savedBinarySnapshot, current);
}

void Doc::CaptureNewTemplateBaseline() {
	m_hasNewTemplateBaseline = false;
	m_newTemplateEdited = false;
	m_newTemplateXml.Empty();
	try {
		const auto snapshot = CreateDOMForAnalysis();
		if (snapshot) {
			m_newTemplateXml = static_cast<LPCWSTR>(snapshot->xml);
			m_hasNewTemplateBaseline = !m_newTemplateXml.IsEmpty();
		}
	} catch (const _com_error&) { } catch (const std::bad_alloc&) { }
}

void Doc::ReconcileNewTemplateAfterUndo() {
	if (!m_hasNewTemplateBaseline) return;
	// Form-change tracking is sticky across Undo. Clear it only after both the
	// visual body and the complete saved template, including binaries, match.
	_bstr_t current;
	if (!m_hasSavedBodyHtml || !CaptureBodyHtml(current) || !SameCapturedBodyHtml(current, m_savedBodyHtml)) return;
	try {
		const auto snapshot = CreateDOMForAnalysis();
		if (!snapshot || CString(static_cast<LPCWSTR>(snapshot->xml)) != m_newTemplateXml) return;
		const CString baseline = m_newTemplateXml;
		MarkSavePoint();
		m_newTemplateXml = baseline;
		m_hasNewTemplateBaseline = true;
	} catch (const _com_error&) { } catch (const std::bad_alloc&) { }
}

void Doc::ArmScriptDescriptionCheck() {
	if (!m_binaryLegacyDepth) return;
	m_scriptDescriptionCheckArmed = CaptureDescriptionState(m_scriptSavedDescription, true);
	if (!m_scriptDescriptionCheckArmed) m_body.MarkDescriptionFormChanged();
}

void Doc::ProtectSavedBinaries(RecoveryBinarySnapshot& snapshot) {
    m_savedBinarySnapshot.swap(snapshot);
    m_savedBinarySnapshotValid = true;
    m_preserveSavedBinarySnapshot = true;
}

void Doc::MarkSavePoint() {
	SetSavePoint(nullptr, nullptr, nullptr);
}

void Doc::SetSavePoint(const _bstr_t* verifiedBody, const CString* verifiedDescription, RecoveryBinarySnapshot* persistedBinaries) {
	m_saved_script_encoding = m_encoding;
	m_hasNewTemplateBaseline = false;
	m_newTemplateEdited = false;
	m_newTemplateXml.Empty();
	if (verifiedBody) {
		m_savedBodyHtml = m_hasRecoveryBodyHtml && SameCapturedBodyHtml(*verifiedBody, m_recoveryBodyHtml) ? m_recoveryBodyHtml : *verifiedBody;
		m_hasSavedBodyHtml = true;
	} else {
		m_hasSavedBodyHtml = CaptureBodyCheckpoint(m_savedBodyHtml, m_hasRecoveryBodyHtml ? &m_recoveryBodyHtml : nullptr);
	}
	m_reconcilePasteHistoryClean = false;
	if (persistedBinaries && GetDiagnosticFaultInjection() == L"post-save-install-atl-oom")
		throw CAtlException(E_OUTOFMEMORY);
	m_editor.ResetFormChanged();
    // A save may have serialized earlier bytes than a reentrant callback left
    // in memory. Preserve that checkpoint until the current payload matches.
    if (!persistedBinaries && (!m_preserveSavedBinarySnapshot || SavedBinaryMatches())) {
        m_savedBinarySnapshot.clear();
        m_savedBinarySnapshotValid = CaptureRecoveryBinaries(m_savedBinarySnapshot);
        m_preserveSavedBinarySnapshot = false;
    }
	if (verifiedDescription) {
		m_savedDescriptionState = *verifiedDescription;
		m_hasDescriptionSavepoint = true;
	} else m_hasDescriptionSavepoint = CaptureDescriptionState(m_savedDescriptionState);
	m_savedBinaryRevision = m_binaryStore.payloads.Revision();
	m_savedLegacyEpoch = m_binaryLegacyEpoch;
	m_body_ver = m_editor.GetVersionNumber();
	// All potentially throwing work has completed. Transfer persisted payloads once.
	if (persistedBinaries) ProtectSavedBinaries(*persistedBinaries);
}

static void TracePostCommitSavepointFailure(HRESULT error) noexcept
{
	try { StartupTrace::HResult(L"document", L"D228", error, L"post-commit savepoint verification or installation"); }
	catch (...) { } // Logging cannot turn a successful file replacement into an error.
}

void Doc::FinalizeNativeSave(bool changed, const _bstr_t& verifiedBody, const CString& verifiedDescription,
    RecoveryBinarySnapshot& persistedBinaries)
{
	m_postSaveChanges = true;
	if (!changed) {
		try {
			SetSavePoint(&verifiedBody, &verifiedDescription, &persistedBinaries);
			m_postSaveChanges = false;
			return;
		} catch (const _com_error& error) {
			TracePostCommitSavepointFailure(error.Error());
		} catch (const CAtlException& error) {
			TracePostCommitSavepointFailure(error.m_hr);
		} catch (const std::bad_alloc&) {
			TracePostCommitSavepointFailure(E_OUTOFMEMORY);
		}
	}
	// A failed install may already have modified part of the savepoint. Keep
	// the book dirty and discard the unverified HTML and metadata checkpoint.
	ResetSavePoint();
	m_savedBodyHtml = _bstr_t();
	m_hasSavedBodyHtml = false;
	m_body.MarkDescriptionFormChanged();
	ProtectSavedBinaries(persistedBinaries);
}

void Doc::ReconcileDescriptionSavepoint(bool nativeBodyUndo) {
	if (!DocChanged() || !m_hasDescriptionSavepoint || m_binaryLegacyDepth) return;
	if (nativeBodyUndo && m_script_encoding_override && m_encoding.CompareNoCase(m_saved_script_encoding) != 0) return;
	// A confirmed native Body Undo may cross the legacy script epoch.
	// The persisted body, description and binary data must still match.
	if (m_savedLegacyEpoch != m_binaryLegacyEpoch && !nativeBodyUndo) return;
	try { ReconcileBinaryStore(); } catch (...) { return; }
	if (m_binaryStore.Dirty() || !SavedBinaryMatches() ||
		m_savedBinaryRevision != m_binaryStore.payloads.Revision()) return;
	_bstr_t body;
	CString description;
	if (!m_hasSavedBodyHtml || !CaptureBodyHtml(body) || !SameCapturedBodyHtml(body, m_savedBodyHtml) ||
		!CaptureDescriptionState(description) || description != m_savedDescriptionState) return;
	MarkSavePoint();
}

void Doc::ReconcileUnchangedStartupTemplate() {
	_bstr_t current;
	if (m_hasSavedBodyHtml && !m_editor.IsFormChanged() && CaptureBodyHtml(current) && SameCapturedBodyHtml(current, m_savedBodyHtml) && SavedBinaryMatches())
		MarkSavePoint();
}

void Doc::MarkDocCP() {
	++m_recoveryCheckpointGeneration;
	m_body_cp = m_editor.GetVersionNumber();
	m_hasRecoveryBodyHtml = CaptureBodyCheckpoint(m_recoveryBodyHtml, m_hasSavedBodyHtml ? &m_savedBodyHtml : nullptr);
	m_editor.ResetFormCP();
}

void Doc::MarkDocCPIfChanged(bool force) {
	// An unchanged version already has the recovery HTML snapshot. A replaced
	// Source document must refresh it even if MSHTML reused a version number.
	if (force || !m_hasRecoveryBodyHtml || DocRelChanged()) MarkDocCP();
}

void Doc::RecordSourceProjectionCheckpoint()
{
	m_sourceProjectionVersion = -1;
	m_sourceProjectionDescription.Empty();
	try {
		const long version = m_editor.GetVersionNumber();
		const auto generation = m_recoveryCheckpointGeneration;
		const auto revision = m_binaryStore.payloads.Revision();
		const auto legacyEpoch = m_binaryLegacyEpoch;
		CString description;
		if (version < 0 || !m_hasRecoveryBodyHtml || m_body_cp != version || m_editor.IsFormCP() ||
			!CaptureDescriptionState(description) || m_editor.GetVersionNumber() != version ||
			m_body_cp != version || m_editor.IsFormCP() || m_binaryStore.Dirty() || m_binaryLegacyDepth ||
			m_recoveryCheckpointGeneration != generation ||
			m_binaryStore.payloads.Revision() != revision || m_binaryLegacyEpoch != legacyEpoch)
			return;
		m_sourceProjectionDescription = description;
		m_sourceProjectionVersion = version;
		m_sourceProjectionGeneration = generation;
		m_sourceProjectionBinaryRevision = revision;
		m_sourceProjectionLegacyEpoch = legacyEpoch;
	} catch (const _com_error&) {}
	catch (const CAtlException&) {}
	catch (const std::bad_alloc&) {}
}

bool Doc::SourceProjectionCheckpointDisplaced() const
{
	return m_sourceProjectionVersion >= 0 && (m_sourceProjectionGeneration != m_recoveryCheckpointGeneration ||
		m_binaryStore.Dirty() || m_binaryLegacyDepth || m_binaryStore.payloads.Revision() != m_sourceProjectionBinaryRevision ||
		m_binaryLegacyEpoch != m_sourceProjectionLegacyEpoch);
}

bool Doc::ReconcileSourceProjectionCheckpoint()
{
	try {
		const auto unchangedMetadata = [&] {
			return !m_editor.IsFormCP() && !m_binaryStore.Dirty() && !m_binaryLegacyDepth &&
				m_binaryStore.payloads.Revision() == m_sourceProjectionBinaryRevision &&
				m_binaryLegacyEpoch == m_sourceProjectionLegacyEpoch;
		};
		if (m_sourceProjectionVersion < 0 || SourceProjectionCheckpointDisplaced() || m_body_cp != m_sourceProjectionVersion ||
			!m_hasRecoveryBodyHtml || !unchangedMetadata()) return false;
		const long version = m_editor.GetVersionNumber();
		if (version < 0) return false;
		_bstr_t body;
		CString description;
		if (!CaptureBodyHtml(body) || !SameCapturedBodyHtml(body, m_recoveryBodyHtml) ||
			!CaptureDescriptionState(description) || description != m_sourceProjectionDescription ||
			m_editor.GetVersionNumber() != version || m_body_cp != m_sourceProjectionVersion || SourceProjectionCheckpointDisplaced() ||
			!unchangedMetadata()) return false;
		// The HTML, description and binary generation still describe the cached
		// source. Adopt the new presentation version without another HTML copy.
		m_body_cp = version;
		m_sourceProjectionVersion = version;
		return true;
	} catch (const _com_error&) { return false; }
	catch (const CAtlException&) { return false; }
	catch (const std::bad_alloc&) { return false; }
}

void Doc::RestoreCleanIfBodyMatches() {
	if (!m_reconcilePasteHistoryClean) return;
	_bstr_t current;
	if (!CaptureBodyHtml(current)) return;
	if (m_hasSavedBodyHtml && !m_editor.IsFormChanged() && SameCapturedBodyHtml(current, m_savedBodyHtml) && SavedBinaryMatches())
		MarkSavePoint();
	if (m_hasRecoveryBodyHtml && !m_editor.IsFormCP() && SameCapturedBodyHtml(current, m_recoveryBodyHtml))
		MarkDocCP();
	if ((!m_hasSavedBodyHtml || SameCapturedBodyHtml(current, m_savedBodyHtml)) &&
		(!m_hasRecoveryBodyHtml || SameCapturedBodyHtml(current, m_recoveryBodyHtml)))
		m_reconcilePasteHistoryClean = false;
}

bool  Doc::GetBinary(const wchar_t *id,_variant_t& vt) {
  if (id && *id==L'#') {
      try {
          ReconcileBinaryStore();
          IDispatch* element = m_binaryStore.Element(id + 1);
          if (element) {
              CComDispatchDriver binary(element);
              if (SUCCEEDED(binary.GetPropertyByName(L"base64data", &vt))) return true;
          }
      } catch (const _com_error&) { } catch (const std::bad_alloc&) { }
	  CComDispatchDriver	    body(m_editor.Script());
    _variant_t	  vid(id+1);
    body.Invoke1(L"apiGetBinary",&vid,&vt);
    return true;
  }
  return false;
}

struct ThreadArgs {
  MSXML2::IXSLProcessor	*proc;
  HANDLE		hWr;
};

static DWORD __stdcall XMLTransformThread(LPVOID varg) {
  ThreadArgs			*arg=(ThreadArgs*)varg;

  arg->proc->put_output(_variant_t(U::NewStream(arg->hWr)));
  VARIANT_BOOL	val;
  arg->proc->raw_transform(&val);
  arg->proc->Release();

  delete arg;

  return 0;
}

void Doc::TransformXML(MSXML2::IXSLTemplatePtr tp,MSXML2::IXMLDOMDocument2Ptr doc,
    DocumentEditorHost& dest)
{
  StartupTrace::Event(L"xslt", L"T400", L"XML transform for view started");
  // create processor
  MSXML2::IXSLProcessorPtr	proc(tp->createProcessor());
  proc->input=_variant_t(doc.GetInterfacePtr());

  proc->addParameter(L"descriptionLayout", _Settings.GetDescriptionLayout().GetString(), _bstr_t());

  // add parameters
  CString	  fss(_Settings.GetStoredFont());
  if (!fss.IsEmpty())
    proc->addParameter(L"font",(const wchar_t *)fss,_bstr_t());

  DWORD		  fs = _Settings.GetStoredFontSize();
  if (fs>1) {
    fss.Format(_T("%d"), static_cast<int>(fs));
    proc->addParameter(L"fontSize",(const wchar_t *)fss,_bstr_t());
  }

  fs = _Settings.GetStoredColorFG();
  if (fs!=CLR_DEFAULT) {
    fss.Format(_T("rgb(%d,%d,%d)"),GetRValue(fs),GetGValue(fs),GetBValue(fs));
    proc->addParameter(L"colorFG",(const wchar_t *)fss,_bstr_t());
  }

  fs = _Settings.GetStoredColorBG();
  if (fs!=CLR_DEFAULT) {
    fss.Format(_T("rgb(%d,%d,%d)"),GetRValue(fs),GetGValue(fs),GetBValue(fs));
    proc->addParameter(L"colorBG",(const wchar_t *)fss,_bstr_t());
  }

  fs=::GetSysColor(COLOR_BTNFACE);
  fss.Format(_T("rgb(%d,%d,%d)"),GetRValue(fs),GetGValue(fs),GetBValue(fs));
  proc->addParameter(L"dlgBG",(const wchar_t *)fss,_bstr_t());

  fs=::GetSysColor(COLOR_BTNTEXT);
  fss.Format(_T("rgb(%d,%d,%d)"),GetRValue(fs),GetGValue(fs),GetBValue(fs));
  proc->addParameter(L"dlgFG",(const wchar_t *)fss,_bstr_t());

  proc->addParameter(L"dID",(const wchar_t *)MyID(),_bstr_t());

  // add jscript paths
  proc->addParameter(L"bodyscript",(const wchar_t *)U::UrlFromPath(U::GetProgDirFile(_T("body.js"))),_bstr_t());
  proc->addParameter(L"descscript",(const wchar_t *)U::UrlFromPath(U::GetProgDirFile(_T("desc.js"))),_bstr_t());

  ThreadArgs	*arg=new ThreadArgs;

  // pass the processor to worker thread, this is a dirty hack, but we know that
  // MSXML survives it, otherwise we'd have to jump through the hoops with
  // COM MTAs, because if we just marshal the pointer to worker thread, then
  // we'll deadlock in load. To do everything cleanly, we'd need to create the
  // XSL processor and XML documents in an MTA, and run the transforms there,
  // all this is rather awkward. Another alternative is to transform all XML
  // to memory and the load from it
  arg->proc=proc.Detach();

  // setup the streams
  HANDLE	  hRd = NULL;
  if (!::CreatePipe(&hRd,&arg->hWr,NULL,0)) {
    arg->proc->Release();
    delete arg;
    throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));
  }

  // start the processor
  HANDLE transformThread = ::CreateThread(NULL,0,XMLTransformThread,arg,0,NULL);
  if (!transformThread) {
    ::CloseHandle(hRd);
    ::CloseHandle(arg->hWr);
    arg->proc->Release();
    delete arg;
    throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));
  }
  ::CloseHandle(transformThread);

  // now stuff the data into mshtml
	dest.LoadTransformedHtml(U::NewStream(hRd));
  StartupTrace::Event(L"xslt", L"T490", L"XML transform for view completed");
}

static MSXML2::IXSLTemplatePtr	LoadXSL(const CString& path) {
  CString trace;
  trace.Format(L"XSL load; template=%s", path.CompareNoCase(L"body.xsl") == 0 ? L"body" : L"description");
  StartupTrace::Event(L"xslt", L"T300", trace);
  MSXML2::IXMLDOMDocument2Ptr	xsl(U::CreateDocument(true));
  if (!U::LoadXml(xsl,U::GetProgDirFile(path)))
  {
    StartupTrace::Error(L"xslt", L"T301", L"XSL load failed");
    throw _com_error(E_FAIL);
  }
  MSXML2::IXSLTemplatePtr	tp(U::CreateTemplate());
  tp->stylesheet=xsl;
  StartupTrace::Event(L"xslt", L"T390", L"XSL template prepared");
  return tp;
}

// loading
/*bool	Doc::LoadFromDOM(HWND hWndParent,MSXML2::IXMLDOMDocument2 *dom) {
  try {
    dom->setProperty(L"SelectionLanguage",L"XPath");
    CString   nsprop(L"xmlns:fb='");
    nsprop+=(const wchar_t *)FBNS;
    nsprop+=L"' xmlns:xlink='";
    nsprop+=(const wchar_t *)XLINKNS;
    nsprop+=L"'";
    dom->setProperty(L"SelectionNamespaces",(const TCHAR *)nsprop);

    // try to find out current encoding
    MSXML2::IXMLDOMProcessingInstructionPtr   pi(dom->firstChild);
    if (pi) {
      MSXML2::IXMLDOMNamedNodeMapPtr  attr(pi->attributes);
      if (attr) {
	MSXML2::IXMLDOMNodePtr	enc(attr->getNamedItem(L"encoding"));
	if (enc)
	  m_encoding=(const wchar_t *)enc->text;
      }
    }

    // create desc view
    m_desc.Create(hWndParent, CRect(0,0,500,500), _T("{8856F961-340A-11D0-A96B-00C04FD705A2}"));

    // navigate to blank page
    m_desc.Browser()->Navigate(L"about:blank");

    // run a message loop until it loads
    MSG	  msg;
    while (!m_desc.Loaded() && ::GetMessage(&msg,NULL,0,0)) {
      ::TranslateMessage(&msg);
      ::DispatchMessage(&msg);
    }

    // transform to html
    TransformXML(LoadXSL(_T("description.xsl")),dom,m_desc);

    // wait until it loads
    while (!m_desc.Loaded() && ::GetMessage(&msg,NULL,0,0)) {
      ::TranslateMessage(&msg);
      ::DispatchMessage(&msg);
    }

    // initialize view
    m_desc.Init();

    // store binaries
    CComDispatchDriver	  desc(m_desc.Script());
    _variant_t	    arg(dom);
    desc.Invoke1(L"PutBinaries",&arg);

    // create body view
    m_editor.Create(hWndParent, CRect(0,0,500,500), _T("{8856F961-340A-11D0-A96B-00C04FD705A2}"));

    // navigate body browser
    m_editor.Browser()->Navigate(L"about:blank");

    // wait until it loads
    while (!m_editor.Loaded() && ::GetMessage(&msg,NULL,0,0)) {
      ::TranslateMessage(&msg);
      ::DispatchMessage(&msg);
    }

    // transform to html
    TransformXML(LoadXSL(_T("body.xsl")),dom,m_editor);

    // wait until it loads
    while (!m_editor.Loaded() && ::GetMessage(&msg,NULL,0,0)) {
      ::TranslateMessage(&msg);
      ::DispatchMessage(&msg);
    }

    // initialize view
    m_editor.Init();

    // mark unchanged
    MarkSavePoint();

    // ok, now setup filename and return
    m_filename=_T("Untitled");
    m_namevalid=false;
  }
  catch (_com_error& e) {
    U::ReportError(e);
    return false;
  }

  return true;
}*/

static CString VariantTypeName(const VARIANT& value)
{
	const VARTYPE variantType = V_VT(&value);
	CString type;
	type.Format(L"VT_%u", static_cast<unsigned int>(variantType & VT_TYPEMASK));
	if (variantType & VT_BYREF) type += L"|VT_BYREF";
	if (variantType & VT_ARRAY) type += L"|VT_ARRAY";
	return type;
}

HRESULT Doc::InvokeFunc(LPCOLESTR FuncName, CComVariant *params, int count, CComVariant &vtResult, bool quiet)
{
	CString trace;
	trace.Format(L"InvokeFunc: %s; arguments=%d", FuncName, count);
	if (!quiet) StartupTrace::Event(L"script", L"C100", trace);

	if (!m_editor.Browser())
	{
		StartupTrace::HResult(L"script", L"C101", E_UNEXPECTED, L"web browser unavailable");
		return E_UNEXPECTED;
	}

	IHTMLDocument2Ptr doc = m_editor.Browser()->Document;
	if (!doc)
	{
		StartupTrace::HResult(L"script", L"C102", E_NOINTERFACE, L"HTML document unavailable");
		return E_NOINTERFACE;
	}

	CComPtr<IDispatch> pScript;
	HRESULT hr = doc->get_Script(&pScript);
	if (!quiet) StartupTrace::HResult(L"script", L"C110", hr, L"get_Script");
	if (FAILED(hr) || !pScript)
		return FAILED(hr) ? hr : E_NOINTERFACE;

	LPOLESTR szMember = const_cast<LPOLESTR>(FuncName);
	DISPID dispid = DISPID_UNKNOWN;
	hr = pScript->GetIDsOfNames(IID_NULL, &szMember, 1, LOCALE_SYSTEM_DEFAULT, &dispid);
	trace.Format(L"GetIDsOfNames: name=%s; dispid=%ld", FuncName, static_cast<long>(dispid));
	if (!quiet) StartupTrace::DispatchResult(L"script", L"C120", hr, trace);
	if (FAILED(hr))
		return hr;

	if (count < 0)
		return E_INVALIDARG;

	CString argumentTypes;
	if (params)
	{
		for (int index = 0; index < count; ++index)
		{
			if (!argumentTypes.IsEmpty())
				argumentTypes += L",";
			argumentTypes += VariantTypeName(params[index]);
		}
	}
	else if (count != 0)
		return E_INVALIDARG;
	trace.Format(L"Invoke: dispid=%ld; argument-types=[%s]", static_cast<long>(dispid),
		(const wchar_t*)argumentTypes);
	if (!quiet) StartupTrace::Event(L"script", L"C130", trace);

	DISPPARAMS dispatchParameters = {};
	dispatchParameters.rgvarg = params;
	dispatchParameters.cArgs = count;
	EXCEPINFO exceptionInfo = {};
	UINT argumentError = UINT_MAX;
	::VariantClear(&vtResult);
	::VariantInit(&vtResult);
	hr = pScript->Invoke(dispid, IID_NULL, LOCALE_SYSTEM_DEFAULT, DISPATCH_METHOD,
		&dispatchParameters, &vtResult, &exceptionInfo, &argumentError);
	CComPtr<IErrorInfo> errorInfo;
	if (FAILED(hr))
		::GetErrorInfo(0, &errorInfo);
	HRESULT (STDMETHODCALLTYPE *deferredFillIn)(EXCEPINFO*) = exceptionInfo.pfnDeferredFillIn;
	 exceptionInfo.pfnDeferredFillIn = NULL;
	 if (deferredFillIn) deferredFillIn(&exceptionInfo);

	CString details;
	CString argumentText;
	if(argumentError == UINT_MAX) argumentText = L"none";
	else argumentText.Format(L"%u", argumentError);
	details.Format(L"Invoke: dispid=%ld; argument-error=%s; result-type=VT_%u",
		static_cast<long>(dispid), (LPCWSTR)argumentText, static_cast<unsigned int>(V_VT(&vtResult)));
	details += StartupTrace::FormatComExceptionMetadata(&exceptionInfo, errorInfo);
	if (exceptionInfo.bstrDescription) ::SysFreeString(exceptionInfo.bstrDescription);
	if (exceptionInfo.bstrSource) ::SysFreeString(exceptionInfo.bstrSource);
	if (exceptionInfo.bstrHelpFile) ::SysFreeString(exceptionInfo.bstrHelpFile);
	if (errorInfo) ::SetErrorInfo(0, errorInfo);
	if (!quiet) StartupTrace::DispatchResult(L"script", FAILED(hr) ? L"C140" : L"C131", hr, details);
	return hr;
}

void Doc::ShowDescription(bool Show)
{
	CComVariant vtResult;
	CComVariant params;
	V_VT(&params) = VT_BOOL;
	V_BOOL(&params) = Show ? VARIANT_TRUE : VARIANT_FALSE;
	InvokeFunc(L"apiShowDesc", &params, 1, vtResult);
	return;
}

HRESULT Doc::RunScript(LPCOLESTR filePath, bool reportFailure, FbeScripts::BatchScriptInvocation* invocation)
{
    FBE_TRACE_ZONE("Scripts.RunDocumentScript");
    struct LegacyBinaryScope {
        GUID identity;
        explicit LegacyBinaryScope(Doc& doc) : identity(doc.ClipboardIdentity()) {
			++doc.m_binaryLegacyDepth; ++doc.m_binaryLegacyEpoch; doc.m_binaryStore.Invalidate(true);
        }
        ~LegacyBinaryScope() {
            // A reentrant command may replace the owning document.
            if (Doc* doc = Doc::BinaryOwner(identity)) {
                if (doc->m_scriptDescriptionCheckArmed) {
                    CString current;
                    if (!doc->CaptureDescriptionState(current, true) || current != doc->m_scriptSavedDescription)
                        doc->m_body.MarkDescriptionFormChanged();
                    if (doc->m_binaryLegacyDepth == 1) doc->m_scriptDescriptionCheckArmed = false;
                }
                --doc->m_binaryLegacyDepth; doc->m_binaryStore.Invalidate(true);
                if (!doc->m_binaryLegacyDepth) {
                    // A script may construct its own binary DIV/expando.
                    // Transfer such values before returning to idle, including
                    // the exception path, so they never remain DOM-owned.
                    try { doc->ReconcileBinaryStore(); }
                    catch (...) { doc->m_binaryStore.Invalidate(); }
                }
            }
        }
    } binaryScope(*this);
	FbeScripts::ScriptExecutionScope executionContext(filePath, invocation);
	StartupTrace::ScopedOperation operation(StartupTrace::Operation::Script);
	TraceDocumentEvent(L"D300", L"script execution started", CString(filePath));
	CComVariant vtResult;

	// MSHTML loads user commands through a script element. Its page charset
	// cannot reliably identify a legacy ANSI file, especially after an ASCII
	// metadata card. An explicit charset is needed only for non-UTF-8 input.
	CString scriptCharset;
	HANDLE scriptFile = ::CreateFileW(filePath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if(scriptFile != INVALID_HANDLE_VALUE)
	{
		LARGE_INTEGER size = {};
		if(::GetFileSizeEx(scriptFile, &size) && size.QuadPart > 0 && size.QuadPart <= INT_MAX)
		{
			std::vector<char> bytes(static_cast<size_t>(size.QuadPart));
			DWORD read = 0;
			if(::ReadFile(scriptFile, bytes.data(), static_cast<DWORD>(bytes.size()), &read, NULL) && read == bytes.size())
			{
				const bool bom = read >= 2 &&
					((static_cast<BYTE>(bytes[0]) == 0xff && static_cast<BYTE>(bytes[1]) == 0xfe) ||
					 (static_cast<BYTE>(bytes[0]) == 0xfe && static_cast<BYTE>(bytes[1]) == 0xff)) ||
					(read >= 3 && static_cast<BYTE>(bytes[0]) == 0xef &&
					 static_cast<BYTE>(bytes[1]) == 0xbb && static_cast<BYTE>(bytes[2]) == 0xbf);
				if(!bom && !::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(),
					static_cast<int>(read), NULL, 0)) {
					// Legacy script cards use Windows-1251 independently of the host ANSI code page.
					scriptCharset = L"windows-1251";
				}
			}
		}
		::CloseHandle(scriptFile);
	}
	// InvokeN passes arguments in reverse order.
	CComVariant params[5];
	params[4] = filePath;
	params[3] = scriptCharset;
	params[2] = reportFailure;
	params[1] = invocation != nullptr;
	params[0] = invocation && invocation->noninteractive;
	HRESULT result = InvokeFunc(L"apiRunCmd", params, _countof(params), vtResult);
	if (invocation && vtResult.vt == VT_BSTR && vtResult.bstrVal)
		invocation->errorMessage.SetString(vtResult.bstrVal, static_cast<int>((std::min)(::SysStringLen(vtResult.bstrVal), 2048u)));
	if (SUCCEEDED(result) && reportFailure && (vtResult.vt != VT_BOOL || vtResult.boolVal != VARIANT_TRUE))
		result = E_FAIL;
	if (SUCCEEDED(result)) operation.Succeeded();
	TraceDocumentEvent(L"D301", L"script execution completed", CString(filePath));
	return result;
}
VARIANT_BOOL Doc::CheckScript(LPCOLESTR filePath)
{
	CComVariant vtResult;
	CComVariant params(filePath);
	InvokeFunc(L"apiCheckScript", &params, 1, vtResult);

	return vtResult.boolVal;
}

bool Doc::LoadFromHTML(HWND hWndParent,const CString& filename, IStream* rawSource, bool newDocument,
    MSXML2::IXMLDOMDocument2* importedDocument)
{
    FBE_TRACE_ZONE("FB2.LoadIntoMSHTML");
    FBE_BINARY_DIAG_SCOPE(DocumentLoad); FBE_BINARY_DIAG_BEGIN(DomCreation);
    m_binaryStore.Clear();
	TraceDocumentEvent(L"D110", L"book load started", filename);
	HRESULT	hr;
	StartupTrace::AppendTestStartupBreadcrumb("mshtml-create-start");
	StartupTrace::Event(L"webbrowser", L"WB100", L"m_editor.Create begin");
	const CString path = U::GetProgDirFile(L"main.html");
	CRect browserRect(0, 0, 500, 500);
	const HWND browserWindow = m_editor.Create(hWndParent, browserRect, _T("{8856F961-340A-11D0-A96B-00C04FD705A2}"));
	if (!browserWindow)
	{
		StartupTrace::HResult(L"webbrowser", L"WB101", HRESULT_FROM_WIN32(::GetLastError()), L"m_editor.Create returned no HWND");
		return false;
	}
	StartupTrace::AppendTestStartupBreadcrumb("mshtml-create-complete");
	if (!m_editor.Browser())
	{
		StartupTrace::Error(L"webbrowser", L"WB102", L"m_editor.Create did not provide IWebBrowser2");
		return false;
	}
	StartupTrace::Event(L"webbrowser", L"WB110", L"IWebBrowser2 available");
	m_editor.BeginNavigationTrace();
	StartupTrace::AppendTestStartupBreadcrumb("mshtml-navigate-start");
	hr = m_editor.Browser()->Navigate((LPCTSTR)path);
	StartupTrace::HResult(L"webbrowser", L"WB120", hr, L"Navigate main.html");
	if (FAILED(hr))
		return false;
	StartupTrace::AppendTestStartupBreadcrumb("mshtml-navigate-complete");
	const CString faultPoint = GetDiagnosticFaultInjection();
	if (faultPoint == L"navigate-error")
	{
		CComVariant url(path), frame, status(static_cast<LONG>(INET_E_DOWNLOAD_FAILURE));
		VARIANT_BOOL cancel = VARIANT_FALSE;
		StartupTrace::Event(L"fault", L"FI012", L"NavigateError injected before DocumentComplete wait");
		m_editor.OnNavigateError(m_editor.Browser(), &url, &frame, &status, &cancel);
	}
	MSG msg;
	const ULONGLONG navigationStarted = ::GetTickCount64();
	// The first MSHTML initialization under a debugger can exceed one minute.
	// This remains a bounded wait; normal launches leave as soon as DocumentComplete arrives.
	const DWORD documentCompleteTimeoutMs = 120000;
	const DWORD messageWaitSliceMs = 50;
	StartupTrace::Event(L"webbrowser", L"WB130", L"waiting for DocumentComplete");
	StartupTrace::AppendTestStartupBreadcrumb("mshtml-document-complete-wait-start");
	if (faultPoint == L"document-complete-timeout")
	{
		CString readyState(L"(unknown)");
		try { MSHTML::IHTMLDocument2Ptr document = m_editor.Browser()->Document; if (document) readyState = static_cast<const wchar_t*>(_bstr_t(document->readyState)); } catch (const _com_error&) { }
		CString details; details.Format(L"elapsed=0; ready-state=%s; document-present=%d; last-browser-event=%s", (LPCWSTR)readyState, m_editor.HasDoc() ? 1 : 0, (LPCWSTR)m_editor.LastBrowserEvent());
		StartupTrace::Event(L"fault", L"FI013", L"DocumentComplete timeout injected");
		StartupTrace::Warning(L"webbrowser", L"WB133", details);
		return false;
	}
	while (!m_editor.Loaded())
	{
		if (m_editor.NavigationFailed())
		{
			CString details;
			details.Format(L"status=%ld; last-browser-event=%s", m_editor.NavigationStatus(), (LPCWSTR)m_editor.LastBrowserEvent());
			StartupTrace::Warning(L"webbrowser", L"WB134", details);
			return false;
		}
		const ULONGLONG elapsed = ::GetTickCount64() - navigationStarted;
		if (elapsed >= documentCompleteTimeoutMs)
		{
			CString readyState(L"(unknown)");
			try { MSHTML::IHTMLDocument2Ptr document = m_editor.Browser()->Document; if (document) readyState = static_cast<const wchar_t*>(_bstr_t(document->readyState)); } catch (const _com_error&) { }
			CString details; details.Format(L"elapsed=%llu; ready-state=%s; document-present=%d; last-browser-event=%s; url=%s", elapsed, (LPCWSTR)readyState, m_editor.HasDoc() ? 1 : 0, (LPCWSTR)m_editor.LastBrowserEvent(), (LPCWSTR)StartupTrace::RedactPath(m_editor.NavURL()));
			StartupTrace::Warning(L"webbrowser", L"WB133", details);
			return false;
		}
		// Keep the UI/COM queue moving in short slices. A single long MsgWait can
		// delay MSHTML's DocumentComplete callback while a debugger is attached.
		const DWORD remaining = static_cast<DWORD>(documentCompleteTimeoutMs - elapsed);
		const DWORD waitResult = ::MsgWaitForMultipleObjects(0, NULL, FALSE,
			remaining < messageWaitSliceMs ? remaining : messageWaitSliceMs, QS_ALLINPUT);
		if (waitResult == WAIT_TIMEOUT)
			continue;
		if (waitResult == WAIT_FAILED)
		{
			StartupTrace::HResult(L"webbrowser", L"WB131", HRESULT_FROM_WIN32(::GetLastError()), L"MsgWaitForMultipleObjects failed");
			return false;
		}
		while (::PeekMessage(&msg, NULL, 0, 0, PM_REMOVE))
		{
			if (msg.message == WM_QUIT)
			{
				StartupTrace::Warning(L"webbrowser", L"WB132", L"message loop ended before DocumentComplete");
				return false;
			}
			::TranslateMessage(&msg);
			::DispatchMessage(&msg);
		}
	}

	StartupTrace::AppendTestStartupBreadcrumb("mshtml-document-complete");
	StartupTrace::Event(L"webbrowser", L"WB150", L"CreateHelper for pre-init external begin");
	IDispatchPtr preInitHelper = m_editor.CreateHelper();
	if (!preInitHelper)
	{
		StartupTrace::Error(L"webbrowser", L"WB151", L"CreateHelper for pre-init external returned null");
		return false;
	}
	StartupTrace::Event(L"webbrowser", L"WB151", L"CreateHelper for pre-init external result=created");
	StartupTrace::Event(L"webbrowser", L"WB152", L"SetExternalDispatch pre-init begin");
	if (GetDiagnosticFaultInjection() == L"first-set-external")
	{
		hr = E_FAIL;
		StartupTrace::HResult(L"fault", L"FI010", hr, L"first SetExternalDispatch injected failure");
	}
	else
		hr = m_editor.SetExternalDispatch(preInitHelper);
	StartupTrace::HResult(L"webbrowser", L"WB153", hr, L"SetExternalDispatch pre-init result");
	if (FAILED(hr))
		return false;

	if (!m_editor.Init())
	{
		StartupTrace::Error(L"webbrowser", L"WB298", L"CFBEView::Init failed");
		return false;
	}
	StartupTrace::Event(L"webbrowser", L"WB199", L"browser ready");
    FBE_BINARY_DIAG_END(DomCreation);
	TraceHtmlDocumentState(m_editor.Browser()->Document);
	//FastMode();

	CComVariant params[6];
	if (newDocument) {
		params[0] = FbeLoadRuntimeStringByKey(L"fbe.document.new_history", L"1.0 — document created");
		params[1] = CString(FBE_PRODUCT_NAME) + L" " FBE_VERSION_WSTRING;
	}
	V_VT(&params[2]) = VT_BOOL;
	V_BOOL(&params[2]) = VARIANT_TRUE;
	params[4] = _Settings.GetInterfaceLanguageName();
	if (importedDocument)
	{
		params[5] = static_cast<IDispatch*>(importedDocument);
	}
	else if (rawSource)
	{
		// COM arguments are stored in reverse order. The stream and logical
		// filename let apiLoadFB2 read archive bytes without a pseudo-path.
		params[5] = static_cast<IUnknown*>(rawSource);
		params[3] = filename;
	}
	else
	{
		params[5] = filename;
	}
	CComVariant res;

	const bool diagnosticsActive = StartupTrace::Enabled();
	bool diagnosticBridgeUnavailable = false;
	if (diagnosticsActive)
	{
	wchar_t verboseValue[8] = {};
	const DWORD verboseLength = ::GetEnvironmentVariable(L"FBE_NEXT_TRACE_VERBOSE", verboseValue, _countof(verboseValue));
	const bool verboseTrace = verboseLength && verboseLength < _countof(verboseValue) && !(verboseLength == 1 && verboseValue[0] == L'0');
	CComVariant diagnosticTraceOptions[2];
	V_VT(&diagnosticTraceOptions[1]) = VT_BOOL;
	V_BOOL(&diagnosticTraceOptions[1]) = StartupTrace::Enabled() ? VARIANT_TRUE : VARIANT_FALSE;
	V_VT(&diagnosticTraceOptions[0]) = VT_BOOL;
	V_BOOL(&diagnosticTraceOptions[0]) = verboseTrace ? VARIANT_TRUE : VARIANT_FALSE;
	CComVariant diagnosticResult;
	hr = GetDiagnosticFaultInjection() == L"optional-diagnostic-api-missing" ? DISP_E_UNKNOWNNAME : InvokeFunc(L"apiSetDiagnosticTraceOptions", diagnosticTraceOptions, 2, diagnosticResult, true);
	if (FAILED(hr))
	{
		CComVariant diagnosticTrace;
		V_VT(&diagnosticTrace) = VT_BOOL;
		V_BOOL(&diagnosticTrace) = StartupTrace::Enabled() ? VARIANT_TRUE : VARIANT_FALSE;
		hr = GetDiagnosticFaultInjection() == L"optional-diagnostic-api-missing" ? DISP_E_UNKNOWNNAME : InvokeFunc(L"apiSetDiagnosticTraceEnabled", &diagnosticTrace, 1, diagnosticResult, true);
	}
		if (FAILED(hr))
	{
		// The diagnostic API was introduced after the original runtime. Its
		// absence (including DISP_E_UNKNOWNNAME) must never prevent a book from
		// opening with an older main.js.
		TraceOptionalDiagnosticWarning(L"J011", hr, L"apiSetDiagnosticTraceEnabled");
	}
		else
		{
			StartupTrace::HResult(L"script", L"J010", hr, L"apiSetDiagnosticTraceEnabled");
			CComVariant bridgeState;
			const HRESULT bridgeResult = InvokeFunc(L"apiGetDiagnosticTraceBridgeState", NULL, 0, bridgeState, true);
			if (SUCCEEDED(bridgeResult) && V_VT(&bridgeState) == VT_I4)
			{
				const long state = V_I4(&bridgeState);
				diagnosticBridgeUnavailable = state == -1;
				StartupTrace::Event(L"script", L"J012", state == 1 ? L"diagnostic trace bridge=available" :
					state == -1 ? L"diagnostic trace bridge=unavailable" : L"diagnostic trace bridge=unknown");
			}
			else
			{
				TraceOptionalDiagnosticWarning(L"J013", bridgeResult, L"apiGetDiagnosticTraceBridgeState");
			}
		}


	}
	ApplyDiagnosticFaultInjection(m_editor.Browser()->Document);
	ApplyConfChanges();
	CComVariant descriptionLayout(_Settings.GetDescriptionLayout());
	CComVariant descriptionResult;
	InvokeFunc(L"apiSetDescriptionLayout", &descriptionLayout, 1, descriptionResult, true);
	StartupTrace::Event(L"document", L"J100", L"apiLoadFB2 begin");
	StartupTrace::AppendTestStartupBreadcrumb("document-script-load-start");
	FBE_BINARY_DIAG_BEGIN(ScriptLoad);
	if (importedDocument) {
		hr = InvokeFunc(L"apiLoadImportedFB2", params + 4, 2, res);
	} else {
		const unsigned firstArgument = newDocument ? 0 : 1;
		hr = InvokeFunc(L"apiLoadFB2", params + firstArgument, _countof(params) - firstArgument, res);
	}
	constexpr wchar_t pendingLoadPrefix[] = L"\x01" L"FBE pending";
	constexpr size_t pendingLoadPrefixLength = _countof(pendingLoadPrefix) - 1;
	if (SUCCEEDED(hr) && res.vt == VT_BSTR && res.bstrVal &&
		::SysStringLen(res.bstrVal) == pendingLoadPrefixLength + 1 &&
		wmemcmp(res.bstrVal, pendingLoadPrefix, pendingLoadPrefixLength) == 0)
	{
		// Restore spaces with no JScript invocation on the stack. Resume the
		// script even on failure so it restores the original style sheet.
		HRESULT restoreResult = E_FAIL;
		try {
			MSHTML::IHTMLDocument3Ptr htmlDocument(m_editor.Document());
			MSHTML::IHTMLElementPtr body;
			if (htmlDocument) body = htmlDocument->getElementById(L"fbw_body");
			restoreResult = body ? FbeVisualDom::RestoreBodySpaces(body, res.bstrVal[pendingLoadPrefixLength]) : E_NOINTERFACE;
		}
		catch (const _com_error& error) { restoreResult = error.Error(); }
		catch (const CAtlException& error) { restoreResult = error.m_hr; }
		catch (const std::bad_alloc&) { restoreResult = E_OUTOFMEMORY; }
		StartupTrace::HResult(L"document", L"J592", restoreResult, L"restore body spaces completed");
		res.Clear();
		CComVariant status(static_cast<LONG>(restoreResult));
		hr = InvokeFunc(L"apiContinueLoadFB2", &status, 1, res);
	}
	FBE_BINARY_DIAG_END(ScriptLoad);
	StartupTrace::HResult(L"document", L"J200", hr, L"apiLoadFB2");
	if (FAILED(hr))
	{
		StartupTrace::AppendTestStartupBreadcrumb("document-script-load-failed");
		if (diagnosticsActive)
		{
		// Preserve the original apiLoadFB2 HRESULT. This extra query is diagnostic only.
		CComVariant lastStage;
		const HRESULT stageResult = InvokeFunc(L"apiGetDiagnosticFailureStage", NULL, 0, lastStage, true);
		if (SUCCEEDED(stageResult) && V_VT(&lastStage) == VT_BSTR)
			TraceScriptStageSnapshot(L"D115", L"failure-stage", V_BSTR(&lastStage));
		else
			TraceOptionalDiagnosticWarning(L"J115", stageResult, L"apiGetDiagnosticFailureStage");

		}
		TraceDocumentEvent(L"D111", L"book load JavaScript failure", filename);
		return false;
	}
	//m_editor.Normalize(m_editor.Document()->body);
	bool loaded = false;
	if(res.vt == VT_BOOL)
	{
		m_encoding = _Settings.GetDefaultEncoding();
		loaded = res.boolVal != VARIANT_FALSE;
	}
	else if(res.vt == VT_BSTR)
	{
		m_encoding = res.bstrVal;
		loaded = true;
	}
	else if(res.vt == VT_EMPTY)
	{
		// VT_EMPTY допустим только после успешного Invoke, что уже проверено выше.
		m_encoding = _Settings.GetDefaultEncoding();
		loaded = true;
	}

	if (!loaded)
	{
		StartupTrace::AppendTestStartupBreadcrumb("document-script-load-failed");
		if (diagnosticsActive)
		{
			CComVariant operationStage;
			const HRESULT stageResult = InvokeFunc(L"apiGetDiagnosticOperationStage", NULL, 0, operationStage, true);
			if (SUCCEEDED(stageResult) && V_VT(&operationStage) == VT_BSTR)
				TraceScriptStageSnapshot(L"D116", L"operation-stage", V_BSTR(&operationStage));
			else
				TraceOptionalDiagnosticWarning(L"J117", stageResult, L"apiGetDiagnosticOperationStage");
		}
		TraceDocumentEvent(L"D112", L"book load returned false", filename);
		return false;
	}

	// apiLoadFB2 builds the BODY DOM. Reapply runtime-only presentation sheets
	// afterwards; none of them becomes part of the FB2 model.
	ApplyRuntimeBodyColors(m_editor.Document());
	ApplyRuntimeTableTheme(m_editor.Document());
	ApplyRuntimeScrollbarTheme(m_editor.Document());

	if (diagnosticsActive)
	{
	CComVariant postLoadBridgeState;
		const HRESULT postLoadBridgeResult = InvokeFunc(L"apiGetDiagnosticTraceBridgeState", NULL, 0, postLoadBridgeState, true);
		if (SUCCEEDED(postLoadBridgeResult) && V_VT(&postLoadBridgeState) == VT_I4)
			diagnosticBridgeUnavailable = diagnosticBridgeUnavailable || V_I4(&postLoadBridgeState) == -1;
		if (diagnosticBridgeUnavailable)
		{
			CComVariant lastStage;
			const HRESULT stageResult = InvokeFunc(L"apiGetDiagnosticOperationStage", NULL, 0, lastStage);
			if (SUCCEEDED(stageResult) && V_VT(&lastStage) == VT_BSTR)
				TraceScriptStageSnapshot(L"D117", L"operation-stage", V_BSTR(&lastStage));
			else
				TraceOptionalDiagnosticWarning(L"J119", stageResult, L"apiGetDiagnosticOperationStage");
		}


	}

	// MSHTML can record initial Body population as a text edit. The new
	// browser belongs to this document and has received no user edits yet.
	const CComQIPtr<IServiceProvider> undoServices(m_editor.Document().GetInterfacePtr());
	CComPtr<IOleUndoManager> undoManager;
	if (undoServices && SUCCEEDED(undoServices->QueryService(SID_SOleUndoManager, IID_PPV_ARGS(&undoManager)))) {
		const HRESULT discardResult = undoManager->DiscardFrom(nullptr);
		if (FAILED(discardResult))
			StartupTrace::HResult(L"document", L"D118", discardResult, L"Discard initial MSHTML undo units");
	}

	// Отмечаем документ неизменённым только после подтверждённой загрузки JavaScript.
	MarkSavePoint();
	StartupTrace::AppendTestStartupBreadcrumb("document-script-load-complete");
	TraceDocumentEvent(L"D113", L"book load completed", filename);
	return true;
}

bool Doc::Load(HWND hWndParent,const CString& filename) {

 try {
 //   AU::CPersistentWaitCursor wc;

    // load document into DOM
    /*MSXML2::IXMLDOMDocument2Ptr	dom(U::CreateDocument(true));
    if (!U::LoadXml(dom,filename))
      return false;

    if (!LoadFromDOM(hWndParent,dom))
      return false;*/

	CWaitCursor hourglass;
	if(!LoadFromHTML(hWndParent, filename))
	{
		return false;
	}

    m_filename = filename;
    m_namevalid = true;
    m_file_type = DetectFictionBookFileType(filename);
  }
  catch (_com_error& e) {
	EXCEPINFO exceptionInfo = {};
	StartupTrace::ComException(L"document", L"D114", e.Error(), &exceptionInfo, e.ErrorInfo(), L"book load COM failure");
    U::ReportError(e);
    return false;
  }

  return true;
}

bool Doc::Load(HWND hWndParent, const CString& storagePath, const CString& logicalName,
    const std::vector<unsigned char>& rawBytes)
{
    if (rawBytes.empty()) return false;
    IStreamPtr stream;
    HGLOBAL memory = ::GlobalAlloc(GMEM_MOVEABLE, rawBytes.size());
    if (memory == NULL) return false;
    HRESULT hr = ::CreateStreamOnHGlobal(memory, TRUE, &stream);
    if (FAILED(hr)) { ::GlobalFree(memory); return false; }
    ULONG written = 0;
    hr = stream->Write(&rawBytes[0], static_cast<ULONG>(rawBytes.size()), &written);
    LARGE_INTEGER beginning = {};
    if (FAILED(hr) || written != rawBytes.size() || FAILED(stream->Seek(beginning, STREAM_SEEK_SET, NULL))) return false;
    try
    {
        if (!LoadFromHTML(hWndParent, logicalName, stream)) return false;
        m_filename = storagePath;
        m_namevalid = true;
        m_file_type = DetectFictionBookFileType(logicalName);
        return true;
    }
    catch (_com_error& e) { U::ReportError(e); return false; }
}

bool Doc::LoadImported(HWND hWndParent, const MSXML2::IXMLDOMDocument2Ptr& document)
{
    if (!LoadFromHTML(hWndParent, CString(), nullptr, false, document)) return false;
    // Keep the historical Save As encoding for imports when KeepEncoding is set.
    // The plug-in DOM has no on-disk input encoding.
    m_encoding = L"windows-1251";
    return true;
}

#include "document/NewDocumentMetadata.inl"

bool Doc::CreateBlank(HWND hWndParent)
{
    try {
        auto stream = NewDocumentMetadata::EmbeddedBook();
        bool fallback = false;
        if(_Settings.UseNewDocumentMetadata()) {
            const auto personalized = NewDocumentMetadata::FromSnapshot(stream, _Settings.NewDocumentMetadataSnapshot());
            if(personalized) stream = personalized;
            else {
                fallback = true;
                CheckError(stream->Seek(LARGE_INTEGER{}, STREAM_SEEK_SET, nullptr));
            }
        }
        TraceDocumentEvent(L"D120", L"blank book creation from resource", CString());
        if (!LoadFromHTML(hWndParent, CString(), stream, true) || !m_editor.HasDoc() ||
            !m_editor.Document()->body ||
            !MSHTML::IHTMLDocument3Ptr(m_editor.Document())->getElementById(L"fbw_body")) {
            StartupTrace::Error(L"document", L"D201", L"blank book was not loaded");
            return false;
        }
        if(fallback) {
            StartupTrace::Event(L"document", L"D204", L"new document metadata fallback");
            const CString status = FbeLoadRuntimeStringByKey(L"fbe.settings.new_metadata.fallback",
                L"The metadata template could not be used. The built-in defaults were used.");
            ::SendMessage(m_frame, AU::WM_SETSTATUSTEXT, 0, reinterpret_cast<LPARAM>(status.GetString()));
        }
        return true;
    } catch (_com_error& e) {
        EXCEPINFO exceptionInfo = {};
        StartupTrace::ComException(L"document", L"D202", e.Error(), &exceptionInfo, e.ErrorInfo(), L"blank book creation failed");
        U::ReportError(e);
        return false;
    }
}

void Doc::PositionNewCaret()
try {
    const MSHTML::IHTMLDocument2Ptr document(m_editor.Document());
    if (!document) return;
    const MSHTML::IHTMLElementPtr root(MSHTML::IHTMLDocument3Ptr(document)->getElementById(L"fbw_body"));
    if (!root) return;
    const MSHTML::IHTMLElementCollectionPtr children(root->children);
    for (long i = 0; children && i < children->length; ++i) {
        const MSHTML::IHTMLElementPtr section(children->item(_variant_t(i), _variant_t()));
        if (!section || U::scmp(section->className, L"body") != 0) continue;
        const auto paragraphs = MSHTML::IHTMLElement2Ptr(section)->getElementsByTagName(L"P");
        if (paragraphs && paragraphs->length) {
            const MSHTML::IHTMLElementPtr first(paragraphs->item(_variant_t(0L), _variant_t()));
            if (first) m_body.GoTo(first, false);
        }
        return;
    }
} catch (const _com_error& error) {
    StartupTrace::HResult(L"document", L"D203", error.Error(), L"new book caret placement failed");
}

// Reuse the indentation BSTR at each depth for this document only. MSXML
// still creates a distinct text node for every insertion.
class XmlIndentation
{
public:
	void Append(MSXML2::IXMLDOMNode* node, MSXML2::IXMLDOMDocument2* xml, int depth)
	{
		const size_t index = static_cast<size_t>(depth);
		_bstr_t indentation;
		if (index <= 256)
		{
			while (m_values.size() <= index)
				m_values.push_back(MakeValue(static_cast<int>(m_values.size())));
			indentation = m_values[index];
		}
		else
			indentation = MakeValue(depth);
		MSXML2::IXMLDOMTextPtr text;
		if (SUCCEEDED(xml->raw_createTextNode(indentation, &text)))
			node->raw_appendChild(text, NULL);
	}
private:
	static _bstr_t MakeValue(int depth)
	{
		CStringW indent(L"\r\n");
		indent.Append(CStringW(L' ', depth));
		return _bstr_t(static_cast<const wchar_t*>(indent));
	}
	std::vector<_bstr_t> m_values;
};

// MSXML formats a bin.base64 nodeTypedValue with line breaks. GetBinaries has
// already converted the editor value to bytes, so remove only that formatting:
// do not run a second MSXML base64 decode/encode pass for every binary.
static void CompactBinaryTextContent(MSXML2::IXMLDOMDocument2Ptr document)
{
	MSXML2::IXMLDOMNodeListPtr binaries = document->selectNodes(
		_bstr_t(L"/fb:FictionBook/fb:binary"));
	if (binaries == NULL)
		return;

	const long binaryCount = binaries->length;
	for (long index = 0; index < binaryCount; ++index)
	{
		MSXML2::IXMLDOMNodePtr binary = binaries->item[index];
		if (binary == NULL)
			continue;

		_bstr_t encoded(binary->Gettext());
		const int length = static_cast<int>(encoded.length());
		if (length == 0)
			continue;

		// Compact one CString in place. The old path first copied encoded to a
		// source CString and then allocated another complete compact CString.
		CString compact((const wchar_t*)encoded);
		wchar_t* buffer = compact.GetBuffer();
		int output = 0;
		for (int input = 0; input < length; ++input)
		{
			const wchar_t value = buffer[input];
			if (value != L' ' && value != L'\t' && value != L'\r' && value != L'\n')
				buffer[output++] = value;
		}
		compact.ReleaseBuffer(output);
		if (output == length)
			continue;

		MSXML2::IXMLDOMNodePtr child = binary->firstChild;
		while (child != NULL)
		{
			binary->removeChild(child);
			child = binary->firstChild;
		}
		binary->appendChild(document->createTextNode(
			_bstr_t((const wchar_t*)compact)));
	}
}

// set an attribute on the element
static void   SetAttr(MSXML2::IXMLDOMElement *xe,const wchar_t *name,
		      const wchar_t *ns,const _bstr_t& val,
		      MSXML2::IXMLDOMDocument2 *doc)
{
  MSXML2::IXMLDOMAttributePtr  attr(doc->createNode(2L,name,ns));
  attr->appendChild(doc->createTextNode(val));
  xe->setAttributeNode(attr);
}

// setup an ID for the element
static void   SetID(MSHTML::IHTMLElement *he,MSXML2::IXMLDOMElement *xe,
		    MSXML2::IXMLDOMDocument2 *doc) {
  _bstr_t     id(he->id);
  if (id.length()>0)
    SetAttr(xe,L"id",FBNS,id,doc);
}

// copy text
static MSXML2::IXMLDOMTextPtr MkText(MSHTML::IHTMLDOMNode *hn,MSXML2::IXMLDOMDocument2 *xml)
{
  VARIANT   vt;
  VariantInit(&vt);
  CheckError(hn->get_nodeValue(&vt));
  if (V_VT(&vt)!=VT_BSTR) {
    VariantClear(&vt);
    return xml->createTextNode(_bstr_t());
  }
  MSXML2::IXMLDOMText	    *txt;
  HRESULT   hr=xml->raw_createTextNode(V_BSTR(&vt),&txt);
  VariantClear(&vt);
  CheckError(hr);
  return MSXML2::IXMLDOMTextPtr(txt,FALSE);
}

// set an href attribute
static void SetHref(MSXML2::IXMLDOMElementPtr xe,MSXML2::IXMLDOMDocument2 *xml,
		    const _bstr_t& href)
{
  SetAttr(xe,L"l:href",XLINKNS,href,xml);
}

static void SetTitle(MSXML2::IXMLDOMElementPtr xe,MSXML2::IXMLDOMDocument2 *xml,
		    const _bstr_t& title)
{
	if(!title)
	{
		return;
	}
	SetAttr(xe,L"title",FB::FBNS,title,xml);
}

static void SetLinkType(MSHTML::IHTMLElement* element, MSXML2::IXMLDOMElement* output, MSXML2::IXMLDOMDocument2* xml)
{
  const _bstr_t type(AU::GetAttrB(element, L"data-fbe-xlink-type"));
  if (type.length()) SetAttr(output, L"l:type", XLINKNS, type, xml);
}

static void SetImageAlt(MSHTML::IHTMLElement* element, MSXML2::IXMLDOMElement* output, MSXML2::IXMLDOMDocument2* xml)
{
  const _variant_t alt(element->getAttribute(L"data-fbe-fb2-alt", 2));
  if (alt.vt == VT_BSTR) SetAttr(output, L"alt", FBNS, _bstr_t(alt.bstrVal), xml);
}

static MSXML2::IXMLDOMNodePtr SerializeBodyComment(MSHTML::IHTMLDOMNode* node,
    MSXML2::IXMLDOMDocument2* document, long nodeType, const _bstr_t& nodeName)
{
  if (nodeType == NODE_COMMENT)
    return document->createComment(_bstr_t(node->nodeValue));
  if (U::scmp(nodeName, L"!") != 0)
    return {};
  // Legacy MSHTML document modes expose comments as elements named "!".
  const MSHTML::IHTMLCommentElementPtr comment(node);
  if (!comment) return {};
  CString text(static_cast<const wchar_t*>(_bstr_t(comment->text)));
  if (text.Left(4) == L"<!--" && text.Right(3) == L"-->")
    text = text.Mid(4, text.GetLength() - 7);
  return document->createComment(static_cast<const wchar_t*>(text));
}

static bool IsExplicitNbspSpan(MSHTML::IHTMLDOMNodePtr node)
{
  return node && node->nodeType == NODE_ELEMENT && U::scmp(node->nodeName, L"SPAN") == 0 &&
      U::scmp(AU::GetAttrB(MSHTML::IHTMLElementPtr(node), L"data-fbe-fb2-nbsp"), L"1") == 0;
}

// handle inline formatting
static MSXML2::IXMLDOMNodePtr	  ProcessInline(MSHTML::IHTMLDOMNode *inl,
						MSXML2::IXMLDOMDocument2 *doc)
{
  if (IsExplicitNbspSpan(inl)) {
    // The marker follows the text inside MSHTML. Serialize its contents
    // directly, including any inline formatting added by the user.
    MSXML2::IXMLDOMNodePtr fragment(doc->createDocumentFragment());
    for (MSHTML::IHTMLDOMNodePtr child(inl->firstChild); child; child = child->nextSibling) {
      const long type = child->nodeType;
      if (type == NODE_TEXT) fragment->appendChild(MkText(child, doc));
      else if (const auto comment = SerializeBodyComment(child, doc, type, _bstr_t(child->nodeName)))
        fragment->appendChild(comment);
      else if (type == NODE_ELEMENT) fragment->appendChild(ProcessInline(child, doc));
    }
    return fragment;
  }
  //      Source
  _bstr_t		      name(inl->nodeName);
  MSHTML::IHTMLElementPtr     einl(inl);
  _bstr_t		      cls(einl->className);

  _bstr_t                     realClassName;
  const wchar_t		      *xname=NULL;
  bool			      fA=false;
  bool			      fStyle=false;
  bool				  fUnk = false;
  bool				  fImg = false;

  // Modification by Pilgrim
  if (U::scmp(name,L"STRONG")==0)
    xname=L"strong";
  else if (U::scmp(name,L"EM")==0)
    xname=L"emphasis";
  else if (U::scmp(name,L"STRIKE")==0)
	  xname=L"strikethrough";
  else if (U::scmp(name,L"SUB")==0)
	  xname=L"sub";
  else if (U::scmp(name,L"SUP")==0)
	  xname=L"sup";
  else if (U::scmp(name,L"A")==0) {
      xname=L"a"; fA=true;
  } else if (U::scmp(name,L"SPAN")==0)
   {
	  if(U::scmp(cls,L"unknown_element")==0)
	  {
		  realClassName = einl->getAttribute(L"source_class", 2);
		  xname = realClassName;
		  fUnk = true;
	  }
	  else if (U::scmp(cls,L"image")==0)
	  {
		  fImg=true;
		  xname=L"image";
	  }
      else if (U::scmp(cls,L"code")==0)
		xname=L"code";
	  else
	  {
           xname=L"style"; fStyle=true;
	  }
  }

  if (!xname || !*xname) CheckError(E_INVALIDARG);
  MSXML2::IXMLDOMElementPtr   xinl(doc->createNode(1L,xname,FBNS));

  if (fImg) {
    SetHref(xinl,doc,AU::GetAttrB(einl,L"href"));
    SetLinkType(einl,xinl,doc);
    SetImageAlt(einl,xinl,doc);
  }

  if (fA) {
    const _bstr_t rawHref(AU::GetAttrB(einl,L"href"));
    CString href(static_cast<const wchar_t*>(rawHref));
    // MSHTML expands a local fragment on an anchor to file:///.../main.html#id.
    // Save normalizes it in FixupLinks, but an analysis snapshot must not edit
    // the visual DOM. Normalize only the serialized value here as well.
    if (href.Left(7).CompareNoCase(L"file://") == 0) {
      const int fragment = href.Find(L'#');
      if (fragment >= 0) href = href.Mid(fragment);
    }
    SetHref(xinl,doc,_bstr_t(href));
    if (cls.length())
      SetAttr(xinl,L"type",FBNS,cls,doc);
    SetLinkType(einl,xinl,doc);
  }
  if (fStyle)
    SetAttr(xinl,L"name",FBNS,cls,doc);

  if (!fA && !fImg && !fUnk) {
    const _bstr_t language(AU::GetAttrB(einl,L"xml:lang"));
    if (language.length()) SetAttr(xinl,L"xml:lang",L"http://www.w3.org/XML/1998/namespace",language,doc);
  }

  if (fUnk)
  {
	  MSHTML::IHTMLAttributeCollectionPtr col = inl->attributes;
	for(int i = 0; i < col->length; ++i)
	{
		VARIANT index;
		V_VT(&index) = VT_INT;
		index.intVal = i;
		_bstr_t attr_name = MSHTML::IHTMLDOMAttributePtr(col->item(&index))->nodeName;
		_bstr_t attr_value;
		wchar_t* real_attr_name = 0;
		const wchar_t* prefix = L"unknown_attribute_";
		if(wcsncmp(attr_name, prefix, wcslen(prefix)))
		{
			continue;
		}
		else
		{
			real_attr_name = (wchar_t*)attr_name + wcslen(prefix);
			attr_value = MSHTML::IHTMLDOMAttributePtr(col->item(&index))->nodeValue;
		}
		MSXML2::IXMLDOMAttributePtr  attr(doc->createNode(2L,real_attr_name,FBNS));
		attr->appendChild(doc->createTextNode(attr_value));
		xinl->setAttributeNode(attr);
	}
  }

  MSHTML::IHTMLDOMNodePtr     cn(inl->firstChild);

  // Modification by Pilgrim
  while ((bool)cn) {
    const long nodeType = cn->nodeType;
    if (nodeType == NODE_TEXT)
      xinl->appendChild(MkText(cn,doc));
    else if (const auto comment = SerializeBodyComment(cn, doc, nodeType, nodeType == NODE_COMMENT ? _bstr_t() : _bstr_t(cn->nodeName)))
      xinl->appendChild(comment);
    else if (nodeType == NODE_ELEMENT && !fImg)
      xinl->appendChild(ProcessInline(cn,doc));
    cn=cn->nextSibling;
  }

  return xinl;
}

// handle a paragraph element with subelements
static MSXML2::IXMLDOMNodePtr	  ProcessP(MSHTML::IHTMLElement *p,
					   MSXML2::IXMLDOMDocument2 *doc,
					   const wchar_t *baseName, bool forceEmptyLine = false)
{
  _bstr_t cls(p->className);
  const bool date = U::scmp(cls,L"text-author")==0 && U::scmp(AU::GetAttrB(p, L"data-fbe-fb2-date"), L"1")==0;
  if (date)
    baseName=L"date";
  else if (U::scmp(cls,L"text-author")==0)
    baseName=L"text-author";
  else if (U::scmp(cls,L"subtitle")==0)
    baseName=L"subtitle";
  // Modification by Pilgrim
  else if (U::scmp(cls,L"th")==0)
	baseName=L"th";
  else if (U::scmp(cls,L"td")==0)
	baseName=L"td";

  MSHTML::IHTMLDOMNodePtr hp(p);
  MSHTML::IHTMLDOMNodePtr first(hp->firstChild);
  const _bstr_t language(AU::GetAttrB(p,L"xml:lang"));
  const _bstr_t id(p->id);

  // check if it is an empty-line
  // An empty paragraph can be the target of an FB2 link. Converting it to
  // empty-line (which has no id in the schema) or dropping it loses that
  // target on Save/Reopen, so keep it as a paragraph when it has an id.
  if(!date && !language.length() && U::scmp(cls, L"td") && U::scmp(cls, L"th") && !id.length())
  {
	bool empty = true;
	bool foundWhitespace = false;
	for (auto child = first; child; child = child->nextSibling) {
		if (IsExplicitNbspSpan(child) && !child->firstChild) continue;
		if (!foundWhitespace && child->nodeType == NODE_TEXT && U::is_whitespace(_bstr_t(child->nodeValue))) {
			foundWhitespace = true;
			continue;
		}
		empty = false;
		break;
	}
	if (empty)
	{
		MSHTML::IHTMLElementPtr pParent = MSHTML::IHTMLElementPtr(p)->parentElement;
		if (forceEmptyLine || MSHTML::IHTMLElement3Ptr(p)->inflateBlock == VARIANT_TRUE ||
			U::scmp(AU::GetAttrB(p, L"data-fbe-fb2-empty-line"), L"1") == 0)
		{
			if(pParent && U::scmp(pParent->className, L"stanza") == 0)
			{
				MSXML2::IXMLDOMNodePtr vNode = doc->createNode(NODE_ELEMENT, L"v", FBNS);
				vNode->appendChild(doc->createTextNode(L" "));
				return vNode;
			}
			else
				return doc->createNode(1L, L"empty-line", FBNS);
		}
		return MSXML2::IXMLDOMNodePtr();
	}
  }

  MSXML2::IXMLDOMElementPtr xp(doc->createNode(1L,baseName,FBNS));

  if (id.length()) SetAttr(xp,L"id",FBNS,id,doc);
  if (language.length()) SetAttr(xp,L"xml:lang",L"http://www.w3.org/XML/1998/namespace",language,doc);
  if (date) {
    const _bstr_t value(AU::GetAttrB(p,L"data-fbe-fb2-date-value"));
    if (value.length()) SetAttr(xp,L"value",FBNS,value,doc);
  }

  _bstr_t	style(AU::GetAttrB(p,L"fbstyle"));
  if (style.length()>0)
    SetAttr(xp,L"style",FBNS,style,doc);

  // Modification by Pilgrim
  _bstr_t	colspan(AU::GetAttrB(p,L"fbcolspan"));
  if (colspan.length()>0)
	  SetAttr(xp,L"colspan",FBNS,colspan,doc);

  _bstr_t	rowspan(AU::GetAttrB(p,L"fbrowspan"));
  if (rowspan.length()>0)
	  SetAttr(xp,L"rowspan",FBNS,rowspan,doc);

  _bstr_t	align(AU::GetAttrB(p,L"fbalign"));
  if (align.length()>0)
	  SetAttr(xp,L"align",FBNS,align,doc);

  _bstr_t	valign(AU::GetAttrB(p,L"fbvalign"));
  if (valign.length()>0)
	  SetAttr(xp,L"valign",FBNS,valign,doc);

  hp=first;

  // Modification by Pilgrim
  while ((bool)hp) {
    const long nodeType = hp->nodeType;
    if (nodeType == NODE_TEXT)
      xp->appendChild(MkText(hp,doc));
    else if (const auto comment = SerializeBodyComment(hp, doc, nodeType, nodeType == NODE_COMMENT ? _bstr_t() : _bstr_t(hp->nodeName)))
      xp->appendChild(comment);
    else if (nodeType == NODE_ELEMENT)
      xp->appendChild(ProcessInline(hp,doc));
    hp=hp->nextSibling;
  }

  _bstr_t selected	(AU::GetAttrB(p,L"fbe_selected"));
  if (selected.length()>0)
	  SetAttr(xp,L"selected",FBNS,selected,doc);

  return xp;
}

// handle a div element with subelements
static MSXML2::IXMLDOMNodePtr	  ProcessDiv(MSHTML::IHTMLElement *div,
					     MSXML2::IXMLDOMDocument2 *doc,
					     int indent, XmlIndentation& indentation, bool readOnly = false)
{
  _bstr_t		    cls(div->className);

  MSXML2::IXMLDOMElementPtr xdiv(doc->createNode(1L,cls,FBNS));

  if (U::scmp(cls,L"image")==0) {
    SetID(div,xdiv,doc);
    SetHref(xdiv,doc,AU::GetAttrB(div,L"href"));
    SetLinkType(div,xdiv,doc);
    SetImageAlt(div,xdiv,doc);
	SetTitle(xdiv,doc,AU::GetAttrB(div,L"title"));
    return xdiv;
  }

  SetID(div,xdiv,doc);

  // Preserve language inherited by structural containers when round-tripping
  // through the visual editor.  Epigraph does not permit xml:lang in FB2 XSD.
  if (U::scmp(cls,L"body")==0 || U::scmp(cls,L"section")==0 || U::scmp(cls,L"poem")==0 ||
      U::scmp(cls,L"stanza")==0 || U::scmp(cls,L"cite")==0 ||
      U::scmp(cls,L"annotation")==0 || U::scmp(cls,L"history")==0 || U::scmp(cls,L"title")==0 ||
      U::scmp(cls,L"td")==0 || U::scmp(cls,L"th")==0) {
    _bstr_t language(AU::GetAttrB(div,L"xml:lang"));
    if (language.length()>0)
      SetAttr(xdiv,L"xml:lang",L"http://www.w3.org/XML/1998/namespace",language,doc);
  }

  // Modification by Pilgrim
  if (U::scmp(cls,L"table")==0) {
	  _bstr_t	style(AU::GetAttrB(div,L"fbstyle"));
	  if (style.length()>0){
		  SetAttr(xdiv,L"style",FBNS,style,doc);
	  }
  }
  if (U::scmp(cls,L"tr")==0) {
	 _bstr_t	align(AU::GetAttrB(div,L"fbalign"));
	 if (align.length()>0){
		SetAttr(xdiv,L"align",FBNS,align,doc);
	 }
  }

  MSHTML::IHTMLDOMNodePtr   ndiv(div);
  MSHTML::IHTMLDOMNodePtr   fc(ndiv->firstChild);

  const wchar_t *bn=U::scmp(cls,L"stanza")==0 ? L"v" : L"p";

  while ((bool)fc) {
    const long nodeType = fc->nodeType;
    const _bstr_t name(nodeType == NODE_COMMENT ? _bstr_t() : _bstr_t(fc->nodeName));
    if (const auto comment = SerializeBodyComment(fc, doc, nodeType, name)) {
      indentation.Append(xdiv,doc,indent+1);
      xdiv->appendChild(comment);
      fc=fc->nextSibling;
      continue;
    }
    if (nodeType != NODE_ELEMENT) {
      fc=fc->nextSibling;
      continue;
    }
    MSHTML::IHTMLElementPtr efc(fc);
	// Process empty lines without rewriting an already inflated block. MSHTML
	// can advance its markup version even when the assigned value is unchanged.
    if (!readOnly) {
      MSHTML::IHTMLElement3Ptr block(efc);
      VARIANT_BOOL inflated = VARIANT_FALSE;
      if (FAILED(block->get_inflateBlock(&inflated)) || inflated != VARIANT_TRUE)
        block->inflateBlock = VARIANT_TRUE;
    }

    // Tables are deliberately represented by native HTML elements in the
    // visual editor.  Accept both the legacy DIV/P form and TABLE/TR/TD/TH
    // so old documents and newly edited tables round-trip to the same FB2.
	if (U::scmp(name,L"TBODY")==0) {
		// MSHTML inserts TBODY into every native TABLE.  TBODY is not an
		// FB2 element, so serialize its rows directly into the table.
		MSHTML::IHTMLDOMNodePtr tbody(fc);
		for (MSHTML::IHTMLDOMNodePtr rowNode(tbody->firstChild); rowNode; rowNode = rowNode->nextSibling) {
			const long rowType = rowNode->nodeType;
			const _bstr_t rowName(rowType == NODE_COMMENT ? _bstr_t() : _bstr_t(rowNode->nodeName));
			if (const auto comment = SerializeBodyComment(rowNode, doc, rowType, rowName)) {
				indentation.Append(xdiv, doc, indent + 1);
				xdiv->appendChild(comment);
				continue;
			}
			if (rowType != NODE_ELEMENT || U::scmp(rowName, L"TR") != 0) continue;
			MSHTML::IHTMLElementPtr row(rowNode);
			indentation.Append(xdiv, doc, indent + 1);
			xdiv->appendChild(ProcessDiv(row, doc, indent + 1, indentation, readOnly));
		}
	} else if (U::scmp(name,L"DIV")==0 || U::scmp(name,L"TABLE")==0 || U::scmp(name,L"TR")==0) {
      indentation.Append(xdiv,doc,indent+1);
	  MSXML2::IXMLDOMNodePtr nnp = ProcessDiv(efc,doc,indent+1,indentation,readOnly);
      xdiv->appendChild(nnp);
    } else if (U::scmp(name,L"P")==0 || U::scmp(name,L"TD")==0 || U::scmp(name,L"TH")==0) {
		MSXML2::IXMLDOMNodePtr  np;
		np = ProcessP(efc,doc,bn,readOnly);
      if (np) {
		indentation.Append(xdiv,doc,indent+1);
		xdiv->appendChild(np);
      }
    }

    fc=fc->nextSibling;
  }

  indentation.Append(xdiv,doc,indent);

  return xdiv;
}

// find a first named DIV
static MSXML2::IXMLDOMNodePtr  GetDiv(MSHTML::IHTMLElementPtr body,
				      MSXML2::IXMLDOMDocument2 *xml,
				      const wchar_t *name,
				      int indent, XmlIndentation& indentation, bool readOnly = false, bool* annotationPresent = nullptr)
{
  MSHTML::IHTMLElementCollectionPtr children(body->children);
  long				    c_len=children->length;

  for (long i=0;i<c_len;++i) {
    MSHTML::IHTMLElementPtr div(children->item(i));
    if (!(bool)div)
      continue;
    if (U::scmp(div->tagName,L"DIV")==0 && U::scmp(div->className,name)==0) {
      if (annotationPresent) *annotationPresent = U::scmp(AU::GetAttrB(div, L"data-fbe-annotation-present"), L"1") == 0;
      return ProcessDiv(div,xml,indent,indentation,readOnly);
    }
  }

  return MSXML2::IXMLDOMNodePtr();
}

// fetch bodies
static bool IsPristineSyntheticFbdBody(MSHTML::IHTMLElementPtr body)
{
	if (!body || U::scmp(AU::GetAttrB(body, L"fbdsynthetic"), L"1") != 0)
		return false;
	MSHTML::IHTMLElementCollectionPtr children(body->children);
	if (!children || children->length != 2)
		return false;
	MSHTML::IHTMLElementPtr title(children->item(_variant_t(0L), _variant_t()));
	MSHTML::IHTMLElementPtr section(children->item(_variant_t(1L), _variant_t()));
	if (!title || !section || U::scmp(title->className, L"title") != 0 ||
		U::scmp(section->className, L"section") != 0 ||
		U::scmp(title->tagName, L"DIV") != 0 || U::scmp(section->tagName, L"DIV") != 0)
		return false;
	MSHTML::IHTMLElementCollectionPtr titleChildren(title->children);
	MSHTML::IHTMLElementCollectionPtr sectionChildren(section->children);
	if (!titleChildren || !sectionChildren || titleChildren->length != 1 || sectionChildren->length != 1)
		return false;
	MSHTML::IHTMLElementPtr titleParagraph(titleChildren->item(_variant_t(0L), _variant_t()));
	MSHTML::IHTMLElementPtr sectionParagraph(sectionChildren->item(_variant_t(0L), _variant_t()));
	if (!titleParagraph || !sectionParagraph || U::scmp(titleParagraph->tagName, L"P") != 0 ||
		U::scmp(sectionParagraph->tagName, L"P") != 0)
		return false;
	// The placeholder consists of exactly two DIVs and two empty P elements.
	// Any inline image/formatting/table/custom element adds another descendant.
	MSHTML::IHTMLElementCollectionPtr descendants(MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(L"*"));
	if (!descendants || descendants->length != 4)
		return false;
	CString bodyText((const wchar_t*)_bstr_t(body->innerText));
	CString titleHtml((const wchar_t*)_bstr_t(titleParagraph->innerHTML));
	CString sectionHtml((const wchar_t*)_bstr_t(sectionParagraph->innerHTML));
	bodyText.Trim(); titleHtml.Trim(); sectionHtml.Trim();
	auto hasAttribute = FBE_COVERAGE_LAMBDA(MSHTML::IHTMLElementPtr element, const wchar_t* name) {
		return AU::GetAttrB(element, name).length() != 0;
	};
	return bodyText.IsEmpty() && titleHtml.IsEmpty() && sectionHtml.IsEmpty() &&
		!hasAttribute(title, L"id") && !hasAttribute(section, L"id") &&
		!hasAttribute(title, L"style") && !hasAttribute(section, L"style") &&
		!hasAttribute(titleParagraph, L"id") && !hasAttribute(sectionParagraph, L"id") &&
		!hasAttribute(titleParagraph, L"style") && !hasAttribute(sectionParagraph, L"style");
}

static bool HasMeaningfulFb2BodyContent(MSXML2::IXMLDOMElementPtr body)
{
	if (!body)
		return false;
	MSXML2::IXMLDOMNodeListPtr children(body->childNodes);
	if (!children)
		return false;
	for (long index = 0; index < children->length; ++index)
	{
		MSXML2::IXMLDOMNodePtr child(children->item[index]);
		if (child && child->nodeType == NODE_ELEMENT)
			return true;
	}
	return false;
}

static void EnsureMinimalFb2Body(MSXML2::IXMLDOMDocument2Ptr doc)
{
	MSXML2::IXMLDOMNodeListPtr bodies(doc->selectNodes(L"/fb:FictionBook/fb:body"));
	MSXML2::IXMLDOMElementPtr body;
	if (bodies && bodies->length)
		body = bodies->item[0];
	else
	{
		body = doc->createNode(_variant_t(1L), L"body", FBNS);
		doc->documentElement->appendChild(body);
	}
	if (HasMeaningfulFb2BodyContent(body))
		return;
	MSXML2::IXMLDOMElementPtr section = doc->createNode(_variant_t(1L), L"section", FBNS);
	MSXML2::IXMLDOMElementPtr title = doc->createNode(_variant_t(1L), L"title", FBNS);
	MSXML2::IXMLDOMElementPtr paragraph = doc->createNode(_variant_t(1L), L"p", FBNS);
	title->appendChild(paragraph);
	section->appendChild(title);
	body->appendChild(section);
}

static void GetBodies(MSHTML::IHTMLElementPtr body,
	MSXML2::IXMLDOMDocument2 *doc, FictionBookFileType targetType, bool normalizeVisualDom, XmlIndentation& indentation)
{
  MSHTML::IHTMLElementCollectionPtr children(body->children);
  long			      c_len=children->length;

  for (long i=0;i<c_len;++i) {
    MSHTML::IHTMLElementPtr div(children->item(i));

    if (!(bool)div)
      continue;

	if (U::scmp(div->tagName,L"DIV")==0 && U::scmp(div->className,L"body")==0)
	{
	  // fb2.xsl creates this marked visual container solely so Description-only
	  // FBD files can enter Body mode.  It has no source counterpart.
	  const bool synthetic = U::scmp(AU::GetAttrB(div, L"fbdsynthetic"), L"1") == 0;
	  const bool pristineSynthetic = synthetic && IsPristineSyntheticFbdBody(div);
	  if (targetType == FictionBookFileType::Fbd && pristineSynthetic)
		continue;
	  if (synthetic && !pristineSynthetic && normalizeVisualDom)
		div->removeAttribute(L"fbdsynthetic", 0);
      MSXML2::IXMLDOMElementPtr	xb(ProcessDiv(div,doc,1,indentation,!normalizeVisualDom));
      _bstr_t	  bn(AU::GetAttrB(div,L"fbname"));
      if (bn.length()>0)
		SetAttr(xb,L"name",FBNS,bn,doc);
      indentation.Append(doc->documentElement,doc,1);
      doc->documentElement->appendChild(xb);
    }
  }
}

// validator object
class SAXErrorHandler: public CComObjectRoot, public MSXML2::ISAXErrorHandler {
public:
  CString     m_msg;
  int	      m_line,m_col;

  SAXErrorHandler() : m_line(0),m_col(0) { }

  void	SetMsg(MSXML2::ISAXLocator *loc, const wchar_t *msg, HRESULT /* unused: hr */) {
    if (!m_msg.IsEmpty())
      return;
    m_msg=msg;
    CString   ns;
    ns.Format(_T("{%s}"),(const TCHAR *)FBNS);
    m_msg.Replace(ns,_T(""));
    ns.Format(_T("{%s}"),(const TCHAR *)XLINKNS);
    m_msg.Replace(ns,_T("xlink"));
    m_line=loc->getLineNumber();
    m_col=loc->getColumnNumber();
  }

  BEGIN_COM_MAP(SAXErrorHandler)
    COM_INTERFACE_ENTRY(MSXML2::ISAXErrorHandler)
  END_COM_MAP()

  STDMETHOD(raw_error)(MSXML2::ISAXLocator *loc, wchar_t *msg, HRESULT hr) {
    SetMsg(loc,msg,hr);
    return E_FAIL;
  }
  STDMETHOD(raw_fatalError)(MSXML2::ISAXLocator *loc, wchar_t *msg, HRESULT hr) {
    SetMsg(loc,msg,hr);
    return E_FAIL;
  }
  STDMETHOD(raw_ignorableWarning)(MSXML2::ISAXLocator *loc, wchar_t *msg, HRESULT hr) {
    SetMsg(loc,msg,hr);
    return E_FAIL;
  }
};

static bool ShouldUseFb2SchemaValidation(FictionBookFileType type)
{
	return type != FictionBookFileType::Fbd;
}

static HRESULT ParseSaveValidationFile(MSXML2::ISAXXMLReaderPtr& reader, const CString& path)
{
    CComPtr<IStream> input;
    CheckError(::SHCreateStreamOnFileEx(path, STGM_READ | STGM_SHARE_DENY_WRITE,
        FILE_ATTRIBUTE_NORMAL, FALSE, nullptr, &input));
    return reader->raw_parse(_variant_t(static_cast<IUnknown*>(input.p)));
}

static bool SaveUnderMemoryPressure()
{
    PROCESS_MEMORY_COUNTERS_EX memory = {};
    memory.cb = sizeof(memory);
    // The 100 MiB corpus is already above 2 GiB before normalization.
    constexpr SIZE_T threshold = 2ULL * 1024 * 1024 * 1024;
    return ::GetProcessMemoryInfo(::GetCurrentProcess(),
        reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory)) &&
        memory.PrivateUsage >= threshold;
}

// MSXML schema collections are apartment-bound COM objects.  Keep one fully
// populated cache per caller thread, while every SAX reader keeps its own
// validation settings and error handler.
static MSXML2::IXMLDOMSchemaCollection2Ptr FictionBookSchemaCacheForCurrentThread()
{
	thread_local MSXML2::IXMLDOMSchemaCollection2Ptr schemas;
	if (!schemas)
	{
		// Failed loads must not publish an incomplete cache to either XML API.
		MSXML2::IXMLDOMSchemaCollection2Ptr candidate;
		CheckError(candidate.CreateInstance(L"Msxml2.XMLSchemaCache.6.0"));
		candidate->add(FBNS, (const wchar_t *)U::GetProgDirFile(L"FictionBook.xsd"));
		schemas = candidate;
		StartupTrace::CountXsdSchemaLoad();
	}
	return schemas;
}

static void ConfigureFictionBookSaxReader(MSXML2::ISAXXMLReaderPtr reader,
	FictionBookFileType type, MSXML2::IXMLDOMSchemaCollection2Ptr& schemas, const CString* workerSchemaPath = nullptr)
{
	if (workerSchemaPath) {
		CheckError(schemas.CreateInstance(L"Msxml2.XMLSchemaCache.6.0"));
		schemas->add(FBNS, workerSchemaPath->GetString());
	} else {
		schemas = FictionBookSchemaCacheForCurrentThread();
	}
	reader->putFeature(L"schema-validation", ShouldUseFb2SchemaValidation(type) ? VARIANT_TRUE : VARIANT_FALSE);
	reader->putProperty(L"schemas", schemas.GetInterfacePtr());
	reader->putFeature(L"exhaustive-errors", VARIANT_TRUE);
}

MSXML2::IXMLDOMDocument2Ptr Doc::CreateDetachedScriptingXml(bool freeThreaded)
{
	auto document = U::CreateDocument(freeThreaded);
	document->async = VARIANT_FALSE;
	document->validateOnParse = VARIANT_FALSE;
	document->resolveExternals = VARIANT_FALSE;
	document->preserveWhiteSpace = VARIANT_TRUE;
	document->setProperty(L"ProhibitDTD", _variant_t(true));
	return document;
}

static MSXML2::IXMLDOMDocument2Ptr ParseEditorSource(BSTR text)
{
	// The SAX content handler alone does not retain comments.
	auto document = Doc::CreateDetachedScriptingXml(true);
	document->loadXML(text);
	return document;
}

static CString FbdStructureValidationMessage(const wchar_t* key, const wchar_t* fallback)
{
	return FbeLoadRuntimeStringByKey(key, fallback);
}

// FBD deliberately is not constrained by the full FB2 schema: description-only
// documents are valid.  Still, accepting arbitrary well-formed XML here would
// let a non-FictionBook document enter the FBD editor pipeline.
static bool ValidateFbdDocumentStructure(MSXML2::IXMLDOMDocument2Ptr document,
	CString* errorMessage = NULL)
{
	if (errorMessage)
		errorMessage->Empty();
	MSXML2::IXMLDOMElementPtr root = document ? document->GetdocumentElement() : NULL;
	if (!root)
	{
		if (errorMessage) *errorMessage = FbdStructureValidationMessage(
			L"fbe.validation.fbd.missing_root", L"FBD document has no root element.");
		return false;
	}

	CString rootName;
	if (root->baseName.length() > 0)
		rootName = static_cast<const wchar_t*>(root->baseName);
	else
		rootName = static_cast<const wchar_t*>(root->nodeName);
	if (rootName.Compare(L"FictionBook") != 0)
	{
		if (errorMessage) *errorMessage = FbdStructureValidationMessage(
			L"fbe.validation.fbd.wrong_root", L"FBD root element must be FictionBook.");
		return false;
	}
	if (CString(static_cast<const wchar_t*>(root->namespaceURI)).Compare(FBNS) != 0)
	{
		if (errorMessage) *errorMessage = FbdStructureValidationMessage(
			L"fbe.validation.fbd.wrong_namespace", L"FictionBook namespace is invalid.");
		return false;
	}

	long descriptions = 0;
	MSXML2::IXMLDOMNodeListPtr children = root->childNodes;
	if (children)
	{
		for (long index = 0; index < children->length; ++index)
		{
			MSXML2::IXMLDOMNodePtr child = children->item[index];
			if (!child || child->nodeType != MSXML2::NODE_ELEMENT ||
				CString(static_cast<const wchar_t*>(child->namespaceURI)).Compare(FBNS) != 0)
				continue;
			CString childName = child->baseName.length() > 0
				? CString(static_cast<const wchar_t*>(child->baseName))
				: CString(static_cast<const wchar_t*>(child->nodeName));
			if (childName.Compare(L"description") == 0)
				++descriptions;
		}
	}
	if (descriptions == 0)
	{
		if (errorMessage) *errorMessage = FbdStructureValidationMessage(
			L"fbe.validation.fbd.missing_description", L"FBD is missing the required description element.");
		return false;
	}
	if (descriptions != 1)
	{
		if (errorMessage) *errorMessage = FbdStructureValidationMessage(
			L"fbe.validation.fbd.duplicate_description", L"FBD must contain exactly one description element.");
		return false;
	}
	return true;
}

static bool ReportFbdStructureValidationFailure(HWND frame, const CString& message,
	int* errline = NULL, int* errcol = NULL, CString* errorMessage = NULL)
{
	if (errline) *errline = 1;
	if (errcol) *errcol = 1;
	if (errorMessage) *errorMessage = message;
	::MessageBeep(MB_ICONERROR);
	if (frame)
		::SendMessage(frame, AU::WM_SETSTATUSTEXT, 0, (LPARAM)(const wchar_t*)message);
	StartupTrace::Warning(L"document", L"D227", L"FBD structural validation failed");
	return false;
}

HRESULT Doc::ValidateForScripting(BSTR sourceOverride, bool& valid, int& line, int& column, CString& message, FictionBookFileType targetType)
{
	const auto fileType = targetType == FictionBookFileType::Unknown ? m_file_type : targetType;
	return ValidateScriptingDocument(this, fileType, sourceOverride, valid, line, column, message);
}

HRESULT Doc::ValidateScriptingXml(BSTR source, bool& valid, int& line, int& column, CString& message,
    FictionBookFileType type)
{
	return ValidateScriptingDocument(nullptr, type, source, valid, line, column, message);
}

HRESULT Doc::ValidateScriptingDocument(Doc* owner, FictionBookFileType fileType, BSTR sourceOverride,
	bool& valid, int& line, int& column, CString& message)
{
	valid = false; line = column = 0; message.Empty();
	try {
		MSXML2::ISAXXMLReaderPtr reader;
		CheckError(reader.CreateInstance(L"Msxml2.SAXXMLReader.6.0"));
		MSXML2::IXMLDOMSchemaCollection2Ptr schemas;
		ConfigureFictionBookSaxReader(reader, fileType, schemas);
		CComObject<SAXErrorHandler>* raw = nullptr;
		CheckError(CComObject<SAXErrorHandler>::CreateInstance(&raw));
		CComPtr<CComObject<SAXErrorHandler>> errors(raw);
		reader->putErrorHandler(errors);
		MSXML2::IXMLDOMDocument2Ptr snapshot;
		MSXML2::IMXWriterPtr writer;
		CComVariant input;
		if (sourceOverride) {
			input.vt = VT_BSTR;
			input.bstrVal = ::SysAllocStringLen(sourceOverride, ::SysStringLen(sourceOverride));
			if (!input.bstrVal) return E_OUTOFMEMORY;
			if (fileType == FictionBookFileType::Fbd) {
				snapshot = U::CreateDocument(true);
				CheckError(writer.CreateInstance(L"Msxml2.MXXMLWriter.6.0"));
				writer->output = snapshot.GetInterfacePtr();
				reader->putContentHandler(MSXML2::ISAXContentHandlerPtr(writer));
			}
		} else {
			if (!owner) return E_INVALIDARG;
			snapshot = owner->CreateDOMForAnalysis(&message);
			if (!snapshot) return E_FAIL;
			IStreamPtr stream(snapshot);
			if (!stream) return E_NOINTERFACE;
			input = static_cast<IUnknown*>(stream.GetInterfacePtr());
		}
		const HRESULT parsed = reader->raw_parse(input);
		if (FAILED(parsed)) {
			if (errors->m_msg.IsEmpty()) return parsed;
			message = errors->m_msg; line = errors->m_line; column = errors->m_col;
			return S_OK;
		}
		if (fileType == FictionBookFileType::Fbd && !ValidateFbdDocumentStructure(snapshot, &message)) {
			line = column = 1; return S_OK;
		}
		valid = true; return S_OK;
	} catch (const _com_error& error) { return error.Error(); }
	catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }
}

// A positive result proves that the editor tree is a fixed point of the
// detached recovery normalizer (apart from link fix-up, which ProcessInline
// already performs when serializing raw hrefs). The complete native path
// remains in use for any unsupported or possibly non-normalized structure.
static bool RecoveryNameIn(const _bstr_t& value, std::initializer_list<const wchar_t*> names)
{
    for (const wchar_t* name : names)
        if (U::scmp(value, name) == 0) return true;
    return false;
}

static bool RecoveryCanonicalBlockChild(const _bstr_t& parent, const _bstr_t& child)
{
    if (!parent.length()) return RecoveryNameIn(child, {L"body", L"annotation", L"history"});
    if (U::scmp(parent, L"body") == 0) return RecoveryNameIn(child, {L"section", L"title", L"epigraph", L"image"});
    if (U::scmp(parent, L"section") == 0)
        return RecoveryNameIn(child, {L"section", L"title", L"epigraph", L"image", L"annotation", L"cite", L"poem"});
    if (U::scmp(parent, L"poem") == 0) return RecoveryNameIn(child, {L"title", L"epigraph", L"stanza"});
    if (RecoveryNameIn(parent, {L"cite", L"annotation", L"history", L"epigraph"}))
        return RecoveryNameIn(child, {L"poem", L"image"});
    return false;
}

static bool RecoveryInlineName(const _bstr_t& name)
{
    return RecoveryNameIn(name, {L"STRONG", L"EM", L"STRIKE", L"SUP", L"SUB", L"A", L"SPAN"});
}

static bool RecoveryCanonicalTableCell(MSHTML::IHTMLElementPtr element, const _bstr_t& name)
{
    const _bstr_t kind(element->className);
    if (U::scmp(kind, U::scmp(name, L"TD") == 0 ? L"td" : L"th") != 0) return false;
    const MSHTML::IHTMLTableCellPtr cell(element);
    long columns = 0, rows = 0;
    if (!cell || FAILED(cell->get_colSpan(&columns)) || FAILED(cell->get_rowSpan(&rows)) || columns != 1 || rows != 1)
        return false;
    // The logical FB2 spans must also agree with the native default spans.
    for (const wchar_t* attribute : {L"fbcolspan", L"fbrowspan"}) {
        const _variant_t span(element->getAttribute(attribute, 2));
        if (span.vt == VT_EMPTY || span.vt == VT_NULL) continue;
        if (span.vt != VT_BSTR || (span.bstrVal && *span.bstrVal && wcscmp(span.bstrVal, L"1") != 0)) return false;
    }
    return true;
}

static bool RecoveryNormalizationNoOp(MSHTML::IHTMLDOMNode* node, const _bstr_t& name,
    const _bstr_t& kind, unsigned depth, bool traceFailure, bool* needsLinkFixup)
{
    const auto decline = [traceFailure](const wchar_t* code) {
        if (traceFailure) StartupTrace::Event(L"normalization", code, L"operation=canonical tree proof declined");
        return false;
    };
    // Unusually deep or malformed DOMs continue through the established path.
    if (depth > 256) return decline(L"T350");
    MSHTML::IHTMLDOMNodePtr first(node->firstChild);
    const bool div = U::scmp(name, L"DIV") == 0;
    const bool image = U::scmp(kind, L"image") == 0;
    const bool table = U::scmp(name, L"TABLE") == 0;
    const bool tableBody = U::scmp(name, L"TBODY") == 0;
    const bool tableRow = U::scmp(name, L"TR") == 0;
    if (!first && U::scmp(name, L"P") != 0 && U::scmp(name, L"IMG") != 0 && !(div && image))
        return decline(L"T351");
    if (U::scmp(name, L"IMG") == 0) return !first || decline(L"T352");
    if (RecoveryNameIn(name, {L"STRONG", L"EM"})) {
        const MSHTML::IHTMLDOMNodePtr next(node->nextSibling);
        if (next && U::scmp(next->nodeName, name) == 0) return decline(L"T353");
        if (next && next->nodeType == NODE_TEXT) {
            const MSHTML::IHTMLDOMNodePtr after(next->nextSibling);
            if (after && U::scmp(after->nodeName, name) == 0) return decline(L"T354");
        }
    }
    bool hasBody = false, hasSection = false;
    for (MSHTML::IHTMLDOMNodePtr child(first); child; child = child->nextSibling) {
        const long type = child->nodeType;
        if (type == NODE_TEXT) {
            if ((div && !image) || table || tableBody || tableRow) return decline(L"T355");
            continue;
        }
        if (type == NODE_COMMENT) {
            if (table || tableBody || tableRow) return decline(L"T356");
            continue;
        }
        const _bstr_t tag(child->nodeName);
        if (U::scmp(tag, L"!") == 0) {
            if (child->firstChild || table || tableBody || tableRow) return decline(L"T357");
            continue;
        }
        if (type != NODE_ELEMENT) return decline(L"T358");
        _bstr_t cls;
        if (div) {
            if (image) {
                if (U::scmp(tag, L"IMG") != 0) return decline(L"T359");
            } else if (U::scmp(tag, L"P") == 0) {
                if (!kind.length() || U::scmp(kind, L"body") == 0) return decline(L"T360");
                cls = MSHTML::IHTMLElementPtr(child)->className;
                if (cls.length() && !RecoveryNameIn(cls, {L"text-author", L"subtitle"})) return decline(L"T361");
                hasBody = true;
            } else if (U::scmp(tag, L"DIV") == 0) {
                cls = MSHTML::IHTMLElementPtr(child)->className;
                if (!RecoveryCanonicalBlockChild(kind, cls)) return decline(L"T362");
                if (RecoveryNameIn(cls, {L"cite", L"poem"})) hasBody = true;
                if (U::scmp(cls, L"section") == 0) hasSection = true;
            } else if (U::scmp(tag, L"TABLE") == 0) {
                if (!RecoveryNameIn(kind, {L"section", L"annotation", L"history", L"cite"}) ||
                    U::scmp(MSHTML::IHTMLElementPtr(child)->className, L"table") != 0) return decline(L"T363");
                hasBody = true;
            } else return decline(L"T364");
        } else if (table) {
            // MSHTML's canonical native table contains exactly one TBODY.
            if (child != first || U::scmp(tag, L"TBODY") != 0 || _bstr_t(MSHTML::IHTMLElementPtr(child)->className).length())
                return decline(L"T365");
        } else if (tableBody) {
            if (U::scmp(tag, L"TR") != 0 || U::scmp(MSHTML::IHTMLElementPtr(child)->className, L"tr") != 0)
                return decline(L"T366");
        } else if (tableRow) {
            if (!RecoveryNameIn(tag, {L"TD", L"TH"}) || !RecoveryCanonicalTableCell(MSHTML::IHTMLElementPtr(child), tag))
                return decline(L"T367");
        } else {
            // No block is allowed beneath a paragraph, cell or inline element.
            // This proves the same native nesting invariant as the P scan.
            if (U::scmp(tag, L"IMG") == 0) {
                if (U::scmp(name, L"SPAN") != 0 || !image) return decline(L"T368");
            } else if (!RecoveryInlineName(tag)) return decline(L"T369");
            if (RecoveryNameIn(tag, {L"SPAN", L"A"})) {
                const MSHTML::IHTMLElementPtr inlineElement(child);
                cls = inlineElement->className;
                if (needsLinkFixup && !*needsLinkFixup && U::scmp(tag, L"A") == 0) {
                    const _variant_t href(inlineElement->getAttribute(L"href", 2));
                    *needsLinkFixup = FbeVisualDom::LocalLinkFragment(href) != nullptr;
                }
                if (U::scmp(tag, L"SPAN") == 0 && !RecoveryNameIn(cls, {L"code", L"image"}) && !IsExplicitNbspSpan(child))
                    return decline(L"T370");
                if (U::scmp(tag, L"A") == 0 && cls.length() && U::scmp(cls, L"note")) return decline(L"T371");
            }
        }
        if (!RecoveryNormalizationNoOp(child, tag, cls, depth + 1, traceFailure, needsLinkFixup)) return false;
    }
    // FlattenNestedContainers can unwrap a nested section in mixed content.
    return U::scmp(kind, L"section") != 0 || !hasBody || !hasSection || decline(L"T372");
}

bool Doc::HasCanonicalNormalizationTree(MSHTML::IHTMLElementPtr root, bool traceFailure, bool* needsLinkFixup)
{
    try {
        if (needsLinkFixup) *needsLinkFixup = false;
        return root && U::scmp(root->tagName, L"DIV") == 0 && U::scmp(root->id, L"fbw_body") == 0 &&
            RecoveryNormalizationNoOp(MSHTML::IHTMLDOMNodePtr(root), _bstr_t(L"DIV"), _bstr_t(), 0, traceFailure, needsLinkFixup);
    } catch (const _com_error&) { return false; }
    catch (const CAtlException&) { return false; }
    catch (const std::bad_alloc&) { return false; }
}

static bool CanReadOnlySerializeRecovery(MSHTML::IHTMLElementPtr root)
{
    wchar_t mode[8] = {}, test[2] = {};
    if (::GetEnvironmentVariableW(L"FBE_NEXT_TEST_MODE", test, _countof(test)) == 1 && test[0] == L'1' &&
        ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_RECOVERY_NORMALIZATION", mode, _countof(mode)) == 6 && wcscmp(mode, L"legacy") == 0)
        return false;
    return Doc::HasCanonicalNormalizationTree(root);
}

// Source normalization can omit the orphan/live normalizer only after the
// same conservative canonical-tree proof used by Recovery. Keep diagnostic
// modes on the established path, including every Undo failure injection.
bool Doc::SourceNormalizationProofEnabled(bool linkImport)
{
    wchar_t mode[2] = {};
    if (::GetEnvironmentVariableW(L"FBE_NEXT_TEST_MODE", mode, _countof(mode)) != 1 || mode[0] != L'1')
        return true;
    for (const wchar_t* name : {L"FBE_NEXT_TEST_SOURCE_NORMALIZATION", L"FBE_NEXT_TEST_SOURCE_LINK_NORMALIZATION",
        L"FBE_NEXT_TEST_RECOVERY_NORMALIZATION", L"FBE_NEXT_TEST_NORMALIZATION_SCOPES",
        L"FBE_NEXT_FAULT_INJECT"})
        if (::GetEnvironmentVariableW(name, nullptr, 0) > 1) return false;
    wchar_t undoFault[80] = {};
    const DWORD length = ::GetEnvironmentVariableW(L"FBE_NEXT_UNDO_FAILURE", undoFault, _countof(undoFault));
    if (!length) return true;
    // The dedicated parity scenario must be able to fail after the new live
    // link-only edit itself. Every other injected fault still uses legacy.
    return linkImport && RuntimeTests::IsScenario(L"source-link-normalization-parity") &&
        length == _countof(L"source-link-only-after") - 1 && wcscmp(undoFault, L"source-link-only-after") == 0;
}

MSXML2::IXMLDOMDocument2Ptr Doc::CreateDOMImp(const CString& encoding, bool compactBinaries,
	FictionBookFileType targetType, bool normalizeVisualDom, bool analysisSnapshot,
	CString* analysisError, bool normalizeLiveLinks, bool normalizeDetached,
    _bstr_t* serializedBody, CString* serializedDescription, bool* capturedSerializedState, bool freeThreaded, const SourceCanonicalProof* sourceProof) try {
    FBE_TRACE_ZONE("XML.BuildDocument");
	// GetBinaries converts every editor base64data value to bytes. MSXML formats
	// the resulting bin.base64 text, so saving removes only that whitespace in
	// place instead of converting every binary through MSXML a second time.
	const bool profileTableSerialization = StartupTrace::Enabled();
	const ULONGLONG profileStarted = profileTableSerialization ? ::GetTickCount64() : 0;
	auto markTableSerializationPhase = [&](const wchar_t* phase, const wchar_t* code = L"T300")
	{
		if (!profileTableSerialization) return;
		CString message;
		message.Format(L"CreateDOM phase=%s; elapsed-ms=%I64u", phase, ::GetTickCount64() - profileStarted);
		StartupTrace::Event(L"table-profile", code, message);
	};
	markTableSerializationPhase(L"start");

  // Keep the save transaction fail-closed if normalization or serialization
  // loses a native visual table.  User edits happen before this transaction,
  // so comparing only its input and output cannot reject a deliberate delete.
  struct TableSnapshot {
    long tables, rows, td, th;
    std::vector<CString> structure;
    long firstDifferentTable;

    void CheckTable(CString table, const TableSnapshot* expected) {
      if (!expected) {
        structure.push_back(std::move(table));
      } else if (firstDifferentTable == 0) {
        const auto index = static_cast<size_t>(tables - 1);
        if (index >= expected->structure.size() || table != expected->structure[index])
          firstDifferentTable = tables;
      }
    }

    bool Matches(const TableSnapshot& expected) const {
      return firstDifferentTable == 0 && tables == expected.tables && rows == expected.rows &&
        td == expected.td && th == expected.th;
    }

    CString Difference(const TableSnapshot& expected) const {
      const long table = firstDifferentTable ? firstDifferentTable :
        (tables != expected.tables ? min(tables, expected.tables) + 1 : 0);
      CString result;
      result.Format(L"native=%ld/%ld/%ld/%ld; serialized=%ld/%ld/%ld/%ld; first-different-table=%ld",
        expected.tables, expected.rows, expected.td, expected.th, tables, rows, td, th, table);
      return result;
    }
  };
  // Retain the initial signatures. The following passes compare one table
  // at a time against them and only keep counters and the first mismatch.
  const auto SnapshotNativeTables = FBE_COVERAGE_LAMBDA(MSHTML::IHTMLElementPtr root, const TableSnapshot* expected = nullptr) -> TableSnapshot {
    TableSnapshot result = {};
    if (!root) return result;
    StartupTrace::Event(L"table-profile", L"X313", L"native-table-snapshot-start");
    bool useNodes = false;
    const auto tables = FbeDom::SnapshotTaggedDescendants(root, L"TABLE", useNodes);
    StartupTrace::Event(L"table-profile", L"X315", L"native-table-snapshot-complete");
    for (const auto& table : tables) {
      if (U::scmp(table->className, L"table") != 0) continue;
      const auto nativeRows = FbeDom::SnapshotTaggedDescendants(table, L"TR", useNodes);
      const long rows = static_cast<long>(nativeRows.size());
      const long td = static_cast<long>(FbeDom::SnapshotTaggedDescendants(table, L"TD", useNodes).size());
      const long th = static_cast<long>(FbeDom::SnapshotTaggedDescendants(table, L"TH", useNodes).size());
      ++result.tables; result.rows += rows; result.td += td; result.th += th;
	  _bstr_t tableId(table->id);
      CString part;
      part.Format(L"T%ld[id=%s;rows=%ld;td=%ld;th=%ld];", result.tables,
		tableId.length() ? static_cast<const wchar_t*>(tableId) : L"", rows, td, th);
	  for (long rowIndex = 0; rowIndex < rows; ++rowIndex) {
		const auto& row = nativeRows[static_cast<size_t>(rowIndex)];
		part.AppendFormat(L"R%ld[", rowIndex);
		for (MSHTML::IHTMLDOMNodePtr node(MSHTML::IHTMLDOMNodePtr(row)->firstChild); node; node = node->nextSibling) {
			if (node->nodeType != NODE_ELEMENT) continue;
			MSHTML::IHTMLElementPtr cell(node);
			const _bstr_t tag(cell->tagName);
			const bool header = U::scmp(tag, L"TH") == 0;
			if (!header && U::scmp(tag, L"TD") != 0) continue;
			long colspan = _wtol(AU::GetAttrCS(cell, L"fbcolspan")); if (colspan < 1) colspan = _wtol(AU::GetAttrCS(cell, L"colspan")); if (colspan < 1) colspan = 1;
			long rowspan = _wtol(AU::GetAttrCS(cell, L"fbrowspan")); if (rowspan < 1) rowspan = _wtol(AU::GetAttrCS(cell, L"rowspan")); if (rowspan < 1) rowspan = 1;
			part.AppendFormat(L"%s:%ldx%ld,", header ? L"H" : L"D", colspan, rowspan);
		}
		part += L"];";
	  }
      result.CheckTable(std::move(part), expected);
    }
    return result;
  };

  const auto SnapshotSerializedTables = FBE_COVERAGE_LAMBDA(MSXML2::IXMLDOMDocument2Ptr document, bool annotation, bool history,
      const TableSnapshot& expected) -> TableSnapshot {
    TableSnapshot result = {};
    if (!document) return result;
    CString tablePath(L"/fb:FictionBook/fb:body//fb:table");
    if (annotation) tablePath += L" | /fb:FictionBook/fb:description/fb:title-info/fb:annotation//fb:table";
    if (history) tablePath += L" | /fb:FictionBook/fb:description/fb:document-info/fb:history//fb:table";
    MSXML2::IXMLDOMNodeListPtr tables(document->selectNodes(_bstr_t(tablePath)));
    const long tableCount = tables->length;
    for (long tableIndex = 0; tableIndex < tableCount; ++tableIndex) {
      MSXML2::IXMLDOMNodePtr table(tables->item[tableIndex]);
      MSXML2::IXMLDOMNamedNodeMapPtr attrs(table->attributes);
      MSXML2::IXMLDOMNodePtr id(attrs ? attrs->getNamedItem(L"id") : 0);
      MSXML2::IXMLDOMNodeListPtr rows(table->selectNodes(L"fb:tr"));
      MSXML2::IXMLDOMNodeListPtr td(table->selectNodes(L"fb:tr/fb:td"));
      MSXML2::IXMLDOMNodeListPtr th(table->selectNodes(L"fb:tr/fb:th"));
      const long rowCount = rows->length, tdCount = td->length, thCount = th->length;
      ++result.tables; result.rows += rowCount; result.td += tdCount; result.th += thCount;
      CString part;
      part.Format(L"T%ld[id=%s;rows=%ld;td=%ld;th=%ld];", tableIndex + 1,
        id ? (const wchar_t*)id->text : L"", rowCount, tdCount, thCount);
	  for (long rowIndex = 0; rowIndex < rowCount; ++rowIndex) {
		MSXML2::IXMLDOMNodePtr row(rows->item[rowIndex]);
		part.AppendFormat(L"R%ld[", rowIndex);
		MSXML2::IXMLDOMNodePtr child(row ? row->firstChild : 0);
		for (; child; child = child->nextSibling) {
			if (child->nodeType != NODE_ELEMENT) continue;
			const _bstr_t tag(child->baseName);
			const bool header = wcscmp(tag, L"th") == 0;
			if (!header && wcscmp(tag, L"td") != 0) continue;
			MSXML2::IXMLDOMNamedNodeMapPtr cellAttrs(child->attributes); MSXML2::IXMLDOMNodePtr colspanNode(cellAttrs ? cellAttrs->getNamedItem(L"colspan") : 0), rowspanNode(cellAttrs ? cellAttrs->getNamedItem(L"rowspan") : 0);
			long colspan = colspanNode ? _wtol(colspanNode->text) : 1, rowspan = rowspanNode ? _wtol(rowspanNode->text) : 1; if (colspan < 1) colspan = 1; if (rowspan < 1) rowspan = 1;
			part.AppendFormat(L"%s:%ldx%ld,", header ? L"H" : L"D", colspan, rowspan);
		}
		part += L"];";
	  }
      result.CheckTable(std::move(part), &expected);
    }
    return result;
  };

  markTableSerializationPhase(L"native-before-normalize-start", L"T310");
  if (m_save_transaction_active && GetDiagnosticFaultInjection() == L"table-snapshot-atl-oom") {
    ::SetEnvironmentVariableW(L"FBE_NEXT_FAULT_INJECT", nullptr);
    throw CAtlException(E_OUTOFMEMORY);
  }
  const MSHTML::IHTMLElementPtr liveRoot(MSHTML::IHTMLDocument3Ptr(m_editor.Document())->getElementById(L"fbw_body"));
  if (!liveRoot) _com_issue_error(E_FAIL);
  markTableSerializationPhase(L"native-live-root-complete", L"X311");
  const long recoveryVersion = normalizeDetached ? m_editor.GetVersionNumber() : -1;
  // Only FB2 trees proven to need no normalization can use the existing
  // read-only serializers. FBD synthetic bodies and noncanonical tables stay on the
  // detached clone path, including its table integrity guard.
  const bool recoveryReadOnly = normalizeDetached && targetType == FictionBookFileType::Fb2 &&
      CanReadOnlySerializeRecovery(liveRoot);
  if (normalizeDetached) {
      markTableSerializationPhase(recoveryReadOnly ? L"recovery-normalization-no-op" : L"recovery-normalization-fallback",
          recoveryReadOnly ? L"T306" : L"T307");
      if (!CheckVisualNestingForConversion(recoveryReadOnly) || m_editor.GetVersionNumber() != recoveryVersion)
          _com_issue_error(E_INVALIDARG);
      markTableSerializationPhase(L"recovery-visual-nesting-checked", L"T308");
  }
  const bool cloneForRecovery = normalizeDetached && !recoveryReadOnly;
  const MSHTML::IHTMLElementPtr visualRoot(cloneForRecovery ? MSHTML::IHTMLElementPtr(MSHTML::IHTMLDOMNodePtr(liveRoot)->cloneNode(VARIANT_TRUE)) : liveRoot);
  const long tableSnapshotVersion = m_editor.GetVersionNumber();
  markTableSerializationPhase(L"native-table-version-complete", L"X312");
  const TableSnapshot tablesBeforeNormalize = SnapshotNativeTables(visualRoot);
  markTableSerializationPhase(L"native-before-normalize-complete", L"T311");

  // Recovery normalizes only an orphan copy.
  if (normalizeDetached) {
    if (cloneForRecovery) m_editor.NormalizeDetachedForRecovery(MSHTML::IHTMLDOMNodePtr(visualRoot));
    if (GetDiagnosticFaultInjection() == L"recovery-reentrant-new") {
      ::SendMessage(m_frame, WM_COMMAND, MAKEWPARAM(ID_FILE_NEW, 0), 0);
      ::SetEnvironmentVariableW(L"FBE_NEXT_RECOVERY_REENTERED", L"1");
    }
  }
  bool sourceNormalizationUnchanged = false;
  if (normalizeVisualDom) {
    _EDMnr.CleanUpAll();
    markTableSerializationPhase(L"normalize-start", L"T312");
    const bool preferBranches = m_save_transaction_active && targetType == FictionBookFileType::Fb2 &&
        SaveUnderMemoryPressure();
    long provedVersion = -1;
    if (!normalizeLiveLinks && !normalizeDetached && !analysisSnapshot && !m_save_transaction_active &&
        targetType == FictionBookFileType::Fb2) {
      markTableSerializationPhase(L"source-normalization-eligible", L"T331");
      if (SourceNormalizationProofEnabled()) {
        markTableSerializationPhase(L"source-normalization-proof-start", L"T332");
        try {
          const MSHTML::IHTMLDocument2Ptr document(m_editor.Document());
          const MSHTML::IHTMLElementPtr root(MSHTML::IHTMLDocument3Ptr(document)->getElementById(L"fbw_body"));
          const long version = m_editor.GetVersionNumber();
          // Re-read after descriptor cleanup. Only the ordinary, attached FB2
          // body root (not an orphan, foreign class or alternate scope) qualifies.
          if (version >= 0 && root && root == liveRoot && root->parentElement == document->body &&
              !_bstr_t(root->className).length()) {
            markTableSerializationPhase(L"source-normalization-attached", L"T333");
            const bool sharedProof = sourceProof && sourceProof->version == version && sourceProof->root == root;
            if (sharedProof ? sourceProof->canonical : CanReadOnlySerializeRecovery(root)) {
              if (sharedProof) markTableSerializationPhase(L"source normalization reuses nesting proof", L"T340");
              markTableSerializationPhase(L"source-normalization-canonical", L"T334");
              if (m_editor.GetVersionNumber() == version) {
                provedVersion = version;
                markTableSerializationPhase(L"source-normalization-version-matched", L"T335");
              }
            }
          }
        } catch (const _com_error&) { markTableSerializationPhase(L"source-normalization-proof-error", L"T336"); }
        catch (const CAtlException&) { markTableSerializationPhase(L"source-normalization-proof-error", L"T336"); }
        catch (const std::bad_alloc&) { markTableSerializationPhase(L"source-normalization-proof-error", L"T336"); }
        markTableSerializationPhase(L"source-normalization-proof-complete", L"T337");
      } else markTableSerializationPhase(L"source-normalization-disabled-by-mode", L"T338");
    }
    m_editor.Normalize(m_editor.Document()->body, normalizeLiveLinks, preferBranches, provedVersion);
    sourceNormalizationUnchanged = provedVersion >= 0 && m_editor.GetVersionNumber() == provedVersion;
    markTableSerializationPhase(L"normalize-complete", L"T313");
  }

  // Source/Body switches are part of the normal editor transaction. This
  // fault point models only the destructive Save serialization path.
  if (normalizeVisualDom && m_save_transaction_active && GetDiagnosticFaultInjection() == L"drop-row-after-normalize")
  {
    MSHTML::IHTMLElementCollectionPtr rows(MSHTML::IHTMLElement2Ptr(m_editor.Document()->body)->getElementsByTagName(L"TR"));
    MSHTML::IHTMLElementPtr row(rows && rows->length ? rows->item(_variant_t(0L), _variant_t()) : 0);
    if (row && row->parentElement)
    {
      MSHTML::IHTMLDOMNodePtr(row->parentElement)->removeChild(MSHTML::IHTMLDOMNodePtr(row));
      StartupTrace::HResult(L"fault", L"FI040", S_OK, L"drop-row-after-normalize injected");
    }
  }

  if (normalizeVisualDom && m_save_transaction_active && GetDiagnosticFaultInjection() == L"change-colspan-after-normalize")
  {
    MSHTML::IHTMLElementCollectionPtr cells(MSHTML::IHTMLElement2Ptr(m_editor.Document()->body)->getElementsByTagName(L"TD"));
    const long cellCount = cells ? cells->length : 0;
    MSHTML::IHTMLElementPtr cell(cellCount ? cells->item(_variant_t(cellCount - 1), _variant_t()) : 0);
    if (cell)
    {
      cell->setAttribute(L"fbcolspan", _variant_t(L"2"), 0);
      cell->setAttribute(L"colspan", _variant_t(L"2"), 0);
      StartupTrace::HResult(L"fault", L"FI041", S_OK, L"change-colspan-after-normalize injected");
    }
  }

  markTableSerializationPhase(L"native-after-normalize-start", L"T303");
  const bool reuseNativeTables = sourceNormalizationUnchanged && tableSnapshotVersion >= 0 &&
      m_editor.GetVersionNumber() == tableSnapshotVersion;
  const TableSnapshot tablesAfterNormalize = reuseNativeTables ? TableSnapshot{} : SnapshotNativeTables(visualRoot, &tablesBeforeNormalize);
  if (reuseNativeTables) markTableSerializationPhase(L"native table snapshot unchanged", L"T339");
  markTableSerializationPhase(L"native-after-normalize-complete", L"T304");
  if (!reuseNativeTables && !tablesAfterNormalize.Matches(tablesBeforeNormalize))
  {
    if (!analysisSnapshot) m_serialization_unsafe = true;
    if (analysisError) *analysisError = L"D224: native table structure changed while creating the analysis snapshot.";
    StartupTrace::HResult(L"document", L"D224", E_FAIL, L"native table lost during Normalize");
    _com_issue_error(E_FAIL);
  }

  // create document
  MSXML2::IXMLDOMDocument2Ptr	ndoc(U::CreateDocument(freeThreaded));
  ndoc->async=VARIANT_FALSE;

  // set encoding
  if (!encoding.IsEmpty())
    ndoc->appendChild(ndoc->createProcessingInstruction(L"xml",(const wchar_t *)(L"version=\"1.0\" encoding=\""+encoding+L"\"")));

  // create document element
  MSXML2::IXMLDOMElementPtr	root=ndoc->createNode(_variant_t(1L),L"FictionBook",FBNS);
  root->setAttribute(L"xmlns:l",XLINKNS);
  ndoc->documentElement=MSXML2::IXMLDOMElementPtr(root);

  // enable xpath queries
  ndoc->setProperty(L"SelectionLanguage",L"XPath");
  CString   nsprop(L"xmlns:fb='");
  nsprop+=(const wchar_t *)FBNS;
  nsprop+=L"' xmlns:xlink='";
  nsprop+=(const wchar_t *)XLINKNS;
  nsprop+=L"'";
  ndoc->setProperty(L"SelectionNamespaces",(const TCHAR *)nsprop);

  // fetch annotation

  MSHTML::IHTMLElementCollectionPtr children(m_editor.Document()->body->children);
  long c_len = children->length;

  MSHTML::IHTMLElementPtr fbw_body;

  for (long i=0;i<c_len;++i) {
    MSHTML::IHTMLElementPtr div(children->item(i));

    if (!(bool)div)
      continue;

	if (U::scmp(div->tagName,L"DIV")==0 && U::scmp(div->id,L"fbw_body")==0)
	{
		 fbw_body = div;
		 break;
    }
  }

  if (normalizeDetached) fbw_body = visualRoot;
  XmlIndentation indentation;
  markTableSerializationPhase(L"annotation-history-start", L"T314");
  bool annotationPresent = false;
  MSXML2::IXMLDOMNodePtr  ann(GetDiv(fbw_body,ndoc,L"annotation",3,indentation,analysisSnapshot && (!normalizeDetached || recoveryReadOnly),&annotationPresent));

  // fetch history
  MSXML2::IXMLDOMNodePtr  hist(GetDiv(fbw_body,ndoc,L"history",3,indentation,analysisSnapshot && (!normalizeDetached || recoveryReadOnly)));

  markTableSerializationPhase(L"annotation-history-complete", L"T315");
  markTableSerializationPhase(L"description-start", L"T316");
  // fetch description
  CComDispatchDriver	body(m_editor.Script());
  CComVariant xmlDocument(ndoc.GetInterfacePtr());
  CComVariant		    args[4];
  args[0]=annotationPresent;
  if (hist)
    args[1]=hist.GetInterfacePtr();
  if (ann)
    args[2]=ann.GetInterfacePtr();
  args[3]=xmlDocument;

  CheckError(body.InvokeN(analysisSnapshot ? L"GetDescForAnalysis" : L"GetDesc",args,_countof(args)));
  // These local snapshots correspond to the portions already serialized.
  // Later script callbacks must not turn newer live data into a savepoint.
  const bool capturedDescription = serializedDescription && CaptureDescriptionState(*serializedDescription, true);
  markTableSerializationPhase(L"description-complete", L"T317");

  // fetch body elements
  markTableSerializationPhase(L"get-bodies-start", L"T318");
	GetBodies(fbw_body, ndoc, targetType, normalizeVisualDom || cloneForRecovery, indentation);
	if (targetType == FictionBookFileType::Fb2 && (normalizeVisualDom || normalizeDetached))
		EnsureMinimalFb2Body(ndoc);
  markTableSerializationPhase(L"get-bodies-complete", L"T319");
  if (capturedSerializedState) *capturedSerializedState = capturedDescription && serializedBody && CaptureBodyHtml(*serializedBody);
	if (analysisSnapshot && GetDiagnosticFaultInjection() == L"drop-serialized-row-during-analysis")
	{
		MSXML2::IXMLDOMNodePtr row(ndoc->selectSingleNode(L"/fb:FictionBook/fb:body//fb:table/fb:tr"));
		if (row && row->parentNode) row->parentNode->removeChild(row);
	}

  markTableSerializationPhase(L"serialized-snapshot-start", L"T320");
  const TableSnapshot serializedTables = SnapshotSerializedTables(ndoc, ann != NULL, hist != NULL, tablesBeforeNormalize);
  markTableSerializationPhase(L"serialized-snapshot-complete", L"T321");
  if (!serializedTables.Matches(tablesBeforeNormalize))
  {
    if (!analysisSnapshot) m_serialization_unsafe = true;
	CString difference(L"native table lost during CreateDOM; "); difference += serializedTables.Difference(tablesBeforeNormalize);
	if (analysisError) *analysisError = CString(L"D225: ") + difference;
    StartupTrace::HResult(L"document", L"D225", E_FAIL, difference);
    _com_issue_error(E_FAIL);
  }

  // fetch binaries
  markTableSerializationPhase(L"get-binaries-start", L"T322");
  // Bytes remain authoritative in MSHTML. A metadata reconciliation failure
  // must not prevent the established production serialization fallback.
  try { ReconcileBinaryStore(); } catch (...) { m_binaryStore.Invalidate(); }
  CheckError(body.Invoke1(L"GetBinaries",&xmlDocument));
  markTableSerializationPhase(L"get-binaries-complete", L"T323");

	if (compactBinaries)
	{
		markTableSerializationPhase(L"compact-binaries-start", L"T324");
		CompactBinaryTextContent(ndoc);
		markTableSerializationPhase(L"compact-binaries-complete", L"T325");
	}

	markTableSerializationPhase(L"complete", L"T326");

  markTableSerializationPhase(L"restore-comments-start", L"T327");
  CComVariant commentError;
  CheckError(body.Invoke1(L"RestoreEditorXmlComments", &xmlDocument, &commentError));
  if (commentError.vt == VT_BSTR && ::SysStringLen(commentError.bstrVal) != 0)
  {
    CString message = FbeLoadRuntimeStringByKey(L"fbe.error.xml_comment_anchor",
      L"Could not determine where to preserve an XML comment.");
    message += L" ";
    message += commentError.bstrVal;
    if (analysisError) *analysisError = message;
    StartupTrace::HResult(L"document", L"D227", E_FAIL, message);
    CComPtr<ICreateErrorInfo> details;
    CComPtr<IErrorInfo> info;
    if (SUCCEEDED(::CreateErrorInfo(&details)))
    {
      details->SetDescription(CComBSTR(message));
      details.QueryInterface(&info);
    }
    throw _com_error(E_FAIL, info.Detach());
  }
  markTableSerializationPhase(L"restore-comments-complete", L"T328");
  indentation.Append(root,ndoc,0);
  return ndoc;
}
catch (const CAtlException& error) {
  StartupTrace::HResult(L"table-profile", L"T305", error.m_hr, L"XML snapshot allocation or ATL failure");
  _com_issue_error(error.m_hr);
}
catch (const std::bad_alloc&) {
  StartupTrace::HResult(L"table-profile", L"T305", E_OUTOFMEMORY, L"XML snapshot allocation failed");
  _com_issue_error(E_OUTOFMEMORY);
}

bool Doc::CheckVisualNestingForConversion(bool nativeNestingProved, SourceCanonicalProof* sourceProof)
{
    // Inspect the live tree without modifying it. A paragraph under another
    // paragraph or inline element cannot be safely normalized for #72.
    try {
        CComVariant unsafeSource;
        CheckError(InvokeFunc(L"apiHasUnsafeSourceStructure", NULL, 0, unsafeSource, true));
        if (unsafeSource.vt != VT_BOOL || unsafeSource.boolVal != VARIANT_FALSE) _com_issue_error(E_INVALIDARG);
        if (nativeNestingProved) return true;
        MSHTML::IHTMLDocument2Ptr document(m_editor.Document());
        MSHTML::IHTMLElementPtr root(document ? MSHTML::IHTMLDocument3Ptr(document)->getElementById(L"fbw_body") : NULL);
        if (!root) _com_issue_error(E_FAIL);
        if (sourceProof) {
            *sourceProof = {};
            const long version = m_editor.GetVersionNumber();
            // Canonical structure proves the same paragraph ancestry invariant.
            // Do not retain the proof outside this synchronous Source transition.
            if (m_file_type == FictionBookFileType::Fb2 && SourceNormalizationProofEnabled() && version >= 0 &&
                root->parentElement == document->body && !_bstr_t(root->className).length()) {
                const bool canonical = HasCanonicalNormalizationTree(root);
                if (m_editor.GetVersionNumber() == version) {
                    sourceProof->root = root;
                    sourceProof->version = version;
                    sourceProof->canonical = canonical;
                    if (canonical) {
                        StartupTrace::Event(L"normalization", L"T330", L"Source nesting and canonical structure jointly proved");
                        return true;
                    }
                }
            }
        }
        MSHTML::IHTMLElementCollectionPtr paragraphs(MSHTML::IHTMLElement2Ptr(root)->getElementsByTagName(L"P"));
        if (!paragraphs) _com_issue_error(E_FAIL);
        const long version = m_editor.GetVersionNumber();
        const long paragraphCount = paragraphs->length;
        MSHTML::IHTMLElementPtr previousParent;
        for (long i = 0; i < paragraphCount; ++i) {
            MSHTML::IHTMLElementPtr paragraph(paragraphs->item(_variant_t(i), _variant_t()));
            if (!paragraph) _com_issue_error(E_FAIL);
            MSHTML::IHTMLElementPtr parent(paragraph->parentElement);
            // Adjacent paragraphs with the same parent share every checked ancestor.
            if (version >= 0 && parent == previousParent) continue;
            previousParent = parent;
            for (; parent && parent != root; parent = parent->parentElement) {
                const _bstr_t tag(parent->tagName);
                if (U::scmp(tag, L"P") == 0 || U::scmp(tag, L"STRONG") == 0 ||
                    U::scmp(tag, L"EM") == 0 || U::scmp(tag, L"SUB") == 0 ||
                    U::scmp(tag, L"SUP") == 0 || U::scmp(tag, L"SPAN") == 0 ||
                    U::scmp(tag, L"A") == 0 || U::scmp(tag, L"STRIKE") == 0)
                    _com_issue_error(E_INVALIDARG);
            }
        }
        if (version >= 0 && m_editor.GetVersionNumber() != version) _com_issue_error(E_FAIL);
        return true;
    } catch (const _com_error&) {
        const CString message(FbeLoadRuntimeStringByKey(L"fbe.document.unsafe_nesting",
            L"Cannot convert this document safely: it contains unsupported structure or link attributes. The document was not changed."));
        ::SendMessage(m_frame, AU::WM_SETSTATUSTEXT, 0, reinterpret_cast<LPARAM>(static_cast<LPCWSTR>(message)));
        ::MessageBeep(MB_ICONERROR);
        return false;
    }
}

MSXML2::IXMLDOMDocument2Ptr Doc::CreateDOM(const CString& encoding, bool compactBinaries, bool normalizeLiveLinks, const SourceCanonicalProof* sourceProof)
{
    FBE_BINARY_DIAG_SCOPE(Serialization);
	CString trace;
	trace.Format(L"X100 CreateDOM started: encoding=%s, compact-binaries=%d",
		(const wchar_t*)encoding, compactBinaries ? 1 : 0);
	StartupTrace::Event(L"xml", L"X100", trace);
	try
	{
		MSXML2::IXMLDOMDocument2Ptr result(CreateDOMImp(encoding, compactBinaries,
			m_file_type, true, false, NULL, normalizeLiveLinks, false, nullptr, nullptr, nullptr, false, sourceProof));
		StartupTrace::Event(L"xml", L"X190", L"CreateDOM completed");
		return result;
	}
	catch (_com_error& e)
	{
		StartupTrace::HResult(L"com", L"X191", e.Error(), L"CreateDOM");
		StartupTrace::Event(L"com", L"X192", trace);
		// A benchmark/test process has no user to dismiss a modal COM dialog.
		// The caller writes the phase and HRESULT to its flushed report instead.
		if (AU::_ARGS.source_memory_benchmark_path.IsEmpty())
			U::ReportError(e);
	}

	return NULL;
}

MSXML2::IXMLDOMDocument2Ptr Doc::CreateDOMForAnalysis(CString* errorMessage)
{
	if (errorMessage) errorMessage->Empty();
	try { return CreateDOMImp(m_encoding, false, m_file_type, false, true, errorMessage); }
	catch (const _com_error& error)
	{
		if (errorMessage && errorMessage->IsEmpty()) errorMessage->Format(L"XML snapshot failed (HRESULT 0x%08lX).", static_cast<unsigned long>(error.Error()));
		return NULL;
	}
}

MSXML2::IXMLDOMDocument2Ptr Doc::CreateScriptingSnapshot(const CString& encoding, CString& errorMessage)
{
	if (m_serialization_unsafe) _com_issue_error(E_FAIL);
	// The analysis branch uses detached XML, GetDescForAnalysis and the same
	// native/serialized table guard, without normalizing the live visual DOM.
	return CreateDOMImp(encoding, true, m_file_type, false, true, &errorMessage);
}

static void FlushRecoveryFile(const CString& temporaryFile)
{
	HANDLE temporaryHandle = ::CreateFile(temporaryFile, GENERIC_WRITE, FILE_SHARE_READ,
		NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (temporaryHandle == INVALID_HANDLE_VALUE)
		throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));

	const BOOL flushed = ::FlushFileBuffers(temporaryHandle);
	const DWORD flushError = flushed ? ERROR_SUCCESS : ::GetLastError();
	::CloseHandle(temporaryHandle);
	if (!flushed)
		throw _com_error(HRESULT_FROM_WIN32(flushError));

}

static void CommitSavedFile(const CString& temporaryFile, const CString& destinationFile, bool createBackupFile, bool* preserveTemporaryFileOnFailure)
{
	const bool existed = ::GetFileAttributes(destinationFile) != INVALID_FILE_ATTRIBUTES;
	FbeBackupFileCommit::CommitSavedFile(temporaryFile, destinationFile, createBackupFile, ::ReplaceFileW, preserveTemporaryFileOnFailure);
	const CString backupFile = destinationFile + L".bak";
	TraceDocumentEvent(existed ? L"D211" : L"D210", existed && createBackupFile ? L"book save backup created" : L"book save replacing existing file",
		existed && createBackupFile ? backupFile : destinationFile);
}

static CString CreateTemporaryFileName(const CString& directory, const wchar_t* prefix)
{
	wchar_t temporaryPath[MAX_PATH] = {};
	if (::GetTempFileName(directory, prefix, 0, temporaryPath) == 0)
		throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));
	return CString(temporaryPath);
}
bool  Doc::SaveToFile(const CString& filename,bool fValidateOnly,
		      int *errline,int *errcol,bool reportAccessDenied, bool *contentChangedAfterSerialization,
		      _bstr_t* verifiedBody, CString* verifiedDescription)
{
    FBE_TRACE_ZONE("FB2.SaveFile");
    FBE_BINARY_DIAG_SCOPE(Save);
	StartupTrace::ScopedOperation operation(fValidateOnly ? StartupTrace::Operation::Validate : StartupTrace::Operation::None);
	if (m_serialization_unsafe)
	{
		m_last_save_error = E_FAIL;
		StartupTrace::HResult(L"document", L"D226", E_FAIL, L"save blocked after table serialization failure");
		return false;
	}
	m_last_save_error = S_OK;
	const FictionBookFileType targetType = ResolveFictionBookTargetType(filename, m_filename);
    _bstr_t serializedBody;
    CString serializedDescription;
    bool capturedSerializedState = false;
    if (contentChangedAfterSerialization) *contentChangedAfterSerialization = true;
	CString trace;
	trace.Format(L"%s; file-present=%d", fValidateOnly ? L"book validation started" : L"book save started",
		filename.IsEmpty() ? 0 : 1);
	StartupTrace::Event(L"document", L"D200", trace);
  try {
    MSXML2::IXMLDOMSchemaCollection2Ptr	scol;

    // create a SAX reader
    MSXML2::ISAXXMLReaderPtr	  rdr;
    CheckError(rdr.CreateInstance(L"Msxml2.SAXXMLReader.6.0"));

    ConfigureFictionBookSaxReader(rdr, targetType, scol);

    // create an error handler
    CComObject<SAXErrorHandler>	  *ehp;
    CheckError(CComObject<SAXErrorHandler>::CreateInstance(&ehp));
    CComPtr<CComObject<SAXErrorHandler> > eh(ehp);
    rdr->putErrorHandler(eh);

    // construct the document
	MSXML2::IXMLDOMDocument2Ptr	ndoc;
	m_save_transaction_active = true;
	try {
		ndoc = CreateDOMImp(EffectiveSaveEncoding(), true, targetType,
            true, false, NULL, true, false,
            contentChangedAfterSerialization ? &serializedBody : NULL,
            contentChangedAfterSerialization ? &serializedDescription : NULL,
            contentChangedAfterSerialization ? &capturedSerializedState : NULL);
	}
	catch (...) {
		m_save_transaction_active = false;
		throw;
	}
	m_save_transaction_active = false;

    struct TemporarySaveFile {
      CString path;
      bool preserve = false;
      ~TemporarySaveFile() { if (!preserve && !path.IsEmpty()) ::DeleteFileW(path); }
    } temporary;
    const bool traceSave = StartupTrace::Enabled();
    auto runSavePhase = [&](const wchar_t* begin, const wchar_t* end, auto phase) {
      if (!traceSave) return phase();
      StartupTrace::Event(L"document", begin, L"");
      const auto started = std::chrono::steady_clock::now();
      const HRESULT result = phase();
      const auto duration = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - started).count();
      CString timing;
      timing.Format(L"duration-us=%I64d", static_cast<LONGLONG>(duration));
      StartupTrace::HResult(L"document", end, result, timing);
      return result;
    };
    auto writeTemporary = [&] {
      const int separator = filename.ReverseFind(L'\\');
      const CString directory = separator < 0 ? CString(L".\\") : filename.Left(separator);
      temporary.path = CreateTemporaryFileName(directory, L"fbe");
      const HRESULT saved = runSavePhase(L"D214", L"D215", [&] {
        return ndoc->raw_save(_variant_t(temporary.path.GetString()));
      });
      if (FAILED(saved)) _com_issue_errorex(saved, ndoc, __uuidof(ndoc));
    };
    wchar_t validationSetting[2] = {};
    const bool compareValidation = RuntimeTests::IsScenario(L"large-text-workload") &&
      ::GetEnvironmentVariableW(L"FBE_PHASE_D_SAVE_VALIDATION_FILE", validationSetting, _countof(validationSetting)) == 1 &&
      (validationSetting[0] == L'0' || validationSetting[0] == L'1');
    const bool validateTemporary = !fValidateOnly && targetType == FictionBookFileType::Fb2 &&
      (compareValidation ? validationSetting[0] == L'1' : SaveUnderMemoryPressure());
    if (validateTemporary) {
      writeTemporary();
      ndoc.Release();
    }

    const HRESULT hr = runSavePhase(L"D212", L"D213", [&] {
      if (validateTemporary) return ParseSaveValidationFile(rdr, temporary.path);
      IStreamPtr input(ndoc);
      return rdr->raw_parse(_variant_t(static_cast<IUnknown*>(input.GetInterfacePtr())));
    });
    bool bErrSave = false;
	if (FAILED(hr)) {
      if (!eh->m_msg.IsEmpty()) {
	// record error position
	if (errline)
	  *errline=eh->m_line;
	if (errcol)
	  *errcol=eh->m_col;
	if (fValidateOnly)
	  ::MessageBeep(MB_ICONERROR);
	else
	{
	  if(IDYES == U::MessageBox(MB_YESNO|MB_DEFBUTTON2|MB_ICONERROR, IDS_VALIDATION_FAIL_CPT, IDS_VALIDATION_FAIL_MSG, static_cast<LPCWSTR>(eh->m_msg)))
	  {
			bErrSave = true;
			goto forcesave;
	  }
	}
	::SendMessage(m_frame,AU::WM_SETSTATUSTEXT,0,
	  (LPARAM)(const TCHAR *)eh->m_msg);
      } else
	U::ReportError(hr);
	  CString validationTrace;
	  validationTrace.Format(L"%s: строка=%ld, столбец=%ld",
		fValidateOnly ? L"book validation started" : L"book save started",
		eh->m_line, eh->m_col);
	  StartupTrace::Warning(L"document", L"D220", validationTrace);
      return false;
    }

	if (targetType == FictionBookFileType::Fbd)
	{
		CString structuralError;
		if (!ValidateFbdDocumentStructure(ndoc, &structuralError))
			return ReportFbdStructureValidationFailure(m_frame, structuralError, errline, errcol);
	}

	if (fValidateOnly)
	{
		CString status = targetType == FictionBookFileType::Fbd
			? FbeLoadRuntimeStringByKey(L"fbe.status.fbd.validation_not_applicable",
				L"FBD structure is valid; full FB2 schema validation does not apply.")
			: FbeLoadRuntimeString(IDS_SB_NO_ERR);
		::SendMessage(m_frame,AU::WM_SETSTATUSTEXT, 0, (LPARAM)(const wchar_t *)status);
		::MessageBeep(MB_OK);
		StartupTrace::Event(L"document", L"D221", L"book validation completed without errors");
		operation.Succeeded();
		return true;
    }

forcesave:
    if (temporary.path.IsEmpty()) writeTemporary();
    CommitSavedFile(temporary.path, filename, _Settings.GetCreateBackupFile(), &temporary.preserve);
    temporary.preserve = true;

	if(bErrSave) {// Modification by Pilgrim
		CString mes("Document saved with errors: ");
		mes+=(const TCHAR *)eh->m_msg;
		::SendMessage(m_frame,AU::WM_SETSTATUSTEXT,0,
			(LPARAM)(const TCHAR *)mes);
		::MessageBeep(MB_OK);
	}
	else
	{
		wchar_t status[MAX_LOAD_STRING + 1];
		FbeLoadString(_Module.GetResourceInstance(), IDS_SB_SAVED_NO_ERR, status, MAX_LOAD_STRING);
		::SendMessage(m_frame,AU::WM_SETSTATUSTEXT, 0, (LPARAM)status);
		::MessageBeep(MB_OK);
	}

	m_encoding = EffectiveSaveEncoding();
	StartupTrace::Event(L"document", L"D222", L"book save completed");
  }
  catch (_com_error& e) {
	StartupTrace::Error(L"document", L"D223", fValidateOnly ? L"book validation started" : L"book save started");
	m_last_save_error = e.Error();
	if (m_serialization_unsafe && !GetDiagnosticFaultInjection().IsEmpty())
	{
		// Fault injection is non-interactive so the pipeline test can assert
		// fail-closed behaviour without dismissing a production error dialog.
		::SendMessage(m_frame, AU::WM_SETSTATUSTEXT, 0,
			(LPARAM)L"Saving is disabled because table serialization changed the document.");
		return false;
	}
	if (reportAccessDenied || (e.Error() != E_ACCESSDENIED && HRESULT_CODE(e.Error()) != ERROR_ACCESS_DENIED))
		U::ReportError(e);
    return false;
  }

  if (contentChangedAfterSerialization) {
    // The file is already committed. Failure to allocate optional verification
    // snapshots must leave the live document dirty, while returning save success.
    try {
      if (GetDiagnosticFaultInjection() == L"post-save-checkpoint-atl-oom")
        throw CAtlException(E_OUTOFMEMORY);
      _bstr_t currentBody;
      CString currentDescription;
      if (capturedSerializedState && CaptureBodyHtml(currentBody) &&
          CaptureDescriptionState(currentDescription, true) &&
          SameCapturedBodyHtml(currentBody, serializedBody) && currentDescription == serializedDescription) {
        if (verifiedBody) *verifiedBody = serializedBody;
        if (verifiedDescription) *verifiedDescription = serializedDescription;
        *contentChangedAfterSerialization = false;
      }
    } catch (const CAtlException& error) {
      TracePostCommitSavepointFailure(error.m_hr);
    } catch (const std::bad_alloc&) {
      TracePostCommitSavepointFailure(E_OUTOFMEMORY);
    }
  }
  operation.Succeeded();
  return true;
}

Doc::RecoveryDocumentSnapshot Doc::CaptureRecoveryState()
{
    ReconcileBinaryStore();
    if (StartupTrace::Enabled()) StartupTrace::Event(L"recovery", L"R115", L"reconciled binary store");
    RecoveryDocumentSnapshot snapshot;
    if (!CaptureBodyHtml(snapshot.body)) _com_issue_error(E_FAIL);
    if (StartupTrace::Enabled()) StartupTrace::Event(L"recovery", L"R116", L"captured Body HTML");
    if (!CaptureDescriptionState(snapshot.description)) _com_issue_error(E_FAIL);
    if (StartupTrace::Enabled()) StartupTrace::Event(L"recovery", L"R117", L"captured Description state");
    snapshot.binaryRevision = m_binaryStore.payloads.Revision();
    snapshot.version = m_editor.GetVersionNumber();
    return snapshot;
}

void Doc::BuildRecoveryDocument(RecoveryDocumentSnapshot& snapshot, FictionBookFileType targetType, bool freeThreaded)
{
    snapshot.document = CreateDOMImp(
        EffectiveSaveEncoding(), true,
        targetType, false, true, nullptr, true, true, nullptr, nullptr, nullptr, freeThreaded);
    if (!snapshot.document) _com_issue_error(E_FAIL);
}

Doc::RecoveryDocumentSnapshot Doc::CaptureRecoveryDocument(FictionBookFileType targetType, bool freeThreaded)
{
    auto snapshot = CaptureRecoveryState();
    BuildRecoveryDocument(snapshot, targetType, freeThreaded);
    if (m_editor.GetVersionNumber() != snapshot.version) _com_issue_error(E_FAIL);
    return snapshot;
}

bool Doc::RecoveryStateVersionMatches(const RecoveryDocumentSnapshot& snapshot)
{
    return m_editor.GetVersionNumber() == snapshot.version && !m_binaryStore.Dirty() &&
        m_binaryStore.payloads.Revision() == snapshot.binaryRevision;
}

bool Doc::RecoveryDocumentMatches(const RecoveryDocumentSnapshot& snapshot)
{
    if (!RecoveryStateVersionMatches(snapshot)) return false;
    _bstr_t body;
    CString description;
    if (!CaptureBodyHtml(body)) return false;
    if (StartupTrace::Enabled()) StartupTrace::Event(L"recovery", L"R118", L"recaptured Body HTML");
    if (!CaptureDescriptionState(description)) return false;
    if (StartupTrace::Enabled()) StartupTrace::Event(L"recovery", L"R119", L"recaptured Description state");
    return SameCapturedBodyHtml(body, snapshot.body) && description == snapshot.description && RecoveryStateVersionMatches(snapshot);
}

static void ValidateRecoveryDocument(const MSXML2::IXMLDOMDocument2Ptr& document, FictionBookFileType targetType,
    const CString* workerSchemaPath = nullptr, const CString* temporaryFile = nullptr)
{
    MSXML2::ISAXXMLReaderPtr reader;
    CheckError(reader.CreateInstance(L"Msxml2.SAXXMLReader.6.0"));
    MSXML2::IXMLDOMSchemaCollection2Ptr schemas;
    ConfigureFictionBookSaxReader(reader, targetType, schemas, workerSchemaPath);
    if (temporaryFile) {
        CheckError(ParseSaveValidationFile(reader, *temporaryFile));
        return;
    }
    IStreamPtr input(document);
    if (!input) _com_issue_error(E_NOINTERFACE);
    CheckError(reader->raw_parse(_variant_t(static_cast<IUnknown*>(input.GetInterfacePtr()))));
    if (targetType == FictionBookFileType::Fbd && !ValidateFbdDocumentStructure(document, nullptr))
        _com_issue_error(E_FAIL);
}

static void SerializeRecoveryDocument(const MSXML2::IXMLDOMDocument2Ptr& document,
    const CString& destination, CString& temporaryFile)
{
    const int separator = destination.ReverseFind(L'\\');
    const CString directory = separator < 0 ? CString(L".\\") : destination.Left(separator);
    temporaryFile = CreateTemporaryFileName(directory, L"fbr");
    const HRESULT saved = document->raw_save(_variant_t(temporaryFile.GetString()));
    if (FAILED(saved)) _com_issue_errorex(saved, document, __uuidof(document));
}

MSXML2::IXMLDOMDocument2Ptr Doc::PrepareBackgroundRecovery(const CString& filename, FictionBookFileType& type)
{
    if (RecoverySnapshotInProgress()) return nullptr;
    struct Guard {
        bool& active;
        ~Guard() { active = false; }
    } guard{m_recoverySnapshotInProgress};
    m_recoverySnapshotInProgress = true;
    const bool profiling = StartupTrace::Enabled();
    const auto started = profiling ? ::GetTickCount64() : 0;
    auto mark = [&](const wchar_t* phase) {
        if (!profiling) return;
        CString detail;
        detail.Format(L"background preparation phase=%s; elapsed-ms=%I64u", phase, ::GetTickCount64() - started);
        StartupTrace::Event(L"recovery", L"R114", detail);
    };
    mark(L"start");
    type = ResolveFictionBookTargetType(filename, m_filename);
    try {
        const auto snapshot = CaptureRecoveryDocument(type, true);
        mark(L"captured-detached-document");
        if (!RecoveryDocumentMatches(snapshot)) {
            StartupTrace::HResult(L"recovery", L"R113", E_FAIL, L"background-verify-live-state");
            return nullptr;
        }
        mark(L"verified-live-state");
        return snapshot.document;
    } catch (const _com_error& error) {
        StartupTrace::HResult(L"recovery", L"R113", error.Error(), L"background-capture");
        throw;
    }
}

// The preparation object is owned by the UI thread until verified. No live
// MSHTML or document pointers cross into the recovery worker.
struct Doc::BackgroundRecoveryPreparation
{
    RecoveryDocumentSnapshot snapshot;
    FictionBookFileType type = FictionBookFileType::Unknown;
};

namespace {
struct RecoveryPreparationGuard
{
    explicit RecoveryPreparationGuard(bool& value) : active(value) { active = true; }
    ~RecoveryPreparationGuard() { active = false; }
    bool& active;
};
}

std::shared_ptr<Doc::BackgroundRecoveryPreparation> Doc::CaptureBackgroundRecoveryPreparation(const CString& filename, FictionBookFileType& type)
{
    if (RecoverySnapshotInProgress()) return {};
    RecoveryPreparationGuard guard(m_recoverySnapshotInProgress);
    if (StartupTrace::Enabled()) StartupTrace::Event(L"recovery", L"R114", L"staged background capture started");
    auto preparation = std::make_shared<BackgroundRecoveryPreparation>();
    type = ResolveFictionBookTargetType(filename, m_filename);
    preparation->type = type;
    preparation->snapshot = CaptureRecoveryState();
    return preparation;
}

Doc::RecoveryPreparationResult Doc::BuildBackgroundRecoveryPreparation(BackgroundRecoveryPreparation& preparation)
{
    if (RecoverySnapshotInProgress()) return RecoveryPreparationResult::Failed;
    RecoveryPreparationGuard guard(m_recoverySnapshotInProgress);
    if (!RecoveryStateVersionMatches(preparation.snapshot)) return RecoveryPreparationResult::Changed;
    if (StartupTrace::Enabled()) StartupTrace::Event(L"recovery", L"R134", L"staged background conversion started");
    try {
        BuildRecoveryDocument(preparation.snapshot, preparation.type, true);
    } catch (const _com_error&) {
        if (!RecoveryStateVersionMatches(preparation.snapshot)) return RecoveryPreparationResult::Changed;
        throw;
    }
    return RecoveryStateVersionMatches(preparation.snapshot) ? RecoveryPreparationResult::Ready : RecoveryPreparationResult::Changed;
}

Doc::RecoveryPreparationResult Doc::VerifyBackgroundRecoveryPreparation(BackgroundRecoveryPreparation& preparation,
    MSXML2::IXMLDOMDocument2Ptr& document)
{
    if (RecoverySnapshotInProgress()) return RecoveryPreparationResult::Failed;
    RecoveryPreparationGuard guard(m_recoverySnapshotInProgress);
    if (StartupTrace::Enabled()) StartupTrace::Event(L"recovery", L"R135", L"staged background live-state verification started");
    if (!RecoveryDocumentMatches(preparation.snapshot)) return RecoveryPreparationResult::Changed;
    document = preparation.snapshot.document;
    return document ? RecoveryPreparationResult::Ready : RecoveryPreparationResult::Failed;
}

bool Doc::WriteBackgroundRecovery(MSXML2::IXMLDOMDocument2Ptr& document, FictionBookFileType type,
    const CString& schemaPath, const CString& destination, CString& temporaryFile)
{
    const wchar_t* stage = L"background-validate-dom";
    try {
        if (type == FictionBookFileType::Fb2 &&
            (SaveUnderMemoryPressure() || RuntimeTests::IsScenario(L"archive-recovery-create"))) {
            stage = L"background-serialize";
            SerializeRecoveryDocument(document, destination, temporaryFile);
            document.Release();
            stage = L"background-validate-file";
            ValidateRecoveryDocument(document, type, &schemaPath, &temporaryFile);
        } else {
            ValidateRecoveryDocument(document, type, &schemaPath);
            stage = L"background-serialize";
            SerializeRecoveryDocument(document, destination, temporaryFile);
        }
        stage = L"background-flush";
        FlushRecoveryFile(temporaryFile);
        return true;
    } catch (const _com_error& error) {
        StartupTrace::HResult(L"recovery", L"R113", error.Error(), stage);
    } catch (const CAtlException& error) {
        StartupTrace::HResult(L"recovery", L"R113", error.m_hr, stage);
    } catch (const std::bad_alloc&) {
        StartupTrace::HResult(L"recovery", L"R113", E_OUTOFMEMORY, stage);
    } catch (...) {
        StartupTrace::HResult(L"recovery", L"R113", E_FAIL, stage);
    }
    return false;
}

bool Doc::SaveRecoveryCopy(const CString& filename)
{
    // Standalone snapshots (including the diagnostic workload) have no
    // archive sidecar. Retain the original atomic publication semantics.
    return SaveRecoveryCopy(filename, [](const CString& temporary, const CString& destination) {
        return ::MoveFileExW(temporary, destination,
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
    });
}

bool Doc::SaveRecoveryCopy(const CString& filename,
    const std::function<bool(const CString&, const CString&)>& commit)
{
	if (m_recoverySnapshotInProgress) return false;
    struct SnapshotGuard { bool& active; explicit SnapshotGuard(bool& value) : active(value) { active = true; } ~SnapshotGuard() { active = false; } } guard(m_recoverySnapshotInProgress);
	CString temporaryFile;
	TraceRecoveryEvent(L"R110", L"Автосохранение начато", filename);
    const wchar_t* stage = L"capture";
	try
	{
        const FictionBookFileType targetType = ResolveFictionBookTargetType(filename, m_filename);
        auto snapshot = CaptureRecoveryDocument(targetType, false);
        if (targetType == FictionBookFileType::Fb2 && SaveUnderMemoryPressure()) {
            // Validate the private file after releasing the DOM. Keep the
            // live-state guard and previous recovery snapshot until commit.
            stage = L"serialize";
            SerializeRecoveryDocument(snapshot.document, filename, temporaryFile);
            snapshot.document.Release();
            stage = L"validate-file";
            ValidateRecoveryDocument(snapshot.document, targetType, nullptr, &temporaryFile);
        } else {
            stage = L"validate-dom";
            ValidateRecoveryDocument(snapshot.document, targetType);
            stage = L"serialize";
            SerializeRecoveryDocument(snapshot.document, filename, temporaryFile);
            snapshot.document.Release();
        }
        stage = L"verify-live-state";
        if (!RecoveryDocumentMatches(snapshot))
            _com_issue_error(E_FAIL);
        stage = L"flush";
        FlushRecoveryFile(temporaryFile);
        stage = L"commit";
        if (!commit(temporaryFile, filename)) _com_issue_error(E_FAIL);
		TraceRecoveryEvent(L"R111", L"Автосохранение завершено", filename);
		return true;
	}
	catch (const _com_error& error)
	{
        StartupTrace::HResult(L"recovery", L"R113", error.Error(), stage);
	}
	catch (const CAtlException& error)
	{
        StartupTrace::HResult(L"recovery", L"R113", error.m_hr, stage);
	}
	catch (const std::bad_alloc&)
	{
        StartupTrace::HResult(L"recovery", L"R113", E_OUTOFMEMORY, stage);
	}
	catch (...)
	{
        StartupTrace::HResult(L"recovery", L"R113", E_FAIL, stage);
	}
    if (!temporaryFile.IsEmpty()) ::DeleteFile(temporaryFile);
	TraceRecoveryEvent(L"R112", L"Автосохранение завершилось ошибкой", filename);
	return false;
}

struct BodyEditorColors
{
	DWORD foreground;
	DWORD background;
};

static BodyEditorColors ResolveBodyEditorColors()
{
	const DWORD configuredForeground = _Settings.GetColorFG();
	const DWORD configuredBackground = _Settings.GetColorBG();
	const EditorBackgroundColors resolved = EditorBackgrounds::ResolveBodyColors(configuredForeground, configuredBackground,
		_Settings.GetEditorBackgroundKind(), _Settings.GetEditorBackgroundId(), IsHighContrastEnabled());
	return { resolved.foreground, resolved.background };
}

static CString CssColor(COLORREF color)
{
	CString value;
	value.Format(L"#%02X%02X%02X", GetRValue(color), GetGValue(color), GetBValue(color));
	return value;
}

static void ApplyRuntimeBodyColors(MSHTML::IHTMLDocument2Ptr document)
{
	if (!document) return;
	MSHTML::IHTMLDocument3Ptr document3(document);
	if (!document3) return;
	MSHTML::IHTMLElementPtr style(document3->getElementById(L"fbe-runtime-body-colors"));
	if (!style)
	{
		MSHTML::IHTMLElementPtr head(document->createElement(L"STYLE"));
		MSHTML::IHTMLElementCollectionPtr heads(document3->getElementsByTagName(L"HEAD"));
		if (!head || !heads || heads->length == 0) return;
		head->id = L"fbe-runtime-body-colors";
		MSHTML::IHTMLDOMNodePtr headNode(heads->item(_variant_t(0), _variant_t()));
		if (!headNode) return;
		headNode->appendChild(MSHTML::IHTMLDOMNodePtr(head));
		style = head;
	}
	MSHTML::IHTMLStyleElementPtr styleElement(style);
	MSHTML::IHTMLStyleSheetPtr sheet(styleElement ? styleElement->styleSheet : NULL);
	if (!sheet) return;
	const BodyEditorColors colors = ResolveBodyEditorColors();
	const CString foreground = CssColor(static_cast<COLORREF>(colors.foreground));
	const CString background = CssColor(static_cast<COLORREF>(colors.background));
	CString css;
	if (IsHighContrastEnabled())
		css.Format(L"body{color:%s !important;background-color:%s !important;background-image:none !important;}",
			static_cast<LPCWSTR>(foreground), static_cast<LPCWSTR>(background));
	else {
		const bool linked = !_Settings.GetComplexAppearanceId(ComplexAppearanceComponent::Body).IsEmpty();
		const wchar_t* priority = linked ? L" !important" : L"";
		css.Format(L"body{color:%s%s;background-color:%s%s;}",
			static_cast<LPCWSTR>(foreground), priority, static_cast<LPCWSTR>(background), priority);
	}
	CString face = _Settings.GetFont();
	if(face != _Settings.GetStoredFont()) {
		face.Replace(L"\\", L"\\\\");
		face.Replace(L"\"", L"\\\"");
		css.AppendFormat(L"body{font-family:\"%s\" !important;}", face.GetString());
	}
	const DWORD pointSize = _Settings.GetFontSize();
	if(pointSize != _Settings.GetStoredFontSize())
		css.AppendFormat(L"body{font-size:%lupt !important;}", pointSize);
	// Description follows the existing interface palette, independently of BODY.
	const CString descriptionText = CssColor(ThemeManager::TextColor());
	const CString descriptionWindow = CssColor(ThemeManager::WindowColor());
	const CString descriptionControl = CssColor(ThemeManager::ControlColor());
	const CString descriptionBorder = CssColor(ThemeManager::BorderColor());
	css.AppendFormat(L"div#fbw_desc{color:%s;background:%s;}"
		L"div#fbw_desc input,div#fbw_desc textarea,div#fbw_desc select,div#fbw_desc div.float{color:%s;background:%s;border-color:%s;}"
		L"div#fbw_desc button,div#fbw_desc .description-section-toggle{color:%s;background:%s;border-color:%s;}"
		L"div#fbw_desc fieldset{border-color:%s;}",
		descriptionText.GetString(), descriptionControl.GetString(),
		descriptionText.GetString(), descriptionWindow.GetString(), descriptionBorder.GetString(),
		descriptionText.GetString(), descriptionControl.GetString(), descriptionBorder.GetString(), descriptionBorder.GetString());
	css.AppendFormat(L"div#fbw_desc legend{color:%s;}", descriptionText.GetString());
	if (ThemeManager::IsDark() || IsHighContrastEnabled())
		css.AppendFormat(L"div#fbw_desc label,div#fbw_desc label.hl{color:%s;}", descriptionText.GetString());
	css.AppendFormat(L"div#fbw_desc .description-binary-header{background:%s;}"
		L"div#fbw_desc .description-section{background:%s;}"
		L"div#fbw_desc input[readonly],div#fbw_desc select option{color:%s;background:%s;}",
		descriptionControl.GetString(), descriptionWindow.GetString(), descriptionText.GetString(), descriptionWindow.GetString());
	css.AppendFormat(L"div#fbw_desc .description-cover-preview,div#fbw_desc .description-binary-thumbnail,div#fbw_desc #fullImg,div#fbw_desc #prevImg{border-color:%s;background:%s;}", descriptionBorder.GetString(), descriptionWindow.GetString());
	css.AppendFormat(L"div#fbw_desc input:disabled,div#fbw_desc button:disabled{color:%s;}"
		L"div#fbw_desc button:hover{background:%s;}"
		L"div#fbw_desc input:focus,div#fbw_desc select:focus,div#fbw_desc textarea:focus,div#fbw_desc button:focus{outline-color:%s;}"
		L"div#fbw_desc .description-invalid{border-color:%s;}div#fbw_desc .description-validation{color:%s;}",
		CssColor(ThemeManager::DisabledTextColor()).GetString(), CssColor(ThemeManager::HoverColor()).GetString(),
		CssColor(ThemeManager::FocusColor()).GetString(), CssColor(ThemeManager::WarningColor()).GetString(),
		CssColor(ThemeManager::WarningColor()).GetString());
	// The same alpha artwork has a neutral variant for each interface palette.
	sheet->cssText = static_cast<LPCWSTR>(css);
}

static COLORREF BlendBodyColors(COLORREF background, COLORREF foreground, int foregroundPercent)
{
	const int backgroundPercent = 100 - foregroundPercent;
	return RGB((GetRValue(background) * backgroundPercent + GetRValue(foreground) * foregroundPercent) / 100,
		(GetGValue(background) * backgroundPercent + GetGValue(foreground) * foregroundPercent) / 100,
		(GetBValue(background) * backgroundPercent + GetBValue(foreground) * foregroundPercent) / 100);
}

static void ApplyRuntimeTableTheme(MSHTML::IHTMLDocument2Ptr document)
{
	if(!document) return;
	MSHTML::IHTMLDocument3Ptr document3(document);
	if(!document3) return;
	const BodyEditorColors body = ResolveBodyEditorColors();
	const COLORREF background = static_cast<COLORREF>(body.background);
	const bool darkBody = !IsHighContrastEnabled() &&
		(299 * GetRValue(background) + 587 * GetGValue(background) + 114 * GetBValue(background)) < 128000;
	MSHTML::IHTMLElementPtr style(document3->getElementById(L"fbe-runtime-dark-table-theme"));
	if(!darkBody && !style) return;
	if(!style)
	{
		MSHTML::IHTMLElementPtr head(document->createElement(L"STYLE"));
		MSHTML::IHTMLElementCollectionPtr heads(document3->getElementsByTagName(L"HEAD"));
		if(!head || !heads || heads->length == 0) return;
		head->id = L"fbe-runtime-dark-table-theme";
		MSHTML::IHTMLDOMNodePtr headNode(heads->item(_variant_t(0), _variant_t()));
		if(!headNode) return;
		headNode->appendChild(MSHTML::IHTMLDOMNodePtr(head));
		style = head;
	}
	MSHTML::IHTMLStyleElementPtr styleElement(style);
	MSHTML::IHTMLStyleSheetPtr sheet(styleElement ? styleElement->styleSheet : NULL);
	if(!sheet) return;
	if(!darkBody)
	{
		sheet->cssText = L"";
		return;
	}
	const COLORREF foreground = static_cast<COLORREF>(body.foreground);
	const CString headerBackground = CssColor(BlendBodyColors(background, foreground, 12));
	const CString border = CssColor(BlendBodyColors(background, foreground, 35));
	CString css;
	// This sheet is live-editor-only. Match the built-in table selectors, but
	// do not use !important: explicit document cell colors retain precedence.
	css.Format(L"div#fbw_body table.table{border-color:%s;}"
		L"div#fbw_body table.table th{background-color:%s;}"
		L"div#fbw_body table.table th,div#fbw_body table.table td{border-color:%s;}",
		static_cast<LPCWSTR>(border), static_cast<LPCWSTR>(headerBackground), static_cast<LPCWSTR>(border));
	sheet->cssText = static_cast<LPCWSTR>(css);
}

static void ApplyRuntimeScrollbarTheme(MSHTML::IHTMLDocument2Ptr document)
{
	if(!document) return;
	MSHTML::IHTMLDocument3Ptr document3(document);
	if(!document3) return;
	MSHTML::IHTMLElementPtr style(document3->getElementById(L"fbe-runtime-dark-scrollbar-theme"));
	if(!style)
	{
		MSHTML::IHTMLElementPtr head(document->createElement(L"STYLE"));
		MSHTML::IHTMLElementCollectionPtr heads(document3->getElementsByTagName(L"HEAD"));
		if(!head || !heads || heads->length == 0) return;
		head->id = L"fbe-runtime-dark-scrollbar-theme";
		MSHTML::IHTMLDOMNodePtr headNode(heads->item(_variant_t(0), _variant_t()));
		if(!headNode) return;
		headNode->appendChild(MSHTML::IHTMLDOMNodePtr(head));
		style = head;
	}
	MSHTML::IHTMLStyleElementPtr styleElement(style);
	MSHTML::IHTMLStyleSheetPtr sheet(styleElement ? styleElement->styleSheet : NULL);
	if(!sheet) return;
	if(!ThemeManager::IsDark() || IsHighContrastEnabled())
	{
		sheet->cssText = L"";
		return;
	}
	const CString track = CssColor(ThemeManager::ControlColor());
	const CString thumb = CssColor(ThemeManager::BorderColor());
	const CString arrows = CssColor(ThemeManager::TextColor());
	CString css;
	// MSHTML's legacy scrollbar properties are runtime CSS only.  They colour
	// the document viewport without changing fbw_body, its custom background,
	// or any serialized FB2/style data.
	css.Format(L"html,body{scrollbar-face-color:%s;scrollbar-track-color:%s;"
		L"scrollbar-arrow-color:%s;scrollbar-shadow-color:%s;scrollbar-darkshadow-color:%s;"
		L"scrollbar-highlight-color:%s;scrollbar-3dlight-color:%s;}",
		static_cast<LPCWSTR>(thumb), static_cast<LPCWSTR>(track), static_cast<LPCWSTR>(arrows),
		static_cast<LPCWSTR>(thumb), static_cast<LPCWSTR>(thumb),
		static_cast<LPCWSTR>(track), static_cast<LPCWSTR>(track));
	sheet->cssText = static_cast<LPCWSTR>(css);
}
bool Doc::SerializeToMemory(std::vector<unsigned char>& output, FictionBookFileType targetType)
{
    FBE_TRACE_ZONE("FB2.SerializeToMemory");
	output.clear();
	if (m_serialization_unsafe) return false;
	try
	{
		MSXML2::IXMLDOMDocument2Ptr document(CreateDOMImp(
			EffectiveSaveEncoding(), true, targetType));
		if (targetType == FictionBookFileType::Fbd)
		{
			CString structuralError;
			if (!ValidateFbdDocumentStructure(document, &structuralError)) return false;
		}
		IStreamPtr stream;
		CheckError(::CreateStreamOnHGlobal(NULL, TRUE, &stream));
		CheckError(document->raw_save(_variant_t(static_cast<IUnknown*>(stream))));
		STATSTG stat = {};
		CheckError(stream->Stat(&stat, STATFLAG_NONAME));
		const unsigned __int64 maximumBytes = 512ULL * 1024ULL * 1024ULL;
		if (stat.cbSize.QuadPart < 0 || static_cast<unsigned __int64>(stat.cbSize.QuadPart) > maximumBytes) return false;
		output.resize(static_cast<size_t>(stat.cbSize.QuadPart));
		LARGE_INTEGER beginning = {};
		CheckError(stream->Seek(beginning, STREAM_SEEK_SET, NULL));
		ULONG read = 0;
		if (!output.empty() && (FAILED(stream->Read(&output[0], static_cast<ULONG>(output.size()), &read)) || read != output.size())) { output.clear(); return false; }
		return true;
	}
	catch (_com_error& e) { m_last_save_error = e.Error(); U::ReportError(e); return false; }
}
bool  Doc::Save() {
  if (!m_namevalid || !BeginUserSave()) return false;
  struct Guard { Doc& doc; ~Guard() { doc.EndUserSave(); } } guard{*this};
  RecoveryBinarySnapshot before; if (!CaptureRecoveryBinaries(before)) return false;
  AU::CPersistentWaitCursor wc;
  bool changedAfterSerialization = true;
  _bstr_t verifiedBody;
  CString verifiedDescription;
  if (SaveToFile(m_filename, false, NULL, NULL, false, &changedAfterSerialization, &verifiedBody, &verifiedDescription)) {
    FinalizeNativeSave(changedAfterSerialization, verifiedBody, verifiedDescription, before);
    return true;
  }
  return false;
}

bool  Doc::Save(const CString& filename) {
  if (!BeginUserSave()) {
    m_last_save_error = HRESULT_FROM_WIN32(ERROR_BUSY);
    U::ReportError(m_last_save_error);
    return false;
  }
  struct Guard { Doc& doc; ~Guard() { doc.EndUserSave(); } } guard{*this};
  RecoveryBinarySnapshot before;
  if (!CaptureRecoveryBinaries(before) || m_serialization_unsafe) {
    m_last_save_error = HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    U::ReportError(m_last_save_error);
    return false;
  }
  // Prepare Save As metadata before committing the file so path allocation cannot
  // convert a completed save into an apparent failure.
  const FictionBookFileType targetType = DetectFictionBookFileType(filename);
  CString targetDirectory(filename);
  const BOOL hasDirectory = ::PathRemoveFileSpec(targetDirectory.GetBuffer(MAX_PATH));
  targetDirectory.ReleaseBuffer();
  AU::CPersistentWaitCursor wc;
  bool changedAfterSerialization = true;
  _bstr_t verifiedBody;
  CString verifiedDescription;
  if (SaveToFile(filename, false, NULL, NULL, true, &changedAfterSerialization, &verifiedBody, &verifiedDescription)) {
    FinalizeNativeSave(changedAfterSerialization, verifiedBody, verifiedDescription, before);
    m_filename=filename;
	m_file_type=targetType;
	if (hasDirectory && !targetDirectory.IsEmpty()) ::SetCurrentDirectoryW(targetDirectory);
    m_namevalid=true;
    return true;
  }
  return false;
}

// IDs
static const wchar_t  *AddHash(CString& tmp,const _bstr_t& id) {
  tmp = L"#";
  tmp += (const wchar_t *)id;
  return tmp;
}

static void GrabIDs(CString& tmp,CComboBox& box,MSHTML::IHTMLDOMNode *node) {
  if (node->nodeType!=1)
    return;

  _bstr_t		  name(node->nodeName);
  if (U::scmp(name,L"P") && U::scmp(name,L"DIV") && U::scmp(name,L"BODY"))
    return;

  MSHTML::IHTMLElementPtr elem(node);
  _bstr_t		  id(elem->id);
  if (id.length()>0)
    box.AddString(AddHash(tmp,id));

  MSHTML::IHTMLDOMNodePtr cn(node->firstChild);
  while ((bool)cn) {
    GrabIDs(tmp,box,cn);
    cn=cn->nextSibling;
  }
}

void  Doc::ParaIDsToComboBox(CComboBox& box) {
  try {
    CString tmp;
    MSHTML::IHTMLDOMNodePtr body(m_editor.Document()->body);
    GrabIDs(tmp,box,body);
  }
  catch (_com_error&) { }
}

void  Doc::BinIDsToComboBox(CComboBox& box) {
  try {
	  IDispatchPtr	bo(m_editor.Document()->all->item(L"id"));
    if (!(bool)bo)
      return;
    CString	  tmp;
    MSHTML::IHTMLElementCollectionPtr sbo(bo);
    if ((bool)sbo) {
      long    l=sbo->length;
      for (long i=0;i<l;++i)
	  {
		MSHTML::IHTMLElementPtr elem = sbo->item(i);
		CString value = elem->getAttribute(L"value", 0);
		if (!value.IsEmpty())
		{
			box.AddString(AddHash(tmp, _bstr_t(value)));
		}
	  }
    } else {
      MSHTML::IHTMLInputTextElementPtr ebo(bo);
      if ((bool)ebo)
	box.AddString(AddHash(tmp,ebo->value));
    }
  }
  catch (_com_error&) { }
}

BSTR Doc::PrepareDefaultId(const CString& filename){
  return FbeBinary::NormalizeXmlId(filename).AllocSysString();
 }

// binaries
HRESULT Doc::AddBinaryData(const BYTE* data, size_t size, const CString& logicalFileName, const CString& mimeType)
{
	return m_editor.AddImportedBinary(data, size, logicalFileName, mimeType);
}

void Doc::AddBinary(const CString& filename)
{
	CString error;
	HRESULT hr = ImportBinary(filename, error);
	if (hr == E_ABORT) {
		if (U::MessageBox(NULL, FbeLoadRuntimeStringByKey(L"fbe.image_import.flatten_question", L"This image has transparency. Convert it to JPEG on a white background?"), FbeLoadRuntimeStringByKey(L"fbe.image_import.batch_title", L"Image import"), MB_YESNO | MB_ICONWARNING) != IDYES) return;
		hr = ImportBinary(filename, error, NULL, true);
	}
	if (FAILED(hr)) {
		if (!error.IsEmpty()) U::MessageBox(NULL, error, L"FictionBook Editor", MB_OK | MB_ICONERROR);
		else U::ReportError(hr);
	}
}

HRESULT Doc::ImportBinary(const CString& filename, CString& error, bool* converted, bool flattenTransparentJpeg)
{
	ImageImportOptions options;
	options.outputFormat = static_cast<ImageOutputFormat>(_Settings.GetImageImportFormat());
	options.jpegQuality = static_cast<int>(_Settings.GetImageImportJpegQuality());
	options.keepSupportedImages = _Settings.GetImageImportKeepSupported();
	options.flattenTransparentJpeg = flattenTransparentJpeg;
	ImageImportResult imported;
	HRESULT hr = ImportImageForFb2(filename, options, imported, error);
	if (FAILED(hr)) return hr;
	if (converted) *converted = imported.converted;
	hr = AddBinaryData(imported.data.data(), imported.data.size(), imported.logicalFileName, imported.mimeType);
	return hr;
}

void  Doc::ApplyConfChanges() {
  try {
    MSHTML::IHTMLStylePtr	  hs(m_editor.Document()->body->style);

	CString	  fss(_Settings.GetStoredFont());
    if (!fss.IsEmpty())
      hs->fontFamily=(const wchar_t *)fss;

	DWORD		  fs = _Settings.GetStoredFontSize();
    if (fs>1) {
      fss.Format(_T("%dpt"), static_cast<int>(fs));
      hs->fontSize=(const wchar_t *)fss;
    }

	ApplyEditorBackground(hs);
	ApplyThemeAppearance();

	bool mode = _Settings.FastMode();
	SetFastMode(mode);
	::SendMessage(m_frame, WM_COMMAND, MAKELONG(mode,IDN_FAST_MODE_CHANGE), (LPARAM)0);
  }
  catch (_com_error&) { }
}

void Doc::ApplyThemeAppearance()
{
	const long versionBefore = m_editor.GetVersionNumber();
	const bool cleanBefore = m_body_ver == versionBefore && !m_editor.IsFormChanged();
	const bool checkpointBefore = m_body_cp == versionBefore && !m_editor.IsFormCP();
	try
	{
		CComVariant layout(_Settings.GetDescriptionLayout());
		CComVariant layoutResult;
		InvokeFunc(L"apiSetDescriptionLayout", &layout, 1, layoutResult, true);
		ApplyRuntimeBodyColors(m_editor.Document());
		ApplyRuntimeTableTheme(m_editor.Document());
		ApplyRuntimeScrollbarTheme(m_editor.Document());
		// MSHTML counts runtime stylesheet updates as document versions even
		// though they do not touch editable BODY HTML or the FB2 model.
		// Advance only matching baselines: never hide an existing user edit.
		const long versionAfter = m_editor.GetVersionNumber();
		if(cleanBefore) m_body_ver = versionAfter;
		if(checkpointBefore) m_body_cp = versionAfter;
	}
	catch (_com_error&) { }
}

static int compare_nocase(const void* v1,const void* v2)
{
	CString* s1 = (CString*)v1;
	CString* s2 = (CString*)v2;

	int cv = s1->CompareNoCase(*s2);
	if(cv != 0)
		return cv;

	return s1->Compare(*s2);
}

static int  compare_counts(const void *v1,const void *v2)
{
  const Doc::Word *w1=(const Doc::Word *)v1;
  const Doc::Word *w2=(const Doc::Word *)v2;
  int	diff=w1->count - w2->count;
  return diff ? diff : w1->word.CompareNoCase(w2->word);
}

void Doc::GetWordList(int flags, CSimpleArray<Word>& words, CString /* unused: tagName */)
{
	CWaitCursor hourglass;

	MSHTML::IHTMLElementPtr fbw_body = MSHTML::IHTMLDocument3Ptr(m_editor.Document())->getElementById(L"fbw_body");
	MSHTML::IHTMLElementCollectionPtr paras = MSHTML::IHTMLElement2Ptr(fbw_body)->getElementsByTagName(L"P");
	if(!paras->length)
		return;

	int iNextElem = 0;

	// Construct a word list
	CSimpleArray<CString> wl;

	while(iNextElem < paras->length)
	{
		MSHTML::IHTMLElementPtr currElem(paras->item(iNextElem));
		CString innerText(static_cast<const wchar_t*>(currElem->innerText));

		MSHTML::IHTMLDOMNodePtr currNode(currElem);
		if(MSHTML::IHTMLElementPtr siblElem = currNode->nextSibling)
		{
			int jNextElem = iNextElem + 1;
			for(int i = jNextElem; i < paras->length; ++i)
			{
				MSHTML::IHTMLElementPtr nextElem = paras->item(i);
				if(siblElem == nextElem)
				{
					innerText += CString(L"\r\n") + siblElem->innerText.GetBSTR();
					iNextElem++;
					siblElem = MSHTML::IHTMLDOMNodePtr(nextElem)->nextSibling;
				}
				else
				{
					break;
				}
			}
		}

		_bstr_t bb(innerText.AllocSysString());

		if(bb.length() == 0)
		{
			iNextElem++;
			continue;
		}

		// iterate over bb using a primitive fsm
		wchar_t *p = bb, *e = p + bb.length() + 1; // include trailing 0!
		wchar_t *wstart = nullptr, *wend = nullptr;

		enum
		{
			INITIAL,
			INWORD1,
			INWORD2,
			HYPH1,
			HYPH2
		} state = INITIAL;

		while(p < e)
		{
			int letter = iswalpha(*p);
			switch(state)
			{
			case INITIAL: initial:
				if(letter)
				{
					wstart = p;
					state = INWORD1;
				}
				break;
			case INWORD1:
				if(!letter)
				{
					if(flags & GW_INCLUDE_HYPHENS)
					{
						if(iswspace(*p))
						{
							wend = p;
							state = HYPH1;
							break;
						}
						else if(*p == L'-')
						{
							wend = p;
							state = HYPH2;
							break;
						}
					}
					if(!(flags & GW_HYPHENS_ONLY))
					{
						*p = L'\0';
						wl.Add(wstart);
					}
					state = INITIAL;
				}
				break;
			case INWORD2:
				if(!letter)
				{
					if(flags & GW_INCLUDE_HYPHENS)
					{
						if(iswspace(*p))
						{
							wend = p;
							state = HYPH1;
							break;
						}
						else if(*p == L'-')
						{
							wend = p;
							state = HYPH2;
							break;
						}
					}
					*p = L'\0';
					U::RemoveSpaces(wstart);
					wl.Add(wstart);
					state = INITIAL;
				}
				break;
			case HYPH1:
				if(*p == L'-')
					state = HYPH2;
				else if(!iswspace(*p))
				{
					if(!(flags & GW_HYPHENS_ONLY))
					{
						*wend = L'\0';
						wl.Add(wstart);
					}
					state = INITIAL;
					goto initial;
				}
				break;
			case HYPH2:
				if(letter)
					state = INWORD2;
				else if (!iswspace(*p))
				{
					if(!(flags & GW_HYPHENS_ONLY))
					{
						*wend = L'\0';
						wl.Add(wstart);
					}
					state = INITIAL;
					goto initial;
				}
				break;
			}
			++p;
		}

		iNextElem++;
	}

	if(wl.GetSize() == 0)
		return;

	// now sort the list
	qsort(wl.GetData(), wl.GetSize(), sizeof(CString), compare_nocase);

	int wlSize = wl.GetSize();
	for(int i = 0; i < wlSize; ++i)
	{
		int count = 1, k = 0;
		for(int j = i + 1; j < wlSize; ++j)
		{
			if(wl[i] == wl[j])
				count++;
			else
			{
				k = --j;
				break;
			}

			k = j;
		}
		words.Add(Word(wl[i], count));
		if(k)
			i = k;
	}

	// Sort by count now
	if(flags & GW_SORT_BY_COUNT)
		qsort(words.GetData(), words.GetSize(), sizeof(Word), compare_counts);
}

/*bool  Doc::SetXML(MSXML2::IXMLDOMDocument2 *dom) {
  if (!dom)
    return false;

  try {
    // ok, it seems valid, put it into document then
    dom->setProperty(L"SelectionLanguage",L"XPath");
    CString   nsprop(L"xmlns:fb='");
    nsprop+=(const wchar_t *)FBNS;
    nsprop+=L"' xmlns:xlink='";
    nsprop+=(const wchar_t *)XLINKNS;
    nsprop+=L"'";
    dom->setProperty(L"SelectionNamespaces",(const TCHAR *)nsprop);

    // transform to html
    TransformXML(LoadXSL(_T("description.xsl")),dom,m_desc);

    // wait until it loads
    MSG msg;

    while (!m_desc.Loaded() && ::GetMessage(&msg,NULL,0,0)) {
      ::TranslateMessage(&msg);
      ::DispatchMessage(&msg);
    }

    m_desc.Init();

    // store binaries
    CComDispatchDriver	  desc(m_desc.Script());
    _variant_t	    arg(dom);
    desc.Invoke1(L"PutBinaries",&arg);

    // transform to html
	TransformXML(LoadXSL(_T("body.xsl")),dom,m_editor);

    // wait until it loads
    while (!m_editor.Loaded() && ::GetMessage(&msg,NULL,0,0)) {
      ::TranslateMessage(&msg);
      ::DispatchMessage(&msg);
    }

    m_editor.Init();
  }
  catch (_com_error& e) {
    U::ReportError(e);
    return false;
  }

  return true;
}*/

// source editing
bool  Doc::SetXMLAndValidate(HWND sci,bool fValidateOnly,int& errline,int& errcol,CString* errorMessage, BSTR sourceOverride) {
  errline=errcol=0;
  if (errorMessage)
    errorMessage->Empty();

  // validate it first
  try {
    const FictionBookFileType fileType = m_file_type;
    MSXML2::IXMLDOMSchemaCollection2Ptr	scol;

    // create a SAX reader
    MSXML2::ISAXXMLReaderPtr	  rdr;
    CheckError(rdr.CreateInstance(L"Msxml2.SAXXMLReader.6.0"));

    ConfigureFictionBookSaxReader(rdr, fileType, scol);

    // create an error handler
    CComObject<SAXErrorHandler>	  *ehp;
    CheckError(CComObject<SAXErrorHandler>::CreateInstance(&ehp));
    CComPtr<CComObject<SAXErrorHandler> > eh(ehp);
    rdr->putErrorHandler(eh);

    // Ordinary Source validation reads Scintilla.  The internal XML backend
    // supplies a candidate BSTR, but both cases continue through this exact
    // SAX/schema/FBD validation and LoadFromDOM implementation.
    CComBSTR ustr;
    if(sourceOverride != NULL) {
      ustr.Attach(::SysAllocString(sourceOverride));
    } else {
      const auto length = ::SendMessage(sci, SCI_GETLENGTH, 0, 0);
      if (length < 0 || length >= INT_MAX) {
        U::ReportError(HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW));
        return false;
      }
      const auto textlen = static_cast<int>(length);
      std::vector<char> buffer;
      try {
        buffer.resize(textlen + 1);
      } catch (const std::bad_alloc&) {
	  wchar_t msg[MAX_LOAD_STRING + 1];
	  wchar_t cpt[MAX_LOAD_STRING + 1];
	  FbeLoadString(_Module.GetResourceInstance(), IDS_OUT_OF_MEM_MSG, msg, MAX_LOAD_STRING);
	  FbeLoadString(_Module.GetResourceInstance(), IDR_MAINFRAME, cpt, MAX_LOAD_STRING);
	  U::MessageBox(::GetActiveWindow(), msg, cpt, MB_OK|MB_ICONERROR);
        return false;
      }
      ::SendMessage(sci, SCI_GETTEXT, textlen+1, (LPARAM)buffer.data());
      DWORD ulen=::MultiByteToWideChar(CP_UTF8,0,buffer.data(),textlen,NULL,0);
      ustr.Attach(::SysAllocStringLen(NULL,ulen));
      if(ustr) ::MultiByteToWideChar(CP_UTF8,0,buffer.data(),textlen,ustr,ulen);
    }
    if (!ustr) {
	  wchar_t msg[MAX_LOAD_STRING + 1];
	  wchar_t cpt[MAX_LOAD_STRING + 1];
	  FbeLoadString(_Module.GetResourceInstance(), IDS_OUT_OF_MEM_MSG, msg, MAX_LOAD_STRING);
	  FbeLoadString(_Module.GetResourceInstance(), IDR_MAINFRAME, cpt, MAX_LOAD_STRING);
	  U::MessageBox(::GetActiveWindow(), msg, cpt, MB_OK|MB_ICONERROR);
      return false;
    }
    CComVariant sourceText;
    sourceText.vt = VT_BSTR;
    sourceText.bstrVal = ustr.Detach();
    const HRESULT hr = rdr->raw_parse(sourceText);

	if (FAILED(hr)) {
      if (!eh->m_msg.IsEmpty()) {
	// record error position
	errline=eh->m_line;
	errcol=eh->m_col;
	if (errorMessage)
	  *errorMessage = eh->m_msg;
	::MessageBeep(MB_ICONERROR);
	::SendMessage(m_frame,AU::WM_SETSTATUSTEXT,0,
	  (LPARAM)(const TCHAR *)eh->m_msg);
      } else
	U::ReportError(hr);
      return false;
    }

    MSXML2::IXMLDOMDocument2Ptr dom;
    if (!fValidateOnly || fileType == FictionBookFileType::Fbd) {
      dom = ParseEditorSource(sourceText.bstrVal);
      const MSXML2::IXMLDOMParseErrorPtr error = dom->parseError;
      if (error->errorCode != 0) {
        errline = error->line;
        errcol = error->linepos;
        const CString reason(static_cast<const wchar_t*>(_bstr_t(error->reason)));
        if (errorMessage) *errorMessage = reason;
        ::SendMessage(m_frame, AU::WM_SETSTATUSTEXT, 0, reinterpret_cast<LPARAM>(reason.GetString()));
        return false;
      }
    }

	if (fileType == FictionBookFileType::Fbd)
	{
		CString structuralError;
		if (!ValidateFbdDocumentStructure(dom, &structuralError))
			return ReportFbdStructureValidationFailure(m_frame, structuralError, &errline, &errcol, errorMessage);
	}

	if (fValidateOnly)
	{
		CString status = fileType == FictionBookFileType::Fbd
			? FbeLoadRuntimeStringByKey(L"fbe.status.fbd.validation_not_applicable",
				L"FBD structure is valid; full FB2 schema validation does not apply.")
			: FbeLoadRuntimeString(IDS_SB_NO_ERR);
		::SendMessage(m_frame,AU::WM_SETSTATUSTEXT, 0, (LPARAM)(const wchar_t*)status);
		::MessageBeep(MB_OK);
		return true;
    }

    // ok, it seems valid, put it int6o document then
    dom->setProperty(L"SelectionLanguage",L"XPath");
    CString   nsprop(L"xmlns:fb='");
    nsprop+=(const wchar_t *)FBNS;
    nsprop+=L"' xmlns:xlink='";
    nsprop+=(const wchar_t *)XLINKNS;
    nsprop+=L"'";
    dom->setProperty(L"SelectionNamespaces",(const TCHAR *)nsprop);

    // transform to html
	CComDispatchDriver	body(m_editor.Script());
	CComVariant		    args[2];
	args[1]=dom.GetInterfacePtr();
	args[0] = _Settings.GetInterfaceLanguageName();
	CComVariant applied;
	CheckError(body.InvokeN(L"LoadFromDOM", args, 2, &applied));
	if (sourceOverride && (applied.vt != VT_BOOL || applied.boolVal != VARIANT_TRUE)) CheckError(E_FAIL);
	if (!m_editor.Init() && sourceOverride) CheckError(E_FAIL);
    /*TransformXML(LoadXSL(_T("description.xsl")),dom,m_desc);

    // wait until it loads
    MSG msg;

    while (!m_desc.Loaded() && ::GetMessage(&msg,NULL,0,0)) {
      ::TranslateMessage(&msg);
      ::DispatchMessage(&msg);
    }

    // initialize view
    m_desc.Init();

    // store binaries
    CComDispatchDriver	  desc(m_desc.Script());
    _variant_t	    arg(dom.GetInterfacePtr());
    desc.Invoke1(L"PutBinaries",&arg);

    // transform to html
    TransformXML(LoadXSL(_T("body.xsl")),dom,m_editor);


    // wait until it loads
    while (!m_editor.Loaded() && ::GetMessage(&msg,NULL,0,0)) {
      ::TranslateMessage(&msg);
      ::DispatchMessage(&msg);
    }

    // initialize view
    m_editor.Init();*/

    // A scripted replacement is an edit. Keep the saved binary and form
    // checkpoints tied to the file while the XML backend records its undo.
    if (!sourceOverride) MarkSavePoint();
  }
  catch (_com_error& e) {
    U::ReportError(e);
    return false;
  }

  return true;
}

void Doc::SaveSelectedPos()
{
	MSHTML::IHTMLElementPtr selected = m_editor.SelectionStructCon();

	//  UUID
	UUID	      uuid;
	wchar_t *str;
	if (UuidCreate(&uuid)==RPC_S_OK && UuidToStringW(&uuid,&str)==RPC_S_OK)
	{
		m_save_marker = str;
	}
	else
	{
		return;
	}
	selected->setAttribute(L"fbe_selected", m_save_marker, 0);
	m_saved_element = selected;
}

long Doc::GetSavedPos(bstr_t &xml, bool deleteMarker)
{
	bstr_t searchString = L" selected=\"" + m_save_marker + L"\"";
	const wchar_t* wpos = wcsstr(xml.operator const wchar_t *(), searchString);
	if(!wpos)
	{
		return 0;
	}
	const auto offset = wpos - static_cast<const wchar_t*>(xml);
	if (offset > INT_MAX || searchString.length() > static_cast<unsigned>(INT_MAX) - offset)
		return 0;
	const auto pos = static_cast<int>(offset);

	if(deleteMarker)
	{
		CStringW cleaned((const wchar_t*)xml);
		cleaned.Delete(pos, static_cast<int>(searchString.length()));
		xml = static_cast<const wchar_t*>(cleaned);
	}
	return pos;
}

void Doc::DeleteSaveMarker()
{
	m_saved_element->removeAttribute(L"fbe_selected", 1);
}



/*class SAXContentHandler:public CComObjectRoot, public MSXML2::ISAXContentHandler
{
private:
	MSXML2::ISAXContentHandlerPtr m_writer;

public:
	SAXContentHandler::SAXContentHandler():m_writer(0){}
	SAXContentHandler::~SAXContentHandler()
	{
	}

	BEGIN_COM_MAP(SAXContentHandler)
		COM_INTERFACE_ENTRY(MSXML2::ISAXContentHandler)
	END_COM_MAP()

	void SetWriter(MSXML2::ISAXContentHandlerPtr writer)
	{
		 m_writer = writer;
	}

	STDMETHOD(raw_characters)(wchar_t * pwchChars,int cchChars)
	{
		 return m_writer->raw_characters(pwchChars, cchChars);
	}

	STDMETHOD(raw_endDocument)()
	{
		return m_writer->raw_endDocument();
	}

	STDMETHOD(raw_startDocument)()
	{
		return m_writer->raw_startDocument();
	}

	STDMETHOD(raw_endElement)(wchar_t * pwchNamespaceUri, int cchNamespaceUri,  wchar_t * pwchLocalName, int cchLocalName, wchar_t * pwchQName, int cchQName)
	{
		return m_writer->raw_endElement(pwchNamespaceUri, cchNamespaceUri, pwchLocalName, cchLocalName, pwchQName, cchQName);
	}

	STDMETHOD(raw_startElement)(wchar_t * pwchNamespaceUri, int cchNamespaceUri, wchar_t * pwchLocalName, int cchLocalName, wchar_t * pwchQName, int cchQName, MSXML2::ISAXAttributes * pAttributes)
	{
		return m_writer->raw_startElement(pwchNamespaceUri, cchNamespaceUri, pwchLocalName, cchLocalName, pwchQName, cchQName,pAttributes);
	}
 	STDMETHOD(raw_ignorableWhitespace)(wchar_t * pwchChars, int cchChars)
	{
		return m_writer->raw_ignorableWhitespace(pwchChars, cchChars);
	}
 	STDMETHOD(raw_endPrefixMapping)(wchar_t * pwchPrefix, int cchPrefix)
	{
		return m_writer->raw_endPrefixMapping(pwchPrefix, cchPrefix);
	}
 	STDMETHOD(raw_startPrefixMapping)(wchar_t * pwchPrefix, int cchPrefix, wchar_t * pwchUri, int cchUri)
	{
		return m_writer->raw_startPrefixMapping(pwchPrefix, cchPrefix, pwchUri, cchUri);
	}
 	STDMETHOD(raw_processingInstruction)(wchar_t * pwchTarget, int cchTarget, wchar_t * pwchData, int cchData)
	{
		return m_writer->raw_processingInstruction(pwchTarget, cchTarget, pwchData, cchData);
	}
 	STDMETHOD(raw_skippedEntity)(wchar_t * pwchName, int cchName)
	{
		return m_writer->raw_skippedEntity(pwchName, cchName);
	}

	STDMETHOD(raw_putDocumentLocator)(MSXML2::ISAXLocator * pLocatore)
	{
		return m_writer->raw_putDocumentLocator(pLocatore);
	}
};*/

HRESULT Doc::TextToXML(BSTR text, MSXML2::IXMLDOMDocument2Ptr* xml)
{
    FBE_TRACE_ZONE("XML.ParseSource");
	const FictionBookFileType fileType = m_file_type;
	MSXML2::IXMLDOMSchemaCollection2Ptr	scol;

    // create a SAX reader
    MSXML2::ISAXXMLReaderPtr	  rdr;
    CheckError(rdr.CreateInstance(L"Msxml2.SAXXMLReader.6.0"));

    ConfigureFictionBookSaxReader(rdr, fileType, scol);

    // create an error handler
    CComObject<SAXErrorHandler>	  *ehp;
    CheckError(CComObject<SAXErrorHandler>::CreateInstance(&ehp));
    CComPtr<CComObject<SAXErrorHandler> > eh(ehp);
    rdr->putErrorHandler(eh);

    VARIANT vt{};
    V_VT(&vt)=VT_BSTR;
    V_BSTR(&vt)=text;
    StartupTrace::Event(L"xml", L"SX100", L"operation=source SAX validation");
    HRESULT hr;
    {
        FBE_TRACE_ZONE("XML.SourceSaxValidation");
        hr = rdr->raw_parse(vt);
    }
    StartupTrace::Event(L"xml", L"SX101", L"operation=source SAX validation complete");

    if (FAILED(hr))
    {
        if (eh->m_msg.IsEmpty())
        {
            // An engine failure has no XML diagnostic for the fallback parser.
            U::ReportError(hr);
            return hr;
        }
        ::MessageBeep(MB_ICONERROR);
        ::SendMessage(m_frame, AU::WM_SETSTATUSTEXT, 0,
            reinterpret_cast<LPARAM>(static_cast<const TCHAR*>(eh->m_msg)));
        return S_FALSE;
    }

	StartupTrace::Event(L"xml", L"SX110", L"operation=source DOM parse");
	{
		FBE_TRACE_ZONE("XML.SourceDomParse");
		*xml = ParseEditorSource(text);
	}
	StartupTrace::Event(L"xml", L"SX111", L"operation=source DOM parse complete");
	const MSXML2::IXMLDOMParseErrorPtr error = (*xml)->parseError;
	if (error->errorCode != 0)
	{
		const CString reason(static_cast<const wchar_t*>(_bstr_t(error->reason)));
		::SendMessage(m_frame, AU::WM_SETSTATUSTEXT, 0, reinterpret_cast<LPARAM>(reason.GetString()));
		return S_FALSE;
	}

	if (fileType == FictionBookFileType::Fbd)
	{
		CString structuralError;
		if (!ValidateFbdDocumentStructure(*xml, &structuralError))
		{
			ReportFbdStructureValidationFailure(m_frame, structuralError);
			return S_FALSE;
		}
	}

    // ok, it seems valid, put it into document then
    (*xml)->setProperty(L"SelectionLanguage",L"XPath");
    CString   nsprop(L"xmlns:fb='");
    nsprop+=(const wchar_t *)FBNS;
    nsprop+=L"' xmlns:xlink='";
    nsprop+=(const wchar_t *)XLINKNS;
    nsprop+=L"'";
	(*xml)->setProperty(L"SelectionNamespaces",(const TCHAR *)nsprop);

	return S_OK;
}

MSHTML::IHTMLDOMNodePtr Doc::MoveNode(MSHTML::IHTMLDOMNodePtr from, MSHTML::IHTMLDOMNodePtr to, MSHTML::IHTMLDOMNodePtr insertBefore)
{
	VARIANT disp;
	MSHTML::IHTMLElementPtr elem = (MSHTML::IHTMLElementPtr)to;
	bstr_t text = elem->innerHTML;

	//  title
	if((bool)insertBefore)
	{
		for (;;)
		{
			MSHTML::IHTMLElementPtr insertBeforeElement = (MSHTML::IHTMLElementPtr)insertBefore;
			_bstr_t class_name(insertBeforeElement->className);
			if(
				(0 == U::scmp(class_name, L"title"))
				|| (0 == U::scmp(class_name, L"epigraph"))
				|| (0 == U::scmp(class_name, L"annotation"))
				|| (0 == U::scmp(class_name, L"image"))
				)
			{
				insertBefore = insertBefore->nextSibling;
				continue;
			}
			break;
		}
	}

	MSHTML::IHTMLDOMNodePtr ret;
	if((bool)insertBefore)
	{
		disp.pdispVal = insertBefore;
		disp.vt = VT_DISPATCH;
		ret = to->insertBefore(from, disp);
	}
	else
	{
		ret = to->appendChild(from);
	}

	return ret ;
}

void Doc::FastMode()
{
	if (!m_editor.HasDoc())
	{
		StartupTrace::Warning(L"document", L"D230", L"FastMode deferred: HTML document is not ready");
		return;
	}

	try
	{
		IDispatchPtr script(m_editor.Script());
		if (!script)
		{
			StartupTrace::Warning(L"document", L"D231", L"FastMode deferred: script dispatch is not ready");
			return;
		}
		CComDispatchDriver body(script);
		CComVariant args[1];
		args[0] = m_fast_mode;
		const HRESULT result = body.Invoke1(L"apiSetFastMode", &args[0]);
		StartupTrace::HResult(L"document", L"D232", result, L"apiSetFastMode");
	}
	catch (const _com_error& error)
	{
		EXCEPINFO exceptionInfo = {};
		StartupTrace::ComException(L"document", L"D233", error.Error(), &exceptionInfo, error.ErrorInfo(), L"apiSetFastMode failed");
	}
}

void Doc::SetFastMode(bool fast)
{
	m_fast_mode = fast;
	FastMode();
}

bool Doc::GetFastMode()
{
	return m_fast_mode;
}

// TODO (by SeNS): should be fixed!
int Doc::GetSelectedPos()
{
	const int delta = -100000;
	MSHTML::IHTMLTxtRangePtr rng(m_editor.Document()->selection->createRange());
	if(!bool(rng))
		return 0;

	int len = 0;
	while(1)
	{
		int moved = rng->move(L"character", delta);
		len -= moved;
		if(moved != delta)
		{
			//bstr_t text(rng->text);
			return len-21;
		}
	}

	return len;
}

CString Doc::GetOpenFileName()const
{
	if(m_filename == L"Untitled.fb2")
        return L"";
	else
		return m_filename;
}

} // namespace
