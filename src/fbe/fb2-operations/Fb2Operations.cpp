#include "stdafx.h"
#include "Fb2Operations.h"
#include "../Fb2QualityChecker.h"
#include "../RuntimeLocalization.h"
#include <bcrypt.h>
#include "../../common/fb2/Fb2BinaryInspector.h"
#include "../../common/fb2/Fb2CoverThumbnail.h"

#include <algorithm>
#include <cwctype>
#include <iterator>
#include <map>
#include <set>
#include <shlwapi.h>
#include <sstream>
#include <string_view>
#include <wincrypt.h>

#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "bcrypt.lib")

namespace Fb2Operations {
namespace {

using Doc = MSXML2::IXMLDOMDocument2Ptr;
using Node = MSXML2::IXMLDOMNodePtr;
constexpr wchar_t BookNamespace[] = L"http://www.gribuser.ru/xml/fictionbook/2.0";
constexpr wchar_t LinkNamespace[] = L"http://www.w3.org/1999/xlink";
constexpr wchar_t XmlNamespace[] = L"http://www.w3.org/XML/1998/namespace";
constexpr wchar_t NamespaceDeclaration[] = L"http://www.w3.org/2000/xmlns/";
constexpr wchar_t OutputDeclaration[] = L"version=\"1.0\" encoding=\"UTF-8\"";

void CheckCancelled(const Cancel& cancel)
{
    if (cancel && cancel())
        throw _com_error(HRESULT_FROM_WIN32(ERROR_CANCELLED));
}

void EnterPhase(OperationPhase phase, const OperationProgress& progress, const Cancel& cancel)
{
    CheckCancelled(cancel);
    if (progress) progress(phase);
    CheckCancelled(cancel);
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

Doc NewOutputDocument()
{
    const auto document = NewDocument();
    document->appendChild(document->createProcessingInstruction(L"xml", OutputDeclaration));
    return document;
}

bool IsXmlDeclaration(const Node& node)
{
    return node->nodeType == MSXML2::NODE_PROCESSING_INSTRUCTION && String(node->nodeName) == L"xml";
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
    // The MSXML 6.0 shipped with Windows 7 accepts only deep imports.
    // Clone the element shell in its owning document to retain all attributes
    // and namespace declarations without importing its children.
    const Node node = deep ? source : source->cloneNode(VARIANT_FALSE);
    return target->importNode(node, VARIANT_TRUE);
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
    if (Text(node) == value) return;
    Node lastText;
    bool seenText = false, seenCommentAfterText = false;
    for (Node child = node->firstChild; child; child = child->nextSibling) {
        if (child->nodeType == MSXML2::NODE_COMMENT && seenText)
            seenCommentAfterText = true;
        if (child->nodeType != MSXML2::NODE_TEXT && child->nodeType != MSXML2::NODE_CDATA_SECTION)
            continue;
        if (seenCommentAfterText)
            throw Error{EngineText(L"comment_inside_value",
                L"Cannot replace the value of %s without moving an XML comment.", String(node->nodeName))};
        seenText = true;
        lastText = child;
    }
    const Node next = lastText ? lastText->GetnextSibling() : Node{};
    for (Node child = node->firstChild; child;) {
        const Node following = child->nextSibling;
        if (child->nodeType == MSXML2::NODE_TEXT || child->nodeType == MSXML2::NODE_CDATA_SECTION)
            node->removeChild(child);
        child = following;
    }
    Insert(node, Node(document->createTextNode(value.c_str())), next);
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
    Node element;
    std::wstring id;
    size_t unit;
    bool section;
    size_t outline;
};

struct Link {
    Node attribute;
    Node element;
    std::wstring target;
    size_t unit;
    bool image, note;
    size_t outline;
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
    std::vector<Node> outlineNodes;
    std::vector<size_t> outlineUnits;
    BookInfo info;
    size_t sectionCount{};

    Book(const Doc& doc, const Cancel& cancel, bool collectOutline = false) : document(doc), root(doc->documentElement)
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
        info.hasCover = Child(Child(titleInfo, L"coverpage"), L"image") != nullptr;
        const auto series = Child(titleInfo, L"sequence");
        info.series = Trim(Attribute(series, L"name"));
        info.seriesNumber = Trim(Attribute(series, L"number"));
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
        struct Entry { Node node; size_t unit, depth, outline; bool parentIsBody; };
        std::vector<Entry> pending{{root, 0, 0, NoSection, false}};
        size_t seenBodies = 0;
        while (!pending.empty()) {
            CheckCancelled(cancel);
            auto [node, unit, depth, outline, parentIsBody] = std::move(pending.back());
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
            if (section && units[unit].kind == Unit::MainSection) {
                ++sectionCount;
                if (collectOutline) {
                    SectionInfo infoEntry;
                    infoEntry.parent = outline;
                    if (outline != NoSection) infoEntry.depth = info.outline[outline].depth + 1;
                    infoEntry.title = parentIsBody ? info.sections[units[unit].sectionIndex] : DisplayText(Child(node, L"title"));
                    infoEntry.id = Attribute(node, L"id");
                    outline = info.outline.size();
                    if (infoEntry.title.empty())
                        infoEntry.title = NumberedTitle(info.title, outline);
                    info.outline.push_back(std::move(infoEntry));
                    outlineNodes.push_back(node);
                    outlineUnits.push_back(unit);
                }
            }
            if (const auto attr = AttributeNode(node, L"id")) {
                auto id = Text(attr);
                if (id.empty()) throw Error{EngineText(L"empty_id", L"An element has an empty ID.")};
                if (!idIndex.emplace(id, ids.size()).second)
                    throw Error{EngineText(L"duplicate_id", L"Duplicate ID in one source: %s.", id)};
                ids.push_back({attr, node, std::move(id), unit, section, outline});
            }
            const auto href = AttributeNode(node, L"href", LinkNamespace);
            const auto value = Text(href);
            const bool image = Is(node, L"image");
            const bool anchor = Is(node, L"a");
            const bool note = anchor && _wcsicmp(Attribute(node, L"type").c_str(), L"note") == 0;
            if (!value.empty() && value.front() == L'#') {
                units[unit].links.push_back(links.size());
                links.push_back({href, node, value.substr(1), unit, image, note, outline});
            } else if (image || note) {
                throw Error{image ? EngineText(L"image_not_local", L"An image must reference a local binary.") : EngineText(L"note_not_local", L"A note must use a local link.")};
            }
            for (Node child = node->lastChild; child; child = child->previousSibling)
                if (child->nodeType == MSXML2::NODE_ELEMENT) pending.push_back({child, unit, depth + 1, outline, body});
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

struct NoteLabelEdit {
    Node text;
    std::wstring value;
};

NoteLabelEdit PlanNoteLabel(const Node& container, size_t number, const std::wstring& target)
{
    const auto unsupported = [&]() {
        return Error{EngineText(L"note_number_unsupported",
            L"Cannot renumber note #%s because its marker or title is not a safely editable number.", target), target};
    };
    std::wstring text;
    std::vector<std::pair<Node, size_t>> pieces;
    std::vector<Node> pending{container};
    while (!pending.empty()) {
        const Node node = pending.back();
        pending.pop_back();
        if (Is(node, L"image")) throw unsupported();
        if (node->nodeType == MSXML2::NODE_TEXT || node->nodeType == MSXML2::NODE_CDATA_SECTION) {
            pieces.emplace_back(node, text.size());
            text += String(_bstr_t(node->nodeValue));
        }
        for (Node child = node->lastChild; child; child = child->previousSibling) pending.push_back(child);
    }
    constexpr wchar_t space[] = L" \r\n\t\u00a0";
    size_t first = text.find_first_not_of(space);
    if (first == std::wstring::npos) throw unsupported();
    size_t last = text.find_last_not_of(space) + 1;
    const auto left = text[first], right = text[last - 1];
    if ((left == L'[' && right == L']') || (left == L'(' && right == L')') ||
        (left == L'{' && right == L'}')) {
        ++first;
        --last;
    } else if (right == L'.') --last;
    while (first < last && wcschr(space, text[first])) ++first;
    while (first < last && wcschr(space, text[last - 1])) --last;
    if (first >= last || !std::all_of(text.begin() + first, text.begin() + last,
        [](wchar_t ch) { return ch >= L'0' && ch <= L'9'; })) throw unsupported();
    for (const auto& [node, offset] : pieces) {
        auto value = String(_bstr_t(node->nodeValue));
        if (offset > first || last > offset + value.size()) continue;
        value.replace(first - offset, last - first, std::to_wstring(number));
        return {node, std::move(value)};
    }
    throw unsupported();
}

NoteNumbering NumberMergedNotes(const Book& output, const Cancel& cancel, const std::wstring& bodyName = {})
{
    NoteNumbering stats;
    std::map<std::wstring, size_t> numbers;
    std::set<std::wstring> original;
    std::vector<size_t> readingOrder;
    std::vector<bool> visited(output.links.size());
    std::vector<bool> scannedUnits(output.units.size());
    std::vector<NoteLabelEdit> edits;
    const auto selected = [&](const Unit& unit) {
        return unit.kind == Unit::AuxiliarySection &&
            (bodyName.empty() ? Fb2Quality::IsNoteBody(false, Attribute(output.units[unit.parent].root, L"name"))
                              : Attribute(output.units[unit.parent].root, L"name") == bodyName);
    };
    for (const auto& id : output.ids) {
        const auto& unit = output.units[id.unit];
        if (id.section && selected(unit))
            original.insert(id.id);
    }
    const auto visit = [&](size_t index) {
        CheckCancelled(cancel);
        const auto& link = output.links[index];
        if (visited[index] || !link.note) return;
        visited[index] = true;
        const auto& target = output.Target(link);
        if (!bodyName.empty() && !selected(output.units[target.unit])) return;
        const auto [position, added] = numbers.try_emplace(link.target, numbers.size() + 1);
        ++stats.references;
        if (added) {
            readingOrder.push_back(target.unit);
            if (const auto title = Child(target.element, L"title"))
                edits.push_back(PlanNoteLabel(title, position->second, link.target));
        } else ++stats.repeated;
        edits.push_back(PlanNoteLabel(link.element, position->second, link.target));
    };
    for (size_t index = 0; index < output.links.size(); ++index) {
        const auto& link = output.links[index];
        if (!link.note) continue;
        if (output.units[link.unit].kind == Unit::MainSection) visit(index);
        else if (link.unit == 0) {
            for (Node parent = link.element->parentNode; parent; parent = parent->parentNode)
                if (parent == output.main) { visit(index); break; }
        }
    }
    for (size_t index = 0; index < readingOrder.size(); ++index) {
        const auto unit = readingOrder[index];
        if (scannedUnits[unit]) continue;
        scannedUnits[unit] = true;
        for (const auto link : output.units[unit].links) visit(link);
    }
    for (size_t index = 0; index < output.links.size(); ++index) visit(index);
    stats.original = original.size();
    stats.numbered = numbers.size();
    stats.unreferenced = stats.original - stats.numbered;
    // Targets retain the unique IDs assigned by the merge engine, including any
    // ID used by an ordinary (untyped) link. Only the numeric labels change.
    for (const auto& edit : edits) {
        CheckCancelled(cancel);
        edit.text->nodeValue = _variant_t(edit.value.c_str());
    }
    return stats;
}

std::wstring SourceLabel(const Source& source)
{
    if (!source.xml.empty()) return EngineText(L"open_book", L"Open book");
    auto label = source.path.substr(source.path.find_last_of(L"\\/") + 1);
    if (source.archiveEntry) label += L" [" + std::wstring(source.archiveEntry->path.GetString()) + L"]";
    return label;
}

Book ReadBook(const Source& source, const Cancel& cancel, bool collectOutline = false)
{
    CheckCancelled(cancel);
    try {
        return Book(Load(source, cancel), cancel, collectOutline);
    } catch (const Error& error) {
        throw Error{SourceLabel(source) + L": " + error.message};
    }
}

bool CanUnlink(const Link& link);

MergeLinkIssue DescribeMergeLinkIssue(const Book& book, size_t index, MergeLinkProblem problem, std::wstring message)
{
    const auto& link = book.links[index];
    auto section = link.outline == NoSection ? std::wstring{} : book.info.outline[link.outline].title;
    if (section.empty()) {
        for (auto node = link.element->parentNode; node; node = node->parentNode) {
            if (!Is(node, L"section")) continue;
            section = DisplayText(Child(node, L"title"));
            if (section.empty()) section = Attribute(node, L"id");
            break;
        }
    }
    auto excerpt = DisplayText(link.element);
    if (excerpt.empty() && Is(link.element->parentNode, L"p"))
        excerpt = DisplayText(link.element->parentNode);
    if (excerpt.size() > 160) {
        size_t length = 160;
        if (excerpt[length - 1] >= 0xD800 && excerpt[length - 1] <= 0xDBFF) --length;
        excerpt.resize(length);
        excerpt += L"…";
    }
    const auto kind = link.image ? InternalLinkKind::Image : link.note ? InternalLinkKind::Note :
        Is(link.element, L"a") ? InternalLinkKind::Text : InternalLinkKind::Other;
    return {index, link.outline, link.target, std::move(section), std::move(excerpt), std::move(message),
        String(link.element->xml), kind, problem, CanUnlink(link)};
}

std::vector<MergeLinkIssue> ReviewMergeLinks(Book& book, const MergeBookSelection& selection, const Cancel& cancel)
{
    const auto invalid = [] {
        return Error{EngineText(L"merge_link_repair_stale",
            L"The link to repair changed or is no longer in the selected sections. Review the links again.")};
    };
    std::vector<bool> keep(book.info.outline.size());
    for (const auto section : selection.sections) {
        if (section >= keep.size()) throw invalid();
        keep[section] = true;
    }
    const auto retained = [&](size_t section) { return section == NoSection || keep[section]; };
    std::map<size_t, const MergeLinkRepair*> repairs;
    for (const auto& repair : selection.linkRepairs)
        if (!repairs.emplace(repair.index, &repair).second) throw invalid();
    std::vector<MergeLinkIssue> issues;
    for (size_t index = 0; index < book.links.size(); ++index) {
        CheckCancelled(cancel);
        const auto& link = book.links[index];
        if (!retained(link.outline)) continue;
        std::wstring message;
        auto problem = MergeLinkProblem::InvalidSource;
        try {
            if (!retained(book.Target(link).outline)) {
                problem = MergeLinkProblem::ExcludedTarget;
                message = EngineText(L"excluded_section_link",
                    L"A retained link in %s points to an excluded section via #%s.", book.info.title, link.target);
            }
        } catch (const Error& error) {
            message = error.message;
        }
        const auto approved = repairs.find(index);
        if (approved == repairs.end()) {
            if (!message.empty()) issues.push_back(DescribeMergeLinkIssue(book, index, problem, std::move(message)));
            continue;
        }
        const auto& repair = *approved->second;
        if (message.empty() || repair.originalXml != String(link.element->xml)) throw invalid();
        if (repair.target) {
            Link replacement = link;
            replacement.target = *repair.target;
            // Target applies the existing image and note constraints.
            if (!retained(book.Target(replacement).outline))
                throw Error{EngineText(L"merge_link_repair_excluded", L"The new ID belongs to an excluded section.")};
            link.attribute->nodeValue = _variant_t((L"#" + replacement.target).c_str());
        } else {
            if (!CanUnlink(link))
                throw Error{EngineText(L"merge_link_repair_unlink", L"This link cannot safely be converted to text.")};
            const Node parent = link.element->parentNode;
            while (const Node child = link.element->firstChild) {
                CheckCancelled(cancel);
                Insert(parent, child, link.element);
            }
            parent->removeChild(link.element);
        }
        repairs.erase(approved);
    }
    if (!repairs.empty()) throw invalid();
    return issues;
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

bool CanResetSplitHistory(const Node& history)
{
    // A body link may target an ID in the history. Keep that provenance intact.
    return history && !history->selectSingleNode(L".//*[@id]");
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
    if (split && CanResetSplitHistory(history)) {
        for (Node child = history->firstChild; child;) {
            const Node next = child->nextSibling;
            if (child->nodeType == MSXML2::NODE_ELEMENT) history->removeChild(child);
            child = next;
        }
    }
    AppendElement(document, history, L"p")->text =
        split ? L"Created by splitting an FB2 book in FictionBook Editor Next."
              : L"Created by merging FB2 books in FictionBook Editor Next.";
}

void AppendMetadataKey(const Node& node, std::vector<std::wstring>& key)
{
    if (node->nodeType != MSXML2::NODE_ELEMENT) {
        const auto value = String(_bstr_t(node->nodeValue));
        if (node->nodeType == MSXML2::NODE_TEXT && Trim(value).empty()) return;
        key.push_back(L"#" + std::to_wstring(node->nodeType));
        key.push_back(value);
        return;
    }
    key.push_back(L"<");
    key.push_back(String(node->namespaceURI));
    key.push_back(String(node->baseName));
    std::map<std::pair<std::wstring, std::wstring>, std::wstring> attributes;
    for (long index = 0; index < node->attributes->length; ++index) {
        const Node attribute = node->attributes->item[index];
        auto space = String(attribute->namespaceURI);
        if (space == NamespaceDeclaration || String(attribute->nodeName) == L"xmlns") continue;
        attributes.emplace(std::make_pair(std::move(space), String(attribute->baseName)), Text(attribute));
    }
    for (const auto& [name, value] : attributes) {
        key.push_back(L"@");
        key.push_back(name.first);
        key.push_back(name.second);
        key.push_back(value);
    }
    for (Node child = node->firstChild; child; child = child->nextSibling) AppendMetadataKey(child, key);
    key.push_back(L">");
}

std::vector<std::wstring> MetadataKey(const Node& node)
{
    std::vector<std::wstring> details;
    AppendMetadataKey(node, details);
    return details;
}

struct MetadataSource {
    Node description, titleInfo;
    std::wstring title, author;
    long surroundingComments{};
    long transferredCoverComments{};
};

constexpr wchar_t SourceRecordType[] = L"FBE Next source book (v1)";

bool ContainsLocalPath(const std::wstring& value)
{
    for (size_t i = 0; i < value.size(); ++i) {
        const auto ch = value[i];
        if (ch == L'\\' && i + 1 < value.size() && value[i + 1] == L'\\') return true;
        if ((ch == L'f' || ch == L'F') && _wcsnicmp(value.c_str() + i, L"file:", 5) == 0) return true;
        if (i + 2 < value.size() && (i == 0 || !std::iswalnum(value[i - 1])) &&
            ((ch >= L'a' && ch <= L'z') || (ch >= L'A' && ch <= L'Z')) &&
            value[i + 1] == L':' && (value[i + 2] == L'\\' || value[i + 2] == L'/')) return true;
        if ((ch == L'/' || ch == L'\\') && (i == 0 || wcschr(L" \t\r\n=\"'([{", value[i - 1]) ||
            (ch == L'\\' && value[i - 1] == L':')) &&
            i + 1 < value.size() && !wcschr(L" \t\r\n", value[i + 1])) return true;
    }
    return false;
}

void AddBibliographicValue(std::wstring& record, const std::wstring& key, const std::wstring& value,
    std::set<std::wstring>& omitted)
{
    if (value.empty()) return;
    if (ContainsLocalPath(value)) {
        omitted.insert(key);
        return;
    }
    record += key + L": ";
    for (const auto ch : value) {
        if (ch == L'\\') record += L"\\\\";
        else if (ch == L'\r') record += L"\\r";
        else if (ch == L'\n') record += L"\\n";
        else record += ch;
    }
    record += L'\n';
}

void AppendBibliographicField(std::wstring& record, const Node& field, const std::wstring& path,
    std::set<std::wstring>& omitted)
{
    if (Is(field, L"coverpage")) {
        omitted.insert(path);
        return;
    }
    for (const auto name : {L"name", L"number", L"value", L"match"})
        AddBibliographicValue(record, path + L"/@" + name, Attribute(field, name), omitted);
    AddBibliographicValue(record, path + L"/@xml:lang", Attribute(field, L"lang", XmlNamespace), omitted);
    if (Is(field, L"annotation") || Is(field, L"history")) {
        AddBibliographicValue(record, path, Text(field), omitted);
        if (field->selectSingleNode(L"./*")) omitted.insert(path);
        return;
    }
    std::map<std::wstring, size_t> children;
    for (Node node = field->firstChild; node; node = node->nextSibling) {
        if (node->nodeType != MSXML2::NODE_ELEMENT) continue;
        const auto name = String(node->baseName);
        AppendBibliographicField(record, node, path + L"/" + name + L"[" + std::to_wstring(++children[name]) + L"]", omitted);
    }
    if (children.empty()) AddBibliographicValue(record, path, Text(field), omitted);
}

std::pair<std::wstring, std::wstring> SourceBibliography(const Node& description, bool detailed,
    std::set<std::wstring>& omitted)
{
    std::pair<std::wstring, std::wstring> record;
    for (const auto groupName : {L"title-info", L"src-title-info", L"publish-info", L"document-info"}) {
        const auto group = Child(description, groupName);
        if (!group) continue;
        std::map<std::wstring, size_t> occurrences;
        for (Node field = group->firstChild; field; field = field->nextSibling) {
            if (field->nodeType != MSXML2::NODE_ELEMENT) continue;
            const auto tag = String(field->baseName);
            const bool brief = Is(group, L"title-info")
                ? (tag == L"book-title" || tag == L"author" || tag == L"translator" || tag == L"sequence" ||
                    tag == L"date")
                : Is(group, L"src-title-info") ? (tag == L"author" || tag == L"translator" || tag == L"sequence")
                : (Is(group, L"publish-info") && (tag == L"year" || tag == L"sequence")) ||
                    (Is(group, L"document-info") && tag == L"id");
            if (!brief && !detailed) continue;
            const auto path = std::wstring(groupName) + L"/" + tag + L"[" + std::to_wstring(++occurrences[tag]) + L"]";
            if (Is(group, L"document-info") && (tag == L"program-used" || tag == L"history")) {
                omitted.insert(path);
                continue;
            }
            AppendBibliographicField(brief ? record.first : record.second, field, path, omitted);
        }
    }
    return record;
}

struct SourceBibliographies {
    SourceMetadataSummary summary;
    std::map<std::wstring, std::wstring> works;
    std::vector<std::wstring> order;
};

std::wstring ReadSourceBibliography(const Node& field, bool& omitted)
{
    std::wstring value = Text(field);
    value.erase(std::remove(value.begin(), value.end(), L'\r'), value.end());
    std::wstring safe;
    bool separator = false;
    std::wistringstream lines(value);
    for (std::wstring line; std::getline(lines, line);) {
        if (line.empty()) {
            separator = !safe.empty();
            continue;
        }
        const auto delimiter = line.find(L": ");
        const auto encoded = delimiter == std::wstring::npos ? line : line.substr(delimiter + 2);
        std::wstring decoded;
        for (size_t i = 0; i < encoded.size(); ++i) {
            const auto ch = encoded[i];
            if (ch == L'\\' && i + 1 < encoded.size()) {
                switch (encoded[i + 1]) {
                case L'\\': decoded += L'\\'; ++i; continue;
                case L'r': decoded += L'\r'; ++i; continue;
                case L'n': decoded += L'\n'; ++i; continue;
                }
            }
            decoded += ch;
        }
        if (ContainsLocalPath(decoded)) {
            omitted = true;
            continue;
        }
        if (separator) safe += L'\n';
        separator = false;
        safe += line + L'\n';
    }
    return safe;
}

using SourcePeople = std::set<std::vector<std::wstring>>;

void CollectSourcePeople(const std::wstring& record, SourcePeople& authors, SourcePeople& translators)
{
    std::map<std::wstring, std::vector<std::wstring>> people;
    std::wistringstream lines(record);
    for (std::wstring line; std::getline(lines, line);) {
        const auto group = line.find(L'/');
        const auto delimiter = line.find(L": ");
        if (group == std::wstring::npos || delimiter == std::wstring::npos || group >= delimiter) continue;
        const auto name = line.substr(0, group);
        if (name != L"title-info" && name != L"src-title-info") continue;
        const auto position = line.find(L'[', group + 1);
        if (position == std::wstring::npos || position >= delimiter) continue;
        const auto role = line.substr(group + 1, position - group - 1);
        if (role != L"author" && role != L"translator") continue;
        const auto close = line.find(L']', position + 1);
        if (close == std::wstring::npos || close >= delimiter) continue;
        people[line.substr(0, close + 1)].push_back(line.substr(close + 1));
    }
    for (auto& [person, fields] : people) {
        std::sort(fields.begin(), fields.end());
        auto& role = person.find(L"/author[") == std::wstring::npos ? translators : authors;
        role.insert(std::move(fields));
    }
}

SourceBibliographies CollectSourceBibliographies(const std::vector<MetadataSource>& books, SourceMetadataMode mode)
{
    SourceBibliographies result;
    result.summary.mode = mode;
    const bool detailed = mode == SourceMetadataMode::Detailed;
    const auto add = [&](std::wstring key, std::wstring extra) {
        if (key.empty()) return;
        const auto [position, inserted] = result.works.try_emplace(key, extra);
        if (inserted) result.order.push_back(std::move(key));
        else if (position->second.empty()) position->second = std::move(extra);
        else if (!extra.empty() && position->second != extra) {
            // Same bibliographic identity with differing records. Keep both versions.
            const auto full = key + L"\n" + extra;
            if (result.works.try_emplace(full, L"").second) result.order.push_back(std::move(full));
        }
    };
    for (const auto& book : books) {
        bool inherited = false;
        for (const auto& field : Children(book.description, L"custom-info")) {
            if (Attribute(field, L"info-type") != SourceRecordType) continue;
            bool omitted = false;
            auto value = ReadSourceBibliography(field, omitted);
            if (omitted) {
                result.summary.warnings.push_back(EngineText(L"source_metadata_omissions",
                    L"Some source metadata was omitted or kept as plain text (%s).", book.title));
            }
            if (value.empty()) continue;
            inherited = true;
            const auto boundary = value.find(L"\n\n");
            auto extra = boundary == std::wstring::npos ? std::wstring{} : value.substr(boundary + 2);
            if (boundary != std::wstring::npos) value.resize(boundary + 1);
            if (value.back() != L'\n') value += L'\n';
            if (!extra.empty() && extra.back() != L'\n') extra += L'\n';
            if (detailed && extra.empty())
                result.summary.warnings.push_back(EngineText(L"source_metadata_existing_brief",
                    L"Only brief source information is available from the earlier merge (%s).", book.title));
            add(std::move(value), std::move(extra));
        }
        if (inherited) continue;
        std::set<std::wstring> omitted;
        auto [key, extra] = SourceBibliography(book.description, detailed, omitted);
        if (mode != SourceMetadataMode::None && !omitted.empty()) {
            std::wstring fields;
            for (const auto& field : omitted) fields += (fields.empty() ? L"" : L", ") + field;
            result.summary.warnings.push_back(EngineText(L"source_metadata_omissions",
                L"Some source metadata was omitted or kept as plain text (%s).", book.title + L": " + fields));
        }
        add(std::move(key), std::move(extra));
    }
    SourcePeople authors, translators;
    for (const auto& key : result.order) {
        const auto& extra = result.works.at(key);
        CollectSourcePeople(extra.empty() ? key : key + L"\n" + extra, authors, translators);
    }
    result.summary.books = result.order.size();
    result.summary.authors = authors.size();
    result.summary.translators = translators.size();
    return result;
}

void AddSourceBibliographies(const Doc& document, const Node& description,
    const std::vector<MetadataSource>& books, SourceMetadataMode mode, Result& result)
{
    auto records = CollectSourceBibliographies(books, mode);
    result.sourceMetadata = std::move(records.summary);
    for (const auto& field : Children(description, L"custom-info")) {
        if (Attribute(field, L"info-type") != SourceRecordType) continue;
        if (mode == SourceMetadataMode::None) {
            bool omitted = false;
            const auto safe = ReadSourceBibliography(field, omitted);
            if (!omitted) continue;
            if (!safe.empty()) {
                SetContent(document, field, safe);
                continue;
            }
        }
        description->removeChild(field);
    }
    result.warnings.insert(result.warnings.end(), result.sourceMetadata->warnings.begin(), result.sourceMetadata->warnings.end());
    if (mode == SourceMetadataMode::None) return;
    const auto before = Child(description, L"output");
    for (const auto& key : records.order) {
        const auto field = Insert(description, Element(document, L"custom-info"), before);
        SetAttribute(document, field, L"info-type", SourceRecordType);
        const auto& extra = records.works.at(key);
        SetContent(document, field, extra.empty() ? key : key + L"\n" + extra);
    }
}

void MergeMetadataFields(const Doc& document, const Node& description,
    const std::vector<MetadataSource>& books, size_t metadataSource, AnnotationMode annotation, Result* result)
{
    const auto titleInfo = Child(description, L"title-info");
    std::set<std::vector<std::wstring>> genreKeys, authorKeys;
    const auto initialize = [&](std::wstring_view tag, auto& known) {
        for (const auto& field : Children(titleInfo, tag)) {
            if (known.insert(MetadataKey(field)).second) continue;
            if (!field->selectSingleNode(L".//comment()")) titleInfo->removeChild(field);
        }
    };
    initialize(L"genre", genreKeys);
    initialize(L"author", authorKeys);
    const auto title = Child(titleInfo, L"book-title");
    if (!title) throw Error{EngineText(L"no_title_field", L"The selected metadata has no book-title element.")};
    Node firstAuthor = Child(titleInfo, L"author");
    if (!firstAuthor) firstAuthor = title;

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
        const auto& book = books[index];
        const auto& incoming = book.titleInfo;
        long retainedComments = book.transferredCoverComments;
        for (const auto& genre : Children(incoming, L"genre")) {
            if (genreKeys.insert(MetadataKey(genre)).second) {
                Insert(titleInfo, Import(document, genre), firstAuthor);
                retainedComments += genre->selectNodes(L".//comment()")->length;
            }
        }
        for (const auto& author : Children(incoming, L"author")) {
            if (authorKeys.insert(MetadataKey(author)).second) {
                Insert(titleInfo, Import(document, author), title);
                retainedComments += author->selectNodes(L".//comment()")->length;
            }
        }
        addKeywords(incoming);
        if (result) {
            if (annotation == AnnotationMode::Combined) {
                if (const auto incomingAnnotation = Child(incoming, L"annotation"))
                    retainedComments += incomingAnnotation->selectNodes(L".//comment()")->length;
            }
            const long remaining = book.surroundingComments +
                book.description->selectNodes(L".//comment()")->length - retainedComments;
            if (remaining > 0)
                result->warnings.push_back(EngineText(L"secondary_comments",
                    L"XML comments belonging to unmerged document or metadata fields remain in the source (%s, %s comments).",
                    book.title, std::to_wstring(remaining)));
        }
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

constexpr std::array<LPCWSTR, MetadataFieldCount> MetadataTags{
    L"book-title", L"author", L"genre", L"lang", L"keywords", L"sequence", L"annotation", L"coverpage", L"publish-info",
    L"author", L"src-url", L"src-ocr", L"program-used"
};

bool ScalarMetadata(MetadataField field)
{
    return field == MetadataField::Title || field == MetadataField::Language || field == MetadataField::Keywords ||
        field == MetadataField::SourceOcr || field == MetadataField::ProgramUsed;
}

Node MetadataParent(const Node& description, MetadataField field)
{
    if (field == MetadataField::Publication) return description;
    return Child(description, field >= MetadataField::DocumentAuthors ? L"document-info" : L"title-info");
}

size_t MetadataRank(const Node& parent, std::wstring_view tag)
{
    static constexpr std::wstring_view descriptionOrder[] = {
        L"title-info", L"src-title-info", L"document-info", L"publish-info", L"custom-info", L"output"
    };
    static constexpr std::wstring_view titleOrder[] = {
        L"genre", L"author", L"book-title", L"annotation", L"keywords", L"date", L"coverpage",
        L"lang", L"src-lang", L"translator", L"sequence"
    };
    static constexpr std::wstring_view documentOrder[] = {
        L"author", L"program-used", L"date", L"src-url", L"src-ocr", L"id", L"version", L"history", L"publisher"
    };
    static constexpr std::wstring_view publicationOrder[] = {
        L"book-name", L"publisher", L"city", L"year", L"isbn", L"sequence"
    };
    const auto order = [&](const auto& values) {
        return static_cast<size_t>(std::find(std::begin(values), std::end(values), tag) - std::begin(values));
    };
    if (Is(parent, L"description")) return order(descriptionOrder);
    if (Is(parent, L"document-info")) return order(documentOrder);
    if (Is(parent, L"publish-info")) return order(publicationOrder);
    return order(titleOrder);
}

void ReplaceMetadata(const Node& parent, LPCWSTR tag, const std::vector<Node>& replacements)
{
    const auto original = Children(parent, tag);
    Node before;
    if (!original.empty()) before = original.back()->nextSibling;
    else {
        const auto rank = MetadataRank(parent, tag);
        for (Node node = parent->firstChild; node; node = node->nextSibling) {
            if (node->nodeType != MSXML2::NODE_ELEMENT || MetadataRank(parent, String(node->baseName)) <= rank) continue;
            before = node;
            break;
        }
    }
    const size_t changed = (std::min)(original.size(), replacements.size());
    for (size_t index = 0; index < changed; ++index) parent->replaceChild(replacements[index], original[index]);
    for (size_t index = changed; index < original.size(); ++index) parent->removeChild(original[index]);
    for (size_t index = changed; index < replacements.size(); ++index) Insert(parent, replacements[index], before);
}

std::vector<Node> ReadMetadataEdit(MetadataField field, const std::wstring& value)
{
    const size_t index = static_cast<size_t>(field);
    const auto invalid = [&] {
        return Error{EngineText(L"invalid_metadata", L"Invalid value for FB2 metadata field %s.", MetadataTags[index])};
    };
    if (ScalarMetadata(field)) {
        if ((field == MetadataField::Title || field == MetadataField::Language) && Trim(value).empty()) throw invalid();
        if ((field == MetadataField::SourceOcr || field == MetadataField::ProgramUsed) && ContainsLocalPath(value))
            throw invalid();
        return {};
    }
    if (Trim(value).empty()) {
        if (field == MetadataField::Authors || field == MetadataField::Genres || field == MetadataField::DocumentAuthors)
            throw invalid();
        return {};
    }
    const auto document = NewDocument();
    if (field == MetadataField::SourceUrls) {
        std::vector<Node> urls;
        size_t start = 0;
        while (start < value.size()) {
            const auto next = value.find(L'\n', start);
            const auto url = Trim(value.substr(start, next == std::wstring::npos ? next : next - start));
            if (ContainsLocalPath(url)) throw invalid();
            if (!url.empty()) {
                const auto node = Element(document, MetadataTags[index]);
                SetContent(document, node, url);
                urls.push_back(node);
            }
            if (next == std::wstring::npos) break;
            start = next + 1;
        }
        return urls;
    }
    if (field == MetadataField::DocumentAuthors && Trim(value).front() != L'<') {
        const auto author = Element(document, MetadataTags[index]);
        SetContent(document, AppendElement(document, author, L"nickname"), Trim(value));
        return {author};
    }
    const std::wstring xml = L"<edit xmlns=\"" + std::wstring(BookNamespace) + L"\" xmlns:xlink=\"" +
        LinkNamespace + L"\" xmlns:l=\"" + LinkNamespace + L"\" xmlns:link=\"" + LinkNamespace + L"\">" +
        value + L"</edit>";
    if (document->loadXML(xml.c_str()) != VARIANT_TRUE)
        throw Error{invalid().message + ParseMessage(document->parseError)};
    std::vector<Node> nodes;
    for (Node node = document->documentElement->firstChild; node; node = node->nextSibling) {
        if (node->nodeType == MSXML2::NODE_TEXT && Trim(Text(node)).empty()) continue;
        if (!Is(node, MetadataTags[index])) throw invalid();
        nodes.push_back(node);
    }
    const bool multiple = field == MetadataField::Authors || field == MetadataField::Genres ||
        field == MetadataField::Series || field == MetadataField::DocumentAuthors || field == MetadataField::SourceUrls;
    if (nodes.empty() || (!multiple && nodes.size() > 1)) throw invalid();
    return nodes;
}

void RemapMetadataReferences(const Node& node, const std::map<std::wstring, std::wstring>& primaryIds)
{
    if (const auto id = AttributeNode(node, L"id")) {
        const auto mapped = primaryIds.find(Text(id));
        if (mapped != primaryIds.end()) id->nodeValue = _variant_t(mapped->second.c_str());
    }
    if (const auto href = AttributeNode(node, L"href", LinkNamespace)) {
        const auto reference = Text(href);
        if (!reference.empty() && reference.front() == L'#') {
            const auto mapped = primaryIds.find(reference.substr(1));
            if (mapped != primaryIds.end()) href->nodeValue = _variant_t((L"#" + mapped->second).c_str());
        }
    }
    for (Node child = node->firstChild; child; child = child->nextSibling)
        if (child->nodeType == MSXML2::NODE_ELEMENT) RemapMetadataReferences(child, primaryIds);
}

void ApplyMetadataEdits(const Doc& document, const Node& description, const MergeMetadataOptions& options,
    const std::map<std::wstring, std::wstring>& primaryIds, bool allowCover)
{
    for (size_t index = 0; index < options.edits.size(); ++index) {
        if (!options.edits[index]) continue;
        const auto field = static_cast<MetadataField>(index);
        if (field == MetadataField::Annotation && options.annotation != AnnotationMode::Primary) continue;
        if (field == MetadataField::Cover && !allowCover) continue;
        const auto tag = MetadataTags[index];
        const auto& value = *options.edits[index];
        const auto parent = MetadataParent(description, field);
        const auto parsed = ReadMetadataEdit(field, value);
        if (ScalarMetadata(field)) {
            if (value.empty() && (field == MetadataField::SourceOcr || field == MetadataField::ProgramUsed)) {
                ReplaceMetadata(parent, tag, {});
                continue;
            }
            auto existing = Child(parent, tag);
            if (!existing && value.empty()) continue;
            if (!existing) {
                existing = Element(document, tag);
                ReplaceMetadata(parent, tag, {existing});
            }
            SetContent(document, existing, value);
            continue;
        }
        std::vector<Node> replacements;
        std::set<std::vector<std::wstring>> unique;
        for (const auto& node : parsed) {
            if ((field == MetadataField::Authors || field == MetadataField::Genres) &&
                !unique.insert(MetadataKey(node)).second && !node->selectSingleNode(L".//comment()")) continue;
            auto imported = Import(document, node);
            RemapMetadataReferences(imported, primaryIds);
            replacements.push_back(std::move(imported));
        }
        ReplaceMetadata(parent, tag, replacements);
    }
}

void ApplyAnnotation(const Doc& document, const Node& description, const std::vector<MetadataSource>& books,
    size_t primary, AnnotationMode mode)
{
    if (mode == AnnotationMode::Primary) return;
    const auto parent = Child(description, L"title-info");
    if (mode == AnnotationMode::Empty) {
        ReplaceMetadata(parent, L"annotation", {});
        return;
    }
    if (mode == AnnotationMode::Contents) {
        const auto annotation = Element(document, L"annotation");
        for (size_t index = 0; index < books.size(); ++index) {
            const auto& book = books[index];
            auto title = book.title.empty() ? NumberedTitle(L"FB2", index) : book.title;
            if (!book.author.empty()) title += L" — " + book.author;
            AppendElement(document, annotation, L"p")->text = title.c_str();
        }
        ReplaceMetadata(parent, L"annotation", {annotation});
        return;
    }
    auto annotation = Child(parent, L"annotation");
    const auto annotationLanguage = [](const Node& node, const Node& titleInfo) {
        const auto explicitLanguage = AttributeNode(node, L"lang", XmlNamespace);
        return explicitLanguage ? Text(explicitLanguage) : Text(Child(titleInfo, L"lang"));
    };
    auto language = annotation ? annotationLanguage(annotation, parent) : std::wstring{};
    for (size_t index = 0; index < books.size(); ++index) {
        if (index == primary) continue;
        const auto incoming = Child(books[index].titleInfo, L"annotation");
        if (!incoming) continue;
        const auto incomingLanguage = annotationLanguage(incoming, books[index].titleInfo);
        if (!annotation) {
            annotation = Import(document, incoming);
            language = incomingLanguage;
            if (!language.empty() && !AttributeNode(annotation, L"lang", XmlNamespace))
                SetAttribute(document, annotation, L"xml:lang", language, XmlNamespace);
            ReplaceMetadata(parent, L"annotation", {annotation});
            continue;
        }
        auto target = annotation;
        const auto id = Attribute(incoming, L"id");
        if (!id.empty() || incomingLanguage != language) {
            // cite is legal inside an annotation and can own the source ID
            // and language. It cannot contain another cite.
            if (Child(incoming, L"cite") || (incomingLanguage.empty() && incomingLanguage != language))
                throw Error{EngineText(L"annotation_context",
                    L"Cannot combine the annotation of %s without changing its ID or language.", books[index].title)};
            target = AppendElement(document, annotation, L"cite");
            if (!id.empty()) SetAttribute(document, target, L"id", id);
            if (!incomingLanguage.empty()) SetAttribute(document, target, L"xml:lang", incomingLanguage, XmlNamespace);
        }
        for (Node child = incoming->firstChild; child; child = child->nextSibling)
            AppendImport(document, target, child);
    }
}

Node AddSourceCovers(const Doc& document, const Node& content, const std::vector<Node>& pages)
{
    Node covers;
    for (const auto& page : pages) {
        for (Node entry = page->firstChild; entry; entry = entry->nextSibling) {
            const bool image = Is(entry, L"image");
            if (!image && entry->nodeType != MSXML2::NODE_COMMENT &&
                entry->nodeType != MSXML2::NODE_PROCESSING_INSTRUCTION) continue;
            if (!covers) covers = AppendElement(document, content, L"section");
            AppendImport(document, image ? AppendElement(document, covers, L"p") : covers, entry);
        }
    }
    return covers;
}

Node InheritedLanguage(const Node& node)
{
    for (Node ancestor = node; ancestor && ancestor->nodeType == MSXML2::NODE_ELEMENT;
        ancestor = ancestor->parentNode) {
        if (const auto language = AttributeNode(ancestor, L"lang", XmlNamespace)) return language;
    }
    return {};
}

void PreserveBodyLanguage(const Doc& document, const Node& target, const Node& sourceBody,
    const std::wstring& bookLanguage)
{
    if (AttributeNode(target, L"lang", XmlNamespace)) return;
    const auto explicitLanguage = AttributeNode(sourceBody, L"lang", XmlNamespace);
    const auto sourceLanguage = explicitLanguage ? explicitLanguage : InheritedLanguage(sourceBody);
    const auto language = sourceLanguage ? Text(sourceLanguage) : bookLanguage;
    const auto inherited = InheritedLanguage(target->parentNode);
    if (explicitLanguage || (inherited ? Text(inherited) != language : !language.empty()))
        SetAttribute(document, target, L"xml:lang", language, XmlNamespace);
}

using GroupPath = std::vector<std::wstring>;
using MergeGroups = std::map<GroupPath, Node>;

Node MergeGroup(const Doc& document, const Node& body, const GroupPath& path, MergeGroups& groups)
{
    Node parent = body;
    GroupPath prefix;
    for (const auto& title : path) {
        prefix.push_back(title);
        auto group = groups.find(prefix);
        if (group == groups.end()) {
            const auto node = AppendElement(document, parent, L"section");
            AppendElement(document, AppendElement(document, node, L"title"), L"p")->text = title.c_str();
            group = groups.emplace(prefix, node).first;
        }
        parent = group->second;
    }
    return parent;
}

std::vector<GroupPath> OrderMergeGroups(const Book& book, const MergeBookSelection& selection)
{
    std::vector<GroupPath> ordered;
    std::map<size_t, size_t> positions;
    const auto invalid = [&] {
        return Error{EngineText(L"invalid_merge_groups", L"The group assignment is invalid for %s.", book.info.title)};
    };
    for (const auto section : selection.sections) {
        if (section >= book.info.outline.size()) throw invalid();
        if (book.info.outline[section].parent == NoSection) {
            positions.emplace(section, ordered.size());
            ordered.emplace_back();
        }
    }
    std::set<size_t> assigned;
    for (const auto& [section, path] : selection.groups) {
        const auto position = positions.find(section);
        if (position == positions.end() || !assigned.insert(section).second) throw invalid();
        auto& destination = ordered[position->second];
        for (const auto& name : path) {
            auto title = Trim(name);
            if (title.empty()) throw invalid();
            destination.push_back(std::move(title));
        }
    }
    return ordered;
}

void MergeDirectBody(const Doc& document, const Node& body, const Book& source, const std::vector<Node>& coverPages,
    const std::vector<GroupPath>& paths, MergeGroups& groups, const Cancel& cancel)
{
    Node prelude;
    Node destination = paths.empty() ? body : MergeGroup(document, body, paths.front(), groups);
    std::vector<Node> pendingComments;
    int previousHeader = 0;
    size_t chapters = 0;
    const auto finishPrelude = [&] {
        if (!prelude) return;
        AppendElement(document, prelude, L"empty-line");
        prelude = nullptr;
    };
    for (Node child = source.main->firstChild; child; child = child->nextSibling) {
        CheckCancelled(cancel);
        if (child->nodeType == MSXML2::NODE_COMMENT || child->nodeType == MSXML2::NODE_PROCESSING_INSTRUCTION) {
            if (chapters != 0 && !paths.empty()) pendingComments.push_back(child);
            else AppendImport(document, prelude ? prelude : destination, child);
            continue;
        }
        if (Is(child, L"section")) {
            if (chapters == 0) {
                finishPrelude();
                if (const auto covers = AddSourceCovers(document, destination, coverPages))
                    PreserveBodyLanguage(document, covers, source.main, source.info.language);
            } else if (!paths.empty()) {
                destination = MergeGroup(document, body, paths[chapters], groups);
                for (const auto& comment : pendingComments) AppendImport(document, destination, comment);
                pendingComments.clear();
            }
            ++chapters;
            const auto section = AppendImport(document, destination, child);
            PreserveBodyLanguage(document, section, source.main, source.info.language);
            continue;
        }
        const int header = Is(child, L"title") ? 1 : Is(child, L"epigraph") ? 2 : Is(child, L"image") ? 3 : 0;
        if (header == 0) continue;
        // A body image may precede its title, while a section image must
        // follow it. Split the front matter when necessary to keep its order.
        if (prelude && header < previousHeader) finishPrelude();
        if (!prelude) {
            prelude = AppendElement(document, destination, L"section");
            PreserveBodyLanguage(document, prelude, source.main, source.info.language);
        }
        AppendImport(document, prelude, child);
        previousHeader = header;
    }
    for (const auto& comment : pendingComments) AppendImport(document, destination, comment);
}

void MergeBody(const Doc& document, const Node& body, const Book& source, size_t index,
    const std::vector<Node>& coverPages, const Cancel& cancel, const std::wstring& wrapperTitle)
{
    const auto wrapper = AppendElement(document, body, L"section");
    PreserveBodyLanguage(document, wrapper, source.main, source.info.language);
    AppendElement(document, AppendElement(document, wrapper, L"title"), L"p")->text =
        (!wrapperTitle.empty() ? wrapperTitle :
            source.info.title.empty() ? NumberedTitle(L"FB2", index) : source.info.title).c_str();
    const auto originalTitle = Child(source.main, L"title");
    const auto content = originalTitle ? AppendElement(document, wrapper, L"section") : wrapper;
    if (originalTitle) AppendImport(document, content, originalTitle);
    for (const auto& epigraph : Children(source.main, L"epigraph"))
        AppendImport(document, content, epigraph);
    if (const auto image = Child(source.main, L"image"))
        AppendImport(document, content, image);
    AddSourceCovers(document, content, coverPages);
    for (Node child = source.main->firstChild; child; child = child->nextSibling) {
        CheckCancelled(cancel);
        if (Is(child, L"section") || child->nodeType == MSXML2::NODE_COMMENT ||
            child->nodeType == MSXML2::NODE_PROCESSING_INSTRUCTION)
            AppendImport(document, content, child);
    }
}

void ApplyMergeSelection(Book& book, const MergeBookSelection& selection, const Cancel& cancel)
{
    const auto count = book.info.outline.size();
    const auto invalid = [&] {
        return Error{EngineText(L"invalid_merge_sections", L"The selection of sections is invalid for %s.", book.info.title)};
    };
    if (selection.sections.empty()) throw invalid();
    std::vector<bool> keep(count);
    std::vector<std::vector<size_t>> original(count + 1), desired(count + 1);
    const auto group = [&](size_t section) {
        const auto parent = book.info.outline[section].parent;
        return parent == NoSection ? count : parent;
    };
    for (const size_t section : selection.sections) {
        CheckCancelled(cancel);
        if (section >= count || keep[section]) throw invalid();
        keep[section] = true;
        desired[group(section)].push_back(section);
    }
    for (size_t section = 0; section < count; ++section) {
        const auto parent = group(section);
        if (keep[section] && parent != count && !keep[parent]) throw invalid();
        original[parent].push_back(section);
    }
    if (original == desired) return;

    for (const auto& link : book.links) {
        CheckCancelled(cancel);
        if (link.outline != NoSection && !keep[link.outline]) continue;
        const auto target = book.Target(link).outline;
        if (target != NoSection && !keep[target])
            throw Error{EngineText(L"excluded_section_link",
                L"A retained link in %s points to an excluded section via #%s.", book.info.title, link.target)};
    }

    // Replace each retained section with a temporary slot. The slots leave
    // comments, processing instructions and headers between sections in place.
    for (size_t parent = 0; parent <= count; ++parent) {
        if (parent != count && !keep[parent]) continue;
        if (original[parent] == desired[parent]) continue;
        std::vector<Node> slots;
        slots.reserve(desired[parent].size());
        for (const size_t section : original[parent]) {
            CheckCancelled(cancel);
            const auto& node = book.outlineNodes[section];
            if (keep[section]) {
                Node slot(book.document->createComment(L""));
                node->parentNode->replaceChild(slot, node);
                slots.push_back(std::move(slot));
            } else {
                node->parentNode->removeChild(node);
            }
        }
        for (size_t index = 0; index < slots.size(); ++index) {
            const auto& slot = slots[index];
            slot->parentNode->replaceChild(book.outlineNodes[desired[parent][index]], slot);
        }
    }
    book = Book(book.document, cancel);
}

struct ImportedRootNodes {
    std::vector<Node> styles, bodies, binaries;
    Node description;
};

struct StylesheetSelection {
    std::vector<std::vector<bool>> emit, verify;
};

StylesheetSelection SelectStylesheets(const std::vector<Book>& books, size_t primary, StylesheetPolicy policy,
    size_t chosen, const std::vector<std::wstring>& labels, Result& result, const Cancel& cancel)
{
    StylesheetSelection selection;
    for (const auto& book : books) {
        selection.emit.emplace_back(book.styles.size(), false);
        selection.verify.emplace_back(book.styles.size(), false);
    }
    if (policy == StylesheetPolicy::Primary || policy == StylesheetPolicy::OtherBook) {
        if (chosen >= books.size())
            throw Error{EngineText(L"style_source_missing", L"Select an included book as the stylesheet source.")};
        std::fill(selection.emit[chosen].begin(), selection.emit[chosen].end(), true);
        selection.verify[chosen] = selection.emit[chosen];
        result.warnings.push_back(EngineText(L"style_source_changed",
            L"Only styles from %s were kept. The appearance of the other books may change.", labels[chosen]));
        return selection;
    }

    struct Definitions {
        size_t book;
        std::vector<size_t> indices;
        std::vector<std::wstring> texts;
    };
    std::map<std::wstring, std::vector<Definitions>> byType;
    for (size_t offset = 0; offset < books.size(); ++offset) {
        const size_t index = (primary + offset) % books.size();
        const auto& book = books[index];
        for (size_t style = 0; style < book.styles.size(); ++style) {
            CheckCancelled(cancel);
            const auto node = book.styles[style];
            auto& definitions = byType[FbeFb2Binary::NormalizeMimeType(Attribute(node, L"type"))];
            if (definitions.empty() || definitions.back().book != index) definitions.push_back({index, {}, {}});
            definitions.back().indices.push_back(style);
            definitions.back().texts.push_back(Text(node));
        }
    }
    std::wstring conflicts;
    for (const auto& [type, definitions] : byType) {
        const auto& first = definitions.front();
        const bool conflicting = std::any_of(definitions.begin(), definitions.end(), [&](const auto& other) {
            // Rules with the same declarations can still differ by cascade order.
            return first.texts != other.texts;
        });
        if (conflicting) {
            std::wstring names;
            for (const auto& variant : definitions) {
                if (!names.empty()) names += L" / ";
                names += labels[variant.book];
            }
            if (policy == StylesheetPolicy::StopOnConflict) {
                if (!conflicts.empty()) conflicts += L"\r\n";
                conflicts += EngineText(L"style_conflict", L"Conflicting stylesheet definitions (%s) in %s.", type, names);
            } else {
                result.warnings.push_back(EngineText(L"style_conflict_omitted",
                    L"Conflicting styles of type %s were omitted (%s). The appearance of the books may change.", type, names));
            }
            continue;
        }
        for (const auto style : first.indices) selection.emit[first.book][style] = true;
        for (const auto& variant : definitions)
            for (const auto style : variant.indices) selection.verify[variant.book][style] = true;
    }
    if (!conflicts.empty()) throw Error{std::move(conflicts)};
    return selection;
}

void MergeStyles(const Doc& destination, const Node& root, const std::vector<Book>& books,
    size_t primary, const StylesheetSelection& selection, const std::vector<std::wstring>& labels,
    ImportedRootNodes& primaryNodes, Result& result)
{
    primaryNodes.styles.resize(books[primary].styles.size());
    for (size_t offset = 0; offset < books.size(); ++offset) {
        const size_t index = (primary + offset) % books.size();
        const auto& styles = books[index].styles;
        long discardedComments = 0;
        for (size_t style = 0; style < styles.size(); ++style) {
            if (selection.emit[index][style]) {
                const auto added = AppendImport(destination, root, styles[style]);
                if (index == primary) primaryNodes.styles[style] = added;
            } else discardedComments += styles[style]->selectNodes(L".//comment()")->length;
        }
        if (discardedComments)
            result.warnings.push_back(EngineText(L"style_comments_in_source",
                L"Comments in omitted styles remain in %s (%s comments).", labels[index], std::to_wstring(discardedComments)));
    }
}

void CopyPrimaryRootComments(const Doc& document, const Node& root, const Book& primary,
    const ImportedRootNodes& primaryNodes, const Cancel& cancel)
{
    std::vector<Node> pending;
    size_t styles = 0, bodies = 0, binaries = 0;
    Node previous;
    for (Node node = primary.root->firstChild; node; node = node->nextSibling) {
        CheckCancelled(cancel);
        if (node->nodeType == MSXML2::NODE_COMMENT || node->nodeType == MSXML2::NODE_PROCESSING_INSTRUCTION) {
            pending.push_back(node);
            continue;
        }
        Node anchor;
        if (Is(node, L"stylesheet")) anchor = primaryNodes.styles[styles++];
        else if (Is(node, L"description")) anchor = primaryNodes.description;
        else if (Is(node, L"body")) anchor = primaryNodes.bodies[bodies++];
        else if (Is(node, L"binary")) anchor = primaryNodes.binaries[binaries++];
        if (!anchor) continue;
        if (!pending.empty() && previous && previous->selectNodes(L"preceding-sibling::*")->length >=
            anchor->selectNodes(L"preceding-sibling::*")->length)
            throw Error{EngineText(L"comment_root_order", L"Cannot preserve the order of the main book's root comments.")};
        for (const auto& comment : pending) Insert(root, Import(document, comment), anchor);
        pending.clear();
        previous = anchor;
    }
    for (const auto& comment : pending) AppendImport(document, root, comment);
    bool beforeRoot = true;
    for (Node node = primary.document->firstChild; node; node = node->nextSibling) {
        CheckCancelled(cancel);
        if (node->nodeType == MSXML2::NODE_ELEMENT) beforeRoot = false;
        if (node->nodeType == MSXML2::NODE_COMMENT ||
            (node->nodeType == MSXML2::NODE_PROCESSING_INSTRUCTION && !IsXmlDeclaration(node)))
            Insert(Node(document), Import(document, node), beforeRoot ? root : Node{});
    }
}

std::wstring AuxiliaryBodyName(const Node& body)
{
    auto name = Attribute(body, L"name");
    if (_wcsicmp(name.c_str(), L"notes") == 0) return L"notes";
    if (_wcsicmp(name.c_str(), L"comments") == 0) return L"comments";
    return name;
}

void MergeAuxiliaryBody(const Doc& document, const Node& target, const Node& original,
    const Node& incoming, const std::wstring& bookLanguage, const std::wstring& name, const Cancel& cancel)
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
    const auto language = InheritedLanguage(original);
    const auto incomingLanguage = InheritedLanguage(incoming);
    if (language && incomingLanguage && Text(language) != Text(incomingLanguage))
        throw conflict();
    const auto effective = incomingLanguage ? Text(incomingLanguage) : bookLanguage;
    const bool preserveLanguage = Text(InheritedLanguage(target)) != effective;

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
            const auto added = Insert(target, Import(document, nodes.front()), before);
            if (Is(added, L"title") && preserveLanguage)
                PreserveBodyLanguage(document, added, incoming, bookLanguage);
        }
    }
    const auto firstSection = Child(target, L"section");
    for (Node child = incoming->firstChild; child; child = child->nextSibling) {
        CheckCancelled(cancel);
        if (Is(child, L"image") || Is(child, L"title")) continue;
        if (Is(child, L"epigraph")) {
            const auto added = Insert(target, Import(document, child), firstSection);
            // FB2 allows xml:lang on the text children of an epigraph.
            if (preserveLanguage)
                for (Node content = added->firstChild; content; content = content->nextSibling)
                    if (Is(content, L"p") || Is(content, L"poem") ||
                        Is(content, L"cite") || Is(content, L"text-author"))
                        PreserveBodyLanguage(document, content, incoming, bookLanguage);
        } else {
            const auto added = AppendImport(document, target, child);
            if (Is(added, L"section") && preserveLanguage)
                PreserveBodyLanguage(document, added, incoming, bookLanguage);
        }
    }
}

template <typename Visitor>
void VisitStyleReferences(const Book& book, const std::map<std::wstring, std::wstring>& ids,
    const Cancel& cancel, Visitor visit, const std::vector<bool>* retainedStyles = nullptr)
{
    if (ids.empty()) return;
    const auto inspect = [&](const std::wstring& text) {
        CheckCancelled(cancel);
        if (text.find(L'\\') != std::wstring::npos) {
            for (const auto& id : ids) {
                CheckCancelled(cancel);
                visit(id.first);
            }
            return;
        }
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
                if (ids.count(prefix)) visit(prefix);
            }
            const auto id = text.substr(marker + 1, end - marker - 1);
            if (ids.count(id)) visit(id);
        }
    };
    for (size_t index = 0; index < book.styles.size(); ++index)
        if (!retainedStyles || (*retainedStyles)[index]) inspect(Text(book.styles[index]));
    const auto inlineStyles = book.document->selectNodes(L"//@style");
    for (long index = 0; index < inlineStyles->length; ++index) inspect(Text(Node(inlineStyles->item[index])));
}

void CheckStylesheetReferences(const Book& book, const std::map<std::wstring, std::wstring>& renamed,
    const Cancel& cancel, const std::vector<bool>* retainedStyles = nullptr)
{
    VisitStyleReferences(book, renamed, cancel, [&](const std::wstring& id) {
        throw Error{EngineText(L"style_reference", L"Styles in %s may refer to the renamed ID #%s.",
            book.info.title, id)};
    }, retainedStyles);
}

constexpr size_t Base64Chunk = 16384;
using Digest = std::array<BYTE, 32>;

bool Base64Space(wchar_t ch)
{
    return ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n';
}

template <typename Visitor>
void VisitBinaryText(const Node& binary, const Cancel& cancel, Visitor visit)
{
    for (Node child = binary->firstChild; child; child = child->nextSibling) {
        if (child->nodeType != MSXML2::NODE_TEXT && child->nodeType != MSXML2::NODE_CDATA_SECTION) continue;
        const MSXML2::IXMLDOMCharacterDataPtr text(child);
        const long length = text->length;
        for (long start = 0; start < length;) {
            CheckCancelled(cancel);
            const long count = (std::min)(static_cast<long>(Base64Chunk), length - start);
            const auto value = text->substringData(start, count);
            visit(std::wstring_view(static_cast<const wchar_t*>(value), value.length()));
            start += count;
        }
    }
}

struct BinarySize {
    uint64_t encoded{}, decoded{};
};

BinarySize MeasureBinary(const Node& binary, const Cancel& cancel)
{
    BinarySize size;
    uint64_t alphabet = 0, padding = 0;
    VisitBinaryText(binary, cancel, [&](std::wstring_view text) {
        size.encoded += text.size();
        for (const auto ch : text) {
            if (Base64Space(ch)) continue;
            if (ch == L'=') ++padding;
            else ++alphabet;
        }
    });
    if (alphabet && padding <= 2 && (alphabet + padding) % 4 == 0)
        size.decoded = (alphabet + padding) / 4 * 3 - padding;
    return size;
}

class StreamingHash {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;

    static Error Failure() { return Error{EngineText(L"base64_hash", L"Cannot compute the binary SHA-256.")}; }

public:
    StreamingHash()
    {
        if (!BCRYPT_SUCCESS(::BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0))) throw Failure();
        if (!BCRYPT_SUCCESS(::BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0))) {
            ::BCryptCloseAlgorithmProvider(algorithm, 0);
            throw Failure();
        }
    }
    ~StreamingHash()
    {
        ::BCryptDestroyHash(hash);
        ::BCryptCloseAlgorithmProvider(algorithm, 0);
    }
    StreamingHash(const StreamingHash&) = delete;
    StreamingHash& operator=(const StreamingHash&) = delete;

    void Add(BYTE* buffer, DWORD size)
    {
        if (!BCRYPT_SUCCESS(::BCryptHashData(hash, buffer, size, 0))) throw Failure();
    }

    Digest Finish()
    {
        Digest digest{};
        if (!BCRYPT_SUCCESS(::BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0))) throw Failure();
        return digest;
    }
};

template <typename Reader>
Digest HashBase64(Reader read, const Cancel& cancel)
{
    StreamingHash hash;
    std::array<wchar_t, Base64Chunk> encoded{};
    std::array<BYTE, Base64Chunk / 4 * 3> decoded{};
    DWORD length = 0;
    unsigned padding = 0;
    bool empty = true;
    const auto invalid = [] { return Error{EngineText(L"base64_decode", L"Cannot decode base64 data.")}; };
    const auto flush = [&] {
        CheckCancelled(cancel);
        DWORD bytes = static_cast<DWORD>(decoded.size());
        if (length % 4 != 0 || !::CryptStringToBinaryW(encoded.data(), length, CRYPT_STRING_BASE64 | CRYPT_STRING_STRICT,
            decoded.data(), &bytes, nullptr, nullptr) || !bytes) throw invalid();
        hash.Add(decoded.data(), bytes);
        length = 0;
        empty = false;
    };
    read([&](std::wstring_view text) {
        for (const auto ch : text) {
            if (Base64Space(ch)) continue;
            if (padding && (ch != L'=' || length == 0)) throw invalid();
            if (ch == L'=') {
                if (++padding > 2) throw invalid();
            } else if (!((ch >= L'A' && ch <= L'Z') || (ch >= L'a' && ch <= L'z') ||
                (ch >= L'0' && ch <= L'9') || ch == L'+' || ch == L'/')) throw invalid();
            encoded[length++] = ch;
            if (length == encoded.size()) flush();
        }
    });
    if (length) flush();
    if (empty) throw invalid();
    return hash.Finish();
}

bool HasBinaryAnnotations(const Node& binary)
{
    for (Node child = binary->firstChild; child; child = child->nextSibling)
        if (child->nodeType == MSXML2::NODE_COMMENT || child->nodeType == MSXML2::NODE_PROCESSING_INSTRUCTION) return true;
    const auto attributes = binary->attributes;
    for (long index = 0; index < attributes->length; ++index) {
        const Node attribute = attributes->item[index];
        const auto name = String(attribute->nodeName);
        if (name != L"id" && name != L"content-type" && name != L"xmlns" &&
            String(attribute->namespaceURI) != NamespaceDeclaration) return true;
    }
    return false;
}

std::set<std::wstring> KeepStyledBinaries(const Book& book, std::set<size_t>& referenced, const Cancel& cancel)
{
    std::map<std::wstring, std::wstring> binaryIds;
    for (const auto& id : book.ids) {
        CheckCancelled(cancel);
        if (book.units[id.unit].kind == Unit::Binary) binaryIds.emplace(id.id, id.id);
    }
    std::set<std::wstring> styled;
    VisitStyleReferences(book, binaryIds, cancel, [&](const std::wstring& id) {
        styled.insert(id);
        referenced.insert(book.ids[book.idIndex.at(id)].unit);
    });
    return styled;
}

void DeduplicateBinaries(const Book& book, std::set<size_t>& referenced, const std::set<std::wstring>& styled,
    Result& result, const Cancel& cancel)
{
    result.deduplication.requested = true;
    struct Candidate {
        const Identity* identity;
        BinarySize size;
        bool protectedId;
    };
    std::map<std::pair<std::wstring, uint64_t>, std::vector<Candidate>> buckets;
    for (const auto& id : book.ids) {
        CheckCancelled(cancel);
        const auto& unit = book.units[id.unit];
        if (unit.kind != Unit::Binary || !referenced.count(id.unit)) continue;
        auto mime = FbeFb2Binary::NormalizeMimeType(Attribute(unit.root, L"content-type"));
        if (mime.empty()) continue;
        const auto size = MeasureBinary(unit.root, cancel);
        if (size.decoded == 0) continue;
        buckets[{std::move(mime), size.decoded}].push_back({&id, size, styled.count(id.id) != 0 || HasBinaryAnnotations(unit.root)});
    }

    bool protectedDuplicates = false;
    std::map<std::wstring, std::wstring> replacements;
    for (const auto& bucket : buckets) {
        const auto& candidates = bucket.second;
        if (candidates.size() < 2) continue;
        std::map<Digest, std::vector<const Candidate*>> byHash;
        for (const auto& candidate : candidates) {
            CheckCancelled(cancel);
            const auto& binary = book.units[candidate.identity->unit].root;
            const auto digest = HashBase64([&](auto visit) { VisitBinaryText(binary, cancel, visit); }, cancel);
            byHash[digest].push_back(&candidate);
        }
        for (const auto& group : byHash) {
            const auto& equal = group.second;
            if (equal.size() < 2) continue;
            const auto protectedEntry = std::find_if(equal.begin(), equal.end(), [](const auto* item) { return item->protectedId; });
            const auto* kept = protectedEntry == equal.end() ? equal.front() : *protectedEntry;
            for (const auto* item : equal) {
                if (item == kept) continue;
                if (item->protectedId) {
                    protectedDuplicates = true;
                    continue;
                }
                const auto& oldId = item->identity->id;
                const auto& keptId = kept->identity->id;
                replacements.emplace(oldId, keptId);
                referenced.erase(item->identity->unit);
                result.deduplication.aliases.emplace_back(oldId, keptId);
                result.deduplication.base64Bytes += item->size.encoded;
                ++result.deduplication.removed;
            }
        }
    }
    for (const auto& link : book.links) {
        CheckCancelled(cancel);
        const auto replacement = replacements.find(link.target);
        if (replacement != replacements.end()) link.attribute->nodeValue = _variant_t((L"#" + replacement->second).c_str());
    }
    if (protectedDuplicates)
        result.warnings.push_back(EngineText(L"dedup_protected", L"Some duplicate attachments were kept to preserve styles or XML annotations."));
}

void AccountForBinaries(const Book& book, const std::map<std::wstring, std::wstring>& renamed,
    const std::set<std::wstring>& keep, bool deduplicate, Result& result, const Cancel& cancel)
{
    std::set<size_t> referenced;
    for (const auto& link : book.links) {
        CheckCancelled(cancel);
        referenced.insert(book.Target(link).unit);
    }
    for (const auto& id : book.ids) {
        CheckCancelled(cancel);
        if (book.units[id.unit].kind == Unit::Binary && keep.count(id.id)) referenced.insert(id.unit);
    }
    const auto styled = KeepStyledBinaries(book, referenced, cancel);
    if (deduplicate) DeduplicateBinaries(book, referenced, styled, result, cancel);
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

std::wstring EncodeCover(const CoverImage& image)
{
    constexpr DWORD flags = CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF;
    const auto size = static_cast<DWORD>(image.bytes.size());
    DWORD width = 0;
    if (!::CryptBinaryToStringW(image.bytes.data(), size, flags, nullptr, &width))
        throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));
    std::wstring encoded(width, L'\0');
    if (!::CryptBinaryToStringW(image.bytes.data(), size, flags, encoded.data(), &width))
        throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));
    encoded.resize(width);
    return encoded;
}

Node BuildExternalCover(const Doc& document, const Node& description, const CoverImage& image,
    const std::set<std::wstring>& reserved, const std::set<std::wstring>& used)
{
    const auto suffix = image.mime == L"image/jpeg" ? L".jpg" : image.mime == L"image/gif" ? L".gif" : L".png";
    std::wstring id = std::wstring(L"fbe_cover") + suffix;
    for (size_t index = 2; reserved.count(id) || used.count(id) ||
        description->selectSingleNode((L".//*[@id='" + id + L"']").c_str()); ++index)
        id = L"fbe_cover_" + std::to_wstring(index) + suffix;
    const auto titleInfo = Child(description, L"title-info");
    const auto page = Element(document, L"coverpage");
    const auto cover = AppendElement(document, page, L"image");
    SetAttribute(document, cover, L"xlink:href", L"#" + id, LinkNamespace);
    ReplaceMetadata(titleInfo, L"coverpage", {page});
    const auto binary = Element(document, L"binary");
    SetAttribute(document, binary, L"id", id);
    SetAttribute(document, binary, L"content-type", image.mime);
    binary->text = EncodeCover(image).c_str();
    return binary;
}

}

CoverImage LoadCoverImage(const std::wstring& path)
{
    const auto invalid = [&] {
        return Error{EngineText(L"invalid_cover_file", L"Cannot read a supported JPEG, PNG or GIF cover from %s.", path)};
    };
    const auto raw = ::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (raw == INVALID_HANDLE_VALUE) throw invalid();
    const CHandle file(raw);
    LARGE_INTEGER length{};
    constexpr DWORD maxSize = 64 * 1024 * 1024;
    if (::GetFileType(file) != FILE_TYPE_DISK || !::GetFileSizeEx(file, &length) ||
        length.QuadPart <= 0 || length.QuadPart > maxSize) throw invalid();
    CoverImage result;
    result.path = path;
    result.bytes.resize(static_cast<size_t>(length.QuadPart));
    DWORD read = 0;
    if (!::ReadFile(file, result.bytes.data(), static_cast<DWORD>(result.bytes.size()), &read, nullptr) ||
        read != result.bytes.size()) throw invalid();
    result.mime = FbeFb2Binary::DetectMimeType(result.bytes);
    if (result.mime != L"image/jpeg" && result.mime != L"image/png" && result.mime != L"image/gif") throw invalid();
    FB2CoverThumbnail::DecodedImage decoded, checked;
    if (!FB2CoverThumbnail::TryDecode(result.bytes, decoded) ||
        !FB2CoverThumbnail::TryResizeToFit(decoded, 32, checked)) throw invalid();
    return result;
}

namespace {
class CancelIoStream : public CComObjectRootEx<CComSingleThreadModel>, public IStream
{
    HRESULT Status() const noexcept
    {
        try { return cancel() ? HRESULT_FROM_WIN32(ERROR_CANCELLED) : S_OK; }
        catch (...) { return E_FAIL; }
    }

    template<class Byte, class Transfer>
    HRESULT TransferChunks(Byte* data, ULONG count, ULONG* transferred, HRESULT shortTransfer, Transfer transfer) const
    {
        if (transferred) *transferred = 0;
        if (!count) return Status();
        if (!data) return STG_E_INVALIDPOINTER;
        constexpr ULONG chunkSize = 64 * 1024;
        ULONG offset = 0;
        while (offset < count) {
            const auto status = Status();
            if (FAILED(status)) return status;
            const ULONG requested = (std::min)(count - offset, chunkSize);
            ULONG moved = 0;
            const auto result = transfer(data + offset, requested, &moved);
            offset += moved;
            if (transferred) *transferred = offset;
            if (FAILED(result)) return result;
            if (moved < requested) return shortTransfer;
        }
        return S_OK;
    }

public:
    CComPtr<IStream> inner;
    Cancel cancel;

    BEGIN_COM_MAP(CancelIoStream)
        COM_INTERFACE_ENTRY(IStream)
        COM_INTERFACE_ENTRY(ISequentialStream)
    END_COM_MAP()

    STDMETHOD(Read)(void* data, ULONG count, ULONG* read) override
    {
        return TransferChunks(static_cast<BYTE*>(data), count, read, S_FALSE,
            [&](BYTE* chunk, ULONG length, ULONG* moved) { return inner->Read(chunk, length, moved); });
    }
    STDMETHOD(Write)(const void* data, ULONG count, ULONG* written) override
    {
        return TransferChunks(static_cast<const BYTE*>(data), count, written, STG_E_MEDIUMFULL,
            [&](const BYTE* chunk, ULONG length, ULONG* moved) { return inner->Write(chunk, length, moved); });
    }
    STDMETHOD(Seek)(LARGE_INTEGER offset, DWORD origin, ULARGE_INTEGER* position) override
    { return inner->Seek(offset, origin, position); }
    STDMETHOD(SetSize)(ULARGE_INTEGER size) override { return inner->SetSize(size); }
    STDMETHOD(CopyTo)(IStream* target, ULARGE_INTEGER count, ULARGE_INTEGER* read, ULARGE_INTEGER* written) override
    {
        const auto status = Status();
        return FAILED(status) ? status : inner->CopyTo(target, count, read, written);
    }
    STDMETHOD(Commit)(DWORD flags) override { return inner->Commit(flags); }
    STDMETHOD(Revert)() override { return inner->Revert(); }
    STDMETHOD(LockRegion)(ULARGE_INTEGER offset, ULARGE_INTEGER count, DWORD type) override
    { return inner->LockRegion(offset, count, type); }
    STDMETHOD(UnlockRegion)(ULARGE_INTEGER offset, ULARGE_INTEGER count, DWORD type) override
    { return inner->UnlockRegion(offset, count, type); }
    STDMETHOD(Stat)(STATSTG* info, DWORD flags) override { return inner->Stat(info, flags); }
    STDMETHOD(Clone)(IStream** clone) override
    {
        if (!clone) return E_POINTER;
        *clone = nullptr;
        CComPtr<IStream> copy;
        const auto status = inner->Clone(&copy);
        if (FAILED(status)) return status;
        try { *clone = CancellableStream(copy, cancel).Detach(); }
        catch (const _com_error& error) { return error.Error(); }
        catch (...) { return E_FAIL; }
        return S_OK;
    }
};
}

CComPtr<IStream> CancellableStream(IStream* stream, const Cancel& cancel)
{
    if (!cancel) return CComPtr<IStream>(stream);
    CComObject<CancelIoStream>* wrapper = nullptr;
    const auto status = CComObject<CancelIoStream>::CreateInstance(&wrapper);
    if (FAILED(status)) throw _com_error(status);
    CComPtr<IStream> result(wrapper);
    wrapper->inner = stream;
    wrapper->cancel = cancel;
    return result;
}

bool IsFb2Zip(const std::wstring& path)
{
    constexpr wchar_t extension[] = L".fb2.zip";
    constexpr int length = _countof(extension) - 1;
    return path.size() >= length &&
        ::CompareStringOrdinal(path.data() + path.size() - length, length, extension, length, TRUE) == CSTR_EQUAL;
}

namespace {
[[noreturn]] void ZipReadError(const FbeArchive::Error& error)
{
    using Code = FbeArchive::ErrorCode;
    if (error.code == Code::Cancelled) throw _com_error(HRESULT_FROM_WIN32(ERROR_CANCELLED));
    LPCWSTR key = L"fbe.archive.error.corrupted", text = L"The archive is corrupted or cannot be read.";
    switch (error.code) {
    case Code::EntryTooLarge: key = L"fbe.archive.error.too_large"; text = L"The FictionBook document in the archive is too large to open."; break;
    case Code::EntryNotFound: key = L"fbe.archive.error.entry_missing"; text = L"The selected document no longer exists in the archive."; break;
    case Code::NoFictionBookEntries: key = L"fbe.archive.error.no_documents"; text = L"No FictionBook documents were found in the archive."; break;
    case Code::Encrypted: key = L"fbe.archive.error.encrypted"; text = L"The archive is password protected. Opening protected archives is not supported yet."; break;
    default: break;
    }
    throw Error{FbeLoadRuntimeStringByKey(key, text).GetString()};
}

CComPtr<IStream> ZipSourceStream(const Source& source, const FbeArchive::Entry& entry, const Cancel& cancel)
{
    std::vector<unsigned char> bytes;
    FbeArchive::Error error;
    if (!FbeArchive::ReadEntry(source.path.c_str(), entry, bytes, error, true, cancel)) ZipReadError(error);
    HGLOBAL memory = ::GlobalAlloc(GMEM_MOVEABLE, (std::max)(bytes.size(), size_t{1}));
    if (!memory) throw _com_error(E_OUTOFMEMORY);
    void* data = ::GlobalLock(memory);
    if (!data) { ::GlobalFree(memory); throw _com_error(E_OUTOFMEMORY); }
    if (!bytes.empty()) memcpy(data, bytes.data(), bytes.size());
    ::GlobalUnlock(memory);
    CComPtr<IStream> stream;
    const auto created = ::CreateStreamOnHGlobal(memory, TRUE, &stream);
    if (FAILED(created)) { ::GlobalFree(memory); throw _com_error(created); }
    ULARGE_INTEGER size{};
    size.QuadPart = bytes.size();
    const auto resized = stream->SetSize(size);
    if (FAILED(resized)) throw _com_error(resized);
    return stream;
}
}

std::vector<Source> ListZipSources(const std::wstring& path, const Cancel& cancel)
{
    std::vector<FbeArchive::Entry> entries;
    FbeArchive::Error error;
    if (!FbeArchive::EnumerateFictionBookEntries(path.c_str(), entries, error, true, cancel)) ZipReadError(error);
    std::vector<Source> books;
    for (auto& entry : entries)
        if (entry.documentType == FictionBookFileType::Fb2)
            books.push_back({path, {}, std::move(entry)});
    if (books.empty()) ZipReadError({FbeArchive::ErrorCode::NoFictionBookEntries});
    return books;
}

MSXML2::IXMLDOMDocument2Ptr Load(const Source& source, const Cancel& cancel)
{
    CheckCancelled(cancel);
    auto document = NewDocument();
    VARIANT_BOOL loaded = VARIANT_FALSE;
    if (!source.xml.empty()) {
        if (source.xml.find(L'\0') != std::wstring::npos)
            throw Error{EngineText(L"null_character", L"The FB2 snapshot contains a null character.")};
        loaded = document->loadXML(source.xml.c_str());
    } else {
        CComPtr<IStream> input;
        if (source.archiveEntry) input = ZipSourceStream(source, *source.archiveEntry, cancel);
        else if (IsFb2Zip(source.path)) {
            const auto books = ListZipSources(source.path, cancel);
            if (books.size() != 1) throw Error{EngineText(L"zip_select_entry", L"Select an FB2 document from this ZIP archive.")};
            input = ZipSourceStream(books.front(), *books.front().archiveEntry, cancel);
        } else {
            const HRESULT open = ::SHCreateStreamOnFileEx(source.path.c_str(),
                STGM_READ | STGM_SHARE_DENY_WRITE, 0, FALSE, nullptr, &input);
            if (FAILED(open)) throw Error{EngineText(L"cannot_read", L"Cannot read the FB2 file (%s).", std::to_wstring(open))};
        }
        const auto stream = CancellableStream(input, cancel);
        try { loaded = document->load(_variant_t(static_cast<IUnknown*>(stream))); }
        catch (const _com_error&) {
            CheckCancelled(cancel);
            throw;
        }
    }
    CheckCancelled(cancel);
    if (loaded != VARIANT_TRUE)
        throw Error{EngineText(L"invalid_xml", L"Invalid FB2 XML") + ParseMessage(document->parseError)};
    if (!Is(document->documentElement, L"FictionBook"))
        throw Error{EngineText(L"root_namespace", L"The root element must be FictionBook in the FB2 2.0 namespace.")};
    return document;
}

BookInfo Analyze(const Source& source, const Cancel& cancel)
{
    auto book = ReadBook(source, cancel, true);
    book.info.sectionCount = book.sectionCount;
    for (size_t index = 0; index < book.links.size(); ++index) {
        const auto& link = book.links[index];
        CheckCancelled(cancel);
        try {
            const auto& target = book.Target(link);
            if (target.outline != NoSection && target.outline != link.outline)
                book.info.mergeSectionLinks.push_back({index, link.outline, target.outline});
            if (link.outline != NoSection) {
                auto& outline = book.info.outline[link.outline];
                if (link.note) outline.notes.push_back(link.target);
                if (link.image) outline.images.push_back(link.target);
                if (target.outline != NoSection) outline.linkedSections.push_back(target.outline);
            }
        } catch (const Error& error) {
            book.info.linkIssues.push_back(DescribeMergeLinkIssue(book, index, MergeLinkProblem::InvalidSource,
                error.message));
            book.info.warnings.push_back(error.message);
            if (link.outline != NoSection)
                book.info.outline[link.outline].warnings.push_back(error.message);
        }
    }
    const auto deduplicate = [](auto& entries) {
        std::sort(entries.begin(), entries.end());
        entries.erase(std::unique(entries.begin(), entries.end()), entries.end());
    };
    for (auto& entry : book.info.outline) {
        deduplicate(entry.notes);
        deduplicate(entry.images);
        deduplicate(entry.linkedSections);
    }
    const auto metadata = NewDocument();
    const auto root = metadata->appendChild(Import(metadata, book.root, false));
    AppendImport(metadata, root, book.description);
    book.info.metadataXml = String(metadata->xml);
    if (!source.xml.empty()) {
        book.info.size = static_cast<uint64_t>(source.xml.size()) * sizeof(wchar_t);
    } else if (source.archiveEntry) {
        book.info.size = source.archiveEntry->uncompressedSize;
    } else {
        WIN32_FILE_ATTRIBUTE_DATA data{};
        if (::GetFileAttributesExW(source.path.c_str(), GetFileExInfoStandard, &data))
            book.info.size = (static_cast<uint64_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
    }
    return std::move(book.info);
}

void ReplaceBookMetadataField(const MSXML2::IXMLDOMDocument2Ptr& document, const wchar_t* section,
    const wchar_t* field, const std::vector<MSXML2::IXMLDOMNodePtr>& values)
{
    const auto description = Child(document->documentElement, L"description");
    if (!description) throw Error{EngineText(L"root_missing_fields", L"FB2 requires a description.")};
    auto parent = Child(description, section);
    if (!parent) {
        if (values.empty()) return;
        if (wcscmp(section, L"publish-info") != 0)
            throw Error{EngineText(L"root_missing_fields", L"Required FB2 metadata is missing.")};
        parent = Element(document, section);
        ReplaceMetadata(description, section, {parent});
    }
    ReplaceMetadata(parent, field, values);
}

NoteNumbering RenumberBookNotes(const MSXML2::IXMLDOMDocument2Ptr& document, const std::wstring& bodyName, const Cancel& cancel)
{
    return NumberMergedNotes(Book(document, cancel), cancel, bodyName);
}

std::vector<MergeLinkIssue> CheckMergeLinks(const Source& source, const MergeBookSelection& selection,
    const Cancel& cancel)
{
    auto book = ReadBook(source, cancel, true);
    return ReviewMergeLinks(book, selection, cancel);
}

MetadataValues PreviewMergeMetadata(const std::vector<const BookInfo*>& books, size_t primary, AnnotationMode mode)
{
    if (primary >= books.size()) throw Error{EngineText(L"merge_selection", L"Select the main metadata source.")};
    std::vector<Doc> snapshots;
    std::vector<MetadataSource> sources;
    for (const auto* book : books) {
        auto document = NewDocument();
        if (document->loadXML(book->metadataXml.c_str()) != VARIANT_TRUE)
            throw Error{EngineText(L"invalid_xml", L"Invalid FB2 XML") + ParseMessage(document->parseError)};
        const auto description = Child(document->documentElement, L"description");
        sources.push_back({description, Child(description, L"title-info"), book->title, book->author});
        snapshots.push_back(std::move(document));
    }
    const auto document = NewDocument();
    const auto description = document->appendChild(Import(document, sources[primary].description));
    MergeMetadataFields(document, description, sources, primary, mode, nullptr);
    ApplyAnnotation(document, description, sources, primary, mode);
    MetadataValues values;
    for (size_t index = 0; index < values.size(); ++index) {
        const auto field = static_cast<MetadataField>(index);
        for (const auto& node : Children(MetadataParent(description, field), MetadataTags[index])) {
            if (ScalarMetadata(field)) values[index] = Text(node);
            else if (field == MetadataField::SourceUrls) {
                if (!values[index].empty()) values[index] += L"\r\n";
                values[index] += Text(node);
            }
            else {
                const auto fragment = NewDocument();
                fragment->appendChild(Import(fragment, node));
                if (!values[index].empty()) values[index] += L"\r\n";
                values[index] += String(fragment->xml);
            }
        }
    }
    return values;
}

void CheckMetadataEdit(MetadataField field, const std::wstring& value)
{
    ReadMetadataEdit(field, value);
}

SourceMetadataSummary PreviewSourceMetadata(const std::vector<const BookInfo*>& books, SourceMetadataMode mode)
{
    std::vector<MetadataSource> sources;
    for (const auto* book : books) {
        auto document = NewDocument();
        if (document->loadXML(book->metadataXml.c_str()) != VARIANT_TRUE)
            throw Error{EngineText(L"invalid_xml", L"Invalid FB2 XML") + ParseMessage(document->parseError)};
        const auto description = Child(document->documentElement, L"description");
        sources.push_back({description, Child(description, L"title-info"), book->title, book->author});
    }
    return CollectSourceBibliographies(sources, mode).summary;
}

Result Merge(const std::vector<Source>& sources, size_t metadataSource, const Cancel& cancel,
    const std::wstring& titleOverride, const MergePlan* plan, const OperationProgress& progress)
{
    EnterPhase(OperationPhase::Analyze, progress, cancel);
    size_t primaryIndex = metadataSource;
    const size_t count = plan ? plan->books.size() : sources.size();
    if (count < 2 || metadataSource >= sources.size())
        throw Error{EngineText(L"merge_selection", L"Select at least two books and the main metadata source.")};
    const auto sourceIndex = [&](size_t index) { return plan ? plan->books[index].source : index; };
    if (plan) {
        primaryIndex = NoSection;
        std::set<size_t> unique;
        for (size_t index = 0; index < count; ++index) {
            const size_t selected = sourceIndex(index);
            if (selected >= sources.size() || !unique.insert(selected).second)
                throw Error{EngineText(L"merge_selection", L"Select at least two books and the main metadata source.")};
            if (selected == metadataSource) primaryIndex = index;
        }
        if (primaryIndex == NoSection)
            throw Error{EngineText(L"merge_selection", L"Select at least two books and the main metadata source.")};
    }
    std::vector<Book> books;
    books.reserve(count);
    std::vector<std::vector<GroupPath>> groupedPaths(count);
    std::set<std::wstring> reserved, used;
    Result result;
    for (size_t index = 0; index < count; ++index) {
        const auto& source = sources[sourceIndex(index)];
        books.push_back(ReadBook(source, cancel, plan != nullptr));
        auto& book = books.back();
        try {
            EnsureRootConvertible(book, cancel);
            EnsureMainBodyConvertible(book);
            if (plan) {
                if (!plan->books[index].linkRepairs.empty()) {
                    const auto issues = ReviewMergeLinks(book, plan->books[index], cancel);
                    if (!issues.empty()) throw Error{issues.front().message};
                    for (const auto& repair : plan->books[index].linkRepairs) {
                        const auto& original = book.links[repair.index].target;
                        const auto action = repair.target
                            ? EngineText(L"merge_link_retargeted", L"Link #%s redirected to #%s.", original, *repair.target)
                            : EngineText(L"merge_link_unwrapped", L"Link #%s converted to text.", original);
                        result.warnings.push_back(SourceLabel(source) + L" — " + action);
                    }
                    book = Book(book.document, cancel, true);
                }
                if (plan->layout == MergeLayout::CustomGroups)
                    groupedPaths[index] = OrderMergeGroups(book, plan->books[index]);
                ApplyMergeSelection(book, plan->books[index], cancel);
            }
        } catch (const Error& error) {
            throw Error{SourceLabel(source) + L": " + error.message};
        }
        for (const auto& id : book.ids) {
            CheckCancelled(cancel);
            reserved.insert(id.id);
        }
    }
    EnterPhase(OperationPhase::Structure, progress, cancel);
    const auto stylePolicy = plan ? plan->styles.policy : StylesheetPolicy::StopOnConflict;
    size_t styleSource = primaryIndex;
    std::vector<std::wstring> styleLabels;
    styleLabels.reserve(books.size());
    if (stylePolicy == StylesheetPolicy::OtherBook) styleSource = NoSection;
    for (size_t index = 0; index < books.size(); ++index) {
        const auto input = sourceIndex(index);
        const auto label = SourceLabel(sources[input]);
        const auto& title = books[index].info.title;
        styleLabels.push_back(title.empty() ? label : title + L" [" + label + L"]");
        if (stylePolicy == StylesheetPolicy::OtherBook && plan->styles.source == input) styleSource = index;
    }
    const auto styles = SelectStylesheets(books, primaryIndex, stylePolicy, styleSource, styleLabels, result, cancel);
    std::map<std::wstring, std::wstring> renamedIds;
    std::map<std::wstring, size_t> noteSources;
    std::map<std::wstring, std::wstring> primaryIds;
    const bool singleStyleSource = stylePolicy == StylesheetPolicy::Primary || stylePolicy == StylesheetPolicy::OtherBook;
    std::vector<size_t> idOrder;
    if (singleStyleSource) idOrder.push_back(styleSource);
    for (size_t index = 0; index < books.size(); ++index)
        if (!singleStyleSource || index != styleSource) idOrder.push_back(index);
    // Let the explicitly chosen stylesheet keep the IDs it already uses.
    // Output book order and XML links are independent of this allocation order.
    for (const auto index : idOrder) {
        auto& book = books[index];
        std::map<std::wstring, std::wstring> renamed;
        for (const auto& id : book.ids) {
            CheckCancelled(cancel);
            if (used.insert(id.id).second) {
                if (plan && plan->renumberNotes && id.section) noteSources.emplace(id.id, sourceIndex(index));
                continue;
            }
            auto renamedId = L"fb2_" + std::to_wstring(index + 1) + L"_" + id.id;
            for (size_t suffix = 2; reserved.count(renamedId) || used.count(renamedId); ++suffix)
                renamedId = L"fb2_" + std::to_wstring(index + 1) + L"_" + id.id + L"_" + std::to_wstring(suffix);
            used.insert(renamedId);
            renamed.emplace(id.id, renamedId);
            id.attribute->nodeValue = _variant_t(renamedId.c_str());
            if (plan && plan->renumberNotes && id.section) noteSources.emplace(renamedId, sourceIndex(index));
            renamedIds.emplace(std::move(renamedId), id.id);
        }
        CheckStylesheetReferences(book, renamed, cancel, &styles.verify[index]);
        for (const auto& link : book.links) {
            CheckCancelled(cancel);
            try {
                book.Target(link);
            } catch (const Error& error) {
                throw Error{SourceLabel(sources[sourceIndex(index)]) + L": " + error.message};
            }
            const auto replacement = renamed.find(link.target);
            if (replacement != renamed.end())
                link.attribute->nodeValue = _variant_t((L"#" + replacement->second).c_str());
        }
        if (index == primaryIndex) primaryIds = std::move(renamed);
    }
    const auto document = NewOutputDocument();
    const auto& primary = books[primaryIndex];
    const auto root = document->appendChild(Import(document, primary.root, false));
    ImportedRootNodes primaryNodes;
    MergeStyles(document, root, books, primaryIndex, styles, styleLabels, primaryNodes, result);
    const auto description = AppendImport(document, root, primary.description);
    primaryNodes.description = description;
    const MergeCoverOptions coverOptions = plan ? plan->cover : MergeCoverOptions{};
    size_t mainCover = coverOptions.mode == CoverMode::Primary ? primaryIndex : NoSection;
    if (coverOptions.mode == CoverMode::OtherBook) {
        for (size_t index = 0; index < books.size(); ++index)
            if (sourceIndex(index) == coverOptions.source && books[index].info.hasCover) mainCover = index;
        if (mainCover == NoSection)
            throw Error{EngineText(L"cover_source_missing", L"Select an included book with a cover.")};
    }
    const auto coverComments = [](const Node& info) {
        const auto page = Child(info, L"coverpage");
        return page ? page->selectNodes(L".//comment()")->length : 0L;
    };
    std::vector<MetadataSource> metadataSources;
    metadataSources.reserve(books.size());
    for (size_t index = 0; index < books.size(); ++index) {
        const auto& book = books[index];
        const bool insert = coverOptions.otherCovers == OtherCoverMode::Insert;
        const long transferred = (index == mainCover || insert ? coverComments(book.titleInfo) : 0L) +
            (insert ? coverComments(Child(book.description, L"src-title-info")) : 0L);
        metadataSources.push_back({book.description, book.titleInfo, book.info.title, book.info.author,
            book.document->selectNodes(L"/comment()")->length + book.root->selectNodes(L"comment()")->length, transferred});
    }
    const auto mode = plan ? plan->metadata.annotation : AnnotationMode::Primary;
    MergeMetadataFields(document, description, metadataSources, primaryIndex, mode, &result);
    AddSourceBibliographies(document, description, metadataSources,
        plan ? plan->metadata.sourceBooks : SourceMetadataMode::None, result);
    ApplyAnnotation(document, description, metadataSources, primaryIndex, mode);
    if (plan) ApplyMetadataEdits(document, description, plan->metadata, primaryIds, coverOptions.mode == CoverMode::Primary);
    Node externalCover;
    const auto titleInfo = Child(description, L"title-info");
    if (plan && plan->metadata.sourceBooks != SourceMetadataMode::None) {
        ReplaceMetadata(titleInfo, L"translator", {});
        if (const auto original = Child(description, L"src-title-info")) ReplaceMetadata(original, L"translator", {});
        const auto info = Child(description, L"document-info");
        for (const auto tag : {L"src-url", L"src-ocr", L"program-used"})
            for (const auto& field : Children(info, tag))
                if (ContainsLocalPath(Text(field))) info->removeChild(field);
    }
    if (coverOptions.mode == CoverMode::OtherBook) {
        ReplaceMetadata(titleInfo, L"coverpage", {Import(document, Child(books[mainCover].titleInfo, L"coverpage"))});
    } else if (coverOptions.mode == CoverMode::None) {
        ReplaceMetadata(titleInfo, L"coverpage", {});
    } else if (coverOptions.mode == CoverMode::External) {
        if (!coverOptions.external || coverOptions.external->bytes.empty())
            throw Error{EngineText(L"cover_external_missing", L"Choose an external cover image.")};
        externalCover = BuildExternalCover(document, description, *coverOptions.external, reserved, used);
        result.externalCoverPath = coverOptions.external->path;
    }
    if (const auto title = Trim(titleOverride); !title.empty())
        SetContent(document, Child(Child(description, L"title-info"), L"book-title"), title);
    RefreshMetadata(document, description, false);

    EnterPhase(OperationPhase::Sections, progress, cancel);
    const auto body = AppendElement(document, root, L"body");
    const auto language = Text(Child(titleInfo, L"lang"));
    // The title-info language alone does not provide XML inheritance. Use it
    // on the body only when it is also the primary book's language.
    if (!language.empty() && language == primary.info.language)
        SetAttribute(document, body, L"xml:lang", language, XmlNamespace);
    primaryNodes.bodies.push_back(body);
    MergeGroups groups;
    std::set<std::wstring> otherCoverIds;
    for (size_t index = 0; index < books.size(); ++index) {
        CheckCancelled(cancel);
        const auto& book = books[index];
        std::vector<Node> pages;
        if (index != mainCover) {
            if (const auto page = Child(book.titleInfo, L"coverpage")) pages.push_back(page);
        }
        if (index != primaryIndex) {
            if (const auto page = Child(Child(book.description, L"src-title-info"), L"coverpage")) pages.push_back(page);
        }
        if (coverOptions.otherCovers != OtherCoverMode::Insert) {
            for (const auto& page : pages) {
                for (const auto& image : Children(page, L"image")) {
                    const auto href = Attribute(image, L"href", LinkNamespace);
                    if (!href.empty() && href.front() == L'#') otherCoverIds.insert(href.substr(1));
                }
            }
            pages.clear();
        }
        if (plan && plan->layout != MergeLayout::BookSections)
            MergeDirectBody(document, body, book, pages, groupedPaths[index], groups, cancel);
        else
            MergeBody(document, body, book, index, pages, cancel,
                plan ? Trim(plan->books[index].wrapperTitle) : std::wstring{});
        result.sectionCount += book.sectionCount;
        result.noteCount += book.info.noteCount;
    }
    EnterPhase(OperationPhase::Notes, progress, cancel);
    struct MergedAuxiliaryBody {
        Node output;
        Node original;
    };
    std::map<std::wstring, MergedAuxiliaryBody> auxiliaryBodies;
    for (const auto& book : books) {
        for (size_t index = 1; index < book.bodies.size(); ++index) {
            CheckCancelled(cancel);
            const auto& incoming = book.bodies[index];
            const auto name = AuxiliaryBodyName(incoming);
            if (!Fb2Quality::IsNoteBody(false, name)) {
                const auto added = AppendImport(document, root, incoming);
                PreserveBodyLanguage(document, added, incoming, book.info.language);
                if (&book == &primary) primaryNodes.bodies.push_back(added);
                continue;
            }
            const auto existing = auxiliaryBodies.find(name);
            if (existing != auxiliaryBodies.end()) {
                MergeAuxiliaryBody(document, existing->second.output, existing->second.original, incoming,
                    book.info.language, name, cancel);
                if (&book == &primary) primaryNodes.bodies.push_back(existing->second.output);
            } else {
                const auto added = AppendImport(document, root, incoming);
                if (Attribute(incoming, L"name") != name) SetAttribute(document, added, L"name", name);
                PreserveBodyLanguage(document, added, incoming, book.info.language);
                auxiliaryBodies.emplace(name, MergedAuxiliaryBody{added, incoming});
                if (&book == &primary) primaryNodes.bodies.push_back(added);
            }
        }
    }
    EnterPhase(OperationPhase::Images, progress, cancel);
    for (const auto& book : books) {
        for (Node node = book.root->firstChild; node; node = node->nextSibling) {
            CheckCancelled(cancel);
            if (Is(node, L"binary")) {
                const auto added = AppendImport(document, root, node);
                if (&book == &primary) primaryNodes.binaries.push_back(added);
            } else if (&book != &primary && node->nodeType == MSXML2::NODE_PROCESSING_INSTRUCTION) {
                AppendImport(document, root, node);
            }
        }
    }
    if (externalCover) root->appendChild(externalCover);
    CopyPrimaryRootComments(document, root, primary, primaryNodes, cancel);
    const Book output(document, cancel);
    if (plan && plan->renumberNotes) {
        try {
            result.noteNumbering = NumberMergedNotes(output, cancel);
        } catch (Error& error) {
            const auto source = noteSources.find(error.unsupportedNote);
            if (source != noteSources.end()) error.source = source->second;
            throw;
        }
    }
    std::set<std::wstring> keepCovers;
    if (coverOptions.otherCovers == OtherCoverMode::KeepBinary)
        keepCovers = std::move(otherCoverIds);
    else if (coverOptions.otherCovers == OtherCoverMode::DropUnused) {
        for (const auto& link : output.links) otherCoverIds.erase(link.target);
        std::map<std::wstring, std::wstring> candidates;
        for (const auto& id : otherCoverIds) candidates.emplace(id, id);
        VisitStyleReferences(output, candidates, cancel, [&](const std::wstring& id) { keepCovers.insert(id); });
        if (!keepCovers.empty()) {
            result.warnings.push_back(EngineText(L"keep_covers_for_styles",
                L"Cover images were kept because a stylesheet may reference them."));
        }
    }
    AccountForBinaries(output, renamedIds, keepCovers, plan && plan->deduplicateBinaries, result, cancel);
    result.auxiliaryBodyCount = output.bodies.size() - 1;
    result.document = document;
    return result;
}

std::wstring SplitTitle(const BookInfo& book, const SplitSelection& selection)
{
    if (selection.sections.empty() || selection.sections.front() >= book.outline.size())
        throw Error{EngineText(L"section_removed", L"The selected section no longer exists.")};
    if (const auto supplied = Trim(selection.title); !supplied.empty()) return supplied;
    const auto& outline = book.outline;
    size_t section = selection.sections.front();
    if (selection.context != SplitContext::NamesOnly) return outline[section].title;
    std::wstring title = outline[section].title;
    for (section = outline[section].parent; section != NoSection; section = outline[section].parent)
        title = outline[section].title + L" — " + title;
    return title;
}

namespace {
enum class SectionRetention { Omitted, Header, Shell, Content };

template<class ResolveLink>
std::set<size_t> CollectSplitUnits(const Book& book, const std::vector<size_t>& seeds,
    const Cancel& cancel, ResolveLink resolve, const std::set<size_t>& common = {})
{
    std::set<size_t> included, populatedBodies, emptyBodies;
    std::vector<size_t> pending;
    const auto include = [&](size_t unit) {
        if (common.count(unit) || !included.insert(unit).second) return;
        pending.push_back(unit);
        const auto& entry = book.units[unit];
        if (entry.kind == Unit::AuxiliaryBody && !populatedBodies.count(unit))
            emptyBodies.insert(unit);
        if (entry.kind == Unit::AuxiliarySection) {
            populatedBodies.insert(entry.parent);
            emptyBodies.erase(entry.parent);
        }
    };
    for (const auto unit : seeds) include(unit);
    while (!pending.empty()) {
        CheckCancelled(cancel);
        const auto unit = pending.back();
        pending.pop_back();
        for (const auto index : book.units[unit].links) {
            CheckCancelled(cancel);
            const auto target = resolve(book.links[index]);
            if (target == NoSection) continue;
            include(target);
            include(book.units[target].parent);
        }
        if (!pending.empty()) continue;
        // A link into an additional body header still requires a section for XSD.
        while (!emptyBodies.empty()) {
            const auto first = book.units[*emptyBodies.begin()].firstSection;
            if (!first) throw Error{EngineText(L"empty_aux_body", L"A linked additional body has no section.")};
            include(first);
        }
    }
    return included;
}

uint64_t SerializedUtf8Bytes(const Node& node)
{
    const _bstr_t xml = node->xml;
    if (xml.length() == 0) return 0;
    const int bytes = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, xml, -1, nullptr, 0, nullptr, nullptr);
    if (!bytes) throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));
    return static_cast<uint64_t>(bytes - 1);
}

uint64_t SplitBodyBytes(const Node& body, const Cancel& cancel)
{
    uint64_t bytes = SerializedUtf8Bytes(body->cloneNode(VARIANT_FALSE));
    for (Node child = body->firstChild; child; child = child->nextSibling) {
        CheckCancelled(cancel);
        if (!Is(child, L"section")) bytes += SerializedUtf8Bytes(child);
    }
    return bytes;
}

uint64_t SplitBinaryBytes(const Node& binary, const Cancel& cancel)
{
    uint64_t bytes = SerializedUtf8Bytes(binary->cloneNode(VARIANT_FALSE));
    VisitBinaryText(binary, cancel, [&](std::wstring_view text) { bytes += text.size(); });
    for (Node child = binary->firstChild; child; child = child->nextSibling) {
        CheckCancelled(cancel);
        if (child->nodeType != MSXML2::NODE_TEXT && child->nodeType != MSXML2::NODE_CDATA_SECTION)
            bytes += SerializedUtf8Bytes(child);
    }
    return bytes;
}

uint64_t SharedSplitBytes(const Book& book, const Cancel& cancel)
{
    uint64_t bytes = std::wstring_view(OutputDeclaration).size() + std::wstring_view(L"<?xml ?>\r\n").size() +
        SerializedUtf8Bytes(book.root->cloneNode(VARIANT_FALSE)) + SplitBodyBytes(book.main, cancel);
    for (Node child = book.document->firstChild; child; child = child->nextSibling) {
        CheckCancelled(cancel);
        if (child->nodeType != MSXML2::NODE_ELEMENT && !IsXmlDeclaration(child)) bytes += SerializedUtf8Bytes(child);
    }
    for (Node child = book.root->firstChild; child; child = child->nextSibling) {
        CheckCancelled(cancel);
        if (!Is(child, L"binary") && !Is(child, L"body")) bytes += SerializedUtf8Bytes(child);
    }
    return bytes;
}

void AppendFlattenedSection(const Book& book, size_t section, const Doc& document, const Node& body, const Cancel& cancel)
{
    const auto& outline = book.info.outline;
    const auto& node = book.outlineNodes[section];
    Node inheritedLanguage;
    for (size_t ancestor = outline[section].parent; ancestor != NoSection; ancestor = outline[ancestor].parent) {
        CheckCancelled(cancel);
        inheritedLanguage = AttributeNode(book.outlineNodes[ancestor], L"lang", XmlNamespace);
        if (inheritedLanguage) break;
    }
    std::vector<Node> comments;
    for (Node before = node->previousSibling; before; before = before->previousSibling) {
        CheckCancelled(cancel);
        if (before->nodeType == MSXML2::NODE_COMMENT || before->nodeType == MSXML2::NODE_PROCESSING_INSTRUCTION)
            comments.push_back(before);
        else if (before->nodeType != MSXML2::NODE_TEXT || !Trim(Text(before)).empty()) break;
    }
    for (auto before = comments.rbegin(); before != comments.rend(); ++before) AppendImport(document, body, *before);
    const auto copy = AppendImport(document, body, node);
    if (inheritedLanguage && !AttributeNode(copy, L"lang", XmlNamespace))
        SetAttribute(document, copy, L"xml:lang", Text(inheritedLanguage), XmlNamespace);
}

struct SplitScope
{
    std::vector<bool> roots;
    std::vector<SectionRetention> retained;
    std::set<size_t> units;
    std::vector<size_t> conflicts;

    bool Contains(const Identity& target) const
    {
        if (target.outline == NoSection) return true;
        const auto state = retained[target.outline];
        return state == SectionRetention::Content || state == SectionRetention::Header ||
            (state == SectionRetention::Shell && target.section);
    }
};

bool FlattenSplit(SplitContext context)
{
    return context == SplitContext::NamesOnly || context == SplitContext::Standalone;
}

std::vector<Node> SplitCovers(const Node& description)
{
    std::vector<Node> covers;
    for (const auto& info : {Child(description, L"title-info"), Child(description, L"src-title-info")}) {
        auto entries = Children(info, L"coverpage");
        covers.insert(covers.end(), entries.begin(), entries.end());
    }
    return covers;
}

bool IsSplitCoverLink(const Link& link, const std::vector<Node>& covers)
{
    if (covers.empty() || !link.image || link.unit != 0) return false;
    const Node parent = link.element->parentNode;
    return std::find(covers.begin(), covers.end(), parent) != covers.end();
}

Node ResettableSplitHistory(const Book& book)
{
    const auto history = Child(Child(book.description, L"document-info"), L"history");
    return CanResetSplitHistory(history) ? history : Node{};
}

bool IsSplitHistoryLink(const Link& link, const Node& oldHistory)
{
    if (!oldHistory || link.unit != 0) return false;
    for (Node parent = link.element->parentNode; parent; parent = parent->parentNode)
        if (parent == oldHistory) return true;
    return false;
}

SplitScope GetSplitScope(const Book& book, const SplitSelection& selection, const std::set<size_t>& styleUnits, const Cancel& cancel)
{
    if (selection.sections.empty())
        throw Error{EngineText(L"section_removed", L"The selected section no longer exists.")};
    const auto& outline = book.info.outline;
    SplitScope scope;
    scope.roots.resize(outline.size());
    auto& roots = scope.roots;
    std::vector<bool> ancestors(outline.size());
    for (const auto section : selection.sections) {
        if (section >= outline.size()) throw Error{EngineText(L"section_removed", L"The selected section no longer exists.")};
        if (roots[section])
            throw Error{EngineText(L"split_overlap", L"Select each section once and avoid selecting a section with one of its descendants.")};
        roots[section] = true;
    }
    auto& retained = scope.retained;
    retained.resize(outline.size(), SectionRetention::Omitted);
    for (size_t section = 0; section < outline.size(); ++section) {
        CheckCancelled(cancel);
        const auto parent = outline[section].parent;
        const bool insideSelection = parent != NoSection && retained[parent] == SectionRetention::Content;
        if (insideSelection && roots[section])
            throw Error{EngineText(L"split_overlap", L"Select each section once and avoid selecting a section with one of its descendants.")};
        if (insideSelection || roots[section]) retained[section] = SectionRetention::Content;
        if (!roots[section]) continue;
        for (size_t ancestor = parent; ancestor != NoSection && !ancestors[ancestor]; ancestor = outline[ancestor].parent)
            ancestors[ancestor] = true;
    }
    if (!FlattenSplit(selection.context))
        for (size_t section = 0; section < outline.size(); ++section)
            if (ancestors[section]) retained[section] = selection.context == SplitContext::Parents ? SectionRetention::Header : SectionRetention::Shell;

    std::map<std::wstring, std::wstring> removedContext;
    for (const auto& id : book.ids)
        if (id.outline != NoSection && ancestors[id.outline] && !scope.Contains(id)) removedContext.emplace(id.id, id.id);
    VisitStyleReferences(book, removedContext, cancel, [&](const std::wstring& id) {
        throw Error{EngineText(L"split_style_context", L"A stylesheet may depend on the omitted parent context via #%s.", id)};
    });
    std::vector<size_t> seeds{0};
    for (const auto section : selection.sections) seeds.push_back(book.outlineUnits[section]);
    seeds.insert(seeds.end(), styleUnits.begin(), styleUnits.end());
    const auto omittedCovers = selection.keepCover ? std::vector<Node>{} : SplitCovers(book.description);
    const auto oldHistory = ResettableSplitHistory(book);
    scope.units = CollectSplitUnits(book, seeds, cancel, [&](const Link& link) {
        if (IsSplitCoverLink(link, omittedCovers) || IsSplitHistoryLink(link, oldHistory)) return NoSection;
        if (link.outline != NoSection && retained[link.outline] != SectionRetention::Content &&
            retained[link.outline] != SectionRetention::Header) return NoSection;
        const auto& target = book.Target(link);
        if (!scope.Contains(target)) {
            scope.conflicts.push_back(static_cast<size_t>(&link - book.links.data()));
            return NoSection;
        }
        return target.unit;
    });
    return scope;
}

std::wstring SplitLinkDescription(const Book& book, const std::wstring& partTitle, const Link& link)
{
    const auto& outline = book.info.outline;
    const auto& target = book.Target(link);
    const auto& origin = link.outline == NoSection ? partTitle : outline[link.outline].title;
    return EngineText(L"cross_link", L"“%s” links to “%s” via #%s.", origin, outline[target.outline].title, link.target);
}

bool CanUnlink(const Link& link)
{
    if (link.note || link.image || !Is(link.element, L"a")) return false;
    const auto attributes = link.element->attributes;
    for (long index = 0; index < attributes->length; ++index) {
        const auto attribute = attributes->item[index];
        const auto space = String(attribute->namespaceURI);
        const auto name = String(attribute->baseName);
        if (space == LinkNamespace && (name == L"href" || name == L"type")) continue;
        if (space.empty() && name == L"type") continue;
        if (space == L"http://www.w3.org/2000/xmlns/") continue;
        return false;
    }
    return true;
}

std::wstring UnlinkWarning(const Book& book, const std::wstring& title, const Link& link)
{
    return EngineText(L"split_link_removed", L"Link removed: %s", SplitLinkDescription(book, title, link));
}

struct IndexedSplitSource
{
    const Book book;
    std::vector<size_t> subtreeEnd, rootUnits;
    std::set<size_t> styles;

    IndexedSplitSource(const Source& source, const Cancel& cancel)
        : book(ReadBook(source, cancel, true)), subtreeEnd(book.info.outline.size())
    {
        for (size_t end = subtreeEnd.size(); end > 0; --end) {
            CheckCancelled(cancel);
            const auto section = end - 1;
            auto& boundary = subtreeEnd[section];
            boundary = (std::max)(boundary, end);
            const auto parent = book.info.outline[section].parent;
            if (parent != NoSection) subtreeEnd[parent] = (std::max)(subtreeEnd[parent], boundary);
        }
        for (size_t index = 1; index < book.units.size(); ++index) {
            CheckCancelled(cancel);
            const auto kind = book.units[index].kind;
            if (kind == Unit::AuxiliaryBody || kind == Unit::Binary) rootUnits.push_back(index);
        }
        KeepStyledBinaries(book, styles, cancel);
    }
};

void AppendSplitMain(const IndexedSplitSource& source, const SplitScope& scope, bool flatten,
    const Doc& document, const Node& root, const Cancel& cancel)
{
    const auto& book = source.book;
    const auto main = root->appendChild(Import(document, book.main, false));
    struct Frame {
        Node child, destination;
        bool shell;
    };
    std::vector<Frame> frames{{book.main->firstChild, main, false}};
    size_t section = 0;
    while (!frames.empty()) {
        CheckCancelled(cancel);
        auto& frame = frames.back();
        const auto node = frame.child;
        if (!node) {
            frames.pop_back();
            continue;
        }
        frame.child = node->nextSibling;
        if (!Is(node, L"section")) {
            if (!frame.shell || node->nodeType != MSXML2::NODE_ELEMENT)
                AppendImport(document, frame.destination, node);
            continue;
        }
        if (section >= book.outlineNodes.size() || node != book.outlineNodes[section])
            throw _com_error(E_UNEXPECTED);
        const auto boundary = source.subtreeEnd[section];
        switch (scope.retained[section]) {
        case SectionRetention::Content:
            AppendImport(document, frame.destination, node);
            section = boundary;
            break;
        case SectionRetention::Omitted:
            if (flatten) {
                while (++section < boundary) {
                    CheckCancelled(cancel);
                    if (scope.roots[section]) {
                        AppendFlattenedSection(book, section, document, main, cancel);
                        section = source.subtreeEnd[section] - 1;
                    }
                }
            }
            section = boundary;
            break;
        case SectionRetention::Header:
        case SectionRetention::Shell:
        {
            const bool shell = scope.retained[section] == SectionRetention::Shell;
            const auto parent = frame.destination->appendChild(Import(document, node, false));
            frames.push_back({node->firstChild, parent, shell});
            ++section;
            break;
        }
        }
    }
    if (section != book.outlineNodes.size()) throw _com_error(E_UNEXPECTED);
}

Doc ProjectSplit(const IndexedSplitSource& source, const SplitScope& scope, bool flatten, const Cancel& cancel,
    const OperationProgress& progress)
{
    const auto& book = source.book;
    const auto document = NewOutputDocument();
    const Node documentNode(document);
    Node root;
    for (Node child = book.document->firstChild; child; child = child->nextSibling) {
        CheckCancelled(cancel);
        if (child == book.root) root = documentNode->appendChild(Import(document, child, false));
        else if (!IsXmlDeclaration(child)) AppendImport(document, documentNode, child);
    }
    if (!root) throw _com_error(E_UNEXPECTED);

    size_t nextRootUnit = 0;
    bool notes = false, images = false;
    for (Node child = book.root->firstChild; child; child = child->nextSibling) {
        CheckCancelled(cancel);
        if (child == book.main) {
            EnterPhase(OperationPhase::Sections, progress, cancel);
            AppendSplitMain(source, scope, flatten, document, root, cancel);
            continue;
        }
        if (nextRootUnit == source.rootUnits.size() || child != book.units[source.rootUnits[nextRootUnit]].root) {
            AppendImport(document, root, child);
            continue;
        }
        const size_t index = source.rootUnits[nextRootUnit++];
        if (!scope.units.count(index)) continue;
        if (book.units[index].kind == Unit::Binary) {
            if (!images) EnterPhase(OperationPhase::Images, progress, cancel);
            images = true;
            AppendImport(document, root, child);
            continue;
        }
        if (!notes) EnterPhase(OperationPhase::Notes, progress, cancel);
        notes = true;
        const auto body = root->appendChild(Import(document, child, false));
        size_t section = index + 1;
        for (Node node = child->firstChild; node; node = node->nextSibling) {
            CheckCancelled(cancel);
            if (Is(node, L"section")) {
                if (section >= book.units.size() || book.units[section].root != node) throw _com_error(E_UNEXPECTED);
                if (!scope.units.count(section++)) continue;
            }
            AppendImport(document, body, node);
        }
    }
    if (nextRootUnit != source.rootUnits.size()) throw _com_error(E_UNEXPECTED);
    return document;
}

Result SplitBook(const IndexedSplitSource& source, const SplitSelection& selection, const Cancel& cancel,
    const OperationProgress& progress = {})
{
    EnterPhase(OperationPhase::Structure, progress, cancel);
    const auto& book = source.book;
    const auto titleText = SplitTitle(book.info, selection);
    const auto scope = GetSplitScope(book, selection, source.styles, cancel);
    Result result;
    if (selection.unlink.empty() && !scope.conflicts.empty()) {
        std::wstring diagnostics;
        for (const auto index : scope.conflicts) {
            CheckCancelled(cancel);
            if (!diagnostics.empty()) diagnostics += L"\r\n";
            diagnostics += SplitLinkDescription(book, titleText, book.links[index]);
        }
        throw Error{std::move(diagnostics)};
    }
    const auto stale = [] { return Error{EngineText(L"split_unlink_stale", L"The conflicts changed. Review the links again.")}; };
    if (selection.unlink.size() != scope.conflicts.size()) throw stale();
    std::map<std::wstring, size_t> removals;
    for (size_t position = 0; position < scope.conflicts.size(); ++position) {
        CheckCancelled(cancel);
        const auto index = scope.conflicts[position];
        const auto& [approvedIndex, approvedXml] = selection.unlink[position];
        const auto& link = book.links[index];
        if (approvedIndex != index || approvedXml != String(link.element->xml)) throw stale();
        if (!CanUnlink(link))
            throw Error{EngineText(L"split_unlink_unsupported", L"This link cannot safely be removed: %s",
                SplitLinkDescription(book, titleText, link))};
        ++removals[link.target];
        result.warnings.push_back(UnlinkWarning(book, titleText, link));
    }

    const auto document = ProjectSplit(source, scope, FlattenSplit(selection.context), cancel, progress);
    const auto description = Child(document->documentElement, L"description");
    if (!selection.keepCover)
        for (const auto& page : SplitCovers(description)) page->parentNode->removeChild(page);
    const auto title = Child(Child(description, L"title-info"), L"book-title");
    if (!title) throw Error{EngineText(L"no_title_field", L"The selected metadata has no book-title element.")};
    SetContent(document, title, titleText);
    RefreshMetadata(document, description, true);
    EnterPhase(OperationPhase::Validate, progress, cancel);
    const Book output(document, cancel);
    for (const auto& link : output.links) {
        CheckCancelled(cancel);
        const auto removed = removals.find(link.target);
        if (removed == removals.end() || output.idIndex.count(link.target)) {
            output.Target(link);
            continue;
        }
        if (!CanUnlink(link)) throw stale();
        const Node parent = link.element->parentNode;
        while (const Node child = link.element->firstChild) {
            CheckCancelled(cancel);
            Insert(parent, child, link.element);
        }
        parent->removeChild(link.element);
        if (--removed->second == 0) removals.erase(removed);
    }
    if (!removals.empty()) throw stale();
    result.document = document;
    result.sectionCount = output.sectionCount;
    result.noteCount = output.info.noteCount;
    result.imageCount = output.info.imageCount;
    result.auxiliaryBodyCount = output.bodies.size() - 1;
    return result;
}
}

struct SplitOperation::State
{
    const IndexedSplitSource source;
    const std::vector<SplitSelection> selections;

    State(const Source& input, std::vector<SplitSelection> parts, const Cancel& cancel)
        : source(input, cancel), selections(std::move(parts)) {}
};

SplitOperation::SplitOperation(const Source& source, std::vector<SplitSelection> selections, const Cancel& cancel)
    : state(std::make_unique<State>(source, std::move(selections), cancel)) {}

SplitOperation::~SplitOperation() = default;

Result SplitOperation::BuildPart(size_t index, const Cancel& cancel, const OperationProgress& progress) const
{
    if (index >= state->selections.size()) throw _com_error(E_INVALIDARG);
    return SplitBook(state->source, state->selections[index], cancel, progress);
}

Result Split(const Source& source, size_t sectionIndex, const Cancel& cancel)
{
    const IndexedSplitSource indexed(source, cancel);
    const auto& book = indexed.book;
    if (sectionIndex >= book.parts.size())
        throw Error{EngineText(L"section_removed", L"The selected section no longer exists.")};
    const auto unit = book.parts[sectionIndex];
    const auto section = static_cast<size_t>(std::find(book.outlineUnits.begin(), book.outlineUnits.end(), unit) - book.outlineUnits.begin());
    return SplitBook(indexed, {{section}, SplitContext::Parents, {}}, cancel);
}

Result Split(const Source& source, const SplitSelection& selection, const Cancel& cancel)
{
    return SplitOperation(source, {selection}, cancel).BuildPart(0, cancel);
}

namespace {
void CountSplitLinkConflicts(SplitLinkInspection& inspection, const BookInfo& book,
    const SplitSelection& part, size_t index, size_t conflicts)
{
    if (!conflicts) return;
    inspection.conflicts += conflicts;
    inspection.affected.push_back(std::to_wstring(index + 1) + L". " + SplitTitle(book, part));
}

SplitLinkInspection InspectSplitLinkScopes(const Book& book, const std::vector<SplitSelection>& parts,
    const std::set<size_t>& styleUnits, const Cancel& cancel)
{
    SplitLinkInspection inspection;
    for (size_t index = 0; index < parts.size(); ++index) {
        const auto& part = parts[index];
        const auto scope = GetSplitScope(book, part, styleUnits, cancel);
        CountSplitLinkConflicts(inspection, book.info, part, index, scope.conflicts.size());
    }
    return inspection;
}
}

SplitLinkInspection InspectSplitLinks(const Source& source, const std::vector<SplitSelection>& parts,
    const Cancel& cancel)
{
    const auto book = ReadBook(source, cancel, true);
    std::set<size_t> styleUnits;
    KeepStyledBinaries(book, styleUnits, cancel);
    return InspectSplitLinkScopes(book, parts, styleUnits, cancel);
}

SplitLinkAdjustment AdjustSplitLinks(const Source& source, std::vector<SplitSelection> parts,
    SplitLinkAction action, const Cancel& cancel, const OperationProgress& progress,
    SplitLinkInspection* inspection)
{
    if (inspection) *inspection = {};
    if (parts.empty()) return {};
    EnterPhase(OperationPhase::Analyze, progress, cancel);
    const auto book = ReadBook(source, cancel, true);
    EnterPhase(OperationPhase::Structure, progress, cancel);
    std::set<size_t> styleUnits;
    KeepStyledBinaries(book, styleUnits, cancel);
    if (action == SplitLinkAction::Exclude) {
        std::vector<std::wstring> excluded;
        size_t ordinal = 0;
        parts.erase(std::remove_if(parts.begin(), parts.end(), [&](const SplitSelection& part) {
            ++ordinal;
            const auto scope = GetSplitScope(book, part, styleUnits, cancel);
            if (inspection) CountSplitLinkConflicts(*inspection, book.info, part, ordinal - 1, scope.conflicts.size());
            if (scope.conflicts.empty()) return false;
            excluded.push_back(std::to_wstring(ordinal) + L". " + SplitTitle(book.info, part));
            return true;
        }), parts.end());
        return {std::move(parts), {}, std::move(excluded)};
    }
    if (action == SplitLinkAction::Unlink) {
        std::vector<std::wstring> descriptions;
        for (size_t ordinal = 0; ordinal < parts.size(); ++ordinal) {
            auto& part = parts[ordinal];
            part.unlink.clear();
            const auto scope = GetSplitScope(book, part, styleUnits, cancel);
            if (inspection) CountSplitLinkConflicts(*inspection, book.info, part, ordinal, scope.conflicts.size());
            if (scope.conflicts.empty()) continue;
            const auto title = SplitTitle(book.info, part);
            for (const auto index : scope.conflicts) {
                CheckCancelled(cancel);
                const auto& link = book.links[index];
                if (!CanUnlink(link))
                    throw Error{EngineText(L"split_unlink_unsupported", L"This link cannot safely be removed: %s",
                        SplitLinkDescription(book, title, link))};
                part.unlink.push_back({index, String(link.element->xml)});
                auto description = SplitLinkDescription(book, title, link);
                if (const auto label = DisplayText(link.element); !label.empty()) description += L" «" + label + L"»";
                descriptions.push_back(std::move(description));
            }
        }
        return {std::move(parts), std::move(descriptions)};
    }

    const auto& outline = book.info.outline;
    std::vector<size_t> owners(outline.size(), NoSection);
    for (size_t part = 0; part < parts.size(); ++part)
        for (const auto section : parts[part].sections) {
            CheckCancelled(cancel);
            if (section >= outline.size())
                throw Error{EngineText(L"section_removed", L"The selected section no longer exists.")};
            if (owners[section] != NoSection)
                throw Error{EngineText(L"split_overlap", L"Select each section once and avoid selecting a section with one of its descendants.")};
            owners[section] = part;
        }
    for (size_t section = 0; section < outline.size(); ++section) {
        CheckCancelled(cancel);
        const auto parent = outline[section].parent;
        if (parent == NoSection || owners[parent] == NoSection) continue;
        if (owners[section] != NoSection)
            throw Error{EngineText(L"split_overlap", L"Select each section once and avoid selecting a section with one of its descendants.")};
        owners[section] = owners[parent];
    }

    // Keep original part positions stable while finding transitive conflicts.
    // Combining changes the scope and can expose additional retained links.
    for (size_t part = 0; part < parts.size();) {
        CheckCancelled(cancel);
        if (parts[part].sections.empty()) {
            ++part;
            continue;
        }
        size_t linked = NoSection;
        const auto scope = GetSplitScope(book, parts[part], styleUnits, cancel);
        for (const auto index : scope.conflicts) {
            const size_t other = owners[book.Target(book.links[index]).outline];
            if (other != NoSection && other != part && parts[other].context == parts[part].context) {
                linked = other;
                break;
            }
        }
        if (linked == NoSection) {
            ++part;
            continue;
        }
        const auto earlier = (std::min)(part, linked);
        const auto later = (std::max)(part, linked);
        auto& retained = parts[earlier];
        auto& absorbed = parts[later];
        if (retained.title.empty()) retained.title = SplitTitle(book.info, retained);
        retained.sections.insert(retained.sections.end(), absorbed.sections.begin(), absorbed.sections.end());
        std::sort(retained.sections.begin(), retained.sections.end());
        absorbed.sections.clear();
        for (auto& owner : owners) {
            CheckCancelled(cancel);
            if (owner == later) owner = earlier;
        }
        part = earlier;
    }
    parts.erase(std::remove_if(parts.begin(), parts.end(), [](const SplitSelection& part) {
        return part.sections.empty();
    }), parts.end());
    if (inspection) *inspection = InspectSplitLinkScopes(book, parts, styleUnits, cancel);
    return {std::move(parts), {}};
}

std::vector<SizedSplitPart> PlanSplitBySize(const Source& source, uint64_t targetBytes, const Cancel& cancel, SplitCoverMode cover,
    const OperationProgress& progress)
{
    if (!targetBytes) throw _com_error(E_INVALIDARG);
    EnterPhase(OperationPhase::Analyze, progress, cancel);
    const auto book = ReadBook(source, cancel, true);
    EnterPhase(OperationPhase::Structure, progress, cancel);
    const auto count = book.parts.size();
    std::vector<size_t> topSections;
    topSections.reserve(count);
    for (size_t index = 0; index < book.info.outline.size(); ++index)
        if (book.info.outline[index].parent == NoSection) topSections.push_back(index);

    std::set<size_t> styleUnits;
    KeepStyledBinaries(book, styleUnits, cancel);
    std::vector<size_t> sharedSeeds{0};
    sharedSeeds.insert(sharedSeeds.end(), styleUnits.begin(), styleUnits.end());
    const auto covers = cover == SplitCoverMode::FirstPart ? SplitCovers(book.description) : std::vector<Node>{};
    const auto oldHistory = ResettableSplitHistory(book);
    std::set<size_t> firstCoverUnits;
    bool sharedNeedsMain = false;
    const auto shared = CollectSplitUnits(book, sharedSeeds, cancel, [&](const Link& link) {
        if (IsSplitHistoryLink(link, oldHistory)) return NoSection;
        const auto unit = book.Target(link).unit;
        if (IsSplitCoverLink(link, covers)) {
            firstCoverUnits.insert(unit);
            return NoSection;
        }
        if (book.units[unit].kind != Unit::MainSection) return unit;
        sharedNeedsMain = true;
        return NoSection;
    });
    std::vector<size_t> rangeEnd(count);
    for (size_t index = 0; index < count; ++index) rangeEnd[index] = index;
    // A reference from content included in every output forces one part. Other
    // references forbid boundaries between the linked top-level sections.
    if (sharedNeedsMain) rangeEnd.front() = count - 1;
    std::vector<std::set<size_t>> footprints;
    footprints.reserve(count);
    for (size_t index = 0; index < count; ++index) {
        footprints.push_back(CollectSplitUnits(book, {book.parts[index]}, cancel, [&](const Link& link) {
            const auto target = book.Target(link).unit;
            const auto& unit = book.units[target];
            if (unit.kind != Unit::MainSection) return target;
            const auto first = (std::min)(index, unit.sectionIndex);
            rangeEnd[first] = (std::max)(rangeEnd[first], (std::max)(index, unit.sectionIndex));
            return NoSection;
        }, shared));
    }

    std::vector<uint64_t> unitBytes(book.units.size());
    const auto weight = [&](size_t unit) {
        CheckCancelled(cancel);
        const auto& entry = book.units[unit];
        auto& bytes = unitBytes[unit];
        if (!bytes) {
            if (entry.kind == Unit::AuxiliaryBody) bytes = SplitBodyBytes(entry.root, cancel);
            else if (entry.kind == Unit::Binary) bytes = SplitBinaryBytes(entry.root, cancel);
            else bytes = SerializedUtf8Bytes(entry.root);
        }
        return bytes;
    };
    uint64_t fixedBytes = SharedSplitBytes(book, cancel);
    if (oldHistory) {
        for (Node child = oldHistory->firstChild; child; child = child->nextSibling) {
            CheckCancelled(cancel);
            if (child->nodeType == MSXML2::NODE_ELEMENT) {
                const auto bytes = SerializedUtf8Bytes(child);
                fixedBytes -= (std::min)(fixedBytes, bytes);
            }
        }
    }
    fixedBytes += 80; // A new history entry and refreshed document metadata.
    for (const auto unit : shared)
        if (unit) fixedBytes += weight(unit);

    uint64_t firstBytes = fixedBytes;
    for (const auto& page : covers) {
        const auto bytes = SerializedUtf8Bytes(page);
        fixedBytes -= (std::min)(fixedBytes, bytes);
    }
    for (const auto unit : shared) firstCoverUnits.erase(unit);
    for (const auto unit : firstCoverUnits) firstBytes += weight(unit);
    std::vector<SizedSplitPart> parts;
    SizedSplitPart current{{}, firstBytes, false};
    std::set<size_t> inPart = std::move(firstCoverUnits);
    const auto finish = [&] {
        current.exceedsTarget = current.estimatedBytes > targetBytes;
        parts.push_back(std::move(current));
        current = {{}, fixedBytes, false};
        current.selection.keepCover = cover == SplitCoverMode::EveryPart;
        inPart.clear();
    };
    for (size_t first = 0; first < count;) {
        CheckCancelled(cancel);
        size_t last = rangeEnd[first];
        std::set<size_t> block;
        for (size_t index = first; index <= last; ++index) {
            CheckCancelled(cancel);
            last = (std::max)(last, rangeEnd[index]);
            block.merge(footprints[index]);
        }
        uint64_t blockBytes = 0, addedBytes = 0;
        for (const auto unit : block) {
            const auto bytes = weight(unit);
            blockBytes += bytes;
            if (!inPart.count(unit)) addedBytes += bytes;
        }
        if (!current.selection.sections.empty() && current.estimatedBytes + addedBytes > targetBytes) {
            finish();
            addedBytes = blockBytes;
        }
        current.estimatedBytes += addedBytes;
        inPart.merge(block);
        current.selection.sections.insert(current.selection.sections.end(), topSections.begin() + first,
            topSections.begin() + last + 1);
        if (current.estimatedBytes > targetBytes) finish();
        first = last + 1;
    }
    if (!current.selection.sections.empty()) finish();
    return parts;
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
    return HashBase64([&](auto visit) { visit(std::wstring_view(base64)); }, {});
}

}
