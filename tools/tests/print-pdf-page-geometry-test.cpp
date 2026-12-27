#include "../../src/export-pdf/PrintPageGeometry.h"

#include <cassert>
#include <cmath>
#include <limits>

using namespace FbePrint;

namespace {
bool Near(double a, double b)
{
    return std::abs(a - b) < 0.0001;
}
}

int main()
{
    const PageOptions defaults;
    const auto odd = MakePageGeometry(defaults, 1);
    const auto even = MakePageGeometry(defaults, 2);
    assert(odd && even);
    assert(Near(odd->paper.width, 419.527559));
    assert(Near(odd->paper.height, 595.275591));
    assert(Near(odd->left, MillimetersToPoints(23)));
    assert(Near(odd->right, MillimetersToPoints(15)));
    assert(Near(even->left, odd->right));
    assert(Near(even->right, odd->left));
    assert(Near(odd->ContentWidth(), even->ContentWidth()));
    assert(Near(odd->ContentHeight(), MillimetersToPoints(174)));

    auto options = defaults;
    options.margins.mirror = false;
    const auto symmetric = MakePageGeometry(options, 2);
    assert(symmetric && Near(symmetric->left, odd->left) && Near(symmetric->right, odd->right));

    struct Preset {
        PageFormat format;
        double width;
        double height;
    };
    constexpr Preset presets[] = {
        {PageFormat::A4, 210, 297}, {PageFormat::A6, 105, 148}, {PageFormat::B5Iso, 176, 250},
        {PageFormat::Letter, 215.9, 279.4}, {PageFormat::SixByNine, 152.4, 228.6},
    };
    for (const auto& test : presets) {
        options.format = test.format;
        options.landscape = true;
        const auto landscape = MakePageGeometry(options, 1);
        assert(landscape);
        assert(Near(landscape->paper.width, MillimetersToPoints(test.height)));
        assert(Near(landscape->paper.height, MillimetersToPoints(test.width)));
    }
    options = defaults;
    options.format = PageFormat::Custom;
    options.custom = {120, 180};
    const auto custom = MakePageGeometry(options, 3);
    assert(custom && Near(custom->paper.width, MillimetersToPoints(120)));
    assert(!MakePageGeometry(options, 0));
    options.custom.width = 37;
    assert(!MakePageGeometry(options, 1) && !MakePageGeometry(options, 2));
    options.custom.width = (std::numeric_limits<double>::quiet_NaN)();
    assert(!MakePageGeometry(options, 1));
    options.custom.width = 120;
    options.margins.bottom = -1;
    assert(!MakePageGeometry(options, 1));
    options.margins.bottom = options.custom.height;
    assert(!MakePageGeometry(options, 1));
}
