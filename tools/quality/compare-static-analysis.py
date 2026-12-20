"""Compare Clang-Tidy and Cppcheck results without dropping unique findings."""
import argparse
from collections import defaultdict
import json
from pathlib import Path

# These pairs describe the same defect family. Other co-located rules remain
# independent until a reviewer confirms they have the same cause.
EQUIVALENT_RULES = {
    ("clang-analyzer-core.NullDereference", "nullPointer"),
    ("clang-analyzer-core.NullDereference", "nullPointerRedundantCheck"),
    ("clang-analyzer-core.uninitialized.Assign", "uninitvar"),
    ("clang-analyzer-core.uninitialized.Branch", "uninitvar"),
    ("clang-analyzer-core.UndefinedBinaryOperatorResult", "uninitvar"),
    ("clang-analyzer-cplusplus.NewDelete", "deallocuse"),
    ("clang-analyzer-unix.Malloc", "memleak"),
    ("bugprone-use-after-move", "accessMoved"),
    ("performance-for-range-copy", "passedByValue"),
}


def loc(records):
    grouped = defaultdict(list)
    for item in records:
        grouped[item["file"], item["line"]].append(item)
    return grouped


def compare(clang, cppcheck):
    if clang["tool"] != "clang-tidy" or cppcheck["tool"] != "cppcheck":
        raise ValueError("Supply the Clang-Tidy report followed by the Cppcheck report")
    if any(item["status"] != "PASS" for item in (clang, cppcheck)):
        raise ValueError("Both runs must pass infrastructure verification")
    keys = ("commit", "configuration", "full", "units", "compilationInputs")
    platform = clang.get("platform", "Win32")
    if platform != cppcheck.get("platform", "Win32") or any(clang.get(key) != cppcheck.get(key) for key in keys):
        raise ValueError("The two reports do not cover the same revision and compilation inputs")
    clang_locations = loc(clang["findings"])
    cpp_locations = loc(cppcheck["findings"])
    matched, colocated = [], []
    clang_confirmed, cpp_confirmed = set(), set()
    for location in sorted(clang_locations.keys() & cpp_locations.keys()):
        for lhs in clang_locations[location]:
            for rhs in cpp_locations[location]:
                pair = {"clangTidy": lhs, "cppcheck": rhs}
                if (lhs["rule"], rhs["rule"]) in EQUIVALENT_RULES:
                    matched.append(pair)
                    clang_confirmed.add(lhs["id"])
                    cpp_confirmed.add(rhs["id"])
                else:
                    colocated.append(pair)
    return {
        "commit": clang["commit"], "platform": platform, "full": clang["full"], "matched": matched, "colocated": colocated,
        "clangTidyOnly": [item for item in clang["findings"] if item["id"] not in clang_confirmed],
        "cppcheckOnly": [item for item in cppcheck["findings"] if item["id"] not in cpp_confirmed],
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for param in ("clang-tidy", "cppcheck", "output"):
        parser.add_argument("--" + param, type=Path, required=True)
    args = parser.parse_args()
    reports = [json.loads(path.read_text(encoding="utf-8-sig")) for path in (args.clang_tidy, args.cppcheck)]
    result = compare(*reports)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(result, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"{len(result['matched'])} matched, {len(result['colocated'])} co-located rule pairs, "
          f"{len(result['clangTidyOnly'])} Clang-Tidy and {len(result['cppcheckOnly'])} Cppcheck findings without a match")


if __name__ == "__main__":
    main()
