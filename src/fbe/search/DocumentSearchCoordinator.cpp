#include "stdafx.h"

#include <algorithm>

#include "DocumentSearchCoordinator.h"

#include "LiteralSearch.h"
#include "RegexBackend.h"

namespace {

struct PreviewData {
	std::wstring Text;
	std::size_t MatchStart = 0;
	std::size_t MatchLength = 0;
};

std::wstring NormalizePreviewText(const std::wstring& text)
{
	std::wstring normalized;
	normalized.reserve(text.size());
	bool previousWasSpace = false;
	for (wchar_t character : text)
	{
		if (character == L'\r' || character == L'\n' || character == L'\t')
			character = L' ';
		if (character == L' ' && previousWasSpace)
			continue;
		normalized += character;
		previousWasSpace = character == L' ';
	}
	return normalized;
}

PreviewData BuildPreview(const std::wstring& text, const AU::Search::SearchHit& hit)
{
	const std::size_t context = 40;
	const std::size_t start = hit.Start > context ? hit.Start - context : 0;
	const std::size_t end = (std::min)(text.size(), hit.Start + hit.Length + context);
	// Paragraph boundaries are searchable, but a list-view cell cannot render
	// them. Keep the context readable and make the matched fragment explicit.
	PreviewData preview;
	preview.Text = NormalizePreviewText(text.substr(start, hit.Start - start));
	preview.MatchStart = preview.Text.size();
	const std::wstring match = NormalizePreviewText(text.substr(hit.Start, hit.Length));
	preview.Text += match;
	preview.MatchLength = match.size();
	preview.Text += NormalizePreviewText(text.substr(hit.Start + hit.Length, end - hit.Start - hit.Length));
	if (start != 0)
	{
		preview.Text.insert(0, 1, L'\x2026');
		++preview.MatchStart;
	}
	if (end != text.size())
		preview.Text += L'\x2026';
	return preview;
}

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

		CSimpleArray<AU::RegexBackend::MatchData> matches;
		CString regexError;
		if (!AU::RegexBackend::ExecuteText(options, m_snapshot.Text, matches, regexError))
		{
			m_session.Invalidate();
			m_results.Invalidate();
			m_previewCache.clear();
			m_previewMatchStarts.clear();
			m_previewMatchLengths.clear();
			m_previewCached.clear();
			if (errorText != NULL)
				*errorText = static_cast<LPCWSTR>(regexError);
			return false;
		}
		AU::RegexBackend::BuildSearchHits(matches, hits);
	}

	if (scopeRange != NULL)
	{
		std::vector<AU::Search::SearchHit> filtered;
		for (std::size_t index = 0; index < hits.size(); ++index)
			if (AU::Search::IsHitInsideRange(hits[index], *scopeRange))
				filtered.push_back(hits[index]);
		hits.swap(filtered);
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
	const std::size_t resultCount = m_results.GetCount();
	m_previewCache.assign(resultCount, std::wstring());
	m_previewMatchStarts.assign(resultCount, 0);
	m_previewMatchLengths.assign(resultCount, 0);
	m_previewCached.assign(resultCount, false);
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
	std::size_t* matchLength) const
{
	const AU::Search::SearchResult* result = m_results.GetAt(index);
	if (result == NULL || index >= m_previewCached.size())
		return false;
	if (!m_previewCached[index])
	{
		const PreviewData built = BuildPreview(m_snapshot.Text, result->Hit);
		m_previewCache[index] = built.Text;
		m_previewMatchStarts[index] = built.MatchStart;
		m_previewMatchLengths[index] = built.MatchLength;
		m_previewCached[index] = true;
	}
	if (preview != NULL)
		*preview = m_previewCache[index];
	if (matchStart != NULL)
		*matchStart = m_previewMatchStarts[index];
	if (matchLength != NULL)
		*matchLength = m_previewMatchLengths[index];
	return true;
}

std::size_t DocumentSearchCoordinator::GetCachedPreviewCountForTest() const
{
	std::size_t count = 0;
	for (std::size_t index = 0; index < m_previewCached.size(); ++index)
		if (m_previewCached[index])
			++count;
	return count;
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
	bool skipZeroLengthAtOffset)
{
	const AU::Search::SearchHit* hit = m_session.SelectNearestFor(
		documentGeneration, offset, direction, wrapped, skipZeroLengthAtOffset);
	if (hit == NULL || !m_adapter.SelectHit(document, m_snapshot, *hit))
		return NULL;
	for (std::size_t index = 0; index < m_results.GetCount(); ++index)
	{
		const AU::Search::SearchResult* result = m_results.GetAt(index);
		if (result != NULL && result->Hit == *hit)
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

void DocumentSearchCoordinator::Invalidate(bool waitForDirtyRange)
{
	if (waitForDirtyRange && m_snapshotDocument)
		m_waitingForDirtyRange = true;
	else
		ClearSnapshot();
	m_session.Invalidate();
	m_results.Invalidate();
	m_previewCache.clear();
	m_previewMatchStarts.clear();
	m_previewMatchLengths.clear();
	m_previewCached.clear();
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
