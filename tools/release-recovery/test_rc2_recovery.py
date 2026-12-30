import copy
import hashlib
import io
from pathlib import Path
import tempfile
import unittest
from unittest import mock
import zipfile

import rc2_evidence as evidence
import rc2_publish as publication


class RecoveryEvidenceTests(unittest.TestCase):
    def setUp(self):
        manifest = evidence.CAMPAIGN
        self.run = {
            "id": manifest["sourceRun"], "run_attempt": manifest["sourceAttempt"],
            "head_sha": manifest["sha"], "repository": {"id": manifest["repositoryId"]},
            "workflow_id": manifest["sourceWorkflowId"], "conclusion": "cancelled",
            "status": "completed",
        }
        self.jobs = [
            {"id": j["jobId"], "name": j["job"], "conclusion": j["status"],
             "head_sha": manifest["sha"], "steps": []} for j in manifest["jobs"]
        ]
        next(j for j in self.jobs if j["name"] == "native-x64")["steps"] = [
            {"name": "Verify x64 FULL", "conclusion": "success"}
        ]
        source = {
            "id": manifest["sourceRun"], "head_sha": manifest["sha"],
            "repository_id": manifest["repositoryId"],
        }
        artifacts = [
            {"id": a["id"], "name": a["name"], "size_in_bytes": a["bytes"],
             "digest": "sha256:" + a["sha256"], "expired": False, "workflow_run": source.copy()}
            for a in manifest["artifacts"]
        ]
        self.pages = [{"total_count": len(artifacts), "artifacts": artifacts}]

    def test_exact_frozen_run_and_job_set(self):
        evidence.assert_original_jobs(self.run, self.jobs)
        for field, value in (("run_attempt", 2), ("head_sha", "0" * 40), ("id", 1)):
            with self.subTest(field=field), self.assertRaises(ValueError):
                evidence.assert_original_jobs(dict(self.run, **{field: value}), self.jobs)
        for outcome in ("failure", "cancelled", "skipped"):
            jobs = copy.deepcopy(self.jobs)
            next(j for j in jobs if j["name"] == "build")["conclusion"] = outcome
            with self.subTest(outcome=outcome), self.assertRaises(ValueError):
                evidence.assert_original_jobs(self.run, jobs)

    def test_expired_modified_or_foreign_artifacts(self):
        evidence.assert_original_artifacts(self.pages)
        for field, value in (("expired", True), ("digest", "sha256:" + "0" * 64),
                             ("workflow_run", {"id": 0, "head_sha": "0" * 40, "repository_id": 0})):
            pages = copy.deepcopy(self.pages)
            pages[0]["artifacts"][0][field] = value
            with self.subTest(field=field), self.assertRaises(ValueError):
                evidence.assert_original_artifacts(pages)

    def test_exact_tag_and_no_unexpected_release(self):
        def fake_api(path, paged=False):
            manifest = evidence.CAMPAIGN
            if path.startswith("git/ref/"):
                return {"object": {"type": "tag", "sha": manifest["tagObject"]}}
            if path.startswith("git/tags/"):
                return {"tag": manifest["tag"], "object": {"type": "commit", "sha": manifest["sha"]}}
            return [[{"tag_name": manifest["tag"], "draft": True}]]

        with mock.patch.object(evidence, "api", side_effect=fake_api):
            evidence.assert_tag()
            with self.assertRaises(ValueError):
                evidence.assert_no_release()
        with mock.patch.object(evidence, "api", return_value={"object": {"type": "tag", "sha": "0" * 40}}):
            with self.assertRaises(ValueError):
                evidence.assert_tag()

    def test_safe_extraction(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for entries in (["../escape"], ["folder/A", "folder/a"], ["CON.exe"], ["/rooted"]):
                stream = io.BytesIO()
                with zipfile.ZipFile(stream, "w") as archive:
                    for entry in entries:
                        archive.writestr(entry, "fixture")
                stream.seek(0)
                with self.subTest(entries=entries), self.assertRaises(ValueError):
                    evidence.extract_zip(stream, root / "unsafe")
                self.assertFalse((root / "unsafe").exists())
            stream = io.BytesIO()
            with zipfile.ZipFile(stream, "w") as archive:
                archive.writestr("build-provenance/receipt.json", "{}")
            stream.seek(0)
            evidence.extract_zip(stream, root / "safe")
            self.assertEqual((root / "safe/build-provenance/receipt.json").read_text(), "{}")

    def test_closed_assets_reject_missing_and_tampered_files(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            records = []
            def put(name, data):
                (root / name).write_bytes(data)
                records.append({"name": name, "size": len(data), "sha256": hashlib.sha256(data).hexdigest()})
            for name in sorted(publication.ASSET_NAMES - {"SHA256SUMS.txt"}):
                put(name, name.encode())
            sums = "".join(f"{r['sha256']}  {r['name']}\n" for r in records)
            put("SHA256SUMS.txt", sums.encode())
            publication.assert_assets(root, records)
            first = root / records[0]["name"]
            data = first.read_bytes()
            first.write_bytes(b"X" + data[1:])
            with self.assertRaises(ValueError):
                publication.assert_assets(root, records)
            first.unlink()
            with self.assertRaises(ValueError):
                publication.assert_assets(root, records)


if __name__ == "__main__":
    unittest.main()
