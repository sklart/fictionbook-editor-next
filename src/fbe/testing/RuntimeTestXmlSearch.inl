if (RuntimeTests::IsScenario(L"xml-search-engine-2")) {
	using namespace AU::Search;
	CStringA report;
	bool passed = true;
	const auto check = [&](const char* name, bool ok) {
		report.AppendFormat("%s=%d\r\n", name, ok ? 1 : 0);
		passed = passed && ok;
	};
	if (m_doc) {
		ShowView(SOURCE);
		auto& view = m_doc->m_body;
		const char* fixture = u8"<section>\r\n<title>\n\t<empty-line/>\r\n</title>\n"
			u8"<p>До 🙂 и е\u0308\u00a0\u202fпосле</p>\n<empty-line/>\r\n<empty-line/>\n"
			u8"</section>\r\n<section>\n<p>Кот</p>\n<p>коТ</p>\n</section>\n"
			u8"<binary id=\"sample\">YWJjZA==</binary>";
		const auto read = [&]() {
			const auto length = static_cast<std::size_t>(m_source.SendMessage(SCI_GETLENGTH));
			const auto data = reinterpret_cast<const char*>(m_source.SendMessage(SCI_GETCHARACTERPOINTER));
			return std::string(data, length);
		};
		m_source.SendMessage(SCI_SETTEXT, 0, reinterpret_cast<LPARAM>(fixture));
		m_source.SendMessage(SCI_EMPTYUNDOBUFFER);
		m_source.SendMessage(SCI_SETSAVEPOINT);
		m_source.SendMessage(SCI_SETSEL, 0, 0);
		view.m_xml_mode = XmlSearchMode::Pcre2;
		view.m_fo.flags = 0;
		view.m_fo.scope = SearchScope::WholeDocument;
		view.m_fo.pattern = LR"(<title>\s*<empty-line\s*/>\s*</title>|</section>\s*<section>)";
		CString error;
		check("find-all-cross-line", view.DoFindAll(true, &error) && view.FindResultCount() == 2 && error.IsEmpty());
		check("preview-cross-line", view.FindResultPreview(0).Find(L'\x21b5') >= 0);
		check("jump-full-range", view.SelectFindResult(0) && m_source.SendMessage(SCI_GETSELECTIONEND) -
			m_source.SendMessage(SCI_GETSELECTIONSTART) > 25);
		const auto first = m_source.SendMessage(SCI_GETSELECTIONSTART);
		check("multiline-indicator", m_source.SendMessage(SCI_INDICATORVALUEAT, EDITOR_INDICATOR_SEARCH_RESULT, first + 12) != 0);
		check("find-next", view.SciFindNext(m_source, false, false) && m_source.SendMessage(SCI_GETSELECTIONSTART) > first);
		check("find-wrap", view.SciFindNext(m_source, false, false) && m_source.SendMessage(SCI_GETSELECTIONSTART) == first);
		view.m_fo.flags = CFBEView::FRF_REVERSE;
		check("find-previous-wrap", view.SciFindNext(m_source, false, false) && m_source.SendMessage(SCI_GETSELECTIONSTART) > first);
		check("find-from-start", view.DoSearchFromScopeStart() && m_source.SendMessage(SCI_GETSELECTIONSTART) == first);
		view.m_fo.flags = 0;
		view.m_fo.pattern = LR"((?<word>\p{L}+)(?=</p>))";
		check("unicode-groups", view.DoFindAll(true, &error) && view.FindResultCount() == 3);
		const std::string original = read();
		std::size_t count = 0;
		SearchRange changed;
		view.m_fo.replacement = LR"(${absent})";
		check("invalid-replacement-atomic", !view.ReplaceSource(m_source, true, count, changed) &&
			read() == original && !m_source.SendMessage(SCI_CANUNDO));
		view.m_fo.replacement = LR"(${word}\t$1-\x{1F642})";
		check("replace-named-numbered-unicode", view.ReplaceSource(m_source, true, count, changed) && count == 3 &&
			read().find(u8"Кот\tКот-🙂") != std::string::npos && read().find("YWJjZA==") != std::string::npos);
		check("results-invalidated", !view.AreFindResultsCurrent() && !view.SelectFindResult(0));
		const auto replaced = read();
		m_source.SendMessage(SCI_UNDO);
		check("atomic-undo", read() == original && !m_source.SendMessage(SCI_CANUNDO));
		m_source.SendMessage(SCI_REDO);
		check("atomic-redo", read() == replaced);
		m_source.SendMessage(SCI_UNDO);

		view.m_fo.pattern = LR"((?<=<title>)\R\t<empty-line/>(?=\R</title>))";
		const auto title = original.find("<title>") + 7;
		const auto titleEnd = original.find("</title>");
		m_source.SendMessage(SCI_SETSEL, title, titleEnd);
		view.ResetSearchScope();
		view.m_fo.scope = SearchScope::Selection;
		check("selection-lookaround-context", view.DoSearchFromScopeStart() &&
			static_cast<std::size_t>(m_source.SendMessage(SCI_GETSELECTIONSTART)) == title);
		view.m_fo.pattern = LR"(\A|\z)";
		check("selection-document-anchors", !view.DoSearchFromScopeStart());
		view.m_fo.scope = SearchScope::WholeDocument;
		view.ResetSearchScope();
		view.m_fo.pattern = LR"(\z)";
		check("zero-length-eof", view.DoSearchFromScopeStart() && view.SciFindNext(m_source, false, false) &&
			m_source.SendMessage(SCI_GETCURRENTPOS) == m_source.SendMessage(SCI_GETLENGTH));
		view.m_fo.pattern = LR"(<title>.*?</title>)";
		view.m_xml_dotall = false;
		check("dotall-off", !view.DoSearchFromScopeStart());
		view.m_xml_dotall = true;
		check("dotall-on", view.DoSearchFromScopeStart());
		view.m_fo.pattern = LR"(^<title>)";
		view.m_xml_multiline = false;
		check("multiline-flag-off", !view.DoSearchFromScopeStart());
		view.m_xml_multiline = true;
		check("multiline-flag-on", view.DoSearchFromScopeStart());
		view.m_fo.pattern = LR"(\C)";
		check("no-split-surrogates", !view.DoSearchFromScopeStart() && !view.LastSearchError().IsEmpty());
		view.m_xml_mode = XmlSearchMode::Scintilla;
		view.m_fo.pattern = LR"(<title>\s*<empty-line)";
		check("scintilla-legacy-line-semantics", !view.DoSearchFromScopeStart());
		view.m_xml_mode = XmlSearchMode::Text;
		view.m_fo.pattern = L"</section>\r\n<section>";
		check("normal-literal-crlf", view.DoSearchFromScopeStart());
		view.m_xml_mode = XmlSearchMode::Extended;
		view.m_fo.pattern = LR"(<title>\n\t<empty-line/>)";
		check("extended-with-tab", view.DoSearchFromScopeStart());
		view.m_fo.replacement = LR"(<title>\r\n\t<p>\u0410\x{1F642}</p>)";
		check("extended-replace-one", view.ReplaceSource(m_source, false, count, changed) && count == 1 &&
			read().find(u8"<title>\r\n\t<p>А🙂</p>") != std::string::npos);
		view.m_fo.pattern = LR"(\x{D800})";
		check("reject-surrogate-escape", !view.DoSearchFromScopeStart() && !view.LastSearchError().IsEmpty());
		view.m_fo.pattern = LR"(\0)";
		check("reject-nul-escape", !view.DoSearchFromScopeStart() && !view.LastSearchError().IsEmpty());
		std::wstring decoded;
		std::size_t offset = 0;
		const std::wstring controls = L"a\\b\r\n\tz\n";
		const CString encoded = EncodeXmlSearchEscapes(controls);
		check("escape-paste-roundtrip", DecodeXmlSearchEscapes(
			std::wstring_view(encoded.GetString(), encoded.GetLength()), decoded, offset) && controls == decoded);

		const auto beforeHelpExamples = read();
		const char* helpExamples = u8"<title>\r\n  <empty-line/>\r\n</title>\r\n"
			u8"<title>\n  <empty-line/>\n</title>\n<title>\n    <empty-line />\n</title>\n"
			u8"<title><empty-line/></title>\r\n[1.2] (Примечание?)\r\n"
			u8"<empty-line/>\r\n<empty-line/>\n";
		m_source.SendMessage(SCI_SETTEXT, 0, reinterpret_cast<LPARAM>(helpExamples));
		const auto checkExample = [&](const char* name, XmlSearchMode mode, LPCWSTR query, std::size_t hits) {
			view.m_xml_mode = mode;
			view.m_fo.pattern = query;
			check(name, view.DoFindAll(true, &error) && view.FindResultTotalCount() == hits);
		};
		view.m_xml_dotall = false;
		checkExample("help-title-literal", XmlSearchMode::Text, L"<title>\r\n  <empty-line/>\r\n</title>", 1);
		checkExample("help-title-extended-crlf", XmlSearchMode::Extended, LR"(<title>\r\n  <empty-line/>\r\n</title>)", 1);
		checkExample("help-title-extended-lf", XmlSearchMode::Extended, LR"(<title>\n  <empty-line/>\n</title>)", 1);
		checkExample("help-title-pcre2", XmlSearchMode::Pcre2, LR"(<title>\s*<empty-line\s*/>\s*</title>)", 4);
		checkExample("help-title-scintilla", XmlSearchMode::Scintilla, LR"(<title>\s*<empty-line\s*/>\s*</title>)", 1);
		checkExample("help-brackets-literal", XmlSearchMode::Text, L"[1.2] (Примечание?)", 1);
		checkExample("help-brackets-extended", XmlSearchMode::Extended, LR"([1.2] (Примечание?)\r\n)", 1);
		checkExample("help-brackets-pcre2", XmlSearchMode::Pcre2, LR"(\[1\.2\] \(Примечание\?\)\r\n)", 1);
		view.m_fo.replacement = L"<empty-line/>";
		view.m_xml_mode = XmlSearchMode::Extended;
		view.m_fo.pattern = LR"(<empty-line/>\r\n<empty-line/>)";
		check("help-replacement-extended", view.ReplaceSource(m_source, true, count, changed) && count == 1 &&
			read().find(u8"[1.2] (Примечание?)\r\n<empty-line/>\n") != std::string::npos);
		m_source.SendMessage(SCI_UNDO);
		view.m_xml_mode = XmlSearchMode::Pcre2;
		view.m_fo.pattern = LR"(<empty-line\s*/>\s*<empty-line\s*/>)";
		check("help-replacement-pcre2", view.ReplaceSource(m_source, true, count, changed) && count == 1 &&
			read().find(u8"[1.2] (Примечание?)\r\n<empty-line/>\n") != std::string::npos);
		m_source.SendMessage(SCI_SETTEXT, 0, reinterpret_cast<LPARAM>(beforeHelpExamples.c_str()));

		AU::RegexBackend::SourceRegexOptions options;
		options.Pattern = L"(?=a)";
		check("cancel-before-matching", !AU::RegexBackend::VisitSourceMatches(options, L"a", 0,
			[] { return true; }, {}, [](const SearchHit&) { return true; }, error) && !error.IsEmpty());
		const CString cancellationError = error;
		options.Pattern = LR"((*NO_AUTO_POSSESS)(*NO_START_OPT)(a+)+$)";
		const auto hardSubject = std::wstring(120, L'a') + L"x";
		unsigned cancellationChecks = 0;
		check("cancel-during-backtracking", !AU::RegexBackend::VisitSourceMatches(options, hardSubject,
			0, [&] { return ++cancellationChecks == 2; }, {}, [](const SearchHit&) { return true; }, error) &&
			cancellationChecks == 2 && error == cancellationError);
		check("regex-limit", !AU::RegexBackend::VisitSourceMatches(options, hardSubject,
			0, {}, {}, [](const SearchHit&) { return true; }, error) && !error.IsEmpty());
		view.InvalidateSourceSearch();
		check("source-buffer-invalidation", !view.AreFindResultsCurrent());

		const auto openSearch = [&](UINT command) {
			::SetActiveWindow(m_hWnd);
			m_source.SetFocus();
			SendMessage(WM_COMMAND, command, 0);
			HWND dialog = nullptr;
			::EnumThreadWindows(::GetCurrentThreadId(), [](HWND window, LPARAM data) -> BOOL {
				if (!::IsWindowVisible(window) || !::GetDlgItem(window, IDC_XML_SEARCH_MODE)) return TRUE;
				*reinterpret_cast<HWND*>(data) = window;
				return FALSE;
			}, reinterpret_cast<LPARAM>(&dialog));
			return dialog;
		};
		const HWND find = openSearch(ID_EDIT_FIND);
		check("find-dialog-source-mode-control", find && ::IsWindowVisible(::GetDlgItem(find, IDC_XML_SEARCH_MODE)));
		if (find) {
			const HWND picker = ::GetDlgItem(find, IDC_XML_SEARCH_MODE);
			::SendMessage(picker, CB_SETCURSEL, static_cast<WPARAM>(XmlSearchMode::Pcre2), 0);
			::SendMessage(find, WM_COMMAND, MAKEWPARAM(IDC_XML_SEARCH_MODE, CBN_SELCHANGE), reinterpret_cast<LPARAM>(picker));
			::SetDlgItemText(find, IDC_TEXT, LR"(<section>\R<title>[\s\S]+?</title>)");
			::SendMessage(find, WM_COMMAND, IDC_FIND_ALL, 0);
			check("find-dialog-multiline-results", view.m_xml_mode == XmlSearchMode::Pcre2 && view.FindResultCount() == 1 &&
				ScriptDialogProbe::CaptureFollowup(find, L"xml-find.png"));
			::SendMessage(find, WM_COMMAND, IDCANCEL, 0);
		}
		const HWND replace = openSearch(ID_EDIT_REPLACE);
		check("replace-dialog-keeps-pcre2-query", replace && view.m_xml_mode == XmlSearchMode::Pcre2 &&
			U::GetWindowText(::GetDlgItem(replace, IDC_TEXT)) == LR"(<section>\R<title>[\s\S]+?</title>)");
		if (replace) {
			check("replace-dialog-find-all", ::IsWindowVisible(::GetDlgItem(replace, IDC_FIND_ALL)) &&
				ScriptDialogProbe::CaptureFollowup(replace, L"xml-replace.png"));
			::SendMessage(replace, WM_COMMAND, IDCANCEL, 0);
		}
		check("results-pane-retained", view.AreFindResultsCurrent() &&
			ScriptDialogProbe::CaptureFollowup(m_hWnd, L"xml-results.png"));

		using CountState = XmlSearch::MatchCount::State;
		XmlSearch counter;
		const auto setCountSource = [&](const std::string& bytes) {
			counter.Invalidate();
			m_source.SendMessage(SCI_SETTEXT, 0, reinterpret_cast<LPARAM>(bytes.c_str()));
		};
		const auto awaitCount = [&](const XmlSearchQuery& query, const SearchRange& scope, const SearchRange* current = nullptr) {
			const ULONGLONG deadline = ::GetTickCount64() + 5000;
			XmlSearch::MatchCount result;
			do {
				result = counter.PollCount(m_source, query, scope, current);
				if (result.Status != CountState::Pending) break;
				::Sleep(2);
			} while (::GetTickCount64() < deadline);
			return result;
		};
		const SearchRange whole{0, 5};
		XmlSearchQuery query;
		query.Mode = XmlSearchMode::Pcre2;
		query.Pattern = L"aba";
		setCountSource("ababa");
		const SearchRange firstMatch{0, 3};
		const SearchRange overlap{2, 3};
		const auto firstCount = awaitCount(query, whole, &firstMatch);
		const auto overlapCount = awaitCount(query, whole, &overlap);
		check("background-rank-with-overlap", firstCount.Status == CountState::Ready && firstCount.Total == 1 &&
			firstCount.Ordinal == 1 && overlapCount.Total == 1 && overlapCount.Ordinal == 0);
		const auto scoped = awaitCount(query, {2, 3}, &overlap);
		check("background-rank-in-new-scope", scoped.Status == CountState::Ready && scoped.Total == 1 && scoped.Ordinal == 1);
		query.Pattern = LR"(\A|\z)";
		const SearchRange eof{5, 0};
		const auto bounds = awaitCount(query, whole, &eof);
		check("background-zero-width-document-boundaries", bounds.Status == CountState::Ready &&
			bounds.Total == 2 && bounds.Ordinal == 2);

		const auto slowText = std::string("needle\n") + std::string(1024 * 1024, 'a');
		setCountSource(slowText);
		const SearchRange slowScope{0, slowText.size()};
		query.Pattern = LR"((*NO_START_OPT)(?:needle|(?=a{512})z))";
		const auto start = counter.PollCount(m_source, query, slowScope, nullptr);
		SearchRange found{0, 0};
		bool wrapped = false;
		const bool navigated = counter.Find(m_source, query, slowScope, 0, false, nullptr, found, wrapped, error);
		const bool cancelled = counter.CancelCount();
		check("background-concurrent-pcre2-and-cancel", start.Status == CountState::Pending && navigated &&
			found.Start == 0 && found.Length == 6 && cancelled &&
			counter.PollCount(m_source, query, slowScope, nullptr).Status == CountState::Cancelled);
		counter.RetireActiveCount();
		check("background-restarts-retired-query",
			counter.PollCount(m_source, query, slowScope, nullptr).Status == CountState::Pending);
		// Invalidation during another job must publish only the new source.
		query.Pattern = L"needle";
		counter.PollCount(m_source, query, slowScope, nullptr);
		setCountSource("Needle needle needle2");
		const SearchRange newScope{0, 21};
		query.MatchCase = true;
		query.WholeWord = true;
		const auto updated = awaitCount(query, newScope);
		check("background-rejects-stale-query-and-buffer", updated.Status == CountState::Ready && updated.Total == 1);

		{
			const std::string exact = "</section>\r\n<section>\r\n  <title>\r\n    <p>";
			const std::string alternate = "</section>\n<section>\n\t<title>\n<p>";
			const auto text = exact + "II</p>\n" + alternate + "III</p>\n";
			const auto selectPrefix = [&](const std::string& value) {
				m_source.SendMessage(SCI_SETTEXT, 0, reinterpret_cast<LPARAM>(value.c_str()));
				m_source.SendMessage(SCI_SETSEL, 0, static_cast<LPARAM>(exact.size()));
			};
			const auto fullSelection = [&](std::size_t firstByte, std::size_t size) {
				return m_source.SendMessage(SCI_GETSELECTIONSTART) == static_cast<LRESULT>(firstByte) &&
					m_source.SendMessage(SCI_GETSELECTIONEND) == static_cast<LRESULT>(firstByte + size);
			};
			const LPCWSTR exactExtended = LR"(</section>\r\n<section>\r\n  <title>\r\n    <p>)";
			const LPCWSTR flexible = LR"(</section>\s*<section>\s*<title>\s*<p>)";
			const CString exactWide(L"</section>\r\n<section>\r\n  <title>\r\n    <p>");
			const DWORD previousSettings = _Settings.GetXmlSearchOptions();
			const DWORD modeBits[]{1, 5, 11, 3};
			const struct {
				XmlSearchMode mode;
				LPCWSTR file;
				const char* name;
			} examples[] = {
				{XmlSearchMode::Text, L"takir-literal.png", "takir-literal-selection"},
				{XmlSearchMode::Extended, L"takir-extended.png", "takir-extended-selection"},
				{XmlSearchMode::Pcre2, L"takir-pcre2.png", "takir-pcre2-selection"}
			};
			m_source.SendMessage(SCI_SETWRAPMODE, SC_WRAP_WORD);
			for (const auto& example : examples) {
				_Settings.SetXmlSearchOptions(modeBits[static_cast<std::size_t>(example.mode)]);
				view.m_fo.pattern.Empty();
				selectPrefix(text);
				const HWND window = openSearch(example.mode == XmlSearchMode::Extended ? ID_EDIT_REPLACE : ID_EDIT_FIND);
				if (!window) {
					check(example.name, false);
					continue;
				}
				const CString expected = example.mode == XmlSearchMode::Extended ? CString(exactExtended) : exactWide;
				bool correct = view.m_fo.pattern == expected &&
					::SendDlgItemMessage(window, IDC_XML_SEARCH_MODE, CB_GETCURSEL, 0, 0) == static_cast<LRESULT>(example.mode);
				if (example.mode == XmlSearchMode::Pcre2) {
					::SetDlgItemText(window, IDC_TEXT, flexible);
					::SendMessage(window, WM_COMMAND, MAKEWPARAM(IDC_TEXT, CBN_EDITCHANGE), 0);
					m_source.SendMessage(SCI_SETSEL, 0, 0);
				}
				::SendMessage(window, WM_COMMAND, ID_FIND_NEXT, 0);
				correct = correct && fullSelection(0, exact.size()) && ScriptDialogProbe::CaptureFollowup(window, example.file);
				if (example.mode == XmlSearchMode::Pcre2) {
					::SendMessage(window, WM_COMMAND, IDC_FIND_ALL, 0);
					correct = correct && view.FindResultTotalCount() == 2 && view.SelectFindResult(1) &&
						fullSelection(exact.size() + 7, alternate.size());
					::CheckDlgButton(window, IDC_DOWN, BST_UNCHECKED);
					::CheckDlgButton(window, IDC_UP, BST_CHECKED);
					::SendMessage(window, WM_COMMAND, ID_FIND_NEXT, 0);
					correct = correct && fullSelection(0, exact.size());
					::CheckDlgButton(window, IDC_UP, BST_UNCHECKED);
					::CheckDlgButton(window, IDC_DOWN, BST_CHECKED);
					::SendMessage(window, WM_COMMAND, MAKEWPARAM(IDC_DOWN, BN_CLICKED), 0);
				}
				::SendMessage(window, WM_COMMAND, IDCANCEL, 0);
				check(example.name, correct);
			}
			const HWND repeated = openSearch(ID_EDIT_FIND);
			check("takir-reopen-preserves-pcre2-expression", repeated && view.m_fo.pattern == flexible);
			if (repeated) ::SendMessage(repeated, WM_COMMAND, IDCANCEL, 0);

			_Settings.SetXmlSearchOptions(modeBits[static_cast<std::size_t>(XmlSearchMode::Pcre2)]);
			const std::string special = u8"(.?)\\[текст🙂]\r\n\t";
			m_source.SendMessage(SCI_SETTEXT, 0, reinterpret_cast<LPARAM>(special.c_str()));
			m_source.SendMessage(SCI_SETSEL, 0, static_cast<LPARAM>(special.size()));
			const HWND escaped = openSearch(ID_EDIT_FIND);
			const CString escapedQuery(L"\\(\\.\\?\\)\\\\\\[текст🙂\\]\r\n\t");
			check("takir-quoted-pcre2-selection", escaped && view.m_fo.pattern == escapedQuery &&
				view.SciFindNext(m_source, false, false) && fullSelection(0, special.size()));
			if (escaped) ::SendMessage(escaped, WM_COMMAND, IDCANCEL, 0);
			_Settings.SetXmlSearchOptions(modeBits[static_cast<std::size_t>(XmlSearchMode::Scintilla)]);
			view.m_fo.pattern = L"keep-this-expression";
			selectPrefix(text);
			const HWND legacy = openSearch(ID_EDIT_FIND);
			check("takir-scintilla-keeps-mode-with-multiline-notice", legacy &&
				view.m_fo.pattern == L"keep-this-expression" && view.m_xml_mode == XmlSearchMode::Scintilla &&
				!U::GetWindowText(::GetDlgItem(legacy, IDC_FIND_STATUS)).IsEmpty());
			if (legacy) ::SendMessage(legacy, WM_COMMAND, IDCANCEL, 0);
			m_source.SendMessage(SCI_SETWRAPMODE, SC_WRAP_NONE);
			_Settings.SetXmlSearchOptions(previousSettings);
			std::vector<FbeSearchPresets::RegexQuickReferenceEntry> entries;
			using FbeSearchPresets::RegexQuickReferenceMode;
			const auto has = [&](LPCWSTR pattern) {
				return std::any_of(entries.begin(), entries.end(), [pattern](const auto& entry) {
					return entry.displaySyntax == pattern;
				});
			};
			FbeSearchPresets::GetXmlQuickReferenceEntries(XmlSearchMode::Extended, RegexQuickReferenceMode::Search, entries);
			check("takir-menu-extended-escapes", entries.size() == 9 && has(LR"(\r\n)") &&
				has(LR"(\u202F)") && has(LR"(\x{...})") && !has(LR"(\R)"));
			FbeSearchPresets::GetXmlQuickReferenceEntries(XmlSearchMode::Pcre2, RegexQuickReferenceMode::Search, entries);
			check("takir-menu-pcre2-search-excludes-replacement", entries.size() == 8 && has(LR"(\R)") &&
				has(LR"(\s*)") && has(LR"(\z)") && !has(L"$0"));
			FbeSearchPresets::GetXmlQuickReferenceEntries(XmlSearchMode::Pcre2, RegexQuickReferenceMode::Replacement, entries);
			check("takir-menu-pcre2-replacement-excludes-search", has(L"$0") && has(L"${name}") &&
				!has(LR"(\R)") && !has(LR"(\A)"));
		}
	} else {
		check("document-open", false);
	}
	CAtlFile reportFile;
	DWORD written = 0;
	if (SUCCEEDED(reportFile.Create(AU::_ARGS.source_memory_benchmark_path, GENERIC_WRITE, FILE_SHARE_READ, CREATE_ALWAYS)))
		reportFile.Write(report.GetString(), static_cast<DWORD>(report.GetLength()), &written);
	reportFile.Close();
	::PostQuitMessage(passed && written == static_cast<DWORD>(report.GetLength()) ? 0 : 1);
	return 0;
}
