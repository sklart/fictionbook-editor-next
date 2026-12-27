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

    table = output / "table.fb2"
    table_pdf = output / "table.pdf"
    rows = "".join(f"<tr><td>REF-{i:03d}</td><td>Строка {i:03d}</td><td>{i:03d}</td></tr>"
                   for i in range(70))
    markup = (
        '<table><tr><th colspan="2" align="center">Табличный заголовок</th><th>Третья</th></tr>'
        '<tr><td rowspan="2" valign="bottom">Две строки</td><td>Верх</td><td>Правая</td></tr>'
        '<tr><td colspan="2">Общая правая</td></tr>'
        '<tr><td></td><td colspan="2">Текст переносится по ширине ячейки. '
        + 'Слова ' * 18 + '</td></tr>' + rows + '</table>'
    )
    table.write_bytes(initial.replace(b"<poem>", markup.encode("utf-8") + b"<poem>"))
    result = export(table_pdf, "--set", "export-pdf.PagePreset=a6", source=table)
    if result.returncode:
        raise RuntimeError((result.stdout + result.stderr).decode("utf-8", errors="replace"))
    with pikepdf.open(table_pdf, attempt_recovery=False) as doc:
        assert not doc.check_pdf_syntax()
    with pymupdf.open(table_pdf) as doc:
        pages = [page.get_text() for page in doc]
        text = "".join(pages)
        assert text.count("Две строки") == text.count("Общая правая") == 1
        assert any("Две строки" in page and "Общая правая" in page for page in pages)
        assert text.count("Слова") == 18
        assert all(text.count(f"REF-{i:03d}") == 1 for i in range(70))
        table_pages = [i for i, page in enumerate(pages) if "Табличный заголовок" in page]
        assert len(table_pages) >= 3
        for i in table_pages:
            page = doc[i]
            assert "REF-" in pages[i] or "Две строки" in pages[i]
            assert pages[i].count("Табличный заголовок") == 1
            boxes = [path["rect"] for path in page.get_drawings()]
            assert len(boxes) > 3
            assert all(page.rect.contains(box) for box in boxes)
        assert all("Табличный заголовок" in page for page in pages if "REF-" in page)
        checks.append({"tablePages": len(table_pages), "dataRows": 70})

    existing = output / "a5.pdf"
    previous = existing.read_bytes()
    invalid = output / "bad-table.fb2"
    invalid.write_bytes(initial.replace(b"<poem>", b'<table><tr><td>A</td><td rowspan="2">B</td></tr>'
                                        b'<tr><td colspan="2">Overlap</td></tr></table><poem>'))
    result = export(existing, source=invalid)
    assert result.returncode == 5 and b"invalid table grid" in result.stderr
    assert existing.read_bytes() == previous
    oversized = output / "oversized-row.fb2"
    long_row = "<table><tr><td>" + "Long cell text " * 1200 + "</td></tr></table>"
    oversized.write_bytes(initial.replace(b"<poem>", long_row.encode("ascii") + b"<poem>"))
    result = export(existing, "--set", "export-pdf.PagePreset=a6", source=oversized)
    assert result.returncode == 5 and b"does not fit the printable area" in result.stderr
    assert existing.read_bytes() == previous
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
