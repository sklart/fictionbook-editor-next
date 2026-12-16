"""Run a native analyzer, preserve raw output and compare first-party findings."""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import datetime as dt
from functools import lru_cache
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import xml.etree.ElementTree as ET
from source_scope import first_party_path

CLANG_DIAGNOSTIC = re.compile(r"^(.+?):(\d+):(\d+): (warning|error|fatal error): (.*?)(?: \[([^]]+)\])?$")
LINE_MARKER = re.compile(rb'^#\s+\d+\s+("(?:[^"\\]|\\.)*")')
CPP_INFRASTRUCTURE = {
    "missingInclude", "missingIncludeSystem", "syntaxError", "internalError",
    "preprocessorErrorDirective", "cppcheckError", "failedToParse", "internalAstError",
}
# Cppcheck 2.23 lowered the native severity of conditional defects.
# Preserve their eligibility for the CI gate while reporting the native severity.
CPP_DEFECTS = {
    "accessMoved", "arrayIndexOutOfBounds", "bufferAccessOutOfBounds", "containerOutOfBounds", "danglingLifetime",
    "deallocuse", "doubleFree", "invalidFunctionArg", "invalidLifetime", "memleak", "negativeIndex", "nullPointer",
    "nullPointerRedundantCheck", "resourceLeak", "shiftNegative", "uninitStructMember", "uninitvar", "zerodiv", "zerodivcond",
}


def category(rule, severity):
    if rule.startswith(("modernize-", "readability-")):
        return "style"
    if rule.startswith("performance-") or severity == "performance":
        return "performance"
    if rule.startswith(("clang-analyzer-", "bugprone-", "cert-")) or severity in ("error", "security") or rule in CPP_DEFECTS:
        return "defect"
    return "maintainability"


@lru_cache(maxsize=256)
def source_lines(path):
    return path.read_text(encoding="utf-8-sig", errors="replace").splitlines()


def finding(root, filename, row, column, severity, rule, message, low=False):
    row = int(row)
    lines = source_lines(root / filename)
    context = lines[row - 1].strip() if 0 < row <= len(lines) else ""
    identity = "\n".join((filename, rule, " ".join(message.split()), " ".join(context.split())))
    return dict(id=hashlib.sha256(identity.encode()).hexdigest()[:24], file=filename, line=row,
                column=int(column), severity=severity, rule=rule, message=message,
                category=category(rule, severity), confidence="low" if low else "normal")


def parse_clang(root, stdout, stderr):
    contents = stdout + "\n" + stderr
    records, errors = [], []
    for line in contents.splitlines():
        match = CLANG_DIAGNOSTIC.match(line)
        if not match:
            continue
        file, row, column, severity, message, rule = match.groups()
        if severity != "warning":
            errors.append(line)
            continue
        relative = first_party_path(root, file)
        if relative and rule:
            records.append(finding(root, relative, row, column, severity, rule, message))
    return records, errors


def parse_cppcheck(root, stderr):
    records, errors = [], []
    content = ET.fromstring(stderr)
    if content.tag != "results":
        raise ValueError("Unexpected Cppcheck report format")
    for item in content.findall("errors/error"):
        rule = item.attrib["id"]
        severity = item.attrib["severity"]
        if rule in CPP_INFRASTRUCTURE:
            errors.append(f"{rule}: {item.get('msg', '')}")
            continue
        for location in item.findall("location"):
            relative = first_party_path(root, location.get("file"))
            if relative:
                records.append(finding(root, relative, location.get("line", "1"), location.get("column", "1"),
                                       severity, rule, item.attrib["msg"], item.get("inconclusive") == "true"))
                break
    return records, errors


def sarif(tool, version, records):
    rules = sorted({item["rule"] for item in records})
    levels = {"error": "error", "security": "error", "information": "note", "style": "note"}
    return {"version": "2.1.0", "$schema": "https://json.schemastore.org/sarif-2.1.0.json",
            "runs": [{"tool": {"driver": {"name": tool, "version": version,
                                         "rules": [{"id": rule} for rule in rules]}},
                      "results": [{"ruleId": item["rule"], "level": levels.get(item["severity"], "warning"),
                                   "message": {"text": item["message"]},
                                   "partialFingerprints": {"stableSourceContext": item["id"]},
                                   "locations": [{"physicalLocation": {
                                       "artifactLocation": {"uri": item["file"]},
                                       "region": {"startLine": max(1, item["line"]),
                                                  "startColumn": max(1, item["column"])}}}]}
                                  for item in records]}]}


def save(path, data):
    path.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def invoke(command, cwd):
    return subprocess.run(command, cwd=cwd, capture_output=True, text=True,
                          encoding="utf-8", errors="replace", timeout=10800)


def cppcheck_unit(root, command, entry, directory):
    source = Path(entry["file"])
    snapshot = directory / source.name
    expected = first_party_path(root, source)
    if expected is None:
        raise ValueError(f"Unexpected Cppcheck input: {source}")

    @lru_cache(maxsize=None)
    def original_source(quoted_file):
        filename = json.loads(quoted_file)
        if filename.startswith("<"):
            return None
        return first_party_path(root, filename, entry["directory"])

    # Clang only preprocesses SDK/ATL macros with the recorded MSVC flags.
    # Cppcheck parses and analyzes the remaining first-party source itself.
    selected, saw_source = None, False
    with snapshot.open("wb") as target, (directory / "preprocessor.log").open("wb") as errors:
        with subprocess.Popen([*entry["arguments"], "/E"], cwd=entry["directory"],
                              stdout=subprocess.PIPE, stderr=errors) as compiler:
            for line in compiler.stdout:
                marker = LINE_MARKER.match(line) if line.startswith(b"#") else None
                if marker:
                    selected = original_source(marker.group(1))
                    saw_source |= selected == expected
                if selected:
                    # Expansion of __pragma(warning) can appear between do/while tokens.
                    target.write(b"\n" if line.startswith(b"#pragma warning") else line)
            if compiler.wait():
                return [], [f"MSVC preprocessing failed for {expected}: {directory / 'preprocessor.log'}"]
    if not saw_source:
        return [], [f"No first-party source survived preprocessing for {expected}"]
    standard = "--std=c89" if source.suffix.lower() == ".c" else "--std=c++17"
    result = invoke([*command, standard, str(snapshot)], root)
    (directory / "cppcheck.xml").write_text(result.stderr, encoding="utf-8")
    (directory / "cppcheck.log").write_text(result.stdout, encoding="utf-8")
    try:
        findings, errors = parse_cppcheck(root, result.stderr)
    except (ValueError, ET.ParseError) as error:
        findings, errors = [], [str(error)]
    if result.returncode:
        errors.append(f"Cppcheck exit {result.returncode}")
    return findings, [f"{expected}: {error}" for error in errors]


def run(args):
    root, output = args.root.resolve(), args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    records, infrastructure = [], []
    version = ""
    commit = ""
    command = []
    provenance = []
    try:
        revision = invoke(["git", "rev-parse", "HEAD"], root)
        if revision.returncode or not revision.stdout.strip():
            raise ValueError("Could not identify the analyzed Git revision.")
        commit = revision.stdout.strip()
        provenance = json.loads((args.database / "compilation-inputs.json").read_text(encoding="utf-8"))
        if any(item.get("platform", "Win32") != args.platform for item in provenance):
            raise ValueError("Compilation inputs belong to a different architecture")
        version_result = invoke([str(args.executable), "--version"], root)
        version_match = re.search(r"^\s*(?:LLVM version|Cppcheck)\s+(\d+(?:\.\d+)+)",
                                  version_result.stdout, re.MULTILINE)
        if version_result.returncode or not version_match:
            raise ValueError(f"Could not identify {args.tool} version (exit {version_result.returncode})")
        version = version_match[1]
        if args.tool == "clang-tidy":
            files = sorted({item["file"] for item in provenance})
            # Keep each command below the Windows command line size limit.
            command = [str(args.executable), "-p", str(args.database.resolve()),
                       "--config-file", str(root / ".clang-tidy"), "--quiet"]
            batches = [files[index:index + 8] for index in range(0, len(files), 8)]
            with ThreadPoolExecutor(max_workers=args.jobs) as workers:
                for index, result in enumerate(workers.map(lambda batch: invoke(command + batch, root), batches)):
                    (output / f"clang-{index:04}.log").write_text(result.stdout + result.stderr, encoding="utf-8")
                    findings, errors = parse_clang(root, result.stdout, result.stderr)
                    records.extend(findings)
                    infrastructure.extend(errors)
                    if result.returncode:
                        infrastructure.append(f"clang-tidy exit {result.returncode} at batch {index}")
        else:
            entries = json.loads((args.database / "compile_commands.json").read_text(encoding="utf-8"))
            platform = "win64" if args.platform == "x64" else "win32W"
            command = [str(args.executable), f"--platform={platform}", "--library=windows", "--inconclusive",
                       "--enable=warning,style,performance,portability,information", "--xml", "--xml-version=2"]
            units = output / "cppcheck-units"

            def analyze(unit):
                index, entry = unit
                directory = units / f"{index:04}"
                directory.mkdir(parents=True, exist_ok=True)
                try:
                    return cppcheck_unit(root, command, entry, directory)
                except (OSError, ValueError, subprocess.TimeoutExpired) as error:
                    return [], [f"{entry['file']}: {error}"]
                finally:
                    (directory / Path(entry["file"]).name).unlink(missing_ok=True)

            with ThreadPoolExecutor(max_workers=args.jobs) as workers:
                for findings, errors in workers.map(analyze, enumerate(entries)):
                    records.extend(findings)
                    infrastructure.extend(errors)
        revision = invoke(["git", "rev-parse", "HEAD"], root)
        if revision.returncode or revision.stdout.strip() != commit:
            infrastructure.append("Git revision changed while the analysis was running.")
    except (OSError, ValueError, ET.ParseError, subprocess.TimeoutExpired) as error:
        infrastructure.append(str(error))
    current = {item["id"]: item for item in records}
    previous = {}
    if args.baseline:
        baseline = json.loads(args.baseline.read_text(encoding="utf-8"))
        if (baseline["tool"] != args.tool or baseline["status"] != "PASS"
                or baseline.get("platform", "Win32") != args.platform):
            infrastructure.append("Baseline belongs to a different tool or platform, or was produced by a failed run")
        else:
            previous = {item["id"]: item for item in baseline["findings"]}
    new = [current[key] for key in sorted(current.keys() - previous.keys())]
    resolved = [previous[key] for key in sorted(previous.keys() - current.keys())] if args.full else None
    serious = [item for item in current.values() if item["category"] == "defect" and item["confidence"] == "normal"]
    new_serious = [item for item in new if item["category"] == "defect" and item["confidence"] == "normal"]
    if args.fail_on_new and not args.baseline:
        infrastructure.append("Enforcing new diagnostics requires an approved baseline")
    status = "FAIL" if infrastructure or (args.fail_on_new and new_serious) else "PASS"
    components = {Path(item["file"]).resolve().relative_to(root).as_posix(): item["project"] for item in provenance}
    compilation_inputs = sorted(set((Path(item["file"]).resolve().relative_to(root).as_posix(), item["project"])
                                    for item in provenance))
    result = dict(schemaVersion=1, status=status, tool=args.tool, version=version,
                  commit=commit, platform=args.platform,
                  utc=dt.datetime.now(dt.timezone.utc).isoformat(), configuration=args.configuration,
                  arguments=command, full=args.full, units=len(provenance), compilationInputs=compilation_inputs,
                  infrastructure=infrastructure,
                  findings=list(current.values()), new=new, resolved=resolved,
                  byComponent=dict(Counter(components.get(item["file"], "shared headers") for item in current.values())),
                  lowConfidence=sum(item["confidence"] == "low" for item in current.values()))
    save(output / "summary.json", result)
    save(output / "findings.sarif", sarif(args.tool, version, current.values()))
    examples = sorted(serious, key=lambda item: (item["severity"] != "error", item["file"], item["line"]))[:12]
    summary = (f"### {args.tool} · {status}\n\n"
               f"- {len(provenance)} translation units, {len(current)} diagnostics, {len(infrastructure)} infrastructure errors\n"
               f"- {len(new)} new, {len(resolved) if resolved is not None else 'not evaluated for this scope'} resolved\n"
               f"- {len(serious)} potential defects with normal confidence, {len(new_serious)} new\n"
               f"- {result['lowConfidence']} low confidence\n\n"
               + "\n".join(f"- {name}: {count}" for name, count in sorted(result["byComponent"].items())) + "\n")
    if examples:
        summary += "\n#### Potential defects to review\n\n"
        summary += "".join(f"- `{item['file']}:{item['line']}` · `{item['rule']}`\n" for item in examples)
        summary += "\nSee the JSON and SARIF artifacts for full messages and source positions.\n"
    (output / "summary.md").write_text(summary, encoding="utf-8")
    print(summary)
    for error in infrastructure[:10]:
        print(error, file=sys.stderr)
    return 2 if infrastructure else (1 if status == "FAIL" else 0)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tool", choices=["clang-tidy", "cppcheck"], required=True)
    for name in ("root", "executable", "database", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--platform", choices=["Win32", "x64"], default="Win32")
    parser.add_argument("--configuration", default="Release")
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--full", action="store_true")
    parser.add_argument("--jobs", type=int, default=min(4, os.cpu_count() or 1))
    parser.add_argument("--fail-on-new", action="store_true")
    return run(parser.parse_args())


if __name__ == "__main__":
    sys.exit(main())
