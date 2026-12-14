// 14.12.2026 — sklart. Регрессии для ошибок, выявленных PVS-Studio.
"use strict";
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

const scripts = path.join(__dirname, "../../runtime/Scripts");
function source(folder, prefix) {
  const dir = path.join(scripts, folder);
  const files = fs.readdirSync(dir).filter(name => name.startsWith(prefix) && name.endsWith(".js"));
  assert.equal(files.length, 1, prefix);
  const bytes = fs.readFileSync(path.join(dir, files[0]));
  const encoding = bytes[0] === 255 && bytes[1] === 254 ? "utf16le" : "utf8";
  return bytes.toString(encoding).replace(/^\uFEFF/, "").replace(/\r\n/g, "\n");
}
function check(name, run) {
  try {
    run();
    console.log("PASS " + name);
  } catch (error) {
    console.error("FAIL " + name + "\n" + error.stack);
    process.exitCode = 1;
  }
}
function environment(document, extra = {}) {
  const calls = [];
  const external = {
    BeginUndoUnit() { calls.push("begin"); },
    EndUndoUnit() { calls.push("end"); },
    GetNBSP() { return "\u00A0"; }
  };
  return { calls, document, window: { external }, ...extra };
}
function run(code, context) {
  vm.runInNewContext(code + "\nRun();", context, { timeout: 5000 });
}

for (const [folder, prefix, count] of [
  ["02_Примечания", "07_", 1], ["02_Примечания", "08_", 1],
  ["02_Примечания", "09_", 1], ["03_Комментарии", "07_", 1],
  ["03_Комментарии", "08_", 1], ["17_Перенос примечаний в скобки", "03_", 2]
]) {
  check("Позиция курсора: " + folder + "/" + prefix, () => {
    // Изолируем блок навигации. Полный скрипт обращается к индексированным
    // COM-свойствам JScript, которые обычный движок Node не исполняет.
    const fragments = [...source(folder, prefix).matchAll(
      /el2=el\.firstChild;\s*whileFlag=true;\s*while \(whileFlag\)[\s\S]*?GoTo\(el\.firstChild\);/g)];
    assert.equal(fragments.length, count);
    for (const [fragment] of fragments) {
      const nested = { nodeName: "DIV", firstChild: { nodeName: "P" }, nextSibling: null };
      const paragraph = { nodeName: "P" };
      for (const [child, sibling, expected] of [
        [nested, null, [nested]], [nested, paragraph, [paragraph]], [null, null, []]
      ]) {
        nested.nextSibling = sibling;
        const moves = [];
        vm.runInNewContext(fragment, {
          el: { firstChild: child }, GoTo: target => moves.push(target)
        }, { timeout: 2000 });
        assert.deepEqual(moves, expected);
      }
    }
  });
}

function linkChildren(parent, children) {
  parent.firstChild = children[0] || null;
  children.forEach((child, index) => {
    child.parentNode = parent;
    child.nextSibling = children[index + 1] || null;
  });
}
function element(nodeName, attributes = {}) {
  return { nodeType: 1, nodeName, firstChild: null, nextSibling: null, ...attributes };
}
function text(value) {
  return { nodeType: 3, nodeValue: value, firstChild: null, nextSibling: null };
}
check("Регистр во фрагменте с границей узлов форматирования", () => {
  const code = source("01_Регистр", "07_");
  for (const [input, expected] of [
    [["аб", "cd"], ["АБ", "CD"]],
    [["АБ", "CD"], ["Аб", "cd"]],
    [["АБ", "cd"], ["аб", "cd"]],
    [["Аб", "cd"], ["аб", "cd"]],
    [["А", "Б"], ["А", "б"]],
    [["А ", "Б"], ["а ", "б"]],
    [["А", " Б"], ["а", " б"]]
  ]) {
    const removed = [];
    const p = element("P", { removeChild(child) { removed.push(child); } });
    const start = element("B", { getAttribute: () => "BlockStart" });
    const end = element("B", { getAttribute: () => "BlockEnd" });
    const em = element("EM");
    const runs = input.map(text);
    const outside = [text("ДО "), text(" после")];
    linkChildren(em, [runs[1]]);
    linkChildren(p, [outside[0], start, runs[0], em, end, outside[1]]);
    const range = {
      parentElement: () => p,
      getClientRects: () => [{ left: 0, top: 0 }],
      compareEndPoints: () => -1,
      duplicate() { return this; },
      collapse() {}, pasteHTML() {}, moveToElementText() {}, setEndPoint() {}, select() {}
    };
    const document = {
      selection: { createRange: () => range },
      elementFromPoint: () => p,
      body: { createTextRange: () => range },
      getElementById: () => ({ document })
    };
    const context = environment(document);
    run(code, context);
    assert.deepEqual(runs.map(node => node.nodeValue), expected, input.join(""));
    assert.deepEqual(outside.map(node => node.nodeValue), ["ДО ", " после"]);
    assert.deepEqual(removed, [start, end]);
    assert.deepEqual(context.calls, ["begin", "end"]);
    assert.equal("ProcessindEnded" in context, false);
  }
});

check("Регистр в выделении TEXTAREA", () => {
  const code = source("01_Регистр", "07_");
  for (const [value, expected] of [["аб cd", "АБ CD"], ["АБ CD", "Аб cd"], ["Аб cd", "аб cd"]]) {
    const field = element("TEXTAREA");
    const document = {
      selection: { createRange: () => ({ text: value, parentElement: () => field }) },
      body: {
        createTextRange: () => ({
          moveToElementText() {},
          setEndPoint(point) { this.text = point === "EndToStart" ? "[" : "]"; }
        })
      }
    };
    run(code, environment(document));
    assert.equal(field.value, "[" + expected + "]");
  }
});

check("Звёздочки в стихах: да, нет и отмена", () => {
  const code = source("09_Стихи", "11_");
  const original = [
    "<DIV class=section>", "<DIV class=poem><DIV class=stanza>", "<P>Первая строка</P>",
    "<P>* * *</P>", "<P>Последняя строка</P>", "</DIV></DIV></DIV>"
  ].join("\r\n");
  for (const [stars, minimum] of [[false, 3], [true, 3], [true, null]]) {
    const body = element("DIV", { className: "body", innerHTML: original });
    const root = element("DIV");
    linkChildren(body, [element("P", { innerHTML: "Строка" })]);
    linkChildren(root, [body, element("DIV")]);
    Object.defineProperty(root, "innerHTML", { get: () => body.innerHTML });
    const answers = [false, false, stars];
    const context = environment({ getElementById: () => root }, {
      confirm: () => answers.shift(), prompt: () => minimum, alert() {}, MsgBox() {}
    });
    run(code, context);
    assert.deepEqual(answers, []);
    if (minimum === null) {
      assert.equal(body.innerHTML, original);
      assert.deepEqual(context.calls, []);
      continue;
    }
    assert.equal((body.innerHTML.match(/class=stanza/g) || []).length, stars ? 3 : 1);
    assert.match(body.innerHTML, /Первая строка[\s\S]*\* \* \*[\s\S]*Последняя строка/);
    assert.deepEqual(context.calls, ["begin", "end"]);
  }
});

check("Подзаголовки: жирность, курсив, оба начертания и отсутствие изменений", () => {
  const code = source("13_Заголовки, подзаголовки, пустые строки", "530_");
  for (const [html, bold, italic] of [
    ["<STRONG>Текст</STRONG>", true, false],
    ["<EM>Текст</EM>", false, true],
    ["<EM><STRONG>Текст</STRONG></EM>", true, true],
    ["Текст", false, false]
  ]) {
    const p = element("P", { className: "subtitle", innerHTML: html });
    const plain = element("P", { className: "", innerHTML: "<EM>Соседний</EM>" });
    const body = element("DIV", { className: "body" });
    const root = element("DIV", { nextSibling: element("DIV") });
    linkChildren(body, [p, plain]);
    linkChildren(root, [body]);
    const messages = [];
    const context = environment({ getElementById: () => root }, { MsgBox: m => messages.push(m) });
    run(code, context);
    assert.equal(p.innerHTML, "Текст");
    assert.equal(plain.innerHTML, "<EM>Соседний</EM>");
    assert.equal(messages.length, 1);
    assert.equal(messages[0].includes("Статистика"), bold || italic);
    assert.equal(/жирных подзаголовков:\s+1/.test(messages[0]), bold);
    assert.equal(/курсивных подзаголовков:\s+1/.test(messages[0]), italic);
    assert.deepEqual(context.calls, ["begin", "end"]);
  }
});

check("Римские числа: похожие буквы, регистр и границы слов", () => {
  const code = source("21_Поиск и замена", "88_");
  for (const [value, expected, answer] of [
    ["Слово — ХIV, iv, XII, 90-х; обычная строка.", "Слово — XIV, IV, XII, 90-х; обычная строка.", true],
    ["Слово — ХIV, iv, XII, 90-х; обычная строка.", "Слово — ХIV, iv, XII, 90-х; обычная строка.", false],
    ["Обычная строка без чисел и слово CIVIC.", "Обычная строка без чисел и слово CIVIC.", true]
  ]) {
    const runText = text(value);
    const p = element("P", { tagName: "P", sourceIndex: 2, childNodes: [runText] });
    const body = element("DIV", { className: "body", getAttribute: () => null, childNodes: [p] });
    const root = element("DIV", { getElementsByTagName: () => [body] });
    linkChildren(root, [body]);
    linkChildren(body, [p]);
    linkChildren(p, [runText]);
    const messages = [];
    run(code, environment({ getElementById: () => root }, {
      AskYesNo: message => { messages.push(message); return answer; }, MsgBox() {}
    }));
    assert.equal(runText.nodeValue, expected);
    if (value.includes("ХIV")) assert.equal(messages.length, 1);
  }
});

check("Разделители терминов сохраняют набор кодовых позиций", () => {
  const code = source("19_Обработка форматирования", "71_");
  const functions = ["isEmDash", "isEnDash", "isHyphenChar"].map(name => {
    const match = code.match(new RegExp("function " + name + "\\(ch\\)\\s*\\{[^}]+\\}"));
    assert.ok(match, name);
    return match[0];
  });
  const result = vm.runInNewContext(functions.join("\n") + "\n[isEmDash, isEnDash, isHyphenChar]");
  for (const [position, em, en, hyphen] of [
    [0x2014, true, false, false], [0x2013, false, true, false],
    [0x002D, false, false, true], [0x2010, false, false, true],
    [0x2011, false, false, false], [0x2212, false, false, false]
  ]) {
    const char = String.fromCharCode(position);
    assert.deepEqual(Array.from(result, accepts => accepts(char)), [em, en, hyphen]);
  }
});

for (const prefix of ["00_", "01_", "02_", "03_", "04_", "05_"]) {
  check("Версия FB2 и история в шаблоне дескрипшена " + prefix, () => {
    // Только вычисление версии и префикса записи. Прочие ветви шаблона
    // требуют пользовательской конфигурации и COM-интерфейсов редактора.
    const code = source("22_Дескрипшен", prefix);
    const block = code.slice(code.indexOf("var versionFile="), code.search(/var reHist1[12]/));
    assert.match(block, /if \(newVersion\.length <=10\)/);
    for (const [current, version, prefixText, changed] of [
      ["9.9", "9.10", "v.9.10 — ", true],
      ["12345678.9", "12345678.9", "", false]
    ]) {
      const field = { value: current };
      const context = {
        document: { getElementById: () => field },
        documentInfoVersion: false, change_D01: false
      };
      vm.runInNewContext(block, context, { timeout: 5000 });
      assert.equal(field.value, version);
      assert.equal(context.versionText, prefixText);
      assert.equal(context.change_D01, changed);
    }
  });
}
