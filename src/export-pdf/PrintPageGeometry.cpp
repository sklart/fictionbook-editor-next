#include "PrintPageGeometry.h"

#include <cmath>
#include <utility>

namespace FbePrint {
namespace {

PageSize PaperMillimeters(const PageOptions& options)
{
    switch (options.format) {
    case PageFormat::A4: return {210.0, 297.0};
    case PageFormat::A5: return {148.0, 210.0};
    case PageFormat::A6: return {105.0, 148.0};
    case PageFormat::B5Iso: return {176.0, 250.0};
    case PageFormat::Letter: return {215.9, 279.4};
    case PageFormat::SixByNine: return {152.4, 228.6};
    case PageFormat::Custom: return options.custom;
    }
    return {0, 0};
}

bool IsLength(double value)
{
    return std::isfinite(value) && value >= 0.0;
}

}

std::optional<PageGeometry> MakePageGeometry(const PageOptions& options, std::size_t physicalPage)
{
    if (physicalPage == 0)
        return std::nullopt;
    auto paper = PaperMillimeters(options);
    if (options.landscape)
        std::swap(paper.width, paper.height);
    const auto& margins = options.margins;
    if (!IsLength(paper.width) || !IsLength(paper.height) ||
        !IsLength(margins.top) || !IsLength(margins.bottom) || !IsLength(margins.inner) ||
        !IsLength(margins.outer) || !IsLength(margins.gutter))
        return std::nullopt;

    const double inside = MillimetersToPoints(margins.inner) + MillimetersToPoints(margins.gutter);
    const double outside = MillimetersToPoints(margins.outer);
    const bool reflected = margins.mirror && physicalPage % 2 == 0;
    const PageGeometry result{
        {MillimetersToPoints(paper.width), MillimetersToPoints(paper.height)},
        reflected ? outside : inside, MillimetersToPoints(margins.top),
        reflected ? inside : outside, MillimetersToPoints(margins.bottom)
    };
    if (!std::isfinite(result.paper.width) || !std::isfinite(result.paper.height) ||
        !(result.ContentWidth() > 0) || !(result.ContentHeight() > 0))
        return std::nullopt;
    return result;
}

}
