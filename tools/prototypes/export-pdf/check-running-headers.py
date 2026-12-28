"""Verify physical-page running headers and printed numbers in ExportPDF."""

import argparse
import base64
from io import BytesIO
import json
from pathlib import Path
import subprocess

from lxml import etree
from PIL import Image
import pymupdf


FB = "{http://www.gribuser.ru/xml/fictionbook/2.0}"
XLINK = "{http://www.w3.org/1999/xlink}"
PAGE_START = 23
TOP_MARGIN = 18 * 72 / 25.4
LONG_TITLE = "Длинная глава " + "слово\u0301 " * 55 + "конец заголовка"


def fixture(source):
    root = Path(__file__).resolve().parents[3]
    book = etree.parse(root / "tools/tests/fb2-validate-valid-smoke.fb2")
    title_info = book.find(f"./{FB}description/{FB}title-info")
    title_info.find(FB + "book-title").text = "Речная книга"
    author = title_info.find(FB + "author")
    author.clear()
    etree.SubElement(author, FB + "first-name").text = "Анна"
    etree.SubElement(author, FB + "last-name").text = "Иванова"
    cover = etree.Element(FB + "coverpage")
    etree.SubElement(cover, FB + "image", {XLINK + "href": "#cover"})
    title_info.insert(title_info.index(title_info.find(FB + "lang")), cover)
    body = book.find(FB + "body")
    first = body.find(FB + "section")
    first.find(f"./{FB}title/{FB}p").text = "Первая глава"
    first.find(FB + "p").text = "Короткий текст первой главы."
    second = etree.SubElement(body, FB + "section")
    etree.SubElement(etree.SubElement(second, FB + "title"), FB + "p").text = LONG_TITLE
    for index in range(1, 66):
        etree.SubElement(second, FB + "p").text = f"Абзац {index:02}. " + "Текст второй главы. " * 9
    binary = etree.SubElement(book.getroot(), FB + "binary", id="cover", attrib={"content-type": "image/png"})
    pixels = BytesIO()
    Image.new("RGB", (900, 450), (202, 26, 38)).save(pixels, format="PNG")
    binary.text = base64.b64encode(pixels.getvalue()).decode("ascii")
    etree.XMLSchema(etree.parse(root / "runtime/FictionBook.xsd")).assertValid(book)
    book.write(source, encoding="utf-8", xml_declaration=True)


def settings(cli, source, pdf, show_openings, margin=18, odd=None):
    command = [cli, "export", source, "--format", "pdf", "--output-file", pdf, "--no-report"]
    values = {
        "PagePreset": "a5", "IncludeCover": 1, "IncludeTitlePage": 1, "IncludeToc": 1,
        "IncludePageNumbers": 1, "PageNumberStart": PAGE_START, "PageNumberPosition": "top-center",
        "ChapterBreak": "recto", "TopMarginMm": margin,
        "EvenPageHeader": "ЛЕВО {author} · {page}", "OddPageHeader": odd or "ПРАВО {title} · {chapter}",
        "HeaderOnChapterStart": int(show_openings),
    }
    for name, value in values.items():
        command.extend(["--set", f"export-pdf.{name}={value}"])
    return command


def verify(pdf, show_openings):
    with pymupdf.open(pdf) as book:
        first, second = [entry[2] - 1 for entry in book.get_toc()]
        assert first % 2 == second % 2 == 0 and second > first + 1 and len(book) > second + 3
        headings, blank, folios = {}, [], {}
        for index, page in enumerate(book):
            spans = [span for block in page.get_text("dict")["blocks"] if block["type"] == 0
                     for line in block["lines"] for span in line["spans"]]
            head = [span for span in spans if span["text"].startswith(("ЛЕВО", "ПРАВО"))]
            number = [span for span in spans
                      if span["text"].strip() == str(PAGE_START + index - 2) and span["bbox"][3] < TOP_MARGIN]
            blank_body_page = index >= 2 and not page.get_text().strip()
            if blank_body_page:
                blank.append(index)
            if index < first or blank_body_page or (index in (first, second) and not show_openings):
                assert not head, (index, head)
            else:
                header, = head
                folio, = number
                expected = "ЛЕВО Анна Иванова · " if index % 2 else "ПРАВО Речная книга · "
                assert header["text"].startswith(expected), (index, header)
                assert header["bbox"][3] < folio["bbox"][1] < folio["bbox"][3] < TOP_MARGIN
                if index % 2:
                    assert header["text"].endswith(str(PAGE_START + index - 2)), (index, header)
                elif index >= second:
                    assert "Длинная глава" in header["text"] and header["text"].endswith("…"), header
                else:
                    assert header["text"].endswith("Первая глава")
                headings[index] = header["text"]
            if index >= 2 and not blank_body_page:
                folio, = number
                folios[index] = folio["text"]
            else:
                assert not number, (index, number)
        assert headings and blank
        return {"physical_chapter_pages": [first + 1, second + 1],
                "physical_blank_pages": [index + 1 for index in blank], "headings": headings, "printed_numbers": folios}


def main(cli, output):
    output.mkdir(parents=True)
    source = output / "headers.fb2"
    fixture(source)
    results = {}
    for show, name in ((False, "chapter-hidden"), (True, "chapter-visible")):
        pdf = output / (name + ".pdf")
        subprocess.run(settings(cli, source, pdf, show), cwd=output, check=True, timeout=30)
        results[name] = verify(pdf, show)
    original = pdf.read_bytes()
    for command, diagnostic in (
        (settings(cli, source, pdf, True, margin=8), b"too small for the running header"),
        (settings(cli, source, pdf, True, odd="{unknown}"), b"invalid"),
    ):
        failed = subprocess.run(command + ["--overwrite"], capture_output=True, timeout=30, cwd=output)
        assert failed.returncode != 0 and diagnostic in failed.stderr.lower(), failed
        assert pdf.read_bytes() == original
    (output / "geometry.json").write_text(json.dumps(results, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print("Physical-page templates, chapter openings, blank pages, ellipsis and top-margin checks passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    options = parser.parse_args()
    main(options.cli.resolve(strict=True), options.output.resolve())
