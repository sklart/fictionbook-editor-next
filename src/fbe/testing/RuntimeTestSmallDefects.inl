// Native regressions for the small pre-release fixes. Only the dedicated
// isolated runtime scenario calls these helpers.
#include "../ExternalHelper.h"
#include "../extras/ColorButton.h"

struct SpellerUndoStateRuntimeProbe {
    class QueryTarget : public CComObjectRootEx<CComSingleThreadModel>, public IOleCommandTarget {
    public:
        BEGIN_COM_MAP(QueryTarget) COM_INTERFACE_ENTRY(IOleCommandTarget) END_COM_MAP()
        HRESULT reply = S_OK;
        DWORD flags = 0;
        bool writeFlags = true, argumentsValid = true;
        unsigned queries = 0, executions = 0;
        STDMETHOD(QueryStatus)(const GUID* group, ULONG count, OLECMD commands[], OLECMDTEXT* commandText) {
            ++queries;
            const bool valid = group && ::IsEqualGUID(*group, CGID_MSHTML) && count == 1 && commands &&
                commands[0].cmdID == IDM_UNDO && commands[0].cmdf == 0 && !commandText;
            argumentsValid = argumentsValid && valid;
            if (!valid) return E_INVALIDARG;
            if (writeFlags) commands[0].cmdf = flags;
            return reply;
        }
        STDMETHOD(Exec)(const GUID*, DWORD, DWORD, VARIANT*, VARIANT*) {
            ++executions;
            return E_NOTIMPL;
        }
    };
    static bool Check(CStringA& report) {
        CComObject<QueryTarget>* mock = nullptr;
        if (FAILED(CComObject<QueryTarget>::CreateInstance(&mock)) || !mock) return false;
        CComPtr<IOleCommandTarget> target(mock);
        bool passed = true;
        const auto record = [&](const char* name, bool result) {
            report.AppendFormat("speller-undo-%s=%d\n", name, result);
            passed = passed && result;
        };
        const auto check = [&](const char* name, HRESULT reply, DWORD flags, bool writeFlags, bool expected) {
            mock->reply = reply; mock->flags = flags; mock->writeFlags = writeFlags;
            record(name, CSpeller::QueryUndoState(target) == expected);
        };
        record("null-target", !CSpeller::QueryUndoState(nullptr));
        check("query-enabled", S_OK, OLECMDF_SUPPORTED | OLECMDF_ENABLED, true, true);
        check("query-failure-untouched", E_FAIL, 0, false, false);
        check("query-failure-enabled", E_FAIL, OLECMDF_SUPPORTED | OLECMDF_ENABLED, true, false);
        check("query-not-supported", OLECMDERR_E_NOTSUPPORTED, 0, false, false);
        check("query-success-zero", S_OK, 0, true, false);
        check("query-disabled", S_OK, OLECMDF_SUPPORTED, true, false);
        check("query-other-flags", S_OK, OLECMDF_SUPPORTED | OLECMDF_LATCHED, true, false);
        check("query-enabled-retry", S_OK, OLECMDF_SUPPORTED | OLECMDF_ENABLED, true, true);
        record("query-initialization", mock->argumentsValid && mock->queries == 8);
        record("query-no-exec", mock->executions == 0);
        return passed;
    }
};

static bool CheckMalformedGeneratedIdDispatch()
{
    CComObject<ExternalHelper>* helper = nullptr;
    CComPtr<IDispatch> dispatch;
    if (FAILED(CComObject<ExternalHelper>::CreateInstance(&helper)) || !helper) return false;
    helper->AddRef();
    dispatch.Attach(static_cast<IDispatch*>(helper));
    DISPID id = DISPID_UNKNOWN;
    wchar_t methodName[] = L"_SetGeneratedDocumentId";
    LPOLESTR name = methodName;
    if (FAILED(dispatch->GetIDsOfNames(IID_NULL, &name, 1, LOCALE_USER_DEFAULT, &id)) || id != 1005) return false;
    const auto invoke = [&](DISPPARAMS* parameters) {
        return dispatch->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_METHOD, parameters, nullptr, nullptr, nullptr);
    };
    DISPPARAMS malformed = {};
    malformed.cArgs = 1;
    DISPPARAMS zero = {};
    CComVariant value(L"guard-test");
    DISPPARAMS valid = {};
    valid.cArgs = 1;
    valid.rgvarg = &value;
    return invoke(&malformed) == E_POINTER && invoke(&zero) == DISP_E_BADPARAMCOUNT &&
        invoke(nullptr) == DISP_E_BADPARAMCOUNT && invoke(&valid) == E_UNEXPECTED;
}

template<class Checkpoint>
static bool CheckColorButtonCaptureLoss(HWND parent, bool& firstCancel, bool& accept, bool& secondCancel, const Checkpoint& checkpoint)
{
    struct Fixture {
        enum class Action { LoseCapture, AcceptColor };
        Action action = Action::LoseCapture;
        unsigned accepted = 0, cancelled = 0, closed = 0;
        bool acted = false;
        static LRESULT CALLBACK OwnerProc(HWND hwnd, UINT message, WPARAM wParam,
            LPARAM lParam, UINT_PTR, DWORD_PTR data) {
            auto& fixture = *reinterpret_cast<Fixture*>(data);
            if (message == WM_NOTIFY && lParam) {
                const auto* notification = reinterpret_cast<const NMHDR*>(lParam);
                if (notification->idFrom == 1) {
                    if (notification->code == CPN_SELENDOK) ++fixture.accepted;
                    if (notification->code == CPN_SELENDCANCEL) ++fixture.cancelled;
                    if (notification->code == CPN_CLOSEUP) ++fixture.closed;
                }
            }
            return ::DefSubclassProc(hwnd, message, wParam, lParam);
        }
        static void CALLBACK Timer(HWND owner, UINT, UINT_PTR id, DWORD) {
            auto* fixture = reinterpret_cast<Fixture*>(::GetPropW(owner, L"FbeColorButtonCaptureRegression"));
            if (!fixture) return;
            const HWND captured = ::GetCapture();
            wchar_t name[64] = {};
            if (!captured || !::GetClassNameW(captured, name, _countof(name)) || wcscmp(name, L"ColorPicker") != 0)
                return;
            ::KillTimer(owner, id);
            if (fixture->action == Action::AcceptColor) {
                fixture->acted = ::PostMessageW(captured, WM_KEYDOWN, VK_RIGHT, 0) &&
                    ::PostMessageW(captured, WM_KEYDOWN, VK_RETURN, 0);
                if (!fixture->acted) ::ReleaseCapture();
            } else {
                fixture->acted = ::ReleaseCapture() && ::GetCapture() != captured;
            }
        }
    } fixture;
    const HWND owner = ::CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE,
        20, 20, 220, 100, parent, nullptr, ::GetModuleHandleW(nullptr), nullptr);
    if (!owner) return false;
    checkpoint("colorbutton-owner-created");
    struct OwnerScope { HWND owner; ~OwnerScope() { ::DestroyWindow(owner); } } ownerScope{owner};
    const HWND nativeButton = ::CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE,
        5, 5, 100, 30, owner, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(1)), ::GetModuleHandleW(nullptr), nullptr);
    if (!nativeButton || !::SetWindowSubclass(owner, Fixture::OwnerProc, 1, reinterpret_cast<DWORD_PTR>(&fixture))) return false;
    checkpoint("colorbutton-parent-subclassed");
    struct SubclassScope {
        HWND owner;
        ~SubclassScope() {
            ::RemovePropW(owner, L"FbeColorButtonCaptureRegression");
            ::RemoveWindowSubclass(owner, Fixture::OwnerProc, 1);
        }
    } subclassScope{owner};
    CColorButton button;
    checkpoint("colorbutton-constructed");
    if (!::SetPropW(owner, L"FbeColorButtonCaptureRegression", reinterpret_cast<HANDLE>(&fixture)) ||
        !button.SubclassWindow(nativeButton)) return false;
    checkpoint("colorbutton-control-subclassed");
    const COLORREF initial = RGB(17, 34, 51);
    button.SetColor(initial);
    const auto click = [&](Fixture::Action action) {
        fixture.action = action;
        fixture.accepted = fixture.cancelled = fixture.closed = 0;
        fixture.acted = false;
        const UINT_PTR timer = ::SetTimer(owner, 1, 25, Fixture::Timer);
        if (!timer) return false;
        BOOL handled = TRUE;
        button.OnClicked(BN_CLICKED, 1, nativeButton, handled);
        ::KillTimer(owner, timer);
        return fixture.acted && fixture.closed == 1;
    };
    checkpoint("colorbutton-first-click-begin");
    firstCancel = click(Fixture::Action::LoseCapture) && fixture.accepted == 0 &&
        fixture.cancelled == 1 && button.GetColor() == initial;
    checkpoint(firstCancel ? "colorbutton-first-click-pass" : "colorbutton-first-click-fail");
    checkpoint("colorbutton-accept-begin");
    accept = click(Fixture::Action::AcceptColor) && fixture.accepted == 1 &&
        fixture.cancelled == 0 && button.GetColor() == CLR_DEFAULT;
    checkpoint(accept ? "colorbutton-accept-pass" : "colorbutton-accept-fail");
    const COLORREF before = button.GetColor();
    checkpoint("colorbutton-repeated-click-begin");
    secondCancel = click(Fixture::Action::LoseCapture) && fixture.accepted == 0 &&
        fixture.cancelled == 1 && button.GetColor() == before;
    checkpoint(secondCancel ? "colorbutton-repeated-click-pass" : "colorbutton-repeated-click-fail");
    // Match dialog destruction: the HWND is destroyed while its ATL object
    // is alive, and the normal WM_NCDESTROY path detaches the wrapper.
    checkpoint("colorbutton-destroy-control-begin");
    const bool destroyed = ::DestroyWindow(nativeButton) != FALSE && button.m_hWnd == nullptr;
    checkpoint(destroyed ? "colorbutton-destroy-control-pass" : "colorbutton-destroy-control-fail");
    return firstCancel && accept && secondCancel && destroyed;
}

static bool CheckWordsCountOverflow(FB::Doc& doc, HWND owner)
{
    CSimpleArray<FB::Doc::Word> words;
    doc.GetWordList(FB::Doc::GW_INCLUDE_HYPHENS | FB::Doc::GW_HYPHENS_ONLY, words, L"P");
    if (words.GetSize() != 1 || words[0].word.CompareNoCase(L"one-word") != 0 || words[0].count != 1) return false;
    struct RestoreWords {
        std::vector<WordsItem> original;
        ~RestoreWords() { _Settings.m_words.swap(original); }
    } restore{_Settings.m_words};
    struct ModalResponse {
        HWND owner;
        bool closed = false;
        static BOOL CALLBACK Find(HWND dialog, LPARAM data) {
            auto& response = *reinterpret_cast<ModalResponse*>(data);
            if (::GetWindow(dialog, GW_OWNER) != response.owner || !::IsWindowVisible(dialog) ||
                !::GetDlgItem(dialog, IDC_WORDS_FR_EDIT_WORD)) return TRUE;
            if (const HWND list = ::GetDlgItem(dialog, IDC_WLIST)) ::SetFocus(list);
            response.closed = ::PostMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDCANCEL, BN_CLICKED), 0) != FALSE;
            return FALSE;
        }
        static void CALLBACK Tick(HWND owner, UINT, UINT_PTR, DWORD) {
            auto* response = reinterpret_cast<ModalResponse*>(::GetPropW(owner, L"FbeWordsCountOverflowRegression"));
            if (response && !response->closed)
                ::EnumThreadWindows(::GetCurrentThreadId(), &Find, reinterpret_cast<LPARAM>(response));
        }
    };
    const auto invoke = [&]() {
        ModalResponse response{owner};
        if (!::SetPropW(owner, L"FbeWordsCountOverflowRegression", reinterpret_cast<HANDLE>(&response))) return false;
        struct ModalScope {
            HWND owner;
            UINT_PTR timer = 0;
            ~ModalScope() {
                if (timer) ::KillTimer(owner, timer);
                ::RemovePropW(owner, L"FbeWordsCountOverflowRegression");
            }
        } modal{owner};
        modal.timer = ::SetTimer(owner, 0xFB57, 20, ModalResponse::Tick);
        if (!modal.timer) return false;
        return !ShowWordsDialog(doc, owner) && response.closed;
    };
    const auto setCount = [&](const wchar_t* decimal) {
        WordsItem item(CString(L"one-word"), 0);
        CProperty value;
        value = CString(decimal);
        if (!item.SetPropertyValue(L"Counted", value)) return false;
        _Settings.m_words = {item};
        return true;
    };
    const auto countIs = [&](int expected) {
        return _Settings.m_words.size() == 1 && _Settings.m_words[0].m_count == expected;
    };
    if (!setCount(L"2147483645") || !invoke() || !countIs(INT_MAX - 1)) return false;
    if (!invoke() || !countIs(INT_MAX) || !invoke() || !countIs(INT_MAX)) return false;
    if (!setCount(L"2147483647") || !invoke() || !countIs(INT_MAX)) return false;
    CProperty stored;
    return _Settings.m_words[0].GetPropertyValue(L"Counted", stored) && stored.GetStringValue() == L"2147483647";
}
