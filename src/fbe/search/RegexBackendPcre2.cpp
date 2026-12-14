#include "stdafx.h"
#include "../../common/diagnostics/TraceZone.h"

#include "RegexBackend.h"
#include "RegexPcre2CodeCache.h"
#include "RegexPcre2MatchLoop.h"
#include "..\\RuntimeLocalization.h"
#include <memory>

#define PCRE2_CODE_UNIT_WIDTH 16
#define PCRE2_STATIC
#include "pcre2.h"

namespace AU {
namespace {

// Keep PCRE2's documented defaults. Setting them explicitly makes the UI
// protection independent of a future PCRE2 build-time configuration change.
const uint32_t kRegexMatchLimit = 10000000;
const uint32_t kRegexDepthLimit = 10000000;
const size_t kRegexCodeCacheCapacity = 48;

// The cache owns one reference per entry; each Execute() keeps an independent
// lease so eviction can never free code while PCRE2 is matching with it.
// Benchmarking did not show a stable JIT gain for FBE searches. Keep the
// prepared-code cache enabled and leave optional JIT support for a later pass.
RegexPcre2::CompiledCodeCache g_regexCodeCache(kRegexCodeCacheCapacity, false);

static CString BuildPcre2ErrorText(int errorNumber)
{
	PCRE2_UCHAR buffer[256] = {};
	const int result = pcre2_get_error_message(
		errorNumber,
		buffer,
		sizeof(buffer) / sizeof(buffer[0]));
	if (result < 0)
		return FbeLoadRuntimeStringByKey(L"fbe.regex.error.unknown", L"Unknown PCRE2 error.");

	return CString(reinterpret_cast<const wchar_t*>(buffer));
}

CString BuildCompileErrorText(int errorNumber, PCRE2_SIZE errorOffset)
{
	CString errorText;
	errorText.Format(FbeLoadRuntimeStringByKey(
		L"fbe.regex.error.compile", L"Regular expression error at position %llu: %s"),
		static_cast<unsigned long long>(errorOffset),
		static_cast<LPCWSTR>(BuildPcre2ErrorText(errorNumber)));
	return errorText;
}

CString BuildMatchErrorText(int errorNumber)
{
	LPCWSTR key = L"fbe.regex.error.match";
	LPCWSTR fallback = L"Regular expression matching failed: %s";
	if (errorNumber == PCRE2_ERROR_MATCHLIMIT) {
		key = L"fbe.regex.error.match_limit";
		fallback = L"Regular expression match limit exceeded: %s";
	}
	else if (errorNumber == PCRE2_ERROR_DEPTHLIMIT) {
		key = L"fbe.regex.error.depth_limit";
		fallback = L"Regular expression depth limit exceeded: %s";
	}
	else if (errorNumber == PCRE2_ERROR_HEAPLIMIT) {
		key = L"fbe.regex.error.heap_limit";
		fallback = L"Regular expression memory limit exceeded: %s";
	}
	else if (errorNumber == PCRE2_ERROR_CALLOUT) {
		return FbeLoadRuntimeStringByKey(L"fbe.search.source.cancelled", L"Search cancelled.");
	}
	CString errorText;
	errorText.Format(FbeLoadRuntimeStringByKey(key, fallback),
		static_cast<LPCWSTR>(BuildPcre2ErrorText(errorNumber)));
	return errorText;
}

uint32_t BuildCompileOptions(const RegexBackend::Options& options)
{
	uint32_t compileOptions = options.IgnoreCase ? PCRE2_CASELESS : 0;
	compileOptions |= PCRE2_UTF;
	if (options.UnicodeProperties)
		compileOptions |= PCRE2_UCP;
	if (options.Multiline)
	{
		compileOptions |= PCRE2_MULTILINE;
		if (options.TerminalEmptyParagraph)
			compileOptions |= PCRE2_ALT_CIRCUMFLEX;
	}
	return compileOptions;
}

std::vector<std::wstring> ReadCaptureNames(pcre2_code* code, pcre2_match_data* data)
{
	std::vector<std::wstring> names(pcre2_get_ovector_count(data));
	uint32_t count = 0;
	uint32_t entrySize = 0;
	PCRE2_SPTR table = nullptr;
	pcre2_pattern_info(code, PCRE2_INFO_NAMECOUNT, &count);
	pcre2_pattern_info(code, PCRE2_INFO_NAMEENTRYSIZE, &entrySize);
	pcre2_pattern_info(code, PCRE2_INFO_NAMETABLE, &table);
	for (uint32_t i = 0; i < count; ++i) {
		const PCRE2_UCHAR* entry = table + i * entrySize;
		if (entry[0] < names.size())
			names[entry[0]] = reinterpret_cast<const wchar_t*>(entry + 1);
	}
	return names;
}

struct SourceCancellation {
	const std::function<bool()>& Check;
	unsigned Calls = 0;
};

int SourceCallout(pcre2_callout_block*, void* data)
{
	auto& cancellation = *static_cast<SourceCancellation*>(data);
	return (++cancellation.Calls & 1023) == 0 && cancellation.Check()
		? PCRE2_ERROR_CALLOUT : 0;
}

}

bool RegexBackend::Execute(
	const RegexBackend::Options& options,
	const CString& sourceString,
	CSimpleArray<RegexBackend::MatchData>& matches,
	CString& errorText)
{
	return ExecuteText(options,
		std::wstring_view(static_cast<LPCWSTR>(sourceString), sourceString.GetLength()), matches, errorText);
}

bool RegexBackend::ExecuteText(
	const RegexBackend::Options& options,
	std::wstring_view text,
	CSimpleArray<RegexBackend::MatchData>& matches,
	CString& errorText)
{
    FBE_TRACE_ZONE("Regex.MatchText");
	uint32_t compileOptions;
	int errorNumber = 0;
	PCRE2_SIZE errorOffset = 0;
	bool cacheAllocationError = false;

	matches.RemoveAll();
	errorText.Empty();

	compileOptions = BuildCompileOptions(options);

	RegexPcre2::CodeLease codeLease;
	if (!g_regexCodeCache.Acquire(
		options.Pattern,
		compileOptions,
		&errorNumber,
		&errorOffset,
		&cacheAllocationError,
		codeLease))
	{
		errorText = cacheAllocationError
			? FbeLoadRuntimeStringByKey(
				L"fbe.regex.error.allocation", L"Failed to allocate PCRE2 resources.")
			: BuildCompileErrorText(errorNumber, errorOffset);
		return false;
	}
	pcre2_code* re = codeLease.Get();

	pcre2_match_data* matchData = pcre2_match_data_create_from_pattern(re, NULL);
	pcre2_match_context* matchContext = pcre2_match_context_create(NULL);
	if (matchData == NULL || matchContext == NULL)
	{
		if (matchContext != NULL)
			pcre2_match_context_free(matchContext);
		if (matchData != NULL)
			pcre2_match_data_free(matchData);
		errorText = FbeLoadRuntimeStringByKey(
			L"fbe.regex.error.allocation", L"Failed to allocate PCRE2 resources.");
		return false;
	}
	pcre2_set_match_limit(matchContext, kRegexMatchLimit);
	pcre2_set_depth_limit(matchContext, kRegexDepthLimit);

	// PCRE2 exposes named group metadata on the compiled pattern. Preserve it
	// beside absolute UTF-16 capture offsets for Search Core; legacy IRegExp2
	// continues to consume SubMatches unchanged.
	const auto captureNames = ReadCaptureNames(re, matchData);

	const wchar_t* const subject = text.empty() ? L"" : text.data();
	const bool reuseUtfValidation = options.Global && RegexPcre2::CanReuseUtfValidation(
		re, std::wstring_view(static_cast<LPCWSTR>(options.Pattern), options.Pattern.GetLength()));
	const int matchResult = RegexPcre2::ForEachMatch(
		re,
		reinterpret_cast<PCRE2_SPTR>(subject),
		text.size(),
		options.Global,
		matchData,
		matchContext,
		[&matches, subject, &captureNames](int, PCRE2_SIZE* ovector)
		{
			const PCRE2_SIZE matchStart = ovector[0];
			const PCRE2_SIZE matchEnd = ovector[1];
			RegexBackend::MatchData item;
			item.Value = CString(subject + matchStart,
				static_cast<int>(matchEnd - matchStart));
			item.FirstIndex = static_cast<int>(matchStart);

			for (std::size_t i = 1; i < captureNames.size(); ++i)
			{
				const PCRE2_SIZE groupStart = ovector[i * 2];
				const PCRE2_SIZE groupEnd = ovector[i * 2 + 1];
				const std::wstring name = captureNames[i];
				if (groupStart != PCRE2_UNSET && groupEnd != PCRE2_UNSET)
				{
					item.SubMatches.Add(CString(subject + groupStart,
						static_cast<int>(groupEnd - groupStart)));
					item.Captures.push_back(Search::SearchCapture(
						i, static_cast<std::size_t>(groupStart),
						static_cast<std::size_t>(groupEnd - groupStart), name));
				}
				else
				{
					// Preserve capture numbering for legacy $1/$2 replacement syntax.
					item.SubMatches.Add(CString());
					item.Captures.push_back(Search::SearchCapture(i, 0, 0, name, false));
				}
			}
			matches.Add(item);
		},
		reuseUtfValidation);
	if (matchResult < 0)
	{
		errorText = BuildMatchErrorText(matchResult);
		pcre2_match_context_free(matchContext);
		pcre2_match_data_free(matchData);
		return false;
	}

	pcre2_match_context_free(matchContext);
	pcre2_match_data_free(matchData);
	return true;
}

bool RegexBackend::VisitSourceMatches(const SourceRegexOptions& options, std::wstring_view text,
	std::size_t startOffset, const std::function<bool()>& cancelled,
	const std::function<bool(const std::vector<std::wstring>&)>& prepare,
	const std::function<bool(const Search::SearchHit&)>& visit, CString& error, bool reportErrors)
{
	error.Empty();
	uint32_t flags = PCRE2_UTF | PCRE2_NEVER_BACKSLASH_C | PCRE2_AUTO_CALLOUT;
	if (!options.MatchCase) flags |= PCRE2_CASELESS;
	if (options.Multiline) flags |= PCRE2_MULTILINE | PCRE2_ALT_CIRCUMFLEX;
	if (options.DotAll) flags |= PCRE2_DOTALL;
	if (options.UnicodeProperties) flags |= PCRE2_UCP;
	RegexPcre2::CodeLease lease;
	int number = 0;
	PCRE2_SIZE offset = 0;
	bool allocationError = false;
	const auto allocationMessage = [] {
		return FbeLoadRuntimeStringByKey(L"fbe.regex.error.allocation", L"Failed to allocate PCRE2 resources.");
	};
	if (!g_regexCodeCache.Acquire(options.Pattern, flags, &number, &offset, &allocationError, lease, PCRE2_NEWLINE_ANYCRLF)) {
		if (reportErrors) error = allocationError ? allocationMessage() : BuildCompileErrorText(number, offset);
		return false;
	}
	const auto code = lease.Get();
	std::unique_ptr<pcre2_match_data, decltype(&pcre2_match_data_free)> data(
		pcre2_match_data_create_from_pattern(code, nullptr), pcre2_match_data_free);
	std::unique_ptr<pcre2_match_context, decltype(&pcre2_match_context_free)> context(
		pcre2_match_context_create(nullptr), pcre2_match_context_free);
	if (!data || !context) {
		if (reportErrors) error = allocationMessage();
		return false;
	}
	pcre2_set_match_limit(context.get(), kRegexMatchLimit);
	pcre2_set_depth_limit(context.get(), 1000);
	pcre2_set_heap_limit(context.get(), 32 * 1024);
	SourceCancellation cancellation{cancelled};
	if (cancelled)
		pcre2_set_callout(context.get(), SourceCallout, &cancellation);
	const auto names = prepare ? ReadCaptureNames(code, data.get()) : std::vector<std::wstring>();
	if (prepare && !prepare(names))
		return false;
	if (startOffset > text.size())
		return true;
	bool stoppedByCancellation = false;
	if (cancelled && cancelled()) {
		if (reportErrors) error = BuildMatchErrorText(PCRE2_ERROR_CALLOUT);
		return false;
	}
	const auto subject = reinterpret_cast<PCRE2_SPTR>(text.empty() ? L"" : text.data());
	const int result = RegexPcre2::ForEachMatch(code, subject, text.size(), true, data.get(),
		context.get(), [&](int captured, PCRE2_SIZE* spans) {
			if (cancelled && (++cancellation.Calls & 1023) == 0 && cancelled()) {
				stoppedByCancellation = true;
				return false;
			}
			Search::SearchHit hit(spans[0], spans[1] - spans[0]);
			hit.Captures.reserve(names.size());
			for (std::size_t i = 1; i < names.size(); ++i) {
				const bool matched = i < static_cast<std::size_t>(captured) && spans[2 * i] != PCRE2_UNSET;
				hit.Captures.emplace_back(i, matched ? spans[2 * i] : 0,
					matched ? spans[2 * i + 1] - spans[2 * i] : 0, names[i], matched);
			}
			return visit(hit);
		}, false, startOffset, true);
	if (result < 0 || stoppedByCancellation) {
		if (reportErrors) error = BuildMatchErrorText(stoppedByCancellation ? PCRE2_ERROR_CALLOUT : result);
		return false;
	}
	return true;
}

}
