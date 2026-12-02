#include "stdafx.h"

#include <algorithm>
#include <optional>
#include <utility>

#include "SearchDocumentAdapter.h"

namespace {

CComPtr<IUnknown> ElementIdentity(IUnknown* element)
{
	CComPtr<IUnknown> identity;
	if (element) element->QueryInterface(IID_IUnknown, reinterpret_cast<void**>(&identity));
	return identity;
}

// TextRange may return U+0020 for other whitespace. Restore the logical character
// without shifting any UTF-16 offsets.
bool RestoreAlignedSpaces(MSHTML::IHTMLElementPtr element, CString& rangeText)
{
	const MSHTML::IHTMLDOMNodePtr root(element);
	if (!root) return false;
	std::vector<MSHTML::IHTMLDOMNodePtr> pending;
	for (MSHTML::IHTMLDOMNodePtr child(root->lastChild); child; child = child->previousSibling)
		pending.push_back(child);
	const std::wstring_view range(rangeText.GetString(), rangeText.GetLength());
	const bool hasLineBreak = range.find(L'\n') != std::wstring_view::npos;
	CString restored = rangeText;
	std::size_t offset = 0;
	while (!pending.empty())
	{
		auto node = std::move(pending.back());
		pending.pop_back();
		const long type = node->nodeType;
		if (type == 3)
		{
			const _variant_t value(node->nodeValue);
			if (value.vt != VT_BSTR || !value.bstrVal) continue;
			const std::wstring_view raw(value.bstrVal, ::SysStringLen(value.bstrVal));
			if (raw.size() > range.size() - offset) return false;
			const auto segment = range.substr(offset, raw.size());
			if (raw == segment) {
				offset += raw.size();
				continue;
			}
			for (std::size_t index = 0; index < raw.size(); ++index)
			{
				const wchar_t character = raw[index];
				if (character != segment[index])
				{
					if (segment[index] != L' ' || (character != L'\u00A0' && character != L'\u202F' &&
						character != L'\t' && character != L'\n' && character != L'\r' && character != L'\f')) return false;
					restored.SetAt(static_cast<int>(offset + index), character);
				}
			}
			offset += raw.size();
		}
		else if (type == 1)
		{
			// A line break contributes a native range separator, with no text
			// node to advance the aligned DOM cursor.
			if (hasLineBreak && wcscmp(static_cast<LPCWSTR>(_bstr_t(node->nodeName)), L"BR") == 0)
			{
				if (range.substr(offset, 2) == L"\r\n") offset += 2;
				else if (offset < range.size() && range[offset] == L'\n') ++offset;
				continue;
			}
			for (MSHTML::IHTMLDOMNodePtr child(node->lastChild); child; child = child->previousSibling)
				pending.push_back(child);
		}
	}
	if (offset != range.size()) return false;
	rangeText = std::move(restored);
	return true;
}

bool IsSearchBlock(MSHTML::IHTMLElementPtr element)
{
	if (!element)
		return false;
	_bstr_t tagName(element->tagName);
	const auto tag = static_cast<LPCWSTR>(tagName);
	return tag && (_wcsicmp(tag, L"P") == 0 || _wcsicmp(tag, L"TD") == 0 || _wcsicmp(tag, L"TH") == 0);
}

bool IsProjectedWhitespace(wchar_t character)
{
	return character == L' ' || character == L'\u00A0' || character == L'\u202F' ||
		character == L'\t' || character == L'\n' || character == L'\r' || character == L'\f';
}

CString ReadLogicalBlock(MSHTML::IHTMLElementPtr element)
{
	CString text;
	std::vector<MSHTML::IHTMLDOMNodePtr> pending{ MSHTML::IHTMLDOMNodePtr(element) };
	while (!pending.empty()) {
		const auto node = pending.back();
		pending.pop_back();
		if (node->nodeType == 3) {
			const _variant_t value(node->nodeValue);
			if (value.vt == VT_BSTR && value.bstrVal) text.Append(value.bstrVal, ::SysStringLen(value.bstrVal));
		} else if (node->nodeType == 1) {
			const _bstr_t name(node->nodeName);
			if (wcscmp(static_cast<LPCWSTR>(name), L"BR") == 0) text += L"\r\n";
			for (MSHTML::IHTMLDOMNodePtr child(node->lastChild); child; child = child->previousSibling)
				pending.push_back(child);
		}
	}
	return text;
}

std::vector<int> AlignWhitespaceRuns(const CString& logical, const CString& native)
{
	const int logicalLength = logical.GetLength(), nativeLength = native.GetLength();
	std::vector<int> offsets(static_cast<std::size_t>(logicalLength) + 1, -1);
	int logicalIndex = 0, nativeIndex = 0;
	while (logicalIndex < logicalLength || nativeIndex < nativeLength) {
		if (logicalIndex < logicalLength && nativeIndex < nativeLength &&
			!IsProjectedWhitespace(logical[logicalIndex]) && logical[logicalIndex] == native[nativeIndex]) {
			offsets[logicalIndex++] = nativeIndex++;
			continue;
		}
		const int logicalStart = logicalIndex, nativeStart = nativeIndex;
		while (logicalIndex < logicalLength && IsProjectedWhitespace(logical[logicalIndex])) ++logicalIndex;
		while (nativeIndex < nativeLength && IsProjectedWhitespace(native[nativeIndex])) ++nativeIndex;
		if (logicalStart == logicalIndex && nativeStart == nativeIndex)
			return std::vector<int>(offsets.size(), -1);
		if (logicalIndex - logicalStart == nativeIndex - nativeStart) {
			for (int index = logicalStart; index < logicalIndex; ++index)
				offsets[index] = nativeStart + index - logicalStart;
		} else if (logicalStart != logicalIndex && nativeStart != nativeIndex) {
			offsets[logicalStart] = nativeStart;
		}
	}
	offsets.back() = nativeLength;
	return offsets;
}

CString ReadParagraph(MSHTML::IHTMLTxtRangePtr range, MSHTML::IHTMLElementPtr element, std::vector<int>& offsets)
{
	range->moveToElementText(element);
	_bstr_t rangeText(range->text);
	CString text(static_cast<LPCWSTR>(rangeText));
	offsets.clear();
	if (RestoreAlignedSpaces(element, text)) return text;
	auto logical = ReadLogicalBlock(element);
	offsets = AlignWhitespaceRuns(logical, text);
	return logical;
}

std::optional<std::size_t> LogicalOffset(const std::vector<int>& offsets, std::size_t native)
{
	if (offsets.empty()) return native;
	for (std::size_t index = 0; index < offsets.size(); ++index)
		if (offsets[index] >= 0 && static_cast<std::size_t>(offsets[index]) == native) return index;
	return std::nullopt;
}

std::optional<std::size_t> NativeOffset(const std::vector<int>& offsets, std::size_t logical)
{
	if (offsets.empty()) return logical;
	if (logical >= offsets.size() || offsets[logical] < 0) return std::nullopt;
	return static_cast<std::size_t>(offsets[logical]);
}

bool TryMoveRangeAfterInlineImage(
	MSHTML::IHTMLBodyElementPtr body,
	MSHTML::IHTMLElementPtr source,
	std::size_t textOffset,
	MSHTML::IHTMLTxtRangePtr& range)
{
	MSHTML::IHTMLElement2Ptr source2(source);
	MSHTML::IHTMLElementCollectionPtr images(source2 ? source2->getElementsByTagName(L"IMG") : MSHTML::IHTMLElementCollectionPtr());
	if (!body || !source || !images)
		return false;
	// Text snapshots omit IMG. At one textual offset, a collapsed insertion is
	// intentionally right-affine: choose the boundary after the last IMG in
	// this source element, so it cannot consume any adjacent inline control.
	bool found = false;

	for (long index = 0; index < images->length; ++index)
	{
		MSHTML::IHTMLElementPtr element(images->item(index));
		if (!element)
			continue;
		_bstr_t tagName(element->tagName);
		if (_wcsicmp(static_cast<LPCWSTR>(tagName), L"IMG") != 0)
			continue;
		MSHTML::IHTMLTxtRangePtr candidate(body->createTextRange());
		MSHTML::IHTMLTxtRangePtr prefix(body->createTextRange());
		if (!candidate || !prefix)
			return false;
		candidate->moveToElementText(element);
		candidate->collapse(VARIANT_FALSE);
		prefix->moveToElementText(source);
		prefix->setEndPoint(L"EndToEnd", candidate);
		_bstr_t prefixText(prefix->text);
		if (static_cast<std::size_t>(prefixText.length()) == textOffset)
		{
			range = candidate;
			found = true;
		}
	}
	return found;
}

bool TryDirectTextEndpoint(const MSHTML::IHTMLTxtRangePtr& sourceRange,
	long textOffset, MSHTML::IHTMLTxtRangePtr& endpoint)
{
	MSHTML::IHTMLTxtRangePtr direct(endpoint->duplicate());
	if (!direct || direct->move(L"character", textOffset) != textOffset) return false;
	MSHTML::IHTMLTxtRangePtr prefix(sourceRange->duplicate());
	if (!prefix) return false;
	prefix->setEndPoint(L"EndToEnd", direct);
	if (_bstr_t(prefix->text).length() != static_cast<unsigned long>(textOffset)) return false;
	MSHTML::IHTMLTxtRangePtr previous(endpoint->duplicate());
	if (!previous || previous->move(L"character", textOffset - 1) != textOffset - 1) return false;
	prefix->setEndPoint(L"EndToEnd", previous);
	if (_bstr_t(prefix->text).length() >= static_cast<unsigned long>(textOffset)) return false;
	endpoint = direct;
	return true;
}

bool MoveToInsideParagraphEdge(MSHTML::IHTMLElementPtr paragraph,
	MSHTML::_ELEMENT_ADJACENCY edge, const MSHTML::IHTMLTxtRangePtr& range)
{
	MSHTML::IMarkupServicesPtr services(paragraph->document);
	MSHTML::IMarkupPointerPtr anchor;
	return services && SUCCEEDED(services->CreateMarkupPointer(&anchor)) && anchor &&
		SUCCEEDED(anchor->MoveAdjacentToElement(paragraph, edge)) &&
		SUCCEEDED(services->MoveRangeToPointers(anchor, anchor, range));
}

bool MoveRangeStartToTextOffset(
	MSHTML::IHTMLBodyElementPtr body,
	MSHTML::IHTMLElementPtr source,
	std::size_t textOffset,
	MSHTML::IHTMLTxtRangePtr& range,
	bool useRightEndpoint = false,
	bool preferAfterInlineImage = false)
{
	range = body ? body->createTextRange() : MSHTML::IHTMLTxtRangePtr();
	if (!range || !source)
		return false;
	range->moveToElementText(source);
	range->collapse(VARIANT_TRUE);
	if (preferAfterInlineImage && TryMoveRangeAfterInlineImage(body, source, textOffset, range))
		return true;
	if (textOffset == 0)
	{
		// Collapsing a range at a paragraph boundary can leave the insertion
		// on the outside of its opening tag, especially after an empty block.
		// Assign the exact markup boundary inside the paragraph.
		if (preferAfterInlineImage && IsSearchBlock(source))
			return MoveToInsideParagraphEdge(source, MSHTML::ELEM_ADJ_AfterBegin, range);
		return true;
	}
	// MSHTML's character movement counts inline controls (notably IMG), while
	// IHTMLTxtRange::text omits them. This applies to fbw_body as well as BODY:
	// find the first DOM position whose text prefix reaches the UTF-16 snapshot
	// offset instead of assuming the two coordinate systems are identical.
	MSHTML::IHTMLTxtRangePtr limit(body->createTextRange());
	if (!limit)
		return false;
	limit->moveToElementText(source);
	_bstr_t bodyText(limit->text);
	if (preferAfterInlineImage && textOffset == bodyText.length() && IsSearchBlock(source))
		return MoveToInsideParagraphEdge(source, MSHTML::ELEM_ADJ_BeforeEnd, range);
	// Most text has a direct character endpoint. Accept it only if the
	// measured prefix reaches the requested offset there for the first time.
	// Inline controls, surrogate pairs and ambiguous boundaries retain the
	// same search and endpoint affinities as the general path below.
	if (textOffset <= bodyText.length() && textOffset <= static_cast<std::size_t>(LONG_MAX) &&
		TryDirectTextEndpoint(limit, static_cast<long>(textOffset), range))
		return true;
	// htmlfile/MSHTML on older engines does not reliably accept LONG_MAX here;
	// it may corrupt the range stack instead of simply clamping at body end.
	// Text length plus one position per element safely bounds the additional
	// invisible character positions (IMG and block boundaries) that move()
	// counts but IHTMLTxtRange::text does not expose.
	MSHTML::IHTMLDocument2Ptr document(MSHTML::IHTMLElementPtr(body)->document);
	MSHTML::IHTMLElementCollectionPtr elements(document ? document->all : MSHTML::IHTMLElementCollectionPtr());
	const long elementCount = elements ? elements->length : 0;
	const std::size_t boundedLength = static_cast<std::size_t>(bodyText.length()) +
		static_cast<std::size_t>(elementCount < 0 ? 0 : elementCount) + 16;
	const long upperBound = boundedLength > static_cast<std::size_t>(LONG_MAX)
		? LONG_MAX : static_cast<long>(boundedLength);
	long lower = 0;
	long upper = upperBound;
	while (lower < upper)
	{
		const long middle = lower + (upper - lower) / 2;
		MSHTML::IHTMLTxtRangePtr endpoint(body->createTextRange());
		MSHTML::IHTMLTxtRangePtr prefix(body->createTextRange());
		if (!endpoint || !prefix)
			return false;
		endpoint->moveToElementText(source);
		endpoint->collapse(VARIANT_TRUE);
		endpoint->move(L"character", middle);
		prefix->moveToElementText(source);
		prefix->setEndPoint(L"EndToEnd", endpoint);
		_bstr_t prefixText(prefix->text);
		if (static_cast<std::size_t>(prefixText.length()) < textOffset)
			lower = middle + 1;
		else
			upper = middle;
	}
	MSHTML::IHTMLTxtRangePtr resolvedEndpoint(body->createTextRange());
	if (!resolvedEndpoint)
		return false;
	resolvedEndpoint->moveToElementText(source);
	resolvedEndpoint->collapse(VARIANT_TRUE);
	resolvedEndpoint->move(L"character", lower);
	// At a block boundary MSHTML can report the first position *after* the
	// requested text offset. Starts use left affinity; exclusive ends retain
	// the right affinity so a replacement never swallows an adjacent control.
	MSHTML::IHTMLTxtRangePtr resolvedPrefix(body->createTextRange());
	if (!resolvedPrefix)
		return false;
	resolvedPrefix->moveToElementText(source);
	resolvedPrefix->setEndPoint(L"EndToEnd", resolvedEndpoint);
	_bstr_t resolvedText(resolvedPrefix->text);
	if (!useRightEndpoint && static_cast<std::size_t>(resolvedText.length()) > textOffset)
		resolvedEndpoint->move(L"character", -1);
	range = resolvedEndpoint;
	return true;
}

}

CString SearchDocumentAdapter::ReadSelectionText(MSHTML::IHTMLTxtRangePtr selection)
{
	const CString selected(static_cast<LPCWSTR>(_bstr_t(selection->text)));
	auto paragraph = selection->parentElement();
	while (paragraph && !IsSearchBlock(paragraph)) paragraph = paragraph->parentElement;
	if (!paragraph) return selected;
	auto prefix = selection->duplicate();
	std::vector<int> offsets;
	const CString text = ReadParagraph(prefix, paragraph, offsets);
	if (selection->compareEndPoints(L"StartToStart", prefix) < 0 ||
		selection->compareEndPoints(L"EndToEnd", prefix) > 0) return selected;
	prefix->setEndPoint(L"EndToEnd", selection);
	const auto finish = static_cast<int>(_bstr_t(prefix->text).length());
	if (finish < selected.GetLength()) return CString();
	const auto start = LogicalOffset(offsets, finish - selected.GetLength());
	const auto end = LogicalOffset(offsets, finish);
	if (!start || !end || *end < *start || *end > static_cast<std::size_t>(text.GetLength())) return CString();
	return text.Mid(static_cast<int>(*start), static_cast<int>(*end - *start));
}

void SearchDocumentAdapter::AppendVisibleNbspRects(MSHTML::IHTMLBodyElementPtr body, MSHTML::IHTMLTxtRangePtr scratch,
	MSHTML::IHTMLElementPtr block, long width, long height, std::vector<RECT>& rectangles)
{
	MSHTML::IHTMLElement2Ptr layout(block);
	const auto bounds = layout ? layout->getBoundingClientRect() : MSHTML::IHTMLRectPtr();
	if (!bounds || bounds->bottom <= 0 || bounds->top >= height) return;
	std::vector<int> offsets;
	const auto text = ReadParagraph(scratch, block, offsets);
	for (int index = text.Find(L'\u00A0'); index >= 0; index = text.Find(L'\u00A0', index + 1)) {
		const auto start = NativeOffset(offsets, index), end = NativeOffset(offsets, index + 1);
		if (!start || !end || *end != *start + 1) continue;
		MSHTML::IHTMLTxtRangePtr range, finish;
		if (!MoveRangeStartToTextOffset(body, block, *start, range, false) ||
			!MoveRangeStartToTextOffset(body, block, *end, finish, true)) continue;
		range->setEndPoint(L"EndToEnd", finish);
		const auto metrics = MSHTML::IHTMLTextRangeMetrics2Ptr(range);
		const auto slot = metrics ? metrics->getBoundingClientRect() : MSHTML::IHTMLRectPtr();
		if (!slot) continue;
		if (slot->top >= height) break;
		if (slot->bottom > 0 && slot->right > 0 && slot->left < width && slot->right > slot->left)
			rectangles.push_back({slot->left, slot->top, slot->right, slot->bottom});
	}
}

AU::Search::SearchTextSnapshot SearchDocumentAdapter::BuildSnapshot(
	MSHTML::IHTMLDocument2Ptr document,
	std::uint64_t documentGeneration)
{
	Clear();
	AU::Search::SearchTextSnapshotBuilder builder(documentGeneration);
	if (!document || !document->body)
		return std::move(builder).Build();

	MSHTML::IHTMLBodyElementPtr body(document->body);
	MSHTML::IHTMLElementPtr searchRoot(MSHTML::IHTMLDocument3Ptr(document)->getElementById(L"fbw_body"));
	if (!searchRoot)
		searchRoot = MSHTML::IHTMLElementPtr(body);
	MSHTML::IHTMLElement2Ptr root(searchRoot);
	MSHTML::IHTMLElementCollectionPtr paragraphs(root ? root->getElementsByTagName(L"P") : nullptr);
	MSHTML::IHTMLTxtRangePtr range(body ? body->createTextRange() : nullptr);
	if (!paragraphs || !range)
		return std::move(builder).Build();
	const auto collect = [&](MSHTML::IHTMLElementCollectionPtr elements, bool cells) {
		const long count = elements ? elements->length : 0;
		for (long index = 0; index < count; ++index)
		{
			MSHTML::IHTMLElementPtr element(elements->item(index));
			if (!element) continue;
			// A cell with paragraphs already contributes their individual
			// ranges. FB2 cells normally contain inline text directly.
			if (cells && MSHTML::IHTMLElement2Ptr(element)->getElementsByTagName(L"P")->length != 0) continue;
			m_sources.push_back({ 0, element, element->sourceIndex, {} });
		}
	};
	collect(paragraphs, false);
	const auto paragraphCount = m_sources.size();
	collect(root->getElementsByTagName(L"TD"), true);
	collect(root->getElementsByTagName(L"TH"), true);
	if (m_sources.size() != paragraphCount)
		std::sort(m_sources.begin(), m_sources.end(), [](const SourceRange& left, const SourceRange& right) {
			return left.MarkupIndex < right.MarkupIndex;
		});

	bool hasPreviousParagraph = false;
	for (std::size_t index = 0; index < m_sources.size(); ++index)
	{
		auto& source = m_sources[index];
		const CString paragraphText = ReadParagraph(range, source.Element, source.NativeOffsets);
		if (hasPreviousParagraph)
			builder.AppendUnmapped(L"\n");
		hasPreviousParagraph = true;

		source.Id = index + 1;
		const auto identity = ElementIdentity(source.Element.GetInterfacePtr());
		if (identity) m_sourceElementIndexes[identity.p] = index;
		builder.Append(
			std::wstring_view(static_cast<LPCWSTR>(paragraphText), paragraphText.GetLength()),
			{ source.Id, 0 });
	}

	return std::move(builder).Build();
}

bool SearchDocumentAdapter::RefreshParagraph(MSHTML::IHTMLDocument2Ptr document,
	MSHTML::IHTMLElementPtr changed, AU::Search::SearchTextSnapshot& snapshot,
	std::uint64_t documentGeneration) try
{
	MSHTML::IHTMLElementPtr paragraph = changed;
	while (paragraph && !IsSearchBlock(paragraph)) paragraph = paragraph->parentElement;
	const SourceRange* source = FindSource(paragraph);
	if (!source || paragraph->sourceIndex != source->MarkupIndex) return false;
	const std::size_t index = static_cast<std::size_t>(source->Id - 1);
	if (index >= snapshot.Segments.size() || snapshot.Segments[index].DocumentStart.SourceId != source->Id)
		return false;

	// Nested paragraphs invalidate more than one searchable range.
	if (index + 1 < m_sources.size())
	{
		const auto& next = m_sources[index + 1];
		if (next.Element->sourceIndex != next.MarkupIndex || paragraph->contains(next.Element) == VARIANT_TRUE)
			return false;
	}
	for (MSHTML::IHTMLElementPtr parent(paragraph->parentElement); parent; parent = parent->parentElement)
		if (FindSource(parent)) return false;
	MSHTML::IHTMLElementCollectionPtr descendants(MSHTML::IHTMLElement2Ptr(paragraph)->getElementsByTagName(L"P"));
	if (!descendants || descendants->length != 0) return false;

	MSHTML::IHTMLBodyElementPtr body(document->body);
	MSHTML::IHTMLTxtRangePtr range(body ? body->createTextRange() : nullptr);
	if (!range) return false;
	std::vector<int> offsets;
	const CString text = ReadParagraph(range, paragraph, offsets);
	std::wstring replacement(static_cast<LPCWSTR>(text), text.GetLength());
	auto& segment = snapshot.Segments[index];
	const auto oldLength = segment.Length;
	const auto newLength = replacement.size();
	snapshot.Text.replace(segment.SearchOffset, oldLength, replacement);
	m_sources[index].NativeOffsets = std::move(offsets);
	segment.Length = newLength;
	for (std::size_t following = index + 1; following < snapshot.Segments.size(); ++following)
		snapshot.Segments[following].SearchOffset = snapshot.Segments[following].SearchOffset - oldLength + newLength;
	snapshot.DocumentGeneration = documentGeneration;
	return true;
}
catch (const _com_error&)
{
	return false;
}

void SearchDocumentAdapter::Clear()
{
	m_sourceElementIndexes.clear();
	m_sources.clear();
}

AU::Search::SearchTextSnapshot SearchDocumentAdapter::BuildBodySnapshot(
	MSHTML::IHTMLDocument2Ptr document,
	std::uint64_t documentGeneration)
{
	Clear();
	AU::Search::SearchTextSnapshotBuilder builder(documentGeneration);
	if (!document || !document->body)
		return std::move(builder).Build();

	MSHTML::IHTMLBodyElementPtr body(document->body);
	MSHTML::IHTMLElementPtr searchRoot(MSHTML::IHTMLDocument3Ptr(document)->getElementById(L"fbw_body"));
	if (!searchRoot)
		searchRoot = MSHTML::IHTMLElementPtr(body);
	MSHTML::IHTMLTxtRangePtr range(body ? body->createTextRange() : MSHTML::IHTMLTxtRangePtr());
	if (!body || !searchRoot || !range)
		return std::move(builder).Build();
	range->moveToElementText(searchRoot);
	_bstr_t rangeText(range->text);
	CString text(static_cast<LPCWSTR>(rangeText));
	const std::uint64_t sourceId = 1;
	m_sources.push_back({ sourceId, searchRoot, searchRoot->sourceIndex, {} });
	const auto identity = ElementIdentity(searchRoot.GetInterfacePtr());
	if (identity) m_sourceElementIndexes[identity.p] = 0;
	builder.Append(
		std::wstring_view(static_cast<LPCWSTR>(text), text.GetLength()),
		{ sourceId, 0 });
	return std::move(builder).Build();
}

bool SearchDocumentAdapter::CreateHitRange(
	MSHTML::IHTMLDocument2Ptr document,
	const AU::Search::SearchTextSnapshot& snapshot,
	const AU::Search::SearchHit& hit,
	MSHTML::IHTMLTxtRangePtr& range) const
{
	range = NULL;
	if (!document || !document->body)
		return false;

	AU::Search::SearchDocumentPosition start = {};
	if (!snapshot.TryGetDocumentPosition(hit.Start, &start))
		return false;

	const SourceRange* startSource = FindSource(start.SourceId);
	if (startSource == NULL || !startSource->Element)
		return false;
	const auto nativeStart = NativeOffset(startSource->NativeOffsets, start.SourceOffset);
	if (!nativeStart) return false;

	MSHTML::IHTMLBodyElementPtr body(document->body);
	if (!MoveRangeStartToTextOffset(body, startSource->Element, *nativeStart, range, false, hit.Length == 0))
		return false;
	if (hit.Length != 0)
	{
		AU::Search::SearchDocumentPosition end = {};
		if (!snapshot.TryGetDocumentPosition(hit.Start + hit.Length, &end))
			return false;
		const SourceRange* endSource = FindSource(end.SourceId);
		if (endSource == NULL || !endSource->Element)
			return false;
		const auto nativeEnd = NativeOffset(endSource->NativeOffsets, end.SourceOffset);
		if (!nativeEnd) return false;
		if (startSource == endSource && (*nativeEnd < *nativeStart || *nativeEnd - *nativeStart != hit.Length))
			return false;
		// Collapsed runs must never cause a replacement of different DOM
		// text. Reject hits spanning boundaries with no exact native mapping.
		for (std::uint64_t id = start.SourceId; id <= end.SourceId; ++id) {
			const auto& offsets = FindSource(id)->NativeOffsets;
			if (offsets.empty()) continue;
			const auto first = offsets.begin() + (id == start.SourceId ? start.SourceOffset : 0);
			const auto last = id == end.SourceId ? offsets.begin() + end.SourceOffset + 1 : offsets.end();
			if (std::find(first, last, -1) != last) return false;
		}
		MSHTML::IHTMLTxtRangePtr endRange;
		if (!MoveRangeStartToTextOffset(body, endSource->Element, *nativeEnd, endRange, true))
			return false;
		range->setEndPoint(L"EndToEnd", endRange);
		// At block and inline boundaries MSHTML can represent the same visible
		// text with a start outside its container. Assigning text then inserts
		// it in the preceding container. Reconstruct from the end only when the
		// resulting text and markup are identical; ambiguous ranges retain the
		// original representation.
		if (start.SourceId == end.SourceId && hit.Length <= static_cast<std::size_t>(LONG_MAX))
		{
			MSHTML::IHTMLTxtRangePtr inside(range->duplicate());
			if (inside)
			{
				inside->collapse(VARIANT_FALSE);
				inside->moveStart(L"character", -static_cast<long>(hit.Length));
				if (_bstr_t(inside->text) == _bstr_t(range->text) && _bstr_t(inside->htmlText) == _bstr_t(range->htmlText))
					range = inside;
			}
		}
	}
	return true;
}

bool SearchDocumentAdapter::SelectHit(
	MSHTML::IHTMLDocument2Ptr document,
	const AU::Search::SearchTextSnapshot& snapshot,
	const AU::Search::SearchHit& hit) const
{
	MSHTML::IHTMLTxtRangePtr range;
	if (!CreateHitRange(document, snapshot, hit, range))
		return false;
	range->select();
	return true;
}

bool SearchDocumentAdapter::TryGetSearchOffset(
	const AU::Search::SearchTextSnapshot& snapshot,
	MSHTML::IHTMLTxtRangePtr range,
	bool useEnd,
	std::size_t* searchOffset) const
{
	if (!range || searchOffset == NULL)
		return false;
	MSHTML::IHTMLTxtRangePtr endpoint(range->duplicate());
	if (!endpoint)
		return false;
	endpoint->collapse(useEnd ? VARIANT_FALSE : VARIANT_TRUE);

	const auto resolve = [&](const SourceRange& source, bool requireInterior) -> std::optional<bool>
	{
		if (!source.Element)
			return std::nullopt;
		MSHTML::IHTMLDocument2Ptr document(source.Element->document);
		MSHTML::IHTMLBodyElementPtr body(document ? MSHTML::IHTMLBodyElementPtr(document->body) : MSHTML::IHTMLBodyElementPtr());
		MSHTML::IHTMLTxtRangePtr sourceRange(body ? body->createTextRange() : MSHTML::IHTMLTxtRangePtr());
		if (!sourceRange)
			return std::nullopt;
		sourceRange->moveToElementText(source.Element);
		MSHTML::IHTMLTxtRangePtr sourceStart(sourceRange->duplicate());
		MSHTML::IHTMLTxtRangePtr sourceEnd(sourceRange->duplicate());
		sourceStart->collapse(VARIANT_TRUE);
		sourceEnd->collapse(VARIANT_FALSE);
		const long startOrder = endpoint->compareEndPoints(L"StartToStart", sourceStart);
		if (startOrder < 0 || (requireInterior && startOrder == 0)) return std::nullopt;
		const long endOrder = endpoint->compareEndPoints(L"StartToStart", sourceEnd);
		if (endOrder > 0 || (requireInterior && endOrder == 0)) return std::nullopt;
		sourceRange->setEndPoint(L"EndToStart", endpoint);
		_bstr_t prefix(sourceRange->text);
		const auto offset = LogicalOffset(source.NativeOffsets, prefix.length());
		if (!offset) return false;
		return snapshot.TryGetSearchOffset(
			{ source.Id, *offset },
			searchOffset);
	};

	// A strict interior position can be resolved from its enclosing source.
	// Pick the outermost indexed ancestor to retain document-order priority
	// for nested ranges. Element boundaries still need the ordered scan.
	try
	{
		const SourceRange* enclosingSource = nullptr;
		for (MSHTML::IHTMLElementPtr element(endpoint->parentElement()); element; element = element->parentElement)
			if (const SourceRange* candidate = FindSource(element)) enclosingSource = candidate;
		if (enclosingSource)
			if (const auto mapped = resolve(*enclosingSource, true)) return *mapped;
	}
	catch (const _com_error&) { }
	for (const SourceRange& source : m_sources)
		if (const auto mapped = resolve(source, false)) return *mapped;

	// The Find dialog can retain a collapsed MSHTML selection in BODY just
	// before/after #fbw_body.  That selection is outside the snapshot source,
	// but it has an unambiguous document-search meaning: begin/end of the
	// editable document, depending on direction at the caller.
	if (m_sources.size() == 1 && m_sources[0].Element)
	{
		const SourceRange& source = m_sources[0];
		MSHTML::IHTMLDocument2Ptr document(source.Element->document);
		MSHTML::IHTMLBodyElementPtr body(document ? MSHTML::IHTMLBodyElementPtr(document->body) : MSHTML::IHTMLBodyElementPtr());
		MSHTML::IHTMLTxtRangePtr sourceRange(body ? body->createTextRange() : MSHTML::IHTMLTxtRangePtr());
		if (sourceRange)
		{
			sourceRange->moveToElementText(source.Element);
			MSHTML::IHTMLTxtRangePtr sourceStart(sourceRange->duplicate());
			MSHTML::IHTMLTxtRangePtr sourceEnd(sourceRange->duplicate());
			sourceStart->collapse(VARIANT_TRUE);
			sourceEnd->collapse(VARIANT_FALSE);
			if (endpoint->compareEndPoints(L"StartToStart", sourceStart) <= 0)
				return snapshot.TryGetSearchOffset({ source.Id, 0 }, searchOffset);
			if (endpoint->compareEndPoints(L"StartToStart", sourceEnd) >= 0)
			{
				_bstr_t sourceText(sourceRange->text);
				return snapshot.TryGetSearchOffset(
					{ source.Id, static_cast<std::size_t>(sourceText.length()) }, searchOffset);
			}
		}
	}
	return false;
}

bool SearchDocumentAdapter::TryGetContainerRange(const AU::Search::SearchTextSnapshot& snapshot,
	MSHTML::IHTMLElementPtr container, AU::Search::SearchRange& range) const
{
	if (!container) return false;
	const auto first = std::lower_bound(m_sources.begin(), m_sources.end(), container->sourceIndex,
		[](const SourceRange& source, long index) { return source.MarkupIndex < index; });
	const auto inside = [&](const SourceRange& source) { return container->contains(source.Element) == VARIANT_TRUE; };
	if (first == m_sources.end() || !inside(*first)) return false;
	const auto last = std::partition_point(first, m_sources.end(), inside) - 1;
	if (last->Id > snapshot.Segments.size()) return false;
	// Paragraph snapshots use contiguous source IDs; synthetic separators
	// are not segments and therefore do not contribute either boundary.
	const auto& start = snapshot.Segments[static_cast<std::size_t>(first->Id - 1)];
	const auto& end = snapshot.Segments[static_cast<std::size_t>(last->Id - 1)];
	range = AU::Search::SearchRange(start.SearchOffset, end.SearchOffset + end.Length - start.SearchOffset);
	return true;
}

const SearchDocumentAdapter::SourceRange* SearchDocumentAdapter::FindSource(std::uint64_t id) const
{
	return id != 0 && id <= m_sources.size() ? &m_sources[static_cast<std::size_t>(id - 1)] : nullptr;
}

const SearchDocumentAdapter::SourceRange* SearchDocumentAdapter::FindSource(MSHTML::IHTMLElementPtr element) const
{
	if (!element)
		return NULL;
	const auto identity = ElementIdentity(element.GetInterfacePtr());
	const auto found = m_sourceElementIndexes.find(identity.p);
	return found == m_sourceElementIndexes.end() ? NULL : &m_sources[found->second];
}
