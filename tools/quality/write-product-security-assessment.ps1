[CmdletBinding()]
param([string]$RawReport, [string]$OutputPath)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
if (!$RawReport) { $RawReport = Join-Path $root 'out/tests/third-party-security/summary.json' }
if (!$OutputPath) { $OutputPath = Join-Path (Split-Path -Parent $RawReport) 'product-assessment.json' }
. (Join-Path $PSScriptRoot 'ProductSecurityAssessment.ps1')
$policyPath = Join-Path $root 'docs/evidence/dependency-security-hardening-1.0/product-applicability.json'
$policy = Get-Content -Raw -LiteralPath $policyPath | ConvertFrom-Json -AsHashtable
$raw = Get-Content -Raw -LiteralPath $RawReport | ConvertFrom-Json -AsHashtable
$current = & git -C $root rev-parse HEAD
if ($LASTEXITCODE -or $current -cne $raw.commit) { throw 'Raw report does not match the assessed checkout.' }
$inputs = Get-FbeProductSecurityInputs -Repository $root -Revision $current
$inputPaths = @($inputs.Keys)
$changes = @(& git -C $root status --porcelain --untracked-files=normal -- $inputPaths)
if ($LASTEXITCODE -or $changes.Count) { throw 'Cannot assess modified or untracked product inputs using a committed fingerprint.' }
$assessment = New-FbeProductSecurityAssessment -RawReport $raw -Policy $policy -ProductInputs $inputs `
    -Today ([DateOnly]::FromDateTime([DateTime]::UtcNow)) -RawSha256 (Get-FileHash -LiteralPath $RawReport).Hash
$assessment | ConvertTo-Json -Depth 30 | Set-Content -LiteralPath $OutputPath -Encoding utf8NoBOM
Write-Host "Product security assessment: $($assessment.status). Strict scanner exit: $($raw.exitCode)."
