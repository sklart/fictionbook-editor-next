#pragma once

#include <objidl.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace FbePrint {

enum class PrintNodeKind {
    Book, Description, Metadata, Body, Section, Title, Subtitle, Paragraph,
    BlankLine, Poem, Stanza, Verse, Cite, Epigraph, TextAuthor, Date, Annotation,
    Strong, Emphasis, Strike, Subscript, Superscript, Code, Style, Link,
    Image, Table, Row, HeaderCell, Cell, Binary, Stylesheet, Text
};

struct PrintAttribute {
    std::wstring name;
    std::wstring nameSpace;
    std::wstring value;
};

struct PrintNode {
    PrintNodeKind kind;
    std::wstring name;
    std::wstring text;
    std::vector<PrintAttribute> attributes;
    std::vector<PrintNode> children;
};

struct DocumentLimits {
    std::uint64_t snapshotBytes;
    std::size_t nodeCount;
};

enum class DocumentStatus { Ok, InputError, InvalidXml, UnsupportedElement, SizeLimit, Cancelled, OutOfMemory };

struct DocumentResult {
    DocumentStatus status;
    std::optional<PrintNode> book;
};

// Reads the FB2 snapshot in the caller's initialized COM apartment. On success
// the root and its values can be transferred to a layout thread. The caller
// owns the stream exclusively during this call.
DocumentResult ReadPrintDocument(IStream* snapshot, const DocumentLimits& limits,
    const std::function<bool()>& cancelled = {});

}
