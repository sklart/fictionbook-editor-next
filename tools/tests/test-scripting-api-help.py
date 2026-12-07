"""Regression checks for the generated offline API reference and its package."""
import json
from pathlib import Path
import re
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/docs"))
from check_scripting_api import expected_methods
from generate_scripting_api import (
    BATCH_EXAMPLE, BATCH_SCRIPTS_ANCHOR, COMPATIBILITY_ANCHOR, EDITION, ENGLISH_FIELDS,
    PRACTICAL_EXAMPLES, PRACTICAL_EXAMPLES_ANCHOR, english_edition, generate, methods, validate_navigation,
)
from scripting_reference_layout import validate_categories


COMPATIBILITY_METHODS = (
    "getxmldocument", "getxml", "setxmldocument", "setxml", "savedocument",
    "savedocumentas", "savedocumentcopy", "opendocument", "newdocument", "validatedocument",
    "validatexmldocument", "validatexml", "isdocumentmodified", "getdocumentencoding",
    "setdocumentencoding", "selectfolder", "selectfile", "selectsavefile", "closedocument",
)


class ScriptingApiHelpTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        def read(name):
            return (ROOT / name).read_text(encoding="utf-8-sig")

        cls.locales = tuple(json.loads(read("localization/regex-help-html.json")))
        methods = expected_methods(read("src/contracts/fbe.idl"), read("src/fbe/ExternalHelper.cpp"))
        cls.anchors = {f"api-{name.lower()}" for name in methods}
        cls.new_methods = {name.lower() for name, dispid in methods.items() if 186 <= dispid <= 249}
        cls.manifest = json.loads(read("packaging/package-manifest.json"))
        cls.categories = json.loads(read("localization/scripting-api-categories.json"))
        cls.temp = tempfile.TemporaryDirectory()
        cls.output = Path(cls.temp.name) / "Help"
        generate(cls.output, check=False)

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def test_every_locale_has_every_method(self):
        manifest = set(self.manifest["core"]["required"])
        for locale in self.locales:
            with self.subTest(locale=locale):
                html = (self.output / locale / "scripting-api.html").read_text(encoding="utf-8")
                self.assertEqual(self.anchors, set(re.findall(r'<a id="(api-[a-z0-9]+)" class="anchor">', html)))
                self.assertIn(f'<html lang="{locale}">', html)
                self.assertIn('href="../help-common.css"', html)
                self.assertIn(f"Help\\{locale}\\scripting-api.html", manifest)
                self.assertIn('class="js-keyword"', html)
                self.assertEqual(len(self.locales) - 1, html.count("hreflang="))
        for file in ("help-common.css", "scripting-api.css", "scripting-api.js", "scripting-api.md"):
            self.assertIn(f"Help\\{file}", manifest)
        self.assertEqual((ROOT / "docs/scripting-api.md").read_bytes(),
                         (self.output / "scripting-api.md").read_bytes())
        self.assertIn("Help\\" + BATCH_EXAMPLE.replace("/", "\\"), manifest)
        self.assertEqual((ROOT / "docs" / BATCH_EXAMPLE).read_bytes(),
                         (self.output / BATCH_EXAMPLE).read_bytes())

    def test_missing_and_stale_fail(self):
        generate(self.output, check=True)
        page = self.output / "ru-RU/scripting-api.html"
        content = page.read_bytes()
        try:
            page.write_bytes(content + b"\n")
            with self.assertRaisesRegex(ValueError, "stale"):
                generate(self.output, check=True)
            page.unlink()
            with self.assertRaisesRegex(ValueError, "Missing"):
                generate(self.output, check=True)
        finally:
            page.write_bytes(content)

    def test_batch_examples_keep_navigation_and_copyable_code(self):
        names = ("library", "attachments", "structure", "replace", "convert", "form")
        canonical = None
        for locale in self.locales:
            with self.subTest(locale=locale):
                html = (self.output / locale / "scripting-api.html").read_text(encoding="utf-8")
                aside = html.split("<aside>", 1)[1].split("</aside>", 1)[0]
                self.assertTrue(bool(re.search(r'href="#examples-batch">[^<]+\(\.batch\.js\)', aside)))
                section = html.split(f'id="{BATCH_SCRIPTS_ANCHOR}" class="anchor"></a>', 1)[1]
                codes = []
                for name in names:
                    fragment = section.split(f'id="batch-example-{name}" class="anchor"></a>', 1)[1]
                    example = fragment.split("</figure>", 1)[0]
                    self.assertIn('class="copy"', example)
                    self.assertIn('class="js-keyword"', example)
                    codes.append(example.split("<pre><code>", 1)[1].split("</code>", 1)[0])
                if canonical is None:
                    canonical = codes
                self.assertEqual(canonical, codes)
        for locale, legacy in (("ru-RU", "готовые-сценарии-для-контроллера"),
                               ("en-US", "controller-examples")):
            html = (self.output / locale / "scripting-api.html").read_text(encoding="utf-8")
            self.assertIn(f'id="{legacy}"', html)

    def test_practical_examples_are_available_offline(self):
        examples = ("batch-ui", "form", "table", "preview", "text", "confirm")
        for name in PRACTICAL_EXAMPLES:
            self.assertEqual((ROOT / "docs" / name).read_bytes(), (self.output / name).read_bytes())
        for locale in self.locales:
            with self.subTest(locale=locale):
                html = (self.output / locale / "scripting-api.html").read_text(encoding="utf-8")
                aside = html.split("<aside>", 1)[1].split("</aside>", 1)[0]
                self.assertTrue('href="#practical-examples"' in aside)
                if locale in {"ru-RU", "en-US"}:
                    section = html.split(f'id="{PRACTICAL_EXAMPLES_ANCHOR}" class="anchor"></a>', 1)[1]
                    section = section.split('id="compatibility" class="anchor"></a>', 1)[0]
                    for anchor, name in zip(examples, PRACTICAL_EXAMPLES, strict=True):
                        sample = section.split(f'id="practical-api-{anchor}" class="anchor"></a>', 1)[1]
                        self.assertIn(f'href="../{name}"', sample.split("</figure>", 1)[0])
                        self.assertIn('class="copy"', sample.split("</figure>", 1)[0])
                    self.assertEqual(10, len(re.findall(r'id="complex-[^"]+" class="anchor"', section)))
                else:
                    for anchor in examples:
                        for full_locale in ("ru-RU", "en-US"):
                            self.assertIn(f'href="../{full_locale}/scripting-api.html#practical-api-{anchor}"', html)

    def test_one_classification_drives_articles_sidebar_and_search(self):
        self.assertEqual(17, len(self.categories))
        chapters = ("getting-started", "method-reference", "practical-examples", "compatibility")
        for locale in self.locales:
            with self.subTest(locale=locale):
                html = (self.output / locale / "scripting-api.html").read_text(encoding="utf-8")
                aside, main = html.split("<aside>", 1)[1].split("<main>", 1)
                for group in (chapters, ("first-script", "script-types", "reference-conventions"),
                              ("fbe-286-compatibility", "reference-errors", "reference-history")):
                    self.assertEqual(list(group), sorted(group, key=lambda key: main.index(f'id="{key}"')))
                header = html.split('<header class="reference-header">', 1)[1].split("</header>", 1)[0]
                search = header.split('<ul id="results" hidden>', 1)[1].split("</ul>", 1)[0]
                method_search = re.findall(r'<li><a href="#(api-[a-z0-9]+)">', search)
                chapter_ids = tuple(re.findall(
                    r'<a id="([^"]+)" class="anchor"></a>\n<h2', main))
                self.assertEqual(chapters, tuple(key for key in chapter_ids if key in chapters))
                rendered_groups = re.findall(
                    r'<details class="category-nav"><summary><a href="#category-([a-z]+)">.*?</summary><ul>(.*?)</ul></details>',
                    aside)
                self.assertEqual(list(self.categories), [key for key, _ in rendered_groups])
                expected_order = []
                category_boundaries = list(re.finditer(r'<a id="category-([a-z]+)" class="anchor"></a>', main))
                for position, ((key, links), boundary) in enumerate(zip(rendered_groups, category_boundaries, strict=True)):
                    self.assertEqual(key, boundary[1])
                    expected = [f"api-{name.lower()}" for name in self.categories[key]]
                    self.assertEqual(expected, re.findall(r'href="#(api-[a-z0-9]+)"', links))
                    end = category_boundaries[position + 1].start() if position + 1 < len(category_boundaries) else main.index('id="alphabetical-index"')
                    self.assertEqual(expected, re.findall(r'<a id="(api-[a-z0-9]+)" class="anchor">', main[boundary.end():end]))
                    expected_order.extend(expected)
                self.assertEqual(expected_order, method_search)
                self.assertEqual(self.anchors, set(expected_order))
                alphabetical = main.split('id="alphabetical-index"', 1)[1].split("</ul>", 1)[0]
                self.assertEqual(sorted(self.anchors), re.findall(r'href="#(api-[a-z0-9]+)"', alphabetical))

    def test_classification_rejects_missing_duplicate_or_unknown_methods(self):
        doc = EDITION.split((ROOT / "docs/scripting-api.md").read_text(encoding="utf-8-sig"))[0]
        api = methods(doc)
        validate_categories(self.categories, api)
        first = next(iter(self.categories))
        names = self.categories[first]
        for replacement, failure in ((names[1:], "missing"), (names + names[:1], "duplicates"),
                                     (names + ["UnknownFutureMethod"], "unknown")):
            with self.subTest(failure=failure), self.assertRaisesRegex(ValueError, rf"{failure}=\['"):
                validate_categories({**self.categories, first: replacement}, api)
        with self.assertRaisesRegex(ValueError, r"missing=\['newmethod'"):
            validate_categories(self.categories, {**api, "newmethod": ("NewMethod()", (), "", "")})

    def test_full_articles_use_one_contract_template(self):
        labels = {
            "ru-RU": ("Назначение", "Сигнатура и параметры", "Контекст выполнения", "Параметры",
                      "Возвращаемое значение", "Особенности, ограничения и ошибки",
                      "Пример → результат", "Ожидаемый результат", "См. также"),
            "en-US": ("Purpose", "Signature and parameters", "Execution context", "Parameters",
                      "Return value", "Behavior, limitations and errors", "Example and result",
                      "Expected result", "See also"),
        }
        for locale, fields in labels.items():
            html = (self.output / locale / "scripting-api.html").read_text(encoding="utf-8")
            methods = html.split('id="method-reference"', 1)[1].split('id="alphabetical-index"', 1)[0]
            blocks = re.split(r'<a id="api-([a-z0-9]+)" class="anchor"></a>', methods)
            for name, body in zip(blocks[1::2], blocks[2::2], strict=True):
                with self.subTest(locale=locale, method=name):
                    self.assertRegex(body, r"DISPID <strong>\d+</strong>")
                    missing = tuple(field for field in fields if field not in body)
                    self.assertFalse(missing)
                    self.assertTrue('class="code-example"' in body)

    def test_execution_context_in_every_edition(self):
        labels = json.loads((ROOT / "localization/scripting-api-html.json").read_text(encoding="utf-8"))
        for locale in self.locales:
            with self.subTest(locale=locale):
                html = (self.output / locale / "scripting-api.html").read_text(encoding="utf-8")
                reference = html.split('id="method-reference"', 1)[1].split('id="alphabetical-index"', 1)[0]
                parts = re.split(r'<a id="api-([a-z0-9]+)" class="anchor"></a>', reference)
                articles = dict(zip(parts[1::2], parts[2::2], strict=True))
                words = labels[locale]["availability"]
                title = f"<strong>{words['title']}</strong>"
                for article in articles.values():
                    self.assertEqual(1, article.count(title))
                yes, no, blocked, child = (words[key] for key in ("yes", "no", "blocked", "child"))
                views = ", ".join(words["views"])
                visual = ", ".join(words["views"][:2])
                visual_dom = f"{visual} ({words['mshtml']})"
                sections_in_source = f"{views} ({words['section_ids_only']})"
                contexts = {
                    **{name: (yes, yes, no, visual, yes) for name in (
                        "getbinaryinfo", "generateuniquebinaryid", "addbinaryfromfile",
                        "replacebinaryfromfile", "removebinary", "listbinaries", "getcoverimage",
                    )},
                    "saveallbinaries": (yes, yes, no, visual, blocked),
                    "savebinary": (yes, yes, yes, views, blocked),
                    "showmessage": (yes, yes, no, views, blocked),
                    "showform": (yes, yes, yes, views, blocked),
                    "validatesourcetext": (yes, yes, no, views, yes),
                    "validatexml": (yes, yes, yes, views, yes),
                    "opendocument": (no, yes, yes, views, blocked),
                    "exitapplication": (yes, yes, yes, views, blocked),
                    "rundocumentscriptex": (child, yes, no, visual, blocked),
                    "setscriptresult": (child, no, no, views, yes),
                    "setprogress": (yes, yes, yes, views, words["progress"]),
                    "gotosourceposition": (yes, yes, no, words["views"][2], yes),
                    "mergesections": (yes, yes, no, sections_in_source, yes),
                    "beginundounit": (yes, yes, no, visual_dom, yes),
                    "endundounit": (yes, yes, no, visual_dom, yes),
                    "getcurrentviewmode": (yes, yes, yes, views, yes),
                }
                for key, cells in contexts.items():
                    with self.subTest(method=key):
                        table = articles[key].split(title, 1)[1].split("</table>", 1)[0]
                        self.assertEqual(cells, tuple(re.findall(r"<td>(.*?)</td>", table)))
                for key in ("beginundounit", "endundounit"):
                    prose = re.findall(r"<p>(.*?)</p>", articles[key])
                    self.assertTrue(any("Scintilla" in paragraph and "DOM" in paragraph for paragraph in prose), key)
                mode_prose = re.findall(r"<p>(.*?)</p>", articles["getcurrentviewmode"])
                self.assertTrue(any("IsDocumentOpen()" in paragraph for paragraph in mode_prose))
                self.assertTrue(any("<code>&quot;&quot;</code>" in paragraph for paragraph in mode_prose))

    def test_short_editions_link_to_both_detailed_editions(self):
        for locale in set(self.locales) - {"ru-RU", "en-US"}:
            html = (self.output / locale / "scripting-api.html").read_text(encoding="utf-8")
            for full_locale in ("ru-RU", "en-US"):
                with self.subTest(locale=locale, linked=full_locale):
                    self.assertEqual(self.anchors, set(re.findall(
                        rf'href="../{full_locale}/scripting-api.html#(api-[a-z0-9]+)"', html)))

    def test_fbe_286_compatibility_navigation(self):
        detailed = {"ru-RU", "en-US"}
        pairs = (
            ("savedocument", "savecurrentdocument"),
            ("savedocumentas", "savecurrentdocumentas"),
            ("getxml", "getsourcetext"),
            ("setxml", "applysourcetext"),
            ("setxmldocument", "getxmldocument"),
            ("validatedocument", "validatecurrentdocument"),
            ("validatexml", "validatexmldocument"),
        )
        for locale in self.locales:
            with self.subTest(locale=locale):
                html = (self.output / locale / "scripting-api.html").read_text(encoding="utf-8")
                aside = html.split("<aside>", 1)[1].split("</aside>", 1)[0]
                self.assertIn(f'href="#{COMPATIBILITY_ANCHOR}"', aside)
                section = html.split(f'id="{COMPATIBILITY_ANCHOR}" class="anchor"></a>', 1)[1]
                section = re.split(r"\n<h2", section.lstrip(), maxsplit=1)[0]
                table = section.split("<tbody>", 1)[1].split("</tbody>", 1)[0]
                rows = re.findall(r'<tr><td><a href="#api-(\w+)">.*?</td><td>([^<]+)</td><td>(.+?)</td></tr>', table)
                self.assertEqual(COMPATIBILITY_METHODS, tuple(name for name, _, _ in rows))
                self.assertEqual([2, 2, 4, 5, 6], sorted(
                    sum(category == other for _, other, _ in rows) for category in {row[1] for row in rows}
                ))
                for left, right in pairs:
                    for method, target in ((left, right), (right, left)):
                        article = html.split(f'id="api-{method}" class="anchor"></a>', 1)[1]
                        article = re.split(r'\n(?:<a id="api-|<h2)', article, maxsplit=1)[0]
                        self.assertIn(f'href="#api-{target}"', article)
                if locale in detailed:
                    self.assertIn('class="code-example"', section)
                    self.assertIn("GetLastSourceDiagnostic", section)
                else:
                    for target in detailed:
                        self.assertIn(f'href="../{target}/scripting-api.html#{COMPATIBILITY_ANCHOR}"', section)

    def test_english_drift_fails(self):
        editions = EDITION.split((ROOT / "docs/scripting-api.md").read_text(encoding="utf-8-sig"))
        russian, english = editions[0], editions[editions.index("en-US") + 1]
        api = methods(russian)
        mutations = [
            ("### `HasScriptingMethod(name)`", "### `HasScriptingMethod()`", "signature or version"),
            ("**Return value:**", "**Unavailable:**", "Incomplete English entry"),
            ("ext.HasScriptingMethod('GetSelectionText')", "ext.HasScriptingMethod('GetDocumentFileName')",
             "Executable examples differ"),
        ]
        for original, changed, message in mutations:
            with self.subTest(message=message):
                self.assertIn(original, english)
                with self.assertRaisesRegex(ValueError, message):
                    english_edition(english.replace(original, changed, 1), russian, api)

    def test_expanded_methods_have_translated_compact_descriptions(self):
        editions = EDITION.split((ROOT / "docs/scripting-api.md").read_text(encoding="utf-8-sig"))
        localized = dict(zip(editions[1::2], editions[2::2], strict=True))
        english_source, _ = english_edition(localized["en-US"], editions[0], methods(editions[0]))
        english = methods(english_source, "Purpose:", ENGLISH_FIELDS)
        self.assertEqual(len(self.new_methods), 64)
        for locale in set(self.locales) - {"ru-RU", "en-US"}:
            compact = dict(re.findall(r"(?m)^- \[\x60\w+\x60\]\(#api-(\w+)\) — (.+)$", localized[locale]))
            with self.subTest(locale=locale):
                self.assertTrue(self.new_methods <= compact.keys())
                for key in self.new_methods:
                    self.assertNotEqual(compact[key].casefold(), english[key][2].casefold(), key)

    def test_broken_navigation_fails(self):
        with self.assertRaisesRegex(ValueError, "missing anchor"):
            validate_navigation({"a.html": '<a href="#missing">Link</a>'})
        with self.assertRaisesRegex(ValueError, "duplicate anchors"):
            validate_navigation({"a.html": '<h2 id="x"></h2><h3 id="x"></h3>'})
        with self.assertRaisesRegex(ValueError, "missing target"):
            validate_navigation({"a.html": '<script src="bad.js"></script>'})


if __name__ == "__main__":
    unittest.main()
