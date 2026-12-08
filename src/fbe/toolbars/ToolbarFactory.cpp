#include "stdafx.h"
#include "ToolbarFactory.h"
#include "ToolbarBitmapScaling.h"
#include "..\\resource.h"
#include "..\\StartupTrace.h"
#include "..\\UiMetrics.h"
#include "../ThemeManager.h"
#include <commoncontrols.h>
namespace {
struct MainToolbarStrip { int cellSize; UINT resource; };

constexpr MainToolbarStrip kMainToolbarStrips[] = {
	{16, IDR_MAIN_TOOLBAR_PNG_16}, {20, IDR_MAIN_TOOLBAR_PNG_20},
	{24, IDR_MAIN_TOOLBAR_PNG_24}, {30, IDR_MAIN_TOOLBAR_PNG_30},
	{32, IDR_MAIN_TOOLBAR_PNG_32}, {36, IDR_MAIN_TOOLBAR_PNG_36},
	{42, IDR_MAIN_TOOLBAR_PNG_42}, {48, IDR_MAIN_TOOLBAR_PNG_48},
	{64, IDR_MAIN_TOOLBAR_PNG_64}, {96, IDR_MAIN_TOOLBAR_PNG_96},
	{128, IDR_MAIN_TOOLBAR_PNG_128},
};

MainToolbarStrip SelectMainToolbarStrip(int imageSize)
{
	for(const auto& strip : kMainToolbarStrips)
		if(strip.cellSize >= imageSize) return strip;
	return kMainToolbarStrips[_countof(kMainToolbarStrips) - 1];
}

HBITMAP LoadMainToolbarStrip(HINSTANCE module, MainToolbarStrip strip)
{
	constexpr int cellCount = 33; // Includes two historical cells without toolbar commands.
	const HRSRC resource = ::FindResourceW(module, MAKEINTRESOURCEW(strip.resource), RT_RCDATA);
	const HGLOBAL loaded = resource ? ::LoadResource(module, resource) : nullptr;
	const auto* bytes = loaded ? static_cast<const BYTE*>(::LockResource(loaded)) : nullptr;
	const DWORD length = bytes ? ::SizeofResource(module, resource) : 0;
	if(!length) return nullptr;
	CComPtr<IStream> stream;
	stream.Attach(::SHCreateMemStream(bytes, length));
	// CImage decodes to straight BGRA. CreateAlphaBitmapCell premultiplies once.
	CImage image;
	if(!stream || FAILED(image.Load(stream)) || image.GetBPP() != 32 ||
		image.GetWidth() != strip.cellSize * cellCount || image.GetHeight() != strip.cellSize) return nullptr;
	return image.Detach();
}

void AdaptMonochromeGlyph(HBITMAP bitmap, bool formattingGlyph, ToolbarFactory::GlyphPalette palette)
{
	if(!palette.dark) return;
	DIBSECTION data = {};
	if(::GetObject(bitmap,sizeof(data),&data)!=sizeof(data) || !data.dsBm.bmBits || data.dsBm.bmBitsPixel!=32) return;
	auto* pixels = static_cast<DWORD*>(data.dsBm.bmBits);
	const int count = data.dsBm.bmWidth * abs(data.dsBmih.biHeight);
	int visible=0,dark=0;
	for(int i=0;i<count;++i) {
		const DWORD p=pixels[i];const unsigned a=p>>24;
		if(!a) continue;
		const unsigned r=((p>>16)&255)*255/a,g=((p>>8)&255)*255/a,b=(p&255)*255/a;
		if(!formattingGlyph && (std::max)({r,g,b})-(std::min)({r,g,b})>12) return; // Keep coloured artwork unchanged.
		++visible;if((std::max)({r,g,b})<96) ++dark;
	}
	// Flat, predominantly black glyphs need foreground adaptation. Shaded
	// grayscale artwork keeps its original highlights and appearance.
	if(!visible || (!formattingGlyph && dark*4<visible*3)) return;
	const COLORREF foreground=palette.foreground;
	for(int i=0;i<count;++i) {
		const DWORD alpha=pixels[i]>>24;
		pixels[i]=(alpha<<24)|((GetRValue(foreground)*alpha/255)<<16)|
			((GetGValue(foreground)*alpha/255)<<8)|(GetBValue(foreground)*alpha/255);
	}
}
void AdaptInlineImageBaseline(HBITMAP bitmap, ToolbarFactory::GlyphPalette palette)
{
	if(!palette.dark) return;
	DIBSECTION data = {};
	if(::GetObject(bitmap, sizeof(data), &data) != sizeof(data) || !data.dsBm.bmBits ||
		data.dsBm.bmBitsPixel != 32) return;

	// CreateAlphaBitmapCell writes top-down rows regardless of the reported height sign.
	const int height = data.dsBm.bmHeight;
	const int stride = data.dsBm.bmWidthBytes / static_cast<int>(sizeof(DWORD));
	auto* pixels = static_cast<DWORD*>(data.dsBm.bmBits);
	// The dark neutral underline begins below the coloured thumbnail.
	for(int y = 17 * height / 24; y < height; ++y) {
		for(int x = 0; x < data.dsBm.bmWidth; ++x) {
			DWORD& pixel = pixels[y * stride + x];
			const unsigned alpha = pixel >> 24;
			const unsigned red = (pixel >> 16) & 255;
			const unsigned green = (pixel >> 8) & 255;
			const unsigned blue = pixel & 255;
			const unsigned brightest = (std::max)({red, green, blue});
			const unsigned darkest = (std::min)({red, green, blue});
			if(!alpha || brightest * 255 > 48 * alpha || (brightest - darkest) * 255 > 10 * alpha) continue;

			pixel = (alpha << 24) |
				(((GetRValue(palette.foreground) * alpha + 127) / 255) << 16) |
				(((GetGValue(palette.foreground) * alpha + 127) / 255) << 8) |
				((GetBValue(palette.foreground) * alpha + 127) / 255);
		}
	}
}

struct ToolbarResourceData { WORD version; WORD width; WORD height; WORD itemCount; WORD* Items() { return reinterpret_cast<WORD*>(this + 1); } };

ToolbarResourceData* FindToolbarResource(UINT id)
{
	const HINSTANCE module = _Module.GetResourceInstance();
	const HRSRC resource = ::FindResource(module, MAKEINTRESOURCE(id), RT_TOOLBAR);
	const HGLOBAL data = resource ? ::LoadResource(module, resource) : nullptr;
	return data ? static_cast<ToolbarResourceData*>(::LockResource(data)) : nullptr;
}
BOOL CALLBACK SetDialogFontForToolbarChild(HWND window, LPARAM) { ::SendMessage(window, WM_SETFONT, reinterpret_cast<WPARAM>(UiMetrics::DialogFontForWindow(window)), TRUE); return TRUE; }

HBITMAP CreateAlphaBitmapCell(HBITMAP source, int cellSize, int cellIndex) { return ToolbarBitmapScaling::CreateAlphaBitmapCell(source, cellSize, cellIndex); }

HBITMAP ScaleAlphaBitmap(HBITMAP alpha, int sourceSize, int targetSize)
{
	if(alpha == NULL || sourceSize <= 0 || targetSize <= 0) return NULL;
	if(targetSize == sourceSize) return alpha;
	BITMAPINFO info = {}; info.bmiHeader.biSize = sizeof(info.bmiHeader); info.bmiHeader.biWidth = targetSize; info.bmiHeader.biHeight = -targetSize; info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32;
	DIBSECTION alphaInfo = {};
	if(::GetObject(alpha, sizeof(alphaInfo), &alphaInfo) != sizeof(alphaInfo) || alphaInfo.dsBm.bmBits == NULL || alphaInfo.dsBm.bmWidth != sourceSize || abs(alphaInfo.dsBmih.biHeight) != sourceSize) { ::DeleteObject(alpha); return NULL; }
	void* targetBits = NULL; HBITMAP scaled = ::CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &targetBits, NULL, 0);
	if(scaled == NULL || targetBits == NULL) { if(scaled) ::DeleteObject(scaled); ::DeleteObject(alpha); return NULL; }
	const DWORD* sourcePixels = static_cast<const DWORD*>(alphaInfo.dsBm.bmBits);
	DWORD* targetPixels = static_cast<DWORD*>(targetBits);
	// Interpolate premultiplied ARGB; StretchBlt would discard alpha and create a black halo.
	for(int y = 0; y < targetSize; ++y) for(int x = 0; x < targetSize; ++x)
	{
		const double sourceX = (static_cast<double>(x) + 0.5) * sourceSize / targetSize - 0.5;
		const double sourceY = (static_cast<double>(y) + 0.5) * sourceSize / targetSize - 0.5;
		const double clampedX = max(0.0, min(static_cast<double>(sourceSize - 1), sourceX));
		const double clampedY = max(0.0, min(static_cast<double>(sourceSize - 1), sourceY));
		const int left = static_cast<int>(floor(clampedX)), top = static_cast<int>(floor(clampedY));
		const int right = min(sourceSize - 1, left + 1), bottom = min(sourceSize - 1, top + 1);
		const double fx = clampedX - left, fy = clampedY - top;
		const DWORD samples[] = { sourcePixels[top * sourceSize + left], sourcePixels[top * sourceSize + right], sourcePixels[bottom * sourceSize + left], sourcePixels[bottom * sourceSize + right] };
		const double weights[] = { (1.0 - fx) * (1.0 - fy), fx * (1.0 - fy), (1.0 - fx) * fy, fx * fy };
		double a = 0.0, r = 0.0, g = 0.0, b = 0.0;
		for(int sample = 0; sample < 4; ++sample) { a += ((samples[sample] >> 24) & 0xFF) * weights[sample]; r += ((samples[sample] >> 16) & 0xFF) * weights[sample]; g += ((samples[sample] >> 8) & 0xFF) * weights[sample]; b += (samples[sample] & 0xFF) * weights[sample]; }
		const int alphaValue = max(0, min(255, static_cast<int>(a + 0.5)));
		if(alphaValue == 0) targetPixels[y * targetSize + x] = 0;
		else { const int red = max(0, min(alphaValue, static_cast<int>(r + 0.5))); const int green = max(0, min(alphaValue, static_cast<int>(g + 0.5))); const int blue = max(0, min(alphaValue, static_cast<int>(b + 0.5))); targetPixels[y * targetSize + x] = (static_cast<DWORD>(alphaValue) << 24) | (static_cast<DWORD>(red) << 16) | (static_cast<DWORD>(green) << 8) | static_cast<DWORD>(blue); }
	}
	::DeleteObject(alpha);
	return scaled;
}

HBITMAP ScaleLegacyToolbarAlphaBitmap(HBITMAP alpha, int sourceSize, int targetSize)
{
	if(alpha == NULL || sourceSize <= 0 || targetSize <= 0) return NULL;
	if(targetSize == sourceSize) return alpha;
	BITMAPINFO info = {}; info.bmiHeader.biSize = sizeof(info.bmiHeader); info.bmiHeader.biWidth = targetSize; info.bmiHeader.biHeight = -targetSize; info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32;
	DIBSECTION alphaInfo = {};
	if(::GetObject(alpha, sizeof(alphaInfo), &alphaInfo) != sizeof(alphaInfo) || alphaInfo.dsBm.bmBits == NULL || alphaInfo.dsBm.bmWidth != sourceSize || abs(alphaInfo.dsBmih.biHeight) != sourceSize) { ::DeleteObject(alpha); return NULL; }
	void* targetBits = NULL; HBITMAP scaled = ::CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &targetBits, NULL, 0);
	if(scaled == NULL || targetBits == NULL) { if(scaled) ::DeleteObject(scaled); ::DeleteObject(alpha); return NULL; }
	const DWORD* sourcePixels = static_cast<const DWORD*>(alphaInfo.dsBm.bmBits);
	DWORD* targetPixels = static_cast<DWORD*>(targetBits);
	::ZeroMemory(targetPixels, static_cast<size_t>(targetSize) * targetSize * sizeof(DWORD));
	// Toolbar.bmp was drawn for a binary magenta key. At fractional DPI retain
	// its original 24px glyph, centred in the larger button; this is the same
	// crisp geometry users saw before per-monitor scaling was introduced.
	if(targetSize < sourceSize * 2)
	{
		const int offset = (targetSize - sourceSize) / 2;
		for(int y = 0; y < sourceSize; ++y) for(int x = 0; x < sourceSize; ++x)
			targetPixels[(y + offset) * targetSize + x + offset] = sourcePixels[y * sourceSize + x];
	}
	else
	{
		// The 200% path is an exact integer enlargement. It intentionally keeps
		// alpha binary instead of inventing a broad semi-transparent edge band.
		for(int y = 0; y < targetSize; ++y) for(int x = 0; x < targetSize; ++x)
			targetPixels[y * targetSize + x] = sourcePixels[(y * sourceSize) / targetSize * sourceSize + (x * sourceSize) / targetSize];
	}
	::DeleteObject(alpha);
	return scaled;
}

HBITMAP FitScriptBitmap(HBITMAP bitmap, int sourceSize, int targetSize)
{
	if(sourceSize >= targetSize) return ToolbarFactory::CreateScaledAlphaBitmap(bitmap, sourceSize, targetSize);
	HBITMAP alpha = ToolbarFactory::CreateAlphaBitmap(bitmap, sourceSize, sourceSize);
	DIBSECTION source = {};
	if(!alpha || ::GetObject(alpha, sizeof(source), &source) != sizeof(source) || !source.dsBm.bmBits) {
		if(alpha) ::DeleteObject(alpha); return NULL;
	}
	BITMAPINFO info = {}; info.bmiHeader.biSize = sizeof(info.bmiHeader);
	info.bmiHeader.biWidth = targetSize; info.bmiHeader.biHeight = -targetSize;
	info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32;
	void* pixels = NULL;
	HBITMAP fitted = ::CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &pixels, NULL, 0);
	if(fitted && pixels) {
		memset(pixels, 0, static_cast<size_t>(targetSize) * targetSize * sizeof(DWORD));
		const int offset = (targetSize - sourceSize) / 2;
		for(int y = 0; y < sourceSize; ++y)
			memcpy(static_cast<DWORD*>(pixels) + (y + offset) * targetSize + offset,
				static_cast<const BYTE*>(source.dsBm.bmBits) + y * source.dsBm.bmWidthBytes, sourceSize * sizeof(DWORD));
	} else { if(fitted) ::DeleteObject(fitted); fitted = NULL; }
	::DeleteObject(alpha);
	return fitted;
}

HBITMAP FitRectScriptBitmap(HBITMAP bitmap, int sourceWidth, int sourceHeight, int targetSize)
{
	if(!bitmap || sourceWidth <= 0 || sourceHeight <= 0 || sourceWidth > 8192 || sourceHeight > 8192 || targetSize <= 0) return NULL;
	BITMAPINFO sourceInfo = {}; sourceInfo.bmiHeader.biSize = sizeof(sourceInfo.bmiHeader);
	sourceInfo.bmiHeader.biWidth = sourceWidth; sourceInfo.bmiHeader.biHeight = -sourceHeight;
	sourceInfo.bmiHeader.biPlanes = 1; sourceInfo.bmiHeader.biBitCount = 32; sourceInfo.bmiHeader.biCompression = BI_RGB;
	std::vector<DWORD> source(static_cast<size_t>(sourceWidth) * sourceHeight);
	HDC screen = ::GetDC(NULL);
	const int lines = screen ? ::GetDIBits(screen,bitmap,0,sourceHeight,source.data(),&sourceInfo,DIB_RGB_COLORS) : 0;
	if(screen) ::ReleaseDC(NULL,screen);
	if(lines != sourceHeight) return NULL;
	bool hasAlpha = false;
	for(const DWORD pixel : source) if(pixel & 0xff000000u) { hasAlpha = true; break; }
	BITMAPINFO targetInfo = {}; targetInfo.bmiHeader.biSize = sizeof(targetInfo.bmiHeader);
	targetInfo.bmiHeader.biWidth = targetSize; targetInfo.bmiHeader.biHeight = -targetSize;
	targetInfo.bmiHeader.biPlanes = 1; targetInfo.bmiHeader.biBitCount = 32; targetInfo.bmiHeader.biCompression = BI_RGB;
	void* bits = NULL; HBITMAP fitted = ::CreateDIBSection(NULL,&targetInfo,DIB_RGB_COLORS,&bits,NULL,0);
	if(!fitted || !bits) { if(fitted) ::DeleteObject(fitted); return NULL; }
	DWORD* target = static_cast<DWORD*>(bits);
	memset(target,0,static_cast<size_t>(targetSize)*targetSize*sizeof(DWORD));
	const int largest = (std::max)(sourceWidth, sourceHeight);
	const int width = largest > targetSize ? (std::max)(1, sourceWidth * targetSize / largest) : sourceWidth;
	const int height = largest > targetSize ? (std::max)(1, sourceHeight * targetSize / largest) : sourceHeight;
	const int left = (targetSize-width)/2, top = (targetSize-height)/2;
	for(int y=0; y<height; ++y) for(int x=0; x<width; ++x) {
		const DWORD pixel = source[static_cast<size_t>(y * sourceHeight / height)*sourceWidth + x * sourceWidth / width];
		const DWORD alpha = hasAlpha ? pixel >> 24 : 255;
		if(!alpha || (pixel & 0x00ffffffu) == 0x00ff00ffu) continue;
		target[(y+top)*targetSize+x+left] = (alpha << 24) | (pixel & 0x00ffffffu);
	}
	return fitted;
}
}

int ToolbarFactory::AddScriptToolbarImage(HIMAGELIST images, const CString& scriptPath, HICON fallbackIcon, HBITMAP bitmap, int targetSize)
{
	if(images == NULL || targetSize <= 0) return -1;
	CString iconPath(scriptPath);
	if(iconPath.Right(3).CompareNoCase(L".js") == 0) iconPath.Delete(iconPath.GetLength() - 3, 3);
	iconPath += L".ico";
	BITMAP bitmapInfo = {};
	const bool usableBitmap = bitmap != NULL && ::GetObject(bitmap, sizeof(bitmapInfo), &bitmapInfo) == sizeof(bitmapInfo) &&
		bitmapInfo.bmWidth > 0 && bitmapInfo.bmHeight > 0 && bitmapInfo.bmWidth <= 8192 && bitmapInfo.bmHeight <= 8192;
	auto addBitmap = [&]() {
		if(!usableBitmap) return -1;
		HBITMAP scaled = bitmapInfo.bmWidth == bitmapInfo.bmHeight ? FitScriptBitmap(bitmap, bitmapInfo.bmWidth, targetSize) :
			FitRectScriptBitmap(bitmap, bitmapInfo.bmWidth, bitmapInfo.bmHeight, targetSize);
		const int index = scaled != NULL ? ::ImageList_Add(images, scaled, NULL) : -1;
		if(scaled != NULL) ::DeleteObject(scaled);
		return index;
	};
	// Match the tree: a sufficiently large BMP sidecar takes precedence;
	// a smaller BMP yields to an ICO with a suitable larger frame.
	if(usableBitmap && bitmapInfo.bmWidth >= targetSize && bitmapInfo.bmHeight >= targetSize) {
		const int index = addBitmap();
		if(index >= 0) return index;
	}
	HICON source = static_cast<HICON>(::LoadImageW(NULL, iconPath, IMAGE_ICON, targetSize, targetSize, LR_LOADFROMFILE));
	if(source != NULL)
	{
		const int index = ::ImageList_AddIcon(images, source);
		::DestroyIcon(source);
		return index;
	}
	const int bitmapIndex = addBitmap();
	if(bitmapIndex >= 0) return bitmapIndex;
	SHFILEINFOW fileInfo = {};
	if(::SHGetFileInfoW(L"script.js", FILE_ATTRIBUTE_NORMAL, &fileInfo, sizeof(fileInfo), SHGFI_SYSICONINDEX | SHGFI_USEFILEATTRIBUTES))
	{
		IImageList* shellImages = NULL;
		if(SUCCEEDED(::SHGetImageList(targetSize > 32 ? SHIL_EXTRALARGE : SHIL_LARGE, IID_IImageList, reinterpret_cast<void**>(&shellImages))))
		{
			HICON shellIcon = NULL;
			const HRESULT result = shellImages->GetIcon(fileInfo.iIcon, ILD_TRANSPARENT, &shellIcon);
			shellImages->Release();
			if(SUCCEEDED(result) && shellIcon != NULL)
			{
				HICON normalized = static_cast<HICON>(::CopyImage(shellIcon, IMAGE_ICON, targetSize, targetSize, 0));
				::DestroyIcon(shellIcon);
				const int index = normalized != NULL ? ::ImageList_AddIcon(images, normalized) : -1;
				if(normalized != NULL) ::DestroyIcon(normalized);
				if(index >= 0) return index;
			}
		}
	}
	if(fallbackIcon == NULL) return -1;
	HICON normalized = static_cast<HICON>(::CopyImage(fallbackIcon, IMAGE_ICON, targetSize, targetSize, 0));
	const int index = normalized != NULL ? ::ImageList_AddIcon(images, normalized) : -1;
	if(normalized != NULL) ::DestroyIcon(normalized);
	return index;
}

bool ToolbarFactory::ImageListHasMaskPlane(HIMAGELIST imageList) { IMAGEINFO imageInfo = {}; return imageList != NULL && ::ImageList_GetImageInfo(imageList, 0, &imageInfo) != FALSE && imageInfo.hbmMask != NULL; }
void ToolbarFactory::SetDialogFontForToolbarRow(HWND window, bool includeChildren) { if(window == NULL) return; ::SendMessage(window, WM_SETFONT, reinterpret_cast<WPARAM>(UiMetrics::DialogFontForWindow(window)), TRUE); if(includeChildren) ::EnumChildWindows(window, SetDialogFontForToolbarChild, 0); }
void ToolbarFactory::AutoSizeToolbar(HWND window) { if(window != NULL) ::SendMessage(window, TB_AUTOSIZE, 0, 0); }

HWND ToolbarFactory::CreateCommandToolbarCtrl(HWND parent, CImageList& ownedImages, UINT toolbarResourceId, UINT dpi, DWORD style, UINT controlId, int baseImageSize)
{
	HINSTANCE module = _Module.GetResourceInstance(); HRSRC resource = ::FindResource(module, MAKEINTRESOURCE(toolbarResourceId), RT_TOOLBAR);
	HGLOBAL resourceData = resource != NULL ? ::LoadResource(module, resource) : NULL;
	ToolbarResourceData* toolbarData = resourceData != NULL ? static_cast<ToolbarResourceData*>(::LockResource(resourceData)) : NULL;
	if(toolbarData == NULL || toolbarData->version != 1 || toolbarData->width != toolbarData->height ||
		(toolbarData->width != 16 && toolbarData->width != 24)) return NULL;
	ATL::CTempBuffer<TBBUTTON, _WTL_STACK_ALLOC_THRESHOLD> buttonsBuffer; TBBUTTON* buttons = buttonsBuffer.Allocate(toolbarData->itemCount); if(buttons == NULL) return NULL;
	int standardImageCount = 0;
	for(int index = 0; index < toolbarData->itemCount; ++index) { TBBUTTON& button = buttons[index]; ::ZeroMemory(&button, sizeof(button)); const WORD commandId = toolbarData->Items()[index]; if(commandId != 0) { button.iBitmap = standardImageCount++; button.idCommand = commandId; button.fsState = TBSTATE_ENABLED; button.fsStyle = BTNS_BUTTON; } else { button.iBitmap = 8; button.fsStyle = BTNS_SEP; } }
	HWND window = ::CreateWindowEx(0, TOOLBARCLASSNAME, NULL, style, 0, 0, 100, 100, parent, (HMENU)LongToHandle(controlId), module, NULL); if(window == NULL) return NULL;
	::SendMessage(window, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
	if(!CreateCommandToolbarImages(ownedImages, toolbarResourceId, dpi, baseImageSize)) { ::DestroyWindow(window); return NULL; }
	if(!ApplyCommandToolbarMetrics(window, toolbarResourceId, dpi, baseImageSize)) { ownedImages.Destroy(); ::DestroyWindow(window); return NULL; }
    const HIMAGELIST previousImages = reinterpret_cast<HIMAGELIST>(::SendMessage(window, TB_SETIMAGELIST, 0, reinterpret_cast<LPARAM>(static_cast<HIMAGELIST>(ownedImages))));
	if(previousImages != NULL || ::SendMessage(window, TB_ADDBUTTONS, toolbarData->itemCount, reinterpret_cast<LPARAM>(buttons)) == FALSE) { ::SendMessage(window, TB_SETIMAGELIST, 0, 0); ownedImages.Destroy(); ::DestroyWindow(window); return NULL; }
	SetDialogFontForToolbarRow(window); AutoSizeToolbar(window);
	StartupTrace::Event(L"toolbar", L"TB210", L"command-toolbar ARGB image list created at current DPI without mask composition"); return window;
}

HBITMAP ToolbarFactory::CreateAlphaBitmap(HBITMAP source, int width, int height) { return width == height ? CreateAlphaBitmapCell(source, width, 0) : NULL; }
HBITMAP ToolbarFactory::CreateScaledAlphaBitmap(HBITMAP source, int sourceSize, int targetSize) { return ScaleAlphaBitmap(CreateAlphaBitmap(source, sourceSize, sourceSize), sourceSize, targetSize); }
HBITMAP ToolbarFactory::CreateScaledLegacyToolbarAlphaBitmap(HBITMAP source, int sourceSize, int targetSize) { return ScaleLegacyToolbarAlphaBitmap(CreateAlphaBitmap(source, sourceSize, sourceSize), sourceSize, targetSize); }

int ToolbarFactory::AddBitmapFromModule(CToolBarCtrl& toolbar, HINSTANCE module, UINT bitmapResourceId)
{
	HBITMAP source = static_cast<HBITMAP>(::LoadImage(module, MAKEINTRESOURCE(bitmapResourceId), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION));
	if(source == NULL) return -1;
	HBITMAP alpha = CreateAlphaBitmap(source, 24, 24); ::DeleteObject(source);
	if(alpha == NULL) return -1;
	const int imageIndex = ::ImageList_Add(toolbar.GetImageList(), alpha, NULL); ::DeleteObject(alpha); return imageIndex;
}

int ToolbarFactory::CommandToolbarImageSize(UINT dpi) { return UiMetrics::ScaleForDpi(24, dpi ? dpi : 96); }
int ToolbarFactory::CompactToolbarImageSize(UINT dpi) { return UiMetrics::ScaleForDpi(16, dpi ? dpi : 96); }

std::vector<UINT> ToolbarFactory::ToolbarImageCommands(UINT toolbarResourceId)
{
	std::vector<UINT> commands;
	const auto data = FindToolbarResource(toolbarResourceId);
	if(data && data->version == 1) {
		for(int index = 0; index < data->itemCount; ++index)
			if(data->Items()[index]) commands.push_back(data->Items()[index]);
	}
	return commands;
}

bool ToolbarFactory::DrawToolbarImage(HIMAGELIST images, int index, HDC dc, const RECT& rect, bool disabled)
{
	int width = 0, height = 0;
	if(!images || index < 0 || !::ImageList_GetIconSize(images, &width, &height)) return false;
	IMAGELISTDRAWPARAMS draw = {};
	draw.cbSize = sizeof(draw);
	draw.himl = images;
	draw.i = index;
	draw.hdcDst = dc;
	draw.x = rect.left + (rect.right - rect.left - width) / 2;
	draw.y = rect.top + (rect.bottom - rect.top - height) / 2;
	draw.cx = width;
	draw.cy = height;
	draw.rgbBk = CLR_NONE;
	draw.rgbFg = CLR_NONE;
	draw.fStyle = ILD_TRANSPARENT;
	draw.fState = disabled ? ILS_SATURATE : ILS_NORMAL;
	return ::ImageList_DrawIndirect(&draw) != FALSE;
}

bool ToolbarFactory::CreateCommandToolbarImages(CImageList& ownedImages, UINT toolbarResourceId, UINT dpi, int baseImageSize)
{
	return CreateCommandToolbarImages(ownedImages, toolbarResourceId, dpi, baseImageSize,
		{ThemeManager::IsDark() && !ThemeManager::IsHighContrast(), ThemeManager::TextColor()});
}

bool ToolbarFactory::CreateCommandToolbarImages(CImageList& ownedImages, UINT toolbarResourceId, UINT dpi,
	int baseImageSize, GlyphPalette glyphs)
{
	HINSTANCE module = _Module.GetResourceInstance();
	ToolbarResourceData* toolbarData = FindToolbarResource(toolbarResourceId);
	if(toolbarData == NULL || toolbarData->version != 1 || toolbarData->width != toolbarData->height ||
		(toolbarData->width != 16 && toolbarData->width != 24) ||
		(baseImageSize != 16 && baseImageSize != 24 && !((toolbarResourceId == IDR_SCRIPTS || toolbarResourceId == IDR_MAINFRAME) && (baseImageSize == 20 || baseImageSize == 32)))) return false;
	int standardImageCount = 0;
	for(int index = 0; index < toolbarData->itemCount; ++index) if(toolbarData->Items()[index] != 0) ++standardImageCount;
	const UINT effectiveDpi = dpi ? dpi : 96;
	const int imageSize = UiMetrics::ScaleForDpi(baseImageSize, effectiveDpi);
	const bool lastScriptHighResolution = toolbarResourceId == IDR_SCRIPTS;
	const bool documentTreeHighResolution = toolbarResourceId == IDR_DOCUMENT_TREE && baseImageSize == 24;
	const bool documentTreeNativeSize = documentTreeHighResolution && imageSize >= 24 && imageSize <= 48 && (imageSize - 24) % 6 == 0;
	int sourceSize = lastScriptHighResolution ? 48 : documentTreeHighResolution ? (documentTreeNativeSize ? imageSize : 48) : toolbarData->width;
	const UINT documentTreeResources[] = { IDR_DOCUMENT_TREE, IDB_DOCUMENT_TREE_30, IDB_DOCUMENT_TREE_36, IDB_DOCUMENT_TREE_42, IDB_DOCUMENT_TREE_HIRES };
	const UINT bitmapResourceId = lastScriptHighResolution ? IDB_LAST_SCRIPT_HIRES : documentTreeHighResolution
		? (documentTreeNativeSize ? documentTreeResources[(imageSize - 24) / 6] : IDB_DOCUMENT_TREE_HIRES) : toolbarResourceId;
	CBitmap source;
	const bool mainToolbar = toolbarResourceId == IDR_MAINFRAME;
	const bool classicMainToolbar = mainToolbar && effectiveDpi == 96 && baseImageSize == 24;
	if(mainToolbar && !classicMainToolbar)
	{
		const MainToolbarStrip strip = SelectMainToolbarStrip(imageSize);
		source.Attach(LoadMainToolbarStrip(module, strip));
		if(source) sourceSize = strip.cellSize;
	}
	if(!source)
		source.Attach(static_cast<HBITMAP>(::LoadImage(module, MAKEINTRESOURCE(bitmapResourceId), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION)));
	if(!source || !ownedImages.Create(imageSize, imageSize, ILC_COLOR32, standardImageCount + 8, 8)) return false;
	bool added = true;
	int commandSlot = 0;
	for(int index = 0; index < standardImageCount; ++index)
	{
		while(toolbarData->Items()[commandSlot] == 0) ++commandSlot;
		const WORD command = toolbarData->Items()[commandSlot++];
		HBITMAP alpha = CreateAlphaBitmapCell(source, sourceSize, index);
		const bool formattingGlyph = command == ID_EDIT_BOLD || command == ID_EDIT_ITALIC || command == ID_EDIT_STRIK ||
			command == ID_EDIT_SUP || command == ID_EDIT_SUB || command == ID_EDIT_CODE;
		if(mainToolbar && command == ID_STYLE_SUBTITLE) ThemeManager::AdaptSubtitleGlyph(alpha, glyphs.dark);
		if(mainToolbar && command == ID_EDIT_INS_INLINEIMAGE) AdaptInlineImageBaseline(alpha, glyphs);
		if(mainToolbar) AdaptMonochromeGlyph(alpha, formattingGlyph, glyphs);
		const bool areaCoverage = mainToolbar && (sourceSize > imageSize || formattingGlyph || command == ID_STYLE_SUBTITLE);
		HBITMAP scaled = lastScriptHighResolution || documentTreeHighResolution || mainToolbar
			? ToolbarBitmapScaling::ScaleHighResolutionAlphaBitmap(alpha, sourceSize, imageSize, areaCoverage)
			: sourceSize == 24 && baseImageSize == 24
			? ScaleLegacyToolbarAlphaBitmap(alpha, sourceSize, imageSize)
			: ScaleAlphaBitmap(alpha, sourceSize, imageSize);
		const int imageIndex = scaled != NULL ? ::ImageList_Add(static_cast<HIMAGELIST>(ownedImages), scaled, NULL) : -1;
		if(scaled != NULL) ::DeleteObject(scaled);
		if(imageIndex != index) { added = false; break; }
	}
	if(!added) { ownedImages.Destroy(); return false; }
	return true;
}

bool ToolbarFactory::ApplyCommandToolbarMetrics(HWND toolbar, UINT toolbarResourceId, UINT dpi, int baseImageSize)
{
	HINSTANCE module = _Module.GetResourceInstance(); HRSRC resource = ::FindResource(module, MAKEINTRESOURCE(toolbarResourceId), RT_TOOLBAR);
	HGLOBAL resourceData = resource != NULL ? ::LoadResource(module, resource) : NULL;
	ToolbarResourceData* toolbarData = resourceData != NULL ? static_cast<ToolbarResourceData*>(::LockResource(resourceData)) : NULL;
	if(toolbar == NULL || toolbarData == NULL) return false;
	const int imageSize = UiMetrics::ScaleForDpi(baseImageSize, dpi ? dpi : 96);
	if(!::SendMessage(toolbar, TB_SETBITMAPSIZE, 0, MAKELONG(imageSize, imageSize))) return false;
	const int buttonSize = UiMetrics::ScaleForDpi(baseImageSize + 7, dpi ? dpi : 96);
	if(!::SendMessage(toolbar, TB_SETBUTTONSIZE, 0, MAKELONG(buttonSize, buttonSize))) return false;
	AutoSizeToolbar(toolbar);
	return true;
}

int ToolbarFactory::AddBitmapFromModule(HIMAGELIST imageList, HINSTANCE module, UINT bitmapResourceId, int imageSize)
{
	HBITMAP source = static_cast<HBITMAP>(::LoadImage(module, MAKEINTRESOURCE(bitmapResourceId), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION));
	if(source == NULL || imageList == NULL) return -1;
	HBITMAP scaled = CreateScaledAlphaBitmap(source, 24, imageSize); ::DeleteObject(source);
	if(scaled == NULL) return -1;
	const int imageIndex = ::ImageList_Add(imageList, scaled, NULL); ::DeleteObject(scaled); return imageIndex;
}
