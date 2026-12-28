"""Verify large-book fidelity and record ImportMOBI CLI resource usage on Windows."""

import argparse
import base64
from hashlib import file_digest, sha256
from itertools import chain
import json
import os
from pathlib import Path
from shutil import disk_usage
from signal import CTRL_BREAK_EVENT
import subprocess
from tempfile import TemporaryDirectory
from time import perf_counter, sleep

from lxml import etree
import psutil


FB = {"fb": "http://www.gribuser.ru/xml/fictionbook/2.0"}
XLINK_HREF = "{http://www.w3.org/1999/xlink}href"


def file_hash(path):
    with path.open("rb") as stream:
        return file_digest(stream, "sha256").hexdigest()


def temporary_epubs(scratch):
    return chain(scratch.glob("fmo*.tmp"), scratch.glob(".fbe-convert-*-temp/fmo*.tmp"))


def convert(cli, source, output, scratch):
    destination = output / "large-book.fb2"
    report = output / "conversion.json"
    environment = dict(os.environ, TEMP=str(scratch), TMP=str(scratch))
    sampled_tree_working_set = 0
    peak_worker_working_set = 0
    peak_worker_commit = 0
    largest_temporary_epub = 0
    start = perf_counter()
    with (output / "cli.txt").open("wb") as log, subprocess.Popen(
        [cli, "import", source, destination, "--report", report],
        cwd=output, env=environment, stdout=log, stderr=subprocess.STDOUT,
    ) as process:
        try:
            monitored = psutil.Process(process.pid)
            while process.poll() is None:
                try:
                    workers = monitored.children(recursive=True)
                except psutil.NoSuchProcess:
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
                for path in temporary_epubs(scratch):
                    try:
                        largest_temporary_epub = max(largest_temporary_epub, path.stat().st_size)
                    except FileNotFoundError:
                        pass
                if perf_counter() - start > 30:
                    raise TimeoutError("The multi-record book exceeded the test timeout.")
                sleep(0.01)
        except BaseException:
            process.kill()
            raise
        assert process.wait() == 0, (output / "cli.txt").read_text(encoding="utf-8", errors="replace")
    wall_ms = round((perf_counter() - start) * 1000, 1)
    assert peak_worker_working_set > 0 and peak_worker_commit > 0, "The conversion worker was not sampled."
    assert not list(scratch.iterdir()), "The converter left temporary files."
    job, = json.loads(report.read_text(encoding="utf-8-sig"))["jobs"]
    assert job["status"] == "success", job
    return destination, {
        "cli_wall_ms": wall_ms,
        "job_ms": job["elapsedMs"],
        "sampled_tree_working_set_bytes": sampled_tree_working_set,
        "peak_worker_working_set_bytes": peak_worker_working_set,
        "peak_worker_commit_bytes": peak_worker_commit,
        "observed_temporary_epub_bytes": largest_temporary_epub,
    }


def check_book(destination, fixture, schema):
    parser = etree.XMLParser(resolve_entities=False, no_network=True)
    book = etree.parse(destination, parser)
    schema.assertValid(book)
    expected = json.loads((fixture / "large-book-expected.json").read_text(encoding="utf-8"))
    sections = book.xpath("./fb:body/fb:section", namespaces=FB)
    assert len(sections) == len(expected) == 128
    images = [sha256((fixture / f"large-book-image-{i}.png").read_bytes()).digest() for i in [1, 2]]
    resources = {
        "#" + binary.attrib["id"]: sha256(base64.b64decode(binary.text)).digest()
        for binary in book.xpath("./fb:binary", namespaces=FB)
    }
    assert len(resources) == 2 and set(resources.values()) == set(images)
    cover, = book.xpath("./fb:description/fb:title-info/fb:coverpage/fb:image", namespaces=FB)
    assert resources[cover.attrib[XLINK_HREF]] == images[0]
    paragraph_count = 0
    image_count = 0
    for chapter, (section, expected_chapter) in enumerate(zip(sections, expected), start=1):
        title, = section.xpath("./fb:title/fb:p", namespaces=FB)
        assert "".join(title.itertext()) == expected_chapter["title"], chapter
        paragraphs = ["".join(node.itertext()) for node in section.xpath("./fb:p", namespaces=FB)]
        assert paragraphs == expected_chapter["paragraphs"], chapter
        paragraph_count += len(paragraphs)
        links = [node.attrib[XLINK_HREF] for node in section.xpath(".//fb:image", namespaces=FB)]
        if chapter % 8 == 0:
            link, = links
            assert resources[link] == images[(chapter // 8) % 2], chapter
            image_count += 1
        else:
            assert not links, chapter
    return {"chapters": len(sections), "paragraphs": paragraph_count, "body_images": image_count,
            "unique_images_including_cover": len(resources)}


def check_low_space(cli, source, destination, temporary_parent):
    observed_free = disk_usage(temporary_parent).free
    if observed_free >= 256 * 1024 * 1024:
        raise ValueError("The chosen temporary volume is above ImportEPUB's free-space reserve.")
    original_destination = file_hash(destination)
    report = destination.parent / "low-space-conversion.json"
    with TemporaryDirectory(prefix="fbe-mobi-low-space-", dir=temporary_parent) as directory:
        environment = dict(os.environ, TEMP=directory, TMP=directory)
        converted = subprocess.run(
            [cli, "import", source, destination, "--overwrite", "--report", report],
            cwd=destination.parent, env=environment, capture_output=True, timeout=30,
        )
        log = destination.parent / "low-space-cli.txt"
        log.write_bytes(converted.stdout + converted.stderr)
        assert converted.returncode != 0, "Conversion unexpectedly succeeded."
        assert not list(Path(directory).iterdir()), "The failed import left temporary files."
    job, = json.loads(report.read_text(encoding="utf-8-sig"))["jobs"]
    assert job["status"] == "error" and "Insufficient free space" in job["message"], job
    assert file_hash(destination) == original_destination, "The failed import changed the previous FB2."
    return {"free_bytes": observed_free, "cli_exit": converted.returncode, "message": job["message"]}


def check_cancel(cli, source, destination):
    original_destination = file_hash(destination)
    output = destination.parent
    report = output / "cancel-conversion.json"
    with TemporaryDirectory(prefix="fbe-mobi-cancel-") as directory:
        scratch = Path(directory)
        environment = dict(os.environ, TEMP=directory, TMP=directory)
        with (output / "cancel-cli.txt").open("wb") as log, subprocess.Popen(
            [cli, "import", source, destination, "--overwrite", "--report", report],
            cwd=output, env=environment, stdout=log, stderr=subprocess.STDOUT,
            creationflags=subprocess.CREATE_NEW_PROCESS_GROUP,
        ) as process:
            deadline = perf_counter() + 30
            try:
                while process.poll() is None and perf_counter() < deadline:
                    # The MOBI adapter creates this file after opening the source.
                    if next(temporary_epubs(scratch), None):
                        started = perf_counter()
                        process.send_signal(CTRL_BREAK_EVENT)
                        assert process.wait(timeout=30) == 4, "Expected the CLI cancellation exit code."
                        elapsed_ms = round((perf_counter() - started) * 1000, 1)
                        break
                    sleep(0.005)
                else:
                    raise AssertionError("The intermediate EPUB was not observed.")
            except BaseException:
                if process.poll() is None:
                    process.kill()
                    process.wait()
                raise
        assert not list(scratch.iterdir()), "Cancellation left temporary import files."
    status = json.loads(report.read_text(encoding="utf-8-sig"))
    job, = status["jobs"]
    assert status["cancelled"] and job["status"] == "cancelled", status
    assert not list(output.glob(".fbe-convert-*")), "Cancellation left a staging directory."
    assert file_hash(destination) == original_destination, "Cancellation changed the prior FB2."
    return {"cli_exit": process.returncode, "wall_ms": elapsed_ms, "prior_fb2_sha256": original_destination}


def main(cli, fixture, output, low_space_temp, cancel):
    source = fixture / "large-book.mobi"
    original_hash = file_hash(source)
    output.mkdir(parents=True)
    schema = etree.XMLSchema(etree.parse(cli.parent / "FictionBook.xsd"))
    with TemporaryDirectory(prefix="fbe-mobi-") as directory:
        destination, measurements = convert(cli, source, output, Path(directory))
    counts = check_book(destination, fixture, schema)
    assert file_hash(source) == original_hash, "The converter changed the source."
    provenance = {
        str(path.relative_to(cli.parent)): file_hash(path)
        for path in [cli, *(cli.parent / "Plugins" / name
                            for name in ("ImportMOBI.dll", "mobi.dll", "ImportEPUB.dll"))]
    }
    results = {"source_bytes": source.stat().st_size, "source_sha256": original_hash,
               "fb2_bytes": destination.stat().st_size, "runtime_sha256": provenance, **measurements, **counts}
    if cancel:
        results["cancellation"] = check_cancel(cli, source, destination)
        assert file_hash(source) == original_hash, "Cancellation changed the source."
    if low_space_temp is not None:
        results["low_space"] = check_low_space(cli, source, destination, low_space_temp.resolve(strict=True))
        assert file_hash(source) == original_hash, "The failed conversion changed the source."
    (output / "measurements.json").write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(results, indent=2))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ("cli", "fixture", "output"):
        parser.add_argument(f"--{argument}", type=Path, required=True)
    parser.add_argument("--low-space-temp", type=Path, help="Check a temporary volume below the EPUB reserve.")
    parser.add_argument("--check-cancel", action="store_true", help="Send Ctrl+Break from an attached Windows console.")
    options = parser.parse_args()
    main(options.cli.resolve(strict=True), options.fixture.resolve(strict=True), options.output.resolve(),
         options.low_space_temp, options.check_cancel)
