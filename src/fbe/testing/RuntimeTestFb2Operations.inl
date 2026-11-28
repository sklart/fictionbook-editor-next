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
        const auto activeBefore = xmlText(m_doc->CreateDOMForAnalysis());
        const bool dirtyBefore = DocChanged();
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
        const auto firstXml = start + titleInfo + body + binary(L"cover.png", png) + binary(L"note.png", png) +
            binary(L"unused.png", png) + close;
        const auto secondXml = start + LR"(<stylesheet type="text/css">p { color: navy; }</stylesheet>)" +
            substitute(substitute(titleInfo, L"Alice", L"Amanda"), L"First", L"Second") + body +
            binary(L"cover.png", otherPng) + binary(L"note.png", png) + close;
        const auto externalSource = prefix + L".second-source.fb2";
        Load({{}, secondXml})->save(externalSource.c_str());
        const auto secondBefore = xmlText(Load({externalSource, {}}));
        const std::vector<Source> inputs{{sourcePath, firstXml}, {externalSource, {}}};
        const auto merged = Merge(inputs, 0);
        const auto combined = merged.document;
        Validate(combined, schema);
        check("merge-wrappers", matches(combined, L"/f:FictionBook/f:body[1]/f:section") == 2);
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
        check("merge-css", matches(combined, L"//f:stylesheet[.='p { color: navy; }']") == 1);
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
            Merge({{{}, start + LR"(<stylesheet type="text/css">p { color: red; }</stylesheet>)" +
                firstXml.substr(start.size())}, inputs.back()}, 0);
        }));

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
        const auto crossLink = Split({{}, substitute(firstXml, L"link:href=\"#chapter_n_1\"", L"link:href=\"#chapter2\"")},
            0, {{1, L"Part 2.fb2"}});
        check("split-explicit-cross-link", matches(crossLink.document, L"//f:a[@l:href='Part%202.fb2#chapter2']") == 1);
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
        check("source-and-editor-unchanged", xmlText(Load({sourcePath, {}})) == sourceBefore &&
            xmlText(Load({externalSource, {}})) == secondBefore &&
            xmlText(m_doc->CreateDOMForAnalysis()) == activeBefore && DocChanged() == dirtyBefore);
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
