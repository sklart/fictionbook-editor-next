#include "LiteralSearch.h"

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

bool IsTypographicSpace(wchar_t character)
{
	return character == L' ' || character == L'\u00A0' || character == L'\u202F';
}

bool EqualRun(const wchar_t* candidate, const wchar_t* pattern, std::size_t length, bool matchCase)
{
	return length == 0 || ::CompareStringOrdinal(candidate, static_cast<int>(length),
		pattern, static_cast<int>(length), matchCase ? FALSE : TRUE) == CSTR_EQUAL;
}

bool MatchesAt(const wchar_t* candidate, const SearchQuery& query, const std::vector<std::size_t>& spaces)
{
	const wchar_t* pattern = query.Text.data();
	std::size_t start = 0;
	for (const auto offset : spaces)
	{
		if (!EqualRun(candidate + start, pattern + start, offset - start, query.MatchCase) ||
			!IsTypographicSpace(candidate[offset]))
			return false;
		start = offset + 1;
	}
	return EqualRun(candidate + start, pattern + start, query.Text.size() - start, query.MatchCase);
}

}

std::vector<SearchHit> FindLiteralMatches(const std::wstring& text, const SearchQuery& query)
{
	std::vector<SearchHit> hits;
	if (query.Mode != SearchMode::Literal || query.Text.empty() || query.Text.size() > text.size())
		return hits;

	const std::size_t length = query.Text.size();
	// Only query positions are indexed. The snapshot and all match offsets
	// continue to refer to the unchanged document.
	std::vector<std::size_t> spaces;
	if (!query.DistinguishSpaces)
		for (std::size_t offset = 0; offset < length; ++offset)
			if (IsTypographicSpace(query.Text[offset]))
				spaces.push_back(offset);
	for (std::size_t start = 0; start + length <= text.size(); )
	{
		if (MatchesAt(text.data() + start, query, spaces) &&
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
