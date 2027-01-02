#include "RuntimeTestCommunityPasteLifecycle.inl"
#include "RuntimeTestCommunityPerformance.inl"
#include "RuntimeTestSettingsSearchPerformance.inl"
#include "RuntimeTestCommunityHref.inl"
#include "RuntimeTestCommunitySelection.inl"
#include "RuntimeTestCommunityBodyInput.inl"
#include "RuntimeTestCommunityClipboard.inl"
#include "RuntimeTestScriptingStage3A.inl"
#include "RuntimeTestScriptingStage3B.inl"
#include "RuntimeTestScriptingStage3C.inl"
#include "RuntimeTestScriptingStage3D.inl"
#include "RuntimeTestDocumentAutomation.inl"
#include "RuntimeTestScriptingExamples.inl"
#include "RuntimeTestScriptingDialogs.inl"
#include "RuntimeTestScriptingEnvironment.inl"
#include "RuntimeTestDocumentTree.inl"
#include "RuntimeTestPluginOptions.inl"
    if (IsFbeTestScenario(L"profile-capture-runtime") || IsFbeTestScenario(L"profile-card-state-runtime")) {
        bool passed = false;
        if (IsFbeTestScenario(L"profile-capture-runtime")) {
            wchar_t path[MAX_PATH] = {};
            const DWORD length = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_PROFILE_SOURCE", path, _countof(path));
            FbeProfile::Archive profile;
            FbeProfile::Selection selected;
            selected.set(static_cast<size_t>(FbeProfile::Component::Scripts));
            selected.set(static_cast<size_t>(FbeProfile::Component::ScriptIdentity));
            if (::GetEnvironmentVariableW(L"FBE_NEXT_TEST_PROFILE_SEARCH_TEMPLATES", nullptr, 0)) {
                selected.set(static_cast<size_t>(FbeProfile::Component::SearchHistory));
                selected.set(static_cast<size_t>(FbeProfile::Component::General));
            }
            passed = length && length < _countof(path) &&
                FbeProfile::CaptureProfile(_Settings, profile, selected) == S_OK &&
                FbeProfile::WriteArchive(path, profile, false) == S_OK;
        } else {
            const CString root = _Settings.GetScriptsFolder();
            const auto one = ScriptCards::LoadFile(root + L"first\\same.js");
            const auto two = ScriptCards::LoadFile(root + L"second\\same.js");
            const auto copy = ScriptCards::LoadFile(root + L"third\\same.js");
            FbeScripts::ScriptRegistry registry;
            const bool loaded = registry.Load();
            const auto* identity = loaded ? registry.FindByPath(L"first/same.js") : nullptr;
            passed = one.title == L"First card" && one.state == ScriptCards::State::Current &&
                two.title == L"Second card" && two.state == ScriptCards::State::Current &&
                copy.title == L"First card" && copy.state == ScriptCards::State::Changed &&
                identity && identity->uid == L"00000000-0000-4000-8000-000000000001";
        }
        const char* report = passed ? "result=PASS\r\n" : "result=FAIL\r\n";
        DWORD written = 0;
        output.Write(report, static_cast<DWORD>(strlen(report)), &written);
        output.Close();
        ::PostQuitMessage(passed ? 0 : 1);
        return 0;
    }
    if (IsFbeTestScenario(L"profile-preview-performance")) {
        FbeProfile::Archive profile;
        FbeProfile::Selection all;
        all.set();
        CheckError(FbeProfile::CaptureProfile(_Settings, profile, all, true));
        std::vector<std::wstring> relativeScripts;
        unsigned cards = 0;
        for (const auto& file : profile.files) {
            if (file.path.rfind(L"Scripts/", 0) == 0 && file.path.size() >= 3 && file.path.substr(file.path.size() - 3) == L".js")
                relativeScripts.push_back(file.path.substr(8));
            if (file.path.rfind(L"ScriptCards/", 0) == 0) ++cards;
        }
        CheckError(relativeScripts.empty() ? E_FAIL : S_OK);
        auto fewer = all;
        fewer.reset(static_cast<size_t>(FbeProfile::Component::Scripts));
        FbeProfile::AssignmentReport expected, withoutScripts;
        CheckError(FbeProfile::InspectAssignments(profile, all, _Settings, expected, FbeProfile::RestoreMode::Exact));
        CheckError(FbeProfile::InspectAssignments(profile, fewer, _Settings, withoutScripts));
        const auto counts = [](const FbeProfile::AssignmentReport& result) {
            CString resultText;
            resultText.Format(FbeLoadRuntimeStringByKey(L"fbe.profile.diag.counts"),
                result.fromArchive, result.inTarget, result.inExternal,
                static_cast<unsigned>(result.unavailable.size()), result.lost);
            return resultText;
        };
        CString scriptPath = _Settings.GetScriptsFolder() + relativeScripts.front().c_str();
        scriptPath.Replace(L'/', L'\\');
        const auto second = scriptPath + L".preview-probe";
        auto refreshed = withoutScripts;
        if (refreshed.inTarget > 0) --refreshed.inTarget;
        refreshed.unavailable.emplace_back();

        struct Probe {
            HWND owner;
            FbeProfile::AssignmentPreview* preview = nullptr;
            CString exact, component, refreshed, script, moved;
            std::vector<ULONGLONG> times;
            unsigned phase = 0;
            bool renamed = false, verified = false, closeActive = false;
            ULONGLONG closeStart = 0;
            ULONGLONG deadline = ::GetTickCount64() + 20000;
        } probe{m_hWnd, nullptr, counts(expected), counts(withoutScripts), counts(refreshed), scriptPath, second, {}};
        auto preview = std::make_unique<FbeProfile::AssignmentPreview>(std::move(profile), _Settings);
        probe.preview = preview.get();
        ::SetPropW(m_hWnd, L"FBE.Test.PreviewBenchmark", &probe);
        const auto timer = ::SetTimer(m_hWnd, 0, 10, [](HWND frame, UINT, UINT_PTR, DWORD) {
            auto* probe = static_cast<Probe*>(::GetPropW(frame, L"FBE.Test.PreviewBenchmark"));
            if (!probe) return;
            ::EnumThreadWindows(::GetCurrentThreadId(), [](HWND dialog, LPARAM data) -> BOOL {
                auto& state = *reinterpret_cast<Probe*>(data);
                CListViewCtrl list(::GetDlgItem(dialog, IDC_PROFILE_COMPONENTS));
                if (!list.IsWindow() || ::GetWindow(dialog, GW_OWNER) != state.owner || !::IsWindowVisible(dialog))
                    return TRUE;
                if (::GetTickCount64() >= state.deadline) {
                    ::PostMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
                    return FALSE;
                }
                if (state.phase == 4) {
                    if (state.preview->Running()) {
                        state.closeStart = ::GetTickCount64();
                        state.closeActive = true;
                        ::SendMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
                    }
                    return FALSE;
                }
                const auto shown = U::GetWindowText(::GetDlgItem(dialog, IDC_PROFILE_PREVIEW));
                const auto click = [&](int id) {
                    const auto start = ::GetTickCount64();
                    ::SendDlgItemMessageW(dialog, id, BM_CLICK, 0, 0);
                    ::RedrawWindow(::GetDlgItem(dialog, id), nullptr, nullptr, RDW_UPDATENOW);
                    state.times.push_back(::GetTickCount64() - start);
                };
                const auto selectScripts = [&](bool checked) {
                    for (int item = 0; item < list.GetItemCount(); ++item) {
                        if (list.GetItemData(item) != static_cast<DWORD_PTR>(FbeProfile::Component::Scripts)) continue;
                        const auto start = ::GetTickCount64();
                        list.SetCheckState(item, checked);
                        ::RedrawWindow(list, nullptr, nullptr, RDW_UPDATENOW);
                        state.times.push_back(::GetTickCount64() - start);
                        break;
                    }
                };
                if (state.phase == 0 && !state.preview->Pending() && shown.GetLength() > 16) {
                    for (int i = 0; i < 6; ++i) {
                        click(IDC_PROFILE_SECONDARY_MODE);
                        click(IDC_PROFILE_REMOVE_MISSING);
                        click(IDC_PROFILE_REMOVE_MISSING);
                        click(IDC_PROFILE_PRIMARY_MODE);
                        selectScripts(false);
                        selectScripts(true);
                    }
                    click(IDC_PROFILE_SECONDARY_MODE);
                    click(IDC_PROFILE_REMOVE_MISSING);
                    state.phase = 1;
                } else if (state.phase == 1 && !state.preview->Pending() && shown.Find(state.exact) >= 0) {
                    click(IDC_PROFILE_PRIMARY_MODE);
                    selectScripts(false);
                    state.phase = 2;
                } else if (state.phase == 2 && !state.preview->Pending() && shown.Find(state.component) >= 0) {
                    state.renamed = ::MoveFileW(state.script, state.moved) != FALSE;
                    state.phase = 3;
                    if (!state.renamed) ::PostMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
                } else if (state.phase == 3 && !state.preview->Pending() && shown.Find(state.refreshed) >= 0) {
                    state.verified = true;
                    ::PostMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
                }
                return FALSE;
            }, reinterpret_cast<LPARAM>(probe));
        });
        if (timer) {
            CProfileTransferDialog dialog(L"Profile preview benchmark", L"Benchmark source", all, false, true, preview.get());
            dialog.DoModal(m_hWnd);
        }
        if (probe.renamed && !::MoveFileW(second, scriptPath)) probe.verified = false;
        ULONGLONG closeMs = 0;
        if (timer && probe.verified) {
            profile = preview->Finish();
            preview = std::make_unique<FbeProfile::AssignmentPreview>(std::move(profile), _Settings);
            probe.preview = preview.get();
            probe.phase = 4;
            probe.deadline = ::GetTickCount64() + 20000;
            {
                CProfileTransferDialog dialog(L"Close during forecast", L"Benchmark source", all, false, true, preview.get());
                dialog.DoModal(m_hWnd);
            }
            preview.reset();
            if (probe.closeActive) closeMs = ::GetTickCount64() - probe.closeStart;
        }
        if (timer) ::KillTimer(m_hWnd, timer);
        ::RemovePropW(m_hWnd, L"FBE.Test.PreviewBenchmark");
        CStringA report;
        for (auto ms : probe.times) report.AppendFormat("event_ms=%llu\r\n", ms);
        const bool passed = probe.times.size() == 40 && relativeScripts.size() >= 500 && cards >= 500 &&
            probe.verified && probe.closeActive && closeMs <= 100;
        report.AppendFormat("scripts=%u\r\ncards=%u\r\nclose_ms=%llu\r\nlatest_and_refresh=%d\r\nclosed_active=%d\r\nphase=%u\r\nresult=%s\r\n",
            static_cast<unsigned>(relativeScripts.size()), cards, closeMs, probe.verified, probe.closeActive, probe.phase,
            passed ? "PASS" : "FAIL");
        DWORD written = 0;
        output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
        output.Close();
        ::PostQuitMessage(passed ? 0 : 1);
        return 0;
    }
    if (IsFbeTestScenario(L"profile-queue-runtime")) {
        wchar_t source[MAX_PATH] = {};
        const DWORD length = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_PROFILE_SOURCE", source, _countof(source));
        HRESULT result = E_INVALIDARG;
        CString backup;
        unsigned filesToRemove = 0;
        FbeProfile::AssignmentReport assignments;
        const bool normalClose = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_PROFILE_CLOSE", nullptr, 0) != 0;
        struct DialogProbe {
            HWND owner;
            bool secondaryEnabled;
            bool showRemoval;
            bool chooseSecondary;
            bool chooseRemoval;
            bool passed = false;
        };
        const auto choose = [&](CProfileTransferDialog& dialog, DialogProbe& probe) {
            ::SetPropW(m_hWnd, L"FBE.Test.ProfileDialog", &probe);
            const UINT_PTR timer = ::SetTimer(m_hWnd, 0, 30, [](HWND frame, UINT, UINT_PTR, DWORD) {
                auto* state = static_cast<DialogProbe*>(::GetPropW(frame, L"FBE.Test.ProfileDialog"));
                if (!state) return;
                ::EnumThreadWindows(::GetCurrentThreadId(), [](HWND window, LPARAM data) -> BOOL {
                    auto& check = *reinterpret_cast<DialogProbe*>(data);
                    CListViewCtrl list(::GetDlgItem(window, IDC_PROFILE_COMPONENTS));
                    if (::GetWindow(window, GW_OWNER) != check.owner || !list.IsWindow() || !::IsWindowVisible(window))
                        return TRUE;
                    const CWindow primary(::GetDlgItem(window, IDC_PROFILE_PRIMARY_MODE));
                    CWindow secondary(::GetDlgItem(window, IDC_PROFILE_SECONDARY_MODE));
                    CWindow removal(::GetDlgItem(window, IDC_PROFILE_REMOVE_MISSING));
                    CRect listRect, labelRect, primaryRect, lastItem, clientRect;
                    list.GetWindowRect(&listRect);
                    ::GetWindowRect(::GetDlgItem(window, IDC_PROFILE_DESCRIPTION), &labelRect);
                    primary.GetWindowRect(&primaryRect);
                    list.GetClientRect(&clientRect);
                    const int count = list.GetItemCount();
                    const bool haveLast = count > 0 && list.GetItemRect(count - 1, &lastItem, LVIR_BOUNDS);
                    CRect gaps(0, 0, 0, 8);
                    ::MapDialogRect(window, &gaps);
                    const auto fits = [&] {
                        CRect client;
                        ::GetClientRect(window, &client);
                        ::MapWindowPoints(window, nullptr, reinterpret_cast<POINT*>(&client), 2);
                        CRect previous;
                        for (const int id : {IDC_PROFILE_DESCRIPTION, IDC_PROFILE_COMPONENTS, IDC_PROFILE_PRIMARY_MODE,
                                IDC_PROFILE_SECONDARY_MODE, IDC_PROFILE_REMOVE_MISSING, IDC_PROFILE_MODE_NOTE,
                                IDC_PROFILE_PREVIEW, IDC_PROFILE_FOOTER, IDOK}) {
                            const CWindow control(::GetDlgItem(window, id));
                            if (!control.IsWindowVisible()) continue;
                            CRect rect;
                            control.GetWindowRect(&rect);
                            if (rect.left < client.left || rect.right > client.right || rect.top < previous.bottom ||
                                rect.top < client.top || rect.bottom > client.bottom) return false;
                            if (id == IDC_PROFILE_MODE_NOTE || id == IDC_PROFILE_FOOTER) {
                                CClientDC dc(control);
                                const auto font = dc.SelectFont(control.GetFont());
                                const auto text = U::GetWindowText(control);
                                CRect measured(0, 0, rect.Width(), 0);
                                dc.DrawText(text, text.GetLength(), &measured, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL);
                                dc.SelectFont(font);
                                if (measured.Height() > rect.Height()) return false;
                            }
                            previous = rect;
                        }
                        return true;
                    };
                    check.passed = haveLast && clientRect.bottom - lastItem.bottom <= gaps.bottom && fits() &&
                        listRect.top - labelRect.bottom <= gaps.bottom && primaryRect.top - listRect.bottom <= gaps.bottom &&
                        ::IsDlgButtonChecked(window, IDC_PROFILE_PRIMARY_MODE) == BST_CHECKED &&
                        !!secondary.IsWindowEnabled() == check.secondaryEnabled &&
                        !!removal.IsWindowVisible() == check.showRemoval && !removal.IsWindowEnabled() &&
                        ::IsDlgButtonChecked(window, IDC_PROFILE_REMOVE_MISSING) == BST_UNCHECKED;
                    if (check.chooseSecondary) {
                        secondary.SendMessage(BM_CLICK);
                        check.passed = check.passed && fits() &&
                            ::IsDlgButtonChecked(window, IDC_PROFILE_SECONDARY_MODE) == BST_CHECKED &&
                            !!removal.IsWindowEnabled() == check.showRemoval &&
                            ::IsDlgButtonChecked(window, IDC_PROFILE_REMOVE_MISSING) == BST_UNCHECKED;
                    }
                    if (check.chooseRemoval) removal.SendMessage(BM_CLICK);
                    ::PostMessageW(window, WM_COMMAND, IDOK, 0);
                    return FALSE;
                }, reinterpret_cast<LPARAM>(state));
            });
            const bool accepted = timer && dialog.DoModal(m_hWnd) == IDOK && probe.passed;
            if (timer) ::KillTimer(m_hWnd, timer);
            ::RemovePropW(m_hWnd, L"FBE.Test.ProfileDialog");
            return accepted;
        };
        if (length && length < _countof(source)) {
            FbeProfile::Archive profile;
            CString skipped;
            if (_wcsicmp(::PathFindExtensionW(source), L".xml") == 0) {
                result = FbeProfile::ReadFolderProfile(_Settings, source, profile, skipped);
                if (SUCCEEDED(result) && skipped.Find(L"UnsupportedProfileFixture") < 0) result = E_FAIL;
            } else result = FbeProfile::ReadArchive(source, profile);
            wchar_t restore[4] = {};
            ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_PROFILE_RESTORE", restore, _countof(restore));
            const bool exact = restore[0] == L'2';
            const bool overlay = restore[0] == L'1';
            const bool isBackup = profile.backupComponents != 0;
            const auto available = FbeProfile::AvailableComponents(profile);
            if (result == S_OK) {
                CProfileTransferDialog dialog(L"Profile import test", L"Profile preview", available, false, isBackup);
                DialogProbe probe{m_hWnd, isBackup, isBackup, exact || overlay, exact};
                const auto expected = exact ? FbeProfile::RestoreMode::Exact :
                    overlay ? FbeProfile::RestoreMode::Overlay : FbeProfile::RestoreMode::Import;
                if (!choose(dialog, probe) || dialog.restoreMode != expected || dialog.selected != available) {
                    result = E_FAIL;
                } else {
                    FbeProfile::KeepComponents(profile, dialog.selected);
                    FbeProfile::RestorePlan approval;
                    if (normalClose) {
                        PersistProfileState();
                        CString reason;
                        if (!_Settings.TrySave(reason)) result = E_FAIL;
                    }
                    if (exact && result == S_OK) {
                        result = FbeProfile::PrepareExactRestore(profile, _Settings, approval);
                        filesToRemove = static_cast<unsigned>(approval.removals.size());
                    }
                    if (result == S_OK) result = FbeProfile::InspectAssignments(profile, dialog.selected, _Settings, assignments, expected);
                    if (result == S_OK) result = FbeProfile::QueueProfile(std::move(profile), _Settings, backup, dialog.restoreMode, exact ? &approval : nullptr);
                }
            }
            if (result == S_OK && ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_PROFILE_LAYOUT", nullptr, 0)) {
                wchar_t original[32] = {};
                ::GetEnvironmentVariableW(L"FBE_NEXT_UI_LOCALE", original, _countof(original));
                for (LPCWSTR locale : {L"en-US", L"ru-RU", L"uk-UA", L"de-DE", L"fr-FR", L"es-ES",
                        L"it-IT", L"pl-PL", L"pt-PT", L"nl-NL", L"cs-CZ", L"bg-BG"}) {
                    ::SetEnvironmentVariableW(L"FBE_NEXT_UI_LOCALE", locale);
                    FbeResetRuntimeLocalization();
                    FbeProfile::Selection all;
                    all.set();
                    CProfileTransferDialog exportDialog(L"Profile export test", CString(), all, true, false);
                    DialogProbe exportProbe{m_hWnd, true, false, true, false};
                    CProfileTransferDialog importDialog(L"Profile import test", CString(), all, false, true);
                    DialogProbe importProbe{m_hWnd, true, true, true, false};
                    if (!choose(exportDialog, exportProbe) || !exportDialog.backup || exportDialog.selected != all ||
                        !choose(importDialog, importProbe) || importDialog.restoreMode != FbeProfile::RestoreMode::Overlay) {
                        result = E_FAIL;
                        break;
                    }
                }
                ::SetEnvironmentVariableW(L"FBE_NEXT_UI_LOCALE", original[0] ? original : nullptr);
                FbeResetRuntimeLocalization();
            }
        }
        const bool passed = result == S_OK && !backup.IsEmpty();
        CStringA report;
        report.Format("result=%s\r\nhresult=0x%08lX\r\nfiles_to_remove=%u\r\nfrom_archive=%u\r\nin_target=%u\r\nin_external=%u\r\nunavailable=%u\r\n",
            passed ? "PASS" : "FAIL", static_cast<unsigned long>(result), filesToRemove,
            assignments.fromArchive, assignments.inTarget, assignments.inExternal,
            static_cast<unsigned>(assignments.unavailable.size()));
        DWORD written = 0;
        output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
        output.Close();
        if (passed && normalClose) PostMessage(WM_CLOSE);
        else ::PostQuitMessage(passed ? 0 : 1);
        return 0;
    }
	if (IsFbeTestScenario(L"quality-command-result"))
	{
		struct DialogProbe {
			HWND frame;
			CString cleanText;
			bool compact = false;
			bool detailed = false;
			bool captured = false;
		} probe{m_hWnd, FbeLoadRuntimeStringByKey(L"fbe.quality.no_errors_or_warnings")};
		::SetPropW(m_hWnd, L"FBE.Test.QualityDialog", &probe);
		const UINT_PTR timer = ::SetTimer(m_hWnd, 0, 40, [](HWND frame, UINT, UINT_PTR, DWORD) {
			auto* state = static_cast<DialogProbe*>(::GetPropW(frame, L"FBE.Test.QualityDialog"));
			if (!state) return;
			::EnumThreadWindows(::GetCurrentThreadId(), [](HWND window, LPARAM data) -> BOOL {
				auto& result = *reinterpret_cast<DialogProbe*>(data);
				if (::GetWindow(window, GW_OWNER) != result.frame || !::IsWindowVisible(window)) return TRUE;
				result.detailed = ::GetDlgItem(window, IDC_FB2_QUALITY_LIST) != nullptr;
				::EnumChildWindows(window, [](HWND child, LPARAM nested) -> BOOL {
					auto& state = *reinterpret_cast<DialogProbe*>(nested);
					state.compact = !state.cleanText.IsEmpty() && U::GetWindowText(child) == state.cleanText;
					return !state.compact;
				}, data);
				if (!result.compact && !result.detailed) return TRUE;
				result.captured = ScriptDialogProbe::CaptureFollowup(window,
					result.detailed ? L"quality-detailed.png" : L"quality-compact.png");
				::PostMessageW(window, WM_CLOSE, 0, 0);
				return FALSE;
			}, reinterpret_cast<LPARAM>(state));
		});
		if (timer) SendMessage(WM_COMMAND, ID_FILE_QUALITY_CHECK);
		if (timer) ::KillTimer(m_hWnd, timer);
		::RemovePropW(m_hWnd, L"FBE.Test.QualityDialog");
		const bool expectDetailed = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_QUALITY_EXPECT_DETAIL", nullptr, 0) != 0;
		const bool passed = timer && probe.captured && (expectDetailed ? probe.detailed : probe.compact) && !(probe.detailed && probe.compact);
		CStringA report;
		report.Format("compact=%d\ndetailed=%d\nresult=%s\n", probe.compact, probe.detailed, passed ? "pass" : "fail");
		DWORD written = 0;
		output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
		output.Close();
		::PostQuitMessage(passed ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"table-keyboard-selection"))
	{
		bool passed = true;
		CStringA report;
		const auto check = [&](const char* name, bool value) {
			report.AppendFormat("%s=%d\n", name, value);
			passed = passed && value;
		};
		try {
			ShowWindow(SW_SHOW);
			ShowView(BODY);
			auto& view = m_doc->m_body;
			view.SetFocus();
			MSHTML::IHTMLDocument2Ptr doc(view.Document());
			MSHTML::IHTMLDocument3Ptr html(doc);
			check("body-document-ready", doc != nullptr);
			const auto snapshot = [&] {
				const auto table = html->getElementById(L"logical-table");
				return table ? CString(static_cast<LPCWSTR>(_bstr_t(table->outerHTML))) : CString();
			};
			const auto before = snapshot();
			check("table-loaded", !before.IsEmpty());
			CheckError(doc->parentWindow->execScript(L"document.getElementById('fbw_body').focus();", L"JScript"));
			const auto select = [&](long row, long column) {
				view.ClearTableSelection();
				view.m_table_arrow_row = view.m_table_arrow_column = -1;
				FbeTable::Grid grid;
				if (!FbeTable::BuildGrid(html->getElementById(L"logical-table"), grid)) return false;
				const long index = grid.At(row, column);
				return index >= 0 && view.PlaceTableCaret(grid.cells[index].element);
			};
			const auto key = [&](int vk) {
				CString code;
				code.Format(L"var e=document.createEventObject();e.keyCode=%d;document.getElementById('logical-table').fireEvent('onkeydown',e);", vk);
				CheckError(doc->parentWindow->execScript(code.GetString(), L"JScript"));
			};
			const auto at = [&](LPCWSTR id) {
				const auto cell = view.TableCaretCell();
				if (cell && CString(static_cast<LPCWSTR>(cell->id)) == id) return true;
				report.AppendFormat("expected-%S=%S\n", id, cell ? static_cast<LPCWSTR>(cell->id) : L"<none>");
				return false;
			};
			check("empty-th-start", select(0, 1) && at(L"b"));
			key(VK_RIGHT); check("empty-th-right", at(L"c"));
			key(VK_DOWN); check("empty-td-colspan", at(L"d"));
			key(VK_DOWN); check("preserve-column-through-colspan", at(L"g"));
			key(VK_LEFT); check("empty-td-left", at(L"f"));
			key(VK_UP); check("empty-td-up", at(L"d"));
			key(VK_LEFT); check("enter-rowspan", at(L"a"));
			key(VK_DOWN); check("skip-own-rowspan", at(L"e"));
			OLECMD undo = { IDM_UNDO };
			view.QueryStatus(&undo, 1);
			check("navigation-read-only", snapshot() == before && !DocChanged() && (undo.cmdf & OLECMDF_ENABLED) == 0);

			check("row-anchor", select(2, 1));
			SendMessage(WM_COMMAND, ID_TABLE_SELECT_ROW);
			check("row-selection", view.TableSelectionCountForTest() == 3 && at(L"f"));
			key(VK_ESCAPE);
			check("clear-selection-read-only", view.TableSelectionCountForTest() == 0 && snapshot() == before && !DocChanged());
			check("tab-selection-anchor", select(2, 0));
			SendMessage(WM_COMMAND, ID_TABLE_SELECT_ROW);
			MSG tab = {};
			tab.hwnd = ::GetFocus();
			tab.message = WM_KEYDOWN;
			tab.wParam = VK_TAB;
			check("tab-clears-logical-selection", view.TableSelectionCountForTest() == 3 &&
				view.PreTranslateMessage(&tab) && at(L"f") && view.TableSelectionCountForTest() == 0 &&
				snapshot() == before && !DocChanged());
			check("column-anchor", select(2, 2));
			SendMessage(WM_COMMAND, ID_TABLE_SELECT_COLUMN);
			check("column-selection", view.TableSelectionCountForTest() == 4 && at(L"g") && snapshot() == before);
			check("column-selection-capture", ScriptDialogProbe::CaptureFollowup(m_hWnd, L"table-column.png"));
			const auto selectColumn = [&] {
				if (!select(2, 0)) return false;
				SendMessage(WM_COMMAND, ID_TABLE_SELECT_COLUMN);
				return view.TableSelectionCountForTest() == 3 && at(L"e");
			};
			check("clipboard-style-column", selectColumn());
			bool blockedEditing = true;
			const DWORD clipboardBefore = ::GetClipboardSequenceNumber();
			for (UINT command : {ID_EDIT_COPY, ID_EDIT_CUT, ID_EDIT_PASTE, ID_EDIT_PASTE_TEXT,
				ID_EDIT_PASTE2, ID_EDIT_BOLD, ID_EDIT_CODE, ID_STYLE_SUBTITLE}) {
				BOOL handled = FALSE;
				view.OnTableSelectionCommand(WM_COMMAND, command, 0, handled);
				SendMessage(WM_COMMAND, command);
				blockedEditing = blockedEditing && handled && view.TableSelectionCountForTest() == 3 && snapshot() == before;
			}
			check("clipboard-and-styles-blocked", blockedEditing && ::GetClipboardSequenceNumber() == clipboardBefore && !DocChanged());
			CheckError(doc->parentWindow->execScript(
				L"if(document.getElementById('e').fireEvent('onpaste',document.createEventObject())) throw new Error('paste passed');",
				L"JScript"));
			check("native-paste-cancelled", view.TableSelectionCountForTest() == 3 && snapshot() == before);
			key(VK_DELETE);
			check("delete-cancelled", view.TableSelectionCountForTest() == 0 && snapshot() == before && !DocChanged());
			check("backspace-column", selectColumn());
			key(VK_BACK);
			check("backspace-cancelled", view.TableSelectionCountForTest() == 0 && snapshot() == before && !DocChanged());
			check("heading-column-anchor", select(2, 2));
			SendMessage(WM_COMMAND, ID_TABLE_SELECT_COLUMN);
			SendMessage(WM_COMMAND, ID_TABLE_MAKE_HEADER_CELLS);
			const auto isHeader = [&](LPCWSTR id) { return CString(static_cast<LPCWSTR>(html->getElementById(id)->tagName)) == L"TH"; };
			check("make-column-headers-only", isHeader(L"c") && isHeader(L"d") && isHeader(L"g") && isHeader(L"j") &&
				!isHeader(L"e") && !isHeader(L"f") && !isHeader(L"i"));
			const auto headers = snapshot();
			check("select-before-history", selectColumn());
			BOOL handled = FALSE;
			view.OnUndo(0, 0, view, handled);
			check("header-undo", view.TableSelectionCountForTest() == 0 && snapshot() == before && !DocChanged());
			check("select-before-redo", selectColumn());
			SendMessage(WM_COMMAND, ID_EDIT_REDO);
			check("header-redo", view.TableSelectionCountForTest() == 0 && snapshot() == headers);
			check("normal-column-anchor", select(2, 2));
			SendMessage(WM_COMMAND, ID_TABLE_SELECT_COLUMN);
			SendMessage(WM_COMMAND, ID_TABLE_MAKE_NORMAL_CELLS);
			check("make-column-normal-only", !isHeader(L"c") && !isHeader(L"d") && !isHeader(L"g") && !isHeader(L"j") &&
				isHeader(L"a") && isHeader(L"b"));
			view.OnUndo(0, 0, view, handled);
			view.OnUndo(0, 0, view, handled);
			check("restored-before-structure-edit", snapshot() == before && !DocChanged());
			check("context-command-column", selectColumn());
			SendMessage(WM_COMMAND, ID_TABLE_INSERT_ROW_BELOW);
			check("context-command-clears-highlight", view.TableSelectionCountForTest() == 0 && snapshot() != before);
			view.OnUndo(0, 0, view, handled);
			check("context-command-undo", snapshot() == before && !DocChanged());
			check("table-anchor", select(2, 1));
			SendMessage(WM_COMMAND, ID_TABLE_SELECT_TABLE);
			check("table-selection", view.TableSelectionCountForTest() == 10 && snapshot() == before && !DocChanged());
			const auto blockedIn = [&](EditorView mode, bool canAttach) {
				ShowView(mode);
				if (m_editor_view_state.Current() != mode) return false;
				bool blocked = true;
				for (UINT command : {ID_EDIT_ADD_BODY, ID_EDIT_ADD_TITLE, ID_EDIT_ADD_EPIGRAPH, ID_EDIT_INS_POEM,
					ID_EDIT_INS_CITE, ID_INSERT_TABLE, ID_TABLE_SELECT_COLUMN}) {
					BOOL menu = FALSE, shortcut = FALSE;
					OnPreCommand(WM_COMMAND, MAKEWPARAM(command, 0), 0, menu);
					OnPreCommand(WM_COMMAND, MAKEWPARAM(command, 1), 0, shortcut);
					blocked = blocked && menu && shortcut;
				}
				BOOL attach = FALSE;
				OnPreCommand(WM_COMMAND, MAKEWPARAM(ID_EDIT_ADDBINARY, 1), 0, attach);
				return blocked && (attach == FALSE) == canAttach &&
					((UIGetState(ID_EDIT_ADDBINARY) & UPDUI_DISABLED) == 0) == canAttach;
			};
			check("description-structural-commands-blocked", blockedIn(DESC, true));
			check("switch-clears-table-selection", view.TableSelectionCountForTest() == 0);
			check("source-structural-commands-blocked", blockedIn(SOURCE, false));
			ShowView(BODY);
			check("external-dom-change-column", selectColumn());
			{
				FbeDom::MarkupUndoUnitScope mutation(view.m_mk_srv, L"remove cell during table selection");
				CheckError(doc->parentWindow->execScript(L"document.getElementById('e').removeNode(true);", L"JScript"));
				mutation.Close();
			}
			view.OnIdle();
			check("selected-cell-removed", !html->getElementById(L"e"));
			check("dom-removal-clears-selection", view.TableSelectionCountForTest() == 0);
			view.OnUndo(0, 0, view, handled);
			check("before-close", snapshot() == before && !DocChanged() && selectColumn());
			if (!DocChanged()) {
				const HWND closingView = view.m_hWnd;
				SendMessage(WM_COMMAND, ID_FILE_CLOSE);
				check("close-selected-table", !m_document_session.HasDocument() && !::IsWindow(closingView));
			}
		} catch (_com_error& error) { report.AppendFormat("hresult=%08lx\n", error.Error()); passed = false; }
		report.AppendFormat("result=%s\n", passed ? "pass" : "fail");
		DWORD written = 0;
		output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
		output.Close();
		::PostQuitMessage(passed ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"delete-table-context-target"))
	{
		bool passed = true; CStringA report;
		try {
			MSHTML::IHTMLDocument2Ptr doc(m_doc->m_body.Document());
			MSHTML::IHTMLWindow2Ptr window(doc->parentWindow);
			auto script = [&](LPCWSTR text) { return SUCCEEDED(window->execScript(_bstr_t(text), _bstr_t(L"JScript"))); };
			auto element = [&](LPCWSTR id) { return MSHTML::IHTMLElementPtr(MSHTML::IHTMLDocument3Ptr(doc)->getElementById(id)); };
			auto focusEditor = [&]() {
				m_doc->m_body.SetFocus();
				const HWND focus = ::GetFocus(), view = m_view.GetActiveWnd();
				return focus && view && (focus == view || ::IsChild(view, focus));
			};
			const CString originalA(static_cast<LPCWSTR>(element(L"table-a")->outerHTML));
			const CString originalB(static_cast<LPCWSTR>(element(L"table-b")->outerHTML));
			passed = focusEditor() && passed;
			passed = script(L"var e=document.createEventObject();e.button=1;document.getElementById('a0').fireEvent('onmousedown',e);document.getElementById('a1').fireEvent('onmousemove',e);document.getElementById('a1').fireEvent('onmouseup',e);") && passed;
			const size_t selectedCells = m_doc->m_body.TableSelectionCountForTest();
			passed = selectedCells == 2 && passed; report.AppendFormat("selected-cells=%u\n", static_cast<unsigned>(selectedCells));
			struct MenuDriver { static void CALLBACK Cancel(HWND frame, UINT, UINT_PTR id, DWORD) { ::KillTimer(frame, id); ::EndMenu(); }
			static void CALLBACK Select(HWND frame, UINT, UINT_PTR id, DWORD) {
				::KillTimer(frame, id); ::SendMessage(frame, WM_COMMAND, MAKEWPARAM(ID_TABLE_DELETE_TABLE, 0), 0); ::EndMenu();
			} };
			const UINT_PTR cancelTimer = ::SetTimer(m_hWnd, 0, 100, &MenuDriver::Cancel);
			if (cancelTimer) passed = script(L"document.getElementById('b0').fireEvent('oncontextmenu');") && passed;
			if (cancelTimer) ::KillTimer(m_hWnd, cancelTimer);
			const bool focusAfterCancel = focusEditor();
			passed = focusAfterCancel && passed; report.AppendFormat("focus-after-cancel=%d\n", focusAfterCancel);
			::SendMessage(m_hWnd, WM_COMMAND, MAKEWPARAM(ID_TABLE_DELETE_TABLE, 0), 0);
			const bool cancelSafe = cancelTimer && !element(L"table-a") && element(L"table-b");
			BOOL handled = FALSE; m_doc->m_body.OnUndo(0, 0, m_doc->m_body, handled);
			passed = focusEditor() && passed;
			passed = script(L"var e=document.createEventObject();e.button=1;document.getElementById('a0').fireEvent('onmousedown',e);document.getElementById('a1').fireEvent('onmousemove',e);document.getElementById('a1').fireEvent('onmouseup',e);") && passed;
			passed = m_doc->m_body.TableSelectionCountForTest() == 2 && passed;
			const UINT_PTR timer = ::SetTimer(m_hWnd, 0, 100, &MenuDriver::Select);
			passed = timer != 0 && passed;
			if (timer) passed = script(L"document.getElementById('b0').fireEvent('oncontextmenu');") && passed;
			if (timer) ::KillTimer(m_hWnd, timer);
			const bool deletedB = element(L"table-a") && !element(L"table-b") && originalA == CString(static_cast<LPCWSTR>(element(L"table-a")->outerHTML));
			m_doc->m_body.OnUndo(0, 0, m_doc->m_body, handled);
			const bool undo = element(L"table-a") && element(L"table-b") && originalA == CString(static_cast<LPCWSTR>(element(L"table-a")->outerHTML)) && originalB == CString(static_cast<LPCWSTR>(element(L"table-b")->outerHTML));
			m_doc->m_body.OnRedo(0, 0, m_doc->m_body, handled);
			const bool redo = element(L"table-a") && !element(L"table-b");
			passed = script(L"var e=document.createEventObject();e.button=1;document.getElementById('outside').fireEvent('onmousedown',e);var r=document.body.createTextRange();r.moveToElementText(document.getElementById('outside'));r.collapse(true);r.select();") && passed;
			const UINT_PTR outsideTimer = ::SetTimer(m_hWnd, 0, 100, &MenuDriver::Cancel);
			const bool outsideContext = outsideTimer && script(L"document.getElementById('outside').fireEvent('oncontextmenu');");
			if (outsideTimer) ::KillTimer(m_hWnd, outsideTimer);
			::SendMessage(m_hWnd, WM_COMMAND, MAKEWPARAM(ID_TABLE_DELETE_TABLE, 0), 0);
			const bool outsideSafe = element(L"table-a") && !element(L"table-b");
			passed = script(L"var e=document.createEventObject();e.button=1;document.getElementById('a0').fireEvent('onmousedown',e);document.getElementById('a1').fireEvent('onmousemove',e);document.getElementById('a1').fireEvent('onmouseup',e);") && passed;
			const bool sameSelection = m_doc->m_body.TableSelectionCountForTest() == 2;
			const UINT_PTR sameTimer = ::SetTimer(m_hWnd, 0, 100, &MenuDriver::Select);
			if (sameTimer) passed = script(L"document.getElementById('a1').fireEvent('oncontextmenu');") && passed;
			if (sameTimer) ::KillTimer(m_hWnd, sameTimer);
			const bool sameTable = sameTimer && sameSelection && !element(L"table-a") && !element(L"table-b");
			m_doc->m_body.OnUndo(0, 0, m_doc->m_body, handled);
			auto selectA = [&]() { return script(L"var e=document.createEventObject();e.button=1;document.getElementById('a0').fireEvent('onmousedown',e);var r=document.body.createTextRange();r.moveToElementText(document.getElementById('a0'));r.collapse(true);r.select();"); };
			passed = selectA() && passed; ::SendMessage(m_hWnd, WM_COMMAND, MAKEWPARAM(ID_TABLE_DELETE_TABLE, 0), 0);
			const bool mainMenu = !element(L"table-a") && !element(L"table-b");
			m_doc->m_body.OnUndo(0, 0, m_doc->m_body, handled);
			passed = selectA() && passed; ::SendMessage(m_hWnd, WM_COMMAND, MAKEWPARAM(ID_TABLE_DELETE_TABLE, 0), reinterpret_cast<LPARAM>(m_CmdToolbar.m_hWnd));
			const bool toolbar = !element(L"table-a") && !element(L"table-b");
			passed = passed && cancelSafe && deletedB && undo && redo && outsideContext && outsideSafe && sameTable && mainMenu && toolbar;
			report.AppendFormat("outside-context=%d\n", outsideContext);
			report.AppendFormat("cancel-safe=%d\ndeleted-b=%d\nundo=%d\nredo=%d\noutside-safe=%d\nsame-table=%d\nmain-menu=%d\ntoolbar-route=%d\n", cancelSafe, deletedB, undo, redo, outsideSafe, sameTable, mainMenu, toolbar);
		} catch (_com_error& error) { report.AppendFormat("hresult=%08lx\n", error.Error()); passed = false; }
		report.AppendFormat("result=%s\n", passed ? "pass" : "fail"); DWORD written = 0;
		output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Close(); ::PostQuitMessage(passed ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"delete-table-tree-selection"))
	{
		bool passed = true;
		CStringA report;
		try {
			_Settings.SetViewDocumentTree(true);
			m_document_tree.ShowWindow(SW_SHOW);
			UpdateLayout();
			MSHTML::IHTMLDocument2Ptr document(m_doc->m_body.Document());
			m_document_tree.GetDocumentStructure(document);
			auto& tree = m_document_tree.m_tree.m_tree;
			auto settle = [&]() {
				MSG message = {};
				for (int i = 0; i < 1000 && ::PeekMessage(&message, NULL, 0, 0, PM_REMOVE); ++i) { ::TranslateMessage(&message); ::DispatchMessage(&message); }
				OnIdle();
			};
			auto check = [&](const char* phase) {
				settle();
				MSHTML::IHTMLTxtRangePtr range(document->selection->createRange());
				MSHTML::IHTMLElementPtr position(range ? range->parentElement() : MSHTML::IHTMLElementPtr());
				MSHTML::IHTMLElementPtr section(position);
				while (section && !(CString(static_cast<LPCWSTR>(section->className)).CompareNoCase(L"section") == 0)) section = section->parentElement;
				const HTREEITEM current = tree.CurrentStructureItem();
				MSHTML::IHTMLElementPtr marked(current ? reinterpret_cast<MSHTML::IHTMLElement*>(tree.GetItemData(current)) : NULL);
				const bool matching = section && marked && CComPtr<MSHTML::IHTMLElement>(section).IsEqualObject(marked) && tree.StructureHighlight(current) != 0;
				report.AppendFormat("%s=%d;caret=%S;tree=%S\n", phase, matching,
					section ? static_cast<LPCWSTR>(section->id) : L"<none>", marked ? static_cast<LPCWSTR>(marked->id) : L"<none>");
				passed = passed && matching;
			};
			MSHTML::IHTMLElementPtr cell(MSHTML::IHTMLDocument3Ptr(document)->getElementById(L"target-cell"));
			if (!cell) passed = false;
			else {
				m_doc->m_body.SetFocus();
				MSHTML::IHTMLTxtRangePtr range(MSHTML::IHTMLBodyElementPtr(document->body)->createTextRange());
				range->moveToElementText(cell); range->collapse(VARIANT_TRUE); range->select();
				m_doc->m_body.OnSelChange(NULL); OnIdle(); check("before");
				::SendMessage(m_hWnd, WM_COMMAND, MAKEWPARAM(ID_TABLE_DELETE_TABLE, 0), 0); check("deleted");
				BOOL handled = FALSE; m_doc->m_body.OnUndo(0, 0, m_doc->m_body, handled); check("undo");
				m_doc->m_body.OnRedo(0, 0, m_doc->m_body, handled); check("redo");
			}
		} catch (_com_error& error) { report.AppendFormat("hresult=%08lx\n", error.Error()); passed = false; }
		report.AppendFormat("result=%s\n", passed ? "pass" : "fail");
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Close();
		::PostQuitMessage(passed ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"delete-table-toolbar-write") || IsFbeTestScenario(L"delete-table-toolbar-read") ||
		IsFbeTestScenario(L"delete-table-toolbar-remove") || IsFbeTestScenario(L"delete-table-toolbar-removed"))
	{
		const bool write = IsFbeTestScenario(L"delete-table-toolbar-write");
		const bool remove = IsFbeTestScenario(L"delete-table-toolbar-remove");
		const bool removed = IsFbeTestScenario(L"delete-table-toolbar-removed");
		TBBUTTON button = {};
		const int catalogIndex = m_aButtons.FindKey(m_CmdToolbar);
		bool found = false;
		if (catalogIndex >= 0)
		{
			TBBUTTONS catalog = m_aButtons.GetValueAt(catalogIndex);
			for (int i = 0; i < catalog.GetSize(); ++i)
				if (catalog[i].idCommand == ID_TABLE_DELETE_TABLE) { button = catalog[i]; found = true; break; }
		}
		const int before = m_CmdToolbar.CommandToIndex(ID_TABLE_DELETE_TABLE);
		bool passed = found;
		if (write) passed = passed && before < 0 && m_CmdToolbar.InsertButton(1, &button) != FALSE;
		else if (remove) passed = passed && before == 1 && m_CmdToolbar.DeleteButton(before) != FALSE;
		else passed = passed && (removed ? before < 0 : before == 1);
		const int after = m_CmdToolbar.CommandToIndex(ID_TABLE_DELETE_TABLE);
		passed = passed && ((write || (!remove && !removed)) ? after == 1 : after < 0);
		CStringA report; report.Format("catalog=%d\nbefore=%d\nafter=%d\nresult=%s\n", found, before, after, passed ? "pass" : "fail");
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Close();
		if (!passed) { ::PostQuitMessage(1); return 0; }
		PostMessage(WM_CLOSE); return 0;
	}
	if (IsFbeTestScenario(L"epub-save-reopen-runtime"))
	{
		wchar_t path[32768] = {};
		const DWORD length = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_EPUB_SAVE_PATH", path, _countof(path));
		const bool saved = length && length < _countof(path) && m_doc->Save(path);
		if (saved) { m_doc->MarkSavePoint(); m_source.SendMessage(SCI_SETSAVEPOINT); }
		const bool reopened = saved && LoadFile(path) == OK && m_doc->m_body.Document() != NULL;
		CStringA report; report.Format("saved=%d\nreopened=%d\n", saved, reopened);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(reopened ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"scripting-stage1"))
	{
		wchar_t root[32768] = {}; ::GetEnvironmentVariableW(L"FBE_NEXT_SCRIPT_API_ROOT", root, _countof(root));
		_Settings.SetScriptsFolder(root);
		const UINT discoveryBefore = m_scripts.DiscoveryCount();
		const bool modifiedBefore = DocChanged();
		const auto viewBefore = m_editor_view_state.Current();
		bool passed = false;
		CStringA details;
		try {
			FbeScriptDiagnostics::ScopedDialogSuppression suppressDialogs;
			m_doc->RunScript(CString(root) + L"\\outer.js");
			CComVariant result;
			const HRESULT hr = m_doc->InvokeFunc(L"apiStage1Results", NULL, 0, result, true);
			passed = SUCCEEDED(hr) && result.vt == VT_BSTR && wcscmp(result.bstrVal, L"PASS") == 0;
			if (result.vt == VT_BSTR) details = CW2A(result.bstrVal, CP_UTF8);
            if (!passed) { CStringA error; error.Format("; settings_error=0x%08lX; settings_operation=%s; last_error=%lu", static_cast<unsigned long>(FbeScripts::SettingsStore::LastFailure()), static_cast<LPCSTR>(CW2A(FbeScripts::SettingsStore::LastFailureOperation(), CP_UTF8)), ::GetLastError()); details += error; }
			if (passed) {
				std::vector<FbeScripts::SettingsStore::Entry> entries;
				if (!FbeScripts::SettingsStore::Load(entries)) CheckError(E_FAIL);
				CHandle locked(::CreateFileW(FbeScripts::SettingsStore::FilePath(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL));
				CHandle attempted(::CreateEventW(NULL, TRUE, FALSE, NULL));
				if (locked == INVALID_HANDLE_VALUE || !attempted) CheckError(E_FAIL);
				unsigned denied = 0;
				std::thread release([&]() { ::WaitForSingleObject(attempted, 1000); ::Sleep(250); locked.Close(); });
				try {
					passed = FbeScripts::SettingsStore::SaveWithRename(entries, [&](LPCWSTR source, LPCWSTR destination, DWORD flags) -> BOOL {
						const BOOL moved = ::MoveFileExW(source, destination, flags);
						if (!moved) { const DWORD error = ::GetLastError(); ++denied; ::SetEvent(attempted); ::SetLastError(error); }
						return moved;
					});
				} catch (...) { ::SetEvent(attempted); release.join(); throw; }
				::SetEvent(attempted); release.join();
				passed = passed && denied > 0;
				if (!passed) details = "transient settings commit";
			}
			if (passed) {
				const CString path = FbeScripts::SettingsStore::FilePath();
				std::vector<BYTE> saved;
				{
					CHandle file(::CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL));
					LARGE_INTEGER size = {}; DWORD read = 0;
					passed = file != INVALID_HANDLE_VALUE && ::GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart <= 1024 * 1024;
					if (passed) { saved.resize(static_cast<size_t>(size.QuadPart)); passed = ::ReadFile(file, saved.data(), static_cast<DWORD>(saved.size()), &read, NULL) && read == saved.size(); }
				}
				auto write = [&](const void* bytes, DWORD size) {
					CHandle file(::CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL)); DWORD written = 0;
					return file != INVALID_HANDLE_VALUE && ::WriteFile(file, bytes, size, &written, NULL) && written == size;
				};
				auto check = [&](int mode) {
					FbeScripts::ScriptExecutionScope context(CString(root) + L"\\outer.js");
					FbeScripts::ExecutionContexts().back().uid = m_scripts.FindScriptUid(CString(root) + L"\\outer.js", root);
					CComVariant parameter(mode), answer;
					return SUCCEEDED(m_doc->InvokeFunc(L"apiStage1StorageCheck", &parameter, 1, answer, true)) && answer.vt == VT_BOOL && answer.boolVal == VARIANT_TRUE;
				};
				if (passed) {
					const wchar_t broken[] = L"\xfeff<broken>";
					const bool corrupt = write(broken, sizeof(broken) - sizeof(wchar_t)) && check(0);
					const bool restored = write(saved.data(), static_cast<DWORD>(saved.size()));
					const DWORD attributes = ::GetFileAttributesW(path);
					const bool denied = restored && ::SetFileAttributesW(path, attributes | FILE_ATTRIBUTE_READONLY) && check(1);
					::SetFileAttributesW(path, attributes);
					passed = corrupt && restored && denied && check(2);
					if (!passed) details = "corrupt/read-only/recovered settings";
				}
			}
			if (passed) {
				const CString renamed = CString(root) + L"\\renamed.js";
				CHandle finished(::CreateEventW(NULL, TRUE, FALSE, NULL));
				const DWORD uiThread = ::GetCurrentThreadId();
				std::thread closeError([&]() {
					for (int retry = 0; retry < 1000 && ::WaitForSingleObject(finished, 10) == WAIT_TIMEOUT; ++retry)
						::EnumThreadWindows(uiThread, [](HWND window, LPARAM) -> BOOL {
							wchar_t name[64] = {}; ::GetClassNameW(window, name, _countof(name));
							if (::IsWindowVisible(window) &&
								(wcscmp(name, L"#32770") == 0 || wcscmp(name, L"FBEThemedMessageDialog") == 0))
								::PostMessageW(window, WM_CLOSE, 0, 0);
							return TRUE;
						}, reinterpret_cast<LPARAM>(m_hWnd));
				});
				m_doc->RunScript(CString(root) + L"\\error.js");
				::SetEvent(finished); closeError.join();
				passed = FbeScripts::ExecutionContexts().empty();
				passed = passed && ::MoveFileW(CString(root) + L"\\outer.js", renamed) != FALSE;
				if (passed) {
					ScriptDescriptor descriptor = {}; descriptor.path = renamed;
					descriptor.name = L"renamed"; descriptor.uid = L"11111111-1111-4111-8111-111111111111";
					m_scripts.Menu().Clear(); m_scripts.Menu().Add(descriptor, FbeScripts::VisualResource());
					m_scripts.SetLastScript(descriptor); BOOL handled = FALSE;
					OnLastScript(0, 0, NULL, handled);
					result.Clear();
					passed = SUCCEEDED(m_doc->InvokeFunc(L"apiStage1Results", NULL, 0, result, true)) &&
						result.vt == VT_BSTR && wcscmp(result.bstrVal, L"PASS") == 0;
					if (result.vt == VT_BSTR) details = CW2A(result.bstrVal, CP_UTF8);
				}
			}
			passed = passed && FbeScripts::ExecutionContexts().empty() &&
				DocChanged() == modifiedBefore && m_editor_view_state.Current() == viewBefore && m_scripts.DiscoveryCount() == discoveryBefore;
		} catch (...) { details = "native exception"; }
		CStringA report; report.Format("result=%s\r\ndetails=%s\r\n", passed ? "PASS" : "FAIL", details.GetString());
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Close();
		::PostQuitMessage(passed ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"description-settings-caret"))
	{
		bool passed = false;
		try {
			ShowView(DESC);
			MSHTML::IHTMLDocument2Ptr document(m_doc->m_body.Document());
			CheckError(document->parentWindow->execScript(L"document.getElementById('tiTitle').focus();", L"JScript"));
			_Settings.SetNBSPChar(_Settings.GetNBSPChar() == L"\u25A1" ? L"\u25AB" : L"\u25A1");
			_Settings.SetDescriptionLayout(L"modern");
			ApplyConfChanges(true, false);
			passed = m_editor_view_state.Current() == DESC;
		} catch (const _com_error&) { passed = false; }
		const CStringA report(passed ? "description-settings-caret=pass\r\n" : "description-settings-caret=fail\r\n");
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Close();
		::PostQuitMessage(passed ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"prerelease-serialization"))
	{
		wchar_t marker[8] = {};
		::GetEnvironmentVariableW(L"FBE_NEXT_TEST_NBSP", marker, _countof(marker));
		const bool markerLoaded = marker[0] != 0 && _Settings.GetNBSPChar() == marker;
		bool passed = false;
		CStringA details;
		try {
			MSHTML::IHTMLDocument2Ptr document(m_doc->m_body.Document());
			CheckError(document->parentWindow->execScript(L"var inlineProbe=document.getElementById('unknown-inline-probe');inlineProbe.innerHTML='';for(var n=0;n<64;n++){var span=document.createElement('SPAN');span.className='unknown_element';span.setAttribute('source_class','strong');span.innerText='Unknown inline '+n;inlineProbe.appendChild(span);}", L"JScript"));
			const CString before(static_cast<const wchar_t*>(document->body->innerHTML));
			const bool dirty = m_doc->DocChanged();
			CString snapshotError;
			MSXML2::IXMLDOMDocument2Ptr snapshot(m_doc->CreateDOMForAnalysis(&snapshotError));
			if(snapshot) snapshot->save(_variant_t(AU::_ARGS.source_memory_benchmark_path + L".snapshot.fb2"));
			std::vector<unsigned char> bytes;
			const CString saved = AU::_ARGS.source_memory_benchmark_path + L".fb2";
			const CString recovery = AU::_ARGS.source_memory_benchmark_path + L".recovery.fb2";
			const bool serialized = snapshot && m_doc->SerializeToMemory(bytes, FictionBookFileType::Fb2);
			const bool recoverySaved = serialized && m_doc->SaveRecoveryCopy(recovery);
			const bool unchanged = before == CString(static_cast<const wchar_t*>(document->body->innerHTML)) && dirty == m_doc->DocChanged();
			const bool savedOk = recoverySaved && m_doc->Save(saved);
			auto checkXml = [&](MSXML2::IXMLDOMDocument2Ptr xml) {
				if (!xml) return false;
				xml->setProperty(L"SelectionNamespaces", L"xmlns:fb='http://www.gribuser.ru/xml/fictionbook/2.0'");
				const CString text(static_cast<const wchar_t*>(xml->xml));
				return xml->selectNodes(L"//fb:table")->length == 3 &&
					xml->selectNodes(L"//fb:p[@id='unknown-inline-probe' or @fb:id='unknown-inline-probe']/fb:strong")->length == 64 &&
					text.Find(L"A\u00A0B") >= 0 && text.Find(marker) < 0;
			};
			MSXML2::IXMLDOMDocument2Ptr reopened(U::CreateDocument(false)), recovered(U::CreateDocument(false)), memory(U::CreateDocument(false));
			CStringW memoryText;
			if (!bytes.empty()) {
				const int length = ::MultiByteToWideChar(CP_UTF8, 0, reinterpret_cast<const char*>(bytes.data()), static_cast<int>(bytes.size()), NULL, 0);
				::MultiByteToWideChar(CP_UTF8, 0, reinterpret_cast<const char*>(bytes.data()), static_cast<int>(bytes.size()), memoryText.GetBuffer(length), length); memoryText.ReleaseBuffer(length);
			}
			passed = markerLoaded && savedOk && unchanged && checkXml(snapshot) && reopened->load(_variant_t(saved)) && recovered->load(_variant_t(recovery)) && memory->loadXML(_bstr_t(memoryText)) && checkXml(reopened) && checkXml(recovered) && checkXml(memory);
			CheckError(document->parentWindow->execScript(L"var invalidSpan=document.createElement('SPAN');invalidSpan.className='unknown_element';invalidSpan.setAttribute('source_class','');invalidSpan.innerText='Invalid inline';document.getElementById('unknown-inline-probe').appendChild(invalidSpan);", L"JScript"));
			const CString invalidBefore(static_cast<const wchar_t*>(document->body->innerHTML));
			const bool invalidDirty = m_doc->DocChanged();
			CString invalidError;
			const bool invalidRejected = !m_doc->CreateDOMForAnalysis(&invalidError) && !invalidError.IsEmpty() &&
				invalidBefore == CString(static_cast<const wchar_t*>(document->body->innerHTML)) && invalidDirty == m_doc->DocChanged();
			passed = passed && invalidRejected;
			details.Format("marker_loaded=%d\nserialized=%d\nrecovery=%d\nunchanged=%d\nsaved=%d\nsnapshot=%d\ninvalid_inline_rejected=%d\n", markerLoaded, serialized, recoverySaved, unchanged, savedOk, checkXml(snapshot), invalidRejected);
			if(!snapshotError.IsEmpty()) details += CStringA(snapshotError) + "\n";
		} catch (const _com_error& error) {
			passed = false;
			details.AppendFormat("hresult=0x%08lX\n", static_cast<unsigned long>(error.Error()));
		}
		const CStringA report(details + (passed ? "result=pass\n" : "result=fail\n"));
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Close();
		::PostQuitMessage(passed ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"shell-import-drop-runtime"))
	{
		const auto readOption = [](LPCWSTR name) {
			CString result;
			const DWORD size = ::GetEnvironmentVariableW(name, nullptr, 0);
			if (size) result.ReleaseBuffer(::GetEnvironmentVariableW(name, result.GetBuffer(size), size));
			return result;
		};
		struct ShellDropProbe {
			CMainFrame* frame = nullptr;
			FB::Doc* document = nullptr;
			CString path;
			CString expected;
			std::string sourceBefore;
			std::vector<CString> rows;
			ULONGLONG deadline = 0;
			bool options = false;
			bool expectOptions = false;
			bool batch = false;
			bool batchMatches = false;
			bool keepEdits = false;
			bool discardPrompt = false;
			HWND closingDialog = nullptr;
		};
		static ShellDropProbe state;
		state = {};
		state.frame = this;
		state.document = m_doc;
		state.path = AU::_ARGS.source_memory_benchmark_path;
		state.expected = readOption(L"FBE_NEXT_TEST_SHELL_DROP_IMPORTED");
		state.keepEdits = readOption(L"FBE_NEXT_TEST_SHELL_DROP_KEEP") == L"1";
		state.expectOptions = readOption(L"FBE_NEXT_TEST_SHELL_DROP_EPUB") == L"1";
		const CString rows = readOption(L"FBE_NEXT_TEST_SHELL_DROP_ROWS");
		int position = 0;
		for (CString row = rows.Tokenize(L"|", position); !row.IsEmpty(); row = rows.Tokenize(L"|", position))
			state.rows.push_back(row);
		std::sort(state.rows.begin(), state.rows.end());
		const CString view = readOption(L"FBE_NEXT_TEST_SHELL_DROP_VIEW");
		::ShowWindow(m_hWnd, SW_RESTORE);
		::SetWindowPos(m_hWnd, HWND_TOP, 50, 50, 1060, 770, SWP_NOACTIVATE | SWP_SHOWWINDOW);
		if (state.keepEdits) {
			ShowView(SOURCE);
			constexpr char edit[] = "\n<!-- Unsaved shell drop test -->";
			m_source.SendMessage(SCI_APPENDTEXT, sizeof(edit) - 1, reinterpret_cast<LPARAM>(edit));
			state.sourceBefore = FbeScripts::SourceBytes(m_source);
		}
		ShowView(view == L"source" ? SOURCE : view == L"description" ? DESC : BODY);
		state.deadline = ::GetTickCount64() + 14000;
		output.Close();
		const UINT_PTR timer = ::SetTimer(nullptr, 0, 40, [](HWND, UINT, UINT_PTR token, DWORD) {
			::EnumThreadWindows(::GetCurrentThreadId(), [](HWND window, LPARAM) -> BOOL {
				if (::GetWindow(window, GW_OWNER) != state.frame->m_hWnd || !::IsWindowVisible(window)) return TRUE;
				CListViewCtrl books(::GetDlgItem(window, IDC_CONVERT_BOOKS));
				if (books.IsWindow() && !state.batch) {
					std::vector<CString> found;
					for (int index = 0; index < books.GetItemCount(); ++index) {
						CString path;
						books.GetItemText(index, 3, path);
						found.push_back(path);
					}
					std::sort(found.begin(), found.end());
					state.batch = true;
					state.batchMatches = found == state.rows;
					state.closingDialog = window;
					::PostMessageW(window, WM_COMMAND, IDCANCEL, 0);
				} else if (!state.options && ::GetDlgItem(window, IDCANCEL)) {
					const HWND tabs = PluginOptionsProbe::Tab(window);
					if (tabs && TabCtrl_GetItemCount(tabs) == 5) {
						state.options = true;
						::PostMessageW(window, WM_COMMAND, IDOK, 0);
					}
				}
				if (state.keepEdits && !state.discardPrompt && ::GetDlgItem(window, IDYES) &&
					::GetDlgItem(window, IDNO) && ::GetDlgItem(window, IDCANCEL)) {
					state.discardPrompt = true;
					state.closingDialog = window;
					::PostMessageW(window, WM_COMMAND, IDCANCEL, 0);
				}
				return TRUE;
			}, 0);
			auto& frame = *state.frame;
			const bool replaced = frame.m_doc != state.document && frame.m_doc->m_filename.CompareNoCase(state.expected) == 0;
			const bool unchanged = frame.m_doc == state.document;
			const bool edits = !state.keepEdits || (unchanged && frame.DocChanged() && frame.IsSourceActive() &&
				FbeScripts::SourceBytes(frame.m_source) == state.sourceBefore);
			const bool finished = !::IsWindow(state.closingDialog) &&
				(!state.rows.empty() ? state.batch : state.keepEdits ? state.discardPrompt : replaced);
			if (!finished && ::GetTickCount64() < state.deadline) return;
			::KillTimer(nullptr, token);
			const bool pass = finished && state.options == state.expectOptions && edits &&
				(!state.rows.empty() ? state.batchMatches && unchanged :
					state.keepEdits ? unchanged : replaced);
			CStringA report;
			report.Format("result=%s\noptions=%d\nbatch=%d\nrows=%d\nreplacement=%d\ndiscard=%d\nedits=%d\n",
				pass ? "PASS" : "FAIL", state.options, state.batch, state.batchMatches, replaced, state.discardPrompt, edits);
			WritePortableStateTestText(state.path, report);
			::PostQuitMessage(pass ? 0 : 1);
		});
		if (!timer) {
			WritePortableStateTestText(state.path, "result=FAIL\n");
			::PostQuitMessage(1);
		} else {
			WritePortableStateTestText(state.path + L".ready", "ready\n");
		}
		return 0;
	}
	if (IsFbeTestScenario(L"batch-conversion-runtime"))
	{
		std::wstring location(32768, L'\0');
		const auto length = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_CONVERSION_ROOT",
			location.data(), static_cast<DWORD>(location.size()));
		bool passed = false;
		if (length && length < location.size()) {
			location.resize(length);
			const std::filesystem::path root(location);
			const auto worker = U::GetProgDirFile(L"FBEConvertCLI.exe");
			const auto formats = FbeConversion::AvailableFormats(m_plugins.Manager().GetPlugins());
			const auto palette = ThemeManager::GetNamedPalette();
			PluginOptionsProbe::captures = location;
			const auto capture = [](HWND dialog) { return PluginOptionsProbe::Capture(dialog, L"batch-conversion"); };
			const auto previous = m_doc;
			const bool dirty = DocChanged();
			const auto answerEpubOptions = [](HWND owner, WORD answer, bool expectDiscard,
				const std::function<HRESULT()>& run) -> HRESULT {
				struct Dialogs {
					HWND owner;
					WORD answer;
					bool expectDiscard;
					bool optionsSeen = false;
					bool discardSeen = false;
				} dialogs{owner, answer, expectDiscard};
				static Dialogs* active = nullptr;
				active = &dialogs;
				const auto timer = ::SetTimer(nullptr, 0, 25, [](HWND, UINT, UINT_PTR, DWORD) {
					::EnumThreadWindows(::GetCurrentThreadId(), [](HWND window, LPARAM data) -> BOOL {
						auto& probe = *reinterpret_cast<Dialogs*>(data);
						if (::GetWindow(window, GW_OWNER) != probe.owner || !::GetDlgItem(window, IDCANCEL))
							return TRUE;
						const HWND tabs = PluginOptionsProbe::Tab(window);
						if (tabs && TabCtrl_GetItemCount(tabs) == 5 && !probe.optionsSeen) {
							probe.optionsSeen = true;
							::PostMessageW(window, WM_COMMAND, probe.answer, 0);
						} else if (probe.optionsSeen && probe.expectDiscard && !probe.discardSeen
							&& ::GetDlgItem(window, IDYES) && ::GetDlgItem(window, IDNO)) {
							probe.discardSeen = true;
							::PostMessageW(window, WM_COMMAND, IDCANCEL, 0);
						}
						return TRUE;
					}, reinterpret_cast<LPARAM>(active));
				});
				if (!timer) { active = nullptr; return E_FAIL; }
				const auto result = run();
				::KillTimer(nullptr, timer);
				active = nullptr;
				return dialogs.optionsSeen && dialogs.discardSeen == expectDiscard ? result : E_FAIL;
			};
			PluginOptionsProbe::prefix = L"export-light";
			const bool exported = ThemeManager::SetNamedPalette(INTERFACE_PALETTE_CATPPUCCIN_LATTE)
				&& FbeConversion::TestBatchConversion(m_hWnd, FbeConversion::Direction::Export, formats,
					root / L"fixture.fb2", root / L"exported", worker.GetString(),
					[this](const FbeConversion::Format& format) { return FindBatchFormatSettings(true, format.id); }, capture);
			PluginOptionsProbe::prefix = L"import-dark";
			const bool imported = ThemeManager::SetNamedPalette(INTERFACE_PALETTE_GRAPHITE)
				&& FbeConversion::TestBatchConversion(m_hWnd, FbeConversion::Direction::Import, formats,
					root / L"imports", root / L"imported", worker.GetString(),
					[this, &answerEpubOptions](const FbeConversion::Format& format) -> FbeConversion::ShowFormatSettings {
						auto show = FindBatchFormatSettings(false, format.id);
						if (format.id != L"epub" || !show) return show;
						return [show, &answerEpubOptions](HWND owner) {
							return answerEpubOptions(owner, IDCANCEL, false, [&] { return show(owner); });
						};
					}, capture);
			PluginOptionsProbe::captures.clear();
			ThemeManager::SetNamedPalette(palette);
			const bool menuIcons = m_MenuBar.m_arrCommand.Find(ID_FILE_BATCH_IMPORT) >= 0
				&& m_MenuBar.m_arrCommand.Find(ID_FILE_BATCH_EXPORT) >= 0;
			const bool batchPreservedDocument = m_doc == previous && DocChanged() == dirty;
			bool dropPreservedEdits = false, dropImported = false, mixedDropPreservedEdits = false;
			if (exported && imported && batchPreservedDocument) {
				const auto epub = (root / L"imports" / L"fixture.epub").wstring();
				const auto dropPaths = [&](const std::vector<std::wstring>& paths) -> HRESULT {
					size_t characters = 1;
					for (const auto& path : paths) characters += path.size() + 1;
					const auto bytes = characters * sizeof(wchar_t);
					HGLOBAL memory = ::GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DROPFILES) + bytes);
					auto* drop = memory ? static_cast<DROPFILES*>(::GlobalLock(memory)) : nullptr;
					if (!drop) {
						if (memory) ::GlobalFree(memory);
						return E_OUTOFMEMORY;
					}
					drop->pFiles = sizeof(DROPFILES);
					drop->fWide = TRUE;
					auto* files = reinterpret_cast<wchar_t*>(reinterpret_cast<BYTE*>(drop) + sizeof(DROPFILES));
					for (const auto& path : paths) {
						std::copy(path.begin(), path.end(), files);
						files += path.size() + 1;
					}
					::GlobalUnlock(memory);
					BOOL handled = FALSE;
					OnDropFiles(WM_DROPFILES, reinterpret_cast<WPARAM>(memory), 0, handled);
					return S_OK;
				};
				const auto dropEpub = [&]() { return dropPaths({epub}); };
				// Without the explicit drop path, the plug-in's test file picker cancels.
				::SetEnvironmentVariableW(L"FBE_NEXT_TEST_SCENARIO", L"import-epub");
				::SetEnvironmentVariableW(L"FBE_NEXT_TEST_IMPORT_EPUB_CANCEL", L"1");
				ShowView(SOURCE);
				constexpr char edit[] = "\n<!-- Unsaved EPUB drop test -->";
				m_source.SendMessage(SCI_APPENDTEXT, sizeof(edit) - 1, reinterpret_cast<LPARAM>(edit));
				const auto unsaved = FbeScripts::SourceBytes(m_source);
				dropPreservedEdits = DocChanged() && SUCCEEDED(answerEpubOptions(m_hWnd, IDOK, true, dropEpub))
					&& m_doc == previous && DocChanged() && FbeScripts::SourceBytes(m_source) == unsaved;
				const std::vector<std::wstring> mixed{(root / L"fixture.fb2").wstring(), epub,
					(root / L"imports" / L"вторая.fb3").wstring()};
				struct BatchDropProbe {
					HWND owner;
					const std::vector<std::wstring>& paths;
					bool matched = false;
				} probe{m_hWnd, mixed};
				static BatchDropProbe* activeDrop = nullptr;
				activeDrop = &probe;
				const auto timer = ::SetTimer(nullptr, 0, 25, [](HWND, UINT, UINT_PTR, DWORD) {
					::EnumThreadWindows(::GetCurrentThreadId(), [](HWND window, LPARAM data) -> BOOL {
						auto& state = *reinterpret_cast<BatchDropProbe*>(data);
						if (::GetWindow(window, GW_OWNER) != state.owner) return TRUE;
						CListViewCtrl books(::GetDlgItem(window, IDC_CONVERT_BOOKS));
						if (!books.IsWindow()) return TRUE;
						const wchar_t* expected[] = {L"", L"EPUB", L"FB3"};
						constexpr int expectedCount = _countof(expected);
						state.matched = books.GetItemCount() == expectedCount;
						for (int row = 0; state.matched && row < expectedCount; ++row) {
							CString format, path;
							books.GetItemText(row, 1, format);
							books.GetItemText(row, 3, path);
							state.matched = format == expected[row] && path == state.paths[row].c_str();
						}
						::PostMessageW(window, WM_COMMAND, IDCANCEL, 0);
						return FALSE;
					}, reinterpret_cast<LPARAM>(activeDrop));
				});
				if (timer) {
					mixedDropPreservedEdits = SUCCEEDED(dropPaths(mixed)) && probe.matched
						&& m_doc == previous && DocChanged() && FbeScripts::SourceBytes(m_source) == unsaved;
					::KillTimer(nullptr, timer);
				}
				activeDrop = nullptr;
				m_doc->MarkSavePoint();
				m_source.SendMessage(SCI_SETSAVEPOINT);
				const auto expectedFilename = root / L"imports" / L"fixture.fb2";
				dropImported = dropPreservedEdits && SUCCEEDED(answerEpubOptions(m_hWnd, IDOK, false, dropEpub))
					&& m_doc != previous && !m_doc->m_namevalid && DocChanged()
					&& m_doc->m_filename.CompareNoCase(expectedFilename.c_str()) == 0;
				::SetEnvironmentVariableW(L"FBE_NEXT_TEST_SCENARIO", L"batch-conversion-runtime");
				::SetEnvironmentVariableW(L"FBE_NEXT_TEST_IMPORT_EPUB_CANCEL", nullptr);
			}
			passed = exported && imported && menuIcons && batchPreservedDocument && dropPreservedEdits
				&& dropImported && mixedDropPreservedEdits;
			CStringA details;
			details.Format("epub_drop_preserved_edits=%d\nepub_drop_imported=%d\nmixed_drop_preserved_edits=%d\n",
				dropPreservedEdits, dropImported, mixedDropPreservedEdits);
			DWORD detailsWritten = 0;
			output.Write(details, static_cast<DWORD>(details.GetLength()), &detailsWritten);
		}
		const CStringA report(passed ? "result=PASS\n" : "result=FAIL\n");
		DWORD lengthWritten = 0;
		output.Write(report, static_cast<DWORD>(report.GetLength()), &lengthWritten);
		output.Close();
		::PostQuitMessage(passed ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"editor-import-comparison"))
	{
		CStringA report;
		const char* stage = "fixture";
		bool passed = false;
		const auto require = [](bool condition) { if (!condition) CheckError(E_FAIL); };
		try {
			const auto pathFrom = [&](const wchar_t* name) {
				wchar_t path[MAX_PATH] = {};
				const DWORD length = ::GetEnvironmentVariableW(name, path, _countof(path));
				require(length && length < _countof(path));
				return CString(path);
			};
			const CString package = pathFrom(L"FBE_NEXT_TEST_IMPORT_PACKAGE");
			const CString saved = pathFrom(L"FBE_NEXT_TEST_SAVE_PATH");
			const bool epub = package.Right(5).CompareNoCase(L".epub") == 0;
			const wchar_t* pluginId = epub ? L"import-epub" : L"import-fb3";
			const wchar_t* pathVariable = epub ? L"FBE_NEXT_TEST_IMPORT_EPUB_PATH" : L"FBE_NEXT_TEST_IMPORT_FB3_PATH";
			WORD command = 0;
			for (int index = 0; index < m_plugins.ImportPlugins().GetSize(); ++index) {
				const auto* plugin = m_plugins.Manager().FindPlugin(m_plugins.ImportPlugins()[index]);
				if (plugin && plugin->id == pluginId) {
					command = static_cast<WORD>(ID_IMPORT_BASE + index);
					break;
				}
			}
			require(command && m_document_session.HasDocument() && !DocChanged());
			wchar_t faultTest[2] = {};
			if (::GetEnvironmentVariableW(L"FBE_NEXT_TEST_IMPORT_FAULTS", faultTest, _countof(faultTest)) == 1 && faultTest[0] == L'1') {
				stage = "import preparation failure preserves the previous book";
				const auto previous = m_doc;
				const auto generation = m_document_session.OpenGeneration();
				const CString location = m_document_session.Location().storagePath;
				ShowView(SOURCE);
				constexpr char edit[] = "\n<!-- unsaved before import -->";
				m_source.SendMessage(SCI_APPENDTEXT, sizeof(edit) - 1, reinterpret_cast<LPARAM>(edit));
				const auto source = FbeScripts::SourceBytes(m_source);
				require(DocChanged() && m_source.SendMessage(SCI_CANUNDO));
				const wchar_t* faults[] = {L"api-load-return-false", L"api-load-exception"};
				for (const auto fault : faults) {
					::SetEnvironmentVariableW(L"FBE_NEXT_TEST_SCENARIO", pluginId);
					::SetEnvironmentVariableW(pathVariable, package);
					::SetEnvironmentVariableW(L"FBE_NEXT_FAULT_INJECT", fault);
					struct Answer { HWND frame; bool sent = false; } answer{m_hWnd};
					static Answer* pending = nullptr;
					pending = &answer;
					const auto timer = ::SetTimer(nullptr, 0, 20, [](HWND, UINT, UINT_PTR, DWORD) {
						if (!pending || pending->sent) return;
						::EnumThreadWindows(::GetCurrentThreadId(), [](HWND window, LPARAM value) -> BOOL {
							auto& state = *reinterpret_cast<Answer*>(value);
							if (::GetWindow(window, GW_OWNER) != state.frame || !::GetDlgItem(window, IDNO)) return TRUE;
							state.sent = ::PostMessageW(window, WM_COMMAND, IDNO, 0) != FALSE;
							return FALSE;
						}, reinterpret_cast<LPARAM>(pending));
					});
					require(timer != 0);
					SendMessage(WM_COMMAND, command);
					::KillTimer(nullptr, timer);
					pending = nullptr;
					::SetEnvironmentVariableW(L"FBE_NEXT_FAULT_INJECT", nullptr);
					::SetEnvironmentVariableW(L"FBE_NEXT_TEST_SCENARIO", L"editor-import-comparison");
					::SetEnvironmentVariableW(pathVariable, nullptr);
					require(answer.sent && m_doc == previous && FB::Doc::m_active_doc == previous &&
						m_document_session.OpenGeneration() == generation && m_document_session.Location().storagePath == location &&
						IsSourceActive() && DocChanged() && m_source.SendMessage(SCI_CANUNDO) && FbeScripts::SourceBytes(m_source) == source);
					report.AppendFormat("%S=PASS\r\n", fault);
				}
				m_source.SendMessage(SCI_UNDO);
				require(!DocChanged());
				ShowView(BODY);
			}
			const auto memory = [] {
				PROCESS_MEMORY_COUNTERS_EX value = {};
				value.cb = sizeof(value);
				::GetProcessMemoryInfo(::GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&value), value.cb);
				return value;
			};
			stage = "import command";
			const auto generation = m_document_session.OpenGeneration();
			::SetEnvironmentVariableW(L"FBE_NEXT_TEST_SCENARIO", pluginId);
			::SetEnvironmentVariableW(pathVariable, package);
			const auto before = memory();
			SIZE_T peakPrivate = before.PrivateUsage;
			std::atomic<bool> stop(false);
			std::thread sample([&] {
				while (!stop.load()) {
					peakPrivate = (std::max)(peakPrivate, memory().PrivateUsage);
					::Sleep(5);
				}
			});
			struct JoinSampler {
				std::atomic<bool>& stop;
				std::thread& sample;
				~JoinSampler() { stop = true; if (sample.joinable()) sample.join(); }
			} joinSampler{stop, sample};
			const auto start = std::chrono::steady_clock::now();
			SendMessage(WM_COMMAND, command);
			const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();
			stop = true;
			sample.join();
			const auto imported = memory();
			::SetEnvironmentVariableW(L"FBE_NEXT_TEST_SCENARIO", L"editor-import-comparison");
			::SetEnvironmentVariableW(pathVariable, nullptr);
			require(m_document_session.OpenGeneration() != generation && !m_doc->m_namevalid && DocChanged() &&
				m_document_session.Location().storagePath.IsEmpty() && m_editor_view_state.Current() == BODY);
			stage = "proposed Save As name";
			CString suggested(package);
			suggested.Truncate(suggested.ReverseFind(L'.'));
			suggested += L".fb2";
			require(m_doc->m_filename.CompareNoCase(suggested) == 0);
			const auto snapshot = [&](const CString& path) {
				const auto xml = m_doc->CreateDOMForAnalysis();
				require(xml != nullptr);
				CheckError(xml->raw_save(_variant_t(static_cast<LPCWSTR>(path))));
			};
			stage = "Description and Source";
			snapshot(saved + L".import.xml");
			ShowView(DESC);
			const MSHTML::IHTMLDocument3Ptr html(m_doc->m_body.Document());
			require(m_editor_view_state.Current() == DESC && html->getElementById(L"tiTitle") && DocChanged());
			ShowView(SOURCE);
			require(IsSourceActive() && !FbeScripts::SourceBytes(m_source).empty() && DocChanged());
			ShowView(BODY);
			require(m_editor_view_state.Current() == BODY && DocChanged());
			stage = "save, reopen and close";
			const CString encoding = m_doc->EffectiveSaveEncoding();
			require(m_doc->Save(saved) && LoadFile(saved) == OK && !DocChanged());
			snapshot(saved + L".reopen.xml");
			SendMessage(WM_COMMAND, ID_FILE_CLOSE);
			require(!m_document_session.HasDocument());
			::Sleep(100);
			const auto closed = memory();
			require(before.PrivateUsage && imported.PrivateUsage && closed.PrivateUsage);
			const auto bytes = [](SIZE_T value) { return static_cast<unsigned long long>(value); };
			report.AppendFormat("import_us=%lld\r\nprivate_before=%llu\r\nprivate_peak_sampled=%llu\r\nworking_peak=%llu\r\nprivate_closed=%llu\r\nworking_closed=%llu\r\nencoding=%s\r\n",
				static_cast<long long>(elapsed), bytes(before.PrivateUsage), bytes((std::max)(peakPrivate, imported.PrivateUsage)),
				bytes(imported.PeakWorkingSetSize), bytes(closed.PrivateUsage), bytes(closed.WorkingSetSize), CStringA(encoding).GetString());
			passed = true;
		} catch (const _com_error& error) {
			report.AppendFormat("stage=%s HRESULT=0x%08lX\r\n", stage, static_cast<unsigned long>(error.Error()));
		}
		report += passed ? "result=PASS\r\n" : "result=FAIL\r\n";
		DWORD written = 0;
		output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
		output.Close();
		::PostQuitMessage(passed ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"fb3-editor-runtime"))
	{
		const auto commandFor = [&](const auto& plugins, WORD base, LPCWSTR id) -> WORD {
			for (int i = 0; i < plugins.GetSize(); ++i) {
				const auto* plugin = m_plugins.Manager().FindPlugin(plugins[i]);
				if (plugin && plugin->id == id) return static_cast<WORD>(base + i);
			}
			return 0;
		};
		const WORD import = commandFor(m_plugins.ImportPlugins(), ID_IMPORT_BASE, L"import-fb3");
		const WORD exportCommand = commandFor(m_plugins.ExportPlugins(), ID_EXPORT_BASE, L"export-fb3");
		wchar_t savedPath[32768] = {}, exportedPath[32768] = {};
		const DWORD savedLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_SAVE_PATH", savedPath, _countof(savedPath));
		const DWORD exportedLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_EXPORT_FB3_PATH", exportedPath, _countof(exportedPath));
		wchar_t importPath[32768] = {};
		const DWORD importLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_IMPORT_FB3_PATH", importPath, _countof(importPath));
		bool imported = false, dropped = false, edited = false, saved = false, reopened = false, exported = false;
		struct ScenarioGuard { ~ScenarioGuard() { ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_SCENARIO", L"fb3-editor-runtime"); } } guard;
		if (import && exportCommand && savedLength && savedLength < _countof(savedPath) && exportedLength && exportedLength < _countof(exportedPath)) {
			m_doc->MarkSavePoint(); m_source.SendMessage(SCI_SETSAVEPOINT);
			::SetEnvironmentVariableW(L"FBE_NEXT_TEST_SCENARIO", L"import-fb3");
			SendMessage(WM_COMMAND, import);
			imported = m_document_session.HasDocument() && !m_doc->m_namevalid && DocChanged();
			if (imported) {
				m_doc->MarkSavePoint();
				m_source.SendMessage(SCI_SETSAVEPOINT);
				if (importLength && importLength < _countof(importPath)) {
					const auto bytes = (static_cast<size_t>(importLength) + 2) * sizeof(wchar_t);
					HGLOBAL memory = ::GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DROPFILES) + bytes);
					auto* drop = memory ? static_cast<DROPFILES*>(::GlobalLock(memory)) : nullptr;
					if (drop) {
						drop->pFiles = sizeof(DROPFILES);
						drop->fWide = TRUE;
						auto* paths = reinterpret_cast<wchar_t*>(reinterpret_cast<BYTE*>(drop) + sizeof(DROPFILES));
						wcscpy_s(paths, static_cast<size_t>(importLength) + 2, importPath);
						::GlobalUnlock(memory);
						// The file-selection fallback cancels in this test without an environment path.
						::SetEnvironmentVariableW(L"FBE_NEXT_TEST_IMPORT_FB3_PATH", nullptr);
						BOOL handled = FALSE;
						OnDropFiles(WM_DROPFILES, reinterpret_cast<WPARAM>(memory), 0, handled);
						::SetEnvironmentVariableW(L"FBE_NEXT_TEST_IMPORT_FB3_PATH", importPath);
						dropped = m_document_session.HasDocument() && !m_doc->m_namevalid && DocChanged();
					} else if (memory) {
						::GlobalFree(memory);
					}
				}
			}
			if (dropped) {
				ShowView(SOURCE);
				constexpr char marker[] = "FB3_RUNTIME_ORIGINAL";
				const auto source = FbeScripts::SourceBytes(m_source);
				const auto position = source.find(marker);
				if (position != std::string::npos) {
					m_source.SendMessage(SCI_SETTARGETSTART, position);
					m_source.SendMessage(SCI_SETTARGETEND, position + sizeof(marker) - 1);
					m_source.SendMessage(SCI_REPLACETARGET, static_cast<WPARAM>(-1), reinterpret_cast<LPARAM>("FB3_RUNTIME_EDITED"));
					edited = FbeScripts::SourceBytes(m_source).find("FB3_RUNTIME_EDITED") != std::string::npos;
				}
				::SetEnvironmentVariableW(L"FBE_NEXT_TEST_SCENARIO", L"fb3-editor-runtime");
				saved = edited && SaveFile(true) == OK;
				reopened = saved && LoadFile(savedPath) == OK;
				if (reopened) {
					ShowView(SOURCE);
					reopened = FbeScripts::SourceBytes(m_source).find("FB3_RUNTIME_EDITED") != std::string::npos;
					ShowView(BODY);
					::SetEnvironmentVariableW(L"FBE_NEXT_TEST_SCENARIO", L"export-fb3");
					SendMessage(WM_COMMAND, exportCommand);
					exported = ::GetFileAttributesW(exportedPath) != INVALID_FILE_ATTRIBUTES;
				}
			}
		}
		const bool passed = imported && dropped && edited && saved && reopened && exported;
		CStringA report;
		report.Format("imported=%d\ndropped=%d\nedited=%d\nsaved=%d\nreopened=%d\nexported=%d\nresult=%s\n", imported, dropped, edited, saved, reopened, exported, passed ? "PASS" : "FAIL");
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Close();
		::PostQuitMessage(passed ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"issue43-menu-quality-visual-runtime"))
	{
		auto menuText = [](HMENU menu, int position) -> CString {
			wchar_t text[256] = {};
			if(menu != NULL && position >= 0) ::GetMenuStringW(menu, position, text, _countof(text), MF_BYPOSITION);
			return text;
		};
		const auto pluginCaption = [&](HMENU menu, int position) {
			CString caption = menuText(menu, position);
			const int shortcut = caption.Find(L'\t');
			if(shortcut >= 0) caption = caption.Left(shortcut);
			return caption;
		};
		HMENU installedFile = ::GetSubMenu(m_MenuBar.GetMenu(), 0);
		const FilePluginMenus installed = FindFilePluginMenus(installedFile);
		HMENU installedImport = installed.importPosition >= 0 ? ::GetSubMenu(installedFile, installed.importPosition) : NULL;
		HMENU installedExport = installed.exportPosition >= 0 ? ::GetSubMenu(installedFile, installed.exportPosition) : NULL;
		const auto pluginItemMatches = [&](HMENU menu, int position, UINT command, LPCWSTR key) {
			return menu != NULL && ::GetMenuItemID(menu, position) == command &&
				pluginCaption(menu, position) == FbeLoadRuntimeStringByKey(key);
		};
		const bool pluginCount = installedImport && installedExport &&
			::GetMenuItemCount(installedImport) == 3 && ::GetMenuItemCount(installedExport) == 5;
		const bool pluginIds = pluginCount &&
			pluginItemMatches(installedImport, 0, ID_IMPORT_BASE, L"fbe.plugin.import_epub.menu") &&
			pluginItemMatches(installedImport, 1, ID_IMPORT_BASE + 1, L"fbe.plugin.import_fb3.menu") &&
			pluginItemMatches(installedExport, 0, ID_EXPORT_BASE, L"fbe.plugin.export_html.menu") &&
			pluginItemMatches(installedExport, 1, ID_EXPORT_BASE + 1, L"fbe.plugin.export_docx.menu") &&
			pluginItemMatches(installedExport, 2, ID_EXPORT_BASE + 2, L"fbe.plugin.export_epub.menu") &&
			pluginItemMatches(installedExport, 3, ID_EXPORT_BASE + 3, L"fbe.plugin.export_fb3.menu") &&
			pluginItemMatches(installedImport, 2, ID_FILE_BATCH_IMPORT, L"fbe.batch_conversion.import_menu") &&
			pluginItemMatches(installedExport, 4, ID_FILE_BATCH_EXPORT, L"fbe.batch_conversion.export_menu");
		const bool pluginDescriptors = m_plugins.ImportPlugins().GetSize() == 2 &&
			m_plugins.ExportPlugins().GetSize() == 4 &&
			m_plugins.Manager().GetPlugins().size() == 6 &&
			m_plugins.Manager().FindPlugin(m_plugins.ImportPlugins()[0]) != NULL &&
			m_plugins.Manager().FindPlugin(m_plugins.ImportPlugins()[1]) != NULL &&
			m_plugins.Manager().FindPlugin(m_plugins.ExportPlugins()[0]) != NULL &&
			m_plugins.Manager().FindPlugin(m_plugins.ExportPlugins()[1]) != NULL &&
			m_plugins.Manager().FindPlugin(m_plugins.ExportPlugins()[2]) != NULL &&
			m_plugins.Manager().FindPlugin(m_plugins.ExportPlugins()[3]) != NULL;
		const bool pluginNames = pluginDescriptors &&
			m_plugins.Manager().FindPlugin(m_plugins.ImportPlugins()[0])->id == L"import-epub" &&
			m_plugins.Manager().FindPlugin(m_plugins.ImportPlugins()[1])->id == L"import-fb3" &&
			m_plugins.Manager().FindPlugin(m_plugins.ExportPlugins()[0])->id == L"export-html" &&
			m_plugins.Manager().FindPlugin(m_plugins.ExportPlugins()[1])->id == L"export-docx" &&
			m_plugins.Manager().FindPlugin(m_plugins.ExportPlugins()[2])->id == L"export-epub" &&
			m_plugins.Manager().FindPlugin(m_plugins.ExportPlugins()[3])->id == L"export-fb3";
		const bool populated = pluginIds && pluginNames;
		HMENU emptyMenu = ::LoadMenuW(_Module.GetResourceInstance(), MAKEINTRESOURCEW(IDR_MAINFRAME));
		if(emptyMenu) ApplyRuntimeMainFrameMenuLocalization(emptyMenu);
		HMENU emptyFile = emptyMenu ? ::GetSubMenu(emptyMenu, 0) : NULL;
		const FilePluginMenus empty = FindFilePluginMenus(emptyFile);
		HMENU emptyImport = empty.importPosition >= 0 ? ::GetSubMenu(emptyFile, empty.importPosition) : NULL;
		HMENU emptyExport = empty.exportPosition >= 0 ? ::GetSubMenu(emptyFile, empty.exportPosition) : NULL;
		const bool emptyMenus = emptyImport && emptyExport &&
			::GetMenuItemCount(emptyImport) == 1 && ::GetMenuItemCount(emptyExport) == 1;
		const bool emptyIds = emptyMenus && ::GetMenuItemID(emptyImport, 0) == ID_FILE_IMPORT_PLACEHOLDER &&
			::GetMenuItemID(emptyExport, 0) == ID_FILE_EXPORT_PLACEHOLDER;
		const bool emptyTexts = emptyMenus &&
			menuText(emptyImport, 0) == FbeLoadRuntimeStringByKey(L"fbe.menu.idr_mainframe.plugins.none.import") &&
			menuText(emptyExport, 0) == FbeLoadRuntimeStringByKey(L"fbe.menu.idr_mainframe.plugins.none.export");
		const bool emptyDisabled = emptyMenus &&
			(::GetMenuState(emptyImport, 0, MF_BYPOSITION) & (MF_DISABLED | MF_GRAYED)) != 0 &&
			(::GetMenuState(emptyExport, 0, MF_BYPOSITION) & (MF_DISABLED | MF_GRAYED)) != 0;
		const bool emptyLocalized = emptyMenus && emptyIds && emptyTexts && emptyDisabled;
		const CString actualImport = menuText(emptyImport, 0);
		const CString actualExport = menuText(emptyExport, 0);
		const CString expectedImport = FbeLoadRuntimeStringByKey(L"fbe.menu.idr_mainframe.plugins.none.import");
		const CString expectedExport = FbeLoadRuntimeStringByKey(L"fbe.menu.idr_mainframe.plugins.none.export");
		if(emptyMenu) ::DestroyMenu(emptyMenu);
		Fb2Quality::Report report;
		Fb2Quality::Issue error = {}; error.severity = Fb2Quality::Severity::Error;
		error.message = L"Test error"; report.issues.push_back(error);
		Fb2Quality::Issue warning = {}; warning.severity = Fb2Quality::Severity::Warning;
		warning.message = L"Test warning"; report.issues.push_back(warning);
		CString layoutDiagnostics, visualDiagnostics;
		const bool layout = Fb2Quality::ProbeResultsDialogLayout(m_hWnd, report, &layoutDiagnostics);
		const bool visual = Fb2Quality::ProbeResultsDialogVisual(m_hWnd, report,
			AU::_ARGS.source_memory_benchmark_path + L".bmp", &visualDiagnostics);
		const bool passed = populated && emptyLocalized && layout && visual;
		CStringA result;
		result.Format("phase=issue43-menu-quality-visual\npopulated=%d\nplugin-count=%d\nplugin-ids=%d\nplugin-names=%d\nimport-id=%u\nhtml-id=%u\ndocx-id=%u\nepub-id=%u\nimport-caption=%s\nhtml-caption=%s\ndocx-caption=%s\nepub-caption=%s\nempty-menus=%d\nempty-ids=%d\nempty-texts=%d\nempty-disabled=%d\nempty-localized=%d\nimport-actual=%s\nimport-expected=%s\nexport-actual=%s\nexport-expected=%s\nlayout=%d\nvisual=%d\nresult=%s\n",
			populated, pluginCount, pluginIds, pluginNames,
			installedImport ? ::GetMenuItemID(installedImport, 0) : 0,
			installedExport ? ::GetMenuItemID(installedExport, 0) : 0,
			installedExport ? ::GetMenuItemID(installedExport, 1) : 0,
			installedExport ? ::GetMenuItemID(installedExport, 2) : 0,
			static_cast<LPCSTR>(CW2A(pluginCaption(installedImport, 0), CP_UTF8)),
			static_cast<LPCSTR>(CW2A(pluginCaption(installedExport, 0), CP_UTF8)),
			static_cast<LPCSTR>(CW2A(pluginCaption(installedExport, 1), CP_UTF8)),
			static_cast<LPCSTR>(CW2A(pluginCaption(installedExport, 2), CP_UTF8)),
			emptyMenus, emptyIds, emptyTexts, emptyDisabled, emptyLocalized,
			static_cast<LPCSTR>(CW2A(actualImport, CP_UTF8)), static_cast<LPCSTR>(CW2A(expectedImport, CP_UTF8)),
			static_cast<LPCSTR>(CW2A(actualExport, CP_UTF8)), static_cast<LPCSTR>(CW2A(expectedExport, CP_UTF8)),
			layout, visual, passed ? "pass" : "fail");
		DWORD written = 0;
		output.Write(result, static_cast<DWORD>(result.GetLength()), &written);
		output.Close();
		::PostQuitMessage(passed && written == static_cast<DWORD>(result.GetLength()) ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"script-toolbar-tooltips-runtime"))
	{
		m_scripts.Menu().Clear();
		ScriptDescriptor first = {};
		first.name = L"Проверка сносок";
		first.relativePath = L"portable.ini";
		first.commandId = 1;
		m_scripts.Menu().Add(first, FbeScripts::VisualResource());
		ScriptDescriptor second = {};
		second.name = L"Исправить кавычки";
		second.relativePath = L"Scripts/test.js";
		second.commandId = 2;
		m_scripts.Menu().Add(second, FbeScripts::VisualResource());
		ScriptDescriptor longScript = {};
		for (int i = 0; i < 24; ++i) longScript.name += L"Длинное название скрипта ";
		longScript.relativePath = L"portable.ini/another.js";
		longScript.commandId = 3;
		m_scripts.Menu().Add(longScript, FbeScripts::VisualResource());
		bool unicode = true, ansi = true, noFallback = true, noPath = true;
		const int commandIds[] = { 1, 2, 3, 4, 0, FbeScripts::ScriptCommandCount };
		const CString expected[] = { first.name, second.name, longScript.name, CString(), CString(), CString() };
		for (int i = 0; i < _countof(commandIds); ++i)
		{
			const int id = ID_SCRIPT_BASE + commandIds[i];
			NMTTDISPINFOW wideInfo = {};
			wideInfo.szText[0] = L'X';
			BOOL wideHandled = FALSE;
			OnRuntimeToolTipTextW(id, &wideInfo.hdr, wideHandled);
			const CString wideText = wideInfo.lpszText ? CString(wideInfo.lpszText) : CString();
			unicode = unicode && wideHandled && wideText == expected[i] && wideInfo.szText[0] == L'\0';
			NMTTDISPINFOA ansiInfo = {};
			ansiInfo.szText[0] = 'X';
			BOOL ansiHandled = FALSE;
			OnRuntimeToolTipTextA(id, &ansiInfo.hdr, ansiHandled);
			const CStringA ansiText = ansiInfo.lpszText ? CStringA(ansiInfo.lpszText) : CStringA();
			const CStringA expectedAnsi(CW2A(expected[i], CP_ACP));
			ansi = ansi && ansiHandled && ansiText == expectedAnsi && ansiInfo.szText[0] == '\0';
			noPath = noPath && wideText.Find(L"portable.ini") < 0 && wideText.Find(L"Scripts/") < 0 && ansiText.Find("portable.ini") < 0;
			if (i >= 3) noFallback = noFallback && wideHandled && ansiHandled && wideText.IsEmpty() && ansiText.IsEmpty();
		}
		const bool longName = longScript.name.GetLength() > 80 && GetRuntimeToolbarToolTipText(ID_SCRIPT_BASE + 3) == longScript.name;
		const bool passed = unicode && ansi && noFallback && noPath && longName;
		CStringA report;
		report.Format("unicode=%d\nansi=%d\nmissing=%d\nno-path=%d\nlong-name=%d\nresult=%s\n",
			unicode, ansi, noFallback, noPath, longName, passed ? "pass" : "fail");
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Close();
		::PostQuitMessage(passed ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"fb2-quality-checker-runtime"))
	{
		wchar_t missingFixture[2] = {};
		const bool missingFixtureProbe = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_FB2_QUALITY_CLOSE_FIXTURE", missingFixture, _countof(missingFixture)) == 1 && missingFixture[0] == L'1';
		const bool fixtureOpenBefore = m_doc && m_document_session.HasDocument() && m_doc->m_body.HasDoc();
		if (missingFixtureProbe && fixtureOpenBefore && !DocChanged()) SendMessage(WM_COMMAND, ID_FILE_CLOSE);
		const bool fixtureOpen = m_doc && m_document_session.HasDocument() && m_doc->m_body.HasDoc();
		MSHTML::IHTMLDocument2Ptr fixture = fixtureOpen ? m_doc->m_body.Document() : MSHTML::IHTMLDocument2Ptr();
		MSHTML::IHTMLElementPtr paragraph(fixture ? MSHTML::IHTMLElementPtr(fixture->all->item(L"quality-para")) : MSHTML::IHTMLElementPtr());
		MSHTML::IHTMLSelectElementPtr language(fixture ? MSHTML::IHTMLSelectElementPtr(fixture->all->item(L"tiLang")) : MSHTML::IHTMLSelectElementPtr());
		const bool fixtureReady = fixture && paragraph && language;
		if (!fixtureReady || missingFixtureProbe) {
			CStringA failure;
			failure.Format("fixture_ready=%d\nfixture_open_before=%d\nfixture_open=%d\nfixture_missing_probe=%d\nresult=fail\n", fixtureReady, fixtureOpenBefore, fixtureOpen, missingFixtureProbe);
			DWORD written = 0;
			output.Write(failure, static_cast<DWORD>(failure.GetLength()), &written);
			output.Flush(); output.Close();
			::PostQuitMessage(1);
			return 0;
		}
		fixture = nullptr;
		paragraph->innerText = L"Unsaved editor text";
		language->value = L"ru";
		const bool dirtyBefore = m_doc && m_doc->DocChanged();
		const bool unsafeBefore = m_doc && m_doc->IsSerializationUnsafe();
		IServiceProviderPtr undoService(m_doc ? m_doc->m_body.Document() : MSHTML::IHTMLDocument2Ptr());
		CComPtr<IOleUndoManager> undoManager;
		if (undoService) undoService->QueryService(SID_SOleUndoManager, IID_IOleUndoManager, reinterpret_cast<void**>(&undoManager));
		const auto undoDescription = [&undoManager](bool redo) -> CString {
			BSTR description = NULL;
			const HRESULT hr = undoManager ? (redo ? undoManager->GetLastRedoDescription(&description) : undoManager->GetLastUndoDescription(&description)) : E_NOINTERFACE;
			CString value; value.Format(L"%08lX:%s", static_cast<unsigned long>(hr), description ? description : L"");
			if (description) ::SysFreeString(description);
			return value;
		};
		const CString undoBefore(undoDescription(false)), redoBefore(undoDescription(true));
		const CString bodyBefore = m_doc ? CString(static_cast<const wchar_t*>(_bstr_t(m_doc->m_body.Document()->body->outerHTML))) : CString();
		MSXML2::IXMLDOMDocument2Ptr snapshot = m_doc ? m_doc->CreateDOMForAnalysis() : MSXML2::IXMLDOMDocument2Ptr();
		const CString snapshotXml = snapshot ? CString(static_cast<const wchar_t*>(_bstr_t(snapshot->xml))) : CString();
		const CString bodyAfter = m_doc ? CString(static_cast<const wchar_t*>(_bstr_t(m_doc->m_body.Document()->body->outerHTML))) : CString();
		const bool bodyPreserved = bodyBefore == bodyAfter;
		const bool dirtyPreserved = dirtyBefore == m_doc->DocChanged();
		const bool safetyPreserved = unsafeBefore == m_doc->IsSerializationUnsafe();
		const bool undoPreserved = undoManager && undoBefore == undoDescription(false) && redoBefore == undoDescription(true);
		const bool unchanged = snapshot && bodyPreserved && dirtyPreserved && safetyPreserved && undoPreserved;
		const bool snapshotCurrent = paragraph && dirtyBefore && bodyBefore.Find(L"Unsaved editor text") >= 0 && snapshotXml.Find(L"Unsaved editor text") >= 0 &&
			snapshotXml.Find(L"<lang>ru</lang>") >= 0 && snapshotXml.Find(L"quality-table") >= 0 && snapshotXml.Find(L"quality-image") >= 0;
		const bool snapshotNoteHref = snapshotXml.Find(L"l:href=\"#quality-note\"") >= 0;
		const Fb2Quality::Report snapshotReport = Fb2Quality::Check(snapshotXml);
		bool snapshotNoteAccepted = snapshotNoteHref;
		for (const auto& issue : snapshotReport.issues)
			if (issue.code == L"Q-NOTE-NONLOCAL" || issue.code == L"Q-NOTE-MISSING") snapshotNoteAccepted = false;
		wchar_t priorFault[64] = {};
		const DWORD priorFaultLength = ::GetEnvironmentVariableW(L"FBE_NEXT_FAULT_INJECT", priorFault, _countof(priorFault));
		::SetEnvironmentVariableW(L"FBE_NEXT_FAULT_INJECT", L"drop-serialized-row-during-analysis");
		CString analysisError;
		MSXML2::IXMLDOMDocument2Ptr rejected = m_doc ? m_doc->CreateDOMForAnalysis(&analysisError) : MSXML2::IXMLDOMDocument2Ptr();
		::SetEnvironmentVariableW(L"FBE_NEXT_FAULT_INJECT", priorFaultLength > 0 && priorFaultLength < _countof(priorFault) ? priorFault : NULL);
		MSXML2::IXMLDOMDocument2Ptr afterFailure = m_doc ? m_doc->CreateDOMForAnalysis() : MSXML2::IXMLDOMDocument2Ptr();
		const bool binaryTablePreserved = afterFailure && snapshotXml == CString(static_cast<const wchar_t*>(_bstr_t(afterFailure->xml)));
		const bool failedSnapshotIsolated = !rejected && analysisError.Find(L"D225") >= 0 &&
			bodyBefore == CString(static_cast<const wchar_t*>(_bstr_t(m_doc->m_body.Document()->body->outerHTML))) &&
			dirtyBefore == m_doc->DocChanged() && unsafeBefore == m_doc->IsSerializationUnsafe() &&
			undoBefore == undoDescription(false) && redoBefore == undoDescription(true) && binaryTablePreserved;
		const CString savedPath = AU::_ARGS.source_memory_benchmark_path + L".saved.fb2";
		const bool subsequentSave = failedSnapshotIsolated && m_doc->Save(savedPath) &&
			::GetFileAttributesW(savedPath) != INVALID_FILE_ATTRIBUTES;
		const CString sample = LR"(<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:l="http://www.w3.org/1999/xlink"><description><title-info><book-title>Test</book-title></title-info></description><body><section><p/><p><a type="note" l:href="#missing-note">note</a></p><image l:href="#missing-image"/></section></body><binary id="unused-image" content-type="image/png">AQID</binary></FictionBook>)";
		const Fb2Quality::Report result = Fb2Quality::Check(sample);
		Fb2Quality::Report progressReport;
		const bool progressCompletion = Fb2Quality::AnalyzeWithProgress(m_hWnd, sample, progressReport) &&
			!progressReport.cancelled && progressReport.issues.size() == result.issues.size();
		const auto hasRule = [&result](const wchar_t* code) {
			for (const auto& issue : result.issues) if (issue.code == code) return true;
			return false;
		};
		CString dialogProbe;
		const bool dialogLayout = Fb2Quality::ProbeResultsDialogLayout(m_hWnd, result, &dialogProbe);
		wchar_t qualityArtifactDirectory[MAX_PATH] = {};
		const DWORD qualityArtifactLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_ARTIFACT_DIR", qualityArtifactDirectory, _countof(qualityArtifactDirectory));
		CString dialogVisualProbe;
		const bool dialogVisual = qualityArtifactLength > 0 && qualityArtifactLength < _countof(qualityArtifactDirectory) &&
			Fb2Quality::ProbeResultsDialogVisual(m_hWnd, result,
				CString(qualityArtifactDirectory) + L"\\quality-results-after.bmp", &dialogVisualProbe);
		Fb2Quality::Report cleanVisualReport;
		const bool emptyDialogVisual = qualityArtifactLength > 0 && qualityArtifactLength < _countof(qualityArtifactDirectory) &&
			Fb2Quality::ProbeResultsDialogVisual(m_hWnd, cleanVisualReport,
				CString(qualityArtifactDirectory) + L"\\quality-results-empty-after.bmp");
		auto captureNativeWindow = [](HWND window, const CString& destination) -> bool {
		RECT bounds = {}; ::GetWindowRect(window, &bounds);
		const int width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
		if(width < 100 || height < 20) return false;
		BITMAPINFO info = {}; info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
		info.bmiHeader.biWidth = width; info.bmiHeader.biHeight = -height;
		info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32;
		void* bits = NULL; HBITMAP bitmap = ::CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &bits, NULL, 0);
		HDC memory = bitmap ? ::CreateCompatibleDC(NULL) : NULL;
		HGDIOBJ previous = memory ? ::SelectObject(memory, bitmap) : NULL;
		bool saved = false;
		if(bits && previous && ::PrintWindow(window, memory, 0)) {
			BITMAPFILEHEADER file = {}; file.bfType = 0x4d42; file.bfOffBits = sizeof(file) + sizeof(BITMAPINFOHEADER);
			file.bfSize = file.bfOffBits + width * height * 4;
			HANDLE output = ::CreateFileW(destination, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
			if(output != INVALID_HANDLE_VALUE) {
				DWORD written = 0;
				saved = ::WriteFile(output, &file, sizeof(file), &written, NULL) && written == sizeof(file) &&
					::WriteFile(output, &info.bmiHeader, sizeof(info.bmiHeader), &written, NULL) && written == sizeof(info.bmiHeader) &&
					::WriteFile(output, bits, width * height * 4, &written, NULL) && written == static_cast<DWORD>(width * height * 4);
				::CloseHandle(output);
			}
		}
		if(previous) ::SelectObject(memory, previous);
		if(memory) ::DeleteDC(memory);
		if(bitmap) ::DeleteObject(bitmap);
		return saved;
		};
		auto probeNativeDialog = [&](const wchar_t* name, const std::function<void()>& showDialog) -> bool {
		if(!qualityArtifactLength || qualityArtifactLength >= _countof(qualityArtifactDirectory)) return false;
		const DWORD uiThread = ::GetCurrentThreadId();
		const CString destination = CString(qualityArtifactDirectory) + L"\\" + name + L"-after.bmp";
		std::atomic_bool found{ false }, native{ false }, captured{ false };
		std::thread observer([&]() {
			HWND dialog = NULL;
			for(int attempt = 0; attempt < 100 && !dialog; ++attempt) {
				struct Search { HWND result; } search = { NULL };
				::EnumThreadWindows(uiThread, [](HWND candidate, LPARAM state) -> BOOL {
					Search* search = reinterpret_cast<Search*>(state);
					wchar_t className[32] = {};
					if(::GetClassNameW(candidate, className, _countof(className)) &&
						wcscmp(className, L"#32770") == 0 && ::IsWindowVisible(candidate) &&
						::GetPropW(candidate, L"FBE_SKIP_SYSTEM_DIALOG_LOCALIZATION") == NULL) { search->result = candidate; return FALSE; }
					return TRUE;
				}, reinterpret_cast<LPARAM>(&search));
				dialog = search.result;
				if(!dialog) ::Sleep(50);
			}
			if(dialog) {
				found = true;
				::Sleep(300);
				native = ::GetPropW(dialog, L"FBE.NativeFileDialog") != NULL &&
					::GetPropW(dialog, L"FBE.AppliedThemeGeneration") == NULL;
				captured = captureNativeWindow(dialog, destination);
				::PostMessageW(dialog, WM_CLOSE, 0, 0);
			}
		});
		showDialog();
		observer.join();
		return found && native && captured;
		};
		const bool openDialogVisual = probeNativeDialog(L"file-open", [&]() { DocumentFileDialogs::ShowOpen(m_hWnd); });
		DocumentFileDialogs::SaveRequest saveRequest;
		saveRequest.initialFileName = L"quality-probe.fb2";
		saveRequest.selectedEncoding = L"windows-1251";
		saveRequest.encodingList = L"windows-1251,utf-8";
		const bool saveDialogVisual = probeNativeDialog(L"file-save", [&]() { DocumentFileDialogs::ShowSave(m_hWnd, saveRequest); });
		saveRequest.initialFileName = L"quality-probe.fbd";
		const bool saveFbdDialogVisual = probeNativeDialog(L"file-save-fbd", [&]() { DocumentFileDialogs::ShowSave(m_hWnd, saveRequest); });
		const bool reportSaveDialogVisual = probeNativeDialog(L"report-save", [&]() { Fb2Quality::ProbeReportSaveDialog(m_hWnd, result); });
		const bool reportSaveHtmlDialogVisual = probeNativeDialog(L"report-save-html", [&]() { Fb2Quality::ProbeReportSaveDialog(m_hWnd, result, true); });
		TBBUTTONS qualityAvailable, qualityDefaults;
		const bool qualityCatalogRead = GetAvailableButtons(m_CmdToolbar, qualityAvailable) &&
			GetDefaultButtons(m_CmdToolbar, qualityDefaults);
		bool qualityAvailableFound = false, qualityDefaultAdjacent = false;
		for(int index = 0; qualityCatalogRead && index < qualityAvailable.GetSize(); ++index)
			if(qualityAvailable[index].idCommand == ID_FILE_QUALITY_CHECK) qualityAvailableFound = true;
		for(int index = 0; qualityCatalogRead && index + 1 < qualityDefaults.GetSize(); ++index)
			if(qualityDefaults[index].idCommand == ID_FILE_VALIDATE &&
				qualityDefaults[index + 1].idCommand == ID_FILE_QUALITY_CHECK) qualityDefaultAdjacent = true;
		const bool qualityToolbar = qualityCatalogRead && qualityAvailableFound && qualityDefaultAdjacent &&
			!GetRuntimeToolbarToolTipText(ID_FILE_QUALITY_CHECK).IsEmpty();
		const bool qualityToolbarVisual = captureNativeWindow(m_CmdToolbar,
			CString(qualityArtifactDirectory) + L"\\quality-toolbar-after.bmp");
		HMENU fileMenu = ::GetSubMenu(m_MenuBar.GetMenu(), 0);
		const FilePluginMenus pluginMenus = FindFilePluginMenus(fileMenu);
		const int recentMenuPosition = pluginMenus.recentPosition;
		const int importMenuPosition = pluginMenus.importPosition;
		const int exportMenuPosition = pluginMenus.exportPosition;
		auto menuCaption = [&](int position) -> CString {
			wchar_t caption[256] = {};
			if(position >= 0) ::GetMenuStringW(fileMenu, position, caption, _countof(caption), MF_BYPOSITION);
			return CString(caption);
		};
		const bool fileMenuLocalized = recentMenuPosition >= 0 && importMenuPosition >= 0 && exportMenuPosition >= 0 &&
			menuCaption(importMenuPosition) == FbeLoadRuntimeStringByKey(L"fbe.menu.idr_mainframe.popup.import") &&
			menuCaption(exportMenuPosition) == FbeLoadRuntimeStringByKey(L"fbe.menu.idr_mainframe.popup.export") &&
			menuCaption(recentMenuPosition) == FbeLoadRuntimeStringByKey(L"fbe.menu.idr_mainframe.popup.recent_documents");
		bool shiftedPluginMenus = false;
		if(importMenuPosition >= 0 && exportMenuPosition >= 0) {
			const HMENU originalImport = ::GetSubMenu(fileMenu, importMenuPosition);
			const HMENU originalExport = ::GetSubMenu(fileMenu, exportMenuPosition);
			const HMENU inserted = ::CreatePopupMenu();
			if(inserted) {
				if(::InsertMenuW(fileMenu, importMenuPosition, MF_BYPOSITION | MF_POPUP,
					reinterpret_cast<UINT_PTR>(inserted), L"Extra menu")) {
					const FilePluginMenus shifted = FindFilePluginMenus(fileMenu);
					shiftedPluginMenus = shifted.importPosition >= 0 && shifted.exportPosition >= 0 &&
						::GetSubMenu(fileMenu, shifted.importPosition) == originalImport &&
						::GetSubMenu(fileMenu, shifted.exportPosition) == originalExport;
					::RemoveMenu(fileMenu, importMenuPosition, MF_BYPOSITION);
					if(shiftedPluginMenus) {
						shiftedPluginMenus = false;
						if(::InsertMenuW(fileMenu, exportMenuPosition, MF_BYPOSITION | MF_POPUP,
							reinterpret_cast<UINT_PTR>(inserted), L"Extra menu")) {
							const FilePluginMenus between = FindFilePluginMenus(fileMenu);
							shiftedPluginMenus = between.importPosition >= 0 && between.exportPosition >= 0 &&
								::GetSubMenu(fileMenu, between.importPosition) == originalImport &&
								::GetSubMenu(fileMenu, between.exportPosition) == originalExport;
							::RemoveMenu(fileMenu, exportMenuPosition, MF_BYPOSITION);
						}
					}
				}
				::DestroyMenu(inserted);
			}
		}
		Fb2Quality::Report exportProbe(result);
		exportProbe.title = L"<Demo & Co>";
		const CString exportText = Fb2Quality::FormatReport(exportProbe);
		const CString exportHtml = Fb2Quality::FormatHtmlReport(exportProbe);
		const bool reportFormats = exportText.Find(L"<Demo & Co>") >= 0 && exportText.Find(L"Q-NOTE-MISSING") >= 0 &&
			exportText.Find(FBE_VERSION_WSTRING) >= 0 && exportHtml.Find(L"&lt;Demo &amp; Co&gt;") >= 0 &&
			exportHtml.Find(L"<Demo & Co>") < 0 && exportHtml.Find(L"Q-NOTE-MISSING") >= 0 &&
			exportHtml.Find(L"<table>") >= 0;
		const auto savedAsUtf8 = [](const CString& path, const CString& expected, bool bom) {
			HANDLE file = ::CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
			if (file == INVALID_HANDLE_VALUE) return false;
			LARGE_INTEGER size = {};
			const bool sized = ::GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart <= INT_MAX;
			std::vector<char> bytes(sized ? static_cast<size_t>(size.QuadPart) : 0);
			DWORD read = 0;
			const bool loaded = sized && ::ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &read, NULL) && read == bytes.size();
			::CloseHandle(file);
			if (!loaded) return false;
			const int offset = bom ? 3 : 0;
			if (bom && (bytes.size() < 3 || bytes[0] != static_cast<char>(0xEF) ||
				bytes[1] != static_cast<char>(0xBB) || bytes[2] != static_cast<char>(0xBF))) return false;
			const CStringA expectedUtf8(CW2A(expected, CP_UTF8));
			return bytes.size() == static_cast<size_t>(offset + expectedUtf8.GetLength()) &&
				CStringA(bytes.data() + offset, expectedUtf8.GetLength()) == expectedUtf8;
		};
		const CString textReportPath = AU::_ARGS.source_memory_benchmark_path + L".quality.txt";
		const CString htmlReportPath = AU::_ARGS.source_memory_benchmark_path + L".quality.html";
		DWORD reportError = ERROR_SUCCESS;
		const bool reportFiles = Fb2Quality::SaveReport(exportProbe, textReportPath, false, reportError) &&
			Fb2Quality::SaveReport(exportProbe, htmlReportPath, true, reportError) &&
			savedAsUtf8(textReportPath, exportText, true) && savedAsUtf8(htmlReportPath, exportHtml, false);
		const CString missingReportPath = AU::_ARGS.source_memory_benchmark_path + L".missing\\report.txt";
		const bool missingDirectoryRejected = !Fb2Quality::SaveReport(exportProbe, missingReportPath, false, reportError) &&
			reportError != ERROR_SUCCESS && ::GetFileAttributesW(missingReportPath) == INVALID_FILE_ATTRIBUTES;
		const CString reportDirectory = AU::_ARGS.source_memory_benchmark_path + L".reports";
		const CString blockedDestination = reportDirectory + L"\\blocked";
		const bool directoriesReady = ::CreateDirectoryW(reportDirectory, NULL) && ::CreateDirectoryW(blockedDestination, NULL);
		const bool blockedDestinationRejected = directoriesReady &&
			!Fb2Quality::SaveReport(exportProbe, blockedDestination, false, reportError) && reportError != ERROR_SUCCESS &&
			(::GetFileAttributesW(blockedDestination) & FILE_ATTRIBUTE_DIRECTORY) != 0;
		WIN32_FIND_DATAW temporaryFile = {};
		const HANDLE temporarySearch = ::FindFirstFileW(reportDirectory + L"\\.fbe-report-*.tmp", &temporaryFile);
		const bool noPartialFile = temporarySearch == INVALID_HANDLE_VALUE;
		if (temporarySearch != INVALID_HANDLE_VALUE) ::FindClose(temporarySearch);
		CString longDirectory(reportDirectory + L"\\");
		for(int index = 0; index < 210; ++index) longDirectory += L'x';
		const CString extendedDirectory = CString(L"\\\\?\\") + longDirectory;
		const CString longReportPath = longDirectory + L"\\отчёт.html";
		const CString extendedLongReportPath = CString(L"\\\\?\\") + longReportPath;
		const bool longDirectoryReady = ::CreateDirectoryW(extendedDirectory, NULL) != FALSE;
		const bool longReportSaved = longDirectoryReady && longReportPath.GetLength() >= MAX_PATH &&
			Fb2Quality::SaveReport(exportProbe, longReportPath, true, reportError) &&
			::GetFileAttributesW(extendedLongReportPath) != INVALID_FILE_ATTRIBUTES;
		if(longReportSaved) ::DeleteFileW(extendedLongReportPath);
		if(longDirectoryReady) ::RemoveDirectoryW(extendedDirectory);
		const bool reportSaveFailure = missingDirectoryRejected && blockedDestinationRejected && noPartialFile && longReportSaved;
		const bool links = hasRule(L"Q-NOTE-MISSING");
		const bool binaries = hasRule(L"Q-IMAGE-MISSING-BINARY") && hasRule(L"Q-BINARY-UNUSED");
		const bool metadata = hasRule(L"Q-METADATA-LANGUAGE");
		const bool empty = hasRule(L"Q-STRUCTURE-EMPTY-P");
		bool diagnosticPresentation = false;
		for (const auto& issue : result.issues) if (issue.code == L"Q-NOTE-MISSING") {
			diagnosticPresentation = issue.message.Find(L"#missing-note") >= 0 &&
				issue.category == Fb2Quality::Category::Notes && !issue.details.IsEmpty() && !issue.recommendation.IsEmpty();
		}
		const bool malformed = Fb2Quality::Check(L"<FictionBook>").ErrorCount() == 1;
		const CString linkRulesXml = LR"(<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:z="http://www.w3.org/1999/xlink" xmlns:other="urn:other"><description><title-info><book-title>Links</book-title><lang>en</lang><author><nickname>Tester</nickname></author></title-info></description><body><section id="main-section"><p><a z:href="https://example.org">external</a><a z:href="#missing">missing</a><a z:href="#bad id">invalid</a><a href="#wrong-namespace">ignored</a><a type="note" z:href="#comment-one">comment</a><a type="note" z:href="#main-section">wrong target</a><a type="note" z:href="https://example.org">external note</a><image other:href="#ignored"/></p></section></body><body name="comments"><section id="comment-one"><p>Comment</p></section></body></FictionBook>)";
		const Fb2Quality::Report linkRules = Fb2Quality::Check(linkRulesXml);
		const auto countRule = [&linkRules](const wchar_t* code) {
			int count = 0;
			for (const auto& issue : linkRules.issues) if (issue.code == code) ++count;
			return count;
		};
		const bool xlinkRules = countRule(L"Q-LINK-MISSING") == 1 && countRule(L"Q-LINK-INVALID-HREF") == 1 &&
			countRule(L"Q-NOTE-WRONG-TARGET") == 1 && countRule(L"Q-NOTE-NONLOCAL") == 1 &&
			countRule(L"Q-NOTE-MISSING") == 0 && countRule(L"Q-IMAGE-NONLOCAL") == 1;
		const CString noteCyclesXml = LR"(<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:xlink="http://www.w3.org/1999/xlink"><body><section><p><a type="note" xlink:href="#n1">note</a></p></section></body><body name="notes"><section id="n1"><p><a type="note" xlink:href="#n2">next</a></p></section><section id="n2"><p><a type="note" xlink:href="#n1">back</a></p></section><section id="n3"><p><a type="note" xlink:href="#n3">self</a></p></section><section id="n4"><p><a type="note" xlink:href="#n2">one-way</a></p></section></body></FictionBook>)";
		const Fb2Quality::Report noteCyclesReport = Fb2Quality::Check(noteCyclesXml);
		int noteCycles = 0, noteSelf = 0, noteErrors = 0;
		for (const auto& issue : noteCyclesReport.issues) {
			if (issue.code == L"Q-NOTE-CYCLE") ++noteCycles;
			if (issue.code == L"Q-NOTE-SELF-REFERENCE") ++noteSelf;
			if (issue.code == L"Q-NOTE-MISSING" || issue.code == L"Q-NOTE-WRONG-TARGET") ++noteErrors;
		}
		const bool noteGraph = noteCycles == 2 && noteSelf == 1 && noteErrors == 0;
		CString binaryRulesXml = LR"(<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><body><section><p>Binary rules</p></section></body><binary id="long" content-type="image/png">)";
		binaryRulesXml += CString(L'A', 4096);
		binaryRulesXml += LR"(</binary><binary id="bad-padding" content-type="image/png">A===</binary><binary id="bad-character" content-type="image/png">A?ID</binary><binary id="short" content-type="image/png">AAA</binary><binary id="nested-child" content-type="image/png"><p>bad</p></binary><binary id="empty" content-type="image/png">&#32;&#10;&#9;</binary><binary id="duplicate" content-type="image/png">AQID</binary><binary id="duplicate" content-type="image/png">AQID</binary><binary id="missing-mime">AQID</binary><binary id="bad-mime" content-type="garbage">AQID</binary><binary id="entity" content-type="image/png">AQ&#73;D</binary><binary id="cdata" content-type="image/png">AQ<![CDATA[I]]>D</binary><binary id="jpeg-as-png" content-type="image/png">/9j/2Q==</binary><binary id="png" content-type="image/png">iVBORw0KGgo=</binary></FictionBook>)";
		const Fb2Quality::Report binaryRulesReport = Fb2Quality::Check(binaryRulesXml);
		const auto countBinaryRule = [&binaryRulesReport](const wchar_t* code) {
			int count = 0;
			for (const auto& issue : binaryRulesReport.issues) if (issue.code == code) ++count;
			return count;
		};
		const bool binaryRules = countBinaryRule(L"Q-BINARY-INVALID-BASE64") == 4 &&
			countBinaryRule(L"Q-BINARY-EMPTY") == 1 && countBinaryRule(L"Q-BINARY-DUPLICATE-ID") == 1 &&
			countBinaryRule(L"Q-LINK-DUPLICATE-ID") == 0 && countBinaryRule(L"Q-BINARY-MISSING-MIME") == 1 &&
			countBinaryRule(L"Q-BINARY-INVALID-MIME") == 1 && countBinaryRule(L"Q-BINARY-MIME-MISMATCH") == 1;
		const CString structureXml = LR"(<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:xlink="http://www.w3.org/1999/xlink"><description><title-info><book-title> </book-title><lang>ru_RU</lang><author><nickname> </nickname></author><sequence name=" " number="2a"/></title-info></description><body><section><title><p> </p></title><p>&#32;&#10;</p><subtitle> </subtitle><cite><p> </p></cite><p><image xlink:href="#img"/></p></section><section xml:space="preserve"><p> </p></section><section/></body><binary id="img" content-type="image/png">AQID</binary></FictionBook>)";
		const Fb2Quality::Report structureReport = Fb2Quality::Check(structureXml);
		const auto countStructureRule = [&structureReport](const wchar_t* code) {
			int count = 0;
			for (const auto& issue : structureReport.issues) if (issue.code == code) ++count;
			return count;
		};
		const bool structureRules = countStructureRule(L"Q-STRUCTURE-EMPTY-P") == 1 &&
			countStructureRule(L"Q-STRUCTURE-EMPTY-TITLE") == 1 && countStructureRule(L"Q-STRUCTURE-EMPTY-SUBTITLE") == 1 &&
			countStructureRule(L"Q-STRUCTURE-EMPTY-CITE") == 1 && countStructureRule(L"Q-STRUCTURE-EMPTY-SECTION") == 1 &&
			countStructureRule(L"Q-METADATA-BOOK-TITLE") == 1 && countStructureRule(L"Q-METADATA-INVALID-LANG") == 1 &&
			countStructureRule(L"Q-METADATA-EMPTY-AUTHOR") == 1 && countStructureRule(L"Q-METADATA-EMPTY-SEQUENCE") == 1 &&
			countStructureRule(L"Q-METADATA-SEQUENCE-NUMBER") == 1;
		const CString nestingXml = LR"(<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><book-title>Nested</book-title><lang>en</lang><author><nickname>Writer</nickname></author></title-info><section><p>wrong</p></section></description><body><title><p>Main</p></title></body><body><section><p>Auxiliary</p><binary id="nested" content-type="image/png">AQID</binary></section></body></FictionBook>)";
		const Fb2Quality::Report nestingReport = Fb2Quality::Check(nestingXml);
		int nestingCount = 0, missingMainSection = 0, unnamedBody = 0;
		for (const auto& issue : nestingReport.issues) {
			if (issue.code == L"Q-STRUCTURE-NESTING") ++nestingCount;
			if (issue.code == L"Q-STRUCTURE-BODY-SECTION") ++missingMainSection;
			if (issue.code == L"Q-STRUCTURE-UNNAMED-AUX-BODY") ++unnamedBody;
		}
		const bool nestingRules = nestingCount == 2 && missingMainSection == 1 && unnamedBody == 1 && nestingReport.InfoCount() == 1;
		const CString validMetadata = LR"(<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><book-title>Valid</book-title><lang>en-US</lang><author><nickname>Writer</nickname></author><sequence name="Series" number="-1"/></title-info></description><body><section><p>Text</p></section></body></FictionBook>)";
		const Fb2Quality::Report validMetadataReport = Fb2Quality::Check(validMetadata);
		bool validMetadataAccepted = true;
		for (const auto& issue : validMetadataReport.issues) if (issue.code.Left(11) == L"Q-METADATA-") validMetadataAccepted = false;
		const CString imagePlacementsXml = LR"(<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:l="http://www.w3.org/1999/xlink"><description><title-info><author><nickname>Writer</nickname></author><book-title>Images</book-title><annotation><p><image l:href="#annotation-image"/></p></annotation><coverpage><image l:href="#cover-image"/></coverpage><lang>en</lang></title-info></description><body><section><p><image l:href="#body-image"/></p><p><a type="note" l:href="#note-1">note</a></p></section></body><body name="notes"><section id="note-1"><p><image l:href="#note-image"/></p></section></body><binary id="cover-image" content-type="image/png">AQID</binary><binary id="annotation-image" content-type="image/png">AQID</binary><binary id="body-image" content-type="image/png">AQID</binary><binary id="note-image" content-type="image/png">AQID</binary></FictionBook>)";
		const Fb2Quality::Report imagePlacementsReport = Fb2Quality::Check(imagePlacementsXml);
		const bool validImagePlacements = imagePlacementsReport.issues.empty();
		CString largeXml = LR"(<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:xlink="http://www.w3.org/1999/xlink"><description><title-info><book-title>Large</book-title><lang>en</lang><author><nickname>Tester</nickname></author></title-info></description><body>)";
		for (int i = 0; i < 500; ++i) {
			CString section;
			section.Format(L"<section id=\"section-%d\"><p><a xlink:href=\"#section-%d\">link</a></p><image xlink:href=\"#shared-image\"/></section>", i, i);
			largeXml += section;
		}
		for (int i = 0; i < 128; ++i) largeXml += L"<section>";
		largeXml += L"<p>deep content</p>";
		for (int i = 0; i < 128; ++i) largeXml += L"</section>";
		largeXml += L"</body><binary id=\"shared-image\" content-type=\"image/png\">AQID</binary></FictionBook>";
		const ULONGLONG largeStart = ::GetTickCount64();
		const Fb2Quality::Report largeReport = Fb2Quality::Check(largeXml);
		const ULONGLONG largeMs = ::GetTickCount64() - largeStart;
		const bool largeDocument = largeReport.issues.empty() && largeMs < 15000;
		std::atomic_bool cancelRequested{ true };
		const Fb2Quality::Report cancelledReport = Fb2Quality::Check(largeXml, &cancelRequested);
		const CString bodyAtCancel(static_cast<const wchar_t*>(_bstr_t(m_doc->m_body.Document()->body->outerHTML)));
		const bool dirtyAtCancel = m_doc->DocChanged();
		const bool unsafeAtCancel = m_doc->IsSerializationUnsafe();
		const bool progressCancelled = Fb2Quality::ProbeAnalysisCancellation(m_hWnd, largeXml);
		const bool cancellation = cancelledReport.cancelled && cancelledReport.issues.empty() &&
			progressCancelled &&
			bodyAtCancel == CString(static_cast<const wchar_t*>(_bstr_t(m_doc->m_body.Document()->body->outerHTML))) &&
			dirtyAtCancel == m_doc->DocChanged() && unsafeAtCancel == m_doc->IsSerializationUnsafe();
		const CString navigationXml = LR"(<?xml version="1.0"?><FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:l="http://www.w3.org/1999/xlink"><body><section><p>)"
			L"\xD83D\xDE42" LR"(<!-- <a l:href="#false-comment"/> --><![CDATA[<image/>]]><?test fake="<image/>"?></p><p data=">" id="duplicate">one</p><p id="duplicate">two</p><p><a l:href="#missing-ref">one</a></p><p><a l:href="#missing-ref">two</a></p><image/></section></body></FictionBook>)";
		const Fb2Quality::Report navigationReport = Fb2Quality::Check(navigationXml);
		std::vector<const Fb2Quality::Issue*> missingLinks;
		const Fb2Quality::Issue* duplicateId = nullptr;
		const Fb2Quality::Issue* missingImageHref = nullptr;
		for (const auto& issue : navigationReport.issues) {
			if (issue.code == L"Q-LINK-MISSING") missingLinks.push_back(&issue);
			if (issue.code == L"Q-LINK-DUPLICATE-ID") duplicateId = &issue;
			if (issue.code == L"Q-IMAGE-NONLOCAL") missingImageHref = &issue;
		}
		Fb2Quality::SourceRange firstLink, secondLink, idRange, imageRange;
		const bool exactLinks = missingLinks.size() == 2 &&
			Fb2Quality::ResolveSourceRange(*missingLinks[0], navigationXml, firstLink) &&
			Fb2Quality::ResolveSourceRange(*missingLinks[1], navigationXml, secondLink) &&
			firstLink.start < secondLink.start &&
			navigationXml.Mid(firstLink.start, firstLink.end - firstLink.start) == L"l:href=\"#missing-ref\"" &&
			navigationXml.Mid(secondLink.start, secondLink.end - secondLink.start) == L"l:href=\"#missing-ref\"";
		const bool exactId = duplicateId && Fb2Quality::ResolveSourceRange(*duplicateId, navigationXml, idRange) &&
			navigationXml.Mid(idRange.start, idRange.end - idRange.start) == L"id=\"duplicate\"" &&
			idRange.start > navigationXml.Find(L"id=\"duplicate\"");
		const bool missingAttribute = missingImageHref && Fb2Quality::ResolveSourceRange(*missingImageHref, navigationXml, imageRange) &&
			navigationXml.Mid(imageRange.start, imageRange.end - imageRange.start) == L"<image/>";
		CString changedNavigationXml(navigationXml);
		changedNavigationXml.Replace(L"#missing-ref", L"#duplicate");
		Fb2Quality::SourceRange staleRange;
		const bool noStaleJump = missingLinks.size() == 2 && !Fb2Quality::ResolveSourceRange(*missingLinks[1], changedNavigationXml, staleRange);
		const Fb2Quality::Report malformedEndReport = Fb2Quality::Check(L"<FictionBook>");
		Fb2Quality::SourceRange endRange;
		const bool malformedEnd = malformedEndReport.issues.size() == 1 &&
			Fb2Quality::ResolveSourceRange(malformedEndReport.issues[0], L"<FictionBook>", endRange) && endRange.end == 13;
		const bool unicodeOffset = exactLinks && navigationXml.Find(L"\xD83D\xDE42") >= 0 &&
			::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, navigationXml, secondLink.start, NULL, 0, NULL, NULL) > secondLink.start;
		const bool locations = missingLinks.size() == 2 && missingLinks[0]->line == 1 &&
			missingLinks[0]->column > 1 && missingLinks[1]->column > missingLinks[0]->column &&
			missingLinks[0]->category == Fb2Quality::Category::Links;
		bool bodyToSource = false;
		if (snapshot) {
			const Fb2Quality::Report bodyReport = Fb2Quality::Check(snapshotXml);
			for (const auto& issue : bodyReport.issues) {
				if (issue.code != L"Q-BINARY-UNUSED") continue;
				ShowView(SOURCE);
				CString liveSource;
				Fb2Quality::SourceRange sourceRange;
				bodyToSource = m_xml_script_backend.GetSourceText(liveSource) &&
					Fb2Quality::ResolveSourceRange(issue, liveSource, sourceRange) &&
					liveSource.Mid(sourceRange.start, sourceRange.end - sourceRange.start) == L"id=\"quality-image\"";
				if (bodyToSource) {
					const int startByte = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, liveSource, sourceRange.start, NULL, 0, NULL, NULL);
					const int endByte = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, liveSource, sourceRange.end, NULL, 0, NULL, NULL);
					const int totalBytes = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, liveSource, liveSource.GetLength(), NULL, 0, NULL, NULL);
					bodyToSource = endByte > startByte && totalBytes == m_source.SendMessage(SCI_GETLENGTH);
					if (bodyToSource) {
						m_source.SendMessage(SCI_SETSEL, startByte, endByte);
						std::vector<char> selection(static_cast<size_t>(endByte - startByte + 1));
						m_source.SendMessage(SCI_GETSELTEXT, 0, reinterpret_cast<LPARAM>(selection.data()));
						bodyToSource = CStringA(selection.data()) == "id=\"quality-image\"";
					}
				}
				break;
			}
		}
		bool unicodeSelection = false;
		if (unicodeOffset && IsSourceActive()) {
			const int sourceBytes = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, navigationXml, navigationXml.GetLength(), NULL, 0, NULL, NULL);
			std::vector<char> sourceUtf8(static_cast<size_t>(sourceBytes + 1));
			if (sourceBytes > 0 && ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, navigationXml, navigationXml.GetLength(), sourceUtf8.data(), sourceBytes, NULL, NULL) == sourceBytes) {
				sourceUtf8[static_cast<size_t>(sourceBytes)] = '\0';
				m_source.SendMessage(SCI_SETTEXT, 0, reinterpret_cast<LPARAM>(sourceUtf8.data()));
				const int startByte = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, navigationXml, secondLink.start, NULL, 0, NULL, NULL);
				const int endByte = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, navigationXml, secondLink.end, NULL, 0, NULL, NULL);
				if (m_source.SendMessage(SCI_GETLENGTH) == sourceBytes && endByte > startByte) {
					m_source.SendMessage(SCI_SETSEL, startByte, endByte);
					std::vector<char> selection(static_cast<size_t>(endByte - startByte + 1));
					m_source.SendMessage(SCI_GETSELTEXT, 0, reinterpret_cast<LPARAM>(selection.data()));
					unicodeSelection = CStringA(selection.data()) == "l:href=\"#missing-ref\"" &&
						m_source.SendMessage(SCI_GETSELECTIONSTART) == startByte;
				}
			}
		}
		const bool passed = unchanged && snapshotCurrent && snapshotNoteAccepted && failedSnapshotIsolated && subsequentSave && links && binaries && metadata && empty && malformed && xlinkRules && noteGraph && binaryRules && structureRules && validMetadataAccepted && validImagePlacements && largeDocument && cancellation && progressCompletion &&
			exactLinks && exactId && missingAttribute && noStaleJump && malformedEnd && unicodeOffset && bodyToSource && unicodeSelection && locations && reportFormats && reportFiles && reportSaveFailure && dialogLayout && dialogVisual && emptyDialogVisual && openDialogVisual && saveDialogVisual && saveFbdDialogVisual && reportSaveDialogVisual && reportSaveHtmlDialogVisual && qualityToolbar && qualityToolbarVisual && fileMenuLocalized && shiftedPluginMenus && diagnosticPresentation && nestingRules;
		CStringA report;
		report.Format("unchanged=%d\nbody_preserved=%d\ndirty_preserved=%d\nsafety_preserved=%d\nundo_preserved=%d\nbinary_table_preserved=%d\nanalysis_error=%S\nsnapshot_current=%d\nsnapshot_note_href=%d\nsnapshot_note_accepted=%d\nfailed_snapshot_isolated=%d\nsubsequent_save=%d\nlinks=%d\nbinaries=%d\nmetadata=%d\nempty=%d\nmalformed=%d\nxlink_rules=%d\nnote_graph=%d\nbinary_rules=%d\nstructure_rules=%d\nnesting_rules=%d\nvalid_metadata=%d\nvalid_image_placements=%d\nlarge_document=%d\nlarge_ms=%llu\ncancellation=%d\ncancelled_report=%d\nprogress_cancelled=%d\nprogress_completion=%d\nexact_links=%d\nexact_id=%d\nmissing_attribute=%d\nno_stale_jump=%d\nmalformed_end=%d\nmalformed_start=%d\nmalformed_range_end=%d\nunicode_offset=%d\nbody_to_source=%d\nunicode_selection=%d\nlocations=%d\nreport_formats=%d\nreport_files=%d\nreport_save_failure=%d\ndialog_layout=%d\ndialog_probe=%S\ndialog_visual=%d\ndialog_visual_probe=%S\nempty_dialog_visual=%d\nopen_dialog_visual=%d\nsave_dialog_visual=%d\nsave_fbd_dialog_visual=%d\nreport_save_dialog_visual=%d\nreport_save_html_dialog_visual=%d\nquality_toolbar=%d\nquality_toolbar_visual=%d\nfile_menu_localized=%d\ndiagnostic_presentation=%d\nresult=%s\n",
			unchanged, bodyPreserved, dirtyPreserved, safetyPreserved, undoPreserved, binaryTablePreserved,
			static_cast<LPCWSTR>(analysisError), snapshotCurrent, snapshotNoteHref, snapshotNoteAccepted, failedSnapshotIsolated, subsequentSave, links, binaries, metadata, empty, malformed, xlinkRules, noteGraph, binaryRules, structureRules, nestingRules, validMetadataAccepted, validImagePlacements, largeDocument, largeMs, cancellation, cancelledReport.cancelled, progressCancelled, progressCompletion,
			exactLinks, exactId, missingAttribute, noStaleJump, malformedEnd,
			malformedEndReport.issues.empty() ? -99 : malformedEndReport.issues[0].start, endRange.end,
			unicodeOffset, bodyToSource, unicodeSelection, locations, reportFormats, reportFiles, reportSaveFailure, dialogLayout,
			static_cast<LPCWSTR>(dialogProbe), dialogVisual, static_cast<LPCWSTR>(dialogVisualProbe), emptyDialogVisual, openDialogVisual, saveDialogVisual, saveFbdDialogVisual, reportSaveDialogVisual, reportSaveHtmlDialogVisual, qualityToolbar, qualityToolbarVisual, fileMenuLocalized, diagnosticPresentation, passed ? "pass" : "fail");
		report.AppendFormat("fixture_ready=%d\n", fixtureReady);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Close();
		::PostQuitMessage(passed ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"fb2-binary-inspection-runtime"))
	{
		CComBSTR beforeXml;
		MSXML2::IXMLDOMDocument2Ptr beforeDom(m_doc ? m_doc->CreateDOM(m_doc->m_encoding, false) : MSXML2::IXMLDOMDocument2Ptr());
		const bool capturedBefore = beforeDom && SUCCEEDED(beforeDom->get_xml(&beforeXml));
		CString error, warning;
		const bool semantic = ValidateFb2BinarySemantics(m_doc, error, warning);
		BOOL handled = FALSE;
		OnFileValidate(0, ID_FILE_VALIDATE, NULL, handled);
		CComBSTR afterXml;
		MSXML2::IXMLDOMDocument2Ptr afterDom(m_doc ? m_doc->CreateDOM(m_doc->m_encoding, false) : MSXML2::IXMLDOMDocument2Ptr());
		const bool unchanged = capturedBefore && afterDom && SUCCEEDED(afterDom->get_xml(&afterXml)) && wcscmp(beforeXml, afterXml) == 0;
		const bool passed = semantic && !warning.IsEmpty() && unchanged && m_status_state.Validation() == FBEStatusBar::ValidationStatus::Valid;
		CStringA report;
		report.Format("semantic=%d\nwarning=%d\nunchanged=%d\nvalidation=%d\nresult=%s\n", semantic, !warning.IsEmpty(), unchanged,
			m_status_state.Validation() == FBEStatusBar::ValidationStatus::Valid, passed ? "pass" : "fail");
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Close();
		::PostQuitMessage(passed ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"xml-script-com-runtime"))
	{
		CString original;
		const bool read = GetInternalXmlScriptSourceText(original);
		CString script =
			L"var xml=window.external.GetSourceText();"
			L"if(xml.indexOf('XML_API_BEFORE')<0)throw new Error('source');"
			L"if(window.external.ValidateSourceText(xml+'<'))throw new Error('invalid accepted');"
			L"var diagnostic=eval('('+window.external.GetLastSourceDiagnostic()+')');"
			L"if(diagnostic.valid||!diagnostic.message||diagnostic.line<1)throw new Error('diagnostic');"
			L"var diagnosticProbe='quote \" slash \\\\ carriage\\r\\nline\\ttab';"
			L"if(window.external.ValidateSourceText('__FBE_XML_DIAGNOSTIC_ESCAPE_PROBE__'))throw new Error('diagnostic probe accepted');"
			L"var escapedDiagnostic=eval('('+window.external.GetLastSourceDiagnostic()+')');"
			L"if(escapedDiagnostic.valid||escapedDiagnostic.message!==diagnosticProbe||escapedDiagnostic.line!==7||escapedDiagnostic.column!==11)throw new Error('diagnostic escaping');"
			L"if(!window.external.ValidateSourceText(xml))throw new Error('valid rejected');"
			L"var changed=xml.replace('XML_API_BEFORE','XML_API_AFTER \\u0451\\u043b\\u043a\\u0430');"
			L"if(!window.external.ApplySourceText(changed,'\\u041d\\u043e\\u0440\\u043c\\u0430\\u043b\\u0438\\u0437\\u0430\\u0446\\u0438\\u044f XML'))throw new Error(window.external.GetLastSourceDiagnostic());";
		MSHTML::IHTMLWindow2Ptr window(m_doc && m_doc->m_body.Document() ? MSHTML::IHTMLWindow2Ptr(m_doc->m_body.Document()->parentWindow) : MSHTML::IHTMLWindow2Ptr());
		const HRESULT scriptResult = window ? static_cast<HRESULT>(window->execScript(_bstr_t(script), _bstr_t(L"JScript"))) : E_NOINTERFACE;
		CString afterApply;
		const bool applied = SUCCEEDED(scriptResult) && GetInternalXmlScriptSourceText(afterApply) && afterApply.Find(L"XML_API_AFTER") >= 0 && afterApply.Find(L"ёлка") >= 0;
		const bool dirty = applied && m_doc->DocChanged();
		if(applied) { m_doc->m_body.SetFocus(); SendMessage(WM_COMMAND, MAKEWPARAM(ID_EDIT_UNDO, 0), 0); }
		CString afterUndo;
		const bool undone = applied && GetInternalXmlScriptSourceText(afterUndo) && afterUndo.Find(L"XML_API_BEFORE") >= 0;
		if(undone) { m_doc->m_body.SetFocus(); SendMessage(WM_COMMAND, MAKEWPARAM(ID_EDIT_REDO, 0), 0); }
		CString afterRedo;
		const bool redone = undone && GetInternalXmlScriptSourceText(afterRedo) && afterRedo.Find(L"XML_API_AFTER") >= 0;
		const bool treeReady = !_Settings.ViewDocumentTree() || m_document_tree.m_tree.m_tree.GetCount() > 0;
		const bool passed = read && SUCCEEDED(scriptResult) && applied && dirty && undone && redone && treeReady;
		CStringA report;
		report.Format("get=%d\nvalidate=%d\ndiagnostic=%d\ndiagnostic_escape=%d\napply=%d\ndirty=%d\nundo=%d\nredo=%d\ntree=%d\nresult=%s\n",
			read, SUCCEEDED(scriptResult), SUCCEEDED(scriptResult), SUCCEEDED(scriptResult), applied, dirty, undone, redone, treeReady, passed ? "pass" : "fail");
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
		output.Close(); ::PostQuitMessage(passed ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"document-tree-selection-runtime"))
	{
		// The normal UI performs this when the pane is shown.  Exercise the
		// same structure model even when a developer profile hides the pane.
		CTreeView& tree = m_document_tree.m_tree.m_tree;
		tree.SetScriptMode(false);
		m_document_tree.GetDocumentStructure(m_doc->m_body.Document());
		auto countVisible = [&]() -> size_t { size_t count = 0; for(HTREEITEM item = tree.GetRootItem(); item != NULL; item = tree.GetNextVisibleItem(item)) ++count; return count; };
		auto countSelectedVisible = [&]() -> size_t { size_t count = 0; for(HTREEITEM item = tree.GetRootItem(); item != NULL; item = tree.GetNextVisibleItem(item)) if(tree.GetItemState(item, TVIS_SELECTED) & TVIS_SELECTED) ++count; return count; };
		auto click = [&](HTREEITEM item, UINT flags) -> bool
		{
			RECT rect = {}; if(item == NULL || !tree.GetItemRect(item, &rect, TRUE)) return false;
			BOOL handled = FALSE; tree.OnClick(WM_LBUTTONDOWN, flags, MAKELPARAM(rect.left + 1, rect.top + 1), handled); return true;
		};
		HTREEITEM first = tree.GetRootItem();
		HTREEITEM second = first ? tree.GetNextVisibleItem(first) : NULL;
		HTREEITEM third = second ? tree.GetNextVisibleItem(second) : NULL;
		const bool hasItems = first != NULL && second != NULL && third != NULL;
		const bool initial = hasItems && click(first, 0) && click(second, MK_CONTROL) && click(third, MK_CONTROL);
		const bool multiSelectPreserved = initial && countSelectedVisible() == 3 &&
			(tree.GetItemState(first, TVIS_SELECTED) & TVIS_SELECTED) && (tree.GetItemState(second, TVIS_SELECTED) & TVIS_SELECTED) && (tree.GetItemState(third, TVIS_SELECTED) & TVIS_SELECTED);
		const bool removeOne = multiSelectPreserved && click(second, MK_CONTROL) && countSelectedVisible() == 2 &&
			(tree.GetItemState(first, TVIS_SELECTED) & TVIS_SELECTED) && !(tree.GetItemState(second, TVIS_SELECTED) & TVIS_SELECTED) && (tree.GetItemState(third, TVIS_SELECTED) & TVIS_SELECTED);
		tree.SelectAllVisibleItems();
		const size_t visibleCount = countVisible();
		const bool selectAll = visibleCount > 0 && countSelectedVisible() == visibleCount;
		MSHTML::IHTMLElementPtr element(reinterpret_cast<MSHTML::IHTMLElement*>(tree.GetItemData(third)));
		MSHTML::IHTMLElementPtr cursorElement;
		if(element)
		{
			MSHTML::IHTMLElementCollectionPtr paragraphs(MSHTML::IHTMLElement2Ptr(element)->getElementsByTagName(L"P"));
			cursorElement = paragraphs && paragraphs->length ? MSHTML::IHTMLElementPtr(paragraphs->item(_variant_t(0L), _variant_t())) : element;
		}
		if(cursorElement)
		{
			MSHTML::IHTMLElementPtr body(m_doc->m_body.Document() ? MSHTML::IHTMLElementPtr(m_doc->m_body.Document()->body) : MSHTML::IHTMLElementPtr());
			MSHTML::IHTMLTxtRangePtr range(body ? MSHTML::IHTMLTxtRangePtr(MSHTML::IHTMLBodyElementPtr(body)->createTextRange()) : MSHTML::IHTMLTxtRangePtr());
			if(range) { range->moveToElementText(cursorElement); range->collapse(VARIANT_TRUE); range->select(); }
			// Use the same Body-to-tree route as normal caret movement.
			m_document_tree.HighlightItemAtPos(m_doc->m_body.SelectionContainer());
			// The tree stores structural containers, while the caret is usually in
			// a descendant P.  Verify that the resolved structural node itself is
			// still independently tracked when it belongs to the selection.
			m_document_tree.HighlightItemAtPos(element);
		}
		const HTREEITEM current = tree.CurrentStructureItem();
		const bool currentInsideSelection = cursorElement && current != NULL &&
			(tree.GetItemState(current, TVIS_SELECTED) & TVIS_SELECTED) && countSelectedVisible() == visibleCount;
		bool branchIndex = false;
		if (hasItems && currentInsideSelection) {
			MSHTML::IHTMLElementPtr branch(reinterpret_cast<MSHTML::IHTMLElement*>(tree.GetItemData(second)));
			MSHTML::IHTMLDocument2Ptr html = m_doc->m_body.Document();
			MSHTML::IHTMLDocument3Ptr document(html);
			const auto oldCount = tree.GetCount();
			const auto oldFallbacks = tree.StructureLinearFallbackCount();
			CheckError(branch->insertAdjacentHTML(L"beforeEnd", L"<div class='section' id='tree-index-probe'><p>Nested</p></div>"));
			MSHTML::IHTMLElementPtr nested = document->getElementById(L"tree-index-probe");
			m_document_tree.UpdateDocumentStructure(html, MSHTML::IHTMLDOMNodePtr(branch));
			m_document_tree.HighlightItemAtPos(nested);
			const bool inserted = nested && tree.CurrentStructureItem() == tree.GetChildItem(second) &&
				tree.GetCount() == oldCount + 1;
			if (nested) MSHTML::IHTMLDOMNodePtr(nested)->removeNode(VARIANT_TRUE);
			m_document_tree.UpdateDocumentStructure(html, MSHTML::IHTMLDOMNodePtr(branch));
			m_document_tree.HighlightItemAtPos(element);
			branchIndex = inserted && tree.GetCount() == oldCount && tree.CurrentStructureItem() == current &&
				tree.StructureLinearFallbackCount() == oldFallbacks && countSelectedVisible() == visibleCount;
		}
		const bool passed = hasItems && multiSelectPreserved && removeOne && selectAll && currentInsideSelection && branchIndex;
		CStringA report;
		report.Format("multi=%d\nremove_one=%d\nselect_all=%d\ncurrent_in_selection=%d\nbranch_index=%d\ncurrent=%d\nelement=%d\ncursor=%d\nresult=%s\n",
			multiSelectPreserved, removeOne, selectAll, currentInsideSelection, branchIndex, current != NULL, element != NULL, cursorElement != NULL, passed ? "pass" : "fail");
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
		output.Close(); ::PostQuitMessage(passed ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"table-structural"))
	{
		const ULONGLONG start = ::GetTickCount64();
		auto appendStructuralPhase = [&](const char* phase, long gridBuildCalls = -1)
		{
			MSHTML::IHTMLElementPtr body(m_doc->m_body.Document() ? MSHTML::IHTMLElementPtr(m_doc->m_body.Document()->body) : MSHTML::IHTMLElementPtr());
			MSHTML::IHTMLElementCollectionPtr tables(body ? MSHTML::IHTMLElementCollectionPtr(MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(L"TABLE")) : MSHTML::IHTMLElementCollectionPtr());
			MSHTML::IHTMLElementCollectionPtr rows(body ? MSHTML::IHTMLElementCollectionPtr(MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(L"TR")) : MSHTML::IHTMLElementCollectionPtr());
			MSHTML::IHTMLElementCollectionPtr td(body ? MSHTML::IHTMLElementCollectionPtr(MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(L"TD")) : MSHTML::IHTMLElementCollectionPtr());
			MSHTML::IHTMLElementCollectionPtr th(body ? MSHTML::IHTMLElementCollectionPtr(MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(L"TH")) : MSHTML::IHTMLElementCollectionPtr());
			bool caretAttached = false;
			try { if (strncmp(phase, "delete-table-", 13) == 0) {
				MSHTML::IHTMLTxtRangePtr range(m_doc->m_body.Document()->selection->createRange());
				for (MSHTML::IHTMLElementPtr current(range ? range->parentElement() : MSHTML::IHTMLElementPtr()); current; current = current->parentElement)
					if (current == body) { caretAttached = true; break; }
			} } catch (_com_error&) {}
			CStringA row;
			row.Format("%s\t%I64u\t%ld\t%ld\t%ld\t%ld\t%ld\t%s\t%d\t%d\r\n", phase, ::GetTickCount64() - start,
				tables ? tables->length : 0, rows ? rows->length : 0, td ? td->length : 0, th ? th->length : 0, gridBuildCalls, (LPCSTR)m_doc->m_body.TableStructuralSnapshot(), strncmp(phase, "delete-table-", 13) == 0 && m_doc->DocChanged(), caretAttached);
			DWORD written = 0; output.Write(row, static_cast<DWORD>(row.GetLength()), &written); output.Flush();
		};
		auto selectFirstCell = [&]() -> bool
		{
			MSHTML::IHTMLElementPtr body(m_doc->m_body.Document() ? MSHTML::IHTMLElementPtr(m_doc->m_body.Document()->body) : MSHTML::IHTMLElementPtr());
			MSHTML::IHTMLElementCollectionPtr cells(body ? MSHTML::IHTMLElementCollectionPtr(MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(L"TD")) : MSHTML::IHTMLElementCollectionPtr());
			MSHTML::IHTMLElementPtr cell(cells && cells->length ? MSHTML::IHTMLElementPtr(cells->item(_variant_t(0L), _variant_t())) : MSHTML::IHTMLElementPtr());
			if (!cell) { cells = body ? MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(L"TH") : MSHTML::IHTMLElementCollectionPtr(); cell = cells && cells->length ? MSHTML::IHTMLElementPtr(cells->item(_variant_t(0L), _variant_t())) : MSHTML::IHTMLElementPtr(); }
			if (!cell) return false;
			MSHTML::IHTMLTxtRangePtr range(MSHTML::IHTMLBodyElementPtr(body)->createTextRange());
			range->moveToElementText(cell); range->collapse(VARIANT_TRUE); range->select(); return true;
		};
		auto selectFirstTwoCells = [&](bool headers) -> bool
		{
			MSHTML::IHTMLElementPtr body(m_doc->m_body.Document() ? MSHTML::IHTMLElementPtr(m_doc->m_body.Document()->body) : MSHTML::IHTMLElementPtr());
			MSHTML::IHTMLElementCollectionPtr cells(body ? MSHTML::IHTMLElementCollectionPtr(MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(headers ? L"TH" : L"TD")) : MSHTML::IHTMLElementCollectionPtr());
			if (!cells || cells->length < 2) cells = body ? MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(headers ? L"TD" : L"TH") : MSHTML::IHTMLElementCollectionPtr();
			if (!cells || cells->length < 2) return false;
			MSHTML::IHTMLElementPtr first(cells->item(_variant_t(0L), _variant_t())), last(cells->item(_variant_t(1L), _variant_t()));
			MSHTML::IHTMLTxtRangePtr range(MSHTML::IHTMLBodyElementPtr(body)->createTextRange()), end(MSHTML::IHTMLBodyElementPtr(body)->createTextRange());
			 range->moveToElementText(first); end->moveToElementText(last); range->setEndPoint(L"EndToEnd", end); range->select(); return true;
		};
		auto selectConfiguredCells = [&](bool bulk, bool headers) -> bool
		{
			wchar_t target[64] = {};
			const DWORD length = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_TABLE_TARGET", target, _countof(target));
			if (!length || length >= _countof(target)) return bulk ? selectFirstTwoCells(headers) : selectFirstCell();
			long firstRow = -1, firstColumn = -1, lastRow = -1, lastColumn = -1;
			if (swscanf_s(target, L"%ld,%ld:%ld,%ld", &firstRow, &firstColumn, &lastRow, &lastColumn) != 4) {
				if (swscanf_s(target, L"%ld,%ld", &firstRow, &firstColumn) != 2) return false;
				lastRow = firstRow; lastColumn = firstColumn;
			}
			return m_doc->m_body.SelectTableLogicalRangeForTest(firstRow, firstColumn, lastRow, lastColumn);
		};
		auto applyConfiguredRuntimeCellStyle = [&]() -> bool
		{
			wchar_t cssText[256] = {};
			const DWORD length = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_TABLE_RUNTIME_STYLE", cssText, _countof(cssText));
			if (!length) return true;
			if (length >= _countof(cssText)) return false;
			MSHTML::IHTMLElementPtr cell(m_doc->m_body.SelectionStructTableCon());
			MSHTML::IHTMLStylePtr style(cell ? MSHTML::IHTMLStylePtr(cell->style) : MSHTML::IHTMLStylePtr());
			if (!style) return false;
			style->cssText = cssText;
			return true;
		};
		typedef LRESULT (CFBEView::*TableHandler)(WORD, WORD, HWND, BOOL&);
		struct Operation { const char* name; UINT command; TableHandler handler; bool bulk, selectHeaders; };
		const Operation operations[] = {
			{ "delete-table", ID_TABLE_DELETE_TABLE, &CFBEView::OnTableDeleteTable, false, false },
			{ "toggle-header", ID_TABLE_TOGGLE_HEADER_CELL, &CFBEView::OnTableToggleHeaderCell, false, false }, { "insert-row-above", ID_TABLE_INSERT_ROW_ABOVE, &CFBEView::OnTableInsertRowAbove, false, false },
			{ "insert-row-below", ID_TABLE_INSERT_ROW_BELOW, &CFBEView::OnTableInsertRowBelow, false, false }, { "delete-row", ID_TABLE_DELETE_ROW, &CFBEView::OnTableDeleteRow, false, false },
			{ "insert-column-left", ID_TABLE_INSERT_COLUMN_LEFT, &CFBEView::OnTableInsertColumnLeft, false, false }, { "insert-column-right", ID_TABLE_INSERT_COLUMN_RIGHT, &CFBEView::OnTableInsertColumnRight, false, false },
			{ "delete-column", ID_TABLE_DELETE_COLUMN, &CFBEView::OnTableDeleteColumn, false, false }, { "make-header", ID_TABLE_MAKE_HEADER_CELLS, &CFBEView::OnTableMakeHeaderCells, true, false },
			{ "make-normal", ID_TABLE_MAKE_NORMAL_CELLS, &CFBEView::OnTableMakeNormalCells, true, true }
		};
		wchar_t routeThroughFrame[4] = {};
		const bool useCommandRoute = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_TABLE_ROUTE", routeThroughFrame, _countof(routeThroughFrame)) == 1 && routeThroughFrame[0] == L'1';
		auto invokeOperation = [&](const Operation& operation, BOOL& handled) -> bool
		{
			wchar_t target[64] = {};
			const DWORD targetLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_TABLE_TARGET", target, _countof(target));
			long row = -1, column = -1;
			if (targetLength && targetLength < _countof(target) && strcmp(operation.name, "delete-column") == 0 &&
				swscanf_s(target, L"%ld,%ld", &row, &column) == 2 && column >= 0) {
				return m_doc->m_body.DeleteTableLogicalColumnForTest(column);
			}
			if(useCommandRoute)
			{
				m_doc->m_body.SetFocus();
				::SendMessage(m_hWnd, WM_COMMAND, MAKEWPARAM(operation.command, 0), 0);
				return true;
			}
			(m_doc->m_body.*operation.handler)(0, 0, m_doc->m_body, handled);
			return true;
		};
		CStringA header("phase\telapsed_ms\ttable_count\ttr_count\ttd_count\tth_count\tgrid_build_calls\tgrid_signature\tdirty\tcaret_attached\r\n");
		DWORD written = 0; output.Write(header, static_cast<DWORD>(header.GetLength()), &written); output.Flush();
		for (size_t index = 0; index < _countof(operations); ++index)
		{
			wchar_t requestedOperation[64] = {};
			const DWORD requestedOperationLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_TABLE_OPERATION", requestedOperation, _countof(requestedOperation));
			if (!requestedOperationLength && strcmp(operations[index].name, "delete-table") == 0) continue;
			if (requestedOperationLength && (requestedOperationLength >= _countof(requestedOperation) || _stricmp((LPCSTR)CStringA(requestedOperation), operations[index].name) != 0)) continue;
			if (!selectConfiguredCells(operations[index].bulk, operations[index].selectHeaders) || !applyConfiguredRuntimeCellStyle()) { output.Close(); ::PostQuitMessage(1); return 0; }
			CStringA phase; phase.Format("%s-before", operations[index].name); appendStructuralPhase(phase);
			CFBEView::ResetTableGridBuildCountForTest();
			BOOL handled = FALSE; if (!invokeOperation(operations[index], handled)) { output.Close(); ::PostQuitMessage(1); return 0; }
			const long gridBuildCalls = CFBEView::TableGridBuildCountForTest();
			phase.Format("%s-after", operations[index].name); appendStructuralPhase(phase, gridBuildCalls);
			wchar_t secondOperation[64] = {};
			const DWORD secondOperationLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_TABLE_SECOND_OPERATION", secondOperation, _countof(secondOperation));
			if (secondOperationLength && secondOperationLength < _countof(secondOperation)) {
				for (size_t secondIndex = 0; secondIndex < _countof(operations); ++secondIndex) {
					if (_stricmp((LPCSTR)CStringA(secondOperation), operations[secondIndex].name) != 0) continue;
					if (!selectConfiguredCells(operations[secondIndex].bulk, operations[secondIndex].selectHeaders)) { output.Close(); ::PostQuitMessage(1); return 0; }
					phase.Format("%s-second-before", operations[secondIndex].name); appendStructuralPhase(phase);
					CFBEView::ResetTableGridBuildCountForTest();
					if (!invokeOperation(operations[secondIndex], handled)) { output.Close(); ::PostQuitMessage(1); return 0; }
					phase.Format("%s-second-after", operations[secondIndex].name); appendStructuralPhase(phase, CFBEView::TableGridBuildCountForTest());
					break;
				}
			}
			m_doc->m_body.OnUndo(0, 0, m_doc->m_body, handled);
			phase.Format("%s-undo", operations[index].name); appendStructuralPhase(phase);
			m_doc->m_body.OnRedo(0, 0, m_doc->m_body, handled);
			phase.Format("%s-redo", operations[index].name); appendStructuralPhase(phase);
		}
		if (!m_doc->Save()) { appendStructuralPhase("save-failed;phase=save;operation=Save;actual_hresult=unavailable;symbolic_hresult=unavailable"); output.Close(); ::PostQuitMessage(1); return 0; }
		appendStructuralPhase("save-complete"); output.Close(); PostMessage(WM_CLOSE); return 0;
	}
	if (IsFbeTestScenario(L"table-attributes"))
	{
		MSHTML::IHTMLElementPtr body(m_doc->m_body.Document() ? MSHTML::IHTMLElementPtr(m_doc->m_body.Document()->body) : MSHTML::IHTMLElementPtr());
		MSHTML::IHTMLElementCollectionPtr cells(body ? MSHTML::IHTMLElementCollectionPtr(MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(L"TD")) : MSHTML::IHTMLElementCollectionPtr());
		MSHTML::IHTMLElementPtr cell(cells && cells->length ? MSHTML::IHTMLElementPtr(cells->item(_variant_t(0L), _variant_t())) : MSHTML::IHTMLElementPtr());
		if (!cell || !m_doc->m_body.SelectTableLogicalRangeForTest(0, 0, 0, 0)) { output.Close(); ::PostQuitMessage(1); return 0; }
		auto attribute = [&](const wchar_t* name)
		{
			const _variant_t value(cell->getAttribute(name, 2));
			if (V_VT(&value) == VT_BSTR) return CString(V_BSTR(&value));
			if (V_VT(&value) == VT_I4) { CString number; number.Format(L"%ld", V_I4(&value)); return number; }
			return CString();
		};
		auto append = [&](const char* phase)
		{
			CStringA row;
			row.Format("%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\r\n", phase,
				(LPCSTR)CStringA(attribute(L"colspan")), (LPCSTR)CStringA(attribute(L"fbcolspan")),
				(LPCSTR)CStringA(attribute(L"rowspan")), (LPCSTR)CStringA(attribute(L"fbrowspan")),
				(LPCSTR)CStringA(attribute(L"align")), (LPCSTR)CStringA(attribute(L"fbalign")),
				(LPCSTR)CStringA(attribute(L"valign")), (LPCSTR)CStringA(attribute(L"fbvalign")));
			DWORD written = 0; output.Write(row, static_cast<DWORD>(row.GetLength()), &written); output.Flush();
		};
		auto apply = [&](WORD id, const CString& value)
		{
			TableAttributeState state = m_contextAttributeBars.GetTableState();
			switch (id) { case IDC_COLSPAN: state.colspan = value; break; case IDC_ROWSPAN: state.rowspan = value; break; case IDC_ALIGN: state.align = value; break; case IDC_VALIGN: state.valign = value; break; }
			m_contextAttributeBars.SetTableState(state); BOOL handled = FALSE; OnCbEdChange(0, id, NULL, handled);
		};
		CStringA header("phase\tcolspan\tfbcolspan\trowspan\tfbrowspan\talign\tfbalign\tvalign\tfbvalign\r\n"); DWORD written = 0; output.Write(header, static_cast<DWORD>(header.GetLength()), &written);
		wchar_t reopen[4] = {};
		if (::GetEnvironmentVariable(L"FBE_NEXT_TEST_TABLE_ATTRIBUTES_REOPEN", reopen, _countof(reopen)) == 1 && reopen[0] == L'1') { append("reopen"); output.Close(); PostMessage(WM_CLOSE); return 0; }
		struct Change { const char* name; WORD id; const wchar_t* value; };
		const Change changes[] = { { "colspan", IDC_COLSPAN, L"2" }, { "rowspan", IDC_ROWSPAN, L"2" }, { "align", IDC_ALIGN, L"center" }, { "valign", IDC_VALIGN, L"bottom" }, { "align-clear", IDC_ALIGN, L"" } };
		for (const Change& change : changes) {
			append(CStringA(change.name) + "-before"); apply(change.id, change.value); append(CStringA(change.name) + "-after");
			BOOL handled = FALSE; m_doc->m_body.OnUndo(0, 0, m_doc->m_body, handled); append(CStringA(change.name) + "-undo");
			m_doc->m_body.OnRedo(0, 0, m_doc->m_body, handled); append(CStringA(change.name) + "-redo");
		}
		if (!m_doc->Save()) { output.Close(); ::PostQuitMessage(1); return 0; }
		append("save-complete"); output.Close(); PostMessage(WM_CLOSE); return 0;
	}
	if (IsFbeTestScenario(L"table-tab"))
	{
		MSHTML::IHTMLElementPtr body(m_doc->m_body.Document() ? MSHTML::IHTMLElementPtr(m_doc->m_body.Document()->body) : MSHTML::IHTMLElementPtr());
		MSHTML::IHTMLElementCollectionPtr tables(body ? MSHTML::IHTMLElementCollectionPtr(MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(L"TABLE")) : MSHTML::IHTMLElementCollectionPtr());
		MSHTML::IHTMLElementPtr table(tables && tables->length ? MSHTML::IHTMLElementPtr(tables->item(_variant_t(0L), _variant_t())) : MSHTML::IHTMLElementPtr());
		std::vector<MSHTML::IHTMLElementPtr> cells; FbeTable::GetCells(table, cells);
		if (!table || cells.empty()) { output.Close(); ::PostQuitMessage(1); return 0; }
		auto select = [&](const MSHTML::IHTMLElementPtr& item) { MSHTML::IHTMLTxtRangePtr range(MSHTML::IHTMLBodyElementPtr(body)->createTextRange()); range->moveToElementText(item); range->collapse(VARIANT_TRUE); range->select(); };
		auto selectedPosition = [&]() { FbeTable::Grid grid; const MSHTML::IHTMLElementPtr selected(m_doc->m_body.SelectionStructTableCon()); const long index = FbeTable::BuildGrid(table, grid) ? FbeTable::FindCell(grid, selected) : -1; CStringA result; if (index >= 0) result.Format("%ld,%ld", grid.cells[index].sourceRow, grid.cells[index].startColumn); return result; };
		CStringA before(m_doc->m_body.TableStructuralSnapshot()); select(cells.back()); const bool forward = m_doc->m_body.MoveTableCell(false); CStringA after(m_doc->m_body.TableStructuralSnapshot()), forwardPosition(selectedPosition());
		FbeTable::GetCells(table, cells); select(cells.front()); const CStringA reverseBefore(m_doc->m_body.TableStructuralSnapshot()); const bool reverse = m_doc->m_body.MoveTableCell(true); const CStringA reverseAfter(m_doc->m_body.TableStructuralSnapshot()), reversePosition(selectedPosition());
		CStringA header("direction\tok\tposition\tbefore\tafter\r\n"), row; DWORD written = 0; output.Write(header, static_cast<DWORD>(header.GetLength()), &written);
		row.Format("forward\t%d\t%s\t%s\t%s\r\nreverse\t%d\t%s\t%s\t%s\r\n", forward ? 1 : 0, (LPCSTR)forwardPosition, (LPCSTR)before, (LPCSTR)after, reverse ? 1 : 0, (LPCSTR)reversePosition, (LPCSTR)reverseBefore, (LPCSTR)reverseAfter); output.Write(row, static_cast<DWORD>(row.GetLength()), &written); output.Close(); PostMessage(WM_CLOSE); return 0;
	}
	if (IsFbeTestScenario(L"table-delete-guard"))
	{
		if (!m_doc->m_body.SelectTableLogicalRangeForTest(0, 0, 0, 0)) { output.Close(); ::PostQuitMessage(1); return 0; }
		BOOL handled = FALSE; const CStringA before(m_doc->m_body.TableStructuralSnapshot());
		m_doc->m_body.OnTableDeleteRow(0, 0, m_doc->m_body, handled); const CStringA rowAfter(m_doc->m_body.TableStructuralSnapshot());
		m_doc->m_body.OnTableDeleteColumn(0, 0, m_doc->m_body, handled); const CStringA columnAfter(m_doc->m_body.TableStructuralSnapshot());
		CStringA header("phase\tsnapshot\r\n"), row; DWORD written = 0; output.Write(header, static_cast<DWORD>(header.GetLength()), &written);
		row.Format("before\t%s\r\nrow-after\t%s\r\ncolumn-after\t%s\r\n", (LPCSTR)before, (LPCSTR)rowAfter, (LPCSTR)columnAfter); output.Write(row, static_cast<DWORD>(row.GetLength()), &written); output.Close(); PostMessage(WM_CLOSE); return 0;
	}
	if (IsFbeTestScenario(L"image-undo-probe"))
	{
		const ULONGLONG start = ::GetTickCount64();
		auto appendProbePhase = [&](const char* phase)
		{
			CStringA row;
			row.Format("%s\t%I64u\r\n", phase, ::GetTickCount64() - start);
			DWORD written = 0; output.Write(row, static_cast<DWORD>(row.GetLength()), &written); output.Flush();
		};
		CStringA header("phase\telapsed_ms\r\n");
		DWORD written = 0; output.Write(header, static_cast<DWORD>(header.GetLength()), &written); output.Flush();
		wchar_t probeName[64] = {};
		const DWORD probeLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_IMAGE_PROBE", probeName, _countof(probeName));
		if (!probeLength || probeLength >= _countof(probeName)) { appendProbePhase("probe-failed;reason=name"); output.Close(); ::PostQuitMessage(1); return 0; }
		wchar_t imagePath[MAX_PATH] = {};
		const DWORD imagePathLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_IMAGE_PATH", imagePath, _countof(imagePath));
		if (imagePathLength == 0 || imagePathLength >= _countof(imagePath) || ::GetFileAttributes(imagePath) == INVALID_FILE_ATTRIBUTES)
		{
			appendProbePhase("probe-failed;reason=image-path"); output.Close(); ::PostQuitMessage(1); return 0;
		}
		appendProbePhase("open-complete");
		MSHTML::IHTMLBodyElementPtr body(m_doc->m_body.Document() ? MSHTML::IHTMLBodyElementPtr(m_doc->m_body.Document()->body) : MSHTML::IHTMLBodyElementPtr());
		MSHTML::IHTMLElementCollectionPtr paragraphs(body ? MSHTML::IHTMLElementCollectionPtr(MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(L"P")) : MSHTML::IHTMLElementCollectionPtr());
		MSHTML::IHTMLElementPtr paragraph, section;
		for (long paragraphIndex = 0; paragraphs && paragraphIndex < paragraphs->length && !paragraph; ++paragraphIndex)
		{
			MSHTML::IHTMLElementPtr candidate(paragraphs->item(_variant_t(paragraphIndex), _variant_t()));
			for (MSHTML::IHTMLElementPtr ancestor(candidate); ancestor; ancestor = ancestor->parentElement)
			{
				const _bstr_t tagName(ancestor->tagName), className(ancestor->className);
				const wchar_t* const tagText = tagName;
				const wchar_t* const classText = className;
				if (tagText && classText && _wcsicmp(tagText, L"DIV") == 0 && _wcsicmp(classText, L"section") == 0) { paragraph = candidate; section = ancestor; break; }
			}
		}
		CComDispatchDriver script(m_doc->m_body.Script());
		if (!body || !paragraph || !section || !script) { appendProbePhase("probe-failed;reason=document"); output.Close(); ::PostQuitMessage(1); return 0; }
		auto refreshSection = [&]() -> bool
		{
			body = m_doc->m_body.Document() ? MSHTML::IHTMLBodyElementPtr(m_doc->m_body.Document()->body) : MSHTML::IHTMLBodyElementPtr();
			section = NULL;
			MSHTML::IHTMLElementCollectionPtr divs(body ? MSHTML::IHTMLElementCollectionPtr(MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(L"DIV")) : MSHTML::IHTMLElementCollectionPtr());
			for (long index = 0; divs && index < divs->length; ++index)
			{
				MSHTML::IHTMLElementPtr candidate(divs->item(_variant_t(index), _variant_t()));
				if (candidate && _wcsicmp(static_cast<const wchar_t*>(_bstr_t(candidate->className)), L"section") == 0) { section = candidate; break; }
			}
			return body && section;
		};
		auto snapshotSection = [&](CString& outerHtml, CString& childOrder) -> bool
		{
			outerHtml.Empty(); childOrder.Empty();
			if (!section) return false;
			outerHtml = static_cast<const wchar_t*>(_bstr_t(section->outerHTML));
			for (MSHTML::IHTMLDOMNodePtr node(MSHTML::IHTMLDOMNodePtr(section)->firstChild); node; node = node->nextSibling)
			{
				if (!childOrder.IsEmpty()) childOrder += L"|";
				if (node->nodeType != NODE_ELEMENT) { CString item; item.Format(L"#node%ld", node->nodeType); childOrder += item; continue; }
				MSHTML::IHTMLElementPtr element(node);
				const _bstr_t tag(element ? element->tagName : L""), id(element ? element->id : L""), className(element ? element->className : L"");
				CString item; item.Format(L"%s#%s.%s", static_cast<const wchar_t*>(tag), static_cast<const wchar_t*>(id), static_cast<const wchar_t*>(className)); childOrder += item;
			}
			return true;
		};
		auto appendSectionSnapshot = [&](const char* name, const CString& outerHtml, const CString& childOrder)
		{
			ULONGLONG hash = 1469598103934665603ULL;
			for (int index = 0; index < outerHtml.GetLength(); ++index) { hash ^= static_cast<unsigned short>(outerHtml[index]); hash *= 1099511628211ULL; }
			CStringA phase; phase.Format("%s;outerhtml-length=%d;outerhtml-fnv64=%I64X;child-order=%S", name, outerHtml.GetLength(), hash, static_cast<const wchar_t*>(childOrder)); appendProbePhase(phase);
		};
		wchar_t undoRedoCyclesText[8] = {};
		const DWORD undoRedoCyclesLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_IMAGE_UNDO_REDO_CYCLES", undoRedoCyclesText, _countof(undoRedoCyclesText));
		const int undoRedoCycles = undoRedoCyclesLength && undoRedoCyclesLength < _countof(undoRedoCyclesText) ? _wtoi(undoRedoCyclesText) : 5;
		if (undoRedoCycles != 0 && undoRedoCycles != 1 && undoRedoCycles != 2 && undoRedoCycles != 5) { appendProbePhase("probe-failed;reason=undo-redo-cycles"); output.Close(); ::PostQuitMessage(1); return 0; }
		auto selectParagraphPosition = [&](const CString& position) -> bool
		{
			MSHTML::IHTMLTxtRangePtr range(body->createTextRange());
			if (!range) return false;
			range->moveToElementText(paragraph);
			if (position == L"end") range->collapse(VARIANT_FALSE);
			else { range->collapse(VARIANT_TRUE); if (position == L"middle") range->move(L"character", 3); else if (range->move(L"character", 1) == 1) range->move(L"character", -1); }
			range->select(); return true;
		};
		auto addBinary = [&](bool fillCoverList, _variant_t& binaryId) -> HRESULT
		{
			_variant_t data;
			HRESULT hr = U::LoadFile(imagePath, &data);
			if (FAILED(hr)) return hr;
			_variant_t args[4];
			args[0] = data;
			args[1] = L"image/jpeg";
			args[2] = L"undo-probe-binary";
			args[3] = L"";
			hr = script.InvokeN(L"apiAddBinary", args, 4, &binaryId);
			if (SUCCEEDED(hr) && fillCoverList) hr = script.Invoke0(L"FillCoverList");
			return hr;
		};
		auto blockImageCountFor = [&](MSHTML::IHTMLBodyElementPtr targetBody) -> long
		{
			long count = 0;
			MSHTML::IHTMLElementCollectionPtr divs(targetBody ? MSHTML::IHTMLElementCollectionPtr(MSHTML::IHTMLElement2Ptr(targetBody)->getElementsByTagName(L"DIV")) : MSHTML::IHTMLElementCollectionPtr());
			for (long index = 0; divs && index < divs->length; ++index)
			{
				MSHTML::IHTMLElementPtr div(divs->item(_variant_t(index), _variant_t()));
				if (div && _wcsicmp(static_cast<const wchar_t*>(_bstr_t(div->className)), L"image") == 0) ++count;
			}
			return count;
		};
		auto blockImageCount = [&]() -> long { return blockImageCountFor(body); };
		const CString probe(probeName);
		MSHTML::IHTMLBodyElementPtr cachedBody;
		HRESULT hr = S_OK;
		_variant_t binaryId;
		if (probe == L"binary" || probe == L"binary-fill")
		{
			appendProbePhase("api-add-binary-start");
			hr = addBinary(probe == L"binary-fill", binaryId);
			if (FAILED(hr)) { appendProbePhase("probe-failed;phase=api-add-binary"); output.Close(); ::PostQuitMessage(1); return 0; }
			appendProbePhase(probe == L"binary-fill" ? "fill-cover-list-complete" : "api-add-binary-complete");
		}
		else if (probe == L"image" || probe == L"image-inline" || probe == L"image-start" || probe == L"image-end" || probe == L"image-middle" || probe == L"image-hold-start" || probe == L"image-clear-start" || probe == L"image-discard-start" || probe == L"image-inspect-release-start")
		{
			wchar_t existingId[256] = {};
			const DWORD existingIdLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_IMAGE_BINARY_ID", existingId, _countof(existingId));
			const CString position = probe == L"image-end" ? L"end" : (probe == L"image-middle" ? L"middle" : L"start");
			if (!existingIdLength || existingIdLength >= _countof(existingId) || !selectParagraphPosition(position)) { appendProbePhase("probe-failed;reason=existing-binary-or-selection"); output.Close(); ::PostQuitMessage(1); return 0; }
			_variant_t check(false), inserted, id(existingId);
			appendProbePhase("image-insert-start");
			if (probe == L"image-discard-start") hr = script.Invoke2(L"InsImage", &check, &id, NULL);
			else hr = script.Invoke2(probe == L"image-inline" ? L"InsInlineImage" : L"InsImage", &check, &id, &inserted);
			if (FAILED(hr)) { appendProbePhase("probe-failed;phase=image-insert"); output.Close(); ::PostQuitMessage(1); return 0; }
			if (probe == L"image-clear-start") { inserted.Clear(); appendProbePhase("image-result-cleared"); }
			else if (probe == L"image-inspect-release-start")
			{
				MSHTML::IHTMLElementPtr returned(V_VT(&inserted) == VT_DISPATCH ? V_DISPATCH(&inserted) : NULL);
				const bool valid = returned && _wcsicmp(static_cast<const wchar_t*>(_bstr_t(returned->tagName)), L"DIV") == 0 && _wcsicmp(static_cast<const wchar_t*>(_bstr_t(returned->className)), L"image") == 0;
				returned = NULL; inserted.Clear();
				if (!valid) { appendProbePhase("probe-failed;phase=image-result-inspect"); output.Close(); ::PostQuitMessage(1); return 0; }
				appendProbePhase("image-result-inspected-and-released");
			}
			else if (probe == L"image-hold-start") appendProbePhase("image-result-held");
			else if (probe == L"image-discard-start") appendProbePhase("image-result-discarded");
			appendProbePhase("image-insert-complete");
		}
		else if (probe == L"call-insimage-empty")
		{
			if (!selectParagraphPosition(L"start")) { appendProbePhase("probe-failed;reason=selection"); output.Close(); ::PostQuitMessage(1); return 0; }
			appendProbePhase("call-insimage-empty-start");
			{
				MSHTML::IHTMLDOMNodePtr returned(m_doc->m_body.Call(L"InsImage"));
				if (!returned) { appendProbePhase("probe-failed;phase=call-insimage-empty"); output.Close(); ::PostQuitMessage(1); return 0; }
			}
			appendProbePhase("call-insimage-empty-return-released");
			appendProbePhase("image-insert-complete");
		}
		else if (probe == L"body-cache-cached" || probe == L"body-cache-fresh" || probe == L"body-cache-production-undo")
		{
			if (!selectParagraphPosition(L"start")) { appendProbePhase("probe-failed;reason=selection"); output.Close(); ::PostQuitMessage(1); return 0; }
			cachedBody = body;
			MSHTML::IHTMLWindow2Ptr window(m_doc->m_body.Document()->parentWindow);
			const wchar_t* exactInsert = L"function FbeBodyCacheProbe(){var rng=document.selection.createRange(),p=rng.parentElement();while(p&&p.tagName!='P')p=p.parentElement;if(!p)throw new Error('paragraph');window.external.BeginUndoUnit(document,'insert image');p.insertAdjacentHTML('beforeBegin',\"<DIV contentEditable='false' class='image' href='#existing-image'></DIV>\");window.external.EndUndoUnit(document);}";
			appendProbePhase("body-cache-insert-start");
			hr = window ? static_cast<HRESULT>(window->execScript(_bstr_t(exactInsert), _bstr_t(L"JScript"))) : E_NOINTERFACE;
			if (SUCCEEDED(hr)) hr = script.Invoke0(L"FbeBodyCacheProbe");
			if (FAILED(hr)) { appendProbePhase("probe-failed;phase=body-cache-insert"); output.Close(); ::PostQuitMessage(1); return 0; }
			appendProbePhase("body-cache-insert-complete");
		}
		else if (probe.Left(14) == L"fbe285-bisect-")
		{
			if (!selectParagraphPosition(L"start")) { appendProbePhase("probe-failed;reason=selection"); output.Close(); ::PostQuitMessage(1); return 0; }
			MSHTML::IHTMLWindow2Ptr window(m_doc->m_body.Document()->parentWindow);
			if (!window) { appendProbePhase("probe-failed;reason=window"); output.Close(); ::PostQuitMessage(1); return 0; }
			const bool normalize = probe != L"fbe285-bisect-no-normalize" && probe != L"fbe285-bisect-no-whole-no-normalize" && probe != L"fbe285-bisect-compile-label-unconditional" && probe != L"fbe285-bisect-minimal";
			const bool useWhole = probe != L"fbe285-bisect-no-whole" && probe != L"fbe285-bisect-no-whole-no-normalize" && probe != L"fbe285-bisect-no-whole-unconditional" && probe != L"fbe285-bisect-no-whole-if-true" && probe != L"fbe285-bisect-compile-label-unconditional" && probe != L"fbe285-bisect-minimal";
			const bool moveToElement = useWhole && probe != L"fbe285-bisect-no-move-to-element";
			const bool duplicate = moveToElement && probe != L"fbe285-bisect-no-duplicate";
			const bool setEndPoint = duplicate && probe != L"fbe285-bisect-no-set-endpoint";
			const bool readText = setEndPoint && probe != L"fbe285-bisect-no-text-read";
			CStringW algorithm;
			if (probe == L"fbe285-bisect-compile-exact")
			{
				algorithm = L"var rng=document.selection.createRange(),p=rng.parentElement();while(p&&p.tagName!='P')p=p.parentElement;if(!p)throw new Error('paragraph');window.external.BeginUndoUnit(document,'compile probe');p.insertAdjacentHTML('beforeBegin',\"<DIV contentEditable='false' class='image' href='#existing-image'></DIV>\");window.external.EndUndoUnit(document);";
			}
			else
			{
				algorithm = L"var rng=document.selection.createRange();";
				if (normalize) algorithm += L"if(rng.compareEndPoints('StartToEnd',rng)!=0){rng.collapse(true);if(rng.move('character',1)==1)rng.move('character',-1);}";
				algorithm += L"var pp=rng.parentElement();while(pp&&pp.tagName!='P')pp=pp.parentElement;if(!pp)throw new Error('paragraph');";
			if (useWhole) algorithm += L"var whole=document.body.createTextRange();";
			if (moveToElement) algorithm += L"whole.moveToElementText(pp);";
			if (duplicate) algorithm += L"var left=whole.duplicate(),right=whole.duplicate();";
			if (setEndPoint) algorithm += L"left.setEndPoint('EndToStart',rng);right.setEndPoint('StartToEnd',rng);";
			if (readText) algorithm += L"var atStart=(left.text==null||left.text=='');";
			else if (probe != L"fbe285-bisect-minimal") algorithm += L"var atStart=true;";
			algorithm += (probe == L"fbe285-bisect-compile-label-unconditional" || probe == L"fbe285-bisect-minimal") ? L"window.external.BeginUndoUnit(document,'compile probe');" : L"window.external.BeginUndoUnit(document,'insert image');";
			if (probe == L"fbe285-bisect-no-whole-unconditional" || probe == L"fbe285-bisect-compile-label-unconditional" || probe == L"fbe285-bisect-minimal") algorithm += L"pp.insertAdjacentHTML('beforeBegin',\"<DIV contentEditable='false' class='image' href='#existing-image'></DIV>\");";
			else if (probe == L"fbe285-bisect-no-whole-if-true") algorithm += L"if(true)pp.insertAdjacentHTML('beforeBegin',\"<DIV contentEditable='false' class='image' href='#existing-image'></DIV>\");";
			else algorithm += L"if(atStart)pp.insertAdjacentHTML('beforeBegin',\"<DIV contentEditable='false' class='image' href='#existing-image'></DIV>\");";
				algorithm += L"window.external.EndUndoUnit(document);";
			}
			CStringW functionScript(L"function Fbe285BisectProbe(){"); functionScript += algorithm; functionScript += L"}";
			appendProbePhase("bisect-register-start");
			hr = window->execScript(_bstr_t(functionScript), _bstr_t(L"JScript"));
			if (SUCCEEDED(hr)) appendProbePhase("bisect-register-complete");
			if (SUCCEEDED(hr)) { appendProbePhase("bisect-insert-start"); hr = script.Invoke0(L"Fbe285BisectProbe"); }
			if (FAILED(hr)) { appendProbePhase("probe-failed;phase=bisect-insert"); output.Close(); ::PostQuitMessage(1); return 0; }
			CStringA operations;
			operations.Format("bisect-operations;normalize=%d;whole=%d;move-to-element=%d;duplicate=%d;set-end-point=%d;read-text=%d;insert=%S", normalize, useWhole, moveToElement, duplicate, setEndPoint, readText, probe == L"fbe285-bisect-no-whole-unconditional" ? L"unconditional" : (probe == L"fbe285-bisect-no-whole-if-true" ? L"if-true" : L"if-at-start"));
			appendProbePhase(operations);
			appendProbePhase("bisect-insert-complete");
		}
		else if (probe == L"image-no-url" || probe == L"plain-block" || probe == L"plain-block-after" || probe == L"plain-block-auto" || probe == L"plain-block-markup" || probe == L"plain-block-custom" || probe == L"plain-block-adjacent-html" || probe == L"plain-block-adjacent-html-after" || probe == L"plain-block-adjacent-html-image" || probe == L"plain-block-adjacent-html-image-after" || probe == L"plain-block-range-html" || probe == L"plain-block-range-html-after" || probe == L"fbe285-start" || probe == L"fbe285-end" || probe == L"fbe285-middle" || probe == L"fbe285-return-hold-start" || probe == L"fbe285-dispatch-full-start" || probe == L"fbe285-dispatch-full-invoke2-start" || probe == L"fbe285-dispatch-dom-start" || probe == L"fbe285-exec-full-start" || probe == L"fbe285-exec-split-start")
		{
			appendProbePhase(probe == L"image-no-url" ? "image-no-url-start" : "plain-block-start");
			if (probe != L"plain-block-auto" && probe != L"plain-block-custom" && probe.Left(7) != L"fbe285-") m_doc->m_body.BeginUndoUnit(probe == L"image-no-url" ? L"undo probe image without URL" : L"undo probe plain block");
			MSHTML::IHTMLElementPtr image(m_doc->m_body.Document()->createElement(L"DIV"));
			if (probe == L"image-no-url") { image->className = L"image"; image->setAttribute(L"href", _variant_t(L"#existing-image"), 0); }
			if (probe == L"plain-block-markup")
			{
				MSHTML::IMarkupServices2Ptr markup(m_doc->m_body.MarkupServices());
				MSHTML::IMarkupPointerPtr startPointer, finish;
				hr = markup->CreateMarkupPointer(&startPointer); if (SUCCEEDED(hr)) hr = markup->CreateMarkupPointer(&finish);
				if (SUCCEEDED(hr)) hr = startPointer->MoveAdjacentToElement(paragraph, MSHTML::ELEM_ADJ_BeforeBegin);
				if (SUCCEEDED(hr)) hr = finish->MoveAdjacentToElement(paragraph, MSHTML::ELEM_ADJ_BeforeBegin);
				if (SUCCEEDED(hr)) hr = markup->InsertElement(image, startPointer, finish);
				if (FAILED(hr)) { m_doc->m_body.EndUndoUnit(); appendProbePhase("probe-failed;phase=markup-insert"); output.Close(); ::PostQuitMessage(1); return 0; }
			}
			else if (probe == L"plain-block-custom")
			{
				IServiceProviderPtr service(m_doc->m_body.Document()); CComPtr<IOleUndoManager> manager;
				hr = service ? service->QueryService(SID_SOleUndoManager, IID_IOleUndoManager, reinterpret_cast<void**>(&manager)) : E_NOINTERFACE;
				{
					CUndoManagerEnableScope disabled(manager);
					if (FAILED(hr) || !disabled.Active()) { appendProbePhase("probe-failed;phase=undo-disable"); output.Close(); ::PostQuitMessage(1); return 0; }
					MSHTML::IHTMLElement2Ptr(paragraph)->insertAdjacentElement(L"beforeBegin", image);
				}
				CComObject<CBlockImageUndoProbeUnit>* raw = NULL; hr = CComObject<CBlockImageUndoProbeUnit>::CreateInstance(&raw);
				if (SUCCEEDED(hr)) { raw->AddRef(); raw->Initialize(image, paragraph); hr = manager->Add(raw); raw->Release(); }
				if (FAILED(hr)) { appendProbePhase("probe-failed;phase=undo-add"); output.Close(); ::PostQuitMessage(1); return 0; }
			}
			else if (probe == L"plain-block-adjacent-html" || probe == L"plain-block-adjacent-html-after" || probe == L"plain-block-adjacent-html-image" || probe == L"plain-block-adjacent-html-image-after")
			{
				const bool beforeBegin = probe == L"plain-block-adjacent-html" || probe == L"plain-block-adjacent-html-image";
				const bool withImage = probe == L"plain-block-adjacent-html-image" || probe == L"plain-block-adjacent-html-image-after";
				paragraph->insertAdjacentHTML(beforeBegin ? L"beforeBegin" : L"afterEnd", withImage ? L"<DIV contentEditable='false' class='image' href='#existing-image'><IMG src='fbw-internal:#existing-image'></DIV>" : L"<DIV class='probe-block'></DIV>");
			}
			else if (probe == L"plain-block-range-html" || probe == L"plain-block-range-html-after")
			{
				MSHTML::IHTMLTxtRangePtr boundary(body->createTextRange());
				boundary->moveToElementText(paragraph); boundary->collapse(probe == L"plain-block-range-html" ? VARIANT_TRUE : VARIANT_FALSE); boundary->pasteHTML(L"<DIV class='probe-block'></DIV>");
			}
			else if (probe.Left(7) == L"fbe285-")
			{
				MSHTML::IHTMLTxtRangePtr range(body->createTextRange());
				range->moveToElementText(paragraph);
				if (probe == L"fbe285-end") range->collapse(VARIANT_FALSE);
				else { range->collapse(VARIANT_TRUE); if (probe == L"fbe285-middle") range->move(L"character", 3); else if (range->move(L"character", 1) == 1) range->move(L"character", -1); }
				range->select();
				appendProbePhase("fbe285-selection-complete");
				// FBE 2.8.5 main.js algorithm, with the fixture's pre-existing binary id.
				const wchar_t* const legacyAlgorithm =
					L"var rng=document.selection.createRange();if(!rng || !(\"compareEndPoints\" in rng))throw new Error('range');if(rng.compareEndPoints(\"StartToEnd\",rng)!=0){rng.collapse(true);if(rng.move(\"character\",1)==1)rng.move(\"character\",-1);}var cp=rng.parentElement(),pp=cp;while(pp&&pp.tagName!=\"P\")pp=pp.parentElement;var pe=cp;while(pe&&(pe.tagName!=\"DIV\"||pe.className!=\"section\"))pe=pe.parentElement;if(!pe||!pp)throw new Error('section');var owner=pp.parentElement;while(owner&&owner.tagName!=\"DIV\")owner=owner.parentElement;if(!owner||owner.sourceIndex!=pe.sourceIndex)throw new Error('owner');var ht=\"<DIV onresizestart='return false' contentEditable='false' class='image' href='#existing-image'><IMG src='fbw-internal:#existing-image'></DIV>\";var whole=document.body.createTextRange();whole.moveToElementText(pp);var left=whole.duplicate();left.setEndPoint(\"EndToStart\",rng);var right=whole.duplicate();right.setEndPoint(\"StartToEnd\",rng);var leftText=left.text,rightText=right.text;if(leftText==null||leftText==\"\"){pp.insertAdjacentHTML(\"beforeBegin\",ht);}else if(rightText==null||rightText==\"\"){pp.insertAdjacentHTML(\"afterEnd\",ht);}else{var leftHTML=left.htmlText,rightHTML=right.htmlText,rp=pp.cloneNode(false);if(rp.id)rp.removeAttribute(\"id\");pp.innerHTML=leftHTML;rp.innerHTML=rightHTML;InflateIt(pp);InflateIt(rp);pp.insertAdjacentHTML(\"afterEnd\",ht);var image=pp.nextSibling;image.insertAdjacentElement(\"afterEnd\",rp);var nr=document.body.createTextRange();nr.moveToElementText(rp);nr.collapse(true);nr.select();}";
				MSHTML::IHTMLElementPtr legacyParent(paragraph->parentElement);
				CStringA legacyContainer;
				legacyContainer.Format("legacy-container=%S.%S", legacyParent ? static_cast<const wchar_t*>(_bstr_t(legacyParent->tagName)) : L"none", legacyParent ? static_cast<const wchar_t*>(_bstr_t(legacyParent->className)) : L"none");
				appendProbePhase(legacyContainer);
				CStringW legacyScript(L"(function(){");
				legacyScript += legacyAlgorithm;
				// The original function returns when the selected element is outside a section.
				// Keep that control flow in the probe: a JavaScript throw opens a modal dialog.
				legacyScript.Replace(L"throw new Error('range');", L"return;");
				legacyScript.Replace(L"throw new Error('section');", L"return;");
				legacyScript.Replace(L"throw new Error('owner');", L"return;");
				if (probe == L"fbe285-return-hold-start") legacyScript += L"window.Fbe285ProbeReturn=function(){return pp.previousSibling;};";
				legacyScript += L"})();";
				MSHTML::IHTMLWindow2Ptr window(m_doc->m_body.Document()->parentWindow);
				const bool dispatchFull = probe == L"fbe285-dispatch-full-start" || probe == L"fbe285-dispatch-full-invoke2-start";
				const bool dispatchFullInvoke2 = probe == L"fbe285-dispatch-full-invoke2-start";
				const bool dispatchDom = probe == L"fbe285-dispatch-dom-start";
				const bool execFull = probe == L"fbe285-exec-full-start";
				if (dispatchFull || dispatchDom)
				{
					CStringW functionScript(L"function Fbe285DispatchProbe(){");
					if (dispatchFull) functionScript += L"window.external.BeginUndoUnit(document,'insert image');";
					functionScript += legacyAlgorithm;
					if (dispatchFull) functionScript += L"window.external.EndUndoUnit(document);";
					functionScript += L"}";
					functionScript.Replace(L"throw new Error('range');", L"return;");
					functionScript.Replace(L"throw new Error('section');", L"return;");
					functionScript.Replace(L"throw new Error('owner');", L"return;");
					hr = window ? static_cast<HRESULT>(window->execScript(_bstr_t(functionScript), _bstr_t(L"JScript"))) : E_NOINTERFACE;
					if (SUCCEEDED(hr) && dispatchDom) { appendProbePhase("fbe285-begin-undo-start"); hr = window->execScript(_bstr_t(L"window.external.BeginUndoUnit(document,'insert image');"), _bstr_t(L"JScript")); if (SUCCEEDED(hr)) appendProbePhase("fbe285-begin-undo-complete"); }
					if (SUCCEEDED(hr)) { appendProbePhase("fbe285-dispatch-start"); _variant_t check(false), existingId(L"existing-image"), result; hr = dispatchFullInvoke2 ? script.Invoke2(L"Fbe285DispatchProbe", &check, &existingId, &result) : script.Invoke0(L"Fbe285DispatchProbe"); }
					if (SUCCEEDED(hr)) appendProbePhase("fbe285-dispatch-complete");
					if (SUCCEEDED(hr) && dispatchDom) { appendProbePhase("fbe285-end-undo-start"); hr = window->execScript(_bstr_t(L"window.external.EndUndoUnit(document);"), _bstr_t(L"JScript")); if (SUCCEEDED(hr)) appendProbePhase("fbe285-end-undo-complete"); }
				}
				else if (execFull)
				{
					CStringW fullScript(L"(function(){window.external.BeginUndoUnit(document,'insert image');");
					fullScript += legacyAlgorithm; fullScript += L"window.external.EndUndoUnit(document);})();";
					fullScript.Replace(L"throw new Error('range');", L"return;"); fullScript.Replace(L"throw new Error('section');", L"return;"); fullScript.Replace(L"throw new Error('owner');", L"return;");
					appendProbePhase("fbe285-exec-full-start"); hr = window ? static_cast<HRESULT>(window->execScript(_bstr_t(fullScript), _bstr_t(L"JScript"))) : E_NOINTERFACE; if (SUCCEEDED(hr)) appendProbePhase("fbe285-exec-full-complete");
				}
				else
				{
					appendProbePhase("fbe285-begin-undo-start");
					hr = window ? static_cast<HRESULT>(window->execScript(_bstr_t(L"window.external.BeginUndoUnit(document,'insert image');"), _bstr_t(L"JScript"))) : E_NOINTERFACE;
					if (SUCCEEDED(hr)) appendProbePhase("fbe285-begin-undo-complete");
					if (SUCCEEDED(hr)) { appendProbePhase("fbe285-dom-start"); hr = window->execScript(_bstr_t(legacyScript), _bstr_t(L"JScript")); }
					if (SUCCEEDED(hr)) appendProbePhase("fbe285-dom-complete");
					if (SUCCEEDED(hr)) { appendProbePhase("fbe285-end-undo-start"); hr = window->execScript(_bstr_t(L"window.external.EndUndoUnit(document);"), _bstr_t(L"JScript")); }
					if (SUCCEEDED(hr)) appendProbePhase("fbe285-end-undo-complete");
				}
				if (SUCCEEDED(hr) && probe == L"fbe285-return-hold-start")
				{
					_variant_t held;
					hr = script.Invoke0(L"Fbe285ProbeReturn", &held);
					if (FAILED(hr) || V_VT(&held) != VT_DISPATCH) { appendProbePhase("probe-failed;phase=fbe285-result"); output.Close(); ::PostQuitMessage(1); return 0; }
					appendProbePhase("fbe285-result-held");
					// Keep the returned DOM dispatch alive through Undo/Redo below.
					binaryId = held;
				}
				if (FAILED(hr)) { appendProbePhase("probe-failed;phase=fbe285-insert"); output.Close(); ::PostQuitMessage(1); return 0; }
			}
			else MSHTML::IHTMLElement2Ptr(paragraph)->insertAdjacentElement(probe == L"plain-block-after" ? L"afterEnd" : L"beforeBegin", image);
			if (probe != L"plain-block-auto" && probe != L"plain-block-custom" && probe.Left(7) != L"fbe285-") m_doc->m_body.EndUndoUnit();
			appendProbePhase(probe == L"image-no-url" ? "image-no-url-complete" : "plain-block-complete");
		}
		else { appendProbePhase("probe-failed;reason=unknown-name"); output.Close(); ::PostQuitMessage(1); return 0; }
		CString insertedOuterHtml, insertedChildOrder, finalOuterHtml, finalChildOrder;
		if (!snapshotSection(insertedOuterHtml, insertedChildOrder)) { appendProbePhase("probe-failed;phase=dom-after-insert"); output.Close(); ::PostQuitMessage(1); return 0; }
		appendSectionSnapshot("dom-after-insert", insertedOuterHtml, insertedChildOrder);
		if (undoRedoCycles > 0)
		{
			m_doc->m_body.SetFocus();
			appendProbePhase("undo-start");
			BOOL handled = FALSE;
			if (probe == L"body-cache-production-undo") m_doc->m_body.OnUndo(0, 0, m_doc->m_body, handled);
			else m_doc->m_body.ExecCommand(IDM_UNDO);
			appendProbePhase("undo-complete");
			if (probe == L"body-cache-cached")
			{
				const long count = blockImageCountFor(cachedBody); CStringA phase; phase.Format("cached-body-count=%ld", count); appendProbePhase(phase);
			}
			else if (probe == L"body-cache-fresh")
			{
				MSHTML::IHTMLDocument2Ptr freshDocument(m_doc->m_body.Document());
				MSHTML::IHTMLBodyElementPtr freshBody(freshDocument ? MSHTML::IHTMLBodyElementPtr(freshDocument->body) : MSHTML::IHTMLBodyElementPtr());
				const long count = blockImageCountFor(freshBody); CStringA phase; phase.Format("fresh-body-count=%ld", count); appendProbePhase(phase);
			}
			if (probe.Left(14) != L"fbe285-bisect-" && (probe == L"image" || probe == L"image-start" || probe == L"image-end" || probe == L"image-middle" || probe == L"image-hold-start" || probe == L"image-clear-start" || probe == L"image-discard-start" || probe == L"image-inspect-release-start" || probe == L"call-insimage-empty" || probe == L"image-no-url" || probe == L"plain-block" || probe == L"plain-block-auto") && blockImageCount() != 0)
			{
				appendProbePhase("probe-failed;phase=undo;reason=image-remained"); output.Close(); ::PostQuitMessage(1); return 0;
			}
			for (int cycle = 0; cycle < undoRedoCycles; ++cycle)
			{
				m_doc->m_body.SetFocus(); CStringA phase; phase.Format("redo-start-%d", cycle + 1); appendProbePhase(phase); if (probe == L"body-cache-production-undo") m_doc->m_body.OnRedo(0, 0, m_doc->m_body, handled); else m_doc->m_body.ExecCommand(IDM_REDO); phase.Format("redo-complete-%d", cycle + 1); appendProbePhase(phase);
				if (cycle + 1 == undoRedoCycles) break;
				m_doc->m_body.SetFocus(); phase.Format("undo-start-%d", cycle + 2); appendProbePhase(phase); m_doc->m_body.ExecCommand(IDM_UNDO); phase.Format("undo-complete-%d", cycle + 2); appendProbePhase(phase);
			}
		}
		else appendProbePhase("undo-redo-skipped");
		if (!snapshotSection(finalOuterHtml, finalChildOrder)) { appendProbePhase("probe-failed;phase=dom-before-save"); output.Close(); ::PostQuitMessage(1); return 0; }
		appendSectionSnapshot("dom-before-save", finalOuterHtml, finalChildOrder);
		CStringA domComparison;
		domComparison.Format("dom-compare;outerhtml-equal=%d;child-order-equal=%d", insertedOuterHtml == finalOuterHtml ? 1 : 0, insertedChildOrder == finalChildOrder ? 1 : 0);
		appendProbePhase(domComparison);
		if (undoRedoCycles > 0 && (insertedOuterHtml != finalOuterHtml || insertedChildOrder != finalChildOrder)) { appendProbePhase("probe-failed;phase=dom-compare"); output.Close(); ::PostQuitMessage(1); return 0; }
		if (probe.Left(14) == L"fbe285-bisect-") { appendProbePhase("bisect-complete"); output.Close(); ::PostQuitMessage(0); return 0; }
		if (probe.Left(11) == L"body-cache-") { appendProbePhase("body-cache-complete"); output.Close(); ::PostQuitMessage(0); return 0; }
		appendProbePhase("idle-start");
		for (int idle = 0; idle < 8; ++idle) { MSG message = {}; if (::PeekMessage(&message, NULL, 0, 0, PM_REMOVE)) { ::TranslateMessage(&message); ::DispatchMessage(&message); } else ::Sleep(5); }
		appendProbePhase("idle-complete");
		appendProbePhase("save-start"); if (!m_doc->Save()) { appendProbePhase("probe-failed;phase=save"); output.Close(); ::PostQuitMessage(1); return 0; }
		appendProbePhase("save-complete");
		if (probe == L"image" || probe == L"image-start" || probe == L"image-end" || probe == L"image-middle" || probe == L"image-hold-start" || probe == L"image-clear-start" || probe == L"image-discard-start" || probe == L"image-inspect-release-start")
		{
			const CString filename(m_doc->m_filename);
			appendProbePhase("reopen-start");
			if (filename.IsEmpty() || LoadFile(filename) != OK || !refreshSection()) { appendProbePhase("probe-failed;phase=reopen"); output.Close(); ::PostQuitMessage(1); return 0; }
			CString reopenedOuterHtml, reopenedChildOrder;
			if (!snapshotSection(reopenedOuterHtml, reopenedChildOrder)) { appendProbePhase("probe-failed;phase=reopen-dom"); output.Close(); ::PostQuitMessage(1); return 0; }
			appendSectionSnapshot("dom-after-reopen", reopenedOuterHtml, reopenedChildOrder);
			const bool orderMatches = (probe == L"image-end" && reopenedChildOrder.Find(L"P#") == 0 && reopenedChildOrder.Find(L"|DIV#(null).image") > 0) ||
				(probe == L"image-middle" && reopenedChildOrder.Find(L"P#") == 0 && reopenedChildOrder.Find(L"|DIV#(null).image|P#") > 0) ||
				((probe == L"image" || probe == L"image-start" || probe == L"image-hold-start" || probe == L"image-clear-start" || probe == L"image-discard-start" || probe == L"image-inspect-release-start") && reopenedChildOrder.Find(L"DIV#(null).image|P#") == 0);
			if (!orderMatches || reopenedOuterHtml.Find(L"existing-image") < 0) { appendProbePhase("probe-failed;phase=reopen-structure"); output.Close(); ::PostQuitMessage(1); return 0; }
			appendProbePhase("reopen-complete");
		}
		output.Close(); ::PostQuitMessage(0); return 0;
	}
	if (IsFbeTestScenario(L"binary-import-image"))
	{
		static bool imageImportRunnerQueued = false;
		if (!imageImportRunnerQueued)
		{
			imageImportRunnerQueued = true;
			output.Close();
			SetTimer(IMAGE_IMPORT_TEST_TIMER_ID, 250);
			return 0;
		}
		const ULONGLONG start = ::GetTickCount64();
		auto appendImportPhase = [&](const char* phase)
		{
			const FbeSourceDiagnostics::ProcessMemorySnapshot memory = FbeSourceDiagnostics::GetProcessMemorySnapshot();
			CStringA row;
			row.Format("%s\t%I64u\t%I64u\t%I64u\r\n", phase, ::GetTickCount64() - start,
				static_cast<unsigned __int64>(memory.privateBytes), static_cast<unsigned __int64>(memory.workingSetBytes));
			DWORD written = 0; output.Write(row, static_cast<DWORD>(row.GetLength()), &written); output.Flush();
		};
		CStringA header("phase\telapsed_ms\tprivate_bytes\tworking_set_bytes\r\n");
		DWORD written = 0; output.Write(header, static_cast<DWORD>(header.GetLength()), &written); output.Flush();

		wchar_t imagePath[MAX_PATH] = {};
		const DWORD imagePathLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_IMAGE_PATH", imagePath, _countof(imagePath));
		if (imagePathLength == 0 || imagePathLength >= _countof(imagePath) || ::GetFileAttributes(imagePath) == INVALID_FILE_ATTRIBUTES)
		{
			appendImportPhase("import-failed;phase=import;reason=image-path");
			output.Close(); ::PostQuitMessage(1); return 0;
		}

		appendImportPhase("open-complete");
		appendImportPhase("import-start");
		// Exercise the same image-import route as the UI, including the generated
		// binary id and apiAddBinary call, rather than constructing FB2 XML here.
		::ShowWindow(m_hWnd, SW_RESTORE);
		::SetForegroundWindow(m_hWnd);
		m_doc->m_body.SetFocus();
		MSHTML::IHTMLBodyElementPtr body(m_doc->m_body.Document() ? MSHTML::IHTMLBodyElementPtr(m_doc->m_body.Document()->body) : MSHTML::IHTMLBodyElementPtr());
		MSHTML::IHTMLElementCollectionPtr paragraphs(body ? MSHTML::IHTMLElementCollectionPtr(MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(L"P")) : MSHTML::IHTMLElementCollectionPtr());
		auto isSectionDiv = [](const MSHTML::IHTMLElementPtr& element) -> bool
		{
			if (!element) return false;
			const _bstr_t tagName(element->tagName);
			const _bstr_t className(element->className);
			const wchar_t* const tagText = tagName;
			const wchar_t* const classText = className;
			return tagText && classText && _wcsicmp(tagText, L"DIV") == 0 && _wcsicmp(classText, L"section") == 0;
		};
		MSHTML::IHTMLElementPtr paragraph;
		for (long index = 0; paragraphs && index < paragraphs->length && !paragraph; ++index)
		{
			MSHTML::IHTMLElementPtr candidate(paragraphs->item(_variant_t(index), _variant_t()));
			for (MSHTML::IHTMLElementPtr ancestor(candidate); ancestor; ancestor = ancestor->parentElement)
			{
				if (isSectionDiv(ancestor))
				{
					paragraph = candidate;
					break;
				}
			}
		}
		MSHTML::IHTMLTxtRangePtr range(body ? MSHTML::IHTMLTxtRangePtr(body->createTextRange()) : MSHTML::IHTMLTxtRangePtr());
		if (!range || !paragraph)
		{
			appendImportPhase("import-failed;phase=import;reason=section-range");
			output.Close(); ::PostQuitMessage(1); return 0;
		}
		range->moveToElementText(paragraph);
		range->collapse(VARIANT_TRUE);
		wchar_t caretOffsetText[16] = {};
		const DWORD caretOffsetLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_IMAGE_CARET_OFFSET", caretOffsetText, _countof(caretOffsetText));
		const long caretOffset = caretOffsetLength && caretOffsetLength < _countof(caretOffsetText) ? _wtol(caretOffsetText) : 1;
		// MSHTML represents a literal paragraph start as a structural boundary.
		// Move through the first character and back so the selection remains in
		// the paragraph while its final position is immediately before it.
		const long moved = caretOffset == 0 ? (range->move(L"character", 1) == 1 ? range->move(L"character", -1) : 0) : range->move(L"character", caretOffset);
		if (caretOffset < 0 || (caretOffset == 0 ? moved != -1 : moved != caretOffset))
		{
			appendImportPhase("import-failed;phase=import;reason=section-caret");
			output.Close(); ::PostQuitMessage(1); return 0;
		}
		range->select();
		auto selectionIsInSection = [&]() -> bool
		{
			MSHTML::IHTMLTxtRangePtr selected(m_doc->m_body.Document()->selection->createRange());
			MSHTML::IHTMLElementPtr element(selected ? MSHTML::IHTMLElementPtr(selected->parentElement()) : MSHTML::IHTMLElementPtr());
			while (element && !isSectionDiv(element)) element = element->parentElement;
			return isSectionDiv(element);
		};
		const ULONGLONG selectionDeadline = ::GetTickCount64() + 1000;
		while (!selectionIsInSection() && ::GetTickCount64() < selectionDeadline)
		{
			MSG message = {};
			if (::PeekMessage(&message, NULL, 0, 0, PM_REMOVE))
			{
				if (message.message == WM_QUIT) { ::PostQuitMessage(static_cast<int>(message.wParam)); break; }
				::TranslateMessage(&message);
				::DispatchMessage(&message);
			}
			else ::Sleep(1);
		}
		if (!selectionIsInSection())
		{
			appendImportPhase("import-failed;phase=import;reason=section-selection");
			output.Close(); ::PostQuitMessage(1); return 0;
		}
		wchar_t inlineMode[2] = {};
		const bool inlineImage = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_IMAGE_INLINE", inlineMode, _countof(inlineMode)) != 1 || inlineMode[0] != L'0';
		auto sectionOuterHtml = [&]() -> CString
		{
			MSHTML::IHTMLWindow2Ptr window(m_doc->m_body.Document() ? MSHTML::IHTMLWindow2Ptr(m_doc->m_body.Document()->parentWindow) : MSHTML::IHTMLWindow2Ptr());
			const wchar_t* snapshotScript = L"function FbeRuntimeImageSectionSnapshot(){var divs=document.body.getElementsByTagName('DIV');for(var i=0;i<divs.length;i++)if(divs[i].className=='section')return divs[i].outerHTML;return '';}";
			if (!window || FAILED(window->execScript(_bstr_t(snapshotScript), _bstr_t(L"JScript")))) return CString();
			CComDispatchDriver script(m_doc->m_body.Script()); _variant_t snapshot;
			return SUCCEEDED(script.Invoke0(L"FbeRuntimeImageSectionSnapshot", &snapshot)) && V_VT(&snapshot) == VT_BSTR ? CString(static_cast<const wchar_t*>(_bstr_t(snapshot))) : CString();
		};
		const CString sectionBeforeImport = sectionOuterHtml();
		MSHTML::IHTMLElementPtr importedElement;
		const HRESULT importedResult = m_doc->m_body.AddImage(imagePath, inlineImage, std::addressof(importedElement));
		if (FAILED(importedResult) || !importedElement)
		{
			CStringA failure;
			failure.Format("import-failed;phase=AddImage;hresult=0x%08lX;element=%d", static_cast<unsigned long>(importedResult), importedElement ? 1 : 0);
			appendImportPhase(failure);
			output.Close(); ::PostQuitMessage(1); return 0;
		}
		appendImportPhase("import-complete");
		wchar_t undoRedoMode[2] = {};
		const bool undoRedo = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_IMAGE_UNDO_REDO", undoRedoMode, _countof(undoRedoMode)) == 1 && undoRedoMode[0] == L'1';
		wchar_t undoRedoCyclesText[8] = {};
		const DWORD undoRedoCyclesLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_IMAGE_UNDO_REDO_CYCLES", undoRedoCyclesText, _countof(undoRedoCyclesText));
		const int undoRedoCycles = undoRedoCyclesLength && undoRedoCyclesLength < _countof(undoRedoCyclesText) ? _wtoi(undoRedoCyclesText) : 1;
		if (undoRedoCycles < 1 || undoRedoCycles > 5) { appendImportPhase("import-failed;phase=undo;reason=undo-redo-cycles"); output.Close(); ::PostQuitMessage(1); return 0; }
		if (undoRedo)
		{
			appendImportPhase("post-insert-idle-start");
			for (int idle = 0; idle < 8; ++idle) { MSG message = {}; if (::PeekMessage(&message, NULL, 0, 0, PM_REMOVE)) { ::TranslateMessage(&message); ::DispatchMessage(&message); } else ::Sleep(5); }
			appendImportPhase("post-insert-idle-complete");
			CString insertedSection;
			insertedSection = sectionOuterHtml();
			if (insertedSection.IsEmpty()) { appendImportPhase("import-failed;phase=undo;reason=initial-section"); output.Close(); ::PostQuitMessage(1); return 0; }
			for (int cycle = 0; cycle < undoRedoCycles; ++cycle)
			{
				BOOL handled = FALSE;
				m_doc->m_body.SetFocus(); appendImportPhase("undo-start");
				m_doc->m_body.OnUndo(0, 0, m_doc->m_body, handled);
				appendImportPhase("undo-complete");
				if (sectionBeforeImport.IsEmpty() || sectionOuterHtml() != sectionBeforeImport)
				{ appendImportPhase("import-failed;phase=undo;reason=initial-dom"); output.Close(); ::PostQuitMessage(1); return 0; }
				appendImportPhase("undo-dom-complete");
				m_doc->m_body.SetFocus(); appendImportPhase("redo-start");
				m_doc->m_body.OnRedo(0, 0, m_doc->m_body, handled);
				appendImportPhase("redo-complete");
			}
			const CString finalSection = sectionOuterHtml();
			if (finalSection != insertedSection) { appendImportPhase("import-failed;phase=redo;reason=final-dom"); output.Close(); ::PostQuitMessage(1); return 0; }
			appendImportPhase("redo-dom-complete");
		}
		appendImportPhase("save-start");
		if (!m_doc->Save())
		{
			appendImportPhase("save-failed;phase=save;operation=Save;actual_hresult=unavailable;symbolic_hresult=unavailable");
			output.Close(); ::PostQuitMessage(1); return 0;
		}
		appendImportPhase("save-complete");
		if (undoRedo)
		{
			const CString filename(m_doc->m_filename);
			appendImportPhase("reopen-start");
			if (filename.IsEmpty() || LoadFile(filename) != OK) { appendImportPhase("import-failed;phase=reopen"); output.Close(); ::PostQuitMessage(1); return 0; }
			MSHTML::IHTMLDocument2Ptr reopenedDocument(m_doc->m_body.Document());
			MSHTML::IHTMLBodyElementPtr reopenedBody(reopenedDocument ? MSHTML::IHTMLBodyElementPtr(reopenedDocument->body) : MSHTML::IHTMLBodyElementPtr());
			MSHTML::IHTMLElementPtr reopenedElement(reopenedBody);
			const CString reopenedHtml(reopenedElement ? static_cast<const wchar_t*>(_bstr_t(reopenedElement->outerHTML)) : L"");
			if (reopenedHtml.Find(L"fbw-internal:#") < 0 || reopenedHtml.Find(L"href=\"#") < 0) { appendImportPhase("import-failed;phase=reopen;reason=image-runtime-url"); output.Close(); ::PostQuitMessage(1); return 0; }
			appendImportPhase("reopen-complete");
		}
		output.Close(); PostMessage(WM_CLOSE); return 0;
	}
	if (IsFbeTestScenario(L"regex-help-launcher-runtime"))
	{
		CStringA report;
		const bool passed = RunRegexHelpLauncherRuntimeSmoke(report);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(passed && written == static_cast<DWORD>(report.GetLength()) ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"scripting-api-help-runtime"))
	{
		CStringA report;
		const HMENU menu = m_MenuBar.GetMenu();
		const int position = FindTopLevelMenuPositionByCommand(menu, ID_APP_ABOUT);
		const HMENU help = position >= 0 ? ::GetSubMenu(menu, position) : nullptr;
		const bool order = help && ::GetMenuItemID(help, 0) == ID_APP_ABOUT &&
			::GetMenuItemID(help, 1) == ID_HELP_SCRIPTING_API;
		const bool routed = RunScriptingApiHelpMenuSmoke(m_hWnd, ID_HELP_SCRIPTING_API, report);
		const bool passed = order && routed;
		report.AppendFormat("help_menu_order=%d\r\nresult=%s\r\n", order, passed ? "pass" : "fail");
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(passed && written == static_cast<DWORD>(report.GetLength()) ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"search-templates-open-runtime"))
	{
		wchar_t artifactDirectoryBuffer[MAX_PATH] = {};
		const DWORD artifactDirectoryLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_ARTIFACT_DIR", artifactDirectoryBuffer, _countof(artifactDirectoryBuffer));
		const CString artifactDirectory = artifactDirectoryLength > 0 && artifactDirectoryLength < _countof(artifactDirectoryBuffer) ? artifactDirectoryBuffer : L"";
		auto captureWindow = [&](HWND window, LPCWSTR name) -> bool
		{
			if (artifactDirectory.IsEmpty()) return true;
			RECT rect = {}; if (!window || !::GetWindowRect(window, &rect)) return false;
			const int width = rect.right - rect.left, height = rect.bottom - rect.top;
			if (width <= 0 || height <= 0) return false;
			HDC source = ::GetWindowDC(window); HDC memory = source ? ::CreateCompatibleDC(source) : NULL;
			BITMAPINFO info = {}; info.bmiHeader.biSize = sizeof(info.bmiHeader); info.bmiHeader.biWidth = width; info.bmiHeader.biHeight = height; info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32; info.bmiHeader.biCompression = BI_RGB;
			void* pixels = NULL; HBITMAP bitmap = source ? ::CreateDIBSection(source, &info, DIB_RGB_COLORS, &pixels, NULL, 0) : NULL;
			HGDIOBJ old = memory && bitmap ? ::SelectObject(memory, bitmap) : NULL;
			const bool captured = memory && bitmap && old && ::PrintWindow(window, memory, 0) != FALSE;
			bool saved = false;
			if (captured)
			{
				BITMAPFILEHEADER header = {}; header.bfType = 0x4d42; header.bfOffBits = sizeof(header) + sizeof(info.bmiHeader); header.bfSize = header.bfOffBits + width * height * 4;
				CString path = artifactDirectory + L"\\" + name;
				HANDLE file = ::CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL); DWORD written = 0; if (file != INVALID_HANDLE_VALUE && ::WriteFile(file, &header, sizeof(header), &written, NULL) && written == sizeof(header) && ::WriteFile(file, &info.bmiHeader, sizeof(info.bmiHeader), &written, NULL) && written == sizeof(info.bmiHeader) && ::WriteFile(file, pixels, width * height * 4, &written, NULL) && written == static_cast<DWORD>(width * height * 4)) saved = true; if (file != INVALID_HANDLE_VALUE) ::CloseHandle(file);
			}
			if (old) ::SelectObject(memory, old); if (bitmap) ::DeleteObject(bitmap); if (memory) ::DeleteDC(memory); if (source) ::ReleaseDC(window, source);
			return saved;
		};
		auto hasRoots = [](HWND tree) -> bool
		{
			HTREEITEM first = TreeView_GetRoot(tree), second = first ? TreeView_GetNextSibling(tree, first) : NULL;
			wchar_t firstText[128] = {}, secondText[128] = {};
			TVITEMW firstData = {}, secondData = {}; firstData.mask = secondData.mask = TVIF_TEXT;
			firstData.hItem = first; firstData.pszText = firstText; firstData.cchTextMax = _countof(firstText);
			secondData.hItem = second; secondData.pszText = secondText; secondData.cchTextMax = _countof(secondText);
			const CString builtIn = FbeLoadRuntimeStringByKey(L"fbe.search_preset.built_in", L"Built-in");
			const CString user = FbeLoadRuntimeStringByKey(L"fbe.search_preset.user", L"User");
			return first && second && TreeView_GetItem(tree, &firstData) && TreeView_GetItem(tree, &secondData) && CString(firstText) == builtIn && CString(secondText) == user;
		};
		auto hasPreset = [](HWND tree) -> bool
		{
			HTREEITEM builtIn = TreeView_GetRoot(tree); if (!builtIn) return false;
			for (HTREEITEM category = TreeView_GetChild(tree, builtIn); category; category = TreeView_GetNextSibling(tree, category))
				if (TreeView_GetChild(tree, category)) return true;
			return false;
		};
		auto preservesCategoryState = [](FRBase* panel, HWND tree) -> bool
        {
            HTREEITEM builtIn = tree ? TreeView_GetRoot(tree) : NULL;
            HTREEITEM selected = NULL;
            HTREEITEM fallback = NULL;
            int categories = 0;
            for (HTREEITEM category = builtIn ? TreeView_GetChild(tree, builtIn) : NULL;
                 category; category = TreeView_GetNextSibling(tree, category))
            {
                TVITEM item = {}; item.mask = TVIF_PARAM; item.hItem = category;
                if (!TreeView_GetItem(tree, &item) || !FRBase::IsCategoryTreeData(item.lParam)) continue;
                ++categories;
                fallback = category;
                const FbeSearchPresets::SearchPresetCategory value = FRBase::CategoryFromTreeData(item.lParam);
                if (value == FbeSearchPresets::SearchPresetCategory::Proofreading ||
                    value == FbeSearchPresets::SearchPresetCategory::DashesNumbers)
                    selected = category;
            }
            if (!selected) selected = fallback;
            if (!panel || !selected || categories < 3) return false;
            for (HTREEITEM category = TreeView_GetChild(tree, builtIn); category; category = TreeView_GetNextSibling(tree, category))
                TreeView_Expand(tree, category, category == selected ? TVE_EXPAND : TVE_COLLAPSE);
            TVITEM selectedItem = {}; selectedItem.mask = TVIF_PARAM; selectedItem.hItem = selected;
            if (!TreeView_GetItem(tree, &selectedItem)) return false;
            const FbeSearchPresets::SearchPresetCategory expected = FRBase::CategoryFromTreeData(selectedItem.lParam);
            panel->RefreshPresetPanel();
            builtIn = TreeView_GetRoot(tree);
            bool expectedExpanded = false;
            bool otherExpanded = false;
            for (HTREEITEM category = builtIn ? TreeView_GetChild(tree, builtIn) : NULL;
                 category; category = TreeView_GetNextSibling(tree, category))
            {
                TVITEM item = {}; item.mask = TVIF_PARAM; item.hItem = category;
                if (!TreeView_GetItem(tree, &item) || !FRBase::IsCategoryTreeData(item.lParam)) continue;
                const bool expanded = (TreeView_GetItemState(tree, category, TVIS_EXPANDED) & TVIS_EXPANDED) != 0;
                if (FRBase::CategoryFromTreeData(item.lParam) == expected) expectedExpanded = expanded;
                else otherExpanded = otherExpanded || expanded;
            }
            return expectedExpanded && !otherExpanded;
        };
        auto verifyTreeContract = [](FRBase* panel, HWND tree) -> bool
        {
            if (!panel || !tree) return false;
            const DWORD style = static_cast<DWORD>(::GetWindowLongPtr(tree, GWL_STYLE));
            const DWORD required = TVS_HASBUTTONS | TVS_HASLINES | TVS_LINESATROOT | TVS_SHOWSELALWAYS;
            RECT client = {}; ::GetClientRect(tree, &client);
            const int itemHeight = TreeView_GetItemHeight(tree);
            HTREEITEM root = TreeView_GetRoot(tree);
            if ((style & required) != required || !root || itemHeight <= 0 || client.bottom - client.top < itemHeight * 10) return false;
            TreeView_SelectItem(tree, root);
            for (int pump = 0; pump < 2; ++pump) { MSG message = {}; while (::PeekMessage(&message, NULL, 0, 0, PM_REMOVE)) { ::TranslateMessage(&message); ::DispatchMessage(&message); } }
            const int actions[] = { IDC_FIND_PRESET_APPLY, IDC_FIND_PRESET_UPDATE, IDC_FIND_PRESET_RENAME, IDC_FIND_PRESET_DELETE };
            for (size_t index = 0; index < _countof(actions); ++index)
                if (::IsWindowEnabled(panel->FRBase::GetDlgItem(actions[index]))) return false;
            return true;
        };
        struct PinProbe { int foreground; int background; COLORREF tint; bool drawn; bool exactColor; };
		auto probePin = [](FRBase* panel, bool pinned) -> PinProbe
		{
			PinProbe probe = {}; if (!panel) return probe;
			const COLORREF surface = ThemeManager::ControlColor();
			BITMAPINFO info = {}; info.bmiHeader.biSize = sizeof(info.bmiHeader); info.bmiHeader.biWidth = 40;
			info.bmiHeader.biHeight = -40; info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32; info.bmiHeader.biCompression = BI_RGB;
			void* pixels = NULL; HDC screen = ::GetDC(panel->DialogWindow());
			HBITMAP bitmap = screen ? ::CreateDIBSection(screen, &info, DIB_RGB_COLORS, &pixels, NULL, 0) : NULL;
			HDC memory = bitmap ? ::CreateCompatibleDC(screen) : NULL;
			if (!screen || !bitmap || !memory || !pixels) { if (memory) ::DeleteDC(memory); if (bitmap) ::DeleteObject(bitmap); if (screen) ::ReleaseDC(panel->DialogWindow(), screen); return probe; }
			const COLORREF expectedColor = ThemeManager::IsHighContrast() ? ::GetSysColor(COLOR_WINDOWTEXT) : (pinned ? ThemeManager::AccentColor() : ThemeManager::SecondaryTextColor());
            const auto isDibColor = [](DWORD pixel, COLORREF color) -> bool {
                const BYTE* bytes = reinterpret_cast<const BYTE*>(&pixel);
                return bytes[0] == GetBValue(color) && bytes[1] == GetGValue(color) && bytes[2] == GetRValue(color);
            };
            const DWORD background = 0xff000000 | (static_cast<DWORD>(GetRValue(surface)) << 16) | (static_cast<DWORD>(GetGValue(surface)) << 8) | static_cast<DWORD>(GetBValue(surface));
            DWORD* values = static_cast<DWORD*>(pixels); for (int index = 0; index < 40 * 40; ++index) values[index] = background;
            HGDIOBJ previous = ::SelectObject(memory, bitmap); RECT target = { 4, 4, 36, 36 };
            panel->DrawPresetPinMask(memory, target, pinned, expectedColor, false);
            probe.exactColor = true;
            int strongest = -1;
            for (int index = 0; index < 40 * 40; ++index)
            {
                if (isDibColor(values[index], surface)) ++probe.background;
                else {
                    ++probe.foreground;
                    const BYTE* channels = reinterpret_cast<const BYTE*>(&values[index]);
                    const int distance = abs(static_cast<int>(channels[0]) - GetBValue(surface)) +
                        abs(static_cast<int>(channels[1]) - GetGValue(surface)) + abs(static_cast<int>(channels[2]) - GetRValue(surface));
                    if(distance > strongest) { strongest = distance; probe.tint = RGB(channels[0], channels[1], channels[2]); }
                }
            }
            probe.drawn = probe.foreground > 0 && probe.background > 0 && probe.foreground < 40 * 40 / 2;
            ::SelectObject(memory, previous); ::DeleteDC(memory); ::DeleteObject(bitmap); ::ReleaseDC(panel->DialogWindow(), screen); return probe;
		};
		struct PinControlProbe { COLORREF surface; bool drawn; bool focusIndicator; };
		auto drawPinControl = [](FRBase* panel, UINT itemState = 0) -> PinControlProbe
		{
			PinControlProbe probe = {};
			HWND pin = panel ? panel->FRBase::GetDlgItem(IDC_FIND_PRESETS_PIN) : NULL; RECT rect = {};
			if (!pin || !::GetClientRect(pin, &rect)) return probe;
			HDC screen = ::GetDC(pin), memory = screen ? ::CreateCompatibleDC(screen) : NULL;
			BITMAPINFO info = {}; info.bmiHeader.biSize = sizeof(info.bmiHeader); info.bmiHeader.biWidth = rect.right; info.bmiHeader.biHeight = -rect.bottom; info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32; info.bmiHeader.biCompression = BI_RGB;
			void* pixels = NULL; HBITMAP bitmap = screen ? ::CreateDIBSection(screen, &info, DIB_RGB_COLORS, &pixels, NULL, 0) : NULL;
			if (!memory || !bitmap || !pixels) { if (bitmap) ::DeleteObject(bitmap); if (memory) ::DeleteDC(memory); if (screen) ::ReleaseDC(pin, screen); return probe; }
			HGDIOBJ old = ::SelectObject(memory, bitmap); DRAWITEMSTRUCT draw = {}; draw.CtlID = IDC_FIND_PRESETS_PIN; draw.hDC = memory; draw.rcItem = rect; draw.itemState = itemState;
			BOOL handled = FALSE; const LRESULT result = panel->OnDrawItem(WM_DRAWITEM, 0, reinterpret_cast<LPARAM>(&draw), handled);
			const DWORD value = static_cast<DWORD*>(pixels)[0]; probe.surface = RGB(GetBValue(value), GetGValue(value), GetRValue(value)); probe.drawn = result != 0;
			const COLORREF focusColor = ThemeManager::FocusColor();
			for (int index = 0; index < rect.right * rect.bottom; ++index)
			{
				const DWORD pixel = static_cast<DWORD*>(pixels)[index]; const BYTE* bytes = reinterpret_cast<const BYTE*>(&pixel);
				if (bytes[0] == GetBValue(focusColor) && bytes[1] == GetGValue(focusColor) && bytes[2] == GetRValue(focusColor)) { probe.focusIndicator = true; break; }
			}
			::SelectObject(memory, old); ::DeleteObject(bitmap); ::DeleteDC(memory); ::ReleaseDC(pin, screen); return probe;
		};
		auto verifyPins = [&](FRBase* panel, int& detail) -> bool
		{
			HWND pin = panel ? panel->FRBase::GetDlgItem(IDC_FIND_PRESETS_PIN) : NULL; RECT before = {}, after = {};
			if (!pin || !::GetWindowRect(pin, &before)) { detail = 0; return false; }
			const InterfaceTheme original = ThemeManager::GetSelectedTheme();
			ThemeManager::SetSelectedTheme(INTERFACE_THEME_LIGHT); const PinProbe lightOff = probePin(panel, false), lightOn = probePin(panel, true);
			const PinControlProbe lightNormal = drawPinControl(panel); const PinControlProbe lightFocus = drawPinControl(panel, ODS_FOCUS);
			const COLORREF lightHoverSurface = ThemeManager::HoverColor(), lightPressedSurface = ThemeManager::PressedColor();
			::SendMessage(pin, WM_MOUSEMOVE, 0, MAKELPARAM(1, 1)); const PinControlProbe lightHover = drawPinControl(panel);
			::SendMessage(pin, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(1, 1)); const PinControlProbe lightPressed = drawPinControl(panel);
			::SendMessage(pin, WM_CANCELMODE, 0, 0); ::SendMessage(pin, WM_MOUSELEAVE, 0, 0);
			ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK); const PinProbe darkOff = probePin(panel, false), darkOn = probePin(panel, true);
            const PinControlProbe darkNormal = drawPinControl(panel); const PinControlProbe darkFocus = drawPinControl(panel, ODS_FOCUS);
            ::SendMessage(pin, WM_MOUSEMOVE, 0, MAKELPARAM(1, 1)); const PinControlProbe darkHover = drawPinControl(panel);
            ::SendMessage(pin, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(1, 1)); const PinControlProbe darkPressed = drawPinControl(panel);
            ::SendMessage(pin, WM_CANCELMODE, 0, 0); ::SendMessage(pin, WM_MOUSELEAVE, 0, 0);
            ThemeManager::SetSelectedTheme(INTERFACE_THEME_LIGHT); const PinControlProbe lightRestored = drawPinControl(panel);
            ThemeManager::SetSelectedTheme(original);
            const bool distinctTints = ThemeManager::IsHighContrast() || (lightOff.tint != lightOn.tint && darkOff.tint != darkOn.tint);
            const bool exactTints = lightOff.exactColor && lightOn.exactColor && darkOff.exactColor && darkOn.exactColor;
            const bool geometry = ::GetWindowRect(pin, &after) && ::EqualRect(&before, &after);
            const FbeFluentPin::Mask regular = FbeFluentPin::Select(UiMetrics::DpiForWindow(panel->DialogWindow()), false);
            const FbeFluentPin::Mask filled = FbeFluentPin::Select(UiMetrics::DpiForWindow(panel->DialogWindow()), true);
            const bool distinctShapes = regular.size == filled.size && memcmp(regular.alpha, filled.alpha, regular.size * regular.size) != 0;
            const bool dpiAssets = FbeFluentPin::Select(96, false).size == 16 && FbeFluentPin::Select(120, false).size == 20 &&
                FbeFluentPin::Select(144, false).size == 24 && FbeFluentPin::Select(168, false).size == 28 &&
                FbeFluentPin::Select(192, false).size == 32;
            const bool pinnedBefore = _Settings.SearchTemplatesPanelPinned();
            wchar_t actionBefore[128] = {}, actionAfter[128] = {};
            ::GetWindowTextW(pin, actionBefore, _countof(actionBefore));
            ::SetFocus(pin);
            ::SendMessageW(pin, WM_KEYDOWN, VK_RETURN, 0);
            ::GetWindowTextW(pin, actionAfter, _countof(actionAfter));
            const bool keyboardAction = _Settings.SearchTemplatesPanelPinned() != pinnedBefore &&
                wcscmp(actionBefore, actionAfter) != 0 && ::GetWindowTextLengthW(pin) > 0;
            ::SendMessageW(pin, WM_KEYDOWN, VK_RETURN, 0);
            const bool keyboardRestored = _Settings.SearchTemplatesPanelPinned() == pinnedBefore;
            const bool glyphs = lightOff.drawn && lightOn.drawn && darkOff.drawn && darkOn.drawn && distinctTints && exactTints && distinctShapes;
            const bool states = lightNormal.drawn && lightFocus.drawn && lightHover.drawn && lightPressed.drawn && darkNormal.drawn && darkFocus.drawn && darkHover.drawn && darkPressed.drawn && lightRestored.drawn && lightFocus.focusIndicator && darkFocus.focusIndicator;
            const bool surfaces = lightFocus.surface == lightNormal.surface && darkFocus.surface == darkNormal.surface && lightHover.surface == lightHoverSurface && lightPressed.surface == lightPressedSurface && darkHover.surface != darkNormal.surface && darkPressed.surface != darkNormal.surface;
            detail = (geometry ? 1 : 0) | (glyphs ? 2 : 0) | (states ? 4 : 0) | (surfaces ? 8 : 0) | ((lightFocus.focusIndicator && darkFocus.focusIndicator) ? 16 : 0) |
                (dpiAssets ? 32 : 0) | ((keyboardAction && keyboardRestored) ? 64 : 0);
            return geometry && glyphs && states && surfaces && dpiAssets && keyboardAction && keyboardRestored;
		};
		auto verifyLongPreviewLayout = [&](FRBase* panel, HWND tree) -> bool
		{
			if (!panel || !tree || panel->m_panelPresets.empty()) return false;
			FbeSearchPresets::SearchPreset fixture(panel->m_panelPresets.front());
			fixture.id = L"runtime.long-regexp";
			fixture.name = L"Runtime long regular expression";
			fixture.description = L"Runtime-only layout fixture for a deliberately long regular expression.";
			fixture.findText = L"(?<!\\p{L})(?=[\\p{L}]*[A-Za-z])(?=[\\p{L}]*[А-ЯЁа-яё])\\p{L}+(?!\\p{L})|(?<!\\p{L})(?=[\\p{L}]*[0-9])(?=[\\p{L}]*[А-ЯЁа-яё])\\p{L}+(?!\\p{L})|(?<!\\p{L})(?=[\\p{L}]*[A-Za-z])(?=[\\p{L}]*[0-9])\\p{L}+(?!\\p{L})";
			fixture.hasReplacement = panel->IsReplaceDialog();
			fixture.replacementText = fixture.hasReplacement ? L"X" : L"";
			const LPARAM fixtureIndex = static_cast<LPARAM>(panel->m_panelPresets.size());
			panel->m_panelPresets.push_back(fixture);
			HTREEITEM builtIn = TreeView_GetRoot(tree);
			HTREEITEM category = builtIn ? TreeView_GetChild(tree, builtIn) : NULL;
			if (!category) return false;
			TreeView_Expand(tree, builtIn, TVE_EXPAND);
			TreeView_Expand(tree, category, TVE_EXPAND);
			const HTREEITEM shortItem = TreeView_GetChild(tree, category);
			if (!shortItem || !TreeView_SelectItem(tree, shortItem)) return false;
			for (int pump = 0; pump < 4; ++pump) { MSG message = {}; while (::PeekMessage(&message, NULL, 0, 0, PM_REMOVE)) { ::TranslateMessage(&message); ::DispatchMessage(&message); } }
			const HWND shortPreview = panel->FRBase::GetDlgItem(IDC_FIND_PRESET_DESCRIPTION);
			wchar_t shortPreviewText[512] = {}; RECT shortPreviewRect = {};
			if (!shortPreview || ::GetWindowTextLength(shortPreview) <= 0 || !::GetWindowText(shortPreview, shortPreviewText, _countof(shortPreviewText)) || !::GetWindowRect(shortPreview, &shortPreviewRect)) return false;
			const HTREEITEM item = FRBase::InsertPresetTreeItem(tree, category, fixture.name, fixtureIndex);
			if (!item || !TreeView_SelectItem(tree, item)) return false;
			for (int pump = 0; pump < 4; ++pump) { MSG message = {}; while (::PeekMessage(&message, NULL, 0, 0, PM_REMOVE)) { ::TranslateMessage(&message); ::DispatchMessage(&message); } }
			const HWND dialog = panel->DialogWindow();
			const HWND preview = panel->FRBase::GetDlgItem(IDC_FIND_PRESET_DESCRIPTION);
			RECT client = {}, window = {}, previewRect = {};
			if (!dialog || !preview || !::GetClientRect(dialog, &client) || !::GetWindowRect(dialog, &window) || !::GetWindowRect(preview, &previewRect)) return false;
			const HMONITOR monitor = ::MonitorFromWindow(dialog, MONITOR_DEFAULTTONEAREST);
			MONITORINFO monitorInfo = {}; monitorInfo.cbSize = sizeof(monitorInfo);
			if (!monitor || !::GetMonitorInfo(monitor, &monitorInfo) || window.left < monitorInfo.rcWork.left || window.top < monitorInfo.rcWork.top || window.right > monitorInfo.rcWork.right || window.bottom > monitorInfo.rcWork.bottom) return false;
			::MapWindowPoints(NULL, dialog, reinterpret_cast<LPPOINT>(&previewRect), 2);
			const int actions[] = { IDC_FIND_PRESET_APPLY, IDC_FIND_PRESET_SAVE, IDC_FIND_PRESET_UPDATE, IDC_FIND_PRESET_RENAME, IDC_FIND_PRESET_DELETE };
			for (size_t index = 0; index < _countof(actions); ++index)
			{
				HWND action = panel->FRBase::GetDlgItem(actions[index]); RECT actionRect = {}, overlap = {};
				if (!action || !::IsWindowVisible(action) || !::GetWindowRect(action, &actionRect)) return false;
				::MapWindowPoints(NULL, dialog, reinterpret_cast<LPPOINT>(&actionRect), 2);
				if (actionRect.left < client.left || actionRect.top < client.top || actionRect.right > client.right || actionRect.bottom > client.bottom || ::IntersectRect(&overlap, &actionRect, &previewRect)) return false;
			}
			const int longPreviewHeight = previewRect.bottom - previewRect.top, longPreviewLength = ::GetWindowTextLength(preview); const bool longCapture = captureWindow(dialog, L"templates-long-regexp.bmp");
			if (!TreeView_SelectItem(tree, shortItem)) return false;
			for (int pump = 0; pump < 4; ++pump) { MSG message = {}; while (::PeekMessage(&message, NULL, 0, 0, PM_REMOVE)) { ::TranslateMessage(&message); ::DispatchMessage(&message); } }
			wchar_t restoredPreviewText[512] = {}; RECT restoredPreviewRect = {};
			if (::GetWindowTextLength(preview) <= 0 || !::GetWindowText(preview, restoredPreviewText, _countof(restoredPreviewText)) || !::GetWindowRect(preview, &restoredPreviewRect)) return false;
			::MapWindowPoints(NULL, dialog, reinterpret_cast<LPPOINT>(&restoredPreviewRect), 2);
			for (size_t index = 0; index < _countof(actions); ++index)
			{
				HWND action = panel->FRBase::GetDlgItem(actions[index]); RECT actionRect = {}, overlap = {};
				if (!action || !::IsWindowVisible(action) || !::GetWindowRect(action, &actionRect)) return false;
				::MapWindowPoints(NULL, dialog, reinterpret_cast<LPPOINT>(&actionRect), 2);
				if (actionRect.left < client.left || actionRect.top < client.top || actionRect.right > client.right || actionRect.bottom > client.bottom || ::IntersectRect(&overlap, &actionRect, &restoredPreviewRect)) return false;
			}
			const bool shortRestoredCapture = captureWindow(dialog, L"templates-short-restored.bmp"); return longPreviewLength >= 250 && longCapture && shortRestoredCapture && wcscmp(shortPreviewText, restoredPreviewText) == 0 && restoredPreviewRect.bottom - restoredPreviewRect.top <= longPreviewHeight && restoredPreviewRect.bottom - restoredPreviewRect.top <= shortPreviewRect.bottom - shortPreviewRect.top + 1;
		};
		BOOL handled = FALSE;
		m_doc->m_body.OnFind(0, ID_EDIT_FIND, m_doc->m_body, handled);
		CFindDlgBase* find = m_doc->m_body.m_find_dlg; if (find) find->SetPresetPanelVisible(true);
		HWND findTree = find ? find->FRBase::GetDlgItem(IDC_FIND_PRESETS_TREE) : NULL;
				const bool findWindow = find && ::IsWindow(find->DialogWindow()) && findTree;
		const bool findRoots = findWindow && hasRoots(findTree);
		const bool findPresets = findRoots && hasPreset(findTree);
		const bool findTreeContract = findPresets && verifyTreeContract(find, findTree);
		const bool findCategories = findTreeContract && preservesCategoryState(find, findTree);
		const bool findShortCapture = findCategories && captureWindow(find->DialogWindow(), L"templates-short.bmp");
		HWND findPinControl = find ? find->FRBase::GetDlgItem(IDC_FIND_PRESETS_PIN) : NULL;
		const bool unpinnedBeforeCapture = _Settings.SearchTemplatesPanelPinned();
		_Settings.SetSearchTemplatesPanelPinned(false, false); if (findPinControl) { ::InvalidateRect(findPinControl, NULL, TRUE); ::UpdateWindow(find->DialogWindow()); }
		const bool findUnpinnedCapture = findCategories && captureWindow(find->DialogWindow(), L"pin-unpinned.bmp");
		if (findPinControl) { ::SendMessage(findPinControl, WM_MOUSEMOVE, 0, MAKELPARAM(1, 1)); ::InvalidateRect(findPinControl, NULL, TRUE); ::UpdateWindow(find->DialogWindow()); }
		const bool findHoverCapture = findCategories && captureWindow(find->DialogWindow(), L"pin-hover.bmp");
		if (findPinControl) { ::SendMessage(findPinControl, WM_MOUSELEAVE, 0, 0); ::InvalidateRect(findPinControl, NULL, TRUE); ::UpdateWindow(find->DialogWindow()); }
		_Settings.SetSearchTemplatesPanelPinned(true, false); if (findPinControl) { ::InvalidateRect(findPinControl, NULL, TRUE); ::UpdateWindow(find->DialogWindow()); }
		const bool findPinnedCapture = findCategories && captureWindow(find->DialogWindow(), L"pin-pinned.bmp");
		if (findPinControl) { ::SendMessage(findPinControl, WM_MOUSEMOVE, 0, MAKELPARAM(1, 1)); ::InvalidateRect(findPinControl, NULL, TRUE); ::UpdateWindow(find->DialogWindow()); }
		const bool findPinnedHoverCapture = findCategories && captureWindow(find->DialogWindow(), L"pin-pinned-hover.bmp");
		if (findPinControl) { ::SendMessage(findPinControl, WM_MOUSELEAVE, 0, 0); }
		_Settings.SetSearchTemplatesPanelPinned(unpinnedBeforeCapture, false); if (findPinControl) { ::InvalidateRect(findPinControl, NULL, TRUE); ::UpdateWindow(find->DialogWindow()); }
		const InterfaceTheme captureTheme = ThemeManager::GetSelectedTheme();
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_LIGHT); if (findPinControl) { ::SetFocus(findPinControl); ::InvalidateRect(findPinControl, NULL, TRUE); ::UpdateWindow(find->DialogWindow()); }
		const bool findPinFocusLightCapture = findCategories && captureWindow(find->DialogWindow(), L"pin-focus-light.bmp");
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK); if (findPinControl) { ::InvalidateRect(findPinControl, NULL, TRUE); ::UpdateWindow(find->DialogWindow()); }
		const bool findPinFocusDarkCapture = findCategories && captureWindow(find->DialogWindow(), L"pin-focus-dark.bmp");
		ThemeManager::SetSelectedTheme(captureTheme);
		int findPinDetail = 0; const bool findPin = findCategories && verifyPins(find, findPinDetail);
		const bool findPreview = findPin && verifyLongPreviewLayout(find, findTree);
		const bool findLongCapture = findPreview;
		const bool findOk = findPreview && findShortCapture && findUnpinnedCapture && findHoverCapture && findPinnedCapture && findPinnedHoverCapture && findPinFocusLightCapture && findPinFocusDarkCapture && findLongCapture;
		m_doc->m_body.OnReplace(0, ID_EDIT_REPLACE, m_doc->m_body, handled);
		CReplaceDlgBase* replace = m_doc->m_body.m_replace_dlg; if (replace) replace->SetPresetPanelVisible(true);
		HWND replaceTree = replace ? replace->FRBase::GetDlgItem(IDC_FIND_PRESETS_TREE) : NULL;
		const bool replaceWindow = replace && ::IsWindow(replace->DialogWindow()) && replaceTree;
		const bool replaceRoots = replaceWindow && hasRoots(replaceTree);
		const bool replacePresets = replaceRoots && hasPreset(replaceTree);
		const bool replaceTreeContract = replacePresets && verifyTreeContract(replace, replaceTree);
		const bool replaceCategories = replaceTreeContract && preservesCategoryState(replace, replaceTree);
		int replacePinDetail = 0; const bool replacePin = replaceCategories && verifyPins(replace, replacePinDetail);
		const bool replacePreview = replacePin && verifyLongPreviewLayout(replace, replaceTree);
		const bool replaceOk = replacePreview;
		for (int pump = 0; pump < 8; ++pump) { MSG message = {}; while (::PeekMessage(&message, NULL, 0, 0, PM_REMOVE)) { ::TranslateMessage(&message); ::DispatchMessage(&message); } }
		CStringA report; report.Format("find=%d\r\nreplace=%d\r\nfind_window=%d\r\nfind_roots=%d\r\nfind_presets=%d\r\nfind_tree=%d\r\nfind_categories=%d\r\nfind_pin=%d\r\nfind_preview=%d\r\nreplace_window=%d\r\nreplace_roots=%d\r\nreplace_presets=%d\r\nreplace_tree=%d\r\nreplace_categories=%d\r\nreplace_pin=%d\r\nreplace_preview=%d\r\nfind_pin_detail=%d\r\nreplace_pin_detail=%d\r\nartifacts=%d\r\n", findOk, replaceOk, findWindow, findRoots, findPresets, findTreeContract, findCategories, findPin, findPreview, replaceWindow, replaceRoots, replacePresets, replaceTreeContract, replaceCategories, replacePin, replacePreview, findPinDetail, replacePinDetail, findShortCapture && findUnpinnedCapture && findHoverCapture && findPinnedCapture && findPinnedHoverCapture && findPinFocusLightCapture && findPinFocusDarkCapture && findLongCapture);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		if (find) m_doc->m_body.CloseFindDialog(find); if (replace) m_doc->m_body.CloseFindDialog(replace);
		::PostQuitMessage(findOk && replaceOk ? 0 : 1); return 0;
	}	if (IsFbeTestScenario(L"binary-rename-runtime"))
	{
		MSHTML::IHTMLDocument2Ptr document(m_doc ? m_doc->m_body.Document() : NULL);
		MSHTML::IHTMLWindow2Ptr window(document ? document->parentWindow : NULL);
		const wchar_t* const renameScript =
			L"(function(){var bins=document.all.binobj.getElementsByTagName('DIV');if(!bins||bins.length<2)throw new Error('binaries');"
			L"var id=null,other=null;for(var b=0;b<bins.length;b++){if(bins[b].all.id.value=='cover-old.png')id=bins[b].all.id;else other=bins[b].all.id;}if(!id||!other)throw new Error('cover binary');"
			L"id.value='cover-renamed.png';OnBinaryChange(id);var ok=id.value=='cover-renamed.png';var elements=document.all;for(var i=0;i<elements.length;i++){"
			L"var h=elements[i].getAttribute?elements[i].getAttribute('href'):null;var s=elements[i].getAttribute?elements[i].getAttribute('src'):null;if(h=='#cover-old.png'||s=='fbw-internal:#cover-old.png')ok=false;}"
			L"var lists=document.getElementsByTagName('SELECT');var selected=0;for(var j=0;j<lists.length;j++)if(lists[j].value=='#cover-renamed.png')selected++;"
			L"var originalMsgBox=MsgBox,blocked=0;MsgBox=function(){blocked++;};other.value='cover-renamed.png';OnBinaryChange(other);var duplicate=(other.value!='cover-renamed.png');Remove(id.parentNode);var deletion=false;for(var d=0;d<bins.length;d++)if(bins[d].all.id==id)deletion=true;var unusedId=other.value;Remove(other.parentNode);var unusedDeleted=true;for(var u=0;u<bins.length;u++)if(bins[u].all.id.value==unusedId)unusedDeleted=false;MsgBox=originalMsgBox;"
			L"document.title=(ok&&selected>=2&&duplicate&&deletion&&unusedDeleted&&blocked>=2)?'binary-rename-pass':('binary-rename-fail-'+(ok?1:0)+'-'+selected+'-'+duplicate+'-'+deletion+'-'+blocked);})();";
		const HRESULT scriptResult = window ? static_cast<HRESULT>(window->execScript(_bstr_t(renameScript), _bstr_t(L"JScript"))) : E_NOINTERFACE;
		const bool domRenamed = SUCCEEDED(scriptResult) && document && CString(static_cast<LPCWSTR>(document->title)) == L"binary-rename-pass";
		bool sourceRoundTrip = false;
		if (domRenamed)
		{
			ShowView(SOURCE);
			const sptr_t sourceLength = m_source.SendMessage(SCI_GETLENGTH);
			std::vector<char> source(static_cast<size_t>(sourceLength) + 1);
			m_source.SendMessage(SCI_GETTEXT, sourceLength + 1, reinterpret_cast<LPARAM>(source.data()));
			sourceRoundTrip = IsSourceActive() && strstr(source.data(), "cover-renamed.png") != NULL;
			ShowView(BODY);
			sourceRoundTrip = sourceRoundTrip && !IsSourceActive();
		}
		const bool saved = domRenamed && sourceRoundTrip && m_doc->Save();
		CStringA report;
		report.Format("dom_rename=%d\r\nbody_source_roundtrip=%d\r\nsaved=%d\r\nscript_hr=0x%08lX\r\ntitle=%S\r\n", domRenamed ? 1 : 0, sourceRoundTrip ? 1 : 0, saved ? 1 : 0, static_cast<unsigned long>(scriptResult), document ? static_cast<LPCWSTR>(document->title) : L"");
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		if (domRenamed && sourceRoundTrip && saved && written == static_cast<DWORD>(report.GetLength())) PostMessage(WM_CLOSE); else ::PostQuitMessage(1);
		return 0;
	}
	if (IsFbeTestScenario(L"binary-rename-reopen-runtime"))
	{
		MSHTML::IHTMLDocument2Ptr document(m_doc ? m_doc->m_body.Document() : NULL);
		MSHTML::IHTMLWindow2Ptr window(document ? document->parentWindow : NULL);
		const wchar_t* const verifyScript =
			L"(function(){var bins=document.all.binobj.getElementsByTagName('DIV');var renamed=0,old=0;for(var b=0;b<bins.length;b++){var v=bins[b].all.id.value;if(v=='cover-renamed.png')renamed++;if(v=='cover-old.png')old++;}"
			L"var ti=document.all.tiCover,sti=document.all.stiCover;var tc=ti?ti.getElementsByTagName('DIV'):null,sc=sti?sti.getElementsByTagName('DIV'):null;var covers=tc&&sc&&tc.length>0&&sc.length>0&&tc[0].all.href.value=='#cover-renamed.png'&&sc[0].all.href.value=='#cover-renamed.png';"
			L"var elements=document.all,refs=0,oldRef=false;for(var i=0;i<elements.length;i++){var h=elements[i].getAttribute?elements[i].getAttribute('href'):null;var s=elements[i].getAttribute?elements[i].getAttribute('src'):null;if(h=='#cover-old.png'||s=='fbw-internal:#cover-old.png')oldRef=true;if(h=='#cover-renamed.png'||s=='fbw-internal:#cover-renamed.png')refs++;}"
			L"document.title=(renamed==1&&old==0&&covers&&refs>=2&&!oldRef)?'binary-rename-reopen-pass':('binary-rename-reopen-fail-'+renamed+'-'+old+'-'+(covers?1:0)+'-'+refs+'-'+(oldRef?1:0));})();";
		const HRESULT scriptResult = window ? static_cast<HRESULT>(window->execScript(_bstr_t(verifyScript), _bstr_t(L"JScript"))) : E_NOINTERFACE;
		const CString title = document ? static_cast<LPCWSTR>(document->title) : L"";
		const bool passed = SUCCEEDED(scriptResult) && title == L"binary-rename-reopen-pass";
		CStringA report;
		report.Format("dom_reopen=%d\r\nscript_hr=0x%08lX\r\ntitle=%S\r\n", passed ? 1 : 0, static_cast<unsigned long>(scriptResult), static_cast<LPCWSTR>(title));
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		if (passed && written == static_cast<DWORD>(report.GetLength())) PostMessage(WM_CLOSE); else ::PostQuitMessage(1);
		return 0;
	}
	if (IsFbeTestScenario(L"binary-roundtrip"))
	{
		const ULONGLONG start = ::GetTickCount64();
		auto appendBinaryPhase = [&](const char* phase)
		{
			const FbeSourceDiagnostics::ProcessMemorySnapshot memory = FbeSourceDiagnostics::GetProcessMemorySnapshot();
			CStringA row;
			row.Format("%s\t%I64u\t%I64u\t%I64u\r\n", phase, ::GetTickCount64() - start,
				static_cast<unsigned __int64>(memory.privateBytes), static_cast<unsigned __int64>(memory.workingSetBytes));
			DWORD written = 0; output.Write(row, static_cast<DWORD>(row.GetLength()), &written); output.Flush();
		};
		CStringA header("phase\telapsed_ms\tprivate_bytes\tworking_set_bytes\r\n");
		DWORD written = 0; output.Write(header, static_cast<DWORD>(header.GetLength()), &written); output.Flush();
		appendBinaryPhase("open-complete");
		appendBinaryPhase("save-start");
		if (!m_doc->Save())
		{
			appendBinaryPhase("save-failed;phase=save;operation=Save;actual_hresult=unavailable;symbolic_hresult=unavailable");
			output.Close(); ::PostQuitMessage(1); return 0;
		}
		appendBinaryPhase("save-complete");
		output.Close(); PostMessage(WM_CLOSE); return 0;
	}
	if (IsFbeTestScenario(L"idle-performance"))
	{
		// Prime the event-driven UI once, then prove that an unchanged document
		// has no command, selection or toolbar work over a long idle streak.
		if (!StartupTrace::Enabled()) { output.Close(); ::PostQuitMessage(1); return 0; }
		wchar_t idleView[16] = {};
		const DWORD idleViewLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_IDLE_VIEW", idleView, _countof(idleView));
		const bool sourceIdle = idleViewLength == 6 && std::wcscmp(idleView, L"source") == 0;
		const bool descriptionIdle = idleViewLength == 11 && std::wcscmp(idleView, L"description") == 0;
		if (sourceIdle)
			ShowView(SOURCE);
		else if (descriptionIdle)
			ShowView(DESC);
		MSHTML::IHTMLElementPtr descriptionInput;
		if (descriptionIdle)
		{
			descriptionInput = m_doc->m_body.Document()->all->item(L"tiTitle");
			if (!descriptionInput) { output.Close(); ::PostQuitMessage(1); return 0; }
			MSHTML::IHTMLElement2Ptr(descriptionInput)->focus();
		}
		InvalidateUi(UiDirtyAll);
		m_sel_changed = true;
		OnIdle();

		const ULONGLONG idleBefore = g_idleProfile.count;
		const ULONGLONG commandBefore = g_idleProfile.commandUpdates;
		const ULONGLONG selectionBefore = g_idleProfile.selectionUpdates;
		const ULONGLONG toolbarBefore = g_idleProfile.toolbarUpdates;
		const ULONGLONG fileBefore = g_idleProfile.fileChecks;
		const ULONGLONG clipboardBefore = g_idleProfile.clipboardChecks;
		const ULONGLONG checkCommandBefore = StartupTrace::UiCheckCommandCount();
		const ULONGLONG selectionContainerBefore = StartupTrace::UiSelectionContainerQueryCount();
		const ULONGLONG selectionStructConBefore = StartupTrace::UiSelectionStructConQueryCount();
		const ULONGLONG selectionStructTableConBefore = StartupTrace::UiSelectionStructTableConQueryCount();
		const ULONGLONG comBefore = StartupTrace::UiComCallCount();
		const ULONGLONG started = ::GetTickCount64();
		const int idleCycles = 1000;
		for (int cycle = 0; cycle < idleCycles; ++cycle)
			OnIdle();

		CStringA report;
		report.Format("view\t%s\r\ndescription_input_focused\t%d\r\nidle_cycles\t%I64u\r\nelapsed_ms\t%I64u\r\ncommand_state_updates\t%I64u\r\nselection_context_builds\t%I64u\r\ntoolbar_updates\t%I64u\r\nfile_fingerprint_checks\t%I64u\r\nclipboard_checks\t%I64u\r\ncheck_command_calls\t%I64u\r\nselection_container_queries\t%I64u\r\nselection_struct_con_queries\t%I64u\r\nselection_struct_table_con_queries\t%I64u\r\njs_com_calls\t%I64u\r\n",
			sourceIdle ? "source" : (descriptionIdle ? "description" : "body"), descriptionInput ? 1 : 0, g_idleProfile.count - idleBefore, ::GetTickCount64() - started,
			g_idleProfile.commandUpdates - commandBefore, g_idleProfile.selectionUpdates - selectionBefore,
			g_idleProfile.toolbarUpdates - toolbarBefore, g_idleProfile.fileChecks - fileBefore,
			g_idleProfile.clipboardChecks - clipboardBefore, StartupTrace::UiCheckCommandCount() - checkCommandBefore,
			StartupTrace::UiSelectionContainerQueryCount() - selectionContainerBefore,
			StartupTrace::UiSelectionStructConQueryCount() - selectionStructConBefore,
			StartupTrace::UiSelectionStructTableConQueryCount() - selectionStructTableConBefore,
			StartupTrace::UiComCallCount() - comBefore);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(written == static_cast<DWORD>(report.GetLength()) ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"idle-interaction-performance"))
	{
		// Use the production BODY notification route after real MSHTML range
		// changes.  This distinguishes one event-driven update per interaction
		// from work accidentally repeated during the following idle streak.
		if (!StartupTrace::Enabled() || !m_doc || !m_doc->m_body.Document())
		{
			output.Close(); ::PostQuitMessage(1); return 0;
		}
		MSHTML::IHTMLBodyElementPtr body(m_doc->m_body.Document()->body);
		MSHTML::IHTMLElementCollectionPtr paragraphs(body ? MSHTML::IHTMLElementCollectionPtr(MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(L"P")) : MSHTML::IHTMLElementCollectionPtr());
		MSHTML::IHTMLTxtRangePtr range(body ? MSHTML::IHTMLTxtRangePtr(body->createTextRange()) : MSHTML::IHTMLTxtRangePtr());
		if (!body || !paragraphs || !paragraphs->length || !range)
		{
			output.Close(); ::PostQuitMessage(1); return 0;
		}
		const int caretMoves = 1000;
		const int selectionChanges = 1000;
		const int typingEdits = 10;
		const int stableIdleCycles = 1000;
		auto selectParagraph = [&](int index, bool extend) -> bool
		{
			MSHTML::IHTMLElementPtr paragraph(paragraphs->item(_variant_t(static_cast<long>(index % paragraphs->length)), _variant_t()));
			if (!paragraph) return false;
			range->moveToElementText(paragraph);
			range->collapse(VARIANT_TRUE);
			if (extend) range->moveEnd(L"character", 1);
			range->select();
			return true;
		};

		InvalidateUi(UiDirtyAll); m_sel_changed = true; OnIdle();
		const ULONGLONG idleBefore = g_idleProfile.count;
		const ULONGLONG commandBefore = g_idleProfile.commandUpdates;
		const ULONGLONG selectionBefore = g_idleProfile.selectionUpdates;
		const ULONGLONG toolbarBefore = g_idleProfile.toolbarUpdates;
		const ULONGLONG fileBefore = g_idleProfile.fileChecks;
		const ULONGLONG clipboardBefore = g_idleProfile.clipboardChecks;
		const ULONGLONG checkCommandBefore = StartupTrace::UiCheckCommandCount();
		const ULONGLONG selectionContainerBefore = StartupTrace::UiSelectionContainerQueryCount();
		const ULONGLONG selectionContextContainerBefore = StartupTrace::UiSelectionContextContainerQueryCount();
		const ULONGLONG comBefore = StartupTrace::UiComCallCount();
		const ULONGLONG started = ::GetTickCount64();
		BOOL handled = FALSE;
		for (int index = 0; index < caretMoves; ++index)
		{
			if (!selectParagraph(index, false)) { output.Close(); ::PostQuitMessage(1); return 0; }
			OnEdSelChange(0, 0, NULL, handled); OnIdle();
		}
		for (int index = 0; index < selectionChanges; ++index)
		{
			if (!selectParagraph(index, true)) { output.Close(); ::PostQuitMessage(1); return 0; }
			OnEdSelChange(0, 0, NULL, handled); OnIdle();
		}
		for (int index = 0; index < typingEdits; ++index)
		{
			MSHTML::IHTMLElementPtr paragraph(paragraphs->item(_variant_t(static_cast<long>(index % paragraphs->length)), _variant_t()));
			_bstr_t text(paragraph->innerText);
			CString edited(static_cast<const wchar_t*>(text)); edited += L" x";
			paragraph->innerText = _bstr_t(static_cast<const wchar_t*>(edited));
			OnEdChange(0, 0, NULL, handled); OnIdle();
		}
		const ULONGLONG interactionIdleCycles = g_idleProfile.count - idleBefore;
		const ULONGLONG interactionElapsed = ::GetTickCount64() - started;
		const ULONGLONG idleBeforeStable = g_idleProfile.count;
		const ULONGLONG commandBeforeStable = g_idleProfile.commandUpdates;
		const ULONGLONG selectionBeforeStable = g_idleProfile.selectionUpdates;
		const ULONGLONG toolbarBeforeStable = g_idleProfile.toolbarUpdates;
		const ULONGLONG checkCommandBeforeStable = StartupTrace::UiCheckCommandCount();
		const ULONGLONG comBeforeStable = StartupTrace::UiComCallCount();
		for (int cycle = 0; cycle < stableIdleCycles; ++cycle)
			OnIdle();

		CStringA report;
		report.Format("caret_moves\t%d\r\nselection_changes\t%d\r\ntyping_edits\t%d\r\ninteraction_idle_cycles\t%I64u\r\ninteraction_elapsed_ms\t%I64u\r\ncommand_state_updates\t%I64u\r\nselection_context_builds\t%I64u\r\nselection_container_queries\t%I64u\r\nselection_context_container_queries\t%I64u\r\ntoolbar_updates\t%I64u\r\nfile_fingerprint_checks\t%I64u\r\nclipboard_checks\t%I64u\r\ncheck_command_calls\t%I64u\r\njs_com_calls\t%I64u\r\nstable_idle_cycles\t%I64u\r\nstable_command_state_updates\t%I64u\r\nstable_selection_context_builds\t%I64u\r\nstable_toolbar_updates\t%I64u\r\nstable_check_command_calls\t%I64u\r\nstable_js_com_calls\t%I64u\r\n",
			caretMoves, selectionChanges, typingEdits, interactionIdleCycles, interactionElapsed,
			g_idleProfile.commandUpdates - commandBefore, g_idleProfile.selectionUpdates - selectionBefore,
			StartupTrace::UiSelectionContainerQueryCount() - selectionContainerBefore,
			StartupTrace::UiSelectionContextContainerQueryCount() - selectionContextContainerBefore,
			g_idleProfile.toolbarUpdates - toolbarBefore, g_idleProfile.fileChecks - fileBefore,
			g_idleProfile.clipboardChecks - clipboardBefore, StartupTrace::UiCheckCommandCount() - checkCommandBefore,
			StartupTrace::UiComCallCount() - comBefore, g_idleProfile.count - idleBeforeStable,
			g_idleProfile.commandUpdates - commandBeforeStable, g_idleProfile.selectionUpdates - selectionBeforeStable,
			g_idleProfile.toolbarUpdates - toolbarBeforeStable, StartupTrace::UiCheckCommandCount() - checkCommandBeforeStable,
			StartupTrace::UiComCallCount() - comBeforeStable);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Flush(); output.Close();
		::PostQuitMessage(written == static_cast<DWORD>(report.GetLength()) ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"spellcheck-local-edit"))
	{
		wchar_t mutationValue[32] = {}; ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_SPELLCHECK_MUTATION", mutationValue, _countof(mutationValue));
		const CString mutation(mutationValue[0] ? mutationValue : L"direct");
		const bool formatting = mutation == L"formatting", script = mutation == L"script", dense = mutation == L"dense-misspellings", largeParagraph = mutation == L"large-paragraph" || dense;
		MSHTML::IHTMLBodyElementPtr body(m_doc->m_body.Document() ? MSHTML::IHTMLBodyElementPtr(m_doc->m_body.Document()->body) : MSHTML::IHTMLBodyElementPtr());
		MSHTML::IHTMLElementCollectionPtr paragraphs(body ? MSHTML::IHTMLElementCollectionPtr(MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(L"P")) : MSHTML::IHTMLElementCollectionPtr());
		MSHTML::IHTMLElementPtr paragraph(paragraphs && paragraphs->length ? MSHTML::IHTMLElementPtr(paragraphs->item(_variant_t(paragraphs->length - 1), _variant_t())) : MSHTML::IHTMLElementPtr());
		if (!body || !paragraph || !m_Speller || (!formatting && !script && !largeParagraph && mutation != L"direct")) { output.Close(); ::PostQuitMessage(1); return 0; }
		m_doc->m_body.SetFocus(); MSHTML::IHTMLTxtRangePtr range(body->createTextRange());
		if (!range) { output.Close(); ::PostQuitMessage(1); return 0; }
		range->moveToElementText(paragraph); range->collapse(VARIANT_TRUE);
		bool nonEmptySelection = false;
		if (formatting) { const long movedStart = range->moveStart(L"character", 1); const long movedEnd = range->moveEnd(L"character", 4); _bstr_t selected(range->text); nonEmptySelection = movedStart == 1 && movedEnd > 0 && selected.length() > 0; if (!nonEmptySelection) { output.Close(); ::PostQuitMessage(1); return 0; } }
		else if (range->move(L"character", 1) != 1) { output.Close(); ::PostQuitMessage(1); return 0; }
		range->select(); m_Speller->SetEnabled(true); _Settings.SetHighlightMisspells(true); m_Speller->ResetTestDiagnostics();
		bool domChanged = false;
		const ULONGLONG spellStarted = ::GetTickCount64();
		if (formatting)
		{
			SendMessage(WM_COMMAND, MAKEWPARAM(ID_EDIT_ITALIC, 0), 0); const ULONGLONG deadline = ::GetTickCount64() + 2000; while (::GetTickCount64() < deadline) { MSG message = {}; while (::PeekMessage(&message, NULL, 0, 0, PM_REMOVE)) { ::TranslateMessage(&message); ::DispatchMessage(&message); } _bstr_t html(paragraph->innerHTML); CString upper(static_cast<const wchar_t*>(html)); upper.MakeUpper(); if (upper.Find(L"<EM") >= 0) break; ::Sleep(1); } _bstr_t html(paragraph->innerHTML); CString upper(static_cast<const wchar_t*>(html)); upper.MakeUpper(); domChanged = nonEmptySelection && upper.Find(L"<EM") >= 0;
		}
		else if (script)
		{
			wchar_t tempDirectory[MAX_PATH] = {}; wchar_t scriptPath[MAX_PATH] = {};
			const bool pathReady = ::GetTempPathW(_countof(tempDirectory), tempDirectory) > 0 && ::GetTempFileNameW(tempDirectory, L"fbs", 0, scriptPath) != 0;
			// DOM writes precede the queued RANGE_SINK notification that triggers spellcheck.
			const char source[] = "function Run(){var r=document.selection.createRange();var p=r.parentElement();while(p&&p.tagName!='P')p=p.parentElement();if(!p)throw new Error('paragraph');p.innerText=p.innerText+' scriptedit';}";
			if (pathReady) { HANDLE scriptFile = ::CreateFileW(scriptPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL); DWORD written = 0; const bool saved = scriptFile != INVALID_HANDLE_VALUE && ::WriteFile(scriptFile, source, static_cast<DWORD>(sizeof(source) - 1), &written, NULL) && written == sizeof(source) - 1; if (scriptFile != INVALID_HANDLE_VALUE) ::CloseHandle(scriptFile); if (saved) { FbeScriptDiagnostics::ScopedDialogSuppression suppressDialogs; m_doc->RunScript(scriptPath); const ULONGLONG deadline = ::GetTickCount64() + 2000; while (::GetTickCount64() < deadline) { _bstr_t current(paragraph->innerText); if (CString(static_cast<const wchar_t*>(current)).Find(L"scriptedit") >= 0 && m_Speller->GetTestCheckElementCalls() > 0) break; MSG message = {}; while (::PeekMessage(&message, NULL, 0, 0, PM_REMOVE)) { ::TranslateMessage(&message); ::DispatchMessage(&message); } ::Sleep(1); } } ::DeleteFileW(scriptPath); }
			_bstr_t scriptText(paragraph->innerText); CString text(static_cast<const wchar_t*>(scriptText)); domChanged = text.Find(L"scriptedit") >= 0;
		}
		else
		{
			if (dense)
			{
				// Preserve inline boundaries while changing the same paragraph.
				_bstr_t originalHtml(paragraph->innerHTML);
				CString html(static_cast<const wchar_t*>(originalHtml)); html += L" ordinary";
				paragraph->innerHTML = _bstr_t(html);
				_bstr_t updatedText(paragraph->innerText);
				domChanged = CString(static_cast<const wchar_t*>(updatedText)).Right(8) == L"ordinary";
			}
			else
			{
				_bstr_t original(paragraph->innerText); CString changed(static_cast<const wchar_t*>(original)); changed += largeParagraph ? L" largeedit" : L" localedit"; paragraph->innerText = _bstr_t(static_cast<const wchar_t*>(changed)); _bstr_t updated(paragraph->innerText); domChanged = CString(static_cast<const wchar_t*>(updated)).Find(largeParagraph ? L"largeedit" : L"localedit") >= 0;
			}
		}
		if (!formatting && !script) { BOOL handled = FALSE; OnEdChange(0, 0, NULL, handled); }
		const ULONGLONG spellElapsed = ::GetTickCount64() - spellStarted;
		CStringA row; row.Format("paragraph_count\t%ld\r\ncheck_element_calls\t%ld\r\nvisited_paragraphs\t%ld\r\ndom_changed\t%d\r\n", paragraphs->length, m_Speller->GetTestCheckElementCalls(), m_Speller->GetTestVisitedParagraphs(), domChanged ? 1 : 0);
		if (dense)
		{
			const long id = MSHTML::IHTMLUniqueNamePtr(paragraph)->uniqueNumber;
			const size_t marked = m_Speller->TestHighlightedWords(id, L"largeword");
			const size_t segments = m_Speller->GetTestHighlightCount(id);
			const bool rangesCorrect = marked == 20000;
			const ULONGLONG refreshStarted = ::GetTickCount64();
			m_Speller->CheckCurrentPage();
			const ULONGLONG refreshElapsed = ::GetTickCount64() - refreshStarted;
			const size_t refreshed = m_Speller->TestHighlightedWords(id, L"largeword");
			paragraph->innerText = L"ordinary paragraph";
			m_Speller->CheckElement(paragraph, id);
			const size_t cleared = m_Speller->GetTestHighlightCount(id);
			CStringA denseRow;
			denseRow.Format("highlights\t%Iu\r\nrefreshed_highlights\t%Iu\r\ncleared_highlights\t%Iu\r\nspell_elapsed_ms\t%I64u\r\nrefresh_elapsed_ms\t%I64u\r\nranges_correct\t%d\r\nsegments\t%Iu\r\n", marked, refreshed, cleared, spellElapsed, refreshElapsed, rangesCorrect ? 1 : 0, segments);
			row += denseRow;
		}
		DWORD written = 0; output.Write(row, static_cast<DWORD>(row.GetLength()), &written); output.Close(); ::PostQuitMessage(domChanged ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"spellcheck-scroll"))
	{
		if (!m_doc || !m_doc->m_body.Document() || !m_Speller) { output.Close(); ::PostQuitMessage(1); return 0; }
		m_Speller->SetEnabled(true); m_Speller->ResetTestDiagnostics();
		InvalidateUi(UiDirtyAll); m_sel_changed = true; OnIdle();
		const ULONGLONG commands = g_idleProfile.commandUpdates, selections = g_idleProfile.selectionUpdates, toolbars = g_idleProfile.toolbarUpdates;
		m_doc->m_body.OnScroll(NULL);
		MSG message = {}; while (::PeekMessage(&message, m_hWnd, AU::WM_BODY_SCROLL, AU::WM_BODY_SCROLL, PM_REMOVE)) ::DispatchMessage(&message);
		OnIdle();
		const long scrollChecks = m_Speller->GetTestCheckScrollCalls();
		const ULONGLONG commandDelta = g_idleProfile.commandUpdates - commands, selectionDelta = g_idleProfile.selectionUpdates - selections, toolbarDelta = g_idleProfile.toolbarUpdates - toolbars;
		m_doc->MarkSavePoint();
		MSHTML::IHTMLDocument3Ptr document(m_doc->m_body.Document());
		MSHTML::IHTMLElementPtr body(document ? document->getElementById(L"fbw_body") : NULL);
		MSHTML::IHTMLElementCollectionPtr paragraphs(body ? MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(L"P") : NULL);
		MSHTML::IHTMLElementPtr paragraph(paragraphs && paragraphs->length ? paragraphs->item(_variant_t(0L), _variant_t()) : NULL);
		const CString original = paragraph ? CString(static_cast<LPCWSTR>(paragraph->innerText)) : CString();
		m_Speller->ClearAllMarks();
		m_Speller->ResetTestDiagnostics();
		m_Speller->CheckCurrentPage();
		const long initiallyChecked = m_Speller->GetTestRecheckedParagraphs();
		const size_t initialMarks = m_Speller->GetTestHighlightCount();
		m_Speller->ResetTestDiagnostics();
		m_Speller->CheckCurrentPage();
		const bool reused = initiallyChecked > 0 && m_Speller->GetTestVisitedParagraphs() > 0 &&
			m_Speller->GetTestRecheckedParagraphs() == 0 && m_Speller->GetTestHighlightCount() == initialMarks &&
			!m_doc->DocChanged();
		CStringA cacheTimings;
		MSHTML::IHTMLWindow2Ptr scrollWindow(m_doc->m_body.Document()->parentWindow);
		LARGE_INTEGER frequency = {};
		if (scrollWindow && ::QueryPerformanceFrequency(&frequency)) {
			auto measureReturnToPage = [&](bool cached) {
				scrollWindow->scrollTo(0, 0);
				m_Speller->CheckCurrentPage();
				scrollWindow->scrollTo(0, 600);
				m_Speller->CheckCurrentPage();
				scrollWindow->scrollTo(0, 0);
				if (!cached) m_Speller->ResetPageCacheForTest();
				LARGE_INTEGER before = {}, after = {};
				::QueryPerformanceCounter(&before);
				m_Speller->CheckCurrentPage();
				::QueryPerformanceCounter(&after);
				return (after.QuadPart - before.QuadPart) * 1000000 / frequency.QuadPart;
			};
			for (int repeat = 0; repeat < 6; ++repeat) {
				const bool cachedFirst = repeat % 2 != 0;
				const auto first = measureReturnToPage(cachedFirst);
				const auto second = measureReturnToPage(!cachedFirst);
				if (repeat != 0)
					cacheTimings.AppendFormat("spell_uncached_us_%d\t%I64d\r\nspell_cached_us_%d\t%I64d\r\n",
						repeat, cachedFirst ? second : first, repeat, cachedFirst ? first : second);
			}
		}
		if (paragraph) paragraph->insertAdjacentText(L"beforeEnd", L" unsaved spelling test");
		const bool dirtyBeforeSpell = m_doc->DocChanged();
		m_Speller->ResetTestDiagnostics();
		m_Speller->CheckCurrentPage();
		const bool expiredAfterEdit = m_Speller->GetTestRecheckedParagraphs() > 0;
		if (m_doc->m_body.Document()->parentWindow) m_doc->m_body.Document()->parentWindow->scrollTo(0, 10000);
		m_Speller->CheckCurrentPage();
		const bool dirtyPreserved = dirtyBeforeSpell && m_doc->DocChanged();
		const bool contentPreserved = paragraph && CString(static_cast<LPCWSTR>(paragraph->innerText)) == original + L" unsaved spelling test";
		CStringA report;
		report.Format("spell_scroll_checks\t%ld\r\ncommand_state_updates\t%I64u\r\nselection_context_builds\t%I64u\r\ntoolbar_updates\t%I64u\r\nspell_dirty_preserved\t%d\r\nspell_content_preserved\t%d\r\nspell_cache_reused\t%d\r\nspell_cache_expired_after_edit\t%d\r\n",
			scrollChecks, commandDelta, selectionDelta, toolbarDelta, dirtyPreserved, contentPreserved, reused, expiredAfterEdit);
		report += cacheTimings;
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Close();
		::PostQuitMessage(written == static_cast<DWORD>(report.GetLength()) && dirtyPreserved && contentPreserved && reused && expiredAfterEdit ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"clipboard-fallback"))
	{
		const unsigned char pixels[] = { 0, 0, 255, 0 }; HBITMAP bitmap = ::CreateBitmap(1, 1, 1, 32, pixels);
		if (!bitmap || !::OpenClipboard(m_hWnd) || !::EmptyClipboard() || !::SetClipboardData(CF_BITMAP, bitmap)) { if (bitmap) ::DeleteObject(bitmap); output.Close(); ::PostQuitMessage(1); return 0; }
		::CloseClipboard(); m_clipboard_listener_registered = false; m_clipboard_has_bitmap = false; m_clipboard_fallback_check_started = false;
		const ULONGLONG checks = g_idleProfile.clipboardChecks; OnIdle();
		CStringA report; report.Format("clipboard_checks\t%I64u\r\nbitmap_detected\t%d\r\n", g_idleProfile.clipboardChecks - checks, m_clipboard_has_bitmap ? 1 : 0);
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written); output.Close(); ::PostQuitMessage(written == static_cast<DWORD>(report.GetLength()) ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"smart-spellcheck-performance"))
	{
		FILETIME now{}, created{}, exited{}, kernel{}, user{};
		::GetSystemTimeAsFileTime(&now);
		const HANDLE process = ::GetCurrentProcess();
		const auto ticks = [](FILETIME t) { return (static_cast<ULONGLONG>(t.dwHighDateTime) << 32) | t.dwLowDateTime; };
		const auto openMs = ::GetProcessTimes(process, &created, &exited, &kernel, &user)
			? (ticks(now) - ticks(created)) / 10000 : 0;
		LARGE_INTEGER frequency{};
		if (!m_doc || !m_doc->m_body.Document() || !::QueryPerformanceFrequency(&frequency))
		{
			output.Close(); ::PostQuitMessage(1); return 0;
		}
		ShowView(BODY);
		const auto document = m_doc->m_body.Document();
		if (!m_Speller)
		{
			m_Speller = new CSpeller(U::GetProgDir() + L"Dict\\");
			m_Speller->SetFrame(m_hWnd);
			m_Speller->AttachDocument(document);
		}
		m_Speller->SetEnabled(true);
		m_Speller->SetCheckRussianYoUsage(false);
		const auto window = document->parentWindow;
		const MSHTML::IHTMLElement2Ptr body(MSHTML::IHTMLDocument3Ptr(document)->getElementById(L"fbw_body"));
		const MSHTML::IHTMLElementCollectionPtr paragraphs(body->getElementsByTagName(L"P"));
		const MSHTML::IHTMLElementPtr paragraph(paragraphs->item(_variant_t(0L), _variant_t()));
		const _bstr_t original(paragraph->innerText);
		const auto measure = [&](auto work) {
			LARGE_INTEGER before{}, after{};
			::QueryPerformanceCounter(&before);
			work();
			::QueryPerformanceCounter(&after);
			return (after.QuadPart - before.QuadPart) * 1000000 / frequency.QuadPart;
		};
		CStringA report("mode,trial,open_ms,refresh_us,local_edit_us,scroll_us,hunspell_spell,hunspell_suggest,working_set_bytes,private_bytes,gdi,user,segments,styles_created\n");
		for (int trial = 0; trial < 3; ++trial)
			for (int index = 0; index < 3; ++index)
			{
				const int mode = (trial + index) % 3;
				m_Speller->SetHighlightMisspells(false);
				window->scrollTo(0, 0);
				paragraph->innerText = original;
				m_Speller->SetSmartSpellcheck({SmartSpellcheck::ParseStyle(mode), mode != 0, mode != 0});
				m_Speller->StartTestHunspellCount();
				const auto stylesBefore = m_Speller->GetTestSmartRenderStyleCreations();
				const auto refresh = measure([&] { m_Speller->SetHighlightMisspells(true); });
				const auto stylesCreated = m_Speller->GetTestSmartRenderStyleCreations() - stylesBefore;
				const auto edit = measure([&] {
					paragraph->insertAdjacentText(L"beforeEnd", L" localedit");
					m_Speller->CheckElement(paragraph, -1);
				});
				const auto scroll = measure([&] {
					window->scrollTo(0, 1000);
					m_Speller->CheckCurrentPage();
					window->scrollTo(0, 0);
					m_Speller->CheckCurrentPage();
				});
				const auto calls = m_Speller->EndTestHunspellCount();
				PROCESS_MEMORY_COUNTERS_EX memory{};
				memory.cb = sizeof(memory);
				::GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), memory.cb);
				report.AppendFormat("%d,%d,%llu,%lld,%lld,%lld,%d,%d,%Iu,%Iu,%lu,%lu,%Iu,%u\n",
					mode, trial, openMs, refresh, edit, scroll, calls.spell, calls.suggest,
					memory.WorkingSetSize, memory.PrivateUsage,
					::GetGuiResources(process, GR_GDIOBJECTS), ::GetGuiResources(process, GR_USEROBJECTS),
					m_Speller->GetTestHighlightCount(), stylesCreated);
			}
		DWORD written = 0;
		output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
		output.Close();
		::PostQuitMessage(0);
		return 0;
	}
	if (IsFbeTestScenario(L"smart-spellcheck-settings-read"))
	{
		const SmartSpellcheck::Options expected{SmartSpellcheck::Style::Combined, true, true};
		const bool passed = _Settings.GetSmartSpellcheck() == expected;
		CStringA report;
		report.Format("SpellSettingsPersistenceTests=%s\nresult=%s\n", passed ? "PASS" : "FAIL",
			passed ? "pass" : "fail");
		DWORD written = 0;
		output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
		output.Close();
		::PostQuitMessage(passed ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"smart-spellcheck-rendering"))
	{
		if (!m_doc || !m_doc->m_body.Document()) { output.Close(); ::PostQuitMessage(1); return 0; }
		ShowView(BODY);
		const auto document = m_doc->m_body.Document();
		if (!m_Speller)
		{
			m_Speller = new CSpeller(U::GetProgDir() + L"Dict\\");
			m_Speller->SetFrame(m_hWnd);
			m_Speller->AttachDocument(document);
		}
		m_Speller->SetEnabled(true);
		m_Speller->SetHighlightMisspells(true);
		const MSHTML::IHTMLElement2Ptr body(document->body);
		const MSHTML::IHTMLElementCollectionPtr paragraphs(body->getElementsByTagName(L"P"));
		const MSHTML::IHTMLElementPtr paragraph(paragraphs->item(_variant_t(paragraphs->length - 1), _variant_t()));
		const long id = MSHTML::IHTMLUniqueNamePtr(paragraph)->uniqueNumber;
		const auto html = [&]() { return CString(static_cast<LPCWSTR>(document->body->outerHTML)); };
		const CString initialHtml = html();
		const bool initialDirty = m_doc->DocChanged();
		const bool initialUndo = m_Speller->GetUndoState();
		const SmartSpellcheck::Options classic{};
		const SmartSpellcheck::Options point{SmartSpellcheck::Style::Letters, false, true};
		const SmartSpellcheck::Options combined{SmartSpellcheck::Style::Combined, true, true};
		wchar_t artifactDirectory[MAX_PATH]{};
		const DWORD artifactLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_SPELL_PNG_DIR",
			artifactDirectory, _countof(artifactDirectory));
		const bool capture = artifactLength > 0 && artifactLength < _countof(artifactDirectory);
		int images = 0;
		const auto saveImage = [&](int width, int height, LPCWSTR name, auto draw) {
			CImage image;
			if (width <= 0 || height <= 0 || !image.Create(width, height, 24)) return;
			const HDC target = image.GetDC();
			if (!target) return;
			const RECT bounds{0, 0, width, height};
			::FillRect(target, &bounds, ::GetSysColorBrush(COLOR_WINDOW));
			const bool drawn = draw(target, bounds);
			image.ReleaseDC();
			if (drawn && SUCCEEDED(image.Save(CString(artifactDirectory) + L"\\" + name))) ++images;
		};
		const auto render = [&](SmartSpellcheck::Options options) {
			m_Speller->SetSmartSpellcheck(options);
			m_Speller->CheckElement(paragraph, id);
			if (capture && images < 3)
			{
				const LPCWSTR names[] = {L"classic.png", L"letters.png", L"combined.png"};
				saveImage(640, 200, names[static_cast<int>(options.style)], [&](HDC target, const RECT& rect) {
					return SUCCEEDED(::OleDraw(document, DVASPECT_CONTENT, target, &rect));
				});
			}
			return m_Speller->GetTestHighlightCount(id);
		};
		const bool whole = render(classic) == 1 &&
			m_Speller->TestHighlightedWords(id, L"\u043a\u043d\u0438\u0433a") == 1;
		const bool letters = render(point) == 1 && m_Speller->TestHighlightedWords(id, L"a") == 1;
		const bool both = render(combined) == 2;
		const bool noAccumulation = render(combined) == 2;
		const auto existingStyles = m_Speller->GetTestSmartRenderStyleCreations();
		const bool reusedStyles = render(classic) == 1 && render(point) == 1 && render(combined) == 2 &&
			m_Speller->GetTestSmartRenderStyleCreations() == existingStyles;
		m_Speller->SetHighlightMisspells(false);
		const bool cleared = m_Speller->GetTestHighlightCount() == 0;
		const bool preserved = html() == initialHtml && m_doc->DocChanged() == initialDirty &&
			m_Speller->GetUndoState() == initialUndo;
		const bool defaults = _Settings.GetSmartSpellcheck() == classic;
		_Settings.SetSmartSpellcheck(combined);
		if (capture)
		{
			CSettingsSpellingPage page;
			if (page.Create(m_hWnd))
			{
				RECT client{};
				page.GetClientRect(&client);
				saveImage(client.right, client.bottom, L"settings.png", [&](HDC target, const RECT&) {
					page.SendMessage(WM_PRINT, reinterpret_cast<WPARAM>(target), PRF_CLIENT | PRF_CHILDREN | PRF_ERASEBKGND);
					return true;
				});
				page.DestroyWindow();
			}
		}
		CString settingsError;
		const bool saved = _Settings.TrySave(settingsError);
		const bool passed = whole && letters && both && noAccumulation && reusedStyles && cleared && preserved && defaults && saved;
		CStringA report;
		report.Format("SpellHighlightRenderingTests=%s\nclassic=%d\nletters=%d\ncombined=%d\n"
			"no-accumulation=%d\nstyles-reused=%d\ncleared=%d\npreserved=%d\ndefaults=%d\nsaved=%d\nimages=%d\nresult=%s\n", passed ? "PASS" : "FAIL",
			whole, letters, both, noAccumulation, reusedStyles, cleared, preserved, defaults, saved, images, passed ? "pass" : "fail");
		DWORD written = 0;
		output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
		output.Close();
		::PostQuitMessage(passed ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"smart-spellcheck-switch-document"))
	{
		wchar_t nextPath[MAX_PATH]{};
		const DWORD nextLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_SPELL_NEXT_FILE",
			nextPath, _countof(nextPath));
		const auto document = m_doc ? m_doc->m_body.Document() : MSHTML::IHTMLDocument2Ptr{};
		if (!document || !nextLength || nextLength >= _countof(nextPath))
		{
			output.Close(); ::PostQuitMessage(1); return 0;
		}

		const SmartSpellcheck::Options point{SmartSpellcheck::Style::Letters, false, true};
		_Settings.SetUseSpellChecker(true);
		_Settings.SetSmartSpellcheck(point);
		_Settings.SetHighlightMisspells(false);
		if (!m_Speller || !m_Speller->Enabled())
			AttachDocument(m_doc, true);
		ShowView(BODY);
		m_Speller->SetSmartSpellcheck(point);
		m_Speller->SetHighlightMisspells(true);
		const auto findParagraph = [](const MSHTML::IHTMLDocument2Ptr& html, LPCWSTR id) {
			return MSHTML::IHTMLDocument3Ptr(html)->getElementById(_bstr_t(id));
		};
		const auto firstParagraph = findParagraph(document, L"spell-first");
		if (!firstParagraph)
		{
			output.Close(); ::PostQuitMessage(1); return 0;
		}
		const long firstId = MSHTML::IHTMLUniqueNamePtr(firstParagraph)->uniqueNumber;
		m_Speller->CheckElement(firstParagraph, firstId);
		const bool markedBefore = m_Speller->GetTestHighlightCount(firstId) == 1 &&
			m_Speller->TestHighlightedWords(firstId, L"a") == 1;

		m_Speller->SetEnabled(false);
		m_Speller->HighlightMisspells();
		const bool disabled = m_Speller->GetTestHighlightCount() == 0;
		m_Speller->SetEnabled(true);
		auto caret = MSHTML::IHTMLBodyElementPtr(document->body)->createTextRange();
		caret->moveToElementText(firstParagraph);
		caret->collapse(VARIANT_TRUE);
		caret->select();
		BOOL handled = FALSE;
		OnSpellCheck(0, ID_TOOLS_SPELLCHECK, nullptr, handled);
		HWND dialog = nullptr;
		::EnumThreadWindows(::GetCurrentThreadId(), [](HWND hwnd, LPARAM context) -> BOOL {
			if (!::GetDlgItem(hwnd, IDC_SPELL_REPLACEMENT) || !::GetDlgItem(hwnd, IDC_SPELL_SUGG_LIST))
				return TRUE;
			*reinterpret_cast<HWND*>(context) = hwnd;
			return FALSE;
		}, reinterpret_cast<LPARAM>(&dialog));

		const bool opened = dialog && !DocChanged() && LoadFile(nextPath) == OK &&
			m_doc && m_doc->m_body.Document() && m_doc->m_body.Document() != document;
		const bool closed = opened && !::IsWindow(dialog);
		const bool cleared = opened && m_Speller->GetTestHighlightCount() == 0;
		bool markedNext = false;
		bool preserved = false;
		if (cleared)
		{
			const auto nextDocument = m_doc->m_body.Document();
			const auto nextParagraph = findParagraph(nextDocument, L"spell-next");
			if (nextParagraph)
			{
				const long nextId = MSHTML::IHTMLUniqueNamePtr(nextParagraph)->uniqueNumber;
				const CString before(static_cast<LPCWSTR>(nextDocument->body->outerHTML));
				const bool dirty = DocChanged();
				const bool undo = m_Speller->GetUndoState();
				m_Speller->SetHighlightMisspells(true);
				m_Speller->CheckElement(nextParagraph, nextId);
				markedNext = m_Speller->GetTestHighlightCount(nextId) == 1 &&
					m_Speller->TestHighlightedWords(nextId, L"o") == 1;
				preserved = before == static_cast<LPCWSTR>(nextDocument->body->outerHTML) &&
					DocChanged() == dirty && m_Speller->GetUndoState() == undo;
			}
		}

		const bool passed = markedBefore && disabled && opened && closed && cleared && markedNext && preserved;
		CStringA report;
		report.Format("marks-before-switch=%d\ndisabled=%d\ndialog-opened=%d\nswitched=%d\n"
			"previous-dialog-closed=%d\nprevious-marks-cleared=%d\nnew-mark=%d\npreserved=%d\nresult=%s\n",
			markedBefore, disabled, dialog != nullptr, opened, closed, cleared, markedNext, preserved,
			passed ? "pass" : "fail");
		DWORD written = 0;
		output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
		output.Close();
		::PostQuitMessage(passed ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"spellcheck-russian-yo"))
	{
		// Exercise the production CSpeller path after the Russian document has
		// selected its dictionary.  The test deliberately does not duplicate the
		// normalization performed by SpellCheck().
		if (!m_doc || !m_doc->m_body.Document())
		{
			output.Close(); ::PostQuitMessage(1); return 0;
		}
		if (!m_Speller)
		{
			m_Speller = new CSpeller(U::GetProgDir() + L"Dict\\");
			m_Speller->SetFrame(m_hWnd);
			m_Speller->AttachDocument(m_doc->m_body.Document());
		}
		m_Speller->SetDocumentLanguage();
		struct SpellCase { const char* name; LPCWSTR word; };
		const SpellCase cases[] = {
			{ "lower-e", L"ежик" }, { "lower-yo", L"ёжик" },
			{ "upper-e", L"Ежик" }, { "upper-yo", L"Ёжик" },
			{ "accent-e", L"е\u0301жик" }, { "accent-yo", L"ё\u0301жик" }
		};
		CStringA header("case\tspell_result\texpected\r\n");
		DWORD written = 0; output.Write(header, static_cast<DWORD>(header.GetLength()), &written);
		bool passed = true;
		for (size_t index = 0; index < _countof(cases); ++index)
		{
			const SPELL_RESULT result = m_Speller->SpellCheck(CString(cases[index].word));
			const bool accepted = result == SPELL_OK;
			CStringA row; row.Format("%s\t%d\t1\r\n", cases[index].name, accepted ? 1 : 0);
			output.Write(row, static_cast<DWORD>(row.GetLength()), &written);
			passed = passed && accepted;
		}
		output.Close(); ::PostQuitMessage(passed ? 0 : 1); return 0;
	}
	if (IsFbeTestScenario(L"spellcheck-russian-yo-usage"))
	{
		if (!m_doc || !m_doc->m_body.Document()) { output.Close(); ::PostQuitMessage(1); return 0; }
		if (!m_Speller)
		{
			m_Speller = new CSpeller(U::GetProgDir() + L"Dict\\");
			m_Speller->SetFrame(m_hWnd);
			m_Speller->AttachDocument(m_doc->m_body.Document());
		}
		m_Speller->SetEnabled(true);
		m_Speller->SetDocumentLanguage();
		MSHTML::IHTMLBodyElementPtr body(m_doc->m_body.Document()->body);
		MSHTML::IHTMLElementCollectionPtr paragraphs(body ? MSHTML::IHTMLElementCollectionPtr(MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(L"P")) : MSHTML::IHTMLElementCollectionPtr());
		MSHTML::IHTMLElementPtr paragraph(paragraphs && paragraphs->length ? MSHTML::IHTMLElementPtr(paragraphs->item(_variant_t(paragraphs->length - 1), _variant_t())) : MSHTML::IHTMLElementPtr());
		if (!paragraph) { output.Close(); ::PostQuitMessage(1); return 0; }
		const CString before(static_cast<const wchar_t*>(_bstr_t(m_doc->m_body.Document()->body->outerHTML)));
		const bool undoBefore = m_Speller->GetUndoState();
		m_Speller->SetCheckRussianYoUsage(false);
		const bool legacy = m_Speller->SpellCheck(L"газёта") == SPELL_OK &&
			m_Speller->CheckWord(L"газёта") == SPELL_OK;
		m_Speller->SetCheckRussianYoUsage(true);
		CString accentCorrection, hyphenCorrection, titleCorrection;
		const bool detected = m_Speller->CheckWord(L"газёта") == SPELL_YO_WARNING &&
			m_Speller->CheckWord(L"дёлал") == SPELL_YO_WARNING &&
			m_Speller->CheckRussianYoUsage(L"газёта\u0301", &accentCorrection) &&
			m_Speller->CheckRussianYoUsage(L"газё\u00ADта", &hyphenCorrection) &&
			m_Speller->CheckRussianYoUsage(L"Газёта", &titleCorrection) &&
			accentCorrection == L"газета\u0301" && hyphenCorrection == L"газе\u00ADта" &&
			titleCorrection == L"Газета";
		bool correct = true;
		for(LPCWSTR word : { L"ёжик", L"ёлка", L"ребёнок", L"сёстры", L"шёл" })
			correct = correct && m_Speller->CheckWord(word) == SPELL_OK;
		const bool ambiguous = m_Speller->CheckWord(L"всё") == SPELL_OK &&
			m_Speller->CheckWord(L"все") == SPELL_OK &&
			m_Speller->CheckWord(L"берёг") == SPELL_OK &&
			m_Speller->CheckWord(L"берег") == SPELL_OK;
		m_Speller->ClearAllMarks();
		m_Speller->CheckElement(paragraph, -1);
		const bool marked = m_Speller->GetTestHighlightCount() == 2;
		m_Speller->SetCheckRussianYoUsage(false);
		const bool cleared = m_Speller->GetTestHighlightCount() == 0 &&
			m_Speller->CheckWord(L"газёта") == SPELL_OK;
		m_Speller->SetCheckRussianYoUsage(true);
		wchar_t customPath[MAX_PATH] = {};
		const DWORD customLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_YO_CUSTOM_PATH",
			customPath, _countof(customPath));
		bool custom = false, lockedCustom = false;
		if(customLength > 0 && customLength < _countof(customPath))
		{
			m_Speller->SetCustomDictionary(customPath, 1251);
			custom = m_Speller->CheckWord(L"газёта") == SPELL_OK &&
				m_Speller->CheckWord(L"газёта\u0301") == SPELL_OK &&
				m_Speller->CheckWord(L"дёлал") == SPELL_YO_WARNING;
			HANDLE lock = ::CreateFileW(customPath, GENERIC_READ, FILE_SHARE_WRITE | FILE_SHARE_DELETE,
				nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
			if (lock != INVALID_HANDLE_VALUE) {
				LegacyTodoTest::MessageProbe messages;
				m_Speller->SetCustomDictionary(customPath, 1251);
				m_Speller->AddToDictionary(L"фбестестовоеслово");
				lockedCustom = messages.timer != 0 && LegacyTodoTest::messageCount == 1;
				::CloseHandle(lock);
			}
			m_Speller->SetCustomDictionary(L"", CP_UTF8);
		}
		m_Speller->IgnoreAll(L"газёта");
		const bool ignored = m_Speller->CheckWord(L"газёта") == SPELL_OK &&
			m_Speller->CheckWord(L"дёлал") == SPELL_YO_WARNING;
		const bool unchanged = before == CString(static_cast<const wchar_t*>(_bstr_t(m_doc->m_body.Document()->body->outerHTML))) &&
			undoBefore == m_Speller->GetUndoState();
		CStringA queryReport, liveDetails;
		const bool undoQueryContract = SpellerUndoStateRuntimeProbe::Check(queryReport);
		bool undoLiveDisabled = false, undoLiveEnabled = false, undoLiveRestored = false, undoLiveRedo = false, undoLiveFinal = false;
		try {
			ShowView(BODY);
			m_doc->m_body.SetFocus();
			const MSHTML::IHTMLDocument2Ptr document(m_doc->m_body.Document());
			IServiceProviderPtr services(document);
			CComPtr<IOleUndoManager> nativeUndo;
			if (!services) CheckError(E_NOINTERFACE);
			CheckError(services->QueryService(SID_SOleUndoManager, IID_IOleUndoManager, reinterpret_cast<void**>(&nativeUndo)));
			if (!nativeUndo) CheckError(E_NOINTERFACE);
			DWORD state = 0;
			if (nativeUndo->GetOpenParentState(&state) != S_FALSE) CheckError(E_UNEXPECTED);
			// This is an isolated generated fixture. Discard its history before the
			// live smoke so disabled/enabled state cannot come from an older edit.
			CheckError(nativeUndo->DiscardFrom(nullptr));
			const auto html = [&]() { return CString(static_cast<LPCWSTR>(m_doc->m_body.Document()->body->outerHTML)); };
			const CString beforeEdit = html();
			undoLiveDisabled = !m_Speller->GetUndoState();
			MSHTML::IHTMLTxtRangePtr range(MSHTML::IHTMLBodyElementPtr(document->body)->createTextRange());
			if (!range) CheckError(E_UNEXPECTED);
			CheckError(range->moveToElementText(paragraph));
			if (range->findText(L"газёта", 0, 0) != VARIANT_TRUE) CheckError(E_FAIL);
			CheckError(range->select());
			{
				FbeDom::MarkupUndoUnitScope correction(m_doc->m_body.MarkupServices(), L"Spell check correction probe");
				range->text = L"газета";
				correction.Close();
			}
			const CString afterEdit = html();
			undoLiveEnabled = afterEdit != beforeEdit && afterEdit.Find(L"газета") >= 0 &&
				m_Speller->GetUndoState() && nativeUndo->GetOpenParentState(&state) == S_FALSE;
			if (undoLiveEnabled) {
				m_Speller->Undo();
				undoLiveRestored = html() == beforeEdit && !m_Speller->GetUndoState() && nativeUndo->GetOpenParentState(&state) == S_FALSE;
				const HRESULT redone = static_cast<HRESULT>(m_doc->m_body.ExecCommand(IDM_REDO));
				undoLiveRedo = undoLiveRestored && SUCCEEDED(redone) && html() == afterEdit && m_Speller->GetUndoState();
				if (undoLiveRedo) {
					m_Speller->Undo();
					undoLiveFinal = html() == beforeEdit && !m_Speller->GetUndoState() && nativeUndo->GetOpenParentState(&state) == S_FALSE;
				}
			}
		} catch (const _com_error& error) { liveDetails.AppendFormat("speller-undo-live-error=0x%08lX\n", static_cast<unsigned long>(error.Error())); }
		catch (const CAtlException& error) { liveDetails.AppendFormat("speller-undo-live-error=0x%08lX\n", static_cast<unsigned long>(error.m_hr)); }
		catch (const std::bad_alloc&) { liveDetails.AppendFormat("speller-undo-live-error=0x%08lX\n", static_cast<unsigned long>(E_OUTOFMEMORY)); }
		CStringA report;
		report.Format("legacy=%d\ndetected=%d\ncorrect=%d\nambiguous=%d\nmarked=%d\ncleared=%d\ncustom=%d\nlocked-custom=%d\nignored=%d\nunchanged=%d\n",
			legacy, detected, correct, ambiguous, marked, cleared, custom, lockedCustom, ignored, unchanged);
		report += queryReport;
		report.AppendFormat("speller-undo-query-contract=%d\nspeller-undo-live-disabled=%d\nspeller-undo-live-enabled=%d\nspeller-undo-live-restored=%d\nspeller-undo-live-redo=%d\nspeller-undo-live-final=%d\n", undoQueryContract, undoLiveDisabled, undoLiveEnabled, undoLiveRestored, undoLiveRedo, undoLiveFinal);
		report += liveDetails;
		DWORD written = 0; output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
		output.Flush(); output.Close();
		::PostQuitMessage(legacy && detected && correct && ambiguous && marked && cleared && custom && lockedCustom && ignored && unchanged &&
			undoQueryContract && undoLiveDisabled && undoLiveEnabled && undoLiveRestored && undoLiveRedo && undoLiveFinal ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"toolbar-alpha-scale"))
	{
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_LIGHT);
		const int sourceSize = 24;
		BITMAPINFO sourceInfo = {}; sourceInfo.bmiHeader.biSize = sizeof(sourceInfo.bmiHeader); sourceInfo.bmiHeader.biWidth = sourceSize; sourceInfo.bmiHeader.biHeight = -sourceSize; sourceInfo.bmiHeader.biPlanes = 1; sourceInfo.bmiHeader.biBitCount = 24;
		void* sourceBits = NULL; HBITMAP source = ::CreateDIBSection(NULL, &sourceInfo, DIB_RGB_COLORS, &sourceBits, NULL, 0);
		if(!source || !sourceBits) { if(source) ::DeleteObject(source); output.Close(); ::PostQuitMessage(1); return 0; }
		const int sourceStride = ((sourceSize * 24 + 31) / 32) * 4;
		for(int y = 0; y < sourceSize; ++y) for(int x = 0; x < sourceSize; ++x) { BYTE* pixel = static_cast<BYTE*>(sourceBits) + y * sourceStride + x * 3; pixel[0] = 0xFF; pixel[1] = 0x00; pixel[2] = 0xFF; }
		for(int y = 7; y <= 16; ++y) for(int x = 7; x <= 16; ++x) { BYTE* pixel = static_cast<BYTE*>(sourceBits) + y * sourceStride + x * 3; pixel[0] = 80; pixel[1] = 150; pixel[2] = 210; }
		wchar_t artifactDirectory[MAX_PATH] = {}; const DWORD artifactLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_ARTIFACT_DIR", artifactDirectory, _countof(artifactDirectory));
		auto saveStandardToolbarScreenshot = [&](HBITMAP bitmap, int width, int height, UINT dpi, LPCWSTR name) -> bool
		{
			if (artifactLength == 0 || artifactLength >= _countof(artifactDirectory)) return artifactLength == 0;
			DIBSECTION info = {}; if (!bitmap || ::GetObject(bitmap, sizeof(info), &info) != sizeof(info) || !info.dsBm.bmBits) return false;
			BITMAPINFOHEADER header = info.dsBmih; header.biSize = sizeof(header); header.biWidth = width; header.biHeight = -height; header.biPlanes = 1; header.biBitCount = 32; header.biCompression = BI_RGB;
			BITMAPFILEHEADER fileHeader = {}; fileHeader.bfType = 0x4d42; fileHeader.bfOffBits = sizeof(fileHeader) + sizeof(header); fileHeader.bfSize = fileHeader.bfOffBits + width * height * 4;
			CString path; path.Format(L"%s\\%s-%u.bmp", artifactDirectory, name, dpi);
			HANDLE file = ::CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL); DWORD written = 0;
			const bool saved = file != INVALID_HANDLE_VALUE && ::WriteFile(file, &fileHeader, sizeof(fileHeader), &written, NULL) && written == sizeof(fileHeader) && ::WriteFile(file, &header, sizeof(header), &written, NULL) && written == sizeof(header) && ::WriteFile(file, info.dsBm.bmBits, width * height * 4, &written, NULL) && written == static_cast<DWORD>(width * height * 4);
			if (file != INVALID_HANDLE_VALUE) ::CloseHandle(file);
			return saved;
		};
		auto saveStandardToolbarSheet = [&](HIMAGELIST images, int imageSize, UINT dpi, LPCWSTR name, COLORREF background) -> bool
		{
			if (artifactLength == 0 || artifactLength >= _countof(artifactDirectory)) return artifactLength == 0;
			const int count = ::ImageList_GetImageCount(images), width = count * imageSize;
			BITMAPINFO info = {}; info.bmiHeader.biSize = sizeof(info.bmiHeader); info.bmiHeader.biWidth = width; info.bmiHeader.biHeight = -imageSize; info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32;
			void* bits = NULL; HBITMAP sheet = ::CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &bits, NULL, 0); HDC dc = sheet ? ::CreateCompatibleDC(NULL) : NULL; HGDIOBJ previous = dc ? ::SelectObject(dc, sheet) : NULL;
			if (!sheet || !bits || !dc || !previous) { if (previous) ::SelectObject(dc, previous); if (dc) ::DeleteDC(dc); if (sheet) ::DeleteObject(sheet); return false; }
			const DWORD backgroundPixel = 0xFF000000 | (static_cast<DWORD>(GetRValue(background)) << 16) | (static_cast<DWORD>(GetGValue(background)) << 8) | GetBValue(background);
			for (int pixel = 0; pixel < width * imageSize; ++pixel) static_cast<DWORD*>(bits)[pixel] = backgroundPixel;
			bool drawn = true; for (int index = 0; index < count; ++index) drawn = drawn && ::ImageList_Draw(images, index, dc, index * imageSize, 0, ILD_TRANSPARENT) != FALSE;
			::SelectObject(dc, previous); ::DeleteDC(dc);
			const bool saved = drawn && saveStandardToolbarScreenshot(sheet, width, imageSize, dpi, name); ::DeleteObject(sheet);
			return saved;
		};
		auto compactAndScriptIconsPass = [&](UINT dpi, UINT resource, int baseSize, int expectedCount, LPCWSTR name) -> bool
		{
			CImageList images;
			if(!ToolbarFactory::CreateCommandToolbarImages(images, resource, dpi, baseSize)) return false;
			const int imageSize = UiMetrics::ScaleForDpi(baseSize, dpi), count = ::ImageList_GetImageCount(images);
			int width = 0, height = 0;
			if(count != expectedCount || !::ImageList_GetIconSize(images, &width, &height) || width != imageSize || height != imageSize || ToolbarFactory::ImageListHasMaskPlane(images)) return false;
			if(resource == IDR_SCRIPTS || resource == IDR_DOCUMENT_TREE)
			{
				const UINT documentTreeResources[] = { IDR_DOCUMENT_TREE, IDB_DOCUMENT_TREE_30, IDB_DOCUMENT_TREE_36, IDB_DOCUMENT_TREE_42, IDB_DOCUMENT_TREE_HIRES };
				const int assetCount = resource == IDR_SCRIPTS ? 1 : static_cast<int>(_countof(documentTreeResources));
				for(int asset = 0; asset < assetCount; ++asset)
				{
					const int sourceSize = resource == IDR_SCRIPTS ? 48 : 24 + asset * 6;
					const UINT bitmapResourceId = resource == IDR_SCRIPTS ? IDB_LAST_SCRIPT_HIRES : documentTreeResources[asset];
					HBITMAP source = static_cast<HBITMAP>(::LoadImage(ATL::_AtlBaseModule.GetModuleInstance(), MAKEINTRESOURCE(bitmapResourceId), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION));
					DIBSECTION sourceInfo = {}; const bool valid = source && ::GetObject(source, sizeof(sourceInfo), &sourceInfo) == sizeof(sourceInfo) && sourceInfo.dsBm.bmWidth == expectedCount * sourceSize && abs(sourceInfo.dsBmih.biHeight) == sourceSize && sourceInfo.dsBm.bmBits != NULL;
					bool transparent = false, opaque = false;
					if(valid) for(int pixel = 0; pixel < expectedCount * sourceSize * sourceSize; ++pixel) { const DWORD alpha = static_cast<const DWORD*>(sourceInfo.dsBm.bmBits)[pixel] >> 24; transparent = transparent || alpha == 0; opaque = opaque || alpha == 255; }
					if(source) ::DeleteObject(source);
					if(!valid || !transparent || !opaque) return false;
				}
			}
			BITMAPINFO info = {}; info.bmiHeader.biSize = sizeof(info.bmiHeader); info.bmiHeader.biWidth = count * imageSize; info.bmiHeader.biHeight = -imageSize; info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32;
			void* bits = NULL; HBITMAP sheet = ::CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &bits, NULL, 0);
			HDC dc = sheet ? ::CreateCompatibleDC(NULL) : NULL; HGDIOBJ previous = dc ? ::SelectObject(dc, sheet) : NULL;
			if(!sheet || !bits || !dc || !previous) { if(previous) ::SelectObject(dc, previous); if(dc) ::DeleteDC(dc); if(sheet) ::DeleteObject(sheet); return false; }
			bool passed = true;
			for(COLORREF background : { RGB(255, 255, 255), RGB(32, 32, 32) })
			{
				RECT bounds = { 0, 0, count * imageSize, imageSize }; HBRUSH brush = ::CreateSolidBrush(background); ::FillRect(dc, &bounds, brush); ::DeleteObject(brush);
				for(int icon = 0; icon < count; ++icon)
				{
					if(!::ImageList_Draw(images, icon, dc, icon * imageSize, 0, ILD_TRANSPARENT)) { passed = false; continue; }
					int left = imageSize, top = imageSize, right = -1, bottom = -1;
					for(int y = 0; y < imageSize; ++y) for(int x = 0; x < imageSize; ++x)
						if(::GetPixel(dc, icon * imageSize + x, y) != background) { left = min(left, x); top = min(top, y); right = max(right, x); bottom = max(bottom, y); }
					passed = passed && right - left + 1 >= imageSize / 2 && bottom - top + 1 >= imageSize / 2;
				}
				// The double arrow has artwork at its upper-left corner only. This
				// catches a vertically mirrored BMP even when its silhouette passes.
				if(resource == IDR_DOCUMENT_TREE && dpi == 192)
					passed = passed && ::GetPixel(dc, imageSize + 3, 6) != background && ::GetPixel(dc, imageSize + 3, 41) == background;
				CString screenshotName; screenshotName.Format(L"toolbar-%s-%s", name, background == RGB(255, 255, 255) ? L"light" : L"dark");
				passed = saveStandardToolbarScreenshot(sheet, count * imageSize, imageSize, dpi, screenshotName) && passed;
			}
			::SelectObject(dc, previous); ::DeleteDC(dc); ::DeleteObject(sheet);
			return passed;
		};
		auto standardIconsPass = [&](UINT dpi, int& failure, long& intermediateAlpha, int& imageListHasMask) -> bool
		{
			CImageList images;
			const int size = ToolbarFactory::CommandToolbarImageSize(dpi);
			if(!ToolbarFactory::CreateCommandToolbarImages(images, IDR_MAINFRAME, dpi)) { failure = 1; return false; }
			int width = 0, height = 0;
			imageListHasMask = ToolbarFactory::ImageListHasMaskPlane(images) ? 1 : 0;
			if(::ImageList_GetImageCount(images) != 31 || !::ImageList_GetIconSize(images, &width, &height) ||
				width != size || height != size || imageListHasMask) { failure = 2; return false; }
			if((dpi == 96 || dpi == 144 || dpi == 192) &&
				!saveStandardToolbarSheet(images, size, dpi, L"toolbar-standard", RGB(255,255,255))) { failure = 3; return false; }
			CImage cell;
			if(!cell.Create(size, -size, 32)) { failure = 4; return false; }
			auto* pixels = static_cast<DWORD*>(cell.GetBits());
			std::fill_n(pixels, size * size, 0);
			IMAGELISTDRAWPARAMS draw = {};
			draw.cbSize = sizeof(draw);
			draw.himl = images;
			draw.hdcDst = cell.GetDC();
			draw.fStyle = ILD_TRANSPARENT;
			draw.fState = ILS_ALPHA;
			draw.Frame = 255;
			const bool drawn = draw.hdcDst && ::ImageList_DrawIndirect(&draw);
			if(draw.hdcDst) cell.ReleaseDC();
			::GdiFlush();
			if(!drawn || pixels[0] || pixels[size - 1] || pixels[size * (size - 1)] || pixels[size * size - 1]) {
				failure = 5;
				return false;
			}
			intermediateAlpha = 0;
			bool opaque = false;
			for(int index = 0; index < size * size; ++index) {
				const DWORD pixel = pixels[index], alpha = pixel >> 24;
				opaque = opaque || alpha == 255;
				if(alpha > 0 && alpha < 255) ++intermediateAlpha;
				if(((pixel >> 16) & 255) > alpha || ((pixel >> 8) & 255) > alpha || (pixel & 255) > alpha ||
					(pixel & 0x00ffffff) == 0x00ff00ff) { failure = 6; return false; }
			}
			if(!opaque || !intermediateAlpha) { failure = 7; return false; }
			return true;
		};
		auto realIconBlendPass = [&](UINT dpi) {
			CImageList images;
			if(!ToolbarFactory::CreateCommandToolbarImages(images, IDR_MAINFRAME, dpi, 24)) return false;
			const int size = UiMetrics::ScaleForDpi(24, dpi), count = ::ImageList_GetImageCount(images);
			if(size <= 0 || count <= 0) return false;
			auto draw = [&](COLORREF background) {
				std::vector<COLORREF> pixels;
				BITMAPINFO info = {}; info.bmiHeader.biSize = sizeof(info.bmiHeader);
				info.bmiHeader.biWidth = count * size; info.bmiHeader.biHeight = -size;
				info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32;
				void* bits = NULL; HBITMAP bitmap = ::CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &bits, NULL, 0);
				HDC dc = bitmap ? ::CreateCompatibleDC(NULL) : NULL; HGDIOBJ old = dc ? ::SelectObject(dc, bitmap) : NULL;
				if(!bitmap || !bits || !dc || !old) { if(old) ::SelectObject(dc, old); if(dc) ::DeleteDC(dc); if(bitmap) ::DeleteObject(bitmap); return pixels; }
				RECT bounds = { 0, 0, count * size, size }; HBRUSH brush = ::CreateSolidBrush(background);
				bool valid = brush && ::FillRect(dc, &bounds, brush); if(brush) ::DeleteObject(brush);
				for(int icon = 0; icon < count; ++icon) valid = ::ImageList_Draw(images, icon, dc, icon * size, 0, ILD_TRANSPARENT) && valid;
				if(valid) {
					pixels.reserve(static_cast<size_t>(count) * size * size);
					for(int icon = 0; icon < count; ++icon) for(int y = 0; y < size; ++y) for(int x = 0; x < size; ++x)
						pixels.push_back(::GetPixel(dc, icon * size + x, y));
				}
				::SelectObject(dc, old); ::DeleteDC(dc); ::DeleteObject(bitmap); return pixels;
			};
			const auto dark = draw(RGB(16, 32, 48)), light = draw(RGB(216, 232, 248));
			if(dark.empty() || dark.size() != light.size()) return false;
			bool passed = true; int visibleIcons = 0, transparentIcons = 0;
			for(int icon = 0; icon < count; ++icon) {
				int transparent = 0, visible = 0;
				for(int pixel = 0; pixel < size * size; ++pixel) {
					const size_t offset = static_cast<size_t>(icon) * size * size + pixel;
					const COLORREF a = dark[offset], b = light[offset];
					if(a == CLR_INVALID || b == CLR_INVALID) { passed = false; continue; }
					const int r = GetRValue(b) - GetRValue(a), g = GetGValue(b) - GetGValue(a), blue = GetBValue(b) - GetBValue(a);
					passed = passed && r >= -2 && r <= 202 && abs(r - g) <= 2 && abs(r - blue) <= 2;
					if(r >= 198 && g >= 198 && blue >= 198) ++transparent;
					if(r < 190 || g < 190 || blue < 190) ++visible;
				}
				if(transparent) ++transparentIcons;
				if(visible) ++visibleIcons;
			}
			return passed && visibleIcons >= 10 && transparentIcons >= 10;
		};
		BITMAPINFO partialInfo = {}; partialInfo.bmiHeader.biSize = sizeof(partialInfo.bmiHeader); partialInfo.bmiHeader.biWidth = 2;
		partialInfo.bmiHeader.biHeight = -2; partialInfo.bmiHeader.biPlanes = 1; partialInfo.bmiHeader.biBitCount = 32;
		void* partialBits = NULL; HBITMAP partialSource = ::CreateDIBSection(NULL, &partialInfo, DIB_RGB_COLORS, &partialBits, NULL, 0);
		if(partialBits) for(int pixel = 0; pixel < 4; ++pixel) static_cast<DWORD*>(partialBits)[pixel] = 0x80C86428;
		HBITMAP partialScaled = partialSource && partialBits ? ToolbarFactory::CreateScaledAlphaBitmap(partialSource, 2, 4) : NULL;
		DIBSECTION partialResult = {};
		bool partialAlphaPassed = partialScaled && ::GetObject(partialScaled, sizeof(partialResult), &partialResult) == sizeof(partialResult) && partialResult.dsBm.bmBits;
		if(partialAlphaPassed) for(int pixel = 0; pixel < 16; ++pixel) {
			const DWORD value = static_cast<const DWORD*>(partialResult.dsBm.bmBits)[pixel];
			partialAlphaPassed = (value >> 24) == 128 && abs(static_cast<int>((value >> 16) & 255) - 100) <= 1 &&
				abs(static_cast<int>((value >> 8) & 255) - 50) <= 1 && abs(static_cast<int>(value & 255) - 20) <= 1 && partialAlphaPassed;
		}
		if(partialScaled) ::DeleteObject(partialScaled); if(partialSource) ::DeleteObject(partialSource);
		CStringA header("dpi\tsize\ttransparent_corners\tvisible_pixels\topaque_black_pixels\tmagenta_pixels\tinvalid_premultiplied_pixels\tmax_color_error\tcolor_fidelity_passed\tstandard_icons_passed\tstandard_failure\tstandard_intermediate_alpha_pixels\tstandard_image_list_has_mask\tpartial_alpha_passed\treal_icon_blend_passed\tdark_supported\thigh_contrast\tpassed\r\n"); DWORD written = 0; output.Write(header, static_cast<DWORD>(header.GetLength()), &written);
		auto mainIconGrowthPass = [](UINT dpi) {
			int previousWidth[6] = {}, previousHeight[6] = {};
			for(int logical : {16, 20, 24, 32}) {
				const int size = UiMetrics::ScaleForDpi(logical, dpi); CImageList images;
				if(!ToolbarFactory::CreateCommandToolbarImages(images, IDR_MAINFRAME, dpi, logical) || images.GetImageCount() < 6) return false;
				HDC screen = ::GetDC(NULL); HDC dc = screen ? ::CreateCompatibleDC(screen) : NULL;
				HBITMAP bitmap = dc ? ::CreateCompatibleBitmap(screen, size, size) : NULL;
				if(!bitmap) { if(dc) ::DeleteDC(dc); if(screen) ::ReleaseDC(NULL, screen); return false; }
				HGDIOBJ old = ::SelectObject(dc, bitmap); const COLORREF background = RGB(29, 67, 101);
				HBRUSH brush = ::CreateSolidBrush(background); bool valid = brush != NULL; int increased = 0;
				for(int icon = 0; icon < 6 && valid; ++icon) {
					RECT rect = {0, 0, size, size}; ::FillRect(dc, &rect, brush);
					if(!images.Draw(dc, icon, CPoint(0, 0), ILD_TRANSPARENT)) { valid = false; break; }
					int left = size, top = size, right = -1, bottom = -1;
					for(int y = 0; y < size; ++y) for(int x = 0; x < size; ++x) if(::GetPixel(dc, x, y) != background) {
						left = min(left, x); top = min(top, y); right = max(right, x); bottom = max(bottom, y);
					}
					const int width = right - left + 1, height = bottom - top + 1;
					if(width <= 0 || height <= 0 || width < previousWidth[icon] || height < previousHeight[icon]) valid = false;
					if(width > previousWidth[icon] && height > previousHeight[icon]) ++increased;
					previousWidth[icon] = width; previousHeight[icon] = height;
				}
				if(brush) ::DeleteObject(brush); ::SelectObject(dc, old); ::DeleteObject(bitmap); ::DeleteDC(dc); ::ReleaseDC(NULL, screen);
				if(!valid || increased < 4) return false;
			}
			return true;
		};
		const UINT dpis[] = { 96, 120, 144, 168, 192 }; bool passed = true;
		for(size_t index = 0; index < _countof(dpis); ++index)
		{
			const int targetSize = ToolbarFactory::CommandToolbarImageSize(dpis[index]); HBITMAP scaled = ToolbarFactory::CreateScaledAlphaBitmap(source, sourceSize, targetSize);
			DIBSECTION scaledInfo = {}; const bool ready = scaled && ::GetObject(scaled, sizeof(scaledInfo), &scaledInfo) == sizeof(scaledInfo) && scaledInfo.dsBm.bmBits != NULL && scaledInfo.dsBm.bmWidth == targetSize && abs(scaledInfo.dsBmih.biHeight) == targetSize;
			long visible = 0, opaqueBlack = 0, magenta = 0, invalidPremultiplied = 0; bool transparentCorners = ready;
			if(ready) { const DWORD* pixels = static_cast<const DWORD*>(scaledInfo.dsBm.bmBits); const int corners[] = { 0, targetSize - 1, targetSize * (targetSize - 1), targetSize * targetSize - 1 }; for(size_t corner = 0; corner < _countof(corners); ++corner) transparentCorners = transparentCorners && (pixels[corners[corner]] >> 24) == 0; for(int pixel = 0; pixel < targetSize * targetSize; ++pixel) { const DWORD value = pixels[pixel], rgb = value & 0x00FFFFFF, alpha = value >> 24; if(alpha) ++visible; if(alpha == 0xFF && rgb == 0) ++opaqueBlack; if(alpha && rgb == 0x00FF00FF) ++magenta; if(alpha > 0 && alpha < 0xFF && (((rgb >> 16) & 0xFF) > alpha || ((rgb >> 8) & 0xFF) > alpha || (rgb & 0xFF) > alpha)) ++invalidPremultiplied; } }
			const DWORD center = ready ? static_cast<const DWORD*>(scaledInfo.dsBm.bmBits)[(targetSize / 2) * targetSize + targetSize / 2] : 0; const int centerAlpha = center >> 24, centerRed = (center >> 16) & 0xFF, centerGreen = (center >> 8) & 0xFF, centerBlue = center & 0xFF; const int maxColorError = max(abs(centerRed - 210), max(abs(centerGreen - 150), abs(centerBlue - 80))); const bool colorFidelity = centerAlpha == 0xFF && maxColorError <= 2 && (center & 0x00FFFFFF) != 0x00FFFFFF; int standardFailure = 0, standardImageListHasMask = -1; long standardIntermediateAlpha = -1; const bool standardIconsPassed = standardIconsPass(dpis[index], standardFailure, standardIntermediateAlpha, standardImageListHasMask); const bool scriptsIconsPassed = compactAndScriptIconsPass(dpis[index], IDR_SCRIPTS, 24, 1, L"scripts"); const bool bottomIconsPassed = compactAndScriptIconsPass(dpis[index], IDR_DOCUMENT_TREE, 24, 5, L"document-tree"); const bool realBlend = realIconBlendPass(dpis[index]); const bool rowPassed = realBlend && ready && transparentCorners && visible > 0 && opaqueBlack == 0 && magenta == 0 && invalidPremultiplied == 0 && colorFidelity && standardIconsPassed && scriptsIconsPassed && bottomIconsPassed && standardImageListHasMask == 0;
			CStringA row; row.Format("%u\t%d\t%d\t%ld\t%ld\t%ld\t%ld\t%d\t%d\t%d\t%d\t%ld\t%d\t%d\t%d\t%d\t%d\t%d\r\n", dpis[index], targetSize, transparentCorners ? 1 : 0, visible, opaqueBlack, magenta, invalidPremultiplied, maxColorError, colorFidelity ? 1 : 0, standardIconsPassed ? 1 : 0, standardFailure, standardIntermediateAlpha, standardImageListHasMask, partialAlphaPassed ? 1 : 0, realBlend ? 1 : 0, ThemeManager::IsDarkModeSupported() ? 1 : 0, ThemeManager::IsHighContrast() ? 1 : 0, rowPassed && partialAlphaPassed ? 1 : 0); output.Write(row, static_cast<DWORD>(row.GetLength()), &written); if(scaled) ::DeleteObject(scaled); passed = passed && rowPassed && partialAlphaPassed;
		}
		for(UINT dpi : {96U, 120U, 144U, 168U, 192U, 240U, 384U}) passed = mainIconGrowthPass(dpi) && passed;
		for(InterfaceTheme theme : {INTERFACE_THEME_LIGHT, INTERFACE_THEME_DARK}) {
			if(theme == INTERFACE_THEME_DARK && !ThemeManager::IsDarkModeSupported()) continue;
			ThemeManager::SetSelectedTheme(theme);
			for(UINT dpi : {96U, 120U, 144U, 192U}) {
				CImageList images;
				const int size = UiMetrics::ScaleForDpi(32, dpi);
				const bool created = ToolbarFactory::CreateCommandToolbarImages(images, IDR_MAINFRAME, dpi, 32);
				const bool saved = created && saveStandardToolbarSheet(images, size, dpi,
					theme == INTERFACE_THEME_DARK ? L"toolbar-32-dark" : L"toolbar-32-light", ThemeManager::ControlColor());
				passed = saved && passed;
				if(images) images.Destroy();
			}
		}
		if(ThemeManager::IsDarkModeSupported() && !ThemeManager::IsHighContrast()) {
			for(int index = 0; index < INTERFACE_PALETTE_COUNT; ++index) {
				const InterfacePalette palette = static_cast<InterfacePalette>(index);
				if(!ThemeManager::NamedPaletteIsDark(palette)) continue;
				const bool applied = ThemeManager::SetNamedPalette(palette);
				CImageList images;
				const bool created = applied && ToolbarFactory::CreateCommandToolbarImages(images, IDR_MAINFRAME, 96, 32);
				CString name; name.Format(L"toolbar-32-named-%s", ThemeManager::NamedPaletteId(palette));
				passed = created && saveStandardToolbarSheet(images, 32, 96, name, ThemeManager::ControlColor()) && passed;
				if(images) images.Destroy();
			}
		}
		::DeleteObject(source); output.Close(); ::PostQuitMessage(passed ? 0 : 1); return 0;
	}
if (IsFbeTestScenario(L"table-toolbar-rendering"))
	{
		// This is deliberately a UI-level probe.  The toolbar state and the
		// pixels it paints are recorded independently, so a disabled command is
		// never confused with an enabled command rendered as disabled.
		auto ensureTableToolbarCommands = [&]() -> bool
		{
			// A normal process honours a user's persisted custom toolbar layout,
			// which may intentionally omit table actions.  This test-mode probe
			// needs those controls to exist in order to sample their native state;
			// add only missing buttons to its own short-lived process.
			for (size_t index = 0; index < kTableToolbarCommandCount; ++index)
			{
				const TableToolbarCommand& command = kTableToolbarCommands[index];
				if (m_CmdToolbar.CommandToIndex(command.commandId) >= 0) continue;
				const int image = m_table_toolbar_image_indices[index];
				if (image < 0) return false;
				m_CmdToolbar.AddButton(command.commandId, TBSTYLE_BUTTON, TBSTATE_ENABLED, image,
					StripMenuMnemonics(FbeLoadRuntimeStringByKey(command.localizationKey, command.fallbackText)), 0);
			}
			return true;
		};
		auto selectRange = [&](const wchar_t* firstId, const wchar_t* lastId) -> bool
		{
			MSHTML::IHTMLElementPtr body(m_doc->m_body.Document() ? MSHTML::IHTMLElementPtr(m_doc->m_body.Document()->body) : MSHTML::IHTMLElementPtr());
			MSHTML::IHTMLDocument3Ptr document3(m_doc->m_body.Document());
			MSHTML::IHTMLElementPtr first(document3 ? MSHTML::IHTMLElementPtr(document3->getElementById(_bstr_t(firstId))) : MSHTML::IHTMLElementPtr());
			MSHTML::IHTMLElementPtr last(document3 ? MSHTML::IHTMLElementPtr(document3->getElementById(_bstr_t(lastId))) : MSHTML::IHTMLElementPtr());
			if (!body || !first || !last) return false;
			m_doc->m_body.SetFocus();
			MSHTML::IHTMLTxtRangePtr range(MSHTML::IHTMLBodyElementPtr(body)->createTextRange()), end(MSHTML::IHTMLBodyElementPtr(body)->createTextRange());
			if(!range || !end) return false;
			range->moveToElementText(first);
			const bool expectTableContext = (bool)FbeTable::FindTableCell(first);
			if(first != last) { range->collapse(VARIANT_TRUE); if(range->move(L"character", 1) != 1) return false; end->moveToElementText(last); end->collapse(VARIANT_FALSE); if(end->move(L"character", -1) != -1 || FAILED(range->setEndPoint(L"EndToEnd", end))) return false; }
			else { range->collapse(VARIANT_TRUE); if(expectTableContext && range->move(L"character", 1) != 1) return false; }
			range->select();
			const ULONGLONG deadline = ::GetTickCount64() + 1000;
			for (;;)
			{
				const bool hasTableContext = (bool)m_doc->m_body.SelectionStructTableCon();
				if (hasTableContext == expectTableContext) return true;
				if (::GetTickCount64() >= deadline) return false;
				MSG msg = {}; bool pumpedMessage = false;
				while (::PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) { if (msg.message == WM_QUIT) { ::PostQuitMessage(static_cast<int>(msg.wParam)); return false; } ::TranslateMessage(&msg); ::DispatchMessage(&msg); pumpedMessage = true; }
				if (!pumpedMessage) ::Sleep(1);
			}
		};		auto updateTableCommands = [&]()
		{
			InvalidateSelectionContext();
			m_selection_context.tableCell = m_doc->m_body.SelectionStructTableCon();
			m_selection_context.valid = true;
			UpdateTableCommandState();
			UIUpdateToolBar();
			m_CmdToolbar.Invalidate(); m_CmdToolbar.UpdateWindow();
		};
		auto chromaPixels = [&](const RECT& rect) -> long
		{
			HDC source = ::GetDC(m_CmdToolbar); if (!source) return -1;
			RECT client = {}; ::GetClientRect(m_CmdToolbar, &client);
			HDC memory = ::CreateCompatibleDC(source); HBITMAP bitmap = ::CreateCompatibleBitmap(source, client.right, client.bottom);
			HGDIOBJ old = memory && bitmap ? ::SelectObject(memory, bitmap) : NULL;
			if (!memory || !bitmap || !old || !::PrintWindow(m_CmdToolbar, memory, PW_CLIENTONLY)) { if (old) ::SelectObject(memory, old); if (bitmap) ::DeleteObject(bitmap); if (memory) ::DeleteDC(memory); ::ReleaseDC(m_CmdToolbar, source); return -1; }
			long chroma = 0;
			for (int y = rect.top; y < rect.bottom; ++y) for (int x = rect.left; x < rect.right; ++x) { const COLORREF pixel = ::GetPixel(memory, x, y); const int r = GetRValue(pixel), g = GetGValue(pixel), b = GetBValue(pixel); if (max(r, max(g, b)) - min(r, min(g, b)) >= 32) ++chroma; }
			::SelectObject(memory, old); ::DeleteObject(bitmap); ::DeleteDC(memory); ::ReleaseDC(m_CmdToolbar, source); return chroma;
		};
		auto imageBlackPixels = [&](const RECT& rect) -> long
		{
			HDC source = ::GetDC(m_CmdToolbar); if (!source) return -1;
			RECT client = {}; ::GetClientRect(m_CmdToolbar, &client);
			HDC memory = ::CreateCompatibleDC(source); HBITMAP bitmap = ::CreateCompatibleBitmap(source, client.right, client.bottom);
			HGDIOBJ old = memory && bitmap ? ::SelectObject(memory, bitmap) : NULL;
			if (!memory || !bitmap || !old || !::PrintWindow(m_CmdToolbar, memory, PW_CLIENTONLY)) { if (old) ::SelectObject(memory, old); if (bitmap) ::DeleteObject(bitmap); if (memory) ::DeleteDC(memory); ::ReleaseDC(m_CmdToolbar, source); return -1; }
			const int left = rect.left + (rect.right - rect.left - 24) / 2;
			const int top = rect.top + (rect.bottom - rect.top - 24) / 2;
			long black = 0;
			for (int y = top; y < top + 24; ++y) for (int x = left; x < left + 24; ++x) if (::GetPixel(memory, x, y) == RGB(0, 0, 0)) ++black;
			::SelectObject(memory, old); ::DeleteObject(bitmap); ::DeleteDC(memory); ::ReleaseDC(m_CmdToolbar, source); return black;
		};
		const bool imageListHasMask = ImageListHasMaskPlane(m_CmdToolbar.GetImageList());
		auto appendPhase = [&](const char* phase)
		{
			for (size_t index = 0; index < kTableToolbarCommandCount; ++index)
			{
				const UINT command = kTableToolbarCommands[index].commandId;
				RECT rect = {}; const bool hasRect = m_CmdToolbar.GetItemRect(m_CmdToolbar.CommandToIndex(command), &rect) != FALSE;
				const DWORD state = static_cast<DWORD>(m_CmdToolbar.SendMessage(TB_GETSTATE, command, 0));
				const int image = static_cast<int>(m_CmdToolbar.SendMessage(TB_GETBITMAP, command, 0));
				CStringA row; row.Format("%s\t%u\t%lu\t%d\t%d\t%d\t%d\t%ld\t%d\t%ld\t%d\t%d\r\n", phase, command, state,
					(state & TBSTATE_ENABLED) != 0 ? 1 : 0, (state & TBSTATE_CHECKED) != 0 ? 1 : 0,
					(state & TBSTATE_HIDDEN) != 0 ? 1 : 0, image, hasRect ? chromaPixels(rect) : -1,
					imageListHasMask ? 1 : 0, hasRect ? imageBlackPixels(rect) : -1, 0, (UIGetState(command) & UPDUI_DISABLED) == 0 ? 1 : 0);
				DWORD written = 0; output.Write(row, static_cast<DWORD>(row.GetLength()), &written);
			}
			output.Flush();
		};
		auto appendScaledBitmapPhases = [&]()
		{
			const UINT dpis[] = { 96, 120, 144, 168, 192 };
			const HINSTANCE module = ATL::_AtlBaseModule.GetModuleInstance();
			for(size_t dpiIndex = 0; dpiIndex < _countof(dpis); ++dpiIndex) for(size_t index = 0; index < kTableToolbarCommandCount; ++index)
			{
				const int size = ToolbarFactory::CommandToolbarImageSize(dpis[dpiIndex]);
				HBITMAP source = static_cast<HBITMAP>(::LoadImage(module, MAKEINTRESOURCE(kTableToolbarCommands[index].bitmapResourceId), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION));
				HBITMAP scaled = source ? ToolbarFactory::CreateScaledAlphaBitmap(source, 24, size) : NULL; if(source) ::DeleteObject(source);
				DIBSECTION info = {}; const bool ready = scaled && ::GetObject(scaled, sizeof(info), &info) == sizeof(info) && info.dsBm.bmBits != NULL && info.dsBm.bmWidth == size && abs(info.dsBmih.biHeight) == size;
				long visible = 0, opaqueBlack = 0, magenta = 0, invalidPremultiplied = 0, colorPixels = 0; bool transparentCorners = ready;
				if(ready) { const DWORD* pixels = static_cast<const DWORD*>(info.dsBm.bmBits); const int corners[] = { 0, size - 1, size * (size - 1), size * size - 1 }; for(size_t corner = 0; corner < _countof(corners); ++corner) transparentCorners = transparentCorners && (pixels[corners[corner]] >> 24) == 0; for(int pixel = 0; pixel < size * size; ++pixel) { const DWORD value = pixels[pixel], rgb = value & 0x00FFFFFF, alpha = value >> 24; if(alpha) ++visible; if(alpha == 0xFF && rgb == 0) ++opaqueBlack; if(alpha && rgb == 0x00FF00FF) ++magenta; if(alpha > 0 && alpha < 0xFF && (((rgb >> 16) & 0xFF) > alpha || ((rgb >> 8) & 0xFF) > alpha || (rgb & 0xFF) > alpha)) ++invalidPremultiplied; if(alpha && max(static_cast<int>((rgb >> 16) & 0xFF), max(static_cast<int>((rgb >> 8) & 0xFF), static_cast<int>(rgb & 0xFF))) - min(static_cast<int>((rgb >> 16) & 0xFF), min(static_cast<int>((rgb >> 8) & 0xFF), static_cast<int>(rgb & 0xFF))) >= 32) ++colorPixels; } }
				const bool passed = ready && transparentCorners && visible > 0 && opaqueBlack == 0 && magenta == 0 && invalidPremultiplied == 0 && colorPixels > 0;
				CStringA phase; phase.Format("scaled-%u", dpis[dpiIndex]); CStringA row; row.Format("%s\t%u\t%d\t%d\t%d\t%d\t%d\t%ld\t%d\t%ld\t%ld\t%d\r\n", (LPCSTR)phase, kTableToolbarCommands[index].commandId, size, 1, magenta, passed ? 1 : 0, size, visible, transparentCorners ? 1 : 0, opaqueBlack, colorPixels, 1); DWORD written = 0; output.Write(row, static_cast<DWORD>(row.GetLength()), &written); if(scaled) ::DeleteObject(scaled);
			}
			output.Flush();
		};
		CStringA header("phase\tcommand_id\ttb_state\tenabled\tchecked\thidden\timage_index\tchroma_pixels\timage_list_has_mask\timage_black_pixels\tcolor_pixels\tui_enabled\r\n"); DWORD written = 0; output.Write(header, static_cast<DWORD>(header.GetLength()), &written);
		appendScaledBitmapPhases();
		if (!ensureTableToolbarCommands()) { output.Close(); ::PostQuitMessage(1); return 0; }
		ShowView(BODY);
		struct SelectionPhase { const wchar_t* first; const wchar_t* last; const char* phase; };
		const SelectionPhase phases[] = {
			{ L"outside", L"outside", "outside" }, { L"d0", L"d0", "td" }, { L"h0", L"h0", "th" },
			{ L"d0", L"d1", "td-td" }, { L"h0", L"h1", "th-th" }, { L"h0", L"d0", "td-th" },
			{ L"one1", L"one1", "one-by-one" }, { L"row0", L"row2", "one-by-n" },
			{ L"col0", L"col2", "n-by-one" }, { L"h0", L"d1", "n-by-m" }
		};
		for(size_t phase = 0; phase < _countof(phases); ++phase)
		{
			if (!selectRange(phases[phase].first, phases[phase].last)) { output.Close(); ::PostQuitMessage(1); return 0; }
			updateTableCommands(); appendPhase(phases[phase].phase);
		}
		output.Close(); PostMessage(WM_CLOSE); return 0;
	}
	if (IsFbeTestScenario(L"context-attribute-bars-runtime"))
	{
		const ContextAttributeBarsDiagnostics diagnostics = m_contextAttributeBars.RunDiagnostics();
		CStringA row; row.Format("controls\t%d\r\nids\t%d\r\ncatalogs\t%d\r\nstate\t%d\r\navailability\t%d\r\nlayout\t%d\r\nhref_caret\t%d\r\nhref_catalog_selection\t%d\r\n", diagnostics.controls ? 1 : 0, diagnostics.ids ? 1 : 0, diagnostics.catalogs ? 1 : 0, diagnostics.state ? 1 : 0, diagnostics.availability ? 1 : 0, diagnostics.layout ? 1 : 0, diagnostics.hrefCaret ? 1 : 0, diagnostics.hrefCatalogSelection ? 1 : 0);
		DWORD written = 0; output.Write(row, static_cast<DWORD>(row.GetLength()), &written); output.Close(); PostMessage(WM_CLOSE); return 0;
	}
	if (IsFbeTestScenario(L"source-editor-ui-runtime"))
	{
		const SourceEditorControlDiagnostics diagnostics = m_source.RunDiagnostics();
		CStringA row; row.Format("created\t%d\r\nutf8\t%d\r\neol\t%d\r\neol_visibility\t%d\r\nwrapping\t%d\r\nwhitespace\t%d\r\nline_numbers\t%d\r\nfolding\t%d\r\nstyles\t%d\r\ntag_state\t%d\r\nmetrics\t%d\r\nreapply\t%d\r\ncaret_enhanced\t%d\r\ncaret_custom\t%d\r\ncaret_dpi\t%d\r\ncaret_selection\t%d\r\ncaret_undo\t%d\r\n", diagnostics.created ? 1 : 0, diagnostics.utf8 ? 1 : 0, diagnostics.eol ? 1 : 0, diagnostics.eolVisibility ? 1 : 0, diagnostics.wrapping ? 1 : 0, diagnostics.whitespace ? 1 : 0, diagnostics.lineNumbers ? 1 : 0, diagnostics.folding ? 1 : 0, diagnostics.styles ? 1 : 0, diagnostics.tagState ? 1 : 0, diagnostics.metrics ? 1 : 0, diagnostics.reapply ? 1 : 0, diagnostics.caretEnhanced ? 1 : 0, diagnostics.caretCustom ? 1 : 0, diagnostics.caretDpi ? 1 : 0, diagnostics.caretSelection ? 1 : 0, diagnostics.caretUndo ? 1 : 0);
		DWORD written = 0; output.Write(row, static_cast<DWORD>(row.GetLength()), &written); output.Close(); PostMessage(WM_CLOSE); return 0;
	}
	if (IsFbeTestScenario(L"status-bar-long-paint"))
	{
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK);
		CStringA header("length\tset\troundtrip\tpainted\towner_draw\r\n");
		DWORD written = 0; output.Write(header, static_cast<DWORD>(header.GetLength()), &written);
		const int lengths[] = { 0, 1023, 1024, 1500, 10000 };
		for(int length : lengths)
		{
			CStringW text;
			for(int index = 0; index < length; ++index) text.AppendChar(L'X');
			const BOOL set = static_cast<BOOL>(m_status.SendMessage(SB_SETTEXTW, 0, reinterpret_cast<LPARAM>(text.GetString())));
			const LRESULT info = m_status.SendMessage(SB_GETTEXTLENGTHW, 0, 0);
			std::vector<wchar_t> received(static_cast<size_t>(LOWORD(static_cast<DWORD>(info))) + 1, L'\0');
			m_status.SendMessage(SB_GETTEXTW, 0, reinterpret_cast<LPARAM>(received.data()));
			m_status.Invalidate();
			const BOOL painted = m_status.UpdateWindow();
			CStringA row; row.Format("%d\t%d\t%d\t%d\t0\r\n", length, set ? 1 : 0,
				info != -1 && LOWORD(static_cast<DWORD>(info)) == length &&
					static_cast<int>(wcslen(received.data())) == length ? 1 : 0, painted ? 1 : 0);
			output.Write(row, static_cast<DWORD>(row.GetLength()), &written);
		}
		const BOOL ownerSet = static_cast<BOOL>(m_status.SendMessage(SB_SETTEXTW, SBT_OWNERDRAW, static_cast<LPARAM>(0x12345678)));
		const LRESULT ownerInfo = m_status.SendMessage(SB_GETTEXTLENGTHW, 0, 0);
		m_status.Invalidate();
		const BOOL ownerPainted = m_status.UpdateWindow();
		CStringA row; row.Format("owner\t%d\t0\t%d\t%d\r\n", ownerSet ? 1 : 0,
			ownerPainted ? 1 : 0, (HIWORD(static_cast<DWORD>(ownerInfo)) & SBT_OWNERDRAW) != 0 ? 1 : 0);
		output.Write(row, static_cast<DWORD>(row.GetLength()), &written);
		output.Close(); PostMessage(WM_CLOSE); return 0;
	}
	if (IsFbeTestScenario(L"theme-application-runtime"))
	{
		auto themeStage = [&](const char* stage,int iteration) {
			CStringA marker; marker.Format("diagnostic_stage\t%s:%d\n",stage,iteration); DWORD written=0;
			output.Write(marker.GetString(),marker.GetLength(),&written); output.Flush();
		};
		themeStage("initial-light",0);
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_LIGHT);
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
		themeStage("initial-dark",0);
		ThemeManager::ResetApplyDiagnostics();
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK);
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
		const ThemeManager::ApplyDiagnostics initial = ThemeManager::GetApplyDiagnostics();
		ThemeManager::ApplyToWindow(m_hWnd);
		ThemeManager::ApplyToWindow(m_hWnd);
		const ThemeManager::ApplyDiagnostics repeated = ThemeManager::GetApplyDiagnostics();
		HWND newChild = ::CreateWindowExW(0, WC_STATICW, L"Theme child probe", WS_CHILD | WS_VISIBLE,
			0, 0, 80, 20, m_hWnd, NULL, _Module.GetModuleInstance(), NULL);
		for(int iteration = 0; iteration < 100; ++iteration)
		{
			themeStage("child-message",iteration);
			MSG message = {};
			if(!::PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) break;
			::TranslateMessage(&message); ::DispatchMessageW(&message);
		}
		const ThemeManager::ApplyDiagnostics afterChild = ThemeManager::GetApplyDiagnostics();
		const bool newChildThemed = newChild != NULL && afterChild.applied > repeated.applied;
		if(newChild != NULL) ::DestroyWindow(newChild);
		const int bandCount = static_cast<int>(m_rebar.GetBandCount());
		REBARBANDINFO originalBand = {}; originalBand.cbSize = sizeof(originalBand); originalBand.fMask = RBBIM_ID | RBBIM_STYLE;
		const bool haveBand = bandCount > 0 && m_rebar.GetBandInfo(0, &originalBand) != FALSE;
		if(haveBand)
		{
			REBARBANDINFO hidden = originalBand; hidden.fMask = RBBIM_STYLE;
			hidden.fStyle |= RBBS_HIDDEN;
			m_rebar.SetBandInfo(0, &hidden);
		}
		const DWORD gdiBefore = ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
		const DWORD userBefore = ::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS);
		DWORD userAt20 = userBefore;
		int setUserDelta = 0, applyUserDelta = 0;
		for(int iteration = 0; iteration < 40; ++iteration)
		{
			themeStage("switch-set",iteration);
			const DWORD beforeSet = ::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS);
			const InterfacePalette palette = iteration % 3 == 0 ? INTERFACE_PALETTE_CATPPUCCIN_LATTE :
				iteration % 3 == 1 ? INTERFACE_PALETTE_SEPIA :
				ThemeManager::IsDarkModeSupported() ? INTERFACE_PALETTE_GRAPHITE : INTERFACE_PALETTE_CLASSIC;
			ThemeManager::SetNamedPalette(palette);
			ThemeManager::SetSelectedTheme(iteration % 2 == 0 ? INTERFACE_THEME_LIGHT : INTERFACE_THEME_DARK);
			const DWORD afterSet = ::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS);
			themeStage("switch-apply",iteration);
			ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
			const DWORD afterApply = ::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS);
			setUserDelta += static_cast<int>(afterSet) - static_cast<int>(beforeSet);
			applyUserDelta += static_cast<int>(afterApply) - static_cast<int>(afterSet);
			if(iteration == 19) userAt20 = afterApply;
		}
		const DWORD gdiAfter = ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
		themeStage("switch-complete",40);
		themeStage("restore-band",0);
		const DWORD userAfter = ::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS);
		ThemeManager::SetNamedPalette(INTERFACE_PALETTE_CLASSIC);
		REBARBANDINFO finalBand = {}; finalBand.cbSize = sizeof(finalBand); finalBand.fMask = RBBIM_ID | RBBIM_STYLE;
		const bool hiddenPreserved = haveBand && m_rebar.GetBandInfo(0, &finalBand) &&
			finalBand.wID == originalBand.wID && (finalBand.fStyle & RBBS_HIDDEN) != 0;
		if(haveBand)
		{
			REBARBANDINFO restored = finalBand; restored.fMask = RBBIM_STYLE;
			restored.fStyle = (finalBand.fStyle & ~RBBS_HIDDEN) | (originalBand.fStyle & RBBS_HIDDEN);
			m_rebar.SetBandInfo(0, &restored);
		}
		bool orderPreserved = bandCount > 1;
		themeStage("move-band",0);
		if(orderPreserved)
		{
			const BOOL moved = static_cast<BOOL>(m_rebar.SendMessage(RB_MOVEBAND, 0, bandCount - 1));
			ThemeManager::SetSelectedTheme(INTERFACE_THEME_LIGHT);
			ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
			REBARBANDINFO movedBand = {}; movedBand.cbSize = sizeof(movedBand); movedBand.fMask = RBBIM_ID;
			orderPreserved = moved && m_rebar.GetBandInfo(bandCount - 1, &movedBand) && movedBand.wID == originalBand.wID;
			m_rebar.SendMessage(RB_MOVEBAND, bandCount - 1, 0);
			ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK);
			ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
		}
		const UINT probeBandId = 0x7f20;
		themeStage("reuse-band",0);
		bool deletedBandCleared = false, reusedBandFresh = false;
		HWND firstProbe = ::CreateWindowExW(0, WC_STATICW, L"rebar first", WS_CHILD | WS_VISIBLE,
			0, 0, 40, 16, m_rebar, NULL, _Module.GetModuleInstance(), NULL);
		if(firstProbe != NULL)
		{
			REBARBANDINFO probe = {}; probe.cbSize = sizeof(probe);
			probe.fMask = RBBIM_ID | RBBIM_CHILD | RBBIM_STYLE | RBBIM_CHILDSIZE | RBBIM_SIZE;
			probe.wID = probeBandId; probe.hwndChild = firstProbe; probe.fStyle = RBBS_CHILDEDGE;
			probe.cxMinChild = 40; probe.cyMinChild = 16; probe.cx = 60;
			if(m_rebar.InsertBand(-1, &probe))
			{
				ApplyMainRebarTheme(m_rebar);
				const int probeIndex = static_cast<int>(m_rebar.GetBandCount()) - 1;
				m_rebar.DeleteBand(probeIndex);
				const std::map<HWND, std::map<UINT, RebarBandThemeState> >::const_iterator cache = g_rebarBaseBandStyles.find(m_rebar);
				deletedBandCleared = cache == g_rebarBaseBandStyles.end() || cache->second.find(probeBandId) == cache->second.end();
			}
			::DestroyWindow(firstProbe);
		}
		HWND secondProbe = ::CreateWindowExW(0, WC_STATICW, L"rebar second", WS_CHILD | WS_VISIBLE,
			0, 0, 40, 16, m_rebar, NULL, _Module.GetModuleInstance(), NULL);
		if(secondProbe != NULL)
		{
			REBARBANDINFO probe = {}; probe.cbSize = sizeof(probe);
			probe.fMask = RBBIM_ID | RBBIM_CHILD | RBBIM_STYLE | RBBIM_CHILDSIZE | RBBIM_SIZE;
			probe.wID = probeBandId; probe.hwndChild = secondProbe; probe.fStyle = 0;
			probe.cxMinChild = 40; probe.cyMinChild = 16; probe.cx = 60;
			if(m_rebar.InsertBand(-1, &probe))
			{
				ThemeManager::SetSelectedTheme(INTERFACE_THEME_LIGHT);
				ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
				REBARBANDINFO current = {}; current.cbSize = sizeof(current); current.fMask = RBBIM_STYLE;
				reusedBandFresh = m_rebar.GetBandInfo(static_cast<int>(m_rebar.GetBandCount()) - 1, &current) &&
					(current.fStyle & RBBS_CHILDEDGE) == 0;
				m_rebar.DeleteBand(static_cast<int>(m_rebar.GetBandCount()) - 1);
			}
			::DestroyWindow(secondProbe);
		}
		// Read actual pixels from the visible status HWND after each palette change.
		// The point is left of its first text pane and below the one-pixel border.
		themeStage("maximize",0); ShowWindow(SW_MAXIMIZE); UpdateLayout();
		::SetForegroundWindow(m_hWnd);
		std::vector<wchar_t> artifactDirectory(32768);
		const DWORD artifactLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_APPEARANCE_ARTIFACT_DIR", artifactDirectory.data(), static_cast<DWORD>(artifactDirectory.size()));
		const bool captureAppearance = artifactLength && artifactLength < artifactDirectory.size();
		if(captureAppearance) {
			DWORD phaseWritten = 0; output.Write("capture-stage-tree\n", 19, &phaseWritten);
			m_document_tree.ShowWindow(SW_SHOW); m_splitter.SetSinglePaneMode(SPLIT_PANE_NONE);
			output.Write("capture-stage-mode\n", 19, &phaseWritten);
			if(!m_document_tree.m_tree.m_tree.IsScriptMode()) m_document_tree.m_tree.ToggleScriptMode();
			output.Write("capture-stage-catalog\n", 22, &phaseWritten);
			RefreshNavigationScriptTree(); UpdateLayout();
			output.Write("capture-stage-ready\n", 20, &phaseWritten);
		}
		auto captureMain = [&](const wchar_t* filename) {
			if(!captureAppearance) return true;
			::RedrawWindow(m_hWnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
			RECT bounds = {}; ::GetWindowRect(m_hWnd, &bounds); CImage screenshot;
			const bool created = screenshot.Create(bounds.right - bounds.left, bounds.bottom - bounds.top, 32) != FALSE;
			HDC target = created ? screenshot.GetDC() : NULL;
			const bool captured = target && ::PrintWindow(m_hWnd, target, 0) != FALSE;
			if(target) screenshot.ReleaseDC();
			const CString path = CString(artifactDirectory.data()) + filename;
			return captured && ::IsWindowVisible(m_document_tree) && m_document_tree.m_tree.m_tree.IsScriptMode() && SUCCEEDED(screenshot.Save(path));
		};
		// Expose all actual context bands so each toolbar can be sampled.
		const HWND linkBand = m_contextAttributeBars.LinksBar();
		for(int band = 0; band < static_cast<int>(m_rebar.GetBandCount()); ++band) {
			REBARBANDINFO info = {}; info.cbSize = sizeof(info); info.fMask = RBBIM_CHILD;
			if(m_rebar.GetBandInfo(band, &info) && m_contextAttributeBars.IsBar(info.hwndChild)) m_rebar.ShowBand(band, TRUE);
		}
		UpdateLayout();
		themeStage("classic-apply",0);
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_LIGHT);
		ThemeManager::SetNamedPalette(INTERFACE_PALETTE_CLASSIC);
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
		bool samplingAlive = true;
		auto pumpSamplingMessages = [&]() {
			MSG message = {};
			for(unsigned dispatched = 0; dispatched < 256 && ::PeekMessageW(&message, NULL, 0, 0, PM_REMOVE); ++dispatched) {
				if(message.message == WM_QUIT) { ::PostQuitMessage(static_cast<int>(message.wParam)); samplingAlive = false; return; }
				::TranslateMessage(&message); ::DispatchMessageW(&message);
			}
		};
		auto classicPixel = [&](HWND window, int x, int y) {
			::RedrawWindow(window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
			HDC dc = ::GetDC(window); const COLORREF value = dc ? ::GetPixel(dc, x, y) : CLR_INVALID;
			if(dc) ::ReleaseDC(window, dc); return value;
		};
		RECT classicStatusRect = {}, classicToolbarRect = {};
		::GetClientRect(m_hWndStatusBar, &classicStatusRect); ::GetClientRect(m_CmdToolbar, &classicToolbarRect);
		const COLORREF classicStatus = classicPixel(m_hWndStatusBar, 2, classicStatusRect.bottom / 2);
		const COLORREF classicToolbar = classicPixel(m_CmdToolbar, 5, classicToolbarRect.bottom - 3);
		CStringA surfaceDetails;
		auto classicSurface = [&](HWND window, const char* phase) {
			std::vector<COLORREF> pixels;
			for(unsigned attempt = 0; attempt < 3 && samplingAlive; ++attempt) {
			pumpSamplingMessages();
			if(!samplingAlive) break;
			RECT rect = {};
			::RedrawWindow(window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
			if(!::GetClientRect(window, &rect) || rect.right <= 0 || rect.bottom <= 0) {
				surfaceDetails.AppendFormat("classic_capture_%s\tinvalid-client:%ld,%ld,%ld,%ld\r\n", phase, rect.left, rect.top, rect.right, rect.bottom);
				return pixels;
			}
			HDC dc = ::GetDC(window);
			if(!dc) { surfaceDetails.AppendFormat("classic_capture_%s\tno-dc\r\n", phase); return pixels; }
			pixels.reserve(static_cast<size_t>(rect.right) * static_cast<size_t>(rect.bottom) + 2);
			pixels.push_back(static_cast<COLORREF>(rect.right)); pixels.push_back(static_cast<COLORREF>(rect.bottom));
			bool valid = true; int invalidX = -1, invalidY = -1; BOOL invalidVisible = FALSE;
			RECT clip = {}; const int clipType = ::GetClipBox(dc, &clip);
			for(int y = 0; y < rect.bottom && samplingAlive; ++y) {
				for(int x = 0; x < rect.right; ++x) {
					const COLORREF pixel = ::GetPixel(dc, x, y); pixels.push_back(pixel);
					if(pixel == CLR_INVALID && valid) { invalidX = x; invalidY = y; invalidVisible = ::PtVisible(dc, x, y); valid = false; }
				}
				if((y & 7) == 7) pumpSamplingMessages();
			}
			::ReleaseDC(window, dc);
			RECT after = {}; const bool stableSize = ::GetClientRect(window, &after) && ::EqualRect(&rect, &after);
			if(!valid) {
				POINT screen = {invalidX, invalidY}; ::ClientToScreen(window, &screen);
				const HWND top = ::WindowFromPoint(screen); DWORD topPid = 0;
				if(top) ::GetWindowThreadProcessId(top, &topPid);
				wchar_t topClass[128] = {}; if(top) ::GetClassNameW(top, topClass, _countof(topClass));
				surfaceDetails.AppendFormat("classic_capture_%s\tinvalid=%d,%d screen=%ld,%ld point_visible=%d clip_type=%d clip=%ld,%ld,%ld,%ld own_window=%d top_class=%ls top_pid=%lu editor_pid=%lu visible=%d iconic=%d hung=%d\r\n", phase,
					invalidX, invalidY, screen.x, screen.y, invalidVisible ? 1 : 0, clipType, clip.left, clip.top, clip.right, clip.bottom,
					top == window ? 1 : 0, topClass, topPid, ::GetCurrentProcessId(), ::IsWindowVisible(window) ? 1 : 0,
					::IsIconic(m_hWnd) ? 1 : 0, ::IsHungAppWindow(m_hWnd) ? 1 : 0);
			}
			if(valid && stableSize && samplingAlive) return pixels;
			surfaceDetails.AppendFormat("classic_retry_%s_%u\tvalid=%d stable=%d before=%ld,%ld after=%ld,%ld\r\n", phase, attempt + 1,
				valid ? 1 : 0, stableSize ? 1 : 0, rect.right, rect.bottom, after.right, after.bottom);
			pixels.clear();
			if(attempt + 1 < 3 && samplingAlive) ::Sleep(50);
			}
			return pixels;
		};
		themeStage("classic-toolbar-pixels",0); const auto classicToolbarImage = classicSurface(m_CmdToolbar, "toolbar_before");
		themeStage("classic-status-pixels",0); const auto classicStatusImage = classicSurface(m_hWndStatusBar, "status_before");
		const bool classicScreenshot = captureMain(L"\\main-classic.bmp");
		bool surfacePixels = classicScreenshot;
		surfaceDetails.AppendFormat("screenshot_classic\t%d\r\n", classicScreenshot ? 1 : 0);
		auto sampleStatus = [&](const char* name, bool applied) {
			ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
			::RedrawWindow(m_hWndStatusBar, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
			RECT rect = {}; ::GetClientRect(m_hWndStatusBar, &rect);
			COLORREF pixel = CLR_INVALID;
			unsigned attempts = 0;
			for (; attempts < 20 && pixel == CLR_INVALID; ++attempts) {
				HDC dc = ::GetDC(m_hWndStatusBar);
				pixel = dc && rect.bottom > 4 ? ::GetPixel(dc, 2, rect.bottom / 2) : CLR_INVALID;
				if(dc) ::ReleaseDC(m_hWndStatusBar, dc);
				if (pixel == CLR_INVALID && attempts + 1 < 20) {
					// An occluded or not-yet-presented window has no readable screen
					// pixels. Wait for the same visible surface; never accept a
					// substituted colour or retry an incorrect valid colour.
					::SetForegroundWindow(m_hWnd);
					MSG message = {};
					while (::PeekMessage(&message, NULL, 0, 0, PM_REMOVE)) { ::TranslateMessage(&message); ::DispatchMessage(&message); }
					::RedrawWindow(m_hWndStatusBar, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
					::Sleep(50);
				}
			}
			const COLORREF expected = ThemeManager::ControlColor();
			const bool ok = applied && pixel == expected;
			surfaceDetails.AppendFormat("pixel_%s\t%d\r\npixel_%s_actual\t%lu\r\npixel_%s_expected\t%lu\r\n", name, ok ? 1 : 0, name, static_cast<unsigned long>(pixel), name, static_cast<unsigned long>(expected));
			surfaceDetails.AppendFormat("pixel_%s_attempts\t%u\r\n", name, attempts);
			surfacePixels = surfacePixels && ok;
			const HWND contextCombo = m_contextAttributeBars.HrefCatalogForPopulation();
			COMBOBOXINFO comboInfo = {}; comboInfo.cbSize = sizeof(comboInfo);
			COLORREF arrowPixel = CLR_INVALID, enabledArrowPixel = CLR_INVALID;
			if(contextCombo && ::IsWindowVisible(contextCombo) && ::GetComboBoxInfo(contextCombo, &comboInfo)) {
				const bool wasEnabled = ::IsWindowEnabled(contextCombo) != FALSE;
				auto sampleArrow = [&]() {
					::RedrawWindow(contextCombo, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
					HDC comboDc = ::GetDC(contextCombo);
					const COLORREF color = comboDc ? ::GetPixel(comboDc, comboInfo.rcButton.left + 2, comboInfo.rcButton.top + 2) : CLR_INVALID;
					if(comboDc) ::ReleaseDC(contextCombo, comboDc); return color;
				};
				::EnableWindow(contextCombo, FALSE); arrowPixel = sampleArrow();
				::EnableWindow(contextCombo, TRUE); enabledArrowPixel = sampleArrow();
				::EnableWindow(contextCombo, wasEnabled);
			}
			surfaceDetails.AppendFormat("combo_arrow_%s\t%lu\r\ncombo_arrow_enabled_%s\t%lu\r\n", name,
				static_cast<unsigned long>(arrowPixel), name, static_cast<unsigned long>(enabledArrowPixel));
			surfacePixels = arrowPixel == expected && enabledArrowPixel == expected && surfacePixels;
			const HWND tableCombo = ::GetDlgItem(m_contextAttributeBars.TableBar2(), IDC_VALIGN);
			COMBOBOXINFO tableInfo = {}; tableInfo.cbSize = sizeof(tableInfo);
			COLORREF tableDisabled = CLR_INVALID; bool disabledTextVisible = false;
			unsigned tableAttempts = 0; RECT tableClient = {}, tableScreen = {}, tableClip = {};
			bool tablePointVisible = false; const bool tableExists = tableCombo && ::IsWindow(tableCombo);
			const bool tableVisible = tableExists && ::IsWindowVisible(tableCombo);
			if(tableCombo && ::IsWindowVisible(tableCombo) && ::GetComboBoxInfo(tableCombo, &tableInfo)) {
				const bool wasEnabled = ::IsWindowEnabled(tableCombo) != FALSE;
				const LRESULT originalSelection = ::SendMessageW(tableCombo, CB_GETCURSEL, 0, 0);
				::SendMessageW(tableCombo, CB_SETCURSEL, 1, 0);
				::EnableWindow(tableCombo, FALSE);
				::GetClientRect(tableCombo, &tableClient); ::GetWindowRect(tableCombo, &tableScreen);
				const int sampleX = tableInfo.rcItem.right - 4, sampleY = (tableInfo.rcItem.top + tableInfo.rcItem.bottom) / 2;
				for(; tableAttempts < 20 && tableDisabled == CLR_INVALID; ++tableAttempts) {
					::RedrawWindow(tableCombo, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
					HDC tableDc = ::GetDC(tableCombo);
					if(tableDc) {
						::GetClipBox(tableDc, &tableClip); tablePointVisible = ::PtVisible(tableDc, sampleX, sampleY) != FALSE;
						if(sampleX >= tableClient.left && sampleX < tableClient.right && sampleY >= tableClient.top && sampleY < tableClient.bottom)
							tableDisabled = ::GetPixel(tableDc, sampleX, sampleY);
						if(tableDisabled != CLR_INVALID) {
							for(int y = tableInfo.rcItem.top; y < tableInfo.rcItem.bottom && !disabledTextVisible; ++y)
								for(int x = tableInfo.rcItem.left + 2; x < tableInfo.rcItem.right - 5; ++x)
									if(::GetPixel(tableDc, x, y) == ThemeManager::DisabledTextColor()) { disabledTextVisible = true; break; }
						}
						::ReleaseDC(tableCombo, tableDc);
					}
					if(tableDisabled == CLR_INVALID && tableAttempts + 1 < 20) {
						::SetForegroundWindow(m_hWnd); MSG message = {};
						while(::PeekMessage(&message, NULL, 0, 0, PM_REMOVE)) { ::TranslateMessage(&message); ::DispatchMessage(&message); }
						::Sleep(50);
					}
				}
				::EnableWindow(tableCombo, wasEnabled);
				::SendMessageW(tableCombo, CB_SETCURSEL, originalSelection, 0);
			}
			surfaceDetails.AppendFormat("table_combo_observation_%s\texists=%d visible=%d iconic=%d dpi=%u attempts=%u point_visible=%d client=%ld,%ld,%ld,%ld screen=%ld,%ld,%ld,%ld item=%ld,%ld,%ld,%ld clip=%ld,%ld,%ld,%ld\r\n", name,
				tableExists ? 1 : 0, tableVisible ? 1 : 0, ::IsIconic(m_hWnd) ? 1 : 0, tableExists ? UiMetrics::DpiForWindow(tableCombo) : 0, tableAttempts, tablePointVisible ? 1 : 0,
				tableClient.left, tableClient.top, tableClient.right, tableClient.bottom, tableScreen.left, tableScreen.top, tableScreen.right, tableScreen.bottom,
				tableInfo.rcItem.left, tableInfo.rcItem.top, tableInfo.rcItem.right, tableInfo.rcItem.bottom, tableClip.left, tableClip.top, tableClip.right, tableClip.bottom);
			surfaceDetails.AppendFormat("table_combo_disabled_%s\t%lu/%lu\r\n", name,
				static_cast<unsigned long>(tableDisabled), static_cast<unsigned long>(expected));
			surfaceDetails.AppendFormat("table_combo_disabled_text_%s\t%d\r\n", name, disabledTextVisible ? 1 : 0);
			surfacePixels = tableDisabled == expected && disabledTextVisible && surfacePixels;
			if(captureAppearance) {
				const wchar_t* filename = !strcmp(name, "latte") ? L"\\main-latte.bmp" :
					!strcmp(name, "sepia") ? L"\\main-sepia.bmp" :
					!strcmp(name, "solarized") ? L"\\main-solarized.bmp" :
					!strcmp(name, "custom") ? L"\\main-custom.bmp" : L"\\main-dark.bmp";
				const bool valid = captureMain(filename);
				surfaceDetails.AppendFormat("screenshot_%s\t%d\r\n", name, valid ? 1 : 0);
				surfacePixels = surfacePixels && valid;
			}
			// Sample the lower interior of the actual command toolbar; unlike the
			// status probe this deliberately avoids button icons and captions.
			HWND toolbar = m_CmdToolbar; RECT toolbarRect = {};
			::RedrawWindow(toolbar, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
			::GetClientRect(toolbar, &toolbarRect); HDC toolbarDc = ::GetDC(toolbar);
			int matches = 0, observed = 0;
			if(toolbarDc && toolbarRect.bottom > 5) for(int x = 3; x < toolbarRect.right - 3; x += 4) {
				const COLORREF value = ::GetPixel(toolbarDc, x, toolbarRect.bottom - 3);
				if(value != CLR_INVALID) { ++observed; if(value == expected) ++matches; }
			}
			if(toolbarDc) ::ReleaseDC(toolbar, toolbarDc);
			surfaceDetails.AppendFormat("toolbar_%s_matches\t%d\r\ntoolbar_%s_observed\t%d\r\n", name, matches, name, observed);
			::RedrawWindow(m_rebar, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
			HDC rebarDc = ::GetWindowDC(m_rebar); int borders = 0, borderMatches = 0;
			if(rebarDc) {
				for(int band = 0; band < static_cast<int>(m_rebar.GetBandCount()); ++band) {
					RECT bandRect = {}; REBARBANDINFO info = {}; info.cbSize = sizeof(info); info.fMask = RBBIM_STYLE;
					if(!m_rebar.GetBandInfo(band, &info) || (info.fStyle & RBBS_HIDDEN) || !m_rebar.GetRect(band, &bandRect) || bandRect.right <= bandRect.left) continue;
					const COLORREF border = ::GetPixel(rebarDc, bandRect.left + (bandRect.right - bandRect.left) / 2, bandRect.bottom - 1);
					surfaceDetails.AppendFormat("rebar_%s_band%d\t%lu/%lu:%ld,%ld,%ld,%ld\r\n", name, band,
						static_cast<unsigned long>(border), static_cast<unsigned long>(ThemeManager::BorderColor()),
						bandRect.left, bandRect.top, bandRect.right, bandRect.bottom);
					if(border != CLR_INVALID) { ++borders; if(border == ThemeManager::BorderColor()) ++borderMatches; }
				}
				::ReleaseDC(m_rebar, rebarDc);
			}
			surfaceDetails.AppendFormat("rebar_%s_matches\t%d\r\nrebar_%s_observed\t%d\r\n", name, borderMatches, name, borders);
			for(const auto& target : {std::make_pair("scripts", m_ScriptsToolbar.m_hWnd), std::make_pair("context", linkBand),
				std::make_pair("context_table", m_contextAttributeBars.TableBar()),
				std::make_pair("context_table2", m_contextAttributeBars.TableBar2())}) {
				RECT targetRect = {}; const bool visible = target.second && ::IsWindowVisible(target.second);
				if(visible) ::RedrawWindow(target.second, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
				if(visible) ::GetClientRect(target.second, &targetRect);
				HDC targetDc = visible ? ::GetDC(target.second) : NULL; int hits = 0, samples = 0;
				if(targetDc && targetRect.bottom > 5) for(int x = 3; x < targetRect.right - 3; x += 4) {
					const COLORREF value = ::GetPixel(targetDc, x, targetRect.bottom - 3);
					if(value != CLR_INVALID) { ++samples; if(value == expected) ++hits; }
				}
				if(targetDc) ::ReleaseDC(target.second, targetDc);
				surfaceDetails.AppendFormat("%s_%s_matches\t%d\r\n%s_%s_observed\t%d\r\n", target.first, name, hits, target.first, name, samples);
			}
		};
		struct ToolbarButtonPixels { int command; RECT bounds; std::vector<COLORREF> pixels; };
		auto captureButtons = [&](bool enabled) {
			std::vector<ToolbarButtonPixels> buttons;
			::RedrawWindow(m_CmdToolbar, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
			HDC dc = ::GetDC(m_CmdToolbar); RECT client = {}; ::GetClientRect(m_CmdToolbar, &client);
			if(!dc) return buttons;
			const int count = static_cast<int>(::SendMessageW(m_CmdToolbar, TB_BUTTONCOUNT, 0, 0));
			for(int index = 0; index < count; ++index) {
				TBBUTTON button = {}; RECT bounds = {};
				if(!::SendMessageW(m_CmdToolbar, TB_GETBUTTON, index, reinterpret_cast<LPARAM>(&button)) ||
					!::SendMessageW(m_CmdToolbar, TB_GETITEMRECT, index, reinterpret_cast<LPARAM>(&bounds)) ||
					(button.fsStyle & BTNS_SEP) || ((button.fsState & TBSTATE_ENABLED) != 0) != enabled || (button.fsState & TBSTATE_HIDDEN) ||
					button.iBitmap < 0 || bounds.left < 0 || bounds.top < 0 || bounds.right > client.right || bounds.bottom > client.bottom)
					continue;
				ToolbarButtonPixels image = {}; image.command = button.idCommand; image.bounds = bounds;
				for(int y = bounds.top; y < bounds.bottom && samplingAlive; ++y) {
					for(int x = bounds.left; x < bounds.right; ++x) image.pixels.push_back(::GetPixel(dc, x, y));
					if(((y - bounds.top) & 7) == 7) pumpSamplingMessages();
				}
				if(!samplingAlive) { buttons.clear(); break; }
				buttons.push_back(std::move(image));
			}
			::ReleaseDC(m_CmdToolbar, dc); return buttons;
		};
		themeStage("sample-latte",0); sampleStatus("latte", ThemeManager::SetNamedPalette(INTERFACE_PALETTE_CATPPUCCIN_LATTE));
		const COLORREF latteBackground = ThemeManager::ControlColor();
		const auto latteButtons = captureButtons(true);
		themeStage("sample-sepia",0); sampleStatus("sepia", ThemeManager::SetNamedPalette(INTERFACE_PALETTE_SEPIA));
		const COLORREF sepiaBackground = ThemeManager::ControlColor();
		const auto sepiaButtons = captureButtons(true);
		int iconButtonsChecked = 0, iconButtonsPassed = 0;
		for(const auto& first : latteButtons) {
			const auto match = std::find_if(sepiaButtons.begin(), sepiaButtons.end(), [&](const ToolbarButtonPixels& second) {
				return second.command == first.command && ::EqualRect(&second.bounds, &first.bounds);
			});
			if(match == sepiaButtons.end() || first.pixels.empty() || first.pixels.size() != match->pixels.size()) continue;
			++iconButtonsChecked; int sharedArtwork = 0, changedBackground = 0; bool valid = true;
			for(size_t pixel = 0; pixel < first.pixels.size(); ++pixel) {
				const COLORREF a = first.pixels[pixel], b = match->pixels[pixel];
				valid = valid && a != CLR_INVALID && b != CLR_INVALID;
				if(a != latteBackground && b != sepiaBackground) ++sharedArtwork;
				if(a == latteBackground && b == sepiaBackground) ++changedBackground;
			}
			if(valid && sharedArtwork >= 2 && changedBackground >= 2) ++iconButtonsPassed;
			else {
				POINT point = {(first.bounds.left + first.bounds.right) / 2, (first.bounds.top + first.bounds.bottom) / 2};
				::ClientToScreen(m_CmdToolbar, &point);
				const HWND topAtPoint = ::WindowFromPoint(point);
				DWORD topProcess = 0; if(topAtPoint) ::GetWindowThreadProcessId(topAtPoint, &topProcess);
				wchar_t topClass[128] = {}; if(topAtPoint) ::GetClassNameW(topAtPoint, topClass, _countof(topClass));
				HDC dc = ::GetDC(m_CmdToolbar);
				const BOOL visible = dc ? ::PtVisible(dc, (first.bounds.left + first.bounds.right) / 2, (first.bounds.top + first.bounds.bottom) / 2) : FALSE;
				if(dc) ::ReleaseDC(m_CmdToolbar, dc);
				surfaceDetails.AppendFormat("icon_failure_%d\t%d/%d\r\nicon_observation_%d\tpoint_visible=%d own_window=%d class=%ls top_pid=%lu editor_pid=%lu editor_hung=%d first=%lu,%lu backgrounds=%lu,%lu\r\n", first.command, sharedArtwork, changedBackground,
					first.command, visible ? 1 : 0, topAtPoint == m_CmdToolbar.m_hWnd ? 1 : 0, topClass, topProcess, ::GetCurrentProcessId(), ::IsHungAppWindow(m_hWnd) ? 1 : 0,
					static_cast<unsigned long>(first.pixels.front()), static_cast<unsigned long>(match->pixels.front()),
					static_cast<unsigned long>(latteBackground), static_cast<unsigned long>(sepiaBackground));
			}
		}
		surfaceDetails.AppendFormat("icon_buttons_checked\t%d\r\nicon_buttons_passed\t%d\r\n", iconButtonsChecked, iconButtonsPassed);
		surfacePixels = samplingAlive && iconButtonsChecked >= 10 && static_cast<size_t>(iconButtonsChecked) == latteButtons.size() &&
			latteButtons.size() == sepiaButtons.size() && iconButtonsChecked == iconButtonsPassed && surfacePixels;
		// Disable several known visible buttons temporarily and compare their
		// real disabled rendering on both palette surfaces, then restore state.
		std::vector<std::pair<int, LRESULT>> savedButtonStates;
		for(size_t index = 0; index < latteButtons.size() && index < 3; ++index) {
			const int command = latteButtons[index].command;
			const LRESULT state = ::SendMessageW(m_CmdToolbar, TB_GETSTATE, command, 0);
			savedButtonStates.emplace_back(command, state);
			::SendMessageW(m_CmdToolbar, TB_ENABLEBUTTON, command, MAKELONG(FALSE, 0));
		}
		ThemeManager::SetNamedPalette(INTERFACE_PALETTE_CATPPUCCIN_LATTE);
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
		const auto disabledLatte = captureButtons(false);
		ThemeManager::SetNamedPalette(INTERFACE_PALETTE_SEPIA);
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
		const auto disabledSepia = captureButtons(false);
		int disabledChecked = 0, disabledPassed = 0;
		for(const auto& first : disabledLatte) {
			const auto match = std::find_if(disabledSepia.begin(), disabledSepia.end(), [&](const ToolbarButtonPixels& second) {
				return second.command == first.command && ::EqualRect(&second.bounds, &first.bounds);
			});
			if(match == disabledSepia.end() || first.pixels.empty() || first.pixels.size() != match->pixels.size()) continue;
			++disabledChecked; int artwork = 0, background = 0; bool valid = true;
			for(size_t pixel = 0; pixel < first.pixels.size(); ++pixel) {
				const COLORREF a = first.pixels[pixel], b = match->pixels[pixel];
				valid = valid && a != CLR_INVALID && b != CLR_INVALID;
				if(a != latteBackground && b != sepiaBackground) ++artwork;
				if(a == latteBackground && b == sepiaBackground) ++background;
			}
			if(valid && artwork >= 2 && background >= 2) ++disabledPassed;
			else surfaceDetails.AppendFormat("disabled_icon_failure_%d\t%d/%d\r\n", first.command, artwork, background);
		}
		for(const auto& state : savedButtonStates)
			::SendMessageW(m_CmdToolbar, TB_SETSTATE, state.first, MAKELONG(state.second, 0));
		surfaceDetails.AppendFormat("disabled_icons_checked\t%d\r\ndisabled_icons_passed\t%d\r\n", disabledChecked, disabledPassed);
		surfacePixels = savedButtonStates.size() == 3 && disabledChecked >= 3 &&
			static_cast<size_t>(disabledChecked) == disabledLatte.size() && disabledLatte.size() == disabledSepia.size() &&
			disabledChecked == disabledPassed && surfacePixels;
		sampleStatus("solarized", ThemeManager::SetNamedPalette(INTERFACE_PALETTE_SOLARIZED_LIGHT));
		ThemeManager::CustomPalette surfaceProbe; surfaceProbe.id = L"surface-probe"; surfaceProbe.name = L"Surface probe";
		surfaceProbe.base = ThemeManager::CustomPaletteBase::Light;
		surfaceProbe.present[THEME_COLOR_CONTROL] = true; surfaceProbe.colors[THEME_COLOR_CONTROL] = RGB(177, 213, 231);
		sampleStatus("custom", ThemeManager::SetCustomPalette(surfaceProbe));
		if(ThemeManager::IsDarkModeSupported()) sampleStatus("dark", ThemeManager::SetNamedPalette(INTERFACE_PALETTE_GRAPHITE));
		ThemeManager::SetNamedPalette(INTERFACE_PALETTE_CLASSIC);
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_LIGHT);
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
		const COLORREF restoredStatus = classicPixel(m_hWndStatusBar, 2, classicStatusRect.bottom / 2);
		const COLORREF restoredToolbar = classicPixel(m_CmdToolbar, 5, classicToolbarRect.bottom - 3);
		const auto restoredToolbarImage = classicSurface(m_CmdToolbar, "toolbar_after");
		const auto restoredStatusImage = classicSurface(m_hWndStatusBar, "status_after");
		auto compareClassic = [&](const char* name, const std::vector<COLORREF>& before, const std::vector<COLORREF>& after) {
			size_t different = 0, first = 0;
			const size_t common = min(before.size(), after.size());
			for(size_t index = 0; index < common; ++index) if(before[index] != after[index]) {
				if(different++ == 0) first = index;
			}
			const bool equal = !before.empty() && before.size() == after.size() && different == 0;
			surfaceDetails.AppendFormat("classic_%s_before_size\t%I64u\r\nclassic_%s_after_size\t%I64u\r\nclassic_%s_differences\t%I64u\r\n", name,
				static_cast<unsigned long long>(before.size()), name, static_cast<unsigned long long>(after.size()), name, static_cast<unsigned long long>(different));
			if(different) surfaceDetails.AppendFormat("classic_%s_first_diff\t%I64u:%lu/%lu\r\n", name,
				static_cast<unsigned long long>(first), static_cast<unsigned long>(before[first]), static_cast<unsigned long>(after[first]));
			return equal;
		};
		const bool toolbarSame = compareClassic("toolbar", classicToolbarImage, restoredToolbarImage);
		const bool statusSame = compareClassic("status", classicStatusImage, restoredStatusImage);
		surfaceDetails.AppendFormat("classic_toolbar_point\t%lu/%lu\r\nclassic_status_point\t%lu/%lu\r\n",
			static_cast<unsigned long>(classicToolbar), static_cast<unsigned long>(restoredToolbar),
			static_cast<unsigned long>(classicStatus), static_cast<unsigned long>(restoredStatus));
		const bool classicRestored = classicStatus != CLR_INVALID && classicToolbar != CLR_INVALID &&
			classicStatus == restoredStatus && classicToolbar == restoredToolbar && toolbarSame && statusSame;
		surfaceDetails.AppendFormat("classic_restored\t%d\r\ndark_supported\t%d\r\n", classicRestored ? 1 : 0, ThemeManager::IsDarkModeSupported() ? 1 : 0);
		const ThemeManager::ApplyDiagnostics beforeRefresh = ThemeManager::GetApplyDiagnostics();
		const bool refreshChanged = ThemeManager::RefreshSystemTheme();
		const ThemeManager::ApplyDiagnostics afterRefresh = ThemeManager::GetApplyDiagnostics();
		CStringA row; row.Format("initial_applied\t%I64u\r\nrepeated_delta\t%I64u\r\nnew_child_auto\t%d\r\nreentrant\t%I64u\r\nhidden_preserved\t%d\r\norder_preserved\t%d\r\ndeleted_band_cleared\t%d\r\nreused_band_fresh\t%d\r\ngdi_delta\t%d\r\nuser_delta\t%d\r\nuser_delta_first20\t%d\r\nuser_delta_second20\t%d\r\nset_user_delta\t%d\r\napply_user_delta\t%d\r\ntheme_message_user\t%I64d\r\nnative_palette_user\t%I64d\r\nfbe_message_user\t%I64d\r\nredraw_user\t%I64d\r\nrefresh_noop\t%d\r\n",
			initial.applied, repeated.applied - initial.applied, newChildThemed ? 1 : 0,
			afterRefresh.reentrant, hiddenPreserved ? 1 : 0,
			orderPreserved ? 1 : 0, deletedBandCleared ? 1 : 0, reusedBandFresh ? 1 : 0,
			static_cast<int>(gdiAfter) - static_cast<int>(gdiBefore),
			static_cast<int>(userAfter) - static_cast<int>(userBefore),
			static_cast<int>(userAt20) - static_cast<int>(userBefore),
			static_cast<int>(userAfter) - static_cast<int>(userAt20),
			setUserDelta, applyUserDelta,
			afterRefresh.themeMessageUser, afterRefresh.nativePaletteUser,
			afterRefresh.fbeMessageUser, afterRefresh.redrawUser,
			!refreshChanged && afterRefresh.applied == beforeRefresh.applied ? 1 : 0);
		row += surfaceDetails; row.AppendFormat("surface_pixels\t%d\r\n", surfacePixels ? 1 : 0);
		DWORD written = 0; output.Write(row, static_cast<DWORD>(row.GetLength()), &written);
		output.Close(); PostMessage(WM_CLOSE); return 0;
	}
	if (IsFbeTestScenario(L"themed-message-behavior"))
	{
		static std::atomic<int> arrowSeen(0), arrowFocus(0), spaceDownSeen(0), spaceUpSeen(0), arrowActive(0);
		struct KeyboardProbe {
			static LRESULT CALLBACK Observe(int code, WPARAM action, LPARAM value) {
				if(code >= 0 && action == PM_REMOVE) {
					const MSG* message = reinterpret_cast<const MSG*>(value);
					if(message->message == WM_KEYDOWN && message->wParam == VK_RIGHT) {
						wchar_t delay[2] = {};
						if(::GetEnvironmentVariableW(L"FBE_NEXT_TEST_ARROW_DELAY", delay, _countof(delay)) == 1 && delay[0] == L'1') ::Sleep(250);
						arrowFocus.store(::GetDlgCtrlID(::GetFocus()));
						arrowActive.store(::GetActiveWindow() == ::GetAncestor(message->hwnd, GA_ROOT) ? 1 : 0);
						arrowSeen.store(1);
					}
					if(message->wParam == VK_SPACE && message->message == WM_KEYDOWN) spaceDownSeen.store(1);
					if(message->wParam == VK_SPACE && message->message == WM_KEYUP) spaceUpSeen.store(1);
				}
				return ::CallNextHookEx(NULL, code, action, value);
			}
		};
		HHOOK keyboardProbe = ::SetWindowsHookExW(WH_GETMESSAGE, KeyboardProbe::Observe, NULL, ::GetCurrentThreadId());
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK);
		CStringA header("case\tresult\twindow\tgeometry\tcontent\tkeyboard\tdpi_geometry\tdpi_font\tbounds\r\n");
		DWORD written = 0; output.Write(header, static_cast<DWORD>(header.GetLength()), &written);
		auto runDialog = [&](const char* name, UINT type, int action, int expected, int textLength)
		{
			CStringW caption(L"FBE themed message behavior probe");
			CStringW message;
			for(int index = 0; index < textLength; ++index) message.AppendChar(L'X');
			bool found = false, geometry = false, content = false, keyboard = false;
			bool dpiGeometry = true, dpiFont = true;
			CStringA bounds;
			std::thread driver([&]()
			{
				HWND dialog = NULL;
				for(int retry = 0; retry < 500 && dialog == NULL; ++retry)
				{
					dialog = ::FindWindowW(L"FBEThemedMessageDialog", caption);
					if(dialog == NULL) ::Sleep(10);
				}
				if(dialog == NULL) return;
				found = true;
				const UINT firstId = (type & MB_TYPEMASK) == MB_YESNO || (type & MB_TYPEMASK) == MB_YESNOCANCEL ? IDYES : IDOK;
				HWND firstButton = NULL, edit = NULL;
				for(int retry = 0; retry < 500 && (firstButton == NULL || edit == NULL || !::IsWindowVisible(dialog)); ++retry)
				{
					firstButton = ::GetDlgItem(dialog, firstId);
					edit = ::FindWindowExW(dialog, NULL, WC_EDITW, NULL);
					if(firstButton == NULL || edit == NULL || !::IsWindowVisible(dialog)) ::Sleep(10);
				}
				if(firstButton == NULL || edit == NULL) return;
				::Sleep(20); // Initial default focus is assigned immediately after ShowWindow.
				RECT outer = {}, client = {}, buttonRect = {};
				::GetWindowRect(dialog, &outer); ::GetClientRect(dialog, &client);
				if(firstButton != NULL) ::GetWindowRect(firstButton, &buttonRect);
				::MapWindowPoints(NULL, dialog, reinterpret_cast<LPPOINT>(&buttonRect), 2);
				MONITORINFO monitor = {}; monitor.cbSize = sizeof(monitor);
				HMONITOR nearest = ::MonitorFromWindow(dialog, MONITOR_DEFAULTTONEAREST);
				geometry = nearest != NULL && ::GetMonitorInfoW(nearest, &monitor) &&
					outer.left >= monitor.rcWork.left && outer.top >= monitor.rcWork.top &&
					outer.right <= monitor.rcWork.right && outer.bottom <= monitor.rcWork.bottom &&
					firstButton != NULL && buttonRect.left >= client.left && buttonRect.top >= client.top &&
					buttonRect.right <= client.right && buttonRect.bottom <= client.bottom;
				bounds.Format("outer=%ld,%ld,%ld,%ld;work=%ld,%ld,%ld,%ld;client=%ld,%ld,%ld,%ld;button=%ld,%ld,%ld,%ld",
					outer.left, outer.top, outer.right, outer.bottom,
					monitor.rcWork.left, monitor.rcWork.top, monitor.rcWork.right, monitor.rcWork.bottom,
					client.left, client.top, client.right, client.bottom,
					buttonRect.left, buttonRect.top, buttonRect.right, buttonRect.bottom);
				content = edit != NULL && ::GetWindowTextLengthW(edit) == textLength;
				switch(action)
				{
				case 0: // A forged notification without a button HWND must be ignored.
					::SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDYES, BN_CLICKED), 0);
					keyboard = ::IsWindow(dialog) != FALSE;
					if(HWND button = ::GetDlgItem(dialog, IDNO)) ::SendMessageW(button, BM_CLICK, 0, 0);
					break;
				case 1: // Yes/No has no Esc answer.
					::PostMessageW(dialog, WM_KEYDOWN, VK_ESCAPE, 0); ::Sleep(80);
					keyboard = ::IsWindow(dialog) != FALSE;
					if(HWND button = ::GetDlgItem(dialog, IDNO)) ::SendMessageW(button, BM_CLICK, 0, 0);
					break;
				case 2: { // Tab changes focus; Enter activates that button, not the old default.
					if(firstButton != NULL) ::PostMessageW(firstButton, WM_KEYDOWN, VK_TAB, 0);
					HWND noButton = ::GetDlgItem(dialog, IDNO);
					for(int retry = 0; retry < 100 && !keyboard; ++retry)
					{
						GUITHREADINFO focus = {}; focus.cbSize = sizeof(focus);
						keyboard = noButton != NULL &&
							::GetGUIThreadInfo(::GetWindowThreadProcessId(dialog, NULL), &focus) &&
							focus.hwndFocus == noButton;
						if(!keyboard) ::Sleep(10);
					}
					if(keyboard) ::PostMessageW(noButton, WM_KEYDOWN, VK_RETURN, 0);
					else if(noButton != NULL) ::SendMessageW(noButton, BM_CLICK, 0, 0);
					break;
				}
				case 3: // The second button is the native default for MB_DEFBUTTON2.
					keyboard = true; ::PostMessageW(dialog, WM_KEYDOWN, VK_RETURN, 0); break;
				case 4:
					keyboard = true; ::PostMessageW(dialog, WM_CLOSE, 0, 0); break;
				case 5:
					keyboard = true; ::PostMessageW(dialog, WM_KEYDOWN, VK_ESCAPE, 0); break;
				case 6:
					keyboard = true;
					for(UINT dpi : { 96u, 120u, 144u, 192u })
					{
						RECT suggested = {}; ::GetWindowRect(dialog, &suggested);
						::SendMessageW(dialog, WM_DPICHANGED, MAKEWPARAM(dpi, dpi), reinterpret_cast<LPARAM>(&suggested));
						RECT resized = {}, resizedClient = {}, resizedButton = {};
						::GetWindowRect(dialog, &resized); ::GetClientRect(dialog, &resizedClient);
						::GetWindowRect(firstButton, &resizedButton);
						::MapWindowPoints(NULL, dialog, reinterpret_cast<LPPOINT>(&resizedButton), 2);
						MONITORINFO currentMonitor = {}; currentMonitor.cbSize = sizeof(currentMonitor);
						HMONITOR current = ::MonitorFromWindow(dialog, MONITOR_DEFAULTTONEAREST);
						dpiGeometry = dpiGeometry && current != NULL && ::GetMonitorInfoW(current, &currentMonitor) &&
							resized.left >= currentMonitor.rcWork.left && resized.top >= currentMonitor.rcWork.top &&
							resized.right <= currentMonitor.rcWork.right && resized.bottom <= currentMonitor.rcWork.bottom &&
							resizedButton.left >= resizedClient.left && resizedButton.top >= resizedClient.top &&
							resizedButton.right <= resizedClient.right && resizedButton.bottom <= resizedClient.bottom;
						LOGFONTW font = {};
						HFONT editFont = reinterpret_cast<HFONT>(::SendMessageW(edit, WM_GETFONT, 0, 0));
						dpiFont = dpiFont && editFont != NULL && ::GetObjectW(editFont, sizeof(font), &font) == sizeof(font) &&
							font.lfHeight != 0;
						content = content && ::GetWindowTextLengthW(edit) == textLength;
					}
					if(HWND button = ::GetDlgItem(dialog, IDOK)) ::SendMessageW(button, BM_CLICK, 0, 0);
					break;
				case 7: { // The localized '&' mnemonic must activate its actual button.
					HWND noButton = ::GetDlgItem(dialog, IDNO);
					wchar_t label[128] = {};
					if(noButton != NULL) ::GetWindowTextW(noButton, label, _countof(label));
					const wchar_t* mnemonic = wcschr(label, L'&');
					if(mnemonic != NULL && mnemonic[1] != L'\0')
						::PostMessageW(dialog, WM_SYSCHAR, static_cast<WPARAM>(mnemonic[1]), 1 << 29);
					::Sleep(100);
					keyboard = mnemonic != NULL && !::IsWindow(dialog);
					if(::IsWindow(dialog) && noButton != NULL) ::SendMessageW(noButton, BM_CLICK, 0, 0);
					break;
				}
				case 8: { // Arrows move button focus; Space activates the focused button.
					HWND noButton = ::GetDlgItem(dialog, IDNO);
					arrowSeen.store(0); arrowFocus.store(0); arrowActive.store(0); spaceDownSeen.store(0); spaceUpSeen.store(0);
					GUITHREADINFO initial = {}; initial.cbSize = sizeof(initial);
					bool initialInfo = false;
					for(int retry = 0; retry < 200; ++retry) {
						initialInfo = ::GetGUIThreadInfo(::GetWindowThreadProcessId(dialog, NULL), &initial) != FALSE;
						if(initialInfo && initial.hwndFocus == firstButton) break;
						::Sleep(10);
					}
					const int initialFocus = initialInfo && initial.hwndFocus ? ::GetDlgCtrlID(initial.hwndFocus) : 0;
					const bool arrowPosted = initial.hwndFocus == firstButton && ::PostMessageW(firstButton, WM_KEYDOWN, VK_RIGHT, 0) != FALSE;
					GUITHREADINFO focus = {}; focus.cbSize = sizeof(focus);
					bool focusInfo = false;
					for(int retry = 0; retry < 200 && arrowPosted && ::IsWindow(dialog); ++retry) {
						focusInfo = ::GetGUIThreadInfo(::GetWindowThreadProcessId(dialog, NULL), &focus) != FALSE;
						if(arrowSeen.load() && focusInfo && focus.hwndFocus == noButton) break;
						::Sleep(10);
					}
					const int afterFocus = focusInfo && focus.hwndFocus ? ::GetDlgCtrlID(focus.hwndFocus) : 0;
					keyboard = keyboardProbe != NULL && arrowPosted && arrowSeen.load() && noButton != NULL && focusInfo &&
						focus.hwndFocus == noButton;
					if(keyboard)
					{
						const bool downPosted = ::PostMessageW(noButton, WM_KEYDOWN, VK_SPACE, 0) != FALSE;
						const bool upPosted = ::PostMessageW(noButton, WM_KEYUP, VK_SPACE, 0) != FALSE;
						for(int retry = 0; retry < 200 && ::IsWindow(dialog); ++retry) ::Sleep(10);
						keyboard = downPosted && upPosted && spaceDownSeen.load() && spaceUpSeen.load() && !::IsWindow(dialog);
					}
					bounds.AppendFormat(";hook=%d;initial=%d;arrow_posted=%d;arrow_seen=%d;arrow_focus=%d;arrow_active=%d;after=%d;space_down=%d;space_up=%d;closed=%d",
						keyboardProbe != NULL ? 1 : 0, initialFocus, arrowPosted ? 1 : 0, arrowSeen.load(), arrowFocus.load(), arrowActive.load(), afterFocus,
						spaceDownSeen.load(), spaceUpSeen.load(), ::IsWindow(dialog) ? 0 : 1);
					if(::IsWindow(dialog) && noButton != NULL) ::SendMessageW(noButton, BM_CLICK, 0, 0);
					break;
				}
				case 9: { // A long message must be focusable and readable to its last line.
					::PostMessageW(firstButton, WM_KEYDOWN, VK_TAB, 0);
					bool editFocused = false;
					for(int retry = 0; retry < 100 && !editFocused; ++retry)
					{
						GUITHREADINFO focus = {}; focus.cbSize = sizeof(focus);
						editFocused = ::GetGUIThreadInfo(::GetWindowThreadProcessId(dialog, NULL), &focus) &&
							focus.hwndFocus == edit;
						if(!editFocused) ::Sleep(10);
					}
					bool lastLineVisible = false, returnedToButton = false;
					LRESULT observedLines = 0, observedLast = 0, observedPosition = 0;
					RECT observedTextArea = {};
					if(editFocused)
					{
						for(int page = 0; page < 256; ++page)
							::SendMessageW(edit, WM_KEYDOWN, VK_NEXT, 0);
						observedLines = ::SendMessageW(edit, EM_GETLINECOUNT, 0, 0);
						observedLast = ::SendMessageW(edit, EM_LINEINDEX, observedLines - 1, 0);
						observedPosition = ::SendMessageW(edit, EM_POSFROMCHAR, observedLast, 0);
						::SendMessageW(edit, EM_GETRECT, 0, reinterpret_cast<LPARAM>(&observedTextArea));
						const int y = GET_Y_LPARAM(observedPosition);
						lastLineVisible = observedLines > 1 && y >= observedTextArea.top && y < observedTextArea.bottom;
						::PostMessageW(edit, WM_KEYDOWN, VK_TAB, 0);
						for(int retry = 0; retry < 100 && !returnedToButton; ++retry)
						{
							GUITHREADINFO focus = {}; focus.cbSize = sizeof(focus);
							returnedToButton = ::GetGUIThreadInfo(::GetWindowThreadProcessId(dialog, NULL), &focus) &&
								focus.hwndFocus == firstButton;
							if(!returnedToButton) ::Sleep(10);
						}
					}
					keyboard = editFocused && lastLineVisible && returnedToButton;
					bounds.AppendFormat(";focus=%d;last=%d;return=%d;lines=%Id;index=%Id;y=%d;area=%ld,%ld",
						editFocused ? 1 : 0, lastLineVisible ? 1 : 0, returnedToButton ? 1 : 0,
						observedLines, observedLast, GET_Y_LPARAM(observedPosition), observedTextArea.top, observedTextArea.bottom);
					if(keyboard) ::PostMessageW(firstButton, WM_KEYDOWN, VK_RETURN, 0);
					else ::SendMessageW(firstButton, BM_CLICK, 0, 0); // Cleanup only; keyboard remains failed.
					break;
				}
				}
			});
			const int result = ThemeManager::MessageBox(m_hWnd, message, caption, type);
			driver.join();
			CStringA row; row.Format("%s\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%s\r\n", name, result == expected ? 1 : 0,
				found ? 1 : 0, geometry ? 1 : 0, content ? 1 : 0, keyboard ? 1 : 0,
				dpiGeometry ? 1 : 0, dpiFont ? 1 : 0, bounds.GetString());
			output.Write(row, static_cast<DWORD>(row.GetLength()), &written); output.Flush();
		};
		runDialog("forged-command", MB_YESNO | MB_ICONQUESTION, 0, IDNO, 20);
		runDialog("yesno-escape", MB_YESNO | MB_ICONQUESTION, 1, IDNO, 20);
		runDialog("focused-enter", MB_YESNOCANCEL | MB_ICONWARNING, 2, IDNO, 20);
		runDialog("default-second", MB_YESNO | MB_DEFBUTTON2, 3, IDNO, 20);
		runDialog("close-cancel", MB_YESNOCANCEL, 4, IDCANCEL, 20);
		runDialog("escape-cancel", MB_OKCANCEL, 5, IDCANCEL, 20);
		runDialog("long-warning", MB_OK | MB_ICONWARNING, 6, IDOK, 10000);
		runDialog("localized-mnemonic", MB_YESNO, 7, IDNO, 20);
		runDialog("arrow-space", MB_YESNO, 8, IDNO, 20);
		runDialog("long-keyboard-scroll", MB_OK | MB_ICONWARNING, 9, IDOK, 10000);
		if(keyboardProbe) ::UnhookWindowsHookEx(keyboardProbe);
		output.Close(); PostMessage(WM_CLOSE); return 0;
	}
	if (IsFbeTestScenario(L"themed-message-quit"))
	{
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK);
		const DWORD mainThread = ::GetCurrentThreadId();
		bool found = false, posted = false;
		std::thread driver([&]()
		{
			HWND dialog = NULL;
			for(int retry = 0; retry < 500 && dialog == NULL; ++retry)
			{
				dialog = ::FindWindowW(L"FBEThemedMessageDialog", L"FBE themed quit probe");
				if(dialog == NULL) ::Sleep(10);
			}
			if(dialog == NULL) return;
			found = true;
			posted = ::PostThreadMessageW(mainThread, WM_QUIT, 73, 0) != FALSE;
		});
		const int answer = ThemeManager::MessageBox(m_hWnd, L"Application exit must not become a dialog answer.",
			L"FBE themed quit probe", MB_YESNOCANCEL | MB_ICONWARNING);
		driver.join();
		const bool ownerEnabled = ::IsWindowEnabled(m_hWnd) != FALSE;
		const bool destroyed = ::FindWindowW(L"FBEThemedMessageDialog", L"FBE themed quit probe") == NULL;
		CStringA row; row.Format("found\t%d\r\nposted\t%d\r\nno_answer\t%d\r\nowner_enabled\t%d\r\ndestroyed\t%d\r\n",
			found ? 1 : 0, posted ? 1 : 0, answer == 0 ? 1 : 0, ownerEnabled ? 1 : 0, destroyed ? 1 : 0);
		DWORD written = 0; output.Write(row, static_cast<DWORD>(row.GetLength()), &written);
		output.Close(); return 0; // Show reposts the original WM_QUIT for the outer loop.
	}
	if (IsFbeTestScenario(L"themed-message-native-parity"))
	{
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK);
		struct ButtonSet { const char* name; UINT type; UINT ids[3]; int count; };
		const ButtonSet sets[] = {
			{ "ok", MB_OK, { IDOK, 0, 0 }, 1 },
			{ "okcancel", MB_OKCANCEL, { IDOK, IDCANCEL, 0 }, 2 },
			{ "yesno", MB_YESNO, { IDYES, IDNO, 0 }, 2 },
			{ "yesnocancel", MB_YESNOCANCEL, { IDYES, IDNO, IDCANCEL }, 3 },
			{ "retrycancel", MB_RETRYCANCEL, { IDRETRY, IDCANCEL, 0 }, 2 },
			{ "abortretryignore", MB_ABORTRETRYIGNORE, { IDABORT, IDRETRY, IDIGNORE }, 3 }
		};
		CStringA header("set\tbutton\tnative\tthemed\tbuttons_found\tparity\r\n");
		DWORD written = 0; output.Write(header, static_cast<DWORD>(header.GetLength()), &written);
		auto invoke = [&](bool themed, UINT type, UINT buttonId, int buttonIndex, bool& found) -> int
		{
			const wchar_t* caption = themed ? L"FBE themed parity probe" : L"FBE native parity probe";
			std::thread driver([&]()
			{
				HWND dialog = NULL;
				for(int retry = 0; retry < 500 && dialog == NULL; ++retry)
				{
					dialog = ::FindWindowW(themed ? L"FBEThemedMessageDialog" : NULL, caption);
					if(dialog == NULL) ::Sleep(10);
				}
				if(dialog == NULL) return;
				HWND button = NULL;
				for(int retry = 0; retry < 500 && button == NULL; ++retry)
				{
					if(themed)
						button = ::GetDlgItem(dialog, buttonId);
					else
					{
						std::vector<HWND> buttons;
						::EnumChildWindows(dialog, [](HWND child, LPARAM context) -> BOOL
						{
							std::vector<HWND>* buttons = reinterpret_cast<std::vector<HWND>*>(context);
							wchar_t className[32] = {};
							::GetClassNameW(child, className, _countof(className));
							if(_wcsicmp(className, L"Button") == 0 && ::IsWindowVisible(child) && ::IsWindowEnabled(child))
								buttons->push_back(child);
							return TRUE;
						}, reinterpret_cast<LPARAM>(&buttons));
						std::sort(buttons.begin(), buttons.end(), [](HWND left, HWND right)
						{
							RECT leftRect = {}, rightRect = {};
							::GetWindowRect(left, &leftRect); ::GetWindowRect(right, &rightRect);
							return leftRect.left < rightRect.left;
						});
						if(buttonIndex < static_cast<int>(buttons.size())) button = buttons[buttonIndex];
					}
					if(button == NULL) ::Sleep(10);
				}
				if(button != NULL) { found = true; ::SendMessageW(button, BM_CLICK, 0, 0); }
			});
			const int answer = themed ? ThemeManager::MessageBox(m_hWnd, L"Compare the selected button.", caption, type) :
				::MessageBoxW(m_hWnd, L"Compare the selected button.", caption, type);
			driver.join();
			return answer;
		};
		for(const ButtonSet& set : sets)
			for(int index = 0; index < set.count; ++index)
			{
				bool nativeFound = false, themedFound = false;
				const int native = invoke(false, set.type, set.ids[index], index, nativeFound);
				const int themed = invoke(true, set.type, set.ids[index], index, themedFound);
				CStringA row; row.Format("%s\t%u\t%d\t%d\t%d\t%d\r\n", set.name, set.ids[index], native, themed,
					nativeFound && themedFound ? 1 : 0, native == themed && native == static_cast<int>(set.ids[index]) ? 1 : 0);
				output.Write(row, static_cast<DWORD>(row.GetLength()), &written); output.Flush();
			}
		output.Close(); PostMessage(WM_CLOSE); return 0;
	}
	if (IsFbeTestScenario(L"themed-message-partial-failure"))
	{
		ThemeManager::SetSelectedTheme(INTERFACE_THEME_DARK);
		g_rejectThemedMessageButton = true;
		g_rejectedThemedMessageButton = false;
		HHOOK hook = ::SetWindowsHookExW(WH_CBT, RejectThemedMessageButtonForTest, NULL, ::GetCurrentThreadId());
		bool nativeFound = false;
		std::thread driver([&]()
		{
			HWND ok = NULL;
			for(int retry = 0; retry < 500 && ok == NULL; ++retry)
			{
				// The failed themed window briefly has the same caption. Wait
				// for the native fallback and for its button to be ready.
				HWND native = ::FindWindowW(L"#32770", L"FBE themed failure probe");
				if(native != NULL)
				{
					ok = ::GetDlgItem(native, IDOK);
					if(ok == NULL)
						::EnumChildWindows(native, [](HWND child, LPARAM context) -> BOOL
						{
							wchar_t className[32] = {};
							::GetClassNameW(child, className, _countof(className));
							if(_wcsicmp(className, L"Button") == 0 && ::IsWindowVisible(child) && ::IsWindowEnabled(child))
							{
								*reinterpret_cast<HWND*>(context) = child;
								return FALSE;
							}
							return TRUE;
						}, reinterpret_cast<LPARAM>(&ok));
				}
				if(ok == NULL) ::Sleep(10);
			}
			if(ok != NULL) { nativeFound = true; ::SendMessageW(ok, BM_CLICK, 0, 0); }
		});
		const int answer = hook != NULL ? ThemeManager::MessageBox(m_hWnd, L"Creation failure must clean up before native fallback.",
			L"FBE themed failure probe", MB_OK | MB_ICONERROR) : 0;
		driver.join();
		if(hook != NULL) ::UnhookWindowsHookEx(hook);
		g_rejectThemedMessageButton = false;
		CStringA row; row.Format("hook\t%d\r\nrejected\t%d\r\nnative\t%d\r\nanswer\t%d\r\nowner_enabled\t%d\r\nno_themed_hwnd\t%d\r\n",
			hook != NULL ? 1 : 0, g_rejectedThemedMessageButton ? 1 : 0, nativeFound ? 1 : 0,
			answer == IDOK ? 1 : 0, ::IsWindowEnabled(m_hWnd) ? 1 : 0,
			::FindWindowW(L"FBEThemedMessageDialog", L"FBE themed failure probe") == NULL ? 1 : 0);
		DWORD written = 0; output.Write(row, static_cast<DWORD>(row.GetLength()), &written);
		output.Close(); PostMessage(WM_CLOSE); return 0;
	}
	if (IsFbeTestScenario(L"export-html"))
	{
		// The plugin itself receives deterministic options through its test-only
		// environment hook; activation and Export still follow the normal FBE
		// local-COM production path.
		WORD exportCommand = 0;
		for (int index = 0; index < m_plugins.ExportPlugins().GetSize(); ++index)
		{
			const PluginDescriptor* descriptor = m_plugins.Manager().FindPlugin(m_plugins.ExportPlugins()[index]);
			if (descriptor != NULL && descriptor->id == L"export-html") { exportCommand = static_cast<WORD>(ID_EXPORT_BASE + index); break; }
		}
		if (exportCommand == 0) { output.Close(); ::PostQuitMessage(1); return 0; }
		BOOL handled = FALSE;
		OnToolsExport(0, exportCommand, m_hWnd, handled);
		output.Close(); PostMessage(WM_CLOSE); return 0;
	}

	char runId[33] = {}, fixtureSha256[65] = {};
	const DWORD runLength = ::GetEnvironmentVariableA("FBE_SOURCE_MEMORY_RUN_ID", runId, _countof(runId));
	const DWORD hashLength = ::GetEnvironmentVariableA("FBE_SOURCE_MEMORY_FIXTURE_SHA256", fixtureSha256, _countof(fixtureSha256));
	const bool identityEnabled = runLength != 0 || hashLength != 0;
	auto validHex = [](const char* value, size_t length) {
		for (size_t i = 0; i < length; ++i)
			if (!(value[i] >= '0' && value[i] <= '9') && !(value[i] >= 'a' && value[i] <= 'f')) return false;
		return true;
	};
	if (identityEnabled && (runLength != 32 || hashLength != 64 || !validHex(runId, 32) || !validHex(fixtureSha256, 64))) {
		output.Close(); ::PostQuitMessage(1); return 0;
	}
	CStringA rows("phase\telapsed_ms\tprivate_bytes\tworking_set_bytes\tcommitted_bytes\treserved_bytes\tsource_bytes\tsource_lines\tundo_selection_history");
	if (identityEnabled) rows += "\trun_id\tfixture_sha256";
	rows += "\r\n";
	auto appendRow = [&](CStringA row) {
		if (identityEnabled) {
			ATLASSERT(row.Right(2) == "\r\n");
			row.Truncate(row.GetLength() - 2);
			row += "\t"; row += runId; row += "\t"; row += fixtureSha256; row += "\r\n";
		}
		rows += row;
	};
	const ULONGLONG start = ::GetTickCount64();
	auto appendSnapshot = [&](const char* phase)
	{
		const FbeSourceDiagnostics::ProcessMemorySnapshot memory = FbeSourceDiagnostics::GetProcessMemorySnapshot();
		const sptr_t sourceBytes = m_source.SendMessage(SCI_GETLENGTH);
		const sptr_t sourceLines = m_source.SendMessage(SCI_GETLINECOUNT);
		CStringA row;
		row.Format("%s\t%I64u\t%I64u\t%I64u\t%I64u\t%I64u\t%Id\t%Id\t%d\r\n", phase,
			::GetTickCount64() - start, static_cast<unsigned __int64>(memory.privateBytes),
			static_cast<unsigned __int64>(memory.workingSetBytes), static_cast<unsigned __int64>(memory.committedBytes),
			static_cast<unsigned __int64>(memory.reservedBytes), sourceBytes, sourceLines,
			AU::_ARGS.disable_undo_selection_history ? 0 : 1);
		appendRow(row);
	};

	appendSnapshot("document-open");
	auto appendShowSourceProfile = [&](const char* scenario)
	{
		for (const FbeSourceDiagnostics::SourceProfileSample& sample : FbeSourceDiagnostics::ProfileSamples())
		{
			const FbeSourceDiagnostics::ProcessMemorySnapshot memory = FbeSourceDiagnostics::GetProcessMemorySnapshot();
			CStringA phase("showsource-");
			phase += scenario;
			phase += ":";
			phase += sample.phase;
			CStringA row;
			row.Format("%s\t%.3f\t%I64u\t%I64u\t%I64u\t%I64u\t%Id\t%Id\t%d\r\n", phase.GetString(),
				sample.elapsedMilliseconds, static_cast<unsigned __int64>(memory.privateBytes),
				static_cast<unsigned __int64>(memory.workingSetBytes), static_cast<unsigned __int64>(memory.committedBytes),
				static_cast<unsigned __int64>(memory.reservedBytes), m_source.SendMessage(SCI_GETLENGTH),
				m_source.SendMessage(SCI_GETLINECOUNT), AU::_ARGS.disable_undo_selection_history ? 0 : 1);
			appendRow(row);
		}
	};
	auto appendTableSnapshot = [&](const char* phase)
	{
		const sptr_t sourceLength = m_source.SendMessage(SCI_GETLENGTH);
		std::vector<char> source(static_cast<size_t>(sourceLength) + 1);
		m_source.SendMessage(SCI_GETTEXT, sourceLength + 1, reinterpret_cast<LPARAM>(source.data()));
		auto countTag = [&](const char* tag) -> long
		{
			long count = 0;
			for (const char* position = source.data(); (position = strstr(position, tag)) != NULL; ++position)
				++count;
			return count;
		};
		CStringA row;
		row.Format("%s:table=%ld;tr=%ld;td=%ld;th=%ld\t%I64u\t0\t0\t0\t0\t%Id\t%Id\t%d\r\n",
			phase, countTag("<table"), countTag("<tr"), countTag("<td"), countTag("<th"),
			::GetTickCount64() - start, sourceLength, m_source.SendMessage(SCI_GETLINECOUNT),
			AU::_ARGS.disable_undo_selection_history ? 0 : 1);
		appendRow(row);
	};
	ShowView(SOURCE);
	appendShowSourceProfile("first");
	appendTableSnapshot("table-source-first");
	for (int repeat = 1; repeat <= 5; ++repeat)
	{
		ShowView(BODY);
		ShowView(SOURCE);
		appendTableSnapshot("table-unchanged-body-source");
		CStringA scenario;
		scenario.Format("unchanged-%d", repeat);
		appendShowSourceProfile(scenario);
	}
	appendSnapshot("source-unchanged-body-source-5");
	m_source.SendMessage(SCI_COLOURISE, 0, -1);
	appendSnapshot("source-styled-wrap-word");
	SourceEditorConfig benchmarkConfig = BuildSourceEditorConfig();
	benchmarkConfig.wrap = false;
	m_source.ApplyConfiguration(benchmarkConfig);
	m_source.SendMessage(SCI_COLOURISE, 0, -1);
	appendSnapshot("source-styled-wrap-none");
	m_source.FoldAll();
	appendSnapshot("fold-all");
	m_source.FoldAll();
	appendSnapshot("expand-all");

	const sptr_t length = m_source.SendMessage(SCI_GETLENGTH);
	const sptr_t stride = max<sptr_t>(1, length / 997);
	const char* const sectionNeedle = "<section";
	sptr_t searchStart = 0;
	for (int iteration = 0; iteration < 1000; ++iteration)
	{
		m_source.SendMessage(SCI_SETTARGETSTART, searchStart);
		m_source.SendMessage(SCI_SETTARGETEND, length);
		const sptr_t found = m_source.SendMessage(SCI_SEARCHINTARGET, strlen(sectionNeedle),
			reinterpret_cast<LPARAM>(sectionNeedle));
		searchStart = found < 0 ? 0 : m_source.SendMessage(SCI_GETTARGETEND);
	}
	appendSnapshot("find-section-1000");
	m_source.SendMessage(SCI_EMPTYUNDOBUFFER);
	searchStart = 0;
	for (int iteration = 0; iteration < 100; ++iteration)
	{
		m_source.SendMessage(SCI_SETTARGETSTART, searchStart);
		m_source.SendMessage(SCI_SETTARGETEND, length);
		const sptr_t found = m_source.SendMessage(SCI_SEARCHINTARGET, strlen(sectionNeedle),
			reinterpret_cast<LPARAM>(sectionNeedle));
		if (found < 0) { searchStart = 0; continue; }
		m_source.SendMessage(SCI_REPLACETARGET, strlen(sectionNeedle), reinterpret_cast<LPARAM>(sectionNeedle));
		searchStart = m_source.SendMessage(SCI_GETTARGETEND);
	}
	m_source.SendMessage(SCI_EMPTYUNDOBUFFER);
	m_source.SendMessage(SCI_SETSAVEPOINT);
	appendSnapshot("replace-section-same-text-100");
	const sptr_t lineCount = m_source.SendMessage(SCI_GETLINECOUNT);
	for (int iteration = 0; iteration < 1000; ++iteration)
	{
		const sptr_t line = (static_cast<sptr_t>(iteration) * 37) % lineCount;
		m_source.SendMessage(SCI_SETCURRENTPOS, m_source.SendMessage(SCI_POSITIONFROMLINE, line));
	}
	appendSnapshot("navigate-source-lines-1000");
	m_source.SendMessage(SCI_EMPTYUNDOBUFFER);
	// Independent evidence for the 10,000-edit benchmark. The number of
	// Scintilla actions is distinct from the number of coalesced Undo calls.
	wchar_t verifyUndoSetting[2] = {};
	const bool verifyUndo = identityEnabled && ::GetEnvironmentVariableW(L"FBE_SOURCE_MEMORY_VERIFY_UNDO", verifyUndoSetting,
		_countof(verifyUndoSetting)) == 1 && verifyUndoSetting[0] == L'1';
	CStringA undoRows;
	if (verifyUndo) undoRows = "phase\tlength\tlines\tactions\tcurrent\tcan_undo\tcan_redo\tcalls\tsha256\tprefix_sha256\tappend_spaces\trun_id\tfixture_sha256\r\n";
	auto undoCheckpoint = [&](const char* phase, int calls) {
		if (!verifyUndo) return;
		const sptr_t bytes = m_source.SendMessage(SCI_GETLENGTH);
		const auto data = reinterpret_cast<const char*>(m_source.SendMessage(SCI_GETCHARACTERPOINTER));
		const bool validBuffer = data && bytes > 0 && bytes <= INT_MAX;
		const bool validPrefix = validBuffer && length > 0 && length <= bytes;
		const CStringA digest(validBuffer ? FCCrypt::Get_SHA256(data, static_cast<int>(bytes)) : CString());
		const CStringA prefix(validPrefix ? FCCrypt::Get_SHA256(data, static_cast<int>(length)) : CString());
		const bool appendSpaces = validPrefix && bytes - length == 10000 && std::all_of(data + length, data + bytes, [](char value) { return value == ' '; });
		CStringA row;
		row.Format("%s\t%Id\t%Id\t%Id\t%Id\t%Id\t%Id\t%d\t%s\t%s\t%d\t%s\t%s\r\n", phase, bytes,
			m_source.SendMessage(SCI_GETLINECOUNT), m_source.SendMessage(SCI_GETUNDOACTIONS),
			m_source.SendMessage(SCI_GETUNDOCURRENT), m_source.SendMessage(SCI_CANUNDO),
			m_source.SendMessage(SCI_CANREDO), calls, digest.GetString(), prefix.GetString(), appendSpaces ? 1 : 0, runId, fixtureSha256);
		undoRows += row;
	};
	undoCheckpoint("before", 0);
	for (int iteration = 0; iteration < 10000; ++iteration)
	{
		const sptr_t position = length + iteration;
		m_source.SendMessage(SCI_SETSEL, position, position);
		m_source.SendMessage(SCI_INSERTTEXT, position, reinterpret_cast<LPARAM>(" "));
	}
	appendSnapshot("undo-selection-history-10000-edits");
	undoCheckpoint("edited", 10000);
	auto runUndoStep = [&](UINT canMessage, UINT command) {
		int calls = 0;
		while (calls < 10000 && m_source.SendMessage(canMessage)) {
			m_source.SendMessage(command);
			++calls;
		}
		return calls;
	};
	const int undoCalls = runUndoStep(SCI_CANUNDO, SCI_UNDO);
	appendSnapshot("undo-all-10000-edits");
	undoCheckpoint("undone", undoCalls);
	const int redoCalls = runUndoStep(SCI_CANREDO, SCI_REDO);
	appendSnapshot("redo-all-10000-edits");
	undoCheckpoint("redone", redoCalls);
	const int cleanupCalls = runUndoStep(SCI_CANUNDO, SCI_UNDO);
	undoCheckpoint("cleanup", cleanupCalls);
	if (verifyUndo) {
		CAtlFile undoEvidence;
		const CString undoPath = CString(AU::_ARGS.source_memory_benchmark_path) + L".undo.tsv";
		DWORD undoWritten = 0;
		if (FAILED(undoEvidence.Create(undoPath, GENERIC_WRITE, FILE_SHARE_READ, CREATE_NEW)) ||
			FAILED(undoEvidence.Write(undoRows, static_cast<DWORD>(undoRows.GetLength()), &undoWritten)) ||
			undoWritten != static_cast<DWORD>(undoRows.GetLength())) {
			output.Close(); ::PostQuitMessage(1); return 0;
		}
		undoEvidence.Close();
	}
	m_source.SendMessage(SCI_EMPTYUNDOBUFFER);
	m_source.SendMessage(SCI_SETSAVEPOINT);

	auto runMatchedTags = [&](int first, int last)
	{
		for (int iteration = first; iteration < last; ++iteration)
		{
			const sptr_t position = (static_cast<sptr_t>(iteration) * stride) % length;
		// Stress the same caret/update lifecycle as keyboard navigation without
		// forcing every position through viewport scroll policy and layout cache.
		m_source.SendMessage(SCI_SETCURRENTPOS, position);
		m_source.UpdateTagHighlight({ true, _Settings.XmlSrcTagHighlightMode() ? XmlTagHighlightMode::FullTag : XmlTagHighlightMode::NameOnly, _Settings.XmlSrcTagHighlightAttributes(), _Settings.XmlSrcTagHighlightErrors() });
		}
	};
	runMatchedTags(0, 10000);
	appendSnapshot("matched-tags-10000-positions");
	runMatchedTags(10000, 50000);
	appendSnapshot("matched-tags-50000-positions");
	runMatchedTags(50000, 100000);
	appendSnapshot("matched-tags-100000-positions");
	if (AU::_ARGS.run_source_view_cycles)
	{
		for (int cycle = 1; cycle <= 100; ++cycle)
		{
			ShowView(BODY);
			ShowView(SOURCE);
			m_source.SendMessage(SCI_COLOURISE, 0, -1);
			if (cycle == 1 || cycle == 10 || cycle == 50 || cycle == 100)
			{
				CStringA phase;
				phase.Format("body-source-cycle-%d", cycle);
				const FbeSourceDiagnostics::ProcessMemorySnapshot memory = FbeSourceDiagnostics::GetProcessMemorySnapshot();
				const sptr_t sourceBytes = m_source.SendMessage(SCI_GETLENGTH);
				const sptr_t sourceLines = m_source.SendMessage(SCI_GETLINECOUNT);
				CStringA row;
				row.Format("%s\t%I64u\t%I64u\t%I64u\t%I64u\t%I64u\t%Id\t%Id\t%d\r\n", phase.GetString(),
					::GetTickCount64() - start, static_cast<unsigned __int64>(memory.privateBytes),
					static_cast<unsigned __int64>(memory.workingSetBytes), static_cast<unsigned __int64>(memory.committedBytes),
					static_cast<unsigned __int64>(memory.reservedBytes), sourceBytes, sourceLines,
					AU::_ARGS.disable_undo_selection_history ? 0 : 1);
				appendRow(row);
				appendTableSnapshot("table-body-source");
			}
		}
	}
	if (AU::_ARGS.save_benchmark_document)
	{
		ShowView(BODY);
		if (!m_doc->Save())
		{
			// A failed serialization transaction must leave a deterministic
			// diagnostic trail for the production safety test.  A second Save
			// verifies that the document has been fail-closed in memory.
			const bool secondSaveRejected = !m_doc->Save();
			CStringA row;
			row.Format("table-save-rejected:second-save-rejected=%d\t%I64u\t0\t0\t0\t0\t0\t0\t%d\r\n",
				secondSaveRejected ? 1 : 0, ::GetTickCount64() - start,
				AU::_ARGS.disable_undo_selection_history ? 0 : 1);
			appendRow(row);
			DWORD written = 0;
			output.Write(rows, static_cast<DWORD>(rows.GetLength()), &written);
			output.Close();
			// This is an internal benchmark failure, not an interactive close:
			// do not enter the dirty-document prompt after Save was rejected.
			::PostQuitMessage(1);
			return 0;
		}
		ShowView(SOURCE);
		appendTableSnapshot("table-after-save");
	}

	DWORD written = 0;
	const HRESULT result = output.Write(rows, static_cast<DWORD>(rows.GetLength()), &written);
	output.Close();
	// -b is an unattended contract.  WM_CLOSE routes through DiscardChanges(),
	// which may legitimately ask an interactive user about a dirty FBD document
	// after reopening it.  There is no user in batch mode, and the report was
	// already written, so end the message loop directly.
	::PostQuitMessage(SUCCEEDED(result) && written == static_cast<DWORD>(rows.GetLength()) ? 0 : 1);
	return 0;
}
