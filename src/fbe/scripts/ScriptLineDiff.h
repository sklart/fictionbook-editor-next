#pragma once

namespace FbeScripts::ReportDialogs {
enum class DiffKind { Equal, Removed, Added, Omitted };
inline constexpr size_t DiffReportCharacterBudget = 900 * 1024;

struct DiffLine {
    DiffKind kind;
    CString text;
};

struct LineDiff {
    std::vector<DiffLine> lines;
    size_t added = 0, removed = 0, equal = 0, reportCharacters = 0;
    bool simplified = false;
};

inline std::vector<CString> SplitDiffLines(CString text)
{
    text.Replace(L"\r\n", L"\n");
    text.Replace(L'\r', L'\n');
    std::vector<CString> lines;
    if (text.IsEmpty()) return lines;
    for (int position = 0; ;) {
        const int next = text.Find(L'\n', position);
        lines.push_back(next < 0 ? text.Mid(position) : text.Mid(position, next - position));
        if (next < 0) break;
        position = next + 1;
    }
    return lines;
}

inline LineDiff Diff(const CString& before, const CString& after)
{
    const auto a = SplitDiffLines(before), b = SplitDiffLines(after);
    int start = 0, endA = static_cast<int>(a.size()), endB = static_cast<int>(b.size());
    while (start < endA && start < endB && a[start] == b[start]) ++start;
    while (start < endA && start < endB && a[endA - 1] == b[endB - 1]) { --endA; --endB; }
    const int n = endA - start, m = endB - start;
    std::map<CString, int> symbols;
    const auto intern = [&](const std::vector<CString>& lines, int end) {
        std::vector<int> ids;
        ids.reserve(end - start);
        for (int i = start; i < end; ++i)
            ids.push_back(symbols.emplace(lines[i], static_cast<int>(symbols.size())).first->second);
        return ids;
    };
    const auto x = intern(a, endA), y = intern(b, endB);

    // Myers uses one row per edit distance. Store only its reachable diagonals
    // and cap both the trace and the total work, including long equal runs.
    constexpr int traceLimit = 2000000, workLimit = 4000000;
    std::vector<std::vector<int>> trace;
    int distance = -1, work = 0;
    const auto column = [](const std::vector<int>& row, int diagonal, int depth) {
        return row[static_cast<size_t>((diagonal + depth) / 2)];
    };
    const auto down = [&](const std::vector<int>& previous, int k, int d) {
        return k == -d || (k != d && column(previous, k - 1, d - 1) < column(previous, k + 1, d - 1));
    };
    if (n && m) for (int d = 0; d <= n + m && (d + 1) * (d + 2) / 2 <= traceLimit && work < workLimit; ++d) {
        auto& row = trace.emplace_back(static_cast<size_t>(d + 1), 0);
        for (int k = -d; k <= d && work < workLimit; k += 2) {
            ++work;
            int i = 0;
            if (d) {
                const auto& previous = trace[static_cast<size_t>(d - 1)];
                i = down(previous, k, d) ? column(previous, k + 1, d - 1) : column(previous, k - 1, d - 1) + 1;
            }
            int j = i - k;
            while (i < n && j < m && x[i] == y[j] && work < workLimit) { ++i; ++j; ++work; }
            row[static_cast<size_t>((k + d) / 2)] = i;
            if (i >= n && j >= m) { distance = d; break; }
        }
        if (distance >= 0) break;
    }

    LineDiff diff;
    const auto append = [&](DiffKind kind, const CString& line) {
        diff.lines.push_back({kind, line});
        diff.reportCharacters += static_cast<size_t>(line.GetLength()) + 4; // Prefix and CRLF.
        if (kind == DiffKind::Equal) ++diff.equal;
        else if (kind == DiffKind::Removed) ++diff.removed;
        else ++diff.added;
    };
    for (int i = 0; i < start; ++i) append(DiffKind::Equal, a[i]);
    if (distance < 0) {
        diff.simplified = n && m;
        for (int i = start; i < endA; ++i) append(DiffKind::Removed, a[i]);
        for (int j = start; j < endB; ++j) append(DiffKind::Added, b[j]);
    } else {
        const size_t firstEdit = diff.lines.size();
        int i = n, j = m;
        for (int d = distance; d > 0; --d) {
            const auto& previous = trace[static_cast<size_t>(d - 1)];
            const int k = i - j;
            const bool insertion = down(previous, k, d);
            const int prevK = insertion ? k + 1 : k - 1;
            const int prevI = column(previous, prevK, d - 1), prevJ = prevI - prevK;
            while (i > prevI && j > prevJ) { --j; append(DiffKind::Equal, a[start + --i]); }
            if (insertion) append(DiffKind::Added, b[start + --j]);
            else append(DiffKind::Removed, a[start + --i]);
        }
        while (i > 0 && j > 0) { --j; append(DiffKind::Equal, a[start + --i]); }
        std::reverse(diff.lines.begin() + firstEdit, diff.lines.end());
    }
    for (size_t i = static_cast<size_t>(endA); i < a.size(); ++i) append(DiffKind::Equal, a[i]);
    return diff;
}
}
