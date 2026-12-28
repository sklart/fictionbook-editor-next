"""Generate original, minimal PalmDOC, KF7, KF8 and hybrid specimens."""

import argparse
from pathlib import Path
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


def text_header(text, protection=0):
    return pack(">HHIHHHH", 1, 0, len(text), 1, 4096, protection, 0)


def mobi_header(text, version, hybrid=False, protection=0, encoding=65001, cover=False,
                author=b"FBE Test", updated_title=None):
    entries = [(100, author), (524, b"ru")]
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
        pack_into(">I", header, 92, 2)
    pack_into(">I", header, 112, 0x40)
    pack_into(">I", header, 148, 0xFFFFFFFF)
    pack_into(">III", header, 152, 0, 0, 0)
    pack_into(">I", header, 224, 0)
    return text_header(text, protection) + header + exth + title


def make_picture():
    def chunk(tag, data):
        return pack(">I", len(data)) + tag + data + pack(">I", zlib.crc32(tag + data))

    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", pack(">IIBBBBB", 1, 1, 8, 2, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(b"\0\x24\x4f\x77")) + chunk(b"IEND", b""))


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
    main(parser.parse_args().folder)
