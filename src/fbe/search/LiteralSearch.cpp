#include "LiteralSearch.h"

#include <string_view>

#include <windows.h>

namespace AU {
namespace Search {
namespace {

bool IsWordCharacter(wchar_t character)
{
	if (character == L'_')
		return true;

	WORD characterType = 0;
	WORD characterType3 = 0;
	if (!::GetStringTypeW(CT_CTYPE1, &character, 1, &characterType) ||
		!::GetStringTypeW(CT_CTYPE3, &character, 1, &characterType3))
		return false;
	return (characterType & (C1_ALPHA | C1_DIGIT)) != 0 ||
		(characterType3 & (C3_LEXICAL | C3_NONSPACING | C3_DIACRITIC | C3_VOWELMARK)) != 0;
}

bool IsWholeWordMatch(const std::wstring& text, std::size_t start, std::size_t length)
{
	const bool hasWordBefore = start > 0 && IsWordCharacter(text[start - 1]);
	const std::size_t end = start + length;
	const bool hasWordAfter = end < text.size() && IsWordCharacter(text[end]);
	return !hasWordBefore && !hasWordAfter;
}

std::wstring_view FoldTypographicSpaces(std::wstring_view text, std::wstring& storage)
{
	const auto first = text.find_first_of(L"\u00A0\u202F");
	if (first == std::wstring_view::npos) return text;
	storage.assign(text);
	for (std::size_t offset = first; offset < storage.size(); ++offset)
		if (storage[offset] == L'\u00A0' || storage[offset] == L'\u202F')
			storage[offset] = L' ';
	return storage;
}

wchar_t FoldAsciiCase(wchar_t character)
{
	return character >= L'A' && character <= L'Z' ? character + (L'a' - L'A') : character;
}

}

std::vector<SearchHit> FindLiteralMatches(const std::wstring& text, const SearchQuery& query)
{
	std::vector<SearchHit> hits;
	if (query.Mode != SearchMode::Literal || query.Text.empty() || query.Text.size() > text.size())
		return hits;

	std::wstring_view subject(text), needle(query.Text);
	std::wstring foldedSubject, foldedNeedle;
	// Fold only for this comparison. Each substitution is one UTF-16 unit,
	// so matches and whole-word boundaries still use the original offsets.
	if (!query.DistinguishSpaces && needle.find_first_of(L" \u00A0\u202F") != std::wstring_view::npos) {
		subject = FoldTypographicSpaces(subject, foldedSubject);
		needle = FoldTypographicSpaces(needle, foldedNeedle);
	}

	const std::size_t length = needle.size();
	const BOOL ignoreCase = query.MatchCase ? FALSE : TRUE;
	const wchar_t first = ignoreCase ? FoldAsciiCase(needle.front()) : needle.front();
	for (std::size_t start = 0; start + length <= subject.size(); )
	{
		const wchar_t initial = subject[start];
		if (first < 0x80 && initial < 0x80 &&
			first != (ignoreCase ? FoldAsciiCase(initial) : initial)) {
			++start;
			continue;
		}
		if (::CompareStringOrdinal(subject.data() + start, static_cast<int>(length), needle.data(),
				static_cast<int>(length), ignoreCase) == CSTR_EQUAL &&
			(!query.WholeWord || IsWholeWordMatch(text, start, length)))
		{
			hits.push_back(SearchHit(start, length));
			start += length;
		}
		else
		{
			++start;
		}
	}
	return hits;
}

}
}
