#pragma once
#include "stdafx.h"
#include "resource.h"
#include <iostream>
#include <sstream>
#include <fstream>
#include <memory>
#include <math.h>
#include "ModelessDialog.h"
#include "extras/http_download.h"
#include "extras/SHA256.h"
#include "GLLogo.h"
#include "../common/win32/DialogWorkAreaFit.h"
#include "../common/win32/WindowIcons.h"

extern "C"
{
	extern const char* build_timestamp;
	extern const char* build_name;
	extern const char* build_release_version;
};

using namespace std;

int RunAboutSceneTestHost();

class CAboutUpdateIndicator : public CWindowImpl<CAboutUpdateIndicator, CStatic>
{
public:
	~CAboutUpdateIndicator();

	BEGIN_MSG_MAP(CAboutUpdateIndicator)
		MESSAGE_HANDLER(WM_PAINT, OnPaint)
		MESSAGE_HANDLER(WM_PRINTCLIENT, OnPrintClient)
		MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBackground)
		MESSAGE_HANDLER(WM_TIMER, OnTimer)
	END_MSG_MAP()

	void StartAnimation();
	void SetBitmap(HBITMAP bitmap);

private:
	static constexpr UINT_PTR AnimationTimer = 1;
	ULONG_PTR m_gdiplusToken = 0;
	ULONGLONG m_animationStart = 0;
	bool m_busy = false;
	bool m_rotate = false;
	// The About dialog owns the status bitmaps.
	HBITMAP m_bitmap = nullptr;

	void Paint(HDC dc, const RECT& rect);
	LRESULT OnPaint(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnPrintClient(UINT, WPARAM wParam, LPARAM, BOOL&);
	LRESULT OnEraseBackground(UINT, WPARAM, LPARAM, BOOL&) { return 1; }
	LRESULT OnTimer(UINT, WPARAM timer, LPARAM, BOOL& handled);
};

class CDownloadMonitor : public FCTimerNotify
{
    int    m_task_id ;
    DWORD  m_start_time ;
    HWND   m_dlg ;
public:
    CDownloadMonitor (HWND hDlg, int nTaskID)
    {
        m_dlg = hDlg ;
        m_task_id = nTaskID ;
        m_start_time = GetTickCount() ;
        StartTimer(100) ;
    }

    // in milliseconds
    int GetElapseTime() const
    {
        return (int)(GetTickCount() - m_start_time) ;
    }

private:
    // Update progress
    virtual void OnHandleTimer()
    {
        PostMessage (m_dlg, UIS_WM_UPDATE_PROGRESS_UI, (WPARAM)m_task_id, 0) ;
    }
};

class CAboutDlg : public CDialogImpl<CAboutDlg>, public FCHttpDownloadManager
{
public:
	enum { IDD = IDD_ABOUTBOX };

	BEGIN_MSG_MAP(CAboutDlg)
		MESSAGE_HANDLER(WM_INITDIALOG, OnInitDialog)
		MESSAGE_HANDLER(WM_CTLCOLORSTATIC, OnCtlColor)
		MESSAGE_HANDLER(WM_GETMINMAXINFO, OnGetMinMaxInfo)
		MESSAGE_HANDLER(WM_SIZE, OnSize)
		MESSAGE_HANDLER(WM_DPICHANGED, OnDpiChanged)
		MESSAGE_HANDLER(WM_APP + 0x104, OnRefreshAppIcon)
		MESSAGE_HANDLER(WM_TIMER, OnSceneFpsTimer)
		MESSAGE_HANDLER(UIS_WM_UPDATE_PROGRESS_UI, OnUpdateProgressUI)
		MESSAGE_HANDLER(WM_RESIZE_OPENGL_WINDOW, OnResizeOpenGLWindow)
		MESSAGE_HANDLER(WM_OPENGL_BANNER_FAILED, OnOpenGLBannerFailed)
		COMMAND_ID_HANDLER(IDOK, OnCloseCmd)
		COMMAND_ID_HANDLER(IDCANCEL, OnCloseCmd)
		COMMAND_ID_HANDLER(IDC_UPDATE, OnUpdate)
		COMMAND_ID_HANDLER(IDC_WHATS_NEW, OnWhatsNew)
		NOTIFY_HANDLER(IDC_SYSLINK_AB_LINKS, NM_CLICK, OnNMClickSyslinkAbLinks)
	END_MSG_MAP()

private:
	RECT m_SaveRect, m_LogoRect;
	HMONITOR m_savedMonitor = nullptr;
	UINT m_savedDpi = 96;
	FbeWin32::DialogWorkAreaFit m_workAreaFit;
	FbeWin32::WindowIcons m_captionIcons;
	CIcon m_appIcon;
	int m_appIconSize = 0;
	CGLLogoView m_glLogo;
	unique_ptr<CDownloadMonitor> m_monitor;
	stringstream m_file;
	CEdit m_Contributors;
	bool m_UpdateReady;
	CString m_UpdateURL;
	CString m_UpdateSHA256;
	CString m_UpdateManifestURL;
	CString m_UpdateReleaseTag;
	CString m_DownloadedSHA256;
	CButton m_UpdateButton;
	CButton m_WhatsNewButton;
	CBitmap m_StatusBitmaps[3];
	CAboutUpdateIndicator m_UpdatePict;
	long m_TotalDownloadSize;
	int m_retCode;
	bool m_showUpdate = false, m_showWhatsNew = false;
	bool m_bAllowResize = false;
	CString m_AboutCaption;
	static constexpr UINT_PTR SceneFpsTimer = 1;
	ULONGLONG m_fpsSampleTime = 0;
	uint32_t m_fpsSampleFrames = 0;
	int m_sceneFps = -1;

	CString m_sCheckingUpdate, m_sConnecting, m_sCantConnect, m_sDownloadedFrom;
	CString m_sDownloaded, m_sError404, m_sError403, m_sError407, m_sIncorrectChecksum;
	CString m_sNewVersionAvailable, m_sHaveLatestVersion, m_sLogoCaption, m_sDownloadReady;
	CString m_sDownloadCompleted, m_sDownloadError, m_sNotSupportRange, m_sDownloadErrorStatus;

    void CheckUpdate();
	bool SaveVerifiedUpdate(const std::string& data, CString& filename);
	void RunUpdate(const CString& filename);
	void ShowStaticBanner();
	void UpdateAppIcon();
	void RestoreAboutLayout();
	void SetFpsTracking(bool active);
	void RefreshSceneCaption();
	void SetUpdateButtonVisible(bool visible);
	void SetWhatsNewButtonVisible(bool visible);

	LRESULT OnInitDialog(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnCloseCmd(WORD, WORD wID, HWND, BOOL&);
	LRESULT OnGetMinMaxInfo(UINT, WPARAM, LPARAM lParam, BOOL&);
	LRESULT OnSize(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnDpiChanged(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnRefreshAppIcon(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnSceneFpsTimer(UINT, WPARAM timer, LPARAM, BOOL& handled);
	LRESULT OnCtlColor(UINT, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
	LRESULT OnNMClickSyslinkAbLinks(int /*idCtrl*/, LPNMHDR pNMHDR, BOOL&);
    LRESULT OnUpdateProgressUI(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnResizeOpenGLWindow(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnOpenGLBannerFailed(UINT, WPARAM, LPARAM, BOOL&);

    LRESULT OnUpdate(WORD, WORD wID, HWND, BOOL&);
	LRESULT OnWhatsNew(WORD, WORD wID, HWND, BOOL&);
	HTTP_SEND_HEADER PrepareHeader(const CString& url);

    bool AcceptReceivedData (FCHttpDownload* pTask) ;
    void FinishUpdateStatus (FCHttpDownload* pTask) ;
    virtual void OnAfterDownloadConnected (FCHttpDownload* pTask) ;
    virtual void OnAfterDownloadFinish (FCHttpDownload* pTask) ;
};
