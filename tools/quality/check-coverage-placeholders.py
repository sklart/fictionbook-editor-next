"""Verify that Win32 LLVM hash-mismatch warnings concern only dummy maps."""
import argparse
from collections import defaultdict
import hashlib
import json
from pathlib import Path
import re
import struct
import sys

HEADER = struct.Struct("<QIQQ")
MISMATCH = re.compile(r"^hash-mismatch: No profile record found for '(.*)' with hash = 0x([0-9a-f]+)$",
                      re.MULTILINE)


def mapping_section(path):
    data = path.read_bytes()
    offset, = struct.unpack_from("<I", data, 0x3C)
    if data[:2] != b"MZ" or data[offset:offset + 4] != b"PE\0\0":
        raise ValueError(f"{path} is not a PE image")
    machine, count, _, _, _, optional_size, _ = struct.unpack_from("<HHIIIHH", data, offset + 4)
    if machine != 0x14C:
        raise ValueError(f"{path} is not an i386 image")
    start = offset + 24 + optional_size
    for index in range(count):
        name, virtual_size, _, raw_size, raw_offset = struct.unpack_from("<8sIIII", data, start + index * 40)
        if name.rstrip(b"\0") == b".lcovfun":
            size = min(virtual_size, raw_size)
            if not size or raw_offset + size > len(data):
                raise ValueError(f"Truncated coverage section in {path}")
            return data[raw_offset:raw_offset + size]
    raise ValueError(f"Coverage section missing from {path}")


def first_uleb_values(mapping, count):
    offset = 0
    for _ in range(count):
        value = 0
        for shift in range(0, 64, 7):
            if offset >= len(mapping):
                raise ValueError("Truncated LLVM coverage region")
            byte = mapping[offset]
            offset += 1
            value |= (byte & 0x7F) << shift
            if byte < 0x80:
                yield value
                break
        else:
            raise ValueError("Invalid LLVM ULEB128")


def check(binary, log):
    warnings = re.findall(r"^warning: (\d+) functions? (?:have|has) mismatched data$", log, re.MULTILINE)
    reported = MISMATCH.findall(log)
    if not warnings or sum(map(int, warnings)) != len(reported):
        raise ValueError("Incomplete LLVM debug diagnostics")
    expected = defaultdict(list)
    for name, function_hash in reported:
        name_hash = int.from_bytes(hashlib.md5(name.encode("utf-8"), usedforsecurity=False).digest()[:8], "little")
        expected[name_hash, int(function_hash, 16)].append(name)

    section = mapping_section(binary)
    verified = defaultdict(list)
    position = 0
    while position + HEADER.size <= len(section):
        name_hash, size, function_hash, _ = HEADER.unpack_from(section, position)
        start = position + HEADER.size
        end = start + size
        if not size or end > len(section):
            raise ValueError("Malformed linked coverage function record")
        key = name_hash, function_hash
        if key in expected:
            # LLVM's RawCoverageMappingDummyChecker uses one virtual file,
            # zero expressions and one region with the zero counter tag.
            files, _, expressions, regions, counter = first_uleb_values(section[start:end], 5)
            verified[key].append(function_hash == 0 and files == 1 and expressions == 0
                                 and regions == 1 and counter & 3 == 0)
        position = (end + 7) & ~7
    accepted, unresolved = [], []
    for key, names in expected.items():
        records = verified[key]
        (accepted if records and all(records) else unresolved).extend(names)
    return {"dummyMappings": accepted, "unresolved": unresolved}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    parser.add_argument("debug_log", type=Path)
    args = parser.parse_args()
    try:
        result = check(args.binary, args.debug_log.read_text(encoding="utf-8-sig"))
    except (OSError, ValueError, struct.error) as error:
        print(error, file=sys.stderr)
        return 2
    print(json.dumps(result))
    return 1 if result["unresolved"] else 0


if __name__ == "__main__":
    sys.exit(main())
