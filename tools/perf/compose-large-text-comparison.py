"""Combine a new Optimized run with verified, matching Baseline samples."""

import argparse
import json
from pathlib import Path
import shutil


RENAMED_FIELDS = {"fixtures", "runtimeSha256"}
DEFAULTS = {"pasteOnly": False, "recoveryOnly": False, "comparePasteCaretModes": False}
PINNED_DEPENDENCIES = {"Scintilla.dll", "Lexilla.dll", "FictionBook.xsd", "fb2.xsl"}


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def protocol(environment):
    return DEFAULTS | {key: value for key, value in environment.items() if key not in RENAMED_FIELDS}


def status_digest(path, fixture, repeat):
    status = read_json(path / "status.json")
    identity = status["fixture"], status["repeat"], status["warmup"], status["build"]
    if identity != (fixture, repeat, repeat == 0, "baseline"):
        raise ValueError(f"Unexpected sample identity in {path}")
    return status["sha256"].lower()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference", type=Path, action="append", required=True)
    parser.add_argument("--candidate", type=Path, required=True)
    parser.add_argument("--baseline-exe-sha256", required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    candidate = read_json(args.candidate / "environment.json")
    if set(candidate["runtimeSha256"]) != {"baseline"} or candidate["scenario"] != "workload":
        parser.error("Expected a standalone Optimized workload run")
    if candidate["warmups"] != 1 or candidate["repeats"] < 5:
        parser.error("Expected one warmup and at least five measured repeats")
    candidate_hashes = candidate["runtimeSha256"]["baseline"]
    candidate_protocol = protocol(candidate)
    references = {}
    baseline_hashes = None
    for path in args.reference:
        environment = read_json(path / "environment.json")
        reference_protocol = protocol(environment)
        differences = sorted(
            key for key in reference_protocol.keys() | candidate_protocol.keys()
            if reference_protocol.get(key) != candidate_protocol.get(key)
        )
        if differences:
            parser.error(f"Different benchmark protocol in {path}: {', '.join(differences)}")
        hashes = environment["runtimeSha256"]["baseline"]
        if hashes["FBE.exe"].lower() != args.baseline_exe_sha256.lower():
            parser.error(f"Different Baseline executable in {path}")
        if baseline_hashes is not None and hashes != baseline_hashes:
            parser.error(f"Different Baseline runtime in {path}")
        baseline_hashes = hashes
        for fixture in candidate["fixtures"]:
            if all((path / fixture / f"baseline-{repeat:02d}" / "status.json").is_file()
                   for repeat in range(candidate["repeats"] + 1)):
                if fixture in references:
                    parser.error(f"Multiple complete Baseline sources for {fixture}")
                references[fixture] = path
    if set(references) != set(candidate["fixtures"]):
        parser.error("The retained Baseline does not cover every fixture")
    if any(baseline_hashes[name] != candidate_hashes[name] for name in PINNED_DEPENDENCIES):
        parser.error("Baseline and Optimized use different pinned runtime dependencies")

    plans = []
    for fixture, reference in references.items():
        for repeat in range(candidate["repeats"] + 1):
            name = f"baseline-{repeat:02d}"
            baseline_sample = reference / fixture / name
            candidate_sample = args.candidate / fixture / name
            reference_digest = status_digest(baseline_sample, fixture, repeat)
            if (candidate_sample / "status.json").is_file():
                candidate_digest = status_digest(candidate_sample, fixture, repeat)
                if candidate_digest != reference_digest:
                    parser.error(f"Different input for {fixture} repeat {repeat}")
            plans.append((fixture, repeat, baseline_sample, candidate_sample))

    args.output.mkdir()
    for fixture, repeat, baseline_sample, candidate_sample in plans:
        folder = args.output / fixture
        shutil.copytree(baseline_sample, folder / f"baseline-{repeat:02d}")
        if candidate_sample.is_dir():
            copied = folder / f"optimized-{repeat:02d}"
            shutil.copytree(candidate_sample, copied)
            status_file = copied / "status.json"
            if status_file.is_file():
                status = read_json(status_file)
                status["build"] = "optimized"
                status_file.write_text(json.dumps(status, indent=2) + "\n", encoding="utf-8")

    candidate["runtimeSha256"] = {"baseline": baseline_hashes, "optimized": candidate_hashes}
    candidate["comparisonProvenance"] = {
        "retainedBaseline": {fixture: str(path.resolve()) for fixture, path in references.items()},
        "newOptimized": str(args.candidate.resolve()),
        "interleaved": False,
    }
    (args.output / "environment.json").write_text(json.dumps(candidate, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
