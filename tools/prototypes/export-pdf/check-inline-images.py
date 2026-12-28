"""Verify that inline images are placed and linked among searchable PDF glyphs."""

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
ADDRESS = "https://example.test/inline"
WRAP_IMAGES = 24


def picture(parent, alt=None):
    node = etree.SubElement(parent, FB + "image", {XLINK + "href": "#icon"})
    if alt:
        node.set("alt", alt)
    return node


def fixture(source):
    root = Path(__file__).resolve().parents[3]
    book = etree.parse(root / "tools/tests/fb2-validate-valid-smoke.fb2")
    section = book.find(f"./{FB}body/{FB}section")
    title = section.find(f"./{FB}title/{FB}p")
    title.text = "Название "
    picture(title, "значок").tail = " главы"
    paragraph = section.find(FB + "p")
    paragraph.text = "До изображения "
    link = etree.SubElement(paragraph, FB + "a", {XLINK + "href": ADDRESS})
    picture(link)
    link.tail = " после изображения"
    wrapping = etree.SubElement(section, FB + "p")
    wrapping.text = "Начало серии "
    for _ in range(WRAP_IMAGES):
        picture(wrapping).tail = " "
    wrapping[-1].tail = " конец серии"
    row = etree.SubElement(etree.SubElement(section, FB + "table"), FB + "tr")
    cell = etree.SubElement(row, FB + "td", align="center")
    cell.text = "Ячейка "
    picture(cell).tail = " таблицы"
    buffer = BytesIO()
    Image.new("RGBA", (240, 120), (196, 50, 25, 175)).save(buffer, format="PNG")
    binary = etree.SubElement(book.getroot(), FB + "binary", id="icon", attrib={"content-type": "image/png"})
    binary.text = base64.b64encode(buffer.getvalue()).decode("ascii")
    etree.XMLSchema(etree.parse(root / "runtime/FictionBook.xsd")).assertValid(book)
    book.write(source, encoding="utf-8", xml_declaration=True)
    return book


def verify(pdf):
    with pymupdf.open(pdf) as book:
        page, = book
        assert book.get_toc() == [[1, "Название значок главы", 1]], book.get_toc()
        flags = pymupdf.TEXTFLAGS_DICT & ~pymupdf.TEXT_PRESERVE_IMAGES
        spans = [span for block in page.get_text("dict", flags=flags)["blocks"]
                 for line in block["lines"] for span in line["spans"]]
        assert "￼" not in page.get_text()
        images = [pymupdf.Rect(image["bbox"]) for image in page.get_image_info()]
        assert len(images) == WRAP_IMAGES + 3, images
        assert all(page.rect.contains(image) and abs(image.width / image.height - 2) < 0.02 for image in images)
        link, = [link for link in page.get_links() if link["kind"] == pymupdf.LINK_URI]
        assert link["uri"] == ADDRESS
        candidates = [image for image in images if (link["from"] & image).get_area() > image.get_area() * 0.9]
        linked, = candidates

        def verify_surrounding(left, right, image):
            before, = [span for span in spans if left in span["text"]]
            after, = [span for span in spans if right in span["text"]]
            assert before["bbox"][2] <= image.x0 + 0.2 and after["bbox"][0] >= image.x1 - 0.2
            assert abs(before["origin"][1] - image.y1) < 0.2 and abs(after["origin"][1] - image.y1) < 0.2

        verify_surrounding("До изображения", "после изображения", linked)
        table = max(images, key=lambda image: image.y0)
        verify_surrounding("Ячейка", "таблицы", table)
        rows = {round(image.y0, 1) for image in images if linked.y0 < image.y0 < table.y0}
        assert len(rows) > 1, rows
        assert "Начало серии" in page.get_text() and "конец серии" in page.get_text()
        return {"images": len(images), "wrapping_rows": len(rows), "linked_bbox": list(linked),
                "table_bbox": list(table), "outline": book.get_toc()}


def main(cli, output):
    output.mkdir(parents=True)
    source, pdf = output / "inline-images.fb2", output / "inline-images.pdf"
    book = fixture(source)
    command = [cli, "export", source, "--format", "pdf", "--output-file", pdf, "--no-report",
               "--set", "export-pdf.PagePreset=a5", "--set", "export-pdf.ParagraphIndentMm=6"]
    subprocess.run(command, check=True, timeout=30, cwd=output)
    evidence = verify(pdf)
    original = pdf.read_bytes()
    book.getroot().remove(book.find(FB + "binary"))
    book.write(source, encoding="utf-8", xml_declaration=True)
    try:
        failed = subprocess.run(command + ["--overwrite"], capture_output=True, timeout=30, cwd=output)
        assert failed.returncode == 5 and b"does not reference a unique embedded" in failed.stderr, failed
        assert pdf.read_bytes() == original
    finally:
        fixture(source)
    (output / "geometry.json").write_text(json.dumps(evidence, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"{evidence['images']} placements across {evidence['wrapping_rows']} series rows; linked and cell images verified")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    options = parser.parse_args()
    main(options.cli.resolve(strict=True), options.output.resolve())
