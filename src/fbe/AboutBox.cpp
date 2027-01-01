#include "stdafx.h"
#include "Utils.h"
#include "AboutBox.h"
#include "AboutContributors.h"
#include "RuntimeLocalization.h"
#include "ThemeManager.h"
#include "UiMetrics.h"
#include "../common/DeploymentContext.h"
#include "UpdateArtifact.h"
#include "UpdateVersion.h"
#include "UpdateChannel.h"
#include "Settings.h"
#include "../version.h"
#include <gdiplus.h>

extern CSettings _Settings;

namespace
{
	const wchar_t* const FBE_RELEASE_DOWNLOAD_PREFIX =
		FBE_GITHUB_RELEASE_DOWNLOAD_PREFIX;

	bool IsHttpsUrl(const CString& url)
	{
		return url.Left(8).CompareNoCase(L"https://") == 0;
	}

	bool IsTrustedUpdateUrl(const CString& url, const CString& releaseTag, const CString& assetVersion)
	{
		if (!IsHttpsUrl(url) || url.FindOneOf(L"?#") >= 0)
			return false;

		CString expectedUrl;
		const UpdateArtifact artifact = SelectUpdateArtifact(
			DeploymentContext::CurrentMode(),
			assetVersion);
		expectedUrl.Format(
			L"%s%s/%s",
			FBE_RELEASE_DOWNLOAD_PREFIX,
			static_cast<const wchar_t*>(releaseTag),
			static_cast<const wchar_t*>(artifact.fileName));
		return url.CompareNoCase(expectedUrl) == 0;
	}


	bool GetUniqueNodeText(const MSXML2::IXMLDOMElementPtr& root, const wchar_t* name, CString& value);

	bool GetUniqueChildElement(
		const MSXML2::IXMLDOMElementPtr& root,
		const wchar_t* name,
		MSXML2::IXMLDOMElementPtr& value,
		bool* present = nullptr)
	{
		value = nullptr;
		if (present) *present = false;
		if (!root) return false;
		MSXML2::IXMLDOMNodeListPtr nodes = root->childNodes;
		if (!nodes) return false;
		for (long i = 0; i < nodes->length; ++i)
		{
			MSXML2::IXMLDOMNodePtr node = nodes->item[i];
			if (!node || node->nodeType != MSXML2::NODE_ELEMENT) continue;
			CString nodeName = node->baseName.length() > 0 ? static_cast<const wchar_t*>(node->baseName) : static_cast<const wchar_t*>(node->nodeName);
			if (nodeName.CompareNoCase(name) != 0) continue;
			if (present) *present = true;
			if (value) return false;
			value = node;
		}
		return value != nullptr;
	}

	bool GetArtifact(
		const MSXML2::IXMLDOMElementPtr& root,
		CString& url,
		CString& sha256,
		bool& legacy)
	{
		legacy = false;
		MSXML2::IXMLDOMElementPtr artifacts;
		bool hasArtifacts = false;
		if (!GetUniqueChildElement(root, L"Artifacts", artifacts, &hasArtifacts))
		{
			// A legacy feed has only the Win32 installer at the root.
			if (!root || hasArtifacts || IsX64UpdateClient() || DeploymentContext::CurrentMode() == DeploymentContext::Mode::Portable)
				return false;
			MSXML2::IXMLDOMElementPtr unused;
			bool hasTag = false, hasType = false;
			GetUniqueChildElement(root, L"ReleaseTag", unused, &hasTag);
			GetUniqueChildElement(root, L"ReleaseType", unused, &hasType);
			legacy = !hasTag && !hasType && GetUniqueNodeText(root, L"DownloadUrl", url) &&
				GetUniqueNodeText(root, L"SHA256", sha256);
			return legacy;
		}
		if (IsX64UpdateClient())
		{
			MSXML2::IXMLDOMElementPtr x64;
			if (!GetUniqueChildElement(artifacts, L"X64", x64)) return false;
			artifacts = x64;
		}
		const UpdateArtifact artifact = SelectUpdateArtifact(
			DeploymentContext::CurrentMode(),
			FBE_VERSION_WSTRING);
		return GetUniqueNodeText(artifacts, artifact.manifestUrlElement, url) &&
			GetUniqueNodeText(artifacts, artifact.manifestSha256Element, sha256);
	}

	int GetMaximumDownloadSize(const CString& url)
	{
		CString path(url);
		const int queryPosition = path.FindOneOf(L"?#");
		if (queryPosition >= 0)
			path = path.Left(queryPosition);

		const CString extension(ATLPath::FindExtension(path));
		return extension.CompareNoCase(L".xml") == 0
			? 1024 * 1024
			: 256 * 1024 * 1024;
	}

	bool IsSHA256(const CString& value)
	{
		if (value.GetLength() != 64)
			return false;

		for (int i = 0; i < value.GetLength(); ++i)
		{
			const wchar_t ch = value[i];
			if (!((ch >= L'0' && ch <= L'9') ||
				(ch >= L'a' && ch <= L'f') ||
				(ch >= L'A' && ch <= L'F')))
			{
				return false;
			}
		}
		return true;
	}


	bool GetUniqueNodeText(
		const MSXML2::IXMLDOMElementPtr& root,
		const wchar_t* name,
		CString& value)
	{
		MSXML2::IXMLDOMNodeListPtr nodes = root->childNodes;
		if (!nodes)
			return false;

		MSXML2::IXMLDOMNodePtr matchedNode;
		for (long i = 0; i < nodes->length; ++i)
		{
			MSXML2::IXMLDOMNodePtr node = nodes->item[i];
			if (!node || node->nodeType != MSXML2::NODE_ELEMENT)
				continue;

			CString nodeName;
			if (node->baseName.length() > 0)
				nodeName = static_cast<const wchar_t*>(node->baseName);
			else
				nodeName = static_cast<const wchar_t*>(node->nodeName);

			if (nodeName.CompareNoCase(name) != 0)
				continue;
			if (matchedNode)
				return false;
			matchedNode = node;
		}
		if (!matchedNode)
			return false;

		value = static_cast<const wchar_t*>(matchedNode->text);
		value.Trim();
		return !value.IsEmpty();
	}


	CString DecodeUtf8OrAnsi(const std::string& data)
	{
		if (data.empty())
			return CString();

		int length = ::MultiByteToWideChar(
			CP_UTF8,
			MB_ERR_INVALID_CHARS,
			data.data(),
			static_cast<int>(data.size()),
			nullptr,
			0);
		UINT codePage = CP_UTF8;
		DWORD flags = MB_ERR_INVALID_CHARS;
		if (length <= 0)
		{
			codePage = CP_ACP;
			flags = 0;
			length = ::MultiByteToWideChar(
				codePage,
				flags,
				data.data(),
				static_cast<int>(data.size()),
				nullptr,
				0);
		}
		if (length <= 0)
			return CString();

		std::vector<wchar_t> buffer(length + 1);
		if (::MultiByteToWideChar(
			codePage,
			flags,
			data.data(),
			static_cast<int>(data.size()),
			buffer.data(),
			length) <= 0)
		{
			return CString();
		}
		return CString(buffer.data(), length);
	}

	void AppendUpdateTrace(const CString& line)
	{
		const CString directory(DeploymentContext::LogsDirectory().c_str());
		::SHCreateDirectoryExW(NULL, directory, NULL);

		const CString path(directory + L"update-check-trace.log");

		HANDLE file = ::CreateFileW(
			path,
			FILE_APPEND_DATA,
			FILE_SHARE_READ,
			nullptr,
			OPEN_ALWAYS,
			FILE_ATTRIBUTE_NORMAL,
			nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return;

		SYSTEMTIME time;
		::GetLocalTime(&time);
		CString text;
		text.Format(
			L"%04u-%02u-%02u %02u:%02u:%02u  %s\r\n",
			time.wYear,
			time.wMonth,
			time.wDay,
			time.wHour,
			time.wMinute,
			time.wSecond,
			line.GetString());

		const int utf8Length = ::WideCharToMultiByte(
			CP_UTF8,
			0,
			text,
			text.GetLength(),
			nullptr,
			0,
			nullptr,
			nullptr);
		if (utf8Length > 0)
		{
			std::vector<char> utf8(utf8Length);
			if (::WideCharToMultiByte(
				CP_UTF8,
				0,
				text,
				text.GetLength(),
				utf8.data(),
				utf8Length,
				nullptr,
				nullptr) > 0)
			{
				DWORD written = 0;
				::WriteFile(file, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
			}
		}

		::CloseHandle(file);
	}

	CString CalculateFileSHA256(const CString& filename)
	{
		ifstream input(filename.GetString(), ios::in | ios::binary);
		if (!input)
			return CString();

		input.seekg(0, ios::end);
		const std::streamoff fileLength = input.tellg();
		if (fileLength <= 0 || fileLength > INT_MAX)
			return CString();

		const int length = static_cast<int>(fileLength);
		std::vector<char> data(length);
		input.seekg(0, ios::beg);
		input.read(data.data(), length);
		if (!input)
			return CString();

		return FCCrypt::Get_SHA256(data.data(), length);
	}

}

CAboutUpdateIndicator::~CAboutUpdateIndicator()
{
	if (m_gdiplusToken) Gdiplus::GdiplusShutdown(m_gdiplusToken);
}

void CAboutUpdateIndicator::StartAnimation()
{
	if (!IsWindow()) return;
	if (!m_gdiplusToken)
	{
		Gdiplus::GdiplusStartupInput input;
		if (Gdiplus::GdiplusStartup(&m_gdiplusToken, &input, nullptr) != Gdiplus::Ok)
			m_gdiplusToken = 0;
	}
	m_bitmap = nullptr;
	m_busy = true;
	m_animationStart = ::GetTickCount64();
	BOOL animate = TRUE;
	::SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animate, 0);
	m_rotate = m_gdiplusToken && animate && SetTimer(AnimationTimer, 16) != 0;
	Invalidate(FALSE);
}

void CAboutUpdateIndicator::SetBitmap(HBITMAP bitmap)
{
	if (m_rotate) KillTimer(AnimationTimer);
	m_rotate = false;
	m_busy = false;
	m_bitmap = bitmap;
	if (IsWindow()) Invalidate(FALSE);
}

LRESULT CAboutUpdateIndicator::OnTimer(UINT, WPARAM timer, LPARAM, BOOL& handled)
{
	handled = timer == AnimationTimer;
	if (handled && m_rotate && IsWindowVisible() && !::IsIconic(GetParent()))
		Invalidate(FALSE);
	return 0;
}

LRESULT CAboutUpdateIndicator::OnPaint(UINT, WPARAM, LPARAM, BOOL&)
{
	RECT rect{};
	GetClientRect(&rect);
	CPaintDC dc(m_hWnd);
	if (rect.right > 0 && rect.bottom > 0)
	{
		CMemoryDC buffer(dc, rect);
		Paint(buffer, rect);
	}
	return 0;
}

LRESULT CAboutUpdateIndicator::OnPrintClient(UINT, WPARAM wParam, LPARAM, BOOL&)
{
	RECT rect{};
	GetClientRect(&rect);
	if (wParam) Paint(reinterpret_cast<HDC>(wParam), rect);
	return 0;
}

void CAboutUpdateIndicator::Paint(HDC dc, const RECT& rect)
{
	const HWND parent = GetParent();
	const HBRUSH background = reinterpret_cast<HBRUSH>(::SendMessageW(parent, WM_CTLCOLORDLG,
		reinterpret_cast<WPARAM>(dc), reinterpret_cast<LPARAM>(parent)));
	::FillRect(dc, &rect, background ? background : ::GetSysColorBrush(COLOR_3DFACE));

	if (m_busy && m_gdiplusToken)
	{
		const float width = static_cast<float>(rect.right);
		const float height = static_cast<float>(rect.bottom);
		const float size = (std::min)(width, height);
		const float stroke = (std::max)(1.0f, size * 0.13f);
		const float diameter = size - 2.0f * stroke;
		if (diameter <= 0.0f) return;
		const COLORREF foreground = ThemeManager::TextColor();
		Gdiplus::Pen pen(Gdiplus::Color(GetRValue(foreground), GetGValue(foreground), GetBValue(foreground)), stroke);
		pen.SetStartCap(Gdiplus::LineCapRound);
		pen.SetEndCap(Gdiplus::LineCapRound);
		Gdiplus::Graphics graphics(dc);
		graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
		constexpr ULONGLONG revolutionMs = 1000;
		const ULONGLONG elapsed = m_rotate ? (::GetTickCount64() - m_animationStart) % revolutionMs : 0;
		const float angle = -90.0f + static_cast<float>(elapsed) * (360.0f / revolutionMs);
		graphics.DrawArc(&pen, (width - diameter) / 2.0f, (height - diameter) / 2.0f,
			diameter, diameter, angle, 250.0f);
		return;
	}

	BITMAP source{};
	CDC memory;
	if (!m_bitmap || GetObjectW(m_bitmap, sizeof(source), &source) != sizeof(source) ||
		!memory.CreateCompatibleDC(dc))
		return;
	const HBITMAP oldBitmap = memory.SelectBitmap(m_bitmap);
	if (!oldBitmap) return;
	::TransparentBlt(dc, 0, 0, rect.right, rect.bottom, memory, 0, 0,
		source.bmWidth, source.bmHeight, RGB(0, 0, 0));
	memory.SelectBitmap(oldBitmap);
}

LRESULT CAboutDlg::OnInitDialog(UINT, WPARAM, LPARAM, BOOL&)
{
	// The dialog HWND is valid during WM_INITDIALOG; apply its DWM title bar
	// before showing About so it follows the selected interface theme.
	ThemeManager::ApplyToWindow(m_hWnd);
	m_bAllowResize = false;
	FbeApplyRuntimeDialogLocalization(m_hWnd, IDD_ABOUTBOX);
	m_AboutCaption = FbeLoadRuntimeString(IDS_ABOUT_WINDOW_CAPTION);
	SetWindowText(m_AboutCaption);
	SetDlgItemText(IDC_STATIC_BUILD, FbeLoadRuntimeString(IDS_ABOUT_BUILD_LABEL));

	SetIcon(LoadIcon(_Module.GetResourceInstance(),MAKEINTRESOURCE(IDR_MAINFRAME)));
	m_captionIcons.Attach(m_hWnd, _Module.GetResourceInstance(), IDR_MAINFRAME);
	// WM_GETMINMAXINFO otherwise locks the original DPI-scaled size before
	// the work-area fit has an opportunity to adjust it.
	m_bAllowResize = true;
	RECT templateClient{0, 0, 420, 165}; // IDD_ABOUTBOX client size in dialog units
	if (::MapDialogRect(m_hWnd, &templateClient))
		m_workAreaFit.Fit(m_hWnd, SIZE{templateClient.right, templateClient.bottom});
	else
		m_workAreaFit.Fit(m_hWnd);
	m_bAllowResize = false;
	UpdateAppIcon();

	CString stamp(build_timestamp);
	stamp += IsX64UpdateClient() ? L" (x64)" : L" (Win32)";
	::SetWindowText(GetDlgItem(IDC_BUILDSTAMP), stamp);

	CString bname(build_name);
	::SetWindowText(GetDlgItem(IDC_STATIC_AB_APPNAMEVER), bname);

	m_Contributors = GetDlgItem(IDC_CONTRIBS);
	const std::wstring contributors = AboutContributors::Load(NULL);
	CString s(contributors.c_str(), static_cast<int>(contributors.size()));
	s.Replace(L"\r\n", L"\n");
	s.Replace(L"\r", L"\n");
	s.Replace(L"\n", L"\r\n");
	s.TrimRight();
	m_Contributors.SetWindowText(s);

	// create OpenGL logo window
	CWindow banner = GetDlgItem(IDC_AB_BANNER);
	RECT bannerRect{}, textRect{};
	if (banner.GetWindowRect(&bannerRect) && m_Contributors.GetWindowRect(&textRect) &&
		textRect.bottom > bannerRect.top)
	{
		bannerRect.bottom = textRect.bottom;
		ScreenToClient(&bannerRect);
		banner.SetWindowPos(nullptr, &bannerRect, SWP_NOZORDER | SWP_NOACTIVATE);
	}
	if (!m_glLogo.SubclassWindow(banner) || m_glLogo.OpenGLError())
		ShowStaticBanner();
	else
		banner.ShowWindow(SW_SHOW);

	// setup automatic updates engine
	m_UpdateButton = GetDlgItem(IDC_UPDATE);
	m_UpdateButton.SetWindowText(FbeLoadRuntimeString(IDS_ABOUT_UPDATE_NOW));
	SetUpdateButtonVisible(false);
	m_WhatsNewButton = GetDlgItem(IDC_WHATS_NEW);
	m_WhatsNewButton.SetWindowText(FbeLoadRuntimeStringByKey(L"fbe.about.whats_new", L"What's new..."));
	SetWhatsNewButtonVisible(false);

	m_UpdatePict.SubclassWindow(GetDlgItem(IDC_PIC_UPDATE));

	m_StatusBitmaps[0].LoadBitmap(IDB_UPD_OK);
	m_StatusBitmaps[1].LoadBitmap(IDB_UPD_UPDATE);
	m_StatusBitmaps[2].LoadBitmap(IDB_UPD_ERR);

	// load localized messages
	m_sCheckingUpdate = FbeLoadRuntimeString(IDS_UPDATE_CHECK);
	m_sConnecting = FbeLoadRuntimeString(IDS_UPDATE_CONNECTING);
	m_sCantConnect = FbeLoadRuntimeString(IDS_UPDATE_CANTCONNECT);
	m_sDownloadedFrom = FbeLoadRuntimeString(IDS_UPDATE_DOWNLOADEDFROM);
	m_sDownloaded = FbeLoadRuntimeString(IDS_UPDATE_DOWNLOADED);
	m_sDownloadCompleted = FbeLoadRuntimeString(IDS_UPDATE_DOWNLOADCOMPLETE);
	m_sDownloadReady = FbeLoadRuntimeString(IDS_UPDATE_DOWNLOADREADY);
	m_sDownloadError = FbeLoadRuntimeString(IDS_UPDATE_DOWNLOADERROR);
	m_sError404 = FbeLoadRuntimeString(IDS_UPDATE_404ERROR);
	m_sError403 = FbeLoadRuntimeString(IDS_UPDATE_403ERROR);
	m_sError407 = FbeLoadRuntimeString(IDS_UPDATE_407ERROR);
	m_sNotSupportRange = FbeLoadRuntimeString(IDS_UPDATE_NOTSUPPORTEDRANGE);
	m_sDownloadErrorStatus = FbeLoadRuntimeString(IDS_UPDATE_DOWNLOADERRORSTATUS);
	m_sIncorrectChecksum = FbeLoadRuntimeString(IDS_UPDATE_INCORRECTMD5);
	m_sNewVersionAvailable = FbeLoadRuntimeString(IDS_UPDATE_NEWVERSIONAVAILABLE);
	m_sHaveLatestVersion = FbeLoadRuntimeString(IDS_UPDATE_HAVELATESTVERSION);
	m_sLogoCaption = FbeLoadRuntimeString(IDS_ABOUT_LOGOCAPTION);

	// check FBE update
	CheckUpdate();

	return 0;
}

void CAboutDlg::UpdateAppIcon()
{
	const HWND control = GetDlgItem(IDC_STATIC_AB_APPICON);
	RECT bounds{};
	if (!control || !::GetClientRect(control, &bounds)) return;
	const int size = (std::min)(bounds.right, bounds.bottom);
	if (size <= 0 || size == m_appIconSize) return;
	const HICON icon = static_cast<HICON>(::LoadImageW(_Module.GetResourceInstance(),
		MAKEINTRESOURCEW(IDR_MAINFRAME), IMAGE_ICON, size, size, LR_DEFAULTCOLOR));
	if (!icon) return;
	// Keep the control dimensions when assigning the selected-size icon.
	const LONG_PTR style = ::GetWindowLongPtrW(control, GWL_STYLE);
	::SetWindowLongPtrW(control, GWL_STYLE, style | SS_CENTERIMAGE);
	::SendMessageW(control, STM_SETICON, reinterpret_cast<WPARAM>(icon), 0);
	if (m_appIcon) m_appIcon.DestroyIcon();
	m_appIcon.Attach(icon);
	m_appIconSize = size;
}

LRESULT CAboutDlg::OnDpiChanged(UINT, WPARAM, LPARAM, BOOL& handled)
{
	// The dialog manager first applies its PerMonitorV2 child layout.
	PostMessage(WM_APP + 0x104);
	handled = FALSE;
	return 0;
}

LRESULT CAboutDlg::OnRefreshAppIcon(UINT, WPARAM, LPARAM, BOOL&)
{
	UpdateAppIcon();
	return 0;
}

LRESULT CAboutDlg::OnCloseCmd(WORD, WORD wID, HWND, BOOL&)
{
	// A manifest request may be blocked in WinINet.  Closing the dialog must
	// not wait for its worker thread to observe cancellation.
	m_monitor.reset();
	AbandonAllDownload();
	EndDialog(wID);
	return 0;
}

LRESULT CAboutDlg::OnCtlColor(UINT, WPARAM wParam, LPARAM lParam, BOOL& /* unused: bHandled */)
{
	HWND hwndEdit = (HWND) lParam;
	if (hwndEdit == GetDlgItem(IDC_CONTRIBS))
	{
		HDC hdc = (HDC)wParam;
		::SetBkColor(hdc, RGB(255,255,255));
		return (LRESULT) ::GetStockObject(WHITE_BRUSH);
	}
	return 0;
}

LRESULT CAboutDlg::OnNMClickSyslinkAbLinks(int /*idCtrl*/, LPNMHDR pNMHDR, BOOL&)
{
	const PNMLINK link = reinterpret_cast<PNMLINK>(pNMHDR);
	const CString url(link->item.szUrl);

	if (IsHttpsUrl(url))
		ShellExecute(m_hWnd, L"open", url, NULL, NULL, SW_SHOWNORMAL);

	return 0;
}

void CAboutDlg::CheckUpdate()
{
    DeleteAllDownload();
    SetDlgItemText(IDC_TEXT_STATUS, m_sCheckingUpdate);
	m_UpdateManifestURL = GetUpdateManifestUrl(_Settings.GetUpdateChannel());
	CString startTrace; startTrace.Format(L"start manifest check: channel=%s manifest=%s",
		_Settings.GetUpdateChannel() == UpdateChannel::Prerelease ? L"prerelease" : L"stable", m_UpdateManifestURL.GetString());
	AppendUpdateTrace(startTrace);
    
	HTTP_SEND_HEADER ht = PrepareHeader(m_UpdateManifestURL);
	
	m_UpdateReady = false;
	m_UpdateURL.Empty();
	m_UpdateSHA256.Empty();
	m_UpdateReleaseTag.Empty();
	m_DownloadedSHA256.Empty();
	m_TotalDownloadSize = 0;

	// clear stringstream
	m_file.str("");

	int   nTaskID = AddDownload(ht);
    m_monitor.reset (new CDownloadMonitor(m_hWnd, nTaskID));
	m_UpdatePict.StartAnimation();
}

LRESULT CAboutDlg::OnWhatsNew(WORD, WORD, HWND, BOOL&)
{
	if (IsValidReleaseTag(m_UpdateReleaseTag)) {
		CString url(FBE_PROJECT_URL); url += L"/releases/tag/"; url += m_UpdateReleaseTag;
		if (reinterpret_cast<INT_PTR>(ShellExecute(m_hWnd, L"open", url, NULL, NULL, SW_SHOWNORMAL)) > 32) return 0;
	}
	SetDlgItemText(IDC_TEXT_STATUS, FbeLoadRuntimeStringByKey(L"fbe.about.release_page_failed", L"Unable to open release page"));
	return 0;
}

LRESULT CAboutDlg::OnUpdate(WORD, WORD /* unused: wID */, HWND, BOOL&)
{
	if (!m_UpdateURL.IsEmpty())
	{
		SetUpdateButtonVisible(false);
		DeleteAllDownload();

		SetDlgItemText(IDC_TEXT_STATUS, m_sConnecting);
		
		HTTP_SEND_HEADER ht = PrepareHeader(m_UpdateURL);

		// clear stringstream
		m_file.str("");

		m_TotalDownloadSize = 0;
		int   nTaskID = AddDownload(ht);
		m_monitor.reset (new CDownloadMonitor(m_hWnd, nTaskID));
		m_UpdatePict.StartAnimation();
	}
	return 0L;
}

void CAboutDlg::OnAfterDownloadConnected (FCHttpDownload* pTask)
{
    const HTTP_RESPONSE_INFO   & resp = pTask->GetResponseInfo();

    const int maximumSize = GetMaximumDownloadSize(pTask->GetURL());
	CString effectiveUrl = resp.m_effective_url;
	if (effectiveUrl.IsEmpty())
		effectiveUrl = pTask->GetURL();
	CString trace;
	trace.Format(
		L"connected: status=%d content_length=%d url=%s effective=%s",
		resp.m_status_code,
		resp.m_content_length,
		pTask->GetURL().GetString(),
		effectiveUrl.GetString());
	AppendUpdateTrace(trace);
    if (resp.m_status_code == 0 ||
        !IsHttpsUrl(effectiveUrl) ||
        resp.m_content_length > maximumSize)
    {
		trace.Format(
			L"reject response: status=%d content_length=%d maximum=%d effective=%s",
			resp.m_status_code,
			resp.m_content_length,
			maximumSize,
			effectiveUrl.GetString());
		AppendUpdateTrace(trace);
        SetDlgItemText (IDC_TEXT_STATUS, m_sCantConnect);
        DeleteDownload (pTask->GetTaskID());
		m_UpdatePict.SetBitmap(m_StatusBitmaps[2]);
        return;
    }

#ifdef DOWNLOAD_STATISTIC
    // total length
    CString   totalLength(L"Unknow");
    int   nTotal = resp.m_content_length;
    if (nTotal)
    {
        totalLength.Format(L"%d Kb", (int)nTotal/1024.0);
    }
#endif
}

bool CAboutDlg::AcceptReceivedData (FCHttpDownload* pTask)
{
    BYTE *p;
    int n;

    pTask->PopReceived(p, n);
    if (p)
    {
		const int maximumSize = GetMaximumDownloadSize(pTask->GetURL());
		if (n < 0 || m_TotalDownloadSize > maximumSize - n)
		{
			delete[] p;
			return false;
		}
		m_file.write ((const char*) p, n);
        delete[] p;
		m_TotalDownloadSize += n;
    }
	return true;
}

LRESULT CAboutDlg::OnUpdateProgressUI (UINT, WPARAM wParam, LPARAM /* unused: lParam */, BOOL& /* unused: bHandled */)
{
    if (!m_monitor.get())
        return 0;

    FCHttpDownload *p = FindDownload((int)wParam);
    if (!p)
    {
        m_monitor.reset();
        return 0;
    }

    if (!AcceptReceivedData(p))
	{
		const int taskID = p->GetTaskID();
		DeleteDownload(taskID);
		m_monitor.reset();
		m_UpdatePict.SetBitmap(m_StatusBitmaps[2]);
		SetDlgItemText(IDC_TEXT_STATUS, m_sDownloadError);
		return 0;
	}

	// show percent only for update download
	if (m_UpdateReady)
	{
		CString currPercent;
		// download
		int nDownload = p->GetDownloadByte();
		int nTotal = p->GetResponseInfo().m_content_length;
		if (nTotal)
		{
			int   nPercent = (int)(100 * (INT64)nDownload / nTotal);
			currPercent.Format(m_sDownloadedFrom, (int)ceil(nDownload/1024.0), (int)ceil(nTotal/1024.0), nPercent);
		}
		else
		{
			currPercent.Format(m_sDownloaded, (int)ceil(nDownload/1024.0));
		}
		SetDlgItemText (IDC_TEXT_STATUS, currPercent);
	}
	
#ifdef DOWNLOAD_STATISTIC
    // current speed
    currSpeed.Format(L"%d Kb / S", (int)ceil(p->GetCurrentSpeed()/1024.0));
    // average speed
    avgSpeed.Format(L"%d Kb / S", (int)ceil(p->GetAverageSpeed()/1024.0));
#endif
    return 0;
}

void CAboutDlg::FinishUpdateStatus (FCHttpDownload* pTask)
{
	bool bStatus = false;
    const HTTP_RESPONSE_INFO   & resp = pTask->GetResponseInfo();
	const std::streamoff downloadPosition = m_file.tellp();
	const int nDownload = downloadPosition <= 0 ? 0 :
		(downloadPosition > INT_MAX ? INT_MAX : static_cast<int>(downloadPosition));

    CString s = m_sDownloadError;
    switch (resp.m_status_code)
    {
         case HTTP_STATUS_OK :
         case HTTP_STATUS_PARTIAL_CONTENT :
             if (resp.m_content_length > 0)
             {
				 if (resp.m_content_length == nDownload) bStatus = true;
             }
             else
             {
                 if (resp.m_final_read_result) bStatus = true;
             }

             // range request
             if (pTask->GetSendHeader().m_start && (resp.m_status_code == HTTP_STATUS_OK))
             {
                 s += m_sNotSupportRange;
             }
             break;

        case HTTP_STATUS_NOT_FOUND :
            s = m_sError404;
            break;

        case HTTP_STATUS_FORBIDDEN :
            s = m_sError403; 
            break;

        case HTTP_STATUS_PROXY_AUTH_REQ :
            s = m_sError407;
            break;

        default :
			s.Format(m_sDownloadErrorStatus, resp.m_status_code);
            break;
    }

	CString trace;
	trace.Format(
		L"finish status: status=%d content_length=%d downloaded=%d final_read=%d accepted=%d",
		resp.m_status_code,
		resp.m_content_length,
		nDownload,
		resp.m_final_read_result,
		bStatus ? 1 : 0);
	AppendUpdateTrace(trace);

    // Calculate the checksum before writing or executing the downloaded file.
	if (bStatus)
	{
		const string data = m_file.str();
		m_DownloadedSHA256 = data.empty() || data.size() > INT_MAX
			? CString()
			: FCCrypt::Get_SHA256(data.data(), static_cast<int>(data.size()));
	}
	else 
	{
		m_UpdatePict.SetBitmap(m_StatusBitmaps[2]);
		SetDlgItemText (IDC_TEXT_STATUS, s);
	}
}

void CAboutDlg::OnAfterDownloadFinish (FCHttpDownload* pTask)
{
	BOOL b;
    OnUpdateProgressUI (0, (WPARAM)pTask->GetTaskID(), 0, b);

    FinishUpdateStatus (pTask);

	// process XML update file
	if (pTask->GetURL().CompareNoCase(m_UpdateManifestURL) == 0)
	{
		bool manifestHandled = false;
		try
		{
			const string manifestData = m_file.str();
			CString manifestText = DecodeUtf8OrAnsi(manifestData);
			CString trace;
			trace.Format(
				L"manifest bytes=%u chars=%d",
				static_cast<unsigned int>(manifestData.size()),
				manifestText.GetLength());
			AppendUpdateTrace(trace);

			MSXML2::IXMLDOMDocument2Ptr xmlDoc(U::CreateDocument(false));
			xmlDoc->put_async(VARIANT_FALSE);
			xmlDoc->put_validateOnParse(VARIANT_FALSE);
			xmlDoc->put_resolveExternals(VARIANT_FALSE);
			xmlDoc->setProperty(L"ProhibitDTD", _variant_t(VARIANT_TRUE));

			_bstr_t str(manifestText);
			if (xmlDoc->loadXML(str) == VARIANT_TRUE && !xmlDoc->doctype)
			{
				MSXML2::IXMLDOMElementPtr root = xmlDoc->GetdocumentElement();
				CString availableVersion;
				CString releaseTag;
				CString releaseType;
				CString beta;
				CString updateURL;
				CString updateSHA256;
				CString rootName;
				if (root)
				{
					if (root->baseName.length() > 0)
						rootName = static_cast<const wchar_t*>(root->baseName);
					else
						rootName = static_cast<const wchar_t*>(root->nodeName);
				}
				const bool rootOk = rootName.CompareNoCase(L"FBE") == 0;
				bool versionOk = rootOk && GetUniqueNodeText(root, L"Version", availableVersion);
				bool releaseTagOk = rootOk && GetUniqueNodeText(root, L"ReleaseTag", releaseTag);
				bool releaseTypeOk = rootOk && GetUniqueNodeText(root, L"ReleaseType", releaseType);
				bool betaOk = rootOk && GetUniqueNodeText(root, L"Beta", beta);
				bool legacyManifest = false;
				const bool urlOk = rootOk && GetArtifact(root, updateURL, updateSHA256, legacyManifest);
				const bool shaOk = urlOk;
				// Legacy manifests predate ReleaseTag and describe stable releases only.
				if (legacyManifest && versionOk) { releaseTag.Format(L"v%s", availableVersion.GetString()); releaseTagOk = true; releaseType = L"stable"; releaseTypeOk = true; beta = L"false"; betaOk = true; }


				trace.Format(
					L"manifest checks: root=%s rootOk=%d versionOk=%d urlOk=%d shaOk=%d isVersion=%d",
					rootName.GetString(),
					rootOk ? 1 : 0,
					versionOk ? 1 : 0,
					urlOk ? 1 : 0,
					shaOk ? 1 : 0,
					IsValidUpdateVersion(availableVersion) ? 1 : 0);
				AppendUpdateTrace(trace);

				if (rootOk &&
					versionOk &&
					urlOk &&
					shaOk &&
					releaseTagOk && releaseTypeOk && betaOk &&
					IsValidUpdateVersion(availableVersion) &&
					IsValidReleaseTag(releaseTag) &&
					releaseTag.Mid(1) == availableVersion &&
					(releaseType.CompareNoCase(L"stable") == 0 || releaseType.CompareNoCase(L"prerelease") == 0) &&
					((releaseType.CompareNoCase(L"stable") == 0 && beta.CompareNoCase(L"false") == 0) ||
					 (releaseType.CompareNoCase(L"prerelease") == 0 && beta.CompareNoCase(L"true") == 0)) &&
					((releaseType.CompareNoCase(L"stable") == 0 && !IsPrereleaseUpdateVersion(availableVersion)) ||
					 (releaseType.CompareNoCase(L"prerelease") == 0 && IsPrereleaseUpdateVersion(availableVersion))) &&
					(_Settings.GetUpdateChannel() != UpdateChannel::Stable || releaseType.CompareNoCase(L"stable") == 0))
				{
					trace.Format(
						L"manifest parsed: version=%s url=%s sha256=%s",
						availableVersion.GetString(),
						updateURL.GetString(),
						updateSHA256.GetString());
					AppendUpdateTrace(trace);
					trace.Format(L"channel=%s manifest=%s current=%S available=%s releaseTag=%s releaseType=%s",
						_Settings.GetUpdateChannel() == UpdateChannel::Prerelease ? L"prerelease" : L"stable",
						m_UpdateManifestURL.GetString(), build_release_version, availableVersion.GetString(),
						releaseTag.GetString(), releaseType.GetString());
					AppendUpdateTrace(trace);
					if (CompareUpdateVersions(availableVersion, CString(build_release_version)) > 0)
					{
						CString path = updateURL;
						const int queryPosition = path.FindOneOf(L"?#");
						if (queryPosition >= 0)
							path = path.Left(queryPosition);
						const CString extension(ATLPath::FindExtension(path));

						const bool portable = DeploymentContext::CurrentMode() == DeploymentContext::Mode::Portable;
						const CString assetVersion = GetUpdateAssetVersion(availableVersion);
						if (IsTrustedUpdateUrl(updateURL, releaseTag, assetVersion) &&
							extension.CompareNoCase(portable ? L".zip" : L".exe") == 0 &&
							IsSHA256(updateSHA256))
						{
							m_UpdateReady = true;
							m_UpdateURL = updateURL;
							m_UpdateSHA256 = updateSHA256;
							m_UpdateReleaseTag = releaseTag;
							CString newVersionStatus;
							newVersionStatus.Format(FbeLoadRuntimeStringByKey(
								L"fbe.about.new_version_available", L"A new version %s of FBE is available."),
								availableVersion.GetString());
							SetDlgItemText(IDC_TEXT_STATUS, newVersionStatus);
							m_UpdatePict.SetBitmap(m_StatusBitmaps[1]);
							SetUpdateButtonVisible(true);
							SetWhatsNewButtonVisible(true);
							AppendUpdateTrace(L"updateAvailable=1");
							manifestHandled = true;
						}
						else
						{
							AppendUpdateTrace(L"manifest rejected: untrusted update URL, extension or SHA256");
							SetDlgItemText(IDC_TEXT_STATUS, m_sDownloadError);
							m_UpdatePict.SetBitmap(m_StatusBitmaps[2]);
						}
					}
					else 
					{
						AppendUpdateTrace(L"manifest accepted: current version is latest");
						AppendUpdateTrace(L"updateAvailable=0");
						SetDlgItemText (IDC_TEXT_STATUS, m_sHaveLatestVersion);
						m_UpdatePict.SetBitmap(m_StatusBitmaps[0]);
						manifestHandled = true;
					}
				}
				else
				{
					AppendUpdateTrace(L"manifest rejected: missing root, required nodes or version format");
				}
			}
			else
			{
				MSXML2::IXMLDOMParseErrorPtr parseError = xmlDoc->parseError;
				CString reason;
				if (parseError)
					reason = static_cast<const wchar_t*>(parseError->reason);
				trace.Format(L"manifest XML load failed: %s", reason.GetString());
				AppendUpdateTrace(trace);
			}
		}
		catch (const _com_error& error)
		{
			CString trace;
			trace.Format(L"manifest COM exception: 0x%08X", static_cast<unsigned int>(error.Error()));
			AppendUpdateTrace(trace);
		}
		if (!manifestHandled)
		{
			AppendUpdateTrace(L"manifest handling failed");
			SetDlgItemText(IDC_TEXT_STATUS, m_sDownloadError);
			m_UpdatePict.SetBitmap(m_StatusBitmaps[2]);
		}
	}
	// else process downloaded executable
	else
	{
		if (IsSHA256(m_UpdateSHA256) &&
			m_DownloadedSHA256.CompareNoCase(m_UpdateSHA256) == 0)
		try
		{
			SetDlgItemText (IDC_TEXT_STATUS, m_sDownloadCompleted);
			m_UpdatePict.SetBitmap(m_StatusBitmaps[0]);
			DeleteAllDownload();

			CString filename;
			if (!SaveVerifiedUpdate(m_file.str(), filename))
				throw E_FAIL;
			SetDlgItemText (IDC_TEXT_STATUS, m_sDownloadReady);

			if (DeploymentContext::CurrentMode() == DeploymentContext::Mode::Portable)
			{
				if (reinterpret_cast<INT_PTR>(ShellExecute(m_hWnd, L"open", filename, nullptr, nullptr, SW_SHOWNORMAL)) <= 32)
					throw E_FAIL;
			}
			else
				RunUpdate(filename);
		}
		catch (...)
		{
			SetDlgItemText(IDC_TEXT_STATUS, m_sDownloadError);
			m_UpdatePict.SetBitmap(m_StatusBitmaps[2]);
		}
		// wrong checksum
		else
		{
			m_UpdatePict.SetBitmap(m_StatusBitmaps[2]);
			SetDlgItemText (IDC_TEXT_STATUS, m_sIncorrectChecksum);
		}
	}
}

HTTP_SEND_HEADER CAboutDlg::PrepareHeader(const CString& url)
{
	HTTP_SEND_HEADER ht;
    ht.m_url = url;
	CString userAgent;
	userAgent.Format(L"FictionBookEditorNext/%S", build_release_version);
    ht.m_user_agent = userAgent;
    ht.m_start = 0;
    ht.m_header.Empty();
    ht.m_open_flag = INTERNET_FLAG_RELOAD |
        INTERNET_FLAG_NO_CACHE_WRITE |
        INTERNET_FLAG_PRAGMA_NOCACHE |
        INTERNET_FLAG_NO_UI |
        INTERNET_FLAG_NO_COOKIES |
        INTERNET_FLAG_NO_AUTH |
        INTERNET_FLAG_KEEP_CONNECTION |
        INTERNET_FLAG_SECURE;
/*  ht.m_proxy_ip = DlgSetProxy::s_task.m_proxy_ip;
    ht.m_proxy_port = DlgSetProxy::s_task.m_proxy_port;
    ht.m_proxy_username = DlgSetProxy::s_task.m_proxy_username;
    ht.m_proxy_password = DlgSetProxy::s_task.m_proxy_password; */
	return ht;
}

LRESULT CAboutDlg::OnGetMinMaxInfo(UINT, WPARAM, LPARAM lParam, BOOL&)
{
	if (!m_bAllowResize)
	{
		RECT rect;
		GetWindowRect(&rect);
		LPMINMAXINFO pMMI = (LPMINMAXINFO)lParam;
		pMMI->ptMaxTrackSize.x = rect.right - rect.left;
		pMMI->ptMaxTrackSize.y = rect.bottom - rect.top;
		pMMI->ptMinTrackSize.x = rect.right - rect.left;
		pMMI->ptMinTrackSize.y = rect.bottom - rect.top;
	}
	return TRUE;
}

LRESULT CAboutDlg::OnSize(UINT, WPARAM state, LPARAM, BOOL& handled)
{
	if (m_glLogo.IsWindow())
	{
		const bool animate = state != SIZE_MINIMIZED && m_glLogo.IsWindowVisible();
		m_glLogo.SetAnimationVisible(animate);
		SetFpsTracking(animate);
		if (m_bAllowResize && state != SIZE_MINIMIZED)
		{
			RECT rect{};
			GetClientRect(&rect);
			m_glLogo.SetWindowPos(nullptr, &rect, SWP_NOZORDER | SWP_NOACTIVATE);
		}
	}
	handled = FALSE;
	return 0;
}

void CAboutDlg::SetFpsTracking(bool active)
{
	if (active && m_bAllowResize && !IsIconic() && !m_glLogo.OpenGLError())
	{
		if (m_fpsSampleTime || !SetTimer(SceneFpsTimer, 1000)) return;
		m_fpsSampleFrames = m_glLogo.FramesPresented();
		m_fpsSampleTime = GetTickCount64();
	}
	else if (m_fpsSampleTime)
	{
		KillTimer(SceneFpsTimer);
		m_fpsSampleTime = 0;
		m_sceneFps = -1;
		RefreshSceneCaption();
	}
}

void CAboutDlg::RefreshSceneCaption()
{
	const CString& base = m_bAllowResize ? m_sLogoCaption : m_AboutCaption;
	if (!m_bAllowResize || m_sceneFps < 0)
		SetWindowText(base);
	else
	{
		CString title;
		title.Format(L"%s — %d FPS", base.GetString(), m_sceneFps);
		SetWindowText(title);
	}
}

LRESULT CAboutDlg::OnSceneFpsTimer(UINT, WPARAM timer, LPARAM, BOOL& handled)
{
	if (timer != SceneFpsTimer)
	{
		handled = FALSE;
		return 0;
	}
	if (!m_fpsSampleTime || !m_glLogo.IsWindow() || m_glLogo.OpenGLError()) return 0;
	const auto now = GetTickCount64();
	const auto elapsed = now - m_fpsSampleTime;
	if (!elapsed) return 0;
	const auto total = m_glLogo.FramesPresented();
	const auto frames = total - m_fpsSampleFrames;
	const auto fps = static_cast<int>((frames * 1000ULL + elapsed/2) / elapsed);
	m_fpsSampleFrames = total;
	m_fpsSampleTime = now;
	if (m_sceneFps != fps)
	{
		m_sceneFps = fps;
		RefreshSceneCaption();
	}
	return 0;
}

void CAboutDlg::SetUpdateButtonVisible(bool visible)
{
	m_showUpdate = visible;
	m_UpdateButton.ShowWindow(visible && !m_bAllowResize ? SW_SHOW : SW_HIDE);
}

void CAboutDlg::SetWhatsNewButtonVisible(bool visible)
{
	m_showWhatsNew = visible;
	m_WhatsNewButton.ShowWindow(visible && !m_bAllowResize ? SW_SHOW : SW_HIDE);
}

namespace
{
	constexpr int AboutControls[] = {IDOK, IDC_PIC_UPDATE, IDC_TEXT_STATUS, IDC_CONTRIBS,
		IDC_STATIC_AB_APPICON, IDC_STATIC_AB_APPNAMEVER, IDC_BUILDSTAMP, IDC_SYSLINK_AB_LINKS,
		IDC_STATIC_BUILD};
}

LRESULT CAboutDlg::OnResizeOpenGLWindow(UINT, WPARAM, LPARAM, BOOL&)
{
	if (!m_glLogo.IsWindow() || m_glLogo.OpenGLError()) return 0;
	if (m_bAllowResize)
	{
		RestoreAboutLayout();
		return 0;
	}

	GetWindowRect(&m_SaveRect);
	m_glLogo.GetWindowRect(&m_LogoRect);
	ScreenToClient(&m_LogoRect);
	m_savedMonitor = ::MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST);
	m_savedDpi = UiMetrics::DpiForWindow(m_hWnd);
	m_bAllowResize = true;
	for (int control : AboutControls)
		GetDlgItem(control).ShowWindow(SW_HIDE);
	SetUpdateButtonVisible(m_showUpdate);
	SetWhatsNewButtonVisible(m_showWhatsNew);
	RECT rect{};
	GetClientRect(&rect);
	m_glLogo.SetWindowPos(nullptr, &rect, SWP_NOZORDER | SWP_NOACTIVATE);
	m_glLogo.SetFocus();
	SetFpsTracking(true);
	RefreshSceneCaption();
	ModifyStyle(0, WS_MAXIMIZEBOX, SWP_FRAMECHANGED);
	return 0;
}

void CAboutDlg::RestoreAboutLayout()
{
	const HMONITOR currentMonitor = ::MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST);
	const UINT dpi = UiMetrics::DpiForWindow(m_hWnd);
	const auto scale = [this, dpi](int pixels) { return MulDiv(pixels, dpi, m_savedDpi); };
	RECT dialog = m_SaveRect;
	if (currentMonitor != m_savedMonitor || dpi != m_savedDpi)
	{
		const int width = scale(m_SaveRect.right - m_SaveRect.left);
		const int height = scale(m_SaveRect.bottom - m_SaveRect.top);
		MONITORINFO monitor{};
		monitor.cbSize = sizeof(monitor);
		if (::GetMonitorInfo(currentMonitor, &monitor))
		{
			const RECT& work = monitor.rcWork;
			if (currentMonitor != m_savedMonitor)
			{
				dialog.left = work.left + (work.right - work.left - width) / 2;
				dialog.top = work.top + (work.bottom - work.top - height) / 2;
			}
			dialog.left = std::clamp(dialog.left, work.left, (std::max)(work.left, work.right - width));
			dialog.top = std::clamp(dialog.top, work.top, (std::max)(work.top, work.bottom - height));
		}
		dialog.right = dialog.left + width;
		dialog.bottom = dialog.top + height;
	}
	const RECT logo{scale(m_LogoRect.left), scale(m_LogoRect.top),
		scale(m_LogoRect.right), scale(m_LogoRect.bottom)};
	if (IsZoomed()) ShowWindow(SW_RESTORE);
	ModifyStyle(WS_MAXIMIZEBOX, 0, SWP_FRAMECHANGED);
	SetWindowPos(nullptr, &dialog, SWP_NOZORDER | SWP_NOACTIVATE);
	m_bAllowResize = false;
	SetFpsTracking(false);
	if (m_glLogo.IsWindow())
		m_glLogo.SetWindowPos(nullptr, &logo, SWP_NOZORDER | SWP_NOACTIVATE);
	for (int control : AboutControls)
		GetDlgItem(control).ShowWindow(SW_SHOW);
	SetUpdateButtonVisible(m_showUpdate);
	SetWhatsNewButtonVisible(m_showWhatsNew);
	RefreshSceneCaption();
}

void CAboutDlg::ShowStaticBanner()
{
	if (m_bAllowResize) RestoreAboutLayout();
	SetFpsTracking(false);
	m_glLogo.Stop();
	if (m_glLogo.IsWindow()) m_glLogo.UnsubclassWindow(TRUE);
	GetDlgItem(IDC_AB_BANNER).ShowWindow(SW_HIDE);
	GetDlgItem(IDC_AB_STATIC_BANNER).ShowWindow(SW_SHOW);
}

LRESULT CAboutDlg::OnOpenGLBannerFailed(UINT, WPARAM, LPARAM, BOOL&)
{
	ShowStaticBanner();
	GetDlgItem(IDOK).SetFocus();
	return 0;
}

namespace
{
	class AboutSceneTestHost : public CWindowImpl<AboutSceneTestHost>
	{
	public:
		DECLARE_WND_CLASS(L"FbeAboutSceneTestHost")

		BEGIN_MSG_MAP(AboutSceneTestHost)
			COMMAND_ID_HANDLER(ID_APP_ABOUT, OnAbout)
			MESSAGE_HANDLER(WM_DESTROY, OnDestroy)
		END_MSG_MAP()

	private:
		bool dialogOpen = false;

		LRESULT OnAbout(WORD, WORD, HWND, BOOL&)
		{
			if (!dialogOpen)
			{
				dialogOpen = true;
				CAboutDlg dialog;
				dialog.DoModal(m_hWnd);
				dialogOpen = false;
			}
			return 0;
		}

		LRESULT OnDestroy(UINT, WPARAM, LPARAM, BOOL&)
		{
			PostQuitMessage(0);
			return 0;
		}
	};
}

int RunAboutSceneTestHost()
{
	// Drive the production dialog in an isolated runtime without starting MSHTML.
	CMessageLoop loop;
	AboutSceneTestHost host;
	RECT size{80, 80, 440, 290};
	if (!host.Create(nullptr, &size, L"FBE", WS_OVERLAPPEDWINDOW))
		return 1;
	_Module.AddMessageLoop(&loop);
	host.ShowWindow(SW_SHOW);
	const int result = loop.Run();
	_Module.RemoveMessageLoop();
	return result;
}

bool CAboutDlg::SaveVerifiedUpdate(const std::string& data, CString& filename)
{
	wchar_t tempDirectory[MAX_PATH];
	const DWORD tempLength = ::GetTempPath(_countof(tempDirectory), tempDirectory);
	if (tempLength == 0 || tempLength >= _countof(tempDirectory))
		return false;

	GUID updateId;
	if (FAILED(::CoCreateGuid(&updateId)))
		return false;

	wchar_t updateIdText[40];
	if (::StringFromGUID2(updateId, updateIdText, _countof(updateIdText)) == 0)
		return false;

	filename.Format(L"%sFBENext-update-%s.%s", tempDirectory, updateIdText,
		DeploymentContext::CurrentMode() == DeploymentContext::Mode::Portable ? L"zip" : L"exe");
	HANDLE file = ::CreateFile(
		filename,
		GENERIC_WRITE,
		0,
		NULL,
		CREATE_NEW,
		FILE_ATTRIBUTE_TEMPORARY,
		NULL);
	if (file == INVALID_HANDLE_VALUE)
	{
		filename.Empty();
		return false;
	}

	bool saved = true;
	size_t position = 0;
	while (position < data.size())
	{
		const DWORD chunkSize = static_cast<DWORD>(
			min<size_t>(data.size() - position, MAXDWORD));
		DWORD written = 0;
		if (!::WriteFile(file, data.data() + position, chunkSize, &written, NULL) ||
			written != chunkSize)
		{
			saved = false;
			break;
		}
		position += written;
	}

	if (saved && !::FlushFileBuffers(file))
		saved = false;
	::CloseHandle(file);

	if (saved)
	{
		const CString fileSHA256 = CalculateFileSHA256(filename);
		saved = !fileSHA256.IsEmpty() &&
			fileSHA256.CompareNoCase(m_UpdateSHA256) == 0;
	}

	if (!saved)
	{
		::DeleteFile(filename);
		filename.Empty();
	}
	return saved;
}

void CAboutDlg::RunUpdate(const CString& filename)
{
	if (U::MessageBox(MB_YESNO | MB_ICONEXCLAMATION, IDR_MAINFRAME,
		IDS_UPDATE_CLOSE, static_cast<LPCWSTR>(filename)) != IDYES)
	{
		::DeleteFile(filename);
		return;
	}

	const CString fileSHA256 = CalculateFileSHA256(filename);
	if (fileSHA256.IsEmpty() ||
		fileSHA256.CompareNoCase(m_UpdateSHA256) != 0)
	{
		::DeleteFile(filename);
		m_UpdatePict.SetBitmap(m_StatusBitmaps[2]);
		SetDlgItemText(IDC_TEXT_STATUS, m_sIncorrectChecksum);
		return;
	}

	HINSTANCE hInst = ShellExecute(0, L"open", filename, 0, 0, SW_SHOW);
	if ((INT_PTR)hInst > 32)
		::PostMessage(GetParent().m_hWnd, WM_CLOSE, 0, 0);
	else
		::DeleteFile(filename);
}
