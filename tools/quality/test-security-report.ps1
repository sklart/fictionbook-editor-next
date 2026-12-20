[CmdletBinding()]
param([int]$Case = -1, [string]$OutputDirectory)

$ErrorActionPreference = 'Stop'
if ($Case -ge 0) {
    . (Join-Path $PSScriptRoot 'SecurityReport.ps1')
    $components = @(
        @{component='checked'; required=$true; status='checked'}
        if ($Case -band 1) { @{component='advisory fixture'; required=$true; status='vulnerable'; issues=@(@{id='TEST-1'}, @{id='TEST-2'})} }
        if ($Case -band 2) { @{component='unverified fixture'; required=$true; status='unrecognized'; reason='No fixture ID'} }
    )
    $errors = @(if ($Case -band 4) { 'Scanner error fixture' })
    $history = [pscustomobject]@{ statements = @(@{
        vulnerability=@{name='TEST-1'}; status='not_affected'; products=@(@{'@id'='pkg:github/example/fixture@historical'})
    }) }
    exit (Write-FbeSecurityReport -Directory $OutputDirectory -Commit 'fixture' -Canary 'NOT RUN' `
        -Components $components -Errors $errors -PreviousTriage $history)
}

$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
. (Join-Path $PSScriptRoot 'SecurityReport.ps1')
$identityCases = @(
    @{ Path='third_party/lunasvg'; Version='3.5.0'; Revision='83c58df8103dc7dca423dfd824992af94d49bed6' }
    @{ Path='third_party/lunasvg/plutovg'; Version='1.3.3'; Revision='bbd91f0d06a71491691b36330f29dffa4af87ccf' }
    @{ Path='tools/upx'; Version='5.3.1'; Revision='19d7042e774bf70860c266a5770dc2f9b6729dac' }
)
foreach ($identity in $identityCases) {
    $actual = Get-FbeVendoredGitIdentity -Root $root -Path $identity.Path -Version $identity.Version
    if ($actual.revision -cne $identity.Revision) { throw "Verified vendor identity missing for $($identity.Path)." }
    if (Get-FbeVendoredGitIdentity -Root $root -Path $identity.Path -Version '0.0.0') { throw 'Unknown version must remain unrecognized.' }
}
if (Get-FbeVendoredGitIdentity -Root $root -Path 'third_party/scintilla' -Version '5.7.0') { throw 'Unknown identity must remain unrecognized.' }
$marker = Join-Path $root "tools/upx/fbe-identity-untracked-$([guid]::NewGuid()).txt"
try {
    Set-Content -LiteralPath $marker -Value 'untracked regression fixture' -Encoding utf8
    if (Get-FbeVendoredGitIdentity -Root $root -Path 'tools/upx' -Version '5.3.1') { throw 'Changed vendor checkout must remain unrecognized.' }
} finally { Remove-Item -LiteralPath $marker -Force }
Write-Host 'Vendored OSV identity contract PASS.'

$env:GITHUB_STEP_SUMMARY = $null
$scratch = (New-Item -ItemType Directory -Force (Join-Path $root "out/tests/security-report/$([guid]::NewGuid())")).FullName
$wrapper = Join-Path $scratch 'step.ps1'
@'
param([string]$TestScript, [int]$Case, [string]$OutputDirectory)
$ErrorActionPreference = 'Stop'
$env:GITHUB_STEP_SUMMARY = Join-Path $OutputDirectory 'step-summary.md'
& $TestScript -Case $Case -OutputDirectory $OutputDirectory
exit $LASTEXITCODE
'@ | Set-Content -LiteralPath $wrapper -Encoding utf8
$expected = 0,1,2,2,3,3,3,3
foreach ($i in 0..7) {
    $directory = (New-Item -ItemType Directory (Join-Path $scratch "case-$i")).FullName
    & (Join-Path $PSHOME 'pwsh.exe') -NoLogo -NoProfile -File $wrapper $PSCommandPath $i $directory | Out-Null
    $actual = $LASTEXITCODE
    $report = Get-Content -Raw -LiteralPath (Join-Path $directory 'summary.json') | ConvertFrom-Json
    $summary = Get-Content -Raw -LiteralPath (Join-Path $directory 'summary.md')
    $stepSummary = Get-Content -Raw -LiteralPath (Join-Path $directory 'step-summary.md')
    $reasons = @(if ($i -band 4) { 'scanner-error' }; if ($i -band 2) { 'incomplete' }; if ($i -band 1) { 'vulnerabilities' })
    $expectedReasons = if ($reasons.Count) { $reasons -join ', ' } else { 'none' }
    if ($i -band 1) {
        $known, $untriaged = $report.advisoryHistory
        if ($known.state -ne 'PreviouslyRecorded' -or $known.previousStatuses -ne 'not_affected' -or
            $untriaged.state -ne 'NewVulnerability') {
            throw 'Advisory history must distinguish historical advice from new findings.'
        }
    }
    if ($actual -ne $expected[$i] -or $report.exitCode -ne $actual -or
        ($report.reasons -join ', ') -ne ($reasons -join ', ') -or
        !$summary.Contains("- Reasons: $expectedReasons") -or !$summary.Contains("- Exit code: $actual") -or
        $summary -ne $stepSummary) {
        throw "Security report case $i failed, process exit $actual, expected $($expected[$i])."
    }
}
$startupOutput = Join-Path $scratch 'scanner-startup-error'
$parent = Join-Path $PSHOME 'pwsh.exe'
& $parent -NoLogo -NoProfile -File (Join-Path $PSScriptRoot 'check-security.ps1') `
    -Scanner (Join-Path $scratch 'missing-scanner.exe') -OutputDirectory $startupOutput | Out-Null
if ($LASTEXITCODE -ne 3) { throw 'A scanner startup error must return 3.' }
$startup = Get-Content -Raw -LiteralPath (Join-Path $startupOutput 'summary.json') | ConvertFrom-Json
if ($startup.exitCode -ne 3 -or ($startup.reasons -join ', ') -ne 'scanner-error' -or !$startup.errors.Count) {
    throw 'The startup error was not written to the report.'
}
Write-Host 'OSV exit contract PASS: all eight reason combinations and scanner startup failure.'
exit 0
