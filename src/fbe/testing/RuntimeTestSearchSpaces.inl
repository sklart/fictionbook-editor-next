if (IsFbeTestScenario(L"soft-hyphens-benchmark"))
{
	CStringA report("operation\tms\tprivate_bytes\tworking_set\tgdi\tuser\n");
	bool passed = false;
	try {
		ShowWindow(SW_SHOWMAXIMIZED);
		ShowView(BODY);
		SendMessage(WM_ACTIVATEAPP, TRUE, 0);
		auto& view = m_doc->m_body;
		MSHTML::IHTMLDocument2Ptr document(view.Document());
		MSHTML::IHTMLDocument3Ptr html(document);
		MSHTML::IHTMLElement2Ptr viewport(html->documentElement);
		MSHTML::IHTMLBodyElementPtr documentBody(document->body);
		const auto target = html->getElementById(L"benchmark-first");
		if (!target || !viewport || !documentBody) CheckError(E_FAIL);
		const auto pump = [&] {
			MSG message{};
			while (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
				::TranslateMessage(&message);
				::DispatchMessageW(&message);
			}
			OnIdle();
		};
		LARGE_INTEGER frequency = {};
		QueryPerformanceFrequency(&frequency);
		const auto clock = [&] {
			LARGE_INTEGER ticks = {};
			QueryPerformanceCounter(&ticks);
			return 1000.0 * static_cast<double>(ticks.QuadPart) / static_cast<double>(frequency.QuadPart);
		};
		const auto record = [&](LPCSTR name, double elapsed) {
			PROCESS_MEMORY_COUNTERS_EX memory = {};
			memory.cb = sizeof(memory);
			CheckError(::GetProcessMemoryInfo(::GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), memory.cb) ? S_OK : E_FAIL);
			report.AppendFormat("%s\t%.3f\t%I64u\t%I64u\t%lu\t%lu\n", name, elapsed,
				static_cast<unsigned __int64>(memory.PrivateUsage), static_cast<unsigned __int64>(memory.WorkingSetSize),
				::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS), ::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS));
		};
		const auto scroll = [&] {
			const long maxScroll = (std::max)(0L, viewport->scrollHeight - viewport->clientHeight);
			for (int step = 0; step < 20; ++step) {
				viewport->scrollTop = static_cast<long>(static_cast<std::int64_t>(maxScroll) * (step % 10) / 10);
				view.QueueNbspMarkerRefresh();
				pump();
			}
		};
		pump();
		record("ready", 0);
		scroll();
		for (int repeat = 0; repeat < 3; ++repeat) {
			const double started = clock();
			scroll();
			record("scroll20", clock() - started);
		}
		viewport->scrollTop = 0;
		pump();
		view.SetFocus();
		const CString original(static_cast<LPCWSTR>(_bstr_t(target->innerText)));
		for (int repeat = 0; repeat < 3; ++repeat) {
			const double started = clock();
			for (int edit = 0; edit < 5; ++edit) {
				auto range = documentBody->createTextRange();
				range->moveToElementText(target);
				range->collapse(VARIANT_TRUE);
				range->move(L"character", 2);
				view.SetFocus();
				range->select();
				const HWND focus = ::GetFocus();
				if (!focus || !::IsChild(view.m_hWnd, focus)) CheckError(E_HANDLE);
				::SendMessageW(focus, WM_CHAR, L'X', 1);
				pump();
				CString expected(original);
				expected.Insert(2, L'X');
				if (expected != static_cast<LPCWSTR>(_bstr_t(target->innerText))) CheckError(E_INVALIDARG);
				BOOL handled = FALSE;
				CheckError(static_cast<HRESULT>(view.OnUndo(0, 0, nullptr, handled)));
				pump();
				if (original != static_cast<LPCWSTR>(_bstr_t(target->innerText))) CheckError(E_UNEXPECTED);
			}
			record("edit_undo5", clock() - started);
		}
		// Validate the real painted marker count at the benchmark destinations
		// against fresh native measurements, outside the timed samples.
		const auto root = html->getElementById(L"fbw_body");
		const long maxScroll = (std::max)(0L, viewport->scrollHeight - viewport->clientHeight);
		for (int repeat = 0; repeat < 2; ++repeat) {
			for (int step = 0; step < 10; ++step) {
				viewport->scrollTop = static_cast<long>(static_cast<std::int64_t>(maxScroll) * step / 10);
				view.QueueNbspMarkerRefresh();
				pump();
				SearchDocumentAdapter::SoftHyphenRectCache freshMeasurements;
				const auto expected = _Settings.ShowSoftHyphens()
					? FbeNbsp::MeasureViewport(document, root, viewport->clientWidth, viewport->clientHeight, L'\u00AD', &freshMeasurements).size() : 0U;
				const auto actual = view.VisibleSoftHyphenMarkerCountForTest();
				report.AppendFormat("marker-count=%d,%d,%Iu,%Iu\n", repeat, step, actual, expected);
				if (actual != expected) CheckError(E_UNEXPECTED);
			}
		}
		passed = true;
	} catch (const _com_error& error) { report.AppendFormat("HRESULT=%08lX\n", static_cast<unsigned long>(error.Error())); }
	report.Append(passed ? "result=PASS\n" : "result=FAIL\n");
	DWORD written = 0;
	output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
	output.Close();
	::PostQuitMessage(passed ? 0 : 1);
	return 0;
}


if (IsFbeTestScenario(L"shy-undo-matrix"))
{
    bool passed = true;
    const auto require = [&](const char* id, bool ok) {
        DWORD count = 0;
        CStringA line; line.Format("%s=%d\n", id, ok);
        output.Write(line, line.GetLength(), &count); output.Flush();
        if (!ok) { passed = false; CheckError(E_FAIL); }
    };
    const auto option = [](const wchar_t* name) {
        wchar_t value[4] = {}; return ::GetEnvironmentVariableW(name, value, _countof(value)) == 1 && value[0] == L'1';
    };
    const bool show = option(L"FBE_NEXT_SHY_MATRIX_SHOW"), dirty = option(L"FBE_NEXT_SHY_MATRIX_DIRTY");
    const bool cross = option(L"FBE_NEXT_SHY_MATRIX_CROSS"), keyboard = option(L"FBE_NEXT_SHY_MATRIX_KEYBOARD");
    const bool containsShy = option(L"FBE_NEXT_SHY_MATRIX_SHY");
    const CString copied = containsShy ? L"пони\u00ADманию" : L"пониманию";
    wchar_t resultPath[MAX_PATH] = {}, targetFile[MAX_PATH] = {};
    try {
        const DWORD resultLength = ::GetEnvironmentVariableW(L"FBE_NEXT_SHY_MATRIX_ARTIFACTS", resultPath, _countof(resultPath));
        require("paths", resultLength > 0 && resultLength < _countof(resultPath));
        ShowWindow(SW_SHOWMAXIMIZED); ShowView(BODY);
        const auto pump = [&] {
            MSG msg = {};
            while (::PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT) CheckError(E_ABORT);
                if (!PreTranslateMessage(&msg)) { ::TranslateMessage(&msg); ::DispatchMessageW(&msg); }
            }
            OnIdle();
        };
        const auto settle = [&] {
            const auto deadline = ::GetTickCount64() + 500;
            do { pump(); ::Sleep(10); } while (::GetTickCount64() < deadline);
        };
        const auto focus = [&] {
            ::SetForegroundWindow(m_hWnd); m_doc->m_body.SetFocus(); settle();
            const HWND focused = ::GetFocus();
            return ::GetForegroundWindow() == m_hWnd && (focused == m_doc->m_body.m_hWnd || ::IsChild(m_doc->m_body.m_hWnd, focused));
        };
        const auto command = [&](UINT id, WORD key) {
            require("route-focus", focus());
            if (keyboard) {
                INPUT input[4] = {};
                for (auto& item : input) item.type = INPUT_KEYBOARD;
                input[0].ki.wVk = VK_CONTROL; input[1].ki.wVk = key;
                input[2].ki.wVk = key; input[2].ki.dwFlags = KEYEVENTF_KEYUP;
                input[3].ki.wVk = VK_CONTROL; input[3].ki.dwFlags = KEYEVENTF_KEYUP;
                require("key-injected", ::SendInput(_countof(input), input, sizeof(INPUT)) == _countof(input));
            } else SendMessage(WM_COMMAND, id, 0);
            settle();
        };
        const auto textRange = [&](const wchar_t* id) {
            MSHTML::IHTMLDocument2Ptr doc(m_doc->m_body.Document());
            MSHTML::IHTMLDocument3Ptr html(doc);
            MSHTML::IHTMLElementPtr element(html->getElementById(id));
            CheckError(element ? S_OK : E_FAIL);
            auto range = MSHTML::IHTMLBodyElementPtr(doc->body)->createTextRange();
            range->moveToElementText(element);
            return range;
        };
        const auto xml = [&] { return _bstr_t(m_doc->CreateDOMForAnalysis()->xml); };
        const auto targetText = [&] {
            MSHTML::IHTMLDocument3Ptr html(m_doc->m_body.Document());
            return CString(static_cast<LPCWSTR>(_bstr_t(MSHTML::IHTMLElementPtr(html->getElementById(L"paste-target"))->innerText)));
        };
        const auto history = [&](bool redo, CString& top) {
            IServiceProviderPtr provider(m_doc->m_body.Document()); CComPtr<IOleUndoManager> manager;
            CheckError(provider->QueryService(SID_SOleUndoManager, IID_IOleUndoManager, reinterpret_cast<void**>(&manager)));
            CComPtr<IEnumOleUndoUnits> units;
            CheckError(redo ? manager->EnumRedoable(&units) : manager->EnumUndoable(&units));
            unsigned count = 0; top.Empty();
            for (;;) {
                CComPtr<IOleUndoUnit> unit;
                const HRESULT hr = units->Next(1, &unit, nullptr);
                if (hr == S_FALSE) break;
                CheckError(hr); CheckError(unit ? S_OK : E_FAIL);
                if (++count == 1) {
                    CLSID clsid = {}; LONG id = 0; CheckError(unit->GetUnitType(&clsid, &id));
                    wchar_t guid[40] = {}; ::StringFromGUID2(clsid, guid, _countof(guid));
                    top.Format(L"%s/%ld", guid, id);
                }
            }
            return count;
        };
        const auto stage = [&](const wchar_t* name, unsigned expectedUndo, unsigned expectedRedo, bool expectedDirty) {
            CString undoTop, redoTop;
            const auto undoCount = history(false, undoTop), redoCount = history(true, redoTop);
            MSHTML::IHTMLDocument2Ptr doc(m_doc->m_body.Document());
            const MSHTML::IHTMLTxtRangePtr current(doc->selection->createRange());
            auto paragraph = textRange(L"paste-target");
            const bool inside = current && current->compareEndPoints(L"StartToStart", paragraph) >= 0 && current->compareEndPoints(L"EndToEnd", paragraph) <= 0;
            long start = -1, end = -1;
            if (inside) {
                auto prefix = paragraph->duplicate(); prefix->setEndPoint(L"EndToStart", current);
                start = SearchDocumentAdapter::ReadSelectionText(prefix).GetLength();
                prefix = paragraph->duplicate(); prefix->setEndPoint(L"EndToEnd", current);
                end = SearchDocumentAdapter::ReadSelectionText(prefix).GetLength();
            }
            const bool canUndo = (m_CmdToolbar.SendMessage(TB_GETSTATE, ID_EDIT_UNDO, 0) & TBSTATE_ENABLED) != 0;
            const bool canRedo = (m_CmdToolbar.SendMessage(TB_GETSTATE, ID_EDIT_REDO, 0) & TBSTATE_ENABLED) != 0;
            CStringA detail; detail.Format("stage=%ls undo=%u redo=%u undo-top=%ls redo-top=%ls dirty=%d caret-start=%ld caret-end=%ld can-undo=%d can-redo=%d\n", name, undoCount, redoCount, undoTop.GetString(), redoTop.GetString(), DocChanged(), start, end, canUndo, canRedo);
            DWORD count = 0; output.Write(detail, detail.GetLength(), &count); output.Flush();
            const auto state = xml();
            const CString path = CString(resultPath) + L"\\" + name + L".fb2";
            const bool saved = m_doc->SaveRecoveryCopy(path);
            require("stage-state", undoCount == expectedUndo && redoCount == expectedRedo && DocChanged() == expectedDirty &&
                canUndo == (undoCount != 0) && canRedo == (redoCount != 0) && inside && saved &&
                xml() == state && history(false, undoTop) == undoCount && history(true, redoTop) == redoCount);
        };
        require("interactive", focus());
        _Settings.SetShowSoftHyphens(show); ApplyConfChanges(false, false); settle();
        require("visibility-mode", _Settings.ShowSoftHyphens() == show);
        {
            auto source = textRange(containsShy ? L"word" : L"word-plain");
            source->collapse(VARIANT_TRUE); source->moveEnd(L"character", containsShy ? 10 : 9);
            source->select();
        }
        const GUID copyIdentity = m_doc->ClipboardIdentity();
        const DWORD sequence = ::GetClipboardSequenceNumber(); command(ID_EDIT_COPY, 'C');
        CString plain;
        CComPtr<IDataObject> object;
        FORMATETC format = { CF_UNICODETEXT, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
        require("real-clipboard", ::GetClipboardSequenceNumber() != sequence && SUCCEEDED(::OleGetClipboard(&object)) && object &&
            SUCCEEDED(object->QueryGetData(&format)) && FbeClipboard::HtmlPasteSanitizer::ReadPlainText(m_hWnd, plain) && plain == copied);
        object.Release();
        if (cross) {
            const GUID sourceIdentity = m_doc->ClipboardIdentity();
            const DWORD len = ::GetEnvironmentVariableW(L"FBE_NEXT_SHY_MATRIX_TARGET", targetFile, _countof(targetFile));
            require("other-document", len && len < _countof(targetFile) && LoadFile(targetFile) == OK &&
                m_doc->ClipboardIdentity() != sourceIdentity);
            ShowView(BODY); settle();
            require("clipboard-after-switch", FbeClipboard::HtmlPasteSanitizer::ReadPlainText(m_hWnd, plain) && plain == copied);
        }
        GUID clipboardOrigin = GUID_NULL;
        require("clipboard-origin", FbeClipboard::HtmlPasteSanitizer::GetInternalCopyOrigin(m_hWnd, clipboardOrigin) &&
            ::IsEqualGUID(clipboardOrigin, copyIdentity) &&
            ((::IsEqualGUID(clipboardOrigin, m_doc->ClipboardIdentity()) != FALSE) != cross));
        require("starting-clean", !DocChanged() && targetText() == L"Начало:");
        if (dirty) {
            auto prior = textRange(L"dirty-target"); prior->collapse(VARIANT_FALSE);
            m_doc->m_body.BeginUndoUnit(L"Prior unsaved edit");
            try { prior->text = L" EDIT"; } catch (...) { m_doc->m_body.EndUndoUnit(); throw; }
            m_doc->m_body.EndUndoUnit(); settle();
        }
        require("prior-dirty", DocChanged() == dirty);
        auto caret = textRange(L"paste-target"); caret->collapse(VARIANT_TRUE); caret->move(L"character", 3); caret->select(); settle();
        CString top; const unsigned undoBefore=history(false, top); const unsigned redoBefore=history(true, top);
        require("prior-history", undoBefore == (dirty ? 1U : 0U) && redoBefore == 0);
        const auto before=xml(); stage(L"before", undoBefore, 0, dirty);
        command(ID_EDIT_PASTE, 'V');
        const auto pasted=xml(); const CString expected = CString(L"Нач") + copied + L"ало:";
        require("paste-exact", pasted != before && targetText() == expected && DocChanged());
        stage(L"pasted", undoBefore + 1, 0, true);
        command(ID_EDIT_UNDO, 'Z');
        require("first-undo-exact", xml() == before && targetText() == L"Начало:" && DocChanged() == dirty);
        stage(L"undo1", undoBefore, 1, dirty);
        command(ID_EDIT_REDO, 'Y');
        require("redo-exact", xml() == pasted && targetText() == expected && DocChanged());
        stage(L"redo", undoBefore + 1, 0, true);
        command(ID_EDIT_UNDO, 'Z');
        // Independent oracle immediately following the second Undo, before Source or any further edit.
        require("second-undo-exact", xml() == before && targetText() == L"Начало:" && DocChanged() == dirty);
        stage(L"undo2", undoBefore, 1, dirty);
    } catch (const _com_error& error) { CStringA line; line.Format("hr=%08lX\n", static_cast<unsigned long>(error.Error())); DWORD count = 0; output.Write(line, line.GetLength(), &count); passed = false; }
    catch (...) { passed = false; }
    const CStringA verdict(passed ? "result=PASS\n" : "result=FAIL\n");
    DWORD count = 0; output.Write(verdict, verdict.GetLength(), &count); output.Close(); ::PostQuitMessage(passed ? 0 : 1); return 0;
}
if (IsFbeTestScenario(L"shy-undo-reopen"))
{
    wchar_t path[MAX_PATH] = {}; const DWORD len = ::GetEnvironmentVariableW(L"FBE_NEXT_SHY_MATRIX_REOPEN", path, _countof(path));
    const auto before = _bstr_t(m_doc->CreateDOMForAnalysis()->xml);
    const bool ok = len && len < _countof(path) && !DocChanged() &&
        m_document_session.Location().storagePath.CompareNoCase(path) == 0 && SaveFile(false) == OK && !DocChanged() &&
        LoadFile(path) == OK && !DocChanged() && _bstr_t(m_doc->CreateDOMForAnalysis()->xml) == before;
    const CStringA report(ok ? "result=PASS\n" : "result=FAIL\n"); DWORD written = 0;
    output.Write(report, report.GetLength(), &written); output.Close(); ::PostQuitMessage(ok ? 0 : 1); return 0;
}




if (IsFbeTestScenario(L"soft-hyphens"))
{
	CStringA report;
	bool passed = true;
	const auto check = [&](LPCSTR name, bool value) {
		report.AppendFormat("%s=%d\n", name, value ? 1 : 0);
		passed = passed && value;
	};
	try {
		ShowWindow(SW_SHOWMAXIMIZED);
		ShowView(BODY);
		SendMessage(WM_ACTIVATEAPP, TRUE, 0);
		auto& body = m_doc->m_body;
		const auto pump = [] {
			MSG message{};
			while (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
				::TranslateMessage(&message);
				::DispatchMessageW(&message);
			}
		};
		pump();
		const auto xml = [&] { return _bstr_t(m_doc->CreateDOMForAnalysis()->xml); };
		const auto before = xml();
		MSHTML::IHTMLDocument2Ptr document(body.Document());
		MSHTML::IHTMLDocument3Ptr html(document);
		MSHTML::IHTMLBodyElementPtr documentBody(document->body);
		const auto expectedVisible = [&] {
			// Independently measure every paragraph of the small fixture. Unlike
			// the production path, this does not use viewport hit testing to choose blocks.
			const MSHTML::IHTMLElement2Ptr viewport(html->documentElement);
			const auto paragraphs = MSHTML::IHTMLElement2Ptr(html->getElementById(L"fbw_body"))->getElementsByTagName(L"P");
			std::size_t visible = 0;
			for (long index = 0; index < paragraphs->length; ++index) {
				auto range = documentBody->createTextRange();
				range->moveToElementText(MSHTML::IHTMLElementPtr(paragraphs->item(index)));
				const auto end = range->duplicate();
				while (range->findText(L"\u00AD", 0, 0) == VARIANT_TRUE) {
					auto start = range->duplicate(), finish = range->duplicate();
					start->collapse(VARIANT_TRUE); finish->collapse(VARIANT_FALSE);
					const auto a = MSHTML::IHTMLTextRangeMetrics2Ptr(start)->getBoundingClientRect();
					const auto b = MSHTML::IHTMLTextRangeMetrics2Ptr(finish)->getBoundingClientRect();
					const auto rect = MSHTML::IHTMLTextRangeMetrics2Ptr(range)->getBoundingClientRect();
					if (_bstr_t(range->text) == _bstr_t(L"\u00AD") && a && b && rect &&
						(rect->left == rect->right || (a->left == b->left && a->top == b->top)) &&
						a->top >= 0 && a->top < viewport->clientHeight && a->left > 0 && a->left < viewport->clientWidth)
						++visible;
					if (range->compareEndPoints(L"StartToEnd", range) == 0 || range->compareEndPoints(L"EndToEnd", end) >= 0) break;
					range->collapse(VARIANT_FALSE);
					range->setEndPoint(L"EndToEnd", end);
				}
			}
			return visible;
		};
		const auto aligned = [&] { return body.VisibleSoftHyphenMarkerCountForTest() == expectedVisible(); };
		auto selection = documentBody->createTextRange();
		selection->moveToElementText(html->getElementById(L"word"));
		selection->collapse(VARIANT_TRUE);
		selection->moveEnd(L"character", 10);
		selection->select();
		pump();
		const auto version = body.GetVersionNumber();
		const bool restart = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_SHY_RESTART", nullptr, 0) != 0;
		if (restart) check("persisted-on", _Settings.ShowSoftHyphens());
		else check("default-off", !_Settings.ShowSoftHyphens() && body.VisibleSoftHyphenMarkerCountForTest() == 0);
		wchar_t captureDirectory[MAX_PATH] = {};
		const DWORD captureLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_SHY_CAPTURE_DIR", captureDirectory, _countof(captureDirectory));
		const bool capture = !restart && captureLength > 0 && captureLength < _countof(captureDirectory);
		if (capture) check("screenshot-off", body.CaptureSoftHyphenViewForTest(CString(captureDirectory) + L"\\shy-off.png"));
		_Settings.SetShowSoftHyphens(true);
		ApplyConfChanges(false, false);
		pump();
		const auto count = body.VisibleSoftHyphenMarkerCountForTest();
		report.AppendFormat("visible=%Iu\nexpected-visible=%Iu\n", count, expectedVisible());
		check("visible-real-shy", count > 0 && count <= 10 && aligned());
		for (LPCWSTR id : {L"alone", L"trailing", L"leading"}) {
			auto edge = documentBody->createTextRange();
			edge->moveToElementText(html->getElementById(id));
			const auto initial = edge->duplicate();
			const bool found = edge->findText(L"\u00AD", 0, 0) == VARIANT_TRUE;
			if (found) {
				const auto rect = MSHTML::IHTMLTextRangeMetrics2Ptr(edge)->getBoundingClientRect();
				auto start = edge->duplicate(), finish = edge->duplicate();
				start->collapse(VARIANT_TRUE); finish->collapse(VARIANT_FALSE);
				const auto a = MSHTML::IHTMLTextRangeMetrics2Ptr(start)->getBoundingClientRect();
				const auto b = MSHTML::IHTMLTextRangeMetrics2Ptr(finish)->getBoundingClientRect();
				report.AppendFormat("edge-%ls: range=%ld,%ld,%ld,%ld start=%ld,%ld,%ld,%ld end=%ld,%ld,%ld,%ld text=%u endCmp=%ld\n", id,
					rect->left, rect->top, rect->right, rect->bottom, a->left, a->top, a->right, a->bottom,
					b->left, b->top, b->right, b->bottom, _bstr_t(edge->text).length(), edge->compareEndPoints(L"EndToEnd", initial));
			} else report.AppendFormat("edge-%ls: not-found\n", id);
		}
		if (capture) check("screenshot-on", body.CaptureSoftHyphenViewForTest(CString(captureDirectory) + L"\\shy-on.png"));
		check("preserve-document", xml() == before && body.GetVersionNumber() == version && !DocChanged());
		const MSHTML::IHTMLTxtRangePtr current(document->selection->createRange());
		check("selection-preserved", current && current->compareEndPoints(L"StartToStart", selection) == 0 &&
			current->compareEndPoints(L"EndToEnd", selection) == 0 &&
			SearchDocumentAdapter::ReadSelectionText(current) == L"пони\u00ADманию");
		if (!m_Speller) {
			m_Speller = new CSpeller(U::GetProgDir() + L"Dict\\");
			m_Speller->SetFrame(m_hWnd);
			m_Speller->AttachDocument(body.Document());
		}
		m_Speller->SetEnabled(true);
		m_Speller->SetDocumentLanguage();
		const auto known = m_Speller->CheckWord(L"пониманию");
		const auto unknown = m_Speller->CheckWord(L"фывазщук");
		check("known-with-shy", known == SPELL_OK && m_Speller->CheckWord(L"пони\u00ADманию") == known);
		check("unknown-with-shy", unknown == SPELL_MISSPELL && m_Speller->CheckWord(L"фыва\u00ADзщук") == unknown);
		check("leading-shy-and-standalone", m_Speller->CheckWord(L"\u00ADпониманию") == known &&
			m_Speller->CheckWord(L"\u00AD") == SPELL_OK);
		const auto knownElement = html->getElementById(L"word");
		const auto unknownElement = html->getElementById(L"unknown-shy");
		const auto plainElement = html->getElementById(L"unknown-plain");
		const long knownId = MSHTML::IHTMLUniqueNamePtr(knownElement)->uniqueNumber;
		const long unknownId = MSHTML::IHTMLUniqueNamePtr(unknownElement)->uniqueNumber;
		const long plainId = MSHTML::IHTMLUniqueNamePtr(plainElement)->uniqueNumber;
		m_Speller->ClearAllMarks();
		m_Speller->CheckElement(knownElement, knownId);
		m_Speller->CheckElement(unknownElement, unknownId);
		m_Speller->CheckElement(plainElement, plainId);
		check("known-not-underlined", m_Speller->GetTestHighlightCount(knownId) == 0);
		check("unknown-underlined-whole", m_Speller->TestHighlightedWords(unknownId, L"фыва\u00ADзщук") == 1 &&
			m_Speller->TestHighlightedWords(plainId, L"фывазщук") == 1);
		selection->moveToElementText(unknownElement);
		selection->collapse(VARIANT_TRUE);
		selection->move(L"character", 2);
		selection->select();
		CMenu menu;
		menu.CreatePopupMenu();
		m_Speller->AppendSpellMenu(menu);
		check("spelling-popup-commands", menu.GetMenuState(IDC_SPELL_ADD2DICT, MF_BYCOMMAND) != static_cast<UINT>(-1) &&
			menu.GetMenuState(IDC_SPELL_IGNOREALL, MF_BYCOMMAND) != static_cast<UINT>(-1));
		const auto dictionaryPath = U::GetUserDataFile(_Settings.GetCustomDict(), body.m_file_path);
		m_Speller->SetCustomDictionary(dictionaryPath, _Settings.GetCustomDictCodepage());
		const auto dictionaryShy = html->getElementById(L"dictionary-shy");
		const auto dictionaryPlain = html->getElementById(L"dictionary-plain");
		const auto selectWord = [&](const MSHTML::IHTMLElementPtr& element) {
			body.SetFocus();
			selection->moveToElementText(element);
			selection->collapse(VARIANT_TRUE);
			selection->move(L"character", 2);
			selection->select();
			pump();
		};
		const auto dictionaryAccepted = [&] {
			return m_Speller->CheckWord(L"шзфвплщ") == SPELL_OK &&
				m_Speller->CheckWord(L"шзфв\u00ADплщ") == SPELL_OK;
		};
		if (restart) {
			check("dictionary-persisted-both-forms", dictionaryAccepted());
			check("ignore-session-ended", m_Speller->CheckWord(L"фывазщук") == SPELL_MISSPELL &&
				m_Speller->CheckWord(L"фыва\u00ADзщук") == SPELL_MISSPELL);
			selectWord(plainElement);
		} else {
			check("dictionary-initially-unknown", m_Speller->CheckWord(L"шзфвплщ") == SPELL_MISSPELL &&
				m_Speller->CheckWord(L"шзфв\u00ADплщ") == SPELL_MISSPELL);
			selectWord(dictionaryShy);
			SendMessage(WM_COMMAND, IDC_SPELL_ADD2DICT, 0);
			pump();
			check("dictionary-command-both-forms", dictionaryAccepted());
			selectWord(dictionaryPlain);
			SendMessage(WM_COMMAND, IDC_SPELL_ADD2DICT, 0);
			pump();
			selectWord(unknownElement);
		}
		SendMessage(WM_COMMAND, IDC_SPELL_IGNOREALL, 0);
		pump();
		check("ignore-command-both-forms", m_Speller->CheckWord(L"фывазщук") == SPELL_OK &&
			m_Speller->CheckWord(L"фыва\u00ADзщук") == SPELL_OK);
		check("dictionary-and-ignore-preserve-book", xml() == before && aligned());
		body.m_fo.pattern = L"\u00AD";
		body.m_fo.flags = 0;
		body.m_fo.fRegexp = false;
		body.m_fo.scope = AU::Search::SearchScope::WholeDocument;
		check("search-real-symbol", body.DoFindAll(true) && body.FindResultCount() == 10);
		body.ClearSearchHighlights();
		const auto replaceWord = [&](LPCWSTR pattern, LPCWSTR replacement) {
			body.m_fo.pattern = pattern;
			body.m_fo.replacement = replacement;
			if (!body.DoFindAll(true) || body.FindResultCount() != 1 || !body.SelectFindResult(0)) return false;
			MSHTML::IHTMLTxtRangePtr replaced;
			body.DoReplace(replaced);
			pump();
			OnIdle();
			pump();
			body.ClearSearchHighlights();
			return aligned();
		};
		check("replace-deletes-shy", replaceWord(L"пони\u00ADманию пониманию", L"пониманию пониманию") &&
			_bstr_t(knownElement->innerText) == _bstr_t(L"пониманию пониманию"));
		check("replace-inserts-shy", replaceWord(L"пониманию пониманию", L"пони\u00ADманию пониманию") && xml() == before);
		// These are actual edits, so establish a fresh save point after restoring the document.
		m_doc->MarkSavePoint();
		m_doc->MarkDocCP();
		_Settings.SetInterfaceTheme(INTERFACE_THEME_DARK);
		ApplyConfChanges(true, false);
		pump();
		check("dark-theme", aligned() && expectedVisible() > 0);
		_Settings.SetInterfaceTheme(INTERFACE_THEME_LIGHT);
		ApplyConfChanges(true, false);
		pump();
		check("light-theme", aligned() && expectedVisible() > 0);
		const UINT actualDpi = GetWindowDpi(m_hWnd);
		for (const UINT dpi : {96U, 120U, 144U, 192U}) {
			SendMessage(WM_DPICHANGED, MAKEWPARAM(dpi, dpi), 0);
			pump();
			CStringA label;
			label.Format("dpi-layout-%u", dpi);
			check(label, m_current_dpi == dpi && aligned() && expectedVisible() > 0);
		}
		SendMessage(WM_DPICHANGED, MAKEWPARAM(actualDpi, actualDpi), 0);
		pump();
		check("dpi-restored", aligned() && expectedVisible() > 0);
		// Temporarily change only MSHTML's runtime style (not the FB2 markup)
		// so the user's word actually wraps at its discretionary hyphen.
		const MSHTML::IHTMLElement2Ptr wordLayout(knownElement);
		const auto runtimeStyle = wordLayout->runtimeStyle;
		const _variant_t originalWidth = runtimeStyle->width;
		auto shy = documentBody->createTextRange();
		shy->moveToElementText(knownElement);
		CheckError(shy->findText(L"\u00AD", 0, 0) == VARIANT_TRUE ? S_OK : E_FAIL);
		const auto normal = MSHTML::IHTMLTextRangeMetrics2Ptr(shy)->getBoundingClientRect();
		const auto paragraph = wordLayout->getBoundingClientRect();
		const auto beforeWrap = expectedVisible();
		bool nativeWrap = false;
		for (long extra = 2; extra <= 42 && !nativeWrap; extra += 2) {
			CString wrapWidth;
			wrapWidth.Format(L"%ldpx", normal->left - paragraph->left + extra);
			runtimeStyle->width = _variant_t(wrapWidth.GetString());
			body.QueueNbspMarkerRefresh();
			pump();
			shy->moveToElementText(knownElement);
			if (shy->findText(L"\u00AD", 0, 0) != VARIANT_TRUE) continue;
			const auto wrapped = MSHTML::IHTMLTextRangeMetrics2Ptr(shy)->getBoundingClientRect();
			auto start = shy->duplicate(), finish = shy->duplicate();
			start->collapse(VARIANT_TRUE); finish->collapse(VARIANT_FALSE);
			const auto a = MSHTML::IHTMLTextRangeMetrics2Ptr(start)->getBoundingClientRect();
			const auto b = MSHTML::IHTMLTextRangeMetrics2Ptr(finish)->getBoundingClientRect();
			if (wrapped && a && b && wrapped->right > wrapped->left && (a->left != b->left || a->top != b->top)) {
				report.AppendFormat("wrapped-width=%ld; native-width=%ld; expected=%Iu\n", normal->left - paragraph->left + extra, wrapped->right - wrapped->left, expectedVisible());
				nativeWrap = aligned() && expectedVisible() < beforeWrap;
			}
		}
		check("native-wrap-no-double-marker", nativeWrap);
		runtimeStyle->width = originalWidth;
		body.QueueNbspMarkerRefresh();
		pump();
		check("unwrap-restores-marker", aligned() && expectedVisible() == beforeWrap && xml() == before);
		RECT frameBounds = {};
		GetWindowRect(&frameBounds);
		ShowWindow(SW_RESTORE);
		SetWindowPos(nullptr, 0, 0, (frameBounds.right - frameBounds.left) * 3 / 4,
			(frameBounds.bottom - frameBounds.top) / 2, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
		pump();
		check("resize-markers", aligned() && expectedVisible() > 0);
		const MSHTML::IHTMLElement2Ptr scrollViewport(html->documentElement);
		const MSHTML::IHTMLElement2Ptr bookRoot(html->getElementById(L"fbw_body"));
		const auto bookRuntimeStyle = bookRoot->runtimeStyle;
		const _variant_t originalHeight = bookRuntimeStyle->height;
		// Guarantee overflow even on a large desktop without modifying book markup.
		CString tallBook;
		tallBook.Format(L"%ldpx", scrollViewport->clientHeight * 2);
		bookRuntimeStyle->height = _variant_t(tallBook.GetString());
		body.QueueNbspMarkerRefresh();
		pump();
		const long scrollMax = scrollViewport->scrollHeight - scrollViewport->clientHeight;
		if (scrollMax > 0) {
			scrollViewport->scrollTop = (std::min)(scrollMax, scrollViewport->clientHeight / 3);
			body.QueueNbspMarkerRefresh();
			pump();
			check("scroll-cache-forward", scrollViewport->scrollTop > 0 && aligned());
			scrollViewport->scrollTop = 0;
			body.QueueNbspMarkerRefresh();
			pump();
			check("scroll-cache-return", aligned() && expectedVisible() > 0);
		} else check("scroll-cache-overflow", false);
		bookRuntimeStyle->height = originalHeight;
		body.QueueNbspMarkerRefresh();
		pump();
		ShowWindow(SW_MAXIMIZE);
		pump();
		check("resize-restored", aligned() && expectedVisible() > 0);
		CheckError(document->parentWindow->execScript(L"if(document.getElementById('word').firstChild.nodeValue.charCodeAt(4) !== 173) throw new Error('SHY');", L"JScript"));
		check("script-sees-shy", true);
		if (::GetEnvironmentVariableW(L"FBE_NEXT_TEST_SHY_CLIPBOARD", nullptr, 0)) {
			body.SetFocus();
			selection->moveToElementText(knownElement);
			selection->collapse(VARIANT_TRUE);
			selection->moveEnd(L"character", 10);
			selection->select();
			BOOL handled = FALSE;
			body.OnCopy(0, ID_EDIT_COPY, nullptr, handled);
			CString plain;
			check("clipboard-original-shy", FbeClipboard::HtmlPasteSanitizer::ReadPlainText(m_hWnd, plain) && plain == L"пони\u00ADманию");
			const auto target = html->getElementById(L"paste-target");
			selection->moveToElementText(target);
			selection->collapse(VARIANT_TRUE);
			selection->move(L"character", 3);
			selection->select();
			m_doc->MarkSavePoint();
			m_doc->MarkDocCP();
			body.OnPaste(0, ID_EDIT_PASTE, nullptr, handled);
			pump();
			OnIdle();
			pump();
			const auto pasted = xml();
			check("paste-original-shy", CString(static_cast<LPCWSTR>(_bstr_t(target->innerText))).Find(L"пони\u00ADманию") >= 0 &&
				aligned());
			CheckError(static_cast<HRESULT>(body.OnUndo(0, ID_EDIT_UNDO, nullptr, handled)));
			pump();
			OnIdle();
			pump();
			check("undo-shy-paste", xml() == before && aligned());
			CheckError(static_cast<HRESULT>(body.ExecCommand(IDM_REDO)));
			pump();
			check("redo-shy-paste", xml() == pasted && aligned());
			CheckError(static_cast<HRESULT>(body.OnUndo(0, ID_EDIT_UNDO, nullptr, handled)));
			pump();
			OnIdle();
			pump();
			check("second-undo-shy-paste", xml() == before && aligned() && !DocChanged());
		}
		ShowView(SOURCE);
		pump();
		check("source-hidden", body.VisibleSoftHyphenMarkerCountForTest() == 0);
		ShowView(BODY);
		pump();
		check("body-restored", aligned() && xml() == before);
		_Settings.SetShowSoftHyphens(false);
		ApplyConfChanges(false, false);
		pump();
		check("toggle-off", body.VisibleSoftHyphenMarkerCountForTest() == 0 && xml() == before && !DocChanged());
		wchar_t saved[MAX_PATH] = {};
		const DWORD savedLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_SHY_SAVE_FILE", saved, _countof(saved));
		if (savedLength && savedLength < _countof(saved)) check("save-roundtrip", m_doc->Save(saved));
		CSettings defaults;
		defaults.SetDefaults();
		check("new-profile-default-off", !defaults.ShowSoftHyphens());
		defaults.SetShowSoftHyphens(true);
		defaults.SetDefaults();
		check("reset-default-off", !defaults.ShowSoftHyphens());
		_Settings.SetShowSoftHyphens(!restart);
		_Settings.Save();
	} catch (const _com_error& error) {
		report.AppendFormat("HRESULT=%08lX\n", static_cast<unsigned long>(error.Error()));
		passed = false;
	}
	report.Append(passed ? "result=PASS\n" : "result=FAIL\n");
	DWORD written = 0;
	output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
	output.Close();
	::PostQuitMessage(passed ? 0 : 1);
	return 0;
}

if (IsFbeTestScenario(L"nbsp-script-compatibility"))
{
	CStringA report;
	bool passed = true;
	const auto check = [&](LPCSTR name, bool value) {
		report.AppendFormat("%s=%d\n", name, value ? 1 : 0);
		passed = passed && value;
	};
	try {
		wchar_t saved[MAX_PATH] = {};
		if (!::GetEnvironmentVariableW(L"FBE_NEXT_TEST_NBSP_OUTPUT", saved, _countof(saved))) CheckError(E_INVALIDARG);
		ShowWindow(SW_SHOW);
		ShowView(BODY);
		auto& body = m_doc->m_body;
		MSHTML::IHTMLDocument2Ptr document(body.Document());
		body.SetFocus();
		const auto pump = [] {
			MSG message{};
			while (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
				::TranslateMessage(&message);
				::DispatchMessageW(&message);
			}
		};
		pump();
		const auto read = [&] {
			MSHTML::IHTMLElementPtr root(MSHTML::IHTMLDocument3Ptr(m_doc->m_body.Document())->getElementById(L"fbw_body"));
			return CString(static_cast<LPCWSTR>(_bstr_t(root->innerHTML)));
		};
		const auto xml = [&] { return CString(static_cast<LPCWSTR>(_bstr_t(m_doc->CreateDOMForAnalysis()->xml))); };
		const auto before = read();
		wchar_t builtin[MAX_PATH] = {}, kind[16] = {};
		const bool bundled = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_NBSP_BUILTIN", builtin, _countof(builtin)) != 0;
		if (bundled) {
			::GetEnvironmentVariableW(L"FBE_NEXT_TEST_NBSP_BUILTIN_KIND", kind, _countof(kind));
			CheckError(document->parentWindow->execScript(
				L"window.MsgBox=function(){}; window.alert=function(){};"
				L"window.confirm=function(){return false;}; window.AskYesNo=window.confirm;"
				L"window.InputBox=function(message,value,result){result.$=value;return 1;};", L"JScript"));
			MSHTML::IHTMLDocument3Ptr html(document);
			MSHTML::IHTMLBodyElementPtr documentBody(document->body);
			auto selection = documentBody->createTextRange();
			selection->moveToElementText(html->getElementById(L"script-builtin"));
			selection->collapse(VARIANT_TRUE);
			if (wcscmp(kind, L"poem") == 0) {
				selection->move(L"character", 1);
				auto end = documentBody->createTextRange();
				end->moveToElementText(html->getElementById(L"script-poem-end"));
				end->collapse(VARIANT_TRUE);
				end->move(L"character", 2);
				selection->setEndPoint(L"EndToEnd", end);
			}
			selection->select();
			pump();
			check("bundled-script-executed", SUCCEEDED(m_doc->RunScript(builtin, true)));
			pump();
			const auto serialized = xml();
			const auto expected = wcscmp(kind, L"poem") == 0 ? L">\u00A0\u00A0\u00A0\u00A0Next</v>" :
				wcscmp(kind, L"number") == 0 ? L"10\u00A0000\u00A0000\u00A0000" :
				wcscmp(kind, L"name") == 0 ? L"\u0418.\u00A0\u041E.\u00A0\u0418\u0432\u0430\u043D\u043E\u0432" :
				L"1.\u00A0\u041F\u0443\u043D\u043A\u0442";
			check("bundled-script-expected-output", serialized.Find(expected) >= 0);
			check("bundled-script-literal-symbols", serialized.Find(L"Symbols \u25A1\u25AA\u25AB\u25E6") >= 0 &&
				read().Find(L"data-fbe-nbsp") < 0);
			check("bundled-script-save", m_doc->Save(saved));
		} else {
		const auto run = [&] {
			CheckError(document->parentWindow->execScript(LR"JS(
(function () {
    var api = window.external;
    var nbsp = api.GetNBSP();
    if (nbsp.length !== 1 || nbsp.charCodeAt(0) !== 160) throw new Error("GetNBSP is not logical");
    var create = document.getElementById("script-create");
    var html = document.getElementById("script-html");
    var inner = document.getElementById("script-inner");
    var paste = document.getElementById("script-paste");
    var regexp = document.getElementById("script-regexp");
    if (create.firstChild && create.firstChild.nodeValue === "Create" + nbsp + "tag") return;
    api.BeginUndoUnit(document, "Script NBSP");
    try {
        create.innerHTML = "";
        create.appendChild(document.createTextNode("Create" + nbsp + "tag"));
        html.innerHTML = "Html" + (nbsp.charCodeAt(0) === 160 ? "&nbsp;" : nbsp) + "<EM>tag</EM>";
        inner.innerText = "Inner" + nbsp + "tag";
        var range = document.body.createTextRange();
        range.moveToElementText(paste);
        range.collapse(true);
        range.move("character", 5);
        range.pasteHTML("&nbsp;<STRONG>tag</STRONG>");
        regexp.innerHTML = regexp.innerHTML.replace(/&nbsp;<strong>old<\/strong>/i, "&nbsp;<STRONG>tag</STRONG>");
    } finally { api.EndUndoUnit(document); }
})();
)JS", L"JScript"));
		};
		body.m_fo.pattern = L"Create tag";
		body.m_fo.flags = 0;
		body.m_fo.fRegexp = false;
		body.m_fo.scope = AU::Search::SearchScope::WholeDocument;
		check("script-search-before", body.DoFindAll(true) && body.FindResultCount() == 0);
		run();
		pump();
		check("script-search-after", body.DoFindAll(true) && body.FindResultCount() == 1);
		const auto after = read();
		const auto logical = xml();
		check("script-logical-and-formatting", logical.Find(L"Create\u00A0tag") >= 0 &&
			logical.Find(L"Html\u00A0<emphasis>tag</emphasis>") >= 0 && logical.Find(L"Inner\u00A0tag") >= 0 &&
			logical.Find(L"Paste\u00A0<strong>tag</strong>suffix") >= 0 && logical.Find(L"Regex\u00A0<strong>tag</strong>") >= 0 &&
			logical.Find(L"Symbols \u25A1\u25AA\u25AB\u25E6") >= 0 && after.Find(L"data-fbe-nbsp") < 0);
		run();
		pump();
		check("script-repeat", after == read() && logical == xml());
		body.SetFocus();
		SendMessage(WM_COMMAND, ID_EDIT_UNDO, 0);
		pump();
		check("script-undo", read() == before);
		check("script-search-after-undo", body.DoFindAll(true) && body.FindResultCount() == 0);
		SendMessage(WM_COMMAND, ID_EDIT_REDO, 0);
		pump();
		check("script-redo", read() == after && xml() == logical);
		ShowView(SOURCE);
		const bool source = IsSourceActive();
		ShowView(BODY);
		check("script-source-roundtrip", source && !IsSourceActive() && xml() == logical);
		check("script-save-reopen", m_doc->Save(saved) && LoadFile(saved) == OK && xml() == logical);
		}
	}
	catch (const _com_error& error) {
		report.AppendFormat("HRESULT=%08lX\n", static_cast<unsigned long>(error.Error()));
		passed = false;
	}
	report.Append(passed ? "result=PASS\n" : "result=FAIL\n");
	DWORD written = 0;
	output.Write(report, static_cast<DWORD>(report.GetLength()), &written);
	output.Close();
	::PostQuitMessage(passed ? 0 : 1);
	return 0;
}

if (IsFbeTestScenario(L"search-typographic-spaces"))
{
	bool passed = true;
	const auto write = [&](const CStringA& line) {
		DWORD written = 0;
		output.Write(line, static_cast<DWORD>(line.GetLength()), &written);
	};
	const auto check = [&](LPCSTR name, bool value) {
		CStringA line;
		line.Format("%s=%d\n", name, value ? 1 : 0);
		write(line);
		passed = passed && value;
	};
	const auto pump = [] {
		const auto deadline = ::GetTickCount64() + 85;
		while (::GetTickCount64() < deadline) {
			MSG message{};
			while (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
				::TranslateMessage(&message);
				::DispatchMessageW(&message);
			}
			::Sleep(1);
		}
	};
	try {
		ShowWindow(SW_SHOW);
		ShowView(BODY);
		auto& body = m_doc->m_body;
		body.SetFocus();
		pump();
		auto& options = body.m_fo;
		const auto count = [&](LPCWSTR pattern, int flags = 0, bool regex = false, bool ucp = false,
			AU::Search::SearchScope scope = AU::Search::SearchScope::WholeDocument) {
			options.pattern = pattern;
			options.flags = flags;
			options.fRegexp = regex;
			options.unicodeProperties = ucp;
			options.scope = scope;
			body.ResetSearchScope();
			CString error;
			if (!body.DoFindAll(false, &error)) {
				CStringA line;
				line.Format("find-error=%ls\n", static_cast<LPCWSTR>(error));
				write(line);
				return static_cast<size_t>(-1);
			}
			return body.FindResultCount();
		};
		const auto checkRepeatAndCache = [&](size_t expected) {
			const auto pressF3 = [&](bool shifted) {
				BYTE saved[256] = {}, keys[256] = {};
				if (!::GetKeyboardState(saved)) return false;
				keys[VK_SHIFT] = shifted ? 0x80 : 0;
				if (!::SetKeyboardState(keys)) return false;
				struct RestoreKeys {
					BYTE* state;
					~RestoreKeys() { ::SetKeyboardState(state); }
				} restore{saved};
				MSG event = {};
				event.hwnd = ::GetFocus();
				event.message = WM_KEYDOWN;
				event.wParam = VK_F3;
				event.lParam = 1;
				return PreTranslateMessage(&event) != FALSE;
			};
			const bool first = body.SelectFindResult(0);
			check("f3", first && pressF3(false) &&
				body.m_design_search.Coordinator().GetSelectedResultIndex() == 1);
			check("shift-f3", pressF3(true) &&
				body.m_design_search.Coordinator().GetSelectedResultIndex() == 0 &&
				(options.flags & CFBEView::FRF_REVERSE) == 0);
			const auto builds = body.SearchSnapshotBuildCountForTest();
			const auto scans = body.m_design_search.Coordinator().GetSearchQueryRunCountForTest();
			for (int index = 0; index < 6; ++index) {
				options.flags = index % 2 ? CFBEView::FRF_REVERSE : 0;
				check("repeat", body.DoSearch(true));
			}
			check("find-all-reused", body.DoFindAll(true) && body.DoFindAll(true) &&
				body.FindResultCount() == expected &&
				body.m_design_search.Coordinator().GetSearchQueryRunCountForTest() == scans);
			check("cache-reuse", body.SearchSnapshotBuildCountForTest() == builds &&
				body.m_design_search.Coordinator().GetSearchQueryRunCountForTest() == scans);
		};
		wchar_t saved[MAX_PATH] = {};
		const DWORD saveLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_SEARCH_SAVE_FILE", saved, _countof(saved));
		if (saveLength >= _countof(saved)) CheckError(E_INVALIDARG);
		if (saveLength) {
			CStringA mode;
			mode.Format("semantic-marker=%04X\n", static_cast<unsigned>(_Settings.GetNBSPChar().GetString()[0]));
			write(mode);
			const auto snapshot = m_doc->CreateDOMForAnalysis();
			const auto before = _bstr_t(snapshot->xml);
			check("semantic-section-comment-snapshot", wcsstr(static_cast<LPCWSTR>(before), L"<!-- section comment -->") != nullptr);
			const auto generation = body.SearchDocumentGeneration();
			check("semantic-read-only", count(L"Pair x") == 3 && body.SelectFindResult(1) &&
				generation == body.SearchDocumentGeneration() && !DocChanged() && !HasNbspDisplayHistory() &&
				before == _bstr_t(m_doc->CreateDOMForAnalysis()->xml));
			check("semantic-save", m_doc->Save(saved));
		} else if (::GetEnvironmentVariableW(L"FBE_NEXT_TEST_NBSP_VIEWPORT", nullptr, 0)) {
			const auto xml = [&] { return _bstr_t(m_doc->CreateDOMForAnalysis()->xml); };
			const auto baseline = xml();
			_Settings.SetNBSPChar(L"\u25A1");
			ApplyConfChanges(false, false);
			SendMessage(WM_ACTIVATEAPP, TRUE, 0);
			pump();
			const auto scrollTo = [&](LPCWSTR id) {
				MSHTML::IHTMLDocument3Ptr html(body.Document());
				auto element = html->getElementById(id);
				MSHTML::IHTMLElement2Ptr viewport(html->documentElement);
				const auto box = MSHTML::IHTMLElement2Ptr(element)->getBoundingClientRect();
				viewport->scrollTop = (std::max)(0L, viewport->scrollTop + box->top - viewport->clientHeight / 4);
			};
			const auto markerAt = [&](LPCWSTR id, bool diagnostic = true) {
				MSHTML::IHTMLDocument3Ptr html(body.Document());
				MSHTML::IHTMLElement2Ptr viewport(html->documentElement);
				auto range = MSHTML::IHTMLBodyElementPtr(body.Document()->body)->createTextRange();
				range->moveToElementText(html->getElementById(id));
				range->collapse(VARIANT_TRUE);
				if (range->move(L"character", 1) != 1 || range->moveEnd(L"character", 1) != 1)
					return false;
				const auto box = MSHTML::IHTMLTextRangeMetrics2Ptr(range)->getBoundingClientRect();
				RECT client = {};
				body.GetClientRect(&client);
				const auto x = [&](long css) { return FBESearchViewport::ScaleToViewport(css, viewport->clientWidth, client.right); };
				const auto y = [&](long css) { return FBESearchViewport::ScaleToViewport(css, viewport->clientHeight, client.bottom); };
				if (!box) return false;
				const RECT expected{x(box->left), y(box->top), x(box->right), y(box->bottom)};
				const auto slots = body.VisibleNbspMarkerRectsForTest();
				bool found = false;
				RECT nearest = {};
				long distance = LONG_MAX;
				for (const RECT& slot : slots) {
					const long delta = std::abs(slot.top - expected.top) + std::abs(slot.left - expected.left);
					if (delta < distance) { distance = delta; nearest = slot; }
					if (::EqualRect(&slot, &expected)) found = true;
				}
				if (!found && diagnostic) {
					CStringA line;
					line.Format("marker-%ls expected=%ld,%ld,%ld,%ld nearest=%ld,%ld,%ld,%ld visible=%Iu\n", id,
						expected.left, expected.top, expected.right, expected.bottom,
						nearest.left, nearest.top, nearest.right, nearest.bottom, slots.size());
					write(line);
				}
				return found;
			};
			scrollTo(L"top");
			pump();
			check("viewport-top-aligned", markerAt(L"top"));
			const auto start = ::GetTickCount64();
			for (int step = 0; step < 20; ++step) scrollTo(step % 2 ? L"long" : L"top");
			scrollTo(L"bottom");
			pump();
			CStringA elapsed;
			elapsed.Format("scroll-burst-settled-ms=%I64u\n", ::GetTickCount64() - start);
			write(elapsed);
			check("viewport-scroll-aligned", markerAt(L"bottom") && !markerAt(L"top", false));
			scrollTo(L"long");
			pump();
			check("viewport-long-paragraph", body.VisibleNbspMarkerCountForTest() > 5);
			_Settings.SetFontSize(_Settings.GetFontSize() + 6);
			ApplyConfChanges(true, false);
			scrollTo(L"top");
			pump();
			check("viewport-text-size", markerAt(L"top"));
			RECT bounds = {};
			GetWindowRect(&bounds);
			SetWindowPos(nullptr, 0, 0, (bounds.right - bounds.left) * 3 / 4, bounds.bottom - bounds.top,
				SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
			pump();
			check("viewport-resize", markerAt(L"top"));
			ShowWindow(SW_MAXIMIZE);
			pump();
			check("viewport-maximized", markerAt(L"top"));
			_Settings.SetInterfaceTheme(INTERFACE_THEME_DARK);
			ApplyConfChanges(true, false);
			pump();
			check("viewport-dark", ThemeManager::IsDark() && markerAt(L"top"));
			_Settings.SetInterfaceTheme(INTERFACE_THEME_LIGHT);
			ApplyConfChanges(true, false);
			pump();
			check("viewport-light", !ThemeManager::IsDark() && markerAt(L"top"));
			check("viewport-find-highlight", count(L"A start") == 1 && body.SelectFindResult(0) &&
				SearchDocumentAdapter::ReadSelectionText(MSHTML::IHTMLTxtRangePtr(body.Document()->selection->createRange())) == L"A\u00A0start");
			pump();
			check("viewport-selection-marker", markerAt(L"top"));
			ShowView(SOURCE);
			pump();
			check("viewport-source-hidden", body.VisibleNbspMarkerCountForTest() == 0);
			ShowView(DESC);
			pump();
			check("viewport-description-hidden", body.VisibleNbspMarkerCountForTest() == 0);
			ShowView(BODY);
			pump();
			scrollTo(L"top");
			pump();
			check("viewport-body-restored", markerAt(L"top"));
			SendMessage(WM_ACTIVATEAPP, FALSE, 0);
			pump();
			check("viewport-deactivated", body.VisibleNbspMarkerCountForTest() == 0);
			SendMessage(WM_ACTIVATEAPP, TRUE, 0);
			pump();
			check("viewport-reactivated", markerAt(L"top"));
			const UINT actualDpi = GetWindowDpi(m_hWnd);
			for (const UINT dpi : {96U, 120U, 144U, 192U}) {
				SendMessage(WM_DPICHANGED, MAKEWPARAM(dpi, dpi), 0);
				scrollTo(L"top");
				pump();
				CStringA label;
				label.Format("viewport-dpi-layout-%u", dpi);
				check(label, m_current_dpi == dpi && markerAt(L"top"));
			}
			SendMessage(WM_DPICHANGED, MAKEWPARAM(actualDpi, actualDpi), 0);
			CStringA dpiReport;
			dpiReport.Format("viewport-actual-dpi=%u\n", actualDpi);
			write(dpiReport);
			check("viewport-read-only", baseline == xml() && !DocChanged() && !HasNbspDisplayHistory());
		} else if (::GetEnvironmentVariableW(L"FBE_NEXT_TEST_SOURCE_ZERO_LENGTH", nullptr, 0)) {
			ShowView(SOURCE);
			body.m_xml_mode = AU::Search::XmlSearchMode::Scintilla;
			const CString only = FbeLoadRuntimeStringByKey(L"fbe.search.navigation.only_match");
			const auto setText = [&](const char* text, LPCWSTR pattern, int caret) {
				body.ClearSearchHighlights();
				m_source.SendMessage(SCI_SETTEXT, 0, reinterpret_cast<LPARAM>(text));
				m_source.SendMessage(SCI_EMPTYUNDOBUFFER);
				m_source.SendMessage(SCI_SETSEL, caret, caret);
				options.pattern = pattern;
				options.fRegexp = true;
			};
			const auto find = [&](int start, int end, int flags = 0) {
				options.flags = flags;
				return body.SciFindNext(m_source, false, false) &&
					m_source.SendMessage(SCI_GETSELECTIONSTART) == start &&
					m_source.SendMessage(SCI_GETSELECTIONEND) == end;
			};
			const auto missed = [&](int flags = 0) {
				options.flags = flags;
				return !body.SciFindNext(m_source, false, false) && body.m_search_navigation_notice.IsEmpty();
			};
			const auto edit = [&](int start, int end, const char* replacement, int caret) {
				m_source.SendMessage(SCI_SETTARGETSTART, start);
				m_source.SendMessage(SCI_SETTARGETEND, end);
				m_source.SendMessage(SCI_REPLACETARGET, strlen(replacement), reinterpret_cast<LPARAM>(replacement));
				m_source.SendMessage(SCI_SETSEL, caret, caret);
			};
			const int reverse = CFBEView::FRF_REVERSE;
			setText("abc", L"^", 0);
			check("sole-start-anchor", find(0, 0) && find(0, 0) && body.m_search_navigation_notice == only &&
				find(0, 0, reverse) && body.m_search_navigation_notice == only);
			setText("abc", L"$", 3);
			check("sole-end-anchor", find(3, 3) && find(3, 3) && body.m_search_navigation_notice == only &&
				find(3, 3, reverse) && body.m_search_navigation_notice == only);
			setText("abc", L"\\b", 0);
			check("word-boundaries", find(0, 0) && find(3, 3) && find(0, 0, reverse) && find(3, 3, reverse));
			setText("abc", L"\\B", 0);
			check("non-boundaries", find(1, 1) && find(2, 2) && find(1, 1, reverse) && find(2, 2, reverse));
			setText("ab", L"(?=b)", 0);
			check("sole-lookahead-both-directions", find(1, 1) && find(1, 1, reverse) &&
				body.m_search_navigation_notice == only);
			edit(1, 2, "c", 1);
			check("lookahead-disappears-after-edit", missed(reverse) && missed());
			m_source.SendMessage(SCI_UNDO);
			m_source.SendMessage(SCI_SETSEL, 1, 1);
			check("lookahead-restored-by-undo", find(1, 1));
			m_source.SendMessage(SCI_REDO);
			m_source.SendMessage(SCI_SETSEL, 1, 1);
			check("lookahead-disappears-after-redo", missed());
			setText("ab", L"(?=b)", 0);
			check("lookahead-before-query-change", find(1, 1));
			options.pattern = L"(?=c)";
			check("changed-query", missed());
			options.pattern = L"(?=B)";
			check("changed-flags", find(1, 1) && missed(CFBEView::FRF_CASE));
			setText("ab", L"\\B(?=b)", 0);
			check("non-boundary-before-neighbor-edit", find(1, 1));
			edit(0, 1, " ", 1);
			check("non-boundary-disappears-after-neighbor-edit", missed());
			setText("yx", L"a(?=b)|(?=x)", 0);
			check("zero-length-before-new-nonempty-hit", find(1, 1));
			edit(1, 2, "ab", 1);
			check("new-nonempty-hit-at-previous-position", find(1, 2));
			setText("ab", L"(?=b)", 2);
			check("reverse-lookahead-before-caret", find(1, 1, reverse) && body.m_search_navigation_notice.IsEmpty());
			setText("aa", L"a", 2);
			check("reverse-adjacent-regex-hits", find(1, 2, reverse) && find(0, 1, reverse));
			setText("\r\na", L"^", 2);
			check("reverse-start-of-empty-first-line", find(0, 0, reverse) && body.m_search_navigation_notice.IsEmpty());
			setText("ab", L"(?<=a)b", 0);
			LegacyTodoTest::MessageProbe messages;
			check("lookbehind-rejected-by-ecmascript", messages.timer && missed() &&
				body.LastSearchErrorIsRegexp() && LegacyTodoTest::messageCount == 1);
		} else if (::GetEnvironmentVariableW(L"FBE_NEXT_TEST_SEARCH_DIALOG_LIFETIME", nullptr, 0)) {
			BOOL handled = FALSE;
			const auto showFind = [&] {
				body.OnFind(0, ID_EDIT_FIND, nullptr, handled);
				return body.m_find_dlg ? body.m_find_dlg->m_hWnd : nullptr;
			};
			const auto close = [](HWND dialog) { ::SendMessageW(dialog, WM_CLOSE, 0, 0); };
			const auto text = [](HWND dialog, int id) {
				CString value;
				CWindow(::GetDlgItem(dialog, id)).GetWindowText(value);
				return value;
			};
			const auto visible = [&] { return m_editor_results_splitter.GetSinglePaneMode() == SPLIT_PANE_NONE; };
			const auto findAll = [&] (HWND dialog, LPCWSTR query) {
				::SetDlgItemTextW(dialog, IDC_TEXT, query);
				::SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDC_FIND_ALL, BN_CLICKED), 0);
			};
			HWND find = showFind();
			findAll(find, L"absent-lifetime-test");
			const bool emptyShown = visible() && body.FindResultCount() == 0;
			close(find);
			check("empty-temporary-results-close", emptyShown && !visible());
			find = showFind();
			findAll(find, L"Pair x");
			close(find);
			check("current-temporary-results-stay", visible() && body.HasNavigableFindResults());
			find = showFind();
			findAll(find, L"absent-lifetime-test");
			close(find);
			check("retained-pane-keeps-temporary-ownership", !visible());
			find = showFind();
			findAll(find, L"Pair x");
			::SetDlgItemTextW(find, IDC_TEXT, L"changed-lifetime-test");
			close(find);
			check("stale-temporary-results-close", !visible());
			SendMessage(WM_COMMAND, ID_VIEW_FIND_RESULTS);
			find = showFind();
			findAll(find, L"absent-lifetime-test");
			close(find);
			check("manual-results-stay", visible() && body.FindResultCount() == 0);
			HideFindResultsPane();
			body.OnReplace(0, ID_EDIT_REPLACE, nullptr, handled);
			HWND replace = body.m_replace_dlg ? body.m_replace_dlg->m_hWnd : nullptr;
			::SetDlgItemTextW(replace, IDC_TEXT, L"remember-input");
			::SetDlgItemTextW(replace, IDC_REPLACE, L"remember-replacement");
			close(replace);
			find = showFind();
			check("find-reopens-with-replace-pattern", text(find, IDC_TEXT) == L"remember-input");
			::SetDlgItemTextW(find, IDC_TEXT, L"shared-input");
			close(find);
			body.OnReplace(0, ID_EDIT_REPLACE, nullptr, handled);
			replace = body.m_replace_dlg ? body.m_replace_dlg->m_hWnd : nullptr;
			check("replace-reopens-with-both-fields", text(replace, IDC_TEXT) == L"shared-input" &&
				text(replace, IDC_REPLACE) == L"remember-replacement");
			check("replace-dialog-capture", ScriptDialogProbe::CaptureFollowup(replace, L"replace-dialog.png"));
			close(replace);

			count(L"Pair x", CFBEView::FRF_DISTINGUISH_SPACES);
			const bool first = body.SelectFindResult(0);
			const CString selection = static_cast<LPCWSTR>(body.Selection());
			const CString only = FbeLoadRuntimeStringByKey(L"fbe.search.navigation.only_match");
			const bool forward = body.DoSearch() && body.SearchResultStatus().Find(only) >= 0;
			options.flags |= CFBEView::FRF_REVERSE;
			check("single-result-forward-and-backward", first && forward && body.DoSearch() &&
				body.SearchResultStatus().Find(only) >= 0 && CString(static_cast<LPCWSTR>(body.Selection())) == selection &&
				body.FindResultCount() == 1 && !visible());
			count(L"Pair x");
			check("search-wrap-forward", body.SelectFindResult(2) && body.DoSearch() &&
				body.SearchResultStatus().Find(FbeLoadRuntimeStringByKey(L"fbe.search.navigation.wrapped_forward")) >= 0 &&
				body.m_design_search.Coordinator().GetSelectedResultIndex() == 0);
			options.flags |= CFBEView::FRF_REVERSE;
			check("search-wrap-backward", body.DoSearch() &&
				body.SearchResultStatus().Find(FbeLoadRuntimeStringByKey(L"fbe.search.navigation.wrapped_backward")) >= 0 &&
				body.m_design_search.Coordinator().GetSelectedResultIndex() == 2);
			ShowView(SOURCE);
			options.pattern = L"search-typographic-spaces";
			options.flags = 0;
			options.fRegexp = false;
			m_source.SendMessage(SCI_SETSEL, 0, 0);
			const bool sourceFirst = body.SciFindNext(m_source, false, false);
			const auto start = m_source.SendMessage(SCI_GETSELECTIONSTART);
			const auto end = m_source.SendMessage(SCI_GETSELECTIONEND);
			const bool sourceForward = body.SciFindNext(m_source, false, false) && body.m_search_navigation_notice == only;
			options.flags = CFBEView::FRF_REVERSE;
			check("source-single-result-forward-and-backward", sourceFirst && start < end && sourceForward &&
				body.SciFindNext(m_source, false, false) && body.m_search_navigation_notice == only &&
				m_source.SendMessage(SCI_GETSELECTIONSTART) == start && m_source.SendMessage(SCI_GETSELECTIONEND) == end);
			const auto showSourceSearch = [&](UINT command) {
				::SetActiveWindow(m_hWnd);
				m_source.SetFocus();
				SendMessage(WM_COMMAND, command);
				return ScriptDialogProbe::FindDialog(::GetCurrentThreadId(), nullptr, m_hWnd);
			};
			_Settings.SetXmlSearchOptions(CSettings::XmlConfigured | CSettings::XmlRegexp);
			body.m_xml_mode = AU::Search::XmlSearchMode::Scintilla;
			options.pattern = L"search-typographic-spac.s";
			options.flags = 0;
			options.fRegexp = true;
			m_source.SendMessage(SCI_SETSEL, 0, 0);
			check("source-regexp-finds-selected-text", body.SciFindNext(m_source, false, false) &&
				m_source.SendMessage(SCI_GETSELECTIONSTART) == start && m_source.SendMessage(SCI_GETSELECTIONEND) == end);
			replace = showSourceSearch(ID_EDIT_REPLACE);
			check("source-regexp-survives-dialog-reopen", replace && text(replace, IDC_TEXT) == L"search-typographic-spac.s");
			::SetDlgItemTextW(replace, IDC_TEXT, L"source-last-input");
			::SetDlgItemTextW(replace, IDC_REPLACE, L"source-last-output");
			close(replace);
			find = showSourceSearch(ID_EDIT_FIND);
			check("source-find-remembers-replace-pattern", find && text(find, IDC_TEXT) == L"source-last-input");
			::SetDlgItemTextW(find, IDC_TEXT, L"source-shared-input");
			close(find);
			m_source.SendMessage(SCI_SETSEL, 0, 0);
			replace = showSourceSearch(ID_EDIT_REPLACE);
			check("source-replace-remembers-both-fields", replace && text(replace, IDC_TEXT) == L"source-shared-input" &&
				text(replace, IDC_REPLACE) == L"source-last-output");
			check("source-replace-dialog-capture", ScriptDialogProbe::CaptureFollowup(replace, L"replace-source-dialog.png"));
			close(replace);
			m_source.SendMessage(SCI_SETSEL, start, start + 6);
			find = showSourceSearch(ID_EDIT_FIND);
			check("source-find-explicit-selection-seeds-pattern", find && text(find, IDC_TEXT) == L"search");
			close(find);
			m_source.SendMessage(SCI_SETSEL, 0, m_source.SendMessage(SCI_POSITIONFROMLINE, 2));
			find = showSourceSearch(ID_EDIT_FIND);
			check("source-find-multiline-selection-keeps-pattern", find &&
				::SendDlgItemMessage(find, IDC_XML_SEARCH_MODE, CB_GETCURSEL, 0, 0) ==
					static_cast<LRESULT>(AU::Search::XmlSearchMode::Scintilla) &&
				text(find, IDC_TEXT) == L"search");
			close(find);
		} else if (::GetEnvironmentVariableW(L"FBE_NEXT_TEST_SEARCH_OPTION_RESTART", nullptr, 0)) {
			BOOL handled = FALSE;
			body.OnFind(0, ID_EDIT_FIND, nullptr, handled);
			const HWND dialog = body.m_find_dlg ? body.m_find_dlg->m_hWnd : nullptr;
			const bool checked = dialog && ::IsDlgButtonChecked(dialog, IDC_FIND_DISTINGUISH_SPACES) == BST_CHECKED;
			const int flags = options.flags;
			const DWORD profileOptions = _Settings.GetSearchOptions();
			const bool restored = checked && (flags & CFBEView::FRF_DISTINGUISH_SPACES) != 0 &&
				count(L"Pair x", flags) == 1;
			if (!restored) {
				CStringA detail;
				detail.Format("restart-dialog=%d restart-checkbox=%d restart-view-flags=0x%08x restart-profile-flags=0x%08lx\n",
					dialog != nullptr, checked, static_cast<unsigned int>(flags), profileOptions);
				write(detail);
			}
			check("search-option-restored-on-restart", restored);
		} else if (::GetEnvironmentVariableW(L"FBE_NEXT_TEST_SEARCH_VILCZEK", nullptr, 0)) {
			const auto generation = body.SearchDocumentGeneration();
			const bool clean = !DocChanged() && !HasNbspDisplayHistory();
			const LPCWSTR queries[] = {L"\u043a \u043f\u0440\u043e\u0441\u0442\u0440\u0430\u043d\u0441\u0442\u0432\u0443",
				L"\u0438 \u043a \u043f\u0440\u043e\u0441\u0442\u0440\u0430\u043d\u0441\u0442\u0432\u0443 \u0432 \u0446\u0435\u043b\u043e\u043c,",
				L"\u043f\u0440\u043e\u0441\u0442\u0440\u0430\u043d\u0441\u0442\u0432\u0443"};
			const size_t tolerant[] = {2, 1, 15}, exact[] = {0, 0, 15};
			for (const wchar_t glyph : { L'\u00A0', L'\u25A1', L'\u25AB', L'\u25E6' }) {
				_Settings.SetNBSPChar(CString(glyph));
				ApplyConfChanges(false, false);
				pump();
				for (int index = 0; index < _countof(queries); ++index) {
					const auto first = count(queries[index]), second = count(queries[index], CFBEView::FRF_DISTINGUISH_SPACES);
					CStringA line;
					line.Format("book-%04X-query-%d=%Iu,%Iu\n", static_cast<unsigned>(glyph), index + 1, first, second);
					write(line);
					passed = passed && first == tolerant[index] && second == exact[index];
				}
			}
			count(queries[0]);
			checkRepeatAndCache(2);
			check("book-no-edit", clean && !DocChanged() && !HasNbspDisplayHistory() && generation == body.SearchDocumentGeneration());
		} else {
			const auto xml = [&] { return CString(static_cast<LPCWSTR>(_bstr_t(m_doc->CreateDOMForAnalysis()->xml))); };
			BOOL handled = FALSE;
			body.OnFind(0, ID_EDIT_FIND, body, handled);
			body.OnReplace(0, ID_EDIT_REPLACE, body, handled);
			const HWND findDialog = body.m_find_dlg ? body.m_find_dlg->m_hWnd : nullptr;
			const HWND replaceDialog = body.m_replace_dlg ? body.m_replace_dlg->m_hWnd : nullptr;
			const HWND findSpaces = ::GetDlgItem(findDialog, IDC_FIND_DISTINGUISH_SPACES);
			const HWND replaceSpaces = ::GetDlgItem(replaceDialog, IDC_FIND_DISTINGUISH_SPACES);
			const auto checked = [](HWND dialog, int id) { return ::IsDlgButtonChecked(dialog, id) == BST_CHECKED; };
			check("body-option-default", findSpaces && replaceSpaces && ::IsWindowVisible(findSpaces) &&
				::IsWindowVisible(replaceSpaces) && ::IsWindowEnabled(findSpaces) && !checked(findDialog, IDC_FIND_DISTINGUISH_SPACES));
			const auto press = [](HWND dialog, int id, bool value) {
				::CheckDlgButton(dialog, id, value ? BST_CHECKED : BST_UNCHECKED);
				::SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), reinterpret_cast<LPARAM>(::GetDlgItem(dialog, id)));
			};
			if (findSpaces && replaceSpaces) {
				const bool cached = count(L"Pair x") == 3;
				const auto builds = body.SearchSnapshotBuildCountForTest();
				press(findDialog, IDC_FIND_DISTINGUISH_SPACES, true);
				check("body-option-sync-and-save", checked(replaceDialog, IDC_FIND_DISTINGUISH_SPACES) &&
					(_Settings.GetSearchOptions() & CFBEView::FRF_DISTINGUISH_SPACES) != 0);
				check("body-option-invalidates-results", cached && body.FindResultCount() == 0 &&
					count(L"Pair x", CFBEView::FRF_DISTINGUISH_SPACES) == 1 && body.SearchSnapshotBuildCountForTest() == builds);
				press(replaceDialog, IDC_REGEXP, true);
				check("regex-disables-option", !::IsWindowEnabled(findSpaces) && !::IsWindowEnabled(replaceSpaces) &&
					checked(findDialog, IDC_FIND_DISTINGUISH_SPACES));
				press(replaceDialog, IDC_REGEXP, false);
				check("literal-reenables-option", ::IsWindowEnabled(findSpaces) && ::IsWindowEnabled(replaceSpaces));
				press(replaceDialog, IDC_FIND_DISTINGUISH_SPACES, false);
				check("option-sync-back", !checked(findDialog, IDC_FIND_DISTINGUISH_SPACES));
			}
			if (replaceDialog) ::SendMessageW(replaceDialog, WM_CLOSE, 0, 0);
			if (findDialog) ::SendMessageW(findDialog, WM_CLOSE, 0, 0);
			body.SetFocus();
			pump();
			const auto baseline = xml();
			const auto generation = body.SearchDocumentGeneration();
			const bool dirty = DocChanged(), hadHistory = HasNbspDisplayHistory();
			const DWORD clipboardSequence = ::GetClipboardSequenceNumber();
			check("ordinary-nbsp-nnbsp", count(L"Pair x") == 3 && count(L"Pair\u00A0x") == 3 && count(L"Pair\u202Fx") == 3);
			check("exact-space-types", count(L"Pair x", CFBEView::FRF_DISTINGUISH_SPACES) == 1 &&
				count(L"Pair\u00A0x", CFBEView::FRF_DISTINGUISH_SPACES) == 1 &&
				count(L"Pair\u202Fx", CFBEView::FRF_DISTINGUISH_SPACES) == 1);
			check("length-and-controls", count(L"Double x") == 0 && count(L"Separate x") == 0);
			check("case-and-word", count(L"pair x", CFBEView::FRF_CASE) == 0 &&
				count(L"air x", CFBEView::FRF_WHOLE) == 0 && count(L"Pair x", CFBEView::FRF_WHOLE) == 3);
			check("title", count(L"Title x") == 1);
			check("verse", count(L"Verse x") == 1);
			check("table-cell", count(L"Table x") == 1);
			check("quotation", count(L"Quote x") == 1);
			check("note", count(L"Note x") == 1);
			check("note-link", count(L"Ref x") == 1);
			check("inline-image", count(L"Image x") == 1);
			check("select-formatted-hit", count(L"Pair x") == 3 && body.SelectFindResult(1) &&
				SearchDocumentAdapter::ReadSelectionText(MSHTML::IHTMLTxtRangePtr(body.Document()->selection->createRange())) == L"Pair\u00A0x");
			check("selection-and-section", count(L"Pair x", 0, false, false, AU::Search::SearchScope::Selection) == 1 &&
				count(L"Pair x", 0, false, false, AU::Search::SearchScope::CurrentSection) == 2);
			count(L"Pair x");
			check("from-start-and-backward", body.DoSearchFromScopeStart() &&
				(body.m_fo.flags |= CFBEView::FRF_REVERSE, body.DoSearch(true)));

			count(L"Pair x");
			checkRepeatAndCache(3);
			HideFindResultsPane();

			const auto regexMatrix = [&] {
				return count(L"Pair\\x{20}x", 0, true, true) == 1 &&
					count(L"Pair\\x{A0}x", 0, true, true) == 1 &&
					count(L"Pair\\x{202F}x", 0, true, true) == 1 &&
					count(L"Pair\\sx", 0, true) == 1 && count(L"Pair\\sx", 0, true, true) == 3 &&
					count(L"Pair\\Sx", 0, true, true) == 0 && count(L"Pair\\hx", 0, true) == 3 &&
					count(L"Pair[\\x{A0}\\x{202F}]x", 0, true) == 2 &&
					count(L"\\QPair\u00A0x\\E", 0, true) == 1 &&
					count(L"Pair\\ x", 0, true) == 1;
			};
			check("pcre2-and-ucp", regexMatrix());
			check("finding-is-read-only", baseline == xml() && dirty == DocChanged() &&
				hadHistory == HasNbspDisplayHistory() && generation == body.SearchDocumentGeneration());
			check("finding-preserves-clipboard", clipboardSequence == ::GetClipboardSequenceNumber());

			const std::uint64_t initialVersion = body.SearchDocumentGeneration();
			for (const wchar_t glyph : { L'\u25A1', L'\u25AB', L'\u25E6' }) {
				_Settings.SetNBSPChar(CString(glyph));
				ApplyConfChanges(false, false);
				pump();
				const auto markerVersion = body.SearchDocumentGeneration();
				const CString logicalBefore = xml();
				check("custom-marker-logical", logicalBefore == baseline && count(L"Pair x") == 3 &&
					count(L"Pair\u00A0x", CFBEView::FRF_DISTINGUISH_SPACES) == 1 && regexMatrix());
				const MSHTML::IHTMLElementPtr firstSection(
					MSHTML::IHTMLDocument3Ptr(body.Document())->getElementById(L"first"));
				CheckError(firstSection->scrollIntoView(_variant_t(VARIANT_TRUE)));
				SendMessage(WM_ACTIVATEAPP, TRUE, 0);
				pump();
				check("custom-marker-visible", body.VisibleNbspMarkerCountForTest() != 0);
				check("custom-marker-collision", count(static_cast<LPCWSTR>(CString(glyph))) == 1 &&
					count(L"Glyph\u00A0x") == 0 && count(L"Pair\u00A0x") == 3);
				check("custom-find-read-only", markerVersion == body.SearchDocumentGeneration() && logicalBefore == xml());
			}
			check("display-generation-stable", body.SearchDocumentGeneration() == initialVersion);
			ShowView(SOURCE);
			check("source-active", IsSourceActive());
			options.fRegexp = false;
			options.flags = 0;
			m_source.SendMessage(SCI_SETSEL, 0, 0);
			options.pattern = L"Raw xml";
			check("source-exact-negative", !body.SciFindNext(m_source, true, false));
			options.pattern = L"Raw\u00A0xml";
			check("source-exact-nbsp", body.SciFindNext(m_source, true, false));
			ShowView(BODY);
			pump();
			check("body-restored", !IsSourceActive() && count(L"Pair x") == 3);
			check("body-source-body-xml", xml() == baseline);
			count(L"Pair x");
			const bool selectedHit = body.SelectFindResult(1);
			body.SeedSearchPatternFromSelection();
			check("active-hit-preserves-query", selectedHit && options.pattern == L"Pair x");
			const MSHTML::IHTMLDocument2Ptr searchDocument(body.Document());
			const MSHTML::IHTMLElement2Ptr secondSection(
				MSHTML::IHTMLDocument3Ptr(searchDocument)->getElementById(L"second"));
			const MSHTML::IHTMLElementPtr paragraph(secondSection->getElementsByTagName(L"P")->item(0L));
			const auto manual = MSHTML::IHTMLBodyElementPtr(searchDocument->body)->createTextRange();
			CheckError(manual->moveToElementText(paragraph));
			CheckError(manual->select());
			body.SeedSearchPatternFromSelection();
			check("seeds-logical-selection", options.pattern == L"Pair\u202Fx");
			count(L"Pair x");
			const auto undo = [&](UINT command) {
				body.SetFocus();
				SendMessage(WM_COMMAND, command, 0);
				pump();
			};
			MSHTML::IHTMLTxtRangePtr replaced;
			check("select-for-replace-one", body.SelectFindResult(1));
			options.replacement = L"Once";
			body.DoReplace(replaced);
			check("replace-one", count(L"Once") == 1 && count(L"Pair x") == 2);
			undo(ID_EDIT_UNDO);
			check("replace-one-undo", baseline == xml() && count(L"Pair x") == 3);
			undo(ID_EDIT_REDO);
			check("replace-one-redo", count(L"Once") == 1);
			undo(ID_EDIT_UNDO);

			const bool canReplaceAll = count(L"Pair x") == 3;
			options.replacement = L"Done";
			const auto confirmReplaceAll = [&] {
				const auto timer = ::SetTimer(nullptr, 0, 20, [](HWND, UINT, UINT_PTR, DWORD) {
					::EnumThreadWindows(::GetCurrentThreadId(), [](HWND window, LPARAM) -> BOOL {
						wchar_t name[64] = {};
						::GetClassNameW(window, name, _countof(name));
						if ((wcscmp(name, L"#32770") == 0 || wcscmp(name, L"FBEThemedMessageDialog") == 0) && ::GetDlgItem(window, IDYES))
							::PostMessageW(window, WM_COMMAND, IDYES, 0);
						return TRUE;
					}, 0);
				});
				CheckError(timer ? S_OK : E_FAIL);
				CString error;
				int result;
				try { result = body.ReplaceAllSearchCore(&error); }
				catch (...) { ::KillTimer(nullptr, timer); throw; }
				::KillTimer(nullptr, timer);
				pump();
				return result;
			};
			const auto replacements = confirmReplaceAll();
			check("preview-replace-all", canReplaceAll && replacements == 3 && count(L"Pair x") == 0 && count(L"Done") == 3);
			undo(ID_EDIT_UNDO);
			check("replace-all-undo", baseline == xml() && count(L"Pair x") == 3);
			undo(ID_EDIT_REDO);
			check("replace-all-redo", count(L"Done") == 3);
			undo(ID_EDIT_UNDO);

			check("regex-captures-before", count(L"Pair([\\x{A0}\\x{202F}])x", 0, true) == 2);
			options.replacement = L"Capture$1x";
			const auto captures = confirmReplaceAll();
			check("regex-captures-preserve-spaces", captures == 2 && count(L"Capture\u00A0x", CFBEView::FRF_DISTINGUISH_SPACES) == 1 &&
				count(L"Capture\u202Fx", CFBEView::FRF_DISTINGUISH_SPACES) == 1);
			undo(ID_EDIT_UNDO);
			check("regex-captures-undo", baseline == xml());

			count(L"Pair x");
			body.OnFind(0, ID_EDIT_FIND, nullptr, handled);
			const HWND persisted = body.m_find_dlg ? body.m_find_dlg->m_hWnd : nullptr;
			if (persisted) press(persisted, IDC_FIND_DISTINGUISH_SPACES, true);
			check("search-option-saved-before-restart", persisted &&
				(_Settings.GetSearchOptions() & CFBEView::FRF_DISTINGUISH_SPACES) != 0);
			m_doc->MarkSavePoint();
			OnFileClose(0, ID_FILE_CLOSE, nullptr, handled);
			pump();
			check("close-book-dismisses-search-dialog", persisted && !::IsWindow(persisted) &&
				!m_document_session.HasDocument());
		}
	}
	catch (const _com_error& error) {
		CStringA line;
		line.Format("HRESULT=%08lX\n", static_cast<unsigned long>(error.Error()));
		write(line);
		passed = false;
	}
	write(passed ? "result=PASS\n" : "result=FAIL\n");
	output.Close();
	::PostQuitMessage(passed ? 0 : 1);
	return 0;
}
