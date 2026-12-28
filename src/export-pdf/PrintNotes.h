#pragma once

#include "PrintDocument.h"

#include <map>
#include <string_view>

namespace FbePrint {

enum class PrintNotesMode { SourceOrder, Endnotes, Footnotes };
inline constexpr HRESULT FootnoteTooLarge = MAKE_HRESULT(SEVERITY_ERROR, FACILITY_ITF, 0x701);
inline constexpr HRESULT FootnoteUnsupported = MAKE_HRESULT(SEVERITY_ERROR, FACILITY_ITF, 0x702);

struct PrintEndnote {
    const PrintNode* section;
    std::wstring label;
    std::wstring forwardHref;
    std::wstring backwardHref;
};

class PrintNotes {
public:
    HRESULT Prepare(const PrintNode& book, bool followNotes, const std::function<bool()>& cancelled);
    const PrintEndnote* Reference(const PrintNode& link) const;
    bool IsMoved(const PrintNode& section) const;
    const std::vector<PrintEndnote>& Ordered() const { return ordered_; }

    static bool IsNotesBody(const PrintNode& node);
    static bool IsCommentsBody(const PrintNode& node);
    static bool IsNumericMarker(std::wstring_view text);
    static std::wstring_view Heading(std::wstring_view language);
    static std::wstring_view Continuation(std::wstring_view language);

private:
    std::vector<PrintEndnote> ordered_;
    std::map<const PrintNode*, std::size_t> references_;
    std::map<const PrintNode*, std::size_t> sections_;
};

}
