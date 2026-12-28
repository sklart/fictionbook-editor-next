#pragma once

#include <cstddef>
#include <optional>

namespace FbePrint {

enum class PageFormat { A4, A5, A6, B5Iso, Letter, SixByNine, Custom };

struct PageSize {
    double width;
    double height;
};

struct PageMargins {
    double top = 18.0;
    double bottom = 18.0;
    double inner = 20.0;
    double outer = 15.0;
    double gutter = 3.0;
    bool mirror = true;
};

struct PageOptions {
    PageFormat format = PageFormat::A5;
    PageSize custom{148.0, 210.0};
    PageMargins margins;
    bool landscape = false;
};

struct PageGeometry {
    PageSize paper;
    double left;
    double top;
    double right;
    double bottom;

    double ContentWidth() const { return (paper.width - left) - right; }
    double ContentHeight() const { return (paper.height - top) - bottom; }
};

constexpr double MillimetersToPoints(double mm)
{
    return mm * (72.0 / 25.4);
}

// Profile lengths are in millimeters. The physical page starts at one, even
// when the printed number is hidden or restarted. Geometry is in PDF points.
std::optional<PageGeometry> MakePageGeometry(const PageOptions& options, std::size_t physicalPage);

}
