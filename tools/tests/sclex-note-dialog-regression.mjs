import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import vm from "node:vm";

const scriptRoot = "runtime/Scripts/02_Примечания";
const markerCases = [
  ["12", "radio7", "###"],
  ["15", "radio10", "***"],
  ["17", "radio10", "###"],
  ["19", "radio10", "^^^"],
  ["24", "radio40", "###"]
];

function openDialog(number) {
  const file = fs.readdirSync(scriptRoot).find(name => name.startsWith(number + "_") && name.endsWith(".js"));
  let options;
  const editor = vm.createContext({
    document: { body: {}, getElementById: id => id === "fbw_body" ? {} : null },
    showModelessDialog(file, args) { options = { file, args }; }
  });
  editor.window = editor;
  editor.eval = code => vm.runInContext(code, editor, { timeout: 1000 });
  vm.runInContext(fs.readFileSync(path.join(scriptRoot, file), "utf8"), editor);
  editor.Run();
  assert(options, number + " must open its settings");

  const source = fs.readFileSync(path.join("runtime", options.file), "utf8");
  const inputs = new Map();
  const dialog = vm.createContext({
    window: { dialogArguments: options.args },
    document: { getElementById(id) {
      if (!inputs.has(id)) inputs.set(id, { checked: false, value: "" });
      return inputs.get(id);
    } },
    alert(message) { assert.fail(number + " " + message); }
  });
  for (const block of source.matchAll(/<script\b[^>]*>([\s\S]*?)<\/script>/gi)) {
    vm.runInContext(block[1], dialog, { filename: options.file });
  }
  const previewName = source.match(/window\.open\("([^"]+\.htm)"/)[1];
  const preview = fs.readFileSync(path.join("runtime/HTML", previewName), "utf8");
  const version = "<!-- version " + options.args.versionNum + " -->";
  assert(source.includes(version), options.file + " version");
  assert(preview.includes(version), previewName + " version");
  const cssName = preview.match(/href="css\/([^"]+\.css)"/i)[1];
  assert(fs.existsSync(path.join("runtime/HTML/CSS", cssName)), cssName);
  for (const block of preview.matchAll(/<script\b[^>]*>([\s\S]*?)<\/script>/gi)) {
    new vm.Script(block[1], { filename: previewName });
  }
  return { editor, dialog, inputs, source };
}

function selectMarkers(fixture, number, sign, text = "") {
  const { editor, dialog, inputs, source } = fixture;
  for (const id of [sign, text].filter(Boolean)) {
    assert(source.includes('id="' + id + '"'), number + " missing " + id);
  }
  inputs.clear();
  for (const id of [sign, text].filter(Boolean)) {
    inputs.set(id, { checked: true, value: "" });
  }
  inputs.set("refMarkerStr", { checked: false, value: "@" });
  inputs.set("firstNotePMarkerStr", { checked: false, value: "!" });
  inputs.set("matchNotFromBeginning", { checked: true, value: "" });
  dialog.initVarsForNotes();
  if (number === "12") {
    // Stop at the boundary between dialog setup and edits to the book.
    const evaluate = dialog.evalMyCode;
    dialog.evalMyCode = () => { evaluate(); editor.doAll = () => {}; };
    try { dialog.createNotes(); } finally { dialog.evalMyCode = evaluate; }
  } else {
    dialog.evalMyCode();
    assert.equal(dialog.adjustVars(), undefined);
  }
}

function checkReplacement(editor, before, marker, tail = " end") {
  const firstWrite = new Error("first paragraph write");
  let after;
  const html = before + marker + tail;
  const paragraph = {
    get innerHTML() { return html; },
    get innerText() { return editor.unmakeEntities(html.replace(/<[^>]+>/g, "")); },
    set innerHTML(value) { after = value; throw firstWrite; }
  };
  editor.paragraph = paragraph;
  editor.refMarkersCnt = 0;
  editor.eval("processP_3(paragraph)");
  assert.equal(editor.refMarkersCnt, 1, html);
  assert.throws(() => editor.eval("processP_2(paragraph)"), error => error === firstWrite, html);
  const replaced = after.replace(/<A id='tmpId_\d+'(?: class='note')? href='#tmpId_\d+'>[^<]+<\/A>/i, "|");
  assert.equal(replaced, before + "|" + tail, html);
}

for (const [number, radio, marker] of markerCases) {
  const fixture = openDialog(number);
  const { editor, dialog } = fixture;
  selectMarkers(fixture, number, radio);
  for (const [text, html] of [
    ["&", "&amp;"], ["<xyz>", "&lt;xyz&gt;"], ["A & B", "A &amp; B"],
    ["A < B", "A &lt; B"], ["&lt;xyz&gt;", "&amp;lt;xyz&amp;gt;"]
  ]) {
    assert.equal(editor.unmakeEntities(html), text);
    assert.equal(editor.makeEntities(text), html);
    checkReplacement(editor, html, marker);
  }
  checkReplacement(editor, "<STRONG>A &amp; B</STRONG> <EM>&lt;xyz&gt;</EM>", marker);
  selectMarkers(fixture, number, "radio1");
  checkReplacement(editor, "Prefix &lt;xyz&gt;", "[12]");
  selectMarkers(fixture, number, "radio20");
  checkReplacement(editor, "Prefix &amp;", "@");
  editor.paragraph = { innerHTML: "untouched &amp; text", innerText: "untouched & text" };
  editor.eval("processP_2(paragraph)");
  assert.equal(editor.paragraph.innerHTML, "untouched &amp; text");
  dialog.initVarsForComments();
  assert.equal(dialog.targetBodyName, "comments");
  dialog.initVarsForNotes();
  assert.equal(dialog.targetBodyName, "notes");

  if (number === "24") {
    selectMarkers(fixture, number, "radio40", "radio34");
    assert.equal(editor.refMarkerRegExp.source, "#+");
    assert.equal(editor.firstNotePMarkerREStr, "[*]+");
    assert(editor.containsFirstNotePMarker("*** Note text"));
    assert(!editor.containsFirstNotePMarker("### Body paragraph"));
    selectMarkers(fixture, number, "radio5", "radio39");
    assert.equal(editor.refMarkerRegExp.source, "[*]+");
    assert.equal(editor.firstNotePMarkerREStr, "#+");
    assert(editor.containsFirstNotePMarker("### Note text"));
    assert(!editor.containsFirstNotePMarker("*** Body paragraph"));
  }
}
console.log("Sclex note dialogs: PASS (special characters, markup, marker positions and dialog resources).");
