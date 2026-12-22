"""Generate deterministic FB2 fixtures for large-text performance and acceptance."""

import argparse
import base64
import hashlib
import json
from pathlib import Path
import re
import shutil
import struct
import zlib
from xml.parsers import expat
from xml.sax.saxutils import escape


HEADER = """<?xml version="1.0" encoding="utf-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"
 xmlns:l="http://www.w3.org/1999/xlink">
<description><title-info><genre>prose</genre><author><nickname>FBE</nickname></author>
<book-title>Large Text Documents</book-title><lang>ru</lang></title-info>
<document-info><author><nickname>FBE</nickname></author>
<date value="2026-01-01">2026-01-01</date><id>phase-d-corpus</id><version>1.0</version>
</document-info></description><body>
""".encode()
TAIL = b'<section><p id="perf-last">Last Unicode paragraph with repeated search phrase.</p></section></body></FictionBook>\n'
PROSE = "За окном шёл снег. Она закрыла книгу и прислушалась. The room fell quiet. "
MIXED = (
    "Repeated search phrase. Две  паузы, одна\xa0строка. Ж Ω 𐍈 e\u0301 &amp; "
    '<strong>выделение <emphasis>внутри</emphasis></strong> '
    '<a l:href="#note-0" type="note">1</a> '
)


def section(index, paragraphs):
    return f'<section id="section-{index}">\n{paragraphs}</section>\n'.encode()


def mixed_section(index, note_count):
    content = MIXED.replace("#note-0", f"#note-{index % note_count}")
    text = (f"<p>{content}{PROSE * 5}</p>\n") * 12
    quote = "<cite><p>Прямая речь.</p><text-author>Автор</text-author></cite>"
    poem = "<poem><stanza><v>Вечер.</v><v>Ночь.</v></stanza></poem>"
    table = "<table>" + "<tr><td>Утро</td><td>Morning</td></tr>" * (256 if index == 0 else 12) + "</table>"
    epigraph = "<epigraph><p>Начало.</p></epigraph>"
    anchor = ' id="perf-mid"' if index == 1 else ""
    return section(index, f"<section>{epigraph}<p{anchor}>{PROSE}</p>{text}{quote}{poem}{table}</section>")


def notes(count):
    sections = "".join(f'<section id="note-{i}"><p>Примечание {i}.</p></section>' for i in range(count))
    return f'<body name="notes">{sections}</body></FictionBook>\n'.encode()


def write_fixture(path, *, target_bytes=0, paragraphs=0, long=False, deep=False):
    with path.open("wb") as out:
        out.write(HEADER)
        if target_bytes:
            note_count = min(target_bytes // 8192, 3000)
            footer = TAIL.rsplit(b"</FictionBook>", 1)[0] + notes(note_count)
            index = 0
            while out.tell() + len(footer) < target_bytes:
                out.write(mixed_section(index, note_count))
                index += 1
        else:
            line = f"<p>{PROSE * (150 if long else 1)}</p>\n"
            for start in range(0, paragraphs - 1, 100):
                out.write(section(start, line * min(100, paragraphs - start - 1)))
        if deep:
            out.write(("<section>" * 40 + "<p>Глубина вложения.</p>" + "</section>" * 40).encode())
        out.write(footer if target_bytes else TAIL)


def import_gutenberg_text(source, destination):
    text = source.read_text(encoding="utf-8-sig").lstrip("\ufeff")
    marker = r"^\*\*\* {} OF (?:THE|THIS) PROJECT GUTENBERG EBOOK\s+(.+?)\*\*\*[ \t]*$"
    flags = re.M | re.S | re.I
    start = re.search(marker.format("START"), text, flags)
    ends = list(re.finditer(marker.format("END"), text, flags))
    if not start or not ends or start.end() >= ends[-1].start():
        raise ValueError(f"Missing Project Gutenberg text boundaries in {source}")
    metadata = dict(re.findall(r"^(Title|Author|Language):[ \t]*(.+)$", text[:start.start()], re.M))
    title = escape(metadata.get("Title", " ".join(start[1].split())).strip())
    author = escape(metadata.get("Author", "Unknown").strip())
    language = {"Russian": "ru", "English": "en"}.get(metadata.get("Language", "").strip(), "en")
    paragraphs = [" ".join(block.split()) for block in re.split(r"\n[ \t]*\n", text[start.end():ends[-1].start()])]
    paragraphs = [paragraph for paragraph in paragraphs if paragraph]
    header = HEADER.decode().replace("<nickname>FBE</nickname>", f"<nickname>{author}</nickname>", 1)
    header = header.replace("Large Text Documents", title).replace("<lang>ru</lang>", f"<lang>{language}</lang>")
    source_sha = hashlib.sha256(source.read_bytes()).hexdigest()
    header = header.replace("phase-d-corpus", f"gutenberg-{source_sha[:24]}")
    with destination.open("wb") as out:
        out.write(header.encode())
        for offset in range(0, len(paragraphs), 200):
            blocks = []
            for index, paragraph in enumerate(paragraphs[offset:offset + 200], offset):
                suffix = ' id="perf-last"' if index == len(paragraphs) - 1 else ""
                blocks.append(f"<p{suffix}>{escape(paragraph)}</p>\n")
            out.write(section(offset, "".join(blocks)))
        out.write(b"</body></FictionBook>\n")
    return source_sha


def measure(path):
    result = dict(file=path.name, bytes=path.stat().st_size, characters=0, paragraphs=0,
                  sections=0, elements=0, notes=0, links=0, binaries=0, binary_characters=0,
                  max_paragraph_chars=0, max_depth=0)
    depth = 0
    notes_depth = None
    paragraph_length = None
    in_binary = False

    def start(tag, attributes):
        nonlocal depth, notes_depth, paragraph_length, in_binary
        depth += 1
        result["max_depth"] = max(depth, result["max_depth"])
        result["elements"] += 1
        if tag == "body" and attributes.get("name") == "notes":
            notes_depth = depth
        elif tag == "section":
            result["sections"] += 1
            if notes_depth is not None and depth == notes_depth + 1:
                result["notes"] += 1
        elif tag == "a":
            result["links"] += 1
        elif tag == "p":
            paragraph_length = 0
            result["paragraphs"] += 1
        elif tag == "binary":
            in_binary = True
            result["binaries"] += 1

    def end(tag):
        nonlocal depth, notes_depth, paragraph_length, in_binary
        if tag == "p":
            result["max_paragraph_chars"] = max(result["max_paragraph_chars"], paragraph_length)
            paragraph_length = None
        if tag == "body":
            notes_depth = None
        if tag == "binary":
            in_binary = False
        depth -= 1

    def characters(text):
        nonlocal paragraph_length
        result["characters"] += len(text)
        if paragraph_length is not None:
            paragraph_length += len(text)
        if in_binary:
            result["binary_characters"] += len(text)

    parser = expat.ParserCreate(namespace_separator=" ")
    parser.StartElementHandler = lambda tag, attrs: start(tag.rsplit(" ", 1)[-1], attrs)
    parser.EndElementHandler = lambda tag: end(tag.rsplit(" ", 1)[-1])
    parser.CharacterDataHandler = characters
    sha256 = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            sha256.update(block)
            parser.Parse(block, False)
    parser.Parse(b"", True)
    result["sha256"] = sha256.hexdigest()
    return result


def write_acceptance_fixture(source, destination):
    anchor = b'<section><p id="perf-last">'
    image = b'<image l:href="#acceptance.png"/>'
    closing = b"</FictionBook>"
    binary = (b'<binary id="acceptance.png" content-type="image/png">'
              b"iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR4nGMQ92z4DwADOwHgdcP0NQAAAABJRU5ErkJggg=="
              b"</binary>")
    book = source.read_bytes()
    if book.count(anchor) != 1 or book.count(closing) != 1:
        raise ValueError(f"{source}: expected one acceptance anchor and closing FictionBook tag")
    book = book.replace(anchor, b"<section>" + image + b'<p id="perf-last">')
    destination.write_bytes(book.replace(closing, binary + closing))


def rc_png(rgb: bytes) -> bytes:
    def chunk(name: bytes, data: bytes) -> bytes:
        return struct.pack('>I', len(data)) + name + data + struct.pack('>I', zlib.crc32(name + data))
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', 1, 1, 8, 2, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress(b'\x00' + rgb)) + chunk(b'IEND', b''))


def add_rc_complex_content(path: Path, attachments: int, recovery_marker: bool = False) -> None:
    book = path.read_bytes()
    marker = b'<section><p id="perf-last">'
    ending = b'</FictionBook>'
    assert book.count(marker) == book.count(ending) == 1
    assert book.count(b'<lang>ru</lang>') == 1
    book = book.replace(b'<lang>ru</lang>', b'<coverpage><image l:href="#rc-cover.png"/></coverpage><lang>ru</lang>', 1)
    images = [b'<binary id="rc-cover.png" content-type="image/png">' + base64.b64encode(rc_png(b'\x12\x34\x56')) + b'</binary>']
    refs = []
    for i in range(attachments):
        identifier = f'rc-attachment-{i:03}.png'.encode('ascii')
        refs.append(b'<image l:href="#' + identifier + b'"/>')
        color = bytes(((i >> 16) & 255, (i >> 8) & 255, i & 255))
        images.append(b'<binary id="' + identifier + b'" content-type="image/png">' + base64.b64encode(rc_png(color)) + b'</binary>')
    sentinel = ('<!--RC comment--> <strong>Ъ</strong>\u00a0\u202f\u2011\u00ad'.encode('utf-8'))
    # Add a new paragraph distinct from the generated workload's perf-last anchor.
    book = book.replace(marker, b'<section><p id="rc-special">' + sentinel + b'</p>' + b''.join(refs) + b'<p id="perf-last">', 1)
    book = book.replace(ending, b''.join(images) + ending, 1)
    if recovery_marker:
        anchor = b'<p id="perf-last">Last Unicode paragraph with repeated search phrase.</p>'
        assert book.count(anchor) == 1
        book = book.replace(anchor, b'<p id="perf-last">RECOVERY_CLEANUP_BASE</p>', 1)
    path.write_bytes(book)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--existing", type=Path, action="append", default=[], metavar="BOOK.fb2")
    parser.add_argument("--gutenberg-text", type=Path, action="append", default=[], metavar="BOOK.txt")
    parser.add_argument("--existing-only", action="store_true")
    parser.add_argument("--sizes", nargs="+", type=int, choices=(1, 5, 10, 20, 25, 50, 100),
                        help="Generate only the requested MiB synthetic text fixtures")
    parser.add_argument("--with-acceptance-image", action="store_true",
                        help="Also generate the synthetic 50 MiB FB2 with one referenced image")
    parser.add_argument("--rc-complex", action="store_true", help="Add a valid cover, distinct PNGs, a comment and typographic symbols to the requested RC sizes")
    parser.add_argument("--rc-attachments", type=int, default=128, help="Number of distinct images, excluding the cover (1..512)")
    parser.add_argument("--rc-recovery-marker", action="store_true", help="Replace the perf-last text with the statistics/recovery probe marker")
    args = parser.parse_args()
    if args.with_acceptance_image and (args.existing_only or (args.sizes and 50 not in args.sizes)):
        parser.error("--with-acceptance-image requires the generated 50 MiB fixture")
    if args.existing_only and not (args.existing or args.gutenberg_text):
        parser.error("--existing-only requires at least one input file")
    if args.rc_complex and (args.existing_only or args.with_acceptance_image or args.sizes is None):
        parser.error("--rc-complex requires explicit --sizes and generated fixtures only")
    if args.rc_recovery_marker and not args.rc_complex:
        parser.error("--rc-recovery-marker requires --rc-complex")
    if not 1 <= args.rc_attachments <= 512:
        parser.error("--rc-attachments must be within 1..512")
    if args.sizes and len(set(args.sizes)) != len(args.sizes):
        parser.error("Specify each size only once")
    args.output.mkdir(parents=True, exist_ok=False)
    fixtures = {f"text-{size}mib": {"target_bytes": size * 1024**2}
                for size in (args.sizes or (1, 5, 10, 25, 50, 100))}
    if args.sizes is None:
        fixtures.update({
            **{f"short-{count}p": {"paragraphs": count} for count in (10000, 50000, 100000, 250000)},
            "long-1000p": {"paragraphs": 1000, "long": True},
            "deep-1000p": {"paragraphs": 999, "deep": True},
        })
    manifest = []
    for name, options in (() if args.existing_only else fixtures.items()):
        path = args.output / f"{name}{'-complex' if args.rc_complex else ''}.fb2"
        write_fixture(path, **options)
        if args.rc_complex:
            add_rc_complex_content(path, args.rc_attachments, args.rc_recovery_marker)
        row = measure(path)
        if args.rc_complex:
            row['requested_mib'] = options['target_bytes'] // 1024**2
            row['attachments'] = args.rc_attachments + 1
            row['recovery_marker'] = args.rc_recovery_marker
        manifest.append(row)
    if args.with_acceptance_image:
        acceptance = args.output / "text-50mib-with-image.fb2"
        write_acceptance_fixture(args.output / "text-50mib.fb2", acceptance)
        manifest.append(measure(acceptance))
    for source in args.existing:
        if source.suffix.lower() != ".fb2":
            parser.error(f"Expected an FB2 input: {source}")
        path = args.output / source.name
        if path.exists():
            parser.error(f"Duplicate fixture name: {source.name}")
        shutil.copyfile(source, path)
        manifest.append(measure(path))
    for source in args.gutenberg_text:
        path = args.output / f"{source.stem}.fb2"
        if path.exists():
            parser.error(f"Duplicate fixture name: {path.name}")
        source_sha = import_gutenberg_text(source, path)
        manifest.append(dict(measure(path), source_sha256=source_sha))
    (args.output / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
