#pragma once

#include <cstdint>
#include <unordered_map>
#include <vector>

#include "SearchTextSnapshot.h"
#include "SearchTypes.h"

// MSHTML is intentionally confined to this editor-side adapter.  Search Core
// receives only UTF-16 text and opaque source coordinates.
class SearchDocumentAdapter
{
public:
	struct SoftHyphenRectCache {
		struct Block {
			long width, height;
			std::vector<RECT> relativeRects;
		};
		std::unordered_map<long, Block> blocks;
		std::size_t rectCount = 0;
		void Clear() { blocks.clear(); rectCount = 0; }
	};
	static CString ReadSelectionText(MSHTML::IHTMLTxtRangePtr selection);
	static void AppendVisibleCharacterRects(const MSHTML::IHTMLBodyElementPtr& body, const MSHTML::IHTMLTxtRangePtr& scratch,
		const MSHTML::IHTMLElementPtr& block, long width, long height, std::vector<RECT>& rectangles, wchar_t character, SoftHyphenRectCache* cache = nullptr);
	AU::Search::SearchTextSnapshot BuildSnapshot(
		MSHTML::IHTMLDocument2Ptr document,
		std::uint64_t documentGeneration);
	bool RefreshParagraph(MSHTML::IHTMLDocument2Ptr document, MSHTML::IHTMLElementPtr changed,
		AU::Search::SearchTextSnapshot& snapshot, std::uint64_t documentGeneration);
	void Clear();

	// Uses one body-backed source range. It is the parity snapshot for Design
	// search: all text MSHTML exposes through the body range is searchable,
	// including structural text that is not wrapped in a <p>.
	AU::Search::SearchTextSnapshot BuildBodySnapshot(
		MSHTML::IHTMLDocument2Ptr document,
		std::uint64_t documentGeneration);

	// Creates a range from snapshot coordinates without changing the editor
	// selection.  Keeping this separate makes the DOM bridge testable and lets
	// callers decide when a range should become visible to the user.
	bool CreateHitRange(
		MSHTML::IHTMLDocument2Ptr document,
		const AU::Search::SearchTextSnapshot& snapshot,
		const AU::Search::SearchHit& hit,
		MSHTML::IHTMLTxtRangePtr& range) const;

	bool SelectHit(
		MSHTML::IHTMLDocument2Ptr document,
		const AU::Search::SearchTextSnapshot& snapshot,
		const AU::Search::SearchHit& hit) const;

	// Maps one endpoint of an editor range back into the UTF-16 snapshot.
	// useEnd=false reads the range start; true reads its exclusive end.
	bool TryGetSearchOffset(
		const AU::Search::SearchTextSnapshot& snapshot,
		MSHTML::IHTMLTxtRangePtr range,
		bool useEnd,
		std::size_t* searchOffset) const;

	bool TryGetContainerRange(const AU::Search::SearchTextSnapshot& snapshot,
		MSHTML::IHTMLElementPtr container, AU::Search::SearchRange& range) const;

private:
	struct SourceRange {
		std::uint64_t Id;
		MSHTML::IHTMLElementPtr Element;
		long MarkupIndex;
		// Project only blocks whose offsets a caller needs. An empty computed
		// projection means a one-to-one mapping.
		mutable std::vector<int> NativeOffsets;
		mutable bool NativeOffsetsReady = false;
	};
	static bool EnsureNativeOffsets(const AU::Search::SearchTextSnapshot& snapshot,
		const SourceRange& source, const MSHTML::IHTMLTxtRangePtr& blockRange);
	const SourceRange* FindSource(std::uint64_t id) const;
	const SourceRange* FindSource(MSHTML::IHTMLElementPtr element) const;

	std::vector<SourceRange> m_sources;
	std::unordered_map<IUnknown*, std::size_t> m_sourceElementIndexes;
};
