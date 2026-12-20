#include "stdafx.h"

#include <windows.h>
#include <commctrl.h>
#include <assert.h>
#include <tchar.h>

#include <map>
#include <string>
#include <vector>

#include "resource.h"
#include "../common/BuildArchitecture.h"
#include "../common/win32/DialogWorkAreaFit.h"
#include "../common/win32/WindowIcons.h"
#include "..\common\RuntimeLocalizationCommon.h"

CAppModule _Module;

enum VState {
	UNCHECKED, VALID, INVALID
};

struct FileInfo {
	BSTR		  filename;
	BSTR		  errmsg;
	FILETIME	  timestamp;
	ULARGE_INTEGER  size;
	VState	  state;
};

// dialog box resizing support
enum SizeMode {
	BL, BR, BS, BT = BL, BB = BR
};

struct ControlInfo {
	int	      id;
	SizeMode    borders[4]; // left, top, right, bottom
	int	      flags; // redraw flags
	RECT	      rc;
};

static ControlInfo  g_controls[] = {
	{ IDC_FILELIST,{ BL, BT, BR, BB } },
	{ IDC_MSG,{ BL, BB, BR, BB }, TRUE },
	{ IDC_VALIDATE,{ BR, BB, BS, BS }, TRUE },
	{ IDCANCEL,{ BR, BB, BS, BS }, TRUE },
	{ IDC_STATUS,{ BL, BB, BR, BB }, TRUE },
};
#define NCONTROLS (sizeof(g_controls)/sizeof(g_controls[0]))

class CMainDlg : public CDialogImpl<CMainDlg>, public CDialogResize<CMainDlg>
{
public:
	enum { IDD = IDD_MAIN };

	CMainDlg()
		: m_timer(0)
		, m_stop(false)
		, m_validating(false)
		, m_layoutReady(false)
		, m_fileList(NULL)
		, m_listItems(0)
		, m_listMax(0) {
	}

	BEGIN_MSG_MAP(CMainDlg)
		MESSAGE_HANDLER(WM_INITDIALOG, OnInitDialog)
		COMMAND_ID_HANDLER(IDCANCEL, OnCancel)
		COMMAND_ID_HANDLER(IDC_VALIDATE, OnValidate)
		MESSAGE_HANDLER(WM_TIMER, OnTimer)
		MESSAGE_HANDLER(WM_SIZE, OnSize)
		NOTIFY_HANDLER(IDC_FILELIST, LVN_GETDISPINFO, OnLvnGetdispinfoFilelist)
		NOTIFY_HANDLER(IDC_FILELIST, LVN_ITEMCHANGED, OnLvnItemchangedFilelist)
		CHAIN_MSG_MAP(CDialogResize<CMainDlg>)
		MESSAGE_HANDLER(WM_DESTROY, OnDestroy)
	END_MSG_MAP()

	BEGIN_DLGRESIZE_MAP(CMainDlg)
		DLGRESIZE_CONTROL(IDC_FILELIST, DLSZ_SIZE_X | DLSZ_SIZE_Y)
		DLGRESIZE_CONTROL(IDC_MSG, DLSZ_SIZE_X | DLSZ_MOVE_Y)
		DLGRESIZE_CONTROL(IDC_VALIDATE, DLSZ_MOVE_X | DLSZ_MOVE_Y)
		DLGRESIZE_CONTROL(IDCANCEL, DLSZ_MOVE_X | DLSZ_MOVE_Y)
		DLGRESIZE_CONTROL(IDC_STATUS, DLSZ_SIZE_X | DLSZ_MOVE_Y)
	END_DLGRESIZE_MAP()

	LRESULT OnInitDialog(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
	LRESULT OnDestroy(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
	LRESULT OnCancel(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnValidate(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnTimer(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
	LRESULT OnSize(UINT /*uMsg*/, WPARAM wParam, LPARAM lParam, BOOL& /*bHandled*/);
	LRESULT OnLvnGetdispinfoFilelist(int /*idCtrl*/, LPNMHDR pNMHDR, BOOL& /*bHandled*/);
	LRESULT OnLvnItemchangedFilelist(int /*idCtrl*/, LPNMHDR pNMHDR, BOOL& /*bHandled*/);

	FbeWin32::DialogWorkAreaFit m_workAreaFit;
	FbeWin32::WindowIcons m_captionIcons;
	CPath m_pathSchema;
	UINT_PTR m_timer;
	bool m_stop;
	bool m_validating;
	bool m_layoutReady;
	FileInfo* m_fileList;
	int m_listItems;
	int m_listMax;

	void   ValidateFiles();
	void   ScanDirectory(const wchar_t *filename);
	void   AddFile(const wchar_t *filename);
	void   ProcessCommandLine();
	void   SetItemState(int idx, FileInfo *fi, VState state);
	void   SetCOMError(int idx, FileInfo *fi, _com_error& e);
	bool   GetSchemaFile();
	void   AddFileInfo(const wchar_t *filename, DWORD attr, FILETIME ft,
		DWORD szLow, DWORD szHigh);
	void   FreeFileData();
	void ScreenToClient(HWND hWnd, RECT& rc);
	void SizeInit(HWND hDlg, ControlInfo *ii, int nitems);
	void SizeDialog(HWND hDlg, ControlInfo *ii, int nitems);
	void DoEvents();
	int FindListViewItemByParam(LPARAM itemParam);
	bool GetFileMetadata(const wchar_t* filename, FILETIME& ft, ULARGE_INTEGER& size) const;
	void ClearErrorMessage(FileInfo* fi);
	void UpdateFileColumnWidth();
	void FitActionButtons();
};

enum {
  INIT_TIMER=1
};

static const wchar_t	*FBNS=L"http://www.gribuser.ru/xml/fictionbook/2.0";
static int		FBNS_len;
static const wchar_t	*XLINKNS=L"http://www.w3.org/1999/xlink";
static int		XLINKNS_len;

struct RuntimeStringBinding {
  UINT id;
  const wchar_t* key;
};

static const RuntimeStringBinding g_runtimeStringBindings[] = {
  { IDS_ERROR, L"fbv.error.caption" },
  { IDS_CANNOT_LOAD_SCHEMA, L"fbv.error.cannot_load_schema" },
  { IDS_COM_ERROR_FORMAT, L"fbv.error.com_format" },
  { IDS_SHELL_VALIDATE_VERB, L"fbv.shell.validate" },
  { IDS_STATUS_DONE, L"fbv.status.done" },
  { IDS_STATUS_SCANNING, L"fbv.status.scanning" },
  { IDS_BUTTON_STOP, L"fbv.button.stop" },
  { IDS_BUTTON_REVALIDATE, L"fbv.button.revalidate" },
  { IDS_COLUMN_FILE_NAME, L"fbv.column.file_name" },
  { IDS_VALIDATION_NO_ERRORS, L"fbv.validation.no_errors" },
  { IDS_SAX_ERROR_LOCATION, L"fbv.error.sax_location" },
  { IDS_BUTTON_EXIT, L"fbv.button.exit" },
};

static std::map<UINT, CStringW> g_runtimeFbStrings;

static void LoadRuntimeFbStrings()
{
  FbeRuntimeLocalization::LoadRuntimeStringFiles(::GetModuleHandleW(NULL), L"fbv.json", g_runtimeStringBindings, _countof(g_runtimeStringBindings), g_runtimeFbStrings);
}

static CString LoadFbString(UINT id)
{
  std::map<UINT, CStringW>::const_iterator it = g_runtimeFbStrings.find(id);
  if (it != g_runtimeFbStrings.end())
    return it->second;

  CString text;
  text.LoadString(id);
  return text;
}

void CMainDlg::DoEvents()
{
  MSG	msg;

  while (::PeekMessage(&msg,NULL,0,0,PM_REMOVE)) {
    if (!::IsDialogMessage(*this, &msg)) {
      ::TranslateMessage(&msg);
      ::DispatchMessage(&msg);
    }
  }
}

void CMainDlg::AddFileInfo(const wchar_t *filename,DWORD attr,FILETIME ft,
			  DWORD szLow,DWORD szHigh)
{
	(void)attr; // FindFirstFile attribute is not displayed in this view.
  if (m_listItems>=m_listMax) {
    int	  nsize=m_listMax ? m_listMax<<1 : 128;
    void  *nmem=::realloc(m_fileList, nsize*sizeof(m_fileList[0]));
    if (!nmem)
      return;
    m_fileList=(FileInfo*)nmem;
    m_listMax=nsize;
  }

  BSTR allocatedFilename=::SysAllocString(filename);
  if (!allocatedFilename)
    return;

  FileInfo* fi=&m_fileList[m_listItems];

  fi->filename=allocatedFilename;
  fi->timestamp=ft;
  fi->size.LowPart=szLow;
  fi->size.HighPart=szHigh;
  fi->state=UNCHECKED;
  fi->errmsg=NULL;

  ++m_listItems;

  // add to list control
  LVITEM    lvi;
  memset(&lvi,0,sizeof(lvi));
  lvi.mask=LVIF_IMAGE|LVIF_PARAM|LVIF_TEXT;
  lvi.iItem=m_listItems-1;
  lvi.pszText=LPSTR_TEXTCALLBACK;
  lvi.lParam=m_listItems-1;

  SendDlgItemMessage(IDC_FILELIST,LVM_INSERTITEM,0,(LPARAM)&lvi);
}

void CMainDlg::AddFile(const wchar_t *filename) {
  DWORD	      attr=::GetFileAttributes(filename);

  if (attr == INVALID_FILE_ATTRIBUTES)
    return;

  if (attr & FILE_ATTRIBUTE_DIRECTORY) {
    ScanDirectory(filename);
    return;
  }

  FILETIME	  ft;
  ULARGE_INTEGER  fs;
  if (!GetFileMetadata(filename, ft, fs))
    return;

  AddFileInfo(filename,attr,ft,fs.LowPart,fs.HighPart);
}

void CMainDlg::ScanDirectory(const wchar_t *filename)
{
  SendDlgItemMessage(IDC_STATUS,SB_SETTEXT,0,(LPARAM)filename);
  DoEvents(); // pump messages

  int		  namelen=lstrlen(filename);
  if (namelen<=0 || namelen>MAX_PATH-5)
    return;

  TCHAR		  buffer[MAX_PATH];
  lstrcpy(buffer,filename);

  if (buffer[namelen-1]!=_T('\\'))
    buffer[namelen++]=_T('\\');
  buffer[namelen]=_T('*');
  buffer[namelen+1]=0;

  WIN32_FIND_DATA fd;
  HANDLE	  hFind=::FindFirstFile(buffer,&fd);
  BOOL		  fNext=TRUE;

  for (;
       hFind!=INVALID_HANDLE_VALUE && fNext && !m_stop;
       fNext=::FindNextFile(hFind,&fd))
  {
    if (lstrcmp(fd.cFileName,_T("."))==0 || lstrcmp(fd.cFileName,_T(".."))==0)
      continue;

    int	  curlen=lstrlen(fd.cFileName);
    if (curlen+namelen>=MAX_PATH)
      continue;

    lstrcpy(buffer+namelen,fd.cFileName);

    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
      ScanDirectory(buffer);
      continue;
    }

    if (curlen>4 && lstrcmpi(fd.cFileName+curlen-4,_T(".fb2"))==0)
      AddFileInfo(buffer,fd.dwFileAttributes,fd.ftLastWriteTime,
	fd.nFileSizeLow,fd.nFileSizeHigh);
  }

  if (hFind!=INVALID_HANDLE_VALUE)
    ::FindClose(hFind);
}

void CMainDlg::ProcessCommandLine() {
  int	    argc;
  wchar_t   **argv=::CommandLineToArgvW(::GetCommandLineW(),&argc);

  int	    base=0;
  if (argc>0) {
    int	  len=lstrlen(argv[0]);
    if (len>4 && lstrcmpiW(argv[0]+len-4,L".exe")==0)
      ++base;
  }

  for (int i=base;i<argc;++i)
    AddFile(argv[i]);

  ::GlobalFree((HGLOBAL)argv);

  if (!m_stop) {
    SendDlgItemMessage(IDC_STATUS,SB_SETTEXT,0,(LPARAM)(LPCTSTR)LoadFbString(IDS_STATUS_DONE));
    ::ShowWindow(GetDlgItem(IDC_VALIDATE),SW_SHOW);
  }
}

void   CMainDlg::FreeFileData() {
  for (int i=0;i<m_listItems;++i) {
    ::SysFreeString(m_fileList[i].filename);
    ::SysFreeString(m_fileList[i].errmsg);
  }

  free(m_fileList);

  m_fileList=NULL;
  m_listItems=m_listMax=0;
}

int CMainDlg::FindListViewItemByParam(LPARAM itemParam)
{
  LVFINDINFO findInfo = {};
  findInfo.flags = LVFI_PARAM;
  findInfo.lParam = itemParam;
  return (int)SendDlgItemMessage(IDC_FILELIST, LVM_FINDITEM, (WPARAM)-1, (LPARAM)&findInfo);
}

bool CMainDlg::GetFileMetadata(const wchar_t* filename, FILETIME& ft, ULARGE_INTEGER& size) const
{
  HANDLE hFile = ::CreateFile(
      filename,
      FILE_READ_ATTRIBUTES,
      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
      NULL,
      OPEN_EXISTING,
      0,
      NULL);
  if (hFile == INVALID_HANDLE_VALUE)
    return false;

  LARGE_INTEGER fileSize = {};
  bool ok = ::GetFileTime(hFile, NULL, NULL, &ft) != 0 &&
      ::GetFileSizeEx(hFile, &fileSize) != 0;
  ::CloseHandle(hFile);
  if (!ok)
    return false;

  size.QuadPart = (ULONGLONG)fileSize.QuadPart;
  return true;
}

void CMainDlg::ClearErrorMessage(FileInfo* fi)
{
  if (!fi)
    return;

  ::SysFreeString(fi->errmsg);
  fi->errmsg = NULL;
}

bool CMainDlg::GetSchemaFile()
{
	TCHAR szExePath[MAX_PATH] = { 0 };
	const DWORD pathLength = ::GetModuleFileName(nullptr, szExePath, _countof(szExePath));
	if (pathLength == 0 || pathLength >= _countof(szExePath))
	{
		AtlTaskDialog(::GetActiveWindow(), IDS_ERROR, IDS_CANNOT_LOAD_SCHEMA, (LPCTSTR)NULL, TDCBF_OK_BUTTON, TD_ERROR_ICON);
		return false;
	}
	m_pathSchema.m_strPath = szExePath;
	m_pathSchema.RemoveFileSpec();
	m_pathSchema.Append(_T("FictionBook.xsd"));


	if (::GetFileAttributes(m_pathSchema) == INVALID_FILE_ATTRIBUTES)
	{
		AtlTaskDialog(::GetActiveWindow(), IDS_ERROR, IDS_CANNOT_LOAD_SCHEMA, (LPCTSTR)NULL, TDCBF_OK_BUTTON, TD_ERROR_ICON);
		return false;
	}

  return true;
}

int WINAPI _tWinMain(HINSTANCE hInstance,HINSTANCE hPrevInstance,
		      LPTSTR lpCmdLine,int nCmdShow)
{
	(void)hPrevInstance;
	(void)lpCmdLine;
	(void)nCmdShow;
  HRESULT hRes = ::CoInitialize(NULL);
  ATLASSERT(SUCCEEDED(hRes));

  FBNS_len=lstrlenW(FBNS);
  XLINKNS_len=lstrlenW(XLINKNS);

  ::DefWindowProc(NULL, 0, 0, 0L);

  LoadRuntimeFbStrings();

  AtlInitCommonControls(ICC_BAR_CLASSES);

  hRes = _Module.Init(NULL, hInstance);
  ATLASSERT(SUCCEEDED(hRes));

  int nRet = 0;
  // BLOCK: Run application
  {
	  CMainDlg dlgMain;
	  nRet = static_cast<int>(dlgMain.DoModal());
  }

  _Module.Term();

  ::CoUninitialize();

  return nRet;
}

void CMainDlg::ScreenToClient(HWND hWnd,RECT& rc)
{
  POINT	  pt1={rc.left,rc.top};
  POINT	  pt2={rc.right,rc.bottom};
  ::ScreenToClient(hWnd,&pt1);
  ::ScreenToClient(hWnd,&pt2);
  rc.left=pt1.x; rc.top=pt1.y;
  rc.right=pt2.x; rc.bottom=pt2.y;
}

void CMainDlg::SizeInit(HWND hDlg, ControlInfo *ii, int nitems)
{
  RECT	cli;
  ::GetClientRect(hDlg,&cli);

  for (;nitems;--nitems,++ii) {
    RECT  rc;
    ::GetWindowRect(::GetDlgItem(hDlg,ii->id),&rc);
    ScreenToClient(hDlg,rc);

    // left
    switch (ii->borders[0]) {
    case BL: ii->rc.left=rc.left-cli.left; break;
    case BR: ii->rc.left=cli.right-rc.left; break;
    default: assert(0); break;
    }

    // top
    switch (ii->borders[1]) {
    case BT: ii->rc.top=rc.top-cli.top; break;
    case BB: ii->rc.top=cli.bottom-rc.top; break;
    default: assert(0); break;
    }

    // right
    switch (ii->borders[2]) {
    case BL: ii->rc.right=rc.right-cli.left; break;
    case BR: ii->rc.right=cli.right-rc.right; break;
    case BS: ii->rc.right=rc.right-rc.left; break;
    }

    // bottom
    switch (ii->borders[3]) {
    case BT: ii->rc.bottom=rc.bottom-cli.top; break;
    case BB: ii->rc.bottom=cli.bottom-rc.bottom; break;
    case BS: ii->rc.bottom=rc.bottom-rc.top; break;
    }
  }
}

void CMainDlg::SizeDialog(HWND hDlg, ControlInfo *ii,int nitems)
{
  RECT	cli;
  ::GetClientRect(hDlg,&cli);

  for (;nitems;--nitems,++ii) {
    RECT    rc;
    ::GetWindowRect(::GetDlgItem(hDlg,ii->id),&rc);
    int	    oldw=rc.right-rc.left;

    // left
    switch (ii->borders[0]) {
    case BL: rc.left=cli.left+ii->rc.left; break;
    case BR: rc.left=cli.right-ii->rc.left; break;
    case BS: assert(0); break;
    }

    // top
    switch (ii->borders[1]) {
    case BT: rc.top=cli.top+ii->rc.top; break;
    case BB: rc.top=cli.bottom-ii->rc.top; break;
    case BS: assert(0);
    }

    // right
    switch (ii->borders[2]) {
    case BL: rc.right=cli.left+ii->rc.right; break;
    case BR: rc.right=cli.right-ii->rc.right; break;
    case BS: rc.right=rc.left+ii->rc.right; break;
    }

    // bottom
    switch (ii->borders[3]) {
    case BT: rc.bottom=cli.top+ii->rc.bottom; break;
    case BB: rc.bottom=cli.bottom-ii->rc.bottom; break;
    case BS: rc.bottom=rc.top+ii->rc.bottom; break;
    }

    int	neww=rc.right-rc.left;

    if (!ii->flags && neww<oldw)
      ::SendDlgItemMessage(hDlg,ii->id,LVM_SETCOLUMNWIDTH,0,
	MAKELPARAM(neww-::GetSystemMetrics(SM_CXVSCROLL)-4,0));

    ::MoveWindow(::GetDlgItem(hDlg,ii->id),
      rc.left,rc.top,rc.right-rc.left,rc.bottom-rc.top,
      TRUE);

    if (!ii->flags && neww>oldw)
      ::SendDlgItemMessage(hDlg,ii->id,LVM_SETCOLUMNWIDTH,0,
	MAKELPARAM(neww-::GetSystemMetrics(SM_CXVSCROLL)-4,0));

    if (ii->flags)
      ::RedrawWindow(::GetDlgItem(hDlg,ii->id),NULL,NULL,
	RDW_ERASE|RDW_INVALIDATE|RDW_UPDATENOW);
  }
}

// SAX error handler
class SAXEH : public ISAXErrorHandler {
public:
  SAXEH() : m_error_msg(0) { }
  ~SAXEH() { ::SysFreeString(m_error_msg); }

  // dummy IUnknown
  STDMETHOD(QueryInterface)(REFIID iid,void **ppvObject) {
    if (iid==IID_IUnknown || iid==__uuidof(ISAXErrorHandler)) {
      *ppvObject=this;
      return S_OK;
    }
    return E_NOINTERFACE;
  }
  STDMETHOD_(ULONG,AddRef)() { return 1; }
  STDMETHOD_(ULONG,Release)() { return 1; }

  // ISAXErrorHandler
  STDMETHOD(error)(ISAXLocator *loc, const wchar_t *msg, HRESULT hr) {
    SetMsg(loc,msg,hr);
    return E_FAIL;
  }
  STDMETHOD(fatalError)(ISAXLocator *loc, const wchar_t *msg, HRESULT hr) {
    SetMsg(loc,msg,hr);
    return E_FAIL;
  }
  STDMETHOD(ignorableWarning)(ISAXLocator *loc, const wchar_t *msg, HRESULT hr) {
    SetMsg(loc,msg,hr);
    return E_FAIL;
  }

  BSTR	    m_error_msg;

  void	  SetMsg(ISAXLocator *loc, const wchar_t *msg,HRESULT hr) {
	(void)hr; // MSXML supplies an HRESULT separately from the formatted message.
    if (m_error_msg)
      return;

	int	  line = 0;
	loc->getLineNumber(&line);
	int	  col = 0;
	loc->getColumnNumber(&col);

    if (line>0 && col>0) {
      wchar_t	buffer[2048];

      CString format = LoadFbString(IDS_SAX_ERROR_LOCATION);
      _snwprintf_s(buffer, _countof(buffer), (LPCTSTR)format,
	  line,col,(const wchar_t*)msg);

      // delete namespace references
      for (wchar_t *cp=buffer;*cp;++cp)
	if (*cp==L'{') {
	  if (wcsncmp(cp+1,FBNS,FBNS_len)==0 && cp[1+FBNS_len]==L'}') {
	    int	  len=lstrlen(cp+FBNS_len+2);
	    memmove(cp,cp+FBNS_len+2,len*sizeof(wchar_t));
	    cp[len]=0;
	    --cp; // restart from copied char
	  } else if (wcsncmp(cp+1,XLINKNS,XLINKNS_len)==0 && cp[1+XLINKNS_len]==L'}') {
	    int	  len=lstrlen(cp+XLINKNS_len+2);
	    memmove(cp,cp+XLINKNS_len+2,len*sizeof(wchar_t));
	    cp[len]=0;
	    --cp; // restart from copied char
	  }
	}

      m_error_msg=::SysAllocString(buffer);
    } else
      m_error_msg=::SysAllocString((const OLECHAR *)msg);
  }
};

void CMainDlg::SetItemState(int idx,FileInfo *fi,VState state) {
  if (fi->state==state)
    return;

  fi->state=state;

  LVITEM	  lvi;
  memset(&lvi,0,sizeof(lvi));

  lvi.iItem=FindListViewItemByParam(idx);
  if (lvi.iItem < 0)
    return;
  lvi.mask=LVIF_IMAGE;
  lvi.iImage=fi->state;

  SendDlgItemMessage(IDC_FILELIST,LVM_SETITEM,0,(LPARAM)&lvi);
}

void CMainDlg::SetCOMError(int idx,FileInfo *fi,_com_error& e) {
  wchar_t    buffer[1024];

  _snwprintf_s(buffer, _countof(buffer),L"COM Error: %x [%s]",
      e.Error(),(const wchar_t *)e.Description());

  ClearErrorMessage(fi);
  fi->errmsg=::SysAllocString(buffer);
  SetItemState(idx,fi,INVALID);
}

void CMainDlg::ValidateFiles() {
  m_validating=true;
  m_stop=false;
  SetDlgItemText(IDC_VALIDATE, LoadFbString(IDS_BUTTON_STOP));

  // create an error handler
  SAXEH     eh;

  try {
    IXMLDOMSchemaCollection2Ptr scol;
    CheckError(scol.CreateInstance(L"Msxml2.XMLSchemaCache.6.0"));

    // load fictionbook schema
	CheckError(scol->add(bstr_t(FBNS), variant_t(m_pathSchema)));

    // create a SAX reader
    ISAXXMLReaderPtr	  rdr;
	CheckError(rdr.CreateInstance(L"Msxml2.SAXXMLReader.6.0"));

    // attach a schema
	CheckError(rdr->putFeature(L"schema-validation", VARIANT_TRUE));
	CheckError(rdr->putProperty(L"schemas", variant_t(scol.GetInterfacePtr())));
	CheckError(rdr->putFeature(L"exhaustive-errors", VARIANT_TRUE));

    CheckError(rdr->putErrorHandler(&eh));

    for (int i=0;!m_stop && i<m_listItems;++i) {
      FileInfo  *fi=&m_fileList[i];

      bool  fDV=fi->state==UNCHECKED;

      if (!fDV) {
	FILETIME	tm;
	ULARGE_INTEGER	sz;
	if (GetFileMetadata(fi->filename, tm, sz)) {
	  fDV=tm.dwHighDateTime!=fi->timestamp.dwHighDateTime ||
	      tm.dwLowDateTime!=fi->timestamp.dwLowDateTime ||
	      sz.QuadPart!=fi->size.QuadPart;

	  fi->timestamp=tm;
	  fi->size=sz;
	}
      }

      if (fDV) {
	SendDlgItemMessage(IDC_STATUS,SB_SETTEXT,0,(LPARAM)fi->filename);
        ClearErrorMessage(fi);
	try {
	  CheckError(rdr->parseURL(fi->filename));
	  ClearErrorMessage(fi);
	  SetItemState(i,fi,VALID);
	}
	catch (_com_error& e) {
	  if (eh.m_error_msg) {
            ClearErrorMessage(fi);
	    fi->errmsg=eh.m_error_msg;
	    eh.m_error_msg=0;
	    SetItemState(i,fi,INVALID);
	  } else
	    SetCOMError(i,fi,e);
	}
	DoEvents();
      }
    }
  }
  catch (_com_error& e)
  {
	  CString strMessage;
	  strMessage.Format(IDS_COM_ERROR_FORMAT, e.Error(), (const wchar_t *)e.Description());
	  AtlTaskDialog(::GetActiveWindow(), IDS_ERROR, (LPCTSTR)strMessage, (LPCTSTR)NULL, TDCBF_OK_BUTTON, TD_ERROR_ICON);
  }

  SendDlgItemMessage(IDC_STATUS,SB_SETTEXT,0,(LPARAM)(LPCTSTR)LoadFbString(IDS_STATUS_DONE));
  SetDlgItemText(IDC_VALIDATE, LoadFbString(IDS_BUTTON_REVALIDATE));
  m_validating=false;
}

LRESULT CMainDlg::OnInitDialog(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
	(void)uMsg;
	(void)wParam;
	(void)lParam;
	(void)bHandled;
	if (!GetSchemaFile())
	{
		EndDialog(FALSE);
		return FALSE;
	}

	CString caption;
	GetWindowText(caption);
	caption.AppendFormat(L" (%s)", FbeBuild::Architecture);
	SetWindowText(caption);

	SetDlgItemText(IDC_VALIDATE, LoadFbString(IDS_BUTTON_REVALIDATE));
	SetDlgItemText(IDCANCEL, LoadFbString(IDS_BUTTON_EXIT));
	SendDlgItemMessage(IDC_STATUS, SB_SETTEXT, 0, (LPARAM)(LPCTSTR)LoadFbString(IDS_STATUS_SCANNING));

	m_workAreaFit.Fit(m_hWnd);

	RECT	      rcmsg, rcstatus;

	// adjust the edit control height to avoid overlapping the status line
	::GetWindowRect(GetDlgItem(IDC_STATUS), &rcstatus);
	::GetWindowRect(GetDlgItem(IDC_MSG), &rcmsg);
	rcmsg.bottom = rcstatus.top;
	ScreenToClient(*this, rcmsg);
	::MoveWindow(GetDlgItem(IDC_MSG), rcmsg.left, rcmsg.top,
		rcmsg.right - rcmsg.left, rcmsg.bottom - rcmsg.top, FALSE);
	FitActionButtons();
	DlgResize_Init(false);
	// initialize resizing structures
	SizeInit(*this, g_controls, NCONTROLS);
	::SendMessage(*this, WM_SETICON, ICON_BIG,
		(LPARAM)AtlLoadIcon(MAKEINTRESOURCE(IDI_MAIN)));
	m_captionIcons.Attach(m_hWnd, _Module.GetResourceInstance(), IDI_MAIN);
	// set list view imagelist
	SendDlgItemMessage(IDC_FILELIST, LVM_SETIMAGELIST, LVSIL_SMALL,
		(LPARAM)::ImageList_LoadBitmap(_Module.GetResourceInstance(), MAKEINTRESOURCE(IDB_VICONS),
			16, 0, RGB(255, 0, 255)));
	// add one column to list view
	::GetClientRect(GetDlgItem(IDC_FILELIST), &rcmsg);
	LVCOLUMN  lvc;
	memset(&lvc, 0, sizeof(lvc));
	lvc.mask = LVCF_FMT | LVCF_WIDTH;
	lvc.fmt = LVCFMT_LEFT;
	lvc.cx = rcmsg.right - rcmsg.left - ::GetSystemMetrics(SM_CXVSCROLL) - 4;
	CString columnTitle = LoadFbString(IDS_COLUMN_FILE_NAME);
	lvc.pszText = const_cast<LPTSTR>((LPCTSTR)columnTitle);
	::SendDlgItemMessage(*this, IDC_FILELIST, LVM_INSERTCOLUMN, 0, (LPARAM)&lvc);
	m_layoutReady = true;
	// set startup timer
	m_timer = ::SetTimer(*this, INIT_TIMER, 100, NULL);

	return TRUE;
}

void CMainDlg::FitActionButtons()
{
	const int ids[] = { IDC_VALIDATE, IDCANCEL };
	RECT buttons[_countof(ids)] = {};
	wchar_t audit[2] = {};
	const bool publishMetrics = ::GetEnvironmentVariableW(L"FBE_NEXT_FBV_LAYOUT_AUDIT", audit, _countof(audit)) == 1 && audit[0] == L'1';
	int width = 0;
	HDC dc = ::GetDC(m_hWnd);
	const int dpi = dc ? ::GetDeviceCaps(dc, LOGPIXELSX) : 96;
	const int padding = m_workAreaFit.ScaleMetric(::MulDiv(32, dpi, 96));
	const int gap = m_workAreaFit.ScaleMetric(::MulDiv(6, dpi, 96));
	for (size_t index = 0; index < _countof(ids); ++index)
	{
		HWND button = GetDlgItem(ids[index]);
		::GetWindowRect(button, &buttons[index]);
		ScreenToClient(m_hWnd, buttons[index]);
		width = (std::max)(width, static_cast<int>(buttons[index].right - buttons[index].left));
		if (!dc) continue;
		const int length = ::GetWindowTextLengthW(button);
		CString caption;
		::GetWindowTextW(button, caption.GetBuffer(length + 1), length + 1);
		caption.ReleaseBuffer();
		HFONT font = reinterpret_cast<HFONT>(::SendMessage(button, WM_GETFONT, 0, 0));
		HGDIOBJ oldFont = font ? ::SelectObject(dc, font) : NULL;
		RECT text = {};
		::DrawTextW(dc, caption, caption.GetLength(), &text, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
		// The external audit cannot select a font handle owned by this process.
		if (publishMetrics && (!font || (oldFont && oldFont != HGDI_ERROR)))
		{
			RECT rendered = {};
			if (::DrawTextW(dc, caption, caption.GetLength(), &rendered, DT_CALCRECT | DT_SINGLELINE))
			{
				::SetPropW(button, L"FBE_AUDIT_TEXT_WIDTH", reinterpret_cast<HANDLE>(static_cast<INT_PTR>(rendered.right + 1)));
				::SetPropW(button, L"FBE_AUDIT_TEXT_HEIGHT", reinterpret_cast<HANDLE>(static_cast<INT_PTR>(rendered.bottom + 1)));
			}
		}
		if (oldFont) ::SelectObject(dc, oldFont);
		width = (std::max)(width, static_cast<int>(text.right - text.left) + padding);
	}
	if (dc) ::ReleaseDC(m_hWnd, dc);
	const int right = (std::max)(buttons[0].right, buttons[1].right);
	const int left = right - width;
	for (size_t index = 0; index < _countof(ids); ++index)
		::MoveWindow(GetDlgItem(ids[index]), left, buttons[index].top, width,
			buttons[index].bottom - buttons[index].top, FALSE);
	RECT message = {};
	::GetWindowRect(GetDlgItem(IDC_MSG), &message);
	ScreenToClient(m_hWnd, message);
	const int messageRight = (std::min)(static_cast<int>(message.right), left - gap);
	::MoveWindow(GetDlgItem(IDC_MSG), message.left, message.top,
		(std::max)(0, messageRight - static_cast<int>(message.left)), message.bottom - message.top, FALSE);
}

void CMainDlg::UpdateFileColumnWidth()
{
	RECT list = {};
	if (!::GetClientRect(GetDlgItem(IDC_FILELIST), &list)) return;
	const int width = (std::max)(0, static_cast<int>(list.right - list.left) - ::GetSystemMetrics(SM_CXVSCROLL) - 4);
	SendDlgItemMessage(IDC_FILELIST, LVM_SETCOLUMNWIDTH, 0, width);
}

LRESULT CMainDlg::OnSize(UINT, WPARAM wParam, LPARAM lParam, BOOL&)
{
	if (m_layoutReady && wParam != SIZE_MINIMIZED)
	{
		DlgResize_UpdateLayout(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
		UpdateFileColumnWidth();
	}
	return 0;
}


LRESULT CMainDlg::OnCancel(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/)
{
	m_stop = true;
	EndDialog(IDCANCEL);

	return 0;
}


LRESULT CMainDlg::OnValidate(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/)
{
	if (m_validating)
		m_stop = true;
	else
		ValidateFiles();

	return 0;
}


LRESULT CMainDlg::OnTimer(UINT /*uMsg*/, WPARAM wParam, LPARAM /*lParam*/, BOOL& /*bHandled*/)
{
	if (wParam == m_timer) {
		KillTimer(m_timer);
		ProcessCommandLine();
		if (m_listItems == 0)
			EndDialog(IDCANCEL);
		else
			ValidateFiles();
	}
	else
		return FALSE;

	return 0;
}


LRESULT CMainDlg::OnLvnGetdispinfoFilelist(int /*idCtrl*/, LPNMHDR pNMHDR, BOOL& /*bHandled*/)
{
	NMLVDISPINFO *lvi = reinterpret_cast<NMLVDISPINFO*>(pNMHDR);

	if (lvi->item.mask & LVIF_TEXT && lvi->item.lParam >= 0 && lvi->item.lParam < m_listItems)
	{
		// extract a file title
		const wchar_t	*name = m_fileList[lvi->item.lParam].filename;
		const wchar_t	*slash = wcsrchr(name, _T('\\'));
		if (slash)
			name = slash + 1;

		int		len = lstrlenW(name);
		if (len > 4 && lstrcmpiW(name + len - 4, L".fb2") == 0)
			len -= 4;

		// copy filename
		if (len > lvi->item.cchTextMax - 1)
			len = lvi->item.cchTextMax - 1;
		memcpy(lvi->item.pszText, name, len*sizeof(wchar_t));
		lvi->item.pszText[len] = 0;
	}
	 
	return 0;
}


LRESULT CMainDlg::OnLvnItemchangedFilelist(int /*idCtrl*/, LPNMHDR pNMHDR, BOOL& /*bHandled*/)
{
	LPNMLISTVIEW lvi = reinterpret_cast<LPNMLISTVIEW>(pNMHDR);

	if (lvi->iItem >= 0 && lvi->lParam >= 0 && lvi->lParam < m_listItems &&
		lvi->uNewState & LVIS_SELECTED)
	{
		FileInfo  *fi = &m_fileList[lvi->lParam];

		if (fi->errmsg && fi->errmsg[0])
			SetDlgItemText(IDC_MSG, fi->errmsg);
		else
			SetDlgItemText(IDC_MSG, LoadFbString(IDS_VALIDATION_NO_ERRORS));

		SendDlgItemMessage(IDC_STATUS, SB_SETTEXT, 0, (LPARAM)fi->filename);
	}

	return 0;
}


LRESULT CMainDlg::OnDestroy(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/)
{
	FreeFileData();

	return 0;
}
