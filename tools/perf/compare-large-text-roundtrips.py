"""Compare Phase D FB2 outputs without collapsing significant whitespace."""

import argparse
import base64
import hashlib
import json
from pathlib import Path
import re
from xml.etree.ElementTree import ParseError, canonicalize, iterparse


FB2_BINARY = "{http://www.gribuser.ru/xml/fictionbook/2.0}binary"


class CanonicalDigest:
    def __init__(self):
        self.digest = hashlib.sha256()

    def write(self, text):
        self.digest.update(text.encode("utf-8"))


def content_digest(path):
    output = CanonicalDigest()
    canonicalize(from_file=path, out=output, with_comments=True)
    return output.digest.hexdigest()


def statistics_digest(path):
    lines = []
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        if re.search(r"\b\d{1,2}\.\d{1,2}\.\d{2}\b.*\b\d{1,2}:\d{2}:\d{2}\b", line):
            break
        if "время выполнения" not in line.casefold():
            lines.append(line)
    return hashlib.sha256("\n".join(lines).encode("utf-8")).hexdigest()


def binary_fingerprints(path):
    found = {}
    for _, element in iterparse(path, events=("end",)):
        if element.tag == FB2_BINARY:
            identity = element.attrib["id"]
            if identity in found:
                raise ValueError(f"Duplicate binary id: {identity}")
            content = base64.b64decode("".join((element.text or "").split()), validate=True)
            found[identity] = {
                "content_type": element.attrib["content-type"],
                "size": len(content),
                "sha256": hashlib.sha256(content).hexdigest(),
            }
        element.clear()
    return found


def binary_comparison(source, output):
    return dict(
        expected=len(source),
        found=len(output),
        missing=sorted(source.keys() - output.keys()),
        added=sorted(output.keys() - source.keys()),
        changed=sorted(identity for identity in source.keys() & output.keys() if source[identity] != output[identity]),
        equivalent=source == output,
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runs", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--fixture", action="append", help="Compare only the named fixture (repeatable)")
    parser.add_argument("--repeat", action="append", type=int, help="Compare only the given repeat (0 means warmup)")
    parser.add_argument("--binary-source", type=Path, help="Verify embedded binaries against this original FB2 fixture")
    args = parser.parse_args()
    environment = json.loads((args.runs / "environment.json").read_text(encoding="utf-8-sig"))
    fixtures = args.fixture or environment["fixtures"]
    repeats = args.repeat or range(environment["repeats"] + 1)
    if set(environment["runtimeSha256"]) != {"baseline", "optimized"} or environment["warmups"] != 1:
        parser.error("Expected a paired run with one warmup")
    if set(fixtures) - set(environment["fixtures"]) or any(not 0 <= repeat <= environment["repeats"] for repeat in repeats):
        parser.error("Requested fixture or repeat was not scheduled")
    source_binaries = None
    if args.binary_source is not None:
        if args.binary_source.stem not in fixtures:
            parser.error("The source FB2 stem must match a selected fixture")
        try:
            source_binaries = binary_fingerprints(args.binary_source)
            with args.binary_source.open("rb") as source:
                source_hash = hashlib.file_digest(source, "sha256").hexdigest()
        except (OSError, ValueError, KeyError, ParseError) as error:
            parser.error(f"Invalid binary source: {error}")
        if not source_binaries:
            parser.error("Select an original FB2 containing at least one embedded binary")
    if environment.get("recoveryOnly", False):
        outputs = [("recovery.fb2", content_digest)]
    else:
        outputs = [("roundtrip.fb2", content_digest)]
        if not (environment.get("roundtripOnly") or environment.get("acceptanceRoundtrip")):
            outputs.extend((("recovery.fb2", content_digest), ("statistics.txt", statistics_digest)))
    checks = []
    for fixture in dict.fromkeys(fixtures):
        for repeat in dict.fromkeys(repeats):
            builds = ("baseline", "optimized")
            folders = [args.runs / fixture / f"{build}-{repeat:02d}" for build in builds]
            statuses = dict.fromkeys(builds, "MISSING")
            digests = set()
            for build, folder in zip(builds, folders):
                status_path = folder / "status.json"
                if not status_path.is_file():
                    continue
                status = json.loads(status_path.read_text(encoding="utf-8-sig"))
                if (status["fixture"], status["build"], status["repeat"], status["warmup"]) != (
                        fixture, build, repeat, repeat == 0):
                    parser.error(f"Mismatched fixture or repeat in {status_path}")
                digests.add(status["sha256"])
                statuses[build] = status["status"]
            if len(digests) > 1:
                parser.error(f"Different inputs for {fixture} repeat {repeat}")
            verify_binaries = source_binaries is not None and fixture == args.binary_source.stem
            if verify_binaries and digests and {value.lower() for value in digests} != {source_hash}:
                parser.error(f"Binary source differs from the input for {fixture} repeat {repeat}")
            for output, digest in outputs:
                output_digests = dict.fromkeys(builds)
                binaries = dict.fromkeys(builds)
                compare_binaries = verify_binaries and output.endswith(".fb2")
                errors = {}
                for build, folder in zip(builds, folders):
                    path = folder / output
                    if statuses[build] != "PASS" or not path.is_file():
                        continue
                    try:
                        output_digests[build] = digest(path)
                        if compare_binaries:
                            binaries[build] = binary_comparison(source_binaries, binary_fingerprints(path))
                    except (OSError, ValueError, KeyError, ParseError) as error:
                        errors[build] = str(error)
                original, candidate = (output_digests[build] for build in builds)
                row = dict(
                    fixture=fixture, repeat=f"{repeat:02d}", output=output,
                    equivalent=original is not None and original == candidate,
                    baseline_status=statuses["baseline"], optimized_status=statuses["optimized"],
                    baseline_sha256=original, optimized_sha256=candidate,
                )
                if compare_binaries:
                    row["binaries"] = binaries
                    row["equivalent"] = row["equivalent"] and all(
                        check is not None and check["equivalent"] for check in binaries.values()
                    )
                if errors:
                    row["errors"] = errors
                checks.append(row)
    args.output.write_text(json.dumps(checks, indent=2) + "\n", encoding="utf-8")
    if not checks or not all(row["equivalent"] for row in checks):
        raise SystemExit("Missing or different FB2/statistics outputs")
    print(f"FB2/statistics output parity: {len(checks)} checks")


if __name__ == "__main__":
    main()
