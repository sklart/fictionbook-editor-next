"""Verify that the native exporter writes the supplied FB2 as readable PDF."""

import argparse
from pathlib import Path
import subprocess
import unicodedata

import pikepdf
import pymupdf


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


def verify(driver, output):
    source = output / "native-source.fb2"
    pdf = output / "native-source.pdf"
    source.write_text(FIXTURE, encoding="utf-8")
    stable_source = source.read_bytes()
    result = subprocess.run([driver, source, pdf], capture_output=True, timeout=30)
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
    print("FB2 snapshot, selectable Unicode PDF, recto, embedding and atomic rejection: PASS")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("driver", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    verify(args.driver, args.output)
