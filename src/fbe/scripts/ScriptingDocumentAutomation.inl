namespace {
bool AutomationSaveFault(const wchar_t* phase)
{
    if (!RuntimeTests::IsScenario(L"document-automation-runtime")) return false;
    wchar_t value[32] = {};
    return ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_AUTOMATION_SAVE_FAULT", value, _countof(value)) &&
        wcscmp(value, phase) == 0;
}

FbeScripts::SaveMode AutomationSaveMode(const std::vector<CComVariant>& arguments, size_t index)
{
    using FbeScripts::SaveMode;
    if (arguments.size() <= index) return SaveMode::Abort;
    const CString mode(arguments[index].bstrVal, ::SysStringLen(arguments[index].bstrVal));
    if (mode == L"abort") return SaveMode::Abort;
    if (mode == L"save") return SaveMode::Save;
    if (mode == L"discard") return SaveMode::Discard;
    if (mode == L"prompt") return SaveMode::Prompt;
    CheckError(E_INVALIDARG);
    return SaveMode::None;
}

void ReadXmlDiagnostic(const MSXML2::IXMLDOMDocument2Ptr& xml, XmlScriptApiRequest& request)
{
    const MSXML2::IXMLDOMParseErrorPtr error = xml->parseError;
    request.line = error->line;
    request.column = error->linepos;
    request.message = static_cast<LPCWSTR>(_bstr_t(error->reason));
}

MSXML2::IXMLDOMDocument2Ptr ParseAutomationXml(BSTR text, XmlScriptApiRequest& request)
{
    auto xml = FB::Doc::CreateDetachedScriptingXml();
    if (!text || ::SysStringLen(text) != wcslen(text)) {
        request.message = L"The XML text is empty or contains an embedded NUL.";
        return nullptr;
    }
    if (xml->loadXML(text) == VARIANT_TRUE) return xml;
    ReadXmlDiagnostic(xml, request);
    return nullptr;
}

bool SameAutomationXml(MSXML2::IXMLDOMNodePtr left, MSXML2::IXMLDOMNodePtr right)
{
    for (; left && right; left = left->nextSibling, right = right->nextSibling) {
        if (left->nodeType != right->nodeType || _bstr_t(left->nodeName) != _bstr_t(right->nodeName)) return false;
        if (left->nodeType != MSXML2::NODE_ELEMENT) {
            if (_bstr_t(left->xml) != _bstr_t(right->xml)) return false;
            continue;
        }
        const auto attributes = left->attributes;
        const auto otherAttributes = right->attributes;
        if (attributes->length != otherAttributes->length) return false;
        for (long i = 0; i < attributes->length; ++i) {
            const auto attr = attributes->item[i];
            const auto other = otherAttributes->getNamedItem(attr->nodeName);
            if (!other || _bstr_t(attr->text) != _bstr_t(other->text)) return false;
        }
        if (!SameAutomationXml(left->firstChild, right->firstChild)) return false;
    }
    return !left && !right;
}

MSXML2::IXMLDOMNodePtr XmlContentStart(const MSXML2::IXMLDOMDocument2Ptr& doc)
{
    const auto first = doc->firstChild;
    if (first && first->nodeType == MSXML2::NODE_PROCESSING_INSTRUCTION && _bstr_t(first->nodeName) == _bstr_t(L"xml"))
        return first->nextSibling;
    return first;
}

std::wstring_view AutomationXmlView(const CString& xml)
{
    return std::wstring_view(xml.GetString(), xml.GetLength());
}

_bstr_t ReadAutomationDomText(const MSXML2::IXMLDOMDocument2Ptr& doc)
{
    const _bstr_t serialized = doc->xml;
    const auto first = doc->firstChild;
    if (!first || first->nodeType != MSXML2::NODE_PROCESSING_INSTRUCTION || _bstr_t(first->nodeName) != _bstr_t(L"xml"))
        return serialized;
    CString text(static_cast<LPCWSTR>(serialized));
    FbeXmlDeclarationRange range;
    // MSXML omits encoding when serializing to BSTR. The PI still holds it.
    if (FbeFindLeadingXmlDeclaration(AutomationXmlView(text), range)) {
        const CString declaration = CString(L"<?xml ") + static_cast<LPCWSTR>(_bstr_t(first->nodeValue)) + L"?>";
        const int offset = static_cast<int>(range.start);
        text.Delete(offset, static_cast<int>(range.end + 2 - range.start));
        text.Insert(offset, declaration);
    }
    return _bstr_t(text);
}

CString XmlWithAutomationEncoding(const CString& xml, const CString& encoding)
{
    return CString(FbeSetXmlDeclarationEncoding(AutomationXmlView(xml), std::wstring(encoding.GetString())).c_str());
}

CString CurrentAutomationEncoding(const FB::Doc& doc, const CString& source)
{
    const auto declared = SourceDocumentTransfer::ExtractXmlDeclarationEncoding(source);
    return declared.IsEmpty() ? doc.EffectiveSaveEncoding() : declared;
}

CString AutomationFilePath(BSTR raw)
{
    const CString path(raw, ::SysStringLen(raw));
    const bool drive = path.GetLength() >= 3 && path[1] == L':' && (path[2] == L'\\' || path[2] == L'/');
    const bool unc = path.Left(2) == L"\\\\" && path.Mid(2, 2) != L"?\\" && path.Mid(2, 2) != L".\\";
    if ((!drive && !unc) || path.FindOneOf(L"<>|*?\"") >= 0 || path.Find(L':', 2) >= 0 ||
        !FbeScripts::ExtendedDialogs::ValidText(path, MAX_PATH - 1))
        CheckError(HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME));
    const CString full = FbeScripts::AbsoluteScriptPath(path);
    if (full.IsEmpty() || full.GetLength() >= MAX_PATH) CheckError(HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME));
    return full;
}
}

HRESULT CMainFrame::CheckAutomationTransition()
{
    if (FbeScripts::HasDocumentUpdates() || FbeScripts::extendedModalActive) return HRESULT_FROM_WIN32(ERROR_BUSY);
    if (!m_document_session.HasDocument()) return S_OK;
    if (m_doc->IsSaveTransactionActive() || m_doc->RecoverySnapshotInProgress()) return HRESULT_FROM_WIN32(ERROR_BUSY);
    try { FbeScripts::DocumentSave::CheckContext(m_doc, false); }
    catch (const _com_error&) { return HRESULT_FROM_WIN32(ERROR_BUSY); }
    return S_OK;
}

HRESULT CMainFrame::ResolveAutomationSaveMode(FbeScripts::SaveMode mode, bool* fileCommitted)
{
    using FbeScripts::SaveMode;
    if (!m_document_session.HasDocument() || !DocChanged() || mode == SaveMode::Discard) return S_OK;
    if (mode == SaveMode::Abort) return HRESULT_FROM_WIN32(ERROR_REQUEST_ABORTED);
    if (mode == SaveMode::Prompt) {
        HRESULT result = S_OK;
        DiscardChanges(&result);
        return result;
    }
    XmlScriptApiRequest save(XmlScriptApiOperation::ScriptingDocumentOperation);
    save.scriptingMethod = 164;
    save.commitModifiedSourceOnSave = true;
    FbeScripts::SilentDocumentOperation silent;
    FbeScriptDiagnostics::ScopedDialogSuppression quiet;
    BOOL handled = FALSE;
    OnXmlScriptApi(AU::WM_XML_SCRIPT_API, 0, reinterpret_cast<LPARAM>(&save), handled);
    if (fileCommitted) *fileCommitted = save.fileCommitted;
    if (FAILED(save.error)) return save.error;
    try { if (save.succeeded && !DocChanged()) return S_OK; }
    catch (...) { if (!save.fileCommitted) throw; }
    return save.fileCommitted ? FbeScripts::SavedWithPendingState : E_FAIL;
}

void CMainFrame::DispatchAutomationRequest(XmlScriptApiRequest& request)
{
    using namespace FbeScripts;
    const DISPID method = request.scriptingMethod;
    const auto& args = request.arguments;
    const bool open = m_document_session.HasDocument();
    const auto* context = CurrentExecutionContext();
    const bool controller = context && m_automation_controller_token == context->token;
    if (method == IsDocumentOpen) {
        request.returnValue = open;
    } else if (method == ExitApplication) {
        if (!context || m_document_close_active) CheckError(HRESULT_FROM_WIN32(ERROR_BUSY));
        CheckError(CheckAutomationTransition());
        const auto mode = AutomationSaveMode(args, 0);
        if (mode == SaveMode::Abort && open && DocChanged()) CheckError(HRESULT_FROM_WIN32(ERROR_REQUEST_ABORTED));
        if (mode == SaveMode::Save && open && DocChanged() && !m_doc->m_namevalid)
            CheckError(HRESULT_FROM_WIN32(ERROR_INVALID_NAME));
        m_script_exit_mode = mode;
        request.returnValue = true;
    } else if (method >= OpenDocument && method <= NewDocument) {
        if (!controller) CheckError(ControllerRequired);
        if (m_document_close_active) CheckError(HRESULT_FROM_WIN32(ERROR_BUSY));
        CheckError(CheckAutomationTransition());
        const auto mode = AutomationSaveMode(args, method == OpenDocument ? 1 : 0);
        m_document_close_active = true;
        struct Transition { bool& active; ~Transition() { active = false; } } transition{m_document_close_active};
        DocumentOpenSource source;
        if (method == OpenDocument) {
            const CString path = AutomationFilePath(args[0].bstrVal);
            const DWORD attributes = ::GetFileAttributesW(path);
            if (attributes == INVALID_FILE_ATTRIBUTES) CheckError(HRESULT_FROM_WIN32(::GetLastError()));
            if (attributes & FILE_ATTRIBUTE_DIRECTORY) CheckError(HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME));
            CComPtr<IStream> input;
            if (DetectDocumentContainerKind(path) != DocumentContainerKind::None) {
                FbeArchive::ResolvedDocument resolved;
                FbeArchive::Error error;
                if (!FbeArchiveUi::ResolveOpenRequest(path, resolved, nullptr, &error, mode == SaveMode::Prompt)) {
                    if (error.systemError) CheckError(HRESULT_FROM_WIN32(error.systemError));
                    if (error.code == FbeArchive::ErrorCode::EntryAmbiguous) CheckError(HRESULT_FROM_WIN32(ERROR_MORE_DATA));
                    if (error.code == FbeArchive::ErrorCode::None) CheckError(HRESULT_FROM_WIN32(ERROR_CANCELLED));
                    CheckError(HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED));
                }
                source.location = resolved.location;
                source.rawBytes = std::move(resolved.rawBytes);
                input.Attach(::SHCreateMemStream(source.rawBytes.data(), static_cast<UINT>(source.rawBytes.size())));
                if (!input) CheckError(E_OUTOFMEMORY);
            } else {
                const CString extension = ::PathFindExtensionW(path);
                if (extension.CompareNoCase(L".fb2") && extension.CompareNoCase(L".fbd"))
                    CheckError(HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED));
                source = DocumentOpenSource::Normal(path);
                CheckError(::SHCreateStreamOnFileEx(path, STGM_READ | STGM_SHARE_DENY_NONE, 0, FALSE, nullptr, &input));
            }
            const auto xml = FB::Doc::CreateDetachedScriptingXml();
            if (xml->load(_variant_t(static_cast<IUnknown*>(input.p))) != VARIANT_TRUE) {
                ReadXmlDiagnostic(xml, request);
                CheckError(HRESULT_FROM_WIN32(ERROR_BAD_FORMAT));
            }
            const auto root = xml->documentElement;
            if (!root || _bstr_t(root->baseName) != _bstr_t(L"FictionBook") ||
                _bstr_t(root->namespaceURI) != _bstr_t(L"http://www.gribuser.ru/xml/fictionbook/2.0")) {
                request.message = L"The document has no FictionBook root element.";
                CheckError(HRESULT_FROM_WIN32(ERROR_BAD_FORMAT));
            }
        }
        CheckError(ResolveAutomationSaveMode(mode, &request.fileCommitted));
        SilentDocumentOperation silent;
        FbeScriptDiagnostics::ScopedDialogSuppression quiet;
        DocumentLifecycleController lifecycle(*this, m_doc, m_document_session, m_view);
        const auto change = method == OpenDocument ? lifecycle.Open(source) :
            (method == NewDocument ? lifecycle.NewDocument() : lifecycle.CloseDocument());
        if (!change.Succeeded()) CheckError(E_FAIL);
        if (method == NewDocument) {
            m_recovery.DeleteIfWritten();
            PresentNewDocument();
            m_recovery_saved_generation = m_recovery_generation;
        }
        else if (method == CloseCurrentDocument) PresentScriptClosedDocument();
        else {
            m_recovery.DeleteIfWritten();
            ResetSourceForNewDocument();
            AttachDocument(m_doc, true);
            ResetStatusForDocument();
        }
        request.returnValue = true;
    } else if (method == ValidateXML || method == ValidateXMLDocument || method == SetXML || method == SetXMLDocument) {
        const bool apply = method == SetXML || method == SetXMLDocument;
        if (apply && !open) CheckError(HRESULT_FROM_WIN32(ERROR_NO_DATA));
        if (apply) CheckError(CheckAutomationTransition());
        _bstr_t text;
        if (method == ValidateXMLDocument || method == SetXMLDocument) {
            MSXML2::IXMLDOMDocument2Ptr doc(args[0].pdispVal);
            if (!doc) CheckError(E_INVALIDARG);
            text = ReadAutomationDomText(doc);
        } else {
            const BSTR source = args[0].bstrVal;
            if (!source || ::SysStringLen(source) != wcslen(source)) CheckError(HRESULT_FROM_WIN32(ERROR_BAD_FORMAT));
            text = _bstr_t(source);
        }
        CString replacement(static_cast<LPCWSTR>(text));
        CString previous;
        CString declaredEncoding;
        bool encodingChanged = false;
        if (apply) {
            if (!m_xml_script_backend.GetSourceText(previous)) CheckError(E_FAIL);
            const auto version = FbeXmlDeclarationAttribute(AutomationXmlView(replacement), L"version");
            auto standalone = FbeXmlDeclarationAttribute(AutomationXmlView(replacement), L"standalone");
            auto originalStandalone = FbeXmlDeclarationAttribute(AutomationXmlView(previous), L"standalone");
            if ((!version.empty() && version != L"1.0") || standalone != originalStandalone) {
                request.message = L"SetXML supports XML 1.0 and cannot change standalone.";
                CheckError(UnsupportedXmlDeclaration);
            }
            declaredEncoding = SourceDocumentTransfer::ExtractXmlDeclarationEncoding(replacement);
            const CString currentEncoding = CurrentAutomationEncoding(*m_doc, IsSourceActive() ? previous : CString());
            if (!declaredEncoding.IsEmpty()) {
                if (!SourceDocumentTransfer::IsSupportedXmlEncoding(declaredEncoding)) {
                    request.message = L"The XML declaration names an unsupported encoding.";
                    CheckError(HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION));
                }
                encodingChanged = declaredEncoding.CompareNoCase(currentEncoding) != 0;
            } else declaredEncoding = currentEncoding;
        }
        const auto candidate = ParseAutomationXml(text, request);
        if (!candidate) CheckError(HRESULT_FROM_WIN32(ERROR_BAD_FORMAT));
        HRESULT validated = apply ? m_doc->ValidateForScripting(text, request.valid, request.line, request.column, request.message) :
            FB::Doc::ValidateScriptingXml(text, request.valid, request.line, request.column, request.message);
        CheckError(validated);
        if (!request.valid) CheckError(HRESULT_FROM_WIN32(ERROR_BAD_FORMAT));
        if (apply) {
            XmlScriptApiRequest ignored;
            const auto old = ParseAutomationXml(_bstr_t(previous), ignored);
            const bool contentChanged = !old || !SameAutomationXml(XmlContentStart(old), XmlContentStart(candidate));
            if (encodingChanged || contentChanged) {
                if (encodingChanged) {
                    DocumentSave::SetSnapshotEncoding(candidate, declaredEncoding);
                    DocumentSave::Bytes(candidate, true);
                }
                if (SourceDocumentTransfer::ExtractXmlDeclarationEncoding(replacement).IsEmpty())
                    replacement = XmlWithAutomationEncoding(replacement, declaredEncoding);
                SilentDocumentOperation silent;
                const CString action = args.size() > 1 ? CString(args[1].bstrVal) : CString(L"XML");
                const auto applied = m_xml_script_backend.ApplySourceText(replacement, action,
                    encodingChanged ? declaredEncoding : CString(), contentChanged);
                request.valid = applied.valid;
                request.message = applied.message;
                request.line = applied.line;
                request.column = applied.column;
                if (!applied.valid) CheckError(FAILED(applied.error) ? applied.error : E_FAIL);
            }
        }
        request.returnValue = true;
    } else {
        if (method == RunDocumentScript && !controller) CheckError(ControllerRequired);
        if (!open) CheckError(HRESULT_FROM_WIN32(ERROR_NO_DATA));
        if (method == GetXML || method == GetXMLDocument) {
            CString xml;
            if (!m_xml_script_backend.GetSourceText(xml)) CheckError(E_FAIL);
            if (!IsSourceActive()) xml = XmlWithAutomationEncoding(xml, m_doc->EffectiveSaveEncoding());
            if (method == GetXML) request.returnValue = xml;
            else {
                const auto doc = ParseAutomationXml(_bstr_t(xml), request);
                if (!doc) CheckError(HRESULT_FROM_WIN32(ERROR_BAD_FORMAT));
                request.returnValue = static_cast<IDispatch*>(doc.GetInterfacePtr());
            }
            request.valid = true;
        } else if (method == ValidateDocument) {
            const auto diagnostic = m_xml_script_backend.ValidateCurrentDocument();
            request.valid = diagnostic.valid;
            request.message = diagnostic.message;
            request.line = diagnostic.line;
            request.column = diagnostic.column;
            CheckError(diagnostic.error);
            if (!diagnostic.valid) CheckError(HRESULT_FROM_WIN32(ERROR_BAD_FORMAT));
            request.returnValue = true;
        } else if (method == RunDocumentScript) {
            if (IsSourceActive() || m_document_close_active) CheckError(HRESULT_FROM_WIN32(ERROR_BUSY));
            CheckError(CheckAutomationTransition());
            const auto path = AutomationFilePath(args[0].bstrVal);
            if (path.Right(3).CompareNoCase(L".js") || IsDocumentController(path)) CheckError(E_INVALIDARG);
            const DWORD attrs = ::GetFileAttributesW(path);
            if (attrs == INVALID_FILE_ATTRIBUTES) CheckError(HRESULT_FROM_WIN32(::GetLastError()));
            if (attrs & FILE_ATTRIBUTE_DIRECTORY) CheckError(HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME));
            CheckError(m_doc->RunScript(path, true));
            request.returnValue = true;
        } else if (method == GetDocumentEncoding || method == SetDocumentEncoding) {
            CString source;
            if (IsSourceActive()) {
                if (!m_xml_script_backend.GetSourceText(source)) CheckError(E_FAIL);
            }
            const CString current = CurrentAutomationEncoding(*m_doc, source);
            if (method == GetDocumentEncoding) request.returnValue = current;
            else {
                CheckError(CheckAutomationTransition());
                const CString encoding(args[0].bstrVal, ::SysStringLen(args[0].bstrVal));
                if (!SourceDocumentTransfer::IsSupportedXmlEncoding(encoding))
                    CheckError(HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION));
                if (current.CompareNoCase(encoding)) {
                    MSXML2::IXMLDOMDocument2Ptr snapshot;
                    if (IsSourceActive()) snapshot = ParseAutomationXml(_bstr_t(source), request);
                    else {
                        CString message;
                        snapshot = m_doc->CreateScriptingSnapshot(encoding, message);
                    }
                    if (!snapshot) CheckError(E_FAIL);
                    DocumentSave::SetSnapshotEncoding(snapshot, encoding);
                    DocumentSave::Bytes(snapshot, true);
                    if (IsSourceActive()) CheckError(m_xml_script_backend.ReplaceSourceText(XmlWithAutomationEncoding(source, encoding)));
                    else m_doc->SetScriptSaveEncoding(encoding);
                    m_need_title_update = true;
                    InvalidateUi(UiDirtyDocument | UiDirtyStatus | UiDirtyToolbar);
                }
                request.returnValue = true;
            }
        } else CheckError(DISP_E_MEMBERNOTFOUND);
    }
    request.succeeded = true;
}
