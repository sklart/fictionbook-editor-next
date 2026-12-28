#include "PrintDocument.h"

#include <atlbase.h>
#include <atlcomcli.h>
#include <msxml6.h>

#include <new>
#include <string_view>
#include <utility>

namespace FbePrint {
namespace {

constexpr std::wstring_view Fb2Namespace = L"http://www.gribuser.ru/xml/fictionbook/2.0";
constexpr std::wstring_view XmlnsNamespace = L"http://www.w3.org/2000/xmlns/";
constexpr std::wstring_view XlinkNamespace = L"http://www.w3.org/1999/xlink";
constexpr std::wstring_view XmlNamespace = L"http://www.w3.org/XML/1998/namespace";

using Kind = PrintNodeKind;
using Status = DocumentStatus;

class RestorePosition {
public:
    RestorePosition(IStream& stream, ULARGE_INTEGER position) : stream_(stream), position_(position) {}
    ~RestorePosition()
    {
        LARGE_INTEGER move{};
        move.QuadPart = static_cast<LONGLONG>(position_.QuadPart);
        stream_.Seek(move, STREAM_SEEK_SET, nullptr);
    }

    RestorePosition(const RestorePosition&) = delete;
    RestorePosition& operator=(const RestorePosition&) = delete;

private:
    IStream& stream_;
    ULARGE_INTEGER position_;
};

std::wstring_view View(const ATL::CComBSTR& value)
{
    return value.m_str ? std::wstring_view(value.m_str, value.Length()) : std::wstring_view{};
}

bool XmlTextIsWhitespace(std::wstring_view text)
{
    return text.find_first_not_of(L" \t\r\n") == std::wstring_view::npos;
}

Kind Classify(std::wstring_view name)
{
    static constexpr struct {
        std::wstring_view name;
        Kind kind;
    } known[]{
        {L"FictionBook", Kind::Book}, {L"description", Kind::Description}, {L"body", Kind::Body},
        {L"section", Kind::Section}, {L"title", Kind::Title}, {L"subtitle", Kind::Subtitle},
        {L"p", Kind::Paragraph}, {L"empty-line", Kind::BlankLine}, {L"poem", Kind::Poem},
        {L"stanza", Kind::Stanza}, {L"v", Kind::Verse}, {L"cite", Kind::Cite},
        {L"epigraph", Kind::Epigraph}, {L"text-author", Kind::TextAuthor}, {L"date", Kind::Date},
        {L"annotation", Kind::Annotation}, {L"strong", Kind::Strong}, {L"emphasis", Kind::Emphasis},
        {L"strikethrough", Kind::Strike}, {L"sub", Kind::Subscript}, {L"sup", Kind::Superscript},
        {L"code", Kind::Code}, {L"style", Kind::Style}, {L"a", Kind::Link}, {L"image", Kind::Image},
        {L"table", Kind::Table}, {L"tr", Kind::Row}, {L"th", Kind::HeaderCell}, {L"td", Kind::Cell},
        {L"binary", Kind::Binary}, {L"stylesheet", Kind::Stylesheet},
    };
    for (const auto& entry : known)
        if (name == entry.name)
            return entry.kind;
    return Kind::Metadata;
}

bool IsTextContainer(Kind kind)
{
    switch (kind) {
    case Kind::Metadata: case Kind::Paragraph: case Kind::Subtitle: case Kind::Verse:
    case Kind::TextAuthor: case Kind::Date: case Kind::Strong: case Kind::Emphasis: case Kind::Strike:
    case Kind::Subscript: case Kind::Superscript: case Kind::Code: case Kind::Style:
    case Kind::Link: case Kind::HeaderCell: case Kind::Cell: case Kind::Binary:
    case Kind::Stylesheet:
        return true;
    default:
        return false;
    }
}

Status ReadAttributes(IXMLDOMNode& node, PrintNode& output, std::size_t& remaining)
{
    ATL::CComPtr<IXMLDOMNamedNodeMap> attributes;
    if (FAILED(node.get_attributes(&attributes)))
        return Status::InvalidXml;
    if (!attributes)
        return Status::Ok;
    long count = 0;
    if (FAILED(attributes->get_length(&count)))
        return Status::InvalidXml;
    for (long i = 0; i < count; ++i) {
        ATL::CComPtr<IXMLDOMNode> item;
        ATL::CComBSTR name, ns;
        ATL::CComVariant value;
        if (FAILED(attributes->get_item(i, &item)) || !item ||
            FAILED(item->get_baseName(&name)) || FAILED(item->get_namespaceURI(&ns)) ||
            FAILED(item->get_nodeValue(&value)) || value.vt != VT_BSTR)
            return Status::InvalidXml;
        if (View(ns) == XmlnsNamespace)
            continue;
        if (!View(ns).empty() && View(ns) != XlinkNamespace && View(ns) != XmlNamespace)
            return Status::UnsupportedElement;
        if (!remaining)
            return Status::SizeLimit;
        --remaining;
        const auto text = value.bstrVal ?
            std::wstring(value.bstrVal, ::SysStringLen(value.bstrVal)) : std::wstring{};
        output.attributes.push_back({std::wstring(View(name)), std::wstring(View(ns)), text});
    }
    return Status::Ok;
}

Status ReadChildren(IXMLDOMNode& node, PrintNode& output, bool inMetadata,
    std::size_t& remaining, const std::function<bool()>& cancelled);

Status ReadElement(IXMLDOMNode& node, bool inMetadata, PrintNode& output, std::size_t& remaining,
    const std::function<bool()>& cancelled)
{
    ATL::CComBSTR name, ns;
    if (FAILED(node.get_baseName(&name)) || FAILED(node.get_namespaceURI(&ns)))
        return Status::InvalidXml;
    if (View(ns) != Fb2Namespace)
        return Status::UnsupportedElement;
    const auto kind = Classify(View(name));
    if (kind == Kind::Metadata && !inMetadata)
        return Status::UnsupportedElement;
    output.kind = kind;
    output.name = View(name);
    const auto status = ReadAttributes(node, output, remaining);
    if (status != Status::Ok)
        return status;
    return ReadChildren(node, output, inMetadata || kind == Kind::Description, remaining, cancelled);
}

Status ReadChildren(IXMLDOMNode& node, PrintNode& output, bool inMetadata,
    std::size_t& remaining, const std::function<bool()>& cancelled)
{
    ATL::CComPtr<IXMLDOMNode> child;
    if (FAILED(node.get_firstChild(&child)))
        return Status::InvalidXml;
    while (child) {
        if (cancelled && cancelled())
            return Status::Cancelled;
        if (!remaining)
            return Status::SizeLimit;
        --remaining;
        DOMNodeType type{};
        if (FAILED(child->get_nodeType(&type)))
            return Status::InvalidXml;
        if (type == NODE_ELEMENT) {
            PrintNode entry{};
            const auto status = ReadElement(*child, inMetadata, entry, remaining, cancelled);
            if (status != Status::Ok)
                return status;
            output.children.push_back(std::move(entry));
        } else if (type == NODE_TEXT || type == NODE_CDATA_SECTION) {
            ATL::CComVariant value;
            if (FAILED(child->get_nodeValue(&value)) || value.vt != VT_BSTR)
                return Status::InvalidXml;
            const std::wstring_view text = value.bstrVal ?
                std::wstring_view(value.bstrVal, ::SysStringLen(value.bstrVal)) : std::wstring_view{};
            if (IsTextContainer(output.kind))
                output.children.push_back({Kind::Text, {}, std::wstring(text), {}, {}});
            else if (!XmlTextIsWhitespace(text))
                return Status::InvalidXml;
        } else if (type != NODE_COMMENT && type != NODE_PROCESSING_INSTRUCTION) {
            return Status::UnsupportedElement;
        }
        ATL::CComPtr<IXMLDOMNode> next;
        if (FAILED(child->get_nextSibling(&next)))
            return Status::InvalidXml;
        child = std::move(next);
    }
    return Status::Ok;
}

bool ValidBookRoot(const PrintNode& root)
{
    if (root.kind != Kind::Book)
        return false;
    std::size_t next = 0;
    const auto skip = [&](Kind kind) {
        const auto start = next;
        while (next < root.children.size() && root.children[next].kind == kind)
            ++next;
        return next - start;
    };
    skip(Kind::Stylesheet);
    if (skip(Kind::Description) != 1 || skip(Kind::Body) == 0)
        return false;
    skip(Kind::Binary);
    return next == root.children.size();
}

}

DocumentResult ReadPrintDocument(IStream* snapshot, const DocumentLimits& limits,
    const std::function<bool()>& cancelled)
try {
    if (!snapshot)
        return {Status::InputError, {}};
    STATSTG stat{};
    if (FAILED(snapshot->Stat(&stat, STATFLAG_NONAME)) || stat.cbSize.QuadPart == 0)
        return {Status::InputError, {}};
    if (stat.cbSize.QuadPart > limits.snapshotBytes || !limits.nodeCount)
        return {Status::SizeLimit, {}};
    if (cancelled && cancelled())
        return {Status::Cancelled, {}};
    ULARGE_INTEGER position{};
    if (FAILED(snapshot->Seek({}, STREAM_SEEK_CUR, &position)))
        return {Status::InputError, {}};
    RestorePosition restore(*snapshot, position);
    if (FAILED(snapshot->Seek({}, STREAM_SEEK_SET, nullptr)))
        return {Status::InputError, {}};

    ATL::CComPtr<IXMLDOMDocument2> document;
    ATL::CComVariant prohibitDtd;
    prohibitDtd.vt = VT_BOOL;
    prohibitDtd.boolVal = VARIANT_TRUE;
    if (FAILED(document.CoCreateInstance(__uuidof(DOMDocument60))) ||
        FAILED(document->put_async(VARIANT_FALSE)) || FAILED(document->put_validateOnParse(VARIANT_FALSE)) ||
        FAILED(document->put_resolveExternals(VARIANT_FALSE)) || FAILED(document->put_preserveWhiteSpace(VARIANT_TRUE)) ||
        FAILED(document->setProperty(ATL::CComBSTR(L"ProhibitDTD"), prohibitDtd)) ||
        FAILED(document->setProperty(ATL::CComBSTR(L"MaxElementDepth"), ATL::CComVariant(192L))))
        return {Status::InputError, {}};
    VARIANT_BOOL loaded = VARIANT_FALSE;
    if (FAILED(document->load(ATL::CComVariant(static_cast<IUnknown*>(snapshot)), &loaded)) ||
        loaded != VARIANT_TRUE)
        return {Status::InvalidXml, {}};
    ATL::CComPtr<IXMLDOMElement> root;
    if (FAILED(document->get_documentElement(&root)) || !root)
        return {Status::InvalidXml, {}};
    std::size_t remaining = limits.nodeCount - 1;
    PrintNode book{};
    const auto status = ReadElement(*root, false, book, remaining, cancelled);
    if (status != Status::Ok)
        return {status, {}};
    if (!ValidBookRoot(book))
        return {Status::InvalidXml, {}};
    return {Status::Ok, std::move(book)};
} catch (const std::bad_alloc&) {
    return {Status::OutOfMemory, {}};
} catch (const ATL::CAtlException& error) {
    return {error.m_hr == E_OUTOFMEMORY ? Status::OutOfMemory : Status::InputError, {}};
}

}
