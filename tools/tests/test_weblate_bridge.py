"""Адресные проверки моста на отдельном Git-каталоге."""
from pathlib import Path
from types import SimpleNamespace
import re
import shutil
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/localization"))
from weblate_bridge import (Catalogs, HOSTED_API, NSIS_DIRECTORY, NSIS_FALLBACK, PROJECTION, RC2_FILES,
                            apply_hosted_context, hosted_context_plan,
                            commit_files, context_explanation, encode, git, installer_files, main,
                            merge_explanation, parse, replace_values)
from classify_localization_ci import classify
from weblate_quality import format_signature, mnemonic_error, mnemonic_chars, validate_translation


APP = "localization/app-ui/catalog.json"
DIALOGS = "localization/app-ui/fbe-small-dialogs.json"
KEY = "fbe.document.new_history"
PLUGINS = "plugins"
EDITOR = "editor"
INSTALLER = "installer"


class WeblateBridgeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.fixture = tempfile.TemporaryDirectory(prefix="fbe-weblate-test-")
        cls.addClassCleanup(cls.fixture.cleanup)
        cls.root = Path(cls.fixture.name).resolve()
        shutil.copytree(ROOT / "localization", cls.root / "localization")
        taxonomy = cls.root / "runtime/FictionBookGenres.xsd"
        taxonomy.parent.mkdir(exist_ok=True)
        shutil.copyfile(ROOT / "runtime/FictionBookGenres.xsd", taxonomy)
        shutil.copytree(ROOT / NSIS_DIRECTORY, cls.root / NSIS_DIRECTORY)
        for name, _ in RC2_FILES.values():
            path = cls.root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(ROOT / name, path)
        fallback = cls.root / NSIS_FALLBACK
        fallback.parent.mkdir()
        shutil.copyfile(ROOT / NSIS_FALLBACK, fallback)
        overrides = cls.root / "localization/installer-ui/european-overrides.json"
        data = parse(overrides.read_bytes(), overrides)
        # Одно контролируемое отсутствие перевода, даже если production полностью заполнен.
        data["locales"]["bg-BG"].pop("DeploymentModeTitle", None)
        overrides.write_bytes(encode(data))
        fixture_model = Catalogs(lambda path: (cls.root / path).read_bytes())
        for path, content in fixture_model.files().items():
            (cls.root / PROJECTION / path).write_bytes(content)
        for path, content in installer_files(fixture_model, cls.root).items():
            (cls.root / path).write_bytes(content)
        git(cls.root, "init", "-q")
        git(cls.root, "config", "user.name", "FBE fixture")
        git(cls.root, "config", "user.email", "fixture@example.invalid")
        git(cls.root, "config", "core.autocrlf", "false")
        git(cls.root, "add", ".")
        git(cls.root, "-c", "commit.gpgsign=false", "commit", "-qm", "Export baseline")
        cls.base = git(cls.root, "rev-parse", "HEAD").decode().strip()
        cls.projection = cls.root / PROJECTION

    def tearDown(self):
        git(self.root, "reset", "--hard", self.base)

    def cli(self, *args, status="PASS"):
        from contextlib import redirect_stdout
        from io import StringIO

        output = StringIO()
        with patch.object(sys, "argv", ["bridge", "--root", str(self.root), *args]), redirect_stdout(output):
            code = main()
        report = parse(output.getvalue().encode(), "report")
        self.assertEqual(code, int(status != "PASS"), report)
        self.assertEqual(report["status"], status, report)
        return report

    def model(self):
        return Catalogs(lambda path: (self.root / path).read_bytes())

    def incoming(self, *changes):
        temp = tempfile.TemporaryDirectory(prefix="fbe-weblate-incoming-")
        self.addCleanup(temp.cleanup)
        directory = Path(temp.name).resolve()
        for component, locale, key, value in changes:
            path = directory / component / f"{locale}.json"
            path.parent.mkdir(exist_ok=True)
            data = path.read_bytes() if path.exists() else (self.projection / component / path.name).read_bytes()
            row = parse(data, path)
            row[key] = value
            path.write_bytes(encode(row))
        return directory

    def import_report(self, directory, *flags, status="PASS"):
        return self.cli("import", "--base-ref", self.base, "--input-directory", str(directory), *flags, status=status)

    def edit_production(self, key, locale, value):
        model = self.model()
        detail = model.origins[key]
        path = self.root / detail["catalog"]
        location = tuple(detail["valuePath"].split("/")[1:-1]) + (locale,)
        path.write_bytes(replace_values(path.read_bytes(), {location: value}))

    def test_inventory_and_round_trip(self):
        report = self.cli("inventory")["inventory"]
        self.assertEqual(len(report["sources"]), 8)
        self.assertEqual(len(report["deferred"]), 2)
        self.assertEqual(report["escapedAmpersands"], [])
        self.assertEqual(report["presetPlaceholders"], [])
        original = self.model()
        self.assertEqual(len(original.languages), 12)
        for locale in original.languages:
            self.assertEqual(original.entries[KEY][locale],
                             parse((self.projection / EDITOR / f"{locale}.json").read_bytes(), locale)[KEY])
        for locale in original.override_locales:
            actual = parse((self.projection / INSTALLER / f"{locale}.json").read_bytes(), locale)
            source = parse(original.raw[original.overrides], original.overrides)["locales"][locale]
            self.assertEqual(actual, {"nsis." + key: value for key, value in source.items()})
        self.cli("export", "--check")
        self.assertEqual(self.import_report(self.projection, "--apply")["changes"], [])
        self.cli("export")
        self.cli("installer", "--check")
        self.assertEqual(git(self.root, "status", "--porcelain"), b"")

    def test_genre_import_updates_both_rendered_catalogs(self):
        key = "genre.name.sf_fantasy"
        label = "Фентезі & міфи"
        incoming = self.incoming(("genres", "uk-UA", key, label),
                                 ("genres", "de-DE", key, "Fantasie & Mythen"))
        preview = self.import_report(incoming, "--component", "genres", "--check")
        self.assertEqual({(item["key"], item["locale"]) for item in preview["changes"]},
                         {(key, "uk-UA"), (key, "de-DE")})
        layout = (self.root / "localization/genres/catalog-layout.json").read_bytes()
        original_editor = (self.projection / "editor/uk-UA.json").read_bytes()
        self.assertEqual(self.import_report(incoming, "--component", "genres", "--apply")["changes"], preview["changes"])
        self.assertEqual((self.root / "localization/genres/catalog-layout.json").read_bytes(), layout)
        self.assertEqual((self.projection / "editor/uk-UA.json").read_bytes(), original_editor)
        self.assertEqual(self.import_report(incoming, "--component", "genres", "--check")["changes"], [])
        self.cli("export", "--check")
        with tempfile.TemporaryDirectory(prefix="fbe-genre-output-") as temporary:
            self.cli("genres", "--output-directory", temporary)
            alternate = str(Path(temporary) / "unused" / "..")
            self.cli("genres", "--output-directory", alternate, "--check")
            for name in ("genres.standard.txt", "genres.librusec.txt"):
                self.assertIn(f" sf_fantasy {label}\n", (Path(temporary) / "uk-UA" / name).read_text(encoding="utf-8"))
                self.assertIn(" sf_fantasy Fantasie & Mythen\n", (Path(temporary) / "de-DE" / name).read_text(encoding="utf-8"))

    def test_single_edit_preserves_catalog_bytes(self):
        original = (self.root / DIALOGS).read_bytes()
        previous = self.model().entries[KEY]["uk-UA"]
        value = "Створення «книги» — ґ & \u00a0\r\nč\t\\"
        expected = replace_values(original, {("strings", KEY, "translations", "uk-UA"): value})
        directory = self.incoming((EDITOR, "uk-UA", KEY, value))
        self.assertEqual(self.import_report(directory)["changes"][0]["base"], previous)
        self.assertEqual((self.root / DIALOGS).read_bytes(), original)
        self.import_report(directory, "--apply")
        self.assertEqual((self.root / DIALOGS).read_bytes(), expected)
        self.assertEqual(self.model().entries[KEY]["uk-UA"], value)
        self.cli("export", "--check")

    def test_multiple_edits_components_locales_and_sparse_nsis(self):
        plugin = "export_html.runtime.error_open_file"
        installer = "nsis.DeploymentModeTitle"
        changes = [(EDITOR, "ru-RU", KEY, "Создание книги"),
                   (EDITOR, "uk-UA", KEY, "Створення книги"),
                   (PLUGINS, "fr-FR", plugin, "Échec de l’ouverture de %s : %s"),
                   (INSTALLER, "ru-RU", installer, "Режим развёртывания"),
                   (INSTALLER, "bg-BG", installer, "Начин на разполагане")]
        directory = self.incoming(*changes)
        self.assertEqual(len(self.import_report(directory, "--component", INSTALLER, "--locale", "bg-BG")["changes"]), 1)
        self.assertEqual(len(self.import_report(directory, "--apply")["changes"]), len(changes))
        for _, locale, key, value in changes:
            self.assertEqual(self.model().entries[key][locale], value)
        self.assertIn("Начин на разполагане", (self.root / NSIS_FALLBACK).read_text(encoding="utf-8"))
        original = parse(git(self.root, "show", f"{self.base}:localization/installer-ui/european-overrides.json"), "overrides")
        self.assertEqual(self.model().entries[installer].get("de-DE", self.model().entries[installer]["en-US"]),
                         original["locales"]["de-DE"].get("DeploymentModeTitle", self.model().entries[installer]["en-US"]))
        self.assertIn("Режим развёртывания", (self.root / NSIS_DIRECTORY / "Russian.nsh").read_text(encoding="utf-8-sig"))
        self.cli("installer", "--check")

    def test_source_key_lifecycle(self):
        path = self.root / DIALOGS
        data = parse(path.read_bytes(), path)
        data["strings"]["fbe.weblate.new_fixture"] = data["strings"].pop(KEY)
        path.write_bytes(encode(data))
        self.cli("export", "--check", status="FAIL")
        self.cli("export", "--component", EDITOR)
        editor = parse((self.projection / EDITOR / "en-US.json").read_bytes(), EDITOR)
        self.assertIn("fbe.weblate.new_fixture", editor)
        self.assertNotIn(KEY, editor)
        directory = self.incoming()
        (directory / EDITOR).mkdir()
        old = git(self.root, "show", f"{self.base}:{PROJECTION}/editor/uk-UA.json")
        data = parse(old, EDITOR)
        data[KEY] = "Застаріла пропозиція"
        (directory / EDITOR / "uk-UA.json").write_bytes(encode(data))
        self.import_report(directory, status="CONFLICT")

    def test_three_way_merge(self):
        directory = self.incoming((EDITOR, "uk-UA", KEY, "Текст від Weblate"))
        self.edit_production(KEY, "ru-RU", "Уточнение в production")
        self.import_report(directory, "--apply")
        self.cli("export", "--check")
        self.assertEqual(self.model().entries[KEY]["ru-RU"], "Уточнение в production")
        self.assertEqual(self.import_report(directory)["changes"], [])
        self.edit_production(KEY, "uk-UA", "Інший текст у production")
        conflict = self.import_report(directory, status="CONFLICT")["conflicts"][0]
        self.assertEqual(conflict["incoming"], "Текст від Weblate")
        self.assertEqual(conflict["current"], "Інший текст у production")
        self.edit_production(KEY, "en-US", "New English source")
        self.assertIn("Английская", self.import_report(directory, status="CONFLICT")["conflicts"][0]["reason"])

    def test_bad_inputs_never_partially_apply(self):
        cases = [
            (EDITOR, "uk-UA", "fbe.unknown.key", "Нова строка"),
            (EDITOR, "uk-UA", "fbe.theme.delete.staged", "Видалити %d?"),
            (EDITOR, "de-DE", "fbe.menu.idr_mainframe.popup.profile", "Profil"),
            (INSTALLER, "de-DE", "nsis.FinishPageText", "Weiter$\t"),
            (INSTALLER, "de-DE", "nsis.FinishPageText", 'Unescaped " quote'),
            (EDITOR, "uk-UA", "fbe.document.new_history", "Текст\u0000"),
            (EDITOR, "uk-UA", "fbe.document.new_history", "<script>markup</script>"),
            (EDITOR, "uk-UA", "fbe.document.new_history", ""),
        ]
        for component, locale, key, value in cases:
            with self.subTest(key=key, value=value):
                directory = self.incoming((EDITOR, "ru-RU", KEY, "Редактура"), (component, locale, key, value))
                self.import_report(directory, "--apply", status="FAIL")
                self.assertEqual(git(self.root, "status", "--porcelain"), b"")
        for basename, content in {"zh-CN.json": b"{}", "uk-UA.json": b"{",
                                  "ru-RU.json": b'{"a":"b","a":"c"}',
                                  "de-DE.json": b'{"a":"\\ud800"}',
                                  "en-US.json": b'{}'}.items():
            with self.subTest(file=basename):
                directory = self.incoming()
                (directory / EDITOR).mkdir()
                (directory / EDITOR / basename).write_bytes(content)
                self.import_report(directory, "--apply", status="FAIL")
        directory = self.incoming()
        (directory / "key-map.json").write_bytes(b"{}")
        self.import_report(directory, "--apply", status="FAIL")

    def test_ownership_collision(self):
        path = self.root / APP
        data = parse(path.read_bytes(), path)
        data["seedStrings"][KEY] = data["seedStrings"]["fbe.settings.rollback_failed"]
        path.write_bytes(encode(data))
        self.cli("export", "--check", status="FAIL")

    def test_incoming_revision_rejects_non_translation_paths(self):
        (self.root / "outside.txt").write_text("outside", encoding="utf-8")
        git(self.root, "add", "outside.txt")
        git(self.root, "-c", "commit.gpgsign=false", "commit", "-qm", "Invalid incoming file")
        head = git(self.root, "rev-parse", "HEAD").decode().strip()
        self.cli("import", "--base-ref", self.base, "--incoming-ref", head, status="FAIL")

    def test_incoming_revision_accepts_translation_only(self):
        path = self.projection / EDITOR / "uk-UA.json"
        data = parse(path.read_bytes(), path)
        data[KEY] = "Запис історії"
        path.write_bytes(encode(data))
        git(self.root, "add", path.relative_to(self.root).as_posix())
        git(self.root, "-c", "commit.gpgsign=false", "commit", "-qm", "Valid translation proposal")
        incoming = git(self.root, "rev-parse", "HEAD").decode().strip()
        git(self.root, "reset", "--hard", self.base)
        report = self.cli("import", "--base-ref", self.base, "--incoming-ref", incoming)
        self.assertEqual(report["changes"][0]["incoming"], data[KEY])
        self.assertEqual(git(self.root, "status", "--porcelain"), b"")

    def test_proposal_to_synchronized_commit(self):
        before = self.model()
        changes = [
            (EDITOR, "ru-RU", "fbe.toolbar.strikethrough", "Зачёркнутый текст"),
            (EDITOR, "uk-UA", KEY, "1.0 — створено книгу «ґ» & вкладення"),
            (EDITOR, "ru-RU", "fbe.menu.idr_mainframe.popup.file", "&Файли"),
            (PLUGINS, "uk-UA", "export_html.runtime.error_open_file", "Не вдалося відкрити «%s»: %s"),
            (INSTALLER, "bg-BG", "nsis.DeploymentModeTitle", "Режим на инсталиране"),
            (INSTALLER, "de-DE", "nsis.FinishPageTitle", "Der Installationsvorgang ist abgeschlossen."),
        ]
        changes = [(component, locale, key, value if value != before.entries[key].get(locale) else value + "!")
                   for component, locale, key, value in changes]
        directory = self.incoming(*changes)
        shutil.copytree(directory, self.projection, dirs_exist_ok=True)
        git(self.root, "add", PROJECTION)
        git(self.root, "-c", "commit.gpgsign=false", "commit", "-qm", "Weblate proposal")
        incoming = git(self.root, "rev-parse", "HEAD").decode().strip()
        self.assertEqual(classify(self.root, self.base, incoming), "weblate-proposal")
        git(self.root, "reset", "--hard", self.base)
        arguments = ("import", "--base-ref", self.base, "--incoming-ref", incoming)
        self.assertEqual(len(self.cli(*arguments, "--check")["changes"]), len(changes))
        self.assertEqual(git(self.root, "status", "--porcelain"), b"")
        self.cli(*arguments, "--apply")
        self.cli("export", "--check")
        self.cli("installer", "--check")
        after = self.model()
        expected = {key: values.copy() for key, values in before.entries.items()}
        for _, locale, key, value in changes:
            expected[key][locale] = value
        self.assertEqual(after.entries, expected)
        self.assertEqual(after.origins, before.origins)
        html_rc = self.root / RC2_FILES["export-html"][0]
        self.assertIn(after.entries["export_html.runtime.error_open_file"]["uk-UA"], html_rc.read_text(encoding="utf-16"))
        git(self.root, "add", ".")
        git(self.root, "-c", "commit.gpgsign=false", "commit", "-qm", "Imported translations")
        synchronized = git(self.root, "rev-parse", "HEAD").decode().strip()
        self.assertEqual(classify(self.root, self.base, synchronized), "installer-translation-only")
        self.assertEqual(self.cli(*arguments, "--apply")["changes"], [])
        self.assertEqual(git(self.root, "status", "--porcelain"), b"")

    def test_installer_proposal_can_fill_all_european_languages(self):
        before = self.model()
        changes = []
        for key, origin in before.origins.items():
            if origin["weblateComponent"] != INSTALLER:
                continue
            english = before.entries[key]["en-US"]
            one_line = re.sub(r"\\\n[ \t]*", " ", english)
            for locale in sorted(before.override_locales):
                if locale not in before.entries[key]:
                    changes.append((INSTALLER, locale, key, one_line))
        directory = self.incoming(*changes)
        self.assertEqual(len(self.import_report(directory, "--apply")["changes"]), len(changes))
        after = self.model()
        self.assertTrue(all(set(values) == after.languages.keys() for key, values in after.entries.items()
                            if after.origins[key]["weblateComponent"] == INSTALLER))
        self.cli("installer", "--check")

    def test_quality_mnemonics_brands_and_formats(self):
        key = "fbe.menu.idr_mainframe.popup.file"
        catalog = self.model()
        detail = catalog.origins[key]
        source = catalog.entries[key]["en-US"]
        self.assertEqual(mnemonic_chars("A&&B &C"), ["c"])
        self.assertFalse(mnemonic_error(detail["checks"], "Ф&айл", "&Файл"))
        self.assertFalse(mnemonic_error(detail["checks"], "&Файл", "&Файл"))
        for escaped in ("&amp;Файл", "&#38;Файл", "&#x26;Файл", "Файл&"):
            self.assertTrue(mnemonic_error(detail["checks"], escaped, "&Файл"))
            self.assertTrue(validate_translation(detail, source, escaped, "&Файл")[0])
        plain = catalog.origins[KEY]
        self.assertFalse(validate_translation(plain, "A && B", "A && B")[0])
        self.assertTrue(validate_translation(plain, "A && B", "A & B")[0])
        self.assertTrue(validate_translation(plain, "A & B", "A &amp; B")[0])
        self.assertTrue(validate_translation(plain, "A & B", "A B")[0])
        self.assertFalse(validate_translation(plain, "XML &nbsp;", "XML &nbsp;")[0])
        self.assertTrue(validate_translation(plain, "XML &nbsp;", "XML")[0])
        preset_key = "fbe.search_preset.design_ellipsis_three_dots.name"
        self.assertEqual(catalog.origins[preset_key]["presetContext"]["category"], "Typography")
        self.assertTrue(validate_translation(catalog.origins[preset_key], catalog.entries[preset_key]["en-US"],
                                             "Шаблон пошуку: Three dots to ellipsis")[0])
        self.assertTrue(mnemonic_error(detail["checks"], "Ф&&айл", "&Файл"))
        self.assertTrue(mnemonic_error(detail["checks"], "&Ф&айл", "&Файл"))
        group = detail["checks"]["mnemonicGroup"]
        neighbor = next(other for other, origin in catalog.origins.items()
                        if other != key and origin["checks"].get("mnemonicGroup") == group
                        and mnemonic_chars(catalog.entries[other]["ru-RU"])
                        and mnemonic_chars(catalog.entries[other]["ru-RU"]) != mnemonic_chars(catalog.entries[key]["ru-RU"]))
        letter = mnemonic_chars(catalog.entries[neighbor]["ru-RU"])[0]
        self.import_report(self.incoming((EDITOR, "ru-RU", key, "&" + letter + "ункт")), "--apply", status="FAIL")

        self.assertEqual(format_signature("%1!s! %2!d!"), format_signature("%2!d! %1!s!"))
        self.assertNotEqual(format_signature("%Iu / %s / %%"), format_signature("%s / %Iu / %%"))
        self.assertNotEqual(format_signature("%.*s"), format_signature("%s"))
        brand_key = next(k for k, texts in catalog.entries.items()
                         if catalog.origins[k]["weblateComponent"] == EDITOR
                         and "FictionBook Editor Next" in texts.get("ru-RU", ""))
        old = catalog.entries[brand_key]["ru-RU"]
        directory = self.incoming((EDITOR, "ru-RU", brand_key,
                                   old.replace("FictionBook Editor Next", "Другое приложение")))
        report = self.import_report(directory, "--apply", status="FAIL")
        self.assertTrue(any("защищённое название" in issue for issue in report["errors"]))
        self.assertEqual(git(self.root, "status", "--porcelain"), b"")

    def test_context_preserves_existing_explanation(self):
        catalog = self.model()
        key = "fbe.search_preset.design_ellipsis_three_dots.name"
        generated = context_explanation(key, catalog.origins[key], catalog.entries[key]["en-US"])
        self.assertIn("Typography", generated)
        self.assertIn("PRESET(design_ellipsis_three_dots,", generated)
        original = "Existing reviewer note."
        current = merge_explanation(original, generated)
        self.assertTrue(current.startswith(original))
        self.assertEqual(merge_explanation(current, generated), current)
        changed = merge_explanation(current + "\n\nAnother note.", generated + "\nUpdated.")
        self.assertTrue(changed.endswith("Another note."))
        self.assertIn("Updated.", changed)
        with self.assertRaises(ValueError):
            merge_explanation(current + current, generated)

        model = SimpleNamespace(components={EDITOR}, languages={"en-US": "en", "uk-UA": "uk"},
                                source="en-US", entries={key: catalog.entries[key]},
                                origins={key: catalog.origins[key]})
        url = HOSTED_API + "translations/test/editor/en/"
        unit = {"id": 123, "context": key, "translation": url,
                "source": [model.entries[key]["en-US"]], "target": [model.entries[key]["en-US"]],
                "state": 100, "explanation": original}
        snapshot = {"project": "test", "components": {EDITOR: {"units": {"en-US": [unit], "uk-UA": []}}}}
        plan = hosted_context_plan(model, snapshot)
        self.assertEqual(len(plan), 1)
        with patch("weblate_bridge.hosted_request", return_value=unit) as request:
            apply_hosted_context(plan)
            self.assertEqual(request.call_args_list[1].args,
                             ("units/123/", {"explanation": current}))
        unit["explanation"] = current
        self.assertEqual(hosted_context_plan(model, snapshot), [])
        unit["source"] = ["Changed English source"]
        with self.assertRaises(ValueError):
            hosted_context_plan(model, snapshot)

    def test_literal_ampersand_git_round_trip(self):
        self.edit_production(KEY, "en-US", "A && B & C")
        self.edit_production(KEY, "uk-UA", "А && Б & В")
        self.cli("export")
        git(self.root, "add", ".")
        git(self.root, "-c", "commit.gpgsign=false", "commit", "-qm", "Literal ampersand fixture")
        base = git(self.root, "rev-parse", "HEAD").decode().strip()
        self.assertIn(b"A && B & C", (self.projection / EDITOR / "en-US.json").read_bytes())
        invalid = self.incoming((EDITOR, "uk-UA", KEY, "Б & А & В"))
        self.cli("import", "--base-ref", base, "--input-directory", str(invalid), "--check", status="FAIL")
        value = "Б && А & В"
        directory = self.incoming((EDITOR, "uk-UA", KEY, value))
        self.cli("import", "--base-ref", base, "--input-directory", str(directory), "--apply")
        self.assertEqual(self.model().entries[KEY]["uk-UA"], value)
        self.assertIn(value.encode(), (self.projection / EDITOR / "uk-UA.json").read_bytes())
        self.assertEqual(self.cli("import", "--base-ref", base, "--input-directory", str(directory),
                                  "--apply")["changes"], [])

    def test_import_preserves_new_keys_and_local_edits(self):
        directory = self.incoming((EDITOR, "uk-UA", KEY, "Нове створення"))
        path = self.root / DIALOGS
        data = parse(path.read_bytes(), path)
        data["strings"]["fbe.weblate.new_fixture"] = data["strings"][KEY]
        path.write_bytes(encode(data))
        self.import_report(directory, "--apply")
        self.assertIn("fbe.weblate.new_fixture", self.model().entries)
        protected = self.projection / EDITOR / "fr-FR.json"
        version = protected.read_bytes()
        protected.unlink()
        self.import_report(directory, "--apply", status="FAIL")
        self.assertFalse(protected.exists())
        protected.write_bytes(version + b"\n")
        self.import_report(directory, "--apply", status="FAIL")
        self.assertEqual(protected.read_bytes(), version + b"\n")

    def test_write_failure_rolls_back(self):
        first, second = self.root / APP, self.root / DIALOGS
        before = {path: path.read_bytes() for path in (first, second)}
        from os import replace

        def fail_second(src, dest):
            if dest == second:
                raise OSError("Имитированная ошибка записи")
            replace(src, dest)

        with patch("weblate_bridge.os.replace", side_effect=fail_second), self.assertRaises(OSError):
            commit_files(self.root, {path: b"Updated" for path in before}, before)
        self.assertEqual({path: path.read_bytes() for path in before}, before)
        self.assertEqual(git(self.root, "status", "--porcelain"), b"")

    def test_incomplete_rollback_preserves_backup(self):
        from os import replace

        with tempfile.TemporaryDirectory(prefix="fbe-rollback-") as directory:
            root = Path(directory).resolve()
            first, second = root / "first", root / "second"
            first.write_bytes(b"First original")
            second.write_bytes(b"Second original")
            originals = {first: first.read_bytes(), second: second.read_bytes()}

            def concurrent_change(source, target):
                if target == second:
                    first.write_bytes(b"Concurrent user change")
                    raise OSError("Имитированная ошибка записи")
                replace(source, target)

            with patch("weblate_bridge.os.replace", side_effect=concurrent_change):
                with self.assertRaisesRegex(ValueError, "сохранены резервные копии"):
                    commit_files(root, {first: b"Updated", second: b"Updated"}, originals)
            self.assertEqual(first.read_bytes(), b"Concurrent user change")
            self.assertEqual(second.read_bytes(), b"Second original")
            backups = set(root.iterdir()) - {first, second}
            self.assertEqual([path.read_bytes() for path in backups], [b"First original"])


if __name__ == "__main__":
    unittest.main(verbosity=2)
