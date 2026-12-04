#pragma once

namespace FbeScripts
{
struct VisualResource
{
	HBITMAP bitmap;
	HICON icon;
	HBITMAP menuBitmap;
	CString iconFile;
	UINT menuCommand = 0;
	int menuBitmapSize = 0;
	VisualResource() : bitmap(NULL), icon(NULL), menuBitmap(NULL) {}
	VisualResource(const VisualResource&) = delete;
	VisualResource& operator=(const VisualResource&) = delete;
	VisualResource(VisualResource&& other) : VisualResource() { *this = std::move(other); }
	VisualResource& operator=(VisualResource&& other)
	{
		if(this != &other)
		{
			Reset();
			std::swap(bitmap, other.bitmap);
			std::swap(icon, other.icon);
			std::swap(menuBitmap, other.menuBitmap);
			iconFile = std::move(other.iconFile);
			menuCommand = other.menuCommand;
			menuBitmapSize = other.menuBitmapSize;
		}
		return *this;
	}
	~VisualResource() { Reset(); }
	void Reset() { if (bitmap != NULL) ::DeleteObject(bitmap); if (icon != NULL) ::DestroyIcon(icon); if (menuBitmap != NULL) ::DeleteObject(menuBitmap); bitmap = NULL; icon = NULL; menuBitmap = NULL; }
	HBITMAP NativeMenuBitmap() const { return menuBitmap != NULL ? menuBitmap : bitmap; }
	void SetMenuBitmapSize(int size);
};

class VisualResources
{
public:
	VisualResource Load(const CString& directory, const CString& baseName, bool folder, int menuSize);

private:
	WTL::CIcon m_folderIcon;
	WTL::CIcon m_scriptIcon;
};
}
