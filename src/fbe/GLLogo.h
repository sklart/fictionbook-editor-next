#pragma once
#include "stdafx.h"
#include "resource.h"
#include <gl\gl.h>
#include <gl\glu.h>
#include <chrono>
#include "AboutSceneOverlay.h"
#include "AboutWinterScene.h"

enum TEXTURES_TYPES	{ CENTER, ORANGE, GREEN, DOC, XML, OTHER, HTML, PRC, TEXT};

class CGLLogoView : public CWindowImpl <CGLLogoView, CStatic>
{
public:
	BEGIN_MSG_MAP(CGLLogoView)
		MESSAGE_HANDLER(WM_KEYDOWN, OnKeyDown)
		MESSAGE_HANDLER(WM_SIZE, OnSize)
		MESSAGE_HANDLER(WM_PAINT, OnPaint)
		MESSAGE_HANDLER(WM_SHOWWINDOW, OnShowWindow)
		MESSAGE_HANDLER(WM_DESTROY, OnDestroy)
		MESSAGE_HANDLER(WM_GETDLGCODE, OnGetDlgCode)
		MESSAGE_HANDLER(WM_LBUTTONDOWN, OnLButtonDown)
		MESSAGE_HANDLER(WM_LBUTTONUP, OnLButtonUp)
		MESSAGE_HANDLER(WM_RBUTTONDOWN, OnRButtonDown)
		MESSAGE_HANDLER(WM_RBUTTONUP, OnRButtonUp)
		MESSAGE_HANDLER(WM_CAPTURECHANGED, OnCaptureChanged)
		MESSAGE_HANDLER(WM_MOUSEMOVE, OnMouseMove)
		MESSAGE_HANDLER(WM_LBUTTONDBLCLK, OnLeftButtonDoubleClick)
		MESSAGE_HANDLER(WM_MOUSEWHEEL, OnMouseWheel)
		MESSAGE_HANDLER(WM_TIMER, OnTimer)
		MESSAGE_HANDLER(WM_APP + 0x103, OnTestQuery)
	END_MSG_MAP()

	CGLLogoView()
	{
		hDC = NULL;
		hRC = NULL;
		logo = 0;
		quadric = NULL;
		lastPos.x = 0;
		lastPos.y = 0;
		ZeroMemory(texture, sizeof(texture));
		ZeroMemory(fShadowMatrix, sizeof(fShadowMatrix));

		// initialize variables
		z=-8.0f;			// Scene depth 
		y=4.0f;				// Height 
		dr=0.5f;			// Rotation increment
		ds=0.0f;			// Rotation auto decrement
		alpha=0.0f;			// Alpha value for info panel
		glColorOp=GL_XOR;

		xrot = yrot = zrot = 0.0f;

		xspeed = 25.0f;
		yspeed = 15.0f;
		zspeed = 10.0f;

		bDrawInfo=false;
		bShadow=true;		// Draw shadow
		bReflection=true;	// Draw reflection
		bFloor=true;		// Draw floor
		bWireFrame=false;	// Draw mesh
		bCrystallize=false;

		m_Timer = 0;
	}

	~CGLLogoView() 
	{ 
		KillGLWindow();
	}

	BOOL SubclassWindow (HWND hWnd);
	BOOL OpenGLError() { return !(hDC && hRC); }
	uint32_t FramesPresented() const { return m_framesPresented; }
	void SetAnimationVisible(bool visible);
	void Stop() { KillGLWindow(); }

private:
	HDC		hDC;
	HGLRC	hRC;
	HWND	m_dcWindow = nullptr;
	std::chrono::steady_clock::time_point m_lastFrame{};
	std::chrono::steady_clock::time_point m_nextFrame{};

	UINT_PTR m_Timer;
	UINT_PTR m_clickTimer = 0;
	UINT m_interval = 20;
	bool m_softwareRenderer = false;
	bool m_frontCopy = false;
	GLuint m_softwareFrame = 0;
	bool m_softwareScalingUnavailable = false;
	POINT m_down{}, m_click{};
	bool m_left = false, m_right = false, m_dragged = false, m_pick = false;
	bool m_winter = false, m_winterUnavailable = false;
	bool m_testMetrics = false;
	uint32_t m_framesPresented = 0;
	AboutScene::Season m_winterSeason = AboutScene::Season::Holiday;
	AboutScene::WinterScene m_winterScene;
	AboutScene::Overlay m_overlay;
	std::wstring m_help, m_greeting;

	GLuint	logo;
	GLuint	floorLists = 0;
	GLUquadricObj   *quadric;

	GLfloat	xrot;				// X rotation
	GLfloat	yrot;				// Y rotation
	GLfloat	zrot;				// Z rotation
	GLfloat xspeed;				// X rotation speed
	GLfloat yspeed;				// Y rotation speed
	GLfloat zspeed;				// Z rotation speed
	GLfloat	z;					// Scene depth 
	GLfloat	y;					// Height 
	GLfloat	dr;					// Rotation increment
	GLfloat	ds;					// Rotation auto decrement
	GLfloat	alpha;				// Alpha value for info panel
	GLint	glColorOp;

	bool	bDrawInfo;
	bool	bShadow;			// Draw shadow
	bool	bReflection;		// Draw reflection
	bool	bFloor;				// Draw floor
	bool	bWireFrame;			// Draw mesh
	bool	bCrystallize;		// Special effect
	POINT	lastPos;			// Mouse position
	GLuint	texture[9];			// Storage for textures

	GLfloat fShadowMatrix[16];

	LRESULT OnKeyDown(UINT, WPARAM wParam, LPARAM lParam, BOOL&);
	LRESULT OnSize(UINT, WPARAM, LPARAM lParam, BOOL&);
	LRESULT OnPaint(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnShowWindow(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnDestroy(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnGetDlgCode(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnLButtonDown(UINT, WPARAM, LPARAM lParam, BOOL&);
	LRESULT OnLButtonUp(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnRButtonDown(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnRButtonUp(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnCaptureChanged(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnMouseMove(UINT, WPARAM wParam, LPARAM lParam, BOOL&);
	LRESULT OnLeftButtonDoubleClick(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnMouseWheel(UINT, WPARAM wParam, LPARAM, BOOL&);
	LRESULT OnTimer(UINT, WPARAM wParam, LPARAM, BOOL&);
	LRESULT OnTestQuery(UINT, WPARAM wParam, LPARAM, BOOL&);

	bool CreateGLWindow();
	void KillGLWindow();
	bool InitGL();
	bool LoadTextures();
	void ResizeScene(GLsizei width, GLsizei height);
	void CreateLogo();
	void DrawFloor(bool checker);
	void DrawGLScene();
	void DrawWinterFrame(int width, int height, float seconds);
	bool PrepareSoftwareFrame();
	void PresentSoftwareFrame(int width, int height, int sceneWidth, int sceneHeight);
	void RenderFrame(bool paced = false, unsigned testCapture = 0);
	void RefreshHelp();
	void SwitchScene();
	void CancelClick();
};
