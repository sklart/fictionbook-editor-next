"""Attribute file-backed FBE intervals from a matching MSVC PDB/DIA dump."""

import argparse
import collections
import json
import ntpath
import pathlib
import sys


LIBRARIES = {
    "libhunspell.lib": "Hunspell",
    "pcre2-16-static.lib": "PCRE2",
    "libwebp.lib": "libwebp",
    "openjp2.lib": "OpenJPEG",
    "heif.lib": "libheif",
    "libde265.lib": "libde265",
    "aom.lib": "libaom",
    "archive.lib": "libarchive",
    "zs.lib": "zlib",
}
CRT = {"libcmt.lib", "libvcruntime.lib", "libucrt.lib", "libcpmt.lib", "comsupp.lib"}
SECURITY = {"CFG tables", "SafeSEH table"}


def owner_for(library, module):
    name = ntpath.basename(library).lower()
    if name in LIBRARIES:
        return LIBRARIES[name]
    if name in CRT:
        return "Static CRT"
    if name == "buildstamp.obj" or (
        name.endswith(".obj") and "\\obj\\fbe\\" in library.lower()
    ):
        return "FBE"
    if library or module:
        return "Linker, SDK and other modules"
    return "Unattributed"


def security_ranges(protection):
    for field, owner in (
        ("guardCfTable", "CFG tables"),
        ("guardAddressTakenIatTable", "CFG tables"),
        ("guardLongJumpTable", "CFG tables"),
        ("safeSehTable", "SafeSEH table"),
    ):
        start, length = protection.get(field + "Rva"), protection.get(field + "Bytes")
        if start is not None and length:
            yield start, start + length, owner


def attribute(metrics, dia_dump):
    sections = metrics["sections"]
    contributions = collections.defaultdict(list)
    functions = {}
    records = 0
    for line in dia_dump.splitlines():
        kind, *fields = line.split("\t")
        if kind == "C":
            section_index, start, length = map(int, fields[:3])
            if not (1 <= section_index <= len(sections) and length > 0):
                continue
            records += 1
            section = sections[section_index - 1]
            base = section["virtualAddress"]
            end = min(start + length, base + min(section["virtualBytes"], section["fileBytes"]))
            start = max(start, base)
            if start < end:
                library, module = fields[3:]
                contributions[section_index - 1].append(
                    (start, end, owner_for(library, module), ntpath.basename(module))
                )
        elif kind == "S":
            tag, start, length = map(int, fields[:3])
            if tag == 5 and (start not in functions or functions[start][0] < length):
                functions[start] = (length, fields[3])
    if not records:
        raise ValueError("No matching section contributions in the DIA dump")

    total = collections.Counter()
    modules = collections.Counter()
    by_section = {}
    protected = list(security_ranges(metrics["protection"]))
    for index, section in enumerate(sections):
        name = section["name"]
        start = section["virtualAddress"]
        length = section["fileBytes"]
        if name in (".rsrc", ".reloc"):
            label = "Resources" if name == ".rsrc" else "Relocations"
            counts = {label: length}
        else:
            end = start + length
            events = collections.defaultdict(list, {start: [], end: []})
            intervals = contributions[index] + [
                (left, right, owner, "")
                for left, right, owner in protected
                if start <= left < right <= end
            ]
            for key, (left, right, owner, module) in enumerate(intervals):
                events[left].append((key, (owner, module)))
                events[right].append((key, None))
            active = {}
            counts = collections.Counter()
            previous = start
            for point, changes in sorted(events.items()):
                claimed = set(active.values())
                owners = {owner for owner, _ in claimed}
                span = point - previous
                if span:
                    owners = owners & SECURITY or owners
                    if len(owners) == 1:
                        owner = next(iter(owners))
                    else:
                        owner = "Overlapping DIA owners" if owners else "Unattributed"
                    counts[owner] += span
                    if len(claimed) == 1:
                        module_owner, module_name = next(iter(claimed))
                        if module_name:
                            modules[module_owner, module_name] += span
                for key, claim in changes:
                    if claim is None:
                        del active[key]
                    else:
                        active[key] = claim
                previous = point
        total.update(counts)
        by_section[name] = dict(counts)
    total["Headers and overlay"] = metrics["bytes"] - sum(total.values())
    top_functions = sorted(
        ((length, start, name) for start, (length, name) in functions.items()), reverse=True
    )[:20]
    return {
        "bytesByOwner": dict(total.most_common()),
        "bytesBySectionAndOwner": by_section,
        "largestObjectModules": [
            {"owner": owner, "module": module, "bytes": length}
            for (owner, module), length in modules.most_common(30)
        ],
        "largestFunctionsWithDiaLength": [
            {"name": name, "rva": start, "bytes": length}
            for length, start, name in top_functions
        ],
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dia_dump", type=pathlib.Path)
    args = parser.parse_args()
    metrics = json.loads(sys.stdin.buffer.read().decode("utf-8-sig"))
    dump = args.dia_dump.read_bytes()
    encoding = "utf-16" if dump.startswith((b"\xff\xfe", b"\xfe\xff")) else "utf-8-sig"
    result = attribute(metrics, dump.decode(encoding))
    print(json.dumps(result))


if __name__ == "__main__":
    main()
