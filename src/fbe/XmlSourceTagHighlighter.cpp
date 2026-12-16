#include "stdafx.h"
#include "EditorEngine.h"
#include "xmlMatchedTagsHighlighter.h"
#include <limits>

namespace {
bool IsStructuralDiagnostic(XmlTagMatchState state) {
	return state == XmlTagMatchState::MissingOpening || state == XmlTagMatchState::MissingClosing || state == XmlTagMatchState::Mismatched || state == XmlTagMatchState::Invalid;
}
int DiagnosticIndicator(XmlTagMatchState state) {
	switch (state) {
	case XmlTagMatchState::MissingOpening: return EDITOR_INDICATOR_XML_TAG_MISSING_OPENING;
	case XmlTagMatchState::MissingClosing: return EDITOR_INDICATOR_XML_TAG_MISSING_CLOSING;
	case XmlTagMatchState::Mismatched: return EDITOR_INDICATOR_XML_TAG_MISMATCHED;
	default: return EDITOR_INDICATOR_XML_TAG_INVALID;
	}
}
}

void XmlSourceTagHighlighter::ClearCurrentRanges()
{
	if (!_state) return;
	const struct RangeGroup { int indicator; vector<pair<int, int> >* ranges; } groups[] = {
		{ EDITOR_INDICATOR_TAG_MATCH_BACKGROUND, &_state->tagBackgroundRanges },
		{ EDITOR_INDICATOR_TAG_MATCH, &_state->tagRanges },
		{ EDITOR_INDICATOR_TAG_ATTRIBUTE, &_state->attributeRanges }
	};
	for (size_t group = 0; group < _countof(groups); ++group) {
		_pEditView->execute(SCI_SETINDICATORCURRENT, groups[group].indicator);
		for (size_t i = 0; i < groups[group].ranges->size(); ++i) _pEditView->execute(SCI_INDICATORCLEARRANGE, (*groups[group].ranges)[i].first, (*groups[group].ranges)[i].second - (*groups[group].ranges)[i].first);
		groups[group].ranges->clear();
	}
}

void XmlSourceTagHighlighter::ClearDiagnosticRanges()
{
	if (!_state) return;
	for (const XmlMatchedTagsState::IndicatorRange& range : _state->diagnosticRanges) {
		_pEditView->execute(SCI_SETINDICATORCURRENT, range.indicator);
		_pEditView->execute(SCI_INDICATORCLEARRANGE, range.start, range.end - range.start);
	}
	_state->diagnosticRanges.clear();
}

void XmlSourceTagHighlighter::FillRange(int indicator, const XmlByteRange& range, vector<pair<int, int> >& ranges)
{
	if (range.empty()) return;
	_pEditView->execute(SCI_SETINDICATORCURRENT, indicator);
	_pEditView->execute(SCI_INDICATORFILLRANGE, static_cast<WPARAM>(range.start), static_cast<LPARAM>(range.end - range.start));
	ranges.emplace_back(static_cast<int>(range.start), static_cast<int>(range.end));
}

bool XmlSourceTagHighlighter::UpdateHighlight(const XmlTagHighlightOptions& options)
{
	if (!_state) return false;
	const bool matcherDirty = _state->matcherRevision != _state->documentRevision;
	const auto* matcher = Matcher();
	if (!matcher) return false;
	const int caret = static_cast<int>(_pEditView->execute(SCI_GETCURRENTPOS));
	const bool settingsChanged = _state->cachedHighlightEnabled != options.enabled || _state->cachedHighlightMode != static_cast<int>(options.mode) || _state->cachedHighlightAttributes != options.highlightAttributes;
	const bool diagnosticsChanged = _state->cachedShowErrors != options.showErrors;
	if (!matcherDirty && !diagnosticsChanged && !settingsChanged && _state->cachedCaret == caret) return _state->cachedMatch;
	if (matcherDirty || diagnosticsChanged) RefreshDiagnostics(options, *matcher);
	ClearCurrentRanges();
	#ifdef FBE_XML_TAG_HIGHLIGHTER_TEST
	++_state->testCounters.resultLookupCount;
	#endif
	const XmlTagMatchResult result = matcher->ResultAt(static_cast<XmlBytePosition>(caret));
	if (!options.enabled || result.state != XmlTagMatchState::Matched) { _state->cachedCaret = caret; _state->cachedHighlightEnabled = options.enabled; _state->cachedHighlightMode = static_cast<int>(options.mode); _state->cachedHighlightAttributes = options.highlightAttributes; _state->cachedShowErrors = options.showErrors; _state->cachedMatch = false; return false; }
	const XmlByteRange currentRange = options.mode == XmlTagHighlightMode::FullTag ? result.currentTagRange : result.currentNameRange;
	const XmlByteRange matchingRange = options.mode == XmlTagHighlightMode::FullTag ? result.matchingTagRange : result.matchingNameRange;
	FillRange(EDITOR_INDICATOR_TAG_MATCH_BACKGROUND, currentRange, _state->tagBackgroundRanges);
	FillRange(EDITOR_INDICATOR_TAG_MATCH_BACKGROUND, matchingRange, _state->tagBackgroundRanges);
	FillRange(EDITOR_INDICATOR_TAG_MATCH, currentRange, _state->tagRanges);
	FillRange(EDITOR_INDICATOR_TAG_MATCH, matchingRange, _state->tagRanges);
	if (options.highlightAttributes) for (const XmlByteRange& attribute : result.attributeRanges) FillRange(EDITOR_INDICATOR_TAG_ATTRIBUTE, attribute, _state->attributeRanges);
	_state->cachedCaret = caret; _state->cachedHighlightEnabled = options.enabled; _state->cachedHighlightMode = static_cast<int>(options.mode); _state->cachedHighlightAttributes = options.highlightAttributes; _state->cachedShowErrors = options.showErrors; _state->cachedMatch = true; return true;
}

XmlTagMatcher* XmlSourceTagHighlighter::Matcher()
{
	if (!_state) return nullptr;
	if (_state->matcherRevision == _state->documentRevision) return _state->cachedMatcher;

	// Indicator ranges and the caret cache use signed 32-bit offsets.
	const auto length = _pEditView->getCurrentDocLen();
	if (length < 0 || length >= (std::numeric_limits<int>::max)()) {
		ClearCurrentRanges();
		ClearDiagnosticRanges();
		delete _state->cachedMatcher;
		_state->cachedMatcher = nullptr;
		_state->cachedMatch = false;
		_state->matcherRevision = _state->documentRevision;
		return nullptr;
	}

	// Ordinary caret, scroll and repaint updates use the cached matcher.
	const std::string documentText = _pEditView->getText(length);
	#ifdef FBE_XML_TAG_HIGHLIGHTER_TEST
	++_state->testCounters.documentReadCount;
	++_state->testCounters.matcherBuildCount;
	#endif
	auto* matcher = new XmlTagMatcher(documentText);
	delete _state->cachedMatcher;
	_state->cachedMatcher = matcher;
	_state->matcherRevision = _state->documentRevision;
	return matcher;
}

void XmlSourceTagHighlighter::RefreshDiagnostics(const XmlTagHighlightOptions& options, const XmlTagMatcher& matcher)
{
	#ifdef FBE_XML_TAG_HIGHLIGHTER_TEST
	++_state->testCounters.diagnosticRefreshCount;
	#endif
	ClearDiagnosticRanges();
	if (!options.showErrors) return;
	for (const XmlTagMatchResult& diagnostic : matcher.Diagnostics()) if (IsStructuralDiagnostic(diagnostic.state)) {
		const int indicator = DiagnosticIndicator(diagnostic.state);
		_pEditView->execute(SCI_SETINDICATORCURRENT, indicator);
		_pEditView->execute(SCI_INDICATORFILLRANGE, static_cast<WPARAM>(diagnostic.currentTagRange.start), static_cast<LPARAM>(diagnostic.currentTagRange.end - diagnostic.currentTagRange.start));
		_state->diagnosticRanges.push_back({ indicator, static_cast<int>(diagnostic.currentTagRange.start), static_cast<int>(diagnostic.currentTagRange.end) });
	}
}

bool XmlSourceTagHighlighter::GotoMatchingTag()
{
	const auto* matcher = Matcher();
	if (!matcher) return false;
	const XmlBytePosition caret = static_cast<XmlBytePosition>(_pEditView->execute(SCI_GETCURRENTPOS));
	const XmlTagMatchResult result = matcher->ResultAt(caret);
	if (result.state != XmlTagMatchState::Matched) return false;
	const XmlBytePosition offset = caret > result.currentNameRange.start ? (std::min)(caret - result.currentNameRange.start, result.matchingNameRange.end - result.matchingNameRange.start) : 0;
	_pEditView->execute(SCI_GOTOPOS, static_cast<WPARAM>(result.matchingNameRange.start + offset));
	return true;
}

bool XmlSourceTagHighlighter::HasMatchingTag()
{
	const auto* matcher = Matcher();
	return matcher && matcher->ResultAt(static_cast<XmlBytePosition>(_pEditView->execute(SCI_GETCURRENTPOS))).state == XmlTagMatchState::Matched;
}

void XmlSourceTagHighlighter::GotoWrongTag()
{
	const auto* matcher = Matcher();
	if (!matcher) return;
	const auto& diagnostics = matcher->Diagnostics();
	if (diagnostics.empty()) return;
	const XmlBytePosition caret = static_cast<XmlBytePosition>(_pEditView->execute(SCI_GETCURRENTPOS)); XmlBytePosition target = diagnostics[0].currentTagRange.start;
	for (const XmlTagMatchResult& diagnostic : diagnostics) if (diagnostic.currentTagRange.start > caret) { target = diagnostic.currentTagRange.start; break; }
	_pEditView->execute(SCI_GOTOPOS, static_cast<WPARAM>(target));
}
