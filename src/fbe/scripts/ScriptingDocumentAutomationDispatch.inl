HRESULT ExternalHelper::InvokeDocumentAutomation(DISPID method, WORD flags, DISPPARAMS* parameters,
    VARIANT* result, EXCEPINFO* exceptionInfo, UINT* argumentError)
{
    using namespace FbeScripts;
    if (!(flags & DISPATCH_METHOD)) return DISP_E_MEMBERNOTFOUND;
    if (parameters && parameters->cNamedArgs) return DISP_E_NONAMEDARGS;
    const UINT count = parameters ? parameters->cArgs : 0;
    const bool xmlSetter = method == SetXML || method == SetXMLDocument;
    UINT required = 0, optional = 0;
    switch (method) {
    case OpenDocument: required = 1; optional = 2; break;
    case SetXML: case SetXMLDocument: required = 1; optional = 2; break;
    case SaveDocumentAs: case RunDocumentScriptEx: case InspectDocumentFile:
    case ScriptFindText: case FindAllText: case CountMatches: case ImportDocument: case ExportDocument:
        required = optional = 1; break;
    case ScriptReplaceText: case ReplaceAllText: case ConvertFile: required = 2; optional = 1; break;
    case GoToSourcePosition: case RenameElementId: case MergeSections: case RenameBinary: required = 2; break;
    case CloseCurrentDocument: case NewDocument: case ExitApplication:
    case ListScripts: case GetDocumentStatistics: case GetNotes: case ListBinaries: case RenumberNotes:
    case NormalizeDocumentStructure: case RemoveCoverImage:
        optional = 1; break;
    case 166: case ValidateXML: case ValidateXMLDocument: case SetDocumentEncoding: case RunDocumentScript:
    case GetScriptInfo: case SetCurrentViewMode: case GetBinaryReferences: case GetBinaryHash:
    case GoToElement: case SelectElement: case SetBookMetadata: case GenerateUniqueElementId: case SetCoverImage:
        required = 1; break;
    }
    if (count < required || count > required + optional) return DISP_E_BADPARAMCOUNT;
    if (count && !parameters->rgvarg) return E_POINTER;
    XmlScriptApiRequest request(XmlScriptApiOperation::ScriptingDocumentOperation);
    request.scriptingMethod = method == CloseDocument ? NewDocument : method;
    request.arguments.resize(count);
    for (UINT index = 0; index < count; ++index) {
        auto& argument = request.arguments[index];
        CheckError(::VariantCopyInd(&argument, &parameters->rgvarg[count - 1 - index]));
        if (xmlSetter && index == 1) {
            if (argument.vt == VT_BOOL) {
                request.explicitXmlHistory = true;
                request.clearXmlHistory = argument.boolVal == VARIANT_FALSE;
                continue;
            }
            if (count == 3) {
                if (argumentError) *argumentError = count - 1 - index;
                return DISP_E_TYPEMISMATCH;
            }
        }
        if (index >= required && (argument.vt == VT_EMPTY ||
            (argument.vt == VT_ERROR && argument.scode == DISP_E_PARAMNOTFOUND))) {
            if (method == OpenDocument && index == 1 && count == 3) {
                argument = L"abort";
                continue;
            }
            request.arguments.resize(index);
            break;
        }
        VARTYPE type = VT_BSTR;
        if (index == 1 && method == SaveDocumentAs) type = VT_BOOL;
        if (index == 0 && (method == SetXMLDocument || method == ValidateXMLDocument || method == SelectElement)) type = VT_DISPATCH;
        if (method == GoToSourcePosition) type = VT_I4;
        if (argument.vt != type && !(method == GoToSourcePosition && (argument.vt == VT_I2 || argument.vt == VT_R8)) &&
            !(method == MergeSections && argument.vt == VT_DISPATCH)) {
            if (argumentError) *argumentError = count - 1 - index;
            return DISP_E_TYPEMISMATCH;
        }
    }
    if (request.explicitXmlHistory) {
        CString name(L"XML document change");
        if (!request.clearXmlHistory && request.arguments.size() == 3 && ::SysStringLen(request.arguments[2].bstrVal))
            name.SetString(request.arguments[2].bstrVal, static_cast<int>(::SysStringLen(request.arguments[2].bstrVal)));
        request.arguments.resize(2);
        request.arguments[1] = name;
    }
    const bool classicCommand = request.explicitXmlHistory || method == CloseDocument || (UsesClassicCompatibility() &&
        (method == SaveDocument || method == 166 || method == SetDocumentEncoding ||
         (method == OpenDocument && request.arguments.size() == 1) ||
         (method == NewDocument && request.arguments.empty()) ||
         ((method == SaveDocumentAs || method == SetXML || method == SetXMLDocument) && request.arguments.size() == 1)));
    const bool classicValidation = UsesClassicCompatibility() &&
        (method == ValidateDocument || method == ValidateXML || method == ValidateXMLDocument);
    request.classicCompatibility = classicCommand;
    if (classicCommand && (method == OpenDocument || method == SaveDocumentAs || method == 166)) {
        const auto path = AbsoluteScriptPath(CString(request.arguments[0].bstrVal, ::SysStringLen(request.arguments[0].bstrVal)));
        request.arguments[0] = path;
    }
    if (method == SaveDocument || method == SaveDocumentAs) {
        request.scriptingMethod = method == SaveDocument ? 164 : 165;
        if (method == SaveDocumentAs && request.arguments.size() == 1)
            request.arguments.emplace_back(classicCommand);
    }
    if (method == 166) request.arguments.emplace_back(true);
    if (!SendXmlScriptRequest(m_xmlScriptHost, request)) request.error = E_UNEXPECTED;
    if (SUCCEEDED(request.error) && !request.succeeded) request.error = E_FAIL;
    if ((method >= GetXML && method <= ValidateDocument) || method == OpenDocument ||
        method == SetBookMetadata || method == RenameElementId || method == RenumberNotes ||
        (method >= ImportDocument && method <= ConvertFile) || method == NormalizeDocumentStructure || method == MergeSections) {
        m_lastSourceDiagnostic.valid = request.valid || (method == OpenDocument && request.succeeded);
        m_lastSourceDiagnostic.message = request.message;
        m_lastSourceDiagnostic.line = request.line;
        m_lastSourceDiagnostic.column = request.column;
    }
    if (FAILED(request.error)) {
        RecordApiFailure(ScriptingMethods[method - 100], request.error);
        if (classicCommand || classicValidation) {
            if (!exceptionInfo) return request.error;
            CString description = request.message.IsEmpty() ? ApiErrorMessage(request.error) : request.message;
            if ((method == OpenDocument || classicValidation) && request.error == HRESULT_FROM_WIN32(ERROR_BAD_FORMAT))
                description = L"FB2 validation failed: " + description;
            if (request.line > 0) {
                CString position;
                position.Format(L" (line %d, column %d)", request.line, request.column);
                description += position;
            }
            *exceptionInfo = {};
            exceptionInfo->bstrDescription = description.AllocSysString();
            if (!exceptionInfo->bstrDescription) return E_OUTOFMEMORY;
            exceptionInfo->scode = request.error;
            return DISP_E_EXCEPTION;
        }
        if (method == GetXML || method == GetXMLDocument || method == GetDocumentEncoding ||
            method == ListScripts || method == GetScriptInfo || method == GetDocumentInfo || method == GetDocumentLocation ||
            method == RunDocumentScriptEx || (method >= GetDocumentStatistics && method <= CountMatches) ||
            method == GenerateUniqueElementId || method == RenumberNotes || method == NormalizeDocumentStructure ||
            method == GetImportFormats || method == GetExportFormats) {
            request.returnValue.Clear();
            request.returnValue.vt = VT_NULL;
        } else request.returnValue = false;
    }
    if (classicCommand) request.returnValue.Clear();
    return result ? request.returnValue.Detach(result) : S_OK;
}
