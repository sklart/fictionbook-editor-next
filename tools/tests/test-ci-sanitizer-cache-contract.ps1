[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$workflow = Get-Content -LiteralPath (Join-Path $root '.github/workflows/build.yml') -Raw
$runner = Get-Content -LiteralPath (Join-Path $root 'tools/tests/invoke-sanitizer-ci.ps1') -Raw
foreach ($cache in @('pcre2-cache','hunspell-cache','image-stack-cache','editor-runtime-cache')) {
    if ($workflow -notmatch "(?s)actions/cache/restore@[a-f0-9]{40}(?: #[^\r\n]+)?\s*\r?\n\s*id: $cache") { throw "Missing explicit restore for $cache" }
    if ($workflow -notmatch "(?s)if: steps\.$cache\.outputs\.cache-hit != 'true'\s*\r?\n\s*uses: actions/cache/save@[a-f0-9]{40}(?: #[^\r\n]+)?\s*\r?\n\s*with:.*?key: \`$\{\{ steps\.$cache\.outputs\.cache-primary-key \}\}") { throw "Missing conditional save for $cache" }
}
$compile = $workflow.IndexOf('- name: Build Release Win32')
$save = $workflow.IndexOf('- name: Save PCRE2 cache')
$runtime = $workflow.IndexOf('- name: Run XML source theme v1 runtime regression')
if ($compile -lt 0 -or $save -le $compile -or $runtime -le $save) { throw 'Caches must be saved after a successful build and before runtime tests.' }
foreach ($required in @('Get-FileHash -LiteralPath $compiler','VCToolsVersion','ImageVersion')) {
    if (-not $workflow.Contains($required)) { throw "Missing cache toolchain identity: $required" }
}
$build = Get-Content -LiteralPath (Join-Path $root 'tools/build/build.ps1') -Raw
if ($build -notmatch '(?s)if \(\$ReusePreparedPcre2\).*?& pwsh @pcre2BuildArgs' -or
    $build -notmatch '(?s)if \(\$ReusePreparedImageStack\).*?CmakeBuildTree\.ps1.*?-Action Verify') { throw 'Prepared dependencies must validate their toolchain fingerprints.' }
$catalog = (& (Join-Path $PSScriptRoot 'get-release-test-catalog.ps1') -AsJson -Validate) | ConvertFrom-Json
$ids = @([regex]::Matches($runner, "'(?<id>release\.[^']+)'") | ForEach-Object { $_.Groups['id'].Value })
if ($ids.Count -lt 1 -or $ids.Count -ne @($ids | Select-Object -Unique).Count) { throw 'Focused sanitizer IDs must be nonempty and unique.' }
foreach ($id in $ids) {
    $entry = @($catalog.tests | Where-Object id -eq $id)
    if ($entry.Count -ne 1 -or -not $entry[0].sanitizer.eligible -or 'FAST' -notin $entry[0].sanitizer.contours) { throw "Ineligible focused case: $id" }
}
foreach ($sanitizer in @('asan','ubsan')) {
    $text = Get-Content -Raw -LiteralPath (Join-Path $root ".github/workflows/$sanitizer.yml")
    foreach ($part in @('workflow_call:', '-Platform '+('$'+'{{ matrix.platform }}'), 'inputs.full_validation', 'inputs.diagnostic_cases', '-Focused', 'write-sanitizer-ci-summary.ps1')) {
        if (-not $text.Contains($part)) { throw "$sanitizer is missing $part" }
    }
    if ($text -notmatch '(?s)name: Run (?:sanitizer|UBSan) FULL.*?invoke-sanitizer-ci\.ps1 -Sanitizer (?:Address|Undefined) -AllowUserComRegistration') { throw "$sanitizer FULL must explicitly opt into COM registration on its hosted runner." }
    if ($text -match "(?m)^\s*tags:\s*\[") { throw "$sanitizer would duplicate the tag-triggered reusable job" }
    if ($workflow -notmatch "(?s)release-${sanitizer}:\s*\r?\n\s*needs: scope\s*\r?\n\s*if: needs.scope.outputs.mode == 'FULL'.*\r?\n\s*uses: ./\.github/workflows/$sanitizer.yml") { throw "Release must call $sanitizer on the tagged SHA" }
}
. (Join-Path $PSScriptRoot 'FullAsanShards.ps1')
$plan = @(Get-FbeFullAsanShardPlan -RepositoryRoot $root)
$asanWorkflow = Get-Content -Raw (Join-Path $root '.github/workflows/asan.yml')
$ubsanWorkflow = Get-Content -Raw (Join-Path $root '.github/workflows/ubsan.yml')
$diagnosticWorkflow = Get-Content -Raw (Join-Path $root '.github/workflows/sanitizers.yml')
if ($plan.Count -ne 4 -or $asanWorkflow -notmatch 'aggregate-full-x64:' -or $asanWorkflow -notmatch 'merge-full-asan-shards\.ps1' -or
    $asanWorkflow -notmatch 'inputs.full_validation && inputs.diagnostic_cases == ''''' -or $asanWorkflow -notmatch 'needs: asan') {
    throw 'FULL x64 ASan must have a coverage-checked four-way partition.'
}
$asanMatrixLine = [regex]::Match($asanWorkflow, '(?m)^\s*include:.*fromJSON.*$').Value
$matrixChoices = @([regex]::Matches($asanMatrixLine, "'(?<json>\[[^']*\])'") | ForEach-Object {
    ,@($_.Groups['json'].Value | ConvertFrom-Json)
})
if ($matrixChoices.Count -ne 4 -or
    (@($matrixChoices[0] | ForEach-Object { "$($_.platform):$($_.shard)" }) -join ',') -ne 'Win32:0,x64:1,x64:2,x64:3,x64:4' -or
    (@($matrixChoices[1] | ForEach-Object { "$($_.platform):$($_.shard)" }) -join ',') -ne 'x64:0' -or
    (@($matrixChoices[2] | ForEach-Object { "$($_.platform):$($_.shard)" }) -join ',') -ne 'Win32:0' -or
    (@($matrixChoices[3] | ForEach-Object { "$($_.platform):$($_.shard)" }) -join ',') -ne 'Win32:0,x64:0') {
    throw 'ASan matrix must preserve both architectures outside selected diagnostics and split only FULL x64.'
}
if ($ubsanWorkflow -notmatch 'inputs.diagnostic_cases != '''' && inputs.diagnostic_platform == ''x64'' && ''\["x64"\]''' -or
    $ubsanWorkflow -notmatch 'inputs.diagnostic_cases != '''' && inputs.diagnostic_platform == ''Win32'' && ''\["Win32"\]''' -or
    $ubsanWorkflow -notmatch '\["Win32","x64"\]' -or
    $diagnosticWorkflow -notmatch 'options: \[Both, Win32, x64\]' -or
    @([regex]::Matches($diagnosticWorkflow, "diagnostic_platform: .*needs.scope.outputs.mode == 'DIAGNOSTIC'.*inputs.diagnostic_platform.*'Both'")).Count -ne 2) {
    throw 'Architecture selection must remain restricted to partial diagnostics.'
}
$epubShard = @($plan | Where-Object { 'release.export-epub-cyrillic' -in $_.ids })
if ($epubShard.Count -ne 1 -or 'release.import-epub-batch-dll-abi' -notin $epubShard[0].ids) {
    throw 'EPUB producer and consumer must run in the same shard.'
}
$testSha = 'a' * 40
foreach ($shard in $plan) {
    if (!$shard.cases.Count) { throw 'Empty ASan shard.' }
    $sample = @{commit=$testSha; sanitizer='Address'; platform='x64'; contour='Full'; selfTest='PASS'; selectionComplete=$false; status='PASS'; expectedCount=$shard.cases.Count; plannedCases=$shard.cases; results=@($shard.cases | ForEach-Object { @{name=$_;status='PASS'} })}
    Assert-FbeFullAsanShardSummary -Summary $sample -Expected $shard -Commit $testSha
    # A missing or duplicate invocation must be rejected even when the worker claims PASS.
    foreach ($altered in @(@{results=@($sample.results | Select-Object -Skip 1)},@{results=@($sample.results + $sample.results[0])})) {
        $bad = $sample.Clone(); $bad.results = $altered.results
        $rejected = $false
        try { Assert-FbeFullAsanShardSummary -Summary $bad -Expected $shard -Commit $testSha } catch { $rejected = $true }
        if (!$rejected) { throw 'FULL x64 aggregation accepted incomplete or duplicated coverage.' }
    }
}
. (Join-Path $PSScriptRoot 'SanitizerCatalog.ps1')
$epubExport = $catalog.tests | Where-Object id -eq 'release.export-epub-cyrillic'
$epubImport = $catalog.tests | Where-Object id -eq 'release.import-epub-batch-dll-abi'
$exportCommands = @(Get-FbeSanitizerCommands -Entry $epubExport -Matrices @{} -Sanitizer Undefined)
$importCommands = @(Get-FbeSanitizerCommands -Entry $epubImport -Matrices @{} -Sanitizer Undefined)
if ($exportCommands.Count -ne 1 -or $exportCommands[0] -notmatch '-OutputPath \$epubSmokePath\b' -or
    $importCommands.Count -ne 1 -or $importCommands[0] -notmatch '-SmokeEpubPath \$epubSmokePath\b') {
    throw 'The sanitizer EPUB producer and consumer must use the same diagnostic fixture path.'
}
$testSha = 'a' * 40
Assert-FbeSanitizerProvenance -Head $testSha -BuildCommit $testSha
$rejected = $false
try { Assert-FbeSanitizerProvenance -Head $testSha -BuildCommit ('b' * 40) } catch { $rejected = $true }
if (-not $rejected) { throw 'Sanitizer build from another SHA must be rejected.' }
$registrationCase = @(@{ name='release.import-epub-registration.1' })
$rejected = $false
try { Assert-FbeSanitizerRegistrationIsolation -Cases $registrationCase } catch { $rejected = $true }
if (-not $rejected) { throw 'COM registration must be rejected without an explicit disposable-profile opt-in.' }
$rejected = $false
try { Assert-FbeSanitizerRegistrationIsolation -Cases @(@{ name='custom.1'; command='test-import-epub-registration.ps1 -AllowUserRegistration' }) } catch { $rejected = $true }
if (-not $rejected) { throw 'Custom registration cases must also require a disposable-profile opt-in.' }
Assert-FbeSanitizerRegistrationIsolation -Cases $registrationCase -AllowUserComRegistration
Assert-FbeSanitizerRegistrationIsolation -Cases @(@{ name='release.fbe-file-close-runtime.1' })
$sanitizerRunner = Get-Content -Raw -LiteralPath (Join-Path $root 'tools/tests/run-sanitizers.ps1')
if ($sanitizerRunner -notmatch '(?s)Assert-FbeSanitizerRegistrationIsolation.*?foreach\(\$case in \$cases\)') { throw 'COM registration isolation must be checked before executing cases.' }
if ($workflow -notmatch 'needs: manual-full-gate') { throw 'Publication must wait for the shared FULL gate.' }
foreach ($check in @('scripts','docs')) {
    $file = if ($check -eq 'scripts') { 'check-scripts' } else { 'docs' }
    $trigger = [regex]::Escape("if: needs.scope.outputs.mode == 'FULL'")
    if ($workflow -notmatch "(?s)release-${check}:\s*\r?\n\s*needs: scope\s*\r?\n\s*$trigger[^\r\n]*\r?\n\s*uses: ./\.github/workflows/$file.yml") { throw "Missing release $check gate." }
    if (-not (Get-Content -Raw (Join-Path $root ".github/workflows/$file.yml")).Contains('workflow_call:')) { throw "Missing reusable $check workflow." }
}
if ($workflow -notmatch "(?s)manual-full-gate:.*?always\(\).*?needs: \[scope, validate, build, native-x64, package-x64, package, release-asan, release-ubsan, release-scripts, release-docs, community-runtime, description-paste\].*?needs\.native-x64\.result != 'success'.*?needs\.package-x64\.result != 'success'.*?needs.release-asan.result != 'success'.*?needs.release-ubsan.result != 'success'.*?needs.release-scripts.result != 'success'.*?needs.release-docs.result != 'success'.*?needs.community-runtime.result != 'success'.*?needs.description-paste.result != 'success'") { throw 'Manual full gate must reject skipped or failed x64, packaging, sanitizer, script, documentation and description paste jobs.' }
foreach ($sanitizer in @('asan','ubsan')) {
    if ($workflow -notmatch "(?s)release-${sanitizer}:.*?needs.scope.outputs.mode == 'FULL'.*?uses: ./\.github/workflows/$sanitizer.yml\s*\r?\n\s*with:\s*\r?\n\s*full_validation: .*needs.scope.outputs.mode == 'FULL'") { throw "Manual FULL must explicitly call $sanitizer." }
}
if (-not $runner.Contains("if (`$Focused) { `$arguments.Id = `$ids }")) { throw 'Focused coverage must use the existing -Id selector.' }
$fileClose = Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot 'test-fbe-file-close-runtime.ps1')
if ($fileClose -notmatch 'Get-FbePeMetrics\s+-Path\s+\$iso\.Exe' -or
    $fileClose -notmatch 'test-export-epub-cyrillic\.ps1[^\r\n]*-Platform\s+\$platform[^\r\n]*-ConvertExecutable\s+\$converter' -or
    $fileClose -notmatch 'Join-Path\s+\$iso\.Root\s+''FBEConvertCLI\.exe''') {
    throw 'File Close EPUB fixture must be exported using the native product converter of the selected editor architecture.'
}
$epubFixturePath = Join-Path $PSScriptRoot 'test-export-epub-cyrillic.ps1'
$epubBytes = [IO.File]::ReadAllBytes($epubFixturePath)
if ($epubBytes.Count -lt 3 -or $epubBytes[0] -ne 0xef -or $epubBytes[1] -ne 0xbb -or $epubBytes[2] -ne 0xbf) {
    throw 'Keep UTF-8 BOM on the Cyrillic fixture script for Windows PowerShell 5.1 (Win32).'
}
$epubFixture = Get-Content -Raw -LiteralPath $epubFixturePath
if ($epubFixture -notmatch 'Get-FbePeMetrics\s+-Path\s+\$module' -or
    $epubFixture -notmatch '\$ConvertExecutable\s+export\s+\$FixturePath\s+--format\s+epub' -or
    $epubFixture -notmatch 'ExportEpubNativeSmoke\]::Export\(') { throw 'Preserve both architecture-checked CLI fixture and standalone direct EPUB export routes.' }
if ($epubFixture -notmatch '(?m)^exit 0\s*\z') { throw 'In-process EPUB fixture generation must return an explicit success exit status.' }
Write-Host "CI cache and sanitizer gate contract passed; focused catalog IDs: $($ids.Count)."
