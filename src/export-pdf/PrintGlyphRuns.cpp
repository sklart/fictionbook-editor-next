#include "PrintGlyphRuns.h"

#include <atlcom.h>
#include <algorithm>
#include <climits>
#include <cmath>
#include <new>
#include <utility>

namespace FbePrint {
namespace {

HRESULT ConvertClusters(const DWRITE_GLYPH_RUN_DESCRIPTION& description, UINT32 glyphCount,
    PrintGlyphRun& output)
{
    struct Group { UINT32 textStart, textEnd, glyphStart; };
    std::vector<Group> groups;
    for (UINT32 first = 0; first < description.stringLength;) {
        const auto glyph = description.clusterMap[first];
        if (glyph >= glyphCount)
            return E_UNEXPECTED;
        UINT32 end = first + 1;
        while (end < description.stringLength && description.clusterMap[end] == glyph)
            ++end;
        groups.push_back({first, end, glyph});
        first = end;
    }
    if (groups.empty())
        return E_UNEXPECTED;
    output.reverseClusters = groups.size() > 1 && groups.front().glyphStart > groups.back().glyphStart;
    const auto indexAt = [&](std::size_t index) {
        return output.reverseClusters ? groups.size() - index - 1 : index;
    };
    if (groups[indexAt(0)].glyphStart != 0)
        return E_UNEXPECTED;
    std::vector<int> counts(groups.size());
    for (std::size_t i = 0; i < groups.size(); ++i) {
        const auto index = indexAt(i);
        const UINT32 next = i + 1 < groups.size() ? groups[indexAt(i + 1)].glyphStart : glyphCount;
        if (next <= groups[index].glyphStart)
            return E_UNEXPECTED;
        counts[index] = static_cast<int>(next - groups[index].glyphStart);
    }
    for (std::size_t i = 0; i < groups.size(); ++i) {
        const auto& group = groups[i];
        const auto* begin = description.string + group.textStart;
        const int length = static_cast<int>(group.textEnd - group.textStart);
        const int bytes = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, begin, length,
            nullptr, 0, nullptr, nullptr);
        if (!bytes || output.utf8.size() > static_cast<std::size_t>(INT_MAX - bytes))
            return E_UNEXPECTED;
        const auto offset = output.utf8.size();
        output.utf8.resize(offset + bytes);
        if (::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, begin, length,
            output.utf8.data() + offset, bytes, nullptr, nullptr) != bytes)
            return E_UNEXPECTED;
        output.clusters.push_back({bytes, counts[i]});
    }
    return S_OK;
}

class ATL_NO_VTABLE CaptureRenderer : public ATL::CComObjectRootEx<ATL::CComSingleThreadModel>,
    public IDWriteTextRenderer {
public:
    BEGIN_COM_MAP(CaptureRenderer)
        COM_INTERFACE_ENTRY(IDWriteTextRenderer)
        COM_INTERFACE_ENTRY(IDWritePixelSnapping)
    END_COM_MAP()

    HRESULT Initialize(const MeasuredParagraph& paragraph, PrintGlyphLines& output)
    {
        lines_ = &paragraph.lines;
        output_ = &output;
        return paragraph.layout->Draw(nullptr, this, 0, 0);
    }

    STDMETHOD(IsPixelSnappingDisabled)(void*, BOOL* value) override { *value = TRUE; return S_OK; }
    STDMETHOD(GetCurrentTransform)(void*, DWRITE_MATRIX* value) override {
        *value = {1, 0, 0, 1, 0, 0};
        return S_OK;
    }
    STDMETHOD(GetPixelsPerDip)(void*, float* value) override { *value = 1; return S_OK; }
    STDMETHOD(DrawUnderline)(void*, float, float, const DWRITE_UNDERLINE*, IUnknown*) override {
        return E_NOTIMPL;
    }
    STDMETHOD(DrawStrikethrough)(void*, float, float, const DWRITE_STRIKETHROUGH*, IUnknown*) override {
        return E_NOTIMPL;
    }
    STDMETHOD(DrawInlineObject)(void* context, float x, float y, IDWriteInlineObject* object,
        BOOL sideways, BOOL rightToLeft, IUnknown* effect) override {
        return object->Draw(context, this, x, y, sideways, rightToLeft, effect);
    }

    STDMETHOD(DrawGlyphRun)(void*, float x, float, DWRITE_MEASURING_MODE, const DWRITE_GLYPH_RUN* run,
        const DWRITE_GLYPH_RUN_DESCRIPTION* description, IUnknown* effect) override
    try {
        if (!run || !description)
            return E_UNEXPECTED;
        if (!run->glyphCount)
            return S_OK;
        if (run->isSideways || !run->fontFace || !run->glyphIndices || !run->glyphAdvances ||
            !description->string || !description->clusterMap ||
            description->stringLength > INT_MAX || run->glyphCount > INT_MAX)
            return E_NOTIMPL;

        const auto next = std::upper_bound(lines_->begin(), lines_->end(), description->textPosition,
            [](UINT32 position, const MeasuredLine& line) { return position < line.firstUnit; });
        if (next == lines_->begin())
            return E_UNEXPECTED;
        const auto line = next - 1;
        const auto from = description->textPosition - line->firstUnit;
        if (from >= line->length || description->stringLength > line->length - from)
            return E_UNEXPECTED;
        PrintGlyphRun output{};
        output.font = run->fontFace;
        output.points = run->fontEmSize;
        output.glyphs.reserve(run->glyphCount);
        const bool rtl = (run->bidiLevel & 1) != 0;
        const auto rendering = PrintInlineRendering(effect);
        double pen = x;
        for (UINT32 i = 0; i < run->glyphCount; ++i) {
            const auto advance = run->glyphAdvances[i];
            const auto offset = run->glyphOffsets ? run->glyphOffsets[i] : DWRITE_GLYPH_OFFSET{};
            if (!run->glyphIndices[i])
                return DWRITE_E_NOFONT;
            if (rtl)
                pen -= advance;
            output.glyphs.push_back({run->glyphIndices[i],
                pen + (rtl ? -offset.advanceOffset : offset.advanceOffset),
                rendering.baselineShift - offset.ascenderOffset});
            if (!rtl)
                pen += advance;
        }
        if (rendering.strike && from < line->length - line->trailingWhitespace) {
            DWRITE_FONT_METRICS metrics{};
            run->fontFace->GetMetrics(&metrics);
            if (!metrics.designUnitsPerEm)
                return E_UNEXPECTED;
            const auto scale = static_cast<double>(run->fontEmSize) / metrics.designUnitsPerEm;
            const auto thickness = (std::max)(0.25, metrics.strikethroughThickness * scale);
            output.strike = PrintStrike{(std::min)(static_cast<double>(x), pen), std::abs(pen - x),
                rendering.baselineShift - metrics.strikethroughPosition * scale - thickness / 2, thickness};
        }
        const auto hr = ConvertClusters(*description, run->glyphCount, output);
        if (FAILED(hr))
            return hr;
        (*output_)[static_cast<std::size_t>(line - lines_->begin())].push_back(std::move(output));
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    }

private:
    const std::vector<MeasuredLine>* lines_ = nullptr;
    PrintGlyphLines* output_ = nullptr;
};

}

HRESULT CapturePrintGlyphRuns(const MeasuredParagraph& paragraph, PrintGlyphLines& lines)
try {
    lines.clear();
    if (!paragraph.layout || paragraph.lines.empty())
        return E_INVALIDARG;
    auto* raw = new ATL::CComObjectNoLock<CaptureRenderer>;
    const ATL::CComPtr<IDWriteTextRenderer> renderer(raw);
    PrintGlyphLines captured(paragraph.lines.size());
    const auto draw = raw->Initialize(paragraph, captured);
    if (SUCCEEDED(draw))
        lines = std::move(captured);
    return draw;
} catch (const std::bad_alloc&) {
    return E_OUTOFMEMORY;
}

}
