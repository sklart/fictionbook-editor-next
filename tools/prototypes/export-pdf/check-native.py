"""Verify Cairo A5 glyph-to-text mapping, font embedding and navigation."""

import argparse
import json
from pathlib import Path

import pikepdf
import pymupdf


PAGE_TEXT = (
    "Текст и шрифты\nЁж, їжак, ґанок. Łódź, příliš, café.\nДополнительная плоскость: 😀.\n",
    "Таблица и рисунок\nК первой главе\n",
)
PT = 72 / 25.4


def verify(path, output):
    observations = {"bytes": path.stat().st_size, "pages": [], "embedded": []}
    with pikepdf.open(path, attempt_recovery=False) as pdf:
        assert pdf.pdf_version == "1.7" and not pdf.check_pdf_syntax()
        assert len(pdf.pages) == 2
        fonts = set()
        for page in pdf.pages:
            assert abs(float(page.MediaBox[2]) - 148 * PT) <= 0.1
            assert abs(float(page.MediaBox[3]) - 210 * PT) <= 0.1
            for font in page.Resources.Font.values():
                assert font.ToUnicode.read_bytes()
                face = font.DescendantFonts[0] if "/DescendantFonts" in font else font
                assert face.FontDescriptor.FontFile2.read_bytes()
                fonts.add(str(font.BaseFont).split("+")[-1])
        assert fonts == {"DejaVuSans", "DejaVuSans-Bold", "DejaVuSans-Oblique"}
        observations["embedded"] = sorted(fonts)
    with pymupdf.open(path) as document:
        assert [node[2] for node in document.get_toc()] == [1, 2]
        assert [link.get("page") for link in document[1].get_links()] == [0]
        for i, page in enumerate(document):
            assert page.get_text() == PAGE_TEXT[i]
            left, right = (24, 15) if i == 0 else (15, 24)
            blocks = page.get_text("blocks")
            assert abs(blocks[0][0] - left * PT) < 0.2
            assert all(block[2] <= (148 - right) * PT for block in blocks)
            observations["pages"].append({"left_pt": blocks[0][0], "text": page.get_text()})
            page.get_pixmap(matrix=pymupdf.Matrix(1.6, 1.6), alpha=False).save(
                output / f"{path.stem}-{i + 1}.png")
    (output / f"{path.stem}.json").write_text(
        json.dumps(observations, ensure_ascii=False, indent=2), encoding="utf-8")
    return observations


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("pdf", type=Path, nargs="+")
    options = parser.parse_args()
    options.output.mkdir(exist_ok=True, parents=True)
    first, *rest = [verify(path, options.output) for path in options.pdf]
    for other in rest:
        assert first["pages"] == other["pages"]
