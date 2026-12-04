#pragma once

#include "../../ThemeManager.h"
#include "PalettePreviewClip.h"
#include "ThemeDesignerBookSample.h"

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
    int x = 0;
    int y = 0;

    RECT operator()(int left, int top, int right, int bottom) const
    {
        return {x + ::MulDiv(width, left, 1000), y + ::MulDiv(height, top, 600),
            x + ::MulDiv(width, right, 1000), y + ::MulDiv(height, bottom, 600)};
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

inline std::vector<PalettePreviewClip::Part> ClassicDescriptionForm(RECT workspace, LONG row, LONG fontEm)
{
    // main.css / main_fast.css: 0.4em form padding and a 61.5em fieldset.
    const LONG gap = max(2L, ::MulDiv(fontEm, 4, 10));
    const LONG left = workspace.left + gap, right = min(workspace.right - gap, left + ::MulDiv(fontEm, 615, 10));
    const LONG inside = left + gap, end = right - gap;
    const LONG top = workspace.top + gap, pitch = row + gap;
    std::vector<PalettePreviewClip::Part> parts = {{workspace, THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL}};
    const auto label = [&](LONG x, LONG y, LONG edge, LPCWSTR caption, LPCWSTR key = nullptr) {
        parts.push_back({{x, y, edge, y + row}, THEME_COLOR_TEXT, caption, THEME_COLOR_CONTROL, key});
    };
    const auto control = [&](LONG x, LONG y, LONG edge, int element, LPCWSTR caption, int fill,
        int outline = THEME_COLOR_BORDER, LPCWSTR key = nullptr, bool combo = false) {
        parts.push_back(ForElement(element, {{x, y, edge, y + row}, outline, L"", outline}));
        parts.push_back(ForElement(element, {{x + 1, y + 1, edge - 1, y + row - 1}, fill, L"", fill}));
        if(*caption)
            parts.push_back(ForElement(element, {{x + 1, y + 1, edge - (combo ? row : 1), y + row - 1},
                THEME_COLOR_TEXT, caption, fill, key}));
        if(combo) {
            const LONG arrow = max(x + 1, edge - row);
            parts.push_back(ForElement(element, {{arrow, y + 1, arrow + 1, y + row - 1}, THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER}));
            parts.push_back(ForElement(element, {{arrow + 1, y + 1, edge - 1, y + row - 1},
                THEME_COLOR_TEXT, L"\x25BE", THEME_COLOR_CONTROL}));
        }
    };
    const auto group = [&](LONG x, LONG y, LONG edge, LONG bottom, LPCWSTR caption, LPCWSTR key) {
        const RECT border = {x, y + row / 2, edge, bottom};
        parts.push_back({border, THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER});
        parts.push_back({{border.left + 1, border.top + 1, border.right - 1, border.bottom - 1},
            THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL});
        label(x + gap, y, min(edge, x + 7 * row), caption, key);
    };
    const auto field = [&](LONG x, LONG y, LONG start, LONG edge, int element, LPCWSTR caption,
        LPCWSTR key, LPCWSTR value = L"") {
        label(x, y, start, caption, key);
        control(start, y, edge, element, value, THEME_COLOR_WINDOW);
    };
    const auto buttons = [&](LONG y, int add, int remove) {
        control(end - 2 * row - gap, y, end - row - gap, add, L"+", THEME_COLOR_CONTROL);
        control(end - row, y, end, remove, L"\x00D7", THEME_COLOR_CONTROL);
    };

    control(inside, top, inside + 8 * row, 12, L"Additional fields", THEME_COLOR_CONTROL,
        THEME_COLOR_BORDER, L"fbe.description.preview.additional_fields");
    const LONG book = top + 2 * pitch;
    group(left, book, right, book + 12 * pitch, L"Book", L"fbe.description.preview.book");
    LONG y = book + row;
    group(inside, y, end, y + 3 * row + gap, L"Genres", L"fbe.description.preview.genres");
    y += row;
    const LONG cell = inside + gap;
    label(cell, y, cell + 4 * row, L"Genre", L"fbe.settings.palette.sample_genre");
    control(cell + 4 * row, y, min(cell + 10 * row, end - 3 * row), 3, L"child_tale", THEME_COLOR_WINDOW,
        THEME_COLOR_FOCUS, nullptr, true);
    buttons(y, 13, 14);
    y += row;
    field(cell, y, cell + 6 * row, cell + 8 * row, 15, L"Match (%)", L"fbe.description.preview.match");
    y += pitch;

    group(inside, y, end, y + 3 * row + gap, L"Authors", L"fbe.description.preview.authors");
    y += row;
    const LONG column = (end - 3 * row - cell) / 3;
    const LONG captionWidth = min(3 * row, column / 2);
    const auto authorField = [&](int index, LONG y, int element, LPCWSTR caption, LPCWSTR key, LPCWSTR value = L"") {
        const LONG x = cell + index * column;
        field(x, y, x + captionWidth, x + column - gap, element, caption, key, value);
    };
    authorField(0, y, 2, L"First name", L"fbe.description.preview.first_name", L"Александр");
    authorField(1, y, 16, L"Middle name", L"fbe.description.preview.middle_name", L"Сергеевич");
    authorField(2, y, 17, L"Last name", L"fbe.description.preview.last_name", L"Пушкин");
    buttons(y, 6, 18);
    y += row;
    authorField(0, y, 19, L"Nickname", L"fbe.dms.author_nickname");
    authorField(1, y, 20, L"Email", nullptr);
    authorField(2, y, 21, L"Website", nullptr);
    y += pitch;

    field(inside, y, inside + 5 * row, end, 1, L"Title", L"fbe.settings.palette.sample_title", ThemeDesignerBookSample::Title);
    y += row;
    field(inside, y, inside + 6 * row, end, 5, L"Keywords", L"fbe.dms.keywords", L"Пушкин, сказки, поэзия");
    y += row;
    const LONG middle = inside + (end - inside) / 2;
    field(inside, y, inside + 6 * row, middle - gap, 22, L"Date text", L"fbe.description.preview.date_text");
    field(middle, y, middle + 7 * row, end, 23, L"Date (YYYY-MM-DD)", L"fbe.description.preview.date_value");
    y += pitch;
    group(inside, y, end, y + 2 * row + gap, L"Cover", L"fbe.description.preview.cover");
    y += row;
    label(cell, y, cell + 5 * row, L"Image", L"fbe.description.preview.image");
    control(cell + 5 * row, y, end - 3 * row, 7, L"", THEME_COLOR_WINDOW, THEME_COLOR_BORDER, nullptr, true);
    buttons(y, 24, 25);
    y += pitch;
    label(inside, y, inside + 4 * row, L"Language", L"fbe.settings.palette.sample_language");
    control(inside + 4 * row, y, middle - gap, 4, L"Русский (ru)", THEME_COLOR_WINDOW, THEME_COLOR_BORDER, nullptr, true);
    label(middle, y, middle + 7 * row, L"Source language", L"fbe.description.preview.source_language");
    control(middle + 7 * row, y, end, 26, L"", THEME_COLOR_WINDOW, THEME_COLOR_BORDER, nullptr, true);
    return parts;
}

inline std::vector<PalettePreviewClip::Part> DescriptionForm(RECT workspace, UINT dpi, bool classic)
{
    const LONG fontEm = ::MulDiv(classic ? 8 : 9, dpi, 72);
    const LONG classicRow = max(static_cast<LONG>(::MulDiv(16, dpi, 96)), fontEm + ::MulDiv(5, dpi, 96));
    if(classic && workspace.right - workspace.left >= 25 * classicRow &&
        workspace.bottom - workspace.top >= 17 * classicRow)
        return ClassicDescriptionForm(workspace, classicRow, fontEm);
    const LONG rowHeight = classic ? classicRow : max(fontEm + 2, static_cast<LONG>(::MulDiv(23, dpi, 96)));
    const LONG gap = max(3L, rowHeight / 5);
    const LONG border = max(1L, rowHeight / 24);
    const LONG outsideLeft = workspace.left + 2 * gap, outsideRight = workspace.right - 2 * gap;
    const bool sectionNavigation = !classic && outsideRight - outsideLeft >= 32 * rowHeight;
    const LONG navigationRight = outsideLeft + 7 * rowHeight;
    const LONG left = sectionNavigation ? navigationRight + 2 * gap : outsideLeft;
    const LONG right = classic ? min(outsideRight, left + 29 * rowHeight) : outsideRight;
    const LONG field = left + min(5 * rowHeight, (right - left) / 3);
    const LONG top = workspace.top + gap;
    struct Field {
        LPCWSTR label;
        LPCWSTR key;
        LPCWSTR value;
        bool choice;
    };
    const Field fields[] = {
        {L"Title", L"fbe.settings.palette.sample_title", ThemeDesignerBookSample::Title, false},
        {L"Author", L"fbe.settings.palette.sample_author", ThemeDesignerBookSample::Author, false},
        {L"Genre", L"fbe.settings.palette.sample_genre", L"Сказка в стихах", true},
        {L"Language", L"fbe.settings.palette.sample_language", L"Русский (ru)", true},
        {L"Keywords", L"fbe.dms.keywords", L"Пушкин, сказки, поэзия", false}
    };
    const LONG pitch = rowHeight + gap;
    const bool showCover = top + (static_cast<LONG>(_countof(fields)) + 2) * pitch + rowHeight <= workspace.bottom;
    const LONG afterFields = top + (static_cast<LONG>(_countof(fields)) + (showCover ? 2 : 1)) * pitch;
    const bool buttonInHeader = afterFields + rowHeight > workspace.bottom;
    const LONG buttonWidth = min(6 * rowHeight, (right - left) / 2);
    const LONG buttonLeft = buttonInHeader ? right - buttonWidth : left;
    const LONG buttonTop = buttonInHeader ? top : afterFields;
    const LONG headingRight = buttonInHeader ? buttonLeft - gap : right;
    std::vector<PalettePreviewClip::Part> parts = {{workspace, THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL}};
    if(classic) {
        const LONG frameBottom = min(workspace.bottom, afterFields + (buttonInHeader ? 0 : rowHeight) + gap);
        const RECT outer = {left - gap, top + rowHeight / 2, right + gap, frameBottom};
        const RECT inner = {outer.left + border, outer.top + border, outer.right - border, outer.bottom - border};
        parts.push_back({outer, THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER});
        parts.push_back({inner, THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL});
    }
    if(sectionNavigation) {
        const RECT navigation = {outsideLeft, top, navigationRight, workspace.bottom - gap};
        parts.push_back({navigation, THEME_COLOR_WINDOW, L"", THEME_COLOR_WINDOW});
        parts.push_back({{navigation.left, top, navigation.right, top + rowHeight}, THEME_COLOR_SELECTION_TEXT,
            L"Book information", THEME_COLOR_SELECTION_BACKGROUND, L"fbe.dms.title_info"});
        parts.push_back({{navigation.left, top + pitch, navigation.right, top + pitch + rowHeight}, THEME_COLOR_TEXT,
            L"Document information", THEME_COLOR_WINDOW, L"fbe.dms.document_info"});
        parts.push_back({{navigation.left, top + 2 * pitch, navigation.right, top + 2 * pitch + rowHeight}, THEME_COLOR_TEXT,
            L"Source information", THEME_COLOR_WINDOW, L"fbe.dms.source_title_info"});
    }
    const LONG legendRight = classic ? min(headingRight, left + 9 * rowHeight) : headingRight;
    parts.push_back({{left, top, legendRight, top + rowHeight}, THEME_COLOR_TEXT, L"Book information",
        THEME_COLOR_CONTROL, L"fbe.dms.title_info"});
    const auto box = [&](LONG x, LONG end, LONG y, LPCWSTR value, bool choice, int element, int outline) {
        const LONG bottom = y + rowHeight;
        parts.push_back(ForElement(element, {{x, y, end, bottom}, outline, L"", outline}));
        parts.push_back(ForElement(element, {{x + border, y + border, end - border, bottom - border},
            THEME_COLOR_WINDOW, L"", THEME_COLOR_WINDOW}));
        if(*value)
            parts.push_back(ForElement(element, {{x + gap, y + border, end - gap - (choice ? rowHeight : 0), bottom - border},
                THEME_COLOR_TEXT, value, THEME_COLOR_WINDOW}));
        if(choice) {
            const LONG arrow = max(x + border, end - rowHeight);
            parts.push_back(ForElement(element, {{arrow, y + border, arrow + border, bottom - border},
                THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER}));
            parts.push_back(ForElement(element, {{arrow + border, y + border, end - border, bottom - border},
                THEME_COLOR_TEXT, L"\x25BE", THEME_COLOR_CONTROL}));
        }
    };
    const Field cover = {L"Cover", L"fbe.description.change_cover", L"", true};
    const int classicOrder[] = {2, 1, 0, 4, 5, 3};
    const int modernOrder[] = {5, 0, 1, 2, 3, 4};
    const auto& order = classic ? classicOrder : modernOrder;
    LONG y = top + pitch;
    for(int index : order) {
        if(index == 5 && !showCover) continue;
        const auto& item = index == 5 ? cover : fields[index];
        const int element = index == 5 ? 7 : index + 1;
        const LONG end = y + rowHeight;
        if(classic && (index == 1 || index == 2)) {
            const RECT group = {left - border, y - border, right + border, end + border};
            parts.push_back({group, THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER});
            parts.push_back({{left, y, right, end}, THEME_COLOR_CONTROL, L"", THEME_COLOR_CONTROL});
        }
        parts.push_back({{left, y, field - gap, end}, THEME_COLOR_TEXT, item.label, THEME_COLOR_CONTROL, item.key});
        const int outline = index == 2 ? THEME_COLOR_FOCUS : THEME_COLOR_BORDER;
        const LONG authorWidth = (right - field - 2 * gap) / 3;
        if(index == 1 && authorWidth >= 4 * rowHeight) {
            const LPCWSTR names[] = {L"Александр", L"Сергеевич", L"Пушкин"};
            for(int column = 0; column < static_cast<int>(_countof(names)); ++column) {
                const LONG columnLeft = field + column * (authorWidth + gap);
                box(columnLeft, column == 2 ? right : columnLeft + authorWidth, y, names[column], false, element, outline);
            }
        } else {
            box(field, right, y, item.value, item.choice, element, outline);
        }
        y += pitch;
    }
    const LONG buttonRight = buttonLeft + buttonWidth;
    parts.push_back(ForElement(6, {{buttonLeft, buttonTop, buttonRight, buttonTop + rowHeight},
        THEME_COLOR_BORDER, L"", THEME_COLOR_BORDER}));
    parts.push_back(ForElement(6, {{buttonLeft + border, buttonTop + border, buttonRight - border, buttonTop + rowHeight - border},
        THEME_COLOR_TEXT, L"Add author", THEME_COLOR_CONTROL, L"fbe.description.add_author"}));
    return parts;
}
}
