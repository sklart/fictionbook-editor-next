"""Verify manifest discovery and real CLI activation of ImportMOBI."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import shutil
import subprocess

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
REJECTED = (
    "marker.mobi", "hybrid-marker.mobi", "hybrid-missing-boundary.mobi",
    "record-alias.mobi", "truncated.mobi", "unknown-encoding.mobi", "unknown.prc",
    "unsupported-resource.mobi",
)


def verify(arguments):
    arguments.output.mkdir(parents=True)
    cli = arguments.cli.resolve(strict=True)
    output = arguments.output.resolve()
    schema = etree.XMLSchema(etree.parse(arguments.schema))

    def run(*args, executable=cli):
        return subprocess.run([executable, *args], cwd=output, capture_output=True, timeout=30)

    formats = run("--formats")
    formats.check_returncode()
    lines = formats.stdout.decode("utf-8").splitlines()
    for extension in (".mobi", ".azw", ".azw3", ".prc", ".pdb"):
        assert f"import mobi ({extension})" in lines, lines
    assert "import epub (.epub)" in lines
    cases = []
    for name in sorted(EXPECTED.keys() | set(REJECTED)):
        source = (arguments.fixtures / name).resolve(strict=True)
        destination = output / source.with_suffix(".fb2").name
        was = sha256(source.read_bytes()).hexdigest()
        if name == "marker.mobi":
            destination.write_bytes(b"Previous output")
        result = run("import", source, destination, "--format", "mobi", "--overwrite", "--no-report")
        assert sha256(source.read_bytes()).hexdigest() == was
        destination.with_suffix(".log").write_bytes(result.stdout + result.stderr)
        if name in EXPECTED:
            result.check_returncode()
            book = etree.parse(destination)
            schema.assertValid(book)
            paragraphs = book.xpath("./fb:body//fb:section/fb:p", namespaces=FB2)
            assert ["".join(node.itertext()) for node in paragraphs] == EXPECTED[name]
        else:
            assert result.returncode != 0
            if name == "marker.mobi":
                assert destination.read_bytes() == b"Previous output"
            else:
                assert not destination.exists()
        cases.append({"source": name, "cliExit": result.returncode})

    def isolated_runtime(name, modules):
        directory = output / name
        plugins = directory / "Plugins"
        plugins.mkdir(parents=True)
        shutil.copy2(cli, directory)
        manifest = cli.parent / "Plugins" / "plugins.json"
        shutil.copy2(manifest, plugins)
        for module in modules:
            shutil.copy2(manifest.parent / module, plugins)
        return directory / cli.name

    without_mobi = isolated_runtime("without-mobi", ["ImportEPUB.dll"])
    discovery = run("--formats", executable=without_mobi)
    discovery.check_returncode()
    assert b"import epub (.epub)" in discovery.stdout and b"import mobi (" not in discovery.stdout
    no_epub = isolated_runtime("without-epub", ["ImportMOBI.dll", "mobi.dll"])
    unavailable = output / "without-epub.fb2"
    result = run("import", (arguments.fixtures / "kf7.mobi").resolve(), unavailable,
                 "--format", "mobi", "--no-report", executable=no_epub)
    assert result.returncode != 0 and not unavailable.exists()
    assert b"Cannot load the installed EPUB conversion component." in result.stdout + result.stderr
    (output / "without-epub.log").write_bytes(result.stdout + result.stderr)
    (output / "observations.json").write_text(json.dumps(cases, indent=2), encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("cli", "schema", "fixtures", "output"):
        parser.add_argument(f"--{option}", type=Path, required=True)
    verify(parser.parse_args())
