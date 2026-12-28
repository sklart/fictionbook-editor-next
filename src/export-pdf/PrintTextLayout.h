#pragma once

#include "PrintPagination.h"

#include <atlbase.h>
#include <dwrite.h>

#include <memory>
#include <string>
#include <string_view>

namespace FbePrint {

inline constexpr HRESULT UnsuitableCodeFont = MAKE_HRESULT(SEVERITY_ERROR, FACILITY_ITF, 0x704);

enum class ScriptPosition { Normal, Subscript, Superscript };

struct InlineStyle {
    UINT32 firstUnit;
    UINT32 length;
    bool bold;
    bool italic;
    bool strike = false;
    ScriptPosition script = ScriptPosition::Normal;
    bool code = false;
};

struct InlineRendering {
    float baselineShift = 0;
    bool strike = false;
};

InlineRendering PrintInlineRendering(IUnknown* effect);

struct ParagraphTypography {
    std::wstring family;
    std::wstring locale;
    float fontPoints = 11;
    double lineSpacing = 1.25;
    bool rightToLeft = false;
    double firstLineIndent = 0;
    bool justify = false;
    std::wstring codeFamily = L"Consolas";
    float codePoints = 0;
};

struct MeasuredLine {
    UINT32 firstUnit;
    UINT32 length;
    UINT32 trailingWhitespace;
    UINT32 newlineLength;
    double baseline;
    double height;
    bool trimmed;
};

struct MeasuredParagraph {
    ATL::CComPtr<IDWriteTextLayout> layout;
    std::vector<MeasuredLine> lines;
    UINT32 prefixUnits = 0;

    MeasuredBlock Block() const;
};

struct PrintImage;

struct InlineImage {
    UINT32 textPosition;
    std::shared_ptr<const PrintImage> image;
};

struct PositionedInlineImage {
    double left;
    std::shared_ptr<const PrintImage> image;
};

using PrintInlineImageLines = std::vector<std::vector<PositionedInlineImage>>;

// Text indices are UTF-16 code units. A DirectWrite layout unit maps to one
// point in the page plan. Use the same layout for later glyph positions.
HRESULT MeasureParagraph(IDWriteFactory& factory, IDWriteFontCollection* fonts,
    std::wstring_view text, const std::vector<InlineStyle>& styles,
    const ParagraphTypography& typography, double widthPoints, std::size_t lineLimit,
    MeasuredParagraph& result, const std::vector<InlineImage>& images = {});
HRESULT PositionPrintInlineImages(const MeasuredParagraph& paragraph, const std::vector<InlineImage>& images,
    PrintInlineImageLines& result);
bool IsMonospacedFamily(IDWriteFontFamily& family);

}
