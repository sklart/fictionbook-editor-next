#pragma once
#include "../../common/diagnostics/CoverageLambda.h"

#include "../search/SearchDocumentAdapter.h"

// Measure character positions in the viewport without inserting markup or
// changing the MSHTML selection. NBSP uses its existing space; SHY uses an
// exact zero-width range.
namespace FbeNbsp
{
inline bool IsDisplayGlyph(wchar_t character)
{
	return character == L'\u25A1' || character == L'\u25AB' || character == L'\u25E6';
}

inline MSHTML::IHTMLDOMNodePtr NextNode(MSHTML::IHTMLDOMNodePtr node,
	const MSHTML::IHTMLDOMNodePtr& root, bool descend)
{
	if (descend) {
		MSHTML::IHTMLDOMNodePtr child(node->firstChild);
		if (child) return child;
	}
	for (; node && node != root; node = node->parentNode) {
		MSHTML::IHTMLDOMNodePtr sibling(node->nextSibling);
		if (sibling) return sibling;
	}
	return {};
}

inline std::vector<RECT> MeasureViewport(MSHTML::IHTMLDocument2Ptr document,
	MSHTML::IHTMLElementPtr root, long width, long height, wchar_t character = L'\u00A0', SearchDocumentAdapter::SoftHyphenRectCache* cache = nullptr)
{
	if (width < 2 || height < 2) return {};
	MSHTML::IHTMLBodyElementPtr body(document->body);
	if (!body) return {};
	const auto probe = body->createTextRange();
	if (!probe) return {};
	const auto isBlock = FBE_COVERAGE_LAMBDA(MSHTML::IHTMLElementPtr element) {
		const _bstr_t name(element->tagName);
		const auto tag = static_cast<LPCWSTR>(name);
		return tag && (wcscmp(tag, L"P") == 0 || wcscmp(tag, L"TD") == 0 || wcscmp(tag, L"TH") == 0);
	};
	const auto blockAt = [&](long x, long y) -> MSHTML::IHTMLElementPtr {
		MSHTML::IHTMLElementPtr element;
		try {
			probe->moveToPoint(x, y);
			element = probe->parentElement();
		} catch (const _com_error&) {
			element = document->elementFromPoint(x, y);
		}
		for (; element && element != root; element = element->parentElement) {
			if (isBlock(element)) {
				if (root->contains(element) == VARIANT_TRUE) return element;
				break;
			}
		}
		return {};
	};
	const auto edgeBlock = [&](long y, bool first) -> MSHTML::IHTMLDOMNodePtr {
		MSHTML::IHTMLElementPtr edge;
		for (const long x : {width / 2, 1L, width / 8, width - width / 8 - 1}) {
			auto block = blockAt(x, y);
			if (block && (!edge || (first ? block->sourceIndex < edge->sourceIndex : block->sourceIndex > edge->sourceIndex)))
				edge = block;
		}
		return MSHTML::IHTMLDOMNodePtr(edge);
	};
	const MSHTML::IHTMLDOMNodePtr tree(root);
	MSHTML::IHTMLDOMNodePtr first, last;
	for (long y = 1; y < height && !first; y += 16) first = edgeBlock(y, true);
	for (long y = height - 1; y > 0 && !last; y -= 16) last = edgeBlock(y, false);
	if (!first || !last) return {};
	const auto stop = NextNode(last, tree, false);
	bool beyondProbe = false;
	std::vector<RECT> rectangles;
	for (auto node = first; node; ) {
		beyondProbe = beyondProbe || node == stop;
		MSHTML::IHTMLElementPtr element(node);
		const bool block = element && isBlock(element);
		if (block) {
			// A point beyond a short line can resolve to a preceding block.
			// Include any following blocks still inside the visible viewport.
			if (beyondProbe) {
				const auto bounds = MSHTML::IHTMLElement2Ptr(element)->getBoundingClientRect();
				if (bounds && bounds->top >= height) break;
			}
			SearchDocumentAdapter::AppendVisibleCharacterRects(body, probe, element, width, height, rectangles, character, cache);
		}
		node = NextNode(node, tree, !block);
	}
	return rectangles;
}
}
