	if (IsFbeTestScenario(L"recovery-reentrant-link-save"))
	{
		wchar_t directory[32768] = {}; ::GetEnvironmentVariableW(L"FBE_NEXT_SCRIPT_API_ROOT", directory, _countof(directory));
		_Settings.SetScriptsFolder(directory); m_doc->RunScript(CString(directory) + L"\\reentrant-link-save.js");
		const bool saved = SaveFile(false) == OK;
		CComVariant hook; const HRESULT hr = m_doc->InvokeFunc(L"RecoveryHookResult", nullptr, 0, hook, true);
		const bool hookRan = SUCCEEDED(hr) && hook.vt == VT_BSTR && wcscmp(hook.bstrVal, L"PASS") == 0;
		const bool dirtyAfter = DocChanged(); m_doc->ReconcileDescriptionSavepoint(); const bool dirtyAfterReconcile = DocChanged();
		m_recovery_last_edit_tick = 0; const ULONGLONG before = g_recoveryDiagnostics.written; TryAutoRecovery();
		const bool recoveryWritten = g_recoveryDiagnostics.written == before + 1;
		CStringA row; row.Format("saved=%d hook-ran=%d dirty-after=%d dirty-after-reconcile=%d recovery-written=%d\n", saved, hookRan, dirtyAfter, dirtyAfterReconcile, recoveryWritten);
		DWORD written = 0; output.Write(row, row.GetLength(), &written); output.Close();
		::PostQuitMessage(saved && hookRan && dirtyAfter && dirtyAfterReconcile && recoveryWritten ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"recovery-reentrant-description-save"))
	{
		wchar_t directory[32768] = {}; ::GetEnvironmentVariableW(L"FBE_NEXT_SCRIPT_API_ROOT", directory, _countof(directory));
		_Settings.SetScriptsFolder(directory);
		m_doc->RunScript(CString(directory) + L"\\reentrant-description-save.js");
		MSHTML::IHTMLDocument3Ptr document(m_doc->m_body.Document());
		MSHTML::IHTMLInputElementPtr title(document->getElementById(L"tiTitle"));
		if (!title) CheckError(E_UNEXPECTED);
		const CString originalTitle(static_cast<LPCWSTR>(title->value));
		const bool saved = SaveFile(false) == OK;
		CComVariant hook; const HRESULT hr = m_doc->InvokeFunc(L"RecoveryHookResult", nullptr, 0, hook, true);
		const bool hookRan = SUCCEEDED(hr) && hook.vt == VT_BSTR && wcscmp(hook.bstrVal, L"PASS") == 0;
		const bool titleChanged = CString(static_cast<LPCWSTR>(title->value)) == L"AFTER_SAVE_TITLE";
		const bool dirtyAfter = DocChanged(); m_doc->ReconcileDescriptionSavepoint(); const bool dirtyAfterReconcile = DocChanged();
		m_recovery_last_edit_tick = 0; const ULONGLONG before = g_recoveryDiagnostics.written; TryAutoRecovery();
		const bool recoveryWritten = g_recoveryDiagnostics.written == before + 1;
		const bool copiesMade = ::CopyFileW(CString(directory) + L"\\input.fb2", CString(directory) + L"\\first-save.fb2", FALSE) &&
			::CopyFileW(m_recovery.SnapshotPath(), CString(directory) + L"\\after-save-recovery.fb2", FALSE);
		title->value = static_cast<LPCWSTR>(originalTitle); m_doc->ReconcileDescriptionSavepoint(); const bool cleanAfterRevert = !DocChanged();
		title->value = L"AFTER_SAVE_TITLE"; const bool dirtyAfterSecondEdit = DocChanged();
		const bool cleanAfterSecondSave = SaveFile(false) == OK && !DocChanged();
		CStringA row; row.Format("saved=%d hook-ran=%d title-changed=%d dirty-after=%d dirty-after-reconcile=%d recovery-written=%d copies-made=%d clean-after-revert=%d dirty-after-second-edit=%d clean-after-second-save=%d\n", saved, hookRan, titleChanged, dirtyAfter, dirtyAfterReconcile, recoveryWritten, copiesMade, cleanAfterRevert, dirtyAfterSecondEdit, cleanAfterSecondSave);
		DWORD written = 0; output.Write(row, row.GetLength(), &written); output.Close();
		::PostQuitMessage(saved && hookRan && titleChanged && dirtyAfter && dirtyAfterReconcile && recoveryWritten && copiesMade && cleanAfterRevert && dirtyAfterSecondEdit && cleanAfterSecondSave ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"recovery-reentrant-text-save"))
	{
		wchar_t directory[32768] = {}; ::GetEnvironmentVariableW(L"FBE_NEXT_SCRIPT_API_ROOT", directory, _countof(directory));
		_Settings.SetScriptsFolder(directory);
		m_doc->RunScript(CString(directory) + L"\\reentrant-text-save.js");
		MSHTML::IHTMLElementPtr beforeBody(m_doc->m_body.Document()->all->item(L"fbw_body"));
		const CString beforeHtml(beforeBody ? static_cast<LPCWSTR>(beforeBody->innerHTML) : L"");
		MSHTML::IHTMLElementCollectionPtr beforeParagraphs(beforeBody ? MSHTML::IHTMLElement2Ptr(beforeBody)->getElementsByTagName(L"P") : nullptr);
		MSHTML::IHTMLElementPtr beforeParagraph(beforeParagraphs && beforeParagraphs->length ? beforeParagraphs->item(0L) : nullptr);
		const CString originalText(beforeParagraph ? static_cast<LPCWSTR>(beforeParagraph->innerText) : L"");
		const bool saved = SaveFile(false) == OK;
		CComVariant hook; const HRESULT hr = m_doc->InvokeFunc(L"RecoveryHookResult", nullptr, 0, hook, true);
		const bool hookRan = SUCCEEDED(hr) && hook.vt == VT_BSTR && wcscmp(hook.bstrVal, L"PASS") == 0;
		const bool dirtyAfter = DocChanged();
		m_doc->ReconcileDescriptionSavepoint(); const bool dirtyAfterReconcile = DocChanged();
		MSHTML::IHTMLElementPtr body(m_doc->m_body.Document()->all->item(L"fbw_body"));
		const bool textChanged = body && CString(static_cast<LPCWSTR>(body->innerText)).Find(L"AFTER_SAVE_TEXT") >= 0;
		m_recovery_last_edit_tick = 0; const ULONGLONG before = g_recoveryDiagnostics.written; TryAutoRecovery();
		const bool recoveryWritten = g_recoveryDiagnostics.written == before + 1;
		const bool copiesMade = ::CopyFileW(CString(directory) + L"\\input.fb2", CString(directory) + L"\\first-save.fb2", FALSE) &&
			::CopyFileW(m_recovery.SnapshotPath(), CString(directory) + L"\\after-save-recovery.fb2", FALSE);
		MSHTML::IHTMLElementCollectionPtr paragraphs(body ? MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(L"P") : nullptr);
		MSHTML::IHTMLElementPtr paragraph(paragraphs && paragraphs->length ? paragraphs->item(0L) : nullptr);
		bool cleanAfterRevert = false, dirtyAfterSecondEdit = false, cleanAfterSecondSave = false, sameBodyAfterRevert = false;
		CString revertedHtml;
		if (paragraph) {
			paragraph->innerText = static_cast<LPCWSTR>(originalText); revertedHtml = static_cast<LPCWSTR>(body->innerHTML); sameBodyAfterRevert = beforeHtml == revertedHtml;
			m_doc->ReconcileDescriptionSavepoint(); cleanAfterRevert = !DocChanged();
			paragraph->innerText = L"AFTER_SAVE_TEXT"; dirtyAfterSecondEdit = DocChanged();
			cleanAfterSecondSave = SaveFile(false) == OK && !DocChanged();
		}
		CStringA row; row.Format("saved=%d hook-ran=%d text-changed=%d dirty-after=%d dirty-after-reconcile=%d recovery-written=%d copies-made=%d clean-after-revert=%d dirty-after-second-edit=%d clean-after-second-save=%d same-body-after-revert=%d\n", saved, hookRan, textChanged, dirtyAfter, dirtyAfterReconcile, recoveryWritten, copiesMade, cleanAfterRevert, dirtyAfterSecondEdit, cleanAfterSecondSave, sameBodyAfterRevert);
		row += "before-html="; row += CStringA(CW2A(beforeHtml, CP_UTF8)); row += "\nafter-revert-html="; row += CStringA(CW2A(revertedHtml, CP_UTF8)); row += "\n";
		DWORD written = 0; output.Write(row, row.GetLength(), &written); output.Close();
		::PostQuitMessage(saved && hookRan && textChanged && dirtyAfter && dirtyAfterReconcile && recoveryWritten && copiesMade && cleanAfterRevert && dirtyAfterSecondEdit && cleanAfterSecondSave ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"recovery-binary-reentrant-save") || IsFbeTestScenario(L"recovery-binary-reentrant-script-save") || IsFbeTestScenario(L"recovery-binary-reentrant-archive-save"))
	{
		wchar_t directory[32768] = {}; ::GetEnvironmentVariableW(L"FBE_NEXT_SCRIPT_API_ROOT", directory, _countof(directory));
		_Settings.SetScriptsFolder(directory);
		m_doc->RunScript(CString(directory) + L"\\reentrant-recovery.js");
		bool saved = false;
		if (IsFbeTestScenario(L"recovery-binary-reentrant-script-save")) {
			FbeScripts::ScriptExecutionScope context(CString(directory) + L"\\reentrant-recovery.js");
			CComVariant result;
			saved = SUCCEEDED(m_doc->InvokeFunc(L"SaveWithRecoveryHook", nullptr, 0, result, true)) &&
				result.vt == VT_BSTR && wcscmp(result.bstrVal, L"PASS") == 0;
		} else saved = SaveFile(false) == OK;
		CComVariant hook; const HRESULT hr = m_doc->InvokeFunc(L"RecoveryHookResult", nullptr, 0, hook, true);
		const bool hookRan = SUCCEEDED(hr) && hook.vt == VT_BSTR && wcscmp(hook.bstrVal, L"PASS") == 0;
		const bool dirtyAfter = DocChanged();
		m_doc->ReconcileDescriptionSavepoint();
		const bool dirtyAfterReconcile = DocChanged();
		const auto objects = FbeScripts::Binary::Objects(m_doc->m_body.Document());
		bool bytesChanged = false;
		if (objects.size() == 1) {
			FbeScripts::Binary::LoadedObject loaded; FbeScripts::Binary::Load(objects[0], loaded);
			FbeScripts::Binary::Bytes bytes(loaded.data.parray); const BYTE expected[] = {9, 8, 7, 6};
			bytesChanged = loaded.size == sizeof(expected) && memcmp(bytes.data, expected, sizeof(expected)) == 0;
		}
		m_recovery_last_edit_tick = 0; const ULONGLONG before = g_recoveryDiagnostics.written; TryAutoRecovery();
		const bool recoveryWritten = g_recoveryDiagnostics.written == before + 1;
		m_recovery_last_edit_tick = 0; const ULONGLONG beforeAgain = g_recoveryDiagnostics.written; TryAutoRecovery();
		const bool noExtra = g_recoveryDiagnostics.written == beforeAgain;
		const bool archive = IsFbeTestScenario(L"recovery-binary-reentrant-archive-save");
		const CString inputFile = CString(directory) + (archive ? L"\\input.zip" : L"\\input.fb2");
		const CString firstFile = CString(directory) + (archive ? L"\\first-save.zip" : L"\\first-save.fb2");
		const bool copiesMade = ::CopyFileW(inputFile, firstFile, FALSE) &&
			::CopyFileW(m_recovery.SnapshotPath(), CString(directory) + L"\\after-save-recovery.fb2", FALSE);
		bool cleanAfterRevert = false, dirtyAfterSecondEdit = false, cleanAfterSecondSave = false;
		if (objects.size() == 1) {
			CComVariant replacement; replacement.vt = VT_ARRAY | VT_UI1;
			replacement.parray = ::SafeArrayCreateVector(VT_UI1, 0, 4);
			if (!replacement.parray) CheckError(E_OUTOFMEMORY);
			BYTE* data = nullptr; CheckError(::SafeArrayAccessData(replacement.parray, reinterpret_cast<void**>(&data)));
			data[0] = 1; data[1] = 2; data[2] = 3; data[3] = 4; CheckError(::SafeArrayUnaccessData(replacement.parray));
			CComDispatchDriver binary(objects[0].element); CheckError(binary.PutPropertyByName(L"base64data", &replacement));
			cleanAfterRevert = !DocChanged();
			CheckError(::SafeArrayAccessData(replacement.parray, reinterpret_cast<void**>(&data)));
			data[0] = 9; data[1] = 8; data[2] = 7; data[3] = 6; CheckError(::SafeArrayUnaccessData(replacement.parray));
			CheckError(binary.PutPropertyByName(L"base64data", &replacement)); dirtyAfterSecondEdit = DocChanged();
			cleanAfterSecondSave = SaveFile(false) == OK && !DocChanged();
		}
		CStringA row; row.Format("saved=%d hook-ran=%d bytes-changed=%d dirty-after=%d dirty-after-reconcile=%d recovery-written=%d no-extra=%d copies-made=%d clean-after-revert=%d dirty-after-second-edit=%d clean-after-second-save=%d\n", saved, hookRan, bytesChanged, dirtyAfter, dirtyAfterReconcile, recoveryWritten, noExtra, copiesMade, cleanAfterRevert, dirtyAfterSecondEdit, cleanAfterSecondSave);
		DWORD written = 0; output.Write(row, row.GetLength(), &written); output.Close();
		::PostQuitMessage(saved && hookRan && bytesChanged && dirtyAfter && dirtyAfterReconcile && recoveryWritten && noExtra && copiesMade && cleanAfterRevert && dirtyAfterSecondEdit && cleanAfterSecondSave ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"recovery-binary-missing-baseline"))
	{
		const bool cleanBefore = !DocChanged();
		m_recovery_binary_valid = false; // Simulate a failed previous baseline capture.
		m_recovery_last_edit_tick = 0; const ULONGLONG firstBefore = g_recoveryDiagnostics.written; TryAutoRecovery();
		const bool firstWritten = g_recoveryDiagnostics.written == firstBefore + 1;
		m_recovery_last_edit_tick = 0; const ULONGLONG secondBefore = g_recoveryDiagnostics.written; TryAutoRecovery();
		const bool noExtra = g_recoveryDiagnostics.written == secondBefore;
		CStringA row; row.Format("clean-before=%d first-written=%d no-extra=%d\n", cleanBefore, firstWritten, noExtra);
		DWORD written = 0; output.Write(row, row.GetLength(), &written); output.Close();
		::PostQuitMessage(cleanBefore && firstWritten && noExtra ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"recovery-binary-reentrant-write"))
	{
		wchar_t directory[32768] = {}; ::GetEnvironmentVariableW(L"FBE_NEXT_SCRIPT_API_ROOT", directory, _countof(directory));
		_Settings.SetScriptsFolder(directory);
		// Prepare a real edit instead of relying on the loader's incidental
		// dirty version to make the first recovery eligible.
		m_doc->RunScript(CString(directory) + L"\\first.js");
		MarkRecoveryDirty();
		m_doc->RunScript(CString(directory) + L"\\reentrant-recovery.js");
		m_recovery_last_edit_tick = 0; const ULONGLONG firstBefore = g_recoveryDiagnostics.written; TryAutoRecovery();
		const bool firstWritten = g_recoveryDiagnostics.written == firstBefore + 1;
		CComVariant hook; const HRESULT hookHr = m_doc->InvokeFunc(L"RecoveryHookResult", nullptr, 0, hook, true);
		const bool hookRan = SUCCEEDED(hookHr) && hook.vt == VT_BSTR && wcscmp(hook.bstrVal, L"PASS") == 0;
		const bool firstCopied = ::CopyFileW(m_recovery.SnapshotPath(), CString(directory) + L"\\first-recovery.fb2", FALSE) != FALSE;
		m_recovery_last_edit_tick = 0; const ULONGLONG secondBefore = g_recoveryDiagnostics.written; TryAutoRecovery();
		const bool secondWritten = g_recoveryDiagnostics.written == secondBefore + 1;
		m_recovery_last_edit_tick = 0; const ULONGLONG thirdBefore = g_recoveryDiagnostics.written; TryAutoRecovery();
		const bool noExtra = g_recoveryDiagnostics.written == thirdBefore;
		CStringA row; row.Format("first-written=%d hook-ran=%d first-copied=%d second-written=%d no-extra=%d\n", firstWritten, hookRan, firstCopied, secondWritten, noExtra);
		DWORD written = 0; output.Write(row, row.GetLength(), &written); output.Close();
		::PostQuitMessage(firstWritten && hookRan && firstCopied && secondWritten && noExtra ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"recovery-binary-script-metadata"))
	{
		wchar_t directory[32768] = {}; ::GetEnvironmentVariableW(L"FBE_NEXT_SCRIPT_API_ROOT", directory, _countof(directory));
		_Settings.SetScriptsFolder(directory);
		m_doc->RunScript(CString(directory) + L"\\metadata.js");
		CComVariant result;
		const HRESULT resultHr = m_doc->InvokeFunc(L"MetadataResult", nullptr, 0, result, true);
		const bool scriptPassed = SUCCEEDED(resultHr) &&
			result.vt == VT_BSTR && wcscmp(result.bstrVal, L"PASS") == 0;
		CStringA scriptDetails("<non-string>");
		if (result.vt == VT_BSTR) scriptDetails = CW2A(result.bstrVal, CP_UTF8);
		const bool dirtyAfter = DocChanged();
		m_recovery_last_edit_tick = 0; const ULONGLONG before = g_recoveryDiagnostics.written; TryAutoRecovery();
		const bool saved = g_recoveryDiagnostics.written == before + 1;
		CStringA row; row.Format("script-pass=%d dirty-after=%d recovery-written=%d result-hr=0x%08lX script-details=%s\n", scriptPassed, dirtyAfter, saved, static_cast<unsigned long>(resultHr), scriptDetails.GetString());
		DWORD written = 0; output.Write(row, row.GetLength(), &written); output.Close();
		::PostQuitMessage(scriptPassed && dirtyAfter && saved ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"recovery-binary-redo"))
	{
		DWORD written = 0;
		auto stage = [&](const char* text) { output.Write(text, static_cast<DWORD>(strlen(text)), &written); output.Flush(); };
		try {
		wchar_t directory[32768] = {}; ::GetEnvironmentVariableW(L"FBE_NEXT_SCRIPT_API_ROOT", directory, _countof(directory));
		const CString root(directory);
		stage("stage=first-edit\n");
		MSHTML::IHTMLDocument2Ptr document(m_doc->m_body.Document());
		MSHTML::IHTMLElementPtr body(document->all->item(L"fbw_body"));
		MSHTML::IHTMLElementCollectionPtr paragraphs(MSHTML::IHTMLElement2Ptr(body)->getElementsByTagName(L"P"));
		if (!paragraphs || !paragraphs->length) CheckError(E_UNEXPECTED);
		MSHTML::IHTMLElementPtr paragraph(paragraphs->item(0L)); paragraph->innerText = L"Edited";
		// Establish the first snapshot explicitly; the operation under test is
		// the second timer after binary mutation and an existing Redo unit.
		MarkRecoveryDirty();
		stage("stage=first-recovery\n");
		m_recovery_last_edit_tick = 0; const ULONGLONG beforeFirst = g_recoveryDiagnostics.written; TryAutoRecovery();
		const bool initialRecovery = g_recoveryDiagnostics.written == beforeFirst + 1;
		stage("stage=binary-replace\n");
		CComVariant result;
		FbeScripts::Binary::Mutate(m_doc, 150, {CComVariant(L"probe.bin"), CComVariant(root + L"\\replacement.bin"), CComVariant(L"application/octet-stream")}, result);
		stage("stage=undo\n");
		CheckError(static_cast<HRESULT>(m_doc->m_body.ExecCommand(IDM_UNDO)));
		CComPtr<IOleUndoManager> manager; IServiceProviderPtr services(m_doc->m_body.Document());
		CheckError(services->QueryService(SID_SOleUndoManager, IID_IOleUndoManager, reinterpret_cast<void**>(&manager)));
		auto redoUnits = [&]() {
			CComPtr<IEnumOleUndoUnits> units; CheckError(manager->EnumRedoable(&units));
			std::vector<CComPtr<IOleUndoUnit>> resultUnits;
			for (;;) { CComPtr<IOleUndoUnit> unit; const HRESULT hr = units->Next(1, &unit, nullptr); if (hr == S_FALSE) break; CheckError(hr); resultUnits.push_back(unit); }
			return resultUnits;
		};
		const auto beforeRedo = redoUnits();
		const auto objects = FbeScripts::Binary::Objects(m_doc->m_body.Document());
		if (objects.size() != 1) { output.Close(); ::PostQuitMessage(1); return 0; }
		CComVariant bytes; bytes.vt = VT_ARRAY | VT_UI1; bytes.parray = ::SafeArrayCreateVector(VT_UI1, 0, 4);
		if (!bytes.parray) { output.Close(); ::PostQuitMessage(1); return 0; }
		BYTE* data = nullptr; CheckError(::SafeArrayAccessData(bytes.parray, reinterpret_cast<void**>(&data)));
		data[0] = 9; data[1] = 8; data[2] = 7; data[3] = 6; CheckError(::SafeArrayUnaccessData(bytes.parray));
		CComDispatchDriver binary(objects[0].element); CheckError(binary.PutPropertyByName(L"base64data", &bytes));
		stage("stage=second-recovery\n");
		m_recovery_last_edit_tick = 0; const ULONGLONG beforeSecond = g_recoveryDiagnostics.written; TryAutoRecovery();
		const bool secondRecovery = g_recoveryDiagnostics.written == beforeSecond + 1;
		const bool redoPreserved = !beforeRedo.empty() && beforeRedo == redoUnits();
		const bool redoCommand = SUCCEEDED(static_cast<HRESULT>(m_doc->m_body.ExecCommand(IDM_REDO)));
		FbeScripts::Binary::LoadedObject loaded; FbeScripts::Binary::Load(FbeScripts::Binary::Objects(m_doc->m_body.Document())[0], loaded);
		FbeScripts::Binary::Bytes restored(loaded.data.parray);
		const BYTE expected[] = {5, 6, 7, 8};
		const bool redoBytes = loaded.size == sizeof(expected) && memcmp(restored.data, expected, sizeof(expected)) == 0;
		CStringA row; row.Format("initial-recovery=%d second-recovery=%d redo-preserved=%d redo-command=%d redo-bytes=%d\n", initialRecovery, secondRecovery, redoPreserved, redoCommand, redoBytes);
		output.Write(row, row.GetLength(), &written); output.Close();
		::PostQuitMessage(initialRecovery && secondRecovery && redoPreserved && redoCommand && redoBytes ? 0 : 1);
		} catch (const _com_error& error) {
			CStringA failure; failure.Format("exception=0x%08lX\n", static_cast<unsigned long>(error.Error())); stage(failure);
			output.Close(); ::PostQuitMessage(1);
		} catch (const std::bad_alloc&) { stage("exception=out-of-memory\n"); output.Close(); ::PostQuitMessage(1); }
		return 0;
	}
	if (IsFbeTestScenario(L"recovery-binary-initially-clean") || IsFbeTestScenario(L"recovery-binary-clean-reverted") || IsFbeTestScenario(L"recovery-binary-save-lifecycle") || IsFbeTestScenario(L"recovery-binary-large") || IsFbeTestScenario(L"recovery-binary-paste-savepoint") || IsFbeTestScenario(L"recovery-binary-metadata"))
	{
		const bool metadata = IsFbeTestScenario(L"recovery-binary-metadata");
		const bool pasteSavepoint = IsFbeTestScenario(L"recovery-binary-paste-savepoint");
		const bool reverted = IsFbeTestScenario(L"recovery-binary-clean-reverted");
		const bool saveLifecycle = IsFbeTestScenario(L"recovery-binary-save-lifecycle");
		const bool large = IsFbeTestScenario(L"recovery-binary-large");
		PROCESS_MEMORY_COUNTERS memoryBefore = {}; memoryBefore.cb = sizeof(memoryBefore);
		const bool memoryBeforeOk = ::GetProcessMemoryInfo(::GetCurrentProcess(), &memoryBefore, sizeof(memoryBefore)) != FALSE;
		const ULONGLONG started = ::GetTickCount64();
		const bool cleanBefore = !DocChanged();
		const auto objects = FbeScripts::Binary::Objects(m_doc->m_body.Document());
		if (objects.size() != 1) { output.Close(); ::PostQuitMessage(1); return 0; }
		if (metadata) {
			MSHTML::IHTMLElementCollectionPtr inputs(MSHTML::IHTMLElement2Ptr(objects[0].element)->getElementsByTagName(L"INPUT"));
			MSHTML::IHTMLInputElementPtr id, mime;
			for (long i = 0; i < inputs->length; ++i) {
				MSHTML::IHTMLInputElementPtr candidate(inputs->item(i));
				const CString name(static_cast<LPCWSTR>(MSHTML::IHTMLElementPtr(candidate)->id));
				if (name == L"id") id = candidate;
				else if (name == L"type") mime = candidate;
			}
			if (!id || !mime) CheckError(E_UNEXPECTED);
			id->value = L"changed.bin";
			// Model the invalidation and reconciliation performed when a legacy
			// script returns, without loading a script that itself changes version.
			m_doc->m_binaryStore.Invalidate(true); m_doc->ReconcileBinaryStore();
			const bool dirtyAfter = DocChanged();
			m_recovery_last_edit_tick = 0; const ULONGLONG before = g_recoveryDiagnostics.written; TryAutoRecovery();
			const bool saved = g_recoveryDiagnostics.written == before + 1;
			id->value = L"probe.bin"; m_doc->m_binaryStore.Invalidate(true); m_doc->ReconcileBinaryStore();
			const bool cleanAfterRevert = !DocChanged();
			mime->value = L"application/x-fbe-test"; m_doc->m_binaryStore.Invalidate(true); m_doc->ReconcileBinaryStore();
			const bool mimeDirty = DocChanged();
			m_recovery_last_edit_tick = 0; const ULONGLONG beforeMime = g_recoveryDiagnostics.written; TryAutoRecovery();
			const bool mimeSaved = g_recoveryDiagnostics.written == beforeMime + 1;
			mime->value = L"application/octet-stream"; m_doc->m_binaryStore.Invalidate(true); m_doc->ReconcileBinaryStore();
			const bool mimeReverted = !DocChanged();
			CStringA row; row.Format("clean-before=%d dirty-after=%d saved=%d clean-after-revert=%d mime-dirty=%d mime-saved=%d mime-reverted=%d\n", cleanBefore, dirtyAfter, saved, cleanAfterRevert, mimeDirty, mimeSaved, mimeReverted);
			DWORD written = 0; output.Write(row, row.GetLength(), &written); output.Close();
			::PostQuitMessage(cleanBefore && dirtyAfter && saved && cleanAfterRevert && mimeDirty && mimeSaved && mimeReverted ? 0 : 1);
			return 0;
		}
		CComVariant bytes;
		bytes.vt = VT_ARRAY | VT_UI1;
		const ULONG payloadSize = large ? 20UL * 1024 * 1024 : 4;
		bytes.parray = ::SafeArrayCreateVector(VT_UI1, 0, payloadSize);
		if (!bytes.parray) { output.Close(); ::PostQuitMessage(1); return 0; }
		BYTE* data = nullptr; CheckError(::SafeArrayAccessData(bytes.parray, reinterpret_cast<void**>(&data)));
		if (large) memset(data, 9, payloadSize);
		else { data[0] = 9; data[1] = 8; data[2] = 7; data[3] = 6; }
		CheckError(::SafeArrayUnaccessData(bytes.parray));
		CComDispatchDriver binary(objects[0].element);
		CheckError(binary.PutPropertyByName(L"base64data", &bytes));
		const bool dirtyAfter = DocChanged();
		if (pasteSavepoint) {
			m_doc->RestoreCleanAfterPasteUndo(m_doc->m_editor.GetVersionNumber(), true, false);
			const bool dirtyAfterRestore = DocChanged();
			m_doc->RestoreCleanIfBodyMatches();
			const bool dirtyAfterBodyMatch = DocChanged();
			CheckError(::SafeArrayAccessData(bytes.parray, reinterpret_cast<void**>(&data)));
			data[0] = 1; data[1] = 2; data[2] = 3; data[3] = 4;
			CheckError(::SafeArrayUnaccessData(bytes.parray));
			CheckError(binary.PutPropertyByName(L"base64data", &bytes));
			m_doc->RestoreCleanIfBodyMatches();
			const bool cleanAfterRevert = !DocChanged();
			CStringA row; row.Format("clean-before=%d dirty-after=%d dirty-after-restore=%d dirty-after-body-match=%d clean-after-revert=%d\n", cleanBefore, dirtyAfter, dirtyAfterRestore, dirtyAfterBodyMatch, cleanAfterRevert);
			DWORD written = 0; output.Write(row, row.GetLength(), &written); output.Close();
			::PostQuitMessage(cleanBefore && dirtyAfter && dirtyAfterRestore && dirtyAfterBodyMatch && cleanAfterRevert ? 0 : 1);
			return 0;
		}
		if (saveLifecycle) {
			const bool saved = SaveFile(false) == OK;
			const bool cleanAfterSave = saved && !DocChanged();
			const auto refreshed = FbeScripts::Binary::Objects(m_doc->m_body.Document());
			if (refreshed.size() != 1) { output.Close(); ::PostQuitMessage(1); return 0; }
			CComDispatchDriver current(refreshed[0].element);
			CheckError(::SafeArrayAccessData(bytes.parray, reinterpret_cast<void**>(&data)));
			data[0] = 1; data[1] = 2; data[2] = 3; data[3] = 4;
			CheckError(::SafeArrayUnaccessData(bytes.parray));
			CheckError(current.PutPropertyByName(L"base64data", &bytes));
			const bool dirtyAgain = DocChanged();
			CheckError(::SafeArrayAccessData(bytes.parray, reinterpret_cast<void**>(&data)));
			data[0] = 9; data[1] = 8; data[2] = 7; data[3] = 6;
			CheckError(::SafeArrayUnaccessData(bytes.parray));
			CheckError(current.PutPropertyByName(L"base64data", &bytes));
			const bool cleanAgain = !DocChanged();
			CStringA row; row.Format("clean-before=%d dirty-after=%d saved=%d clean-after-save=%d dirty-again=%d clean-again=%d\n", cleanBefore, dirtyAfter, saved, cleanAfterSave, dirtyAgain, cleanAgain);
			DWORD written = 0; output.Write(row, row.GetLength(), &written); output.Close();
			::PostQuitMessage(cleanBefore && dirtyAfter && saved && cleanAfterSave && dirtyAgain && cleanAgain ? 0 : 1);
			return 0;
		}
		bool cleanAfterRevert = !reverted;
		if (reverted) {
			CheckError(::SafeArrayAccessData(bytes.parray, reinterpret_cast<void**>(&data)));
			data[0] = 1; data[1] = 2; data[2] = 3; data[3] = 4;
			CheckError(::SafeArrayUnaccessData(bytes.parray));
			CheckError(binary.PutPropertyByName(L"base64data", &bytes));
			cleanAfterRevert = !DocChanged();
		}
		m_recovery_last_edit_tick = 0;
		const ULONGLONG before = g_recoveryDiagnostics.written;
		TryAutoRecovery();
		const ULONGLONG writes = g_recoveryDiagnostics.written - before;
		const bool saved = writes == 1;
		m_recovery_last_edit_tick = 0;
		const ULONGLONG beforeAgain = g_recoveryDiagnostics.written;
		TryAutoRecovery();
		const bool noExtra = g_recoveryDiagnostics.written == beforeAgain;
		PROCESS_MEMORY_COUNTERS memoryAfter = {}; memoryAfter.cb = sizeof(memoryAfter);
		const bool memoryAfterOk = ::GetProcessMemoryInfo(::GetCurrentProcess(), &memoryAfter, sizeof(memoryAfter)) != FALSE;
		CStringA row; row.Format("clean-before=%d dirty-after=%d saved=%d no-extra=%d clean-after-revert=%d\nelapsed-ms=%llu working-before=%llu working-after=%llu peak-working=%llu peak-private=%llu memory-ok=%d\n", cleanBefore, dirtyAfter, saved, noExtra, cleanAfterRevert,
			::GetTickCount64() - started, static_cast<unsigned long long>(memoryBefore.WorkingSetSize), static_cast<unsigned long long>(memoryAfter.WorkingSetSize),
			static_cast<unsigned long long>(memoryAfter.PeakWorkingSetSize), static_cast<unsigned long long>(memoryAfter.PeakPagefileUsage), memoryBeforeOk && memoryAfterOk);
		DWORD written = 0; output.Write(row, row.GetLength(), &written); output.Close();
		::PostQuitMessage(cleanBefore && dirtyAfter && cleanAfterRevert && (reverted ? writes == 0 : saved) && noExtra && (!large || (memoryBeforeOk && memoryAfterOk)) ? 0 : 1);
		return 0;
	}
	if (IsFbeTestScenario(L"recovery-binary-crash-create") || IsFbeTestScenario(L"recovery-binary-revision") || IsFbeTestScenario(L"recovery-binary-reverted"))
	{
		const bool reverted = IsFbeTestScenario(L"recovery-binary-reverted");
		wchar_t directory[32768] = {};
		::GetEnvironmentVariableW(L"FBE_NEXT_SCRIPT_API_ROOT", directory, _countof(directory));
		const CString root(directory);
		_Settings.SetScriptsFolder(root);
		DWORD written = 0;
		auto report = [&](const char* text) { output.Write(text, static_cast<DWORD>(strlen(text)), &written); output.Flush(); };
		auto probeDocument = [&](const char* label, MSHTML::IHTMLDocument2Ptr doc) {
			CComPtr<IDispatch> script; DISPID id = DISPID_UNKNOWN; LPOLESTR name = const_cast<LPOLESTR>(L"apiRunCmd");
			const HRESULT scriptHr = doc ? doc->get_Script(&script) : E_POINTER;
			const HRESULT nameHr = script ? script->GetIDsOfNames(IID_NULL, &name, 1, LOCALE_SYSTEM_DEFAULT, &id) : E_POINTER;
			MSHTML::IHTMLDocument4Ptr doc4(doc);
			_bstr_t url(doc4 ? doc4->URLUnencoded : L""), ready(doc ? doc->readyState : L"");
			MSHTML::IHTMLDocument3Ptr doc3(doc); const bool userCmd = doc3 && doc3->getElementById(L"userCmd");
			CStringA row; row.Format("probe-%s-script=0x%08lX name=0x%08lX url=%s ready=%s userCmd=%d\n", label, static_cast<unsigned long>(scriptHr), static_cast<unsigned long>(nameHr), CStringA(CW2A(static_cast<const wchar_t*>(url), CP_UTF8)).GetString(), CStringA(CW2A(static_cast<const wchar_t*>(ready), CP_UTF8)).GetString(), userCmd); report(row);
		};
		probeDocument("body", m_doc->m_body.Document());
		probeDocument("browser", MSHTML::IHTMLDocument2Ptr(m_doc->m_editor.Browser()->Document));
		m_doc->RunScript(root + L"\\first.js");
		m_recovery_last_edit_tick = 0; // Only remove the typing delay, never the generation check.
		const ULONGLONG beforeFirst = g_recoveryDiagnostics.written;
		TryAutoRecovery();
		const bool firstWritten = g_recoveryDiagnostics.written == beforeFirst + 1;
		CStringA first; first.Format("first-written=%d generation=%llu saved=%llu\n", firstWritten, m_recovery_generation, m_recovery_saved_generation); report(first);
		m_doc->RunScript(root + L"\\binary.js");
		CComVariant result;
		const bool binaryChanged = SUCCEEDED(m_doc->InvokeFunc(L"CompatResult", nullptr, 0, result, true)) &&
			result.vt == VT_BSTR && wcscmp(result.bstrVal, L"PASS") == 0;
		bool binaryReverted = !reverted;
		if (reverted) {
			m_doc->RunScript(root + L"\\revert.js");
			result.Clear();
			binaryReverted = SUCCEEDED(m_doc->InvokeFunc(L"CompatResult", nullptr, 0, result, true)) &&
				result.vt == VT_BSTR && wcscmp(result.bstrVal, L"PASS") == 0;
		}
		m_recovery_last_edit_tick = 0;
		const ULONGLONG beforeSecond = g_recoveryDiagnostics.written;
		TryAutoRecovery();
		const ULONGLONG secondWrites = g_recoveryDiagnostics.written - beforeSecond;
		const bool secondWritten = secondWrites == 1;
		CStringA second; second.Format("binary-changed=%d second-written=%d generation=%llu saved=%llu\nbinary-reverted=%d\n", binaryChanged, secondWritten, m_recovery_generation, m_recovery_saved_generation, binaryReverted); report(second);
		m_doc->RunScript(root + L"\\noop.js");
		m_recovery_last_edit_tick = 0;
		const ULONGLONG beforeNoop = g_recoveryDiagnostics.written;
		TryAutoRecovery();
		const bool noExtraWrite = g_recoveryDiagnostics.written == beforeNoop;
		CStringA last; last.Format("noop-no-extra-write=%d\n", noExtraWrite); report(last);
		const bool ready = firstWritten && binaryChanged && binaryReverted && (reverted ? secondWrites == 0 : secondWritten) && noExtraWrite;
		if (IsFbeTestScenario(L"recovery-binary-crash-create") && ready) {
			report("crash-ready=1\n");
			output.Close();
			::Sleep(INFINITE); // The isolated test harness terminates this process.
		}
		output.Close();
		::PostQuitMessage(ready ? 0 : 1);
		return 0;
	}
