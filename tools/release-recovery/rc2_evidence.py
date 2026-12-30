"""Verify the frozen RC2 campaign and transfer only digest-bound ZIP inputs."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import tempfile
import zipfile


CAMPAIGN = json.loads(Path(__file__).with_name("rc2-campaign.json").read_bytes())
API = f"repos/{CAMPAIGN['repository']}"


def require(condition, message):
    if not condition:
        raise ValueError(message)


def api(route, paged=False):
    args = ["gh", "api", f"{API}/{route}"]
    if paged:
        args += ["--paginate", "--slurp"]
    return json.loads(subprocess.check_output(args))


def file_hash(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def assert_tag():
    ref = api(f"git/ref/tags/{CAMPAIGN['tag']}")["object"]
    require(ref["type"] == "tag" and ref["sha"] == CAMPAIGN["tagObject"],
            "The original annotated tag changed")
    tag = api(f"git/tags/{CAMPAIGN['tagObject']}")
    require(tag["tag"] == CAMPAIGN["tag"] and tag["object"]["type"] == "commit"
            and tag["object"]["sha"] == CAMPAIGN["sha"], "The release target changed")


def assert_no_release():
    require(not any(release["tag_name"] == CAMPAIGN["tag"]
                    for page in api("releases?per_page=100", paged=True)
                    for release in page), "Unexpected RC2 release or draft")


def assert_original_jobs(run, jobs):
    expected = (CAMPAIGN["sourceRun"], CAMPAIGN["sourceAttempt"], CAMPAIGN["sha"],
                CAMPAIGN["repositoryId"], CAMPAIGN["sourceWorkflowId"], "cancelled")
    actual = (run["id"], run["run_attempt"], run["head_sha"], run["repository"]["id"],
              run["workflow_id"], run["conclusion"])
    require(actual == expected and run["status"] == "completed", "Original run identity changed")
    indexed = {job["id"]: job for job in jobs}
    for spec in CAMPAIGN["jobs"]:
        job = indexed[spec["jobId"]]
        require(job["name"] == spec["job"] and job["conclusion"] == spec["status"]
                and job["head_sha"] == CAMPAIGN["sha"], f"Wrong job evidence: {spec['job']}")
    x64 = next(job for job in jobs if job["name"] == "native-x64")
    require(any(step["name"] == "Verify x64 FULL" and step["conclusion"] == "success"
                for step in x64["steps"]), "Original x64 FULL step was not successful")


def download_zip(route, path, digest=None, size=None):
    with (path.with_suffix(".partial")).open("xb") as stream:
        subprocess.run(["gh", "api", f"{API}/{route}"], stdout=stream, check=True, timeout=600)
        downloaded = Path(stream.name)
    if size is not None:
        require(downloaded.stat().st_size == size, "Artifact size mismatch")
    if digest is not None:
        require(file_hash(downloaded) == digest, "Artifact SHA-256 mismatch")
    downloaded.replace(path)


def assert_original_artifacts(pages):
    artifacts = {a["id"]: a for page in pages for a in page["artifacts"]}
    require(len(artifacts) == pages[0]["total_count"] == len(CAMPAIGN["artifacts"]),
            "Original artifact inventory changed")
    for expected in CAMPAIGN["artifacts"]:
        artifact = artifacts[expected["id"]]
        origin = artifact["workflow_run"]
        require(not artifact["expired"] and artifact["name"] == expected["name"]
                and artifact["size_in_bytes"] == expected["bytes"]
                and artifact["digest"] == "sha256:" + expected["sha256"]
                and (origin["id"], origin["head_sha"], origin["repository_id"])
                == (CAMPAIGN["sourceRun"], CAMPAIGN["sha"], CAMPAIGN["repositoryId"]),
                f"Invalid original artifact: {expected['name']}")


def assert_log_origins(zipped_logs):
    with zipfile.ZipFile(zipped_logs) as archive:
        for job in CAMPAIGN["jobs"]:
            expected_ids = {a["id"] for a in CAMPAIGN["artifacts"]
                            if a["originJobId"] == job["jobId"]}
            if not expected_ids:
                continue
            suffix = "_" + job["job"].replace("/", "_") + ".txt"
            logs = [entry for entry in archive.namelist()
                    if "/" not in entry and entry.endswith(suffix)]
            require(len(logs) == 1, f"Original upload log unavailable: {job['job']}")
            ids = set(map(int, re.findall(rb"Artifact ID is (\d+)", archive.read(logs[0]))))
            require(expected_ids <= ids, f"Original upload job mismatch: {job['job']}")


def verify_osv(directory):
    expected = CAMPAIGN["osv"]
    source = api(f"actions/runs/{expected['run']}")
    require(source["path"] == ".github/workflows/check-third-party-security.yml"
            and source["head_sha"] == CAMPAIGN["sha"]
            and source["run_attempt"] == expected["attempt"]
            and source["conclusion"] == "failure"
            and source["repository"]["id"] == CAMPAIGN["repositoryId"],
            "The frozen RC2 strict OSV run changed")
    pages = api(f"actions/runs/{expected['run']}/artifacts?per_page=100", paged=True)
    artifacts = [a for page in pages for a in page["artifacts"]
                 if a["name"] == "third-party-security" and not a["expired"]]
    require(len(artifacts) == 1, "The strict OSV archive is unavailable")
    a = artifacts[0]
    require(re.fullmatch(r"sha256:[a-f0-9]{64}", a["digest"] or ""), "OSV ZIP digest missing")
    path = directory / "osv.zip"
    download_zip(f"actions/artifacts/{a['id']}/zip", path, a["digest"][7:], a["size_in_bytes"])
    with zipfile.ZipFile(path) as archive:
        report = archive.read("summary.json")
    require(hashlib.sha256(report).hexdigest() == expected["reportSha256"],
            "OSV is outside the explicitly approved RC2 baseline")


def inspect():
    current = int(os.environ["GITHUB_RUN_ID"])
    earlier = api("actions/workflows/release-recovery.yml/runs?event=workflow_dispatch&per_page=100", paged=True)
    for run in (run for page in earlier for run in page["workflow_runs"] if run["id"] < current):
        pages = api(f"actions/runs/{run['id']}/jobs?per_page=100", paged=True)
        require(not any(job["name"] == "recover-x64-verify" and job["started_at"]
                        and job["conclusion"] != "skipped" for page in pages for job in page["jobs"]),
                "The single RC2 x64 verification allowance was already used")
    assert_tag()
    assert_no_release()
    run = CAMPAIGN["sourceRun"]
    attempt = CAMPAIGN["sourceAttempt"]
    base = f"actions/runs/{run}"
    jobs = api(f"{base}/attempts/{attempt}/jobs?per_page=100", paged=True)
    assert_original_jobs(api(base), [job for page in jobs for job in page["jobs"]])
    assert_original_artifacts(api(f"{base}/artifacts?per_page=100", paged=True))
    with tempfile.TemporaryDirectory() as tmp:
        temporary = Path(tmp)
        logs = temporary / "original-logs.zip"
        download_zip(f"{base}/attempts/{attempt}/logs", logs)
        assert_log_origins(logs)
        verify_osv(temporary)


def extract_zip(source, destination):
    entries = {}
    with zipfile.ZipFile(source) as archive:
        for entry in archive.infolist():
            path = entry.filename.rstrip("/")
            parts = path.split("/")
            require(not stat.S_ISLNK(entry.external_attr >> 16)
                    and all(p not in ("", ".", "..") and p.rstrip(" .") == p
                            and not re.search(r'[\\:*?"<>|\x00-\x1f]', p)
                            and not re.fullmatch(r"(?i)(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(?:\..*)?", p)
                            for p in parts), f"Unsafe ZIP entry: {entry.filename!r}")
            key = path.casefold()
            require(key not in entries, "Duplicate ZIP path")
            entries[key] = entry
        destination.mkdir(parents=True, exist_ok=False)
        for entry in entries.values():
            output = destination.joinpath(*entry.filename.rstrip("/").split("/"))
            if entry.is_dir():
                output.mkdir(parents=True, exist_ok=True)
            else:
                output.parent.mkdir(parents=True, exist_ok=True)
                with archive.open(entry) as source_file, output.open("xb") as target:
                    shutil.copyfileobj(source_file, target)


def get_original(artifact_id, destination):
    expected = next(a for a in CAMPAIGN["artifacts"] if a["id"] == artifact_id)
    assert_tag()
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "original.zip"
        download_zip(f"actions/artifacts/{artifact_id}/zip", path, expected["sha256"], expected["bytes"])
        extract_zip(path, destination)


def get_recovery(artifact_id, digest, destination):
    artifact = api(f"actions/artifacts/{artifact_id}")
    origin = artifact["workflow_run"]
    require(not artifact["expired"] and artifact["digest"] == digest
            and origin["id"] == int(os.environ["GITHUB_RUN_ID"])
            and origin["repository_id"] == CAMPAIGN["repositoryId"]
            and origin["head_sha"] == os.environ["GITHUB_SHA"],
            "Recovery artifact has invalid run identity or digest")
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "recovery.zip"
        download_zip(f"actions/artifacts/{artifact_id}/zip", path, digest[7:], artifact["size_in_bytes"])
        extract_zip(path, destination)


def seal_x64(directory, verify=False):
    manifest_path = directory / "x64-inputs.json"
    required = (
        "out/x64/Release/FBE.exe", "out/x64/Release/FBEConvertCLI.exe",
        "out/x64/Release/Plugins/ExportDOCX.dll", "out/x64/Release/FBE.pdb",
        "out/x64/build-provenance/CommonCore-Release.json",
        "out/x64/build-provenance/Runtime-Release.json",
        "out/x64/build-provenance/ReleaseVerification-Release.json",
        "out/x64/editor-runtime/Scintilla.dll", "out/x64/editor-runtime/Lexilla.dll",
        "out/package/shell-build/Win32/Release/FBShell.dll",
        "out/package/shell-build/x64/Release/FBShell.dll",
        "out/Release/Lang/Shell/FBVVerbResources.dll",
    )
    for path in required:
        require((directory / path).is_file(), f"Required x64 package input missing: {path}")
    files = {}
    for item in sorted(directory.rglob("*")):
        require(not item.is_symlink() and not getattr(item, "is_junction", lambda: False)(),
                "A link is not a verified x64 input")
        if item.is_file() and item != manifest_path:
            files[item.relative_to(directory).as_posix()] = {
                "size": item.stat().st_size, "sha256": file_hash(item),
            }
    manifest = {
        "sha": CAMPAIGN["sha"], "platform": "x64", "configuration": "Release",
        "run": os.environ["GITHUB_RUN_ID"], "attempt": os.environ["GITHUB_RUN_ATTEMPT"],
        "orchestrationSha": os.environ["GITHUB_SHA"], "files": files,
    }
    if verify:
        require(json.loads(manifest_path.read_bytes()) == manifest, "x64 closed input set changed")
    else:
        with manifest_path.open("x", encoding="utf-8") as stream:
            json.dump(manifest, stream, indent=2)
            stream.write("\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="action", required=True)
    sub.add_parser("inspect")
    sub.add_parser("lease")
    original = sub.add_parser("original")
    original.add_argument("id", type=int)
    original.add_argument("destination", type=Path)
    recovery = sub.add_parser("recovery")
    recovery.add_argument("id", type=int)
    recovery.add_argument("digest")
    recovery.add_argument("destination", type=Path)
    for action in ("seal", "verify-seal"):
        command = sub.add_parser(action)
        command.add_argument("directory", type=Path)
    args = parser.parse_args()
    if args.action == "inspect":
        inspect()
    elif args.action == "lease":
        assert_tag()
        assert_no_release()
    elif args.action == "original":
        get_original(args.id, args.destination)
    elif args.action in ("seal", "verify-seal"):
        seal_x64(args.directory, verify=args.action == "verify-seal")
    else:
        digest = args.digest.removeprefix("sha256:")
        require(re.fullmatch(r"[a-f0-9]{64}", digest) is not None, "Invalid ZIP digest")
        get_recovery(args.id, "sha256:" + digest, args.destination)


if __name__ == "__main__":
    main()
