#pragma once

// A display glyph only represents NBSP when the editor marked its span.
// Bare glyphs (including the same character) are ordinary document text.
namespace FbeNbsp
{
inline bool IsDisplayGlyph(wchar_t character)
{
	return character == L'\u25A1' || character == L'\u25AB' || character == L'\u25E6';
}

inline bool IsMarker(MSHTML::IHTMLElementPtr element)
{
	if (!element || _wcsicmp(static_cast<LPCWSTR>(_bstr_t(element->tagName)), L"SPAN") != 0)
		return false;
	const _variant_t value(element->getAttribute(L"data-fbe-nbsp", 2));
	return value.vt == VT_BSTR && value.bstrVal && wcscmp(value.bstrVal, L"1") == 0;
}

inline CString MarkerHtml(wchar_t glyph)
{
	CString result;
	result.Format(L"<span data-fbe-nbsp=\"1\">&#%u;</span>", static_cast<unsigned>(glyph));
	return result;
}

inline MSHTML::IHTMLElementPtr CreateMarker(MSHTML::IHTMLDocument2Ptr document)
{
	MSHTML::IHTMLElementPtr span(document->createElement(L"SPAN"));
	span->setAttribute(L"data-fbe-nbsp", _variant_t(L"1"), 0);
	return span;
}

inline bool UpdateMarkers(MSHTML::IHTMLDocument2Ptr document, MSHTML::IHTMLElementPtr root, wchar_t glyph)
{
	if (!document || !root) return false;
	const bool custom = IsDisplayGlyph(glyph);
	const wchar_t visual[] = {glyph, 0};
	MSHTML::IHTMLDocument3Ptr document3(document);
	if (!document3) return false;
	bool changed = false;
	std::vector<MSHTML::IHTMLDOMNodePtr> pending{ MSHTML::IHTMLDOMNodePtr(root) };
	while (!pending.empty())
	{
		auto node = pending.back();
		pending.pop_back();
		if (node->nodeType == 1 && IsMarker(MSHTML::IHTMLElementPtr(node)))
		{
			MSHTML::IHTMLDOMNodePtr text(node->firstChild);
			CString content(text && text->nodeType == 3 ? CString(text->nodeValue) : CString());
			if (!content.IsEmpty() && IsDisplayGlyph(content[0]))
			{
				if (custom && content[0] == glyph) continue;
				content.SetAt(0, custom ? glyph : L'\u00A0');
				text->nodeValue = _variant_t(content);
				changed = true;
			}
			if (!custom) {
				node->removeNode(VARIANT_FALSE);
				changed = true;
			}
			continue;
		}
		if (node->nodeType == 3)
		{
			if (!custom) continue;
			const CString text(node->nodeValue);
			int index = text.Find(L'\u00A0');
			if (index < 0) continue;
			MSHTML::IHTMLDOMNodePtr parent(node->parentNode);
			if (!parent) continue;
			const _variant_t before(static_cast<IDispatch*>(node.GetInterfacePtr()));
			int start = 0;
			while (index >= 0)
			{
				if (index > start) parent->insertBefore(MSHTML::IHTMLDOMNodePtr(document3->createTextNode(
					static_cast<LPCWSTR>(text.Mid(start, index - start)))), before);
				const auto span = CreateMarker(document);
				span->innerText = visual;
				parent->insertBefore(MSHTML::IHTMLDOMNodePtr(span), before);
				start = index + 1;
				index = text.Find(L'\u00A0', start);
			}
			if (start < text.GetLength())
				node->nodeValue = _variant_t(text.Mid(start));
			else
				node->removeNode(VARIANT_TRUE);
			changed = true;
			continue;
		}
		for (MSHTML::IHTMLDOMNodePtr child(node->lastChild); child; child = child->previousSibling)
			pending.push_back(child);
	}
	return changed;
}
}
