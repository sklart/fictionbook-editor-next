"""Arrange the offline Scripting API reference without storing parallel method lists."""
from __future__ import annotations

from collections import Counter, defaultdict
from dataclasses import dataclass
import re

from doc_links import mask_code, slug


SECTION = re.compile(r'(?m)((?:^<a id="[^"]+"></a>\n+)*)(^## .+|^<!-- method-source: .+ -->)\n')
ARTICLE = re.compile(r'(?m)((?:^<a id="(?!api-)[^"]+"></a>\n+)*)(^<a id="api-([a-z0-9]+)"></a>\n)')
ANCHOR = re.compile(r'<a id="([^"]+)"></a>')
HEADER = re.compile(r'(?m)^(#{2,6}) (.+)$')

FULL = {
    "ru-RU": ("Быстрый старт", "Общие правила и совместимость", "Границы версий",
              "Управляющие скрипты и пакетная обработка", "Практические задачи и готовые решения",
              "Практические примеры использования API", "Примеры управляющих скриптов (.batch.js)"),
    "en-US": ("Quick start", "General rules and compatibility", "API version history",
              "Batch scripts (.batch.js) and batch processing", "Practical tasks and recipes",
              "Practical examples of using the API", "Batch script examples (.batch.js)"),
}
PRACTICAL = {
    "editing": ("complex-nbsp", "complex-title", "complex-source-export", "practical-api-confirm"),
    "analysis": ("complex-report", "complex-images", "complex-binary-report"),
    "dialogs": ("practical-api-form", "practical-api-table", "practical-api-preview", "practical-api-text"),
    "batch": ("practical-api-batch-ui",),
    "workflows": ("complex-selection", "complex-backup", "complex-safe-clipboard", "complex-preferences"),
}
BATCH_PRACTICAL = {
    "batch-example-library", "batch-example-attachments", "batch-example-structure",
    "batch-example-replace", "batch-example-convert", "batch-example-form",
}


def validate_categories(categories: dict[str, list[str]], api: dict) -> None:
    if not categories or any(not re.fullmatch(r"[a-z]+", key) or not names for key, names in categories.items()):
        raise ValueError("Invalid scripting API category IDs or empty category")
    names = Counter(method.lower() for group in categories.values() for method in group)
    duplicates = sorted(name for name, count in names.items() if count > 1)
    missing, unknown = sorted(api.keys() - names.keys()), sorted(names.keys() - api.keys())
    if duplicates or missing or unknown:
        raise ValueError(f"Scripting API classification: duplicates={duplicates}, missing={missing}, unknown={unknown}")
    for group in categories.values():
        for name in group:
            if api[name.lower()][0].split("(")[0] != name:
                raise ValueError(f"Incorrect scripting method spelling: {name}")


def anchor(key: str) -> str:
    return f'<a id="{key}"></a>'


def chunk(parts: list[str], key: str, level: int, title: str) -> None:
    parts.append(f"{anchor(key)}\n\n{'#' * level} {title}")


def headings(source: str, pattern: re.Pattern) -> list:
    return list(pattern.finditer(mask_reference(source)))


def mask_reference(source: str) -> str:
    # Keep the source-group markers visible to the parser, including their offsets.
    return mask_code(source.replace("<!-- method-source:", "|||| method-source:"), inline=False).replace(
        "|||| method-source:", "<!-- method-source:")


def demote(body: str, level: int) -> str:
    matches = headings(body, HEADER)
    for match in reversed(matches):
        body = body[:match.start()] + "#" * min(level + len(match[1]) - 2, 6) + body[match.end(1):]
    return body


@dataclass
class Section:
    aliases: str
    title: str
    body: str

    def as_markdown(self, level: int) -> str:
        return f"{self.aliases}{'#' * level} {self.title}\n{demote(self.body, level)}".strip()


def partition(source: str) -> tuple[str, list[Section]]:
    entries = headings(source, SECTION)
    return source[:entries[0].start()], [
        Section(entry[1], entry[2].removeprefix("## ").removeprefix("<!-- method-source: ").removesuffix(" -->"),
                source[entry.end():entries[i + 1].start() if i + 1 < len(entries) else len(source)])
        for i, entry in enumerate(entries)
    ]


def split_examples(section: Section) -> tuple[str, dict[str, str]]:
    pattern = re.compile(r'(?m)^<a id="((?:complex|practical-api|batch-example)-[a-z-]+)"></a>\n+(?=### )')
    matches = headings(section.body, pattern)
    introduction = section.body[:matches[0].start()] if matches else section.body
    examples = {entry[1]: section.body[entry.start():matches[i + 1].start() if i + 1 < len(matches) else len(section.body)]
                for i, entry in enumerate(matches)}
    return section.aliases + f"#### {section.title}\n" + introduction, examples


def compact_examples(section: Section) -> tuple[str, dict[str, tuple[str, str]]]:
    link = re.compile(r'(?m)^- (.+?) \(\[.+?\]\(\.\./ru-RU/scripting-api.html#(practical-api-[a-z-]+)\).+$')
    examples = {entry[2]: (entry[1], entry[0]) for entry in link.finditer(section.body)}
    if examples.keys() != {name for keys in PRACTICAL.values() for name in keys if name.startswith("practical-api-")}:
        raise ValueError(f"{section.title}: missing or unexpected compact example links")
    intro = Section(section.aliases, section.title, link.sub("", section.body))
    return intro.as_markdown(3), examples


def organize(source: str, locale: str, index: dict, categories: dict, words: dict, article_template) -> tuple[str, list]:
    preamble, sections = partition(source)
    chapter = words["sections"]
    method_articles, method_notes, old_aliases = {}, defaultdict(list), defaultdict(list)
    start = defaultdict(list)
    legacy_contents, practical_intro, compatibility, history = [], [], [], []
    workflows, batch_examples, compact_links = {}, {}, {}
    full = locale in FULL
    if full:
        quick, conventions, timeline, batch, recipes, examples, controllers = FULL[locale]
    legacy_navigation = set(words.get("legacy_navigation", ()))

    for section in sections:
        entries = headings(section.body, ARTICLE)
        if entries:
            intro = section.body[:entries[0].start()]
            if intro.strip():
                method_notes[entries[0][3]].append(demote(intro.strip(), 3))
            old_aliases[entries[0][3]].append(section.aliases + anchor(slug(section.title)))
            if slug(section.title) + "-1" in legacy_navigation:
                old_aliases[entries[0][3]].append(anchor(slug(section.title) + "-1"))
            for i, match in enumerate(entries):
                key = match[3]
                if key in method_articles:
                    raise ValueError(f"Duplicate scripting API article: {key}")
                block = section.body[match.start():entries[i + 1].start() if i + 1 < len(entries) else len(section.body)]
                method_articles[key] = block
            continue

        anchors = ANCHOR.findall(section.aliases)
        title = section.title
        if full and title == quick:
            chunk(start["first-script"], "first-script", 3, words["first_script"])
            start["first-script"].append(section.aliases + anchor(slug(title)) + "\n" + section.body)
        elif full and title == conventions:
            end = re.search(rf"(?m)^### {re.escape(timeline)}$", section.body)
            if not end:
                raise ValueError(f"Missing API history: {locale}")
            chunk(start["reference-conventions"], "reference-conventions", 3, words["conventions"])
            start["reference-conventions"].append(section.aliases + anchor(slug(title)) + "\n" + section.body[:end.start()])
            history.append(anchor(slug(timeline)) + section.body[end.end():])
        elif full and title == batch:
            chunk(start["script-types"], "script-types", 3, words["script_types"])
            start["script-types"].append(section.aliases + anchor(slug(title)) + "\n" + demote(section.body, 3))
        elif full and title == recipes:
            practical_intro.append(section.as_markdown(3))
        elif "practical-api-examples" in anchors:
            if full:
                intro, workflows = split_examples(section)
                practical_intro.extend([anchor(slug(title) + "-1"), intro])
            else:
                intro, compact_links = compact_examples(section)
                practical_intro.append(intro)
        elif "batch-script-examples" in anchors:
            intro, batch_examples = split_examples(section)
            batch_intro = intro
        elif "fbe-286-compatibility" in anchors:
            compatibility.insert(0, section.as_markdown(3))
        elif full and title in {chapter["method-reference"], "Method reference"}:
            continue
        elif full and re.match(r"^(Оглавление:|Contents:)", title):
            legacy_contents.append(section.aliases + anchor(slug(title)))
            continue
        elif full:
            chunk(compatibility, "reference-errors", 3, words["errors"])
            compatibility.append(section.aliases + anchor(slug(title)) + "\n" + demote(section.body, 3))
        else:
            raise ValueError(f"Unclassified {locale} documentation section: {title}")

    if method_articles.keys() != index.keys():
        raise ValueError(f"{locale}: method content differs from search inventory")
    if batch_examples.keys() != BATCH_PRACTICAL:
        raise ValueError(f"{locale}: missing or unexpected batch examples")
    if full and workflows.keys() != {name for keys in PRACTICAL.values() for name in keys}:
        raise ValueError(f"{locale}: missing or unexpected practical examples")
    if not compatibility:
        raise ValueError(f"{locale}: missing compatibility section")

    page_title, introduction = preamble.split("\n", 1)
    parts = [page_title]
    chunk(parts, "getting-started", 2, chapter["getting-started"])
    parts.append(introduction)
    parts.extend(legacy_contents)
    for key in ("first-script", "script-types", "reference-conventions"):
        parts.extend(start[key])
    if not full:
        for key, name in (("first-script", "first_script"), ("script-types", "script_types"), ("reference-conventions", "conventions")):
            chunk(parts, key, 3, words[name])
            parts.append(f"[{words['details']}](../ru-RU/scripting-api.html#{key}) · "
                         f"[{words['details_en']}](../en-US/scripting-api.html#{key})")
    chunk(parts, "method-reference", 2, chapter["method-reference"])
    all_names = sorted((name for group in categories.values() for name in group), key=str.casefold)
    for category, names in categories.items():
        chunk(parts, f"category-{category}", 3, words["categories"][category])
        if category == "saving" and full:
            parts.append(anchor("сохранение-и-сериализация" if locale == "ru-RU" else "saving-and-serialization"))
        for name in names:
            key = name.lower()
            parts.extend(old_aliases[key])
            parts.extend(method_notes[key])
        for position, name in enumerate(names):
            key = name.lower()
            related = names[max(0, position - 1):position] + names[position + 1:position + 3]
            if not related:
                related = names[:2]
            parts.append(article_template(method_articles[key], key, category, related))
    chunk(parts, "alphabetical-index", 3, chapter["alphabetical-index"])
    parts.append("\n".join(f"- [`{name}`](#api-{name.lower()})" for name in all_names))

    chunk(parts, "practical-examples", 2, chapter["practical-examples"])
    if locale == "en-US":
        parts.append(anchor("complete-examples"))
    parts.extend(practical_intro)
    searchable_examples = []
    for key, subheading in words["practical"].items():
        workflow_keys = PRACTICAL[key] if full else tuple(name for name in PRACTICAL[key] if name in compact_links)
        keys = workflow_keys + tuple(batch_examples) if key == "batch" else workflow_keys
        chunk(parts, f"examples-{key}", 3, subheading)
        if not keys:
            parts.append(f"[{words['details']}](../ru-RU/scripting-api.html#examples-{key}) · "
                         f"[{words['details_en']}](../en-US/scripting-api.html#examples-{key})")
            continue
        if key == "batch":
            parts.append(batch_intro)
        for name in keys:
            if name in compact_links:
                caption, link = compact_links[name]
                searchable_examples.append((name, caption, subheading))
                parts.append(anchor(name) + "\n\n" + link)
                continue
            example = (workflows if name in workflows else batch_examples)[name]
            caption = headings(example, HEADER)[0][2]
            searchable_examples.append((name, caption, subheading))
            file_type = ".batch.js" if name in BATCH_PRACTICAL or name in {
                "practical-api-batch-ui", "practical-api-form", "practical-api-confirm"
            } else ".js"
            example = re.sub(r"(?m)^(### .+)$", rf"\1\n\n`{file_type}`", example, count=1)
            parts.append(demote(example, 3))
    chunk(parts, "compatibility", 2, chapter["compatibility"])
    parts.extend(compatibility)
    if not full:
        chunk(parts, "reference-errors", 3, words["errors"])
        parts.append(f"[{words['details']}](../ru-RU/scripting-api.html#reference-errors) · "
                     f"[{words['details_en']}](../en-US/scripting-api.html#reference-errors)")
    chunk(parts, "reference-history", 3, words["history"])
    if history:
        parts.extend(history)
    else:
        parts.append(f"[{words['details']}](../ru-RU/scripting-api.html#reference-history) · "
                     f"[{words['details_en']}](../en-US/scripting-api.html#reference-history)")
    return "\n\n".join(part.strip() for part in parts if part.strip()), searchable_examples
