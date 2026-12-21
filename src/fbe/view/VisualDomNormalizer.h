#pragma once

#include <mshtml.h>

namespace FbeVisualDom {
HRESULT RestoreBodySpaces(IDispatch* root, wchar_t placeholder, bool followingSiblings = false) noexcept;
bool IsDirectSectionImage(MSHTML::IHTMLDOMNode *node);
MSHTML::IHTMLDOMNodePtr ExpandStructuralPasteScope(MSHTML::IHTMLDOMNodePtr root);
void NormalizeStructure(MSHTML::IHTMLDocument2Ptr document,
                        MSHTML::IHTMLDOMNodePtr root, bool tracePhases = false);
bool BubbleUp(MSHTML::IHTMLDOMNode *node, const wchar_t *name);
void FixupParagraphs(MSHTML::IHTMLElement2Ptr element);
void KillDivs(MSHTML::IHTMLElement2Ptr element);
void KillStyles(MSHTML::IHTMLElement2Ptr element);
bool RelocateParagraphs(MSHTML::IHTMLDOMNode *node);
bool PackText(MSHTML::IHTMLElement2Ptr element,
              MSHTML::IHTMLDocument2 *document);
} // namespace FbeVisualDom
