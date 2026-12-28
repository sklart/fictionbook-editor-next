"""Generate two test-only TrueType fonts for the PDF embedding regression."""

import argparse
from pathlib import Path

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen


def make_font(output: Path, fs_type: int) -> None:
    font = FontBuilder(1000, isTTF=True)
    font.setupGlyphOrder([".notdef", "A"])
    font.setupCharacterMap({65: "A"})

    pen = TTGlyphPen(None)
    blank = pen.glyph()
    pen.moveTo((50, 0))
    pen.lineTo((350, 750))
    pen.lineTo((650, 0))
    pen.closePath()
    font.setupGlyf({".notdef": blank, "A": pen.glyph()})
    font.setupHorizontalMetrics({".notdef": (700, 0), "A": (700, 50)})
    font.setupHorizontalHeader(ascent=800, descent=-200)
    font.setupNameTable({"familyName": f"FBE Embedding Test {output.stem}", "styleName": "Regular"})
    font.setupOS2(sTypoAscender=800, sTypoDescender=-200, usWinAscent=800, usWinDescent=200,
                  fsType=fs_type)
    font.setupPost()
    font.save(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    make_font(args.output / "restricted.ttf", 0x0002)
    make_font(args.output / "printable.ttf", 0x0004)
