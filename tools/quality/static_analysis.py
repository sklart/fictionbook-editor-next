"""Run a native analyzer, preserve raw output and compare first-party findings."""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import datetime as dt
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
CPP_INFRASTRUCTURE = {
    "missingInclude", "missingIncludeSystem", "syntaxError", "internalError",
    "preprocessorErrorDirective", "cppcheckError", "failedToParse",
}
CPP_DEFECTS = {
    "accessMoved", "arrayIndexOutOfBounds", "bufferAccessOutOfBounds", "danglingLifetime",
    "deallocuse", "doubleFree", "invalidLifetime", "memleak", "nullPointer",
    "nullPointerRedundantCheck", "resourceLeak", "uninitStructMember", "uninitvar", "zerodiv",
}


def category(rule, severity):
    if rule.startswith(("modernize-", "readability-")):
        return "style"
    if rule.startswith("performance-") or severity == "performance":
        return "performance"
    if rule.startswith(("clang-analyzer-", "bugprone-", "cert-")) or severity in ("error", "security") or rule in CPP_DEFECTS:
        return "defect"
    return "maintainability"


def finding(root, filename, row, column, severity, rule, message, low=False):
    row = int(row)
    lines = (root / filename).read_text(encoding="utf-8-sig", errors="replace").splitlines()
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
    return {"version": "2.1.0", "$schema": "https://json.schemastore.org/sarif-2.1.0.json",
            "runs": [{"tool": {"driver": {"name": tool, "version": version,
                                         "rules": [{"id": rule} for rule in rules]}},
                      "results": [{"ruleId": item["rule"], "level": "warning",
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


def cppcheck_database(database, output):
    entries = json.loads((database / "compile_commands.json").read_text(encoding="utf-8"))
    toolset = os.environ.get("VCToolsVersion", "")
    match = re.match(r"14\.(\d+)\.(\d+)", toolset)
    if not match:
        raise ValueError(f"Cppcheck needs the Win32 MSVC environment, found VCToolsVersion={toolset}")
    msvc = f"19{match[1]}"
    for entry in entries:
        flags = [f"-D_MSC_VER={msvc}", f"-D_MSC_FULL_VER={msvc}{match[2]}", "-D_M_IX86=600"]
        for flag in entry["arguments"][1:]:
            if flag.startswith(("/imsvc", "/external:I")):
                flags.append("-I" + flag.removeprefix("/imsvc").removeprefix("/external:I"))
            elif flag not in ("--driver-mode=cl", "--target=i686-pc-windows-msvc"):
                flags.append(flag)
        entry["arguments"] = [entry["arguments"][0], *flags]
    target = output / "cppcheck-compile-commands.json"
    save(target, entries)
    return target


def run(args):
    root, output = args.root.resolve(), args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    records, infrastructure = [], []
    version = ""
    command = []
    provenance = []
    try:
        provenance = json.loads((args.database / "compilation-inputs.json").read_text(encoding="utf-8"))
        version_result = invoke([str(args.executable), "--version"], root)
        version_lines = version_result.stdout.strip().splitlines()
        if version_result.returncode or not version_lines:
            raise ValueError(f"{args.tool} --version exited {version_result.returncode}")
        version = version_lines[-1]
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
            database = cppcheck_database(args.database, output)
            cache = output / "cppcheck-state"
            cache.mkdir(exist_ok=True)
            command = [str(args.executable), "--project=" + str(database),
                       "--platform=win32W", "--library=windows", "--inconclusive",
                       # Model the SDK attribute probe without adding any CPU
                       # or SDK feature that is absent from the Win32 build.
                       "-D__has_cpp_attribute(x)=0", "--max-configs=1", "-j" + str(args.jobs),
                       "--cppcheck-build-dir=" + str(cache),
                       "--enable=warning,style,performance,portability,information", "--xml", "--xml-version=2"]
            result = invoke(command, root)
            (output / "cppcheck.xml").write_text(result.stderr, encoding="utf-8")
            (output / "cppcheck.log").write_text(result.stdout, encoding="utf-8")
            records, errors = parse_cppcheck(root, result.stderr)
            infrastructure.extend(errors)
            if result.returncode:
                infrastructure.append(f"cppcheck exit {result.returncode}")
    except (OSError, ValueError, ET.ParseError, subprocess.TimeoutExpired) as error:
        infrastructure.append(str(error))
    current = {item["id"]: item for item in records}
    previous = {}
    if args.baseline:
        baseline = json.loads(args.baseline.read_text(encoding="utf-8"))
        if baseline["tool"] != args.tool or baseline["status"] != "PASS":
            infrastructure.append("Baseline belongs to a different tool or was produced by a failed run")
        else:
            previous = {item["id"]: item for item in baseline["findings"]}
    new = [current[key] for key in sorted(current.keys() - previous.keys())]
    resolved = [previous[key] for key in sorted(previous.keys() - current.keys())] if args.full else None
    new_serious = [item for item in new if item["category"] == "defect" and item["confidence"] == "normal"]
    if args.fail_on_new and not args.baseline:
        infrastructure.append("Enforcing new diagnostics requires an approved baseline")
    status = "FAIL" if infrastructure or (args.fail_on_new and new_serious) else "PASS"
    components = {Path(item["file"]).resolve().relative_to(root).as_posix(): item["project"] for item in provenance}
    compilation_inputs = sorted(set((Path(item["file"]).resolve().relative_to(root).as_posix(), item["project"])
                                    for item in provenance))
    result = dict(schemaVersion=1, status=status, tool=args.tool, version=version,
                  commit=invoke(["git", "rev-parse", "HEAD"], root).stdout.strip(),
                  utc=dt.datetime.now(dt.timezone.utc).isoformat(), configuration=args.configuration,
                  arguments=command, full=args.full, units=len(provenance), compilationInputs=compilation_inputs,
                  infrastructure=infrastructure,
                  findings=list(current.values()), new=new, resolved=resolved,
                  byComponent=dict(Counter(components.get(item["file"], "shared headers") for item in current.values())),
                  lowConfidence=sum(item["confidence"] == "low" for item in current.values()))
    save(output / "summary.json", result)
    save(output / "findings.sarif", sarif(args.tool, version, current.values()))
    summary = (f"### {args.tool} · {status}\n\n"
               f"- {len(provenance)} translation units, {len(current)} diagnostics, {len(infrastructure)} infrastructure errors\n"
               f"- {len(new)} new, {len(resolved) if resolved is not None else 'not evaluated for this scope'} resolved\n"
               f"- {result['lowConfidence']} low confidence\n\n"
               + "\n".join(f"- {name}: {count}" for name, count in sorted(result["byComponent"].items())) + "\n")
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
    parser.add_argument("--configuration", default="Release")
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--full", action="store_true")
    parser.add_argument("--jobs", type=int, default=min(4, os.cpu_count() or 1))
    parser.add_argument("--fail-on-new", action="store_true")
    return run(parser.parse_args())


if __name__ == "__main__":
    sys.exit(main())
