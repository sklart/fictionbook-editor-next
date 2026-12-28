"""Pass synthetic markup through the shipped EPUB converter and check FB2."""

import argparse
import base64
from hashlib import sha256
import json
from pathlib import Path
import subprocess
from time import perf_counter

from lxml import etree


FB2 = {"fb": "http://www.gribuser.ru/xml/fictionbook/2.0"}
EXPECTED = {
    "palm.pdb": ["PalmDOC: first paragraph.", "Second paragraph."],
    "palm-копия книги.prc": ["PalmDOC: first paragraph.", "Second paragraph."],
    "kf7.mobi": ["KF7: Ёж и café."],
    "kf7-cp1252.azw": ["CP1252: «Café et œufs»."],
    "kf8.azw3": ["KF8: Їжак и café."],
    "hybrid.mobi": ["KF8: Їжак и café."],
    "cover.mobi": ["Illustration."],
}
REJECTED = {
    "unknown.prc": "unsupported-signature",
    "truncated.mobi": "short-header",
    "marker.mobi": "protected",
    "hybrid-marker.mobi": "protected",
    "hybrid-missing-boundary.mobi": "invalid-header",
    "unknown-encoding.mobi": "unsupported-encoding",
    "record-alias.mobi": "bad-record-table",
    "unsupported-resource.mobi": "unsupported-content",
}


def run(arguments):
    arguments.output.mkdir(exist_ok=True, parents=True)
    scratch = arguments.output / "scratch"
    scratch.mkdir()
    schema = etree.XMLSchema(etree.parse(arguments.schema))
    cases = []
    for name in sorted(EXPECTED.keys() | REJECTED.keys()):
        source = arguments.fixtures / name
        source_hash = sha256(source.read_bytes()).hexdigest()
        start = perf_counter()
        fb2 = arguments.output / (source.stem + ".fb2")
        flags = ["--expanded"] if arguments.expanded else []
        result = subprocess.run(
            [arguments.driver, arguments.importer, source, scratch, fb2, *flags],
            capture_output=True, timeout=30,
        )
        assert not any(scratch.iterdir())
        assert sha256(source.read_bytes()).hexdigest() == source_hash
        sample = {"file": name, "sha256": source_hash,
                  "convert_ms": round((perf_counter() - start) * 1000, 1),
                  "exit": result.returncode, "diagnostic": result.stderr.decode().strip()}
        if name in REJECTED:
            expected_exit = 5 if name == "unsupported-resource.mobi" else 4
            assert result.returncode == expected_exit and not result.stdout
            assert not fb2.exists()
            assert sample["diagnostic"].split()[0] == REJECTED[name]
        else:
            if result.returncode:
                raise RuntimeError(f"{name}: {sample['diagnostic']}")
            assert ("hybrid=1" if name == "hybrid.mobi" else "hybrid=0") in sample["diagnostic"]
            metrics = dict(pair.split("=", 1) for pair in sample["diagnostic"].splitlines()[-1].split())
            sample.update({key: float(metrics[key]) for key in
                           ("source_and_staging_ms", "decode_and_stage_ms", "package_to_fb2_ms")})
            sample["peak_working_set_bytes"] = int(metrics["peak_working_set_bytes"])
            assert sample["peak_working_set_bytes"] > 0
            book = etree.parse(fb2)
            schema.assertValid(book)
            body = book.xpath("./fb:body//fb:section/fb:p", namespaces=FB2)
            actual = ["".join(node.itertext()) for node in body]
            assert actual == EXPECTED[name], (name, EXPECTED[name], actual)
            title = book.xpath("string(./fb:description/fb:title-info/fb:book-title)", namespaces=FB2)
            expected_title = {"hybrid.mobi": "Ёж KF8", "kf7-cp1252.azw": "Café"}.get(name, "FBE Probe")
            assert title == expected_title, (name, title)
            if not name.startswith("palm"):
                author = book.find("./fb:description/fb:title-info/fb:author", namespaces=FB2)
                expected_author = "Émile Test" if name == "kf7-cp1252.azw" else "FBE Test"
                assert author.xpath("fb:nickname/text()", namespaces=FB2) == [expected_author]
                language = book.xpath("string(./fb:description/fb:title-info/fb:lang)", namespaces=FB2)
                assert language == "ru"
            if name == "cover.mobi":
                links = book.xpath("//fb:image/@*[local-name()='href']", namespaces=FB2)
                assert len(links) == 2 and links[0] == links[1] and links[0].startswith("#"), links
                contents = book.xpath("./fb:binary[@id=$id]/text()", namespaces=FB2, id=links[0][1:])
                assert len(contents) == 1
                assert base64.b64decode(contents[0]) == (arguments.fixtures / "expected-picture.png").read_bytes()
        cases.append(sample)
    return sorted(cases, key=lambda case: case["file"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("driver", "importer", "schema", "fixtures", "output"):
        parser.add_argument(f"--{option}", type=Path, required=True)
    parser.add_argument("--expanded", action="store_true")
    options = parser.parse_args()
    report = run(options)
    (options.output / "observations.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
