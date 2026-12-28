#include "PrintNotes.h"

#include <algorithm>
#include <unordered_set>

namespace FbePrint {
namespace {

using Kind = PrintNodeKind;

std::wstring_view ReadAttribute(const PrintNode& node, std::wstring_view key, std::wstring_view nameSpace = {})
{
    const auto found = std::find_if(node.attributes.begin(), node.attributes.end(), [&](const PrintAttribute& attr) {
        return attr.name == key && attr.nameSpace == nameSpace;
    });
    return found == node.attributes.end() ? std::wstring_view{} : std::wstring_view(found->value);
}

std::wstring_view Trim(std::wstring_view text)
{
    const auto first = text.find_first_not_of(L" \t\r\n");
    return first == text.npos ? std::wstring_view{} :
        text.substr(first, text.find_last_not_of(L" \t\r\n") - first + 1);
}

}

bool PrintNotes::IsNotesBody(const PrintNode& node)
{
    return node.kind == Kind::Body && ReadAttribute(node, L"name") == L"notes";
}

bool PrintNotes::IsCommentsBody(const PrintNode& node)
{
    return node.kind == Kind::Body && ReadAttribute(node, L"name") == L"comments";
}

bool PrintNotes::IsNumericMarker(std::wstring_view text)
{
    text = Trim(text);
    if (text.size() >= 2 && ((text.front() == L'[' && text.back() == L']') ||
        (text.front() == L'(' && text.back() == L')')))
        text = Trim(text.substr(1, text.size() - 2));
    if (!text.empty() && text.back() == L'.')
        text.remove_suffix(1);
    return !text.empty() && text.find_first_not_of(L"0123456789") == text.npos;
}

std::wstring_view PrintNotes::Heading(std::wstring_view language)
{
    language = language.substr(0, language.find_first_of(L"-_"));
    constexpr struct { std::wstring_view code, title; } titles[] = {
        {L"ru", L"Примечания"}, {L"uk", L"Примітки"}, {L"de", L"Anmerkungen"},
        {L"fr", L"Notes"}, {L"es", L"Notas"}, {L"it", L"Note"},
        {L"nl", L"Noten"}, {L"pl", L"Przypisy"}, {L"pt", L"Notas"},
        {L"cs", L"Poznámky"}, {L"bg", L"Бележки"},
    };
    for (const auto& entry : titles)
        if (language == entry.code)
            return entry.title;
    return L"Notes";
}

std::wstring_view PrintNotes::Continuation(std::wstring_view language)
{
    language = language.substr(0, language.find_first_of(L"-_"));
    constexpr struct { std::wstring_view code, title; } titles[] = {
        {L"ru", L"продолжение"}, {L"uk", L"продовження"}, {L"de", L"Fortsetzung"},
        {L"fr", L"suite"}, {L"es", L"continuación"}, {L"it", L"continua"},
        {L"nl", L"vervolg"}, {L"pl", L"ciąg dalszy"}, {L"pt", L"continuação"},
        {L"cs", L"pokračování"}, {L"bg", L"продължение"},
    };
    for (const auto& entry : titles)
        if (language == entry.code)
            return entry.title;
    return L"continued";
}

HRESULT PrintNotes::Prepare(const PrintNode& book, bool followNotes, const std::function<bool()>& cancelled)
{
    struct Definition {
        const PrintNode* node;
        bool note;
    };
    std::map<std::wstring_view, Definition> ids;
    const auto index = [&](const auto& visit, const PrintNode& node, bool inNotes) -> bool {
        if (cancelled && cancelled())
            return false;
        const auto id = ReadAttribute(node, L"id");
        if (!id.empty()) {
            const auto entry = ids.try_emplace(id, Definition{&node, inNotes && node.kind == Kind::Section});
            if (!entry.second)
                entry.first->second.note = false;
        }
        return node.kind == Kind::Binary || std::all_of(node.children.begin(), node.children.end(),
            [&](const PrintNode& child) { return visit(visit, child, inNotes); });
    };
    for (const auto& child : book.children) {
        if (!index(index, child, IsNotesBody(child)))
            return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    }

    std::unordered_set<const PrintNode*> visitedNotes;
    const auto findReferences = [&](const auto& visit, const PrintNode& node, bool inEndnote) -> bool {
        if (cancelled && cancelled())
            return false;
        if (inEndnote && !visitedNotes.insert(&node).second)
            return true;
        if (node.kind == Kind::Link && ReadAttribute(node, L"type") == L"note") {
            const auto href = ReadAttribute(node, L"href", L"http://www.w3.org/1999/xlink");
            if (href.size() > 1 && href.front() == L'#') {
                const auto found = ids.find(href.substr(1));
                if (found != ids.end() && found->second.note) {
                    const auto entry = sections_.try_emplace(found->second.node, ordered_.size());
                    const auto number = entry.first->second;
                    if (entry.second) {
                        const auto serial = std::to_wstring(number + 1);
                        // ASCII control characters cannot occur in an XML 1.0 ID.
                        // The synthetic addresses are resolved before PDF writing.
                        ordered_.push_back({found->second.node, L"[" + serial + L"]",
                            L"#\x001F-note-" + serial, L"#\x001F-reference-" + serial});
                    }
                    references_.emplace(&node, number);
                }
            }
        }
        return std::all_of(node.children.begin(), node.children.end(),
            [&](const PrintNode& child) { return visit(visit, child, inEndnote); });
    };
    for (const auto& child : book.children) {
        if (child.kind == Kind::Body && !IsNotesBody(child) && !IsCommentsBody(child) &&
            !findReferences(findReferences, child, false))
            return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    }
    // Number references in the main text first. Then follow links from the
    // selected endnotes. A cycle cannot create a new entry or revisit a node.
    for (std::size_t i = 0; followNotes && i < ordered_.size(); ++i) {
        const auto* note = ordered_[i].section;
        if (!findReferences(findReferences, *note, true))
            return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    }
    return S_OK;
}

const PrintEndnote* PrintNotes::Reference(const PrintNode& link) const
{
    const auto found = references_.find(&link);
    return found == references_.end() ? nullptr : &ordered_[found->second];
}

bool PrintNotes::IsMoved(const PrintNode& section) const
{
    return sections_.find(&section) != sections_.end();
}

}
