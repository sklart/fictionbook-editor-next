#pragma once

// Pure PCRE2-16 traversal shared by the production backend and native smoke
// tests. Consumers own extraction of captures and any UI/COM representation.
#ifndef PCRE2_CODE_UNIT_WIDTH
#define PCRE2_CODE_UNIT_WIDTH 16
#endif
#ifndef PCRE2_STATIC
#define PCRE2_STATIC
#endif
#include "pcre2.h"
#include <string_view>
#include <type_traits>

namespace AU {
namespace RegexPcre2 {

inline bool CanReuseUtfValidation(pcre2_code* code, std::wstring_view pattern)
{
	// NO_UTF_CHECK changes PCRE2's checked prefix. Keep its default
	// behavior for lookbehind and for \X. A standalone word boundary
	// inspects only its adjacent characters, including the previous
	// character already covered by its one-character lookbehind.
	const bool standaloneBoundary = pattern == L"\\b" || pattern == L"\\B";
	uint32_t options = 0;
	uint32_t maxLookbehind = 0;
	return pattern.find(L"\\X") == std::wstring_view::npos &&
		pcre2_pattern_info(code, PCRE2_INFO_ALLOPTIONS, &options) == 0 &&
		(options & (PCRE2_UTF | PCRE2_MATCH_INVALID_UTF)) == PCRE2_UTF &&
		pcre2_pattern_info(code, PCRE2_INFO_MAXLOOKBEHIND, &maxLookbehind) == 0 &&
		(maxLookbehind == 0 || (standaloneBoundary && maxLookbehind == 1));
}

inline PCRE2_SIZE AdvanceUtf16CodePoint(
	PCRE2_SPTR subject,
	PCRE2_SIZE subjectLength,
	PCRE2_SIZE offset)
{
	if (offset >= subjectLength)
		return subjectLength + 1;
	const PCRE2_UCHAR first = subject[offset++];
	if (first >= 0xd800 && first <= 0xdbff && offset < subjectLength) {
		const PCRE2_UCHAR second = subject[offset];
		if (second >= 0xdc00 && second <= 0xdfff)
			++offset;
	}
	return offset;
}

// Returns zero after normal completion, otherwise the PCRE2 matching error.
// The callback receives only collected matches: suppressed non-empty retries
// after an empty match preserve FBE's historical collection semantics.
// The subject remains immutable for the entire traversal, including callbacks.
template <typename MatchHandler>
int ForEachMatch(
	pcre2_code* code,
	PCRE2_SPTR subject,
	PCRE2_SIZE subjectLength,
	bool global,
	pcre2_match_data* matchData,
	pcre2_match_context* matchContext,
	MatchHandler onMatch,
	bool reuseUtfValidation = false,
	PCRE2_SIZE startOffset = 0,
	bool validatedSource = false)
{
	PCRE2_SIZE offset = startOffset;
	uint32_t globalOptions = 0;
	bool subjectChecked = validatedSource;
	uint32_t newline = 0;
	if (validatedSource)
		pcre2_pattern_info(code, PCRE2_INFO_NEWLINE, &newline);
	while (true)
	{
		// The first match starts at zero and validates the entire UTF-16
		// subject. Later matches only need the starting boundary checked.
		// A pattern such as \C can leave the next offset on a low surrogate.
		const bool characterBoundary = offset >= subjectLength ||
			(subject[offset] & 0xfc00) != 0xdc00;
		const uint32_t matchOptions = globalOptions |
			((reuseUtfValidation || validatedSource) && subjectChecked && characterBoundary ? PCRE2_NO_UTF_CHECK : 0);
		const int result = pcre2_match(
			code, subject, subjectLength, offset, matchOptions, matchData, matchContext);
		if (result == PCRE2_ERROR_NOMATCH) {
			if ((globalOptions & PCRE2_NOTEMPTY_ATSTART) != 0) {
				offset = AdvanceUtf16CodePoint(subject, subjectLength, offset);
				globalOptions = 0;
				if (offset <= subjectLength)
					continue;
			}
			return 0;
		}
		if (result < 0)
			return result;

		subjectChecked = true;
		PCRE2_SIZE* ovector = pcre2_get_ovector_pointer(matchData);
		const PCRE2_SIZE matchStart = ovector[0];
		const bool retryAtEmptyMatch =
			(globalOptions & PCRE2_NOTEMPTY_ATSTART) != 0 && offset == matchStart;
		if (retryAtEmptyMatch) {
			// Do not collect the retry. Continue from one full UTF-16 character
			// after the preceding empty match, including a surrogate pair.
			offset = AdvanceUtf16CodePoint(subject, subjectLength, offset);
			globalOptions = 0;
			if (offset <= subjectLength)
				continue;
			return 0;
		}

		if constexpr (std::is_same_v<decltype(onMatch(result, ovector)), bool>) {
			if (!onMatch(result, ovector))
				return 0;
		} else {
			onMatch(result, ovector);
		}

		if (!global)
			return 0;
		if (validatedSource && matchStart == ovector[1]) {
			offset = AdvanceUtf16CodePoint(subject, subjectLength, matchStart);
			if (offset > subjectLength)
				return 0;
			if (offset < subjectLength && (newline == PCRE2_NEWLINE_CRLF ||
				newline == PCRE2_NEWLINE_ANYCRLF || newline == PCRE2_NEWLINE_ANY) &&
				subject[matchStart] == '\r' && subject[offset] == '\n')
				++offset;
			continue;
		}

		if (!pcre2_next_match(matchData, &offset, &globalOptions))
			return 0;
	}
}

}
}
