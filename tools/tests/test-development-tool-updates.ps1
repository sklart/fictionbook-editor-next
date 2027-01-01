[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$build = Join-Path $root 'tools/build'
. (Join-Path $build 'ThirdPartySources.ps1')
. (Join-Path $build 'DevelopmentToolUpdates.ps1')
$catalog = @(Get-DevelopmentToolCatalog)
if ($catalog.Count -ne 10 -or ($catalog.Name | Select-Object -Unique).Count -ne 10) { throw 'Unexpected monitored tool inventory.' }
if (@(Get-DependencyCatalog | Where-Object Name -in $catalog.Name).Count) { throw 'Development tools leaked into the runtime catalog.' }

$requests = @{}
$networkFailure = $false
$llvmCandidate = '23.1.7'
$resvgPin = [version]($catalog | Where-Object Name -eq 'resvg-py').LocalVersion
$resvgCandidate = $resvgPin.ToString()
$pvsPin = [version]($catalog | Where-Object Name -eq 'pvs-studio').LocalVersion
$pvsCandidate = '{0}.{1:D2}' -f $pvsPin.Major, ($pvsPin.Minor + 1)
$llvmAssets = @(@{name='clang+llvm-23.1.7-x86_64-pc-windows-msvc.tar.zst'})
$pinnedEslint = ($catalog | Where-Object Name -eq eslint).LocalVersion
function Invoke-WebRequest {
    param($Uri, $Headers, $TimeoutSec)
    $requests[$Uri] = 1 + $requests[$Uri]
    if ($networkFailure) { throw 'Controlled upstream failure' }
    $content = switch -Wildcard ($Uri) {
        'https://api.github.com/repos/llvm/*' {
            ConvertTo-Json -InputObject @(
                @{ tag_name='llvmorg-24.0.0-rc1'; prerelease=$true; published_at='2026-01-01' },
                @{ tag_name='llvmorg-23.1.9'; draft=$true; published_at='2026-01-01' },
                @{ tag_name="llvmorg-$llvmCandidate"; published_at='2026-01-01'; assets=$llvmAssets; html_url="https://github.com/llvm/llvm-project/releases/tag/llvmorg-$llvmCandidate" }
            ) -Compress -Depth 6
        }
        'https://pypi.org/pypi/Pillow/json' { '{"releases":{"13.0.0":[{"yanked":true}],"12.5.0":[{"yanked":false}],"14.0.0rc1":[{"yanked":false}]}}' }
        'https://pypi.org/pypi/resvg-py/json' {
            @{ releases = @{ $resvgCandidate = @(@{yanked=$false}) } } | ConvertTo-Json -Compress -Depth 4
        }
        'https://pvs-studio.com/*' { "<h1 class=`"heading-2`">What&#x27;s new in PVS-Studio $pvsCandidate</h1>" }
        'https://registry.npmjs.org/eslint' {
            @{ versions = @{ $pinnedEslint = @{}; '99.0.0-rc.1' = @{} }; time = @{ $pinnedEslint = '2026-01-01'; '99.0.0-rc.1' = '2026-01-01' } } |
                ConvertTo-Json -Compress -Depth 4
        }
        default { throw "Unexpected upstream request: $Uri" }
    }
    [pscustomobject]@{ Content = $content }
}

$check = Join-Path $build 'check-third-party-updates.ps1'
$scratch = (New-Item -ItemType Directory -Force (Join-Path $root ('out/tests/tool-updates-' + [guid]::NewGuid().ToString('N')))).FullName
$report = Join-Path $scratch 'summary.json'
$previousSummary = $env:GITHUB_STEP_SUMMARY
$previousActions = $env:GITHUB_ACTIONS
$env:GITHUB_STEP_SUMMARY = Join-Path $scratch 'summary.md'
$env:GITHUB_ACTIONS = 'true'
$monitorOutput = @()
try {
    $monitorOutput = @(& $check -Dependency llvm-static,llvm-runtime,pvs-studio,pillow,eslint -FailOnUpdate -ReportPath $report *>&1)
    if ($LASTEXITCODE -ne 2) { throw 'Update checks must return 2 with FailOnUpdate.' }
    $summary = Get-Content -Raw -LiteralPath $report | ConvertFrom-Json
    if ($summary.revision -notmatch '^[0-9a-f]{40}$' -or !$summary.checkedAt -or $summary.exitCode -ne 2 -or $summary.results.Count -ne 5) { throw 'Invalid monitor JSON contract.' }
    foreach ($pair in @(@('llvm-static','UpToDate'), @('llvm-runtime','UpToDate'), @('pvs-studio','UpdateAvailable'), @('pillow','LocalNewer'), @('eslint','UpToDate'))) {
        if (($summary.results | Where-Object Name -eq $pair[0]).Status -ne $pair[1]) { throw "Unexpected status for $($pair[0])." }
    }
    if ($requests['https://api.github.com/repos/llvm/llvm-project/releases?per_page=100'] -ne 1) { throw 'LLVM lookups must share the same response.' }
    $historicalRuntime = $catalog | Where-Object Name -eq 'llvm-runtime'
    $historicalRuntime.LocalVersion = '21.1.8'
    $llvm = Get-DevelopmentToolUpdateInfo $historicalRuntime @{}
    if ($llvm.CompatibilityStatus -ne 'UpdateBlocked' -or $llvm.Compatibility -notmatch 'i386') { throw 'Verified LLVM package incompatibility is missing.' }

    $markdown = Get-Content -Raw -LiteralPath $env:GITHUB_STEP_SUMMARY
    if ($markdown -notmatch 'Development and diagnostic tools' -or $markdown -notmatch 'Resource generation tools' -or $markdown -notmatch 'compatibility not verified') { throw 'Section or compatibility note missing from Summary.' }

    $llvmCandidate = '23.1.8'
    $llvmAssets = @(@{name='clang+llvm-23.1.8-aarch64-pc-windows-msvc.tar.zst'}, @{name='LLVM-23.1.8-Linux-X64.tar.zst'})
    $monitorOutput = @(& $check -Dependency llvm-runtime -FailOnUpdate -ReportPath $report *>&1)
    $compatibilityExit = $LASTEXITCODE
    $llvm = (Get-Content -Raw -LiteralPath $report | ConvertFrom-Json).results[0]
    if ($compatibilityExit -ne 0 -or $llvm.Status -ne 'UpdateBlocked' -or ($llvm.WindowsArchitectures -join ',') -ne 'ARM64') { throw 'ARM64 cannot satisfy the Windows x64 requirement.' }
    $llvmAssets += @{name='clang+llvm-23.1.8-x86_64-pc-windows-msvc.tar.zst'}
    $llvm = Get-DevelopmentToolUpdateInfo ($catalog | Where-Object Name -eq llvm-static) @{}
    if ($llvm.Status -ne 'UpdateAvailable' -or 'x64' -notin $llvm.WindowsArchitectures) { throw 'An added x64 asset must reopen the update.' }
    foreach ($case in @(@('osv-scanner_windows_amd64.exe','x64'), @('LLVM-win32.exe','x86'), @('tool-i686-w64-mingw32.zip','x86'), @('LLVM-aarch64-pc-windows-msvc.tar.xz','ARM64'), @('clang+llvm-x86_64-pc-windows-msvc.tar.zst.jsonl',$null))) {
        if ((Get-WindowsReleaseAssetArchitecture $case[0]) -ne $case[1]) { throw "Wrong architecture for $($case[0])." }
    }

    $monitorOutput = @(& $check -Dependency resvg-py -FailOnUpdate -ReportPath $report *>&1)
    $resvgExit = $LASTEXITCODE
    $resvg = (Get-Content -Raw -LiteralPath $report | ConvertFrom-Json).results[0]
    if ($resvgExit -ne 0 -or $resvg.Status -ne 'UpToDate' -or $resvg.RemoteVersion -ne $resvgPin.ToString() -or
        @($monitorOutput | Where-Object { [string]$_ -like '::warning*' }).Count) {
        throw 'The installed resvg-py release must be current without annotations.'
    }
    $resvgCandidate = '{0}.{1}.{2}' -f $resvgPin.Major, $resvgPin.Minor, ($resvgPin.Build + 1)
    $monitorOutput = @(& $check -Dependency resvg-py -FailOnUpdate -ReportPath $report *>&1)
    $resvgExit = $LASTEXITCODE
    $resvg = (Get-Content -Raw -LiteralPath $report | ConvertFrom-Json).results[0]
    if ($resvgExit -ne 2 -or $resvg.Status -ne 'UpdateAvailable' -or $resvg.RemoteVersion -ne $resvgCandidate) {
        throw 'A new resvg-py release must return to the strict update gate.'
    }
    $notice = @($monitorOutput | Where-Object { [string]$_ -like '::warning title=Third-party update available::*' })
    if ($notice.Count -ne 1 -or [string]$notice[0] -notlike "*resvg-py: local $resvgPin, latest $resvgCandidate*https://pypi.org/project/resvg-py/*") {
        throw 'A new resvg-py release must produce one linked annotation.'
    }

    $monitorOutput = @(& $check -Dependency pvs-studio -ReportPath $report *>&1)
    if ($LASTEXITCODE -ne 0) { throw 'Report-only mode must return 0 for an available update.' }
    $networkFailure = $true
    $monitorOutput = @(& $check -Dependency llvm-static,llvm-runtime -FailOnUpdate -ReportPath $report *>&1)
    if ($LASTEXITCODE -ne 1) { throw 'Upstream failure must return 1.' }
    $summary = Get-Content -Raw -LiteralPath $report | ConvertFrom-Json
    if ($summary.results.Count -ne 2 -or @($summary.results | Where-Object Status -ne 'Error').Count) { throw 'Network error was not retained for both tools.' }
    if (@($monitorOutput | Where-Object { $_ -is [Management.Automation.WarningRecord] -and $_.Message -like '*Controlled upstream failure*' }).Count -ne 2) {
        throw 'Both network failures must produce diagnostics.'
    }
} catch {
    $monitorOutput | Out-String -Stream -Width 400 | ForEach-Object { Write-Host "[TEST] $_" }
    Write-Host "[TEST] Fixture reports: $scratch"
    throw
} finally {
    $env:GITHUB_STEP_SUMMARY = $previousSummary
    $env:GITHUB_ACTIONS = $previousActions
}

Write-Host '[TEST] Development tool update contracts: PASS'
