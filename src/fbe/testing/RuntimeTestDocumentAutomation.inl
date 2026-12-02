if (IsFbeTestScenario(L"document-automation-runtime")) {
    wchar_t filename[MAX_PATH] = {};
    const DWORD length = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_AUTOMATION_SCRIPT", filename, _countof(filename));
    bool passed = false;
    bool recheck = false;
    if (length && length < _countof(filename)) {
        FbeScriptDiagnostics::ScopedDialogSuppression quiet;
        const CString leaf(::PathFindFileNameW(filename));
        recheck = leaf == L"recheck.batch.js";
        bool sourceHistory = true;
        if (leaf == L"source.batch.js") {
            ShowView(SOURCE);
            CString original;
            sourceHistory = m_xml_script_backend.GetSourceText(original);
            CString changed(original);
            sourceHistory = sourceHistory && changed.Replace(L"automation-test", L"automation-history") == 1 &&
                m_xml_script_backend.ApplySourceText(changed, L"Source XML history").valid;
            CString actual;
            sourceHistory = sourceHistory && m_xml_script_backend.CanUndoFromSource(false) &&
                m_xml_script_backend.UndoFromSource(false) && m_xml_script_backend.GetSourceText(actual) &&
                actual == original && m_xml_script_backend.CanUndoFromSource(true) &&
                m_xml_script_backend.UndoFromSource(true) && m_xml_script_backend.GetSourceText(actual) &&
                actual == changed && m_xml_script_backend.UndoFromSource(false);
        }
        std::atomic<bool> stopDriver(false);
        std::thread driver;
        if (leaf == L"controller.batch.js") {
            const DWORD editorThread = ::GetCurrentThreadId();
            driver = std::thread([&stopDriver, editorThread]() {
                HWND button = nullptr;
                while (!stopDriver && !button) {
                    ::EnumThreadWindows(editorThread, [](HWND window, LPARAM data) -> BOOL {
                        wchar_t className[64] = {};
                        ::GetClassNameW(window, className, _countof(className));
                        if (!::IsWindowVisible(window) ||
                            (wcscmp(className, L"FBEThemedMessageDialog") && wcscmp(className, L"#32770")) ||
                            !::GetDlgItem(window, IDYES) || !::GetDlgItem(window, IDNO)) return TRUE;
                        HWND cancel = ::GetDlgItem(window, IDCANCEL);
                        if (!cancel) return TRUE;
                        *reinterpret_cast<HWND*>(data) = cancel;
                        ::PostMessageW(window, WM_COMMAND, MAKEWPARAM(IDCANCEL, BN_CLICKED), reinterpret_cast<LPARAM>(cancel));
                        return FALSE;
                    }, reinterpret_cast<LPARAM>(&button));
                    if (!button) ::Sleep(20);
                }
            });
        }
        for (const auto& script : m_scripts.Menu().Items()) {
            if (!script.isFolder && script.commandId > 0 && script.path.CompareNoCase(filename) == 0) {
                SendMessage(WM_COMMAND, MAKEWPARAM(ID_SCRIPT_BASE + script.commandId, 0), 0);
                break;
            }
        }
        stopDriver = true;
        if (driver.joinable()) driver.join();
        const bool queued = m_script_exit_mode != FbeScripts::SaveMode::None && m_document_session.HasDocument() &&
            !m_doc->m_namevalid && FbeScripts::ExecutionContexts().empty();
        if (recheck && queued && DocChanged()) {
            BOOL handled = FALSE;
            OnClose(WM_CLOSE, 0, 0, handled);
            passed = IsWindow() && m_script_exit_mode == FbeScripts::SaveMode::None && DocChanged();
        } else passed = !recheck && sourceHistory && queued && !DocChanged();
    }
    const CStringA report = passed ? "result=PASS\r\n" : "result=FAIL\r\n";
    DWORD written = 0;
    output.Write(report, report.GetLength(), &written);
    output.Close();
    if (!passed || recheck) ::PostQuitMessage(passed ? 0 : 1);
    return 0;
}
