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
	const MSHTML::IHTMLDOMNodePtr root(element);
	if (!root) return text;

	std::vector<MSHTML::IHTMLDOMNodePtr> pending;
	for (MSHTML::IHTMLDOMNodePtr child(root->lastChild); child; child = child->previousSibling)
		pending.push_back(child);
	while (!pending.empty()) {
		auto node = std::move(pending.back());
		pending.pop_back();
		const long type = node->nodeType;
		if (type == 3) {
			const _variant_t value(node->nodeValue);
			if (value.vt == VT_BSTR && value.bstrVal) text.Append(value.bstrVal, ::SysStringLen(value.bstrVal));
		} else if (type == 1) {
			MSHTML::IHTMLDOMNodePtr child(node->lastChild);
			if (!child && wcscmp(static_cast<LPCWSTR>(_bstr_t(node->nodeName)), L"BR") == 0)
				text += L"\r\n";
			for (; child; child = child->previousSibling)
				pending.push_back(child);
		}
	}
	return text;
}

std::vector<int> AlignWhitespaceRuns(std::wstring_view logical, std::wstring_view native)
{
	const int logicalLength = static_cast<int>(logical.size()), nativeLength = static_cast<int>(native.size());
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

std::vector<int> ProjectOffsets(std::wstring_view logical, const MSHTML::IHTMLTxtRangePtr& blockRange)
{
	const _bstr_t native(blockRange->text);
	const auto rendered = native.length() ? std::wstring_view(static_cast<LPCWSTR>(native), native.length())
		: std::wstring_view();
	// MSHTML may collapse or normalize whitespace. Keep the logical text in
	// the snapshot and relate it to rendered offsets only when needed.
	if (std::equal(logical.begin(), logical.end(), rendered.begin(), rendered.end(),
		[](wchar_t left, wchar_t right) {
			return left == right || (IsProjectedWhitespace(left) && IsProjectedWhitespace(right));
		})) return {};
	return AlignWhitespaceRuns(logical, rendered);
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
	prefix->moveToElementText(paragraph);
	if (selection->compareEndPoints(L"StartToStart", prefix) < 0 ||
		selection->compareEndPoints(L"EndToEnd", prefix) > 0) return selected;
	const CString text = ReadLogicalBlock(paragraph);
	const auto offsets = ProjectOffsets(std::wstring_view(text.GetString(), text.GetLength()), prefix);
	prefix->setEndPoint(L"EndToEnd", selection);
	const auto finish = static_cast<int>(_bstr_t(prefix->text).length());
	if (finish < selected.GetLength()) return CString();
	const auto start = LogicalOffset(offsets, finish - selected.GetLength());
	const auto end = LogicalOffset(offsets, finish);
	if (!start || !end || *end < *start || *end > static_cast<std::size_t>(text.GetLength())) return CString();
	return text.Mid(static_cast<int>(*start), static_cast<int>(*end - *start));
}

// MSHTML can find U+00AD itself, even when it occupies zero pixels. Use the
// native bounded search rather than projecting every character of a long block.
static void AppendVisibleSoftHyphenRects(const MSHTML::IHTMLTxtRangePtr& range,
	const MSHTML::IHTMLRectPtr& bounds, long width, long height, std::vector<RECT>& rectangles, bool wholeBlock)
{
	const auto block = range->duplicate();
	if (!wholeBlock && bounds->top < 0) {
		MSHTML::IHTMLTxtRangePtr first;
		for (const long x : {(std::max)(1L, bounds->left), (std::min)(width - 1, bounds->right)}) {
			auto point = range->duplicate();
			point->moveToPoint(x, 1);
			const auto box = MSHTML::IHTMLTextRangeMetrics2Ptr(point)->getBoundingClientRect();
			if (box && box->top <= 1 && point->compareEndPoints(L"StartToStart", block) >= 0 &&
				point->compareEndPoints(L"StartToEnd", block) < 0 &&
				(!first || point->compareEndPoints(L"StartToStart", first) < 0)) first = point;
		}
		if (first) range->setEndPoint(L"StartToStart", first);
	}
	while (range->findText(L"\u00AD", 0, 0) == VARIANT_TRUE) {
		const bool endOfBlock = range->compareEndPoints(L"EndToEnd", block) >= 0;
		auto slot = MSHTML::IHTMLTextRangeMetrics2Ptr(range)->getBoundingClientRect();
		if (!wholeBlock && slot && slot->top >= height) break;
		// MSHTML may include phantom end-of-paragraph space in a SHY range.
		// Coincident collapsed endpoints prove that the character has no advance.
		// A rendered discretionary hyphen at a wrap has different endpoints.
		if (slot && slot->right > slot->left) {
			auto start = range->duplicate(), finish = range->duplicate();
			start->collapse(VARIANT_TRUE);
			finish->collapse(VARIANT_FALSE);
			const auto first = MSHTML::IHTMLTextRangeMetrics2Ptr(start)->getBoundingClientRect();
			const auto last = MSHTML::IHTMLTextRangeMetrics2Ptr(finish)->getBoundingClientRect();
			if (first && last && first->left == first->right && last->left == last->right &&
				first->left == last->left && first->top == last->top) slot = first;
		}
		if (slot) {
			const RECT rect = {slot->left, slot->top, slot->right, slot->bottom};
			if (rect.left == rect.right && rect.bottom > rect.top &&
				(wholeBlock || (rect.left > 0 && rect.left < width && rect.top >= 0)) &&
				_bstr_t(range->text) == _bstr_t(L"\u00AD")) rectangles.push_back(rect);
		}
		if (range->compareEndPoints(L"StartToEnd", range) == 0 || endOfBlock) break;
		range->collapse(VARIANT_FALSE);
		range->setEndPoint(L"EndToEnd", block);
	}
}

void SearchDocumentAdapter::AppendVisibleCharacterRects(const MSHTML::IHTMLBodyElementPtr& body, const MSHTML::IHTMLTxtRangePtr& scratch,
	const MSHTML::IHTMLElementPtr& block, long width, long height, std::vector<RECT>& rectangles, wchar_t character, SoftHyphenRectCache* cache)
{
	MSHTML::IHTMLElement2Ptr layout(block);
	const auto bounds = layout ? layout->getBoundingClientRect() : MSHTML::IHTMLRectPtr();
	if (!bounds || bounds->bottom <= 0 || bounds->top >= height) return;
	if (character == L'\u00AD') {
		const RECT box = {bounds->left, bounds->top, bounds->right, bounds->bottom};
		const long blockWidth = box.right - box.left, blockHeight = box.bottom - box.top;
		// Cache coordinates relative to the paragraph, so ordinary scrolling only
		// translates cached rectangles. Very large blocks retain bounded probing.
		if (cache && blockHeight > 0 && blockHeight <= height * 2 && blockWidth <= width * 2) {
			const long id = block->sourceIndex;
			auto found = cache->blocks.find(id);
			if (found != cache->blocks.end() && (found->second.width != blockWidth || found->second.height != blockHeight)) {
				cache->rectCount -= found->second.relativeRects.size();
				cache->blocks.erase(found);
				found = cache->blocks.end();
			}
			if (found == cache->blocks.end()) {
				scratch->moveToElementText(block);
				std::vector<RECT> measured;
				AppendVisibleSoftHyphenRects(scratch, bounds, width, height, measured, true);
				if (cache->blocks.size() >= 256 || cache->rectCount + measured.size() > 32768) cache->Clear();
				for (auto& rect : measured) ::OffsetRect(&rect, -box.left, -box.top);
				cache->rectCount += measured.size();
				found = cache->blocks.emplace(id, SoftHyphenRectCache::Block{blockWidth, blockHeight, std::move(measured)}).first;
			}
			for (auto rect : found->second.relativeRects) {
				::OffsetRect(&rect, box.left, box.top);
				if (rect.left > 0 && rect.left < width && rect.top >= 0 && rect.top < height) rectangles.push_back(rect);
			}
			if (cache->rectCount > 32768) cache->Clear();
		} else {
			scratch->moveToElementText(block);
			AppendVisibleSoftHyphenRects(scratch, bounds, width, height, rectangles, false);
		}
		return;
	}
	const auto text = ReadLogicalBlock(block);
	int first = text.Find(character);
	if (first < 0) return;
	scratch->moveToElementText(block);
	const auto offsets = ProjectOffsets(std::wstring_view(text.GetString(), text.GetLength()), scratch);
	for (int index = first; index >= 0; index = text.Find(character, index + 1)) {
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
	if (!paragraphs)
		return std::move(builder).Build();
	bool hasPreviousBlock = false;
	const auto append = [&](SourceRange& source, std::size_t index) {
		const CString text = ReadLogicalBlock(source.Element);
		if (hasPreviousBlock)
			builder.AppendUnmapped(L"\n");
		hasPreviousBlock = true;

		source.Id = index + 1;
		const auto identity = ElementIdentity(source.Element.GetInterfacePtr());
		if (identity) m_sourceElementIndexes[identity.p] = index;
		builder.Append(std::wstring_view(text.GetString(), text.GetLength()), { source.Id, 0 });
	};

	const long paragraphCount = paragraphs->length;
	MSHTML::IHTMLElementCollectionPtr tables(root->getElementsByTagName(L"TABLE"));
	const bool hasTables = tables && tables->length != 0;
	m_sources.reserve(static_cast<std::size_t>(paragraphCount));
	for (long index = 0; index < paragraphCount; ++index) {
		MSHTML::IHTMLElementPtr element(paragraphs->item(index));
		if (!element) continue;
		m_sources.push_back({ 0, element, element->sourceIndex, {} });
		if (!hasTables) append(m_sources.back(), m_sources.size() - 1);
	}

	if (hasTables) {
		const auto collectCells = [&](LPCWSTR name) {
			MSHTML::IHTMLElementCollectionPtr cells(root->getElementsByTagName(name));
			const long count = cells ? cells->length : 0;
			for (long index = 0; index < count; ++index) {
				MSHTML::IHTMLElementPtr cell(cells->item(index));
				// Cells with paragraphs already contribute those paragraphs.
				if (!cell || MSHTML::IHTMLElement2Ptr(cell)->getElementsByTagName(L"P")->length != 0)
					continue;
				m_sources.push_back({ 0, cell, cell->sourceIndex, {} });
			}
		};
		const auto blocksBeforeCells = m_sources.size();
		collectCells(L"TD");
		collectCells(L"TH");
		if (m_sources.size() != blocksBeforeCells)
			std::sort(m_sources.begin(), m_sources.end(), [](const SourceRange& left, const SourceRange& right) {
				return left.MarkupIndex < right.MarkupIndex;
			});
		for (std::size_t index = 0; index < m_sources.size(); ++index)
			append(m_sources[index], index);
	}

	return std::move(builder).Build();
}

bool SearchDocumentAdapter::RefreshParagraph(MSHTML::IHTMLDocument2Ptr document,
	MSHTML::IHTMLElementPtr changed, AU::Search::SearchTextSnapshot& snapshot,
	std::uint64_t documentGeneration) try
{
	if (!document) return false;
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

	const CString text = ReadLogicalBlock(paragraph);
	auto& segment = snapshot.Segments[index];
	const auto oldLength = segment.Length;
	const auto newLength = static_cast<std::size_t>(text.GetLength());
	snapshot.Text.replace(segment.SearchOffset, oldLength, text.GetString(), newLength);
	m_sources[index].NativeOffsets.clear();
	m_sources[index].NativeOffsetsReady = false;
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
	m_sources.push_back({ sourceId, searchRoot, searchRoot->sourceIndex, {}, true });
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

	MSHTML::IHTMLBodyElementPtr body(document->body);
	MSHTML::IHTMLTxtRangePtr projection;
	const auto ensureProjection = [&](const SourceRange& source) {
		if (source.NativeOffsetsReady) return true;
		if (!projection) projection = body->createTextRange();
		if (!projection) return false;
		projection->moveToElementText(source.Element);
		return EnsureNativeOffsets(snapshot, source, projection);
	};

	AU::Search::SearchDocumentPosition start = {};
	if (!snapshot.TryGetDocumentPosition(hit.Start, &start))
		return false;

	const SourceRange* startSource = FindSource(start.SourceId);
	if (!startSource || !startSource->Element || !ensureProjection(*startSource))
		return false;
	const auto nativeStart = NativeOffset(startSource->NativeOffsets, start.SourceOffset);
	if (!nativeStart) return false;

	if (!MoveRangeStartToTextOffset(body, startSource->Element, *nativeStart, range, false, hit.Length == 0))
		return false;
	if (hit.Length != 0)
	{
		AU::Search::SearchDocumentPosition end = {};
		if (!snapshot.TryGetDocumentPosition(hit.Start + hit.Length, &end))
			return false;
		const SourceRange* endSource = FindSource(end.SourceId);
		if (!endSource || !endSource->Element || !ensureProjection(*endSource))
			return false;
		const auto nativeEnd = NativeOffset(endSource->NativeOffsets, end.SourceOffset);
		if (!nativeEnd) return false;
		if (startSource == endSource && (*nativeEnd < *nativeStart || *nativeEnd - *nativeStart != hit.Length))
			return false;
		// Collapsed runs must never cause a replacement of different DOM
		// text. Reject hits spanning boundaries with no exact native mapping.
		for (std::uint64_t id = start.SourceId; id <= end.SourceId; ++id) {
			const auto* source = FindSource(id);
			if (!source || !ensureProjection(*source)) return false;
			const auto& offsets = source->NativeOffsets;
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
		if (!EnsureNativeOffsets(snapshot, source, sourceRange)) return false;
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
				if (snapshot.Segments.empty()) return false;
				return snapshot.TryGetSearchOffset({ source.Id, snapshot.Segments.front().Length }, searchOffset);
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

bool SearchDocumentAdapter::EnsureNativeOffsets(const AU::Search::SearchTextSnapshot& snapshot,
	const SourceRange& source, const MSHTML::IHTMLTxtRangePtr& blockRange)
{
	if (source.NativeOffsetsReady) return true;
	const auto index = static_cast<std::size_t>(source.Id - 1);
	if (index >= snapshot.Segments.size()) return false;
	const auto& segment = snapshot.Segments[index];
	if (segment.DocumentStart.SourceId != source.Id) return false;
	const auto logical = std::wstring_view(snapshot.Text).substr(segment.SearchOffset, segment.Length);
	source.NativeOffsets = ProjectOffsets(logical, blockRange);
	source.NativeOffsetsReady = true;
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
