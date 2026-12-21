__declspec(noinline) LRESULT CMainFrame::RunLargeTextWorkload(CAtlFile& output)
{
	CStringA report("operation\tms\tprivate_bytes\tpeak_private_bytes\tworking_set\tpeak_working_set\r\n");
	auto write = [&] {
		DWORD written = 0;
		output.Seek(0, FILE_BEGIN);
		output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
		output.Flush();
	};
	LARGE_INTEGER frequency = {};
	::QueryPerformanceFrequency(&frequency);
	auto clock = [&] {
		LARGE_INTEGER ticks = {};
		::QueryPerformanceCounter(&ticks);
		return 1000.0 * static_cast<double>(ticks.QuadPart) / static_cast<double>(frequency.QuadPart);
	};
	const char* operation = "setup";
	wchar_t phaseTraceSetting[2] = {};
	const bool tracePhases = ::GetEnvironmentVariableW(L"FBE_PHASE_D_TRACE_PHASES", phaseTraceSetting,
		_countof(phaseTraceSetting)) == 1 && phaseTraceSetting[0] == L'1';
	auto record = [&](const char* name, double elapsed) {
		PROCESS_MEMORY_COUNTERS_EX memory = {};
		memory.cb = sizeof(memory);
		if (!::GetProcessMemoryInfo(::GetCurrentProcess(),
			reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory)))
			CheckError(HRESULT_FROM_WIN32(::GetLastError()));
		report.AppendFormat("%s\t%.3f\t%I64u\t%I64u\t%I64u\t%I64u\r\n", name, elapsed,
			static_cast<unsigned __int64>(memory.PrivateUsage), static_cast<unsigned __int64>(memory.PeakPagefileUsage),
			static_cast<unsigned __int64>(memory.WorkingSetSize), static_cast<unsigned __int64>(memory.PeakWorkingSetSize));
		write();
	};
	auto measure = [&](const char* name, auto action) {
		operation = name;
		if (tracePhases) {
			// Flush the phase name before it can block. The operation timer
			// excludes this diagnostic write.
			report.AppendFormat("BEGIN\t%s\t\t\t\t\r\n", name);
			write();
		}
		const double started = clock();
		action();
		record(name, clock() - started);
	};
	auto repaint = [&] {
		::RedrawWindow(m_view, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
	};
	auto dispatchPendingMessages = [] {
		MSG message = {};
		while (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
		{
			::TranslateMessage(&message);
			::DispatchMessageW(&message);
		}
	};
	auto settleEdits = [&] {
		dispatchPendingMessages();
		OnIdle();
	};
	bool passed = false;
	bool allStagesCompleted = true;
	try
	{
		wchar_t input[MAX_PATH] = {};
		wchar_t directory[MAX_PATH] = {};
		const DWORD inputLength = ::GetEnvironmentVariableW(L"FBE_PHASE_D_INPUT", input, _countof(input));
		const DWORD directoryLength = ::GetEnvironmentVariableW(L"FBE_PHASE_D_OUTPUT", directory, _countof(directory));
		if (!inputLength || inputLength >= _countof(input) || !directoryLength || directoryLength >= _countof(directory))
			CheckError(E_INVALIDARG);
		const CString root(directory);
		const double integratedStarted = clock();
		auto saveAndClose = [&] {
			int line = 0, column = 0;
			measure("validate", [&] { if (!m_doc->Validate(line, column)) CheckError(E_FAIL); });
			measure("save", [&] {
				if (!m_doc->Save(root + L"\\roundtrip.fb2")) {
					const HRESULT error = m_doc->GetLastSaveError();
					CheckError(FAILED(error) ? error : E_FAIL);
				}
			});
			if (allStagesCompleted) {
				record("integrated_begin_qpc", integratedStarted);
				record("close_requested_qpc", clock());
				passed = PostMessage(WM_CLOSE) != FALSE;
			}
		};
		measure("open_document", [&] { if (LoadFile(input) != OK) CheckError(E_FAIL); });
		measure("ready_repaint", repaint);
		wchar_t snapshotOnly[2] = {};
		if (::GetEnvironmentVariableW(L"FBE_PHASE_D_SEARCH_SNAPSHOT_ONLY", snapshotOnly,
			_countof(snapshotOnly)) == 1 && snapshotOnly[0] == L'1')
		{
			SearchDocumentAdapter adapter;
			AU::Search::SearchTextSnapshot snapshot;
			measure("initial_search_snapshot", [&] { snapshot = adapter.BuildSnapshot(m_doc->m_body.Document(), 1); });
			if (snapshot.Segments.empty() || snapshot.Text.empty()) CheckError(E_FAIL);
			output.Close();
			::PostQuitMessage(0);
			return 0;
		}
		wchar_t roundtripOnly[4] = {};
		if (::GetEnvironmentVariableW(L"FBE_PHASE_D_ROUNDTRIP_ONLY", roundtripOnly, _countof(roundtripOnly)) == 1 &&
			roundtripOnly[0] == L'1') {
			struct SaveDialogTimer {
				UINT_PTR id;
				~SaveDialogTimer() { if (id) ::KillTimer(nullptr, id); }
			} dismiss{::SetTimer(nullptr, 0, 50, [](HWND, UINT, UINT_PTR, DWORD) {
				::EnumThreadWindows(::GetCurrentThreadId(), [](HWND window, LPARAM) -> BOOL {
					wchar_t name[64] = {};
					::GetClassNameW(window, name, _countof(name));
					if (wcscmp(name, L"#32770") == 0 || wcscmp(name, L"FBEThemedMessageDialog") == 0) {
						if (::GetDlgItem(window, IDNO)) ::PostMessageW(window, WM_COMMAND, IDNO, 0);
						else if (::GetDlgItem(window, IDOK)) ::PostMessageW(window, WM_COMMAND, IDOK, 0);
					}
					return TRUE;
				}, 0);
			})};
			if (!dismiss.id) CheckError(E_FAIL);
			wchar_t verifyRollback[4] = {};
			if (::GetEnvironmentVariableW(L"FBE_PHASE_D_NORMALIZATION_ROLLBACK", verifyRollback,
				_countof(verifyRollback)) == 1 && verifyRollback[0] == L'1') {
				measure("normalize_rollback", [&] {
					CheckError(m_doc->m_body.SetGeneratedDocumentId(CComBSTR(L"phase-d-first")));
					CheckError(m_doc->m_body.SetGeneratedDocumentId(CComBSTR(L"phase-d-second")));
					SendMessage(WM_COMMAND, ID_EDIT_UNDO, 0);
					const auto document = m_doc->m_body.Document();
					IServiceProviderPtr provider(document);
					CComPtr<IOleUndoManager> manager;
					CheckError(provider->QueryService(SID_SOleUndoManager, IID_IOleUndoManager,
						reinterpret_cast<void**>(&manager)));
					auto history = [&](bool redo) {
						CComPtr<IEnumOleUndoUnits> list;
						CheckError(redo ? manager->EnumRedoable(&list) : manager->EnumUndoable(&list));
						std::vector<CComPtr<IOleUndoUnit>> units;
						for (;;) {
							CComPtr<IOleUndoUnit> unit;
							const HRESULT result = list->Next(1, &unit, nullptr);
							if (result == S_FALSE) break;
							CheckError(result);
							units.push_back(unit);
						}
						return units;
					};
					const auto undoBefore = history(false), redoBefore = history(true);
					if (undoBefore.empty() || redoBefore.empty()) CheckError(E_UNEXPECTED);
					const auto documentBefore = FbeUndo::DocumentState(document);
					const bool dirtyBefore = m_doc->DocChanged(), recoveryDirtyBefore = m_doc->DocRelChanged();
					auto verifyFailure = [&](LPCWSTR fault, LPCWSTR name,
						LPCWSTR variable = L"FBE_NEXT_UNDO_FAILURE", HRESULT expectedError = E_FAIL) {
						const CString destination = root + L"\\" + name;
						if (!::SetEnvironmentVariableW(variable, fault))
							CheckError(HRESULT_FROM_WIN32(::GetLastError()));
						const bool saved = m_doc->Save(destination);
						wchar_t remainingFault[32] = {};
						const bool injected = ::GetEnvironmentVariableW(variable, remainingFault,
							_countof(remainingFault)) == 0;
						::SetEnvironmentVariableW(variable, nullptr);
						const HRESULT saveError = m_doc->GetLastSaveError();
						const bool hasOutput = ::GetFileAttributesW(destination) != INVALID_FILE_ATTRIBUTES;
						const bool sameDocument = FbeUndo::DocumentState(document) == documentBefore;
						const bool sameDirty = m_doc->DocChanged() == dirtyBefore &&
							m_doc->DocRelChanged() == recoveryDirtyBefore;
						const bool sameUndo = history(false) == undoBefore, sameRedo = history(true) == redoBefore;
						DWORD parentState = 0;
						const bool hasOpenParent = manager->GetOpenParentState(&parentState) != S_FALSE;
						if (saved || !injected || saveError != expectedError || hasOutput || !sameDocument ||
							!sameDirty || !sameUndo || !sameRedo || hasOpenParent) {
							report.AppendFormat("ERROR\tnormalize_rollback_checks\tfault=%ls saved=%d injected=%d hr=0x%08lX file=%d dom=%d dirty=%d undo=%d redo=%d open_parent=%d\r\n",
								fault, saved, injected, static_cast<unsigned long>(saveError), hasOutput, sameDocument, sameDirty, sameUndo, sameRedo, hasOpenParent);
							CheckError(E_UNEXPECTED);
						}
					};
					verifyFailure(L"table-snapshot-atl-oom", L"failed-table-snapshot.fb2",
						L"FBE_NEXT_FAULT_INJECT", E_OUTOFMEMORY);
					verifyFailure(L"normalize-checkpoint", L"failed-checkpoint.fb2");
					verifyFailure(L"normalize-live", L"failed-save.fb2");
				});
			}
			measure("save", [&] {
				if (!m_doc->Save(root + L"\\roundtrip.fb2")) {
					const HRESULT error = m_doc->GetLastSaveError();
					CheckError(FAILED(error) ? error : E_FAIL);
				}
			});
			record("integrated_begin_qpc", integratedStarted);
			record("close_requested_qpc", clock());
			if (!PostMessage(WM_CLOSE)) CheckError(E_FAIL);
			write();
			output.Close();
			return 0;
		}
		auto& view = m_doc->m_body;
		MSHTML::IHTMLDocument2Ptr html(view.Document());
		MSHTML::IHTMLDocument3Ptr document(html);
		MSHTML::IHTMLBodyElementPtr body(html->body);
		MSHTML::IHTMLElementPtr target(document->getElementById(L"perf-last"));
		if (!target) CheckError(E_FAIL);
		auto select = [&](long count) {
			MSHTML::IHTMLTxtRangePtr range(body->createTextRange());
			range->moveToElementText(target);
			range->collapse(VARIANT_TRUE);
			range->move(L"character", 5);
			if (count) range->moveEnd(L"character", count);
			view.SetFocus();
			range->select();
		};
		auto sendTypeCharacter = [&] {
			HWND focus = ::GetFocus();
			if (!focus || (focus != view.m_hWnd && !::IsChild(view.m_hWnd, focus))) CheckError(E_FAIL);
			::SendMessageW(focus, WM_CHAR, L'Z', 1);
		};
		auto runRecovery = [&] {
			wchar_t recoveryMode[16] = {};
			const bool compareRecovery = ::GetEnvironmentVariableW(L"FBE_PHASE_D_RECOVERY_MODE",
				recoveryMode, _countof(recoveryMode)) != 0;
			const bool backgroundRecovery = wcscmp(recoveryMode, L"background") == 0;
			if (compareRecovery) m_recovery.DeleteIfWritten();
			double recoveryEntry = 0;
			double recoveryPollMax = 0;
			std::atomic_bool stop(false), ready(false), heartbeatDone(false);
			double maximumHeartbeat = 0;
			unsigned int heartbeatTimeouts = 0;
			std::thread heartbeat([&] {
				while (!stop.load())
				{
					const double started = clock();
					ready.store(true);
					DWORD_PTR result = 0;
					if (!::SendMessageTimeoutW(m_hWnd, WM_NULL, 0, 0, SMTO_BLOCK, 10000, &result))
						++heartbeatTimeouts;
					maximumHeartbeat = (std::max)(maximumHeartbeat, clock() - started);
					if (!stop.load()) ::Sleep(5);
				}
				heartbeatDone.store(true);
			});
			while (!ready.load()) ::Sleep(0);
			std::exception_ptr recoveryError;
			try
			{
				measure("recovery", [&] {
					if (!compareRecovery) {
						if (!m_doc->SaveRecoveryCopy(root + L"\\recovery.fb2")) CheckError(E_FAIL);
						return;
					}
					MarkRecoveryDirty();
					m_recovery_last_edit_tick = 0;
					const auto writesBefore = g_recoveryDiagnostics.written;
					const auto started = clock();
					const bool accepted = backgroundRecovery ? TryAutoRecovery() : SaveRecoveryNow(true);
					recoveryEntry = clock() - started;
					if (!accepted) CheckError(E_FAIL);
					MSG message = {};
					const auto finishBy = ::GetTickCount64() + 60000;
					while (backgroundRecovery && g_recoveryDiagnostics.written == writesBefore &&
						::GetTickCount64() < finishBy) {
						::PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE);
						::Sleep(10);
						const double pollStart = clock();
						if (!TryAutoRecovery()) CheckError(E_FAIL);
						recoveryPollMax = (std::max)(recoveryPollMax, clock() - pollStart);
					}
					if (g_recoveryDiagnostics.written != writesBefore + 1) CheckError(E_FAIL);
				});
			}
			catch (...) { recoveryError = std::current_exception(); }
			stop.store(true);
			MSG message = {};
			while (!heartbeatDone.load()) {
				::PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE);
				::Sleep(0);
			}
			heartbeat.join();
			record("recovery_ui_max", maximumHeartbeat);
			record("recovery_ui_timeouts", heartbeatTimeouts);
			if (recoveryError) std::rethrow_exception(recoveryError);
			if (compareRecovery) {
				record("recovery_ui_entry", recoveryEntry);
				record("recovery_ui_poll_max", recoveryPollMax);
				if (!::CopyFileW(m_recovery.SnapshotPath(), root + L"\\recovery.fb2", FALSE))
					CheckError(HRESULT_FROM_WIN32(::GetLastError()));
			}
		};
		wchar_t recoveryOnly[2] = {};
		if (::GetEnvironmentVariableW(L"FBE_PHASE_D_RECOVERY_ONLY", recoveryOnly, _countof(recoveryOnly)) == 1 &&
			recoveryOnly[0] == L'1') {
			settleEdits();
			select(0);
			const CString original(static_cast<LPCWSTR>(target->innerText));
			measure("type", sendTypeCharacter);
			const CString edited(static_cast<LPCWSTR>(target->innerText));
			if (edited.Find(L'Z') < 0 || edited.GetLength() != original.GetLength() + 1) CheckError(E_FAIL);
			settleEdits();
			runRecovery();
			output.Close();
			::PostQuitMessage(0);
			return 0;
		}
		wchar_t pasteOnlySetting[2] = {};
		const bool pasteOnly = ::GetEnvironmentVariableW(L"FBE_PHASE_D_PASTE_ONLY", pasteOnlySetting,
			_countof(pasteOnlySetting)) == 1 && pasteOnlySetting[0] == L'1';
		auto pasteIntoBody = [&] {
			BOOL handled = FALSE;
			const CString token(L"PHASE-D-PASTE");
			CString line(token);
			line += CString(L'\u0416', 240);
			const int lines = 2048;
			CString largeText;
			largeText.Preallocate((line.GetLength() + 2) * lines);
			for (int index = 0; index < lines; ++index) {
				if (index) largeText += L"\r\n";
				largeText += line;
			}
			auto testPaste = [&](const char* phase, const CString& text, int expectedLines) {
				target = document->getElementById(L"perf-last");
				if (!target) CheckError(E_FAIL);
				MSHTML::IHTMLElementPtr section(target->parentElement);
				const _bstr_t before(section->innerHTML);
				select(0);
				measure(phase, [&] { if (!view.PasteCapturedTextRuntimeTest(text)) CheckError(E_FAIL); });
				_bstr_t after;
				if (pasteOnly) after = section->innerHTML;
				const CString pasted(static_cast<LPCWSTR>(_bstr_t(section->innerText)));
				int found = 0;
				for (int offset = pasted.Find(token); offset >= 0; offset = pasted.Find(token, offset + token.GetLength())) ++found;
				if (found != expectedLines) CheckError(E_FAIL);
				CheckError(static_cast<HRESULT>(view.OnUndo(0, 0, nullptr, handled)));
				if (before != _bstr_t(section->innerHTML)) CheckError(E_FAIL);
				if (pasteOnly) {
					CheckError(static_cast<HRESULT>(view.OnRedo(0, 0, nullptr, handled)));
					if (after != _bstr_t(section->innerHTML)) CheckError(E_FAIL);
					CheckError(static_cast<HRESULT>(view.OnUndo(0, 0, nullptr, handled)));
					if (before != _bstr_t(section->innerHTML)) CheckError(E_FAIL);
				}
			};
			testPaste("paste", token, 1);
			testPaste("paste_large", largeText, lines);
			settleEdits();
		};
		if (pasteOnly) {
			settleEdits();
			pasteIntoBody();
			output.Close();
			::PostQuitMessage(0);
			return 0;
		}
		auto switchViews = [&] {
			const CString expectedText = CString(L"Source edit ") + static_cast<LPCWSTR>(_bstr_t(target->innerText));
			select(0);
			measure("body_source", [&] { ShowView(SOURCE); if (!IsSourceActive()) CheckError(E_FAIL); });
			wchar_t blockComparison[2] = {};
			if (::GetEnvironmentVariableW(L"FBE_PHASE_D_SOURCE_BLOCKS", blockComparison, _countof(blockComparison)) == 1)
			{
				operation = "verify_source_utf8";
				const LRESULT bytes = m_source.SendMessage(SCI_GETLENGTH);
				if (bytes <= 0 || bytes > INT_MAX) CheckError(E_FAIL);
				const auto sourceBytes = reinterpret_cast<const char*>(m_source.SendMessage(SCI_GETCHARACTERPOINTER));
				const CStringA digest(FCCrypt::Get_SHA256(sourceBytes, static_cast<int>(bytes)));
				if (digest.GetLength() != 64) CheckError(E_FAIL);
				CAtlFile hash;
				CheckError(hash.Create(root + L"\\source-utf8.sha256", GENERIC_WRITE, FILE_SHARE_READ, CREATE_ALWAYS));
				CheckError(hash.Write(digest.GetString(), static_cast<DWORD>(digest.GetLength())));
			}
			measure("source_body_unchanged", [&] { ShowView(BODY); if (IsSourceActive()) CheckError(E_FAIL); });
			measure("body_source_repeated", [&] { ShowView(SOURCE); if (!IsSourceActive()) CheckError(E_FAIL); });
			operation = "prepare_source_edit";
			const sptr_t sourceLength = m_source.SendMessage(SCI_GETLENGTH);
			Sci_TextToFindFull paragraphId{{0, sourceLength}, "id=\"perf-last\"", {}};
			if (m_source.SendMessage(SCI_FINDTEXTFULL, SCFIND_MATCHCASE, reinterpret_cast<LPARAM>(&paragraphId)) < 0)
				CheckError(E_FAIL);
			Sci_TextToFindFull endOfTag{{paragraphId.chrgText.cpMax, sourceLength}, ">", {}};
			if (m_source.SendMessage(SCI_FINDTEXTFULL, SCFIND_MATCHCASE, reinterpret_cast<LPARAM>(&endOfTag)) < 0)
				CheckError(E_FAIL);
			m_source.SendMessage(SCI_SETSEL, endOfTag.chrgText.cpMax, endOfTag.chrgText.cpMax);
			m_source.SendMessage(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>("Source edit "));
			wchar_t layoutProbeSetting[2] = {};
			const bool checkRefusal = ::GetEnvironmentVariableW(L"FBE_PHASE_D_SOURCE_EVICT_LAYOUT",
				layoutProbeSetting, _countof(layoutProbeSetting)) == 1;
			auto sourceDigest = [&] {
				const LRESULT bytes = m_source.SendMessage(SCI_GETLENGTH);
				if (bytes <= 0 || bytes > INT_MAX) CheckError(E_FAIL);
				const auto data = reinterpret_cast<const char*>(m_source.SendMessage(SCI_GETCHARACTERPOINTER));
				return CStringA(FCCrypt::Get_SHA256(data, static_cast<int>(bytes)));
			};
			const CStringA editedDigest = checkRefusal ? sourceDigest() : CStringA();
			const LRESULT editedCaret = checkRefusal ? m_source.SendMessage(SCI_GETCURRENTPOS) : 0;
			const LRESULT editedAnchor = checkRefusal ? m_source.SendMessage(SCI_GETANCHOR) : 0;
			target.Release(); body.Release(); document.Release(); html.Release();
			measure("source_body_edited", [&] {
				ShowView(BODY);
				if (IsSourceActive()) {
					if (checkRefusal) {
						const bool preserved = editedDigest.GetLength() == 64 && sourceDigest() == editedDigest &&
							m_source.SendMessage(SCI_GETCURRENTPOS) == editedCaret &&
							m_source.SendMessage(SCI_GETANCHOR) == editedAnchor && m_source.SendMessage(SCI_CANUNDO);
						record("source_failure_preserved_edit", preserved ? 1 : 0);
					}
					CheckError(E_FAIL);
				}
			});
			MSHTML::IHTMLDocument3Ptr updated(m_doc->m_body.Document());
			MSHTML::IHTMLElementPtr paragraph(updated->getElementById(L"perf-last"));
			if (!paragraph || expectedText != static_cast<LPCWSTR>(_bstr_t(paragraph->innerText))) CheckError(E_FAIL);
			record("source_edit_text_verified", 1);
		};
		wchar_t transitionsOnly[4] = {};
		if (::GetEnvironmentVariableW(L"FBE_PHASE_D_SOURCE_TRANSITIONS_ONLY", transitionsOnly,
			_countof(transitionsOnly)) == 1 && transitionsOnly[0] == L'1') {
			switchViews();
			output.Close();
			::PostQuitMessage(0);
			return 0;
		}
		wchar_t acceptanceRoundtrip[2] = {};
		if (::GetEnvironmentVariableW(L"FBE_PHASE_D_ACCEPTANCE_ROUNDTRIP",
			acceptanceRoundtrip, _countof(acceptanceRoundtrip)) == 1 && acceptanceRoundtrip[0] == L'1') {
			switchViews();
			operation = "prepare_body_undo_redo";
			html = view.Document();
			document = html;
			body = html->body;
			target = document->getElementById(L"perf-last");
			if (!target) CheckError(E_FAIL);
			select(0);
			const CString before(static_cast<LPCWSTR>(_bstr_t(target->innerText)));
			measure("type_after_source", sendTypeCharacter);
			CString expected(before);
			expected.Insert(5, L'Z');
			if (expected != static_cast<LPCWSTR>(_bstr_t(target->innerText))) CheckError(E_FAIL);
			BOOL handled = FALSE;
			measure("undo_after_source", [&] { CheckError(static_cast<HRESULT>(view.OnUndo(0, 0, nullptr, handled))); });
			if (before != static_cast<LPCWSTR>(_bstr_t(target->innerText))) CheckError(E_FAIL);
			measure("redo_after_source", [&] { CheckError(static_cast<HRESULT>(view.OnRedo(0, 0, nullptr, handled))); });
			if (expected != static_cast<LPCWSTR>(_bstr_t(target->innerText))) CheckError(E_FAIL);
			saveAndClose();
			write();
			output.Close();
			if (!passed) ::PostQuitMessage(1);
			return 0;
		}
		measure("caret", [&] { select(0); });
		measure("selection", [&] { select(7); });
		select(0);
		CString error;
		auto configure = [&](const wchar_t* pattern, bool regexp = false) {
			if (!view.ConfigureReplaceAllRuntimeTest(pattern, L"Footnote", regexp))
				CheckError(E_FAIL);
		};
		auto findAll = [&] {
			if (!view.DoFindAll(false, &error) || !view.FindResultCount()) CheckError(E_FAIL);
		};
		configure(L"Last Unicode");
		measure("find_first", [&] { if (!view.DoSearch(false)) CheckError(E_FAIL); });
		const auto snapshotsBeforeType = view.SearchSnapshotBuildCountForTest();
		select(0);
		const CString original(static_cast<LPCWSTR>(target->innerText));
		measure("type", sendTypeCharacter);
		const CString edited(static_cast<LPCWSTR>(target->innerText));
		if (edited.Find(L'Z') < 0 || edited.GetLength() != original.GetLength() + 1) CheckError(E_FAIL);
		if (tracePhases && StartupTrace::Enabled())
		{
			const IdleProfile idleBefore = g_idleProfile;
			double queueMs = 0, idleMs = 0;
			measure("type_ready", [&] {
				const double beforeQueue = clock();
				dispatchPendingMessages();
				const double beforeIdle = clock();
				OnIdle();
				queueMs = beforeIdle - beforeQueue;
				idleMs = clock() - beforeIdle;
			});
			const IdleProfile idleAfter = g_idleProfile;
			record("type_dispatch_messages", queueMs);
			record("type_idle", idleMs);
			record("type_idle_command", static_cast<double>(idleAfter.commandMilliseconds - idleBefore.commandMilliseconds));
			record("type_idle_tree", static_cast<double>(idleAfter.treeMilliseconds - idleBefore.treeMilliseconds));
			record("type_idle_spell", static_cast<double>(idleAfter.spellMilliseconds - idleBefore.spellMilliseconds));
		} else {
			measure("type_ready", settleEdits);
		}
		configure(L"Z");
		measure("find_after_edit", findAll);
		record("find_after_edit_snapshot_builds", static_cast<double>(view.SearchSnapshotBuildCountForTest() - snapshotsBeforeType));
		BOOL handled = FALSE;
		measure("undo", [&] { CheckError(static_cast<HRESULT>(view.OnUndo(0, 0, nullptr, handled))); });
		if (original != static_cast<LPCWSTR>(target->innerText)) CheckError(E_FAIL);
		measure("redo", [&] { CheckError(static_cast<HRESULT>(view.OnRedo(0, 0, nullptr, handled))); });
		if (edited != static_cast<LPCWSTR>(target->innerText)) CheckError(E_FAIL);
		configure(L"Repeated search phrase");
		measure("find_all", findAll);
		measure("goto_last_result", [&] {
			if (!view.SelectFindResult(view.FindResultCount() - 1)) CheckError(E_FAIL);
		});
		configure(L"search\\s+(phrase)", true);
		measure("find_regex", findAll);
		measure("repeat_regex", findAll);
		settleEdits();
		configure(L"Примечание");
		const UINT_PTR confirm = ::SetTimer(nullptr, 0, 30, [](HWND, UINT, UINT_PTR, DWORD) {
			::EnumThreadWindows(::GetCurrentThreadId(), [](HWND window, LPARAM) -> BOOL {
				wchar_t name[64] = {};
				::GetClassNameW(window, name, _countof(name));
				if ((wcscmp(name, L"#32770") == 0 || wcscmp(name, L"FBEThemedMessageDialog") == 0) &&
					::GetDlgItem(window, IDYES))
					::PostMessageW(window, WM_COMMAND, IDYES, 0);
				return TRUE;
			}, 0);
		});
		if (!confirm) CheckError(E_FAIL);
		int replaced = 0;
		try { measure("replace_all", [&] { replaced = view.ReplaceAllSearchCore(&error); }); }
		catch (...) { ::KillTimer(nullptr, confirm); throw; }
		::KillTimer(nullptr, confirm);
		if (replaced <= 0)
		{
			const CStringA utf8(CW2A(error, CP_UTF8));
			report.AppendFormat("ERROR\treplace_all\tcount=%d %s\r\n", replaced, static_cast<LPCSTR>(utf8));
			allStagesCompleted = false;
			write();
		}
		settleEdits();
		pasteIntoBody();
		measure("tree", [&] { m_document_tree.GetDocumentStructure(html); });
		{
			target = document->getElementById(L"perf-last");
			if (!target) CheckError(E_FAIL);
			MSHTML::IHTMLElementPtr section(target->parentElement);
			if (!section || U::scmp(section->className, L"section") != 0) CheckError(E_FAIL);
			auto& tree = m_document_tree.m_tree.m_tree;
			const auto itemCount = tree.GetCount();
			operation = "insert_section_for_tree";
			CheckError(section->insertAdjacentHTML(L"beforeEnd",
				L"<div class='section' id='phase-d-tree-inserted'><p>Tree insertion probe</p></div>"));
			MSHTML::IHTMLDOMNodePtr inserted(document->getElementById(L"phase-d-tree-inserted"));
			if (!inserted) CheckError(E_FAIL);
			measure("tree_branch_insert", [&] {
				m_document_tree.UpdateDocumentStructure(html, MSHTML::IHTMLDOMNodePtr(section));
				if (tree.GetCount() != itemCount + 1) CheckError(E_FAIL);
			});
			operation = "remove_section_for_tree";
			inserted->removeNode(VARIANT_TRUE);
			measure("tree_branch_remove", [&] {
				m_document_tree.UpdateDocumentStructure(html, MSHTML::IHTMLDOMNodePtr(section));
				if (tree.GetCount() != itemCount) CheckError(E_FAIL);
			});
		}
		double scrollRepaintMs = 0;
		measure("scroll", [&] {
			MSHTML::IHTMLWindow2Ptr window(html->parentWindow);
			window->scrollTo(0, 0);
			for (int page = 0; page < 6; ++page) {
				window->scrollBy(0, 450);
				const double beforeRepaint = tracePhases ? clock() : 0;
				repaint();
				if (tracePhases) scrollRepaintMs += clock() - beforeRepaint;
			}
		});
		if (tracePhases) record("scroll_repaint", scrollRepaintMs);
		measure("spellcheck_page", [&] { if (m_Speller) m_Speller->CheckCurrentPage(); });
		switchViews();
		operation = "script_statistics_setup";
		MSHTML::IHTMLWindow2Ptr scriptWindow(m_doc->m_body.Document()->parentWindow);
		CheckError(scriptWindow->execScript(
			L"var phaseDStats=''; var phaseDStatsBox=MsgBox, phaseDStatsAsk=AskYesNo;"
			L"MsgBox=function(text){phaseDStats+=String(text)+'\\n';};"
			L"AskYesNo=function(text){MsgBox(text);return false;};"
			L"function PhaseDReadStats(){ MsgBox=phaseDStatsBox; AskYesNo=phaseDStatsAsk; return phaseDStats; }",
			L"JScript"));
		const CString statisticsScript = U::GetProgDirFile(L"Scripts\\10_Статистика\\07_Общая статистика.js");
		if (::GetFileAttributesW(statisticsScript) == INVALID_FILE_ATTRIBUTES) CheckError(E_FAIL);
		measure("script_statistics", [&] {
			FbeScriptDiagnostics::ScopedDialogSuppression suppressDialogs;
			m_doc->RunScript(statisticsScript);
		});
		CComVariant statistics;
		CheckError(m_doc->InvokeFunc(L"PhaseDReadStats", nullptr, 0, statistics));
		if (statistics.vt != VT_BSTR || ::SysStringLen(statistics.bstrVal) == 0 ||
			FbeScriptDiagnostics::ErrorReported()) CheckError(E_FAIL);
		const CStringA statisticsText(CW2A(statistics.bstrVal, CP_UTF8));
		CAtlFile statisticsFile;
		CheckError(statisticsFile.Create(root + L"\\statistics.txt", GENERIC_WRITE, FILE_SHARE_READ, CREATE_ALWAYS));
		CheckError(statisticsFile.Write(statisticsText, static_cast<DWORD>(statisticsText.GetLength())));
		statisticsFile.Close();
		scriptWindow = nullptr;
		runRecovery();
		saveAndClose();
	}
	catch (const _com_error& error)
	{
		report.AppendFormat("ERROR\t%s\t0x%08lX\r\n", operation, static_cast<unsigned long>(error.Error()));
	}
	catch (const CAtlException& error)
	{
		report.AppendFormat("ERROR\t%s\tATL 0x%08lX\r\n", operation, static_cast<unsigned long>(error.m_hr));
	}
	catch (const std::bad_alloc&)
	{
		report.AppendFormat("ERROR\t%s\tstd::bad_alloc\r\n", operation);
	}
	catch (...)
	{
		report.AppendFormat("ERROR\t%s\tnative exception\r\n", operation);
	}
	write();
	output.Close();
	if (!passed) ::PostQuitMessage(1);
	return 0;
}
