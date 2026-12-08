LRESULT CMainFrame::RunModelessLifecycleTest(CAtlFile& output)
{
    using namespace FbeScripts;
    enum class Phase { Reject, CloseFirst, FailRemaining, ObserveRestart, CloseEditor };
    Phase phase = Phase::Reject;
    MSHTML::IHTMLWindow2* first = nullptr;
    MSHTML::IHTMLWindow2* second = nullptr;
    unsigned rejected = 0, persistentFailures = 0;
    bool queriedSibling = false, closeSent = false, nestedPoll = false, insidePoll = false;
    bool closeDeferred = false, editorCloseSent = false;
    HRESULT closedDuringPoll = E_FAIL;
    const ModelessPollOverride probe = [&](MSHTML::IHTMLWindow2& window, VARIANT_BOOL* closed) -> HRESULT {
        if (insidePoll) {
            nestedPoll = true;
            return E_UNEXPECTED;
        }
        insidePoll = true;
        struct Reset { bool& value; ~Reset() { value = false; } } reset{insidePoll};
        if (phase == Phase::Reject) {
            if (!first) first = &window;
            if (&window == first && rejected < 2) {
                ++rejected;
                return RPC_E_CALL_REJECTED;
            }
            if (&window != first) {
                second = &window;
                queriedSibling = true;
            }
        } else if (phase == Phase::CloseFirst && &window == first && !closeSent) {
            closeSent = true;
            closedDuringPoll = window.raw_close();
            SendMessage(WM_TIMER, ClassicModelessTimer);
        } else if (phase == Phase::FailRemaining && &window == second) {
            ++persistentFailures;
            return RPC_E_SERVERCALL_RETRYLATER;
        } else if (phase == Phase::CloseEditor && !editorCloseSent) {
            editorCloseSent = true;
            SendMessage(WM_CLOSE);
            closeDeferred = m_editor_close_after_modeless_poll && IsWindow() && !m_modeless_controllers.empty();
        }
        return window.get_closed(closed);
    };
    struct ScopedProbe {
        const ModelessPollOverride* previous;
        ~ScopedProbe() { modelessPollOverride = previous; }
    } scoped{std::exchange(modelessPollOverride, &probe)};

    wchar_t filename[MAX_PATH] = {};
    CStringA report;
    const auto exists = [](const CString& path) { return ::GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES; };
    const auto check = [&](LPCSTR name, bool pass) {
        report.AppendFormat("%s=%s\r\n", name, pass ? "PASS" : "FAIL");
        return pass;
    };
    const auto pumpUntil = [&](const auto& ready) {
        const auto deadline = ::GetTickCount64() + 12000;
        while (!ready() && ::GetTickCount64() < deadline) {
            MSG message;
            if (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                if (message.message == WM_QUIT) return ready();
                ::TranslateMessage(&message);
                ::DispatchMessageW(&message);
            } else {
                ::MsgWaitForMultipleObjectsEx(0, nullptr, 25, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            }
        }
        return ready();
    };
    const auto count = [&]() {
        return m_modeless_controllers.size() == 1 ? m_modeless_controllers.front()->m_dialogs.size() : 0U;
    };
    bool passed = check("COM-state-classification",
        ClassifyModelessWindow(S_OK, VARIANT_FALSE) == ModelessWindowState::Open &&
        ClassifyModelessWindow(S_OK, VARIANT_TRUE) == ModelessWindowState::Closed &&
        ClassifyModelessWindow(RPC_E_DISCONNECTED, VARIANT_TRUE) == ModelessWindowState::Disconnected &&
        ClassifyModelessWindow(CO_E_OBJNOTCONNECTED, VARIANT_TRUE) == ModelessWindowState::Disconnected &&
        ClassifyModelessWindow(RPC_E_SERVER_DIED, VARIANT_TRUE) == ModelessWindowState::Disconnected &&
        ClassifyModelessWindow(RPC_E_SERVER_DIED_DNE, VARIANT_TRUE) == ModelessWindowState::Disconnected &&
        ClassifyModelessWindow(RPC_E_CALL_REJECTED, VARIANT_TRUE) == ModelessWindowState::Unavailable &&
        ClassifyModelessWindow(S_FALSE, VARIANT_TRUE) == ModelessWindowState::Unavailable);
    const DWORD length = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_AUTOMATION_SCRIPT", filename, _countof(filename));
    if (length && length < _countof(filename) && ScriptCards::UsesClassicController(filename)) {
        FbeScriptDiagnostics::ScopedDialogSuppression quiet;
        const CString base = CString(filename).Left(static_cast<int>(::PathFindFileNameW(filename) - filename));
        const CString pulse1 = base + L"pulse-1.txt", pulse2 = base + L"pulse-2.txt";
        RunScriptCommand(filename);
        const auto twoCallbacks = [&] { return exists(pulse1) && exists(pulse2); };
        const bool multiple = count() == 2 && pumpUntil(twoCallbacks);
        passed = check("two-live-dialogs", multiple) && passed;
        const bool temporary = multiple && ::DeleteFileW(pulse1) && ::DeleteFileW(pulse2) &&
            pumpUntil([&] { return rejected == 2 && queriedSibling && twoCallbacks(); }) && count() == 2;
        passed = check("transient-COM-error-keeps-session-and-callbacks", temporary) && passed;

        phase = Phase::CloseFirst;
        const bool sibling = temporary && pumpUntil([&] { return count() == 1; }) &&
            closeSent && SUCCEEDED(closedDuringPoll) && !nestedPoll &&
            ::DeleteFileW(pulse2) && pumpUntil([&] { return exists(pulse2); });
        passed = check("close-during-poll-keeps-sibling-and-blocks-reentry", sibling) && passed;

        phase = Phase::FailRemaining;
        const bool expired = sibling && pumpUntil([&] { return m_modeless_controllers.empty(); }) &&
            persistentFailures > 1;
        passed = check("persistent-COM-error-has-finite-retention", expired) && passed;

        phase = Phase::ObserveRestart;
        ::DeleteFileW(pulse1);
        ::DeleteFileW(pulse2);
        if (expired) RunScriptCommand(filename);
        const bool restarted = expired && count() == 2 && pumpUntil(twoCallbacks);
        passed = check("restart-after-release", restarted) && passed;

        struct BridgeProbe { LPCWSTR getter, member; CComVariant object; DISPID id = DISPID_UNKNOWN; };
        BridgeProbe bridges[] = {
            {L"GetBridge", L"RecordPulse", {}},
            {L"GetExternalBridge", L"GetProgramVersion", {}},
            {L"GetDocumentBridge", L"getElementById", {}}
        };
        bool bridgeIdsAvailable = restarted;
        if (restarted) {
            const auto& session = m_modeless_controllers.front();
            for (auto& bridge : bridges) {
                LPOLESTR name = const_cast<LPOLESTR>(bridge.member);
                const HRESULT obtained = CComDispatchDriver(session->globals).Invoke0(bridge.getter, &bridge.object);
                bridgeIdsAvailable &= SUCCEEDED(obtained) && bridge.object.vt == VT_DISPATCH &&
                    SUCCEEDED(bridge.object.pdispVal->GetIDsOfNames(IID_NULL, &name, 1, LOCALE_USER_DEFAULT, &bridge.id));
            }
        }
        if (restarted) RunScriptCommand(base + L"classic-controller-peer.js");
        const bool twoSessions = restarted && m_modeless_controllers.size() == 2 &&
            pumpUntil([&] { return exists(base + L"pulse-3.txt") && exists(base + L"pulse-4.txt"); });
        passed = check("multiple-controller-sessions", twoSessions) && passed;
        phase = Phase::CloseEditor;
        const bool closedFrame = twoSessions && pumpUntil([&] { return !IsWindow(); }) &&
            editorCloseSent && closeDeferred && m_modeless_controllers.empty() && !nestedPoll;
        passed = check("close-editor-from-poll-with-live-dialogs", closedFrame) && passed;
        bool disconnected = closedFrame && bridgeIdsAvailable;
        if (disconnected) {
            DISPPARAMS args = {};
            for (const auto& bridge : bridges) {
                LPOLESTR name = const_cast<LPOLESTR>(bridge.member);
                DISPID id = DISPID_UNKNOWN;
                disconnected &= bridge.object.pdispVal->GetIDsOfNames(IID_NULL, &name, 1, LOCALE_USER_DEFAULT,
                    &id) == RPC_E_DISCONNECTED;
                disconnected &= bridge.object.pdispVal->Invoke(bridge.id, IID_NULL, LOCALE_USER_DEFAULT,
                    DISPATCH_METHOD, &args, nullptr, nullptr, nullptr) == RPC_E_DISCONNECTED;
            }
        }
        passed = check("retained-bridges-reject-lookup-and-cached-call-after-shutdown", disconnected) && passed;
    } else {
        passed = check("classic-test-controller", false);
    }
    report += passed ? "result=PASS\r\n" : "result=FAIL\r\n";
    DWORD written = 0;
    output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
    output.Close();
    ::PostQuitMessage(passed ? 0 : 1);
    return 0;
}
