"""Verify that explicit fallback imports only the intact KF7 part of a hybrid."""

import argparse
import json
from pathlib import Path
import subprocess

from lxml import etree


FB = {"fb": "http://www.gribuser.ru/xml/fictionbook/2.0"}


def check(cli, fixtures, output):
    output.mkdir(parents=True)
    schema = etree.XMLSchema(etree.parse(cli.parent / "FictionBook.xsd"))
    cases = [
        ("hybrid-damaged-kf8.mobi", False, 5, "error", "", ""),
        ("hybrid-damaged-kf8.mobi", True, 1, "warning", "KF7: Ёж и café.", "Запасной KF7"),
        ("hybrid-identifiers.mobi", True, 0, "success", "KF8: Їжак и café.", "FBE Probe"),
        ("hybrid-marker.mobi", True, 5, "error", "", ""),
        ("hybrid-missing-boundary.mobi", True, 5, "error", "", ""),
    ]
    for name, enabled, exit_code, outcome, text, title in cases:
        source = fixtures / name
        prefix = output / f"{source.stem}-{int(enabled)}"
        result = prefix.with_suffix(".fb2")
        report = prefix.with_suffix(".json")
        command = [cli, "import", source, result, "--report", report]
        old_output = b"existing output sentinel"
        original_source = source.read_bytes()
        if exit_code == 5:
            result.write_bytes(old_output)
            command.append("--overwrite")
        if enabled:
            command += ["--set", "import-mobi.AllowKf7Fallback=1"]
        invocation = subprocess.run(command, cwd=output, timeout=30, capture_output=True)
        assert invocation.returncode == exit_code, (name, enabled, invocation.stderr)
        job, = json.loads(report.read_text(encoding="utf-8-sig"))["jobs"]
        assert job["status"] == outcome, job
        assert source.read_bytes() == original_source
        if exit_code == 5:
            assert result.read_bytes() == old_output
            if name == "hybrid-marker.mobi":
                assert "protected" in job["message"].lower(), job
        else:
            book = etree.parse(result)
            schema.assertValid(book)
            assert book.xpath("./fb:body//fb:section/fb:p/text()", namespaces=FB) == [text]
            assert book.findtext("./fb:description/fb:title-info/fb:book-title", namespaces=FB) == title
            if outcome == "warning":
                assert "KF8 text could not be decoded. Imported the KF7 part." in job["message"]
                assert "ASIN: B0OUTER123" in job["message"]
            else:
                assert job["message"] == "ASIN: B0INNER123"
        print(f"{name}, fallback={enabled}: PASS")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ("cli", "fixtures", "output"):
        parser.add_argument(f"--{argument}", type=Path, required=True)
    args = parser.parse_args()
    check(args.cli.resolve(strict=True), args.fixtures.resolve(strict=True), args.output.resolve())
