#include "PrintTextLayout.h"

#include <cmath>
#include <limits>
#include <new>
#include <utility>

namespace FbePrint {
namespace {

bool BreaksSurrogate(std::wstring_view text, std::size_t index)
{
    return index > 0 && index < text.size() &&
        text[index - 1] >= 0xD800 && text[index - 1] <= 0xDBFF &&
        text[index] >= 0xDC00 && text[index] <= 0xDFFF;
}

HRESULT ApplyStyles(IDWriteTextLayout& layout, std::wstring_view text,
    const std::vector<InlineStyle>& styles)
{
    UINT32 end = 0;
    for (const auto& style : styles) {
        if (style.firstUnit < end || style.firstUnit > text.size() || !style.length ||
            style.length > text.size() - style.firstUnit)
            return E_INVALIDARG;
        end = style.firstUnit + style.length;
        if (BreaksSurrogate(text, style.firstUnit) || BreaksSurrogate(text, end))
            return E_INVALIDARG;
        const DWRITE_TEXT_RANGE range{style.firstUnit, style.length};
        auto hr = layout.SetFontWeight(style.bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL, range);
        if (FAILED(hr))
            return hr;
        hr = layout.SetFontStyle(style.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL, range);
        if (FAILED(hr))
            return hr;
    }
    return S_OK;
}

}

MeasuredBlock MeasuredParagraph::Block() const
{
    MeasuredBlock block;
    block.lines.reserve(lines.size());
    for (const auto& line : lines)
        block.lines.push_back(line.height);
    return block;
}

HRESULT MeasureParagraph(IDWriteFactory& factory, IDWriteFontCollection* fonts,
    std::wstring_view text, const std::vector<InlineStyle>& styles,
    const ParagraphTypography& typography, double widthPoints, std::size_t lineLimit,
    MeasuredParagraph& result)
try {
    result = {};
    if (text.size() > (std::numeric_limits<UINT32>::max)() || !lineLimit ||
        typography.family.empty() || !std::isfinite(typography.fontPoints) ||
        typography.fontPoints <= 0 || !std::isfinite(typography.lineSpacing) || typography.lineSpacing < 1 ||
        !std::isfinite(widthPoints) || widthPoints <= 0 || widthPoints > (std::numeric_limits<float>::max)())
        return E_INVALIDARG;

    ATL::CComPtr<IDWriteFontCollection> collection(fonts);
    HRESULT hr = collection ? S_OK : factory.GetSystemFontCollection(&collection);
    if (FAILED(hr))
        return hr;
    UINT32 index = 0;
    BOOL found = FALSE;
    hr = collection->FindFamilyName(typography.family.c_str(), &index, &found);
    if (FAILED(hr) || !found)
        return FAILED(hr) ? hr : DWRITE_E_NOFONT;

    ATL::CComPtr<IDWriteTextFormat> format;
    hr = factory.CreateTextFormat(typography.family.c_str(), collection, DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, typography.fontPoints,
        typography.locale.c_str(), &format);
    if (FAILED(hr))
        return hr;
    hr = format->SetReadingDirection(typography.rightToLeft ?
        DWRITE_READING_DIRECTION_RIGHT_TO_LEFT : DWRITE_READING_DIRECTION_LEFT_TO_RIGHT);
    if (FAILED(hr))
        return hr;
    ATL::CComPtr<IDWriteTextLayout> layout;
    hr = factory.CreateTextLayout(text.empty() ? L"" : text.data(), static_cast<UINT32>(text.size()),
        format, static_cast<float>(widthPoints), (std::numeric_limits<float>::max)(), &layout);
    if (FAILED(hr))
        return hr;
    hr = ApplyStyles(*layout, text, styles);
    if (FAILED(hr))
        return hr;

    DWRITE_TEXT_METRICS metrics{};
    hr = layout->GetMetrics(&metrics);
    if (FAILED(hr))
        return hr;
    if (!metrics.lineCount || metrics.lineCount > lineLimit)
        return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
    std::vector<DWRITE_LINE_METRICS> raw(metrics.lineCount);
    UINT32 lines = 0;
    hr = layout->GetLineMetrics(raw.data(), metrics.lineCount, &lines);
    if (FAILED(hr) || lines != metrics.lineCount)
        return FAILED(hr) ? hr : E_UNEXPECTED;
    MeasuredParagraph measured;
    measured.lines.reserve(lines);
    UINT32 offset = 0;
    for (const auto& line : raw) {
        if (line.length > text.size() - offset || line.trailingWhitespaceLength > line.length ||
            line.newlineLength > line.trailingWhitespaceLength)
            return E_UNEXPECTED;
        const double height = line.height * typography.lineSpacing;
        if (!std::isfinite(height) || height <= 0 || !std::isfinite(line.baseline))
            return E_UNEXPECTED;
        measured.lines.push_back({offset, line.length, line.trailingWhitespaceLength,
            line.newlineLength, line.baseline + (height - line.height) / 2, height, line.isTrimmed != FALSE});
        offset += line.length;
    }
    if (offset != text.size())
        return E_UNEXPECTED;
    measured.layout = std::move(layout);
    result = std::move(measured);
    return S_OK;
} catch (const std::bad_alloc&) {
    return E_OUTOFMEMORY;
}

}
