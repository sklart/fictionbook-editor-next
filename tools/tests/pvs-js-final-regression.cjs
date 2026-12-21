// 14.12.2026 — sklart. PVS-Studio L3-031.
"use strict";
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");
const child = require("node:child_process");

const root = path.resolve(__dirname, "../..");
const folder = "runtime/Scripts/05_Иллюстрации";
const script = fs.readdirSync(path.join(root, folder)).find(name => /^48_.*\.js$/.test(name));
const rel = folder + "/" + script;
const source = process.env.PVS_BASE_REF
    ? child.execFileSync("git", ["show", process.env.PVS_BASE_REF + ":" + rel], { cwd: root, encoding: "utf8" })
    : fs.readFileSync(path.join(root, rel), "utf8");
const first = source.indexOf("    function collectAnchorsDirection(");
const lastFunction = source.indexOf("    function findTextInElement(", first);
const end = /\n    }\r?\n/.exec(source.slice(lastFunction));
const last = lastFunction + end.index + end[0].length;
assert.ok(first >= 0 && last > first);
function element(tag, className = "", children = [], value = "") {
    const node = { nodeName: tag, nodeType: 1, className, childNodes: children, value };
    children.forEach((item, index) => {
        item.parentNode = node;
        item.previousSibling = children[index - 1] || null;
        item.nextSibling = children[index + 1] || null;
    });
    return node;
}
const p = value => element("P", "", [], value);
const image = () => element("DIV", "image");
const section = (...children) => element("DIV", "section", children);
const body = (...children) => element("DIV", "body", children);
const is = className => node => !!node && node.className === className;
const context = {
    isImage: is("image"), isTitle: is("title"), isSection: is("section"), isBody: is("body"),
    getElementText: node => node.value, isEmptyText: value => !value.trim(),
    isEmptyParagraph: node => !node.value.trim(), getParagraphLength: node => node.value.length,
    getAnchorsFromParagraph: node => [node.value], getAnchorsFromText: value => [value],
    shortParagraphThreshold: 5
};
vm.runInNewContext(source.slice(first, last), context, { timeout: 5000 });

function expect(node, direction, ignoreImages, anchors) {
    assert.deepEqual(Array.from(context.collectAnchorsDirection(node, direction, ignoreImages)), anchors);
}

for (const count of [2, 3]) {
    const pictures = Array.from({ length: count }, image);
    body(section(p("Репер слева"), ...pictures, p("Репер справа")));
    expect(pictures[0], 1, true, ["Репер справа"]);
    expect(pictures[count - 1], -1, true, ["Репер слева"]);
    expect(pictures[0], 1, false, []);
    expect(pictures[count - 1], -1, false, []);
}

const firstImage = image();
const lastImage = image();
body(section(p("Выше вложенной секции"), image(), p(""),
    section(firstImage, p("Внутри секции"), lastImage), image(), p(""), p("Ниже вложенной секции")));
expect(firstImage, -1, true, ["Выше вложенной секции"]);
expect(lastImage, 1, true, ["Ниже вложенной секции"]);
expect(firstImage, -1, false, []);
expect(lastImage, 1, false, []);
expect(firstImage, 1, false, ["Внутри секции"]);
expect(lastImage, -1, false, ["Внутри секции"]);

const orphan = image();
body(section(section(image(), orphan, image())));
expect(orphan, -1, true, []);
expect(orphan, 1, true, []);
expect(orphan, 1, false, []);
console.log("PASS L3-031: две и три иллюстрации, границы секции, оба направления и оба режима.");


// The standalone JavaScript wrapper opens this real HTML dialog, so compile its
// inline code and exercise the empty-list and Undo lifecycle without MSHTML.
const tocDialog = fs.readFileSync(path.join(root, "runtime/HTML/Разметить заголовки разделов согласно оглавлению документа - основной диалог.htm"), "utf8");
const tocSource = /<script\b[^>]*>([\s\S]*?)<\/script\s*>/i.exec(tocDialog);
assert.ok(tocSource);
const tocCalls = [];
const tocInput = { value: "" };
const tocControls = {
    contentsTextArea: tocInput,
    radio1: { checked: true },
    radio2: { checked: false },
    checkbox1: { checked: false }
};
const tocMarkers = new Map();
const range = { moveToElementText() {}, setEndPoint() {}, select() {} };
const tocMainDocument = {
    getElementById(id) { return id === "fbw_body" ? { firstChild: null } : tocMarkers.get(id); },
    body: { createTextRange() { return range; } }
};
const tocWindow = {
    external: { GetNBSP() { return "\u00a0"; } },
    myBeginUndoUnit() { tocCalls.push("begin"); },
    myEndUndoUnit() { tocCalls.push("end"); }
};
const tocContext = {
    window: { dialogArguments: { window: tocWindow, mainDocument: tocMainDocument, unusualSpaces: "\u00a0", versionNum: "4.4" } },
    document: { getElementById(id) { return tocControls[id]; } },
    alert(message) { tocCalls.push(message); }
};
vm.runInNewContext(tocSource[1], tocContext, { timeout: 5000 });
for (const emptyContents of ["", "\r\n\r\n"]) {
    tocInput.value = emptyContents;
    tocContext.markupTitles();
}
assert.equal(tocCalls.length, 2);
assert.ok(tocCalls.every(message => message.includes("Список не содержит")));
assert.equal(tocContext.undoBeginMade, false);
tocInput.value = "Глава первая";
tocContext.markupTitles();
assert.equal(tocCalls.filter(message => message === "begin").length, 1);
assert.equal(tocContext.undoBeginMade, true);
for (const id of ["mtbc_BlockStart", "mtbc_BlockEnd"]) {
    tocMarkers.set(id, { removeNode() { tocMarkers.delete(id); } });
}
tocContext.removeBlockMarkers();
tocContext.removeBlockMarkers();
assert.equal(tocMarkers.size, 0);
assert.equal(tocCalls.filter(message => message === "end").length, 1);
assert.equal(tocContext.undoBeginMade, false);
console.log("PASS TOC dialog: syntax, empty list, balanced Undo and idempotent marker cleanup.");
