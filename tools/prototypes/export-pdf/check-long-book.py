"""Verify a 320-page illustrated export through the Windows conversion CLI."""

import argparse
from base64 import b64encode
from hashlib import file_digest
from io import BytesIO
import json
from pathlib import Path
from signal import CTRL_BREAK_EVENT
import subprocess
from time import perf_counter, sleep

from lxml import etree
from PIL import Image, ImageDraw
import psutil
import pymupdf


FB = "{http://www.gribuser.ru/xml/fictionbook/2.0}"
XLINK = "{http://www.w3.org/1999/xlink}"
PAGE_COUNT = 320
IMAGE_INTERVAL = 8
IMAGE_COUNT = 4
IMAGE_SIZE = (2400, 1440)
BODY_TEXT = "Русский текст об экспедиции. The expedition recorded the route and returned before dawn."


def digest(path):
    with path.open("rb") as stream:
        return file_digest(stream, "sha256").hexdigest()


def write_fixture(template, target, schema):
    book = etree.parse(template)
    body = book.find(FB + "body")
    body.clear()
    for chapter in range(1, PAGE_COUNT + 1):
        section = etree.SubElement(body, FB + "section", id=f"chapter-{chapter:03d}")
        title = etree.SubElement(section, FB + "title")
        etree.SubElement(title, FB + "p").text = f"Глава {chapter:03d}"
        etree.SubElement(section, FB + "p").text = f"BLOCK{chapter:03d} {BODY_TEXT}"
        if chapter % IMAGE_INTERVAL == 0:
            image = etree.SubElement(section, FB + "image")
            image.set(XLINK + "href", f"#picture-{chapter // IMAGE_INTERVAL % IMAGE_COUNT}.png")
    for index in range(IMAGE_COUNT):
        image = Image.new("RGBA", IMAGE_SIZE, (28, 53 + index * 36, 98, 255))
        draw = ImageDraw.Draw(image)
        for offset in range(0, IMAGE_SIZE[0], 24):
            alpha = 96 if offset % 48 == 0 else 255
            draw.rectangle((offset, 150 + index * 60, offset + 10, IMAGE_SIZE[1] - 200),
                           fill=(234, 212, 147, alpha))
        with BytesIO() as data:
            image.save(data, format="PNG")
            encoded = b64encode(data.getvalue()).decode("ascii")
        binary = etree.SubElement(book.getroot(), FB + "binary", id=f"picture-{index}.png")
        binary.set("content-type", "image/png")
        binary.text = encoded
    schema.assertValid(book)
    book.write(target, encoding="UTF-8", xml_declaration=True)


def command(cli, source, destination, report):
    return [cli, "export", source, "--format", "pdf", "--output-file", destination,
            "--report", report, "--set", "export-pdf.PagePreset=a5", "--set", "export-pdf.ChapterBreak=page",
            "--set", "export-pdf.ImageQuality=original", "--set", "export-pdf.IncludeCover=0",
            "--set", "export-pdf.IncludeTitlePage=0", "--set", "export-pdf.IncludeToc=0",
            "--set", "export-pdf.IncludePageNumbers=0"]


def export_book(cli, source, output, timeout):
    destination = output / "long-book.pdf"
    report = output / "conversion.json"
    log_path = output / "cli.txt"
    sampled_tree_working_set = 0
    peak_worker_working_set = 0
    peak_worker_commit = 0
    start = perf_counter()
    with log_path.open("wb") as log, subprocess.Popen(
        command(cli, source, destination, report),
        cwd=output, stdout=log, stderr=subprocess.STDOUT,
    ) as process:
        try:
            monitored = psutil.Process(process.pid)
            while process.poll() is None:
                try:
                    workers = monitored.children(recursive=True)
                except psutil.NoSuchProcess:
                    if process.poll() is None:
                        raise
                    break
                sample = 0
                for member in [monitored, *workers]:
                    try:
                        memory = member.memory_info()
                    except psutil.NoSuchProcess:
                        continue
                    sample += memory.rss
                    if member.pid != process.pid:
                        peak_worker_working_set = max(peak_worker_working_set, memory.peak_wset)
                        peak_worker_commit = max(peak_worker_commit, memory.peak_pagefile)
                sampled_tree_working_set = max(sampled_tree_working_set, sample)
                if perf_counter() - start > timeout:
                    raise TimeoutError("The PDF export exceeded the test timeout.")
                sleep(0.01)
        except BaseException:
            process.kill()
            raise
        assert process.wait() == 0, log_path.read_text(encoding="utf-8", errors="replace")
    wall_ms = round((perf_counter() - start) * 1000, 1)
    assert peak_worker_working_set > 0 and peak_worker_commit > 0, "The conversion worker was not sampled."
    job, = json.loads(report.read_text(encoding="utf-8-sig"))["jobs"]
    assert job["status"] == "success", job
    return destination, {"cli_wall_ms": wall_ms, "job_ms": job["elapsedMs"],
                         "sampled_tree_working_set_bytes": sampled_tree_working_set,
                         "peak_worker_working_set_bytes": peak_worker_working_set,
                         "peak_worker_commit_bytes": peak_worker_commit}


def verify_pdf(path):
    with pymupdf.open(path) as book:
        assert len(book) == PAGE_COUNT
        expected_outline = [[1, f"Глава {chapter:03d}", chapter] for chapter in range(1, PAGE_COUNT + 1)]
        assert book.get_toc() == expected_outline
        pages_with_images = 0
        for number, page in enumerate(book, start=1):
            assert abs(page.rect.width - 148 / 25.4 * 72) <= 0.1
            assert abs(page.rect.height - 210 / 25.4 * 72) <= 0.1
            text = " ".join(page.get_text().split())
            assert text == f"Глава {number:03d} BLOCK{number:03d} {BODY_TEXT}", (number, text)
            images = page.get_image_info()
            if number % IMAGE_INTERVAL == 0:
                image, = images
                assert (image["width"], image["height"]) == IMAGE_SIZE, number
                bounds = pymupdf.Rect(image["bbox"])
                assert page.rect.contains(bounds), number
                assert abs(bounds.width / bounds.height - IMAGE_SIZE[0] / IMAGE_SIZE[1]) < 0.001
                pages_with_images += 1
            else:
                assert not images, number
        return {"pages": PAGE_COUNT, "bookmarks": len(expected_outline), "pages_with_images": pages_with_images}


def check_cancel(cli, source, destination, timeout):
    pdf_hash = digest(destination)
    output = destination.parent
    report = output / "cancel-conversion.json"
    args = command(cli, source, destination, report) + ["--overwrite"]
    with (output / "cancel-cli.txt").open("wb") as log, subprocess.Popen(
        args, cwd=output, stdout=log, stderr=subprocess.STDOUT,
        creationflags=subprocess.CREATE_NEW_PROCESS_GROUP,
    ) as process:
        deadline = perf_counter() + timeout
        try:
            while process.poll() is None and perf_counter() < deadline:
                # The writer opens its transaction file after layout succeeds.
                if next(output.glob(".fbe-convert-*/files/fbe*.tmp"), None):
                    start = perf_counter()
                    process.send_signal(CTRL_BREAK_EVENT)
                    assert process.wait(timeout=timeout) == 4, "Expected the CLI cancellation exit code."
                    elapsed = round((perf_counter() - start) * 1000, 1)
                    break
                sleep(0.005)
            else:
                raise AssertionError("The PDF writer's temporary file was not observed.")
        except BaseException:
            process.kill()
            raise
    status = json.loads(report.read_text(encoding="utf-8-sig"))
    job, = status["jobs"]
    assert status["cancelled"] and job["status"] == "cancelled", status
    assert not list(output.glob(".fbe-convert-*")), "Cancellation left a staging directory."
    assert digest(destination) == pdf_hash, "Cancellation changed the prior PDF."
    return {"cancel_exit": process.returncode, "cancel_wall_ms": elapsed, "prior_pdf_sha256": pdf_hash}


def main(cli, template, schema, output, timeout, cancel):
    output.mkdir(parents=True)
    source = output / "long-book.fb2"
    write_fixture(template, source, etree.XMLSchema(etree.parse(schema)))
    source_hash = digest(source)
    pdf, measurements = export_book(cli, source, output, timeout)
    counts = verify_pdf(pdf)
    assert digest(source) == source_hash, "The converter changed the source FB2."
    modules = [cli, *(cli.parent / "Plugins" / name for name in ("ExportPDF.dll", "cairo-2.dll"))]
    metrics = {"fb2_bytes": source.stat().st_size, "fb2_sha256": source_hash,
               "pdf_bytes": pdf.stat().st_size, "unique_source_images": IMAGE_COUNT, **measurements, **counts,
               "runtime_sha256": {str(path.relative_to(cli.parent)): digest(path) for path in modules}}
    if cancel:
        metrics.update(check_cancel(cli, source, pdf, timeout))
        assert digest(source) == source_hash, "Cancellation changed the source FB2."
    (output / "measurements.json").write_text(json.dumps(metrics, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(metrics, indent=2))


if __name__ == "__main__":
    root = Path(__file__).resolve().parents[3]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--timeout", type=float, default=45)
    parser.add_argument("--check-cancel", action="store_true", help="Send Ctrl+Break from an attached Windows console.")
    options = parser.parse_args()
    main(options.cli.resolve(strict=True), root / "tools/tests/fb2-validate-valid-smoke.fb2",
         root / "runtime/FictionBook.xsd", options.output.resolve(), options.timeout, options.check_cancel)
