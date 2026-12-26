function Run() {
    var api = window.external;
    var view = "@@VIEW@@";
    var injectDiscardFailure = "@@FAULT@@";
    var book = "@@BOOK@@";
    var report = "@@REPORT@@";
    var copy = "@@COPY@@";
    var step = "start";
    function check(condition, name) {
        step = name;
        if (!condition) throw new Error(name + " | " + api.GetLastSourceDiagnostic());
    }
    function rejects(callback, name, requireDescription) {
        var caught = null;
        try { callback(); } catch (error) { caught = error; }
        check(caught && (!requireDescription || caught.description), name);
    }
    function state() {
        return [api.GetXML(), api.GetDocumentFilePath(), api.GetDocumentEncoding(),
            api.IsDocumentModified(), api.CanUndo(), api.CanRedo()].join("\n--\n");
    }
    function replace(from, to) {
        var before = api.GetXML(), after = before.replace(from, to);
        check(after !== before, "fixture marker " + from);
        return after;
    }
    function makeDom(xml) {
        var dom = api.GetXMLDocument();
        check(dom.loadXML(xml), "MSXML fixture");
        return dom;
    }
    function reset() {
        check(api.OpenDocument(book, "discard") && api.SetCurrentViewMode(view) &&
            api.GetCurrentViewMode() === view && !api.IsDocumentModified(), "open " + view);
    }
    function testMethod(useDom) {
        var method = useDom ? "SetXMLDocument" : "SetXML";
        function input(xml) { return useDom ? makeDom(xml) : xml; }
        function apply(xml, flag, action) {
            if (arguments.length === 2) return api[method](input(xml), flag);
            return api[method](input(xml), flag, action);
        }

        reset();
        var original = api.GetXML();
        check(api[method](input(original)) === true && !api.IsDocumentModified() &&
            !api.CanUndo() && !api.CanRedo(), method + " old no-op");
        check(apply(replace("XML_API_BEFORE", "XML_FIRST"), "false") === true &&
            api.CanUndo(), method + " string false is a name");
        check(apply(replace("XML_FIRST", "XML_SECOND"), true, "\u041f\u0440\u0430\u0432\u043a\u0430 XML") === undefined &&
            api.IsDocumentModified(), method + " named true");
        check(apply(replace("XML_SECOND", "XML_THIRD").replace("AQID", "BAUG"), true) === undefined,
            method + " default true");
        check(api.Undo() && api.GetXML().indexOf("XML_SECOND") >= 0 &&
            api.GetXML().indexOf("AQID") >= 0, method + " first undo");
        check(api.Undo() && api.GetXML().indexOf("XML_FIRST") >= 0, method + " second undo");
        check(api.Undo(), method + " third undo executes");
        var restoredXml = api.GetXML();
        if (restoredXml !== original) {
            var mismatch = 0;
            while (mismatch < restoredXml.length && mismatch < original.length &&
                restoredXml.charAt(mismatch) === original.charAt(mismatch)) ++mismatch;
            throw new Error(method + " restored XML differs at " + mismatch +
                ": expected [" + original.substr(mismatch, 100) + "], got [" + restoredXml.substr(mismatch, 100) + "]");
        }
        check(!api.IsDocumentModified(), method + " undo reaches save point");
        check(api.Redo() && api.GetXML().indexOf("XML_FIRST") >= 0 &&
            api.Redo() && api.GetXML().indexOf("XML_SECOND") >= 0 &&
            api.Redo() && api.GetXML().indexOf("XML_THIRD") >= 0 &&
            api.GetXML().indexOf("BAUG") >= 0, method + " ordered redo restores bytes");
        check(api.Undo() && api.CanUndo() && api.CanRedo(), method + " branched history");
        var before = state();
        check(apply(api.GetXML(), true, "") === undefined && state() === before, method + " true no-op preserves history");
        rejects(function () { api[method](); }, method + " missing XML");
        rejects(function () { api[method](null, true); }, method + " null XML");
        if (useDom) rejects(function () { api.SetXMLDocument(window.document, true); }, method + " non-MSXML DOM", true);
        else rejects(function () { api.SetXML("<malformed>", true); }, method + " malformed XML", true);
        rejects(function () { apply(api.GetXML(), 0); }, method + " numeric flag");
        rejects(function () { apply(api.GetXML(), 1); }, method + " second numeric flag");
        rejects(function () { apply(api.GetXML(), null); }, method + " null flag");
        rejects(function () { apply(api.GetXML(), "true", "extra"); }, method + " string plus third");
        rejects(function () { apply(api.GetXML(), undefined, "extra"); }, method + " omitted flag plus third");
        rejects(function () { apply(api.GetXML(), true, 1); }, method + " numeric action");
        rejects(function () { api[method](input(api.GetXML()), true, "label", "extra"); }, method + " fourth argument");
        rejects(function () {
            apply(api.GetXML().replace("<genre>prose</genre>", "<unknown/>"), false);
        }, method + " schema rejection", true);
        rejects(function () {
            apply(api.GetXML().replace(/encoding="[^"]+"/i, 'encoding="unknown-fbe-encoding"'), false);
        }, method + " encoding rejection", true);
        rejects(function () {
            apply(api.GetXML().replace("?>", ' standalone="yes"?>'), true);
        }, method + " standalone rejection", true);
        var dtdXml = api.GetXML().replace("?>", "?>\n<!DOCTYPE FictionBook []>");
        if (useDom) {
            var dtdDom = api.GetXMLDocument();
            dtdDom.setProperty("ProhibitDTD", false);
            dtdDom.resolveExternals = false;
            check(dtdDom.loadXML(dtdXml), method + " local DTD input prepared");
            rejects(function () { api.SetXMLDocument(dtdDom, false); }, method + " DTD rejection", true);
        } else {
            rejects(function () { api.SetXML(dtdXml, false); }, method + " DTD rejection", true);
        }
        check(state() === before, method + " refusals preserve document and both histories");

        if (view === "design") {
            step = method + " open undo group";
            api.BeginUndoUnit(window.document, "open unit");
            try {
                rejects(function () { apply(replace("XML_SECOND", "XML_LOCKED"), false); }, method + " open undo group", true);
            } finally { api.EndUndoUnit(window.document); }
            check(state() === before, method + " open group preserved");
        }
        check(apply(replace("XML_SECOND", "XML_BRANCH"), true, undefined) === undefined &&
            !api.CanRedo() && api.CanUndo(), method + " new branch invalidates redo");
        check(api.Undo() && api.CanUndo() && api.CanRedo(), method + " undo before discard");
        var finalDom = makeDom(replace("XML_SECOND", "XML_FINAL").replace("AQID", "BwgJ")
            .replace("#old-cover.png", "#new-cover.png"));
        finalDom.selectSingleNode("//*[local-name()='book-title']").text = "XML Title 287";
        var section = finalDom.selectSingleNode("//*[local-name()='section']");
        var paragraph = finalDom.createNode(1, "p", "http://www.gribuser.ru/xml/fictionbook/2.0");
        paragraph.setAttribute("id", "compat-added");
        paragraph.text = "Added paragraph";
        section.appendChild(paragraph);
        check(apply(finalDom.xml, false, "ignored") === undefined &&
            api.GetXML().indexOf("XML_FINAL") >= 0 && api.GetXML().indexOf("BwgJ") >= 0 &&
            api.IsDocumentModified() && !api.CanUndo() && !api.CanRedo() &&
            !api.Undo() && !api.Redo() && api.GetDocumentFilePath() === book, method + " false commits and clears both stacks");
        var views = ["description", "design", "source"];
        for (var index = 0; index < views.length; ++index) {
            var nextView = views[index];
            check(api.SetCurrentViewMode(nextView), method + " switch to " + nextView);
            check(!api.CanUndo() && !api.CanRedo() && !api.Undo() && !api.Redo(),
                method + " no stale history in " + nextView);
        }
        check(api.GetXML().indexOf("XML_FINAL") >= 0 && api.GetXML().indexOf("BwgJ") >= 0 &&
            api.GetXML().indexOf("#new-cover.png") >= 0 && api.GetXML().indexOf("#runtime.bin") >= 0 &&
            api.GetXML().indexOf("Added paragraph") >= 0, method + " preserve cross-view XML and binary bytes");
        check(api.SaveDocumentCopy(copy, true) && api.GetDocumentFilePath() === book &&
            api.IsDocumentModified(), method + " save copy preserves path and dirty state");

        reset();
        check(apply(replace("XML_API_BEFORE", "XML_ENCODING").replace(/encoding="[^"]+"/i, 'encoding="windows-1251"'), true) === undefined &&
            api.GetDocumentEncoding().toLowerCase() === "windows-1251" && api.Undo() &&
            api.GetDocumentEncoding().toLowerCase() === "utf-8" && !api.IsDocumentModified() &&
            api.Redo() && api.GetDocumentEncoding().toLowerCase() === "windows-1251" &&
            api.GetXML().indexOf("XML_ENCODING") >= 0, method + " encoding undo and redo");
        check(api.Undo() && api.CanRedo() && !api.IsDocumentModified(), method + " clean redo exists");
        check(apply(api.GetXML(), false) === undefined && !api.IsDocumentModified() &&
            !api.CanUndo() && !api.CanRedo(), method + " false no-op clears history without dirty");
    }
    function testDiscardFailure() {
        reset();
        check(api.SetXML(replace("XML_API_BEFORE", "XML_ONE")) &&
            api.SetXML(replace("XML_ONE", "XML_TWO")) &&
            api.Undo() && api.CanUndo() && api.CanRedo(), "existing history before fault");
        var before = state();
        rejects(function () {
            api.SetXML(replace("XML_ONE", "XML_FAULT_REPLACEMENT"), false);
        }, "discard failure", true);
        check(state() === before && api.Redo() && api.GetXML().indexOf("XML_TWO") >= 0 &&
            api.Undo() && api.GetXML().indexOf("XML_ONE") >= 0, "discard failure preserved content and history");
        check(api.SetXML(replace("XML_ONE", "XML_RETRY"), false) === undefined &&
            api.GetXML().indexOf("XML_RETRY") >= 0 && !api.CanUndo() && !api.CanRedo(), "retry after discard failure");
    }

    try {
        if (injectDiscardFailure) testDiscardFailure();
        else {
            testMethod(false);
            testMethod(true);
        }
        check(api.NewDocument("discard") && !api.IsDocumentModified() && api.ExitApplication(), "clean exit");
        api.WriteTextFile(report, "PASS");
    } catch (error) {
        api.WriteTextFile(report, step + ": " + String(error.description || error.message || error));
    }
}
