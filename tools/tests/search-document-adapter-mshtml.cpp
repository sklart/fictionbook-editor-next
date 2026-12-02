#include "stdafx.h"

#include "SearchDocumentAdapter.h"
#include "DocumentSearchCoordinator.h"
#include "DesignSearchController.h"
#include "ReplacementPreflight.h"
#include "search\\LiteralSearch.h"
#include "search\\RegexBackend.h"
#include "search\\SearchSession.h"

// RegexBackend localizes diagnostics through the editor runtime. The fixture
// only verifies matching, so its deterministic fallback is sufficient here.
CString FbeLoadRuntimeStringByKey(LPCWSTR, LPCWSTR fallback)
{
	return fallback != NULL ? CString(fallback) : CString();
}

static bool WriteHtml(MSHTML::IHTMLDocument2Ptr document, const wchar_t* html)
{
	SAFEARRAY* values = SafeArrayCreateVector(VT_VARIANT, 0, 1);
	if (values == NULL) return false;
	VARIANT* value = NULL;
	if (FAILED(SafeArrayAccessData(values, reinterpret_cast<void**>(&value)))) { SafeArrayDestroy(values); return false; }
	VariantInit(value);
	value->vt = VT_BSTR;
	value->bstrVal = SysAllocString(html);
	SafeArrayUnaccessData(values);
	const HRESULT result = document->write(values);
	SafeArrayDestroy(values);
	return SUCCEEDED(result) && SUCCEEDED(document->close());
}

static bool IsCollapsedSelection(MSHTML::IHTMLDocument2Ptr document)
{
	MSHTML::IHTMLTxtRangePtr range(document->selection->createRange());
	return range && range->compareEndPoints(L"StartToEnd", range) == 0;
}

// Runs the same coordinator used by Design-mode Find All with result counts
// that used to freeze the UI when every list-row preview was built eagerly.
// Timings are informational: correctness is the bounded preview cache, not a
// host-dependent millisecond budget.
static int VerifyLargeFindAllResultSet(std::size_t matchCount)
{
	AU::Search::SearchQuery query;
	query.Text = L"o";
	query.Mode = AU::Search::SearchMode::Literal;
	std::wstring text;
	text.reserve(matchCount * 2);
	for (std::size_t index = 0; index < matchCount; ++index)
		text += L"o ";

	const ULONGLONG searchStarted = ::GetTickCount64();
	const std::vector<AU::Search::SearchHit> hits = AU::Search::FindLiteralMatches(text, query);
	const ULONGLONG searchElapsed = ::GetTickCount64() - searchStarted;
	if (hits.size() != matchCount) return 90;

	std::vector<AU::Search::SearchResult> rows;
	rows.reserve(hits.size());
	const ULONGLONG resultsStarted = ::GetTickCount64();
	for (std::size_t index = 0; index < hits.size(); ++index)
	{
		AU::Search::SearchResult row = {};
		row.Hit = hits[index];
		rows.push_back(row);
	}
	AU::Search::SearchResults results;
	results.SetResults(rows, 91);
	const ULONGLONG resultsElapsed = ::GetTickCount64() - resultsStarted;
	if (results.GetCount() != matchCount) return 91;

	MSHTML::IHTMLDocument2Ptr document;
	document.CreateInstance(L"htmlfile");
	IPersistStreamInitPtr persist(document);
	const std::wstring html = L"<html><body><div id='fbw_body'><p>" + text + L"</p></div></body></html>";
	if (!document || !persist || FAILED(persist->InitNew()) || !WriteHtml(document, html.c_str())) return 92;
	DocumentSearchCoordinator coordinator;
	const ULONGLONG rebuildStarted = ::GetTickCount64();
	if (!coordinator.Rebuild(document, 92, query) || coordinator.GetResults().GetCount() != matchCount) return 93;
	const ULONGLONG rebuildElapsed = ::GetTickCount64() - rebuildStarted;
	if (coordinator.GetCachedPreviewCountForTest() != 0) return 94;

	const ULONGLONG previewStarted = ::GetTickCount64();
	std::wstring preview;
	if (!coordinator.GetResultPreview(0, &preview) || preview.empty() ||
		!coordinator.GetResultPreview(matchCount / 2, &preview) ||
		!coordinator.GetResultPreview(matchCount - 1, &preview)) return 95;
	const ULONGLONG previewElapsed = ::GetTickCount64() - previewStarted;
	if (coordinator.GetCachedPreviewCountForTest() != 3) return 96;

	wprintf(L"Find All %Iu: search=%llu ms; SearchResults=%llu ms; coordinator=%llu ms; visible preview=%llu ms; cached=3\n",
		matchCount, searchElapsed, resultsElapsed, rebuildElapsed, previewElapsed);
	if (matchCount == 65000)
	{
		query.Text = L"\\b";
		query.Mode = AU::Search::SearchMode::Regex;
		const ULONGLONG regexStarted = ::GetTickCount64();
		if (!coordinator.Rebuild(document, 92, query) || coordinator.GetResults().GetCount() != 2 * matchCount)
			return 163;
		const ULONGLONG regexElapsed = ::GetTickCount64() - regexStarted;
		const ULONGLONG tableStarted = ::GetTickCount64();
		const std::size_t queryRuns = coordinator.GetSearchQueryRunCountForTest();
		for (std::size_t redraw = 0; redraw < 3; ++redraw)
			for (std::size_t row = matchCount; row < matchCount + 25; ++row)
			{
				std::vector<AU::Search::SearchRange> spans;
				if (!coordinator.GetResultPreview(row, &preview, nullptr, nullptr, &spans) || spans.size() < 2)
					return 164;
			}
		if (coordinator.GetSearchQueryRunCountForTest() != queryRuns ||
			coordinator.GetSnapshotBuildCountForTest() != 1 || coordinator.GetCachedPreviewCountForTest() != 25)
			return 165;
		wprintf(L"Find All word boundaries: 130000 hits=%llu ms; 25 rows x3=%llu ms; cached=25\n",
			regexElapsed, ::GetTickCount64() - tableStarted);
	}
	return 0;
}

static int VerifyWholeWordRegex()
{
	struct Fixture { LPCWSTR pattern; LPCWSTR subject; int expected; };
	const Fixture fixtures[] = {
		{ L"тест", L"тест подтест тест2 _тест", 1 },
		{ L"word", L"word password word2 _word", 1 },
		{ L"42", L"42 142 42x _42", 1 }
	};
	for (std::size_t fixtureIndex = 0; fixtureIndex < _countof(fixtures); ++fixtureIndex)
	{
		const Fixture& fixture = fixtures[fixtureIndex];
		AU::RegexBackend::Options options;
		options.Pattern = AU::RegexBackend::BuildWholeWordRegexPattern(fixture.pattern);
		options.Global = VARIANT_TRUE;
		options.UnicodeProperties = true;
		CSimpleArray<AU::RegexBackend::MatchData> matches;
		CString error;
		const bool executed = AU::RegexBackend::Execute(options, fixture.subject, matches, error);
		if (!executed || matches.GetSize() != fixture.expected)
		{
			fwprintf(stderr,
				L"FAIL checkpoint 125: whole-word fixture %Iu; pattern='%s'; compiled='%s'; expected=%d; actual=%d; executed=%d; error='%s'\n",
				fixtureIndex, fixture.pattern, static_cast<LPCWSTR>(options.Pattern), fixture.expected,
				matches.GetSize(), executed ? 1 : 0, static_cast<LPCWSTR>(error));
			return 125;
		}
	}
	if (AU::RegexBackend::BuildWholeWordRegexPattern(L"\\bтест\\b") !=
		L"(?<![\\p{L}\\p{N}_])(?:\\bтест\\b)(?![\\p{L}\\p{N}_])" ||
		AU::RegexBackend::BuildWholeWordRegexPattern(L"(?<=x)test") !=
		L"(?<![\\p{L}\\p{N}_])(?:(?<=x)test)(?![\\p{L}\\p{N}_])")
		return 126;
	return 0;
}

static int VerifyZeroLengthRegexReplaceSemantics()
{
	struct Fixture { LPCWSTR pattern; LPCWSTR subject; LPCWSTR replacement; int expectedCount; LPCWSTR expectedText; };
	const Fixture fixtures[] = {
		{ L"(?=a)", L"a", L"", 1, L"a" },
		{ L"^", L"abc", L"", 1, L"abc" },
		{ L"$", L"abc", L"", 1, L"abc" },
		{ L"\\b", L"abc", L"", 2, L"abc" },
		{ L"(?=a)", L"a", L"X", 1, L"Xa" }
	};
	for (std::size_t index = 0; index < _countof(fixtures); ++index)
	{
		const Fixture& fixture = fixtures[index];
		AU::RegexBackend::Options options;
		options.Pattern = fixture.pattern;
		options.Global = VARIANT_TRUE;
		CSimpleArray<AU::RegexBackend::MatchData> matches;
		CString error;
		if (!AU::RegexBackend::Execute(options, fixture.subject, matches, error) || matches.GetSize() != fixture.expectedCount)
			return 133 + static_cast<int>(index);
		for (int matchIndex = 0; matchIndex < matches.GetSize(); ++matchIndex)
			if (!matches[matchIndex].Value.IsEmpty()) return 139 + static_cast<int>(index);

		CString replaced(fixture.subject);
		for (int matchIndex = matches.GetSize() - 1; matchIndex >= 0; --matchIndex)
			if (!fixture.replacement[0])
				continue; // Design zero-length + empty replacement is a real no-op.
			else
				replaced.Insert(matches[matchIndex].FirstIndex, fixture.replacement);
		if (replaced != fixture.expectedText) return 145 + static_cast<int>(index);
	}
	AU::RegexBackend::Options mixed;
	mixed.Pattern = L"\x0430*";
	mixed.Global = VARIANT_TRUE;
	CSimpleArray<AU::RegexBackend::MatchData> mixedMatches;
	CString mixedError;
	if (!AU::RegexBackend::Execute(mixed, L"\x0430\x0430\xd83d\xde00", mixedMatches, mixedError) ||
		mixedMatches.GetSize() != 3 || mixedMatches[0].Value.GetLength() != 2 ||
		mixedMatches[1].FirstIndex != 2 || !mixedMatches[1].Value.IsEmpty() ||
		mixedMatches[2].FirstIndex != 4 || !mixedMatches[2].Value.IsEmpty()) return 170;

	AU::Search::SearchQuery query;
	query.Text = L"(?=a)";
	query.Mode = AU::Search::SearchMode::Regex;
	AU::Search::SearchHit zeroHit(0, 0);
	DesignSearchController controller;
	controller.RecordHit(query, zeroHit);
	if (!controller.ShouldSkipZeroLength(query, AU::Search::SearchRange(0, 0))) return 151;
	// A zero-length empty replacement without formatting deliberately does not
	// call Advance(); the next Find must retain this guard and skip position 0.
	if (!controller.ShouldSkipZeroLength(query, AU::Search::SearchRange(0, 0))) return 152;
	// The Design Find path must not wrap this only $ hit back to itself after
	// the no-op replacement. The corresponding ^ case covers reverse search.
	AU::Search::SearchSession searchSession;
	bool wrapped = false;
	searchSession.SetHits(std::vector<AU::Search::SearchHit>{ AU::Search::SearchHit(3, 0) }, 154);
	if (searchSession.SelectNearestFor(154, 3, AU::Search::SearchDirection::Forward, &wrapped, true) != NULL || wrapped)
		return 154;
	searchSession.SetHits(std::vector<AU::Search::SearchHit>{ AU::Search::SearchHit(0, 0) }, 155);
	if (searchSession.SelectNearestFor(155, 0, AU::Search::SearchDirection::Backward, &wrapped, true) != NULL || wrapped)
		return 155;
	controller.Advance();
	if (controller.ShouldSkipZeroLength(query, AU::Search::SearchRange(0, 0))) return 153;
	return 0;
}
static int VerifyEmptyParagraphRegexAnchors()
{
	MSHTML::IHTMLDocument2Ptr document;
	document.CreateInstance(L"htmlfile");
	IPersistStreamInitPtr persist(document);
	if (!document || !persist || FAILED(persist->InitNew()) || !WriteHtml(document,
		L"<html><body><div id='fbw_body'><p id='empty-first'></p><p>text</p><p id='empty-last'></p></div></body></html>"))
		return 130;
	DocumentSearchCoordinator coordinator;
	AU::Search::SearchQuery query;
	query.Mode = AU::Search::SearchMode::Regex;
	query.Multiline = true;
	for (const wchar_t* expression : {
		L"^$", L"^", L"$", L"\\b", L"\\B", L"\\A", L"\\z",
		L"(?=text)", L"(?!text)", L"(?<=text)", L"(?<!text)", L"(?=.)" })
	{
		query.Text = expression;
		if (!coordinator.Rebuild(document, 130, query) || coordinator.GetResults().GetCount() == 0)
			return 131;
		if ((query.Text == L"$" || query.Text == L"^") && coordinator.GetResults().GetCount() != 3)
			return 172;
		for (std::size_t index = 0; index < coordinator.GetResults().GetCount(); ++index)
		{
			const AU::Search::SearchResult* result = coordinator.GetResults().GetAt(index);
			MSHTML::IHTMLTxtRangePtr range;
			if (result == NULL || result->Hit.Length != 0 ||
				!coordinator.CreateResultRange(document, 130, index, range) || !range ||
				range->compareEndPoints(L"StartToEnd", range) != 0)
				return 132;
		}
	}
	query.Text = L"^$";
	if (!coordinator.Rebuild(document, 130, query) || coordinator.GetResults().GetCount() != 2)
	{
		fprintf(stderr, "FAIL empty paragraph anchors: expected 2 ^$ matches, got %zu\n", coordinator.GetResults().GetCount());
		return 133;
	}
	MSHTML::IHTMLTxtRangePtr firstEmpty;
	if (!coordinator.CreateResultRange(document, 130, 0, firstEmpty) || !firstEmpty)
		return 134;
	firstEmpty->text = L"inserted";
	CString html(static_cast<LPCWSTR>(_bstr_t(MSHTML::IHTMLElementPtr(document->body)->innerHTML)));
	if (html.Find(L"inserted") < 0 || html.Find(L"text") < 0)
		return 135;
	return 0;
}
static int VerifyParagraphStartSelection()
{
	MSHTML::IHTMLDocument2Ptr document;
	document.CreateInstance(L"htmlfile");
	IPersistStreamInitPtr persist(document);
	if (!document || !persist || FAILED(persist->InitNew()) || !WriteHtml(document,
		L"<html><body><div id='fbw_body' contenteditable='true'><p id='one'>alpha</p>"
		L"<p id='two'><strong>beta</strong></p><p id='three'>gamma</p></div></body></html>")) return 156;
	DocumentSearchCoordinator coordinator;
	AU::Search::SearchQuery query;
	query.Mode = AU::Search::SearchMode::Regex;
	query.Multiline = true;
	query.Text = L"^";
	if (!coordinator.Rebuild(document, 156, query) || coordinator.GetResults().GetCount() != 3) return 157;
	MSHTML::IHTMLTxtRangePtr ranges[3];
	DesignSearchController controller;
	for (std::size_t index = 0; index != 3; ++index)
	{
		const auto* result = coordinator.GetResults().GetAt(index);
		AU::Search::SearchRange mapped;
		if (result == nullptr || !coordinator.CreateResultRange(document, 156, index, ranges[index]) ||
			!coordinator.TryGetSearchRange(156, ranges[index], &mapped) ||
			mapped.Start != result->Hit.Start || mapped.Length != 0)
		{
			fprintf(stderr, "Paragraph start %zu: expected %zu, got %zu\n", index,
				result ? result->Hit.Start : std::wstring::npos, mapped.Start);
			return 158;
		}
	}
	controller.RecordHit(query, coordinator.GetResults().GetAt(1)->Hit, ranges[0]);
	AU::Search::SearchQuery reverse = query;
	reverse.Direction = AU::Search::SearchDirection::Backward;
	std::size_t continuation = 0;
	if (!controller.TryGetZeroLengthContinuation(reverse, ranges[0], continuation) ||
		continuation != coordinator.GetResults().GetAt(1)->Hit.Start ||
		controller.TryGetZeroLengthContinuation(query, ranges[2], continuation)) return 159;
	query.Text = L"(?=a)|bet|GAMMA";
	if (!coordinator.Rebuild(document, 156, query) || coordinator.GetResults().GetCount() != 5) return 161;
	std::wstring preview;
	std::vector<AU::Search::SearchRange> spans;
	if (!coordinator.GetResultPreview(2, &preview, nullptr, nullptr, &spans) ||
		preview != L"alpha beta gamma" || spans.size() != 5 ||
		spans[0].Start != 0 || spans[0].Length != 0 ||
		spans[1].Start != 4 || spans[1].Length != 0 ||
		spans[2].Start != 6 || spans[2].Length != 3 ||
		spans[3].Start != 9 || spans[3].Length != 0 ||
		spans[4].Start != 11 || spans[4].Length != 5) return 162;
	for (std::size_t index = 3; index-- > 0;) ranges[index]->text = L"+";
	MSHTML::IHTMLDocument3Ptr html(document);
	if (_bstr_t(html->getElementById(L"one")->innerText) != _bstr_t(L"+alpha") ||
		_bstr_t(html->getElementById(L"two")->innerText) != _bstr_t(L"+beta") ||
		_bstr_t(html->getElementById(L"three")->innerText) != _bstr_t(L"+gamma")) return 160;
	return 0;
}
static int VerifyPositionAfterEmptyBlock()
{
	MSHTML::IHTMLDocument2Ptr document;
	document.CreateInstance(L"htmlfile");
	IPersistStreamInitPtr persist(document);
	if (!document || !persist || FAILED(persist->InitNew()) || !WriteHtml(document,
		L"<html><body><div id='fbw_body' contenteditable='true'><div class='history'><p id='blank'>&nbsp;</p></div>"
		L"<div class='body'><div class='section' id='section'><p id='target'><strong>word</strong> here</p>"
		L"<p id='neighbor'>next</p></div></div></div></body></html>")) return 166;
	DocumentSearchCoordinator coordinator;
	AU::Search::SearchQuery query;
	query.Mode = AU::Search::SearchMode::Regex;
	query.Multiline = true;
	query.Text = L"^";
	MSHTML::IHTMLDocument3Ptr html(document);
	AU::Search::SearchRange sectionRange;
	if (!coordinator.Rebuild(document, 166, query) ||
		!coordinator.TryGetContainerRange(166, html->getElementById(L"section"), sectionRange) ||
		coordinator.GetSnapshot().Text.substr(sectionRange.Start, sectionRange.Length) != L"word here\nnext" ||
		!coordinator.Rebuild(document, 166, query, nullptr, &sectionRange) ||
		coordinator.GetResults().GetCount() != 2 ||
		coordinator.GetResults().GetAt(0)->Hit.Start != sectionRange.Start) return 171;
	query.Text = L"(?=word)";
	if (!coordinator.Rebuild(document, 166, query) || coordinator.GetResults().GetCount() != 1) return 167;
	MSHTML::IHTMLTxtRangePtr range;
	if (!coordinator.CreateResultRange(document, 166, 0, range) || !range) return 168;
	range->text = L"+";
	if (_bstr_t(html->getElementById(L"target")->innerText) != _bstr_t(L"+word here") ||
		_bstr_t(html->getElementById(L"neighbor")->innerText) != _bstr_t(L"next") ||
		CString(static_cast<LPCWSTR>(_bstr_t(html->getElementById(L"blank")->innerHTML))).Find(L'+') != -1) return 169;
	return 0;
}
static int VerifyDigitReplacementAtParagraphStart()
{
	MSHTML::IHTMLDocument2Ptr doc;
	doc.CreateInstance(L"htmlfile");
	IPersistStreamInitPtr persist(doc);
	if (!doc || !persist || FAILED(persist->InitNew()) || !WriteHtml(doc,
		L"<html><body><div id='fbw_body'><div class='annotation'><p>Annotation</p></div><div class='history'><p id='version'>1.0 — создание файла</p></div><div class='body'><div class='section'><p id='file'>blank.fb2</p><p id='inline'><em id='em'>4</em><strong id='strong'>5</strong></p></div></div></div></body></html>")) return 150;
	MSHTML::IHTMLDocument3Ptr editableDoc(doc);
	editableDoc->getElementById(L"fbw_body")->setAttribute(L"contentEditable", _variant_t(L"true"), 0);
	SearchDocumentAdapter adapter;
	const AU::Search::SearchTextSnapshot snapshot = adapter.BuildSnapshot(doc, 150);
	std::vector<MSHTML::IHTMLTxtRangePtr> ranges;
	for (std::size_t i = 0; i < snapshot.Text.size(); ++i)
	{
		if (snapshot.Text[i] < L'0' || snapshot.Text[i] > L'9') continue;
		MSHTML::IHTMLTxtRangePtr range;
		if (!adapter.CreateHitRange(doc, snapshot, AU::Search::SearchHit(i, 1), range) || !range) return 151;
		ranges.push_back(range);
	}
	if (ranges.size() != 5) return 152;
	for (std::size_t i = ranges.size(); i-- > 0;) ranges[i]->text = L"+";
	MSHTML::IHTMLDocument3Ptr doc3(doc);
	MSHTML::IHTMLElementPtr version(doc3->getElementById(L"version"));
	MSHTML::IHTMLElementPtr file(doc3->getElementById(L"file"));
	if (!version || !file || CString(static_cast<LPCWSTR>(version->innerText)) != L"+.+ — создание файла" || CString(static_cast<LPCWSTR>(file->innerText)) != L"blank.fb+") {
		fwprintf(stderr, L"version=[%s], file=[%s]\n", version ? static_cast<LPCWSTR>(version->innerText) : L"<missing>", file ? static_cast<LPCWSTR>(file->innerText) : L"<missing>");
		return 153;
	}
	MSHTML::IHTMLElementPtr em(doc3->getElementById(L"em"));
	MSHTML::IHTMLElementPtr strong(doc3->getElementById(L"strong"));
	if (!em || !strong || CString(static_cast<LPCWSTR>(em->innerText)) != L"+" || CString(static_cast<LPCWSTR>(strong->innerText)) != L"+") {
		MSHTML::IHTMLElementPtr para(doc3->getElementById(L"inline"));
		fwprintf(stderr, L"inline HTML=[%s]\n", para ? static_cast<LPCWSTR>(para->innerHTML) : L"<missing>");
		return 154;
	}
	return 0;
}

int wmain()
{
	if (FAILED(CoInitialize(NULL))) { fprintf(stderr, "FAIL: CoInitialize\n"); return 1; }
	if (const int failure = VerifyParagraphStartSelection()) return failure;
	if (const int failure = VerifyPositionAfterEmptyBlock()) return failure;
	MSHTML::IHTMLDocument2Ptr document;
	document.CreateInstance(L"htmlfile");
	IPersistStreamInitPtr persist(document);
	if (!document || !persist || FAILED(persist->InitNew()) || !WriteHtml(document,
		L"<html><body><div class='title'>title text</div><p>first</p><div class='section'><div class='title'>Section one</div><p>second</p></div><p>plain <strong>strong</strong><emphasis> emphasis</emphasis><a> link</a>&nbsp;\x043A\x043E\x0442 \xD83D\xDE00</p><p>image before <img id='inline-image' src='about:blank'>inline-after</p><p><img id='twin-first' src='about:blank'><img id='twin-second' src='about:blank'>twins</p><p id='end-image-paragraph'>tail<img id='end-image' src='about:blank'></p><div class='image'><img id='block-image' src='about:blank'></div><p>block-after</p><table><tr><td>table cell</td></tr></table></body></html>"))
		return 2;

	int result = 0;
	// FBE hosts editable FB2 markup in #fbw_body and keeps metadata/UI support
	// markup next to it in BODY. Search must never expose that support text.
	MSHTML::IHTMLDocument2Ptr scopedDocument;
	IPersistStreamInitPtr scopedPersist;
	scopedDocument.CreateInstance(L"htmlfile");
	scopedPersist = scopedDocument;
	if (!scopedDocument || !scopedPersist || FAILED(scopedPersist->InitNew()) || !WriteHtml(scopedDocument,
		L"<html><body><div id='fbw_desc'><p>service-only-match</p></div><div id='fbw_body'><p>editable-match</p></div><div id='fbw_updater'>service-only-match</div></body></html>")) result = 80;
	if (!result)
	{
		SearchDocumentAdapter scopedAdapter;
		const AU::Search::SearchTextSnapshot scopedSnapshot = scopedAdapter.BuildBodySnapshot(scopedDocument, 41);
		if (scopedSnapshot.Text.find(L"editable-match") == std::wstring::npos ||
			scopedSnapshot.Text.find(L"service-only-match") != std::wstring::npos) result = 81;
		MSHTML::IHTMLTxtRangePtr bodyStart(MSHTML::IHTMLBodyElementPtr(scopedDocument->body)->createTextRange());
		std::size_t scopedOffset = static_cast<std::size_t>(-1);
		if (!result && (!bodyStart || !scopedAdapter.TryGetSearchOffset(scopedSnapshot, bodyStart, false, &scopedOffset) ||
			scopedOffset != 0)) result = 82;
	}
	{
	SearchDocumentAdapter adapter;
	const AU::Search::SearchTextSnapshot snapshot = adapter.BuildSnapshot(document, 42);
	// TextRange::text reports an HTML NBSP as a regular space. Search must
	// recover the aligned DOM character without confusing it with spaces.
	if (!result && snapshot.Text.find(L"link\u00a0\x043A\x043E\x0442") == std::wstring::npos) result = 109;
	if (snapshot.DocumentGeneration != 42 || snapshot.Segments.size() != 8) result = 3;
	if (!result && (snapshot.Text.find(L"strong") == std::wstring::npos || snapshot.Text.find(L"emphasis") == std::wstring::npos ||
		snapshot.Text.find(L"link") == std::wstring::npos || snapshot.Text.find(L"\x043A\x043E\x0442") == std::wstring::npos ||
		snapshot.Text.find(L"\xD83D\xDE00") == std::wstring::npos)) result = 4;

	const std::size_t firstEnd = snapshot.Segments[0].SearchOffset + snapshot.Segments[0].Length;
	if (!result && (!adapter.SelectHit(document, snapshot, AU::Search::SearchHit(0, 0)) || !IsCollapsedSelection(document))) result = 5;
	if (!result && (!adapter.SelectHit(document, snapshot, AU::Search::SearchHit(firstEnd, 0)) || !IsCollapsedSelection(document))) result = 6;

	// The hit starts on the inter-paragraph boundary and finishes in the second
	// paragraph. Endpoints must form one range rather than reject it.
	MSHTML::IHTMLTxtRangePtr crossParagraphRange;
	if (!result && (!adapter.CreateHitRange(document, snapshot, AU::Search::SearchHit(firstEnd, 7), crossParagraphRange) ||
		!crossParagraphRange || wcsstr(static_cast<LPCWSTR>(_bstr_t(crossParagraphRange->text)), L"second") == NULL)) result = 7;

	AU::Search::SearchDocumentPosition position = {};
	std::size_t offset = 0;
	if (!result && (!snapshot.TryGetDocumentPosition(firstEnd, &position) || !snapshot.TryGetSearchOffset(position, &offset) || offset != firstEnd)) result = 9;
	MSHTML::IHTMLTxtRangePtr firstRange;
	if (!result && !adapter.CreateHitRange(document, snapshot, AU::Search::SearchHit(0, firstEnd), firstRange)) result = 10;
	if (!result && (!adapter.TryGetSearchOffset(snapshot, firstRange, false, &offset) || offset != 0)) result = 11;
	if (!result && (!adapter.TryGetSearchOffset(snapshot, firstRange, true, &offset) || offset != firstEnd)) result = 12;
	// A collapsed hit immediately after an inline control must resolve on the
	// right of that control.  Inserting there is the MSHTML equivalent of a
	// zero-length replacement and must neither consume nor move the image.
	const std::size_t inlineAfterOffset = snapshot.Text.find(L"inline-after");
	MSHTML::IHTMLTxtRangePtr zeroLengthRange;
	if (!result && (inlineAfterOffset == std::wstring::npos ||
		!adapter.CreateHitRange(document, snapshot, AU::Search::SearchHit(inlineAfterOffset, 0), zeroLengthRange) ||
		!zeroLengthRange)) result = 55;
	if (!result)
	{
		zeroLengthRange->text = L"zero-";
		CString html(static_cast<LPCWSTR>(_bstr_t(MSHTML::IHTMLElementPtr(document->body)->innerHTML)));
		html.MakeUpper();
		const int imageAt = html.Find(L"ID=INLINE-IMAGE");
		const int insertedAt = html.Find(L"ZERO-INLINE-AFTER");
		if (imageAt < 0 || insertedAt < 0 || imageAt > insertedAt || html.Find(L"ID=BLOCK-IMAGE") < 0) result = 56;
	}
	const std::size_t tailOffset = snapshot.Text.find(L"tail");
	const std::size_t tailEnd = tailOffset == std::wstring::npos ? std::wstring::npos : tailOffset + 4;
	MSHTML::IHTMLTxtRangePtr endImageRange;
	if (!result && (tailEnd == std::wstring::npos || !adapter.CreateHitRange(document, snapshot, AU::Search::SearchHit(tailEnd, 0), endImageRange))) result = 65;
	if (!result)
	{
		endImageRange->text = L"end-marker";
		CString html(static_cast<LPCWSTR>(_bstr_t(MSHTML::IHTMLElementPtr(document->body)->innerHTML))); html.MakeUpper();
		const int image = html.Find(L"ID=END-IMAGE"), marker = html.Find(L"END-MARKER");
		if (image < 0 || marker < image) result = 66;
	}
	// `$` is a real zero-length regex result. Map the Search Core hit back to
	// an MSHTML range at an end-of-paragraph IMG without consuming that IMG.
	MSHTML::IHTMLDocument2Ptr dollarDocument;
	dollarDocument.CreateInstance(L"htmlfile");
	IPersistStreamInitPtr dollarPersist(dollarDocument);
	if (!result && (!dollarDocument || !dollarPersist || FAILED(dollarPersist->InitNew()) || !WriteHtml(dollarDocument,
		L"<html><body><p><img id='dollar-start' src='about:blank'>alpha</p><p>tail<img id='dollar-end' src='about:blank'></p></body></html>"))) result = 67;
	if (!result)
	{
		AU::Search::SearchQuery dollarQuery; dollarQuery.Mode = AU::Search::SearchMode::Regex; dollarQuery.Multiline = true; dollarQuery.Text = L"$";
		DocumentSearchCoordinator dollarCoordinator;
		if (!dollarCoordinator.Rebuild(dollarDocument, 71, dollarQuery)) result = 68;
		// The coordinator owns the paragraph-backed snapshot and its source
		// mapping.  Exercise the public result-range path rather than assuming a
		// body-wide test snapshot has identical paragraph separators.
		const AU::Search::SearchTextSnapshot& dollarSearchSnapshot = dollarCoordinator.GetSnapshot();
		const std::size_t dollarOffset = dollarSearchSnapshot.Text.find(L"tail") + 4;
		const AU::Search::SearchHit* dollarHit = NULL;
		std::size_t dollarHitIndex = static_cast<std::size_t>(-1);
		for (std::size_t index = 0; !result && index < dollarCoordinator.GetResults().GetCount(); ++index)
		{
			const AU::Search::SearchResult* candidate = dollarCoordinator.GetResults().GetAt(index);
			if (candidate != NULL && candidate->Hit.Start == dollarOffset && candidate->Hit.Length == 0)
			{
				dollarHit = &candidate->Hit;
				dollarHitIndex = index;
				break;
			}
		}
		MSHTML::IHTMLTxtRangePtr dollarRange;
		if (!result && (dollarHit == NULL || dollarHitIndex == static_cast<std::size_t>(-1) ||
			!dollarCoordinator.CreateResultRange(dollarDocument, 71, dollarHitIndex, dollarRange))) result = 69;
		if (!result)
		{
			dollarRange->text = L"dollar-marker";
			CString html(static_cast<LPCWSTR>(_bstr_t(MSHTML::IHTMLElementPtr(dollarDocument->body)->innerHTML))); html.MakeUpper();
			const int start = html.Find(L"ID=DOLLAR-START"), end = html.Find(L"ID=DOLLAR-END"), marker = html.Find(L"DOLLAR-MARKER");
			if (start < 0 || end < start || marker < end || html.Find(L"ALPHA") < 0) result = 70;
		}
		// `^` has the same collapsed-range contract at an IMG at the beginning
		// of a paragraph: right-affinity keeps the control before the insertion.
		AU::Search::SearchQuery startQuery; startQuery.Mode = AU::Search::SearchMode::Regex; startQuery.Multiline = true; startQuery.Text = L"^";
		DocumentSearchCoordinator startCoordinator;
		if (!result && !startCoordinator.Rebuild(dollarDocument, 72, startQuery)) result = 71;
		const AU::Search::SearchResult* startResult = !result && startCoordinator.GetResults().GetCount() != 0
			? startCoordinator.GetResults().GetAt(0) : NULL;
		MSHTML::IHTMLTxtRangePtr startRange;
		if (!result && (startResult == NULL || startResult->Hit.Start != 0 || startResult->Hit.Length != 0 ||
			!startCoordinator.CreateResultRange(dollarDocument, 72, 0, startRange))) result = 72;
		if (!result)
		{
			startRange->text = L"start-marker";
			CString html(static_cast<LPCWSTR>(_bstr_t(MSHTML::IHTMLElementPtr(dollarDocument->body)->innerHTML))); html.MakeUpper();
			const int start = html.Find(L"ID=DOLLAR-START"), marker = html.Find(L"START-MARKER"), alpha = html.Find(L"ALPHA");
			if (start < 0 || marker < start || alpha < marker) result = 73;
		}
	}
	// Two adjacent IMG have one text offset. The adapter's documented
	// right-affinity inserts after the last zero-text control, never between
	// or before either image.
	const std::size_t twinsOffset = snapshot.Text.find(L"twins");
	MSHTML::IHTMLTxtRangePtr twinsRange;
	if (!result && (twinsOffset == std::wstring::npos || !adapter.CreateHitRange(document, snapshot, AU::Search::SearchHit(twinsOffset, 0), twinsRange))) result = 63;
	if (!result)
	{
		twinsRange->text = L"marker-";
		CString html(static_cast<LPCWSTR>(_bstr_t(MSHTML::IHTMLElementPtr(document->body)->innerHTML))); html.MakeUpper();
		const int first = html.Find(L"ID=TWIN-FIRST"), second = html.Find(L"ID=TWIN-SECOND"), marker = html.Find(L"MARKER-TWINS");
		if (first < 0 || second < first || marker < second) result = 64;
	}
	// A positive lookahead immediately after a block image is a collapsed Search
	// Core hit. The same right-affinity must preserve that image and insert on
	// its text side, rather than letting an MSHTML range consume the control.
	AU::Search::SearchQuery blockQuery; blockQuery.Mode = AU::Search::SearchMode::Regex; blockQuery.Text = L"(?=block-after)";
	DocumentSearchCoordinator blockCoordinator;
	if (!result && !blockCoordinator.Rebuild(document, 73, blockQuery)) result = 74;
	const AU::Search::SearchResult* blockResult = !result && blockCoordinator.GetResults().GetCount() == 1
		? blockCoordinator.GetResults().GetAt(0) : NULL;
	MSHTML::IHTMLTxtRangePtr blockRange;
	if (!result && (blockResult == NULL || blockResult->Hit.Length != 0 ||
		!blockCoordinator.CreateResultRange(document, 73, 0, blockRange))) result = 75;
	if (!result)
	{
		blockRange->text = L"block-marker";
		CString html(static_cast<LPCWSTR>(_bstr_t(MSHTML::IHTMLElementPtr(document->body)->innerHTML))); html.MakeUpper();
		const int image = html.Find(L"ID=BLOCK-IMAGE"), marker = html.Find(L"BLOCK-MARKER"), text = html.Find(L"BLOCK-AFTER");
		if (image < 0 || marker < image || text < marker) result = 76;
	}

	DocumentSearchCoordinator coordinator;
	AU::Search::SearchQuery query;
	if (!result)
	{
		for (const wchar_t* incrementalQuery : { L"s", L"se", L"sec", L"second" })
		{
			query.Text = incrementalQuery;
			if (!coordinator.Rebuild(document, 43, query)) { result = 80; break; }
		}
		if (!result && (coordinator.GetSnapshotBuildCountForTest() != 1 ||
			coordinator.GetSearchQueryRunCountForTest() != 4 ||
			coordinator.GetSession().GetHitCount() != 1)) result = 81;
	}
	MSHTML::IHTMLTxtRangePtr resultRange;
	if (!result && (!coordinator.CreateResultRange(document, 43, 0, resultRange) || !resultRange ||
		wcsstr(static_cast<LPCWSTR>(_bstr_t(resultRange->text)), L"second") == NULL)) result = 34;
	query.Mode = AU::Search::SearchMode::Regex;
	query.Multiline = true;
	query.Text = L"first\\r?\\n(?:Section one\\r?\\n)?second";
	if (!result && (!coordinator.Rebuild(document, 43, query) || coordinator.GetResults().GetCount() != 1 ||
		!coordinator.CreateResultRange(document, 43, 0, resultRange) || !resultRange ||
		wcsstr(static_cast<LPCWSTR>(_bstr_t(resultRange->htmlText)), L"P") == NULL)) result = 53;
	if (!result)
	{
		// Find across paragraphs stays valid, while this structural range is the
		// runtime/MSHTML condition that Replace rejects before mutating the DOM.
		CString crossParagraphHtml(static_cast<LPCWSTR>(_bstr_t(resultRange->htmlText)));
		crossParagraphHtml.MakeUpper();
		if (crossParagraphHtml.Find(L"</P") < 0 || crossParagraphHtml.Find(L"<P") < 0) result = 57;
		const CString htmlBefore(static_cast<LPCWSTR>(_bstr_t(MSHTML::IHTMLElementPtr(document->body)->innerHTML)));
		if (CheckReplacementRange(resultRange, true) != ReplacementPreflightResult::CrossParagraph) result = 77;
		const CString htmlAfter(static_cast<LPCWSTR>(_bstr_t(MSHTML::IHTMLElementPtr(document->body)->innerHTML)));
		if (htmlBefore != htmlAfter || htmlAfter.Find(L"replacement-marker") >= 0) result = 78;
	}
	MSHTML::IHTMLTxtRangePtr singleParagraphRange;
	if (!result && (!adapter.CreateHitRange(document, snapshot, AU::Search::SearchHit(0, 5), singleParagraphRange) ||
		CheckReplacementRange(singleParagraphRange, true) != ReplacementPreflightResult::Allowed)) result = 79;
	query.Mode = AU::Search::SearchMode::Literal;
	query.Multiline = false;
	query.Text = L"second";
	if (!result && !coordinator.Rebuild(document, 43, query)) result = 54;
	AU::Search::SearchRange selectionScope;
	MSHTML::IHTMLTxtRangePtr bodySelection(MSHTML::IHTMLBodyElementPtr(document->body)->createTextRange());
	MSHTML::IHTMLElementCollectionPtr paragraphs(MSHTML::IHTMLElement2Ptr(document->body)->getElementsByTagName(L"P"));
        MSHTML::IHTMLElementPtr firstParagraph(paragraphs && paragraphs->length ? MSHTML::IHTMLElementPtr(paragraphs->item(_variant_t(0L), _variant_t())) : MSHTML::IHTMLElementPtr());
	if (!result && (!bodySelection || !firstParagraph)) result = 19;
	if (!result)
	{
		bodySelection->moveToElementText(firstParagraph);
		bodySelection->collapse(VARIANT_TRUE);
		bodySelection->moveEnd(L"character", 5);
	}
	if (!result && (!coordinator.TryGetSearchRange(43, bodySelection, &selectionScope) ||
		selectionScope.Length == 0 || coordinator.TryGetSearchRange(44, bodySelection, &selectionScope))) result = 19;
	bool wrapped = false;
	if (!result && (!coordinator.SelectFromRange(document, 43, firstRange, AU::Search::SearchDirection::Forward, &wrapped) || wrapped)) result = 14;
	if (!result && coordinator.SelectFromOffset(document, 44, 0, AU::Search::SearchDirection::Forward, &wrapped) != NULL) result = 15;
	query.Text = L"inline-after";
	if (!result && (!coordinator.Rebuild(document, 44, query) || coordinator.GetResults().GetCount() != 1 ||
		coordinator.CreateResultRange(document, 44, 0, resultRange) == false || !resultRange ||
		wcscmp(static_cast<LPCWSTR>(_bstr_t(resultRange->text)), L"inline-after") != 0)) result = 35;
	if (!result)
	{
		resultRange->text = L"after-replaced";
		CString html(static_cast<LPCWSTR>(_bstr_t(MSHTML::IHTMLElementPtr(document->body)->innerHTML)));
		html.MakeUpper();
		if (html.Find(L"ID=INLINE-IMAGE") < 0 || html.Find(L"ID=BLOCK-IMAGE") < 0 || html.Find(L"AFTER-REPLACED") < 0) result = 47;
	}
	query.Text = L"image before";
	if (!result && (!coordinator.Rebuild(document, 44, query) || coordinator.GetResults().GetCount() != 1 ||
		!coordinator.CreateResultRange(document, 44, 0, resultRange) || !resultRange)) result = 48;
	if (!result)
	{
		resultRange->text = L"before-replaced";
		CString html(static_cast<LPCWSTR>(_bstr_t(MSHTML::IHTMLElementPtr(document->body)->innerHTML)));
		html.MakeUpper();
		if (html.Find(L"ID=INLINE-IMAGE") < 0 || html.Find(L"ID=BLOCK-IMAGE") < 0 || html.Find(L"BEFORE-REPLACED") < 0 || html.Find(L"AFTER-REPLACED") < 0) result = 49;
	}
	query.Text = L"strong";
	if (!result && (!coordinator.Rebuild(document, 44, query) || coordinator.GetResults().GetCount() != 1 ||
		!coordinator.CreateResultRange(document, 44, 0, resultRange) || !resultRange)) result = 50;
	if (!result)
	{
		resultRange->text = L"formatted";
		CString html(static_cast<LPCWSTR>(_bstr_t(MSHTML::IHTMLElementPtr(document->body)->innerHTML)));
		html.MakeUpper();
		if (html.Find(L"STRONG") < 0 || html.Find(L"EMPHASIS") < 0 || html.Find(L"<A") < 0 ||
			html.Find(L"TABLE") < 0 || html.Find(L"CLASS=IMAGE") < 0 || html.Find(L"ID=INLINE-IMAGE") < 0 ||
			html.Find(L"ID=BLOCK-IMAGE") < 0) result = 51;
	}
	query.Text = L"block-after";
	if (!result && (!coordinator.Rebuild(document, 44, query) || coordinator.GetResults().GetCount() != 1 ||
		coordinator.CreateResultRange(document, 44, 0, resultRange) == false || !resultRange ||
		wcscmp(static_cast<LPCWSTR>(_bstr_t(resultRange->text)), L"block-after") != 0)) result = 36;
	if (!result)
	{
		resultRange->text = L"block-replaced";
		CString html(static_cast<LPCWSTR>(_bstr_t(MSHTML::IHTMLElementPtr(document->body)->innerHTML)));
		html.MakeUpper();
		if (html.Find(L"ID=BLOCK-IMAGE") < 0 || html.Find(L"BLOCK-REPLACED") < 0 || html.Find(L"ID=INLINE-IMAGE") < 0) result = 58;
	}
	// The preceding replacement mutates the hosted DOM directly.  Production
	// callers advance their document generation; this focused harness performs
	// the equivalent explicit invalidation before querying the new text.
	coordinator.Invalidate();
	query.Text = L"block-replaced";
	if (!result && (!coordinator.Rebuild(document, 44, query) || coordinator.GetSession().GetHitCount() != 1 ||
		coordinator.GetResults().GetCount() != 1)) result = 16;
	std::wstring tablePreview;
	if (!result && !coordinator.GetResultPreview(0, &tablePreview)) result = 116;
	if (!result && tablePreview.find(L"block-replaced") == std::wstring::npos) result = 117;
	if (!result && (coordinator.SelectResult(document, 44, 0) == NULL || coordinator.SelectResult(document, 45, 0) != NULL)) result = 16;
	AU::Search::SearchRange resultOnly(coordinator.GetSnapshot().Text.find(L"block-replaced"), 14);
	if (!result && (!coordinator.Rebuild(document, 44, query, NULL, &resultOnly) || coordinator.GetResults().GetCount() != 1)) result = 17;
	query.Text = L"table cell";
	if (!result && (!coordinator.Rebuild(document, 44, query) || coordinator.GetResults().GetCount() != 1 ||
		!coordinator.CreateResultRange(document, 44, 0, resultRange) ||
		_bstr_t(resultRange->text) != _bstr_t(L"table cell"))) result = 166;
	// Editor scopes are converted to a snapshot range before matching.  A
	// selection scope must exclude hits outside it for both literal and regex
	// backends, while retaining normal result/navigation metadata.
	query.Scope = AU::Search::SearchScope::Selection;
	query.Mode = AU::Search::SearchMode::Literal;
	query.Text = L"first";
	// Include the paragraph separator as well: multiline regex may consume the
	// CR before the LF depending on the MSHTML body-text representation.
	AU::Search::SearchRange secondScope(coordinator.GetSnapshot().Text.find(L"second"), 8);
	if (!result && (!coordinator.Rebuild(document, 44, query, NULL, &secondScope) || coordinator.GetResults().GetCount() != 0)) result = 20;
	query.Text = L"second";
	if (!result && (!coordinator.Rebuild(document, 44, query, NULL, &secondScope) || coordinator.GetResults().GetCount() != 1)) result = 21;
	// The editor prepares the snapshot before mapping its MSHTML scope.  A
	// scoped execution must therefore run one query, not a provisional whole-
	// document query followed by the scoped one.
	DocumentSearchCoordinator scopedCoordinator;
	scopedCoordinator.EnsureSnapshot(document, 44);
	if (!result && (!scopedCoordinator.Rebuild(document, 44, query, NULL, &secondScope) ||
		scopedCoordinator.GetSnapshotBuildCountForTest() != 1 ||
		scopedCoordinator.GetSearchQueryRunCountForTest() != 1 ||
		scopedCoordinator.GetResults().GetCount() != 1)) result = 82;

	query.Mode = AU::Search::SearchMode::Regex;
	query.Scope = AU::Search::SearchScope::CurrentSection;
	query.Text = L"^(?<word>second)(?<optional>z)?\\r?$";
	query.Multiline = true;
	if (!result && (!coordinator.Rebuild(document, 45, query, NULL, &secondScope) || coordinator.GetSession().GetHitCount() != 1)) result = 17;
	const AU::Search::SearchResult* namedResult = coordinator.GetResults().GetAt(0);
	if (!result && !namedResult) result = 22;
	if (!result && namedResult->Hit.Captures.size() != 2) result = 23;
	if (!result && (namedResult->Hit.Captures[0].GroupIndex != 1 || namedResult->Hit.Captures[0].Name != L"word" ||
		!namedResult->Hit.Captures[0].Matched)) result = 24;
	if (!result && namedResult->Hit.Captures[0].Length != 6) result = 25;
	if (!result && (namedResult->Hit.Captures[1].GroupIndex != 2 || namedResult->Hit.Captures[1].Name != L"optional" ||
		namedResult->Hit.Captures[1].Matched)) result = 26;
	AU::RegexBackend::Options replacementOptions;
	replacementOptions.Pattern = L"(?<first>second)(?<optional>z)?";
	replacementOptions.Global = VARIANT_TRUE;
	CSimpleArray<AU::RegexBackend::MatchData> replacementMatches;
	CString replacementError;
	if (!result && (!AU::RegexBackend::Execute(replacementOptions, L"second", replacementMatches, replacementError) ||
		replacementMatches.GetSize() != 1 || replacementMatches[0].SubMatches.GetSize() != 2 ||
		replacementMatches[0].SubMatches[0] != L"second" || !replacementMatches[0].SubMatches[1].IsEmpty())) result = 32;
	const std::wstring subject = L"xxsecondtrailing";
	replacementOptions.Pattern = L"\\A(second)\\z";
	if (!result && (!AU::RegexBackend::ExecuteText(replacementOptions,
		std::wstring_view(subject).substr(2, 6), replacementMatches, replacementError) ||
		replacementMatches.GetSize() != 1 || replacementMatches[0].SubMatches.GetSize() != 1 ||
		replacementMatches[0].SubMatches[0] != L"second")) result = 126;
	query.Text = L"\\b\\x{043A}\\x{043E}\\x{0442}\\b";
	query.UnicodeProperties = true;
	if (!result && (!coordinator.Rebuild(document, 46, query) || coordinator.GetSession().GetHitCount() != 1)) result = 18;
	query.Text = L"(";
	std::wstring regexError;
	if (!result && coordinator.Rebuild(document, 47, query, &regexError)) result = 119;
	if (!result && regexError.empty()) result = 120;
	if (!result && coordinator.GetSession().IsValid()) result = 121;
	}
	if (!result)
	{
		for (const std::size_t count : { static_cast<std::size_t>(800), static_cast<std::size_t>(10000), static_cast<std::size_t>(65000) })
		{
			result = VerifyLargeFindAllResultSet(count);
			if (result) break;
		}
	}

	if (!result)
		result = VerifyWholeWordRegex();
	if (!result)
		result = VerifyZeroLengthRegexReplaceSemantics();
	if (!result)
		result = VerifyEmptyParagraphRegexAnchors();
	if (!result)
		result = VerifyDigitReplacementAtParagraphStart();

	if (!result)
	{
		MSHTML::IHTMLElementPtr body(document->body);
		body->innerHTML = L"<div id=fbw_body><p id=first>one&nbsp;two</p><p id=second>next</p><p id=last></p></div>";
		MSHTML::IHTMLDocument3Ptr dom(document);
		DocumentSearchCoordinator incremental;
		SearchDocumentAdapter reference;
		incremental.EnsureSnapshot(document, 1);
		auto verifyLocalEdit = [&](const wchar_t* id, const wchar_t* text, std::uint64_t generation) {
			MSHTML::IHTMLElementPtr paragraph(dom->getElementById(id));
			paragraph->innerText = text;
			incremental.Invalidate(true);
			incremental.NoteDirtyScope(paragraph);
			incremental.EnsureSnapshot(document, generation);
			const auto expected = reference.BuildSnapshot(document, generation);
			const auto& actual = incremental.GetSnapshot();
			if (actual.Text != expected.Text || actual.Segments.size() != expected.Segments.size() ||
				incremental.GetSnapshotBuildCountForTest() != 1 || actual.DocumentGeneration != generation)
				return false;
			for (std::size_t offset = 0; offset <= actual.Text.size(); ++offset)
			{
				AU::Search::SearchDocumentPosition before = {}, after = {};
				if (actual.TryGetDocumentPosition(offset, &after) != expected.TryGetDocumentPosition(offset, &before) ||
					before.SourceId != after.SourceId || before.SourceOffset != after.SourceOffset)
					return false;
			}
			return true;
		};
		if (!verifyLocalEdit(L"first", L"longer\u00a0text", 2)) result = 122;
		if (!result && !verifyLocalEdit(L"last", L"tail", 3)) result = 123;
		if (!result && !verifyLocalEdit(L"last", L"", 4)) result = 124;
		MSHTML::IHTMLElementPtr root(dom->getElementById(L"fbw_body"));
		root->insertAdjacentHTML(L"beforeEnd", L"<p>new paragraph</p>");
		incremental.Invalidate(true);
		incremental.NoteDirtyScope(root);
		incremental.EnsureSnapshot(document, 5);
		if (!result && (incremental.GetSnapshotBuildCountForTest() != 2 ||
			incremental.GetSnapshot().Text != reference.BuildSnapshot(document, 5).Text))
			result = 125;
	}

	if (!result)
	{
		MSHTML::IHTMLBodyElementPtr rangeBody(document->body);
		MSHTML::IHTMLElementPtr body(rangeBody);
		body->innerHTML = L"<div id=fbw_body><p>one&nbsp;<strong>two&nbsp;</strong>three</p>"
			L"<p id=unaligned>one&nbsp;two<br>three</p><p>unbroken</p></div>";
		SearchDocumentAdapter adapter;
		const auto snapshot = adapter.BuildSnapshot(document, 42);
		MSHTML::IHTMLTxtRangePtr range(rangeBody->createTextRange());
		range->moveToElementText(MSHTML::IHTMLDocument3Ptr(document)->getElementById(L"unaligned"));
		const _bstr_t rawRangeText(range->text);
		const std::wstring_view unaligned(static_cast<LPCWSTR>(rawRangeText), rawRangeText.length());
		if (snapshot.Segments.size() != 3 || snapshot.Text.find(L"one\u00a0two\u00a0three") != 0 ||
			unaligned.find(L'\n') == std::wstring_view::npos)
			result = 126;
		else
		{
			const auto& paragraph = snapshot.Segments[1];
			std::wstring logical(unaligned);
			logical[3] = L'\u00A0';
			if (std::wstring_view(snapshot.Text).substr(paragraph.SearchOffset, paragraph.Length) != logical)
				result = 127;
		}
	}

	if (!result)
	{
		MSHTML::IHTMLElementPtr body(document->body);
		body->innerHTML = L"<div id=fbw_body><p id=whitespace>placeholder</p></div>";
		MSHTML::IHTMLDOMNodePtr paragraph(MSHTML::IHTMLDocument3Ptr(document)->getElementById(L"whitespace"));
		MSHTML::IHTMLDOMNodePtr(paragraph->firstChild)->nodeValue = _variant_t(L"Tab\tx Soft\u00ADx Zero\u200Bx");
		SearchDocumentAdapter adapter;
		const auto snapshot = adapter.BuildSnapshot(document, 43);
		AU::Search::SearchQuery query;
		for (LPCWSTR pattern : { L"Tab x", L"Soft x", L"Zero x" })
		{
			query.Text = pattern;
			if (!AU::Search::FindLiteralMatches(snapshot.Text, query).empty()) result = 167;
		}
	}

	if (!result)
	{
		MSHTML::IHTMLBodyElementPtr body(document->body);
		MSHTML::IHTMLElementPtr(body)->innerHTML = L"<div id=fbw_body><p id=whitespace>placeholder</p></div>";
		const auto paragraph = MSHTML::IHTMLDocument3Ptr(document)->getElementById(L"whitespace");
		MSHTML::IHTMLDOMNodePtr(MSHTML::IHTMLDOMNodePtr(paragraph)->firstChild)->nodeValue =
			_variant_t(L"Joined   test");
		auto native = body->createTextRange();
		native->moveToElementText(paragraph);
		const bool collapsed = _bstr_t(native->text).length() < 13;
		SearchDocumentAdapter adapter;
		auto snapshot = adapter.BuildSnapshot(document, 44);
		AU::Search::SearchQuery query;
		query.Text = L"Joined test";
		if (!AU::Search::FindLiteralMatches(snapshot.Text, query).empty()) result = 168;
		query.Text = L"Joined   test";
		const auto matches = AU::Search::FindLiteralMatches(snapshot.Text, query);
		MSHTML::IHTMLTxtRangePtr range;
		if (matches.size() != 1 || adapter.CreateHitRange(document, snapshot, matches[0], range) == collapsed) result = 169;
		query.Text = L"test";
		const auto suffix = AU::Search::FindLiteralMatches(snapshot.Text, query);
		if (suffix.size() != 1 || !adapter.CreateHitRange(document, snapshot, suffix[0], range) ||
			_bstr_t(range->text) != _bstr_t(L"test")) result = 170;

		// Editing this block must discard a projection computed for its old
		// whitespace. The first hit after refresh and its inverse still agree.
		MSHTML::IHTMLDOMNodePtr(MSHTML::IHTMLDOMNodePtr(paragraph)->firstChild)->nodeValue =
			_variant_t(L"Joined test");
		if (!result && !adapter.RefreshParagraph(document, paragraph, snapshot, 45)) result = 171;
		const auto refreshed = AU::Search::FindLiteralMatches(snapshot.Text, query);
		std::size_t offset = 0;
		if (!result && (refreshed.size() != 1 ||
			!adapter.CreateHitRange(document, snapshot, refreshed[0], range) ||
			_bstr_t(range->text) != _bstr_t(L"test") ||
			!adapter.TryGetSearchOffset(snapshot, range, false, &offset) ||
			offset != refreshed[0].Start)) result = 172;
	}

	persist = NULL;
	document = NULL;
	scopedPersist = NULL;
	scopedDocument = NULL;
	CoUninitialize();
	if (result != 0)
		fprintf(stderr, "FAIL: search-document-adapter checkpoint %d\n", result);
	return result;
}
