$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ProductSecurityAssessment.ps1')
function Assert-Equal($Actual, $Expected, [string]$Case) {
    if ($Actual -cne $Expected) { throw "${Case}: expected '$Expected', got '$Actual'." }
}
$pin = '1' * 40
$inputs = [ordered]@{ src = '2' * 40; third_party = '3' * 40 }
$policy = [ordered]@{
    schemaVersion = 1
    productInputs = $inputs
    decisions = @([ordered]@{
        advisory = 'TEST-1'; origin = 'third_party/decoder'; revision = $pin; status = 'NOT_AFFECTED'
        scope = 'Win32 Release'; rationale = 'Fixture decision'; evidence = @('receipt://fixture')
        checkedOn = '2026-12-01'; reviewBefore = '2027-01-01'; reconsiderWhen = 'Build inputs or scope change'
    })
}
$component = [ordered]@{
    component = 'decoder'; origin = 'third_party/decoder'; revision = $pin
    required = $true; status = 'vulnerable'; issues = @(@{ id = 'TEST-1' })
}
$raw = [ordered]@{ schemaVersion = 1; commit = 'a' * 40; status = 'FAIL'; exitCode = 1
    canary = 'PASS'; errors = @(); components = @($component) }
$today = [DateOnly]::new(2026, 12, 15)
function Evaluate($Inputs = $inputs, $Day = $today) {
    New-FbeProductSecurityAssessment -RawReport $raw -Policy $policy -ProductInputs $Inputs -Today $Day -RawSha256 ('A' * 64)
}
$before = $raw | ConvertTo-Json -Depth 10 -Compress
$pass = Evaluate
Assert-Equal $pass.status 'ASSESSED' 'documented applicability'
Assert-Equal $pass.findings[0].status 'NOT_AFFECTED' 'matching evidence'
Assert-Equal $pass.strictScanner.exitCode 1 'strict result retained'
Assert-Equal ($raw | ConvertTo-Json -Depth 10 -Compress) $before 'strict input unchanged'
Assert-Equal (Evaluate ([ordered]@{src = '4' * 40; third_party = '3' * 40})).findings[0].reason 'product-inputs-changed' 'new consumer invalidates decision'
Assert-Equal (Evaluate $inputs ([DateOnly]::new(2027, 1, 1))).findings[0].reason 'review-date-invalid' 'expired decision invalidates'
$component.revision = '5' * 40
Assert-Equal (Evaluate).findings[0].reason 'dependency-revision-changed' 'changed pin invalidates'
$component.revision = $pin
$component.issues += @{id = 'TEST-2'}
Assert-Equal (Evaluate).findings[1].reason 'no-product-decision' 'new advisory remains open'
$component.issues = @(@{id = 'TEST-1'})
$raw.components += @{component='unknown'; origin='third_party/unknown'; required=$true; status='unrecognized'}
Assert-Equal (Evaluate).status 'REVIEW_REQUIRED' 'incomplete coverage remains visible'
$raw.canary = 'FAIL'
Assert-Equal (Evaluate).status 'UNVERIFIED' 'failed canary invalidates overall assessment'
Write-Host 'Product security assessment contract passed.'
