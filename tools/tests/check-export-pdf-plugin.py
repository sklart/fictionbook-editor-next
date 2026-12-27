"""Verify ExportPDF through the normal FBEConvertCLI and plugin manifest."""

import argparse
import json
from pathlib import Path
import shutil
import subprocess

import pikepdf
import pymupdf


def verify(cli, fixture, output):
    output.mkdir(parents=True)
    cli, fixture, output = cli.resolve(), fixture.resolve(), output.resolve()
    initial = fixture.read_bytes()

    def run(*arguments, executable=cli):
        return subprocess.run([executable, *arguments], cwd=output, capture_output=True, timeout=30)

    def export(target, *settings, source=fixture, executable=cli):
        return run("export", source, "--format", "pdf", "--output-file", target, "--overwrite",
                   "--no-report", *settings, executable=executable)

    formats = run("--formats")
    formats.check_returncode()
    assert b"export pdf (.pdf)" in formats.stdout
    assert b"export epub (.epub)" in formats.stdout
    profile = output / "printing.json"
    profile.write_text(json.dumps({"schemaVersion": 1, "converters": {"export-pdf": {
        "PagePreset": "a5", "ChapterBreak": "recto", "BodyFontPt": 11.5,
    }}}), encoding="utf-8")
    sizes = {
        "a5": (148, 210), "a4": (210, 297), "a6": (105, 148), "b5": (176, 250),
        "letter": (215.9, 279.4), "6x9": (152.4, 228.6), "custom": (230.5, 160.25),
    }
    checks = []
    for preset, (width, height) in sizes.items():
        target = output / f"{preset}.pdf"
        switches = ("--set", f"export-pdf.PagePreset={preset}")
        if preset == "custom":
            switches += ("--set", "export-pdf.PageWidthMm=160.25",
                         "--set", "export-pdf.PageHeightMm=230.5", "--set", "export-pdf.Landscape=true")
        result = export(target, "--profile", profile, *switches)
        if result.returncode:
            raise RuntimeError((result.stdout + result.stderr).decode("utf-8", errors="replace"))
        with pikepdf.open(target, attempt_recovery=False) as doc:
            assert doc.pdf_version == "1.7" and not doc.check_pdf_syntax()
            assert len(doc.pages) == 3
            for page in doc.pages:
                assert abs(float(page.MediaBox[2]) - width * 72 / 25.4) <= 0.1
                assert abs(float(page.MediaBox[3]) - height * 72 / 25.4) <= 0.1
        with pymupdf.open(target) as doc:
            assert [row[1:] for row in doc.get_toc()] == [["Первая глава", 1], ["Вторая глава", 3]]
            assert "العربية" in doc[0].get_text()
            assert not doc[1].get_text().strip()
            assert "Последний абзац" in doc[2].get_text()
        checks.append({"preset": preset, "widthMm": width, "heightMm": height, "pages": 3})

    existing = output / "a5.pdf"
    previous = existing.read_bytes()
    invalid = output / "table.fb2"
    invalid.write_bytes(initial.replace(b"<poem>", b"<table><tr><td>Cell</td></tr></table><poem>"))
    assert export(existing, source=invalid).returncode == 5 and existing.read_bytes() == previous
    for option in ("PagePreset=no-such-preset", "TopMarginMm=9999", "IncludeToc=1",
                   "BodyFontFamily=Nonexistent fixture font bf647d8e"):
        assert export(existing, "--set", f"export-pdf.{option}").returncode == 5
        assert existing.read_bytes() == previous
    assert fixture.read_bytes() == initial

    minimal = output / "without-pdf"
    (minimal / "Plugins").mkdir(parents=True)
    shutil.copy2(cli, minimal)
    for name in ("plugins.json", "ExportEPUB.dll"):
        shutil.copy2(cli.parent / "Plugins" / name, minimal / "Plugins")
    missing = run("--formats", executable=minimal / cli.name)
    missing.check_returncode()
    assert b"export pdf (.pdf)" not in missing.stdout and b"export epub (.epub)" in missing.stdout
    (output / "observations.json").write_text(json.dumps(checks, indent=2), encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("cli", "fixture", "output"):
        parser.add_argument(f"--{option}", type=Path, required=True)
    args = parser.parse_args()
    verify(args.cli, args.fixture, args.output)
