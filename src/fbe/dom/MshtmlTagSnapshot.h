#pragma once

#include "../StartupTrace.h"
#include <utility>
#include <vector>

namespace FbeDom {

inline std::vector<MSHTML::IHTMLElementPtr> SnapshotTaggedDescendants(
    const MSHTML::IHTMLElementPtr& root, const wchar_t* tag, bool& useNodes)
{
    if (!useNodes) {
        try {
            std::vector<MSHTML::IHTMLElementPtr> result;
            const MSHTML::IHTMLElementCollectionPtr collection(MSHTML::IHTMLElement2Ptr(root)->getElementsByTagName(tag));
            const long count = collection->length;
            for (long index = 0; index < count; ++index) {
                result.emplace_back(collection->item(index));
                if (!result.back()) CheckError(E_UNEXPECTED);
            }
            return result;
        } catch (const _com_error& error) {
            if (error.Error() != E_INVALIDARG) throw;
        }
        // Avoid retrying the failing collection API for other tags belonging
        // to the same snapshot. The caller resets this choice on the next one.
        useNodes = true;
        StartupTrace::Event(L"dom", L"D170", tag);
    }

    // MSHTML can reject a live tag collection on a large document. Walk the
    // same subtree in document order without relying on collection indexes.
    std::vector<MSHTML::IHTMLElementPtr> result;
    const MSHTML::IHTMLDOMNodePtr boundary(root);
    MSHTML::IHTMLDOMNodePtr node(boundary->firstChild);
    while (node) {
        if (node->nodeType == NODE_ELEMENT) {
            const MSHTML::IHTMLElementPtr element(node);
            if (!element) CheckError(E_UNEXPECTED);
            if (U::scmp(element->tagName, tag) == 0) result.push_back(element);
        }
        MSHTML::IHTMLDOMNodePtr child(node->firstChild);
        if (child) {
            node = std::move(child);
            continue;
        }
        while (node && node != boundary) {
            MSHTML::IHTMLDOMNodePtr sibling(node->nextSibling);
            if (sibling) {
                node = std::move(sibling);
                break;
            }
            node = node->parentNode;
        }
        if (node == boundary) break;
        if (!node) CheckError(E_UNEXPECTED);
    }
    return result;
}

}
