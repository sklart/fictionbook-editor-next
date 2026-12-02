#include "stdafx.h"

#include <algorithm>

#include "DocumentSearchCoordinator.h"

#include "LiteralSearch.h"
#include "RegexBackend.h"

namespace {

void AppendPreviewText(std::wstring& normalized, std::wstring_view text, std::size_t* offsets)
{
	bool previousWasSpace = false;
	for (wchar_t character : text)
	{
		*offsets++ = normalized.size();
		if (character == L'\r' || character == L'\n' || character == L'\t')
			character = L' ';
		if (character == L' ' && previousWasSpace)
			continue;
		normalized += character;
		previousWasSpace = character == L' ';
	}
	*offsets = normalized.size();
}

}

DocumentSearchCoordinator::Preview DocumentSearchCoordinator::BuildPreview(const AU::Search::SearchHit& hit) const
{
	const std::wstring& text = m_snapshot.Text;
	const std::size_t context = 40;
	const std::size_t previewMatchLimit = 1024;
	const auto avoidSplit = [&](std::size_t offset) {
		return offset > 0 && offset < text.size() && text[offset] >= 0xDC00 && text[offset] <= 0xDFFF &&
			text[offset - 1] >= 0xD800 && text[offset - 1] <= 0xDBFF ? offset - 1 : offset;
	};
	const std::size_t start = avoidSplit(hit.Start > context ? hit.Start - context : 0);
	const std::size_t matchEnd = avoidSplit(hit.Start + (std::min)(hit.Length, previewMatchLimit));
	const std::size_t end = avoidSplit((std::min)(text.size(), matchEnd + (matchEnd == hit.Start + hit.Length ? context : 0)));
	// Paragraph boundaries are searchable, but a list-view cell cannot render
	// them. Keep the context readable and make the matched fragment explicit.
	Preview preview;
	std::vector<std::size_t> offsets(end - start + 1);
	const auto append = [&](std::size_t from, std::size_t to) {
		AppendPreviewText(preview.Text, std::wstring_view(text).substr(from, to - from),
			offsets.data() + (from - start));
	};
	if (start != 0) preview.Text += L'\x2026';
	append(start, hit.Start);
	preview.MatchStart = preview.Text.size();
	append(hit.Start, matchEnd);
	preview.MatchLength = preview.Text.size() - preview.MatchStart;
	append(matchEnd, end);
	if (end != text.size()) preview.Text += L'\x2026';
	std::size_t first = m_results.FindFirstAtOrAfter(start);
	if (first > 0) --first;
	for (std::size_t index = first; const auto* candidate = m_results.GetAt(index); ++index)
	{
		const auto& match = candidate->Hit;
		if (match.Start > end) break;
		const std::size_t finish = match.Start + match.Length;
		if (finish < start || (match.Length != 0 && (finish == start || match.Start == end))) continue;
		const std::size_t low = offsets[(std::max)(match.Start, start) - start];
		const std::size_t high = offsets[(std::min)(finish, end) - start];
		if (high > low || match.Length == 0) preview.Highlights.emplace_back(low, high - low);
	}
	return preview;
}

bool DocumentSearchCoordinator::Rebuild(
	MSHTML::IHTMLDocument2Ptr document,
	std::uint64_t documentGeneration,
	const AU::Search::SearchQuery& query,
	std::wstring* errorText,
	const AU::Search::SearchRange* scopeRange)
{
	if (errorText != NULL)
		errorText->clear();
	++m_searchQueryRunCount;
	m_session.SetQuery(query);
	EnsureSnapshot(document, documentGeneration);

	std::vector<AU::Search::SearchHit> hits;
	if (!CollectHits(query, hits, errorText, scopeRange))
	{
		m_session.Invalidate();
		m_results.Invalidate();
		m_previewCache.clear();
		return false;
	}
	m_session.SetHits(hits, documentGeneration);
	std::vector<AU::Search::SearchResult> results;
	results.reserve(hits.size());
	for (std::size_t index = 0; index < hits.size(); ++index)
	{
		AU::Search::SearchResult result = {};
		result.Hit = hits[index];
		// Section is optional Results-pane presentation metadata. Matching,
		// navigation and replacement must remain independent of DOM ancestry.
		result.Section.clear();
		results.push_back(result);
	}
	m_results.SetResults(results, documentGeneration);
	// SearchResults keeps matching/navigation data only.  Preview text is
	// presentation work and is populated lazily by the owner-data ListView.
	m_previewCache.clear();
	return true;
}

bool DocumentSearchCoordinator::CountMatches(const AU::Search::SearchQuery& query, std::size_t& count,
	const AU::Search::SearchRange* scopeRange) const
{
	std::vector<AU::Search::SearchHit> hits;
	if (!CollectHits(query, hits, nullptr, scopeRange)) return false;
	count = hits.size();
	return true;
}

bool DocumentSearchCoordinator::CollectHits(const AU::Search::SearchQuery& query,
	std::vector<AU::Search::SearchHit>& hits, std::wstring* errorText,
	const AU::Search::SearchRange* scopeRange) const
{
	if (query.Mode == AU::Search::SearchMode::Literal)
	{
		hits = AU::Search::FindLiteralMatches(m_snapshot.Text, query);
	}
	else
	{
		AU::RegexBackend::Options options;
		options.Pattern = query.WholeWord ? AU::RegexBackend::BuildWholeWordRegexPattern(query.Text.c_str()) : CString(query.Text.c_str());
		options.IgnoreCase = query.MatchCase ? VARIANT_FALSE : VARIANT_TRUE;
		options.Global = VARIANT_TRUE;
		options.Multiline = query.Multiline ? VARIANT_TRUE : VARIANT_FALSE;
		options.UnicodeProperties = query.UnicodeProperties;
		// The last mapped paragraph can start exactly at subject end. Permit
		// ^ there without appending a fake newline that also creates a second $.
		options.TerminalEmptyParagraph = !m_snapshot.Segments.empty() && m_snapshot.Segments.back().Length == 0;

		CSimpleArray<AU::RegexBackend::MatchData> matches;
		CString regexError;
		if (!AU::RegexBackend::ExecuteText(options, m_snapshot.Text, matches, regexError))
		{
			if (errorText != NULL)
				*errorText = static_cast<LPCWSTR>(regexError);
			return false;
		}
		AU::RegexBackend::BuildSearchHits(matches, hits);
	}

	if (scopeRange != NULL)
	{
		hits.erase(std::remove_if(hits.begin(), hits.end(), [&](const AU::Search::SearchHit& hit) {
			return !AU::Search::IsHitInsideRange(hit, *scopeRange);
		}), hits.end());
	}
	return true;
}

void DocumentSearchCoordinator::EnsureSnapshot(
	MSHTML::IHTMLDocument2Ptr document, std::uint64_t documentGeneration)
{
	if (m_snapshotDocument == document && m_snapshot.DocumentGeneration == documentGeneration)
		return;
	// The editable FB2 content consists of paragraphs in #fbw_body. Keeping
	// them as separate sources excludes host metadata and preserves paragraph
	// boundaries, while query changes reuse this DOM-derived snapshot.
	if (m_snapshotDocument == document && m_dirtyScope && !m_waitingForDirtyRange &&
		m_adapter.RefreshParagraph(document, m_dirtyScope, m_snapshot, documentGeneration))
	{
		m_dirtyScope = nullptr;
		return;
	}
	ClearSnapshot();
	m_snapshot = m_adapter.BuildSnapshot(document, documentGeneration);
	m_snapshotDocument = document;
	++m_snapshotBuildCount;
}

const AU::Search::SearchTextSnapshot& DocumentSearchCoordinator::GetSnapshot() const
{
	return m_snapshot;
}

const AU::Search::SearchSession& DocumentSearchCoordinator::GetSession() const
{
	return m_session;
}

const AU::Search::SearchResults& DocumentSearchCoordinator::GetResults() const
{
	return m_results;
}

bool DocumentSearchCoordinator::GetResultPreview(
	std::size_t index,
	std::wstring* preview,
	std::size_t* matchStart,
	std::size_t* matchLength,
	std::vector<AU::Search::SearchRange>* highlights) const
{
	const AU::Search::SearchResult* result = m_results.GetAt(index);
	if (result == NULL)
		return false;
	auto cached = m_previewCache.find(index);
	if (cached == m_previewCache.end())
		cached = m_previewCache.emplace(index, BuildPreview(result->Hit)).first;
	const Preview& row = cached->second;
	if (preview != NULL)
		*preview = row.Text;
	if (matchStart != NULL)
		*matchStart = row.MatchStart;
	if (matchLength != NULL)
		*matchLength = row.MatchLength;
	if (highlights != nullptr)
		*highlights = row.Highlights;
	return true;
}

std::size_t DocumentSearchCoordinator::GetCachedPreviewCountForTest() const
{
	return m_previewCache.size();
}

std::size_t DocumentSearchCoordinator::GetSnapshotBuildCountForTest() const
{
	return m_snapshotBuildCount;
}

std::size_t DocumentSearchCoordinator::GetSearchQueryRunCountForTest() const
{
	return m_searchQueryRunCount;
}

std::size_t DocumentSearchCoordinator::GetSelectedResultIndex() const
{
	return m_results.GetSelectedIndex();
}

const AU::Search::SearchHit* DocumentSearchCoordinator::SelectFromOffset(
	MSHTML::IHTMLDocument2Ptr document,
	std::uint64_t documentGeneration,
	std::size_t offset,
	AU::Search::SearchDirection direction,
	bool* wrapped,
	bool skipZeroLengthAtOffset,
	const AU::Search::SearchRange* protectedPositions)
{
	const AU::Search::SearchHit* hit = m_session.SelectNearestFor(
		documentGeneration, offset, direction, wrapped, skipZeroLengthAtOffset, protectedPositions);
	if (hit == NULL || !m_adapter.SelectHit(document, m_snapshot, *hit))
		return NULL;
	for (std::size_t index = m_results.FindFirstAtOrAfter(hit->Start);
	     const auto* result = m_results.GetAt(index); ++index)
	{
		if (result->Hit.Start != hit->Start)
			break;
		if (result->Hit == *hit)
		{
			m_results.Select(index);
			break;
		}
	}
	return hit;
}

const AU::Search::SearchHit* DocumentSearchCoordinator::SelectFromRange(
	MSHTML::IHTMLDocument2Ptr document,
	std::uint64_t documentGeneration,
	MSHTML::IHTMLTxtRangePtr range,
	AU::Search::SearchDirection direction,
	bool* wrapped,
	bool skipZeroLengthAtOffset)
{
	std::size_t offset = 0;
	if (!m_adapter.TryGetSearchOffset(
		m_snapshot, range, direction == AU::Search::SearchDirection::Forward, &offset))
	{
		// A newly created MSHTML selection can sit on BODY (outside #fbw_body).
		// It is still a valid Find starting point: begin at the editable boundary
		// rather than reporting "not found" while Find All sees the same hits.
		offset = direction == AU::Search::SearchDirection::Forward
			? 0
			: m_snapshot.Text.size();
	}
	return SelectFromOffset(document, documentGeneration, offset, direction, wrapped, skipZeroLengthAtOffset);
}

const AU::Search::SearchResult* DocumentSearchCoordinator::SelectResult(
	MSHTML::IHTMLDocument2Ptr document,
	std::uint64_t documentGeneration,
	std::size_t index)
{
	if (!m_results.IsValidFor(documentGeneration))
		return NULL;
	const AU::Search::SearchResult* result = m_results.Select(index);
	if (result == NULL || !m_adapter.SelectHit(document, m_snapshot, result->Hit))
		return NULL;
	return result;
}

bool DocumentSearchCoordinator::CreateResultRange(
	MSHTML::IHTMLDocument2Ptr document,
	std::uint64_t documentGeneration,
	std::size_t index,
	MSHTML::IHTMLTxtRangePtr& range) const
{
	range = NULL;
	if (!m_results.IsValidFor(documentGeneration))
		return false;
	const AU::Search::SearchResult* result = m_results.GetAt(index);
	return result != NULL && m_adapter.CreateHitRange(document, m_snapshot, result->Hit, range);
}

void DocumentSearchCoordinator::ClearSnapshot()
{
	m_snapshot = AU::Search::SearchTextSnapshot();
	m_snapshotDocument = NULL;
	m_dirtyScope = nullptr;
	m_waitingForDirtyRange = false;
	m_adapter.Clear();
}

void DocumentSearchCoordinator::NoteDirtyScope(MSHTML::IHTMLElementPtr scope)
{
	if (!m_waitingForDirtyRange) return;
	m_waitingForDirtyRange = false;
	if (!scope || (m_dirtyScope && m_dirtyScope != scope))
		ClearSnapshot();
	else
		m_dirtyScope = scope;
}

void DocumentSearchCoordinator::InvalidateResults()
{
	m_session.Invalidate();
	m_results.Invalidate();
	m_previewCache.clear();
}

void DocumentSearchCoordinator::Invalidate(bool waitForDirtyRange)
{
	if (waitForDirtyRange && m_snapshotDocument)
		m_waitingForDirtyRange = true;
	else
		ClearSnapshot();
	InvalidateResults();
}

bool DocumentSearchCoordinator::TryGetSearchRange(
	std::uint64_t documentGeneration,
	MSHTML::IHTMLTxtRangePtr range,
	AU::Search::SearchRange* searchRange) const
{
	if (searchRange == NULL || m_snapshot.DocumentGeneration != documentGeneration)
		return false;
	std::size_t start = 0;
	std::size_t end = 0;
	if (!m_adapter.TryGetSearchOffset(m_snapshot, range, false, &start) ||
		!m_adapter.TryGetSearchOffset(m_snapshot, range, true, &end) || end < start)
		return false;
	*searchRange = AU::Search::SearchRange(start, end - start);
	return true;
}

bool DocumentSearchCoordinator::TryGetContainerRange(std::uint64_t documentGeneration,
	MSHTML::IHTMLElementPtr container, AU::Search::SearchRange& range) const
{
	return m_snapshot.DocumentGeneration == documentGeneration && m_adapter.TryGetContainerRange(m_snapshot, container, range);
}
