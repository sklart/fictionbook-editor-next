"""Verify publication identifiers and Kindle source identifiers through the actual CLI."""

import argparse
from base64 import b64decode
import json
from pathlib import Path
import subprocess
from uuid import UUID

from lxml import etree


FB = {"fb": "http://www.gribuser.ru/xml/fictionbook/2.0"}
XLINK_HREF = "{http://www.w3.org/1999/xlink}href"


def check(cli, fixtures, output):
    output.mkdir(parents=True)
    schema = etree.XMLSchema(etree.parse(cli.parent / "FictionBook.xsd"))
    cases = {
        "publication-identifiers.azw": ("B0TEST4321", "9780306406157", "KF7: Ёж и café."),
        "numeric-asin.azw": ("0306406152", "", "KF8: Їжак и café."),
        "invalid-asin.azw": ("", "", "KF7: Ёж и café."),
        "hybrid-identifiers.mobi": ("B0INNER123", "", "KF8: Їжак и café."),
    }
    for name, (asin, isbn, paragraph) in cases.items():
        source = fixtures / name
        book_path = output / (source.stem + ".fb2")
        report_path = output / (source.stem + ".json")
        subprocess.run([cli, "import", source, book_path, "--report", report_path],
                       check=True, timeout=30, cwd=output)
        report = json.loads(report_path.read_text(encoding="utf-8-sig"))
        row, = report["jobs"]
        assert row["status"] == "success", row
        assert row["message"] == (f"ASIN: {asin}" if asin else ""), row
        book = etree.parse(book_path)
        schema.assertValid(book)
        description = book.find("./fb:description", namespaces=FB)
        assert description.xpath("string(fb:publish-info/fb:isbn)", namespaces=FB) == isbn
        identifier = description.xpath("string(fb:document-info/fb:id)", namespaces=FB)
        assert UUID(identifier).int != 0 and identifier not in (asin, isbn)
        if asin:
            assert asin not in "".join(description.itertext())
        if isbn:
            assert description.xpath("string(fb:publish-info/fb:publisher)", namespaces=FB) == "Тестовое издательство"
            assert description.xpath("string(fb:publish-info/fb:year)", namespaces=FB) == "2024"
            title = description.find("./fb:title-info", namespaces=FB)
            assert title.xpath("fb:author/fb:nickname/text()", namespaces=FB) == [
                "Гарсиа Маркес, Габриэль", "Ursula K. Le Guin",
            ]
            assert not title.xpath("fb:author/fb:first-name | fb:author/fb:last-name | fb:translator", namespaces=FB)
            assert description.xpath("fb:custom-info[@info-type='Source contributor']/text()", namespaces=FB) == [
                "Редакция & архив",
            ]
        assert book.xpath("./fb:body//fb:section/fb:p/text()", namespaces=FB) == [paragraph]
        print(f"{name}: PASS")

    for name in ("publication-identifiers.azw", "cover.mobi"):
        source = fixtures / name
        book_path = output / (source.stem + "-metadata-off.fb2")
        report_path = output / (source.stem + "-metadata-off.json")
        subprocess.run([cli, "import", source, book_path, "--report", report_path,
                        "--set", "import-mobi.ImportMetadata=0"], check=True, timeout=30, cwd=output)
        row, = json.loads(report_path.read_text(encoding="utf-8-sig"))["jobs"]
        assert row["status"] == "success" and row["message"] == "Source metadata import disabled.", row
        book = etree.parse(book_path)
        schema.assertValid(book)
        description = book.find("./fb:description", namespaces=FB)
        title = description.find("./fb:title-info", namespaces=FB)
        assert title.findtext("./fb:book-title", namespaces=FB) == source.stem
        assert not title.xpath("fb:author/*/text() | fb:annotation | fb:date | fb:translator | fb:sequence", namespaces=FB)
        assert not description.xpath("fb:publish-info | fb:custom-info", namespaces=FB)
        assert UUID(description.findtext("./fb:document-info/fb:id", namespaces=FB)).int != 0
        assert not book.xpath("./fb:body/fb:title", namespaces=FB)
        paragraphs = book.xpath("./fb:body//fb:section/fb:p/text()", namespaces=FB)
        if name == "cover.mobi":
            assert paragraphs == ["Illustration."]
            cover, = title.xpath("./fb:coverpage/fb:image", namespaces=FB)
            illustration, = book.xpath("./fb:body//fb:image", namespaces=FB)
            binary, = book.xpath("./fb:binary", namespaces=FB)
            assert cover.attrib[XLINK_HREF] == illustration.attrib[XLINK_HREF] == "#" + binary.attrib["id"]
            assert b64decode(binary.text) == (fixtures / "expected-picture.png").read_bytes()
        else:
            assert paragraphs == [cases[name][2]]
        print(f"{name} with source metadata disabled: PASS")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ("cli", "fixtures", "output"):
        parser.add_argument(f"--{argument}", type=Path, required=True)
    options = parser.parse_args()
    check(options.cli.resolve(strict=True), options.fixtures.resolve(strict=True), options.output.resolve())
