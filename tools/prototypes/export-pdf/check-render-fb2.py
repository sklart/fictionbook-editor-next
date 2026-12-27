"""Verify that the native exporter writes the supplied FB2 as readable PDF."""

import argparse
from base64 import b64encode
from io import BytesIO
from pathlib import Path
import subprocess
import unicodedata

import pikepdf
import pymupdf
from PIL import Image, ImageChops


FIXTURE = """<?xml version="1.0" encoding="UTF-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0">
<description><title-info><genre>nonf_publicism</genre><author><nickname>Fixture</nickname></author>
<book-title>Текст для печати</book-title><lang>ru</lang></title-info>
<document-info><author><nickname>Fixture</nickname></author><date>2026-01-01</date>
<id>print-fixture</id><version>1.0</version></document-info></description>
<body>
<section id="first"><title><p>Первая глава</p></title>
<p>Точный <strong>жирный</strong> и <emphasis>курсивный</emphasis> текст. Ёж, їжак, ґанок.</p>
<p>Łódź, příliš, café и café. Дополнительная плоскость: 𝐀.</p>
<p>Арабский образец: العربية.</p>
<poem><stanza><v>Строка первая</v><v>Строка вторая</v></stanza></poem>
</section>
<section id="second"><title><p>Вторая глава</p></title>
<p>Последний абзац. Он появляется на нечётной физической странице.</p>
</section>
</body>
</FictionBook>
"""

def verify_graphics(driver, output):
    directory = output / "preview-graphics"
    directory.mkdir()
    source = directory / "graphics.fb2"
    pdf = directory / "graphics.pdf"
    image = BytesIO()
    color = (210, 70, 45)
    Image.new("RGB", (96, 48), color).save(image, format="PNG")
    book = FIXTURE.replace("<FictionBook ", '<FictionBook xmlns:l="http://www.w3.org/1999/xlink" ')
    book = book.replace("<poem>", '<image l:href="#picture"/><table><tr><td>Ячейка</td>'
                        '<td><a l:href="#second">Переход</a></td></tr></table><poem>')
    book = book.replace("</FictionBook>", '<binary id="picture" content-type="image/png">' +
                        b64encode(image.getvalue()).decode("ascii") + "</binary></FictionBook>")
    source.write_text(book, encoding="utf-8")
    result = subprocess.run([driver, source, pdf, "--preview"], capture_output=True, timeout=30)
    if result.returncode:
        raise RuntimeError(f"graphics preview exit {result.returncode}: {result.stderr.decode('utf-8')}")
    preview = Image.open(directory / "preview-1.bmp").convert("RGB")
    with pymupdf.open(pdf) as doc:
        page = doc[0]
        [picture] = page.get_image_info()
        box = pymupdf.Rect(picture["bbox"])
        center = (round(box.x0 + box.x1), round(box.y0 + box.y1))
        assert preview.getpixel(center) == color
        cells = [path["rect"] for path in page.get_drawings()
                 if any(item[0] == "re" for item in path["items"])]
        assert len(cells) == 2
        for cell in cells:
            x = round(cell.x0 + cell.x1)
            y = round(cell.y1 * 2)
            assert min(preview.getpixel((x, row))[0] for row in range(y - 1, y + 2)) < 180
        [link] = page.get_links()
        assert link["page"] == 2


def verify(driver, output):
    source = output / "native-source.fb2"
    pdf = output / "native-source.pdf"
    source.write_text(FIXTURE, encoding="utf-8")
    stable_source = source.read_bytes()
    result = subprocess.run([driver, source, pdf, "--preview"], capture_output=True, timeout=30)
    if result.returncode:
        raise RuntimeError(f"exporter exit {result.returncode}: {result.stderr.decode('utf-8')}")
    assert source.read_bytes() == stable_source
    with pikepdf.open(pdf, attempt_recovery=False) as doc:
        assert doc.pdf_version == "1.7" and not doc.check_pdf_syntax()
        assert len(doc.pages) == 3
        assert str(doc.docinfo["/Title"]) == "Текст для печати"
        for page in (doc.pages[0], doc.pages[2]):
            assert abs(float(page.MediaBox[2]) - 148 * 72 / 25.4) < 0.1
            assert abs(float(page.MediaBox[3]) - 210 * 72 / 25.4) < 0.1
            for font in page.Resources.Font.values():
                assert font.ToUnicode.read_bytes()
                face = font.DescendantFonts[0] if "/DescendantFonts" in font else font
                assert face.FontDescriptor.FontFile2.read_bytes()
    with pymupdf.open(pdf) as doc:
        assert [row[1:] for row in doc.get_toc()] == [["Первая глава", 1], ["Вторая глава", 3]]
        first = unicodedata.normalize("NFC", " ".join(doc[0].get_text().split()))
        assert "Точный жирный и курсивный текст. Ёж, їжак, ґанок." in first, first
        assert "Łódź, příliš, café и café." in first and "𝐀." in first, first
        assert "العربية" in first, first
        assert "Строка первая Строка вторая" in first, first
        assert not doc[1].get_text().strip()
        assert "Последний абзац." in doc[2].get_text()
        for i, page in enumerate(doc):
            preview = Image.open(output / f"preview-{i + 1}.bmp").convert("L")
            raster = page.get_pixmap(matrix=pymupdf.Matrix(2, 2), colorspace=pymupdf.csGRAY)
            printed = Image.frombytes("L", (raster.width, raster.height), raster.samples)
            assert preview.size == printed.size
            preview_bounds = ImageChops.invert(preview).point(lambda value: 255 if value > 100 else 0).getbbox()
            printed_bounds = ImageChops.invert(printed).point(lambda value: 255 if value > 100 else 0).getbbox()
            if i == 1:
                assert preview_bounds is None and printed_bounds is None
            else:
                assert preview_bounds and printed_bounds
                assert all(abs(a - b) <= 5 for a, b in zip(preview_bounds, printed_bounds))
        guides = Image.open(output / "preview-guides.bmp").convert("RGB")
        blank = Image.open(output / "preview-2.bmp").convert("RGB")
        bounds = ImageChops.difference(guides, blank).getbbox()
        assert bounds and abs(bounds[1] - 18 * 72 / 25.4 * 2) <= 2
        assert abs(bounds[0] - 15 * 72 / 25.4 * 2) <= 2
        doc[0].get_pixmap(matrix=pymupdf.Matrix(1.6, 1.6), alpha=False).save(output / "native-source-1.png")
        doc[2].get_pixmap(matrix=pymupdf.Matrix(1.6, 1.6), alpha=False).save(output / "native-source-3.png")

    previous = pdf.read_bytes()
    result = subprocess.run([driver, source, pdf, "--cancel"], capture_output=True, timeout=30)
    assert result.returncode == 8 and pdf.read_bytes() == previous
    unsupported = output / "native-invalid-table.fb2"
    unsupported.write_text(FIXTURE.replace("<poem>", '<table><tr><td rowspan="4">Cell</td></tr></table><poem>'),
                           encoding="utf-8")
    result = subprocess.run([driver, unsupported, pdf], capture_output=True, timeout=30)
    assert result.returncode == 7 and pdf.read_bytes() == previous
    verify_graphics(driver, output)
    print("FB2 snapshot, preview geometry, selectable Unicode PDF, recto and atomic rejection: PASS")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("driver", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    verify(args.driver, args.output)
