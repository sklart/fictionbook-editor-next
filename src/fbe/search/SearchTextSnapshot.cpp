#include "SearchTextSnapshot.h"

#include <algorithm>
#include <utility>

namespace AU {
namespace Search {

bool SearchTextSnapshot::TryGetDocumentPosition(
	std::size_t searchOffset,
	SearchDocumentPosition* position) const
{
	if (position == NULL || searchOffset > Text.size())
		return false;
	// Prefer the right segment at an immediately adjacent boundary. This is
	// important for a non-empty hit that begins exactly at that boundary.
	const auto right = std::lower_bound(Segments.begin(), Segments.end(), searchOffset,
		[](const SearchTextSegment& segment, std::size_t offset) { return segment.SearchOffset < offset; });
	if (right != Segments.end() && searchOffset == right->SearchOffset)
	{
		*position = right->DocumentStart;
		return true;
	}
	if (right == Segments.begin())
		return false;
	const SearchTextSegment& left = *(right - 1);
	const std::size_t offset = searchOffset - left.SearchOffset;
	// The synthetic separator after a terminal empty paragraph represents the
	// boundary after that paragraph. PCRE2 can report `$` at its end; resolve
	// it back to the same explicit zero-length source anchor.
	const bool terminalEmpty = offset == 1 && left.Length == 0 && searchOffset == Text.size();
	if (offset <= left.Length || terminalEmpty)
	{
		position->SourceId = left.DocumentStart.SourceId;
		position->SourceOffset = left.DocumentStart.SourceOffset + (terminalEmpty ? 0 : offset);
		return true;
	}
	return false;
}

bool SearchTextSnapshot::TryGetSearchOffset(
	const SearchDocumentPosition& position,
	std::size_t* searchOffset) const
{
	if (searchOffset == NULL)
		return false;
	for (std::size_t index = 0; index < Segments.size(); ++index)
	{
		const SearchTextSegment& segment = Segments[index];
		if (segment.DocumentStart.SourceId != position.SourceId ||
			position.SourceOffset < segment.DocumentStart.SourceOffset)
			continue;
		const std::size_t offsetInSegment = position.SourceOffset - segment.DocumentStart.SourceOffset;
		if (offsetInSegment > segment.Length)
			continue;
		*searchOffset = segment.SearchOffset + offsetInSegment;
		return true;
	}
	return false;
}

SearchTextSnapshotBuilder::SearchTextSnapshotBuilder(std::uint64_t documentGeneration)
{
	m_snapshot.DocumentGeneration = documentGeneration;
}

void SearchTextSnapshotBuilder::Append(
	std::wstring_view text,
	const SearchDocumentPosition& documentStart)
{
	// Keep an explicit anchor for an empty source paragraph. A zero-length
	// regex hit (^$, ^, $, lookaround) must still map back to its DOM position.
	SearchTextSegment segment = {};
	segment.SearchOffset = m_snapshot.Text.size();
	segment.Length = text.size();
	segment.DocumentStart = documentStart;
	m_snapshot.Segments.push_back(segment);
	m_snapshot.Text += text;
}

void SearchTextSnapshotBuilder::AppendUnmapped(std::wstring_view text)
{
	m_snapshot.Text += text;
}

SearchTextSnapshot SearchTextSnapshotBuilder::Build() &&
{
	return std::move(m_snapshot);
}

}
}
