#include "PrintTextLayout.h"
#include "PrintImage.h"

#include <atlcom.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <utility>

namespace FbePrint {
namespace {

constexpr wchar_t SoftHyphen = L'\u00AD';
constexpr wchar_t PrintedHyphen = L'\u2010';
constexpr wchar_t WordJoiner = L'\u2060';

bool ResolveSoftHyphens(std::wstring_view source, const std::vector<DWRITE_LINE_METRICS>& lines,
    std::wstring& renderText)
{
    bool changed = false;
    std::size_t end = 0;
    auto position = source.find(SoftHyphen);
    for (const auto& line : lines) {
        end += line.length;
        for (; position < end; position = source.find(SoftHyphen, position + 1)) {
            const bool breaksHere = position + 1 == end && end < source.size() && !line.newlineLength;
            if (breaksHere && renderText[position] == SoftHyphen) {
                renderText[position] = PrintedHyphen;
                changed = true;
            } else if (!breaksHere && renderText[position] == PrintedHyphen) {
                // A visible hyphen consumes space. If it displaced the previous break,
                // suppress that discretionary point in this layout to avoid oscillation.
                renderText[position] = WordJoiner;
                changed = true;
            }
        }
    }
    return changed;
}

class ATL_NO_VTABLE InlineBox : public ATL::CComObjectRootEx<ATL::CComSingleThreadModel>,
    public IDWriteInlineObject {
public:
    BEGIN_COM_MAP(InlineBox)
        COM_INTERFACE_ENTRY(IDWriteInlineObject)
    END_COM_MAP()

    DWRITE_INLINE_OBJECT_METRICS dimensions{};

    STDMETHOD(Draw)(void*, IDWriteTextRenderer*, float, float, BOOL, BOOL, IUnknown*) override { return S_OK; }
    STDMETHOD(GetMetrics)(DWRITE_INLINE_OBJECT_METRICS* metrics) override {
        *metrics = dimensions;
        return S_OK;
    }
    STDMETHOD(GetOverhangMetrics)(DWRITE_OVERHANG_METRICS* metrics) override {
        *metrics = {};
        return S_OK;
    }
    STDMETHOD(GetBreakConditions)(DWRITE_BREAK_CONDITION* before, DWRITE_BREAK_CONDITION* after) override {
        *before = *after = dimensions.height > 0 ? DWRITE_BREAK_CONDITION_NEUTRAL :
            DWRITE_BREAK_CONDITION_MAY_NOT_BREAK;
        return S_OK;
    }
};

HRESULT SetInlineBox(IDWriteTextLayout& layout, UINT32 index, double width, double height)
{
    auto* raw = new ATL::CComObjectNoLock<InlineBox>;
    const ATL::CComPtr<IDWriteInlineObject> box(raw);
    raw->dimensions = {static_cast<float>(width), static_cast<float>(height), static_cast<float>(height), FALSE};
    return layout.SetInlineObject(box, {index, 1});
}

class ATL_NO_VTABLE InlineEffect : public ATL::CComObjectRootEx<ATL::CComSingleThreadModel>,
    public IUnknown {
public:
    BEGIN_COM_MAP(InlineEffect)
        COM_INTERFACE_ENTRY(IUnknown)
    END_COM_MAP()

    InlineRendering rendering;
};

float BaselineShift(ScriptPosition script, float points)
{
    switch (script) {
    case ScriptPosition::Subscript: return points * 0.18f;
    case ScriptPosition::Superscript: return points * -0.30f;
    default: return 0;
    }
}

bool BreaksSurrogate(std::wstring_view text, std::size_t index)
{
    return index > 0 && index < text.size() &&
        text[index - 1] >= 0xD800 && text[index - 1] <= 0xDBFF &&
        text[index] >= 0xDC00 && text[index] <= 0xDFFF;
}

HRESULT ApplyStyles(IDWriteTextLayout& layout, std::wstring_view text,
    const std::vector<InlineStyle>& styles, UINT32 prefixUnits, const ParagraphTypography& typography)
{
    UINT32 end = 0;
    for (const auto& style : styles) {
        if (style.firstUnit < end || style.firstUnit > text.size() || !style.length ||
            style.length > text.size() - style.firstUnit)
            return E_INVALIDARG;
        end = style.firstUnit + style.length;
        if (BreaksSurrogate(text, style.firstUnit) || BreaksSurrogate(text, end))
            return E_INVALIDARG;
        const DWRITE_TEXT_RANGE range{style.firstUnit + prefixUnits, style.length};
        const auto points = style.code && typography.codePoints ? typography.codePoints : typography.fontPoints;
        auto hr = layout.SetFontWeight(style.bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL, range);
        if (FAILED(hr))
            return hr;
        hr = layout.SetFontStyle(style.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL, range);
        if (SUCCEEDED(hr) && style.code)
            hr = layout.SetFontFamilyName(typography.codeFamily.c_str(), range);
        if (SUCCEEDED(hr) && (style.script != ScriptPosition::Normal || style.code))
            hr = layout.SetFontSize(style.script == ScriptPosition::Normal ? points : points * 0.72f, range);
        if (SUCCEEDED(hr) && (style.strike || style.script != ScriptPosition::Normal)) {
            auto* raw = new ATL::CComObjectNoLock<InlineEffect>;
            const ATL::CComPtr<IUnknown> effect(static_cast<IUnknown*>(raw));
            raw->rendering = {BaselineShift(style.script, points), style.strike};
            hr = layout.SetDrawingEffect(effect, range);
        }
        if (FAILED(hr))
            return hr;
    }
    return S_OK;
}

}

InlineRendering PrintInlineRendering(IUnknown* effect)
{
    // ApplyStyles is the only producer of drawing effects on these layouts.
    return effect ? static_cast<InlineEffect*>(effect)->rendering : InlineRendering{};
}

bool IsMonospacedFamily(IDWriteFontFamily& family)
{
    ATL::CComPtr<IDWriteFont> font;
    ATL::CComPtr<IDWriteFontFace> face;
    if (FAILED(family.GetFirstMatchingFont(DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            DWRITE_FONT_STYLE_NORMAL, &font)) || FAILED(font->CreateFontFace(&face)))
        return false;
    constexpr UINT32 text[]{L'i', L'W', L'm', L'0', L' '};
    UINT16 indices[_countof(text)]{};
    DWRITE_GLYPH_METRICS metrics[_countof(text)]{};
    if (FAILED(face->GetGlyphIndices(text, _countof(text), indices)) ||
        FAILED(face->GetDesignGlyphMetrics(indices, _countof(indices), metrics)))
        return false;
    for (std::size_t i = 0; i < _countof(text); ++i) {
        if (!indices[i] || !metrics[i].advanceWidth || metrics[i].advanceWidth != metrics[0].advanceWidth)
            return false;
    }
    return true;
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
    MeasuredParagraph& result, const std::vector<InlineImage>& images)
try {
    result = {};
    const UINT32 prefixUnits = typography.firstLineIndent > 0 && !text.empty() ? 1 : 0;
    if (text.size() > (std::numeric_limits<UINT32>::max)() - prefixUnits || !lineLimit ||
        typography.family.empty() || !std::isfinite(typography.fontPoints) ||
        typography.fontPoints <= 0 || !std::isfinite(typography.lineSpacing) || typography.lineSpacing < 1 ||
        !std::isfinite(typography.firstLineIndent) || typography.firstLineIndent < 0 ||
        typography.firstLineIndent >= widthPoints ||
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
    if (std::any_of(styles.begin(), styles.end(), [](const auto& style) { return style.code; })) {
        if (!std::isfinite(typography.codePoints) || typography.codePoints < 0)
            return E_INVALIDARG;
        ATL::CComPtr<IDWriteFontFamily> code;
        hr = collection->FindFamilyName(typography.codeFamily.c_str(), &index, &found);
        if (SUCCEEDED(hr) && found)
            hr = collection->GetFontFamily(index, &code);
        if (FAILED(hr) || !code || !IsMonospacedFamily(*code))
            return FAILED(hr) ? hr : UnsuitableCodeFont;
    }

    ATL::CComPtr<IDWriteTextFormat> format;
    hr = factory.CreateTextFormat(typography.family.c_str(), collection, DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, typography.fontPoints,
        typography.locale.c_str(), &format);
    if (FAILED(hr))
        return hr;
    hr = format->SetReadingDirection(typography.rightToLeft ?
        DWRITE_READING_DIRECTION_RIGHT_TO_LEFT : DWRITE_READING_DIRECTION_LEFT_TO_RIGHT);
    if (SUCCEEDED(hr) && typography.justify)
        hr = format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_JUSTIFIED);
    if (FAILED(hr))
        return hr;
    std::wstring indented;
    std::wstring_view layoutText = text;
    if (prefixUnits) {
        // The layout reserves the indent as a nonprinting object. Glyph
        // capture omits it, and source styles and links skip its UTF-16 unit.
        indented.assign(1, L'\uFFFC');
        indented.append(text);
        layoutText = indented;
    }
    ATL::CComPtr<IDWriteTextLayout> layout;
    std::vector<DWRITE_LINE_METRICS> raw;
    const auto measure = [&](std::wstring_view value) -> HRESULT {
        layout.Release();
        auto status = factory.CreateTextLayout(value.empty() ? L"" : value.data(), static_cast<UINT32>(value.size()),
            format, static_cast<float>(widthPoints), (std::numeric_limits<float>::max)(), &layout);
        if (SUCCEEDED(status) && prefixUnits)
            status = SetInlineBox(*layout, 0, typography.firstLineIndent, 0);
        if (SUCCEEDED(status))
            status = ApplyStyles(*layout, text, styles, prefixUnits, typography);
        if (FAILED(status))
            return status;
        for (const auto& entry : images) {
            if (entry.textPosition >= text.size() || text[entry.textPosition] != L'\uFFFC' || !entry.image)
                return E_INVALIDARG;
            status = SetInlineBox(*layout, entry.textPosition + prefixUnits, entry.image->width, entry.image->height);
            if (FAILED(status))
                return status;
        }
        DWRITE_TEXT_METRICS metrics{};
        status = layout->GetMetrics(&metrics);
        if (FAILED(status))
            return status;
        if (!metrics.lineCount || metrics.lineCount > lineLimit)
            return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
        raw.resize(metrics.lineCount);
        UINT32 lines = 0;
        status = layout->GetLineMetrics(raw.data(), metrics.lineCount, &lines);
        if (FAILED(status) || lines != metrics.lineCount)
            return FAILED(status) ? status : E_UNEXPECTED;
        return S_OK;
    };
    hr = measure(layoutText);
    if (FAILED(hr))
        return hr;
    if (raw.size() > 1 && text.find(SoftHyphen) != text.npos) {
        // Keep UTF-16 indices stable for the existing style, image and link ranges.
        std::wstring renderText(layoutText);
        constexpr unsigned MaxReflows = 8;
        for (unsigned reflow = 0; ResolveSoftHyphens(layoutText, raw, renderText); ++reflow) {
            if (reflow == MaxReflows)
                return E_FAIL;
            hr = measure(renderText);
            if (FAILED(hr))
                return hr;
        }
    }
    MeasuredParagraph measured;
    measured.prefixUnits = prefixUnits;
    measured.lines.reserve(raw.size());
    UINT32 offset = 0;
    auto activeStyle = styles.begin();
    for (const auto& line : raw) {
        if (line.length > layoutText.size() - offset || line.trailingWhitespaceLength > line.length ||
            line.newlineLength > line.trailingWhitespaceLength)
            return E_UNEXPECTED;
        const auto end = offset + line.length;
        while (activeStyle != styles.end() && activeStyle->firstUnit + activeStyle->length + prefixUnits <= offset)
            ++activeStyle;
        double above = 0, below = 0;
        for (auto style = activeStyle; style != styles.end() && style->firstUnit + prefixUnits < end; ++style) {
            const auto points = style->code && typography.codePoints ? typography.codePoints : typography.fontPoints;
            const auto shift = static_cast<double>(BaselineShift(style->script, points));
            above = (std::max)(above, -shift);
            below = (std::max)(below, shift);
        }
        const double ordinaryHeight = line.height * typography.lineSpacing;
        const double height = ordinaryHeight + above + below;
        if (!std::isfinite(height) || height <= 0 || !std::isfinite(line.baseline))
            return E_UNEXPECTED;
        measured.lines.push_back({offset, line.length, line.trailingWhitespaceLength,
            line.newlineLength, line.baseline + above + (ordinaryHeight - line.height) / 2,
            height, line.isTrimmed != FALSE});
        offset += line.length;
    }
    if (offset != layoutText.size() || (prefixUnits && raw.front().length <= prefixUnits))
        return E_UNEXPECTED;
    measured.layout = std::move(layout);
    result = std::move(measured);
    return S_OK;
} catch (const std::bad_alloc&) {
    return E_OUTOFMEMORY;
}

HRESULT PositionPrintInlineImages(const MeasuredParagraph& paragraph, const std::vector<InlineImage>& images,
    PrintInlineImageLines& result)
{
    if (images.empty())
        return S_OK;
    result.resize(paragraph.lines.size());
    for (const auto& entry : images) {
        const auto position = entry.textPosition + paragraph.prefixUnits;
        const auto next = std::upper_bound(paragraph.lines.begin(), paragraph.lines.end(), position,
            [](UINT32 offset, const MeasuredLine& line) { return offset < line.firstUnit; });
        if (next == paragraph.lines.begin())
            return E_UNEXPECTED;
        float x = 0, y = 0;
        DWRITE_HIT_TEST_METRICS hit{};
        const auto hr = paragraph.layout->HitTestTextPosition(position, FALSE, &x, &y, &hit);
        if (FAILED(hr) || hit.width <= 0 || hit.isTrimmed)
            return FAILED(hr) ? hr : E_UNEXPECTED;
        const auto line = static_cast<std::size_t>(next - paragraph.lines.begin() - 1);
        result[line].push_back({hit.left, entry.image});
    }
    return S_OK;
}

}
