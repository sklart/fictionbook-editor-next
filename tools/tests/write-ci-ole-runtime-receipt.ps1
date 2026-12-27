<# Called only after the isolated OLE producer and cleanup succeed. #>
[CmdletBinding()]
param([string]$FbeExe='out/Release/FBE.exe',
    [ValidateSet('Win32','x64')][string]$Platform='Win32',
    [Parameter(Mandatory)][string]$ProducerReport,
    [switch]$FullNativeMatrix,[string]$ShyUndoSummary)
$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -ne 'true' -or $env:RUNNER_ENVIRONMENT -ne 'github-hosted') { throw 'OLE receipt requires GitHub-hosted CI.' }
. (Join-Path $PSScriptRoot 'CiOleRuntimeMatrix.ps1')
. (Join-Path $PSScriptRoot '../build/PeBinaryMetrics.ps1')
$producer = Get-Content -LiteralPath $ProducerReport -Raw | ConvertFrom-Json
Assert-FbeOleProducerMatrix -Producer $producer -Full:$FullNativeMatrix
$hash = (Get-FileHash -LiteralPath $FbeExe).Hash
$machine = (Get-FbePeMetrics -Path $FbeExe).machine
$expected = if ($Platform -eq 'x64') { '0x8664' } else { '0x014c' }
if ($producer.status -cne 'PASS' -or $producer.cleanup -cne 'PASS' -or
    $producer.platform -ne $Platform -or $producer.machine -ne $machine -or $machine -ne $expected -or
    $producer.executableSha256 -ne $hash -or $producer.head -ne $env:GITHUB_SHA -or
    $producer.runId -ne $env:GITHUB_RUN_ID -or $producer.runAttempt -ne $env:GITHUB_RUN_ATTEMPT -or
    $producer.producerId -notmatch '^[a-f0-9]{32}$') { throw 'OLE producer does not match the current CI build.' }
$prefix = if ($Platform -eq 'x64') { '../../out/x64' } else { '../../out' }
$corePath = Join-Path $PSScriptRoot "$prefix/build-provenance/CommonCore-Release.json"
$core = Get-Content -LiteralPath $corePath -Raw | ConvertFrom-Json
if ($core.platform -ne $Platform -or $core.gitCommit -ne $env:GITHUB_SHA -or
    $core.artifacts.'FBE.exe'.sha256 -ne $hash) { throw 'OLE producer does not match approved FBE provenance.' }
$suite = & (Join-Path $PSScriptRoot 'get-required-ci-runtime-suites.ps1') | Where-Object Id -eq 'clipboard-ole'
$commandHash = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([Text.Encoding]::UTF8.GetBytes($suite.Command)))
$directory = Join-Path $PSScriptRoot "$prefix/tests/required-ci-runtime"
New-Item -ItemType Directory -Path $directory -Force | Out-Null
$receipt = @{ schemaVersion=2; result='PASS'; suite='clipboard-ole'; head=$env:GITHUB_SHA
    runId=$env:GITHUB_RUN_ID; runAttempt=$env:GITHUB_RUN_ATTEMPT; repository=$env:GITHUB_REPOSITORY
    job=$env:GITHUB_JOB; commandSha256=$commandHash; executableSha256=$hash; platform=$Platform; machine=$machine
    commonCoreSha256=(Get-FileHash -LiteralPath $corePath).Hash
    mode=if($FullNativeMatrix){'FULL'}else{'STANDARD'}; producer=$producer
    producerSha256=(Get-FileHash -LiteralPath $ProducerReport).Hash }
if ($FullNativeMatrix) {
    . (Join-Path $PSScriptRoot 'CiShyUndoMatrix.ps1')
    if (!$ShyUndoSummary -or !(Test-Path -LiteralPath $ShyUndoSummary -PathType Leaf)) { throw 'FULL OLE receipt requires SHY Undo evidence.' }
    $shyIdentity=@{platform=$Platform;machine=$machine;executableSha256=$hash;head=$env:GITHUB_SHA;runId=$env:GITHUB_RUN_ID;runAttempt=$env:GITHUB_RUN_ATTEMPT;fixtureSha256=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'fixtures/soft-hyphens.fb2')).Hash}
    $shy=Get-Content -LiteralPath $ShyUndoSummary -Raw | ConvertFrom-Json
    Assert-FbeShyUndoSummary -Summary $shy -Identity $shyIdentity -EvidenceDirectory (Split-Path -Parent $ShyUndoSummary)
    $receipt.shyUndoSummarySha256=(Get-FileHash -LiteralPath $ShyUndoSummary).Hash
    $receipt.shyUndoCases=@($shy.cases.id)
}
$target=Join-Path $directory 'clipboard-ole.json'
$temporary="$target.tmp"
$receipt | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath $temporary -Encoding utf8
[IO.File]::Move($temporary,$target,$true)
