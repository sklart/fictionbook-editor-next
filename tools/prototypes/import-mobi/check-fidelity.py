"""Verify compressed PalmDOC, KF7 filepos links, and KF8 FDST resources."""

import argparse
import base64
from hashlib import sha256
from io import BytesIO
import json
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from lxml import etree
from PIL import Image


FB = {"f": "http://www.gribuser.ru/xml/fictionbook/2.0"}
HREF = "{http://www.w3.org/1999/xlink}href"


def verify_xsd(path, schema):
    parser = etree.XMLParser(resolve_entities=False, no_network=True)
    book = etree.parse(path, parser)
    schema.assertValid(book)
    ids = book.xpath("//@id")
    assert len(set(ids)) == len(ids)
    assert all(value[1:] in ids for value in book.xpath("//@l:href", namespaces={
        "l": "http://www.w3.org/1999/xlink",
    }) if value.startswith("#"))
    return book


def confirm_palmdoc(book):
    paragraphs = book.xpath("/f:FictionBook/f:body/f:section/f:p", namespaces=FB)
    assert ["".join(node.itertext()) for node in paragraphs] == [
        "abcabc Ёж & café.", 'A literal <a filepos="0000000000"> stays text.',
    ]
    assert not book.xpath("//f:a", namespaces=FB)
    return {"paragraphs": len(paragraphs), "literal_filepos": True}


def confirm_kf7(book):
    link, = book.xpath("//f:a[text()='Переход вперёд']", namespaces=FB)
    target, = book.xpath("//*[@id=$target]", target=link.attrib[HREF][1:])
    heading, = book.xpath("//f:section/f:section/f:title/f:p[text()='Подраздел KF7']", namespaces=FB)
    elements = list(book.iter())
    assert elements.index(link) < elements.index(target) <= elements.index(heading)
    for tag, text in (("strong", "Жирный"), ("emphasis", "курсив"), ("strikethrough", "зачёркнутый"),
                      ("sup", "2"), ("sub", "3")):
        assert book.xpath(f"//f:p/f:{tag}/text()", namespaces=FB) == [text]
    cells = book.xpath("//f:table/f:tr/f:td", namespaces=FB)
    assert [cell.text for cell in cells] == ["Первая ячейка", "Вторая ячейка", "Третья ячейка"]
    assert cells[0].get("rowspan") == "2"
    assert book.xpath("//f:epigraph/*/text()", namespaces=FB) == ["Строка эпиграфа.", "Автор эпиграфа"]
    assert book.xpath("//f:cite/*/text()", namespaces=FB) == ["Текст цитаты.", "Автор цитаты"]
    subsection = heading.getparent().getparent()
    assert subsection.xpath("./f:p/text()", namespaces=FB) == [
        "Точный адрес перехода.", "4. Первый пункт", "• Вложенный пункт", "5. Следующий пункт",
    ]
    stanza_lines = [[line.xpath("string()") for line in stanza.xpath("./f:v", namespaces=FB)]
                    for stanza in subsection.xpath("./f:poem/f:stanza", namespaces=FB)]
    assert stanza_lines == [["Первая строка", "Вторая строка"], ["Третья строка", "Четвёртая строка"]]
    assert subsection.xpath(".//f:v/f:emphasis/text()", namespaces=FB) == ["Вторая строка"]
    return {"legacy_target": target.attrib["id"], "table_cells": len(cells), "stanza_lines": stanza_lines}


def confirm_kf8(book, fixtures, preserve_links=True, svg_mode="png"):
    assert book.xpath("//f:book-title/text()", namespaces=FB) == ["Структурная книга"]
    chapter, = book.xpath("/f:FictionBook/f:body[not(@name)]/f:section", namespaces=FB)
    assert chapter.xpath("./f:title/f:p/text()", namespaces=FB) == ["Глава KF8"]
    subsection, = chapter.xpath("./f:section[f:title/f:p='Подраздел KF8']", namespaces=FB)
    assert subsection.xpath(".//f:emphasis/text()", namespaces=FB) == ["Курсив из CSS"]
    assert subsection.xpath(".//f:code/text()", namespaces=FB) == ["<!doctype html>"]
    notes = chapter.xpath(".//f:a[@type='note']", namespaces=FB)
    assert len(notes) == 2 and notes[0].attrib[HREF] == notes[1].attrib[HREF]
    note, = book.xpath("//f:body[@name='notes']/f:section", namespaces=FB)
    assert notes[0].attrib[HREF] == "#" + note.attrib["id"]
    paragraph, = note.xpath("./f:p", namespaces=FB)
    assert "".join(paragraph.itertext()) == "Текст примечания. Назад"
    if preserve_links:
        jump, = chapter.xpath(".//f:a[text()='К подразделу']", namespaces=FB)
        assert jump.attrib[HREF] == "#" + subsection.attrib["id"]
        assert jump.get("type") is None
        backlink, = paragraph.xpath("./f:a", namespaces=FB)
        assert backlink.text == "Назад" and backlink.get("type") is None
        target, = chapter.xpath(".//f:p[@id=$id]", namespaces=FB, id=backlink.attrib[HREF][1:])
        assert target.xpath("./f:a[@type='note']", namespaces=FB) == notes
    else:
        assert not book.xpath("//f:a[not(@type='note')]", namespaces=FB)
        assert "".join(notes[0].getparent().itertext()).startswith("К подразделу.")
    resources = {"#" + node.attrib["id"]: base64.b64decode(node.text)
                 for node in book.xpath("/f:FictionBook/f:binary", namespaces=FB)}
    cover, = book.xpath("//f:coverpage/f:image", namespaces=FB)
    assert resources[cover.attrib[HREF]] == (fixtures / "expected-cover.jpg").read_bytes()
    inline = [node.attrib[HREF] for node in subsection.xpath(".//f:image", namespaces=FB)]
    expected_resources = 1 if svg_mode == "skip" else 2
    assert len(resources) == len(inline) == expected_resources and inline.count(cover.attrib[HREF]) == 1
    assert set(inline) == resources.keys()
    svg_size = None
    if svg_mode != "skip":
        image_id, = set(inline) - {cover.attrib[HREF]}
        svg = resources[image_id]
        binary, = book.xpath("/f:FictionBook/f:binary[@id=$id]", namespaces=FB, id=image_id[1:])
        if svg_mode == "keep":
            assert binary.get("content-type") == "image/svg+xml"
            element = etree.fromstring(svg, etree.XMLParser(resolve_entities=False, no_network=True))
            assert element.tag == "{http://www.w3.org/2000/svg}svg"
            assert (element.get("width"), element.get("height")) == ("64", "32")
            rect, = element.findall("{http://www.w3.org/2000/svg}rect")
            assert rect.get("fill") == "#326296"
        else:
            assert binary.get("content-type") == f"image/{svg_mode}"
            with Image.open(BytesIO(svg)) as image:
                assert image.format == svg_mode.upper() and image.size == (64, 32)
                tolerance = 0 if svg_mode == "png" else 5
                assert all(abs(actual - expected) <= tolerance for actual, expected in
                           zip(image.convert("RGB").getpixel((32, 16)), (50, 98, 150)))
                svg_size = list(image.size)
    return {"note_references": len(notes), "linked_backlink": preserve_links,
            "resources": len(resources), "svg_mode": svg_mode, "svg_raster_size": svg_size}


def main(cli, fixtures, output):
    output.mkdir(parents=True)
    schema = etree.XMLSchema(etree.parse(cli.parent / "FictionBook.xsd"))
    reports = {}
    with TemporaryDirectory(prefix="fbe-mobi-fidelity-") as directory:
        environment = dict(os.environ, TEMP=directory, TMP=directory, FBE_NEXT_UI_LOCALE="en-US")
        for name in ("compressed.pdb", "short-palmdoc.pdb", "legacy-filepos.prc", "legacy-start-filepos.prc", "flows.azw3",
                     "flows-legacy-css.azw3", "flows-unknown-image.azw3"):
            source = fixtures / name
            fingerprint = sha256(source.read_bytes()).hexdigest()
            destination = output / (source.stem + ".fb2")
            report_path = output / (source.stem + ".json")
            expected_error = {"short-palmdoc.pdb": "text length does not match",
                              "flows-unknown-image.azw3": "The book contains an unsupported Kindle content stream."}.get(name)
            args = [cli, "import", source, destination, "--report", report_path]
            if expected_error:
                previous = b"previous destination"
                destination.write_bytes(previous)
                args.append("--overwrite")
            result = subprocess.run(args, cwd=output, env=environment, capture_output=True, timeout=30)
            expected_exit = 5 if expected_error else 1 if name == "compressed.pdb" else 0
            assert result.returncode == expected_exit, (name, result.stdout, result.stderr)
            assert sha256(source.read_bytes()).hexdigest() == fingerprint
            assert not list(Path(directory).iterdir())
            job, = json.loads(report_path.read_text(encoding="utf-8-sig"))["jobs"]
            if expected_error:
                assert job["status"] == "error" and expected_error in job["message"], job
                assert destination.read_bytes() == previous
                reports[name] = {"diagnostic": job["message"]}
                continue
            book = verify_xsd(destination, schema)
            if name == "compressed.pdb":
                assert job["status"] == "warning" and job["message"]
                assert book.xpath("//f:title-info/f:lang/text()", namespaces=FB) == ["und"]
                reports[name] = confirm_palmdoc(book)
                reports[name]["diagnostic"] = job["message"]
            elif name == "legacy-filepos.prc":
                assert job["status"] == "success", job
                reports[name] = confirm_kf7(book)
            elif name == "legacy-start-filepos.prc":
                assert job["status"] == "success", job
                link, = book.xpath("//f:a[text()='В начало книги']", namespaces=FB)
                target, = book.xpath("//*[@id=$target]", target=link.attrib[HREF][1:])
                first, = book.xpath("//f:p[text()='Первый абзац.']", namespaces=FB)
                assert book.xpath("//f:p[text()='Абзац из Word.']", namespaces=FB)
                illustration, = book.xpath("//f:body//f:image", namespaces=FB)
                binary, = book.xpath("//f:binary[@id=$id]", namespaces=FB, id=illustration.attrib[HREF][1:])
                assert base64.b64decode(binary.text) == (fixtures / "legacy-illustration.png").read_bytes()
                elements = list(book.iter())
                assert elements.index(target) < elements.index(first) < elements.index(link)
                reports[name] = {"start_target": target.attrib["id"]}
            else:
                assert job["status"] == "success", job
                reports[name] = confirm_kf8(book, fixtures)
                if name != "flows.azw3":
                    continue
                plain = output / "flows-links-disabled.fb2"
                result = subprocess.run([cli, "import", source, plain, "--set", "import-mobi.PreserveLinks=0"],
                                        cwd=output, env=environment, capture_output=True, timeout=30)
                assert result.returncode == 0, (result.stdout, result.stderr)
                assert sha256(source.read_bytes()).hexdigest() == fingerprint
                assert not list(Path(directory).iterdir())
                reports["flows.azw3 links disabled"] = confirm_kf8(
                    verify_xsd(plain, schema), fixtures, preserve_links=False)
                for mode in ("keep", "jpeg", "skip"):
                    destination = output / f"flows-svg-{mode}.fb2"
                    report_path = output / f"flows-svg-{mode}.json"
                    result = subprocess.run([cli, "import", source, destination, "--report", report_path,
                                             "--set", f"import-mobi.SvgMode={mode}"],
                                            cwd=output, env=environment, capture_output=True, timeout=30)
                    assert result.returncode == 0, (mode, result.stdout, result.stderr)
                    job, = json.loads(report_path.read_text(encoding="utf-8-sig"))["jobs"]
                    assert job["status"] == "success"
                    assert ("SVG import disabled." in job["message"]) == (mode == "skip")
                    reports[f"flows.azw3 svg {mode}"] = confirm_kf8(
                        verify_xsd(destination, schema), fixtures, svg_mode=mode)
                    assert sha256(source.read_bytes()).hexdigest() == fingerprint
                    assert not list(Path(directory).iterdir())
    summary = json.dumps(reports, indent=2)
    (output / "observations.json").write_text(summary + "\n", encoding="utf-8")
    print(summary)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("cli", "fixtures", "output"):
        parser.add_argument(f"--{name}", type=Path, required=True)
    args = parser.parse_args()
    main(args.cli.resolve(strict=True), args.fixtures.resolve(strict=True), args.output.resolve())
