<# Verifies that CI executes each transferred early suite once. #>
[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$workflow = Get-Content -Raw -LiteralPath (Join-Path $root '.github\workflows\build.yml')
$verify = Get-Content -Raw -LiteralPath (Join-Path $root 'tools\build\verify-release.ps1')
if (-not $workflow.Contains('SkipEarlyRuntimeSuites = $true') -or -not $verify.Contains('[switch]$SkipEarlyRuntimeSuites')) { throw 'CI must explicitly skip suites already run before verify-release.' }
foreach ($scenario in @('test-search-core-suite.ps1','test-export-html-writer.ps1','test-export-html-split.ps1','test-export-html-split-e2e.ps1','test-script-toolbar-lifecycle-runtime.ps1','test-fbe-navigation-scripts-runtime.ps1','test-fbe-script-startup-validation-runtime.ps1','test-fbe-xml-source-theme-v1-runtime.ps1')) {
    if ([regex]::Matches($workflow, [regex]::Escape($scenario)).Count -ne 1) { throw "$scenario must be scheduled exactly once by CI." }
}
if ($workflow -notmatch '(?s)Build Release Win32.*?test-fbe-xml-source-theme-v1-runtime\.ps1.*?-FbeExe \./out/Release/FBE\.exe') { throw 'XML source theme runtime must run directly after the Release Win32 build.' }
if ($verify -notmatch '(?s)if \(-not \$SkipEarlyRuntimeSuites\) \{\s*& \(Join-Path \$repoRoot "tools\\tests\\test-fbe-xml-source-theme-v1-runtime\.ps1"\)') { throw 'verify-release must skip the XML source theme runtime in CI.' }
$buildJob = [regex]::Match($workflow, '(?ms)^  build:\r?\n.*?(?=^  [\w-]+:\r?$|\z)').Value
$nbspStep = [regex]::Match($buildJob, '(?ms)^      - name: NBSP and Undo\r?\n.*?(?=^      - name:|\z)').Value
if (-not $nbspStep -or -not $buildJob.Contains("if: needs.scope.outputs.mode == 'STANDARD' || needs.scope.outputs.mode == 'FULL'") -or $nbspStep -match '(?m)^        if:') {
    throw 'NBSP regressions must run on push and pull request in the Windows build job.'
}
foreach ($test in @(@('test-nbsp-input-runtime.ps1', 3), @('test-nbsp-script-compatibility-runtime.ps1', 2))) {
    $pattern = [regex]::Escape($test[0])
    if ([regex]::Matches($nbspStep, $pattern).Count -ne $test[1] -or
        [regex]::Matches($workflow, $pattern).Count -ne $test[1]) {
        throw "$($test[0]) must run only in the automatic NBSP step with all required variants."
    }
}
$searchSuite = Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot 'test-search-core-suite.ps1')
foreach ($test in 'test-search-typographic-spaces-runtime.ps1', 'test-search-document-adapter-mshtml.ps1') {
    if ([regex]::Matches($searchSuite, [regex]::Escape($test)).Count -ne 1) {
        throw "$test must run once in Search Core."
    }
}
foreach ($static in @('test-plugin-localization-catalog.ps1','test-runtime-lang-export.ps1','test-search-preset-localization.ps1','test-regex-help-runtime-localization.ps1')) {
    if ([regex]::Matches($workflow, [regex]::Escape($static)).Count -gt 1) { throw "$static must not be scheduled twice by CI." }
    if ($verify.Contains($static)) { throw "$static must run exclusively through localization preflight." }
}
foreach ($blockStart in @('if (-not $SkipEarlyRuntimeSuites) {')) {
    if (-not $verify.Contains($blockStart)) { throw 'Default local verifier must retain early suites behind the CI-only skip.' }
}
if ($workflow.Contains('test-interface-theme-policy-runtime.ps1') -or
    [regex]::Matches($verify, 'test-interface-theme-policy-runtime\.ps1').Count -ne 1 -or
    $verify -notmatch '(?m)^& \(Join-Path \$repoRoot "tools\\tests\\test-interface-theme-policy-runtime\.ps1"\) -FbeExe') {
    throw 'Interface theme policy runtime must run once through the mandatory verify-release contour.'
}
# Icon-size stress is already part of lifecycle in both profiles. Do not also
# schedule the standalone convenience runner and repeat its 100 size switches.
if ($workflow.Contains('test-script-icon-size-runtime.ps1') -or $verify.Contains('test-script-icon-size-runtime.ps1')) {
    throw 'Standalone icon-size runner duplicates lifecycle stress coverage.'
}
$lifecycle = Get-Content -Raw -LiteralPath (Join-Path $root 'tools/tests/test-script-toolbar-lifecycle-runtime.ps1')
foreach ($mode in @('portable','installed')) {
    foreach ($scenario in @('script-toolbar-runtime-size','script-icon-size-read')) {
        if ([regex]::Matches($lifecycle, [regex]::Escape("Invoke-Lifecycle '--$mode' '$scenario'")).Count -ne 1) {
            throw "Lifecycle must cover $mode/$scenario exactly once."
        }
    }
}
$tokens = $null; $errors = $null
$verifyAst = [Management.Automation.Language.Parser]::ParseInput($verify, [ref]$tokens, [ref]$errors)
$fb2Step = [regex]::Match($workflow, '(?ms)^      - name: Run FB2 merge, split and file icon regressions\r?\n.*?(?=^      - name:)')
$compileAt = $workflow.IndexOf('- name: Build Release Win32')
$laterRuntimeAt = $workflow.IndexOf('- name: Run XML source theme v1 runtime regression')
if (-not $fb2Step.Success -or $compileAt -lt 0 -or $fb2Step.Index -le $compileAt -or
    $fb2Step.Index -ge $laterRuntimeAt -or $fb2Step.Value -notmatch '(?m)^\s+timeout-minutes: [1-9]\d*\s*$') {
    throw 'FB2 operation and icon checks must have a bounded step between the Release Win32 build and later runtime suites.'
}
$isolation = Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
foreach ($code in @('Resolve-Path -LiteralPath $FbeExe', '(Get-FbeArtifactPolicy).Paths.Runtime',
    'Assert-FbeArtifactPath $runtimeRoot', 'Get-IsolatedFbeRoot', 'Get-FbeArtifactTree', "'portable.ini'",
    'Join-Path $Isolation.DataPath', '$Process.WaitForExit($TimeoutSeconds * 1000)',
    'Stop-IsolatedRuntimeProcess $Process', '$null = $Process.Handle', '$Process.Kill()', '$Process.WaitForExit(10000)',
    '$env:FBE_RUNTIME_FAILURE_ARTIFACTS')) {
    if (-not $isolation.Contains($code)) { throw "Runtime isolation contract is missing $code." }
}
$runtimeCreation = [regex]::Match($isolation, '(?ms)^function New-IsolatedFbeRuntime\s*\{.*?(?=^function |\z)').Value
if ($runtimeCreation -notmatch '(?m)Join-Path \(Get-IsolatedFbeRoot\) \(''fr-'' \+ \[guid\]::NewGuid\(\)\.ToString\(''N''\)\)\s*\r?$') {
    throw 'Runtime creation must use the managed root and keep the full GUID required by the installed-mode registry guard.'
}
# A missing process exit code must fail before any caller can interpret it as 0.
$waitForExit = [regex]::Match($isolation, '(?ms)^function Wait-IsolatedFbeProcess\s*\{.*?(?=^function |\z)').Value
if ([regex]::Matches($waitForExit, '\$Process\.ExitCode\b').Count -ne 1 -or
    $waitForExit -notmatch '(?m)^\s*\$Process\.Refresh\(\)\s*\r?\n\s*if \(-not \$Process\.HasExited\) \{ throw [^\r\n]+\}\s*\r?\n\s*\$exitCode = \$Process\.ExitCode\s*\r?\n\s*if \(\$null -eq \$exitCode\) \{ throw [^\r\n]+\}\s*\r?\n\s*return \$exitCode\s*$') {
    throw 'Runtime isolation must refresh and confirm exit, read ExitCode once, reject null and return the checked value.'
}
foreach ($test in 'test-fbe-fb2-operations-runtime.ps1', 'test-fbe-fb2-file-icons-runtime.ps1') {
    $pattern = [regex]::Escape($test)
    if ([regex]::Matches($workflow, $pattern).Count -ne 1 -or
        $fb2Step.Value -notmatch "$pattern\s+-FbeExe out/Release/FBE\.exe") {
        throw "$test must run once in the early workflow step using the built FBE.exe."
    }
    $calls = @($verifyAst.FindAll({ param($node)
        $node -is [Management.Automation.Language.CommandAst] -and
            $node.InvocationOperator -eq [Management.Automation.Language.TokenKind]::Ampersand -and $node.Extent.Text -match $pattern
    }, $true))
    if ($calls.Count -ne 1 -or -not $calls[0].Extent.Text.Contains('-FbeExe (Join-Path $outputDir "FBE.exe")')) {
        throw "$test must run once with the release executable in verify-release."
    }
    $guard = $calls[0].Parent
    while ($guard -and $guard -isnot [Management.Automation.Language.IfStatementAst]) { $guard = $guard.Parent }
    if (-not $guard -or $guard.Clauses[0].Item1.Extent.Text -ne '-not $SkipEarlyRuntimeSuites') {
        throw "$test must run locally and be skipped by the later CI release gate."
    }
    $body = Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot $test)
    foreach ($code in @('New-IsolatedFbeRuntime -FbeExe $FbeExe', 'New-IsolatedFbeSettingsSeed', "'--portable'",
        'Wait-IsolatedFbeProcess', '-Report $report -TimeoutSeconds $TimeoutSeconds', 'Get-Content -LiteralPath $report -Raw',
        '-ne 0 -or', 'result=PASS', 'finally', 'Complete-IsolatedFbeRuntime')) {
        if (-not $body.Contains($code)) { throw "$test runtime contract is missing $code." }
    }
}
Write-Host 'FB2 operations and file icons CI contract: PASS'
$themeCall = $verifyAst.Find({ param($node)
    $node -is [Management.Automation.Language.CommandAst] -and $node.Extent.Text.Contains('test-interface-theme-policy-runtime.ps1')
}, $true)
for ($parent = $themeCall.Parent; $parent; $parent = $parent.Parent) {
    if ($parent -is [Management.Automation.Language.IfStatementAst]) {
        throw 'Theme policy runtime must be unconditional, including SkipEarlyRuntimeSuites and FAST.'
    }
}
# Win32 and x64 FULL run P0 once through verify-release. Standard x64 has no
# verify-release invocation, so it must run the separate FAST P0 contour once.
$nativeJob = [regex]::Match($workflow, '(?ms)^  native-x64:\s*\r?\n.*?(?=^  [\w-]+:|\z)').Value
$nativeFast = [regex]::Match($nativeJob, '(?ms)^      - name: Verify x64 P0 and DPI behavior\s*\r?\n.*?(?=^      - |\z)').Value
if ([regex]::Matches($verify, 'invoke-prerelease-p0\.ps1').Count -ne 1 -or
    [regex]::Matches($workflow, 'invoke-prerelease-p0\.ps1').Count -ne 1 -or
    -not $nativeFast.Contains("if: needs.scope.outputs.mode != 'FULL'") -or
    -not $nativeFast.Contains('invoke-prerelease-p0.ps1 -FbeExe out/x64/Release/FBE.exe -OutputDirectory out/x64/tests/prerelease-p0') -or
    $nativeFast.Contains('-Full')) { throw 'P0 must run once per architecture: verify-release for Win32/FULL, separate FAST for standard x64.' }
if (-not $workflow.Contains('out/tests/prerelease-p0/**') -or -not $workflow.Contains('name: prerelease-p0-${{ github.sha }}') -or
    -not $nativeJob.Contains('out/x64/tests/prerelease-p0/**') -or -not $nativeJob.Contains('name: prerelease-p0-x64-${{ github.sha }}')) { throw 'CI must publish separate SHA-labelled P0 evidence for both architectures.' }
if ($verify -notmatch '(?s)if \(\$FullValidation\) \{ throw "FullValidation INCOMPLETE:') { throw 'FULL must fail if the verifier reports skipped mandatory checks.' }
$runner = Get-Content -Raw -LiteralPath (Join-Path $root 'tools/tests/invoke-prerelease-p0.ps1')
foreach ($test in @('test-fbe-issue72-runtime.ps1','test-fbe-issue72-save-runtime.ps1','test-fbe-save-timer-runtime.ps1','test-fbe-recovery-history-runtime.ps1','test-fbe-binary-dirty-runtime.ps1','test-fbe-reentrant-close-runtime.ps1','test-fbe-script-form-dirty-runtime.ps1')) {
    if (-not $runner.Contains($test)) { throw "P0 runner is missing $test." }
}
if (-not $runner.Contains('executableSha256') -or -not $runner.Contains('GITHUB_SHA') -or -not $runner.Contains("status='RUNNING'") -or -not $runner.Contains("status='FAIL'")) { throw 'P0 reports must identify the source and binary and distinguish incomplete from failure.' }
$probe = Join-Path ([IO.Path]::GetTempPath()) ('fbe-p0-preflight-' + [guid]::NewGuid().ToString('N'))
try {
    New-Item -ItemType Directory -Path $probe | Out-Null
    $missingExe = Join-Path $probe 'missing.exe'
    $process = Start-Process -FilePath (Get-Process -Id $PID).Path -Wait -PassThru -WindowStyle Hidden -ArgumentList @(
        '-NoProfile', '-File', ('"' + (Join-Path $root 'tools/tests/invoke-prerelease-p0.ps1') + '"'),
        '-FbeExe', ('"' + $missingExe + '"'), '-OutputDirectory', ('"' + $probe + '"'))
    $reports = @(Get-ChildItem -LiteralPath $probe -Recurse -Filter summary.json)
    if ($process.ExitCode -eq 0 -or $reports.Count -ne 1) { throw 'P0 preflight failure must produce one report and a nonzero exit.' }
    $report = Get-Content -Raw -LiteralPath $reports[0].FullName | ConvertFrom-Json
    if ($report.status -ne 'FAIL' -or -not $report.error.Contains('missing.exe') -or $report.sha -notmatch '^[0-9a-f]{40}$' -or $report.results.Count -ne 0) {
        throw 'P0 preflight report must identify the SHA and describe failure before any test runs.'
    }
} finally {
    if (Test-Path -LiteralPath $probe) { Remove-Item -LiteralPath $probe -Recurse -Force }
}
Write-Host 'CI duplicate-suite contract passed.'
