#include "stdafx.h"
#include "GLLogo.h"
#include "AboutSceneMath.h"
#include "RuntimeLocalization.h"
#include "../common/DeploymentContext.h"
#include <memory>
#include <type_traits>
#include <windowsx.h>
#undef SubclassWindow

namespace
{
class CurrentContext
{
public:
	CurrentContext(HDC dc, HGLRC context)
		: oldDC(wglGetCurrentDC()), oldContext(wglGetCurrentContext()),
		  changed(oldDC != dc || oldContext != context),
		  current(context && (!changed || wglMakeCurrent(dc, context))) {}
	~CurrentContext()
	{
		if (current && changed && !wglMakeCurrent(oldDC, oldContext))
			wglMakeCurrent(nullptr, nullptr);
	}
	explicit operator bool() const { return current; }
private:
	HDC oldDC;
	HGLRC oldContext;
	bool changed;
	bool current;
};

constexpr GLfloat FloorY = -2.3f;

bool InjectFailure(const wchar_t* stage)
{
	wchar_t value[32]{};
	const DWORD length = GetEnvironmentVariableW(L"FBE_ABOUT_TEST_FAILURE", value, _countof(value));
	return length && length < _countof(value) && wcscmp(value, stage) == 0;
}

bool CopyFrameToFront(int width, int height)
{
	glPushAttrib(GL_ENABLE_BIT | GL_PIXEL_MODE_BIT | GL_COLOR_BUFFER_BIT | GL_CURRENT_BIT);
	// CopyPixels passes the color through the fragment pipeline.
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_BLEND);
	glDisable(GL_ALPHA_TEST);
	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_CLIP_PLANE0);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_COLOR_LOGIC_OP);
	glReadBuffer(GL_BACK);
	glDrawBuffer(GL_FRONT);
	glMatrixMode(GL_PROJECTION);
	glPushMatrix();
	glLoadIdentity();
	glMatrixMode(GL_MODELVIEW);
	glPushMatrix();
	glLoadIdentity();
	glRasterPos2i(-1, -1);
	glCopyPixels(0, 0, width, height, GL_COLOR);
	glPopMatrix();
	glMatrixMode(GL_PROJECTION);
	glPopMatrix();
	glMatrixMode(GL_MODELVIEW);
	glPopAttrib();
	glFlush();
	return glGetError() == GL_NO_ERROR;
}

void SaveTestFrame(unsigned frame, int width, int height)
{
	wchar_t directory[512]{};
	const auto length = GetEnvironmentVariableW(L"FBE_ABOUT_TEST_CAPTURE", directory, _countof(directory));
	if (!length || length >= _countof(directory) || width > 4096 || height > 4096) return;
	try
	{
		const size_t stride = static_cast<size_t>(width)*3;
		std::vector<GLubyte> rgb(stride*height);
		glPushAttrib(GL_PIXEL_MODE_BIT);
		glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
		glPixelStorei(GL_PACK_ALIGNMENT, 1);
		glReadBuffer(GL_BACK);
		glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, rgb.data());
		glPopClientAttrib();
		glPopAttrib();
		if (glGetError() != GL_NO_ERROR) return;
		CString path;
		path.Format(L"%s\\frame-%03u.ppm", directory, frame);
		FILE* file = nullptr;
		if (_wfopen_s(&file, path, L"wb") != 0) return;
		std::fprintf(file, "P6\n%d %d\n255\n", width, height);
		for (int y = height - 1; y >= 0; --y)
			std::fwrite(rgb.data() + static_cast<size_t>(y)*stride, 1, stride, file);
		std::fclose(file);
	}
	catch (const std::bad_alloc&) {}
}

bool DesktopCompositionEnabled()
{
	const HMODULE dwm = LoadLibraryExW(L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
	if (!dwm) return false;
	using QueryComposition = HRESULT (WINAPI*)(BOOL*);
	const auto query = reinterpret_cast<QueryComposition>(GetProcAddress(dwm, "DwmIsCompositionEnabled"));
	BOOL enabled = FALSE;
	const bool active = query && SUCCEEDED(query(&enabled)) && enabled;
	FreeLibrary(dwm);
	return active;
}

AboutScene::Season CurrentSeason()
{
	SYSTEMTIME date{};
	GetLocalTime(&date);
	wchar_t value[11]{};
	if (GetEnvironmentVariableW(L"FBE_ABOUT_TEST_DATE", value, _countof(value)) == 10)
	{
		SYSTEMTIME replacement{};
		FILETIME check{};
		if (swscanf_s(value, L"%4hu-%2hu-%2hu", &replacement.wYear, &replacement.wMonth,
			&replacement.wDay) == 3 && SystemTimeToFileTime(&replacement, &check))
			date = replacement;
	}
	return AboutScene::ForDate(date.wMonth, date.wDay);
}
}

GLfloat LightAmbient[]	=	{ 0.3f, 0.3f, 0.3f, 1.0f };
GLfloat LightDiffuse[]	=	{ 0.6f, 0.6f, 0.6f, 1.0f };
GLfloat LightSpecular[] =	{ 1.0f, 1.0f, 1.0f, 1.0f };
GLfloat LightPosition[] =	{ 0.0f, 9.0f, -3.0f, 1.0f};
GLfloat LogoColor[4]	=	{ 1.0f, 1.0f, 1.0f, 1.0f };
// World-space plane shared by the floor, shadow and reflection.
GLfloat Plane[4]		=	{ 0, 1, 0, -FloorY};

// Decode the embedded PNGs into bottom-up BGR DIBs for the OpenGL upload.
bool CGLLogoView::LoadTextures()
{
	const int resources[] = {IDB_CENTER, IDB_ORANGE, IDB_GREEN, IDB_XML, IDB_DOC,
		IDB_HTML, IDB_OTHER, IDB_PRC, IDB_TEXT};
	static_assert(_countof(resources) == _countof(texture));
	const HMODULE module = GetModuleHandleW(nullptr);
	CImage bitmap;
	glGenTextures(_countof(texture), texture);
	for (size_t i = 0; i < _countof(texture); ++i)
	{
		const HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(resources[i]), RT_RCDATA);
		if (!resource) return false;
		const auto* bytes = static_cast<const BYTE*>(LockResource(LoadResource(module, resource)));
		const DWORD size = SizeofResource(module, resource);
		if (!bytes || !size) return false;
		CComPtr<IStream> stream;
		stream.Attach(SHCreateMemStream(bytes, size));
		if (!stream || FAILED(bitmap.Load(stream))) return false;
		BITMAP data{};
		bool loaded = texture[i] && GetObjectW(bitmap, sizeof(data), &data) == sizeof(data) &&
			data.bmBits && data.bmBitsPixel == 24 && data.bmWidth > 0 && data.bmHeight > 0;
		if (loaded)
		{
			glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
			glBindTexture(GL_TEXTURE_2D, texture[i]);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
			loaded = gluBuild2DMipmaps(GL_TEXTURE_2D, GL_RGB, data.bmWidth, data.bmHeight,
				GL_BGR_EXT, GL_UNSIGNED_BYTE, data.bmBits) == 0;
		}
		if (!loaded || glGetError() != GL_NO_ERROR) return false;
		bitmap.Destroy();
	}
	return true;
}

// Resize And Initialize The GL Window
void CGLLogoView::ResizeScene(GLsizei width, GLsizei height)
{
	if (width < 1 || height < 1) return;
	glViewport(0,0,width,height);

	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();
	// Calculate The Aspect Ratio Of The Window
	const auto aspect = static_cast<GLfloat>(width)/height;
	const auto fov = 2.0 * std::atan(0.41421356237 / (std::min)(1.0f, aspect)) * 57.295779513;
	gluPerspective(fov, aspect, 0.1, 100.0);

	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();
}

// All Setup For OpenGL Goes Here
bool CGLLogoView::InitGL()
{
	if (!LoadTextures()) return false;

	// what color to clear to in color buffer
	glClearColor(1.0, 1.0, 1.0, 1.0);

    // Cull backs of polygons
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glEnable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);

	glEnable(GL_LINE_SMOOTH);
	glShadeModel(GL_SMOOTH);							// Enable smooth shading
	glHint(GL_LINE_SMOOTH_HINT, GL_DONT_CARE);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

	// Enable a single OpenGL light.
	glLightfv(GL_LIGHT0, GL_DIFFUSE, LightDiffuse);
	glLightfv(GL_LIGHT0, GL_SPECULAR, LightSpecular);
	glLightfv(GL_LIGHT0, GL_AMBIENT, LightAmbient);
	glLightfv(GL_LIGHT0, GL_SPECULAR, LightSpecular);

	glEnable(GL_LIGHTING);
	glEnable(GL_LIGHT0);

	glEnable(GL_TEXTURE_2D);
	glTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);

	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); 

    quadric=gluNewQuadric();
    if (!quadric) return false;
    gluQuadricNormals(quadric, GLU_SMOOTH);
    gluQuadricTexture(quadric, GL_TRUE);

	AboutScene::ShadowMatrix(fShadowMatrix, LightPosition, Plane);
	CreateLogo();
	floorLists = glGenLists(2);
	if (!logo || !floorLists) return false;
	for (GLuint checker = 0; checker <= 1; ++checker)
	{
		glNewList(floorLists + checker, GL_COMPILE);
		DrawFloor(checker != 0);
		glEndList();
	}
	return glGetError() == GL_NO_ERROR && !InjectFailure(L"classic");
}

void CGLLogoView::CreateLogo()
{
	GLfloat angle[] = {45.0f, 90.0f, 90.0f};
	GLfloat axis[][3] =  {{0, 0, 1},{0, 1, 0},{1, 0, 0}};

	logo = glGenLists(1);
	if (!logo) return;
	glNewList(logo, GL_COMPILE);

		glMaterialfv(GL_FRONT, GL_SPECULAR, LogoColor);
		glMaterialfv(GL_FRONT, GL_AMBIENT_AND_DIFFUSE, LogoColor);
		glMaterialf(GL_FRONT, GL_SHININESS, 128.0); 

		// draw main sphere
		glPushMatrix();
		glRotatef(90.0f,1.0f,0.0f,0.0f);
		glRotatef(-5.0f,0.0f,0.0f,1.0f);
		glBindTexture(GL_TEXTURE_2D, texture[CENTER]);
		gluSphere(quadric, 0.8f, 32, 32);
		glPopMatrix();

		GLfloat	dz=0.0f;
		for (int i=0; i<3; i++)
		{
			// draw left cylinder with sphere
			glPushMatrix();
				glTranslatef(0.0f, -0.75f, 0.0f);
				glRotatef(90.0f,1.0f,0.0f,0.0f);
				glBindTexture(GL_TEXTURE_2D, texture[ORANGE]);
				gluCylinder(quadric, 0.2f, 0.2f, 1.0f, 32, 1);

				glTranslatef(0.0f, 0.0f, 1.45f);
				glRotatef(-angle[i],axis[i][0],axis[i][1],axis[i][2]);
				glBindTexture(GL_TEXTURE_2D, texture[i*2+3]);
				gluSphere(quadric, 0.5f, 32, 32);
			glPopMatrix();

			glPushMatrix();
				glTranslatef(0.0f, 0.75f, 0.0f);
				glRotatef(-90.0f,1.0f,0.0f,0.0f);
				if (i==2) 
				{
					glBindTexture(GL_TEXTURE_2D, texture[GREEN]);
					dz = 0.8f;
				}
				else glBindTexture(GL_TEXTURE_2D, texture[ORANGE]);
				gluCylinder(quadric, 0.2f, 0.2f, 1.0f+dz, 32, 1);

				glTranslatef(0.0f, 0.0f, 1.45f+dz);
				glRotatef(angle[i],axis[i][0],axis[i][1],axis[i][2]);
				glBindTexture(GL_TEXTURE_2D, texture[i*2+4]);
				gluSphere(quadric, 0.5f, 32, 32);
			glPopMatrix();

			glRotatef(120.0f,1.0f,1.0f,1.0f);				// rotate for next axe
		}
	glEndList();
}

void CGLLogoView::DrawFloor(bool checker)
{
    GLfloat fExtent = 40.0f;
    GLfloat fStep = 2.0f;
    GLfloat fColor;
    GLfloat iStrip, iRun;
    GLint iBounce = 0;

	glShadeModel(GL_FLAT);
	glDisable(GL_TEXTURE_2D);

	for(iStrip = -fExtent; iStrip <= fExtent; iStrip += fStep)
	{
		glBegin(GL_TRIANGLE_STRIP);
			for(iRun = fExtent; iRun >= -fExtent; iRun -= fStep)
			{
				fColor = checker && (iBounce % 2) == 0 ? 0.0f : 1.0f;
				glColor4f(fColor, fColor, fColor, 0.7f);
				glVertex3f(iStrip, FloorY, iRun);
				glVertex3f(iStrip + fStep, FloorY, iRun);
				iBounce++;
			}
		glEnd();
	}
	glEnable(GL_TEXTURE_2D);
	glShadeModel(GL_SMOOTH);
}


void CGLLogoView::DrawGLScene()
{
	glPolygonMode(GL_FRONT_AND_BACK, bWireFrame ? GL_LINE : GL_FILL);

	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	glLoadIdentity();
	gluLookAt(0,y,z, 0,0,0, 0,1,0);

	glFrontFace(GL_CCW);
	if (bReflection)
	{
		glPushMatrix();
			// Move light under floor to light the "reflected" world
			const GLfloat reflectedLight[] = { LightPosition[0],
				2*FloorY - LightPosition[1], LightPosition[2], LightPosition[3] };
			glLightfv(GL_LIGHT0, GL_POSITION, reflectedLight);

			// Geometry is mirrored, swap orientation
			glFrontFace(GL_CW);
			// Only the portion above the floor has a visible reflected counterpart.
			const GLdouble belowFloor[] = {0, -1, 0, FloorY};
			glClipPlane(GL_CLIP_PLANE0, belowFloor);
			glEnable(GL_CLIP_PLANE0);
			glScalef(1.0f, -1.0f, 1.0f);
			glTranslatef(0.0f, -2*FloorY + 1.0f, 0.0f);
			glRotatef(xrot,1,0,0);
			glRotatef(yrot,0,1,0);
			glRotatef(zrot,0,0,1);
			if (bCrystallize) { glLogicOp(glColorOp); glEnable(GL_COLOR_LOGIC_OP); }
			glCallList(logo);
			if (bCrystallize) { glLogicOp(GL_CLEAR); glDisable(GL_COLOR_LOGIC_OP); }
			glDisable(GL_CLIP_PLANE0);
			glFrontFace(GL_CCW);

		glPopMatrix();
	}

	// Draw the ground transparently over the reflection
	glDisable(GL_LIGHTING);
	glCallList(floorLists + (bFloor ? 1u : 0u));
	glEnable(GL_LIGHTING);

	// draw the shadow
	if (bShadow)
	{
		glPushMatrix();
			glColor4f(0.3f, 0.3f, 0.3f, 1.0f);
			glDisable(GL_TEXTURE_2D);
			glDisable(GL_LIGHTING);
			glDepthMask(GL_FALSE);
			glEnable(GL_POLYGON_OFFSET_FILL);
			glPolygonOffset(-1.0f, -1.0f);
			glMultMatrixf(fShadowMatrix);
			glTranslatef(0.0f, 1.0f, 0.0f);
			glRotatef(xrot,1,0,0);
			glRotatef(yrot,0,1,0);
			glRotatef(zrot,0,0,1);
			glCallList(logo);

			glEnable(GL_TEXTURE_2D);
			glDisable(GL_POLYGON_OFFSET_FILL);
			glDepthMask(GL_TRUE);
			glEnable(GL_LIGHTING);
		glPopMatrix();
	}

	// Restore correct lighting and draw the world correctly
	glLightfv(GL_LIGHT0, GL_POSITION, LightPosition);

	// draw object
	glPushMatrix();
		if (bCrystallize) { glLogicOp(glColorOp); glEnable(GL_COLOR_LOGIC_OP); }
		glTranslatef(0.0f,1.0f, 0.0f);
		glRotatef(xrot,1,0,0);
		glRotatef(yrot,0,1,0);
		glRotatef(zrot,0,0,1);
		glCallList(logo);
		if (bCrystallize) { glLogicOp(GL_CLEAR); glDisable(GL_COLOR_LOGIC_OP); }
	glPopMatrix();

}

void CGLLogoView::RefreshHelp()
{
	if (m_winter)
	{
		m_help = FbeLoadRuntimeStringByKey(L"fbe.about.scene.winter_help",
			L"Drag: orbit\nRight drag: pan\nWheel: zoom\nArrows: orbit · Home: reset\nSpace: auto orbit · H: snow\nN: scene · I: help\nDouble-click: expand").GetString();
		return;
	}

	m_help = FbeLoadRuntimeStringByKey(L"fbe.about.scene.classic_help",
		L"Drag or arrows: rotate\nWheel: zoom · Home/End: height\nPgUp/PgDn: roll · Space: stop\nC: crystallize · N: scene · I: help\nDouble-click: expand").GetString();
	const auto on = FbeLoadRuntimeStringByKey(L"fbe.about.scene.on", L"on");
	const auto off = FbeLoadRuntimeStringByKey(L"fbe.about.scene.off", L"off");
	struct Effect { const wchar_t* id; const wchar_t* fallback; bool enabled; };
	const Effect effects[] = {
		{L"fbe.about.scene.gravity", L"G: damping", ds > 0},
		{L"fbe.about.scene.reflection", L"R: reflection", bReflection},
		{L"fbe.about.scene.shadow", L"S: shadow", bShadow},
		{L"fbe.about.scene.floor", L"F: floor", bFloor},
		{L"fbe.about.scene.wireframe", L"W: wireframe", bWireFrame}
	};
	for (const auto& effect : effects)
	{
		m_help += L"\n";
		m_help += FbeLoadRuntimeStringByKey(effect.id, effect.fallback).GetString();
		m_help += L" · ";
		m_help += (effect.enabled ? on : off).GetString();
	}
}

void CGLLogoView::SwitchScene()
{
	if (m_winter)
		m_winter = false;
	else if (!m_winterUnavailable)
	{
		const CurrentContext context(hDC, hRC);
		if (!context) return;
		if (!InjectFailure(L"winter"))
		{
			const std::wstring directory = DeploymentContext::ExecutableDirectory();
			if (!directory.empty())
			{
				const std::wstring path = directory + L"Resources\\easter_egg.dll";
				const std::unique_ptr<std::remove_pointer_t<HMODULE>, decltype(&::FreeLibrary)> assets(
					::LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE | LOAD_LIBRARY_AS_IMAGE_RESOURCE),
					::FreeLibrary);
				m_winter = assets && m_winterScene.Load(assets.get(), m_softwareRenderer);
			}
		}
		m_winterUnavailable = !m_winter;
		if (m_winter) m_winterScene.Enter(m_winterSeason);
	}
	CancelClick();
	m_lastFrame = {};
	RefreshHelp();
	Invalidate(FALSE);
}

namespace
{
	constexpr int softwareTextureSize = 512;
}

bool CGLLogoView::PrepareSoftwareFrame()
{
	if (m_softwareFrame) return true;
	if (m_softwareScalingUnavailable) return false;
	glPushAttrib(GL_TEXTURE_BIT);
	glGenTextures(1, &m_softwareFrame);
	if (m_softwareFrame)
	{
		glBindTexture(GL_TEXTURE_2D, m_softwareFrame);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, softwareTextureSize, softwareTextureSize,
			0, GL_RGB, GL_UNSIGNED_BYTE, nullptr);
		GLint allocatedWidth = 0;
		glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &allocatedWidth);
		if (!allocatedWidth)
		{
			glDeleteTextures(1, &m_softwareFrame);
			m_softwareFrame = 0;
		}
	}
	glPopAttrib();
	m_softwareScalingUnavailable = m_softwareFrame == 0;
	return !m_softwareScalingUnavailable;
}

void CGLLogoView::PresentSoftwareFrame(int width, int height, int sceneWidth, int sceneHeight)
{
	glPushAttrib(GL_ENABLE_BIT | GL_TEXTURE_BIT | GL_POLYGON_BIT);
	glBindTexture(GL_TEXTURE_2D, m_softwareFrame);
	glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, sceneWidth, sceneHeight);
	glViewport(0, 0, width, height);
	glDisable(GL_LIGHTING);
	glDisable(GL_CULL_FACE);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_ALPHA_TEST);
	glDisable(GL_BLEND);
	glEnable(GL_TEXTURE_2D);
	glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glMatrixMode(GL_PROJECTION);
	glPushMatrix();
	glLoadIdentity();
	glMatrixMode(GL_MODELVIEW);
	glPushMatrix();
	glLoadIdentity();
	const float u = static_cast<float>(sceneWidth) / softwareTextureSize;
	const float v = static_cast<float>(sceneHeight) / softwareTextureSize;
	glBegin(GL_QUADS);
	glTexCoord2f(0, 0); glVertex2f(-1, -1);
	glTexCoord2f(u, 0); glVertex2f(1, -1);
	glTexCoord2f(u, v); glVertex2f(1, 1);
	glTexCoord2f(0, v); glVertex2f(-1, 1);
	glEnd();
	glPopMatrix();
	glMatrixMode(GL_PROJECTION);
	glPopMatrix();
	glMatrixMode(GL_MODELVIEW);
	glPopAttrib();
}

void CGLLogoView::DrawWinterFrame(int width, int height, float seconds)
{
	// The click pass uses the default framebuffer, including on OpenGL 1.1.
	if (!m_softwareRenderer && !m_pick && m_winterScene.DrawAntialiased(width, height, logo, seconds)) return;
	int sceneWidth = width;
	int sceneHeight = height;
	if (m_softwareRenderer)
	{
		const double scale = (std::min)(std::sqrt(96000.0 / (static_cast<double>(width) * height)),
			static_cast<double>(softwareTextureSize) / (std::max)(width, height));
		if (scale < 1 && PrepareSoftwareFrame())
		{
			sceneWidth = (std::max)(1, static_cast<int>(std::lround(width * scale)));
			sceneHeight = (std::max)(1, static_cast<int>(std::lround(height * scale)));
		}
	}
	glViewport(0, 0, sceneWidth, sceneHeight);
	int pickX = -1, pickY = -1;
	if (m_pick && m_click.x >= 0 && m_click.x < width && m_click.y >= 0 && m_click.y < height)
	{
		const auto scenePixel = [](int coordinate, int srcSize, int dstSize)
		{
			return static_cast<int>((2LL * coordinate + 1) * dstSize / (2LL * srcSize));
		};
		pickX = scenePixel(m_click.x, width, sceneWidth);
		pickY = scenePixel(m_click.y, height, sceneHeight);
	}
	m_pick = false;
	m_winterScene.Draw(sceneWidth, sceneHeight, logo, seconds, pickX, pickY);
	if (sceneWidth != width || sceneHeight != height)
		PresentSoftwareFrame(width, height, sceneWidth, sceneHeight);
}

void CGLLogoView::RenderFrame(bool paced, unsigned testCapture)
{
	if (OpenGLError() || !IsWindowVisible() || ::IsIconic(GetAncestor(m_hWnd, GA_ROOT)))
	{
		m_lastFrame = {};
		return;
	}

	RECT rect{};
	if (!GetClientRect(&rect) || rect.right <= 0 || rect.bottom <= 0)
		return;
	const auto now = std::chrono::steady_clock::now();
	const auto period = std::chrono::microseconds(m_softwareRenderer ? 33333 : 16667);
	const bool continuing = paced && m_lastFrame != decltype(m_lastFrame){};
	if (continuing && now < m_nextFrame)
		return;
	// Keep the frame phase across the coarse Windows timer ticks. Drop overdue frames.
	m_nextFrame = continuing && now - m_nextFrame < period ? m_nextFrame + period : now + period;
	const CurrentContext context(hDC, hRC);
	if (!context)
	{
		KillGLWindow();
		::PostMessage(GetParent(), WM_OPENGL_BANNER_FAILED, 0, 0);
		return;
	}

	const float dt = m_lastFrame.time_since_epoch().count()
		? AboutScene::FrameSeconds(std::chrono::duration<double>(now - m_lastFrame).count()) : 0.0f;
	m_lastFrame = now;
	const int width = rect.right, height = rect.bottom;
	if (m_winter)
		DrawWinterFrame(width, height, dt);
	else
	{
		AboutScene::AdvanceRotation(xrot, xspeed, ds, dt);
		AboutScene::AdvanceRotation(yrot, yspeed, ds, dt);
		AboutScene::AdvanceRotation(zrot, zspeed, ds, dt);
		ResizeScene(width, height);
		DrawGLScene();
	}
	alpha = AboutScene::Opacity(alpha, bDrawInfo, dt);
	if (m_winter && m_winterScene.GreetingOpacity() > 0.0f)
		m_overlay.Draw(m_hWnd, hDC, width, height, m_greeting, m_winterScene.GreetingOpacity(), true);
	else
		m_overlay.Draw(m_hWnd, hDC, width, height, m_help, alpha, false);
	if (testCapture) SaveTestFrame(testCapture, width, height);
	if (m_frontCopy)
		m_frontCopy = CopyFrameToFront(width, height);
	if (m_frontCopy || SwapBuffers(hDC))
		++m_framesPresented;
	else
	{
		// Defer teardown until this frame releases the current-context guard.
		SetAnimationVisible(false);
		::PostMessage(GetParent(), WM_OPENGL_BANNER_FAILED, 0, 0);
	}
}

bool CGLLogoView::CreateGLWindow()
{
	PIXELFORMATDESCRIPTOR request{};
	request.nSize = sizeof(request);
	request.nVersion = 1;
	request.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
	request.iPixelType = PFD_TYPE_RGBA;
	request.cColorBits = 24;
	request.cDepthBits = 24;
	request.iLayerType = PFD_MAIN_PLANE;

	m_dcWindow = m_hWnd;
	hDC = ::GetDC(m_dcWindow);
	if (!hDC) return false;
	if (GetPixelFormat(hDC) == 0)
	{
		int format = ChoosePixelFormat(hDC, &request);
		if (InjectFailure(L"software"))
		{
			// Test the Microsoft GDI renderer without changing system or driver settings.
			format = 0;
			PIXELFORMATDESCRIPTOR candidate{};
			const int total = DescribePixelFormat(hDC, 1, sizeof(candidate), &candidate);
			for (int index = 1; index <= total; ++index)
			{
				if (DescribePixelFormat(hDC, index, sizeof(candidate), &candidate) &&
					(candidate.dwFlags & (request.dwFlags | PFD_GENERIC_FORMAT | PFD_GENERIC_ACCELERATED)) ==
						(request.dwFlags | PFD_GENERIC_FORMAT) &&
					candidate.iPixelType == PFD_TYPE_RGBA && candidate.cColorBits >= 24 && candidate.cDepthBits >= 16)
				{
					format = index;
					break;
				}
			}
		}
		if (!format || !SetPixelFormat(hDC, format, &request)) return false;
	}

	if (InjectFailure(L"context")) return false;
	PIXELFORMATDESCRIPTOR actual{};
	const int format = GetPixelFormat(hDC);
	if (!DescribePixelFormat(hDC, format, sizeof(actual), &actual) ||
		(actual.dwFlags & request.dwFlags) != request.dwFlags ||
		actual.iPixelType != PFD_TYPE_RGBA) return false;
	m_softwareRenderer = (actual.dwFlags & PFD_GENERIC_FORMAT) &&
		!(actual.dwFlags & PFD_GENERIC_ACCELERATED);
	const DWORD copyRequirements = PFD_SWAP_EXCHANGE | PFD_SUPPORT_COMPOSITION;
	m_frontCopy = !(actual.dwFlags & PFD_GENERIC_FORMAT) &&
		(actual.dwFlags & copyRequirements) == copyRequirements &&
		!InjectFailure(L"front-copy") && DesktopCompositionEnabled();
	m_interval = m_softwareRenderer ? 15 : 12;
	hRC = wglCreateContext(hDC);
	const CurrentContext context(hDC, hRC);
	if (!context || !InitGL()) return false;
	m_Timer = SetTimer(2, m_interval, nullptr);
	if (!m_Timer) return false;

	const auto initial = CurrentSeason();
	wchar_t metrics[2]{};
	m_testMetrics = GetEnvironmentVariableW(L"FBE_ABOUT_TEST_METRICS", metrics, _countof(metrics)) == 1 &&
		metrics[0] == L'1';
	m_winterSeason = initial == AboutScene::Season::Classic ? AboutScene::Season::Holiday : initial;
	m_greeting = FbeLoadRuntimeStringByKey(L"fbe.about.scene.greeting",
		L"Happy New Year!\nMay magic live on every page!").GetString();
	if (initial != AboutScene::Season::Classic) SwitchScene();
	else RefreshHelp();
	if (!IsWindowVisible()) SetAnimationVisible(false);
	return true;
}

void CGLLogoView::KillGLWindow()
{
	CancelClick();
	if (m_Timer) ::KillTimer(m_dcWindow, m_Timer);
	m_Timer = 0;
	m_lastFrame = {};

	if (quadric) gluDeleteQuadric(quadric);
	quadric = nullptr;
	if (hRC)
	{
		{
			const CurrentContext context(hDC, hRC);
			if (context)
			{
				if (logo) glDeleteLists(logo, 1);
				if (floorLists) glDeleteLists(floorLists, 2);
				m_winterScene.Release();
				m_overlay.Release();
				if (m_softwareFrame) glDeleteTextures(1, &m_softwareFrame);
				glDeleteTextures(_countof(texture), texture);
			}
		}
		if (wglGetCurrentContext() == hRC) wglMakeCurrent(nullptr, nullptr);
		wglDeleteContext(hRC);
		hRC = nullptr;
	}
	logo = 0;
	floorLists = 0;
	m_softwareFrame = 0;
	m_softwareScalingUnavailable = false;
	m_winterScene.Forget();
	m_overlay.Forget();
	ZeroMemory(texture, sizeof(texture));
	if (hDC) ::ReleaseDC(m_dcWindow, hDC);
	hDC = nullptr;
	m_dcWindow = nullptr;
}

BOOL CGLLogoView::SubclassWindow(HWND window)
{
	if (!CWindowImpl<CGLLogoView, CStatic>::SubclassWindow(window)) return FALSE;
	if (!CreateGLWindow()) KillGLWindow();
	return TRUE;
}

LRESULT CGLLogoView::OnKeyDown(UINT, WPARAM key, LPARAM flags, BOOL& handled)
{
	const bool repeated = (flags & (1L << 30)) != 0;
	if (key == 'N')
	{
		if (!repeated) SwitchScene();
		return 0;
	}
	if (key == 'I' || key == VK_OEM_2)
	{
		if (!repeated) bDrawInfo = !bDrawInfo;
		return 0;
	}
	if (m_winter)
	{
		switch (key)
		{
		case VK_HOME: m_winterScene.ResetCamera(); break;
		case VK_UP: m_winterScene.Orbit(0, 2.0f); break;
		case VK_DOWN: m_winterScene.Orbit(0, -2.0f); break;
		case VK_LEFT: m_winterScene.Orbit(-2.0f, 0); break;
		case VK_RIGHT: m_winterScene.Orbit(2.0f, 0); break;
		case VK_SPACE: if (!repeated) m_winterScene.ToggleOrbit(); break;
		case 'H': if (!repeated) m_winterScene.ToggleSnow(); break;
		default: handled = FALSE; break;
		}
		return 0;
	}
	switch (key)
	{
	case VK_HOME: y = std::clamp(y - 0.05f, 0.25f, 15.0f); break;
	case VK_END: y = std::clamp(y + 0.05f, 0.25f, 15.0f); break;
	case VK_PRIOR: zspeed -= dr; break;
	case VK_NEXT: zspeed += dr; break;
	case VK_UP: xspeed -= dr; break;
	case VK_DOWN: xspeed += dr; break;
	case VK_LEFT: yspeed -= dr; break;
	case VK_RIGHT: yspeed += dr; break;
	case VK_SPACE: xspeed = yspeed = zspeed = 0; break;
	case 'S': if (!repeated) bShadow = !bShadow; break;
	case 'R': if (!repeated) bReflection = !bReflection; break;
	case 'W': if (!repeated) bWireFrame = !bWireFrame; break;
	case 'G': if (!repeated) ds = ds > 0.0f ? 0.0f : 2.5f; break;
	case 'F': if (!repeated) bFloor = !bFloor; break;
	case 'C': if (!repeated) bCrystallize = !bCrystallize; break;
	default: handled = FALSE; break;
	}
	if (!repeated && (key == 'S' || key == 'R' || key == 'W' || key == 'G' || key == 'F'))
		RefreshHelp();
	return 0;
}

void CGLLogoView::SetAnimationVisible(bool visible)
{
	if (!m_dcWindow || OpenGLError()) return;
	m_lastFrame = {};
	if (visible && !m_Timer)
		m_Timer = SetTimer(2, m_interval, nullptr);
	else if (!visible && m_Timer)
	{
		::KillTimer(m_dcWindow, m_Timer);
		m_Timer = 0;
		CancelClick();
	}
}

LRESULT CGLLogoView::OnSize(UINT, WPARAM, LPARAM, BOOL&)
{
	Invalidate(FALSE);
	return 0;
}

LRESULT CGLLogoView::OnPaint(UINT, WPARAM, LPARAM, BOOL&)
{
	PAINTSTRUCT paint{};
	BeginPaint(&paint);
	RenderFrame();
	EndPaint(&paint);
	return 0;
}

LRESULT CGLLogoView::OnShowWindow(UINT, WPARAM show, LPARAM, BOOL& handled)
{
	SetAnimationVisible(show != FALSE);
	handled = FALSE;
	return 0;
}

LRESULT CGLLogoView::OnDestroy(UINT, WPARAM, LPARAM, BOOL& handled)
{
	KillGLWindow();
	handled = FALSE;
	return 0;
}

LRESULT CGLLogoView::OnGetDlgCode(UINT, WPARAM key, LPARAM, BOOL&)
{
	return key == VK_TAB || key == VK_ESCAPE || key == VK_RETURN
		? 0 : DLGC_WANTARROWS | DLGC_WANTCHARS | DLGC_WANTMESSAGE;
}

LRESULT CGLLogoView::OnLButtonDown(UINT, WPARAM, LPARAM position, BOOL&)
{
	SetFocus();
	SetCapture();
	m_left = true;
	m_dragged = false;
	m_down = lastPos = {GET_X_LPARAM(position), GET_Y_LPARAM(position)};
	if (m_winter) m_winterScene.Orbit(0, 0);
	return 0;
}

LRESULT CGLLogoView::OnLButtonUp(UINT, WPARAM, LPARAM position, BOOL&)
{
	const POINT released{GET_X_LPARAM(position), GET_Y_LPARAM(position)};
	if (m_winter && m_left && !m_dragged &&
		std::abs(released.x - m_down.x) < GetSystemMetrics(SM_CXDRAG) &&
		std::abs(released.y - m_down.y) < GetSystemMetrics(SM_CYDRAG))
	{
		m_click = released;
		m_clickTimer = SetTimer(3, GetDoubleClickTime(), nullptr);
	}
	m_left = false;
	if (!m_right && ::GetCapture() == m_hWnd) ::ReleaseCapture();
	return 0;
}

LRESULT CGLLogoView::OnRButtonDown(UINT, WPARAM, LPARAM position, BOOL& handled)
{
	if (!m_winter)
	{
		handled = FALSE;
		return 0;
	}
	SetFocus();
	SetCapture();
	m_right = true;
	m_dragged = true;
	lastPos = {GET_X_LPARAM(position), GET_Y_LPARAM(position)};
	m_winterScene.Orbit(0, 0);
	return 0;
}

LRESULT CGLLogoView::OnRButtonUp(UINT, WPARAM, LPARAM, BOOL& handled)
{
	if (!m_right) handled = FALSE;
	m_right = false;
	if (!m_left && ::GetCapture() == m_hWnd) ::ReleaseCapture();
	return 0;
}

LRESULT CGLLogoView::OnCaptureChanged(UINT, WPARAM, LPARAM, BOOL&)
{
	m_left = m_right = false;
	return 0;
}

LRESULT CGLLogoView::OnMouseMove(UINT, WPARAM buttons, LPARAM position, BOOL&)
{
	if (::GetCapture() != m_hWnd) return 0;
	const POINT next{GET_X_LPARAM(position), GET_Y_LPARAM(position)};
	const float dx = static_cast<float>(next.x - lastPos.x);
	const float dy = static_cast<float>(next.y - lastPos.y);
	if (m_winter && m_right && (buttons & MK_RBUTTON))
		m_winterScene.Pan(-dx*0.008f, dy*0.008f);
	else if (m_left && (buttons & MK_LBUTTON))
	{
		if (m_winter)
		{
			if (!m_dragged &&
				std::abs(next.x - m_down.x) < GetSystemMetrics(SM_CXDRAG) &&
				std::abs(next.y - m_down.y) < GetSystemMetrics(SM_CYDRAG))
				return 0;
			m_dragged = true;
			m_winterScene.Orbit(-dx*0.38f, dy*0.38f);
		}
		else
		{
			xspeed = -5.0f*dy/3.0f;
			yspeed = 5.0f*dx/3.0f;
			xrot -= dy/3.0f;
			yrot += dx/3.0f;
		}
	}
	lastPos = next;
	return 0;
}

LRESULT CGLLogoView::OnMouseWheel(UINT, WPARAM wheel, LPARAM, BOOL&)
{
	const float steps = static_cast<float>(GET_WHEEL_DELTA_WPARAM(wheel))/WHEEL_DELTA;
	if (m_winter) m_winterScene.Zoom(steps);
	else z = AboutScene::ClassicDepth(z, steps);
	return 0;
}

void CGLLogoView::CancelClick()
{
	if (m_clickTimer) ::KillTimer(m_dcWindow, m_clickTimer);
	m_clickTimer = 0;
	m_pick = false;
}

LRESULT CGLLogoView::OnTimer(UINT, WPARAM id, LPARAM, BOOL& handled)
{
	if (id == m_clickTimer && m_clickTimer)
	{
		CancelClick();
		m_pick = true;
		RenderFrame();
	}
	else if (id == m_Timer && m_Timer) RenderFrame(true);
	else handled = FALSE;
	return 0;
}

LRESULT CGLLogoView::OnTestQuery(UINT, WPARAM query, LPARAM value, BOOL&)
{
	if (!m_testMetrics) return 0;
	switch (query)
	{
	case 0: return m_winter ? 2 : 1;
	case 1: return m_framesPresented;
	case 2: return m_interval;
	case 3: return m_winter && m_winterScene.GreetingOpacity() > 0.9f;
	case 4: return m_winter ? m_winterScene.LastPicked() : 0;
	case 5: return m_clickTimer != 0 || m_pick;
	case 6: return m_softwareRenderer;
	case 7: return m_frontCopy;
	case 8: return m_winter && m_winterScene.HasCharacter();
	case 9:
		if (value > 0 && value <= 999) RenderFrame(false, static_cast<unsigned>(value));
		return 0;
	case 10: return m_winter && m_winterScene.StaffGlowActive();
	case 11: return m_winter && m_winterScene.HasPageInk();
	case 12: return m_winter && m_winterScene.SnowBoostActive();
	case 13: return m_winter && m_winterScene.HasSettledSnow();
	case 14: return m_winter && m_winterScene.HasFrost();
	case 15: if (m_winter) m_winterScene.SetFrostSeed(static_cast<unsigned>(value)); return 0;
	case 16: return m_winter ? m_winterScene.StormMilliseconds() : 0;
	case 17: return m_winter ? m_winterScene.FrostSeed() : 0;
	case 18: return m_winter ? m_winterScene.SceneMilliseconds() : 0;
	case 19: return m_winter ? m_winterScene.FrostCoverage() : 0;
	case 20: return m_winter ? m_winterScene.FrostPreparationMilliseconds() : 0;
	case 21: return m_winter ? m_winterScene.FrostExtentHundredths() : 0;
	case 22: return m_winter ? m_winterScene.FrostMapWidth() : 0;
	case 23: return m_winter ? m_winterScene.FrostMapHeight() : 0;
	case 24:
	case 25: {
		RECT client{};
		GetClientRect(&client);
		return query == 24 ? client.right : client.bottom;
	}
	case 26: if (m_winter) m_winterScene.SetFrostSeed(static_cast<unsigned>(value), true); return 0;
	case 27: if (m_winter) m_winterScene.SetFrostDelay(static_cast<unsigned>((std::max)(static_cast<LPARAM>(0), value))); return 0;
	case 28: return m_winter ? m_winterScene.FrostFullGenerations() : 0;
	case 29: return m_winter ? m_winterScene.FrostAlphaPasses() : 0;
	case 30: return m_winter ? m_winterScene.FrostUploads() : 0;
	case 31: return m_winter ? m_winterScene.FrostFirstCoverage() : 0;
	case 32: return m_winter ? m_winterScene.FrostMaxGrowthIncrease() : 0;
	case 33: return m_winter ? m_winterScene.FrostFirstMilliseconds() : 0;
	case 34: return m_winter ? m_winterScene.FrostDiscarded() : 0;
	case 35: return m_winter ? m_winterScene.FrostAdoptions() : 0;
	case 36: return m_winter ? m_winterScene.FrostUncovered() : 0;
	case 37: return m_winter ? m_winterScene.FrostEstimationMilliseconds() : 0;
	case 38: return m_winter && m_winterScene.FrostPending();
	case 39: if (m_winter) m_winterScene.SetFrostTestClockLimit(static_cast<unsigned>(value)); return 0;
	default: return 0;
	}
}

LRESULT CGLLogoView::OnLeftButtonDoubleClick(UINT, WPARAM, LPARAM, BOOL&)
{
	CancelClick();
	m_left = false;
	if (::GetCapture() == m_hWnd) ::ReleaseCapture();
	::PostMessage(GetParent(), WM_RESIZE_OPENGL_WINDOW, 0, 0);
	return TRUE;
}
