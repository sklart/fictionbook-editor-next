"""Generate and inspect a synthetic A5 spread for the native backend comparison."""

import argparse
import base64
import hashlib
import io
import json
from pathlib import Path
import unicodedata
import xml.etree.ElementTree as ET

import pymupdf
from fontTools.ttLib import TTFont
from fpdf import FPDF
from fpdf.fonts import FontFace
from fpdf.enums import MethodReturnValue
from PIL import Image, ImageDraw
import pikepdf


NS = "http://www.gribuser.ru/xml/fictionbook/2.0"
WIDTH = 148
HEIGHT = 210
OUTER = 15
INNER = 24
PT = 72 / 25.4
REGULAR = "Кириллица: Ёж, їжак, ґанок. Łódź, příliš, café."
ACCENTS = "Диакритика: cafe\u0301. Лигатура: office. NBSP: A\u00a0B. SHY: мяг\u00adкий."
NON_BMP = "Дополнительная плоскость: 😀."
RTL = "العربية"


def fixture(path):
    diagram = Image.new("RGB", (380, 100), "#EDF1F5")
    draw = ImageDraw.Draw(diagram)
    draw.rectangle((30, 20, 145, 80), fill="#4671A2")
    draw.line((145, 50, 230, 50), fill="#24364B", width=4)
    draw.rectangle((230, 20, 345, 80), fill="#537F6B")
    image = io.BytesIO()
    diagram.save(image, format="PNG")
    img64 = base64.b64encode(image.getvalue()).decode("ascii")
    path.write_text(f"""<?xml version="1.0" encoding="UTF-8"?>
<FictionBook xmlns="{NS}" xmlns:l="http://www.w3.org/1999/xlink">
 <description>
  <title-info><genre>nonf_publicism</genre><author><nickname>FBE</nickname></author>
   <book-title>Пробный книжный блок</book-title><lang>ru</lang></title-info>
  <document-info><author><nickname>FBE</nickname></author><date>2026-12-27</date>
   <id>FBE-print-probe</id><version>1.0</version></document-info>
 </description>
 <body>
  <section id="text"><title><p>Текст и шрифты</p></title>
   <p>{REGULAR}</p><p><strong>{ACCENTS}</strong></p><p><emphasis>{NON_BMP}</emphasis></p>
   <p>{RTL}</p>
  </section>
  <section id="objects"><title><p>Таблица и рисунок</p></title>
   <table><tr><th>Термин</th><th>Перевод</th></tr>
    <tr><td>Рисунок</td><td>Obrázek</td></tr></table>
   <image l:href="#diagram.png"/><p><a l:href="#text">К первой главе</a></p>
  </section>
 </body>
 <binary id="diagram.png" content-type="image/png">{img64}</binary>
</FictionBook>
""", encoding="utf-8")


def generate(fb2_path, pdf_path, fonts):
    book = ET.parse(fb2_path)
    sections = book.findall(f"./{{{NS}}}body/{{{NS}}}section")
    pdf = FPDF(unit="mm", format=(WIDTH, HEIGHT))
    pdf.set_auto_page_break(False)
    pdf.set_margins(INNER, 18, OUTER)
    pdf.c_margin = 0
    pdf.set_title(book.findtext(f".//{{{NS}}}book-title"))
    pdf.set_lang("ru")
    pdf.set_text_shaping(True)
    pdf.pdf_version = "1.7"
    font_hashes = {}
    for style, suffix in (("", ""), ("B", "-Bold"), ("I", "-Oblique")):
        font = fonts / f"DejaVuSans{suffix}.ttf"
        with TTFont(font) as info:
            if info["OS/2"].fsType != 0:
                raise ValueError(f"{font.name} requires separate embedding review")
        font_hashes[font.name] = hashlib.sha256(font.read_bytes()).hexdigest()
        pdf.add_font("DejaVu", style, font)
    first_page = pdf.add_link()
    page_plan = []
    for number, section in enumerate(sections, 1):
        left, right = (INNER, OUTER) if number % 2 else (OUTER, INNER)
        pdf.set_margins(left, 18, right)
        pdf.add_page()
        if number == 1:
            pdf.set_link(first_page, page=1, y=18)
        title = section.findtext(f"./{{{NS}}}title/{{{NS}}}p")
        pdf.start_section(title)
        page_plan.append({"page": number, "left_pt": left * PT, "right_pt": right * PT})
        pdf.set_text_color(37, 56, 76)
        pdf.set_font("DejaVu", "B", 16)
        pdf.cell(0, 10, title, new_x="LMARGIN", new_y="NEXT")
        pdf.ln(5)
        pdf.set_text_color(25, 30, 36)
        for node in section:
            tag = node.tag.removeprefix(f"{{{NS}}}")
            if tag == "p":
                style = {f"{{{NS}}}strong": "B", f"{{{NS}}}emphasis": "I"}.get(
                    node[0].tag, "") if len(node) else ""
                pdf.set_font("DejaVu", style, 10)
                text = "".join(node.itertext())
                link = first_page if node.find(f"{{{NS}}}a") is not None else ""
                height = pdf.multi_cell(0, 6, text, dry_run=True, output=MethodReturnValue.HEIGHT)
                if pdf.get_y() + height > HEIGHT - 18:
                    raise ValueError("fixture paragraph exceeds page plan")
                pdf.multi_cell(0, 6, text, link=link, new_x="LMARGIN", new_y="NEXT")
                pdf.ln(2)
            elif tag == "table":
                pdf.set_font("DejaVu", "", 10)
                with pdf.table(line_height=8, headings_style=FontFace(emphasis="B", fill_color=(237, 241, 245))) as table:
                    for row in node:
                        table.row(["".join(cell.itertext()) for cell in row])
                pdf.ln(8)
            elif tag == "image":
                data = base64.b64decode(book.findtext(f"./{{{NS}}}binary"), validate=True)
                pdf.image(io.BytesIO(data), x=left, w=WIDTH - left - right)
                pdf.ln(6)
        pdf.set_y(HEIGHT - 15)
        pdf.set_x(left)
        pdf.set_font("DejaVu", "", 9)
        pdf.cell(0, 5, str(number), align="R" if number % 2 else "L")
    pdf.output(pdf_path)
    return page_plan, font_hashes


def inspect(pdf_path, output, plan, font_hashes):
    with pikepdf.open(pdf_path, attempt_recovery=False) as pdf:
        assert pdf.pdf_version == "1.7"
        assert not pdf.check_pdf_syntax()
        assert len(pdf.pages) == 2 and "/Outlines" in pdf.Root
        assert len(pdf.pages[1].Annots) >= 1
        embedded = set()
        for page in pdf.pages:
            assert abs(float(page.MediaBox[2]) - WIDTH * PT) <= 0.1
            assert abs(float(page.MediaBox[3]) - HEIGHT * PT) <= 0.1
            for font in page.Resources.Font.values():
                assert font.ToUnicode.read_bytes()
                assert font.DescendantFonts[0].FontDescriptor.FontFile2.read_bytes()
                embedded.add(str(font.BaseFont))
        assert len(embedded) == 3

    with pymupdf.open(pdf_path) as pdf:
        assert [row[2] for row in pdf.get_toc()] == [1, 2]
        assert any(link.get("page") == 0 for link in pdf[1].get_links())
        extracted = []
        for i, page in enumerate(pdf):
            text = page.get_text()
            extracted.append(text)
            assert abs(page.get_text("blocks")[0][0] - plan[i]["left_pt"]) < 0.2
            for word in page.get_text("words"):
                assert word[0] >= plan[i]["left_pt"] - 0.2
                assert word[2] <= WIDTH * PT - plan[i]["right_pt"] + 0.2
            page.get_pixmap(matrix=pymupdf.Matrix(1.6, 1.6), alpha=False).save(output / f"a5-{i + 1}.png")
        normalized = unicodedata.normalize("NFC", extracted[0]).replace("\u00a0", " ").replace("\u00ad", "")
        normalized = " ".join(normalized.split())
        assert REGULAR in normalized and NON_BMP in normalized and "office" in normalized, normalized
        assert "Диакритика: café." in normalized and "A B" in normalized and "мягкий" in normalized, normalized
        assert RTL in normalized, normalized
        assert "Obrázek" in extracted[1] and "К первой главе" in extracted[1]
        (output / "extracted.txt").write_text("\n".join(extracted), encoding="utf-8")
    (output / "observations.json").write_text(
        json.dumps({"pages": plan, "fonts": font_hashes, "embedded": sorted(embedded)},
                   ensure_ascii=False, indent=2), encoding="utf-8"
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--fonts", type=Path, required=True)
    arguments = parser.parse_args()
    arguments.output.mkdir(exist_ok=True, parents=True)
    source = arguments.output / "fixture.fb2"
    target = arguments.output / "spread-a5.pdf"
    fixture(source)
    planned, hashes = generate(source, target, arguments.fonts)
    inspect(target, arguments.output, planned, hashes)
