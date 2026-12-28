"""Verify ExportPDF print presets and profile precedence through the CLI."""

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
POINTS_PER_MM = 72 / 25.4


def fixture(source):
    root = Path(__file__).resolve().parents[3]
    book = etree.parse(root / "tools/tests/fb2-validate-valid-smoke.fb2")
    section = book.find(f"./{FB}body/{FB}section")
    section.find(f"./{FB}title/{FB}p").text = "Глава книги"
    section.find(FB + "p").text = "Абзац для проверки отступа."
    etree.SubElement(section, FB + "image", {XLINK + "href": "#sample"})
    buffer = BytesIO()
    Image.new("RGB", (1400, 700), (180, 34, 24)).save(buffer, format="PNG")
    binary = etree.SubElement(book.getroot(), FB + "binary", id="sample", attrib={"content-type": "image/png"})
    binary.text = base64.b64encode(buffer.getvalue()).decode("ascii")
    etree.XMLSchema(etree.parse(root / "runtime/FictionBook.xsd")).assertValid(book)
    book.write(source, encoding="utf-8", xml_declaration=True)


def verify(pdf, dimensions, indent_origin, grayscale):
    with pymupdf.open(pdf) as book:
        contents, body = book
        assert all(abs(actual - expected * POINTS_PER_MM) < 0.1
                   for actual, expected in zip((body.rect.width, body.rect.height), dimensions))
        assert book.get_toc() == [[1, "Глава книги", 2]]
        expected_link, = contents.get_links()
        assert expected_link["kind"] == pymupdf.LINK_GOTO and expected_link["page"] == 1
        assert any(word[4] == "2" and word[3] > body.rect.height - 18 * POINTS_PER_MM
                   for word in body.get_text("words"))
        start, = [word for word in body.get_text("words") if word[4] == "Абзац"]
        assert abs(start[0] - indent_origin * POINTS_PER_MM) < 0.1, start
        illustration, = body.get_image_info()
        rect = pymupdf.Rect(illustration["bbox"])
        center = pymupdf.Point((rect.x0 + rect.x1) / 2, (rect.y0 + rect.y1) / 2)
        patch = body.get_pixmap(clip=pymupdf.Rect(center.x - 1, center.y - 1, center.x + 1, center.y + 1))
        pixel = patch.pixel(patch.width // 2, patch.height // 2)
        assert (max(pixel) - min(pixel) < 3) == grayscale, pixel
        return {"paper_mm": dimensions, "body_x_pt": start[0], "color_sample": pixel}


def main(cli, output):
    output.mkdir(parents=True)
    source = output / "presets.fb2"
    fixture(source)

    def command(pdf):
        return [cli, "export", source, "--format", "pdf", "--output-file", pdf, "--no-report"]

    results = {}
    cases = {
        "book-a5": ((148, 210), 20, False),
        "office-a4": ((210, 297), 18, False),
        "book-6x9": ((152.4, 228.6), 20, False),
        "economy-gray": ((210, 297), 18, True),
    }
    for preset, expected in cases.items():
        pdf = output / f"{preset}.pdf"
        subprocess.run(command(pdf) + ["--set", f"export-pdf.PrintPreset={preset}"],
                       check=True, timeout=30, cwd=output)
        results[preset] = verify(pdf, *expected)
    profile = output / "precedence.json"
    profile.write_text(json.dumps({"schemaVersion": 1, "converters": {"export-pdf": {
        "PagePreset": "b5", "PrintPreset": "economy-gray",
    }}}), encoding="utf-8")
    pdf = output / "overridden.pdf"
    subprocess.run(command(pdf) + ["--profile", profile, "--set", "export-pdf.PagePreset=a6",
                                   "--set", "export-pdf.ImageGrayscale=0"], check=True, timeout=30, cwd=output)
    results["overridden"] = verify(pdf, (105, 148), 18, False)
    saved = pdf.read_bytes()
    failure = subprocess.run(command(pdf) + ["--overwrite", "--set", "export-pdf.PrintPreset=unknown"],
                             capture_output=True, timeout=30, cwd=output)
    assert failure.returncode == 5 and b"invalid" in failure.stderr.lower(), failure
    assert pdf.read_bytes() == saved
    (output / "observations.json").write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")
    print("Four presets, image color mode, and profile overrides passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    options = parser.parse_args()
    main(options.cli.resolve(strict=True), options.output.resolve())
