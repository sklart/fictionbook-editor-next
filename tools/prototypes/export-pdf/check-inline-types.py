"""Verify text extraction and geometry for FB2 indices and strikeout in a PDF."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import subprocess

from lxml import etree
import pymupdf


FB = "{http://www.gribuser.ru/xml/fictionbook/2.0}"
STRIKE_TEXT = "Перечёркнутая строка переносится через несколько строк. " * 4


def fixture(source):
    root = Path(__file__).resolve().parents[3]
    book = etree.parse(root / "tools/tests/fb2-validate-valid-smoke.fb2")
    section = book.find(f"./{FB}body/{FB}section")
    paragraph = section.find(FB + "p")
    paragraph.text = "Base "
    etree.SubElement(paragraph, FB + "sup").text = "SUP"
    etree.SubElement(paragraph, FB + "sub").text = "SUB"
    etree.SubElement(paragraph, FB + "strong").text = " Bold "
    etree.SubElement(paragraph, FB + "code").text = "Wi  m0"
    strike = etree.SubElement(etree.SubElement(section, FB + "p"), FB + "strikethrough")
    strike.text = STRIKE_TEXT
    schema = etree.XMLSchema(etree.parse(root / "runtime/FictionBook.xsd"))
    schema.assertValid(book)
    book.write(source, encoding="utf-8", xml_declaration=True)


def verify(pdf):
    with pymupdf.open(pdf) as book:
        page, = book
        spans = [span for block in page.get_text("dict")["blocks"] if block["type"] == 0
                 for line in block["lines"] for span in line["spans"]]
        text = "".join(span["text"] for span in spans)
        expected = "Smoke Base SUPSUB Bold Wi  m0 " + STRIKE_TEXT
        assert "".join(text.split()) == "".join(expected.split()), repr(text)
        base, = [span for span in spans if span["text"].strip() == "Base"]
        sup, = [span for span in spans if span["text"].strip() == "SUP"]
        sub, = [span for span in spans if span["text"].strip() == "SUB"]
        assert abs(sup["size"] / base["size"] - 0.72) < 0.01
        assert abs(sub["size"] / base["size"] - 0.72) < 0.01
        assert sup["origin"][1] < base["origin"][1] < sub["origin"][1]
        assert sup["origin"][0] < sub["origin"][0]
        code, = [span for span in spans if span["text"] == "Wi  m0"]
        assert abs(code["size"] - 9.5) < 0.01 and "Courier" in code["font"], code
        code_chars, = [span["chars"] for block in page.get_text("rawdict")["blocks"] if block["type"] == 0
                       for line in block["lines"] for span in line["spans"] if "Courier" in span["font"]]
        advances = [b["origin"][0] - a["origin"][0] for a, b in zip(code_chars, code_chars[1:])]
        assert max(advances) - min(advances) < 0.01
        strikes = [path["rect"] for path in page.get_drawings()
                   if path["fill"] == (0.0, 0.0, 0.0) and path["rect"].height < 2]
        assert len({round(line.y0, 2) for line in strikes}) >= 2
        struck = [span for span in spans if "Перечёркнутая" in span["text"]]
        assert struck and all(any(span["bbox"][1] < line.y0 < span["origin"][1] and
                       line.x0 <= span["bbox"][0] + 0.1 and line.x1 > span["bbox"][0]
                       for line in strikes) for span in struck)
        return {"baseline": base["origin"][1], "superscript": sup["origin"][1],
                "subscript": sub["origin"][1], "code_font": code["font"], "code_advances": advances,
                "strikes": [list(line) for line in strikes]}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    options = parser.parse_args()
    cli, output = options.cli.resolve(strict=True), options.output.resolve()
    output.mkdir(parents=True)
    source, pdf = output / "inline.fb2", output / "inline.pdf"
    fixture(source)
    common = [cli, "export", source, "--format", "pdf", "--output-file", pdf, "--no-report",
              "--set", "export-pdf.PagePreset=a5", "--set", "export-pdf.CodeFontPt=9.5"]
    subprocess.run(common + ["--set", "export-pdf.CodeFontFamily=Courier New"], check=True, timeout=30, cwd=output)
    summary = json.dumps(verify(pdf), indent=2)
    previous = sha256(pdf.read_bytes()).digest()
    failure = subprocess.run(common + ["--overwrite", "--set", "export-pdf.CodeFontFamily=Segoe UI"],
                             timeout=30, cwd=output, capture_output=True)
    assert failure.returncode == 5 and sha256(pdf.read_bytes()).digest() == previous
    assert b"Select an installed monospaced font." in failure.stderr, failure.stderr
    (output / "geometry.json").write_text(summary + "\n", encoding="utf-8")
    print(summary)
