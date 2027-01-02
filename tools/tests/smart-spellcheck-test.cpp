#include "../../src/fbe/SmartSpellcheck.h"
#include <iostream>

namespace
{
using namespace SmartSpellcheck;
constexpr auto Russian = Alphabet::Cyrillic;
constexpr auto English = Alphabet::Latin;

bool SpellAlignmentTests()
{
	const auto substitute = Align(L"\u043f\u0440\u0435\u0432\u0435\u0442", L"\u043f\u0440\u0438\u0432\u0435\u0442", false, Russian);
	const auto transpose = Align(L"\u043a\u043d\u0433\u0438\u0430", L"\u043a\u043d\u0438\u0433\u0430", false, Russian);
	const auto surplus = Align(L"blook", L"book", false, English);
	const auto duplicate = Align(L"boook", L"book", false, English);
	const auto missing = Align(L"bok", L"book", false, English);
	const auto multiple = Align(L"bolx", L"box", false, English);
	return substitute.letters == 4 && !substitute.uncertain &&
		transpose.letters == 12 && !transpose.uncertain &&
		surplus.letters == 2 && !surplus.uncertain &&
		duplicate.uncertain && missing.uncertain && multiple.letters == 4 &&
		Align(L"baxt", L"best", false, English).letters == 6 &&
		Align(L"word\u00ad", L"word", false, English).cost == 1000 &&
		Align(L"wo\u0301rd", L"word", false, English).cost == 1000;
}

bool OCRConfusionTests()
{
	for (const auto& rule : OcrRules)
	{
		const wchar_t filler = rule.alphabet == Russian ? L'\u0430' : L'a';
		std::wstring source(3, filler), target(source);
		source += rule.second;
		target += rule.first;
		const auto enabled = Align(source, target, true, rule.alphabet);
		const auto disabled = Align(source, target, false, rule.alphabet);
		const auto other = Align(source, target, true, rule.alphabet == Russian ? English : Russian);
		const auto suggestions = OcrCandidates(source, rule.alphabet);
		if (enabled.cost != 4 || enabled.uncertain || enabled.cost >= disabled.cost ||
			other.cost != disabled.cost || std::find(suggestions.begin(), suggestions.end(), target) == suggestions.end())
			return false;
	}
	return OcrCandidates(L"123", Russian).size() <= 12 &&
		Align(L"rnodern", L"modern", true, English).letters == 3;
}

bool MixedScriptDetectionTests()
{
	const std::wstring word = L"\u043a\u043d\u0438\u0433a";
	const std::wstring link = L"https://example.org/" + word;
	const std::wstring email = word + L"@example.org";
	const std::wstring technical = word + L"_2";
	return MixedScript(word, word, 0) == 16 &&
		MixedScript(word, L"\u201c\u043a\u043d\u0438\u0433a.\u201d", 1) == 16 &&
		MixedScript(word, link, 20) == 0 &&
		MixedScript(word, email, 0) == 0 &&
		MixedScript(word, technical, 0) == 0 &&
		MixedScript(L"\u043a\u043d\u0438\u0433\u0430", L"\u043a\u043d\u0438\u0433\u0430", 0) == 0 &&
		MixedScript(L"Shakespeare", L"Shakespeare", 0) == 0 &&
		MixedScript(L"Sh\u0430kespeare", L"Sh\u0430kespeare", 0) == 4 &&
		MixedScript(L"AP\u041dX", L"AP\u041dX", 0) == 0;
}

bool SmartSpellcheckTests()
{
	const auto rankings = Rank(L"b0ok", {L"back", L"book", L"book club"}, true, English);
	const auto tied = Rank(L"bokk", {L"book", L"bock"}, false, English);
	const auto equalCost = Rank(L"cat", {L"bat", L"cap"}, false, English);
	const auto background = BackgroundCandidates(L"\u043f\u0440\u0435\u0432\u0435\u0442", false, Russian);
	const auto ocrOff = BackgroundCandidates(L"rnodern", false, English);
	const auto ocrOn = BackgroundCandidates(L"rnodern", true, English);
	const bool boundedCandidates =
		std::find(background.begin(), background.end(), L"\u043f\u0440\u0438\u0432\u0435\u0442") != background.end() &&
		std::find(ocrOff.begin(), ocrOff.end(), L"modern") == ocrOff.end() &&
		std::find(ocrOn.begin(), ocrOn.end(), L"modern") != ocrOn.end();
	return boundedCandidates && rankings.size() == 3 && rankings.front().index == 1 && ConfidentLetters(rankings) == 2 &&
		ConfidentLetters(tied) == 4 && ConfidentLetters(equalCost) == 0 &&
		ConfidentLetters(Rank(L"no match", {}, false, English)) == 0 &&
		ParseStyle(-1) == Style::Classic && ParseStyle(3) == Style::Classic && Options{} == Options{};
}

bool SpellPerformanceRegressionTests()
{
	const std::wstring tooLong(100000, L'x');
	const std::wstring maximum(WordLimit, L'x');
	std::wstring changed(maximum);
	changed.back() = L'y';
	return Align(tooLong, maximum, true, English).cost == 1000 &&
		BackgroundCandidates(tooLong, true, English).empty() && MixedScript(tooLong, tooLong, 0) == 0 &&
		Align(maximum, changed, false, English).letters == (uint32_t{1} << (WordLimit - 1));
}
}

int main()
{
	bool passed = true;
	const struct { const char* name; bool (*run)(); } tests[] = {
		{"SmartSpellcheckTests", SmartSpellcheckTests},
		{"SpellAlignmentTests", SpellAlignmentTests},
		{"OCRConfusionTests", OCRConfusionTests},
		{"MixedScriptDetectionTests", MixedScriptDetectionTests},
		{"SpellPerformanceRegressionTests", SpellPerformanceRegressionTests}
	};
	for (const auto& test : tests)
	{
		const bool result = test.run();
		std::cout << test.name << '\t' << (result ? "PASS" : "FAIL") << '\n';
		passed = passed && result;
	}
	return passed ? 0 : 1;
}
