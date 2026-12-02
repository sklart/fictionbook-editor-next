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
    BATCH_EXAMPLE, COMPATIBILITY_ANCHOR, EDITION, ENGLISH_FIELDS, english_edition,
    generate, methods, validate_navigation,
)


COMPATIBILITY_METHODS = (
    "getxmldocument", "getxml", "setxmldocument", "setxml", "savedocument",
    "savedocumentas", "savedocumentcopy", "opendocument", "newdocument", "validatedocument",
    "validatexmldocument", "validatexml", "isdocumentmodified", "getdocumentencoding",
    "setdocumentencoding",
)


class ScriptingApiHelpTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        def read(name):
            return (ROOT / name).read_text(encoding="utf-8-sig")

        cls.locales = tuple(json.loads(read("localization/regex-help-html.json")))
        methods = expected_methods(read("src/contracts/fbe.idl"), read("src/fbe/ExternalHelper.cpp"))
        cls.anchors = {f"api-{name.lower()}" for name in methods}
        cls.new_methods = {name.lower() for name, dispid in methods.items() if 186 <= dispid <= 246}
        cls.manifest = json.loads(read("packaging/package-manifest.json"))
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
                self.assertEqual([2, 2, 5, 6], sorted(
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
        self.assertEqual(len(self.new_methods), 61)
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
