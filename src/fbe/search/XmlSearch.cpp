#include "stdafx.h"
#include "XmlSearch.h"
#include "RegexBackend.h"
#include "../RuntimeLocalization.h"
#include "../StartupTrace.h"
#include "Scintilla.h"

#include <algorithm>
#include <atomic>
#include <climits>
#include <thread>
#include <type_traits>

namespace AU::Search {
namespace {

sptr_t Send(HWND source, UINT message, WPARAM wParam = 0, LPARAM lParam = 0)
{
	return ::SendMessage(source, message, wParam, lParam);
}

std::wstring_view View(const CString& value)
{
	return {value.GetString(), static_cast<std::size_t>(value.GetLength())};
}

bool Cancelled()
{
	DWORD process = 0;
	::GetWindowThreadProcessId(::GetForegroundWindow(), &process);
	if (process != ::GetCurrentProcessId() || !(::GetAsyncKeyState(VK_ESCAPE) & 0x8000)) return false;
	// This keystroke has already cancelled the synchronous search. Do not
	// leave it queued for the modeless dialog's standard Cancel action.
	MSG message = {};
	constexpr UINT queuedInput = PM_NOYIELD | PM_QS_INPUT;
	if (::PeekMessage(&message, nullptr, WM_KEYDOWN, WM_KEYDOWN, queuedInput | PM_NOREMOVE) &&
		message.wParam == VK_ESCAPE)
		::PeekMessage(&message, message.hwnd, WM_KEYDOWN, WM_KEYDOWN, queuedInput | PM_REMOVE);
	return true;
}

CString PositionError(LPCWSTR key, LPCWSTR fallback, std::size_t offset)
{
	CString message;
	message.Format(FbeLoadRuntimeStringByKey(key, fallback), static_cast<unsigned long long>(offset + 1));
	return message;
}

bool IsHighSurrogate(wchar_t value) { return value >= 0xd800 && value <= 0xdbff; }
bool IsLowSurrogate(wchar_t value) { return value >= 0xdc00 && value <= 0xdfff; }
bool IsXmlCharacter(unsigned value)
{
	return value == 9 || value == 10 || value == 13 ||
		(value >= 0x20 && value <= 0xd7ff) || (value >= 0xe000 && value <= 0xfffd) ||
		(value >= 0x10000 && value <= 0x10ffff);
}

int HexDigit(wchar_t value)
{
	if (value >= L'0' && value <= L'9') return value - L'0';
	if (value >= L'a' && value <= L'f') return value - L'a' + 10;
	if (value >= L'A' && value <= L'F') return value - L'A' + 10;
	return -1;
}

bool ReadEscape(std::wstring_view input, std::size_t& pos, std::wstring& result)
{
	if (++pos == input.size()) return false;
	const wchar_t type = input[pos++];
	switch (type) {
	case L'r': result += L'\r'; return true;
	case L'n': result += L'\n'; return true;
	case L't': result += L'\t'; return true;
	case L'\\': result += L'\\'; return true;
	case L'x': case L'u': break;
	default: return false;
	}
	const bool braced = type == L'x' && pos < input.size() && input[pos] == L'{';
	if (braced) ++pos;
	const unsigned limit = braced ? 6 : (type == L'x' ? 2 : 4);
	unsigned value = 0;
	unsigned digits = 0;
	while (digits < limit && pos < input.size()) {
		const int digit = HexDigit(input[pos]);
		if (digit < 0) break;
		value = value * 16 + static_cast<unsigned>(digit);
		++pos;
		++digits;
	}
	if (braced) {
		if (!digits || pos == input.size() || input[pos++] != L'}') return false;
	} else if (digits != limit) return false;
	if (!IsXmlCharacter(value)) return false;
	if (value > 0xffff) {
		value -= 0x10000;
		result += static_cast<wchar_t>(0xd800 + (value >> 10));
		value = 0xdc00 + (value & 0x3ff);
	}
	result += static_cast<wchar_t>(value);
	return true;
}

bool AppendCharacter(std::wstring_view input, std::size_t& pos, std::wstring& output)
{
	const wchar_t value = input[pos++];
	if (IsHighSurrogate(value)) {
		if (pos == input.size() || !IsLowSurrogate(input[pos])) return false;
		output += value;
		output += input[pos++];
		return true;
	}
	if (!IsXmlCharacter(value)) return false;
	output += value;
	return true;
}

bool ToUtf8(std::wstring_view value, std::string& output)
{
	output.clear();
	if (value.empty()) return true;
	if (value.size() > INT_MAX || value.find(L'\0') != std::wstring_view::npos) return false;
	const int length = static_cast<int>(value.size());
	const int bytes = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), length, nullptr, 0, nullptr, nullptr);
	if (!bytes) return false;
	output.resize(bytes);
	return ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), length,
		output.data(), bytes, nullptr, nullptr) == bytes;
}

std::size_t Utf8Width(wchar_t value)
{
	return value < 0x80 ? 1 : value < 0x800 ? 2 : IsHighSurrogate(value) ? 4 : 3;
}

struct ReplacementPart {
	std::wstring Text;
	std::vector<std::size_t> Groups;
};

bool ParseReplacement(std::wstring_view input, const std::vector<std::wstring>& names,
	std::vector<ReplacementPart>& parts, std::size_t& errorOffset)
{
	parts.emplace_back();
	for (std::size_t pos = 0; pos < input.size();) {
		errorOffset = pos;
		const wchar_t ch = input[pos];
		auto& literal = parts.back().Text;
		if (pos + 1 < input.size() && ((ch == L'$' && input[pos + 1] == L'$') ||
			(ch == L'\\' && input[pos + 1] == L'$'))) {
			literal += L'$';
			pos += 2;
			continue;
		}
		const auto digit = [](wchar_t c) { return c >= L'0' && c <= L'9'; };
		const bool hasNext = pos + 1 < input.size();
		const bool numbered = hasNext && ((ch == L'$' && digit(input[pos + 1])) ||
			(ch == L'\\' && input[pos + 1] >= L'1' && input[pos + 1] <= L'9'));
		const bool braced = ch == L'$' && hasNext && input[pos + 1] == L'{';
		if (!numbered && !braced) {
			if (ch == L'\\') {
				if (!ReadEscape(input, pos, literal)) return false;
			} else if (!AppendCharacter(input, pos, literal)) return false;
			continue;
		}
		ReplacementPart reference;
		++pos;
		if (braced) {
			const std::size_t end = input.find(L'}', ++pos);
			if (end == std::wstring_view::npos || end == pos) return false;
			const auto name = input.substr(pos, end - pos);
			for (std::size_t i = 1; i < names.size(); ++i)
				if (names[i] == name) reference.Groups.push_back(i);
			pos = end + 1;
		} else {
			std::size_t group = input[pos++] - L'0';
			while (ch == L'$' && pos < input.size() && digit(input[pos])) {
				if (group >= names.size()) return false;
				group = group * 10 + input[pos++] - L'0';
			}
			if (group < names.size()) reference.Groups.push_back(group);
		}
		if (reference.Groups.empty()) return false;
		parts.push_back(std::move(reference));
		parts.emplace_back();
	}
	return true;
}

std::wstring ExpandReplacement(std::wstring_view subject, const SearchHit& hit,
	const std::vector<ReplacementPart>& parts)
{
	std::wstring result;
	for (const auto& part : parts) {
		result += part.Text;
		for (const auto index : part.Groups) {
			if (index == 0) {
				result.append(subject.substr(hit.Start, hit.Length));
				break;
			}
			const auto& capture = hit.Captures[index - 1];
			if (capture.Matched) {
				result.append(subject.substr(capture.Start, capture.Length));
				break;
			}
		}
	}
	return result;
}

bool SameRange(const SearchRange& left, const SearchRange& right)
{
	return left.Start == right.Start && left.Length == right.Length;
}

std::string ExpandScintillaReplacement(HWND source, std::string_view replacement, const SearchRange& match)
{
	std::string expanded;
	for (std::size_t i = 0; i < replacement.size(); ++i) {
		if (replacement[i] != '\\' || i + 1 == replacement.size()) {
			expanded += replacement[i];
			continue;
		}
		const char escaped = replacement[i + 1];
		if (escaped >= '1' && escaped <= '9') {
			const auto tag = static_cast<WPARAM>(escaped - '0');
			const auto length = static_cast<std::size_t>(Send(source, SCI_GETTAG, tag));
			if (length) {
				const auto end = expanded.size();
				expanded.resize(end + length + 1);
				Send(source, SCI_GETTAG, tag, reinterpret_cast<LPARAM>(expanded.data() + end));
				expanded.resize(end + length);
			}
		} else if (escaped == '0') {
			if (match.Length) {
				const auto bytes = reinterpret_cast<const char*>(Send(source, SCI_GETRANGEPOINTER, match.Start, match.Length));
				expanded.append(bytes, match.Length);
			}
		} else {
			constexpr std::string_view escapes = "abfnrtv\\";
			const auto pos = escapes.find(escaped);
			if (pos == escapes.npos) {
				expanded += '\\';
				continue;
			}
			expanded += "\a\b\f\n\r\t\v\\"[pos];
		}
		++i;
	}
	return expanded;
}

}

bool XmlSearchQuery::operator==(const XmlSearchQuery& other) const
{
	return Pattern == other.Pattern && Mode == other.Mode && MatchCase == other.MatchCase &&
		WholeWord == other.WholeWord && (Mode != XmlSearchMode::Pcre2 ||
			(Multiline == other.Multiline && DotAll == other.DotAll && UnicodeProperties == other.UnicodeProperties));
}

bool DecodeXmlSearchEscapes(std::wstring_view input, std::wstring& output, std::size_t& errorOffset)
{
	output.clear();
	for (std::size_t pos = 0; pos < input.size();) {
		errorOffset = pos;
		const bool valid = input[pos] == L'\\' ? ReadEscape(input, pos, output) : AppendCharacter(input, pos, output);
		if (!valid) return false;
	}
	return true;
}

CString EncodeXmlSearchEscapes(std::wstring_view input)
{
	CString output;
	for (const wchar_t value : input) {
		switch (value) {
		case L'\r': output += L"\\r"; break;
		case L'\n': output += L"\\n"; break;
		case L'\t': output += L"\\t"; break;
		case L'\\': output += L"\\\\"; break;
		default: output += value; break;
		}
	}
	return output;
}

CString QuoteXmlPcre2Literal(std::wstring_view input)
{
	constexpr std::wstring_view metacharacters = LR"(\.^$|()[]{}*+?)";
	CString result;
	for (const wchar_t value : input) {
		if (metacharacters.find(value) != std::wstring_view::npos) result += L'\\';
		result += value;
	}
	return result;
}

struct XmlSearch::SnapshotData {
	std::wstring Text;
	std::vector<Checkpoint> Checkpoints;
};

struct XmlSearch::CountJob {
	struct Block {
		std::size_t Index;
		std::size_t Before;
		std::uint64_t Starts;
	};

	CountJob(const XmlSearchQuery& query, const SearchRange& scope, std::uint64_t revision)
		: Query(query), Scope(scope), Revision(revision) {}

	~CountJob()
	{
		Cancelled = true;
		if (Worker.joinable()) Worker.join();
	}

	void Add(std::size_t start)
	{
		const auto block = start / 64;
		if (Blocks.empty() || Blocks.back().Index != block) Blocks.push_back({block, Total, 0});
		Blocks.back().Starts |= std::uint64_t(1) << (start % 64);
		++Total;
	}

	std::size_t Ordinal(std::size_t start) const
	{
		const auto block = start / 64;
		const auto found = std::lower_bound(Blocks.begin(), Blocks.end(), block,
			[](const Block& entry, std::size_t index) { return entry.Index < index; });
		const auto bit = std::uint64_t(1) << (start % 64);
		if (found == Blocks.end() || found->Index != block || !(found->Starts & bit)) return 0;
		auto ordinal = found->Before + 1;
		for (auto earlier = found->Starts & (bit - 1); earlier; earlier &= earlier - 1) ++ordinal;
		return ordinal;
	}

	const XmlSearchQuery Query;
	const SearchRange Scope;
	const std::uint64_t Revision;
	std::atomic<bool> Cancelled{false};
	std::atomic<bool> Done{false};
	bool Retired = false; // Read and written only by the UI thread.
	std::thread Worker;
	std::shared_ptr<const SnapshotData> Snapshot;
	std::vector<Block> Blocks;
	std::size_t Total = 0;
	bool Succeeded = false;
};

XmlSearch::XmlSearch() = default;
XmlSearch::~XmlSearch() = default;

void XmlSearch::Invalidate()
{
	m_source = nullptr;
	m_snapshot.reset();
	m_count_bytes.reset();
	if (m_count) m_count->Cancelled = true;
	++m_revision;
	ResetScope();
}

void XmlSearch::ResetScope()
{
	m_scopeSet = false;
}

SearchRange XmlSearch::Scope(HWND source, bool inSelection)
{
	if (!inSelection) return {0, static_cast<std::size_t>(Send(source, SCI_GETLENGTH))};
	if (!m_scopeSet) {
		const auto start = Send(source, SCI_GETSELECTIONSTART);
		const auto end = Send(source, SCI_GETSELECTIONEND);
		m_scope = {static_cast<std::size_t>(start), static_cast<std::size_t>(end - start)};
		m_scopeSet = end > start;
	}
	return m_scope;
}

std::shared_ptr<const XmlSearch::SnapshotData> XmlSearch::BuildSnapshot(std::string_view bytes)
{
	if (bytes.size() > INT_MAX) return {};
	const int length = static_cast<int>(bytes.size());
	const int units = length ? ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), length, nullptr, 0) : 0;
	if (length && !units) return {};
	auto snapshot = std::make_shared<SnapshotData>();
	auto& text = snapshot->Text;
	text.resize(units);
	if (units && ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), length, text.data(), units) != units)
		return {};
	snapshot->Checkpoints.push_back({0, 0});
	std::size_t pos = 0;
	std::size_t byte = 0;
	while (pos < text.size()) {
		std::size_t end = (std::min)(pos + 256, text.size());
		if (end < text.size() && IsLowSurrogate(text[end])) ++end;
		byte += ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data() + pos,
			static_cast<int>(end - pos), nullptr, 0, nullptr, nullptr);
		pos = end;
		snapshot->Checkpoints.push_back({pos, byte});
	}
	return snapshot;
}

bool XmlSearch::Snapshot(HWND source, CString& error)
{
	if (m_snapshot && m_source == source) return true;
	const auto length = static_cast<std::size_t>(Send(source, SCI_GETLENGTH));
	const auto bytes = reinterpret_cast<const char*>(Send(source, SCI_GETCHARACTERPOINTER));
	m_snapshot = bytes ? BuildSnapshot(std::string_view(bytes, length)) : nullptr;
	if (!m_snapshot) {
		error = FbeLoadRuntimeStringByKey(L"fbe.search.source.invalid_utf8", L"The XML buffer contains invalid UTF-8.");
		return false;
	}
	m_source = source;
	return true;
}

std::size_t XmlSearch::ToWide(std::size_t bytes) const
{
	const auto& checkpoints = m_snapshot->Checkpoints;
	const auto& text = m_snapshot->Text;
	const auto next = std::upper_bound(checkpoints.begin(), checkpoints.end(), bytes,
		[](std::size_t offset, const Checkpoint& point) { return offset < point.Bytes; });
	const auto point = *(next - 1);
	if (next != checkpoints.end() && next->Bytes - point.Bytes == next->Wide - point.Wide)
		return point.Wide + bytes - point.Bytes;
	std::size_t wide = point.Wide;
	for (std::size_t byte = point.Bytes; byte < bytes && wide < text.size();) {
		const wchar_t value = text[wide];
		byte += Utf8Width(value);
		wide += IsHighSurrogate(value) ? 2 : 1;
	}
	return wide;
}

std::size_t XmlSearch::ToBytes(std::size_t wide) const
{
	const auto& checkpoints = m_snapshot->Checkpoints;
	const auto& text = m_snapshot->Text;
	const auto next = std::upper_bound(checkpoints.begin(), checkpoints.end(), wide,
		[](std::size_t offset, const Checkpoint& point) { return offset < point.Wide; });
	const auto point = *(next - 1);
	if (next != checkpoints.end() && next->Bytes - point.Bytes == next->Wide - point.Wide)
		return point.Bytes + wide - point.Wide;
	std::size_t byte = point.Bytes;
	for (std::size_t i = point.Wide; i < wide;) {
		const wchar_t value = text[i];
		byte += Utf8Width(value);
		i += IsHighSurrogate(value) ? 2 : 1;
	}
	return byte;
}

bool XmlSearch::Visit(HWND source, const XmlSearchQuery& query, const SearchRange& scope, std::size_t start,
	std::vector<Edit>* edits, const CString* replacement, const SearchRange* selected,
	const std::function<bool(const SearchRange&)>& visit, CString& error,
	const std::function<bool()>& backgroundCancellation)
{
	error.Empty();
	if (query.Pattern.IsEmpty()) return true;
	const bool background = static_cast<bool>(backgroundCancellation);
	const std::function<bool()> cancelled = background ? backgroundCancellation : Cancelled;
	if (query.Mode == XmlSearchMode::Pcre2) {
		if (!Snapshot(source, error)) return false;
		const auto& text = m_snapshot->Text;
		RegexBackend::SourceRegexOptions options;
		options.Pattern = query.WholeWord ? RegexBackend::BuildWholeWordRegexPattern(query.Pattern) : query.Pattern;
		options.MatchCase = query.MatchCase;
		options.Multiline = query.Multiline;
		options.DotAll = query.DotAll;
		options.UnicodeProperties = query.UnicodeProperties;
		const std::size_t end = ToWide(scope.Start + scope.Length);
		const std::size_t first = ToWide(scope.Start);
		std::vector<ReplacementPart> parts;
		std::function<bool(const std::vector<std::wstring>&)> prepare;
		if (replacement) prepare = [&](const std::vector<std::wstring>& names) {
			std::size_t offset = 0;
			if (ParseReplacement(View(*replacement), names, parts, offset)) return true;
			error = PositionError(L"fbe.search.source.replacement_error", L"Invalid replacement at position %llu.", offset);
			return false;
		};
		const bool ok = RegexBackend::VisitSourceMatches(options, text, ToWide(start), cancelled, prepare,
			[&](const SearchHit& hit) {
				if (hit.Start > end) return false;
				if (hit.Start < first || hit.Length > end - hit.Start) return true;
				const std::size_t byte = ToBytes(hit.Start);
				const SearchRange range(byte, ToBytes(hit.Start + hit.Length) - byte);
				if (selected && !SameRange(*selected, range)) return hit.Start < ToWide(selected->Start);
				if (edits) {
					const auto value = ExpandReplacement(text, hit, parts);
					if (value != std::wstring_view(text).substr(hit.Start, hit.Length)) {
						Edit edit{range, {}};
						if (!ToUtf8(value, edit.Text)) {
							error = FbeLoadRuntimeStringByKey(L"fbe.search.source.invalid_replacement", L"Invalid Unicode in the replacement.");
							return false;
						}
						edits->push_back(std::move(edit));
					}
				}
				return visit(range);
			}, error, !background);
		return ok && error.IsEmpty();
	}

	std::size_t offset = 0;
	std::wstring decoded;
	auto pattern = View(query.Pattern);
	if (query.Mode == XmlSearchMode::Extended) {
		if (!DecodeXmlSearchEscapes(pattern, decoded, offset)) {
			if (!background) error = PositionError(L"fbe.search.source.escape_error", L"Invalid escape or character at position %llu.", offset);
			return false;
		}
		pattern = decoded;
	}
	std::string patternUtf8;
	if (!ToUtf8(pattern, patternUtf8)) {
		if (!background) error = FbeLoadRuntimeStringByKey(L"fbe.search.source.invalid_pattern", L"Invalid Unicode in the search text.");
		return false;
	}
	std::string replacementUtf8;
	if (replacement) {
		auto value = View(*replacement);
		if (query.Mode == XmlSearchMode::Extended) {
			if (!DecodeXmlSearchEscapes(value, decoded, offset)) {
				error = PositionError(L"fbe.search.source.replacement_error", L"Invalid replacement at position %llu.", offset);
				return false;
			}
			value = decoded;
		}
		if (!ToUtf8(value, replacementUtf8)) {
			error = FbeLoadRuntimeStringByKey(L"fbe.search.source.invalid_replacement", L"Invalid Unicode in the replacement.");
			return false;
		}
	}
	const bool legacy = query.Mode == XmlSearchMode::Scintilla;
	const int flags = (query.MatchCase ? SCFIND_MATCHCASE : 0) | (query.WholeWord ? SCFIND_WHOLEWORD : 0) |
		(legacy ? SCFIND_REGEXP | SCFIND_CXX11REGEX : 0);
	const std::size_t end = scope.Start + scope.Length;
	unsigned iterations = 0;
	for (std::size_t pos = start; pos <= end;) {
		if ((iterations++ & 255) == 0 && cancelled()) {
			if (!background) error = FbeLoadRuntimeStringByKey(L"fbe.search.source.cancelled", L"Search cancelled.");
			return false;
		}
		Sci_TextToFindFull search{{static_cast<Sci_PositionCR>(pos), static_cast<Sci_PositionCR>(end)},
			patternUtf8.c_str(), {}};
		Send(source, SCI_SETSTATUS, SC_STATUS_OK);
		if (Send(source, SCI_FINDTEXTFULL, flags, reinterpret_cast<LPARAM>(&search)) < 0) {
			if (Send(source, SCI_GETSTATUS) != SC_STATUS_OK) {
				if (!background) error = FbeLoadRuntimeStringByKey(L"fbe.regex.error.source", L"Invalid Scintilla regular expression.");
				return false;
			}
			break;
		}
		const SearchRange range(static_cast<std::size_t>(search.chrgText.cpMin),
			static_cast<std::size_t>(search.chrgText.cpMax - search.chrgText.cpMin));
		if (selected && !SameRange(*selected, range)) break;
		if (edits && (range.Length || !replacementUtf8.empty())) {
			const std::string expanded = legacy ? ExpandScintillaReplacement(source, replacementUtf8, range) : replacementUtf8;
			const auto original = reinterpret_cast<const char*>(Send(source, SCI_GETRANGEPOINTER, range.Start, range.Length));
			if ((range.Length || !expanded.empty()) && (!original || std::string_view(original, range.Length) != expanded))
				edits->push_back({range, expanded});
		}
		if (!visit(range)) break;
		pos = range.Start + range.Length;
		if (!range.Length) {
			if (pos == end) break;
			pos = static_cast<std::size_t>(Send(source, SCI_POSITIONAFTER, pos));
		}
	}
	return true;
}

bool XmlSearch::Find(HWND source, const XmlSearchQuery& query, const SearchRange& scope, std::size_t anchor,
	bool backwards, const SearchRange* skip, SearchRange& found, bool& wrapped, CString& error)
{
	bool matched = false;
	wrapped = false;
	const auto outsideGuard = [&](const SearchRange& hit) {
		return !skip || hit.Length || hit.Start < skip->Start || hit.Start > skip->Start + skip->Length;
	};
	const auto accept = [&](const SearchRange& hit) {
		if (!outsideGuard(hit)) return true;
		matched = true;
		found = hit;
		return backwards;
	};
	const std::size_t end = scope.Start + scope.Length;
	anchor = (std::clamp)(anchor, scope.Start, end);
	if (backwards) {
		SearchRange last;
		bool hasLast = false;
		if (!Visit(source, query, scope, scope.Start, nullptr, nullptr, nullptr, [&](const SearchRange& hit) {
			if (!outsideGuard(hit)) return true;
			if (hit.Start + hit.Length <= anchor) return accept(hit);
			if (matched) return false;
			last = hit;
			hasLast = true;
			return true;
		}, error)) return false;
		if (!matched && hasLast) {
			found = last;
			wrapped = matched = true;
		}
		return matched;
	}
	if (!Visit(source, query, scope, anchor, nullptr, nullptr, nullptr, accept, error)) return false;
	if (!matched && anchor != scope.Start) {
		if (!Visit(source, query, scope, scope.Start, nullptr, nullptr, nullptr, [&](const SearchRange& hit) {
			return hit.Start < anchor && accept(hit);
		}, error)) return false;
		wrapped = matched;
	}
	return matched;
}

bool XmlSearch::Collect(HWND source, const XmlSearchQuery& query, const SearchRange& scope,
	std::vector<SearchRange>& hits, std::size_t& count, std::size_t displayLimit, CString& error)
{
	count = 0;
	hits.clear();
	if (query.Mode == XmlSearchMode::Pcre2 && !query.Pattern.IsEmpty()) {
		if (!Snapshot(source, error)) return false;
		StartupTrace::Event(L"xml-search", L"XS210", L"snapshot ready");
	}
	return Visit(source, query, scope, scope.Start, nullptr, nullptr, nullptr, [&](const SearchRange& hit) {
		if (hits.size() < displayLimit) hits.push_back(hit);
		++count;
		return true;
	}, error);
}

XmlSearch::MatchCount XmlSearch::PollCount(HWND source, const XmlSearchQuery& query, const SearchRange& scope,
	const SearchRange* current)
{
	using State = MatchCount::State;
	if (m_count && !m_count->Retired && m_count->Revision == m_revision && m_count->Query == query &&
		SameRange(m_count->Scope, scope)) {
		if (m_count->Cancelled) return {State::Cancelled};
		if (!m_count->Done) return {State::Pending};
		if (!m_count->Succeeded) return {State::Unavailable};
		if (m_count->Snapshot && !m_snapshot) {
			m_snapshot = m_count->Snapshot;
			m_source = source;
			m_count_bytes.reset();
		}
		return {State::Ready, m_count->Total, current ? m_count->Ordinal(current->Start) : 0};
	}
	if (m_count) {
		m_count->Cancelled = true;
		if (!m_count->Done) return {State::Pending};
		m_count.reset();
	}

	try {
		m_count = std::make_unique<CountJob>(query, scope, m_revision);
		auto* job = m_count.get();
		const bool pcre = query.Mode == XmlSearchMode::Pcre2;
		job->Snapshot = pcre && m_source == source ? m_snapshot : nullptr;
		if (!job->Snapshot && !m_count_bytes) {
			const auto length = static_cast<std::size_t>(Send(source, SCI_GETLENGTH));
			const auto bytes = reinterpret_cast<const char*>(Send(source, SCI_GETCHARACTERPOINTER));
			if (!bytes && length) {
				job->Done = true;
				return {State::Unavailable};
			}
			m_count_bytes = std::make_shared<const std::string>(bytes ? bytes : "", length);
		}
		const auto codePage = static_cast<WPARAM>(Send(source, SCI_GETCODEPAGE));
		job->Worker = std::thread([job, pcre, bytes = m_count_bytes, codePage] {
			try {
				XmlSearch search;
				using Window = std::unique_ptr<std::remove_pointer_t<HWND>, decltype(&::DestroyWindow)>;
				Window editor(nullptr, ::DestroyWindow);
				if (pcre) {
					if (!job->Snapshot && !job->Cancelled) job->Snapshot = BuildSnapshot(*bytes);
					search.m_snapshot = job->Snapshot;
				} else if (!job->Cancelled) {
					// Keep Scintilla's exact word, case and legacy regex rules. The
					// worker owns this control and never sends messages to the UI editor.
					editor.reset(::CreateWindowExW(0, L"Scintilla", nullptr, WS_POPUP,
						0, 0, 0, 0, nullptr, nullptr, ::GetModuleHandleW(nullptr), nullptr));
					if (editor) {
						Send(editor.get(), SCI_SETCODEPAGE, codePage);
						Send(editor.get(), SCI_SETUNDOCOLLECTION, 0);
						Send(editor.get(), SCI_ADDTEXT, bytes->size(), reinterpret_cast<LPARAM>(bytes->data()));
						if (Send(editor.get(), SCI_GETSTATUS) != SC_STATUS_OK ||
							static_cast<std::size_t>(Send(editor.get(), SCI_GETLENGTH)) != bytes->size())
							editor.reset();
					}
				}
				if ((search.m_snapshot || editor) && !job->Cancelled) {
					CString error;
					job->Succeeded = search.Visit(editor.get(), job->Query, job->Scope, job->Scope.Start,
						nullptr, nullptr, nullptr, [job](const SearchRange& hit) {
							job->Add(hit.Start);
							return true;
						}, error, [job] { return job->Cancelled.load(); });
				}
			} catch (...) {
				job->Succeeded = false;
			}
			job->Done = true;
		});
	} catch (...) {
		if (m_count) m_count->Done = true;
		return {State::Unavailable};
	}
	return {State::Pending};
}

bool XmlSearch::CancelCount()
{
	if (!m_count || m_count->Done || m_count->Cancelled) return false;
	m_count->Cancelled = true;
	return true;
}

void XmlSearch::RetireActiveCount()
{
	if (!m_count || (m_count->Done && !m_count->Cancelled)) return;
	// A later dialog may request the same query. Unlike Escape, closing the
	// last dialog must allow that query to start again.
	m_count->Retired = true;
	m_count->Cancelled = true;
}

bool XmlSearch::Replace(HWND source, const XmlSearchQuery& query, const SearchRange& scope,
	const CString& replacement, const SearchRange* selected, std::size_t& count,
	SearchRange& changedSelection, CString& error)
{
	count = 0;
	changedSelection = {static_cast<std::size_t>(-1), 0};
	std::vector<Edit> edits;
	if (!Visit(source, query, scope, selected ? selected->Start : scope.Start, &edits, &replacement, selected,
		[&](const SearchRange& hit) {
			changedSelection = hit;
			return selected == nullptr;
		}, error)) return false;
	if (edits.empty()) return true;
	const bool hadScope = m_scopeSet;
	const auto savedScope = m_scope;
	const auto anchor = Send(source, SCI_GETANCHOR);
	const auto caret = Send(source, SCI_GETCURRENTPOS);
	std::int64_t length = Send(source, SCI_GETLENGTH);
	std::int64_t delta = 0;
	for (auto it = edits.rbegin(); it != edits.rend(); ++it) {
		const auto difference = static_cast<std::int64_t>(it->Text.size()) - static_cast<std::int64_t>(it->Range.Length);
		length += difference;
		delta += difference;
		if (length > INT_MAX) {
			error = FbeLoadRuntimeStringByKey(L"fbe.search.source.too_large", L"The replacement would exceed the XML editor's size limit.");
			return false;
		}
	}
	if (Send(source, SCI_GETREADONLY) || !Send(source, SCI_GETUNDOCOLLECTION)) {
		error = FbeLoadRuntimeStringByKey(L"fbe.search.source.replace_failed", L"Could not complete the XML replacement.");
		return false;
	}
	const auto undoBefore = Send(source, SCI_GETUNDOCURRENT);
	Send(source, SCI_BEGINUNDOACTION);
	bool applied = true;
	for (auto it = edits.rbegin(); it != edits.rend(); ++it) {
		Send(source, SCI_SETSTATUS, SC_STATUS_OK);
		Send(source, SCI_SETTARGETRANGE, it->Range.Start, it->Range.Start + it->Range.Length);
		const auto result = Send(source, SCI_REPLACETARGET, it->Text.size(), reinterpret_cast<LPARAM>(it->Text.data()));
		if (result != static_cast<sptr_t>(it->Text.size()) || Send(source, SCI_GETSTATUS) != SC_STATUS_OK) {
			applied = false;
			break;
		}
		++count;
	}
	Send(source, SCI_ENDUNDOACTION);
	if (!applied) {
		if (Send(source, SCI_GETUNDOCURRENT) != undoBefore) Send(source, SCI_UNDO);
		Send(source, SCI_SETSEL, anchor, caret);
		count = 0;
		error = FbeLoadRuntimeStringByKey(L"fbe.search.source.replace_failed", L"Could not complete the XML replacement.");
		return false;
	}
	Invalidate();
	if (hadScope) {
		m_scope = {savedScope.Start, static_cast<std::size_t>(static_cast<std::int64_t>(savedScope.Length) + delta)};
		m_scopeSet = true;
	}
	if (selected) changedSelection.Length = edits.front().Text.size();
	return true;
}

}
