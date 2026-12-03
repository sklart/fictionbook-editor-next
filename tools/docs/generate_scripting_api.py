"""Build the offline HTML editions from docs/scripting-api.md."""
from __future__ import annotations

import argparse
from collections import Counter
import hashlib
import json
from html import escape
from html.parser import HTMLParser
from pathlib import Path
import re
from urllib.parse import quote, unquote, urlsplit

from doc_links import mask_code, slug
from scripting_reference_articles import article_contract
from scripting_reference_layout import mask_reference, organize, validate_categories


ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "docs/scripting-api.md"
BATCH_EXAMPLE = "examples/batch-processing.batch.js"
PRACTICAL_EXAMPLES = (
    "examples/batch-processing-ui.batch.js",
    "examples/processing-form.batch.js",
    "examples/batch-results-table.js",
    "examples/preview-changes.js",
    "examples/batch-results-text.js",
    "examples/preview-and-apply.batch.js",
)
COMPATIBILITY_ANCHOR = "fbe-286-compatibility"
BATCH_SCRIPTS_ANCHOR = "batch-script-examples"
PRACTICAL_EXAMPLES_ANCHOR = "practical-api-examples"
EDITION = re.compile(r"(?m)^<!-- scripting-api-([a-z]{2}-[A-Z]{2}) -->$")
REPOSITORY = "https://github.com/sklart/fictionbook-editor-next/blob/master/"
TICK = chr(96)
FENCE = TICK * 3
ANCHOR = re.compile(r'<a id="([^"]+)"></a>')
HEADING = re.compile(r"^(#{1,6}) (.+)$")
SIGNATURE = re.compile(r"^### " + TICK + r"(\w+\(.*\))" + TICK + r"$", re.M)
JAVASCRIPT = re.compile(r"^" + FENCE + r"javascript\n([\s\S]*?)^" + FENCE + r"$", re.M)
BATCH_EXAMPLE_HEADING = r'(?m)^<a id="(batch-example-[a-z]+)"></a>\n\n### [^\n]+\n'
ENGLISH_FIELDS = ("Purpose:", "Signature and parameters:", "Return value:",
                  "Behavior, limitations and errors:", "Example and result", "Expected result:")
TOKEN = re.compile(
    r"(?P<comment>//[^\n]*|/\*[\s\S]*?\*/)|"
    r"""(?P<string>"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*')|"""
    r"(?P<keyword>\b(?:var|function|return|if|else|for|while|try|catch|finally|throw|new|typeof|"
    r"break|continue|true|false|null|undefined|in|instanceof|switch|case|default|delete)\b)|"
    r"(?P<number>\b(?:0x[0-9a-fA-F]+|[0-9]+(?:\.[0-9]+)?)\b)"
)
INLINE = re.compile(
    r"(" + TICK + r"+)(.+?)\1|\[([^\]]+)\]\(([^ )]+)\)|"
    r"\*\*(.+?)\*\*|(?<!\w)\*([^*\n]+)\*(?!\w)"
)


def link_target(target: str) -> str:
    if target in (BATCH_EXAMPLE, *PRACTICAL_EXAMPLES):
        return "../" + target
    if target.startswith(("#", "https://", "../ru-RU/scripting-api.html#", "../en-US/scripting-api.html#")):
        return target
    from posixpath import normpath
    url = urlsplit(target)
    return REPOSITORY + quote(normpath("docs/" + unquote(url.path)), safe="/") + (
        "#" + quote(unquote(url.fragment)) if url.fragment else "")


def inline(text: str) -> str:
    result = []
    end = 0
    for match in INLINE.finditer(text):
        result.append(escape(text[end:match.start()]))
        if match[1]:
            result.append("<code>" + escape(match[2]) + "</code>")
        elif match[3]:
            result.append(f'<a href="{escape(link_target(match[4]), quote=True)}">{inline(match[3])}</a>')
        else:
            tag, value = ("strong", match[5]) if match[5] else ("em", match[6])
            result.append(f"<{tag}>{inline(value)}</{tag}>")
        end = match.end()
    result.append(escape(text[end:]))
    return "".join(result)


def highlight(code: str) -> str:
    result = []
    end = 0
    for token in TOKEN.finditer(code):
        result.append(escape(code[end:token.start()]))
        result.append(f'<span class="js-{token.lastgroup}">{escape(token[0])}</span>')
        end = token.end()
    result.append(escape(code[end:]))
    return "".join(result)


def render(markdown: str, words: dict[str, str]) -> str:
    """Render the block syntax used by the reference with escaped HTML."""
    lines = markdown.splitlines()
    out = []
    headings = Counter()
    explicit = set(re.findall(ANCHOR, mask_code(markdown, inline=False)))
    method_anchor = ""
    i = 0

    def starts_block(line: str) -> bool:
        return bool(HEADING.match(line) or ANCHOR.fullmatch(line) or
                    line.startswith((FENCE, "|", "- ", "> ")) or line == "---")

    def cells(line: str) -> list[str]:
        return [inline(cell.strip()) for cell in re.split(r"(?<!\\)\|", line.strip("|"))]

    while i < len(lines):
        line = lines[i]
        i += 1
        if not line.strip():
            continue
        if match := ANCHOR.fullmatch(line):
            anchor = escape(match[1], quote=True)
            out.append(f'<a id="{anchor}" class="anchor"></a>')
            method_anchor = anchor if anchor.startswith("api-") else ""
        elif match := HEADING.match(line):
            level, title = len(match[1]), match[2]
            key = slug(title)
            count = headings[key]
            headings[key] += 1
            if count:
                key = f"{key}-{count}"
            identifier = f' id="{escape(key, quote=True)}"' if key not in explicit else ""
            caption = inline(title)
            if level in (3, 4) and method_anchor:
                caption = f'<a class="method-link" href="#{method_anchor}">{caption}</a>'
            method_anchor = ""
            out.append(f'<h{level}{identifier}>{caption}</h{level}>')
        elif line.startswith(FENCE):
            code = []
            while i < len(lines) and lines[i].strip() != FENCE:
                code.append(lines[i])
                i += 1
            if i == len(lines):
                raise ValueError("Unclosed code fence in the scripting reference")
            i += 1
            code_text = "\n".join(code)
            rendered = highlight(code_text) if line[len(FENCE):] in ("javascript", "js", "jscript") else escape(code_text)
            out.append(f'<figure class="code-example"><button type="button" class="copy" hidden>{words["copy"]}</button>'
                       f'<pre><code>{rendered}</code></pre></figure>')
        elif line == "---":
            out.append("<hr>")
        elif line.startswith("|") and i < len(lines) and re.fullmatch(r"[|:\- ]+", lines[i]):
            out.append('<div class="table-wrap"><table><thead><tr>' +
                       "".join(f"<th scope=\"col\">{cell}</th>" for cell in cells(line)) + "</tr></thead><tbody>")
            i += 1
            while i < len(lines) and lines[i].startswith("|"):
                out.append("<tr>" + "".join(f"<td>{cell}</td>" for cell in cells(lines[i])) + "</tr>")
                i += 1
            out.append("</tbody></table></div>")
        elif line.startswith("- "):
            out.append("<ul>")
            while True:
                out.append("<li>" + inline(line[2:]) + "</li>")
                if i == len(lines) or not lines[i].startswith("- "):
                    break
                line = lines[i]
                i += 1
            out.append("</ul>")
        elif line.startswith("> "):
            parts = [line[2:]]
            while i < len(lines) and lines[i].startswith("> "):
                parts.append(lines[i][2:])
                i += 1
            out.append("<blockquote><p>" + inline(" ".join(parts)) + "</p></blockquote>")
        else:
            parts = [line]
            while i < len(lines) and lines[i].strip() and not starts_block(lines[i]):
                parts.append(lines[i])
                i += 1
            out.append("<p>" + inline(" ".join(parts)) + "</p>")
    return "\n".join(out)


def methods(source: str, purpose_label: str = "Назначение:",
            required_fields: tuple[str, ...] = ()) -> dict[str, tuple[str, tuple[int, str], str, str]]:
    positions = list(re.finditer(r'^<a id="api-([a-z0-9]+)"></a>$', mask_code(source, inline=False), re.M))
    result = {}
    for index, anchor in enumerate(positions):
        end = positions[index + 1].start() if index + 1 < len(positions) else len(source)
        section = source[anchor.end():end]
        if boundary := re.search(r"^(?:## |<!-- method-source: )", mask_reference(section), re.M):
            section = section[:boundary.start()]
        signature = SIGNATURE.search(section)
        dispatch = re.search(r"^DISPID \*\*(\d+)\*\*[^\n]*", section, re.M)
        purpose = re.search(r"^\*\*" + re.escape(purpose_label) + r"\*\* (.+)$", section, re.M)
        if not signature or not dispatch or not purpose or anchor[1] in result:
            raise ValueError(f"Incomplete method: {anchor[1]}")
        number = int(dispatch[1])
        version = re.search(r"API (\d+\.\d+\.\d+)", dispatch[0])
        examples = [block[0] for block in JAVASCRIPT.finditer(section)]
        if required_fields:
            fields = re.findall(r"^\*\*(.+?)\*\*(?: |$)", section, re.M)
            if not all(label in fields for label in required_fields) or not examples:
                raise ValueError(f"Incomplete English entry: {anchor[1]}")
            origin = "Classic FBE (2.7.9)" if number <= 25 else (
                "FBE Next, typed COM interface" if number < 100 else f"FBE Next API {version[1]}" if version else "")
            if dispatch[0] != f"DISPID **{number}** · {origin}.":
                raise ValueError(f"Incorrect English method origin: {anchor[1]}")
        if number >= 100 and not version:
            raise ValueError(f"No API version for {anchor[1]}")
        result[anchor[1]] = signature[1], (number, version[1] if version else ""), purpose[1], "\n\n".join(examples)
    return result


def english_edition(source: str, russian: str, api: dict) -> tuple[str, list[tuple[str, str, str]]]:
    # The combined Markdown uses distinct anchors. Offline pages retain the same
    # cross-language method anchors so the language picker can preserve location.
    identifiers = {anchor for anchor in ANCHOR.findall(source) if anchor.startswith("en-")}
    source = ANCHOR.sub(lambda match: f'<a id="{match[1][3:]}"></a>' if match[1] in identifiers else match[0], source)
    source = re.sub(r"\]\(#(en-[\w-]+)\)", lambda match:
                    f"](#{match[1][3:]})" if match[1] in identifiers else match[0], source)
    english_api = methods(source, "Purpose:", ENGLISH_FIELDS)
    if list(english_api) != list(api):
        raise ValueError("English method list or order differs from the canonical reference")
    for key, (signature, metadata, _, _) in english_api.items():
        if (signature, metadata) != api[key][:2]:
            raise ValueError(f"English method signature or version differs: {key}")
    def programs(markdown: str) -> list[str]:
        return [TOKEN.sub(lambda token: " " if token.lastgroup == "comment" else token[0], code)
                for code in JAVASCRIPT.findall(markdown)]
    if programs(source) != programs(russian):
        raise ValueError("Executable examples differ between the Russian and English references")
    return source, [(key, signature.split("(")[0], purpose)
                    for key, (signature, _, purpose, _) in english_api.items()]


def localized_edition(source: str, api: dict, words: dict[str, str]) -> tuple[str, list[tuple[str, str, str]]]:
    """Translated prose shares the canonical method signatures and code."""
    for locale, anchor in (("ru-RU", COMPATIBILITY_ANCHOR), ("en-US", "en-" + COMPATIBILITY_ANCHOR)):
        source = source.replace(f"](#{anchor})", f"](../{locale}/scripting-api.html#{COMPATIBILITY_ANCHOR})")
    for locale, prefix in (("ru-RU", ""), ("en-US", "en-")):
        source = re.sub(rf'\]\(#{prefix}(practical-api-(?:examples|[a-z-]+))\)',
                        rf'](../{locale}/scripting-api.html#\1)', source)
    source = re.sub(rf'<a id="[a-z]{{2}}-[a-z]{{2}}-{COMPATIBILITY_ANCHOR}"></a>',
                    f'<a id="{COMPATIBILITY_ANCHOR}"></a>', source)
    source = re.sub(r'<a id="[a-z]{2}-[a-z]{2}-(batch-(?:script-examples|example-[a-z]+))"></a>',
                    r'<a id="\1"></a>', source)
    source = re.sub(r'<a id="[a-z]{2}-[a-z]{2}-(practical-api-examples)"></a>', r'<a id="\1"></a>', source)
    source = re.sub(r'<a id="[a-z]{2}-[a-z]{2}-legacy-category:([^"]+)"></a>', r'<a id="\1"></a>', source)
    sections = re.split(r"(?m)^(## .+)$", source)
    if len(sections) < 3:
        raise ValueError("Translated categories are missing")
    result = [sections[0]]
    index = []
    seen = set()
    for title, body in zip(sections[1::2], sections[2::2], strict=True):
        result.append(title)
        for line in body.splitlines():
            match = re.fullmatch(r"- \[" + TICK + r"(\w+)" + TICK + r"\]\(#api-(\w+)\) — (.+)", line)
            if not match:
                result.append(line)
                continue
            name, key, description = match.groups()
            signature, (number, version), _, examples = api[key]
            if not description.strip() or key in seen or name != signature.split("(")[0]:
                raise ValueError(f"Incorrect translated method entry: {name}")
            seen.add(key)
            index.append((key, name, description))
            origin = words["classic"] if number <= 25 else words["next_com"] if number <= 35 else f"FBE Next API {version}"
            result.extend([
                f'<a id="api-{key}"></a>',
                f"### {TICK}{signature}{TICK}",
                "",
                f"DISPID {number} · {origin}",
                "",
                description,
                "",
                f"[{words['details']}](../ru-RU/scripting-api.html#api-{key}) · "
                f"[{words['details_en']}](../en-US/scripting-api.html#api-{key})",
                "",
                examples,
                "",
            ])
    missing = api.keys() - seen
    if missing:
        raise ValueError(f"Translated reference omits: {', '.join(sorted(missing))}")
    return "\n".join(result), index


def populate_batch_examples(source: str, russian: str) -> str:
    parts = re.split(BATCH_EXAMPLE_HEADING, russian)
    examples = {}
    for key, body in zip(parts[1::2], parts[2::2], strict=True):
        code = JAVASCRIPT.search(body)
        if not code or key in examples:
            raise ValueError(f"Missing or duplicate batch example: {key}")
        examples[key] = code[0]
    seen = []

    def insert(match: re.Match[str]) -> str:
        key = match[1]
        seen.append(key)
        if key not in examples:
            raise ValueError(f"Unknown batch example: {key}")
        return match[0].removesuffix("<!-- batch-example-code -->") + examples[key]

    result = re.sub(BATCH_EXAMPLE_HEADING + r"\n<!-- batch-example-code -->", insert, source)
    if len(examples) != 6 or seen != list(examples):
        raise ValueError("Compact edition must include the six batch examples in reference order")
    return result


def page(locale: str, source: str, index: list[tuple[str, str, str]], digest: str,
         labels: dict[str, dict], api: dict, categories: dict[str, list[str]]) -> str:
    labels_for_page = labels[locale]
    descriptions = {key: description for key, _, description in index}
    words = {key: escape(value, quote=True) for key, value in labels_for_page.items() if isinstance(value, str)}
    chapters = labels_for_page["sections"]
    topics = labels_for_page["categories"]
    practical = labels_for_page["practical"]

    def format_article(block, key, category, related):
        return article_contract(block, key, api[key][0], category, related, locale, labels_for_page)

    source, examples = organize(source, locale, descriptions, categories, labels_for_page, format_article)
    language_links = "".join(
        f'<li><a hreflang="{other}" lang="{other}" href="../{other}/scripting-api.html">{escape(entry["name"])}</a></li>'
        for other, entry in labels.items() if other != locale)

    def link(key, label):
        return f'<a href="#{key}">{escape(label)}</a>'

    category_nav = []
    methods_index = []
    for key, names in categories.items():
        by_method = "".join(f'<li>{link("api-" + name.lower(), name)}</li>' for name in names)
        category_nav.append(f'<li><details class="category-nav"><summary>{link("category-" + key, topics[key])}'
                            f'</summary><ul>{by_method}</ul></details></li>')
        for name in names:
            method = name.lower()
            methods_index.append(
                f'<li>{link("api-" + method, api[method][0])}<span>{inline(descriptions[method])}</span>'
                f'<span>{escape(topics[key])}</span></li>')
    methods_index.extend(
        f'<li>{link(key, title)}<span>{escape(topic)}</span></li>' for key, title, topic in examples)
    compat = next(match[1] for match in re.finditer(
        rf'(?m)^<a id="{COMPATIBILITY_ANCHOR}"></a>\n+### (.+)$', source))
    sidebar = "".join([
        f'<li>{link("getting-started", chapters["getting-started"])}<ul>',
        *(f'<li>{link(key, labels_for_page[name])}</li>' for key, name in (
            ("first-script", "first_script"), ("script-types", "script_types"), ("reference-conventions", "conventions"))),
        '</ul></li>',
        f'<li>{link("method-reference", chapters["method-reference"])}<ul>{"".join(category_nav)}'
        f'<li>{link("alphabetical-index", chapters["alphabetical-index"])}</li></ul></li>',
        f'<li>{link("practical-examples", chapters["practical-examples"])}<ul>',
        *(f'<li>{link("examples-" + key, title)}</li>' for key, title in practical.items()),
        '</ul></li>',
        f'<li>{link("compatibility", chapters["compatibility"])}<ul>',
        f'<li>{link(COMPATIBILITY_ANCHOR, compat)}</li>',
        f'<li>{link("reference-errors", labels_for_page["errors"])}</li>',
        f'<li>{link("reference-history", labels_for_page["history"])}</li></ul></li>',
    ])
    return f"""<!doctype html>
<!-- Generated from docs/scripting-api.md. Source SHA-256: {digest} -->
<html lang="{locale}">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{words['title']} · FBE Next</title>
<link rel="stylesheet" href="../help-common.css">
<link rel="stylesheet" href="../scripting-api.css">
<script defer src="../scripting-api.js"></script>
</head>
<body data-copied="{words['copied']}" data-copy-failed="{words['failed']}">
<header class="reference-header">
<nav class="topbar"><strong>FictionBook Editor Next</strong>
<details id="language"><summary>{words['language']} · {words['name']}</summary><ul>{language_links}</ul></details>
<a href="../scripting-api.md">{words['source']}</a>
<label id="theme-control" hidden>{words['theme']}
<select id="theme"><option value="">{words['auto']}</option><option value="light">{words['light']}</option><option value="dark">{words['dark']}</option></select></label>
</nav>
<section id="search-panel" aria-label="{words['search']}" hidden>
<label for="query">{words['search']} <kbd aria-hidden="true">Ctrl+K</kbd></label>
<input id="query" type="search" autocomplete="off" aria-keyshortcuts="Control+k">
<div class="search-results" hidden>
<p id="no-results" role="status" hidden>{words['empty']}</p>
<ul id="results" hidden>{"".join(methods_index)}</ul>
</div>
</section>
</header>
<div class="reference">
<aside>
<nav id="reference-nav" aria-label="{words['contents']}"><ul>{sidebar}</ul></nav>
</aside>
<main>
{render(source, words)}
</main>
</div>
<output id="copy-status" role="status"></output>
</body>
</html>
"""


class Navigation(HTMLParser):
    def __init__(self) -> None:
        super().__init__()
        self.ids = Counter()
        self.targets = []

    def handle_starttag(self, tag: str, attrs: list[tuple[str, str | None]]) -> None:
        attributes = dict(attrs)
        if attributes.get("id"):
            self.ids[attributes["id"]] += 1
        target = attributes.get("href") or attributes.get("src")
        if target:
            self.targets.append(target)


def validate_navigation(pages: dict[str, str]) -> None:
    from posixpath import dirname, join, normpath
    navigations = {}
    assets = {"scripting-api.md", "scripting-api.css", "scripting-api.js", "help-common.css",
              BATCH_EXAMPLE, *PRACTICAL_EXAMPLES}
    for path, html in pages.items():
        navigation = Navigation()
        navigation.feed(html)
        duplicate = [anchor for anchor, count in navigation.ids.items() if count > 1]
        if duplicate:
            raise ValueError(f"{path}: duplicate anchors: {', '.join(duplicate)}")
        navigations[path] = navigation
    for path, navigation in navigations.items():
        for target in navigation.targets:
            url = urlsplit(target)
            if url.scheme:
                continue
            destination = normpath(join(dirname(path), url.path)) if url.path else path
            if destination not in navigations and destination not in assets:
                raise ValueError(f"{path}: missing target {target}")
            if url.fragment and (destination not in navigations or
                                 unquote(url.fragment) not in navigations[destination].ids):
                raise ValueError(f"{path}: missing anchor {target}")


def generate(output: Path, check: bool) -> None:
    source = SOURCE.read_bytes()
    text = source.decode("utf-8-sig").replace("\r\n", "\n")
    russian, *editions = EDITION.split(text)
    if len(editions[::2]) != len(set(editions[::2])):
        raise ValueError("Duplicate translation editions")
    translations = dict(zip(editions[::2], editions[1::2], strict=True))
    labels = json.loads((ROOT / "localization/scripting-api-html.json").read_text(encoding="utf-8"))
    regex_labels = json.loads((ROOT / "localization/regex-help-html.json").read_text(encoding="utf-8-sig"))
    menu = json.loads((ROOT / "localization/app-ui/fbe-idr-mainframe-menu.json").read_text(encoding="utf-8-sig"))
    titles = menu["strings"]["fbe.menu.idr_mainframe.help.scripting_api"]["translations"]
    if set(labels) != set(regex_labels) or set(titles) != set(regex_labels):
        raise ValueError("Scripting API locales differ from the regular expression help")
    missing = (set(labels) - {"ru-RU"}) ^ set(translations)
    if missing:
        raise ValueError(f"Unexpected or missing translations: {', '.join(sorted(missing))}")
    for locale, words in labels.items():
        words["title"] = titles[locale].replace("&", "")
    russian = re.sub(r"(?m)^\[English reference\]\(#english-reference\)[^\n]*\n\n", "", russian)
    api = methods(russian)
    categories = json.loads((ROOT / "localization/scripting-api-categories.json").read_text(encoding="utf-8"))
    validate_categories(categories, api)
    for locale, words in labels.items():
        if words["categories"].keys() != categories.keys():
            raise ValueError(f"{locale}: category translations differ from the classification")
    russian_index = [(key, signature.split("(")[0], purpose) for key, (signature, _, purpose, _) in api.items()]
    digest = hashlib.sha256(text.encode("utf-8")).hexdigest()
    example_sources = {name: (SOURCE.parent / name).read_bytes() for name in (BATCH_EXAMPLE, *PRACTICAL_EXAMPLES)}

    def include_examples(markdown: str) -> str:
        seen = []

        def inline_source(match: re.Match[str]) -> str:
            name = match[1]
            if name not in PRACTICAL_EXAMPLES:
                raise ValueError(f"Unknown practical example: {name}")
            seen.append(name)
            code = example_sources[name].decode("utf-8-sig").replace("\r\n", "\n").rstrip("\n")
            return f"{FENCE}javascript\n{code}\n{FENCE}"

        result = re.sub(r"(?m)^<!-- example-source: ([^ ]+) -->$", inline_source, markdown)
        if sorted(seen) != sorted(PRACTICAL_EXAMPLES):
            raise ValueError("Full edition must include each practical example once")
        return result

    pages = {"ru-RU/scripting-api.html": page("ru-RU", include_examples(russian), russian_index, digest, labels, api, categories)}
    for locale, translation in translations.items():
        if locale == "en-US":
            localized, index = english_edition(translation.strip(), russian, api)
            localized = include_examples(localized)
        else:
            localized, index = localized_edition(translation.strip(), api, labels[locale])
            localized = populate_batch_examples(localized, russian)
        pages[f"{locale}/scripting-api.html"] = page(locale, localized, index, digest, labels, api, categories)
    validate_navigation(pages)
    expected = {path: html.encode("utf-8") for path, html in pages.items()}
    for name in ("scripting-api.css", "scripting-api.js", "help-common.css"):
        expected[name] = (ROOT / "runtime/Help" / name).read_bytes()
    expected["scripting-api.md"] = source
    expected.update(example_sources)
    for name, data in expected.items():
        path = output / name
        if path.is_file() and path.read_bytes() == data:
            continue
        if check:
            raise ValueError(f"Missing or stale scripting API help: {path}")
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    print(f"Scripting API help: {len(api)} methods in {len(pages)} editions ({output})")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output-dir", required=True, type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        generate(args.output_dir, args.check)
    except (OSError, ValueError, KeyError) as error:
        parser.exit(1, f"{error}\n")
