#pragma once

#include "../../ThemeManager.h"
#include "PalettePreviewClip.h"

namespace ThemeDesignerSampleParts
{
inline PalettePreviewClip::Part ForElement(int element, PalettePreviewClip::Part part)
{
    part.element = element;
    return part;
}

struct Canvas
{
    int width;
    int height;

    RECT operator()(int left, int top, int right, int bottom) const
    {
        return {::MulDiv(width, left, 1000), ::MulDiv(height, top, 600),
            ::MulDiv(width, right, 1000), ::MulDiv(height, bottom, 600)};
    }
};

inline std::vector<PalettePreviewClip::Part> Description(const Canvas& rect, bool classic)
{
    const int title = classic ? 285 : 123;
    const int genre = classic ? 123 : 285;
    // Match the description stylesheet: the page and buttons use Control,
    // fields and sections use Window, and field outlines use Border.
    return {
        {rect(0,0,1000,600), THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL},
        {rect(35,25,965,575), THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER},
        {rect(39,29,961,571), THEME_COLOR_WINDOW, L"", THEME_COLOR_WINDOW},
        {rect(56,44,948,96), THEME_COLOR_TEXT, L"Book information", THEME_COLOR_WINDOW, L"fbe.dms.title_info"},
        {rect(58,103,943,107), THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER},
        {rect(58,title,296,title+55), THEME_COLOR_TEXT, L"Title", THEME_COLOR_WINDOW, L"fbe.settings.palette.sample_title"},
        ForElement(1, {rect(312,title,942,title+55), THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER}),
        ForElement(1, {rect(316,title+4,938,title+51), THEME_COLOR_WINDOW, L"", THEME_COLOR_WINDOW}),
        ForElement(1, {rect(323,title+10,928,title+46), THEME_COLOR_TEXT, L"FictionBook", THEME_COLOR_WINDOW}),
        {rect(58,204,296,259), THEME_COLOR_TEXT, L"Author", THEME_COLOR_WINDOW, L"fbe.settings.palette.sample_author"},
        ForElement(2, {rect(312,204,942,259), THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER}),
        ForElement(2, {rect(316,208,938,255), THEME_COLOR_WINDOW, L"", THEME_COLOR_WINDOW}),
        ForElement(2, {rect(323,214,928,250), THEME_COLOR_TEXT, L"A. Example", THEME_COLOR_WINDOW}),
        {rect(58,genre,296,genre+55), THEME_COLOR_TEXT, L"Genre", THEME_COLOR_WINDOW, L"fbe.settings.palette.sample_genre"},
        ForElement(3, {rect(312,genre,942,genre+55), THEME_COLOR_FOCUS, L"", THEME_COLOR_FOCUS}),
        ForElement(3, {rect(316,genre+4,938,genre+51), THEME_COLOR_WINDOW, L"", THEME_COLOR_WINDOW}),
        ForElement(3, {rect(323,genre+10,861,genre+45), THEME_COLOR_TEXT, L"prose", THEME_COLOR_WINDOW}),
        ForElement(3, {rect(876,genre+10,938,genre+45), THEME_COLOR_TEXT, L"\x25BE", THEME_COLOR_WINDOW}),
        {rect(58,365,296,422), THEME_COLOR_TEXT, L"Keywords", THEME_COLOR_WINDOW, L"fbe.dms.keywords"},
        ForElement(4, {rect(312,365,942,422), THEME_COLOR_WARNING, L"", THEME_COLOR_WARNING}),
        ForElement(4, {rect(316,369,938,418), THEME_COLOR_WINDOW, L"", THEME_COLOR_WINDOW}),
        ForElement(4, {rect(323,374,928,413), THEME_COLOR_TEXT, L"FB2, XML", THEME_COLOR_WINDOW}),
        ForElement(5, {rect(58,470,455,545), THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER}),
        ForElement(5, {rect(62,474,451,541), THEME_COLOR_HOVER, L"", THEME_COLOR_HOVER}),
        ForElement(5, {rect(74,484,441,530), THEME_COLOR_TEXT, L"Add author", THEME_COLOR_HOVER, L"fbe.description.add_author"}),
        ForElement(6, {rect(477,470,942,545), THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER}),
        ForElement(6, {rect(481,474,938,541), THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL}),
        ForElement(6, {rect(491,484,926,530), THEME_COLOR_DISABLED_TEXT, L"Add author", THEME_COLOR_CONTROL, L"fbe.description.add_author"})
    };
}

inline std::vector<PalettePreviewClip::Part> Search(const Canvas& rect)
{
    using PalettePreviewClip::Surface;
    return {
        {rect(0,0,1000,600), THEME_COLOR_WINDOW, L"", THEME_COLOR_WINDOW},
        {rect(22,18,978,71), THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL},
        {rect(39,23,960,66), THEME_COLOR_TEXT, L"Replace", THEME_COLOR_CONTROL, L"fbe.dialog.idd_replace.caption"},
        {rect(37,87,340,143), THEME_COLOR_TEXT, L"Find what", THEME_COLOR_WINDOW, L"fbe.dialog.idd_replace.find_what"},
        ForElement(1, {rect(352,87,963,143), THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER}),
        ForElement(1, {rect(356,91,959,139), THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL}),
        ForElement(1, {rect(365,95,948,135), THEME_COLOR_TEXT, L"FB2", THEME_COLOR_CONTROL}),
        {rect(37,159,340,215), THEME_COLOR_TEXT, L"Replace with", THEME_COLOR_WINDOW, L"fbe.dialog.idd_replace.replace_with"},
        ForElement(2, {rect(352,159,963,215), THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER}),
        ForElement(2, {rect(356,163,959,211), THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL}),
        ForElement(2, {rect(365,167,948,207), THEME_COLOR_TEXT, L"FictionBook", THEME_COLOR_CONTROL}),
        {rect(22,236,978,293), THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL},
        {rect(39,242,960,287), THEME_COLOR_TEXT, L"Find results", THEME_COLOR_CONTROL, L"fbe.dialog.idd_find_results.caption"},
        {rect(22,300,978,356), THEME_COLOR_SELECTION_BACKGROUND, L"", THEME_COLOR_SELECTION_BACKGROUND},
        {rect(39,304,118,352), THEME_COLOR_SELECTION_TEXT, L"01", THEME_COLOR_SELECTION_BACKGROUND},
        {rect(128,304,253,352), THEME_COLOR_TEXT, L"FB2", THEME_COLOR_WINDOW, nullptr, Surface::SelectedSearchMatch},
        {rect(267,304,940,352), THEME_COLOR_SELECTION_TEXT, L"\x2014 \xA7 1", THEME_COLOR_SELECTION_BACKGROUND},
        {rect(39,363,118,411), THEME_COLOR_TEXT, L"02", THEME_COLOR_WINDOW},
        {rect(128,363,253,411), THEME_COLOR_TEXT, L"FB2", THEME_COLOR_WINDOW, nullptr, Surface::SearchMatch},
        {rect(267,363,940,411), THEME_COLOR_TEXT, L"\x2014 \xA7 2", THEME_COLOR_WINDOW},
        {rect(22,429,978,480), THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL},
        {rect(39,433,964,476), THEME_COLOR_TEXT, L"Replace preview", THEME_COLOR_CONTROL, L"fbe.settings.palette.sample_replace_preview"},
        {rect(39,500,961,562), THEME_COLOR_TEXT, L"FB2  \x2192  FictionBook", THEME_COLOR_WINDOW}
    };
}
}
