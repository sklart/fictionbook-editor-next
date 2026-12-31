"""Обмен между production-каталогами и плоским JSON Weblate."""
import argparse
from collections import Counter
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
from urllib.parse import urlparse
from urllib.request import HTTPRedirectHandler, Request, build_opener

import genre_catalogs
from weblate_quality import (ENCODED_AMPERSAND, checks, mnemonic_conflicts, preset_placeholder,
                             validate_translation)

ROOT = Path(__file__).resolve().parents[2]
REGISTRY = "localization/catalog-registry.json"
PROJECTION = "localization/weblate"
README = "README.md"
IDENTIFIER = re.compile(r"[A-Za-z0-9_][A-Za-z0-9_.-]*", re.ASCII)
CONTEXT_START = "<!-- FBE translator context -->"
CONTEXT_END = "<!-- /FBE translator context -->"


def unique(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f"Дублирующийся JSON-ключ: {key}")
        result[key] = value
    return result


def invalid_constant(value):
    raise ValueError(f"Недопустимая JSON-константа: {value}")


def parse(data, label):
    try:
        # Повторное кодирование выявляет символы surrogate, записанные как \uXXXX.
        value = json.loads(data.decode("utf-8"), object_pairs_hook=unique, parse_constant=invalid_constant)
        json.dumps(value, ensure_ascii=False).encode("utf-8")
        if not isinstance(value, dict):
            raise ValueError("ожидался JSON-объект")
        return value
    except (ValueError, RecursionError) as error:
        raise ValueError(f"{label}: {error}") from error


def encode(value):
    return (json.dumps(value, ensure_ascii=False, indent=2, sort_keys=True) + "\n").encode("utf-8")


def leaves(value, path=()):
    if isinstance(value, dict):
        for key, child in value.items():
            yield from leaves(child, (*path, key))
    elif isinstance(value, list):
        for index, child in enumerate(value):
            yield from leaves(child, (*path, str(index)))
    elif isinstance(value, str):
        yield pointer(*path), value


def pointer(*parts):
    return "/" + "/".join(part.replace("~", "~0").replace("/", "~1") for part in parts)


def context_explanation(key, detail, source):
    context = detail.get("translatorContext", {})
    policy = detail["checks"]
    repository = "https://github.com/sklart/fictionbook-editor-next/blob/master/"
    component = detail.get("component", key.split(".", 1)[0])
    location = detail.get("resource") or detail.get("resourceId") or component
    kind = detail.get("kind")
    if kind is None:
        parts = re.split(r"[._]", key)
        kind = next((name for name in ("tooltip", "button", "menu", "message", "error", "dialog")
                     if name in parts), "Localized string")
    module = component.split(".", 1)[0]
    resource_files = {"fbe": "src/fbe/FBE.rc", "fbv": "src/fbv/FBV.rc",
                      "export-html": "src/export-html/ExportHTML.rc", "export-docx": "src/export-docx/ExportDOCX.rc",
                      "export-epub": "src/export-epub/ExportEPUB.rc", "import-epub": "src/import-epub/ImportEPUB.rc"}
    if detail.get("sourcePath"):
        code = detail["sourcePath"]
    elif detail.get("nsisName"):
        code = "packaging/nsis/Installer/MakeInstaller.nsi"
    elif kind != "VALUE" and (detail.get("resource") or detail.get("resourceId")) and module in resource_files:
        code = resource_files[module]
    else:
        code = detail["catalog"]
    restrictions = ["Keep technical XML/HTML names and entities, Unicode characters and literal ampersands."]
    if policy["mnemonicsInSource"] or policy.get("mnemonicGroup"):
        restrictions.append("Use & for the mnemonic and && for a literal ampersand. Avoid duplicate menu mnemonics.")
    if policy["shortcutSuffix"]:
        restrictions.append("Keep the tab-separated shortcut suffix.")
    if policy["format"] == "printf-and-positional":
        restrictions.append("Preserve printf and positional placeholders, including their types.")
    elif policy["format"] == "nsis":
        restrictions.append("Preserve NSIS variables and escape sequences.")
    lines = [f"Key: {key}", f"Purpose: {context.get('purpose', source)}",
             f"Location: {context.get('location', location)}",
             f"Element: {context.get('element', kind)}",
             f"Source: {context.get('source', repository + code)}"]
    if detail.get("sourceAreaOnly"):
        lines.append("Related source area. The historical catalog key has no direct source reference identified.")
    if context.get("definition"):
        lines.append(f"Definition: `{context['definition']}`")
    if detail.get("comment"):
        lines.append(f"Catalog note: {detail['comment']}")
    if context.get("notes"):
        lines.append(f"Note: {context['notes']}")
    lines.append(" ".join(restrictions))
    return "\n\n".join(lines)


def merge_explanation(previous, generated):
    block = f"{CONTEXT_START}\n{generated}\n{CONTEXT_END}"
    if CONTEXT_START not in previous and CONTEXT_END not in previous:
        return previous + ("\n\n" if previous else "") + block
    if previous.count(CONTEXT_START) != 1 or previous.count(CONTEXT_END) != 1:
        raise ValueError("Повреждены границы управляемого контекста Weblate.")
    start, end = previous.index(CONTEXT_START), previous.index(CONTEXT_END)
    if end < start:
        raise ValueError("Повреждены границы управляемого контекста Weblate.")
    return previous[:start] + block + previous[end + len(CONTEXT_END):]


HOSTED_API = "https://hosted.weblate.org/api/"


class NoRedirect(HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        raise ValueError(f"Неожиданное перенаправление Hosted Weblate: {code}")


def hosted_request(path, payload=None):
    from urllib.error import URLError

    token = os.environ.get("WEBLATE_API_TOKEN")
    if not token:
        raise ValueError("WEBLATE_API_TOKEN отсутствует.")
    url = path if path.startswith(HOSTED_API) else HOSTED_API + path
    parsed = urlparse(url)
    if parsed.scheme != "https" or parsed.netloc != "hosted.weblate.org" or not parsed.path.startswith("/api/"):
        raise ValueError("Недопустимый адрес Hosted Weblate API.")
    request = Request(url, data=encode(payload) if payload is not None else None,
                      headers={"Authorization": f"Token {token}", "Content-Type": "application/json"},
                      method="PATCH" if payload is not None else "GET")
    try:
        with build_opener(NoRedirect()).open(request, timeout=60) as response:
            return parse(response.read(), parsed.path)
    except URLError as error:
        raise ValueError(f"Hosted Weblate API {parsed.path}: {error}") from error


def hosted_units(path):
    result = []
    while path:
        page = hosted_request(path)
        result.extend(page["results"])
        path = page["next"]
        if path and not path.startswith(HOSTED_API):
            raise ValueError("Недопустимый адрес следующей страницы Hosted Weblate.")
    return result


def hosted_snapshot(model, project):
    snapshot = {"project": project, "settings": hosted_request(f"projects/{project}/"), "components": {}}
    for component in sorted(model.components):
        path = f"components/{project}/{component}/"
        snapshot["components"][component] = {
            "settings": hosted_request(path), "repository": hosted_request(path + "repository/"),
            "units": {locale: hosted_units(f"translations/{project}/{component}/{code}/units/?page_size=1000")
                      for locale, code in model.languages.items()},
        }
    return snapshot


def hosted_context_plan(model, snapshot):
    updates = []
    project = snapshot["project"]
    if not IDENTIFIER.fullmatch(project):
        raise ValueError("Недопустимый slug проекта Weblate в снимке.")
    if set(snapshot["components"]) != model.components:
        raise ValueError("Снимок Hosted Weblate не содержит все компоненты.")
    for component, saved in sorted(snapshot["components"].items()):
        if set(saved["units"]) != model.languages.keys():
            raise ValueError(f"{component}: снимок содержит не все языки.")
        expected = {key for key, detail in model.origins.items() if detail["weblateComponent"] == component}
        translation = HOSTED_API + f"translations/{project}/{component}/{model.languages[model.source]}/"
        seen = set()
        for unit in saved["units"][model.source]:
            key = unit["context"]
            if (key not in expected or key in seen or unit.get("translation") != translation
                    or not isinstance(unit["id"], int) or unit["id"] <= 0):
                raise ValueError(f"{component}/{key}: неизвестный или повторный ключ Hosted Weblate.")
            seen.add(key)
            source = model.entries[key][model.source]
            if unit["source"] != [source]:
                raise ValueError(f"{component}/{key}: исходная строка Hosted Weblate расходится с Git.")
            previous = unit.get("explanation") or ""
            explanation = merge_explanation(previous, context_explanation(key, model.origins[key], source))
            if previous != explanation:
                updates.append({"key": key, "component": component, "unit": unit["id"],
                                "before": previous, "explanation": explanation, "source": [source],
                                "target": unit["target"], "state": unit["state"], "translation": translation})
        if expected != seen:
            raise ValueError(f"{component}: отсутствующие исходные ключи Hosted Weblate: {sorted(expected - seen)}")
    return updates


def apply_hosted_context(updates):
    for update in updates:
        path = f'units/{update["unit"]}/'
        current = hosted_request(path)
        if (current["context"] != update["key"] or current["translation"] != update["translation"] or
                current["source"] != update["source"] or
                current["target"] != update["target"] or current["state"] != update["state"]):
            raise ValueError(f'{update["key"]}: исходная строка Hosted Weblate изменилась после снимка.')
        previous = current.get("explanation") or ""
        if previous == update["explanation"]:
            continue
        if previous != update["before"]:
            raise ValueError(f'{update["key"]}: пояснение изменилось после снимка.')
        hosted_request(path, {"explanation": update["explanation"]})


def git(root, *args):
    result = subprocess.run(["git", "-C", str(root), *args], capture_output=True, check=False)
    if result.returncode:
        raise ValueError(result.stderr.decode("utf-8", errors="replace").strip())
    return result.stdout


def revision(root, ref):
    return git(root, "rev-parse", "--verify", "--end-of-options", ref + "^{commit}").decode().strip()


def repository_file(root, name):
    path = root / name
    # Не следуем за подменёнными ссылками и junction, в том числе внутри рабочего дерева.
    if path.resolve() != path:
        raise ValueError(f"Недопустимая ссылка: {path}")
    return path


class Catalogs:
    def __init__(self, read):
        self.raw = {}
        self.read = read
        self.registry = self.load(REGISTRY)
        registry = self.registry
        self.source = registry["sourceLanguage"]
        self.languages = registry["languages"]
        if (registry["formatVersion"] != 1 or self.source != "en-US"
                or self.source not in self.languages or not self.languages
                or len(set(self.languages.values())) != len(self.languages)
                or any(not re.fullmatch(r"[a-z]{2,3}-[A-Z]{2}", locale) for locale in self.languages)
                or any(not re.fullmatch(r"[a-z]{2,3}(?:_[A-Za-z]+)?", code) for code in self.languages.values())):
            raise ValueError("Неверная версия реестра, исходный язык или сопоставление локалей.")
        self.entries = {}
        self.folded_keys = {}
        self.origins = {}
        self.source_counts = {}
        self.components = set()
        self.shadows = {}
        owners = registry["owners"]
        excluded = registry["excludedKeys"]
        seen_exclusions = set()
        source_paths = set()
        for spec in registry["sources"]:
            name, component, node = spec["path"], spec["component"], spec["entries"]
            if (not re.fullmatch(r"localization/[a-z-]+/[a-z0-9-]+\.json", name)
                    or name in source_paths or not IDENTIFIER.fullmatch(component)
                    or node not in ("seedStrings", "strings") or spec["format"] != "keyed-translations-json"):
                raise ValueError(f"Недопустимое описание источника: {spec}")
            source_paths.add(name)
            catalog = self.load(name)
            declared = catalog["targetLanguages"]
            if (len(declared) != len(self.languages) or set(declared) != set(self.languages)
                    or catalog.get("sourceLanguage") != spec.get("legacySourceLanguage")):
                raise ValueError(f"{name}: набор языков расходится с реестром.")
            self.components.add(component)
            self.source_counts[name] = self.statistics(
                [entry["translations"] for entry in catalog[node].values()])
            for key, entry in catalog[node].items():
                if not IDENTIFIER.fullmatch(key):
                    raise ValueError(f"{name}: недопустимый ключ {key!r}.")
                translations = entry["translations"]
                if not isinstance(translations, dict) or set(translations) - self.languages.keys():
                    raise ValueError(f"{key}: недопустимая локаль или структура translations.")
                if any(not isinstance(value, str) for value in translations.values()):
                    raise ValueError(f"{key}: ожидались строки переводов.")
                if not translations.get(self.source, "").strip():
                    raise ValueError(f"{key}: отсутствует английская строка.")
                if key in excluded:
                    if excluded[key]["catalog"] != name or key in seen_exclusions:
                        raise ValueError(f"{key}: исключённый ключ продублирован вне своего каталога.")
                    seen_exclusions.add(key)
                    continue
                role = owners.get(key, {})
                if role.get("legacyRc2") == name:
                    if key in self.shadows or not entry.get("runtimeOnly"):
                        raise ValueError(f"{key}: неверное объявление исторической записи RC2.")
                    self.shadows[key] = name
                    continue
                self.add_entry(key, spec, catalog, entry)
        if excluded.keys() != seen_exclusions:
            raise ValueError("Исключённые ключи расходятся с production.")
        for key, claim in owners.items():
            if (key not in self.origins or self.origins[key]["catalog"] != claim["runtime"]
                    or self.shadows.get(key) != claim["legacyRc2"] or self.origins[key].get("kind") != "VALUE"):
                raise ValueError(f"{key}: не подтверждён владелец runtime или запись RC2.")
        self.genre_layout = None
        if 'genres' in self.components:
            self.load_genre_layout()
        self.overrides = registry["overrides"]["path"]
        self.read_overrides(registry["overrides"])
        if registry["menuGroups"].keys() - self.origins.keys():
            raise ValueError("Группа мнемоник ссылается на отсутствующий ключ.")
        for name in registry["excluded"]:
            if (not re.fullmatch(r"localization/(?:runtime/)?[a-z-]+\.json", name)
                    or name in source_paths or name in self.raw):
                raise ValueError(f"Недопустимый исключённый источник: {name}")
            self.load(name)
        contract = self.load("localization/runtime/contract.json", cached=True)
        packs = self.load("localization/language-packs.json", cached=True)
        if contract["fallbackLanguage"] != self.source or {item["language"] for item in packs["languages"]} != self.languages.keys():
            raise ValueError("Реестр расходится с runtime-контрактом или пакетами языков.")
        self.baseline = parse(self.raw["localization/incomplete-translations-baseline.json"], "baseline")["catalogs"]

    def load(self, name, cached=False):
        if not cached or name not in self.raw:
            self.raw[name] = self.read(name)
        return parse(self.raw[name], name)

    def statistics(self, rows):
        return {
            locale: {
                "present": sum(bool(row.get(locale, "").strip()) for row in rows),
                "missing": sum(locale not in row for row in rows),
                "empty": sum(locale in row and not row[locale].strip() for row in rows),
            }
            for locale in self.languages
        }

    def add_entry(self, key, spec, catalog, entry):
        previous = self.folded_keys.get(key.casefold())
        if previous is not None:
            raise ValueError(f"{key}: конфликт владельцев с {previous} ({self.origins[previous]['catalog']}, {spec['path']}).")
        self.folded_keys[key.casefold()] = key
        detail = {field: entry.get(field, catalog.get(field)) for field in
                  ("resource", "resourceId", "targetId", "kind", "component", "comment", "nsisName",
                   "control_id", "property", "screenshots", "sourcePath", "sourceAreaOnly")
                  if entry.get(field, catalog.get(field)) is not None}
        detail.update(catalog=spec["path"], weblateComponent=spec["component"],
                      valuePath=pointer(spec["entries"], key, "translations", "{locale}"),
                      checks=checks(spec, key, detail, entry["translations"][self.source],
                                    resource_mnemonics=self.registry.get("translatorContextVersion") == 1))
        if key in self.registry["menuGroups"]:
            detail["checks"]["mnemonicGroup"] = self.registry["menuGroups"][key]
        if key in self.registry["owners"]:
            detail["legacyRc2Catalog"] = self.registry["owners"][key]["legacyRc2"]
        if (self.registry.get("translatorContextVersion") == 1 and
                key.startswith("fbe.search_preset.") and key.endswith((".name", ".description"))):
            name = key.endswith(".name")
            preset = entry.get("presetContext", {})
            if not all(preset.get(field) for field in ("id", "category", "view", "safety")):
                raise ValueError(f"{key}: отсутствует контекст встроенного шаблона.")
            detail["presetContext"] = preset
            search = "Ctrl+F / Ctrl+H" if preset["safety"] == "SafeReplace" else "Ctrl+F"
            detail["translatorContext"] = {
                "purpose": "Built-in search preset name" if name else "Built-in search preset description",
                "location": f'{preset["view"]} → {search} → Presets → Built-in → {preset["category"]}',
                "element": "Preset list item" if name else "Preset description",
                "source": "https://github.com/sklart/fictionbook-editor-next/blob/master/src/fbe/search/SearchPresetCatalog.cpp",
                "definition": f'PRESET({preset["id"]},',
                "notes": "Use a concise action name without a Search template prefix." if name else
                         "Describe the actual search or replacement. Preserve XML literals and special characters.",
            }
        self.origins[key] = detail
        self.entries[key] = dict(entry["translations"])

    def load_genre_layout(self):
        self.genre_layout = self.load(genre_catalogs.LAYOUT)
        # The schema is a trusted validation input, not a translatable JSON source.
        keys = [key for key, detail in self.origins.items() if detail['weblateComponent'] == 'genres']
        self.raw[genre_catalogs.SCHEMA] = self.read(genre_catalogs.SCHEMA)
        references, ids = genre_catalogs.contexts(self.genre_layout, self.raw[genre_catalogs.SCHEMA],
                                                  keys, self.languages)
        for key in keys:
            detail = self.origins[key]
            genre = ids.get(key)
            for locale, label in self.entries[key].items():
                error = genre_catalogs.label_error(label, genre)
                if error:
                    raise ValueError(f'{key}/{locale}: {error}')
            detail['translatorContext'] = {
                'purpose': 'FictionBook genre title' if genre else 'Genre menu group heading',
                'location': 'Description → Genre → ' + ', '.join(references[key]),
                'element': 'Genre item' if genre else 'Menu group',
                'source': 'https://github.com/sklart/fictionbook-editor-next/blob/master/' + genre_catalogs.LAYOUT,
                'notes': (f'Genre ID {genre} is saved in FB2. Translate the label only.' if genre else
                          'Translate this heading without changing the catalog structure.'),
            }

    def read_overrides(self, spec):
        if spec != {"path": "localization/installer-ui/european-overrides.json",
                    "entries": "locales", "component": "installer"}:
            raise ValueError("Неизвестный формат европейского слоя NSIS.")
        overrides = self.load(self.overrides)["locales"]
        self.override_locales = self.languages.keys() - {"en-US", "ru-RU", "uk-UA"}
        if set(overrides) != self.override_locales:
            raise ValueError("Набор языков европейского слоя NSIS расходится с реестром.")
        rows = {}
        for locale, strings in overrides.items():
            for name, value in strings.items():
                key = "nsis." + name
                if (key not in self.entries or self.origins[key].get("nsisName") != name
                        or self.origins[key]["weblateComponent"] != "installer"
                        or not isinstance(value, str) or not value.strip() or locale in self.entries[key]):
                    raise ValueError(f"{locale}/{key}: неизвестный, пустой или неоднозначный override NSIS.")
                self.entries[key][locale] = value
                rows.setdefault(key, {})[locale] = value
        self.source_counts[self.overrides] = self.statistics(list(rows.values()))
        for key, detail in self.origins.items():
            if detail["weblateComponent"] == "installer":
                if key != "nsis." + detail.get("nsisName", "") or not all(
                        self.entries[key].get(locale, "").strip() for locale in ("en-US", "ru-RU", "uk-UA")):
                    raise ValueError(f"{key}: некорректная запись NSIS.")
                detail["overridePath"] = pointer("locales", "{locale}", detail["nsisName"])
                detail["overrideCatalog"] = self.overrides

    def files(self):
        manifest = {
            "formatVersion": 1,
            "sourceLanguage": self.source,
            "languages": self.languages,
            "components": {
                component: {"fileMask": f"{PROJECTION}/{component}/*.json",
                            "baseFile": f"{PROJECTION}/{component}/{self.source}.json",
                            "format": "json"}
                for component in self.components
            }
        }
        if self.registry.get("translatorContextVersion") == 1:
            for name, component in manifest["components"].items():
                component["weblateFlags"] = ["discard:auto-safe-html"] if name in {"editor", "genres"} else []
        files = {"manifest.json": encode(manifest), "key-map.json": encode(self.origins)}
        for component in self.components:
            keys = [key for key, origin in self.origins.items() if origin["weblateComponent"] == component]
            for locale in self.languages:
                files[f"{component}/{locale}.json"] = encode({
                    key: self.entries[key].get(locale, "") for key in keys
                    if self.entries[key].get(locale, "").strip()
                })
        return files

    def gaps(self, previous=None):
        for key, detail in self.origins.items():
            if detail["weblateComponent"] == "installer":
                continue
            for locale in self.languages:
                if not self.entries[key].get(locale, "").strip():
                    if (detail["weblateComponent"] == "genres" and locale != self.source
                            and not (previous and previous.entries.get(key, {}).get(locale))):
                        continue  # New genre locales use per-label English fallback.
                    known = self.baseline.get(detail["catalog"], {}).get(key, [])
                    if locale not in known or (previous and previous.entries.get(key, {}).get(locale, "").strip()):
                        yield f"{key}/{locale}: отсутствует перевод."

    def production_changes(self, previous):
        warnings = []
        problems = list(self.gaps(previous))
        for key, detail in self.origins.items():
            source = self.entries[key][self.source]
            old = previous.entries.get(key, {})
            for locale, value in self.entries[key].items():
                if locale == self.source or not value.strip():
                    continue
                if value != old.get(locale) or source != old.get(self.source):
                    issues, notes = validate_translation(detail, source, value, old.get(locale), old.get(self.source))
                    problems.extend(f"{key}/{locale}: {issue}" for issue in issues)
                    warnings.extend(f"{key}/{locale}: {note}" for note in notes)
        return problems, warnings

    def inventory(self):
        escaped_ampersands = [
            {"key": key, "locale": locale, "component": self.origins[key]["weblateComponent"]}
            for key, values in sorted(self.entries.items())
            for locale, value in sorted(values.items())
            if Counter(ENCODED_AMPERSAND.findall(value)) - Counter(ENCODED_AMPERSAND.findall(values[self.source]))
        ]
        preset_placeholders = [
            {"key": key, "locale": locale}
            for key, values in sorted(self.entries.items()) if self.origins[key].get("presetContext")
            for locale, value in sorted(values.items()) if locale != self.source
            if preset_placeholder(values[self.source], value)
        ]
        help_counts = {}
        for name, mode in self.registry["excluded"].items():
            if mode != "deferred-translations":
                continue
            data = {locale: dict(leaves(row)) for locale, row in parse(self.raw[name], name).items()}
            keys = set().union(*(row.keys() for row in data.values()))
            help_counts[name] = self.statistics([
                {locale: row[key] for locale, row in data.items() if key in row} for key in keys])
        plugin_source = next(spec for spec in self.registry["sources"] if spec["component"] == "plugins")
        raw_plugins = parse(self.raw[plugin_source["path"]], plugin_source["path"])[plugin_source["entries"]]
        differences = Counter()
        for entry in raw_plugins.values():
            source, english = entry["source"], entry["translations"][self.source]
            if source == english:
                differences["identical"] += 1
            elif not source.strip():
                differences["emptySource"] += 1
            elif re.sub(r"\W+", "", source).casefold() == re.sub(r"\W+", "", english).casefold():
                differences["casePunctuationWhitespace"] += 1
            elif re.search("[А-Яа-яЁёІіЇїЄє]", source):
                differences["cyrillicHistoricalResource"] += 1
            else:
                differences["otherWordingOrTechnicalRepresentation"] += 1
        components = {}
        for component in sorted(self.components):
            rows = [self.entries[key] for key, origin in self.origins.items()
                    if origin["weblateComponent"] == component]
            statistics = self.statistics(rows)
            for detail in statistics.values():
                detail["englishFallback"] = detail["missing"] + detail["empty"]
            components[component] = {"keys": len(rows), "locales": statistics}
        return {"sources": self.source_counts, "components": components, "deferred": help_counts,
                "pluginSource": differences,
                "humanReview": "unknown", "shadowedKeys": self.shadows,
                "escapedAmpersands": escaped_ampersands,
                "presetPlaceholders": preset_placeholders,
                "contextCoverage": {"keys": len(self.origins),
                                    "sourceReferences": sum(bool(d.get("sourcePath") or d.get("translatorContext"))
                                                            for d in self.origins.values()),
                                    "sourceAreasOnly": sum(bool(d.get("sourceAreaOnly")) for d in self.origins.values())},
                "inventoryOnly": self.registry["inventoryOnly"],
                "excludedKeys": self.registry["excludedKeys"]}


def locale_files(directory):
    if not directory.is_dir() or directory.resolve() != directory:
        raise ValueError(f"Каталог входных файлов отсутствует: {directory}")
    found = {}
    for path in directory.rglob("*"):
        if path.resolve() != path:
            raise ValueError(f"Недопустимая ссылка: {path}")
        if path.is_file():
            found[path.relative_to(directory).as_posix()] = path.read_bytes()
    return found


def target_file(name, model):
    parts = name.split("/")
    return (len(parts) == 2 and parts[0] in model.components and parts[1].endswith(".json")
            and parts[1][:-5] in model.languages and parts[1][:-5] != model.source)


def incoming_changes(root, args, base, base_files):
    if args.incoming_ref:
        ref = revision(root, args.incoming_ref)
        git(root, "merge-base", "--is-ancestor", args.base_sha, ref)
        changed = git(root, "diff", "--no-renames", "--name-only", "-z", args.base_sha, ref, "--")
        received = {}
        for name in filter(None, changed.decode("utf-8").split("\0")):
            prefix = PROJECTION + "/"
            if not name.startswith(prefix) or not target_file(name[len(prefix):], base):
                raise ValueError(f"Запрещённый файл входящей ревизии: {name}")
            info = git(root, "ls-tree", ref, "--", name)
            if not info.startswith(b"100644 blob "):
                raise ValueError(f"Входной перевод должен быть обычным JSON-файлом: {name}")
            received[name[len(prefix):]] = git(root, "show", f"{ref}:{name}")
        return received

    received = locale_files(args.input_directory)
    allowed = base_files.keys() | {README}
    if received.keys() - allowed:
        raise ValueError("Запрещённые файлы или неизвестные локали: " + ", ".join(sorted(received.keys() - allowed)))
    base_readme = git(root, "show", f"{args.base_sha}:{PROJECTION}/{README}")
    for name in received:
        if target_file(name, base):
            continue
        expected = base_readme if name == README else base_files[name]
        if received[name] != expected:
            raise ValueError(f"Запрещено изменение английского файла или метаданных: {name}")
    return {name: data for name, data in received.items() if target_file(name, base)}


def merge(current, base, received, args, report):
    edits = {}
    for name, data in sorted(received.items()):
        component, filename = name.split("/")
        locale = filename[:-5]
        if component not in current.components or locale not in current.languages:
            raise ValueError(f"{name}: компонент или локаль удалены из production.")
        proposal = parse(data, name)
        known = {key for key, detail in base.origins.items() if detail["weblateComponent"] == component}
        for key, value in proposal.items():
            if key not in known or not isinstance(value, str):
                raise ValueError(f"{name}: неизвестный ключ или неверный тип {key!r}.")
        if (args.component and component != args.component) or (args.locale and locale != args.locale):
            continue
        for key in sorted(known):
            original = base.entries[key].get(locale, "")
            value = proposal.get(key, "")
            if value == original:
                continue
            old = current.entries.get(key, {})
            actual = old.get(locale, "")
            source = old.get(current.source)
            conflict = None
            if (not source or current.origins[key]["catalog"] != base.origins[key]["catalog"]
                    or current.origins[key]["weblateComponent"] != component):
                conflict = "Ключ удалён или сменил владельца."
            elif source != base.entries[key][base.source]:
                conflict = "Английская исходная строка изменилась."
            elif current.origins[key] != base.origins[key]:
                conflict = "Изменился контекст ключа или правила перевода."
            elif actual != original and actual != value:
                conflict = "Production и Weblate изменили одну строку по-разному."
            change = {"key": key, "locale": locale, "base": original,
                      "current": actual, "incoming": value}
            if conflict:
                report["conflicts"].append(dict(change, reason=conflict))
                continue
            if actual == value:
                continue
            if not value.strip():
                report["errors"].append(f"{key}/{locale}: удаление имеющегося перевода запрещено.")
                continue
            detail = current.origins[key]
            errors, warnings = validate_translation(detail, source, value, actual)
            report["errors"].extend(f"{key}/{locale}: {error}" for error in errors)
            report["warnings"].extend(f"{key}/{locale}: {warning}" for warning in warnings)
            if component == "installer" and locale in current.override_locales:
                path, location = current.overrides, ("locales", locale, detail["nsisName"])
            else:
                path = detail["catalog"]
                location = tuple(detail["valuePath"].split("/")[1:-1]) + (locale,)
            edits.setdefault(path, {})[location] = value
            report["changes"].append(change)
    return edits

def replace_values(data, edits):
    """Точечная замена значений в уже проверенном JSON с сохранением остального файла."""
    text = data.decode("utf-8")
    decoder = json.JSONDecoder()
    replacements = []
    whitespace = re.compile(r"[ \t\r\n]*")

    def skip(offset):
        return whitespace.match(text, offset).end()

    def visit(start, pending):
        position = skip(start + 1)
        fields = {}
        while text[position] != "}":
            field_start = position
            field, position = decoder.raw_decode(text, position)
            value_start = skip(skip(position) + 1)
            _, position = decoder.raw_decode(text, value_start)
            fields[field] = (field_start, value_start, position)
            position = skip(position)
            if text[position] == ",":
                position = skip(position + 1)
        additions = []
        branches = {}
        for (field, *children), value in pending.items():
            if children:
                branches.setdefault(field, {})[tuple(children)] = value
            elif field in fields:
                _, begin, end = fields[field]
                replacements.append((begin, end, json.dumps(value, ensure_ascii=False)))
            else:
                additions.append(json.dumps(field) + ": " + json.dumps(value, ensure_ascii=False))
        for field, children in branches.items():
            visit(fields[field][1], children)
        if additions:
            separator = " "
            insertion = position
            if fields:
                first = next(iter(fields.values()))[0]
                newline = text.rfind("\n", start, first)
                if newline >= 0:
                    eol = "\r\n" if text[newline - 1] == "\r" else "\n"
                    separator = eol + text[newline + 1:first]
                insertion = next(reversed(fields.values()))[2]
            extra = ("," + separator if fields else "") + ("," + separator).join(additions)
            replacements.append((insertion, insertion, extra))

    visit(whitespace.match(text).end(), edits)
    for begin, end, value in sorted(replacements, reverse=True):
        text = text[:begin] + value + text[end:]
    return text.encode("utf-8")


NSIS_FILES = {"en-US": "English", "ru-RU": "Russian", "uk-UA": "Ukrainian"}
NSIS_DIRECTORY = "packaging/nsis/Installer/Localization"


NSIS_FALLBACK = "packaging/nsis/Installer/Generated/EuropeanFallback.generated.nsh"


RC2_FILES = {
    "fbv": ("src/fbv/FBVStrings.generated.rc2", "localization/app-ui/catalog.json"),
    "export-html": ("src/export-html/ExportHTMLStrings.generated.rc2", "localization/plugin-ui/catalog.json"),
    "export-docx": ("src/export-docx/ExportDOCXStrings.generated.rc2", "localization/plugin-ui/catalog.json"),
    "export-epub": ("src/export-epub/ExportEPUBStrings.generated.rc2", "localization/plugin-ui/catalog.json"),
    "import-epub": ("src/import-epub/ImportEPUBStrings.generated.rc2", "localization/plugin-ui/catalog.json"),
}


def rc2_resources(model, changes):
    modules = set()
    for change in changes:
        detail = model.origins[change["key"]]
        module = detail.get("component", "").partition(".")[0]
        if module in RC2_FILES and re.fullmatch(r"(?:IDR|IDS)_[A-Z0-9_]+", detail.get("resourceId", "")):
            modules.add(module)
    if not modules:
        return {}
    shell = shutil.which("pwsh") or shutil.which("powershell")
    if not shell:
        raise ValueError("Для генерации Win32-ресурсов требуется PowerShell.")
    files = {}
    with tempfile.TemporaryDirectory(prefix="fbe-rc2-") as directory:
        staged = Path(directory)
        for module in sorted(modules):
            path, catalog = RC2_FILES[module]
            source = staged / "catalog.json"
            source.write_bytes(model.raw[catalog])
            output = staged / Path(path).name
            generator = ROOT / f"tools/localization/update-{module}-resource-strings.ps1"
            result = subprocess.run(
                [shell, "-NoProfile", "-File", str(generator), "-CatalogPath", str(source),
                 "-OutputPath", str(output)], capture_output=True, check=False,
            )
            if result.returncode:
                raise ValueError("Генератор RC2: " + result.stderr.decode("utf-8", errors="replace").strip())
            files[path] = output.read_bytes()
    return files

def installer_files(model, root):
    files = {}
    for locale, language in NSIS_FILES.items():
        name = f"{NSIS_DIRECTORY}/{language}.nsh"
        original = repository_file(root, name).read_bytes()
        text = original.decode("utf-8-sig")
        pattern = re.compile(
            rf'(^[ \t]*LangString[ \t]+(?P<name>\w+)[ \t]+\$\{{LANG_{language.upper()}\}}[ \t]+")'
            r'(?P<value>(?:\$\\["]|\\\r?\n|[^"\r\n])*?)("[ \t]*(?=\r?$))',
            re.MULTILINE,
        )
        seen = set()

        def render(match):
            key = "nsis." + match["name"]
            if key not in model.entries:
                raise ValueError(f"{name}: LangString {key} отсутствует в production-каталоге.")
            if key in seen:
                raise ValueError(f"{name}: повторный LangString {key}.")
            seen.add(key)
            value = model.entries[key][locale]
            if value == match["value"].replace("\r\n", "\n"):
                return match[0]
            reference = match["value"].replace("\r\n", "\n")
            errors, _ = validate_translation(model.origins[key], model.entries[key][model.source], value, reference)
            if errors:
                raise ValueError(f"{name}/{key}: {'; '.join(errors)}")
            if "\r\n" in text:
                value = value.replace("\n", "\r\n")
            return match[1] + value + match[4]

        result = pattern.sub(render, text)
        expected = {key for key, entry in model.origins.items() if entry["weblateComponent"] == "installer"}
        if seen != expected:
            raise ValueError(f"{name}: неполное множество продуктовых LangString: {sorted(expected - seen)}")
        bom = b"\xef\xbb\xbf" if original.startswith(b"\xef\xbb\xbf") else b""
        files[name] = bom + result.encode("utf-8")
    shell = shutil.which("pwsh") or shutil.which("powershell")
    if not shell:
        raise ValueError("Для генератора NSIS требуется PowerShell.")
    with tempfile.TemporaryDirectory(prefix="fbe-nsis-") as directory:
        staged = Path(directory)
        english = staged / "English.nsh"
        english.write_bytes(files[f"{NSIS_DIRECTORY}/English.nsh"])
        overrides = staged / "overrides.json"
        overrides.write_bytes(model.raw[model.overrides])
        output = staged / "EuropeanFallback.generated.nsh"
        result = subprocess.run(
            [shell, "-NoProfile", "-File", str(ROOT / "tools/localization/export-nsis-installer-fallbacks.ps1"),
             "-EnglishPath", str(english), "-OverridePath", str(overrides), "-OutputPath", str(output)],
            capture_output=True, check=False,
        )
        if result.returncode:
            raise ValueError("Генератор NSIS: " + result.stderr.decode("utf-8", errors="replace").strip())
        files[NSIS_FALLBACK] = output.read_bytes()
    return files


def existing(path):
    if path.is_symlink() or path.resolve() != path:
        raise ValueError(f"Недопустимая ссылка: {path}")
    return path.read_bytes() if path.exists() else None


def write_temp(path, content):
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as handle:
        temp = Path(handle.name)
        try:
            handle.write(content)
            handle.flush()
            os.fsync(handle.fileno())
        except OSError:
            handle.close()
            temp.unlink(missing_ok=True)
            raise
    return temp


def commit_files(root, files, observations):
    changes = {path: data for path, data in files.items() if observations[path] != data}
    if not changes:
        return
    lock = root / ".weblate-write.lock"
    lock.mkdir()
    staged, backups, applied = {}, {}, []
    try:
        for path, value in changes.items():
            staged[path] = write_temp(path, value)
            if observations[path] is not None:
                backups[path] = write_temp(path, observations[path])
        for path, value in observations.items():
            if existing(path) != value:
                raise ValueError(f"Файл изменился после проверки: {path}")
        for path in changes:
            if existing(path) != observations[path]:
                raise ValueError(f"Файл изменился перед записью: {path}")
            os.replace(staged[path], path)
            applied.append(path)
    except (OSError, ValueError):
        failed = []
        for path in reversed(applied):
            try:
                if existing(path) != changes[path]:
                    raise OSError("файл изменён после записи")
                if path in backups:
                    os.replace(backups[path], path)
                else:
                    path.unlink()
            except (OSError, ValueError):
                failed.append(f"{path} → {backups.get(path, 'файла раньше не было')}")
                backups.pop(path, None)
        if failed:
            raise ValueError("Неполный откат, сохранены резервные копии: " + ", ".join(failed)) from None
        raise
    finally:
        for temp in (*staged.values(), *backups.values()):
            temp.unlink(missing_ok=True)
        lock.rmdir()


def compare(directory, files, component=None):
    if component:
        names = {name for name in locale_files(directory) if name.startswith(component + "/")}
    else:
        names = locale_files(directory).keys() - {README}
    extra = names - files.keys()
    drift = [name for name, value in sorted(files.items()) if existing(directory / name) != value]
    if extra or drift:
        raise ValueError(f"Экспорт рассинхронизирован: {', '.join(sorted(extra) + drift)}")


def apply_import(root, current, updated, edits, received, resources, resource_observations, args):
    directory = root / PROJECTION
    current_files = current.files()
    updated_files = updated.files()
    disk = locale_files(directory)
    unexpected = disk.keys() - current_files.keys() - {README}
    if unexpected:
        raise ValueError(f"Лишние файлы в Weblate: {', '.join(sorted(unexpected))}")
    files = {repository_file(root, name): data for name, data in edits.items()}
    files.update({repository_file(root, f"{PROJECTION}/{name}"): data for name, data in updated_files.items()})
    files.update({repository_file(root, name): data for name, data in resources.items()})
    observations = {repository_file(root, name): data for name, data in current.raw.items()}
    for name in updated_files:
        data = disk.get(name)
        if data is None:
            raise ValueError(f"Отсутствует файл рабочей копии {name}: импорт не восстанавливает локальные удаления.")
        if data not in (current_files[name], updated_files[name]):
            component, _, filename = name.partition("/")
            selected = ((not args.component or component == args.component)
                        and (not args.locale or filename == args.locale + ".json"))
            from_incoming = selected and target_file(name, current) and data == received.get(name)
            if not from_incoming and data != git(root, "show", f"HEAD:{PROJECTION}/{name}"):
                raise ValueError(f"Локальные правки в {name}: используйте чистый production checkout.")
        observations[repository_file(root, f"{PROJECTION}/{name}")] = data
    observations.update(resource_observations)
    commit_files(root, files, observations)


def run_import(root, current, args, report):
    args.base_sha = revision(root, args.base_ref)
    git(root, "merge-base", "--is-ancestor", args.base_sha, "HEAD")
    report["baseCommit"] = args.base_sha
    base = Catalogs(lambda name: git(root, "show", f"{args.base_sha}:{name}"))
    base_files = base.files()
    for name, content in base_files.items():
        if git(root, "show", f"{args.base_sha}:{PROJECTION}/{name}") != content:
            raise ValueError(f"База Git содержит рассинхронизированный экспорт: {name}")
    received = incoming_changes(root, args, base, base_files)
    edits = merge(current, base, received, args, report)
    if report["conflicts"] or report["errors"]:
        return
    replacement = {name: replace_values(current.raw[name], slots) for name, slots in edits.items()}
    updated = Catalogs(lambda name: replacement.get(name, current.raw[name]))
    collisions = mnemonic_conflicts(updated) - mnemonic_conflicts(current)
    report["errors"].extend(f"Новый конфликт мнемоник: {item}" for item in sorted(collisions))
    report["errors"].extend(updated.gaps())
    nsis_paths = [f"{NSIS_DIRECTORY}/{name}.nsh" for name in NSIS_FILES.values()] + [NSIS_FALLBACK]
    nsis_observations = {repository_file(root, name): existing(repository_file(root, name)) for name in nsis_paths}
    rc2_paths = {name: repository_file(root, name) for name, _ in RC2_FILES.values()}
    rc2_observations = {path: existing(path) for path in rc2_paths.values()}
    updated_rc2 = rc2_resources(updated, report["changes"])
    resources = installer_files(updated, root) | updated_rc2
    if not report["errors"] and args.apply:
        # Изменённые пользователем производные NSIS-файлы требуют отдельной синхронизации.
        current_nsis = installer_files(current, root)
        for name, data in current_nsis.items():
            if nsis_observations[repository_file(root, name)] != data:
                raise ValueError(f"Сначала синхронизируйте локальный NSIS-ресурс: {name}")
        resource_observations = dict(nsis_observations)
        for name in updated_rc2:
            path = rc2_paths[name]
            previous = rc2_observations[path]
            if previous != git(root, "show", f"HEAD:{name}"):
                raise ValueError(f"Локальные правки в производном ресурсе {name}.")
            resource_observations[path] = previous
        apply_import(root, current, updated, replacement, received, resources, resource_observations, args)


def arguments():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=ROOT)
    commands = parser.add_subparsers(dest="command", required=True)
    export = commands.add_parser("export")
    export.add_argument("--output-directory", type=Path)
    export.add_argument("--component")
    export.add_argument("--check", action="store_true")
    genres = commands.add_parser("genres")
    genres.add_argument("--output-directory", required=True, type=Path)
    genres.add_argument("--check", action="store_true")
    inventory = commands.add_parser("inventory")
    inventory.add_argument("--baseline-ref")
    snapshot = commands.add_parser("hosted-snapshot")
    snapshot.add_argument("--project", default="fictionbook-editor-next")
    snapshot.add_argument("--output", type=Path, required=True)
    context = commands.add_parser("hosted-context")
    context.add_argument("--snapshot", type=Path, required=True)
    context.add_argument("--apply", action="store_true")
    nsis = commands.add_parser("installer")
    nsis.add_argument("--check", action="store_true")
    importer = commands.add_parser("import")
    importer.add_argument("--base-ref", required=True)
    incoming = importer.add_mutually_exclusive_group(required=True)
    incoming.add_argument("--incoming-ref")
    incoming.add_argument("--input-directory", type=Path)
    importer.add_argument("--component")
    importer.add_argument("--locale")
    mode = importer.add_mutually_exclusive_group()
    mode.add_argument("--apply", action="store_true")
    mode.add_argument("--check", action="store_true")
    return parser.parse_args()


def run(args, report):
    root = args.root.resolve()
    current = Catalogs(lambda name: repository_file(root, name).read_bytes())
    component = getattr(args, "component", None)
    if component and component not in current.components:
        raise ValueError(f"Неизвестный компонент: {component}")
    if args.command == "hosted-snapshot":
        if not IDENTIFIER.fullmatch(args.project):
            raise ValueError("Недопустимый slug проекта Weblate.")
        snapshot = hosted_snapshot(current, args.project)
        with args.output.open("xb") as output:
            output.write(encode(snapshot))
        report["snapshot"] = str(args.output)
    elif args.command == "hosted-context":
        snapshot = parse(args.snapshot.read_bytes(), args.snapshot)
        updates = hosted_context_plan(current, snapshot)
        if args.apply:
            apply_hosted_context(updates)
        report["contextUpdates"] = updates
    elif args.command == "genres":
        if current.genre_layout is None:
            raise ValueError("Каталоги жанров не зарегистрированы.")
        # Windows runners may give us an 8.3 spelling for their temporary directory.
        directory = args.output_directory.resolve()
        assets = dict(genre_catalogs.render(current.genre_layout, current.entries,
                                            current.languages, current.source))
        files = {directory / name: content for name, content in assets.items()}
        observations = {path: existing(path) for path in files}
        if args.check:
            report["errors"].extend(f"Требуется синхронизация таблицы жанров: {path.relative_to(directory)}"
                                    for path, content in files.items() if observations[path] != content)
        else:
            directory.mkdir(parents=True, exist_ok=True)
            commit_files(directory, files, observations)
        report["files"] = list(assets)
    elif args.command == "inventory":
        if args.baseline_ref:
            base_sha = revision(root, args.baseline_ref)
            previous = Catalogs(lambda name: git(root, "show", f"{base_sha}:{name}"))
            if current.baseline != previous.baseline:
                raise ValueError("Изменился baseline неполных переводов.")
            errors, warnings = current.production_changes(previous)
            report["errors"].extend(errors)
            report["warnings"].extend(warnings)
            collisions = mnemonic_conflicts(current) - mnemonic_conflicts(previous)
            report["errors"].extend(f"Новый конфликт мнемоник: {item}" for item in sorted(collisions))
        report["inventory"] = current.inventory()
        for field in ("escapedAmpersands", "presetPlaceholders"):
            for issue in report["inventory"][field]:
                report["errors"].append(f'{issue["key"]}/{issue["locale"]}: {field}')
    elif args.command == "export":
        registered = {name for name in current.raw if name.endswith(".json")}
        candidates = {path.relative_to(root).as_posix() for path in (root / "localization").rglob("*.json")
                      if path.relative_to(root).parts[1] != "weblate"}
        if candidates != registered:
            raise ValueError(f"Источники JSON расходятся с реестром: {sorted(candidates ^ registered)}")
        report["errors"].extend(current.gaps())
        if report["errors"]:
            return
        directory = args.output_directory or root / PROJECTION
        directory = directory.absolute()
        if directory.resolve() != directory:
            raise ValueError(f"Недопустимый путь экспорта: {directory}")
        files = current.files()
        if component:
            files = {name: data for name, data in files.items()
                     if name.startswith(component + "/") or "/" not in name}
        if args.check:
            compare(directory, files, component)
        else:
            paths = {directory / name: data for name, data in files.items()}
            observations = {path: existing(path) for path in paths}
            commit_files(root, paths, observations)
    elif args.command == "installer":
        names = [f"{NSIS_DIRECTORY}/{name}.nsh" for name in NSIS_FILES.values()] + [NSIS_FALLBACK]
        observations = {repository_file(root, name): existing(repository_file(root, name)) for name in names}
        files = {repository_file(root, name): data for name, data in installer_files(current, root).items()}
        if args.check:
            if files != observations:
                raise ValueError("Основные LangString NSIS рассинхронизированы.")
        else:
            commit_files(root, files, observations)
    elif args.command == "import":
        if args.locale and (args.locale not in current.languages or args.locale == current.source):
            raise ValueError(f"Локаль недоступна для импорта: {args.locale}")
        if args.input_directory:
            args.input_directory = args.input_directory.absolute()
        run_import(root, current, args, report)


def main():
    args = arguments()
    report = {"operation": args.command, "errors": [], "conflicts": [], "warnings": [], "changes": []}
    try:
        run(args, report)
    except (OSError, ValueError, KeyError, TypeError, AttributeError) as error:
        report["errors"].append(str(error))
    status = "CONFLICT" if report["conflicts"] else "FAIL" if report["errors"] else "PASS"
    report["status"] = status
    print(json.dumps(report, ensure_ascii=True, indent=2))
    return 0 if status == "PASS" else 1


if __name__ == "__main__":
    sys.exit(main())
