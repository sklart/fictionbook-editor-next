#include "stdafx.h"
#include <gl/gl.h>
#include <algorithm>
#include <cmath>
#include <vector>
#include "AboutSceneOverlay.h"
#include "UiMetrics.h"

namespace
{
	int PowerOfTwo(int minimum)
	{
		int result = 1;
		while (result < minimum) result *= 2;
		return result;
	}

	int BottomMargin(int height, UINT dpi)
	{
		return std::clamp(UiMetrics::ScaleForDpi(10, dpi), 4, (std::max)(4, height/8));
	}
}

bool AboutScene::Overlay::Update(HDC dc, int width, int height, UINT dpi,
	const std::wstring& text, bool greeting)
{
	contentWidth = contentHeight = 0;
	const int margin = std::clamp(width / 22, 4, 10);
	const int availableWidth = (std::min)(width - margin, 620);
	const int availableHeight = (std::min)(height - BottomMargin(height, dpi) - 2, 500);
	if (availableWidth < 16 || availableHeight < 16) return false;
	const int padding = std::clamp(availableWidth / 24, 3, 10);
	const int innerWidth = availableWidth - 2*padding;
	const UINT layout = DT_WORDBREAK | DT_NOPREFIX | (greeting ? DT_CENTER : DT_LEFT);

	HDC memory = CreateCompatibleDC(dc);
	if (!memory) return false;
	HFONT font = nullptr;
	HGDIOBJ oldFont = nullptr;
	RECT bounds{};
	const int initialSize = std::clamp(UiMetrics::ScaleForDpi(greeting ? 22 : 14, dpi), 10, 48);
	for (int size = initialSize; size >= 8; --size)
	{
		font = CreateFontW(-size, 0, 0, 0, greeting ? FW_SEMIBOLD : FW_NORMAL,
			FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
			CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
		if (!font) break;
		oldFont = SelectObject(memory, font);
		if (oldFont && oldFont != HGDI_ERROR)
		{
			bounds = {0, 0, innerWidth, 0};
			DrawTextW(memory, text.c_str(), static_cast<int>(text.size()), &bounds, layout | DT_CALCRECT);
			if (bounds.right <= innerWidth && bounds.bottom + 2*padding <= availableHeight)
				break;
			SelectObject(memory, oldFont);
		}
		DeleteObject(font);
		font = nullptr;
	}
	bool uploaded = false;
	if (font)
	{
		const int w = (std::min)(availableWidth, static_cast<int>(bounds.right) + 2*padding + 2);
		const int h = bounds.bottom + 2*padding;
		textureWidth = PowerOfTwo(w);
		textureHeight = PowerOfTwo(h);
		BITMAPINFO info{};
		info.bmiHeader.biSize = sizeof(info.bmiHeader);
		info.bmiHeader.biWidth = textureWidth;
		info.bmiHeader.biHeight = -textureHeight;
		info.bmiHeader.biPlanes = 1;
		info.bmiHeader.biBitCount = 32;
		info.bmiHeader.biCompression = BI_RGB;
		void* pixels = nullptr;
		HBITMAP dib = CreateDIBSection(memory, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
		if (dib)
		{
			const HGDIOBJ oldBitmap = SelectObject(memory, dib);
			if (oldBitmap && oldBitmap != HGDI_ERROR)
			{
				auto* rgba = static_cast<unsigned char*>(pixels);
				const size_t length = static_cast<size_t>(textureWidth)*textureHeight*4;
				ZeroMemory(rgba, length);
				SetBkMode(memory, TRANSPARENT);
				SetTextColor(memory, RGB(255, 255, 255));
				RECT textRect{padding, padding, w - padding, h - padding};
				DrawTextW(memory, text.c_str(), static_cast<int>(text.size()), &textRect, layout);
				GdiFlush();
				std::vector<unsigned char> mask(length / 4);
				for (size_t i = 0; i < mask.size(); ++i) mask[i] = rgba[i*4];
				const float radius = width < 160 ? 1.0f : std::clamp(1.3f*dpi/96.0f, 1.3f, 2.4f);
				const int reach = static_cast<int>(std::ceil(radius));
				float coverage[7][7]{};
				for (int dy = -reach; dy <= reach; ++dy)
					for (int dx = -reach; dx <= reach; ++dx)
						coverage[dy + 3][dx + 3] = std::clamp(radius + 0.5f - std::hypot(float(dx), float(dy)), 0.0f, 1.0f);
				for (int y = 0; y < h; ++y)
				{
					for (int x = 0; x < w; ++x)
					{
						const size_t index = static_cast<size_t>(y)*textureWidth + x;
						const float fill = mask[index] / 255.0f;
						float edge = 0.0f;
						if (fill < 1.0f)
						{
							for (int sampleY = (std::max)(0, y - reach); sampleY <= (std::min)(h - 1, y + reach); ++sampleY)
								for (int sampleX = (std::max)(0, x - reach); sampleX <= (std::min)(w - 1, x + reach); ++sampleX)
									edge = (std::max)(edge, mask[static_cast<size_t>(sampleY)*textureWidth + sampleX] *
										coverage[sampleY - y + 3][sampleX - x + 3]);
						}
						const float stroke = (1.0f - fill)*0.74f*edge;
						// Store premultiplied RGBA so the fill and outline fade together.
						rgba[index*4] = static_cast<unsigned char>(fill*255.0f + stroke*0.06f);
						rgba[index*4 + 1] = static_cast<unsigned char>(fill*232.05f + stroke*0.095f);
						rgba[index*4 + 2] = static_cast<unsigned char>(fill*(greeting ? 178.5f : 204.0f) + stroke*0.15f);
						rgba[index*4 + 3] = static_cast<unsigned char>(fill*255.0f + stroke);
					}
				}
				if (!texture) glGenTextures(1, &texture);
				if (texture)
				{
					glBindTexture(GL_TEXTURE_2D, texture);
					glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
					glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
					glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, textureWidth, textureHeight,
						0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
					uploaded = glGetError() == GL_NO_ERROR;
				}
				SelectObject(memory, oldBitmap);
			}
			DeleteObject(dib);
		}
		SelectObject(memory, oldFont);
		DeleteObject(font);
		if (uploaded)
		{
			contentWidth = w;
			contentHeight = h;
		}
	}
	DeleteDC(memory);
	return uploaded;
}

void AboutScene::Overlay::Draw(HWND window, HDC dc, int width, int height, const std::wstring& text,
	float opacity, bool greeting)
{
	if (opacity <= 0.0f || text.empty()) return;
	const UINT dpi = UiMetrics::DpiForWindow(window);
	glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_CURRENT_BIT | GL_TEXTURE_BIT | GL_POLYGON_BIT);
	if (clientWidth != width || clientHeight != height || cachedDpi != dpi || cachedText != text || centered != greeting)
	{
		Update(dc, width, height, dpi, text, greeting);
		clientWidth = width;
		clientHeight = height;
		cachedDpi = dpi;
		centered = greeting;
		cachedText = text;
	}
	if (contentWidth == 0)
	{
		glPopAttrib();
		return;
	}
	glDisable(GL_LIGHTING);
	glDisable(GL_CULL_FACE);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_ALPHA_TEST);
	glEnable(GL_BLEND);
	glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glMatrixMode(GL_PROJECTION);
	glPushMatrix();
	glLoadIdentity();
	glOrtho(0, width, height, 0, -1, 1);
	glMatrixMode(GL_MODELVIEW);
	glPushMatrix();
	glLoadIdentity();

	const auto x = static_cast<GLfloat>((width - contentWidth) / 2);
	const auto y = static_cast<GLfloat>(height - contentHeight - BottomMargin(height, dpi));
	const auto right = x + contentWidth;
	const auto bottom = y + contentHeight;
	glEnable(GL_TEXTURE_2D);
	glBindTexture(GL_TEXTURE_2D, texture);
	glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
	const float u = static_cast<float>(contentWidth)/textureWidth;
	const float v = static_cast<float>(contentHeight)/textureHeight;
	glColor4f(opacity, opacity, opacity, opacity);
	glBegin(GL_QUADS);
	glTexCoord2f(0, 0); glVertex2f(x, y);
	glTexCoord2f(u, 0); glVertex2f(right, y);
	glTexCoord2f(u, v); glVertex2f(right, bottom);
	glTexCoord2f(0, v); glVertex2f(x, bottom);
	glEnd();
	glPopMatrix();
	glMatrixMode(GL_PROJECTION);
	glPopMatrix();
	glMatrixMode(GL_MODELVIEW);
	glPopAttrib();
}

void AboutScene::Overlay::Release()
{
	if (texture) glDeleteTextures(1, &texture);
	Forget();
}

void AboutScene::Overlay::Forget()
{
	texture = 0;
	clientWidth = clientHeight = 0;
	cachedDpi = 0;
	contentWidth = contentHeight = 0;
	cachedText.clear();
}
