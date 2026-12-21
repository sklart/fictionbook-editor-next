"""Regression checks for the compilation database exporter (Windows/MSBuild)."""

import json
import os
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import export_compdb as compdb


class ExportCompdbTest(unittest.TestCase):
    def setUp(self):
        self.temporary = TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.source = self.root / "src/shared.cpp"
        self.source.parent.mkdir()
        self.source.touch()
        (self.root / "src/version.h").write_text('#define FBE_VERSION_STRING "3.0.12"\n')
        self.tracking = self.root / "build"
        self.types = self.root / "types"
        for directory in ("editor", "shell", "common"):
            path = self.types / directory / "msxml6.tlh"
            path.parent.mkdir(parents=True)
            path.touch()
        self.args = SimpleNamespace(root=self.root, tracking=self.tracking, type_libraries=self.types,
                                    component=[], file=[], platform="Win32", configuration="Release",
                                    release_version=None, msvc=Path("tools/HostX64/x86/cl.exe"),
                                    clang=None, output=self.root / "output")
        self.environment = patch.dict(os.environ, {"VCToolsVersion": "14.44.35207", "VSCMD_ARG_TGT_ARCH": "x86",
                                                   "INCLUDE": "C:/Windows Kits/10/include"})
        self.environment.start()
        self.addCleanup(self.environment.stop)

    def project(self, name):
        project = self.root / "src" / name / (name + ".vcxproj")
        project.parent.mkdir()
        log = self.tracking / name / "CL.command.1.tlog"
        log.parent.mkdir(parents=True)
        metadata = {"Properties": {"TLogLocation": str(log.parent), "Platform": "Win32", "Configuration": "Release"},
                    "Items": {"ClCompile": [{"FullPath": str(self.source)}]}}
        return project, log, metadata

    def write_log(self, log, *commands):
        log.write_text("".join(f"^{self.source}\n{command}\n" for command in commands), encoding="utf-16")

    def export(self, projects):
        evaluations = {project: metadata for project, _, metadata in projects}
        with patch.object(compdb, "projects", return_value=[(project, None) for project in evaluations]), \
             patch.object(compdb, "evaluate", side_effect=lambda project, *args: evaluations[project]), \
             patch.object(compdb.subprocess, "check_output", return_value="0123456789ab\n"):
            compdb.generate(self.args)
        return json.loads((self.args.output / "compile_commands.json").read_text(encoding="utf-8"))

    def test_exact_duplicate_is_rejected(self):
        project = self.project("One")
        self.write_log(project[1], "/DFIRST", "/DFIRST")
        with self.assertRaisesRegex(ValueError, "duplicate compiler command"):
            self.export([project])

    def test_distinct_commands_and_projects_are_preserved(self):
        first, second = self.project("One"), self.project("Two")
        first[2]["Items"]["ClCompile"].append({"FullPath": str(self.source), "PreprocessorDefinitions": "SECOND"})
        self.write_log(first[1], "/DFIRST", "/DSECOND")
        self.write_log(second[1], "/DTHIRD")
        entries = self.export([first, second])
        self.assertEqual(len(entries), 3)
        self.assertEqual({entry["file"] for entry in entries}, {str(self.source)})
        self.assertTrue(all(any(flag in entry["arguments"] for entry in entries)
                            for flag in ("/DFIRST", "/DSECOND", "/DTHIRD")))

    def test_wrong_architecture_is_rejected(self):
        self.args.platform = "x64"
        with self.assertRaisesRegex(ValueError, "target architecture"):
            self.export([])

    def test_missing_tlog_is_rejected(self):
        project = self.project("One")
        with self.assertRaisesRegex(ValueError, "CL.command.1.tlog"):
            self.export([project])

    def test_missing_active_source_is_rejected(self):
        project = self.project("One")
        project[1].write_text("", encoding="utf-16")
        with self.assertRaisesRegex(ValueError, "lacks its Win32 command"):
            self.export([project])

    def test_missing_second_command_for_active_source_is_rejected(self):
        project = self.project("One")
        project[2]["Items"]["ClCompile"].append({"FullPath": str(self.source), "PreprocessorDefinitions": "SECOND"})
        self.write_log(project[1], "/DFIRST")
        with self.assertRaisesRegex(ValueError, "expected 2, recorded 1"):
            self.export([project])

    def test_generated_exporthtml_command_is_retained_and_identified(self):
        project = self.project("ExportHTML")
        self.source = project[0].parent / "ExportHTML_i.c"
        self.source.touch()
        project[2]["Items"]["ClCompile"] = [{"FullPath": str(self.source)}]
        self.write_log(project[1], "/DGENERATED")
        entries = self.export([project])
        self.assertEqual(len(entries), 1)
        manifest = json.loads((self.args.output / "compilation-inputs.json").read_text(encoding="utf-8"))
        self.assertEqual(manifest[0]["sourceScope"], "generated-midl")

    def test_buildstamp_conditions_are_evaluated_by_msbuild(self):
        project = self.root / "FBE.vcxproj"
        project.write_text('''<Project xmlns="http://schemas.microsoft.com/developer/msbuild/2003">
  <ItemDefinitionGroup Condition="'$(Configuration)'=='Release'">
    <PreLinkEvent><Command>cl /c /DRELEASE buildstamp.c</Command></PreLinkEvent>
  </ItemDefinitionGroup>
  <ItemDefinitionGroup Condition="('$(Configuration)'=='Release') And ('$(Platform)'=='x64')">
    <PreLinkEvent><Command>cl /c /DX64 buildstamp.c</Command></PreLinkEvent>
  </ItemDefinitionGroup>
  <ItemDefinitionGroup Condition="'$(Configuration)'=='Debug'">
    <PreLinkEvent><Command>cl /c /DDEBUG buildstamp.c</Command></PreLinkEvent>
  </ItemDefinitionGroup>
  <ItemGroup><PreLinkEvent Include="FBE" /></ItemGroup>
</Project>''')
        (self.root / "buildstamp.c").touch()
        log = self.root / "CL.command.1.tlog"
        log.write_text("", encoding="utf-16")
        for configuration, platform, expected in (("Release", "Win32", "/DRELEASE"),
                                                   ("Release", "x64", "/DX64"),
                                                   ("Debug", "Win32", "/DDEBUG")):
            with self.subTest(configuration=configuration, platform=platform):
                evaluated = compdb.evaluate(project, configuration, platform, "0123456789ab", "3.0.12")
                commands = list(compdb.tracked_commands(project, evaluated, log))
                self.assertEqual(len(commands), 1)
                self.assertIn(expected, commands[0][1])

    def test_absent_or_duplicate_buildstamp_is_rejected(self):
        project = self.root / "FBE.vcxproj"
        (self.root / "buildstamp.c").touch()
        log = self.root / "CL.command.1.tlog"
        log.write_text("", encoding="utf-16")
        for count in (0, 2):
            with self.subTest(count=count):
                evaluated = {"Items": {"PreLinkEvent": [{"Command": "cl /c buildstamp.c"}] * count}}
                with self.assertRaisesRegex(ValueError, f"found {count}"):
                    list(compdb.tracked_commands(project, evaluated, log))


if __name__ == "__main__":
    unittest.main()
