#include <winsock2.h>
#include <ws2tcpip.h>

#include "PrintLinks.h"

#include <algorithm>
#include <charconv>

namespace FbePrint {
namespace {

constexpr std::size_t MaxLinkLength = 4096;

int Hex(unsigned char ch)
{
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    return -1;
}

bool AlphaNumeric(unsigned char ch)
{
    return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9');
}

bool ValidWebAuthority(std::string_view authority)
{
    std::string_view host, port;
    if (!authority.empty() && authority.front() == '[') {
        const auto close = authority.find(']');
        if (close == authority.npos)
            return false;
        host = authority.substr(1, close - 1);
        IN6_ADDR ipv6{};
        if (host.size() > 45 || ::InetPtonA(AF_INET6, std::string(host).c_str(), &ipv6) != 1)
            return false;
        port = authority.substr(close + 1);
    } else {
        const auto colon = authority.find(':');
        host = authority.substr(0, colon);
        const auto end = host.size() - (!host.empty() && host.back() == '.' ? 1 : 0);
        if (!end || end > 253 || host[end - 1] == '.')
            return false;
        for (std::size_t first = 0; first < end;) {
            const auto next = (std::min)(host.find('.', first), end);
            const auto label = host.substr(first, next - first);
            if (label.empty() || label.size() > 63 ||
                !AlphaNumeric(static_cast<unsigned char>(label.front())) ||
                !AlphaNumeric(static_cast<unsigned char>(label.back())) ||
                label.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-") != label.npos)
                return false;
            first = next + 1;
        }
        if (colon != authority.npos)
            port = authority.substr(colon);
    }
    if (port.empty())
        return true;
    if (port.front() != ':' || port.size() <= 1 || port.size() > 6)
        return false;
    unsigned value = 0;
    const auto parsed = std::from_chars(port.data() + 1, port.data() + port.size(), value);
    return parsed.ec == std::errc{} && parsed.ptr == port.data() + port.size() && value && value <= 65535;
}

}

HRESULT MeasurePrintLinks(const MeasuredParagraph& paragraph, const std::vector<PrintLinkRange>& ranges,
    PrintLinkLines& result)
{
    if (ranges.empty())
        return S_OK;
    result.resize(paragraph.lines.size());
    std::vector<DWRITE_HIT_TEST_METRICS> hits;
    for (const auto& range : ranges) {
        UINT32 count = 0;
        const auto first = range.firstUnit + paragraph.prefixUnits;
        auto hr = paragraph.layout->HitTestTextRange(first, range.length, 0, 0,
            nullptr, 0, &count);
        if (FAILED(hr) && hr != E_NOT_SUFFICIENT_BUFFER)
            return hr;
        if (!count)
            continue;
        hits.resize(count);
        hr = paragraph.layout->HitTestTextRange(first, range.length, 0, 0,
            hits.data(), count, &count);
        if (FAILED(hr))
            return hr;
        hits.resize(count);
        for (const auto& hit : hits) {
            if (hit.isTrimmed || hit.width <= 0)
                continue;
            const auto next = std::upper_bound(paragraph.lines.begin(), paragraph.lines.end(), hit.textPosition,
                [](UINT32 offset, const MeasuredLine& line) { return offset < line.firstUnit; });
            if (next == paragraph.lines.begin())
                return E_UNEXPECTED;
            const auto line = static_cast<std::size_t>(next - paragraph.lines.begin() - 1);
            result[line].push_back({hit.left, hit.width, range.target});
        }
    }
    return S_OK;
}

std::string PrintExternalUri(std::wstring_view href)
{
    if (href.empty() || href.size() > MaxLinkLength)
        return {};
    const auto length = static_cast<int>(href.size());
    const int size = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, href.data(), length, nullptr, 0, nullptr, nullptr);
    if (!size)
        return {};
    std::string raw(static_cast<std::size_t>(size), '\0');
    if (::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, href.data(), length, raw.data(), size, nullptr, nullptr) != size)
        return {};
    const auto colon = raw.find(':');
    if (colon == raw.npos || colon > 6)
        return {};
    for (std::size_t i = 0; i < colon; ++i) {
        if (raw[i] >= 'A' && raw[i] <= 'Z')
            raw[i] = static_cast<char>(raw[i] + ('a' - 'A'));
    }
    const auto scheme = std::string_view(raw).substr(0, colon);
    auto address = std::string_view(raw).substr(colon + 1);
    if (scheme == "http" || scheme == "https") {
        if (address.substr(0, 2) != "//")
            return {};
        address.remove_prefix(2);
        if (!ValidWebAuthority(address.substr(0, address.find_first_of("/?#"))))
            return {};
    } else if (scheme == "mailto") {
        const auto recipient = address.substr(0, address.find('?'));
        const auto at = recipient.find('@');
        if (at == recipient.npos || at == 0 || at + 1 == recipient.size() ||
            recipient.find_first_of("/#") != recipient.npos)
            return {};
    } else {
        return {};
    }

    std::string uri;
    constexpr char digits[] = "0123456789ABCDEF";
    for (std::size_t i = 0; i < raw.size(); ++i) {
        const auto ch = static_cast<unsigned char>(raw[i]);
        if (ch <= ' ' || ch == 127 || ch == '\\')
            return {};
        if (ch == '%') {
            if (i + 2 >= raw.size())
                return {};
            const int high = Hex(static_cast<unsigned char>(raw[i + 1]));
            const int low = Hex(static_cast<unsigned char>(raw[i + 2]));
            if (high < 0 || low < 0 || high * 16 + low < 32 || high * 16 + low == 127)
                return {};
            uri.append(raw, i, 3);
            i += 2;
        } else if (AlphaNumeric(ch) || std::string_view(":/?#[]@!$&()*+,;=-._~").find(static_cast<char>(ch)) !=
            std::string_view::npos) {
            uri += static_cast<char>(ch);
        } else {
            uri += '%';
            uri += digits[ch >> 4];
            uri += digits[ch & 15];
        }
    }
    return uri;
}

}
