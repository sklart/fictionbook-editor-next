#pragma once

#include <windows.h>

namespace AppearancePreviewLayout {
struct DesignerPanes {
    int themes;
    int inspector;
    int preview;
};

inline DesignerPanes CalculateDesignerPanes(int width, int dividerWidth, DesignerPanes minimum, int preferredThemes, int preferredInspector)
{
    const int available = width - 2 * dividerWidth - minimum.preview;
    if(available < minimum.themes + minimum.inspector) return {};

    const int themes = max(minimum.themes, min(preferredThemes, available - minimum.inspector));
    const int inspector = max(minimum.inspector, min(preferredInspector, available - themes));
    return {themes, inspector, width - themes - inspector - 2 * dividerWidth};
}

struct Metrics {
    int menuHeight;
    int mainPixels;
    int scriptPixels;
    int mainRowHeight;
    int scriptRowHeight;
    int totalHeight;
};

inline Metrics Calculate(UINT dpi, int mainSize, int scriptSize, UINT iconDpi = 0)
{
    const int effectiveDpi = static_cast<int>(dpi ? dpi : 96);
    const auto scale = [effectiveDpi](int value) { return ::MulDiv(value, effectiveDpi, 96); };
    Metrics result = {};
    result.menuHeight = scale(22);
    result.mainPixels = iconDpi ? ::MulDiv(mainSize, iconDpi, 96) : scale(mainSize);
    result.scriptPixels = iconDpi ? ::MulDiv(scriptSize, iconDpi, 96) : scale(scriptSize);
    const int padding = scale(10);
    result.mainRowHeight = result.mainPixels + padding;
    result.scriptRowHeight = result.scriptPixels + padding;
    // One pixel at the bottom belongs to the outer preview border.
    result.totalHeight = result.menuHeight + result.mainRowHeight + result.scriptRowHeight + 1;
    return result;
}

inline bool ResizePageWithoutDescription(RECT& preview, RECT& toolbarGroup,
    LONG& contentHeight, int& naturalHeight, int desiredHeight)
{
    if(desiredHeight <= 0 || preview.bottom <= preview.top || toolbarGroup.bottom < preview.bottom) return false;
    const int delta = desiredHeight - (preview.bottom - preview.top);
    if(contentHeight + delta < 0 || naturalHeight + delta < 0) return false;
    preview.bottom += delta;
    toolbarGroup.bottom += delta;
    contentHeight += delta;
    naturalHeight += delta;
    return true;
}

inline bool ResizePage(RECT& preview, RECT& toolbarGroup, RECT& descriptionGroup,
    RECT& descriptionLabel, RECT& descriptionField, LONG& contentHeight, int& naturalHeight, int desiredHeight)
{
    if(desiredHeight <= 0 || preview.bottom <= preview.top || toolbarGroup.bottom < preview.bottom) return false;
    const int delta = desiredHeight - (preview.bottom - preview.top);
    if(contentHeight + delta < 0 || naturalHeight + delta < 0) return false;
    preview.bottom += delta;
    toolbarGroup.bottom += delta;
    ::OffsetRect(&descriptionGroup, 0, delta);
    ::OffsetRect(&descriptionLabel, 0, delta);
    ::OffsetRect(&descriptionField, 0, delta);
    contentHeight += delta;
    naturalHeight += delta;
    return true;
}
}
