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


def palm_literals(data):
    chunks = [data[start:start + 8] for start in range(0, len(data), 8)]
    return b"".join(bytes([len(chunk)]) + chunk for chunk in chunks)


def fidelity_books(folder):
    from io import BytesIO
    from PIL import Image

    folder.mkdir(parents=True, exist_ok=True)
    lines = "\nЁж & café.\r\n\r\n".encode("utf-8")
    literal = b'A literal <a filepos="0000000000"> stays text.'
    plain = b"abcabc" + lines + literal
    # The first record includes a length-three reference at distance three.
    compressed = b"abc\x80\x18" + palm_literals(lines)
    (folder / "compressed.pdb").write_bytes(
        pdb([text_header(plain, compression=2, record_count=2), compressed, palm_literals(literal)], b"TEXtREAd"))
    (folder / "short-palmdoc.pdb").write_bytes(
        pdb([text_header(plain, compression=2, record_count=2), compressed, palm_literals(literal[:-6])], b"TEXtREAd"))

    kf7 = (
        '<html><body><h1>Старая глава</h1><div class="epigraph"><p>Строка эпиграфа.</p>'
        '<p class="text-author">Автор эпиграфа</p></div><p><a filepos="AAAAAAAAAA">Переход вперёд</a>.</p>'
        '<p><b>Жирный</b>, <i>курсив</i>, <s>зачёркнутый</s>, x<sup>2</sup> и y<sub>3</sub>.</p>'
        '<h2>Подраздел KF7</h2><p>Точный адрес перехода.</p>'
        '<table><tr><td rowspan="2">Первая ячейка</td><td>Вторая ячейка</td></tr>'
        '<tr><td>Третья ячейка</td></tr></table>'
        '<blockquote><p>Текст цитаты.</p><p class="text-author">Автор цитаты</p></blockquote>'
        '<ol start="4"><li>Первый пункт<ul><li>Вложенный пункт</li></ul></li><li>Следующий пункт</li></ol>'
        '<div class="poem"><p class="stanza">Первая строка<br/><em>Вторая строка</em></p>'
        '<p class="stanza">Третья строка<br/>Четвёртая строка</p></div></body></html>'
    ).encode("utf-8")
    target = kf7.index(b"<h2>")
    kf7 = kf7.replace(b"AAAAAAAAAA", f"{target:010d}".encode("ascii"))
    (folder / "legacy-filepos.prc").write_bytes(pdb([mobi_header(kf7, 7), kf7]))

    start_link = (
        '<html xmlns:st1="urn:schemas-microsoft-com:office:smarttags"><head><title>Пример KF7</title>'
        '<!-- </head><a id="0123456789"></a><body> --></head>'
        '<body data-example=">"><p>Первый <st1:PersonName w:st="on">абзац</st1:PersonName>.</p>'
        '<o:p>Абзац из Word.</o:p><img recindex="00001" v:shapes="syntheticShape"/>'
        '<p><a filepos="AAAAAAAAAA">В начало книги</a></p></body></html>'
    ).encode("utf-8")
    start = start_link.index(b"<body data-example")
    start_link = start_link.replace(b"AAAAAAAAAA", f"{start:010d}".encode("ascii"))
    illustration = make_picture()
    (folder / "legacy-start-filepos.prc").write_bytes(pdb([mobi_header(start_link, 7, cover=True), start_link, illustration]))
    (folder / "legacy-illustration.png").write_bytes(illustration)

    html = (
        '<!-- Synthetic KF8 prolog -->\n<!doctype\tHTML >\n'
        '<html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops">'
        '<head><title>Структурная книга</title><link rel="stylesheet" type="text/css" '
        'href="kindle:flow:0001?mime=text/css"/></head><body>'
        '<h1>Глава KF8</h1><p id="return"><a href="#sub">К подразделу</a>. '
        'Ссылка <a epub:type="noteref" href="#note">3</a> и '
        '<a epub:type="noteref" href="#note">3</a> указывают на одну сноску.</p>'
        '<h2 id="sub">Подраздел KF8</h2><p><span class="marked">Курсив из CSS</span>. '
        '<code>&lt;!doctype html&gt;</code></p>'
        '<p><img src="kindle:flow:0002?mime=image/svg+xml" alt="Значок"/></p>'
        '<p><img src="kindle:embed:0001?mime=image/jpeg" alt="Растр"/></p>'
        '<aside id="note" epub:type="footnote"><p>Текст примечания.'
        ' <a epub:type="backlink" href="#return">Назад</a></p></aside></body></html>'
    ).encode("utf-8")
    css = b".marked { font-style: italic; }"
    svg = (b'<svg xmlns="http://www.w3.org/2000/svg" width="64" height="32">'
           b'<rect width="64" height="32" fill="#326296"/></svg>')
    image = BytesIO()
    Image.new("RGB", (37, 19), (200, 61, 43)).save(image, format="JPEG")
    jpeg = image.getvalue()
    legacy_css = html.replace(b"0001?mime=text/css", b"0001?mime=application/css")
    unknown_image = html.replace(b"0002?mime=image/svg+xml", b"0002?mime=application/unknown")
    for name, markup in (("flows.azw3", html), ("flows-legacy-css.azw3", legacy_css),
                         ("flows-unknown-image.azw3", unknown_image)):
        text = markup + css + svg
        header = bytearray(mobi_header(text, 8, cover=True, updated_title="Структурная книга".encode("utf-8")))
        # KF8 field offsets include the 16-byte PalmDOC record header.
        pack_into(">II", header, 192, 3, 3)
        css_end = len(markup) + len(css)
        fdst = b"FDST" + pack(">II", 12, 3) + pack(">IIIIII", 0, len(markup), len(markup), css_end, css_end, len(text))
        (folder / name).write_bytes(pdb([header, text, jpeg, fdst]))
    (folder / "expected-cover.jpg").write_bytes(jpeg)


def main(folder):
    folder.mkdir(parents=True, exist_ok=True)
    kf7 = "<html><body><p>KF7: Ёж и café.</p></body></html>".encode()
    implicit_mbp = (b'<!-- Synthetic prolog --><!doctype html>'
                    b'<html title="xmlns:mbp > comment"><body><p>Before break.</p>'
                    b'<mbp:pagebreak/><p>After break.</p></body></html>')
    declared_mbp = implicit_mbp.replace(b'<html ', b'<html xmlns:mbp="http://www.kreutzfeldt.de/mmc/mbp" ', 1)
    kf8 = "<html><body><p>KF8: Їжак и café.</p></body></html>".encode()
    legacy = "<html><body><p>CP1252: «Café et œufs».</p></body></html>".encode("cp1252")
    palm = b"PalmDOC: first paragraph.\n\nSecond paragraph."
    image = make_picture()
    illustrated = b'<html><body><p>Illustration.</p><img recindex="00001"/></body></html>'
    image_markup = ('<html><body><p>Текст перед иллюстрацией.</p><img recindex="00001"/>'
                    '<p>Текст после иллюстрации.</p></body></html>').encode()
    broken_image = image_markup.replace(b'recindex="00001"', b'recindex="00002"')
    chapters = (b'<html><body><h1>First chapter</h1><p>Chapter text.</p>'
                b'<h2>First subsection</h2><p>Subsection text.</p>'
                b'<h1>Second chapter</h1><p>Other text.</p></body></html>')
    fixtures = {
        "palm.pdb": pdb([text_header(palm), palm], b"TEXtREAd"),
        "palm-копия книги.prc": pdb([text_header(palm), palm], b"TEXtREAd"),
        "kf7.mobi": pdb([mobi_header(kf7, 7), kf7]),
        "kf7-implicit-mbp.mobi": pdb([mobi_header(implicit_mbp, 7), implicit_mbp]),
        "kf7-declared-mbp.mobi": pdb([mobi_header(declared_mbp, 7), declared_mbp]),
        "kf7-cp1252.azw": pdb([mobi_header(legacy, 7, encoding=1252,
            author="Émile Test".encode("cp1252"), updated_title="Café".encode("cp1252")), legacy]),
        "kf8.azw3": pdb([mobi_header(kf8, 8), kf8]),
        "kf8-stale-boundary.azw3": pdb([mobi_header(kf8, 8, extra_metadata=((121, pack(">I", 2)),)), kf8]),
        "kf8-actual-boundary.azw3": pdb([
            mobi_header(kf8, 8, extra_metadata=((121, pack(">I", 3)),)), kf8, b"BOUNDARY",
            mobi_header(kf8, 8, protection=2), kf8,
        ]),
        "fixed-layout.azw3": pdb([mobi_header(kf8, 8, extra_metadata=((122, b"true"),)), kf8]),
        "reflow-layout.azw3": pdb([mobi_header(kf8, 8, extra_metadata=((122, b"false"),)), kf8]),
        "hybrid-fixed-layout.mobi": pdb([
            mobi_header(kf7, 7, hybrid=True), kf7, b"BOUNDARY",
            mobi_header(kf8, 8, extra_metadata=((122, b" TrUe\0"),)), kf8,
        ]),
        "hybrid-fixed-legacy.mobi": pdb([
            mobi_header(kf7, 7, hybrid=True, extra_metadata=((122, b"true"),)), kf7, b"BOUNDARY",
            mobi_header(kf8, 8), kf8,
        ]),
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
        "missing-image.mobi": pdb([mobi_header(broken_image, 7), broken_image, image]),
        "damaged-image.mobi": pdb([mobi_header(image_markup, 7), image_markup, image[:24]]),
        "chapters.mobi": pdb([mobi_header(chapters, 7), chapters]),
        "unsupported-resource.mobi": pdb([mobi_header(kf7, 7), kf7, b"FONT"]),
        "unsupported-media.mobi": pdb([mobi_header(kf7, 7), kf7, b"AUDI"]),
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
    mode.add_argument("--fidelity", action="store_true", help="Generate PalmDOC, KF7 filepos and KF8 FDST fixtures.")
    options = parser.parse_args()
    if options.fidelity:
        fidelity_books(options.folder)
    elif options.large or options.large_images:
        large_book(options.folder, large_images=options.large_images)
    else:
        main(options.folder)
