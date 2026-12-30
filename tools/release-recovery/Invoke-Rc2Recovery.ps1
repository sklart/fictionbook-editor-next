[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateSet('Verify','Package','Docx')][string]$Action,
    [Parameter(Mandatory)][string]$ReleaseRoot,
    [ValidateSet('Win32','x64')][string]$Platform = 'Win32',
    [string]$Win32P0Directory,
    [string]$Win32OleDirectory
)

$ErrorActionPreference = 'Stop'
$campaign = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'rc2-campaign.json') -Raw | ConvertFrom-Json
$ReleaseRoot = (Resolve-Path -LiteralPath $ReleaseRoot).Path
$version = $campaign.tag.Substring(1)
$sourceCommit = (& git -C $ReleaseRoot rev-parse HEAD).Trim()
if ($LASTEXITCODE -ne 0 -or $sourceCommit -cne $campaign.sha) { throw 'Incorrect release checkout.' }
if ((& git -C $ReleaseRoot status --porcelain --untracked-files=no) -or $LASTEXITCODE -ne 0) {
    throw 'The frozen release checkout contains tracked changes.'
}
if ($env:GITHUB_ACTIONS -cne 'true' -or
    $env:GITHUB_RUN_ID -notmatch '^\d+$' -or $env:GITHUB_RUN_ATTEMPT -cne '1') {
    throw 'Recovery requires a real first workflow attempt.'
}

. (Join-Path $ReleaseRoot 'tools/build/ReleaseVerificationReceipt.ps1')

function Get-RecoveryInput([string]$Architecture) {
    $prefix = if ($Architecture -eq 'Win32') { 'out' } else { 'out/x64' }
    $batch = if ($Architecture -eq 'Win32') { Join-Path $ReleaseRoot 'out/target-batches' }
    $identityArgs = @{
        RepositoryRoot = $ReleaseRoot
        Platform = $Architecture
        Configuration = 'Release'
        ReleaseVersion = $version
        BatchOutputDirectory = $batch
    }
    $identity = Get-FbeReleaseVerificationIdentity @identityArgs
    $receiptPath = Join-Path $ReleaseRoot "$prefix/build-provenance/ReleaseVerification-Release.json"
    $id = Get-FbeVerificationId -Platform $Architecture
    if ($Architecture -eq 'Win32') {
        $identity.runId = [string]$campaign.sourceRun
        $identity.runAttempt = [string]$campaign.sourceAttempt
        $id = "$($identity.runId)-$($identity.runAttempt)-Win32"
        $p0Root = Join-Path $Win32P0Directory 'tests/prerelease-p0'
        $ole = Join-Path $Win32OleDirectory 'tests/required-ci-runtime/clipboard-ole.json'
        $shy = Join-Path $Win32OleDirectory 'tests/shy-undo-matrix/summary.json'
        $original = Join-Path $Win32P0Directory 'build-provenance/ReleaseVerification-Release.json'
        if ((Get-FileHash -LiteralPath $original).Hash -cne (Get-FileHash -LiteralPath $receiptPath).Hash) {
            throw 'The original P0 and compiled Win32 receipts differ.'
        }
    } else {
        $p0Root = Join-Path $ReleaseRoot "$prefix/tests/prerelease-p0"
        $ole = Join-Path $ReleaseRoot "$prefix/tests/required-ci-runtime/clipboard-ole.json"
        $shy = Join-Path $ReleaseRoot "$prefix/tests/shy-undo-matrix/summary.json"
    }
    Assert-FbeVerificationReceipt -Path $receiptPath -Identity $identity -VerificationId $id -FullValidation
    $receipt = Get-Content -LiteralPath $receiptPath -Raw | ConvertFrom-Json
    $p0 = @(Get-ChildItem -LiteralPath (Join-Path $p0Root $id) -Filter summary.json -File -Recurse |
        Where-Object { (Get-FileHash -LiteralPath $_.FullName).Hash -eq $receipt.p0.summarySha256 })
    if ($p0.Count -ne 1 -or (Get-FileHash -LiteralPath $ole).Hash -ne $receipt.hostedOleReceiptSha256) {
        throw "FULL P0 or OLE evidence is missing or changed for $Architecture."
    }
    $oleReport = Get-Content -LiteralPath $ole -Raw | ConvertFrom-Json
    $job = if ($Architecture -eq 'Win32') { 'build' } else { 'native-x64' }
    $producer = Join-Path (Split-Path -Parent $ole) 'clipboard-ole-producer.json'
    $suite = & (Join-Path $ReleaseRoot 'tools/tests/get-required-ci-runtime-suites.ps1') | Where-Object Id -eq 'clipboard-ole'
    $suiteHash = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([Text.Encoding]::UTF8.GetBytes($suite.Command)))
    if ($oleReport.result -cne 'PASS' -or $oleReport.head -cne $campaign.sha -or
        $oleReport.runId -ne $identity.runId -or $oleReport.runAttempt -ne $identity.runAttempt -or
        $oleReport.platform -cne $Architecture -or $oleReport.executableSha256 -ne $identity.executableSha256 -or
        $oleReport.repository -cne $campaign.repository -or $oleReport.mode -cne 'FULL' -or
        $oleReport.schemaVersion -ne 2 -or $oleReport.suite -cne 'clipboard-ole' -or
        $oleReport.job -cne $job -or $oleReport.machine -cne $identity.machine -or
        $oleReport.commandSha256 -ne $suiteHash -or $oleReport.commonCoreSha256 -ne $identity.commonCoreSha256 -or
        (Get-FileHash -LiteralPath $producer).Hash -ne $oleReport.producerSha256 -or
        (Get-FileHash -LiteralPath $shy).Hash -ne $oleReport.shyUndoSummarySha256) {
        throw "OLE provenance mismatch for $Architecture."
    }
    . (Join-Path $ReleaseRoot 'tools/tests/CiOleRuntimeMatrix.ps1')
    . (Join-Path $ReleaseRoot 'tools/tests/CiShyUndoMatrix.ps1')
    $producerReport = Get-Content -LiteralPath $producer -Raw | ConvertFrom-Json
    if (($producerReport | ConvertTo-Json -Depth 10 -Compress) -cne ($oleReport.producer | ConvertTo-Json -Depth 10 -Compress)) {
        throw "OLE producer evidence mismatch for $Architecture."
    }
    Assert-FbeOleProducerMatrix -Producer $producerReport -Full
    $shyIdentity = @{
        platform=$Architecture; machine=$identity.machine; executableSha256=$identity.executableSha256
        head=$campaign.sha; runId=$identity.runId; runAttempt=$identity.runAttempt
        fixtureSha256=(Get-FileHash -LiteralPath (Join-Path $ReleaseRoot 'tools/tests/fixtures/soft-hyphens.fb2')).Hash
    }
    $shySummary = Get-Content -LiteralPath $shy -Raw | ConvertFrom-Json
    Assert-FbeShyUndoSummary -Summary $shySummary -Identity $shyIdentity -EvidenceDirectory (Split-Path -Parent $shy)
    return @{ Identity=$identity; VerificationId=$id; Prefix=$prefix; Batch=$batch }
}

function Get-ReviewedScript([string]$RelativePath, [string[]]$Old, [string[]]$New) {
    $path = Join-Path $ReleaseRoot $RelativePath
    $text = (Get-Content -LiteralPath $path -Raw).Replace("`r`n", "`n")
    $bytes = [Text.Encoding]::UTF8.GetBytes($text)
    $hash = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes))
    if ($hash -ine $campaign.originalContracts.$RelativePath) {
        throw "Unexpected source script for recovery adapter: $RelativePath"
    }
    for ($i = 0; $i -lt $Old.Count; $i++) {
        $needle = $Old[$i].Trim()
        if ([regex]::Matches($text, [regex]::Escape($needle)).Count -ne 1) {
            throw "Recovery adapter anchor count changed: $RelativePath"
        }
        $text = $text.Replace($needle, $New[$i].Trim())
    }
    # Keep the original file context for relative imports and fixture lookup.
    # The frozen source file is never edited.
    $tokens = $null
    $errors = $null
    $ast = [System.Management.Automation.Language.Parser]::ParseInput($text, $path, [ref]$tokens, [ref]$errors)
    if ($errors.Count) { throw "$RelativePath has adapted PowerShell syntax errors: $errors" }
    return $ast.GetScriptBlock()
}

if ($Action -eq 'Verify') {
    $null = Get-RecoveryInput $Platform
    return
}

if ($Action -eq 'Package') {
    $inputIdentity = Get-RecoveryInput $Platform
    $arguments = @{
        Configuration='Release'; Platform=$Platform; SkipBuild=$true; SkipPropertyHandlerBuild=$true
        SkipFbvVerbMuiBuild=$true; SkipReleaseVerification=$true; FullValidation=$true
        ReleaseTag=$campaign.tag; Prerelease=$true; VerificationId=$inputIdentity.VerificationId
    }
    if ($Platform -eq 'Win32') {
        $arguments.SkipVersionSync = $true
        $arguments.BatchOutputDirectory = $inputIdentity.Batch
        $assertion = 'Assert-FbeVerificationReceipt -Path $VerificationReport -Identity $receiptIdentity -VerificationId $VerificationId -FullValidation:$FullValidation'
        $replacement = @'
if ($receiptIdentity.executableSha256 -cne $inputIdentity.Identity.executableSha256 -or
    $receiptIdentity.runtimeSha256 -cne $inputIdentity.Identity.runtimeSha256 -or
    $receiptIdentity.commonCoreSha256 -cne $inputIdentity.Identity.commonCoreSha256) {
    throw 'Package inputs changed after recovery verification.'
}
$receiptIdentity.runId = $inputIdentity.Identity.runId
$receiptIdentity.runAttempt = $inputIdentity.Identity.runAttempt
Assert-FbeVerificationReceipt -Path $VerificationReport -Identity $receiptIdentity -VerificationId $VerificationId -FullValidation:$FullValidation
'@
        $script = Get-ReviewedScript 'tools/build/create-release.ps1' @($assertion) @($replacement)
        & $script @arguments
    } else {
        $arguments.SkipUpx = $true
        Invoke-FbeCheckedScriptChild -Script (Join-Path $ReleaseRoot 'tools/build/create-release.ps1') -Arguments $arguments
    }
    exit
}

$verifiedOrigins = @{ Win32=(Get-RecoveryInput Win32); x64=(Get-RecoveryInput x64) }
$oldIdentity = 'runId=[string]$env:GITHUB_RUN_ID; runAttempt=[string]$env:GITHUB_RUN_ATTEMPT'
$newIdentity = 'runId=$verifiedOrigins[$platform].Identity.runId; runAttempt=$verifiedOrigins[$platform].Identity.runAttempt'
$oldId = '(Get-FbeVerificationId -Platform $platform)'
$newId = '$verifiedOrigins[$platform].VerificationId'
$matrixScript = Get-ReviewedScript 'tools/tests/test-docx-architecture-matrix.ps1' @($oldIdentity,$oldId) @($newIdentity,$newId)
& $matrixScript -ExpectedRevision $campaign.sha -ReleaseVersion $version -RequireVerifiedInputs
