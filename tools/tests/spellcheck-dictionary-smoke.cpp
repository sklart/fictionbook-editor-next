#include <windows.h>
#include <atlstr.h>
#include <atlcoll.h>
#include <hunspell.h>
#include "SpellText.h"
#include "CustomDictionaryIO.h"
#include "Splitter.h"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

static std::string Encode(const std::wstring& value, UINT cp) {
    const DWORD flags = cp == CP_UTF8 ? WC_ERR_INVALID_CHARS : 0;
    int n = WideCharToMultiByte(cp, flags, value.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string result(n > 0 ? n : 0, '\0');
    if (n > 1) WideCharToMultiByte(cp, flags, value.c_str(), -1, result.data(), n, nullptr, nullptr);
    if (!result.empty()) result.pop_back();
    return result;
}

static bool Spell(Hunhandle* dict, const wchar_t* word, UINT cp, bool expected) {
    const std::string encoded = Encode(word, cp);
    if (encoded.empty() && *word) {
        std::cerr << "cannot encode spelling input\n";
        return false;
    }
    const int result = Hunspell_spell(dict, encoded.c_str());
    const bool actual = result != 0;
    if (actual != expected) std::cerr << "unexpected spelling result: " << Encode(word, CP_UTF8) << "=" << result << "\n";
    return actual == expected;
}

static bool HasSuggestion(Hunhandle* dict, const wchar_t* word, const wchar_t* expected, UINT cp) {
    const std::string encoded = Encode(word, cp);
    char** list = nullptr;
    const int count = Hunspell_suggest(dict, &list, encoded.c_str());
    bool found = false;
    const std::string needle = Encode(expected, cp);
    for (int i = 0; i < count; ++i) if (needle == list[i]) found = true;
    Hunspell_free_list(dict, &list, count);
    return found;
}

static void ReportSpell(Hunhandle* dict, const wchar_t* word, UINT cp, const char* group) {
    const std::string encoded = Encode(word, cp);
    std::cout << group << " " << Encode(word, CP_UTF8) << "=" << Hunspell_spell(dict, encoded.c_str()) << "\n";
}

static bool ProductionTokenizerSmoke() {
    CSplitter splitter(FbeSpellAlphaExceptions());
    for (const wchar_t* expected : { L"don't", L"don’t", L"під'їзд", L"під’їзд", L"підʼїзд" }) {
        CString source(expected);
        CWords words;
        splitter.Split(&source, &words);
        if (words.GetSize() != 1 || words.GetValueAt(0) != expected) {
            std::cerr << "production tokenizer split an apostrophe word\n";
            return false;
        }
    }
    CString source(L"пони\u00ADманию по\u00ADни\u00ADманию");
    CWords words;
    splitter.Split(&source, &words);
    if (words.GetSize() != 2 || words.GetKeyAt(0) != 0 || words.GetKeyAt(1) != 11 ||
        words.GetValueAt(0) != L"пони\u00ADманию" || words.GetValueAt(1) != L"по\u00ADни\u00ADманию") {
        std::cerr << "production tokenizer split a soft-hyphen word\n";
        return false;
    }
    CString maximal(L"A\xffff" L"B");
    CSplitter normal;
    normal.Split(&maximal, &words);
    if (words.GetSize() != 2 || words.GetKeyAt(0) != 0 || words.GetValueAt(0) != L"A" ||
        words.GetKeyAt(1) != 2 || words.GetValueAt(1) != L"B") {
        std::cerr << "production tokenizer failed at maximal UTF-16 delimiter\n";
        return false;
    }
    CString exception(L"\xffff");
    CSplitter withException(exception);
    withException.Split(&maximal, &words);
    if (words.GetSize() != 1 || words.GetKeyAt(0) != 0 || words.GetValueAt(0) != maximal) {
        std::cerr << "production tokenizer failed at maximal UTF-16 exception\n";
        return false;
    }
    normal.Split(&exception, &words);
    if (words.GetSize() != 0) {
        std::cerr << "production tokenizer emitted maximal UTF-16 delimiter\n";
        return false;
    }
    return true;
}

static bool ProductionApostropheRestoreSmoke() {
    return FbeRestoreSourceApostropheStyle(L"don’t", L"don't") == L"don’t" &&
        FbeRestoreSourceApostropheStyle(L"підʼїзд", L"під'їзд") == L"підʼїзд" &&
        FbeRestoreSourceApostropheStyle(L"don't", L"don't") == L"don't";
}

static bool ProductionCustomDictionarySmoke() {
    wchar_t tempDirectory[MAX_PATH];
    wchar_t tempFile[MAX_PATH];
    if (!GetTempPathW(_countof(tempDirectory), tempDirectory) ||
        !GetTempFileNameW(tempDirectory, L"fbe", 0, tempFile)) return false;
    DeleteFileW(tempFile);
    CSimpleArray<CString> original;
    const CString word(L"фбеспеллеруникальный");
    original.Add(word);
    FbeSaveCustomDictionary(tempFile, CP_UTF8, original, true);
    original.RemoveAll();
    std::ifstream input(tempFile, std::ios::binary);
    const std::vector<char> bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    const CStringA expected = FbeEncodeDictionaryWord(word, CP_UTF8);
    CSimpleArray<CString> restored;
    FbeLoadCustomDictionary(tempFile, CP_UTF8, restored);
    const CStringA utf8 = FbeEncodeDictionaryWord(word, CP_UTF8);
    const CStringA koi8r = FbeEncodeDictionaryWord(word, 20866);
    const std::vector<char> wordBytes(expected.GetString(), expected.GetString() + expected.GetLength());
    const bool validEol = (bytes.size() == wordBytes.size() + 1 && bytes.back() == '\n') ||
        (bytes.size() == wordBytes.size() + 2 && bytes[bytes.size() - 2] == '\r' && bytes.back() == '\n');
    const bool ok = bytes.size() >= wordBytes.size() &&
        std::equal(wordBytes.begin(), wordBytes.end(), bytes.begin()) && validEol &&
        utf8 != koi8r && restored.GetSize() == 1 && restored[0] == word &&
        FbeCustomDictionaryContains(restored, word) &&
        !FbeCustomDictionaryContains(restored, L"фбеспеллеруникальная") &&
        !ATLPath::FileExists(CString(tempFile) + L".tmp");
    DeleteFileW(tempFile);
    return ok;
}

static bool SoftHyphenDictionaryEquivalence() {
    CSimpleArray<CString> words;
    words.Add(L"мяг\u00ADкий");
    words.Add(L"мяг’кий");
    words.Add(L"мяг-кий");
    const bool equivalent = FbeCustomDictionaryContains(words, L"мягкий") &&
        FbeCustomDictionaryContains(words, L"\u00ADмя\u00ADгкий\u00AD") &&
        FbeCustomDictionaryContains(words, L"мяг’\u00ADкий") &&
        FbeCustomDictionaryContains(words, L"мяг-\u00ADкий") &&
        !FbeCustomDictionaryContains(words, L"Мягкий") &&
        !FbeCustomDictionaryContains(words, L"мяг'кий") &&
        !FbeCustomDictionaryContains(words, L"\u00AD");
    wchar_t directory[MAX_PATH], path[MAX_PATH];
    if (!GetTempPathW(_countof(directory), directory) || !GetTempFileNameW(directory, L"fbe", 0, path)) return false;
    {
        std::ofstream legacy(path, std::ios::binary | std::ios::trunc);
        legacy << FbeEncodeDictionaryWord(L"мяг\u00ADкий", CP_UTF8) << '\n'
            << FbeEncodeDictionaryWord(L"мяг’кий", CP_UTF8) << '\n'
            << FbeEncodeDictionaryWord(L"\u00AD", CP_UTF8) << '\n';
    }
    CSimpleArray<CString> loaded;
    const bool loadedOk = FbeLoadCustomDictionary(path, CP_UTF8, loaded) && loaded.GetSize() == 2 &&
        loaded[0] == L"мягкий" && loaded[1] == L"мяг’кий";
    DeleteFileW(path);
    return equivalent && loadedOk;
}

static bool LongCustomDictionaryRoundTrip() {
    wchar_t directory[MAX_PATH], path[MAX_PATH];
    if (!GetTempPathW(_countof(directory), directory) || !GetTempFileNameW(directory, L"fbe", 0, path)) return false;
    DeleteFileW(path);
    const CString belowLimit(L'\u044f', 127), atLimit(L'\u044f', 128), longWord(L'\u044f', 150), veryLong(L'a', 4096);
    CSimpleArray<CString> original, loaded, reopened;
    original.Add(L"before"); original.Add(belowLimit); original.Add(atLimit); original.Add(longWord); original.Add(veryLong); original.Add(L"after");
    const bool initialSave = FbeSaveCustomDictionary(path, CP_UTF8, original, true);
    const bool loadedOk = initialSave && FbeLoadCustomDictionary(path, CP_UTF8, loaded);
    const bool complete = loadedOk && loaded.GetSize() == 6 && FbeCustomDictionaryContains(loaded, belowLimit) &&
        FbeCustomDictionaryContains(loaded, atLimit) && FbeCustomDictionaryContains(loaded, longWord) &&
        FbeCustomDictionaryContains(loaded, veryLong) && FbeCustomDictionaryContains(loaded, L"after");
    loaded.Add(L"newword");
    const bool resaved = FbeSaveCustomDictionary(path, CP_UTF8, loaded, loadedOk);
    const bool reopenedOk = resaved && FbeLoadCustomDictionary(path, CP_UTF8, reopened);
    const bool preserved = reopenedOk && reopened.GetSize() == 7 && FbeCustomDictionaryContains(reopened, belowLimit) &&
        FbeCustomDictionaryContains(reopened, atLimit) && FbeCustomDictionaryContains(reopened, longWord) &&
        FbeCustomDictionaryContains(reopened, veryLong) && FbeCustomDictionaryContains(reopened, L"after") &&
        FbeCustomDictionaryContains(reopened, L"newword");
    DeleteFileW(path);
    if (!complete || !preserved) std::cerr << "long custom dictionary lost entries on load or save\n";
    return initialSave && complete && resaved && preserved;
}

static bool LockedCustomDictionaryIsPreserved() {
    wchar_t directory[MAX_PATH], path[MAX_PATH];
    if (!GetTempPathW(_countof(directory), directory) || !GetTempFileNameW(directory, L"fbe", 0, path)) return false;
    DeleteFileW(path);
    CSimpleArray<CString> original, loaded, recovered;
    const bool missingIsEmpty = FbeLoadCustomDictionary(path, CP_UTF8, loaded) && loaded.GetSize() == 0;
    original.Add(L"original-entry");
    const bool created = FbeSaveCustomDictionary(path, CP_UTF8, original, true);
    HANDLE lock = created ? CreateFileW(path, GENERIC_READ, FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr) : INVALID_HANDLE_VALUE;
    if (lock == INVALID_HANDLE_VALUE) { DeleteFileW(path); return false; }
    const bool readWhileLocked = FbeLoadCustomDictionary(path, CP_UTF8, loaded);
    loaded.Add(L"newword");
    const bool wroteWhileUnreadable = FbeSaveCustomDictionary(path, CP_UTF8, loaded, readWhileLocked);
    CloseHandle(lock);
    const bool readAfterUnlock = FbeLoadCustomDictionary(path, CP_UTF8, recovered);
    const bool preserved = readAfterUnlock && recovered.GetSize() == 1 &&
        FbeCustomDictionaryContains(recovered, L"original-entry");
    recovered.Add(L"newword");
    // Let reads and staging succeed, but deny the final replacement of the original.
    HANDLE replaceLock = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (replaceLock == INVALID_HANDLE_VALUE) { DeleteFileW(path); return false; }
    const bool replacedWhileLocked = FbeSaveCustomDictionary(path, CP_UTF8, recovered, readAfterUnlock);
    CloseHandle(replaceLock);
    CSimpleArray<CString> afterRefusal;
    const bool preservedAfterRefusal = FbeLoadCustomDictionary(path, CP_UTF8, afterRefusal) &&
        afterRefusal.GetSize() == 1 && FbeCustomDictionaryContains(afterRefusal, L"original-entry");
    const bool cleanedAfterRefusal = !ATLPath::FileExists(CString(path) + L".tmp");
    const bool savedAfterRetry = FbeSaveCustomDictionary(path, CP_UTF8, recovered, readAfterUnlock);
    CSimpleArray<CString> reopened;
    const bool reopenedOk = savedAfterRetry && FbeLoadCustomDictionary(path, CP_UTF8, reopened) && reopened.GetSize() == 2 &&
        FbeCustomDictionaryContains(reopened, L"original-entry") && FbeCustomDictionaryContains(reopened, L"newword");
    DeleteFileW(path);
    const bool ok = missingIsEmpty && !readWhileLocked && !wroteWhileUnreadable && preserved &&
        !replacedWhileLocked && preservedAfterRefusal && cleanedAfterRefusal && reopenedOk;
    if (ok)
        std::cout << "Custom dictionary replacement refusal, preserved entries, temporary cleanup and retry passed.\n";
    else
        std::cerr << "custom dictionary changed after a lock or failed retry\n";
    return ok;
}

static bool ProductionApostropheSpellFlow(Hunhandle* dict, UINT cp, const std::initializer_list<const wchar_t*> words) {
    for (const wchar_t* source : words) {
        const CString normalized = FbePrepareDictionaryWord(CString(source));
        const CStringA encoded = FbeEncodeDictionaryWord(normalized, cp);
        if (encoded.IsEmpty() || !Hunspell_spell(dict, encoded)) {
            std::cerr << "production apostrophe spell flow failed\n";
            return false;
        }
    }
    return true;
}

static bool ProductionApostropheSuggestionFlow(Hunhandle* dict, UINT cp, const wchar_t* source, const wchar_t* expected, const wchar_t* restoredExpected) {
    const CString prepared = FbePrepareDictionaryWord(CString(source));
    const CStringA encoded = FbeEncodeDictionaryWord(prepared, cp);
    char** list = nullptr;
    const int count = Hunspell_suggest(dict, &list, encoded);
    bool found = false;
    for (int i = 0; i < count; ++i) {
        const CString suggestion = FbeDecodeDictionaryWord(list[i], cp);
        if (suggestion == expected) {
            found = FbeRestoreSourceApostropheStyle(source, suggestion) == restoredExpected;
            break;
        }
    }
    Hunspell_free_list(dict, &list, count);
    if (!found) std::cerr << "production apostrophe suggestion flow failed\n";
    return found;
}

static bool ProductionKoi8rRoundTrip(Hunhandle* dict) {
    bool ok = true;
    for (const wchar_t* expected : { L"собака", L"ёлка", L"ёжик", L"всё" }) {
        CString unicode(expected);
        const CStringA encoded = FbeEncodeDictionaryWord(unicode, 20866);
        const CString roundTrip = FbeDecodeDictionaryWord(encoded, 20866);
        if (roundTrip != unicode || !Hunspell_spell(dict, encoded)) {
            std::cerr << "production KOI8-R round trip failed\n";
            ok = false;
        }
    }
    const CStringA typo = FbeEncodeDictionaryWord(CString(L"собка"), 20866);
    char** list = nullptr;
    const int count = Hunspell_suggest(dict, &list, typo);
    bool found = false;
    for (int i = 0; i < count; ++i) {
        const CString suggestion = FbeDecodeDictionaryWord(list[i], 20866);
        if (suggestion == L"собака") found = true;
        if (suggestion.Find(L"\uFFFD") >= 0) ok = false;
    }
    Hunspell_free_list(dict, &list, count);
    return ok && found;
}

static bool CustomWordRoundTrip(Hunhandle* dict, const std::string& base, UINT cp, const wchar_t* source) {
    const CString word(source);
    const CStringA raw = FbeEncodeDictionaryWord(FbePrepareDictionaryWord(word), cp);
    const CStringA checked = FbeEncodeDictionaryWord(FbePrepareDictionaryWord(word), cp);
    const int before = Hunspell_spell(dict, checked), added = Hunspell_add(dict, raw), after = Hunspell_spell(dict, checked);
    if (before || added != 0 || !after) { std::cerr << "custom add failed: " << Encode(source, CP_UTF8) << " before=" << before << " add=" << added << " after=" << after << "\n"; return false; }
    wchar_t directory[MAX_PATH], path[MAX_PATH];
    if (!GetTempPathW(_countof(directory), directory) || !GetTempFileNameW(directory, L"fbe", 0, path)) return false;
    DeleteFileW(path);
    CSimpleArray<CString> words, restored;
    words.Add(word);
    const bool saved = FbeSaveCustomDictionary(path, CP_UTF8, words, true);
    words.Add(word + L"extra");
    const bool replaced = saved && FbeSaveCustomDictionary(path, CP_UTF8, words, true);
    FbeLoadCustomDictionary(path, CP_UTF8, restored);
    DeleteFileW(path);
    std::unique_ptr<Hunhandle, decltype(&Hunspell_destroy)> restarted(Hunspell_create((base + ".aff").c_str(), (base + ".dic").c_str()), Hunspell_destroy);
    const bool fresh = restarted && !Hunspell_spell(restarted.get(), checked);
    Hunspell_remove(dict, raw);
    // After restart CSpeller checks this persisted list when Hunspell rejects.
    const bool loaded = restored.GetSize() == 2 && FbeCustomDictionaryContains(restored, word) && FbeCustomDictionaryContains(restored, word + L"extra");
    if (!saved || !replaced || !fresh || !loaded) std::cerr << "custom roundtrip failed: " << Encode(source, CP_UTF8) << " saved=" << saved << " replaced=" << replaced << " fresh=" << fresh << " loaded=" << loaded << "\n";
    return saved && replaced && fresh && loaded;
}

static bool IconvAddRemoveSmoke() {
    char directory[MAX_PATH], path[MAX_PATH];
    const DWORD directoryLength = GetTempPathA(_countof(directory), directory);
    if (!directoryLength || directoryLength >= _countof(directory) || !GetTempFileNameA(directory, "fbe", 0, path)) {
        const DWORD error = GetLastError();
        std::cerr << "ICONV fixture creation failed: temp path length=" << directoryLength << " Win32=" << error << "\n";
        return false;
    }
    DeleteFileA(path);
    const std::string aff = std::string(path) + ".aff", dic = std::string(path) + ".dic";
    { std::ofstream file(aff, std::ios::binary); file << "SET UTF-8\nICONV 2\nICONV a b\nICONV b c\nSFX S Y 1\nSFX S 0 s .\n"; }
    { std::ofstream file(dic, std::ios::binary); file << "1\nroot/S\n"; }
    std::unique_ptr<Hunhandle, decltype(&Hunspell_destroy)> dict(Hunspell_create(aff.c_str(), dic.c_str()), Hunspell_destroy);
    bool ok = dict && !Hunspell_spell(dict.get(), "aqq") && Hunspell_add(dict.get(), "aqq") == 0 &&
        Hunspell_spell(dict.get(), "aqq") && !Hunspell_spell(dict.get(), "bqq") &&
        Hunspell_remove(dict.get(), "aqq") == 0 && !Hunspell_spell(dict.get(), "aqq") &&
        Hunspell_add_with_affix(dict.get(), "aqq", "root") == 0 && Hunspell_spell(dict.get(), "aqqs") &&
        Hunspell_remove(dict.get(), "aqq") == 0 && !Hunspell_spell(dict.get(), "aqqs");
    dict.reset(); DeleteFileA(aff.c_str()); DeleteFileA(dic.c_str());
    if (!ok) std::cerr << "ICONV add/remove/add_with_affix must convert exactly once\n";
    return ok;
}

static bool TestDictionary(const std::string& directory, const char* name, const char* encoding, UINT cp) {
    const std::string base = directory + "\\" + name;
    const auto started = std::chrono::steady_clock::now();
    Hunhandle* dict = Hunspell_create((base + ".aff").c_str(), (base + ".dic").c_str());
    if (!dict) return false;
    const auto loaded = std::chrono::steady_clock::now();
    bool ok = std::string(Hunspell_get_dic_encoding(dict)) == encoding;
    if (std::string(name) == "en_US") {
        ok &= Spell(dict, L"computer", cp, true) && Spell(dict, L"literature", cp, true) && Spell(dict, L"dictionary", cp, true) && Spell(dict, L"editor", cp, true);
        ok &= Spell(dict, L"ChatGPT", cp, true) && Spell(dict, L"LLM", cp, true) && Spell(dict, L"codebase", cp, true) && Spell(dict, L"tokenize", cp, true) && Spell(dict, L"tokenization", cp, true) && Spell(dict, L"influencer", cp, true) && Spell(dict, L"doomscrolling", cp, true) && Spell(dict, L"staycation", cp, true) && Spell(dict, L"Kyiv", cp, true);
        ok &= Spell(dict, L"recieve", cp, false) && Spell(dict, L"definately", cp, false) && Spell(dict, L"teh", cp, false);
        ok &= ProductionApostropheSpellFlow(dict, cp, { L"don't", L"don’t", L"donʼt" });
        ok &= ProductionApostropheSuggestionFlow(dict, cp, L"don'tt", L"don't", L"don't");
        ok &= ProductionApostropheSuggestionFlow(dict, cp, L"don’tt", L"don't", L"don’t");
        ok &= ProductionApostropheSuggestionFlow(dict, cp, L"donʼtt", L"don't", L"donʼt");
        const std::string customWord = Encode(L"FbeCustomUnicode", cp);
        ok &= Hunspell_add(dict, customWord.c_str()) == 0 && Spell(dict, L"FbeCustomUnicode", cp, true);
    } else if (std::string(name) == "ru_RU") {
        for (const wchar_t* word : { L"собака", L"корова", L"молоко", L"жираф", L"ёлка", L"ёжик", L"всё", L"литература", L"редактор", L"Собака" }) ok &= Spell(dict, word, cp, true);
        // Fixed OCR regression cases: these must stay rejected by the bundled
        // Goudron dictionary; the corpus guard separately checks suggestions.
        for (const wchar_t* word : { L"сабака", L"карова", L"малако" }) ok &= Spell(dict, word, cp, false);
        // Stable bundled-dictionary regressions; keep these typos rejected.
        for (const wchar_t* word : { L"компьютерр", L"редакторр", L"литератуура", L"молокоо", L"жирафф" }) ok &= Spell(dict, word, cp, false);
        ok &= HasSuggestion(dict, L"собка", L"собака", cp);
        ok &= HasSuggestion(dict, L"корета", L"карета", cp);
        ok &= ProductionKoi8rRoundTrip(dict);
    } else if (std::string(name) == "uk_UA") {
        for (const wchar_t* word : { L"Україна", L"український", L"Київ", L"ґрунт", L"література", L"редактор" }) ok &= Spell(dict, word, cp, true);
        ok &= ProductionApostropheSpellFlow(dict, cp, { L"під'їзд", L"під’їзд", L"підʼїзд" });
        ok &= ProductionApostropheSuggestionFlow(dict, cp, L"підʼїз", L"під'їзд", L"підʼїзд");
        for (const wchar_t* word : { L"украйінський", L"Києв", L"ґрунтт" }) ok &= Spell(dict, word, cp, false);
        // Record the current upstream dict_uk ICONV behavior for Latin-only words.
        // Do not treat it as an FBE-specific contract; upstream issue #306 remains open.
        for (const wchar_t* word : { L"hello", L"foobar", L"Microsoft", L"London", L"ChatGPT", L"qwerty" }) std::cout << "uk_UA ICONV " << Encode(word, CP_UTF8) << "=" << Hunspell_spell(dict, Encode(word, CP_UTF8).c_str()) << "\n";
    } else if (std::string(name) == "de_DE") {
        for (const wchar_t* word : { L"Deutschland", L"Wörterbuch", L"Straße", L"Fußball", L"größer", L"Überraschung", L"Abbiegerspur", L"Abgeltungssteuer", L"Abgasgräting", L"Aasvogel" }) ok &= Spell(dict, word, cp, true);
        for (const wchar_t* word : { L"Deutchland", L"Wörterbuh", L"Fußbaal" }) ok &= Spell(dict, word, cp, false);
        ok &= HasSuggestion(dict, L"Deutchland", L"Deutschland", cp);
    } else {
        ok = false;
    }
    if (std::string(name) == "en_US") {
        for (const wchar_t* word : { L"fbe'uniquelexeme", L"fbe’uniquelexeme", L"fbeʼuniquelexeme" }) {
            ok &= CustomWordRoundTrip(dict, base, cp, word);
        }
    } else if (std::string(name) == "uk_UA") {
        for (const wchar_t* word : { L"фбе'унікальнеслово", L"фбе’унікальнеслово", L"фбеʼунікальнеслово" }) ok &= CustomWordRoundTrip(dict, base, cp, word);
    } else if (std::string(name) == "ru_RU") ok &= CustomWordRoundTrip(dict, base, cp, L"фбетестуникальный");
    else if (std::string(name) == "de_DE") ok &= CustomWordRoundTrip(dict, base, cp, L"FbeÜberunikum");
    const auto completed = std::chrono::steady_clock::now();
    std::cout << name << " loadMs="
              << std::chrono::duration_cast<std::chrono::milliseconds>(loaded - started).count()
              << " checksMs="
              << std::chrono::duration_cast<std::chrono::milliseconds>(completed - loaded).count() << "\n";
    Hunspell_destroy(dict);
    return ok;
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const auto report = [](const char* description, bool passed) {
        if (!passed) std::cerr << description << " failed\n";
        return passed;
    };
    bool ok = report("Production tokenizer", ProductionTokenizerSmoke());
    ok &= report("Apostrophe restoration", ProductionApostropheRestoreSmoke());
    ok &= report("Custom dictionary encoding", ProductionCustomDictionarySmoke());
    ok &= report("Soft hyphen dictionary equivalence", SoftHyphenDictionaryEquivalence());
    ok &= report("Long custom dictionary entries", LongCustomDictionaryRoundTrip());
    ok &= report("Custom dictionary lock recovery", LockedCustomDictionaryIsPreserved());
    ok &= report("Hunspell ICONV add/remove", IconvAddRemoveSmoke());
    ok &= TestDictionary(argv[1], "en_US", "UTF-8", CP_UTF8);
    ok &= TestDictionary(argv[1], "ru_RU", "KOI8-R", 20866);
    ok &= TestDictionary(argv[1], "uk_UA", "UTF-8", CP_UTF8);
    ok &= TestDictionary(argv[1], "de_DE", "ISO8859-1", 28591);
    return ok ? 0 : 1;
}
