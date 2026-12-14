"""Классификация фактической разницы деревьев для CI."""
import argparse
import copy
import json
from pathlib import Path
import re

from weblate_bridge import (
    Catalogs, NSIS_DIRECTORY, NSIS_FALLBACK, NSIS_FILES, PROJECTION,
    RC2_FILES, ROOT, git, parse, revision, target_file,
)

INSTALLER_FILES = {f"{NSIS_DIRECTORY}/{name}.nsh" for name in NSIS_FILES.values()}
NSIS_LITERALS = re.compile(r'(?m)(^[ \t]*LangString[ \t]+\w+[ \t]+\$\{LANG_[A-Z]+\}[ \t]+").*?("[ \t]*$)')

RC2_PATHS = {path for path, _ in RC2_FILES.values()}
RC2_LITERALS = re.compile(r'(?m)(^[ \t]*(?:IDS|IDR)_[A-Z0-9_]+[ \t]+L")(?:""|[^"\r\n])*("[ \t]*$)')


def changes(root, base, head):
    fields = git(root, "diff", "--raw", "--no-renames", "-z", base, head, "--").decode().split("\0")
    return {path: header.split() for header, path in zip(fields[::2], fields[1::2])}


def translation_slots(registry, path, document):
    """Отделяет разрешённые значения от идентичной технической структуры."""
    fixed = copy.deepcopy(document)
    translations = {}
    if path == registry["overrides"]["path"]:
        base_languages = {"en-US", "ru-RU", "uk-UA"}
        for locale, rows in fixed["locales"].items():
            if locale in registry["languages"] and locale not in base_languages:
                for key in list(rows):
                    translations[key, locale] = rows.pop(key)
        return fixed, translations
    spec = next(spec for spec in registry["sources"] if spec["path"] == path)
    for key, row in fixed[spec["entries"]].items():
        if (key in registry["excludedKeys"]
                or registry["owners"].get(key, {}).get("legacyRc2") == path):
            continue
        for locale in list(row["translations"]):
            if locale in registry["languages"] and locale != registry["sourceLanguage"]:
                translations[key, locale] = row["translations"].pop(locale)
    return fixed, translations


def translations_only(before, after, paths, read):
    if before.registry != after.registry or before.origins != after.origins:
        return None
    installer = False
    changed_values = set()
    for path in paths:
        if path.startswith(PROJECTION + "/"):
            if not target_file(path.removeprefix(PROJECTION + "/"), before):
                return None
        elif path in INSTALLER_FILES:
            old, new = (read(side, path).decode("utf-8-sig").replace("\r\n", "\n") for side in (0, 1))
            if NSIS_LITERALS.sub(r"\1\2", old) != NSIS_LITERALS.sub(r"\1\2", new):
                return None
        elif path in RC2_PATHS:
            old, new = (read(side, path).decode("utf-16").replace("\r\n", "\n") for side in (0, 1))
            if RC2_LITERALS.sub(r"\1\2", old) != RC2_LITERALS.sub(r"\1\2", new):
                return None
        elif path != NSIS_FALLBACK:
            allowed = {spec["path"] for spec in before.registry["sources"]} | {before.overrides}
            if path not in allowed:
                return None
            old_fixed, old_text = translation_slots(before.registry, path, parse(before.raw[path], path))
            new_fixed, new_text = translation_slots(after.registry, path, parse(after.raw[path], path))
            if (old_fixed != new_fixed or old_text.keys() - new_text.keys()
                    or any(not isinstance(value, str) or not value.strip() for value in new_text.values())):
                return None
            differences = [(key, locale, value) for (key, locale), value in new_text.items()
                           if value != old_text.get((key, locale))]
            if not differences:
                return None
            installer |= path == before.overrides or any(key.startswith("nsis.") for key, _, _ in differences)
            changed_values.update(differences)
    if not changed_values or (not installer and paths & (INSTALLER_FILES | {NSIS_FALLBACK})):
        return None
    # Проверяем точное соответствие проекции, включая служебные файлы и исходный язык.
    for name, value in after.files().items():
        path = f"{PROJECTION}/{name}"
        if value != read(1 if path in paths else 0, path):
            return None
    return "installer-translation-only" if installer else "translation-only"


def classify(root, base, head, *, event="pull_request", ref_type="branch", full_validation=False):
    if ref_type == "tag" or full_validation:
        return "release-full-validation"
    pairs = changes(root, base, head)
    paths = pairs.keys()
    if not paths:
        return "ordinary"
    if all(path.startswith("docs/") and path.endswith(".md") for path in paths):
        return "documentation-only"
    local = {path for path in paths if (
        path.startswith(("localization/", "tools/localization/", "packaging/nsis/Installer/Localization/"))
        or path in RC2_PATHS or path == NSIS_FALLBACK or path == ".github/workflows/localization.yml"
        or path.startswith("tools/tests/") and any(part in path for part in ("weblate", "localization", "nsis-"))
        or path in {"tools/tests/test-runtime-lang-export.ps1", "tools/tests/test-fbe-main-menu-mnemonics.ps1",
                    "tools/tests/test-fbe-main-menu-catalog.ps1"}
    )}
    if local != paths:
        return "mixed-changes" if local else "product-code"
    if any(fields[0:2] != [":100644", "100644"] or fields[-1] != "M" for fields in pairs.values()):
        return "localization-infrastructure"

    def read(side, path):
        return git(root, "show", f"{(base, head)[side]}:{path}")

    try:
        before = Catalogs(lambda path: read(0, path))
        if all(path.startswith(PROJECTION + "/") and target_file(path.removeprefix(PROJECTION + "/"), before)
               for path in paths):
            return "weblate-proposal" if event == "pull_request" else "unsynchronized-proposal"
        after = Catalogs(lambda path: read(1, path))
        return translations_only(before, after, paths, read) or "localization-infrastructure"
    except (ValueError, KeyError, TypeError, OSError):
        return "localization-infrastructure"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=ROOT)
    parser.add_argument("--base", required=True)
    parser.add_argument("--head", required=True)
    parser.add_argument("--event", default="pull_request")
    parser.add_argument("--ref-type", default="branch")
    parser.add_argument("--full-validation", action="store_true")
    args = parser.parse_args()
    base = revision(args.root, args.base)
    head = revision(args.root, args.head)
    category = classify(args.root, base, head, event=args.event, ref_type=args.ref_type,
                        full_validation=args.full_validation)
    print(json.dumps({"base": base, "head": head, "category": category}))


if __name__ == "__main__":
    main()
