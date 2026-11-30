"""Copy the Phase D test-only workload into a separate baseline checkout."""

import argparse
from pathlib import Path
import subprocess


REVISION = "9eb2bf7c5fa1d672081817a4122ef79a48e1b597"
VIEW_SOURCE = Path("src/fbe/FBEview.cpp")
VIEW_HEADER = Path("src/fbe/FBEview.h")
FRAME_HEADER = Path("src/fbe/mainfrm.h")
SCENARIOS = Path("src/fbe/testing/RuntimeTestScenarios.inl")
WORKLOAD = Path("src/fbe/testing/RuntimeTestLargeTextWorkload.inl")


def git(root, *args):
    return subprocess.check_output(["git", "-C", str(root), *args])


def replace_once(content, old, new):
    if content.count(old) != 1:
        raise ValueError(f"Expected one occurrence of {old!r}")
    return content.replace(old, new, 1)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline_checkout", type=Path)
    args = parser.parse_args()
    source = Path(__file__).resolve().parents[2]
    baseline = args.baseline_checkout.resolve()
    if baseline == source or git(baseline, "rev-parse", "HEAD").decode().strip() != REVISION:
        parser.error(f"Use a separate checkout at {REVISION}")
    paths = (VIEW_SOURCE, VIEW_HEADER, FRAME_HEADER, SCENARIOS, WORKLOAD)
    if git(baseline, "status", "--porcelain", "--ignore-submodules=all", "--", *map(str, paths)):
        parser.error("Baseline workload paths must be clean")

    originals = {path: git(baseline, "show", f"HEAD:{path.as_posix()}") for path in paths[:-1]}
    prefix, name, rest = originals[VIEW_SOURCE].partition(b"bool CFBEView::ConfigureReplaceAllRuntimeTest")
    configuration, end, suffix = rest.partition(b"\n}\n")
    configuration = replace_once(
        configuration,
        b'if (!RuntimeTests::IsScenario(L"replace-all-runtime")) return false;',
        b'if (!RuntimeTests::IsScenario(L"replace-all-runtime") && !RuntimeTests::IsScenario(L"large-text-workload")) return false;',
    )
    originals[VIEW_SOURCE] = prefix + name + configuration + end + suffix
    paste_constructor = b"    explicit DeferredHtmlPaste(CFBEView& view) {"
    originals[VIEW_SOURCE] = replace_once(
        originals[VIEW_SOURCE], paste_constructor,
        b"    explicit DeferredHtmlPaste(const CString& text) : plainText(text), hasText(true) {}\n" + paste_constructor,
    )
    paste_signature = b"bool CFBEView::PasteCapturedTextRuntimeTest(const CString& text)\n"
    view_source = (source / VIEW_SOURCE).read_bytes().replace(b"\r\n", b"\n")
    _, paste_header, paste_tail = view_source.partition(paste_signature)
    paste_body, paste_end, _ = paste_tail.partition(b"\n}\n")
    if not paste_header or not paste_end or not paste_body.startswith(b"{\n"):
        raise ValueError("Could not isolate the captured-text benchmark entry point")
    replace_signature = b"bool CFBEView::ConfigureReplaceAllRuntimeTest"
    originals[VIEW_SOURCE] = replace_once(
        originals[VIEW_SOURCE], replace_signature, paste_header + paste_body + paste_end + b"\n" + replace_signature
    )
    signature = b"bool ConfigureReplaceAllRuntimeTest(const CString& pattern, const CString& replacement, bool regexp);"
    originals[VIEW_HEADER] = replace_once(
        originals[VIEW_HEADER], signature,
        signature + b"\n\tbool PasteCapturedTextRuntimeTest(const CString& text);"
        b"\n\tstd::size_t SearchSnapshotBuildCountForTest() const { return m_design_search.Coordinator().GetSnapshotBuildCountForTest(); }",
    )
    signature = b"LRESULT OnSourceMemoryBenchmark(UINT, WPARAM, LPARAM, BOOL&);"
    originals[FRAME_HEADER] = replace_once(
        originals[FRAME_HEADER], signature, signature + b"\n  LRESULT RunLargeTextWorkload(CAtlFile& output);"
    )
    entry = b"LRESULT CMainFrame::OnSourceMemoryBenchmark(UINT message, WPARAM wparam, LPARAM lparam, BOOL& handled)\n{\n"
    scenario = b'    if (RuntimeTests::IsScenario(L"large-text-workload")) {\n'
    next_scenario = b'    if (RuntimeTests::IsScenario(L"custom-palette-manage"))'
    candidate = (source / SCENARIOS).read_bytes().replace(b"\r\n", b"\n")
    _, header, body = candidate.partition(entry)
    dispatch, next_entry, _ = body.partition(next_scenario)
    if not header or not next_entry or not dispatch.startswith(scenario):
        raise ValueError("Could not isolate the Phase D workload dispatch")
    originals[SCENARIOS] = replace_once(
        originals[SCENARIOS], entry, b'#include "RuntimeTestLargeTextWorkload.inl"\n\n' + entry + dispatch
    )
    originals[WORKLOAD] = (source / WORKLOAD).read_bytes()
    for path, content in originals.items():
        (baseline / path).write_bytes(content)


if __name__ == "__main__":
    main()
