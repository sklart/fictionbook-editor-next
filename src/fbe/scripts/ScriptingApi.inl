// Included by ExternalHelper.cpp; the legacy dual interface stays immutable.
#include "ScriptingDialogs.inl"
#include "ScriptingStage2.inl"
#include "ScriptingDiagnostics.inl"
#include "ScriptingBinary.inl"
#include "ScriptingStage3C.inl"
#include "ScriptingStage3D.inl"
#include "ScriptingFileOperations.inl"
#include "ScriptBatchJson.h"
#include "ScriptReportDialogs.inl"
#include "ScriptFormDialog.inl"

namespace FbeScripts::ReportDialogs {
inline HRESULT Invoke(HWND owner, DISPID method, WORD flags, DISPPARAMS* parameters,
    VARIANT* result, UINT* argumentError)
{
    if (!(flags & DISPATCH_METHOD)) return DISP_E_MEMBERNOTFOUND;
    if (parameters && parameters->cNamedArgs) return DISP_E_NONAMEDARGS;
    const UINT count = parameters ? parameters->cArgs : 0;
    const UINT required = method == ShowForm || method == ShowTable ? 1u : 2u;
    if (count < required || count > required + static_cast<UINT>(method == ShowPreview)) return DISP_E_BADPARAMCOUNT;
    if (!parameters->rgvarg) return E_POINTER;
    if (!::IsWindow(owner)) return E_UNEXPECTED;
    CComVariant args[3];
    for (UINT i = 0; i < count; ++i) {
        CheckError(::VariantCopyInd(&args[i], &parameters->rgvarg[count - i - 1]));
        if (i == required && (args[i].vt == VT_EMPTY ||
            (args[i].vt == VT_ERROR && args[i].scode == DISP_E_PARAMNOTFOUND))) continue;
        if (args[i].vt != VT_BSTR) {
            if (argumentError) *argumentError = count - i - 1;
            return DISP_E_TYPEMISMATCH;
        }
    }
    CString json;
    if (method == ShowForm) {
        const auto form = ParseForm(args[0].bstrVal);
        json = FormDialog(form).Show(owner);
    } else if (method == ShowTable) {
        const auto table = ParseTable(args[0].bstrVal);
        json = ReportDialog(&table, table.title, CString()).Show(owner);
    } else {
        const auto text = [](BSTR raw, int limit) {
            CString value(raw, ::SysStringLen(raw));
            if (!ExtendedDialogs::ValidText(value, limit)) CheckError(E_INVALIDARG);
            return value;
        };
        if (method == ShowTextReport) {
            json = ReportDialog(nullptr, text(args[0].bstrVal, 512), text(args[1].bstrVal, 512 * 1024)).Show(owner);
        } else {
            auto title = FbeLoadRuntimeStringByKey(L"fbe.scripting.preview.title", L"Preview changes");
            bool fold = false;
            if (args[2].vt == VT_BSTR) for (const auto& member : ReadJsonObject(BatchJson(args[2].bstrVal))) {
                if (member.first == L"title") {
                    title = ReadJsonText(member.second);
                    if (!ExtendedDialogs::ValidText(title, 512)) CheckError(E_INVALIDARG);
                } else if (member.first == L"collapseUnchanged" && (member.second == L"true" || member.second == L"false"))
                    fold = member.second == L"true";
                else CheckError(E_INVALIDARG);
            }
            const auto diff = Diff(text(args[0].bstrVal, 256 * 1024), text(args[1].bstrVal, 256 * 1024));
            json = ReportDialog(nullptr, title, CString(), &diff, fold).Show(owner);
        }
    }
    CComVariant value(json);
    return result ? value.Detach(result) : S_OK;
}
}
HRESULT ExternalHelper::InvokeScriptingExtension(DISPID dispid, WORD flags, DISPPARAMS* parameters,
    VARIANT* result, EXCEPINFO* exceptionInfo, UINT* argumentError)
{
    if (dispid >= FbeScripts::ShowForm && dispid <= FbeScripts::ShowPreview)
        return FbeScripts::ReportDialogs::Invoke(m_xmlScriptHost, dispid, flags, parameters, result, argumentError);
    if (dispid >= FbeScripts::ListFiles && dispid <= FbeScripts::AreSameDirectory)
        return FbeScripts::FileOperations::Invoke(dispid, flags, parameters, result, argumentError);
    if (dispid == 1002 || dispid == 1003) {
        if (!(flags & DISPATCH_METHOD)) return DISP_E_MEMBERNOTFOUND;
        if (!parameters || parameters->cArgs != 2 || parameters->cNamedArgs) return DISP_E_BADPARAMCOUNT;
        if (!parameters->rgvarg) return E_POINTER;
        XmlScriptApiRequest request(XmlScriptApiOperation::ScriptingDocumentOperation);
        request.scriptingMethod = dispid; request.arguments.resize(2);
        request.binaryDocumentIdentity = m_binaryDocumentIdentity;
        for (UINT index = 0; index < 2; ++index)
            CheckError(::VariantCopyInd(&request.arguments[index], &parameters->rgvarg[1 - index]));
        if (request.arguments[0].vt != VT_BSTR) return DISP_E_TYPEMISMATCH;
        if (request.arguments[1].vt != VT_DISPATCH && request.arguments[1].vt != VT_NULL && request.arguments[1].vt != VT_EMPTY) return DISP_E_TYPEMISMATCH;
        if (!SendXmlScriptRequest(m_xmlScriptHost, request)) return E_UNEXPECTED;
        if (FAILED(request.error)) return request.error;
        return result ? request.returnValue.Detach(result) : S_OK;
    }
    if (FbeScripts::UsesDocumentAutomation(dispid) ||
        (dispid == 166 && parameters && parameters->cArgs == 1 && FbeScripts::UsesClassicCompatibility()))
        return InvokeDocumentAutomation(dispid, flags, parameters, result, exceptionInfo, argumentError);
    if (dispid == 116 || dispid == 117 || dispid == FbeScripts::SelectFile || dispid == FbeScripts::SelectFiles)
        return FbeScripts::Dialogs::InvokeSelection(m_xmlScriptHost, dispid, flags, parameters, result, argumentError);
    if (dispid >= 164 && dispid <= 168) return FbeScripts::InvokeStage3D(m_xmlScriptHost, dispid, flags, parameters, result, argumentError);
    if (dispid >= 153 && dispid <= 163) return FbeScripts::InvokeStage3C(m_xmlScriptHost, dispid, flags, parameters, result, argumentError);
    if (dispid >= 147 && dispid <= 152) return FbeScripts::InvokeBinary(m_xmlScriptHost, dispid, flags, parameters, result, argumentError);
    if (dispid >= 143 && dispid <= 146) return FbeScripts::InvokeStage3A(m_xmlScriptHost, dispid, flags, parameters, result, argumentError);
    if (dispid >= 119 && dispid <= 142) return FbeScripts::InvokeStage2(m_xmlScriptHost, dispid, flags, parameters, result, argumentError);
    if (!(flags & DISPATCH_METHOD)) return DISP_E_MEMBERNOTFOUND;
    if (parameters && parameters->cNamedArgs) return DISP_E_NONAMEDARGS;
    const UINT count = parameters ? parameters->cArgs : 0;
    const UINT expected = dispid == 111 || dispid == 112 ? 2 :
        (dispid == 101 || dispid == 113 || dispid == 115 || dispid == 118 ||
            dispid == FbeScripts::SetScriptResult || dispid == ScriptBooleanArgumentDispid || dispid == 1000 || dispid == 1001 ? 1 : 0);
    if (count != expected) return DISP_E_BADPARAMCOUNT;
    if (count && (!parameters || !parameters->rgvarg)) return E_POINTER;
    if (dispid >= 111 && dispid <= 114) {
        CComVariant name, value;
        if (count) {
            HRESULT hr = ::VariantCopyInd(&name, &parameters->rgvarg[count - 1]);
            if (FAILED(hr)) return hr;
            if (name.vt != VT_BSTR) { if (argumentError) *argumentError = count - 1; return DISP_E_TYPEMISMATCH; }
        }
        HRESULT hr = FbeScripts::SettingsStore::Access(static_cast<int>(dispid - 111),
            count ? CString(name.bstrVal, ::SysStringLen(name.bstrVal)) : CString(),
            count == 2 ? &parameters->rgvarg[0] : NULL, &value);
        if (FAILED(hr)) return hr;
        return result ? value.Detach(result) : S_OK;
    }
    CComVariant argument;
    if (count) {
        HRESULT hr = ::VariantCopyInd(&argument, &parameters->rgvarg[0]);
        if (FAILED(hr)) return hr;
        const VARTYPE type = static_cast<VARTYPE>(dispid == 1001 ? VT_I4 : VT_BSTR);
        if (argument.vt != type) { if (argumentError) *argumentError = 0; return DISP_E_TYPEMISMATCH; }
    }
    CComVariant value;
    if (dispid == 115 || dispid == 118) {
        value = FbeScripts::Dialogs::Show(m_xmlScriptHost, dispid, argument.bstrVal);
        return result ? value.Detach(result) : S_OK;
    }
    const FbeScripts::ScriptExecutionContext* context = FbeScripts::CurrentExecutionContext();
    CString text;
    switch (dispid) {
    case 100: value = L"1.6.0"; break;
    case 101: {
        DISPID id = DISPID_UNKNOWN; LPOLESTR name = argument.bstrVal;
        const bool exists = name && name[0] && name[0] != L'_' && wcslen(name) == ::SysStringLen(argument.bstrVal) &&
            SUCCEEDED(GetIDsOfNames(IID_NULL, &name, 1, LOCALE_USER_DEFAULT, &id));
        value = exists; break;
    }
    case 102: value = L"{\"schemaVersion\":1,\"apiVersion\":\"1.6.0\",\"capabilities\":{\"scriptContext\":true,\"environment\":true,\"scriptSettings\":true,\"fileDialogs\":true,\"inputBoxEx\":true,\"selection\":true,\"documentUpdate\":true,\"progress\":true,\"textFiles\":true,\"paths\":true,\"documentValidation\":true,\"logging\":true,\"scriptingErrors\":true,\"binaryReadExport\":true,\"binaryObjects\":true,\"extendedDialogs\":true,\"clipboardText\":true,\"clipboardHtml\":true,\"statusStack\":true,\"documentSave\":true,\"documentCopies\":true,\"documentSerialization\":true,\"documentLifecycle\":true,\"documentXml\":true,\"documentEncoding\":true,\"documentController\":true,\"fileOperations\":true,\"scriptCatalog\":true,\"batchScriptContext\":true,\"editorControl\":true,\"bookAnalysis\":true,\"binaryAnalysis\":true,\"textSearch\":true,\"editorNavigation\":true,\"bookMetadataEdit\":true,\"structureEdit\":true,\"conversion\":true,\"binaryManagement\":true,\"scriptFormsAndReports\":true}}"; break;
    case 103: value = context ? context->path : CString(); break;
    case 104:
        if (context) { const int slash = context->path.ReverseFind(L'\\'); if (slash >= 0) text = context->path.Left(slash + 1); }
        value = text; break;
    case 105:
        if (context) text = context->path.Mid(context->path.ReverseFind(L'\\') + 1);
        value = text; break;
    case 106: value = context ? context->uid : CString(); break;
    case 107: value = FbeScripts::AbsoluteScriptPath(_Settings.GetScriptsFolder()); break;
    case 108: value = _Settings.GetInterfaceLocaleName(); break;
    case 109: case 110: {
        XmlScriptApiRequest request(XmlScriptApiOperation::GetScriptingEnvironment);
        if (!SendXmlScriptRequest(m_xmlScriptHost, request)) return E_UNEXPECTED;
        if (dispid == 109) value = request.viewMode; else value = request.documentModified;
        break;
    }
    case FbeScripts::IsBatchMode: value = context && context->batchMode; break;
    case FbeScripts::GetScriptArguments:
        value = context && context->batchInvocation ? context->batchInvocation->arguments : CString(L"{}");
        break;
    case FbeScripts::SetScriptResult: {
        const auto json = FbeScripts::BatchJson(argument.bstrVal);
        if (!context || !context->batchInvocation) { value = false; break; }
        context->batchInvocation->result = json.c_str();
        value = true;
        break;
    }
    case ScriptBooleanArgumentDispid: {
        value = false;
        if (context && context->batchInvocation) {
            const std::wstring name(argument.bstrVal ? argument.bstrVal : L"", ::SysStringLen(argument.bstrVal));
            const auto arguments = FbeScripts::ReadJsonObject(std::wstring(context->batchInvocation->arguments.GetString()));
            const auto found = arguments.find(name);
            value = found != arguments.end() && found->second == L"true";
        }
        break;
    }
    case 1000: {
        const CString path = FbeScripts::AbsoluteScriptPath(CString(argument.bstrVal, ::SysStringLen(argument.bstrVal)));
        if (path.IsEmpty() || FbeScripts::ExecutionContexts().size() >= 256) return E_INVALIDARG;
        XmlScriptApiRequest request(XmlScriptApiOperation::GetScriptingEnvironment); request.scriptPath = path;
        if (!SendXmlScriptRequest(m_xmlScriptHost, request)) return E_UNEXPECTED;
        value = FbeScripts::PushExecutionContext(path, request.scriptUid, true); break;
    }
    case 1001: if (!FbeScripts::PopExecutionContext(argument.lVal)) return E_INVALIDARG; break;
    default: return DISP_E_MEMBERNOTFOUND;
    }
    return result ? value.Detach(result) : S_OK;
}
