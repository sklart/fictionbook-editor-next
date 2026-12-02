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
		if (::GetEnvironmentVariableW(L"FBE_NEXT_TEST_SEARCH_VILCZEK", nullptr, 0)) {
			const auto generation = body.SearchDocumentGeneration();
			const bool clean = !DocChanged() && !HasNbspDisplayHistory();
			const LPCWSTR queries[] = {L"\u043a \u043f\u0440\u043e\u0441\u0442\u0440\u0430\u043d\u0441\u0442\u0432\u0443",
				L"\u0438 \u043a \u043f\u0440\u043e\u0441\u0442\u0440\u0430\u043d\u0441\u0442\u0432\u0443 \u0432 \u0446\u0435\u043b\u043e\u043c,",
				L"\u043f\u0440\u043e\u0441\u0442\u0440\u0430\u043d\u0441\u0442\u0432\u0443"};
			const size_t tolerant[] = {2, 1, 15}, exact[] = {0, 0, 15};
			for (int index = 0; index < _countof(queries); ++index) {
				const auto first = count(queries[index]), second = count(queries[index], CFBEView::FRF_DISTINGUISH_SPACES);
				CStringA line;
				line.Format("book-query-%d=%Iu,%Iu\n", index + 1, first, second);
				write(line);
				passed = passed && first == tolerant[index] && second == exact[index];
			}
			count(queries[0]);
			const auto builds = body.SearchSnapshotBuildCountForTest();
			const auto scans = body.m_design_search.Coordinator().GetSearchQueryRunCountForTest();
			const ULONGLONG start = ::GetTickCount64();
			for (int index = 0; index < 6; ++index)
				check("book-repeat", body.DoSearch(true));
			CStringA line;
			line.Format("book-six-repeats-ms=%I64u\n", ::GetTickCount64() - start);
			write(line);
			check("book-cache-reuse", body.SearchSnapshotBuildCountForTest() == builds &&
				body.m_design_search.Coordinator().GetSearchQueryRunCountForTest() == scans);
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
				check("custom-marker-collision", count(static_cast<LPCWSTR>(CString(glyph))) == 1 &&
					count(L"Glyph\u00A0x") == 0 && count(L"Pair\u00A0x") == 3);
				check("custom-find-read-only", markerVersion == body.SearchDocumentGeneration() && logicalBefore == xml());
			}
			check("display-generation", body.SearchDocumentGeneration() != initialVersion);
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
			body.SelectFindResult(1);
			body.SeedSearchPatternFromSelection();
			check("seeds-logical-selection", options.pattern == L"Pair\u00A0x");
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
