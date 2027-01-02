"""Проверки классификации по реальным Git-деревьям."""
from pathlib import Path
import shutil
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/localization"))
from classify_localization_ci import classify
from weblate_bridge import Catalogs, PROJECTION, encode, git, parse


class LocalizationCITests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temp = tempfile.TemporaryDirectory(prefix="fbe-ci-classification-")
        cls.addClassCleanup(temp.cleanup)
        cls.root = Path(temp.name).resolve()
        shutil.copytree(ROOT / "localization", cls.root / "localization")
        taxonomy = cls.root / "runtime/FictionBookGenres.xsd"
        taxonomy.parent.mkdir(exist_ok=True)
        shutil.copyfile(ROOT / "runtime/FictionBookGenres.xsd", taxonomy)
        for path in ("src/demo.cpp", "runtime/demo.js", "tools/localization/demo.py",
                     ".github/workflows/build.yml", "docs/demo.md"):
            target = cls.root / path
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(b"fixture\n")
        git(cls.root, "init", "-q")
        git(cls.root, "config", "user.name", "FBE fixture")
        git(cls.root, "config", "user.email", "fixture@example.invalid")
        git(cls.root, "config", "core.autocrlf", "false")
        cls.base = cls.commit()

    @classmethod
    def commit(cls):
        git(cls.root, "add", "-A")
        git(cls.root, "-c", "commit.gpgsign=false", "commit", "-qm", "Tree under test")
        return git(cls.root, "rev-parse", "HEAD").decode().strip()

    def tearDown(self):
        git(self.root, "reset", "--hard", self.base)

    def json_edit(self, name, update):
        path = self.root / name
        document = parse(path.read_bytes(), name)
        update(document)
        path.write_bytes(encode(document))

    def export(self):
        catalog = Catalogs(lambda path: (self.root / path).read_bytes())
        for name, value in catalog.files().items():
            (self.root / PROJECTION / name).write_bytes(value)

    def assert_category(self, expected, **options):
        head = self.commit()
        self.assertEqual(classify(self.root, self.base, head, **options), expected)

    def test_proposal_only(self):
        self.json_edit(f"{PROJECTION}/editor/ru-RU.json", lambda d: d.update({"fbe.toolbar.strikethrough": "Правка из Weblate"}))
        self.assert_category("weblate-proposal")
        head = git(self.root, "rev-parse", "HEAD").decode().strip()
        self.assertEqual(classify(self.root, self.base, head, event="push"), "unsynchronized-proposal")

    def test_synchronized_editor(self):
        self.json_edit("localization/app-ui/catalog.json", lambda d: d["seedStrings"]["fbe.toolbar.strikethrough"]["translations"].update({"ru-RU": "Зачёркнутый текст"}))
        self.export()
        self.assert_category("translation-only")

    def test_new_installer_value(self):
        self.json_edit("localization/installer-ui/european-overrides.json", lambda d: d["locales"]["bg-BG"].update({"DeploymentModeTitle": "Тип на внедряването"}))
        self.export()
        self.assert_category("installer-translation-only")

    def test_english_resource_id_and_manual_key_map(self):
        cases = [
            ("localization/app-ui/catalog.json", lambda d: d["seedStrings"]["fbe.toolbar.strikethrough"]["translations"].update({"en-US": "English text"})),
            ("localization/app-ui/catalog.json", lambda d: d["seedStrings"]["fbe.toolbar.strikethrough"].update({"resourceId": "IDS_DIFFERENT"})),
            (f"{PROJECTION}/key-map.json", lambda d: d.update({"testOnly": True})),
        ]
        for path, update in cases:
            with self.subTest(path=path):
                self.json_edit(path, update)
                self.assert_category("localization-infrastructure")
                git(self.root, "reset", "--hard", self.base)

    def test_code_docs_and_infrastructure(self):
        cases = {"src/demo.cpp": "product-code", "runtime/demo.js": "product-code",
                 "tools/localization/demo.py": "localization-infrastructure",
                 ".github/workflows/build.yml": "product-code", "docs/demo.md": "documentation-only",
                 "unknown": "product-code"}
        for path, expected in cases.items():
            with self.subTest(path=path):
                (self.root / path).write_bytes(b"changed\n")
                self.assert_category(expected)
                git(self.root, "reset", "--hard", self.base)

    def test_mixed_and_rename(self):
        translation = self.root / PROJECTION / "editor/ru-RU.json"
        self.json_edit(translation.relative_to(self.root).as_posix(), lambda d: d.update({"fbe.toolbar.strikethrough": "Новое значение"}))
        (self.root / "src/demo.cpp").write_bytes(b"changed\n")
        self.assert_category("mixed-changes")
        git(self.root, "reset", "--hard", self.base)
        translation.rename(translation.with_name("another.json"))
        self.assert_category("localization-infrastructure")

    def test_deleted_or_added_projection_file(self):
        (self.root / PROJECTION / "editor/ru-RU.json").unlink()
        (self.root / PROJECTION / "plugins/xx-XX.json").write_bytes(b"{}")
        self.assert_category("localization-infrastructure")

    def test_release_and_full_validation(self):
        self.assertEqual(classify(self.root, self.base, self.base, ref_type="tag"), "release-full-validation")
        self.assertEqual(classify(self.root, self.base, self.base, full_validation=True), "release-full-validation")


if __name__ == "__main__":
    unittest.main(verbosity=2)
