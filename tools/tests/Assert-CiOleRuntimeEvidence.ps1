[CmdletBinding()]
param([Parameter(Mandatory)]$Receipt, [Parameter(Mandatory)]$Run,
    [Parameter(Mandatory)][string]$Head, [Parameter(Mandatory)][string]$CommandSha256,
    [Parameter(Mandatory)][ValidateSet('Win32','x64')][string]$Platform,
    [Parameter(Mandatory)][string]$ExecutableSha256, [Parameter(Mandatory)][string]$CommonCoreSha256,
    [Parameter(Mandatory)][string]$ProducerSha256,
    [switch]$Full,$ShyUndoSummary,[string]$ShyUndoSummarySha256,[string]$ShyUndoEvidenceDirectory)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'CiOleRuntimeMatrix.ps1')
$expectedJob = if ($Platform -eq 'x64') { 'native-x64' } else { 'build' }
$expectedMachine = if ($Platform -eq 'x64') { '0x8664' } else { '0x014c' }
$mode = if ($Full) { 'FULL' } else { 'STANDARD' }
if ($Receipt.schemaVersion -ne 2 -or $Receipt.result -cne 'PASS' -or $Receipt.suite -cne 'clipboard-ole' -or
    $Receipt.head -ne $Head -or $Receipt.commandSha256 -ne $CommandSha256 -or $Receipt.platform -ne $Platform -or
    $Receipt.repository -ne 'sklart/fictionbook-editor-next' -or $Receipt.runId -notmatch '^\d+$' -or
    $Receipt.runAttempt -notmatch '^\d+$' -or $Receipt.job -ne $expectedJob -or $Receipt.machine -ne $expectedMachine -or
    $Receipt.mode -cne $mode -or $Receipt.executableSha256 -ne $ExecutableSha256 -or
    $Receipt.commonCoreSha256 -ne $CommonCoreSha256 -or $Receipt.producerSha256 -ne $ProducerSha256) {
    throw 'External OLE receipt is stale, incomplete or does not match this executable.'
}
if ([string]$Run.id -ne [string]$Receipt.runId -or [string]$Run.run_attempt -ne [string]$Receipt.runAttempt -or
    $Run.head_sha -ne $Head -or $Run.status -ne 'completed' -or $Run.conclusion -ne 'success' -or
    $Run.path -ne '.github/workflows/build.yml') {
    throw 'External OLE receipt does not belong to a successful Build attempt of this SHA.'
}
$producer = $Receipt.producer
if (!$producer -or $producer.status -cne 'PASS' -or $producer.cleanup -cne 'PASS' -or
    $producer.platform -ne $Platform -or $producer.machine -ne $expectedMachine -or
    $producer.head -ne $Head -or $producer.runId -ne $Receipt.runId -or $producer.runAttempt -ne $Receipt.runAttempt -or
    $producer.executableSha256 -ne $ExecutableSha256 -or $producer.producerId -notmatch '^[a-f0-9]{32}$') {
    throw 'External OLE receipt producer is incomplete or disagrees with provenance.'
}
Assert-FbeOleProducerMatrix -Producer $producer -Full:$Full

if ($Full) {
    . (Join-Path $PSScriptRoot 'CiShyUndoMatrix.ps1')
    if (!$ShyUndoEvidenceDirectory -or !(Test-Path -LiteralPath $ShyUndoEvidenceDirectory -PathType Container)) { throw 'FULL external SHY Undo evidence directory is missing.' }
    if ($Receipt.shyUndoSummarySha256 -notmatch '^[a-f0-9]{64}$' -or $Receipt.shyUndoSummarySha256 -cne $ShyUndoSummarySha256) { throw 'External SHY Undo summary hash mismatch.' }
    $shyIdentity=@{platform=$Platform;machine=$expectedMachine;executableSha256=$ExecutableSha256;head=$Head;runId=[string]$Receipt.runId;runAttempt=[string]$Receipt.runAttempt;fixtureSha256=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'fixtures/soft-hyphens.fb2')).Hash}
    Assert-FbeShyUndoSummary -Summary $ShyUndoSummary -Identity $shyIdentity -EvidenceDirectory $ShyUndoEvidenceDirectory
    . (Join-Path $PSScriptRoot 'RuntimeReportChecks.ps1')
    Assert-FbeExactRuntimeIds -Actual @($Receipt.shyUndoCases) -Expected @(Get-FbeExpectedRuntimeIds 'shyUndoMatrix') -Suite 'External SHY receipt'
}
