#include "stdafx.h"
#include "resource.h"
#include "../common/diagnostics/TraceZone.h"
#include "res1.h"

#include "utils.h"
#include "apputils.h"

#include "FBE.h"
#include "ExternalHelper.h"
#include "FBDoc.h"
#include <map>
#include <vector>
#include <new>
#include "scripts/ScriptExecutionContext.h"
#include "testing/RuntimeTestScenarioMode.h"
#include "scripts/ScriptHtmlResources.h"
#include "scripts/ScriptJson.h"
#include "scripts/ScriptModalState.h"
#include "scripts/ScriptSettingsStore.h"
#include "view/VisualDomNormalizer.h"
#include "../common/RuntimeLocalizationCommon.h"
namespace FbeScripts { void RecordApiFailure(LPCWSTR method, HRESULT error) noexcept; }

namespace {
const wchar_t* const ScriptingMethods[] = {
 L"GetScriptingApiVersion", L"HasScriptingMethod", L"GetScriptingCapabilities",
 L"GetCurrentScriptPath", L"GetCurrentScriptDirectory", L"GetCurrentScriptName", L"GetCurrentScriptId",
 L"GetScriptsRootDirectory", L"GetInterfaceLanguage", L"GetCurrentViewMode", L"IsDocumentModified",
 L"GetScriptSetting", L"SetScriptSetting", L"RemoveScriptSetting", L"ClearScriptSettings",
 L"SelectOpenFile", L"SelectSaveFile", L"SelectFolder", L"InputBoxEx",
 L"CreateSelectionBookmark", L"RestoreSelectionBookmark", L"ReleaseSelectionBookmark",
 L"GetSelectionText", L"GetSelectionHtml", L"GetSelectionInfo",
 L"BeginDocumentUpdate", L"EndDocumentUpdate",
 L"BeginProgress", L"SetProgress", L"IsProgressCancelled", L"EndProgress",
 L"ReadTextFile", L"WriteTextFile", L"FileExists", L"DirectoryExists", L"CreateDirectory",
 L"CombinePath", L"GetFileName", L"GetDirectoryName", L"GetExtension", L"GetTempDirectory", L"GetTempFileName",
 L"WriteTextFileEx", L"ValidateCurrentDocument", L"LogMessage", L"GetLastScriptingError", L"ClearLastScriptingError",
 L"GetBinaryInfo", L"GenerateUniqueBinaryId", L"AddBinaryFromFile", L"ReplaceBinaryFromFile", L"RemoveBinary", L"SaveAllBinaries",
 L"ShowMessage", L"SelectFromList", L"SelectMultipleFromList", L"ChooseColor",
 L"GetClipboardText", L"SetClipboardText", L"GetClipboardHtml", L"SetClipboardHtml",
 L"PushStatusBarText", L"PopStatusBarText", L"ClearStatusBarText",
 L"SaveCurrentDocument", L"SaveCurrentDocumentAs", L"SaveDocumentCopy", L"SerializeCurrentDocument", L"SaveSerializedDocumentCopy",
 L"OpenDocument", L"CloseCurrentDocument", L"NewDocument", L"IsDocumentOpen", L"ExitApplication",
 L"GetXML", L"GetXMLDocument", L"SetXML", L"SetXMLDocument", L"ValidateXML", L"ValidateXMLDocument",
 L"ValidateDocument", L"SaveDocument", L"SaveDocumentAs", L"GetDocumentEncoding", L"SetDocumentEncoding",
 L"RunDocumentScript",
 L"ListFiles", L"ListDirectories", L"CopyFile", L"MoveFile", L"GetFileInfo", L"GetFileHash",
 L"AreSameFile", L"AreSameDirectory",
 L"ListScripts", L"GetScriptInfo", L"SetCurrentViewMode", L"GetDocumentInfo", L"GetDocumentLocation",
 L"CanUndo", L"CanRedo", L"Undo", L"Redo",
 L"RunDocumentScriptEx", L"IsBatchMode", L"GetScriptArguments", L"SetScriptResult",
 L"GetDocumentStatistics", L"GetBookMetadata", L"InspectDocumentFile", L"GetDocumentOutline", L"GetDocumentLinks",
 L"FindBrokenLinks", L"FindDuplicateIds", L"FindUnreferencedBinaries", L"GetNotes",
 L"ListBinaries", L"GetBinaryReferences", L"GetBinaryHash", L"FindDuplicateBinaries", L"GetCoverImage",
 L"FindText", L"FindAllText", L"ReplaceText", L"ReplaceAllText", L"CountMatches", L"GoToElement",
 L"GoToSourcePosition", L"SelectElement",
 L"SetBookMetadata", L"RenameElementId", L"GenerateUniqueElementId", L"RenumberNotes",
 L"GetImportFormats", L"GetExportFormats", L"ImportDocument", L"ExportDocument", L"ConvertFile",
 L"NormalizeDocumentStructure", L"MergeSections", L"RenameBinary", L"SetCoverImage", L"RemoveCoverImage",
 L"ShowForm", L"ShowTable", L"ShowTextReport", L"ShowPreview",
 L"SelectFile", L"SelectFiles", L"CloseDocument"
};
static_assert(100 + _countof(ScriptingMethods) - 1 == FbeScripts::CloseDocument);
constexpr DISPID RestoreBodySpacesDispid = 1006;
constexpr DISPID BinaryMetadataDispid = 1007;
constexpr DISPID ReportBatchDialogDispid = 1008;
constexpr DISPID ScriptBooleanArgumentDispid = 1009;
constexpr DISPID ResolveScriptDialogDispid = 1010;
constexpr DISPID RestoreBodySpacesFromDispid = 1011;

const wchar_t* BatchRestrictedMethod(DISPID id)
{
 using namespace FbeScripts;
 switch (id) {
 case 4: return L"GenrePopup";
 case 9: return L"MsgBox";
 case 10: return L"AskYesNo";
 case 11: return L"SaveBinary";
 case 14: return L"DescShowMenu";
 case 23: return L"InputBox";
 case 1004: return L"AddAttachment";
 default: break;
 }
 if ((id >= 115 && id <= 118) || id == 127 || (id >= 152 && id <= 156) ||
     (id >= 164 && id <= 168 && id != 167) || id == SaveDocument || id == SaveDocumentAs ||
     id == RunDocumentScript || id == RunDocumentScriptEx || id == ImportDocument || id == ExportDocument ||
     (id >= OpenDocument && id <= ExitApplication && id != IsDocumentOpen) ||
     (id >= ShowForm && id <= CloseDocument)) return ScriptingMethods[id - 100];
 return nullptr;
}

DISPID ScriptingMethodId(LPCWSTR name)
{
 if (!name) return DISPID_UNKNOWN;
 for (size_t index = 0; index < _countof(ScriptingMethods); ++index)
  if (ScriptingMethods[index] && _wcsicmp(name, ScriptingMethods[index]) == 0) return 100 + static_cast<DISPID>(index);
 if (_wcsicmp(name, L"_EnterScriptContext") == 0) return 1000;
 if (_wcsicmp(name, L"_LeaveScriptContext") == 0) return 1001;
 if (_wcsicmp(name, L"_BinaryStoreChanged") == 0) return 1002;
 if (_wcsicmp(name, L"_BinaryStoreUniqueId") == 0) return 1003;
 if (_wcsicmp(name, L"_DescriptionAddAttachment") == 0) return 1004;
 if (_wcsicmp(name, L"_SetGeneratedDocumentId") == 0) return 1005;
 if (_wcsicmp(name, L"_RestoreBodySpaces") == 0) return RestoreBodySpacesDispid;
 if (_wcsicmp(name, L"_RestoreBodySpacesFrom") == 0) return RestoreBodySpacesFromDispid;
 if (_wcsicmp(name, L"_GetBinaryMetadata") == 0) return BinaryMetadataDispid;
 if (_wcsicmp(name, L"_ReportBatchDialog") == 0) return ReportBatchDialogDispid;
 if (_wcsicmp(name, L"_GetScriptBooleanArgument") == 0) return ScriptBooleanArgumentDispid;
 if (_wcsicmp(name, L"_ResolveScriptDialog") == 0) return ResolveScriptDialogDispid;
 return DISPID_UNKNOWN;
}
}

__declspec(thread) bool ExternalHelper::s_traceScriptActive = false;
CComAutoCriticalSection ExternalHelper::s_embeddedTypeInfoLock;
CComPtr<ITypeInfo> ExternalHelper::s_embeddedTypeInfo;
namespace
{
	CComAutoCriticalSection g_dispatchTraceLock;
	std::map<DISPID, unsigned long> g_successfulNameLookups, g_successfulInvokes, g_failedNameLookups, g_failedInvokes, g_loggedNameLookups, g_loggedInvokes;
	std::map<ULONGLONG, unsigned long> g_uniqueLookupFailures, g_uniqueInvokeFailures;

	bool IsExternalTraceVerbose()
	{
		wchar_t value[8] = {};
		const DWORD length = ::GetEnvironmentVariable(L"FBE_NEXT_TRACE_VERBOSE", value, _countof(value));
		return length && length < _countof(value) && !(length == 1 && value[0] == L'0');
	}

	bool RecordFirstCall(std::map<DISPID, unsigned long>& calls, DISPID dispid)
	{
		CComCritSecLock<CComAutoCriticalSection> lock(g_dispatchTraceLock);
		return ++calls[dispid] == 1;
	}

	unsigned long SafeMethodHash(const wchar_t* method)
	{
		unsigned long hash = 2166136261UL;
		for (const wchar_t* current = method ? method : L"unknown"; *current; ++current)
			hash = (hash ^ static_cast<unsigned long>(*current)) * 16777619UL;
		return hash;
	}

	bool RecordFirstFailure(std::map<DISPID, unsigned long>& calls, std::map<ULONGLONG, unsigned long>& uniqueFailures, DISPID dispid, HRESULT result, const wchar_t* method)
	{
		CComCritSecLock<CComAutoCriticalSection> lock(g_dispatchTraceLock);
		++calls[dispid];
		const ULONGLONG key = (static_cast<ULONGLONG>(SafeMethodHash(method)) << 32) ^ static_cast<ULONG>(result);
		return ++uniqueFailures[key] == 1;
	}

	void RecordLogged(std::map<DISPID, unsigned long>& calls, DISPID dispid)
	{
		CComCritSecLock<CComAutoCriticalSection> lock(g_dispatchTraceLock);
		++calls[dispid];
	}

	unsigned long CallCount(const std::map<DISPID, unsigned long>& calls, DISPID dispid)
	{
		std::map<DISPID, unsigned long>::const_iterator found = calls.find(dispid);
		return found == calls.end() ? 0 : found->second;
	}
}

HRESULT ExternalHelper::GetEmbeddedTypeInfo(ITypeInfo** resultTypeInfo)
{
	if (!resultTypeInfo)
		return E_POINTER;
	*resultTypeInfo = NULL;

	CComCritSecLock<CComAutoCriticalSection> lock(s_embeddedTypeInfoLock);
	if (!s_embeddedTypeInfo)
	{
		wchar_t modulePath[MAX_PATH] = {};
		if (::GetModuleFileName(NULL, modulePath, _countof(modulePath)) == 0)
			return HRESULT_FROM_WIN32(::GetLastError());

		CComPtr<ITypeLib> typeLibrary;
		HRESULT result = ::LoadTypeLibEx(modulePath, REGKIND_NONE, &typeLibrary);
		StartupTrace::HResult(L"external", L"XH090", result, L"LoadTypeLibEx(current FBE.exe, REGKIND_NONE)");
		if (FAILED(result))
			return result;

		result = typeLibrary->GetTypeInfoOfGuid(IID_IExternalHelper, &s_embeddedTypeInfo);
		StartupTrace::HResult(L"external", L"XH091", result, L"GetTypeInfoOfGuid(IID_IExternalHelper) from embedded typelib");
		if (FAILED(result))
			s_embeddedTypeInfo.Release();
	}
	if (!s_embeddedTypeInfo)
		return E_NOINTERFACE;

	*resultTypeInfo = s_embeddedTypeInfo;
	(*resultTypeInfo)->AddRef();
	return S_OK;
}

#define MENU_BASE 5000

struct Genre
{
	int		groupid;
	CString	id;
	CString	text;
};

static CSimpleArray<CString> g_genre_groups;
static CSimpleArray<Genre> g_genres;

struct DescElement
{
	int groupid;
	CString text;
};

static CSimpleMap<CString, DescElement> g_desc_elements;

static DISPID ExternalHelperMethodDispid(const wchar_t* method)
{
	if (!method) return DISPID_UNKNOWN;
	static const wchar_t* const names[] = { L"", L"BeginUndoUnit", L"EndUndoUnit", L"inflateBlock", L"GenrePopup", L"GetStylePath", L"GetBinarySize", L"InflateParagraphs", L"GetUUID", L"MsgBox", L"AskYesNo", L"SaveBinary", L"GetExtendedStyle", L"DescShowElement", L"DescShowMenu", L"IsFastMode", L"SetStyleEx", L"GetImageDimsByPath", L"GetImageDimsByData", L"GetNBSP", L"GetViewWidth", L"GetViewHeight", L"GetProgramVersion", L"InputBox", L"GetModalResult", L"SetStatusBarText", L"GetDocumentFilePath", L"GetDocumentFileName", L"GetDocumentDirectory", L"IsDiagnosticTraceEnabled", L"TraceScript", L"GetLocalizedString", L"GetSourceText", L"ValidateSourceText", L"GetLastSourceDiagnostic", L"ApplySourceText" };
	for (DISPID dispid = 1; dispid < static_cast<DISPID>(_countof(names)); ++dispid)
		if (wcscmp(method, names[dispid]) == 0) return dispid;
	return DISPID_UNKNOWN;
}

static const wchar_t* ExternalHelperMethodName(DISPID dispid)
{
	static const wchar_t* const names[] = { L"other", L"BeginUndoUnit", L"EndUndoUnit", L"inflateBlock", L"GenrePopup", L"GetStylePath", L"GetBinarySize", L"InflateParagraphs", L"GetUUID", L"MsgBox", L"AskYesNo", L"SaveBinary", L"GetExtendedStyle", L"DescShowElement", L"DescShowMenu", L"IsFastMode", L"SetStyleEx", L"GetImageDimsByPath", L"GetImageDimsByData", L"GetNBSP", L"GetViewWidth", L"GetViewHeight", L"GetProgramVersion", L"InputBox", L"GetModalResult", L"SetStatusBarText", L"GetDocumentFilePath", L"GetDocumentFileName", L"GetDocumentDirectory", L"IsDiagnosticTraceEnabled", L"TraceScript", L"GetLocalizedString", L"GetSourceText", L"ValidateSourceText", L"GetLastSourceDiagnostic", L"ApplySourceText" };
	return dispid > 0 && dispid < static_cast<DISPID>(_countof(names)) ? names[dispid] : names[0];
}
static bool IsLoadDiagnosticMethod(DISPID dispid) { return dispid == 5 || dispid == 6 || dispid == 7 || dispid == 8 || dispid == 12 || dispid == 13 || dispid == 17 || dispid == 18 || dispid == 19 || dispid == 22 || dispid == 29; }
static CString ExternalHelperArgumentTypes(const DISPPARAMS* parameters)
{
	CString types;
	for (UINT index = 0; parameters && index < parameters->cArgs; ++index) { const VARTYPE variantType = V_VT(&parameters->rgvarg[index]); CString type; type.Format(L"VT_%u", static_cast<unsigned int>(variantType & VT_TYPEMASK)); if (variantType & VT_BYREF) type += L"|VT_BYREF"; if (variantType & VT_ARRAY) type += L"|VT_ARRAY"; if (!types.IsEmpty()) types += L","; types += type; }
	return types;
}

void ExternalHelper::FlushTraceSummary()
{
	if (!StartupTrace::Enabled()) return;
	CComCritSecLock<CComAutoCriticalSection> lock(g_dispatchTraceLock);
	std::map<DISPID, unsigned long> lookupMethods(g_successfulNameLookups);
	for (std::map<DISPID, unsigned long>::const_iterator it = g_failedNameLookups.begin(); it != g_failedNameLookups.end(); ++it) lookupMethods[it->first] += 0;
	for (std::map<DISPID, unsigned long>::const_iterator it = lookupMethods.begin(); it != lookupMethods.end(); ++it)
	{
		const unsigned long successes = CallCount(g_successfulNameLookups, it->first);
		const unsigned long failures = CallCount(g_failedNameLookups, it->first);
		const unsigned long suppressed = successes + failures - CallCount(g_loggedNameLookups, it->first);
		CString details; details.Format(L"method=%s; operation=GetIDsOfNames; success-count=%lu; failure-count=%lu; suppressed-count=%lu", ExternalHelperMethodName(it->first), successes, failures, suppressed);
		StartupTrace::Event(L"external", L"XH190", details);
	}
	std::map<DISPID, unsigned long> invokeMethods(g_successfulInvokes);
	for (std::map<DISPID, unsigned long>::const_iterator it = g_failedInvokes.begin(); it != g_failedInvokes.end(); ++it) invokeMethods[it->first] += 0;
	for (std::map<DISPID, unsigned long>::const_iterator it = invokeMethods.begin(); it != invokeMethods.end(); ++it)
	{
		const unsigned long successes = CallCount(g_successfulInvokes, it->first);
		const unsigned long failures = CallCount(g_failedInvokes, it->first);
		const unsigned long suppressed = successes + failures - CallCount(g_loggedInvokes, it->first);
		CString details; details.Format(L"method=%s; operation=Invoke; success-count=%lu; failure-count=%lu; suppressed-count=%lu", ExternalHelperMethodName(it->first), successes, failures, suppressed);
		StartupTrace::Event(L"external", L"XH191", details);
	}
}

HRESULT ExternalHelper::GetTypeInfoCount(UINT* typeInfoCount)
{
	if (!typeInfoCount)
		return E_POINTER;
	*typeInfoCount = 0;
	CComPtr<ITypeInfo> typeInfo;
	HRESULT result = GetEmbeddedTypeInfo(&typeInfo);
	if (SUCCEEDED(result))
		*typeInfoCount = 1;
	StartupTrace::HResult(L"external", L"XH100", result, L"GetTypeInfoCount (embedded typelib)");
	return result;
}
HRESULT ExternalHelper::GetTypeInfo(UINT typeInfo, LCID lcid, ITypeInfo** resultTypeInfo)
{
	if (!resultTypeInfo)
		return E_POINTER;
	*resultTypeInfo = NULL;
	HRESULT result = typeInfo == 0 ? GetEmbeddedTypeInfo(resultTypeInfo) : DISP_E_BADINDEX;
	CString details;
	details.Format(L"typeinfo=%u; lcid=%lu; source=embedded", typeInfo, lcid);
	StartupTrace::HResult(L"external", L"XH110", result, details);
	return result;
}
HRESULT ExternalHelper::GetIDsOfNames(REFIID riid, LPOLESTR* names, UINT nameCount, LCID lcid, DISPID* dispids)
{
	if (dispids)
		for (UINT index = 0; index < nameCount; ++index)
			dispids[index] = DISPID_UNKNOWN;
	if (riid != IID_NULL)
		return DISP_E_UNKNOWNINTERFACE;
	if (m_automationController && !m_xmlScriptHost) return RPC_E_DISCONNECTED;
	if (!names || !dispids || nameCount == 0)
		return E_INVALIDARG;
	const DISPID extension = ScriptingMethodId(names[0]);
	if (extension != DISPID_UNKNOWN) {
		if (nameCount != 1) return DISP_E_UNKNOWNNAME;
		dispids[0] = extension; return S_OK;
	}

	CComPtr<ITypeInfo> typeInfo;
	HRESULT result = GetEmbeddedTypeInfo(&typeInfo);
	if (SUCCEEDED(result))
		result = typeInfo->GetIDsOfNames(names, nameCount, dispids);

	CString details;
	details.Format(L"lcid=%lu; names=%u; method=%s; dispid=%ld; source=embedded", lcid, nameCount,
		names[0] ? (LPCWSTR)StartupTrace::SanitizeLogText(names[0], 64) : L"-",
		SUCCEEDED(result) ? static_cast<long>(dispids[0]) : static_cast<long>(DISPID_UNKNOWN));
	const DISPID methodDispid = SUCCEEDED(result) ? dispids[0] : ExternalHelperMethodDispid(names[0]);
	const bool firstSuccessfulLookup = SUCCEEDED(result) && RecordFirstCall(g_successfulNameLookups, dispids[0]);
	const bool firstFailure = FAILED(result) && RecordFirstFailure(g_failedNameLookups, g_uniqueLookupFailures, methodDispid, result, names[0] ? names[0] : L"unknown");
	const bool logLookup = (FAILED(result) && firstFailure) || IsExternalTraceVerbose() || firstSuccessfulLookup;
	if (logLookup) { RecordLogged(g_loggedNameLookups, methodDispid); StartupTrace::DispatchResult(L"external", L"XH120", result, details); }
	return result;
}
static HRESULT InvokeRestoreBodySpaces(WORD flags, DISPPARAMS* parameters, bool followingSiblings)
{
	if (!(flags & DISPATCH_METHOD)) return DISP_E_MEMBERNOTFOUND;
	if (!parameters || parameters->cArgs != 2 || parameters->cNamedArgs) return DISP_E_BADPARAMCOUNT;
	const auto* arguments = reinterpret_cast<const unsigned char*>(parameters->rgvarg);
	if (!arguments) return E_POINTER;
	VARIANTARG marker = {}, root = {};
	FbeAutomation::ReadBorrowedVariant(arguments, marker);
	FbeAutomation::ReadBorrowedVariant(arguments + sizeof(marker), root);
	if (V_VT(&root) != VT_DISPATCH || !V_DISPATCH(&root) ||
		V_VT(&marker) != VT_BSTR || ::SysStringLen(V_BSTR(&marker)) != 1)
		return DISP_E_TYPEMISMATCH;
	return FbeVisualDom::RestoreBodySpaces(V_DISPATCH(&root), V_BSTR(&marker)[0], followingSiblings);
}

HRESULT ExternalHelper::Invoke(DISPID dispid, REFIID riid, LCID lcid, WORD flags, DISPPARAMS* parameters, VARIANT* resultValue, EXCEPINFO* exceptionInfo, UINT* argumentError)
{
    FBE_TRACE_ZONE("Scripting.Invoke");
	if (m_automationController && !m_xmlScriptHost) return RPC_E_DISCONNECTED;
	// A new modal dialog disables the owner and also blocks COM reentry into
	// document commands, including the immutable legacy dispatch methods.
	if (FbeScripts::extendedModalActive) return E_UNEXPECTED;
	if (m_binaryDocumentIdentity != GUID_NULL && !FB::Doc::BinaryOwner(m_binaryDocumentIdentity)) return E_UNEXPECTED;
	if (riid != IID_NULL)
		return DISP_E_UNKNOWNINTERFACE;
	if (argumentError)
		*argumentError = UINT_MAX;
	if (auto* invocation = FbeScripts::NoninteractiveInvocation()) {
		if (dispid == ReportBatchDialogDispid) {
			if (!(flags & DISPATCH_METHOD)) return DISP_E_MEMBERNOTFOUND;
			if (!parameters || parameters->cArgs != 1 || parameters->cNamedArgs) return DISP_E_BADPARAMCOUNT;
			if (!parameters->rgvarg) return E_POINTER;
			const auto& argument = parameters->rgvarg[0];
			if (argument.vt != VT_BSTR || !argument.bstrVal) return DISP_E_TYPEMISMATCH;
			if (invocation->interaction.IsEmpty())
				invocation->interaction.SetString(argument.bstrVal, static_cast<int>((std::min)(::SysStringLen(argument.bstrVal), 64u)));
			return S_OK;
		}
		if (const auto* restricted = BatchRestrictedMethod(dispid)) {
			if (invocation->interaction.IsEmpty()) invocation->interaction = restricted;
			return E_ACCESSDENIED;
		}
	}
	if (dispid == ResolveScriptDialogDispid) {
        if (!(flags & DISPATCH_METHOD)) return DISP_E_MEMBERNOTFOUND;
        if (!parameters || parameters->cArgs != 1 || parameters->cNamedArgs) return DISP_E_BADPARAMCOUNT;
        if (!parameters->rgvarg) return E_POINTER;
        if (!FbeScripts::CurrentExecutionContext()) return E_UNEXPECTED;
        const auto& argument = parameters->rgvarg[0];
        if (argument.vt != VT_BSTR || !argument.bstrVal) return DISP_E_TYPEMISMATCH;
        try {
            CComVariant value(FbeScripts::ResolveScriptDialogUrl(CString(argument.bstrVal, ::SysStringLen(argument.bstrVal))));
            return resultValue ? value.Detach(resultValue) : S_OK;
        } catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }
        catch (const CAtlException& error) { return error.m_hr; }
    }
	if (dispid == RestoreBodySpacesDispid || dispid == RestoreBodySpacesFromDispid)
		return InvokeRestoreBodySpaces(flags, parameters, dispid == RestoreBodySpacesFromDispid);
	if (dispid == BinaryMetadataDispid) {
		if (!(flags & DISPATCH_METHOD)) return DISP_E_MEMBERNOTFOUND;
		if (!parameters || parameters->cArgs != 1 || parameters->cNamedArgs) return DISP_E_BADPARAMCOUNT;
		if (!parameters->rgvarg) return E_POINTER;
		const auto& argument = parameters->rgvarg[0];
		if (argument.vt != VT_BSTR || !argument.bstrVal) return DISP_E_TYPEMISMATCH;
		auto* owner = FB::Doc::BinaryOwner(m_binaryDocumentIdentity);
		if (!owner) return E_UNEXPECTED;
		try {
			CComVariant value(owner->BinaryInfo(CString(argument.bstrVal, ::SysStringLen(argument.bstrVal))));
			return resultValue ? value.Detach(resultValue) : S_OK;
		} catch (const _com_error& error) { return error.Error(); }
		catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }
		catch (const CAtlException& error) { return error.m_hr; }
	}
	if (dispid == 1005) {
		if (!(flags & DISPATCH_METHOD)) return DISP_E_MEMBERNOTFOUND;
		if (!parameters || parameters->cArgs != 1) return DISP_E_BADPARAMCOUNT;
		if (!parameters->rgvarg) return E_POINTER;
		CComVariant value(parameters->rgvarg[0]);
		if (FAILED(value.ChangeType(VT_BSTR))) return DISP_E_TYPEMISMATCH;
		FB::Doc* owner = FB::Doc::BinaryOwner(m_binaryDocumentIdentity);
		return owner ? owner->m_body.SetGeneratedDocumentId(value.bstrVal) : E_UNEXPECTED;
	}
	if (dispid == 1004) {
		if (!(flags & DISPATCH_METHOD)) return DISP_E_MEMBERNOTFOUND;
		if (parameters && parameters->cArgs != 0) return DISP_E_BADPARAMCOUNT;
		if (!::IsWindow(m_xmlScriptHost)) return E_UNEXPECTED;
		return ::PostMessageW(m_xmlScriptHost, WM_COMMAND, ID_EDIT_ADDBINARY, 0) ? S_OK : E_FAIL;
	}
	if ((dispid >= 100 && dispid < 100 + static_cast<DISPID>(_countof(ScriptingMethods))) ||
		(dispid >= 1000 && dispid <= 1003) || dispid == ScriptBooleanArgumentDispid) {
		HRESULT result;
		try { result = InvokeScriptingExtension(dispid, flags, parameters, resultValue, exceptionInfo, argumentError); }
		catch (const _com_error& error) { result = error.Error(); }
		catch (const std::bad_alloc&) { result = E_OUTOFMEMORY; }
		catch (const CAtlException& error) { result = error.m_hr; }
		if (FAILED(result) && result != DISP_E_EXCEPTION && dispid >= 100 && dispid < 100 + static_cast<DISPID>(_countof(ScriptingMethods)) && dispid != 145 && ScriptingMethods[dispid - 100])
			FbeScripts::RecordApiFailure(ScriptingMethods[dispid - 100], result);
		return result;
	}

	const bool trace = IsLoadDiagnosticMethod(dispid);
	const bool knownMethod = wcscmp(ExternalHelperMethodName(dispid), L"other") != 0;
	const bool verbose = IsExternalTraceVerbose();
	const bool logInvokeBegin = trace && verbose;
	CString begin;
	begin.Format(L"dispid=%ld; method=%s; flags=0x%04X; lcid=%lu; args=%u; types=[%s]", static_cast<long>(dispid), ExternalHelperMethodName(dispid), flags, lcid, parameters ? parameters->cArgs : 0, (LPCWSTR)ExternalHelperArgumentTypes(parameters));
	if (logInvokeBegin)
		StartupTrace::Event(L"external", L"XH130", begin);

	CComPtr<ITypeInfo> typeInfo;
	HRESULT result = GetEmbeddedTypeInfo(&typeInfo);
	if (SUCCEEDED(result))
		result = typeInfo->Invoke(static_cast<IExternalHelper*>(this), dispid, flags, parameters, resultValue, exceptionInfo, argumentError);

	CComPtr<IErrorInfo> errorInfo;
	if (FAILED(result))
		::GetErrorInfo(0, &errorInfo);
	HRESULT (STDMETHODCALLTYPE *deferredFillIn)(EXCEPINFO*) = exceptionInfo ? exceptionInfo->pfnDeferredFillIn : NULL;
	if (exceptionInfo) exceptionInfo->pfnDeferredFillIn = NULL;
	if (deferredFillIn) deferredFillIn(exceptionInfo);

	const bool firstSuccessfulInvoke = SUCCEEDED(result) && knownMethod && RecordFirstCall(g_successfulInvokes, dispid);
	const bool firstFailure = FAILED(result) && RecordFirstFailure(g_failedInvokes, g_uniqueInvokeFailures, dispid, result, ExternalHelperMethodName(dispid));
	const bool logInvokeResult = (trace && (verbose || firstSuccessfulInvoke)) || firstFailure;
	if (logInvokeResult)
	{
		if (!logInvokeBegin && trace)
			StartupTrace::Event(L"external", L"XH130", begin);
		CString argumentText;
		if (!argumentError || *argumentError == UINT_MAX) argumentText = L"none";
		else argumentText.Format(L"%u", *argumentError);
		CString details;
		VARIANT borrowedResult = {};
		const unsigned int resultType = FbeAutomation::ReadBorrowedVariant(resultValue, borrowedResult) ? static_cast<unsigned int>(V_VT(&borrowedResult)) : VT_EMPTY;
		details.Format(L"dispid=%ld; method=%s; result-type=VT_%u; argument-error=%s; excep.wCode=%u; excep.scode=0x%08lX; excep.helpContext=%lu", static_cast<long>(dispid), ExternalHelperMethodName(dispid), resultType, (LPCWSTR)argumentText, exceptionInfo ? exceptionInfo->wCode : 0, static_cast<unsigned long>(exceptionInfo ? exceptionInfo->scode : S_OK), exceptionInfo ? exceptionInfo->dwHelpContext : 0);
		details += StartupTrace::FormatComExceptionMetadata(exceptionInfo, errorInfo);
				RecordLogged(g_loggedInvokes, dispid);
		StartupTrace::DispatchResult(L"external", FAILED(result) ? L"XH140" : L"XH131", result, details);
	}
	if (errorInfo) ::SetErrorInfo(0, errorInfo);
	return result;
}
static CString GetCurrentDocumentFilePath(const CString* filename, const bool* namevalid)
{
	if (filename == NULL || namevalid == NULL || !*namevalid || filename->IsEmpty())
		return CString();

	const DWORD required = ::GetFullPathName(*filename, 0, NULL, NULL);
	if (required == 0)
		return CString();

	std::vector<wchar_t> path(static_cast<size_t>(required));
	const DWORD written = ::GetFullPathName(*filename, required, path.data(), NULL);
	return written > 0 && written < required ? CString(path.data()) : CString();
}

HRESULT ExternalHelper::ChangeClassicUndoUnit(IDispatch* document, BSTR name, bool begin)
{
    if (!document || !::IsWindow(m_xmlScriptHost)) return E_INVALIDARG;
    try {
        XmlScriptApiRequest request(XmlScriptApiOperation::AutomationUndo);
        request.classicCompatibility = m_automationDocument && m_automationDocument.IsEqualObject(document);
        request.binaryDocumentIdentity = m_binaryDocumentIdentity;
        request.arguments.emplace_back(document);
        request.arguments.emplace_back(name);
        request.scriptingMethod = begin ? 1 : 2;
        if (!::SendMessageW(m_xmlScriptHost, AU::WM_XML_SCRIPT_API, 0, reinterpret_cast<LPARAM>(&request))) return E_UNEXPECTED;
        if (FAILED(request.error) && !request.message.IsEmpty())
            return AtlReportError(GUID_NULL, request.message, GUID_NULL, request.error);
        return request.error;
    } catch (const CAtlException& error) { return error.m_hr; }
    catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }
}

CString ExternalHelper::DocumentFilePath() const
{
	if (m_binaryDocumentIdentity != GUID_NULL && !FB::Doc::BinaryOwner(m_binaryDocumentIdentity)) return CString();
	if (!m_automationController) return GetCurrentDocumentFilePath(m_document_filename, m_document_namevalid);
	XmlScriptApiRequest request(XmlScriptApiOperation::AutomationDocumentPath);
	if (::IsWindow(m_xmlScriptHost))
		::SendMessage(m_xmlScriptHost, AU::WM_XML_SCRIPT_API, 0, reinterpret_cast<LPARAM>(&request));
	return request.resultText;
}

HRESULT ExternalHelper::GetDocumentFilePath(BSTR* path)
{
	if (path == NULL)
		return E_POINTER;

	*path = DocumentFilePath().AllocSysString();
	return S_OK;
}

HRESULT ExternalHelper::GetDocumentFileName(BSTR* name)
{
	if (name == NULL)
		return E_POINTER;

	const CString path = DocumentFilePath();
	const int separator = path.ReverseFind(L'\\');
	const CString result = path.IsEmpty() ? CString() : (separator >= 0 ? path.Mid(separator + 1) : path);
	*name = result.AllocSysString();
	return S_OK;
}

HRESULT ExternalHelper::GetDocumentDirectory(BSTR* directory)
{
	if (directory == NULL)
		return E_POINTER;

	const CString path = DocumentFilePath();
	if (path.IsEmpty())
	{
		*directory = ::SysAllocString(L"");
		return S_OK;
	}

	const int separator = path.ReverseFind(L'\\');
	CString result;
	if (separator == 2 && path.GetLength() >= 3 && path[1] == L':')
		result = path.Left(3);
	else if (separator > 0)
		result = path.Left(separator);
	*directory = result.AllocSysString();
	return S_OK;
}

namespace
{
using FbeScripts::JsonEscape;

CString SourceDiagnosticJson(const XmlScriptApiRequest& diagnostic)
{
	CString json;
	json.Format(L"{\"valid\":%s,\"message\":\"%s\",\"line\":%d,\"column\":%d}",
		diagnostic.valid ? L"true" : L"false", static_cast<LPCWSTR>(JsonEscape(diagnostic.message)),
		diagnostic.line, diagnostic.column);
	return json;
}

bool SendXmlScriptRequest(HWND host, XmlScriptApiRequest& request)
{
	return host != NULL && ::IsWindow(host) && ::SendMessage(host, AU::WM_XML_SCRIPT_API, 0, reinterpret_cast<LPARAM>(&request)) != 0;
}
}

HRESULT ExternalHelper::GetSourceText(BSTR* text) try
{
	if(!text) return E_POINTER;
	*text = NULL;
	XmlScriptApiRequest request(XmlScriptApiOperation::GetSourceText);
	if(!SendXmlScriptRequest(m_xmlScriptHost, request) || !request.succeeded)
	{
		m_lastSourceDiagnostic = request;
		if (request.error == E_OUTOFMEMORY) {
			if (m_lastSourceDiagnostic.message.IsEmpty()) m_lastSourceDiagnostic.message = L"Out of memory.";
			return E_OUTOFMEMORY;
		}
		if(m_lastSourceDiagnostic.message.IsEmpty()) m_lastSourceDiagnostic.message = L"No document is open.";
		return S_OK;
	}
	m_lastSourceDiagnostic = request;
	if (!RuntimeTests::ConsumeXmlMemoryFault(L"get-source-bstr"))
		*text = ::SysAllocStringLen(request.resultText.GetString(), static_cast<UINT>(request.resultText.GetLength()));
	if (*text) return S_OK;
	m_lastSourceDiagnostic.succeeded = false;
	m_lastSourceDiagnostic.valid = false;
	m_lastSourceDiagnostic.error = E_OUTOFMEMORY;
	m_lastSourceDiagnostic.resultText.Empty();
	m_lastSourceDiagnostic.message = L"Out of memory.";
	return E_OUTOFMEMORY;
}
catch (const _com_error& error) { return error.Error(); }
catch (const CAtlException& error) { return error.m_hr; }
catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }
catch (...) { return E_UNEXPECTED; }

HRESULT ExternalHelper::ValidateSourceText(BSTR text, BOOL* valid) try
{
	if(!valid) return E_POINTER;
	*valid = FALSE;
	CString candidate(text ? text : L"");
	// Keep the JSON encoder covered by a deterministic message. MSXML parser
	// messages vary by installed parser/localization and cannot reliably supply
	// every JSON control character. This path exists only in the isolated
	// window.external runtime scenario and is never reachable in normal FBE use.
	if(IsFbeRuntimeTestScenario(L"xml-script-com-runtime") && candidate == L"__FBE_XML_DIAGNOSTIC_ESCAPE_PROBE__")
	{
		m_lastSourceDiagnostic = XmlScriptApiRequest(XmlScriptApiOperation::ValidateSourceText);
		m_lastSourceDiagnostic.message = L"quote \" slash \\ carriage\r\nline\ttab";
		m_lastSourceDiagnostic.line = 7;
		m_lastSourceDiagnostic.column = 11;
		return S_OK;
	}
	XmlScriptApiRequest request(XmlScriptApiOperation::ValidateSourceText); request.text = &candidate;
	SendXmlScriptRequest(m_xmlScriptHost, request);
	m_lastSourceDiagnostic = request;
	if(m_lastSourceDiagnostic.message.IsEmpty() && !request.succeeded) m_lastSourceDiagnostic.message = L"No document is open.";
	*valid = request.valid ? TRUE : FALSE;
	return S_OK;
}
catch (const _com_error& error) { return error.Error(); }
catch (const CAtlException& error) { return error.m_hr; }
catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }
catch (...) { return E_UNEXPECTED; }

HRESULT ExternalHelper::GetLastSourceDiagnostic(BSTR* diagnosticJson) try
{
	if(!diagnosticJson) return E_POINTER;
	*diagnosticJson = nullptr;
	const CString json = SourceDiagnosticJson(m_lastSourceDiagnostic);
	*diagnosticJson = ::SysAllocStringLen(json.GetString(), static_cast<UINT>(json.GetLength()));
	return *diagnosticJson ? S_OK : E_OUTOFMEMORY;
}
catch (const _com_error& error) { return error.Error(); }
catch (const CAtlException& error) { return error.m_hr; }
catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }
catch (...) { return E_UNEXPECTED; }

HRESULT ExternalHelper::ApplySourceText(BSTR text, BSTR action, BOOL* applied) try
{
	if(!applied) return E_POINTER;
	*applied = FALSE;
	CString candidate(text ? text : L""), operation(action ? action : L"");
	XmlScriptApiRequest request(XmlScriptApiOperation::ApplySourceText); request.text = &candidate; request.action = &operation;
	SendXmlScriptRequest(m_xmlScriptHost, request);
	m_lastSourceDiagnostic = request;
	if(m_lastSourceDiagnostic.message.IsEmpty() && !request.succeeded) m_lastSourceDiagnostic.message = L"No document is open.";
	*applied = request.valid ? TRUE : FALSE;
	return S_OK;
}
catch (const _com_error& error) { return error.Error(); }
catch (const CAtlException& error) { return error.m_hr; }
catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }
catch (...) { return E_UNEXPECTED; }
struct Lang
{
	CString id;
	CString text;
};

static CSimpleArray<CString> g_lang_groups;
static CSimpleArray<Lang> g_langs;

static void FillDescElements()
{
	g_desc_elements.RemoveAll();
	DescElement elem;
	elem.groupid = 1;
	wchar_t buf[MAX_LOAD_STRING + 1];
	if(FbeLoadString(_Module.GetResourceInstance(), IDS_DMS_TI, buf, MAX_LOAD_STRING))
		elem.text = buf;
	g_desc_elements.Add(L"ti_group", elem);
	if(FbeLoadString(_Module.GetResourceInstance(), IDS_DMS_GENRE_M, buf, MAX_LOAD_STRING))
		elem.text = buf;
	g_desc_elements.Add(L"ti_genre_match", elem);
	if(FbeLoadString(_Module.GetResourceInstance(), IDS_DMS_KW, buf, MAX_LOAD_STRING))
		elem.text = buf;
	g_desc_elements.Add(L"ti_kw", elem);
	if(FbeLoadString(_Module.GetResourceInstance(), IDS_DMS_AUTHOR, buf, MAX_LOAD_STRING))
		elem.text = buf;
	g_desc_elements.Add(L"ti_nic_mail_web", elem);
	elem.groupid = 2;
	if(FbeLoadString(_Module.GetResourceInstance(), IDS_DMS_DI, buf, MAX_LOAD_STRING))
		elem.text = buf;
	g_desc_elements.Add(L"di_group", elem);
	if(FbeLoadString(_Module.GetResourceInstance(), IDS_DMS_ID, buf, MAX_LOAD_STRING))
		elem.text = buf;
	g_desc_elements.Add(L"di_id", elem);
	elem.groupid = 0;
	if(FbeLoadString(_Module.GetResourceInstance(), IDS_DMS_STI, buf, MAX_LOAD_STRING))
		elem.text = buf;
	g_desc_elements.Add(L"sti_all", elem);
	if(FbeLoadString(_Module.GetResourceInstance(), IDS_DMS_CI, buf, MAX_LOAD_STRING))
		elem.text = buf;
	g_desc_elements.Add(L"ci_all", elem);
}

// genre list helper
static void LoadGenres()
{
	FILE *fp = nullptr;
  const CString file_name = _Settings.ResolveGenreCatalogFileName();
  // Modification by Pilgrim 
  try{
	fp=_tfopen(U::GetProgDirFile(file_name), _T("rb"));
  }catch(...){
  }
  if(!fp){
	  U::MessageBox(MB_OK|MB_ICONERROR, IDR_MAINFRAME, IDS_GENRES_LIST_MSG, static_cast<LPCWSTR>(file_name));
	  return;
  }

  g_genre_groups.RemoveAll();
  g_genres.RemoveAll();

  char	  buffer[1024];
  while (fgets(buffer,sizeof(buffer),fp)) {
    size_t	  l=strlen(buffer);
    if (l>0 && buffer[l-1]=='\n') 
      buffer[--l]='\0';
    if (l>0 && buffer[l-1]=='\r')
      buffer[--l]='\0';

    if (buffer[0] && buffer[0]!=' ') {
	  CA2W tmp(buffer, 65001);
      CString name(tmp);
      name.Replace(_T("&"),_T("&&"));
      g_genre_groups.Add(name);
    } else {
      char  *p=strchr(buffer+1,' ');
      if (!p || p==buffer+1)
	continue;
      *p++='\0';
      Genre   g;
      g.groupid=g_genre_groups.GetSize()-1;
      g.id=buffer+1;
	  CA2W tmp(p, 65001);
      g.text.SetString(tmp);
      g.text.Replace(_T("&"),_T("&&"));
      g_genres.Add(g);
    }
  }
	fclose(fp);
}

static HMENU MakeGenresMenu()
{
	CMenu ret;
	ret.CreatePopupMenu();

	CMenu cur;
	int g=-1;
	for(int i=0; i < g_genres.GetSize(); ++i)
	{
		if(g_genres[i].groupid != g)
		{
			g = g_genres[i].groupid;
			cur.Detach();
			cur.CreatePopupMenu();
			ret.AppendMenu(MF_POPUP | MF_STRING, reinterpret_cast<UINT_PTR>(static_cast<HMENU>(cur)), g_genre_groups[g]);
		}
	cur.AppendMenu(MF_STRING, i + MENU_BASE, g_genres[i].text);
	}
	cur.Detach();

	return ret.Detach();
}

static HMENU MakeDescComponentsMenu()
{
	CMenu ret;
	ret.CreatePopupMenu();

	CMenu cur;
	int g=-1;
	for (int i=0;i<g_desc_elements.GetSize();++i) 
	{
		const DescElement& descElement = g_desc_elements.GetValueAt(i);
		const CString& descKey = g_desc_elements.GetKeyAt(i);
		if(descElement.groupid==0)
		{
			ret.AppendMenu(MF_STRING,i+MENU_BASE,descElement.text);
			bool ext = _Settings.GetExtElementStyle(descKey);
			if(ext)
			{
				ret.CheckMenuItem(i+MENU_BASE, MF_CHECKED);
			}
			else
			{
				ret.CheckMenuItem(i+MENU_BASE, MF_UNCHECKED);
			}
			continue;
		}
		
		if (descElement.groupid!=g) 
		{
			g=descElement.groupid;
			cur.Detach();
			cur.CreatePopupMenu();
			ret.AppendMenu(MF_POPUP|MF_STRING,reinterpret_cast<UINT_PTR>(static_cast<HMENU>(cur)),descElement.text);
			continue;
		}
		cur.AppendMenu(MF_STRING,i+MENU_BASE,descElement.text);
		bool ext = _Settings.GetExtElementStyle(descKey);
		if(ext)
		{
			cur.CheckMenuItem(i + MENU_BASE, MF_CHECKED);
		}
		else
		{
			cur.CheckMenuItem(i + MENU_BASE, MF_UNCHECKED);
		}
	}
	cur.Detach();

	return ret.Detach();
}

HRESULT ExternalHelper::GenrePopup(IDispatch */* unused: obj */,LONG x,LONG y,BSTR *name)
{
	LoadGenres();
	CMenu popup;
	popup.Attach(MakeGenresMenu());
	if(popup)
	{
		UINT cmd = popup.TrackPopupMenu(TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, x, y, ::GetActiveWindow());
		popup.DestroyMenu();
		cmd -= MENU_BASE;
		if(cmd < (UINT)g_genres.GetSize())
		{
			*name = g_genres[cmd].id.AllocSysString();
			return S_OK;
		}
	}
	*name = NULL;
	return S_OK;
}

// Modification by Pilgrim

// lang list helper
/*static void	    LoadLangs() {
	FILE	  *fp;
	try{
	  fp=_tfopen(U::GetProgDirFile(_T("languages.txt")),_T("rb"));
    }catch(...){
	}

	if(!fp){
		U::MessageBox(MB_OK|MB_ICONERROR,_T("FBE"),
			  _T("Cannot open language data file '%s'."),_T("languages.txt"));
		return;
	}

	g_lang_groups.RemoveAll();
	g_langs.RemoveAll();

	char	  buffer[1024];
	while (fgets(buffer,sizeof(buffer),fp)) {
		size_t	  l=strlen(buffer);
		if (l>0 && buffer[l-1]=='\n')
			buffer[--l]='\0';
		if (l>0 && buffer[l-1]=='\r')
			buffer[--l]='\0';

		char  *p=strchr(buffer+1,'|');
		if (!p || p==buffer+1)
			continue;
		*p++='\0';
		Lang   g;
		g.text=buffer;
		g.id=p;
		g.id.Replace(_T("&"),_T("&&"));
		g_langs.Add(g);
	}
	fclose(fp);
}*/

static CMenu MakeLangsMenu()
{
	CMenu cur;
	cur.CreatePopupMenu();

	for(int i = 0;i < g_langs.GetSize(); ++i)
	{
		cur.AppendMenu(MF_STRING, i + MENU_BASE, g_langs[i].text);
	}

	return cur.Detach();
}

static CMenu MakeExtendMenu()
{
	CMenu cur;
	cur.CreatePopupMenu();

	for (int i = 0; i < g_langs.GetSize(); ++i)
	{
		cur.AppendMenu(MF_STRING, i + MENU_BASE, g_langs[i].text);
	}

	return cur.Detach();
}

/*HRESULT	ExternalHelper::LangPopup(IDispatch *obj,LONG x,LONG y,BSTR *name) {
	LoadLangs();
	CMenu	  popup=MakeLangsMenu();
	if (popup) {
		UINT  cmd=popup.TrackPopupMenu(
			TPM_RETURNCMD|TPM_LEFTALIGN|TPM_TOPALIGN,
			x,y,::GetActiveWindow()
			);
		popup.DestroyMenu();
		cmd-=MENU_BASE;
		if (cmd<(UINT)g_langs.GetSize()) {
			*name=g_langs[cmd].id.AllocSysString();
			return S_OK;
		}
	}
	*name=NULL;
	return S_OK;
}

HRESULT	ExternalHelper::SrcLangPopup(IDispatch *obj,LONG x,LONG y,BSTR *name) {
	LoadLangs();
	CMenu	  popup=MakeLangsMenu();
	if (popup) {
		UINT  cmd=popup.TrackPopupMenu(
			TPM_RETURNCMD|TPM_LEFTALIGN|TPM_TOPALIGN,
			x,y,::GetActiveWindow()
			);
		popup.DestroyMenu();
		cmd-=MENU_BASE;
		if (cmd<(UINT)g_langs.GetSize()) {
			*name=g_langs[cmd].id.AllocSysString();
			return S_OK;
		}
	}
	*name=NULL;
	return S_OK;
}

HRESULT	ExternalHelper::STILangPopup(IDispatch *obj,LONG x,LONG y,BSTR *name) {
	LoadLangs();
	CMenu	  popup=MakeLangsMenu();
	if (popup) {
		UINT  cmd=popup.TrackPopupMenu(
			TPM_RETURNCMD|TPM_LEFTALIGN|TPM_TOPALIGN,
			x,y,::GetActiveWindow()
			);
		popup.DestroyMenu();
		cmd-=MENU_BASE;
		if (cmd<(UINT)g_langs.GetSize()) {
			*name=g_langs[cmd].id.AllocSysString();
			return S_OK;
		}
	}
	*name=NULL;
	return S_OK;
}

HRESULT	ExternalHelper::STISrcLangPopup(IDispatch *obj,LONG x,LONG y,BSTR *name) {
	LoadLangs();
	CMenu	  popup=MakeLangsMenu();
	if (popup) {
		UINT  cmd=popup.TrackPopupMenu(
			TPM_RETURNCMD|TPM_LEFTALIGN|TPM_TOPALIGN,
			x,y,::GetActiveWindow()
			);
		popup.DestroyMenu();
		cmd-=MENU_BASE;
		if (cmd<(UINT)g_langs.GetSize()) {
			*name=g_langs[cmd].id.AllocSysString();
			return S_OK;
		}
	}
	*name=NULL;
	return S_OK;
}*/

HRESULT ExternalHelper::DescShowMenu(IDispatch */* unused: obj */, LONG x,LONG y, BSTR* element_id)
{
	FillDescElements();
	CMenu popup;
	popup.Attach(MakeDescComponentsMenu());
	if(popup)
	{
		UINT cmd = popup.TrackPopupMenu(TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, x, y, ::GetActiveWindow());
		if(!cmd)
		{
			popup.DestroyMenu();
			return S_OK;
		}
		
		popup.DestroyMenu();
		cmd -= MENU_BASE;
		if(cmd < (UINT)g_desc_elements.GetSize()) 
		{
			DescElement elem = g_desc_elements.GetValueAt(cmd);
			*element_id = g_desc_elements.GetKeyAt(cmd).AllocSysString();
			return S_OK;
		}
	}

	return S_OK;
}

#include "scripts/ScriptingApi.inl"
#include "scripts/ScriptingDocumentAutomationDispatch.inl"
