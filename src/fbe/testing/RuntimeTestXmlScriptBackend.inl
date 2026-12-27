// Dedicated frame for XML Undo/COM lifetime probes.
__declspec(noinline) LRESULT CMainFrame::RunXmlScriptBackendRuntime(CAtlFile& output)
{
		CString original;
		const bool read = GetInternalXmlScriptSourceText(original);
		const bool originalDirty = read && m_doc->DocChanged();
		const XmlScriptDiagnostic valid = read ? ValidateInternalXmlScriptText(original) : XmlScriptDiagnostic();
		const XmlScriptDiagnostic invalid = read ? ValidateInternalXmlScriptText(original + L"<") : XmlScriptDiagnostic();
		const XmlScriptDiagnostic noOp = read ? ApplyInternalXmlScriptText(original, L"XML no-op runtime test") : XmlScriptDiagnostic();
		const bool noOpPreserved = noOp.valid && m_doc->DocChanged() == originalDirty;
		CString changed(original);
		const bool prepared = changed.Replace(L"XML_API_BEFORE", L"XML_API_AFTER") == 1;
		auto memoryFailure = [&](LPCWSTR point, XmlScriptApiOperation operation, const CString& candidate) {
			CString before, after;
			if (!GetInternalXmlScriptSourceText(before)) return false;
			const auto encoding = m_doc->SaveEncodingCheckpoint();
			const bool wasDirty = m_doc->DocChanged();
			const bool wasRecoveryDirty = m_doc->DocRelChanged();
			CComPtr<IOleUndoManager> manager;
			IServiceProviderPtr service(m_doc->m_body.Document());
			if (!service || FAILED(service->QueryService(SID_SOleUndoManager, IID_IOleUndoManager, reinterpret_cast<void**>(&manager))) || !manager) return false;
			DWORD parentState = 0;
			if (manager->GetOpenParentState(&parentState) != S_FALSE) return false;
			if (!::SetEnvironmentVariableW(L"FBE_NEXT_TEST_XML_MEMORY_FAULT", point)) return false;
			struct ClearFault { ~ClearFault() { ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_XML_MEMORY_FAULT", nullptr); } } clear;
			XmlScriptApiRequest request(operation); request.text = &candidate;
			const LRESULT handled = SendMessage(AU::WM_XML_SCRIPT_API, 0, reinterpret_cast<LPARAM>(&request));
			wchar_t remaining[48] = {};
			const bool consumed = !::GetEnvironmentVariableW(L"FBE_NEXT_TEST_XML_MEMORY_FAULT", remaining, _countof(remaining));
			return handled && consumed && request.succeeded && !request.valid && request.error == E_OUTOFMEMORY &&
				manager->GetOpenParentState(&parentState) == S_FALSE && GetInternalXmlScriptSourceText(after) && after == before &&
				m_doc->DocChanged() == wasDirty && m_doc->DocRelChanged() == wasRecoveryDirty && m_doc->SaveEncodingCheckpoint() == encoding;
		};
		const bool validateMemoryFailure = read && memoryFailure(L"validate-bstr", XmlScriptApiOperation::ValidateSourceText, original);
		const bool applyMemoryFailure = prepared && memoryFailure(L"apply-bstr", XmlScriptApiOperation::ApplySourceText, changed);
		const bool openMemoryFailure = prepared && memoryFailure(L"apply-atl-after-open", XmlScriptApiOperation::ApplySourceText, changed);
		// Exercise the real public COM dispatch, including its legacy BOOL and
		// diagnostic JSON contract. The injected failure must survive the handoff.
		auto publicMemoryFailure = [&](LPCWSTR point, LPCWSTR script) {
			CString before, after;
			if (!GetInternalXmlScriptSourceText(before)) return false;
			const bool wasDirty = m_doc->DocChanged();
			MSHTML::IHTMLWindow2Ptr window(m_doc->m_body.Document()->parentWindow);
			if (!window || !::SetEnvironmentVariableW(L"FBE_NEXT_TEST_XML_MEMORY_FAULT", point)) return false;
			struct ClearFault { ~ClearFault() { ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_XML_MEMORY_FAULT", nullptr); } } clear;
			try { CheckError(window->execScript(_bstr_t(script), _bstr_t(L"JScript"))); }
			catch (const _com_error&) { return false; }
			wchar_t remaining[48] = {};
			return !::GetEnvironmentVariableW(L"FBE_NEXT_TEST_XML_MEMORY_FAULT", remaining, _countof(remaining)) &&
				GetInternalXmlScriptSourceText(after) && after == before && m_doc->DocChanged() == wasDirty;
		};
		const bool publicValidateMemoryFailure = read && publicMemoryFailure(L"validate-bstr",
			L"(function(){var e=window.external;var xml=e.GetSourceText();"
			L"if(e.ValidateSourceText(xml))throw new Error('OOM validation accepted');"
			L"var d=eval('('+e.GetLastSourceDiagnostic()+')');"
			L"if(d.valid||d.message!=='Out of memory.'||d.line!==0||d.column!==0)throw new Error('OOM diagnostic');})();");
		const bool publicApplyMemoryFailure = prepared && publicMemoryFailure(L"apply-bstr",
			L"(function(){var e=window.external;var xml=e.GetSourceText().replace('XML_API_BEFORE','XML_API_COM_FAULT');"
			L"if(e.ApplySourceText(xml,'OOM COM test'))throw new Error('OOM apply accepted');"
			L"var d=eval('('+e.GetLastSourceDiagnostic()+')');"
			L"if(d.valid||d.message!=='Out of memory.'||d.line!==0||d.column!==0)throw new Error('OOM diagnostic');})();");
		// Query the real window.external vtable so that HRESULT and ownership
		// are tested without JScript's exception-number conversion.
		auto publicGetMemoryFailure = [&](LPCWSTR point) {
			CString before, after;
			if (!GetInternalXmlScriptSourceText(before)) return false;
			CComPtr<IDispatch> external;
			if (FAILED(m_doc->m_body.Document()->parentWindow->get_external(&external))) return false;
			CComQIPtr<IExternalHelper> legacy(external);
			if (!legacy || !::SetEnvironmentVariableW(L"FBE_NEXT_TEST_XML_MEMORY_FAULT", point)) return false;
			struct ClearFault { ~ClearFault() { ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_XML_MEMORY_FAULT", nullptr); } } clear;
			CComBSTR text, diagnostic;
			const HRESULT result = legacy->GetSourceText(&text);
			const HRESULT diagnosticResult = legacy->GetLastSourceDiagnostic(&diagnostic);
			const CString json(diagnostic.m_str ? diagnostic.m_str : L"");
			wchar_t remaining[48] = {};
			return result == E_OUTOFMEMORY && !text && SUCCEEDED(diagnosticResult) &&
				json.Find(L"\"valid\":false") >= 0 && json.Find(L"Out of memory.") >= 0 &&
				!::GetEnvironmentVariableW(L"FBE_NEXT_TEST_XML_MEMORY_FAULT", remaining, _countof(remaining)) &&
				GetInternalXmlScriptSourceText(after) && after == before;
		};
		const bool publicGetNativeMemoryFailure = read && publicGetMemoryFailure(L"get-source-atl");
		const bool publicGetBstrMemoryFailure = read && publicGetMemoryFailure(L"get-source-bstr");
		bool selectionNoContext = false, selectionScopedInitial = false, selectionCollapsed = false, selectionSelected = false;
		bool selectionCollapsedNative = false, selectionCollapsedPublic = false;
		bool selectionNativeText = false, selectionNativeHtml = false, selectionPublicText = false, selectionPublicHtml = false;
		bool selectionStatePreserved = false;
		CStringA selectionDiagnostics;
		const size_t selectionInitialDepth = FbeScripts::ExecutionContexts().size();
		constexpr LPCWSTR selectionFault = L"FBE_NEXT_TEST_XML_MEMORY_FAULT";
		bool selectionFaultInitiallyClear = !::GetEnvironmentVariableW(selectionFault, nullptr, 0);
		struct ClearSelectionFault { ~ClearSelectionFault() { ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_XML_MEMORY_FAULT", nullptr); } };
		struct SelectionCall {
			bool handled = false, succeeded = false;
			HRESULT error = E_UNEXPECTED;
			CComVariant value;
		};
		CComPtr<IDispatch> selectionExternal;
		const auto invokeSelection = [&](DISPID method, bool publicApi, SelectionCall& call) {
			if (publicApi) {
				if (!selectionExternal) return;
				DISPID id = DISPID_UNKNOWN;
				LPOLESTR name = const_cast<LPOLESTR>(method == 122 ? L"GetSelectionText" : L"GetSelectionHtml");
				call.error = selectionExternal->GetIDsOfNames(IID_NULL, &name, 1, LOCALE_USER_DEFAULT, &id);
				if (FAILED(call.error)) return;
				if (id != method) { call.error = DISP_E_MEMBERNOTFOUND; return; }
				DISPPARAMS parameters = {};
				call.handled = true;
				call.error = selectionExternal->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_METHOD, &parameters, &call.value, nullptr, nullptr);
				call.succeeded = SUCCEEDED(call.error);
			} else {
				XmlScriptApiRequest request(XmlScriptApiOperation::ScriptingDocumentOperation); request.scriptingMethod = method;
				call.handled = SendMessage(AU::WM_XML_SCRIPT_API, 0, reinterpret_cast<LPARAM>(&request)) != 0;
				call.succeeded = request.succeeded; call.error = request.error;
				CheckError(request.returnValue.Detach(&call.value));
			}
		};
		const auto allocated = [](const SelectionCall& call) {
			return call.handled && call.succeeded && SUCCEEDED(call.error) && call.value.vt == VT_BSTR && call.value.bstrVal;
		};
		const auto logSelectionCall = [&](const char* label, const char* phase, const SelectionCall& call, bool armed, bool consumed) {
			selectionDiagnostics.AppendFormat("selection_%s_%s=handled:%d;succeeded:%d;hr:0x%08lX;vt:%u;armed:%d;consumed:%d;length:%u\n", label, phase,
				call.handled, call.succeeded, static_cast<unsigned long>(call.error), static_cast<unsigned>(call.value.vt), armed, consumed,
				call.value.vt == VT_BSTR ? ::SysStringLen(call.value.bstrVal) : 0U);
		};
		const auto faultSelection = [&](const char* label, DISPID method, bool publicApi, HRESULT expected, bool shouldConsume) {
			ClearSelectionFault clear;
			SelectionCall fault;
			const bool armed = ::SetEnvironmentVariableW(selectionFault, L"selection-bstr") != FALSE;
			if (armed) invokeSelection(method, publicApi, fault);
			const bool consumed = armed && !::GetEnvironmentVariableW(selectionFault, nullptr, 0);
			logSelectionCall(label, "fault", fault, armed, consumed);
			return armed && consumed == shouldConsume && fault.handled && !fault.succeeded && fault.error == expected && fault.value.vt == VT_EMPTY;
		};
		try {
			CString before, after;
			const bool captured = GetInternalXmlScriptSourceText(before);
			const bool wasDirty = m_doc->DocChanged(), wasRecoveryDirty = m_doc->DocRelChanged();
			// DocumentResources is context-bound, including the dispatch that returns selection BSTRs.
			// Preserve the original no-context refusal as a separate negative control.
			selectionNoContext = selectionInitialDepth == 0 && selectionFaultInitiallyClear &&
				faultSelection("no_context", 122, false, E_UNEXPECTED, false);
			{
				FbeScripts::ScriptExecutionScope scope(AU::_ARGS.source_memory_benchmark_path + L".selection-oom.js");
				const bool active = FbeScripts::ExecutionContexts().size() == selectionInitialDepth + 1;
				// Repeat the exact original selection call with its missing context supplied,
				// before creating any selection or changing focus/view.
				selectionScopedInitial = active && faultSelection("scoped_initial", 122, false, E_OUTOFMEMORY, true);
				ShowView(BODY);
				m_doc->m_body.SetFocus();
				const MSHTML::IHTMLDocument2Ptr dom(m_doc->m_body.Document());
				const MSHTML::IHTMLDocument3Ptr dom3(dom);
				const MSHTML::IHTMLElementPtr paragraph(dom3->getElementById(L"xml-prior"));
				const wchar_t* const marker = L"XML_API_BEFORE";
				CheckError(dom->parentWindow->get_external(&selectionExternal));
				const auto actualSelection = [&](bool collapsed) {
					const MSHTML::IHTMLTxtRangePtr selected(dom->selection->createRange());
					if (!selected) return false;
					const CString text(static_cast<LPCWSTR>(selected->text));
					return collapsed ? text.IsEmpty() && selected->compareEndPoints(L"StartToEnd", selected) == 0 : text == marker;
				};
				const auto prepareSelection = [&](bool collapsed) {
					const MSHTML::IHTMLTxtRangePtr range(MSHTML::IHTMLBodyElementPtr(dom->body)->createTextRange());
					if (!paragraph || !range || IsSourceActive() || m_editor_view_state.Current() != BODY) return false;
					CheckError(range->moveToElementText(paragraph));
					if (range->findText(marker, 0, 0) != VARIANT_TRUE) return false;
					if (collapsed) CheckError(range->collapse(VARIANT_TRUE));
					CheckError(range->select());
					return actualSelection(collapsed);
				};
				const auto checkSelection = [&](const char* label, DISPID method, bool publicApi, bool collapsed) {
					const auto matches = [&](const SelectionCall& call) {
						if (!allocated(call)) return false;
						const CString text(call.value.bstrVal, static_cast<int>(::SysStringLen(call.value.bstrVal)));
						return collapsed ? text.IsEmpty() : (method == 122 ? text == marker : text.Find(marker) >= 0);
					};
					SelectionCall baseline, retry;
					invokeSelection(method, publicApi, baseline);
					logSelectionCall(label, "baseline", baseline, false, false);
					const bool baselineOk = matches(baseline) && actualSelection(collapsed);
					const bool rejected = faultSelection(label, method, publicApi, E_OUTOFMEMORY, true);
					invokeSelection(method, publicApi, retry);
					logSelectionCall(label, "retry", retry, false, false);
					const bool retried = matches(retry) && baselineOk && U::scmp(retry.value.bstrVal, baseline.value.bstrVal) == 0 && actualSelection(collapsed);
					return baselineOk && rejected && retried;
				};
				selectionCollapsed = active && prepareSelection(true);
				if (selectionCollapsed) {
					selectionCollapsedNative = checkSelection("collapsed_native_text", 122, false, true);
					selectionCollapsedPublic = checkSelection("collapsed_public_text", 122, true, true);
				}
				selectionSelected = active && prepareSelection(false);
				if (selectionSelected) {
					selectionNativeText = checkSelection("selected_native_text", 122, false, false);
					selectionNativeHtml = checkSelection("selected_native_html", 123, false, false);
					selectionPublicText = checkSelection("selected_public_text", 122, true, false);
					selectionPublicHtml = checkSelection("selected_public_html", 123, true, false);
				}
				selectionStatePreserved = captured && selectionSelected && actualSelection(false) && GetInternalXmlScriptSourceText(after) && after == before &&
					m_doc->DocChanged() == wasDirty && m_doc->DocRelChanged() == wasRecoveryDirty;
			} // scope must restore prior stack before the rest of the XML scenario
		} catch (const _com_error& error) { selectionDiagnostics.AppendFormat("selection_probe_exception=0x%08lX\n", static_cast<unsigned long>(error.Error())); }
		catch (const CAtlException& error) { selectionDiagnostics.AppendFormat("selection_probe_exception=0x%08lX\n", static_cast<unsigned long>(error.m_hr)); }
		catch (const std::bad_alloc&) { selectionDiagnostics.AppendFormat("selection_probe_exception=0x%08lX\n", static_cast<unsigned long>(E_OUTOFMEMORY)); }
		selectionExternal.Release();
		const bool selectionContextRestored = FbeScripts::ExecutionContexts().size() == selectionInitialDepth;
		const bool selectionFaultClear = !::GetEnvironmentVariableW(selectionFault, nullptr, 0);
		// Cleanup is unconditional even if a future regression leaves a fault armed.
		::SetEnvironmentVariableW(selectionFault, nullptr);
		const bool selectionMemoryFailure = selectionNoContext && selectionScopedInitial && selectionCollapsed && selectionCollapsedNative && selectionCollapsedPublic &&
			selectionSelected && selectionNativeText && selectionNativeHtml && selectionPublicText && selectionPublicHtml && selectionStatePreserved && selectionContextRestored && selectionFaultClear;
		const XmlScriptDiagnostic applied = prepared ? ApplyInternalXmlScriptText(changed, L"XML scripting runtime test") : XmlScriptDiagnostic();
		CString afterApply;
		const bool changedInDocument = applied.valid && GetInternalXmlScriptSourceText(afterApply) && afterApply.Find(L"XML_API_AFTER") >= 0;
		const bool dirty = applied.valid && m_doc->DocChanged();
		if(applied.valid) { m_doc->m_body.SetFocus(); SendMessage(WM_COMMAND, MAKEWPARAM(ID_EDIT_UNDO, 0), 0); }
		CString afterUndo;
		const bool restored = applied.valid && GetInternalXmlScriptSourceText(afterUndo) && afterUndo.Find(L"XML_API_BEFORE") >= 0;
		const bool undoRestoredDirtyState = restored && m_doc->DocChanged() == originalDirty;
		CString faultChange(afterUndo);
		const bool faultPrepared = faultChange.Replace(L"XML_API_BEFORE", L"XML_API_FAULT") == 1;
		// The prior successful operation is now on redo. This failure must
		// undo only its own mutation and preserve the original redo operation.
		const bool rollbackMemoryFailure = restored && faultPrepared && memoryFailure(L"apply-atl-after-snapshot", XmlScriptApiOperation::ApplySourceText, faultChange);
		if(restored) { m_doc->m_body.SetFocus(); SendMessage(WM_COMMAND, MAKEWPARAM(ID_EDIT_REDO, 0), 0); }
		CString afterRedo;
		const bool redone = restored && GetInternalXmlScriptSourceText(afterRedo) && afterRedo.Find(L"XML_API_AFTER") >= 0;
		if(redone) { m_doc->m_body.SetFocus(); SendMessage(WM_COMMAND, MAKEWPARAM(ID_EDIT_UNDO, 0), 0); }
		CString afterSecondUndo;
		const bool secondUndo = redone && GetInternalXmlScriptSourceText(afterSecondUndo) && afterSecondUndo.Find(L"XML_API_BEFORE") >= 0;
		if(secondUndo) { m_doc->m_body.SetFocus(); SendMessage(WM_COMMAND, MAKEWPARAM(ID_EDIT_REDO, 0), 0); }
		CString afterSecondRedo;
		const bool secondRedo = secondUndo && GetInternalXmlScriptSourceText(afterSecondRedo) && afterSecondRedo.Find(L"XML_API_AFTER") >= 0;
		bool historyChain = false;
		CStringA historyDetails;
		try {
			MSHTML::IHTMLDocument2Ptr dom(m_doc->m_body.Document());
			// A collapsed range at the end of a paragraph can land between
			// paragraphs. Make the preceding native edit inside its text.
			CheckError(dom->parentWindow->execScript(
				L"var p=document.getElementById('xml-prior'),prior=document.body.createTextRange();"
				L"prior.moveToElementText(p);"
				L"if(!prior.findText('XML_API_AFTER',0,0))throw new Error('missing history fixture text');"
				L"window.external.BeginUndoUnit(document,'manual before Apply');"
				L"try{prior.select();prior.text='XML_API_AFTER MANUAL';}finally{window.external.EndUndoUnit(document);}",
				L"JScript"));
			CString manual; const bool manualCaptured = GetInternalXmlScriptSourceText(manual) && manual.Find(L"MANUAL") >= 0;
			CString first(manual); first.Replace(L"XML_API_AFTER", L"XML_APPLY_ONE");
			CString second(first); second.Replace(L"XML_APPLY_ONE", L"XML_APPLY_TWO");
			first.Replace(L"AQID", L"BAUG"); second.Replace(L"AQID", L"BwgJ");
			CComPtr<IDispatch> external;
			CheckError(dom->parentWindow->get_external(&external));
			CComPtr<IOleUndoManager> manager;
			CComQIPtr<IServiceProvider> services(dom.GetInterfacePtr());
			CheckError(services->QueryService(SID_SOleUndoManager, IID_PPV_ARGS(&manager)));
			const auto apply = [&](const CString& xml, LPCWSTR name, bool omitName, LPCWSTR expectedName) {
				CComVariant arguments[] = {CComVariant(name), CComVariant(true), CComVariant(xml)};
				if (omitName) { arguments[0].vt = VT_ERROR; arguments[0].scode = DISP_E_PARAMNOTFOUND; }
				CComVariant result;
				const HRESULT invoked = CComDispatchDriver(external).InvokeN(L"SetXML", arguments, _countof(arguments), &result);
				CComBSTR description;
				return SUCCEEDED(invoked) && result.vt == VT_EMPTY &&
					manager->GetLastUndoDescription(&description) == S_OK && description &&
					wcscmp(description, expectedName) == 0;
			};
			const bool applyOne = manualCaptured && apply(first, L"Правка XML", false, L"Правка XML");
			const bool applyTwo = applyOne && apply(second, nullptr, true, L"XML document change");
			historyChain = manualCaptured && applyOne && applyTwo;
			historyDetails.AppendFormat("manual=%d\napply_one=%d\napply_two=%d\n",manualCaptured,applyOne,applyTwo);
			auto transition = [&](WORD command, const wchar_t* text, bool manualExpected, const wchar_t* binaryText) {
				m_doc->m_body.SetFocus(); SendMessage(WM_COMMAND, MAKEWPARAM(command,0),0);
				CString current; if (!GetInternalXmlScriptSourceText(current)) return false;
				const bool match=current.Find(text) >= 0 && (current.Find(L"MANUAL") >= 0) == manualExpected && current.Find(binaryText) >= 0;
				historyDetails.AppendFormat("transition_%u_%S=%d;manual=%d;binary=%d\n",command,text,match,current.Find(L"MANUAL")>=0,current.Find(binaryText)>=0);
				return match;
			};
			historyChain = historyChain && transition(ID_EDIT_UNDO,L"XML_APPLY_ONE",true,L"BAUG") && transition(ID_EDIT_UNDO,L"XML_API_AFTER",true,L"AQID") && transition(ID_EDIT_UNDO,L"XML_API_AFTER",false,L"AQID") && transition(ID_EDIT_REDO,L"XML_API_AFTER",true,L"AQID") && transition(ID_EDIT_REDO,L"XML_APPLY_ONE",true,L"BAUG") && transition(ID_EDIT_REDO,L"XML_APPLY_TWO",true,L"BwgJ");
		} catch (const _com_error&) { historyChain = false; }
		const bool bodyReady = m_doc->m_body.Document() != NULL;
		const bool treeReady = !_Settings.ViewDocumentTree() || m_document_tree.m_tree.m_tree.GetCount() > 0;
		bool payloadLifetime = false, detachedHistory = false;
		try {
			m_doc->ReconcileBinaryStore();
			std::weak_ptr<const CComVariant> oldPayload;
			{
				CComPtr<IDispatch> element(m_doc->m_binaryStore.Element(L"runtime.bin"));
				oldPayload = m_doc->m_binaryStore.payloads.Snapshot(element);
			}
			CComPtr<IOleUndoUnit> oldApply;
			CheckError(RuntimeTests::CreateXmlUndoLifetimeProbe(&m_xml_script_backend, m_doc, &oldApply));
			if (oldPayload.expired()) CheckError(E_FAIL);
			CString saved(m_doc->m_filename);
			saved = saved.Left(saved.ReverseFind(L'\\') + 1) + L"xml-c3-lifetime.fb2";
			if (!m_doc->Save(saved) || LoadFile(saved) != OK) CheckError(E_FAIL);
			payloadLifetime = oldPayload.expired();
			CString liveBefore, liveAfter;
			const bool captured = GetInternalXmlScriptSourceText(liveBefore);
			CComPtr<IOleUndoManager> liveManager;
			IServiceProviderPtr services(m_doc->m_body.Document());
			CheckError(services->QueryService(SID_SOleUndoManager, IID_IOleUndoManager, reinterpret_cast<void**>(&liveManager)));
			const HRESULT detached = oldApply->Do(liveManager);
			detachedHistory = captured && detached == E_UNEXPECTED && GetInternalXmlScriptSourceText(liveAfter) && liveAfter == liveBefore;
		} catch (const _com_error&) { }
		const bool passed = read && valid.valid && !invalid.valid && noOpPreserved && prepared && validateMemoryFailure && applyMemoryFailure && openMemoryFailure && selectionMemoryFailure && rollbackMemoryFailure && publicValidateMemoryFailure && publicApplyMemoryFailure && publicGetNativeMemoryFailure && publicGetBstrMemoryFailure && changedInDocument && dirty && restored && undoRestoredDirtyState && redone && secondUndo && secondRedo && bodyReady && treeReady && historyChain && payloadLifetime && detachedHistory;
		CStringA report;
		report.Format("read=%d\nvalidate=%d\ninvalid_rejected=%d\nno_op=%d\napply=%d\ndirty=%d\nundo=%d\nundo_dirty_restored=%d\nredo=%d\nundo_second=%d\nredo_second=%d\nbody=%d\ntree=%d\nresult=%s\n",
			read, valid.valid, !invalid.valid, noOpPreserved, changedInDocument, dirty, restored, undoRestoredDirtyState, redone, secondUndo, secondRedo, bodyReady, treeReady, passed ? "pass" : "fail");
		report.AppendFormat("memory_validate=%d\nmemory_apply=%d\nmemory_open=%d\nmemory_selection=%d\nmemory_rollback=%d\nmemory_com_validate=%d\nmemory_com_apply=%d\nmemory_com_get_native=%d\nmemory_com_get_bstr=%d\n", validateMemoryFailure, applyMemoryFailure, openMemoryFailure, selectionMemoryFailure, rollbackMemoryFailure, publicValidateMemoryFailure, publicApplyMemoryFailure, publicGetNativeMemoryFailure, publicGetBstrMemoryFailure);
		report.AppendFormat("memory_selection_no_context=%d\nmemory_selection_scoped_initial=%d\nmemory_selection_collapsed=%d\nmemory_selection_collapsed_native_text=%d\nmemory_selection_collapsed_public_text=%d\nmemory_selection_selected=%d\nmemory_selection_native_text=%d\nmemory_selection_native_html=%d\nmemory_selection_public_text=%d\nmemory_selection_public_html=%d\nmemory_selection_state=%d\nmemory_selection_context_restored=%d\nmemory_selection_fault_clear=%d\n", selectionNoContext, selectionScopedInitial, selectionCollapsed, selectionCollapsedNative, selectionCollapsedPublic, selectionSelected, selectionNativeText, selectionNativeHtml, selectionPublicText, selectionPublicHtml, selectionStatePreserved, selectionContextRestored, selectionFaultClear);
		report.AppendFormat("selection_context_initial_depth=%llu\nselection_fault_initially_clear=%d\n", static_cast<unsigned long long>(selectionInitialDepth), selectionFaultInitiallyClear);
		report += selectionDiagnostics;
		report.AppendFormat("history_chain=%d\n",historyChain);
		report.AppendFormat("payload_lifetime=%d\ndetached_history=%d\n",payloadLifetime,detachedHistory);
		report+=historyDetails;
		DWORD written = 0;
		output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
		output.Close();
		::PostQuitMessage(passed ? 0 : 1);
		return 0;
}
