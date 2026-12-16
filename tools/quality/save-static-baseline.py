"""Save a reproducible baseline from a successful full analysis."""
import argparse
import json
from pathlib import Path


FIELDS = ("schemaVersion", "status", "tool", "version", "commit", "configuration",
          "full", "units", "compilationInputs")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("report", type=Path)
    parser.add_argument("baseline", type=Path)
    args = parser.parse_args()
    report = json.loads(args.report.read_text(encoding="utf-8-sig"))
    if report["schemaVersion"] != 1 or report["status"] != "PASS" or not report["full"] or report["infrastructure"]:
        parser.error("Use a successful full analysis report with no infrastructure errors.")
    if report["tool"] not in ("clang-tidy", "cppcheck") or not report["units"]:
        parser.error("The report must contain first-party analysis from one supported tool.")

    metadata = {field: report[field] for field in FIELDS}
    metadata["platform"] = report.get("platform", "Win32")
    findings = sorted(report["findings"], key=lambda item: item["id"])
    args.baseline.parent.mkdir(parents=True, exist_ok=True)
    # Keep one diagnostic per line so adding or resolving one yields a focused diff.
    with args.baseline.open("w", encoding="utf-8", newline="\n") as baseline:
        baseline.write(json.dumps(metadata, ensure_ascii=False, indent=2).removesuffix("\n}"))
        baseline.write(',\n  "findings": [\n')
        baseline.write(",\n".join("    " + json.dumps(item, ensure_ascii=False, separators=(",", ":")) for item in findings))
        baseline.write("\n  ]\n}\n")
    print(f"Saved {len(findings)} {report['tool']} diagnostics from {report['commit']}.")


if __name__ == "__main__":
    main()
