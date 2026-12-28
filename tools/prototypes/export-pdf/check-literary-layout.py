"""Verify the geometry and extractable text of FB2 literary blocks in PDF."""

import argparse
import json
from pathlib import Path
import subprocess

from lxml import etree
import pymupdf


FB = "{http://www.gribuser.ru/xml/fictionbook/2.0}"
XLINK = "{http://www.w3.org/1999/xlink}"
VERSE = "Начало длинной строки. " + "Слова ложатся в тетрадь и продолжают строку. " * 4


def fixture(source):
    root = Path(__file__).resolve().parents[3]
    book = etree.parse(root / "tools/tests/fb2-validate-valid-smoke.fb2")
    section = book.find(f"./{FB}body/{FB}section")
    paragraph = section.find(FB + "p")
    paragraph.text = "Обычный текст."
    epigraph = etree.Element(FB + "epigraph")
    section.insert(1, epigraph)
    etree.SubElement(epigraph, FB + "p").text = "Текст эпиграфа."
    etree.SubElement(epigraph, FB + "text-author").text = "Автор эпиграфа"
    quote = etree.SubElement(section, FB + "cite", id="quote")
    paragraph = etree.SubElement(quote, FB + "p")
    etree.SubElement(paragraph, FB + "a", {XLINK + "href": "https://example.test/quote"}).text = "Цитата со ссылкой."
    etree.SubElement(quote, FB + "text-author").text = "Автор цитаты"
    poem = etree.SubElement(section, FB + "poem")
    etree.SubElement(etree.SubElement(poem, FB + "title"), FB + "p").text = "Стихотворение"
    stanza = etree.SubElement(poem, FB + "stanza")
    etree.SubElement(stanza, FB + "v").text = VERSE
    etree.SubElement(stanza, FB + "v").text = "Вторая строка строфы."
    stanza = etree.SubElement(poem, FB + "stanza")
    etree.SubElement(stanza, FB + "v").text = "Начало второй строфы."
    etree.SubElement(stanza, FB + "v").text = "Ещё одна строка."
    etree.SubElement(poem, FB + "text-author").text = "Автор стихотворения"
    paragraph = etree.SubElement(section, FB + "p")
    etree.SubElement(paragraph, FB + "a", {XLINK + "href": "#quote"}).text = "Назад к цитате."
    schema = etree.XMLSchema(etree.parse(root / "runtime/FictionBook.xsd"))
    schema.assertValid(book)
    book.write(source, encoding="utf-8", xml_declaration=True)


def verify(pdf):
    with pymupdf.open(pdf) as book:
        page, = book
        assert book.get_toc() == [[1, "Smoke", 1]]
        spans = [span for block in page.get_text("dict")["blocks"] if block["type"] == 0
                 for line in block["lines"] for span in line["spans"]]
        text = " ".join(page.get_text().split())
        assert " ".join(VERSE.split()) in text
        by_text = {span["text"].strip(): span for span in spans}
        body = by_text["Обычный текст."]
        epigraph = by_text["Текст эпиграфа."]
        quote = by_text["Цитата со ссылкой."]
        second = by_text["Вторая строка строфы."]
        next_stanza = by_text["Начало второй строфы."]
        following = by_text["Ещё одна строка."]
        first = next(span for span in spans if span["text"].startswith("Начало длинной строки."))
        start = spans.index(first)
        end = spans.index(second)
        assert end > start + 1 and abs(first["origin"][0] - second["origin"][0]) < 0.1
        assert all(abs(span["origin"][0] - first["origin"][0] - 8) < 0.1 for span in spans[start + 1:end])
        assert abs(epigraph["origin"][0] - body["origin"][0] - 30) < 0.1
        assert abs(quote["origin"][0] - body["origin"][0] - 12) < 0.1
        assert epigraph["flags"] & 2 and quote["flags"] & 2
        for author in ("Автор эпиграфа", "Автор цитаты", "Автор стихотворения"):
            assert by_text[author]["origin"][0] > page.rect.width / 2
        stanza_gap = next_stanza["origin"][1] - second["origin"][1]
        ordinary_gap = following["origin"][1] - next_stanza["origin"][1]
        assert stanza_gap > ordinary_gap + 4
        external, = [link for link in page.get_links() if link["kind"] == pymupdf.LINK_URI]
        assert external["uri"] == "https://example.test/quote"
        assert abs(external["from"].x0 - quote["origin"][0]) < 1.1
        internal, = [link for link in page.get_links() if link["kind"] == pymupdf.LINK_GOTO]
        assert abs(internal["to"].x - quote["origin"][0]) < 0.1
        return {"body_x": body["origin"][0], "quote_x": quote["origin"][0],
                "epigraph_x": epigraph["origin"][0], "verse_x": first["origin"][0],
                "verse_continuation_x": spans[start + 1]["origin"][0], "stanza_gap": stanza_gap,
                "external_link_x": external["from"].x0, "internal_link_destination_x": internal["to"].x}


def verify_font_styles(cli, output, source):
    root = Path(__file__).resolve().parents[3]
    book = etree.parse(source)
    paragraph = book.find(f"./{FB}body/{FB}section/{FB}p")
    etree.SubElement(paragraph, FB + "a", {XLINK + "href": "#note1", "type": "note"}).text = "[1]"
    notes = etree.SubElement(book.getroot(), FB + "body", name="notes")
    note = etree.SubElement(notes, FB + "section", id="note1")
    etree.SubElement(note, FB + "p").text = "Текст сноски."
    schema = etree.XMLSchema(etree.parse(root / "runtime/FictionBook.xsd"))
    schema.assertValid(book)
    styled = output / "font-styles.fb2"
    pdf = output / "font-styles.pdf"
    book.write(styled, encoding="utf-8", xml_declaration=True)
    settings = {
        "PagePreset": "a5", "NotesMode": "footnotes", "BodyFontFamily": "Arial", "BodyFontPt": 10,
        "HeadingFontFamily": "Georgia", "HeadingFontPt": 17,
        "QuoteFontFamily": "Times New Roman", "QuoteFontPt": 12.5,
        "FootnoteFontFamily": "Courier New", "FootnoteFontPt": 8,
    }
    arguments = [cli, "export", styled, "--format", "pdf", "--output-file", pdf, "--no-report"]
    for key, value in settings.items():
        arguments += ["--set", f"export-pdf.{key}={value}"]
    subprocess.run(arguments, check=True, timeout=30, cwd=output)
    expected = {
        "Smoke": ("Georgia", 17), "Текст эпиграфа.": ("TimesNewRoman", 12.5),
        "Цитата со ссылкой.": ("TimesNewRoman", 12.5),
        "Обычный текст.": ("Arial", 10), "Текст сноски.": ("CourierNew", 8),
    }
    matches = {}
    with pymupdf.open(pdf) as document:
        for page in document:
            for block in page.get_text("dict")["blocks"]:
                for line in block.get("lines", []):
                    for span in line["spans"]:
                        for label in expected:
                            if label in span["text"]:
                                matches[label] = span
    for label, (family, size) in expected.items():
        span = matches[label]
        assert family in span["font"].replace(" ", ""), (label, span)
        assert abs(span["size"] - size) < 0.05, (label, span)
    before = pdf.read_bytes()
    missing = ["export-pdf.HeadingFontFamily=FBE Missing Test Face"
               if item == "export-pdf.HeadingFontFamily=Georgia" else item for item in arguments]
    failed = subprocess.run(missing + ["--overwrite"],
                            capture_output=True, timeout=30, cwd=output)
    assert failed.returncode == 5 and b"font or glyph" in failed.stderr.lower(), failed
    assert pdf.read_bytes() == before
    return {label: {"font": span["font"], "size": span["size"]} for label, span in matches.items()}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--check-font-styles", action="store_true")
    options = parser.parse_args()
    cli, output = options.cli.resolve(strict=True), options.output.resolve()
    output.mkdir(parents=True)
    source, pdf = output / "literary.fb2", output / "literary.pdf"
    fixture(source)
    subprocess.run([cli, "export", source, "--format", "pdf", "--output-file", pdf, "--no-report",
                    "--set", "export-pdf.PagePreset=a5"], check=True, timeout=30, cwd=output)
    result = verify(pdf)
    if options.check_font_styles:
        result["font_styles"] = verify_font_styles(cli, output, source)
    summary = json.dumps(result, indent=2, ensure_ascii=False)
    (output / "geometry.json").write_text(summary + "\n", encoding="utf-8")
    print(summary)
