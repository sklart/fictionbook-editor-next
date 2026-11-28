if (IsFbeTestScenario(L"fb2-operations-runtime")) {
    using namespace Fb2Operations;
    bool passed = true;
    auto write = [&](const CStringA& line) { output.Write(line, static_cast<DWORD>(line.GetLength())); };
    auto check = [&](const char* name, bool condition) {
        CStringA line;
        line.Format("%s=%d\n", name, condition);
        write(line);
        passed = passed && condition;
    };
    auto rejected = [](auto operation) {
        try { operation(); }
        catch (const Error&) { return true; }
        catch (const _com_error&) { return true; }
        return false;
    };
    auto xmlText = [](const MSXML2::IXMLDOMDocument2Ptr& document) {
        const _bstr_t value = document->xml;
        return std::wstring(static_cast<const wchar_t*>(value), value.length());
    };
    auto matches = [](const MSXML2::IXMLDOMDocument2Ptr& document, const std::wstring& xpath) {
        document->setProperty(L"SelectionNamespaces",
            L"xmlns:f='http://www.gribuser.ru/xml/fictionbook/2.0' xmlns:l='http://www.w3.org/1999/xlink'");
        return document->selectNodes(xpath.c_str())->length;
    };
    auto substitute = [](std::wstring value, const wchar_t* from, const wchar_t* to) {
        const auto position = value.find(from);
        if (position == std::wstring::npos) throw _com_error(E_UNEXPECTED);
        value.replace(position, wcslen(from), to);
        return value;
    };
    try {
        if (!m_doc) throw _com_error(E_UNEXPECTED);
        check("dialog-helpers", TestDialogHelpers());
        const std::wstring sourcePath = static_cast<const wchar_t*>(m_doc->m_filename);
        const std::wstring prefix = static_cast<const wchar_t*>(AU::_ARGS.source_memory_benchmark_path);
        const CString schemaFile = U::GetProgDirFile(L"FictionBook.xsd");
        const std::wstring schema = static_cast<const wchar_t*>(schemaFile);
        const auto sourceBefore = xmlText(Load({sourcePath, {}}));
        ShowView(SOURCE);
        if (!IsSourceActive()) throw _com_error(E_UNEXPECTED);
        const auto readActiveSource = [&] {
            CString xml;
            if (!m_xml_script_backend.GetSourceText(xml)) throw _com_error(E_UNEXPECTED);
            return std::wstring(xml.GetString(), xml.GetLength());
        };
        const auto pristine = readActiveSource();
        const std::string utf8(CW2A(pristine.c_str(), CP_UTF8));
        const auto sourceOffset = utf8.find("Original source file.");
        if (sourceOffset == std::string::npos) throw _com_error(E_UNEXPECTED);
        for (const auto* letter : {"A", "B"}) {
            m_source.SendMessage(SCI_BEGINUNDOACTION);
            m_source.SendMessage(SCI_INSERTTEXT, sourceOffset + 1, reinterpret_cast<LPARAM>(letter));
            m_source.SendMessage(SCI_ENDUNDOACTION);
        }
        m_source.SendMessage(SCI_UNDO);
        const auto undoActions = m_source.SendMessage(SCI_GETUNDOACTIONS);
        const auto undoPosition = m_source.SendMessage(SCI_GETUNDOCURRENT);
        const auto activeBefore = readActiveSource();
        const bool dirtyBefore = DocChanged();
        check("unsaved-source-with-undo-and-redo", dirtyBefore && m_source.SendMessage(SCI_CANUNDO) && m_source.SendMessage(SCI_CANREDO) &&
            activeBefore.find(L"OAriginal source file.") != std::wstring::npos);
        const bool recoveryDirtyBefore = m_doc->DocRelChanged();
        const GUID documentIdentity = m_doc->ClipboardIdentity();
        const GUID recoveryIdentity = m_recoveryBinaryIdentity;
        FB::Doc::RecoveryBinarySnapshot binaryBefore;
        const bool capturedBinaries = m_doc->CaptureRecoveryBinaries(binaryBefore);
        const std::wstring png = L"iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+jD1sAAAAASUVORK5CYII=";
        const std::wstring otherPng = L"iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNgYAAAAAMAASsJTYQAAAAASUVORK5CYII=";
        const std::wstring start =
            LR"(<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:link="http://www.w3.org/1999/xlink">)";
        const std::wstring titleInfo = LR"(<description><title-info><genre>prose</genre>
            <author><first-name>Alice</first-name><last-name>Smith</last-name></author><book-title>First</book-title>
            <coverpage><image link:href="#cover.png"/></coverpage><lang>en</lang></title-info>
            <document-info><author><nickname>Producer</nickname></author><date>2026-01-01</date>
            <id>fixture-id</id><version>2.0</version></document-info></description>)";
        const std::wstring body = LR"(<body><title><p>Body heading</p></title>
            <section id="chapter_n_1" xml:lang="en"><title><p>Chapter one</p></title><!-- retain this -->
                <image link:href="#cover.png"/><p><a type="note" link:href="#n1">[1]</a>
                <a type="note" link:href="#n1">[1]</a><a link:href="#chapter_n_1">ordinary</a>
                <a link:href="https://example.test/#n1">external</a></p></section>
            <section id="chapter2"><title><p>Chapter two</p></title><p>Second part</p></section></body>
            <body name="notes"><section id="n1"><p>First note <a type="note" link:href="#n2">[2]</a></p></section></body>
            <body name="comments"><section id="n2"><image link:href="#note.png"/>
                <p>Second note <a type="note" link:href="#n1">[1]</a></p></section>
                <section id="unused"><p>Unused comment</p></section></body>)";
        auto binary = [](const wchar_t* id, const std::wstring& data) {
            return std::wstring(L"<binary id=\"") + id + L"\" content-type=\"image/png\">" + data + L"</binary>";
        };
        const std::wstring close = L"</FictionBook>";
        const std::wstring styles = LR"(<stylesheet type="text/css">p { color: navy; }</stylesheet><stylesheet type="text/plain">A secondary stylesheet</stylesheet>)";
        const auto firstXml = start + styles + titleInfo + body + binary(L"cover.png", png) + binary(L"note.png", png) +
            binary(L"unused.png", png) + close;
        const auto secondXml = start + styles +
            substitute(substitute(titleInfo, L"Alice", L"Amanda"), L"First", L"Second") + body +
            binary(L"cover.png", otherPng) + binary(L"note.png", png) + close;
        const auto externalSource = prefix + L".second-source.fb2";
        Load({{}, secondXml})->save(externalSource.c_str());
        const auto secondBefore = xmlText(Load({externalSource, {}}));
        const std::vector<Source> inputs{{sourcePath, firstXml}, {externalSource, {}}};
        const auto fromUnsaved = Merge({{sourcePath, activeBefore}, inputs.back()}, 0);
        check("merge-uses-unsaved-snapshot", matches(fromUnsaved.document, L"//f:p[contains(., 'OAriginal source file.')]") == 1);
        const auto merged = Merge(inputs, 0);
        const auto combined = merged.document;
        Validate(combined, schema);
        check("merge-wrappers", matches(combined, L"/f:FictionBook/f:body[1]/f:section") == 2);
        check("merge-aux-body-groups", matches(combined, L"/f:FictionBook/f:body[1][not(@name)]") == 1 &&
            merged.auxiliaryBodyCount == 2 && merged.idChanges.size() == merged.renamedIds &&
            matches(combined, L"//f:body[@name='notes']") == 1 &&
            matches(combined, L"//f:body[@name='comments']") == 1 &&
            matches(combined, L"//f:body[@name='notes']/f:section[1][@id='n1']") == 1 &&
            matches(combined, L"//f:body[@name='notes']/f:section[2][@id='fb2_2_n1']") == 1);
        check("merge-id-collisions", merged.renamedIds >= 4 &&
            matches(combined, L"//f:section[@id='chapter_n_1']") == 1 &&
            matches(combined, L"//f:a[@l:href='#n1'][@type='note']") == 3 &&
            matches(combined, L"//f:a[@l:href='https://example.test/#n1']") == 2);
        check("merge-comments-and-languages", matches(combined, L"//comment()[.=' retain this ']") == 2 &&
            matches(combined, L"//f:section[@xml:lang='en']") >= 2 &&
            matches(combined, L"//f:body[@name='comments']/f:section") == 4);
        check("merge-distinct-authors", matches(combined, L"//f:title-info/f:author") == 2 &&
            matches(combined, L"//f:document-info/f:author") == 1 &&
            matches(combined, L"//f:document-info/f:id[.='fixture-id']") == 0);
        const auto renamedTitle = Merge(inputs, 1, {}, L"Collected titles");
        check("merge-override-title-and-primary-metadata",
            matches(renamedTitle.document, L"//f:title-info/f:book-title[.='Collected titles']") == 1 &&
            matches(renamedTitle.document, L"//f:coverpage/f:image[@l:href='#fb2_2_cover.png']") == 1);
        check("merge-css", matches(combined, L"//f:stylesheet[.='p { color: navy; }']") == 1 &&
            matches(combined, L"//f:stylesheet[@type='text/plain'][.='A secondary stylesheet']") == 1);
        check("merge-binary-bytes", xmlText(combined).find(otherPng) != std::wstring::npos &&
            matches(combined, L"//f:image[@l:href='#cover.png']") >= 2 &&
            matches(combined, L"//f:binary[.='" + png + L"']") >= 2);
        const auto coverOnly = substitute(secondXml, L"<image link:href=\"#cover.png\"/><p>", L"<p>");
        const auto coverMerge = Merge({inputs.front(), {{}, coverOnly}}, 0);
        Validate(coverMerge.document, schema);
        check("merge-secondary-cover", xmlText(coverMerge.document).find(otherPng) != std::wstring::npos &&
            matches(coverMerge.document, L"/f:FictionBook/f:body[1]/f:section[2]//f:image") >= 1);
        check("binary-hash-compares-bytes", BinarySha256(png) == BinarySha256(L"\r\n" + png) &&
            BinarySha256(png) != BinarySha256(otherPng));
        check("merge-conflicting-css-rejected", rejected([&] {
            Merge({{{}, substitute(firstXml, L"color: navy", L"color: red")}, inputs.back()}, 0);
        }));
        const auto titledAuxiliary = [](std::wstring text, const std::wstring& heading) {
            const std::wstring opening = L"<body name=\"notes\">";
            text.replace(text.find(opening), opening.size(),
                L"<body name=\"appendix\" xml:lang=\"en\"><title><p>" + heading +
                L"</p></title><epigraph><p>Note epigraph</p></epigraph>");
            return text;
        };
        const auto customFirst = titledAuxiliary(firstXml, L"Annotations");
        const auto customSecond = substitute(titledAuxiliary(secondXml, L"Annotations"),
            L"<body name=\"appendix\" xml:lang=\"en\"><title>",
            L"<body name=\"appendix\" xml:lang=\"en\"><image link:href=\"#cover.png\"/><title>");
        CString alternatePrefix(customSecond.c_str());
        alternatePrefix.Replace(L"xmlns:link=", L"xmlns:ref=");
        alternatePrefix.Replace(L"link:href", L"ref:href");
        const auto custom = Merge({{{}, customFirst}, {{}, alternatePrefix.GetString()}}, 0);
        Validate(custom.document, schema);
        std::vector<std::wstring> semanticWarnings;
        ValidateSemantics(custom.document, {}, semanticWarnings);
        check("merge-custom-note-body", matches(custom.document, L"//f:body[@name='appendix'][@xml:lang='en']") == 1 &&
            matches(custom.document, L"//f:body[@name='appendix']/f:title") == 1 &&
            matches(custom.document, L"//f:body[@name='appendix']/f:image[@l:href='#fb2_2_cover.png']") == 1 &&
            matches(custom.document, L"//f:body[@name='appendix']/f:epigraph") == 2 &&
            matches(custom.document, L"//f:body[@name='appendix']/f:section") == 2);
        check("merge-conflicting-aux-title", rejected([&] {
            Merge({{{}, customFirst}, {{}, titledAuxiliary(secondXml, L"Other heading")}}, 0);
        }));
        check("merge-conflicting-aux-language", rejected([&] {
            Merge({{{}, customFirst}, {{}, substitute(customSecond, L"appendix\" xml:lang=\"en", L"appendix\" xml:lang=\"ru")}}, 0);
        }));
        for (const auto* invalidTarget : {L"chapter2", L"missing-note"}) {
            const auto bad = substitute(firstXml, L"link:href=\"#n1\"", (std::wstring(L"link:href=\"#") + invalidTarget + L"\"").c_str());
            check(invalidTarget[0] == L'c' ? "note-to-main-rejected" : "missing-note-rejected",
                rejected([&] { Validate(Load({{}, bad}), schema); }) &&
                rejected([&] { ValidateSemantics(Load({{}, bad}), {}, semanticWarnings); }));
        }

        auto part = Split(inputs.front(), 0);
        auto next = Split(inputs.front(), 1);
        Validate(part.document, schema);
        Validate(next.document, schema);
        check("split-transitive-notes", matches(part.document, L"//f:body[@name='notes']/f:section[@id='n1']") == 1 &&
            matches(part.document, L"//f:body[@name='comments']/f:section[@id='n2']") == 1 &&
            matches(part.document, L"//f:section[@id='unused']") == 0 &&
            matches(next.document, L"//f:body[@name='notes']") == 0);
        check("split-binary-closure", matches(part.document, L"//f:binary") == 2 &&
            matches(next.document, L"//f:binary[@id='cover.png']") == 1 &&
            matches(part.document, L"//f:binary[@id='unused.png']") == 0);
        check("split-part-identity", xmlText(part.document) != xmlText(next.document) &&
            matches(part.document, L"//f:book-title[.='First']") == 0 &&
            matches(part.document, L"//f:document-info/f:id[.='fixture-id']") == 0);
        check("split-cross-link-rejected", rejected([&] {
            Split({{}, substitute(firstXml, L"link:href=\"#chapter_n_1\"", L"link:href=\"#chapter2\"")}, 0);
        }));
        check("duplicate-input-id-rejected", rejected([&] {
            Merge({{{}, substitute(firstXml, L"id=\"chapter2\"", L"id=\"chapter_n_1\"")}, inputs.back()}, 0);
        }));
        check("dtd-rejected", rejected([&] { Load({{}, L"<!DOCTYPE FictionBook [<!ENTITY test 'text'>]>" + firstXml}); }));
        check("source-target-rejected", rejected([&] { WriteOutput(merged, sourcePath, inputs, schema, true); }));
        const auto alias = prefix + L".alias.fb2";
        const bool aliased = ::CreateHardLinkW(alias.c_str(), sourcePath.c_str(), nullptr) != FALSE;
        check("source-hard-link-rejected", aliased && rejected([&] { CheckOutputTarget(alias, inputs, true); }));
        if (aliased) ::DeleteFileW(alias.c_str());

        const auto destination = prefix + L".merged.fb2";
        {
            StagedOutput staged(merged, destination, inputs, schema, false);
            check("cancel-before-commit", rejected([&] { staged.Commit([] { return true; }); }) &&
                ::GetFileAttributesW(destination.c_str()) == INVALID_FILE_ATTRIBUTES);
        }
        WriteOutput(merged, destination, inputs, schema, false);
        const auto reopened = Load({destination, {}});
        Validate(reopened, schema);
        check("published-round-trip", matches(reopened, L"/f:FictionBook/f:body[1]/f:section") == 2 &&
            xmlText(reopened).find(otherPng) != std::wstring::npos);
        const auto published = xmlText(reopened);
        check("overwrite-requires-consent", rejected([&] { WriteOutput(part, destination, inputs, schema, false); }) &&
            xmlText(Load({destination, {}})) == published);
        WriteOutput(part, destination, inputs, schema, true);
        check("confirmed-replacement", matches(Load({destination, {}}), L"/f:FictionBook/f:body[1]/f:section") == 1);
        const auto occupied = prefix + L".occupied.fb2";
        {
            StagedOutput staged(merged, occupied, inputs, schema, false);
            const bool occupiedByAnotherProcess = ::CopyFileW(sourcePath.c_str(), occupied.c_str(), TRUE) != FALSE;
            check("concurrent-destination-preserved", occupiedByAnotherProcess && rejected([&] { staged.Commit(); }) &&
                xmlText(Load({occupied, {}})) == sourceBefore);
        }
        check("refused-write", rejected([&] { WriteOutput(part, prefix + L"\\missing\\part.fb2", inputs, schema, false); }));
        const auto changedDestination = prefix + L".changed.fb2";
        check("changed-destination-fixture", ::CopyFileW(sourcePath.c_str(), changedDestination.c_str(), TRUE) != FALSE);
        {
            StagedOutput staged(part, changedDestination, inputs, schema, true);
            const bool replaced = ::CopyFileW(externalSource.c_str(), changedDestination.c_str(), FALSE) != FALSE;
            check("changed-existing-destination-preserved", replaced && rejected([&] { staged.Commit(); }) &&
                xmlText(Load({changedDestination, {}})) == secondBefore);
        }
        const auto firstPublished = prefix + L".failure-part1.fb2";
        const auto protectedDestination = prefix + L".failure-part2.fb2";
        check("second-part-fixture", ::CopyFileW(sourcePath.c_str(), protectedDestination.c_str(), TRUE) != FALSE);
        {
            StagedOutput firstStage(part, firstPublished, inputs, schema, false);
            StagedOutput secondStage(next, protectedDestination, inputs, schema, true);
            firstStage.Commit();
            const HANDLE locked = ::CreateFileW(protectedDestination.c_str(), GENERIC_READ, FILE_SHARE_READ,
                nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            CHandle lock(locked == INVALID_HANDLE_VALUE ? nullptr : locked);
            check("failure-after-first-part", locked != INVALID_HANDLE_VALUE &&
                rejected([&] { secondStage.Commit(); }) &&
                xmlText(Load({protectedDestination, {}})) == sourceBefore &&
                matches(Load({firstPublished, {}}), L"//f:section[@id='chapter_n_1']") == 1);
        }
        const auto cancelFirst = prefix + L".cancel-part1.fb2";
        const auto cancelSecond = prefix + L".cancel-part2.fb2";
        {
            StagedOutput firstStage(part, cancelFirst, inputs, schema, false);
            StagedOutput secondStage(next, cancelSecond, inputs, schema, false);
            firstStage.Commit();
            check("cancel-after-first-part", rejected([&] { secondStage.Commit([] { return true; }); }) &&
                ::GetFileAttributesW(cancelSecond.c_str()) == INVALID_FILE_ATTRIBUTES &&
                matches(Load({cancelFirst, {}}), L"//f:section[@id='chapter_n_1']") == 1);
        }
        WIN32_FIND_DATAW temporary{};
        const auto pattern = prefix.substr(0, prefix.find_last_of(L"\\/") + 1) + L"fbe*.tmp";
        const HANDLE leftover = ::FindFirstFileW(pattern.c_str(), &temporary);
        check("no-leftover-output-temps", leftover == INVALID_HANDLE_VALUE && ::GetLastError() == ERROR_FILE_NOT_FOUND);
        if (leftover != INVALID_HANDLE_VALUE) ::FindClose(leftover);
        check("source-and-editor-unchanged", xmlText(Load({sourcePath, {}})) == sourceBefore &&
            xmlText(Load({externalSource, {}})) == secondBefore &&
            IsSourceActive() && readActiveSource() == activeBefore && DocChanged() == dirtyBefore);
        FB::Doc::RecoveryBinarySnapshot binaryAfter;
        check("editor-identity-history-and-recovery-unchanged",
            ::IsEqualGUID(m_doc->ClipboardIdentity(), documentIdentity) &&
            ::IsEqualGUID(m_recoveryBinaryIdentity, recoveryIdentity) &&
            m_doc->DocRelChanged() == recoveryDirtyBefore && !m_doc->RecoverySnapshotInProgress() &&
            m_source.SendMessage(SCI_GETUNDOACTIONS) == undoActions &&
            m_source.SendMessage(SCI_GETUNDOCURRENT) == undoPosition &&
            m_source.SendMessage(SCI_CANUNDO) && m_source.SendMessage(SCI_CANREDO) &&
            capturedBinaries && m_doc->CaptureRecoveryBinaries(binaryAfter) &&
            FB::Doc::SameRecoveryBinaries(binaryBefore, binaryAfter));
        m_source.SendMessage(SCI_UNDO);
        if (readActiveSource() != pristine) throw _com_error(E_UNEXPECTED);
        ShowView(BODY);

        // Use the editor's normal load, save and close commands. Compare the
        // namespace-qualified XML tree independently of formatting and prefixes.
        auto signature = [](const MSXML2::IXMLDOMDocument2Ptr& document) {
            using XmlNode = MSXML2::IXMLDOMNodePtr;
            std::vector<std::wstring> result;
            const auto string = [](const _bstr_t& value) {
                const auto* buffer = static_cast<const wchar_t*>(value);
                return buffer ? std::wstring(buffer, value.length()) : std::wstring{};
            };
            const auto name = [&](const XmlNode& node) {
                return string(node->namespaceURI) + L"|" + string(node->baseName);
            };
            const auto visit = [&](auto&& self, const XmlNode& node) -> void {
                if (node->nodeType != MSXML2::NODE_ELEMENT) {
                    const auto text = _bstr_t(node->nodeValue);
                    auto value = string(text);
                    if (node->nodeType == MSXML2::NODE_TEXT && name(XmlNode(node->parentNode)) != L"http://www.gribuser.ru/xml/fictionbook/2.0|stylesheet") {
                        const auto space = [](wchar_t ch) { return ch == L' ' || ch == L'\r' || ch == L'\n' || ch == L'\t'; };
                        std::wstring collapsed;
                        for (const auto ch : value) {
                            if (!space(ch)) collapsed += ch;
                            else if (collapsed.empty() || collapsed.back() != L' ') collapsed += L' ';
                        }
                        value = std::move(collapsed);
                    }
                    if (value.find_first_not_of(L" \r\n\t") != std::wstring::npos)
                        result.push_back(std::to_wstring(node->nodeType) + L":" + std::move(value));
                    return;
                }
                result.push_back(L"+" + name(node));
                std::map<std::wstring, std::wstring> attributes;
                for (long n = 0; n < node->attributes->length; ++n) {
                    const XmlNode attribute = node->attributes->item[n];
                    if (string(attribute->namespaceURI) == L"http://www.w3.org/2000/xmlns/") continue;
                    attributes.emplace(name(attribute), string(_bstr_t(attribute->nodeValue)));
                }
                for (const auto& [key, value] : attributes) result.push_back(L"@" + key + L"=" + value);
                if (string(node->baseName) == L"binary") {
                    const auto bytes = BinarySha256(string(node->text));
                    result.emplace_back(bytes.begin(), bytes.end());
                } else {
                    for (XmlNode child = node->firstChild; child; child = child->nextSibling) self(self, child);
                }
                result.push_back(L"-");
            };
            visit(visit, XmlNode(document->documentElement));
            return result;
        };
        const auto editorRoundTrip = [&](const Result& result, const std::wstring& path, bool verifyNavigation) {
            WriteOutput(result, path, inputs, schema, false);
            const auto original = Load({path, {}});
            Validate(original, schema);
            const auto expected = signature(original);
            if (LoadFile(path.c_str()) != OK || !m_doc || !m_doc->m_body.Document()) return false;
            if (matches(original, L"//comment()[.=' retain this ']") != 0) {
                const auto visualBody = FBELinkNavigation::GetEditableBody(m_doc->m_body.Document());
                const CString html(visualBody ? static_cast<const wchar_t*>(_bstr_t(visualBody->innerHTML)) : L"");
                check("editor-comment-in-visual-tree", html.Find(L"retain this") >= 0);
                check("editor-comment-in-analysis-snapshot", matches(m_doc->CreateDOMForAnalysis(),
                    L"//comment()[.=' retain this ']") == matches(original, L"//comment()[.=' retain this ']"));
            }
            if (verifyNavigation) {
                const auto visual = m_doc->m_body.Document();
                const auto bodyElement = FBELinkNavigation::GetEditableBody(visual);
                if (!bodyElement) return false;
                const auto anchors = MSHTML::IHTMLElement2Ptr(bodyElement)->getElementsByTagName(L"A");
                bool note = false, ordinary = false;
                for (long i = 0; i < anchors->length; ++i) {
                    const MSHTML::IHTMLElementPtr anchor(anchors->item(i, 0));
                    const CString target = FBELinkNavigation::GetInternalLinkTargetId(visual, anchor);
                    if (!note && target == L"n1") note = m_doc->m_body.NavigateInternalLink(anchor, L"n1");
                    if (!ordinary && target == L"chapter_n_1") ordinary = m_doc->m_body.NavigateInternalLink(anchor, L"chapter_n_1");
                }
                check("editor-note-and-ordinary-navigation", note && ordinary);
            }
            if (SaveFile(false) != OK) return false;
            BOOL handled = TRUE;
            OnFileClose(0, ID_FILE_CLOSE, nullptr, handled);
            if (m_document_session.HasDocument()) return false;
            if (verifyNavigation) {
                const HMENU fileMenu = ::GetSubMenu(m_MenuBar.GetMenu(), 0);
                const auto enabled = [fileMenu](UINT command) {
                    const auto state = ::GetMenuState(fileMenu, command, MF_BYCOMMAND);
                    return state != static_cast<UINT>(-1) && (state & (MF_DISABLED | MF_GRAYED)) == 0;
                };
                check("fb2-commands-enabled-without-document", enabled(ID_FILE_MERGE_FB2) && enabled(ID_FILE_SPLIT_FB2) &&
                    ::SendMessageW(m_CmdToolbar, TB_ISBUTTONENABLED, ID_FILE_MERGE_FB2, 0) != FALSE);
            }
            if (LoadFile(path.c_str()) != OK || !m_doc || !m_doc->m_body.Document()) return false;
            const auto saved = Load({path, {}});
            Validate(saved, schema);
            ValidateSemantics(saved, {}, semanticWarnings);
            const auto actual = signature(saved);
            if (expected != actual) {
                const auto first = std::mismatch(expected.begin(), expected.end(), actual.begin(), actual.end());
                CStringA difference;
                difference.Format("roundtrip-difference index=%zu expected=%ls actual=%ls\n",
                    static_cast<size_t>(first.first - expected.begin()),
                    first.first == expected.end() ? L"<end>" : first.first->c_str(),
                    first.second == actual.end() ? L"<end>" : first.second->c_str());
                write(difference);
                return false;
            }
            return true;
        };
        check("editor-merge-roundtrip", editorRoundTrip(merged, prefix + L".editor-merge.fb2", true));
        check("editor-custom-note-roundtrip", editorRoundTrip(custom, prefix + L".editor-custom.fb2", true));
        check("editor-split-first-roundtrip", editorRoundTrip(part, prefix + L".editor-part1.fb2", false));
        check("editor-split-second-roundtrip", editorRoundTrip(next, prefix + L".editor-part2.fb2", false));
        // Probe the relative link already published by older versions. New
        // exports must never produce this link, regardless of its round-trip.
        const auto relativePath = prefix + L".editor-cross-link.fb2";
        const auto escaped = substitute(xmlText(part.document), L"#chapter_n_1", L"Part%202.fb2#chapter2");
        Load({{}, escaped})->save(relativePath.c_str());
        const bool savedRelative = LoadFile(relativePath.c_str()) == OK && SaveFile(false) == OK;
        check("editor-relative-link-probe-ran", savedRelative);
        if (savedRelative) {
            const auto saved = Load({relativePath, {}});
            write(matches(saved, L"//f:a[@l:href='Part%202.fb2#chapter2']") == 1
                ? "relative_link_preserved=yes\n" : "relative_link_preserved=no\n");
        }
        wchar_t corpus1[MAX_PATH]{}, corpus2[MAX_PATH]{};
        const DWORD corpus1Length = ::GetEnvironmentVariableW(L"FBE_FB2_OPERATIONS_CORPUS_1", corpus1, _countof(corpus1));
        const DWORD corpus2Length = ::GetEnvironmentVariableW(L"FBE_FB2_OPERATIONS_CORPUS_2", corpus2, _countof(corpus2));
        if (corpus1Length && corpus1Length < _countof(corpus1) && corpus2Length && corpus2Length < _countof(corpus2)) {
            const std::vector<Source> corpus{{corpus1, {}}, {corpus2, {}}};
            const auto corpusResult = Merge(corpus, 0);
            const auto corpusPath = prefix + L".corpus-merge.fb2";
            WriteOutput(corpusResult, corpusPath, corpus, schema, false);
            const auto corpusSaved = Load({corpusPath, {}});
            Validate(corpusSaved, schema);
            ValidateSemantics(corpusSaved, {}, semanticWarnings);
            check("corpus-merge-published-and-opened", matches(corpusSaved, L"/f:FictionBook/f:body[1]/f:section") == 2 &&
                LoadFile(corpusPath.c_str()) == OK && m_doc && m_doc->m_body.Document() != nullptr);
        }
    } catch (const Error& error) {
        write(CStringA(CString(error.message.c_str())) + "\n");
        passed = false;
    } catch (const _com_error& error) {
        CStringA line;
        line.Format("HRESULT=0x%08lX\n", static_cast<unsigned long>(error.Error()));
        write(line);
        passed = false;
    }
    write(passed ? "result=PASS\n" : "result=FAIL\n");
    output.Close();
    ::PostQuitMessage(passed ? 0 : 1);
    return 0;
}
