"""Verify unencrypted libmobi 0.12 samples with real KF8 navigation and fragments."""

import argparse
import base64
from hashlib import sha256
import json
import os
from pathlib import Path
import subprocess
from struct import unpack_from
from tempfile import TemporaryDirectory

from lxml import etree


FB = {"f": "http://www.gribuser.ru/xml/fictionbook/2.0", "l": "http://www.w3.org/1999/xlink"}
SAMPLES = {
    "sample-ncx": ("bb33217f3369d8ca6c5a373ca8e21a151be5494f5de6623aa9e7f42fb5fed743", 2),
    "sample-unicode-huffdic": ("560dda58429878a64f73381ffddfcf1a59809e7c669a5222666257df8976a68f", 17480),
    "sample-unicode-uncompressed": ("9419834c41bf2e7e9ccb78a870e679d56dc4a0a380c5afae3168a2fb5827412d", 1),
}


def kindle_indexes(data, compression):
    legacy, = unpack_from(">I", data, 78)
    header_size, = unpack_from(">I", data, legacy + 20)
    exth = legacy + 16 + header_size
    assert data[exth:exth + 4] == b"EXTH"
    count, = unpack_from(">I", data, exth + 8)
    position = exth + 12
    for _ in range(count):
        tag, size = unpack_from(">II", data, position)
        if tag == 121:
            record, = unpack_from(">I", data, position + 8)
            newer, = unpack_from(">I", data, 78 + 8 * record)
            assert unpack_from(">H", data, newer) == (compression,)
            assert unpack_from(">I", data, newer + 36) == (8,)
            ncx, fragments, skeleton = unpack_from(">III", data, newer + 244)
            assert max(ncx, fragments, skeleton) < 0xffffffff
            return {"ncx": ncx, "fragments": fragments, "skeleton": skeleton, "compression": compression}
        position += size
    raise AssertionError("Missing second MOBI header")


def import_book(cli, source, output, schema, environment, options=()):
    args = [cli, "import", source, output, "--no-report", *options]
    subprocess.run(args, cwd=output.parent, env=environment, capture_output=True, check=True, timeout=30)
    assert not list(Path(environment["TEMP"]).iterdir())
    book = etree.parse(output, etree.XMLParser(resolve_entities=False, no_network=True))
    schema.assertValid(book)
    ids = book.xpath("//@id")
    assert len(set(ids)) == len(ids)
    assert all(value[1:] in ids for value in book.xpath("//@l:href", namespaces=FB) if value.startswith("#"))
    return book


def main(cli, samples, output):
    output.mkdir(parents=True)
    results, documents = {}, {}
    schema = etree.XMLSchema(etree.parse(cli.parent / "FictionBook.xsd"))
    with TemporaryDirectory(prefix="fbe-kindle-indexes-") as directory:
        environment = dict(os.environ, TEMP=directory, TMP=directory)
        for name, (digest, compression) in SAMPLES.items():
            source = samples / (name + ".mobi")
            data = source.read_bytes()
            assert sha256(data).hexdigest() == digest, source
            results[name] = kindle_indexes(data, compression)
            destination = output / (name + ".fb2")
            documents[name] = import_book(cli, source, destination, schema, environment)
            assert sha256(source.read_bytes()).hexdigest() == digest

        navigation_source = samples / "sample-ncx.mobi"
        navigation = import_book(cli, navigation_source, output / "sample-ncx-navigation.fb2", schema,
                                 environment, ["--set", "import-mobi.SectionMode=toc"])
        expected = ["Test chapter 1", "Test chapter 2", "Test subchapter 2-1", "Test subchapter 2-2"]
        for book in (documents["sample-ncx"], navigation):
            sections = book.xpath("./f:body//f:section[f:title]", namespaces=FB)
            assert [len(section.xpath("ancestor::f:section", namespaces=FB)) for section in sections] == [0, 0, 1, 1]
            assert [section.findtext("./f:title/f:p", namespaces=FB) for section in sections] == expected

    def content(book):
        sections = book.xpath("./f:body/f:section", namespaces=FB)
        assert len(sections) == 2
        markup = b"".join(etree.tostring(section, method="c14n") for section in sections)
        images = {node.attrib["id"]: sha256(base64.b64decode(node.text)).hexdigest()
                  for node in book.xpath("./f:binary", namespaces=FB)}
        assert len(images) == 2
        return markup, images

    compressed = content(documents["sample-unicode-huffdic"])
    assert compressed == content(documents["sample-unicode-uncompressed"])
    results["normalized_chapters_sha256"] = sha256(compressed[0]).hexdigest()
    results["image_hashes"] = compressed[1]
    results["ncx_headings"] = expected
    report = json.dumps(results, indent=2)
    (output / "observations.json").write_text(report + "\n", encoding="utf-8")
    print(report)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("cli", "samples", "output"):
        parser.add_argument(f"--{name}", type=Path, required=True)
    args = parser.parse_args()
    main(args.cli.resolve(strict=True), args.samples.resolve(strict=True), args.output.resolve())
