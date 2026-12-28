#include "../stdafx.h"
#include "../../common/diagnostics/TraceZone.h"
#include "SourceDocumentTransfer.h"
#include "SourceViewDiagnostics.h"
#include "Scintilla.h"
#include "../apputils.h"
#include "../FBDoc.h"
#include "../StartupTrace.h"
#include "../XmlDeclaration.h"
#include <algorithm>
#include <memory>
#include <mlang.h>
#include "BodySourceSelectionTransfer.h"
#include "../binary/BinaryMemoryAttribution.h"

SourceTransitionResult SourceDocumentTransfer::ReadSourceText(CWindow& source, SourceDocumentText& result,
	SourceTextFormat format, const CString* knownText)
{
	FBE_TRACE_ZONE("Source.ReadText");
	result = SourceDocumentText();
	const sptr_t length = source.SendMessage(SCI_GETLENGTH);
	if(length < 0 || length > INT_MAX - 1) return SourceTransitionResult::Failed;
	const sptr_t start = source.SendMessage(SCI_GETSELECTIONSTART);
	const sptr_t end = source.SendMessage(SCI_GETSELECTIONEND);
	if(start < 0 || end < 0 || start > length || end > length) return SourceTransitionResult::Failed;
	const char* utf8 = nullptr;
	if (format == SourceTextFormat::TextWithUtf8)
	{
		result.utf8.resize(static_cast<size_t>(length) + 1);
		source.SendMessage(SCI_GETTEXT, length + 1, reinterpret_cast<LPARAM>(result.utf8.data()));
		utf8 = result.utf8.data();
	}
	else
	{
		// Borrow only for the synchronous conversions below. Further calls to
		// Scintilla can invalidate the pointer by moving its gap buffer.
		utf8 = reinterpret_cast<const char*>(source.SendMessage(SCI_GETCHARACTERPOINTER));
	}
	if (length && !utf8) return SourceTransitionResult::Failed;
	if (knownText && format == SourceTextFormat::Text)
	{
		// The session tracks all Scintilla text mutations. Its unchanged UTF-16
		// serialization can share CString storage with this synchronous transfer.
		result.text = *knownText;
	}
	else
	{
		const int characters = length ? ::MultiByteToWideChar(CP_UTF8, 0, utf8, static_cast<int>(length), NULL, 0) : 0;
		if(length != 0 && characters == 0) return SourceTransitionResult::InvalidSource;
		const bool xmlInput = format == SourceTextFormat::XmlInput;
		if (xmlInput)
		{
			result.xmlInput.Attach(::SysAllocStringLen(nullptr, characters));
			if (!result.xmlInput.m_str) return SourceTransitionResult::Failed;
		}
		LPWSTR destination = xmlInput ? result.xmlInput.m_str : result.text.GetBuffer(characters);
		if(characters != 0) ::MultiByteToWideChar(CP_UTF8, 0, utf8, static_cast<int>(length), destination, characters);
		if (!xmlInput) result.text.ReleaseBuffer(characters);
	}
	result.caret = start == end;
	result.selectionStartByte = static_cast<int>(start);
	result.selectionEndByte = static_cast<int>(end);
	result.selectionStart = start ? ::MultiByteToWideChar(CP_UTF8, 0, utf8, static_cast<int>(start), NULL, 0) : 0;
	result.selectionEnd = result.caret ? result.selectionStart : ::MultiByteToWideChar(CP_UTF8, 0, utf8, static_cast<int>(end), NULL, 0);
	return SourceTransitionResult::Success;
}

SourceTransitionResult SourceDocumentTransfer::PrepareSerializedSource(FB::Doc& document,
	MSXML2::IXMLDOMDocumentPtr& cachedXml, const CString& encoding,
	SourceSerializedTextCache& serializedCache, CString& sourceText, const FB::SourceCanonicalProof* sourceProof)
{
	FBE_TRACE_ZONE("Source.PrepareSerializedText");
	if(document.DocRelChanged() || !(bool)cachedXml)
	{
		// FB2 serialization already writes local anchor URLs as fragments. Avoid
		// rewriting live href attributes just to display Source: that extra edit
		// becomes an Undo step in front of the user's preceding text operation.
		MSXML2::IXMLDOMDocument2Ptr candidate = document.CreateDOM(encoding, true, false, sourceProof);
		if(!(bool)candidate) return SourceTransitionResult::Failed;
		cachedXml = candidate;
		FBE_C41_POINT("source_cached_dom_created", 0);
	}

	const int documentType = static_cast<int>(document.GetDocumentFileType());
	if (serializedCache.xml != cachedXml || serializedCache.encoding != encoding ||
		serializedCache.documentType != documentType)
	{
		StartupTrace::CountSourceSerialization();
		CString preparedText;
		{
			_bstr_t serialized(cachedXml->xml);
			FBE_C41_POINT("source_serialization_bstr_live", static_cast<unsigned long long>(serialized.length()) * sizeof(wchar_t));
			const std::wstring_view rawXml(
				serialized.length() ? static_cast<const wchar_t*>(serialized) : L"", serialized.length());
			const auto edit = FbeXmlDeclarationEncodingChange(rawXml,
				std::wstring(static_cast<const wchar_t*>(encoding)));
			const size_t finalLength = rawXml.size() - edit.length + edit.replacement.size();
			if (finalLength >= INT_MAX) return SourceTransitionResult::Failed;
			if (rawXml.substr(edit.offset, edit.length) == std::wstring_view(edit.replacement))
				preparedText.SetString(rawXml.data(), static_cast<int>(rawXml.size()));
			else
			{
				wchar_t* output = preparedText.GetBufferSetLength(static_cast<int>(finalLength));
				std::copy_n(rawXml.data(), edit.offset, output);
				std::copy(edit.replacement.begin(), edit.replacement.end(), output + edit.offset);
				const size_t suffix = edit.offset + edit.length;
				std::copy_n(rawXml.data() + suffix, rawXml.size() - suffix,
					output + edit.offset + edit.replacement.size());
				preparedText.ReleaseBufferSetLength(static_cast<int>(finalLength));
			}
		}
		serializedCache.text = preparedText;
		serializedCache.xml = cachedXml;
		serializedCache.encoding = encoding;
		serializedCache.documentType = documentType;
	}
	FBE_C41_POINT("source_serialization_bstr_released", 0);
	sourceText = serializedCache.text;
	return SourceTransitionResult::Success;
}

SourceDocumentApplyResult SourceDocumentTransfer::ApplySourceDocument(FB::Doc& document,
	SourceDocumentText& source, bool sourceChanged, bool releaseXmlInput,
	MSXML2::IXMLDOMDocumentPtr& cachedXml, const CString& interfaceLanguage)
{
	FBE_TRACE_ZONE("Source.ApplyDocument");
	SourceDocumentApplyResult result;
	if(!sourceChanged && cachedXml)
	{
		result.result = SourceTransitionResult::Success;
		return result;
	}

	const BSTR sourceText = source.xmlInput.m_str;
	if(!sourceText) return result;
	FbeSourceDiagnostics::TraceLargeTextMemory(L"SM100");
	MSXML2::IXMLDOMDocument2Ptr candidate;
	const HRESULT validation = document.TextToXML(sourceText, std::addressof(candidate));
	if (FAILED(validation)) return result;
	if (validation == S_FALSE)
	{
		// FBD's structural check is authoritative.  Do not pass a rejected FBD
		// through the generic script parser.
		if(document.GetDocumentFileType() == FictionBookFileType::Fbd)
		{
			result.result = SourceTransitionResult::InvalidSource;
			return result;
		}
		CComDispatchDriver body(document.m_body.Script());
		VARIANT input{};
		CComVariant parsed;
		// The synchronous call borrows the buffer owned by the transfer.
		input.vt = VT_BSTR;
		input.bstrVal = sourceText;
		CheckError(body.Invoke1(L"XmlFromText", &input, &parsed));
		if(parsed.vt != VT_DISPATCH)
		{
			return result;
		}
		candidate = parsed.pdispVal;
		if(!(bool)candidate)
		{
			MSXML2::IXMLDOMParseErrorPtr error = parsed.pdispVal;
			if((bool)error)
			{
				result.errorMessage = static_cast<const wchar_t*>(bstr_t(error->reason));
				result.errorLine = error->line;
				result.errorColumn = error->linepos;
			}
			result.result = SourceTransitionResult::InvalidSource;
			return result;
		}
	}
	FbeSourceDiagnostics::TraceLargeTextMemory(L"SM101");

	if (!sourceChanged)
	{
		// A failed application can leave the XML cache empty. If the user undoes
		// the edit, restore the mapping snapshot without replacing the live HTML.
		cachedXml = candidate;
		result.result = SourceTransitionResult::Success;
		return result;
	}

	const CString encoding(FbeExtractXmlDeclarationEncoding(source.TextView()).c_str());
	if (releaseXmlInput) {
		// The caller already has both selection endpoints. The candidate DOM
		// owns its input by this point, so HTML construction needs no BSTR.
		source.xmlInput.Empty();
		FbeSourceDiagnostics::TraceLargeTextMemory(L"SM103");
	}
	// Publish the candidate cache only after applying it to the visual editor.
	CComDispatchDriver script(document.m_body.Script());
	CComVariant args[2];
	args[1] = candidate.GetInterfacePtr();
	args[0] = interfaceLanguage;
	CComVariant applied;
	CheckError(script.InvokeN(L"apiApplySourceBody", args, 2, &applied));
	FbeSourceDiagnostics::TraceLargeTextMemory(L"SM102");
	if (applied.vt != VT_BOOL || applied.boolVal != VARIANT_TRUE)
		return result;
	if (!document.m_body.Init(true, document.GetDocumentFileType() == FictionBookFileType::Fb2))
		return result;
	if (!encoding.IsEmpty()) {
		document.SetScriptSaveEncoding(encoding);
		document.m_encoding = encoding;
	}
	cachedXml = candidate;
	FBE_C41_POINT("source_cached_dom_created", 0);
	result.result = SourceTransitionResult::Success;
	result.documentChanged = true;
	return result;
}

bool SourceDocumentTransfer::IsSupportedXmlEncoding(const CString& encoding)
{
	// XML EncName is ASCII, independent of the current Windows locale.
	for (int i = 0; i < encoding.GetLength(); ++i) {
		const wchar_t c = encoding[i];
		const bool letter = (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z');
		if (!letter && (i == 0 || !((c >= L'0' && c <= L'9') || c == L'.' || c == L'_' || c == L'-'))) return false;
	}
	if (encoding.IsEmpty()) return false;
	CComPtr<IMultiLanguage2> languages;
	if (FAILED(languages.CoCreateInstance(CLSID_CMultiLanguage))) return false;
	MIMECSETINFO charset = {};
	return SUCCEEDED(languages->GetCharsetInfo(CComBSTR(encoding), &charset)) &&
		// UTF-16 is handled by MSXML, rather than the Win32 byte-codepage API.
		(charset.uiInternetEncoding == 1200 || charset.uiInternetEncoding == 1201 ||
		 ::IsValidCodePage(charset.uiInternetEncoding));
}

CString SourceDocumentTransfer::ExtractXmlDeclarationEncoding(const CString& xmlText)
{
	return CString(FbeExtractXmlDeclarationEncoding(
		std::wstring_view(static_cast<const wchar_t*>(xmlText), xmlText.GetLength())).c_str());
}

int SourceDocumentTransfer::SkipXmlMarkupForward(const CString& sourceXml, int position)
{
	while(position < sourceXml.GetLength())
	{
		const int tagBegin = sourceXml.Left(position).ReverseFind(L'<');
		const int tagEnd = tagBegin >= 0 ? sourceXml.Find(L'>', tagBegin + 1) : -1;
		if(tagBegin >= 0 && tagEnd >= position) position = tagEnd + 1;
		else break;
	}
	return position;
}

int SourceDocumentTransfer::SkipXmlMarkupBackward(const CString& sourceXml, int position)
{
	while(position > 0)
	{
		const int tagBegin = sourceXml.Left(position).ReverseFind(L'<');
		const int tagEnd = tagBegin >= 0 ? sourceXml.Find(L'>', tagBegin + 1) : -1;
		if(tagBegin >= 0 && tagEnd >= position) position = tagBegin;
		else break;
	}
	return position;
}

int SourceDocumentTransfer::FindXmlBodyIndexAtPosition(const CString& sourceXml, int position)
{
	int currentBody = -1;
	int bodyCount = 0;
	for(int tagStart = sourceXml.Find(L'<'); tagStart >= 0 && tagStart <= position;)
	{
		const int tagEnd = sourceXml.Find(L'>', tagStart + 1);
		if(tagEnd < 0) break;
		CString tag = sourceXml.Mid(tagStart + 1, tagEnd - tagStart - 1); tag.TrimLeft();
		const bool closing = !tag.IsEmpty() && tag[0] == L'/'; if(closing) tag.Delete(0);
		const int nameEnd = tag.FindOneOf(L" \t\r\n/"); CString name = nameEnd >= 0 ? tag.Left(nameEnd) : tag;
		const int separator = name.ReverseFind(L':'); if(separator >= 0) name = name.Mid(separator + 1);
		if(name.CompareNoCase(L"body") == 0) { if(closing) currentBody = -1; else currentBody = bodyCount++; }
		if(tagEnd >= position) break;
		tagStart = sourceXml.Find(L'<', tagEnd + 1);
	}
	return currentBody;
}

bool SourceDocumentTransfer::FindXmlBodyRangeByIndex(const CString& sourceXml, int targetIndex, TextRange& result)
{
	result = TextRange(); if(targetIndex < 0) return false;
	int bodyIndex = 0;
	for(int tagStart = sourceXml.Find(L'<'); tagStart >= 0;)
	{
		const int tagEnd = sourceXml.Find(L'>', tagStart + 1); if(tagEnd < 0) break;
		CString tag = sourceXml.Mid(tagStart + 1, tagEnd - tagStart - 1); tag.TrimLeft();
		const bool closing = !tag.IsEmpty() && tag[0] == L'/'; if(closing) tag.Delete(0);
		const int nameEnd = tag.FindOneOf(L" \t\r\n/"); CString name = nameEnd >= 0 ? tag.Left(nameEnd) : tag;
		const int separator = name.ReverseFind(L':'); if(separator >= 0) name = name.Mid(separator + 1);
		if(name.CompareNoCase(L"body") == 0) { if(!closing && bodyIndex++ == targetIndex) result.start = tagStart; else if(closing && result.start >= 0) { result.end = tagEnd + 1; return true; } }
		tagStart = sourceXml.Find(L'<', tagEnd + 1);
	}
	return false;
}

CString SourceDocumentTransfer::ExtractVisibleXmlText(const CString& sourceFragment)
{
	CString text;
	for(int position = 0; position < sourceFragment.GetLength();)
	{
		if(sourceFragment[position] == L'<')
		{
			const int tagEnd = sourceFragment.Find(L'>', position + 1); if(tagEnd < 0) break;
			CString tagName = sourceFragment.Mid(position + 1, tagEnd - position - 1); tagName.TrimLeft(); if(!tagName.IsEmpty() && tagName[0] == L'/') tagName.Delete(0);
			const int tagNameEnd = tagName.FindOneOf(L" \t\r\n/"); if(tagNameEnd >= 0) tagName = tagName.Left(tagNameEnd);
			if(tagName.CompareNoCase(L"p") == 0 || tagName.CompareNoCase(L"empty-line") == 0 || tagName.CompareNoCase(L"title") == 0) { while(!text.IsEmpty() && text[text.GetLength() - 1] == L' ') text.Delete(text.GetLength() - 1); if(!text.IsEmpty() && text.Right(2) != L"\r\n") text += L"\r\n"; }
			position = tagEnd + 1; continue;
		}
		if(sourceFragment[position] == L'&')
		{
			const int entityEnd = sourceFragment.Find(L';', position + 1);
			if(entityEnd >= 0) { const CString entity = sourceFragment.Mid(position, entityEnd - position + 1); std::wstring decoded; if(FBEBodySourceTransfer::DecodeXmlCharacterReference(std::wstring(static_cast<const wchar_t*>(entity)), decoded)) text += decoded.c_str(); else text += entity; position = entityEnd + 1; continue; }
		}
		const wchar_t character = sourceFragment[position++];
		if(iswspace(character) || character == L'\xA0') { if(!text.IsEmpty() && text.Right(2) != L"\r\n" && text[text.GetLength() - 1] != L' ') text += L' '; }
		else text += character;
	}
	return text;
}

bool SourceDocumentTransfer::FindVisibleXmlTextRange(const CString& sourceXml, const CString& visibleText, int scopeStart, int scopeEnd, int expectedStart, TextRange& result)
{
	FBEBodySourceTransfer::XmlTextRange range = { -1, -1 };
	if(!FBEBodySourceTransfer::FindVisibleXmlTextRange(std::wstring(static_cast<const wchar_t*>(sourceXml)), std::wstring(static_cast<const wchar_t*>(visibleText)), scopeStart, scopeEnd, expectedStart, range)) return false;
	result.start = range.start; result.end = range.end; return true;
}

bool SourceDocumentTransfer::FindEnclosingXmlElementRange(const CString& sourceXml, int position, const wchar_t* elementName, TextRange& result)
{
	FBEBodySourceTransfer::XmlTextRange range = { -1, -1 };
	if(!FBEBodySourceTransfer::FindEnclosingXmlElementRange(std::wstring(static_cast<const wchar_t*>(sourceXml)), position, elementName, range)) return false;
	result.start = range.start; result.end = range.end; return true;
}

MSHTML::IHTMLTxtRangePtr SourceDocumentTransfer::FindBodyTextRange(MSHTML::IHTMLBodyElementPtr htmlBody, MSHTML::IHTMLElementPtr htmlScope, MSHTML::IHTMLElementPtr expectedStartElement, const CString& visibleText)
{
	if(!htmlBody || !htmlScope || visibleText.IsEmpty()) return MSHTML::IHTMLTxtRangePtr();
	MSHTML::IHTMLTxtRangePtr wholeRange = htmlBody->createTextRange();
	if(wholeRange) wholeRange->moveToElementText(expectedStartElement ? expectedStartElement : htmlScope);
	if(wholeRange && wholeRange->findText(static_cast<const wchar_t*>(visibleText), 1073741824, 0) == VARIANT_TRUE) return wholeRange;
	CString startAnchor = visibleText, endAnchor = visibleText; startAnchor.TrimLeft(); endAnchor.TrimRight();
	const int firstLineEnd = startAnchor.Find(L"\r\n"); if(firstLineEnd >= 0) startAnchor = startAnchor.Left(firstLineEnd);
	const int lastLineBegin = endAnchor.ReverseFind(L'\n'); if(lastLineBegin >= 0) endAnchor = endAnchor.Mid(lastLineBegin + 1);
	startAnchor.Trim(); endAnchor.Trim(); if(startAnchor.IsEmpty() || endAnchor.IsEmpty()) return MSHTML::IHTMLTxtRangePtr();
	const int anchorLength = 96; if(startAnchor.GetLength() > anchorLength) startAnchor = startAnchor.Left(anchorLength); if(endAnchor.GetLength() > anchorLength) endAnchor = endAnchor.Right(anchorLength);
	MSHTML::IHTMLTxtRangePtr startRange = htmlBody->createTextRange(); if(startRange) startRange->moveToElementText(expectedStartElement ? expectedStartElement : htmlScope);
	if(!startRange || startRange->findText(static_cast<const wchar_t*>(startAnchor), 1073741824, 0) != VARIANT_TRUE) return MSHTML::IHTMLTxtRangePtr();
	MSHTML::IHTMLTxtRangePtr endRange = startRange->duplicate(); if(!endRange) return MSHTML::IHTMLTxtRangePtr(); endRange->collapse(VARIANT_FALSE);
	if(endRange->findText(static_cast<const wchar_t*>(endAnchor), 1073741824, 0) != VARIANT_TRUE) return MSHTML::IHTMLTxtRangePtr();
	startRange->setEndPoint(L"EndToEnd", endRange); return startRange;
}

int SourceDocumentTransfer::FindXmlNodeTextPosition(const CString& sourceXml, MSXML2::IXMLDOMNodePtr xmlNode, int textPosition, int scopeStart, int scopeEnd)
{
	if(!xmlNode) return -1;
	bstr_t nodeTextValue(xmlNode->text);
	return FBEBodySourceTransfer::FindXmlNodeTextPosition(std::wstring(static_cast<const wchar_t*>(sourceXml)), std::wstring(static_cast<const wchar_t*>(nodeTextValue)), textPosition, scopeStart, scopeEnd);
}
