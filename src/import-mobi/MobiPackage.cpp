#include "MobiPackage.h"

#include "mobi.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <array>
#include <climits>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

namespace FbeMobi {
namespace {

constexpr std::string_view Container =
    R"(<container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container">)"
    R"(<rootfiles><rootfile full-path="OEBPS/content.opf" media-type="application/oebps-package+xml"/>)"
    R"(</rootfiles></container>)";

constexpr std::string_view PalmOpf =
    R"(<package xmlns="http://www.idpf.org/2007/opf" version="2.0" unique-identifier="book-id">)"
    R"(<metadata xmlns:dc="http://purl.org/dc/elements/1.1/">)"
    R"(<dc:title>PalmDOC</dc:title><dc:language>und</dc:language><dc:identifier id="book-id">0</dc:identifier>)"
    R"(</metadata><manifest><item id="text" href="part00000.html" media-type="application/xhtml+xml"/>)"
    R"(</manifest><spine><itemref idref="text"/></spine></package>)";

constexpr std::string_view MarkupSpace = " \t\r\n";
constexpr std::string_view HtmlRoot = "<html";
struct LegacyNamespace
{
    std::string_view elementPrefix;
    std::string_view attributeUse;
    std::string_view attribute;
    std::string_view declaration;
};

constexpr std::array LegacyNamespaces{
    LegacyNamespace{"<mbp:", {}, "xmlns:mbp", R"( xmlns:mbp="http://www.kreutzfeldt.de/mmc/mbp")"},
    LegacyNamespace{"<o:", {}, "xmlns:o", R"( xmlns:o="urn:schemas-microsoft-com:office:office")"},
    LegacyNamespace{"<w:", "w:st", "xmlns:w", R"( xmlns:w="urn:schemas-microsoft-com:office:word")"},
    LegacyNamespace{"<st1:", {}, "xmlns:st1", R"( xmlns:st1="urn:schemas-microsoft-com:office:smarttags")"},
    LegacyNamespace{{}, "v:shapes", "xmlns:v", R"( xmlns:v="urn:schemas-microsoft-com:vml")"},
};

bool ValidUtf8(std::string_view text)
{
    return text.size() <= INT_MAX && (text.empty() || MultiByteToWideChar(CP_UTF8,
        MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0) > 0);
}

bool StartsWithAsciiNoCase(std::string_view text, std::string_view lower)
{
    if (text.size() < lower.size())
        return false;
    for (std::size_t i = 0; i < lower.size(); ++i) {
        char ch = text[i];
        if (ch >= 'A' && ch <= 'Z')
            ch = static_cast<char>(ch + ('a' - 'A'));
        if (ch != lower[i])
            return false;
    }
    return true;
}

std::string_view SkipMarkupProlog(std::string_view text)
{
    if (text.substr(0, 3) == "\xEF\xBB\xBF")
        text.remove_prefix(3);
    for (;;) {
        const auto first = text.find_first_not_of(MarkupSpace);
        if (first == text.npos)
            return {};
        text.remove_prefix(first);
        const bool comment = text.substr(0, 4) == "<!--";
        const bool xmlDeclaration = text.substr(0, 5) == "<?xml" && text.size() > 5 &&
            MarkupSpace.find(text[5]) != text.npos;
        if (!comment && !xmlDeclaration)
            return text;
        const auto end = comment ? text.find("-->", 4) : text.find("?>", 6);
        if (end == text.npos)
            return {};
        text.remove_prefix(end + (comment ? 3 : 2));
    }
}

std::string_view FindSimpleHtmlDoctype(std::string_view text)
{
    constexpr std::string_view prefix = "<!doctype";
    if (!StartsWithAsciiNoCase(text, prefix) || text.size() <= prefix.size() ||
        MarkupSpace.find(text[prefix.size()]) == text.npos)
        return {};
    const auto name = text.find_first_not_of(MarkupSpace, prefix.size());
    if (name == text.npos || !StartsWithAsciiNoCase(text.substr(name), "html"))
        return {};
    const auto closing = text.find_first_not_of(MarkupSpace, name + 4);
    if (closing == text.npos || text[closing] != '>')
        return {};
    return text.substr(0, closing + 1);
}

bool StartsWithOpenTag(std::string_view text, std::string_view name)
{
    return text.size() > name.size() && StartsWithAsciiNoCase(text, name) &&
        (text[name.size()] == '>' || MarkupSpace.find(text[name.size()]) != text.npos);
}

bool UsesLegacyAttribute(std::string_view root, std::string_view attribute)
{
    if (attribute.empty())
        return false;
    for (auto offset = root.find(attribute); offset != root.npos; offset = root.find(attribute, offset + attribute.size())) {
        const auto equals = root.find_first_not_of(MarkupSpace, offset + attribute.size());
        if (offset > 0 && MarkupSpace.find(root[offset - 1]) != root.npos && equals != root.npos && root[equals] == '=')
            return true;
    }
    return false;
}

// Legacy Kindle and Word markup may rely on implicit prefixes. Bind known
// prefixes for recognized elements and attributes, keeping existing bindings.
std::string MissingLegacyNamespaceDeclarations(std::string_view root, bool kf8)
{
    constexpr std::string_view nameEnd = " \t\r\n=/>";
    if (!StartsWithOpenTag(root, HtmlRoot))
        return {};
    std::array<bool, LegacyNamespaces.size()> missing{};
    bool anyUsed = false;
    for (std::size_t i = 0; i < (kf8 ? 1 : missing.size()); ++i) {
        const auto& binding = LegacyNamespaces[i];
        if (binding.attribute == "xmlns:v" && root.find("<v:") != root.npos)
            continue; // An image annotation does not imply support for VML elements.
        missing[i] = (!binding.elementPrefix.empty() && root.find(binding.elementPrefix) != root.npos) ||
            UsesLegacyAttribute(root, binding.attributeUse);
        anyUsed = anyUsed || missing[i];
    }
    if (!anyUsed)
        return {};

    auto next = root.find_first_not_of(MarkupSpace, HtmlRoot.size());
    while (next != root.npos && root[next] != '>' && root[next] != '/') {
        const auto end = root.find_first_of(nameEnd, next);
        if (end == next || end == root.npos)
            return {};
        const auto equals = root.find_first_not_of(MarkupSpace, end);
        if (equals == root.npos)
            return {};
        if (root[equals] != '=') {
            next = equals;
            continue;
        }
        const auto attribute = root.substr(next, end - next);
        for (std::size_t i = 0; i < missing.size(); ++i)
            if (attribute == LegacyNamespaces[i].attribute)
                missing[i] = false;
        const auto value = root.find_first_not_of(MarkupSpace, equals + 1);
        if (value == root.npos)
            return {};
        const auto quote = root[value];
        const bool quoted = quote == '\'' || quote == '"';
        const auto valueEnd = quoted ? root.find(quote, value + 1) : root.find_first_of(" \t\r\n>", value);
        if (valueEnd == root.npos)
            return {};
        next = root.find_first_not_of(MarkupSpace, valueEnd + (quoted ? 1 : 0));
    }
    if (next == root.npos || root[next] != '>')
        return {};
    std::string declarations;
    for (std::size_t i = 0; i < missing.size(); ++i)
        if (missing[i])
            declarations += LegacyNamespaces[i].declaration;
    return declarations;
}

std::size_t AfterTag(std::string_view text)
{
    char quote = 0;
    for (std::size_t i = 1; i < text.size(); ++i) {
        const char ch = text[i];
        if (quote) {
            if (ch == quote)
                quote = 0;
        } else if (ch == '\'' || ch == '"') {
            quote = ch;
        } else if (ch == '>') {
            return i + 1;
        }
    }
    return text.npos;
}

std::string_view AfterHead(std::string_view head)
{
    auto next = AfterTag(head);
    while (next != head.npos && (next = head.find('<', next)) != head.npos) {
        const auto token = head.substr(next);
        std::string_view terminator;
        std::size_t prefix = 0;
        if (token.substr(0, 4) == "<!--") {
            terminator = "-->";
            prefix = 4;
        } else if (token.substr(0, 9) == "<![CDATA[") {
            terminator = "]]>";
            prefix = 9;
        } else if (token.substr(0, 2) == "<?") {
            terminator = "?>";
            prefix = 2;
        }
        if (!terminator.empty()) {
            const auto end = head.find(terminator, next + prefix);
            next = end == head.npos ? end : end + terminator.size();
            continue;
        }
        const auto length = AfterTag(token);
        if (length == head.npos)
            break;
        if (StartsWithOpenTag(token, "</head") && token.find_first_not_of(MarkupSpace, 6) == length - 1)
            return head.substr(next + length);
        next += length;
    }
    return {};
}

struct FrontFileposAnchors
{
    std::string_view anchors;
    std::size_t afterBody = 0;
};

FrontFileposAnchors FindFrontFileposAnchors(std::string_view root)
{
    // libmobi inserts a ten-digit KF7 filepos marker at its original byte
    // offset, which can be immediately before the opening body tag.
    constexpr std::string_view prefix = "<a id=\"";
    constexpr std::string_view suffix = "\"></a>";
    constexpr auto markerSize = prefix.size() + 10 + suffix.size();
    if (!StartsWithOpenTag(root, HtmlRoot))
        return {};
    const auto htmlEnd = AfterTag(root);
    if (htmlEnd == root.npos)
        return {};
    auto text = SkipMarkupProlog(root.substr(htmlEnd));
    if (StartsWithOpenTag(text, "<head"))
        text = SkipMarkupProlog(AfterHead(text));
    const auto first = text;
    std::size_t length = 0;
    while (text.substr(0, prefix.size()) == prefix && text.size() >= markerSize &&
        text.substr(prefix.size() + 10, suffix.size()) == suffix &&
        text.substr(prefix.size(), 10).find_first_not_of("0123456789") == text.npos) {
        length = static_cast<std::size_t>(text.data() - first.data()) + markerSize;
        text.remove_prefix(markerSize);
        const auto next = text.find_first_not_of(MarkupSpace);
        if (next == text.npos)
            return {};
        text.remove_prefix(next);
    }
    if (!length || !StartsWithOpenTag(text, "<body"))
        return {};
    const auto end = AfterTag(text);
    if (end == text.npos || text[end - 2] == '/')
        return {};
    return {first.substr(0, length), static_cast<std::size_t>(text.data() - root.data()) + end};
}

PackageStatus CheckRecordMedia(const MOBIData& book)
{
    for (auto record = book.rec; record; record = record->next) {
        if (record->size < 4)
            continue;
        if (!std::memcmp(record->data, "FONT", 4))
            return PackageStatus::UnsupportedFont;
        if (!std::memcmp(record->data, "AUDI", 4) || !std::memcmp(record->data, "VIDE", 4))
            return PackageStatus::UnsupportedMedia;
    }
    return PackageStatus::Ok;
}

bool MatchesFormat(const MOBIData& book, BookKind kind)
{
    return (kind == BookKind::Hybrid) == mobi_is_hybrid(&book) &&
        (kind == BookKind::Hybrid || kind == BookKind::Kf8) == mobi_is_kf8(&book);
}

std::string EntryPath(std::string_view prefix, const MOBIPart& part)
{
    const auto type = mobi_get_filemeta_by_type(part.type);
    auto digits = std::to_string(part.uid);
    std::string path(prefix);
    if (digits.size() < 5)
        path.append(5 - digits.size(), '0');
    return path + digits + '.' + type.extension;
}

bool AppendXmlText(std::string& xml, std::string_view text, std::size_t limit)
{
    for (const char ch : text) {
        std::string_view escaped(&ch, 1);
        switch (ch) {
        case '<': escaped = "&lt;"; break;
        case '>': escaped = "&gt;"; break;
        case '&': escaped = "&amp;"; break;
        }
        if (escaped.size() > limit - xml.size())
            return false;
        xml += escaped;
    }
    return true;
}

// PalmDOC has no markup. Empty lines delimit paragraphs, while line wrapping
// inside a paragraph is a space. UTF-8 is accepted when it can be validated.
PackageStatus PalmMarkup(std::string_view text, std::size_t limit, std::string& xml)
{
    using Status = PackageStatus;
    if (!ValidUtf8(text) || text.find("\xEF\xBF\xBE") != std::string_view::npos ||
        text.find("\xEF\xBF\xBF") != std::string_view::npos)
        return Status::InvalidContent;
    for (const unsigned char ch : text) {
        if (ch < 32 && ch != '\r' && ch != '\n' && ch != '\t')
            return Status::InvalidContent;
    }
    if (text.substr(0, 3) == "\xEF\xBB\xBF")
        text.remove_prefix(3);
    const auto tag = [&](std::string_view element) {
        if (element.size() > limit - xml.size())
            return false;
        xml += element;
        return true;
    };
    if (!tag(R"(<html xmlns="http://www.w3.org/1999/xhtml"><head><title></title></head><body>)"))
        return Status::SizeLimit;
    bool inParagraph = false;
    bool hasText = false;
    while (!text.empty()) {
        auto end = text.find_first_of("\r\n");
        auto line = text.substr(0, end);
        const auto start = line.find_first_not_of(" \t");
        if (start == std::string_view::npos) {
            if (inParagraph && !tag("</p>"))
                return Status::SizeLimit;
            inParagraph = false;
        } else {
            line = line.substr(start, line.find_last_not_of(" \t") - start + 1);
            if (!tag(inParagraph ? " " : "<p>") || !AppendXmlText(xml, line, limit))
                return Status::SizeLimit;
            inParagraph = true;
            hasText = true;
        }
        if (end == std::string_view::npos)
            break;
        if (text[end] == '\r' && end + 1 < text.size() && text[end + 1] == '\n')
            ++end;
        text.remove_prefix(end + 1);
    }
    if (!hasText)
        return Status::InvalidContent;
    if ((inParagraph && !tag("</p>")) || !tag("</body></html>"))
        return Status::SizeLimit;
    return Status::Ok;
}

std::string_view Bytes(const MOBIPart& part)
{
    return {reinterpret_cast<const char*>(part.data), part.size};
}

bool IsStylesheetLink(std::string_view attributes, std::string_view filename)
{
    std::string_view href, rel;
    for (auto next = attributes.find_first_not_of(MarkupSpace); next != attributes.npos;
        next = attributes.find_first_not_of(MarkupSpace)) {
        attributes.remove_prefix(next);
        if (attributes == "/")
            break;
        const auto end = attributes.find_first_of(" \t\r\n=");
        if (end == attributes.npos || end == 0)
            return false;
        const auto name = attributes.substr(0, end);
        const auto equals = attributes.find_first_not_of(MarkupSpace, end);
        if (equals == attributes.npos || attributes[equals] != '=')
            return false;
        const auto value = attributes.find_first_not_of(MarkupSpace, equals + 1);
        if (value == attributes.npos || (attributes[value] != '"' && attributes[value] != '\''))
            return false;
        const auto closing = attributes.find(attributes[value], value + 1);
        if (closing == attributes.npos)
            return false;
        if (name == "href") href = attributes.substr(value + 1, closing - value - 1);
        if (name == "rel") rel = attributes.substr(value + 1, closing - value - 1);
        attributes.remove_prefix(closing + 1);
    }
    return href == filename && rel == "stylesheet";
}

bool HasOnlyStylesheetReferences(const MOBIRawml& raw, std::string_view filename)
{
    bool found = false;
    for (auto markup = raw.markup; markup; markup = markup->next) {
        const auto chapter = Bytes(*markup);
        for (auto hit = chapter.find(filename); hit != chapter.npos; hit = chapter.find(filename, hit + filename.size())) {
            const auto open = chapter.rfind('<', hit);
            const auto close = chapter.find('>', hit);
            if (open == chapter.npos || close == chapter.npos || hit - open < 5 ||
                chapter.substr(open, 5) != "<link" || MarkupSpace.find(chapter[open + 5]) == MarkupSpace.npos ||
                !IsStylesheetLink(chapter.substr(open + 5, close - open - 5), filename))
                return false;
            found = true;
        }
    }
    // A reference from another flow has no explicit HTML stylesheet role.
    for (auto flow = raw.flow->next; flow; flow = flow->next) {
        if (flow->data && Bytes(*flow).find(filename) != std::string_view::npos)
            return false;
    }
    return found;
}

PackageStatus EmitEntries(const MOBIRawml& raw, bool kf8, const PackageLimits& limits,
    const PackageEntrySink& sink, const IsCancelled& cancelled)
{
    using Status = PackageStatus;
    std::size_t remaining = limits.packageBytes;
    std::unordered_set<std::string> paths;
    const auto add = [&](std::string path, std::string_view bytes) {
        if (cancelled && cancelled())
            return Status::Cancelled;
        if (bytes.size() > remaining)
            return Status::SizeLimit;
        if (bytes.empty() || !paths.emplace(path).second)
            return Status::InvalidContent;
        if (!sink(path, bytes))
            return Status::WriteError;
        remaining -= bytes.size();
        return Status::Ok;
    };

    auto status = add("mimetype", "application/epub+zip");
    if (status != Status::Ok)
        return status;
    status = add("META-INF/container.xml", Container);
    if (status != Status::Ok)
        return status;
    for (auto part = raw.markup; part; part = part->next) {
        if (part->type != T_HTML || !part->data || !part->size)
            return Status::InvalidContent;
        const auto path = EntryPath("OEBPS/part", *part);
        const auto bytes = Bytes(*part);
        if (!ValidUtf8(bytes))
            return Status::InvalidContent;
        // HTML accepts a case-insensitive HTML5 doctype, while the XHTML
        // reader rejects the lowercase form. Remove only the bare prolog
        // declaration. Named DTDs and declarations inside the text stay intact.
        const auto afterProlog = SkipMarkupProlog(bytes);
        const auto declaration = FindSimpleHtmlDoctype(afterProlog);
        const auto root = SkipMarkupProlog(afterProlog.substr(declaration.size()));
        const auto namespaces = MissingLegacyNamespaceDeclarations(root, kf8);
        const auto front = kf8 ? FrontFileposAnchors{} : FindFrontFileposAnchors(root);
        if (declaration.empty() && namespaces.empty() && front.anchors.empty()) {
            status = add(path, bytes);
        } else {
            const auto bodySize = bytes.size() - declaration.size();
            if (bodySize > remaining || namespaces.size() > remaining - bodySize)
                return Status::SizeLimit;
            const auto first = static_cast<std::size_t>(afterProlog.data() - bytes.data());
            std::string xhtml(bytes.substr(0, first));
            xhtml.append(bytes.substr(first + declaration.size()));
            const auto rootOffset = root.empty() ? 0 :
                static_cast<std::size_t>(root.data() - bytes.data()) - declaration.size();
            if (!front.anchors.empty()) {
                xhtml.erase(static_cast<std::size_t>(front.anchors.data() - bytes.data()) - declaration.size(),
                    front.anchors.size());
                xhtml.insert(rootOffset + front.afterBody - front.anchors.size(), front.anchors);
            }
            if (!namespaces.empty()) {
                xhtml.insert(rootOffset + HtmlRoot.size(), namespaces);
            }
            status = add(path, xhtml);
        }
        if (status != Status::Ok)
            return status;
    }
    std::vector<std::string> recoveredStylesheets;
    for (auto part = raw.flow ? raw.flow->next : nullptr; part; part = part->next) {
        if (!part->data || !ValidUtf8(Bytes(*part)))
            return Status::InvalidContent;
        const auto path = EntryPath("OEBPS/flow", *part);
        if (part->type != T_CSS && part->type != T_SVG) {
            const auto filename = path.substr(sizeof("OEBPS/") - 1);
            if (part->type != T_UNKNOWN || !HasOnlyStylesheetReferences(raw, filename))
                return Status::UnsupportedFlow;
            recoveredStylesheets.push_back(filename);
        }
        status = add(path, Bytes(*part));
        if (status != Status::Ok)
            return status;
    }
    for (auto part = raw.resources; part; part = part->next) {
        if (!part->size || !part->data)
            return Status::InvalidContent;
        std::string path;
        switch (part->type) {
        case T_OPF:
            path = "OEBPS/content.opf";
            if (!recoveredStylesheets.empty()) {
                if (part->size > remaining)
                    return Status::SizeLimit;
                // libmobi generates these manifest entries from its flow types.
                std::string opf(Bytes(*part));
                constexpr std::string_view unknownType = "application/unknown";
                for (const auto& stylesheet : recoveredStylesheets) {
                    const auto href = " href=\"" + stylesheet + "\" media-type=\"";
                    const auto previous = href + std::string(unknownType) + '"';
                    const auto index = opf.find(previous);
                    if (index == opf.npos || opf.find(previous, index + previous.size()) != opf.npos)
                        return Status::InvalidContent;
                    opf.replace(index + href.size(), unknownType.size(), "text/css");
                }
                status = add(path, opf);
                if (status != Status::Ok)
                    return status;
                continue;
            }
            break;
        case T_NCX: case T_JPG: case T_PNG: case T_GIF: case T_BMP: case T_SVG:
            path = EntryPath("OEBPS/resource", *part);
            break;
        default:
            return Status::UnsupportedResource;
        }
        status = add(std::move(path), Bytes(*part));
        if (status != Status::Ok)
            return status;
    }
    return paths.count("OEBPS/content.opf") ? Status::Ok : Status::InvalidContent;
}

PackageStatus LibraryFailure(MOBI_RET code)
{
    return code == MOBI_MALLOC_FAILED ? PackageStatus::OutOfMemory : PackageStatus::InvalidContent;
}

PackageStatus EmitPalmDocument(const MOBIData& book, const PackageLimits& limits, const PackageEntrySink& sink,
    const IsCancelled& cancelled)
{
    using Status = PackageStatus;
    constexpr std::string_view mime = "application/epub+zip";
    constexpr auto overhead = mime.size() + Container.size() + PalmOpf.size();
    if (limits.packageBytes < overhead)
        return Status::SizeLimit;

    // PalmDOC stores plain bytes. The MOBI markup reconstructor interprets
    // tag-like text as legacy HTML and treats some encodings as HTML defaults.
    auto length = mobi_get_text_maxsize(&book);
    std::string plain(length + 1, '\0');
    const auto decoded = mobi_get_rawml(&book, plain.data(), &length);
    if (decoded != MOBI_SUCCESS)
        return LibraryFailure(decoded);
    if (length != book.rh->text_length)
        return Status::PalmTextLengthMismatch;
    if (cancelled && cancelled())
        return Status::Cancelled;

    std::string xml;
    const auto markup = PalmMarkup(std::string_view(plain.data(), length), limits.packageBytes - overhead, xml);
    if (markup != Status::Ok)
        return markup;
    const std::pair<std::string_view, std::string_view> entries[]{
        {"mimetype", mime}, {"META-INF/container.xml", Container},
        {"OEBPS/part00000.html", xml}, {"OEBPS/content.opf", PalmOpf},
    };
    for (const auto& entry : entries) {
        if (cancelled && cancelled())
            return Status::Cancelled;
        if (!sink(entry.first, entry.second))
            return Status::WriteError;
    }
    return Status::Ok;
}

std::array<wchar_t, 11> ReadAsin(const MOBIData& book)
{
    for (const auto tag : {EXTH_ASIN, EXTH_ASIN504}) {
        const auto* entry = mobi_get_exthrecord_by_tag(&book, tag);
        std::array<wchar_t, 11> identifier{};
        if (!entry || !entry->data || entry->size != identifier.size() - 1)
            continue;
        const auto* bytes = static_cast<const unsigned char*>(entry->data);
        std::size_t length = 0;
        while (length < entry->size) {
            const auto value = bytes[length];
            if (!((value >= '0' && value <= '9') || (value >= 'A' && value <= 'Z') ||
                (value >= 'a' && value <= 'z')))
                break;
            identifier[length++] = static_cast<wchar_t>(value);
        }
        if (length == entry->size)
            return identifier;
    }
    return {};
}

}

PackageResult WriteMobiPackage(FILE* source, const PackageLimits& limits,
    const PackageEntrySink& sink, const IsCancelled& cancelled, bool allowKf7Fallback)
try {
    using Status = PackageStatus;
    if (!source || _ftelli64(source) != 0 || !sink)
        return {Status::InputError};
    if (_fseeki64(source, 0, SEEK_END) != 0)
        return {Status::InputError};
    const auto sourceSize = _ftelli64(source);
    if (sourceSize < 0 || _fseeki64(source, 0, SEEK_SET) != 0)
        return {Status::InputError};
    // The pinned libmobi file API seeks with long offsets on Windows.
    if (sourceSize > LONG_MAX || static_cast<uint64_t>(sourceSize) > limits.sourceBytes)
        return {Status::SizeLimit};
    if (cancelled && cancelled())
        return {Status::Cancelled};

    BookMetadata metadata;
    const auto format = ProbeFormat(source, &metadata);
    if (format.status != ProbeStatus::Ok)
        return {Status::FormatRejected, format.status, format.kind};
    const auto result = [kind = format.kind](Status status) {
        return PackageResult{status, ProbeStatus::Ok, kind};
    };
    if (cancelled && cancelled())
        return result(Status::Cancelled);
    std::unique_ptr<MOBIData, decltype(&mobi_free)> book(mobi_init(), mobi_free);
    if (!book)
        return result(Status::OutOfMemory);
    const auto loadChecked = [&](bool legacy) -> PackageResult {
        const auto load = mobi_load_file(book.get(), source);
        if (load != MOBI_SUCCESS)
            return result(LibraryFailure(load));
        if (!book->rh || (legacy ? !mobi_is_hybrid(book.get()) || mobi_is_kf8(book.get()) :
            !MatchesFormat(*book, format.kind)))
            return result(Status::InvalidContent);
        if (book->rh->encryption_type != 0 || (book->next &&
            (!book->next->rh || book->next->rh->encryption_type != 0)))
            return {Status::FormatRejected, ProbeStatus::Protected};
        if (mobi_is_dictionary(book.get()) || mobi_is_replica(book.get()))
            return result(Status::UnsupportedBookType);
        const auto recordMedia = CheckRecordMedia(*book);
        if (recordMedia != Status::Ok)
            return result(recordMedia);
        const auto textBound = mobi_get_text_maxsize(book.get());
        if (textBound == MOBI_NOTSET || textBound > limits.decodedTextBytes)
            return result(Status::SizeLimit);
        return result(cancelled && cancelled() ? Status::Cancelled : Status::Ok);
    };
    auto loaded = loadChecked(false);
    if (loaded.status != Status::Ok)
        return loaded;
    if (format.kind == BookKind::PalmDoc) {
        auto emitted = result(EmitPalmDocument(*book, limits, sink, cancelled));
        if (emitted.status == Status::Ok)
            emitted.title.swap(metadata.title);
        return emitted;
    }

    std::unique_ptr<MOBIRawml, decltype(&mobi_free_rawml)> raw(nullptr, mobi_free_rawml);
    const auto parsePart = [&] {
        raw.reset(mobi_init_rawml(book.get()));
        if (!raw)
            return MOBI_MALLOC_FAILED;
        const auto parsed = mobi_parse_rawml_opt(raw.get(), book.get(), true, false, true);
        return parsed == MOBI_SUCCESS && !raw->markup ? MOBI_DATA_CORRUPT : parsed;
    };
    auto parse = parsePart();
    const bool fallback = allowKf7Fallback && format.kind == BookKind::Hybrid &&
        (parse == MOBI_DATA_CORRUPT || parse == MOBI_BUFFER_END);
    if (fallback) {
        if (cancelled && cancelled())
            return result(Status::Cancelled);
        if (_fseeki64(source, 0, SEEK_SET) != 0)
            return result(Status::InputError);
        raw.reset();
        book.reset(mobi_init());
        if (!book)
            return result(Status::OutOfMemory);
        if (mobi_parse_kf7(book.get()) != MOBI_SUCCESS)
            return result(Status::InvalidContent);
        loaded = loadChecked(true);
        if (loaded.status != Status::Ok)
            return loaded;
        parse = parsePart();
    }
    if (parse != MOBI_SUCCESS)
        return result(LibraryFailure(parse));
    auto emitted = result(EmitEntries(*raw, mobi_is_kf8(book.get()), limits, sink, cancelled));
    if (emitted.status == Status::Ok) {
        emitted.asin = ReadAsin(*book);
        emitted.title.swap(fallback ? metadata.kf7Title : metadata.title);
        emitted.usedKf7Fallback = fallback;
    }
    return emitted;
} catch (const std::bad_alloc&) {
    return {PackageStatus::OutOfMemory};
}

const char* PackageDiagnostic(PackageStatus status)
{
    switch (status) {
    case PackageStatus::Ok: return "ok";
    case PackageStatus::FormatRejected: return "format-rejected";
    case PackageStatus::InputError: return "input-error";
    case PackageStatus::UnsupportedBookType: return "unsupported-book-type";
    case PackageStatus::UnsupportedFont: return "unsupported-font";
    case PackageStatus::UnsupportedMedia: return "unsupported-media";
    case PackageStatus::UnsupportedFlow: return "unsupported-flow";
    case PackageStatus::UnsupportedResource: return "unsupported-resource";
    case PackageStatus::SizeLimit: return "size-limit";
    case PackageStatus::Cancelled: return "cancelled";
    case PackageStatus::InvalidContent: return "invalid-content";
    case PackageStatus::OutOfMemory: return "out-of-memory";
    case PackageStatus::WriteError: return "write-error";
    case PackageStatus::PalmTextLengthMismatch: return "palmdoc-text-length-mismatch";
    }
    return "invalid-package-status";
}

}
