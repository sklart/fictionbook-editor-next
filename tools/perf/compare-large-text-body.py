"""Compare serialized FB2 bodies while ignoring indentation between blocks."""

import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import sys
from xml.parsers import expat


FB = "http://www.gribuser.ru/xml/fictionbook/2.0 "
XML_SPACE = "http://www.w3.org/XML/1998/namespace space"
BLOCKS = {
    FB + name
    for name in ("body", "section", "title", "annotation", "epigraph", "cite", "poem", "stanza", "table", "tr")
}
SAVE_EVENT = re.compile(r"; seq=(\d+); .*?; category=document; code=(D21[2-5]); message=([^;\r\n]*)")


def fingerprint(path):
    parser = expat.ParserCreate(namespace_separator=" ")
    parser.buffer_text = True
    parser.SetParamEntityParsing(expat.XML_PARAM_ENTITY_PARSING_NEVER)
    stack = []
    pending = []
    body_depth = None
    body_count = 0
    element_counts = Counter()
    character_count = 0
    digest = hashlib.sha256()

    def event(*parts):
        digest.update(json.dumps(parts, ensure_ascii=False, separators=(",", ":")).encode("utf-8"))
        digest.update(b"\n")

    def text_before_markup():
        nonlocal character_count
        if not pending:
            return
        text = "".join(pending)
        pending.clear()
        parent, preserve_space = stack[-1]
        if parent in BLOCKS and not preserve_space and not text.strip(" \t\r\n"):
            return
        character_count += len(text)
        event("text", text)

    def start(name, attributes):
        nonlocal body_depth, body_count
        if body_depth is not None:
            text_before_markup()
        if len(stack) == 1 and stack[0][0] == FB + "FictionBook" and name == FB + "body":
            body_count += 1
            body_depth = len(stack) + 1
        if body_depth is not None:
            element_counts[name] += 1
            event("start", name, sorted(attributes.items()))
        previous_space = stack[-1][1] if stack else False
        preserve_space = attributes.get(XML_SPACE, "preserve" if previous_space else "default") == "preserve"
        stack.append((name, preserve_space))

    def end(name):
        nonlocal body_depth
        if body_depth is not None:
            text_before_markup()
            event("end", name)
            if len(stack) == body_depth:
                body_depth = None
        stack.pop()

    def characters(text):
        if body_depth is not None:
            pending.append(text)

    def comment(text):
        if body_depth is not None:
            text_before_markup()
            event("comment", text)

    parser.StartElementHandler = start
    parser.EndElementHandler = end
    parser.CharacterDataHandler = characters
    parser.CommentHandler = comment
    with path.open("rb") as input_file:
        parser.ParseFile(input_file)
    if not body_count:
        raise ValueError(f"No FB2 body found in {path}")
    return {
        "bodies": body_count,
        "element_counts": dict(sorted(element_counts.items())),
        "text_characters": character_count,
        "body_sha256": digest.hexdigest(),
    }


def save_validation(sample):
    events = []
    for path in sample.glob("fbe-trace-*.log"):
        with path.open(encoding="utf-8-sig", errors="replace") as trace:
            for line in trace:
                if "; category=document; code=D21" in line and (match := SAVE_EVENT.search(line)):
                    events.append((int(match[1]), match[2], match[3]))
    events.sort()
    order = [code for _, code, _ in events]
    checked_file = order == ["D214", "D215", "D212", "D213"]
    valid_order = checked_file or order == ["D212", "D213", "D214", "D215"]
    results = {code: message for _, code, message in events}
    valid = valid_order and all(results[code] == "hr=0x00000000" for code in ("D213", "D215"))
    return {"validated": valid, "temporary_file": checked_file if valid_order else None, "events": order}


def compare_run(original, directory, verify_xsd_trace=False):
    environment = json.loads((directory / "environment.json").read_text(encoding="utf-8-sig"))
    fixture = original.stem
    if not environment.get("roundtripOnly") or fixture not in environment.get("fixtures", []):
        raise ValueError(f"The run did not schedule open-and-save for {fixture}")
    if environment.get("warmups") != 1 or environment.get("repeats", 0) < 1:
        raise ValueError("Invalid roundtrip repeat configuration")
    builds = environment["runtimeSha256"]
    if not builds:
        raise ValueError("The run has no recorded runtime hashes")

    digest = hashlib.sha256()
    with original.open("rb") as input_file:
        for block in iter(lambda: input_file.read(1024**2), b""):
            digest.update(block)
    input_sha256 = digest.hexdigest()
    source = fingerprint(original)
    checks = []
    for build in sorted(builds):
        for repeat in range(environment["repeats"] + 1):
            sample = directory / fixture / f"{build}-{repeat:02d}"
            check = {"build": build, "repeat": repeat, "warmup": repeat == 0, "equivalent": False}
            checks.append(check)
            status_path = sample / "status.json"
            if not status_path.is_file():
                check["status"] = "MISSING"
                continue
            status = json.loads(status_path.read_text(encoding="utf-8-sig"))
            if (status["fixture"], status["sha256"], status["build"], status["repeat"], status["warmup"]) != (
                    fixture, input_sha256, build, repeat, repeat == 0):
                check["status"] = "PROVENANCE_MISMATCH"
                continue
            check["status"] = status["status"]
            if status["status"] != "PASS":
                check["error"] = status.get("error")
                continue
            try:
                saved = fingerprint(sample / "roundtrip.fb2")
            except (OSError, ValueError, expat.ExpatError) as error:
                check["error"] = str(error)
                continue
            check.update(saved=saved, equivalent=saved == source)
            if verify_xsd_trace:
                check["xsd"] = save_validation(sample)
    equivalent = all(check["equivalent"] for check in checks)
    result = {"fixture": fixture, "input_sha256": input_sha256, "source": source, "checks": checks,
              "equivalent": equivalent}
    if verify_xsd_trace:
        result["validated"] = all(check.get("xsd", {}).get("validated", False) for check in checks)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("original", type=Path)
    parser.add_argument("saved", type=Path, nargs="?")
    parser.add_argument("--run-directory", type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--verify-xsd-trace", action="store_true")
    args = parser.parse_args()
    if bool(args.saved) == bool(args.run_directory):
        parser.error("Specify either one saved FB2 or --run-directory")
    if args.verify_xsd_trace and not args.run_directory:
        parser.error("--verify-xsd-trace requires --run-directory")
    if args.run_directory:
        comparison = compare_run(args.original, args.run_directory, args.verify_xsd_trace)
    else:
        comparison = {"source": fingerprint(args.original), "saved": fingerprint(args.saved)}
        comparison["equivalent"] = comparison["source"] == comparison["saved"]
    result = json.dumps(comparison, indent=2, ensure_ascii=False)
    if args.output:
        args.output.write_text(result + "\n", encoding="utf-8")
    else:
        print(result)
    return 0 if comparison["equivalent"] and comparison.get("validated", True) else 1


if __name__ == "__main__":
    sys.exit(main())
