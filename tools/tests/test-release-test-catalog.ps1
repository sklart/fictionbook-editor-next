<# Ensures the machine-readable release catalog is complete and listable. #>
[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$catalogTool = Join-Path $PSScriptRoot 'get-release-test-catalog.ps1'
& $catalogTool -Validate | Out-Null
$catalog = (& $catalogTool -AsJson | ConvertFrom-Json)
if ($catalog.schemaVersion -ne 2 -or $catalog.generatedFrom -ne 'tools/build/verify-release.ps1') { throw 'Release test catalog metadata is invalid.' }
foreach ($entry in @($catalog.tests)) {
    foreach ($property in @('id', 'path', 'component', 'contours', 'invocations', 'required', 'isolation')) {
        if ($null -eq $entry.PSObject.Properties[$property]) { throw "Catalog entry omits ${property}: $($entry.id)" }
    }
}
foreach ($selection in @(
        @{ Catalog = (& $catalogTool -AsJson -Contour TABLE | ConvertFrom-Json); ExpectedId = 'release.fbe-table-production-roundtrip' },
        @{ Catalog = (& $catalogTool -AsJson -Contour FULL | ConvertFrom-Json); ExpectedId = 'release.fbd-production-roundtrip' }
)) {
    if ($selection.Catalog.tests.id -notcontains $selection.ExpectedId) { throw "Catalog selection omitted $($selection.ExpectedId)." }
}
$fullProfile = (& $catalogTool -AsJson -Contour FULL | ConvertFrom-Json)
$fastProfile = (& $catalogTool -AsJson -Contour FAST | ConvertFrom-Json)
foreach ($profile in @($fastProfile,$fullProfile)) {
    $p0 = @($profile.tests | Where-Object id -eq 'release.prerelease-p0')
    if ($p0.Count -ne 1 -or $p0[0].execution -ne 'release-p0-aggregate' -or
        $p0[0].sanitizer.eligible -or $p0[0].invocations.Count -ne 1 -or
        @(Compare-Object @('prereleaseP0Fast','prereleaseP0Full','binaryDirty') @($p0[0].expectedIdSets) -CaseSensitive).Count) {
        throw 'Catalog must explicitly represent the single P0 aggregate and its nested evidence.'
    }
}
foreach ($scenario in @(
    @{ Id = 'release.fbe-xml-search-engine-2-runtime'; Arguments = @('-Report out/tests/xml-search-engine-2-native.txt', '-Report out/x64/tests/xml-search-engine-2-native.txt') },
    @{ Id = 'release.fbe-xml-count-runtime'; Arguments = @('-FbeExe out/Release/FBE.exe', '-FbeExe out/x64/Release/FBE.exe') },
    @{ Id = 'release.pvs-js-mshtml'; Arguments = @('-FinalAcceptance', '-InteractiveAcceptance', '-DescriptionAcceptance') }
)) {
    $entry = @($fullProfile.tests | Where-Object id -eq $scenario.Id)
    if ($entry.Count -ne 1 -or $entry[0].execution -ne 'community-runtime' -or
        $entry[0].sanitizer.eligible -or $fastProfile.tests.id -contains $scenario.Id -or
        $entry[0].invocations.Count -ne $scenario.Arguments.Count) {
        throw "Wrong FULL Community Runtime catalog entry: $($scenario.Id)"
    }
    foreach ($argument in $scenario.Arguments) {
        if (@($entry[0].invocations | Where-Object { $_.command.Contains($argument) }).Count -ne 1) {
            throw "Community Runtime catalog lost $argument for $($scenario.Id)"
        }
    }
}
$packageState=@($fullProfile.tests | Where-Object id -eq 'release.portable-gui-state')
if($packageState.Count -ne 1 -or $packageState[0].execution -ne 'package-stage' -or
    $packageState[0].requirements -notcontains 'materialized-portable-package' -or
    $packageState[0].invocations[0].source -ne 'tools/build/create-release.ps1' -or $fastProfile.tests.id -contains 'release.portable-gui-state'){
    throw 'FULL must explicitly catalog its separate materialised-package GUI producer.'
}
$docx=@($fullProfile.tests | Where-Object id -eq 'release.docx-architecture-matrix')
if ($docx.Count -ne 1 -or $docx[0].execution -ne 'package-stage' -or
    $docx[0].requirements -notcontains 'cross-architecture-verified-inputs' -or
    $docx[0].invocations.Count -ne 1 -or
    $docx[0].invocations[0].command -notmatch '-RequireVerifiedInputs' -or
    $fastProfile.tests.id -contains 'release.docx-architecture-matrix') {
    throw 'The verified DOCX cross-architecture matrix must run once in FULL package-stage.'
}
foreach ($scenario in @(
    @{id='release.fbe-document-save-runtime'; count=1},
    @{id='release.fbe-background-recovery-lifecycle'; count=1},
    @{id='release.fbe-recovery-identity-runtime'; count=8},
    @{id='release.fbe-recovery-cleanup-lifecycle'; count=4},
    @{id='release.fbe-recovery-runtime'; count=5},
    @{id='release.fbe-recovery-history-runtime'; count=13},
    @{id='release.archive-metadata-numbers'; count=1},
    @{id='release.fbe-small-defects-runtime'; count=1},
    @{id='release.tree-delete-undo-runtime'; count=3}
)) {
    $entry=@($fullProfile.tests | Where-Object id -eq $scenario.id)
    if ($entry.Count -ne 1 -or $entry[0].invocations.Count -ne $scenario.count -or $fastProfile.tests.id -contains $scenario.id) {
        throw "FULL lost required stabilization coverage: $($scenario.id)"
    }
}
$treeUndo=@($fullProfile.tests | Where-Object id -eq 'release.tree-delete-undo-runtime')
if ($treeUndo.Count -ne 1 -or $treeUndo[0].invocations.Count -ne 3 -or !$treeUndo[0].sanitizer.eligible -or
    @($treeUndo[0].sanitizer.expectedChildExitCodes).Count -ne 1 -or $treeUndo[0].sanitizer.expectedChildExitCodes[0] -ne 0 -or
    $treeUndo[0].sanitizer.contours -notcontains 'FULL' -or $fastProfile.tests.id -contains 'release.tree-delete-undo-runtime') {
    throw 'Tree-delete Undo must be a required FULL Release and sanitizer regression with three successful child cases.'
}
$treeCases=@(foreach($invocation in $treeUndo[0].invocations) {
    $match=[regex]::Match($invocation.command,'-Case\s+(before|after|normal)(?:\s|$)')
    if (!$match.Success -or $invocation.source -ne 'tools/build/verify-release.ps1') { throw 'Invalid Tree-delete Undo invocation.' }
    $match.Groups[1].Value
})
if (@(Compare-Object @('before','after','normal') $treeCases -CaseSensitive).Count) { throw 'Tree-delete Undo matrix lost or duplicated a case.' }
$treeRunner=Get-Content -LiteralPath (Join-Path $repoRoot $treeUndo[0].path) -Raw
if ($treeRunner -notmatch '\[FbeHiddenWindowsDesktop\]::new\(\)' -or $treeRunner -notmatch '\$desktop\.Start\(' -or
    $treeRunner -match 'Start-Process|SwitchDesktop') { throw 'Tree-delete Undo must never launch on the user desktop.' }
foreach ($id in @('release.fbe-file-close-runtime', 'release.fbe-new-document-safety-runtime', 'release.fbe-scripting-stage3c', 'release.fbe-scripting-stage3d', 'release.fbe-scripting-examples', 'release.fbe-scripting-clipboard-ole-ci')) {
    if ($fullProfile.tests.id -notcontains $id -or $fastProfile.tests.id -contains $id) {
        throw "Required CI runtime matrix must appear in FULL: $id"
    }
}
$shy=@($fullProfile.tests | Where-Object id -eq 'release.shy-undo-matrix')
if ($shy.Count -ne 1 -or $shy[0].invocations.Count -ne 1 -or !$shy[0].required -or
    $shy[0].execution -ne 'hosted-interactive-runtime' -or $shy[0].requirements -notcontains 'interactive-disposable-session' -or
    $shy[0].expectedIdSets -notcontains 'shyUndoMatrix' -or $shy[0].sanitizer.eligible -or
    $shy[0].invocations[0].command -notmatch '-RequireGitHubHosted' -or $fastProfile.tests.id -contains 'release.shy-undo-matrix') {
    throw 'FULL must include exactly one isolated hosted SHY Undo producer and its exact 32-case ID set.'
}
$requiredSuites = @(& (Join-Path $PSScriptRoot 'get-required-ci-runtime-suites.ps1'))
$workflowLines=Get-Content (Join-Path $repoRoot '.github/workflows/build.yml')
foreach($invocation in ($fullProfile.tests | Where-Object id -eq 'release.fbe-file-close-runtime').invocations) {
    if ($invocation.source -ne '.github/workflows/build.yml' -or $workflowLines[$invocation.line-1] -notmatch 'test-fbe-file-close-runtime.ps1') {
        throw 'Shared runtime catalog must preserve real workflow source locations.'
    }
}
if ($requiredSuites.Count -ne 4 -or @($requiredSuites | Where-Object RequiresGitHubHosted).Count -ne 1) {
    throw 'Required runtime matrix/isolated OLE constraints are incomplete.'
}
foreach ($id in @('release.plugin-settings-runtime', 'release.plugin-options-tabs-runtime')) {
    $entry = @($fullProfile.tests | Where-Object id -eq $id)
    if ($entry.Count -ne 1 -or -not $entry[0].required -or $entry[0].contours -notcontains 'FULL' -or $fastProfile.tests.id -contains $id) {
        throw "Plug-in window/settings runtime must be required in FULL: $id"
    }
}
$pluginTabs = $fullProfile.tests | Where-Object id -eq 'release.plugin-options-tabs-runtime'
if ($pluginTabs.invocations.Count -ne 2 -or
    @($pluginTabs.invocations | Where-Object command -match '-Mode portable').Count -ne 1 -or
    @($pluginTabs.invocations | Where-Object command -match '-Mode installed').Count -ne 1) {
    throw 'FULL must execute plug-in tabs in both Portable and Installed modes exactly once.'
}
$pluginSettings = $fullProfile.tests | Where-Object id -eq 'release.plugin-settings-runtime'
$registryIsolation = $fullProfile.tests | Where-Object id -eq 'release.portable-registry-isolation'
if ($pluginSettings.invocations.Count -ne 1 -or $registryIsolation.invocations.command -notmatch '-SkipPluginSettingsRuntime') {
    throw 'FULL must run the complete plug-in settings regression exactly once.'
}
if ($fullProfile.tests.id -notcontains 'release.source-safety' -or
    $fullProfile.tests.id -notcontains 'release.fbe-table-production-roundtrip' -or
    $fullProfile.tests.id -notcontains 'release.fbd-production-roundtrip') {
    throw 'FULL profile does not contain its FAST, TABLE and FULL scenarios.'
}
foreach ($id in @(
        'release.fbe-status-bar-long-paint-runtime',
        'release.fbe-themed-message-runtime',
        'release.fbe-theme-application-runtime',
        'release.fbe-body-theme-runtime',
		'release.fbe-xml-source-theme-v1-runtime',
        'release.settings-editor-page-runtime',
        'release.fbe-save-decision-runtime',
        'release.fbe-table-production-roundtrip.huge',
        'release.fbe-table-failure-safety.fault-change-colspan-after-normalize',
        'release.fbe-table-structural-production.command-route.insert-row-above',
        'release.fbe-table-structural-production.command-route.delete-column'
    )) {
    if ($catalog.tests.id -notcontains $id) { throw "Catalog omits required scenario: $id" }
}
foreach ($id in @(
        'release.fbe-table-structural-production.edge-spans.target-0-3.operation-delete-column',
        'release.fbe-table-structural-production.combined.target-1-0.operation-delete-row',
        'release.fbe-table-structural-production.colspan.target-0-0.operation-delete-column.then-insert-column-right',
        'release.fbe-table-structural-production.bulk-10x10.target-0-0-9-9.operation-make-header',
        'release.fbe-table-structural-production.toggle-preserve.target-0-0.operation-toggle-header'
    )) {
    if ($catalog.tests.id -notcontains $id) { throw "Catalog omits parameterized table scenario: $id" }
}
if (@($catalog.tests | Where-Object { $_.id -like 'release.fbe-table-structural-production.command-route.*' }).Count -ne 6) {
    throw 'Catalog does not expand all six table command-route operations.'
}
$huge = $catalog.tests | Where-Object id -eq 'release.fbe-table-production-roundtrip.huge'
if ($huge.invocations.command -notmatch '-Huge') { throw 'Catalog loses the -Huge argument of the table stress scenario.' }
$importAbi = $catalog.tests | Where-Object id -eq 'release.import-epub-batch-dll-abi'
if ($importAbi.invocations.command -notmatch '-DllPath' -or $importAbi.invocations.command -notmatch '-ConvertExecutable' -or $importAbi.invocations.command -notmatch '-SmokeEpubPath') {
    throw 'Catalog loses continued arguments of the ImportEPUB ABI scenario.'
}
$pcre2Tests = @($catalog.tests | Where-Object { $_.id -in @('release.pcre2-wrapper', 'release.pcre2-replace', 'release.pcre2-cache') })
if ($pcre2Tests.Count -ne 3 -or @($pcre2Tests | Where-Object { $_.invocations.command -notmatch '@pcre2TestArguments' }).Count -ne 0) {
    throw 'Catalog loses a declared pcre2 splatting invocation.'
}
if (@($pcre2Tests | Where-Object { $null -ne $_.fixtures -or $_.timeoutSeconds -ne 'declared-by-test' }).Count -ne 0) {
    throw 'Catalog must represent legacy unknown metadata explicitly, not as empty metadata.'
}
Write-Host "Release test catalog passed: $($catalog.tests.Count) scenarios."
