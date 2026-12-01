#include <stdio.h>
#include <vector>

#include "RegexPcre2MatchLoop.h"

static bool Collect(
	const wchar_t* pattern,
	const wchar_t* subject,
	bool global,
	const std::vector<PCRE2_SIZE>& expected,
	uint32_t compileOptions = PCRE2_UTF,
	int expectedResult = 0)
{
	int errorNumber = 0;
	PCRE2_SIZE errorOffset = 0;
	pcre2_code* code = pcre2_compile(
		reinterpret_cast<PCRE2_SPTR>(pattern),
		static_cast<PCRE2_SIZE>(wcslen(pattern)),
		compileOptions,
		&errorNumber,
		&errorOffset,
		NULL);
	if (code == NULL)
		return false;
	pcre2_match_data* matchData = pcre2_match_data_create_from_pattern(code, NULL);
	if (matchData == NULL) {
		pcre2_code_free(code);
		return false;
	}

	std::vector<PCRE2_SIZE> actual;
	const int result = AU::RegexPcre2::ForEachMatch(
		code,
		reinterpret_cast<PCRE2_SPTR>(subject),
		static_cast<PCRE2_SIZE>(wcslen(subject)),
		global,
		matchData,
		NULL,
		[&actual](int, PCRE2_SIZE* ovector) { actual.push_back(ovector[0]); },
		AU::RegexPcre2::CanReuseUtfValidation(code, pattern));
	pcre2_match_data_free(matchData);
	pcre2_code_free(code);
	return result == expectedResult && actual == expected;
}

int wmain()
{
	if (!Collect(L"a", L"baac", true, { 1, 2 }))
		return 1;
	if (!Collect(L"(?:)", L"ab", true, { 0, 1, 2 }))
		return 2;
	if (!Collect(L"(?:|ab)", L"ab", true, { 0, 1, 2 }))
		return 3;
	if (!Collect(L"(?:|\\x{1F600})", L"\xD83D\xDE00", true, { 0, 2 }))
		return 4;
	if (!Collect(L"a", L"baac", false, { 1 }))
		return 5;
	if (!Collect(L"\\b\\x{0441}\\x{043B}\\x{043E}\\x{0432}\\x{043E}\\b", L"\x0441\x043B\x043E\x0432\x043E", true, { 0 }, PCRE2_UTF | PCRE2_UCP))
		return 6;
	if (!Collect(L"\\w+", L"\x0420\x0443\x0441\x0441\x043A\x0438\x0439 English", true, { 0, 8 }, PCRE2_UTF | PCRE2_UCP))
		return 7;
	if (!Collect(L"a", L"a\xD800", true, {}, PCRE2_UTF, PCRE2_ERROR_UTF16_ERR1))
		return 8;
	if (!Collect(L"\\C", L"\xD83D\xDE00", true, { 0 }, PCRE2_UTF, PCRE2_ERROR_BADUTFOFFSET))
		return 9;
	if (!Collect(L"\\C", L"\xD83D\xDE00", true, { 0, 1 }, 0))
		return 10;
	if (!Collect(L"(?:\\x{1F1E6}|\\X)", L"\xD83C\xDDE6\xD83C\xDDE7\xD83C\xDDE8", true, { 0, 2 }))
		return 11;
	if (!Collect(L"(?<=a)b", L"abab", true, { 1, 3 }))
		return 12;
	if (!Collect(L"\\b", L"aa \xD83D\xDE00 bb", true, { 0, 2, 6, 8 }) ||
		!Collect(L"\\B", L"aa \xD83D\xDE00 bb", true, { 1, 3, 5, 7 }))
		return 13;
	if (!Collect(L"\\b", L"\x043A\x043E\x0442 \xD83D\xDE00 x", true, { 0, 3, 7, 8 }, PCRE2_UTF | PCRE2_UCP) ||
		!Collect(L"\\B", L"\x043A\x043E\x0442 \xD83D\xDE00 x", true, { 1, 2, 4, 6 }, PCRE2_UTF | PCRE2_UCP))
		return 14;
	if (!Collect(L"\\b", L"a\xD800", true, {}, PCRE2_UTF, PCRE2_ERROR_UTF16_ERR1))
		return 15;
	printf("PCRE2 matching-loop smoke test passed.\n");
	return 0;
}
