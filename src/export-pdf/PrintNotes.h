#pragma once

#include "PrintDocument.h"

#include <map>
#include <string_view>

namespace FbePrint {

enum class PrintNotesMode { SourceOrder, Endnotes };

struct PrintEndnote {
    const PrintNode* section;
    std::wstring label;
    std::wstring forwardHref;
    std::wstring backwardHref;
};

class PrintNotes {
public:
    HRESULT Prepare(const PrintNode& book, const std::function<bool()>& cancelled);
    const PrintEndnote* Reference(const PrintNode& link) const;
    bool IsMoved(const PrintNode& section) const;
    const std::vector<PrintEndnote>& Ordered() const { return ordered_; }

    static bool IsNotesBody(const PrintNode& node);
    static bool IsCommentsBody(const PrintNode& node);
    static bool IsNumericMarker(std::wstring_view text);
    static std::wstring_view Heading(std::wstring_view language);

private:
    std::vector<PrintEndnote> ordered_;
    std::map<const PrintNode*, std::size_t> references_;
    std::map<const PrintNode*, std::size_t> sections_;
};

}
