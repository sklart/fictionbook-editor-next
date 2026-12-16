#include "stdafx.h"
#include "scripts/ScriptCardBlock.h"
#include "scripts/ScriptHtmlResources.h"


#include <exception>
#include <functional>
#include <new>
#include <utility>
#include <mlang.h>
#include <mshtmhst.h>
#include <urlmon.h>

#pragma comment(lib, "urlmon.lib")

#include "mainfrm.h"
#include "ScriptDiagnostics.h"
#include "ExternalHelper.h"
#include "utils.h"


#define	MAXARGS	32

#include <initguid.h>
DEFINE_GUID(CLSID_VBScript, 0xb54f3741, 0x5b07, 0x11cf, 0xa4, 0xb0, 0x0,
   0xaa, 0x0, 0x4a, 0x55, 0xe8);
DEFINE_GUID(CLSID_JScript, 0xf414c260, 0x6ac0, 0x11cf, 0xb6, 0xd1, 0x00,
   0xaa, 0x00, 0xbb, 0xbb, 0x58);

static bool EQ(REFIID i1,REFIID i2) {
  char	*c1 = (char *)&i1;
  char	*c2 = (char *)&i2;
  for (int i=0;i<sizeof(i1);++i)
    if (*c1++ != *c2++)
      return false;
  return true;
}

// script callback functions
static HRESULT	sLoad(VARIANT *filename) {
  if (!filename || V_VT(filename) != VT_BSTR)
    return DISP_E_TYPEMISMATCH;

  return ScriptLoad(V_BSTR(filename));
}

static HRESULT	sMessage(VARIANT *msg) {
  VARIANT   vm;

  VariantInit(&vm);

  if (FAILED(VariantChangeType(&vm,msg,0,VT_BSTR)))
    return DISP_E_TYPEMISMATCH;

  MessageBoxW(GetActiveWindow(),V_BSTR(&vm),_T("FBE Script message"),MB_ICONINFORMATION|MB_OK);

  VariantClear(&vm);

  return S_OK;
}

static HRESULT	sGetClassName(VARIANT *w,VARIANT *result) {
  if (!result)
    return E_INVALIDARG;

  VARIANT   vi;
  VariantInit(&vi);

  if (FAILED(VariantChangeType(&vi,w,0,VT_UI4)))
    return DISP_E_TYPEMISMATCH;

  wchar_t name[1024];
  name[0] = 0;
  GetClassNameW(static_cast<HWND>(ULongToHandle(V_UI4(&vi))),name,sizeof(name)/sizeof(name[0]));
  V_VT(result) = VT_BSTR;
  V_BSTR(result) = SysAllocString(name);

  return S_OK;
}

static HRESULT	sGetWindowText(VARIANT *w,VARIANT *result) {
  if (!result)
    return E_INVALIDARG;

  VARIANT   vi;
  VariantInit(&vi);

  if (FAILED(VariantChangeType(&vi,w,0,VT_UI4)))
    return DISP_E_TYPEMISMATCH;

  wchar_t name[1024];
  name[0] = 0;
  GetWindowTextW(static_cast<HWND>(ULongToHandle(V_UI4(&vi))),name,sizeof(name)/sizeof(name[0]));
  V_VT(result) = VT_BSTR;
  V_BSTR(result) = SysAllocString(name);

  return S_OK;
}

static HRESULT	sRunProgram(VARIANT *path,VARIANT *args,VARIANT *result) {
  VARIANT vp,va;

  VariantInit(&vp);
  VariantInit(&va);
  if (FAILED(VariantChangeType(&vp,path,0,VT_BSTR)))
    return DISP_E_TYPEMISMATCH;

  if (args && FAILED(VariantChangeType(&va,args,0,VT_BSTR))) {
    VariantClear(&vp);
    return DISP_E_TYPEMISMATCH;
  }

  const INT_PTR v = reinterpret_cast<INT_PTR>(ShellExecuteW(GetActiveWindow(),NULL,V_BSTR(&vp),args ? V_BSTR(&va) : NULL,L"C:\\",SW_SHOWNORMAL));

  if (result) {
    V_VT(result) = VT_UI4;
    V_UI4(result) = v >= 32;
  }

  VariantClear(&vp);
  VariantClear(&va);

  return S_OK;
}

static HRESULT	sGetWindowPID(VARIANT *w,VARIANT *result) {
  VARIANT vp;

  VariantInit(&vp);
  if (FAILED(VariantChangeType(&vp,w,0,VT_UI4)))
    return DISP_E_TYPEMISMATCH;

  DWORD	  pid = 0;

  GetWindowThreadProcessId(static_cast<HWND>(ULongToHandle(V_UI4(&vp))),&pid);

  if (result) {
    V_VT(result) = VT_UI4;
    V_UI4(result) = pid;
  }

  VariantClear(&vp);

  return S_OK;
}

using ScriptFunction = HRESULT (*)(VARIANT* args, unsigned count, VARIANT* result);
static const struct {
  const wchar_t* name;
  unsigned minargs, maxargs;
  ScriptFunction invoke;
} g_funcs[] = {
  { L"Win32Call", 0, 0, nullptr },
  { L"Load", 1, 1, [](VARIANT* a, unsigned, VARIANT*) { return sLoad(a); } },
  { L"Message", 1, 1, [](VARIANT* a, unsigned, VARIANT*) { return sMessage(a); } },
  { L"GetClassName", 1, 1, [](VARIANT* a, unsigned, VARIANT* r) { return sGetClassName(a, r); } },
  { L"GetWindowText", 1, 1, [](VARIANT* a, unsigned, VARIANT* r) { return sGetWindowText(a, r); } },
  { L"RunProgram", 1, 2, [](VARIANT* a, unsigned count, VARIANT* r) {
      return count == 2 ? sRunProgram(a + 1, a, r) : sRunProgram(a, nullptr, r);
    } },
  { L"GetWindowPID", 1, 1, [](VARIANT* a, unsigned, VARIANT* r) { return sGetWindowPID(a, r); } },
  { L"MsgBox", 1, 1, [](VARIANT* a, unsigned, VARIANT*) { return sMessage(a); } },
};

#define NUMFUNCS (sizeof(g_funcs)/sizeof(g_funcs[0]))

#if defined(_M_IX86)
static DWORD __declspec(naked)	Win32CallImpl(FARPROC /* unused: proc */,unsigned /* unused: argc */,DWORD */* unused: argv */)
{
  __asm {
    mov	    eax,[esp+4]
    mov	    ecx,[esp+8]
    mov	    edx,[esp+12]
li:
    cmp	    ecx,0
    je	    lo
    dec	    ecx
    push    [edx]
    add	    edx,4
    jmp	    li
lo:
    call    eax

    ret
  };
}

static HRESULT	Win32Call(unsigned argc,VARIANT *argv,VARIANT *result) {
  if (argc<2 || argc>MAXARGS+2)
    return DISP_E_BADPARAMCOUNT;

  if (V_VT(&argv[argc-1]) != VT_BSTR || V_VT(&argv[argc-2]) != VT_BSTR)
    return DISP_E_TYPEMISMATCH;

  if (!V_BSTR(&argv[argc-1]) || !V_BSTR(&argv[argc-2]))
    return E_INVALIDARG;

  HMODULE   hDLL = GetModuleHandleW(V_BSTR(&argv[argc-1]));
  if (hDLL == NULL) {
    hDLL = LoadLibraryW(V_BSTR(&argv[argc-1]));
    if (hDLL == NULL)
      return HRESULT_FROM_WIN32(GetLastError());
  }

  char	      procname[256];
  WideCharToMultiByte(CP_ACP,0,V_BSTR(&argv[argc-2]),-1,procname,sizeof(procname)-1,NULL,NULL);

  FARPROC    proc = GetProcAddress(hDLL,procname);
  if (proc == NULL) {
    lstrcatA(procname,"W");
    proc = GetProcAddress(hDLL,procname);
    if (proc == NULL)
      return HRESULT_FROM_WIN32(GetLastError());
  }

  DWORD	      wargs[MAXARGS];
  unsigned    numargs=0;

  argc -= 2;

  VARIANT vi;

  while (argc--) {
    switch (V_VT(argv)) {
      case VT_BSTR:
	wargs[numargs] = (DWORD)V_BSTR(argv);
	break;
      default:
	VariantInit(&vi);
	if (FAILED(VariantChangeType(&vi,argv,0,VT_UI4)))
	  return DISP_E_TYPEMISMATCH;
  	wargs[numargs] = V_UI4(&vi);
	VariantClear(&vi);
	break;
    }
    ++argv;
    ++numargs;
  }

  DWORD	r = Win32CallImpl(proc,numargs,wargs);

  if (result) {
    VariantInit(result);
    V_VT(result) = VT_UI4;
    V_UI4(result) = r;
  }

  return S_OK;
}
#else
// The historical bridge passes 32-bit stack slots and is only defined for x86.
static HRESULT Win32Call(unsigned, VARIANT*, VARIANT*) { return E_NOTIMPL; }
#endif


class ScriptCB : public IDispatch {
  ULONG	m_refs;
public:
  ScriptCB() : m_refs(1) { }
  ~ScriptCB() = default;

  // IUnknown
  STDMETHOD(QueryInterface)(REFIID riid, void **ppv) {
    if (EQ(riid,IID_IUnknown) || EQ(riid,IID_IDispatch)) {
      *ppv = this;
      AddRef();
      return S_OK;
    }
    return E_NOINTERFACE;
  }

  STDMETHOD_(ULONG,AddRef)() {
    return ++m_refs;
  }

  STDMETHOD_(ULONG,Release)() {
    ULONG refs = --m_refs;
    if (refs == 0)
      delete this;
    return refs;
  }

  // IDispatch
  STDMETHOD(GetTypeInfoCount)(unsigned *count) {
    *count = 0;
    return S_OK;
  }
  STDMETHOD(GetTypeInfo)(unsigned,LCID,ITypeInfo **) {
    return E_NOTIMPL;
  }
  STDMETHOD(GetIDsOfNames)(REFIID,OLECHAR **names,unsigned cNames,LCID,DISPID *IDs) {
    if (cNames == 0)
      return S_OK;

    IDs[0] = DISPID_UNKNOWN;
    for (unsigned i=0;i<NUMFUNCS;++i)
      if (lstrcmpW(names[0],g_funcs[i].name)==0) {
	IDs[0] = i + 1;
	break;
      }

    if (cNames > 1 || IDs[0] == DISPID_UNKNOWN) {
      for (unsigned i=1;i<cNames;++i)
	IDs[i] = DISPID_UNKNOWN;
      return DISP_E_UNKNOWNNAME;
    }

    return S_OK;
  }
  STDMETHOD(Invoke)(DISPID id,REFIID,LCID,WORD /* unused: flags */,DISPPARAMS *params,
		    VARIANT *result,EXCEPINFO*,unsigned */* unused: argerr */)
  {
    if (id<1 || id>NUMFUNCS)
      return DISP_E_MEMBERNOTFOUND;

    if (params->cNamedArgs != 0)
      return DISP_E_NONAMEDARGS;

    if (id == 1) // Win32Call is special
      return Win32Call(params->cArgs, params->rgvarg, result);

    if (params->cArgs < g_funcs[id-1].minargs || params->cArgs > g_funcs[id-1].maxargs)
      return DISP_E_BADPARAMCOUNT;

    if (result)
      VariantInit(result);

    return g_funcs[id-1].invoke(params->rgvarg, params->cArgs, result);
  }
};

static ScriptCB	  *g_CB;

namespace {
HRESULT ShowControllerModelessDialog(HWND owner, LPCWSTR url, VARIANT* arguments, VARIANT* features,
    MSHTML::IHTMLWindow2** window)
{
    // Use the frame as the owner so replacing a book does not replace the dialog's host.
    const HMODULE mshtml = ::GetModuleHandleW(L"mshtml.dll");
    if (!mshtml) return HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND);
    auto show = reinterpret_cast<SHOWHTMLDIALOGEXFN*>(::GetProcAddress(mshtml, "ShowHTMLDialogEx"));
    if (!show) return HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);

    CComPtr<IMoniker> page;
    HRESULT hr = ::CreateURLMonikerEx(nullptr, url, &page, URL_MK_UNIFORM);
    if (FAILED(hr)) return hr;
    CComVariant options;
    if (features) {
        hr = ::VariantCopyInd(&options, features);
        if (FAILED(hr)) return hr;
        if (options.vt == VT_ERROR && options.scode == DISP_E_PARAMNOTFOUND) options.Clear();
        if (options.vt != VT_EMPTY) {
            hr = options.ChangeType(VT_BSTR);
            if (FAILED(hr)) return hr;
        }
    }

    CComVariant output;
    hr = show(owner, page, HTMLDLG_MODELESS | HTMLDLG_VERIFY, arguments, options.vt == VT_BSTR ? options.bstrVal : nullptr, &output);
    if (FAILED(hr)) return hr;
    IUnknown* dialog = output.vt == VT_UNKNOWN ? output.punkVal :
        output.vt == VT_DISPATCH ? output.pdispVal : nullptr;
    return dialog ? dialog->QueryInterface(__uuidof(MSHTML::IHTMLWindow2), reinterpret_cast<void**>(window)) :
        E_NOINTERFACE;
}

CComVariant CurrentAutomationDocument(HWND host)
{
    XmlScriptApiRequest request(XmlScriptApiOperation::AutomationHtmlDocument);
    ::SendMessageW(host, AU::WM_XML_SCRIPT_API, 0, reinterpret_cast<LPARAM>(&request));
    return std::move(request.returnValue);
}
}

class AutomationDocument : public CComObjectRoot, public IDispatch {
public:
    HWND host = nullptr;

    BEGIN_COM_MAP(AutomationDocument)
        COM_INTERFACE_ENTRY(IDispatch)
    END_COM_MAP()

    STDMETHOD(GetTypeInfoCount)(UINT* count) { if (!count) return E_POINTER; *count = 0; return S_OK; }
    STDMETHOD(GetTypeInfo)(UINT, LCID, ITypeInfo**) { return E_NOTIMPL; }
    STDMETHOD(GetIDsOfNames)(REFIID iid, LPOLESTR* names, UINT count, LCID lcid, DISPID* ids)
    {
        if (!host) return RPC_E_DISCONNECTED;
        const auto current = CurrentAutomationDocument(host);
        return current.vt == VT_DISPATCH ? current.pdispVal->GetIDsOfNames(iid, names, count, lcid, ids) :
            HRESULT_FROM_WIN32(ERROR_NO_DATA);
    }
    STDMETHOD(Invoke)(DISPID id, REFIID iid, LCID lcid, WORD flags, DISPPARAMS* args,
        VARIANT* result, EXCEPINFO* exception, UINT* argumentError)
    {
        if (!host) return RPC_E_DISCONNECTED;
        const auto current = CurrentAutomationDocument(host);
        return current.vt == VT_DISPATCH ? current.pdispVal->Invoke(id, iid, lcid, flags, args, result, exception, argumentError) :
            HRESULT_FROM_WIN32(ERROR_NO_DATA);
    }
};

namespace FbeScripts {

namespace {
constexpr ULONGLONG ModelessStartupDelayMs = 1000;
constexpr ULONGLONG ModelessPollFailureLimitMs = 5000;

enum class ModelessWindowState { Open, Closed, Disconnected, Unavailable };

ModelessWindowState ClassifyModelessWindow(HRESULT result, VARIANT_BOOL closed)
{
    if (result == S_OK && closed == VARIANT_TRUE) return ModelessWindowState::Closed;
    if (result == S_OK && closed == VARIANT_FALSE) return ModelessWindowState::Open;
    if (result == RPC_E_DISCONNECTED || result == CO_E_OBJNOTCONNECTED ||
        result == RPC_E_SERVER_DIED || result == RPC_E_SERVER_DIED_DNE)
        return ModelessWindowState::Disconnected;
    return ModelessWindowState::Unavailable;
}

using ModelessPollOverride = std::function<HRESULT(MSHTML::IHTMLWindow2&, VARIANT_BOOL*)>;
thread_local const ModelessPollOverride* modelessPollOverride = nullptr;

ModelessWindowState PollModelessWindow(MSHTML::IHTMLWindow2& window)
{
    VARIANT_BOOL closed = VARIANT_TRUE;
    const HRESULT result = modelessPollOverride ? (*modelessPollOverride)(window, &closed) : window.get_closed(&closed);
    return ClassifyModelessWindow(result, closed);
}
}

class DocumentControllerSession {
    friend class ::CMainFrame;
    CMainFrame& m_frame;
    const CString m_path;
    enum class RetireWindow { None, Release, Close };
    struct Dialog {
        CComPtr<MSHTML::IHTMLWindow2> window;
        ULONGLONG checkClosedAfter;
        ULONGLONG unavailableSince = 0;
        RetireWindow retire = RetireWindow::None;
    };
    std::vector<Dialog> m_dialogs;
    std::vector<DISPID> m_members;
    CComPtr<ExternalHelper> m_external;
    CComPtr<AutomationDocument> m_document;
    bool m_acceptCallbacks = false;
    bool m_closing = false;

public:
    static constexpr DISPID FirstScriptMember = 5;

    CComPtr<IActiveScript> engine;
    CComPtr<IDispatch> globals;

    DocumentControllerSession(CMainFrame& frame, const CString& path)
        : m_frame(frame), m_path(AbsoluteScriptPath(path)) {}

    ~DocumentControllerSession()
    {
        BeginClose();
        if (m_external) m_external->SetAutomationDocument(nullptr);
        std::vector<Dialog> dialogs;
        dialogs.swap(m_dialogs);
        // Closing the window is best effort. A further state query can reenter COM or fail.
        for (const auto& dialog : dialogs) dialog.window->raw_close();
        dialogs.clear();
        globals.Release();
        if (engine) engine->Close();
    }

    void BindHost(ExternalHelper* external, AutomationDocument* document)
    {
        m_external = external;
        m_document = document;
    }

    bool IsClosing() const { return m_closing || m_frame.m_closing_modeless_controllers; }

    void BeginClose()
    {
        m_closing = true;
        m_acceptCallbacks = false;
        if (m_external) m_external->SetXmlScriptHost(nullptr);
        if (m_document) m_document->host = nullptr;
    }

    bool HasDialogs() const { return !m_dialogs.empty(); }

    bool Matches(const CString& absolutePath) const { return m_path.CompareNoCase(absolutePath) == 0; }

    void PruneClosedDialogs()
    {
        for (auto& dialog : m_dialogs) {
            if (IsClosing()) break;
            const auto now = ::GetTickCount64();
            if (now < dialog.checkClosedAfter) continue;
            const auto state = PollModelessWindow(*dialog.window);
            if (state == ModelessWindowState::Closed || state == ModelessWindowState::Disconnected) {
                dialog.retire = RetireWindow::Release;
            } else if (state == ModelessWindowState::Open) {
                dialog.unavailableSince = 0;
            } else if (!dialog.unavailableSince) {
                dialog.unavailableSince = now;
            } else if (now - dialog.unavailableSince >= ModelessPollFailureLimitMs) {
                dialog.retire = RetireWindow::Close;
            }
        }
        // Unlink before any COM release or close, which may pump window messages.
        for (auto dialog = m_dialogs.begin(); dialog != m_dialogs.end();) {
            const auto retire = dialog->retire;
            if (retire == RetireWindow::None) {
                ++dialog;
                continue;
            }
            CComPtr<MSHTML::IHTMLWindow2> window;
            window.Attach(dialog->window.Detach());
            dialog = m_dialogs.erase(dialog);
            if (m_dialogs.empty()) BeginClose();
            if (retire == RetireWindow::Close) window->raw_close();
        }
    }

    void AddDialog(MSHTML::IHTMLWindow2* dialog)
    {
        // A newly created window proxy can report closed until MSHTML's dialog thread starts.
        if (IsClosing()) CheckError(RPC_E_DISCONNECTED);
        if (dialog) m_dialogs.push_back({dialog, ::GetTickCount64() + ModelessStartupDelayMs});
    }

    void EnableCallbacks() { m_acceptCallbacks = true; }

    HRESULT GetMember(LPOLESTR* names, LCID lcid, DISPID* id)
    {
        if (IsClosing()) return RPC_E_DISCONNECTED;
        if (!globals) return DISP_E_UNKNOWNNAME;
        if (m_frame.m_pruning_modeless_controllers) return HRESULT_FROM_WIN32(ERROR_BUSY);
        DISPID scriptId = DISPID_UNKNOWN;
        // The script engine and the named window object have independent DISPID spaces.
        const HRESULT result = globals->GetIDsOfNames(IID_NULL, names, 1, lcid, &scriptId);
        if (FAILED(result)) return result;
        const auto member = std::find(m_members.begin(), m_members.end(), scriptId);
        const auto index = static_cast<DISPID>(member - m_members.begin());
        if (member == m_members.end()) m_members.push_back(scriptId);
        *id = FirstScriptMember + index;
        return S_OK;
    }

    HRESULT Invoke(DISPID id, LCID lcid, WORD flags, DISPPARAMS* args,
        VARIANT* result, EXCEPINFO* exception, UINT* argumentError)
    {
        const auto index = static_cast<size_t>(id - FirstScriptMember);
        if (IsClosing()) return RPC_E_DISCONNECTED;
        // A raw function object could be called without restoring the controller context.
        if (!(flags & DISPATCH_METHOD) || !m_acceptCallbacks || index >= m_members.size())
            return DISP_E_MEMBERNOTFOUND;
        if (m_frame.m_pruning_modeless_controllers || m_frame.m_automation_controller_token ||
            m_frame.m_document_close_active || !m_frame.IsWindowEnabled() ||
            !ExecutionContexts().empty()) return HRESULT_FROM_WIN32(ERROR_BUSY);

        HRESULT hr;
        {
            ScriptExecutionScope scope(m_path, nullptr, true);
            ExecutionContexts().back().classicCompatibility = true;
            auto& token = m_frame.m_automation_controller_token;
            token = CurrentExecutionContext()->token;
            struct ResetToken { long& token; ~ResetToken() { token = 0; } } reset{token};
            hr = globals->Invoke(m_members[index], IID_NULL, lcid, flags, args, result, exception, argumentError);
        }
        if (m_frame.m_script_exit_mode != SaveMode::None) m_frame.PostMessage(WM_CLOSE);
        return hr;
    }
};

}

void CMainFrame::PruneModelessControllers()
{
    if (m_pruning_modeless_controllers || m_closing_modeless_controllers ||
        m_automation_controller_token || !FbeScripts::ExecutionContexts().empty())
        return;

    m_pruning_modeless_controllers = true;
    for (const auto& session : m_modeless_controllers) {
        if (m_closing_modeless_controllers) break;
        session->PruneClosedDialogs();
    }
    for (auto session = m_modeless_controllers.begin(); session != m_modeless_controllers.end();) {
        if ((*session)->HasDialogs()) {
            ++session;
            continue;
        }
        // The guard stays set through destruction, so a nested close cannot touch this collection.
        const auto retired = std::move(*session);
        session = m_modeless_controllers.erase(session);
    }
    m_pruning_modeless_controllers = false;

    if (m_closing_modeless_controllers) {
        CloseModelessControllers();
        return;
    }
    if (m_modeless_controllers.empty()) KillTimer(ClassicModelessTimer);
    if (std::exchange(m_editor_close_after_modeless_poll, false)) PostMessage(WM_CLOSE);
}

bool CMainFrame::HasModelessController(const CString& path) const
{
    if (m_pruning_modeless_controllers || m_closing_modeless_controllers) return true;
    if (m_modeless_controllers.empty()) return false;
    const CString absolutePath = FbeScripts::AbsoluteScriptPath(path);
    return std::any_of(m_modeless_controllers.begin(), m_modeless_controllers.end(),
        [&](const auto& session) { return session->Matches(absolutePath); });
}

void CMainFrame::CloseModelessControllers()
{
    if (!m_closing_modeless_controllers) {
        m_closing_modeless_controllers = true;
        KillTimer(ClassicModelessTimer);
        for (const auto& session : m_modeless_controllers) session->BeginClose();
    }
    // WM_DESTROY can arrive through a COM message pump during the poll.
    if (m_pruning_modeless_controllers || m_modeless_controllers.empty()) return;
    std::vector<std::shared_ptr<FbeScripts::DocumentControllerSession>> closing;
    closing.swap(m_modeless_controllers);
}

class AutomationWindow : public CComObjectRoot, public IDispatch {
    HWND m_host = nullptr;
    CComPtr<IDispatch> m_external;
    ExternalHelper* m_helper = nullptr;
    // A session owns its engine, which owns this named item through ScriptSite.
    std::weak_ptr<FbeScripts::DocumentControllerSession> m_classicController;
    bool m_classic = false;
public:
    BEGIN_COM_MAP(AutomationWindow)
        COM_INTERFACE_ENTRY(IDispatch)
    END_COM_MAP()

    HRESULT Initialize(HWND host, const std::shared_ptr<FbeScripts::DocumentControllerSession>& classicController)
    {
        CComObject<ExternalHelper>* helper = nullptr;
        const HRESULT hr = CComObject<ExternalHelper>::CreateInstance(&helper);
        if (FAILED(hr)) return hr;
        m_host = host;
        m_classicController = classicController;
        m_classic = static_cast<bool>(classicController);
        m_external = static_cast<IDispatch*>(helper);
        m_helper = helper;
        helper->SetXmlScriptHost(host);
        helper->SetAutomationController();
        return S_OK;
    }
    void BindAutomationDocument(AutomationDocument* document)
    {
        m_helper->SetAutomationDocument(document);
        if (const auto controller = m_classicController.lock()) controller->BindHost(m_helper, document);
    }

    STDMETHOD(GetTypeInfoCount)(UINT* count) { if (!count) return E_POINTER; *count = 0; return S_OK; }
    STDMETHOD(GetTypeInfo)(UINT, LCID, ITypeInfo**) { return E_NOTIMPL; }
    STDMETHOD(GetIDsOfNames)(REFIID iid, LPOLESTR* names, UINT count, LCID lcid, DISPID* ids)
    {
        if (iid != IID_NULL) return DISP_E_UNKNOWNINTERFACE;
        if (count != 1) return DISP_E_UNKNOWNNAME;
        const auto controller = m_classicController.lock();
        if (m_classic && (!controller || controller->IsClosing())) return RPC_E_DISCONNECTED;
        if (_wcsicmp(names[0], L"external") == 0) *ids = 1;
        else if (_wcsicmp(names[0], L"document") == 0) *ids = 2;
        else if (FbeScripts::UsesClassicCompatibility() && _wcsicmp(names[0], L"showModalDialog") == 0) *ids = 3;
        else if (FbeScripts::UsesClassicCompatibility() && _wcsicmp(names[0], L"showModelessDialog") == 0) *ids = 4;
        else {
            *ids = DISPID_UNKNOWN;
            if (controller) {
                try { return controller->GetMember(names, lcid, ids); }
                catch (const CAtlException& error) { return error.m_hr; }
                catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }
            }
            return DISP_E_UNKNOWNNAME;
        }
        return S_OK;
    }
    STDMETHOD(Invoke)(DISPID id, REFIID iid, LCID lcid, WORD flags, DISPPARAMS* args,
        VARIANT* result, EXCEPINFO* exception, UINT* argumentError)
    {
        if (iid != IID_NULL) return DISP_E_UNKNOWNINTERFACE;
        const auto controller = m_classicController.lock();
        if (m_classic && (!controller || controller->IsClosing())) return RPC_E_DISCONNECTED;
        if (id >= FbeScripts::DocumentControllerSession::FirstScriptMember) {
            if (!controller) return DISP_E_MEMBERNOTFOUND;
            try { return controller->Invoke(id, lcid, flags, args, result, exception, argumentError); }
            catch (const _com_error& error) { return error.Error(); }
            catch (const CAtlException& error) { return error.m_hr; }
            catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }
        }
        if (id == 3 || id == 4) {
            if (!(flags & DISPATCH_METHOD) || !FbeScripts::UsesClassicCompatibility()) return DISP_E_MEMBERNOTFOUND;
            if (auto* invocation = FbeScripts::NoninteractiveInvocation()) {
                if (invocation->interaction.IsEmpty()) invocation->interaction = id == 3 ? L"showModalDialog" : L"showModelessDialog";
                return E_ACCESSDENIED;
            }
            if (!args || args->cArgs < 1 || args->cArgs > 3 || args->cNamedArgs) return DISP_E_BADPARAMCOUNT;
            if (!args->rgvarg) return E_POINTER;
            try {
                const auto document = CurrentAutomationDocument(m_host);
                const MSHTML::IHTMLDocument2Ptr html(document.pdispVal);
                if (!html) return HRESULT_FROM_WIN32(ERROR_NO_DATA);
                const auto window = html->parentWindow;
                if (!window) return E_UNEXPECTED;
                VARIANT* raw = args->rgvarg + args->cArgs - 1;
                CComVariant url;
                CheckError(::VariantCopyInd(&url, raw));
                CheckError(url.ChangeType(VT_BSTR));
                const UINT urlLength = ::SysStringLen(url.bstrVal);
                if (urlLength > INT_MAX) return E_INVALIDARG;
                const _bstr_t resolved = static_cast<LPCWSTR>(
                    FbeScripts::ResolveScriptDialogUrl(CString(url.bstrVal, static_cast<int>(urlLength))));
                VARIANT* value = args->cArgs > 1 ? raw - 1 : nullptr;
                VARIANT* features = args->cArgs > 2 ? raw - 2 : nullptr;
                CComVariant returned;
                if (id == 3)
                    CheckError(window->raw_showModalDialog(resolved, value, features, &returned));
                else {
                    if (!controller) return E_UNEXPECTED;
                    CComPtr<MSHTML::IHTMLWindow2> opened;
                    if (::UrlIsW(resolved, URLIS_FILEURL))
                        CheckError(ShowControllerModelessDialog(m_host, resolved, value, features, &opened));
                    else {
                        const MSHTML::IHTMLWindow3Ptr modeless(window);
                        if (!modeless) return E_NOINTERFACE;
                        CheckError(modeless->raw_showModelessDialog(resolved, value, features, &opened));
                    }
                    try { controller->AddDialog(opened); }
                    catch (...) { if (opened) opened->raw_close(); throw; }
                    returned = static_cast<IDispatch*>(opened.p);
                }
                return result ? returned.Detach(result) : S_OK;
            } catch (const _com_error& error) { return error.Error(); }
            catch (const CAtlException& error) { return error.m_hr; }
            catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }
        }
        if (!(flags & DISPATCH_PROPERTYGET) || (id != 1 && id != 2)) return DISP_E_MEMBERNOTFOUND;
        if (args && args->cArgs) return DISP_E_BADPARAMCOUNT;
        if (id == 1) {
            CComVariant value(m_external.p);
            return result ? value.Detach(result) : S_OK;
        }
        auto document = CurrentAutomationDocument(m_host);
        return result ? document.Detach(result) : S_OK;
    }
};

class ScriptSite : public IActiveScriptSite {
  ULONG	m_refs;
  CMainFrame* m_frame;
  CComPtr<IDispatch> m_automationWindow;
  CComPtr<IDispatch> m_automationDocument;
public:
	ScriptSite(CMainFrame* mainframe, IDispatch* automationWindow = nullptr, IDispatch* automationDocument = nullptr)
		: m_refs(1), m_frame(mainframe), m_automationWindow(automationWindow), m_automationDocument(automationDocument) { }
  ~ScriptSite() = default;

  // IUnknown
  STDMETHOD(QueryInterface)(REFIID riid,void **ppv) {
    if (EQ(riid,IID_IUnknown) || EQ(riid,IID_IActiveScriptSite)) {
      *ppv = this;
      AddRef();
      return S_OK;
    }
    return E_NOINTERFACE;
  }

  STDMETHOD_(ULONG,AddRef)() {
    return ++m_refs;
  }

  STDMETHOD_(ULONG,Release)() {
    ULONG refs = --m_refs;
    if (refs == 0)
      delete this;
    return refs;
  }

  // IActiveScriptSite
  STDMETHOD(GetLCID)(LCID *) { return E_NOTIMPL; }
  STDMETHOD(GetItemInfo)(LPCOLESTR name, DWORD mask,IUnknown **ppUnk,ITypeInfo **ppTI) {
    if (ppTI)
      *ppTI = NULL; // we don't support this
    if (ppUnk) {
      *ppUnk = NULL;
      if (mask & SCRIPTINFO_IUNKNOWN) {
        if (m_automationWindow) {
          if (wcscmp(name, L"window") == 0) *ppUnk = m_automationWindow;
          else if (wcscmp(name, L"document") == 0 && m_automationDocument) *ppUnk = m_automationDocument;
          else return TYPE_E_ELEMENTNOTFOUND;
          (*ppUnk)->AddRef();
          return S_OK;
        }
	if (lstrcmpW(name,L"IR")==0 && g_CB!=NULL) {
	  *ppUnk = g_CB;
	  g_CB->AddRef();
	  return S_OK;
	}
	if(lstrcmpW(name,L"document")==0)
	{
		IDispatch *doc;
		((m_frame->ActiveView()).Browser())->get_Document(&doc);
		*ppUnk = doc;//(m_frame->m_doc->m_desc).Document();		
		return S_OK;
	}
	if(lstrcmpW(name,L"window")==0)
	{
		IDispatch *window = ((m_frame->ActiveView()).Document())->parentWindow;		
		//IDispatch *window = ((m_frame->m_doc->m_desc).Document())->parentWindow;		
		*ppUnk = window;
		window->AddRef();
		return S_OK;
	}
      }
    }
    return TYPE_E_ELEMENTNOTFOUND;
  }
  STDMETHOD(GetDocVersionString)(BSTR *) { return E_NOTIMPL; }
  STDMETHOD(OnScriptTerminate)(const VARIANT *,const EXCEPINFO *) { return S_OK; }
  STDMETHOD(OnStateChange)(SCRIPTSTATE) { return S_OK; }
	STDMETHOD(OnScriptError)(IActiveScriptError *err) 
	{
		EXCEPINFO ei;
		if (SUCCEEDED(err->GetExceptionInfo(&ei))) 
		{
			DWORD ctx;
			ULONG line = 0;
			LONG  column = 0;

			err->GetSourcePosition(&ctx,&line,&column);

			FbeScriptDiagnostics::Show(m_frame->m_hWnd, ei, line, column);
			SysFreeString(ei.bstrSource);
			SysFreeString(ei.bstrDescription);
			SysFreeString(ei.bstrHelpFile);
			return S_OK;
		} 
		else
		{
			if (!FbeScriptDiagnostics::DialogsSuppressed())
				U::MessageBox(MB_ICONERROR|MB_OK, IDS_SCRIPT_MSG_CPT, IDS_SCRIPT_MSG);
			return S_OK;
		}
	}
  STDMETHOD(OnEnterScript)() { return S_OK; }
  STDMETHOD(OnLeaveScript)() { return S_OK; }
};

static ScriptSite     *g_site;
static IActiveScript  *g_script;

void	StopScript(void) {
  if (g_script) {
    g_script->Close();
    g_script->Release();
    g_script = NULL;
  }
  if (g_site) {
    g_site->Release();
    g_site = NULL;
  }
  if (g_CB) {
    g_CB->Release();
    g_CB = NULL;
  }
}

int	StartScript(CMainFrame* mainframe) {
  HRESULT hr;

  g_site = new (std::nothrow) ScriptSite(mainframe);
  if (g_site == NULL)
    return -1;

  g_CB = new (std::nothrow) ScriptCB();
  if (g_CB == NULL) {
    StopScript();
    return -1;
  }
	
  if (FAILED(CoCreateInstance(CLSID_JScript, NULL, CLSCTX_INPROC_SERVER, IID_IActiveScript,(void**)&g_script))) {
    StopScript();
    return -1;
  }

  hr = g_script->SetScriptSite(g_site);
  hr = g_script->AddNamedItem(L"IR",SCRIPTITEM_ISVISIBLE|SCRIPTITEM_ISPERSISTENT|SCRIPTITEM_NOCODE|SCRIPTITEM_GLOBALMEMBERS);
  hr = g_script->AddNamedItem(L"document",SCRIPTITEM_ISVISIBLE | SCRIPTITEM_ISSOURCE);
  hr = g_script->AddNamedItem(L"window",SCRIPTITEM_ISVISIBLE | SCRIPTITEM_ISSOURCE);


  IActiveScriptParse	*pF;
  if (FAILED(g_script->QueryInterface(IID_IActiveScriptParse,(void**)&pF))) {
    StopScript();
    return -1;
  }

  hr = pF->InitNew();
  pF->Release();

  hr = g_script->SetScriptState(SCRIPTSTATE_STARTED);

  return 0;
}

HRESULT	ScriptCall(const wchar_t *func, VARIANT *arg, int argnum, VARIANT *ret) {
  HRESULT hr;

  if (g_script == NULL)
    return E_FAIL;

  IDispatch *pDisp;
  if (FAILED(hr = g_script->GetScriptDispatch(NULL,&pDisp)))
    return hr;

  DISPID    id;
  if (FAILED(hr = pDisp->GetIDsOfNames(IID_NULL,(wchar_t **)&func,1,LANG_USER_DEFAULT,&id))) {
    pDisp->Release();
    return hr;
  }

  DISPPARAMS  params;
  params.cNamedArgs = 0;
  params.rgdispidNamedArgs = NULL;
  params.cArgs = 0;
  params.rgvarg = NULL;

  if (arg) {
    params.cArgs = argnum;
    params.rgvarg = arg;
  }

  unsigned  argerr;
  hr = pDisp->Invoke(id,IID_NULL,LANG_USER_DEFAULT,DISPATCH_METHOD,&params, ret, NULL, &argerr);

  pDisp->Release();

  return hr;
}

bool ScriptFindFunc(const wchar_t* func)
{
	HRESULT hr;
	if (g_script == NULL)
    return false;

	IDispatch *pDisp;
	if (FAILED(hr = g_script->GetScriptDispatch(NULL,&pDisp)))
		return false;

	DISPID    id;
	if (FAILED(hr = pDisp->GetIDsOfNames(IID_NULL,(wchar_t **)&func,1,LANG_USER_DEFAULT,&id))) {
		pDisp->Release();
		return false;
	}

	return true;
}

static HANDLE TryOpen(bool pfx,const wchar_t *mid,const wchar_t *last) {
  CString xfilename;

  if (pfx) {
    DWORD capacity = MAX_PATH;
    CString modulePath;
    for (;;) {
      wchar_t *buffer = modulePath.GetBuffer(capacity);
      DWORD length = ::GetModuleFileNameW(NULL, buffer, capacity);
      if (length == 0) {
        modulePath.ReleaseBuffer(0);
        return INVALID_HANDLE_VALUE;
      }
      if (length < capacity) {
        modulePath.ReleaseBuffer(length);
        break;
      }
      modulePath.ReleaseBuffer(0);
      if (capacity >= 32768)
        return INVALID_HANDLE_VALUE;
      capacity *= 2;
    }

    int separator = max(modulePath.ReverseFind(L'\\'), modulePath.ReverseFind(L'/'));
    if (separator >= 0)
      xfilename = modulePath.Left(separator + 1);
  }

  if (mid)
    xfilename += mid;

  if (last == NULL)
    return INVALID_HANDLE_VALUE;

  int len = xfilename.GetLength();
  if (len > 0 && (xfilename[len-1] == L'/' || xfilename[len-1] == L'\\') &&
      (*last == L'/' || *last == L'\\'))
    ++last;

  xfilename += last;
  return ::CreateFileW(xfilename, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
}

static bool IsAbsoluteFilePath(const wchar_t* path)
{
  if (path == NULL || path[0] == L'\0')
    return false;
  if (path[0] == L'\\' && path[1] == L'\\')
    return true;
  return path[1] == L':' && (path[2] == L'\\' || path[2] == L'/');
}
static HRESULT LoadScript(IActiveScript* engine, const wchar_t* filename, bool controller) {
  if (!engine)
    return E_FAIL;

  HRESULT   hr;

  // open file and try to load it in memory
  HANDLE hFile = TryOpen(false, NULL, filename);
  DWORD code = hFile == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
  // Only relative script names may be resolved next to FBE.exe. Retrying an
  // absolute path with an executable-directory prefix creates an invalid
  // composite path and hides the original actionable error as 0x7B.
  if (hFile == INVALID_HANDLE_VALUE && !IsAbsoluteFilePath(filename))
  {
    hFile = TryOpen(true, NULL, filename);
    if (hFile == INVALID_HANDLE_VALUE)
      hFile = TryOpen(true, L"..\\", filename);
    if (hFile == INVALID_HANDLE_VALUE)
      code = GetLastError();
  }
  if (hFile == INVALID_HANDLE_VALUE)
  {
    wchar_t em[256];
    FormatMessage(FORMAT_MESSAGE_FROM_SYSTEM,0,code,0,em,sizeof(em)/sizeof(em[0]),0);
	FbeScriptDiagnostics::ShowLoad(GetActiveWindow(), filename, em, HRESULT_FROM_WIN32(code));
    return HRESULT_FROM_WIN32(code);
  }

  LARGE_INTEGER fileSize = {};
  if (!GetFileSizeEx(hFile, &fileSize) || fileSize.QuadPart < 0 || fileSize.QuadPart > static_cast<LONGLONG>(ULONG_MAX) - 2) {
    DWORD error = GetLastError();
    CloseHandle(hFile);
    return HRESULT_FROM_WIN32(error ? error : ERROR_FILE_TOO_LARGE);
  }

  DWORD length = static_cast<DWORD>(fileSize.QuadPart);
  SetFilePointer(hFile, 0, NULL, FILE_BEGIN);

  BYTE *tmp = new (std::nothrow) BYTE[length + 2];
  if (tmp == NULL) {
    CloseHandle(hFile);
    return E_OUTOFMEMORY;
  }

  DWORD nrd = 0;
  BOOL ok = ReadFile(hFile, tmp, length, &nrd, NULL);
  DWORD readError = ok ? ERROR_SUCCESS : GetLastError();
  CloseHandle(hFile);

  if (!ok || nrd != length) {
    delete[] tmp;
    return HRESULT_FROM_WIN32(ok ? ERROR_HANDLE_EOF : readError);
  }

  tmp[length] = tmp[length + 1] = 0;
  if (nrd!=length) {
    delete[] tmp;
    return E_FAIL;
  }

  IActiveScriptParse	*pF;
  if (FAILED(hr = engine->QueryInterface(IID_IActiveScriptParse, (void**)&pF))) {
	delete[] tmp;
	return hr;
  }

  EXCEPINFO ei;
  ZeroMemory(&ei, sizeof(ei));

  if (controller) {
    std::unique_ptr<BYTE[]> input(tmp);
    CComPtr<IActiveScriptParse> parser;
    parser.Attach(pF);
    const DWORD bom = length >= 3 && tmp[0] == 0xef && tmp[1] == 0xbb && tmp[2] == 0xbf ? 3 : 0;
    if (length <= bom || length > INT_MAX || memchr(tmp + bom, 0, length - bom)) return E_INVALIDARG;
    const int size = static_cast<int>(length - bom);
    const auto bytes = reinterpret_cast<const char*>(tmp + bom);
    const int chars = ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes, size, nullptr, 0);
    if (!chars) return HRESULT_FROM_WIN32(::GetLastError());
    std::wstring source(chars, L'\0');
    if (!::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes, size, source.data(), chars))
        return HRESULT_FROM_WIN32(::GetLastError());
    FbeScriptDiagnostics::SetContext(filename, CString(source.c_str()));
    hr = parser->ParseScriptText(source.c_str(), nullptr, nullptr, nullptr, 0, 0,
        SCRIPTTEXT_ISVISIBLE, nullptr, &ei);
    FbeScriptDiagnostics::FinishLoading();
    ::SysFreeString(ei.bstrSource);
    ::SysFreeString(ei.bstrDescription);
    ::SysFreeString(ei.bstrHelpFile);
    return hr;
  }

  INT nos = 1;
  DetectEncodingInfo pencode;
  ZeroMemory(&pencode, sizeof(pencode));

  IMultiLanguage2 *pimlang2 = NULL;
  hr = CoCreateInstance(CLSID_CMultiLanguage, NULL, CLSCTX_ALL, IID_IMultiLanguage2, (void **)&pimlang2);
  if (FAILED(hr) || !pimlang2) {
    pF->Release();
    delete[] tmp;
    return FAILED(hr) ? hr : E_NOINTERFACE;
  }

  // A long ASCII card must not mask the original script's code page. Keep
  // decoding the complete file, but use the first code bytes for MLang's
  // heuristic when there is no BOM to identify the encoding directly.
  ScriptCardBlock::Span cardSpan;
  const bool hasCard = ScriptCardBlock::Find(tmp, length, cardSpan) == ScriptCardBlock::Status::Present;
  const bool hasBom = length >= 2 && ((tmp[0] == 0xFF && tmp[1] == 0xFE) ||
    (tmp[0] == 0xFE && tmp[1] == 0xFF) ||
    (length >= 3 && tmp[0] == 0xEF && tmp[1] == 0xBB && tmp[2] == 0xBF));
  const BYTE* detection = hasCard && !hasBom ? tmp + cardSpan.end : tmp;
  const DWORD detectionLength = hasCard && !hasBom ? length - static_cast<DWORD>(cardSpan.end) : length;
  INT len = static_cast<INT>(min(1024UL, detectionLength));
  HRESULT hCP = pimlang2->DetectInputCodepage(MLDETECTCP_8BIT, 0, (CHAR*)detection, &len, &pencode, &nos);

  // MLang can report UTF-8 for legacy ANSI scripts even when their bytes are
  // not valid UTF-8. In that case use the Windows ANSI page rather than
  // replacing source characters with U+FFFD before JScript sees them.
  if(hCP == S_OK && pencode.nCodePage == CP_UTF8 && !hasBom && length <= INT_MAX &&
    ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, reinterpret_cast<LPCCH>(tmp),
      static_cast<int>(length), NULL, 0) == 0)
    pencode.nCodePage = ::GetACP();

  if(hCP == S_OK)
  {
	  if(pencode.nCodePage != 1200 && pencode.nCodePage != 1201)
	  {
		wchar_t* buffer = new wchar_t[length + 1];
		DWORD cvt = MultiByteToWideChar(pencode.nCodePage, 0 , (LPCSTR)tmp, length, buffer, length);
		buffer[cvt] = 0;
        FbeScriptDiagnostics::SetContext(filename, CString(buffer));
		hr = pF->ParseScriptText(buffer, NULL, NULL, NULL, 0, 0, SCRIPTTEXT_ISVISIBLE | SCRIPTTEXT_ISPERSISTENT, NULL, &ei);
        FbeScriptDiagnostics::FinishLoading();
		delete[] buffer;
	  }
      else
	  {
		  if(pencode.nCodePage == 1201)
		  {
			  DWORD pdwMode = 0;
			  UINT inlen, outlen;
			  inlen = outlen = length + 2;
			  BYTE* converted = new BYTE[length + 2];
			  converted[length] = converted[length + 1] = 0;
			  pimlang2->ConvertString(&pdwMode, pencode.nCodePage, 1200, tmp, &inlen, converted, &outlen);
			  memcpy(tmp, converted, length + 2);
			  delete[] converted;
		  }
		  FbeScriptDiagnostics::SetContext(filename, CString((wchar_t*)tmp));
          hr = pF->ParseScriptText((wchar_t*)tmp, NULL, NULL, NULL, 0, 0, SCRIPTTEXT_ISVISIBLE | SCRIPTTEXT_ISPERSISTENT, NULL, &ei);
          FbeScriptDiagnostics::FinishLoading();
	  }
  }
  else hr = 0; 

  SysFreeString(ei.bstrSource);
  SysFreeString(ei.bstrDescription);
  SysFreeString(ei.bstrHelpFile);

  pimlang2->Release();
  pF->Release();
  delete[] tmp;

  return hr;
}

HRESULT ScriptLoad(const wchar_t* filename)
{
    return LoadScript(g_script, filename, false);
}

HRESULT CMainFrame::RunDocumentController(const CString& path)
{
    const bool classic = FbeScripts::UsesClassicCompatibility();
    const auto session = std::make_shared<FbeScripts::DocumentControllerSession>(*this, path);
    auto& engine = session->engine;
    CComObject<AutomationWindow>* window = nullptr;
    HRESULT hr = CComObject<AutomationWindow>::CreateInstance(&window);
    if (FAILED(hr)) return hr;
    CComPtr<IDispatch> windowLifetime(window);
    if (FAILED(hr = window->Initialize(m_hWnd, classic ? session : nullptr))) return hr;
    CComPtr<IDispatch> documentLifetime;
    if (classic) {
        CComObject<AutomationDocument>* document = nullptr;
        if (FAILED(hr = CComObject<AutomationDocument>::CreateInstance(&document))) return hr;
        documentLifetime = document;
        document->host = m_hWnd;
        window->BindAutomationDocument(document);
    }
    CComPtr<IActiveScriptSite> site;
    site.Attach(new (std::nothrow) ScriptSite(this, window, documentLifetime));
    if (!site) return E_OUTOFMEMORY;
    if (FAILED(hr = engine.CoCreateInstance(CLSID_JScript))) return hr;
    CComQIPtr<IActiveScriptProperty> properties(engine);
    if (properties) {
        CComVariant language(static_cast<long>(SCRIPTLANGUAGEVERSION_5_8));
        properties->SetProperty(SCRIPTPROP_INVOKEVERSIONING, nullptr, &language);
    }
    if (FAILED(hr = engine->SetScriptSite(site))) return hr;
    CComQIPtr<IActiveScriptParse> parser(engine);
    if (!parser) return E_NOINTERFACE;
    if (FAILED(hr = parser->InitNew())) return hr;
    if (FAILED(hr = engine->AddNamedItem(L"window", SCRIPTITEM_ISVISIBLE))) return hr;
    if (classic && FAILED(hr = engine->AddNamedItem(L"document", SCRIPTITEM_ISVISIBLE))) return hr;
    if (FAILED(hr = engine->SetScriptState(SCRIPTSTATE_STARTED))) return hr;
    if (classic) {
        static constexpr auto helpers = LR"js(
            function MsgBox(message) { window.external.MsgBox(String(message)); }
            function AskYesNo(message) { return window.external.AskYesNo(String(message)); }
            function InputBox(message, value, result) {
                result.$ = window.external.InputBox(message, "FBE script message", value);
                return window.external.GetModalResult();
            }
            function alert(message) { MsgBox(message); }
            function confirm(message) { return AskYesNo(message); }
            var apiRunCmd = (function (defaultMsgBox) {
                return function (path) {
                    var api = window.external;
                    path = String(path);
                    if (!/^(?:[A-Za-z]:[\\/]|\\\\)/.test(path))
                        path = api.CombinePath(api.GetCurrentScriptDirectory(), path);
                    var collect = MsgBox !== defaultMsgBox;
                    var run = JSON.parse(api.RunDocumentScriptEx(path, collect ? '{"collectMessages":true}' : '{}'));
                    var messages = run.messages || [];
                    for (var i = 0; i < messages.length; ++i) MsgBox(messages[i]);
                    if (run.status !== "ok")
                        throw new Error(1, run.errors.length ? run.errors[0].message : run.status);
                    return true;
                };
            })(MsgBox);
        )js";
        EXCEPINFO exception = {};
        hr = parser->ParseScriptText(helpers, nullptr, nullptr, nullptr, 0, 0, SCRIPTTEXT_ISVISIBLE, nullptr, &exception);
        ::SysFreeString(exception.bstrSource);
        ::SysFreeString(exception.bstrDescription);
        ::SysFreeString(exception.bstrHelpFile);
        if (FAILED(hr)) return hr;
    }
    if (FAILED(hr = LoadScript(engine, path, !classic))) return hr;
    if (FAILED(hr = engine->GetScriptDispatch(nullptr, &session->globals))) return hr;
    hr = CComDispatchDriver(session->globals).Invoke0(L"Run");
    if (SUCCEEDED(hr) && classic && !m_closing_modeless_controllers && session->HasDialogs()) {
        if (!SetTimer(ClassicModelessTimer, 250)) return E_FAIL;
        m_modeless_controllers.push_back(session);
        session->EnableCallbacks();
    }
    return hr;
}

#include "testing/ClassicModelessLifecycle.inl"
