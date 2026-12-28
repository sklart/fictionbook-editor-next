"""Verify manifest discovery and real CLI activation of ImportMOBI."""

import argparse
from hashlib import sha256
import json
from os import environ
from pathlib import Path
import shutil
import subprocess

from lxml import etree


FB2 = {"fb": "http://www.gribuser.ru/xml/fictionbook/2.0"}
EXPECTED = {
    "palm.pdb": ["PalmDOC: first paragraph.", "Second paragraph."],
    "palm-копия книги.prc": ["PalmDOC: first paragraph.", "Second paragraph."],
    "kf7.mobi": ["KF7: Ёж и café."],
    "kf7-implicit-mbp.mobi": ["Before break.", "After break."],
    "kf7-declared-mbp.mobi": ["Before break.", "After break."],
    "kf7-cp1252.azw": ["CP1252: «Café et œufs»."],
    "kf8.azw3": ["KF8: Їжак и café."],
    "kf8-stale-boundary.azw3": ["KF8: Їжак и café."],
    "reflow-layout.azw3": ["KF8: Їжак и café."],
    "hybrid.mobi": ["KF8: Їжак и café."],
    "cover.mobi": ["Illustration."],
}
REJECTED = (
    "marker.mobi", "hybrid-marker.mobi", "hybrid-missing-boundary.mobi",
    "record-alias.mobi", "truncated.mobi", "unknown-encoding.mobi", "unknown.prc",
    "unsupported-resource.mobi", "fixed-layout.azw3", "hybrid-fixed-layout.mobi", "hybrid-fixed-legacy.mobi",
    "kf8-actual-boundary.azw3",
)


def verify_diagnostic_files(run, output, runtime, fixtures, schema):
    diagnostics = runtime / "ProfileA" / "Diagnostics" / "ImportMOBI"
    assert not diagnostics.exists()
    source = (fixtures / "cover.mobi").resolve(strict=True)
    original = source.read_bytes()
    target = output / "diagnostic-source.fb2"
    settings = ("--set", "import-mobi.WriteImportLog=1", "--set", "import-mobi.SaveFb2Copy=true")
    report = output / "diagnostic-source.json"
    run("import", source, target, "--format", "mobi", "--report", report, *settings).check_returncode()
    log, = diagnostics.glob("*.ImportMOBI.log")
    copy, = diagnostics.glob("*.imported.fb2")
    assert report.exists() and log.name in report.read_text(encoding="utf-8-sig")
    assert copy.read_bytes() == target.read_bytes() and source.read_bytes() == original
    schema.assertValid(etree.parse(copy))
    text = log.read_text(encoding="utf-8")
    for field in ("format=kf7", "probe=ok", "package=ok", "result=0x0", "reading_ms=", "extracting_ms=", "converting_ms="):
        assert field in text, text
    assert "FBE Probe" not in text and "Illustration" not in text and str(source) not in text

    protected = (fixtures / "marker.mobi").resolve(strict=True)
    refused = run("import", protected, target, "--format", "mobi", "--overwrite", "--no-report", *settings)
    assert refused.returncode == 5
    failure_log, = set(diagnostics.glob("*.ImportMOBI.log")) - {log}
    assert "probe=protected" in failure_log.read_text(encoding="utf-8")
    assert set(diagnostics.iterdir()) == {log, copy, failure_log}
    assert target.read_bytes() == copy.read_bytes()

    before = set(diagnostics.iterdir())
    font = fixtures / "unsupported-resource.mobi"
    refused = run("import", font, target, "--format", "mobi", "--overwrite", "--no-report", *settings)
    assert refused.returncode == 5
    font_log, = set(diagnostics.iterdir()) - before
    assert "package=unsupported-font" in font_log.read_text(encoding="utf-8")
    assert target.read_bytes() == copy.read_bytes()

    for setting, suffix in (("WriteImportLog", ".ImportMOBI.log"), ("SaveFb2Copy", ".imported.fb2")):
        before = set(diagnostics.iterdir())
        run("import", source, target, "--format", "mobi", "--overwrite", "--no-report",
            "--set", f"import-mobi.{setting}=1").check_returncode()
        artifact, = set(diagnostics.iterdir()) - before
        assert artifact.name.endswith(suffix)
        if setting == "SaveFb2Copy":
            assert artifact.read_bytes() == target.read_bytes()

    backed_up = diagnostics.with_name("verified-artifacts")
    diagnostics.rename(backed_up)
    diagnostics.write_bytes(b"sentinel")
    unavailable_report = output / "diagnostics-unavailable.json"
    unavailable = run("import", source, target, "--format", "mobi", "--overwrite",
                      "--report", unavailable_report, *settings)
    assert unavailable.returncode == 1, (unavailable.stdout, unavailable.stderr)
    assert "Could not save the requested import diagnostic files." in unavailable_report.read_text(encoding="utf-8-sig")
    schema.assertValid(etree.parse(target))
    assert diagnostics.read_bytes() == b"sentinel" and source.read_bytes() == original


def verify_localized_reports(cli, output, fixtures):
    languages = ("en-US", "ru-RU", "uk-UA", "de-DE", "fr-FR", "es-ES", "it-IT", "pl-PL", "pt-PT", "nl-NL", "cs-CZ", "bg-BG")
    protected = (fixtures / "marker.mobi").resolve(strict=True)
    source = (fixtures / "cover.mobi").resolve(strict=True)
    fixed_layout = (fixtures / "hybrid-fixed-layout.mobi").resolve(strict=True)
    rejection_messages = {
        (fixtures / filename).resolve(strict=True): key
        for filename, key in (
            ("truncated.mobi", "invalid_header"),
            ("hybrid-missing-boundary.mobi", "invalid_header"),
            ("record-alias.mobi", "invalid_record_table"),
            ("unknown-encoding.mobi", "unsupported_encoding"),
            ("unsupported-resource.mobi", "unsupported_font"),
            ("unsupported-media.mobi", "unsupported_media"),
        )
    }
    originals = {book: book.read_bytes() for book in (protected, source, fixed_layout, *rejection_messages)}
    broken_images = {fixtures / name: resource for name, resource in (
        ("missing-image.mobi", "resource00001.dat"),
        ("damaged-image.mobi", "resource00000.dat"),
    )}
    image_sources = {path: path.read_bytes() for path in broken_images}
    schema = etree.XMLSchema(etree.parse(cli.parent / "FictionBook.xsd"))
    for locale in languages:
        localized = output / locale
        localized.mkdir(parents=True)
        strings = json.loads((cli.parent / "Lang" / locale / "fbe.json").read_text(encoding="utf-8-sig"))["strings"]
        epub_strings = json.loads(
            (cli.parent / "Lang" / locale / "import-epub.json").read_text(encoding="utf-8-sig"))["strings"]
        environment = dict(environ, FBE_NEXT_UI_LOCALE=locale)

        def import_book(book, name, *settings):
            target = localized / f"{name}.fb2"
            report = localized / f"{name}.json"
            result = subprocess.run([cli, "import", book, target, "--format", "mobi", "--report", report, *settings],
                                    cwd=localized, env=environment, capture_output=True, timeout=30)
            [job] = json.loads(report.read_text(encoding="utf-8-sig"))["jobs"]
            return result.returncode, job["message"], target

        status, message, target = import_book(protected, "protected")
        assert status == 5 and not target.exists() and strings["fbe.import_mobi.protected"] in message, (locale, message)
        status, message, target = import_book(fixed_layout, "fixed-layout", "--set", "import-mobi.AllowKf7Fallback=1")
        assert status == 5 and not target.exists() and strings["fbe.import_mobi.fixed_layout"] in message, (locale, message)
        for book, key in rejection_messages.items():
            status, message, target = import_book(book, book.stem)
            assert status == 5 and not target.exists(), (locale, book.name, status)
            assert strings[f"fbe.import_mobi.report.{key}"] in message, (locale, book.name, message)
        status, message, target = import_book(source, "invalid-profile", "--set", "import-mobi.SvgMode=invalid")
        assert status == 5 and not target.exists() and strings["fbe.import_mobi.report.invalid_profile"] in message, (locale, message)
        status, message, target = import_book(source, "options", "--set", "import-mobi.ImportCover=0",
                                               "--set", "import-mobi.ImportNotes=0", "--set", "import-mobi.PreserveLinks=0",
                                               "--set", "import-mobi.SvgMode=skip")
        assert status == 0 and target.is_file(), (locale, message)
        assert all(strings[f"fbe.import_mobi.report.skip_{group}"] in message
                   for group in ("cover", "notes", "links", "svg")), (locale, message)
        for book, resource in broken_images.items():
            status, message, target = import_book(book.resolve(), book.stem)
            assert status == 1 and epub_strings["import_epub.runtime.image_resource_unresolved"] in message, (locale, message)
            assert resource in message, (locale, message)
            converted = etree.parse(target)
            schema.assertValid(converted)
            paragraphs = converted.xpath("/fb:FictionBook/fb:body/fb:section/fb:p/text()", namespaces=FB2)
            assert paragraphs == ["Текст перед иллюстрацией.", "Текст после иллюстрации."]
            assert not converted.xpath("//fb:image | //fb:binary", namespaces=FB2)
    assert all(book.read_bytes() == original for book, original in originals.items())
    assert all(path.read_bytes() == original for path, original in image_sources.items())


def verify_mixed_mobi_batch(run, fixtures, output, schema):
    names = ("kf7.mobi", "truncated.mobi", "kf7-cp1252.azw", "kf8.azw3", "palm-копия книги.prc", "palm.pdb")
    sources = [(fixtures / name).resolve(strict=True) for name in names]
    original = {source: sha256(source.read_bytes()).digest() for source in sources}
    report = output / "mixed-mobi-batch.json"
    destination = output / "mixed-mobi-batch"
    result = run("import", *sources, "--output", destination, "--report", report)
    assert result.returncode == 2, (result.stdout, result.stderr)
    jobs = json.loads(report.read_text(encoding="utf-8-sig"))["jobs"]
    assert len(jobs) == len(sources) and {Path(job["source"]) for job in jobs} == set(sources)
    assert [Path(job["source"]).name for job in jobs if job["status"] == "error"] == ["truncated.mobi"]
    assert not (destination / "truncated.fb2").exists()
    for source in sources:
        assert sha256(source.read_bytes()).digest() == original[source]
        if source.name not in EXPECTED:
            continue
        book = etree.parse(destination / source.with_suffix(".fb2").name)
        schema.assertValid(book)
        paragraphs = book.xpath("./fb:body//fb:section/fb:p", namespaces=FB2)
        assert ["".join(node.itertext()) for node in paragraphs] == EXPECTED[source.name]


def verify(arguments):
    arguments.output.mkdir(parents=True)
    original_cli = arguments.cli.resolve(strict=True)
    output = arguments.output.resolve()
    schema = etree.XMLSchema(etree.parse(arguments.schema))

    def isolated_runtime(name, modules=None):
        directory = output / name
        plugins = directory / "Plugins"
        plugins.mkdir(parents=True)
        shutil.copy2(original_cli, directory)
        (directory / "portable.ini").write_text("[Portable]\nDataPath=ProfileA\n", encoding="ascii")
        for dependency in original_cli.parent.iterdir():
            if dependency.is_file() and dependency.suffix.lower() in (".dll", ".xsd"):
                shutil.copy2(dependency, directory)
        originals = original_cli.parent / "Plugins"
        if modules is None:
            shutil.copytree(originals, plugins, dirs_exist_ok=True)
        else:
            shutil.copy2(originals / "plugins.json", plugins)
            for module in modules:
                shutil.copy2(originals / module, plugins)
        return directory / original_cli.name

    cli = isolated_runtime("runtime")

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
            palmdoc = name.startswith("palm")
            assert result.returncode == (1 if palmdoc else 0), (name, result.stdout, result.stderr)
            book = etree.parse(destination)
            schema.assertValid(book)
            if palmdoc:
                assert book.xpath("//fb:title-info/fb:lang/text()", namespaces=FB2) == ["und"]
            paragraphs = book.xpath("./fb:body//fb:section/fb:p", namespaces=FB2)
            assert ["".join(node.itertext()) for node in paragraphs] == EXPECTED[name]
        else:
            assert result.returncode != 0
            if name == "marker.mobi":
                assert destination.read_bytes() == b"Previous output"
            else:
                assert not destination.exists()
        cases.append({"source": name, "cliExit": result.returncode})

    verify_diagnostic_files(run, output, cli.parent, arguments.fixtures, schema)
    verify_mixed_mobi_batch(run, arguments.fixtures, output, schema)

    damaged = (arguments.fixtures / "hybrid-damaged-kf8.mobi").resolve(strict=True)
    damaged_bytes = damaged.read_bytes()
    fallback = output / "hybrid-kf7.fb2"
    fallback.write_bytes(b"Previous output")
    refused = run("import", damaged, fallback, "--format", "mobi", "--overwrite", "--no-report")
    assert refused.returncode == 5 and fallback.read_bytes() == b"Previous output"
    fallback_report = output / "hybrid-kf7.json"
    allowed = run("import", damaged, fallback, "--format", "mobi", "--overwrite", "--report", fallback_report,
                  "--set", "import-mobi.AllowKf7Fallback=1")
    assert allowed.returncode == 1, (allowed.stdout, allowed.stderr)
    schema.assertValid(etree.parse(fallback))
    text = etree.parse(fallback).xpath("//fb:body//fb:section/fb:p/text()", namespaces=FB2)
    assert text == EXPECTED["kf7.mobi"] and damaged.read_bytes() == damaged_bytes
    assert "KF8 text could not be decoded. Imported the KF7 part." in fallback_report.read_text(encoding="utf-8-sig")

    fixed_layout = (arguments.fixtures / "hybrid-fixed-layout.mobi").resolve(strict=True)
    previous = fallback.read_bytes()
    refused = run("import", fixed_layout, fallback, "--format", "mobi", "--overwrite", "--no-report",
                  "--set", "import-mobi.AllowKf7Fallback=1")
    assert refused.returncode == 5 and fallback.read_bytes() == previous

    cover = (arguments.fixtures / "cover.mobi").resolve(strict=True)
    original = etree.parse(output / "cover.fb2")
    assert original.xpath("//fb:image", namespaces=FB2)
    text_only = output / "text-only.fb2"
    report = output / "text-only.json"
    result = run("import", cover, text_only, "--format", "mobi", "--report", report,
                 "--set", "import-mobi.ImportImages=0", "--set", "import-mobi.ImportCover=false")
    if result.returncode:
        raise RuntimeError((result.stdout + result.stderr).decode("utf-8", errors="replace"))
    book = etree.parse(text_only)
    schema.assertValid(book)
    assert not book.xpath("//fb:image | //fb:binary", namespaces=FB2)
    report_text = report.read_text(encoding="utf-8-sig")
    assert "Cover import disabled." in report_text and "Illustration import disabled." in report_text

    chapters = (arguments.fixtures / "chapters.mobi").resolve(strict=True)
    profile = output / "structure.json"
    profile.write_text(json.dumps({"schemaVersion": 1, "converters": {
        "import-mobi": {"SectionMode": "toc", "SvgMode": "skip"},
    }}), encoding="utf-8")
    for mode, nested in (("auto", True), ("flat", False), ("toc", False)):
        destination = output / f"chapters-{mode}.fb2"
        override = ("--set", f"import-mobi.SectionMode={mode}") if mode != "toc" else ()
        result = run("import", chapters, destination, "--format", "mobi", "--no-report", "--profile", profile,
                     *override)
        result.check_returncode()
        book = etree.parse(destination)
        schema.assertValid(book)
        assert bool(book.xpath("//fb:body//fb:section/fb:section", namespaces=FB2)) == nested
        assert book.xpath("//fb:body//fb:section/fb:p/text()", namespaces=FB2) == [
            "Chapter text.", "Subsection text.", "Other text.",
        ]
    for mode in ("keep", "png", "jpeg", "skip"):
        destination = output / f"svg-mode-{mode}.fb2"
        result = run("import", cover, destination, "--format", "mobi", "--no-report",
                     "--set", f"import-mobi.SvgMode={mode}")
        result.check_returncode()
        book = etree.parse(destination)
        schema.assertValid(book)
        assert book.xpath("//fb:image", namespaces=FB2)

    previous = text_only.read_bytes()
    for setting in ("AllowKf7Fallback=2", "Unknown=0", "SectionMode=1", "SectionMode=guess", "SvgMode=gif"):
        result = run("import", cover, text_only, "--format", "mobi", "--no-report",
                     "--overwrite", "--set", f"import-mobi.{setting}")
        assert result.returncode != 0
        assert b"Invalid or unsupported MOBI settings." in result.stdout + result.stderr
        assert text_only.read_bytes() == previous

    settings = cli.parent / "ProfileA" / "Settings" / "Plugins" / "import-mobi.json"
    assert not settings.exists()
    settings.parent.mkdir(parents=True)
    saved_settings = json.dumps({"schemaVersion": 1, "values": {"ImportImages": 0, "ImportCover": 0}}).encode()
    settings.write_bytes(saved_settings)
    overrides = output / "image-profile.json"
    overrides.write_text(json.dumps({"schemaVersion": 1, "converters": {
        "import-mobi": {"ImportImages": 1},
    }}), encoding="utf-8")
    for label, args, image in (
        ("stored", (), False),
        ("profile", ("--profile", overrides), True),
        ("set", ("--profile", overrides, "--set", "import-mobi.ImportImages=0"), False),
    ):
        destination = output / f"precedence-{label}.fb2"
        run("import", cover, destination, "--format", "mobi", "--no-report", *args).check_returncode()
        book = etree.parse(destination)
        schema.assertValid(book)
        assert bool(book.xpath("//fb:body//fb:image", namespaces=FB2)) == image
        assert not book.xpath("//fb:coverpage/fb:image", namespaces=FB2)
        assert settings.read_bytes() == saved_settings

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

    no_decoder = isolated_runtime("without-decoder", ["ImportMOBI.dll", "ImportEPUB.dll"])
    discovery = run("--formats", executable=no_decoder)
    discovery.check_returncode()
    assert b"import epub (.epub)" in discovery.stdout
    result = run("import", cover, text_only, "--format", "mobi", "--overwrite", "--no-report",
                 executable=no_decoder)
    assert result.returncode != 0 and text_only.read_bytes() == previous
    assert b"A dependency of the conversion plug-in is missing" in result.stdout + result.stderr
    (output / "without-decoder.log").write_bytes(result.stdout + result.stderr)
    if arguments.runtime_lang:
        localized = isolated_runtime("localized-runtime")
        shutil.copytree(arguments.runtime_lang, localized.parent / "Lang")
        verify_localized_reports(localized, output / "localized-reports", arguments.fixtures)
    (output / "observations.json").write_text(json.dumps(cases, indent=2), encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("cli", "schema", "fixtures", "output"):
        parser.add_argument(f"--{option}", type=Path, required=True)
    parser.add_argument("--runtime-lang", type=Path, help="Generated Lang directory for report localization checks")
    verify(parser.parse_args())
