"""Generate main toolbar PNGs and an optional comparison from the restoration masters."""

import argparse
import hashlib
import io
import json
import math
import re
import shutil
import struct
import subprocess
from datetime import date
from importlib.metadata import version
from pathlib import Path
from xml.etree import ElementTree

from PIL import Image, ImageDraw, ImageFont
from resvg_py import svg_to_bytes


ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "src" / "fbe"
NATIVE = SOURCE / "res" / "toolbar-hidpi"
NATIVE_SIZES = (16, 20, 24, 30, 32, 36, 42, 48, 64, 96, 128)
LIGHT = "#f0f0f0"
DARK = "#292929"
DARK_TEXT = "#e8e8e8"
SVG = "{http://www.w3.org/2000/svg}"
DC = "{http://purl.org/dc/elements/1.1/}"
CC = "{http://creativecommons.org/ns#}"
RDF = "{http://www.w3.org/1999/02/22-rdf-syntax-ns#}"


def validate_attribution(icon, svg):
    attribution = icon.get("attribution")
    if not attribution:
        raise ValueError(f"Missing confirmed attribution: {icon['master']}")
    if (attribution.get("creator") != "sklart на основе иконок FBE Team"
            or attribution.get("title") != icon["name"]):
        raise ValueError(f"Invalid confirmed attribution: {icon['master']}")
    date.fromisoformat(attribution["date"])
    works = svg.findall(f"{SVG}metadata/{RDF}RDF/{CC}Work")
    if len(works) != 1 or not attribution.get("provenance"):
        raise ValueError(f"Missing SVG metadata or provenance: {icon['master']}")
    work = works[0]
    for field in ("creator", "title", "date"):
        nodes = work.findall(DC + field)
        if len(nodes) != 1 or not nodes[0].text or nodes[0].text != attribution[field]:
            raise ValueError(f"Invalid dc:{field}: {icon['master']}")
    licenses = work.findall(CC + "license")
    if (len(licenses) != 1 or licenses[0].get(RDF + "resource") != attribution["license"]
            or attribution["license"] != "https://creativecommons.org/licenses/by-sa/4.0/"):
        raise ValueError(f"Invalid CC license: {icon['master']}")


def load_reference(manifest):
    """Read the fourth byte of BI_RGB as alpha, like CreateAlphaBitmapCell."""
    reference = manifest["reference"]
    data = subprocess.run(
        ["git", "show", f"{reference['commit']}:{reference['bmp']}"],
        cwd=ROOT,
        stdout=subprocess.PIPE,
        check=True,
    ).stdout
    if hashlib.sha256(data).hexdigest() != reference["sha256"]:
        raise ValueError("Изменился эталонный Toolbar.bmp")
    offset = struct.unpack_from("<I", data, 10)[0]
    header = struct.unpack_from("<IiiHHI", data, 14)
    if header != (40, 792, 24, 1, 32, 0) or len(data) - offset != 792 * 24 * 4:
        raise ValueError("Ожидался BMP BI_RGB 792 × 24 с BGRA")
    image = Image.frombytes("RGBA", (792, 24), data[offset:], "raw", "BGRA", 0, -1)
    image.putdata([
        pixel if pixel[3] and pixel[:3] != (255, 0, 255) else (0, 0, 0, 0)
        for pixel in image.get_flattened_data()
    ])
    return image


def validate_manifest(icons):
    rc = (SOURCE / "FBE.rc").read_text(encoding="utf-8-sig")
    block = re.search(r"^IDR_MAINFRAME TOOLBAR 24, 24\s+BEGIN(.*?)^END", rc, re.M | re.S)
    if block is None:
        raise ValueError("В FBE.rc отсутствует IDR_MAINFRAME TOOLBAR 24, 24")
    commands = re.findall(r"^\s*BUTTON\s+(\w+)", block[1], re.M)
    headers = (ROOT / "third_party/wtl/atlres.h", SOURCE / "resource.h")
    values = {}
    for header in headers:
        for symbol, value in re.findall(
            r"^#define\s+(ID_\w+)\s+(0x[\da-fA-F]+|\d+)\b",
            header.read_text(encoding="utf-8-sig"),
            re.M,
        ):
            values[symbol] = int(value, 0)
    if [icon["index"] for icon in icons] != list(range(33)):
        raise ValueError("В манифесте должны быть все 33 индекса в порядке полосы")
    if [icon["command"] for icon in icons] != commands + [None, None]:
        raise ValueError("Команды манифеста расходятся с порядком IDR_MAINFRAME")
    resources = re.findall(r'(?m)^IDR_MAIN_TOOLBAR_PNG_(\d+)\s+RCDATA\s+"([^"]+)"', rc)
    paths = [(str(size), rf"res\\toolbar-hidpi\\Toolbar-{size:03}.png") for size in NATIVE_SIZES]
    if resources != paths:
        raise ValueError("Набор PNG в FBE.rc расходится с набором генератора")
    for icon in icons:
        if icon["command_id"] != values.get(icon["command"]):
            raise ValueError(f"Изменился Command ID ячейки {icon['index']}")
    masters = {icon["master"] for icon in icons}
    if None in masters or len(masters) != len(icons):
        raise ValueError("У каждой ячейки должен быть собственный мастер")


def check_cell(image, size, restored=False, allow_full_coverage=False):
    if image.mode != "RGBA" or image.size != (size, size):
        raise ValueError(f"Ожидалось RGBA {size} × {size}")
    alpha = image.getchannel("A")
    low, high = alpha.getextrema()
    if high < 195 or (restored and not allow_full_coverage and low != 0):
        raise ValueError("Неверное покрытие альфа-канала")
    return alpha.point(lambda value: 255 if value >= 64 else 0).getbbox()


def render_master(icon, size):
    master = ROOT / icon["master"]
    svg = ElementTree.parse(master).getroot()
    validate_attribution(icon, svg)
    if svg.tag != SVG + "svg" or svg.get("viewBox") != "0 0 24 24":
        raise ValueError(f"Ожидался SVG с viewBox 0 0 24 24: {master}")
    for element in svg.iter():
        if element.tag in {SVG + "image", SVG + "foreignObject", SVG + "text"}:
            raise ValueError(f"Мастер должен состоять из переносимых векторных форм: {master}")
        for attribute, value in element.attrib.items():
            if attribute.rsplit("}", 1)[-1] == "href" and not value.startswith("#"):
                raise ValueError(f"Внешняя ссылка в мастере: {master}")
    png = svg_to_bytes(
        svg_string=master.read_text(encoding="utf-8"),
        width=size,
        height=size,
        skip_system_fonts=True,
    )
    with Image.open(io.BytesIO(png)) as image:
        result = image.copy()
    bbox = check_cell(result, size, restored=True, allow_full_coverage=icon.get("full_coverage_allowed", False))
    for actual, expected in zip(bbox, icon["silhouette"], strict=True):
        if abs(actual - expected * size / 24) > math.ceil(size / 24) + 1:
            raise ValueError(f"Границы силуэта {master.name} при {size}px: {bbox}")
    return result


def dark_formatting(image):
    """Preview the existing dark formatting tint while keeping alpha."""
    tinted = Image.new("RGBA", image.size, DARK_TEXT)
    tinted.putalpha(image.getchannel("A"))
    return tinted


def optimize_native_png(png, image, oxipng):
    optimized = subprocess.run(
        [oxipng, "-o", "max", "--fast", "--zopfli", "--nx", "--threads", "1",
         "--quiet", "--stdout", "-"],
        input=png,
        stdout=subprocess.PIPE,
        check=True,
    ).stdout
    with Image.open(io.BytesIO(optimized)) as decoded:
        if decoded.mode != "RGBA" or decoded.size != image.size or decoded.tobytes() != image.tobytes():
            raise ValueError("OxiPNG изменил пиксели встроенной полосы RGBA")
    return optimized if len(optimized) < len(png) else png


def emit(image, path, check, oxipng=None):
    encoded = io.BytesIO()
    image.save(encoded, format="PNG", optimize=True)
    png = encoded.getvalue()
    if oxipng:
        png = optimize_native_png(png, image, oxipng)
    if check:
        if not path.is_file() or png != path.read_bytes():
            raise ValueError(f"Расходится результат генерации: {path}")
    else:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(png)


def pack_strip(cells, size):
    strip = Image.new("RGBA", (size * len(cells), size))
    for index, cell in enumerate(cells):
        strip.paste(cell, (index * size, 0))
    return strip


def overview(icons, original, restored, size):
    """Compare the supplied cells on light and dark backgrounds at the same scale."""
    column_width, row_height = 342, size + 8
    columns = math.ceil(len(icons) / 11)
    rows = math.ceil(len(icons) / columns)
    sheet = Image.new("RGB", (column_width * columns + 16, row_height * rows + 60), "white")
    draw = ImageDraw.Draw(sheet)
    heading = ImageFont.truetype("segoeui.ttf", 17)
    label = ImageFont.truetype("segoeui.ttf", 12)
    title = "все 33 ячейки" if len(icons) == 33 else "значки после правок"
    draw.text((8, 8), f"FBE Next · {title} · {size} px", font=heading, fill="#212121")
    captions = ("Lanczos", "SVG", "Lanczos", "SVG")
    for block in range(columns):
        for variant, caption in enumerate(captions):
            x = block * column_width + 113 + 55 * variant
            draw.text((x + 25, 45), caption, anchor="ms", font=label, fill="#292929")
    for position, (icon, old, new) in enumerate(zip(icons, original, restored, strict=True)):
        index = icon["index"]
        x = position // rows * column_width + 8
        y = 52 + position % rows * row_height
        name = icon.get("short_name", icon["name"])
        if index in (31, 32):
            name = ("Стихотворение", "Скриптовый узел")[index - 31]
        # Wrap to the space reserved for the name without truncating commands.
        lines = [f"{index:02}"]
        for word in name.split():
            joined = f"{lines[-1]} {word}"
            if draw.textlength(joined, font=label) <= 100:
                lines[-1] = joined
            else:
                lines.append(word)
        draw.multiline_text((x, y + 3), "\n".join(lines), font=label, fill="#292929", spacing=0)
        old = old.resize((size, size), Image.Resampling.LANCZOS)
        dark_old, dark_new = old, new
        if icon["theme"] == "formatting-text":
            dark_old, dark_new = dark_formatting(old), dark_formatting(new)
        if icon["theme"] == "subtitle-adaptation":
            dark_old, dark_new = dark_subtitle(old), dark_subtitle(new)
        if icon["theme"] == "inline-baseline":
            dark_new = dark_inline_baseline(new)
        for variant, cell in enumerate((old, new, dark_old, dark_new)):
            left = x + 105 + variant * 55
            draw.rectangle((left, y, left + 51, y + row_height - 3), fill=LIGHT if variant < 2 else DARK)
            sheet.paste(cell, (left + 2, y + 2), cell)
    return sheet


def dark_inline_baseline(image):
    tinted = image.copy()
    for y in range(17 * image.height // 24, image.height):
        for x in range(image.width):
            red, green, blue, alpha = image.getpixel((x, y))
            brightest = max(red, green, blue)
            if alpha and brightest <= 48 and brightest - min(red, green, blue) <= 10:
                tinted.putpixel((x, y), (232, 232, 232, alpha))
    return tinted


def dark_subtitle(image):
    tinted = Image.new("RGBA", image.size, (146, 235, 165, 255))
    tinted.putalpha(image.getchannel("A").point(lambda a: a + ((255 - a) * a * a + 32512) // 65025))
    return tinted


def main():
    versions = json.loads(Path(__file__).with_name("toolbar-hidpi-tools.json").read_text(encoding="utf-8"))
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native-out", type=Path, default=NATIVE)
    parser.add_argument("--comparison", type=Path, help="Сохранить итоговое сравнение 33 значков")
    parser.add_argument("--oxipng", default="oxipng", help=f"Путь к OxiPNG {versions['oxipng']}")
    parser.add_argument("--check", action="store_true", help="Сверить файлы без перезаписи")
    args = parser.parse_args()
    oxipng = shutil.which(args.oxipng)
    if oxipng is None:
        parser.error(f"Укажите путь к OxiPNG {versions['oxipng']} через --oxipng или добавьте его в PATH")
    for package in ("pillow", "resvg-py"):
        if version(package) != versions[package]:
            parser.error(f"Expected {package} {versions[package]}")
    if subprocess.check_output([oxipng, "--version"], text=True).strip() != f"oxipng {versions['oxipng']}":
        parser.error(f"Expected OxiPNG {versions['oxipng']}")
    manifest = json.loads((NATIVE / "manifest.json").read_text(encoding="utf-8"))
    icons = manifest["icons"]
    validate_manifest(icons)
    command_count = sum(icon["command"] is not None for icon in icons)
    if args.comparison:
        reference = load_reference(manifest)
        cells = [reference.crop((i * 24, 0, (i + 1) * 24, 24)) for i in range(len(icons))]
    for size in NATIVE_SIZES:
        restored = [render_master(icon, size) for icon in icons]
        emit(pack_strip(restored[:command_count], size), args.native_out / f"Toolbar-{size:03}.png", args.check, oxipng=oxipng)
        if size == 48 and args.comparison:
            emit(overview(icons, cells, restored, size), args.comparison, args.check)
    print("33 SVG, 11 ресурсов RC")


if __name__ == "__main__":
    main()
