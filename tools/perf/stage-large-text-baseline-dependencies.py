"""Stage the already built Release Win32 dependencies for the Phase D baseline."""

import argparse
import hashlib
import io
import json
from pathlib import Path
import shutil
import subprocess
import zipfile


REVISION = "9eb2bf7c5fa1d672081817a4122ef79a48e1b597"
LIBRARIES = {
    "hunspell/lib/Release": "libhunspell.lib",
    "pcre2/install/Release/lib": "pcre2-16-static.lib",
    "libwebp/install/Release/lib": "libwebp.lib",
    "openjpeg/install/Release/lib": "openjp2.lib",
    "libheif/install/Release/lib": "heif.lib",
    "libde265/install/Release/lib": "libde265.lib",
    "aom/install/Release/lib": "aom.lib",
    "libarchive/install/Release/lib": "archive.lib",
    "zlib/install/Release/lib": "zs.lib",
}
HEADER_DIRECTORIES = (
    "hunspell/include",
    "pcre2/install/Release/include",
    "libwebp/install/Release/include",
    "openjpeg/install/Release/include",
    "libheif/install/Release/include",
    "libarchive/install/Release/include",
)
PINNED_HEADERS = {"hunspell": "src/hunspell", "lexilla": "include"}


def git(root, *args):
    return subprocess.check_output(["git", "-C", str(root), *args])


def digest(path):
    with path.open("rb") as source:
        return hashlib.file_digest(source, "sha256").hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline_checkout", type=Path)
    parser.add_argument("--manifest", type=Path, required=True)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[2]
    checkout = args.baseline_checkout.resolve()
    if root == checkout or git(checkout, "rev-parse", "HEAD").decode().strip() != REVISION:
        parser.error(f"Use a separate checkout at {REVISION}")

    files = [Path("build") / directory / library for directory, library in LIBRARIES.items()]
    for directory in HEADER_DIRECTORIES:
        headers = sorted(path.relative_to(root) for path in (root / "build" / directory).rglob("*") if path.is_file())
        if not headers:
            raise FileNotFoundError(f"No generated headers in {directory}")
        files.extend(headers)

    pins = {}
    staged = {}
    for module, directory in PINNED_HEADERS.items():
        path = Path("third_party") / module
        revision = git(checkout, "rev-parse", f"HEAD:{path.as_posix()}").decode().strip()
        if git(root / path, "rev-parse", "HEAD").decode().strip() != revision:
            raise ValueError(f"Dependency checkout does not match the baseline pin: {path}")
        pins[path.as_posix()] = revision
        with zipfile.ZipFile(io.BytesIO(git(root / path, "archive", "--format=zip", revision, directory))) as archive:
            for entry in archive.infolist():
                if entry.is_dir() or Path(entry.filename).suffix not in {".h", ".hxx"}:
                    continue
                relative = path / entry.filename
                dest = checkout / relative
                dest.parent.mkdir(parents=True, exist_ok=True)
                content = archive.read(entry)
                dest.write_bytes(content)
                staged[relative.as_posix()] = hashlib.sha256(content).hexdigest()

    for relative in files:
        source = root / relative
        dest = checkout / relative
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, dest)
        expected = digest(source)
        if digest(dest) != expected:
            raise ValueError(f"Staged dependency differs from the production build: {relative}")
        staged[relative.as_posix()] = expected

    manifest = {"revision": REVISION, "checkout": str(checkout), "vendorHeaders": pins, "sha256": staged}
    args.manifest.write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    print(f"Staged {len(staged)} Release Win32 dependency files")


if __name__ == "__main__":
    main()
