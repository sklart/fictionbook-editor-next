# Project Root

The repository root is the directory containing `FBE.sln`. 

Build scripts must resolve the repository root from their own location; a
developer checkout or CI must not depend on this absolute path.

# Structural boundaries

- Keep top-level `src`, `runtime`, `localization`, `packaging`, `third_party`,
  `tools`, `docs` and the public PowerShell entry points.
- `src/contracts/fbe.idl` is the plug-in COM contract. Its MIDL outputs belong
  only in `build/generated/<Platform>/<Configuration>/fbe-api`
  Do not change this contract incidentally as part of refactoring or other
  structural work. An explicit task whose stated purpose is to evolve the
  public COM API may modify 'src/contracts/fbe.idl'.
  Such changes must preserve backward compatibility: do not renumber or reuse
  existing DISPIDs, do not change existing GUIDs, method signatures, calling
  conventions, ownership rules or the order of existing vtable entries.
  Additive changes must use new identifiers and require affected MIDL,
  contract and runtime verification. Generated MIDL outputs remain untracked
  unless a separate tracked-generated policy explicitly requires otherwise.
- `src/common` is only for code with real consumers outside one product.
  Windows/COM code may remain there when its dependencies are explicit; do not
  present it as portable core.
- Code under `src/fbe` is editor-only. Keep document ownership, HWND/MSHTML,
  selection, undo/redo and recovery semantics in the editor unless a smaller
  operation has an explicit tested boundary.
- Do not import `tools/msbuild/FBE.Common.props` into vendored or generated
  projects. The supported release toolchain remains v143 / VC Tools 14.44.
- First-party C++ sources use the centralized C++17 baseline from
  `FBE.Common.props`; override only `FbeLanguageStandard` for an explicitly
  requested local experiment. Do not apply it to C sources, vendored code or
  generated projects. `/permissive-`, `/Zc:wchar_t` and a C++20 migration are
  separate work items; retain the existing `TreatWChar_tAsBuiltInType=false`.
- `third_party` is pinned vendor content. Do not change paths, versions or
  generate broad formatting changes there without a dedicated task.

# Verification levels

- **LOCAL / affected**: after ordinary edits, build only the changed project
  and run directly related contract, unit or regression tests. Do not run
  `verify-release.ps1` here.
- **STAGE**: after a coherent change, build affected first-party projects in
  Release; run strict warnings for C++ edits and a small related runtime or
  behavior contour. Run `verify-release.ps1` only when the change crosses
  build, release, runtime, package or other broad module boundaries.
- **RELEASE**: run `tools/build/verify-release.ps1`. Run
  `-FullValidation` only before a release/tag, after a major systemic change,
  or on explicit request.
- Create or extend tests only when they are needed to cover the code changed in
  the current session. Run only tests that cover that affected code.
- Run a full test suite only before a release or when the user explicitly
  requests it.
- Do not run `verify-release.ps1` after every edit or every small commit.
  Prefer affected tests during development and run the release gate once after
  a completed stage when warranted. If it has passed and only documentation or
  unrelated code changed afterwards, do not repeat it.

# Engineering diagnostics

Use the tools in [Engineering Quality](docs/engineering-quality.ru.md) when
they answer a question about the current change.

| Change | Verification |
| --- | --- |
| Local C++ edit | Selected Clang-Tidy and affected tests |
| Memory and ownership | Clang-Tidy, independent Cppcheck and ASan |
| Type conversions and arithmetic | Clang-Tidy and UBSan |
| Third-party dependencies | OSV-Scanner and the existing dependency update check |
| Complex defect | Regression test and selected llvm-cov |
| Performance | Tracy diagnosis followed by ordinary Release benchmarks |
| Major subsystem | Relevant integration contour |
| Release candidate | Justified release verification set |

Use disposable profiles and an inactive desktop or isolated CI for GUI
diagnostics. Review static findings against their baseline before enabling the
PR gate. Diagnostic evidence supplements behavioral tests.

# Generated outputs and verification

## Task artifact lifecycle

- Start Codex sessions at the FBE repository root. Prefer the standard build,
  packaging and test entry points. For a script without built-in task
  handling, run `tools/build/Invoke-ArtifactTask.ps1 -ScriptPath <script>`
  with the appropriate `-Kind` and optional `-Arguments` hashtable.
- Use the task's `TEMP` and `TMP` for one-off PowerShell, Python, compiler
  and profiler scratch. Keep accepted evidence in an explicit output
  directory under `out` and reuse compatible Release outputs, dependencies
  and incremental compiler objects.
- Check free space before a disk-intensive operation. Avoid spare copies of
  build trees and never redirect to another drive to bypass a disk-space
  check. For existing external candidate files, record exact paths and
  obtain separate authorization before deletion.
- Before every final response, including analysis, documentation and
  interrupted work, run `tools/build/Complete-ArtifactTask.ps1`. Report
  the cleanup status, reclaimed space and any deferred task or protected
  evidence. The repository Stop hook repeats this check in Codex clients
  that load and trust project hooks.
- Keep registered temporary work within the task. Wait for any subprocesses
  started by a task and collect necessary evidence before the wrapper exits.
  Leave unverified, live or reparse-point paths for explicit inspection.

See [управление артефактами сборки](docs/build-artifact-management.ru.md).

- `build` and `out` are generated. Do not add tracked configuration there.
- Do not commit generated source artifacts from local MIDL, test or staging
  runs unless an explicit tracked-generated policy and freshness check exists.
- Preserve existing package provenance and independent manifest checks; do not
  replace behavior tests with text searches.
- Before a structural commit, run the affected native/behavioral tests and the
  corresponding FAST contracts according to the verification levels above.
- `runtime\Scintilla.dll` and `runtime\Lexilla.dll` are dependency binaries.
  Ordinary builds and tests must not leave them modified; do not commit changes
  to them unless the task explicitly updates Scintilla or Lexilla.
