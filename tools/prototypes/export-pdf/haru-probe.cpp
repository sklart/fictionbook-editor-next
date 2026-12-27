#include <cstdio>
#include <memory>

#include "hpdf.h"

namespace {
void Error(HPDF_STATUS code, HPDF_STATUS detail, void*)
{
    std::fprintf(stderr, "HPDF code=%08lX detail=%08lX\n",
        static_cast<unsigned long>(code), static_cast<unsigned long>(detail));
}
}

int main(int argc, char** argv)
{
    if (argc != 3)
        return 2;
    std::unique_ptr<HPDF_Doc_Rec, decltype(&HPDF_Free)> document(HPDF_New(Error, nullptr), HPDF_Free);
    if (!document || HPDF_UseUTFEncodings(document.get()) != HPDF_OK)
        return 3;
    const char* name = HPDF_LoadTTFontFromFile(document.get(), argv[1], HPDF_TRUE);
    if (!name)
        return 4;
    auto font = HPDF_GetFont(document.get(), name, "UTF-8");
    if (!font)
        return 5;
    constexpr float mm = 72.0f / 25.4f;
    for (unsigned index = 0; index != 2; ++index) {
        auto page = HPDF_AddPage(document.get());
        if (!page || HPDF_Page_SetWidth(page, 148 * mm) || HPDF_Page_SetHeight(page, 210 * mm))
            return 6;
        const auto title = index == 0 ? "Unicode BMP" : "Unicode non-BMP";
        auto outline = HPDF_CreateOutline(document.get(), nullptr, title, nullptr);
        auto target = HPDF_Page_CreateDestination(page);
        if (!outline || !target || HPDF_Destination_SetFit(target) ||
            HPDF_Outline_SetDestination(outline, target))
            return 7;
        if (HPDF_Page_BeginText(page) || HPDF_Page_SetFontAndSize(page, font, 10))
            return 8;
        const char* text = index == 0 ? u8"Ёж, їжак, ґанок. Łódź, příliš, café." : u8"U+1F600: 😀.";
        if (HPDF_Page_TextOut(page, (index == 0 ? 24 : 15) * mm, 190 * mm, text) ||
            HPDF_Page_EndText(page))
            return 9;
    }
    return HPDF_SaveToFile(document.get(), argv[2]) != HPDF_OK;
}
