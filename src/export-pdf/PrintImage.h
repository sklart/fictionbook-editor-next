#pragma once

#include "PrintDocument.h"

#include <string_view>

namespace FbePrint {

inline constexpr HRESULT AnimatedPrintImage = MAKE_HRESULT(SEVERITY_ERROR, FACILITY_ITF, 0x703);

enum class PrintImageQuality { Original, Balanced, Print };

struct PrintImageOptions {
    PrintImageQuality quality = PrintImageQuality::Original;
    bool grayscale = false;
    bool whiteBackground = false;
    bool includeCover = false;
};

struct PrintImage {
    unsigned pixelWidth = 0;
    unsigned pixelHeight = 0;
    double width = 0;
    double height = 0;
    double sourceDpi = 0;
    // Cairo ARGB32 uses the same native premultiplied byte layout as WIC PBGRA on Windows.
    std::vector<std::uint8_t> pixels;
    std::vector<std::uint8_t> originalJpeg;
};

// Each call handles one referenced FB2 binary. Placement is known when
// choosing a pixel target, so the quality cap applies at the printed size.
HRESULT DecodePrintImage(const PrintNode& binary, std::wstring_view declaredMime,
    const PrintImageOptions& options, double maxWidth, double maxHeight, bool cover,
    std::size_t memoryLimit, PrintImage& image);

}
