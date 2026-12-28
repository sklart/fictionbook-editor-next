[CmdletBinding()]
param(
    [string]$Configuration = "Release",

    [ValidateSet('Win32','x64')][string]$Platform = 'Win32',

    [string]$PlatformToolset = 'v143',

    [string]$BatchOutputDirectory,

    [switch]$SkipUpdateManifest,

    # CI already ran this source-only preflight in validate.
    [switch]$SkipLocalizationPreflight,

    # CI already ran post-build suites in the build job.
    [switch]$SkipEarlyRuntimeSuites,

    # Temporary opt-in: the Split/Undo contour remains incomplete when skipped.
    [switch]$SkipSplitUndo,

    # The affected runtime tests use the interactive Windows clipboard. Skipping
    # them is an explicit incomplete contour, never a successful release gate.
    [switch]$SkipClipboardRuntime,

    # Only enable in a disposable user profile: regsvr32 writes real HKCU keys.
    [switch]$AllowUserComRegistration,

    # Table regressions are intentionally opt-in while portable finalization is
    # in progress. They remain available for their dedicated test contour.
    [switch]$RunTableTests,

    # FAST is the default validation contour. FULL adds GUI, production,
    # stress, benchmark and table regressions for a manual/release gate.
    [switch]$FullValidation,
    [string]$ReleaseVersion,
    [string]$VerificationReport,
    [string]$VerificationId
)

$ErrorActionPreference = "Stop"
if ($SkipClipboardRuntime -and $FullValidation) {
    throw 'SkipClipboardRuntime is supported only by the default contour; FullValidation has not been audited for clipboard use.'
}
if ($FullValidation -and $SkipEarlyRuntimeSuites -and
    ($env:GITHUB_ACTIONS -ne 'true' -or $env:RUNNER_ENVIRONMENT -ne 'github-hosted' -or $env:GITHUB_JOB -ne 'build')) {
    throw 'Only the Win32 hosted Build job may delegate mandatory early FULL suites.'
}

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
if (-not $SkipLocalizationPreflight) {
    & (Join-Path $repoRoot 'tools\tests\test-localization-preflight.ps1')
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
& (Join-Path $repoRoot 'tools\tests\test-third-party-update-pipeline.ps1')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
. (Join-Path $PSScriptRoot 'editor-runtime-helpers.ps1')
$trackedEditorRuntimeSnapshot = Get-TrackedEditorRuntimeDllSnapshot -RepositoryRoot $repoRoot
$outputPrefix = if ($Platform -eq 'x64') { 'out\x64' } else { 'out' }
$outputDir = Join-Path $repoRoot "$outputPrefix\$Configuration"
$editorRuntimeDir = Join-Path $repoRoot $(if ($Platform -eq "x64") { "out\x64\editor-runtime" } else { "out\editor-runtime" })
$runtimeXsl = Join-Path $repoRoot 'runtime\html.xsl'
$stagedXsl = Join-Path $outputDir 'html.xsl'
if (-not (Test-Path -LiteralPath $stagedXsl -PathType Leaf)) { throw "Staged runtime is stale: missing html.xsl at $stagedXsl" }
if ((Get-FileHash -LiteralPath $runtimeXsl -Algorithm SHA256).Hash -ne (Get-FileHash -LiteralPath $stagedXsl -Algorithm SHA256).Hash) {
    throw "Staged runtime is stale: html.xsl differs from runtime/html.xsl."
}
$batchOutputDir = if ($BatchOutputDirectory) {
    $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($BatchOutputDirectory)
} else {
    $outputDir
}
$batchNames = @("FBEConvertCLI.exe", "FBEConvertCLI.pdb")
$pluginDllNames = @("ExportHTML.dll", "ExportDOCX.dll", "ExportEPUB.dll", "ImportEPUB.dll", "ImportEPUBLunaSVG.dll", "ImportFB3.dll", "ExportFB3.dll", "ImportMOBI.dll", "mobi.dll", "ExportPDF.dll", "cairo-2.dll")
$pluginSymbolNames = @("ExportHTML.pdb", "ExportDOCX.pdb", "ExportEPUB.pdb", "ImportEPUB.pdb", "ImportEPUBLunaSVG.pdb", "ImportFB3.pdb", "ExportFB3.pdb", "ImportMOBI.pdb", "ExportPDF.pdb")
function Get-ReleaseOutputPath([string]$Name) {
    $directory = if ($Name -in $batchNames) { $batchOutputDir } elseif ($Name -in ($pluginDllNames + $pluginSymbolNames)) { Join-Path $outputDir 'Plugins' } else { $outputDir }
    return Join-Path $directory $Name
}
$versionHeader = Get-Content -Raw -LiteralPath (Join-Path $repoRoot "src\version.h")
$versionMatch = [regex]::Match(
    $versionHeader,
    '#define\s+FBE_VERSION_STRING\s+"(?<version>\d+\.\d+\.\d+)"'
)

if (-not $versionMatch.Success) {
    throw "Не найден FBE_VERSION_STRING."
}

$expectedVersion = $versionMatch.Groups["version"].Value
$runTables = $RunTableTests -or $FullValidation
$p0Directory = Join-Path $repoRoot "$outputPrefix/tests/prerelease-p0"
if ($VerificationReport) {
    if (!$VerificationId -or $VerificationId -notmatch '^[a-zA-Z0-9-]+$') { throw 'A valid verification ID is required for a receipt.' }
    if (!$ReleaseVersion) { $ReleaseVersion = $expectedVersion }
    . (Join-Path $PSScriptRoot 'ReleaseVerificationReceipt.ps1')
    $receiptIdentity = Get-FbeReleaseVerificationIdentity -RepositoryRoot $repoRoot -Platform $Platform -Configuration $Configuration -ReleaseVersion $ReleaseVersion -BatchOutputDirectory $batchOutputDir
    $p0Directory = Join-Path $p0Directory $VerificationId
    if (Test-Path -LiteralPath $p0Directory) { throw 'Verification ID already has P0 evidence. Start a new verification.' }
}

# Fail before the long GUI suite if this invocation is looking at stale output.
& (Join-Path $PSScriptRoot 'build-provenance.ps1') -Action Validate -Kind CommonCore -Platform $Platform `
    -Configuration $Configuration -CommonDirectory $outputDir
& (Join-Path $PSScriptRoot 'build-provenance.ps1') -Action Validate -Kind Runtime -Platform $Platform `
    -Configuration $Configuration -ProfileDirectory $editorRuntimeDir `
    -BatchDirectory $batchOutputDir
& (Join-Path $repoRoot 'tools\tests\test-development-plugin-layout.ps1') -Platform $Platform `
    -Configuration $Configuration -OutputDirectory $outputDir -BatchOutputDirectory $batchOutputDir
& (Join-Path $repoRoot 'tools\tests\test-conversion-plan.ps1') -Platform $Platform

$requiredFiles = @(
    "FBE.exe",
    "Resources\easter_egg.dll",
    "FBV.exe",
    "ExportHTML.dll",
    "ExportDOCX.dll",
    "ExportEPUB.dll",
    "ExportPDF.dll",
    "cairo-2.dll",
    "ImportEPUB.dll",
    "ImportEPUBLunaSVG.dll",
    "ImportMOBI.dll",
    "mobi.dll",
    "ImportFB3.dll",
    "ExportFB3.dll",
    "FBEConvertCLI.exe",
    "FBShell.dll",
    "Scintilla.dll",
    "Lexilla.dll"
)
$forbiddenFiles = @(
    "pcre.dll",
    "res_rus.dll",
    "res_ukr.dll",
    "res_rus.pdb",
    "res_ukr.pdb"
)

$requiredSymbols = @(
    "FBE.pdb",
    "FBV.pdb",
    "ExportHTML.pdb",
    "ExportDOCX.pdb",
    "ExportEPUB.pdb",
    "ExportPDF.pdb",
    "ImportEPUB.pdb",
    "ImportEPUBLunaSVG.pdb",
    "ImportMOBI.pdb",
    "ImportFB3.pdb",
    "ExportFB3.pdb",
    "FBEConvertCLI.pdb",
    "FBShell.pdb"
)

& (Join-Path $repoRoot "tools\tests\test-update-manifest-candidate.ps1")
& (Join-Path $repoRoot "tools\tests\test-release-test-catalog.ps1")
& (Join-Path $repoRoot "tools\tests\test-runtime-report-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-required-ci-runtime-matrices.ps1")
& (Join-Path $repoRoot "tools\tests\test-ci-utf8-long-path.ps1")
& (Join-Path $repoRoot "tools\tests\test-ci-ole-runtime-evidence.ps1")
& (Join-Path $repoRoot "tools\tests\test-release-test-catalog-table-matrix.ps1")
& (Join-Path $repoRoot "tools\tests\test-build-provenance.ps1")
& (Join-Path $repoRoot "tools\tests\test-resource-id-safety.ps1")
& (Join-Path $repoRoot "tools\tests\test-source-safety.ps1")
& (Join-Path $repoRoot "tools\tests\test-no-tracked-local-build-artifacts.ps1")
& (Join-Path $repoRoot "tools\tests\test-source-line-number-margin.ps1")
& (Join-Path $repoRoot "tools\tests\test-source-updateui-notification.ps1")
& (Join-Path $repoRoot "tools\tests\test-source-scintilla-modern-features.ps1")
& (Join-Path $repoRoot "tools\tests\test-source-idle-toolbar-localization-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-external-file-check-throttle-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-clipboard-listener-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-ui-dirty-state-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-selection-context-cache-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-mainframe-idle-profiler-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-spellcheck-scroll-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-description-idle-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-description-layout.ps1")
$global:LASTEXITCODE = 0
& (Join-Path $repoRoot "tools\tests\test-xml-tag-matcher.ps1") -Platform $Platform
if ($LASTEXITCODE -ne 0) { throw "test-xml-tag-matcher.ps1 failed (exit $LASTEXITCODE)." }
& (Join-Path $repoRoot "tools\tests\test-xml-source-cache-performance.ps1")
$global:LASTEXITCODE = 0
& (Join-Path $repoRoot "tools\tests\test-xml-source-cache-runtime.ps1") -Platform $Platform
if ($LASTEXITCODE -ne 0) { throw "test-xml-source-cache-runtime.ps1 failed (exit $LASTEXITCODE)." }
& (Join-Path $repoRoot "tools\tests\test-editor-runtime-output-isolation.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbd-support-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-archive-document-support.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-document-file-dialog-boundary.ps1")
$global:LASTEXITCODE = 0
& (Join-Path $repoRoot "tools\tests\test-archive-zip-functional.ps1") -Platform $Platform
if ($LASTEXITCODE -ne 0) { throw "test-archive-zip-functional.ps1 failed (exit $LASTEXITCODE)." }
& (Join-Path $repoRoot "tools\tests\test-fb2-schema-metadata.ps1")
& (Join-Path $repoRoot "tools\tests\test-fb2-schema-metadata-culture.ps1")
& (Join-Path $repoRoot "tools\tests\test-fb2-common-boundary.ps1")
if (-not $SkipEarlyRuntimeSuites) {
    & (Join-Path $repoRoot "tools\tests\test-first-party-msbuild-policy.ps1")
}
& (Join-Path $repoRoot "tools\tests\test-release-optimization-profile.ps1") -RequireEffectiveFlags -Platform $Platform
& (Join-Path $repoRoot "tools\tests\test-fbe-contract-generation.ps1") -Configuration $Configuration -Platform $Platform
# The cross-architecture DOCX matrix is an explicit FULL package-stage check.
& (Join-Path $repoRoot "tools\tests\test-fbe-plugin-host-boundary.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-source-helpers-boundary.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-search-boundary.ps1")
& (Join-Path $repoRoot "tools\tests\test-regex-help-markdown.ps1")
& python (Join-Path $repoRoot 'tools\docs\check_scripting_api.py')
if ($LASTEXITCODE -ne 0) { throw 'Проверка документации API скриптов не пройдена.' }
& python (Join-Path $repoRoot 'tools\docs\generate_scripting_api.py') --check --output-dir (Join-Path $outputDir 'Help')
if ($LASTEXITCODE -ne 0) { throw 'Локальный справочник API скриптов отсутствует или устарел.' }
& (Join-Path $repoRoot "tools\tests\test-regex-help-html.ps1")
& (Join-Path $repoRoot "tools\tests\test-regex-help-formatting.ps1")
& (Join-Path $repoRoot "tools\tests\test-regex-help-upload-policy.ps1")
& (Join-Path $repoRoot "tools\tests\test-regex-help-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot 'tools\tests\test-regex-help-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -ScriptingApi -Locale 'ru-RU'
& (Join-Path $repoRoot "tools\tests\test-fbe-find-results-pane-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-settings-background-boundary.ps1")
& (Join-Path $repoRoot "tools\tests\test-package-layout.ps1")
& (Join-Path $repoRoot "tools\tests\test-release-artifact-cleanup.ps1")
& (Join-Path $repoRoot "tools\tests\test-package-layout-copy.ps1")
& (Join-Path $repoRoot "tools\tests\test-package-layout-integration-stage.ps1")
& (Join-Path $repoRoot "tools\tests\test-package-layout-core-stage.ps1")
& (Join-Path $repoRoot "tools\tests\test-fb2-source-structural-context.ps1") -Platform $Platform
& (Join-Path $repoRoot "tools\tests\test-fb2-source-autocomplete.ps1") -Platform $Platform
& (Join-Path $repoRoot "tools\tests\test-source-eol-annotations.ps1")
& (Join-Path $repoRoot "tools\tests\test-source-special-representations.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-source-xml-declaration.ps1") -Platform $Platform -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-source-allocate-lines.ps1")
& (Join-Path $repoRoot "tools\tests\test-editor-runtime-fingerprint.ps1")
& (Join-Path $repoRoot "tools\tests\test-editor-background-assets.ps1") -RuntimeDirectory (Join-Path $outputDir "Backgrounds")
& (Join-Path $repoRoot "tools\tests\test-runtime-directory-layout.ps1") -RuntimeDirectory $outputDir
& (Join-Path $repoRoot "tools\tests\test-editor-background-snapshot-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-editor-background-settings.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-settings-dialog-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-settings-dialog-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -AppearanceDpiOnly
& (Join-Path $repoRoot "tools\tests\test-fbe-inline-style-undo-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -Style code-boundaries
& (Join-Path $repoRoot "tools\tests\test-search-typographic-spaces-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -SourceZeroLengthOnly
& (Join-Path $repoRoot "tools\tests\test-fbe-legacy-todo-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -Scenarios source-regex-diagnostics-runtime
& (Join-Path $repoRoot "tools\tests\test-fbe-table-keyboard-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-inputbox-layout-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
# This P0 contour also runs in CI when early suites are delegated.
& (Join-Path $repoRoot "tools\tests\invoke-prerelease-p0.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -Full:$FullValidation -OutputDirectory $p0Directory
# Mandatory post-build Dark Theme stabilization contour. Each script throws
# on failure and retains its isolated runtime diagnostics for inspection.
& (Join-Path $repoRoot "tools\tests\test-fbe-status-bar-long-paint-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-themed-message-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-theme-application-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-ui-defects-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -Part Menu -MenuCycles 1
& (Join-Path $repoRoot "tools\tests\test-fbe-ui-defects-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -Part Settings -ArtifactDirectory (Join-Path $repoRoot "out\issue64\settings-ui")
& (Join-Path $repoRoot "tools\tests\test-fbe-ui-defects-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -ScaledMenuThemesOnly -ArtifactDirectory (Join-Path $repoRoot "out\issue64\scaled-script-menu")
& (Join-Path $repoRoot "tools\tests\test-issue64-release-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-issue64-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -Mode portable -DeferSettingsDiscovery
& (Join-Path $repoRoot "tools\tests\test-fbe-body-theme-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-interface-theme-policy-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-settings-editor-page-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-save-decision-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-editor-background-regression.ps1")
& (Join-Path $repoRoot "tools\tests\test-editor-background-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-runtime-verification-isolation.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-archive-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-archive-mru-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-save-as-mru-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-failed-open-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-malformed-source-fallback-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-document-lifecycle-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-editor-view-lifecycle-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-context-attribute-bars-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-cli-argument-parsing.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
if (-not $SkipEarlyRuntimeSuites) {
& (Join-Path $repoRoot "tools\tests\test-customizable-toolbar-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-scripts-toolbar-customize-behavior.ps1")
& (Join-Path $repoRoot "tools\tests\test-script-toolbar-lifecycle-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-shift-toolbar-quick-customization-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-navigation-scripts-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-document-tree-viewbar-elements.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-script-startup-validation.ps1")
& (Join-Path $repoRoot "tools\tests\test-script-toolbar-lifecycle-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-script-toolbar-tooltips-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-navigation-startup-mode-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-navigation-scripts-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fb2-quality-checker-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
$global:LASTEXITCODE = 0
& (Join-Path $repoRoot "tools\tests\test-fbe-fb2-operations-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
if ($LASTEXITCODE -ne 0) { throw "test-fbe-fb2-operations-runtime.ps1 failed (exit $LASTEXITCODE)." }
& (Join-Path $repoRoot "tools\tests\test-fbe-fb2-file-icons-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-script-startup-validation-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
}

# Runs once in both local verification and CI, including SkipEarlyRuntimeSuites.
& (Join-Path $repoRoot "tools\tests\test-font-preview-combo-runtime.ps1") -Platform $Platform
& (Join-Path $repoRoot "tools\tests\test-fbe-document-tree-selection-contract.ps1")
foreach ($treeMode in @('portable', 'installed')) {
    & (Join-Path $repoRoot "tools\tests\test-fbe-document-tree-window-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -Mode $treeMode
    & (Join-Path $repoRoot "tools\tests\test-fbe-document-tree-opening-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -Modes $treeMode
}

& (Join-Path $repoRoot "tools\tests\test-issue43-menu-quality-visual-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")

& (Join-Path $repoRoot "tools\tests\test-fbe-table-visual-mode.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-table-structure-boundary.ps1")
# Fast table smoke: real structural edit, live DOM Undo/Redo, Save -> reopen and XSD.
& (Join-Path $repoRoot "tools\tests\test-fbe-table-structural-production.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -FixtureId plain -Operation insert-row-below
& (Join-Path $repoRoot "tools\tests\test-fbe-table-attributes-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-visual-dom-normalizer-boundary.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-clipboard-paste-boundary.ps1")
if ($SkipClipboardRuntime) {
    & (Join-Path $repoRoot "tools\tests\test-fbe-visual-dom-normalizer-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -SkipClipboard
} else {
    & (Join-Path $repoRoot "tools\tests\test-fbe-visual-dom-normalizer-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
}
& (Join-Path $repoRoot "tools\tests\test-fbe-structural-trace-contract.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-cite-poem-undo-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-cite-poem-undo-production.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-body-structural-editor-boundary.ps1")
if ($SkipSplitUndo) {
    Write-Warning 'SKIPPED: Split/Undo production validation; release verification is incomplete.'
} else {
    & (Join-Path $repoRoot "tools\tests\test-fbe-split-container-production.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
}
& (Join-Path $repoRoot "tools\tests\test-fbe-structural-commands.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-structural-commands-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-table-toolbar-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-ui-metrics-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-ui-metrics-runtime.ps1") -Platform $Platform
& (Join-Path $repoRoot "tools\tests\test-fbe-context-attribute-bars.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-editor-view-lifecycle-boundary.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-script-document-path-api.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-script-document-path-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-backup-settings.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-auto-url-detect.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-xml-source-themes.ps1")
& (Join-Path $repoRoot "tools\tests\test-xml-source-current-line.ps1")
if (-not $SkipEarlyRuntimeSuites) {
& (Join-Path $repoRoot "tools\tests\test-fbe-xml-source-theme-v1-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
}
& (Join-Path $repoRoot "tools\tests\test-fbe-filename-state.ps1")
if ($runTables) {
& (Join-Path $repoRoot "tools\tests\test-fbe-delete-table-context-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-delete-table-tree-selection.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-delete-table-toolbar-persistence.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-table-structural-production.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -FixtureId single-only -Operation delete-table -RouteThroughFrame
& (Join-Path $repoRoot "tools\tests\test-fbe-table-toolbar-rendering.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-toolbar-alpha-scale.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-table-tab-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-table-delete-guard-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-table-production-roundtrip.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-table-production-roundtrip.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -Huge
& (Join-Path $repoRoot "tools\tests\test-fbe-table-structural-production.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
foreach ($commandRouteOperation in @('insert-row-above','insert-row-below','delete-row','insert-column-left','insert-column-right','delete-column')) {
& (Join-Path $repoRoot "tools\tests\test-fbe-table-structural-production.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -FixtureId plain -Operation $commandRouteOperation -RouteThroughFrame
}
# Cover the same frame/WM_COMMAND route against a non-rectangular logical grid:
# rowspan, colspan, and mixed header/body cells must round-trip through Undo/Redo.
& (Join-Path $repoRoot "tools\tests\test-fbe-table-structural-production.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -FixtureId combined -Target "1,0" -Operation delete-row -RouteThroughFrame
& (Join-Path $repoRoot "tools\tests\test-fbe-table-structural-production.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -FixtureId plain -Target "1,1" -Operation insert-column-left
& (Join-Path $repoRoot "tools\tests\test-fbe-table-structural-production.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -FixtureId edge-spans -Target "0,3" -Operation delete-column
& (Join-Path $repoRoot "tools\tests\test-fbe-table-structural-production.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -FixtureId rowspan -Target "1,0" -Operation insert-row-below
& (Join-Path $repoRoot "tools\tests\test-fbe-table-structural-production.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -FixtureId combined -Target "1,0" -Operation delete-row
& (Join-Path $repoRoot "tools\tests\test-fbe-table-structural-production.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -FixtureId colspan -Target "0,0" -Operation delete-column -SecondOperation insert-column-right
& (Join-Path $repoRoot "tools\tests\test-fbe-table-structural-production.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -FixtureId rowspan -Target "0,0" -Operation delete-row -SecondOperation insert-row-below
& (Join-Path $repoRoot "tools\tests\test-fbe-table-structural-production.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -FixtureId bulk-10x10 -Target "0,0:9,9" -Operation make-header
& (Join-Path $repoRoot "tools\tests\test-fbe-table-structural-production.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -FixtureId bulk-header-10x10 -Target "0,0:9,9" -Operation make-normal
& (Join-Path $repoRoot "tools\tests\test-fbe-table-structural-production.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -FixtureId all-header -Target "0,0" -Operation make-header
& (Join-Path $repoRoot "tools\tests\test-fbe-table-structural-production.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -FixtureId plain -Target "0,0" -Operation make-normal
& (Join-Path $repoRoot "tools\tests\test-fbe-table-structural-production.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -FixtureId mixed -Target "0,0:2,2" -Operation make-header
& (Join-Path $repoRoot "tools\tests\test-fbe-table-structural-production.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -FixtureId mixed -Target "0,0:2,2" -Operation make-normal
& (Join-Path $repoRoot "tools\tests\test-fbe-table-structural-production.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -FixtureId mixed -Target "1,0:1,2" -Operation make-header
& (Join-Path $repoRoot "tools\tests\test-fbe-table-structural-production.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -FixtureId mixed -Target "0,0:2,0" -Operation make-normal
& (Join-Path $repoRoot "tools\tests\test-fbe-table-structural-production.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -FixtureId preserve -Target "0,0" -Operation make-header
& (Join-Path $repoRoot "tools\tests\test-fbe-table-structural-production.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -FixtureId preserve-header -Target "0,0" -Operation make-normal
& (Join-Path $repoRoot "tools\tests\test-fbe-table-structural-production.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -FixtureId toggle-preserve -Target "0,0" -Operation toggle-header -RuntimeStyle "width: 37px"
& (Join-Path $repoRoot "tools\tests\test-fbe-table-structural-production.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -FixtureId toggle-preserve-header -Target "0,0" -Operation toggle-header -RuntimeStyle "width: 37px"
& (Join-Path $repoRoot "tools\tests\test-fbe-table-structural-performance.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-table-failure-safety.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-table-failure-safety.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -Fault change-colspan-after-normalize
& (Join-Path $repoRoot "tools\tests\test-fbe-table-undo-failure-safety.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
} else {
    Write-Host "Table production checks are not run by default; use -RunTableTests or -FullValidation to enable them."
}
& (Join-Path $repoRoot "tools\tests\test-fbe-test-report-diagnostics.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-binary-serialization.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-binary-save.ps1")
$global:LASTEXITCODE = 0
& (Join-Path $repoRoot "tools\tests\test-fbe-binary-save-runtime.ps1") -Platform $Platform
if ($LASTEXITCODE -ne 0) { throw "test-fbe-binary-save-runtime.ps1 failed (exit $LASTEXITCODE)." }
& (Join-Path $repoRoot "tools\tests\test-fbe-binary-id-differential.ps1") -Platform $Platform -PlatformToolset $PlatformToolset
& (Join-Path $repoRoot "tools\tests\test-fbe-binary-rename-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-image-import-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-block-image-structure-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-image-document-inserter-boundary.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-image-document-inserter-contract.ps1") -Platform $Platform
& (Join-Path $repoRoot "tools\tests\test-fbe-image-document-inserter-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -Platform $Platform
& (Join-Path $repoRoot "tools\tests\test-fbe-empty-image-placeholder.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-empty-image-placeholder-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-js-globals.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-main-js-reliability.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-new-document-metadata-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-main-js-binary-behavior.ps1")
& (Join-Path $repoRoot "tools\tests\test-css-regression.ps1")
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
$global:LASTEXITCODE = 0
& (Join-Path $repoRoot "tools\tests\test-note-preview-regression.ps1")
if ($LASTEXITCODE -ne 0) { throw "test-note-preview-regression.ps1 failed (exit $LASTEXITCODE)." }
& (Join-Path $repoRoot "tools\tests\test-link-navigation.ps1") -Platform $Platform
& (Join-Path $repoRoot "tools\tests\test-fbe-link-navigation-boundary.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-link-navigation-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-reference-navigation-boundary.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-reference-navigation-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-table-mouse-selection-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-image-codec-build-contract.ps1")
$imageImportTestArguments = @{ Configuration = $Configuration }
if ($PlatformToolset) { $imageImportTestArguments.PlatformToolset = $PlatformToolset }
& (Join-Path $repoRoot "tools\tests\test-image-import-native.ps1") -Platform $Platform @imageImportTestArguments
& (Join-Path $repoRoot "tools\tests\test-fb2-binary-inspector.ps1") -Platform $Platform
& (Join-Path $repoRoot "tools\tests\test-fbe-fb2-binary-inspection-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-save-sections-safe-replacement.ps1")
& (Join-Path $repoRoot "tools\tests\test-save-sections-split-behavior.ps1")
& (Join-Path $repoRoot "tools\tests\test-hta-legacy-js.ps1")
if (-not $SkipUpdateManifest) {
    & (Join-Path $repoRoot "tools\tests\test-update-manifest.ps1")
}
& (Join-Path $repoRoot "tools\tests\test-spellcheck-dictionaries.ps1") -Platform $Platform -Configuration $Configuration
if ($LASTEXITCODE -ne 0) { throw "Spellcheck dictionary verification failed: $LASTEXITCODE" }
& (Join-Path $repoRoot "tools\tests\test-fbe-spellcheck-russian-yo.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-spellcheck-corpus-regression.ps1") -Platform $Platform -Configuration $Configuration
& (Join-Path $repoRoot "tools\tests\test-spell-visible-paragraphs.ps1") -Platform $Platform
$pcre2TestArguments = @{
    Configuration = $Configuration
    UsePreparedPcre2 = $true
}
if ($PlatformToolset) {
    $pcre2TestArguments.PlatformToolset = $PlatformToolset
}
if (-not $SkipEarlyRuntimeSuites) {
    & (Join-Path $repoRoot 'tools\tests\test-search-core-suite.ps1') -Platform $Platform -Configuration $Configuration -PlatformToolset $PlatformToolset -FbeExe (Join-Path $outputDir 'FBE.exe')
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
$global:LASTEXITCODE = 0
& (Join-Path $repoRoot "tools\tests\test-pcre2-wrapper.ps1") -Platform $Platform @pcre2TestArguments
if ($LASTEXITCODE -ne 0) { throw "test-pcre2-wrapper.ps1 failed (exit $LASTEXITCODE)." }
$global:LASTEXITCODE = 0
& (Join-Path $repoRoot "tools\tests\test-pcre2-replace.ps1") -Platform $Platform @pcre2TestArguments
if ($LASTEXITCODE -ne 0) { throw "test-pcre2-replace.ps1 failed (exit $LASTEXITCODE)." }
$global:LASTEXITCODE = 0
& (Join-Path $repoRoot "tools\tests\test-pcre2-cache.ps1") -Platform $Platform @pcre2TestArguments
if ($LASTEXITCODE -ne 0) { throw "test-pcre2-cache.ps1 failed (exit $LASTEXITCODE)." }
$epubSmokePath = Join-Path $repoRoot "$outputPrefix\tests\export-epub-cyrillic\fb2-metadata-cyrillic-smoke.epub"
$global:LASTEXITCODE = 0
& (Join-Path $repoRoot "tools\tests\test-export-epub-cyrillic.ps1") -Platform $Platform -Configuration $Configuration -OutputPath $epubSmokePath
if ($LASTEXITCODE -ne 0) { throw "test-export-epub-cyrillic.ps1 failed (exit $LASTEXITCODE)." }
& (Join-Path $repoRoot 'tools\tests\test-import-epub-batch-dll-abi.ps1') `
    -DllPath (Join-Path $outputDir 'Plugins\ImportEPUB.dll') `
    -ConvertExecutable (Join-Path $outputDir 'FBEConvertCLI.exe') `
    -SmokeEpubPath $epubSmokePath
$global:LASTEXITCODE = 0
& (Join-Path $repoRoot "tools\tests\test-export-epub-xhtml11.ps1") -Platform $Platform -Configuration $Configuration
if ($LASTEXITCODE -ne 0) { throw "test-export-epub-xhtml11.ps1 failed (exit $LASTEXITCODE)." }
& (Join-Path $repoRoot "tools\tests\test-plugin-mojibake.ps1")
& (Join-Path $repoRoot "tools\tests\test-plugin-static-runtime.ps1")
& (Join-Path $repoRoot "tools\tests\test-plugin-per-user-registration.ps1")
& (Join-Path $repoRoot "tools\tests\test-plugin-manifest-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-plugin-missing-module.ps1")
& (Join-Path $repoRoot "tools\tests\test-plugin-command-ranges.ps1")
& (Join-Path $repoRoot "tools\tests\test-last-plugin-routing.ps1")
& (Join-Path $repoRoot "tools\tests\test-plugin-v2-abi.ps1") -Configuration $Configuration -Platform $Platform
& (Join-Path $repoRoot "tools\tests\test-plugin-v2-negotiation-policy.ps1")
if ($Configuration -eq 'Release') {
    & (Join-Path $repoRoot 'tools\tests\test-fb3-package.ps1') -Platform $Platform
}
& (Join-Path $repoRoot 'tools\tests\test-fb3-editor-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -BatchOutputDirectory $batchOutputDir
& (Join-Path $repoRoot 'tools\tests\test-fbe-convert.ps1') -FbeConvertExe (Join-Path $outputDir 'FBEConvertCLI.exe')
& (Join-Path $repoRoot 'tools\tests\test-epub-diagnostic-copies.ps1') -FbeConvertExe (Join-Path $outputDir 'FBEConvertCLI.exe')
& (Join-Path $repoRoot 'tools\tests\test-fbe-batch-conversion-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -FbeConvertExe (Join-Path $outputDir 'FBEConvertCLI.exe')
if (-not $SkipEarlyRuntimeSuites) {
    & (Join-Path $repoRoot 'tools\tests\test-fbe-shell-drop-release-gate.ps1') `
        -FbeExe (Join-Path $outputDir 'FBE.exe') -Platform $Platform -EvidenceDirectory (Join-Path $repoRoot "$outputPrefix/tests/shell-import-drop")
}
& (Join-Path $repoRoot "tools\tests\test-export-html-v2-runtime.ps1") -Configuration $Configuration -Platform $Platform
& (Join-Path $repoRoot "tools\tests\test-export-epub-v2-runtime.ps1") -Configuration $Configuration -RuntimeDirectory $outputDir -Platform $Platform
& (Join-Path $repoRoot "tools\tests\test-export-epub-zip-core.ps1") -Platform $Platform -Configuration $Configuration
& (Join-Path $repoRoot "tools\tests\test-export-epub-preflight-log.ps1") -ConvertExecutable (Join-Path $outputDir "FBEConvertCLI.exe")
& (Join-Path $repoRoot "tools\tests\test-export-docx-v2-runtime.ps1") -Configuration $Configuration -Platform $Platform
& (Join-Path $repoRoot "tools\tests\test-import-epub-v2-runtime.ps1") -Platform $Platform -Configuration $Configuration
& (Join-Path $repoRoot 'tools\tests\test-import-epub-fidelity.ps1') -ConvertExecutable (Join-Path $outputDir 'FBEConvertCLI.exe')
& (Join-Path $repoRoot 'tools\tests\test-import-epub-secure-zip.ps1') -FbeConvertExe (Join-Path $outputDir 'FBEConvertCLI.exe')
& (Join-Path $repoRoot "tools\tests\test-prerelease-epub-import.ps1") -Importer (Join-Path $outputDir "FBEConvertCLI.exe")
& (Join-Path $repoRoot "tools\tests\test-prerelease-serialization.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-xml-script-backend-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-xml-script-backend-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-xml-script-com-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-xml-script-com-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -Fbd
# В исходниках ещё есть накопленный исторический набор строк, который будет
# переноситься в JSON-локализации поэтапно. В release-контуре аудит остаётся
# видимым, но не должен блокировать выпуск до фиксации отдельного эталона.
# Строгий режим -FailOnFindings используется в узких regression-fixture.
& (Join-Path $repoRoot "tools\localization\analyze-product-hardcoded-cyrillic.ps1")
& (Join-Path $repoRoot "tools\tests\test-release-notes-format.ps1")
if (-not $SkipEarlyRuntimeSuites) {
& (Join-Path $repoRoot "tools\tests\test-export-html-standalone.ps1")
& (Join-Path $repoRoot "tools\tests\test-export-html-correctness.ps1")
& (Join-Path $repoRoot "tools\tests\test-export-html-settings-xsl.ps1")
& (Join-Path $repoRoot "tools\tests\test-export-html-resource-audit.ps1") -Platform $Platform
& (Join-Path $repoRoot "tools\tests\test-export-html-settings-store.ps1") -Platform $Platform
& (Join-Path $repoRoot "tools\tests\test-export-html-template-selection.ps1")
& (Join-Path $repoRoot "tools\tests\test-export-html-template-resolver-native.ps1") -Platform $Platform
& (Join-Path $repoRoot "tools\tests\test-export-html-writer.ps1") -Platform $Platform
& (Join-Path $repoRoot "tools\tests\test-export-html-split.ps1") -Platform $Platform
& (Join-Path $repoRoot "tools\tests\test-export-html-split-e2e.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-export-html-modes.ps1")
}

& (Join-Path $repoRoot "tools\tests\test-fbe-main-menu-catalog.ps1")
$global:LASTEXITCODE = 0
& (Join-Path $repoRoot "tools\tests\test-fbe-main-menu-mnemonics.ps1")
if ($LASTEXITCODE -ne 0) { throw "test-fbe-main-menu-mnemonics.ps1 failed (exit $LASTEXITCODE)." }
& (Join-Path $repoRoot "tools\tests\test-fbe-find-replace-ui-contract.ps1")
if (-not $SkipLocalizationPreflight) {
    # CI already checked the source-only dialog bindings in validate.
    & (Join-Path $repoRoot "tools\tests\test-fbe-runtime-dialog-coverage.ps1")
}
& (Join-Path $repoRoot "tools\tests\test-fbe-dialog-layout-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-no-fbe-locale-resource-dll.ps1")
& (Join-Path $repoRoot "tools\tests\test-runtime-interface-language-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-document-tree-tooltips-localization.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-next-isolation.ps1")
& (Join-Path $repoRoot "tools\tests\test-portable-deployment-contract.ps1")
if (-not $SkipEarlyRuntimeSuites) {
    & (Join-Path $repoRoot "tools\tests\test-portable-scripts-infrastructure.ps1")
}
& (Join-Path $repoRoot "tools\tests\test-windows-icon-resources.ps1") -Platform $Platform -BinaryDirectory $outputDir
& (Join-Path $repoRoot "tools\tests\test-runtime-paths-cli.ps1") -FbeExecutable (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-portable-copies-isolation.ps1") -FbeExecutable (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-portable-diagnostic-cleanup-isolation.ps1") -FbeExecutable (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-portable-atomic-persistence.ps1")
& (Join-Path $repoRoot "tools\tests\test-mode-aware-updater.ps1")
& (Join-Path $repoRoot "tools\tests\test-mode-aware-updater-behavior.ps1") -FbeExecutable (Join-Path $outputDir "FBE.exe") -Platform $Platform
& (Join-Path $repoRoot "tools\tests\test-runtime-lang-output-layout.ps1") -Configuration $Configuration -OutputDirectory $outputDir
& (Join-Path $repoRoot "tools\tests\test-status-bar-contract.ps1")
& (Join-Path $repoRoot "tools\tests\test-status-bar-unicode.ps1") -Platform $Platform
& (Join-Path $repoRoot "tools\tests\test-status-bar-behavior.ps1") -Platform $Platform
& (Join-Path $repoRoot "tools\tests\test-search-viewport-position.ps1") -Platform $Platform
& (Join-Path $repoRoot "tools\tests\test-fbe-body-source-selection-transfer.ps1")
& (Join-Path $repoRoot "tools\tests\test-fbe-body-source-selection-transfer-behavior.ps1") -Platform $Platform
& (Join-Path $repoRoot "tools\tests\test-fbe-body-source-transition-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-source-normalization-parity.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-source-link-normalization-parity.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
& (Join-Path $repoRoot "tools\tests\test-fbe-source-link-normalization-parity.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -WhitespaceChunkParity
& (Join-Path $repoRoot "tools\tests\test-fbe-body-source-transition-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -ValidationOnly
& (Join-Path $repoRoot "tools\tests\test-language-packs-inventory.ps1")
& (Join-Path $repoRoot "tools\tests\test-nsis-language-pack-plan.ps1")
& (Join-Path $repoRoot "tools\tests\test-nsis-installer-language-fallbacks.ps1")
& (Join-Path $repoRoot "tools\tests\test-nsis-installer-catalog.ps1")
& (Join-Path $repoRoot "tools\tests\test-nsis-legacy-archhandler-cleanup.ps1")
& (Join-Path $repoRoot "tools\tests\test-nsis-components-page-layout.ps1")
& (Join-Path $repoRoot "tools\tests\test-nsis-deployment-modes.ps1")
if (-not $SkipEarlyRuntimeSuites) {
    # CI runs this executable NSIS smoke in the PR build or package job, where
    # the required compiler is provisioned exactly once for that job.
    $global:LASTEXITCODE = 0
    & (Join-Path $repoRoot "tools\tests\test-nsis-install-scopes.ps1") -Platform $Platform
    if ($LASTEXITCODE -ne 0) { throw "test-nsis-install-scopes.ps1 failed (exit $LASTEXITCODE)." }
}
& (Join-Path $repoRoot "tools\tests\test-nsis-ownership-safe-uninstall.ps1")
if (-not $SkipEarlyRuntimeSuites) {
    # CI executes this native NSIS probe alongside its scope smoke, after the
    # compiler is provisioned in the PR build or push/tag package job.
    & (Join-Path $repoRoot "tools\tests\test-prerelease-nsis-state.ps1")
}
& (Join-Path $repoRoot "tools\tests\test-nsis-shell-lifecycle.ps1")
& (Join-Path $repoRoot "tools\tests\test-nsis-uninstall-user-data.ps1")
& (Join-Path $repoRoot "tools\tests\test-bundled-plugin-local-activation.ps1") -Configuration $Configuration -RuntimeDirectory $outputDir -Platform $Platform
if ($AllowUserComRegistration) {
    & (Join-Path $repoRoot "tools\tests\test-import-epub-registration.ps1") -Platform $Platform -Configuration $Configuration -AllowUserRegistration
} else {
    Write-Warning 'SKIPPED: ImportEPUB registration smoke writes the real user registry; local plug-in activation was tested separately.'
}

& (Join-Path $repoRoot "tools\tests\test-fbe-spellcheck-local-edit-performance.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -Mutation formatting -ParagraphCount 750 -VerifyCountIndependence

if ($FullValidation) {
    Write-Host 'Running FULL GUI, production, stress and benchmark validation.'
    & (Join-Path $repoRoot 'tools\tests\test-import-mobi-options-dialog.ps1') -Platform $Platform -WorkRoot (Join-Path $repoRoot "$outputPrefix/tests/mobi-options")
    if ($LASTEXITCODE -ne 0) { throw "ImportMOBI options test failed (exit $LASTEXITCODE)." }
    & (Join-Path $repoRoot 'tools\tests\test-fbe-small-defects-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe')
    & (Join-Path $repoRoot 'tools\tests\test-print-pdf-preview-dialog.ps1') -Platform $Platform -WorkRoot (Join-Path $repoRoot "$outputPrefix/tests/print-pdf-preview")
    if ($LASTEXITCODE -ne 0) { throw "ExportPDF preview test failed (exit $LASTEXITCODE)." }
    & (Join-Path $repoRoot 'tools\tests\test-tree-delete-undo-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -Case before
    & (Join-Path $repoRoot 'tools\tests\test-tree-delete-undo-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -Case after
    & (Join-Path $repoRoot 'tools\tests\test-tree-delete-undo-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -Case normal
    # P0 already covers links, binary, write-error and source-invalid.
    & (Join-Path $repoRoot 'tools\tests\test-fbe-document-save-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe')
    & (Join-Path $repoRoot 'tools\tests\test-fbe-background-recovery-lifecycle.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -ReportPath (Join-Path $repoRoot "$outputPrefix/tests/background-recovery-lifecycle/summary.json")
    $global:LASTEXITCODE = 0
    & (Join-Path $repoRoot 'tools\tests\test-archive-metadata-numbers.ps1') -Platform $Platform
    if ($LASTEXITCODE -ne 0) { throw "test-archive-metadata-numbers.ps1 failed (exit $LASTEXITCODE)." }
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-identity-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe')
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-identity-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -LockedOldSidecar
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-identity-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -LockedSnapshot
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-identity-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -FaultPoint sidecar-create
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-identity-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -FaultPoint sidecar-write
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-identity-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -FaultPoint sidecar-flush
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-identity-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -FaultPoint sidecar-rename
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-identity-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -FaultPoint after-snapshot
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-cleanup-lifecycle.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -LockKind Snapshot -WriteMode Timer
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-cleanup-lifecycle.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -LockKind Snapshot -WriteMode Forced
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-cleanup-lifecycle.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -LockKind Transaction -WriteMode Timer
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-cleanup-lifecycle.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -LockKind Transaction -WriteMode Forced
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe')
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -Automatic
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -NewDocument
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -NativeSaveAs
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -VerifyMissingSnapshot
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-history-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -Case plain
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-history-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -Case emphasis
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-history-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -Case table
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-history-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -Case binary-second
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-history-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -Case binary-clean
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-history-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -Case binary-forced
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-history-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -Case binary-noop
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-history-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -Case description
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-history-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -Case reentrant-new
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-history-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -Case invalid-second
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-history-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -Case links -Restart
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-history-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -Case binary-clean -Restart
    & (Join-Path $repoRoot 'tools\tests\test-fbe-recovery-history-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -Case binary-second -Restart
    & (Join-Path $repoRoot 'tools\tests\test-fbe-binary-store-contract.ps1') -Platform $Platform
    & (Join-Path $repoRoot 'tools\tests\test-fbe-binary-store-runtime.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe')
    & (Join-Path $repoRoot 'tools\tests\test-binary-store-scripting-compatibility.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe')
    if (-not $SkipEarlyRuntimeSuites) {
        $requiredCiRuntimeReport = Join-Path $outputDir '../tests/required-ci-runtime.json'
        & (Join-Path $repoRoot 'tools/tests/invoke-required-ci-runtime-suites.ps1') -FbeExe (Join-Path $outputDir 'FBE.exe') -ReportPath $requiredCiRuntimeReport -Platform $Platform
        & (Join-Path $repoRoot "tools\tests\test-regex-help-visual-runtime.ps1") -ArtifactDirectory (Join-Path $repoRoot 'out/tests/full-regex-help-html')
        & (Join-Path $repoRoot "tools\tests\test-script-hotkey-management-runtime.ps1") -FbeExe (Join-Path $outputDir 'FBE.exe')
    }
    if (-not $SkipSplitUndo) {
        & (Join-Path $repoRoot "tools\tests\test-fbe-split-undo-probe.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -KeepArtifacts
        & (Join-Path $repoRoot "tools\tests\test-fbe-split-ole-undo-probe.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -KeepArtifacts
    } else {
        Write-Warning 'SKIPPED: Split/Undo diagnostic probes.'
    }
    & (Join-Path $repoRoot "tools\tests\test-fbd-production-roundtrip.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
    & (Join-Path $repoRoot "tools\tests\test-source-full-process-benchmark.ps1")
    & (Join-Path $repoRoot "tools\tests\test-words-ownerdata-stress.ps1")
    & (Join-Path $repoRoot "tools\tests\test-fbe-selection-container-control-range.ps1")
    & (Join-Path $repoRoot "tools\tests\test-fbe-binary-production-roundtrip.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
    & (Join-Path $repoRoot "tools\tests\test-description-layout-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -TimeoutSeconds 90
    & (Join-Path $repoRoot "tools\tests\test-description-roundtrip.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
    & (Join-Path $repoRoot "tools\tests\test-fbe-large-binary-production-roundtrip.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
    & (Join-Path $repoRoot "tools\tests\test-fbe-many-binaries-production-stress.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
    & (Join-Path $repoRoot "tools\tests\test-fbe-image-import-generated-id-production.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
    & (Join-Path $repoRoot "tools\tests\test-fbe-spellcheck-local-edit-performance.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -Mutation direct -VerifyCountIndependence
    & (Join-Path $repoRoot "tools\tests\test-fbe-spellcheck-local-edit-performance.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -Mutation script -VerifyCountIndependence
    & (Join-Path $repoRoot "tools\tests\test-fbe-spellcheck-local-edit-performance.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -Mutation large-paragraph -VerifyCountIndependence
	& (Join-Path $repoRoot "tools\tests\test-fbe-spellcheck-scroll-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
	& (Join-Path $repoRoot "tools\tests\test-fbe-clipboard-fallback-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
    & (Join-Path $repoRoot "tools\tests\test-fbe-idle-performance-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
    & (Join-Path $repoRoot "tools\tests\test-fbe-idle-interaction-performance-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
    & (Join-Path $repoRoot "tools\tests\test-image-import-fbe-roundtrip.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -Platform $Platform
    & (Join-Path $repoRoot "tools\tests\test-export-html-images-e2e.ps1") -FbeExe (Join-Path $outputDir "FBE.exe")
    & (Join-Path $repoRoot "tools\tests\test-plugin-settings-runtime.ps1") -Platform $Platform -FbeExe (Join-Path $outputDir "FBE.exe")
    & (Join-Path $repoRoot "tools\tests\test-plugin-options-tabs-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -Mode portable
    & (Join-Path $repoRoot "tools\tests\test-plugin-options-tabs-runtime.ps1") -FbeExe (Join-Path $outputDir "FBE.exe") -Mode installed
    & (Join-Path $repoRoot "tools\tests\test-portable-registry-isolation.ps1") -FbeExecutable (Join-Path $outputDir "FBE.exe") -SkipPluginSettingsRuntime
    & (Join-Path $repoRoot "tools\tests\test-librusec-genres-portable.ps1") -FbeExecutable (Join-Path $outputDir "FBE.exe")
}

& (Join-Path $repoRoot "tools\tests\test-scintilla.ps1") -Platform $Platform `
    -EditorRuntimeDirectory $editorRuntimeDir

# Every binary in the single release must pass the Windows 7 import gate.
& (Join-Path $repoRoot "tools\tests\test-win7-import-input-coverage.ps1") -Platform $Platform
$sharedReleaseFiles = @(
    "FBE.exe", "FBV.exe", "Plugins\ExportHTML.dll", "Plugins\ExportDOCX.dll", "Plugins\ExportEPUB.dll",
    "Plugins\ImportEPUB.dll", "Plugins\ImportEPUBLunaSVG.dll", "Plugins\ImportFB3.dll", "Plugins\ExportFB3.dll",
    "Plugins\ImportMOBI.dll", "Plugins\mobi.dll", "Plugins\ExportPDF.dll", "Plugins\cairo-2.dll", "FBShell.dll"
)
& (Join-Path $repoRoot "tools\tests\check-win7-imports.ps1") -Configuration $Configuration -OutputDirectory $outputDir -IncludeNames $sharedReleaseFiles
& (Join-Path $repoRoot "tools\tests\check-win7-imports.ps1") -Configuration $Configuration -OutputDirectory (Join-Path $repoRoot "out\$Configuration") -IncludeNames @("Lang\Shell\FBVVerbResources.dll")

& (Join-Path $repoRoot "tools\tests\check-win7-imports.ps1") `
    -Configuration $Configuration `
    -OutputDirectory $batchOutputDir `
    -IncludeNames @("FBEConvertCLI.exe")

& (Join-Path $repoRoot "tools\tests\check-win7-imports.ps1") `
    -Configuration $Configuration `
    -OutputDirectory $editorRuntimeDir `
    -IncludeNames @("Scintilla.dll", "Lexilla.dll")

function Test-BinarySecurityFlags {
    param(
        [Parameter(Mandatory)]
        [string]$Path,

        [switch]$RequireControlFlowGuard
    )

    $bytes = [IO.File]::ReadAllBytes($Path)
    if ($bytes.Length -lt 256 -or
        $bytes[0] -ne [byte][char]'M' -or
        $bytes[1] -ne [byte][char]'Z') {
        throw "Некорректный PE-файл: $Path"
    }

    $peOffset = [BitConverter]::ToInt32($bytes, 0x3c)
    if ($peOffset -lt 0 -or $peOffset + 96 -gt $bytes.Length -or
        [Text.Encoding]::ASCII.GetString($bytes, $peOffset, 4) -ne "PE`0`0") {
        throw "Некорректный PE-заголовок: $Path"
    }

    $optionalHeader = $peOffset + 24
    $magic = [BitConverter]::ToUInt16($bytes, $optionalHeader)
    if ($magic -ne 0x10b -and $magic -ne 0x20b) {
        throw "Неподдерживаемый optional header PE в $Path"
    }

    $dllCharacteristics = [BitConverter]::ToUInt16($bytes, $optionalHeader + 70)
    if (($dllCharacteristics -band 0x40) -eq 0) {
        throw "В $Path отсутствует флаг DYNAMIC_BASE (ASLR)."
    }
    if (($dllCharacteristics -band 0x100) -eq 0) {
        throw "В $Path отсутствует флаг NX_COMPAT (DEP)."
    }
    if ($RequireControlFlowGuard -and ($dllCharacteristics -band 0x4000) -eq 0) {
        throw "В $Path отсутствует флаг GUARD_CF (Control Flow Guard)."
    }
}

function Test-PeMachine {
    param([Parameter(Mandatory)][string]$Path, [Parameter(Mandatory)][UInt16]$ExpectedMachine)

    $bytes = [IO.File]::ReadAllBytes($Path)
    $peOffset = [BitConverter]::ToInt32($bytes, 0x3c)
    $machine = [BitConverter]::ToUInt16($bytes, $peOffset + 4)
    if ($machine -ne $ExpectedMachine) {
        throw "$Path имеет PE machine 0x$($machine.ToString('x4')); ожидалось 0x$($ExpectedMachine.ToString('x4'))."
    }
}

$controlFlowGuardFiles = @(
    "FBE.exe",
    "FBV.exe",
    "ExportHTML.dll",
    "ExportDOCX.dll",
    "ExportEPUB.dll",
    "FBShell.dll"
)

foreach ($name in $requiredFiles) {
    $path = Get-ReleaseOutputPath $name

    if (-not (Test-Path -LiteralPath $path)) {
        throw "Отсутствует обязательный результат сборки: $path"
    }

    Test-BinarySecurityFlags -Path $path `
        -RequireControlFlowGuard:($name -in $controlFlowGuardFiles)
    Test-PeMachine -Path $path -ExpectedMachine $(if ($Platform -eq "x64") { 0x8664 } else { 0x014c })
    if ($name -eq 'FBE.exe') {
        . (Join-Path $PSScriptRoot 'PeBinaryMetrics.ps1')
        $metrics = Get-FbePeMetrics $path
        if (!$metrics.protection.largeAddressAware) { throw 'FBE.exe must be large-address aware.' }
        if ($Platform -eq 'x64' -and !$metrics.protection.highEntropyVA) { throw 'FBE.exe x64 requires high-entropy ASLR.' }
    }
}

foreach ($propertyHandler in @(
        @{ Platform = "Win32"; Machine = [UInt16]0x014c },
        @{ Platform = "x64"; Machine = [UInt16]0x8664 }
    )) {
        $directory = Join-Path $repoRoot "out\package\shell-build\$($propertyHandler.Platform)\$Configuration"
        $path = Join-Path $directory "FBShell.dll"
        if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
            throw "Не найдена фактически поставляемая DLL property handler: $path"
        }
        Test-PeMachine -Path $path -ExpectedMachine $propertyHandler.Machine
        Test-BinarySecurityFlags -Path $path -RequireControlFlowGuard
        $info = [Diagnostics.FileVersionInfo]::GetVersionInfo($path)
        if ($info.FileVersion -ne $expectedVersion -or $info.ProductVersion -ne $expectedVersion) {
            throw "$path имеет версии File='$($info.FileVersion)', Product='$($info.ProductVersion)'; ожидалось '$expectedVersion'."
        }
        & (Join-Path $repoRoot "tools\tests\check-win7-imports.ps1") `
            -Configuration $Configuration `
            -OutputDirectory $directory `
            -IncludeNames @("FBShell.dll")
    }

foreach ($name in $forbiddenFiles) {
    $path = Join-Path $outputDir $name
    if (Test-Path -LiteralPath $path) {
        throw "Устаревший runtime-файл не должен попадать в релиз: $path"
    }
}

foreach ($name in $requiredSymbols) {
    $path = Get-ReleaseOutputPath $name
    if (-not (Test-Path -LiteralPath $path)) {
        throw "Отсутствуют обязательные debug symbols: $path"
    }
    if ((Get-Item -LiteralPath $path).Length -eq 0) {
        throw "Файл debug symbols пуст: $path"
    }
}

foreach ($name in @("FBE.exe", "FBV.exe", "ExportHTML.dll", "ExportDOCX.dll", "ExportEPUB.dll", "ImportEPUB.dll", "ImportEPUBLunaSVG.dll", "ImportMOBI.dll", "ExportPDF.dll", "FBEConvertCLI.exe", "FBShell.dll")) {
    $path = Get-ReleaseOutputPath $name
    $info = [Diagnostics.FileVersionInfo]::GetVersionInfo($path)

    if ($info.FileVersion -ne $expectedVersion) {
        throw "$name имеет версию файла '$($info.FileVersion)', ожидалась '$expectedVersion'."
    }

    if ($info.ProductVersion -ne $expectedVersion) {
        throw "$name имеет версию продукта '$($info.ProductVersion)', ожидалась '$expectedVersion'."
    }
}

$requiredFileDescriptions = @{
    "FBE.exe" = "FictionBook Editor Next"
    "FBV.exe" = "FictionBook Validator"
    "ExportHTML.dll" = "FictionBook Editor HTML export plugin"
    "ExportDOCX.dll" = "FictionBook Editor DOCX export plugin"
    "ExportEPUB.dll" = "FictionBook Editor EPUB export plugin"
    "ExportPDF.dll" = "FictionBook Editor PDF export plugin"
    "ImportEPUB.dll" = "FictionBook Editor EPUB import plugin"
    "ImportEPUBLunaSVG.dll" = "FictionBook Editor EPUB SVG cover converter"
    "ImportMOBI.dll" = "FictionBook Editor Mobipocket import plugin"
    "FBEConvertCLI.exe" = "FictionBook Editor Next command-line converter"
    "FBShell.dll" = "FictionBook Editor shell property handler"
}

foreach ($entry in $requiredFileDescriptions.GetEnumerator()) {
    $path = Get-ReleaseOutputPath $entry.Key
    $info = [Diagnostics.FileVersionInfo]::GetVersionInfo($path)

    if ([string]::IsNullOrWhiteSpace($info.FileDescription)) {
        throw "У $($entry.Key) отсутствует метаданные FileDescription."
    }
    if ($info.FileDescription -ne $entry.Value) {
        throw "$($entry.Key) имеет FileDescription '$($info.FileDescription)', ожидалось '$($entry.Value)'."
    }
    if ([string]::IsNullOrWhiteSpace($info.ProductName)) {
        throw "У $($entry.Key) отсутствует метаданные ProductName."
    }
}

$editorVersions = @{
    "Scintilla.dll" = "5.7.0"
    "Lexilla.dll" = "5.6.0"
}
foreach ($name in $editorVersions.Keys) {
    $path = Join-Path $outputDir $name
    $info = [Diagnostics.FileVersionInfo]::GetVersionInfo($path)
    if ($info.FileVersion -ne $editorVersions[$name]) {
        throw "$name имеет версию файла '$($info.FileVersion)', ожидалась '$($editorVersions[$name])'."
    }
}

$mtCandidates = @(
    (Get-Command mt.exe -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Source -First 1),
    (Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin" -Recurse -Filter mt.exe -ErrorAction SilentlyContinue |
        Where-Object { $_.FullName -match '\\x86\\mt\.exe$' } |
        Sort-Object FullName -Descending |
        Select-Object -ExpandProperty FullName -First 1)
) | Where-Object { $_ } | Select-Object -First 1

if (-not $mtCandidates) {
    throw "Не найден mt.exe; невозможно проверить встроенный manifest FBE.exe."
}

$manifestPath = Join-Path ([IO.Path]::GetTempPath()) "FBE-$PID.manifest"
try {
    & $mtCandidates -nologo "-inputresource:$outputDir\FBE.exe;#1" "-out:$manifestPath"
    if ($LASTEXITCODE -ne 0) {
        throw "mt.exe не смог извлечь manifest из FBE.exe."
    }

    [xml]$manifest = Get-Content -Raw -LiteralPath $manifestPath
    $dpiAware = $manifest.SelectSingleNode(
        "//*[local-name()='dpiAware' and namespace-uri()='http://schemas.microsoft.com/SMI/2005/WindowsSettings']"
    )
    $dpiAwareness = $manifest.SelectSingleNode(
        "//*[local-name()='dpiAwareness' and namespace-uri()='http://schemas.microsoft.com/SMI/2016/WindowsSettings']"
    )

    if (-not $dpiAware -or $dpiAware.InnerText.Trim() -ne "true/pm") {
        throw "FBE.exe не помечен legacy-fallback для per-monitor DPI."
    }
    if (-not $dpiAwareness -or $dpiAwareness.InnerText.Trim() -ne "PerMonitorV2,PerMonitor") {
        throw "FBE.exe не объявляет Per-Monitor V2 DPI awareness."
    }
}
finally {
    Remove-Item -LiteralPath $manifestPath -Force -ErrorAction SilentlyContinue
}

& (Join-Path $repoRoot 'tools\build\report-release-binary-sizes.ps1') -ReleaseDirectory $outputDir -BatchOutputDirectory $batchOutputDir -SharedMuiDirectory (Join-Path $repoRoot "out/$Configuration/Lang/Shell") -RequireAll:$FullValidation
Assert-TrackedEditorRuntimeDllSnapshot -RepositoryRoot $repoRoot -Snapshot $trackedEditorRuntimeSnapshot
if ($FullValidation -and -not $SkipEarlyRuntimeSuites -and -not (Get-Content -LiteralPath $requiredCiRuntimeReport -Raw | ConvertFrom-Json).complete) {
    throw "FullValidation incomplete: required external runtime checks are NOT RUN. See $requiredCiRuntimeReport"
}
if ($FullValidation -and ($SkipEarlyRuntimeSuites -or $env:GITHUB_ACTIONS -eq 'true')) {
    . (Join-Path $repoRoot 'tools/tests/CiOleRuntimeMatrix.ps1')
    $hostedOleReceiptHash=Assert-FbeCurrentHostedOleReceipt -RepositoryRoot $repoRoot -Platform $Platform -FbeExe (Join-Path $outputDir 'FBE.exe')
}
$skipped = @()
if ($SkipSplitUndo -or $SkipClipboardRuntime -or -not $AllowUserComRegistration) {
    if ($SkipSplitUndo) { $skipped += 'Split/Undo' }
    if ($SkipClipboardRuntime) { $skipped += 'clipboard runtime' }
    if (-not $AllowUserComRegistration) { $skipped += 'user COM registration smoke' }
    if ($FullValidation) { throw "FullValidation INCOMPLETE: skipped $($skipped -join ', ')." }
    Write-Warning "Release verification for version $expectedVersion is INCOMPLETE: skipped $($skipped -join ', '). All other selected checks completed."
} else {
    Write-Host "Проверка релиза для версии $expectedVersion прошла успешно."
}

if ($VerificationReport) {
    $afterIdentity = Get-FbeReleaseVerificationIdentity -RepositoryRoot $repoRoot -Platform $Platform -Configuration $Configuration -ReleaseVersion $ReleaseVersion -BatchOutputDirectory $batchOutputDir
    foreach ($field in $receiptIdentity.Keys) {
        if ($receiptIdentity[$field] -ne $afterIdentity[$field]) { throw "Verified input changed during release verification: $field" }
    }
    $receipt = [ordered]@{
        schemaVersion=1; status=if ($skipped.Count) { 'COMPLETE_WITH_SKIPS' } else { 'PASS' }
        reachedEnd=$true; verificationId=$VerificationId
        contour=if ($FullValidation) { 'FULL' } else { 'FAST' }
        completedUtc=[DateTime]::UtcNow.ToString('o'); skips=@($skipped)
        p0=(Get-FbeVerificationP0 -Directory $p0Directory -Identity $receiptIdentity -Full:$FullValidation)
        earlyRuntimeDelegated=[bool]$SkipEarlyRuntimeSuites
        hostedOleReceiptSha256=$hostedOleReceiptHash
    }
    foreach ($field in $receiptIdentity.Keys) { $receipt[$field]=$receiptIdentity[$field] }
    Write-FbeVerificationReceipt -Path $VerificationReport -Receipt $receipt
}
