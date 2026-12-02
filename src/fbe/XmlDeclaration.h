#pragma once

#include <cwctype>
#include <string>
#include <string_view>

struct FbeXmlDeclarationRange
{
	size_t start = std::wstring::npos;
	size_t end = std::wstring::npos;
};

inline bool FbeXmlDeclarationNameEquals(std::wstring_view name, const wchar_t* expected)
{
	const size_t expectedLength = std::char_traits<wchar_t>::length(expected);
	if(name.length() != expectedLength) return false;
	for(size_t index = 0; index < expectedLength; ++index)
		if(towlower(name[index]) != expected[index]) return false;
	return true;
}

// XML declaration is permitted only before all document content.  A UTF-16
// BOM is represented by U+FEFF after the Source editor has decoded its UTF-8
// buffer, so retain it while looking for the declaration.
inline bool FbeFindLeadingXmlDeclaration(std::wstring_view xml, FbeXmlDeclarationRange& result)
{
	result = FbeXmlDeclarationRange();
	size_t start = !xml.empty() && xml[0] == L'\xFEFF' ? 1 : 0;
	if(start + 5 >= xml.length() || xml[start] != L'<' || xml[start + 1] != L'?' ||
		towlower(xml[start + 2]) != L'x' || towlower(xml[start + 3]) != L'm' || towlower(xml[start + 4]) != L'l' ||
		!iswspace(xml[start + 5])) return false;
	const size_t end = xml.find(L"?>", start + 5);
	if(end == std::wstring::npos) return false;
	result.start = start;
	result.end = end;
	return true;
}

inline bool FbeFindXmlDeclarationAttribute(std::wstring_view xml, const FbeXmlDeclarationRange& declaration,
	const wchar_t* expectedName, size_t& valueStart, size_t& valueLength, size_t* attributeStart = NULL)
{
	valueStart = std::wstring::npos;
	valueLength = 0;
	if(attributeStart) *attributeStart = std::wstring::npos;
	size_t position = declaration.start + 5;
	while(position < declaration.end)
	{
		while(position < declaration.end && iswspace(xml[position])) ++position;
		if(position == declaration.end) break;
		const size_t nameStart = position;
		while(position < declaration.end && (iswalnum(xml[position]) || xml[position] == L'_' || xml[position] == L'-')) ++position;
		if(nameStart == position) return false;
		const std::wstring_view name = xml.substr(nameStart, position - nameStart);
		while(position < declaration.end && iswspace(xml[position])) ++position;
		if(position >= declaration.end || xml[position++] != L'=') return false;
		while(position < declaration.end && iswspace(xml[position])) ++position;
		if(position >= declaration.end || (xml[position] != L'\'' && xml[position] != L'"')) return false;
		const wchar_t quote = xml[position++];
		const size_t attributeValueStart = position;
		while(position < declaration.end && xml[position] != quote) ++position;
		if(position == declaration.end) return false;
		const size_t attributeValueLength = position - attributeValueStart;
		++position;
		if(FbeXmlDeclarationNameEquals(name, expectedName))
		{
			valueStart = attributeValueStart;
			valueLength = attributeValueLength;
			if(attributeStart) *attributeStart = nameStart;
			return true;
		}
	}
	return false;
}

inline std::wstring FbeXmlDeclarationAttribute(std::wstring_view xml, const wchar_t* name)
{
	FbeXmlDeclarationRange declaration;
	size_t valueStart = std::wstring::npos;
	size_t valueLength = 0;
	if(!FbeFindLeadingXmlDeclaration(xml, declaration) ||
		!FbeFindXmlDeclarationAttribute(xml, declaration, name, valueStart, valueLength) || valueLength == 0)
		return std::wstring();
	return std::wstring(xml.substr(valueStart, valueLength));
}

inline std::wstring FbeExtractXmlDeclarationEncoding(std::wstring_view xml)
{
	return FbeXmlDeclarationAttribute(xml, L"encoding");
}

struct FbeXmlDeclarationEncodingEdit
{
	size_t offset = 0;
	size_t length = 0;
	std::wstring replacement;
};

inline FbeXmlDeclarationEncodingEdit FbeXmlDeclarationEncodingChange(
	std::wstring_view xml, const std::wstring& encoding)
{
	if(encoding.empty()) return {};
	FbeXmlDeclarationRange declaration;
	if(FbeFindLeadingXmlDeclaration(xml, declaration))
	{
		size_t valueStart = std::wstring::npos;
		size_t valueLength = 0;
		if(FbeFindXmlDeclarationAttribute(xml, declaration, L"encoding", valueStart, valueLength))
			return {valueStart, valueLength, encoding};
		size_t standaloneStart = std::wstring::npos;
		if(FbeFindXmlDeclarationAttribute(xml, declaration, L"standalone", valueStart, valueLength, &standaloneStart))
			return {standaloneStart, 0, L"encoding=\"" + encoding + L"\" "};
		return {declaration.end, 0, L" encoding=\"" + encoding + L"\""};
	}

	const size_t insertionPoint = !xml.empty() && xml[0] == L'\xFEFF' ? 1 : 0;
	return {insertionPoint, 0, L"<?xml version=\"1.0\" encoding=\"" + encoding + L"\"?>\r\n"};
}

inline std::wstring FbeSetXmlDeclarationEncoding(std::wstring_view xml, const std::wstring& encoding)
{
	const auto edit = FbeXmlDeclarationEncodingChange(xml, encoding);
	std::wstring result;
	result.reserve(xml.size() - edit.length + edit.replacement.size());
	result.append(xml.substr(0, edit.offset));
	result.append(edit.replacement);
	result.append(xml.substr(edit.offset + edit.length));
	return result;
}
