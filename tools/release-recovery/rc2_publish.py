"""Gate and publish only the verified assets of the immutable RC2 recovery."""

import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

from rc2_evidence import CAMPAIGN, api, assert_no_release, assert_tag, file_hash, require


TAG = CAMPAIGN["tag"]
VERSION = TAG[1:]
REPO = CAMPAIGN["repository"]
JOB_NAMES = {
    "inspect-evidence", "recover-x64-verify", "package-win32",
    "package-x64", "cross-arch-and-collect",
}
ASSET_NAMES = {"SHA256SUMS.txt"} | {
    f"FictionBookEditorNext-{VERSION}-{arch}-{kind}.{extension}"
    for arch in ("win32", "x64")
    for kind, extension in (("setup", "exe"), ("portable", "zip"), ("symbols", "zip"))
}


def json_file(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def write_json(path, data):
    path.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")


def assert_jobs():
    run = int(os.environ["GITHUB_RUN_ID"])
    attempt = int(os.environ["GITHUB_RUN_ATTEMPT"])
    require(attempt == 1, "The release gate cannot run on a retry")
    pages = api(f"actions/runs/{run}/attempts/{attempt}/jobs?per_page=100", paged=True)
    jobs = {j["name"]: j for page in pages for j in page["jobs"]}
    for name in JOB_NAMES:
        job = jobs[name]
        require(job["conclusion"] == "success" and int(job["run_id"]) == run
                and job["head_sha"] == os.environ["GITHUB_SHA"], f"Recovery job invalid: {name}")
    return {name: jobs[name]["id"] for name in sorted(JOB_NAMES)}


def assert_assets(directory, records):
    entries = {item.name: item for item in directory.iterdir()}
    by_name = {asset["name"]: asset for asset in records}
    require(set(entries) == set(by_name) == ASSET_NAMES and len(records) == len(ASSET_NAMES),
            "The closed RC2 release asset set is incomplete")
    for name, metadata in by_name.items():
        path = entries[name]
        require(not path.is_symlink() and path.is_file() and path.stat().st_size == metadata["size"]
                and file_hash(path) == metadata["sha256"], f"Asset changed: {name}")
    checksums = {}
    for line in entries["SHA256SUMS.txt"].read_text(encoding="utf-8-sig").splitlines():
        digest, name = line.split("  ", 1)
        require(name not in checksums, "Duplicate release checksum")
        checksums[name] = digest.lower()
    require(checksums == {name: by_name[name]["sha256"] for name in ASSET_NAMES - {"SHA256SUMS.txt"}},
            "RC2 checksums do not bind the exact release files")


def validate_collection(directory):
    stamp = json_file(directory / "RECOVERY-ASSET-MANIFEST.json")
    for key in ("tag", "tagObject", "sha", "sourceRun", "sourceAttempt", "plan"):
        require(stamp[key] == CAMPAIGN[key], f"Collection {key} mismatch")
    require(stamp["recoveryRun"] == os.environ["GITHUB_RUN_ID"]
            and stamp["recoveryAttempt"] == os.environ["GITHUB_RUN_ATTEMPT"]
            and stamp["orchestrationSha"] == os.environ["GITHUB_SHA"]
            and stamp["osvRun"] == CAMPAIGN["osv"]["run"]
            and stamp["osvReportSha256"] == CAMPAIGN["osv"]["reportSha256"],
            "Collection run, attempt or OSV mismatch")
    run = CAMPAIGN["sourceRun"]
    attempt = CAMPAIGN["sourceAttempt"]
    require(stamp["inputs"]["Win32"]["verificationId"] == f"{run}-{attempt}-Win32"
            and stamp["inputs"]["x64"]["verificationId"] == f"{stamp['recoveryRun']}-{stamp['recoveryAttempt']}-x64",
            "Final platform receipts have the wrong origins")
    candidate = directory / "update-prerelease.xml"
    matrix = directory / "docx-matrix.json"
    require(file_hash(candidate) == stamp["feedSha256"].lower()
            and file_hash(matrix) == stamp["docxSha256"].lower(),
            "Release candidate or matrix evidence changed")
    matrix_report = json_file(matrix)
    require(matrix_report["status"] == "PASS" and matrix_report["sourceRevision"] == CAMPAIGN["sha"]
            and matrix_report["releaseVersion"] == VERSION and len(matrix_report["cases"]) == 8
            and all(c["status"] == "PASS" for c in matrix_report["cases"]),
            "Cross-architecture DOCX verification did not pass")
    assert_assets(directory / "artifacts", stamp["assets"])
    return stamp


def gate(collection):
    assert_tag()
    assert_no_release()
    stamp = validate_collection(collection)
    jobs = assert_jobs()
    write_json(collection / "RC2-RECOVERY-GATE.json", {
        "status": "PASS", "originalFull": "CANCELLED", "jobs": jobs,
        "tag": TAG, "sha": CAMPAIGN["sha"], "tagObject": CAMPAIGN["tagObject"],
        "recoveryRun": stamp["recoveryRun"], "recoveryAttempt": stamp["recoveryAttempt"],
        "assetManifestSha256": file_hash(collection / "RECOVERY-ASSET-MANIFEST.json"),
    })


def gh_release(*args):
    subprocess.run(["gh", "release", *args, "--repo", REPO], check=True)


def check_uploaded(release, assets, draft):
    records = {asset["name"]: asset for asset in assets}
    require(release["tag_name"] == TAG and release["draft"] == draft
            and release["prerelease"], "The GitHub release flags do not match RC2")
    require({a["name"] for a in release["assets"]} == ASSET_NAMES
            and len(release["assets"]) == len(ASSET_NAMES), "GitHub release asset set is incomplete")
    for asset in release["assets"]:
        expected = records[asset["name"]]
        require(asset["state"] == "uploaded" and asset["size"] == expected["size"]
                and (not asset.get("digest") or asset["digest"] == "sha256:" + expected["sha256"]),
                f"GitHub asset metadata mismatch: {asset['name']}")
    with tempfile.TemporaryDirectory() as tmp:
        gh_release("download", TAG, "--pattern", "*", "--dir", tmp)
        assert_assets(Path(tmp), assets)


def publish(collection, notes):
    jobs = assert_jobs()
    stamp = validate_collection(collection)
    gate_path = collection / "RC2-RECOVERY-GATE.json"
    proof = json_file(gate_path)
    require(proof["status"] == "PASS" and proof["tag"] == TAG and proof["sha"] == CAMPAIGN["sha"]
            and proof["originalFull"] == "CANCELLED" and proof["jobs"] == jobs
            and proof["tagObject"] == CAMPAIGN["tagObject"]
            and proof["recoveryRun"] == stamp["recoveryRun"]
            and proof["recoveryAttempt"] == stamp["recoveryAttempt"]
            and proof["assetManifestSha256"] == file_hash(collection / "RECOVERY-ASSET-MANIFEST.json"),
            "The independent gate does not bind this collection")
    assert_tag()
    assert_no_release()
    assets = [str(collection / "artifacts" / name) for name in sorted(ASSET_NAMES)]
    gh_release("create", TAG, *assets, "--verify-tag", "--draft", "--prerelease",
               "--title", f"FictionBook Editor Next {VERSION}", "--notes-file", str(notes))
    matches = [r for page in api("releases?per_page=100", paged=True) for r in page if r["tag_name"] == TAG]
    require(len(matches) == 1, "Unexpected RC2 draft state")
    release_id = matches[0]["id"]
    check_uploaded(api(f"releases/{release_id}"), stamp["assets"], draft=True)
    assert_tag()
    gh_release("edit", TAG, "--draft=false", "--prerelease")
    check_uploaded(api(f"releases/{release_id}"), stamp["assets"], draft=False)
    assert_tag()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("gate", "publish"))
    parser.add_argument("collection", type=Path)
    parser.add_argument("--notes", type=Path)
    args = parser.parse_args()
    if args.action == "gate":
        gate(args.collection)
    else:
        require(args.notes is not None, "A reviewed notes file is required")
        publish(args.collection, args.notes)
