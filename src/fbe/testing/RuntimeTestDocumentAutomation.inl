if (IsFbeTestScenario(L"classic-modeless-lifecycle")) return RunModelessLifecycleTest(output);

if (IsFbeTestScenario(L"classic-modeless-runtime")) {
    wchar_t filename[MAX_PATH] = {};
    const DWORD length = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_AUTOMATION_SCRIPT", filename, _countof(filename));
    CStringA report;
    bool passed = false;
    if (length && length < _countof(filename) && ScriptCards::UsesClassicController(filename)) {
        FbeScriptDiagnostics::ScopedDialogSuppression quiet;
        const CString base = CString(filename).Left(static_cast<int>(::PathFindFileNameW(filename) - filename));
        const CString finished = base + L"callback-result.txt";
        const auto pumpUntil = [&](const auto& ready) {
            const ULONGLONG deadline = ::GetTickCount64() + 12000;
            do {
                MSG message;
                while (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                    if (message.message == WM_QUIT) return false;
                    ::TranslateMessage(&message);
                    ::DispatchMessageW(&message);
                }
                if (ready()) return true;
                ::MsgWaitForMultipleObjectsEx(0, nullptr, 20, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            } while (::GetTickCount64() < deadline);
            return false;
        };
        RunScriptCommand(filename);
        report.AppendFormat("sessions-after-Run=%llu\r\n", static_cast<unsigned long long>(m_modeless_controllers.size()));
        const bool returned = FbeScripts::ExecutionContexts().empty() && !m_automation_controller_token &&
            ::GetFileAttributesW(finished) == INVALID_FILE_ATTRIBUTES;
        const auto callbackWritten = [&] { return ::GetFileAttributesW(finished) != INVALID_FILE_ATTRIBUTES; };
        wchar_t checkRestart[2] = {};
        const bool checkLifecycle = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_MODELESS_CHECK_RESTART",
            checkRestart, _countof(checkRestart)) == 1 && checkRestart[0] == L'1';
        bool duplicatePrevented = true;
        if (returned && checkLifecycle) {
            RunScriptCommand(filename);
            duplicatePrevented = m_modeless_controllers.size() == 1;
        }
        const bool called = returned && pumpUntil(callbackWritten);
        if (!called) {
            ::EnumThreadWindows(::GetCurrentThreadId(), [](HWND window, LPARAM data) -> BOOL {
                if (!::IsWindowVisible(window)) return TRUE;
                wchar_t title[256] = {}, type[64] = {};
                ::GetWindowTextW(window, title, _countof(title));
                ::GetClassNameW(window, type, _countof(type));
                auto& detail = *reinterpret_cast<CStringA*>(data);
                detail.AppendFormat("window=%s title=%s\r\n", static_cast<LPCSTR>(CW2A(type, CP_UTF8)),
                    static_cast<LPCSTR>(CW2A(title, CP_UTF8)));
                return TRUE;
            }, reinterpret_cast<LPARAM>(&report));
        }
        const bool released = called && pumpUntil([&] { return m_modeless_controllers.empty(); });
        bool restarted = !checkLifecycle;
        if (checkLifecycle && released && ::DeleteFileW(finished)) {
            RunScriptCommand(filename);
            restarted = pumpUntil(callbackWritten) && pumpUntil([&] { return m_modeless_controllers.empty(); });
        }
        report.AppendFormat("Run-returned-before-callback=%d\r\ncallback-file=%d\r\nduplicate-prevented=%d\r\n"
            "session-released=%d\r\nrestart=%d\r\n", returned ? 1 : 0, called ? 1 : 0, duplicatePrevented ? 1 : 0,
            released ? 1 : 0, restarted ? 1 : 0);
        passed = called && duplicatePrevented && released && restarted &&
            !m_automation_controller_token && FbeScripts::ExecutionContexts().empty();
    }
    report += passed ? "result=PASS\r\n" : "result=FAIL\r\n";
    DWORD written = 0;
    output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
    output.Close();
    ::PostQuitMessage(passed ? 0 : 1);
    return 0;
}

if (IsFbeTestScenario(L"document-automation-runtime")) {
    wchar_t filename[MAX_PATH] = {};
    const DWORD length = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_AUTOMATION_SCRIPT", filename, _countof(filename));
    bool passed = false;
    bool recheck = false;
    bool saveFault = false;
    bool saveOnExit = false;
    if (length && length < _countof(filename)) {
        FbeScriptDiagnostics::ScopedDialogSuppression quiet;
        const CString leaf(::PathFindFileNameW(filename));
        recheck = leaf == L"recheck.batch.js";
        saveFault = leaf == L"save-fault.batch.js";
        saveOnExit = leaf == L"source-exit.batch.js";
        if (saveFault || saveOnExit) ShowView(SOURCE);
        bool sourceHistory = true;
        if (leaf == L"source.batch.js") {
            const auto applyXml = [&](const CString& xml) {
                CComPtr<IDispatch> external;
                CComVariant value, text(static_cast<LPCWSTR>(xml));
                return SUCCEEDED(m_doc->m_body.Document()->parentWindow->get_external(&external)) &&
                    SUCCEEDED(CComDispatchDriver(external).Invoke1(L"SetXML", &text, &value)) &&
                    value.vt == VT_BOOL && value.boolVal == VARIANT_TRUE;
            };
            const CString originalEncoding = m_doc->EffectiveSaveEncoding();
            CString bodyXml;
            sourceHistory = m_xml_script_backend.GetSourceText(bodyXml) &&
                applyXml(XmlWithAutomationEncoding(bodyXml, L"windows-1251")) &&
                m_doc->EffectiveSaveEncoding() == L"windows-1251" && DocChanged();
            m_doc->m_body.SetFocus();
            SendMessage(WM_COMMAND, MAKEWPARAM(ID_EDIT_UNDO, 0), 0);
            sourceHistory = sourceHistory && m_doc->EffectiveSaveEncoding() == originalEncoding && !DocChanged();
            SendMessage(WM_COMMAND, MAKEWPARAM(ID_EDIT_REDO, 0), 0);
            sourceHistory = sourceHistory && m_doc->EffectiveSaveEncoding() == L"windows-1251" && DocChanged();
            SendMessage(WM_COMMAND, MAKEWPARAM(ID_EDIT_UNDO, 0), 0);
            sourceHistory = sourceHistory && m_doc->EffectiveSaveEncoding() == originalEncoding && !DocChanged();
            ShowView(SOURCE);
            CString original;
            sourceHistory = sourceHistory && m_xml_script_backend.GetSourceText(original);
            const auto bytes = FbeScripts::SourceBytes(m_source);
            const auto offset = bytes.find("automation-test");
            if (offset != std::string::npos) {
                m_source.SendMessage(SCI_SETSEL, offset, offset + strlen("automation-test"));
                m_source.SendMessage(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>("automation-manual"));
            } else sourceHistory = false;
            CString manual;
            sourceHistory = sourceHistory && m_xml_script_backend.GetSourceText(manual) && DocChanged();
            CString changed(manual);
            sourceHistory = sourceHistory && changed.Replace(L"automation-manual", L"automation-script") == 1 &&
                applyXml(changed) && DocChanged();
            CString actual;
            const auto checkHistory = [&](UINT command, const CString& expected, bool dirty) {
                m_source.SendMessage(command);
                return m_xml_script_backend.GetSourceText(actual) && actual == expected && DocChanged() == dirty;
            };
            sourceHistory = sourceHistory && checkHistory(SCI_UNDO, manual, true) &&
                checkHistory(SCI_UNDO, original, false) && checkHistory(SCI_REDO, manual, true) &&
                checkHistory(SCI_REDO, changed, true) && checkHistory(SCI_UNDO, manual, true) &&
                checkHistory(SCI_UNDO, original, false);
            ShowView(BODY);
            sourceHistory = sourceHistory && !IsSourceActive() && !DocChanged() &&
                m_xml_script_backend.GetSourceText(actual) && actual.Find(L"automation-test") >= 0;
            ShowView(SOURCE);
        }
        std::atomic<bool> stopDriver(false);
        std::thread driver;
        bool dialogProbePassed = true;
        CStringA dialogChecks;
        FbeScripts::Clipboard::TestStorage dialogClipboard;
        struct RestoreDialogClipboard {
            FbeScripts::Clipboard::TestStorage* previous = FbeScripts::Clipboard::testStorage;
            ~RestoreDialogClipboard() { FbeScripts::Clipboard::testStorage = previous; }
        } restoreDialogClipboard;
        std::shared_ptr<FbeScripts::ScriptResourceLifetime> cancellation;
        if (leaf == L"example-cancel.batch.js") {
            // Model a controller progress resource cancelled after the target
            // book opens, independently of the shell progress window timing.
            struct CancelWhenBookOpens : FbeScripts::ScriptResourceLifetime {
                std::function<bool()> bookIsOpen;
                bool IsCancelled() const override { return bookIsOpen(); }
            };
            const auto progress = std::make_shared<CancelWhenBookOpens>();
            progress->bookIsOpen = [&]() {
                return m_document_session.HasDocument() && m_doc->m_namevalid &&
                    wcscmp(::PathFindFileNameW(m_doc->m_filename), L"06 guard.fb2") == 0;
            };
            cancellation = progress;
        }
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
        } else if (leaf == L"reopen.batch.js") {
            const DWORD editorThread = ::GetCurrentThreadId();
            driver = std::thread([&stopDriver, editorThread]() {
                HWND previous = nullptr;
                const WORD answers[] = {IDYES, IDNO, IDCANCEL, IDYES, IDNO, IDCANCEL, IDYES, IDNO, IDCANCEL};
                for (const auto answer : answers) {
                    if (stopDriver) break;
                    while (!stopDriver && previous && ::IsWindowVisible(previous)) ::Sleep(15);
                    struct Probe { WORD answer; HWND found = nullptr; } probe{answer};
                    while (!stopDriver && !probe.found) {
                        ::EnumThreadWindows(editorThread, [](HWND window, LPARAM data) -> BOOL {
                            auto& probe = *reinterpret_cast<Probe*>(data);
                            wchar_t name[64] = {};
                            ::GetClassNameW(window, name, _countof(name));
                            if (!::IsWindowVisible(window) || (wcscmp(name, L"FBEThemedMessageDialog") && wcscmp(name, L"#32770")) ||
                                !::GetDlgItem(window, IDYES) || !::GetDlgItem(window, IDNO) || !::GetDlgItem(window, IDCANCEL)) return TRUE;
                            probe.found = window;
                            ::PostMessageW(window, WM_COMMAND, MAKEWPARAM(probe.answer, BN_CLICKED),
                                reinterpret_cast<LPARAM>(::GetDlgItem(window, probe.answer)));
                            return FALSE;
                        }, reinterpret_cast<LPARAM>(&probe));
                        if (!probe.found) ::Sleep(15);
                    }
                    previous = probe.found;
                }
            });
        } else if (leaf == L"api-dialogs.batch.js") {
            const DWORD editorThread = ::GetCurrentThreadId();
            wchar_t folder[MAX_PATH] = {}, points[12] = {};
            const DWORD count = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_AUTOMATION_VISUAL", folder, _countof(folder));
            const CString captures(count && count < _countof(folder) ? folder : L"");
            ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_AUTOMATION_DPI", points, _countof(points));
            const UINT dpi = wcstoul(points, nullptr, 10);
            if (!captures.IsEmpty()) FbeScripts::Clipboard::testStorage = &dialogClipboard;
            driver = std::thread([&stopDriver, &dialogProbePassed, &dialogChecks, editorThread, captures, dpi]() {
                for (int step = 0; step < (captures.IsEmpty() ? 6 : 5) && !stopDriver;) {
                    const wchar_t* names[] = {L"Scripting form probe", L"Scripting form cancel", L"Scripting table probe",
                        L"Scripting report probe", L"Scripting preview probe", L"Scripting preview limit"};
                    const HWND window = ScriptDialogProbe::FindDialog(editorThread, names[step]);
                    if (!window) { ::Sleep(20); continue; }
                    if (!captures.IsEmpty()) {
                        const wchar_t* files[] = {L"form.png", L"form-cancel.png", L"table.png", L"report.png", L"preview.png"};
                        const bool shot = ScriptDialogProbe::ResizeAndCapture(window, dpi, captures + L"\\" + files[step]);
                        const bool keyboard = ScriptDialogProbe::NavigateFromDefault(window, editorThread);
                        dialogChecks.AppendFormat("dialog-%d-capture=%d keyboard=%d\r\n", step, shot, keyboard);
                        dialogProbePassed = dialogProbePassed && shot && keyboard;
                        if (step == 0) {
                            ::SendMessageW(window, WM_VSCROLL, SB_BOTTOM, 0);
                            const auto last = ::GetDlgItem(window, 6230);
                            const bool scrolled = last && ::IsWindowVisible(last) &&
                                ScriptDialogProbe::Capture(window, captures + L"\\form-scrolled.png");
                            dialogProbePassed = dialogProbePassed && scrolled;
                            ::SendMessageW(window, WM_VSCROLL, SB_TOP, 0);
                        } else if (step >= 2) {
                            constexpr UINT copyReport = 5810;
                            ::SendMessageW(window, WM_COMMAND, MAKEWPARAM(copyReport, BN_CLICKED), 0);
                            if (step == 2) {
                                const HWND list = ::GetDlgItem(window, IDC_ARCHIVE_ENTRY_LIST);
                                ::SendMessageW(list, LVM_ENSUREVISIBLE, 81, FALSE);
                                const bool scrolled = ::SendMessageW(list, LVM_GETTOPINDEX, 0, 0) > 0;
                                ::SendMessageW(list, LVM_ENSUREVISIBLE, 0, FALSE);
                                const bool csv = ScriptDialogProbe::SaveThroughDialog(window, editorThread, captures + L"\\table.csv");
                                const bool tsv = ScriptDialogProbe::SaveThroughDialog(window, editorThread, captures + L"\\table.tsv");
                                dialogProbePassed = dialogProbePassed && scrolled && csv && tsv;
                                dialogChecks.AppendFormat("table-scroll=%d csv=%d tsv=%d\r\n", scrolled, csv, tsv);
                            } else if (step == 3) {
                                const bool found = ScriptDialogProbe::FindReportText(window);
                                const bool txt = ScriptDialogProbe::SaveThroughDialog(window, editorThread, captures + L"\\report.txt");
                                dialogProbePassed = dialogProbePassed && found && txt;
                                dialogChecks.AppendFormat("report-search=%d txt=%d\r\n", found, txt);
                            } else {
                                const bool fold = ScriptDialogProbe::TogglePreviewFold(window);
                                const bool txt = ScriptDialogProbe::SaveThroughDialog(window, editorThread, captures + L"\\preview.txt");
                                dialogProbePassed = dialogProbePassed && fold && txt;
                                dialogChecks.AppendFormat("preview-fold=%d txt=%d\r\n", fold, txt);
                            }
                        }
                    }
                    if (step == 0) {
                        const HWND number = ::GetDlgItem(window, 6010);
                        if (!number) break;
                        ::SendMessageW(number, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(L"99"));
                        ::SendMessageW(window, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
                        if (!::IsWindow(window)) break;
                        ::SendMessageW(number, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(L"7"));
                    } else if (step == 2) {
                        const HWND list = ::GetDlgItem(window, IDC_ARCHIVE_ENTRY_LIST);
                        NMLISTVIEW sort = {};
                        sort.hdr.hwndFrom = list;
                        sort.hdr.idFrom = IDC_ARCHIVE_ENTRY_LIST;
                        sort.hdr.code = LVN_COLUMNCLICK;
                        ::SendMessageW(window, WM_NOTIFY, IDC_ARCHIVE_ENTRY_LIST, reinterpret_cast<LPARAM>(&sort));
                        LVITEM state = {};
                        state.state = state.stateMask = LVIS_SELECTED;
                        ::SendMessageW(list, LVM_SETITEMSTATE, 0, reinterpret_cast<LPARAM>(&state));
                    }
                    const WORD command = step == 1 ? IDCANCEL : IDOK;
                    ::PostMessageW(window, WM_COMMAND, MAKEWPARAM(command, BN_CLICKED), 0);
                    ++step;
                }
            });
        }
        for (const auto& script : m_scripts.Menu().Items()) {
            if (!script.isFolder && script.commandId > 0 && script.path.CompareNoCase(filename) == 0) {
                if (cancellation) RunScriptCommand(script.path, cancellation);
                else SendMessage(WM_COMMAND, MAKEWPARAM(ID_SCRIPT_BASE + script.commandId, 0), 0);
                break;
            }
        }
        stopDriver = true;
        if (driver.joinable()) driver.join();
        const bool queued = m_script_exit_mode != FbeScripts::SaveMode::None && m_document_session.HasDocument() &&
            !m_doc->m_namevalid && FbeScripts::ExecutionContexts().empty();
        if (saveOnExit) {
            passed = m_script_exit_mode == FbeScripts::SaveMode::Save && IsSourceActive() && m_doc->m_namevalid && DocChanged();
        } else if (saveFault && IsSourceActive() && m_doc->m_namevalid && DocChanged()) {
            const bool physicallySaved = AutomationSaveFault(L"after-write");
            m_source.SendMessage(SCI_UNDO);
            passed = DocChanged() == physicallySaved;
            ShowView(BODY);
            CString xml;
            passed = passed && !IsSourceActive() && DocChanged() == physicallySaved &&
                m_xml_script_backend.GetSourceText(xml) && xml.Find(L"source-fault-original") >= 0;
        } else if (recheck && queued && DocChanged()) {
            BOOL handled = FALSE;
            OnClose(WM_CLOSE, 0, 0, handled);
            passed = IsWindow() && m_script_exit_mode == FbeScripts::SaveMode::None && DocChanged();
        } else passed = !saveFault && !recheck && sourceHistory && queued && !DocChanged() && dialogProbePassed;
        if (!dialogChecks.IsEmpty()) {
            DWORD written = 0;
            output.Write(dialogChecks, static_cast<DWORD>(dialogChecks.GetLength()), &written);
        }
    }
    const CStringA report = passed ? "result=PASS\r\n" : "result=FAIL\r\n";
    DWORD written = 0;
    output.Write(report, report.GetLength(), &written);
    output.Close();
    if (!passed || recheck || saveFault) ::PostQuitMessage(passed ? 0 : 1);
    return 0;
}
