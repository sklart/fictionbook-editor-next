"""Pass synthetic markup through the shipped EPUB converter and check FB2."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import subprocess
from time import perf_counter
from zipfile import ZipFile, ZipInfo

from lxml import etree


FB2 = {"fb": "http://www.gribuser.ru/xml/fictionbook/2.0"}
XHTML = "http://www.w3.org/1999/xhtml"
EXPECTED = {
    "palm.pdb": ["PalmDOC: first paragraph.", "Second paragraph."],
    "palm-copy.prc": ["PalmDOC: first paragraph.", "Second paragraph."],
    "kf7.mobi": ["KF7: Ёж и café."],
    "kf7-cp1252.azw": ["CP1252: «Café et œufs»."],
    "kf8.azw3": ["KF8: Їжак и café."],
    "hybrid.mobi": ["KF8: Їжак и café."],
}
REJECTED = {
    "unknown.prc": "unsupported-signature",
    "truncated.mobi": "short-header",
    "marker.mobi": "protected",
    "hybrid-marker.mobi": "protected",
    "hybrid-missing-boundary.mobi": "invalid-header",
    "unknown-encoding.mobi": "unsupported-encoding",
    "record-alias.mobi": "bad-record-table",
}


def create_epub(target, decoded, palm):
    parser = etree.XMLParser(resolve_entities=False, no_network=True)
    if palm:
        body = etree.Element("body")
        normalized = "\n".join(decoded.splitlines())
        for number, paragraph in enumerate(normalized.split("\n\n"), 1):
            etree.SubElement(body, "p", id=f"palm-{number}").text = paragraph
    else:
        source = etree.fromstring(decoded.encode(), parser)
        body = source.find("body")
        if source.tag != "html" or body is None:
            raise ValueError("unexpected fixture HTML")
    root = etree.Element(f"{{{XHTML}}}html", nsmap={None: XHTML})
    etree.SubElement(etree.SubElement(root, "head"), "title").text = "FBE Probe"
    root.append(body)
    with ZipFile(target, "x") as epub:
        entries = {
            "mimetype": "application/epub+zip",
            "META-INF/container.xml": """<container version="1.0"
 xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles>
 <rootfile full-path="package.opf" media-type="application/oebps-package+xml"/>
 </rootfiles></container>""",
            "package.opf": """<package xmlns="http://www.idpf.org/2007/opf"
 version="3.0" unique-identifier="id"><metadata xmlns:dc="http://purl.org/dc/elements/1.1/">
 <dc:identifier id="id">urn:fbe:mobi-probe</dc:identifier><dc:title>FBE Probe</dc:title>
 <dc:creator>FBE Test</dc:creator><dc:language>ru</dc:language>
 <meta property="dcterms:modified">2026-12-27T00:00:00Z</meta></metadata>
 <manifest><item id="body" href="book.xhtml" media-type="application/xhtml+xml"/>
 <item id="nav" href="nav.xhtml" media-type="application/xhtml+xml" properties="nav"/></manifest>
 <spine><itemref idref="body"/></spine></package>""",
            "nav.xhtml": """<html xmlns="http://www.w3.org/1999/xhtml"
 xmlns:epub="http://www.idpf.org/2007/ops"><head><title>Contents</title></head>
 <body><nav epub:type="toc"><ol><li><a href="book.xhtml">FBE Probe</a></li></ol></nav></body></html>""",
            "book.xhtml": etree.tostring(root, encoding="utf-8", xml_declaration=True),
        }
        for name, data in entries.items():
            epub.writestr(ZipInfo(name), data)


def run(arguments):
    arguments.output.mkdir(exist_ok=True, parents=True)
    schema = etree.XMLSchema(etree.parse(arguments.schema))
    cases = []
    for name in sorted(EXPECTED.keys() | REJECTED.keys()):
        source = arguments.fixtures / name
        start = perf_counter()
        result = subprocess.run([arguments.probe, source], capture_output=True, timeout=15)
        sample = {"file": name, "sha256": sha256(source.read_bytes()).hexdigest(),
                  "probe_ms": round((perf_counter() - start) * 1000, 1),
                  "exit": result.returncode, "diagnostic": result.stderr.decode().strip()}
        if name in REJECTED:
            assert result.returncode == 4 and not result.stdout
            assert sample["diagnostic"] == REJECTED[name]
        else:
            if result.returncode:
                raise RuntimeError(f"{name}: {sample['diagnostic']}")
            assert ("hybrid=1" if name == "hybrid.mobi" else "hybrid=0") in sample["diagnostic"]
            epub = arguments.output / (source.stem + ".epub")
            fb2 = epub.with_suffix(".fb2")
            create_epub(epub, result.stdout.decode("utf-8"), name.startswith("palm"))
            start = perf_counter()
            conversion = subprocess.run(
                [arguments.cli.resolve(), "import", epub.resolve(), fb2.resolve()],
                cwd=arguments.output, capture_output=True, timeout=30,
            )
            sample["import_epub_ms"] = round((perf_counter() - start) * 1000, 1)
            (arguments.output / (source.stem + ".log")).write_bytes(conversion.stdout + conversion.stderr)
            conversion.check_returncode()
            book = etree.parse(fb2)
            schema.assertValid(book)
            body = book.xpath("./fb:body//fb:section/fb:p", namespaces=FB2)
            actual = ["".join(node.itertext()) for node in body]
            assert actual == EXPECTED[name], (name, EXPECTED[name], actual)
            assert book.xpath("string(./fb:description/fb:title-info/fb:book-title)", namespaces=FB2) == "FBE Probe"
        cases.append(sample)
    return sorted(cases, key=lambda case: case["file"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("probe", "cli", "schema", "fixtures", "output"):
        parser.add_argument(f"--{option}", type=Path, required=True)
    options = parser.parse_args()
    report = run(options)
    (options.output / "observations.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
