#include "../fb2-operations/Fb2Operations.h"
#include "../BinaryId.h"

namespace {
namespace ScriptBook {
Node Element(const Doc& document, LPCWSTR tag, const CString& value = CString())
{
    const Node node = document->createNode(_variant_t(static_cast<long>(MSXML2::NODE_ELEMENT)), tag, Ns);
    if (!value.IsEmpty()) node->appendChild(document->createTextNode(value.GetString()));
    return node;
}

void SetAttribute(const Node& node, LPCWSTR name, const CString& value)
{
    MSXML2::IXMLDOMElementPtr element(node);
    element->setAttribute(name, _variant_t(value.GetString()));
}

Node AnnotationFragment(const Doc& document, const CString& xml)
{
    Doc fragment;
    CheckError(fragment.CreateInstance(__uuidof(MSXML2::DOMDocument60)));
    fragment->async = VARIANT_FALSE;
    fragment->validateOnParse = VARIANT_FALSE;
    fragment->resolveExternals = VARIANT_FALSE;
    fragment->preserveWhiteSpace = VARIANT_TRUE;
    fragment->setProperty(L"ProhibitDTD", _variant_t(true));
    if (fragment->loadXML(xml.GetString()) != VARIANT_TRUE) CheckError(E_INVALIDARG);
    const Node root = fragment->documentElement;
    if (!root || Kind(root) != L"annotation" || _bstr_t(root->namespaceURI) != _bstr_t(Ns))
        CheckError(E_INVALIDARG);
    const MSXML2::IXMLDOMDocument3Ptr importer(document);
    return importer->importNode(root, VARIANT_TRUE);
}

Node BuildSeries(const Doc& document, const std::map<std::wstring, std::wstring>& series, bool root)
{
    using namespace FbeScripts;
    const auto name = series.find(L"name"), number = series.find(L"number"), where = series.find(L"source");
    const auto children = series.find(L"children"), language = series.find(L"language");
    if (name == series.end() || (!root && where != series.end()) ||
        series.size() != 1 + static_cast<size_t>(number != series.end()) + static_cast<size_t>(where != series.end()) +
        static_cast<size_t>(children != series.end()) + static_cast<size_t>(language != series.end())) CheckError(E_INVALIDARG);
    const Node node = Element(document, L"sequence");
    SetAttribute(node, L"name", ReadJsonText(name->second));
    if (number != series.end()) {
        const auto text = ReadJsonText(number->second);
        if (!text.IsEmpty()) SetAttribute(node, L"number", text);
    }
    if (language != series.end()) {
        const auto text = ReadJsonText(language->second);
        const auto attribute = document->createNode(_variant_t(static_cast<long>(MSXML2::NODE_ATTRIBUTE)),
            L"xml:lang", L"http://www.w3.org/XML/1998/namespace");
        attribute->nodeValue = _variant_t(text.GetString());
        node->attributes->setNamedItem(attribute);
    }
    if (children != series.end())
        for (const auto& child : ReadJsonArray(children->second))
            node->appendChild(BuildSeries(document, ReadJsonObject(child), false));
    return node;
}

bool SameMetadataValue(const std::wstring& left, const std::wstring& right)
{
    using namespace FbeScripts;
    if (left == right) return true;
    if (left.front() != right.front()) return false;
    if (left.front() == L'"') return ReadJsonText(left) == ReadJsonText(right);
    if (left.front() == L'[') {
        const auto a = ReadJsonArray(left), b = ReadJsonArray(right);
        return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), SameMetadataValue);
    }
    if (left.front() == L'{') {
        const auto a = ReadJsonObject(left), b = ReadJsonObject(right);
        return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](const auto& x, const auto& y) {
            return x.first == y.first && SameMetadataValue(x.second, y.second);
        });
    }
    return false;
}

bool UpdateMetadata(const Doc& document, BSTR raw)
{
    using namespace FbeScripts;
    struct Field { LPCWSTR name, section, tag; };
    static constexpr Field fields[] = {
        {L"title", L"title-info", L"book-title"}, {L"language", L"title-info", L"lang"},
        {L"sourceLanguage", L"title-info", L"src-lang"}, {L"keywords", L"title-info", L"keywords"},
        {L"annotation", L"title-info", L"annotation"}, {L"isbn", L"publish-info", L"isbn"},
        {L"publisher", L"publish-info", L"publisher"}, {L"year", L"publish-info", L"year"},
        {L"documentVersion", L"document-info", L"version"}, {L"id", L"document-info", L"id"}
    };
    // A series level is represented by both an object and its children array.
    const auto update = ReadJsonObject(BatchJson(raw, 512, 16 * 1024 * 1024));
    const auto book = Node(document->documentElement);
    const auto description = book->selectSingleNode(L"fb:description");
    if (!description) CheckError(E_INVALIDARG);
    const auto previous = _bstr_t(description->xml);
    const auto current = ReadJsonObject(std::wstring(Metadata(book).GetString()));
    for (const auto& entry : update) {
        const auto& key = entry.first;
        const auto& value = entry.second;
        if ((key == L"annotation" && update.count(L"annotationXml")) || (key == L"series" && update.count(L"seriesTree")))
            continue;
        const auto before = current.find(key);
        if (before != current.end() && SameMetadataValue(value, before->second)) continue;
        const auto field = std::find_if(std::begin(fields), std::end(fields), [&](const Field& item) { return item.name == key; });
        std::vector<Node> nodes;
        if (key == L"annotationXml") {
            if (value != L"null") nodes.push_back(AnnotationFragment(document, ReadJsonText(value)));
            Fb2Operations::ReplaceBookMetadataField(document, L"title-info", L"annotation", nodes);
        } else if (field != std::end(fields)) {
            if (value != L"null") {
                const CString text = ReadJsonText(value);
                const Node node = Element(document, field->tag, key == L"annotation" ? CString() : text);
                if (key == L"annotation" && !text.IsEmpty()) {
                    CString lines(text);
                    lines.Replace(L"\r\n", L"\n");
                    lines.Replace(L"\r", L"\n");
                    int start = 0;
                    while (start <= lines.GetLength()) {
                        const int end = lines.Find(L'\n', start);
                        const CString line = end < 0 ? lines.Mid(start) : lines.Mid(start, end - start);
                        node->appendChild(Element(document, line.IsEmpty() ? L"empty-line" : L"p", line));
                        if (end < 0) break;
                        start = end + 1;
                    }
                }
                if (key != L"annotation" || !text.IsEmpty()) nodes.push_back(node);
            }
            Fb2Operations::ReplaceBookMetadataField(document, field->section, field->tag, nodes);
        } else if (key == L"genres") {
            for (const auto& item : ReadJsonArray(value)) {
                Node node;
                if (!item.empty() && item.front() == L'"') node = Element(document, L"genre", ReadJsonText(item));
                else {
                    const auto genre = ReadJsonObject(item);
                    const auto name = genre.find(L"name"), match = genre.find(L"match");
                    if (name == genre.end() || genre.size() != 1 + static_cast<size_t>(match != genre.end()))
                        CheckError(E_INVALIDARG);
                    node = Element(document, L"genre", ReadJsonText(name->second));
                    if (match != genre.end()) {
                        const auto weight = ReadJsonText(match->second);
                        if (!weight.IsEmpty()) SetAttribute(node, L"match", weight);
                    }
                }
                nodes.push_back(node);
            }
            Fb2Operations::ReplaceBookMetadataField(document, L"title-info", L"genre", nodes);
        } else if (key == L"authors") {
            static constexpr LPCWSTR order[] = {L"first-name", L"middle-name", L"last-name", L"nickname", L"home-page", L"email", L"id"};
            for (const auto& item : ReadJsonArray(value)) {
                const auto author = ReadJsonObject(item);
                const Node node = Element(document, L"author");
                size_t used = 0;
                for (const auto* tag : order) {
                    const auto supplied = author.find(tag);
                    if (supplied == author.end()) continue;
                    ++used;
                    if (!wcscmp(tag, L"home-page") || !wcscmp(tag, L"email")) {
                        for (const auto& part : ReadJsonArray(supplied->second))
                            node->appendChild(Element(document, tag, ReadJsonText(part)));
                    } else node->appendChild(Element(document, tag, ReadJsonText(supplied->second)));
                }
                if (used != author.size()) CheckError(E_INVALIDARG);
                nodes.push_back(node);
            }
            Fb2Operations::ReplaceBookMetadataField(document, L"title-info", L"author", nodes);
        } else if (key == L"series" || key == L"seriesTree") {
            std::vector<Node> publication;
            for (const auto& item : ReadJsonArray(value)) {
                const auto series = ReadJsonObject(item);
                const auto where = series.find(L"source");
                const CString source = where == series.end() ? CString(L"title-info") : ReadJsonText(where->second);
                if (source != L"title-info" && source != L"publish-info") CheckError(E_INVALIDARG);
                (source == L"title-info" ? nodes : publication).push_back(BuildSeries(document, series, true));
            }
            Fb2Operations::ReplaceBookMetadataField(document, L"title-info", L"sequence", nodes);
            Fb2Operations::ReplaceBookMetadataField(document, L"publish-info", L"sequence", publication);
        } else CheckError(E_INVALIDARG);
    }
    return previous != _bstr_t(description->xml);
}

CString UniqueId(const std::map<CString, std::vector<Node>>& index, const CString& prefix)
{
    const CString base = FbeBinary::NormalizeXmlId(prefix);
    if (!index.count(base)) return base;
    for (unsigned suffix = 2; suffix; ++suffix) {
        const CString candidate = base + L"_" + Number(suffix);
        if (!index.count(candidate)) return candidate;
    }
    CheckError(E_OUTOFMEMORY);
    return CString();
}

void RewriteIdLinks(const Doc& document, const CString& oldId, const CString& newId)
{
    const auto links = document->selectNodes(L"//@l:href");
    const CString from = L"#" + oldId;
    const CString to = L"#" + newId;
    for (long i = 0, count = links->length; i < count; ++i) {
        const Node target = links->item[i];
        if (Text(target) == from) target->nodeValue = _variant_t(to.GetString());
    }
}

void RenameId(const Doc& document, const std::map<CString, std::vector<Node>>& index, const CString& oldId, const CString& newId)
{
    if (!FbeBinary::IsValidXmlId(newId)) CheckError(E_INVALIDARG);
    const auto old = index.find(oldId);
    if (old == index.end()) CheckError(HRESULT_FROM_WIN32(ERROR_NOT_FOUND));
    if (old->second.size() != 1 || (oldId != newId && index.count(newId))) CheckError(E_INVALIDARG);
    if (oldId == newId) return;
    const Node node = old->second.front();
    if (Kind(node) == L"binary") CheckError(E_INVALIDARG);
    SetAttribute(node, L"id", newId);
    RewriteIdLinks(document, oldId, newId);
}

CString MergeAdjacentSections(const Doc& document, const CString& first, const CString& second)
{
    const auto ids = IdIndex(document);
    const auto from = ids.find(first), to = ids.find(second);
    if (from == ids.end() || to == ids.end() || from->second.size() != 1 || to->second.size() != 1)
        CheckError(E_INVALIDARG);
    const Node a = from->second.front(), b = to->second.front();
    if (a == b || Kind(a) != L"section" || Kind(b) != L"section" ||
        _bstr_t(a->namespaceURI) != _bstr_t(Ns) || _bstr_t(b->namespaceURI) != _bstr_t(Ns) ||
        a->parentNode != b->parentNode)
        CheckError(E_INVALIDARG);
    auto adjacent = a->nextSibling;
    while (adjacent && adjacent->nodeType == MSXML2::NODE_TEXT) {
        CString text = Text(adjacent);
        text.Trim();
        if (!text.IsEmpty()) break;
        adjacent = adjacent->nextSibling;
    }
    if (adjacent != b || b->attributes->length != 1 ||
        b->selectSingleNode(L"fb:title | fb:annotation | fb:epigraph"))
        CheckError(E_INVALIDARG);
    for (Node child = b->firstChild; child; child = b->firstChild) {
        b->removeChild(child);
        a->appendChild(child);
    }
    b->parentNode->removeChild(b);
    RewriteIdLinks(document, second, first);
    return first;
}

size_t DropEmptySections(const Doc& document, bool dryRun)
{
    const auto candidates = document->selectNodes(
        L"//fb:section[not(@*) and not(*) and not(comment()) and not(processing-instruction()) and normalize-space(.)='']");
    std::vector<Node> removable;
    for (long i = 0, count = candidates->length; i < count; ++i) {
        const Node node = candidates->item[i];
        // Retain the shape of the parent if all of its sections are empty.
        if (node->parentNode->selectSingleNode(L"fb:section[@* or * or comment() or processing-instruction() or normalize-space(.)!='']"))
            removable.push_back(node);
    }
    if (!dryRun) for (const auto& node : removable) node->parentNode->removeChild(node);
    return removable.size();
}
}
}
