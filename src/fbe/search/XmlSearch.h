#pragma once

#include "SearchTypes.h"
#include <atlstr.h>
#include <functional>
#include <string_view>
#include <windows.h>

namespace AU::Search {

struct XmlSearchQuery {
	CString Pattern;
	XmlSearchMode Mode = XmlSearchMode::Text;
	bool MatchCase = false;
	bool WholeWord = false;
	bool Multiline = true;
	bool DotAll = false;
	bool UnicodeProperties = true;

	bool operator==(const XmlSearchQuery& other) const;
};

// Scintilla-facing ranges use UTF-8 bytes throughout.
bool DecodeXmlSearchEscapes(std::wstring_view input, std::wstring& output, std::size_t& errorOffset);
CString EncodeXmlSearchEscapes(std::wstring_view input);

class XmlSearch {
public:
	void Invalidate();
	void ResetScope();
	bool HasScope() const { return m_scopeSet; }
	SearchRange Scope(HWND source, bool inSelection);
	bool Find(HWND source, const XmlSearchQuery& query, const SearchRange& scope,
		std::size_t anchor, bool backwards, const SearchRange* skip,
		SearchRange& found, bool& wrapped, CString& error);
	bool Collect(HWND source, const XmlSearchQuery& query, const SearchRange& scope,
		std::vector<SearchRange>& hits, std::size_t& count, std::size_t displayLimit, CString& error);
	bool Replace(HWND source, const XmlSearchQuery& query, const SearchRange& scope,
		const CString& replacement, const SearchRange* selected, std::size_t& count,
		SearchRange& changedSelection, CString& error);

private:
	struct Checkpoint { std::size_t Wide; std::size_t Bytes; };
	struct Edit { SearchRange Range; std::string Text; };

	bool Snapshot(HWND source, CString& error);
	std::size_t ToWide(std::size_t bytes) const;
	std::size_t ToBytes(std::size_t wide) const;
	bool Visit(HWND source, const XmlSearchQuery& query, const SearchRange& scope, std::size_t start,
		std::vector<Edit>* edits, const CString* replacement, const SearchRange* selected,
		const std::function<bool(const SearchRange&)>& visit, CString& error);

	HWND m_source = nullptr;
	std::wstring m_text;
	std::vector<Checkpoint> m_checkpoints;
	bool m_scopeSet = false;
	SearchRange m_scope;
};

}
