if (IsFbeTestScenario(L"fb2-operations-split-history-restored")) {
    const std::wstring prefix = static_cast<const wchar_t*>(AU::_ARGS.source_memory_benchmark_path);
    const std::wstring restoredReportSuffix = L".history-restored";
    const bool passed = prefix.size() > restoredReportSuffix.size() &&
        prefix.compare(prefix.size() - restoredReportSuffix.size(), restoredReportSuffix.size(), restoredReportSuffix) == 0 &&
        Fb2Operations::TestSplitPatternHistory(m_hWnd,
            prefix.substr(0, prefix.size() - restoredReportSuffix.size()) + L".profile-settings");
    const CStringA evidence = passed ? "split-template-history-and-profile-after-restart=1\nresult=PASS\n" :
        "split-template-history-and-profile-after-restart=0\nresult=FAIL\n";
    output.Write(evidence, static_cast<DWORD>(evidence.GetLength()));
    output.Close();
    ::PostQuitMessage(passed ? 0 : 1);
    return 0;
}
if (IsFbeTestScenario(L"fb2-operations-localized-layout")) {
    constexpr wchar_t environment[] = L"FBE_NEXT_UI_LOCALE";
    struct RestoreLocale {
        wchar_t name[LOCALE_NAME_MAX_LENGTH]{};
        RestoreLocale() { ::GetEnvironmentVariableW(L"FBE_NEXT_UI_LOCALE", name, _countof(name)); }
        ~RestoreLocale() {
            ::SetEnvironmentVariableW(L"FBE_NEXT_UI_LOCALE", name[0] ? name : nullptr);
            FbeResetRuntimeLocalization();
        }
    } restoreLocale;
    constexpr LPCWSTR locales[] = {L"en-US", L"ru-RU", L"uk-UA", L"de-DE", L"fr-FR", L"es-ES",
        L"it-IT", L"pl-PL", L"pt-PT", L"nl-NL", L"cs-CZ", L"bg-BG"};
    const InterfacePalette originalPalette = ThemeManager::GetNamedPalette();
    bool passed = ThemeManager::SetNamedPalette(INTERFACE_PALETTE_GRAPHITE);
    for (const auto locale : locales) {
        const auto started = ::GetTickCount64();
        const bool localeSet = ::SetEnvironmentVariableW(environment, locale) != FALSE;
        FbeResetRuntimeLocalization();
        std::wstring mergeFailure, splitFailure;
        const bool mergeFits = localeSet && Fb2Operations::TestDialogLayout(m_hWnd, false, mergeFailure);
        const bool splitFits = localeSet && Fb2Operations::TestDialogLayout(m_hWnd, true, splitFailure);
        const bool fits = FbeIsRuntimeLocaleInstalled(locale) && mergeFits && splitFits;
        CStringA evidence;
        evidence.Format("fb2-dialog-localized-layout-%ls=%d\nlocale-layout-ms=%llu\n",
            locale, fits, ::GetTickCount64() - started);
        if (!mergeFits) evidence += CStringA("merge=") + CStringA(mergeFailure.c_str()) + "\n";
        if (!splitFits) evidence += CStringA("split=") + CStringA(splitFailure.c_str()) + "\n";
        output.Write(evidence, static_cast<DWORD>(evidence.GetLength()));
        passed = passed && fits;
    }
    ThemeManager::SetNamedPalette(originalPalette);
    const CStringA evidence = passed ? "result=PASS\n" : "result=FAIL\n";
    output.Write(evidence, static_cast<DWORD>(evidence.GetLength()));
    output.Close();
    ::PostQuitMessage(passed ? 0 : 1);
    return 0;
}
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
    auto substitute = FBE_COVERAGE_LAMBDA(std::wstring value, const wchar_t* from, const wchar_t* to) {
        const auto position = value.find(from);
        if (position == std::wstring::npos) throw _com_error(E_UNEXPECTED);
        value.replace(position, wcslen(from), to);
        return value;
    };
    try {
        if (!m_doc) throw _com_error(E_UNEXPECTED);
        check("dialog-helpers", TestDialogHelpers());
        check("file-filter-labels-show-unchanged-masks",
            ModernFileDialog::FilterLabel(L"Books", L"*.fb2;*.fbd") == L"Books (*.fb2; *.fbd)" &&
            ModernFileDialog::FilterLabel(L"Text report (*.txt)", L"*.txt") == L"Text report (*.txt)" &&
            ModernFileDialog::FilterLabel(L"All files", L"*.*") == L"All files (*.*)");
        const std::wstring sourcePath = static_cast<const wchar_t*>(m_doc->m_filename);
        const std::wstring prefix = static_cast<const wchar_t*>(AU::_ARGS.source_memory_benchmark_path);
        const CString schemaFile = U::GetProgDirFile(L"FictionBook.xsd");
        const std::wstring schema = static_cast<const wchar_t*>(schemaFile);
        if (::GetFileAttributesW((prefix + L".roots").c_str()) != INVALID_FILE_ATTRIBUTES)
            check("batch-directory-changes-and-partial-publication",
                TestBatchDirectoryChanges(prefix + L".roots", schema));
        wchar_t batchOnly[2]{};
        if (::GetEnvironmentVariableW(L"FBE_FB2_OPERATIONS_BATCH_ONLY", batchOnly, _countof(batchOnly)) == 1 &&
            batchOnly[0] == L'1') {
            write(passed ? "result=PASS\n" : "result=FAIL\n");
            output.Close();
            ::PostQuitMessage(passed ? 0 : 1);
            return 0;
        }
        const auto sourceBefore = xmlText(Load({sourcePath, {}}));
        wchar_t zipInputPath[MAX_PATH]{};
        const auto zipPathLength = ::GetEnvironmentVariableW(L"FBE_FB2_OPERATIONS_ZIP_FIXTURE", zipInputPath, _countof(zipInputPath));
        if (zipPathLength && zipPathLength < _countof(zipInputPath)) {
            const auto zipBooks = ListZipSources(zipInputPath);
            if (zipBooks.size() != 3) throw _com_error(E_UNEXPECTED);
            check("zip-fb2-selection-filters-unsafe-entries-and-distinguishes-duplicates",
                zipBooks[0].archiveEntry && zipBooks[1].archiveEntry && zipBooks[2].archiveEntry &&
                zipBooks[0].archiveEntry->path == zipBooks[1].archiveEntry->path &&
                zipBooks[0].archiveEntry->occurrence != zipBooks[1].archiveEntry->occurrence &&
                Analyze(zipBooks[0]).title == L"Archive first" && Analyze(zipBooks[1]).title == L"Archive duplicate" &&
                Analyze(zipBooks[2]).title == L"Archive second" && rejected([&] { Load({zipInputPath, {}}); }));
            const auto mergedZip = Merge({zipBooks[0], zipBooks[2]}, 0);
            const auto splitZip = Split(zipBooks[1], 0);
            const auto zipOutput = prefix + L".compressed.fb2.zip";
            WriteOutput(mergedZip, zipOutput, zipBooks, schema, false, [] { return false; });
            const auto writtenEntries = ListZipSources(zipOutput);
            const auto loadedZip = Load({zipOutput, {}});
            Validate(loadedZip, schema);
            check("zip-fb2-merge-and-split-roundtrip",
                writtenEntries.size() == 1 && matches(loadedZip, L"/f:FictionBook/f:body[1]/f:section") == 2 &&
                matches(splitZip.document, L"//f:book-title[contains(., 'Archive duplicate')]") == 1 &&
                rejected([&] { WriteOutput(splitZip, zipInputPath, zipBooks, schema, true); }));
            auto oversized = *zipBooks[0].archiveEntry;
            oversized.path = L"oversized.fb2";
            oversized.uncompressedSize = FbeArchive::kMaximumDocumentBytes + 1;
            FbeArchive::Error archiveError;
            const auto rejectedPath = prefix + L".oversized.fb2.zip";
            check("zip-fb2-writer-rejects-oversized-entry", !FbeArchive::WriteZipDocument(rejectedPath.c_str(),
                oversized, nullptr, archiveError) && archiveError.code == FbeArchive::ErrorCode::EntryTooLarge &&
                ::GetFileAttributesW(rejectedPath.c_str()) == INVALID_FILE_ATTRIBUTES);
        }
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
        check("batch-preview-execution-conflicts-and-split-profiles",
            TestBatchDialog(m_hWnd, prefix + L".batch", schema, firstXml, secondXml));
        const Source withHistory{sourcePath, substitute(firstXml, L"<version>2.0</version>",
            L"<version>2.0</version><history><!-- retained history note --><p>Original edition history</p></history>")};
        const auto namedPart = Split(withHistory, {{1}, SplitContext::Parents, L"New volume", {}, false});
        const auto referencedCoverPart = Split(withHistory, {{0}, SplitContext::Parents, {}, {}, false});
        Validate(namedPart.document, schema);
        Validate(referencedCoverPart.document, schema);
        check("split-output-title-new-history-and-unused-cover-removal",
            matches(namedPart.document, L"//f:book-title[.='New volume']") == 1 &&
            matches(namedPart.document, L"//f:document-info/f:history[f:p[contains(.,'Created by splitting')]]") == 1 &&
            matches(namedPart.document, L"//f:history/comment()[.=' retained history note ']") == 1 &&
            matches(namedPart.document, L"//f:history/f:p[.='Original edition history']") == 0 &&
            matches(namedPart.document, L"//f:coverpage | //f:binary") == 0 &&
            matches(referencedCoverPart.document, L"//f:coverpage") == 0 &&
            matches(referencedCoverPart.document, L"//f:binary[@id='cover.png' or @id='note.png']") == 2);
        const Source linkedHistory{sourcePath, substitute(substitute(withHistory.xml, L"<p>Original edition history",
            L"<p id='history-entry'>Original edition history"), L"<p>Second part</p>",
            L"<p><a link:href='#history-entry'>Earlier edition</a></p>")};
        const auto historyPart = Split(linkedHistory, {{1}, SplitContext::Parents, {}});
        Validate(historyPart.document, schema);
        check("split-history-preserves-paragraph-targets", matches(historyPart.document, L"//f:history/f:p[@id='history-entry']") == 1 &&
            matches(historyPart.document, L"//f:a[@l:href='#history-entry']") == 1 &&
            matches(historyPart.document, L"//f:history/f:p[contains(.,'Created by splitting')]") == 1);
        const Source bigCover{sourcePath, substitute(firstXml, binary(L"cover.png", png).c_str(),
            binary(L"cover.png", std::wstring(20000, L'A')).c_str())};
        const auto sizedCoverAll = PlanSplitBySize(bigCover, 12000);
        const auto sizedCoverFirst = PlanSplitBySize(bigCover, 12000, {}, SplitCoverMode::FirstPart);
        check("split-size-counts-cover-only-on-requested-parts",
            sizedCoverAll.size() == 2 && sizedCoverAll[1].exceedsTarget &&
            sizedCoverFirst.size() == 2 && sizedCoverFirst[0].exceedsTarget && sizedCoverFirst[0].selection.keepCover &&
            !sizedCoverFirst[1].exceedsTarget && !sizedCoverFirst[1].selection.keepCover &&
            sizedCoverFirst[0].estimatedBytes == sizedCoverAll[0].estimatedBytes);
        const auto nestedXml = substitute(firstXml, L"<p>Second part</p>",
            L"<section id='one'><p>First nested</p><!-- first nested comment --></section>"
            L"<!-- between nested -->"
            L"<section id='two'><p>Second nested</p><!-- second nested comment --></section>");
        auto nestedSplitXml = substitute(nestedXml, L"<section id=\"chapter2\"><title><p>Chapter two</p></title>",
            L"<section id='chapter2' xml:lang='fr'><title><p>Chapter two</p></title>"
            L"<epigraph><p>Parent epigraph</p></epigraph><!-- before nested section -->");
        nestedSplitXml = substitute(nestedSplitXml, L"<p>First nested</p>",
            L"<p>First nested <a type='note' link:href='#n1'>[1]</a></p>");
        const Source nestedSplitSource{sourcePath, nestedSplitXml};
        const auto splitDialogXml = substitute(nestedSplitXml, L"<p>Second nested</p>",
            L"<p>Second nested <a link:href='#one'>Previous section</a></p>");
        check("split-dialog-depth-manual-groups-preview-and-profile-migration",
            TestSplitDialog(m_hWnd, splitDialogXml, schema, prefix + L".profile-settings"));
        const auto nestedParent = Split(nestedSplitSource, {{2}, SplitContext::Parents, {}});
        Validate(nestedParent.document, schema);
        check("split-nested-keeps-parents-and-transitive-dependencies",
            matches(nestedParent.document, L"//f:section[@id='chapter2'][@xml:lang='fr'][f:epigraph]/f:section[@id='one']") == 1 &&
            matches(nestedParent.document, L"//f:section[@id='two'] | //f:section[@id='chapter_n_1']") == 0 &&
            matches(nestedParent.document, L"//f:body[@name='notes']/f:section[@id='n1'] | //f:body[@name='comments']/f:section[@id='n2']") == 2 &&
            matches(nestedParent.document, L"//f:binary[@id='note.png']") == 1);
        const auto nestedShell = Split(nestedSplitSource, {{2}, SplitContext::Shells, {}});
        Validate(nestedShell.document, schema);
        check("split-nested-minimal-parent-shell",
            matches(nestedShell.document, L"//f:section[@id='chapter2'][@xml:lang='fr'][not(f:title or f:epigraph)]/f:section[@id='one']") == 1 &&
            matches(nestedShell.document, L"//f:section[@id='chapter2']/comment()[.=' before nested section ']") == 1);
        const auto nestedFlat = Split(nestedSplitSource, {{2}, SplitContext::Standalone, {}});
        Validate(nestedFlat.document, schema);
        check("split-nested-standalone-inherits-language",
            matches(nestedFlat.document, L"/f:FictionBook/f:body[1]/f:section[@id='one'][@xml:lang='fr']/comment()[.=' first nested comment ']") == 1 &&
            matches(nestedFlat.document, L"/f:FictionBook/f:body[1]/comment()[.=' before nested section '][following-sibling::*[1][@id='one']]") == 1 &&
            matches(nestedFlat.document, L"//f:section[@id='chapter2']") == 0);
        const auto nestedNameOnly = Split(nestedSplitSource, {{2}, SplitContext::NamesOnly, {}});
        check("split-nested-parent-names-used-only-in-title",
            matches(nestedNameOnly.document, L"//f:book-title[starts-with(., 'Chapter two')]") == 1 &&
            matches(nestedNameOnly.document, L"/f:FictionBook/f:body[1]/f:section[@id='one']") == 1);
        const auto nestedGroup = Split(nestedSplitSource, {{2, 3}, SplitContext::Standalone, L"Nested volume"});
        Validate(nestedGroup.document, schema);
        check("split-groups-multiple-nested-sections",
            matches(nestedGroup.document, L"//f:book-title[.='Nested volume']") == 1 &&
            matches(nestedGroup.document, L"/f:FictionBook/f:body[1]/f:section[@id='one' or @id='two']") == 2);
        const auto indexedSourcePath = prefix + L".indexed-split-source.fb2";
        const auto indexedXml = L"<?xml version='1.0' encoding='UTF-8'?><?before-split test?><!-- before root -->" +
            nestedSplitXml + L"<!-- after root --><?after-split test?>";
        Load({{}, indexedXml})->save(indexedSourcePath.c_str());
        const SplitOperation indexedSplit({indexedSourcePath, {}},
            {{{2}, SplitContext::Standalone, L"Projected first", {}, false},
             {{3}, SplitContext::Shells, L"Projected second"}});
        // Replace only this test fixture to detect a second read of the input path.
        Load({{}, firstXml})->save(indexedSourcePath.c_str());
        const auto projectedSecond = indexedSplit.BuildPart(1);
        check("split-cancelled-build-leaves-index-usable", rejected([&] {
            size_t probes = 0;
            indexedSplit.BuildPart(0, [&] { return ++probes == 5; });
        }));
        std::vector<OperationPhase> splitPhases;
        const auto projectedFirst = indexedSplit.BuildPart(0, {}, [&](OperationPhase stage) { splitPhases.push_back(stage); });
        check("split-progress-reports-structure-sections-notes-images-and-validation",
            splitPhases == std::vector<OperationPhase>{OperationPhase::Structure, OperationPhase::Sections,
                OperationPhase::Notes, OperationPhase::Images, OperationPhase::Validate});
        const auto repeated = indexedSplit.BuildPart(1);
        Validate(projectedFirst.document, schema);
        Validate(projectedSecond.document, schema);
        check("split-reuses-one-source-index-in-any-part-order", matches(projectedFirst.document,
            L"/f:FictionBook/f:body[1]/f:section[@id='one'][@xml:lang='fr']") == 1 &&
            matches(projectedSecond.document, L"/f:FictionBook/f:body[1]/f:section[@id='chapter2']/f:section[@id='two']") == 1 &&
            matches(repeated.document, L"//f:section[@id='two']") == 1 &&
            matches(Load({indexedSourcePath, {}}), L"//f:section[@id='one']") == 0);
        check("split-projection-preserves-document-order-and-copies-only-used-content",
            matches(projectedFirst.document, L"/comment()[.=' before root '][following-sibling::f:FictionBook] | /comment()[.=' after root '][preceding-sibling::f:FictionBook]") == 2 &&
            matches(projectedFirst.document, L"/processing-instruction('before-split') | /processing-instruction('after-split')") == 2 &&
            xmlText(projectedFirst.document).find(L"<?xml") == 0 &&
            matches(projectedFirst.document, L"//f:section[@id='two'] | //f:coverpage | //f:binary[@id='unused.png' or @id='cover.png']") == 0 &&
            matches(projectedFirst.document, L"//f:binary[@id='note.png']") == 1);
        const Source crossNested{sourcePath, substitute(nestedSplitXml, L"First nested <a",
            L"First nested <a link:href='#two'>Following section</a> <a")};
        const Source styledNested{sourcePath, substitute(nestedSplitXml, L"p { color: navy; }",
            L"#chapter2 p { color: navy; }")};
        check("split-nested-rejects-omitted-links-and-styled-parent-context",
            rejected([&] { Split(crossNested, {{2}, SplitContext::Parents, {}}); }) &&
            rejected([&] { Split(styledNested, {{2}, SplitContext::Standalone, {}}); }) &&
            rejected([&] { Split(nestedSplitSource, {{1, 2}, SplitContext::Parents, {}}); }));
        const std::vector<SplitSelection> linkParts{
            {{2}, SplitContext::Standalone, L"Source part"}, {{3}, SplitContext::Standalone, L"Target part"},
            {{0}, SplitContext::Standalone, L"Unaffected part"}};
        const auto combinedLinkParts = AdjustSplitLinks(crossNested, linkParts, SplitLinkAction::Combine);
        check("split-link-combines-parts-and-keeps-unrelated-part",
            combinedLinkParts.parts.size() == 2 && combinedLinkParts.parts[0].sections == std::vector<size_t>{2, 3} &&
            combinedLinkParts.parts[0].title == L"Source part" && combinedLinkParts.parts[1].sections == std::vector<size_t>{0});
        for (const auto& selection : combinedLinkParts.parts) Validate(Split(crossNested, selection).document, schema);
        const auto excludedLinkParts = AdjustSplitLinks(crossNested, linkParts, SplitLinkAction::Exclude);
        const auto linkInspection = InspectSplitLinks(crossNested, linkParts);
        check("split-link-excludes-only-parts-that-contain-conflicting-links",
            excludedLinkParts.parts.size() == 2 && excludedLinkParts.parts[0].sections == std::vector<size_t>{3} &&
            excludedLinkParts.parts[1].sections == std::vector<size_t>{0} &&
            linkInspection.conflicts == 1 && linkInspection.affected == excludedLinkParts.excluded &&
            excludedLinkParts.excluded == std::vector<std::wstring>{L"1. Source part"});
        for (const auto& selection : excludedLinkParts.parts) Validate(Split(crossNested, selection).document, schema);
        const Source unlinkSource{sourcePath, substitute(crossNested.xml, L">Following section</a>",
            L">Follow <strong>this section</strong><!-- keep within link --></a>")};
        const auto unlinkPreview = AdjustSplitLinks(unlinkSource, linkParts, SplitLinkAction::Unlink);
        check("split-link-review-keeps-strict-default-until-explicit-approval", unlinkPreview.parts.size() == 3 &&
            unlinkPreview.removals.size() == 1 && unlinkPreview.removals.front().find(L"#two") != std::wstring::npos &&
            rejected([&] { Split(unlinkSource, linkParts.front()); }));
        const auto unlinked = Split(unlinkSource, unlinkPreview.parts.front());
        Validate(unlinked.document, schema);
        check("split-link-removal-preserves-content-and-reports-change",
            unlinked.warnings.size() == 1 && unlinked.warnings.front().find(L"#two") != std::wstring::npos &&
            matches(unlinked.document, L"//f:section[@id='one']/f:p[f:strong[.='this section']]/comment()[.=' keep within link ']") == 1 &&
            matches(unlinked.document, L"//f:a[@l:href='#two']") == 0 &&
            matches(unlinked.document, L"//f:a[@l:href='#n1' and @type='note']") == 2);
        auto invalidApproval = unlinkPreview.parts.front();
        invalidApproval.unlink = {{NoSection, {}}};
        check("split-link-rejects-stale-removal-and-unsafe-attributes", rejected([&] { Split(unlinkSource, invalidApproval); }) &&
            rejected([&] {
                const Source editedLink{sourcePath, substitute(unlinkSource.xml, L"Follow <strong>", L"Read <strong>")};
                Split(editedLink, unlinkPreview.parts.front());
            }) &&
            rejected([&] {
                const Source unsafe{sourcePath, substitute(unlinkSource.xml, L"<a link:href='#two'", L"<a xml:lang='fr' link:href='#two'")};
                AdjustSplitLinks(unsafe, linkParts, SplitLinkAction::Unlink);
            }));
        auto sizedXml = substitute(firstXml, L"<p>Second part</p></section></body>",
            L"<p>Second part</p></section><section id='third'><title><p>Third part</p></title><p>Third section</p></section></body>");
        sizedXml = substitute(sizedXml, binary(L"note.png", png).c_str(), binary(L"note.png", std::wstring(20000, L'A')).c_str());
        const Source sizedSource{sourcePath, sizedXml};
        const auto sizedParts = PlanSplitBySize(sizedSource, 12000);
        const auto singleSizedPart = PlanSplitBySize(sizedSource, 70000);
        check("split-size-counts-shared-data-and-keeps-oversized-section",
            sizedParts.size() == 2 && sizedParts[0].selection.sections == std::vector<size_t>{0} &&
            sizedParts[0].estimatedBytes > 20000 && sizedParts[0].exceedsTarget &&
            sizedParts[1].selection.sections == std::vector<size_t>{1, 2} && !sizedParts[1].exceedsTarget &&
            singleSizedPart.size() == 1 && singleSizedPart[0].estimatedBytes <
                sizedParts[0].estimatedBytes + sizedParts[1].estimatedBytes);
        for (const auto& entry : sizedParts) Validate(Split(sizedSource, entry.selection).document, schema);
        const Source linkedSizeSource{sourcePath, substitute(sizedXml, L"<p>Second note <a",
            L"<p>Second note <a link:href='#third'>Go to third section</a> <a")};
        const auto linkedSizeParts = PlanSplitBySize(linkedSizeSource, 12000);
        check("split-size-keeps-contiguous-span-for-link-through-cyclic-notes",
            linkedSizeParts.size() == 1 && linkedSizeParts[0].exceedsTarget &&
            linkedSizeParts[0].selection.sections == std::vector<size_t>{0, 1, 2});
        for (const auto& entry : linkedSizeParts) Validate(Split(linkedSizeSource, entry.selection).document, schema);
        const Source transitivePartsSource{sourcePath, substitute(linkedSizeSource.xml, L"<p>Third section</p>",
            L"<p><a link:href='#chapter2'>Back to chapter two</a></p>")};
        const auto transitiveParts = AdjustSplitLinks(transitivePartsSource, {{{0}, {}, {}}, {{1}, {}, {}}, {{2}, {}, {}}},
            SplitLinkAction::Combine);
        check("split-link-combines-transitive-targets-through-cyclic-notes", transitiveParts.parts.size() == 1 &&
            transitiveParts.parts[0].sections == std::vector<size_t>{0, 1, 2});
        for (const auto& selection : transitiveParts.parts) Validate(Split(transitivePartsSource, selection).document, schema);
        const Source sharedLinkSource{sourcePath, substitute(sizedXml, L"<p>Body heading</p>",
            L"<p><a link:href='#third'>Go to third section</a></p>")};
        const auto sharedLinkParts = PlanSplitBySize(sharedLinkSource, 12000);
        check("split-size-keeps-main-target-of-shared-body-header",
            sharedLinkParts.size() == 1 && sharedLinkParts[0].selection.sections == std::vector<size_t>{0, 1, 2});
        for (const auto& entry : sharedLinkParts) Validate(Split(sharedLinkSource, entry.selection).document, schema);
        check("split-size-can-cancel", rejected([&] { PlanSplitBySize(sizedSource, 12000, [] { return true; }); }));
        {
            const auto bibliographic = [&](const std::wstring& title, const std::wstring& author,
                const std::wstring& translator, const std::wstring& language, const std::wstring& id) {
                return start + L"<description><title-info><genre>prose</genre><author><first-name>" + author +
                    L"</first-name><last-name>Smith</last-name></author><book-title>" + title + L"</book-title><lang>" +
                    language + L"</lang><src-lang>en</src-lang><translator><nickname>" + translator +
                    L"</nickname></translator><sequence name='Series " + id + L"' number='7'/></title-info>"
                    L"<src-title-info><genre>prose</genre><author><nickname>Source</nickname></author>"
                    L"<book-title>Original " + title + L"</book-title><lang>en</lang><translator><nickname>Original " +
                    translator + L"</nickname></translator></src-title-info>"
                    L"<document-info><author><nickname>Producer</nickname></author><date>2026-01-01</date>"
                    L"<src-url>https://example.test/" + id + L"</src-url>"
                    LR"(<src-url>\Users\Private\book.fb2</src-url><src-url>\\server\Private\book.fb2</src-url><src-url>file:///C:/Private/book.fb2</src-url>)"
                    L"<src-ocr>C:\\Users\\Private\\input.txt</src-ocr><id>" +
                    id + L"</id><version>2.0</version></document-info>"
                    L"<publish-info><publisher>Press " + id + L"</publisher><city>City</city>"
                    L"<year>1998</year><isbn>123</isbn></publish-info></description>"
                    L"<body><section><p>Book text.</p></section></body>" + close;
            };
            const std::vector<Source> fixtures{{{}, bibliographic(L"Alpha", L"Alice", L"Translator A", L"fr", L"alpha")},
                {{}, bibliographic(L"Beta", L"Bob", L"Translator B", L"de", L"beta")}};
            MergePlan plan{{{0, {}, {0}, {}}, {1, {}, {0}, {}}}};
            plan.metadata.edits[static_cast<size_t>(MetadataField::DocumentAuthors)] = L"Collection editor";
            plan.metadata.edits[static_cast<size_t>(MetadataField::SourceUrls)] = L"https://example.test/one\r\nhttps://example.test/two";
            plan.metadata.edits[static_cast<size_t>(MetadataField::SourceOcr)] = L"Collection OCR";
            plan.metadata.edits[static_cast<size_t>(MetadataField::ProgramUsed)] = L"Collection program";
            const auto entry = std::wstring(L"//f:custom-info[@info-type='FBE Next source book (v1)']");
            const auto defaults = Merge(fixtures, 0, {}, {}, &plan);
            Validate(defaults.document, schema);
            check("merge-source-bibliography-disabled-by-default", defaults.sourceMetadata &&
                defaults.sourceMetadata->mode == SourceMetadataMode::None && matches(defaults.document, entry) == 0 &&
                matches(defaults.document, L"//f:title-info/f:translator/f:nickname[.='Translator A']") == 1);
            auto a = Analyze(fixtures[0]), b = Analyze(fixtures[1]);
            const auto briefSummary = PreviewSourceMetadata({&a, &b}, SourceMetadataMode::Brief);
            plan.metadata.sourceBooks = SourceMetadataMode::Brief;
            const auto brief = Merge(fixtures, 0, {}, {}, &plan);
            Validate(brief.document, schema);
            check("merge-source-bibliography-brief-and-creator", briefSummary.books == 2 &&
                briefSummary.authors == 3 && briefSummary.translators == 4 && briefSummary.mode == SourceMetadataMode::Brief &&
                matches(brief.document, entry) == 2 &&
                matches(brief.document, entry + L"[contains(.,'Translator B')][contains(.,'Series beta')][contains(.,'1998')][not(contains(.,'Translator A'))]") == 1 &&
                matches(brief.document, entry + L"[contains(.,'Press beta') or contains(.,'Original Beta') or contains(.,'/version[') or contains(.,'/lang[')]") == 0 &&
                matches(brief.document, L"//f:title-info/f:author[f:last-name='Smith']") == 2 &&
                matches(brief.document, L"//f:document-info[f:author/f:nickname='Collection editor'][f:src-ocr='Collection OCR']"
                    L"[f:program-used='Collection program'][f:date/@value][f:history/f:p][f:id != 'alpha' and f:id != 'beta']/f:src-url") == 2);
            plan.metadata.sourceBooks = SourceMetadataMode::Detailed;
            const auto detailed = Merge(fixtures, 0, {}, {}, &plan);
            Validate(detailed.document, schema);
            check("merge-source-bibliography-detail-and-local-path-redaction", matches(detailed.document, entry) == 2 &&
                matches(detailed.document, entry + L"[contains(.,'Press beta')][contains(.,'Original Beta')][contains(.,'https://example.test/beta')]"
                    L"[contains(.,'/version[1]: 2.0')][contains(.,'/lang[1]: de')][contains(.,'/isbn[1]: 123')]") == 1 &&
                matches(detailed.document, entry + L"[contains(.,'Private')]") == 0 && !detailed.warnings.empty() &&
                matches(detailed.document, L"//f:title-info/f:translator | //f:src-title-info/f:translator") == 0);
            const auto priorRecord = detailed.document->selectSingleNode((entry + L"[contains(.,'Press alpha')]").c_str());
            if (!priorRecord) throw _com_error(E_UNEXPECTED);
            const _bstr_t priorText = priorRecord->text;
            const auto withLegacyPath = std::wstring(static_cast<const wchar_t*>(priorText)) +
                LR"(document-info/src-url[9]: \\Users\\Private\\legacy.fb2)" L"\n"
                LR"(title-info/annotation[1]: Kept literal backslash \\ and a line break\nnext line)" L"\n";
            priorRecord->text = _bstr_t(withLegacyPath.c_str());
            const std::vector<Source> anthology{{{}, xmlText(detailed.document)}, fixtures.back()};
            const auto selectAll = [&](const std::vector<Source>& sources) {
                for (size_t index = 0; index < sources.size(); ++index) {
                    auto& sections = plan.books[index].sections;
                    sections.clear();
                    for (size_t section = 0, count = Analyze(sources[index]).outline.size(); section < count; ++section)
                        sections.push_back(section);
                }
            };
            selectAll(anthology);
            const auto again = Merge(anthology, 0, {}, {}, &plan);
            Validate(again.document, schema);
            check("merge-source-bibliography-remains-flat-on-repeat", matches(again.document, entry) == 2 &&
                again.sourceMetadata && again.sourceMetadata->books == 2 && again.sourceMetadata->translators == 4);
            check("merge-source-bibliography-redacts-legacy-root-path-without-losing-record",
                matches(again.document, entry + L"[contains(.,'Private')]") == 0 &&
                matches(again.document, entry + L"[contains(.,'Press alpha')][contains(.,'Kept literal backslash')]") == 1 &&
                !again.warnings.empty());
            const Source third{{}, bibliographic(L"Gamma", L"Carla", L"Translator C", L"it", L"gamma")};
            const std::vector<Source> otherWorks{fixtures.back(), third};
            selectAll(otherWorks);
            const auto otherCollection = Merge(otherWorks, 0, {}, {}, &plan);
            const std::vector<Source> collections{anthology.front(), {{}, xmlText(otherCollection.document)}};
            selectAll(collections);
            const auto firstCollectionInfo = Analyze(collections.front());
            const auto secondCollectionInfo = Analyze(collections.back());
            for (const auto mode : {SourceMetadataMode::None, SourceMetadataMode::Brief, SourceMetadataMode::Detailed}) {
                const auto summary = PreviewSourceMetadata({&firstCollectionInfo, &secondCollectionInfo}, mode);
                check("merge-source-bibliography-counts-unique-works-and-inherited-people",
                    summary.books == 3 && summary.authors == 4 && summary.translators == 6);
            }
            const auto consolidated = Merge(collections, 0, {}, {}, &plan);
            Validate(consolidated.document, schema);
            check("merge-source-bibliography-report-agrees-with-unique-records", matches(consolidated.document, entry) == 3 &&
                consolidated.sourceMetadata && consolidated.sourceMetadata->books == 3 &&
                consolidated.sourceMetadata->authors == 4 && consolidated.sourceMetadata->translators == 6);
            plan.metadata.sourceBooks = SourceMetadataMode::None;
            const auto unchangedMode = Merge(collections, 0, {}, {}, &plan);
            Validate(unchangedMode.document, schema);
            check("merge-source-bibliography-disabled-mode-keeps-safe-primary-records",
                matches(unchangedMode.document, entry) == 2 && matches(unchangedMode.document, entry + L"[contains(.,'Private')]") == 0);
        }
        {
            const auto a = substitute(firstXml, L"<section id=\"n1\"><p>First note",
                L"<section id=\"n1\"><title><p><strong>1</strong><!-- label comment --></p></title><p>First note");
            const auto b = start + styles + titleInfo +
                L"<body><section><p><a type='note' link:href='#n1'>[<emphasis>1</emphasis>]</a> "
                L"<a type='note' link:href='#n3'>[39]</a></p></section></body>"
                L"<body name='notes'><section id='n1'><title><p>1</p></title><p>Other note.</p></section>"
                L"<section id='n3'><title><p>39</p></title><p>Moved note.</p></section></body>" +
                binary(L"cover.png", png) + close;
            const std::vector<Source> fixtures{{{}, a}, {{}, b}};
            MergePlan plan{{{0, {}, {0, 1}, {}}, {1, {}, {0}, {}}}};
            const auto preserved = Merge(fixtures, 0, {}, {}, &plan);
            Validate(preserved.document, schema);
            check("note-numbering-disabled-by-default", !preserved.noteNumbering &&
                matches(preserved.document, L"//f:a/f:emphasis[.='1']") == 1 &&
                matches(preserved.document, L"//f:a[@l:href='#n3'][.='[39]']") == 1);
            plan.renumberNotes = true;
            const auto numbered = Merge(fixtures, 0, {}, {}, &plan);
            Validate(numbered.document, schema);
            std::vector<std::wstring> warnings;
            ValidateSemantics(numbered.document, {}, warnings);
            check("note-numbering-keeps-repeat-nesting-formatting-comments-and-ordinary-links", numbered.noteNumbering &&
                numbered.noteNumbering->original == 5 && numbered.noteNumbering->numbered == 4 &&
                numbered.noteNumbering->references == 6 && numbered.noteNumbering->repeated == 2 &&
                numbered.noteNumbering->unreferenced == 1 &&
                matches(numbered.document, L"//f:a[@type='note'][@l:href='#n1'][.='[1]']") == 3 &&
                matches(numbered.document, L"//f:a[@type='note'][@l:href='#n2'][.='[4]']") == 1 &&
                matches(numbered.document, L"//f:a[@type='note'][@l:href='#n3'][.='[3]'] | //f:section[@id='n3']/f:title/f:p[.='3']") == 2 &&
                matches(numbered.document, L"//f:a/f:emphasis[.='2']") == 1 &&
                matches(numbered.document, L"//f:section[@id='n1']/f:title/f:p[f:strong='1']/comment()[.=' label comment ']") == 1 &&
                matches(numbered.document, L"//f:a[@l:href='#chapter_n_1'][.='ordinary']") == 1);
            auto unsupported = fixtures;
            unsupported[1].xml = substitute(b, L"[<emphasis>1</emphasis>]", L"<emphasis>see note</emphasis>");
            check("note-numbering-rejects-nonnumeric-label", rejected([&] { Merge(unsupported, 0, {}, {}, &plan); }));
            const std::vector<Source> anthology{{{}, xmlText(numbered.document)}, fixtures.back()};
            plan.books[0].sections.clear();
            for (size_t section = 0, count = Analyze(anthology.front()).outline.size(); section < count; ++section)
                plan.books[0].sections.push_back(section);
            const auto renumberedAgain = Merge(anthology, 0, {}, {}, &plan);
            Validate(renumberedAgain.document, schema);
            check("note-numbering-remerge-stays-valid",
                renumberedAgain.noteNumbering && renumberedAgain.noteNumbering->numbered == 6);
        }
        const auto sourceList = prefix + L".source-list";
        const auto subfolder = sourceList + L"\\nested";
        const auto invalidSource = prefix + L".invalid-source.fb2";
        if (!::CreateDirectoryW(sourceList.c_str(), nullptr) || !::CreateDirectoryW(subfolder.c_str(), nullptr))
            throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));
        Load({{}, substitute(secondXml, L"</title-info>", L"<sequence name='Alternate' number='10'/></title-info>")})
            ->save((sourceList + L"\\second.fb2").c_str());
        Load({{}, substitute(nestedXml, L"</title-info>", L"<sequence name='Example' number='2'/></title-info>")})
            ->save((subfolder + L"\\first.FB2").c_str());
        Load({{}, firstXml})->save((sourceList + L"\\ignored.xml").c_str());
        {
            CAtlFile invalidFile;
            CheckError(invalidFile.Create(invalidSource.c_str(), GENERIC_WRITE, 0, CREATE_NEW));
            constexpr char malformed[] = "<broken";
            CheckError(invalidFile.Write(malformed, static_cast<DWORD>(sizeof(malformed) - 1)));
        }
        const auto originalPalette = ThemeManager::GetNamedPalette();
        std::vector<wchar_t> artifactDirectory(32768);
        const DWORD artifactLength = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_ARTIFACT_DIR",
            artifactDirectory.data(), static_cast<DWORD>(artifactDirectory.size()));
        DialogCapture capture;
        if (artifactLength && artifactLength < artifactDirectory.size()) {
            PluginOptionsProbe::captures.assign(artifactDirectory.data(), artifactLength);
            capture = [](HWND hwnd, LPCWSTR name) { return PluginOptionsProbe::Capture(hwnd, name); };
        }
        if (!capture)
            check("merge-dialog-source-list-layout-and-metadata", TestSourceListDialog(m_hWnd, sourceList, invalidSource));
        const auto checkDialogLayout = [&](InterfacePalette palette, LPCWSTR name) {
            if (!ThemeManager::SetNamedPalette(palette)) return false;
            if (capture) {
                PluginOptionsProbe::prefix = name;
                const CStringA metadataCheck = CStringA("merge-dialog-source-list-layout-and-metadata-") + CStringA(name);
                check(metadataCheck, TestSourceListDialog(m_hWnd, sourceList, invalidSource, capture));
            }
            std::wstring mergeFailure, splitFailure;
            const bool mergeFits = TestDialogLayout(m_hWnd, false, mergeFailure, capture);
            const bool splitFits = TestDialogLayout(m_hWnd, true, splitFailure, capture, splitDialogXml);
            if (capture || palette == INTERFACE_PALETTE_CATPPUCCIN_LATTE) {
                CStringA checkName("merge-link-review-dialog-blocks-and-revalidates-");
                checkName += CStringA(name);
                check(checkName, TestMergeLinkReviewDialog(m_hWnd, prefix + L".broken-link.fb2",
                    sourcePath, schema, capture));
            }
            if (!mergeFits) write(CStringA("fb2-merge-layout-detail=") + CStringA(mergeFailure.c_str()) + "\n");
            if (!splitFits) write(CStringA("fb2-split-layout-detail=") + CStringA(splitFailure.c_str()) + "\n");
            return mergeFits && splitFits;
        };
        check("fb2-dialog-light-resize-dpi-caption-and-tab-order", checkDialogLayout(INTERFACE_PALETTE_CATPPUCCIN_LATTE, L"light"));
        check("fb2-dialog-dark-resize-dpi-caption-and-tab-order", checkDialogLayout(INTERFACE_PALETTE_GRAPHITE, L"dark"));
        check("quick-folder-natural-order-safety-and-publication",
            TestFolderDialog(m_hWnd, prefix + L".quick-folder", sourcePath, invalidSource,
                prefix + L".broken-link.fb2", zipInputPath, schema, capture));
        PluginOptionsProbe::captures.clear();
        ThemeManager::SetNamedPalette(originalPalette);
        const auto externalSource = prefix + L".second-source.fb2";
        Load({{}, secondXml})->save(externalSource.c_str());
        const auto secondBefore = xmlText(Load({externalSource, {}}));
        const std::vector<Source> inputs{{sourcePath, firstXml}, {externalSource, {}}};
        auto conflictingStyles = inputs;
        conflictingStyles[0].xml = substitute(firstXml, L"p { color: navy; }",
            L"p { background-image: url(#unused.png); }<!-- primary sheet comment -->");
        conflictingStyles[0].xml = substitute(conflictingStyles[0].xml, L"<description>", L"<!-- stylesheet boundary --><description>");
        conflictingStyles[1].xml = substitute(secondXml, L"p { color: navy; }",
            L"#chapter_n_1 { background-image: url(#other-style.png); }");
        conflictingStyles[1].xml = substitute(conflictingStyles[1].xml, close.c_str(), (binary(L"other-style.png", png) + close).c_str());
        MergePlan stylesheetPlan;
        stylesheetPlan.books = {{0, {}, {0, 1}, {}}, {1, {}, {0, 1}, {}}};
        bool stylesheetDiagnostic = false;
        try { Merge(conflictingStyles, 0, {}, {}, &stylesheetPlan); }
        catch (const Error& error) {
            stylesheetDiagnostic = error.message.find(L"text/css") != std::wstring::npos &&
                error.message.find(L"First") != std::wstring::npos && error.message.find(L"Second") != std::wstring::npos;
        }
        check("merge-stylesheet-conflict-names-type-and-both-books", stylesheetDiagnostic);
        stylesheetPlan.styles.policy = StylesheetPolicy::Primary;
        const auto primaryStyleResult = Merge(conflictingStyles, 0, {}, {}, &stylesheetPlan);
        Validate(primaryStyleResult.document, schema);
        check("merge-keeps-primary-styles-and-css-only-binary",
            matches(primaryStyleResult.document, L"//f:stylesheet[@type='text/css'][contains(., '#unused.png')]") == 1 &&
            matches(primaryStyleResult.document, L"//f:binary[@id='unused.png']") == 1 &&
            matches(primaryStyleResult.document, L"//f:binary[@id='other-style.png']") == 0 &&
            !primaryStyleResult.warnings.empty());
        stylesheetPlan.styles = {StylesheetPolicy::OtherBook, 1};
        const auto selectedStyleResult = Merge(conflictingStyles, 0, {}, {}, &stylesheetPlan);
        Validate(selectedStyleResult.document, schema);
        check("merge-keeps-selected-stylesheet-ids-and-rewrites-xml-links",
            matches(selectedStyleResult.document, L"//f:stylesheet[@type='text/css'][contains(., '#chapter_n_1')]") == 1 &&
            matches(selectedStyleResult.document, L"//f:binary[@id='other-style.png']") == 1 &&
            matches(selectedStyleResult.document, L"//f:section[@id='chapter_n_1']/f:p/f:a[@l:href='#chapter_n_1']") == 1 &&
            matches(selectedStyleResult.document, L"//f:section[@id='fb2_1_chapter_n_1']/f:p/f:a[@l:href='#fb2_1_chapter_n_1']") == 1 &&
            !selectedStyleResult.warnings.empty());
        auto unsafeInlineStyle = conflictingStyles;
        unsafeInlineStyle[0].xml = substitute(unsafeInlineStyle[0].xml, L"<p>Second part</p>",
            L"<table style='url(#chapter_n_1)'><tr><td>Second part</td></tr></table>");
        check("merge-refuses-to-rewrite-an-inline-style",
            rejected([&] { Merge(unsafeInlineStyle, 0, {}, {}, &stylesheetPlan); }));
        stylesheetPlan.styles = {StylesheetPolicy::OtherBook, 2};
        check("merge-rejects-missing-stylesheet-source",
            rejected([&] { Merge(conflictingStyles, 0, {}, {}, &stylesheetPlan); }));
        stylesheetPlan.styles.policy = StylesheetPolicy::Compatible;
        const auto compatibleStyleResult = Merge(conflictingStyles, 0, {}, {}, &stylesheetPlan);
        Validate(compatibleStyleResult.document, schema);
        check("merge-keeps-compatible-styles-and-root-anchors",
            matches(compatibleStyleResult.document, L"//f:stylesheet[@type='text/plain']") == 1 &&
            matches(compatibleStyleResult.document, L"//f:stylesheet[@type='text/css'] | //f:binary[@id='unused.png' or @id='other-style.png']") == 0 &&
            matches(compatibleStyleResult.document, L"/f:FictionBook/comment()[.=' stylesheet boundary '][following-sibling::*[1][self::f:description]]") == 1 &&
            compatibleStyleResult.warnings.size() >= 2);
        auto reversedRules = inputs;
        reversedRules[0].xml = substitute(firstXml, L"</stylesheet>",
            L"</stylesheet><stylesheet type='text/css'>p { color: red; }</stylesheet>");
        reversedRules[1].xml = substitute(secondXml, L"<stylesheet type=\"text/css\">p { color: navy; }</stylesheet>",
            L"<stylesheet type='text/css'>p { color: red; }</stylesheet><stylesheet type='text/css'>p { color: navy; }</stylesheet>");
        check("merge-detects-conflict-in-css-cascade-order",
            rejected([&] { Merge(reversedRules, 0); }));
        auto duplicates = inputs;
        const auto wrappedPng = png.substr(0, 19) + L"\n\t" + png.substr(19);
        duplicates[1].xml = substitute(secondXml, binary(L"note.png", png).c_str(), binary(L"note.png", wrappedPng).c_str());
        MergePlan deduplicationPlan;
        deduplicationPlan.books = {{0, {}, {0, 1}, {}}, {1, {}, {0, 1}, {}}};
        const auto baselineAttachments = Merge(duplicates, 0, {}, {}, &deduplicationPlan);
        check("merge-deduplication-disabled-by-default",
            !baselineAttachments.deduplication.requested && matches(baselineAttachments.document, L"//f:binary") == 4);
        deduplicationPlan.deduplicateBinaries = true;
        const auto deduplicated = Merge(duplicates, 0, {}, {}, &deduplicationPlan);
        Validate(deduplicated.document, schema);
        check("merge-deduplicates-by-bytes-and-redirects-every-reference",
            deduplicated.deduplication.requested && deduplicated.deduplication.removed == 2 &&
            deduplicated.deduplication.aliases.size() == 2 &&
            deduplicated.deduplication.base64Bytes == png.size() + wrappedPng.size() &&
            matches(deduplicated.document, L"//f:binary") == 2 &&
            matches(deduplicated.document, L"//f:binary[@id='fb2_2_cover.png']") == 1 &&
            matches(deduplicated.document, L"//f:coverpage/f:image[@l:href='#cover.png']") == 1 &&
            matches(deduplicated.document, L"//f:body[@name='comments']//f:image[@l:href='#cover.png']") == 2);
        auto differentMime = duplicates;
        differentMime[1].xml = substitute(differentMime[1].xml, binary(L"note.png", wrappedPng).c_str(),
            (L"<binary id='note.png' content-type='application/octet-stream'>" + wrappedPng + L"</binary>").c_str());
        const auto separateMime = Merge(differentMime, 0, {}, {}, &deduplicationPlan);
        check("merge-deduplication-keeps-distinct-mime",
            separateMime.deduplication.removed == 1 && matches(separateMime.document,
                L"//f:binary[@id='fb2_2_note.png'][@content-type='application/octet-stream']") == 1);
        auto protectedAttachments = duplicates;
        protectedAttachments[0].xml = substitute(firstXml, L"href=\"#note.png\"", L"href=\"#note-a.png\"");
        protectedAttachments[0].xml = substitute(protectedAttachments[0].xml, L"id=\"note.png\"", L"id=\"note-a.png\"");
        protectedAttachments[0].xml = substitute(protectedAttachments[0].xml, binary(L"cover.png", png).c_str(),
            (L"<binary id='cover.png' content-type='image/png'><!-- binary annotation -->" + png + L"</binary>").c_str());
        for (auto& source : protectedAttachments)
            source.xml = substitute(source.xml, L"p { color: navy; }", L"p { background-image: url(#note-a.png); }");
        const auto preservedAttachments = Merge(protectedAttachments, 0, {}, {}, &deduplicationPlan);
        check("merge-deduplication-preserves-css-and-commented-binaries",
            preservedAttachments.deduplication.removed == 1 && !preservedAttachments.warnings.empty() &&
            matches(preservedAttachments.document, L"//f:binary[@id='cover.png'][comment()=' binary annotation ']") == 1 &&
            matches(preservedAttachments.document, L"//f:binary[@id='note-a.png']") == 1);
        auto coverInputs = inputs;
        coverInputs[0].xml = substitute(firstXml, L"id=\"unused.png\"", L"id=\"fbe_cover.png\"");
        coverInputs[1].xml = substitute(
            substitute(secondXml, L"<image link:href=\"#cover.png\"/><p>", L"<p>"),
            L"<coverpage>", L"<coverpage><!-- alternate cover -->");
        MergePlan coverPlan;
        coverPlan.books = {{0, {}, {0, 1}, {}}, {1, {}, {0, 1}, {}}};
        coverPlan.cover.mode = CoverMode::OtherBook;
        coverPlan.cover.source = 1;
        const auto secondaryCover = Merge(coverInputs, 0, {}, {}, &coverPlan);
        Validate(secondaryCover.document, schema);
        check("merge-selects-other-book-cover",
            matches(secondaryCover.document, L"//f:title-info/f:coverpage[comment()=' alternate cover ']/f:image[@l:href='#fb2_2_cover.png']") == 1 &&
            matches(secondaryCover.document, L"/f:FictionBook/f:body//f:image[@l:href='#fb2_2_cover.png']") == 0 &&
            matches(secondaryCover.document, L"/f:FictionBook/f:body//f:image[@l:href='#cover.png']") >= 1 &&
            secondaryCover.warnings.empty());
        coverPlan.cover.source = 2;
        check("merge-rejects-unavailable-cover-source", rejected([&] { Merge(coverInputs, 0, {}, {}, &coverPlan); }));
        coverPlan.cover.mode = CoverMode::None;
        coverPlan.cover.otherCovers = OtherCoverMode::KeepBinary;
        const auto retainedCovers = Merge(coverInputs, 0, {}, {}, &coverPlan);
        check("merge-cover-only-keeps-binary",
            matches(retainedCovers.document, L"//f:coverpage | //f:image[@l:href='#fb2_2_cover.png']") == 0 &&
            matches(retainedCovers.document, L"//f:binary[@id='fb2_2_cover.png']") == 1);
        coverPlan.cover.otherCovers = OtherCoverMode::DropUnused;
        const auto removedCovers = Merge(coverInputs, 0, {}, {}, &coverPlan);
        check("merge-drops-only-unused-cover",
            matches(removedCovers.document, L"//f:coverpage | //f:binary[@id='fb2_2_cover.png']") == 0 &&
            matches(removedCovers.document, L"//f:binary[@id='cover.png']") == 1 &&
            matches(removedCovers.document, L"//f:section[@id='chapter_n_1']/f:image[@l:href='#cover.png']") == 1);
        auto cssCovers = coverInputs;
        cssCovers[1].xml = substitute(cssCovers[1].xml, L"href=\"#cover.png\"", L"href=\"#styled.png\"");
        cssCovers[1].xml = substitute(cssCovers[1].xml, L"id=\"cover.png\"", L"id=\"styled.png\"");
        for (auto& source : cssCovers)
            source.xml = substitute(source.xml, L"p { color: navy; }", L"p { background-image: url(#styled.png); }");
        const auto stylesheetCover = Merge(cssCovers, 0, {}, {}, &coverPlan);
        check("merge-keeps-cover-with-possible-stylesheet-reference",
            matches(stylesheetCover.document, L"//f:binary[@id='styled.png']") == 1);
        const auto externalImagePath = prefix + L".new-cover.png";
        {
            std::vector<uint8_t> bytes;
            if (!FbeFb2Binary::DecodeBase64(png, bytes)) throw _com_error(E_FAIL);
            CAtlFile outputImage;
            CheckError(outputImage.Create(externalImagePath.c_str(), GENERIC_WRITE, 0, CREATE_NEW));
            CheckError(outputImage.Write(bytes.data(), static_cast<DWORD>(bytes.size())));
        }
        check("merge-rejects-non-image-cover", rejected([&] { LoadCoverImage(sourcePath); }));
        coverPlan.cover.mode = CoverMode::External;
        coverPlan.cover.external = std::make_shared<CoverImage>(LoadCoverImage(externalImagePath));
        const auto externalCoverResult = Merge(coverInputs, 0, {}, {}, &coverPlan);
        Validate(externalCoverResult.document, schema);
        const auto payload = externalCoverResult.document->selectSingleNode(L"//*[local-name()='binary'][@id='fbe_cover_2.png']");
        check("merge-external-cover-preserves-bytes",
            payload && BinarySha256(std::wstring(static_cast<const wchar_t*>(_bstr_t(payload->text)))) == BinarySha256(png) &&
            matches(externalCoverResult.document, L"//f:coverpage/f:image[@l:href='#fbe_cover_2.png']") == 1);
        const auto coverAlias = prefix + L".cover-alias.fb2";
        const bool linkedCover = ::CreateHardLinkW(coverAlias.c_str(), externalImagePath.c_str(), nullptr) != FALSE;
        check("merge-protects-external-cover-from-output-alias", linkedCover &&
            rejected([&] { CheckOutputTarget(coverAlias, coverInputs, true, externalImagePath); }) &&
            rejected([&] { StagedOutput stage(externalCoverResult, coverAlias, coverInputs, schema, true); }));
        auto metadataInputs = inputs;
        metadataInputs[0].xml = substitute(firstXml, L"<coverpage>",
            L"<annotation><p>Primary annotation</p></annotation><coverpage>");
        auto secondaryMetadata = substitute(secondXml, L"<coverpage>",
            L"<annotation id='secondary-ann' xml:lang='de'><p>Secondary annotation</p><!-- annotation comment --></annotation><coverpage>");
        secondaryMetadata = substitute(secondaryMetadata, L"Amanda</first-name><last-name>Smith</last-name>",
            L"Alice</first-name><last-name>Smith</last-name><email>other@example.test</email>");
        metadataInputs[1].xml = secondaryMetadata;
        const auto firstMetadata = Analyze(metadataInputs[0]);
        const auto secondMetadata = Analyze(metadataInputs[1]);
        const auto metadataIndex = [](MetadataField field) { return static_cast<size_t>(field); };
        const auto metadataPreview = PreviewMergeMetadata({&firstMetadata, &secondMetadata}, 0, AnnotationMode::Combined);
        CheckMetadataEdit(MetadataField::Cover, metadataPreview[metadataIndex(MetadataField::Cover)]);
        CheckMetadataEdit(MetadataField::Authors, metadataPreview[metadataIndex(MetadataField::Authors)]);
        check("merge-metadata-preview-aligned-with-inputs",
            metadataPreview[metadataIndex(MetadataField::Title)] == L"First" &&
            metadataPreview[metadataIndex(MetadataField::Authors)].find(L"other@example.test") != std::wstring::npos &&
            metadataPreview[metadataIndex(MetadataField::Cover)].find(L"cover.png") != std::wstring::npos &&
            metadataPreview[metadataIndex(MetadataField::Annotation)].find(L"Secondary annotation") != std::wstring::npos);
        MergePlan metadataPlan;
        metadataPlan.books = {{0, {}, {0, 1}, {}}, {1, {}, {0, 1}, {}}};
        metadataPlan.metadata.annotation = AnnotationMode::Combined;
        const auto combinedAnnotations = Merge(metadataInputs, 0, {}, {}, &metadataPlan);
        Validate(combinedAnnotations.document, schema);
        check("merge-annotation-combined-and-distinct-authors",
            matches(combinedAnnotations.document, L"//f:title-info/f:author[f:first-name='Alice']") == 2 &&
            matches(combinedAnnotations.document, L"//f:title-info/f:genre") == 1 &&
            matches(combinedAnnotations.document, L"//f:title-info/f:annotation/f:p[.='Primary annotation']") == 1 &&
            matches(combinedAnnotations.document, L"//f:annotation/f:cite[@id='secondary-ann' and @xml:lang='de'][f:p='Secondary annotation']/comment()") == 1);
        auto incompatibleAnnotation = metadataInputs;
        incompatibleAnnotation[1].xml = substitute(secondaryMetadata, L"<p>Secondary annotation</p>",
            L"<cite><p>Secondary annotation</p></cite>");
        check("merge-annotation-rejects-loss-of-context",
            rejected([&] { Merge(incompatibleAnnotation, 0, {}, {}, &metadataPlan); }));
        metadataPlan.metadata.annotation = AnnotationMode::Empty;
        check("merge-annotation-empty",
            matches(Merge(metadataInputs, 0, {}, {}, &metadataPlan).document, L"//f:title-info/f:annotation") == 0);
        metadataPlan.metadata.annotation = AnnotationMode::Contents;
        check("merge-annotation-contents",
            matches(Merge(metadataInputs, 0, {}, {}, &metadataPlan).document,
                L"//f:title-info/f:annotation[f:p[contains(., 'First')]][f:p[contains(., 'Second')]]") == 1);
        metadataPlan.metadata.annotation = AnnotationMode::Primary;
        auto& edits = metadataPlan.metadata.edits;
        edits[metadataIndex(MetadataField::Title)] = L"Edited metadata title";
        edits[metadataIndex(MetadataField::Authors)] = L"<author><nickname>New author</nickname></author><author><nickname>New author</nickname></author>";
        edits[metadataIndex(MetadataField::Genres)] = L"<genre>sf</genre>";
        edits[metadataIndex(MetadataField::Language)] = L"fr";
        edits[metadataIndex(MetadataField::Keywords)] = L"edited keywords";
        edits[metadataIndex(MetadataField::Series)] = L"<sequence name='Edited series' number='7'/>";
        edits[metadataIndex(MetadataField::Annotation)] = L"<annotation><p>Manual annotation</p></annotation>";
        edits[metadataIndex(MetadataField::Cover)] = L"<coverpage><image xlink:href='#note.png'/></coverpage>";
        edits[metadataIndex(MetadataField::Publication)] = L"<publish-info><book-name>Edited edition</book-name><year>2026</year></publish-info>";
        for (size_t index = 0; index < edits.size(); ++index) {
            if (edits[index]) CheckMetadataEdit(static_cast<MetadataField>(index), *edits[index]);
        }
        check("merge-metadata-fragment-blocks-wrong-field",
            rejected([&] { CheckMetadataEdit(MetadataField::Authors, L"<genre>sf</genre>"); }) &&
            rejected([&] { CheckMetadataEdit(MetadataField::Annotation, L"<!DOCTYPE annotation><annotation/>"); }));
        const auto editedMetadata = Merge(metadataInputs, 1, {}, {}, &metadataPlan);
        Validate(editedMetadata.document, schema);
        check("merge-edits-all-result-metadata-fields",
            matches(editedMetadata.document, L"//f:title-info[f:book-title='Edited metadata title'][f:genre='sf'][f:lang='fr'][f:keywords='edited keywords']"
                L"[f:sequence/@number='7'][f:annotation/f:p='Manual annotation'][f:coverpage/f:image/@l:href='#fb2_2_note.png']"
                L"[count(f:author)=1][f:author/f:nickname='New author']") == 1 &&
            matches(editedMetadata.document, L"//f:publish-info[f:book-name='Edited edition'][f:year='2026']") == 1 &&
            matches(editedMetadata.document, L"//f:document-info/f:author/f:nickname[.='Producer']") == 1);
        const std::vector<Source> plannedInputs{{sourcePath, nestedXml}, inputs.back(), {invalidSource, {}}};
        const auto outline = Analyze(plannedInputs.front()).outline;
        check("merge-outline-index-and-dependencies", outline.size() == 4 && outline[2].parent == 1 &&
            outline[3].parent == 1 && outline.front().notes == std::vector<std::wstring>{L"n1"} &&
            outline.front().images == std::vector<std::wstring>{L"cover.png"});
        const MergePlan selectedSections{{{0, L"Selected volume", {1, 3, 0}, {}}, {1, L"", {0, 1}, {}}}};
        const auto plannedMerge = Merge(plannedInputs, 0, {}, {}, &selectedSections);
        Validate(plannedMerge.document, schema);
        check("merge-uses-selected-section-order", plannedMerge.sectionCount == 5 &&
            matches(plannedMerge.document, L"//f:section[f:title/f:p='Selected volume']") == 1 &&
            matches(plannedMerge.document, L"//f:section[@id='chapter2']/following-sibling::f:section[@id='chapter_n_1']") == 1 &&
            matches(plannedMerge.document, L"//f:section[@id='one'] | //comment()[.=' first nested comment ']") == 0 &&
            matches(plannedMerge.document, L"//f:section[@id='two']/comment()[.=' second nested comment ']") == 1 &&
            matches(plannedMerge.document, L"//f:section[@id='chapter2']/comment()[.=' between nested ']") == 1);
        auto linkToExcluded = plannedInputs;
        linkToExcluded[0].xml = substitute(nestedXml, L"link:href=\"#chapter_n_1\">ordinary", L"link:href=\"#one\">ordinary");
        const auto excludedIssues = CheckMergeLinks(linkToExcluded.front(), selectedSections.books.front());
        check("merge-blocks-link-to-excluded-section",
            excludedIssues.size() == 1 && excludedIssues.front().problem == MergeLinkProblem::ExcludedTarget &&
            rejected([&] { Merge(linkToExcluded, 0, {}, {}, &selectedSections); }));
        {
            const Source brokenLink{prefix + L".broken-link.fb2", {}};
            const std::vector<Source> repairInputs{brokenLink, inputs.back()};
            MergePlan repairPlan{{{0, {}, {0, 1}, {}}, {1, {}, {0, 1}, {}}}};
            const auto issues = Analyze(brokenLink).linkIssues;
            const auto unresolved = CheckMergeLinks(brokenLink, repairPlan.books.front());
            check("merge-broken-link-preview-and-refusal", issues.size() == 1 && unresolved.size() == 1 &&
                issues.front().problem == MergeLinkProblem::InvalidSource &&
                issues.front().kind == InternalLinkKind::Text && issues.front().target == L"c0_70" &&
                issues.front().excerpt == L"70" && !issues.front().section.empty() &&
                issues.front().canUnlink && rejected([&] { Merge(repairInputs, 0, {}, {}, &repairPlan); }));
            if (issues.size() != 1) throw _com_error(E_UNEXPECTED);
            const auto& issue = issues.front();
            auto& repairs = repairPlan.books.front().linkRepairs;
            repairs.push_back({issue.index, issue.originalXml, std::wstring(L"missing")});
            check("merge-link-repair-rejects-missing-target",
                rejected([&] { CheckMergeLinks(brokenLink, repairPlan.books.front()); }));
            repairs.front().target = L"c5_70";
            repairPlan.books.front().sections = {0};
            check("merge-link-repair-rejects-excluded-target",
                rejected([&] { CheckMergeLinks(brokenLink, repairPlan.books.front()); }));
            repairPlan.books.front().sections = {0, 1};
            const auto repaired = Merge(repairInputs, 0, {}, {}, &repairPlan);
            Validate(repaired.document, schema);
            check("merge-link-repair-retargets-by-confirmed-id",
                CheckMergeLinks(brokenLink, repairPlan.books.front()).empty() &&
                matches(repaired.document, L"//f:a[@l:href='#c5_70'][f:strong='70']") == 1);
            repairs.front().target.reset();
            const auto unlinkedMerge = Merge(repairInputs, 0, {}, {}, &repairPlan);
            Validate(unlinkedMerge.document, schema);
            check("merge-link-repair-unwraps-with-formatting",
                matches(unlinkedMerge.document, L"//f:p/f:strong[.='70']") == 1 &&
                matches(unlinkedMerge.document, L"//f:a[@l:href='#c0_70']") == 0 &&
                matches(Load(brokenLink), L"//f:a[@l:href='#c0_70']") == 1);
            const auto brokenXml = xmlText(Load(brokenLink));
            const Source brokenNote{sourcePath,
                substitute(brokenXml, L"<a l:href=\"#c0_70\"", L"<a type=\"note\" l:href=\"#c0_70\"")};
            const Source brokenImage{sourcePath,
                substitute(brokenXml, L"l:href=\"#fixture.png\"", L"l:href=\"#missing.png\"")};
            const auto rejectsTypedRepair = [&](const Source& source, InternalLinkKind kind) {
                const auto findings = Analyze(source).linkIssues;
                const auto found = std::find_if(findings.begin(), findings.end(),
                    [kind](const MergeLinkIssue& entry) { return entry.kind == kind; });
                if (found == findings.end() || found->canUnlink) return false;
                auto selection = repairPlan.books.front();
                selection.linkRepairs = {{found->index, found->originalXml, {}}};
                if (!rejected([&] { CheckMergeLinks(source, selection); })) return false;
                selection.linkRepairs.front().target = L"c5_70";
                return rejected([&] { CheckMergeLinks(source, selection); });
            };
            check("merge-link-repair-keeps-image-and-note-constraints",
                rejectsTypedRepair(brokenNote, InternalLinkKind::Note) &&
                rejectsTypedRepair(brokenImage, InternalLinkKind::Image));
        }
        auto directInputs = plannedInputs;
        directInputs[0].xml = substitute(nestedXml, L"<body><title><p>Body heading</p></title>",
            L"<body xml:lang='fr'><image link:href='#cover.png'/><!-- header comment -->"
            L"<title><p>Body heading</p></title><epigraph><p>Body epigraph</p></epigraph>");
        auto directPlan = selectedSections;
        directPlan.layout = MergeLayout::DirectSections;
        const auto directMerge = Merge(directInputs, 0, {}, {}, &directPlan);
        Validate(directMerge.document, schema);
        check("merge-direct-preserves-front-matter-and-language",
            matches(directMerge.document, L"/f:FictionBook/f:body[1]/f:section[@id='chapter2' and @xml:lang='fr']/f:section[@id='two']") == 1 &&
            matches(directMerge.document, L"/f:FictionBook/f:body[1]/f:section[@id='chapter_n_1' and @xml:lang='en']") == 1 &&
            matches(directMerge.document, L"/f:FictionBook/f:body[1]/f:section[f:image][comment()=' header comment ']/following-sibling::f:section[f:title/f:p='Body heading'][f:epigraph/f:p='Body epigraph']") == 1 &&
            matches(directMerge.document, L"//f:section[f:title/f:p='Selected volume']") == 0);
        auto customPlan = directPlan;
        customPlan.layout = MergeLayout::CustomGroups;
        customPlan.books[0].groups = {{1, {L"Collection", L"Shared chapters"}}, {0, {L"Other chapters"}}};
        customPlan.books[1].groups = {{1, {L"Collection", L"Shared chapters"}}};
        const auto customMerge = Merge(directInputs, 0, {}, {}, &customPlan);
        Validate(customMerge.document, schema);
        check("merge-custom-groups-across-books",
            matches(customMerge.document, L"//f:section[f:title/f:p='Collection']/f:section[f:title/f:p='Shared chapters']/f:section[@id='chapter2' or @id='fb2_2_chapter2']") == 2 &&
            matches(customMerge.document, L"/f:FictionBook/f:body[1]/f:section[f:title/f:p='Other chapters']/f:section[@id='chapter_n_1']") == 1 &&
            matches(customMerge.document, L"/f:FictionBook/f:body[1]/f:section[@id='fb2_2_chapter_n_1']") == 1);
        customPlan.books[0].groups.push_back({3, {L"Wrong nesting"}});
        check("merge-rejects-group-assignment-for-a-nested-section",
            rejected([&] { Merge(directInputs, 0, {}, {}, &customPlan); }));
        const auto fromUnsaved = Merge({{sourcePath, activeBefore}, inputs.back()}, 0);
        check("merge-uses-unsaved-snapshot", matches(fromUnsaved.document, L"//f:p[contains(., 'OAriginal source file.')]") == 1);
        std::vector<OperationPhase> mergePhases;
        const auto merged = Merge(inputs, 0, {}, {}, nullptr, [&](OperationPhase stage) { mergePhases.push_back(stage); });
        check("merge-progress-reports-source-analysis-and-build-stages",
            mergePhases == std::vector<OperationPhase>{OperationPhase::Analyze, OperationPhase::Structure,
                OperationPhase::Sections, OperationPhase::Notes, OperationPhase::Images});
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
        check("merge-one-language-inherited-with-authored-overrides",
            matches(combined, L"/f:FictionBook/f:body[1][@xml:lang='en']/f:section[not(@xml:lang)]") == 2 &&
            matches(combined, L"/f:FictionBook/f:body[1]/f:section//f:section[@xml:lang='en']") == 2 &&
            matches(combined, L"//f:body[@name='notes' and @xml:lang='en']/f:section[not(@xml:lang)]") == 2);
        const auto mixedLanguages = Merge({
            {{}, substitute(firstXml, L"<lang>en</lang>", L"<lang>ru</lang>")},
            {{}, substitute(substitute(secondXml, L"<lang>en</lang>", L"<lang>uk</lang>"),
                L"<body name=\"notes\">", L"<body name=\"notes\"><epigraph><p>Note preface</p></epigraph>")}}, 0);
        Validate(mixedLanguages.document, schema);
        check("merge-mixed-languages-on-wrappers-and-notes",
            matches(mixedLanguages.document,
                L"/f:FictionBook/f:body[1][@xml:lang='ru']/f:section[1][not(@xml:lang)]") == 1 &&
            matches(mixedLanguages.document,
                L"/f:FictionBook/f:body[1]/f:section[2][@xml:lang='uk']//f:section[@xml:lang='en']") == 1 &&
            matches(mixedLanguages.document,
                L"//f:body[@name='notes' and @xml:lang='ru']/f:section[@id='fb2_2_n1' and @xml:lang='uk']") == 1 &&
            matches(mixedLanguages.document,
                L"//f:body[@name='notes']/f:epigraph/f:p[@xml:lang='uk' and .='Note preface']") == 1);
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
        const std::array<BYTE, 32> streamingDigest{
            0xaf, 0x99, 0xb4, 0x66, 0x4f, 0xd9, 0x53, 0x41, 0x28, 0x07, 0x34, 0xa5, 0xec, 0xa7, 0xce, 0xf0,
            0xf3, 0xb7, 0x63, 0x8d, 0xd7, 0x13, 0x78, 0xd1, 0xca, 0x8e, 0x0b, 0x3e, 0x40, 0xe9, 0xa7, 0x83
        };
        const std::wstring longBase64 = std::wstring(16383, L'A') + L"\n" + std::wstring(16385, L'A') + L"YQ==";
        check("binary-hash-streaming-crosses-chunk-boundaries",
            BinarySha256(longBase64) == streamingDigest && rejected([&] { BinarySha256(L"YQ==YWJj"); }));
        auto largeAttachments = inputs;
        for (size_t index = 0; index < largeAttachments.size(); ++index) {
            const auto id = index == 0 ? L"payload-a.bin" : L"payload-b.bin";
            const auto xml = index == 0 ? firstXml : secondXml;
            largeAttachments[index].xml = substitute(xml, L"<p>Second part</p>",
                (std::wstring(L"<p><a link:href='#") + id + L"'>Attachment</a></p>").c_str());
            largeAttachments[index].xml = substitute(largeAttachments[index].xml, close.c_str(),
                (std::wstring(L"<binary id='") + id + L"' content-type='application/octet-stream'>" +
                    longBase64 + L"</binary>" + close).c_str());
        }
        const auto largeDeduplicated = Merge(largeAttachments, 0, {}, {}, &deduplicationPlan);
        Validate(largeDeduplicated.document, schema);
        check("merge-deduplicates-attachment-crossing-dom-chunk-boundaries",
            largeDeduplicated.deduplication.base64Bytes >= longBase64.size() &&
            matches(largeDeduplicated.document, L"//f:binary[@id='payload-a.bin']") == 1 &&
            matches(largeDeduplicated.document, L"//f:binary[@id='payload-b.bin']") == 0 &&
            matches(largeDeduplicated.document, L"//f:a[@l:href='#payload-a.bin']") == 2);
        check("merge-conflicting-css-rejected", rejected([&] {
            Merge({{{}, substitute(firstXml, L"color: navy", L"color: red")}, inputs.back()}, 0);
        }));
        const auto titledAuxiliary = FBE_COVERAGE_LAMBDA(std::wstring text, const std::wstring& heading) {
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
            std::vector<OperationPhase> outputPhases;
            StagedOutput firstStage(part, cancelFirst, inputs, schema, false, [] { return false; }, nullptr, nullptr,
                [&](OperationPhase stage) { outputPhases.push_back(stage); });
            check("staging-progress-reports-validation-save-and-reopen", outputPhases ==
                std::vector<OperationPhase>{OperationPhase::Validate, OperationPhase::Write, OperationPhase::Validate});
            StagedOutput secondStage(next, cancelSecond, inputs, schema, false);
            firstStage.Commit();
            check("cancel-after-first-part", rejected([&] { secondStage.Commit([] { return true; }); }) &&
                ::GetFileAttributesW(cancelSecond.c_str()) == INVALID_FILE_ATTRIBUTES &&
                matches(Load({cancelFirst, {}}), L"//f:section[@id='chapter_n_1']") == 1);
        }
        const auto interruptedDestination = prefix + L".cancel-during-write.fb2";
        bool writingFile = false;
        size_t writeChecks = 0;
        bool cancelledWrite = false;
        try {
            StagedOutput interrupted(part, interruptedDestination, inputs, schema, false,
                [&] { return writingFile && ++writeChecks >= 2; }, nullptr, nullptr,
                [&](OperationPhase stage) { writingFile = stage == OperationPhase::Write; });
        } catch (const _com_error& error) {
            cancelledWrite = error.Error() == HRESULT_FROM_WIN32(ERROR_CANCELLED);
        }
        check("cancel-during-temporary-stream-write", cancelledWrite && writeChecks >= 2 &&
            ::GetFileAttributesW(interruptedDestination.c_str()) == INVALID_FILE_ATTRIBUTES);
        size_t readChecks = 0;
        bool cancelledRead = false;
        try { Load({sourcePath, {}}, [&] { return ++readChecks >= 2; }); }
        catch (const _com_error& error) { cancelledRead = error.Error() == HRESULT_FROM_WIN32(ERROR_CANCELLED); }
        check("cancel-during-source-stream-read", cancelledRead && readChecks >= 2);
        CComPtr<IStream> scratchStream;
        if (FAILED(::CreateStreamOnHGlobal(nullptr, TRUE, &scratchStream))) throw _com_error(E_OUTOFMEMORY);
        size_t chunkChecks = 0;
        const auto cancellable = CancellableStream(scratchStream, [&] { return ++chunkChecks >= 2; });
        const std::vector<BYTE> streamData(128 * 1024, 0x2A);
        ULONG transferred = 0;
        const auto interruptedWrite = cancellable->Write(streamData.data(), static_cast<ULONG>(streamData.size()), &transferred);
        check("cancel-between-chunks-of-one-stream-request", interruptedWrite == HRESULT_FROM_WIN32(ERROR_CANCELLED) &&
            transferred > 0 && transferred < streamData.size());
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
                    if (node->nodeType == MSXML2::NODE_COMMENT ||
                        value.find_first_not_of(L" \r\n\t") != std::wstring::npos)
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
                    size_t encodedOffset = 0;
                    for (XmlNode child = node->firstChild; child; child = child->nextSibling) {
                        const auto value = string(_bstr_t(child->nodeValue));
                        if (child->nodeType == MSXML2::NODE_COMMENT)
                            result.push_back(std::to_wstring(encodedOffset) + L":" + value);
                        else if (child->nodeType == MSXML2::NODE_TEXT || child->nodeType == MSXML2::NODE_CDATA_SECTION)
                            encodedOffset += static_cast<size_t>(std::count_if(value.begin(), value.end(),
                                [](wchar_t ch) { return ch != L' ' && ch != L'\t' && ch != L'\r' && ch != L'\n'; }));
                    }
                } else {
                    for (XmlNode child = node->firstChild; child; child = child->nextSibling) self(self, child);
                }
                result.push_back(L"-");
            };
            for (XmlNode child = document->firstChild; child; child = child->nextSibling) {
                if (child->nodeType == MSXML2::NODE_ELEMENT || child->nodeType == MSXML2::NODE_COMMENT)
                    visit(visit, child);
            }
            return result;
        };
        const auto sameSignature = [&](const std::vector<std::wstring>& expected,
            const MSXML2::IXMLDOMDocument2Ptr& document) {
            if (!document) return false;
            const auto actual = signature(document);
            if (expected == actual) return true;
            const auto first = std::mismatch(expected.begin(), expected.end(), actual.begin(), actual.end());
            CStringA difference;
            difference.Format("roundtrip-difference index=%zu expected=%ls actual=%ls\n",
                static_cast<size_t>(first.first - expected.begin()),
                first.first == expected.end() ? L"<end>" : first.first->c_str(),
                first.second == actual.end() ? L"<end>" : first.second->c_str());
            write(difference);
            return false;
        };
        const auto verifyEditorRoundTrip = [&](const std::wstring& path, bool verifyNavigation) {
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
            return sameSignature(expected, saved);
        };
        const auto editorRoundTrip = [&](const Result& result, const std::wstring& path, bool verifyNavigation) {
            WriteOutput(result, path, inputs, schema, false);
            return verifyEditorRoundTrip(path, verifyNavigation);
        };
        check("editor-merge-roundtrip", editorRoundTrip(merged, prefix + L".editor-merge.fb2", true));
        check("editor-selected-merge-roundtrip", editorRoundTrip(plannedMerge, prefix + L".editor-selected-merge.fb2", false));
        check("editor-selected-stylesheet-roundtrip", editorRoundTrip(selectedStyleResult, prefix + L".editor-css-source.fb2", false));
        check("editor-compatible-stylesheet-roundtrip", editorRoundTrip(compatibleStyleResult, prefix + L".editor-css-compatible.fb2", false));
        check("editor-deduplicated-attachments-roundtrip", editorRoundTrip(deduplicated, prefix + L".editor-dedup.fb2", false));
        check("editor-other-book-cover-roundtrip", editorRoundTrip(secondaryCover, prefix + L".editor-other-cover.fb2", false));
        check("editor-external-cover-roundtrip", editorRoundTrip(externalCoverResult, prefix + L".editor-external-cover.fb2", false));
        check("editor-merged-metadata-roundtrip", editorRoundTrip(editedMetadata, prefix + L".editor-merged-metadata.fb2", false));
        check("editor-combined-annotation-roundtrip", editorRoundTrip(combinedAnnotations, prefix + L".editor-combined-annotation.fb2", false));
        check("editor-direct-merge-roundtrip", editorRoundTrip(directMerge, prefix + L".editor-direct-merge.fb2", false));
        check("editor-custom-layout-roundtrip", editorRoundTrip(customMerge, prefix + L".editor-custom-layout.fb2", false));
        check("editor-custom-note-roundtrip", editorRoundTrip(custom, prefix + L".editor-custom.fb2", true));
        check("editor-split-first-roundtrip", editorRoundTrip(part, prefix + L".editor-part1.fb2", false));
        check("editor-split-second-roundtrip", editorRoundTrip(next, prefix + L".editor-part2.fb2", false));
        check("editor-nested-split-roundtrip", editorRoundTrip(nestedFlat, prefix + L".editor-nested-split.fb2", false));
        check("editor-split-custom-title-and-cover-roundtrip", editorRoundTrip(namedPart, prefix + L".editor-split-named.fb2", false));
        check("editor-split-link-removal-roundtrip", editorRoundTrip(unlinked, prefix + L".editor-split-unlinked.fb2", false));
        const auto nestedSizeParts = PlanSplitBySize(nestedSplitSource, 1);
        check("editor-size-split-roundtrip", nestedSizeParts.size() == 2 && nestedSizeParts.front().exceedsTarget &&
            editorRoundTrip(Split(nestedSplitSource, nestedSizeParts.front().selection), prefix + L".editor-size-split.fb2", true));
        auto commentXml = substitute(firstXml, L"<description>", L"<!-- before description --><description>");
        commentXml = substitute(commentXml, L"<title-info>", L"<title-info><!-- inside title-info -->");
        commentXml = substitute(commentXml, L"<book-title>", L"<!-- repeated --><!-- repeated --><!--  --><book-title>");
        commentXml = substitute(commentXml, L"<version>", L"<!-- inside document-info --><version>");
        commentXml = substitute(commentXml, L"</description>",
            L"<custom-info info-type='fixture'>before<!-- inside custom-info --><!-- adjacent custom-info -->after</custom-info></description><!-- after description -->");
        commentXml = substitute(commentXml, L"</body><binary", L"</body><!-- before binaries --><binary");
        commentXml = substitute(commentXml, L"id=\"note.png\" content-type=\"image/png\">iVBO",
            L"id=\"note.png\" content-type=\"image/png\">iVBO\n<!-- inside binary -->\n");
        commentXml = L"<!-- before document -->" + commentXml + L"<!-- after document -->";
        Result comments;
        comments.document = Load({{}, commentXml});
        const auto secondaryComments = substitute(substitute(secondXml,
            L"<first-name>Amanda", L"<!-- transferred author --><first-name>Amanda"),
            L"<version>", L"<!-- secondary version --><version>");
        const auto mergedComments = Merge({{sourcePath, secondaryComments}, {externalSource, commentXml}}, 1);
        Validate(mergedComments.document, schema);
        check("merge-primary-and-secondary-comment-policy",
            matches(mergedComments.document, L"/comment()[.=' before document '][following-sibling::f:FictionBook]") == 1 &&
            matches(mergedComments.document, L"/comment()[.=' after document '][preceding-sibling::f:FictionBook]") == 1 &&
            matches(mergedComments.document, L"/f:FictionBook/comment()[.=' before description '][following-sibling::*[1][self::f:description]]") == 1 &&
            matches(mergedComments.document, L"/f:FictionBook/comment()[.=' after description '][following-sibling::*[1][self::f:body]]") == 1 &&
            matches(mergedComments.document, L"/f:FictionBook/comment()[.=' before binaries '][following-sibling::*[1][@id='fb2_2_cover.png']]") == 1 &&
            matches(mergedComments.document, L"//f:author[f:first-name='Amanda']/comment()[.=' transferred author ']") == 1 &&
            matches(mergedComments.document, L"//comment()[.=' secondary version ']") == 0 &&
            mergedComments.warnings.size() == 1);
        const auto firstWithComments = Split({sourcePath, commentXml}, 0);
        const auto secondWithComments = Split({sourcePath, commentXml}, 1);
        Validate(firstWithComments.document, schema);
        Validate(secondWithComments.document, schema);
        check("split-comment-ownership",
            matches(firstWithComments.document, L"/comment()") == 2 &&
            matches(secondWithComments.document, L"/comment()") == 2 &&
            matches(firstWithComments.document, L"//f:custom-info/comment()") == 2 &&
            matches(secondWithComments.document, L"//f:custom-info/comment()") == 2 &&
            matches(firstWithComments.document, L"//comment()[.=' retain this ']") == 1 &&
            matches(secondWithComments.document, L"//comment()[.=' retain this ']") == 0);
        const auto commentPath = prefix + L".editor-comments.fb2";
        const bool commentRoundTrip = editorRoundTrip(comments, commentPath, false);
        check("editor-outside-body-comments-roundtrip", commentRoundTrip);
        if (commentRoundTrip) {
            const auto expected = signature(Load({commentPath, {}}));
            check("editor-comments-repeated-save", SaveFile(false) == OK &&
                sameSignature(expected, Load({commentPath, {}})));
            const bool wasDirty = DocChanged(), wasRecoveryDirty = m_doc->DocRelChanged();
            const auto undoCountBefore = m_source.SendMessage(SCI_GETUNDOACTIONS);
            const auto analysis = m_doc->CreateDOMForAnalysis();
            check("editor-outside-body-comments-detached", analysis && matches(analysis, L"/comment()") == 2 &&
                sameSignature(expected, Load({{}, xmlText(analysis)})) &&
                DocChanged() == wasDirty && m_doc->DocRelChanged() == wasRecoveryDirty &&
                m_source.SendMessage(SCI_GETUNDOACTIONS) == undoCountBefore);

            ShowView(SOURCE);
            if (!IsSourceActive()) throw _com_error(E_UNEXPECTED);
            const std::string code(CW2A(readActiveSource().c_str(), CP_UTF8));
            const auto marker = code.find("before document");
            if (marker == std::string::npos) throw _com_error(E_UNEXPECTED);
            const char changedMarker[] = "changed in source";
            m_source.SendMessage(SCI_SETTARGETRANGE, marker, marker + strlen("before document"));
            m_source.SendMessage(SCI_REPLACETARGET, sizeof(changedMarker) - 1, reinterpret_cast<LPARAM>(changedMarker));
            m_source.SendMessage(SCI_UNDO);
            const bool commentUndo = readActiveSource().find(L"<!-- before document -->") != std::wstring::npos;
            m_source.SendMessage(SCI_REDO);
            check("editor-comments-source-undo-redo", commentUndo &&
                readActiveSource().find(L"<!-- changed in source -->") != std::wstring::npos);
            ShowView(BODY);
            const auto fromCode = m_doc->CreateDOMForAnalysis();
            const auto changedInCode = substitute(commentXml, L"before document", L"changed in source");
            check("editor-outside-body-comments-source", !IsSourceActive() && fromCode &&
                sameSignature(signature(Load({{}, changedInCode})), Load({{}, xmlText(fromCode)})));

            const auto html = MSHTML::IHTMLDocument3Ptr(m_doc->m_body.Document());
            const auto chapter = MSHTML::IHTMLElement2Ptr(html->getElementById(L"chapter2"));
            const auto paragraphs = chapter->getElementsByTagName(L"P");
            const auto plain = MSHTML::IHTMLElementPtr(paragraphs->item(paragraphs->length - 1, 0));
            CheckError(plain->put_innerText(_bstr_t(L"Edited paragraph")));
            const auto editedTextXml = substitute(changedInCode, L"Second part", L"Edited paragraph");
            const auto expectedTextEdit = signature(Load({{}, editedTextXml}));
            check("editor-outside-body-comments-text-edit-save", SaveFile(false) == OK &&
                sameSignature(expectedTextEdit, Load({commentPath, {}})));
            const auto metadata = MSHTML::IHTMLInputElementPtr(html->getElementById(L"tiTitle"));
            CheckError(metadata->put_value(_bstr_t(L"Edited title")));
            const auto editedXml = substitute(editedTextXml, L">First</book-title>", L">Edited title</book-title>");
            const auto expectedEdit = signature(Load({{}, editedXml}));
            const auto recoveryPath = prefix + L".editor-comments-recovery.fb2";
            const bool recoverySaved = m_doc->SaveRecoveryCopy(recoveryPath.c_str());
            check("editor-outside-body-comments-recovery", recoverySaved && sameSignature(expectedEdit, Load({recoveryPath, {}})));
            const auto copyPath = prefix + L".editor-comments-copy.fb2";
            ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_SAVE_PATH", copyPath.c_str());
            const bool savedAs = SaveFile(true) == OK;
            ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_SAVE_PATH", nullptr);
            check("editor-outside-body-comments-edits-save-as", savedAs &&
                sameSignature(expectedEdit, Load({copyPath, {}})) && sameSignature(expectedTextEdit, Load({commentPath, {}})));

            const auto customInfo = MSHTML::IHTMLElement2Ptr(html->getElementById(L"ci"));
            const auto customType = MSHTML::IHTMLInputElementPtr(customInfo->getElementsByTagName(L"INPUT")->item(0, 0));
            const auto customValue = MSHTML::IHTMLTextAreaElementPtr(customInfo->getElementsByTagName(L"TEXTAREA")->item(0, 0));
            CheckError(customValue->put_value(_bstr_t(L"Moved surrounding text")));
            CString anchorError;
            check("editor-ambiguous-comment-stops-snapshot",
                !m_doc->CreateDOMForAnalysis(&anchorError) && anchorError.Find(L"custom-info") >= 0 &&
                sameSignature(expectedEdit, Load({copyPath, {}})));
            CheckError(customType->put_value(_bstr_t(L"")));
            CheckError(customValue->put_value(_bstr_t(L"")));
            const auto removed = m_doc->CreateDOMForAnalysis();
            check("editor-removed-field-owns-comment", removed && matches(removed, L"//f:custom-info") == 0 &&
                matches(removed, L"//comment()[.=' inside custom-info ']") == 0 && matches(removed, L"/comment()") == 2);
            CheckError(customType->put_value(_bstr_t(L"fixture")));
            CheckError(customValue->put_value(_bstr_t(L"beforeafter")));
            if (SaveFile(false) != OK) throw _com_error(E_FAIL);
            const bool recoveryReopened = recoverySaved && LoadFile(recoveryPath.c_str()) == OK;
            const auto recovered = recoveryReopened ? m_doc->CreateDOMForAnalysis() : MSXML2::IXMLDOMDocument2Ptr{};
            check("editor-outside-body-comments-recovery-reopen", recovered &&
                sameSignature(expectedEdit, Load({{}, xmlText(recovered)})));
        }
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
        struct CorpusMetrics {
            ULONGLONG analyze{}, build{}, validate{}, writeAndPublish{}, bytes{};
            size_t files{}, sections{}, notes{}, binaries{};
        };
        const auto reportCorpus = [&](LPCSTR mode, const CorpusMetrics& metrics) {
            PROCESS_MEMORY_COUNTERS memory{};
            memory.cb = sizeof(memory);
            CheckError(::GetProcessMemoryInfo(::GetCurrentProcess(), &memory, sizeof(memory)) ? S_OK : E_FAIL);
            CStringA line;
            line.Format("corpus-metrics %s analysis_ms=%llu build_ms=%llu validation_ms=%llu write_publish_ms=%llu "
                "process_cumulative_peak_working_set_bytes=%llu process_cumulative_peak_commit_bytes=%llu "
                "files=%zu bytes=%llu sections=%zu notes=%zu binaries=%zu\n",
                mode, metrics.analyze, metrics.build, metrics.validate, metrics.writeAndPublish,
                static_cast<unsigned long long>(memory.PeakWorkingSetSize), static_cast<unsigned long long>(memory.PeakPagefileUsage),
                metrics.files, metrics.bytes, metrics.sections, metrics.notes, metrics.binaries);
            write(line);
        };
        const auto corpusInput = [&](const Source& source, CorpusMetrics& metrics) {
            const auto started = ::GetTickCount64();
            const auto info = Analyze(source);
            if (!info.error.empty()) throw Error{info.error};
            metrics.analyze += ::GetTickCount64() - started;
            const auto validationStarted = ::GetTickCount64();
            const auto document = Load(source);
            Validate(document, schema);
            std::vector<std::wstring> warnings;
            ValidateSemantics(document, {}, warnings);
            metrics.validate += ::GetTickCount64() - validationStarted;
            ++metrics.files;
            metrics.bytes += info.size;
            metrics.sections += static_cast<size_t>(matches(document, L"//f:section"));
            metrics.notes += info.noteCount;
            metrics.binaries += static_cast<size_t>(matches(document, L"/f:FictionBook/f:binary"));
            return info;
        };
        const auto publishCorpus = [&](const Result& result, const std::wstring& path,
            const std::vector<Source>& documents, CorpusMetrics& metrics) {
            auto phase = OperationPhase::Validate;
            auto started = ::GetTickCount64();
            const auto transition = [&](OperationPhase next) {
                const auto now = ::GetTickCount64();
                auto& duration = phase == OperationPhase::Validate ? metrics.validate : metrics.writeAndPublish;
                duration += now - started;
                started = now;
                phase = next;
            };
            StagedOutput stage(result, path, documents, schema, false, {}, nullptr, nullptr, transition);
            transition(OperationPhase::Publish);
            stage.Commit();
            transition(OperationPhase::Publish);
            WIN32_FILE_ATTRIBUTE_DATA data{};
            CheckError(::GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data) ? S_OK : E_FAIL);
            metrics.bytes += (static_cast<ULONGLONG>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
            ++metrics.files;
            metrics.sections += static_cast<size_t>(matches(result.document, L"//f:section"));
            metrics.notes += result.noteCount;
            metrics.binaries += static_cast<size_t>(matches(result.document, L"/f:FictionBook/f:binary"));
        };
        wchar_t corpus1[MAX_PATH]{}, corpus2[MAX_PATH]{};
        const DWORD corpus1Length = ::GetEnvironmentVariableW(L"FBE_FB2_OPERATIONS_CORPUS_1", corpus1, _countof(corpus1));
        const DWORD corpus2Length = ::GetEnvironmentVariableW(L"FBE_FB2_OPERATIONS_CORPUS_2", corpus2, _countof(corpus2));
        if (corpus1Length && corpus1Length < _countof(corpus1) && corpus2Length && corpus2Length < _countof(corpus2)) {
            const std::vector<Source> corpus{{corpus1, {}}, {corpus2, {}}};
            CorpusMetrics inputsMetrics, metrics;
            MergePlan corpusPlan;
            corpusPlan.deduplicateBinaries = true;
            for (size_t index = 0; index < corpus.size(); ++index) {
                MergeBookSelection selected{index, {}, {}, {}};
                const auto info = corpusInput(corpus[index], inputsMetrics);
                selected.sections.reserve(info.outline.size());
                for (size_t section = 0; section < info.outline.size(); ++section)
                    selected.sections.push_back(section);
                corpusPlan.books.push_back(std::move(selected));
            }
            reportCorpus("merge-input", inputsMetrics);
            const auto started = ::GetTickCount64();
            const auto corpusResult = Merge(corpus, 0, {}, {}, &corpusPlan);
            metrics.build = ::GetTickCount64() - started;
            const auto corpusPath = prefix + L".corpus-merge.fb2";
            publishCorpus(corpusResult, corpusPath, corpus, metrics);
            reportCorpus("merge-output", metrics);
            check("corpus-merge-editor-roundtrip", matches(corpusResult.document, L"/f:FictionBook/f:body[1]/f:section") == 2 &&
                verifyEditorRoundTrip(corpusPath, false));
            check("corpus-deduplication-ran", corpusResult.deduplication.requested);
            CStringA deduplication;
            deduplication.Format("corpus-duplicates-removed=%zu\n", corpusResult.deduplication.removed);
            write(deduplication);
        }
        wchar_t splitCorpusPath[MAX_PATH]{};
        const auto splitCorpusLength = ::GetEnvironmentVariableW(L"FBE_FB2_OPERATIONS_SPLIT_CORPUS", splitCorpusPath, _countof(splitCorpusPath));
        if (splitCorpusLength && splitCorpusLength < _countof(splitCorpusPath)) {
            const Source splitCorpus{splitCorpusPath, {}};
            CorpusMetrics inputsMetrics;
            const auto info = corpusInput(splitCorpus, inputsMetrics);
            reportCorpus("split-input", inputsMetrics);
            std::vector<SplitSelection> top;
            for (size_t index = 0; index < info.outline.size(); ++index)
                if (info.outline[index].parent == NoSection) top.push_back({{index}});
            if (top.size() < 3) throw _com_error(E_UNEXPECTED);
            auto grouped = top;
            grouped[0].sections.push_back(grouped[1].sections.front());
            grouped.erase(grouped.begin() + 1);
            const auto runSplit = [&](LPCSTR mode, const std::wstring& label, std::vector<SplitSelection> selections,
                CorpusMetrics metrics) {
                if (selections.size() < 2) throw _com_error(E_UNEXPECTED);
                auto started = ::GetTickCount64();
                const SplitOperation operation(splitCorpus, selections);
                metrics.analyze += ::GetTickCount64() - started;
                std::vector<std::wstring> sample;
                for (size_t index = 0; index < selections.size(); ++index) {
                    const auto path = prefix + L".corpus-" + label + L"-" + std::to_wstring(index + 1) + L".fb2";
                    started = ::GetTickCount64();
                    const auto result = operation.BuildPart(index);
                    metrics.build += ::GetTickCount64() - started;
                    publishCorpus(result, path, {splitCorpus}, metrics);
                    if (index == 0 || (label == L"size" && index == selections.size() / 2))
                        sample.push_back(path);
                }
                reportCorpus(mode, metrics);
                for (const auto& path : sample)
                    check("corpus-split-part-editor-roundtrip", verifyEditorRoundTrip(path, false));
            };
            const auto splitGroups = [&](LPCSTR mode, const std::wstring& label, std::vector<SplitSelection> selections) {
                const auto started = ::GetTickCount64();
                auto adjusted = AdjustSplitLinks(splitCorpus, std::move(selections), SplitLinkAction::Combine);
                CorpusMetrics metrics;
                metrics.analyze = ::GetTickCount64() - started;
                runSplit(mode, label, std::move(adjusted.parts), metrics);
            };
            splitGroups("top", L"top", std::move(top));
            splitGroups("grouped", L"grouped", std::move(grouped));
            const auto started = ::GetTickCount64();
            const auto sizeParts = PlanSplitBySize(splitCorpus, 4 * 1024 * 1024);
            CorpusMetrics sizeMetrics;
            sizeMetrics.analyze = ::GetTickCount64() - started;
            std::vector<SplitSelection> bySize;
            for (const auto& partBySize : sizeParts) bySize.push_back(partBySize.selection);
            runSplit("size", L"size", std::move(bySize), sizeMetrics);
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
