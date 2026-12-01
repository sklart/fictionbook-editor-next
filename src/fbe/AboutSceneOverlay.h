#pragma once

#include <string>

namespace AboutScene
{
	class Overlay
	{
	public:
		void Draw(HWND window, HDC dc, int width, int height, const std::wstring& text,
			float opacity, bool greeting);
		void Release();
		void Forget();
	private:
		bool Update(HDC dc, int width, int height, UINT dpi, const std::wstring& text, bool greeting);
		GLuint texture = 0;
		int clientWidth = 0, clientHeight = 0;
		UINT cachedDpi = 0;
		int contentWidth = 0, contentHeight = 0;
		int textureWidth = 0, textureHeight = 0;
		std::wstring cachedText;
		bool centered = false;
	};
}
