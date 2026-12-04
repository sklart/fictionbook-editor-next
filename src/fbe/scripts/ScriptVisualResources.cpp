#include "stdafx.h"
#include "ScriptVisualResources.h"
#include "ScriptMenuBitmap.h"

namespace FbeScripts
{

void VisualResource::SetMenuBitmapSize(int size)
{
	if(menuBitmap && menuBitmapSize == size) return;
	WTL::CIcon source;
	if(!iconFile.IsEmpty() && (!bitmap || size != 16))
		source.Attach(static_cast<HICON>(::LoadImage(NULL, iconFile, IMAGE_ICON, size, size, LR_LOADFROMFILE)));
	if(source.IsNull() && bitmap)
	{
		// The first cell uses the same transparency key as the WTL menu.
		WTL::CImageListManaged images;
		if(images.Create(16, 16, ILC_COLOR32 | ILC_MASK, 1, 1))
		{
			const int index = images.Add(bitmap, RGB(192, 192, 192));
			if(index >= 0)
			{
				WTL::CIcon original(images.GetIcon(index, ILD_TRANSPARENT));
				if(!original.IsNull())
					source.Attach(static_cast<HICON>(::CopyImage(original, IMAGE_ICON, size, size, 0)));
			}
		}
	}
	if(source.IsNull() && icon)
		source.Attach(static_cast<HICON>(::CopyImage(icon, IMAGE_ICON, size, size, 0)));
	HBITMAP replacement = Detail::CreateMenuBitmap(source, size);
	if(replacement)
	{
		if(menuBitmap) ::DeleteObject(menuBitmap);
		menuBitmap = replacement;
		menuBitmapSize = size;
	}
}

VisualResource VisualResources::Load(const CString& directory, const CString& baseName, bool folder, int menuSize)
{
	VisualResource result;
	const CString base = directory + baseName;
	const CString bitmapPath = base + L".bmp";
	const DWORD bitmapAttributes = ::GetFileAttributes(bitmapPath);
	if (bitmapAttributes != INVALID_FILE_ATTRIBUTES && (bitmapAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
		result.bitmap = static_cast<HBITMAP>(::LoadImage(NULL, bitmapPath, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION));
	const CString iconPath = base + L".ico";
	const DWORD iconAttributes = ::GetFileAttributes(iconPath);
	if (iconAttributes != INVALID_FILE_ATTRIBUTES && (iconAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
		result.iconFile = iconPath;
	if (result.bitmap == NULL)
	{
		if (!result.iconFile.IsEmpty())
			result.icon = static_cast<HICON>(::LoadImage(NULL, result.iconFile, IMAGE_ICON, 0, 0, LR_LOADFROMFILE));
		if(result.icon == NULL)
		{
			WTL::CIcon& fallback = folder ? m_folderIcon : m_scriptIcon;
			if(fallback.IsNull()) {
				SHFILEINFOW info = {};
				const DWORD attributes = folder ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
				::SHGetFileInfo(folder ? L"folder" : L"script.js", attributes, &info, sizeof(info),
					SHGFI_ICON | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES);
				fallback.Attach(info.hIcon);
			}
			if(!fallback.IsNull()) result.icon = ::CopyIcon(fallback);
		}
	}
	result.SetMenuBitmapSize(menuSize);
	return result;
}
}
