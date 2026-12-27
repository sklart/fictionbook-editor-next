[CmdletBinding()]
param(
    [ValidateSet('Selected','Short','Full')][string]$Contour = 'Short',
    [string[]]$Id,
    [switch]$UseExistingBuild,
    [switch]$IncludeHiddenDesktopTests,
    [string]$LlvmRoot,
    [string]$RuntimeDirectory,
    [string]$Baseline
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$outputDir = Join-Path $root 'out/coverage/Release'
$run = (New-Item -ItemType Directory -Force (Join-Path $root ('out/coverage/results/' + [Guid]::NewGuid().ToString('N')))).FullName
$report = [ordered]@{
    schemaVersion=1; contour=$Contour; status='FAIL'; utc=[DateTime]::UtcNow.ToString('o')
    revision=$null; toolchain=$null; scope=$null; cases=@(); modules=@(); excluded=@(); totals=$null; subsystems=@(); baselineDifference=$null
}
$summary = Join-Path $run 'summary.md'
$totalClock = [Diagnostics.Stopwatch]::StartNew()
$report.timings = [ordered]@{ buildSeconds = $null; workerSeconds = 0.0; reportSeconds = $null; totalSeconds = $null }
$previousProfile = $env:LLVM_PROFILE_FILE
try {
    if ($Contour -eq 'Selected' -and !$Id) { throw 'The Selected contour requires at least one test ID.' }
    if ($Contour -ne 'Selected' -and $Id) { throw 'Specify IDs with the Selected contour.' }
    if ($Contour -eq 'Full' -and $env:GITHUB_ACTIONS -ne 'true') { throw 'The full catalog includes GUI tests. Run Full on the isolated GitHub Actions runner.' }
    $report.revision = (& git -C $root rev-parse HEAD).Trim()
    if ($LASTEXITCODE -or $report.revision -notmatch '^[a-f0-9]{40}$') { throw 'Cannot determine coverage source revision.' }
    $report.scope = if ($env:GITHUB_ACTIONS -eq 'true') { 'isolated CI' } elseif ($IncludeHiddenDesktopTests) { 'console and hidden desktop' } else { 'console only' }

    . (Join-Path $root 'tools/tests/SanitizerCatalog.ps1')
    $catalog = ((& (Join-Path $root 'tools/tests/get-release-test-catalog.ps1') -AsJson -Validate) | ConvertFrom-Json).tests
    $headless = @($catalog | Where-Object { $_.sanitizer.eligible -and !@($_.requirements | Where-Object { $_ }) })
    $shortGui = @('release.fbe-binary-production-roundtrip','release.fbe-file-close-runtime',
        'release.fbe-fb2-operations-runtime','release.fbe-inline-style-undo-runtime','release.fbe-link-navigation-runtime','release.search-core-suite')
    $approvedHidden = @(
        @{id='stabilization.scripting'; command="& (Join-Path `$repoRoot 'tools/tests/test-fbe-script-stabilization.ps1') -FbeExe (Join-Path `$outputDir 'FBE.exe')"}
        @{id='stabilization.profile'; command="& (Join-Path `$repoRoot 'tools/tests/test-profile-transfer-runtime.ps1') -FbeExe (Join-Path `$outputDir 'FBE.exe')"}
        @{id='stabilization.document-save'; command="& (Join-Path `$repoRoot 'tools/tests/test-fbe-document-save-runtime.ps1') -FbeExe (Join-Path `$outputDir 'FBE.exe')"; selectedOnly=$true}
        @{id='stabilization.recovery-snapshot'; command="& (Join-Path `$repoRoot 'tools/tests/test-fbe-recovery-runtime.ps1') -FbeExe (Join-Path `$outputDir 'FBE.exe') -VerifyMissingSnapshot"; selectedOnly=$true}
    )
    $ciCases = @(
        @{name='coverage.fbv-layout'; command="& (Join-Path `$repoRoot 'tools/tests/test-fbv-layout-runtime.ps1') -FbvExe (Join-Path `$outputDir 'FBV.exe') -AuditPath (Join-Path (Split-Path -Parent `$env:LLVM_PROFILE_FILE) 'layout-audit.json')"; requiredModules=@('FBV')}
        @{name='coverage.fbshell-loader'; command="& (Join-Path `$repoRoot 'tools/tests/test-fbshell-loader.ps1') -Platform Win32 -ShellDll (Join-Path `$outputDir 'FBShell.dll')"; requiredModules=@('FBShell')}
        @{name='coverage.epub-svg'; command="& (Join-Path `$repoRoot 'tools/tests/test-import-epub-fidelity.ps1') -ConvertExecutable (Join-Path `$outputDir 'FBEConvertCLI.exe') -Case Fidelity.test_svg_relative_raster_image_matches_embedded_image"; requiredModules=@('FBEConvertCLI','ImportEPUB','ImportEPUBLunaSVG')}
        @{name='coverage.classic-modeless-portable'; command="& (Join-Path `$repoRoot 'tools/tests/test-fbe-classic-modeless-runtime.ps1') -FbeExe (Join-Path `$outputDir 'FBE.exe') -Mode portable"; requiredModules=@('FBE')}
        @{name='coverage.classic-modeless-installed'; command="& (Join-Path `$repoRoot 'tools/tests/test-fbe-classic-modeless-runtime.ps1') -FbeExe (Join-Path `$outputDir 'FBE.exe') -Mode installed"; requiredModules=@('FBE')}
        @{name='coverage.toolbar-size'; command="& (Join-Path `$repoRoot 'tools/tests/test-main-toolbar-size-settings.ps1') -FbeExe (Join-Path `$outputDir 'FBE.exe')"; requiredModules=@('FBE')}
        @{name='coverage.body-source-selection'; command="& (Join-Path `$repoRoot 'tools/tests/test-fbe-community-selection-runtime.ps1') -FbeExe (Join-Path `$outputDir 'FBE.exe')"; requiredModules=@('FBE')}
    )
    $entries = switch ($Contour) {
        'Selected' {
            $eligible = if ($env:GITHUB_ACTIONS -eq 'true') { @($catalog | Where-Object { $_.sanitizer.eligible -and 'release.import-epub-registration' -ne $_.id }) } else { $headless }
            $known = @($eligible.id)
            if ($IncludeHiddenDesktopTests -or $env:GITHUB_ACTIONS -eq 'true') { $known += $approvedHidden.id }
            if ($env:GITHUB_ACTIONS -eq 'true') { $known += $ciCases.name }
            $unknown = @($Id | Where-Object { $_ -notin $known })
            if ($unknown.Count) { throw "Unavailable or unsafe coverage tests in this environment: $($unknown -join ', ')" }
            $eligible | Where-Object id -in $Id
        }
        'Short' {
            $catalog | Where-Object {
                $_.id -eq 'release.fbe-convert' -or ($env:GITHUB_ACTIONS -eq 'true' -and $_.id -in $shortGui)
            }
        }
        'Full' {
            $catalog | Where-Object { $_.sanitizer.eligible -and $_.id -ne 'release.import-epub-registration' }
        }
    }
    $matrices = Get-FbeSanitizerMatrices -RepositoryRoot $root
    $cases = @(foreach ($entry in $entries) {
        $variant = 0
        foreach ($command in (Get-FbeSanitizerCommands -Entry $entry -Matrices $matrices)) {
            $requiredModules = @(
                if ($command -match "'FBE\.exe'") { 'FBE' }
                if ($command -match "'FBEConvertCLI\.exe'") { 'FBEConvertCLI' }
            )
            @{ name=$entry.id+'.'+(++$variant); command=$command; requiredModules=$requiredModules }
        }
    })
    if ($IncludeHiddenDesktopTests -or $env:GITHUB_ACTIONS -eq 'true') {
        foreach ($case in $approvedHidden) {
            if (($Contour -eq 'Selected' -and $case.id -in $Id) -or ($Contour -ne 'Selected' -and !$case.ContainsKey('selectedOnly'))) {
                $cases += @{name=$case.id;command=$case.command;requiredModules=@('FBE')}
            }
        }
    }
    if ($env:GITHUB_ACTIONS -eq 'true' -and $Contour -ne 'Short') {
        $cases += @($ciCases | Where-Object { $Contour -eq 'Full' -or $_.name -in $Id })
    }
    Assert-FbeSanitizerRegistrationIsolation -Cases $cases
    if (!$cases.Count) { throw 'No coverage cases selected.' }

    if (!$UseExistingBuild) {
        $arguments = @('-NoLogo','-NoProfile','-File',(Join-Path $root 'tools/build/build.ps1'),'-EnableCoverage')
        if ($LlvmRoot) { $arguments += @('-LlvmRoot',$LlvmRoot) }
        if ($RuntimeDirectory) { $arguments += @('-CoverageRuntimeDirectory',$RuntimeDirectory) }
        $buildClock = [Diagnostics.Stopwatch]::StartNew()
        & pwsh @arguments
        $code = $LASTEXITCODE
        $report.timings.buildSeconds = $buildClock.Elapsed.TotalSeconds
        if ($code) { throw "Coverage build failed ($code)." }
    }
    $build = Get-Content -Raw -LiteralPath (Join-Path $outputDir 'fbe-coverage.json') | ConvertFrom-Json
    if ($build.mode -ne 'coverage' -or $build.publishable -or $report.revision -cne $build.commit) {
        throw 'Coverage build provenance differs from the current revision.'
    }
    $changes = @(& git -C $root -c diff.ignoreSubmodules=all status --porcelain -- src runtime tools/msbuild)
    if ($LASTEXITCODE -or $build.sourceChanges.Count -or $changes.Count) {
        $changed = @($build.sourceChanges) + $changes | Sort-Object -Unique
        throw "Cannot verify committed source and build policy for coverage. Changed paths: $($changed -join '; ')"
    }
    $report.toolchain = $build.toolchain
    $report.excluded = $build.uninstrumented
    foreach ($module in $build.modules) {
        if ((Get-FileHash -LiteralPath (Join-Path $outputDir $module.path)).Hash -cne $module.sha256) {
            throw "Coverage binary changed after build: $($module.path)"
        }
    }
    & (Join-Path $root 'tools/build/Import-VsDevEnvironment.ps1') -PlatformToolset v143 -VcVarsVersion '14.44'
    $raw = @()
    $caseFailures = $false
    foreach ($case in $cases) {
        Write-Host "Collecting coverage for $($case.name)"
        $caseDir = (New-Item -ItemType Directory -Force (Join-Path $run $case.name)).FullName
        $caseFile = Join-Path $caseDir 'case.json'
        @{command=$case.command;outputDirectory=$outputDir;sanitizer='Coverage'} |
            ConvertTo-Json | Set-Content -LiteralPath $caseFile -Encoding utf8
        $env:LLVM_PROFILE_FILE = Join-Path $caseDir '%p-%m.profraw'
        $workerClock = [Diagnostics.Stopwatch]::StartNew()
        & pwsh -NoLogo -NoProfile -File (Join-Path $root 'tools/tests/SanitizerWorker.ps1') -CaseFile $caseFile *> (Join-Path $caseDir 'test.log')
        $code = $LASTEXITCODE
        $workerSeconds = $workerClock.Elapsed.TotalSeconds
        $report.timings.workerSeconds += $workerSeconds
        $profileFiles = @(Get-ChildItem -LiteralPath $caseDir -Filter '*.profraw')
        $profiles = @($profileFiles | Where-Object Length -gt 0)
        $profileModules = @($profiles | ForEach-Object { ($_.Name -split '-',2)[0] })
        $missing = @($case.requiredModules | Where-Object { $_ -notin $profileModules })
        $complete = $code -eq 0 -and $profiles.Count -gt 0 -and $profiles.Count -eq $profileFiles.Count -and !$missing.Count
        $caseFailures = $caseFailures -or !$complete
        $raw += $profiles
        $report.cases += @{name=$case.name; exitCode=$code; rawProfiles=$profiles.Count;
            workerSeconds=$workerSeconds; rawProfileBytes=[long](($profiles | Measure-Object Length -Sum).Sum);
            emptyProfiles=$profileFiles.Count-$profiles.Count; missingModules=$missing; complete=$complete}
    }
    if (!$raw.Count) { throw 'No nonempty raw coverage profiles.' }
    $reportClock = [Diagnostics.Stopwatch]::StartNew()
    $moduleNames = @($build.modules | ForEach-Object { [IO.Path]::GetFileNameWithoutExtension($_.path) })
    $rawByModule = $raw | Group-Object { ($_.Name -split '-',2)[0] } -AsHashTable
    $report.unidentifiedProfiles = @($rawByModule.Keys | Where-Object { $_ -notin $moduleNames })
    if ($report.unidentifiedProfiles.Count) { $caseFailures = $true }
    $cov = $build.toolchain.reportTool
    $filter = '--ignore-filename-regex=(^|[/\\])([Tt][Hh][Ii][Rr][Dd]_[Pp][Aa][Rr][Tt][Yy]|[Bb][Uu][Ii][Ll][Dd])[/\\]|[Pp]rogram [Ff]iles|[/\\]fbe[/\\]extras[/\\]|(ExportEPUB|ExportDOCX)_i\.[ch]$|[/\\]tools[/\\]msbuild[/\\]'
    $metrics = @('lines','functions','regions','branches')
    $html = (New-Item -ItemType Directory -Force (Join-Path $run 'html')).FullName
    $htmlIndex = @('<!doctype html><meta charset="utf-8"><title>FBE Next Code Coverage</title><h1>FBE Next Code Coverage</h1><ul>')
    $sourceStats = @()
    $textReport = Join-Path $run 'coverage.txt'
    foreach ($module in $build.modules) {
        $name = [IO.Path]::GetFileNameWithoutExtension($module.path)
        $moduleDirectory = (New-Item -ItemType Directory -Force (Join-Path $run "modules/$name")).FullName
        $binary = Join-Path $outputDir $module.path
        $moduleProfiles = @($rawByModule[$name] | Where-Object { $_ })
        $profileOptions = @('-empty-profile',$filter)
        $mergeSeconds = 0.0
        if ($moduleProfiles.Count) {
            $list = Join-Path $moduleDirectory 'profiles.txt'
            $moduleProfiles.FullName | Set-Content -LiteralPath $list -Encoding utf8NoBOM
            $profdata = Join-Path $moduleDirectory 'coverage.profdata'
            $mergeClock = [Diagnostics.Stopwatch]::StartNew()
            & $build.toolchain.profileMerger merge -sparse --failure-mode=any "--input-files=$list" -o $profdata 2> (Join-Path $moduleDirectory 'profdata.log')
            $mergeSeconds = $mergeClock.Elapsed.TotalSeconds
            if ($LASTEXITCODE) { throw "Coverage profiles for $name were unreadable or incompatible." }
            $profileOptions[0] = "-instr-profile=$profdata"
        }
        $json = Join-Path $moduleDirectory 'coverage.json'
        $exportLog = Join-Path $moduleDirectory 'export.log'
        $moduleReportClock = [Diagnostics.Stopwatch]::StartNew()
        & $cov export $binary @profileOptions -summary-only 2> $exportLog | Set-Content -LiteralPath $json -Encoding utf8NoBOM
        $exportExit = $LASTEXITCODE
        if ($exportExit) {
            # Keep the exact module so a reader failure can be investigated
            # without rebuilding a potentially different binary.
            Copy-Item -LiteralPath $binary -Destination $moduleDirectory -ErrorAction Continue
            # Test the same mapping without recorded counters to distinguish
            # an unreadable binary mapping from a profile-dependent failure.
            if ($moduleProfiles.Count) {
                $emptyLog = Join-Path $moduleDirectory 'export-empty-profile.log'
                & $cov export $binary -empty-profile $filter -summary-only 2> $emptyLog | Out-Null
                $emptyExit = $LASTEXITCODE
                [ordered]@{
                    module = $module.path
                    recordedProfileExit = $exportExit
                    emptyProfileExit = $emptyExit
                    recordedProfileLog = 'export.log'
                    emptyProfileLog = 'export-empty-profile.log'
                } | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $moduleDirectory 'export-failure.json') -Encoding utf8NoBOM
            }
            throw "LLVM coverage JSON export failed for $name (exit $exportExit). See $exportLog."
        }
        $dummy = @()
        if (Select-String -LiteralPath $exportLog -Pattern 'mismatched data' -Quiet) {
            $debugLog = Join-Path $moduleDirectory 'hash-mismatches.log'
            $debugOutput = Join-Path $moduleDirectory 'dump-output.txt'
            # Debug summaries write to one stream from each file-report worker.
            & $cov export $binary @profileOptions --summary-only --dump --num-threads=1 > $debugOutput 2> $debugLog
            $debugExit = $LASTEXITCODE
            if ($debugExit) {
                Copy-Item -LiteralPath $binary -Destination $moduleDirectory -ErrorAction Continue
                throw "LLVM coverage mismatch audit failed for $name (exit $debugExit). See $debugLog."
            }
            $audit = & python (Join-Path $PSScriptRoot 'check-coverage-placeholders.py') $binary $debugLog
            $auditExit = $LASTEXITCODE
            if ($audit) {
                $audit | Set-Content -LiteralPath (Join-Path $moduleDirectory 'hash-mismatches.json') -Encoding utf8
                $dummy = @((ConvertFrom-Json $audit).dummyMappings)
            }
            if ($auditExit) { $caseFailures = $true }
        }
        "### $($module.path)" | Add-Content -LiteralPath $textReport -Encoding utf8
        & $cov report $binary @profileOptions 2> (Join-Path $moduleDirectory 'text.log') |
            Add-Content -LiteralPath $textReport -Encoding utf8
        if ($LASTEXITCODE) { throw "LLVM coverage text export failed for $name." }
        $htmlLog = Join-Path $moduleDirectory 'html.log'
        # Windows paths which differ only by case can otherwise race for one view.
        & $cov show $binary @profileOptions -format=html -show-branches=count --num-threads=1 "-output-dir=$html/$name" 2> $htmlLog
        if ($LASTEXITCODE -or (Select-String -LiteralPath $htmlLog -Pattern '^error:' -Quiet)) {
            throw "LLVM coverage HTML export failed for $name. See $htmlLog."
        }
        $htmlIndex += ('<li><a href="{0}/index.html">{1}</a></li>' -f $name,$module.path)
        $data = (Get-Content -Raw -LiteralPath $json | ConvertFrom-Json).data[0]
        $sourceStats += $data.files
        $report.modules += @{path=$module.path; covered=$data.totals; profiles=$moduleProfiles.Count; dummyMappings=$dummy.Count
            mergeSeconds=$mergeSeconds; reportSeconds=$moduleReportClock.Elapsed.TotalSeconds
            evidence=if ($moduleProfiles.Count) {'recorded profiles'} else {'no runtime profiles'}}
    }
    ($htmlIndex + '</ul>') | Set-Content -LiteralPath (Join-Path $html 'index.html') -Encoding utf8
    $report.totals = [ordered]@{}
    foreach ($metric in $metrics) {
        $count = [long]($report.modules | ForEach-Object { $_.covered.$metric.count } | Measure-Object -Sum).Sum
        $covered = [long]($report.modules | ForEach-Object { $_.covered.$metric.covered } | Measure-Object -Sum).Sum
        $report.totals[$metric] = @{count=$count; covered=$covered; percent=if ($count) {100*$covered/$count} else {0}}
    }
    $owned = (Join-Path $root 'src') + [IO.Path]::DirectorySeparatorChar
    $unexpectedSources = @($sourceStats | Where-Object {
        ![IO.Path]::GetFullPath($_.filename, $root).StartsWith($owned,[StringComparison]::OrdinalIgnoreCase)
    })
    if ($unexpectedSources.Count) { throw "Out-of-scope coverage source: $($unexpectedSources[0].filename)" }
    $report.subsystems = @(foreach ($group in ($sourceStats | Where-Object {
        [IO.Path]::GetFullPath($_.filename, $root).StartsWith($owned,[StringComparison]::OrdinalIgnoreCase)
    } | Group-Object { ([IO.Path]::GetFullPath($_.filename, $root).Substring($owned.Length) -split '[/\\]')[0] })) {
        $stats = [ordered]@{name=$group.Name}
        foreach ($metric in $metrics) {
            $stats[$metric] = @{
                covered=($group.Group | ForEach-Object { $_.summary.$metric.covered } | Measure-Object -Sum).Sum
                count=($group.Group | ForEach-Object { $_.summary.$metric.count } | Measure-Object -Sum).Sum
            }
        }
        $stats
    })
    if ($Baseline) {
        $prior = Get-Content -Raw -LiteralPath (Resolve-Path -LiteralPath $Baseline) | ConvertFrom-Json
        if ($prior.status -ne 'PASS' -or $prior.contour -ne $Contour -or $prior.scope -ne $report.scope -or
            ($prior.cases.name -join '|') -cne ($report.cases.name -join '|')) {
            throw 'Coverage baseline must have passed with the same scope and cases.'
        }
        $report.baselineDifference = [ordered]@{revision=$prior.revision}
        foreach ($metric in $metrics) {
            $report.baselineDifference[$metric] = [math]::Round($report.totals[$metric].percent - $prior.totals.$metric.percent, 2)
        }
    }
    if ($caseFailures) { throw 'A case failed, a profile was missing or unidentified, or LLVM reported mismatched counters. Measurements are partial.' }
    $report.timings.reportSeconds = $reportClock.Elapsed.TotalSeconds
    $report.status = 'PASS'
} catch {
    $report.error = $_.Exception.Message
    throw
} finally {
    $env:LLVM_PROFILE_FILE = $previousProfile
    $report.timings.totalSeconds = $totalClock.Elapsed.TotalSeconds
    $report | ConvertTo-Json -Depth 20 | Set-Content -LiteralPath (Join-Path $run 'summary.json') -Encoding utf8
    @(
        "### Code Coverage · $($report.status)"
        ''
        "- Revision: $($report.revision)"
        "- Contour: $Contour ($($report.scope))"
        foreach ($metric in 'lines','functions','regions','branches') {
            if ($report.totals) { "- $($metric): $([math]::Round($report.totals.$metric.percent,2))%" }
        }
        foreach ($module in $report.modules | Where-Object evidence -eq 'no runtime profiles') { "- Unexercised: $($module.path)" }
        $placeholders = ($report.modules | ForEach-Object { $_.dummyMappings } | Measure-Object -Sum).Sum
        if ($placeholders) { "- Verified LLVM placeholder mappings: $placeholders" }
        if ($report.error) { "- $($report.error)" }
    ) | Set-Content -LiteralPath $summary -Encoding utf8
    Get-Content -LiteralPath $summary | Write-Host
    if ($env:GITHUB_STEP_SUMMARY) { Get-Content -LiteralPath $summary | Add-Content -LiteralPath $env:GITHUB_STEP_SUMMARY -Encoding utf8 }
    Write-Host "Coverage artifacts: $run"
}
