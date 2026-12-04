#pragma once
#include <vector>
namespace ToolbarFactory {
struct GlyphPalette {
    bool dark;
    COLORREF foreground;
};
bool CreateCommandToolbarImages(CImageList& ownedImages, UINT toolbarResourceId, UINT dpi, int baseImageSize,
    GlyphPalette glyphs);
std::vector<UINT> ToolbarImageCommands(UINT toolbarResourceId);
bool DrawToolbarImage(HIMAGELIST images, int index, HDC dc, const RECT& rect, bool disabled);
int AddScriptToolbarImage(HIMAGELIST images, const CString& scriptPath, HICON fallbackIcon, HBITMAP bitmap, int targetSize);
// Internal runtime probe; only test code changes this thread-local value.
enum class RebuildFailure { None, Create, Prepared };
inline RebuildFailure& RebuildFailurePoint() { static thread_local RebuildFailure point=RebuildFailure::None; return point; }
 bool ImageListHasMaskPlane(HIMAGELIST imageList); void SetDialogFontForToolbarRow(HWND window, bool includeChildren = false); void AutoSizeToolbar(HWND window); int CommandToolbarImageSize(UINT dpi); int CompactToolbarImageSize(UINT dpi); bool CreateCommandToolbarImages(CImageList& ownedImages, UINT toolbarResourceId, UINT dpi, int baseImageSize = 24); bool ApplyCommandToolbarMetrics(HWND toolbar, UINT toolbarResourceId, UINT dpi, int baseImageSize = 24); HWND CreateCommandToolbarCtrl(HWND parent, CImageList& ownedImages, UINT toolbarResourceId, UINT dpi, DWORD style = ATL_SIMPLE_TOOLBAR_STYLE, UINT controlId = ATL_IDW_TOOLBAR, int baseImageSize = 24); HBITMAP CreateAlphaBitmap(HBITMAP source, int width, int height); HBITMAP CreateScaledAlphaBitmap(HBITMAP source, int sourceSize, int targetSize); HBITMAP CreateScaledLegacyToolbarAlphaBitmap(HBITMAP source, int sourceSize, int targetSize); int AddBitmapFromModule(HIMAGELIST imageList, HINSTANCE module, UINT bitmapResourceId, int imageSize); int AddBitmapFromModule(CToolBarCtrl& toolbar, HINSTANCE module, UINT bitmapResourceId); }
