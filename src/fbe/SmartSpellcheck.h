#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace SmartSpellcheck
{
enum class Style : uint8_t { Classic, Letters, Combined };
inline constexpr Style ParseStyle(int value)
{
	switch (value)
	{
	case 1: return Style::Letters;
	case 2: return Style::Combined;
	default: return Style::Classic;
	}
}

struct Options
{
	Style style = Style::Classic;
	bool ocr = false;
	bool mixed = false;

	bool operator==(const Options& other) const
	{
		return style == other.style && ocr == other.ocr && mixed == other.mixed;
	}
};

inline constexpr size_t WordLimit = 32;

enum class Alphabet : uint8_t { Latin, Cyrillic, Other };
inline wchar_t Lower(wchar_t c)
{
	if ((c >= L'A' && c <= L'Z') || (c >= L'\u0410' && c <= L'\u042f')) return c + 32;
	return c == L'\u0401' ? L'\u0451' : c;
}

inline Alphabet Script(wchar_t c)
{
	c = Lower(c);
	if ((c >= L'a' && c <= L'z') || (c >= L'\u00c0' && c <= L'\u024f' &&
		c != L'\u00d7' && c != L'\u00f7') || (c >= L'\u1e00' && c <= L'\u1eff')) return Alphabet::Latin;
	if ((c >= L'\u0400' && c <= L'\u0481') || (c >= L'\u048a' && c <= L'\u052f')) return Alphabet::Cyrillic;
	return Alphabet::Other;
}

struct Confusion { std::wstring_view first, second; Alphabet alphabet; };
inline constexpr Confusion OcrRules[] = {
	{L"\u043e", L"0", Alphabet::Cyrillic}, {L"\u0437", L"3", Alphabet::Cyrillic},
	{L"I", L"l", Alphabet::Latin}, {L"I", L"1", Alphabet::Latin},
	{L"l", L"1", Alphabet::Latin}, {L"rn", L"m", Alphabet::Latin},
	{L"o", L"0", Alphabet::Latin},
	{L"\u0448", L"\u0449", Alphabet::Cyrillic}, {L"\u044c", L"\u044a", Alphabet::Cyrillic},
	{L"\u0435", L"\u0451", Alphabet::Cyrillic}
};

inline constexpr std::wstring_view LatinLookalikes = L"aceopxABCEHKMOPTX";
inline constexpr std::wstring_view CyrillicLookalikes =
	L"\u0430\u0441\u0435\u043e\u0440\u0445\u0410\u0412\u0421\u0415\u041d\u041a\u041c\u041e\u0420\u0422\u0425";

inline bool SafeOffsets(std::wstring_view word)
{
	return !word.empty() && word.size() <= WordLimit &&
		std::all_of(word.begin(), word.end(), [](wchar_t c) {
			return Script(c) != Alphabet::Other || (c >= L'0' && c <= L'9');
		});
}

// Require a single confusable minority letter and a clear majority. Suppress links,
// mail addresses, compounds and identifiers using the original paragraph context.
inline uint32_t MixedScript(std::wstring_view word, std::wstring_view paragraph, size_t offset)
{
	if (word.size() < 4 || !SafeOffsets(word) || offset > paragraph.size() ||
		word.size() > paragraph.size() - offset) return 0;
	size_t latin = 0, cyrillic = 0, lastLatin = 0, lastCyrillic = 0;
	for (size_t i = 0; i < word.size(); ++i)
	{
		switch (Script(word[i]))
		{
		case Alphabet::Latin: ++latin; lastLatin = i; break;
		case Alphabet::Cyrillic: ++cyrillic; lastCyrillic = i; break;
		default: return 0;
		}
	}
	size_t suspect;
	if (latin == 1 && LatinLookalikes.find(word[lastLatin]) != std::wstring_view::npos)
		suspect = lastLatin;
	else if (cyrillic == 1 && CyrillicLookalikes.find(word[lastCyrillic]) != std::wstring_view::npos)
	{
		if (std::all_of(word.begin(), word.end(), [](wchar_t c) { return Lower(c) != c; })) return 0;
		suspect = lastCyrillic;
	}
	else return 0;

	const auto delimiter = [](wchar_t c) {
		return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n' || c == L'\u00a0';
	};
	const auto technical = [](wchar_t c) {
		return std::wstring_view(L"@/\\_-=+:#").find(c) != std::wstring_view::npos;
	};
	const size_t end = offset + word.size();
	for (size_t i = offset; i > 0 && !delimiter(paragraph[i - 1]); --i)
	{
		const wchar_t c = paragraph[i - 1];
		if (technical(c) || (c == L'.' && i >= 2 && Script(paragraph[i - 2]) != Alphabet::Other))
			return 0;
		if (offset - i >= WordLimit * 2) return 0;
	}
	for (size_t i = end; i < paragraph.size() && !delimiter(paragraph[i]); ++i)
	{
		const wchar_t c = paragraph[i];
		if (technical(c) || (c == L'.' && i + 1 < paragraph.size() && Script(paragraph[i + 1]) != Alphabet::Other))
			return 0;
		if (i - end >= WordLimit * 2) return 0;
	}
	return uint32_t{1} << suspect;
}

struct Alignment
{
	int cost = 1000;
	uint32_t letters = 0;
	bool uncertain = false;
};

inline bool Matches(std::wstring_view word, std::wstring_view pattern)
{
	return word.size() >= pattern.size() &&
		std::equal(pattern.begin(), pattern.end(), word.begin(), [](wchar_t a, wchar_t b) {
			// I/l/1 models uppercase I specifically.
			return a == L'I' ? b == L'I' : Lower(a) == Lower(b);
		});
}

inline std::vector<std::wstring> OcrCandidates(std::wstring_view word, Alphabet alphabet)
{
	std::vector<std::wstring> candidates;
	if (!SafeOffsets(word) || word.size() < 3) return candidates;
	for (size_t i = 0; i < word.size() && candidates.size() < 12; ++i)
		for (const auto& rule : OcrRules)
		{
			if (rule.alphabet != alphabet || candidates.size() >= 12) continue;
			const auto offer = [&](std::wstring_view from, std::wstring_view to) {
				if (!Matches(word.substr(i), from) || candidates.size() >= 12) return;
				std::wstring candidate(word);
				candidate.replace(i, from.size(), to);
				if (Lower(word[i]) != word[i] && alphabet == Alphabet::Cyrillic &&
					Script(candidate[i]) == Alphabet::Cyrillic)
					candidate[i] = candidate[i] == L'\u0451' ? L'\u0401' : candidate[i] - 32;
				if (std::all_of(candidate.begin(), candidate.end(), [alphabet](wchar_t c) { return Script(c) == alphabet; }) &&
					std::find(candidates.begin(), candidates.end(), candidate) == candidates.end())
					candidates.push_back(std::move(candidate));
			};
			offer(rule.first, rule.second);
			offer(rule.second, rule.first);
		}
	return candidates;
}

inline constexpr Confusion SpellingRules[] = {
	{L"\u0430", L"\u043e", Alphabet::Cyrillic}, {L"\u0435", L"\u0438", Alphabet::Cyrillic},
	{L"\u0441", L"\u0437", Alphabet::Cyrillic}, {L"\u0442", L"\u0434", Alphabet::Cyrillic},
	{L"\u0431", L"\u043f", Alphabet::Cyrillic}, {L"\u0433", L"\u043a", Alphabet::Cyrillic},
	{L"\u0432", L"\u0444", Alphabet::Cyrillic}, {L"\u0436", L"\u0448", Alphabet::Cyrillic},
	{L"a", L"e", Alphabet::Latin}, {L"e", L"i", Alphabet::Latin},
	{L"i", L"o", Alphabet::Latin}, {L"s", L"z", Alphabet::Latin}
};

// A bounded list for visible text. The interactive spelling commands still use
// Hunspell_suggest for their full dictionary and morphology-based result.
inline std::vector<std::wstring> BackgroundCandidates(std::wstring_view word, bool ocr, Alphabet alphabet)
{
	if (!SafeOffsets(word) || word.size() < 3) return {};
	auto candidates = ocr ? OcrCandidates(word, alphabet) : std::vector<std::wstring>{};
	constexpr size_t CandidateLimit = 96;
	const auto add = [&](std::wstring candidate) {
		if (candidates.size() < CandidateLimit &&
			std::find(candidates.begin(), candidates.end(), candidate) == candidates.end())
			candidates.push_back(std::move(candidate));
	};
	for (size_t i = 0; i < word.size(); ++i)
	{
		std::wstring candidate(word);
		candidate.erase(i, 1);
		add(std::move(candidate));
		if (i + 1 < word.size() && word[i] != word[i + 1])
		{
			candidate.assign(word);
			std::swap(candidate[i], candidate[i + 1]);
			add(std::move(candidate));
		}
	}
	for (size_t i = 0; i < word.size() && candidates.size() < CandidateLimit; ++i)
		for (const auto& rule : SpellingRules)
		{
			if (rule.alphabet != alphabet) continue;
			const wchar_t lower = Lower(word[i]);
			if (lower != rule.first[0] && lower != rule.second[0]) continue;
			const wchar_t substitute = lower == rule.first[0] ? rule.second[0] : rule.first[0];
			std::wstring candidate(word);
			candidate[i] = lower == word[i] ? substitute : substitute - 32;
			add(std::move(candidate));
		}
	return candidates;
}

inline int Substitution(wchar_t from, wchar_t to)
{
	const wchar_t a = Lower(from), b = Lower(to);
	if (a == b) return 1;
	for (const auto& rule : SpellingRules)
		if ((a == rule.first[0] && b == rule.second[0]) || (a == rule.second[0] && b == rule.first[0]))
			return 8;
	return 10;
}

// Bounded optimal-string-alignment distance. Equal-cost paths may contribute a
// diagnosis only when they identify the same source letters.
inline Alignment Align(std::wstring_view source, std::wstring_view target, bool ocr, Alphabet alphabet)
{
	if (!SafeOffsets(source) || !SafeOffsets(target)) return {};
	std::array<std::array<Alignment, WordLimit + 1>, WordLimit + 1> table;
	table[0][0].cost = 0;
	for (size_t i = 0; i <= source.size(); ++i)
		for (size_t j = 0; j <= target.size(); ++j)
		{
			const Alignment previous = table[i][j];
			const auto offer = [&](size_t take, size_t give, int cost, uint32_t letters, bool uncertain = false) {
				auto& next = table[i + take][j + give];
				const Alignment candidate{previous.cost + cost, previous.letters | letters,
					previous.uncertain || uncertain};
				if (candidate.cost < next.cost) next = candidate;
				else if (candidate.cost == next.cost)
					next.uncertain = next.uncertain || candidate.uncertain || candidate.letters != next.letters;
			};
			const uint32_t letter = i < source.size() ? uint32_t{1} << i : 0U;
			if (letter)
			{
				const bool doubled = (i && source[i] == source[i - 1]) ||
					(i + 1 < source.size() && source[i] == source[i + 1]);
				offer(1, 0, doubled ? 8 : 10, letter);
			}
			if (j < target.size()) offer(0, 1, 10, 0, true);
			if (letter && j < target.size())
				offer(1, 1, source[i] == target[j] ? 0 : Substitution(source[i], target[j]),
					source[i] == target[j] ? 0 : letter);
			if (i + 1 < source.size() && j + 1 < target.size() && source[i] != source[i + 1] &&
				source[i] == target[j + 1] && source[i + 1] == target[j])
				offer(2, 2, 7, letter | (letter << 1));
			if (ocr)
				for (const auto& rule : OcrRules)
				{
					if (rule.alphabet != alphabet) continue;
					const auto match = [&](std::wstring_view from, std::wstring_view to) {
						if (Matches(source.substr(i), from) && Matches(target.substr(j), to))
							offer(from.size(), to.size(), 4, from.size() == 1 ? letter : letter | (letter << 1));
					};
					match(rule.first, rule.second);
					match(rule.second, rule.first);
				}
		}
	return table[source.size()][target.size()];
}

struct Ranked
{
	size_t index;
	Alignment alignment;
	int score;
};

inline std::vector<Ranked> Rank(std::wstring_view word, const std::vector<std::wstring_view>& candidates,
	bool ocr, Alphabet alphabet)
{
	std::vector<Ranked> ranked;
	ranked.reserve(candidates.size());
	for (size_t i = 0; i < candidates.size(); ++i)
	{
		const Alignment alignment = Align(word, candidates[i], ocr, alphabet);
		ranked.push_back({i, alignment, alignment.cost + static_cast<int>((std::min)(i, size_t{12}))});
	}
	std::stable_sort(ranked.begin(), ranked.end(), [](const Ranked& a, const Ranked& b) {
		return a.score < b.score;
	});
	return ranked;
}

inline uint32_t ConfidentLetters(const std::vector<Ranked>& ranked)
{
	if (ranked.empty()) return 0;
	const Alignment& best = ranked.front().alignment;
	if (best.cost > 18 || best.uncertain || !best.letters) return 0;
	for (const auto& alternative : ranked)
	{
		if (alternative.alignment.cost <= best.cost + 2 &&
			(alternative.alignment.uncertain || alternative.alignment.letters != best.letters))
			return 0;
	}
	return best.letters;
}
}
