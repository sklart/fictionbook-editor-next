#include "ScriptBatchJson.h"
#include "ScriptSearchOptions.h"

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

enum class OpenValidation { Normal, Strict, Repair };

OpenValidation AutomationOpenValidation(const XmlScriptApiRequest& request)
{
    if (request.classicCompatibility) return OpenValidation::Strict;
    if (request.arguments.size() < 3) return OpenValidation::Normal;
    const auto value = request.arguments[2].bstrVal;
    const CString mode(value, ::SysStringLen(value));
    if (mode == L"normal") return OpenValidation::Normal;
    if (mode == L"strict") return OpenValidation::Strict;
    if (mode == L"repair") return OpenValidation::Repair;
    CheckError(E_INVALIDARG);
    return OpenValidation::Normal;
}

std::vector<unsigned char> CheckedSourceBytes(IStream* input)
{
    STATSTG stat = {};
    CheckError(input->Stat(&stat, STATFLAG_NONAME));
    if (stat.cbSize.QuadPart > 512ULL * 1024 * 1024) CheckError(HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE));
    LARGE_INTEGER start = {};
    CheckError(input->Seek(start, STREAM_SEEK_SET, nullptr));
    std::vector<unsigned char> bytes(static_cast<size_t>(stat.cbSize.QuadPart));
    ULONG read = 0;
    CheckError(input->Read(bytes.data(), static_cast<ULONG>(bytes.size()), &read));
    if (read != bytes.size()) CheckError(HRESULT_FROM_WIN32(ERROR_READ_FAULT));
    return bytes;
}

bool ReorderMetadataSection(const MSXML2::IXMLDOMNodePtr& section, const MSXML2::IXMLDOMNodeListPtr& order)
{
    std::map<std::wstring, long> ranks;
    for (long i = 0; i < order->length; ++i)
        ranks.emplace(static_cast<LPCWSTR>(_bstr_t(order->item[i]->text)), i);

    std::vector<MSXML2::IXMLDOMNodePtr> children;
    std::vector<std::pair<long, MSXML2::IXMLDOMNodePtr>> elements;
    for (auto child = section->firstChild; child; child = child->nextSibling) {
        children.push_back(child);
        if (child->nodeType != MSXML2::NODE_ELEMENT) continue;
        const auto rank = ranks.find(static_cast<LPCWSTR>(_bstr_t(child->baseName)));
        if (rank == ranks.end() || _bstr_t(child->namespaceURI) != _bstr_t(L"http://www.gribuser.ru/xml/fictionbook/2.0"))
            return false;
        elements.emplace_back(rank->second, child);
    }
    const auto lowerRank = [](const auto& a, const auto& b) { return a.first < b.first; };
    if (std::is_sorted(elements.begin(), elements.end(), lowerRank)) return false;
    std::stable_sort(elements.begin(), elements.end(), lowerRank);
    auto element = elements.begin();
    // Keep every non-element in its original slot. Move existing nodes, including their attributes and descendants.
    for (const auto& child : children)
        section->appendChild(child->nodeType == MSXML2::NODE_ELEMENT ? (element++)->second : child);
    return true;
}

CString ReorderFictionBookMetadata(const MSXML2::IXMLDOMDocument2Ptr& book)
{
    const auto schema = FB::Doc::CreateDetachedScriptingXml();
    if (schema->load(_variant_t(U::GetProgDirFile(L"FictionBook.xsd"))) != VARIANT_TRUE)
        CheckError(HRESULT_FROM_WIN32(ERROR_BAD_FORMAT));
    schema->setProperty(L"SelectionNamespaces", _variant_t(L"xmlns:xs='http://www.w3.org/2001/XMLSchema'"));
    book->setProperty(L"SelectionNamespaces", _variant_t(L"xmlns:fb='http://www.gribuser.ru/xml/fictionbook/2.0'"));
    const CString metadataSequence =
        L"/xs:schema/xs:element[@name='FictionBook']/xs:complexType/xs:sequence"
        L"/xs:element[@name='description']/xs:complexType/xs:sequence";
    const CString titleOrder = L"/xs:schema/xs:complexType[@name='title-infoType']/xs:sequence/xs:element/@name";
    CString sections;
    for (const auto name : {L"title-info", L"src-title-info", L"document-info", L"publish-info"}) {
        const CString bookPath = CString(L"/fb:FictionBook/fb:description/fb:") + name;
        const auto section = book->selectSingleNode(static_cast<LPCWSTR>(bookPath));
        if (!section) continue;
        const CString schemaPath = name == std::wstring_view(L"title-info") || name == std::wstring_view(L"src-title-info")
            ? titleOrder : metadataSequence + L"/xs:element[@name='" + name + L"']/xs:complexType/xs:sequence/xs:element/@name";
        const auto order = schema->selectNodes(static_cast<LPCWSTR>(schemaPath));
        if (ReorderMetadataSection(section, order)) {
            if (!sections.IsEmpty()) sections += L", ";
            sections += name;
        }
    }
    return sections;
}

void RepairMetadataForOpen(const MSXML2::IXMLDOMDocument2Ptr& xml, FictionBookFileType type, XmlScriptApiRequest& request)
{
    const CString original = request.message;
    const int originalLine = request.line, originalColumn = request.column;
    const CString sections = ReorderFictionBookMetadata(xml);
    if (sections.IsEmpty()) {
        request.message = L"No supported metadata reordering applies. Original validation: " + original;
        CheckError(HRESULT_FROM_WIN32(ERROR_BAD_FORMAT));
    }
    CString initial;
    initial.Format(L"Original validation (line %d, column %d): ", originalLine, originalColumn);
    initial += original;
    CheckError(FB::Doc::ValidateScriptingXml(_bstr_t(xml->xml), request.valid,
        request.line, request.column, request.message, type));
    if (!request.valid) {
        request.message = initial + L"\nReordered in memory: " + sections + L". Revalidation failed: " + request.message;
        CheckError(HRESULT_FROM_WIN32(ERROR_BAD_FORMAT));
    }
    request.line = originalLine;
    request.column = originalColumn;
    request.message = initial + L"\nReordered: " + sections + L". XSD revalidation passed.";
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

CString JsonString(const CString& value)
{
    return CString(L"\"") + FbeScripts::JsonEscape(value) + L"\"";
}

CString AutomationViewName(EditorView view)
{
    return view == EditorView::Source ? L"source" :
        (view == EditorView::Description ? L"description" : L"design");
}

void AppendJsonField(CString& json, const wchar_t* key, const CString& value)
{
    if (!value.IsEmpty()) json += CString(L",\"") + key + L"\":" + JsonString(value);
}

CString CatalogScriptType(const ScriptDescriptor& script)
{
    return FbeScripts::IsDocumentController(script.path) ? L"batch" : L"document";
}

CString ScriptListType(const std::vector<CComVariant>& args)
{
    if (args.empty()) return CString();
    using FbeScripts::ExtendedDialogs::Take;
    using FbeScripts::ExtendedDialogs::Text;
    const auto length = ::SysStringLen(args[0].bstrVal);
    if (!length || length > 1024) CheckError(E_INVALIDARG);
    const std::wstring json(args[0].bstrVal, length);
    size_t cursor = 0;
    CString field, type;
    if (!Take(json, cursor, L'{')) CheckError(E_INVALIDARG);
    if (!Take(json, cursor, L'}')) {
        if (!Text(json, cursor, field, 8) || field != L"type" || !Take(json, cursor, L':') ||
            !Text(json, cursor, type, 8) || (type != L"batch" && type != L"document") ||
            !Take(json, cursor, L'}')) CheckError(E_INVALIDARG);
    }
    FbeRuntimeLocalization::JsonSkipWhitespace(json, cursor);
    if (cursor != json.size()) CheckError(E_INVALIDARG);
    return type;
}

CString EffectiveBatchCompatibility(const ScriptCards::Card& card)
{
    if (card.state != ScriptCards::State::Current) return L"unknown";
    if (card.batchCompatibility == L"interactive") return card.batchCompatibility;
    if (card.reviewStatus != L"reviewed" || !card.dependenciesComplete || !card.dependencies.empty()) return L"unknown";
    return card.batchCompatibility;
}

bool BatchArgumentsMatch(const ScriptCards::Card& card, const CString& arguments)
{
    using namespace FbeScripts;
    const auto required = ReadJsonObject(std::wstring(card.batchArguments.GetString()));
    const auto supplied = ReadJsonObject(std::wstring(arguments.GetString()));
    if (required.empty()) return false;
    for (const auto& requirement : required) {
        const auto candidate = supplied.find(requirement.first);
        const auto& expected = requirement.second;
        if (candidate == supplied.end() || expected.front() == L'[' || expected.front() == L'{') return false;
        if (expected.front() == L'"') {
            if (candidate->second.front() != L'"' || ReadJsonText(candidate->second) != ReadJsonText(expected)) return false;
        } else if (candidate->second != expected) return false;
    }
    return true;
}

CString ScriptInfoJson(const ScriptDescriptor& script, const std::map<CString, CString>& categories)
{
    const auto card = ScriptCards::LoadFile(script.path);
    CString json = CString(L"{\"id\":") + JsonString(script.uid) + L",\"name\":" + JsonString(script.name) +
        L",\"path\":" + JsonString(FbeScripts::AbsoluteScriptPath(script.path)) + L",\"type\":" + JsonString(CatalogScriptType(script));
    const auto compatibility = EffectiveBatchCompatibility(card);
    AppendJsonField(json, L"batchCompatibility", compatibility);
    if (compatibility == L"conditional") json += L",\"batchArguments\":" + card.batchArguments;
    if (compatibility != L"unknown") AppendJsonField(json, L"batchRevision", card.currentSha256);
    const auto category = categories.find(script.parentId);
    if (category != categories.end()) AppendJsonField(json, L"category", category->second);
    if (FbeScripts::IsDocumentController(script.path)) json += L",\"batchController\":true";
    if (card.state != ScriptCards::State::Missing && card.state != ScriptCards::State::Invalid) {
        AppendJsonField(json, L"title", card.title);
        AppendJsonField(json, L"version", card.version);
        AppendJsonField(json, L"description", card.description.IsEmpty() ? card.summary : card.description);
        if (!card.authors.empty()) {
            json += L",\"authors\":[";
            bool first = true;
            for (const auto& author : card.authors) {
                if (!first) json += L',';
                first = false;
                json += CString(L"{\"name\":") + JsonString(author.name);
                AppendJsonField(json, L"role", author.role);
                json += L'}';
            }
            json += L']';
        }
    }
    return json + L"}";
}

CString ReadScriptCatalog(const FbeScripts::MenuBuilder& menu, DISPID method, const std::vector<CComVariant>& args)
{
    std::map<CString, CString> categories;
    for (const auto& item : menu.Items()) {
        if (!item.isFolder) continue;
        const auto parent = categories.find(item.parentId);
        categories.emplace(item.id, parent == categories.end() ? item.name : parent->second + L" / " + item.name);
    }
    if (method == FbeScripts::GetScriptInfo) {
        const CString id(args[0].bstrVal, ::SysStringLen(args[0].bstrVal));
        if (id.IsEmpty() || !FbeScripts::ExtendedDialogs::ValidText(id, 128)) CheckError(E_INVALIDARG);
        for (const auto& item : menu.Items())
            if (!item.isFolder && item.uid.CompareNoCase(id) == 0)
                return CString(L"{\"schemaVersion\":1,\"script\":") + ScriptInfoJson(item, categories) + L"}";
        CheckError(HRESULT_FROM_WIN32(ERROR_NOT_FOUND));
    }
    const CString type = ScriptListType(args);
    CString json = L"{\"schemaVersion\":1,\"scripts\":[";
    bool first = true;
    for (const auto& item : menu.Items()) {
        if (item.isFolder || (!type.IsEmpty() && type != CatalogScriptType(item))) continue;
        if (!first) json += L',';
        first = false;
        json += ScriptInfoJson(item, categories);
    }
    return json + L"]}";
}

CString DocumentLocationJson(const DocumentLocation& location)
{
    const wchar_t* container = location.containerKind == DocumentContainerKind::Zip ? L"zip" :
        (location.containerKind == DocumentContainerKind::Rar ? L"rar" : L"none");
    CString occurrence;
    occurrence.Format(L"%u", location.entryOccurrence);
    return CString(L",\"storagePath\":") + JsonString(location.storagePath) + L",\"container\":" + JsonString(container) +
        L",\"entryPath\":" + JsonString(location.entryPath) + L",\"entryOccurrence\":" + occurrence;
}

CString AutomationSourcePrefix(HWND source)
{
    char buffer[4097] = {};
    const auto length = ::SendMessageW(source, SCI_GETLENGTH, 0, 0);
    const auto prefixLength = static_cast<Sci_PositionCR>((std::min)(length, static_cast<LRESULT>(sizeof(buffer) - 1)));
    if (prefixLength <= 0) return CString();
    Sci_TextRange range = {{0, prefixLength}, buffer};
    ::SendMessageW(source, SCI_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&range));
    return CString(CA2W(buffer, CP_UTF8));
}

bool ParseScriptInvocation(const std::vector<CComVariant>& args, FbeScripts::BatchScriptInvocation& invocation)
{
    bool interactive = true;
    if (args.size() == 1) return interactive;
    const auto json = FbeScripts::BatchJson(args[1].bstrVal);
    using FbeScripts::ExtendedDialogs::Take;
    using FbeScripts::ExtendedDialogs::Text;
    using FbeRuntimeLocalization::JsonSkipValue;
    using FbeRuntimeLocalization::JsonSkipWhitespace;
    size_t cursor = 0;
    std::set<std::wstring> keys;
    if (!Take(json, cursor, L'{')) CheckError(E_INVALIDARG);
    if (!Take(json, cursor, L'}')) for (;;) {
        CString key;
        if (!Text(json, cursor, key, 16) || !keys.emplace(std::wstring(key)).second ||
            !Take(json, cursor, L':')) CheckError(E_INVALIDARG);
        JsonSkipWhitespace(json, cursor);
        const size_t start = cursor;
        if (!JsonSkipValue(json, cursor)) CheckError(E_INVALIDARG);
        const auto text = json.substr(start, cursor - start);
        if (key == L"arguments" && text.front() == L'{') invocation.arguments = text.c_str();
        else if (key == L"interactive" && (text == L"true" || text == L"false")) interactive = text == L"true";
        else if (key == L"collectMessages" && (text == L"true" || text == L"false"))
            invocation.collectMessages = text == L"true";
        else CheckError(E_INVALIDARG);
        if (Take(json, cursor, L'}')) break;
        if (!Take(json, cursor, L',')) CheckError(E_INVALIDARG);
    }
    if (!interactive && invocation.collectMessages) CheckError(E_INVALIDARG);
    return interactive;
}

CString ScriptRunJson(const wchar_t* status, ULONGLONG duration, const wchar_t* changed,
    const FbeScripts::BatchScriptInvocation& invocation, HRESULT error, const CString& message)
{
    CString json;
    json.Format(L"{\"schemaVersion\":1,\"status\":\"%s\",\"durationMs\":%llu,\"documentChanged\":%s,\"result\":",
        status, duration, changed);
    json += invocation.result;
    json += L",\"errors\":[";
    if (!message.IsEmpty()) {
        CString code;
        code.Format(L"0x%08lX", static_cast<unsigned long>(error));
        json += CString(L"{\"hresult\":") + JsonString(code) + L",\"message\":" + JsonString(message) + L"}";
    }
    json += L"]";
    if (invocation.collectMessages) {
        json += L",\"messages\":[";
        for (size_t i = 0; i < invocation.messages.size(); ++i) {
            if (i) json += L",";
            json += JsonString(invocation.messages[i]);
        }
        json += L"]";
    }
    return json + L"}";
}
}

#include "ScriptBookAnalysis.inl"
#include "ScriptBookEdits.inl"
#include "ScriptBinaryAnalysis.inl"
#include "ScriptConversion.inl"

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
        DiscardChanges(&result, fileCommitted);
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
    if (method >= RenameBinary && method <= RemoveCoverImage) {
        if (!open) CheckError(HRESULT_FROM_WIN32(ERROR_NO_DATA));
        if (IsSourceActive()) CheckError(HRESULT_FROM_WIN32(ERROR_INVALID_STATE));
        CheckError(CheckAutomationTransition());
        if (method == RenameBinary) ScriptBinaries::Rename(*m_doc, args);
        else ScriptBinaries::ChangeCover(*m_doc, method == SetCoverImage, args);
        InvalidateUi(UiDirtyDocument | UiDirtyStatus | UiDirtyToolbar);
        request.returnValue = true;
    } else if (method == GetImportFormats || method == GetExportFormats) {
        request.returnValue = ScriptConversion::Formats(method == GetImportFormats);
    } else if (method >= ImportDocument && method <= ConvertFile) {
        using namespace ScriptConversion;
        const auto baseArgs = method == ConvertFile ? 2u : 1u;
        const auto options = Parse(args.size() > baseArgs ? &args[baseArgs] : nullptr, method == ImportDocument);
        const CString path = AutomationFilePath(args[0].bstrVal);
        const CString extension = Extension(path);
        const auto saveCopy = [&](const CString& destination, const CString& format) {
            XmlScriptApiRequest save(XmlScriptApiOperation::ScriptingDocumentOperation);
            save.scriptingMethod = 168;
            save.arguments.emplace_back(destination.GetString());
            const CString json = L"{\"format\":" + JsonString(format) + L",\"overwrite\":" +
                (options.overwrite ? L"true}" : L"false}");
            save.arguments.emplace_back(json.GetString());
            BOOL handled = FALSE;
            OnXmlScriptApi(AU::WM_XML_SCRIPT_API, 0, reinterpret_cast<LPARAM>(&save), handled);
            CheckError(save.error);
            if (!save.succeeded) CheckError(E_FAIL);
        };
        if (method == ExportDocument && (extension == L".fb2" || extension == L".fbd")) {
            if (!open) CheckError(HRESULT_FROM_WIN32(ERROR_NO_DATA));
            saveCopy(path, extension.Mid(1));
        } else if (method == ImportDocument && (extension == L".fb2" || extension == L".fbd" ||
            DetectDocumentContainerKind(path) != DocumentContainerKind::None)) {
            XmlScriptApiRequest openRequest(XmlScriptApiOperation::ScriptingDocumentOperation);
            openRequest.scriptingMethod = OpenDocument;
            openRequest.arguments.emplace_back(path.GetString());
            openRequest.arguments.emplace_back(options.saveMode.GetString());
            try { DispatchAutomationRequest(openRequest); }
            catch (...) {
                request.line = openRequest.line; request.column = openRequest.column;
                request.message = openRequest.message; request.fileCommitted = openRequest.fileCommitted;
                throw;
            }
        } else if (method == ImportDocument) {
            if (!controller) CheckError(ControllerRequired);
            if (m_document_close_active) CheckError(HRESULT_FROM_WIN32(ERROR_BUSY));
            CheckError(CheckAutomationTransition());
            m_document_close_active = true;
            struct Transition { bool& active; ~Transition() { active = false; } } transition{m_document_close_active};
            Workspace work;
            const CString converted = Convert(path, L".fb2", options, work, request.message);
            CComPtr<IStream> input;
            CheckError(::SHCreateStreamOnFileEx(converted, STGM_READ | STGM_SHARE_DENY_WRITE, 0, FALSE, nullptr, &input));
            const auto doc = FB::Doc::CreateDetachedScriptingXml();
            if (doc->load(_variant_t(static_cast<IUnknown*>(input.p))) != VARIANT_TRUE) {
                ReadXmlDiagnostic(doc, request);
                CheckError(HRESULT_FROM_WIN32(ERROR_BAD_FORMAT));
            }
            if (!ScriptBook::Configure(doc)) CheckError(HRESULT_FROM_WIN32(ERROR_BAD_FORMAT));
            CheckError(ResolveAutomationSaveMode(AutomationSaveMode({CComVariant(options.saveMode.GetString())}, 0), &request.fileCommitted));
            SilentDocumentOperation silent;
            FbeScriptDiagnostics::ScopedDialogSuppression quiet;
            DocumentLifecycleController lifecycle(*this, m_doc, m_document_session, m_view);
            const CString name = path.Left(path.GetLength() - extension.GetLength()) + L".fb2";
            if (!lifecycle.Import(doc, name).Succeeded()) CheckError(E_FAIL);
            PresentImportedDocument();
        } else {
            Workspace work;
            CString source = path, destination;
            if (method == ConvertFile) {
                destination = AutomationFilePath(args[1].bstrVal);
                CheckOutput(source, destination, options.overwrite);
            } else {
                if (!open) CheckError(HRESULT_FROM_WIN32(ERROR_NO_DATA));
                destination = path;
                CheckOutput(m_document_session.Location().storagePath, destination, options.overwrite);
                source = work.File(L"snapshot.fb2");
                saveCopy(source, L"fb2");
            }
            const CString target = Extension(destination);
            if ((Extension(source) == L".epub" && target == L".fb3") ||
                (Extension(source) == L".fb3" && target == L".epub"))
                source = Convert(source, L".fb2", options, work, request.message);
            const CString converted = Convert(source, target, options, work, request.message);
            if (ScriptCancellationRequested()) CheckError(HRESULT_FROM_WIN32(ERROR_CANCELLED));
            Publish(converted, destination, options.overwrite);
        }
        request.valid = true;
        request.returnValue = true;
    } else if ((method >= SetBookMetadata && method <= RenumberNotes) || method == NormalizeDocumentStructure ||
        method == MergeSections) {
        if (!open) CheckError(HRESULT_FROM_WIN32(ERROR_NO_DATA));
        using namespace ScriptBook;
        if (method != GenerateUniqueElementId && method != NormalizeDocumentStructure && method != RenumberNotes)
            CheckError(CheckAutomationTransition());
        Doc snapshot;
        if (IsSourceActive()) {
            CString xml;
            if (!m_xml_script_backend.GetSourceText(xml)) CheckError(E_FAIL);
            snapshot = ParseAutomationXml(_bstr_t(xml), request);
        } else snapshot = m_doc->CreateDOMForAnalysis();
        if (!Configure(snapshot)) CheckError(HRESULT_FROM_WIN32(ERROR_BAD_FORMAT));
        const auto apply = [&](LPCWSTR label) {
            CheckError(CheckAutomationTransition());
            XmlScriptApiRequest edit(XmlScriptApiOperation::ScriptingDocumentOperation);
            edit.scriptingMethod = SetXMLDocument;
            edit.arguments.emplace_back(static_cast<IDispatch*>(snapshot.GetInterfacePtr()));
            edit.arguments.emplace_back(label);
            try { DispatchAutomationRequest(edit); }
            catch (...) {
                request.line = edit.line; request.column = edit.column; request.message = edit.message;
                throw;
            }
            request.valid = true;
        };
        try {
            if (method == SetBookMetadata) {
                if (UpdateMetadata(snapshot, args[0].bstrVal)) apply(L"Book metadata");
                request.valid = true;
                request.returnValue = true;
            } else if (method == RenameElementId || method == GenerateUniqueElementId) {
                const CString id(args[0].bstrVal, ::SysStringLen(args[0].bstrVal));
                if (!ExtendedDialogs::ValidText(id, 4096) || id.IsEmpty()) CheckError(E_INVALIDARG);
                const auto index = IdIndex(snapshot);
                if (method == GenerateUniqueElementId) request.returnValue = UniqueId(index, id);
                else {
                    const CString replacement(args[1].bstrVal, ::SysStringLen(args[1].bstrVal));
                    if (!ExtendedDialogs::ValidText(replacement, 4096)) CheckError(E_INVALIDARG);
                    RenameId(snapshot, index, id, replacement);
                    apply(L"Rename FB2 identifier");
                    request.returnValue = true;
                }
            } else if (method == MergeSections) {
                const auto id = [&](const CComVariant& arg) {
                    if (arg.vt == VT_BSTR) {
                        const CString value(arg.bstrVal, ::SysStringLen(arg.bstrVal));
                        if (!ExtendedDialogs::ValidText(value, 4096) || value.IsEmpty()) CheckError(E_INVALIDARG);
                        return value;
                    }
                    if (IsSourceActive() || !arg.pdispVal) CheckError(E_INVALIDARG);
                    const MSHTML::IHTMLElementPtr element(arg.pdispVal);
                    if (!element || U::scmp(element->className, L"section") != 0) CheckError(E_INVALIDARG);
                    const CString value(static_cast<LPCWSTR>(_bstr_t(element->id)));
                    if (value.IsEmpty() || FBELinkNavigation::FindTargetElement(m_doc->m_body.Document(), value) != element)
                        CheckError(E_INVALIDARG);
                    return value;
                };
                MergeAdjacentSections(snapshot, id(args[0]), id(args[1]));
                apply(L"Merge sections");
                request.returnValue = true;
            } else if (method == NormalizeDocumentStructure) {
                bool dryRun = false, removeEmpty = true;
                if (!args.empty()) for (const auto& option : ReadJsonObject(BatchJson(args[0].bstrVal))) {
                    if (option.second != L"true" && option.second != L"false") CheckError(E_INVALIDARG);
                    if (option.first == L"dryRun") dryRun = option.second == L"true";
                    else if (option.first == L"removeEmptySections") removeEmpty = option.second == L"true";
                    else CheckError(E_INVALIDARG);
                }
                const auto count = removeEmpty ? DropEmptySections(snapshot, dryRun) : 0;
                if (count && !dryRun) apply(L"Normalize FB2 structure");
                request.valid = true;
                request.returnValue = CString(L"{\"schemaVersion\":1,\"dryRun\":") + (dryRun ? L"true" : L"false") +
                    L",\"emptySections\":" + Number(count) + L"}";
            } else {
                std::wstring body = L"notes";
                bool dryRun = false;
                if (!args.empty()) for (const auto& option : ReadJsonObject(BatchJson(args[0].bstrVal))) {
                    if (option.first == L"scope") {
                        body = ReadJsonText(option.second).GetString();
                        if (body != L"notes" && body != L"comments") CheckError(E_INVALIDARG);
                    } else if (option.first == L"dryRun" && (option.second == L"true" || option.second == L"false")) {
                        dryRun = option.second == L"true";
                    } else CheckError(E_INVALIDARG);
                }
                const auto stats = Fb2Operations::RenumberBookNotes(snapshot, body);
                if (!dryRun && stats.numbered) apply(L"Renumber notes");
                request.valid = true;
                CString result;
                result.Format(L"{\"schemaVersion\":1,\"dryRun\":%s,\"scope\":\"%s\",\"original\":%zu,\"numbered\":%zu,"
                    L"\"references\":%zu,\"repeated\":%zu,\"unreferenced\":%zu}",
                    dryRun ? L"true" : L"false", body.c_str(), stats.original, stats.numbered, stats.references, stats.repeated, stats.unreferenced);
                request.returnValue = result;
            }
        } catch (const Fb2Operations::Error& problem) {
            request.message = problem.message.c_str();
            CheckError(HRESULT_FROM_WIN32(ERROR_BAD_FORMAT));
        }
    } else if (method >= ScriptFindText && method <= SelectElement) {
        if (!open) CheckError(HRESULT_FROM_WIN32(ERROR_NO_DATA));
        if (method == GoToSourcePosition) {
            if (!IsSourceActive()) CheckError(HRESULT_FROM_WIN32(ERROR_INVALID_STATE));
            const int line = ScriptingCoordinate(args[0]), column = ScriptingCoordinate(args[1]);
            if (line > m_source.SendMessage(SCI_GETLINECOUNT)) CheckError(E_INVALIDARG);
            const auto start = m_source.SendMessage(SCI_POSITIONFROMLINE, line - 1);
            const auto end = m_source.SendMessage(SCI_GETLINEENDPOSITION, line - 1);
            if (column - 1 > m_source.SendMessage(SCI_COUNTCHARACTERS, start, end)) CheckError(E_INVALIDARG);
            SourceGoTo(line, column - 1);
            request.returnValue = true;
        } else if (method == GoToElement || method == SelectElement) {
            if (IsSourceActive() || (method == GoToElement && m_editor_view_state.Current() != BODY))
                CheckError(HRESULT_FROM_WIN32(ERROR_INVALID_STATE));
            const auto document = m_doc->m_body.Document();
            if (method == GoToElement) {
                const CString id(args[0].bstrVal, ::SysStringLen(args[0].bstrVal));
                if (id.IsEmpty() || !ExtendedDialogs::ValidText(id, 4096)) CheckError(E_INVALIDARG);
                const auto element = FBELinkNavigation::FindTargetElement(document, id);
                if (!element) CheckError(HRESULT_FROM_WIN32(ERROR_NOT_FOUND));
                m_doc->m_body.GoTo(element);
            } else {
                const MSHTML::IHTMLElementPtr element(args[0].pdispVal);
                MSHTML::IHTMLDocument3Ptr html(document);
                const MSHTML::IHTMLElementPtr root(html->getElementById(m_editor_view_state.Current() == DESC ? L"fbw_desc" : L"fbw_body"));
                bool belongs = false;
                for (auto current = element; current; current = current->parentElement)
                    if (current == root) { belongs = true; break; }
                if (!belongs) CheckError(E_INVALIDARG);
                const auto range = MSHTML::IHTMLBodyElementPtr(document->body)->createTextRange();
                range->moveToElementText(element);
                range->select();
            }
            request.returnValue = true;
        } else {
            if (m_editor_view_state.Current() != BODY) CheckError(HRESULT_FROM_WIN32(ERROR_INVALID_STATE));
            const bool replace = method == ScriptReplaceText || method == ReplaceAllText;
            const auto options = ParseSearchOptions(args, replace);
            const CString replacement = replace ? CString(args[1].bstrVal, ::SysStringLen(args[1].bstrVal)) : CString();
            if (replace && !ExtendedDialogs::ValidText(replacement, 65536)) CheckError(E_INVALIDARG);
            if (replace && !options.dryRun) CheckError(CheckAutomationTransition());
            request.returnValue = m_doc->m_body.RunScriptingSearch(options.query, replacement,
                method == ScriptFindText || method == ScriptReplaceText, replace, options.dryRun, options.limit,
                method == ScriptFindText || method == FindAllText);
        }
    } else if (method >= ListBinaries && method <= GetCoverImage) {
        if (!open) CheckError(HRESULT_FROM_WIN32(ERROR_NO_DATA));
        if (IsSourceActive()) CheckError(HRESULT_FROM_WIN32(ERROR_INVALID_STATE));
        request.returnValue = ScriptBinaries::Analyze(*m_doc, method, args);
    } else if (method == InspectDocumentFile) {
        request.returnValue = ScriptBook::Inspect(args);
    } else if (method >= GetDocumentStatistics && method <= GetNotes) {
        if (!open) CheckError(HRESULT_FROM_WIN32(ERROR_NO_DATA));
        using namespace ScriptBook;
        CString source, output;
        const bool issueReport = method >= FindBrokenLinks && method <= FindUnreferencedBinaries;
        Doc snapshot;
        if (IsSourceActive() || issueReport) {
            if (!m_xml_script_backend.GetSourceText(source)) CheckError(E_FAIL);
            snapshot = ParseAutomationXml(_bstr_t(source), request);
        } else snapshot = m_doc->CreateDOMForAnalysis();
        if (!Configure(snapshot)) CheckError(HRESULT_FROM_WIN32(ERROR_BAD_FORMAT));
        const Node root = snapshot->documentElement;
        if (issueReport) {
            output = L"\"issues\":" + Issues(Fb2Quality::Check(source), method);
        } else if (method == GetBookMetadata) output = L"\"metadata\":" + Metadata(root);
        else if (method == GetDocumentOutline) output = L"\"sections\":" + Outline(root, L"all");
        else if (method == GetDocumentLinks) output = L"\"links\":" + Links(root);
        else if (method == GetNotes) output = Notes(snapshot, root, args.empty() ? nullptr : &args.front());
        else {
            ULONGLONG count = 0, total = 0;
            Binaries(root, count, total, false);
            output = L"\"statistics\":" + Statistics(root, Scope(args.empty() ? nullptr : &args.front(), false), count, total);
        }
        request.returnValue = CString(L"{\"schemaVersion\":1,") + output + L"}";
    } else if (method == ListScripts || method == GetScriptInfo) {
        request.returnValue = ReadScriptCatalog(m_scripts.Menu(), method, args);
    } else if (method == GetDocumentInfo || method == GetDocumentLocation) {
        const auto& location = m_document_session.Location();
        CString json = open ? L"{\"schemaVersion\":1,\"open\":true" : L"{\"schemaVersion\":1,\"open\":false";
        if (method == GetDocumentLocation) json += DocumentLocationJson(location);
        else {
            const CString path = open && m_doc->m_namevalid ? m_doc->m_filename : CString();
            const CString name = path.IsEmpty() ? CString() :
                CString(::PathFindFileNameW(location.IsArchive() ? location.entryPath : path));
            const wchar_t* format = !open ? L"" : (location.documentType == FictionBookFileType::Fbd ? L"fbd" : L"fb2");
            const CString encoding = open ? CurrentAutomationEncoding(*m_doc,
                IsSourceActive() ? AutomationSourcePrefix(m_source) : CString()) : CString();
            const bool canSave = open &&
                DocumentSavePlan::Create(false, m_doc->m_namevalid, location).target != DocumentSaveTarget::SaveAs;
            const bool modified = open && (IsSourceActive() ? m_source_view_session.IsModified() : m_doc->DocChanged(false));
            json += CString(L",\"name\":") + JsonString(name) + L",\"path\":" + JsonString(path) +
                L",\"format\":" + JsonString(format) + L",\"encoding\":" + JsonString(encoding) +
                L",\"viewMode\":" + JsonString(open ? AutomationViewName(m_editor_view_state.Current()) : CString()) +
                L",\"modified\":" + (modified ? L"true" : L"false") +
                L",\"archive\":" + (location.IsArchive() ? L"true" : L"false") + L",\"canSaveToPath\":" + (canSave ? L"true" : L"false");
        }
        request.returnValue = json + L"}";
    } else if (method == SetCurrentViewMode) {
        if (!open) CheckError(HRESULT_FROM_WIN32(ERROR_NO_DATA));
        const CString mode(args[0].bstrVal, ::SysStringLen(args[0].bstrVal));
        if (!ExtendedDialogs::ValidText(mode, 16)) CheckError(E_INVALIDARG);
        EditorView view;
        if (mode == L"design") view = BODY;
        else if (mode == L"description") view = DESC;
        else if (mode == L"source") view = SOURCE;
        else { CheckError(E_INVALIDARG); return; }
        if (m_editor_view_state.Current() != view) {
            CheckError(CheckAutomationTransition());
            SilentDocumentOperation silent;
            FbeScriptDiagnostics::ScopedDialogSuppression quiet;
            ShowView(view);
            if (m_editor_view_state.Current() != view) {
                m_hasDeferredPasteView = false;
                CheckError(HRESULT_FROM_WIN32(ERROR_INVALID_STATE));
            }
        }
        request.returnValue = true;
    } else if (method >= CanUndo && method <= ScriptRedo) {
        const bool redo = method == CanRedo || method == ScriptRedo;
        const bool invoke = method == ScriptUndo || method == ScriptRedo;
        bool available = false;
        if (invoke) CheckError(CheckAutomationTransition());
        if (open && IsSourceActive()) {
            const bool native = m_source.SendMessage(redo ? SCI_CANREDO : SCI_CANUNDO) != 0;
            available = native || m_xml_script_backend.CanUndoFromSource(redo);
            if (available && invoke) {
                if (native) m_source.SendMessage(redo ? SCI_REDO : SCI_UNDO);
                else available = m_xml_script_backend.UndoFromSource(redo);
            }
        } else if (open) {
            OLECMD command = {static_cast<ULONG>(redo ? IDM_REDO : IDM_UNDO), 0};
            ActiveView().QueryStatus(&command, 1);
            available = (command.cmdf & OLECMDF_ENABLED) != 0;
            if (available && invoke) {
                BOOL handled = FALSE;
                CheckError(static_cast<HRESULT>(redo ? ActiveView().OnRedo(0, 0, nullptr, handled) :
                    ActiveView().OnUndo(0, 0, nullptr, handled)));
            }
        }
        request.returnValue = available;
    } else if (method == RunDocumentScriptEx) {
        const ULONGLONG start = ::GetTickCount64();
        BatchScriptInvocation invocation;
        const wchar_t* changed = L"false";
        HRESULT error = S_OK;
        CString message;
        const wchar_t* status = L"ok";
        try {
            if (!controller && (!context || !context->batchInvocation)) CheckError(ControllerRequired);
            if (!open) CheckError(HRESULT_FROM_WIN32(ERROR_NO_DATA));
            if (ScriptCancellationRequested()) CheckError(HRESULT_FROM_WIN32(ERROR_CANCELLED));
            const bool interactive = ParseScriptInvocation(args, invocation);
            invocation.noninteractive = !interactive;
            const CString requested(args[0].bstrVal, ::SysStringLen(args[0].bstrVal));
            CString scriptPath;
            if (requested.FindOneOf(L"\\/:") >= 0) scriptPath = AutomationFilePath(args[0].bstrVal);
            else {
                if (requested.IsEmpty() || !ExtendedDialogs::ValidText(requested, 128)) CheckError(E_INVALIDARG);
                for (const auto& script : m_scripts.Menu().Items())
                    if (!script.isFolder && script.uid.CompareNoCase(requested) == 0) { scriptPath = script.path; break; }
                if (scriptPath.IsEmpty()) CheckError(HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND));
            }
            if (scriptPath.Right(3).CompareNoCase(L".js") || IsDocumentController(scriptPath) ||
                ScriptCards::UsesClassicController(scriptPath)) CheckError(E_INVALIDARG);
            const DWORD attrs = ::GetFileAttributesW(scriptPath);
            if (attrs == INVALID_FILE_ATTRIBUTES) CheckError(HRESULT_FROM_WIN32(::GetLastError()));
            if (attrs & FILE_ATTRIBUTE_DIRECTORY) CheckError(HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME));
            CHandle revision;
            bool permitted = interactive;
            if (!interactive) {
                // Deny writes/removal to the checked script until MSHTML returns from invoking it.
                const HANDLE handle = ::CreateFileW(scriptPath, GENERIC_READ, FILE_SHARE_READ,
                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (handle == INVALID_HANDLE_VALUE) CheckError(HRESULT_FROM_WIN32(::GetLastError()));
                revision.Attach(handle);
                const auto card = ScriptCards::LoadFile(scriptPath);
                const auto compatibility = EffectiveBatchCompatibility(card);
                permitted = compatibility == L"safe" ||
                    (compatibility == L"conditional" && BatchArgumentsMatch(card, invocation.arguments));
                if (!permitted) {
                    status = L"needs-interaction";
                    error = E_ACCESSDENIED;
                    message = compatibility == L"conditional" ? L"Required batch arguments were not supplied." :
                        L"The current script revision is not approved for noninteractive execution.";
                }
            }
            if (permitted) {
                if (IsSourceActive() || m_document_close_active) CheckError(HRESULT_FROM_WIN32(ERROR_BUSY));
                CheckError(CheckAutomationTransition());
                if (ExecutionContexts().size() >= 240) CheckError(HRESULT_FROM_WIN32(ERROR_STACK_OVERFLOW));
                CString before, after;
                const bool beforeRead = m_xml_script_backend.GetSourceText(before);
                const GUID identity = m_doc->ClipboardIdentity();
                const CString encoding = m_doc->EffectiveSaveEncoding();
                const bool dirty = DocChanged();
                changed = L"null";
                {
                    FbeScriptDiagnostics::ScopedDialogSuppression quiet;
                    error = m_doc->RunScript(scriptPath, true, &invocation);
                }
                if (!m_document_session.HasDocument() || !::IsEqualGUID(identity, m_doc->ClipboardIdentity()) ||
                    encoding != m_doc->EffectiveSaveEncoding() || dirty != DocChanged()) changed = L"true";
                else if (beforeRead && m_xml_script_backend.GetSourceText(after)) changed = before == after ? L"false" : L"true";
                if (!invocation.interaction.IsEmpty()) {
                    status = L"needs-interaction";
                    error = E_ACCESSDENIED;
                    message = L"User interaction required: " + invocation.interaction;
                    invocation.result = L"null";
                } else CheckError(error);
                if (invocation.cancelled || ScriptCancellationRequested()) CheckError(HRESULT_FROM_WIN32(ERROR_CANCELLED));
            }
        } catch (const _com_error& failure) {
            error = failure.Error();
            status = invocation.cancelled || error == E_ABORT || error == HRESULT_FROM_WIN32(ERROR_CANCELLED) ?
                L"cancelled" : L"error";
            message = invocation.errorMessage.IsEmpty() ? CString(failure.ErrorMessage()) : invocation.errorMessage;
        }
        request.returnValue = ScriptRunJson(status, ::GetTickCount64() - start, changed, invocation, error, message);
    } else if (method == IsDocumentOpen) {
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
        CComPtr<IStream> checkedInput;
        bool repaired = false;
        bool reopening = false;
        CString path;
        const auto prepareOpen = [&](const CString& inputPath, bool allowRepair) {
            const auto validation = AutomationOpenValidation(request);
            source = {};
            request.valid = false;
            request.line = request.column = 0;
            request.message.Empty();
            const auto& path = inputPath;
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
                const DWORD share = validation != OpenValidation::Normal ? STGM_SHARE_DENY_WRITE : STGM_SHARE_DENY_NONE;
                CheckError(::SHCreateStreamOnFileEx(path, STGM_READ | share, 0, FALSE, nullptr, &input));
                if (request.classicCompatibility && !reopening) checkedInput = input;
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
            if (validation != OpenValidation::Normal) {
                const auto type = DetectFictionBookFileType(source.IsArchive() ? source.location.entryPath : path);
                if (!request.classicCompatibility && type != FictionBookFileType::Fb2) {
                    request.message = L"XSD opening modes require an FB2 document.";
                    CheckError(HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED));
                }
                CheckError(FB::Doc::ValidateScriptingXml(_bstr_t(xml->xml), request.valid,
                    request.line, request.column, request.message, type));
                if (!request.valid) {
                    if (validation != OpenValidation::Repair || !allowRepair) CheckError(HRESULT_FROM_WIN32(ERROR_BAD_FORMAT));
                    RepairMetadataForOpen(xml, type, request);
                    source.rawBytes = FbeScripts::DocumentSave::Bytes(xml, true);
                    repaired = true;
                } else if (!source.IsArchive() && (!request.classicCompatibility || reopening)) {
                    source.rawBytes = CheckedSourceBytes(input);
                }
            }
        };
        if (method == OpenDocument) {
            const CString requested(args[0].bstrVal, ::SysStringLen(args[0].bstrVal));
            if (!ExtendedDialogs::ValidText(requested, MAX_PATH - 1) || requested.IsEmpty())
                CheckError(HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME));
            path = AutomationFilePath(_bstr_t(AbsoluteScriptPath(requested)));
            reopening = open && DocChanged() && (mode == SaveMode::Save || mode == SaveMode::Prompt) &&
                DocumentSave::SameFile(m_document_session.Location().storagePath, path);
            prepareOpen(path, true);
            if (reopening && repaired) {
                request.valid = false;
                request.message = L"Save or discard the current edits before reopening the same file with repair.";
                CheckError(HRESULT_FROM_WIN32(ERROR_REQUEST_ABORTED));
            }
        }
        CheckError(ResolveAutomationSaveMode(mode, &request.fileCommitted));
        if (reopening && request.fileCommitted) {
            // Atomic saves can replace a file behind a hard-link alias.
            const auto savedPath = m_document_session.Location().storagePath;
            prepareOpen(DocumentSave::SameFile(path, savedPath) ? path : savedPath, false);
        }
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
            if (repaired) {
                m_doc->ResetSavePoint();
                MarkRecoveryDirty();
            }
        }
        request.returnValue = true;
    } else if (method == ValidateXML || method == ValidateXMLDocument || method == SetXML || method == SetXMLDocument) {
        const bool apply = method == SetXML || method == SetXMLDocument;
        if (apply && !open) CheckError(HRESULT_FROM_WIN32(ERROR_NO_DATA));
        if (apply) {
            CheckError(CheckAutomationTransition());
            if (request.explicitXmlHistory && HasMarkupUndoUnit(m_doc->m_body.Document().GetInterfacePtr()))
                CheckError(HRESULT_FROM_WIN32(ERROR_BUSY));
        }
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
                    encodingChanged ? declaredEncoding : CString(), contentChanged, request.clearXmlHistory);
                request.valid = applied.valid;
                request.message = applied.message;
                request.line = applied.line;
                request.column = applied.column;
                if (!applied.valid) CheckError(FAILED(applied.error) ? applied.error : E_FAIL);
            } else if (request.clearXmlHistory) {
                CheckError(m_xml_script_backend.ClearHistory());
                InvalidateUi(UiDirtyToolbar | UiDirtyStatus);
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
                doc->setProperty(L"SelectionNamespaces", _variant_t(
                    L"xmlns:fb='http://www.gribuser.ru/xml/fictionbook/2.0' "
                    L"xmlns:xlink='http://www.w3.org/1999/xlink'"));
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
            if (path.Right(3).CompareNoCase(L".js") || IsDocumentController(path) ||
                ScriptCards::UsesClassicController(path)) CheckError(E_INVALIDARG);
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
