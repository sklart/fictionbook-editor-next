#include "../../src/export-pdf/PrintTextLayout.h"

#include <cassert>

int main()
{
    using namespace FbePrint;
    ATL::CComPtr<IDWriteFactory> factory;
    assert(SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory),
        reinterpret_cast<IUnknown**>(&factory.p))));
    const ParagraphTypography typography{L"Segoe UI", L"ru-RU", 11.0f, 1.25, false};
    constexpr std::wstring_view text =
        L"Текст: Ёж, їжак, ґанок. Łódź, příliš, cafe\u0301. A\u00A0B мяг\u00ADкий. \U0001F600\r\n"
        L"Дополнительная строка для проверки переноса длинных абзацев.";
    MeasuredParagraph measured;
    assert(SUCCEEDED(MeasureParagraph(*factory, nullptr, text, {{0, 5, true, true}},
        typography, 170.0, 100, measured)));
    assert(measured.lines.size() > 2);
    DWRITE_FONT_WEIGHT weight{};
    DWRITE_FONT_STYLE style{};
    assert(SUCCEEDED(measured.layout->GetFontWeight(0, &weight)));
    assert(SUCCEEDED(measured.layout->GetFontStyle(0, &style)));
    assert(weight == DWRITE_FONT_WEIGHT_BOLD && style == DWRITE_FONT_STYLE_ITALIC);
    bool foundBreak = false;
    UINT32 next = 0;
    for (const auto& line : measured.lines) {
        assert(line.firstUnit == next && line.height > line.baseline && !line.trimmed);
        next += line.length;
        if (line.newlineLength) {
            assert(line.newlineLength == 2);
            foundBreak = true;
        }
    }
    assert(next == text.size() && foundBreak);
    const auto plan = Paginate(PageOptions{}, {measured.Block()}, 3);
    assert(plan.status == PaginationStatus::Ok && plan.pages.size() == 1);
    assert(plan.pages.front().fragments.front().lineCount == measured.lines.size());

    auto rhs = typography;
    rhs.locale = L"ar-SA";
    rhs.rightToLeft = true;
    assert(SUCCEEDED(MeasureParagraph(*factory, nullptr, L"العربية ABC", {}, rhs, 170.0, 100, measured)));
    assert(measured.layout->GetReadingDirection() == DWRITE_READING_DIRECTION_RIGHT_TO_LEFT);
    assert(MeasureParagraph(*factory, nullptr, text, {}, typography, 170.0, 1, measured) ==
        HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE));
    assert(!measured.layout && measured.lines.empty());
    assert(MeasureParagraph(*factory, nullptr, L"\U0001F600", {{1, 1, true, false}},
        typography, 170.0, 100, measured) == E_INVALIDARG);
    rhs.family = L"FBE fixture missing font family 0e614b9a";
    assert(MeasureParagraph(*factory, nullptr, text, {}, rhs, 170.0, 100, measured) == DWRITE_E_NOFONT);
}
