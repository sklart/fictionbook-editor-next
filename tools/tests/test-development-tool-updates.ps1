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
function Invoke-WebRequest {
    param($Uri, $Headers, $TimeoutSec)
    $requests[$Uri] = 1 + $requests[$Uri]
    if ($networkFailure) { throw 'Controlled upstream failure' }
    $content = switch -Wildcard ($Uri) {
        'https://api.github.com/repos/llvm/*' {
            ConvertTo-Json -InputObject @(
                @{ tag_name='llvmorg-24.0.0-rc1'; prerelease=$true; published_at='2026-01-01' },
                @{ tag_name='llvmorg-23.1.9'; draft=$true; published_at='2026-01-01' },
                @{ tag_name='llvmorg-23.1.7'; published_at='2026-01-01'; html_url='https://github.com/llvm/llvm-project/releases/tag/llvmorg-23.1.7' }
            ) -Compress
        }
        'https://pypi.org/pypi/Pillow/json' { '{"releases":{"13.0.0":[{"yanked":true}],"12.5.0":[{"yanked":false}],"14.0.0rc1":[{"yanked":false}]}}' }
        'https://pvs-studio.com/*' { '<h1 class="heading-2">What&#x27;s new in PVS-Studio 8.10</h1>' }
        'https://registry.npmjs.org/eslint' { '{"versions":{"9.39.1":{},"10.0.0-rc.1":{}},"time":{"9.39.1":"2026-01-01","10.0.0-rc.1":"2026-01-01"}}' }
        default { throw "Unexpected upstream request: $Uri" }
    }
    [pscustomobject]@{ Content = $content }
}

$check = Join-Path $build 'check-third-party-updates.ps1'
$scratch = (New-Item -ItemType Directory -Force (Join-Path $root ('out/tests/tool-updates-' + [guid]::NewGuid().ToString('N')))).FullName
$report = Join-Path $scratch 'summary.json'
$previousSummary = $env:GITHUB_STEP_SUMMARY
$env:GITHUB_STEP_SUMMARY = Join-Path $scratch 'summary.md'
try {
    & $check -Dependency llvm-static,llvm-runtime,pvs-studio,pillow,eslint -FailOnUpdate -ReportPath $report | Out-Null
    if ($LASTEXITCODE -ne 2) { throw 'Update checks must return 2 with FailOnUpdate.' }
    $summary = Get-Content -Raw -LiteralPath $report | ConvertFrom-Json
    if ($summary.revision -notmatch '^[0-9a-f]{40}$' -or !$summary.checkedAt -or $summary.exitCode -ne 2 -or $summary.results.Count -ne 5) { throw 'Invalid monitor JSON contract.' }
    foreach ($pair in @(@('llvm-static','UpToDate'), @('llvm-runtime','UpdateAvailable'), @('pvs-studio','UpdateAvailable'), @('pillow','LocalNewer'), @('eslint','UpToDate'))) {
        if (($summary.results | Where-Object Name -eq $pair[0]).Status -ne $pair[1]) { throw "Unexpected status for $($pair[0])." }
    }
    if ($requests['https://api.github.com/repos/llvm/llvm-project/releases?per_page=100'] -ne 1) { throw 'LLVM lookups must share the same response.' }
    $markdown = Get-Content -Raw -LiteralPath $env:GITHUB_STEP_SUMMARY
    if ($markdown -notmatch 'Development and diagnostic tools' -or $markdown -notmatch 'Resource generation tools' -or $markdown -notmatch 'compatibility not verified') { throw 'Section or compatibility note missing from Summary.' }

    & $check -Dependency pvs-studio -ReportPath $report | Out-Null
    if ($LASTEXITCODE -ne 0) { throw 'Report-only mode must return 0 for an available update.' }
    $networkFailure = $true
    & $check -Dependency llvm-static,llvm-runtime -FailOnUpdate -ReportPath $report | Out-Null
    if ($LASTEXITCODE -ne 1) { throw 'Upstream failure must return 1.' }
    $summary = Get-Content -Raw -LiteralPath $report | ConvertFrom-Json
    if ($summary.results.Count -ne 2 -or @($summary.results | Where-Object Status -ne 'Error').Count) { throw 'Network error was not retained for both tools.' }
} finally { $env:GITHUB_STEP_SUMMARY = $previousSummary }

Write-Host 'Development tool update contracts passed.'
