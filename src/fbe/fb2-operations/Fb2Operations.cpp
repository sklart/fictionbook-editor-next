#include "stdafx.h"
#include "Fb2Operations.h"
#include "../Fb2QualityChecker.h"
#include "../RuntimeLocalization.h"
#include "../extras/SHA256.h"

#include <limits>
#include <map>
#include <set>
#include <shlwapi.h>
#include <string_view>
#include <wincrypt.h>

#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "crypt32.lib")

namespace Fb2Operations {
namespace {

using Doc = MSXML2::IXMLDOMDocument2Ptr;
using Node = MSXML2::IXMLDOMNodePtr;
constexpr wchar_t BookNamespace[] = L"http://www.gribuser.ru/xml/fictionbook/2.0";
constexpr wchar_t LinkNamespace[] = L"http://www.w3.org/1999/xlink";
constexpr wchar_t XmlNamespace[] = L"http://www.w3.org/XML/1998/namespace";
constexpr wchar_t NamespaceDeclaration[] = L"http://www.w3.org/2000/xmlns/";

void CheckCancelled(const Cancel& cancel)
{
    if (cancel && cancel())
        throw _com_error(HRESULT_FROM_WIN32(ERROR_CANCELLED));
}

template <typename... Args>
std::wstring EngineText(const wchar_t* suffix, const wchar_t* fallback, const Args&... arguments)
{
    const auto key = std::wstring(L"fbe.fb2_operations.engine_") + suffix;
    std::wstring text(FbeLoadRuntimeStringByKey(key.c_str(), fallback).GetString());
    size_t position = 0;
    for (const auto& argument : std::initializer_list<std::wstring_view>{arguments...}) {
        position = text.find(L"%s", position);
        if (position == std::wstring::npos) break;
        text.replace(position, 2, argument);
        position += argument.size();
    }
    return text;
}

std::wstring String(const _bstr_t& value)
{
    const auto text = static_cast<const wchar_t*>(value);
    return text ? std::wstring(text, value.length()) : std::wstring();
}

std::wstring Trim(std::wstring value)
{
    constexpr wchar_t space[] = L" \t\r\n";
    const auto start = value.find_first_not_of(space);
    if (start == std::wstring::npos) return {};
    value.erase(value.find_last_not_of(space) + 1);
    value.erase(0, start);
    return value;
}

std::wstring Text(const Node& node)
{
    return node ? String(node->text) : std::wstring();
}

bool Is(const Node& node, std::wstring_view name)
{
    return node && node->nodeType == MSXML2::NODE_ELEMENT &&
        String(node->baseName) == name && String(node->namespaceURI) == BookNamespace;
}

Node AttributeNode(const Node& node, const wchar_t* name, const wchar_t* space = L"")
{
    if (!node || node->nodeType != MSXML2::NODE_ELEMENT) return {};
    return *space ? node->attributes->getQualifiedItem(name, space) : node->attributes->getNamedItem(name);
}

std::wstring Attribute(const Node& node, const wchar_t* name, const wchar_t* space = L"")
{
    return Text(AttributeNode(node, name, space));
}

Node Child(const Node& node, std::wstring_view name)
{
    if (!node) return {};
    for (Node child = node->firstChild; child; child = child->nextSibling)
        if (Is(child, name)) return child;
    return {};
}

std::vector<Node> Children(const Node& node, std::wstring_view name)
{
    std::vector<Node> result;
    if (node)
        for (Node child = node->firstChild; child; child = child->nextSibling)
            if (Is(child, name)) result.push_back(child);
    return result;
}

std::wstring DisplayText(const Node& node)
{
    auto value = Trim(Text(node));
    for (auto& character : value)
        if (character == L'\n' || character == L'\r' || character == L'\t') character = L' ';
    return value;
}

Doc NewDocument()
{
    Doc document;
    const HRESULT result = document.CreateInstance(__uuidof(MSXML2::DOMDocument60));
    if (FAILED(result)) throw _com_error(result);
    document->async = VARIANT_FALSE;
    document->validateOnParse = VARIANT_FALSE;
    document->resolveExternals = VARIANT_FALSE;
    document->preserveWhiteSpace = VARIANT_TRUE;
    document->setProperty(L"ProhibitDTD", _variant_t(true));
    document->setProperty(L"UseInlineSchema", _variant_t(false));
    document->setProperty(L"SelectionLanguage", L"XPath");
    return document;
}

std::wstring ParseMessage(const MSXML2::IXMLDOMParseErrorPtr& error)
{
    if (!error) return {};
    return L" (" + std::to_wstring(error->Getline()) + L":" +
        std::to_wstring(error->Getlinepos()) + L") " + Trim(String(error->reason));
}

Node Element(const Doc& document, const wchar_t* name)
{
    return document->createNode(_variant_t(static_cast<long>(MSXML2::NODE_ELEMENT)), name, BookNamespace);
}

Node AppendElement(const Doc& document, const Node& parent, const wchar_t* name)
{
    return parent->appendChild(Element(document, name));
}

Node Import(const Doc& destination, const Node& source, bool deep = true)
{
    const MSXML2::IXMLDOMDocument3Ptr target(destination);
    return target->importNode(source, deep ? VARIANT_TRUE : VARIANT_FALSE);
}

Node AppendImport(const Doc& destination, const Node& parent, const Node& source)
{
    return parent->appendChild(Import(destination, source));
}

void SetAttribute(const Doc& document, const Node& node, const wchar_t* name,
    const std::wstring& value, const wchar_t* space = L"")
{
    Node attribute = document->createNode(_variant_t(static_cast<long>(MSXML2::NODE_ATTRIBUTE)), name, space);
    attribute->nodeValue = _variant_t(value.c_str());
    node->attributes->setNamedItem(attribute);
}

Node Insert(const Node& parent, const Node& node, const Node& next)
{
    if (!next) return parent->appendChild(node);
    return parent->insertBefore(node, _variant_t(static_cast<IDispatch*>(next.GetInterfacePtr())));
}

std::wstring NumberedTitle(const std::wstring& title, size_t index)
{
    return (title.empty() ? L"FB2" : title) + L" — " + std::to_wstring(index + 1);
}

void SetContent(const Doc& document, const Node& node, const std::wstring& value)
{
    // Retain attributes and XML comments when replacing simple content.
    for (Node child = node->firstChild; child;) {
        const Node following = child->nextSibling;
        if (child->nodeType == MSXML2::NODE_TEXT || child->nodeType == MSXML2::NODE_CDATA_SECTION)
            node->removeChild(child);
        child = following;
    }
    node->appendChild(document->createTextNode(value.c_str()));
}

struct Unit {
    Node root;
    size_t parent{};
    enum Kind { Shared, MainSection, AuxiliaryBody, AuxiliarySection, Binary } kind{Shared};
    size_t sectionIndex{};
    size_t firstSection{};
    std::vector<size_t> links;
};

struct Identity {
    const Node attribute;
    std::wstring id;
    size_t unit;
    bool section;
};

struct Link {
    Node attribute;
    std::wstring target;
    size_t unit;
    bool image, note;
};

struct Book {
    Doc document;
    Node root, description, titleInfo, main;
    std::vector<Node> bodies, styles;
    std::vector<Unit> units{{}};
    std::vector<size_t> parts;
    std::vector<Identity> ids;
    std::map<std::wstring, size_t> idIndex;
    std::vector<Link> links;
    BookInfo info;
    size_t sectionCount{};

    Book(const Doc& doc, const Cancel& cancel) : document(doc), root(doc->documentElement)
    {
        description = Child(root, L"description");
        titleInfo = Child(description, L"title-info");
        bodies = Children(root, L"body");
        styles = Children(root, L"stylesheet");
        if (!description || !titleInfo || bodies.empty())
            throw Error{EngineText(L"root_missing_fields", L"FB2 requires a description, title-info and main body.")};
        main = bodies.front();
        info.title = DisplayText(Child(titleInfo, L"book-title"));
        info.language = Trim(Text(Child(titleInfo, L"lang")));
        for (const auto& author : Children(titleInfo, L"author")) {
            std::wstring fullName;
            for (const auto* field : { L"first-name", L"middle-name", L"last-name" }) {
                auto value = DisplayText(Child(author, field));
                if (!value.empty()) fullName += (fullName.empty() ? L"" : L" ") + value;
            }
            if (fullName.empty()) fullName = DisplayText(Child(author, L"nickname"));
            if (!fullName.empty()) info.author += (info.author.empty() ? L"" : L", ") + fullName;
        }
        if (info.title.empty()) info.warnings.push_back(EngineText(L"missing_title", L"Missing book title."));
        if (info.author.empty()) info.warnings.push_back(EngineText(L"missing_author", L"Missing author name."));
        if (info.language.empty()) info.warnings.push_back(EngineText(L"missing_language", L"Missing book language."));

        const auto addUnit = [&](const Node& node, Unit::Kind kind, size_t parent, size_t part = 0) {
            const auto index = units.size();
            units.push_back({node, parent, kind, part, 0, {}});
            return index;
        };
        struct Entry { Node node; size_t unit, depth; bool parentIsBody; };
        std::vector<Entry> pending{{root, 0, 0, false}};
        size_t seenBodies = 0;
        while (!pending.empty()) {
            CheckCancelled(cancel);
            auto [node, unit, depth, parentIsBody] = std::move(pending.back());
            pending.pop_back();
            const bool body = depth == 1 && Is(node, L"body");
            const bool section = Is(node, L"section");
            if (body && seenBodies++ > 0) {
                unit = addUnit(node, Unit::AuxiliaryBody, 0);
            } else if (depth == 1 && Is(node, L"binary")) {
                unit = addUnit(node, Unit::Binary, 0);
                ++info.imageCount;
            } else if (parentIsBody && section) {
                if (unit == 0) {
                    const auto index = parts.size();
                    unit = addUnit(node, Unit::MainSection, 0, index);
                    parts.push_back(unit);
                    auto title = DisplayText(Child(node, L"title"));
                    info.sections.push_back(title.empty() ? NumberedTitle(info.title, index) : std::move(title));
                } else {
                    const auto parent = unit;
                    unit = addUnit(node, Unit::AuxiliarySection, parent);
                    if (!units[parent].firstSection) units[parent].firstSection = unit;
                    ++info.noteCount;
                }
            }
            if (section && units[unit].kind == Unit::MainSection) ++sectionCount;
            if (const auto attr = AttributeNode(node, L"id")) {
                auto id = Text(attr);
                if (id.empty()) throw Error{EngineText(L"empty_id", L"An element has an empty ID.")};
                if (!idIndex.emplace(id, ids.size()).second)
                    throw Error{EngineText(L"duplicate_id", L"Duplicate ID in one source: %s.", id)};
                ids.push_back({attr, std::move(id), unit, section});
            }
            const auto href = AttributeNode(node, L"href", LinkNamespace);
            const auto value = Text(href);
            const bool image = Is(node, L"image");
            const bool anchor = Is(node, L"a");
            const bool note = anchor && _wcsicmp(Attribute(node, L"type").c_str(), L"note") == 0;
            if (!value.empty() && value.front() == L'#') {
                units[unit].links.push_back(links.size());
                links.push_back({href, value.substr(1), unit, image, note});
            } else if (image || note) {
                throw Error{image ? EngineText(L"image_not_local", L"An image must reference a local binary.") : EngineText(L"note_not_local", L"A note must use a local link.")};
            }
            for (Node child = node->lastChild; child; child = child->previousSibling)
                if (child->nodeType == MSXML2::NODE_ELEMENT) pending.push_back({child, unit, depth + 1, body});
        }
        if (parts.empty()) throw Error{EngineText(L"no_top_section", L"The main body has no top-level section.")};
    }

    const Identity& Target(const Link& link) const
    {
        const auto id = idIndex.find(link.target);
        if (id == idIndex.end())
            throw Error{EngineText(L"unresolved_link", L"Unresolved internal link #%s.", link.target)};
        const auto& target = ids[id->second];
        if (link.image && units[target.unit].kind != Unit::Binary)
            throw Error{EngineText(L"not_binary", L"Image link #%s does not target a binary.", link.target)};
        const auto& unit = units[target.unit];
        if (link.note && (unit.kind != Unit::AuxiliarySection || !target.section ||
            !Fb2Quality::IsNoteBody(false, Attribute(units[unit.parent].root, L"name"))))
            throw Error{EngineText(L"not_aux_section", L"Note link #%s does not target an additional body section.", link.target)};
        return target;
    }
};

std::wstring SourceLabel(const Source& source)
{
    if (!source.xml.empty()) return EngineText(L"open_book", L"Open book");
    return source.path.substr(source.path.find_last_of(L"\\/") + 1);
}

Book ReadBook(const Source& source, const Cancel& cancel)
{
    CheckCancelled(cancel);
    try {
        return Book(Load(source), cancel);
    } catch (const Error& error) {
        throw Error{SourceLabel(source) + L": " + error.message};
    }
}

void EnsureMainBodyConvertible(const Book& source)
{
    // Body and section have different header order. Reject unexpected content
    // before moving named header elements into their sectionType order.
    int previous = 0;
    for (Node child = source.main->firstChild; child; child = child->nextSibling) {
        if (child->nodeType != MSXML2::NODE_ELEMENT) {
            if ((child->nodeType == MSXML2::NODE_TEXT || child->nodeType == MSXML2::NODE_CDATA_SECTION) &&
                !Trim(Text(child)).empty())
                throw Error{EngineText(L"outside_sections", L"Text outside the sections of %s.", source.info.title)};
            continue;
        }
        const int rank = Is(child, L"image") ? 1 : Is(child, L"title") ? 2 :
            Is(child, L"epigraph") ? 3 : Is(child, L"section") ? 4 : 0;
        if (!rank || rank < previous || (rank == previous && rank < 3))
            throw Error{EngineText(L"body_structure", L"Cannot preserve the main body structure of %s.", source.info.title)};
        previous = rank;
    }
    const auto attributes = source.main->attributes;
    for (long index = 0; index < attributes->length; ++index) {
        const Node attribute = attributes->item[index];
        const auto name = String(attribute->nodeName);
        const auto space = String(attribute->namespaceURI);
        if (name != L"name" && name != L"xml:lang" && space != NamespaceDeclaration && name != L"xmlns")
            throw Error{EngineText(L"body_attribute", L"Unsupported main body attribute %s in %s.", name, source.info.title)};
    }
}

void EnsureRootConvertible(const Book& source, const Cancel& cancel)
{
    int previous = 0;
    for (Node child = source.root->firstChild; child; child = child->nextSibling) {
        CheckCancelled(cancel);
        if (child->nodeType != MSXML2::NODE_ELEMENT) {
            if ((child->nodeType == MSXML2::NODE_TEXT || child->nodeType == MSXML2::NODE_CDATA_SECTION) &&
                !Trim(Text(child)).empty())
                throw Error{EngineText(L"outside_structure", L"Text outside the FB2 root structure.")};
            continue;
        }
        const int rank = Is(child, L"stylesheet") ? 1 : Is(child, L"description") ? 2 :
            Is(child, L"body") ? 3 : Is(child, L"binary") ? 4 : 0;
        if (!rank || rank < previous || (rank == 2 && previous == 2))
            throw Error{EngineText(L"root_structure", L"Cannot preserve the FB2 root structure.")};
        previous = rank;
    }
}

void RefreshMetadata(const Doc& document, const Node& description, bool split)
{
    const auto info = Child(description, L"document-info");
    const auto date = Child(info, L"date");
    const auto id = Child(info, L"id");
    const auto version = Child(info, L"version");
    if (!date || !id || !version)
        throw Error{EngineText(L"metadata_fields", L"The selected metadata requires document-info/date, id and version.")};
    GUID uuid{};
    const HRESULT result = ::CoCreateGuid(&uuid);
    if (FAILED(result)) throw _com_error(result);
    wchar_t identifier[39]{};
    if (!::StringFromGUID2(uuid, identifier, _countof(identifier)))
        throw Error{EngineText(L"uuid", L"Could not format the document UUID.")};
    std::wstring value(identifier + 1, 36);
    ::CharLowerBuffW(value.data(), static_cast<DWORD>(value.size()));
    SetContent(document, id, value);
    SetContent(document, version, L"1.0");

    SYSTEMTIME time{};
    ::GetLocalTime(&time);
    wchar_t dateText[16]{};
    swprintf_s(dateText, L"%04u-%02u-%02u", static_cast<unsigned>(time.wYear),
        static_cast<unsigned>(time.wMonth), static_cast<unsigned>(time.wDay));
    SetContent(document, date, dateText);
    SetAttribute(document, date, L"value", dateText);

    auto history = Child(info, L"history");
    if (!history) history = Insert(info, Element(document, L"history"), Child(info, L"publisher"));
    AppendElement(document, history, L"p")->text =
        split ? L"Created by splitting an FB2 book in FictionBook Editor Next."
              : L"Created by merging FB2 books in FictionBook Editor Next.";
}

std::wstring GenreKey(const Node& node)
{
    auto match = Attribute(node, L"match");
    return Trim(Text(node)) + L"\n" + (match.empty() ? L"100" : match);
}

std::vector<std::wstring> AuthorKey(const Node& author)
{
    std::vector<std::wstring> details;
    for (Node field = author->firstChild; field; field = field->nextSibling) {
        if (field->nodeType != MSXML2::NODE_ELEMENT) continue;
        details.push_back(String(field->baseName));
        details.push_back(Attribute(field, L"lang", XmlNamespace));
        details.push_back(Trim(Text(field)));
    }
    return details;
}

void MergeMetadataFields(const Doc& document, const Node& description,
    const std::vector<Book>& books, size_t metadataSource)
{
    const auto titleInfo = Child(description, L"title-info");
    auto genres = Children(titleInfo, L"genre");
    auto authors = Children(titleInfo, L"author");
    std::set<std::wstring> genreKeys;
    std::set<std::vector<std::wstring>> authorKeys;
    for (const auto& genre : genres) genreKeys.insert(GenreKey(genre));
    for (const auto& author : authors) authorKeys.insert(AuthorKey(author));
    const auto title = Child(titleInfo, L"book-title");
    if (!title) throw Error{EngineText(L"no_title_field", L"The selected metadata has no book-title element.")};
    Node firstAuthor = authors.empty() ? title : authors.front();

    std::set<std::wstring> keywordKeys;
    std::vector<std::wstring> keywords;
    const auto addKeywords = [&](const Node& info) {
        const auto text = Text(Child(info, L"keywords"));
        size_t start = 0;
        while (start < text.size()) {
            const auto end = text.find_first_of(L",;", start);
            auto value = Trim(text.substr(start, end == std::wstring::npos ? end : end - start));
            if (!value.empty() && keywordKeys.insert(value).second) keywords.push_back(std::move(value));
            if (end == std::wstring::npos) break;
            start = end + 1;
        }
    };
    addKeywords(titleInfo);
    const auto previousKeywordCount = keywords.size();
    for (size_t index = 0; index < books.size(); ++index) {
        if (index == metadataSource) continue;
        const auto& incoming = books[index].titleInfo;
        for (const auto& genre : Children(incoming, L"genre")) {
            if (genreKeys.insert(GenreKey(genre)).second)
                Insert(titleInfo, Import(document, genre), firstAuthor);
        }
        for (const auto& author : Children(incoming, L"author")) {
            if (authorKeys.insert(AuthorKey(author)).second)
                Insert(titleInfo, Import(document, author), title);
        }
        addKeywords(incoming);
    }
    if (keywords.size() > previousKeywordCount) {
        auto field = Child(titleInfo, L"keywords");
        if (!field) {
            auto next = Child(titleInfo, L"date");
            if (!next) next = Child(titleInfo, L"coverpage");
            if (!next) next = Child(titleInfo, L"lang");
            field = Insert(titleInfo, Element(document, L"keywords"), next);
        }
        std::wstring combined;
        for (const auto& keyword : keywords)
            combined += (combined.empty() ? L"" : L", ") + keyword;
        SetContent(document, field, combined);
    }
}

void AddSourceCovers(const Doc& document, const Node& content, const Book& source)
{
    Node covers;
    for (const auto* kind : { L"title-info", L"src-title-info" }) {
        const auto page = Child(Child(source.description, kind), L"coverpage");
        for (const auto& image : Children(page, L"image")) {
            if (!covers) covers = AppendElement(document, content, L"section");
            AppendImport(document, AppendElement(document, covers, L"p"), image);
        }
    }
}

void MergeBody(const Doc& document, const Node& body, const Book& source, size_t index,
    bool metadataSource, const Cancel& cancel)
{
    const auto wrapper = AppendElement(document, body, L"section");
    if (const auto language = AttributeNode(source.main, L"lang", XmlNamespace))
        SetAttribute(document, wrapper, L"xml:lang", Text(language), XmlNamespace);
    else if (!source.info.language.empty())
        SetAttribute(document, wrapper, L"xml:lang", source.info.language, XmlNamespace);
    AppendElement(document, AppendElement(document, wrapper, L"title"), L"p")->text =
        (source.info.title.empty() ? NumberedTitle(L"FB2", index) : source.info.title).c_str();
    const auto originalTitle = Child(source.main, L"title");
    const auto content = originalTitle ? AppendElement(document, wrapper, L"section") : wrapper;
    if (originalTitle) AppendImport(document, content, originalTitle);
    for (const auto& epigraph : Children(source.main, L"epigraph"))
        AppendImport(document, content, epigraph);
    if (const auto image = Child(source.main, L"image"))
        AppendImport(document, content, image);
    if (!metadataSource) AddSourceCovers(document, content, source);
    for (Node child = source.main->firstChild; child; child = child->nextSibling) {
        CheckCancelled(cancel);
        if (Is(child, L"section") || child->nodeType == MSXML2::NODE_COMMENT ||
            child->nodeType == MSXML2::NODE_PROCESSING_INSTRUCTION)
            AppendImport(document, content, child);
    }
}

void MergeStyles(const Doc& destination, const Node& root, const std::vector<Book>& books)
{
    using Definitions = std::map<std::wstring, std::set<std::wstring>>;
    Definitions merged;
    for (const auto& book : books) {
        Definitions incoming;
        for (const auto& style : book.styles)
            incoming[Attribute(style, L"type")].insert(Text(style));
        for (const auto& [type, definitions] : incoming) {
            const auto existing = merged.find(type);
            if (existing != merged.end() && existing->second != definitions)
                throw Error{EngineText(L"style_conflict", L"Conflicting stylesheet definitions (%s) in %s.", type, book.info.title)};
        }
        for (const auto& style : book.styles) {
            auto& known = merged[Attribute(style, L"type")];
            if (known.insert(Text(style)).second) AppendImport(destination, root, style);
        }
    }
}

std::wstring AuxiliaryBodyName(const Node& body)
{
    auto name = Attribute(body, L"name");
    if (_wcsicmp(name.c_str(), L"notes") == 0) return L"notes";
    if (_wcsicmp(name.c_str(), L"comments") == 0) return L"comments";
    return name;
}

void MergeAuxiliaryBody(const Doc& document, const Node& target, const Node& incoming,
    const std::wstring& name, const Cancel& cancel)
{
    const auto conflict = [&] {
        return Error{EngineText(L"aux_body_conflict",
            L"Conflicting attributes, title or image in additional body «%s».", name)};
    };
    // Only name and xml:lang are allowed by the XSD. Namespace declarations
    // belong to the imported nodes and do not determine body compatibility.
    for (const auto& body : {target, incoming}) {
        const auto attributes = body->attributes;
        for (long i = 0; i < attributes->length; ++i) {
            const Node attribute = attributes->item[i];
            const auto local = String(attribute->baseName);
            const auto ns = String(attribute->namespaceURI);
            if (!(ns.empty() && local == L"name") && !(ns == XmlNamespace && local == L"lang") &&
                ns != NamespaceDeclaration && String(attribute->nodeName) != L"xmlns")
                throw conflict();
        }
    }
    const auto language = Attribute(target, L"lang", XmlNamespace);
    if (language != Attribute(incoming, L"lang", XmlNamespace))
        throw conflict();

    for (const auto* singleton : {L"image", L"title"}) {
        const auto nodes = Children(incoming, singleton);
        if (nodes.empty()) continue;
        if (nodes.size() > 1) throw conflict();
        if (const auto existing = Child(target, singleton)) {
            if (String(existing->xml) != String(nodes.front()->xml)) throw conflict();
        } else {
            Node before = std::wstring_view(singleton) == L"image" ? Child(target, L"title") : Node{};
            if (!before) before = Child(target, L"epigraph");
            if (!before) before = Child(target, L"section");
            Insert(target, Import(document, nodes.front()), before);
        }
    }
    const auto firstSection = Child(target, L"section");
    for (Node child = incoming->firstChild; child; child = child->nextSibling) {
        CheckCancelled(cancel);
        if (Is(child, L"image") || Is(child, L"title")) continue;
        if (Is(child, L"epigraph")) {
            Insert(target, Import(document, child), firstSection);
        } else {
            AppendImport(document, target, child);
        }
    }
}

void CheckStylesheetReferences(const Book& book, const std::map<std::wstring, std::wstring>& renamed,
    const Cancel& cancel)
{
    if (renamed.empty()) return;
    const auto unsafe = [&](const std::wstring& id) {
        throw Error{EngineText(L"style_reference", L"Styles in %s may refer to the renamed ID #%s.",
            book.info.title, id)};
    };
    for (const auto& style : book.styles) {
        CheckCancelled(cancel);
        const auto text = Text(style);
        // Escapes can hide selector IDs and URL fragments. The operations
        // leave styles intact and reject a remap if its effect is uncertain.
        if (text.find(L'\\') != std::wstring::npos) unsafe(renamed.begin()->first);
        for (size_t marker = text.find(L'#'); marker != std::wstring::npos; marker = text.find(L'#', marker + 1)) {
            CheckCancelled(cancel);
            size_t end = marker + 1;
            for (; end < text.size(); ++end) {
                const wchar_t c = text[end];
                const bool nameCharacter = (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') ||
                    (c >= L'0' && c <= L'9') || c == L'-' || c == L'_' || c >= 128;
                if (nameCharacter) continue;
                if (c != L'.') break;
                auto prefix = text.substr(marker + 1, end - marker - 1);
                if (renamed.count(prefix)) unsafe(prefix);
            }
            const auto id = text.substr(marker + 1, end - marker - 1);
            if (renamed.count(id)) unsafe(id);
        }
    }
}

void AccountForBinaries(const Book& book, const std::map<std::wstring, std::wstring>& renamed, Result& result, const Cancel& cancel)
{
    std::set<size_t> referenced;
    for (const auto& link : book.links) {
        CheckCancelled(cancel);
        referenced.insert(book.Target(link).unit);
    }
    for (size_t unit = 1; unit < book.units.size(); ++unit) {
        CheckCancelled(cancel);
        if (book.units[unit].kind != Unit::Binary) continue;
        if (referenced.count(unit))
            ++result.imageCount;
        else
            book.root->removeChild(book.units[unit].root);
    }
    for (const auto& id : book.ids) {
        CheckCancelled(cancel);
        if (book.units[id.unit].kind == Unit::Binary && !referenced.count(id.unit)) continue;
        const auto previous = renamed.find(id.id);
        if (previous != renamed.end()) result.idChanges.emplace_back(previous->second, id.id);
    }
    result.renamedIds = result.idChanges.size();
}

}

MSXML2::IXMLDOMDocument2Ptr Load(const Source& source)
{
    auto document = NewDocument();
    VARIANT_BOOL loaded = VARIANT_FALSE;
    if (!source.xml.empty()) {
        if (source.xml.find(L'\0') != std::wstring::npos)
            throw Error{EngineText(L"null_character", L"The FB2 snapshot contains a null character.")};
        loaded = document->loadXML(source.xml.c_str());
    } else {
        CComPtr<IStream> input;
        const HRESULT open = ::SHCreateStreamOnFileEx(source.path.c_str(),
            STGM_READ | STGM_SHARE_DENY_WRITE, 0, FALSE, nullptr, &input);
        if (FAILED(open)) throw Error{EngineText(L"cannot_read", L"Cannot read the FB2 file (%s).", std::to_wstring(open))};
        loaded = document->load(_variant_t(static_cast<IUnknown*>(input)));
    }
    if (loaded != VARIANT_TRUE)
        throw Error{EngineText(L"invalid_xml", L"Invalid FB2 XML") + ParseMessage(document->parseError)};
    if (!Is(document->documentElement, L"FictionBook"))
        throw Error{EngineText(L"root_namespace", L"The root element must be FictionBook in the FB2 2.0 namespace.")};
    return document;
}

BookInfo Analyze(const Source& source, const Cancel& cancel)
{
    auto book = ReadBook(source, cancel);
    for (const auto& link : book.links) {
        CheckCancelled(cancel);
        try {
            book.Target(link);
        } catch (const Error& error) {
            book.info.warnings.push_back(error.message);
        }
    }
    if (!source.xml.empty()) {
        book.info.size = static_cast<uint64_t>(source.xml.size()) * sizeof(wchar_t);
    } else {
        WIN32_FILE_ATTRIBUTE_DATA data{};
        if (::GetFileAttributesExW(source.path.c_str(), GetFileExInfoStandard, &data))
            book.info.size = (static_cast<uint64_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
    }
    return std::move(book.info);
}

Result Merge(const std::vector<Source>& sources, size_t metadataSource, const Cancel& cancel,
    const std::wstring& titleOverride)
{
    if (sources.size() < 2 || metadataSource >= sources.size())
        throw Error{EngineText(L"merge_selection", L"Select at least two books and the main metadata source.")};
    std::vector<Book> books;
    books.reserve(sources.size());
    std::set<std::wstring> reserved, used;
    for (const auto& source : sources) {
        books.push_back(ReadBook(source, cancel));
        try {
            EnsureRootConvertible(books.back(), cancel);
            EnsureMainBodyConvertible(books.back());
        } catch (const Error& error) {
            throw Error{SourceLabel(source) + L": " + error.message};
        }
        for (const auto& id : books.back().ids) reserved.insert(id.id);
    }
    Result result;
    std::map<std::wstring, std::wstring> renamedIds;
    for (size_t index = 0; index < books.size(); ++index) {
        auto& book = books[index];
        std::map<std::wstring, std::wstring> renamed;
        for (const auto& id : book.ids) {
            CheckCancelled(cancel);
            if (used.insert(id.id).second) continue;
            auto renamedId = L"fb2_" + std::to_wstring(index + 1) + L"_" + id.id;
            for (size_t suffix = 2; reserved.count(renamedId) || used.count(renamedId); ++suffix)
                renamedId = L"fb2_" + std::to_wstring(index + 1) + L"_" + id.id + L"_" + std::to_wstring(suffix);
            used.insert(renamedId);
            renamed.emplace(id.id, renamedId);
            id.attribute->nodeValue = _variant_t(renamedId.c_str());
            renamedIds.emplace(std::move(renamedId), id.id);
        }
        CheckStylesheetReferences(book, renamed, cancel);
        for (const auto& link : book.links) {
            CheckCancelled(cancel);
            try {
                book.Target(link);
            } catch (const Error& error) {
                throw Error{SourceLabel(sources[index]) + L": " + error.message};
            }
            const auto replacement = renamed.find(link.target);
            if (replacement != renamed.end())
                link.attribute->nodeValue = _variant_t((L"#" + replacement->second).c_str());
        }
    }
    const auto document = NewDocument();
    const auto& primary = books[metadataSource];
    const auto root = document->appendChild(Import(document, primary.root, false));
    MergeStyles(document, root, books);
    const auto description = AppendImport(document, root, primary.description);
    MergeMetadataFields(document, description, books, metadataSource);
    if (const auto title = Trim(titleOverride); !title.empty())
        SetContent(document, Child(Child(description, L"title-info"), L"book-title"), title);
    RefreshMetadata(document, description, false);

    const auto body = AppendElement(document, root, L"body");
    for (size_t index = 0; index < books.size(); ++index) {
        CheckCancelled(cancel);
        const auto& book = books[index];
        MergeBody(document, body, book, index, index == metadataSource, cancel);
        result.sectionCount += book.sectionCount;
        result.noteCount += book.info.noteCount;
    }
    std::map<std::wstring, Node> auxiliaryBodies;
    for (const auto& book : books) {
        for (size_t index = 1; index < book.bodies.size(); ++index) {
            CheckCancelled(cancel);
            const auto& incoming = book.bodies[index];
            const auto name = AuxiliaryBodyName(incoming);
            if (!Fb2Quality::IsNoteBody(false, name)) {
                AppendImport(document, root, incoming);
                continue;
            }
            const auto existing = auxiliaryBodies.find(name);
            if (existing != auxiliaryBodies.end()) {
                MergeAuxiliaryBody(document, existing->second, incoming, name, cancel);
            } else {
                const auto added = AppendImport(document, root, incoming);
                if (Attribute(incoming, L"name") != name) SetAttribute(document, added, L"name", name);
                auxiliaryBodies.emplace(name, added);
            }
        }
    }
    for (const auto& book : books) {
        for (Node node = book.root->firstChild; node; node = node->nextSibling) {
            CheckCancelled(cancel);
            if (Is(node, L"binary") || node->nodeType == MSXML2::NODE_COMMENT ||
                node->nodeType == MSXML2::NODE_PROCESSING_INSTRUCTION)
                AppendImport(document, root, node);
        }
    }
    const Book output(document, cancel);
    AccountForBinaries(output, renamedIds, result, cancel);
    result.auxiliaryBodyCount = output.bodies.size() - 1;
    result.document = document;
    return result;
}

Result Split(const Source& source, size_t sectionIndex, const Cancel& cancel)
{
    auto book = ReadBook(source, cancel);
    if (sectionIndex >= book.parts.size()) throw Error{EngineText(L"section_removed", L"The selected section no longer exists.")};
    std::vector<bool> keep(book.units.size());
    std::vector<bool> hasKeptAuxiliarySection(book.units.size());
    std::set<size_t> emptyAuxiliaryBodies;
    std::vector<size_t> pending;
    const auto include = [&](size_t unit) {
        if (keep[unit]) return;
        keep[unit] = true;
        pending.push_back(unit);
        const auto& entry = book.units[unit];
        if (entry.kind == Unit::AuxiliaryBody && !hasKeptAuxiliarySection[unit])
            emptyAuxiliaryBodies.insert(unit);
        if (entry.kind == Unit::AuxiliarySection) {
            hasKeptAuxiliarySection[entry.parent] = true;
            emptyAuxiliaryBodies.erase(entry.parent);
        }
    };
    include(0);
    include(book.parts[sectionIndex]);
    Result result;
    while (!pending.empty()) {
        CheckCancelled(cancel);
        const auto sourceUnit = pending.back();
        pending.pop_back();
        for (const auto linkIndex : book.units[sourceUnit].links) {
            CheckCancelled(cancel);
            const auto& link = book.links[linkIndex];
            const auto target = book.Target(link).unit;
            const auto& unit = book.units[target];
            if (unit.kind == Unit::MainSection && unit.sectionIndex != sectionIndex)
                throw Error{EngineText(L"cross_link", L"“%s” links to “%s” via #%s.", book.info.sections[sectionIndex], book.info.sections[unit.sectionIndex], link.target)};
            include(target);
            include(unit.parent);
        }
        if (!pending.empty()) continue;
        // A link can target an ID in the header of an additional body. XSD
        // still requires a section under that body; retain one when needed.
        while (!emptyAuxiliaryBodies.empty()) {
            const auto body = *emptyAuxiliaryBodies.begin();
            const auto first = book.units[body].firstSection;
            if (!first) throw Error{EngineText(L"empty_aux_body", L"A linked additional body has no section.")};
            include(first);
        }
    }
    for (size_t index = book.units.size(); index > 1; --index) {
        CheckCancelled(cancel);
        const auto& unit = book.units[index - 1];
        if (!keep[index - 1]) {
            unit.root->parentNode->removeChild(unit.root);
        } else {
            if (unit.kind == Unit::AuxiliarySection) ++result.noteCount;
            if (unit.kind == Unit::Binary) ++result.imageCount;
        }
    }
    const auto title = Child(book.titleInfo, L"book-title");
    if (!title) throw Error{EngineText(L"no_title_field", L"The selected metadata has no book-title element.")};
    SetContent(book.document, title, book.info.sections[sectionIndex]);
    RefreshMetadata(book.document, book.description, true);
    const Book output(book.document, cancel);
    for (const auto& link : output.links) output.Target(link);
    result.document = book.document;
    result.sectionCount = output.sectionCount;
    result.auxiliaryBodyCount = output.bodies.size() - 1;
    return result;
}

void Validate(const MSXML2::IXMLDOMDocument2Ptr& document, const std::wstring& schemaPath,
    const Cancel& cancel)
{
    CheckCancelled(cancel);
    const Book output(document, cancel);
    for (const auto& link : output.links) {
        CheckCancelled(cancel);
        output.Target(link);
    }
    MSXML2::IXMLDOMSchemaCollection2Ptr schemas;
    const auto created = schemas.CreateInstance(__uuidof(MSXML2::XMLSchemaCache60));
    if (FAILED(created)) throw _com_error(created);
    try {
        schemas->add(BookNamespace, _variant_t(schemaPath.c_str()));
        document->schemas = _variant_t(static_cast<IDispatch*>(schemas.GetInterfacePtr()));
    } catch (const _com_error&) {
        throw Error{EngineText(L"load_schema", L"Cannot load the installed FB2 schema and its dependencies.")};
    }
    const auto schemaError = document->validate();
    if (!schemaError || schemaError->errorCode)
        throw Error{EngineText(L"invalid_schema", L"FB2 schema validation failed") + ParseMessage(schemaError)};
    CheckCancelled(cancel);
}

void ValidateSemantics(const MSXML2::IXMLDOMDocument2Ptr& document, const Cancel& cancel,
    std::vector<std::wstring>& warnings, const std::atomic_bool* cancelled)
{
    CheckCancelled(cancel);
    const auto report = Fb2Quality::Check(CString(static_cast<LPCWSTR>(_bstr_t(document->xml))), cancelled);
    CheckCancelled(cancel);
    if (report.cancelled) throw _com_error(HRESULT_FROM_WIN32(ERROR_CANCELLED));
    for (const auto& issue : report.issues) {
        if (issue.severity == Fb2Quality::Severity::Warning)
            warnings.emplace_back(issue.message.GetString());
        if (issue.severity != Fb2Quality::Severity::Error) continue;
        throw Error{std::wstring(issue.message.GetString())};
    }
}

std::array<BYTE, 32> BinarySha256(const std::wstring& base64)
{
    const auto length = base64.size();
    if (!length || length > (std::numeric_limits<DWORD>::max)())
        throw Error{EngineText(L"base64_length", L"Invalid base64 length.")};
    const DWORD flags = CRYPT_STRING_BASE64 | CRYPT_STRING_STRICT;
    DWORD bytes = 0;
    if (!::CryptStringToBinaryW(base64.c_str(), static_cast<DWORD>(length), flags, nullptr, &bytes, nullptr, nullptr) || !bytes)
        throw Error{EngineText(L"base64_decode", L"Cannot decode base64 data.")};
    if (bytes > INT_MAX) throw Error{EngineText(L"base64_too_large", L"The binary is too large to compare.")};
    std::vector<BYTE> binary(bytes);
    if (!::CryptStringToBinaryW(base64.c_str(), static_cast<DWORD>(length), flags, binary.data(), &bytes, nullptr, nullptr))
        throw Error{EngineText(L"base64_decode", L"Cannot decode base64 data.")};
    const BYTE empty = 0;
    const CString hash = FCCrypt::Get_SHA256(binary.empty() ? &empty : binary.data(), static_cast<int>(bytes));
    std::array<BYTE, 32> digest{};
    if (hash.GetLength() != static_cast<int>(digest.size() * 2))
        throw Error{EngineText(L"base64_hash", L"Cannot compute the binary SHA-256.")};
    for (size_t index = 0; index < digest.size(); ++index) {
        const wchar_t hex[]{hash[static_cast<int>(index * 2)], hash[static_cast<int>(index * 2 + 1)], L'\0'};
        digest[index] = static_cast<BYTE>(wcstoul(hex, nullptr, 16));
    }
    return digest;
}

}
