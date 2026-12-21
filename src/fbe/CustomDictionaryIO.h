#pragma once

#include <atlstr.h>
#include <atlcoll.h>
#include <atlpath.h>
#include <fstream>
#include <string>
#include "SpellText.h"

inline bool FbeCustomDictionaryContains(const CSimpleArray<CString>& words, const CString& word)
{
	const CString key = FbeRemoveSoftHyphens(word);
	if (key.IsEmpty()) return false;
	if (words.Find(key) >= 0) return true;
	for (int i = 0; i < words.GetSize(); ++i)
		if (words[i].Find(L'\u00AD') >= 0 && FbeRemoveSoftHyphens(words[i]) == key) return true;
	return false;
}

inline bool FbeLoadCustomDictionary(const CString& path, UINT codePage, CSimpleArray<CString>& words)
{
	words.RemoveAll();
	std::string buffer;
	const DWORD attributes = ::GetFileAttributesW(path);
	if (attributes == INVALID_FILE_ATTRIBUTES) {
		const DWORD error = ::GetLastError();
		return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
	}
	if (attributes & FILE_ATTRIBUTE_DIRECTORY) return false;
	try
	{
		std::ifstream input;
		input.open(path);
		if (!input.is_open())
			return false;
		while (std::getline(input, buffer))
		{
			CString word = FbeRemoveSoftHyphens(FbeDecodeDictionaryWord(buffer.c_str(), codePage));
			if (!word.IsEmpty() && !words.Add(word)) return false;
		}
		return input.eof() && !input.bad();
	}
	catch (...) { return false; }
}

inline bool FbeSaveCustomDictionary(const CString& path, UINT codePage, const CSimpleArray<CString>& words, bool loadedSuccessfully)
{
	if (!loadedSuccessfully) return false;
	const CString temporaryPath = path + L".tmp";
	try
	{
		::DeleteFile(temporaryPath);
		std::ofstream output;
		output.open(temporaryPath, std::ios_base::out | std::ios_base::trunc);
		if (!output.is_open())
			return false;
		for (int i = 0; i < words.GetSize(); ++i)
		{
			const CString word = FbeRemoveSoftHyphens(words[i]);
			if (word.IsEmpty()) continue;
			output << FbeEncodeDictionaryWord(word, codePage) << '\n';
		}
		output.flush();
		const bool written = output.good();
		output.close();
		if(!written || !output.good()) { ::DeleteFile(temporaryPath); return false; }
		const bool replacingExisting = ::GetFileAttributes(path) != INVALID_FILE_ATTRIBUTES;
		const BOOL moved = replacingExisting
			? ::ReplaceFile(path, temporaryPath, NULL, REPLACEFILE_IGNORE_MERGE_ERRORS, NULL, NULL)
			: ::MoveFileEx(temporaryPath, path, MOVEFILE_WRITE_THROUGH);
		if(!moved) { ::DeleteFile(temporaryPath); return false; }
		return true;
	}
	catch (...) { ::DeleteFile(temporaryPath); return false; }
}
