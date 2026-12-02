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
        } else if (leaf == L"api-dialogs.batch.js") {
            const DWORD editorThread = ::GetCurrentThreadId();
            driver = std::thread([&stopDriver, editorThread]() {
                for (int step = 0; step < 5 && !stopDriver;) {
                    HWND window = nullptr;
                    const wchar_t* names[] = {L"Scripting form probe", L"Scripting form cancel", L"Scripting table probe",
                        L"Scripting report probe", L"Scripting preview probe"};
                    struct Probe { LPCWSTR caption; HWND& window; } probe{names[step], window};
                    ::EnumThreadWindows(editorThread, [](HWND candidate, LPARAM data) -> BOOL {
                        const auto& probe = *reinterpret_cast<const Probe*>(data);
                        if (!::IsWindowVisible(candidate)) return TRUE;
                        wchar_t type[16] = {};
                        if (!::GetClassNameW(candidate, type, _countof(type)) || wcscmp(type, L"#32770") != 0) return TRUE;
                        wchar_t title[100] = {};
                        DWORD_PTR length = 0;
                        if (!::SendMessageTimeoutW(candidate, WM_GETTEXT, _countof(title), reinterpret_cast<LPARAM>(title),
                            SMTO_ABORTIFHUNG | SMTO_BLOCK, 200, &length) || wcscmp(title, probe.caption) != 0) return TRUE;
                        probe.window = candidate;
                        return FALSE;
                    }, reinterpret_cast<LPARAM>(&probe));
                    if (!window) { ::Sleep(20); continue; }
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
                SendMessage(WM_COMMAND, MAKEWPARAM(ID_SCRIPT_BASE + script.commandId, 0), 0);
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
        } else passed = !saveFault && !recheck && sourceHistory && queued && !DocChanged();
    }
    const CStringA report = passed ? "result=PASS\r\n" : "result=FAIL\r\n";
    DWORD written = 0;
    output.Write(report, report.GetLength(), &written);
    output.Close();
    if (!passed || recheck || saveFault) ::PostQuitMessage(passed ? 0 : 1);
    return 0;
}
