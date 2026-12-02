namespace {
namespace ScriptBook {
using Doc = MSXML2::IXMLDOMDocument2Ptr;
using Node = MSXML2::IXMLDOMNodePtr;
constexpr auto Ns = L"http://www.gribuser.ru/xml/fictionbook/2.0";
constexpr auto XLink = L"http://www.w3.org/1999/xlink";

bool Configure(const Doc& doc)
{
    const auto root = doc ? doc->documentElement : MSXML2::IXMLDOMElementPtr();
    if (!root || _bstr_t(root->baseName) != _bstr_t(L"FictionBook") ||
        _bstr_t(root->namespaceURI) != _bstr_t(Ns)) return false;
    doc->setProperty(L"SelectionNamespaces", _variant_t(L"xmlns:fb='http://www.gribuser.ru/xml/fictionbook/2.0' xmlns:l='http://www.w3.org/1999/xlink'"));
    return true;
}

CString Text(const Node& node)
{
    return node ? CString(static_cast<LPCWSTR>(_bstr_t(node->text))) : CString();
}

CString Attribute(const Node& node, const wchar_t* name)
{
    const auto attributes = node->attributes;
    const Node plain = attributes->getQualifiedItem(name, L"");
    // The visual serializer can still attach unprefixed FB2 attributes to
    // the FB2 namespace in its detached DOM. Parsed Source XML has no such namespace.
    return Text(plain ? plain : Node(attributes->getQualifiedItem(name, Ns)));
}

CString Href(const Node& node)
{
    return Text(node->attributes->getQualifiedItem(L"href", XLink));
}

CString Kind(const Node& node) { return CString(static_cast<LPCWSTR>(_bstr_t(node->baseName))); }

CString Number(ULONGLONG value)
{
    CString json;
    json.Format(L"%llu", value);
    return json;
}

template<typename Write>
CString Array(const Node& root, LPCWSTR query, Write write)
{
    CString json(L"[");
    const auto nodes = root->selectNodes(query);
    const auto count = nodes->length;
    for (long i = 0; i < count; ++i) {
        if (i) json += L',';
        json += write(Node(nodes->item[i]));
    }
    return json + L"]";
}

CString SeriesEntry(const Node& node, LPCWSTR source)
{
    CString json = CString(L"{\"name\":") + JsonString(Attribute(node, L"name")) +
        L",\"number\":" + JsonString(Attribute(node, L"number"));
    if (source) json += L",\"source\":" + JsonString(source);
    const Node language = node->attributes->getQualifiedItem(L"lang", L"http://www.w3.org/XML/1998/namespace");
    if (language) json += L",\"language\":" + JsonString(Text(language));
    const CString children = Array(node, L"fb:sequence", [](const Node& child) { return SeriesEntry(child, nullptr); });
    if (children != L"[]") json += L",\"children\":" + children;
    return json + L"}";
}

CString StandaloneXml(const Node& node)
{
    Doc fragment;
    CheckError(fragment.CreateInstance(__uuidof(MSXML2::DOMDocument60)));
    const MSXML2::IXMLDOMDocument3Ptr importer(fragment);
    fragment->appendChild(importer->importNode(node, VARIANT_TRUE));
    return CString(static_cast<LPCWSTR>(_bstr_t(fragment->xml)));
}

CString Metadata(const Node& book)
{
    CString json(L"{");
    const auto field = [&](LPCWSTR name, LPCWSTR query) {
        if (json.GetLength() > 1) json += L',';
        const auto node = book->selectSingleNode(query);
        json += JsonString(name) + L":" + (node ? JsonString(Text(node)) : CString(L"null"));
    };
    field(L"title", L"fb:description/fb:title-info/fb:book-title");
    field(L"language", L"fb:description/fb:title-info/fb:lang");
    field(L"sourceLanguage", L"fb:description/fb:title-info/fb:src-lang");
    field(L"keywords", L"fb:description/fb:title-info/fb:keywords");
    field(L"annotation", L"fb:description/fb:title-info/fb:annotation");
    const auto annotation = book->selectSingleNode(L"fb:description/fb:title-info/fb:annotation");
    json += L",\"annotationXml\":";
    json += annotation ? JsonString(StandaloneXml(annotation)) : CString(L"null");
    field(L"isbn", L"fb:description/fb:publish-info/fb:isbn");
    field(L"publisher", L"fb:description/fb:publish-info/fb:publisher");
    field(L"year", L"fb:description/fb:publish-info/fb:year");
    field(L"documentVersion", L"fb:description/fb:document-info/fb:version");
    field(L"id", L"fb:description/fb:document-info/fb:id");
    json += L",\"authors\":" + Array(book, L"fb:description/fb:title-info/fb:author", [](const Node& author) {
        CString fields(L"{");
        for (const auto* key : {L"first-name", L"middle-name", L"last-name", L"nickname", L"home-page", L"email", L"id"}) {
            const CString query = CString(L"fb:") + key;
            const auto children = author->selectNodes(query.GetString());
            if (!children->length) continue;
            if (fields.GetLength() > 1) fields += L',';
            fields += JsonString(key) + L":";
            if (!wcscmp(key, L"home-page") || !wcscmp(key, L"email"))
                fields += Array(author, query, [](const Node& value) { return JsonString(Text(value)); });
            else fields += JsonString(Text(children->item[0]));
        }
        return fields + L"}";
    });
    json += L",\"genres\":" + Array(book, L"fb:description/fb:title-info/fb:genre", [](const Node& genre) {
        return CString(L"{\"name\":") + JsonString(Text(genre)) + L",\"match\":" + JsonString(Attribute(genre, L"match")) + L"}";
    });
    json += L",\"series\":" + Array(book,
        L"fb:description/fb:title-info//fb:sequence | fb:description/fb:publish-info//fb:sequence", [](const Node& series) {
        return CString(L"{\"name\":") + JsonString(Attribute(series, L"name")) +
            L",\"number\":" + JsonString(Attribute(series, L"number")) +
            L",\"source\":" + JsonString(series->selectSingleNode(L"ancestor::fb:publish-info") ? L"publish-info" : L"title-info") + L"}";
    });
    json += L",\"seriesTree\":" + Array(book,
        L"fb:description/fb:title-info/fb:sequence | fb:description/fb:publish-info/fb:sequence", [](const Node& series) {
        return SeriesEntry(series, Kind(series->parentNode) == L"publish-info" ? L"publish-info" : L"title-info");
    });
    return json + L"}";
}

CString Scope(const CComVariant* argument, bool notesOnly)
{
    if (!argument) return L"all";
    const auto json = FbeScripts::BatchJson(argument->bstrVal);
    using FbeScripts::ExtendedDialogs::Take;
    using FbeScripts::ExtendedDialogs::Text;
    size_t cursor = 0;
    CString scope(L"all"), key;
    if (!Take(json, cursor, L'{')) CheckError(E_INVALIDARG);
    if (!Take(json, cursor, L'}')) {
        if (!Text(json, cursor, key, 8) || key != L"scope" || !Take(json, cursor, L':') ||
            !Text(json, cursor, scope, 16) || !Take(json, cursor, L'}')) CheckError(E_INVALIDARG);
    }
    if (scope == L"all" || scope == L"notes" || scope == L"comments" ||
        (!notesOnly && (scope == L"main" || scope == L"annotation"))) return scope;
    CheckError(E_INVALIDARG);
    return CString();
}

CString Binaries(const Node& root, ULONGLONG& count, ULONGLONG& total, bool details)
{
    const auto binaries = root->selectNodes(L"fb:binary");
    const long length = binaries->length;
    count = static_cast<ULONGLONG>(length);
    CString json(L"[");
    for (long i = 0; i < length; ++i) {
        const Node binary = binaries->item[i];
        ULONGLONG size = 0;
        const bool valid = Fb2Quality::BinarySize(binary, size);
        total += size;
        if (!details) continue;
        if (i) json += L',';
        json += L"{\"id\":" + JsonString(Attribute(binary, L"id")) +
            L",\"contentType\":" + JsonString(Attribute(binary, L"content-type")) +
            L",\"size\":" + (valid ? Number(size) : CString(L"null")) + L"}";
    }
    return json + L"]";
}

struct TextCount {
    ULONGLONG characters = 0, words = 0;
    void Add(const CString& text)
    {
        std::vector<WORD> types(static_cast<size_t>(text.GetLength()));
        if (types.empty()) return;
        if (!::GetStringTypeW(CT_CTYPE1, text, text.GetLength(), types.data()))
            CheckError(HRESULT_FROM_WIN32(::GetLastError()));
        bool inWord = false;
        for (int i = 0; i < text.GetLength(); ++i) {
            const bool word = (types[static_cast<size_t>(i)] & (C1_ALPHA | C1_DIGIT)) != 0;
            if (word && !inWord) ++words;
            inWord = word;
            ++characters;
            if (text[i] >= 0xd800 && text[i] <= 0xdbff && i + 1 < text.GetLength() &&
                text[i + 1] >= 0xdc00 && text[i + 1] <= 0xdfff) ++i;
        }
    }
};

CString Statistics(const Node& book, const CString& scope, ULONGLONG binaries, ULONGLONG binaryBytes)
{
    const wchar_t* bodies = L"fb:body | fb:description/fb:title-info/fb:annotation";
    if (scope == L"main") bodies = L"fb:body[1]";
    else if (scope == L"notes") bodies = L"fb:body[@name='notes' or @fb:name='notes']";
    else if (scope == L"comments") bodies = L"fb:body[@name='comments' or @fb:name='comments']";
    else if (scope == L"annotation") bodies = L"fb:description/fb:title-info/fb:annotation";
    const auto roots = book->selectNodes(bodies);
    TextCount text;
    ULONGLONG paragraphs = 0, chapters = 0, sections = 0, images = 0, notes = 0, comments = 0, internal = 0, external = 0;
    for (long i = 0, length = roots->length; i < length; ++i) {
        const Node root = roots->item[i];
        const CString name = Attribute(root, L"name");
        const auto blocks = root->selectNodes(L".//fb:p | .//fb:v | .//fb:subtitle | .//fb:text-author | .//fb:td | .//fb:th");
        for (long j = 0, blocksLength = blocks->length; j < blocksLength; ++j) {
            const Node block = blocks->item[j];
            const CString kind = Kind(block);
            if (kind == L"p") ++paragraphs;
            // Inline cells without paragraphs are text blocks too.
            if ((kind == L"td" || kind == L"th") && block->selectSingleNode(L".//fb:p")) continue;
            text.Add(Text(block));
        }
        sections += static_cast<ULONGLONG>(root->selectNodes(L".//fb:section")->length);
        const auto direct = static_cast<ULONGLONG>(root->selectNodes(L"fb:section")->length);
        if (name == L"notes") notes += direct;
        else if (name == L"comments") comments += direct;
        else chapters += direct;
        images += static_cast<ULONGLONG>(root->selectNodes(L".//fb:image")->length);
        const auto links = root->selectNodes(L".//fb:a[@l:href]");
        for (long j = 0, linkCount = links->length; j < linkCount; ++j) {
            const CString target = Href(links->item[j]);
            if (target.Left(1) == L"#") ++internal;
            else if (!target.IsEmpty()) ++external;
        }
    }
    if (scope == L"all") images += static_cast<ULONGLONG>(book->selectNodes(L"fb:description//fb:coverpage/fb:image")->length);
    return CString(L"{\"scope\":") + JsonString(scope) + L",\"characters\":" + Number(text.characters) +
        L",\"words\":" + Number(text.words) + L",\"paragraphs\":" + Number(paragraphs) + L",\"chapters\":" + Number(chapters) +
        L",\"sections\":" + Number(sections) + L",\"images\":" + Number(images) + L",\"notes\":" + Number(notes) +
        L",\"comments\":" + Number(comments) + L",\"internalLinks\":" + Number(internal) + L",\"externalLinks\":" + Number(external) +
        L",\"binaries\":" + Number(binaries) + L",\"binaryBytes\":" + Number(binaryBytes) + L"}";
}

CString ElementPath(Node element)
{
    CString path;
    for (; element && element->nodeType == MSXML2::NODE_ELEMENT; element = element->parentNode) {
        const CString name = Kind(element);
        unsigned index = 1;
        for (auto prev = element->previousSibling; prev; prev = prev->previousSibling)
            if (prev->nodeType == MSXML2::NODE_ELEMENT && Kind(prev) == name) ++index;
        path = L"/" + name + L"[" + Number(index) + L"]" + path;
    }
    return path;
}

CString Outline(const Node& root, const CString& scope)
{
    const wchar_t* query = L"fb:body//fb:section";
    if (scope == L"notes") query = L"fb:body[@name='notes' or @fb:name='notes']//fb:section";
    else if (scope == L"comments") query = L"fb:body[@name='comments' or @fb:name='comments']//fb:section";
    return Array(root, query, [](const Node& node) {
        const auto body = node->selectSingleNode(L"ancestor::fb:body[1]");
        return CString(L"{\"id\":") + JsonString(Attribute(node, L"id")) + L",\"title\":" +
            JsonString(Text(node->selectSingleNode(L"fb:title"))) +
            L",\"body\":" + JsonString(Attribute(body, L"name")) + L",\"path\":" + JsonString(ElementPath(node)) + L"}";
    });
}

CString LinkEntry(const Node& node)
{
    const CString target = Href(node);
    return CString(L"{\"element\":") + JsonString(Kind(node)) + L",\"id\":" + JsonString(Attribute(node, L"id")) +
        L",\"path\":" + JsonString(ElementPath(node)) + L",\"href\":" + JsonString(target) +
        L",\"type\":" + JsonString(Attribute(node, L"type")) + L",\"internal\":" +
        (target.Left(1) == L"#" ? L"true}" : L"false}");
}

CString Links(const Node& root)
{
    return Array(root, L".//fb:a[@l:href] | .//fb:image[@l:href]", LinkEntry);
}

std::map<CString, std::vector<Node>> IdIndex(const Doc& document)
{
    std::map<CString, std::vector<Node>> index;
    const auto ids = document->selectNodes(L"//*[@id or @fb:id]");
    for (long i = 0, count = ids->length; i < count; ++i) {
        const Node node = ids->item[i];
        index[Attribute(node, L"id")].push_back(node);
    }
    return index;
}

CString Notes(const Doc& document, const Node& root, const CComVariant* argument)
{
    CString scope(L"all");
    bool includeText = false, includeReferences = false;
    if (argument) {
        using namespace FbeScripts;
        for (const auto& option : ReadJsonObject(BatchJson(argument->bstrVal))) {
            if (option.first == L"scope") {
                scope = ReadJsonText(option.second);
                if (scope != L"all" && scope != L"notes" && scope != L"comments") CheckError(E_INVALIDARG);
            } else {
                if (option.second != L"true" && option.second != L"false") CheckError(E_INVALIDARG);
                if (option.first == L"includeText") includeText = option.second == L"true";
                else if (option.first == L"includeReferences") includeReferences = option.second == L"true";
                else CheckError(E_INVALIDARG);
            }
        }
    }
    const auto ids = IdIndex(document);
    const auto sections = root->selectNodes(
        L"fb:body[@name='notes' or @name='comments' or @fb:name='notes' or @fb:name='comments']//fb:section");
    std::set<CString> noteIds;
    for (long i = 0, count = sections->length; i < count; ++i) {
        const CString id = Attribute(sections->item[i], L"id");
        if (!id.IsEmpty()) noteIds.insert(id);
    }
    std::map<CString, std::vector<Node>> references;
    CString diagnostics(L"[");
    const auto links = root->selectNodes(L".//fb:a[@l:href]");
    for (long i = 0, count = links->length; i < count; ++i) {
        const Node link = links->item[i];
        const CString href = Href(link);
        if (href.Left(1) != L"#") continue;
        const CString id = href.Mid(1);
        const bool noteTarget = noteIds.count(id) != 0;
        if (!noteTarget && Attribute(link, L"type") != L"note") continue;
        const auto target = ids.find(id);
        const auto candidates = target == ids.end() ? 0 : target->second.size();
        if (noteTarget && candidates == 1) references[id].push_back(link);
        else {
            if (diagnostics.GetLength() > 1) diagnostics += L',';
            const auto code = candidates > 1 ? L"ambiguous-note-reference" :
                (candidates == 1 ? L"wrong-note-target" : L"missing-note");
            diagnostics += CString(L"{\"code\":") + JsonString(code) + L",\"id\":" + JsonString(id) +
                L",\"candidateCount\":" + Number(candidates) + L",\"reference\":" + LinkEntry(link) + L"}";
        }
    }
    CString output(L"\"notes\":[");
    bool first = true;
    for (long i = 0, count = sections->length; i < count; ++i) {
        const Node note = sections->item[i];
        const CString body = Attribute(note->selectSingleNode(L"ancestor::fb:body[1]"), L"name");
        if (scope != L"all" && scope != body) continue;
        if (!first) output += L',';
        first = false;
        const CString id = Attribute(note, L"id");
        const auto found = references.find(id);
        const auto countReferences = found == references.end() ? 0 : found->second.size();
        output += CString(L"{\"id\":") + JsonString(id) + L",\"type\":" + JsonString(body == L"notes" ? L"note" : L"comment") +
            L",\"title\":" + JsonString(Text(note->selectSingleNode(L"fb:title"))) +
            L",\"body\":" + JsonString(body) + L",\"path\":" + JsonString(ElementPath(note)) +
            L",\"referenceCount\":" + Number(countReferences) + L",\"unreferenced\":" +
            (countReferences ? L"false" : L"true");
        if (includeText) output += L",\"text\":" + JsonString(Text(note));
        if (includeReferences) {
            output += L",\"references\":[";
            if (countReferences) for (size_t j = 0; j < countReferences; ++j) {
                if (j) output += L',';
                output += LinkEntry(found->second[j]);
            }
            output += L']';
        }
        output += L'}';
    }
    return output + L"],\"diagnostics\":" + diagnostics + L"]";
}

CString Issues(const Fb2Quality::Report& report, DISPID method)
{
    CString json(L"[");
    for (const auto& issue : report.issues) {
        using namespace FbeScripts;
        const CString& code = issue.code;
        if (method == FindBrokenLinks && code != L"Q-LINK-MISSING" && code != L"Q-NOTE-MISSING" &&
            code != L"Q-NOTE-WRONG-TARGET" && code != L"Q-IMAGE-MISSING-BINARY" && code != L"Q-LINK-INVALID-HREF" &&
            code != L"Q-IMAGE-INVALID-HREF" && code != L"Q-IMAGE-NONLOCAL" && code != L"Q-NOTE-NONLOCAL") continue;
        if (method == FindDuplicateIds && code != L"Q-LINK-DUPLICATE-ID" && code != L"Q-BINARY-DUPLICATE-ID") continue;
        if (method == FindUnreferencedBinaries && code != L"Q-BINARY-UNUSED") continue;
        if (json.GetLength() > 1) json += L',';
        CString path(L"[");
        for (int index : issue.elementPath) {
            if (path.GetLength() > 1) path += L',';
            path += Number(static_cast<unsigned>(index));
        }
        const auto severity = issue.severity == Fb2Quality::Severity::Error ? L"error" :
            (issue.severity == Fb2Quality::Severity::Warning ? L"warning" : L"info");
        json += L"{\"code\":" + JsonString(code) + L",\"message\":" + JsonString(issue.message) +
            L",\"severity\":" + JsonString(severity) + L",\"attribute\":" + JsonString(issue.attributeName) +
            L",\"value\":" + JsonString(issue.attributeValue) + L",\"path\":" + path + L"]" +
            L",\"line\":" + Number(static_cast<unsigned>((std::max)(0, issue.line))) +
            L",\"column\":" + Number(static_cast<unsigned>((std::max)(0, issue.column))) + L"}";
    }
    return json + L"]";
}

using InspectOptions = std::map<std::wstring, bool>;
InspectOptions InspectionOptions(const std::vector<CComVariant>& args)
{
    InspectOptions result = {{L"metadata", true}, {L"statistics", true}, {L"structure", false},
        {L"binaries", false}, {L"diagnostics", true}};
    if (args.size() == 1) return result;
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
        const auto option = result.find(std::wstring(key));
        if (option == result.end()) CheckError(E_INVALIDARG);
        JsonSkipWhitespace(json, cursor);
        const size_t start = cursor;
        if (!JsonSkipValue(json, cursor)) CheckError(E_INVALIDARG);
        const auto value = json.substr(start, cursor - start);
        if (value != L"true" && value != L"false") CheckError(E_INVALIDARG);
        option->second = value == L"true";
        if (Take(json, cursor, L'}')) break;
        if (!Take(json, cursor, L',')) CheckError(E_INVALIDARG);
    }
    return result;
}

CString Inspect(const std::vector<CComVariant>& args)
{
    const CString path = AutomationFilePath(args[0].bstrVal);
    const auto options = InspectionOptions(args);
    auto location = CreateNormalDocumentLocation(path, DetectFictionBookFileType(path));
    CComPtr<IStream> input;
    if (DetectDocumentContainerKind(path) != DocumentContainerKind::None) {
        FbeArchive::ResolvedDocument resolved;
        FbeArchive::Error error;
        if (!FbeArchiveUi::ResolveOpenRequest(path, resolved, nullptr, &error, false)) {
            if (error.systemError) CheckError(HRESULT_FROM_WIN32(error.systemError));
            if (error.code == FbeArchive::ErrorCode::EntryAmbiguous) CheckError(HRESULT_FROM_WIN32(ERROR_MORE_DATA));
            CheckError(HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED));
        }
        location = resolved.location;
        input.Attach(::SHCreateMemStream(resolved.rawBytes.data(), static_cast<UINT>(resolved.rawBytes.size())));
        if (!input) CheckError(E_OUTOFMEMORY);
    } else {
        if (location.documentType == FictionBookFileType::Unknown) CheckError(HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED));
        CheckError(::SHCreateStreamOnFileEx(path, STGM_READ | STGM_SHARE_DENY_WRITE, 0, FALSE, nullptr, &input));
        STATSTG stat = {};
        CheckError(input->Stat(&stat, STATFLAG_NONAME));
        if (stat.cbSize.QuadPart > FbeArchive::kMaximumDocumentBytes)
            CheckError(HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE));
    }
    const auto doc = FB::Doc::CreateDetachedScriptingXml();
    const bool loaded = doc->load(_variant_t(static_cast<IUnknown*>(input.p))) == VARIANT_TRUE;
    input.Release();
    const bool validBook = loaded && Configure(doc);
    CString json = CString(L"{\"schemaVersion\":1,\"status\":") + (validBook ? L"\"ok\"" : L"\"error\"") +
        L",\"format\":" + JsonString(location.documentType == FictionBookFileType::Fbd ? L"fbd" : L"fb2") + DocumentLocationJson(location);
    if (!validBook) {
        if (options.at(L"diagnostics")) {
            XmlScriptApiRequest diagnostic;
            if (!loaded) ReadXmlDiagnostic(doc, diagnostic);
            else diagnostic.message = L"The document has no FictionBook root element.";
            json += L",\"diagnostics\":[{\"code\":\"invalid-book\",\"message\":" + JsonString(diagnostic.message) +
                L",\"line\":" + Number(static_cast<unsigned>((std::max)(0, diagnostic.line))) +
                L",\"column\":" + Number(static_cast<unsigned>((std::max)(0, diagnostic.column))) + L"}]";
        }
        return json + L"}";
    }
    const Node root = doc->documentElement;
    if (options.at(L"metadata")) json += L",\"metadata\":" + Metadata(root);
    const bool details = options.at(L"binaries");
    if (details || options.at(L"statistics")) {
        ULONGLONG count = 0, total = 0;
        const CString binaries = Binaries(root, count, total, details);
        if (details) json += L",\"binaries\":" + binaries;
        if (options.at(L"statistics")) json += L",\"statistics\":" + Statistics(root, L"all", count, total);
    }
    if (options.at(L"structure") || options.at(L"diagnostics")) {
        const CString xml(static_cast<LPCWSTR>(_bstr_t(doc->xml)));
        const auto quality = Fb2Quality::Check(xml);
        if (options.at(L"diagnostics")) json += L",\"diagnostics\":" + Issues(quality, FbeScripts::InspectDocumentFile);
        if (options.at(L"structure")) {
            json += L",\"outline\":" + Outline(root, L"all");
            if (location.documentType == FictionBookFileType::Fb2) {
                XmlScriptApiRequest validation;
                CheckError(FB::Doc::ValidateScriptingXml(_bstr_t(xml), validation.valid, validation.line, validation.column, validation.message));
                json += CString(L",\"schema\":{\"valid\":") + (validation.valid ? L"true" : L"false") +
                    L",\"message\":" + JsonString(validation.message) + L",\"line\":" + Number(static_cast<unsigned>((std::max)(0, validation.line))) +
                    L",\"column\":" + Number(static_cast<unsigned>((std::max)(0, validation.column))) + L"}";
            }
        }
    }
    return json + L"}";
}
}
}
