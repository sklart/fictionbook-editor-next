#include "ConversionReport.h"

#include "../ExportFileTransaction.h"
#include "../RuntimeLocalizationCommon.h"

#include <array>
#include <climits>
#include <fstream>
#include <string_view>

namespace FbeConversion {
namespace {

const wchar_t* Status(Outcome outcome)
{
    switch (outcome) {
    case Outcome::Pending: return L"not-run";
    case Outcome::Success: return L"success";
    case Outcome::Warning: return L"warning";
    case Outcome::Error: return L"error";
    case Outcome::Skipped: return L"skipped";
    case Outcome::Cancelled: return L"cancelled";
    }
    return L"unknown";
}

const wchar_t* IssueName(Issue issue)
{
    switch (issue) {
    case Issue::InvalidRequest: return L"invalid-request";
    case Issue::UnsupportedFormat: return L"unsupported-format";
    case Issue::InaccessibleInput: return L"inaccessible-input";
    case Issue::ReparseDirectory: return L"reparse-directory";
    case Issue::InvalidOutput: return L"invalid-output";
    case Issue::OutputExists: return L"output-exists";
    case Issue::SourceCollision: return L"source-collision";
    case Issue::JobCollision: return L"job-collision";
    }
    return L"unknown";
}

std::wstring Describe(const Diagnostic& diagnostic)
{
    std::wstring text = IssueName(diagnostic.issue);
    if (!diagnostic.path.empty()) text += L": " + diagnostic.path.native();
    if (diagnostic.error) text += L" (" + std::to_wstring(diagnostic.error.value()) + L")";
    return text;
}

std::wstring Messages(const Result& result)
{
    std::wstring message = result.execution.message;
    if (!result.execution.information.empty()) {
        if (!message.empty()) message += L'\n';
        message += result.execution.information;
    }
    for (const auto& diagnostic : result.job.diagnostics) {
        if (!message.empty()) message += L'\n';
        message += Describe(diagnostic);
    }
    return message;
}

std::wstring JsonQuote(std::wstring_view value)
{
    constexpr wchar_t hex[] = L"0123456789abcdef";
    std::wstring result = L"\"";
    for (const auto ch : value) {
        if (ch == L'\"' || ch == L'\\') result += L'\\';
        if (ch < 32) {
            result += L"\\u00";
            result += hex[ch >> 4];
            result += hex[ch & 15];
        } else {
            result += ch;
        }
    }
    return result + L'\"';
}

std::wstring CsvQuote(std::wstring_view value)
{
    std::wstring result = L"\"";
    for (const auto ch : value) {
        if (ch == L'\"') result += L'\"';
        result += ch;
    }
    return result + L'\"';
}

std::wstring HtmlEscape(std::wstring_view value)
{
    std::wstring result;
    for (const auto ch : value) {
        switch (ch) {
        case L'<': result += L"&lt;"; break;
        case L'>': result += L"&gt;"; break;
        case L'&': result += L"&amp;"; break;
        case L'\"': result += L"&quot;"; break;
        default: result += ch; break;
        }
    }
    return result;
}

struct HtmlLabels {
    std::map<std::wstring, CStringW> translations;
    CStringW locale = FbeRuntimeLocalization::GetPreferredRuntimeLocaleName();

    HtmlLabels()
    {
        FbeRuntimeLocalization::LoadRuntimeStringFiles(::GetModuleHandleW(nullptr), L"fbe.json", translations);
    }

    std::wstring_view Text(const wchar_t* key, const wchar_t* fallback) const
    {
        const auto value = translations.find(std::wstring(L"fbe.batch_conversion.") + key);
        return value == translations.end() ? std::wstring_view(fallback)
            : std::wstring_view(value->second.GetString(), value->second.GetLength());
    }

    std::wstring_view StatusText(Outcome outcome) const
    {
        switch (outcome) {
        case Outcome::Pending: return Text(L"pending", L"Not started");
        case Outcome::Success: return Text(L"success", L"Completed");
        case Outcome::Warning: return Text(L"warning", L"Warning");
        case Outcome::Error: return Text(L"error", L"Error");
        case Outcome::Skipped: return Text(L"skipped", L"Skipped");
        case Outcome::Cancelled: return Text(L"cancelled", L"Cancelled");
        }
        return Text(L"error", L"Error");
    }

    std::wstring DescribeIssue(const Diagnostic& diagnostic) const
    {
        const auto code = IssueName(diagnostic.issue);
        const auto key = std::wstring(L"report.") + code;
        std::wstring text(Text(key.c_str(), code));
        if (!diagnostic.path.empty()) text += L": " + diagnostic.path.native();
        if (diagnostic.error) text += L" (" + std::to_wstring(diagnostic.error.value()) + L")";
        return text;
    }

    std::wstring Messages(const std::vector<Diagnostic>& diagnostics, std::wstring message = {}) const
    {
        for (const auto& item : diagnostics) {
            if (!message.empty()) message += L'\n';
            message += DescribeIssue(item);
        }
        return message;
    }
};

std::wstring FormatHtmlReport(const RunReport& report)
{
    const HtmlLabels labels;
    const auto title = HtmlEscape(labels.Text(L"report.title", L"FBE conversion report"));
    std::wstring output = L"<!doctype html><html lang=\"" + HtmlEscape(labels.locale.GetString())
        + L"\"><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width, initial-scale=1\"><title>"
        + title + L"</title>\n"
        L"<style>body{margin:1rem;font:1rem system-ui,sans-serif;color-scheme:light dark;overflow-wrap:anywhere}"
        L".table{overflow-x:auto}table{width:100%;min-width:54rem;table-layout:fixed;border-collapse:collapse}"
        L"th,td{border-bottom:1px solid GrayText;padding:.5rem;text-align:left;vertical-align:top}"
        L"td{white-space:pre-wrap}"
        L"td:nth-child(5){text-align:right;font-variant-numeric:tabular-nums}</style><h1>" + title
        + L"</h1>\n<div class=\"table\"><table><colgroup><col style=\"width:21%\"><col style=\"width:21%\">"
        L"<col style=\"width:12ch\"><col style=\"width:17ch\"><col style=\"width:12ch\"><col></colgroup><thead><tr>";
    for (const auto& heading : {
        std::pair{L"report.source", L"Source"}, std::pair{L"report.destination", L"Result"},
        std::pair{L"formats", L"Formats"}, std::pair{L"status", L"Status"},
        std::pair{L"report.elapsed", L"Time, ms"}, std::pair{L"report.messages", L"Messages"}})
        output += L"<th>" + HtmlEscape(labels.Text(heading.first, heading.second)) + L"</th>";
    output += L"</tr></thead><tbody>\n";

    for (const auto& row : report.results) {
        const auto message = labels.Messages(row.job.diagnostics, row.execution.message);
        output += L"<tr><td>" + HtmlEscape(row.job.source.native()) + L"</td><td>"
            + HtmlEscape(row.job.destination.native()) + L"</td><td>"
            + HtmlEscape(row.job.sourceFormat + L" → " + row.job.targetFormat)
            + L"</td><td data-status=\"" + Status(row.execution.outcome) + L"\">"
            + HtmlEscape(labels.StatusText(row.execution.outcome)) + L"</td><td>"
            + std::to_wstring(row.elapsed.count()) + L"</td><td>" + HtmlEscape(message) + L"</td></tr>\n";
    }
    output += L"</tbody></table></div>\n";
    if (!report.diagnostics.empty() || report.cancelled) {
        output += L"<ul>\n";
        for (const auto& item : report.diagnostics) output += L"<li>" + HtmlEscape(labels.DescribeIssue(item)) + L"</li>\n";
        if (report.cancelled) output += L"<li>" + HtmlEscape(labels.StatusText(Outcome::Cancelled)) + L"</li>\n";
        output += L"</ul>\n";
    }
    return output + L"</html>\n";
}

std::wstring FormatReport(const RunReport& report, ReportFormat format)
{
    if (format == ReportFormat::Html) return FormatHtmlReport(report);
    constexpr std::array fields{
        L"source", L"destination", L"sourceFormat", L"targetFormat",
        L"status", L"elapsedMs", L"message"
    };
    std::wstring output;
    switch (format) {
    case ReportFormat::Html: break;
    case ReportFormat::Csv:
        output = L"source,destination,sourceFormat,targetFormat,status,elapsedMs,message\r\n";
        break;
    case ReportFormat::Json:
        output = report.cancelled ? L"{\"cancelled\":true,\"jobs\":[\n" : L"{\"cancelled\":false,\"jobs\":[\n";
        break;
    }
    for (size_t row = 0; row < report.results.size(); ++row) {
        const auto& result = report.results[row];
        const auto duration = std::to_wstring(result.elapsed.count());
        const auto message = Messages(result);
        const std::array<std::wstring_view, fields.size()> values = {
            result.job.source.native(), result.job.destination.native(),
            result.job.sourceFormat, result.job.targetFormat, Status(result.execution.outcome), duration, message
        };
        if (format == ReportFormat::Json) output += row == 0 ? L"{" : L",\n{";
        for (size_t column = 0; column < fields.size(); ++column) {
            switch (format) {
            case ReportFormat::Html: break;
            case ReportFormat::Csv:
                if (column) output += L',';
                output += CsvQuote(values[column]);
                break;
            case ReportFormat::Json:
                if (column) output += L',';
                output += JsonQuote(fields[column]) + L':';
                output += column == 5 ? duration : JsonQuote(values[column]);
                break;
            }
        }
        if (format == ReportFormat::Csv) output += L"\r\n";
        if (format == ReportFormat::Json) output += L'}';
    }
    if (format == ReportFormat::Json) output += L"\n],\"diagnostics\":[";
    for (size_t index = 0; index < report.diagnostics.size(); ++index) {
        const auto message = Describe(report.diagnostics[index]);
        switch (format) {
        case ReportFormat::Html: break;
        case ReportFormat::Csv: output += L",,,,diagnostic,," + CsvQuote(message) + L"\r\n"; break;
        case ReportFormat::Json:
            if (index) output += L',';
            output += JsonQuote(message);
            break;
        }
    }
    if (format == ReportFormat::Json) output += L"]}\n";
    return output;
}

}

std::wstring LocalizedDiagnostics(const std::vector<Diagnostic>& diagnostics, std::wstring message)
{
    if (diagnostics.empty()) return message;
    return HtmlLabels{}.Messages(diagnostics, std::move(message));
}

HRESULT WriteReport(const RunReport& report, ReportFormat format,
    const std::filesystem::path& destination)
{
    const auto text = FormatReport(report, format);
    if (text.size() > INT_MAX) return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
    const auto size = static_cast<int>(text.size());
    const auto bytes = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), size,
        nullptr, 0, nullptr, nullptr);
    if (!bytes) return HRESULT_FROM_WIN32(::GetLastError());
    std::string utf8(static_cast<size_t>(bytes), '\0');
    if (!::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), size, utf8.data(),
        bytes, nullptr, nullptr)) return HRESULT_FROM_WIN32(::GetLastError());
    FbeExport::FileTransaction transaction;
    std::wstring temporary;
    const auto result = transaction.Stage(destination.native(), temporary);
    if (FAILED(result)) return result;
    std::ofstream output(std::filesystem::path(temporary), std::ios::binary);
    output.write(utf8.data(), bytes);
    output.close();
    if (!output) return STG_E_WRITEFAULT;
    return transaction.Commit(false);
}

}
