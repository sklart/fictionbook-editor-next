"""Generate original, minimal PalmDOC, KF7, KF8 and hybrid specimens."""

import argparse
import json
from pathlib import Path
from random import Random
from struct import pack, pack_into
import zlib


def pdb(records, signature=b"BOOKMOBI"):
    header = bytearray(78)
    header[:9] = b"FBE Probe"
    header[60:68] = signature
    pack_into(">H", header, 76, len(records))
    offset = len(header) + 8 * len(records) + 2
    for index, record in enumerate(records):
        header.extend(pack(">II", offset, index + 1))
        offset += len(record)
    return bytes(header) + b"\0\0" + b"".join(records)


def text_header(text, protection=0, record_count=1, compression=1):
    return pack(">HHIHHHH", compression, 0, len(text), record_count, 4096, protection, 0)


def mobi_header(text, version, hybrid=False, protection=0, encoding=65001, cover=False,
                author=b"FBE Test", updated_title=None, record_count=1, extra_metadata=(), compression=1):
    entries = [(100, author), (524, b"ru")]
    entries.extend(extra_metadata)
    if updated_title:
        entries.append((503, updated_title))
    if hybrid:
        entries.append((121, pack(">I", 3)))
    if cover:
        entries.append((201, pack(">I", 0)))
    exth = b"".join(pack(">II", tag, len(value) + 8) + value for tag, value in entries)
    exth = b"EXTH" + pack(">II", len(exth) + 12, len(entries)) + exth
    title = b"FBE Probe"
    header = bytearray(b"\xff" * 264)
    header[:4] = b"MOBI"
    pack_into(">IIIII", header, 4, len(header), 2, encoding, version, version)
    pack_into(">III", header, 68, 16 + len(header) + len(exth), len(title), 0x419)
    if cover:
        pack_into(">I", header, 92, 1 + record_count)
    pack_into(">I", header, 112, 0x40)
    pack_into(">I", header, 148, 0xFFFFFFFF)
    pack_into(">III", header, 152, 0, 0, 0)
    pack_into(">I", header, 224, 0)
    return text_header(text, protection, record_count, compression) + header + exth + title


def make_picture(pixel=b"\x24\x4f\x77", width=1, height=1):
    def chunk(tag, data):
        return pack(">I", len(data)) + tag + data + pack(">I", zlib.crc32(tag + data))

    stride = width * 3
    assert len(pixel) == stride * height
    scanlines = b"".join(b"\0" + pixel[start:start + stride] for start in range(0, len(pixel), stride))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(scanlines)) + chunk(b"IEND", b""))


def large_book(folder, large_images=False):
    """Make a chapter and resource fixture spanning many Palm database records."""
    folder.mkdir(parents=True, exist_ok=True)
    description = (
        "Герои сверили маршрут у реки. Они записали глубину брода, "
        "увидели огни на дальнем берегу и вернулись к лагерю. "
        "At sunrise they took the old road past the orchard and stopped beside a stone bridge."
    )
    markup = ["<html><body>"]
    expected = []
    for chapter in range(1, 129):
        title = f"Глава {chapter:03d}"
        paragraphs = [f"[{chapter:03d}.{index:02d}] {description}" for index in range(1, 25)]
        expected.append({"title": title, "paragraphs": paragraphs})
        markup.append(f"<h1>{title}</h1>")
        markup.extend(f"<p>{text}</p>" for text in paragraphs)
        if chapter % 8 == 0:
            image = 1 + (chapter // 8) % 2
            markup.append(f'<img recindex="{image:05d}"/>')
    markup.append("</body></html>")
    text = "".join(markup).encode("utf-8")
    records = [text[offset:offset + 4096] for offset in range(0, len(text), 4096)]
    if large_images:
        width, height = 1200, 900
        # Fixed high-entropy pixels exercise recompression of an already compressed resource.
        images = [make_picture(Random(seed).randbytes(width * height * 3), width, height)
                  for seed in (84, 105)]
    else:
        images = [make_picture(), make_picture(b"\x77\x4f\x24")]
    header = mobi_header(text, 7, cover=True, record_count=len(records))
    (folder / "large-book.mobi").write_bytes(pdb([header, *records, *images]))
    (folder / "large-book-expected.json").write_text(json.dumps(expected, ensure_ascii=False), encoding="utf-8")
    for index, image in enumerate(images, start=1):
        (folder / f"large-book-image-{index}.png").write_bytes(image)


def main(folder):
    folder.mkdir(parents=True, exist_ok=True)
    kf7 = "<html><body><p>KF7: Ёж и café.</p></body></html>".encode()
    kf8 = "<html><body><p>KF8: Їжак и café.</p></body></html>".encode()
    legacy = "<html><body><p>CP1252: «Café et œufs».</p></body></html>".encode("cp1252")
    palm = b"PalmDOC: first paragraph.\n\nSecond paragraph."
    image = make_picture()
    illustrated = b'<html><body><p>Illustration.</p><img recindex="00001"/></body></html>'
    chapters = (b'<html><body><h1>First chapter</h1><p>Chapter text.</p>'
                b'<h2>First subsection</h2><p>Subsection text.</p>'
                b'<h1>Second chapter</h1><p>Other text.</p></body></html>')
    fixtures = {
        "palm.pdb": pdb([text_header(palm), palm], b"TEXtREAd"),
        "palm-копия книги.prc": pdb([text_header(palm), palm], b"TEXtREAd"),
        "kf7.mobi": pdb([mobi_header(kf7, 7), kf7]),
        "kf7-cp1252.azw": pdb([mobi_header(legacy, 7, encoding=1252,
            author="Émile Test".encode("cp1252"), updated_title="Café".encode("cp1252")), legacy]),
        "kf8.azw3": pdb([mobi_header(kf8, 8), kf8]),
        "publication-identifiers.azw": pdb([mobi_header(kf7, 7, author="Гарсиа Маркес, Габриэль".encode(), extra_metadata=(
            (100, b"Ursula K. Le Guin"), (108, "Редакция & архив".encode()),
            (101, "Тестовое издательство".encode()), (104, b"9780306406157"), (106, b"2024-06-02"),
            (113, b"B0TEST4321"), (504, b"B0OTHER123"),
        )), kf7]),
        "numeric-asin.azw": pdb([mobi_header(kf8, 8, extra_metadata=((504, b"0306406152"),)), kf8]),
        "invalid-asin.azw": pdb([mobi_header(kf7, 7, extra_metadata=((113, b"BAD<ASIN>!"),)), kf7]),
        "hybrid-identifiers.mobi": pdb([
            mobi_header(kf7, 7, hybrid=True, extra_metadata=((113, b"B0OUTER123"),)), kf7, b"BOUNDARY",
            mobi_header(kf8, 8, extra_metadata=((113, b"B0INNER123"),)), kf8,
        ]),
        "hybrid-damaged-kf8.mobi": pdb([
            mobi_header(kf7, 7, hybrid=True, updated_title="Запасной KF7".encode(),
                        extra_metadata=((113, b"B0OUTER123"),)), kf7, b"BOUNDARY",
            mobi_header(kf8, 8, updated_title="Повреждённый KF8".encode(), compression=2,
                        extra_metadata=((113, b"B0INNER123"),)), b"\x80",
        ]),
        "cover.mobi": pdb([mobi_header(illustrated, 7, cover=True), illustrated, image]),
        "chapters.mobi": pdb([mobi_header(chapters, 7), chapters]),
        "unsupported-resource.mobi": pdb([mobi_header(kf7, 7), kf7, b"FONT"]),
        "hybrid.mobi": pdb([mobi_header(kf7, 7, hybrid=True), kf7, b"BOUNDARY",
                            mobi_header(kf8, 8, updated_title="Ёж KF8".encode()), kf8]),
        "marker.mobi": pdb([mobi_header(b"", 7, protection=1), b"\0"]),
        "hybrid-marker.mobi": pdb([mobi_header(kf7, 7, hybrid=True), kf7, b"BOUNDARY",
                                   mobi_header(b"", 8, protection=2), b"\0"]),
        "hybrid-missing-boundary.mobi": pdb([mobi_header(kf7, 7, hybrid=True), kf7, b"missing!",
                                             mobi_header(kf8, 8), kf8]),
        "unknown-encoding.mobi": pdb([mobi_header(kf7, 7, encoding=1251), kf7]),
        "record-alias.mobi": pdb([mobi_header(kf7, 7), b""]),
        "unknown.prc": pdb([text_header(palm), palm], b"applTEST"),
        "truncated.mobi": b"BOOKMOBI",
    }
    for name, content in fixtures.items():
        (folder / name).write_bytes(content)
    (folder / "expected-picture.png").write_bytes(image)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--large", action="store_true", help="Generate the multi-record chapter fixture.")
    mode.add_argument("--large-images", action="store_true", help="Generate the chapter fixture with two large PNGs.")
    options = parser.parse_args()
    if options.large or options.large_images:
        large_book(options.folder, large_images=options.large_images)
    else:
        main(options.folder)
