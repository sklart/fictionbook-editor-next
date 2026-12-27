"""Convert actual MSVC CL tracking logs to a compilation database."""
import argparse
from collections import Counter
import ctypes
from ctypes import wintypes
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import xml.etree.ElementTree as ET
from source_scope import first_party_path

CPP = {".c", ".cc", ".cpp", ".cxx", ".ixx"}
MSBUILD = {"m": "http://schemas.microsoft.com/developer/msbuild/2003"}


def split_windows(line):
    # CommandLineToArgvW treats the first token specially.
    argv = ctypes.windll.shell32.CommandLineToArgvW
    argv.argtypes = [wintypes.LPCWSTR, ctypes.POINTER(ctypes.c_int)]
    argv.restype = ctypes.POINTER(wintypes.LPWSTR)
    release = ctypes.windll.kernel32.LocalFree
    release.argtypes = [wintypes.HLOCAL]
    release.restype = wintypes.HLOCAL
    size = ctypes.c_int()
    pointer = argv("cl.exe " + line, ctypes.byref(size))
    if not pointer:
        raise ctypes.WinError()
    try:
        return pointer[1:size.value]
    finally:
        release(pointer)


def normalized(path):
    return os.path.normcase(os.path.abspath(path))


def owns(root, path):
    return first_party_path(root, path) is not None


def read_log(log):
    sources = []
    for line in log.read_text(encoding="utf-16").splitlines():
        if line.startswith("^"):
            sources = [Path(name) for name in line[1:].split("|")]
        elif line.strip():
            if not sources:
                raise ValueError(f"{log}: compiler options lack a tracked source")
            yield sources, split_windows(line)


def translate(project, sources, arguments):
    source_paths = {normalized(source) for source in sources}
    # Keep compiler preprocessing, language, CRT and ABI parameters. Clang
    # parses the original headers instead of consuming an MSVC binary PCH.
    output_only = {"/c", "/GL", "/WX", "/MP", "/Gm-", "/Zi", "/ZI", "/FS", "/FC"}
    output_prefixes = ("/Fo", "/Fd", "/Fp", "/Fa", "/Fe", "/FR", "/Yc", "/Yu", "/MP")
    flags = []
    skip = False
    for argument in arguments:
        if skip:
            skip = False
            continue
        if argument in output_only:
            continue
        if argument.startswith(output_prefixes):
            skip = argument in ("/Fo", "/Fd", "/Fp", "/Fa", "/Fe", "/FR", "/Yc", "/Yu")
            continue
        if Path(argument).suffix.lower() in CPP and normalized(project / argument) in source_paths:
            continue
        if argument.startswith("@"):
            raise ValueError(f"Unexpanded response file in an MSBuild command: {argument}")
        flags.append(argument)
    return flags


def projects(root):
    for project in sorted((root / "src").rglob("*.vcxproj")):
        tree = ET.parse(project)
        if not any(path.get("Project", "").endswith("FBE.Common.props")
                   for path in tree.findall("m:Import", MSBUILD)):
            continue
        if any(owns(root, project.parent / item.attrib["Include"])
               for item in tree.findall(".//m:ClCompile[@Include]", MSBUILD)
               if "$" not in item.attrib["Include"]):
            yield project, tree


def evaluate(project, configuration, platform, build_commit, release_version):
    command = ["MSBuild.exe", str(project), "-nologo", f"-p:Configuration={configuration}",
               f"-p:Platform={platform}", "-p:PlatformToolset=v143",
               f"-p:FbeBuildCommit={build_commit}", f"-p:FbeReleaseVersion={release_version}",
               "-getItem:ClCompile,PreLinkEvent", "-getProperty:TLogLocation,IntDir,Platform,Configuration"]
    result = subprocess.run(command, cwd=project.parent, capture_output=True, encoding="utf-8",
                            errors="replace", timeout=60, check=False)
    if result.returncode:
        raise ValueError(f"{project.name}: cannot evaluate real MSBuild configuration: {result.stderr or result.stdout}")
    return json.loads(result.stdout)


def tracked_commands(project, evaluated, log):
    yield from ((sources, arguments, str(log)) for sources, arguments in read_log(log))
    # FBE compiles its C version stamp in PreLinkEvent, outside the CL tracker.
    # Query the evaluated event item rather than interpreting MSBuild conditions.
    if project.stem == "FBE":
        source = (project.parent / "buildstamp.c").resolve(strict=True)
        commands = []
        for event in evaluated["Items"].get("PreLinkEvent", []):
            for command in event.get("Command", "").splitlines():
                arguments = split_windows(command.strip())
                if any(normalized(project.parent / arg) == normalized(source) for arg in arguments):
                    commands.append(arguments)
        if len(commands) != 1:
            raise ValueError(f"{project.name}: expected one evaluated buildstamp command, found {len(commands)}")
        arguments = commands[0]
        if Path(arguments[0]).stem.casefold() != "cl" or "/c" not in arguments or "$(" in " ".join(arguments):
            raise ValueError(f"{project.name}: invalid buildstamp compiler command: {arguments}")
        yield [source], arguments[1:], f"{project}:PreLinkEvent"


def generate(args):
    root, tracking = args.root.resolve(), args.tracking.resolve()
    typedefs = args.type_libraries.resolve()
    includes = [entry for entry in os.environ.get("INCLUDE", "").split(";") if entry]
    tools = os.environ.get("VCToolsVersion", "")
    version = re.fullmatch(r"14\.(\d+)\.(\d+)", tools)
    if not version:
        raise ValueError(f"Missing MSVC compatibility version: VCToolsVersion={tools}")
    msvc_version = f"19.{version[1]}.{version[2]}"
    expected_arch = "x64" if args.platform == "x64" else "x86"
    if os.environ.get("VSCMD_ARG_TGT_ARCH", "").lower() != expected_arch:
        raise ValueError(f"Visual Studio target architecture must be {expected_arch} for {args.platform}")
    if args.msvc and args.msvc.parent.name.casefold() != expected_arch:
        raise ValueError(f"MSVC compiler path does not match {args.platform}: {args.msvc}")
    if not includes or not any("Windows Kits" in entry for entry in includes):
        raise ValueError(f"Initialize the v143 {args.platform} Visual Studio environment (including Windows SDK INCLUDE)")
    if any(not (typedefs / directory / "msxml6.tlh").is_file()
           for directory in ("editor", "shell", "common")):
        raise ValueError("Missing real COM declarations; run prepare-ubsan-type-libraries.ps1")
    target = "x86_64-pc-windows-msvc" if args.platform == "x64" else "i686-pc-windows-msvc"
    entries, provenance = [], []
    missing = []
    wanted = {name.casefold() for name in args.component}
    found = set()
    build_commit = subprocess.check_output(["git", "-C", str(root), "rev-parse", "--short=12", "HEAD"],
                                           text=True).strip()
    version_header = (root / "src/version.h").read_text(encoding="utf-8-sig")
    version_match = re.search(r'#define\s+FBE_VERSION_STRING\s+"([^"\r\n]+)"', version_header)
    if not version_match:
        raise ValueError("Missing FBE_VERSION_STRING in src/version.h")
    release_version = args.release_version or version_match[1]
    for project, _ in projects(root):
        name = project.stem
        if wanted and name.casefold() not in wanted:
            continue
        found.add(name.casefold())
        evaluated = evaluate(project, args.configuration, args.platform, build_commit, release_version)
        properties = evaluated["Properties"]
        if properties["Platform"] != args.platform or properties["Configuration"] != args.configuration:
            raise ValueError(f"{name}: MSBuild evaluated another configuration or platform")
        log = (project.parent / properties["TLogLocation"] / "CL.command.1.tlog").resolve()
        if not log.is_relative_to(tracking) or not log.is_file():
            missing.append(f"{name} ({log})")
            continue
        active = Counter(normalized(item["FullPath"]) for item in evaluated["Items"]["ClCompile"]
                         if item.get("ExcludedFromBuild", "").lower() != "true" and owns(root, item["FullPath"]))
        if name == "FBE":
            active[normalized(project.parent / "buildstamp.c")] += 1
        translated = {}
        recorded = Counter()
        seen_commands = set()
        for sources, arguments, command_origin in tracked_commands(project, evaluated, log):
            flags = translate(project.parent, sources, arguments)
            for source in sources:
                if source.suffix.lower() not in CPP or not owns(root, source):
                    continue
                source = source.resolve(strict=True)
                recorded[normalized(source)] += 1
                command_key = (normalized(source), tuple(flags))
                if command_key in seen_commands:
                    raise ValueError(f"{name}: duplicate compiler command for {source} ({command_origin})")
                seen_commands.add(command_key)
                relative = source.relative_to(root).as_posix()
                if args.file and not any(relative.casefold() == item.casefold() or
                                         relative.casefold().startswith(item.casefold().rstrip("/") + "/")
                                         for item in args.file):
                    continue
                common = ["/DFBE_CLANG_TYPELIBS", "/I" + str(typedefs), "/I" + str(project.parent), *flags]
                if args.msvc:
                    compiler_arguments = [str(args.msvc), "/c", *common, *("/I" + entry for entry in includes), str(source)]
                else:
                    compiler_arguments = [str(args.clang), "--driver-mode=cl", f"--target={target}",
                                          f"/clang:-fms-compatibility-version={msvc_version}", *common,
                                          *("/imsvc" + entry for entry in includes), str(source)]
                entry = dict(directory=str(project.parent), file=str(source), arguments=compiler_arguments)
                translated[command_key] = entry, command_origin
        if name == "FBE" and sum(path == normalized(project.parent / "buildstamp.c")
                                 for path, _ in seen_commands) != 1:
            raise ValueError(f"{name}: expected exactly one recorded buildstamp command")
        if not translated and not args.file:
            missing.append(f"{name} (no first-party translation units)")
        missing.extend(f"{name} ({path} lacks its {args.platform} command: expected {active[path]}, recorded {recorded[path]})"
                       for path in sorted(active - recorded))
        missing.extend(f"{name} ({path} has an unexpected {args.platform} command: expected {active[path]}, recorded {recorded[path]})"
                       for path in sorted(recorded - active))
        entries.extend(entry for entry, _ in translated.values())
        # ExportHTML historically includes its generated IID/CLSID source in
        # this database. Retain the command but identify its provenance.
        provenance.extend(dict(file=entry["file"], project=name, platform=args.platform,
                               configuration=args.configuration, trackingLog=origin,
                               sourceScope="generated-midl" if name == "ExportHTML" and
                               Path(entry["file"]).name.casefold() == "exporthtml_i.c" else "first-party")
                          for entry, origin in translated.values())
    unmatched = [item for item in args.file if not any(
        Path(entry["file"]).relative_to(root).as_posix().casefold().startswith(item.casefold().rstrip("/") + "/")
        or Path(entry["file"]).relative_to(root).as_posix().casefold() == item.casefold()
        for entry in entries)]
    missing.extend(f"No selected translation units match {item}" for item in unmatched)
    if wanted - found or missing or not entries:
        raise ValueError(f"Incomplete compilation database. Missing: {missing}; unknown: {sorted(wanted - found)}")
    args.output.mkdir(parents=True, exist_ok=True)
    for name, value in (("compile_commands.json", entries), ("compilation-inputs.json", provenance)):
        (args.output / name).write_text(json.dumps(value, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"{len(entries)} compiler commands, {len({item['project'] for item in provenance})} components")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--tracking", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--type-libraries", type=Path, required=True)
    compiler = parser.add_mutually_exclusive_group(required=True)
    compiler.add_argument("--clang", type=Path)
    compiler.add_argument("--msvc", type=Path)
    parser.add_argument("--configuration", choices=["Release", "Debug"], default="Release")
    parser.add_argument("--platform", choices=["Win32", "x64"], default="Win32")
    parser.add_argument("--release-version", help="Release version passed to the corresponding build; defaults to src/version.h")
    parser.add_argument("--component", action="append", default=[])
    parser.add_argument("--file", action="append", default=[])
    args = parser.parse_args()
    try:
        generate(args)
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        print(error, file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
