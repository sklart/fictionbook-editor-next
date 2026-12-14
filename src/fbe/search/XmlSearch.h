#pragma once

#include "SearchTypes.h"
#include <atlstr.h>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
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
CString QuoteXmlPcre2Literal(std::wstring_view input);

class XmlSearch {
public:
	struct MatchCount {
		enum class State { Pending, Ready, Cancelled, Unavailable };
		State Status = State::Pending;
		std::size_t Total = 0;
		std::size_t Ordinal = 0;
	};

	XmlSearch();
	~XmlSearch();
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
	MatchCount PollCount(HWND source, const XmlSearchQuery& query, const SearchRange& scope,
		const SearchRange* current);
	bool CancelCount();
	void RetireActiveCount();
	std::uint64_t Revision() const { return m_revision; }

private:
	struct Checkpoint { std::size_t Wide; std::size_t Bytes; };
	struct SnapshotData;
	struct CountJob;
	struct Edit { SearchRange Range; std::string Text; };

	static std::shared_ptr<const SnapshotData> BuildSnapshot(std::string_view bytes);
	bool Snapshot(HWND source, CString& error);
	std::size_t ToWide(std::size_t bytes) const;
	std::size_t ToBytes(std::size_t wide) const;
	bool Visit(HWND source, const XmlSearchQuery& query, const SearchRange& scope, std::size_t start,
		std::vector<Edit>* edits, const CString* replacement, const SearchRange* selected,
		const std::function<bool(const SearchRange&)>& visit, CString& error,
		const std::function<bool()>& backgroundCancellation = {});

	HWND m_source = nullptr;
	std::shared_ptr<const SnapshotData> m_snapshot;
	std::shared_ptr<const std::string> m_count_bytes;
	std::unique_ptr<CountJob> m_count;
	std::uint64_t m_revision = 0;
	bool m_scopeSet = false;
	SearchRange m_scope;
};

}
